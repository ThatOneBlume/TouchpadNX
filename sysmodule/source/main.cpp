// SPDX-License-Identifier: GPL-2.0-only
#include <stratosphere.hpp>
#include <switch.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include "mirror.hpp"

#define TPNX_RESOURCE_INFO(C,H) \
    AMS_SF_METHOD_INFO(C,H,0,ams::Result,GetSharedMemoryHandle,(ams::sf::OutCopyHandle out),(out))
AMS_SF_DEFINE_INTERFACE(ams::tpnxipc,IResource,TPNX_RESOURCE_INFO,0x54504e01)
#define TPNX_HID_INFO(C,H) \
    AMS_SF_METHOD_INFO(C,H,0,ams::Result,CreateAppletResource,(ams::sf::Out<ams::sf::SharedPointer<ams::tpnxipc::IResource>> out,ams::sf::ClientAppletResourceUserId aruid),(out,aruid))
AMS_SF_DEFINE_MITM_INTERFACE(ams::tpnxipc,IHid,TPNX_HID_INFO,0x54504e02)
#define TPNX_CONTROL_INFO(C,H) \
    AMS_SF_METHOD_INFO(C,H,0,ams::Result,GetConfig,(const ams::sf::OutBuffer& out),(out)) \
    AMS_SF_METHOD_INFO(C,H,1,ams::Result,SetConfig,(const ams::sf::InBuffer& in),(in)) \
    AMS_SF_METHOD_INFO(C,H,2,ams::Result,GetStatus,(const ams::sf::OutBuffer& out),(out)) \
    AMS_SF_METHOD_INFO(C,H,3,ams::Result,Pause,(uint32_t paused),(paused))
AMS_SF_DEFINE_INTERFACE(ams::tpnxipc,IControl,TPNX_CONTROL_INFO,0x54504e03)

namespace tpnx {
namespace ipc=ams::tpnxipc;
namespace {
    ams::os::SdkMutex lock;
    std::array<std::weak_ptr<Mirror>,4> mirrors;
    Config config;
    Status status;
    uint64_t pause_until=0;
    bool chord_was_held=false;
    uint64_t chord_start=0;
    uint64_t active_title=0;
    constexpr ::Result BadInput=MAKERESULT(420,1);
    constexpr ::Result Full=MAKERESULT(420,2);
    uint64_t now_us() { return armTicksToNs(armGetSystemTick())/1000; }

    bool read_config(const char* path,Config& result) {
        ams::fs::FileHandle file;
        if(R_FAILED(ams::fs::OpenFile(&file,path,ams::fs::OpenMode_Read))) return false;
        int64_t size=0;
        auto rc=ams::fs::GetFileSize(&size,file);
        std::array<uint8_t,sizeof(Config)> bytes{};
        if(R_SUCCEEDED(rc) && (size==static_cast<int64_t>(sizeof(Config)) || size==static_cast<int64_t>(LegacyConfigV2Size)))
            rc=ams::fs::ReadFile(file,0,bytes.data(),static_cast<size_t>(size));
        else rc=BadInput;
        ams::fs::CloseFile(file);
        if(R_FAILED(rc) || !decode_config(result,bytes.data(),static_cast<size_t>(size))) return false;
        return true;
    }
    void load_profile(uint64_t title) {
        Config loaded;
        read_config("sdmc:/config/TouchpadNX/default.bin",loaded);
        char path[96];
        std::snprintf(path,sizeof(path),"sdmc:/config/TouchpadNX/profiles/%016llX.bin",static_cast<unsigned long long>(title));
        read_config(path,loaded);
        loaded.enabled=0; // Explicit activation on every newly opened game.
        config=loaded; active_title=title;
    }
    void reset_all() { for(auto& w:mirrors) if(auto m=w.lock()) m->reset(); }

    // serviceDispatch regenerates the request and would use our PID. Preserve
    // the original client's identity with Atmosphere's documented MITM PID tag.
    ::Result dispatch_aruid(::Service* service,uint32_t command,uint64_t aruid,uint64_t pid,::Service* object=nullptr) {
        SfDispatchParams params{};
        void* input=serviceMakeRequest(service,command,0,sizeof(aruid),true,
            params.buffer_attrs,params.buffers,0,nullptr,0,nullptr);
        std::memcpy(input,&aruid,sizeof(aruid));
        // HIPC PID is directly after its regular and special headers.
        uint64_t tagged=0xFFFE000000000000ULL|(pid&0x0000FFFFFFFFFFFFULL);
        std::memcpy(static_cast<char*>(armGetTls())+sizeof(HipcHeader)+sizeof(HipcSpecialHeader),&tagged,sizeof(tagged));
        ::Result rc=svcSendSyncRequest(service->session);
        if(R_SUCCEEDED(rc)) {
            void* data=nullptr;
            rc=serviceParseResponse(service,0,&data,object?1:0,object,params.out_handle_attrs,nullptr);
        }
        return rc;
    }
}

class Resource {
    ::Service service_{};
    std::shared_ptr<Mirror> mirror_;
public:
    Resource(::Service service,std::shared_ptr<Mirror> mirror):service_(service),mirror_(std::move(mirror)) {}
    ~Resource() { serviceClose(&service_); }
    ams::Result GetSharedMemoryHandle(ams::sf::OutCopyHandle out) {
        out.SetValue(mirror_->modified.handle,false); return ams::ResultSuccess();
    }
};
static_assert(ipc::IsIResource<Resource>);

class Hid : public ams::sf::MitmServiceImplBase {
public:
    using MitmServiceImplBase::MitmServiceImplBase;
    static bool ShouldMitm(const ams::sm::MitmProcessInfo& info) {
        // Game application IDs only: HOME, system applets and sysmodules bypass us.
        const auto id=static_cast<uint64_t>(info.program_id);
        return id>=0x0100000000010000ULL && id<0x0200000000000000ULL;
    }
    ams::Result CreateAppletResource(ams::sf::Out<ams::sf::SharedPointer<ipc::IResource>> out,ams::sf::ClientAppletResourceUserId aruid) {
        using namespace ams;
        std::scoped_lock guard(lock);
        auto slot=std::find_if(mirrors.begin(),mirrors.end(),[](auto& w){return w.expired();});
        if(slot==mirrors.end()) R_RETURN(Full);
        ::Service resource{};
        const auto pid=static_cast<uint64_t>(m_client_info.process_id);
        R_TRY(dispatch_aruid(m_forward_service.get(),0,static_cast<uint64_t>(aruid.GetValue()),pid,&resource));
        bool retain=false;
        ON_SCOPE_EXIT { if(!retain) serviceClose(&resource); };
        ::Handle handle=INVALID_HANDLE;
        R_TRY(serviceDispatch(&resource,0,.out_handle_attrs={SfOutHandleAttr_HipcCopy},.out_handles=&handle));
        auto mirror=std::make_shared<Mirror>();
        R_TRY(mirror->initialize(handle,static_cast<uint64_t>(m_client_info.program_id)));
        auto rc=dispatch_aruid(m_forward_service.get(),11,static_cast<uint64_t>(aruid.GetValue()),pid);
        if(R_FAILED(rc)) status.last_error=rc;
        if(active_title!=mirror->title_id) load_profile(mirror->title_id);
        const sf::cmif::DomainObjectId object_id{serviceGetObjectId(&resource)};
        out.SetValue(sf::CreateSharedObjectEmplaced<ipc::IResource,Resource>(resource,mirror),object_id);
        *slot=mirror; retain=true;
        R_SUCCEED();
    }
};
static_assert(ipc::IsIHid<Hid>);

class Control {
public:
    ams::Result GetConfig(const ams::sf::OutBuffer& out) {
        if(out.GetSize()!=sizeof(Config)) return BadInput;
        std::scoped_lock guard(lock); std::memcpy(out.GetPointer(),&config,sizeof(config)); return ams::ResultSuccess();
    }
    ams::Result SetConfig(const ams::sf::InBuffer& in) {
        if(in.GetSize()!=sizeof(Config)) return BadInput;
        Config next; std::memcpy(&next,in.GetPointer(),sizeof(next));
        if(!valid(next)) return BadInput;
        std::scoped_lock guard(lock); config=next; reset_all(); return ams::ResultSuccess();
    }
    ams::Result GetStatus(const ams::sf::OutBuffer& out) {
        if(out.GetSize()!=sizeof(Status)) return BadInput;
        std::scoped_lock guard(lock); std::memcpy(out.GetPointer(),&status,sizeof(status)); return ams::ResultSuccess();
    }
    ams::Result Pause(uint32_t paused) {
        if(paused>1) return BadInput;
        std::scoped_lock guard(lock);
        pause_until=paused?now_us()+1500000:0;
        if(!paused) reset_all();
        return ams::ResultSuccess();
    }
};
static_assert(ipc::IsIControl<Control>);

struct Options : ams::sf::hipc::DefaultServerManagerOptions {
    static constexpr size_t PointerBufferSize=0x1000;
    static constexpr size_t MaxDomains=8;
    static constexpr size_t MaxDomainObjects=64;
    static constexpr bool CanManageMitmServers=true;
};
class Manager : public ams::sf::hipc::ServerManager<2,Options,24> {
    ams::Result OnNeedsToAccept(int index,Server* server) override {
        using namespace ams;
        if(index!=0) R_RETURN(BadInput);
        std::shared_ptr<::Service> forward;
        sm::MitmProcessInfo info;
        server->AcknowledgeMitmSession(&forward,&info);
        R_RETURN(AcceptMitmImpl(server,sf::CreateSharedObjectEmplaced<ipc::IHid,Hid>(decltype(forward)(forward),info),forward));
    }
};
Manager manager;

void worker(void*) {
    while(true) {
        {
            std::scoped_lock guard(lock);
            status.session_count=0; status.title_id=0; status.touching=0; status.stick_x=status.stick_y=0;
            const auto now=now_us();
            const bool paused=now<pause_until;
            status.paused=paused;
            uint64_t buttons=0;
            for(auto& w:mirrors) if(auto m=w.lock()) buttons|=m->buttons();
            const bool held=(buttons&ToggleChord)==ToggleChord;
            if(held && !chord_was_held) chord_start=now;
            if(held && chord_start && now-chord_start>=800000) {
                config.enabled=!config.enabled; reset_all(); chord_start=0;
            }
            if(!held) chord_start=0;
            chord_was_held=held;
            for(auto& w:mirrors) if(auto m=w.lock()) {
                m->update(config,paused);
                ++status.session_count; status.title_id=m->title_id;
                status.updates=m->updates; status.touching=m->output.touching;
                status.stick_x=static_cast<int32_t>(m->output.x*32767);
                status.stick_y=static_cast<int32_t>(m->output.y*32767);
            }
            if(!status.session_count) { active_title=0; config.enabled=0; }
        }
        svcSleepThread(4000000); // 250 Hz; conversion uses elapsed time, not loop count.
    }
}
}

namespace ams {
namespace {
    alignas(os::MemoryPageSize) uint8_t heap[2*1024*1024];
    alignas(os::ThreadStackAlignment) uint8_t worker_stack[0x10000];
    os::ThreadType worker_thread;
}
namespace init {
    void InitializeSystemModule() { R_ABORT_UNLESS(sm::Initialize()); }
    void FinalizeSystemModule() {}
    void Startup() { InitializeAllocator(heap,sizeof(heap)); }
}
void Main() {
    fs::InitializeForSystem(); fs::SetEnabledAutoAbort(false);
    auto rc=fs::MountSdCard("sdmc");
    if(R_FAILED(rc)) tpnx::status.last_error=rc.GetValue();
    // libstratosphere accepts its 0..31 user-priority scale here and adds the
    // Horizon offset (28) internally. DefaultThreadPriority (16) therefore
    // creates the intended Horizon priority 44 thread. Passing 44 directly
    // becomes invalid priority 72 and aborts during boot.
    R_ABORT_UNLESS(os::CreateThread(&worker_thread,tpnx::worker,nullptr,worker_stack,sizeof(worker_stack),os::DefaultThreadPriority,3));
    os::StartThread(&worker_thread);
    R_ABORT_UNLESS(tpnx::manager.RegisterObjectForServer(sf::CreateSharedObjectEmplaced<tpnxipc::IControl,tpnx::Control>(),sm::ServiceName::Encode("tpnx:cfg"),4));
    R_ABORT_UNLESS(tpnx::manager.RegisterMitmServer<tpnx::Hid>(0,sm::ServiceName::Encode("hid")));
    tpnx::manager.LoopProcess();
}
}
extern "C" void* __libnx_alloc(size_t size) { return std::malloc(size); }
extern "C" void* __libnx_aligned_alloc(size_t align,size_t size) { return std::aligned_alloc(align,(size+align-1)&~(align-1)); }
extern "C" void __libnx_free(void* p) { std::free(p); }

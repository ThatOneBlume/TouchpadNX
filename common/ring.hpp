#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <type_traits>

namespace tpnx {
inline uint64_t acquire(const uint64_t& value) {
    return std::atomic_ref<uint64_t>(const_cast<uint64_t&>(value)).load(std::memory_order_acquire);
}
inline void release(uint64_t& target,uint64_t value) {
    std::atomic_ref<uint64_t>(target).store(value,std::memory_order_release);
}
template<class Cell> bool read_cell(const Cell& src, Cell& out) {
    const auto before=acquire(src.sampling_number);
    std::memcpy(&out.state,&src.state,sizeof(src.state));
    std::atomic_thread_fence(std::memory_order_acquire);
    const auto after=acquire(src.sampling_number);
    out.sampling_number=after;
    return before==after;
}
// Each destination uses its own ring cursor. Never copy an advertised source
// header first or rewrite a currently visible sample with a different value.
template<class Ring,class Transform> bool mirror_ring(Ring& dst,const Ring& src,Transform transform) {
    constexpr size_t capacity=std::extent_v<std::remove_reference_t<decltype(src.storage)>>;
    static_assert(capacity>1);
    const auto tail=acquire(src.header.tail), raw_count=acquire(src.header.count);
    if(tail>=capacity || raw_count>capacity) return false;
    const auto count=std::min<uint64_t>(raw_count,capacity-1);
    if(!count) { release(dst.header.count,0); return true; }
    using Cell=std::remove_cvref_t<decltype(src.storage[0])>;
    Cell snapshot[capacity]{};
    for(size_t i=0;i<count;++i) {
        const size_t index=(tail+capacity+1-count+i)%capacity;
        if(!read_cell(src.storage[index],snapshot[i])) return false;
        if(i && snapshot[i].state.sampling_number!=snapshot[i-1].state.sampling_number+1) return false;
    }
    if(acquire(src.header.tail)!=tail) return false;
    auto dst_count=acquire(dst.header.count);
    auto dst_tail=acquire(dst.header.tail);
    if(dst_tail>=capacity || dst_count>=capacity) return false;
    uint64_t last=dst_count ? dst.storage[dst_tail].state.sampling_number : 0;
    const auto newest=snapshot[count-1].state.sampling_number;
    if(dst_count && newest<last) { release(dst.header.count,0); dst_count=0; }
    for(size_t i=0;i<count;++i) {
        auto& cell=snapshot[i];
        const auto sequence=cell.state.sampling_number;
        if(dst_count && sequence<=last) continue;
        if(dst_count && sequence!=last+1) { release(dst.header.count,0); dst_count=0; }
        transform(cell.state,newest);
        const auto next=(dst_tail+1)%capacity;
        std::memcpy(&dst.storage[next].state,&cell.state,sizeof(cell.state));
        release(dst.storage[next].sampling_number,cell.sampling_number);
        dst.header.buffer_count=capacity;
        dst.header.unused=src.header.unused;
        release(dst.header.tail,next);
        dst_count=std::min<uint64_t>(dst_count+1,capacity-1);
        release(dst.header.count,dst_count);
        dst_tail=next; last=sequence;
    }
    return true;
}
template<class Ring> bool mirror_ring(Ring& dst,const Ring& src) {
    return mirror_ring(dst,src,[](auto&,uint64_t){});
}
}

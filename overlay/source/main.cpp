// SPDX-License-Identifier: GPL-2.0-only
#define TESLA_INIT_IMPL
#include <tesla.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include "core.hpp"

namespace {
constexpr const char* OverlayPath="sdmc:/switch/.overlays/TouchpadNX.ovl";
constexpr const char* HudArgument="--tpnx-hud";
constexpr const char* UiConfigPath="sdmc:/config/TouchpadNX/ui.ini";
constexpr uint64_t HudFrameDelayNs=100000000; // 10 Hz; pixels are redrawn only when state changes.

Service module{};
tpnx::Config config;
tpnx::Status status;
Result last_error=0;
uint64_t last_poll=0;
bool visible=false;
bool sd_mounted=false;
bool sdmc_ready=false;
uint32_t hud_redraw_frames=4;
bool hud_released_foreground=false;
enum class UiLanguage { English, Russian };
UiLanguage ui_language=UiLanguage::English;

const char* tr(const char* english,const char* russian) {
    return ui_language==UiLanguage::Russian?russian:english;
}
void load_ui_language() {
    ui_language=UiLanguage::English;
    if(!sdmc_ready) return;
    FILE* file=std::fopen(UiConfigPath,"rb");
    if(!file) return;
    char line[32]{};
    if(std::fgets(line,sizeof(line),file) && std::strstr(line,"language=ru")!=nullptr)
        ui_language=UiLanguage::Russian;
    std::fclose(file);
}
bool save_ui_language(UiLanguage next) {
    if(!sdmc_ready) return false;
    mkdir("sdmc:/config/TouchpadNX",0777);
    FILE* file=std::fopen(UiConfigPath,"wb");
    if(!file) return false;
    const char* value=next==UiLanguage::Russian?"language=ru\n":"language=en\n";
    bool okay=std::fwrite(value,1,std::strlen(value),file)==std::strlen(value);
    if(std::fflush(file)!=0) okay=false;
    if(std::fclose(file)!=0) okay=false;
    return okay;
}

struct PaletteEntry {
    const char* english;
    const char* russian;
    tsl::Color color;
};
constexpr std::array<PaletteEntry,static_cast<size_t>(tpnx::VisualColor::Count)> Palette{{
    {"Cyan","Бирюзовый",{0x2,0xD,0xB,0xF}},
    {"Green","Зелёный",{0x3,0xE,0x6,0xF}},
    {"Blue","Синий",{0x3,0x8,0xF,0xF}},
    {"Red","Красный",{0xF,0x3,0x3,0xF}},
    {"Orange","Оранжевый",{0xF,0x9,0x2,0xF}},
    {"Purple","Фиолетовый",{0xB,0x4,0xF,0xF}},
    {"White","Белый",{0xF,0xF,0xF,0xF}},
    {"Black","Чёрный",{0x0,0x0,0x0,0xF}},
}};

const PaletteEntry& palette_entry() {
    return Palette[static_cast<size_t>(config.visual_color)];
}
const char* palette_name() {
    const auto& entry=palette_entry();
    return tr(entry.english,entry.russian);
}
tsl::Color hud_color() {
    auto color=palette_entry().color;
    color.a=static_cast<u8>((config.visual_opacity*15+50)/100);
    return color;
}
std::string percent(uint32_t value) {
    char buffer[16]; std::snprintf(buffer,sizeof(buffer),"%u%%",value); return buffer;
}
std::string number(float value) {
    char buffer[24]; std::snprintf(buffer,sizeof(buffer),"%.2f",static_cast<double>(value)); return buffer;
}
void draw_rounded(tsl::gfx::Renderer* renderer,s32 x,s32 y,s32 width,s32 height,s32 radius,tsl::Color color) {
    if(width<=0 || height<=0 || color.a==0) return;
    radius=std::clamp(radius,0,std::min(width,height)/2);
    if(radius==0) {
        renderer->drawRect(x,y,width,height,color);
        return;
    }
    const float r=static_cast<float>(radius);
    for(s32 row=0;row<height;++row) {
        s32 inset=0;
        if(row<radius) {
            const float dy=r-(static_cast<float>(row)+0.5f);
            inset=static_cast<s32>(std::ceil(r-std::sqrt(std::max(0.0f,r*r-dy*dy))));
        } else if(row>=height-radius) {
            const float dy=(static_cast<float>(row)+0.5f)-static_cast<float>(height-radius);
            inset=static_cast<s32>(std::ceil(r-std::sqrt(std::max(0.0f,r*r-dy*dy))));
        }
        renderer->drawRect(x+inset,y+row,std::max(0,width-2*inset),1,color);
    }
}

bool connect() {
    if(serviceIsActive(&module)) return true;
    const SmServiceName name=smEncodeName("tpnx:cfg");
    u8 exists=0;
    auto rc=tipcDispatchInOut(smGetServiceSessionTipc(),65100,name,exists);
    if(R_FAILED(rc) || !exists) { last_error=R_FAILED(rc)?rc:MAKERESULT(420,3); return false; }
    last_error=smGetService(&module,"tpnx:cfg");
    return R_SUCCEEDED(last_error);
}
bool get_config() {
    if(!connect()) return false;
    tpnx::Config next;
    auto rc=serviceDispatch(&module,0,.buffer_attrs={SfBufferAttr_HipcMapAlias|SfBufferAttr_Out},.buffers={{&next,sizeof(next)}});
    last_error=rc;
    if(R_FAILED(rc) || !tpnx::valid(next)) return false;
    config=next;
    return true;
}
bool get_status() {
    if(!connect()) return false;
    auto rc=serviceDispatch(&module,2,.buffer_attrs={SfBufferAttr_HipcMapAlias|SfBufferAttr_Out},.buffers={{&status,sizeof(status)}});
    last_error=rc;
    if(R_FAILED(rc)) serviceClose(&module);
    return R_SUCCEEDED(rc);
}
bool set_config() {
    if(!connect() || !tpnx::valid(config)) return false;
    last_error=serviceDispatch(&module,1,.buffer_attrs={SfBufferAttr_HipcMapAlias|SfBufferAttr_In},.buffers={{&config,sizeof(config)}});
    return R_SUCCEEDED(last_error);
}
void pause(bool paused) {
    if(!connect()) return;
    uint32_t flag=paused;
    last_error=serviceDispatchIn(&module,3,flag);
}
bool save(bool per_game) {
    if(!sdmc_ready || (per_game && !status.title_id)) return false;
    mkdir("sdmc:/config/TouchpadNX",0777);
    mkdir("sdmc:/config/TouchpadNX/profiles",0777);
    char path[128];
    if(per_game) std::snprintf(path,sizeof(path),"sdmc:/config/TouchpadNX/profiles/%016llX.bin",static_cast<unsigned long long>(status.title_id));
    else std::snprintf(path,sizeof(path),"sdmc:/config/TouchpadNX/default.bin");
    std::string temp=std::string(path)+".tmp";
    FILE* file=std::fopen(temp.c_str(),"wb");
    if(!file) return false;
    auto stored=config; stored.enabled=0;
    bool okay=std::fwrite(&stored,1,sizeof(stored),file)==sizeof(stored);
    if(std::fflush(file)!=0) okay=false;
    if(std::fclose(file)!=0) okay=false;
    if(!okay) return false;
    return std::rename(temp.c_str(),path)==0;
}

class Guide : public tsl::Gui {
public:
    tsl::elm::Element* createUI() override {
        auto* frame=new tsl::elm::OverlayFrame("TouchpadNX",tr("How to use","Как пользоваться"));
        auto* list=new tsl::elm::List();

        list->addItem(new tsl::elm::CategoryHeader(tr("Quick start","Быстрый старт")));
        list->addItem(new tsl::elm::ListItem(tr("1. Start a game","1. Запустите игру")));
        list->addItem(new tsl::elm::ListItem(tr("2. Enable Touchpad","2. Включите «Тачпад»")));
        list->addItem(new tsl::elm::ListItem(tr("3. Select a mode","3. Выберите режим")));
        list->addItem(new tsl::elm::ListItem(tr("4. Configure the zone","4. Настройте область")));
        list->addItem(new tsl::elm::ListItem(tr("5. Select Show zone","5. Нажмите «Показать зону»")));

        list->addItem(new tsl::elm::CategoryHeader(tr("Modes","Режимы")));
        list->addItem(new tsl::elm::ListItem("Trackpad",tr("Swipe your finger","Ведите пальцем")));
        list->addItem(new tsl::elm::ListItem("Virtual Stick",tr("Drag from touch start","Тяните от старта")));
        list->addItem(new tsl::elm::ListItem(tr("Aiming with ZL","Прицеливание с ZL"),tr("Slower","Медленнее")));
        list->addItem(new tsl::elm::ListItem(tr("Physical R-stick","Физический R-стик"),tr("Has priority","Имеет приоритет")));

        list->addItem(new tsl::elm::CategoryHeader(tr("On-screen zone","Зона на экране")));
        list->addItem(new tsl::elm::ListItem(tr("Opacity 0%","Плотность 0%"),tr("Zone is hidden","Зона скрыта")));
        list->addItem(new tsl::elm::ListItem(tr("Open Ultrahand","Открыть Ultrahand"),"ZL + ZR + ↓"));
        list->addItem(new tsl::elm::ListItem(tr("Opening Ultrahand","При открытии Ultrahand"),tr("Closes the zone","Зона закроется")));
        list->addItem(new tsl::elm::ListItem(tr("Restore the zone","Вернуть зону"),tr("Show zone","«Показать зону»")));

        list->addItem(new tsl::elm::CategoryHeader(tr("Buttons","Кнопки")));
        list->addItem(new tsl::elm::ListItem("← / →",tr("Adjust values","Меняют значения")));
        list->addItem(new tsl::elm::ListItem("A",tr("Select / increase","Выбрать / увеличить")));
        list->addItem(new tsl::elm::ListItem("B",tr("Back","Назад")));
        list->addItem(new tsl::elm::ListItem(tr("L + R + −, hold 0.8 s","L + R + −, 0,8 с"),tr("Touchpad on / off","Тачпад вкл / выкл")));

        list->addItem(new tsl::elm::CategoryHeader(tr("Profiles","Профили")));
        list->addItem(new tsl::elm::ListItem(tr("Save for game","Сохранить для игры"),tr("Current game only","Только эта игра")));
        list->addItem(new tsl::elm::ListItem(tr("Save as default","Сохранить по умолчанию"),tr("For other games","Для остальных игр")));

        frame->setContent(list);
        return frame;
    }
};

class Menu : public tsl::Gui {
    tsl::elm::ListItem* state_=nullptr;
    std::vector<std::pair<tsl::elm::ListItem*,float tpnx::Config::*>> numeric_;

    void refresh_numeric() {
        for(auto& entry:numeric_) entry.first->setValue(number(config.*entry.second));
    }
    void add_range(tsl::elm::List* list,const char* label,float tpnx::Config::*member,float low,float high,float step) {
        auto* item=new tsl::elm::ListItem(label,number(config.*member));
        item->setClickListener([=,this](u64 keys){
            if(!(keys&(HidNpadButton_A|HidNpadButton_Left|HidNpadButton_Right))) return false;
            auto old=config;
            config.*member=std::clamp(config.*member+((keys&HidNpadButton_Left)?-step:step),low,high);
            config.x=std::min(config.x,1280-config.width);
            config.y=std::min(config.y,720-config.height);
            if(!set_config()) config=old;
            refresh_numeric();
            return true;
        });
        numeric_.push_back({item,member});
        list->addItem(item);
    }
    void toggle(tsl::elm::List* list,const char* label,uint32_t tpnx::Config::*member) {
        auto* item=new tsl::elm::ToggleListItem(label,config.*member!=0,tr("On","Вкл"),tr("Off","Выкл"));
        item->setStateChangedListener([=](bool on){
            auto old=config; config.*member=on;
            if(!set_config()) { config=old; item->setState(config.*member!=0); }
        });
        list->addItem(item);
    }
public:
    tsl::elm::Element* createUI() override {
        load_ui_language();
        get_config();
        get_status();
        auto* frame=new tsl::elm::OverlayFrame("TouchpadNX","0.3.2 experimental");
        auto* list=new tsl::elm::List();
        auto* language=new tsl::elm::ListItem(tr("Language","Язык"),ui_language==UiLanguage::English?"English":"Русский");
        language->setClickListener([language](u64 keys){
            if(!(keys&HidNpadButton_A)) return false;
            const auto next=ui_language==UiLanguage::English?UiLanguage::Russian:UiLanguage::English;
            if(!save_ui_language(next)) {
                language->setValue(tr("Save failed","Не удалось"));
                return true;
            }
            language->setValue(tr("Saved · press B","Сохранено · нажмите B"));
            return true;
        });
        list->addItem(language);
        state_=new tsl::elm::ListItem(tr("Connection","Подключение"),serviceIsActive(&module)?tr("Available","Есть"):tr("Module unavailable","Нет модуля"));
        list->addItem(state_);
        auto* guide=new tsl::elm::ListItem(tr("How to use","Как пользоваться"),tr("Open","Открыть"));
        guide->setClickListener([](u64 keys){
            if(!(keys&HidNpadButton_A)) return false;
            tsl::changeTo<Guide>();
            return true;
        });
        list->addItem(guide);
        if(!serviceIsActive(&module)) {
            list->addItem(new tsl::elm::ListItem(tr("Restart Switch after installation","Перезагрузите Switch после установки")));
            frame->setContent(list); return frame;
        }
        toggle(list,tr("Touchpad","Тачпад"),&tpnx::Config::enabled);
        auto* mode=new tsl::elm::ListItem(tr("Mode","Режим"),config.mode==tpnx::Mode::Trackpad?"Trackpad":"Virtual Stick");
        mode->setClickListener([mode](u64 keys){
            if(!(keys&HidNpadButton_A)) return false;
            config.mode=config.mode==tpnx::Mode::Trackpad?tpnx::Mode::VirtualStick:tpnx::Mode::Trackpad;
            set_config(); mode->setValue(config.mode==tpnx::Mode::Trackpad?"Trackpad":"Virtual Stick"); return true;
        });
        list->addItem(mode);
        list->addItem(new tsl::elm::CustomDrawer([](tsl::gfx::Renderer* renderer,s32 x,s32 y,s32 width,s32){
            const float scale=(width-20)/1280.0f;
            renderer->drawRect(x+10,y+8,width-20,static_cast<int>(720*scale),tsl::Color{0x3,0x3,0x3,0xF});
            const s32 zone_x=x+10+static_cast<s32>(config.x*scale);
            const s32 zone_y=y+8+static_cast<s32>(config.y*scale);
            const s32 zone_w=std::max(1,static_cast<s32>(config.width*scale));
            const s32 zone_h=std::max(1,static_cast<s32>(config.height*scale));
            auto color=hud_color();
            if(color.a==0) color.a=4;
            draw_rounded(renderer,zone_x,zone_y,zone_w,zone_h,std::max(2,static_cast<s32>(28*scale)),color);
        }),210);

        list->addItem(new tsl::elm::CategoryHeader(tr("In-game display","Отображение в игре")));
        auto* opacity=new tsl::elm::ListItem(tr("Zone opacity","Плотность зоны"),percent(config.visual_opacity));
        opacity->setClickListener([opacity](u64 keys){
            if(!(keys&(HidNpadButton_A|HidNpadButton_Left|HidNpadButton_Right))) return false;
            auto old=config;
            if(keys&HidNpadButton_Left) config.visual_opacity=config.visual_opacity>=5?config.visual_opacity-5:0;
            else config.visual_opacity=std::min(100U,config.visual_opacity+5);
            if(!set_config()) config=old;
            opacity->setValue(percent(config.visual_opacity));
            return true;
        });
        list->addItem(opacity);
        auto* color=new tsl::elm::ListItem(tr("Color","Цвет"),palette_name());
        color->setClickListener([color](u64 keys){
            if(!(keys&(HidNpadButton_A|HidNpadButton_Left|HidNpadButton_Right))) return false;
            auto old=config;
            const uint32_t count=static_cast<uint32_t>(tpnx::VisualColor::Count);
            uint32_t value=static_cast<uint32_t>(config.visual_color);
            value=(keys&HidNpadButton_Left)?(value+count-1)%count:(value+1)%count;
            config.visual_color=static_cast<tpnx::VisualColor>(value);
            if(!set_config()) config=old;
            color->setValue(palette_name());
            return true;
        });
        list->addItem(color);
        auto* show_hud=new tsl::elm::ListItem(tr("Show zone in game","Показать зону в игре"),tr("Launch","Запустить"));
        show_hud->setClickListener([show_hud](u64 keys){
            if(!(keys&HidNpadButton_A)) return false;
            if(!config.enabled) {
                show_hud->setValue(tr("Enable Touchpad first","Сначала включите тачпад"));
                return true;
            }
            if(config.visual_opacity==0) {
                show_hud->setValue(tr("Zone opacity is 0%","Плотность зоны 0%"));
                return true;
            }
            tsl::setNextOverlay(OverlayPath,HudArgument);
            tsl::Overlay::get()->close();
            return true;
        });
        list->addItem(show_hud);

        list->addItem(new tsl::elm::CategoryHeader(tr("Zone · ← / → adjust values","Зона · ← / → меняют значение")));
        auto* side=new tsl::elm::ListItem(tr("Move zone left / right","Перенести зону влево / вправо"));
        side->setClickListener([this](u64 keys){
            if(!(keys&HidNpadButton_A)) return false;
            auto old=config;
            config.x=config.x>640 ? 20 : std::max(0.0f,1260-config.width);
            if(!set_config()) config=old;
            refresh_numeric();
            return true;
        });
        list->addItem(side);
        add_range(list,tr("Width","Ширина"),&tpnx::Config::width,80,1280,20);
        add_range(list,tr("Height","Высота"),&tpnx::Config::height,80,720,20);
        add_range(list,tr("Position X","Положение X"),&tpnx::Config::x,0,1200,20);
        add_range(list,tr("Position Y","Положение Y"),&tpnx::Config::y,0,640,20);
        list->addItem(new tsl::elm::CategoryHeader(tr("Movement","Движение")));
        add_range(list,tr("Sensitivity X","Чувствительность X"),&tpnx::Config::sensitivity_x,0.1f,5,0.1f);
        add_range(list,tr("Sensitivity Y","Чувствительность Y"),&tpnx::Config::sensitivity_y,0.1f,5,0.1f);
        add_range(list,tr("Acceleration","Ускорение"),&tpnx::Config::acceleration,0,2,0.1f);
        add_range(list,tr("Smoothing, ms","Сглаживание, мс"),&tpnx::Config::smoothing_ms,0,50,2);
        add_range(list,tr("Motion threshold, px","Порог движения, px"),&tpnx::Config::motion_deadzone,0,8,0.25f);
        add_range(list,tr("Aiming with ZL","Прицеливание с ZL"),&tpnx::Config::ads_multiplier,0.1f,2,0.1f);
        add_range(list,tr("Full-stick speed","Скорость полного стика"),&tpnx::Config::full_scale_speed,100,5000,100);
        add_range(list,tr("Virtual Stick radius","Радиус Virtual Stick"),&tpnx::Config::stick_radius,20,300,10);
        toggle(list,tr("Invert Y","Инверсия Y"),&tpnx::Config::invert_y);
        toggle(list,tr("Short tap → R3","Короткое касание → R3"),&tpnx::Config::tap_r3);
        toggle(list,tr("Hide touches from game","Скрывать касания от игры"),&tpnx::Config::consume_touch);
        auto* target=new tsl::elm::ListItem(tr("Controller","Контроллер"),config.target_slot==8?tr("Handheld","Портативный"):tr("Player 1","Игрок 1"));
        target->setClickListener([target](u64 keys){
            if(!(keys&HidNpadButton_A)) return false;
            config.target_slot=config.target_slot==8?0:8; set_config();
            target->setValue(config.target_slot==8?tr("Handheld","Портативный"):tr("Player 1","Игрок 1")); return true;
        });
        list->addItem(target);
        list->addItem(new tsl::elm::CategoryHeader(tr("Profile","Профиль")));
        for(bool per_game:{true,false}) {
            auto* item=new tsl::elm::ListItem(per_game?tr("Save for game","Сохранить для игры"):tr("Save as default","Сохранить по умолчанию"));
            item->setClickListener([item,per_game](u64 keys){
                if(!(keys&HidNpadButton_A)) return false;
                item->setValue(save(per_game)?tr("Saved","Сохранено"):tr("Failed","Не удалось")); return true;
            });
            list->addItem(item);
        }
        list->addItem(new tsl::elm::ListItem(tr("L + R + − (hold 0.8 s)","L + R + − (0,8 с)"),tr("On / off","Вкл / выкл")));
        list->addItem(new tsl::elm::ListItem(tr("Ultrahand combo closes the HUD","Комбо Ultrahand закрывает HUD")));
        frame->setContent(list);
        return frame;
    }
    void update() override {
        const auto now=armTicksToNs(armGetSystemTick())/1000000;
        if(now-last_poll<400) return;
        last_poll=now;
        if(connect()) {
            if(get_status() && visible) pause(true);
        }
        if(state_) {
            if(serviceIsActive(&module) && status.last_error) {
                char error[24]; std::snprintf(error,sizeof(error),tr("Error %08X","Ошибка %08X"),status.last_error); state_->setValue(error);
            } else state_->setValue(serviceIsActive(&module)?(status.session_count?tr("Game connected","Игра подключена"):tr("Open a game","Откройте игру")):tr("Module unavailable","Нет модуля"));
        }
    }
};

class SettingsOverlay : public tsl::Overlay {
    void initServices() override {
        sd_mounted=false;
        sdmc_ready=false;
        struct stat root{};
        if(stat("sdmc:/",&root)==0) {
            sdmc_ready=true;
        } else {
            sd_mounted=R_SUCCEEDED(fsdevMountSdmc());
            sdmc_ready=sd_mounted || stat("sdmc:/",&root)==0;
        }
        connect();
    }
    void exitServices() override {
        if(serviceIsActive(&module)) { pause(false); serviceClose(&module); }
        if(sd_mounted) {
            fsdevUnmountDevice("sdmc");
            sd_mounted=false;
        }
        sdmc_ready=false;
    }
    void onShow() override { visible=true; pause(true); }
    void onHide() override { visible=false; pause(false); }
    std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<Menu>(); }
};

bool hud_is_visible() {
    return config.enabled && config.visual_opacity>0 && status.session_count>0;
}
class HudElement : public tsl::elm::Element {
public:
    void draw(tsl::gfx::Renderer* renderer) override {
        if(hud_redraw_frames!=0) {
            renderer->fillScreen(tsl::Color{0,0,0,0});
            if(hud_is_visible()) {
                // The HUD framebuffer is half resolution in both axes. Its layer is scaled
                // back to the 1920x1080 screen, which keeps memory use safely below the
                // applet heap limit even for a full-height zone.
                const s32 framebuffer_width=tsl::cfg::FramebufferWidth;
                const s32 framebuffer_height=tsl::cfg::FramebufferHeight;
                const float scale=static_cast<float>(framebuffer_width)/1280.0f;
                const s32 x=std::clamp(static_cast<s32>(std::lround(config.x*scale)),0,framebuffer_width-1);
                const s32 width=std::min(static_cast<s32>(std::lround(config.width*scale)),framebuffer_width-x);
                const s32 height=framebuffer_height;
                draw_rounded(renderer,x,0,width,height,std::min(14,std::min(width,height)/2),hud_color());
            }
            --hud_redraw_frames;
        }
        // Persistent monitor overlays return controller focus only after their
        // first draw. Doing the same avoids dropping the layer before it exists.
        if(!hud_released_foreground) {
            hud_released_foreground=true;
            tsl::hlp::requestForeground(false);
        }
    }
    void layout(u16,u16,u16,u16) override {}
};
class HudGui : public tsl::Gui {
    bool was_visible_=false;
    uint32_t old_opacity_=0;
    tpnx::VisualColor old_color_=tpnx::VisualColor::Count;
public:
    tsl::elm::Element* createUI() override {
        was_visible_=hud_is_visible();
        old_opacity_=config.visual_opacity;
        old_color_=config.visual_color;
        return new HudElement();
    }
    void update() override {
        get_config();
        get_status();
        // Independent escape hatch: the sysmodule's L+R+Minus toggle remains
        // available even when an overlay loader combo is configured elsewhere.
        if(!config.enabled || status.session_count==0) {
            tsl::Overlay::get()->close();
            return;
        }
        const bool now_visible=hud_is_visible();
        if(now_visible!=was_visible_ || config.visual_opacity!=old_opacity_ || config.visual_color!=old_color_) {
            hud_redraw_frames=4;
            was_visible_=now_visible;
            old_opacity_=config.visual_opacity;
            old_color_=config.visual_color;
        }
    }
};
class HudOverlay : public tsl::Overlay {
    void initServices() override { connect(); }
    void exitServices() override { if(serviceIsActive(&module)) serviceClose(&module); }
    void onShow() override {
        visible=true;
        pause(false);
    }
    void onHide() override {
        visible=false;
        close();
    }
    std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<HudGui>(); }
};
}

int main(int argc,char** argv) {
    bool hud=false;
    for(int i=0;i<argc;++i) if(strcasecmp(argv[i],HudArgument)==0) hud=true;
    if(!hud) return tsl::loop<SettingsOverlay>(argc,argv);

    smInitialize();
    get_config();
    get_status();
    smExit();
    const float output_scale=1.5f;
    const long logical_height=std::clamp(std::lround(config.height),80L,720L);
    const long layer_height=std::clamp(std::lround(logical_height*output_scale),1L,1080L);
    // A full-width strip follows the layout used by proven persistent monitor
    // overlays. Rendering it at half resolution and scaling the layer back to
    // 1920x1080 cuts framebuffer memory by 4x, preventing loader OOM crashes.
    tsl::cfg::FramebufferWidth=640;
    tsl::cfg::FramebufferHeight=static_cast<u16>(std::max(1L,std::lround(logical_height*0.5f)));
    tsl::cfg::LayerWidth=1920;
    tsl::cfg::LayerHeight=static_cast<u16>(layer_height);
    tsl::cfg::LayerPosX=0;
    tsl::cfg::LayerPosY=static_cast<u16>(std::clamp(std::lround(config.y*output_scale),0L,1080L-layer_height));
    tsl::cfg::InputEnabled=false;
    tsl::cfg::FrameDelayNs=HudFrameDelayNs;
    tsl::cfg::FramebufferCount=2;
    return tsl::loop<HudOverlay>(argc,argv);
}

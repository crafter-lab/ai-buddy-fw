/* ai-buddy launcher apps v0.2 (2026-12-02): Asistente + roster Pana / Grok Bot / Cue / Instinct / OpenBot / Orca / T3 Code */
#pragma once
#include "systems/phone/esp_brookesia_phone_app.hpp"
#include "lvgl.h"

namespace ai_buddy {

/* Hand the device to xiaozhi (ota_0). agent_id == "" means plain xiaozhi. Must be called from the LVGL task
 * (with the LVGL lock held); the flash work runs in a static task whose stack is in internal DRAM and which
 * never calls LVGL. Results are picked up by a per-screen poll timer. */
void handoff_to_xiaozhi(const char *agent_id);

class AsistenteApp: public esp_brookesia::systems::phone::App {
public:
    static AsistenteApp *requestInstance();
    bool run(void) override;
    bool back(void) override;
private:
    AsistenteApp();
    static AsistenteApp *_instance;
};

struct AgentInfo {
    const char *id;          /* stored in nvs_ext/ai_buddy/agent */
    const char *name;
    const char *role;
    const lv_image_dsc_t *icon;
    uint32_t accent;
    bool pana_sprite;        /* true: real Pana sprite per state */
};

class AgentApp: public esp_brookesia::systems::phone::App {
public:
    bool run(void) override;
    bool back(void) override;
    bool close(void) override;
protected:
    explicit AgentApp(const AgentInfo &info);
private:
    static void onAvatarTap(lv_event_t *e);
    static void onTalk(lv_event_t *e);
    void applyState();
    const AgentInfo _info;
    lv_obj_t *_avatar = nullptr;
    lv_obj_t *_state_label = nullptr;
    lv_obj_t *_status = nullptr;
    int _state = 0;
};

/* Ajustes (0.3.0-base): Wi-Fi, Pantalla, Sonido, Acerca de */
class SettingsApp: public esp_brookesia::systems::phone::App {
public:
    static SettingsApp *requestInstance();
    bool run(void) override;
    bool back(void) override;
    bool close(void) override;
#if AB_V6_FLOW
    enum class Page { MENU, WIFI, PASSWORD, SAVED, DISPLAY, LOCK, SOUND, COLOR, LANGUAGE, UPDATE, ABOUT, GYRO, GYRO_CAL, STORAGE, STORAGE_DETAIL };
#else
    enum class Page { MENU, WIFI, PASSWORD, SAVED, DISPLAY, LOCK, SOUND, COLOR, LANGUAGE, UPDATE, ABOUT, STORAGE, STORAGE_DETAIL };
#endif
    void show(Page p);
private:
    SettingsApp();
    static SettingsApp *_instance;
    static void pollCb(lv_timer_t *t);
    void buildMenu(); void buildWifi(); void buildPassword(); void buildSaved();
    void buildDisplay(); void buildLock(); void buildColor(); void buildLanguage(); void buildSound(); void buildUpdate(); void buildAbout();
    void buildStorage(); void buildStorageDetail();
#if AB_V6_FLOW
    void buildGyro(); void buildGyroCal();
#endif
    void refreshWifiList(); void refreshWifiStatus();
    lv_obj_t *_page = nullptr;
    lv_obj_t *_status = nullptr;     /* per-page status label (may be null) */
    lv_obj_t *_list = nullptr;
    lv_obj_t *_ta = nullptr;
    lv_obj_t *_sw = nullptr;
    Page _cur = Page::MENU;
    uint32_t _seen_gen = 0;
    uint32_t _usage_gen = 0;   /* Almacenamiento: last drawn scan */
    uint32_t _usage_ticks = 0;
    uint32_t _ota_gen = 0;     /* Actualizacion: last drawn OTA status generation */
    int _ota_state = -1;
    lv_obj_t *_ota_bar = nullptr;
    lv_obj_t *_ota_pct = nullptr;
    char _target[33] = {};
};

#define AB_DECLARE_AGENT(Cls) \
    class Cls: public AgentApp { public: static Cls *requestInstance(); private: Cls(); static Cls *_instance; };
AB_DECLARE_AGENT(PanaApp)
AB_DECLARE_AGENT(GrokBotApp)
AB_DECLARE_AGENT(CueApp)
AB_DECLARE_AGENT(InstinctApp)
AB_DECLARE_AGENT(OpenBotApp)
AB_DECLARE_AGENT(OrcaApp)
AB_DECLARE_AGENT(T3CodeApp)

} // namespace ai_buddy

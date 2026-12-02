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

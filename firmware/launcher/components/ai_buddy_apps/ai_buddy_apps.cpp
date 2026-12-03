/* ai-buddy launcher apps v0.2 (2026-12-02). Placeholders: agent states are local demo states, not live data.
 * Pana sprite and state labels from pana-companion (MIT, (c) 2026 Pana Companion contributors).
 * Font: Hanken Grotesk (SIL OFL 1.1). */
#include <cstdio>
#include <cstring>
#include "esp_ota_ops.h"
#include "ab_boot.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AiBuddy"
#include "esp_lib_utils.h"
#include "ai_buddy_apps.hpp"
#include "ab_system.hpp"
#include "ab_icons.h"

extern "C" {
extern const lv_image_dsc_t ab_icon_pana_112, ab_icon_grokbot_112, ab_icon_cue_112,
       ab_icon_instinct_112, ab_icon_openbot_112, ab_icon_orca_112, ab_icon_t3code_112;
extern const lv_image_dsc_t *const ab_pana_states[16];
}
LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)

using namespace esp_brookesia;

namespace ai_buddy {

static constexpr const char *kNvsPart = "nvs_ext";   /* NEVER "nvs" */
static constexpr const char *kNvsNs = "ai_buddy";

/* pana-companion state order and Spanish labels (tools/make_avatar.py ESTADOS/ROTULO) */
static const char *const kStates[16] = {"Listo", "Te escucho", "Pensando", "Hablando", "Trabajando", "Hecho", "Hola",
    "Tengo una duda", "Leyendo", "Escribiendo", "Buscando", "Ejecutando", "¿Me autorizas?", "Revisar error",
    "Conectando", "Descansando"};
static const uint32_t kStateColor[16] = {0x50E4D2, 0xFF5A78, 0xA88BFA, 0x50E4D2, 0xFFB020, 0x5CF08A, 0x50E4D2, 0xFFD780,
    0x7AA8FF, 0x7AA8FF, 0xFFB020, 0x5CF08A, 0xFFD780, 0xFF6A6A, 0xFFB020, 0x78829A};

/* ---------------------------------------------------------------- handoff (launcher -> xiaozhi)
 * COUNCIL-L1 O1/O2: the flash task never touches LVGL. It only fills s_req; each screen polls it with an
 * lv_timer created in run() (recorded by Brookesia and deleted on close, so no dangling label pointers). */
struct HandoffReq { char agent[16]; char msg[112]; volatile bool done; volatile bool failed; };
static HandoffReq s_req;
static volatile bool s_busy = false;
static portMUX_TYPE s_req_mux = portMUX_INITIALIZER_UNLOCKED;   /* COUNCIL-B2 #6: s_req/s_busy publication */
/* COUNCIL-B1 #1/#7: the job runs on ab_system's flash worker (internal-DRAM stack) and clears s_busy itself. */

static esp_err_t store_agent(const char *agent)
{
    esp_err_t err = nvs_flash_init_partition(kNvsPart);
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_UTILS_LOGW("nvs_ext needs format (%s): erasing ONLY nvs_ext", esp_err_to_name(err));
        ESP_ERROR_CHECK_WITHOUT_ABORT(nvs_flash_erase_partition(kNvsPart));
        err = nvs_flash_init_partition(kNvsPart);
    }
    if (err != ESP_OK) { return err; }
    nvs_handle_t h;
    err = nvs_open_from_partition(kNvsPart, kNvsNs, NVS_READWRITE, &h);
    if (err != ESP_OK) { return err; }
    uint32_t seq = 0;
    nvs_get_u32(h, "agent_seq", &seq);                       /* missing key -> 0 */
    err = nvs_set_str(h, "agent", agent);
    if (err == ESP_OK) { err = nvs_set_u32(h, "agent_seq", seq + 1); }
    if (err == ESP_OK) { err = nvs_set_u8(h, "agent_pending", agent[0] ? 1 : 0); }   /* xiaozhi clears it */
    if (err == ESP_OK) { err = nvs_commit(h); }
    nvs_close(h);
    return err;
}

static void handoff_job(void *)
{
    HandoffReq *r = &s_req;
    const esp_partition_t *ota0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
    esp_app_desc_t desc = {};
    esp_err_t err = ESP_ERR_NOT_FOUND;
    if (ota0 == nullptr) {
        snprintf(r->msg, sizeof(r->msg), "No hay partición ota_0");
    } else if ((err = esp_ota_get_partition_description(ota0, &desc)) != ESP_OK) {
        snprintf(r->msg, sizeof(r->msg), "ota_0 sin app válida (%s)", esp_err_to_name(err));
    } else if ((err = store_agent(r->agent)) != ESP_OK) {
        snprintf(r->msg, sizeof(r->msg), "No se pudo guardar el agente (%s)", esp_err_to_name(err));
    } else {
        ESP_UTILS_LOGI("agent='%s' -> ota_0 @0x%" PRIx32 " %s %s (IDF %s)", r->agent, ota0->address,
                       desc.project_name, desc.version, desc.idf_ver);
        err = ab_boot_select_app(ota0);   /* #8 Design X: pre-erase otadata, then select ota_0 (ab_boot.c) */
        if (err == ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(300));
            ab_boot_arm_handoff_token();   /* Y-lite: right before the reset, no gap (no-op unless AB_BOOT_YLITE) */
            esp_restart();
        }
        snprintf(r->msg, sizeof(r->msg), "No se pudo cambiar el arranque (%s)", esp_err_to_name(err));
    }
    ESP_UTILS_LOGE("%s", r->msg);
    taskENTER_CRITICAL(&s_req_mux);
    r->failed = true;
    r->done = true;
    s_busy = false;
    taskEXIT_CRITICAL(&s_req_mux);
}

void handoff_to_xiaozhi(const char *agent_id)
{
    taskENTER_CRITICAL(&s_req_mux);
    if (s_busy) { taskEXIT_CRITICAL(&s_req_mux); return; }
    s_busy = true;
    memset(&s_req, 0, sizeof(s_req));
    strlcpy(s_req.agent, agent_id ? agent_id : "", sizeof(s_req.agent));
    taskEXIT_CRITICAL(&s_req_mux);
    if (!ai_buddy::sys::flash_post(handoff_job, nullptr)) {
        taskENTER_CRITICAL(&s_req_mux);
        strlcpy(s_req.msg, "Sistema ocupado, intenta otra vez", sizeof(s_req.msg));
        s_req.failed = true;
        s_req.done = true;
        s_busy = false;
        taskEXIT_CRITICAL(&s_req_mux);
    }
}

/* Poll timer (one per screen, created in run()): shows the error and re-enables retries. */
static void handoff_poll_cb(lv_timer_t *t)
{
    char msg[sizeof(s_req.msg)];
    bool failed;
    taskENTER_CRITICAL(&s_req_mux);
    if (!s_req.done) { taskEXIT_CRITICAL(&s_req_mux); return; }
    memcpy(msg, s_req.msg, sizeof(msg)); msg[sizeof(msg) - 1] = 0;
    failed = s_req.failed;
    s_req.done = false;
    taskEXIT_CRITICAL(&s_req_mux);
    auto *label = static_cast<lv_obj_t *>(lv_timer_get_user_data(t));
    if (failed && label) {
        lv_label_set_text_fmt(label, "%s", msg);
        lv_obj_set_style_text_color(label, lv_color_hex(0xF87171), 0);
    }
}

static lv_obj_t *mk_label(lv_obj_t *parent, const char *txt, const lv_font_t *font, uint32_t color, int y)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, y);
    return l;
}

/* ---------------------------------------------------------------- Asistente */
AsistenteApp *AsistenteApp::_instance = nullptr;
AsistenteApp *AsistenteApp::requestInstance() { if (!_instance) { _instance = new AsistenteApp(); } return _instance; }
AsistenteApp::AsistenteApp(): App("Asistente", &ab_icon_asistente_112, true, false, false) {}

static void asistente_timer_cb(lv_timer_t *)
{
    handoff_to_xiaozhi("");
}

bool AsistenteApp::run(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_t *img = lv_image_create(scr);
    lv_image_set_src(img, &ab_icon_asistente_112);
    lv_obj_align(img, LV_ALIGN_CENTER, 0, -70);
    mk_label(scr, "Asistente", &ab_font_hanken_30, 0xFFFFFF, 20);
    lv_obj_t *status = mk_label(scr, "Abriendo el asistente…", &ab_font_hanken_16, 0x9CA3AF, 64);
    lv_obj_set_width(status, 320);
    lv_label_set_long_mode(status, LV_LABEL_LONG_WRAP);
    lv_timer_t *t = lv_timer_create(asistente_timer_cb, 600, nullptr);
    lv_timer_set_repeat_count(t, 1);
    lv_timer_create(handoff_poll_cb, 200, status);
    return true;
}

bool AsistenteApp::back(void) { return notifyCoreClosed(); }

/* ---------------------------------------------------------------- Agents */
AgentApp::AgentApp(const AgentInfo &info): App(info.name, info.icon, true, false, false), _info(info) {}

bool AgentApp::run(void)
{
    _state = 0;
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);

    lv_obj_t *ring = lv_obj_create(scr);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(ring, 176, 176);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(ring, lv_color_hex(0x0B1118), 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(_info.accent), 0);
    lv_obj_set_style_border_width(ring, 4, 0);
    lv_obj_align(ring, LV_ALIGN_CENTER, 0, -88);

    _avatar = lv_image_create(scr);
    if (_info.pana_sprite) {
        lv_image_set_src(_avatar, ab_pana_states[0]);          /* 95x118, drawn 1:1 (no transform) */
    } else {
        lv_image_set_src(_avatar, _info.icon);
        lv_image_set_antialias(_avatar, false);
        /* COUNCIL-L1 O8: integer scale only (1x) for crisp pixel art */
    }
    lv_obj_add_flag(_avatar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(_avatar, onAvatarTap, LV_EVENT_CLICKED, this);
    lv_obj_align(_avatar, LV_ALIGN_CENTER, 0, -88);

    mk_label(scr, _info.name, &ab_font_hanken_30, 0xFFFFFF, 22);
    mk_label(scr, _info.role, &ab_font_hanken_16, 0x9CA3AF, 52);
    _state_label = mk_label(scr, "", &ab_font_hanken_22, 0xFFFFFF, 84);

    lv_obj_t *btn = lv_button_create(scr);
    lv_obj_set_size(btn, 170, 54);
    lv_obj_set_style_radius(btn, 27, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(_info.accent), 0);
    lv_obj_align(btn, LV_ALIGN_CENTER, 0, 138);
    lv_obj_add_event_cb(btn, onTalk, LV_EVENT_CLICKED, this);
    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, "Hablar");
    lv_obj_set_style_text_font(bl, &ab_font_hanken_22, 0);
    lv_obj_set_style_text_color(bl, lv_color_black(), 0);
    lv_obj_center(bl);

    _status = mk_label(scr, "Demo: estados sin conexión", &ab_font_hanken_14, 0x6B7280, 186);
    lv_timer_create(handoff_poll_cb, 200, _status);
    applyState();
    return true;
}

void AgentApp::applyState()
{
    lv_label_set_text_fmt(_state_label, "· %s", kStates[_state]);
    lv_obj_set_style_text_color(_state_label, lv_color_hex(kStateColor[_state]), 0);
    if (_info.pana_sprite) { lv_image_set_src(_avatar, ab_pana_states[_state]); }
}

void AgentApp::onAvatarTap(lv_event_t *e)
{
    auto *self = static_cast<AgentApp *>(lv_event_get_user_data(e));
    self->_state = (self->_state + 1) % 16;
    self->applyState();
}

void AgentApp::onTalk(lv_event_t *e)
{
    auto *self = static_cast<AgentApp *>(lv_event_get_user_data(e));
    lv_label_set_text_fmt(self->_status, "Abriendo el asistente con %s…", self->_info.name);
    lv_obj_set_style_text_color(self->_status, lv_color_hex(0x9CA3AF), 0);
    handoff_to_xiaozhi(self->_info.id);
}

bool AgentApp::back(void) { return notifyCoreClosed(); }

bool AgentApp::close(void)
{
    _avatar = _state_label = _status = nullptr;   /* screen objects are freed by the core */
    return true;
}

#define AB_DEFINE_AGENT(Cls, id, name, role, icon, accent, pana)                                              \
    Cls *Cls::_instance = nullptr;                                                                            \
    Cls *Cls::requestInstance() { if (!_instance) { _instance = new Cls(); } return _instance; }              \
    Cls::Cls(): AgentApp(AgentInfo{id, name, role, &icon, accent, pana}) {}                                   \
    ESP_UTILS_REGISTER_PLUGIN_WITH_CONSTRUCTOR(systems::base::App, Cls, name, []() {                          \
        return std::shared_ptr<Cls>(Cls::requestInstance(), [](Cls *) {});                                    \
    })

#if AB_ENABLE_ASSISTANT   /* lock2.1: hidden until a safe exit from ota_0 exists (Y-lite bootloader flashed); see docs/ROADMAP.md */
ESP_UTILS_REGISTER_PLUGIN_WITH_CONSTRUCTOR(systems::base::App, AsistenteApp, "Asistente", []() {
    return std::shared_ptr<AsistenteApp>(AsistenteApp::requestInstance(), [](AsistenteApp *) {});
})
#endif
#if AB_SHOW_AGENTS   /* 0.3.0-base: agents hidden until the base is validated (LAUNCHER-PLAN-v3) */
AB_DEFINE_AGENT(PanaApp,     "pana",     "Pana",     "Compañero · Hermes",       ab_icon_pana_112,     0x50E4D2, true)
AB_DEFINE_AGENT(GrokBotApp,  "grokbot",  "Grok Bot", "Director de la flota",     ab_icon_grokbot_112,  0x22D3EE, false)
AB_DEFINE_AGENT(CueApp,      "cue",      "Cue",      "Agente Manus",             ab_icon_cue_112,      0xF97316, false)
AB_DEFINE_AGENT(InstinctApp, "instinct", "Instinct", "Vía WhatsApp · Hermes",    ab_icon_instinct_112, 0x22C55E, false)
AB_DEFINE_AGENT(OpenBotApp,  "openbot",  "OpenBot",  "Agente OpenBot",           ab_icon_openbot_112,  0x60A5FA, false)
AB_DEFINE_AGENT(OrcaApp,     "orca",     "Orca",     "Orquestador de agentes",   ab_icon_orca_112,     0x38BDF8, false)
AB_DEFINE_AGENT(T3CodeApp,   "t3code",   "T3 Code",  "Agente de código",         ab_icon_t3code_112,   0xA855F7, false)

#endif

} // namespace ai_buddy

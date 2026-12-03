/*
 * ai-buddy spike: "Asistente" native app wrapping the Brookesia 0.8 XiaoZhi agent (D2).
 * The face (RoboEyes-style, D3) is drawn by firmware/lockface; this spike shows a text UI.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "asistente_app.hpp"

#include <mutex>

#include "brookesia/lib_utils/describe_helpers.hpp"
#include "brookesia/service_helper.hpp"
#include "brookesia/service_manager.hpp"
#include "brookesia/system_core/app/context.hpp"
#include "lvgl/log.hpp"

using namespace esp_brookesia;
using system::core::AppContext;
using system::core::AppGuiDescriptor;
using system::core::AppKind;
using system::core::AppManifest;
using system::core::GuiAppLayer;
using system::core::GuiRootKind;
using AgentHelper = service::helper::AgentManager;
using XiaoZhiHelper = service::helper::XiaoZhi;

namespace ab {
namespace {

constexpr const char *FLOW_ID = "asistente";
constexpr const char *ACTION_LISTEN = "asistente.listen";
constexpr const char *STATUS_PATH = "/asistente_home/panel/status";

/* Inline JSON UI document: black background (AMOLED), white text, one action button. */
constexpr const char *ROOT_JSON = R"JSON({
  "version": "0.1.1",
  "assets": [
    {
      "type": "viewScreen",
      "id": "asistente_home",
      "style": { "bgColor": "#000000" },
      "children": [
        {
          "type": "container",
          "id": "panel",
          "layout": { "type": "flex", "flexFlow": "column", "mainAlign": "center", "crossAlign": "center", "gap": "14dp" },
          "placement": { "mode": "relative", "align": "center", "width": "300dp", "height": "wrap" },
          "style": { "bgColor": "#000000", "padding": "8dp" },
          "children": [
            { "type": "label", "id": "title", "labelProps": { "text": "Asistente" },
              "style": { "textColor": "#ffffff", "fontSize": "28sp" } },
            { "type": "label", "id": "status", "labelProps": { "text": "XiaoZhi: iniciando..." },
              "style": { "textColor": "#bdbdbd", "fontSize": "16sp" } },
            { "type": "button", "id": "listen", "placement": { "width": "180dp", "height": "52dp" },
              "style": { "bgColor": "#ffffff", "radius": "26dp" },
              "events": [ { "type": "clicked", "action": "asistente.listen" } ],
              "children": [
                { "type": "label", "id": "listen_label", "labelProps": { "text": "Hablar" },
                  "style": { "textColor": "#000000", "fontSize": "20sp" },
                  "placement": { "mode": "relative", "align": "center" } }
              ] }
          ]
        }
      ]
    },
    {
      "type": "screenFlow",
      "id": "asistente",
      "initial": "asistente_home",
      "screens": [ "asistente_home" ],
      "transitions": []
    }
  ]
})JSON";

std::mutex g_status_mutex;
std::string g_status = "idle";
AppContext *g_context = nullptr;

void set_status(const std::string &text)
{
    {
        std::lock_guard lock(g_status_mutex);
        g_status = text;
    }
    BROOKESIA_LOGI("[Asistente] %1%", text);
    if (g_context) {
        (void)g_context->gui().set_text(STATUS_PATH, "XiaoZhi: " + text);
    }
}

bool trigger(AgentHelper::GeneralAction action)
{
    auto r = AgentHelper::call_function_async(
                 AgentHelper::FunctionId::TriggerGeneralAction, BROOKESIA_DESCRIBE_TO_STR(action));
    return static_cast<bool>(r);
}

} // namespace

AppManifest AsistenteApp::get_manifest() const
{
    AppManifest m;
    m.id = ASISTENTE_APP_ID;
    m.name = "Asistente";
    m.localized_names = {{"en", "Assistant"}, {"es", "Asistente"}};
    m.version = "0.1.0";
    m.kind = AppKind::Native;
    m.visible = true;
    return m;
}

AppGuiDescriptor AsistenteApp::get_gui_descriptor() const
{
    AppGuiDescriptor d;
    d.root_kind = GuiRootKind::JsonString;
    d.root = ROOT_JSON;
    d.screen_flows.push_back({
        .screen_flow = FLOW_ID,
        .layer = GuiAppLayer::AppDefault,
        .mount_mode = gui::MountStackMode::Replace,
        .z_order = 0,
    });
    return d;
}

std::expected<void, std::string> AsistenteApp::on_start(AppContext &context)
{
    g_context = &context;
    (void)context.gui().subscribe_action(ACTION_LISTEN);

    if (!AgentHelper::is_available() || !XiaoZhiHelper::is_available()) {
        set_status("agente no disponible en este build");
        return {};
    }
    static auto binding = service::ServiceManager::get_instance().bind(AgentHelper::get_name().data());
    if (!binding.is_valid()) {
        set_status("no se pudo enlazar AgentManager");
        return {};
    }
    auto target = AgentHelper::call_function_sync(
                      AgentHelper::FunctionId::SetTargetAgent, std::string(XiaoZhiHelper::get_name()));
    if (!target) {
        set_status("SetTargetAgent fallo: " + target.error());
        return {};
    }
    const bool ok = trigger(AgentHelper::GeneralAction::Activate) && trigger(AgentHelper::GeneralAction::Start);
    set_status(ok ? "activando (requiere red)" : "no se pudo activar");
    return {};
}

std::expected<void, std::string> AsistenteApp::on_stop(AppContext &)
{
    if (AgentHelper::is_available()) {
        (void)trigger(AgentHelper::GeneralAction::Sleep);
    }
    g_context = nullptr;
    return {};
}

std::expected<void, std::string> AsistenteApp::on_action(AppContext &, std::string_view action)
{
    if (action == ACTION_LISTEN) {
        set_status(request_listen() ? "escuchando" : "no se pudo escuchar");
    }
    return {};
}

bool AsistenteApp::request_listen()
{
    if (!AgentHelper::is_available()) {
        return false;
    }
    return static_cast<bool>(AgentHelper::call_function_async(AgentHelper::FunctionId::ManualStartListening));
}

std::string AsistenteApp::last_status()
{
    std::lock_guard lock(g_status_mutex);
    return g_status;
}

AppManifest AsistenteAppProvider::get_manifest() const
{
    return AsistenteApp().get_manifest();
}

std::shared_ptr<system::core::IApp> AsistenteAppProvider::create_app()
{
    return std::make_shared<AsistenteApp>();
}

BROOKESIA_SYSTEM_CORE_APP_PROVIDER_REGISTER_WITH_SYMBOL(AsistenteAppProvider, ASISTENTE_APP_ID, ab_asistente_provider_symbol);

} // namespace ab

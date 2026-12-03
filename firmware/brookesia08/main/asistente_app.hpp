/*
 * ai-buddy spike: "Asistente" native app wrapping the Brookesia 0.8 XiaoZhi agent (D2).
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
#include <atomic>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include "brookesia/system_core/app/iapp.hpp"

namespace ab {

inline constexpr const char *ASISTENTE_APP_ID = "ai.buddy.asistente";

class AsistenteApp final: public esp_brookesia::system::core::IApp {
public:
    esp_brookesia::system::core::AppManifest get_manifest() const override;
    esp_brookesia::system::core::AppGuiDescriptor get_gui_descriptor() const override;
    std::expected<void, std::string> on_start(esp_brookesia::system::core::AppContext &context) override;
    std::expected<void, std::string> on_stop(esp_brookesia::system::core::AppContext &context) override;
    std::expected<void, std::string> on_action(
        esp_brookesia::system::core::AppContext &context, std::string_view action) override;

    /* BOOT short press (D4) will call this from the input layer: open + listen. */
    static bool request_listen();
    static std::string last_status();
};

class AsistenteAppProvider final: public esp_brookesia::system::core::IAppProvider {
public:
    esp_brookesia::system::core::AppManifest get_manifest() const override;
    std::shared_ptr<esp_brookesia::system::core::IApp> create_app() override;
};

} // namespace ab

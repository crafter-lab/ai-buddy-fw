# AB_ENABLE_ASSISTANT=0 (0.4.0-lock2.1): the Asistente icon is not registered, so nothing can hand off to ota_0 until the
# Y-lite bootloader (safe PWR exit) is flashed. Build the Y-lite variant with -DAB_ENABLE_ASSISTANT=1 -DAB_BOOT_YLITE=1.
if(NOT DEFINED AB_ENABLE_ASSISTANT)
    set(AB_ENABLE_ASSISTANT 0)
endif()
# AB_SHOW_AGENTS=0 (0.3.0-base): agent apps and Pana sprites are not built.
if(NOT DEFINED AB_SHOW_AGENTS)
    set(AB_SHOW_AGENTS 0)
endif()
file(GLOB PROJ_SRCS_C ${CMAKE_CURRENT_LIST_DIR}/*.c ${CMAKE_CURRENT_LIST_DIR}/assets/*.c ${CMAKE_CURRENT_LIST_DIR}/fonts/*.c)
file(GLOB PROJ_SRCS_CPP ${CMAKE_CURRENT_LIST_DIR}/*.cpp)
# Project rule (docs/ROADMAP.md, CONTRIBUTING.md): icons are procedural (ab_icons.c). The bitmap agent icons and
# Pana sprites are only built for the agent build; the launcher/Reloj/Ajustes/Asistente icons have no bitmap at all.
if(NOT AB_SHOW_AGENTS)
    list(FILTER PROJ_SRCS_C EXCLUDE REGEX "ab_pana_states\\.c$")
    list(FILTER PROJ_SRCS_C EXCLUDE REGEX "ab_icons_112\\.c$")
else()
    # the bitmap file also holds an Asistente icon; the procedural one wins
    set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/assets/ab_icons_112.c PROPERTIES COMPILE_DEFINITIONS "ab_icon_asistente_112=ab_icon_asistente_bitmap_112")
endif()
list(FILTER PROJ_SRCS_C EXCLUDE REGEX "ab_icon_(ajustes|reloj)_112\\.c$")

idf_component_register(
    SRCS ${PROJ_SRCS_C} ${PROJ_SRCS_CPP}
    INCLUDE_DIRS ${CMAKE_CURRENT_LIST_DIR}
    PRIV_REQUIRES app_update esp_partition esp_system freertos nvs_flash esp_wifi esp_netif esp_event lwip esp_lcd
                  esp_driver_gpio esp_driver_i2c esp_timer esp_http_client mbedtls hal bt esp_rom joltwallet__littlefs
    WHOLE_ARCHIVE
)
option(AB_V6_FLOW "Enable the v6 launcher menus and gyroscope navigation" ON)
option(AB_AGENT_OFFICE "Open agent offices from the agent selector" ON)
# Phase C (patio feed): OFF by default so release builds do not change; -DAB_PATIO_FEED=ON enables the
# HTTPS poller (ab_patio_feed.c ESP part) and the Patio/office status dots. The pure-C parser always builds.
option(AB_PATIO_FEED "Consume the owner-authenticated web Patio feed on the device" OFF)
if(CONFIG_AB_PATIO_FEED)
    set(AB_PATIO_FEED ON)
endif()
foreach(feature AB_V6_FLOW AB_AGENT_OFFICE AB_PATIO_FEED)
    if(${feature})
        target_compile_definitions(${COMPONENT_LIB} PUBLIC ${feature}=1)
    endif()
endforeach()

# A public CI job building without the staged overlay must pass -DAB_ALLOW_PUBLIC_ART=ON.
option(AB_ALLOW_PUBLIC_ART "Allow public CI builds without private launcher artwork" OFF)
if(NOT AB_ALLOW_PUBLIC_ART)
    foreach(asset ab_face_watt.c ab_pets_private.c watt_face.c watt_face.h)
        if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/${asset}")
            message(FATAL_ERROR "Missing private launcher overlay: ${asset}. Stage overlay-052-src in ai_buddy_apps or use -DAB_ALLOW_PUBLIC_ART=ON for public CI.")
        endif()
    endforeach()
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE AB_SHOW_AGENTS=${AB_SHOW_AGENTS} AB_ENABLE_ASSISTANT=${AB_ENABLE_ASSISTANT})
if(AB_QEMU)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AB_QEMU=1)
endif()
if(AB_BOOT_YLITE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AB_BOOT_YLITE=1)
endif()
# 0.5.5: the project default log level is WARN; our own telemetry, serial tooling and check-failure logs stay on
target_compile_definitions(${COMPONENT_LIB} PRIVATE LOG_LOCAL_LEVEL=3 ESP_UTILS_CONF_LOG_LEVEL=1 ESP_UTILS_CONF_CHECK_HANDLE_METHOD=1)
set_source_files_properties(${PROJ_SRCS_CPP} PROPERTIES COMPILE_FLAGS "-Wno-missing-field-initializers")

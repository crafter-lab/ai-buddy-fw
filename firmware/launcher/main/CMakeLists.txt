set(MAIN_SRCS main.cpp)
# Phase 2 (branch phase2/hub), both OFF by default so release builds and the factory bin do not change:
#   -DAB_HUB_LINK=1  hub link v1 core (link/, protocol in hub/PROTOCOL.md)
#   -DAB_REMOTE=1    remote control for the projector: BLE HID + optional IR (remote/, see remote/REMOTE.md)
# 0.6.1: the hub link is ON by default (Desktop > Emparejar Mac pairs over the Escuchar Nordic UART). -DAB_HUB_LINK=OFF drops it.
option(AB_HUB_LINK "Hub link v1 to the AI Buddy Mac app (pairing + session over BLE NUS)" ON)
if(AB_HUB_LINK)
    list(APPEND MAIN_SRCS link/ab_link.c link/ab_crypto.c link/ab_hub_dev.c)
endif()
# 0.6.0-d: the remote is ON by default (size + heap gates pass; it runs only while Mando is open). -DAB_REMOTE=OFF drops it.
option(AB_REMOTE "Projector remote (Mando): BLE HID for the HY300" ON)
if(AB_REMOTE)
    list(APPEND MAIN_SRCS remote/ab_remote.c remote/ab_remote_esp.c)
endif()
if(AB_QEMU)   # QEMU harness (scripts/wtq3.sh): virtual display + scripted scenario, never part of a release build
    list(APPEND MAIN_SRCS qemu/ab_qemu.cpp qemu/ab_scenario.cpp)
endif()
idf_component_register(
    SRCS ${MAIN_SRCS}
    INCLUDE_DIRS "." "link" "remote")
# 0.5.5: the project default log level is WARN; our own telemetry, serial tooling and check-failure logs stay on
target_compile_definitions(${COMPONENT_LIB} PRIVATE LOG_LOCAL_LEVEL=3 ESP_UTILS_CONF_LOG_LEVEL=1 ESP_UTILS_CONF_CHECK_HANDLE_METHOD=1)
if(AB_QEMU)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AB_QEMU=1)
    if(AB_FACE_GALLERY)   # faces v4: only the face gallery (16 eyes + 12 pet), for the 1:1 sheet comparison
        target_compile_definitions(${COMPONENT_LIB} PRIVATE AB_FACE_GALLERY=${AB_FACE_GALLERY})   # 2 = styles and selector only (skips the 16+12 gallery)
    endif()
endif()

target_compile_options(${COMPONENT_LIB} PUBLIC -Wno-missing-field-initializers)

# Function to get component library
function(get_component_library component_name output_var)
    # Get the exact component name
    idf_build_get_property(build_components BUILD_COMPONENTS)
    set(TARGET_COMPONENT "")
    foreach(COMPONENT ${build_components})
        if(COMPONENT MATCHES "${component_name}" OR COMPONENT MATCHES "espressif__${component_name}")
            set(TARGET_COMPONENT ${COMPONENT})
            break()
        endif()
    endforeach()

    # Get the component library
    if(TARGET_COMPONENT STREQUAL "")
        message(FATAL_ERROR "Component '${component_name}' not found.")
    else()
        idf_component_get_property(COMPONENT_LIB ${TARGET_COMPONENT} COMPONENT_LIB)
        set(${output_var} ${COMPONENT_LIB} PARENT_SCOPE)
    endif()
endfunction()

get_component_library("lvgl" LVGL_LIB)
target_compile_options(
    ${LVGL_LIB}
    PUBLIC
        "-Wno-attributes"
)
idf_build_get_property(build_components BUILD_COMPONENTS)
if("lvgl__lvgl" IN_LIST build_components)
    idf_component_get_property(LVGL_LIB lvgl__lvgl COMPONENT_LIB)
    if(TARGET ${LVGL_LIB})
        target_compile_options(${LVGL_LIB} PRIVATE -Wno-error=attributes -Wno-error=cpp)
    endif()
endif()
idf_build_get_property(build_components BUILD_COMPONENTS)
if("chmorgan__esp-audio-player" IN_LIST build_components AND "esp_driver_i2s" IN_LIST build_components)
    idf_component_get_property(AUDIO_PLAYER_LIB chmorgan__esp-audio-player COMPONENT_LIB)
    if(TARGET ${AUDIO_PLAYER_LIB})
        target_link_libraries(${AUDIO_PLAYER_LIB} PUBLIC idf::esp_driver_i2s)
    endif()
endif()
if(AB_REMOTE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AB_REMOTE=1)
endif()
if(AB_HUB_LINK)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AB_HUB_LINK=1)
endif()

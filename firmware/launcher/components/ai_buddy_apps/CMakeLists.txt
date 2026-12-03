# AB_SHOW_AGENTS=0 (0.3.0-base): agent apps and Pana sprites are not built.
if(NOT DEFINED AB_SHOW_AGENTS)
    set(AB_SHOW_AGENTS 0)
endif()
file(GLOB PROJ_SRCS_C ${CMAKE_CURRENT_LIST_DIR}/*.c ${CMAKE_CURRENT_LIST_DIR}/assets/*.c ${CMAKE_CURRENT_LIST_DIR}/fonts/*.c)
file(GLOB PROJ_SRCS_CPP ${CMAKE_CURRENT_LIST_DIR}/*.cpp)
if(NOT AB_SHOW_AGENTS)
    list(FILTER PROJ_SRCS_C EXCLUDE REGEX "ab_pana_states\\.c$")
endif()

idf_component_register(
    SRCS ${PROJ_SRCS_C} ${PROJ_SRCS_CPP}
    INCLUDE_DIRS ${CMAKE_CURRENT_LIST_DIR}
    PRIV_REQUIRES app_update esp_partition esp_system freertos nvs_flash esp_wifi esp_netif esp_event lwip
                  esp_driver_gpio esp_driver_i2c esp_timer
    WHOLE_ARCHIVE
)
target_compile_definitions(${COMPONENT_LIB} PRIVATE AB_SHOW_AGENTS=${AB_SHOW_AGENTS})
set_source_files_properties(${PROJ_SRCS_CPP} PROPERTIES COMPILE_FLAGS "-Wno-missing-field-initializers")

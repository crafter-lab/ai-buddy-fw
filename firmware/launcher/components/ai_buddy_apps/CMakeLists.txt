file(GLOB PROJ_SRCS_C ${CMAKE_CURRENT_LIST_DIR}/assets/*.c ${CMAKE_CURRENT_LIST_DIR}/fonts/*.c)
file(GLOB PROJ_SRCS_CPP ${CMAKE_CURRENT_LIST_DIR}/*.cpp)

idf_component_register(
    SRCS ${PROJ_SRCS_C} ${PROJ_SRCS_CPP}
    INCLUDE_DIRS ${CMAKE_CURRENT_LIST_DIR}
    PRIV_REQUIRES app_update esp_partition esp_system freertos nvs_flash
    WHOLE_ARCHIVE
)

set_source_files_properties(${PROJ_SRCS_CPP} PROPERTIES COMPILE_FLAGS "-Wno-missing-field-initializers")

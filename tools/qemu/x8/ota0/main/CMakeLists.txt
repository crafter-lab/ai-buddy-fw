idf_component_register(SRCS "main.c" PRIV_REQUIRES app_update esp_system freertos)
target_compile_definitions(${COMPONENT_LIB} PRIVATE TEST_MODE=${TEST_MODE})

# #8 Design Y-lite PROTOTYPE (QEMU only, bootloader review pending, NOT part of the shipped image).
# Linked into the 2nd stage bootloader through the documented bootloader hook mechanism (no IDF patching).
idf_component_register(SRCS "ab_exit.c" REQUIRES bootloader_support spi_flash esp_rom esp_common soc hal efuse log)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,-ubootloader_hooks_include")

cmake_minimum_required(VERSION 3.16)
set(MOSAICO_UTILS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../submodule/esp-mosaico-utils")
set(MOSAICO_BSP_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../submodule/esp-mosaico-bsp")
if(NOT SDKCONFIG)
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
if(NOT SDKCONFIG_DEFAULTS)
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.application.defaults")
endif()
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/gsp_compiler.cmake")
list(APPEND EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../mybot-esp32s31/components/mybot_stack/agora_rtc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../mybot-esp32s31/components/mybot_stack/aosl"
    "${MOSAICO_UTILS_ROOT}/mosaico-tools/components/esp_mosaico_app_recovery"
    "${MOSAICO_UTILS_ROOT}/mosaico-tools/components/esp_mosaico_gsp_bundle"
    "${MOSAICO_UTILS_ROOT}/mosaico-tools/components/esp_mosaico_gsp_iris")
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/mosaico_idf_project.cmake")
project(lumo-os VERSION 1.0.0)
# AOSL truncates FreeRTOS thread names to the fixed platform limit.
idf_component_get_property(pip_aosl aosl COMPONENT_LIB)
target_compile_options(${pip_aosl} PRIVATE -Wno-error=format-truncation)
# Vibe Mode supplies the installed bootloader. Build the application and its UI for System Update.
if(TARGET bootloader)
    set_property(TARGET bootloader PROPERTY EXCLUDE_FROM_ALL TRUE)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/assets/emote/pack.cmake")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/emote_gen.bin"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${WINDOWSILL_EMOTE_PACK}" "${CMAKE_BINARY_DIR}/emote_gen.bin"
    DEPENDS "${WINDOWSILL_EMOTE_PACK}"
    VERBATIM)
add_custom_target(emote_gen_assets ALL DEPENDS "${CMAKE_BINARY_DIR}/emote_gen.bin")
set_property(GLOBAL APPEND PROPERTY MOSAICO_SYSTEM_UPDATE_DATA_LABELS emote_gen)
set_property(GLOBAL PROPERTY MOSAICO_SYSTEM_UPDATE_DATA_emote_gen_IMAGE "${CMAKE_BINARY_DIR}/emote_gen.bin")
set_property(GLOBAL PROPERTY MOSAICO_SYSTEM_UPDATE_DATA_emote_gen_TARGET emote_gen_assets)
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/system_update.cmake")

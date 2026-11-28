idf_component_register(SRCS "main.c" "wonderland_bridge.c" "device_store.c" "device_music.c"
    "lumo_playback.c" "lumo_session.c" "device_photo.c" "device_pip.c" "pip_network.c" "pip_direct.c" "pip_token.c" "device_interaction.c" "interaction_gesture.c"
    PRIV_REQUIRES 78__esp-opus espressif__zlib esp_http_client espressif__cjson agora_rtc esp_wifi esp_netif esp_event mbedtls esp_timer esp_hw_support app_config app_display app_hello esp-mosaico-bsp esp_codec_dev esp_iris mosaico_module_interact mosaico_module_camera esp_mosaico_app_recovery
        esp_mosaico_gsp_bundle esp_mosaico_gsp_iris nvs_flash esp_rom freertos log)

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    target_link_options(${COMPONENT_LIB} INTERFACE "LINKER:-u,explorer_photo_action")
    execute_process(COMMAND "${PYTHON}" "${CMAKE_CURRENT_LIST_DIR}/../tools/pip_pair.py" "${CMAKE_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
    target_include_directories(${COMPONENT_LIB} PRIVATE "${CMAKE_BINARY_DIR}")
endif()

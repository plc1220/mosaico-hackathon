cmake_minimum_required(VERSION 3.20)
project(windowsill_backend LANGUAGES C)

if(NOT ESP_GSP_COMPONENT_DIR AND DEFINED ENV{ESP_GSP_COMPONENT_DIR})
    set(ESP_GSP_COMPONENT_DIR "$ENV{ESP_GSP_COMPONENT_DIR}")
endif()
if(NOT ESP_GSP_COMPONENT_DIR)
    foreach(candidate IN ITEMS
            "${CMAKE_CURRENT_LIST_DIR}/../../../managed_components/espressif__esp-gsp")
        get_filename_component(candidate "${candidate}" ABSOLUTE)
        if(EXISTS "${candidate}/tools/sim_bridge/CMakeLists.txt")
            set(ESP_GSP_COMPONENT_DIR "${candidate}")
            break()
        endif()
    endforeach()
endif()
if(NOT EXISTS "${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge/CMakeLists.txt")
    message(FATAL_ERROR
        "Install espressif/esp-gsp first, or set ESP_GSP_COMPONENT_DIR")
endif()

add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
gsp_add_backend(windowsill_backend
    SOURCES ../windowsill.c ../explorer_store.c ../store_ui.c ../little_explorer.c ../explorer_companion.c
        platform_pc.c ../../../main/wonderland_bridge.c
    INCLUDE_DIRECTORIES ../include ../../../main
    SCENES ../ui/main.json)
target_compile_definitions(windowsill_backend PRIVATE WINDOWSILL_DESK_SCENE=GSP_BRIDGE_BUNDLE_SCENE_DESK)

include("${CMAKE_CURRENT_LIST_DIR}/../../../tools/catalog.cmake")
windowsill_add_catalog(windowsill_backend)
include("${CMAKE_CURRENT_LIST_DIR}/../wallpaper.cmake")
windowsill_configure_wallpaper(windowsill_backend)

target_sources(windowsill_backend PRIVATE host_explorer.c host_keys.c host_store.c host_music.c)
if(APPLE)
    target_sources(windowsill_backend PRIVATE ../cozy_music.c)
    find_library(AUDIOTOOLBOX_FRAMEWORK AudioToolbox REQUIRED)
    target_link_libraries(windowsill_backend PRIVATE "${AUDIOTOOLBOX_FRAMEWORK}")
endif()
target_compile_definitions(windowsill_backend PRIVATE
    WINDOWSILL_HOST_STORE_DIR="${CMAKE_CURRENT_LIST_DIR}/../../../build-sim")

# The preview uses the same managed EAF decoder and immutable animation data as firmware.
set(project_root "${CMAKE_CURRENT_LIST_DIR}/../../..")
set(emote_gfx "${project_root}/managed_components/espressif2022__esp_emote_gfx")
if(NOT EXISTS "${emote_gfx}/src/lib/eaf/gfx_eaf_dec.c")
    message(FATAL_ERROR "Reconfigure the ESP-IDF project to install the Emote Player decoder.")
endif()
set(idf_path "$ENV{IDF_PATH}")
if(NOT idf_path)
    file(READ "${project_root}/build/project_description.json" project_description)
    string(JSON idf_path GET "${project_description}" idf_path)
endif()
include("${project_root}/assets/emote/pack.cmake")
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
set(emote_data "${CMAKE_CURRENT_BINARY_DIR}/host_emote_data.c")
add_custom_command(OUTPUT "${emote_data}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/host_emote_index.py"
        "${WINDOWSILL_EMOTE_PACK}" "${emote_data}"
    DEPENDS "${WINDOWSILL_EMOTE_PACK}" "${CMAKE_CURRENT_SOURCE_DIR}/host_emote_index.py"
    VERBATIM)
add_library(windowsill_host_emote OBJECT host_emote.c "${emote_data}" "${emote_gfx}/src/lib/eaf/gfx_eaf_dec.c")
target_include_directories(windowsill_host_emote PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}" host_emote_port "${idf_path}/components/esp_common/include"
    "${emote_gfx}/include" "${emote_gfx}/src/lib/eaf" "${ESP_GSP_COMPONENT_DIR}/include")
target_include_directories(windowsill_host_emote PUBLIC "${project_root}/components/app_emote_device/include")
target_link_libraries(windowsill_backend PRIVATE windowsill_host_emote)

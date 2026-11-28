idf_component_register(SRCS "windowsill.c" "explorer_store.c" "store_ui.c" "cozy_music.c"
    "little_explorer.c" "explorer_companion.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-gsp
    PRIV_REQUIRES app_emote_device log)
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/gsp_bundle.cmake")
mosaico_gsp_add_ui_bundle(${COMPONENT_LIB} "ui/main.json")
target_compile_definitions(${COMPONENT_LIB} PRIVATE WINDOWSILL_DESK_SCENE=GSP_BUNDLE_SCENE_DESK)

include("${CMAKE_CURRENT_LIST_DIR}/../../tools/catalog.cmake")
windowsill_add_catalog(${COMPONENT_LIB})
include("${CMAKE_CURRENT_LIST_DIR}/wallpaper.cmake")
windowsill_configure_wallpaper(${COMPONENT_LIB})

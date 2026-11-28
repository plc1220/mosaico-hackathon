# The importer writes a 480x480 PNG. A 1x1 swatch keeps the unused GSP binding valid.
function(windowsill_configure_wallpaper target)
    set(picture "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ui/images/custom.png")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${picture}")
    # PNG's IHDR stores width and height as two big-endian 32-bit integers.
    file(READ "${picture}" dimensions OFFSET 16 LIMIT 8 HEX)
    target_compile_definitions(${target} PRIVATE
        WINDOWSILL_HAS_CUSTOM_PICTURE=$<STREQUAL:${dimensions},000001e0000001e0>)
endfunction()

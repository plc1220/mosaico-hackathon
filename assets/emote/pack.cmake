# Official sample used by espressif2022/esp_emote_gen_player at 9bec4aa.
# Source: https://dl.espressif.com/AE/emote_assets.bin
set(WINDOWSILL_EMOTE_PACK "${CMAKE_CURRENT_LIST_DIR}/esp_emote_gen.bin")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${WINDOWSILL_EMOTE_PACK}")
file(SIZE "${WINDOWSILL_EMOTE_PACK}" emote_pack_size)
file(SHA256 "${WINDOWSILL_EMOTE_PACK}" emote_pack_hash)
if(NOT emote_pack_size EQUAL 5579533 OR NOT emote_pack_hash STREQUAL
        "d7e870cf77dbed4f0d9e751904ae97d69dd0cc0729de33d947e5b96a12d97bdc")
    message(FATAL_ERROR "The bundled Emote Player sample failed its size or SHA-256 check.")
endif()

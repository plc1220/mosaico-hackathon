idf_component_register(SRCS "emote_view.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-gsp
    PRIV_REQUIRES esp_emote_gen_player esp_partition heap)

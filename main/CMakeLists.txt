idf_component_register(SRCS "main.c" "guard.c" "settings.c" "net.c" "web.c" "display.c" "screens.c" "text.c" "notices.c" "clean.c" "phone.c" "apps.c" "taps.c" "player.c" "dacp.c" "png.c" "lyrics.c" "words.c" "reef/reef.cpp" "reef/aquarium_model.cpp" "reef/aquarium_bottom_draw.cpp" "reef/aquarium_reef.c"
    INCLUDE_DIRS "." PRIV_INCLUDE_DIRS "reef" EMBED_TXTFILES "panel.html" "setup.html" "login.html"
    REQUIRES esp_app_format esp_wifi nvs_flash esp_http_server app_update spi_flash esp_partition esp_timer mbedtls driver bt esp_rom esp_netif esp_http_client esp-tls)
set_source_files_properties(reef/reef.cpp reef/aquarium_model.cpp reef/aquarium_bottom_draw.cpp PROPERTIES COMPILE_OPTIONS "-fno-char8_t")

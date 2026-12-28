idf_component_register(SRCS "esp32_cat5.cpp"
                    SRC_DIRS "esp32_cat5.cpp"
                    INCLUDE_DIRS "."
                    EMBED_TXTFILES "deviceinfo.json"
                    REQUIRES esp_driver_twai esp_driver_uart esp_driver_gpio esp_timer esp_wifi esp_event esp_netif nvs_flash)

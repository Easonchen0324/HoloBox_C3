idf_component_register(SRCS "main.c" "lcd_test.c"
                            "clock_ui.c" "weather.c" "weather_data.c"
                       EMBED_TXTFILES "setup.html"
                       PRIV_REQUIRES freertos esp_driver_gpio esp_driver_ledc esp_driver_spi esp_lcd
                                     esp_wifi esp_netif esp_event nvs_flash esp_http_server
                                     esp_http_client mbedtls json esp_timer lwip)

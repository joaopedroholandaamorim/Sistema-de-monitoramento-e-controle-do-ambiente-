idf_component_register(
    SRCS "nrf_receptor.c"
         "serial_print_task.c"
         "network_task.c"
         "wifi_manager.c"
         "time_sync.c"
         "mqtt_publisher.c"
         "sensor_json.c"
         "occupancy_filter.c"
         "occupancy_receiver.c"
         "fuzzy_receiver.c"
         "control_calc.c"
         "control_task.c"
         "ir_policy.c"
         "ir_sender.c"
         "ir/ir_service.c"
         "ir/ir_backend.c"
         "ir/ir_wave.c"
         "ir/ir.c"
    INCLUDE_DIRS "" "ir"
    PRIV_REQUIRES spi_flash esp_driver_gpio esp_driver_ledc nvs_flash esp_driver_spi esp_timer driver
                  esp_wifi esp_netif esp_event lwip esp_driver_rmt)
# espressif/mqtt e espressif/cjson são componentes gerenciados no ESP-IDF 6.x:
# declarados em main/idf_component.yml e baixados automaticamente no primeiro build.

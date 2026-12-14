# Latiddo (0.6.30): local copy of 78/esp-wifi-connect 3.3.3 (MIT, see LICENSE and LATIDDO.md), used
# through override_path in main/idf_component.yml. Our own setup page (wifi_setup_page.h, gzip)
# instead of the upstream HTML pages.
idf_component_register(
    SRCS
        "wifi_manager.cc"
        "wifi_configuration_ap.cc"
        "wifi_station.cc"
        "ssid_manager.cc"
        "dns_server.cc"
        "ota_url.cc"
        "wifi_setup_rules.cc"
    INCLUDE_DIRS
        "include"
    REQUIRES "esp_timer" "esp_http_server" "esp_wifi" "nvs_flash"
    PRIV_REQUIRES "http_parser"
)

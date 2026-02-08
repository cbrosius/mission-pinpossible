idf_component_register(
    SRCS
        "main.c"
        "config.c"
        "gpio_control.c"
        "pin_brute_force.c"
        "sml_parser.c"
        "web_server.c"
        "captive_portal.c"
        "dns_server.c"
    INCLUDE_DIRS "."
    EMBED_FILES "../web/index.html" "../web/icon.svg" "../web/captive_setup.html"
)

idf_component_register(
    SRCS "svc_camera.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES bsp_board esp32-camera esp_timer
)

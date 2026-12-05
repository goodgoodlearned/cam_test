idf_component_register(
    SRCS "app_pipeline.c"
    INCLUDE_DIRS "include"
    # esp_timer: only used inside app_pipeline.c for the fps counter
    PRIV_REQUIRES bsp_board svc_camera svc_display svc_gesture esp_timer
)

idf_component_register(
    SRCS "svc_display.c"
    INCLUDE_DIRS "include"
    REQUIRES svc_camera
    PRIV_REQUIRES drv_st7735 bsp_board
)

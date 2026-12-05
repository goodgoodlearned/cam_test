idf_component_register(
    SRCS "drv_st7735.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES bsp_board esp_lcd driver
)

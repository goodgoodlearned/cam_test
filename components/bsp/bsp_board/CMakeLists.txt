idf_component_register(
    SRCS "bsp_board.c"
    INCLUDE_DIRS "include"
    # Public: bsp_board.h exposes spi_host_device_t (SPI2_HOST) via hal/spi_types.h
    REQUIRES hal
    # Private: GPIO API is only used inside bsp_board.c
    PRIV_REQUIRES driver
)

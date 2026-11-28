
idf_component_register(
    SRCS "MotorTest.c" "motors.c" "hcsr04.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        esp_driver_uart
        esp_driver_gpio
        esp_driver_ledc
        esp_timer
)
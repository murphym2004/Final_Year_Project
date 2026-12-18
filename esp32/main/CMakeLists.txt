
# Select the Pi command handler and its motor and sensor source files for the ESP32 build
idf_component_register(
    SRCS "MotorTest.c" "motors.c" "hcsr04.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        esp_driver_uart
        esp_driver_gpio
        esp_driver_ledc
        esp_timer
)
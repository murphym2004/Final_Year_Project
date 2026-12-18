#include "hcsr04.h"
#include <stdbool.h>
#include <stddef.h>
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"

#define TRIG_PIN GPIO_NUM_18//blue is front wire
#define ECHO_PIN GPIO_NUM_19
#define leftTRIG_PIN GPIO_NUM_17//left is grey
#define leftECHO_PIN GPIO_NUM_5
#define rightTRIG_PIN GPIO_NUM_4 //right is purple wire
#define rightECHO_PIN GPIO_NUM_16
#define HCSR04_MIN_CM 2.0f
#define HCSR04_MAX_CM 400.0f

    // Maximum time to wait for each echo transition (30 ms)
    #define TIMEOUT_US 30000
static bool initialized;

// Configure the three sensors; called when the ESP32 starts in MotorTest.c or main.c
esp_err_t hcsr04_init(void)
{
    initialized = false;
    gpio_config_t config = {
        .pin_bit_mask = (1ULL << TRIG_PIN) | (1ULL << leftTRIG_PIN) |
                        (1ULL << rightTRIG_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&config);
    if (err != ESP_OK) return err;
    err = gpio_set_level(TRIG_PIN, 0);
    if (err != ESP_OK) return err;
    err = gpio_set_level(leftTRIG_PIN, 0);
    if (err != ESP_OK) return err;
    err = gpio_set_level(rightTRIG_PIN, 0);
    if (err != ESP_OK) return err;
    // Set the echo pins as inputs to receive the returning pulse
    config.pin_bit_mask = (1ULL << ECHO_PIN) | (1ULL << leftECHO_PIN) |
                          (1ULL << rightECHO_PIN);
    config.mode = GPIO_MODE_INPUT;
    err = gpio_config(&config);
    initialized = (err == ESP_OK);
    return err;
}

// Front distance reading used for following and obstacle avoidance
esp_err_t hcsr04_read_cm(float *distance_cm)
{
    if (distance_cm == NULL) return ESP_ERR_INVALID_ARG;
    *distance_cm = 0.0f;
    if (!initialized) return ESP_ERR_INVALID_STATE;
    if (gpio_get_level(ECHO_PIN)) return ESP_ERR_INVALID_STATE;

    // Send a 10 microsecond trigger pulse to the sensor
    gpio_set_level(TRIG_PIN, 0);
    esp_rom_delay_us(2);
    gpio_set_level(TRIG_PIN, 1);
    esp_rom_delay_us(10);
    gpio_set_level(TRIG_PIN, 0);

    // Wait for the echo to start, then measure its duration with a timeout
    int64_t deadline = esp_timer_get_time() + TIMEOUT_US;
    while (!gpio_get_level(ECHO_PIN)) {
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
    }
    int64_t start = esp_timer_get_time();
    while (gpio_get_level(ECHO_PIN)) {
        if (esp_timer_get_time() - start >= TIMEOUT_US) return ESP_ERR_TIMEOUT;
    }
    // Round-trip sound travel time, converted to centimetres.
    float measured_distance_cm =
    (esp_timer_get_time() - start) * 0.0343f / 2.0f;

    // Reject measurements outside the sensor's specified range
    if (measured_distance_cm < HCSR04_MIN_CM ||
        measured_distance_cm > HCSR04_MAX_CM)
    {
        return ESP_ERR_INVALID_RESPONSE;
    }

    *distance_cm = measured_distance_cm;

    return ESP_OK;
}

// Left sensor uses the same measurement process for left clearance
esp_err_t hcsr04_read_left_cm(float *distance_cm)
{
    if (distance_cm == NULL) return ESP_ERR_INVALID_ARG;
    *distance_cm = 0.0f;
    if (!initialized) return ESP_ERR_INVALID_STATE;
    if (gpio_get_level(leftECHO_PIN)) return ESP_ERR_INVALID_STATE;

    gpio_set_level(leftTRIG_PIN, 0);
    esp_rom_delay_us(2);
    gpio_set_level(leftTRIG_PIN, 1);
    esp_rom_delay_us(10);
    gpio_set_level(leftTRIG_PIN, 0);

    int64_t deadline = esp_timer_get_time() + TIMEOUT_US;
    while (!gpio_get_level(leftECHO_PIN)) {
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
    }
    int64_t start = esp_timer_get_time();
    while (gpio_get_level(leftECHO_PIN)) {
        if (esp_timer_get_time() - start >= TIMEOUT_US) return ESP_ERR_TIMEOUT;
    }
    // Round-trip sound travel time, converted to centimetres.
    float measured_distance_cm =
    (esp_timer_get_time() - start) * 0.0343f / 2.0f;

// Reject measurements outside the sensor's specified range
    if (measured_distance_cm < HCSR04_MIN_CM ||
        measured_distance_cm > HCSR04_MAX_CM)
    {
        return ESP_ERR_INVALID_RESPONSE;
    }

    *distance_cm = measured_distance_cm;

    return ESP_OK;
}

// Right sensor uses the same measurement process for right clearance
esp_err_t hcsr04_read_right_cm(float *distance_cm)
{
    if (distance_cm == NULL) return ESP_ERR_INVALID_ARG;
    *distance_cm = 0.0f;
    if (!initialized) return ESP_ERR_INVALID_STATE;
    if (gpio_get_level(rightECHO_PIN)) return ESP_ERR_INVALID_STATE;

    gpio_set_level(rightTRIG_PIN, 0);
    esp_rom_delay_us(2);
    gpio_set_level(rightTRIG_PIN, 1);
    esp_rom_delay_us(10);
    gpio_set_level(rightTRIG_PIN, 0);

    int64_t deadline = esp_timer_get_time() + TIMEOUT_US;
    while (!gpio_get_level(rightECHO_PIN)) {
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
    }
    int64_t start = esp_timer_get_time();
    while (gpio_get_level(rightECHO_PIN)) {
        if (esp_timer_get_time() - start >= TIMEOUT_US) return ESP_ERR_TIMEOUT;
    }
    // Round-trip sound travel time, converted to centimetres.
    float measured_distance_cm =
    (esp_timer_get_time() - start) * 0.0343f / 2.0f;

    // Reject measurements outside the sensor's specified range
    if (measured_distance_cm < HCSR04_MIN_CM ||
        measured_distance_cm > HCSR04_MAX_CM)
    {
        return ESP_ERR_INVALID_RESPONSE;
    }

    *distance_cm = measured_distance_cm;

    return ESP_OK;
}

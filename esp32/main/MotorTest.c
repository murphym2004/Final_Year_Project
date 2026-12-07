#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/uart.h"
#include "esp_log.h"

#include "motors.h"
#include "hcsr04.h"

#define UART_PORT UART_NUM_0
#define BUFFER_SIZE 128
#define FOLLOW_DISTANCE_CM 50.0f
#define SIDE_STOP_DISTANCE_CM 25.0f
static const char *TAG = "PI_COMM";

void app_main(void)
{
    motor_gpio_init();
    both_stop();

    ESP_ERROR_CHECK(hcsr04_init());

    uart_config_t uart_config = {
        .baud_rate = 115200,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT};

    ESP_ERROR_CHECK(uart_param_config(UART_PORT, &uart_config));

    ESP_ERROR_CHECK(
        uart_driver_install(
            UART_PORT,
            BUFFER_SIZE * 2,
            0,
            0,
            NULL,
            0));

    ESP_LOGI(TAG, "Waiting for Raspberry Pi commands...");

    uint8_t data[BUFFER_SIZE];

    while (1)
    {
        int length = uart_read_bytes(
            UART_PORT,
            data,
            BUFFER_SIZE - 1,
            pdMS_TO_TICKS(100));

        if (length > 0)
        {
            data[length] = '\0';

            ESP_LOGI(TAG, "Received: %s", data);

            if (strstr((char *)data, "PING") != NULL)
            {
                uart_write_bytes(UART_PORT, "PONG\n", 5);
            }
            else if (strstr((char *)data, "STOP") != NULL)
            {
                both_stop();
                uart_write_bytes(UART_PORT, "OK STOP\n", 8);
            }
            else if (strstr((char *)data, "SENSORS") != NULL)
            {
                both_stop();

                float distance;
                esp_err_t result;

                // Test front sensor
                result = hcsr04_read_cm(&distance);

                if (result == ESP_OK)
                    ESP_LOGI(TAG, "FRONT: %.1f cm", distance);
                else
                    ESP_LOGW(TAG, "FRONT FAILED: %s", esp_err_to_name(result));

                vTaskDelay(pdMS_TO_TICKS(60));

                // Test left sensor
                result = hcsr04_read_left_cm(&distance);

                if (result == ESP_OK)
                    ESP_LOGI(TAG, "LEFT: %.1f cm", distance);
                else
                    ESP_LOGW(TAG, "LEFT FAILED: %s", esp_err_to_name(result));

                vTaskDelay(pdMS_TO_TICKS(60));

                // Test right sensor
                result = hcsr04_read_right_cm(&distance);

                if (result == ESP_OK)
                    ESP_LOGI(TAG, "RIGHT: %.1f cm", distance);
                else
                    ESP_LOGW(TAG, "RIGHT FAILED: %s", esp_err_to_name(result));

                uart_write_bytes(UART_PORT, "OK SENSORS\n", 11);
            }
            else if (strstr((char *)data, "FORWARD") != NULL)
            {
                float front_distance_cm;

                esp_err_t distance_result = hcsr04_read_cm(&front_distance_cm);

                if (distance_result == ESP_OK)
                {
                    ESP_LOGI(TAG, "Front distance: %.1f cm", front_distance_cm);

                    if (front_distance_cm > FOLLOW_DISTANCE_CM)
                    {
                        both_forward();
                        uart_write_bytes(UART_PORT, "OK FORWARD\n", 11);
                    }
                    else
                    {
                        both_stop();
                        uart_write_bytes(UART_PORT, "OK HOLD\n", 8);
                    }
                }
                else
                {
                    both_stop();
                    ESP_LOGW(TAG, "Front distance read failed - stopping");
                    uart_write_bytes(UART_PORT, "OK STOP\n", 8);
                }
            }
            else if (strstr((char *)data, "REVERSE") != NULL)
            {
                both_reverse();
                uart_write_bytes(UART_PORT, "OK REVERSE\n", 11);
            }
            else if (strstr((char *)data, "LEFT") != NULL)
            {
                float left_distance_cm;

                esp_err_t result = hcsr04_read_left_cm(&left_distance_cm);

                if (result == ESP_OK &&
                    left_distance_cm > SIDE_STOP_DISTANCE_CM)
                {
                    steer_left();
                    uart_write_bytes(UART_PORT, "OK LEFT\n", 8);
                }
                else
                {
                    both_stop();
                    ESP_LOGW(TAG, "LEFT blocked - wall or sensor error");
                    uart_write_bytes(UART_PORT, "OK HOLD\n", 8);
                }
            }
            else if (strstr((char *)data, "RIGHT") != NULL)
            {
                float right_distance_cm;

                esp_err_t result = hcsr04_read_right_cm(&right_distance_cm);

                if (result == ESP_OK &&
                    right_distance_cm > SIDE_STOP_DISTANCE_CM)
                {
                    steer_right();
                    uart_write_bytes(UART_PORT, "OK RIGHT\n", 9);
                }
                else
                {
                    both_stop();
                    ESP_LOGW(TAG, "RIGHT blocked - wall or sensor error");
                    uart_write_bytes(UART_PORT, "OK HOLD\n", 8);
                }
            }
            else
            {
                uart_write_bytes(UART_PORT, "UNKNOWN COMMAND\n", 16);
            }
        }
    }
}
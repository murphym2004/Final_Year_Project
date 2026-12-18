#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "motors.h"
#include "hcsr04.h"

// Serial settings used to communicate with main.py and serialM.py on the Pi
#define UART_PORT UART_NUM_0
#define BUFFER_SIZE 128
#define FOLLOW_DISTANCE_CM 120.0f
#define SIDE_STOP_DISTANCE_CM 25.0f
#define COMMAND_TIMEOUT_US 1000000LL
// Distance limits and reverse timing used in the ROAM block below
#define ROAM_FRONT_DISTANCE_CM 50.0f
#define ROAM_PIVOT_CLEARANCE_CM 28.0f
#define ROAM_MIN_FRONT_CM 20.0f
#define ROAM_SIDE_DISTANCE_CM 50.0f
#define ROAM_REVERSE_DISTANCE_CM 35.0f
#define ROAM_REVERSE_TIME_MS 600
#define ROAM_STEER_MIN_CM 25.0f
static const char *TAG = "PI_COMM";

void app_main(void)
{
    // Initialise motors (motors.c) and ultrasonic sensors (hcsr04.c)
    motor_gpio_init();
    both_stop();

    ESP_ERROR_CHECK(hcsr04_init());//checks config for errors

    // Set up UART to match the Raspberry Pi serial settings
    uart_config_t uart_config = {
        .baud_rate = 115200,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT};
//checks if uart config is succesfull
    ESP_ERROR_CHECK(uart_param_config(UART_PORT, &uart_config));

    ESP_ERROR_CHECK(
        uart_driver_install(
            UART_PORT,
            BUFFER_SIZE * 2,
            0,
            0,
            NULL,
            0));

    ESP_LOGI(TAG, "PWM firmware ready");

    uint8_t data[BUFFER_SIZE];
    uint8_t received_byte;
    int command_length = 0;
    int discard_command = 0;

    int64_t last_motion_command_us = 0;
    int roam_reverse_used = 0;
    int roam_turn_direction = 0;

    while (1)
    {
        // Read incoming commands from the Pi
        int length = uart_read_bytes(
            UART_PORT,
            &received_byte,
            1,
            pdMS_TO_TICKS(100));//100 ms to wait for incoming data

        // Stop if no movement command has refreshed the timer for 1 second
        if (last_motion_command_us != 0 &&
            esp_timer_get_time() - last_motion_command_us >= COMMAND_TIMEOUT_US)
        {
            both_stop();
            last_motion_command_us = 0;

            ESP_LOGW(TAG, "Communication timeout - stopping robot");
        }
       if (length <= 0)
    continue;

// Collect characters until a complete command arrives
        if (received_byte != '\n')
        {
            if (!discard_command)
            {
                if (command_length < BUFFER_SIZE - 1 &&
                    received_byte >= 32 && received_byte <= 126)
                {
                    data[command_length++] = received_byte;
                }
                else
                {
                    discard_command = 1;
                    command_length = 0;
                    both_stop();
                    last_motion_command_us = 0;
                }
            }

            continue;
        }

        if (discard_command)
        {
            discard_command = 0;
            command_length = 0;
            continue;
        }

        // Complete the command string
        data[command_length] = '\0';
        command_length = 0;

        if (data[0] != '\0')
        {

            ESP_LOGI(TAG, "Received: %s", data);
            // Reset the turning direction when leaving ROAM
            if (strcmp((char *)data, "ROAM") != 0)
            {
                roam_turn_direction = 0;
            }
            // Check connection or stop the robot when requested by the Pi
            if (strstr((char *)data, "PING") != NULL)
            {
                uart_write_bytes(UART_PORT, "PONG\n", 5);
            }
            else if (strcmp((char *)data, "STOP") == 0)
            {
                both_stop();
                last_motion_command_us = 0;
                uart_write_bytes(UART_PORT, "OK STOP\n", 8);
            }
            else if (strncmp((char *)data, "PWM:", 4) == 0)
            {
                unsigned left_power;
                unsigned right_power;
                char extra;

                if (sscanf((char *)data, "PWM:%3u,%3u%c",
                        &left_power, &right_power, &extra) != 2 ||
                    left_power > 100 || right_power > 100)
                {
                    both_stop();
                    last_motion_command_us = 0;

                    ESP_LOGW(TAG, "Invalid PWM command");
                    uart_write_bytes(UART_PORT, "ERR PWM\n", 8);
                }
                else
                {
                    float front_distance_cm = 0;
                    float left_distance_cm = 0;
                    float right_distance_cm = 0;

                    // Read all three ultrasonic sensors
                    esp_err_t front_result =
                        hcsr04_read_cm(&front_distance_cm);

                    vTaskDelay(pdMS_TO_TICKS(60));

                    esp_err_t left_result =
                        hcsr04_read_left_cm(&left_distance_cm);

                    vTaskDelay(pdMS_TO_TICKS(60));

                    esp_err_t right_result =
                        hcsr04_read_right_cm(&right_distance_cm);
                        ESP_LOGI(TAG,
                                "PWM sensors: Front %.1f (%s), Left %.1f (%s), Right %.1f (%s)",
                                front_distance_cm, esp_err_to_name(front_result),
                                left_distance_cm, esp_err_to_name(left_result),
                                right_distance_cm, esp_err_to_name(right_result));


                    // Check sensor readings and available clearance
                    if (front_result == ESP_OK &&
                        left_result == ESP_OK &&
                        right_result == ESP_OK &&
                        front_distance_cm > FOLLOW_DISTANCE_CM &&
                        left_distance_cm > SIDE_STOP_DISTANCE_CM &&
                        right_distance_cm > SIDE_STOP_DISTANCE_CM &&
                        (left_power > 0 || right_power > 0))
                    {
                        drive_forward_pwm(left_power, right_power);

                        last_motion_command_us = esp_timer_get_time();

                        ESP_LOGI(TAG, "PWM: Left %u%% Right %u%%",
                                left_power, right_power);

                        uart_write_bytes(UART_PORT, "OK PWM\n", 7);
                    }
                    else
                    {
                        both_stop();
                        last_motion_command_us = 0;

                        ESP_LOGW(TAG, "PWM blocked - clearance or sensor error");

                        uart_write_bytes(UART_PORT, "OK HOLD\n", 8);
                    }
                }
            }
            // Test each ultrasonic sensor using the functions in hcsr04.c
            else if (strstr((char *)data, "SENSORS") != NULL)
            {
                both_stop();
                last_motion_command_us = 0;

                float distance; //stores distance
                esp_err_t result;//error status 

                // Test front sensor
                result = hcsr04_read_cm(&distance);//result stores error status//&distance -memory address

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
            // Roam when requested by main.py on the Pi
            else if (strstr((char *)data, "ROAM") != NULL)
            {
                float front_distance_cm = 0;
                float left_distance_cm = 0;
                float right_distance_cm = 0;

                // Read all three ultrasonic sensors
                esp_err_t front_result = hcsr04_read_cm(&front_distance_cm);

                vTaskDelay(pdMS_TO_TICKS(60));

                esp_err_t left_result = hcsr04_read_left_cm(&left_distance_cm);

                vTaskDelay(pdMS_TO_TICKS(60));

                esp_err_t right_result = hcsr04_read_right_cm(&right_distance_cm);
                // Retry the sensor readings once if an error occurred
                if (front_result != ESP_OK ||
                    left_result != ESP_OK ||
                    right_result != ESP_OK)
                {
                    both_stop();
                    last_motion_command_us = 0;

                    ESP_LOGW(TAG, "ROAM: Retrying sensor readings");

                    vTaskDelay(pdMS_TO_TICKS(60));
                    front_result = hcsr04_read_cm(&front_distance_cm);

                    vTaskDelay(pdMS_TO_TICKS(60));
                    left_result = hcsr04_read_left_cm(&left_distance_cm);

                    vTaskDelay(pdMS_TO_TICKS(60));
                    right_result = hcsr04_read_right_cm(&right_distance_cm);
                }
                ESP_LOGI(TAG,
                "ROAM sensors: Front %.1f (%s), Left %.1f (%s), Right %.1f (%s), Reverse used: %d",
                front_distance_cm, esp_err_to_name(front_result),
                left_distance_cm, esp_err_to_name(left_result),
                right_distance_cm, esp_err_to_name(right_result),
                roam_reverse_used);

                // Stop if any sensor reading fails
                if (front_result != ESP_OK ||
                    left_result != ESP_OK ||
                    right_result != ESP_OK)
                {
                    both_stop();
                    last_motion_command_us = 0;

                    ESP_LOGW(TAG, "ROAM blocked - sensor error");
                    uart_write_bytes(UART_PORT, "OK HOLD\n", 8);
                }
                else
                {
                    ESP_LOGI(TAG, "ROAM: Front %.1f Left %.1f Right %.1f",
                             front_distance_cm,
                             left_distance_cm,
                             right_distance_cm);
                    // Allow another reverse attempt once the path is clear
                    if (front_distance_cm > ROAM_FRONT_DISTANCE_CM &&
                        left_distance_cm > ROAM_SIDE_DISTANCE_CM &&
                        right_distance_cm > ROAM_SIDE_DISTANCE_CM)
                    {
                        roam_reverse_used = 0;
                        roam_turn_direction = 0;
                    }
                    // Front obstacle
                    // Recover from a front obstacle or narrowing passage
                    if (front_distance_cm <= ROAM_FRONT_DISTANCE_CM ||
                        (left_distance_cm <= ROAM_SIDE_DISTANCE_CM &&
                        right_distance_cm <= ROAM_SIDE_DISTANCE_CM))
                    {
                        both_stop();
                        last_motion_command_us = 0;

                        // Check if there is enough clearance to pivot
                        if (front_distance_cm > ROAM_MIN_FRONT_CM &&
                            left_distance_cm > ROAM_PIVOT_CLEARANCE_CM &&
                            right_distance_cm > ROAM_PIVOT_CLEARANCE_CM)
                        {
                            // Select a turning direction
                            if (roam_turn_direction == 0)
                            {
                                if (left_distance_cm >= right_distance_cm)
                                    roam_turn_direction = 1;
                                else
                                    roam_turn_direction = 2;
                            }

                            // Continue pivoting in the selected direction
                            if (roam_turn_direction == 1)
                            {
                                turn_left();
                                ESP_LOGI(TAG, "ROAM: Recovery pivot left");
                            }
                            else
                            {
                                turn_right();
                                ESP_LOGI(TAG, "ROAM: Recovery pivot right");
                            }

                            // Stop before taking the next sensor readings
                            vTaskDelay(pdMS_TO_TICKS(100));
                            both_stop();
                        }
                       // Use a short steering movement if a pivot is restricted
                        else if (front_distance_cm > ROAM_FRONT_DISTANCE_CM &&
                                left_distance_cm > ROAM_STEER_MIN_CM &&
                                right_distance_cm > ROAM_STEER_MIN_CM &&
                                (left_distance_cm > ROAM_PIVOT_CLEARANCE_CM ||
                                right_distance_cm > ROAM_PIVOT_CLEARANCE_CM))
                        {
                            roam_turn_direction = 0;

                            if (left_distance_cm > right_distance_cm)
                            {
                                steer_left();
                                ESP_LOGI(TAG, "ROAM: Recovery steer left");
                            }
                            else
                            {
                                steer_right();
                                ESP_LOGI(TAG, "ROAM: Recovery steer right");
                            }

                            vTaskDelay(pdMS_TO_TICKS(100));
                            both_stop();
                            last_motion_command_us = 0;
                        }
                        else
                        {
                            // Allow one short reverse attempt
                            if (!roam_reverse_used &&
                                front_distance_cm <= ROAM_REVERSE_DISTANCE_CM)
                            {
                                roam_reverse_used = 1;

                                ESP_LOGI(TAG, "ROAM: Reversing from obstacle");

                                both_reverse();

                                vTaskDelay(pdMS_TO_TICKS(ROAM_REVERSE_TIME_MS));

                                both_stop();
                                last_motion_command_us = 0;
                            }
                            else
                            {
                                ESP_LOGW(TAG, "ROAM: Insufficient turning clearance");
                            }
                        }
                        }
                    // Wall on the left - steer right
                    else if (left_distance_cm <= ROAM_SIDE_DISTANCE_CM)
                    {
                        steer_right();
                        last_motion_command_us = esp_timer_get_time();

                        ESP_LOGI(TAG, "ROAM: Avoiding left wall");
                    }

                    // Wall on the right - steer left
                    else if (right_distance_cm <= ROAM_SIDE_DISTANCE_CM)
                    {
                        steer_left();
                        last_motion_command_us = esp_timer_get_time();

                        ESP_LOGI(TAG, "ROAM: Avoiding right wall");
                    }

                    // Path clear
                    else
                    {
                        both_forward();
                        last_motion_command_us = esp_timer_get_time();

                        ESP_LOGI(TAG, "ROAM: Moving forward");
                    }

                    uart_write_bytes(UART_PORT, "OK ROAM\n", 8);
                }
            }
            // Follow forward only if the front sensor shows enough distance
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
                        last_motion_command_us = esp_timer_get_time();
                        uart_write_bytes(UART_PORT, "OK FORWARD\n", 11);
                    }
                    else
                    {
                        both_stop();
                        last_motion_command_us = 0;
                        uart_write_bytes(UART_PORT, "OK HOLD\n", 8);
                    }
                }
                else
                {
                    both_stop();
                    last_motion_command_us = 0;
                    ESP_LOGW(TAG, "Front distance read failed - stopping");
                    uart_write_bytes(UART_PORT, "OK STOP\n", 8);
                }
            }
            else if (strstr((char *)data, "REVERSE") != NULL)
            {
                both_reverse();
                uart_write_bytes(UART_PORT, "OK REVERSE\n", 11);
                last_motion_command_us = esp_timer_get_time();
            }
            // Follow-me steering uses motors.c and checks the sensor on the turning side
            else if (strstr((char *)data, "LEFT") != NULL)
            {
                float left_distance_cm;

                esp_err_t result = hcsr04_read_left_cm(&left_distance_cm);

                if (result == ESP_OK &&
                    left_distance_cm > SIDE_STOP_DISTANCE_CM)
                {
                    steer_left();
                    uart_write_bytes(UART_PORT, "OK LEFT\n", 8);
                    last_motion_command_us = esp_timer_get_time();
                }
                else
                {
                    both_stop();
                    last_motion_command_us = 0;
                    ESP_LOGW(TAG, "LEFT blocked - wall or sensor error");
                    uart_write_bytes(UART_PORT, "OK HOLD\n", 8);
                }
            }
            // Check the right side before steering towards the person
            else if (strstr((char *)data, "RIGHT") != NULL)
            {
                float right_distance_cm;

                esp_err_t result = hcsr04_read_right_cm(&right_distance_cm);

                if (result == ESP_OK &&
                    right_distance_cm > SIDE_STOP_DISTANCE_CM)
                {
                    steer_right();
                    uart_write_bytes(UART_PORT, "OK RIGHT\n", 9);
                    last_motion_command_us = esp_timer_get_time();
                }
                else
                {
                    both_stop();
                    last_motion_command_us = 0;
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
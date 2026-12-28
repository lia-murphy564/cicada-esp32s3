#include <stdio.h>
#include <atomic>

#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"

constexpr uart_port_t PORT = UART_NUM_1;
constexpr int TX_PIN = 17;
constexpr int RX_PIN = 18;

QueueHandle_t txQueue;
QueueHandle_t rxQueue;

std::atomic<int> lastTx{-1};
std::atomic<int> lastRx{-1};

void txTask(void*) {
    uint8_t b = 0;
    while (true) {
        uart_write_bytes(PORT, &b, 1);
        lastTx = b;
        b++;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void rxTask(void*) {
    uint8_t b;
    while (true) {
        if (uart_read_bytes(PORT, &b, 1, portMAX_DELAY) == 1) {
            lastRx = b;
        }
    }
}

void printTask(void*) {
    while (true) {
        printf("tx: %d, rx: %d\n", lastTx.load(), lastRx.load());
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

extern "C" void app_main(void)
{
    gpio_set_pull_mode((gpio_num_t)RX_PIN, GPIO_PULLUP_ONLY);  // needs driver/gpio.h

    uart_config_t config = {};
    config.baud_rate = 115200;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;

    // RX ring buffer = 1024 bytes, no TX buffer, no event queue
    ESP_ERROR_CHECK(uart_driver_install(PORT, 1024, 0, 0, nullptr, 0));
    ESP_ERROR_CHECK(uart_param_config(PORT, &config));
    ESP_ERROR_CHECK(uart_set_pin(PORT, TX_PIN, RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    xTaskCreate(txTask, "tx", 4096, nullptr, 5, nullptr);  // stack is in bytes
    xTaskCreate(rxTask, "rx", 4096, nullptr, 6, nullptr);  // higher priority, so reads come first
    xTaskCreate(printTask, "print", 4096, nullptr, 4, nullptr);
}

#pragma once

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "dev/Handshake.h"

constexpr uart_port_t PORT = UART_NUM_1;
constexpr int TX_PIN = 17;
constexpr int RX_PIN = 18;
constexpr int UART_BAUD = 115200;

static QueueHandle_t uartQueue;

static void onUartReceive(void *)
{
    uint8_t buf[maxCobsFrame];
    size_t len = 0;

    while (true)
    {
        uint8_t b;
        if (uart_read_bytes(PORT, &b, 1, portMAX_DELAY) != 1) continue;

        if (b != 0x00)
        {
            if (len < sizeof(buf)) buf[len] = b;
            len++;  // keeps counting past the end, so we know it was too long
            continue;
        }

        MsgFrame frame;
        if (len > 0 && len <= sizeof(buf) && decodeFrame(frame, buf, len))
            xQueueSend(uartQueue, &frame, 0);
        else if (len > 0)
            ESP_LOGW("uart", "bad frame (%u bytes)", (unsigned)len);
        len = 0;
    }
}

void uartInit()
{
    uartQueue = xQueueCreate(32, sizeof(MsgFrame)); 
    
    uart_config_t config = {};
    config.baud_rate  = UART_BAUD;
    config.data_bits  = UART_DATA_8_BITS;
    config.parity     = UART_PARITY_DISABLE;
    config.stop_bits  = UART_STOP_BITS_1;
    config.flow_ctrl  = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;

    ESP_ERROR_CHECK(uart_driver_install(PORT, 1024, 0, 0, nullptr, 0));
    ESP_ERROR_CHECK(uart_param_config(PORT, &config));
    ESP_ERROR_CHECK(uart_set_pin(PORT, TX_PIN, RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    xTaskCreate(onUartReceive, "uartRx", 4096, nullptr, 6, nullptr);
}

static void uartSend(const MsgFrame &frame)
{
    uint8_t out[maxCobsFrame + 1];
    size_t len = encodeFrame(frame, out);
    if (len > 0)
        uart_write_bytes(PORT, out, len);
}

static bool uartReceive(MsgFrame &frame, TickType_t wait)
{
    return xQueueReceive(uartQueue, &frame, wait) == pdTRUE;
}
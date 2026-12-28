#include <stdio.h>
#include <atomic>
#include <algorithm>

#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_mac.h"
#include "esp_log.h"

#include "MidiMessage.h"
#include "Device.h"
#include "Handshake.h"
#include "DeviceServer.h"
#include "DeviceClient.h"

constexpr uart_port_t PORT = UART_NUM_1;
constexpr int TX_PIN = 17;
constexpr int RX_PIN = 18;

QueueHandle_t txQueue;
QueueHandle_t rxQueue;

std::atomic<int> lastTx{-1};
std::atomic<int> lastRx{-1};

static char tag[8];

void buildTag()
{
    uint8_t mac[6];
    esp_efuse_mac_get_default(mac);
    snprintf(tag, sizeof(tag), "[%02x%02x] ", mac[4], mac[5]);
    ESP_LOGI("main", "mac %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void LOG_UART(const char *fmt, ...) {
    char buf[256];
    int t = snprintf(buf, sizeof(buf), "%s", tag);

    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(buf + t, sizeof(buf) - t, fmt, args);
    va_end(args);

    if (len > 0) {
        int n = std::min(t + len, (int)sizeof(buf) - 1);
        uart_write_bytes(PORT, buf, n);
        printf("(%lu) tx: %.*s", (unsigned long)esp_log_timestamp(), n, buf);
    }
}

void txTask(void*) {
    uint8_t b = 0;
    while (true) {
        LOG_UART("this is a log message %u\n", b);
        lastTx = b;
        b++;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void rxTask(void*) {
    uint8_t b;
    char line[256];
    size_t len = 0;
    while (true) {
        if (uart_read_bytes(PORT, &b, 1, portMAX_DELAY) != 1) continue;
        if (b == '\n' || len == sizeof(line) - 1) {
            line[len] = '\0';
            printf("(%lu) rx: %s\n", (unsigned long)esp_log_timestamp(), line);
            len = 0;
        } else if (b != '\r') {
            line[len++] = b;
        }
    }
}

static uint32_t nowMs() {
    return esp_log_timestamp();
}

static void sendFrame(const MsgFrame &f)
{
    uint8_t buf[maxCobsFrame + 1];
    size_t size = encodeFrame(f, buf);
    if (size != 0)
        uart_write_bytes(PORT, buf, size);
}

static HubHandshake hubHandshake(sendFrame);

void hubTask(void*)
{

}

extern "C" void app_main(void)
{
    buildTag();

    uart_config_t config = {};
    config.baud_rate = 115200;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;

    ESP_ERROR_CHECK(uart_driver_install(PORT, 1024, 1024, 0, nullptr, 0));
    ESP_ERROR_CHECK(uart_param_config(PORT, &config));
    ESP_ERROR_CHECK(uart_set_pin(PORT, TX_PIN, RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    gpio_set_pull_mode((gpio_num_t)RX_PIN, GPIO_PULLUP_ONLY);

    // xTaskCreate(txTask, "tx", 4096, nullptr, 5, nullptr);
    // xTaskCreate(rxTask, "rx", 4096, nullptr, 6, nullptr);

    DeviceInfo deviceInfo;
    loadDeviceInfo(deviceInfo, deviceInfoJson);

    while (true) {
        printf("%s\n", deviceInfoJson); 
        vTaskDelay(10000 / portTICK_PERIOD_MS);
    }
}

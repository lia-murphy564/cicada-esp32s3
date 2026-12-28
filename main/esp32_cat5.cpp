#include <stdio.h>
#include <atomic>
#include <algorithm>

#include "driver/uart.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_mac.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_random.h"

#include "MidiMessage.h"
#include "Device.h"
#include "Handshake.h"
#include "DeviceServer.h"
#include "DeviceClient.h"
#include "uartcom.h"
#include "Can.h"
#include "ESPNow.h"
#include "UsbMidi.h"
#include "devicerole.h"

constexpr uint32_t pingIntervalMs = 50;
constexpr TickType_t readTimeoutTicks = pdMS_TO_TICKS(10) > 0 ? pdMS_TO_TICKS(10) : 1;

static constexpr const char *TAG_MAIN = "MAIN";


const ControlDesc moduleControls[] = {
    {0, 0, 20},  // pot
    // {0, 0, 21},  // pot
    // {0, 0, 22},
};

constexpr uint8_t controlCount = sizeof(moduleControls) / sizeof(moduleControls[0]);

// DeviceServer server(uartSend);
// DeviceClient client(uartSend, 1, moduleControls, sizeof(moduleControls) / sizeof(moduleControls[0]));

static QueueHandle_t localQueue = nullptr;

struct LocalMsg
{
    MsgFrame frame;
    bool toServer;
};

static void serverSend(const MsgFrame &frame)
{
    espNowSend(frame);
    LocalMsg msg = { frame, false }; // we are the server
    xQueueSend(localQueue, &msg, 0);
}

static void clientSend(const MsgFrame &frame)
{
    if (!isServer)
    {
        espNowSend(frame);
        return;
    }
    LocalMsg msg = { frame, true }; // sending to server
    xQueueSend(localQueue, &msg, 0);
}

DeviceServer server(serverSend, usbMidiSend);
DeviceClient client(clientSend, 1, moduleControls, sizeof(moduleControls) / sizeof(moduleControls[0]));

template <typename Device>
void uartTask(void *arg)
{
    Device &device = *static_cast<Device *>(arg);

    while (true)
    {
        MsgFrame frame;
        if (uartReceive(frame, pdMS_TO_TICKS(10)))
            device.onFrameReceived(frame, nowMs());
        device.ping(nowMs());
    }
}

void canTask(void *)
{
    canInit(GPIO_NUM_15, GPIO_NUM_16);

    CanMsg out = { getMac(), 0x01 };
    printf("id: 0x%03lx\n", (unsigned long)out.id);

    while (true)
    {
        if (canSend(out)) printf("tx %u\n", out.value++);
        else              printf("no ACK, is the other board on?\n");

        CanMsg in;
        while (canReceive(in))
            printf("rx 0x%03lx: %u\n", (unsigned long)in.id, in.value);

        canPrintStatus();
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

// template <typename Device>
// void espNowTask(void *arg)
// {
//     Device &device = *static_cast<Device *>(arg);

//     while (true)
//     {
//         MsgFrame frame;
//         if (espNowReceive(frame, pdMS_TO_TICKS(10)))
//             device.onFrameReceived(frame, nowMs());
//         device.ping(nowMs());
//     }
// }

void fakePotTask(void *)
{
    uint16_t values[controlCount] = {};

    while (true)
    {
        for (uint8_t i = 0; i < controlCount; i++)
        {
            client.sendData(i, values[i]);
            values[i] = (values[i] + 32 * (i + 1)) % 4096;  // pot 0 slowest, pot 3 fastest
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

static void serverClaimTask(void *)
{
    ESP_LOGI("role", "saved role: %s", getDeviceRole() ? "server" : "client");
    // boot
    isServer = !waitForServerClaim(2000 + esp_random() % 2000);
    setServerStatusLed(isServer);
    setDeviceRole(isServer);
    ESP_LOGI("serverClaimTask", "role: %s", isServer ? "server" : "client");

    while (true)
    {
        if (!isServer)
        {
            // keep looping while we hear the server, stop when it goes quiet
            while (waitForServerClaim(1000 + esp_random() % 1000)) {}

            // take over as server
            isServer = true;
            setServerStatusLed(isServer);
            setDeviceRole(isServer);
            ESP_LOGI("serverClaim", "server went quiet, taking over");
        }
        serverAnnounce(isServer);

        // stepping down as server
        isServer = !isServer;
        setServerStatusLed(isServer);
        setDeviceRole(isServer);

        ESP_LOGI("serverClaim", "newer server, stepping down");
    }
}

constexpr gpio_num_t claimButtonPin = GPIO_NUM_0;

static void buttonTask(void *)
{
    gpio_set_direction(claimButtonPin, GPIO_MODE_INPUT);
    gpio_set_pull_mode(claimButtonPin, GPIO_PULLUP_ONLY);

    int held = 0;
    while (true)
    {
        // pressed = 0. Held for ~50 ms = a real press
        held = gpio_get_level(claimButtonPin) == 0 ? held + 1 : 0;
        if (held == 5)
            claimRequested = true;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void espNowTask(void *)
{
    while (true)
    {
        MsgFrame frame;
        if (espNowReceive(frame, pdMS_TO_TICKS(10)))
        {
            if (frame.type == MsgType::serverClaim)
                xSemaphoreGive(claimSignal);
            else if (isServer)
                server.onFrameReceived(frame, nowMs());
            else // client
                client.onFrameReceived(frame, nowMs());
        }

        LocalMsg msg;
        while (xQueueReceive(localQueue, &msg, 0) == pdTRUE)
        {
            if (!msg.toServer)
                client.onFrameReceived(msg.frame, nowMs());
            else if (isServer)
                server.onFrameReceived(msg.frame, nowMs());
        }

        if (isServer) 
            server.ping(nowMs());
        client.ping(nowMs());
    }
}

extern "C" void app_main(void)
{
    // uartInit();
    // ESP_LOGI(TAG_MAIN, "start, UART%d tx %d rx %d @ %d", PORT, TX_PIN, RX_PIN, UART_BAUD);
    // xTaskCreate(hubTask, "hub", 4096, nullptr, 5, nullptr);
    // xTaskCreate(moduleTask, "module", 4096, nullptr, 5, nullptr);

    // xTaskCreate(uartTask<DeviceServer>, "server", 4096, &server, 5, nullptr);
    // xTaskCreate(uartTask<DeviceClient>, "client", 4096, &client, 5, nullptr);


    // xTaskCreate(espNowTask<DeviceServer>, "server", 4096, &server, 5, nullptr);

    vTaskDelay(pdMS_TO_TICKS(100));

    espNowInit();
    usbMidiInit();

    localQueue = xQueueCreate(64, sizeof(LocalMsg));
    claimSignal = xSemaphoreCreateBinary();

    xTaskCreate(espNowTask, "espnow", 4096, nullptr, 5, nullptr);
    xTaskCreate(serverClaimTask, "serverClaim", 4096, nullptr, 3, nullptr);
    xTaskCreate(buttonTask, "button", 2048, nullptr, 2, nullptr);





    // xTaskCreate(espNowTask<DeviceClient>, "client", 4096, &client, 5, nullptr);
    xTaskCreate(fakePotTask, "fakePot", 4096, nullptr, 4, nullptr);

}





// QueueHandle_t txQueue;
// QueueHandle_t rxQueue;

// std::atomic<int> lastTx{-1};
// std::atomic<int> lastRx{-1};

// static char tag[8];

// void buildTag()
// {
//     uint8_t mac[6];
//     esp_efuse_mac_get_default(mac);
//     snprintf(tag, sizeof(tag), "[%02x%02x] ", mac[4], mac[5]);
//     ESP_LOGI("main", "mac %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
// }

// void LOG_UART(const char *fmt, ...) {
//     char buf[256];
//     int t = snprintf(buf, sizeof(buf), "%s", tag);

//     va_list args;
//     va_start(args, fmt);
//     int len = vsnprintf(buf + t, sizeof(buf) - t, fmt, args);
//     va_end(args);

//     if (len > 0) {
//         int n = std::min(t + len, (int)sizeof(buf) - 1);
//         uart_write_bytes(PORT, buf, n);
//         printf("(%lu) tx: %.*s", (unsigned long)esp_log_timestamp(), n, buf);
//     }
// }

// void txTask(void*) {
//     uint8_t b = 0;
//     while (true) {
//         LOG_UART("this is a log message %u\n", b);
//         lastTx = b;
//         b++;
//         vTaskDelay(pdMS_TO_TICKS(1000));
//     }
// }

// void rxTask(void*) {
//     uint8_t b;
//     char line[256];
//     size_t len = 0;
//     while (true) {
//         if (uart_read_bytes(PORT, &b, 1, portMAX_DELAY) != 1) continue;
//         if (b == '\n' || len == sizeof(line) - 1) {
//             line[len] = '\0';
//             printf("(%lu) rx: %s\n", (unsigned long)esp_log_timestamp(), line);
//             len = 0;
//         } else if (b != '\r') {
//             line[len++] = b;
//         }
//     }
// }

// static uint32_t nowMs() {
//     return esp_log_timestamp();
// }

// static void sendFrame(const MsgFrame &f)
// {
//     uint8_t buf[maxCobsFrame + 1];
//     size_t size = encodeFrame(f, buf);
//     if (size != 0)
//         uart_write_bytes(PORT, buf, size);
// }

// static HubHandshake hubHandshake(sendFrame);

// void hubTask(void*)
// {

// }

// extern "C" void app_main(void)
// {
//     buildTag();

//     uart_config_t config = {};
//     config.baud_rate = 115200;
//     config.data_bits = UART_DATA_8_BITS;
//     config.parity = UART_PARITY_DISABLE;
//     config.stop_bits = UART_STOP_BITS_1;
//     config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
//     config.source_clk = UART_SCLK_DEFAULT;

//     ESP_ERROR_CHECK(uart_driver_install(PORT, 1024, 1024, 0, nullptr, 0));
//     ESP_ERROR_CHECK(uart_param_config(PORT, &config));
//     ESP_ERROR_CHECK(uart_set_pin(PORT, TX_PIN, RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
//     gpio_set_pull_mode((gpio_num_t)RX_PIN, GPIO_PULLUP_ONLY);

//     // xTaskCreate(txTask, "tx", 4096, nullptr, 5, nullptr);
//     // xTaskCreate(rxTask, "rx", 4096, nullptr, 6, nullptr);

//     DeviceInfo deviceInfo;
//     loadDeviceInfo(deviceInfo, deviceInfoJson);

//     while (true) {
//         printf("%s\n", deviceInfoJson); 
//         vTaskDelay(10000 / portTICK_PERIOD_MS);
//     }
// }

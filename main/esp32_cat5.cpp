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

#include "midi/MidiMessage.h"
#include "dev/Device.h"
#include "dev/Handshake.h"
#include "dev/DeviceServer.h"
#include "dev/DeviceClient.h"
#include "com/UartCom.h"
#include "com/CanCom.h"
#include "com/ESPNowCom.h"
#include "midi/UsbMidi.h"
#include "dev/DeviceRole.h"
#include "virtualcontrol.h"
#include "drivers/i2c_driver.h"
#include "display/ssd1306.h"

#include <LovyanGFX.hpp>

constexpr uint32_t pingIntervalMs = 50;
constexpr TickType_t readTimeoutTicks = pdMS_TO_TICKS(10) > 0 ? pdMS_TO_TICKS(10) : 1;

static constexpr const char *TAG_MAIN = "MAIN";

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

static void screenTask(void *arg)
{
    auto &screen = *static_cast<lgfx::LGFX_Device *>(arg);
    for (;;)
    {
        screen.startWrite();
        screen.fillScreen(TFT_BLACK);
        drawHeader(screen, isServer, 1, 0);
        drawRow(screen, 0, 1, 20, "button", 127);
        drawRow(screen, 1, 1, 21, "pot", 64);
        drawRow(screen, 2, 1, 22, "encRight", 0);
        drawRow(screen, 3, 1, 23, "encLeft", 0);
        screen.endWrite();
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

static i2c_master_bus_handle_t bus = nullptr;
static i2c_master_dev_handle_t oled = nullptr;

static lgfx::Bus_I2C lgfxBus;
static lgfx::Panel_SSD1306 panel;
static lgfx::LGFX_Device screen;

extern "C" void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(100));

    // oledTest(bus, oled);
    // ESP_ERROR_CHECK(i2cBegin(bus, GPIO_NUM_8, GPIO_NUM_9));  // sda, scl (S3)
    // ESP_ERROR_CHECK(i2c_master_probe(bus, 0x3C, 50));        // did anything ACK?
    // ESP_ERROR_CHECK(i2cAddDevice(bus, 0x3C, oled));
    // const uint8_t allOn[] = {0x00, 0x8D, 0x14, 0xA5, 0xAF};
    // ESP_ERROR_CHECK(i2c_master_transmit(oled, allOn, sizeof(allOn), 100));

    if (screenBegin(lgfxBus, panel, screen, GPIO_NUM_8, GPIO_NUM_9))
        xTaskCreate(screenTask, "screen", 4096, &screen, 1, nullptr);
    else
        ESP_LOGW("screen", "no screen found");    

    espNowInit();
    usbMidiInit();

    localQueue = xQueueCreate(64, sizeof(LocalMsg));
    claimSignal = xSemaphoreCreateBinary();

    xTaskCreate(canTask, "can", 4096, nullptr, 5, nullptr);

    // xTaskCreate(espNowTask, "espnow", 4096, nullptr, 5, nullptr);
    // xTaskCreate(serverClaimTask, "serverClaim", 4096, nullptr, 3, nullptr);
    // xTaskCreate(buttonTask, "button", 2048, nullptr, 2, nullptr);
    // xTaskCreate(fakeControlsTask, "fakeControls", 4096, nullptr, 4, nullptr);
}
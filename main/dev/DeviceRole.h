#pragma once

#include "nvs.h"
#include "Handshake.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "freertos/semphr.h"
#include "com/ESPNowCom.h"

static const char *deviceRoleNvsNamespace = "devinfo";

static volatile bool isServer = false;
static volatile bool claimRequested = false;
static SemaphoreHandle_t claimSignal = nullptr;

// set as true for server, false if client
static void setDeviceRole(bool bServer)
{
    // ESP_LOGI(deviceRoleNvsNamespace, MACSTR " setRole: %u", MAC2STR(_mac), bServer);
    ESP_LOGI(deviceRoleNvsNamespace, "setRole: %u", bServer);

    nvs_handle_t nvs;
    ESP_ERROR_CHECK(nvs_open(deviceRoleNvsNamespace, NVS_READWRITE, &nvs));
    ESP_ERROR_CHECK(nvs_set_u8(nvs, "isServer", bServer));
    ESP_ERROR_CHECK(nvs_commit(nvs));  // make sure it's written to flash
    nvs_close(nvs);
}

// true if server, false if client
static bool getDeviceRole()
{
    nvs_handle_t nvs;
    uint8_t isServer = 0;

    if (nvs_open(deviceRoleNvsNamespace, NVS_READWRITE, &nvs) == ESP_OK)
    {
        nvs_get_u8(nvs, "isServer", &isServer);
        nvs_close(nvs);
    }
    ESP_LOGI(deviceRoleNvsNamespace, "getRole: %u", isServer);

    return isServer;
}

static bool waitForServerClaim(uint32_t waitMs)
{
    uint32_t start = nowMs();
    // MsgFrame frame;
    bool bOnline = false;
    while (nowMs() - start < waitMs)
    {
        if (claimRequested)
            break;

        // if (espNowReceive(frame, pdMS_TO_TICKS(50)) && frame.type == MsgType::serverClaim)
        if (xSemaphoreTake(claimSignal, pdMS_TO_TICKS(50)) == pdTRUE)
        {
            bOnline = true;
            break;
        }
    }
    // ESP_LOGI(deviceRoleNvsNamespace, "isServerOnline: %u", !bOnline);

    return bOnline;
}

static void serverAnnounce(bool isServer)
{
    ESP_LOGI(deviceRoleNvsNamespace, "BEGIN serverAnnounce: %u", isServer);

	if (!isServer)
    {
        ESP_LOGI(deviceRoleNvsNamespace, "END serverAnnounce: %u", isServer);
        return;
    }

    const uint32_t startMs = nowMs();

	while(isServer)
	{
        // ESP_LOGI(deviceRoleNvsNamespace, "SEND serverAnnounce claim: %u", isServer);

        claimRequested = false;

		MsgFrame frame = {};
		frame.type = MsgType::serverClaim;
		espNowSend(frame);
		// vTaskDelay(pdMS_TO_TICKS(250));

        // Listen for 250 ms. Another server? Step down, unless we only just took over
        if (waitForServerClaim(250) && nowMs() - startMs > 1000)
        {
            return;
            // esp_restart();
        }
	}
}


constexpr gpio_num_t serverLedPin = GPIO_NUM_5;

static void setServerStatusLed(bool isServer)
{
    gpio_set_direction(serverLedPin, GPIO_MODE_OUTPUT);
    gpio_set_level(serverLedPin, isServer);
}
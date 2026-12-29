#pragma once

#include <cstring>
#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "nvs_flash.h"
#include "dev/Handshake.h"

struct EspNowMsg
{
    uint8_t id;
    uint8_t value;
};

static constexpr uint8_t channel = 1;
static constexpr uint8_t broadcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

static QueueHandle_t espNowQueue;

static void onEspNowReceive(const esp_now_recv_info_t *, const uint8_t *data, int len)
{
    if (len != sizeof(MsgFrame))
        return;

    MsgFrame frame;
    memcpy(&frame, data, sizeof(frame));
    if (frame.len > MAX_FRAME_PAYLOAD_SIZE) return;  // never trust a length off the air

    xQueueSend(espNowQueue, &frame, 0);
}

static void espNowInit()
{
    espNowQueue = xQueueCreate(16, sizeof(MsgFrame));

    // ESP-NOW uses the WiFi radio, but never joins a network
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&config));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));  // keep the radio awake
    ESP_ERROR_CHECK(esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE));

    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(onEspNowReceive));

    // Even broadcast has to be added as a peer before you can send to it
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, broadcast, 6);
    peer.channel = channel;
    peer.ifidx   = WIFI_IF_STA;
    ESP_ERROR_CHECK(esp_now_add_peer(&peer));
}

static void espNowSend(const MsgFrame &frame)
{
    if (esp_now_send(broadcast, (const uint8_t *)&frame, sizeof(frame)) != ESP_OK)
        printf("espNow send failed\n");
}

static bool espNowReceive(MsgFrame &frame, TickType_t wait)
{
    return xQueueReceive(espNowQueue, &frame, wait) == pdTRUE;
}
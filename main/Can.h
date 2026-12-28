#pragma once

#include <cstring>
#include "esp_err.h"
#include "esp_log.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

struct CanMsg
{
    uint32_t id;
    uint8_t value;
};

static twai_node_handle_t node;

static QueueHandle_t rxQueue;

static uint32_t getMac()
{
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_STA));
    return 0x100 + mac[5]; // why add 0x100?
}

static void canPrintStatus()
{
    twai_node_status_t status = {};
    twai_node_get_info(node, &status, nullptr);
    printf("state %d  txErr %u  rxErr %u\n", (int)status.state,
           (unsigned)status.tx_error_count, (unsigned)status.rx_error_count);
}

static bool onCanReceive(twai_node_handle_t node, const twai_rx_done_event_data_t *, void *)
{
    uint8_t data[8] = {};
    twai_frame_t frame = {};
    frame.buffer = data;
    frame.buffer_len = sizeof(data);

    if (twai_node_receive_from_isr(node, &frame) != ESP_OK)
    {
        return false;
    }

    CanMsg msg = { frame.header.id, data[0] };

    BaseType_t taskAwake = pdFALSE;
    xQueueSendFromISR(rxQueue, &msg, &taskAwake);
    return taskAwake == pdTRUE;
}

static void canInit(gpio_num_t tx, gpio_num_t rx)
{
    rxQueue = xQueueCreate(16, sizeof(CanMsg));

    twai_onchip_node_config_t config = {};
    config.io_cfg.tx                = tx;
    config.io_cfg.rx                = rx;
    config.io_cfg.quanta_clk_out    = GPIO_NUM_NC;
    config.io_cfg.bus_off_indicator = GPIO_NUM_NC;
    config.bit_timing.bitrate       = 20000;
    config.fail_retry_cnt           = 0;  // keep retrying until another board ACKs
    config.tx_queue_depth           = 1;
    ESP_ERROR_CHECK(twai_new_node_onchip(&config, &node));

    twai_event_callbacks_t callbacks = {};
    callbacks.on_rx_done = onCanReceive;
    callbacks.on_error = nullptr;
    callbacks.on_state_change = nullptr;
    ESP_ERROR_CHECK(twai_node_register_event_callbacks(node, &callbacks, nullptr));
    ESP_ERROR_CHECK(twai_node_enable(node));
}

static bool canSend(const CanMsg &msg)
{
    static uint8_t data;
    static twai_frame_t frame;

    if (twai_node_transmit_wait_all_done(node, 10) != ESP_OK)
    {
        printf("ERROR IN CAN SEND\n");
        return false;
    }

    data = msg.value;
    frame = {};
    frame.header.id = msg.id;
    frame.buffer = &data;
    frame.buffer_len = 1;

    return twai_node_transmit(node, &frame, 0) == ESP_OK;
}

static bool canReceive(CanMsg &msg)
{
    return xQueueReceive(rxQueue, &msg, 0) == pdTRUE;
}
#pragma once

#include "driver/i2c_master.h"

inline esp_err_t i2cBegin(i2c_master_bus_handle_t &bus, gpio_num_t sda, gpio_num_t scl) {
    i2c_master_bus_config_t cfg = {};
    cfg.i2c_port = I2C_NUM_0;
    cfg.sda_io_num = sda;
    cfg.scl_io_num = scl;
    cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    cfg.glitch_ignore_cnt = 7;                // filters out tiny noise spikes
    cfg.flags.enable_internal_pullup = true;  // weak; the OLED's own do the real work
    return i2c_new_master_bus(&cfg, &bus);
}

inline esp_err_t i2cAddDevice(i2c_master_bus_handle_t bus, uint8_t addr, i2c_master_dev_handle_t &dev) {
    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = addr;
    cfg.scl_speed_hz = 400000;
    return i2c_master_bus_add_device(bus, &cfg, &dev);
}

static void oledTest(i2c_master_bus_handle_t &bus, i2c_master_dev_handle_t &oled)
{
    ESP_ERROR_CHECK(i2cBegin(bus, GPIO_NUM_8, GPIO_NUM_9));   // sda, scl (S3)

    // Call every address and note who answers.
    uint8_t found = 0;
    for (uint8_t addr = 0x08; addr < 0x78; addr++)
    {
        if (i2c_master_probe(bus, addr, 50) == ESP_OK)
        {
            ESP_LOGI("oled", "found 0x%02X", addr);
            found = addr;
        }
    }
    if (found == 0) { ESP_LOGW("oled", "nothing on the bus"); return; }

    ESP_ERROR_CHECK(i2cAddDevice(bus, found, oled));
    const uint8_t allOn[] = {0x00, 0x8D, 0x14, 0xA5, 0xAF};
    esp_err_t err = i2c_master_transmit(oled, allOn, sizeof(allOn), 100);
    ESP_LOGI("oled", "transmit: %s", esp_err_to_name(err));
}
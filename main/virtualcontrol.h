#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "dev/DeviceClient.h"

extern DeviceClient client;

const ControlDesc moduleControls[] = {
    {0, 0, 20},  // pot
    // {0, 0, 21},  // pot
    // {0, 0, 22},
};

constexpr uint8_t controlCount = sizeof(moduleControls) / sizeof(moduleControls[0]);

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
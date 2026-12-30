#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "dev/DeviceClient.h"

extern DeviceClient client;

enum : uint8_t { mockButton, mockPot, mockEncoderRight, mockEncoderLeft };

const ControlDesc moduleControls[] = {
    {0, 0, 20}, // button
    // {0, 0, 21}, // pot
    // {0, 0, 22}, // encRight
    // {0, 0, 22}, // encLeft
};

// constexpr uint8_t controlCount = sizeof(moduleControls) / sizeof(moduleControls[0]);

static void sendCc(uint8_t index, uint8_t value)
{
    client.sendData(index, value);
}

void fakeControlsTask(void *)
{
    for (uint32_t tick = 0; ; tick++)  // one tick = 20 ms
    {
        uint8_t pos = tick % 256;      // sweep up, then back down
        sendCc(mockPot, pos < 128 ? pos : 255 - pos);

        if (tick % 25 == 0)            // press or release every 500 ms
            sendCc(mockButton, (tick / 25) % 2 ? 127 : 0);

        if (tick % 12 == 0)            // 8 clicks right, 8 clicks left
        {
            uint8_t side = (tick / 96) % 2 ? mockEncoderLeft : mockEncoderRight;
            sendCc(side, 127);
            sendCc(side, 0);
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
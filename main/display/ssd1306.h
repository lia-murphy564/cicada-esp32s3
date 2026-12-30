#pragma once

#include <LovyanGFX.hpp>

static bool screenBegin(lgfx::Bus_I2C &bus, lgfx::Panel_SSD1306 &panel,
                        lgfx::LGFX_Device &screen, int sda, int scl, uint8_t addr = 0x3C)
{
    auto cfg = bus.config();
    cfg.pin_sda = sda;
    cfg.pin_scl = scl;
    cfg.i2c_addr = addr;
    bus.config(cfg);

    panel.setBus(&bus);
    screen.setPanel(&panel);
    if (!screen.init()) return false;

    screen.setRotation(2);               // use 0 if it's upside down
    return true;
}

static void drawHello(lgfx::LGFX_Device &screen)
{
    screen.drawString("hello", 0, 0);
}

static void drawRole(lgfx::LGFX_Device &screen, bool isServer)
{
    screen.startWrite();                 // draw into memory...
    screen.fillScreen(TFT_BLACK);
    screen.drawString(isServer ? "SERVER" : "CLIENT", 0, 0);
    screen.endWrite();                   // ...then send it all at once
}

static void drawHeader(lgfx::LGFXBase &gfx, bool isServer, uint8_t nodeId, uint8_t midiCh)
{
    if (isServer) gfx.fillRect(0, 0, 128, 15, TFT_WHITE);   // stays inside the 16 yellow rows
    else          gfx.drawRect(0, 0, 128, 15, TFT_WHITE);
    gfx.setTextColor(isServer ? TFT_BLACK : TFT_WHITE);

    gfx.setCursor(4, 4);
    gfx.print(isServer ? "SERVER" : "CLIENT");

    gfx.setCursor(66, 4);
    if (nodeId == 0) gfx.print("no link");
    else             gfx.printf("N%-2u CH%u", nodeId, midiCh + 1);
}

static void drawRow(lgfx::LGFXBase &gfx, int row, uint8_t node, uint8_t cc,
                    const char *name, uint8_t value)
{
    int y = 16 + row * 8;    // blue starts at pixel 16
    gfx.setTextColor(TFT_WHITE);
    gfx.setCursor(0, y);
    gfx.printf("%u", node);
    gfx.setCursor(10, y);
    gfx.printf("%u", cc);
    gfx.setCursor(32, y);
    gfx.printf("%.8s", name);                       // 8 letters fit

    gfx.drawRect(83, y, 24, 7, TFT_WHITE);
    gfx.fillRect(83, y, value * 24 / 127, 7, TFT_WHITE);

    gfx.setCursor(110, y);
    gfx.printf("%3u", value);
}
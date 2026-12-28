#pragma once

#include <cstring>

#include "Handshake.h"
#include "esp_log.h"
#include "esp_mac.h"

static constexpr const char *TAG_CLIENT = "DeviceClient";

enum class ClientState : uint8_t { announcing, configuring, running };

class DeviceClient
{
public:
    DeviceClient(SendFrame sender, uint8_t moduleType, const ControlDesc *controls, uint8_t controlCount)
            : _sender(sender), _moduleType(moduleType), _controls(controls), _controlCount(controlCount)
    {
        esp_read_mac(_mac, ESP_MAC_WIFI_STA);
        ESP_LOGI(TAG_CLIENT, "mod " MACSTR " DeviceClient init", MAC2STR(_mac));

    }

    void onFrameReceived(const MsgFrame &frame, uint32_t nowMs)
    {
        // ESP_LOGI(TAG_CLIENT, "mod " MACSTR " DeviceClient onFrameReceived", MAC2STR(_mac));

        // assign arrives with nodeId 0 (we have no ID yet), so onAssign matches on MAC instead.
        // Everything else must be addressed to us.
        if (frame.type != MsgType::assign && frame.nodeId != _nodeId)
            return;

        _lastHubMs = nowMs;  // the hub is alive

        switch(frame.type)
        {
            case MsgType::assign:
                onAssign(frame, nowMs);
                break;
            case MsgType::configRetry:
                onConfigRetry(frame);
                break;
            case MsgType::ready:
                onReady();
                break;
            default:
                break;
        }
    }
    
    void ping(uint32_t nowMs)
    {
        ESP_LOGD(TAG_CLIENT, "mod " MACSTR " DeviceClient ping", MAC2STR(_mac));

        if (_state == ClientState::announcing && nowMs - _lastSendMs >= _announceDelayMs)
            sendAnnounce(nowMs);
    }

    void sendData(uint8_t index, uint16_t value)
    {
        if (_state != ClientState::running)
            return;

        uint8_t payload[3];
        payload[0] = index;
        payload[1] = value & 0xFF; // low byte
        payload[2] = value >> 8; // high byte

        ESP_LOGI(TAG_CLIENT, "data %02X %02X %02X  (node %u index %u value %u)",
            payload[0], payload[1], payload[2], _nodeId, index, value); 

        send(MsgType::data, payload, sizeof(payload));
    }

    bool isRunning() const { return _state == ClientState::running; }
    uint8_t nodeId() const { return _nodeId; }
    uint8_t midiCh() const { return _midiChannel; }

private:
    void onAssign(const MsgFrame &frame, uint32_t nowMs)
    {
        ESP_LOGI(TAG_CLIENT, "mod " MACSTR " DeviceClient onAssign", MAC2STR(_mac));

        if (frame.len < 8) return;
        if (memcmp(frame.payload, _mac, 6) != 0) return; // already assigned

        _nodeId = frame.payload[6];
        _midiChannel = frame.payload[7];
        _state = ClientState::configuring;

        ESP_LOGI(TAG_CLIENT, "assigned client node %u ch %u", _nodeId, _midiChannel);
    }

    void onConfigRetry(const MsgFrame &frame)
    {
        ESP_LOGI(TAG_CLIENT, "mod " MACSTR " DeviceClient onConfigRetry", MAC2STR(_mac));

        if (frame.len < 1 || _state != ClientState::configuring) return;
        
        uint8_t index = frame.payload[0];
        if (index == 0xFF) { // start over with fresh
            sendConfigBegin(); 
            sendControls(0); 
        } 
        else 
            sendControls(index);   
    }

    void onReady()
    {
        ESP_LOGI(TAG_CLIENT, "mod " MACSTR " DeviceClient onReady", MAC2STR(_mac));

        _state = ClientState::running;
    }

    void sendAnnounce(uint32_t nowMs)
    {
        ESP_LOGI(TAG_CLIENT, "mod " MACSTR " DeviceClient sendAnnounce", MAC2STR(_mac));

        uint8_t payload[8];
        memcpy(payload, _mac, 6);
        payload[6] = _moduleType;
        payload[7] = protocolVersionMajor << 4;

        send(MsgType::announce, payload, sizeof(payload));
        _lastSendMs = nowMs;
    }

    void sendConfigBegin()
    {
        ESP_LOGI(TAG_CLIENT, "mod " MACSTR " DeviceClient sendConfigBegin", MAC2STR(_mac));

        send(MsgType::configBegin, &_controlCount, 1);
    }

    void sendControls(uint8_t first)
    {
        ESP_LOGI(TAG_CLIENT, "mod " MACSTR " DeviceClient sendControls", MAC2STR(_mac));

        for (uint8_t i = first; i < _controlCount; i++)
        {
            uint8_t payload[4] = { i, _controls[i].kind, _controls[i].flags, _controls[i].defaultCc };
            send(MsgType::control, payload, sizeof(payload));
        }
    }

    void send(MsgType type, const uint8_t *payload, uint8_t len)
    {
        // ESP_LOGI(TAG_CLIENT, "mod " MACSTR " DeviceClient send", MAC2STR(_mac));

        if (len > MAX_FRAME_PAYLOAD_SIZE) return;

        MsgFrame frame;
        frame.type = type;
        frame.nodeId = _nodeId;
        frame.len = len;
        if (len) memcpy(frame.payload, payload, len);
        _sender(frame);
    }

    void reset()
    {
        ESP_LOGI(TAG_CLIENT, "mod " MACSTR " DeviceClient reset", MAC2STR(_mac));

    }

    SendFrame          _sender;
    uint8_t            _mac[6] {};
    uint8_t            _moduleType;
    const ControlDesc *_controls;
    uint8_t            _controlCount;

    ClientState         _state = ClientState::announcing;
    uint8_t             _nodeId = 0;
    uint8_t             _midiChannel = 0;
    uint32_t            _lastSendMs = 0;
    uint32_t            _lastHubMs = 0;
    uint32_t            _announceDelayMs = 500;
};
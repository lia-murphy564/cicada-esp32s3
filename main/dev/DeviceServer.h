#pragma once

#include <cstring>

#include "Handshake.h"
#include "esp_log.h"
#include "esp_mac.h"

using SendMidi = void (*)(uint8_t status, uint8_t data1, uint8_t data2);

static constexpr const char *TAG_SERVER = "DeviceServer";

enum class SlotState : uint8_t { free, assigned, configuring, running, parked };

struct ModuleSlot
{
    SlotState   state          = SlotState::free;
    uint8_t     mac[6] {};
    uint8_t     moduleType     = 0;
    uint8_t     nodeId         = 0;
    uint8_t     midiCh         = 0;
    uint8_t     controlCount   = 0;
    uint32_t    received       = 0;  // bit i = control i arrived
    ControlDesc controls[maxControls]{};
    uint32_t    lastProgressMs = 0;
    uint8_t     retries        = 0;
};

class DeviceServer
{
public:
    explicit DeviceServer(SendFrame sender, SendMidi midiSender) : _sender(sender), _midiSender(midiSender)
    {
        esp_read_mac(_mac, ESP_MAC_WIFI_STA);
        ESP_LOGI(TAG_SERVER, MACSTR " DeviceServer init", MAC2STR(_mac));
    }

    void onFrameReceived(const MsgFrame &frame, uint32_t nowMs)
    {
        // ESP_LOGI(TAG_SERVER, "hub " MACSTR " DeviceServer onFrameReceived", MAC2STR(_mac));
        switch(frame.type)
        {
            case MsgType::announce: 
                onAnnounce(frame, nowMs);
                break;
            case MsgType::configBegin:
                onConfigBegin(frame, nowMs);
                break;
            case MsgType::control:
                onControl(frame, nowMs);
                break;
            case MsgType::data:
                onData(frame);
                break;
            case MsgType::heartbeat:
                onHeartbeat(frame, nowMs);
                break;
            default: 
                break;
        }
    }

    void ping(uint32_t nowMs)
    {
        ESP_LOGD(TAG_SERVER, MACSTR " DeviceServer ping", MAC2STR(_mac));

        bool heartbeat = nowMs - _lastHeartbeatMs >= heartbeatMs;
        if (heartbeat)
            _lastHeartbeatMs = nowMs;

        // heartbeat check
        for (ModuleSlot &slot : _slots)
        {
            if (slot.state != SlotState::running) continue;

            if (nowMs - slot.lastProgressMs > linkTimeoutMs)
            {
                ESP_LOGW(TAG_SERVER, "node %u lost", slot.nodeId);
                slot.state = SlotState::parked;  // keeps its MAC, so it gets the same node back
            }
            else if (heartbeat)
                send(MsgType::heartbeat, slot.nodeId, slot.mac, 6);
        }

        // if (nowMs - _lastStatusMs >= statusMs)
        // {
        //     _lastStatusMs = nowMs;
        //     sendNextStatus();
        // }

        // handshake check
        for (ModuleSlot &slot : _slots)
        {
            if (slot.state != SlotState::assigned && slot.state != SlotState::configuring)
                continue;

            if (nowMs - slot.lastProgressMs < configTimeoutMs)
                continue;

            if (slot.retries >= configMaxRetries)
            {
                slot.state = SlotState::parked;
                continue;
            }

            slot.retries++;
            slot.lastProgressMs = nowMs;

            uint8_t slotRetry = (slot.state == SlotState::assigned) ? 0xFF : firstMissing(slot.received, slot.controlCount);
            send(MsgType::configRetry, slot.nodeId, &slotRetry, 1);
        }
    }

private:
    void onAnnounce(const MsgFrame &frame, uint32_t nowMs)
    {
        ESP_LOGI(TAG_SERVER, MACSTR " DeviceServer onAnnounce", MAC2STR(_mac));

        if (frame.len < 8) return;

        const uint8_t *mac = frame.payload;
        if ((frame.payload[7] >> 4) != protocolVersionMajor) return;

        ModuleSlot *slot = findByMac(mac);
        if (!slot) // slot is empty
            slot = allocate(mac);
        if (!slot) // this means allocate failed, we should do error handling here this is awkward
            return;

        slot->moduleType = frame.payload[6];
        slot->controlCount = 0;
        slot->received = 0;
        slot->retries = 0;
        slot->lastProgressMs = nowMs;
        slot->state = SlotState::assigned;
        
        uint8_t outPayload[8];
        memcpy(outPayload, slot->mac, 6);
        outPayload[6] = slot->nodeId;
        outPayload[7] = slot->midiCh;
        send(MsgType::assign, 0, outPayload, sizeof(outPayload));
    }

    void onConfigBegin(const MsgFrame &frame, uint32_t nowMs)
    {
        ESP_LOGI(TAG_SERVER, MACSTR " DeviceServer onConfigBegin", MAC2STR(_mac));

        ModuleSlot *slot = findByNode(frame.nodeId);
        if (!slot || frame.len < 1) return;

        if (slot->state == SlotState::running)
        {
            send(MsgType::ready, slot->nodeId, nullptr, 0);
            return;
        }

        if (slot->state != SlotState::assigned && slot->state != SlotState::configuring) return;

        uint8_t count = frame.payload[0];
        if (count > maxControls) return;

        slot->controlCount = count;
        slot->received = 0;
        slot->retries = 0;
        slot->lastProgressMs = nowMs;
        slot->state = SlotState::configuring;

        if (count == 0) finalize(*slot);
    }

    void onControl(const MsgFrame &frame, uint32_t nowMs)
    {
        ESP_LOGI(TAG_SERVER, MACSTR " DeviceServer onControl", MAC2STR(_mac));

        ModuleSlot *slot = findByNode(frame.nodeId);

        if (!slot || frame.len < 4) return;

        if (slot->state == SlotState::running) // lost or corrupted ready state, so retry
        {
            send(MsgType::ready, slot->nodeId, nullptr, 0);
            return;
        }

        if (slot->state != SlotState::configuring) return;

        uint8_t index = frame.payload[0];
        if (index >= slot->controlCount) return;

        ControlDesc &control = slot->controls[index];
        control.kind = frame.payload[1];
        control.flags = frame.payload[2];
        control.defaultCc = frame.payload[3];

        slot->received |= (1u << index);
        slot->retries = 0;
        slot->lastProgressMs = nowMs;

        if (slot->received == allBits(slot->controlCount))
            finalize(*slot);
    }

    void onData(const MsgFrame &frame)
    {
        if (frame.len < 3) return;

        ModuleSlot *slot = findByNode(frame.nodeId);
        if (!slot || slot->state != SlotState::running) return;

        uint8_t index = frame.payload[0];
        if (index >= slot->controlCount) return;

        uint16_t raw = frame.payload[1] | (frame.payload[2] << 8);

        uint8_t status = 0xB0 | (slot->midiCh & 0x0F);  // control change + channel
        uint8_t cc     = slot->controls[index].cc;
        uint8_t value  = (raw >> 5) & 0x7F;             // 0-4095 -> 0-127

        ESP_LOGI(TAG_SERVER, "midi %02X %02X %02X  (ch %u cc %u val %u)",
            status, cc, value, slot->midiCh + 1, cc, value); 
            
        _midiSender(status, cc, value);
    }

    void onHeartbeat(const MsgFrame &frame, uint32_t nowMs)
    {
        // ESP_LOGD(TAG_SERVER, MACSTR " DeviceServer onHeartbeat", MAC2STR(_mac));

        ModuleSlot *slot = findByNode(frame.nodeId);
        if (slot && frame.len >= 6 && memcmp(frame.payload, slot->mac, 6) == 0)
            slot->lastProgressMs = nowMs;
    }

    void finalize(ModuleSlot &slot)
    {
        ESP_LOGI(TAG_SERVER, MACSTR " DeviceServer finalize", MAC2STR(_mac));

          // TODO: CC conflict handling. For now take what the module asked for.
        for (uint8_t i = 0; i < slot.controlCount; i++)
            slot.controls[i].cc = slot.controls[i].defaultCc;

        slot.state = SlotState::running;
        send(MsgType::ready, slot.nodeId, nullptr, 0);
        ESP_LOGI(TAG_SERVER, "node %u running, %u controls", slot.nodeId, slot.controlCount);
    }

    ModuleSlot *allocate(const uint8_t *mac)
    {
        ESP_LOGI(TAG_SERVER, MACSTR " DeviceServer allocate", MAC2STR(_mac));

        for (uint8_t i = 0; i < maxModules; i++)
        {
            ModuleSlot &slot = _slots[i];
            if (slot.state != SlotState::free) continue; // if already claimed

            slot = ModuleSlot {};
            memcpy(slot.mac, mac, 6);
            slot.nodeId = i + 1; // assign new ID
            slot.midiCh = i; // will need better midiCh assignment from device json
            return &slot;
        }
        return nullptr;
    }

    ModuleSlot *findByMac(const uint8_t *mac)
    {
        // ESP_LOGI(TAG, MACSTR " DeviceServer findByMac", MAC2STR(_mac));
        for (ModuleSlot &slot : _slots)
        {
            if (slot.state != SlotState::free && memcmp(slot.mac, mac, 6) == 0)
                return &slot;
        }
        return nullptr;
    }

    ModuleSlot *findByNode(uint8_t nodeId)
    {
        // ESP_LOGI(TAG, MACSTR " DeviceServer findByNode", MAC2STR(_mac));
        if (nodeId == 0 || nodeId > maxModules)
            return nullptr;
        ModuleSlot &slot = _slots[nodeId - 1];
        return (slot.state == SlotState::free) ? nullptr : &slot;
    }

    void send(MsgType type, uint8_t nodeId, const uint8_t *payload, uint8_t len)
    {
        // ESP_LOGI(TAG_SERVER, MACSTR " DeviceServer send", MAC2STR(_mac));

        if (len > MAX_FRAME_PAYLOAD_SIZE) return;

        MsgFrame frame;
        frame.type = type;
        frame.nodeId = nodeId;
        frame.len = len;
        if (len)
            memcpy(frame.payload, payload, len);

        _sender(frame);
    }

    ModuleSlot _slots[maxModules];
    SendFrame _sender;
    SendMidi _midiSender;
    uint8_t _mac[6] {};
    uint32_t _lastHeartbeatMs = 0;
    uint32_t _lastStatusMs = 0;
    uint8_t _statusSlot = 0;
    uint8_t _statusControl = 0;
};

// class DeviceServer
// {
// public:
//     explicit DeviceServer(SendFrame sender) : _sender(sender) {}

//     void onFrameReceived(const MsgFrame &frame, uint32_t nowMs);
//     void ping(uint32_t nowMs);

// private:
//     void onAnnounce(const MsgFrame &frame, uint32_t nowMs);
//     void onConfigBegin(const MsgFrame &frame, uint32_t nowMs);
//     void onControl(const MsgFrame &frame, uint32_t nowMs);
//     void finalize(ModuleSlot &slot);

//     ModuleSlot *allocate(const uint8_t *mac);
//     ModuleSlot *findByMac(const uint8_t *mac);
//     ModuleSlot *findByNode(uint8_t nodeId);

//     void send(MsgType type, uint8_t nodeId, const uint8_t *payload, uint8_t len);

//     ModuleSlot _slots[maxModules];
//     SendFrame _sender;
// }
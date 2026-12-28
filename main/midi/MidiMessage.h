#pragma once
#include <cstdint>
#include <algorithm>

enum class MidiStatus : uint8_t
{
    noteOff       = 0x80,
    noteOn        = 0x90,
    controlChange = 0xB0,
};

struct MidiMessage
{
    uint8_t bytes[3] = {};

    static constexpr MidiMessage noteOn(uint8_t channel, int note, int velocity)
    {
        return create(MidiStatus::noteOn, channel, data7(note), data7(velocity));
    }

    static constexpr MidiMessage noteOff(uint8_t channel, int note, int velocity = 0)
    {
        return create(MidiStatus::noteOff, channel, data7(note), data7(velocity));
    }

    static constexpr MidiMessage controlChange(uint8_t channel, int cc, int value)
    {
        return create(MidiStatus::controlChange, channel, data7(cc), data7(value));
    }

private:
    static constexpr uint8_t data7(int val) // only 0-127 range
    {
        return static_cast<uint8_t>(std::clamp(val, 0, 127));
    }

    static constexpr uint8_t status(MidiStatus s, uint8_t channel)
    {
        return static_cast<uint8_t>(static_cast<uint8_t>(s) | (channel & 0x0F)); // channel can only be 0-15
    }

    static constexpr MidiMessage create(MidiStatus s, uint8_t channel, uint8_t data1, uint8_t data2)
    {
        return MidiMessage {
            status(s, channel),
            data1, 
            data2
        };
    }
};

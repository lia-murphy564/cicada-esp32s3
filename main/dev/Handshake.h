#pragma once

#include <cstdint>
#include <cstddef>
#include "esp_timer.h"

//util
uint32_t nowMs()
{
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

// Bitmask with the low `count` bits set. Special-cased because 1u << 32 is undefined.
inline uint32_t allBits(uint8_t count)
{
    return count >= 32 ? 0xFFFFFFFFu : (1u << count) - 1;
}

inline uint8_t firstMissing(uint32_t received, uint8_t count)
{
    for (uint8_t i = 0; i < count; i++)
        if (!(received & (1u << i))) return i;
    return 0xFF;
}

constexpr uint8_t maxModules = 16;
constexpr uint8_t maxControls = 32;
constexpr uint8_t protocolVersionMajor = 1;
constexpr uint32_t configTimeoutMs = 200;
constexpr uint8_t configMaxRetries = 3;
constexpr uint32_t statusMs = 50;

static constexpr uint8_t MAX_FRAME_PAYLOAD_SIZE = 8;

// TODO(crc8): add + 1 for the trailing crc byte
constexpr size_t maxRawFrame  = 2 + MAX_FRAME_PAYLOAD_SIZE;  // type, nodeId, payload, crc = 11
constexpr size_t maxCobsFrame = maxRawFrame + 1;

constexpr uint32_t heartbeatMs = 250;
constexpr uint32_t linkTimeoutMs = heartbeatMs * 4;

enum class ComProtocol : uint8_t { canBus, espNow, uart };

struct ControlDesc
{
    uint8_t kind      = 0;
    uint8_t flags     = 0;
    uint8_t defaultCc = 0;  // what the module asked for
    uint8_t cc        = 0;  // what the hub assigned
    uint8_t value     = 0;
};

enum class MsgType : uint8_t {
    // pre-registration
    serverClaim,

    // registration
    announce, // module -> hub
    assign, // hub -> module
    configBegin, // module -> hub
    control, // module -> hub
    configRetry, // hub -> module
    ready, // hub -> module

    // run
    data, // module -> hub
    feedback, // hub -> module
    heartbeat, // both
    status,

    invalid = 0xFF
};

struct MsgFrame
{
    MsgType type = MsgType::invalid;
    uint8_t nodeId = 0;
    uint8_t len = 0;
    uint8_t payload[MAX_FRAME_PAYLOAD_SIZE]{};
};

using SendFrame = void (*)(const MsgFrame&);

// claude
size_t cobsEncode(const uint8_t *in, size_t len, uint8_t *out)
{
  size_t  write   = 1;  // out[0] reserved for first code
  size_t  codeIdx = 0;  // where the current code byte goes
  uint8_t code    = 1;  // distance so far (1 = no data bytes yet)

  for (size_t read = 0; read < len; read++)
  {
    if (in[read] == 0)
    {
      out[codeIdx] = code;  // close block: zero lives here
      code         = 1;
      codeIdx      = write++;
    }
    else
    {
      out[write++] = in[read];
      if (++code == 0xFF)  // 254 data bytes max per block
      {
        out[codeIdx] = code;
        code         = 1;
        codeIdx      = write++;
      }
    }
  }
  out[codeIdx] = code;
  return write;
}

// claude
size_t cobsDecode(const uint8_t *in, size_t len, uint8_t *out)
{
  size_t read = 0, write = 0;
  while (read < len)
  {
    uint8_t code = in[read++];
    if (code == 0) return 0;

    for (uint8_t i = 1; i < code; i++)
    {
      if (read >= len) return 0;
      out[write++] = in[read++];
    }
    if (code != 0xFF && read < len) out[write++] = 0;  // restore the zero, except at the end
  }
  return write;
}

size_t encodeFrame(const MsgFrame &f, uint8_t *out)
{
    if (f.len > MAX_FRAME_PAYLOAD_SIZE || f.type == MsgType::invalid) return 0;

    uint8_t raw[maxRawFrame];
    raw[0] = static_cast<uint8_t>(f.type);
    raw[1] = f.nodeId;
    memcpy(raw + 2, f.payload, f.len);
    size_t rawLen = f.len + 2;

    // TODO(crc8): raw[rawLen++] = crc8(raw, rawLen);

    size_t n = cobsEncode(raw, rawLen, out);
    out[n++] = 0x00; // set stop
    return n;
}

bool decodeFrame(MsgFrame &f, const uint8_t *in, size_t len)
{
    if (len == 0 || len > maxCobsFrame) return false;

    uint8_t raw[maxRawFrame];
    size_t rawLen = cobsDecode(in, len, raw);
    if (rawLen < 2) return false; // need type + nodeId. TODO(crc8): < 3

    // TODO(crc8): reject if crc8(raw, rawLen - 1) != raw[rawLen - 1], then drop it: rawLen--

    MsgFrame tmpf;

    tmpf.type = static_cast<MsgType>(raw[0]);
    if (tmpf.type == MsgType::invalid) return false;

    tmpf.nodeId = raw[1];
    tmpf.len = static_cast<uint8_t>(rawLen - 2);
    memcpy(tmpf.payload, raw + 2, tmpf.len);

    f = tmpf;
    return true;
}
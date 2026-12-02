#ifndef ESP32_GADGET_NEC_FRAME_DECODER_H
#define ESP32_GADGET_NEC_FRAME_DECODER_H

#include <stddef.h>
#include <stdint.h>

// One demodulated pulse from an IR receiver. Durations are expressed in
// microseconds and levels are the receiver output level (usually active-low).
struct NECDecodedPulse {
  uint32_t durationUs;
  uint8_t level;
};

struct NECDecodedCommand {
  uint16_t address;
  uint16_t command;
  uint32_t rawData;
  bool extendedAddress;
};

// Bounded software decoder for complete 32-bit NEC frames and NEC repeat
// frames. It has no Arduino, FreeRTOS, IRremote or hardware dependencies.
class NECFrameDecoder {
 public:
  enum class Result : uint8_t {
    NoFrame = 0,
    Invalid,
    Repeat,
    Decoded
  };

  static Result decode(
      const NECDecodedPulse* pulses,
      size_t pulseCount,
      NECDecodedCommand& output) {
    if (pulses == nullptr || pulseCount < 3) {
      return Result::NoFrame;
    }

    bool sawHeader = false;
    for (size_t header = 0; header + 2 < pulseCount; ++header) {
      if (!isHeader(pulses[header], pulses[header + 1])) {
        continue;
      }
      sawHeader = true;

      const uint8_t markLevel = pulses[header].level;
      const uint8_t spaceLevel = pulses[header + 1].level;

      // NEC repeat frame: 9 ms mark, 2.25 ms space, 560 us mark. A repeat
      // never yields a new address/command and is not accepted as a mapping.
      if (header + 2 < pulseCount &&
          pulses[header + 2].level == markLevel &&
          inRange(pulses[header + 2].durationUs, 300, 900) &&
          inRange(pulses[header + 1].durationUs, 1400, 3000)) {
        return Result::Repeat;
      }

      // A full NEC data frame has a 4.5 ms header space. The shorter
      // 2.25 ms space was handled above as a repeat frame.
      if (!inRange(pulses[header + 1].durationUs, 3500, 6000)) {
        continue;
      }

      const size_t dataStart = header + 2;
      if (pulseCount - dataStart < 64) {
        continue;
      }

      uint32_t raw = 0;
      bool valid = true;
      for (uint8_t bit = 0; bit < 32; ++bit) {
        const NECDecodedPulse& mark = pulses[dataStart + bit * 2];
        const NECDecodedPulse& space = pulses[dataStart + bit * 2 + 1];

        if (mark.level != markLevel || space.level != spaceLevel ||
            !inRange(mark.durationUs, 300, 900)) {
          valid = false;
          break;
        }

        bool bitValue = false;
        if (inRange(space.durationUs, 300, 900)) {
          bitValue = false;
        } else if (inRange(space.durationUs, 1200, 2300)) {
          bitValue = true;
        } else {
          valid = false;
          break;
        }

        if (bitValue) {
          raw |= (static_cast<uint32_t>(1UL) << bit);
        }
      }

      if (!valid) {
        continue;
      }

      const uint8_t addressLow = static_cast<uint8_t>(raw & 0xFFU);
      const uint8_t addressHigh =
          static_cast<uint8_t>((raw >> 8) & 0xFFU);
      const uint8_t command =
          static_cast<uint8_t>((raw >> 16) & 0xFFU);
      const uint8_t commandInverse =
          static_cast<uint8_t>((raw >> 24) & 0xFFU);

      // The command byte and its inverse are mandatory for both normal and
      // extended NEC. The address is either an 8-bit value plus inverse, or
      // an uncomplemented 16-bit extended address.
      if (static_cast<uint8_t>(command ^ commandInverse) != 0xFFU) {
        continue;
      }

      output.rawData = raw;
      output.command = command;
      output.extendedAddress =
          static_cast<uint8_t>(addressLow ^ addressHigh) != 0xFFU;
      output.address = output.extendedAddress
          ? static_cast<uint16_t>(
                static_cast<uint16_t>(addressLow) |
                (static_cast<uint16_t>(addressHigh) << 8))
          : static_cast<uint16_t>(addressLow);
      return Result::Decoded;
    }

    return sawHeader ? Result::Invalid : Result::NoFrame;
  }

 private:
  static bool inRange(
      uint32_t duration,
      uint32_t minimum,
      uint32_t maximum) {
    return duration >= minimum && duration <= maximum;
  }

  static bool isHeader(
      const NECDecodedPulse& mark,
      const NECDecodedPulse& space) {
    // Match the leading mark first. The following space distinguishes a
    // standard full-frame header from the shorter NEC repeat header.
    return mark.level != space.level &&
        inRange(mark.durationUs, 7000, 11000);
  }
};

#endif  // ESP32_GADGET_NEC_FRAME_DECODER_H

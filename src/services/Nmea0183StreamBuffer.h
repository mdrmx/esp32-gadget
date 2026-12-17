#pragma once

#include <stddef.h>
#include <stdint.h>

#include "Nmea0183Parser.h"

// Fixed-capacity byte-to-sentence framing for the GNSS UART stream.
// This class is platform-neutral so CR/LF, overflow and resynchronisation
// behaviour can be tested without Arduino or hardware.
namespace gnss {

class Nmea0183StreamBuffer {
public:
  enum {
    MaxSentenceLength = Nmea0183Parser::MaxSentenceLength
  };

  enum class FeedResult : uint8_t {
    None = 0,
    SentenceReady,
    Resynchronised,
    InvalidByte,
    Overflow
  };

  Nmea0183StreamBuffer()
      : buffer_{},
        length_(0),
        readyLength_(0),
        collecting_(false),
        skipLineFeed_(false) {}

  void reset() {
    buffer_[0] = '\0';
    length_ = 0;
    readyLength_ = 0;
    collecting_ = false;
    skipLineFeed_ = false;
  }

  // Feed one UART byte. A completed sentence remains available through
  // data()/length() until the next byte is fed. CR, LF and CRLF are accepted.
  // Bytes before '$' are ignored. A new '$' safely restarts a truncated line.
  FeedResult push(char value) {
    if (skipLineFeed_) {
      skipLineFeed_ = false;
      if (value == '\n') {
        return FeedResult::None;
      }
    }

    readyLength_ = 0;

    if (value == '$') {
      const bool interrupted = collecting_ && length_ > 0;
      collecting_ = true;
      length_ = 1;
      buffer_[0] = '$';
      buffer_[1] = '\0';
      return interrupted
        ? FeedResult::Resynchronised
        : FeedResult::None;
    }

    if (!collecting_) {
      return FeedResult::None;
    }

    if (value == '\r' || value == '\n') {
      collecting_ = false;
      if (value == '\r') {
        skipLineFeed_ = true;
      }
      if (length_ == 0) {
        return FeedResult::None;
      }
      buffer_[length_] = '\0';
      readyLength_ = length_;
      return FeedResult::SentenceReady;
    }

    const uint8_t byteValue = static_cast<uint8_t>(value);
    if (byteValue < 0x20U || byteValue > 0x7eU) {
      collecting_ = false;
      length_ = 0;
      buffer_[0] = '\0';
      return FeedResult::InvalidByte;
    }

    if (length_ >= MaxSentenceLength) {
      collecting_ = false;
      length_ = 0;
      buffer_[0] = '\0';
      return FeedResult::Overflow;
    }

    buffer_[length_++] = value;
    buffer_[length_] = '\0';
    return FeedResult::None;
  }

  const char* data() const {
    return buffer_;
  }

  size_t length() const {
    return readyLength_;
  }

  bool isCollecting() const {
    return collecting_;
  }

private:
  char buffer_[MaxSentenceLength + 1];
  size_t length_;
  size_t readyLength_;
  bool collecting_;
  bool skipLineFeed_;
};

}  // namespace gnss

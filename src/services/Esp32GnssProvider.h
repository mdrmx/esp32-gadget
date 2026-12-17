#pragma once

#include <Arduino.h>
#include <stdint.h>

#include "Nmea0183Parser.h"
#include "Nmea0183StreamBuffer.h"

// ESP32-S3 adapter and live GNSS provider for the Whadda WPI430 / u-blox
// NEO-7M. It owns Serial1 and parsing; applications only see the shared
// LocationSnapshotStore published by the platform composition root.
class Esp32GnssProvider {
public:
  // GGA and GSA do not share a UTC epoch. Keep their latest receiver-status
  // records and monotonic observation times separate from the coordinate fix.
  struct ReceiverStatus {
    bool hasGga;
    gnss::GgaData gga;
    uint32_t ggaObservedAtMs;
    bool hasGsa;
    gnss::GsaData gsa;
    uint32_t gsaObservedAtMs;
  };

  enum {
    BaudRate = 9600,
    RxPin = 44,
    TxPin = 43,
    MaxBytesPerUpdate = 128
  };

  explicit Esp32GnssProvider(HardwareSerial& serial)
      : serial_(serial),
        streamBuffer_(),
        fixAssembler_(),
        ready_(false),
        hasPendingFix_(false),
        pendingFix_{},
        pendingObservedAtMs_(0),
        latestReceiverStatus_{},
        hasPendingReceiverStatus_(false),
        sentencesParsed_(0),
        unsupportedSentences_(0),
        invalidSentences_(0),
        framingErrors_(0),
        overlongSentences_(0),
        coherentFixes_(0) {}

  // The WPI430 is wired to the Waveshare ESP32-S3 P2 header:
  // receiver TXD -> GPIO44 (ESP32 RX), receiver RXD -> GPIO43 (ESP32 TX).
  // HardwareSerial::begin() does not report receiver presence; a valid fix is
  // the evidence that data is actually arriving and parsing successfully.
  void begin() {
    if (ready_) {
      return;
    }

    streamBuffer_.reset();
    fixAssembler_.reset();
    latestReceiverStatus_ = ReceiverStatus{};
    hasPendingReceiverStatus_ = false;
    serial_.begin(BaudRate, SERIAL_8N1, RxPin, TxPin);
    ready_ = true;
  }

  // Drain a bounded amount of UART input on each platform-loop pass. This
  // never waits for a byte, sentence terminator or GNSS fix.
  void update(uint32_t nowMs) {
    if (!ready_) {
      return;
    }

    uint16_t bytesRead = 0;
    while (bytesRead < MaxBytesPerUpdate && serial_.available() > 0) {
      const int nextByte = serial_.read();
      if (nextByte < 0) {
        break;
      }
      ++bytesRead;

      const gnss::Nmea0183StreamBuffer::FeedResult result =
        streamBuffer_.push(static_cast<char>(nextByte));
      switch (result) {
        case gnss::Nmea0183StreamBuffer::FeedResult::SentenceReady:
          consumeSentence(nowMs);
          break;

        case gnss::Nmea0183StreamBuffer::FeedResult::Resynchronised:
          ++framingErrors_;
          break;

        case gnss::Nmea0183StreamBuffer::FeedResult::InvalidByte:
          ++framingErrors_;
          break;

        case gnss::Nmea0183StreamBuffer::FeedResult::Overflow:
          ++overlongSentences_;
          break;

        case gnss::Nmea0183StreamBuffer::FeedResult::None:
        default:
          break;
      }
    }
  }

  // Return the newest coherent RMC/GGA fix once. Multiple fixes received
  // between consumer calls are coalesced to the newest observation.
  bool takeFix(gnss::Fix& output, uint32_t& observedAtMs) {
    if (!hasPendingFix_) {
      return false;
    }

    output = pendingFix_;
    observedAtMs = pendingObservedAtMs_;
    hasPendingFix_ = false;
    return true;
  }

  // Return the newest receiver-status records once. GGA/GSA updates that
  // arrive within one bounded UART drain are coalesced; each record retains
  // its own observation time because GSA has no UTC timestamp.
  bool takeReceiverStatus(ReceiverStatus& output) {
    if (!hasPendingReceiverStatus_) {
      return false;
    }
    output = latestReceiverStatus_;
    // These flags describe records that have arrived since the last take.
    // Keep the values cached, but do not replay an old GGA record when only a
    // new GSA arrives (or vice versa).
    latestReceiverStatus_.hasGga = false;
    latestReceiverStatus_.hasGsa = false;
    hasPendingReceiverStatus_ = false;
    return true;
  }

  bool isReady() const {
    return ready_;
  }

  uint32_t sentencesParsed() const {
    return sentencesParsed_;
  }

  uint32_t unsupportedSentences() const {
    return unsupportedSentences_;
  }

  uint32_t invalidSentences() const {
    return invalidSentences_;
  }

  uint32_t framingErrors() const {
    return framingErrors_;
  }

  uint32_t overlongSentences() const {
    return overlongSentences_;
  }

  uint32_t coherentFixes() const {
    return coherentFixes_;
  }

private:
  HardwareSerial& serial_;
  gnss::Nmea0183StreamBuffer streamBuffer_;
  gnss::NmeaFixAssembler fixAssembler_;
  bool ready_;
  bool hasPendingFix_;
  gnss::Fix pendingFix_;
  uint32_t pendingObservedAtMs_;
  ReceiverStatus latestReceiverStatus_;
  bool hasPendingReceiverStatus_;
  uint32_t sentencesParsed_;
  uint32_t unsupportedSentences_;
  uint32_t invalidSentences_;
  uint32_t framingErrors_;
  uint32_t overlongSentences_;
  uint32_t coherentFixes_;

  void consumeSentence(uint32_t nowMs) {
    gnss::Sentence sentence = {};
    const gnss::ParseResult result = gnss::Nmea0183Parser::parse(
      streamBuffer_.data(),
      streamBuffer_.length(),
      sentence);

    if (result == gnss::ParseResult::UnsupportedSentence) {
      ++unsupportedSentences_;
      return;
    }
    if (result != gnss::ParseResult::Ok) {
      ++invalidSentences_;
      return;
    }

    ++sentencesParsed_;

    if (sentence.type == gnss::SentenceType::Gga) {
      latestReceiverStatus_.hasGga = true;
      latestReceiverStatus_.gga = sentence.gga;
      latestReceiverStatus_.ggaObservedAtMs = nowMs;
      hasPendingReceiverStatus_ = true;
    } else if (sentence.type == gnss::SentenceType::Gsa) {
      latestReceiverStatus_.hasGsa = true;
      latestReceiverStatus_.gsa = sentence.gsa;
      latestReceiverStatus_.gsaObservedAtMs = nowMs;
      hasPendingReceiverStatus_ = true;
    }

    gnss::Fix fix = {};
    if (!fixAssembler_.consume(sentence, fix)) {
      return;
    }

    pendingFix_ = fix;
    pendingObservedAtMs_ = nowMs;
    hasPendingFix_ = true;
    ++coherentFixes_;
  }
};

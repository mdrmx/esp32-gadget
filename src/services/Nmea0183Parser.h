#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Platform-neutral NMEA 0183 parsing primitives for the location service.
//
// This header intentionally has no Arduino, FreeRTOS, String, heap-allocation
// or hardware dependencies. Sentence parsing is stateless; NmeaFixAssembler
// correlates timestamped RMC/GGA records, and NmeaGsvAccumulator assembles
// multi-sentence GSV satellite-view reports. Applications should consume the
// platform LocationSnapshotStore, not these parser types directly.
namespace gnss {

enum class SentenceType : uint8_t {
  Unknown = 0,
  Rmc,
  Gga,
  Gsa,
  Gsv
};

enum class ParseResult : uint8_t {
  Ok = 0,
  EmptyInput,
  SentenceTooLong,
  InvalidFraming,
  MissingChecksum,
  InvalidChecksum,
  TooManyFields,
  UnsupportedSentence,
  InvalidField
};

struct UtcTime {
  uint32_t millisecondsOfDay;
  uint16_t millisecond;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
  bool valid;
};

struct UtcDate {
  uint16_t year;
  uint8_t month;
  uint8_t day;
  bool valid;
};

struct RmcData {
  UtcTime time;
  UtcDate date;
  bool active;
  bool hasPosition;
  double latitude;
  double longitude;
  bool hasSpeedKnots;
  double speedKnots;
  bool hasCourseDegrees;
  double courseDegrees;
};

struct GgaData {
  UtcTime time;
  uint8_t fixQuality;
  uint8_t satellitesUsed;
  bool hasPosition;
  double latitude;
  double longitude;
  bool hasHdop;
  double hdop;
  bool hasAltitude;
  double altitudeMeters;
  bool hasGeoidSeparation;
  double geoidSeparationMeters;
};

struct GsaData {
  char selectionMode;
  uint8_t fixType;
  uint16_t satelliteIds[12];
  uint8_t satelliteCount;
  bool hasPdop;
  double pdop;
  bool hasHdop;
  double hdop;
  bool hasVdop;
  double vdop;
};

struct GsvSatellite {
  uint16_t satelliteId;
  bool hasElevation;
  uint8_t elevationDegrees;
  bool hasAzimuth;
  uint16_t azimuthDegrees;
  bool hasSignalStrength;
  uint8_t signalStrengthDbHz;
};

struct GsvData {
  char talkerId[3];
  uint8_t totalMessages;
  uint8_t messageNumber;
  uint8_t satellitesInView;
  GsvSatellite satellites[4];
  uint8_t satelliteCount;
};

struct Sentence {
  SentenceType type;
  char talkerId[3];
  RmcData rmc;
  GgaData gga;
  GsaData gsa;
  GsvData gsv;
};

// Completed, coherent RMC/GGA fix. RMC and GGA carry UTC time-of-day; a fix is
// emitted only when those timestamps match exactly. The RMC date is retained
// when available. GSA/GSV have no UTC timestamp in standard NMEA 0183 and are
// therefore exposed as separate receiver-status reports, not falsely attached
// to a timestamped coordinate epoch here.
struct Fix {
  UtcTime time;
  UtcDate date;
  bool hasDate;
  double latitude;
  double longitude;
  uint8_t fixQuality;
  uint8_t satellitesUsed;
  bool hasHdop;
  double hdop;
  bool hasAltitude;
  double altitudeMeters;
  bool hasGeoidSeparation;
  double geoidSeparationMeters;
  bool hasSpeedKnots;
  double speedKnots;
  bool hasCourseDegrees;
  double courseDegrees;
};

struct GsvSnapshot {
  char talkerId[3];
  uint8_t totalMessages;
  uint8_t reportedSatellitesInView;
  GsvSatellite satellites[32];
  uint8_t satelliteCount;
  uint32_t generation;
};

class Nmea0183Parser {
public:
  enum {
    MaxSentenceLength = 128,
    MaxFieldCount = 24
  };

  // Parses one complete NMEA sentence. The input may include CR, LF or CRLF.
  // A checksum is mandatory. Unsupported but correctly framed/checksummed
  // sentences return UnsupportedSentence so callers can safely ignore VTG,
  // GLL and other receiver output not needed by this parser slice.
  static ParseResult parse(
    const char* input,
    size_t length,
    Sentence& output
  ) {
    memset(&output, 0, sizeof(output));

    if (input == nullptr || length == 0) {
      return ParseResult::EmptyInput;
    }
    if (length > MaxSentenceLength) {
      return ParseResult::SentenceTooLong;
    }

    size_t end = length;
    while (end > 0 && (input[end - 1] == '\r' || input[end - 1] == '\n')) {
      --end;
    }
    if (end == 0 || input[0] != '$') {
      return ParseResult::InvalidFraming;
    }

    for (size_t i = 0; i < end; ++i) {
      if (input[i] == '\r' || input[i] == '\n') {
        return ParseResult::InvalidFraming;
      }
    }

    size_t checksumPosition = end;
    for (size_t i = 1; i < end; ++i) {
      if (input[i] == '*') {
        checksumPosition = i;
        break;
      }
    }
    if (checksumPosition == end) {
      return ParseResult::MissingChecksum;
    }
    if (checksumPosition + 3 != end) {
      return ParseResult::InvalidFraming;
    }

    const int highNibble = hexValue(input[checksumPosition + 1]);
    const int lowNibble = hexValue(input[checksumPosition + 2]);
    if (highNibble < 0 || lowNibble < 0) {
      return ParseResult::InvalidFraming;
    }

    uint8_t checksum = 0;
    for (size_t i = 1; i < checksumPosition; ++i) {
      checksum ^= static_cast<uint8_t>(input[i]);
    }
    const uint8_t suppliedChecksum = static_cast<uint8_t>(
      (highNibble << 4) | lowNibble);
    if (checksum != suppliedChecksum) {
      return ParseResult::InvalidChecksum;
    }

    Field fields[MaxFieldCount];
    size_t fieldCount = 0;
    if (!splitFields(
          input + 1,
          checksumPosition - 1,
          fields,
          MaxFieldCount,
          fieldCount)) {
      return ParseResult::TooManyFields;
    }
    if (fieldCount == 0 || fields[0].length != 5 ||
        !isTalkerCharacter(fields[0].data[0]) ||
        !isTalkerCharacter(fields[0].data[1])) {
      return ParseResult::InvalidFraming;
    }

    output.talkerId[0] = fields[0].data[0];
    output.talkerId[1] = fields[0].data[1];
    output.talkerId[2] = '\0';

    const char* formatter = fields[0].data + 2;
    if (fieldEquals(formatter, 3, "RMC")) {
      output.type = SentenceType::Rmc;
      return parseRmc(fields, fieldCount, output.rmc)
        ? ParseResult::Ok : ParseResult::InvalidField;
    }
    if (fieldEquals(formatter, 3, "GGA")) {
      output.type = SentenceType::Gga;
      return parseGga(fields, fieldCount, output.gga)
        ? ParseResult::Ok : ParseResult::InvalidField;
    }
    if (fieldEquals(formatter, 3, "GSA")) {
      output.type = SentenceType::Gsa;
      return parseGsa(fields, fieldCount, output.gsa)
        ? ParseResult::Ok : ParseResult::InvalidField;
    }
    if (fieldEquals(formatter, 3, "GSV")) {
      output.type = SentenceType::Gsv;
      return parseGsv(fields, fieldCount, output.gsv, output.talkerId)
        ? ParseResult::Ok : ParseResult::InvalidField;
    }

    return ParseResult::UnsupportedSentence;
  }

private:
  struct Field {
    const char* data;
    size_t length;
  };

  static int hexValue(char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
  }

  static bool isTalkerCharacter(char value) {
    return (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9');
  }

  static bool splitFields(
    const char* data,
    size_t length,
    Field* fields,
    size_t capacity,
    size_t& count
  ) {
    count = 0;
    size_t start = 0;
    for (size_t i = 0; i <= length; ++i) {
      if (i == length || data[i] == ',') {
        if (count >= capacity) return false;
        fields[count].data = data + start;
        fields[count].length = i - start;
        ++count;
        start = i + 1;
      }
    }
    return true;
  }

  static bool fieldEquals(
    const char* data,
    size_t length,
    const char* value
  ) {
    const size_t valueLength = strlen(value);
    return length == valueLength && memcmp(data, value, length) == 0;
  }

  static bool parseUnsigned(
    const Field& field,
    uint32_t maximum,
    uint32_t& output
  ) {
    if (field.length == 0) return false;
    uint32_t value = 0;
    for (size_t i = 0; i < field.length; ++i) {
      const char character = field.data[i];
      if (character < '0' || character > '9') return false;
      const uint8_t digit = static_cast<uint8_t>(character - '0');
      if (digit > maximum || value > (maximum - digit) / 10U) return false;
      value = value * 10U + digit;
    }
    output = value;
    return true;
  }

  static bool parseDecimal(
    const Field& field,
    bool allowSign,
    double& output
  ) {
    if (field.length == 0) return false;
    size_t index = 0;
    bool negative = false;
    if (field.data[index] == '-' || field.data[index] == '+') {
      if (!allowSign) return false;
      negative = field.data[index] == '-';
      ++index;
      if (index == field.length) return false;
    }

    bool sawDigit = false;
    bool sawDecimalPoint = false;
    double value = 0.0;
    double place = 0.1;
    for (; index < field.length; ++index) {
      const char character = field.data[index];
      if (character == '.' && !sawDecimalPoint) {
        sawDecimalPoint = true;
        continue;
      }
      if (character < '0' || character > '9') return false;
      sawDigit = true;
      const uint8_t digit = static_cast<uint8_t>(character - '0');
      if (!sawDecimalPoint) {
        if (value >
            (1000000000.0 - static_cast<double>(digit)) / 10.0) {
          return false;
        }
        value = value * 10.0 + digit;
      } else {
        value += static_cast<double>(digit) * place;
        place *= 0.1;
      }
    }
    if (!sawDigit) return false;
    output = negative ? -value : value;
    return true;
  }

  static bool parseOptionalDecimal(
    const Field& field,
    bool allowSign,
    bool& hasValue,
    double& value
  ) {
    if (field.length == 0) {
      hasValue = false;
      value = 0.0;
      return true;
    }
    if (!parseDecimal(field, allowSign, value)) return false;
    hasValue = true;
    return true;
  }

  static bool parseTime(const Field& field, UtcTime& output) {
    memset(&output, 0, sizeof(output));
    if (field.length < 6) return false;
    for (size_t i = 0; i < 6; ++i) {
      if (field.data[i] < '0' || field.data[i] > '9') return false;
    }
    if (field.length > 6 && field.data[6] != '.') return false;
    if (field.length == 7) return false;

    uint16_t milliseconds = 0;
    if (field.length > 7) {
      size_t fractionalDigits = 0;
      for (size_t i = 7; i < field.length; ++i) {
        const char character = field.data[i];
        if (character < '0' || character > '9') return false;
        if (fractionalDigits < 3) {
          milliseconds = static_cast<uint16_t>(
            milliseconds * 10U + static_cast<uint16_t>(character - '0'));
        }
        ++fractionalDigits;
      }
      while (fractionalDigits < 3) {
        milliseconds = static_cast<uint16_t>(milliseconds * 10U);
        ++fractionalDigits;
      }
    }

    const uint8_t hour = static_cast<uint8_t>(
      (field.data[0] - '0') * 10 + (field.data[1] - '0'));
    const uint8_t minute = static_cast<uint8_t>(
      (field.data[2] - '0') * 10 + (field.data[3] - '0'));
    const uint8_t second = static_cast<uint8_t>(
      (field.data[4] - '0') * 10 + (field.data[5] - '0'));
    if (hour > 23 || minute > 59 || second > 59) return false;

    output.hour = hour;
    output.minute = minute;
    output.second = second;
    output.millisecond = milliseconds;
    output.millisecondsOfDay =
      (((static_cast<uint32_t>(hour) * 60U + minute) * 60U) + second) *
        1000U + milliseconds;
    output.valid = true;
    return true;
  }

  static bool isLeapYear(uint16_t year) {
    return (year % 4U == 0U && year % 100U != 0U) || year % 400U == 0U;
  }

  static bool parseDate(const Field& field, UtcDate& output) {
    memset(&output, 0, sizeof(output));
    if (field.length != 6) return false;
    for (size_t i = 0; i < 6; ++i) {
      if (field.data[i] < '0' || field.data[i] > '9') return false;
    }
    const uint8_t day = static_cast<uint8_t>(
      (field.data[0] - '0') * 10 + (field.data[1] - '0'));
    const uint8_t month = static_cast<uint8_t>(
      (field.data[2] - '0') * 10 + (field.data[3] - '0'));
    const uint8_t shortYear = static_cast<uint8_t>(
      (field.data[4] - '0') * 10 + (field.data[5] - '0'));
    const uint16_t year = shortYear >= 80
      ? static_cast<uint16_t>(1900U + shortYear)
      : static_cast<uint16_t>(2000U + shortYear);

    if (month < 1 || month > 12 || day < 1) return false;
    static const uint8_t daysPerMonth[12] = {
      31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };
    uint8_t maximumDay = daysPerMonth[month - 1];
    if (month == 2 && isLeapYear(year)) ++maximumDay;
    if (day > maximumDay) return false;

    output.year = year;
    output.month = month;
    output.day = day;
    output.valid = true;
    return true;
  }

  static bool parseCoordinate(
    const Field& valueField,
    const Field& hemisphereField,
    uint8_t degreeDigits,
    uint16_t maximumDegrees,
    double& output
  ) {
    if (valueField.length < static_cast<size_t>(degreeDigits) + 2U ||
        hemisphereField.length != 1) {
      return false;
    }

    for (uint8_t i = 0; i < 2; ++i) {
      const char character = valueField.data[degreeDigits + i];
      if (character < '0' || character > '9') return false;
    }

    uint32_t degrees = 0;
    for (uint8_t i = 0; i < degreeDigits; ++i) {
      const char character = valueField.data[i];
      if (character < '0' || character > '9') return false;
      degrees = degrees * 10U + static_cast<uint32_t>(character - '0');
    }
    if (degrees > maximumDegrees) return false;

    Field minutesField;
    minutesField.data = valueField.data + degreeDigits;
    minutesField.length = valueField.length - degreeDigits;
    double minutes = 0.0;
    if (!parseDecimal(minutesField, false, minutes) ||
        minutes < 0.0 || minutes >= 60.0) {
      return false;
    }
    if (degrees == maximumDegrees && minutes != 0.0) return false;

    const char hemisphere = hemisphereField.data[0];
    const bool negative = degreeDigits == 2
      ? hemisphere == 'S'
      : hemisphere == 'W';
    const bool positive = degreeDigits == 2
      ? hemisphere == 'N'
      : hemisphere == 'E';
    if (!negative && !positive) return false;

    const double decimalDegrees =
      static_cast<double>(degrees) + minutes / 60.0;
    output = negative ? -decimalDegrees : decimalDegrees;
    return true;
  }

  static bool coordinateFieldsEmpty(
    const Field& latitude,
    const Field& northSouth,
    const Field& longitude,
    const Field& eastWest
  ) {
    return latitude.length == 0 && northSouth.length == 0 &&
           longitude.length == 0 && eastWest.length == 0;
  }

  static bool parsePosition(
    const Field* fields,
    size_t latitudeIndex,
    size_t northSouthIndex,
    size_t longitudeIndex,
    size_t eastWestIndex,
    bool& hasPosition,
    double& latitude,
    double& longitude
  ) {
    const Field& latitudeField = fields[latitudeIndex];
    const Field& northSouthField = fields[northSouthIndex];
    const Field& longitudeField = fields[longitudeIndex];
    const Field& eastWestField = fields[eastWestIndex];

    if (coordinateFieldsEmpty(
          latitudeField, northSouthField,
          longitudeField, eastWestField)) {
      hasPosition = false;
      latitude = 0.0;
      longitude = 0.0;
      return true;
    }

    if (!parseCoordinate(
          latitudeField, northSouthField, 2, 90, latitude) ||
        !parseCoordinate(
          longitudeField, eastWestField, 3, 180, longitude)) {
      return false;
    }
    hasPosition = true;
    return true;
  }

  static bool parseRmc(
    const Field* fields,
    size_t count,
    RmcData& output
  ) {
    if (count < 10 || !parseTime(fields[1], output.time)) return false;
    if (fields[2].length != 1 ||
        (fields[2].data[0] != 'A' && fields[2].data[0] != 'V')) {
      return false;
    }
    output.active = fields[2].data[0] == 'A';

    if (!parsePosition(
          fields, 3, 4, 5, 6,
          output.hasPosition, output.latitude, output.longitude)) {
      return false;
    }
    if (output.active && !output.hasPosition) return false;

    if (!parseOptionalDecimal(
          fields[7], false,
          output.hasSpeedKnots, output.speedKnots) ||
        (output.hasSpeedKnots && output.speedKnots < 0.0)) {
      return false;
    }
    if (!parseOptionalDecimal(
          fields[8], false,
          output.hasCourseDegrees, output.courseDegrees) ||
        (output.hasCourseDegrees &&
         (output.courseDegrees < 0.0 || output.courseDegrees > 360.0))) {
      return false;
    }

    if (fields[9].length > 0 && !parseDate(fields[9], output.date)) {
      return false;
    }
    return true;
  }

  static bool parseGga(
    const Field* fields,
    size_t count,
    GgaData& output
  ) {
    if (count < 9 || !parseTime(fields[1], output.time)) return false;

    uint32_t value = 0;
    if (!parseUnsigned(fields[6], 8, value)) return false;
    output.fixQuality = static_cast<uint8_t>(value);
    if (!parseUnsigned(fields[7], 99, value)) return false;
    output.satellitesUsed = static_cast<uint8_t>(value);

    if (!parsePosition(
          fields, 2, 3, 4, 5,
          output.hasPosition, output.latitude, output.longitude)) {
      return false;
    }
    if (output.fixQuality > 0 && !output.hasPosition) return false;

    if (!parseOptionalDecimal(
          fields[8], false, output.hasHdop, output.hdop) ||
        (output.hasHdop && output.hdop < 0.0)) {
      return false;
    }
    if (count > 9) {
      if (!parseOptionalDecimal(
            fields[9], true, output.hasAltitude, output.altitudeMeters)) {
        return false;
      }
      if (output.hasAltitude &&
          (count <= 10 ||
           !fieldEquals(fields[10].data, fields[10].length, "M"))) {
        return false;
      }
    }
    if (count > 11) {
      if (!parseOptionalDecimal(
            fields[11], true,
            output.hasGeoidSeparation, output.geoidSeparationMeters)) {
        return false;
      }
      if (output.hasGeoidSeparation &&
          (count <= 12 ||
           !fieldEquals(fields[12].data, fields[12].length, "M"))) {
        return false;
      }
    }
    return true;
  }

  static bool parseGsa(
    const Field* fields,
    size_t count,
    GsaData& output
  ) {
    if (count < 18 || fields[1].length != 1 ||
        (fields[1].data[0] != 'A' && fields[1].data[0] != 'M')) {
      return false;
    }
    output.selectionMode = fields[1].data[0];

    uint32_t value = 0;
    if (!parseUnsigned(fields[2], 3, value) || value < 1) return false;
    output.fixType = static_cast<uint8_t>(value);

    for (size_t i = 0; i < 12; ++i) {
      if (fields[3 + i].length == 0) continue;
      if (!parseUnsigned(fields[3 + i], 999, value) || value == 0) {
        return false;
      }
      output.satelliteIds[output.satelliteCount++] =
        static_cast<uint16_t>(value);
    }

    if (!parseOptionalDecimal(
          fields[15], false, output.hasPdop, output.pdop) ||
        (output.hasPdop && output.pdop < 0.0) ||
        !parseOptionalDecimal(
          fields[16], false, output.hasHdop, output.hdop) ||
        (output.hasHdop && output.hdop < 0.0) ||
        !parseOptionalDecimal(
          fields[17], false, output.hasVdop, output.vdop) ||
        (output.hasVdop && output.vdop < 0.0)) {
      return false;
    }
    return true;
  }

  static bool parseGsv(
    const Field* fields,
    size_t count,
    GsvData& output,
    const char* talkerId
  ) {
    if (count < 4 || count > 20 || ((count - 4) % 4) != 0) {
      return false;
    }

    uint32_t value = 0;
    if (!parseUnsigned(fields[1], 8, value) || value == 0) return false;
    output.totalMessages = static_cast<uint8_t>(value);
    if (!parseUnsigned(fields[2], output.totalMessages, value) || value == 0) {
      return false;
    }
    output.messageNumber = static_cast<uint8_t>(value);
    if (!parseUnsigned(fields[3], 99, value)) return false;
    output.satellitesInView = static_cast<uint8_t>(value);
    if (output.messageNumber > output.totalMessages) return false;

    output.talkerId[0] = talkerId[0];
    output.talkerId[1] = talkerId[1];
    output.talkerId[2] = '\0';

    const size_t groupCount = (count - 4) / 4;
    for (size_t group = 0; group < groupCount; ++group) {
      const size_t fieldIndex = 4 + group * 4;
      const Field& idField = fields[fieldIndex];
      const Field& elevationField = fields[fieldIndex + 1];
      const Field& azimuthField = fields[fieldIndex + 2];
      const Field& signalField = fields[fieldIndex + 3];

      if (idField.length == 0) {
        if (elevationField.length != 0 || azimuthField.length != 0 ||
            signalField.length != 0) {
          return false;
        }
        continue;
      }

      GsvSatellite& satellite = output.satellites[output.satelliteCount];
      if (!parseUnsigned(idField, 999, value) || value == 0) return false;
      satellite.satelliteId = static_cast<uint16_t>(value);

      if (elevationField.length > 0) {
        if (!parseUnsigned(elevationField, 90, value)) return false;
        satellite.hasElevation = true;
        satellite.elevationDegrees = static_cast<uint8_t>(value);
      }
      if (azimuthField.length > 0) {
        if (!parseUnsigned(azimuthField, 359, value)) return false;
        satellite.hasAzimuth = true;
        satellite.azimuthDegrees = static_cast<uint16_t>(value);
      }
      if (signalField.length > 0) {
        if (!parseUnsigned(signalField, 99, value)) return false;
        satellite.hasSignalStrength = true;
        satellite.signalStrengthDbHz = static_cast<uint8_t>(value);
      }
      ++output.satelliteCount;
    }
    return true;
  }
};

// Correlates RMC and GGA coordinate records. RMC provides date and validity;
// GGA provides fix quality, satellites-used count and the position/HDOP. Both
// sentences must have the same talker ID and UTC time-of-day. GSA/GSV are
// intentionally not treated as timestamped because their standard formats
// carry no UTC.
class NmeaFixAssembler {
public:
  NmeaFixAssembler() { reset(); }

  void reset() {
    memset(&rmc_, 0, sizeof(rmc_));
    memset(&gga_, 0, sizeof(gga_));
    haveRmc_ = false;
    haveGga_ = false;
    haveEmitted_ = false;
    lastEmittedTimeMs_ = 0;
    memset(&lastEmittedDate_, 0, sizeof(lastEmittedDate_));
    memset(rmcTalkerId_, 0, sizeof(rmcTalkerId_));
    memset(ggaTalkerId_, 0, sizeof(ggaTalkerId_));
  }

  // Returns true once for each new coherent, valid RMC/GGA epoch. A no-fix or
  // mismatched pair never produces a coordinate Fix. Call reset() when the
  // input stream is restarted; receiver freshness is a provider responsibility.
  bool consume(const Sentence& sentence, Fix& output) {
    if (sentence.type == SentenceType::Rmc) {
      rmc_ = sentence.rmc;
      rmcTalkerId_[0] = sentence.talkerId[0];
      rmcTalkerId_[1] = sentence.talkerId[1];
      haveRmc_ = true;
    } else if (sentence.type == SentenceType::Gga) {
      gga_ = sentence.gga;
      ggaTalkerId_[0] = sentence.talkerId[0];
      ggaTalkerId_[1] = sentence.talkerId[1];
      haveGga_ = true;
    } else {
      return false;
    }

    if (!haveRmc_ || !haveGga_ ||
        rmcTalkerId_[0] != ggaTalkerId_[0] ||
        rmcTalkerId_[1] != ggaTalkerId_[1] ||
        !rmc_.time.valid || !gga_.time.valid ||
        rmc_.time.millisecondsOfDay != gga_.time.millisecondsOfDay ||
        !rmc_.active || !rmc_.hasPosition ||
        gga_.fixQuality == 0 || !gga_.hasPosition) {
      return false;
    }

    const bool sameDate =
      rmc_.date.valid == lastEmittedDate_.valid &&
      (!rmc_.date.valid ||
       (rmc_.date.year == lastEmittedDate_.year &&
        rmc_.date.month == lastEmittedDate_.month &&
        rmc_.date.day == lastEmittedDate_.day));
    if (haveEmitted_ && sameDate &&
        lastEmittedTimeMs_ == rmc_.time.millisecondsOfDay) {
      return false;
    }

    memset(&output, 0, sizeof(output));
    output.time = gga_.time;
    output.date = rmc_.date;
    output.hasDate = rmc_.date.valid;
    output.latitude = gga_.latitude;
    output.longitude = gga_.longitude;
    output.fixQuality = gga_.fixQuality;
    output.satellitesUsed = gga_.satellitesUsed;
    output.hasHdop = gga_.hasHdop;
    output.hdop = gga_.hdop;
    output.hasAltitude = gga_.hasAltitude;
    output.altitudeMeters = gga_.altitudeMeters;
    output.hasGeoidSeparation = gga_.hasGeoidSeparation;
    output.geoidSeparationMeters = gga_.geoidSeparationMeters;
    output.hasSpeedKnots = rmc_.hasSpeedKnots;
    output.speedKnots = rmc_.speedKnots;
    output.hasCourseDegrees = rmc_.hasCourseDegrees;
    output.courseDegrees = rmc_.courseDegrees;

    haveEmitted_ = true;
    lastEmittedTimeMs_ = rmc_.time.millisecondsOfDay;
    lastEmittedDate_ = rmc_.date;
    return true;
  }

private:
  RmcData rmc_;
  GgaData gga_;
  bool haveRmc_;
  bool haveGga_;
  bool haveEmitted_;
  uint32_t lastEmittedTimeMs_;
  UtcDate lastEmittedDate_;
  char rmcTalkerId_[3];
  char ggaTalkerId_[3];
};

class NmeaGsvAccumulator {
public:
  enum {
    MaxSatellites = 32
  };

  enum class UpdateResult : uint8_t {
    Incomplete = 0,
    Complete,
    RejectedSequence
  };

  NmeaGsvAccumulator() { reset(); }

  void reset() {
    memset(&working_, 0, sizeof(working_));
    active_ = false;
    expectedMessageNumber_ = 0;
    generation_ = 0;
  }

  // GSV has no UTC timestamp. This assembles only a contiguous multipart
  // sequence from one talker. The caller receives a new snapshot only after
  // all fragments complete; incomplete/rejected fragments do not overwrite a
  // previously completed snapshot.
  UpdateResult consume(
    const GsvData& fragment,
    GsvSnapshot& completedSnapshot
  ) {
    if (fragment.messageNumber == 1) {
      memset(&working_, 0, sizeof(working_));
      working_.talkerId[0] = fragment.talkerId[0];
      working_.talkerId[1] = fragment.talkerId[1];
      working_.talkerId[2] = '\0';
      working_.totalMessages = fragment.totalMessages;
      working_.reportedSatellitesInView = fragment.satellitesInView;
      active_ = true;
      expectedMessageNumber_ = 1;
    } else if (!active_ ||
        fragment.totalMessages != working_.totalMessages ||
        fragment.satellitesInView != working_.reportedSatellitesInView ||
        fragment.talkerId[0] != working_.talkerId[0] ||
        fragment.talkerId[1] != working_.talkerId[1] ||
        fragment.messageNumber != expectedMessageNumber_) {
      active_ = false;
      expectedMessageNumber_ = 0;
      return UpdateResult::RejectedSequence;
    }

    if (fragment.totalMessages == 0 ||
        fragment.messageNumber != expectedMessageNumber_ ||
        fragment.satelliteCount > 4 ||
        static_cast<size_t>(working_.satelliteCount) +
          fragment.satelliteCount > MaxSatellites) {
      active_ = false;
      expectedMessageNumber_ = 0;
      return UpdateResult::RejectedSequence;
    }

    for (uint8_t i = 0; i < fragment.satelliteCount; ++i) {
      working_.satellites[working_.satelliteCount++] = fragment.satellites[i];
    }

    if (fragment.messageNumber == fragment.totalMessages) {
      ++generation_;
      working_.generation = generation_;
      completedSnapshot = working_;
      active_ = false;
      expectedMessageNumber_ = 0;
      return UpdateResult::Complete;
    }

    ++expectedMessageNumber_;
    return UpdateResult::Incomplete;
  }

private:
  GsvSnapshot working_;
  bool active_;
  uint8_t expectedMessageNumber_;
  uint32_t generation_;
};

}  // namespace gnss

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/services/Nmea0183Parser.h"

static bool expect(bool condition, const char* message) {
  if (!condition) fprintf(stderr, "FAIL: %s\n", message);
  return condition;
}

static void makeSentence(
  const char* payload,
  char* output,
  size_t capacity,
  bool includeLineEnding = true
) {
  uint8_t checksum = 0;
  for (size_t i = 0; payload[i] != '\0'; ++i) {
    checksum ^= static_cast<uint8_t>(payload[i]);
  }
  snprintf(output, capacity, includeLineEnding
    ? "$%s*%02X\r\n" : "$%s*%02X", payload, checksum);
}

static bool parsePayload(const char* payload, gnss::Sentence& sentence) {
  char line[gnss::Nmea0183Parser::MaxSentenceLength + 1];
  makeSentence(payload, line, sizeof(line));
  return gnss::Nmea0183Parser::parse(line, strlen(line), sentence) ==
    gnss::ParseResult::Ok;
}

static bool testRmcParsingAndCoordinateConversion() {
  const char* line =
    "$GPRMC,235956.00,A,5331.71961,N,00216.05944,W,0.217,,161226,,,A*6D\r\n";
  gnss::Sentence sentence;
  const gnss::ParseResult result =
    gnss::Nmea0183Parser::parse(line, strlen(line), sentence);
  if (!expect(result == gnss::ParseResult::Ok, "captured RMC parses") ||
      !expect(sentence.type == gnss::SentenceType::Rmc, "RMC type") ||
      !expect(strcmp(sentence.talkerId, "GP") == 0, "RMC talker id") ||
      !expect(sentence.rmc.active, "RMC active status") ||
      !expect(sentence.rmc.hasPosition, "RMC position present") ||
      !expect(fabs(sentence.rmc.latitude - 53.5286601666667) < 0.00000001,
        "latitude converts from ddmm.mmmm to decimal degrees") ||
      !expect(fabs(sentence.rmc.longitude - (-2.26765733333333)) < 0.00000001,
        "west longitude converts to negative decimal degrees") ||
      !expect(sentence.rmc.hasSpeedKnots &&
        fabs(sentence.rmc.speedKnots - 0.217) < 0.000001,
        "RMC speed parsed") ||
      !expect(!sentence.rmc.hasCourseDegrees,
        "blank RMC course remains unavailable") ||
      !expect(sentence.rmc.time.valid &&
        sentence.rmc.time.millisecondsOfDay == 86396000UL,
        "RMC UTC time parsed") ||
      !expect(sentence.rmc.date.valid && sentence.rmc.date.year == 2026 &&
        sentence.rmc.date.month == 12 && sentence.rmc.date.day == 16,
        "RMC date parsed with NMEA two-digit-year pivot")) {
    return false;
  }

  return true;
}

static bool testGgaAndDopParsing() {
  const char* line =
    "$GPGGA,235955.00,5331.71951,N,00216.05956,W,1,06,1.63,103.2,M,48.5,M,,*4D";
  gnss::Sentence sentence;
  const gnss::ParseResult result =
    gnss::Nmea0183Parser::parse(line, strlen(line), sentence);
  return expect(result == gnss::ParseResult::Ok, "captured GGA parses") &&
    expect(sentence.type == gnss::SentenceType::Gga, "GGA type") &&
    expect(sentence.gga.fixQuality == 1, "autonomous fix quality retained") &&
    expect(sentence.gga.satellitesUsed == 6, "GGA satellites-used count") &&
    expect(sentence.gga.hasHdop && fabs(sentence.gga.hdop - 1.63) < 0.0001,
      "GGA HDOP retained as geometry, not accuracy radius") &&
    expect(sentence.gga.hasAltitude &&
      fabs(sentence.gga.altitudeMeters - 103.2) < 0.0001,
      "GGA altitude retained") &&
    expect(sentence.gga.hasGeoidSeparation &&
      fabs(sentence.gga.geoidSeparationMeters - 48.5) < 0.0001,
      "GGA geoid separation retained");
}

static bool testGgaNoFixAndMissingFields() {
  gnss::Sentence sentence;
  if (!expect(parsePayload(
        "GPGGA,233334.00,,,,,0,00,99.99,,,,,,", sentence),
        "zero-quality GGA with empty coordinates parses") ||
      !expect(sentence.gga.fixQuality == 0, "GGA no-fix quality retained") ||
      !expect(!sentence.gga.hasPosition, "no-fix GGA has no position") ||
      !expect(sentence.gga.satellitesUsed == 0, "zero satellites retained") ||
      !expect(sentence.gga.hasHdop && fabs(sentence.gga.hdop - 99.99) < 0.0001,
        "no-fix sentinel HDOP retained as a value")) {
    return false;
  }

  if (!expect(parsePayload(
        "GPRMC,233334.00,V,,,,,,,161226,,,N", sentence),
        "void RMC with empty coordinates parses") ||
      !expect(!sentence.rmc.active, "void RMC marked inactive") ||
      !expect(!sentence.rmc.hasPosition, "void RMC has no position") ||
      !expect(!sentence.rmc.hasSpeedKnots,
        "blank speed remains unavailable") ||
      !expect(!parsePayload(
        "GPGGA,233334.00,,,,,1,04,1.20,,,,,,", sentence),
        "positive-quality GGA without coordinates is rejected")) {
    return false;
  }
  return true;
}


static bool testGgaAltitudeAndGeoidRequireMetres() {
  gnss::Sentence sentence;
  if (!expect(!parsePayload(
        "GPGGA,123519.00,4807.038,N,01131.000,E,1,06,1.2,10.0,F,48.5,M,,",
        sentence), "non-metre altitude unit is rejected") ||
      !expect(!parsePayload(
        "GPGGA,123519.00,4807.038,N,01131.000,E,1,06,1.2,10.0,M,48.5,F,,",
        sentence), "non-metre geoid separation unit is rejected") ||
      !expect(!parsePayload(
        "GPGGA,123519.00,4807.038,N,01131.000,E,1,06,1.2,10.0,48.5,M,,",
        sentence), "altitude without its unit field is rejected") ||
      !expect(!parsePayload(
        "GPGGA,123519.00,4807.038,N,01131.000,E,1,06,1.2,10.0,M,48.5,,",
        sentence), "geoid separation without its unit field is rejected")) {
    return false;
  }

  if (!expect(parsePayload(
        "GPGGA,123519.00,4807.038,N,01131.000,E,1,06,1.2,,M,,M,,",
        sentence), "blank optional metre values remain valid") ||
      !expect(!sentence.gga.hasAltitude &&
        !sentence.gga.hasGeoidSeparation,
        "blank optional metre values remain unavailable")) {
    return false;
  }
  return true;
}

static bool testGsaParsing() {
  const char* line =
    "$GPGSA,A,3,01,03,17,32,19,22,,,,,,,2.32,1.63,1.65*0A";
  gnss::Sentence sentence;
  const gnss::ParseResult result =
    gnss::Nmea0183Parser::parse(line, strlen(line), sentence);
  return expect(result == gnss::ParseResult::Ok, "captured GSA parses") &&
    expect(sentence.type == gnss::SentenceType::Gsa, "GSA type") &&
    expect(sentence.gsa.selectionMode == 'A', "GSA automatic selection mode") &&
    expect(sentence.gsa.fixType == 3, "GSA 3D fix type") &&
    expect(sentence.gsa.satelliteCount == 6, "GSA satellite identifiers counted") &&
    expect(sentence.gsa.satelliteIds[0] == 1 &&
      sentence.gsa.satelliteIds[5] == 22, "GSA satellite identifiers retained") &&
    expect(sentence.gsa.hasPdop && fabs(sentence.gsa.pdop - 2.32) < 0.0001,
      "GSA PDOP retained") &&
    expect(sentence.gsa.hasHdop && fabs(sentence.gsa.hdop - 1.63) < 0.0001,
      "GSA HDOP retained") &&
    expect(sentence.gsa.hasVdop && fabs(sentence.gsa.vdop - 1.65) < 0.0001,
      "GSA VDOP retained");
}

static bool testGsvFragmentsAndAccumulator() {
  gnss::Sentence first;
  gnss::Sentence second;
  if (!expect(parsePayload(
        "GPGSV,2,1,05,01,58,115,17,03,84,240,27,17,53,272,28,19,34,305,10",
        first), "first GSV fragment parses") ||
      !expect(parsePayload(
        "GPGSV,2,2,05,22,13,261,28", second),
        "second GSV fragment parses") ||
      !expect(first.gsv.totalMessages == 2 && first.gsv.messageNumber == 1,
        "GSV fragment numbering retained") ||
      !expect(first.gsv.satelliteCount == 4,
        "four satellites decoded from first GSV fragment") ||
      !expect(second.gsv.satelliteCount == 1,
        "one satellite decoded from final fragment")) {
    return false;
  }

  gnss::NmeaGsvAccumulator accumulator;
  gnss::GsvSnapshot snapshot = {};
  if (!expect(accumulator.consume(first.gsv, snapshot) ==
        gnss::NmeaGsvAccumulator::UpdateResult::Incomplete,
        "GSV first fragment remains incomplete") ||
      !expect(snapshot.satelliteCount == 0,
        "incomplete GSV does not publish a partial snapshot") ||
      !expect(accumulator.consume(second.gsv, snapshot) ==
        gnss::NmeaGsvAccumulator::UpdateResult::Complete,
        "GSV sequence completes") ||
      !expect(snapshot.satelliteCount == 5 &&
        snapshot.reportedSatellitesInView == 5,
        "GSV full satellite set published") ||
      !expect(snapshot.satellites[0].hasSignalStrength &&
        snapshot.satellites[0].signalStrengthDbHz == 17,
        "GSV signal strength retained") ||
      !expect(snapshot.generation == 1, "GSV generation increments")) {
    return false;
  }

  gnss::Sentence noSignal;
  if (!expect(parsePayload(
        "GPGSV,1,1,01,32,18,039,", noSignal),
        "GSV satellite with blank signal strength parses") ||
      !expect(!noSignal.gsv.satellites[0].hasSignalStrength,
        "blank GSV signal is not converted to zero dB-Hz")) {
    return false;
  }
  return true;
}

static bool testChecksumsFramingAndUnsupportedSentences() {
  gnss::Sentence sentence;
  char badChecksum[] =
    "$GPRMC,235956.00,A,5331.71961,N,00216.05944,W,0.217,,161226,,,A*00";
  const char* noChecksum = "$GPRMC,235956.00,A";
  const char* missingPrefix = "GPRMC,235956.00,A*00";
  if (!expect(gnss::Nmea0183Parser::parse(
        badChecksum, strlen(badChecksum), sentence) ==
          gnss::ParseResult::InvalidChecksum,
        "incorrect checksum rejected") ||
      !expect(gnss::Nmea0183Parser::parse(
        noChecksum, strlen(noChecksum), sentence) ==
          gnss::ParseResult::MissingChecksum,
        "checksum is mandatory") ||
      !expect(gnss::Nmea0183Parser::parse(
        missingPrefix, strlen(missingPrefix), sentence) ==
          gnss::ParseResult::InvalidFraming,
        "missing dollar prefix rejected") ||
      !expect(gnss::Nmea0183Parser::parse(
        nullptr, 0, sentence) == gnss::ParseResult::EmptyInput,
        "null empty input rejected")) {
    return false;
  }

  char unsupported[64];
  makeSentence("GPVTG,,T,,M,0.217,N,0.402,K,A", unsupported,
    sizeof(unsupported));
  if (!expect(gnss::Nmea0183Parser::parse(
        unsupported, strlen(unsupported), sentence) ==
          gnss::ParseResult::UnsupportedSentence,
        "valid unsupported VTG sentence can be ignored")) {
    return false;
  }

  char tooLong[gnss::Nmea0183Parser::MaxSentenceLength + 2];
  memset(tooLong, 'X', sizeof(tooLong));
  if (!expect(gnss::Nmea0183Parser::parse(
        tooLong, sizeof(tooLong), sentence) ==
          gnss::ParseResult::SentenceTooLong,
        "input beyond the fixed sentence bound is rejected")) {
    return false;
  }

  char tooManyFields[160];
  char payload[140];
  strcpy(payload, "GPRMC");
  for (size_t i = 0; i < 25; ++i) strcat(payload, ",");
  makeSentence(payload, tooManyFields, sizeof(tooManyFields));
  return expect(gnss::Nmea0183Parser::parse(
      tooManyFields, strlen(tooManyFields), sentence) ==
        gnss::ParseResult::TooManyFields,
      "sentences exceeding fixed field capacity are rejected");
}

static bool testMalformedFieldsAndCoordinateBounds() {
  gnss::Sentence sentence;
  if (!expect(!parsePayload(
        "GPRMC,235956.00,A,5361.00000,N,00216.00000,W,0.0,,161226",
        sentence), "latitude minutes >= 60 rejected") ||
      !expect(!parsePayload(
        "GPRMC,235956.00,A,531.00000,N,00216.00000,W,0.0,,161226",
        sentence), "latitude minutes must start with two digits") ||
      !expect(!parsePayload(
        "GPRMC,235956.00,A,5331.00000,N,0021.00000,W,0.0,,161226",
        sentence), "longitude minutes must start with two digits") ||
      !expect(!parsePayload(
        "GPRMC,235956.00,A,9100.00000,N,00216.00000,W,0.0,,161226",
        sentence), "latitude degrees beyond 90 rejected") ||
      !expect(!parsePayload(
        "GPRMC,235956.00,A,9000.00001,N,00216.00000,W,0.0,,161226",
        sentence), "nonzero minutes at maximum latitude rejected") ||
      !expect(!parsePayload(
        "GPRMC,235956.00,A,5331.00000,Q,00216.00000,W,0.0,,161226",
        sentence), "invalid latitude hemisphere rejected") ||
      !expect(!parsePayload(
        "GPRMC,235956.00,A,5331.00000,N,00216.00000,X,0.0,,161226",
        sentence), "invalid longitude hemisphere rejected") ||
      !expect(!parsePayload(
        "GPRMC,250000.00,A,5331.00000,N,00216.00000,W,0.0,,161226",
        sentence), "invalid UTC hour rejected") ||
      !expect(!parsePayload(
        "GPRMC,235956.00,A,5331.00000,N,00216.00000,W,0.0,,311326",
        sentence), "invalid calendar date rejected") ||
      !expect(!parsePayload(
        "GPGSA,A,4,01,,,,,,,,,,,,,2.0,1.0,1.0", sentence),
        "GSA fix mode outside 1..3 rejected")) {
    return false;
  }

  if (!expect(parsePayload(
        "GPRMC,120000.00,A,9000.00000,N,18000.00000,E,0.0,360.0,290224",
        sentence), "valid pole/dateline coordinate and leap date accepted") ||
      !expect(sentence.rmc.latitude == 90.0 &&
        sentence.rmc.longitude == 180.0,
        "pole and dateline coordinate values retained")) {
    return false;
  }
  return true;
}

static bool testFixAssemblerRequiresMatchingValidEpoch() {
  gnss::NmeaFixAssembler assembler;
  gnss::Sentence rmc;
  gnss::Sentence gga;
  gnss::Fix fix = {};

  if (!expect(parsePayload(
        "GPRMC,235956.00,A,5331.71961,N,00216.05944,W,0.217,,161226",
        rmc), "matching RMC setup parses") ||
      !expect(parsePayload(
        "GPGGA,235957.00,5331.71961,N,00216.05944,W,1,06,1.63,103.2,M,48.5,M,,",
        gga), "mismatched GGA setup parses") ||
      !expect(!assembler.consume(rmc, fix),
        "RMC alone does not produce a fix") ||
      !expect(!assembler.consume(gga, fix),
        "mismatched RMC/GGA times do not produce a fix")) {
    return false;
  }

  if (!expect(parsePayload(
        "GPGGA,235956.00,5331.71951,N,00216.05956,W,1,06,1.63,103.2,M,48.5,M,,",
        gga), "matching GGA setup parses") ||
      !expect(assembler.consume(gga, fix),
        "matching active RMC and positive-quality GGA produce a fix") ||
      !expect(fix.hasDate && fix.date.year == 2026 &&
        fix.time.millisecondsOfDay == 86396000UL,
        "assembled fix retains coherent UTC date/time") ||
      !expect(fabs(fix.latitude - 53.5286585) < 0.0000001,
        "assembled position comes from GGA") ||
      !expect(fix.fixQuality == 1 && fix.satellitesUsed == 6,
        "assembled fix carries quality and used-satellite count") ||
      !expect(fix.hasHdop && fabs(fix.hdop - 1.63) < 0.0001,
        "assembled fix keeps HDOP separate")) {
    return false;
  }
  if (!expect(!assembler.consume(gga, fix),
        "duplicate epoch does not emit duplicate fix")) {
    return false;
  }

  if (!expect(parsePayload(
        "GPRMC,235958.00,V,,,,,,,161226,,,N", rmc),
        "invalid RMC setup parses") ||
      !expect(!assembler.consume(rmc, fix),
        "void RMC does not produce a fix")) {
    return false;
  }

  gnss::NmeaFixAssembler noFixAssembler;
  if (!expect(parsePayload(
        "GPRMC,235959.00,A,5331.71961,N,00216.05944,W,0.217,,161226",
        rmc), "valid RMC for no-fix pair parses") ||
      !expect(parsePayload(
        "GPGGA,235959.00,,,,,0,00,99.99,,,,,,", gga),
        "no-fix GGA for pair parses") ||
      !expect(!noFixAssembler.consume(rmc, fix),
        "new RMC alone does not produce a fix") ||
      !expect(!noFixAssembler.consume(gga, fix),
        "zero-quality GGA prevents fix publication")) {
    return false;
  }
  return true;
}


static bool testFixAssemblerRequiresMatchingTalkerIds() {
  gnss::Sentence rmc;
  gnss::Sentence gga;
  gnss::Fix fix = {};

  if (!expect(parsePayload(
        "GPRMC,123519.00,A,4807.038,N,01131.000,E,0.0,,230394", rmc),
        "GP RMC for talker matching parses") ||
      !expect(parsePayload(
        "GNGGA,123519.00,4807.038,N,01131.000,E,1,06,1.2,10.0,M,48.5,M,,",
        gga), "GN GGA for talker mismatch parses")) {
    return false;
  }

  gnss::NmeaFixAssembler mixedTalkerAssembler;
  if (!expect(!mixedTalkerAssembler.consume(rmc, fix),
        "RMC alone waits for GGA") ||
      !expect(!mixedTalkerAssembler.consume(gga, fix),
        "different talker IDs are not correlated")) {
    return false;
  }

  if (!expect(parsePayload(
        "GPGGA,123519.00,4807.038,N,01131.000,E,1,06,1.2,10.0,M,48.5,M,,",
        gga), "matching GP GGA parses") ||
      !expect(mixedTalkerAssembler.consume(gga, fix),
        "matching GP RMC and GP GGA produce a fix")) {
    return false;
  }

  if (!expect(parsePayload(
        "GNRMC,123519.00,A,4807.038,N,01131.000,E,0.0,,230394", rmc),
        "GN RMC for talker matching parses") ||
      !expect(parsePayload(
        "GNGGA,123519.00,4807.038,N,01131.000,E,1,06,1.2,10.0,M,48.5,M,,",
        gga), "matching GN GGA parses")) {
    return false;
  }

  gnss::NmeaFixAssembler gnTalkerAssembler;
  return expect(!gnTalkerAssembler.consume(rmc, fix),
      "GN RMC alone waits for GGA") &&
    expect(gnTalkerAssembler.consume(gga, fix),
      "matching GN RMC and GN GGA produce a fix");
}

static bool testTimestampFractionAndTalkerVariants() {
  gnss::Sentence sentence;
  if (!expect(parsePayload(
        "GNRMC,123519.123456,A,4807.038,N,01131.000,E,0.0,,230394",
        sentence), "GN talker RMC with fractional UTC parses") ||
      !expect(strcmp(sentence.talkerId, "GN") == 0,
        "GN talker id accepted") ||
      !expect(sentence.rmc.time.millisecond == 123,
        "fractional UTC truncated to millisecond precision") ||
      !expect(sentence.rmc.date.year == 1994,
        "two-digit year pivot maps 94 to 1994")) {
    return false;
  }
  return true;
}

static bool testFractionalMillisecondsPreserveValuesAndMatchEpochs() {
  static const char* rmcPayloads[] = {
    "GPRMC,123519.256,A,4807.038,N,01131.000,E,0.0,,230394",
    "GPRMC,123519.500,A,4807.038,N,01131.000,E,0.0,,230394",
    "GPRMC,123519.999,A,4807.038,N,01131.000,E,0.0,,230394"
  };
  static const uint16_t expectedMilliseconds[] = {256, 500, 999};
  static const uint32_t expectedMillisecondsOfDay[] = {
    45319256UL, 45319500UL, 45319999UL
  };

  for (size_t i = 0; i < 3; ++i) {
    gnss::Sentence sentence;
    if (!expect(parsePayload(rmcPayloads[i], sentence),
          "fractional RMC timestamp parses") ||
        !expect(sentence.rmc.time.millisecond == expectedMilliseconds[i],
          "fractional milliseconds retain values above uint8 range") ||
        !expect(sentence.rmc.time.millisecondsOfDay ==
          expectedMillisecondsOfDay[i],
          "fractional milliseconds contribute correctly to UTC epoch")) {
      return false;
    }
  }

  gnss::Sentence rmc;
  gnss::Sentence gga;
  gnss::Fix fix = {};
  if (!expect(parsePayload(
        "GPRMC,123519.500,A,4807.038,N,01131.000,E,0.0,,230394", rmc),
        "RMC with 500 milliseconds parses") ||
      !expect(parsePayload(
        "GPGGA,123519.500,4807.038,N,01131.000,E,1,06,1.2,10.0,M,48.5,M,,",
        gga), "GGA with 500 milliseconds parses")) {
    return false;
  }

  gnss::NmeaFixAssembler assembler;
  if (!expect(!assembler.consume(rmc, fix),
        "RMC with fractional timestamp waits for matching GGA") ||
      !expect(assembler.consume(gga, fix),
        "RMC and GGA with 500 milliseconds correlate") ||
      !expect(fix.time.millisecond == 500 &&
        fix.time.millisecondsOfDay == 45319500UL,
        "assembled fix retains full fractional UTC timestamp")) {
    return false;
  }
  return true;
}

static bool testGsvSequenceRejectsOutOfOrderFragments() {
  gnss::Sentence first;
  gnss::Sentence third;
  if (!expect(parsePayload(
        "GPGSV,3,1,09,01,70,108,19,02,45,116,24,03,72,239,19,04,19,178,17",
        first), "three-part GSV first fragment parses") ||
      !expect(parsePayload(
        "GPGSV,3,3,09,22,20,271,17", third),
        "three-part GSV third fragment parses")) {
    return false;
  }
  gnss::NmeaGsvAccumulator accumulator;
  gnss::GsvSnapshot snapshot = {};
  if (!expect(accumulator.consume(first.gsv, snapshot) ==
        gnss::NmeaGsvAccumulator::UpdateResult::Incomplete,
        "GSV first fragment starts sequence") ||
      !expect(accumulator.consume(third.gsv, snapshot) ==
        gnss::NmeaGsvAccumulator::UpdateResult::RejectedSequence,
        "out-of-order GSV fragment is rejected") ||
      !expect(snapshot.satelliteCount == 0,
        "rejected GSV sequence publishes no partial snapshot")) {
    return false;
  }
  return true;
}

int main() {
  if (!testRmcParsingAndCoordinateConversion()) return EXIT_FAILURE;
  if (!testGgaAndDopParsing()) return EXIT_FAILURE;
  if (!testGgaNoFixAndMissingFields()) return EXIT_FAILURE;
  if (!testGgaAltitudeAndGeoidRequireMetres()) return EXIT_FAILURE;
  if (!testGsaParsing()) return EXIT_FAILURE;
  if (!testGsvFragmentsAndAccumulator()) return EXIT_FAILURE;
  if (!testChecksumsFramingAndUnsupportedSentences()) return EXIT_FAILURE;
  if (!testMalformedFieldsAndCoordinateBounds()) return EXIT_FAILURE;
  if (!testFixAssemblerRequiresMatchingValidEpoch()) return EXIT_FAILURE;
  if (!testFixAssemblerRequiresMatchingTalkerIds()) return EXIT_FAILURE;
  if (!testTimestampFractionAndTalkerVariants()) return EXIT_FAILURE;
  if (!testFractionalMillisecondsPreserveValuesAndMatchEpochs()) return EXIT_FAILURE;
  if (!testGsvSequenceRejectsOutOfOrderFragments()) return EXIT_FAILURE;

  printf("GNSS NMEA parser tests passed.\n");
  return EXIT_SUCCESS;
}

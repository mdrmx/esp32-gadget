#include "src/services/Nmea0183Parser.h"
#include "src/services/Nmea0183StreamBuffer.h"

#include <stdio.h>
#include <string.h>

namespace {
int failures = 0;

#define CHECK(condition) do { \
  if (!(condition)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; \
  } \
} while (0)

const char* validRmc =
  "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A";

void testCrLfSentenceAndParserIntegration() {
  gnss::Nmea0183StreamBuffer stream;
  char captured[gnss::Nmea0183StreamBuffer::MaxSentenceLength + 1] = {};
  size_t capturedLength = 0;
  unsigned completed = 0;

  const size_t inputLength = strlen(validRmc);
  for (size_t i = 0; i < inputLength; ++i) {
    const gnss::Nmea0183StreamBuffer::FeedResult result =
      stream.push(validRmc[i]);
    CHECK(result !=
          gnss::Nmea0183StreamBuffer::FeedResult::SentenceReady);
  }
  CHECK(stream.isCollecting());
  CHECK(stream.length() == 0);

  CHECK(stream.push('\r') ==
        gnss::Nmea0183StreamBuffer::FeedResult::SentenceReady);
  capturedLength = stream.length();
  memcpy(captured, stream.data(), capturedLength + 1);
  ++completed;
  CHECK(stream.push('\n') ==
        gnss::Nmea0183StreamBuffer::FeedResult::None);
  CHECK(stream.length() == 0);

  CHECK(completed == 1);
  CHECK(capturedLength == inputLength);
  CHECK(strcmp(captured, validRmc) == 0);

  gnss::Sentence sentence = {};
  CHECK(gnss::Nmea0183Parser::parse(
          captured, capturedLength, sentence) == gnss::ParseResult::Ok);
  CHECK(sentence.type == gnss::SentenceType::Rmc);
  CHECK(sentence.rmc.active);
  CHECK(sentence.rmc.hasPosition);
}

void testLfAndLeadingNoise() {
  gnss::Nmea0183StreamBuffer stream;
  for (const char* noise = "boot text\r\n"; *noise != '\0'; ++noise) {
    CHECK(stream.push(*noise) ==
          gnss::Nmea0183StreamBuffer::FeedResult::None);
  }

  const size_t inputLength = strlen(validRmc);
  for (size_t i = 0; i < inputLength; ++i) {
    stream.push(validRmc[i]);
  }
  CHECK(stream.push('\n') ==
        gnss::Nmea0183StreamBuffer::FeedResult::SentenceReady);
  CHECK(stream.length() == inputLength);
  CHECK(strcmp(stream.data(), validRmc) == 0);
}

void testBackToBackSentences() {
  gnss::Nmea0183StreamBuffer stream;
  unsigned completed = 0;
  const char* input = "$GPXXX,1*00\r\n$GPYYY,2*00\n";
  for (const char* cursor = input; *cursor != '\0'; ++cursor) {
    const gnss::Nmea0183StreamBuffer::FeedResult result =
      stream.push(*cursor);
    if (result == gnss::Nmea0183StreamBuffer::FeedResult::SentenceReady) {
      ++completed;
      CHECK(stream.length() > 0);
      CHECK(stream.data()[0] == '$');
    }
  }
  CHECK(completed == 2);
}

void testResynchronisesWhenNewSentenceStartsBeforeTerminator() {
  gnss::Nmea0183StreamBuffer stream;
  const char* incomplete = "$GPRMC,incomplete";
  for (const char* cursor = incomplete; *cursor != '\0'; ++cursor) {
    stream.push(*cursor);
  }

  CHECK(stream.push('$') ==
        gnss::Nmea0183StreamBuffer::FeedResult::Resynchronised);
  for (const char* cursor = validRmc + 1; *cursor != '\0'; ++cursor) {
    stream.push(*cursor);
  }
  CHECK(stream.push('\r') ==
        gnss::Nmea0183StreamBuffer::FeedResult::SentenceReady);
  CHECK(strcmp(stream.data(), validRmc) == 0);
}

void testOverlongSentenceIsDroppedAndNextSentenceRecovers() {
  gnss::Nmea0183StreamBuffer stream;
  CHECK(stream.push('$') == gnss::Nmea0183StreamBuffer::FeedResult::None);

  bool overflowed = false;
  for (uint16_t i = 0; i < gnss::Nmea0183StreamBuffer::MaxSentenceLength; ++i) {
    const gnss::Nmea0183StreamBuffer::FeedResult result = stream.push('A');
    if (result == gnss::Nmea0183StreamBuffer::FeedResult::Overflow) {
      overflowed = true;
      break;
    }
  }
  CHECK(overflowed);
  CHECK(!stream.isCollecting());

  stream.push('\r');
  for (const char* cursor = validRmc; *cursor != '\0'; ++cursor) {
    stream.push(*cursor);
  }
  CHECK(stream.push('\n') ==
        gnss::Nmea0183StreamBuffer::FeedResult::SentenceReady);
  CHECK(strcmp(stream.data(), validRmc) == 0);
}

void testInvalidControlByteDropsCurrentSentence() {
  gnss::Nmea0183StreamBuffer stream;
  stream.push('$');
  stream.push('G');
  CHECK(stream.push('\t') ==
        gnss::Nmea0183StreamBuffer::FeedResult::InvalidByte);
  CHECK(!stream.isCollecting());

  for (const char* cursor = validRmc; *cursor != '\0'; ++cursor) {
    stream.push(*cursor);
  }
  CHECK(stream.push('\r') ==
        gnss::Nmea0183StreamBuffer::FeedResult::SentenceReady);
  CHECK(strcmp(stream.data(), validRmc) == 0);
}

}  // namespace

int main() {
  testCrLfSentenceAndParserIntegration();
  testLfAndLeadingNoise();
  testBackToBackSentences();
  testResynchronisesWhenNewSentenceStartsBeforeTerminator();
  testOverlongSentenceIsDroppedAndNextSentenceRecovers();
  testInvalidControlByteDropsCurrentSentence();

  if (failures != 0) {
    fprintf(stderr, "%d NMEA stream-buffer test(s) failed.\n", failures);
    return 1;
  }
  printf("NMEA stream-buffer tests passed.\n");
  return 0;
}

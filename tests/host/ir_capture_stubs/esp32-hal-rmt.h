#ifndef ESP32_GADGET_TEST_ESP32_HAL_RMT_H
#define ESP32_GADGET_TEST_ESP32_HAL_RMT_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
  RMT_RX_MODE = 0,
  RMT_TX_MODE = 1
} rmt_ch_dir_t;

typedef enum {
  RMT_MEM_NUM_BLOCKS_1 = 1
} rmt_reserve_memsize_t;

typedef union {
  struct {
    uint32_t duration0 : 15;
    uint32_t level0 : 1;
    uint32_t duration1 : 15;
    uint32_t level1 : 1;
  };
  uint32_t val;
} rmt_data_t;

enum { FAKE_RMT_SYMBOL_CAPACITY = 48 };

struct FakeRmtState {
  int initCalls;
  int minThresholdCalls;
  int maxThresholdCalls;
  int readCalls;
  int receiveCompleteCalls;
  int deinitCalls;
  int lastPin;
  uint32_t frequencyHz;
  uint8_t minThreshold;
  uint16_t maxThreshold;
  bool initSucceeds;
  bool minThresholdSucceeds;
  bool maxThresholdSucceeds;
  bool readSucceeds;
  bool autoCompleteRead;
  bool completed;
  size_t inputCount;
  rmt_data_t input[FAKE_RMT_SYMBOL_CAPACITY];
};

extern FakeRmtState fakeRmtState;
extern uint32_t fakeMillisValue;

bool rmtInit(
    int pin,
    rmt_ch_dir_t direction,
    rmt_reserve_memsize_t memoryBlocks,
    uint32_t frequencyHz);
bool rmtSetRxMinThreshold(int pin, uint8_t threshold);
bool rmtSetRxMaxThreshold(int pin, uint16_t threshold);
bool rmtReadAsync(int pin, rmt_data_t* data, size_t* symbolCount);
bool rmtReceiveCompleted(int pin);
bool rmtDeinit(int pin);

#endif  // ESP32_GADGET_TEST_ESP32_HAL_RMT_H

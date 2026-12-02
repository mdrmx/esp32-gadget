#ifndef ESP32_GADGET_IR_HARDWARE_CONFIG_H
#define ESP32_GADGET_IR_HARDWARE_CONFIG_H

// Waveshare ESP32-S3-Touch-LCD-2: GPIO6 is exposed on P1 pin 5 and is not
// assigned to an onboard peripheral. Keep IR TX on GPIO18. The demodulating
// receiver OUT pin must use 3.3 V logic; its GND must share board ground.
namespace IRHardwareConfig {
static const int IR_RECEIVER_INPUT_PIN = 6;
}

#endif  // ESP32_GADGET_IR_HARDWARE_CONFIG_H

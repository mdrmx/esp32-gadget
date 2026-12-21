#ifndef ESP32_GADGET_IR_HARDWARE_CONFIG_H
#define ESP32_GADGET_IR_HARDWARE_CONFIG_H

// Waveshare ESP32-S3-Touch-LCD-2 Rev2.0 pin assignments used by the Gadget.
// GPIO6 is exposed on P1 and is the IR receiver input. GPIO17 is exposed on
// P1 and is reused for IR TX while the camera connector is unpopulated; on a
// connected camera it is CAM_PWDN. GPIO18 is reserved for V2 charge status.
// IR logic must remain at 3.3 V and share board ground.
namespace IRHardwareConfig {
static const int IR_RECEIVER_INPUT_PIN = 6;
static const int IR_TRANSMITTER_OUTPUT_PIN = 17;
}

#endif  // ESP32_GADGET_IR_HARDWARE_CONFIG_H

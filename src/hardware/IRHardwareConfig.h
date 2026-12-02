#ifndef ESP32_GADGET_IR_HARDWARE_CONFIG_H
#define ESP32_GADGET_IR_HARDWARE_CONFIG_H

// Set this to the ESP32-S3 GPIO connected to the demodulating IR receiver's
// OUT pin once the receiver module and wiring have been confirmed. Leaving it
// at -1 safely disables learning; no receive GPIO is assumed by this project.
namespace IRHardwareConfig {
static const int IR_RECEIVER_INPUT_PIN = -1;
}

#endif  // ESP32_GADGET_IR_HARDWARE_CONFIG_H

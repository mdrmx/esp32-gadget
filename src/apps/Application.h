#ifndef ESP32_GADGET_APPLICATION_H
#define ESP32_GADGET_APPLICATION_H

#include "ApplicationInputEvent.h"

// Platform-neutral lifecycle contract for one application.
// Implementations must retain their own app state and borrow platform services;
// they must not initialise or destroy shared hardware when entering/leaving.
class Application {
 public:
  virtual ~Application() {}

  // Stable, non-empty identifier used by ApplicationManager.
  virtual const char* id() const = 0;

  // Performs first-time initialisation. A failed begin must leave the app inactive.
  virtual bool begin() = 0;

  // Re-enters an application that has previously begun and was suspended.
  // The default preserves compatibility with apps whose begin() is resumable.
  virtual bool resume() {
    return begin();
  }

  // Temporarily removes the app from the foreground while retaining state.
  // The default maps to the legacy end() behaviour.
  virtual void suspend() {
    end();
  }

  // Delivers one normalised input sample to the foreground application.
  // Platform-owned gestures and overlays are dispatched before this point.
  virtual void handleInput(const ApplicationInputEvent&) {}

  // Advances only the active application's work.
  virtual void update() = 0;

  // Legacy/final app stop hook. The manager uses suspend() for ordinary
  // launcher and app-switch transitions; no current app is destroyed at runtime.
  virtual void end() = 0;
};

#endif  // ESP32_GADGET_APPLICATION_H

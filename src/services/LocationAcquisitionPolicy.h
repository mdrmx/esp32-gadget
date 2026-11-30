#pragma once

#include <stdint.h>

// Pure platform scheduling policy for the location worker. This class does
// not access Wi-Fi, the application manager, FreeRTOS or the snapshot store;
// the composition root supplies the current platform state on each pass.
class LocationAcquisitionPolicy {
public:
  static const uint32_t RetryIntervalMs = 300000UL;
  static const uint32_t RefreshIntervalMs = 3600000UL;

  enum class Decision : uint8_t {
    WaitForWorker,
    WaitForConnectivity,
    WaitForLookup,
    WaitForWiFiScan,
    StartInitial,
    WaitForActiveApplication,
    WaitForRetryBackoff,
    StartRetry,
    WaitForSnapshot,
    WaitForFreshSnapshot,
    StartRefresh
  };

  struct Inputs {
    uint32_t nowMs;
    bool workerReady;
    bool connected;
    bool lookupInProgress;
    bool wifiScanInProgress;
    bool applicationActive;
    bool lastAttemptFailed;
    bool hasMeasuredFix;
    bool measuredFixStale;

    Inputs()
        : nowMs(0),
          workerReady(false),
          connected(false),
          lookupInProgress(false),
          wifiScanInProgress(false),
          applicationActive(false),
          lastAttemptFailed(false),
          hasMeasuredFix(false),
          measuredFixStale(false) {}
  };

  LocationAcquisitionPolicy()
      : hasAttempted_(false), lastAttemptAtMs_(0) {}

  Decision evaluate(const Inputs& input) const {
    // Resource/connectivity gates always take precedence over scheduling.
    if (!input.workerReady) {
      return Decision::WaitForWorker;
    }
    if (!input.connected) {
      return Decision::WaitForConnectivity;
    }
    if (input.lookupInProgress) {
      return Decision::WaitForLookup;
    }
    if (input.wifiScanInProgress) {
      return Decision::WaitForWiFiScan;
    }

    // The first lookup is independent of app selection. Weather may already
    // be waiting for this initial shared snapshot when connectivity arrives.
    if (!hasAttempted_) {
      return Decision::StartInitial;
    }

    // Subsequent provider work must not overlap an active app's synchronous
    // Weather HTTP stages. It can run again when the launcher is visible.
    if (input.applicationActive) {
      return Decision::WaitForActiveApplication;
    }

    if (input.lastAttemptFailed) {
      const uint32_t elapsed =
          static_cast<uint32_t>(input.nowMs - lastAttemptAtMs_);
      return elapsed >= RetryIntervalMs
          ? Decision::StartRetry
          : Decision::WaitForRetryBackoff;
    }

    if (!input.hasMeasuredFix) {
      return Decision::WaitForSnapshot;
    }

    return input.measuredFixStale
        ? Decision::StartRefresh
        : Decision::WaitForFreshSnapshot;
  }

  // Record both accepted requests and rejected submissions. The caller also
  // records completion so retry backoff begins at the end of provider work.
  void noteAttempt(uint32_t nowMs) {
    hasAttempted_ = true;
    lastAttemptAtMs_ = nowMs;
  }

  bool hasAttempted() const {
    return hasAttempted_;
  }

  uint32_t lastAttemptAtMs() const {
    return lastAttemptAtMs_;
  }

  static bool isStartDecision(Decision decision) {
    return decision == Decision::StartInitial ||
           decision == Decision::StartRetry ||
           decision == Decision::StartRefresh;
  }

  // ConnectivityManager may retry association only when neither owner is
  // using the Wi-Fi interface. The explicit user scan and location worker are
  // mutually exclusive with manager-owned reconnect attempts.
  static bool shouldAllowConnectivityRetry(
      bool wifiScanInProgress,
      bool locationLookupInProgress
  ) {
    return !wifiScanInProgress && !locationLookupInProgress;
  }

private:
  bool hasAttempted_;
  uint32_t lastAttemptAtMs_;
};

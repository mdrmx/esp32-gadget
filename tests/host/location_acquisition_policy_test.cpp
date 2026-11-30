#include "src/services/LocationAcquisitionPolicy.h"

#include <stdint.h>
#include <stdio.h>

namespace {
int failures = 0;
#define CHECK(condition) do { \
  if (!(condition)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; \
  } \
} while (0)

LocationAcquisitionPolicy::Inputs connectedInputs() {
  LocationAcquisitionPolicy::Inputs input;
  input.workerReady = true;
  input.connected = true;
  return input;
}

void initialLookupWaitsForTheWorkerAndConnectivity() {
  LocationAcquisitionPolicy policy;
  LocationAcquisitionPolicy::Inputs input = connectedInputs();

  input.workerReady = false;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::WaitForWorker);

  input.workerReady = true;
  input.connected = false;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::WaitForConnectivity);

  input.connected = true;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::StartInitial);
}

void initialLookupCanStartWhileWeatherWaitsForTheSnapshot() {
  LocationAcquisitionPolicy policy;
  LocationAcquisitionPolicy::Inputs input = connectedInputs();
  input.applicationActive = true;

  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::StartInitial);
  CHECK(!policy.hasAttempted());

  policy.noteAttempt(1200U);
  CHECK(policy.hasAttempted());
  CHECK(policy.lastAttemptAtMs() == 1200U);
}

void scanAndWorkerOwnershipPreventOverlappingWork() {
  LocationAcquisitionPolicy policy;
  LocationAcquisitionPolicy::Inputs input = connectedInputs();

  input.wifiScanInProgress = true;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::WaitForWiFiScan);
  CHECK(!LocationAcquisitionPolicy::shouldAllowConnectivityRetry(true, false));

  input.wifiScanInProgress = false;
  input.lookupInProgress = true;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::WaitForLookup);
  CHECK(!LocationAcquisitionPolicy::shouldAllowConnectivityRetry(false, true));

  input.lookupInProgress = false;
  CHECK(LocationAcquisitionPolicy::shouldAllowConnectivityRetry(false, false));
}

void failedAttemptsUseBoundedBackoffAndDeferWhileAnAppIsActive() {
  LocationAcquisitionPolicy policy;
  policy.noteAttempt(1000U);
  LocationAcquisitionPolicy::Inputs input = connectedInputs();
  input.nowMs = 1000U;
  input.lastAttemptFailed = true;
  input.applicationActive = true;

  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::WaitForActiveApplication);

  input.applicationActive = false;
  input.nowMs = 1000U + LocationAcquisitionPolicy::RetryIntervalMs - 1U;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::WaitForRetryBackoff);

  input.nowMs = 1000U + LocationAcquisitionPolicy::RetryIntervalMs;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::StartRetry);
}

void measuredFixRefreshWaitsForLauncherAndStaleness() {
  LocationAcquisitionPolicy policy;
  CHECK(LocationAcquisitionPolicy::RefreshIntervalMs == 3600000UL);
  policy.noteAttempt(1000U);
  LocationAcquisitionPolicy::Inputs input = connectedInputs();
  input.nowMs = 2000U;
  input.hasMeasuredFix = true;
  input.measuredFixStale = true;
  input.applicationActive = true;

  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::WaitForActiveApplication);

  input.applicationActive = false;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::StartRefresh);

  input.measuredFixStale = false;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::WaitForFreshSnapshot);

  input.hasMeasuredFix = false;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::WaitForSnapshot);
}

void retryBackoffUsesUnsignedElapsedTimeAcrossMillisRollover() {
  LocationAcquisitionPolicy policy;
  const uint32_t startedAt = UINT32_MAX - 1000U;
  policy.noteAttempt(startedAt);

  LocationAcquisitionPolicy::Inputs input = connectedInputs();
  input.lastAttemptFailed = true;
  input.nowMs = startedAt + LocationAcquisitionPolicy::RetryIntervalMs - 1U;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::WaitForRetryBackoff);

  input.nowMs = startedAt + LocationAcquisitionPolicy::RetryIntervalMs;
  CHECK(policy.evaluate(input) ==
        LocationAcquisitionPolicy::Decision::StartRetry);
}
}

int main() {
  initialLookupWaitsForTheWorkerAndConnectivity();
  initialLookupCanStartWhileWeatherWaitsForTheSnapshot();
  scanAndWorkerOwnershipPreventOverlappingWork();
  failedAttemptsUseBoundedBackoffAndDeferWhileAnAppIsActive();
  measuredFixRefreshWaitsForLauncherAndStaleness();
  retryBackoffUsesUnsignedElapsedTimeAcrossMillisRollover();

  if (failures != 0) {
    fprintf(stderr, "%d LocationAcquisitionPolicy test(s) failed.\n",
            failures);
    return 1;
  }

  printf("LocationAcquisitionPolicy tests passed.\n");
  return 0;
}

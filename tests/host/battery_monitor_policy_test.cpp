#include <stdio.h>
#include <stdlib.h>
#include "../../src/services/BatteryMonitorPolicy.h"
static void check(bool condition, const char* expression, int line) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s (line %d)\n", expression, line);
    exit(EXIT_FAILURE);
  }
}
#define CHECK(expression) check((expression), #expression, __LINE__)
int main() {
  BatteryMonitorPolicy policy;
  CHECK(!policy.isValid());
  CHECK(policy.cellVoltageMilliVolts() == 0U);
  CHECK(policy.stateOfChargePercent() == 0U);
  CHECK(!policy.update(0, true, 1400));
  CHECK(policy.begin());
  CHECK(!policy.isValid());
  CHECK(policy.update(1000, true, 1400));
  CHECK(policy.isValid());
  CHECK(policy.cellVoltageMilliVolts() == 4200U);
  CHECK(policy.stateOfChargePercent() == 100U);
  CHECK(policy.lastSampleMs() == 1000U);
  CHECK(!policy.update(1500, false, 0));
  CHECK(policy.cellVoltageMilliVolts() == 4200U);
  CHECK(policy.stateOfChargePercent() == 100U);
  CHECK(policy.update(3000, true, 1200));
  CHECK(policy.cellVoltageMilliVolts() == 4125U);
  CHECK(policy.stateOfChargePercent() == 93U);

  BatteryMonitorPolicy curve;
  CHECK(curve.begin());
  CHECK(curve.update(1, true, 1100));
  CHECK(curve.stateOfChargePercent() == 0U);
  CHECK(curve.update(2, true, 1167));
  CHECK(curve.stateOfChargePercent() <= 10U);

  const uint32_t previousSampleMs = policy.lastSampleMs();
  CHECK(!policy.update(4000, true, 800));
  CHECK(policy.lastSampleMs() == previousSampleMs);
  CHECK(policy.isValid());
  CHECK(policy.update(13000, false, 0));
  CHECK(!policy.isValid());
  CHECK(policy.stateOfChargePercent() == 0U);
  CHECK(policy.cellVoltageMilliVolts() == 0U);
  CHECK(!policy.update(14000, false, 0));

  BatteryMonitorPolicy rollover;
  CHECK(rollover.begin());
  const uint32_t nearWrap = 0xFFFFFF00UL;
  CHECK(rollover.update(nearWrap, true, 1300));
  CHECK(rollover.isValid());
  CHECK(!rollover.update(static_cast<uint32_t>(nearWrap + 5000U), false, 0));
  CHECK(rollover.update(static_cast<uint32_t>(nearWrap + 10000U), false, 0));
  CHECK(!rollover.isValid());

  BatteryMonitorPolicy invalid;
  CHECK(invalid.begin());
  CHECK(!invalid.update(10, true, 800));
  CHECK(!invalid.isValid());
  CHECK(!invalid.update(20, true, 1500));
  CHECK(!invalid.isValid());
  printf("BatteryMonitorPolicy tests passed.\n");
  return EXIT_SUCCESS;
}

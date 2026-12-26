#include "EveningWarmth.h"

#include <Arduino.h>
#include <HalClock.h>
#include <HalFrontlight.h>

#include <ctime>

#include "CrossPointSettings.h"

namespace eveningWarmth {
namespace {
int lastPeriod = -1;  // -1 unknown, 0 day, 1 evening
unsigned long lastCheckMs = 0;
bool lastFirst = true;
}  // namespace

bool isEvening() {
  if (!SETTINGS.eveningWarmthOn || !halClock.isAvailable()) return false;
  struct tm now {};
  if (!halClock.localTime(now)) return false;
  const int h = now.tm_hour;
  const int start = SETTINGS.eveningStartHour;
  const int end = SETTINGS.eveningEndHour;
  if (start == end) return false;
  return start > end ? (h >= start || h < end) : (h >= start && h < end);
}

void tick() {
  const unsigned long now = millis();
  if (!lastFirst && now - lastCheckMs < 30000) return;
  lastFirst = false;
  lastCheckMs = now;
  if (!Frontlight.present() || !Frontlight.hasColorTemperature()) return;
  if (!SETTINGS.eveningWarmthOn) {
    if (lastPeriod == 1) Frontlight.setWarmth(SETTINGS.frontlightWarmth);
    lastPeriod = 0;
    return;
  }
  const int period = isEvening() ? 1 : 0;
  if (period == lastPeriod) return;
  lastPeriod = period;
  Frontlight.setWarmth(period == 1 ? SETTINGS.eveningWarmth : SETTINGS.frontlightWarmth);
}
}  // namespace eveningWarmth

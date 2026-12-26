#include "ReadingSpeed.h"

#include <Arduino.h>
#include <HalClock.h>
#include <HalStorage.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

namespace readingSpeed {
namespace {
constexpr const char* PATH = "/.crosspoint/reading_speed.txt";
// About 250 words a minute in typical EPUB markup (text plus tags).
constexpr float DEFAULT_BYTES_PER_MINUTE = 2200.0f;
// Trust the measurement after ten minutes of timed reading.
constexpr uint32_t MIN_SECONDS = 600;

bool loaded = false;
}  // namespace
void flushSpeed();
namespace {
uint32_t totalSeconds = 0;
uint32_t totalBytes = 0;
int pending = 0;
std::string lastPath;
uint32_t lastPosition = 0;
unsigned long lastMs = 0;

// Reading sessions for the calendar: one per sitting with a book.
struct Session {
  std::string path;
  uint32_t day = 0;
  uint32_t start = 0;    // seconds since local midnight
  uint32_t last = 0;     // seconds since midnight at the latest page
  uint32_t seconds = 0;  // time spent reading
  uint32_t pages = 0;
};
Session active;
std::vector<Session> closed;

bool localNow(uint32_t& day, uint32_t& secondOfDay) {
  struct tm now {};
  if (!halClock.isAvailable() || !halClock.localTime(now) || now.tm_year < 120) return false;
  day = static_cast<uint32_t>((now.tm_year + 1900) * 10000 + (now.tm_mon + 1) * 100 + now.tm_mday);
  secondOfDay = static_cast<uint32_t>(now.tm_hour * 3600 + now.tm_min * 60 + now.tm_sec);
  return true;
}

void closeActive() {
  if (active.day != 0 && active.seconds > 0) closed.push_back(active);
  active = Session{};
}

// Lines: "YYYYMMDD<TAB>seconds<TAB>path<TAB>startSecond<TAB>pages".
void writeClosed() {
  if (closed.empty()) return;
  String text;
  for (const auto& e : closed) {
    char head[32];
    snprintf(head, sizeof(head), "%lu\t%lu\t", static_cast<unsigned long>(e.day),
             static_cast<unsigned long>(e.seconds));
    text += head;
    text += e.path.c_str();
    char tail[32];
    snprintf(tail, sizeof(tail), "\t%lu\t%lu\n", static_cast<unsigned long>(e.start),
             static_cast<unsigned long>(e.pages));
    text += tail;
  }
  closed.clear();
  Storage.ensureDirectoryExists("/.crosspoint");
  HalFile file = Storage.open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND);
  if (file) {
    file.write(reinterpret_cast<const uint8_t*>(text.c_str()), text.length());
    file.close();
  }
}

void flushLog() {
  closeActive();
  writeClosed();
}

void logReading(const std::string& path, const uint32_t seconds) {
  uint32_t day = 0, now = 0;
  if (!localNow(day, now)) return;
  // The same sitting while the book, the day and the pace carry on (a gap of
  // up to five minutes between pages); otherwise a new session starts.
  const bool continues = active.day == day && active.path == path && now >= active.last &&
                         now - active.last <= seconds + 300;
  if (!continues) {
    closeActive();
    active.path = path;
    active.day = day;
    active.start = now > seconds ? now - seconds : 0;
  }
  active.last = now;
  active.seconds += seconds;
  active.pages += 1;
  if (closed.size() >= 8) writeClosed();
}

void load() {
  if (loaded) return;
  loaded = true;
  std::string text;
  if (!Storage.exists(PATH) || !Storage.readFileToString("SPD", PATH, 64, text)) return;
  char* end = nullptr;
  totalSeconds = static_cast<uint32_t>(strtoul(text.c_str(), &end, 10));
  if (end) totalBytes = static_cast<uint32_t>(strtoul(end, nullptr, 10));
}
}  // namespace

void notePosition(const std::string& path, const uint32_t bytePosition) {
  load();
  const unsigned long now = millis();
  if (path == lastPath && bytePosition > lastPosition) {
    const uint32_t seconds = static_cast<uint32_t>((now - lastMs) / 1000);
    const uint32_t delta = bytePosition - lastPosition;
    // A page read forward in 2 s .. 5 min; skips, jumps and breaks are ignored.
    if (seconds >= 2 && seconds <= 300 && delta <= 40000) {
      totalSeconds += seconds;
      totalBytes += delta;
      logReading(path, seconds);
      // Halve old totals now and then so the speed follows recent reading.
      if (totalSeconds > 36000) {
        totalSeconds /= 2;
        totalBytes /= 2;
      }
      if (++pending >= 10) flushSpeed();
    }
  }
  lastPath = path;
  lastPosition = bytePosition;
  lastMs = now;
}

float bytesPerMinute() {
  load();
  if (totalSeconds < MIN_SECONDS || totalBytes == 0) return DEFAULT_BYTES_PER_MINUTE;
  return static_cast<float>(totalBytes) * 60.0f / static_cast<float>(totalSeconds);
}

void flush() {
  flushLog();
  flushSpeed();
}

void flushSpeed() {
  if (!loaded || pending == 0) return;
  pending = 0;
  char text[40];
  snprintf(text, sizeof(text), "%lu %lu\n", static_cast<unsigned long>(totalSeconds),
           static_cast<unsigned long>(totalBytes));
  Storage.ensureDirectoryExists("/.crosspoint");
  Storage.writeFile(PATH, String(text));
}
}  // namespace readingSpeed

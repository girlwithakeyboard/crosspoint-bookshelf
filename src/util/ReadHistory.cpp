#include "ReadHistory.h"

#include <HalClock.h>
#include <HalStorage.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <utility>
#include <vector>

namespace readHistory {
namespace {
constexpr const char* PATH = "/.crosspoint/finished.txt";

struct Entry {
  uint32_t day;
  std::string path;
};

std::vector<Entry> load() {
  std::vector<Entry> list;
  std::string text;
  if (!Storage.exists(PATH) || !Storage.readFileToString("READ", PATH, 64 * 1024, text)) return list;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    const size_t tab = text.find('\t', start);
    if (tab != std::string::npos && tab < end) {
      list.push_back(Entry{static_cast<uint32_t>(strtoul(text.c_str() + start, nullptr, 10)),
                           text.substr(tab + 1, end - tab - 1)});
    }
    start = end + 1;
  }
  return list;
}

void save(const std::vector<Entry>& list) {
  String text;
  for (const auto& e : list) {
    char day[16];
    snprintf(day, sizeof(day), "%lu\t", static_cast<unsigned long>(e.day));
    text += day;
    text += e.path.c_str();
    text += "\n";
  }
  Storage.ensureDirectoryExists("/.crosspoint");
  Storage.writeFile(PATH, text);
}

uint32_t today() {
  struct tm now {};
  if (!halClock.isAvailable() || !halClock.localTime(now) || now.tm_year < 120) return 0;
  return static_cast<uint32_t>((now.tm_year + 1900) * 10000 + (now.tm_mon + 1) * 100 + now.tm_mday);
}
}  // namespace

void recordFinish(const std::string& path) {
  auto list = load();
  const uint32_t day = today();
  for (const auto& e : list)
    if (e.path == path && e.day == day) return;
  list.push_back(Entry{day, path});
  save(list);
}

int finishCount(const std::string& path) {
  int n = 0;
  for (const auto& e : load()) n += e.path == path;
  return n;
}

int finishesBefore(const std::string& path, const uint32_t ymd) {
  int n = 0;
  for (const auto& e : load()) n += e.path == path && e.day < ymd;
  return n;
}

void renamePath(const std::string& from, const std::string& to) {
  auto list = load();
  bool changed = false;
  for (auto& e : list)
    if (e.path == from) {
      e.path = to;
      changed = true;
    }
  if (changed) save(list);
}

std::string ordinal(const int n) {
  const char* suffix = "th";
  if (n % 100 < 11 || n % 100 > 13) {
    if (n % 10 == 1) suffix = "st";
    if (n % 10 == 2) suffix = "nd";
    if (n % 10 == 3) suffix = "rd";
  }
  return std::to_string(n) + suffix;
}
}  // namespace readHistory

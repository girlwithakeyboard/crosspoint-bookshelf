#include "BookLists.h"

#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

void popUtf8(std::string& s) {
  while (!s.empty() && (static_cast<uint8_t>(s.back()) & 0xC0) == 0x80) s.pop_back();
  if (!s.empty()) s.pop_back();
}

void cutUtf8(std::string& s, const size_t bytes) {
  if (s.size() <= bytes) return;
  size_t n = bytes;
  while (n > 0 && (static_cast<uint8_t>(s[n]) & 0xC0) == 0x80) --n;
  s.resize(n);
}

namespace bookLists {
namespace {
constexpr size_t MAX_BYTES = 2 * 1024 * 1024;
constexpr const char* REREADING = "/.crosspoint/rereading.txt";
constexpr const char* OPENED = "/.crosspoint/opened.txt";

bool loadPaths(const char* file, std::vector<std::string>& out) {
  std::string text;
  if (!readWhole(file, text)) return false;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    if (end > start) out.push_back(text.substr(start, end - start));
    start = end + 1;
  }
  return true;
}
}  // namespace

bool readWhole(const char* path, std::string& out) {
  out.clear();
  if (!Storage.exists(path)) return true;
  {
    HalFile file;
    if (!Storage.openFileForRead("LIST", path, file)) return false;
    const size_t size = file.fileSize();
    file.close();
    if (size == 0) return true;
  }
  if (Storage.readFileToString("LIST", path, MAX_BYTES, out)) return true;
  LOG_ERR("LIST", "Cannot read %s; leaving it alone", path);
  out.clear();
  return false;
}

bool writeWhole(const char* path, const std::string& text) {
  Storage.ensureDirectoryExists("/.crosspoint");
  const std::string tmp = std::string(path) + ".tmp";
  HalFile file;
  if (!Storage.openFileForWrite("LIST", tmp, file)) return false;
  const bool ok = file.write(reinterpret_cast<const uint8_t*>(text.data()), text.size()) == text.size();
  file.close();
  if (ok && Storage.replaceFile(tmp.c_str(), path)) return true;
  LOG_ERR("LIST", "Cannot save %s", path);
  return false;
}

std::vector<std::string> loadRereading() {
  std::vector<std::string> list;
  loadPaths(REREADING, list);
  return list;
}

void setRereading(const std::string& path, const bool on) {
  std::vector<std::string> list;
  if (!loadPaths(REREADING, list)) return;
  const auto it = std::find(list.begin(), list.end(), path);
  if (on == (it != list.end())) return;
  if (on) {
    list.push_back(path);
  } else {
    list.erase(it);
  }
  std::string text;
  for (const auto& p : list) text += p + "\n";
  writeWhole(REREADING, text);
}

// Lines: "percent<TAB>started<TAB>path".
bool loadOpened(std::vector<Opened>& out, bool& existed) {
  out.clear();
  existed = Storage.exists(OPENED);
  std::vector<std::string> lines;
  if (!loadPaths(OPENED, lines)) return false;
  for (const auto& line : lines) {
    const size_t t1 = line.find('\t');
    const size_t t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
    if (t2 == std::string::npos || t2 + 1 >= line.size()) continue;
    out.push_back(Opened{line.substr(t2 + 1), std::clamp(atoi(line.c_str()), -1, 100), line[t1 + 1] == '1'});
  }
  return true;
}

void saveOpened(const std::vector<Opened>& list) {
  std::string text;
  size_t n = 0;
  for (const auto& e : list) {
    if (n++ >= MAX_OPENED) break;
    text += std::to_string(e.percent) + (e.started ? "\t1\t" : "\t0\t") + e.path + "\n";
  }
  writeWhole(OPENED, text);
}

void setOpenedPercent(const std::string& path, const int percent) {
  std::vector<Opened> list;
  bool existed = false;
  if (!loadOpened(list, existed) || !existed) return;
  const auto it = std::find_if(list.begin(), list.end(), [&](const Opened& e) { return e.path == path; });
  if (it != list.end()) {
    if (it->percent == percent) return;
    it->percent = percent;
  } else {
    list.insert(list.begin(), Opened{path, percent, true});
  }
  saveOpened(list);
}

void forgetOpened(const std::string& path) {
  std::vector<Opened> list;
  bool existed = false;
  if (!loadOpened(list, existed) || !existed) return;
  const auto it = std::find_if(list.begin(), list.end(), [&](const Opened& e) { return e.path == path; });
  if (it == list.end()) return;
  list.erase(it);
  saveOpened(list);
}

void bookMoved(const std::string& from, const std::string& to) {
  // Every list is lines of tab-separated fields with the book's path as one.
  static constexpr const char* FILES[] = {
      "/.crosspoint/favourites.txt", "/.crosspoint/read.txt",          "/.crosspoint/collections.txt",
      "/.crosspoint/finished.txt",   "/.crosspoint/book_versions.txt", "/.crosspoint/reading_log.txt",
      "/.crosspoint/book_text.txt",  REREADING,                       OPENED};
  for (const char* file : FILES) {
    std::string text;
    if (!readWhole(file, text) || text.empty()) continue;
    bool changed = false;
    size_t at = 0;
    while ((at = text.find(from, at)) != std::string::npos) {
      const size_t end = at + from.size();
      const bool starts = at == 0 || text[at - 1] == '\t' || text[at - 1] == '\n';
      const bool ends = end == text.size() || text[end] == '\t' || text[end] == '\n' || text[end] == '\r';
      if (!starts || !ends) {
        at = end;
        continue;
      }
      text.replace(at, from.size(), to);
      at += to.size();
      changed = true;
    }
    if (changed) writeWhole(file, text);
  }
}
}  // namespace bookLists

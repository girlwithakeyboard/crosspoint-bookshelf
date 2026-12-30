#include "BookProgress.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Xtc.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
uint32_t readLe32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
}  // namespace

namespace {
// Progress memo: a book's percentage and position, keyed by its cache folder
// (which changes when the file does) and checked against the saved
// progress.bin bytes. A hit skips loading the book's metadata (book.bin), the
// slow part of showing a percentage; any page turn changes the bytes and the
// book is worked out again. Kept in RAM and in one small file on the card so
// it lasts across sleep.
constexpr const char* MEMO_FILE = "/.crosspoint/progress_memo.txt";
constexpr size_t MEMO_MAX = 300;
struct MemoEntry {
  std::string cachePath;
  std::string bytes;  // progress.bin as hex
  int percent = -1;
  bool started = false;
  bool hasPosition = false;
  BookPosition position;
};
std::vector<MemoEntry>& memo() {
  static std::vector<MemoEntry> entries;
  return entries;
}
bool memoLoaded = false;
bool memoDirty = false;

std::string toHex(const uint8_t* data, int n) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  out.reserve(n * 2);
  for (int i = 0; i < n; ++i) {
    out += digits[data[i] >> 4];
    out += digits[data[i] & 15];
  }
  return out;
}

void loadMemo() {
  if (memoLoaded) return;
  memoLoaded = true;
  std::string text;
  if (!Storage.exists(MEMO_FILE) || !Storage.readFileToString("MEMO", MEMO_FILE, 96 * 1024, text)) return;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(start, end - start);
    start = end + 1;
    std::vector<std::string> f;
    size_t a = 0;
    while (true) {
      const size_t t = line.find('\t', a);
      f.push_back(line.substr(a, t == std::string::npos ? std::string::npos : t - a));
      if (t == std::string::npos) break;
      a = t + 1;
    }
    if (f.size() != 9) continue;
    MemoEntry e;
    e.cachePath = f[0];
    e.bytes = f[1];
    e.percent = atoi(f[2].c_str());
    e.started = f[3] == "1";
    e.position.bookSize = strtof(f[4].c_str(), nullptr);
    e.position.bookRead = strtof(f[5].c_str(), nullptr);
    e.position.chapterSize = strtof(f[6].c_str(), nullptr);
    e.position.chapterRead = strtof(f[7].c_str(), nullptr);
    e.hasPosition = f[8] == "1";
    memo().push_back(std::move(e));
  }
}

MemoEntry* findMemo(const std::string& cachePath) {
  loadMemo();
  for (auto& e : memo())
    if (e.cachePath == cachePath) return &e;
  return nullptr;
}

void storeMemo(MemoEntry e) {
  loadMemo();
  auto& m = memo();
  m.erase(std::remove_if(m.begin(), m.end(), [&](const MemoEntry& x) { return x.cachePath == e.cachePath; }),
          m.end());
  m.push_back(std::move(e));  // newest last; the oldest go first when full
  if (m.size() > MEMO_MAX) m.erase(m.begin(), m.begin() + (m.size() - MEMO_MAX));
  memoDirty = true;
}

// Works out a reflowable book's percentage and position with one metadata
// load, or answers from the memo when the saved position hasn't changed.
const MemoEntry* epubProgress(const std::string& path) {
  auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
  if (!epub) {
    LOG_ERR("HOME", "OOM: progress metadata");
    return nullptr;
  }
  uint8_t data[10]{};
  HalFile file;
  if (!Storage.openFileForRead("HOME", epub->getCachePath() + "/progress.bin", file)) return nullptr;
  const int size = file.read(data, sizeof(data));
  file.close();
  if (size != 4 && size != 6 && size != 10) return nullptr;
  const std::string bytes = toHex(data, size);
  if (const MemoEntry* hit = findMemo(epub->getCachePath()); hit && hit->bytes == bytes) return hit;

  if (!epub->load(false, true)) return nullptr;
  const int count = epub->getSpineItemsCount();
  const int spine = data[0] | (data[1] << 8);
  const int page = data[2] | (data[3] << 8);
  const int total = size >= 6 ? data[4] | (data[5] << 8) : 0;
  if (count <= 0 || epub->getBookSize() == 0) return nullptr;
  MemoEntry e;
  e.cachePath = epub->getCachePath();
  e.bytes = bytes;
  e.started = true;
  const float fraction = total > 0 && page != UINT16_MAX ? std::clamp(float(page) / total, 0.0f, 1.0f) : 0;
  if (spine >= count) {
    e.percent = 100;
  } else {
    // Still on the first page it opened at: opened by accident, not started.
    if (page == 0 && spine == epub->getSpineIndexForTextReference()) e.started = false;
    e.percent = std::clamp(static_cast<int>(epub->calculateProgress(spine, fraction) * 100 + 0.5f), 0, 100);
  }
  if (spine <= count) {
    e.hasPosition = true;
    e.position.bookSize = static_cast<float>(epub->getBookSize());
    if (spine == count) {
      e.position.bookRead = e.position.bookSize;
    } else {
      e.position.bookRead = epub->calculateProgress(spine, fraction) * e.position.bookSize;
      const float before = spine >= 1 ? static_cast<float>(epub->getCumulativeSpineItemSize(spine - 1)) : 0.0f;
      e.position.chapterSize = static_cast<float>(epub->getCumulativeSpineItemSize(spine)) - before;
      e.position.chapterRead = fraction * e.position.chapterSize;
    }
  }
  storeMemo(std::move(e));
  return &memo().back();
}
}  // namespace

void flushBookProgressMemo() {
  if (!memoDirty) return;
  std::string out;
  out.reserve(memo().size() * 120);
  char num[160];
  for (const auto& e : memo()) {
    snprintf(num, sizeof(num), "\t%d\t%d\t%.0f\t%.0f\t%.0f\t%.0f\t%d\n", e.percent, e.started ? 1 : 0,
             e.position.bookSize, e.position.bookRead, e.position.chapterSize, e.position.chapterRead,
             e.hasPosition ? 1 : 0);
    out += e.cachePath;
    out += '\t';
    out += e.bytes;
    out += num;
  }
  const std::string tmp = std::string(MEMO_FILE) + ".tmp";
  HalFile file;
  if (!Storage.openFileForWrite("MEMO", tmp, file)) return;
  const bool ok = file.write(reinterpret_cast<const uint8_t*>(out.data()), out.size()) == out.size();
  file.close();
  if (ok && Storage.replaceFile(tmp.c_str(), MEMO_FILE)) memoDirty = false;
}

int loadBookProgress(const std::string& path, bool* started) {
  if (started) *started = false;
  uint8_t data[10]{};
  if (FsHelpers::hasReflowableBookExtension(path)) {
    const MemoEntry* e = epubProgress(path);
    if (!e) return -1;
    if (started) *started = e->started;
    return e->percent;
  }
  if (FsHelpers::hasXtcExtension(path)) {
    auto xtc = makeUniqueNoThrow<Xtc>(path, "/.crosspoint");
    if (!xtc) {
      LOG_ERR("HOME", "OOM: XTC progress metadata");
      return -1;
    }
    HalFile file;
    if (!Storage.openFileForRead("HOME", xtc->getCachePath() + "/progress.bin", file) || file.read(data, 4) != 4)
      return -1;
    file.close();
    if (!xtc->load()) return -1;
    const uint32_t page = readLe32(data);
    if (xtc->getPageCount() == 0) return -1;
    if (started) *started = page > 0;
    if (page >= xtc->getPageCount()) return 100;
    return xtc->calculateProgress(page);
  }
  return -1;
}

bool loadBookPosition(const std::string& path, BookPosition& out) {
  if (!FsHelpers::hasReflowableBookExtension(path)) return false;
  const MemoEntry* e = epubProgress(path);
  if (!e || !e->hasPosition) return false;
  out = e->position;
  return true;
}

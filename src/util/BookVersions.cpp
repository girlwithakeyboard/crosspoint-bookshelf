#include "BookVersions.h"

#include <Epub.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "BookLists.h"
#include "RecentBooksStore.h"
#include "components/BookshelfHomeUi.h"

namespace bookVersions {
namespace {
constexpr const char* PATH = "/.crosspoint/book_versions.txt";

struct Entry {
  std::string path;
  std::string cache;
  int spineCount = 0;
  bool finished = false;
  bool newChapters = false;
};

std::vector<std::string> splitTabs(const std::string& line) {
  std::vector<std::string> parts;
  size_t start = 0;
  while (true) {
    const size_t tab = line.find('\t', start);
    parts.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
    if (tab == std::string::npos) break;
    start = tab + 1;
  }
  return parts;
}

bool readable = true;  // false: the list exists but could not be read, so it is not saved over

std::vector<Entry> load() {
  std::vector<Entry> list;
  std::string text;
  readable = bookLists::readWhole(PATH, text);
  if (!readable) return list;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    const auto parts = splitTabs(text.substr(start, end - start));
    start = end + 1;
    if (parts.size() < 5) continue;
    list.push_back(Entry{parts[0], parts[1], atoi(parts[2].c_str()), parts[3] == "1", parts[4] == "1"});
  }
  return list;
}

void save(const std::vector<Entry>& list) {
  if (!readable) return;
  std::string text;
  for (const auto& e : list) {
    char nums[32];
    snprintf(nums, sizeof(nums), "\t%d\t%d\t%d\n", e.spineCount, e.finished ? 1 : 0, e.newChapters ? 1 : 0);
    text += e.path.c_str();
    text += "\t";
    text += e.cache.c_str();
    text += nums;
  }
  bookLists::writeWhole(PATH, text);
}

// The size part of a cache folder name: ".../epub_<hash>_<size>_<mtime>".
std::string sizeOf(const std::string& cache) {
  const size_t last = cache.rfind('_');
  if (last == std::string::npos || last == 0) return {};
  const size_t prev = cache.rfind('_', last - 1);
  if (prev == std::string::npos) return {};
  return cache.substr(prev + 1, last - prev - 1);
}

std::vector<std::string> readSpine(const std::string& cache) {
  std::vector<std::string> hrefs;
  std::string text;
  const std::string file = cache + "/spine.txt";
  if (!Storage.exists(file.c_str()) || !Storage.readFileToString("VER", file.c_str(), 256 * 1024, text)) return hrefs;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    if (end > start) hrefs.push_back(text.substr(start, end - start));
    start = end + 1;
  }
  return hrefs;
}

bool writeBytes(const std::string& file, const uint8_t* data, size_t len) {
  HalFile out;
  if (!Storage.openFileForWrite("VER", file, out)) return false;
  out.write(data, len);
  out.close();
  return true;
}
}  // namespace

void noteClosed(const Epub& epub, const bool finished) {
  const int count = epub.getSpineItemsCount();
  if (count <= 0) return;
  // The chapter files of this version, for comparing with a later one.
  const std::string spineFile = epub.getCachePath() + "/spine.txt";
  if (!Storage.exists(spineFile.c_str())) {
    String text;
    for (int i = 0; i < count; ++i) {
      text += epub.getSpineItem(i).href.c_str();
      text += "\n";
    }
    Storage.writeFile(spineFile.c_str(), text);
  }
  auto list = load();
  auto it = std::find_if(list.begin(), list.end(), [&](const Entry& e) { return e.path == epub.getPath(); });
  if (it == list.end()) {
    list.push_back(Entry{epub.getPath()});
    it = list.end() - 1;
  }
  it->cache = epub.getCachePath();
  it->spineCount = count;
  it->finished = finished;
  it->newChapters = false;
  save(list);
}

std::vector<std::string> carryOver() {
  std::vector<std::string> grown;
  auto list = load();
  bool changed = false;
  for (auto& e : list) {
    if (e.newChapters || !Storage.exists(e.path.c_str())) continue;
    const std::string cache = Epub::makeCachePath(e.path, "/.crosspoint", e.path);
    if (cache == e.cache) continue;
    const std::string newProgress = cache + "/progress.bin";
    if (Storage.exists(newProgress.c_str())) {
      // Already read in this version; it is the one to remember from now on.
      e.cache = cache;
      changed = true;
      continue;
    }
    uint8_t data[10]{};
    int size = 0;
    HalFile in;
    if (Storage.openFileForRead("VER", e.cache + "/progress.bin", in)) {
      size = in.read(data, sizeof(data));
      in.close();
    }
    const bool sameContent = sizeOf(cache) == sizeOf(e.cache);
    if (sameContent) {
      // Copied onto the card again unchanged: the whole cache (place, layout,
      // covers) moves over to the new name.
      if (!Storage.exists(cache.c_str()) && Storage.rename(e.cache.c_str(), cache.c_str())) {
        RECENT_BOOKS.updatePath(e.path, e.path, e.cache, cache);
      } else if (size == 4 || size == 6 || size == 10) {
        Storage.mkdir(cache.c_str());
        writeBytes(newProgress, data, static_cast<size_t>(size));
      }
      e.cache = cache;
      changed = true;
      LOG_INF("VER", "Same book copied again, place kept: %s", e.path.c_str());
      continue;
    }
    const auto readList = BookshelfHomeUi::loadReadList();
    if (e.finished || std::find(readList.begin(), readList.end(), e.path) != readList.end()) {
      // Only one that gained chapters is news. A finished book copied over again
      // (a new cover or tags from calibre) keeps its tick and its place.
      auto copy = makeUniqueNoThrow<Epub>(e.path, "/.crosspoint");
      if (!copy || !copy->load(true, true)) continue;  // unreadable now: look again next time
      if (copy->getSpineItemsCount() <= e.spineCount) {
        if (size >= 4) {
          // The end stays the end, also when the copy has fewer files.
          const int count = copy->getSpineItemsCount();
          if ((data[0] | (data[1] << 8)) >= e.spineCount) {
            data[0] = static_cast<uint8_t>(count & 0xFF);
            data[1] = static_cast<uint8_t>(count >> 8);
          }
          copy->setupCacheDir();
          writeBytes(newProgress, data, 4);
        }
        e.cache = cache;
        e.spineCount = copy->getSpineItemsCount();
        changed = true;
        continue;
      }
      copy.reset();
      // A finished fic that grew: back to Now Reading, opening at what is new.
      e.newChapters = true;
      changed = true;
      grown.push_back(e.path);
      BookshelfHomeUi::setRead(e.path, false);
      // Keep the title and author the recents list already has for it.
      std::string title, author;
      for (const auto& r : RECENT_BOOKS.getBooks())
        if (r.path == e.path) {
          title = r.title;
          author = r.author;
        }
      if (title.empty()) {
        auto epub = makeUniqueNoThrow<Epub>(e.path, "/.crosspoint");
        if (epub && epub->load(true, true)) {
          title = epub->getTitle();
          author = epub->getAuthor();
        }
      }
      if (title.empty()) {
        title = e.path.substr(e.path.find_last_of('/') + 1);
        const size_t dot = title.find_last_of('.');
        if (dot != std::string::npos) title.resize(dot);
      }
      RECENT_BOOKS.addBook(e.path, title, author, "");
      LOG_INF("VER", "New chapters: %s", e.path.c_str());
      continue;
    }
    // Updated while still being read: keep the chapter and page.
    if (size >= 4) {
      Storage.mkdir(cache.c_str());
      writeBytes(newProgress, data, 4);
      // Index the new copy now so Home can show how far through it is.
      auto epub = makeUniqueNoThrow<Epub>(e.path, "/.crosspoint");
      if (epub) epub->load(true, true);
    }
    e.cache = cache;
    changed = true;
  }
  if (changed) save(list);
  return grown;
}

std::vector<std::string> knownPaths() {
  std::vector<std::string> paths;
  for (const auto& e : load()) paths.push_back(e.path);
  return paths;
}

bool hasNewChapters(const std::string& path) {
  for (const auto& e : load())
    if (e.path == path) return e.newChapters;
  return false;
}

bool takeNewChapters(const Epub& epub, int& firstSpine, int& count) {
  auto list = load();
  auto it = std::find_if(list.begin(), list.end(), [&](const Entry& e) { return e.path == epub.getPath(); });
  if (it == list.end() || !it->newChapters) return false;
  const int total = epub.getSpineItemsCount();
  const auto old = readSpine(it->cache);
  int overlap = 0;
  firstSpine = -1;
  count = 0;
  int lastToc = -2;
  for (int i = 0; i < total; ++i) {
    const auto item = epub.getSpineItem(i);
    if (std::find(old.begin(), old.end(), item.href) != old.end()) {
      ++overlap;
    } else {
      if (firstSpine < 0) firstSpine = i;
      // A chapter split over several files is still one chapter.
      if (item.tocIndex < 0 || item.tocIndex != lastToc) ++count;
      lastToc = item.tocIndex;
    }
  }
  if (old.empty() || overlap * 2 < static_cast<int>(old.size())) {
    // The files were renamed: count from where the old version ended.
    firstSpine = std::min(it->spineCount, std::max(0, total - 1));
    count = std::max(0, total - it->spineCount);
  }
  if (firstSpine < 0) firstSpine = std::min(it->spineCount, std::max(0, total - 1));
  it->newChapters = false;
  it->cache = epub.getCachePath();
  it->spineCount = total;
  it->finished = false;
  save(list);
  return true;
}
}  // namespace bookVersions

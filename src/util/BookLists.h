#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The bookshelf's small text lists on the card. A list that exists but cannot
// be read is never treated as empty: callers get `false` and must not save over
// it. Saves go through a temporary file, so a power cut keeps the old list.
namespace bookLists {
bool readWhole(const char* path, std::string& out);  // true for a missing or empty file
bool writeWhole(const char* path, const std::string& text);

// Books being read again after finishing: back on the Now Reading card while
// they keep their finished tick.
std::vector<std::string> loadRereading();
void setRereading(const std::string& path, bool on);

// Every book opened, newest first, with the percentage last seen. The recent
// books store only remembers ten.
struct Opened {
  std::string path;
  int percent = -1;
  bool started = false;
};
constexpr size_t MAX_OPENED = 500;
bool loadOpened(std::vector<Opened>& out, bool& existed);
void saveOpened(const std::vector<Opened>& list);
void setOpenedPercent(const std::string& path, int percent);
void forgetOpened(const std::string& path);

// A book was moved or renamed: every list follows it.
void bookMoved(const std::string& from, const std::string& to);
}  // namespace bookLists

// Removes the last whole UTF-8 character.
void popUtf8(std::string& s);
// Cuts to at most `bytes` without splitting a character.
void cutUtf8(std::string& s, size_t bytes);

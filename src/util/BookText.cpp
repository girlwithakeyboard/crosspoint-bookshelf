#include "BookText.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "BookLists.h"

namespace bookText {
namespace {
constexpr const char* PATH = "/.crosspoint/book_text.txt";

// The book's line in the list: start and length with its newline; npos if none.
size_t findLine(const std::string& text, const std::string& path, size_t& length) {
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    if (text.compare(start, path.size(), path) == 0 && start + path.size() < end && text[start + path.size()] == '\t') {
      length = std::min(end + 1, text.size()) - start;
      return start;
    }
    start = end + 1;
  }
  return std::string::npos;
}
}  // namespace

bool load(const std::string& path, CrossPointSettings::TextStyle& style) {
  std::string text;
  size_t length = 0;
  if (!bookLists::readWhole(PATH, text)) return false;
  const size_t start = findLine(text, path, length);
  if (start == std::string::npos) return false;
  std::string line = text.substr(start, length);
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
  const size_t family = path.size() + 1;
  const size_t values = line.find('\t', family);
  if (values == std::string::npos) return false;
  snprintf(style.family, sizeof(style.family), "%s", line.substr(family, values - family).c_str());
  // A setting this line doesn't know (added in a later version) stays as it is.
  size_t at = values + 1;
  while (at < line.size()) {
    size_t end = line.find(',', at);
    if (end == std::string::npos) end = line.size();
    const size_t eq = line.find('=', at);
    if (eq != std::string::npos && eq < end) {
      const std::string key = line.substr(at, eq - at);
      const int value = atoi(line.c_str() + eq + 1);
      for (size_t i = 0; i < CrossPointSettings::TEXT_STYLE_COUNT; ++i)
        if (key == CrossPointSettings::textStyleKey(i) && value >= 0 && value <= 255)
          style.values[i] = static_cast<uint8_t>(value);
    }
    at = end + 1;
  }
  return true;
}

bool save(const std::string& path, const CrossPointSettings::TextStyle& style) {
  std::string text;
  if (!bookLists::readWhole(PATH, text)) return false;
  std::string line = path + "\t" + style.family + "\t";
  for (size_t i = 0; i < CrossPointSettings::TEXT_STYLE_COUNT; ++i) {
    if (i) line += ",";
    line += std::string(CrossPointSettings::textStyleKey(i)) + "=" + std::to_string(style.values[i]);
  }
  line += "\n";
  size_t length = 0;
  const size_t start = findLine(text, path, length);
  if (start == std::string::npos) {
    if (!text.empty() && text.back() != '\n') text += "\n";
    text += line;
  } else {
    if (text.compare(start, length, line) == 0) return true;
    text.replace(start, length, line);
  }
  return bookLists::writeWhole(PATH, text);
}

bool remove(const std::string& path) {
  std::string text;
  if (!bookLists::readWhole(PATH, text)) return false;
  size_t length = 0;
  const size_t start = findLine(text, path, length);
  if (start == std::string::npos) return true;
  text.erase(start, length);
  return bookLists::writeWhole(PATH, text);
}
}  // namespace bookText

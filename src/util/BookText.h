#pragma once

#include <string>

#include "CrossPointSettings.h"

// Books with their own text settings (font, size, spacing, margins ...), kept in
// /.crosspoint/book_text.txt as "path<TAB>font family<TAB>key=value,key=value".
namespace bookText {
bool load(const std::string& path, CrossPointSettings::TextStyle& style);  // false: none
bool save(const std::string& path, const CrossPointSettings::TextStyle& style);
bool remove(const std::string& path);
}  // namespace bookText

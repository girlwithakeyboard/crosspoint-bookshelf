#pragma once

#include <cstdint>
#include <string>

// Every time a book is finished, kept in /.crosspoint/finished.txt as
// "YYYYMMDD<TAB>path" lines (YYYYMMDD is 0 when the clock was not set).
// Re-reads are books finished more than once.
namespace readHistory {
// Records a finish today. A second finish of the same book on the same day is
// the same read (reaching the end, then tapping Mark as read).
void recordFinish(const std::string& path);
// Times the book has been finished.
int finishCount(const std::string& path);
// Times the book was finished before the given day (YYYYMMDD).
int finishesBefore(const std::string& path, uint32_t ymd);
// Keeps the history with the book when its file moves.
void renamePath(const std::string& from, const std::string& to);
// "2nd", "3rd", "11th" and so on.
std::string ordinal(int n);
}  // namespace readHistory

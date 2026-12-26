#pragma once

#include <cstdint>
#include <string>

// How fast the reader moves through books, measured from page turns and kept
// in /.crosspoint/reading_speed.txt. Speeds are in book bytes per minute, the
// unit Epub::calculateProgress() measures position in.
namespace readingSpeed {
// The reader reports each saved position; gaps that look like reading count.
void notePosition(const std::string& path, uint32_t bytePosition);
// Measured speed, or a typical one until enough reading has been timed.
float bytesPerMinute();
// Write pending measurements.
void flush();

// Reading log for the calendar: one line per reading session, appended to
// /.crosspoint/reading_log.txt as
// "YYYYMMDD<TAB>seconds<TAB>path<TAB>startSecondOfDay<TAB>pages".
// The last two fields are missing from older lines.
constexpr const char* LOG_PATH = "/.crosspoint/reading_log.txt";
}  // namespace readingSpeed

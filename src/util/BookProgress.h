#pragma once

#include <string>

// Saved reading percentage, or -1 when unavailable. Never builds reading caches.
// When started is given it is set false for a book that was opened but never
// paged past where it first opened (an accidental open), true otherwise.
int loadBookProgress(const std::string& path, bool* started = nullptr);

// Where the saved position sits in a reflowable book, in book bytes (the unit
// of Epub::calculateProgress): the whole book and the current chapter.
struct BookPosition {
  float bookSize = 0;
  float bookRead = 0;
  float chapterSize = 0;
  float chapterRead = 0;
};
bool loadBookPosition(const std::string& path, BookPosition& out);

// Writes the progress memo to the card if it changed. Call when a screen that
// reads many percentages has finished (Home after loading its shelves).
void flushBookProgressMemo();

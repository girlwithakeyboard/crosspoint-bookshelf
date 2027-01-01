#pragma once

#include <string>
#include <vector>

class Epub;

// Keeps a book's place when its file is replaced on the card, such as a fic
// downloaded again with new chapters. The cache folder of a book is named by
// its size and modified time, so a new copy starts a new folder; this carries
// the reading position over, and for a finished fic that grew, points the
// reader at the first new chapter.
//
// /.crosspoint/book_versions.txt: "path<TAB>cachePath<TAB>spineCount<TAB>
// finished<TAB>newChapters" lines. Each cache folder also gets spine.txt, the
// book's chapter files in order, so a later version can be compared with it.
namespace bookVersions {
// The reader closed the book: remember this version and where it stood.
void noteClosed(const Epub& epub, bool finished);
// Home calls this before choosing Now Reading. Moves positions over to books
// whose file changed; returns the paths of finished books that gained chapters.
std::vector<std::string> carryOver();
// True while a book that gained chapters has not been opened since.
// Every book closed since versions were first noted, oldest first.
std::vector<std::string> knownPaths();
bool hasNewChapters(const std::string& path);
// The reader opened the book: when it gained chapters, the first new chapter
// (spine index) and how many there are. Clears the mark. False otherwise.
bool takeNewChapters(const Epub& epub, int& firstSpine, int& count);
}  // namespace bookVersions

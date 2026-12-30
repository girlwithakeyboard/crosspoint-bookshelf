#pragma once

// Bookshelf's own changelog, newest first, shown by WhatsNewActivity. English
// only, like the release notes it mirrors. Add a block for every release.
struct ChangelogEntry {
  const char* version;  // set on the first line of each release, else nullptr
  const char* title;
  const char* detail;
};

inline constexpr ChangelogEntry kBookshelfChangelog[] = {
    {"1.7.1", "Footer fixes", "Stays on screen, keeps your page."},
    {nullptr, "Footer setting", "Pick your footer in Settings, Reader."},
    {"1.7", "What's New", "Find it again in Settings, System."},
    {nullptr, "Header and footer", "Choose them in Settings, Reader."},
    {nullptr, "Custom footer", "Tap the bottom middle to switch to it."},
    {nullptr, "Decorations", "Lines, sparkles, separators, progress bar."},
    {nullptr, "Snappier Home", "Remembers progress and descriptions."},
    {"1.6", "Your own collections", "Hold a book and choose Add to collection."},
    {nullptr, "Select several", "Add a few books to a collection at once."},
    {nullptr, "Series as collections", "Books in a series group together."},
    {nullptr, "Home screen text", "Choose the font and size."},
    {nullptr, "Ruled lines", "Dotted or solid lines under the text."},
    {nullptr, "Footer toggle", "Keep your own status bar instead."},
    {nullptr, "Shuffle sleep screen", "Random custom or transparent images."},
    {nullptr, "BOOX Picco", "Bookshelf runs on it now (beta)."},
};

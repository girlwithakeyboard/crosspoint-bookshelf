#pragma once

#include <BoardConfig.h>

// Bookshelf's own changelog, newest first, shown by WhatsNewActivity. English
// only, like the release notes it mirrors. Add a block for every release.
struct ChangelogEntry {
  const char* version;  // set on the first line of each release, else nullptr
  const char* title;
  const char* detail;
};

inline constexpr ChangelogEntry kBookshelfChangelog[] = {
    {"1.8", "Fonts per book", "Tap T, then turn on Just this book."},
#if FREEINK_CAP_FRONTLIGHT
    {nullptr, "Light swipes", "Slide up or down the page edges."},
#endif
#if FREEINK_CAP_TOUCH
    {nullptr, "Tap zones", "Choose what tapping the page does."},
#endif
#if FREEINK_DEVICE_EEGO_A4 || FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC  // EpubReaderActivity::PRERENDER_BUILT
    {nullptr, "Faster page turns", "The next page is ready sooner."},
#endif
    {nullptr, "Emojis as text", "Missing emojis show as :) and <3."},
    {nullptr, "Stacked calendar", "See every book you read in a day."},
    {nullptr, "Read again", "On the end screen and in the book menu."},
    {nullptr, "Safer lists", "Long finished and favourite lists are kept."},
    {nullptr, "Easier updates", "Wi-Fi updates try again by themselves."},
    {nullptr, "Lots of bug fixes", "Missing dashes, collections, tabs, titles."},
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

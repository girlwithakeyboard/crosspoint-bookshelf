#include "BookshelfVersion.h"
#include "activities/settings/WhatsNewActivity.h"
#include "HomeActivity.h"

#include <Bitmap.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Memory.h>
#include <Txt.h>
#include <Utf8.h>
#include <Xtc.h>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#if !defined(SIMULATOR)
#include <esp_heap_caps.h>
#endif
#include <cstring>
#include <vector>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "RecentBooksStore.h"
#include "util/BookVersions.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/BookLists.h"
#include "util/BookProgress.h"
#include <HalClock.h>
#include "activities/settings/OtaUpdateActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "network/UpdateNotice.h"

int HomeActivity::getMenuItemCount() const {
  int count = 4;  // File Browser, Library, File transfer, Settings
  if (!recentBooks.empty()) {
    count += recentBooks.size();
  }
  if (slotItem() != HomeMenuItem::NONE) {
    count++;
  }
  return count;
}

void HomeActivity::loadRecentBooks(int maxBooks) {
  recentBooks.clear();
  const auto& books = RECENT_BOOKS.getBooks();
  recentBooks.reserve(coverGridUi ? maxBooks : std::min(static_cast<int>(books.size()), maxBooks));

  for (const RecentBook& book : books) {
    // Limit to maximum number of recent books
    if (recentBooks.size() >= maxBooks) {
      break;
    }

    // Skip if file no longer exists
    if (RecentBooksStore::isMissing(book)) {
      continue;
    }

    recentBooks.push_back(book);
  }
}

void HomeActivity::fillCoverGridFromLibrary() {
  if (recentBooks.size() >= CoverGridHomeUi::MAX_BOOKS) return;
  // Keep the index and record together off the task stack; reuse for every row.
  struct LibraryReader {
    library::LibraryIndexFile index;
    library::ClixRecord record;
  };
  auto reader = makeUniqueNoThrow<LibraryReader>();
  if (!reader) {
    LOG_ERR("HOME", "OOM: library index");
    return;
  }
  auto& index = reader->index;
  auto& record = reader->record;
  if (library::isLibraryIndexDirty() || !index.open(library::libraryIndexPath())) {
    index.close();
    GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
    library::BuildStats stats;
    if (!library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0) ||
        !index.open(library::libraryIndexPath())) {
      LOG_ERR("HOME", "Cannot populate cover grid from library");
      return;
    }
  }
  for (uint16_t row = 0; row < index.bookCount() && recentBooks.size() < CoverGridHomeUi::MAX_BOOKS; ++row) {
    RecentBook book;
    if (!index.readRecord(index.ordinalForRow(library::SortOrder::RecentDesc, row), record) ||
        !index.readPath(record, book.path))
      continue;
    if (std::any_of(recentBooks.begin(), recentBooks.end(),
                    [&](const RecentBook& existing) { return existing.path == book.path; }) ||
        RecentBooksStore::isMissing(book))
      continue;
    if (!index.readTitle(record, book.title) && !index.readName(record, book.title)) continue;
    index.readAuthor(record, book.author);
    if (index.ioFailed()) break;
    recentBooks.push_back(std::move(book));
  }
}

// Books whose cover could not be made this boot; not tried again on every
// return to Home.
static std::vector<std::string> gridCoverFailures;

static bool gridCoverFailed(const std::string& path) {
  return std::find(gridCoverFailures.begin(), gridCoverFailures.end(), path) != gridCoverFailures.end();
}

void HomeActivity::resolveGridCoverPaths() {
  for (auto& book : recentBooks) {
    if (gridCoverFailed(book.path)) {
      book.coverBmpPath.clear();
      continue;
    }
    if (!book.coverBmpPath.empty()) continue;
    // Constructors only derive cache paths; no metadata parsing or image generation.
    // Keep these large objects off the task stack and release each before the next book.
    if (FsHelpers::hasReflowableBookExtension(book.path)) {
      auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
      if (!epub) {
        LOG_ERR("HOME", "OOM: EPUB thumbnail path");
        continue;
      }
      book.coverBmpPath = epub->getThumbBmpPath();
    } else if (FsHelpers::hasXtcExtension(book.path)) {
      auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
      if (!xtc) {
        LOG_ERR("HOME", "OOM: XTC thumbnail path");
        continue;
      }
      book.coverBmpPath = xtc->getThumbBmpPath();
    }
  }
}

void HomeActivity::loadGridCover(RecentBook& book, int height, bool& showingLoading, Rect& popupRect) {
  if (gridCoverFailed(book.path)) {
    book.coverBmpPath.clear();
    return;
  }
  if (!book.coverBmpPath.empty() && Storage.exists(UITheme::getCoverThumbPath(book.coverBmpPath, height).c_str()))
    return;

  const auto showLoadingOnce = [&] {
    if (showingLoading) return;
    showingLoading = true;
    popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
    GUI.fillPopupProgress(renderer, popupRect, 0);
  };

  // Only one parser lives at a time; EPUB/XTC objects exceed the stack budget.
  if (FsHelpers::hasReflowableBookExtension(book.path)) {
    auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
    if (!epub) {
      LOG_ERR("HOME", "OOM: cover EPUB");
      return;
    }
    book.coverBmpPath = epub->getThumbBmpPath();
    const auto thumbPath = epub->getThumbBmpPath(height);
    if (Storage.exists(thumbPath.c_str())) return;

    const bool isTextBook = Txt::isTxtOrMd(book.path);
    const auto companionCover = isTextBook ? Txt::findCompanionCoverImage(book.path) : std::string();
    if (isTextBook && companionCover.empty()) {
      gridCoverFailures.push_back(book.path);
      book.coverBmpPath.clear();
      return;
    }

    showLoadingOnce();
    if (isTextBook) {
      epub->setupCacheDir();
      if (Txt::convertCoverImageToBmp(companionCover, thumbPath, height)) return;
    } else if (epub->generateThumbBmpFromSource(height)) {
      return;
    }
  } else if (FsHelpers::hasXtcExtension(book.path)) {
    auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
    if (!xtc) {
      LOG_ERR("HOME", "OOM: cover XTC");
      return;
    }
    book.coverBmpPath = xtc->getThumbBmpPath();
    if (Storage.exists(xtc->getThumbBmpPath(height).c_str())) return;
    if (xtc->load()) {
      showLoadingOnce();
      if (xtc->generateThumbBmp(height)) return;
    }
  }
  gridCoverFailures.push_back(book.path);
  book.coverBmpPath.clear();
}

bool HomeActivity::loadRecentCovers(int coverHeight) {
  recentsLoading = true;
  bool gridChanged = false;
  bool showingLoading = false;
  Rect popupRect;

  int progress = 0;
  for (RecentBook& book : recentBooks) {
    // The cover grid shares one slot size; generating at any other height
    // would rescale the dithered thumb at draw time and alias badly.
    const int thumbHeight = coverGridUi ? coverGridUi->thumbHeightFor() : coverHeight;
    if (coverGridUi) {
      const bool hadPath = !book.coverBmpPath.empty();
      loadGridCover(book, thumbHeight, showingLoading, popupRect);
      gridChanged = gridChanged || showingLoading || hadPath != !book.coverBmpPath.empty();
      ++progress;
      if (showingLoading) GUI.fillPopupProgress(renderer, popupRect, progress * 100 / recentBooks.size());
      continue;
    }
    if (!book.coverBmpPath.empty()) {
      std::string coverPath = UITheme::getCoverThumbPath(book.coverBmpPath, thumbHeight);
      if (!Storage.exists(coverPath.c_str())) {
        // If epub/txt/md, try to load the metadata for title/author and cover
        if (FsHelpers::hasReflowableBookExtension(book.path)) {
          Epub epub(book.path, "/.crosspoint");
          // Skip loading css since we only need metadata here
          const bool cacheLoaded = epub.load(false, true);

          // Try to generate thumbnail image for Continue Reading card
          if (!showingLoading) {
            showingLoading = true;
            popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
          }
          GUI.fillPopupProgress(renderer, popupRect, 10 + progress * (90 / recentBooks.size()));
          // Without a book cache (e.g. after "Delete Book Cache") there is no cached metadata,
          // so read the cover location straight from the EPUB.
          bool success =
              cacheLoaded ? epub.generateThumbBmp(thumbHeight) : epub.generateThumbBmpFromSource(thumbHeight);
          if (!success) {
            RECENT_BOOKS.updateBook(book.path, book.title, book.author, "");
            book.coverBmpPath = "";
          }
          coverRendered = false;
          requestUpdate();
        } else if (FsHelpers::hasXtcExtension(book.path)) {
          // Handle XTC file
          Xtc xtc(book.path, "/.crosspoint");
          if (xtc.load()) {
            // Try to generate thumbnail image for Continue Reading card
            if (!showingLoading) {
              showingLoading = true;
              popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
            }
            GUI.fillPopupProgress(renderer, popupRect, 10 + progress * (90 / recentBooks.size()));
            bool success = xtc.generateThumbBmp(thumbHeight);
            if (!success) {
              RECENT_BOOKS.updateBook(book.path, book.title, book.author, "");
              book.coverBmpPath = "";
            }
            coverRendered = false;
            requestUpdate();
          }
        }
      }
    }
    progress++;
  }

  recentsLoaded = true;
  recentsLoading = false;
  return gridChanged;
}

void HomeActivity::onEnter() {
  Activity::onEnter();

  hasOpdsServers = OPDS_STORE.hasServers();
  // Plugin System is the global opt-in. Once enabled, expose the Plugins entry
  // even when no SD plugins are installed yet so Plugin Hub can be installed
  // from inside the Plugins screen (or users can sideload plugins manually).
  hasPlugins = SETTINGS.pluginsEnabled != 0;

  const auto& metrics = UITheme::getInstance().getMetrics();
  if (UITheme::isBookshelfHome() && renderer.getScreenWidth() <= renderer.getScreenHeight()) {
    // Screen-lifetime layout tables and the library list exceed the stack budget.
    shelfUi = makeUniqueNoThrow<BookshelfHomeUi>(renderer);
    if (!shelfUi) LOG_ERR("HOME", "OOM: bookshelf UI; using standard home");
  }
  // Grey covers on the bookshelf when the panel can show grey levels.
  Epub::grayThumbnails = shelfUi && SETTINGS.shelfTrueGreys &&
                         renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Absolute).supported();
  if (shelfUi) {
    // Each book's file is looked up once while the shelves load.
    const Epub::IdentityScope oneLookupPerBook;
    // Now Reading: the newest book not yet finished (a finished one, or one
    // moved to Read, steps aside).
    // Fics downloaded again keep their place; grown ones come back to Now Reading.
    bookVersions::carryOver();
    loadRecentBooks(6);
    {
      const auto readList = BookshelfHomeUi::loadReadList();
      const auto again = bookLists::loadRereading();
      const auto open = std::find_if(recentBooks.begin(), recentBooks.end(), [&](const RecentBook& r) {
        if (std::find(readList.begin(), readList.end(), r.path) != readList.end() &&
            std::find(again.begin(), again.end(), r.path) == again.end())
          return false;
        // A book opened by accident (no page turned) isn't "now reading".
        bool started = false;
        return loadBookProgress(r.path, &started) < 100 && started;
      });
      if (open != recentBooks.end() && open != recentBooks.begin()) std::rotate(recentBooks.begin(), open, open + 1);
      if (recentBooks.size() > 1) recentBooks.resize(1);
    }
    hasContinueReading = !recentBooks.empty();
    if (hasContinueReading) resolveGridCoverPaths();
    shelfUi->begin(hasContinueReading ? &recentBooks.front() : nullptr, hasPlugins);
    shelfUi->setUpdateNotice(updateNotice::available());
    loadShelfLibrary();
    flushBookProgressMemo();
    requestUpdate();
    return;
  }
  if (UITheme::getInstance().hasCoverGridHome()) {
    // Screen-lifetime interaction tables and component properties exceed the stack budget.
    coverGridUi = makeUniqueNoThrow<CoverGridHomeUi>(renderer);
    if (!coverGridUi) LOG_ERR("HOME", "OOM: cover grid UI; using standard home");
  }
  loadRecentBooks(coverGridUi ? CoverGridHomeUi::MAX_BOOKS : metrics.homeRecentBooksCount);
  hasContinueReading = !recentBooks.empty();
  if (coverGridUi) {
    fillCoverGridFromLibrary();
    resolveGridCoverPaths();
    const HomeMenuItem slot = slotItem();
    coverGridUi->begin(recentBooks,
                       slot == HomeMenuItem::PLUGINS        ? CoverGridHomeUi::SlotTab::PLUGINS
                       : slot == HomeMenuItem::OPDS_BROWSER ? CoverGridHomeUi::SlotTab::OPDS
                                                            : CoverGridHomeUi::SlotTab::NONE,
                       hasContinueReading);
  } else if (hasContinueReading &&
             (SETTINGS.uiTheme == CrossPointSettings::LYRA || SETTINGS.uiTheme == CrossPointSettings::COVER_GRID)) {
    continueReadingProgress = loadBookProgress(recentBooks.front().path);
  }

  const auto base = static_cast<int>(recentBooks.size());
  selectorIndex = initialMenuItem == HomeMenuItem::NONE ? 0 : base + menuItemToIndex(initialMenuItem, slotItem());

  // Trigger first update
  requestUpdate();
}

void HomeActivity::onExit() {
  Activity::onExit();

  coverGridUi.reset();
  shelfUi.reset();
  Epub::grayThumbnails = false;

  // Free the stored cover buffer if any
  freeCoverBuffer();
}

bool HomeActivity::storeCoverBuffer() {
  // render() must have already set the cover rect; without it we'd be back to
  // cloning the whole framebuffer.
  if (coverRectW <= 0 || coverRectH <= 0) return false;
  freeCoverBuffer();
  const size_t needed = renderer.getRegionByteSize(coverRectX, coverRectY, coverRectW, coverRectH);
  if (needed == 0) return false;
  coverBuffer = static_cast<uint8_t*>(malloc(needed));
  if (!coverBuffer) {
    LOG_ERR("HOME", "OOM: cover buffer (%u bytes)", (unsigned)needed);
    return false;
  }
  coverBufferSize = needed;
  coverBufferInverted = display.isInverted();
  if (!renderer.copyRegionToBuffer(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize)) {
    free(coverBuffer);
    coverBuffer = nullptr;
    coverBufferSize = 0;
    return false;
  }
  return true;
}

bool HomeActivity::restoreCoverBuffer() {
  if (!coverBuffer || coverRectW <= 0 || coverRectH <= 0) return false;
  return renderer.copyBufferToRegion(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize);
}

void HomeActivity::freeCoverBuffer() {
  if (coverBuffer) {
    free(coverBuffer);
    coverBuffer = nullptr;
  }
  coverBufferSize = 0;
  coverBufferStored = false;
}

void HomeActivity::loop() {
  // Once after an update: show what's new in this Bookshelf version.
  if (!whatsNewChecked) {
    whatsNewChecked = true;
    if (strcmp(SETTINGS.whatsNewSeen, BOOKSHELF_VERSION) != 0) {
      snprintf(SETTINGS.whatsNewSeen, sizeof(SETTINGS.whatsNewSeen), "%s", BOOKSHELF_VERSION);
      SETTINGS.saveToFile();
      if (auto activity = makeUniqueNoThrow<WhatsNewActivity>(renderer, mappedInput)) {
        startActivityForResult(std::move(activity), [this](const ActivityResult&) { requestUpdate(); });
        return;
      }
    }
  }
  if (shelfUi && fastSinceClean > 0 && !settleNext && !shelfUi->hasOverlay()) {
    const unsigned long idle = millis() - lastFastMs;
    if ((fastSinceClean >= 3 && idle > 3000) || idle > 60000) {
      settleNext = true;
      requestUpdate();
    }
  }
  // Home screen clock: redraw when the minute changes (checked every few seconds).
  if (shelfUi && SETTINGS.homeClock != 0 && !shelfUi->clockShown().empty() && !shelfUi->hasOverlay() &&
      millis() - lastClockCheckMs > 5000 && !RenderLock::peek()) {
    lastClockCheckMs = millis();
    char now[16] = "";
    if (halClock.formatTime(now, sizeof(now), SETTINGS.clock12Hour(), SETTINGS.clockShowAmPm()) &&
        shelfUi->clockShown() != now) {
      requestUpdate();
    }
  }
  if (shelfUi && loopShelf()) return;
  const int menuCount = getMenuItemCount();
  const auto& metrics = UITheme::getInstance().getMetrics();

  auto activateSelection = [this] {
    if (selectorIndex < recentBooks.size()) {
      onRecentBookSelected(recentBooks[selectorIndex].path);
      return;
    }
    const int menuIndex = selectorIndex - static_cast<int>(recentBooks.size());
    switch (indexToMenuItem(menuIndex, slotItem())) {
      case HomeMenuItem::FILE_BROWSER:
        onFileBrowserOpen();
        break;
      case HomeMenuItem::LIBRARY:
        onLibraryOpen();
        break;
      case HomeMenuItem::PLUGINS:
        onPluginsOpen();
        break;
      case HomeMenuItem::OPDS_BROWSER:
        onOpdsBrowserOpen();
        break;
      case HomeMenuItem::FILE_TRANSFER:
        onFileTransferOpen();
        break;
      case HomeMenuItem::SETTINGS_MENU:
        onSettingsOpen();
        break;
      default:
        break;
    }
  };

  // Cover grid home splits navigation by button group (see below); the flat
  // next/previous cycle is for the classic list home only.
  if (!coverGridUi) {
    buttonNavigator.onNext([this, menuCount] {
      selectorIndex = ButtonNavigator::nextIndex(selectorIndex, menuCount);
      requestUpdate();
    });

    buttonNavigator.onPrevious([this, menuCount] {
      selectorIndex = ButtonNavigator::previousIndex(selectorIndex, menuCount);
      requestUpdate();
    });
  }

  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up) {
    selectorIndex = ButtonNavigator::nextIndex(selectorIndex, menuCount);
    requestUpdate();
    return;
  }
  if (swipe == MappedInputManager::SwipeDir::Down) {
    selectorIndex = ButtonNavigator::previousIndex(selectorIndex, menuCount);
    requestUpdate();
    return;
  }

  // Back is otherwise unused on the home menu: open the most recently read
  // book directly (recentBooks is most-recent-first and already pruned of
  // files missing from the SD card).
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) && hasContinueReading && !recentBooks.empty()) {
    onRecentBookSelected(recentBooks[0].path);
    return;
  }

  if (coverGridUi) {
    const int touched = coverGridUi->selectedAction(mappedInput);
    if (touched >= 0 && touched < menuCount) {
      selectorIndex = touched;
      activateSelection();
      return;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      activateSelection();
      return;
    }
    // Side page buttons walk the covers, front Left/Right walk the tabs
    // (selectorIndex is flat: books first, then the tab items). A press while
    // selection sits in the other band jumps into this band first.
    const int bookCount = static_cast<int>(recentBooks.size());
    const auto cycleBand = [this](const int base, const int count, const int dir) {
      if (count <= 0) return;
      int idx = selectorIndex - base;
      if (idx < 0 || idx >= count) {
        idx = dir > 0 ? 0 : count - 1;
      } else {
        idx = (idx + count + dir) % count;
      }
      selectorIndex = base + idx;
      requestUpdate();
    };
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up},
                                         [&cycleBand, bookCount] { cycleBand(0, bookCount, -1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down},
                                         [&cycleBand, bookCount] { cycleBand(0, bookCount, +1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [this, &cycleBand] {
      const int bookCount = static_cast<int>(recentBooks.size());
      cycleBand(bookCount, getMenuItemCount() - bookCount, -1);
    });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [this, &cycleBand] {
      const int bookCount = static_cast<int>(recentBooks.size());
      cycleBand(bookCount, getMenuItemCount() - bookCount, +1);
    });
    return;
  }

  // Match the rendered cover grid, which lays tiles inside getContentArea()
  // (origin content.x + contentSidePadding, span content.width). Using
  // screen-relative getScreenWidth()/contentSidePadding here offset the touch
  // targets from the drawn covers by content.x on bezel-inset panels (EEGO A4).
  const Rect content = UITheme::getInstance().getContentArea(renderer);
  const int coverColumnCount = std::max(1, metrics.homeRecentBooksCount);
  const int recentCount = std::min(static_cast<int>(recentBooks.size()), coverColumnCount);
  const int coverColumnWidth = (content.width - 2 * metrics.contentSidePadding) / coverColumnCount;
  int touchedBook = -1;
  const auto coverTouch = mappedInput.colTouch(touchedBook, content.x + metrics.contentSidePadding, coverColumnWidth,
                                               recentCount, metrics.homeTopPadding,
                                               metrics.homeTopPadding + metrics.homeCoverTileHeight, coverColumnWidth);
  if (coverTouch != MappedInputManager::RowTouch::None) {
    if (coverTouch == MappedInputManager::RowTouch::Down) {
      if (selectorIndex != touchedBook) {
        selectorIndex = touchedBook;
        requestUpdate();
      }
    } else {
      selectorIndex = touchedBook;
      haptic_feedback::touchAction();
      activateSelection();
    }
    return;
  }

  const int menuTop = metrics.homeTopPadding + metrics.homeCoverTileHeight + metrics.homeMenuTopOffset;
  const int renderedMenuCount =
      menuCount - (metrics.homeContinueReadingInMenu ? 0 : static_cast<int>(recentBooks.size()));
  int menuRow = -1;
  // Row height from the theme, not the metrics table: RoundedRaff draws
  // font-derived rows and the touch grid must match the visuals exactly.
  const int menuRowHeight = GUI.getMenuRowHeight(renderer);
  const auto menuTouch = mappedInput.rowTouch(menuRow, menuTop, menuRowHeight + metrics.menuSpacing, renderedMenuCount,
                                              0, INT32_MAX, menuRowHeight);
  if (menuTouch != MappedInputManager::RowTouch::None) {
    const int touchedIndex =
        metrics.homeContinueReadingInMenu ? menuRow : menuRow + static_cast<int>(recentBooks.size());
    if (menuTouch == MappedInputManager::RowTouch::Down) {
      if (selectorIndex != touchedIndex) {
        selectorIndex = touchedIndex;
        requestUpdate();
      }
    } else {
      selectorIndex = touchedIndex;
      haptic_feedback::touchAction();
      activateSelection();
    }
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateSelection();
  }
}

void HomeActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  // Content columns clear the bezel insets on rounded panels. The header
  // self-insets in drawHeader, so only the cover/menu need it here.
  const Rect content = UITheme::getInstance().getContentArea(renderer);

  if (shelfUi) {
    renderShelf();
    return;
  }
  renderer.clearScreen();
  if (coverGridUi) {
    const auto drawGrid = [&] {
      renderer.clearScreen();
      coverGridUi->setSelection(selectorIndex);
      UITheme::getInstance().drawCoverGridHome(*coverGridUi);
      // Front Left/Right walk the tabs, so their hints read Left/Right; the
      // side page buttons (unhinted) walk the covers.
      const auto labels = mappedInput.mapLabels(hasContinueReading ? tr(STR_RESUME) : "", tr(STR_SELECT),
                                                tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
      GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    };
    drawGrid();
    // Slot heights are recorded during the draw above; a change (first layout
    // pass, orientation switch) means the paths must point at those sizes and
    // any missing thumbs must be generated. Resolve the covers before the
    // panel is touched and redraw into the framebuffer, so Home paints once
    // instead of three e-ink refreshes (placeholder, placeholder, covers).
    const bool heightChanged = coverGridUi->takeThumbHeightChanged();
    if (heightChanged) {
      coverGridUi->refreshCoverPaths();
      recentsLoaded = false;
    }
    // Redraw only when the covers changed: the draw above already used them.
    if (!recentsLoaded && !recentsLoading && (loadRecentCovers(CoverGridHomeUi::THUMB_HEIGHT) || heightChanged)) {
      coverGridUi->refreshCoverPaths();
      drawGrid();
      if (coverGridUi->takeThumbHeightChanged()) {
        coverGridUi->refreshCoverPaths();
        recentsLoaded = false;
        requestUpdate();
      }
    }
    renderer.displayBuffer(cleanInitialRefresh && !firstRenderDone ? HalDisplay::HALF_REFRESH
                                                                   : HalDisplay::FAST_REFRESH);
  renderer.setDitherImagesInBw(false);
    firstRenderDone = true;
    return;
  }
  // A cover snapshot from the other output polarity holds the other byte form (night mode keeps images pre-inverted so
  // they stay positive): pasting it back after a theme switch showed the cover as a negative. Redraw it instead.
  if (coverBufferStored && coverBufferInverted != display.isInverted()) {
    freeCoverBuffer();
    coverRendered = false;
  }
  bool bufferRestored = coverRendered && coverBufferStored && restoreCoverBuffer();

  // Band spans topPadding..homeTopPadding: the cover tile starts at the fixed
  // homeTopPadding, so the height must shrink by topPadding or the band (and a
  // centered title, e.g. RoundedRaff's book title) sinks into the tile.
  // Home is the stack root: no back button in its header.
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.homeTopPadding - metrics.topPadding},
                 metrics.homeContinueReadingInMenu && !recentBooks.empty() ? recentBooks[0].title.c_str() : nullptr,
                 nullptr, false);

  // Record the tile rect so storeCoverBuffer (called from the theme) knows
  // which sub-region of the framebuffer to snapshot. ~16 KB in Portrait
  // instead of the 48 KB full framebuffer the previous bind captured.
  coverRectX = content.x;
  coverRectY = metrics.homeTopPadding;
  coverRectW = content.width;
  coverRectH = metrics.homeCoverTileHeight;

  GUI.drawRecentBookCover(renderer, Rect{content.x, metrics.homeTopPadding, content.width, metrics.homeCoverTileHeight},
                          recentBooks, selectorIndex, coverRendered, coverBufferStored, bufferRestored,
                          std::bind(&HomeActivity::storeCoverBuffer, this), continueReadingProgress);

  // Build menu items dynamically
  std::vector<const char*> menuItems = {tr(STR_BROWSE_FILES), tr(STR_LIBRARY), tr(STR_FILE_TRANSFER),
                                        tr(STR_SETTINGS_TITLE)};
  std::vector<UIIcon> menuIcons = {Folder, Library, Transfer, Settings};

  if (slotItem() != HomeMenuItem::NONE) {
    menuItems.insert(menuItems.begin() + 2, hasPlugins ? tr(STR_PLUGINS) : tr(STR_OPDS_BROWSER));
    menuIcons.insert(menuIcons.begin() + 2, hasPlugins ? Plugins : Book);
  }

  if (metrics.homeContinueReadingInMenu && !recentBooks.empty()) {
    // Insert Continue Reading at the top if enabled in theme
    menuItems.insert(menuItems.begin(), tr(STR_CONTINUE_READING));
    menuIcons.insert(menuIcons.begin(), Book);
  }

  GUI.drawButtonMenu(
      renderer,
      Rect{content.x, metrics.homeTopPadding + metrics.homeCoverTileHeight + metrics.homeMenuTopOffset, content.width,
           pageHeight - (metrics.headerHeight + metrics.homeTopPadding + metrics.verticalSpacing +
                         metrics.homeMenuTopOffset + metrics.buttonHintsHeight)},
      static_cast<int>(menuItems.size()),
      metrics.homeContinueReadingInMenu ? selectorIndex : selectorIndex - recentBooks.size(),
      [&menuItems](int index) { return std::string(menuItems[index]); },
      [&menuIcons](int index) { return menuIcons[index]; });

  const auto labels = mappedInput.mapLabels(recentBooks.empty() ? "" : tr(STR_RESUME), tr(STR_SELECT), tr(STR_DIR_UP),
                                            tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  renderer.displayBuffer(cleanInitialRefresh && !firstRenderDone ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);

  firstRenderDone = true;
  if (!recentsLoaded && !recentsLoading) {
    recentsLoading = true;
    const int themeThumbHeight = GUI.homeCoverThumbHeight(renderer);
    loadRecentCovers(themeThumbHeight > 0 ? themeThumbHeight : metrics.homeCoverHeight);
  }
}

void HomeActivity::onRecentBookSelected(const std::string& path) { activityManager.goToReader(path); }

void HomeActivity::onFileBrowserOpen() { activityManager.goToFileBrowser(); }

void HomeActivity::onLibraryOpen() { activityManager.goToLibrary(); }

void HomeActivity::onSettingsOpen() { activityManager.goToSettings(); }

void HomeActivity::onFileTransferOpen() { activityManager.goToFileTransfer(); }

void HomeActivity::onOpdsBrowserOpen() { activityManager.goToBrowser(); }

void HomeActivity::onPluginsOpen() { activityManager.goToPlugins(); }


// Series name and number for every book, read once from each package and kept
// in /.crosspoint/shelf_series.txt ("size<TAB>number<TAB>series<TAB>path").
void HomeActivity::loadSeriesInfo(std::vector<BookshelfHomeUi::Book>& books) {
  constexpr const char* CACHE = "/.crosspoint/shelf_series.txt";
  struct Entry {
    uint32_t size;
    uint16_t number;
    std::string series;
  };
  std::vector<std::pair<std::string, Entry>> cache;
  std::string text;
  if (Storage.exists(CACHE) && Storage.readFileToString("HOME", CACHE, 512 * 1024, text)) {
    size_t start = 0;
    while (start < text.size()) {
      size_t end = text.find('\n', start);
      if (end == std::string::npos) end = text.size();
      const std::string line = text.substr(start, end - start);
      start = end + 1;
      const size_t t1 = line.find('\t');
      const size_t t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
      const size_t t3 = t2 == std::string::npos ? t2 : line.find('\t', t2 + 1);
      if (t3 == std::string::npos) continue;
      cache.push_back({line.substr(t3 + 1),
                       Entry{static_cast<uint32_t>(strtoul(line.c_str(), nullptr, 10)),
                             static_cast<uint16_t>(strtoul(line.c_str() + t1 + 1, nullptr, 10)),
                             line.substr(t2 + 1, t3 - t2 - 1)}});
    }
  }
  // Path -> cache slot, so big libraries don't search the whole list per book.
  std::unordered_map<std::string, size_t> slot;
  slot.reserve(cache.size() + books.size());
  for (size_t i = 0; i < cache.size(); ++i) slot.emplace(cache[i].first, i);
  bool changed = false;
  bool showingPopup = false;
  Rect popupRect;
  size_t done = 0;
  for (auto& book : books) {
    ++done;
    const auto found = slot.find(book.path);
    auto it = found == slot.end() ? cache.end() : cache.begin() + found->second;
    if (it != cache.end() && it->second.size == book.fileSize) {
      book.seriesNumber = it->second.number;
      book.series = it->second.series;
      continue;
    }
    Entry entry{book.fileSize, 0, {}};
    if (FsHelpers::hasReflowableBookExtension(book.path) && !Txt::isTxtOrMd(book.path)) {
      if (!showingPopup) {
        showingPopup = true;
        popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
      }
      GUI.fillPopupProgress(renderer, popupRect, static_cast<int>(done * 100 / books.size()));
      auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
      auto blurb = makeUniqueNoThrow<Epub::Blurb>();
      if (epub && blurb && epub->loadBlurb(*blurb, 0, 0)) {
        if (!blurb->seriesName.empty() && blurb->seriesIndex >= 1.0f && blurb->seriesIndex < 1000.0f) {
          entry.number = static_cast<uint16_t>(blurb->seriesIndex + 0.5f);
          entry.series = blurb->seriesName;
        }
      }
    }
    book.seriesNumber = entry.number;
    book.series = entry.series;
    if (it != cache.end()) {
      it->second = entry;
    } else {
      slot.emplace(book.path, cache.size());
      cache.push_back({book.path, entry});
    }
    changed = true;
  }
  if (!changed) return;
  String out;
  for (const auto& c : cache) {
    char head[24];
    snprintf(head, sizeof(head), "%lu\t%u\t", static_cast<unsigned long>(c.second.size), c.second.number);
    out += head;
    out += c.second.series.c_str();
    out += "\t";
    out += c.first.c_str();
    out += "\n";
  }
  Storage.ensureDirectoryExists("/.crosspoint");
  if (!Storage.writeFile(CACHE, out)) LOG_ERR("HOME", "Cannot save series cache");
}

namespace {
// While the bookshelf builds its book list, small allocations (each book's
// path, title and author strings) go to PSRAM instead of the much smaller
// internal RAM, so libraries of a couple of thousand books fit.
struct PreferPsram {
#if !defined(SIMULATOR) && defined(CONFIG_SPIRAM_USE_MALLOC) && CONFIG_SPIRAM_USE_MALLOC
  PreferPsram() { heap_caps_malloc_extmem_enable(32); }
  ~PreferPsram() { heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL); }
#endif
};
}  // namespace

void HomeActivity::loadShelfLibrary() {
  const PreferPsram psram;
  // Every book on the card, grouped by folder (folders A-Z, then file names A-Z).
  struct LibraryReader {
    library::LibraryIndexFile index;
    library::ClixRecord record;
  };
  auto reader = makeUniqueNoThrow<LibraryReader>();
  if (!reader) {
    LOG_ERR("HOME", "OOM: library index");
    return;
  }
  auto& index = reader->index;
  auto& record = reader->record;
  if (library::isLibraryIndexDirty() || !index.open(library::libraryIndexPath())) {
    index.close();
    GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
    library::BuildStats stats;
    if (!library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0) ||
        !index.open(library::libraryIndexPath())) {
      LOG_ERR("HOME", "Cannot read library for bookshelf");
      return;
    }
  }
  std::vector<BookshelfHomeUi::Book> books;
  std::vector<std::string> groups;
  // Without PSRAM only so many books fit: the ones read lately and the
  // favourites first, then the rest by title. Library still has every book.
  const bool small = UITheme::smallBookshelf();
  const size_t maxBooks = small ? BookshelfHomeUi::MAX_BOOKS_SMALL : BookshelfHomeUi::MAX_BOOKS;
  const uint16_t total = std::min<size_t>(index.bookCount(), maxBooks);
  books.reserve(total);
  const auto& recents = RECENT_BOOKS.getBooks();
  const auto favourites = BookshelfHomeUi::loadFavourites();
  // Newest arrivals first, for the "Recently added" sort.
  std::vector<int16_t> addedRank(index.bookCount(), -1);
  for (uint16_t row = 0; row < index.bookCount(); ++row) {
    const uint16_t ordinal = index.ordinalForRow(library::SortOrder::RecentDesc, row);
    if (ordinal < addedRank.size()) addedRank[ordinal] = static_cast<int16_t>(std::min<int>(row, 30000));
  }
  const bool tooMany = index.bookCount() > maxBooks;
  const auto wanted = [&](const std::string& path) {
    return std::any_of(recents.begin(), recents.end(), [&](const RecentBook& r) { return r.path == path; }) ||
           std::find(favourites.begin(), favourites.end(), path) != favourites.end();
  };
  for (int pass = tooMany ? 0 : 1; pass < 2; ++pass)
  for (uint16_t row = 0; row < index.bookCount() && books.size() < maxBooks; ++row) {
    BookshelfHomeUi::Book book;
    const uint16_t ordinal = index.ordinalForRow(library::SortOrder::TitleAsc, row);
    if (!index.readRecord(ordinal, record) || !index.readPath(record, book.path)) {
      index.clearIoFailed();
      continue;
    }
    if (tooMany && wanted(book.path) != (pass == 0)) continue;
    if (!index.readTitle(record, book.title) && !index.readName(record, book.title)) continue;
    index.readAuthor(record, book.author);
    cutUtf8(book.author, 48);
    if (ordinal < addedRank.size()) book.addedRank = addedRank[ordinal];
    if (index.ioFailed()) {
      // One unreadable record: skip that book, not the rest of the library.
      LOG_ERR("HOME", "Library read failed at row %u", static_cast<unsigned>(row));
      index.clearIoFailed();
      continue;
    }
    cutUtf8(book.title, 64);
    book.fileSize = record.fileSize;
    // Folder label: the parent folder's name, "Books" for the card's root.
    const size_t slash = book.path.find_last_of('/');
    std::string folder = slash == std::string::npos || slash == 0 ? std::string() : book.path.substr(0, slash);
    const size_t prev = folder.find_last_of('/');
    std::string name = folder.empty() ? std::string(tr(STR_SHELF_ALL_BOOKS)) : folder.substr(prev + 1);
    auto it = std::find(groups.begin(), groups.end(), name);
    if (it == groups.end()) {
      groups.push_back(name);
      it = groups.end() - 1;
    }
    book.group = static_cast<uint16_t>(it - groups.begin());
    book.favourite = std::find(favourites.begin(), favourites.end(), book.path) != favourites.end();
    books.push_back(std::move(book));
  }
  if (!small) loadSeriesInfo(books);  // opens every book once; too much here
  std::unordered_map<std::string, size_t> byPath;
  byPath.reserve(books.size());
  for (size_t i = 0; i < books.size(); ++i) byPath.emplace(books[i].path, i);
  // Every book opened so far, newest first. The recent ones have their progress
  // read again (each read opens the book's cache); the rest can't have changed
  // since they were last recent, so what was seen then still holds.
  std::vector<bookLists::Opened> before;
  bool existed = false;
  const bool openedOk = bookLists::loadOpened(before, existed);
  std::vector<bookLists::Opened> opened;
  std::unordered_set<std::string> listed;
  const auto look = [&](const std::string& path) {
    bookLists::Opened e{path};
    e.percent = std::clamp(loadBookProgress(path, &e.started), -1, 100);
    opened.push_back(e);
    listed.insert(path);
  };
  for (const auto& r : recents) look(r.path);
  const size_t recentCount = opened.size();
  for (const auto& e : before)
    if (listed.insert(e.path).second) opened.push_back(e);
  if (openedOk && !existed) {
    // First time: books closed before this list was kept.
    const auto known = bookVersions::knownPaths();
    for (auto it = known.rbegin(); it != known.rend(); ++it)
      if (!listed.count(*it) && byPath.count(*it)) {
        look(*it);
        if (opened.back().percent < 0) opened.pop_back();  // no saved place: put back to unopened since
      }
  }
  if (openedOk) {
    const bool same = existed && before.size() == opened.size() &&
                      std::equal(before.begin(), before.end(), opened.begin(), [](const auto& a, const auto& b) {
                        return a.path == b.path && a.percent == b.percent && a.started == b.started;
                      });
    if (!same) bookLists::saveOpened(opened);
  }
  int16_t recentPos = 0;
  for (size_t i = 0; i < opened.size(); ++i) {
    const auto at = byPath.find(opened[i].path);
    if (at == byPath.end()) continue;
    auto& book = books[at->second];
    book.recent = true;
    // "Remove Read Books from Recents" keeps finished ones out of the order.
    if (!(SETTINGS.removeReadBooksFromRecents && opened[i].percent >= 100 && i >= recentCount))
      book.recentRank = recentPos++;
    book.progress = static_cast<int8_t>(opened[i].percent);
    book.inProgress = opened[i].percent < 100 && opened[i].started;
    book.reading = book.inProgress && i < recentCount;  // only the latest stand face-out
  }
  // Marked as read: finished, wherever the reading position is, unless it is
  // being read again.
  const auto again = bookLists::loadRereading();
  for (const auto& path : BookshelfHomeUi::loadReadList()) {
    const auto at = byPath.find(path);
    if (at == byPath.end()) continue;
    auto& book = books[at->second];
    book.finished = true;
    if (book.inProgress && std::find(again.begin(), again.end(), path) != again.end()) continue;
    book.progress = 100;
    book.reading = false;
    book.inProgress = false;
  }
  // The collection of the book opened last comes first; the rest by name.
  int firstGroup = -1;
  if (!recentBooks.empty()) {
    const auto it = std::find_if(books.begin(), books.end(),
                                 [&](const BookshelfHomeUi::Book& b) { return b.path == recentBooks.front().path; });
    if (it != books.end()) firstGroup = it->group;
  }
  std::vector<uint16_t> order(groups.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<uint16_t>(i);
  std::sort(order.begin(), order.end(), [&](uint16_t a, uint16_t b) {
    if ((a == firstGroup) != (b == firstGroup)) return a == firstGroup;
    return strcasecmp(groups[a].c_str(), groups[b].c_str()) < 0;
  });
  std::vector<uint16_t> rank(groups.size());
  for (size_t i = 0; i < order.size(); ++i) rank[order[i]] = static_cast<uint16_t>(i);
  // Inside a folder, books follow their file names, so numbered files
  // (01_..., 02_...) keep a series in reading order.
  const auto fileName = [](const std::string& path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path.c_str() : path.c_str() + slash + 1;
  };
  std::stable_sort(books.begin(), books.end(), [&](const BookshelfHomeUi::Book& a, const BookshelfHomeUi::Book& b) {
    if (rank[a.group] != rank[b.group]) return rank[a.group] < rank[b.group];
    return strcasecmp(fileName(a.path), fileName(b.path)) < 0;
  });
  std::vector<std::string> sortedGroups(groups.size());
  for (size_t i = 0; i < order.size(); ++i) sortedGroups[i] = groups[order[i]];
  for (auto& book : books) book.group = rank[book.group];
  shelfUi->setLibrary(std::move(books), std::move(sortedGroups));
}

void HomeActivity::renderShelf() {
  // Real greys need the panel's full grey refresh, which flashes on every
  // change; unless Shelf Greys is on, draw them as a dither with fast refresh.
  // Only the frame moved: everything else on the screen stands.
  if (std::exchange(focusMoved, false) && firstRenderDone && !shelfUi->coversPending()) {
    shelfUi->moveFocusFrame();
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    ++fastSinceClean;
    lastFastMs = millis();
    return;
  }
  const bool grayPanel = SETTINGS.shelfTrueGreys && !UITheme::smallBookshelf() &&
                         renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Absolute).supported();
  shelfUi->setShading(grayPanel ? BookshelfHomeUi::Shading::TrueGrayBw : BookshelfHomeUi::Shading::Dither);
  // Grey covers in a plain B/W frame: as an ordered dither, not solid black.
  renderer.setDitherImagesInBw(true);
  renderer.clearScreen();
  shelfUi->renderUi();
  // Covers are sized by the layout, so they are made after the first pass and
  // the screen is drawn again before the panel refreshes.
  if (shelfUi->coversPending()) {
    bool showingLoading = false;
    Rect popupRect;
    shelfUi->loadCovers([&](RecentBook& book, int height) { loadGridCover(book, height, showingLoading, popupRect); });
    renderer.clearScreen();
    shelfUi->renderUi();
  }
  if (BookshelfHomeUi::usesFocus()) {
    const auto labels = mappedInput.mapLabels(shelfUi->backCloses() ? tr(STR_BACK) : !hasContinueReading ? "" : tr(STR_RESUME),
                                              tr(STR_SELECT), tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  // Real greys where the panel has them (spines, shelves, shadows): the frame
  // is drawn once per grey plane and shown with the panel's grey waveform.
  const bool gray = grayPanel && renderer.displayGrayscaleBase(HalDisplay::GrayscaleMode::Absolute);
  if (!gray) {
    shelfUi->setShading(BookshelfHomeUi::Shading::Dither);
    const bool clean = (cleanInitialRefresh && !firstRenderDone) || settleNext;
    renderer.displayBuffer(clean ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
    if (clean) {
      fastSinceClean = 0;
      settleNext = false;
    } else {
      ++fastSinceClean;
      lastFastMs = millis();
    }
    renderer.setDitherImagesInBw(false);
    firstRenderDone = true;
    return;
  }
  for (const auto plane : {BookshelfHomeUi::Shading::LsbPlane, BookshelfHomeUi::Shading::MsbPlane}) {
    renderer.clearScreen(0xFF);
    shelfUi->setShading(plane);
    shelfUi->renderUi();
    if (plane == BookshelfHomeUi::Shading::LsbPlane) {
      renderer.copyGrayscaleLsbBuffers();
    } else {
      renderer.copyGrayscaleMsbBuffers();
    }
  }
  renderer.displayGrayBuffer();
  // Leave the B/W frame in place as the base for anything drawn over it.
  renderer.clearScreen();
  shelfUi->setShading(BookshelfHomeUi::Shading::TrueGrayBw);
  shelfUi->renderUi();
  renderer.cleanupGrayscaleWithFrameBuffer();
  renderer.setDitherImagesInBw(false);
  firstRenderDone = true;
}

bool HomeActivity::loopShelf() {
  BookshelfHomeUi::Result result;
  {
    // Taps change the same book lists the render task draws from, so they wait
    // for a screen being drawn. With nothing pressed there is nothing to wait for.
    int x = 0, y = 0;
    const bool input = mappedInput.wasReleased(MappedInputManager::Button::Back) ||
                       mappedInput.wasReleased(MappedInputManager::Button::Up) ||
                       mappedInput.wasReleased(MappedInputManager::Button::Down) ||
                       mappedInput.wasReleased(MappedInputManager::Button::Left) ||
                       mappedInput.wasReleased(MappedInputManager::Button::Right) ||
                       mappedInput.wasReleased(MappedInputManager::Button::Confirm) ||
                       (BookshelfHomeUi::usesFocus() && mappedInput.isPressed(MappedInputManager::Button::Confirm) &&
                        mappedInput.getHeldTime() >= 600) ||
                       mappedInput.wasSwipe() != MappedInputManager::SwipeDir::None ||
                       mappedInput.wasScreenTouchDown(x, y) || mappedInput.wasScreenTouchReleased() ||
                       mappedInput.wasScreenLongPress(x, y);
    RenderLock lock(input ? RenderLock::Mode::Blocking : RenderLock::Mode::Try);
    if (!lock.ownsLock()) return true;
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      // Back closes a menu or steps out of a collection; otherwise it opens the
      // current book, as on the other homes.
      if (shelfUi->back()) {
        result.command = BookshelfHomeUi::Command::Redraw;
      } else if (hasContinueReading && !recentBooks.empty()) {
        result = BookshelfHomeUi::Result{BookshelfHomeUi::Command::OpenBook, recentBooks[0].path};
      }
    }
    if (result.command == BookshelfHomeUi::Command::None) result = shelfUi->poll(mappedInput);
    // An update needs the room the shelves take; Home is built again after it.
    if (result.command == BookshelfHomeUi::Command::Update) shelfUi->releaseForUpdate();
  }
  switch (result.command) {
    case BookshelfHomeUi::Command::None:
      break;
    case BookshelfHomeUi::Command::FocusMove:
      focusMoved = true;
      requestUpdate();
      break;
    case BookshelfHomeUi::Command::Redraw:
      focusMoved = false;
      requestUpdate();
      break;
    case BookshelfHomeUi::Command::OpenBook:
      onRecentBookSelected(result.path);
      break;
    case BookshelfHomeUi::Command::Library:
      onLibraryOpen();
      break;
    case BookshelfHomeUi::Command::Browse:
      onFileBrowserOpen();
      break;
    case BookshelfHomeUi::Command::Transfer:
      onFileTransferOpen();
      break;
    case BookshelfHomeUi::Command::Settings:
      onSettingsOpen();
      break;
    case BookshelfHomeUi::Command::Plugins:
      onPluginsOpen();
      break;
    case BookshelfHomeUi::Command::Update:
      startActivityForResult(std::make_unique<OtaUpdateActivity>(renderer, mappedInput), [this](const ActivityResult&) {
        activityManager.goHome();
      });
      break;
    case BookshelfHomeUi::Command::EditText: {
      auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, result.title, result.path, 40,
                                                               InputType::Text);
      if (!keyboard) break;
      startActivityForResult(std::move(keyboard), [this](const ActivityResult& r) {
        // Cancelled: nothing changes (the editor stays open where it was).
        if (!r.isCancelled) {
          RenderLock lock(*this);
          shelfUi->applyText(std::get<KeyboardResult>(r.data).text);
        }
        settleNext = true;
        requestUpdate();
      });
      break;
    }
  }
  return true;
}

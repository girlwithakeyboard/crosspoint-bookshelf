#include "EndOfBookOptions.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <I18n.h>

#include "CrossPointSettings.h"
#include "ReaderUtils.h"
// ReaderUtils.h pulls in ActivityManager.h, which only forward-declares Activity while holding
// std::unique_ptr<Activity> members. Destroying that unique_ptr needs the complete type, so the
// definition must be visible here.
#include "activities/Activity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/ButtonNavigator.h"
#include "util/NextBookFinder.h"
#include "components/BookshelfHomeUi.h"
#include "util/BookLists.h"
#include "util/ReadHistory.h"
#include <HalStorage.h>
#include <algorithm>

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId ACTION_ROW = 1;

// Display name without the file extension, mirroring the file browser rows
std::string displayName(const std::string& filename) {
  const auto pos = filename.rfind('.');
  return filename.substr(0, pos);
}
}  // namespace

EndOfBookOptions::EndOfBookOptions(GfxRenderer& renderer) : UiAppHost(renderer), renderer(renderer) {}

void EndOfBookOptions::loadOnce(const std::string& currentBookPath) {
  if (isLoaded.load(std::memory_order_acquire)) {
    return;
  }
  bookPath = currentBookPath;
  {
    const size_t slash = bookPath.find_last_of('/');
    bookTitle = displayName(slash == std::string::npos ? bookPath : bookPath.substr(slash + 1));
  }
  folder = FsHelpers::extractFolderPath(currentBookPath);
  names.clear();
  // Next in series, from the shelf's series cache ("size<TAB>number<TAB>series<TAB>path").
  std::string text;
  if (Storage.exists("/.crosspoint/shelf_series.txt") &&
      Storage.readFileToString("EOB", "/.crosspoint/shelf_series.txt", 512 * 1024, text)) {
    struct Entry {
      int number;
      std::string series, path;
    };
    std::vector<Entry> entries;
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
      Entry e{atoi(line.c_str() + t1 + 1), line.substr(t2 + 1, t3 - t2 - 1), line.substr(t3 + 1)};
      if (e.number > 0 && !e.series.empty()) entries.push_back(std::move(e));
    }
    const auto self = std::find_if(entries.begin(), entries.end(), [&](const Entry& e) { return e.path == bookPath; });
    if (self != entries.end()) {
      const Entry* best = nullptr;
      for (const auto& e : entries)
        if (e.series == self->series && e.number > self->number && Storage.exists(e.path.c_str()) &&
            (!best || e.number < best->number))
          best = &e;
      if (best) names.push_back(best->path);
    }
  }
  const auto favourites = BookshelfHomeUi::loadFavourites();
  favourite.store(std::find(favourites.begin(), favourites.end(), bookPath) != favourites.end(),
                  std::memory_order_relaxed);
  {
    const auto readList = BookshelfHomeUi::loadReadList();
    markedRead.store(std::find(readList.begin(), readList.end(), bookPath) != readList.end(),
                     std::memory_order_relaxed);
  }
  selector.store(0, std::memory_order_relaxed);
  resetUi();
  app.on(ACTION_ROW, &EndOfBookOptions::onRowEvent, this);
  app.setScreen(&EndOfBookOptions::listScreen, this);
  buildRowItems();
  // Release-publish so the main task, which gates all access on isLoaded, never
  // observes a partially built list (rowItems/rowLabels included)
  isLoaded.store(true, std::memory_order_release);
}

// Rows: next in the series (when there is one), Move to Read, favourite, Home.
void EndOfBookOptions::buildRowItems() {
  rowCount = 0;
  const auto add = [&](Row kind, std::string label) {
    rowKind[rowCount] = kind;
    rowLabels[rowCount] = std::move(label);
    fui::ListItem item;
    item.label = rowLabels[rowCount].c_str();
    item.actionValue = static_cast<int16_t>(rowCount);
    rowItems[rowCount] = item;
    rowCount++;
  };
  if (!names.empty()) {
    std::string name = names[0];
    const size_t slash = name.find_last_of('/');
    if (slash != std::string::npos) name = name.substr(slash + 1);
    add(Row::Next, std::string(tr(STR_EOB_NEXT_IN_SERIES)) + ": " + displayName(name));
  }
  readOn = tr(STR_EOB_MARKED_READ);
  readOff = tr(STR_EOB_MARK_READ);
  add(Row::MarkRead, "");
  rowItems[rowCount - 1].label = markedRead.load(std::memory_order_relaxed) ? readOn.c_str() : readOff.c_str();
  favouriteOn = tr(STR_BOOK_UNFAVOURITE);
  favouriteOff = tr(STR_BOOK_FAVOURITE);
  add(Row::Favourite, "");
  rowItems[rowCount - 1].label = favourite.load(std::memory_order_relaxed) ? favouriteOn.c_str() : favouriteOff.c_str();
  add(Row::BackToBook, tr(STR_EOB_BACK_TO_BOOK));
  add(Row::ReadAgain, tr(STR_EOB_READ_AGAIN));
  add(Row::Home, tr(STR_EOB_HOME));
}

EndOfBookOptions::Action EndOfBookOptions::activate(const int row, std::string* openPath) {
  if (row < 0 || row >= static_cast<int>(rowCount)) return Action::None;
  switch (rowKind[row]) {
    case Row::Next:
      if (openPath) *openPath = names[0];
      return Action::OpenBook;
    case Row::MarkRead: {
      const bool now = !markedRead.load(std::memory_order_relaxed);
      BookshelfHomeUi::setRead(bookPath, now);
      // Reaching the end already counted this read.
      if (now && readHistory::finishCount(bookPath) == 0) readHistory::recordFinish(bookPath);
      markedRead.store(now, std::memory_order_relaxed);
      rowItems[row].label = now ? readOn.c_str() : readOff.c_str();
      return Action::Redraw;
    }
    case Row::Favourite: {
      const bool now = BookshelfHomeUi::flipFavourite(bookPath);
      favourite.store(now, std::memory_order_relaxed);
      rowItems[row].label = now ? favouriteOn.c_str() : favouriteOff.c_str();
      return Action::Redraw;
    }
    case Row::BackToBook:
      return Action::LastPage;
    case Row::ReadAgain:
      bookLists::setRereading(bookPath, true);
      return Action::ReadAgain;
    case Row::Home:
      return Action::GoHome;
  }
  return Action::None;
}

bool EndOfBookOptions::menuActive() const { return isLoaded.load(std::memory_order_acquire); }

std::string EndOfBookOptions::fullPath(const size_t index) const {
  if (index >= names.size()) {
    return {};
  }
  return folder == "/" ? "/" + names[index] : folder + "/" + names[index];
}

void EndOfBookOptions::onRowEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<EndOfBookOptions*>(user);
  if (event.value < 0 || event.value >= static_cast<int16_t>(self->rowCount)) return;
  self->selector.store(event.value, std::memory_order_relaxed);
  // The tapped row leaves this screen (open book or home); a lingering flash
  // would gray an unrelated element on the next render.
  self->app.clearTapFlash();
  self->tappedRow = event.value;
}

EndOfBookOptions::Action EndOfBookOptions::handleMenuInput(const MappedInputManager& input, std::string* openPath) {
  // Touch goes through the FreeInkApp: render() registered the row hit rects;
  // route the snapshot and let onRowEvent record the tapped row.
  tappedRow = -1;
  const auto route = routeTouch(input);
  // cppcheck can't see that route() dispatches into onRowEvent (registered via
  // app.on(ACTION_ROW, ...)), which sets tappedRow, so it flags this as always false.
  // cppcheck-suppress knownConditionTrueFalse
  if (route && tappedRow >= 0) {
    const Action action = activate(tappedRow, openPath);
    if (action != Action::None) return action;
  }
  if (route.routed && app.invalidated()) {
    return Action::Redraw;
  }

  const int selectedIndex = selector.load(std::memory_order_relaxed);
  if (input.wasReleased(MappedInputManager::Button::Confirm)) {
    const Action action = activate(selectedIndex, openPath);
    if (action != Action::None) return action;
  }

  // Short-press Back returns to the last page; a long press falls through to the
  // reader's own handler (file browser). Home is reached through the list's Home entry.
  if (input.wasReleased(MappedInputManager::Button::Back) && input.getHeldTime() < ReaderUtils::GO_HOME_MS) {
    return Action::LastPage;
  }

  // Selection movement on the standard list navigation buttons (side Up/Down plus front
  // Left/Right, orientation swap included). It follows the reader's page-turn semantics
  // (press-triggered by default, release-triggered when a long-press behavior is
  // configured, same rule as ReaderUtils::detectPageTurn). This matters on entry: with
  // press-triggered turns, the press that turned the final page already fired in the
  // reader, and its release must not double-fire into this menu.
  const bool usePress = SETTINGS.longPressButtonBehavior == CrossPointSettings::OFF;
  const auto triggered = [&](const MappedInputManager::Button button) {
    return usePress ? input.wasPressed(button) : input.wasReleased(button);
  };
  const int itemCount = static_cast<int>(rowCount);
  if (triggered(MappedInputManager::Button::NavPrevious)) {
    selector.store(ButtonNavigator::previousIndex(selectedIndex, itemCount), std::memory_order_relaxed);
    return Action::Redraw;
  }
  if (triggered(MappedInputManager::Button::NavNext)) {
    selector.store(ButtonNavigator::nextIndex(selectedIndex, itemCount), std::memory_order_relaxed);
    return Action::Redraw;
  }
  return Action::None;
}

void EndOfBookOptions::listScreen(UiScreen& screen, void* user) {
  static_cast<EndOfBookOptions*>(user)->buildListScreen(screen);
}

void EndOfBookOptions::buildListScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  // Same layout math as render(): the list band starts under the title/subtitle it
  // draws, and stops above the button hints (the safe-area bottom edge).
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int titleY = safe.y + safe.height / 8;
  const int subtitleY = titleY + renderer.getLineHeight(UI_12_FONT_ID) + metrics.verticalSpacing;
  const int listTop = subtitleY + renderer.getLineHeight(UI_10_FONT_ID) + metrics.verticalSpacing * 2;
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(listTop), static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
      static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height) + metrics.verticalSpacing),
      static_cast<int16_t>(safe.x)});

  // rowLabels/rowItems were built once in loadOnce() (see buildRowItems())
  // and reused here on every repaint.
  fui::ListProps props;
  props.items = rowItems;
  props.count = static_cast<uint16_t>(rowCount);
  props.selectedIndex = static_cast<int16_t>(selector.load(std::memory_order_relaxed));
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in handleMenuInput()
  screen.list(props);
}

void EndOfBookOptions::render(GfxRenderer& renderer, const MappedInputManager& input) {
  const auto& metrics = UITheme::getInstance().getMetrics();

  if (!menuActive()) {
    // No suggestions: the historical plain end screen. 3/8 of the screen height matches
    // the previous fixed position on the 480x800 panel and scales to other resolutions.
    renderer.drawCenteredText(UI_12_FONT_ID, renderer.getScreenHeight() * 3 / 8, tr(STR_END_OF_BOOK), true,
                              EpdFontFamily::BOLD);
    return;
  }

  // Suggestion menu: title, list (+ Home entry) and button hints. The hints are drawn at
  // the physical front buttons, which is a logical side/top edge in the rotated
  // orientations — lay out inside the safe area so nothing hides behind them. Vertical
  // positions derive from the safe-area height and font line heights so other panel
  // resolutions scale (review request on #2532).
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int titleY = safe.y + safe.height / 8;
  const int subtitleY = titleY + renderer.getLineHeight(UI_12_FONT_ID) + metrics.verticalSpacing;

  UITheme::drawCenteredText(renderer, safe, UI_12_FONT_ID, titleY, tr(STR_END_OF_BOOK), true, EpdFontFamily::BOLD);
  UITheme::drawCenteredText(renderer, safe, UI_10_FONT_ID, subtitleY, bookTitle.c_str());

  // The list renders through the FreeInkApp so its rows register touch hit
  // rects; renderUi re-derives the device context, picking up any rotation
  // since construction (reader menu rotate).
  renderUi();

  const auto labels = input.mapLabels(tr(STR_BACK), tr(STR_OPEN), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

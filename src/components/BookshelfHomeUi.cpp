#include "BookshelfHomeUi.h"

#include <BoardConfig.h>
#include <Epub.h>
#include <FreeInkUIIcon.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <cstdlib>
#include <Logging.h>
#include <I18n.h>
#include <Memory.h>

#include <algorithm>
#include <strings.h>
#include <tuple>
#include <cmath>
#include <cstdio>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "UITheme.h"
#include "fontIds.h"
#include "icons/book.h"
#include "icons/search32.h"
#include "util/BookLists.h"
#include "util/BookProgress.h"
#include "util/ReadingSpeed.h"
#include "util/ReadHistory.h"
#include "util/BookVersions.h"
#include <FsHelpers.h>
#include <Xtc.h>
#include <HalClock.h>
#include <HalStorage.h>

namespace fui = freeink::ui;

namespace {
// Font slots bound to EB Garamond in the constructor (slots 4-7 are free here).
constexpr fui::FontId FONT_SPINE = 4;   // EB Garamond 9
constexpr fui::FontId FONT_TEXT = 5;    // EB Garamond 11 (+ bold)
constexpr fui::FontId FONT_META = 6;    // EB Garamond 14
constexpr fui::FontId FONT_TITLE = 7;   // EB Garamond 16 (ExtraBold cut)
constexpr fui::FontId FONT_UI = fui::GfxRendererTarget::FONT_BODY;
constexpr fui::FontId FONT_UI_SMALL = fui::GfxRendererTarget::FONT_SMALL;

constexpr int SPINE_GAP = 2;      // white gap between neighbouring books
constexpr int FACE_GAP = 8;       // either side of a face-out cover
constexpr int GROUP_GAP = 18;     // where one collection ends and the next starts
constexpr int PLANK_HEIGHT = 14;  // shelf board under each row
constexpr int LABEL_HEIGHT = 26;  // group tag hanging under the board

fui::TextStyle style(fui::FontId font, uint8_t maxLines = 1, fui::TextAlign align = fui::TextAlign::Left,
                     bool bold = false) {
  fui::TextStyle s;
  s.font = font;
  s.maxLines = maxLines;
  s.align = align;
  // Garamond titles use a heavy cut; the sans option draws them bold instead.
  s.bold = bold || (font == FONT_TITLE && SETTINGS.homeFont != 0);
  return s;
}

fui::TextStyle white(fui::TextStyle s) {
  s.color = fui::Color::White;
  s.inverted = true;
  return s;
}

// ASCII upper-casing for tag chips and tab labels (other bytes kept as-is).
std::string upper(const std::string& in) {
  std::string out = in;
  for (char& c : out) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  }
  return out;
}

uint32_t hashOf(const std::string& s) {
  uint32_t h = 2166136261u;
  for (const char c : s) h = (h ^ static_cast<uint8_t>(c)) * 16777619u;
  return h;
}

fui::Rect rect(int x, int y, int w, int h) {
  return fui::Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(std::max(0, w)),
                   static_cast<int16_t>(std::max(0, h))};
}

// The slot's thumbnail is generated a little taller than the drawn box, so
// the fill never shows a bare edge (same rule as the cover grid home).
int thumbHeight(int drawn) { return drawn > 0 ? drawn + 8 : 0; }
}  // namespace

BookshelfHomeUi::BookshelfHomeUi(GfxRenderer& renderer)
    : UiAppHost(renderer), renderer(renderer), coverCache(renderer) {
  uiTarget.setFont(FONT_SPINE, EBG_9_FONT_ID);
  uiTarget.setFont(FONT_TEXT, EBG_11_FONT_ID);
  uiTarget.setFont(FONT_META, EBG_14_FONT_ID);
  uiTarget.setFont(FONT_TITLE, EBG_16_FONT_ID);
  slotBook.fill(-1);
}

void BookshelfHomeUi::applyHomeFonts() {
  // Home Screen Font / Text Size (Display settings). Spines keep their font.
  static constexpr int kSerif[3][3] = {{EBG_9_FONT_ID, EBG_11_FONT_ID, EBG_14_FONT_ID},
                                       {EBG_11_FONT_ID, EBG_14_FONT_ID, EBG_16_FONT_ID},
                                       {EBG_14_FONT_ID, EBG_16_FONT_ID, EBG_16_FONT_ID}};
  static constexpr int kSans[3][3] = {{NOTOSANS_12_FONT_ID, NOTOSANS_12_FONT_ID, NOTOSANS_14_FONT_ID},
                                      {NOTOSANS_12_FONT_ID, NOTOSANS_14_FONT_ID, NOTOSANS_16_FONT_ID},
                                      {NOTOSANS_14_FONT_ID, NOTOSANS_16_FONT_ID, NOTOSANS_18_FONT_ID}};
  // "UI font": the font picked in Settings -> Display -> UI Font, which can be
  // any font on the card. It comes in three sizes (8, 10 and 12 pt).
  static constexpr int kUi[3][3] = {{SMALL_FONT_ID, UI_10_FONT_ID, UI_12_FONT_ID},
                                    {UI_10_FONT_ID, UI_12_FONT_ID, UI_12_FONT_ID},
                                    {UI_12_FONT_ID, UI_12_FONT_ID, UI_12_FONT_ID}};
  const int size = std::min<int>(SETTINGS.homeTextSize, 2);
  const auto& f = SETTINGS.homeFont == 2 ? kUi[size] : SETTINGS.homeFont == 1 ? kSans[size] : kSerif[size];
  uiTarget.setFont(FONT_TEXT, f[0]);
  uiTarget.setFont(FONT_META, f[1]);
  uiTarget.setFont(FONT_TITLE, f[2]);
}

void BookshelfHomeUi::begin(const RecentBook* current, const bool plugins) {
  resetUi();
  applyHomeFonts();
  // The UI host holds six handlers: grid cells ride on SHELF (value
  // GRID_BASE + cell) and the menu's dismiss area on MENU (value 1).
  for (int action = HERO; action <= MENU_ITEM; ++action) app.on(action, &BookshelfHomeUi::onAction, this);
  app.setScreen(&BookshelfHomeUi::screenFn, this);
  coverCache.begin();
  hasPlugins = plugins;
  hasHero = current != nullptr;
  progress = -1;
  minutesLeft = -1;
  chapterMinutesLeft = -1;
  description.clear();
  tags.clear();
  tagCount = 0;
  ratingHalfStars = -1;
  previewing = false;
  selectedBook = -1;
  if (!hasHero) return;
  hero = *current;
  loadHero();
}

namespace {
// The card's description, tags and rating, kept in the book's cache folder
// after the first read, so the card doesn't unzip the book every time Home
// opens or a spine is previewed.
bool loadCachedBlurb(Epub& epub, Epub::Blurb& out) {
  const std::string file = epub.getCachePath() + "/blurb.txt";
  std::string text;
  if (Storage.exists(file.c_str()) && Storage.readFileToString("HOME", file, 16 * 1024, text) &&
      text.rfind("B1\n", 0) == 0) {
    size_t at = 3;
    const auto next = [&](std::string& field) {
      const size_t nl = text.find('\n', at);
      if (nl == std::string::npos) return false;
      field = text.substr(at, nl - at);
      at = nl + 1;
      return true;
    };
    std::string rating, count, subjects;
    if (next(rating) && next(count) && next(out.title) && next(out.author) && next(subjects)) {
      out.ratingHalfStars = atoi(rating.c_str());
      out.subjectCount = strtoul(count.c_str(), nullptr, 10);
      out.subjects.clear();
      size_t a = 0;
      while (a < subjects.size()) {
        size_t b = subjects.find('\x1f', a);
        if (b == std::string::npos) b = subjects.size();
        if (b > a) out.subjects.push_back(subjects.substr(a, b - a));
        a = b + 1;
      }
      out.description = text.substr(at);
      return true;
    }
  }
  if (!epub.loadBlurb(out)) return false;
  if (Storage.exists(epub.getCachePath().c_str())) {
    std::string save = "B1\n" + std::to_string(out.ratingHalfStars) + "\n" + std::to_string(out.subjectCount) + "\n";
    const auto clean = [](std::string v) {
      for (char& c : v)
        if (c == '\n' || c == '\x1f') c = ' ';
      return v;
    };
    save += clean(out.title) + "\n" + clean(out.author) + "\n";
    for (size_t i = 0; i < out.subjects.size(); ++i) {
      if (i) save += '\x1f';
      save += clean(out.subjects[i]);
    }
    save += "\n" + out.description;
    HalFile f;
    if (Storage.openFileForWrite("HOME", file, f)) {
      f.write(reinterpret_cast<const uint8_t*>(save.data()), save.size());
      f.close();
    }
  }
  return true;
}
}  // namespace

void BookshelfHomeUi::loadHero() {
  progress = -1;
  minutesLeft = -1;
  chapterMinutesLeft = -1;
  description.clear();
  tags.clear();
  tagCount = 0;
  ratingHalfStars = -1;
  heroReread = false;
  coversDirty = true;
  if (!hasHero) return;
  progress = loadBookProgress(hero.path);
  minutesLeft = -1;
  chapterMinutesLeft = -1;
  BookPosition position;
  if (progress >= 0 && progress < 100 && loadBookPosition(hero.path, position)) {
    const float speed = std::max(200.0f, readingSpeed::bytesPerMinute());
    minutesLeft = static_cast<int>((position.bookSize - position.bookRead) / speed + 0.5f);
    // Only worth showing when the chapter is a part of the book.
    if (position.chapterSize > 0 && position.chapterSize < position.bookSize * 0.85f)
      chapterMinutesLeft = static_cast<int>((position.chapterSize - position.chapterRead) / speed + 0.5f);
  }
  if (FsHelpers::hasReflowableBookExtension(hero.path)) {
    // Package text for the card; the parser objects are too big for the stack.
    auto epub = makeUniqueNoThrow<Epub>(hero.path, "/.crosspoint");
    auto blurb = makeUniqueNoThrow<Epub::Blurb>();
    if (epub && blurb && loadCachedBlurb(*epub, *blurb)) {
      description = std::move(blurb->description);
      tags = std::move(blurb->subjects);
      tagCount = std::max(blurb->subjectCount, tags.size());
      ratingHalfStars = blurb->ratingHalfStars;
      if (hero.author.empty()) hero.author = std::move(blurb->author);
      if (hero.title.empty() && !blurb->title.empty()) hero.title = std::move(blurb->title);
    }
  }
  // Reading it again: a filled "2ND READ" chip leads the tags.
  heroReread = false;
  if (bookVersions::hasNewChapters(hero.path)) {
    tags.insert(tags.begin(), tr(STR_NEW_CHAPTERS_CHIP));
    ++tagCount;
    heroReread = true;
  } else if (progress >= 0 && progress < 100) {
    const int reads = readHistory::finishCount(hero.path);
    if (reads >= 1) {
      tags.insert(tags.begin(), readHistory::ordinal(reads + 1) + " " + tr(STR_READ_CHIP));
      ++tagCount;
      heroReread = true;
    }
  }
  coversDirty = true;
}

void BookshelfHomeUi::previewBook(const int b) {
  if (b < 0 || b >= static_cast<int>(books.size())) return;
  if (!previewing) {
    savedHasHero = hasHero;
    savedHero = hero;
    previewing = true;
  }
  selectedBook = b;
  hero = RecentBook{books[b].path, books[b].title, "", books[b].coverBmpPath};
  hasHero = true;
  const Epub::IdentityScope oneLookupPerBook;
  loadHero();
  coverCache.invalidate(0);
}

void BookshelfHomeUi::endPreview() {
  if (!previewing) return;
  previewing = false;
  selectedBook = -1;
  hasHero = savedHasHero;
  hero = savedHero;
  loadHero();
  coverCache.invalidate(0);
}

void BookshelfHomeUi::setLibrary(std::vector<Book> library, std::vector<std::string> groupNames) {
  books = std::move(library);
  groups = std::move(groupNames);
  groupKeys = groups;
  folderGroups = groupKeys.size();
  endSelecting();
  loadShelfNames();
  loadCollections();
  if (tabs.empty()) loadTabs();
  page = 0;
  layoutWidth = layoutHeight = 0;  // re-paginate on the next draw
  coversDirty = true;
  // A series number only helps when more than one book of the series is here.
  for (auto& book : books) {
    if (book.series.empty()) continue;
    const auto n = std::count_if(books.begin(), books.end(), [&](const Book& o) { return o.series == book.series; });
    if (n < 2) book.seriesNumber = 0;
  }
  // Series with two or more books here become collections too.
  seriesNames.clear();
  for (const auto& book : books) {
    if (book.series.empty() || std::find(seriesNames.begin(), seriesNames.end(), book.series) != seriesNames.end())
      continue;
    const auto n = std::count_if(books.begin(), books.end(), [&](const Book& o) { return o.series == book.series; });
    // A folder that holds exactly this series already shows it; no second stack.
    bool oneFolder = true;
    size_t inFolderGroup = 0;
    for (const auto& o : books) {
      if (o.group != book.group) continue;
      ++inFolderGroup;
      if (o.series != book.series) oneFolder = false;
    }
    for (const auto& o : books)
      if (o.series == book.series && o.group != book.group) oneFolder = false;
    const bool hasFolder = oneFolder && inFolderGroup == static_cast<size_t>(n);
    if (n >= 2 && !hasFolder) seriesNames.push_back(book.series);
  }
  std::sort(seriesNames.begin(), seriesNames.end(),
            [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
  rebuildGroups();
  recentOrder.clear();
  for (size_t b = 0; b < books.size(); ++b)
    if (books[b].recentRank >= 0) recentOrder.push_back(static_cast<int>(b));
  std::sort(recentOrder.begin(), recentOrder.end(),
            [&](int a, int b) { return books[a].recentRank < books[b].recentRank; });
  selectTab(activeTab);
}

void BookshelfHomeUi::releaseForUpdate() {
  closeRouting();
  endSelecting();
  closeOverlay();
  std::vector<Book>().swap(books);
  std::vector<int>().swap(shelfList);
  std::vector<int>().swap(recentOrder);
  std::vector<UserCollection>().swap(collections);
  collectionsReadable = false;  // emptied, not edited: nothing may save it
  pageStarts.clear();
  pageFaceOut.clear();
  slotBook.fill(-1);
  for (auto& row : rows) row.items.clear();
  layoutWidth = layoutHeight = 0;
}

void BookshelfHomeUi::onAction(const fui::ActionEvent& event, void* user) {
  auto& self = *static_cast<BookshelfHomeUi*>(user);
  self.pendingAction = event.action;
  self.pendingValue = event.value;
  self.hasPending = true;
  self.app.clearTapFlash();
}

void BookshelfHomeUi::screenFn(UiScreen& screen, void* user) { static_cast<BookshelfHomeUi*>(user)->draw(screen); }

int BookshelfHomeUi::spineWidth(const Book& book) const {
  // Thicker spines for bigger files: about 22 px for a short story, up to 40.
  const double kb = std::max<double>(16.0, book.fileSize / 1024.0);
  const int w = 20 + static_cast<int>(std::lround((std::log2(kb) - 6.0) * 3.5));
  return std::clamp(w, 24, 40);
}

Color BookshelfHomeUi::tone(const Color grey) const {
  switch (shading) {
    case Shading::Dither:
      return grey;
    case Shading::TrueGrayBw:
      // Kept for later fast refreshes over the grey frame: as dots.
      return grey;
    case Shading::LsbPlane:
      // Absolute planes: light grey is ink in the LSB plane, dark in the MSB.
      return grey == Color::LightGray ? Color::Black : grey == Color::DarkGray ? Color::White : grey;
    case Shading::MsbPlane:
      return grey == Color::DarkGray ? Color::Black : grey == Color::LightGray ? Color::White : grey;
  }
  return grey;
}

int BookshelfHomeUi::gapBetween(const size_t prev, const bool prevFace, const size_t next, const bool nextFace) const {
  // A wider gap where one collection ends and the next begins, a small one
  // either side of a face-out cover, and spines packed close together.
  if (groupedShelves() && books[prev].group != books[next].group) return GROUP_GAP;
  if (prevFace || nextFace) return FACE_GAP;
  return SPINE_GAP;
}

void BookshelfHomeUi::paginate(const int shelfWidth, const int height) {
  pageStarts.clear();
  pageFaceOut.clear();
  faceW = std::max(24, height * 2 / 3);
  size_t i = 0;
  const size_t n = shelfList.size();
  while (i < n) {
    pageStarts.push_back(static_cast<int>(i));
    std::vector<uint8_t> faces;
    int faceCount = 0;
    for (int row = 0; row < SHELVES && i < n; ++row) {
      int x = 0;
      bool any = false;
      bool prevFace = false;
      while (i < n) {
        const Book& book = books[shelfList[i]];
        // Only favourites and books in progress stand face-out.
        const bool face = (book.favourite || book.reading) && faceCount < MAX_FACE_OUT;
        const int w = face ? faceW : spineWidth(book);
        const int gap = any ? gapBetween(shelfList[i - 1], prevFace, shelfList[i], face) : 0;
        if (any && x + gap + w > shelfWidth) break;
        x += gap + w;
        any = true;
        prevFace = face;
        faces.push_back(face ? 1 : 0);
        if (face) ++faceCount;
        ++i;
      }
    }
    pageFaceOut.push_back(std::move(faces));
  }
  if (pageStarts.empty()) pageStarts.push_back(0), pageFaceOut.emplace_back();
  page = std::clamp(page, 0, pageCount() - 1);
}

void BookshelfHomeUi::pageBy(const int delta) {
  int& current = viewPage();
  const int next = std::clamp(current + delta, 0, std::max(0, viewPageCount() - 1));
  if (next == current) return;
  current = next;
  coversDirty = true;
  coverCache.invalidate();
}

void BookshelfHomeUi::refreshCoverPaths() {
  coverCache.invalidate();
  for (size_t slot = 0; slot < coverPaths.size(); ++slot) {
    coverPaths[slot].clear();
    if (slot == 0) {
      if (hasHero && !hero.coverBmpPath.empty() && heroCoverH > 0)
        coverPaths[0] = UITheme::getCoverThumbPath(hero.coverBmpPath, thumbHeight(heroCoverH));
      continue;
    }
    const int b = slotBook[slot];
    if (b >= 0 && b < static_cast<int>(books.size()) && !books[b].coverBmpPath.empty() && faceCoverH > 0)
      coverPaths[slot] = UITheme::getCoverThumbPath(books[b].coverBmpPath, thumbHeight(faceCoverH));
  }
}

bool BookshelfHomeUi::loadCovers(const std::function<void(RecentBook&, int)>& load) {
  if (!coversDirty) return false;
  if (hasHero && heroCoverH > 0) load(hero, thumbHeight(heroCoverH));
  for (size_t slot = 1; slot < slotBook.size(); ++slot) {
    const int b = slotBook[slot];
    if (b < 0 || b >= static_cast<int>(books.size()) || faceCoverH <= 0) continue;
    RecentBook entry{books[b].path, books[b].title, "", books[b].coverBmpPath};
    load(entry, thumbHeight(faceCoverH));
    books[b].coverBmpPath = entry.coverBmpPath;
  }
  coversDirty = false;
  refreshCoverPaths();
  return true;
}

bool BookshelfHomeUi::paintCover(const fui::Rect r, const size_t slot) {
  coverCache.setImagePlane(shading == Shading::LsbPlane   ? GfxRenderer::GRAYSCALE_LSB
                          : shading == Shading::MsbPlane ? GfxRenderer::GRAYSCALE_MSB
                                                         : GfxRenderer::BW);
  const bool painted = slot < coverPaths.size() && coverCache.paint(r, slot, coverPaths[slot]);
  coverCache.setImagePlane(GfxRenderer::BW);
  return painted;
}

// ---------------------------------------------------------------------------

namespace {
// The time for the home screen clock, or empty when the clock is off or unset.
std::string homeClockText() {
  char clock[16] = "";
  if (SETTINGS.homeClock == 0 || !halClock.isAvailable() ||
      !halClock.formatTime(clock, sizeof(clock), SETTINGS.clock12Hour(), SETTINGS.clockShowAmPm()))
    return std::string();
  return clock;
}
}  // namespace

void BookshelfHomeUi::draw(UiScreen& screen) {
  coverCache.prepare();
  const int W = renderer.getScreenWidth();
  const int H = renderer.getScreenHeight();
  spots.clear();
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, usesFocus());
  const int corner = BoardConfig::ACTIVE.cornerRadius;
  const int left = std::max<int>(safe.x, corner / 2) + 10;
  const int right = std::min<int>(safe.x + safe.width, W - corner / 2) - 10;
  const std::string clockText = homeClockText();
  shownClock = clockText;
  // "Top of screen": a slim status line above the Now Reading card.
  const bool clockOnTop = SETTINGS.homeClock == 1 && !clockText.empty();
  const int top = safe.y + 14 + (clockOnTop ? 20 : 0);
  if (clockOnTop) {
    auto& t0 = screen.target();
    const int slh0 = t0.lineHeight(FONT_UI_SMALL);
    t0.text(rect(0, safe.y + 4, W, slh0), clockText.c_str(), style(FONT_UI_SMALL, 1, fui::TextAlign::Center, true));
  }
  const int bottom = std::min<int>(safe.y + safe.height, H - BoardConfig::ACTIVE.bottomCornerRadius / 3) - 4;
  const int width = right - left;

  const int heroH = std::max(170, H * 34 / 100 - (clockOnTop ? 20 : 0));
  const int tabsH = 42;
  const int pagerH = 44;
  const fui::Rect heroRect = rect(left, top, width, heroH);
  const fui::Rect tabsRect = rect(left + 6, top + heroH + 14, width - 12, tabsH);
  const fui::Rect pagerRect = rect(left, bottom - pagerH, width, pagerH);
  shelvesRect = rect(left + 4, tabsRect.bottom() + 12, width - 8, pagerRect.y - tabsRect.bottom() - 16);

  // Layout depends on the shelf size; recompute when it changes.
  const int rowH = shelvesRect.height / SHELVES;
  const int bookH = std::max(60, rowH - PLANK_HEIGHT - LABEL_HEIGHT - 12);
  if (layoutWidth != shelvesRect.width || layoutHeight != bookH) {
    layoutWidth = shelvesRect.width;
    layoutHeight = bookH;
    spineH = bookH;
    paginate(shelvesRect.width, bookH);
    coversDirty = true;
  }


  if (hasHero) {
    drawHero(screen, heroRect);
  } else {
    drawEmptyHero(screen, heroRect);
  }
  drawTabs(screen, tabsRect);
  if (view == View::Shelves) {
    drawShelves(screen, shelvesRect);
  } else {
    drawGrid(screen, shelvesRect);
  }
  if (selecting) {
    drawSelectBar(screen, pagerRect);
  } else {
    drawPager(screen, pagerRect);
  }
  if (overlayOpen()) {
    overlayHits = true;
    // Menus keep clear of the button labels where there are any.
    const int OH = usesFocus() ? std::min(H, safe.y + safe.height) : H;
    // A tap anywhere outside the open menu or panel closes it (the calendar
    // fills the screen and has its own Close button).
    addHit(screen, rect(0, 0, W, H), calendarOpen ? MENU_ITEM : MENU, calendarOpen ? 39 : 1,
           fui::InputDefault | fui::InputLongPress);
    if (calendarOpen) {
      if (calDay != 0) {
        drawDay(screen, rect(0, 0, W, OH));
      } else {
        drawCalendar(screen, rect(0, 0, W, OH));
      }
    }
    if (menuOpen) drawMenu(screen, pagerRect);
    if (tabEdit >= 0 && pick == Pick::None) drawTabEditor(screen, rect(0, 0, W, OH));
    if (pick != Pick::None) drawPicker(screen, rect(0, 0, W, OH));
    if (groupMenu >= 0) drawGroupMenu(screen, rect(0, 0, W, OH));
    if (letterOpen) drawLetters(screen, rect(0, 0, W, OH));
    if (bookMenu >= 0 && !infoOpen) drawBookMenu(screen, rect(0, 0, W, OH));
    if (infoOpen) drawBookInfo(screen, rect(left, top, width, bottom - top));
    overlayHits = false;
  }
  if (usesFocus()) settleFocus();
}

void BookshelfHomeUi::drawEmptyHero(UiScreen& screen, const fui::Rect r) {
  auto& t = screen.target();
  const int lh = t.lineHeight(FONT_TITLE);
  t.text(rect(r.x, r.y + r.height / 2 - lh, r.width, lh), tr(STR_NO_OPEN_BOOK),
         style(FONT_TITLE, 1, fui::TextAlign::Center));
  const int lh2 = t.lineHeight(FONT_META);
  t.text(rect(r.x, r.y + r.height / 2 + 4, r.width, lh2), tr(STR_SHELF_EMPTY),
         style(FONT_META, 1, fui::TextAlign::Center));
}

void BookshelfHomeUi::drawSeriesBadge(UiScreen& screen, const fui::Rect cover, const Book& book) {
  if (book.seriesNumber == 0) return;
  auto& t = screen.target();
  char num[6];
  snprintf(num, sizeof(num), "%u", book.seriesNumber);
  const int lh = t.lineHeight(FONT_UI_SMALL);
  const int w = std::max(lh + 4, t.measureText(FONT_UI_SMALL, num, style(FONT_UI_SMALL)).width + 10);
  const int x = cover.x + 4, y = cover.y + 4;
  renderer.fillRoundedRect(x, y, w, lh + 4, (lh + 4) / 2, Color::Black);
  t.text(rect(x, y + 2, w, lh), num, white(style(FONT_UI_SMALL, 1, fui::TextAlign::Center)));
}

void BookshelfHomeUi::addHit(UiScreen& screen, const fui::Rect r, const int action, const int value,
                             const uint16_t mask) {
  // While a menu or panel is open only its own controls take taps.
  if (overlayOpen() && !overlayHits) return;
  if (usesFocus()) addSpot(r, action, value, (mask & fui::InputLongPress) != 0);
  screen.frame().hit(r, static_cast<fui::ActionId>(action), static_cast<int16_t>(value), mask);
}

bool BookshelfHomeUi::usesFocus() { return !BoardConfig::hasTouch(); }

bool BookshelfHomeUi::FocusSpot::isBook() const { return action == SHELF; }

int BookshelfHomeUi::overlayLayer() const {
  if (!overlayOpen()) return 0;
  return 1 + (menuOpen ? 1 : 0) + (calendarOpen ? 2 : 0) + (calDay != 0 ? 4 : 0) + (bookMenu >= 0 ? 8 : 0) +
         (infoOpen ? 16 : 0) + (tabEdit >= 0 ? 32 : 0) + (static_cast<int>(pick) * 64) + (groupMenu >= 0 ? 2048 : 0) +
         (letterOpen ? 4096 : 0);
}

void BookshelfHomeUi::addSpot(const fui::Rect r, const int action, const int value, const bool hold, const int book) {
  // Not places to stop at: the screen behind a menu, a card's empty space, the
  // jump-to-end arrows and the shelf name tags.
  if (r.width >= renderer.getScreenWidth() && r.height >= renderer.getScreenHeight()) return;
  if (action == MENU_ITEM && (value == 57 || value == 39)) return;
  if (action == PAGER && (value == 0 || value == 3)) return;
  if (action == TAB && value >= LABEL_BASE) return;
  if (action == SHELF && value < SHELVES && book < 0) {
    // A shelf: one stop for each book on it.
    for (const auto& item : rows[value].items)
      addSpot(rect(item.x, rows[value].base - item.height, item.width, item.height), action, value, hold, item.book);
    return;
  }
  if (action == MENU_ITEM && value == 33) {
    // The month: one stop for each day with reading.
    for (size_t d = 0; d < calDays.size(); ++d) {
      if (calDays[d].seconds < 60) continue;
      const int cell = calFirst + static_cast<int>(d);
      spots.push_back(FocusSpot{rect(calGX + cell % 7 * calCellW, calGY + cell / 7 * calCellH, calCellW, calCellH), action,
                                value, static_cast<int>(d), false});
    }
    return;
  }
  if (action == TAB) tabsY = r.y, tabsHeight = r.height;
  spots.push_back(FocusSpot{r, action, value, book, hold});
}

void BookshelfHomeUi::settleFocus() {
  // Rows top to bottom (things on a row share their lower edge), then left to right.
  constexpr int SAME_ROW = 14;
  std::stable_sort(spots.begin(), spots.end(),
                   [](const FocusSpot& a, const FocusSpot& b) { return a.rect.bottom() < b.rect.bottom(); });
  for (size_t i = 0; i < spots.size();) {
    size_t j = i + 1;
    while (j < spots.size() && spots[j].rect.bottom() - spots[i].rect.bottom() <= SAME_ROW) ++j;
    std::stable_sort(spots.begin() + i, spots.begin() + j,
                     [](const FocusSpot& a, const FocusSpot& b) { return a.rect.x < b.rect.x; });
    i = j;
  }
  framed = fui::Rect{};
  const int layer = overlayLayer();
  if (layer != focusLayer) {
    if (focusLayer == 0) focusUnder = focus;
    // A menu starts on its first line; closing it goes back to where you were.
    focus = layer == 0 ? focusUnder : spots.empty() ? FocusSpot{} : spots.front();
    focusLayer = layer;
  }
  if (spots.empty()) return;
  const FocusSpot* at = nullptr;
  if (focusWant == FocusWant::FirstBook) {
    for (const auto& s : spots)
      if (s.isBook()) { at = &s; break; }
  } else if (focusWant == FocusWant::LastBook) {
    for (const auto& s : spots)
      if (s.isBook()) at = &s;
  }
  focusWant = FocusWant::Keep;
  if (!at)
    for (const auto& s : spots)
      if (s.same(focus)) { at = &s; break; }
  if (!at) {
    // What it was on is gone: the nearest thing to it, or the card to begin with.
    const auto mid = [](const fui::Rect& r) { return std::pair<int, int>{r.x + r.width / 2, r.bottom()}; };
    int best = INT32_MAX;
    const auto from = mid(focus.rect);
    for (const auto& s : spots) {
      const auto to = mid(s.rect);
      const int d = std::abs(to.first - from.first) + 3 * std::abs(to.second - from.second);
      if (d < best) best = d, at = &s;
    }
    if (focus.rect.width == 0) at = &spots.front();
  }
  focus = *at;
  framed = focus.rect;
  flipFrame(framed);
}

void BookshelfHomeUi::flipFrame(const fui::Rect r) const {
  // Flipping the pixels shows on black, white and dots alike, and doing it
  // again takes the frame away.
  if (r.width <= 0) return;
  constexpr int T = 4;
  // Tabs and menu lines touch each other, so their frame sits inside.
  if ((r.y == tabsY && r.height == tabsHeight) || (focusLayer > 0 && r.width > r.height * 2)) {
    const int x = r.x + 5, y = r.y + 5, w = r.width - 9, h = r.height - 10;
    renderer.invertRect(x, y, w, 3);
    renderer.invertRect(x, y + h - 3, w, 3);
    renderer.invertRect(x, y + 3, 3, h - 6);
    renderer.invertRect(x + w - 3, y + 3, 3, h - 6);
    return;
  }
  const int x = std::max(0, r.x - T), y = std::max(0, r.y - T);
  const int x1 = std::min(renderer.getScreenWidth(), r.x + r.width + T);
  const int y1 = std::min(renderer.getScreenHeight(), r.y + r.height + T);
  renderer.invertRect(x, y, x1 - x, T);
  renderer.invertRect(x, y1 - T, x1 - x, T);
  renderer.invertRect(x, y + T, T, y1 - y - 2 * T);
  renderer.invertRect(x1 - T, y + T, T, y1 - y - 2 * T);
}

void BookshelfHomeUi::moveFocusFrame() {
  flipFrame(framed);
  framed = focus.rect;
  flipFrame(framed);
}

BookshelfHomeUi::Result BookshelfHomeUi::pollButtons(const MappedInputManager& input, bool& press, bool& hold) {
  using Button = MappedInputManager::Button;
  Result result;
  if (spots.empty()) return result;
  // A hold acts while the button is still down, and then ignores letting go.
  if (focus.hold && input.wasLongPressed(Button::Confirm, 600)) {
    press = hold = true;
    return result;
  }
  if (input.wasReleased(Button::Confirm)) {
    press = true;
    return result;
  }
  const int dx = input.wasReleased(Button::Right) ? 1 : input.wasReleased(Button::Left) ? -1 : 0;
  const int dy = input.wasReleased(Button::Down) ? 1 : input.wasReleased(Button::Up) ? -1 : 0;
  if (dx == 0 && dy == 0) return result;
  const int n = static_cast<int>(spots.size());
  int at = 0;
  for (int i = 0; i < n; ++i)
    if (spots[i].same(focus)) at = i;
  const auto sameRow = [&](int a, int b) { return std::abs(spots[a].rect.bottom() - spots[b].rect.bottom()) <= 14; };
  int to = at;
  if (dx != 0) {
    const int next = at + dx;
    const bool book = spots[at].isBook();
    if (next >= 0 && next < n && (sameRow(at, next) || (book && spots[next].isBook()))) {
      to = next;  // along the row, and from one shelf on to the next
    } else if (book && !overlayOpen() && viewPage() + dx >= 0 && viewPage() + dx < viewPageCount()) {
      pageBy(dx);
      focusWant = dx > 0 ? FocusWant::FirstBook : FocusWant::LastBook;
      result.command = Command::Redraw;
      return result;
    } else {
      // Round to the row's other end.
      while (to - dx >= 0 && to - dx < n && sameRow(at, to - dx)) to -= dx;
    }
  } else {
    int row = at;
    while (row >= 0 && row < n && sameRow(at, row)) row += dy;
    if (row < 0) row = n - 1;
    if (row >= n) row = 0;
    const int mid = spots[at].rect.x + spots[at].rect.width / 2;
    int best = INT32_MAX;
    for (int i = 0; i < n; ++i) {
      if (!sameRow(row, i)) continue;
      // Inside it, or how far outside it.
      const auto& r = spots[i].rect;
      const int d = mid < r.x ? r.x - mid : mid > r.x + r.width ? mid - r.x - r.width : 0;
      if (d < best) best = d, to = i;
    }
  }
  if (to == at) return result;
  focus = spots[to];
  result.command = Command::FocusMove;
  return result;
}

void BookshelfHomeUi::drawHeart(UiScreen& screen, const int cx, const int cy, const int r) {
  // Two full round lobes that overlap, over a short soft point.
  auto& t = screen.target();
  const int lobe = std::max(3, (r * 3 + 2) / 5);
  const int lx = cx - lobe + 1;
  const int rx = cx + lobe - 1;
  const int ly = cy - r / 3;
  renderer.fillRoundedRect(lx - lobe, ly - lobe, 2 * lobe, 2 * lobe, lobe, Color::Black);
  renderer.fillRoundedRect(rx - lobe, ly - lobe, 2 * lobe, 2 * lobe, lobe, Color::Black);
  const int side = ly + lobe / 3;
  t.triangle(fui::Point{static_cast<int16_t>(lx - lobe + 1), static_cast<int16_t>(side)},
             fui::Point{static_cast<int16_t>(rx + lobe - 1), static_cast<int16_t>(side)},
             fui::Point{static_cast<int16_t>(cx), static_cast<int16_t>(cy + r - 1)},
             fui::Paint::solid(fui::Color::Black));
  renderer.fillRect(lx, ly, rx - lx, lobe, true);
}

void BookshelfHomeUi::drawStar(UiScreen& screen, const int cx, const int cy, const int r, const bool filled) {
  // Five-point star: points at radius r, inner corners at r * 0.42.
  fui::Point outer[5];
  fui::Point inner[5];
  for (int i = 0; i < 5; ++i) {
    const double a = -M_PI / 2 + i * 2 * M_PI / 5;
    const double b = a + M_PI / 5;
    outer[i] = fui::Point{static_cast<int16_t>(cx + std::lround(r * std::cos(a))),
                          static_cast<int16_t>(cy + std::lround(r * std::sin(a)))};
    inner[i] = fui::Point{static_cast<int16_t>(cx + std::lround(r * 0.42 * std::cos(b))),
                          static_cast<int16_t>(cy + std::lround(r * 0.42 * std::sin(b)))};
  }
  auto& t = screen.target();
  const auto ink = fui::Paint::solid(fui::Color::Black);
  if (filled) {
    const fui::Point c{static_cast<int16_t>(cx), static_cast<int16_t>(cy)};
    for (int i = 0; i < 5; ++i) {
      t.triangle(outer[i], inner[i], inner[(i + 4) % 5], ink);
      t.triangle(c, inner[i], inner[(i + 4) % 5], ink);
    }
  } else {
    for (int i = 0; i < 5; ++i) {
      t.line(outer[i], inner[i], 1, ink);
      t.line(inner[i], outer[(i + 1) % 5], 1, ink);
    }
  }
}

void BookshelfHomeUi::drawHero(UiScreen& screen, const fui::Rect r) {
  auto& t = screen.target();
  addHit(screen, r, HERO, 0, fui::InputDefault | fui::InputLongPress);

  // Cover with a soft drop shadow.
  const int coverH = r.height - 8;
  const int coverW = coverH * 2 / 3;
  heroCoverH = coverH;
  const fui::Rect cover = rect(r.x + 2, r.y + 2, coverW, coverH);
  renderer.fillRectDither(cover.x + 5, cover.y + 6, coverW, coverH, tone(Color::DarkGray));
  renderer.fillRect(cover.x, cover.y, coverW, coverH, false);
  paintCover(cover, 0);
  const int x = cover.right() + 20;
  const int w = r.right() - x;
  int y = r.y;

  // "In the card": the time in the card's top-right corner, the title beside it.
  int titleW = w;
  if (SETTINGS.homeClock == 3 && !shownClock.empty()) {
    const auto cst = style(FONT_UI_SMALL, 1, fui::TextAlign::Right, true);
    const int cw = t.measureText(FONT_UI_SMALL, shownClock.c_str(), cst).width;
    t.text(rect(r.right() - cw - 2, y + 2, cw + 2, t.lineHeight(FONT_UI_SMALL)), shownClock.c_str(), cst);
    titleW = w - cw - 12;
  }
  // Title: one line if it fits, else two.
  const int titleLh = t.lineHeight(FONT_TITLE);
  const bool longTitle = t.measureText(FONT_TITLE, hero.title.c_str(), style(FONT_TITLE)).width > titleW;
  const int titleLines = longTitle ? 2 : 1;
  t.text(rect(x, y, titleW, titleLh * titleLines), hero.title.c_str(), style(FONT_TITLE, titleLines));
  y += titleLh * titleLines + 2;

  const int metaLh = t.lineHeight(FONT_META);
  const int textLh = t.lineHeight(FONT_TEXT);
  if (!hero.author.empty() || ratingHalfStars >= 0) {
    // Author, then the calibre rating as stars on the same line.
    const int r2 = textLh / 3;
    const int starsW = ratingHalfStars >= 0 ? 5 * (r2 * 2 + 4) + 8 : 0;
    const int authorW = std::min<int>(w - starsW, t.measureText(FONT_META, hero.author.c_str(), style(FONT_META)).width);
    if (!hero.author.empty()) t.text(rect(x, y, authorW, metaLh), hero.author.c_str(), style(FONT_META));
    if (ratingHalfStars >= 0) {
      const int sx = x + (hero.author.empty() ? 0 : authorW + 12);
      for (int i = 0; i < 5; ++i) {
        drawStar(screen, sx + r2 + i * (r2 * 2 + 4), y + metaLh / 2, r2, ratingHalfStars >= (i + 1) * 2 - 1);
      }
    }
    y += metaLh;
  }

  // Bottom-up: progress row on the cover's baseline, tag chips above it.
  const int progressY = cover.bottom() - metaLh;
  const int chipH = textLh + 2;
  int descBottom = progressY - 10;
  if (!tags.empty()) {
    const int chipY = progressY - 8 - chipH;
    descBottom = chipY - 3;
    int cx = x;
    const auto chipWidth = [&](const std::string& s) {
      return t.measureText(FONT_TEXT, s.c_str(), style(FONT_TEXT)).width + 22;
    };
    char more[8];
    for (size_t i = 0; i < tags.size(); ++i) {
      const std::string label = upper(tags[i]);
      const int cw = i == 0 && heroReread ? std::min(chipWidth(label), w) : std::min(chipWidth(label), w * 2 / 3);
      snprintf(more, sizeof(more), "+%u", static_cast<unsigned>(tagCount - i - 1));
      const int reserve = i + 1 < tagCount ? chipWidth(more) + 6 : 0;
      if (cx + cw + reserve > x + w && i > 0) {
        snprintf(more, sizeof(more), "+%u", static_cast<unsigned>(tagCount - i));
        const int mw = chipWidth(more);
        renderer.drawRoundedRect(cx, chipY, mw, chipH, 2, 10, true);
        t.text(rect(cx, chipY + 1, mw, textLh), more, style(FONT_TEXT, 1, fui::TextAlign::Center));
        break;
      }
      if (i == 0 && heroReread) {
        renderer.fillRoundedRect(cx, chipY, cw, chipH, 10, Color::Black);
        t.text(rect(cx + 10, chipY + 1, cw - 20, textLh), label.c_str(),
               white(style(FONT_TEXT, 1, fui::TextAlign::Center)));
      } else {
        renderer.drawRoundedRect(cx, chipY, cw, chipH, 2, 10, true);
        t.text(rect(cx + 10, chipY + 1, cw - 20, textLh), label.c_str(), style(FONT_TEXT, 1, fui::TextAlign::Center));
      }
      cx += cw + 6;
      if (i + 1 == tags.size() && tagCount > tags.size()) {
        snprintf(more, sizeof(more), "+%u", static_cast<unsigned>(tagCount - tags.size()));
        const int mw = chipWidth(more);
        renderer.drawRoundedRect(cx, chipY, mw, chipH, 2, 10, true);
        t.text(rect(cx, chipY + 1, mw, textLh), more, style(FONT_TEXT, 1, fui::TextAlign::Center));
      }
    }
  }

  // As much of the blurb as fits.
  const int lines = std::clamp((descBottom - y) / textLh, 0, 4);
  if (lines > 0 && !description.empty() && SETTINGS.homeDescription) {
    t.text(rect(x, y, w, textLh * lines), description.c_str(), style(FONT_TEXT, static_cast<uint8_t>(lines)));
  }

  // Progress: percent, rounded bar, then the time.
  char pct[8] = "";
  snprintf(pct, sizeof(pct), "%d%%", std::max(0, progress));
  // At the end of the bar: time left in the book (h:mm) at the measured speed.
  char clock[12] = "";
  if (minutesLeft >= 0) snprintf(clock, sizeof(clock), "%d:%02d", minutesLeft / 60, minutesLeft % 60);
  const int pctW = pct[0] ? t.measureText(FONT_META, pct, style(FONT_META)).width + 12 : 0;
  const int clockW = clock[0] ? t.measureText(FONT_META, clock, style(FONT_META)).width + 12 : 0;
  if (pct[0]) t.text(rect(x, progressY, pctW, metaLh), pct, style(FONT_META));
  if (clock[0]) t.text(rect(r.right() - clockW + 12, progressY, clockW, metaLh), clock, style(FONT_META));
  const int barX = x + pctW;
  const int barW = r.right() - clockW - barX;
  const int barH = 16;
  const int barY = progressY + (metaLh - barH) / 2 + 2;
  if (barW > 20) {
    renderer.drawRoundedRect(barX, barY, barW, barH, 2, barH / 2, true);
    const int fillW = progress > 0 ? std::max(barH, (barW - 6) * progress / 100) : 0;
    if (fillW > 0) renderer.fillRoundedRect(barX + 3, barY + 3, fillW, barH - 6, (barH - 6) / 2, tone(Color::DarkGray));
  }
}

void BookshelfHomeUi::drawTabs(UiScreen& screen, const fui::Rect r) {
  auto& t = screen.target();
  const auto shown = visibleTabs();
  const int n = static_cast<int>(shown.size());
  std::vector<std::string> labels;
  for (const int i : shown) labels.push_back(upper(tabLabel(tabs[i])));
  // More tabs: narrower icon cells and padding, so names stay readable.
  const int iconCell = n > 3 ? r.height : r.height + 12;
  const int textSpace = r.width - 2 * iconCell;
  const auto st = style(FONT_UI_SMALL, 1, fui::TextAlign::Center);
  const auto measure = [&](const std::string& x) { return t.measureText(FONT_UI_SMALL, x.c_str(), st).width; };
  // Long names are trimmed (with an ellipsis) until every tab fits.
  const int minPad = n > 3 ? 8 : 14;
  for (int guard = 0; guard < 200; ++guard) {
    int total = 0, widest = -1;
    for (int i = 0; i < n; ++i) {
      total += measure(labels[i]) + minPad;
      if (widest < 0 || measure(labels[i]) > measure(labels[widest])) widest = i;
    }
    if (total <= textSpace || widest < 0 || labels[widest].size() <= 2) break;
    std::string& x = labels[widest];
    const bool hasDots = x.size() >= 3 && x.compare(x.size() - 3, 3, "\xE2\x80\xA6") == 0;
    if (hasDots) x.resize(x.size() - 3);
    popUtf8(x);
    x += "\xE2\x80\xA6";
  }
  std::vector<int> cells(n + 2);
  cells[0] = cells[n + 1] = iconCell;
  int total = 0;
  for (int i = 0; i < n; ++i) total += measure(labels[i]);
  const int pad = n > 0 ? std::max(minPad, (textSpace - total) / n) : 0;
  int used = 0;
  for (int i = 0; i < n; ++i) {
    cells[i + 1] = measure(labels[i]) + pad;
    used += cells[i + 1];
  }
  if (n > 0) cells[n] += textSpace - used;  // the last tab takes any slack

  renderer.drawRect(r.x, r.y, r.width, r.height, 2, true);
  int x = r.x;
  for (int i = 0; i < n + 2; ++i) {
    const fui::Rect cell = rect(x, r.y, cells[i], r.height);
    if (i > 0) renderer.fillRect(x, r.y, 2, r.height, true);
    if (i >= 1 && i <= n) {
      const bool on = shown[i - 1] == activeTab;
      if (on) renderer.fillRect(cell.x, cell.y, cell.width, cell.height, true);
      t.text(rect(cell.x, cell.y + (cell.height - t.lineHeight(FONT_UI_SMALL)) / 2, cell.width,
                  t.lineHeight(FONT_UI_SMALL)),
             labels[i - 1].c_str(), on ? white(st) : st);
      // Tap to show the tab; hold to edit it.
      addHit(screen, cell, TAB, 1 + shown[i - 1], fui::InputDefault | fui::InputLongPress);
    } else if (i == 0) {
      renderer.drawIcon(BookIcon, cell.x + (cell.width - 32) / 2, cell.y + (cell.height - 32) / 2, 32);
      addHit(screen, cell, TAB, 0);
    } else {
      t.bitmap(rect(cell.x + (cell.width - 32) / 2, cell.y + (cell.height - 32) / 2, 32, 32),
               fui::bitmapFromIcon(icon_search_32), fui::BitmapMode::Center);
      addHit(screen, cell, TAB, SEARCH_TAB);
    }
    x += cells[i];
  }
}

void BookshelfHomeUi::drawPlank(const fui::Rect r) {
  // Top surface, front board, underside line, and two brackets.
  renderer.fillRectDither(r.x + 3, r.y, r.width - 6, 5, tone(Color::LightGray));
  renderer.fillRect(r.x, r.y + 5, r.width, 2, true);
  renderer.fillRectDither(r.x, r.y + 7, r.width, r.height - 9, tone(Color::DarkGray));
  renderer.fillRect(r.x, r.y + r.height - 2, r.width, 2, true);
}

void BookshelfHomeUi::drawSpine(UiScreen& screen, const Item& item, const int16_t base) {
  auto& t = screen.target();
  const Book& book = books[item.book];
  const int x = item.x;
  const int w = item.width;
  const int h = item.height;
  const int y = base - h;
  const uint32_t hash = hashOf(book.path);
  // Five bindings: black, dark weave, black with gilt rules, light weave,
  // and white. Light bindings are lettered in black.
  const int shade = static_cast<int>(hash % 5);
  const bool light = shade >= 3;

  if (shade == 1) {
    renderer.fillRectDither(x, y, w, h, tone(Color::DarkGray));
  } else if (shade == 3) {
    renderer.fillRectDither(x, y, w, h, tone(Color::LightGray));
  } else if (shade == 4) {
    renderer.fillRect(x, y, w, h, false);
    // Printed bands near the head and foot.
    renderer.fillRect(x, base - 12, w, 6, true);
  } else {
    renderer.fillRect(x, y, w, h, true);
  }
  // Page block seen from above, with fine page edges.
  const int block = std::clamp(w * 2 / 3, 12, 20);
  renderer.fillRect(x + 2, y + 2, w - 4, block, false);
  for (int px = x + 4; px < x + w - 3; px += 3) renderer.drawLine(px, y + 3, px, y + block, true);
  renderer.fillRect(x, y + block + 2, w, 2, true);
  renderer.drawRect(x, y, w, h, true);

  int textTop = y + block + 8;
  if (book.recent) {
    // Bookmark ribbon for books you have opened.
    const int bw = std::min(12, w - 10);
    const int bx = x + (w - bw) / 2;
    renderer.fillRect(bx, y + block + 4, bw, 12, light);
    t.triangle(fui::Point{static_cast<int16_t>(bx), static_cast<int16_t>(y + block + 16)},
               fui::Point{static_cast<int16_t>(bx + bw), static_cast<int16_t>(y + block + 16)},
               fui::Point{static_cast<int16_t>(bx + bw / 2), static_cast<int16_t>(y + block + 11)},
               fui::Paint::solid(light ? fui::Color::White : fui::Color::Black));
    textTop = y + block + 22;
  }
  if (shade == 2) {
    // Thin gilt rules near the foot of the spine.
    renderer.fillRect(x + 3, base - 14, w - 6, 1, false);
    renderer.fillRect(x + 3, base - 10, w - 6, 1, false);
  }
  int textBottom = base - (shade == 2 ? 17 : shade == 4 ? 16 : 6);
  if (book.finished || book.progress >= 100) {
    // Read: a tick in a small circle near the foot of the spine.
    // Dark bindings get a white circle with a black tick, no label behind it;
    // light ones keep a black circle with a white tick on a white label.
    const int sr = std::min(7, (w - 8) / 2);
    const int cy = textBottom - sr - 2;
    const int cx = x + w / 2;
    const bool dark = !light;
    if (!dark) renderer.fillRect(x + 2, cy - sr - 3, w - 4, sr * 2 + 6, false);
    renderer.fillRoundedRect(cx - sr, cy - sr, sr * 2 + 1, sr * 2 + 1, sr, dark ? Color::White : Color::Black);
    renderer.drawLine(cx - sr / 2 - 1, cy, cx - 1, cy + sr / 2, 2, dark);
    renderer.drawLine(cx - 1, cy + sr / 2, cx + sr / 2 + 1, cy - sr / 2, 2, dark);
    textBottom = cy - sr - 6;
  }
  if (book.favourite) {
    // Star near the foot of the spine.
    const int sr = std::min(7, (w - 8) / 2);
    const int cy = textBottom - sr - 2;
    renderer.fillRect(x + 2, cy - sr - 3, w - 4, sr * 2 + 6, false);
    drawHeart(screen, x + w / 2, cy + 1, sr);
    textBottom = cy - sr - 6;
  }
  const int lh = t.lineHeight(FONT_SPINE);
  if (w >= lh - 4) {
    // Lettered top-to-bottom, like a real spine.
    const int gfxLh = renderer.getLineHeight(EBG_9_FONT_ID);
    const std::string title = renderer.truncatedText(EBG_9_FONT_ID, book.title.c_str(), textBottom - textTop);
    const int tx = x + (w - gfxLh) / 2;
    if ((shade == 1 || shade == 3) && !trueGray()) {
      // Dot-pattern cloth: a plain label behind the title keeps it legible.
      const int len = renderer.getTextWidth(EBG_9_FONT_ID, title.c_str());
      const int px = std::max(x + 3, tx - 3);
      const int pw = std::min(x + w - 3, tx + gfxLh + 3) - px;
      const int ph = std::min(textBottom - textTop, len) + 8;
      renderer.fillRect(px, textTop - 4, pw, ph, shade == 1);
      if (shade == 3) renderer.drawRect(px, textTop - 4, pw, ph, true);
    }
    renderer.drawTextRotatedDown(EBG_9_FONT_ID, tx, textTop, title.c_str(), light);
  }
  if (selecting) drawSelectMark(x + w / 2, base - 16, isSelected(item.book));
}

void BookshelfHomeUi::drawFaceOut(UiScreen& screen, const Item& item, const int16_t base) {
  const fui::Rect cover = rect(item.x, base - item.height, item.width, item.height);
  renderer.fillRect(cover.right(), cover.y + 4, 4, cover.height - 4, true);
  renderer.fillRect(cover.x, cover.y, cover.width, cover.height, false);
  paintCover(cover, item.slot);
  if (books[item.book].finished || books[item.book].progress >= 100) drawReadBadge(cover.x + 13, cover.bottom() - 13);
  if (books[item.book].favourite) {
    // Star badge in the top corner.
    const int cx = cover.right() - 13;
    const int cy = cover.y + 13;
    renderer.fillRoundedRect(cx - 11, cy - 11, 22, 22, 11, Color::White);
    renderer.drawRoundedRect(cx - 11, cy - 11, 22, 22, 1, 11, true);
    drawHeart(screen, cx, cy, 5);
  }
  if (selecting) drawSelectMark(cover.x + cover.width / 2, cover.y + cover.height / 2, isSelected(item.book));
}

// Select mode: an empty ring, or a filled one with a tick.
void BookshelfHomeUi::drawSelectMark(const int cx, const int cy, const bool on) const {
  const int r = 11;
  renderer.fillRoundedRect(cx - r - 2, cy - r - 2, 2 * r + 4, 2 * r + 4, r + 2, Color::White);
  if (on) {
    renderer.fillRoundedRect(cx - r, cy - r, 2 * r, 2 * r, r, Color::Black);
    renderer.drawLine(cx - 5, cy, cx - 1, cy + 4, 2, false);
    renderer.drawLine(cx - 1, cy + 4, cx + 6, cy - 4, 2, false);
  } else {
    renderer.drawRoundedRect(cx - r, cy - r, 2 * r, 2 * r, 2, r, true);
  }
}

bool BookshelfHomeUi::isSelected(const int b) const {
  return std::find(selected.begin(), selected.end(), b) != selected.end();
}

void BookshelfHomeUi::toggleSelected(const int b) {
  const auto it = std::find(selected.begin(), selected.end(), b);
  if (it == selected.end()) {
    selected.push_back(b);
  } else {
    selected.erase(it);
  }
}

void BookshelfHomeUi::endSelecting() {
  selecting = false;
  selected.clear();
}

// Replaces the pager while selecting: Cancel, how many, Add to collection.
void BookshelfHomeUi::drawSelectBar(UiScreen& screen, const fui::Rect r) {
  auto& t = screen.target();
  const int lh = t.lineHeight(FONT_UI);
  const int bh = 36;
  const int by = r.y + (r.height - bh) / 2;
  const fui::Rect cancel = rect(r.x + 4, by, 110, bh);
  const fui::Rect add = rect(r.right() - 154, by, 150, bh);
  renderer.drawRoundedRect(cancel.x, cancel.y, cancel.width, cancel.height, 2, bh / 2, true);
  t.text(rect(cancel.x, by + (bh - lh) / 2, cancel.width, lh), tr(STR_CANCEL), style(FONT_UI, 1, fui::TextAlign::Center));
  addHit(screen, cancel, PAGER, 30);
  if (!selected.empty()) {
    renderer.fillRoundedRect(add.x, add.y, add.width, add.height, bh / 2, Color::Black);
    t.text(rect(add.x, by + (bh - lh) / 2, add.width, lh), tr(STR_ADD_SELECTED),
           white(style(FONT_UI, 1, fui::TextAlign::Center, true)));
    addHit(screen, add, PAGER, 31);
  } else {
    renderer.drawRoundedRect(add.x, add.y, add.width, add.height, 1, bh / 2, true);
    t.text(rect(add.x, by + (bh - lh) / 2, add.width, lh), tr(STR_ADD_SELECTED), style(FONT_UI, 1, fui::TextAlign::Center));
  }
  char count[40];
  snprintf(count, sizeof(count), tr(STR_N_SELECTED), static_cast<int>(selected.size()));
  t.text(rect(cancel.right(), by + (bh - lh) / 2, add.x - cancel.right(), lh), count,
         style(FONT_UI, 1, fui::TextAlign::Center, true));
}

void BookshelfHomeUi::drawShelves(UiScreen& screen, const fui::Rect r) {
  auto& t = screen.target();
  labelHits.clear();
  for (auto& row : rows) row.items.clear();
  slotBook.fill(-1);
  const int rowH = r.height / SHELVES;
  faceCoverH = spineH;

  if (shelfList.empty()) {
    const int lh = t.lineHeight(FONT_META);
    t.text(rect(r.x, r.y + rowH / 2 - lh / 2, r.width, lh), tr(STR_SHELF_EMPTY),
           style(FONT_META, 1, fui::TextAlign::Center));
  }

  // Replay the page's packing to place each book.
  const int first = pageStarts.empty() ? 0 : pageStarts[page];
  const std::vector<uint8_t>* faces = pageFaceOut.empty() ? nullptr : &pageFaceOut[page];
  size_t i = static_cast<size_t>(first);
  size_t k = 0;
  int nextSlot = 1;
  for (int rowIndex = 0; rowIndex < SHELVES; ++rowIndex) {
    Row& row = rows[rowIndex];
    row.top = static_cast<int16_t>(r.y + rowIndex * rowH);
    row.base = static_cast<int16_t>(row.top + 8 + spineH);
    int x = 0;
    bool any = false;
    bool prevFace = false;
    while (faces && k < faces->size() && i < shelfList.size()) {
      const bool face = (*faces)[k] != 0;
      const Book& book = books[shelfList[i]];
      const int w = face ? faceW : spineWidth(book);
      const int gap = any ? gapBetween(shelfList[i - 1], prevFace, shelfList[i], face) : 0;
      if (any && x + gap + w > r.width) break;
      x += gap;
      prevFace = face;
      Item item;
      item.book = shelfList[i];
      item.x = static_cast<int16_t>(x);
      item.width = static_cast<int16_t>(w);
      item.faceOut = face;
      // Spines vary a little in height, like real books.
      item.height = static_cast<int16_t>(face ? spineH : spineH - static_cast<int>(hashOf(book.title) % 14));
      if (face && nextSlot < static_cast<int>(HomeCoverCache::MAX_COVERS)) {
        item.slot = static_cast<uint8_t>(nextSlot);
        slotBook[nextSlot++] = shelfList[i];
      } else if (face) {
        item.faceOut = false;
      }
      row.items.push_back(item);
      x += w;
      any = true;
      ++i;
      ++k;
    }
    // Center the books on the board.
    const int used = std::max(0, x);
    const int offset = r.x + std::max(0, (r.width - used) / 2);
    for (auto& item : row.items) item.x = static_cast<int16_t>(item.x + offset);
  }
  // Paths follow the slots just assigned (cheap: no file access).
  for (size_t slot = 1; slot < coverPaths.size(); ++slot) {
    const int b = slotBook[slot];
    std::string path;
    if (b >= 0 && !books[b].coverBmpPath.empty() && faceCoverH > 0)
      path = UITheme::getCoverThumbPath(books[b].coverBmpPath, thumbHeight(faceCoverH));
    if (path != coverPaths[slot]) {
      coverPaths[slot] = path;
      coverCache.invalidate(slot);
    }
  }

  for (int rowIndex = 0; rowIndex < SHELVES; ++rowIndex) {
    const Row& row = rows[rowIndex];
    for (const auto& item : row.items) {
      if (item.faceOut) {
        drawFaceOut(screen, item, row.base);
      } else {
        drawSpine(screen, item, row.base);
      }
    }
    drawPlank(rect(r.x - 6, row.base, r.width + 12, PLANK_HEIGHT));
    // The book shown on the card by a first tap gets a bold outline.
    for (const auto& item : row.items) {
      if (item.book != selectedBook) continue;
      const int top = row.base - item.height;
      renderer.drawRect(item.x - 4, top - 4, item.width + 8, item.height + 4, 1, false);
      renderer.drawRect(item.x - 3, top - 3, item.width + 6, item.height + 3, 3, true);
    }

    // Group tags hang under the board where each folder starts.
    int tagEnd = r.x - 100;
    const int tagY = row.base + PLANK_HEIGHT + 3;
    const int lh = t.lineHeight(FONT_UI_SMALL);
    for (size_t ii = 0; groupedShelves() && ii < row.items.size(); ++ii) {
      const auto& item = row.items[ii];
      const int b = item.book;
      // Label where a folder starts, and again where it carries on to a new shelf.
      if (ii > 0 && books[row.items[ii - 1].book].group == books[b].group) continue;
      if (books[b].group >= groups.size()) continue;
      const char* name = groups[books[b].group].c_str();
      const int tw = t.measureText(FONT_UI_SMALL, name, style(FONT_UI_SMALL)).width + 16;
      int tx = std::max<int>(item.x, tagEnd + 6);
      // Near the right edge, slide the tag left so it still fits.
      if (tx + tw > r.right() + 6) tx = r.right() + 6 - tw;
      if (tx < tagEnd + 6) break;
      renderer.fillRoundedRect(tx, tagY, tw, LABEL_HEIGHT - 4, 5, Color::Black);
      t.text(rect(tx, tagY + (LABEL_HEIGHT - 4 - lh) / 2, tw, lh), name,
             white(style(FONT_UI_SMALL, 1, fui::TextAlign::Center)));
      // Tap or hold a shelf's name tag to rename it.
      labelHits.push_back({rect(tx - 4, tagY - 6, tw + 8, LABEL_HEIGHT + 8), static_cast<int>(books[b].group)});
      tagEnd = tx + tw;
    }
    addHit(screen, rect(r.x, row.top, r.width, rowH), SHELF, rowIndex, fui::InputDefault | fui::InputLongPress);
  }
  // Name tags last, so they win over the shelf rows they hang across.
  for (const auto& hit : labelHits) addHit(screen, hit.first, TAB, LABEL_BASE + hit.second, fui::InputDefault | fui::InputLongPress);
  labelHits.clear();
}

void BookshelfHomeUi::drawPager(UiScreen& screen, const fui::Rect r) {
  auto& t = screen.target();
  const int count = static_cast<int>(shelfList.size());
  char label[64];
  const int current = view == View::Shelves ? page : gridPage;
  const int pages = viewPageCount();
  if (view != View::Shelves) {
    if (view == View::Collection && openGroup >= 0 && openGroup < static_cast<int>(groups.size())) {
      std::string shortName = groups[openGroup];
      cutUtf8(shortName, 24);
      snprintf(label, sizeof(label), "%s \xC2\xB7 %d %s %d", shortName.c_str(), current + 1, tr(STR_SHELF_OF),
               std::max(1, pages));
    } else {
      snprintf(label, sizeof(label), "%s %d %s %d", tr(STR_SHELF_PAGE), current + 1, tr(STR_SHELF_OF), std::max(1, pages));
    }
  } else if (count > 0) {
    const int first = pageStarts.empty() ? 0 : pageStarts[page];
    const int last = page + 1 < pageCount() ? pageStarts[page + 1] : count;
    snprintf(label, sizeof(label), "%d-%d %s %d", first + 1, last, tr(STR_SHELF_OF), count);
  } else {
    label[0] = '\0';
  }
  const int lh = t.lineHeight(FONT_META);
  const int textW = t.measureText(FONT_META, label, style(FONT_META)).width;
  // The sort button (in a collection) or the update pill needs the room on the left.
  const bool leftPill = view == View::Collection || !updateVersion.empty() ||
                        (SETTINGS.homeClock == 2 && !shownClock.empty());
  const int cx = r.x + r.width / 2 + (leftPill ? 20 : 0);
  const int cy = r.y + r.height / 2;
  t.text(rect(cx - textW / 2, cy - lh / 2, textW + 2, lh), label, style(FONT_META));
  // Tap the page label to jump to a letter (A to Z).
  if (label[0] != '\0' && viewPageCount() > 1) addHit(screen, rect(cx - textW / 2 - 8, r.y, textW + 16, r.height), PAGER, 10);

  // « ‹ label › »
  const int arrow = 9;
  const int positions[4] = {cx - textW / 2 - 84, cx - textW / 2 - 36, cx + textW / 2 + 36, cx + textW / 2 + 84};
  const bool enabled[4] = {current > 0, current > 0, current + 1 < pages, current + 1 < pages};
  // Inside a collection the sort button needs the room: single arrows only.
  const bool compact = leftPill || textW > 150;  // long labels (e.g. 597-613 of 613) need the room too
  for (int i = 0; i < 4; ++i) {
    if (compact && (i == 0 || i == 3)) continue;
    const int px = compact ? (i == 1 ? cx - textW / 2 - 22 : cx + textW / 2 + 22) : positions[i];
    const int dir = i < 2 ? -1 : 1;
    const int strokes = (i == 0 || i == 3) ? 2 : 1;
    const int width = enabled[i] ? 2 : 1;
    for (int s = 0; s < strokes; ++s) {
      const int ox = px + (s - (strokes - 1) * 0.5) * 12;
      renderer.drawLine(ox - dir * arrow / 2, cy - arrow, ox + dir * arrow / 2, cy, width, true);
      renderer.drawLine(ox + dir * arrow / 2, cy, ox - dir * arrow / 2, cy + arrow, width, true);
    }
    if (enabled[i]) addHit(screen, rect(px - 26, r.y, 52, r.height), PAGER, i);
  }

  // Menu (three bars) at the right; battery at the left.
  const int mx = r.right() - 34;
  for (int i = 0; i < 3; ++i) renderer.fillRect(mx, cy - 9 + i * 8, 30, 2, true);
  addHit(screen, rect(mx - 12, r.y, 54, r.height), MENU, 0);
  char battery[8];
  snprintf(battery, sizeof(battery), "%u%%", static_cast<unsigned>(powerManager.getBatteryPercentage()));
  const int slh = t.lineHeight(FONT_UI_SMALL);
  if (view == View::Collection) {
    // Sort order, tap to change: Series, Title, Recent.
    const char* sortName = collectionSort == Sort::Series  ? tr(STR_SORT_SERIES)
                           : collectionSort == Sort::Title ? tr(STR_SORT_TITLE)
                                                           : tr(STR_TAB_RECENT);
    const int sw = t.measureText(FONT_UI_SMALL, sortName, style(FONT_UI_SMALL)).width + 16;
    renderer.drawRoundedRect(r.x + 2, cy - slh / 2 - 4, sw, slh + 8, 1, 6, true);
    t.text(rect(r.x + 2, cy - slh / 2, sw, slh), sortName, style(FONT_UI_SMALL, 1, fui::TextAlign::Center));
    addHit(screen, rect(r.x, r.y, sw + 6, r.height), MENU, 2);
  } else if (!updateVersion.empty()) {
    // A newer Bookshelf is out: a pill to install it (Wi-Fi update).
    char text[32];
    snprintf(text, sizeof(text), tr(STR_BOOKSHELF_UPDATE_CHIP), updateVersion.c_str());
    const int sw = t.measureText(FONT_UI_SMALL, text, style(FONT_UI_SMALL, 1, fui::TextAlign::Left, true)).width + 18;
    renderer.fillRoundedRect(r.x + 2, cy - slh / 2 - 5, sw, slh + 10, (slh + 10) / 2, Color::Black);
    t.text(rect(r.x + 2, cy - slh / 2, sw, slh), text, white(style(FONT_UI_SMALL, 1, fui::TextAlign::Center, true)));
    addHit(screen, rect(r.x, r.y, sw + 6, r.height), MENU, 3);
  } else if (SETTINGS.homeClock == 2 && !shownClock.empty()) {
    // "Next to battery": the time, then the battery, at the bottom left.
    const std::string both = shownClock + "  " + battery;
    t.text(rect(r.x + 4, cy - slh / 2, 120, slh), both.c_str(), style(FONT_UI_SMALL, 1, fui::TextAlign::Left, true));
  } else {
    t.text(rect(r.x + 4, cy - slh / 2, 70, slh), battery, style(FONT_UI_SMALL));
  }
}

void BookshelfHomeUi::drawMenu(UiScreen& screen, const fui::Rect anchor) {
  auto& t = screen.target();
  const char* items[5] = {tr(STR_READING_CALENDAR), tr(STR_BROWSE_FILES), tr(STR_FILE_TRANSFER),
                          tr(STR_SETTINGS_TITLE), tr(STR_PLUGINS)};
  const int values[5] = {5, 6, 0, 1, 2};
  const int first = UITheme::withoutClock() ? 1 : 0;  // no calendar without a clock
  const int count = (hasPlugins ? 5 : 4) - first;
  const int rowH = 52;
  const int w = 240;
  const int h = rowH * count + 8;
  const int x = anchor.right() - w;
  const int y = anchor.y - h - 4;
  renderer.fillRect(x + 5, y + 5, w, h, true);
  renderer.fillRoundedRect(x, y, w, h, 8, Color::White);
  renderer.drawRoundedRect(x, y, w, h, 2, 8, true);
  const int lh = t.lineHeight(FONT_UI);
  for (int i = 0; i < count; ++i) {
    const fui::Rect row = rect(x + 4, y + 4 + i * rowH, w - 8, rowH);
    if (i > 0) renderer.fillRect(row.x + 8, row.y, row.width - 16, 1, true);
    t.text(rect(row.x + 16, row.y + (rowH - lh) / 2, row.width - 24, lh), items[first + i], style(FONT_UI));
    addHit(screen, row, MENU_ITEM, values[first + i]);
  }
}

// ---------------------------------------------------------------------------

BookshelfHomeUi::Result BookshelfHomeUi::poll(const MappedInputManager& input) {
  Result result;
  hasPending = false;
  auto touch = routeTouch(input, /*withLongPress=*/true);
  if (usesFocus()) {
    bool press = false, hold = false;
    const Result moved = pollButtons(input, press, hold);
    if (!press) return moved;
    pendingAction = focus.action;
    pendingValue = focus.value;
    hasPending = true;
    touch.snap.touchReleased = true;
    touch.snap.longPress = hold;
    touch.snap.touchX = static_cast<int16_t>(focus.rect.x + focus.rect.width / 2);
    touch.snap.touchY = static_cast<int16_t>(focus.rect.y + focus.rect.height / 2);
  }
  if (hasPending && touch.snap.touchReleased) {
    const int value = pendingValue;
    const bool hold = touch.snap.longPress;
    switch (pendingAction) {
      case HERO:
        if (!hasHero) break;
        if (selecting) {
          const auto it = std::find_if(books.begin(), books.end(), [&](const Book& b) { return b.path == hero.path; });
          if (it != books.end()) toggleSelected(static_cast<int>(it - books.begin()));
          result.command = Command::Redraw;
          break;
        }
        if (hold) {
          const auto it = std::find_if(books.begin(), books.end(), [&](const Book& b) { return b.path == hero.path; });
          if (it != books.end()) {
            openBookMenu(static_cast<int>(it - books.begin()));
          } else {
            toggleFavourite(hero.path);
          }
          result.command = Command::Redraw;
        } else {
          result = Result{Command::OpenBook, hero.path};
        }
        break;
      case SHELF: {
        if (value >= GRID_BASE) {
          result = gridTap(value - GRID_BASE, hold);
          break;
        }
        if (value < 0 || value >= SHELVES) break;
        const int x = touch.snap.touchX;
        for (const auto& item : rows[value].items) {
          if (x >= item.x - SPINE_GAP && x < item.x + item.width + SPINE_GAP) {
            if (selecting) {
              toggleSelected(item.book);
              result.command = Command::Redraw;
            } else if (hold) {
              openBookMenu(item.book);
              result.command = Command::Redraw;
            } else if (hasHero && books[item.book].path == hero.path) {
              // Already on the card: the second tap opens it.
              result = Result{Command::OpenBook, books[item.book].path};
            } else if (previewing && savedHasHero && books[item.book].path == savedHero.path) {
              // Tapping the book being read puts it back on the card.
              endPreview();
              result.command = Command::Redraw;
            } else {
              previewBook(item.book);
              result.command = Command::Redraw;
            }
            break;
          }
        }
        break;
      }
      case TAB:
        if (value == 0 && hasHero) result = Result{Command::OpenBook, hero.path};
        if (value == SEARCH_TAB) result.command = Command::Library;
        if (value >= LABEL_BASE && value - LABEL_BASE < static_cast<int>(groups.size())) {
          // A shelf's name tag: rename it.
          groupMenu = value - LABEL_BASE;
          result.command = Command::Redraw;
        } else if (value >= 1 && value <= static_cast<int>(tabs.size())) {
          if (hold) {
            menuOpen = false;
            tabEdit = value - 1;
          } else if (value - 1 == activeTab && view == View::Collection) {
            setView(View::Collections);  // the Collections tab again: back out of the collection
          } else {
            selectTab(value - 1);
          }
          result.command = Command::Redraw;
        }
        break;
      case PAGER:
        if (value == 30) {
          endSelecting();
          result.command = Command::Redraw;
          break;
        }
        if (value == 31 && !selected.empty()) {
          pickBook = -2;  // every selected book
          openPicker(Pick::AddTo);
          result.command = Command::Redraw;
          break;
        }
        if (value == 10) {
          letterOpen = true;
          result.command = Command::Redraw;
          break;
        }
        pageBy(value == 0 ? -viewPageCount() : value == 1 ? -1 : value == 2 ? 1 : viewPageCount());
        result.command = Command::Redraw;
        break;
      case MENU:
        if (value == 2) {
          collectionSort = collectionSort == Sort::Series  ? Sort::Title
                           : collectionSort == Sort::Title ? Sort::Recent
                                                           : Sort::Series;
          gridPage = 0;
          coversDirty = true;
          coverCache.invalidate();
          result.command = Command::Redraw;
          break;
        }
        if (value == 3) {
          result.command = Command::Update;
          break;
        }
        if (value == 1) {
          closeOverlay();
        } else {
          menuOpen = !menuOpen;
        }
        result.command = Command::Redraw;
        break;
      case MENU_ITEM:
        if (value == 57) break;  // a tap on an open card's empty space: nothing
        if (value != 58) resetArmed = false;
        if (value >= 150 && value < 150 + 27 && letterOpen) {
          letterOpen = false;
          jumpToLetter(value - 150);
          result.command = Command::Redraw;
          break;
        }
        if (value >= 100 && pick != Pick::None) {
          const int idx = value - 100;
          if (pick == Pick::AddTo && idx >= 0 && idx < static_cast<int>(pickValues.size()) && pickValues[idx] < 0) {
            pick = Pick::None;
            editTarget = EditTarget::NewCollection;
            editIndex = pickBook;
            result = Result{Command::EditText, "", tr(STR_COLLECTION_NAME)};
            return result;
          }
          choosePick(idx);
          result.command = Command::Redraw;
          break;
        }
        if ((value == 90 || value == 91) && pick != Pick::None) {
          pickPage += value == 90 ? -1 : 1;
          result.command = Command::Redraw;
          break;
        }
        if (value >= 60 && value < 70 && tabEdit >= 0 && tabEdit < static_cast<int>(tabs.size())) {
          TabDef& tb = tabs[tabEdit];
          const auto shown = visibleTabs();
          switch (value) {
            case 60:  // name
              editTarget = EditTarget::TabName;
              editIndex = tabEdit;
              result = Result{Command::EditText, tb.name.empty() ? tabLabel(tb) : tb.name, tr(STR_TAB_NAME)};
              return result;
            case 61:
              openPicker(Pick::Source);
              break;
            case 62:
              openPicker(Pick::Look);
              break;
            case 63:
              openPicker(Pick::Order);
              break;
            case 64:  // move left
            case 65: {  // move right
              const int to = tabEdit + (value == 64 ? -1 : 1);
              if (to >= 0 && to < static_cast<int>(tabs.size())) {
                std::swap(tabs[tabEdit], tabs[to]);
                if (activeTab == tabEdit) {
                  activeTab = to;
                } else if (activeTab == to) {
                  activeTab = tabEdit;
                }
                tabEdit = to;
                saveTabs();
              }
              break;
            }
            case 66:  // hide
              if (!tb.hidden && shown.size() > 1) {
                tb.hidden = true;
                if (activeTab == tabEdit) selectTab(visibleTabs().front());
                tabEdit = -1;
                saveTabs();
              }
              break;
            case 67:  // delete
              if (tabs.size() > 1 && shown.size() > (tb.hidden ? 0u : 1u)) {
                tabs.erase(tabs.begin() + tabEdit);
                if (activeTab >= tabEdit && activeTab > 0) --activeTab;
                tabEdit = -1;
                selectTab(std::min<int>(activeTab, static_cast<int>(tabs.size()) - 1));
                saveTabs();
              }
              break;
            case 68:  // new tab
              if (tabs.size() < MAX_TABS) openPicker(Pick::NewSource);
              break;
            case 69:  // show a hidden tab
              openPicker(Pick::Hidden);
              break;
          }
          result.command = Command::Redraw;
          break;
        }
        if (value == 59 && tabEdit >= 0) {  // close the editor
          tabEdit = -1;
          result.command = Command::Redraw;
          break;
        }
        if (value == 58 && tabEdit >= 0) {  // reset every tab, on the second tap
          if (!resetArmed) {
            resetArmed = true;
            result.command = Command::Redraw;
            break;
          }
          resetArmed = false;
          tabs = defaultTabs();
          tabEdit = -1;
          selectTab(1);
          saveTabs();
          result.command = Command::Redraw;
          break;
        }
        if (value >= 70 && value < 80 && groupMenu >= 0 && groupMenu < static_cast<int>(groups.size())) {
          const int g = groupMenu;
          groupMenu = -1;
          if (value == 70) {
            const bool mine = groupKind(g) == GroupKind::Mine;
            editTarget = mine ? EditTarget::CollectionName : EditTarget::ShelfName;
            editIndex = mine ? collectionIndex(g) : g;
            result = Result{Command::EditText, groups[g], mine ? tr(STR_COLLECTION_NAME) : tr(STR_SHELF_NAME)};
            return result;
          }
          if (value == 74 && collectionIndex(g) >= 0) {  // delete one of your collections
            collections.erase(collections.begin() + collectionIndex(g));
            saveCollections();
            if (view == View::Collection && openGroup == g) setView(View::Collections);
            rebuildGroups();
            result.command = Command::Redraw;
            break;
          }
          if (value == 71) {  // original name
            shelfNames.erase(std::remove_if(shelfNames.begin(), shelfNames.end(),
                                            [&](const auto& p) { return p.first == groupKeys[g]; }),
                             shelfNames.end());
            saveShelfNames();
            applyShelfNames();
          } else if (value == 72 && tabs.size() < MAX_TABS) {  // pin as a tab
            TabDef def;
            def.source = groupKind(g) == GroupKind::Folder ? Source::Folder : Source::Collection;
            def.folder = groupKind(g) == GroupKind::Folder ? folderOfGroup(g) : groupKey(g);
            def.look = Look::Covers;
            def.order = Order::Series;
            addTab(def);
          } else if (value == 73) {  // open (collections)
            openGroup = g;
            setView(View::Collection);
          }
          result.command = Command::Redraw;
          break;
        }
        if (value >= 10 && bookMenu >= 0 && bookMenu < static_cast<int>(books.size())) {
          const int b = bookMenu;
          if (value == 10 || value == 20) {
            bookMenu = -1;
            infoOpen = false;
            info.reset();
            result = Result{Command::OpenBook, books[b].path};
          } else if (value == 11) {
            bookMenu = -1;
            toggleFavourite(books[b].path);
            result.command = Command::Redraw;
          } else if (value == 12) {
            bookMenu = -1;
            markFinished(b, books[b].progress < 100);
            result.command = Command::Redraw;
          } else if (value == 18) {
            bookMenu = -1;
            startAgain(b);
            result = Result{Command::OpenBook, books[b].path};
          } else if (value == 14) {
            bookMenu = -1;
            markUnopened(b);
            result.command = Command::Redraw;
          } else if (value == 17) {
            bookMenu = -1;
            selecting = true;
            selected = {b};
            result.command = Command::Redraw;
          } else if (value == 15) {
            bookMenu = -1;
            pickBook = b;
            openPicker(Pick::AddTo);
            result.command = Command::Redraw;
          } else if (value == 16) {
            bookMenu = -1;
            const int c = shownCollection();
            if (c >= 0) {
              auto& paths = collections[c].paths;
              paths.erase(std::remove(paths.begin(), paths.end(), books[b].path), paths.end());
              saveCollections();
              rebuildShelfList();
              coversDirty = true;
              coverCache.invalidate();
            }
            result.command = Command::Redraw;
          } else if (value == 13) {
            info = makeUniqueNoThrow<Epub::Blurb>();
            auto epub = makeUniqueNoThrow<Epub>(books[b].path, "/.crosspoint");
            if (info && epub) epub->loadBlurb(*info, 900, 80);
            infoOpen = true;
            result.command = Command::Redraw;
          } else {
            bookMenu = -1;
            infoOpen = false;
            info.reset();
            result.command = Command::Redraw;
          }
          break;
        }
        if (value == 5) {
          menuOpen = false;
          openCalendar();
          result.command = Command::Redraw;
          break;
        }
        if (value >= 30 && value < 40) {
          if (value == 30 || value == 31) {
            stepMonth(value == 30 ? -1 : 1);
            result.command = Command::Redraw;
          } else if (value == 32) {
            calendarOpen = false;
            calDays.clear();
            result.command = Command::Redraw;
          } else if (value == 33) {
            // A day in the month grid: open its day view.
            const int col = (touch.snap.touchX - calGX) / std::max(1, calCellW);
            const int row = (touch.snap.touchY - calGY) / std::max(1, calCellH);
            const int day = row * 7 + col - calFirst + 1;
            if (col >= 0 && col < 7 && row >= 0 && row < calRows && day >= 1 && day <= calCount) {
              loadDay(static_cast<uint32_t>(calYear * 10000 + calMonth * 100 + day));
              result.command = Command::Redraw;
            }
          } else if (value == 34) {
            calDay = 0;
            dayBooks.clear();
            daySessions.clear();
            result.command = Command::Redraw;
          }
          break;
        }
        if (value >= 40 && value < 50 && calendarOpen && calDay != 0) {
          const size_t i = static_cast<size_t>(value - 40);
          if (i < dayBooks.size()) dayBooks[i].shown = !dayBooks[i].shown;
          result.command = Command::Redraw;
          break;
        }
        if (value >= 50 && value < 60 && calendarOpen && calDay != 0) {
          const size_t i = static_cast<size_t>(value - 50);
          if (i < dayBooks.size() && Storage.exists(dayBooks[i].path.c_str())) {
            const std::string path = dayBooks[i].path;
            calendarOpen = false;
            calDay = 0;
            calDays.clear();
            result = Result{Command::OpenBook, path};
          }
          break;
        }
        if (calendarOpen) {
          break;
        }
        menuOpen = false;
        result.command = value == 6   ? Command::Browse
                         : value == 0 ? Command::Transfer
                         : value == 1 ? Command::Settings
                                      : Command::Plugins;
        break;
      case DISMISS:
        menuOpen = false;
        result.command = Command::Redraw;
        break;
      default:
        break;
    }
    return result;
  }

  // Swipe sideways or use the page buttons to move along the shelves.
  const auto swipe = input.wasSwipe();
  if (overlayOpen()) {
    // Nothing behind an open menu moves; in the calendar they change the month.
    const int step = swipe == MappedInputManager::SwipeDir::Left || input.wasReleased(MappedInputManager::Button::Down) ? 1
                     : swipe == MappedInputManager::SwipeDir::Right || input.wasReleased(MappedInputManager::Button::Up) ? -1
                                                                                                                        : 0;
    if (step != 0 && calendarOpen && calDay == 0) {
      stepMonth(step);
      result.command = Command::Redraw;
    }
    return result;
  }
  if (swipe == MappedInputManager::SwipeDir::Left || swipe == MappedInputManager::SwipeDir::Right) {
    const int before = viewPage();
    pageBy(swipe == MappedInputManager::SwipeDir::Left ? 1 : -1);
    if (viewPage() != before) result.command = Command::Redraw;
    return result;
  }
  if (input.wasReleased(MappedInputManager::Button::Down) || input.wasReleased(MappedInputManager::Button::Up)) {
    const int before = viewPage();
    pageBy(input.wasReleased(MappedInputManager::Button::Down) ? 1 : -1);
    if (viewPage() != before) result.command = Command::Redraw;
  }
  return result;
}

// ---------------------------------------------------------------------------
// Recent and Collections: covers in a grid under the tabs.

void BookshelfHomeUi::setView(const View next) {
  // Collections again from inside one collection steps back out.
  if (next == view && next != View::Collection) return;
  view = next;
  gridPage = 0;
  if (view != View::Collection) openGroup = view == View::Collections ? -1 : openGroup;
  coversDirty = true;
  coverCache.invalidate();
}

BookshelfHomeUi::Result BookshelfHomeUi::gridTap(const int cell, const bool hold) {
  Result result;
  const auto items = gridItems();
  const int index = gridPage * perPage() + cell;
  if (cell < 0 || index >= static_cast<int>(items.size())) return result;
  if (view == View::Collections) {
    if (hold) {
      groupMenu = items[index];  // rename, pin as a tab
    } else {
      openGroup = items[index];
      setView(View::Collection);
      focusWant = FocusWant::FirstBook;
    }
    result.command = Command::Redraw;
  } else if (selecting) {
    toggleSelected(items[index]);
    result.command = Command::Redraw;
  } else if (hold) {
    openBookMenu(items[index]);
    result.command = Command::Redraw;
  } else {
    result = Result{Command::OpenBook, books[items[index]].path};
  }
  return result;
}

void BookshelfHomeUi::closeOverlay() {
  resetArmed = false;
  menuOpen = false;
  bookMenu = -1;
  infoOpen = false;
  info.reset();
  if (pick != Pick::None) {
    // Outside the picker: back to the tab editor (or just close).
    pick = Pick::None;
  } else {
    tabEdit = -1;
  }
  groupMenu = -1;
  letterOpen = false;
}

void BookshelfHomeUi::stepMonth(const int delta) {
  calMonth += delta;
  if (calMonth < 1) {
    calMonth = 12;
    --calYear;
  } else if (calMonth > 12) {
    calMonth = 1;
    ++calYear;
  }
  loadCalendar();
}

bool BookshelfHomeUi::back() {
  // Back closes what is open before anything else.
  if (calendarOpen) {
    if (calDay != 0) {
      calDay = 0;
      dayBooks.clear();
      daySessions.clear();
    } else {
      calendarOpen = false;
      calDays.clear();
    }
    return true;
  }
  if (overlayOpen()) {
    closeOverlay();
    return true;
  }
  if (selecting) {
    endSelecting();
    return true;
  }
  if (previewing) {
    endPreview();
    return true;
  }
  if (view != View::Collection) return false;
  setView(View::Collections);
  return true;
}

int BookshelfHomeUi::representative(const int group) const {
  // The cover on a collection's stack: a favourite, else the book read most
  // recently, else the first book.
  int first = -1, recent = -1, favourite = -1;
  for (size_t b = 0; b < books.size(); ++b) {
    if (!inGroup(b, group)) continue;
    if (first < 0) first = static_cast<int>(b);
    if (favourite < 0 && books[b].favourite) favourite = static_cast<int>(b);
    if (books[b].recentRank >= 0 && (recent < 0 || books[b].recentRank < books[recent].recentRank))
      recent = static_cast<int>(b);
  }
  return favourite >= 0 ? favourite : recent >= 0 ? recent : first;
}

std::vector<int> BookshelfHomeUi::gridItems() const {
  std::vector<int> items;
  switch (view) {
    case View::Recent:
      items = tabBooks();
      break;
    case View::Collections:
      items = tabGroups();
      break;
    case View::Collection: {
      for (size_t b = 0; b < books.size(); ++b)
        if (inGroup(b, openGroup)) items.push_back(static_cast<int>(b));
      const auto byName = [&](int a, int b) { return strcasecmp(books[a].title.c_str(), books[b].title.c_str()) < 0; };
      if (collectionSort == Sort::Title) {
        std::stable_sort(items.begin(), items.end(), byName);
      } else if (collectionSort == Sort::Recent) {
        std::stable_sort(items.begin(), items.end(), [&](int a, int b) {
          const int ra = books[a].recentRank < 0 ? 10000 : books[a].recentRank;
          const int rb = books[b].recentRank < 0 ? 10000 : books[b].recentRank;
          return ra < rb;
        });
      } else {
        // Series: each series together in reading order, placed where its
        // first book falls; other books keep their file-name place.
        std::vector<std::pair<std::string, int>> anchor;
        for (size_t k = 0; k < items.size(); ++k) {
          const Book& x = books[items[k]];
          if (x.series.empty()) continue;
          if (std::none_of(anchor.begin(), anchor.end(), [&](const auto& p) { return p.first == x.series; }))
            anchor.push_back({x.series, static_cast<int>(k)});
        }
        std::vector<std::tuple<int, int, int, int>> keyed;
        for (size_t k = 0; k < items.size(); ++k) {
          const Book& x = books[items[k]];
          int a = static_cast<int>(k);
          if (!x.series.empty())
            for (const auto& p : anchor)
              if (p.first == x.series) a = p.second;
          keyed.emplace_back(a, x.series.empty() ? 0 : x.seriesNumber, static_cast<int>(k), items[k]);
        }
        std::sort(keyed.begin(), keyed.end());
        for (size_t k = 0; k < keyed.size(); ++k) items[k] = std::get<3>(keyed[k]);
      }
      break;
    }
    case View::Shelves:
      break;
  }
  return items;
}

int BookshelfHomeUi::viewPageCount() const {
  if (view == View::Shelves) return pageCount();
  const int n = static_cast<int>(gridItems().size());
  return std::max(1, (n + perPage() - 1) / perPage());
}

void BookshelfHomeUi::syncSlotPaths() {
  for (size_t slot = 1; slot < coverPaths.size(); ++slot) {
    const int b = slotBook[slot];
    std::string path;
    if (b >= 0 && !books[b].coverBmpPath.empty() && faceCoverH > 0)
      path = UITheme::getCoverThumbPath(books[b].coverBmpPath, thumbHeight(faceCoverH));
    if (path != coverPaths[slot]) {
      coverPaths[slot] = path;
      coverCache.invalidate(slot);
    }
  }
}

void BookshelfHomeUi::drawReadBadge(const int cx, const int cy) {
  // Finished: a round badge matching the favourite heart's, with a tick.
  renderer.fillRoundedRect(cx - 11, cy - 11, 22, 22, 11, Color::White);
  renderer.drawRoundedRect(cx - 11, cy - 11, 22, 22, 1, 11, true);
  renderer.drawLine(cx - 6, cy, cx - 2, cy + 4, 3, true);
  renderer.drawLine(cx - 2, cy + 4, cx + 6, cy - 5, 3, true);
}

void BookshelfHomeUi::drawCheckMark(UiScreen& screen, const int x, const int y) {
  // A small white bookmark with a tick: finished.
  auto& t = screen.target();
  const int w = 22, h = 26;
  renderer.fillRect(x, y, w, h - 6, false);
  t.triangle(fui::Point{static_cast<int16_t>(x), static_cast<int16_t>(y + h - 7)},
             fui::Point{static_cast<int16_t>(x + w), static_cast<int16_t>(y + h - 7)},
             fui::Point{static_cast<int16_t>(x + w / 2), static_cast<int16_t>(y + h - 13)},
             fui::Paint::solid(fui::Color::White));
  renderer.drawLine(x, y, x, y + h, 1, true);
  renderer.drawLine(x + w, y, x + w, y + h, 1, true);
  renderer.drawLine(x, y, x + w, y, 1, true);
  renderer.drawLine(x, y + h, x + w / 2, y + h - 7, 1, true);
  renderer.drawLine(x + w, y + h, x + w / 2, y + h - 7, 1, true);
  renderer.drawLine(x + 5, y + 10, x + 9, y + 14, 2, true);
  renderer.drawLine(x + 9, y + 14, x + 17, y + 5, 2, true);
}

void BookshelfHomeUi::drawGridBook(UiScreen& screen, const fui::Rect cover, const int b, const size_t slot) {
  const Book& book = books[b];
  renderer.fillRect(cover.right(), cover.y + 5, 5, cover.height - 2, true);
  renderer.fillRectDither(cover.x + 5, cover.bottom(), cover.width, 5, tone(Color::DarkGray));
  renderer.fillRect(cover.x, cover.y, cover.width, cover.height, false);
  paintCover(cover, slot);
  if (view == View::Collection) drawSeriesBadge(screen, cover, book);
  if (hasHero && book.path == hero.path) renderer.drawRect(cover.x - 3, cover.y - 3, cover.width + 6, cover.height + 6, 3, true);
  if (book.finished || book.progress >= 100) {
    drawReadBadge(cover.x + 13, cover.bottom() - 13);
  } else if (book.progress >= 0) {
    // Progress across the foot of the cover.
    const int bx = cover.x + 6, bw = cover.width - 12, by = cover.bottom() - 12, bh = 7;
    renderer.fillRoundedRect(bx - 1, by - 1, bw + 2, bh + 2, (bh + 2) / 2, Color::White);
    renderer.drawRoundedRect(bx - 1, by - 1, bw + 2, bh + 2, 1, (bh + 2) / 2, true);
    const int fill = bw * book.progress / 100;
    if (fill > 2) renderer.fillRoundedRect(bx + 1, by + 1, fill - 2, bh - 2, (bh - 2) / 2, tone(Color::DarkGray));
  }
  if (book.favourite) {
    const int cx = cover.right() - 13, cy = cover.y + 13;
    renderer.fillRoundedRect(cx - 11, cy - 11, 22, 22, 11, Color::White);
    renderer.drawRoundedRect(cx - 11, cy - 11, 22, 22, 1, 11, true);
    drawHeart(screen, cx, cy, 5);
  }
  if (selecting) drawSelectMark(cover.x + cover.width / 2, cover.y + cover.height / 2, isSelected(b));
}

void BookshelfHomeUi::drawGridStack(UiScreen& screen, const fui::Rect cover, const int group, const int rep,
                                    const size_t slot) {
  auto& t = screen.target();
  // Two books peeking out behind the cover.
  for (int k = 2; k >= 1; --k) {
    const int o = k * 5;
    renderer.fillRectDither(cover.x + o, cover.y + o, cover.width, cover.height, tone(Color::LightGray));
    renderer.drawRect(cover.x + o, cover.y + o, cover.width, cover.height, true);
  }
  renderer.fillRect(cover.x, cover.y, cover.width, cover.height, false);
  if (rep >= 0) {
    paintCover(cover, slot);
    if (books[rep].favourite) {
      const int cx = cover.x + 13, cy = cover.y + 13;
      renderer.fillRoundedRect(cx - 11, cy - 11, 22, 22, 11, Color::White);
      renderer.drawRoundedRect(cx - 11, cy - 11, 22, 22, 1, 11, true);
      drawHeart(screen, cx, cy, 5);
    }
  }
  renderer.drawRect(cover.x, cover.y, cover.width, cover.height, true);
  // Book count in the top corner.
  int count = 0;
  for (size_t b = 0; b < books.size(); ++b) count += inGroup(b, group);
  char label[12];
  snprintf(label, sizeof(label), "\xC3\x97%d", count);
  const int lh = t.lineHeight(FONT_UI_SMALL);
  const int tw = t.measureText(FONT_UI_SMALL, label, style(FONT_UI_SMALL)).width + 12;
  const int bx = cover.right() - tw + 6, by = cover.y - 6;
  renderer.fillRoundedRect(bx, by, tw, lh + 6, 5, Color::White);
  renderer.drawRoundedRect(bx, by, tw, lh + 6, 1, 5, true);
  t.text(rect(bx, by + 3, tw, lh), label, style(FONT_UI_SMALL, 1, fui::TextAlign::Center));
}

void BookshelfHomeUi::drawGrid(UiScreen& screen, const fui::Rect r) {
  // The last book of a page can leave (no longer a favourite, say).
  if (const int lastPage = viewPageCount() - 1; gridPage > lastPage) {
    gridPage = lastPage;
    coversDirty = true;
  }
  if (view != View::Collection && tab().look == Look::List) {
    drawList(screen, r);
    return;
  }
  auto& t = screen.target();
  slotBook.fill(-1);
  const auto items = gridItems();
  const int lh = t.lineHeight(FONT_UI_SMALL);
  const int cellW = r.width / GRID_COLS;
  const int cellH = r.height / GRID_ROWS;
  const int stack = view == View::Collections ? 10 : 0;
  int coverH = cellH - lh - 18 - stack;
  int coverW = std::min(cellW - 20 - stack, coverH * 2 / 3);
  coverH = std::min(coverH, coverW * 3 / 2);
  faceCoverH = coverH;

  if (items.empty()) {
    const int mlh = t.lineHeight(FONT_META);
    const bool mine = view == View::Collection && collectionIndex(openGroup) >= 0;
    t.text(rect(r.x + 20, r.y + r.height / 3, r.width - 40, mlh * 2), mine ? tr(STR_COLLECTION_EMPTY) : tr(STR_SHELF_EMPTY),
           style(FONT_META, 2, fui::TextAlign::Center));
    syncSlotPaths();
    return;
  }
  const int first = gridPage * GRID_PER_PAGE;
  for (int k = 0; k < GRID_PER_PAGE && first + k < static_cast<int>(items.size()); ++k) {
    const int col = k % GRID_COLS, row = k / GRID_COLS;
    const fui::Rect cell = rect(r.x + col * cellW, r.y + row * cellH, cellW, cellH);
    const fui::Rect cover =
        rect(cell.x + (cellW - coverW - stack) / 2, cell.y + 6, coverW, coverH);
    const size_t slot = static_cast<size_t>(k + 1);
    const int item = items[first + k];
    std::string caption;
    if (view == View::Collections) {
      const int rep = representative(item);
      if (rep >= 0) slotBook[slot] = rep;
      caption = groups[item];
    } else {
      slotBook[slot] = item;
      caption = books[item].title;
    }
    syncSlotPaths();
    if (view == View::Collections) {
      drawGridStack(screen, cover, item, slotBook[slot], slot);
    } else {
      drawGridBook(screen, cover, item, slot);
    }
    // Trim the caption to the cell, ending in an ellipsis.
    std::string fit = caption;
    const auto fits = [&](const std::string& x) {
      return t.measureText(FONT_UI_SMALL, x.c_str(), style(FONT_UI_SMALL)).width <= cellW - 8;
    };
    if (!fits(fit)) {
      while (!fit.empty() && !fits(fit + "\xE2\x80\xA6")) {
        popUtf8(fit);
      }
      fit += "\xE2\x80\xA6";
    }
    t.text(rect(cell.x + 4, cover.bottom() + stack + 8, cellW - 8, lh), fit.c_str(),
           style(FONT_UI_SMALL, 1, fui::TextAlign::Center));
    addHit(screen, cell, SHELF, GRID_BASE + k, fui::InputDefault | fui::InputLongPress);
  }
  syncSlotPaths();
}

// ---------------------------------------------------------------------------
// Long-press menu and book info.

void BookshelfHomeUi::openBookMenu(const int book) {
  if (book < 0 || book >= static_cast<int>(books.size())) return;
  menuOpen = false;
  bookMenu = book;
  infoOpen = false;
  info.reset();
}

void BookshelfHomeUi::drawBookMenu(UiScreen& screen, const fui::Rect screenRect) {
  auto& t = screen.target();
  const Book& book = books[bookMenu];
  std::vector<std::pair<const char*, int>> items = {
      {tr(STR_BOOK_OPEN), 10},
      {book.favourite ? tr(STR_BOOK_UNFAVOURITE) : tr(STR_BOOK_FAVOURITE), 11},
      {book.progress >= 100 ? tr(STR_BOOK_MARK_UNREAD) : tr(STR_BOOK_MARK_FINISHED), 12},
      {tr(STR_BOOK_INFO), 13}};
  // "Mark as unopened" only for a book that's been opened and isn't finished.
  if (book.recentRank >= 0 && book.progress < 100) items.push_back({tr(STR_BOOK_MARK_UNOPENED), 14});
  if (book.progress >= 100) items.insert(items.begin() + 1, {tr(STR_EOB_READ_AGAIN), 18});
  items.push_back({tr(STR_ADD_TO_COLLECTION), 15});
  items.push_back({tr(STR_SELECT_BOOKS), 17});
  if (shownCollection() >= 0) items.push_back({tr(STR_REMOVE_FROM_COLLECTION), 16});
  const int count = static_cast<int>(items.size());
  const int rowH = count > 5 ? 48 : 54;
  const int w = std::min(380, screenRect.width - 60);
  const int titleH = t.lineHeight(FONT_META) * 2 + 18;
  const int h = titleH + rowH * count + 8;
  const int x = screenRect.x + (screenRect.width - w) / 2;
  const int y = screenRect.y + (screenRect.height - h) / 2;
  renderer.fillRect(x + 6, y + 6, w, h, true);
  renderer.fillRoundedRect(x, y, w, h, 10, Color::White);
  renderer.drawRoundedRect(x, y, w, h, 2, 10, true);
  t.text(rect(x + 18, y + 12, w - 36, titleH - 16), book.title.c_str(),
         style(FONT_META, 2, fui::TextAlign::Center, true));
  const int lh = t.lineHeight(FONT_UI);
  for (int i = 0; i < count; ++i) {
    const fui::Rect row = rect(x + 4, y + titleH + i * rowH, w - 8, rowH);
    renderer.fillRect(row.x + 10, row.y, row.width - 20, 1, true);
    int tx = row.x + 20;
    if (items[i].second == 11) {
      drawHeart(screen, tx + 9, row.y + rowH / 2, 8);
      tx += 30;
    } else if (items[i].second == 12) {
      drawCheckMark(screen, tx - 2, row.y + rowH / 2 - 13);
      tx += 30;
    }
    t.text(rect(tx, row.y + (rowH - lh) / 2, row.right() - tx - 12, lh), items[i].first, style(FONT_UI));
    addHit(screen, row, MENU_ITEM, items[i].second);
  }
}

void BookshelfHomeUi::drawBookInfo(UiScreen& screen, const fui::Rect area) {
  auto& t = screen.target();
  const Book& book = books[bookMenu];
  const fui::Rect panel = rect(area.x, area.y, area.width, area.height);
  renderer.fillRoundedRect(panel.x, panel.y, panel.width, panel.height, 10, Color::White);
  renderer.drawRoundedRect(panel.x, panel.y, panel.width, panel.height, 2, 10, true);
  const int pad = 18;
  int y = panel.y + pad;
  const int w = panel.width - 2 * pad;
  const int x = panel.x + pad;
  const std::string title = info && !info->title.empty() ? info->title : book.title;
  const int tlh = t.lineHeight(FONT_TITLE);
  t.text(rect(x, y, w, tlh * 2), title.c_str(), style(FONT_TITLE, 2));
  y += (t.measureText(FONT_TITLE, title.c_str(), style(FONT_TITLE)).width > w ? tlh * 2 : tlh) + 22;
  const int mlh = t.lineHeight(FONT_META);
  if (info && !info->author.empty()) {
    t.text(rect(x, y + 2, w, mlh), info->author.c_str(), style(FONT_META));
    y += mlh + 4;
  }
  const int blh = t.lineHeight(FONT_TEXT);
  char line[160];
  if (info && !info->seriesName.empty() && info->seriesIndex >= 1) {
    snprintf(line, sizeof(line), "%s %d \xC2\xB7 %.100s", tr(STR_BOOK_SERIES_PART), static_cast<int>(info->seriesIndex + 0.5f),
             info->seriesName.c_str());
    t.text(rect(x, y + 2, w, blh), line, style(FONT_TEXT));
    y += blh + 2;
  }
  if (book.progress >= 100) {
    snprintf(line, sizeof(line), "%s", tr(STR_BOOK_FINISHED));
  } else if (book.progress >= 0) {
    snprintf(line, sizeof(line), "%d%% %s", book.progress, tr(STR_PERCENT_READ));
  } else {
    snprintf(line, sizeof(line), "%s", tr(STR_BOOK_NOT_STARTED));
  }
  {
    // How many times it has been read through.
    const int reads = readHistory::finishCount(book.path);
    const size_t len = strlen(line);
    if (reads == 1) {
      snprintf(line + len, sizeof(line) - len, " \xC2\xB7 %s", tr(STR_READ_ONCE));
    } else if (reads > 1) {
      snprintf(line + len, sizeof(line) - len, " \xC2\xB7 %s %d %s", tr(STR_READ_N_PRE), reads, tr(STR_READ_N_TIMES));
    }
  }
  t.text(rect(x, y + 2, w, blh), line, style(FONT_TEXT));
  y += blh + 12;
  renderer.fillRect(x, y, w, 1, true);
  y += 10;

  // Buttons at the foot: Open and Close.
  const int btnH = 50;
  const int btnY = panel.bottom() - pad - btnH;
  const int btnW = (w - 12) / 2;
  const char* labels[2] = {tr(STR_BOOK_OPEN), tr(STR_BOOK_CLOSE)};
  for (int i = 0; i < 2; ++i) {
    const fui::Rect btn = rect(x + i * (btnW + 12), btnY, btnW, btnH);
    if (i == 0) {
      renderer.fillRoundedRect(btn.x, btn.y, btn.width, btn.height, 8, Color::Black);
    } else {
      renderer.drawRoundedRect(btn.x, btn.y, btn.width, btn.height, 2, 8, true);
    }
    const int ulh = t.lineHeight(FONT_UI);
    const auto st = style(FONT_UI, 1, fui::TextAlign::Center);
    t.text(rect(btn.x, btn.y + (btnH - ulh) / 2, btn.width, ulh), labels[i], i == 0 ? white(st) : st);
    addHit(screen, btn, MENU_ITEM, 20 + i);
  }

  // Summary, then tags, in what space is left.
  const int bottom = btnY - 14;
  std::string tagLine;
  if (info) {
    for (const auto& tag : info->subjects) {
      if (!tagLine.empty()) tagLine += " \xC2\xB7 ";
      tagLine += tag;
    }
  }
  const int slh = t.lineHeight(FONT_UI_SMALL);
  const int tagLines = tagLine.empty() ? 0 : std::min(5, std::max(2, (bottom - y) / slh / 3));
  const int tagTop = bottom - tagLines * slh;
  if (info && !info->description.empty()) {
    const int room = std::max(1, (tagTop - 10 - y) / blh);
    const int need = t.measureText(FONT_TEXT, info->description.c_str(), style(FONT_TEXT)).width / std::max(1, w - 40) + 2;
    const int lines = std::min(room, need);
    t.text(rect(x, y, w, lines * blh), info->description.c_str(), style(FONT_TEXT, static_cast<uint8_t>(lines)));
  }
  if (tagLines > 0) t.text(rect(x, tagTop, w, tagLines * slh), tagLine.c_str(), style(FONT_UI_SMALL, tagLines));
}

void BookshelfHomeUi::markFinished(const int b, const bool finished) {
  Book& book = books[b];
  const bool isXtc = FsHelpers::hasXtcExtension(book.path);
  auto epub = isXtc ? nullptr : makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
  auto xtc = isXtc ? makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint") : nullptr;
  if (!epub && !xtc) return;
  const std::string progressPath = (xtc ? xtc->getCachePath() : epub->getCachePath()) + "/progress.bin";
  if (finished && xtc) {
    if (!xtc->load()) return;
    xtc->setupCacheDir();
    const uint32_t pages = xtc->getPageCount();
    const uint8_t data[4] = {static_cast<uint8_t>(pages), static_cast<uint8_t>(pages >> 8),
                             static_cast<uint8_t>(pages >> 16), static_cast<uint8_t>(pages >> 24)};
    HalFile file;
    if (Storage.openFileForWrite("HOME", progressPath, file)) {
      file.write(data, sizeof(data));
      file.close();
    }
    noteFinishedInRecent(b);
  } else if (finished) {
    // The position the reader saves past the last chapter: the book is done.
    if (!epub->load(true, true)) {
      LOG_ERR("HOME", "Cannot open book to mark finished");
      return;
    }
    epub->setupCacheDir();
    const int count = epub->getSpineItemsCount();
    const uint8_t data[6] = {static_cast<uint8_t>(count & 0xFF), static_cast<uint8_t>(count >> 8), 0, 0, 1, 0};
    HalFile file;
    if (Storage.openFileForWrite("HOME", progressPath, file)) {
      file.write(data, sizeof(data));
      file.close();
    }
    noteFinishedInRecent(b);
  } else {
    if (Storage.exists(progressPath.c_str())) Storage.remove(progressPath.c_str());
    RECENT_BOOKS.removeByPath(book.path);
    bookLists::forgetOpened(book.path);
    book.recent = false;
    const int rank = book.recentRank;
    if (rank >= 0)
      for (auto& other : books)
        if (other.recentRank > rank) --other.recentRank;
    book.recentRank = -1;
    book.progress = -1;
  }
  book.reading = false;
  book.inProgress = false;
  book.finished = finished;
  setRead(book.path, finished);
  if (finished) readHistory::recordFinish(book.path);
  if (hasHero && hero.path == book.path) {
    progress = book.progress;
    minutesLeft = chapterMinutesLeft = -1;  // finished or not started: no time left to show
  }
  afterBookChange();
}

void BookshelfHomeUi::noteFinishedInRecent(const int b) {
  Book& book = books[b];
  if (book.recentRank < 0) {
    RECENT_BOOKS.addBook(book.path, book.title, "", "");
    for (auto& other : books)
      if (other.recentRank >= 0) ++other.recentRank;
    book.recentRank = 0;
  }
  book.recent = true;
  book.progress = 100;
}

// From the beginning again: the saved place goes, the finished tick stays.
void BookshelfHomeUi::startAgain(const int b) {
  const std::string& path = books[b].path;
  std::string cache;
  if (FsHelpers::hasXtcExtension(path)) {
    if (auto xtc = makeUniqueNoThrow<Xtc>(path, "/.crosspoint")) cache = xtc->getCachePath();
  } else if (auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint")) {
    cache = epub->getCachePath();
  }
  const std::string saved = cache + "/progress.bin";
  if (!cache.empty() && Storage.exists(saved.c_str())) Storage.remove(saved.c_str());
  bookLists::setRereading(path, true);
}

void BookshelfHomeUi::markUnopened(const int b) {
  // Back to how it was before it was opened: no saved place, not in Recent,
  // not facing out, and off the card if it was there.
  const std::string path = books[b].path;
  if (previewing) endPreview();
  markFinished(b, false);
  if (!hasHero || hero.path != path) return;
  hasHero = false;
  for (const int r : recentOrder) {
    if (!books[r].reading) continue;
    hero = RecentBook{books[r].path, books[r].title, "", books[r].coverBmpPath};
    hasHero = true;
    break;
  }
  loadHero();
  coverCache.invalidate(0);
}

void BookshelfHomeUi::afterBookChange() {
  recentOrder.clear();
  for (size_t b = 0; b < books.size(); ++b)
    if (books[b].recentRank >= 0) recentOrder.push_back(static_cast<int>(b));
  std::sort(recentOrder.begin(), recentOrder.end(),
            [&](int a, int b) { return books[a].recentRank < books[b].recentRank; });
  if (view == View::Shelves) shelfList = tabBooks();
  if (layoutWidth > 0) paginate(layoutWidth, layoutHeight);
  gridPage = std::min(gridPage, std::max(0, viewPageCount() - 1));
  coversDirty = true;
  coverCache.invalidate();
}

// ---------------------------------------------------------------------------
// Reading calendar.

namespace {
// 0 = Monday .. 6 = Sunday.
int weekdayMonday(int y, int m, int d) {
  static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) y -= 1;
  const int sunday0 = (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
  return (sunday0 + 6) % 7;
}
int daysInMonth(int y, int m) {
  static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
  return d[m - 1];
}
// Day number for a YYYYMMDD date, for counting streaks across months.
long dayIndex(uint32_t ymd) {
  int y = static_cast<int>(ymd / 10000), m = static_cast<int>(ymd / 100 % 100), d = static_cast<int>(ymd % 100);
  if (m < 3) {
    y -= 1;
    m += 12;
  }
  return 365L * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d;
}
}  // namespace

void BookshelfHomeUi::openCalendar() {
  struct tm now {};
  if (halClock.isAvailable() && halClock.localTime(now) && now.tm_year >= 120) {
    calYear = now.tm_year + 1900;
    calMonth = now.tm_mon + 1;
    calToday = static_cast<uint32_t>(calYear * 10000 + calMonth * 100 + now.tm_mday);
  } else {
    calYear = 2026;
    calMonth = 1;
    calToday = 0;
  }
  readingSpeed::flush();
  calendarOpen = true;
  loadCalendar();
}

// A book's title from its logged path: by path, else by file name (a book that
// has moved), else the file name itself.
std::string BookshelfHomeUi::titleForPath(const std::string& path) const {
  for (const auto& b : books)
    if (b.path == path) return b.title;
  const size_t slash = path.find_last_of('/');
  const std::string file = slash == std::string::npos ? "/" + path : path.substr(slash);
  for (const auto& b : books)
    if (b.path.size() >= file.size() && b.path.compare(b.path.size() - file.size(), file.size(), file) == 0)
      return b.title;
  const size_t dot = file.find_last_of('.');
  return file.substr(1, dot == std::string::npos || dot == 0 ? std::string::npos : dot - 1);
}

void BookshelfHomeUi::loadCalendar() {
  calDays.assign(31, CalendarDay{});
  calMonthSeconds = 0;
  calDaysRead = 0;
  calStreak = 0;
  std::string text;
  if (!Storage.exists(readingSpeed::LOG_PATH) ||
      !Storage.readFileToString("HOME", readingSpeed::LOG_PATH, 2 * 1024 * 1024, text))
    return;
  std::vector<std::pair<long, uint32_t>> dayTotals;  // day number, seconds read
  const uint32_t monthKey = static_cast<uint32_t>(calYear * 100 + calMonth);
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(start, end - start);
    start = end + 1;
    const size_t t1 = line.find('\t');
    const size_t t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
    if (t2 == std::string::npos) continue;
    const uint32_t ymd = static_cast<uint32_t>(strtoul(line.c_str(), nullptr, 10));
    const uint32_t secs = static_cast<uint32_t>(strtoul(line.c_str() + t1 + 1, nullptr, 10));
    if (ymd < 20000101 || secs == 0 || ymd % 100 < 1 || ymd % 100 > 31 || ymd / 100 % 100 < 1 || ymd / 100 % 100 > 12)
      continue;
    const long di = dayIndex(ymd);
    // Newest last in the log, so a day's earlier sessions are near the end.
    auto total = std::find_if(dayTotals.rbegin(), dayTotals.rend(), [&](const auto& p) { return p.first == di; });
    if (total == dayTotals.rend()) {
      dayTotals.push_back({di, secs});
    } else {
      total->second += secs;
    }
    if (ymd / 100 != monthKey) continue;
    CalendarDay& day = calDays[ymd % 100 - 1];
    day.seconds += secs;
    calMonthSeconds += secs;
    const size_t t3 = line.find('\t', t2 + 1);
    const std::string title = titleForPath(line.substr(t2 + 1, t3 == std::string::npos ? t3 : t3 - t2 - 1));
    bool merged = false;
    for (auto& e : day.books)
      if (e.first == title) {
        e.second += secs;
        merged = true;
      }
    if (!merged) day.books.emplace_back(title, secs);
  }
  for (auto& day : calDays) {
    if (day.seconds >= 60) ++calDaysRead;
    std::sort(day.books.begin(), day.books.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
  }
  // Streak: days in a row up to today (or yesterday, if today is still to
  // come). Under a minute isn't a day read, here or in the grid.
  if (calToday != 0) {
    std::vector<long> readDays;
    for (const auto& [d, secs] : dayTotals)
      if (secs >= 60) readDays.push_back(d);
    std::sort(readDays.begin(), readDays.end());
    long d = dayIndex(calToday);
    if (!std::binary_search(readDays.begin(), readDays.end(), d)) --d;
    while (std::binary_search(readDays.begin(), readDays.end(), d)) {
      ++calStreak;
      --d;
    }
  }
}

void BookshelfHomeUi::drawCalendar(UiScreen& screen, const fui::Rect area) {
  auto& t = screen.target();
  renderer.fillRect(area.x, area.y, area.width, area.height, false);
  const int pad = 14;
  const int x0 = area.x + pad;
  const int w = area.width - 2 * pad;
  // Below the top band, where a tap opens the light panel.
  int y = area.y + 50;

  // Month and arrows.
  static const StrId months[12] = {StrId::STR_MONTH_1, StrId::STR_MONTH_2,  StrId::STR_MONTH_3,  StrId::STR_MONTH_4,
                                   StrId::STR_MONTH_5, StrId::STR_MONTH_6,  StrId::STR_MONTH_7,  StrId::STR_MONTH_8,
                                   StrId::STR_MONTH_9, StrId::STR_MONTH_10, StrId::STR_MONTH_11, StrId::STR_MONTH_12};
  char title[48];
  snprintf(title, sizeof(title), "%s %d", I18N.get(months[calMonth - 1]), calYear);
  const int tlh = t.lineHeight(FONT_TITLE);
  t.text(rect(x0, y, w, tlh), title, style(FONT_TITLE, 1, fui::TextAlign::Center));
  for (int i = 0; i < 2; ++i) {
    const int cx = i == 0 ? x0 + 24 : x0 + w - 24;
    const int cy = y + tlh / 2;
    const int dir = i == 0 ? -1 : 1;
    t.triangle(fui::Point{static_cast<int16_t>(cx + dir * 9), static_cast<int16_t>(cy)},
               fui::Point{static_cast<int16_t>(cx - dir * 7), static_cast<int16_t>(cy - 11)},
               fui::Point{static_cast<int16_t>(cx - dir * 7), static_cast<int16_t>(cy + 11)},
               fui::Paint::solid(fui::Color::Black));
    addHit(screen, rect(cx - 30, y - 8, 60, tlh + 16), MENU_ITEM, 30 + i);
  }
  y += tlh + 4;

  // Month summary.
  char summary[96];
  const unsigned hours = calMonthSeconds / 3600, mins = calMonthSeconds / 60 % 60;
  snprintf(summary, sizeof(summary), "%uh %02um \xC2\xB7 %d %s \xC2\xB7 %d %s", hours, mins, calDaysRead,
           tr(STR_CAL_DAYS_READ), calStreak, tr(STR_CAL_DAY_STREAK));
  const int mlh = t.lineHeight(FONT_META);
  t.text(rect(x0, y, w, mlh), summary, style(FONT_META, 1, fui::TextAlign::Center));
  y += mlh + 10;

  // Weekday initials, Monday first.
  static const StrId days[7] = {StrId::STR_WEEKDAY_MON, StrId::STR_WEEKDAY_TUE, StrId::STR_WEEKDAY_WED,
                                StrId::STR_WEEKDAY_THU, StrId::STR_WEEKDAY_FRI, StrId::STR_WEEKDAY_SAT,
                                StrId::STR_WEEKDAY_SUN};
  const int cellW = w / 7;
  const int slh = t.lineHeight(FONT_UI_SMALL);
  for (int d = 0; d < 7; ++d)
    t.text(rect(x0 + d * cellW, y, cellW, slh), I18N.get(days[d]), style(FONT_UI_SMALL, 1, fui::TextAlign::Center));
  y += slh + 6;

  // Close button at the foot.
  const int btnH = 48;
  const int btnY = area.bottom() - pad - btnH;
  const fui::Rect btn = rect(x0 + w / 4, btnY, w / 2, btnH);
  renderer.drawRoundedRect(btn.x, btn.y, btn.width, btn.height, 2, 8, true);
  const int ulh = t.lineHeight(FONT_UI);
  t.text(rect(btn.x, btn.y + (btnH - ulh) / 2, btn.width, ulh), tr(STR_BOOK_CLOSE),
         style(FONT_UI, 1, fui::TextAlign::Center));
  addHit(screen, btn, MENU_ITEM, 32);

  // The month grid.
  const int first = weekdayMonday(calYear, calMonth, 1);
  const int count = daysInMonth(calYear, calMonth);
  const int rows = (first + count + 6) / 7;
  const int gridH = btnY - 12 - y;
  const int cellH = gridH / rows;
  renderer.drawRect(x0, y, cellW * 7, cellH * rows, true);
  calGX = x0;
  calGY = y;
  calCellW = cellW;
  calCellH = cellH;
  calFirst = first;
  calCount = count;
  calRows = rows;
  addHit(screen, rect(x0, y, cellW * 7, cellH * rows), MENU_ITEM, 33);
  for (int r = 1; r < rows; ++r) renderer.fillRect(x0, y + r * cellH, cellW * 7, 1, true);
  for (int c = 1; c < 7; ++c) renderer.fillRect(x0 + c * cellW, y, 1, cellH * rows, true);
  const int barH = slh - 2;
  for (int day = 1; day <= count; ++day) {
    const int slot = first + day - 1;
    const fui::Rect cell = rect(x0 + (slot % 7) * cellW, y + (slot / 7) * cellH, cellW, cellH);
    const CalendarDay& info = calDays[day - 1];
    char num[4];
    snprintf(num, sizeof(num), "%d", day);
    const uint32_t ymd = static_cast<uint32_t>(calYear * 10000 + calMonth * 100 + day);
    if (ymd == calToday) {
      renderer.fillRoundedRect(cell.x + 3, cell.y + 3, slh + 8, slh + 4, (slh + 4) / 2, Color::Black);
      t.text(rect(cell.x + 3, cell.y + 5, slh + 8, slh), num, white(style(FONT_UI_SMALL, 1, fui::TextAlign::Center)));
    } else {
      t.text(rect(cell.x + 5, cell.y + 5, cellW, slh), num, style(FONT_UI_SMALL));
    }
    if (info.seconds < 60) continue;
    // Time read, tucked under the day's number.
    char mins[12];
    const unsigned m = info.seconds / 60;
    if (m >= 60) {
      snprintf(mins, sizeof(mins), "%uh%02u", m / 60, m % 60);
    } else {
      snprintf(mins, sizeof(mins), "%um", m);
    }
    t.text(rect(cell.x + 5, cell.y + slh, cellW - 8, slh), mins, style(FONT_UI_SMALL));
    // The day's books stacked at the foot of the cell, most read on top, each
    // in its own shade. The bars slim down to fit more; beyond that the last
    // row says how many more there were.
    const int n = static_cast<int>(info.books.size());
    const int room = (cell.bottom() - 1) - (cell.y + 2 * slh - 2);
    const int slimH = std::min(slh - 7, 15);
    const int slots = std::max(1, room / (slimH + 1));
    // A very low cell still shows two books, as thin bars without names.
    const bool thin = n > 1 && slots < 2;
    const int rowsShown = thin ? std::min(n, 3) : std::min(n, slots);
    const int named = !thin && n > slots ? slots - 1 : rowsShown;
    const int bh = thin ? std::max(4, room / rowsShown - 1) : std::clamp(room / rowsShown - 1, slimH, barH);
    // Three rows are low, so their names use a smaller font.
    const int font = n > 2 && bh < slh - 4 ? TINY_FONT_ID : SMALL_FONT_ID;
    const Color barShades[3] = {Color::DarkGray, Color::LightGray, Color::White};
    for (int i = 0; i < rowsShown; ++i) {
      const int by = cell.bottom() - 1 - (rowsShown - i) * (bh + 1);
      const auto put = [&](const std::string& text, const int f, const bool centred, const bool black) {
        const int tw = renderer.getTextWidth(f, text.c_str());
        // Capitals sit in the middle of the bar; tails may hang below the line.
        const int cap = renderer.getFontAscenderSize(f) * 3 / 4;
        const int ty = by + (bh - cap + 1) / 2 - (renderer.getFontAscenderSize(f) - cap);
        renderer.drawText(f, centred ? cell.x + (cellW - tw) / 2 : cell.x + 7, ty, text.c_str(), black);
      };
      if (i >= named) {
        put("+" + std::to_string(n - named), font, true, true);
        break;
      }
      const Color shade = barShades[i % 3];
      if (shade != Color::White) renderer.fillRectDither(cell.x + 3, by, cellW - 6, bh, tone(shade));
      if (n > 1) renderer.drawRect(cell.x + 3, by, cellW - 6, bh, true);
      if (thin) continue;
      std::string label = info.books[i].first;
      // The small cut has no letters past Hebrew; such titles keep the usual font.
      const bool known = std::all_of(label.begin(), label.end(), [](const char c) {
        const auto u = static_cast<uint8_t>(c);
        return u < 0xD8 || u == 0xE2;
      });
      const int f = known ? font : SMALL_FONT_ID;
      const int room = cellW - 13;
      // Cut short, "The Shards" and "The Score" would both read "The S".
      if (label.size() > 6 && strncasecmp(label.c_str(), "the ", 4) == 0 && renderer.getTextWidth(f, label.c_str()) > room)
        label.erase(0, 4);
      while (!label.empty() && renderer.getTextWidth(f, label.c_str()) > room) popUtf8(label);
      put(label, f, false, shade != Color::DarkGray);
    }
  }
}

void BookshelfHomeUi::loadDay(const uint32_t ymd) {
  calDay = ymd;
  dayBooks.clear();
  daySessions.clear();
  std::string text;
  if (!Storage.exists(readingSpeed::LOG_PATH) ||
      !Storage.readFileToString("HOME", readingSpeed::LOG_PATH, 2 * 1024 * 1024, text))
    return;
  char key[12];
  snprintf(key, sizeof(key), "%lu\t", static_cast<unsigned long>(ymd));
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    if (text.compare(start, 9, key) != 0) {
      start = end + 1;
      continue;
    }
    const std::string line = text.substr(start, end - start);
    start = end + 1;
    const size_t t1 = line.find('\t');
    const size_t t2 = line.find('\t', t1 + 1);
    if (t2 == std::string::npos) continue;
    const uint32_t secs = static_cast<uint32_t>(strtoul(line.c_str() + t1 + 1, nullptr, 10));
    const size_t t3 = line.find('\t', t2 + 1);
    const std::string path = line.substr(t2 + 1, t3 == std::string::npos ? std::string::npos : t3 - t2 - 1);
    uint32_t when = UINT32_MAX, pages = 0;
    if (t3 != std::string::npos) {
      char* next = nullptr;
      when = static_cast<uint32_t>(strtoul(line.c_str() + t3 + 1, &next, 10));
      if (next && *next == '\t') pages = static_cast<uint32_t>(strtoul(next + 1, nullptr, 10));
      if (when >= 86400) when = UINT32_MAX;
    }
    if (secs == 0) continue;
    auto it = std::find_if(dayBooks.begin(), dayBooks.end(), [&](const DayBook& b) { return b.path == path; });
    if (it == dayBooks.end()) {
      DayBook book;
      book.path = path;
      book.title = titleForPath(path);
      book.reread = readHistory::finishesBefore(path, ymd);
      dayBooks.push_back(std::move(book));
      it = dayBooks.end() - 1;
    }
    it->seconds += secs;
    it->pages += pages;
    daySessions.push_back(DaySession{static_cast<uint8_t>(it - dayBooks.begin()), when, secs});
  }
  // Most read first; sessions follow their book to its new place.
  std::vector<size_t> order(dayBooks.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(),
                   [&](size_t a, size_t b) { return dayBooks[a].seconds > dayBooks[b].seconds; });
  std::vector<uint8_t> place(order.size());
  std::vector<DayBook> sorted;
  for (size_t i = 0; i < order.size(); ++i) {
    place[order[i]] = static_cast<uint8_t>(i);
    sorted.push_back(std::move(dayBooks[order[i]]));
  }
  dayBooks = std::move(sorted);
  for (auto& s : daySessions) s.book = place[s.book];
  if (dayBooks.size() > 6) dayBooks.resize(6);
}

void BookshelfHomeUi::drawDay(UiScreen& screen, const fui::Rect area) {
  auto& t = screen.target();
  renderer.fillRect(area.x, area.y, area.width, area.height, false);
  const int pad = 14;
  const int x0 = area.x + pad;
  const int w = area.width - 2 * pad;
  int y = area.y + 50;  // below the light-panel band

  // Date and close.
  static const StrId names[7] = {StrId::STR_DAY_MONDAY,   StrId::STR_DAY_TUESDAY, StrId::STR_DAY_WEDNESDAY,
                                 StrId::STR_DAY_THURSDAY, StrId::STR_DAY_FRIDAY,  StrId::STR_DAY_SATURDAY,
                                 StrId::STR_DAY_SUNDAY};
  const int yy = static_cast<int>(calDay / 10000), mm = static_cast<int>(calDay / 100 % 100),
            dd = static_cast<int>(calDay % 100);
  char title[48];
  snprintf(title, sizeof(title), "%04d-%02d-%02d (%s)", yy, mm, dd, I18N.get(names[weekdayMonday(yy, mm, dd)]));
  const int ulh = t.lineHeight(FONT_UI);
  t.text(rect(x0, y, w - 50, ulh), title, style(FONT_UI));
  {
    const int cx = x0 + w - 16, cy = y + ulh / 2, r = 11;
    renderer.drawLine(cx - r, cy - r, cx + r, cy + r, 3, true);
    renderer.drawLine(cx - r, cy + r, cx + r, cy - r, 3, true);
    addHit(screen, rect(cx - 28, y - 10, 56, ulh + 20), MENU_ITEM, 34);
  }
  y += ulh + 14;

  // One row per book: show/hide box, title bar in its shade, time and pages.
  const Color shades[3] = {Color::DarkGray, Color::LightGray, Color::White};
  const int slh = t.lineHeight(FONT_UI_SMALL);
  const int rowH = std::max(34, slh + 10);
  const int timeW = t.measureText(FONT_UI_SMALL, "00:00:00 (000 pages)", style(FONT_UI_SMALL)).width + 6;
  const int box = 24;
  const int barX = x0 + box + 10;
  const int barW = w - (box + 10) - timeW - 8;
  if (dayBooks.empty()) {
    t.text(rect(x0, y, w, slh), tr(STR_CAL_NO_READING), style(FONT_UI_SMALL));
    y += rowH;
  }
  for (size_t i = 0; i < dayBooks.size(); ++i) {
    const DayBook& book = dayBooks[i];
    const int ry = y + static_cast<int>(i) * rowH;
    const int by = ry + (rowH - box) / 2;
    renderer.drawRect(x0, by, box, box, 2, true);
    if (book.shown) {
      renderer.drawLine(x0 + 5, by + 12, x0 + 10, by + 18, 2, true);
      renderer.drawLine(x0 + 10, by + 18, x0 + 19, by + 5, 2, true);
    }
    addHit(screen, rect(x0 - 6, ry, box + 14, rowH), MENU_ITEM, 40 + static_cast<int>(i));
    const Color shade = shades[i % 3];
    const fui::Rect bar = rect(barX, ry + 3, barW, rowH - 6);
    if (shade != Color::White) renderer.fillRectDither(bar.x, bar.y, bar.width, bar.height, tone(shade));
    renderer.drawRect(bar.x, bar.y, bar.width, bar.height, true);
    std::string label = book.title;
    if (book.reread > 0) {
      // A re-read: say which read it was, ahead of the title so it stays visible.
      label = readHistory::ordinal(book.reread + 1) + " " + tr(STR_READ_CHIP_LOWER) + " \xC2\xB7 " + label;
    }
    while (!label.empty() && t.measureText(FONT_UI_SMALL, label.c_str(), style(FONT_UI_SMALL)).width > barW - 14) {
      popUtf8(label);
    }
    const auto st = style(FONT_UI_SMALL);
    t.text(rect(bar.x + 7, bar.y + (bar.height - slh) / 2, barW - 10, slh), label.c_str(),
           shade == Color::DarkGray ? white(st) : st);
    addHit(screen, bar, MENU_ITEM, 50 + static_cast<int>(i));
    char when[40];
    const unsigned s = book.seconds;
    if (book.pages > 0) {
      snprintf(when, sizeof(when), "%02u:%02u:%02u (%u %s)", s / 3600, s / 60 % 60, s % 60,
               static_cast<unsigned>(book.pages), tr(STR_CAL_PAGES));
    } else {
      snprintf(when, sizeof(when), "%02u:%02u:%02u", s / 3600, s / 60 % 60, s % 60);
    }
    t.text(rect(x0 + w - timeW, ry + (rowH - slh) / 2, timeW, slh), when,
           style(FONT_UI_SMALL, 1, fui::TextAlign::Right));
  }
  y += static_cast<int>(std::max<size_t>(dayBooks.size(), 1)) * rowH + 8;

  // 24-hour timeline: a row per hour, ten-minute columns.
  const int labelW = t.measureText(FONT_UI_SMALL, "00:00", style(FONT_UI_SMALL)).width + 8;
  const int gx = x0 + labelW;
  const int gw = w - labelW;
  const int rh = (area.bottom() - pad - y) / 24;
  const int gh = rh * 24;
  for (int c = 0; c <= 6; ++c) renderer.fillRectDither(gx + c * gw / 6, y, 1, gh, tone(Color::LightGray));
  for (int r = 0; r <= 24; ++r) renderer.fillRectDither(gx, y + r * rh, gw, 1, tone(Color::LightGray));
  for (int h = 0; h < 24; ++h) {
    char hour[8];
    if (SETTINGS.clock12Hour()) {
      snprintf(hour, sizeof(hour), "%d %s", h % 12 == 0 ? 12 : h % 12, h < 12 ? "AM" : "PM");
    } else {
      snprintf(hour, sizeof(hour), "%02d:00", h);
    }
    t.text(rect(x0, y + h * rh + (rh - slh) / 2, labelW - 6, slh), hour, style(FONT_UI_SMALL));
  }
  for (const auto& s : daySessions) {
    if (s.start == UINT32_MAX || s.book >= dayBooks.size() || !dayBooks[s.book].shown) continue;
    const Color shade = shades[s.book % 3];
    const uint32_t from = s.start;
    const uint32_t to = std::min<uint32_t>(86400, s.start + s.seconds);
    for (uint32_t h = from / 3600; h * 3600 < to && h < 24; ++h) {
      const uint32_t a = std::max(from, h * 3600), b = std::min(to, (h + 1) * 3600);
      const int bx = gx + static_cast<int>((a - h * 3600) * gw / 3600);
      const int bw = std::max(3, static_cast<int>((b - a) * gw / 3600));
      const fui::Rect seg = rect(bx, y + static_cast<int>(h) * rh + 2, std::min(bw, gx + gw - bx), rh - 3);
      renderer.fillRect(seg.x, seg.y, seg.width, seg.height, false);
      if (shade != Color::White) renderer.fillRectDither(seg.x, seg.y, seg.width, seg.height, tone(shade));
      renderer.drawRect(seg.x, seg.y, seg.width, seg.height, true);
      if (seg.width > 34) {
        std::string label = dayBooks[s.book].title;
        bool cut = false;
        while (!label.empty() &&
               t.measureText(FONT_UI_SMALL, (label + (cut ? "..." : "")).c_str(), style(FONT_UI_SMALL)).width >
                   seg.width - 8) {
          popUtf8(label);
          cut = true;
        }
        if (cut) label += "...";
        const auto st = style(FONT_UI_SMALL, 1, fui::TextAlign::Center);
        t.text(rect(seg.x + 2, seg.y + (seg.height - slh) / 2, seg.width - 4, slh), label.c_str(),
               shade == Color::DarkGray ? white(st) : st);
      }
    }
  }
}

// ---------------------------------------------------------------------------
// Favourites

namespace {
constexpr const char* FAVOURITES_PATH = "/.crosspoint/favourites.txt";
}

namespace {
constexpr const char* READ_LIST_PATH = "/.crosspoint/read.txt";
std::vector<std::string> loadPathList(const char* file, bool* ok = nullptr);
}  // namespace

std::vector<std::string> BookshelfHomeUi::loadReadList() { return loadPathList(READ_LIST_PATH); }

void BookshelfHomeUi::setRead(const std::string& path, const bool read) {
  if (!read) bookLists::setRereading(path, false);
  bool ok = false;
  auto list = loadPathList(READ_LIST_PATH, &ok);
  if (!ok) return;  // never save over a list that could not be read
  const auto it = std::find(list.begin(), list.end(), path);
  if (read == (it != list.end())) return;
  if (read) {
    list.push_back(path);
  } else {
    list.erase(it);
  }
  std::string text = "# Books marked as read: one book path per line\n";
  for (const auto& p : list) text += p + "\n";
  bookLists::writeWhole(READ_LIST_PATH, text);
}

std::vector<std::string> BookshelfHomeUi::loadFavourites() { return loadPathList(FAVOURITES_PATH); }

namespace {
std::vector<std::string> loadPathList(const char* file, bool* ok) {
  std::vector<std::string> paths;
  std::string text;
  const bool read = bookLists::readWhole(file, text);
  if (ok) *ok = read;
  if (!read) return paths;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(start, end - start);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (!line.empty() && line[0] != '#') {
      if (line[0] != '/') line.insert(line.begin(), '/');
      paths.push_back(std::move(line));
    }
    start = end + 1;
  }
  return paths;
}
}  // namespace

void BookshelfHomeUi::saveFavourites(const std::vector<std::string>& paths) {
  std::string text = "# Bookshelf favourites: one book path per line\n";
  for (const auto& path : paths) text += path + "\n";
  bookLists::writeWhole(FAVOURITES_PATH, text);
}

// Adds or removes one favourite; returns whether it is a favourite now.
bool BookshelfHomeUi::flipFavourite(const std::string& path) {
  bool ok = false;
  auto favourites = loadPathList(FAVOURITES_PATH, &ok);
  const auto it = std::find(favourites.begin(), favourites.end(), path);
  const bool now = it == favourites.end();
  if (!ok) return !now;  // never save over a list that could not be read
  if (now) {
    favourites.push_back(path);
  } else {
    favourites.erase(it);
  }
  saveFavourites(favourites);
  return now;
}

void BookshelfHomeUi::toggleFavourite(const std::string& path) {
  const bool nowFavourite = flipFavourite(path);
  for (auto& book : books) {
    if (book.path == path) book.favourite = nowFavourite;
  }
  // Face-out books change width, so the pages are packed again (and a
  // Favourites tab gains or loses the book).
  if (view == View::Shelves) shelfList = tabBooks();
  if (layoutWidth > 0) paginate(layoutWidth, layoutHeight);
  coversDirty = true;
  coverCache.invalidate();
}

// ---------------------------------------------------------------------------
// Tabs (see AndyHazz's Bookshelf plugin: hold a tab to edit it).

namespace {
constexpr const char* TABS_PATH = "/.crosspoint/home_tabs.txt";
constexpr const char* SHELF_NAMES_PATH = "/.crosspoint/shelf_names.txt";

std::vector<std::string> splitTabs(const std::string& line) {
  std::vector<std::string> out;
  size_t start = 0;
  while (true) {
    const size_t end = line.find('\t', start);
    out.push_back(line.substr(start, end == std::string::npos ? std::string::npos : end - start));
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return out;
}

std::string clean(std::string s) {
  for (char& c : s)
    if (c == '\t' || c == '\n' || c == '\r') c = ' ';
  return s;
}
}  // namespace

std::vector<BookshelfHomeUi::TabDef> BookshelfHomeUi::defaultTabs() {
  std::vector<TabDef> out(3);
  out[0].source = Source::Recent;
  out[0].look = Look::Covers;
  out[0].order = Order::LastRead;
  out[1].source = Source::All;
  out[1].look = Look::Spines;
  out[1].order = Order::Folder;
  out[2].source = Source::Collections;
  out[2].look = Look::Covers;
  out[2].order = Order::Folder;
  return out;
}

void BookshelfHomeUi::loadTabs() {
  tabs.clear();
  activeTab = 1;
  std::string text;
  if (Storage.exists(TABS_PATH) && Storage.readFileToString("HOME", TABS_PATH, 8 * 1024, text)) {
    size_t start = 0;
    while (start < text.size()) {
      size_t end = text.find('\n', start);
      if (end == std::string::npos) end = text.size();
      std::string line = text.substr(start, end - start);
      start = end + 1;
      if (!line.empty() && line.back() == '\r') line.pop_back();
      const auto f = splitTabs(line);
      if (f.size() >= 2 && f[0] == "active") {
        activeTab = atoi(f[1].c_str());
        continue;
      }
      if (f.size() < 6 || tabs.size() >= MAX_TABS) continue;
      TabDef def;
      const int src = atoi(f[0].c_str()), look = atoi(f[1].c_str()), order = atoi(f[2].c_str());
      if (src < 0 || src >= static_cast<int>(Source::Count) || look < 0 || look >= static_cast<int>(Look::Count) ||
          order < 0 || order >= static_cast<int>(Order::Count))
        continue;
      def.source = static_cast<Source>(src);
      def.look = static_cast<Look>(look);
      def.order = static_cast<Order>(order);
      def.hidden = f[3] == "1";
      def.folder = f[4];
      def.name = f[5];
      tabs.push_back(def);
    }
  }
  if (tabs.empty() || visibleTabs().empty()) {
    tabs = defaultTabs();
    activeTab = 1;
  }
  activeTab = std::clamp(activeTab, 0, static_cast<int>(tabs.size()) - 1);
  capVisibleTabs(activeTab);
}

// Only so many tabs fit in the bar. The last ones over that are hidden, where
// "Show hidden tab" finds them; `keep` stays.
void BookshelfHomeUi::capVisibleTabs(const int keep) {
  int shown = static_cast<int>(std::count_if(tabs.begin(), tabs.end(), [](const TabDef& x) { return !x.hidden; }));
  for (int i = static_cast<int>(tabs.size()) - 1; i >= 0 && shown > MAX_VISIBLE_TABS; --i) {
    if (i == keep || tabs[i].hidden) continue;
    tabs[i].hidden = true;
    --shown;
  }
}

void BookshelfHomeUi::saveTabs() const {
  String out;
  char head[24];
  snprintf(head, sizeof(head), "active\t%d\n", activeTab);
  out += head;
  for (const auto& tb : tabs) {
    char nums[24];
    snprintf(nums, sizeof(nums), "%d\t%d\t%d\t%d\t", static_cast<int>(tb.source), static_cast<int>(tb.look),
             static_cast<int>(tb.order), tb.hidden ? 1 : 0);
    out += nums;
    out += clean(tb.folder).c_str();
    out += "\t";
    out += clean(tb.name).c_str();
    out += "\n";
  }
  Storage.ensureDirectoryExists("/.crosspoint");
  if (!Storage.writeFile(TABS_PATH, out)) LOG_ERR("HOME", "Cannot save tabs");
}

std::vector<int> BookshelfHomeUi::visibleTabs() const {
  std::vector<int> out;
  for (size_t i = 0; i < tabs.size() && static_cast<int>(out.size()) < MAX_VISIBLE_TABS; ++i)
    if (!tabs[i].hidden) out.push_back(static_cast<int>(i));
  return out;
}

const char* BookshelfHomeUi::sourceName(const Source source) const {
  switch (source) {
    case Source::All:
      return tr(STR_SRC_ALL);
    case Source::Recent:
      return tr(STR_TAB_RECENT);
    case Source::Collections:
      return tr(STR_TAB_COLLECTIONS);
    case Source::Favourites:
      return tr(STR_SRC_FAVOURITES);
    case Source::Reading:
      return tr(STR_SRC_READING);
    case Source::Finished:
      return tr(STR_SRC_FINISHED);
    case Source::Unread:
      return tr(STR_SRC_UNREAD);
    case Source::Collection:
      return tr(STR_SOURCE_ONE_COLLECTION);
    default:
      return tr(STR_SRC_FOLDER);
  }
}

const char* BookshelfHomeUi::lookName(const Look look) {
  return look == Look::Spines ? tr(STR_LOOK_SPINES) : look == Look::Covers ? tr(STR_LOOK_COVERS) : tr(STR_LOOK_LIST);
}

const char* BookshelfHomeUi::orderName(const Order order) {
  switch (order) {
    case Order::Folder:
      return tr(STR_ORDER_FOLDER);
    case Order::Series:
      return tr(STR_SORT_SERIES);
    case Order::Title:
      return tr(STR_SORT_TITLE);
    case Order::Author:
      return tr(STR_ORDER_AUTHOR);
    case Order::LastRead:
      return tr(STR_ORDER_LAST_READ);
    default:
      return tr(STR_ORDER_ADDED);
  }
}

std::string BookshelfHomeUi::tabLabel(const TabDef& tb) const {
  if (!tb.name.empty()) return tb.name;
  switch (tb.source) {
    case Source::All:
      return tr(STR_TAB_HOME);
    case Source::Folder: {
      return folderLabel(tb.folder);
    }
    case Source::Collection:
      return tb.folder.size() > 2 ? tb.folder.substr(2) : sourceName(tb.source);
    default:
      return sourceName(tb.source);
  }
}

BookshelfHomeUi::Look BookshelfHomeUi::defaultLook(const Source source) {
  return source == Source::All ? Look::Spines : Look::Covers;
}

BookshelfHomeUi::Order BookshelfHomeUi::defaultOrder(const Source source) {
  switch (source) {
    case Source::All:
    case Source::Collections:
      return Order::Folder;
    case Source::Folder:
    case Source::Collection:
      return Order::Series;
    case Source::Favourites:
      return Order::Title;
    case Source::Unread:
      return Order::Added;
    default:
      return Order::LastRead;
  }
}

std::vector<BookshelfHomeUi::Look> BookshelfHomeUi::looksFor(const Source source) const {
  if (source == Source::Collections) return {Look::Covers, Look::List};
  return {Look::Spines, Look::Covers, Look::List};
}

std::vector<BookshelfHomeUi::Order> BookshelfHomeUi::ordersFor(const Source source) const {
  if (source == Source::Collections) return {Order::Folder, Order::LastRead, Order::Added};
  if (source == Source::Folder || source == Source::Collection) return {Order::Series, Order::Title, Order::Author, Order::LastRead, Order::Added};
  return {Order::Folder, Order::Series, Order::Title, Order::Author, Order::LastRead, Order::Added};
}

// A folder tab holds every book inside its folder, sub-folders included.
// New tabs keep the folder's full path ("/books/Romance"); older ones only its
// name, which matches a folder of that name anywhere on the card.
bool BookshelfHomeUi::inFolder(const Book& book, const std::string& folder) {
  if (folder.empty()) return false;
  if (folder == "/") return book.path.find('/', 1) == std::string::npos;  // loose on the card, in no folder
  if (folder[0] == '/') return book.path.size() > folder.size() + 1 && book.path.compare(0, folder.size(), folder) == 0 &&
                               book.path[folder.size()] == '/';
  size_t start = 0;
  const size_t fileStart = book.path.find_last_of('/');
  while (start < fileStart) {
    const size_t end = book.path.find('/', start);
    if (end == std::string::npos || end > fileStart) break;
    if (end > start && book.path.compare(start, end - start, folder) == 0 && end - start == folder.size()) return true;
    start = end + 1;
  }
  return false;
}

std::string BookshelfHomeUi::folderLabel(const std::string& folder) const {
  if (folder.empty() || folder[0] != '/') {
    const int g = groupOf(folder);
    return g >= 0 ? groups[g] : folder;
  }
  const std::string name = folder == "/" ? std::string(tr(STR_SHELF_ALL_BOOKS)) : folder.substr(folder.find_last_of('/') + 1);
  for (const auto& p : shelfNames)
    if (p.first == name) return p.second;
  return name;
}

std::vector<std::string> BookshelfHomeUi::folderPaths() const {
  // Every folder that holds books, directly or in a sub-folder, A to Z.
  std::vector<std::string> out;
  for (const auto& b : books) {
    size_t end = b.path.find('/', 1);
    const size_t fileStart = b.path.find_last_of('/');
    if (fileStart == 0 && std::find(out.begin(), out.end(), "/") == out.end()) out.push_back("/");
    while (end != std::string::npos && end <= fileStart) {
      std::string dir = b.path.substr(0, end);
      if (std::find(out.begin(), out.end(), dir) == out.end()) out.push_back(dir);
      end = b.path.find('/', end + 1);
    }
  }
  std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
  return out;
}

std::string BookshelfHomeUi::folderOfGroup(const int g) const {
  for (const auto& b : books) {
    if (static_cast<int>(b.group) != g) continue;
    const size_t slash = b.path.find_last_of('/');
    if (slash == 0) return "/";
    if (slash != std::string::npos) return b.path.substr(0, slash);
  }
  return groupKeys[g];
}

int BookshelfHomeUi::groupOf(const std::string& folder) const {
  for (size_t g = 0; g < groupKeys.size(); ++g)
    if (groupKeys[g] == folder) return static_cast<int>(g);
  return -1;
}

void BookshelfHomeUi::sortBooks(std::vector<int>& items, const Order order) const {
  const auto byTitle = [&](int a, int b) { return strcasecmp(books[a].title.c_str(), books[b].title.c_str()) < 0; };
  switch (order) {
    case Order::Folder:
      break;  // the library's own order: folder, then file name
    case Order::Title:
      std::stable_sort(items.begin(), items.end(), byTitle);
      break;
    case Order::Author:
      std::stable_sort(items.begin(), items.end(), [&](int a, int b) {
        const auto& x = books[a].author;
        const auto& y = books[b].author;
        if (x.empty() != y.empty()) return y.empty();
        const int c = strcasecmp(x.c_str(), y.c_str());
        return c != 0 ? c < 0 : byTitle(a, b);
      });
      break;
    case Order::LastRead:
      std::stable_sort(items.begin(), items.end(), [&](int a, int b) {
        const int ra = books[a].recentRank < 0 ? 10000 : books[a].recentRank;
        const int rb = books[b].recentRank < 0 ? 10000 : books[b].recentRank;
        return ra < rb;
      });
      break;
    case Order::Added:
      std::stable_sort(items.begin(), items.end(), [&](int a, int b) {
        const int ra = books[a].addedRank < 0 ? 30000 : books[a].addedRank;
        const int rb = books[b].addedRank < 0 ? 30000 : books[b].addedRank;
        return ra < rb;
      });
      break;
    case Order::Series:
    default: {
      // Each series together in reading order, placed where its first book
      // falls; other books keep their place.
      std::vector<std::pair<std::string, int>> anchor;
      for (size_t k = 0; k < items.size(); ++k) {
        const Book& x = books[items[k]];
        if (x.series.empty()) continue;
        if (std::none_of(anchor.begin(), anchor.end(), [&](const auto& p) { return p.first == x.series; }))
          anchor.push_back({x.series, static_cast<int>(k)});
      }
      std::vector<std::tuple<int, int, int, int>> keyed;
      for (size_t k = 0; k < items.size(); ++k) {
        const Book& x = books[items[k]];
        int a = static_cast<int>(k);
        if (!x.series.empty())
          for (const auto& p : anchor)
            if (p.first == x.series) a = p.second;
        keyed.emplace_back(a, x.series.empty() ? 0 : x.seriesNumber, static_cast<int>(k), items[k]);
      }
      std::sort(keyed.begin(), keyed.end());
      for (size_t k = 0; k < keyed.size(); ++k) items[k] = std::get<3>(keyed[k]);
      break;
    }
  }
}

std::vector<int> BookshelfHomeUi::tabBooks() const {
  std::vector<int> items;
  if (tabs.empty()) return items;
  const TabDef& tb = tab();
  const int pinned = tb.source == Source::Collection ? groupOfKey(tb.folder) : -1;
  for (size_t i = 0; i < books.size(); ++i) {
    const Book& b = books[i];
    bool keep = false;
    switch (tb.source) {
      case Source::All:
      case Source::Collections:
        keep = true;
        break;
      case Source::Recent:
        keep = b.recentRank >= 0 && b.recentRank < RECENT_SHOWN;
        break;
      case Source::Favourites:
        keep = b.favourite;
        break;
      case Source::Reading:
        keep = b.inProgress;
        break;
      case Source::Finished:
        keep = b.finished || b.progress >= 100;
        break;
      case Source::Unread:
        keep = !b.recent && !b.finished && b.progress < 100;
        break;
      case Source::Folder:
        keep = inFolder(b, tb.folder);
        break;
      case Source::Collection:
        keep = pinned >= 0 && inGroup(i, pinned);
        break;
      default:
        break;
    }
    if (keep) items.push_back(static_cast<int>(i));
  }
  sortBooks(items, tb.order);
  return items;
}

std::vector<int> BookshelfHomeUi::tabGroups() const {
  std::vector<int> items;
  for (size_t g = 0; g < groups.size(); ++g) items.push_back(static_cast<int>(g));
  if (tabs.empty()) return items;
  const Order order = tab().order;
  if (order == Order::Folder) {
    std::stable_sort(items.begin(), items.end(),
                     [&](int a, int b) { return strcasecmp(groups[a].c_str(), groups[b].c_str()) < 0; });
  } else {
    // Last read / recently added: by the group's newest book.
    std::vector<int> key(groups.size(), 30000);
    for (size_t g = 0; g < groups.size(); ++g)
      for (size_t b = 0; b < books.size(); ++b) {
        const int k = order == Order::LastRead ? books[b].recentRank : books[b].addedRank;
        if (k >= 0 && inGroup(b, static_cast<int>(g))) key[g] = std::min(key[g], k);
      }
    std::stable_sort(items.begin(), items.end(), [&](int a, int b) { return key[a] < key[b]; });
  }
  // Your own collections first, then folders, then series.
  const auto rank = [&](int g) {
    const auto k = groupKind(g);
    return k == GroupKind::Mine ? 0 : k == GroupKind::Folder ? 1 : 2;
  };
  std::stable_sort(items.begin(), items.end(), [&](int a, int b) { return rank(a) < rank(b); });
  return items;
}

void BookshelfHomeUi::rebuildShelfList() {
  shelfList.clear();
  if (view == View::Shelves) shelfList = tabBooks();
  layoutWidth = layoutHeight = 0;  // pack the pages again on the next draw
}

void BookshelfHomeUi::selectTab(int index) {
  if (tabs.empty()) tabs = defaultTabs();
  index = std::clamp(index, 0, static_cast<int>(tabs.size()) - 1);
  if (tabs[index].hidden) index = visibleTabs().empty() ? 0 : visibleTabs().front();
  if (index != activeTab) {
    page = 0;
    activeTab = index;
    saveTabs();
  }
  if (previewing) endPreview();
  openGroup = -1;
  const TabDef& tb = tab();
  view = tb.source == Source::Collections ? View::Collections : tb.look == Look::Spines ? View::Shelves : View::Recent;
  gridPage = 0;
  rebuildShelfList();
  coversDirty = true;
  coverCache.invalidate();
}

void BookshelfHomeUi::addTab(TabDef def) {
  if (tabs.size() >= MAX_TABS) return;
  const int at = tabEdit >= 0 ? tabEdit + 1 : static_cast<int>(tabs.size());
  tabs.insert(tabs.begin() + at, def);
  if (activeTab >= at) ++activeTab;
  capVisibleTabs(at);
  tabEdit = at;
  saveTabs();
  selectTab(at);
}

int BookshelfHomeUi::perPage() const {
  if (view != View::Collection && !tabs.empty() && tab().look == Look::List) return std::max(1, listRows);
  return GRID_PER_PAGE;
}

// --- Picker ---------------------------------------------------------------

void BookshelfHomeUi::openPicker(const Pick kind) {
  pick = kind;
  pickPage = 0;
  pickLabels.clear();
  pickValues.clear();
  pickCurrent = -1;
  const TabDef* tb = tabEdit >= 0 && tabEdit < static_cast<int>(tabs.size()) ? &tabs[tabEdit] : nullptr;
  switch (kind) {
    case Pick::Source:
    case Pick::NewSource:
      for (int s = 0; s < static_cast<int>(Source::Count); ++s) {
        pickLabels.push_back(sourceName(static_cast<Source>(s)));
        pickValues.push_back(s);
        if (kind == Pick::Source && tb && static_cast<int>(tb->source) == s) pickCurrent = s;
      }
      break;
    case Pick::Folder:
    case Pick::NewFolder: {
      pickFolders = folderPaths();
      for (size_t i = 0; i < pickFolders.size(); ++i) {
        const std::string& dir = pickFolders[i];
        if (kind == Pick::Folder && tb && tb->source == Source::Folder && tb->folder == dir)
          pickCurrent = static_cast<int>(i);
        // Shown without the leading slash, and without "books/" in front.
        std::string label = dir == "/" ? folderLabel(dir) : dir.substr(1);
        if (label.size() > 6 && strncasecmp(label.c_str(), "books/", 6) == 0) label = label.substr(6);
        pickLabels.push_back(label);
        pickValues.push_back(static_cast<int>(i));
      }
      break;
    }
    case Pick::Collection:
    case Pick::NewCollection:
      pickKeys.clear();
      for (int g = static_cast<int>(folderGroups); g < static_cast<int>(groupKeys.size()); ++g) {
        const std::string key = groupKey(g);
        if (kind == Pick::Collection && tb && tb->source == Source::Collection && tb->folder == key)
          pickCurrent = static_cast<int>(pickKeys.size());
        pickLabels.push_back(groupKind(g) == GroupKind::Series ? std::string(tr(STR_SORT_SERIES)) + ": " + groups[g]
                                                               : groups[g]);
        pickValues.push_back(static_cast<int>(pickKeys.size()));
        pickKeys.push_back(key);
      }
      break;
    case Pick::AddTo:
      pickLabels.push_back(tr(STR_NEW_COLLECTION));
      pickValues.push_back(-1);
      if (pickBook == -2 || (pickBook >= 0 && pickBook < static_cast<int>(books.size())))
        for (size_t c = 0; c < collections.size(); ++c) {
          const auto& paths = collections[c].paths;
          if (pickBook >= 0 && std::find(paths.begin(), paths.end(), books[pickBook].path) != paths.end()) continue;
          pickLabels.push_back(collections[c].name);
          pickValues.push_back(static_cast<int>(c));
        }
      break;
    case Pick::Look:
      if (!tb) break;
      for (const Look l : looksFor(tb->source)) {
        if (l == tb->look) pickCurrent = static_cast<int>(pickValues.size());
        pickLabels.push_back(lookName(l));
        pickValues.push_back(static_cast<int>(l));
      }
      break;
    case Pick::Order:
      if (!tb) break;
      for (const Order o : ordersFor(tb->source)) {
        if (o == tb->order) pickCurrent = static_cast<int>(pickValues.size());
        pickLabels.push_back(tb->source == Source::Collections && o == Order::Folder ? tr(STR_ORDER_NAME)
                                                                                     : orderName(o));
        pickValues.push_back(static_cast<int>(o));
      }
      break;
    case Pick::Hidden:
      for (size_t i = 0; i < tabs.size(); ++i) {
        if (!tabs[i].hidden) continue;
        pickLabels.push_back(tabLabel(tabs[i]));
        pickValues.push_back(static_cast<int>(i));
      }
      break;
    default:
      break;
  }
  if (pickValues.empty()) pick = Pick::None;
}

void BookshelfHomeUi::choosePick(const int index) {
  if (index < 0 || index >= static_cast<int>(pickValues.size())) return;
  const int v = pickValues[index];
  const Pick kind = pick;
  pick = Pick::None;
  TabDef* tb = tabEdit >= 0 && tabEdit < static_cast<int>(tabs.size()) ? &tabs[tabEdit] : nullptr;
  const auto refresh = [&] {
    saveTabs();
    selectTab(activeTab);
  };
  switch (kind) {
    case Pick::Source: {
      if (!tb) return;
      const auto src = static_cast<Source>(v);
      if (src == Source::Folder) {
        openPicker(Pick::Folder);
        return;
      }
      if (src == Source::Collection) {
        openPicker(Pick::Collection);
        return;
      }
      tb->source = src;
      tb->folder.clear();
      tb->look = defaultLook(src);
      tb->order = defaultOrder(src);
      refresh();
      return;
    }
    case Pick::NewSource: {
      const auto src = static_cast<Source>(v);
      if (src == Source::Folder) {
        openPicker(Pick::NewFolder);
        return;
      }
      if (src == Source::Collection) {
        openPicker(Pick::NewCollection);
        return;
      }
      TabDef def;
      def.source = src;
      def.look = defaultLook(src);
      def.order = defaultOrder(src);
      addTab(def);
      return;
    }
    case Pick::Folder:
      if (!tb || v < 0 || v >= static_cast<int>(pickFolders.size())) return;
      tb->source = Source::Folder;
      tb->folder = pickFolders[v];
      tb->look = defaultLook(Source::Folder);
      tb->order = defaultOrder(Source::Folder);
      refresh();
      return;
    case Pick::NewFolder: {
      if (v < 0 || v >= static_cast<int>(pickFolders.size())) return;
      TabDef def;
      def.source = Source::Folder;
      def.folder = pickFolders[v];
      def.look = defaultLook(Source::Folder);
      def.order = defaultOrder(Source::Folder);
      addTab(def);
      return;
    }
    case Pick::Collection:
      if (!tb || v < 0 || v >= static_cast<int>(pickKeys.size())) return;
      tb->source = Source::Collection;
      tb->folder = pickKeys[v];
      tb->look = defaultLook(Source::Collection);
      tb->order = defaultOrder(Source::Collection);
      refresh();
      return;
    case Pick::NewCollection: {
      if (v < 0 || v >= static_cast<int>(pickKeys.size())) return;
      TabDef def;
      def.source = Source::Collection;
      def.folder = pickKeys[v];
      def.look = defaultLook(Source::Collection);
      def.order = defaultOrder(Source::Collection);
      addTab(def);
      return;
    }
    case Pick::AddTo:
      if (v >= 0) {
        if (pickBook == -2) {
          for (const int b : selected) addToCollection(b, v);
          endSelecting();
        } else {
          addToCollection(pickBook, v);
        }
      }
      pickBook = -1;
      return;
    case Pick::Look:
      if (!tb) return;
      tb->look = static_cast<Look>(v);
      refresh();
      return;
    case Pick::Order:
      if (!tb) return;
      tb->order = static_cast<Order>(v);
      refresh();
      return;
    case Pick::Hidden: {
      if (v < 0 || v >= static_cast<int>(tabs.size())) return;
      tabs[v].hidden = false;
      capVisibleTabs(v);
      saveTabs();
      selectTab(v);
      return;
    }
    default:
      return;
  }
}

// --- Drawing the editor, picker and shelf-name menu -----------------------

namespace {
struct Card {
  int x, y, w, h;
};
}  // namespace

void BookshelfHomeUi::drawTabEditor(UiScreen& screen, const fui::Rect sr) {
  auto& t = screen.target();
  const TabDef& tb = tabs[tabEdit];
  const auto shown = visibleTabs();
  const bool hasHidden = std::any_of(tabs.begin(), tabs.end(), [](const TabDef& x) { return x.hidden; });
  const int rowH = 50;
  const int w = std::min(440, sr.width - 40);
  const int titleH = t.lineHeight(FONT_META) + 26;
  const int rows = 8;
  const int h = titleH + rowH * rows + 10;
  const int x = sr.x + (sr.width - w) / 2;
  const int y = sr.y + std::max(10, (sr.height - h) / 2);
  renderer.fillRect(x + 6, y + 6, w, h, true);
  renderer.fillRoundedRect(x, y, w, h, 10, Color::White);
  renderer.drawRoundedRect(x, y, w, h, 2, 10, true);
  char title[96];
  snprintf(title, sizeof(title), tr(STR_TAB_EDITING), tabLabel(tb).c_str());
  t.text(rect(x + 16, y + 13, w - 32, t.lineHeight(FONT_META)), title, style(FONT_META, 1, fui::TextAlign::Center, true));
  // Also catches taps on the card's empty parts, so they don't close it.
  addHit(screen, rect(x, y, w, h), MENU_ITEM, 57);
  const int lh = t.lineHeight(FONT_UI);
  const int slh = t.lineHeight(FONT_UI_SMALL);
  int ry = y + titleH;
  // Setting rows: name on the left, value and a chevron on the right.
  const std::string values[4] = {tabLabel(tb), sourceName(tb.source), lookName(tb.look),
                                 tb.source == Source::Collections && tb.order == Order::Folder ? tr(STR_ORDER_NAME)
                                                                                                : orderName(tb.order)};
  const char* names[4] = {tr(STR_TAB_NAME), tr(STR_TAB_SHOWS), tr(STR_TAB_STYLE), tr(STR_TAB_SORT)};
  for (int i = 0; i < 4; ++i, ry += rowH) {
    const fui::Rect row = rect(x + 4, ry, w - 8, rowH);
    renderer.fillRect(row.x + 10, row.y, row.width - 20, 1, true);
    t.text(rect(row.x + 18, row.y + (rowH - lh) / 2, row.width / 2 - 18, lh), names[i], style(FONT_UI));
    std::string v = values[i];
    if ((tb.source == Source::Folder || tb.source == Source::Collection) && i == 1) v = std::string(sourceName(tb.source)) + ": " + tabLabel(tb);
    t.text(rect(row.x + row.width / 2 - 20, row.y + (rowH - lh) / 2, row.width / 2 - 14, lh), v.c_str(),
           style(FONT_UI, 1, fui::TextAlign::Right, true));
    const int cx = row.right() - 16, cy = row.y + rowH / 2;
    renderer.drawLine(cx - 4, cy - 6, cx + 2, cy, 2, true);
    renderer.drawLine(cx + 2, cy, cx - 4, cy + 6, 2, true);
    addHit(screen, row, MENU_ITEM, 60 + i);
  }
  // Button rows: two side by side.
  const auto button = [&](const fui::Rect b, const char* label, const int value, const bool enabled, const bool dark) {
    if (!enabled) return;
    if (dark) {
      renderer.fillRoundedRect(b.x, b.y, b.width, b.height, 8, Color::Black);
    } else {
      renderer.drawRoundedRect(b.x, b.y, b.width, b.height, 2, 8, true);
    }
    const auto st = style(FONT_UI_SMALL, 1, fui::TextAlign::Center, true);
    t.text(rect(b.x + 4, b.y + (b.height - slh) / 2, b.width - 8, slh), label, dark ? white(st) : st);
    addHit(screen, b, MENU_ITEM, value);
  };
  const int bw = (w - 8 - 18 * 2 - 12) / 2;
  const auto pair = [&](const char* l1, int v1, bool e1, const char* l2, int v2, bool e2, bool dark2) {
    renderer.fillRect(x + 14, ry, w - 28, 1, true);
    const int by = ry + 7, bh = rowH - 14;
    button(rect(x + 4 + 18, by, bw, bh), l1, v1, e1, false);
    button(rect(x + 4 + 18 + bw + 12, by, bw, bh), l2, v2, e2, dark2);
    ry += rowH;
  };
  char left[32], right[32];
  snprintf(left, sizeof(left), "\xE2\x80\xB9 %s", tr(STR_TAB_MOVE_LEFT));
  snprintf(right, sizeof(right), "%s \xE2\x80\xBA", tr(STR_TAB_MOVE_RIGHT));
  pair(left, 64, tabEdit > 0, right, 65, tabEdit + 1 < static_cast<int>(tabs.size()), false);
  pair(tr(STR_TAB_HIDE), 66, !tb.hidden && shown.size() > 1, tr(STR_TAB_DELETE), 67,
       tabs.size() > 1 && (tb.hidden || shown.size() > 1), false);
  pair(tr(STR_TAB_NEW), 68, tabs.size() < MAX_TABS, tr(STR_TAB_SHOW_HIDDEN), 69, hasHidden, false);
  pair(resetArmed ? tr(STR_TAB_RESET_SURE) : tr(STR_TAB_RESET), 58, true, tr(STR_BOOK_CLOSE), 59, true, true);
}

void BookshelfHomeUi::drawPicker(UiScreen& screen, const fui::Rect sr) {
  auto& t = screen.target();
  constexpr int PER = 8;
  const int count = static_cast<int>(pickLabels.size());
  const int pages = std::max(1, (count + PER - 1) / PER);
  pickPage = std::clamp(pickPage, 0, pages - 1);
  const int first = pickPage * PER;
  const int shownRows = std::min(PER, count - first);
  const int rowH = 50;
  const int w = std::min(400, sr.width - 60);
  const int titleH = t.lineHeight(FONT_META) + 26;
  const int footH = pages > 1 ? rowH : 0;
  const int h = titleH + rowH * shownRows + footH + 10;
  const int x = sr.x + (sr.width - w) / 2;
  const int y = sr.y + std::max(10, (sr.height - h) / 2);
  renderer.fillRect(x + 6, y + 6, w, h, true);
  renderer.fillRoundedRect(x, y, w, h, 10, Color::White);
  renderer.drawRoundedRect(x, y, w, h, 2, 10, true);
  addHit(screen, rect(x, y, w, h), MENU_ITEM, 57);
  const char* title = pick == Pick::Folder || pick == Pick::NewFolder ? tr(STR_TAB_PICK_FOLDER)
                      : pick == Pick::Hidden                           ? tr(STR_TAB_PICK_HIDDEN)
                      : pick == Pick::AddTo                            ? tr(STR_ADD_TO_COLLECTION_TITLE)
                      : pick == Pick::Collection || pick == Pick::NewCollection ? tr(STR_PICK_COLLECTION)
                      : pick == Pick::Look                             ? tr(STR_TAB_STYLE)
                      : pick == Pick::Order                            ? tr(STR_TAB_SORT)
                                                                       : tr(STR_TAB_PICK_SHOWS);
  t.text(rect(x + 16, y + 13, w - 32, t.lineHeight(FONT_META)), title, style(FONT_META, 1, fui::TextAlign::Center, true));
  const int lh = t.lineHeight(FONT_UI);
  for (int k = 0; k < shownRows; ++k) {
    const int i = first + k;
    const fui::Rect row = rect(x + 4, y + titleH + k * rowH, w - 8, rowH);
    renderer.fillRect(row.x + 10, row.y, row.width - 20, 1, true);
    const bool current = i == pickCurrent;
    t.text(rect(row.x + 22, row.y + (rowH - lh) / 2, row.width - 70, lh), pickLabels[i].c_str(),
           style(FONT_UI, 1, fui::TextAlign::Left, current));
    if (current) {
      const int cx = row.right() - 34, cy = row.y + rowH / 2;
      renderer.drawLine(cx - 9, cy, cx - 3, cy + 7, 3, true);
      renderer.drawLine(cx - 3, cy + 7, cx + 9, cy - 7, 3, true);
    }
    addHit(screen, row, MENU_ITEM, 100 + i);
  }
  if (pages > 1) {
    const int fy = y + titleH + shownRows * rowH;
    renderer.fillRect(x + 14, fy, w - 28, 1, true);
    char label[24];
    snprintf(label, sizeof(label), "%d / %d", pickPage + 1, pages);
    const int slh = t.lineHeight(FONT_UI_SMALL);
    t.text(rect(x, fy + (rowH - slh) / 2, w, slh), label, style(FONT_UI_SMALL, 1, fui::TextAlign::Center));
    const int cy = fy + rowH / 2;
    if (pickPage > 0) {
      renderer.drawLine(x + 44, cy - 8, x + 36, cy, 2, true);
      renderer.drawLine(x + 36, cy, x + 44, cy + 8, 2, true);
      addHit(screen, rect(x, fy, w / 3, rowH), MENU_ITEM, 90);
    }
    if (pickPage + 1 < pages) {
      renderer.drawLine(x + w - 44, cy - 8, x + w - 36, cy, 2, true);
      renderer.drawLine(x + w - 36, cy, x + w - 44, cy + 8, 2, true);
      addHit(screen, rect(x + w - w / 3, fy, w / 3, rowH), MENU_ITEM, 91);
    }
  }
}

void BookshelfHomeUi::drawGroupMenu(UiScreen& screen, const fui::Rect sr) {
  auto& t = screen.target();
  const int g = groupMenu;
  if (g < 0 || g >= static_cast<int>(groups.size())) return;
  const auto kind = groupKind(g);
  const bool renamed = kind == GroupKind::Folder && groups[g] != groupKeys[g];
  std::vector<std::pair<const char*, int>> items;
  if (view == View::Collections) items.push_back({tr(STR_SHELF_OPEN), 73});
  if (kind != GroupKind::Series) items.push_back({tr(STR_SHELF_RENAME), 70});
  if (renamed) items.push_back({tr(STR_SHELF_RESET_NAME), 71});
  if (tabs.size() < MAX_TABS) items.push_back({tr(STR_SHELF_PIN), 72});
  if (kind == GroupKind::Mine) items.push_back({tr(STR_DELETE_COLLECTION), 74});
  const int rowH = 54;
  const int w = std::min(380, sr.width - 60);
  const int titleH = t.lineHeight(FONT_META) * 2 + 18;
  const int h = titleH + rowH * static_cast<int>(items.size()) + 8;
  const int x = sr.x + (sr.width - w) / 2;
  const int y = sr.y + (sr.height - h) / 2;
  renderer.fillRect(x + 6, y + 6, w, h, true);
  renderer.fillRoundedRect(x, y, w, h, 10, Color::White);
  renderer.drawRoundedRect(x, y, w, h, 2, 10, true);
  addHit(screen, rect(x, y, w, h), MENU_ITEM, 57);
  std::string title = groups[g];
  if (renamed) title += "\n(" + groupKeys[g] + ")";
  t.text(rect(x + 18, y + 12, w - 36, titleH - 16), title.c_str(), style(FONT_META, 2, fui::TextAlign::Center, true));
  const int lh = t.lineHeight(FONT_UI);
  for (size_t i = 0; i < items.size(); ++i) {
    const fui::Rect row = rect(x + 4, y + titleH + static_cast<int>(i) * rowH, w - 8, rowH);
    renderer.fillRect(row.x + 10, row.y, row.width - 20, 1, true);
    t.text(rect(row.x + 20, row.y + (rowH - lh) / 2, row.width - 32, lh), items[i].first, style(FONT_UI));
    addHit(screen, row, MENU_ITEM, items[i].second);
  }
}

// --- List look --------------------------------------------------------------

void BookshelfHomeUi::drawList(UiScreen& screen, const fui::Rect r) {
  auto& t = screen.target();
  slotBook.fill(-1);
  const int rowH = 66;
  listRows = std::max(3, r.height / rowH);
  const auto items = gridItems();
  if (items.empty()) {
    const int mlh = t.lineHeight(FONT_META);
    t.text(rect(r.x, r.y + r.height / 3, r.width, mlh), tr(STR_SHELF_EMPTY), style(FONT_META, 1, fui::TextAlign::Center));
    syncSlotPaths();
    return;
  }
  const int first = gridPage * listRows;
  const int lh = t.lineHeight(FONT_META);
  const int slh = t.lineHeight(FONT_UI_SMALL);
  for (int k = 0; k < listRows && first + k < static_cast<int>(items.size()); ++k) {
    const fui::Rect row = rect(r.x, r.y + k * rowH, r.width, rowH);
    if (k > 0) renderer.fillRect(row.x + 6, row.y, row.width - 12, 1, true);
    const int item = items[first + k];
    const int textW = row.width - 90;
    const int ty = row.y + (rowH - lh - slh - 2) / 2;
    if (view == View::Collections) {
      int count = 0;
      for (size_t b = 0; b < books.size(); ++b) count += inGroup(b, item);
      char sub[32];
      snprintf(sub, sizeof(sub), tr(STR_SHELF_BOOK_COUNT), count);
      t.text(rect(row.x + 12, ty, textW, lh), groups[item].c_str(), style(FONT_META, 1, fui::TextAlign::Left, true));
      t.text(rect(row.x + 12, ty + lh + 2, textW, slh), sub, style(FONT_UI_SMALL));
      const int cx = row.right() - 18, cy = row.y + rowH / 2;
      renderer.drawLine(cx - 5, cy - 8, cx + 3, cy, 2, true);
      renderer.drawLine(cx + 3, cy, cx - 5, cy + 8, 2, true);
    } else {
      const Book& book = books[item];
      std::string sub = book.author;
      if (!book.series.empty() && book.seriesNumber > 0) {
        std::string seriesName = book.series;
        cutUtf8(seriesName, 30);
        sub += (sub.empty() ? "" : " \xC2\xB7 ") + seriesName + " #" + std::to_string(book.seriesNumber);
      }
      const bool onCard = hasHero && book.path == hero.path;
      t.text(rect(row.x + 12, ty, textW, lh), book.title.c_str(), style(FONT_META, 1, fui::TextAlign::Left, onCard));
      if (!sub.empty()) t.text(rect(row.x + 12, ty + lh + 2, textW, slh), sub.c_str(), style(FONT_UI_SMALL));
      // Right: finished tick, else progress; a heart for favourites.
      int rx = row.right() - 26;
      const int cy = row.y + rowH / 2;
      if (selecting) {
        drawSelectMark(rx, cy, isSelected(item));
      } else if (book.progress >= 100) {
        drawReadBadge(rx, cy);
      } else if (book.progress >= 0) {
        char pct[8];
        snprintf(pct, sizeof(pct), "%d%%", book.progress);
        t.text(rect(rx - 30, cy - slh / 2, 52, slh), pct, style(FONT_UI_SMALL, 1, fui::TextAlign::Right, true));
      }
      if (book.favourite) {
        rx -= 44;
        renderer.fillRoundedRect(rx - 11, cy - 11, 22, 22, 11, Color::White);
        renderer.drawRoundedRect(rx - 11, cy - 11, 22, 22, 1, 11, true);
        drawHeart(screen, rx, cy, 5);
      }
    }
    addHit(screen, row, SHELF, GRID_BASE + k, fui::InputDefault | fui::InputLongPress);
  }
  syncSlotPaths();
}

// --- Shelf names ------------------------------------------------------------

void BookshelfHomeUi::loadShelfNames() {
  shelfNames.clear();
  std::string text;
  if (!Storage.exists(SHELF_NAMES_PATH) || !bookLists::readWhole(SHELF_NAMES_PATH, text)) return;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(start, end - start);
    start = end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t tab = line.find('\t');
    if (tab == std::string::npos || tab == 0 || tab + 1 >= line.size()) continue;
    shelfNames.push_back({line.substr(0, tab), line.substr(tab + 1)});
  }
}

void BookshelfHomeUi::saveShelfNames() const {
  String out;
  for (const auto& p : shelfNames) {
    out += clean(p.first).c_str();
    out += "\t";
    out += clean(p.second).c_str();
    out += "\n";
  }
  Storage.ensureDirectoryExists("/.crosspoint");
  if (!Storage.writeFile(SHELF_NAMES_PATH, out)) LOG_ERR("HOME", "Cannot save shelf names");
}

void BookshelfHomeUi::applyShelfNames() {
  groups = groupKeys;
  for (size_t g = 0; g < folderGroups && g < groups.size(); ++g)
    for (const auto& p : shelfNames)
      if (p.first == groupKeys[g]) groups[g] = p.second;
}

void BookshelfHomeUi::applyText(const std::string& raw) {
  std::string text = clean(raw);
  while (!text.empty() && text.back() == ' ') text.pop_back();
  while (!text.empty() && text.front() == ' ') text.erase(0, 1);
  if (editTarget == EditTarget::TabName && editIndex >= 0 && editIndex < static_cast<int>(tabs.size())) {
    TabDef& tb = tabs[editIndex];
    tb.name.clear();
    if (!text.empty() && text != tabLabel(tb)) tb.name = text;  // the default name stays "no name"
    saveTabs();
  } else if (editTarget == EditTarget::ShelfName && editIndex >= 0 && editIndex < static_cast<int>(groupKeys.size())) {
    const std::string& key = groupKeys[editIndex];
    shelfNames.erase(std::remove_if(shelfNames.begin(), shelfNames.end(), [&](const auto& p) { return p.first == key; }),
                     shelfNames.end());
    if (!text.empty() && text != key) shelfNames.push_back({key, text});
    saveShelfNames();
    applyShelfNames();
    layoutWidth = layoutHeight = 0;  // name tags change width
  } else if (editTarget == EditTarget::NewCollection && !text.empty()) {
    int c = -1;
    for (size_t i = 0; i < collections.size(); ++i)
      if (strcasecmp(collections[i].name.c_str(), text.c_str()) == 0) c = static_cast<int>(i);
    if (c < 0) {
      collections.push_back({text, {}});
      c = static_cast<int>(collections.size()) - 1;
    }
    if (editIndex == -2) {
      for (const int b : selected) addToCollection(b, c);
      endSelecting();
    } else {
      addToCollection(editIndex, c);
    }
  } else if (editTarget == EditTarget::CollectionName && editIndex >= 0 &&
             editIndex < static_cast<int>(collections.size()) && !text.empty()) {
    const std::string oldKey = "c:" + collections[editIndex].name;
    const bool taken = std::any_of(collections.begin(), collections.end(), [&](const UserCollection& o) {
      return &o != &collections[editIndex] && strcasecmp(o.name.c_str(), text.c_str()) == 0;
    });
    if (!taken) {
      collections[editIndex].name = text;
      for (auto& tb : tabs)
        if (tb.source == Source::Collection && tb.folder == oldKey) tb.folder = "c:" + text;
      saveTabs();
      saveCollections();
      rebuildGroups();
    }
  }
  pickBook = -1;
  editTarget = EditTarget::None;
  editIndex = -1;
}

// --- A to Z jump --------------------------------------------------------------

namespace {
// 0 = "#" (digits and symbols), 1-26 = A-Z.
int letterSlot(const std::string& key) {
  for (const char c : key) {
    if (c == ' ' || c == '"' || c == '\'' || c == '(' || c == '[') continue;
    if (c >= 'a' && c <= 'z') return c - 'a' + 1;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 1;
    return 0;
  }
  return 0;
}
}  // namespace

std::vector<std::pair<int, int>> BookshelfHomeUi::letterIndex() const {
  // (slot, position in the current list) for each item, in list order.
  std::vector<std::pair<int, int>> out;
  const bool shelves = view == View::Shelves;
  const auto items = shelves ? shelfList : gridItems();
  const Order order = tabs.empty() ? Order::Title : tab().order;
  for (size_t i = 0; i < items.size(); ++i) {
    std::string key;
    if (view == View::Collections) {
      key = groups[items[i]];
    } else {
      const Book& b = books[items[i]];
      if (shelves && order == Order::Folder && b.group < groups.size()) {
        key = groups[b.group];
      } else if (order == Order::Author && !b.author.empty()) {
        key = b.author;
      } else {
        key = b.title;
      }
    }
    out.push_back({letterSlot(key), static_cast<int>(i)});
  }
  return out;
}

void BookshelfHomeUi::jumpToLetter(const int slot) {
  for (const auto& [s, pos] : letterIndex()) {
    if (s != slot) continue;
    if (view == View::Shelves) {
      int p = 0;
      for (size_t k = 0; k < pageStarts.size(); ++k)
        if (pageStarts[k] <= pos) p = static_cast<int>(k);
      if (previewing) endPreview();
      page = p;
    } else {
      gridPage = pos / perPage();
    }
    coversDirty = true;
    coverCache.invalidate();
    return;
  }
}

void BookshelfHomeUi::drawLetters(UiScreen& screen, const fui::Rect sr) {
  auto& t = screen.target();
  bool has[27] = {};
  for (const auto& [s, pos] : letterIndex()) has[s] = true;
  constexpr int COLS = 6;
  const int cell = std::min(64, (sr.width - 80) / COLS);
  const int rows = (27 + COLS - 1) / COLS;
  const int titleH = t.lineHeight(FONT_META) + 22;
  const int w = cell * COLS + 28;
  const int h = titleH + cell * rows + 18;
  const int x = sr.x + (sr.width - w) / 2;
  const int y = sr.y + (sr.height - h) / 2;
  renderer.fillRect(x + 6, y + 6, w, h, true);
  renderer.fillRoundedRect(x, y, w, h, 10, Color::White);
  renderer.drawRoundedRect(x, y, w, h, 2, 10, true);
  addHit(screen, rect(x, y, w, h), MENU_ITEM, 57);
  t.text(rect(x, y + 12, w, t.lineHeight(FONT_META)), tr(STR_JUMP_TO_LETTER),
         style(FONT_META, 1, fui::TextAlign::Center, true));
  const int lh = t.lineHeight(FONT_META);
  for (int i = 0; i < 27; ++i) {
    const int cx = x + 14 + (i % COLS) * cell;
    const int cy = y + titleH + (i / COLS) * cell;
    const char text[2] = {i == 0 ? '#' : static_cast<char>('A' + i - 1), 0};
    const fui::Rect c = rect(cx + 3, cy + 3, cell - 6, cell - 6);
    if (has[i]) {
      renderer.drawRoundedRect(c.x, c.y, c.width, c.height, 2, 8, true);
      t.text(rect(c.x, c.y + (c.height - lh) / 2, c.width, lh), text, style(FONT_META, 1, fui::TextAlign::Center, true));
      addHit(screen, c, MENU_ITEM, 150 + i);
    } else {
      // No books under this letter: a plain letter with a line through, not tappable.
      t.text(rect(c.x, c.y + (c.height - lh) / 2, c.width, lh), text, style(FONT_UI, 1, fui::TextAlign::Center));
      renderer.drawLine(c.x + c.width / 2 - 10, c.y + c.height / 2 + 10, c.x + c.width / 2 + 10, c.y + c.height / 2 - 10, 1, true);
    }
  }
}

// --- Your own collections and series collections ----------------------------

namespace {
constexpr const char* COLLECTIONS_PATH = "/.crosspoint/collections.txt";
}

BookshelfHomeUi::GroupKind BookshelfHomeUi::groupKind(const int g) const {
  if (g < static_cast<int>(folderGroups)) return GroupKind::Folder;
  if (g < static_cast<int>(folderGroups + collections.size())) return GroupKind::Mine;
  return GroupKind::Series;
}

int BookshelfHomeUi::shownCollection() const {
  // The collection of yours on screen: an open one, or a tab pinned to one.
  if (view == View::Collection) return collectionIndex(openGroup);
  if (!tabs.empty() && tab().source == Source::Collection) return collectionIndex(groupOfKey(tab().folder));
  return -1;
}

int BookshelfHomeUi::collectionIndex(const int g) const {
  if (g < 0 || groupKind(g) != GroupKind::Mine) return -1;
  return g - static_cast<int>(folderGroups);
}

bool BookshelfHomeUi::inGroup(const size_t b, const int g) const {
  if (g < 0 || b >= books.size()) return false;
  switch (groupKind(g)) {
    case GroupKind::Folder:
      return books[b].group == g;
    case GroupKind::Mine: {
      const auto& paths = collections[collectionIndex(g)].paths;
      return std::find(paths.begin(), paths.end(), books[b].path) != paths.end();
    }
    default: {
      const size_t s = static_cast<size_t>(g) - folderGroups - collections.size();
      return s < seriesNames.size() && books[b].series == seriesNames[s];
    }
  }
}

std::string BookshelfHomeUi::groupKey(const int g) const {
  if (g < 0 || g >= static_cast<int>(groupKeys.size())) return "";
  switch (groupKind(g)) {
    case GroupKind::Mine:
      return "c:" + groupKeys[g];
    case GroupKind::Series:
      return "s:" + groupKeys[g];
    default:
      return groupKeys[g];
  }
}

int BookshelfHomeUi::groupOfKey(const std::string& key) const {
  for (int g = static_cast<int>(folderGroups); g < static_cast<int>(groupKeys.size()); ++g)
    if (groupKey(g) == key) return g;
  return -1;
}

void BookshelfHomeUi::rebuildGroups() {
  // The kinds the current group numbers were given, before the lists changed.
  std::string openKey;
  if (openGroup >= 0 && openGroup < static_cast<int>(groupKeys.size()))
    openKey = (openGroup < static_cast<int>(folderGroups)                  ? ""
               : openGroup < static_cast<int>(folderGroups + mineInGroups) ? "c:"
                                                                           : "s:") + groupKeys[openGroup];
  mineInGroups = collections.size();
  groupKeys.resize(folderGroups);
  for (const auto& c : collections) groupKeys.push_back(c.name);
  if (SETTINGS.seriesCollections)
    for (const auto& s : seriesNames) groupKeys.push_back(s);
  applyShelfNames();
  if (openGroup >= static_cast<int>(folderGroups)) openGroup = groupOfKey(openKey);
  if (view == View::Collection && openGroup < 0) view = View::Collections;
  if (groupMenu >= static_cast<int>(groups.size())) groupMenu = -1;
}

void BookshelfHomeUi::addToCollection(const int book, const int c) {
  if (book < 0 || book >= static_cast<int>(books.size()) || c < 0 || c >= static_cast<int>(collections.size())) return;
  auto& paths = collections[c].paths;
  if (std::find(paths.begin(), paths.end(), books[book].path) == paths.end()) paths.push_back(books[book].path);
  saveCollections();
  rebuildGroups();
}

// One line per book: "collection<TAB>book path"; a collection with no books
// yet is a line with its name alone.
void BookshelfHomeUi::loadCollections() {
  collections.clear();
  std::string text;
  collectionsReadable = bookLists::readWhole(COLLECTIONS_PATH, text);
  if (!collectionsReadable) return;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(start, end - start);
    start = end + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    // Only the heading is a comment: "#booktok" is a fine collection name.
    if (line.empty() || line.rfind("# Bookshelf collections:", 0) == 0) continue;
    const size_t tab = line.find('\t');
    const std::string name = line.substr(0, tab);
    const std::string path = tab == std::string::npos ? "" : line.substr(tab + 1);
    if (name.empty()) continue;
    auto it = std::find_if(collections.begin(), collections.end(), [&](const UserCollection& c) { return c.name == name; });
    if (it == collections.end()) {
      collections.push_back({name, {}});
      it = collections.end() - 1;
    }
    if (!path.empty() && std::find(it->paths.begin(), it->paths.end(), path) == it->paths.end())
      it->paths.push_back(path);
  }
}

void BookshelfHomeUi::saveCollections() const {
  if (!collectionsReadable) return;  // never save over a list that could not be read
  std::string out = "# Bookshelf collections: collection<TAB>book path\n";
  for (const auto& c : collections) {
    if (c.paths.empty()) {
      out += c.name.c_str();
      out += "\n";
    }
    for (const auto& p : c.paths) {
      out += c.name.c_str();
      out += "\t";
      out += p.c_str();
      out += "\n";
    }
  }
  bookLists::writeWhole(COLLECTIONS_PATH, out);
}

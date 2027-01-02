#pragma once

#include <Epub.h>

#include <memory>

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "HomeCoverCache.h"
#include "RecentBooksStore.h"
#include "UiAppHost.h"

class MappedInputManager;

// Bookshelf home: a "Now reading" card (cover, title, author, blurb, tags,
// progress) above a tab row, then shelves of books shown as spines with a few
// face-out covers, grouped and labelled by folder, paged with arrows.
class BookshelfHomeUi final : public UiAppHost {
 public:
  struct Book {
    std::string path;
    std::string title;
    std::string coverBmpPath;
    uint32_t fileSize = 0;
    uint16_t group = 0;
    bool recent = false;     // opened before (bookmark ribbon)
    bool reading = false;    // opened and not finished: faces out
    bool inProgress = false; // started and not finished, however long ago
    bool finished = false;   // marked as read, also while being read again
    bool favourite = false;  // long-press to toggle: faces out, starred
    int16_t recentRank = -1; // position in the recent list (0 = newest)
    int8_t progress = -1;    // percent read, when known (recent books)
    uint16_t seriesNumber = 0;  // position in its series (0 = none)
    std::string series;         // series name, for ordering
    std::string author;         // for sorting by author and the list view
    int16_t addedRank = -1;     // 0 = newest arrival on the card
  };

  enum class Command : uint8_t { None, Redraw, FocusMove, OpenBook, Library, Browse, Transfer, Settings, Plugins, EditText, Update };
  struct Result {
    Command command = Command::None;
    std::string path;   // OpenBook: the book; EditText: the text to start from
    std::string title;  // EditText: the keyboard's title
  };
  // The keyboard's answer to an EditText command (empty = back to the default name).
  void applyText(const std::string& text);
  // A newer Bookshelf release to offer on the home screen ("1.4"), or empty.
  void setUpdateNotice(std::string version) { updateVersion = std::move(version); }

  static constexpr int SHELVES = 2;
  static constexpr int MAX_FACE_OUT = static_cast<int>(HomeCoverCache::MAX_COVERS) - 1;
  // Big libraries: the book list lives in PSRAM (see HomeActivity::loadShelfLibrary).
  static constexpr size_t MAX_BOOKS = 2000;
  static constexpr size_t MAX_BOOKS_SMALL = 60;  // no PSRAM (X3, X4)

  explicit BookshelfHomeUi(GfxRenderer& renderer);

  // current may be null (nothing read yet). Loads the current book's progress
  // and blurb from its package.
  void begin(const RecentBook* current, bool hasPlugins);
  // Books in shelf order (grouped), and the group labels they index.
  void setLibrary(std::vector<Book> books, std::vector<std::string> groups);

  Result poll(const MappedInputManager& input);
  // Gives back the book list's memory before a Wi-Fi update.
  void releaseForUpdate();
  // Back closes what is open, or leaves a collection; true when used.
  bool back();

  // Greys: Dither draws them as dot patterns (any panel); TrueGray marks a
  // frame drawn for the panel's grey levels, and LsbPlane/MsbPlane are the
  // two passes that encode them (absolute planes: one bit of the 2-bit level).
  enum class Shading : uint8_t { Dither, TrueGrayBw, LsbPlane, MsbPlane };
  void setShading(Shading s) { shading = s; }

  // Favourites live in /.crosspoint/favourites.txt, one book path per line,
  // so they can be edited on a computer too.
  static std::vector<std::string> loadFavourites();
  static void saveFavourites(const std::vector<std::string>& paths);
  static bool flipFavourite(const std::string& path);
  // Books marked as read (end-of-book menu or the book menu): shown with a tick.
  static std::vector<std::string> loadReadList();
  static void setRead(const std::string& path, bool read);
  void pageBy(int delta);

  // Cover thumbnails for what is on screen: the current book and this page's
  // face-out books. load(book, height) generates the thumb and sets
  // book.coverBmpPath; returns whether anything new was made.
  bool loadCovers(const std::function<void(RecentBook&, int)>& load);
  bool coversPending() const { return coversDirty; }

 private:
  enum Action : uint8_t { HERO = 1, SHELF, TAB, PAGER, MENU, MENU_ITEM, DISMISS, GRID };
  // What sits under the tabs: shelves (Home), the recent grid, the
  // collection stacks, or one collection's books.
  enum class View : uint8_t { Shelves, Recent, Collections, Collection };

  // Tabs, as in AndyHazz's Bookshelf plugin: each shows a source of books in
  // a look and an order, and can be renamed, moved, hidden or added. Kept in
  // /.crosspoint/home_tabs.txt.
 public:
  enum class Source : uint8_t { All, Recent, Collections, Favourites, Reading, Finished, Unread, Folder, Collection, Count };
  enum class Look : uint8_t { Spines, Covers, List, Count };
  enum class Order : uint8_t { Folder, Series, Title, Author, LastRead, Added, Count };
  struct TabDef {
    Source source = Source::All;
    Look look = Look::Spines;
    Order order = Order::Folder;
    bool hidden = false;
    std::string name;    // empty = the source's own name
    std::string folder;  // Source::Folder: the folder's name; Source::Collection: "c:name" or "s:series"
  };

 private:
  static constexpr int RECENT_SHOWN = 40;
  static constexpr size_t MAX_TABS = 8;
  static constexpr int MAX_VISIBLE_TABS = 5;
  std::vector<TabDef> tabs;
  int activeTab = 0;
  void loadTabs();
  void saveTabs() const;
  static std::vector<TabDef> defaultTabs();
  std::string tabLabel(const TabDef& tab) const;
  std::vector<int> visibleTabs() const;
  void selectTab(int tab);
  const TabDef& tab() const { return tabs[activeTab]; }
  bool collectionsTab() const { return tab().source == Source::Collections; }
  // Book indices the current tab shows (filtered and sorted), and for the
  // Collections tab the group indices.
  std::vector<int> tabBooks() const;
  std::vector<int> tabGroups() const;
  void sortBooks(std::vector<int>& items, Order order) const;
  void rebuildShelfList();
  std::vector<int> shelfList;  // the Spines look's books, in order
  bool groupedShelves() const { return tab().order == Order::Folder; }
  int perPage() const;
  int listRows = 6;
  void drawList(UiScreen& screen, freeink::ui::Rect rect);
  static Look defaultLook(Source source);
  static Order defaultOrder(Source source);
  std::vector<Look> looksFor(Source source) const;
  std::vector<Order> ordersFor(Source source) const;
  static const char* lookName(Look look);
  static const char* orderName(Order order);
  const char* sourceName(Source source) const;

  // Tab editor (long-press a tab) and its option picker.
  int tabEdit = -1;
  void drawTabEditor(UiScreen& screen, freeink::ui::Rect screenRect);
  enum class Pick : uint8_t { None, Source, NewSource, Folder, NewFolder, Look, Order, Hidden, Collection, NewCollection, AddTo };
  Pick pick = Pick::None;
  int pickPage = 0;
  std::vector<std::string> pickLabels;
  std::vector<int> pickValues;
  int pickCurrent = -1;
  void openPicker(Pick kind);
  void choosePick(int index);
  void drawPicker(UiScreen& screen, freeink::ui::Rect screenRect);
  void addTab(TabDef def);
  void capVisibleTabs(int keep);
  bool resetArmed = false;  // "Reset tabs" tapped once

  // Shelf names: a display name per folder, the folder itself untouched.
  // Kept in /.crosspoint/shelf_names.txt as "folder<TAB>name".
  std::vector<std::string> groupKeys;  // folder names, as on the card
  std::vector<std::pair<std::string, std::string>> shelfNames;
  void loadShelfNames();
  void saveShelfNames() const;
  void applyShelfNames();
  int groupMenu = -1;
  void drawGroupMenu(UiScreen& screen, freeink::ui::Rect screenRect);
  int groupOf(const std::string& folder) const;
  static bool inFolder(const Book& book, const std::string& folder);
  std::string folderLabel(const std::string& folder) const;
  std::vector<std::string> folderPaths() const;
  std::string folderOfGroup(int g) const;
  std::vector<std::string> pickFolders;
  std::vector<std::string> pickKeys;  // Pick::Collection / NewCollection: group keys

  // Your own collections (book paths, kept in /.crosspoint/collections.txt)
  // and one per series, listed after the folder groups. A book can be in
  // several; its file never moves.
  struct UserCollection {
    std::string name;
    std::vector<std::string> paths;
  };
  std::vector<UserCollection> collections;
  std::vector<std::string> seriesNames;
  size_t folderGroups = 0;
  enum class GroupKind : uint8_t { Folder, Mine, Series };
  GroupKind groupKind(int g) const;
  bool inGroup(size_t book, int g) const;
  int collectionIndex(int g) const;  // index into collections, or -1
  int shownCollection() const;
  std::string groupKey(int g) const;  // "c:name" / "s:series" / the folder
  int groupOfKey(const std::string& key) const;
  bool collectionsReadable = true;
  size_t mineInGroups = 0;  // your collections as numbered in groupKeys
  void loadCollections();
  void saveCollections() const;
  void rebuildGroups();
  void addToCollection(int book, int collection);
  int pickBook = -1;  // the book "Add to collection" is for; -2 = every selected book
  // Select mode: tap books to tick them, then add them all to a collection.
  bool selecting = false;
  std::vector<int> selected;
  bool isSelected(int b) const;
  void toggleSelected(int b);
  void endSelecting();
  void drawSelectMark(int cx, int cy, bool on) const;
  void drawSelectBar(UiScreen& screen, freeink::ui::Rect r);
  void applyHomeFonts();

  // What the keyboard is editing.
  enum class EditTarget : uint8_t { None, TabName, ShelfName, NewCollection, CollectionName };
  EditTarget editTarget = EditTarget::None;
  int editIndex = -1;

  std::string updateVersion;
  bool letterOpen = false;
  std::vector<std::pair<int, int>> letterIndex() const;
  void jumpToLetter(int slot);
  void drawLetters(UiScreen& screen, freeink::ui::Rect screenRect);
  std::string shownClock;  // the time drawn this frame (home screen clock)
 public:
  // The minute shown, so the home screen can redraw when it changes.
  const std::string& clockShown() const { return shownClock; }

 private:
  static constexpr int LABEL_BASE = 200;  // TAB values from here are shelf name tags
  static constexpr int SEARCH_TAB = 99;
  std::vector<std::pair<freeink::ui::Rect, int>> labelHits;
  static constexpr int GRID_COLS = 4;
  static constexpr int GRID_ROWS = 2;
  static constexpr int GRID_PER_PAGE = GRID_COLS * GRID_ROWS;
  static constexpr int GRID_BASE = 100;  // SHELF values from here are grid cells
  Result gridTap(int cell, bool hold);
  struct Item {
    int book = -1;
    int16_t x = 0;
    int16_t width = 0;
    int16_t height = 0;
    bool faceOut = false;
    uint8_t slot = 0;
  };
  struct Row {
    int16_t top = 0;
    int16_t base = 0;
    std::vector<Item> items;
  };

  static void screenFn(UiScreen& screen, void* user);
  static void onAction(const freeink::ui::ActionEvent& event, void* user);
  void draw(UiScreen& screen);
  void drawHero(UiScreen& screen, freeink::ui::Rect rect);
  void drawEmptyHero(UiScreen& screen, freeink::ui::Rect rect);
  void drawTabs(UiScreen& screen, freeink::ui::Rect rect);
  void drawShelves(UiScreen& screen, freeink::ui::Rect rect);
  void drawSpine(UiScreen& screen, const Item& item, int16_t base);
  void drawFaceOut(UiScreen& screen, const Item& item, int16_t base);
  void toggleFavourite(const std::string& path);
  int gapBetween(size_t prev, bool prevFace, size_t next, bool nextFace) const;
  // The colour to paint a grey as in the current pass.
  Color tone(Color grey) const;
  bool trueGray() const { return shading != Shading::Dither; }
  Shading shading = Shading::Dither;
  void drawPlank(freeink::ui::Rect rect);
  void drawGrid(UiScreen& screen, freeink::ui::Rect rect);
  void drawGridBook(UiScreen& screen, freeink::ui::Rect cover, int book, size_t slot);
  void drawGridStack(UiScreen& screen, freeink::ui::Rect cover, int group, int rep, size_t slot);
  void drawCheckMark(UiScreen& screen, int x, int y);
  void drawReadBadge(int cx, int cy);
  void setView(View next);
  // Book or group indices shown in the current grid view.
  std::vector<int> gridItems() const;
  int representative(int group) const;
  int viewPageCount() const;
  int& viewPage() { return view == View::Shelves ? page : gridPage; }
  void syncSlotPaths();
  void drawPager(UiScreen& screen, freeink::ui::Rect rect);
  void drawMenu(UiScreen& screen, freeink::ui::Rect anchor);
  void drawStar(UiScreen& screen, int cx, int cy, int r, bool filled);
  void drawHeart(UiScreen& screen, int cx, int cy, int r);
  struct FocusSpot {
    freeink::ui::Rect rect{};
    int action = 0;
    int value = 0;
    int book = -1;  // a book on a shelf
    bool hold = false;
    bool isBook() const;
    bool same(const FocusSpot& o) const { return action == o.action && value == o.value && book == o.book; }
  };
  enum class FocusWant : uint8_t { Keep, FirstBook, LastBook };
  std::vector<FocusSpot> spots;  // as drawn, top to bottom
  FocusSpot focus;               // where the frame is
  FocusSpot focusUnder;          // where it was before a menu opened
  freeink::ui::Rect framed{};    // the frame on screen now
  FocusWant focusWant = FocusWant::Keep;
  int tabsY = -1, tabsHeight = 0;
  int focusLayer = 0;
  int overlayLayer() const;
  void addSpot(freeink::ui::Rect r, int action, int value, bool hold, int book = -1);
  void settleFocus();
  void flipFrame(freeink::ui::Rect r) const;
  Result pollButtons(const MappedInputManager& input, bool& press, bool& hold);
  // Taps go through addHit, which ignores the screen under an open overlay.
  void addHit(UiScreen& screen, freeink::ui::Rect r, int action, int value,
              uint16_t mask = freeink::ui::InputDefault);
  bool overlayOpen() const {
    return menuOpen || bookMenu >= 0 || calendarOpen || tabEdit >= 0 || pick != Pick::None || groupMenu >= 0 ||
           letterOpen;
  }

 public:
  bool hasOverlay() const { return overlayOpen(); }

  // Readers without a touchscreen: the buttons move a frame between the same
  // places a finger would tap. Left/Right go along a row, Up/Down between rows,
  // Confirm taps and holding Confirm is a long press.
  static bool usesFocus();
  // Whether Back closes or leaves something here, rather than opening the book.
  bool backCloses() const { return overlayOpen() || selecting || previewing || view == View::Collection; }
  // Moves the frame on the screen as it stands, without drawing it all again.
  void moveFocusFrame();

 private:
  // Reading calendar (from the menu): one month of the reading log.
  struct CalendarDay {
    uint32_t seconds = 0;
    std::vector<std::pair<std::string, uint32_t>> books;  // title, seconds
  };
  void openCalendar();
  void loadCalendar();
  void drawCalendar(UiScreen& screen, freeink::ui::Rect area);
  bool calendarOpen = false;
  int calYear = 0;
  int calMonth = 0;  // 1..12
  std::vector<CalendarDay> calDays;
  uint32_t calMonthSeconds = 0;
  int calDaysRead = 0;
  int calStreak = 0;
  uint32_t calToday = 0;
  // Month grid geometry, for working out which day a tap lands on.
  int calGX = 0, calGY = 0, calCellW = 1, calCellH = 1, calFirst = 0, calCount = 0, calRows = 0;
  // Day view: every session of one day on a 24-hour timeline.
  struct DaySession {
    uint8_t book;
    uint32_t start;  // seconds since midnight; UINT32_MAX when not recorded
    uint32_t seconds;
  };
  struct DayBook {
    std::string path, title;
    uint32_t seconds = 0, pages = 0;
    int reread = 0;  // finishes before that day
    bool shown = true;
  };
  void loadDay(uint32_t ymd);
  void drawDay(UiScreen& screen, freeink::ui::Rect area);
  uint32_t calDay = 0;  // YYYYMMDD of the open day view, 0 when none
  std::vector<DayBook> dayBooks;
  std::vector<DaySession> daySessions;
  // Long-press menu for one book, and its info panel.
  void openBookMenu(int book);
  void drawBookMenu(UiScreen& screen, freeink::ui::Rect screenRect);
  void drawBookInfo(UiScreen& screen, freeink::ui::Rect area);
  void markFinished(int book, bool finished);
  void markUnopened(int book);
  void noteFinishedInRecent(int book);
  void startAgain(int book);
  void closeOverlay();
  void stepMonth(int delta);
  std::string titleForPath(const std::string& path) const;
  void afterBookChange();
  int bookMenu = -1;
  bool infoOpen = false;
  bool overlayHits = false;
  std::unique_ptr<Epub::Blurb> info;
  void drawSeriesBadge(UiScreen& screen, freeink::ui::Rect cover, const Book& book);

  void paginate(int shelfWidth, int spineHeight);
  int spineWidth(const Book& book) const;
  int pageCount() const { return static_cast<int>(pageStarts.size()); }
  bool paintCover(freeink::ui::Rect rect, size_t slot);
  void refreshCoverPaths();

  GfxRenderer& renderer;
  HomeCoverCache coverCache;

  // Current book.
  bool hasHero = false;
  // Tapping a spine previews that book on the card; a second tap opens it.
  // The book being read is kept so Back puts it on the card again.
  void loadHero();
  void previewBook(int book);
  void endPreview();
  bool previewing = false;
  int selectedBook = -1;
  bool savedHasHero = false;
  RecentBook savedHero;
  bool heroReread = false;  // the first tag is the "2nd read" chip
  RecentBook hero;
  int progress = -1;
  int minutesLeft = -1;         // at the measured reading speed
  int chapterMinutesLeft = -1;
  std::string description;
  std::vector<std::string> tags;
  size_t tagCount = 0;  // total tags in the book, shown in the "+N" chip
  int ratingHalfStars = -1;
  bool hasPlugins = false;

  // Library and paging.
  std::vector<Book> books;
  std::vector<std::string> groups;
  std::vector<int> pageStarts;
  std::vector<std::vector<uint8_t>> pageFaceOut;  // per page, per book on it: face-out?
  int page = 0;
  View view = View::Shelves;
  enum class Sort : uint8_t { Series, Title, Recent };
  Sort collectionSort = Sort::Series;
  int gridPage = 0;
  int openGroup = -1;
  std::vector<int> recentOrder;  // book indices, newest first
  int layoutWidth = 0;
  int layoutHeight = 0;
  int spineH = 0;
  int faceW = 0;

  // Layout of the last draw (touch lookup).
  std::array<Row, SHELVES> rows{};
  freeink::ui::Rect shelvesRect{};

  // Covers: slot 0 = current book, 1.. = this page's face-outs.
  std::array<std::string, HomeCoverCache::MAX_COVERS> coverPaths{};
  std::array<int, HomeCoverCache::MAX_COVERS> slotBook{};  // book index per slot (-1 = hero/none)
  int heroCoverH = 0;
  int faceCoverH = 0;
  bool coversDirty = true;

  bool menuOpen = false;
  int pendingAction = 0;
  int pendingValue = 0;
  bool hasPending = false;
};

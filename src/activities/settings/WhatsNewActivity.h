#pragma once
#include "BookshelfChangelog.h"
#include "activities/UiListActivity.h"

// Bookshelf's changelog as a list, newest release first. Shown once after an
// update, and from Settings, System.
class WhatsNewActivity final : public UiListActivity {
 public:
  WhatsNewActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
  void onEnter() override;

  static constexpr int ITEM_COUNT = sizeof(kBookshelfChangelog) / sizeof(kBookshelfChangelog[0]);

 private:
  int listCount() const override { return ITEM_COUNT; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int) override {}
  const char* headerTitle() const override;

  char headings_[ITEM_COUNT][24]{};
  freeink::ui::ListItem rowItems_[ITEM_COUNT]{};
};

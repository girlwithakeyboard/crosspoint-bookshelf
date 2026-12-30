#include "WhatsNewActivity.h"

#include <cstdio>

#include "components/UITheme.h"

namespace fui = freeink::ui;

WhatsNewActivity::WhatsNewActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("WhatsNew", renderer, mappedInput) {}

// English, like the changelog itself.
const char* WhatsNewActivity::headerTitle() const { return "What's New"; }

void WhatsNewActivity::onEnter() {
  UiListActivity::onEnter();
  for (int i = 0; i < ITEM_COUNT; i++) {
    const auto& e = kBookshelfChangelog[i];
    rowItems_[i].label = e.title;
    rowItems_[i].subtitle = e.detail;
    rowItems_[i].actionValue = static_cast<int16_t>(i);
    if (e.version) {
      snprintf(headings_[i], sizeof(headings_[i]), "Version %s", e.version);
      rowItems_[i].sectionHeading = headings_[i];
    }
  }
}

void WhatsNewActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  fui::ListProps props;
  props.items = rowItems_;
  props.count = ITEM_COUNT;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

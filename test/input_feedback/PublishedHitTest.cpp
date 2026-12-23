#include <FreeInkUI.h>
#include <gtest/gtest.h>

namespace fui = freeink::ui;

// The press is painted on the rect hitPublished() returns, so it must be the control that the release acts on.
namespace {
constexpr fui::ActionId ROW = 1;
constexpr fui::ActionId BUTTON = 2;

fui::Interaction at(const fui::Rect rect, const fui::ActionId action, const uint16_t mask = fui::InputTouch) {
  fui::Interaction hit;
  hit.rect = rect;
  hit.action = action;
  hit.inputMask = mask;
  return hit;
}
}  // namespace

TEST(PublishedHit, FindsTheTopControlOfAnyAction) {
  fui::InteractionBuffer<4> table;
  table.beginPublishCycle();
  table.addInteraction(at({0, 0, 100, 40}, ROW));
  table.addInteraction(at({60, 0, 40, 40}, BUTTON));
  fui::Interaction hit;
  EXPECT_FALSE(table.hitPublished(10, 10, hit));  // not published yet
  table.publish();
  ASSERT_TRUE(table.hitPublished(70, 10, hit));
  EXPECT_EQ(hit.action, BUTTON);
  ASSERT_TRUE(table.hitPublished(10, 10, hit));
  EXPECT_EQ(hit.action, ROW);
  EXPECT_FALSE(table.hitPublished(10, 50, hit));
}

TEST(PublishedHit, LeavesOutDisabledControlsAndRowsWithoutALongPress) {
  fui::InteractionBuffer<4> table;
  table.beginPublishCycle();
  fui::Interaction off = at({0, 0, 40, 40}, BUTTON);
  off.state = fui::StateDisabled;
  table.addInteraction(off);
  table.addInteraction(at({0, 50, 40, 40}, ROW));
  table.addInteraction(at({0, 100, 40, 40}, ROW, fui::InputTouch | fui::InputLongPress));
  table.publish();
  fui::Interaction hit;
  EXPECT_FALSE(table.hitPublished(10, 10, hit));
  EXPECT_FALSE(table.hitPublished(10, 60, hit, /*longPress=*/true));
  EXPECT_TRUE(table.hitPublished(10, 110, hit, /*longPress=*/true));
}

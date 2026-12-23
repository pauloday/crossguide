#include "ContentMenu.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"

namespace {
constexpr int ID_PLACE = 1;  // + navstrip::Place
constexpr int ID_PREVIOUS = ID_PLACE + navstrip::COUNT;
constexpr int ID_NEXT = ID_PREVIOUS + 1;
constexpr int ID_BACK = ID_NEXT + 1;
constexpr int ID_TILE = ID_BACK + 1;  // + tile
constexpr int ID_ROW = ID_TILE + 10;  // + row

constexpr int CAPTION_HEIGHT = 52;  // design px, with the space around it
}  // namespace

int ContentMenu::rowsPerPage() const {
  const int count = static_cast<int>(sheet_.rows.size());
  const int rowHeight = ReaderToolbarUi::rowHeight(renderer_, ReaderToolbarUi::Item{});
  const int caption = sheet_.caption.empty() ? 0 : designToLogical(renderer_, CAPTION_HEIGHT);
  const int rest = caption + (sheet_.tiles.empty() ? 0 : ReaderToolbarUi::tileRowHeight(renderer_));
  if (count * rowHeight <= ReaderToolbarUi::bandRowBudget(renderer_, false) - rest) return std::max(1, count);
  // The fewest pages, filled evenly.
  constexpr int ITEMS = ReaderToolbarUi::kMaxItems - navstrip::COUNT - 3;  // back, pager, caption
  const int fit = std::clamp((ReaderToolbarUi::bandRowBudget(renderer_, true) - rest) / rowHeight, 1, ITEMS);
  const int pages = (count + fit - 1) / fit;
  return (count + pages - 1) / pages;
}

int ContentMenu::pages() const {
  const int each = rowsPerPage();
  return std::max(1, (static_cast<int>(sheet_.rows.size()) + each - 1) / each);
}

void ContentMenu::open(Sheet sheet) {
  auto ui = makeUniqueNoThrow<ReaderToolbarUi>(renderer_);
  if (!ui) {
    LOG_ERR("MENU", "OOM: menu");
    return;
  }
  ui->begin();
  RenderLock lock;
  sheet_ = std::move(sheet);
  page_ = std::clamp(sheet_.current, 0, std::max(0, static_cast<int>(sheet_.rows.size()) - 1)) / rowsPerPage();
  ui_ = std::move(ui);
}

void ContentMenu::close() {
  RenderLock lock;
  ui_.reset();
  sheet_ = Sheet();
}

void ContentMenu::setTileOn(const size_t tile, const bool on) {
  RenderLock lock;
  if (tile < sheet_.tiles.size()) sheet_.tiles[tile].on = on;
}

void ContentMenu::saveView(const JsonObject out) const {
  out["page"] = page_;
  if (ui_) out["cursor"] = ui_->sheet().cursor;
}

void ContentMenu::restoreView(const JsonObjectConst in) {
  if (!isOpen()) return;
  RenderLock lock;
  page_ = std::clamp(in["page"] | 0, 0, pages() - 1);
  ui_->sheet().cursor = in["cursor"] | -1;
}

void ContentMenu::release() {
  if (kept_) renderer_.discardStoredBwBuffer();
  kept_ = clean_ = false;
}

void ContentMenu::turn(const int delta) {
  RenderLock lock;
  page_ = std::clamp(page_ + delta, 0, pages() - 1);
  ui_->sheet().cursor = -1;
}

ContentMenu::Choice ContentMenu::handleInput(Activity& host, MappedInputManager& input) {
  using B = MappedInputManager::Button;
  Choice choice;
  if (!isOpen()) return choice;
  choice.handled = true;

  const auto routed = ui_->route(input);
  if (routed.quick != QuickSettings::Result::None) {
    choice.handled = routed.quick != QuickSettings::Result::Used;
    if (QuickSettings::opensScreen(routed.quick)) {
      {
        RenderLock lock;
        release();
      }
      QuickSettings::openScreen(host, routed.quick, renderer_, input);
    }
    return choice;
  }
  int id = routed.id;
  if (!routed.routed && input.wasReleased(B::Back)) id = sheet_.title.empty() ? ReaderToolbarUi::kDismiss : ID_BACK;
  if (id == ReaderToolbarUi::kDismiss || input.wasSwipe() == MappedInputManager::SwipeDir::Down) {
    close();
    return choice;
  }
  if (id == 0) {
    if (routed.routed) {
      choice.handled = false;
      return choice;
    }
    const bool next = input.wasReleased(B::NavNext);
    if (next || input.wasReleased(B::NavPrevious)) {
      RenderLock lock;
      ui_->moveCursor(next ? 1 : -1);
      return choice;
    }
    if (input.wasReleased(B::Confirm)) id = ui_->cursorId();
  }
  if (id >= ID_ROW) {
    choice.row = id - ID_ROW;
  } else if (id >= ID_TILE) {
    choice.tile = id - ID_TILE;
  } else if (id == ID_BACK) {
    choice.back = true;
  } else if (id == ID_NEXT || id == ID_PREVIOUS) {
    turn(id == ID_NEXT ? 1 : -1);
  } else if (id >= ID_PLACE) {
    choice.toPlace = true;
    choice.place = static_cast<navstrip::Place>(id - ID_PLACE);
  } else {
    choice.handled = false;  // nothing to redraw for
  }
  return choice;
}

void ContentMenu::leaveFor(const navstrip::Place place) {
  {
    RenderLock lock;
    release();  // the next screen paints the framebuffer
  }
  activityManager.goToPlace(place);
}

bool ContentMenu::pageReady(const bool unchanged) {
  const bool inFrame = clean_ && isOpen() && cleanVisit_ == activityManager.visit();
  clean_ = false;
  if (!unchanged) {
    release();
    return false;
  }
  if (!kept_) return inFrame;
  // No resync: the glass still shows the menu, and the next refresh has to erase it.
  renderer_.restoreBwBuffer(/*resyncPanelBaseline=*/false);
  kept_ = false;
  return true;
}

void ContentMenu::finishFrame() {
  if (!isOpen()) {
    clean_ = true;
    cleanVisit_ = activityManager.visit();
    return;
  }
  kept_ = renderer_.storeBwBuffer();
  buildSheet();
  ui_->render();
}

void ContentMenu::buildSheet() {
  using Kind = ReaderToolbarUi::Kind;
  auto& sheet = ui_->sheet();
  sheet.clear();
  sheet.addStrip(here_, ID_PLACE);
  sheet.foot = sheet_.foot;
  sheet.footRight = sheet_.footRight;
  sheet.titleFoot = sheet_.titleFoot;
  if (!sheet_.title.empty()) {
    sheet.sub = true;
    sheet.title = sheet_.title;
    sheet.backId = ID_BACK;
    sheet.add(Kind::Back, ID_BACK);
  }
  for (size_t i = 0; i < sheet_.tiles.size(); ++i) {
    auto& tile = sheet.add(Kind::Tile, ID_TILE + static_cast<int>(i));
    tile.icon = sheet_.tiles[i].icon;
    tile.label = sheet_.tiles[i].label;
    tile.on = sheet_.tiles[i].on;
  }
  const int each = rowsPerPage();
  const int first = page_ * each;
  const int end = std::min(first + each, static_cast<int>(sheet_.rows.size()));
  for (int i = first; i < end; ++i) {
    auto& row = sheet.add(Kind::Row, ID_ROW + i);
    row.label = sheet_.rows[i].label;
    row.value = sheet_.rows[i].value;
    row.child = sheet_.rows[i].child;
  }
  if (pages() > 1) {
    auto& pager = sheet.add(Kind::Pager, ID_PREVIOUS);
    pager.id2 = ID_NEXT;
    char text[32];
    snprintf(text, sizeof(text), tr(STR_PAGE_OF), page_ + 1, pages());
    pager.label = text;
    pager.enabled = page_ > 0;
    pager.enabled2 = page_ + 1 < pages();
  }
  if (!sheet_.caption.empty()) sheet.add(Kind::Caption, 0).label = sheet_.caption;
}

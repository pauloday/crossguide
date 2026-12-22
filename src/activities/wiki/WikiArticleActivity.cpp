#include "WikiArticleActivity.h"

#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>

#include "CrossPointSettings.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "SdCardFontSystem.h"
#include "UiFontIds.h"
#include "WikiHtml.h"
#include "activities/reader/EpubReaderUtils.h"
#include "activities/reader/ReaderUtils.h"
#include "components/KaftShade.h"
#include "components/MaskIcon.h"
#include "components/StatusMessage.h"
#include "components/UITheme.h"

namespace {
// Design px (see designToLogical).
constexpr int SIDE = 20;
constexpr int ABOVE_TEXT = 12;
constexpr int FOOTER = 32;
// Layout runs between looks at the input, this long at a time.
constexpr uint32_t LAYOUT_STEP_MS = 40;
// A short article is finished within this, and then its first frame has the page count.
constexpr uint32_t WAIT_FOR_COUNT_MS = 400;
}  // namespace

void WikiArticleActivity::onEnter() {
  Activity::onEnter();
  {
    RenderLock lock(*this);
    sdFontSystem.ensureLoaded(renderer);
  }
  open(here_);
}

// The render lock is held in onExit and prepareForSleep.
void WikiArticleActivity::onExit() {
  rememberPlace();
  pages_.clear();
  if (auto* fonts = renderer.getFontCacheManager()) fonts->releaseSdFontCaches();
  Activity::onExit();
}

void WikiArticleActivity::prepareForSleep() { rememberPlace(); }

Rect WikiArticleActivity::textArea() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect content = UITheme::getContentArea(renderer);
  const int side = designToLogical(renderer, SIDE);
  const int top = metrics.topPadding + metrics.headerHeight + designToLogical(renderer, ABOVE_TEXT);
  int bottom = content.y + content.height - designToLogical(renderer, FOOTER);
  if (!mappedInput.hasTouch()) bottom -= metrics.buttonHintsHeight;
  return Rect{content.x + side, top, content.width - 2 * side, bottom - top};
}

void WikiArticleActivity::open(const Place& place) {
  RenderLock lock(*this);
  here_ = place;
  target_ = place.position;
  page_ = 0;
  placed_ = turnWhenReady_ = false;
  links_.clear();
  title_.clear();
  openedAt_ = millis();
  const Rect area = textArea();
  failed_ = !archive_->reader().title(place.article, title_) ||
            !pages_.begin(renderer, archive_->reader(), place.article, area.width, area.height);
  if (failed_) {
    pages_.clear();
    if (title_.empty()) title_ = tr(STR_WIKI);
    requestUpdate();
    return;
  }
  archive_->marks().read(place.article, title_, place.position);
}

// Keeps the place for the Recent and Saved lists. The caller holds the render lock.
void WikiArticleActivity::rememberPlace() {
  if (failed_ || !placed_) return;
  here_.position = pages_.position(page_);
  archive_->marks().left(title_, here_.position);
  archive_->saveMarks();
}

void WikiArticleActivity::follow(const uint32_t article) {
  {
    RenderLock lock(*this);
    rememberPlace();
  }
  if (trail_.size() == TRAIL_MAX) trail_.erase(trail_.begin());
  trail_.push_back(here_);
  open(Place{article, 0});
}

void WikiArticleActivity::goBack() {
  if (trail_.empty()) {
    finish();
    return;
  }
  {
    RenderLock lock(*this);
    rememberPlace();
  }
  const Place place = trail_.back();
  trail_.pop_back();
  open(place);
}

void WikiArticleActivity::layOut() {
  if (failed_ || pages_.done()) return;
  RenderLock lock(RenderLock::Mode::Try);
  if (!lock.ownsLock()) return;
  if (!pages_.work(LAYOUT_STEP_MS)) {
    // What is laid out can still be read; with nothing to show, say so.
    if (pages_.count() == 0) {
      failed_ = true;
      requestUpdate();
      return;
    }
  }
  const bool done = pages_.done();
  if (!placed_) {
    // The page of the target is certain once the next one has started.
    const int page = pages_.pageAt(target_);
    const bool known = done || page + 1 < pages_.count();
    if (known && (done || millis() - openedAt_ >= WAIT_FOR_COUNT_MS)) {
      page_ = page;
      placed_ = true;
      requestUpdate();
    }
  } else if (turnWhenReady_ && page_ + 1 < pages_.count()) {
    ++page_;
    turnWhenReady_ = false;
    requestUpdate();
  }
  if (done) {
    turnWhenReady_ = false;
    LOG_INF("WIKI", "Laid out %d pages in %lu ms", pages_.count(), millis() - openedAt_);
  }
}

void WikiArticleActivity::turn(const int delta) {
  if (!placed_) return;
  RenderLock lock(*this);
  if (delta > 0 && page_ + 1 >= pages_.count()) {
    turnWhenReady_ = !pages_.done();
    return;
  }
  const int page = std::clamp(page_ + delta, 0, pages_.count() - 1);
  if (page == page_) return;
  page_ = page;
  requestUpdate();
}

void WikiArticleActivity::toggleSaved() {
  if (failed_) return;
  RenderLock lock(*this);
  archive_->marks().toggleSaved(here_.article, title_, placed_ ? pages_.position(page_) : here_.position);
  archive_->saveMarks();
  requestUpdate();
}

// Confirm, for reading with the buttons alone: the links on the page as a list.
void WikiArticleActivity::showLinks() {
  std::vector<uint32_t> articles;
  std::vector<std::string> names;
  {
    RenderLock lock(*this);
    for (const PageLink& link : links_) {
      uint32_t article = 0;
      std::string name;
      if (!wiki::HtmlWriter::parseHref(link.href, article) ||
          std::find(articles.begin(), articles.end(), article) != articles.end() ||
          !archive_->reader().title(article, name)) {
        continue;
      }
      articles.push_back(article);
      names.push_back(std::move(name));
    }
  }
  if (articles.empty()) return;
  popup_.show(StrId::STR_WIKI_LINKS, std::move(names), 0,
              [this, articles = std::move(articles)](const int index) { follow(articles[index]); });
  requestUpdate();
}

bool WikiArticleActivity::handleTap() {
  int x = 0;
  int y = 0;
  if (!mappedInput.wasScreenTapped(x, y)) return false;
  Rect save;
  uint32_t article = 0;
  bool onLink = false;
  {
    RenderLock lock(*this);
    save = saveHit_;
    const Rect area = textArea();
    const PageLink* link = SETTINGS.touchReaderControls ? EpubReaderUtils::linkAtPoint(links_, x, y, area.x, area.y)
                                                        : nullptr;
    onLink = link && wiki::HtmlWriter::parseHref(link->href, article);
  }
  if (save.width > 0 && x >= save.x && x < save.x + save.width && y >= save.y && y < save.y + save.height) {
    haptic_feedback::touchAction();
    toggleSaved();
    return true;
  }
  if (onLink) {
    haptic_feedback::touchAction();
    follow(article);
    return true;
  }
  return false;
}

void WikiArticleActivity::loop() {
  layOut();
  if (popup_.handleInput(mappedInput, [this] { requestUpdate(); })) return;
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    goBack();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    showLinks();
    return;
  }
  if (handleTap()) return;

  const auto touch = ReaderUtils::detectTouchPageTurn(renderer, mappedInput, false, /*reserveReaderMenuTap=*/false);
  if (touch.prev || touch.next) {
    if (touch.tapped()) haptic_feedback::touchAction();
    turn(touch.next ? 1 : -1);
    return;
  }
  const auto front = ReaderUtils::getFrontPageTurnButtons(mappedInput);
  buttonNavigator_.onPressAndContinuous({MappedInputManager::Button::PageForward, front.next}, [this] { turn(1); });
  buttonNavigator_.onPressAndContinuous({MappedInputManager::Button::PageBack, front.previous}, [this] { turn(-1); });
}

void WikiArticleActivity::render(RenderLock&&) {
  if (popup_.processRender(renderer, mappedInput)) return;
  // Until its first page is known, the screen before stays: a frame without text would only be a flash.
  if (!placed_ && !failed_) return;

  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect header{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight};
  saveHit_ = Rect();
  if (failed_ || !GUI.drawSaveHeader(renderer, header, title_.c_str(), archive_->marks().isSaved(title_), saveHit_)) {
    GUI.drawHeader(renderer, header, title_.c_str());
  }
  if (failed_) {
    links_.clear();
    drawMessageScreen(renderer, MessageIcon::Error, tr(STR_WIKI_ARTICLE_FAILED), nullptr, nullptr, true);
    renderer.displayBuffer();
    return;
  }

  const Rect area = textArea();
  if (const auto page = pages_.load(page_)) {
    const int font = SETTINGS.getReaderFontId();
    // Drawn twice: the first pass only collects the glyphs, so that they are loaded together.
    auto scope = renderer.getFontCacheManager()->createPrewarmScope();
    page->render(renderer, font, area.x, area.y);
    scope.endScanAndPrewarm();
    page->render(renderer, font, area.x, area.y);
    links_ = page->links;
  } else {
    links_.clear();
    LOG_ERR("WIKI", "Cannot read page %d", page_);
  }

  char count[24];
  if (pages_.done()) {
    snprintf(count, sizeof(count), "%d/%d", page_ + 1, pages_.count());
  } else {
    snprintf(count, sizeof(count), "%d", page_ + 1);
  }
  const int width = renderer.getTextWidth(UI_CAPTION_FONT_ID, count);
  const int height = renderer.getLineHeight(UI_CAPTION_FONT_ID);
  const int x = area.x + (area.width - width) / 2;
  const int y = area.y + area.height + (designToLogical(renderer, FOOTER) - height) / 2;
  renderer.drawText(UI_CAPTION_FONT_ID, x, y, count);
#if CROSSPOINT_GRAY_UI
  if (renderer.isGrayFrame()) renderer.tintGray(x, y, width, height, KaftShade::SECONDARY);
#endif
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), links_.empty() ? "" : tr(STR_WIKI_LINKS), "<", ">");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}

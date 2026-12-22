#pragma once

#include <Epub/PageLink.h>

#include <memory>
#include <string>
#include <vector>

#include "WikiArchive.h"
#include "WikiPages.h"
#include "activities/Activity.h"
#include "components/OptionPopup.h"
#include "util/ButtonNavigator.h"

// One wiki article, in pages like a book's. A tap on a link opens that article, and Back returns to the place it was
// followed from. The bookmark in the header saves the article.
class WikiArticleActivity final : public Activity {
 public:
  WikiArticleActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::shared_ptr<WikiArchive> archive,
                      uint32_t article, uint32_t position)
      : Activity("WikiArticle", renderer, mappedInput),
        archive_(std::move(archive)),
        here_{article, position},
        target_(position) {}

  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool skipLoopDelay() override { return !failed_ && !pages_.done(); }

 private:
  struct Place {
    uint32_t article = 0;
    uint32_t position = 0;
  };
  static constexpr size_t TRAIL_MAX = 50;

  Rect textArea() const;
  void open(const Place& place);
  void follow(uint32_t article);
  void goBack();
  void layOut();
  void turn(int delta);
  void toggleSaved();
  void rememberPlace();
  void showLinks();
  bool handleTap();

  std::shared_ptr<WikiArchive> archive_;
  Place here_;
  std::string title_;
  std::vector<Place> trail_;  // the articles whose links led here
  WikiPages pages_;
  int page_ = 0;
  uint32_t target_ = 0;       // open at this place, once its page is laid out
  bool placed_ = false;       // the page to show is known
  bool turnWhenReady_ = false;
  bool failed_ = false;
  uint32_t openedAt_ = 0;

  // Of the page on screen.
  std::vector<PageLink> links_;
  Rect saveHit_;

  OptionPopup popup_;
  ButtonNavigator buttonNavigator_;
};

#pragma once

#include <Epub/Page.h>
#include <HalStorage.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "PwaReader.h"

class ChapterHtmlSlimParser;
class GfxRenderer;

// One article laid out into book pages with the reader's font and spacing. The pages go to a file on the card, as a
// book's do, so a long article takes no more memory than a short one. Hold the render lock around every call.
class WikiPages {
 public:
  WikiPages();
  ~WikiPages();

  // Starts on an article, dropping the one before. False when it cannot be read.
  bool begin(GfxRenderer& renderer, wiki::PwaReader& reader, uint32_t articleId, int width, int height);
  // Lays out more pages, for about `budgetMs`. False when it failed.
  bool work(uint32_t budgetMs);
  void clear();

  bool done() const { return parser_ == nullptr; }
  int count() const { return static_cast<int>(pages_.size()); }
  std::unique_ptr<Page> load(int page);
  // Where a page starts in the text, and the last page so far that starts at or before a place.
  uint32_t position(int page) const;
  int pageAt(uint32_t position) const;

 private:
  struct Entry {
    uint32_t offset;
    uint32_t position;
  };

  bool writeArticle(wiki::PwaReader& reader, uint32_t articleId);

  // The parser keeps a reference to its path.
  std::string source_;
  std::unique_ptr<ChapterHtmlSlimParser> parser_;
  HalFile file_;
  std::vector<Entry> pages_;
  uint32_t end_ = 0;
  bool failed_ = false;
};

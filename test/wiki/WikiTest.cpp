#include <expat.h>
#include <gtest/gtest.h>

#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "PwaReader.h"
#include "WikiFold.h"
#include "WikiHtml.h"
#include "WikiMarks.h"

namespace {

// PocketWiki's own sample archive: 50 articles that link to each other.
class Bytes final : public wiki::Source {
 public:
  std::vector<char> data;
  uint32_t size() override { return static_cast<uint32_t>(data.size()); }
  bool read(const uint32_t offset, void* out, const size_t length) override {
    if (static_cast<uint64_t>(offset) + length > data.size()) return false;
    memcpy(out, data.data() + offset, length);
    return true;
  }
};

Bytes sample() {
  std::ifstream in(std::string(WIKI_FIXTURES) + "/foundations-of-science.pwa", std::ios::binary);
  Bytes bytes;
  bytes.data.assign(std::istreambuf_iterator<char>(in), {});
  return bytes;
}

void put32(Bytes& bytes, const size_t at, const uint32_t value) {
  for (int i = 0; i < 4; ++i) bytes.data[at + i] = static_cast<char>(value >> (8 * i));
}
uint32_t get32(const Bytes& bytes, const size_t at) {
  uint32_t value = 0;
  for (int i = 0; i < 4; ++i) value |= static_cast<uint32_t>(static_cast<uint8_t>(bytes.data[at + i])) << (8 * i);
  return value;
}

std::string html(wiki::PwaReader& reader, const uint32_t article, bool* ok = nullptr) {
  std::string out;
  wiki::HtmlWriter writer([&out](const char* data, const size_t length) {
    out.append(data, length);
    return true;
  });
  writer.begin();
  const bool read = reader.readArticle(article, writer);
  const bool finished = writer.finish();
  if (ok) *ok = read && finished;
  return out;
}

bool wellFormed(const std::string& xml) {
  XML_Parser parser = XML_ParserCreate("UTF-8");
  const bool ok = XML_Parse(parser, xml.data(), static_cast<int>(xml.size()), 1) != XML_STATUS_ERROR;
  XML_ParserFree(parser);
  return ok;
}

std::vector<std::string> titles(const std::vector<wiki::Hit>& hits) {
  std::vector<std::string> out;
  for (const auto& hit : hits) out.push_back(hit.title);
  return out;
}

std::string blocks(const std::function<void(wiki::HtmlWriter&)>& write) {
  std::string out;
  wiki::HtmlWriter writer([&out](const char* data, const size_t length) {
    out.append(data, length);
    return true;
  });
  writer.begin();
  write(writer);
  EXPECT_TRUE(writer.finish());
  EXPECT_TRUE(wellFormed(out)) << out;
  constexpr size_t OPEN = sizeof("<html><body>") - 1;
  constexpr size_t CLOSE = sizeof("</body></html>") - 1;
  return out.substr(OPEN, out.size() - OPEN - CLOSE);
}

void text(wiki::HtmlWriter& writer, const char* words, const uint8_t style = 0) {
  writer.onText(words, strlen(words), style);
}

}  // namespace

TEST(WikiArchiveTest, OpensTheSample) {
  Bytes bytes = sample();
  wiki::PwaReader reader(bytes);
  ASSERT_TRUE(reader.open());
  EXPECT_EQ(reader.name(), "Foundations of Science");
  EXPECT_EQ(reader.articleCount(), 50u);
}

TEST(WikiArchiveTest, ListsEveryArticleOnceInTitleOrder) {
  Bytes bytes = sample();
  wiki::PwaReader reader(bytes);
  ASSERT_TRUE(reader.open());
  std::set<uint32_t> ids;
  std::string before;
  for (uint32_t i = 0; i < reader.articleCount(); ++i) {
    wiki::Hit hit;
    ASSERT_TRUE(reader.byPosition(i, hit));
    const std::string key = wiki::foldKey(hit.title);
    EXPECT_LE(before, key);
    before = key;
    ids.insert(hit.articleId);
  }
  EXPECT_EQ(ids.size(), reader.articleCount());
  wiki::Hit hit;
  EXPECT_FALSE(reader.byPosition(reader.articleCount(), hit));
}

TEST(WikiArchiveTest, EveryArticleBecomesWellFormedXhtmlWithLinksThatLead) {
  Bytes bytes = sample();
  wiki::PwaReader reader(bytes);
  ASSERT_TRUE(reader.open());
  int links = 0;
  for (uint32_t id = 0; id < reader.articleCount(); ++id) {
    bool ok = false;
    const std::string page = html(reader, id, &ok);
    EXPECT_TRUE(ok) << id;
    EXPECT_TRUE(wellFormed(page)) << id;
    EXPECT_GT(page.size(), 200u) << id;
    for (size_t at = page.find("href=\""); at != std::string::npos; at = page.find("href=\"", at + 1)) {
      const size_t start = at + 6;
      const std::string href = page.substr(start, page.find('"', start) - start);
      uint32_t target = 0;
      std::string title;
      ASSERT_TRUE(wiki::HtmlWriter::parseHref(href.c_str(), target)) << href;
      EXPECT_TRUE(reader.title(target, title)) << href;
      ++links;
    }
  }
  EXPECT_GT(links, 50);
}

TEST(WikiArchiveTest, SearchPutsTitlesThatStartWithTheWordsFirst) {
  Bytes bytes = sample();
  wiki::PwaReader reader(bytes);
  ASSERT_TRUE(reader.open());
  EXPECT_EQ(titles(reader.search("mar", 25)), (std::vector<std::string>{"Marie Curie", "Mars", "Mary Anning"}));
  EXPECT_EQ(titles(reader.search("  NEWTON ", 25)), std::vector<std::string>{"Isaac Newton"});
  EXPECT_EQ(titles(reader.search("the", 1)).size(), 1u);
  // "theory" starts with it, "Mathematics" would only contain it.
  for (const auto& title : titles(reader.search("the", 25))) {
    const std::string key = " " + wiki::foldKey(title);
    EXPECT_NE(key.find(" the"), std::string::npos) << title;
  }
  EXPECT_TRUE(reader.search("zzz", 25).empty());
  EXPECT_TRUE(reader.search("   ", 25).empty());
}

TEST(WikiArchiveTest, SearchFindsNoTitleTwice) {
  Bytes bytes = sample();
  wiki::PwaReader reader(bytes);
  ASSERT_TRUE(reader.open());
  for (const char* query : {"a", "s", "t", "ma", "of"}) {
    std::set<uint32_t> ids;
    const auto hits = reader.search(query, 100);
    for (const auto& hit : hits) ids.insert(hit.articleId);
    EXPECT_EQ(ids.size(), hits.size()) << query;
  }
}

TEST(WikiArchiveTest, FindsAnArticleByItsTitle) {
  Bytes bytes = sample();
  wiki::PwaReader reader(bytes);
  ASSERT_TRUE(reader.open());
  for (uint32_t id = 0; id < reader.articleCount(); ++id) {
    std::string title;
    ASSERT_TRUE(reader.title(id, title));
    uint32_t found = UINT32_MAX;
    ASSERT_TRUE(reader.find(title, found)) << title;
    EXPECT_EQ(found, id);
  }
  uint32_t found = 0;
  EXPECT_FALSE(reader.find("Isaac", found));
}

TEST(WikiArchiveTest, RefusesOtherFiles) {
  Bytes empty;
  EXPECT_FALSE(wiki::PwaReader(empty).open());
  Bytes magic = sample();
  magic.data[3] = '2';
  EXPECT_FALSE(wiki::PwaReader(magic).open());
  Bytes version = sample();
  version.data[4] = 2;
  EXPECT_FALSE(wiki::PwaReader(version).open());
  Bytes count = sample();
  put32(count, 8, 0x7FFFFFFF);
  EXPECT_FALSE(wiki::PwaReader(count).open());
}

TEST(WikiArchiveTest, SurvivesATruncatedFile) {
  const Bytes whole = sample();
  for (size_t size = 72; size < whole.data.size(); size += 997) {
    Bytes cut;
    cut.data.assign(whole.data.begin(), whole.data.begin() + static_cast<std::ptrdiff_t>(size));
    wiki::PwaReader reader(cut);
    if (!reader.open()) continue;
    reader.search("ma", 25);
    int damaged = 0;
    for (uint32_t id = 0; id < reader.articleCount(); ++id) {
      bool ok = false;
      html(reader, id, &ok);
      if (!ok) ++damaged;
    }
    EXPECT_GT(damaged, 0) << size;
  }
}

TEST(WikiArchiveTest, SurvivesDamagedBytes) {
  const Bytes whole = sample();
  uint32_t random = 1;
  for (int round = 0; round < 300; ++round) {
    Bytes bad = whole;
    for (int i = 0; i < 20; ++i) {
      random = random * 1664525u + 1013904223u;
      // The first bytes would only fail the check on opening.
      bad.data[12 + (random >> 8) % (bad.data.size() - 12)] = static_cast<char>(random);
    }
    wiki::PwaReader reader(bad);
    if (!reader.open()) continue;
    reader.search("ma", 25);
    for (uint32_t id = 0; id < reader.articleCount(); ++id) {
      EXPECT_TRUE(wellFormed(html(reader, id)));
    }
  }
}

TEST(WikiArchiveTest, RefusesAHugeBlock) {
  Bytes bytes = sample();
  const uint32_t index = get32(bytes, get32(bytes, 20) + 6);
  put32(bytes, index + 8, 0x7FFFFFFF);
  wiki::PwaReader reader(bytes);
  ASSERT_TRUE(reader.open());
  bool ok = true;
  html(reader, 0, &ok);
  EXPECT_FALSE(ok);
}

TEST(WikiHtmlTest, WritesParagraphsHeadingsAndRules) {
  using wiki::BlockInfo;
  using wiki::BlockKind;
  EXPECT_EQ(blocks([](auto& w) {
              w.onBlockStart(BlockInfo{BlockKind::Heading, 1, 0, false});
              text(w, "Life");
              w.onBlockStart(BlockInfo{BlockKind::Paragraph, 0, 0, false});
              text(w, "a < b & c ");
              text(w, "bold", wiki::kStyleBold);
              text(w, "both", wiki::kStyleBold | wiki::kStyleItalic);
              w.onLink(12, "Mars", 4);
              w.onBlockStart(BlockInfo{BlockKind::Rule, 0, 0, false});
            }),
            "<h2>Life</h2><p>a &lt; b &amp; c <b>bold</b><b><i>both</i></b><a href=\"wiki:12\">Mars</a></p><hr/>");
}

TEST(WikiHtmlTest, CollectsHeadings) {
  using wiki::BlockInfo;
  using wiki::BlockKind;
  std::vector<wiki::HtmlWriter::Heading> headings;
  blocks([&headings](auto& w) {
    w.onBlockStart(BlockInfo{BlockKind::Paragraph, 0, 0, false});
    text(w, "né & ok");  // seven characters, however they are written
    w.onBlockStart(BlockInfo{BlockKind::Heading, 1, 0, false});
    text(w, " Early ");
    w.onLink(3, "life", 4);
    w.onBlockStart(BlockInfo{BlockKind::Heading, 2, 0, false});  // empty
    w.onBlockStart(BlockInfo{BlockKind::Heading, 2, 0, false});
    text(w, "Work");
    w.onBlockStart(BlockInfo{BlockKind::Paragraph, 0, 0, false});
    text(w, "Text.");
    headings = w.takeHeadings();
  });
  ASSERT_EQ(headings.size(), 2u);
  EXPECT_EQ(headings[0].title, "Early life");
  EXPECT_EQ(headings[0].level, 1);
  EXPECT_EQ(headings[0].position, 8u);
  EXPECT_EQ(headings[1].title, "Work");
  EXPECT_EQ(headings[1].level, 2);
  EXPECT_EQ(headings[1].position, 18u);
}

TEST(WikiHtmlTest, NestsLists) {
  using wiki::BlockInfo;
  using wiki::BlockKind;
  const auto item = [](wiki::HtmlWriter& w, const uint8_t depth, const bool ordered, const char* words) {
    w.onBlockStart(BlockInfo{BlockKind::ListItem, 0, depth, ordered});
    text(w, words);
  };
  EXPECT_EQ(blocks([&](auto& w) {
              item(w, 0, true, "one");
              item(w, 1, false, "in");
              item(w, 0, true, "two");
              item(w, 0, false, "dot");
              w.onBlockStart(BlockInfo{});
              text(w, "after");
            }),
            "<ol><li>one</li><ul><li>in</li></ul><li>two</li></ol><ul><li>dot</li></ul><p>after</p>");
  blocks([&](auto& w) { item(w, 200, false, "deeper than the format allows"); });
}

TEST(WikiHtmlTest, DropsWhatXmlCannotHold) {
  EXPECT_EQ(blocks([](auto& w) { text(w, "a\x01\xC3 b\xED\xA0\x80 \xC3\xA9 \xE2\x82\xAC\xF0\x9F\x8C\x8D"); }),
            "<p>a b \xC3\xA9 \xE2\x82\xAC\xF0\x9F\x8C\x8D</p>");
}

TEST(WikiHtmlTest, ReadsOnlyItsOwnLinks) {
  uint32_t id = 0;
  EXPECT_TRUE(wiki::HtmlWriter::parseHref("wiki:4000000000", id));
  EXPECT_EQ(id, 4000000000u);
  for (const char* href : {"", "wiki:", "wiki:-1", "wiki:1x", "chapter.xhtml#1"}) {
    EXPECT_FALSE(wiki::HtmlWriter::parseHref(href, id)) << href;
  }
}

TEST(WikiMarksTest, KeepsRecentNewestFirstWithoutRepeats) {
  wiki::Marks marks;
  marks.read(1, "One", 0);
  marks.read(2, "Two", 5);
  marks.read(1, "One", 9);
  ASSERT_EQ(marks.recent().size(), 2u);
  EXPECT_EQ(marks.recent()[0].title, "One");
  EXPECT_EQ(marks.recent()[0].position, 9u);
  for (uint32_t i = 0; i < 80; ++i) marks.read(i, "Article " + std::to_string(i), 0);
  EXPECT_EQ(marks.recent().size(), wiki::Marks::RECENT_MAX);
}

TEST(WikiMarksTest, SavesAndComesBackFromText) {
  wiki::Marks marks;
  EXPECT_TRUE(marks.toggleSaved(7, "Mars", 3));
  marks.read(7, "Mars", 0);
  marks.left("Mars", 120);
  EXPECT_TRUE(marks.toggleSaved(8, "Tab\there", 0));

  wiki::Marks again;
  again.parse(marks.serialize());
  EXPECT_TRUE(again.isSaved("Mars"));
  EXPECT_TRUE(again.isSaved("Tab\there"));
  ASSERT_EQ(again.saved().size(), 2u);
  EXPECT_EQ(again.saved()[1].position, 120u);
  EXPECT_EQ(again.recent()[0].articleId, 7u);
  EXPECT_FALSE(again.toggleSaved(7, "Mars", 0));
  EXPECT_FALSE(again.isSaved("Mars"));
}

TEST(WikiMarksTest, IgnoresDamagedLines) {
  wiki::Marks marks;
  marks.parse("\n\nr\nr\t1\ns\t1\t2\ns\t1\t2\t\ngarbage\nr\t4\t5\tGood\nr\t6\t7\tNo end");
  EXPECT_TRUE(marks.saved().empty());
  ASSERT_EQ(marks.recent().size(), 2u);
  EXPECT_EQ(marks.recent()[0].title, "Good");
}

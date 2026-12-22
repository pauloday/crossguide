// Audiobooks' Find (7a-17): LibriVox's catalogue read and asked (src/apps/audiobooks/LibriVox.cpp) against the
// catalogue's real answers in fixtures/ (saved 2026-12-15 from the addresses the device asks), what a download writes
// on the card.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "LibriVox.h"
#include "audio/BookChapterList.h"

using namespace apps::audiobooks;
namespace lv = apps::audiobooks::librivox;

namespace {

std::string readFixture(const char* name) {
  const std::string path = std::string(FIXTURE_DIR) + "/" + name;
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return "";
  std::string out;
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
  fclose(f);
  return out;
}

// Fed as the network hands it over: `piece` bytes at a time.
bool feedAll(lv::Reader& r, const std::string& body, const size_t piece = 1460) {
  for (size_t at = 0; at < body.size(); at += piece) {
    const size_t n = std::min(piece, body.size() - at);
    if (!r.feed(body.data() + at, n)) return false;
  }
  return r.finish();
}

int findTitle(const lv::BookList& list, const char* title) {
  for (int i = 0; i < list.count(); i++) {
    if (strcmp(list.at(i).title, title) == 0) return i;
  }
  return -1;
}

}  // namespace

// --- Lists -----------------------------------------------------------------------------------------------------------

TEST(LibriVoxList, TitleSearchKeepsFinishedBooksInTheLanguageWithTheirArticle) {
  lv::BookList list;
  lv::Reader r(&list, "English");
  ASSERT_TRUE(feedAll(r, readFixture("title-pride.json")));
  EXPECT_EQ(r.seen(), 10);
  EXPECT_EQ(list.count(), 9);  // one project not finished: no length, no audio
  EXPECT_EQ(r.added(), 9);
  EXPECT_STREQ(list.at(0).title, "Pride and Prejudice");
  EXPECT_STREQ(list.at(0).author, "Jane Austen");
  EXPECT_EQ(list.at(0).id, 253u);
  EXPECT_EQ(list.at(0).seconds, 47204u);
  EXPECT_FALSE(list.at(0).onCard);
  for (int i = 0; i < list.count(); i++) EXPECT_GT(list.at(i).seconds, 0u);
  // "Pride That Comes After" is "The Pride That Comes After" (its address says so).
  EXPECT_GE(findTitle(list, "The Pride That Comes After"), 0);
  EXPECT_FALSE(r.notFound());
}

TEST(LibriVoxList, TheArticleComesBackFromTheAddressOnlyWhenTheFirstWordMatches) {
  lv::BookList list;
  lv::Reader r(&list, "English");
  ASSERT_TRUE(feedAll(r, readFixture("author-dickens.json")));
  EXPECT_EQ(r.seen(), 50);
  EXPECT_EQ(list.count(), 37);  // the Dutch, German... readings left out
  EXPECT_GE(findTitle(list, "A Christmas Carol"), 0);
  EXPECT_GE(findTitle(list, "A Tale of Two Cities"), 0);
  EXPECT_GE(findTitle(list, "Bleak House"), 0);
  EXPECT_GE(findTitle(list, "A Christmas Carol (version 02)"), 0);
  EXPECT_LT(findTitle(list, "Christmas Carol"), 0);
  // The author asked for, or the first of a book's several ("No Thoroughfare": Wilkie Collins and Charles Dickens).
  int dickens = 0;
  for (int i = 0; i < list.count(); i++) dickens += strstr(list.at(i).author, "Dickens") != nullptr;
  EXPECT_EQ(dickens, list.count() - 2);
  EXPECT_STREQ(list.at(findTitle(list, "No Thoroughfare")).author, "Wilkie Collins");
}

TEST(LibriVoxList, EveryLanguageWhenNoneIsChosen) {
  lv::BookList list;
  lv::Reader r(&list, "");
  ASSERT_TRUE(feedAll(r, readFixture("author-dickens.json")));
  EXPECT_EQ(list.count(), 50);
}

TEST(LibriVoxList, PagesFollowEachOtherAndSayWhenMoreMayFollow) {
  lv::BookList list;
  {
    lv::Reader r(&list, "English");
    ASSERT_TRUE(feedAll(r, readFixture("author-dickens.json")));
    list.pageRead(0, r.seen());
  }
  EXPECT_TRUE(list.more());
  EXPECT_EQ(list.nextOffset(), 50);
  const int first = list.count();
  {
    lv::Reader r(&list, "English");
    ASSERT_TRUE(feedAll(r, readFixture("author-dickens-50.json")));
    list.pageRead(50, r.seen());
    EXPECT_EQ(list.count(), first + r.added());
  }
  EXPECT_EQ(list.nextOffset(), 100);
  // A short page: nothing more.
  lv::BookList pride;
  lv::Reader r(&pride, "English");
  ASSERT_TRUE(feedAll(r, readFixture("title-pride.json")));
  pride.pageRead(0, r.seen());
  EXPECT_FALSE(pride.more());
}

TEST(LibriVoxList, NothingFoundIsAnEmptyListNotAFailure) {
  lv::BookList list;
  lv::Reader r(&list, "English");
  EXPECT_TRUE(feedAll(r, readFixture("title-zzyzx.json")));
  EXPECT_TRUE(r.notFound());
  EXPECT_EQ(list.count(), 0);
}

TEST(LibriVoxList, GenreAndLatest) {
  lv::BookList genre;
  lv::Reader g(&genre, "English");
  ASSERT_TRUE(feedAll(g, readFixture("genre-detective.json")));
  EXPECT_EQ(genre.count(), 50);
  EXPECT_GE(findTitle(genre, "The Red House Mystery"), 0);
  EXPECT_GE(findTitle(genre, "The Innocence of Father Brown"), 0);
  lv::BookList latest;
  lv::Reader l(&latest, "English");
  ASSERT_TRUE(feedAll(l, readFixture("latest.json")));
  EXPECT_EQ(latest.count(), 43);
  EXPECT_STREQ(latest.at(0).title, "The Cherry");  // newest first
}

TEST(LibriVoxList, PopularIsArchiveOrgsMostDownloadedBooks) {
  lv::BookList list;
  lv::Reader r(&list, lv::Reader::Answer::Popular);
  ASSERT_TRUE(feedAll(r, readFixture("popular-en.json")));
  EXPECT_EQ(list.count(), 50);
  EXPECT_STREQ(list.at(0).title, "The Art of War");
  EXPECT_STREQ(list.at(0).author, "Sun Tzu");
  EXPECT_STREQ(list.at(0).item, "art_of_war_librivox");
  EXPECT_EQ(list.at(0).seconds, 1u * 3600 + 12 * 60 + 14);
  EXPECT_EQ(list.at(0).id, 0u);  // found when its page is opened
  // ", by Lewis Carroll" is the item's, not the book's.
  EXPECT_STREQ(list.at(1).title, "Alice's Adventures in Wonderland");
  for (int i = 0; i < list.count(); i++) {
    EXPECT_GT(list.at(i).seconds, 0u);
    EXPECT_TRUE(list.at(i).item[0] != '\0');
  }
  lv::BookList fr;
  lv::Reader f(&fr, lv::Reader::Answer::Popular);
  ASSERT_TRUE(feedAll(f, readFixture("popular-fr.json")));
  EXPECT_EQ(fr.count(), 50);
  EXPECT_STREQ(fr.at(0).item, "fables_lafontaine_01_librivox");
  EXPECT_EQ(fr.at(0).seconds, 43u * 60 + 45);
}

TEST(LibriVoxList, APopularRowsPageIsFoundByItsItem) {
  lv::Reader alice("alice_in_wonderland_librivox");
  ASSERT_TRUE(feedAll(alice, readFixture("lookup-alice.json")));
  EXPECT_EQ(alice.foundId(), 200u);
  lv::Reader version("alices_adventures_1003");
  ASSERT_TRUE(feedAll(version, readFixture("lookup-alice.json")));
  EXPECT_EQ(version.foundId(), 4139u);
  lv::Reader moby("moby_dick_librivox");
  ASSERT_TRUE(feedAll(moby, readFixture("lookup-moby.json")));
  EXPECT_EQ(moby.foundId(), 753u);
  lv::Reader none("not_there_librivox");
  ASSERT_TRUE(feedAll(none, readFixture("lookup-moby.json")));
  EXPECT_EQ(none.foundId(), 0u);
}

// --- A book ----------------------------------------------------------------------------------------------------------

TEST(LibriVoxBook, ABookWithOneReader) {
  lv::Book b;
  lv::Reader r(&b);
  ASSERT_TRUE(feedAll(r, readFixture("book-308.json")));
  EXPECT_EQ(b.id, 308u);
  EXPECT_STREQ(b.title, "The Red House Mystery");
  EXPECT_STREQ(b.author, "A. A. Milne");
  EXPECT_STREQ(b.narrator, "Kristin Hughes");  // "(1974-2021)" left out
  EXPECT_EQ(b.readers, 1);
  EXPECT_STREQ(b.genre, "Detective Fiction");
  EXPECT_STREQ(b.language, "English");
  EXPECT_STREQ(b.item, "red_house_mystery_librivox");
  EXPECT_EQ(b.seconds, 24946u);
  EXPECT_EQ(b.chapterCount(), 22);
  EXPECT_TRUE(b.downloadable());
  EXPECT_STREQ(b.chapter(0).title, "Mrs. Stevens is Frightened");
  EXPECT_TRUE(strstr(b.chapter(0).url, "archive.org/download/red_house_mystery_librivox/") != nullptr);
  EXPECT_TRUE(strstr(b.chapter(0).url, "_64kb.mp3") != nullptr);
  uint32_t sum = 0;
  for (int i = 0; i < b.chapterCount(); i++) sum += b.chapter(i).seconds;
  EXPECT_NEAR(static_cast<double>(sum), 24946.0, 30.0);
  EXPECT_TRUE(strstr(b.about, "Antony Gillingham arrives at the Red House") == b.about);
  EXPECT_TRUE(strstr(b.about, "(Summary by Kristin Hughes)") != nullptr);
  EXPECT_TRUE(strstr(b.about, "  ") == nullptr);
  EXPECT_EQ(b.bytes(), 24946ull * 8000);
}

TEST(LibriVoxBook, AGroupReadingAndItsHtml) {
  lv::Book b;
  lv::Reader r(&b);
  ASSERT_TRUE(feedAll(r, readFixture("book-253.json"), 7));
  EXPECT_EQ(b.chapterCount(), 37);
  EXPECT_EQ(b.readers, 13);
  EXPECT_STREQ(b.narrator, "");
  EXPECT_STREQ(b.chapter(0).title, "Chapters 1-3");
  EXPECT_TRUE(strstr(b.about, "<em>") == nullptr);
  EXPECT_TRUE(strstr(b.about, "Pride and Prejudice is the most famous of Jane Austen") == b.about);
}

TEST(LibriVoxBook, ALongBookAndALongDescription) {
  lv::Book b;
  lv::Reader r(&b);
  ASSERT_TRUE(feedAll(r, readFixture("book-9845.json"), 333));
  EXPECT_EQ(b.chapterCount(), 119);
  EXPECT_GT(b.readers, 40);
  EXPECT_LT(strlen(b.about), lv::kAboutBytes);
  EXPECT_TRUE(strstr(b.about, "<a ") == nullptr);
  EXPECT_TRUE(strstr(b.about, "\r") == nullptr);
  EXPECT_STREQ(b.chapter(0).title, "Cast list");
  EXPECT_STREQ(b.item, "montecristo_2611_librivox");
}

TEST(LibriVoxBook, CutShortOrBrokenAnswers) {
  const std::string whole = readFixture("book-308.json");
  {
    lv::Book b;
    lv::Reader r(&b);
    const std::string half = whole.substr(0, whole.size() / 2);
    EXPECT_FALSE(feedAll(r, half));
    EXPECT_STREQ(r.error(), "cut short");
  }
  {
    lv::Book b;
    lv::Reader r(&b);
    EXPECT_FALSE(feedAll(r, "<html><body>Bad gateway</body></html>"));
  }
  {
    lv::Book b;
    lv::Reader r(&b);
    EXPECT_FALSE(feedAll(r, ""));
  }
  {
    lv::BookList list;
    lv::Reader r(&list, "English");
    EXPECT_FALSE(feedAll(r, "{\"books\":[{\"id\":\"1\",\"title\":\"A\"]]}"));
  }
  {
    // Not the answer looked for: JSON without a list.
    lv::BookList list;
    lv::Reader r(&list, "English");
    EXPECT_FALSE(feedAll(r, "{\"something\":1}"));
  }
  {
    // A section without audio: the book is not offered.
    lv::Book b;
    lv::Reader r(&b);
    EXPECT_TRUE(feedAll(r,
                        "{\"books\":[{\"id\":\"9\",\"title\":\"T\",\"sections\":[{\"title\":\"One\","
                        "\"listen_url\":\"\",\"playtime\":\"10\",\"readers\":[]}]}]}"));
    EXPECT_EQ(b.chapterCount(), 1);
    EXPECT_FALSE(b.downloadable());
  }
}

// --- Asking --------------------------------------------------------------------------------------------------------

TEST(LibriVoxAsk, WhatWasTypedAsTheApiTakesIt) {
  char out[160];
  lv::titlePrefix("  The Count of   Monte ", out, sizeof(out));
  EXPECT_STREQ(out, "count of monte");
  lv::titlePrefix("A", out, sizeof(out));  // an article alone stays
  EXPECT_STREQ(out, "a");
  lv::titlePrefix("Anna Karenina", out, sizeof(out));
  EXPECT_STREQ(out, "anna karenina");
  lv::surname("Charles Dickens.", out, sizeof(out));
  EXPECT_STREQ(out, "dickens");
  lv::surname("austen", out, sizeof(out));
  EXPECT_STREQ(out, "austen");
  EXPECT_TRUE(lv::urlEncode("a b&c^d/é", out, sizeof(out)));
  EXPECT_STREQ(out, "a%20b%26c%5Ed%2F%C3%A9");
  EXPECT_FALSE(lv::urlEncode("abcdef", out, 4));
}

TEST(LibriVoxAsk, TheAddresses) {
  char url[600];
  lv::Ask a;
  a.kind = lv::Kind::Title;
  a.text = "The Count of Monte";
  ASSERT_TRUE(lv::listUrl(a, url, sizeof(url)));
  EXPECT_TRUE(strstr(url, "https://librivox.org/api/feed/audiobooks/?format=json&extended=1&fields=%7Bid,title,") ==
              url);
  EXPECT_TRUE(strstr(url, ",url_iarchive%7D") != nullptr);  // 7a-19: the rows' covers
  EXPECT_TRUE(strstr(url, "&limit=50&offset=0&title=%5Ecount%20of%20monte") != nullptr);
  a.text = "Pride & Prejudice";
  ASSERT_TRUE(lv::listUrl(a, url, sizeof(url)));
  EXPECT_TRUE(strstr(url, "title=%5Epride%20%26%20prejudice") != nullptr);
  a.kind = lv::Kind::Author;
  a.text = "Charles Dickens";
  a.offset = 100;
  ASSERT_TRUE(lv::listUrl(a, url, sizeof(url)));
  EXPECT_TRUE(strstr(url, "&offset=100&author=dickens") != nullptr);
  a.kind = lv::Kind::Genre;
  a.genre = "Crime & Mystery Fiction";
  a.offset = 0;
  ASSERT_TRUE(lv::listUrl(a, url, sizeof(url)));
  EXPECT_TRUE(strstr(url, "genre=Crime%20%26%20Mystery%20Fiction") != nullptr);
  a.kind = lv::Kind::Latest;
  a.since = lv::latestSince(1797312000, 0);
  ASSERT_TRUE(lv::listUrl(a, url, sizeof(url)));
  EXPECT_TRUE(strstr(url, "since=1794720000&sort_order=desc") != nullptr);
  a.kind = lv::Kind::Popular;
  a.language = "English";
  ASSERT_TRUE(lv::listUrl(a, url, sizeof(url)));
  EXPECT_TRUE(strstr(url, "https://archive.org/advancedsearch.php?q=collection%3Alibrivoxaudio") == url);
  EXPECT_TRUE(strstr(url, "language%3A%28eng%20OR%20%22English%22%29") != nullptr);
  EXPECT_TRUE(strstr(url, "sort%5B%5D=downloads+desc&rows=50") != nullptr);
  a.language = "Aleut";  // no code known: the name alone
  ASSERT_TRUE(lv::listUrl(a, url, sizeof(url)));
  EXPECT_TRUE(strstr(url, "language%3A%28%22Aleut%22%29") != nullptr);
  // Nothing to ask, or no room for it.
  a.kind = lv::Kind::Title;
  a.text = "   ";
  EXPECT_FALSE(lv::listUrl(a, url, sizeof(url)));
  a.text = "pride";
  EXPECT_FALSE(lv::listUrl(a, url, 40));
  EXPECT_STREQ(url, "");
  ASSERT_TRUE(lv::bookUrl(308, url, sizeof(url)));
  EXPECT_TRUE(strstr(url, "extended=1") != nullptr && strstr(url, "&id=308") != nullptr);
  EXPECT_FALSE(lv::bookUrl(0, url, sizeof(url)));
  ASSERT_TRUE(lv::lookupUrl("Moby Dick, or the Whale", url, sizeof(url)));
  EXPECT_TRUE(strstr(url, "fields=%7Bid,url_zip_file%7D&limit=50&title=%5Emoby%20dick") != nullptr);
  ASSERT_TRUE(lv::coverUrl("red_house_mystery_librivox", url, sizeof(url)));
  EXPECT_STREQ(url, "https://archive.org/services/img/red_house_mystery_librivox");
  EXPECT_FALSE(lv::coverUrl("", url, sizeof(url)));
  // Without a clock: 30 days before the floor given.
  EXPECT_EQ(lv::latestSince(0, 1797312000), 1794720000);
}

// --- Text ----------------------------------------------------------------------------------------------------------

TEST(LibriVoxText, SizesLengthsAndNames) {
  char out[96];
  lv::sizeText(24946ull * 8000, out, sizeof(out));
  EXPECT_STREQ(out, "200 MB");
  lv::sizeText(47204ull * 8000, out, sizeof(out));
  EXPECT_STREQ(out, "378 MB");
  lv::sizeText(178995ull * 8000, out, sizeof(out));
  EXPECT_STREQ(out, "1.4 GB");
  lv::sizeText(1000, out, sizeof(out));
  EXPECT_STREQ(out, "1 MB");
  EXPECT_EQ(lv::runtimeSeconds("1:12:14"), 4334u);
  EXPECT_EQ(lv::runtimeSeconds("43:45"), 2625u);
  EXPECT_EQ(lv::runtimeSeconds("16:31.09"), 16u * 3600 + 31 * 60 + 9);
  EXPECT_EQ(lv::runtimeSeconds("about an hour"), 0u);
  EXPECT_EQ(lv::runtimeSeconds(""), 0u);
  lv::readerName("Kristin Hughes (1974-2021)", out, sizeof(out));
  EXPECT_STREQ(out, "Kristin Hughes");
  lv::readerName("Algy Pug", out, sizeof(out));
  EXPECT_STREQ(out, "Algy Pug");
  lv::readerName("Reader (Fr)", out, sizeof(out));
  EXPECT_STREQ(out, "Reader (Fr)");
  lv::plainText("<p>One &amp; <em>two</em><br />three&#8217;s &nbsp; four</p>", out, sizeof(out));
  EXPECT_STREQ(out, "One & two three\xE2\x80\x99s four");
  lv::plainText("was <em>First Impressions</em>, but<br>never", out, sizeof(out));
  EXPECT_STREQ(out, "was First Impressions, but never");
  lv::plainText("cut <a href=", out, sizeof(out));
  EXPECT_STREQ(out, "cut");
  lv::itemTitle("Alice's Adventures in Wonderland, by Lewis Carroll", "Lewis Carroll", out, sizeof(out));
  EXPECT_STREQ(out, "Alice's Adventures in Wonderland");
  lv::restoreArticle("Red House Mystery", "https://librivox.org/the-red-house-mystery-by-a-a-milne/", out, sizeof(out));
  EXPECT_STREQ(out, "The Red House Mystery");
  lv::restoreArticle("Pickwick Papers (Version 2)", "https://librivox.org/pickwick-papers-the-version-2-by/", out,
                     sizeof(out));
  EXPECT_STREQ(out, "Pickwick Papers (Version 2)");
  lv::restoreArticle("Anne of Green Gables", "https://librivox.org/a-different-slug/", out, sizeof(out));
  EXPECT_STREQ(out, "Anne of Green Gables");
  lv::restoreArticle("The Secret Garden", "https://librivox.org/the-secret-garden/", out, sizeof(out));
  EXPECT_STREQ(out, "The Secret Garden");
}

// --- On the card ---------------------------------------------------------------------------------------------------

TEST(LibriVoxCard, FolderNames) {
  char out[160];
  lv::folderName("A. A. Milne", "The Red House Mystery", 308, 1, out, sizeof(out));
  EXPECT_STREQ(out, "A. A. Milne - The Red House Mystery");
  lv::folderName("", "Poems: Selected / Collected?", 5, 1, out, sizeof(out));
  EXPECT_STREQ(out, "Poems Selected Collected");
  lv::folderName("Various", "...Dots and spaces...  ", 5, 1, out, sizeof(out));
  EXPECT_STREQ(out, "Various - Dots and spaces");  // a leading dot would hide the folder
  lv::folderName("", "\"<>|*", 42, 1, out, sizeof(out));
  EXPECT_STREQ(out, "LibriVox 42");
  lv::folderName("Jane Austen", "Emma", 1, 2, out, sizeof(out));
  EXPECT_STREQ(out, "Jane Austen - Emma (2)");
  // A long name stops on a character's edge, within the limit, with its "(n)" kept.
  std::string longTitle;
  for (int i = 0; i < 40; i++) longTitle += "\xC3\xA9t\xC3\xA9 ";
  lv::folderName("Author", longTitle.c_str(), 1, 3, out, sizeof(out));
  EXPECT_LE(strlen(out), lv::kFolderBytes);
  EXPECT_TRUE(strstr(out, " (3)") == out + strlen(out) - 4);
  for (const char* p = out; *p; p++) EXPECT_NE(*p, '/');
}

TEST(LibriVoxCard, ChapterFilesSortInTheBooksOrder) {
  char a[96];
  char b[96];
  lv::chapterFile(0, 22, "Mrs. Stevens is Frightened", a, sizeof(a));
  EXPECT_STREQ(a, "01 - Mrs. Stevens is Frightened.mp3");
  lv::chapterFile(9, 22, "Outside or Inside?", b, sizeof(b));
  EXPECT_STREQ(b, "10 - Outside or Inside.mp3");
  EXPECT_LT(strcmp(a, b), 0);
  lv::chapterFile(0, 119, "Cast list", a, sizeof(a));
  EXPECT_STREQ(a, "001 - Cast list.mp3");
  lv::chapterFile(99, 119, "", b, sizeof(b));
  EXPECT_STREQ(b, "100.mp3");
  // Plain byte order is the book's order too (every number the same width).
  std::vector<std::string> names;
  for (int i = 0; i < 119; i++) {
    lv::chapterFile(i, 119, "x", a, sizeof(a));
    names.push_back(a);
  }
  for (size_t i = 1; i < names.size(); i++) EXPECT_LT(names[i - 1], names[i]);
  std::string longTitle(300, 'w');
  lv::chapterFile(4, 22, longTitle.c_str(), a, sizeof(a));
  EXPECT_LE(strlen(a), lv::kFileBytes);
  EXPECT_TRUE(strstr(a, ".mp3") == a + strlen(a) - 4);
}

TEST(LibriVoxCard, TheChapterListReadsBackWithItsAddresses) {
  lv::Book b;
  lv::Reader r(&b);
  ASSERT_TRUE(feedAll(r, readFixture("book-308.json")));
  const std::string text = lv::chapterList(b);
  audio::ListedBook listed;
  ASSERT_TRUE(audio::parseChapterList(text.c_str(), listed));
  EXPECT_EQ(listed.title, "The Red House Mystery");
  EXPECT_EQ(listed.author, "A. A. Milne");
  EXPECT_EQ(listed.narrator, "Kristin Hughes");
  EXPECT_EQ(listed.librivox, 308u);
  EXPECT_EQ(listed.cover, "https://archive.org/services/img/red_house_mystery_librivox");
  ASSERT_EQ(static_cast<int>(listed.chapters.size()), 22);
  EXPECT_EQ(listed.chapters[0].file, "01 - Mrs. Stevens is Frightened.mp3");
  EXPECT_EQ(listed.chapters[0].title, "Mrs. Stevens is Frightened");
  EXPECT_EQ(listed.chapters[0].lengthMs, b.chapter(0).seconds * 1000);
  EXPECT_EQ(listed.chapters[21].url, std::string(b.chapter(21).url));
  // A tab in a title does not split its line.
  lv::Book t;
  lv::Reader tr(&t);
  ASSERT_TRUE(feedAll(tr,
                      "{\"books\":[{\"id\":\"7\",\"title\":\"Tab\\there\",\"sections\":[{\"title\":\"A\\tB\","
                      "\"listen_url\":\"https://x/1.mp3\",\"playtime\":\"5\",\"readers\":[]}]}]}"));
  audio::ListedBook back;
  ASSERT_TRUE(audio::parseChapterList(lv::chapterList(t).c_str(), back));
  ASSERT_EQ(back.chapters.size(), 1u);
  EXPECT_EQ(back.chapters[0].title, "A B");
  EXPECT_EQ(back.chapters[0].url, "https://x/1.mp3");
  // A list from before 7a-17 still reads (no id, no addresses).
  audio::ListedBook old;
  ASSERT_TRUE(audio::parseChapterList("CrossFade book 1\ntitle\tX\nchapter\ta.mp3\t1000\tOne\n", old));
  EXPECT_EQ(old.librivox, 0u);
  EXPECT_EQ(old.chapters[0].url, "");
}

TEST(LibriVoxCard, AlreadyOnTheCard) {
  EXPECT_EQ(lv::ownedKey("The Red House Mystery", "A. A. Milne"), lv::ownedKey("Red House Mystery", "A A Milne"));
  EXPECT_EQ(lv::ownedKey("Alice\xE2\x80\x99s Adventures in Wonderland", "Lewis Carroll"),
            lv::ownedKey("Alice's Adventures in Wonderland", "Lewis Carroll"));
  EXPECT_NE(lv::ownedKey("Pride and Prejudice", "Jane Austen"),
            lv::ownedKey("Pride and Prejudice (version 2)", "Jane Austen"));
  EXPECT_NE(lv::ownedKey("Emma", "Jane Austen"), lv::ownedKey("Emma", "Someone Else"));
  EXPECT_EQ(lv::ownedKey("", "Jane Austen"), 0u);
}

// --- Built-in lists --------------------------------------------------------------------------------------------------

TEST(LibriVoxLists, GenresAndLanguages) {
  EXPECT_EQ(lv::genreCount(), 146);
  EXPECT_EQ(lv::topGenreCount(), 32);
  EXPECT_STREQ(lv::genreShown(lv::topGenre(0)), "Action & Adventure Fiction");
  EXPECT_STREQ(lv::genreShown(lv::topGenre(1)), "Asian Antiquity");
  for (int k = 1; k < lv::topGenreCount(); k++) {
    EXPECT_EQ(lv::genreParent(lv::topGenre(k)), -1);
    EXPECT_STRNE(lv::genreName(lv::topGenre(k)), "Erotica");
  }
  int crime = -1;
  int nonFiction = -1;
  for (int k = 0; k < lv::topGenreCount(); k++) {
    if (strcmp(lv::genreName(lv::topGenre(k)), "Crime & Mystery Fiction") == 0) crime = lv::topGenre(k);
    if (strcmp(lv::genreName(lv::topGenre(k)), "*Non-fiction") == 0) nonFiction = lv::topGenre(k);
  }
  ASSERT_GE(crime, 0);
  ASSERT_EQ(lv::familyCount(crime), 2);
  EXPECT_EQ(lv::familyMember(crime, 0), crime);
  EXPECT_STREQ(lv::genreName(lv::familyMember(crime, 1)), "Detective Fiction");
  ASSERT_GE(nonFiction, 0);
  EXPECT_STREQ(lv::genreShown(nonFiction), "Non-fiction");
  EXPECT_GT(lv::familyCount(nonFiction), 40);  // with the Bibles' versions under Bibles
  EXPECT_EQ(lv::languageCount(), 107);
  EXPECT_STREQ(lv::language(0), "English");
  EXPECT_STREQ(lv::language(4), "Spanish");
  EXPECT_STREQ(lv::language(5), "Acehnese");
  EXPECT_EQ(lv::languageIndex("French"), 1);
  EXPECT_EQ(lv::languageIndex("Klingon"), -1);
  EXPECT_STREQ(lv::languageForUi("FR"), "French");
  EXPECT_STREQ(lv::languageForUi("KK"), "English");
  EXPECT_STREQ(lv::languageForUi("P2"), "Portuguese");
}

// 7a-19: a list's rows carry their archive.org item (url_iarchive, asked for with extended=1): the rows' covers.
// The answer saved from librivox.org on 2026-12-15.
TEST(LibriVoxList, RowsCarryTheirArchiveItemForTheCover) {
  lv::BookList list;
  lv::Reader r(&list, "English");
  ASSERT_TRUE(feedAll(r, readFixture("title-red-house-items.json")));
  ASSERT_EQ(list.count(), 2);
  EXPECT_STREQ(list.at(0).item, "red_house_mystery_librivox");
  EXPECT_STREQ(list.at(1).item, "red_house_mystery_ver2_2109_librivox");
  char url[200];
  ASSERT_TRUE(lv::coverUrl(list.at(0).item, url, sizeof(url)));
  EXPECT_STREQ(url, "https://archive.org/services/img/red_house_mystery_librivox");
  // 7a-21: www.archive.org only redirects to archive.org: the address skips that hop (one secure connection less).
  char direct[200];
  ASSERT_TRUE(lv::directUrl("https://www.archive.org/download/red_house_mystery_librivox/redhouse_01_milne_64kb.mp3",
                            direct, sizeof(direct)));
  EXPECT_STREQ(direct, "https://archive.org/download/red_house_mystery_librivox/redhouse_01_milne_64kb.mp3");
  ASSERT_TRUE(lv::directUrl("http://www.archive.org/download/x/y.mp3", direct, sizeof(direct)));
  EXPECT_STREQ(direct, "https://archive.org/download/x/y.mp3");
  ASSERT_TRUE(lv::directUrl("https://archive.org/services/img/x", direct, sizeof(direct)));
  EXPECT_STREQ(direct, "https://archive.org/services/img/x");  // left as it is
  EXPECT_FALSE(lv::directUrl("https://www.archive.org/download/x/y.mp3", direct, 10));
  // An older answer without it: no item, no cover asked for.
  lv::BookList older;
  lv::Reader r2(&older, "English");
  ASSERT_TRUE(feedAll(r2, readFixture("title-pride.json")));
  EXPECT_STREQ(older.at(0).item, "");
}

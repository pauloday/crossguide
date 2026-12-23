# Offline wiki

Articles from the SD card, opened with the binoculars of the icon strip (E-Ink 4 Plus, `CROSSPOINT_WIKI`). The
archives are PocketWiki's (<https://github.com/mohitagw15856/PocketWiki>), unchanged.

- The binoculars open the article last read. A tap in the middle of it opens the menu: its sections, a bookmark tile
  that saves the article, and the icon strip, where they lead to the list of articles.
- Articles, Recent and Saved are the tabs at the bottom; the magnifier button searches titles, also by a later word
  ("newton" finds Isaac Newton).
- Tap an underlined word to follow it, and back to return to where you were. The page keys and a swipe turn
  pages. Font, size and margins are the reader's own settings.
- With more than one archive on the card, back from the article list shows them all.

## Putting articles on the card

Copy `.pwa` files to a `pocketwiki` folder at the top of the SD card. `test/wiki/fixtures/foundations-of-science.pwa`
is a sample of 50 articles. To make one, on a computer with Python 3:

    git clone https://github.com/mohitagw15856/PocketWiki
    cd PocketWiki/companion
    pip install .
    pocketwiki build -o space.pwa -n "Space" wikipedia titles.txt

`titles.txt` has one Wikipedia title on each line. Articles fetched this way are plain text without links.
`markdown <folder>` and `zim <file>` (Kiwix files, needs `pip install libzim`) keep the links. PocketWiki has no pictures.

### Import a Wikipedia page and its links

`tools/wiki/build_wikipedia_archive.py` downloads one article and every existing main-namespace article it links to,
then builds one linked `.pwa` archive. Its default start page is
[Outline of science](https://en.wikipedia.org/wiki/Outline_of_science), which has many sections and article links.
It follows one link hop, keeps headings, lists, emphasis and links between included articles, and adds a source and
license note to each article. Links to articles outside the archive become plain text.

From the Crossguide repository, with Python 3 and PocketWiki's companion installed:

    python3 -m pip install -e /path/to/PocketWiki/companion
    python3 tools/wiki/build_wikipedia_archive.py -o outline-of-science.pwa

Copy `outline-of-science.pwa` to the card's `pocketwiki` folder. The full default import fetches hundreds of pages;
requests are sequential and delayed by default. For a quick four-page test, add `--limit 4`. Pass another Wikipedia
article URL as the first argument, or use `--name`, `--delay` and `--timeout` to adjust the import.

Limits: the Articles tab lists the first 32,000 titles; search covers all of them, by a later word in the
first 2 MB of the title index. Characters the reader's font lacks show as boxes. A list
inside a list is not indented.

## Code

- `src/activities/wiki/WikiActivity`, `WikiArticleActivity` and `WikiIndexActivity` (an article's sections): the screens. `WikiPages` lays an article out
  with the book reader's own page builder, from the XHTML that `WikiHtml` writes.
- `PwaReader` reads the archive a block at a time; it checks every offset, so a damaged file shows an error.
- `WikiFold.h` and `WikiRenderStream.h` are PocketWiki's (MIT, commit bcaef5f1).
- `/.crosspoint/wiki/<archive>.txt` on the card holds what was read and saved.
- `test/wiki`: the tests, on PocketWiki's sample archive.

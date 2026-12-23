import io
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import build_wikipedia_archive as importer
from pocketwiki.archive import PwaReader
from pocketwiki.render import Link, TextRun


def page(page_id, title, html, links=None, requested_title=None):
    return importer.WikiPage(
        requested_title=requested_title or title,
        title=title,
        page_id=page_id,
        url=f"https://en.wikipedia.org/wiki/{title.replace(' ', '_')}",
        html=html,
        links=links or [],
        section_count=2,
    )


class FakeClient:
    def __init__(self, pages):
        self.pages = {}
        for item in pages:
            self.pages[importer.normalize_title(item.title)] = item
            self.pages[importer.normalize_title(item.requested_title)] = item
        self.requests = []

    def fetch(self, title):
        self.requests.append(title)
        key = importer.normalize_title(title)
        if key not in self.pages:
            raise RuntimeError(f"missing fake page: {title}")
        return self.pages[key]


class CollectorTests(unittest.TestCase):
    def test_collects_only_existing_main_namespace_links(self):
        root = page(
            1,
            "Start",
            "<p>Start</p>",
            [
                importer.WikiLink("Article A", 0, True),
                importer.WikiLink("Article A", 0, True),
                importer.WikiLink("Missing", 0, False),
                importer.WikiLink("Category:Things", 14, True),
                importer.WikiLink("Article B", 0, True),
            ],
        )
        article_a = page(2, "Article A", "<p>A</p>")
        article_b = page(3, "Article B", "<p>B</p>")
        client = FakeClient([root, article_a, article_b])

        collection = importer.collect_pages(client, "Start")

        self.assertEqual([item.page_id for item in collection.pages], [1, 2, 3])
        self.assertEqual(collection.linked_count, 2)
        self.assertEqual(collection.failures, [])
        self.assertFalse(collection.truncated)
        self.assertEqual(collection.aliases["Article A"], "p2")
        self.assertEqual(collection.aliases["Article B"], "p3")

    def test_limit_marks_the_collection_as_truncated(self):
        root = page(
            1,
            "Start",
            "<p>Start</p>",
            [importer.WikiLink("Article A", 0, True), importer.WikiLink("Article B", 0, True)],
        )
        client = FakeClient([root, page(2, "Article A", "<p>A</p>"), page(3, "Article B", "<p>B</p>")])

        collection = importer.collect_pages(client, "Start", limit=2)

        self.assertEqual([item.page_id for item in collection.pages], [1, 2])
        self.assertTrue(collection.truncated)
        self.assertEqual(client.requests, ["Start", "Article A"])

    def test_redirect_aliases_share_one_article(self):
        root = page(
            1,
            "Start",
            "<p>Start</p>",
            [importer.WikiLink("Alias", 0, True), importer.WikiLink("Canonical", 0, True)],
        )
        canonical = page(2, "Canonical", "<p>Canonical</p>", requested_title="Alias")
        client = FakeClient([root, canonical])

        collection = importer.collect_pages(client, "Start")

        self.assertEqual([item.page_id for item in collection.pages], [1, 2])
        self.assertEqual(collection.aliases["Alias"], "p2")
        self.assertEqual(collection.aliases["Canonical"], "p2")


class ConverterTests(unittest.TestCase):
    def test_preserves_content_spacing_lists_and_working_links(self):
        html = """
            <div class="shortdescription">Hidden description</div>
            <div class="mw-editsection">[edit]</div>
            <p>The <a href="/wiki/Linked_page">linked</a> page, <b>bold</b> and <i>italic</i>.</p>
            <div class="mw-heading mw-heading2"><h2>Section</h2></div>
            <ul><li>One<ul><li>Two <a href="/wiki/Missing">missing</a></li></ul></li></ul>
            <table><tr><td>Hidden table</td></tr></table>
            <p>Citation<sup class="reference">reference</sup>.</p>
            <p>Water H<sub>2</sub>O and E=mc<sup>2</sup>.</p>
        """
        aliases = {importer.normalize_title("Linked page"): "p2"}

        blocks = importer.convert_html(html, aliases)

        self.assertEqual(
            [block.kind for block in blocks],
            ["paragraph", "heading", "list_item", "list_item", "paragraph", "paragraph"],
        )
        paragraph = blocks[0]
        self.assertEqual("".join(node.text for node in paragraph.inlines), "The linked page, bold and italic.")
        link = next(node for node in paragraph.inlines if isinstance(node, Link))
        self.assertEqual((link.target_slug, link.text), ("p2", "linked"))
        self.assertTrue(any(isinstance(node, TextRun) and node.bold and node.text == "bold" for node in paragraph.inlines))
        self.assertTrue(any(isinstance(node, TextRun) and node.italic and node.text == "italic" for node in paragraph.inlines))
        self.assertEqual(blocks[1].level, 2)
        self.assertEqual([blocks[2].depth, blocks[3].depth], [0, 1])
        self.assertIn("missing", "".join(node.text for node in blocks[3].inlines))
        self.assertFalse(any(isinstance(node, Link) and node.text == "missing" for node in blocks[3].inlines))
        self.assertEqual("".join(node.text for node in blocks[4].inlines), "Citation.")
        self.assertEqual("".join(node.text for node in blocks[5].inlines), "Water H2O and E=mc2.")
        all_text = " ".join(node.text for block in blocks for node in block.inlines)
        self.assertNotIn("Hidden", all_text)
        self.assertNotIn("edit", all_text)
        self.assertNotIn("reference", all_text)

    def test_math_uses_its_text_alternative(self):
        blocks = importer.convert_html(
            '<p>Formula <math alttext="x squared"><mrow><mi>x</mi></mrow></math>.</p>',
            {},
        )

        self.assertEqual("".join(node.text for node in blocks[0].inlines), "Formula x squared.")

    def test_external_and_non_article_links_become_plain_text(self):
        html = """
            <p><a href="https://example.com">External</a>
            <a href="/wiki/Category:Things">Category</a>
            <a href="/wiki/Absent#Section">Absent</a></p>
        """

        blocks = importer.convert_html(html, {})

        self.assertEqual(len(blocks), 1)
        self.assertFalse(any(isinstance(node, Link) for node in blocks[0].inlines))
        self.assertEqual("".join(node.text for node in blocks[0].inlines), "External Category Absent")


class ArchiveTests(unittest.TestCase):
    def test_archive_contains_titles_source_notes_and_resolved_links(self):
        root = page(1, "Start", '<p>Read <a href="/wiki/Linked_page">the linked page</a>.</p>')
        linked = page(2, "Linked page", "<h2>Details</h2><p>Linked body.</p>")
        aliases = {"Start": "p1", "Linked page": "p2"}

        result = importer.build_pwa([root, linked], aliases, "Test wiki")
        reader = PwaReader(io.BytesIO(result.data))

        titles = {title: article_id for article_id, title in reader.titles()}
        self.assertEqual(set(titles), {"Start", "Linked page"})
        tokens = reader.iter_tokens(titles["Start"])
        links = [payload for name, payload in tokens if name == "LINK"]
        self.assertEqual(links, [{"target": titles["Linked page"], "text": "the linked page"}])
        text = " ".join(
            payload["text"]
            for name, payload in reader.iter_tokens(titles["Start"])
            if name == "TEXT"
        )
        self.assertIn("Wikipedia contributors", text)
        self.assertIn("Creative Commons Attribution-ShareAlike", text)
        self.assertIn(root.url, text)
        self.assertEqual(reader.header.collection_name, "Test wiki")


class UrlTests(unittest.TestCase):
    def test_reads_titles_from_wikipedia_urls(self):
        self.assertEqual(
            importer.title_from_url("https://en.wikipedia.org/wiki/Outline_of_science#History"),
            "Outline of science",
        )
        self.assertEqual(importer.normalize_title("isaac_newton"), "Isaac newton")

    def test_rejects_non_wikipedia_urls(self):
        with self.assertRaises(ValueError):
            importer.title_from_url("https://example.com/wiki/Outline_of_science")
        with self.assertRaises(ValueError):
            importer.title_from_url("https://en.wikipedia.org/w/index.php?title=Science")


if __name__ == "__main__":
    unittest.main()

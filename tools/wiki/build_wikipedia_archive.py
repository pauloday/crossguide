#!/usr/bin/env python3
"""Build a linked PocketWiki archive from a Wikipedia article and its article links.

Install PocketWiki's companion, then run from the Crossguide repository:
    python3 -m pip install -e /path/to/PocketWiki/companion
    python3 tools/wiki/build_wikipedia_archive.py -o outline-of-science.pwa

Copy the resulting .pwa file to the SD card's pocketwiki folder. The default
start page is https://en.wikipedia.org/wiki/Outline_of_science. Only one link
hop is followed. Use --limit N to fetch just N pages, including the start page.
"""

import argparse
import json
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from dataclasses import dataclass, field
from html.parser import HTMLParser
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence

try:
    from pocketwiki.archive import ArticleInput, build_archive
    from pocketwiki.render import Block, Link, TextRun
except ImportError as exc:
    raise SystemExit(
        "PocketWiki's companion is required. Install it with: "
        "python3 -m pip install -e /path/to/PocketWiki/companion"
    ) from exc

DEFAULT_URL = "https://en.wikipedia.org/wiki/Outline_of_science"
USER_AGENT = "CrossguideWikiImporter/1.0 (https://github.com/pauloday/crossguide)"
SKIP_TAGS = {
    "audio",
    "canvas",
    "figure",
    "figcaption",
    "iframe",
    "math",
    "script",
    "select",
    "style",
    "svg",
    "table",
    "textarea",
    "video",
}
SKIP_CLASSES = {
    "catlinks",
    "gallery",
    "infobox",
    "metadata",
    "mw-editsection",
    "navbox",
    "noprint",
    "shortdescription",
    "sidebar",
    "thumb",
    "toc",
    "vertical-navbox",
}
VOID_TAGS = {
    "area",
    "base",
    "br",
    "col",
    "embed",
    "hr",
    "img",
    "input",
    "link",
    "meta",
    "param",
    "source",
    "track",
    "wbr",
}
HEADING_TAGS = {f"h{level}" for level in range(1, 7)}
PARAGRAPH_TAGS = {"blockquote", "p", "pre"}
CONTAINER_TAGS = {"article", "div", "section"}


def normalize_title(title: str) -> str:
    title = " ".join(urllib.parse.unquote(title).replace("_", " ").split())
    return title[:1].upper() + title[1:] if title else ""


def title_from_url(url: str) -> str:
    parts = urllib.parse.urlsplit(url)
    host = parts.hostname or ""
    if parts.scheme != "https" or not (host == "wikipedia.org" or host.endswith(".wikipedia.org")):
        raise ValueError("the start URL must be an HTTPS Wikipedia article URL")
    if not parts.path.startswith("/wiki/"):
        raise ValueError("the start URL must contain /wiki/<article title>")
    title = normalize_title(parts.path[len("/wiki/"):])
    if not title:
        raise ValueError("the start URL has no article title")
    return title


@dataclass(frozen=True)
class WikiLink:
    title: str
    namespace: int
    exists: bool


@dataclass
class WikiPage:
    requested_title: str
    title: str
    page_id: int
    url: str
    html: str
    links: List[WikiLink] = field(default_factory=list)
    section_count: int = 0

    @property
    def slug(self) -> str:
        return f"p{self.page_id}"


@dataclass
class Collection:
    pages: List[WikiPage]
    aliases: Dict[str, str]
    failures: List[str]
    linked_count: int
    truncated: bool

    @property
    def root(self) -> WikiPage:
        return self.pages[0]


class WikipediaClient:
    def __init__(self, article_url: str, timeout: float = 30.0, delay: float = 0.1):
        parts = urllib.parse.urlsplit(article_url)
        title_from_url(article_url)
        self.web_base = urllib.parse.urlunsplit((parts.scheme, parts.netloc, "", "", ""))
        self.api_url = self.web_base + "/w/api.php"
        self.timeout = timeout
        self.delay = delay
        self.request_count = 0

    def page_url(self, title: str) -> str:
        encoded = urllib.parse.quote(title.replace(" ", "_"), safe="():!$,;'*-._~")
        return f"{self.web_base}/wiki/{encoded}"

    def fetch(self, title: str) -> WikiPage:
        if self.delay and self.request_count:
            time.sleep(self.delay)
        self.request_count += 1
        params = urllib.parse.urlencode(
            {
                "action": "parse",
                "page": title,
                "prop": "text|links|sections",
                "format": "json",
                "formatversion": "2",
                "redirects": "1",
                "disableeditsection": "1",
                "disabletoc": "1",
            }
        )
        request = urllib.request.Request(
            self.api_url + "?" + params,
            headers={"User-Agent": USER_AGENT, "Accept": "application/json"},
        )
        try:
            with urllib.request.urlopen(request, timeout=self.timeout) as response:
                payload = json.load(response)
        except urllib.error.HTTPError as exc:
            raise RuntimeError(f"{title}: Wikipedia returned HTTP {exc.code}") from exc
        except urllib.error.URLError as exc:
            raise RuntimeError(f"{title}: {exc.reason}") from exc
        except (ValueError, OSError) as exc:
            raise RuntimeError(f"{title}: could not read Wikipedia's response: {exc}") from exc
        if payload.get("error"):
            error = payload["error"]
            raise RuntimeError(f"{title}: {error.get('info', error.get('code', 'Wikipedia API error'))}")
        parsed = payload.get("parse")
        if not parsed:
            raise RuntimeError(f"{title}: Wikipedia returned no article")
        html = parsed.get("text", "")
        if isinstance(html, dict):
            html = html.get("*", "")
        links = [
            WikiLink(
                title=item.get("title", ""),
                namespace=int(item.get("ns", 0)),
                exists=bool(item.get("exists", False)),
            )
            for item in parsed.get("links", [])
            if item.get("title")
        ]
        page_title = parsed.get("title") or title
        page_id = int(parsed.get("pageid", 0))
        if not page_id:
            raise RuntimeError(f"{title}: Wikipedia returned no page id")
        return WikiPage(
            requested_title=title,
            title=page_title,
            page_id=page_id,
            url=self.page_url(page_title),
            html=html,
            links=links,
            section_count=len(parsed.get("sections", [])),
        )


def collect_pages(
    client: WikipediaClient,
    start_title: str,
    limit: Optional[int] = None,
    progress: Optional[Callable[[int, int], None]] = None,
) -> Collection:
    root = client.fetch(start_title)
    pages: List[WikiPage] = []
    aliases: Dict[str, str] = {}
    seen_page_ids = set()

    def register(requested_title: str, page: WikiPage) -> None:
        aliases[normalize_title(requested_title)] = page.slug
        aliases[normalize_title(page.title)] = page.slug
        if page.page_id not in seen_page_ids:
            seen_page_ids.add(page.page_id)
            pages.append(page)

    register(start_title, root)
    candidates: List[str] = []
    queued = set()
    for link in root.links:
        key = normalize_title(link.title)
        if link.namespace != 0 or not link.exists or not key or key in aliases or key in queued:
            continue
        queued.add(key)
        candidates.append(link.title)

    total = len(candidates) + 1
    if limit is not None:
        total = min(total, limit)
    if progress:
        progress(1, total)
    failures: List[str] = []
    truncated = False
    fetched = 1
    for title in candidates:
        if limit is not None and fetched >= limit:
            truncated = True
            break
        fetched += 1
        try:
            page = client.fetch(title)
        except (RuntimeError, OSError, ValueError) as exc:
            failures.append(str(exc))
        else:
            register(title, page)
        if progress:
            progress(fetched, total)
    return Collection(
        pages=pages,
        aliases=aliases,
        failures=failures,
        linked_count=len(candidates),
        truncated=truncated,
    )


def resolve_href(href: str, aliases: Dict[str, str]) -> Optional[str]:
    parts = urllib.parse.urlsplit(href)
    if parts.scheme or parts.netloc or not parts.path.startswith("/wiki/"):
        return None
    title = normalize_title(parts.path[len("/wiki/"):])
    return aliases.get(title)


def node_text(node) -> str:
    return node.text


def clean_inlines(inlines: List[object]) -> List[object]:
    cleaned: List[object] = []
    for node in inlines:
        text = node.text
        if isinstance(node, Link):
            text = text.strip()
        if not text:
            continue
        if cleaned and node_text(cleaned[-1]).endswith((" ", "\n", "\t")) and text.startswith((" ", "\n", "\t")):
            text = text.lstrip()
        if isinstance(node, TextRun):
            previous = cleaned[-1] if cleaned else None
            if (
                isinstance(previous, TextRun)
                and previous.bold == node.bold
                and previous.italic == node.italic
            ):
                previous.text += text
                continue
            cleaned.append(TextRun(text, bold=node.bold, italic=node.italic))
        else:
            cleaned.append(Link(node.target_slug, text))
    if cleaned and isinstance(cleaned[0], TextRun):
        cleaned[0].text = cleaned[0].text.lstrip()
    if cleaned and isinstance(cleaned[-1], TextRun):
        cleaned[-1].text = cleaned[-1].text.rstrip()
    return [node for node in cleaned if node.text]


class WikipediaConverter(HTMLParser):
    def __init__(self, aliases: Dict[str, str]):
        super().__init__(convert_charrefs=True)
        self.aliases = aliases
        self.blocks: List[Block] = []
        self.current: Optional[Block] = None
        self.list_stack: List[bool] = []
        self.bold = 0
        self.italic = 0
        self.skip_depth = 0
        self.link_href: Optional[str] = None
        self.link_parts: List[str] = []
        self.link_bold = False
        self.link_italic = False

    def open_block(self, kind: str, level: int = 0, depth: int = 0, ordered: bool = False) -> None:
        self.flush_block()
        self.current = Block(kind=kind, level=level, depth=depth, ordered=ordered)

    def ensure_paragraph(self) -> None:
        if self.current is not None and self.current.kind != "rule":
            return
        self.flush_block()
        self.current = Block(kind="paragraph")

    def flush_block(self) -> None:
        if self.link_href is not None:
            self.finish_link()
        if self.current is None:
            return
        self.current.inlines = clean_inlines(self.current.inlines)
        if self.current.kind == "rule" or any(node.text.strip() for node in self.current.inlines):
            self.blocks.append(self.current)
        self.current = None

    def append_text(self, text: str) -> None:
        if self.skip_depth or not text:
            return
        text = re.sub(r"\s+", " ", text)
        if not text:
            return
        if self.link_href is not None:
            self.link_parts.append(text)
            return
        self.ensure_paragraph()
        bold = self.bold > 0
        italic = self.italic > 0
        if self.current.inlines:
            previous = self.current.inlines[-1]
            if isinstance(previous, TextRun) and previous.bold == bold and previous.italic == italic:
                previous.text += text
                return
        self.current.inlines.append(TextRun(text, bold=bold, italic=italic))

    def start_link(self, href: str) -> None:
        if self.link_href is not None:
            self.finish_link()
        self.ensure_paragraph()
        self.link_href = href
        self.link_parts = []
        self.link_bold = self.bold > 0
        self.link_italic = self.italic > 0

    def finish_link(self) -> None:
        href = self.link_href or ""
        label = "".join(self.link_parts).strip()
        bold = self.link_bold
        italic = self.link_italic
        self.link_href = None
        self.link_parts = []
        if not label:
            return
        self.ensure_paragraph()
        slug = resolve_href(href, self.aliases)
        if slug:
            self.current.inlines.append(Link(slug, label))
        else:
            self.current.inlines.append(TextRun(label, bold=bold, italic=italic))

    def handle_starttag(self, tag: str, attrs) -> None:
        tag = tag.lower()
        if self.skip_depth:
            if tag not in VOID_TAGS:
                self.skip_depth += 1
            return
        attributes = dict(attrs)
        classes = set(attributes.get("class", "").split())
        style = attributes.get("style", "").replace(" ", "").lower()
        if tag == "math" and attributes.get("alttext"):
            self.append_text(attributes["alttext"])
        if (
            tag in SKIP_TAGS
            or classes.intersection(SKIP_CLASSES)
            or (tag == "sup" and classes.intersection({"reference", "mw-ref"}))
            or (tag == "sup" and attributes.get("id", "").startswith("cite_"))
            or "display:none" in style
            or "visibility:hidden" in style
        ):
            if tag not in VOID_TAGS:
                self.skip_depth = 1
            return
        if tag in VOID_TAGS:
            if tag == "br":
                self.append_text(" ")
            elif tag == "hr":
                self.flush_block()
                self.blocks.append(Block(kind="rule"))
            return
        if tag in {"b", "strong"}:
            self.bold += 1
        elif tag in {"i", "em"}:
            self.italic += 1
        elif tag in PARAGRAPH_TAGS:
            self.open_block("paragraph")
        elif tag in CONTAINER_TAGS:
            self.flush_block()
        elif tag in HEADING_TAGS:
            self.open_block("heading", level=min(int(tag[1]), 3))
        elif tag in {"ul", "ol", "dl"}:
            self.flush_block()
            self.list_stack.append(tag == "ol")
        elif tag in {"li", "dt", "dd"}:
            depth = max(0, len(self.list_stack) - 1)
            ordered = self.list_stack[-1] if self.list_stack else False
            self.open_block("list_item", depth=min(depth, 3), ordered=ordered)
        elif tag == "a":
            self.start_link(attributes.get("href", ""))

    def handle_endtag(self, tag: str) -> None:
        tag = tag.lower()
        if self.skip_depth:
            if tag not in VOID_TAGS:
                self.skip_depth -= 1
            return
        if tag in VOID_TAGS:
            return
        if tag in {"b", "strong"}:
            self.bold = max(0, self.bold - 1)
        elif tag in {"i", "em"}:
            self.italic = max(0, self.italic - 1)
        elif tag == "a":
            self.finish_link()
        elif tag in PARAGRAPH_TAGS or tag in CONTAINER_TAGS or tag in HEADING_TAGS:
            self.flush_block()
        elif tag in {"ul", "ol", "dl"}:
            self.flush_block()
            if self.list_stack:
                self.list_stack.pop()
        elif tag in {"li", "dt", "dd"}:
            self.flush_block()

    def handle_data(self, data: str) -> None:
        self.append_text(data)

    def finish(self) -> List[Block]:
        self.flush_block()
        return self.blocks


def convert_html(html: str, aliases: Dict[str, str]) -> List[Block]:
    converter = WikipediaConverter(aliases)
    converter.feed(html)
    converter.close()
    return converter.finish()


def build_pwa(pages: List[WikiPage], aliases: Dict[str, str], collection_name: str):
    articles = []
    for page in pages:
        blocks = convert_html(page.html, aliases)
        source = (
            f'Source: Wikipedia contributors, "{page.title}", {page.url}. '
            "Text: Creative Commons Attribution-ShareAlike license; additional terms may apply."
        )
        blocks.append(Block(kind="paragraph", inlines=[TextRun(source)]))
        articles.append(ArticleInput(slug=page.slug, title=page.title, blocks=blocks))
    safe_name = collection_name.encode("utf-8")[:24].decode("utf-8", "ignore")
    return build_archive(articles, collection_name=safe_name)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("url", nargs="?", default=DEFAULT_URL, help="Wikipedia article URL")
    parser.add_argument("-o", "--output", type=Path, default=Path("outline-of-science.pwa"))
    parser.add_argument("-n", "--name", help="collection name shown on the reader")
    parser.add_argument("--limit", type=int, help="maximum pages to fetch, including the start page")
    parser.add_argument("--delay", type=float, default=0.1, help="seconds between requests")
    parser.add_argument("--timeout", type=float, default=30.0, help="request timeout in seconds")
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.limit is not None and args.limit < 1:
        parser.error("--limit must be at least 1")
    if args.delay < 0 or args.timeout <= 0:
        parser.error("--delay must be non-negative and --timeout must be positive")
    def show_progress(fetched: int, total: int) -> None:
        if fetched == 1 or fetched == total or fetched % 25 == 0:
            print(f"Fetched {fetched}/{total} pages", flush=True)

    try:
        start_title = title_from_url(args.url)
        client = WikipediaClient(args.url, timeout=args.timeout, delay=args.delay)
        collection = collect_pages(client, start_title, limit=args.limit, progress=show_progress)
    except (RuntimeError, OSError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    root = collection.root
    print(f"Start page: {root.title} ({root.section_count} sections, {len(root.links)} total links)")
    print(f"Linked articles selected: {collection.linked_count}")
    for failure in collection.failures:
        print(f"warning: {failure}", file=sys.stderr)
    if collection.truncated:
        print(f"warning: --limit {args.limit} stopped the import before all linked pages were fetched", file=sys.stderr)

    name = args.name or root.title
    try:
        result = build_pwa(collection.pages, collection.aliases, name)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(result.data)
    except (OSError, ValueError) as exc:
        print(f"error: could not build {args.output}: {exc}", file=sys.stderr)
        return 1

    print(f"Built {args.output}")
    print(f"  Articles:     {result.article_count}")
    print(f"  Archive size: {len(result.data):,} bytes")
    print(f"  Title index:  {result.index_bytes:,} of {result.index_budget:,} bytes")
    if result.over_budget:
        print("warning: the title index exceeds PocketWiki's safe on-device budget", file=sys.stderr)
    print(f"Copy {args.output} to the SD card's pocketwiki folder.")
    return 1 if collection.failures else 0


if __name__ == "__main__":
    sys.exit(main())

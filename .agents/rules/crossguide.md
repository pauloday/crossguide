## Working on Crossguide

Crossguide is a fork of CrossPoint Reader with a user interface designed from
scratch. CrossPoint reads books and drives the hardware; Crossguide replaces what
people see and touch. It is made for the Metalio E-Ink 4 Plus, the
only device this repository builds for.

This file is for any agent working on Crossguide or on a fork of it. Where it
conflicts with the CrossPoint guidance in the root `AGENTS.md`, this file wins.

### Who it is for

People who want a calm, focused reading device with some smartphone-esque features but not the UI or distractions. Something akin to hitchhikers guide to the galaxy from the titular book.

### Design philosophy

Most e-reader software copies older e-reader software. Crossguide questions each
convention instead. The rule behind every choice: **if a screen, setting or
control does not help someone read, it should not be there.**

- **No home screen.** The device opens on what you last read or viewed. The way
  to other parts is the icon strip, in the menu over a book, map or wiki article.
- **Made for touch.** Every tappable control is at least 40 design px tall
  (`KaftMetrics::MIN_TOUCH_HEIGHT`). Sheets close with a tap outside, Back, or
  a swipe down; there is no Cancel row. The selection cursor stays hidden
  until a button is pressed.
- **Sheets turn pages, full screens scroll.** A sheet that covers only part of
  the screen turns pages instead of scrolling. A reader menu sheet is at most 60% of the screen
  height in portrait and 80% in landscape; rows that don't fit go to the next
  page with the pager (the bottom row in portrait, the right of the title row
  in landscape), spread evenly over the fewest pages. A list that
  fills the screen from top to bottom (chapters, the Unread and Finished
  shelves) scrolls instead, with no pager. A scroll step is one fast refresh,
  never a full one.
- **The book stays visible.** Reader settings sit over the book, and the book
  updates live as a setting changes, so the reader sees the result, not a
  preview.
- **Preview only where it helps.** A reader menu sheet whose changes you need to
  see on the page (the Font, Spacing & layout and Advanced settings sheets, and
  the pickers that change how the page looks) shows the live, undimmed book with
  no header. Every other sheet (the main menu, navigation, actions, page
  turning, dictionary) shows the status row, the menu header and the dimmed
  book.
- **Real type.** Text uses TrueType: the built-in Allo typeface or any `.ttf`
  or `.otf` on the memory card, including variable fonts. Do not add bitmap
  fonts or `.cpfont` paths for Crossguide features.
- **Grays, not dither.** The panel has 16 gray levels. Icons, covers and text
  edges use flat gray tones, never dither patterns.
- **Sentence case everywhere.** UI strings, titles, buttons and docs:
  "Check for updates", not "Check for Updates".
- **Fewer settings.** Prefer one good default over a new option. Adding a
  setting needs a reason a reader would give, not a reason a developer would.
  Reading options live in the reader menu and the control panel, not in
  Settings. Do not add them back there.

### Waiting states

Every visible "please wait" costs a refresh. Crossguide has no "Loading" box; use
the status line (`src/components/StatusLine.h`), described in
`THEME-NOTES.md` ("Status line") and `docs/proposals/waiting-states.md`.

- Show nothing for waits under 1 second, unless the work is known to be long.
- One fixed spot: the centre of the header status row on main UI screens (in
  place of the clock), the top margin above the first text line in the reader.
  Never a box over the content.
- Counts when the length is known ("Making covers · 3 of 10").
- Instant actions confirm on the thing itself (the bookmark corner, the row),
  with no message.
- Copy talks about the reader's own things ("Finding your books", "Preparing
  this chapter"), never "Loading" or "Indexing". Sentence case, short (about 20
  characters), no ellipsis, no full stop.
- Draw a message into the frame that is being drawn anyway (`statusline::set`);
  paint it on its own (`statusline::show`) only for work that blocks.
- Show a full screen only when the person must act (choose, type) or on errors.
- Do not add `drawPopup` calls for Crossguide.

### Design changes

When a design detail cannot work on the hardware (for example a gray reads
too light on the glass), say so, propose the smallest change, and record the
reason next to the code or in `THEME-NOTES.md`.

### Hardware realities

- A full e-ink refresh takes about a second. Every extra refresh is visible
  and costs battery. Draw each change once; do not clear and redraw, and do
  not refresh for state the reader cannot see.
- Crossguide targets the Metalio E-Ink 4 Plus (ESP32-S31, touch, 16 grays,
  PSRAM). Features may assume these.
- Internal RAM is still small even with PSRAM. Put large buffers (fonts,
  covers, caches) in PSRAM and budget internal heap separately; see
  [hardware-resources.md](hardware-resources.md).
- Flash is about 97% full. New assets and fonts must earn their bytes.

### Code map

[THEME-NOTES.md](../../THEME-NOTES.md) is the detailed map of every Crossguide
change. Read the entry for the area you are changing. In short:

- Theme: `src/components/themes/kaft/`. `KaftTheme.h` holds the design numbers
  (`KaftMetrics`); the other files draw one part each (header, list, library,
  keyboard, option picker, reader menu, frontlight panel, status bar).
- Crossguide draws through hooks on `BaseTheme` (`hasRowList`, `hasOptionPicker`,
  `hasKeyboard`, ...). Activities keep input, state and hit rects; the theme
  only draws. Follow this split for new screens.
- Icons and screen art: export from Figma into `assets/kaft/`, then run
  `python3 scripts/make_screen_art.py` to regenerate the icon headers. Do not
  hand-edit the generated headers.
- Strings: every user-facing string uses `tr(STR_*)`. Add keys to
  `lib/I18n/translations/english.yaml` and regenerate; see the
  [translation workflow](generated-files-cache.md#translation-workflow).
- Fonts: `src/SdCardFontSystem.cpp` loads Allo and card fonts through
  FreeType (`lib/EpdFont/TtfEpdFont.cpp`).
- FreeInk SDK: `freeink-sdk/` is a copy of a fork of the SDK with this project's
  changes in it. The same changes are in `patches/freeink-sdk.patch`; write it
  again after changing SDK code (`docs/submodules.md`).
- Press feedback: `src/components/InputFeedback.h` paints the control under the
  finger gray. Controls outside FreeInkUI register their rect with
  `inputfeedback::target` when they are drawn; see `docs/ui-feedback.md`.
- Version: `[project] version` in `platformio.ini`.

### How to verify

- Build: `pio run -e metalio_eink4_plus` (needs PlatformIO 6.2+ on Python
  3.13).
- Preview without the device: the Android app in `android/` (layout and gray
  frames, not refresh speed or touch feel).
- Host tests: `cmake -S test -B build/test -G Ninja && cmake --build build/test
  && ctest --test-dir build/test`.
- Flash a connected device: `pio run -e metalio_eink4_plus -t upload`. Only
  flash when the human asks you to.
- Hardware testing is the human's job. A build that compiles is not a
  finished change. Tell the human what to check on the device.
- Firmware changes still go through the
  [firmware handoff](../skills/firmware-handoff/SKILL.md).

### Taking changes from CrossPoint

The repository no longer merges with CrossPoint: other boards and the original
tree are gone. Carry a useful CrossPoint change over by hand. Fixes that help
every CrossPoint user belong upstream; mention them to the human.

### Keep the docs current

- `README.md` is the public front page. Update it in the same change when the
  design choices, supported devices, install steps, versions or build steps
  change.
- `THEME-NOTES.md` records how each Crossguide change works and where it lives. Add
  or update its entry with every Crossguide change.
- Write in plain English for non-native readers. No marketing.

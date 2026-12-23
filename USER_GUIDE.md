# Crossguide guide

Crossguide is reading software for the Metalio E-Ink 4 Plus. This guide covers the
basics. To install or update Crossguide, see the [README](README.md#install).

## Your library

The device opens on your library. It has three parts, chosen at the bottom of
the screen:

- **Reading** shows the books you are reading, the most recent in front. Tap
  the cover to open it. Tap left or right of the cover to see the others.
- **Unread** lists the books you have not started.
- **Finished** lists the books you have read.

Unread and Finished show covers as a list or a grid: Tools > Library.

Press and hold a book to mark it as finished or unread, see its details or
remove it from the device.

## The icons at the top

The icons at the top go to Tools (the wrench, or the battery), your files, the recorder, the map,
the wiki, audio and your books. A book, a map or a wiki article shows them in its
menu, and every other screen shows them at the top.

The black button at the lower right does the main thing on that screen: + adds
books, sound or files, or starts a recording, and the magnifier searches the wiki.

## Adding books

Copy `.epub` files to the memory card with a computer, or tap + to send
them over Wi-Fi from a browser, from Calibre, or from an OPDS catalog. New
books show up under Unread.

## Typing

Two keys sit under the keyboard:

- **The microphone** types what you say. Tap it, speak, and tap it again. The
  reader writes the words out itself, which takes a moment, and puts them at
  the cursor. It knows English only and adds no punctuation. It needs the
  `speech` folder on the memory card.
- **The screen** turns the keyboard sideways, for wider keys. Tap it again to
  turn it back.

## Reading

Tap the edges of the page to turn pages, or use the buttons. Swipe to turn
pages too.

You choose which part of the screen turns forward, turns back or opens the
menu: reader menu > Advanced > Page turning > Tap targets. There are
four layouts: Columns, Rows, Menu on top and Menu in the middle.

The bar at the bottom shows how far you are in the book. Its small marks are
the chapter breaks.

## The reader menu

Open the menu to change how the book looks or to move around in it. The quick
settings are at its top: the light, Wi-Fi, inverted colors and Bluetooth. Settings
that change the page, like the font, text size or margins, open over the book,
so you see the result as you change it.

- **Font** has the typeface, size, weight, smooth text edges and focus reading.
- **Layout** has line height, spacing, indents, alignment and
  margins.
- **Navigation** has the chapters and Go to %.
- **Advanced** has the status bar, pictures, the dictionary and page
  turning.
- **Bookmark** marks the page. It is black while the page has a bookmark.

## Wiki

The foot of the page shows the article's title, the page and how far you are. The
menu has three buttons. **Home** goes to the list of articles. **Index** lists the
sections, with an arrow beside the one you are reading; tap one to go there. **Bookmark**
saves the article. To go back to the article you came from, swipe in from the left
edge.

## Fonts

Crossguide uses the Allo typeface. To read in another font, copy `.ttf` or `.otf`
files to a `fonts` folder on the memory card. Variable fonts work too. See
[SD card fonts](docs/sd-card-fonts.md).

## Sound and recorder

The speaker icon opens music, audiobooks and podcasts. Sound comes from the reader's own speaker.
To use headphones, open the audio settings and change **Play on**. Bluetooth plays on the speaker until you have
connected headphones once.

To record a note, tap the microphone at the top, then +, and speak. Tap the button again to stop. The reader then writes the words out,
which takes a while and waits while sound plays. Open a note to read it, and tap **Original recording** at the bottom to
hear it. The recording plays on the speaker unless headphones are connected. Hold a note to write it out again or delete
it.

## Light

Brightness and warmth are in the quick settings: open Tools or the menu over a book, or
swipe down from the top edge of any screen. Auto warmth
makes the light warmer in the evening on a schedule you set: Tools >
Display > Auto warmth. It needs the clock, which is set when the device
connects to Wi-Fi.

## Wi-Fi and Bluetooth

The quick settings show a black tile for each that is on. The reader turns Wi-Fi
on by itself when something needs it. The tile turns it on to stay on, with the
network you used last, until you turn it off, leave a screen that used it, or the
reader sleeps. Wi-Fi uses more battery while it is on.

## Sleep

The device sleeps after a while without use, or when you press the power
button. The page you were on stays on the screen, under a black line with its title and
"Off". To show the cover of your book or your own picture instead, go
to Tools > Display > Sleep screen.

On the E-Ink 4 Plus, hold the power button to start the device again. While it
starts, the line says "Loading". If sound is playing, only the screen sleeps and the
line says "Asleep".

The reader then opens on the screen you left, with the menu, list or keyboard that
was open and the text you had typed. Paused audio stays paused at its place. Work over
Wi-Fi, a running recording, the radio and results from the internet are not kept: you
see the screen under them. After a firmware update the reader starts as usual.

## Tools

The settings:

- **System**: language, keyboards, clock, updates, plugins and about.
- **Display**: auto warmth, interface font and text size, sleep,
  screen refresh and screen offset. Use Screen offset when the screen is not
  centered in its case: move each edge until it lines up.
- **Controls**: what each button does, including the power button, and
  vibration (for touches, and separately for typing on the screen keyboard:
  Haptic feedback > Vibrate on type). "Book / turn page" turns the page while you read and opens your
  book from any other screen.
- **Library**: book details and refreshing the library.
- **Network**: Wi-Fi, Bluetooth page turners, reading sync and OPDS catalogs. Only 2.4 GHz Wi-Fi networks work, and Bluetooth is off while
  Wi-Fi is on.

## Updates

Tools > System > Check for updates looks for a new Crossguide release over Wi-Fi.

## When something goes wrong

After a crash, Crossguide saves a report called `crash_report.txt` to the memory
card.
If the device keeps restarting, install Crossguide again from a computer, as in the
[README](README.md#install). Your books stay on the card.

More help is in [troubleshooting](docs/troubleshooting.md). Crossguide is an early,
personal project: report problems on
[GitHub](https://github.com/pauloday/crossguide/issues), with the crash
report if there is one.

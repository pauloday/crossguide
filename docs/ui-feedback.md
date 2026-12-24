# UI feedback: how it works and what is left

The only target is the Metalio E-Ink 4 Plus (ESP32-S31), environment `metalio_eink4_plus`. The code below has not been
tried on a device yet.

## What is implemented

### Standalone project

- `platformio.ini` configures only `metalio_eink4_plus`; desktop, simulator, Android, and other board targets are not part of this project.
- Project identity and update settings are local. An empty `release_url` disables update checks before Wi-Fi setup or parser allocation.
- Build products stay in this directory's `.pio/` and `.cache/` directories.
- Required application, SDK, EPDiy, and Lucide sources are included with attribution and revision pins. See [Vendored module pins](submodules.md) and [Attribution](../ATTRIBUTION.md).

### Interaction feedback

- A control turns gray (level 5) in its exact touch area when the finger lands, in one quick frame, before its action
  runs. Darker text and icons stay as they are. `inputfeedback::show()` in `src/components/InputFeedback.cpp` does it.
- FreeInkUI controls get this from `UiAppHost`. Everything else registers its rect with `inputfeedback::target()` while
  it draws: the icon strip, header buttons, segments and breadcrumbs, the library, wide list buttons, the keyboard's
  header keys, quick settings, floating buttons, and the audio, note, tap target and screen offset screens. Letter keys
  keep their own faster path. Tracks that follow the finger (scrubbing, sliders, maps) are left out.
- Controls have a thin gray border (level 8) at rest.
- A quick frame could draw only black and white, so a gray press on white paper did not show on the panel.
  `EpdiyDriver.cpp` now draws the press gray in it as well, with the pushes of the panel's calibration table. In night
  mode it does the same from black.
- A map drag draws a circle where the finger landed and a line from its edge along the finger's path. On release the line becomes a straight arrow from the circle to the finger, which stays until the moved map is drawn. Letting go inside the circle leaves the map where it was. This is `MapDragMark`, separate from the global feedback token.

### The rules of a press

`src/components/FeedbackState.h` holds them, apart from the drawing:

- One press at a time. A newer press replaces an older one, and an old token cannot end a newer press.
- Frames wait only while the finger is down, so that a frame does not wipe the gray at once. A frame that waited is
  always drawn afterwards.
- A press ends at the end of the first loop pass after the finger is gone, whatever the screen did with the touch. A
  swipe, a long press, a second finger or a cancelled action cannot leave gray behind.
- Work that runs inside a tap (network, library, downloads) draws its own progress after the lift; the first frame
  takes the gray away. `requestUpdateAndWait()` always draws.
- Work that goes on in the background after the tap would call `hold()` and later `complete(token)`. Nothing does yet:
  no such job starts from a control today.
- Before a frame is drawn, the pixels under the gray are put back, for screens that redraw only a part.

## Remaining work

1. **Device test**, with the checklist below. Hardware is the only place where the gray and its speed show.
2. **Design review on the device**: borders around rounded plates, list spacing, gray contrast, both orientations.
3. **Map buttons**: the zoom buttons and the name bar act on touch but have no press gray. Painting over the map needs
   `mapInFrame_` in `OfflineMapActivity` to be cleared, or the next drag starts from a wrong picture.
4. **Code review and the owner's acceptance.** The four independent reviews of the earlier handoff were not done.
5. **Vendored modules**: convert them to submodules when the project wants that; see [Vendored module pins](submodules.md).

## Checks done without a device

| Check | Result |
| --- | --- |
| Firmware build | Passed before the map drag change was merged: app image 6,400,288 of 6,553,600 bytes, RAM 120,576 of 327,680. `Build firmware` on GitHub builds every pull request. |
| Press rules | 11 host tests, including every sequence of seven input steps: none leaves gray or loses a frame. |
| Panel driver | The SDK's EPDiy policy test passed, with added cases for the press gray and for a table too slow for it. |
| SDK patch | Applies forward to the pinned sources and in reverse to `freeink-sdk/`. |

The host tests are not part of this repository. They are in the git history, in the commit "refactor: make the
standalone firmware the project root" (`test/input_feedback`, `test/freeink_sdk`).

## Device acceptance checklist

- Touch-down gives visible feedback in the exact action area before slow work finishes.
- The grey area remains for pending work and clears after success, failure, cancellation, and navigation.
- No sequence leaves stuck grey or permanently blocks rendering, including long press, multi-touch, direct control-to-control movement, and late async completion.
- Borders are clear on all sides, targets are large enough, rounded controls look intentional, and both orientations work.
- Map dragging and scrubbing remain continuous, and the drag circle, line and arrow keep up with the finger, are easy to see over the map, and leave no ghost after the map moves (also in night mode).
- Real network, library, and download actions clear their feedback only when the work actually finishes.

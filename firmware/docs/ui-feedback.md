# Current work and remaining tasks

This is the handoff for the standalone firmware extraction and the e-ink UI feedback overhaul. It is a work-in-progress collaboration checkpoint, not finished or device-validated firmware.

The only target is the Metalio E-Ink 4 Plus (ESP32-S31), using the `metalio_eink4_plus` environment.

## Status at a glance

| Area | Current state |
| --- | --- |
| Standalone extraction | Implemented and clean-built before the UI edits. Runtime features still need device acceptance. |
| Immediate UI feedback | Partially implemented. The current code passes an incremental firmware build and host checks, but has not been tested on a device. |
| Async actions | Token APIs exist, but real network, library, download, and other jobs have not adopted them. |
| Final firmware handoff | Not complete. Independent reviews and explicit human design, maintenance, and device acceptance remain. |
| Vendored modules | Temporary source copies with pinned revisions. Convert them to submodules only after the new project repository is set up and compiling. |

The human owner waived the four-independent-review requirement for this WIP collaboration push only. That waiver is not final design acceptance, device acceptance, or final firmware handoff.

## What is implemented

### Standalone project

- `platformio.ini` configures only `metalio_eink4_plus`; desktop, simulator, Android, and other board targets are not part of this project.
- Project identity and update settings are local. An empty `release_url` disables update checks before Wi-Fi setup or parser allocation.
- Build products stay in this directory's `.pio/` and `.cache/` directories.
- Required application, SDK, EPDiy, and Lucide sources are included with attribution and revision pins. See [Vendored module pins](submodules.md) and [Attribution](../ATTRIBUTION.md).

### Interaction feedback

- `InputFeedback` provides token-based `show()`, `hold()`, `finish()`, `complete()`, and `reset()` operations. Tokens prevent a late async completion from clearing a newer action's feedback.
- Non-drag controls can paint their exact hit rectangle on touch-down and request a quick display refresh before dispatch. Paper and light pixels become level-5 grey while darker labels and icons are preserved.
- Enabled published FreeInkUI interactions receive a distinct level-8 grey border after rendering. Drag and scrub tracks retain their continuous behavior rather than receiving disruptive press overlays.
- `UiAppHost` handles published hit-testing, press painting, release routing, and rest borders. `ActivityManager` resets feedback during activity transitions and skips routine activity renders while feedback is active.
- Converted paths include shared FreeInkUI controls, `OptionPopup`, quick settings, and floating action buttons with their five callers.
- The SDK patch adds any-action published hit-testing and read access to the published interaction table. SDK list rows use the full available width, with zero additional list inset and 16 pixels of side padding.
- A map drag draws a circle where the finger landed and a line from its edge along the finger's path. On release the line becomes a straight arrow from the circle to the finger, which stays until the moved map is drawn. Letting go inside the circle leaves the map where it was. This is `MapDragMark`, separate from the global feedback token.

The intended contract is that the exact action area remains grey until the action completes. That contract is only partially implemented: synchronous converted paths finish their feedback, while real async owners must explicitly hold and complete it.

## Remaining work, in priority order

1. **Prevent stuck feedback and blocked renders.** Routine activity renders are skipped while a token is active. Audit every `show()` and `hold()` path so success, failure, cancellation, and navigation all finish, complete, or reset the token. Add a recovery policy and tests. Done when no input sequence can leave grey feedback or block routine renders indefinitely.
2. **Define and fix update-wait behavior.** `ActivityManager::requestUpdateAndWait()` currently returns without its usual completed frame while feedback is active. Decide how callers that require an intermediate frame should wait or proceed, then implement and test that policy.
3. **Review the input state model.** One global token does not fully model multi-touch or moving directly from one control to another. Review long press, late async completion, and thread confinement. Done when an older action cannot clear newer feedback and every touch sequence ends cleanly.
4. **Finish control coverage.** The global icon strip, header Back, custom library headers and footers, breadcrumbs, map/reader-specific handlers, and direct keyboard router still need exact-rectangle feedback and, where missing, rest borders. Preserve continuous map drags and scrubbing.
5. **Connect real async completion.** Network, library, download, and other jobs must call `hold()` during dispatch and `complete(token)` at their actual completion point, including error and cancellation paths. Returning from dispatch is not necessarily completion.
6. **Review the visual design on device.** Check square borders around rounded plates, the enlarged list metrics, touch-target sizes, grey contrast, and both orientations. Adjust the design where the panel or touch behavior does not match the intent.
7. **Make host verification repeatable.** The standalone tree does not currently include the FreeInkUI host-suite commands used for this checkpoint. Add focused token/router lifecycle tests and document their commands. After any SDK edit, regenerate `patches/freeink-sdk.patch` and repeat pristine forward/reverse checks.
8. **Run final verification and acceptance.** Run a clean build of the current UI code, complete human device testing, obtain the required independent reviews, and get explicit human acceptance of behavior, architecture, and maintenance ownership.
9. **Convert vendored modules to submodules.** Do this only after the new project repository is set up and compiling, using the exact revisions in [Vendored module pins](submodules.md).

## Verification at this checkpoint

| Check | Result and limit |
| --- | --- |
| Standalone extraction clean build | Passed before UI edits in 925.29 seconds: RAM 119,984 / 327,680 bytes (36.6%), flash 6,378,682 / 6,553,600 bytes (97.3%). |
| Current UI code incremental build | Passed in 338.51 seconds: RAM 120,016 / 327,680 bytes (36.6%), flash 6,381,144 / 6,553,600 bytes (97.4%). This is +32 bytes RAM and +2,462 bytes flash from the extraction baseline. A clean build of the current UI code is still required. |
| FreeInkUI host suites | Passed 321,940 and 322,464 checks with zero failures using `-Wno-error=extra`. The baseline `extra` warning at `components/lists/list.h:854` also fails the unmodified SDK under the strict command. |
| Focused host hit-testing | Any-action, long-press, disabled, and published-table checks passed. |
| SDK patch | Pristine forward application and reverse checking passed; both modified UI headers matched the patched files byte-for-byte. |
| Formatting | `clang-format` was unavailable, so no formatting-tool pass is claimed. |
| Device validation | No device was flashed or tested. |

Local build logs and review artifacts are under `build/`, which is intentionally ignored and not included in the branch. The results above are the tracked record; rerun the checks after subsequent changes.

Flash is already at 97.4%, so further changes need to watch the remaining partition headroom.

## Device acceptance checklist

- Touch-down gives visible feedback in the exact action area before slow work finishes.
- The grey area remains for pending work and clears after success, failure, cancellation, and navigation.
- No sequence leaves stuck grey or permanently blocks rendering, including long press, multi-touch, direct control-to-control movement, and late async completion.
- Borders are clear on all sides, targets are large enough, rounded controls look intentional, and both orientations work.
- Map dragging and scrubbing remain continuous, and the drag circle, line and arrow keep up with the finger, are easy to see over the map, and leave no ghost after the map moves (also in night mode).
- Real network, library, and download actions clear their feedback only when the work actually finishes.

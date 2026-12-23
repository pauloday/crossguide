# UI feedback (WIP)

This is a collaboration checkpoint, not a finished or device-validated overhaul.

## Interaction contract

- Interactable rectangles use a flat level-8 grey border. Press feedback raises paper and light pixels to level 5 while preserving darker labels and icons.
- Non-drag FreeInkUI controls paint their exact published hit rectangle on touch-down. Release reuses the same token and dispatches the action. Drag and scrub tracks keep their continuous behavior.
- Synchronous actions finish into the normal result repaint. Async owners can call `inputfeedback::hold()` during dispatch and `inputfeedback::complete(token)` when the real work finishes. Navigation resets the token.
- Routine activity renders are skipped while a token is active so they cannot erase the interstitial. Every `show()` caller must therefore finish, complete, or reset its token; a missing completion blocks routine repaints.

## Implemented paths

- Shared `UiAppHost` routing and render-time borders for published FreeInkUI interactions, including list rows, buttons, tabs, and the reader sheet.
- `OptionPopup` option borders and release-scoped feedback around the selection callback.
- Quick-settings buttons, tiles, and navigation, plus floating action buttons and their five callers.
- SDK list rows use the full available width instead of the previous additional inset.
- The vendored FreeInkUI patch adds any-action published hit-testing and read access to the published interaction table.

## Still to convert or review

- The global icon strip, header Back, custom library headers and footers, breadcrumbs, map/reader-specific handlers, and the direct keyboard router still need exact-rectangle feedback and, where missing, rest borders.
- Network, library, download, and other real async jobs still need to adopt `hold()`/`complete(token)` at their actual completion points.
- Square interaction borders around rounded plates need design and on-device review.
- The single global token needs review for multi-touch and for a finger that moves directly from one control to another.
- `requestUpdateAndWait()` returns without painting while feedback is active; callers that require a completed intermediate frame need an explicit policy.
- Orientation, cancellation, failed actions, long-press behavior, and stuck-feedback recovery need device testing.

## Verification

- The complete SDK patch passes forward application and reverse checking on a pristine extract; both modified UI headers match the patched files byte-for-byte.
- FreeInkUI host suites pass 321,940 and 322,464 checks with zero failures. The compiler's baseline `extra` warning in `components/lists/list.h:854` was not promoted to an error; the unmodified SDK fails the same strict command.
- Focused host checks for any-action, long-press, disabled, and published-table hit-testing pass.
- `pio run -e metalio_eink4_plus` passes in the final incremental run: RAM 120,016 / 327,680 bytes (36.6%), flash 6,381,144 / 6,553,600 bytes (97.4%). This is 32 bytes RAM and 2,462 bytes flash above the extraction baseline. The first run exposed private SDK renderer access; `UiAppHost` now owns that reference directly.
- Formatting with `clang-format` is unavailable in the current environment.
- The human owner explicitly waived the four-independent-review requirement for this WIP collaboration checkpoint only and accepted the documented risks and maintenance ownership. This is not final firmware handoff or device acceptance; independent reviews and on-device validation remain outstanding for a finished change.

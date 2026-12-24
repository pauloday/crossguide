#pragma once

#include <GfxRenderer.h>

// Hi-res artwork for the UI icons, for GfxRenderer::setHiResIcons: each icon
// drawn from the same Lucide SVG at three times its 1x size, which is twice
// its drawn size on a board with a 1.5x UI scale. An icon with no row here is
// drawn by enlarging its 1x bitmap. Only icons the UI draws have a row, so add one
// when a new icon or size is used.
//
// Regenerate the *2x.h headers with the command in each .manifest, using
// three times its --sizes (24 becomes 72). cover_96.h comes from
// scripts/convert_icon.py with a 96 px PNG of the SVG on a white background.
// Cover uses the filled SVG kept in this folder (book-open-filled).
// The delete key is the one exception: its artwork is generated at the size
// the keypad draws it (42 px, 1.5x the SDK icon's 28), so the panel draw is
// 1:1 instead of resampling.

#include "cover.h"
#include "cover_96.h"
#include "keyboardIcons.h"
#include "keyboardIcons2x.h"
#include "listIcons.h"
#include "listIcons2x.h"

static const GfxRenderer::HiResIcon kHiResIcons[] = {
    {CoverIcon, Cover_96Icon, 32, 96},
    {icon_upload_24_bits, icon_upload_72_bits, 24, 72},
    {icon_download_24_bits, icon_download_72_bits, 24, 72},
    {icon_keyboard_delete_28_bits, icon_keyboard_delete_42_bits, 28, 42},
};

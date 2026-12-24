#pragma once

#include <HalDisplay.h>

#include <cstdint>

constexpr uint8_t scaledFontPointSize(const int base) {
  return static_cast<uint8_t>(base * BoardConfig::DEFAULT_DEVICE.uiScale + 0.5f);
}

// Reader sizes are points at a fixed 150 DPI (FONT_RASTER_DPI): a size's
// real points, as text would measure on paper, are size x 150 / the panel's
// pixels per inch (BoardProfile::pixelsPerInch, 0 where unknown).
inline constexpr float RASTER_POINTS_DPI = 150.0f;

// Keep small vector sizes available on every board: about 4 real points where
// the density is known (8 on the 4 Plus), else 8.
inline constexpr uint8_t MIN_VECTOR_READER_POINT_SIZE =
    BoardConfig::DEFAULT_DEVICE.pixelsPerInch == 0
        ? 8
        : static_cast<uint8_t>(4.0f * BoardConfig::DEFAULT_DEVICE.pixelsPerInch / RASTER_POINTS_DPI + 0.5f);
inline constexpr uint8_t MAX_VECTOR_READER_POINT_SIZE = scaledFontPointSize(22);

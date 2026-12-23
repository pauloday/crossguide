// The speaker's sound path (src/audio/SpeakerSound.h).
#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "audio/SpeakerSound.h"

using namespace audio;

namespace {
// How much of a tone is left after the change to 16 kHz.
double kept(const double hz) {
  constexpr int FRAMES = 48000;
  std::vector<int16_t> in(FRAMES * 2);
  for (int i = 0; i < FRAMES; i++) {
    in[2 * i] = in[2 * i + 1] = static_cast<int16_t>(std::lround(16000 * std::sin(2 * M_PI * hz * i / 48000)));
  }
  std::vector<int16_t> out(FRAMES / SpeakerDecimator::kFactor + 1);
  SpeakerDecimator decimator;
  const int n = decimator.process(in.data(), FRAMES, out.data());
  double sum = 0;
  for (int i = 100; i < n; i++) sum += static_cast<double>(out[i]) * out[i];
  return std::sqrt(2 * sum / (n - 100)) / 16000;
}
}  // namespace

TEST(Speaker, KeepsSpeechAndDropsWhatWouldFoldBack) {
  EXPECT_NEAR(kept(300), 1.0, 0.03);
  EXPECT_NEAR(kept(3000), 1.0, 0.03);
  EXPECT_NEAR(kept(5000), 1.0, 0.05);
  EXPECT_LT(kept(9000), 0.03);
  EXPECT_LT(kept(12000), 0.03);
}

TEST(Speaker, KeepsItsPlaceBetweenBlocks) {
  std::vector<int16_t> in(2 * 100, 1000);
  int16_t whole[40], split[40];
  SpeakerDecimator a, b;
  const int n = a.process(in.data(), 100, whole);
  int m = b.process(in.data(), 7, split);
  m += b.process(in.data() + 14, 93, split + m);
  ASSERT_EQ(n, m);
  for (int i = 0; i < n; i++) EXPECT_EQ(whole[i], split[i]);
}

TEST(Speaker, Volume) {
  EXPECT_EQ(speakerGain(0), 0);
  EXPECT_EQ(speakerGain(100), 32768);
  EXPECT_NEAR(20 * std::log10(speakerGain(25) / 32768.0), -7.2, 0.2);
}

// WAV: the header voice notes are written with, cut-off recordings, other bit depths, and damaged headers.
#include <gtest/gtest.h>

#include "TestUtil.h"

using namespace audio;
using namespace audiotest;

namespace {

Bytes note(const std::vector<int16_t>& pcm, const uint32_t headerBytes) {
  Bytes b(kWavHeaderBytes);
  writeWavHeader(b.data(), 16000, 1, headerBytes);
  for (const int16_t s : pcm) {
    b.push_back(static_cast<uint8_t>(s));
    b.push_back(static_cast<uint8_t>(s >> 8));
  }
  return b;
}

std::vector<int16_t> ramp(const int n) {
  std::vector<int16_t> v;
  for (int i = 0; i < n; ++i) v.push_back(static_cast<int16_t>(i * 3 - 20000));
  return v;
}

Bytes wav(const uint16_t bits, const uint16_t channels, const Bytes& data, const bool extensible = false) {
  Bytes b(kWavHeaderBytes);
  writeWavHeader(b.data(), 48000, channels, static_cast<uint32_t>(data.size()));
  b[34] = static_cast<uint8_t>(bits);
  if (extensible) {
    b[16] = 40;
    b[20] = 0xFE;
    b[21] = 0xFF;
    Bytes ext(24);
    ext[8] = 1;
    b.insert(b.begin() + 36, ext.begin(), ext.end());
  }
  b.insert(b.end(), data.begin(), data.end());
  return b;
}

}  // namespace

TEST(Wav, NoteRoundTrip) {
  const auto pcm = ramp(16000);
  MemFile f(note(pcm, 32000));
  EXPECT_EQ(static_cast<int>(formatFromPath("/voice-notes/a.WAV")), static_cast<int>(Format::Wav));
  TrackInfo t;
  int chapters = -1;
  ASSERT_TRUE(readTrackInfo(f, Format::Wav, t, nullptr, 0, chapters));
  EXPECT_EQ(t.durationMs, 1000u);
  EXPECT_EQ(t.sampleRate, 16000u);
  EXPECT_EQ(t.channels, 1);
  EXPECT_EQ(t.bitrateKbps, 256u);
  EXPECT_EQ(chapters, 0);

  Decoder* d = makeDecoder(Format::Wav);
  ASSERT_TRUE(d != nullptr);
  ASSERT_TRUE(d->open(&f));
  std::vector<int16_t> got;
  int16_t buf[777];
  for (int n; (n = d->decode(buf, 777)) > 0;) got.insert(got.end(), buf, buf + n);
  EXPECT_TRUE(got == pcm);
  EXPECT_EQ(d->positionMs(), 1000u);
  ASSERT_TRUE(d->seekMs(500));
  ASSERT_EQ(d->decode(buf, 1), 1);
  EXPECT_EQ(buf[0], pcm[8000]);
  ASSERT_TRUE(d->seekMs(99999));
  EXPECT_EQ(d->decode(buf, 1), 0);
  destroyDecoder(d);
}

TEST(Wav, CutOffRecordingPlaysWhatIsThere) {
  // The size says more than the file holds, or nothing at all; an odd byte at the end is dropped.
  for (const uint32_t said : {0u, 64000u, 0xFFFFFFFFu}) {
    Bytes b = note(ramp(8000), said);
    b.push_back(1);
    MemFile f(b);
    WavInfo w;
    ASSERT_TRUE(readWavInfo(f, w));
    EXPECT_EQ(w.frames(), 8000u);
    EXPECT_EQ(w.durationMs(), 500u);
  }
}

TEST(Wav, OtherDepthsAndChannels) {
  // 24-bit, three channels: the first two are heard.
  MemFile f(wav(24, 3, {0xFF, 0x34, 0x12, 0x00, 0x00, 0x80, 9, 9, 9}, true));
  Decoder* d = makeDecoder(Format::Wav);
  ASSERT_TRUE(d->open(&f));
  EXPECT_EQ(d->channels(), 2);
  int16_t s[4];
  ASSERT_EQ(d->decode(s, 2), 1);
  EXPECT_EQ(s[0], 0x1234);
  EXPECT_EQ(s[1], -32768);
  destroyDecoder(d);
}

TEST(Wav, RefusesWhatItCannotPlay) {
  WavInfo w;
  Bytes good = note(ramp(10), 20);
  for (size_t n = 0; n < kWavHeaderBytes; ++n) {
    MemFile f(Bytes(good.begin(), good.begin() + static_cast<long>(n)));
    EXPECT_FALSE(readWavInfo(f, w));
  }
  Bytes noChannels = good;
  noChannels[22] = 0;
  Bytes eightBit = good;
  eightBit[34] = 8;
  Bytes floats = good;
  floats[20] = 3;
  for (const Bytes& b : {noChannels, eightBit, floats}) {
    MemFile f(b);
    EXPECT_FALSE(readWavInfo(f, w));
  }
}

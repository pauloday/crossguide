// Classic Bluetooth audio without a radio: the pacer on a made-up clock, and the encoder's packets decoded again by
// Bluedroid's own SBC decoder (sbc_decoder/, not in the firmware).
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <vector>

#include "btaudio/SbcStream.h"

extern "C" {
#include "oi_codec_sbc.h"
}

using btaudio::PcmPacer;
using btaudio::SbcConfig;
using btaudio::SbcPacker;

namespace {

constexpr double kPi = 3.14159265358979;

struct Pacer {
  std::vector<uint8_t> mem = std::vector<uint8_t>(PcmPacer::bytes());
  PcmPacer p;
  Pacer() {
    p.init(mem.data());
    p.start(0);
  }
  void put(const uint32_t event, const int32_t gain = 32768) {
    int16_t b[PcmPacer::kBlock * 2];
    for (int i = 0; i < PcmPacer::kBlock; i++) {
      b[2 * i] = static_cast<int16_t>(event * 10 + 1);
      b[2 * i + 1] = static_cast<int16_t>(-static_cast<int>(event * 10 + 1));
    }
    p.put(event, b, gain);
  }
  // Everything due at that time, as left samples.
  std::vector<int16_t> takeAll(const int64_t us) {
    std::vector<int16_t> out;
    int16_t c[PcmPacer::kChunk * 2];
    while (p.take(us, c)) {
      for (int i = 0; i < PcmPacer::kChunk; i++) {
        EXPECT_NEAR(c[2 * i], -c[2 * i + 1], 1);  // turned down, the two round differently
        out.push_back(c[2 * i]);
      }
    }
    return out;
  }
};

}  // namespace

TEST(PcmPacer, HandsOutTheSoundAtItsOwnSpeedAndInOrder) {
  Pacer a;
  uint32_t next = 1;
  std::vector<int16_t> all;
  for (int64_t us = 0; us <= 1000000; us += 2500) {
    while (next <= a.p.eventNow() + 6) a.put(next++);
    const auto got = a.takeAll(us);
    all.insert(all.end(), got.begin(), got.end());
    EXPECT_LE(static_cast<int64_t>(all.size()), us * 48 / 1000);
    EXPECT_GT(static_cast<int64_t>(all.size()) + PcmPacer::kChunk, us * 48 / 1000);
  }
  for (size_t i = 0; i < all.size(); i++) ASSERT_EQ(all[i], static_cast<int16_t>((i / 480 + 1) * 10 + 1)) << i;
  const auto st = a.p.takeStats();
  EXPECT_EQ(st.late + st.gaps + st.resyncs, 0u);
}

TEST(PcmPacer, AShortStallLosesNothing) {
  Pacer a;
  for (uint32_t e = 1; e <= 6; e++) a.put(e);
  auto all = a.takeAll(130000);  // 60 ms of sound, 130 ms gone
  EXPECT_EQ(all.size() / PcmPacer::kChunk, 6u * 480 / PcmPacer::kChunk);
  EXPECT_EQ(a.p.eventNow(), 6u);
  for (uint32_t e = 7; e <= 14; e++) a.put(e);
  const auto more = a.takeAll(132000);
  all.insert(all.end(), more.begin(), more.end());
  for (size_t i = 0; i < all.size(); i++) ASSERT_EQ(all[i], static_cast<int16_t>((i / 480 + 1) * 10 + 1)) << i;
  EXPECT_EQ(a.p.takeStats().late, 0u);
}

TEST(PcmPacer, SilenceStandsInForSoundThatDoesNotCome) {
  Pacer a;
  size_t n = 0;
  for (int64_t us = 0; us <= 1000000; us += 5000) {
    const auto got = a.takeAll(us);
    for (const int16_t s : got) EXPECT_EQ(s, 0);
    n += got.size();
  }
  EXPECT_NEAR(static_cast<double>(n), 48000 - PcmPacer::kPatience, 2 * PcmPacer::kChunk);
  // Sound again: it is heard from its first sample.
  const uint32_t e = a.p.eventNow() + 2;
  a.put(e);
  a.put(e + 1);
  size_t heard = 0;
  for (int64_t us = 1005000; us <= 1200000; us += 5000)
    for (const int16_t s : a.takeAll(us)) heard += s != 0;
  EXPECT_EQ(heard, 960u);
}

TEST(PcmPacer, AnEventThePlayerLeftOutIsNotWaitedFor) {
  Pacer a;
  a.put(1);
  a.put(3);
  const auto got = a.takeAll(30000);
  ASSERT_GE(got.size(), 1300u);
  EXPECT_EQ(got[0], 11);
  EXPECT_EQ(got[480], 0);
  EXPECT_EQ(got[960], 31);
}

TEST(PcmPacer, AfterALongStopItCarriesOnInsteadOfSendingEverythingAtOnce) {
  Pacer a;
  const auto got = a.takeAll(5000000);
  EXPECT_LE(got.size(), static_cast<size_t>(PcmPacer::kPatience));
  EXPECT_GE(a.p.takeStats().resyncs, 1u);
}

TEST(PcmPacer, DroppedAndRefusedBlocks) {
  Pacer a;
  a.put(20);  // too far ahead
  EXPECT_EQ(a.p.queued(), 0u);
  for (uint32_t e = 1; e <= 5; e++) a.put(e);
  EXPECT_EQ(a.p.queued(), 5u);
  a.p.dropUnsent();
  EXPECT_EQ(a.p.queued(), 1u);  // the one that is being taken
  a.put(2);
  a.takeAll(10700);
  EXPECT_EQ(a.p.eventNow(), 2u);
  a.put(1);  // gone
  EXPECT_EQ(a.p.queued(), 1u);
}

TEST(PcmPacer, Volume) {
  Pacer a;
  a.put(1, 16384);
  a.put(2, 0);
  const auto got = a.takeAll(20000);
  EXPECT_EQ(got[0], 5);
  EXPECT_EQ(got[500], 0);
}

TEST(SbcPacker, FrameAndPacketSizes) {
  EXPECT_EQ(btaudio::sbcFrameOctets(true, 51), 115);
  EXPECT_EQ(btaudio::sbcFrameOctets(false, 51), 114);
  EXPECT_EQ(btaudio::sbcFrameOctets(true, 35), 83);
  EXPECT_EQ(btaudio::sbcFramesPerPacket(115, 1005), 5);
  EXPECT_EQ(btaudio::sbcFramesPerPacket(115, 672), 5);
  EXPECT_EQ(btaudio::sbcFramesPerPacket(115, 335), 2);
  EXPECT_EQ(btaudio::sbcFramesPerPacket(115, 100), 0);
  for (int bp = 2; bp <= 53; bp++) {
    const int f = btaudio::sbcFrameOctets(true, bp);
    EXPECT_LE(f * btaudio::sbcFramesPerPacket(f, 2000), SbcPacker::kMaxPacket);
  }
}

namespace {
// Encodes a tone per channel, decodes the packets, and returns the worst channel's signal to noise in dB.
double roundTrip(const SbcConfig& c, const double hzL, const double hzR, const double level) {
  std::vector<uint8_t> mem(SbcPacker::bytes() + 32, 0xA5);
  SbcPacker k;
  k.init(mem.data());
  EXPECT_TRUE(k.configure(c));
  OI_CODEC_SBC_DECODER_CONTEXT ctx;
  static OI_UINT32 work[CODEC_DATA_WORDS(2, SBC_CODEC_FAST_FILTER_BUFFERS)];
  EXPECT_EQ(OI_CODEC_SBC_DecoderReset(&ctx, work, sizeof(work), 2, 2, FALSE, FALSE), OI_OK);
  std::vector<double> out[2];
  uint32_t t = 0, stamp = 0;
  for (int n = 0; n < 750; n++) {
    int16_t pcm[256];
    for (int i = 0; i < 128; i++, t++) {
      pcm[2 * i] = static_cast<int16_t>(lrint(level * sin(2 * kPi * hzL * t / 48000)));
      pcm[2 * i + 1] = static_cast<int16_t>(lrint(level * sin(2 * kPi * hzR * t / 48000)));
    }
    if (!k.add(pcm)) continue;
    EXPECT_EQ(k.timestamp(), stamp);
    stamp += k.frames() * 128;
    EXPECT_EQ(k.octets(), k.frames() * k.frameOctets());
    const OI_BYTE* p = k.data();
    OI_UINT32 left = k.octets();
    for (int f = 0; f < k.frames(); f++) {
      EXPECT_EQ(p[0], 0x9C);
      EXPECT_EQ(p[1], c.joint ? 0xFD : 0xF9);  // 48 kHz, 16 blocks, (joint) stereo, loudness, 8 subbands
      EXPECT_EQ(p[2], c.bitpool);
      int16_t got[256];
      OI_UINT32 bytes = sizeof(got);
      const OI_UINT32 before = left;
      if (OI_CODEC_SBC_DecodeFrame(&ctx, &p, &left, got, &bytes) != OI_OK || bytes != sizeof(got)) {
        ADD_FAILURE() << "frame not decoded";
        return 0;
      }
      EXPECT_EQ(before - left, static_cast<OI_UINT32>(k.frameOctets()));
      for (int i = 0; i < 128; i++) {
        out[0].push_back(got[2 * i]);
        out[1].push_back(got[2 * i + 1]);
      }
    }
    EXPECT_EQ(left, 0u);
  }
  for (size_t i = SbcPacker::bytes(); i < mem.size(); i++) EXPECT_EQ(mem[i], 0xA5);  // nothing written past the end
  double worst = 1e9;
  for (int ch = 0; ch < 2; ch++) {
    const double w = 2 * kPi * (ch ? hzR : hzL) / 48000;
    double ss = 0, cc = 0, sc = 0, xs = 0, xc = 0, xx = 0;
    for (size_t i = 4800; i < out[ch].size(); i++) {  // least squares fit of the tone; the rest is noise
      const double s = sin(w * i), co = cos(w * i), x = out[ch][i];
      ss += s * s, cc += co * co, sc += s * co, xs += x * s, xc += x * co, xx += x * x;
    }
    const double det = ss * cc - sc * sc, A = (xs * cc - xc * sc) / det, B = (xc * ss - xs * sc) / det;
    const double tone = A * xs + B * xc;
    EXPECT_NEAR(sqrt(A * A + B * B), level, level * 0.02);
    worst = std::min(worst, 10 * log10(tone / (xx - tone)));
  }
  return worst;
}
}  // namespace

TEST(SbcPacker, TheHeadphonesHearWhatWentIn) {
  EXPECT_GT(roundTrip({true, 51, 1005}, 440, 1000, 8000), 45);
  EXPECT_GT(roundTrip({false, 51, 1005}, 440, 5000, 8000), 45);
  EXPECT_GT(roundTrip({true, 35, 672}, 1000, 1000, 8000), 40);
  EXPECT_GT(roundTrip({true, 51, 400}, 300, 3000, 30000), 45);
}

TEST(SbcPacker, RefusesAChannelTooSmallForAFrame) {
  std::vector<uint8_t> mem(SbcPacker::bytes());
  SbcPacker k;
  k.init(mem.data());
  EXPECT_FALSE(k.configure({true, 51, 100}));
  EXPECT_FALSE(k.configure({true, 0, 1005}));
}

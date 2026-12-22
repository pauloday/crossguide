#include "AudioService.h"

#if CROSSFADE_AUDIO

#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>
#if CROSSFADE_AUDIO_USB
#include <HalWiredAudioPort.h>
#include <esp_heap_caps.h>
#endif

#include "audio/AudioLog.h"
#include "audio/AudioOutput.h"
#include "audio/AudioPlayer.h"
#include "audio/BookLibrary.h"
#include "audio/MusicLibrary.h"
#include "audio/PodcastLibrary.h"
#include "util/BackgroundService.h"
#if CROSSPOINT_VOICE_NOTES
#include "voice/VoiceNotes.h"
#include "voice/VoiceService.h"
#endif
#if CROSSFADE_AUDIO_LE
#include "leaudio/LeAudioRadio.h"
#endif

namespace audioservice {

namespace {

// How long the sound needs to fade out before the power goes: the decoder's fade and the earphones' own buffer.
constexpr uint32_t FADE_OUT_MS = 300;

void tick() { audio::Player::get().tick(); }

bool keepsAwake() { return audio::Player::get().keepsAwake(); }

void shutdown() {
  audio::Player& player = audio::Player::get();
  if (player.active()) {
    const bool playing = player.playing();
    player.pause();
    player.saveNow();
    if (playing) delay(FADE_OUT_MS);
  }
  audio::log::flush();
#if CROSSFADE_AUDIO_USB
  wiredport::release();
#endif
}

#if CROSSFADE_AUDIO_USB
void* psramFirst(const size_t bytes) {
  void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : malloc(bytes);
}
#endif

// Runs before setup(): the tables it fills are constant-initialised.
const bool registered = [] {
#if CROSSFADE_AUDIO_USB
  audio::podcast::Library::setAllocator(&psramFirst, &free);
#endif
  return background::add({&tick, &keepsAwake, &shutdown});
}();

}  // namespace

void makeFolders() {
  for (const char* dir : {audio::kMusicDir, audio::kBooksDir, audio::podcast::kDir}) {
    if (!Storage.exists(dir) && !Storage.mkdir(dir)) LOG_ERR("AUDIO", "Cannot make %s", dir);
  }
#if CROSSPOINT_VOICE_NOTES
  voice::makeFolder();
#endif
}

bool releaseForUsbDrive() {
  audio::Player& player = audio::Player::get();
  if (player.active()) {
    player.pause();
    player.saveNow();
  }
#if CROSSPOINT_VOICE_NOTES
  voice::releaseCard();
#endif
  audio::log::flush();
  return audio::Output::get().usbHostStarted();
}

void screenOpen(const bool open) {
#if CROSSFADE_AUDIO_LE
  leaudio::playerScreen(open);
#else
  (void)open;
#endif
}

}  // namespace audioservice

#endif  // CROSSFADE_AUDIO

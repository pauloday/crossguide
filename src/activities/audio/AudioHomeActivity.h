#pragma once

#include "AudioRowsActivity.h"

#if CROSSFADE_AUDIO
#if CROSSPOINT_VOICE_NOTES
#include "voice/NoteRecorder.h"
#include "voice/VoiceNotes.h"
#endif

// The audio home, the audio icon's other side of the Library: Music, Audiobooks, Podcasts and Notes (voice notes) on
// the segmented control at the foot. Same title row as the Library; its audio icon is a library icon here and goes
// back.
class AudioHomeActivity final : public AudioRowsActivity {
 public:
  AudioHomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool openPlayerFirst)
      : AudioRowsActivity("AudioHome", renderer, mappedInput), openPlayerFirst_(openPlayerFirst) {}

  void onEnter() override;
  void onExit() override;
  void render(RenderLock&&) override;

 protected:
  int listCount() const override;
  void fillRow(int index, Row& row) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  void onBackButton() override;
  void drawChrome() override;
  int bottomBand() const override;
  void drawBottomBand(const Rect& area) override;
  void drawEmpty(const Rect& area) override;
  bool handleTap(int x, int y) override;
  void playerChanged() override;
  void work() override;
  void navigateButtons() override;

 private:
#if CROSSPOINT_VOICE_NOTES
  enum Tab : int { MUSIC, BOOKS, PODCASTS, NOTES, TAB_COUNT };
#else
  enum Tab : int { MUSIC, BOOKS, PODCASTS, TAB_COUNT };
#endif
  enum class Load : uint8_t { Waiting, Scanning, Done };

  void selectTab(int tab);
  void loadTab();
  void loadMusic();
  void status(const char* text);
  void showAddSheet();
  void updatePodcasts();
  void openBook(int index);
  void afterSubScreen();

#if CROSSPOINT_VOICE_NOTES
  void workNotes();
  void fillNoteRow(int index, Row& row);
  void toggleRecording();
  void openNote(int index);
  void playNote(int index);
  void noteMenu(int index);
  void note(const char* text);

  std::vector<voice::Note> notes_;
  voice::recorder::State recording_ = voice::recorder::State::Idle;
  uint32_t shownSeconds_ = 0;
  int shownPercent_ = 0;
  uint32_t shownText_ = 0;
#endif

  static int lastTab_;
  int tab_ = MUSIC;
  freeink::ui::ListNav savedNav_[TAB_COUNT];
  Load load_[TAB_COUNT] = {};  // Waiting
  bool openPlayerFirst_;
  bool drawn_ = false;
  bool statusOn_ = false;
  uint32_t statusAt_ = 0;
  BaseTheme::LibraryHeaderLayout headerHits_;
  BaseTheme::SegmentedHeaderLayout footerHits_;
};

#endif

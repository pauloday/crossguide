#include "AudioHomeActivity.h"

#if CROSSFADE_AUDIO

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <memory>

#include "AudioFindActivity.h"
#include "AudioJobs.h"
#include "AudioListActivity.h"
#include "AudioModel.h"
#include "AudioSettingsActivity.h"
#include "AudioTransferActivity.h"
#include "AudioUi.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/reader/DictionaryDefinitionActivity.h"
#include "activities/util/FrontlightPanelActivity.h"
#include "audio/ListenRules.h"
#include "audio/MusicLibrary.h"
#include "components/StatusLine.h"
#include "components/UITheme.h"
#if CROSSPOINT_VOICE_NOTES
#include "voice/Transcriber.h"
#endif

namespace {
// Music: the rows above the albums.
enum MusicRow : int { SHUFFLE, ARTISTS, SONGS, PLAYLISTS, MUSIC_ROWS };
// Podcasts: the rows above the shows.
enum PodcastRow : int { LATEST, DOWNLOADS, PODCAST_ROWS };
// A long read shows how far it is this often.
constexpr uint32_t STATUS_EVERY_MS = 3000;

audio::podcast::Library& podcasts() { return audio::podcast::Library::get(); }

// Subscriptions whose feed has not been read yet have no show on the card.
int waitingFeed(int n) {
  for (int i = 0; i < podcasts().feedCount(); ++i) {
    if (podcasts().showForFeed(podcasts().feedUrl(i)) < 0 && n-- == 0) return i;
  }
  return -1;
}
int waitingFeeds() {
  int n = 0;
  while (waitingFeed(n) >= 0) ++n;
  return n;
}
}  // namespace

int AudioHomeActivity::lastTab_ = 0;

#if CROSSPOINT_VOICE_NOTES

namespace {
constexpr int NOTE_ROWS = 1;  // Record / Stop, above the notes
// How often the running length and the progress are drawn: each is a refresh.
constexpr uint32_t LENGTH_EVERY_S = 10;
constexpr int PROGRESS_STEP = 10;
}  // namespace

void AudioHomeActivity::fillNoteRow(const int index, Row& row) {
  using voice::recorder::State;
  char text[64];
  if (index < NOTE_ROWS) {
    row.icon = UIIcon::Podcast;
    switch (recording_) {
      case State::Idle:
        row.title = tr(STR_NOTES_RECORD);
        break;
      case State::Starting:
        row.title = tr(STR_NOTES_STARTING);
        break;
      case State::Recording:
        row.title = tr(STR_NOTES_STOP);
        audioui::clockLabel(shownSeconds_ * 1000, text, sizeof(text));
        row.value = text;
        break;
      case State::Saving:
        row.title = tr(STR_NOTES_SAVING);
        break;
    }
    return;
  }
  const voice::Note& n = notes_[static_cast<size_t>(index - NOTE_ROWS)];
  if (index == NOTE_ROWS) row.heading = tr(STR_NOTES_HEADING);
  row.icon = UIIcon::FileOther;
  row.title = n.opening.empty() ? n.when() : n.opening;
  if (!n.opening.empty()) row.subtitle = n.when() + " \xC2\xB7 ";
  audioui::clockLabel(n.lengthMs, text, sizeof(text));
  row.subtitle += text;
  int percent = 0;
  if (voice::transcriber::current(percent) == n.path) {
    snprintf(text, sizeof(text), tr(STR_NOTES_WRITING_FORMAT), shownPercent_);
    row.subtitle += std::string(" \xC2\xB7 ") + text;
  } else if (voice::transcriber::waiting(n.path)) {
    row.subtitle += std::string(" \xC2\xB7 ") + tr(STR_NOTES_WAITING);
  }
  const audio::Player& player = audio::Player::get();
  if (player.source() == audio::Source::Book && player.active() && player.book() && n.path == player.book()->path()) {
    row.trailing = UIIcon::Playing;
  }
}

void AudioHomeActivity::note(const char* text) {
  statusline::set(text, statusline::Tone::Note, statusline::NOTE_MS);
  requestUpdate();
}

void AudioHomeActivity::toggleRecording() {
  using voice::recorder::State;
  if (voice::recorder::state() != State::Idle) {
    voice::recorder::stop();
    return;
  }
  if (!voice::recorder::available()) {
    note(tr(STR_NOTES_NO_MICROPHONE));
    return;
  }
  auto& player = audio::Player::get();
  if (player.playing()) player.pause();
  if (!voice::recorder::start(voice::newNotePath())) note(tr(STR_NOTES_NO_MEMORY));
}

void AudioHomeActivity::playNote(const int index) {
  voice::recorder::stop();
  if (audio::Player::get().playBook(notes_[static_cast<size_t>(index - NOTE_ROWS)].path.c_str())) {
    openPlayer();
  } else {
    note(tr(STR_AUDIO_CANNOT_PLAY));
  }
}

// The text when there is one, else the sound.
void AudioHomeActivity::openNote(const int index) {
  const size_t at = static_cast<size_t>(index - NOTE_ROWS);
  if (at >= notes_.size()) return;
  if (!notes_[at].hasText) {
    playNote(index);
    return;
  }
  std::string text;
  if (!voice::readText(notes_[at], text)) {
    note(tr(STR_AUDIO_CARD_ERROR));
    return;
  }
  auto viewer =
      makeUniqueNoThrow<DictionaryDefinitionActivity>(renderer, mappedInput, notes_[at].when(), std::move(text));
  if (viewer) startActivityForResult(std::move(viewer), [this](const ActivityResult&) { requestUpdate(); });
}

void AudioHomeActivity::noteMenu(const int index) {
  const size_t at = static_cast<size_t>(index - NOTE_ROWS);
  if (at >= notes_.size()) return;
  const std::string path = notes_[at].path;
  const std::string when = notes_[at].when();
  const char* options[] = {tr(STR_AUDIO_PLAY), notes_[at].hasText ? tr(STR_NOTES_WRITE_AGAIN) : tr(STR_NOTES_WRITE),
                           tr(STR_DELETE)};
  popup.show(when.c_str(), options, 3, -1, [this, index, path, when](const int choice) {
    if (choice == 0) {
      playNote(index);
    } else if (choice == 1) {
      if (voice::transcriber::ready()) {
        voice::transcriber::add(path);
      } else {
        note(tr(STR_NOTES_NO_SPEECH_FILES));
      }
    } else if (choice == 2) {
      const char* sure[] = {tr(STR_CANCEL), tr(STR_DELETE)};
      popup.showMessage(tr(STR_NOTES_DELETE_TITLE), when.c_str(), tr(STR_NOTES_DELETE_BODY), sure, 2, -1,
                        [this, path](const int answer) {
                          if (answer != 1) return;
                          auto& player = audio::Player::get();
                          if (player.book() && path == player.book()->path()) player.stop();
                          voice::transcriber::remove(path);
                          voice::Note gone;
                          gone.path = path;
                          if (!voice::remove(gone)) note(tr(STR_AUDIO_CARD_ERROR));
                          load_[NOTES] = Load::Waiting;
                        });
      requestUpdate();
    }
  });
  requestUpdate();
}

void AudioHomeActivity::workNotes() {
  using voice::recorder::State;
  if (tab_ == NOTES) voice::recorder::onScreen();

  const State now = voice::recorder::state();
  if (now != recording_) {
    const State before = recording_;
    {
      RenderLock lock(*this);
      recording_ = now;
      shownSeconds_ = 0;
    }
    if (now == State::Idle && before != State::Idle) {
      load_[NOTES] = Load::Waiting;
      using voice::recorder::Problem;
      switch (voice::recorder::problem()) {
        case Problem::None:
          break;
        case Problem::NoMicrophone:
          note(tr(STR_NOTES_NO_MICROPHONE));
          break;
        case Problem::Silent:
          note(tr(STR_NOTES_SILENT));
          break;
        case Problem::Card:
          note(tr(STR_AUDIO_CARD_ERROR));
          break;
        case Problem::Memory:
          note(tr(STR_NOTES_NO_MEMORY));
          break;
      }
      if (voice::transcriber::ready()) voice::transcriber::add(voice::recorder::path());
    }
    if (tab_ == NOTES) requestUpdate();
  }
  const uint32_t seconds = voice::recorder::lengthMs() / 1000 / LENGTH_EVERY_S * LENGTH_EVERY_S;
  if (now == State::Recording && seconds != shownSeconds_) {
    shownSeconds_ = seconds;
    if (tab_ == NOTES) requestUpdate();
  }

  int percent = 0;
  const bool writing = !voice::transcriber::current(percent).empty();
  percent = writing ? percent / PROGRESS_STEP * PROGRESS_STEP : 0;
  if (percent != shownPercent_) {
    shownPercent_ = percent;
    if (tab_ == NOTES) requestUpdate();
  }
  if (voice::transcriber::version() != shownText_) {
    shownText_ = voice::transcriber::version();
    load_[NOTES] = Load::Waiting;
    using voice::transcriber::Problem;
    switch (voice::transcriber::takeProblem()) {
      case Problem::None:
        break;
      case Problem::NoFiles:
        note(tr(STR_NOTES_NO_SPEECH_FILES));
        break;
      case Problem::Memory:
        note(tr(STR_NOTES_NO_MEMORY));
        break;
      case Problem::Card:
        note(tr(STR_AUDIO_CARD_ERROR));
        break;
      case Problem::NoWords:
        note(tr(STR_NOTES_NO_WORDS));
        break;
    }
  }
}

#endif  // CROSSPOINT_VOICE_NOTES

void AudioHomeActivity::onEnter() {
  switch (openPlayerFirst_ ? audio::Player::get().source() : audio::Source::None) {
    case audio::Source::Music:
      lastTab_ = MUSIC;
      break;
    case audio::Source::Book:
      lastTab_ = BOOKS;
      break;
    case audio::Source::Podcast:
      lastTab_ = PODCASTS;
      break;
    default:
      break;
  }
  tab_ = lastTab_;
  audio::MusicLibrary::get().open();
  if (audiomodel::booksRead()) {
    load_[BOOKS] = Load::Done;
    audiomodel::refreshOpenBook();
  }
  if (podcasts().loaded()) load_[PODCASTS] = Load::Done;
#if CROSSPOINT_VOICE_NOTES
  shownText_ = voice::transcriber::version();
#endif
  AudioRowsActivity::onEnter();
}

void AudioHomeActivity::onExit() {
#if CROSSPOINT_VOICE_NOTES
  voice::recorder::stop();
#endif
  lastTab_ = tab_;
  if (statusOn_) statusline::clear();
  AudioRowsActivity::onExit();
}

void AudioHomeActivity::status(const char* text) {
  if (text) {
    statusline::set(text);
    statusOn_ = true;
  } else if (statusOn_) {
    statusline::clear();
    statusOn_ = false;
  } else {
    return;
  }
  requestUpdate();
}

int AudioHomeActivity::listCount() const {
  switch (tab_) {
    case MUSIC: {
      auto& lib = audio::MusicLibrary::get();
      return lib.isOpen() && lib.index().trackCount() > 0 ? MUSIC_ROWS + static_cast<int>(lib.index().albumCount()) : 0;
    }
    case BOOKS:
      return static_cast<int>(audiomodel::books().size());
#if CROSSPOINT_VOICE_NOTES
    case NOTES:
      return NOTE_ROWS + static_cast<int>(notes_.size());
#endif
    default:
      return podcasts().loaded() && podcasts().feedCount() + podcasts().showCount() > 0
                 ? PODCAST_ROWS + podcasts().showCount() + waitingFeeds()
                 : 0;
  }
}

void AudioHomeActivity::fillRow(const int index, Row& row) {
  if (tab_ == MUSIC) {
    auto& lib = audio::MusicLibrary::get();
    audio::IndexReader& idx = lib.index();
    switch (index) {
      case SHUFFLE:
        row.title = tr(STR_MUSIC_SHUFFLE_SONGS);
        row.icon = UIIcon::Shuffle;
        return;
      case ARTISTS:
        row.title = tr(STR_MUSIC_ARTISTS);
        row.icon = UIIcon::Artist;
        row.value = std::to_string(idx.artistCount());
        return;
      case SONGS:
        row.title = tr(STR_MUSIC_SONGS);
        row.icon = UIIcon::Music;
        row.value = std::to_string(idx.trackCount());
        return;
      case PLAYLISTS:
        row.title = tr(STR_MUSIC_PLAYLISTS);
        row.icon = UIIcon::Playlist;
        row.value = std::to_string(lib.playlistCount());
        return;
      default:
        break;
    }
    if (index == MUSIC_ROWS) row.heading = tr(STR_MUSIC_ALBUMS);
    row.picture = true;
    audio::IndexAlbum album{};
    if (!idx.getAlbum(static_cast<uint32_t>(index - MUSIC_ROWS), album)) return;
    row.title = album.name;
    row.subtitle = album.artist[0] ? album.artist : tr(STR_MUSIC_UNKNOWN_ARTIST);
    AudioListActivity::albumCover(album, row.cover);
    return;
  }

#if CROSSPOINT_VOICE_NOTES
  if (tab_ == NOTES) {
    fillNoteRow(index, row);
    return;
  }
#endif
  if (tab_ == BOOKS) {
    const audio::BookEntry& b = audiomodel::books()[static_cast<size_t>(index)];
    row.picture = true;
    row.cover = b.cover;
    row.title = b.title;
    row.subtitle = b.author;
    char text[48] = {};
    if (b.finished) {
      row.trailing = UIIcon::Done;
    } else if (b.started && b.totalMs > b.positionMs) {
      audioui::timeLeft(b.totalMs - b.positionMs, text, sizeof(text));
    } else {
      audioui::length(b.totalMs, text, sizeof(text));
    }
    // The time goes with the author: beside a long title the row has no room for it.
    if (text[0]) row.subtitle += row.subtitle.empty() ? std::string(text) : std::string(" \xC2\xB7 ") + text;
    const audio::Player& player = audio::Player::get();
    if (player.source() == audio::Source::Book && player.active() && player.book() &&
        strcmp(player.book()->path(), b.path) == 0) {
      row.trailing = UIIcon::Playing;
    }
    return;
  }

  auto& lib = podcasts();
  switch (index) {
    case LATEST:
      row.title = tr(STR_PODCAST_LATEST_EPISODES);
      row.icon = UIIcon::Podcast;
      return;
    case DOWNLOADS: {
      row.title = tr(STR_PODCAST_DOWNLOADS);
      row.icon = UIIcon::Download;
      int n = 0;
      for (int i = 0; i < lib.showCount(); ++i) n += lib.show(i).downloaded;
      row.value = std::to_string(n);
      return;
    }
    default:
      break;
  }
  const int show = index - PODCAST_ROWS;
  if (show == 0) row.heading = tr(STR_PODCAST_SHOWS);
  row.picture = true;
  if (show < lib.showCount()) {
    row.title = lib.show(show).rec.title;
    row.subtitle = lib.show(show).rec.author;
    lib.showCover(show, row.cover);
    return;
  }
  const int feed = waitingFeed(show - lib.showCount());
  if (feed < 0) return;
  row.title = lib.feedName(feed)[0] ? lib.feedName(feed) : tr(STR_APP_PODCASTS);
  row.subtitle = tr(STR_PODCAST_NOT_UPDATED_YET);
  row.muted = true;
}

void AudioHomeActivity::openBook(const int index) {
  if (index < 0 || index >= static_cast<int>(audiomodel::books().size())) return;
  if (audio::Player::get().playBook(audiomodel::books()[static_cast<size_t>(index)].path)) {
    openPlayer();
  } else {
    statusline::set(tr(STR_AUDIO_CANNOT_PLAY), statusline::Tone::Note, statusline::NOTE_MS);
    requestUpdate();
  }
}

void AudioHomeActivity::activateIndex(const int index) {
  using Kind = AudioListActivity::Kind;
  nav.selected = index;
  app.clearTapFlash();
  std::unique_ptr<AudioListActivity> list;
  if (tab_ == MUSIC) {
    switch (index) {
      case SHUFFLE:
        if (audiomodel::shuffleLibrary()) openPlayer();
        return;
      case ARTISTS:
        list = makeUniqueNoThrow<AudioListActivity>(renderer, mappedInput, Kind::Artists, 0, tr(STR_MUSIC_ARTISTS));
        break;
      case SONGS:
        list = makeUniqueNoThrow<AudioListActivity>(renderer, mappedInput, Kind::Songs, 0, tr(STR_MUSIC_SONGS));
        break;
      case PLAYLISTS:
        list = makeUniqueNoThrow<AudioListActivity>(renderer, mappedInput, Kind::Playlists, 0, tr(STR_MUSIC_PLAYLISTS));
        break;
      default: {
        audio::IndexAlbum album{};
        const auto id = static_cast<uint32_t>(index - MUSIC_ROWS);
        if (!audio::MusicLibrary::get().index().getAlbum(id, album)) return;
        list = makeUniqueNoThrow<AudioListActivity>(renderer, mappedInput, Kind::Album, id, album.name);
      }
    }
  } else if (tab_ == BOOKS) {
    openBook(index);
    return;
#if CROSSPOINT_VOICE_NOTES
  } else if (tab_ == NOTES) {
    if (index < NOTE_ROWS) {
      toggleRecording();
    } else {
      openNote(index);
    }
    return;
#endif
  } else if (index == LATEST) {
    list =
        makeUniqueNoThrow<AudioListActivity>(renderer, mappedInput, Kind::Latest, 0, tr(STR_PODCAST_LATEST_EPISODES));
  } else if (index == DOWNLOADS) {
    list = makeUniqueNoThrow<AudioListActivity>(renderer, mappedInput, Kind::Downloads, 0, tr(STR_PODCAST_DOWNLOADS));
  } else {
    const int show = index - PODCAST_ROWS;
    if (show >= podcasts().showCount()) {
      updatePodcasts();
      return;
    }
    list = makeUniqueNoThrow<AudioListActivity>(renderer, mappedInput, Kind::Show, static_cast<uint32_t>(show),
                                                podcasts().show(show).rec.title);
  }
  if (!list) {
    LOG_ERR("AUDIO", "OOM: audio list");
    return;
  }
  startActivityForResult(std::move(list), [this](const ActivityResult&) { afterSubScreen(); });
}

void AudioHomeActivity::afterSubScreen() {
  audiomodel::refreshOpenBook();
  // What a sub screen fetched or deleted is read again.
  if (!audiomodel::booksRead()) load_[BOOKS] = Load::Waiting;
  requestUpdate();
}

void AudioHomeActivity::onRowLongPress(const int index) {
  app.clearTapFlash();
#if CROSSPOINT_VOICE_NOTES
  if (tab_ == NOTES && index >= NOTE_ROWS) {
    noteMenu(index);
    return;
  }
#endif
  if (tab_ == BOOKS) {
    if (index >= static_cast<int>(audiomodel::books().size())) return;
    const std::string path = audiomodel::books()[static_cast<size_t>(index)].path;
    const std::string title = audiomodel::books()[static_cast<size_t>(index)].title;
    const bool partial = audiomodel::books()[static_cast<size_t>(index)].partial();
    const char* options[] = {tr(STR_AUDIO_PLAY), tr(STR_AUDIO_CHAPTERS), tr(STR_DELETE), tr(STR_AUDIO_DOWNLOAD_REST)};
    popup.show(title.c_str(), options, partial ? 4 : 3, -1, [this, index, path, title](const int choice) {
      if (choice == 3) {
        auto transfer = makeUniqueNoThrow<AudioTransferActivity>(renderer, mappedInput, tr(STR_APP_AUDIOBOOKS),
                                                                 audiojobs::downloadRest(path));
        if (transfer) startActivityForResult(std::move(transfer), [this](const ActivityResult&) { afterSubScreen(); });
        return;
      }
      if (choice == 0) {
        openBook(index);
      } else if (choice == 1) {
        auto list = makeUniqueNoThrow<AudioListActivity>(renderer, mappedInput, AudioListActivity::Kind::Chapters, 0,
                                                         title, path);
        if (list) startActivityForResult(std::move(list), [this](const ActivityResult&) { afterSubScreen(); });
      } else if (choice == 2) {
        const char* sure[] = {tr(STR_CANCEL), tr(STR_DELETE)};
        popup.showMessage(tr(STR_AUDIO_DELETE_BOOK_TITLE), title.c_str(), tr(STR_AUDIO_DELETE_BOOK_BODY), sure, 2, -1,
                          [this, path](const int answer) {
                            if (answer != 1) return;
                            auto& player = audio::Player::get();
                            if (player.book() && path == player.book()->path()) player.stop();
                            audio::deleteBook(path.c_str());
                            audiomodel::invalidate();
                            load_[BOOKS] = Load::Waiting;
                          });
        requestUpdate();
      }
    });
    requestUpdate();
    return;
  }
  if (tab_ == PODCASTS && index >= PODCAST_ROWS) {
    const int show = index - PODCAST_ROWS;
    const int feed = show >= podcasts().showCount() ? waitingFeed(show - podcasts().showCount()) : -1;
    if (show >= podcasts().showCount() && feed < 0) return;
    const std::string url = feed >= 0 ? podcasts().feedUrl(feed) : podcasts().show(show).rec.feedUrl;
    const std::string title = feed >= 0 ? podcasts().feedName(feed) : podcasts().show(show).rec.title;
    const char* options[] = {tr(STR_PODCAST_UPDATE_ALL), tr(STR_PODCAST_UNSUBSCRIBE)};
    popup.show(title.c_str(), options, 2, -1, [this, url](const int choice) {
      if (choice == 0) {
        updatePodcasts();
      } else if (choice == 1) {
        RenderLock lock(*this);
        podcasts().removeFeed(url.c_str());
        podcasts().load();
      }
      requestUpdate();
    });
    requestUpdate();
    return;
  }
  activateIndex(index);
}

void AudioHomeActivity::onBackButton() { activityManager.goHome(); }

void AudioHomeActivity::drawChrome() {
  const auto& metrics = UITheme::getInstance().getMetrics();
  headerHits_ = BaseTheme::LibraryHeaderLayout();
  headerHits_.onAudio = true;
  GUI.drawLibraryHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight},
                        tr(STR_AUDIO), true, headerHits_);
}

int AudioHomeActivity::bottomBand() const { return GUI.segmentedFooterHeight(renderer); }

void AudioHomeActivity::drawBottomBand(const Rect& area) {
  const char* labels[TAB_COUNT] = {
      tr(STR_APP_MUSIC),
      tr(STR_AUDIO_TAB_BOOKS),
      tr(STR_APP_PODCASTS),
#if CROSSPOINT_VOICE_NOTES
      tr(STR_NOTES_TAB),
#endif
  };
  BaseTheme::SegmentedHeaderSpec spec;
  spec.labels = labels;
  spec.count = TAB_COUNT;
  spec.selected = tab_;
  spec.topDivider = true;
  GUI.drawSegmentedFooter(renderer, area, spec, footerHits_);
}

void AudioHomeActivity::drawEmpty(const Rect& area) {
  if (load_[tab_] != Load::Done) return;  // the status line says what is going on
  using Icon = BaseTheme::EmptyIcon;
  switch (tab_) {
    case MUSIC:
      GUI.drawEmptyState(renderer, area, Icon::Music, tr(STR_AUDIO_EMPTY_MUSIC), tr(STR_AUDIO_EMPTY_MUSIC_BODY));
      break;
    case BOOKS:
      GUI.drawEmptyState(renderer, area, Icon::Book, tr(STR_AUDIO_EMPTY_BOOKS), tr(STR_AUDIO_EMPTY_BOOKS_BODY));
      break;
    default:
      GUI.drawEmptyState(renderer, area, Icon::Podcast, tr(STR_AUDIO_EMPTY_PODCASTS),
                         tr(STR_AUDIO_EMPTY_PODCASTS_BODY));
      break;
  }
}

bool AudioHomeActivity::handleTap(const int x, const int y) {
  BaseTheme::LibraryHeaderLayout header;
  BaseTheme::SegmentedHeaderLayout footer;
  {
    RenderLock lock(*this);
    header = headerHits_;
    footer = footerHits_;
  }
  using audioui::contains;
  for (int i = 0; i < footer.count; ++i) {
    if (!contains(footer.segment[i], x, y)) continue;
    haptic_feedback::touchAction();
    selectTab(i);
    return true;
  }
  if (contains(header.frontlight, x, y)) {
    app.clearTapFlash();
    activityManager.pushActivity(std::make_unique<FrontlightPanelActivity>(renderer, mappedInput));
  } else if (contains(header.add, x, y)) {
    showAddSheet();
  } else if (contains(header.settings, x, y)) {
    app.clearTapFlash();
    auto settings = makeUniqueNoThrow<AudioSettingsActivity>(renderer, mappedInput);
    if (settings) startActivityForResult(std::move(settings), [this](const ActivityResult&) { requestUpdate(); });
  } else if (contains(header.audio, x, y)) {
    app.clearTapFlash();
    activityManager.goHome();
  } else {
    return false;
  }
  haptic_feedback::touchAction();
  return true;
}

// Up / Down walk the rows; before the first and after the last they go to the neighbouring tab's list, so that the
// keys alone reach every list.
void AudioHomeActivity::navigateButtons() {
  using B = MappedInputManager::Button;
  const int count = listCount();
  if (mappedInput.wasPressed(B::NavNext) && (count == 0 || nav.selected >= count - 1)) {
    selectTab((tab_ + 1) % TAB_COUNT);
    return;
  }
  if (mappedInput.wasPressed(B::NavPrevious) && (count == 0 || nav.selected <= 0)) {
    selectTab((tab_ + TAB_COUNT - 1) % TAB_COUNT);
    return;
  }
  AudioRowsActivity::navigateButtons();
}

void AudioHomeActivity::selectTab(const int tab) {
  if (tab == tab_) return;
  app.clearTapFlash();
  {
    RenderLock lock(*this);
    savedNav_[tab_] = nav;
    tab_ = tab;
    nav = savedNav_[tab];
    covers.clear();
  }
  lastTab_ = tab;
  requestUpdate();
}

void AudioHomeActivity::showAddSheet() {
  app.clearTapFlash();
#if CROSSPOINT_VOICE_NOTES
  if (tab_ == NOTES) {
    toggleRecording();
    return;
  }
#endif
  if (tab_ == MUSIC) {
    activityManager.goToFileTransfer();
    return;
  }
  if (tab_ == BOOKS) {
    const char* options[] = {tr(STR_AUDIO_FIND_AUDIOBOOKS), tr(STR_AUDIO_SEND_FILES)};
    popup.show(tr(STR_APP_AUDIOBOOKS), options, 2, -1, [this](const int choice) {
      if (choice == 0) {
        auto find = makeUniqueNoThrow<AudioFindActivity>(renderer, mappedInput, AudioFindActivity::What::Audiobooks);
        if (find) startActivityForResult(std::move(find), [this](const ActivityResult&) { afterSubScreen(); });
      } else if (choice == 1) {
        activityManager.goToFileTransfer();
      }
    });
  } else {
    const char* options[] = {tr(STR_PODCAST_FIND_PODCASTS), tr(STR_PODCAST_UPDATE_ALL), tr(STR_AUDIO_SEND_FILES)};
    popup.show(tr(STR_APP_PODCASTS), options, 3, -1, [this](const int choice) {
      if (choice == 0) {
        auto find = makeUniqueNoThrow<AudioFindActivity>(renderer, mappedInput, AudioFindActivity::What::Podcasts);
        if (find) startActivityForResult(std::move(find), [this](const ActivityResult&) { afterSubScreen(); });
      } else if (choice == 1) {
        updatePodcasts();
      } else if (choice == 2) {
        activityManager.goToFileTransfer();
      }
    });
  }
  requestUpdate();
}

void AudioHomeActivity::updatePodcasts() {
  auto transfer =
      makeUniqueNoThrow<AudioTransferActivity>(renderer, mappedInput, tr(STR_APP_PODCASTS), audiojobs::updateFeeds());
  if (!transfer) return;
  startActivityForResult(std::move(transfer), [this](const ActivityResult&) { requestUpdate(); });
}

void AudioHomeActivity::playerChanged() {
  if (tab_ == BOOKS) audiomodel::refreshOpenBook();
}

void AudioHomeActivity::loadMusic() {
  auto& lib = audio::MusicLibrary::get();
  if (load_[MUSIC] == Load::Waiting) {
    bool scan = false;
    {
      RenderLock lock(*this);
      scan = lib.checkForChanges() && lib.beginScan();
      if (!scan) lib.open();
    }
    load_[MUSIC] = scan ? Load::Scanning : Load::Done;
    statusAt_ = 0;
    if (!scan) requestUpdate();
    return;
  }
  bool more = false;
  {
    RenderLock lock(*this);
    more = lib.scanStep();
    if (!more) lib.open();
  }
  if (!more) {
    load_[MUSIC] = Load::Done;
    status(nullptr);
    requestUpdate();
  } else if (statusAt_ == 0 || millis() - statusAt_ >= STATUS_EVERY_MS) {
    statusAt_ = millis();
    char text[64];
    snprintf(text, sizeof(text), tr(STR_MUSIC_READING_FORMAT), lib.scanDone(), lib.scanTotal());
    status(text);
  }
}

void AudioHomeActivity::loadTab() {
  if (load_[tab_] == Load::Done) return;
  if (tab_ == MUSIC) {
    loadMusic();
    return;
  }
#if CROSSPOINT_VOICE_NOTES
  if (tab_ == NOTES) {
    std::vector<voice::Note> found;
    voice::list(found);
    {
      RenderLock lock(*this);
      notes_ = std::move(found);
    }
    load_[NOTES] = Load::Done;
    requestUpdate();
    return;
  }
#endif
  if (tab_ == BOOKS) {
    // Books already known are read in a moment; new ones take seconds each and show their count.
    struct Progress {
      AudioHomeActivity* self;
      uint32_t at;
    } p{this, millis()};
    audiomodel::readBooks(
        [](const int done, const int total, void* ctx) {
          auto* s = static_cast<Progress*>(ctx);
          if (millis() - s->at < STATUS_EVERY_MS / 3) return;
          s->at = millis() + 2 * STATUS_EVERY_MS / 3;
          char text[64];
          snprintf(text, sizeof(text), tr(STR_MUSIC_READING_FORMAT), done, total);
          s->self->status(text);
          s->self->requestUpdateAndWait();
        },
        &p);
    load_[BOOKS] = Load::Done;
    status(nullptr);
  } else {
    RenderLock lock(*this);
    podcasts().load();
    load_[PODCASTS] = Load::Done;
  }
  requestUpdate();
}

void AudioHomeActivity::work() {
  if (openPlayerFirst_) {
    openPlayerFirst_ = false;
    if (audio::Player::get().active()) {
      openPlayer();
      return;
    }
  }
#if CROSSPOINT_VOICE_NOTES
  workNotes();
#endif
  if (drawn_) loadTab();  // the first frame goes out before the card is read
}

void AudioHomeActivity::render(RenderLock&& lock) {
  AudioRowsActivity::render(std::move(lock));
  drawn_ = true;
}

#endif  // CROSSFADE_AUDIO

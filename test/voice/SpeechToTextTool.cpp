// Host check of src/voice/SpeechToText.cpp with the real models:
//   speech_to_text model.tnm words.tlm note.wav [...]
// Prints each note's text and the most working memory used (it must stay under WORK_BYTES).
#include <StdioFile.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "voice/SpeechToText.h"

namespace {

struct Blob {
  uint8_t* data = nullptr;
  size_t bytes = 0;
  explicit Blob(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    bytes = static_cast<size_t>(ftell(f));
    rewind(f);
    data = static_cast<uint8_t*>(aligned_alloc(16, (bytes + voice::MODEL_PADDING + 15) & ~size_t{15}));
    if (fread(data, 1, bytes, f) != bytes) bytes = 0;
    fclose(f);
  }
  ~Blob() { free(data); }
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  Blob model(argv[1]);
  Blob words(argv[2]);
  // Everything, the fast memory too, comes from the work block: the worst case on the reader.
  void* work = aligned_alloc(16, voice::WORK_BYTES);
  memset(work, 0xA5, voice::WORK_BYTES);
  voice::SpeechToText stt;
  if (!stt.load(model.data, model.bytes, words.data, words.bytes, work, voice::WORK_BYTES, {})) {
    fprintf(stderr, "models do not load\n");
    return 1;
  }
  int failed = 0;
  for (int i = 3; i < argc; ++i) {
    audio::StdioFile f(argv[i]);
    std::string text;
    if (!f.isOpen() || !stt.transcribe(f, text)) {
      fprintf(stderr, "%s: failed\n", argv[i]);
      failed = 1;
    }
    printf("%s\t%s\n", argv[i], text.c_str());
  }
  fprintf(stderr, "work memory: %zu of %zu bytes\n", stt.workPeak(), voice::WORK_BYTES);
  stt.unload();
  free(work);
  return failed;
}

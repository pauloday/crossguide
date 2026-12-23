#include <SDL.h>
#include <jni.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "HalDisplay.h"

// Defined in the simulator's HalDisplay.cpp.
void simulatorCopyPortraitPixels(uint32_t* out);

// The log goes to a file: write each line at once, so a crash does not lose it.
[[maybe_unused]] static const int lineBuffered = setvbuf(stdout, nullptr, _IOLBF, 0);

// Asks ReaderActivity to start the app again. The process ends in Java.
void simulatorRestartApp(const char* wakeReason) {
  auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
  auto* activity = static_cast<jobject>(SDL_AndroidGetActivity());
  jclass type = env->GetObjectClass(activity);
  jmethodID restart = env->GetMethodID(type, "restart", "(Ljava/lang/String;)V");
  env->CallVoidMethod(activity, restart, env->NewStringUTF(wakeReason));
  _exit(1);
}

// The current picture in panel pixels, ARGB, for "Share screenshot".
extern "C" JNIEXPORT jintArray JNICALL Java_com_crossguide_simulator_ReaderActivity_panelPixels(JNIEnv* env, jclass) {
  constexpr jsize COUNT = HalDisplay::DISPLAY_WIDTH * HalDisplay::DISPLAY_HEIGHT;
  std::vector<uint32_t> pixels(COUNT);
  simulatorCopyPortraitPixels(pixels.data());
  jintArray out = env->NewIntArray(COUNT);
  if (out) env->SetIntArrayRegion(out, 0, COUNT, reinterpret_cast<const jint*>(pixels.data()));
  return out;
}

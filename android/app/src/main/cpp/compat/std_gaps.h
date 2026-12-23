#pragma once

// Included before every C++ file. What the firmware uses that Android refuses,
// and standard library features the NDK's libc++ may lack; those step aside
// once libc++ has them.

#include <atomic>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <string>

#ifdef __ANDROID__
// Android ends an app that tries to set the phone's clock. Refuse it here, as a
// computer does for a normal user.
#include <sys/time.h>
#define settimeofday(tv, tz) (errno = EPERM, -1)
#endif

namespace std {

#ifndef __cpp_lib_atomic_ref
template <typename T>
class atomic_ref {
 public:
  explicit atomic_ref(T& value) : value_(value) {}
  T load(memory_order = memory_order_seq_cst) const { return __atomic_load_n(&value_, __ATOMIC_SEQ_CST); }
  void store(T v, memory_order = memory_order_seq_cst) const { __atomic_store_n(&value_, v, __ATOMIC_SEQ_CST); }
  T operator=(T v) const {
    store(v);
    return v;
  }
  operator T() const { return load(); }
  T fetch_add(T v) const { return __atomic_fetch_add(&value_, v, __ATOMIC_SEQ_CST); }
  T fetch_sub(T v) const { return __atomic_fetch_sub(&value_, v, __ATOMIC_SEQ_CST); }
  T operator++() const { return fetch_add(1) + 1; }
  T operator--() const { return fetch_sub(1) - 1; }
  T operator++(int) const { return fetch_add(1); }
  T operator--(int) const { return fetch_sub(1); }

 private:
  T& value_;
};
#endif

#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION < 200000
// Decimal numbers only, as CSS writes them.
inline from_chars_result from_chars(const char* first, const char* last, float& out) {
  const char* end = first;
  if (end < last && *end == '-') ++end;
  while (end < last && ((*end >= '0' && *end <= '9') || *end == '.' || *end == 'e' || *end == 'E' ||
                        ((*end == '-' || *end == '+') && (end[-1] == 'e' || end[-1] == 'E')))) {
    ++end;
  }
  const string text(first, end);
  char* parsed = nullptr;
  errno = 0;
  const float value = strtof(text.c_str(), &parsed);
  if (parsed == text.c_str()) return {first, errc::invalid_argument};
  const char* stop = first + (parsed - text.c_str());
  if (errno == ERANGE) return {stop, errc::result_out_of_range};
  out = value;
  return {stop, errc{}};
}
#endif

}  // namespace std

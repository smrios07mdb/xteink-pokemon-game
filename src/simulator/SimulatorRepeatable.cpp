#ifdef SIMULATOR
// Holds the simulator's date and time still and fixes its dice, so
// scripts/extras/screens.py gets the same pictures on every run, on macOS and
// on Linux. Off unless CROSSINK_SIMULATOR_FIXED_TIME is set to a Unix time in
// seconds.
//
// The simulator library's clock (HalClock) reads time() and its random() reads
// rand(). A program's own definitions are used instead of the C library's.
// Durations and timers use millis(), which keeps running.

#include <sys/time.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <ctime>

#ifndef __THROW
#define __THROW
#endif

namespace {
// nullptr when off.
const char* fixedTime() {
  static const char* const value = std::getenv("CROSSINK_SIMULATOR_FIXED_TIME");
  return value != nullptr && *value != '\0' ? value : nullptr;
}
}  // namespace

extern "C" time_t time(time_t* out) __THROW {
  time_t now = 0;
  if (const char* const fixed = fixedTime()) {
    now = static_cast<time_t>(std::strtoll(fixed, nullptr, 10));
  } else {
    timeval wall{};
    gettimeofday(&wall, nullptr);
    now = wall.tv_sec;
  }
  if (out != nullptr) *out = now;
  return now;
}

extern "C" int rand(void) __THROW {
  static_assert(RAND_MAX == 0x7FFFFFFF);
  if (fixedTime() == nullptr) return static_cast<int>(::random());  // 0..RAND_MAX, like the C library's rand()
  // splitmix32: C libraries differ in their own sequence, so this one is ours.
  static std::atomic<uint32_t> counter{0};
  uint32_t mixed = counter.fetch_add(0x9E3779B9U) + 0x9E3779B9U;
  mixed = (mixed ^ (mixed >> 16U)) * 0x21F0AAADU;
  mixed = (mixed ^ (mixed >> 15U)) * 0x735A2D97U;
  return static_cast<int>((mixed ^ (mixed >> 15U)) >> 1U);
}
#endif

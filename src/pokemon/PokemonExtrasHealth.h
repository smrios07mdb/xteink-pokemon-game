#pragma once

#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include <cstddef>
#include <cstdint>

namespace pokemon {

// Stack and heap room, measured on the reader itself: no host test or simulator
// run can see a stack overflow. /.crosspoint/extras-health.txt is a plain text
// log, not a save file. Nothing reads it back, and it may be deleted any time.
constexpr const char* EXTRAS_HEALTH_PATH = "/.crosspoint/extras-health.txt";
constexpr size_t EXTRAS_HEALTH_MAX_BYTES = 4096;

struct ExtrasHealth {
  const char* event = "";             // what had just finished
  const char* task = "";              // the task that ran it
  uint32_t stackFreeBytes = 0;        // least stack that task ever had left this boot
  uint32_t screenStackFreeBytes = 0;  // the same for the task that draws the screen
  uint32_t heapLowBytes = 0;          // least free internal heap this boot
};

// Appends one line. False if it could not be written, and once the line would
// take the file past EXTRAS_HEALTH_MAX_BYTES (existing lines are kept).
bool appendExtrasHealth(const ExtrasHealth& health);

// Logs the current numbers, and appends them to the file the first time each
// task calls this after a restart. Best effort: a failure changes nothing for
// the caller. Does nothing in the simulator and in host tests.
#if !defined(SIMULATOR) && !defined(POKEMON_SERVICE_HOST_TEST)
void noteExtrasHealth(const char* event);
#else
inline void noteExtrasHealth(const char*) {}
#endif

}  // namespace pokemon

#endif

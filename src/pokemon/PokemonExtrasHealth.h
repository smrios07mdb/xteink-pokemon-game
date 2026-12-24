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

// One task's line in the file for this boot. It holds the lowest numbers so far.
struct ExtrasHealthLine {
  bool written = false;
  uint32_t offset = 0;  // where the line starts in the file
  ExtrasHealth lowest{};
};

// Adds the line, or rewrites it in place once a number is lower than the line
// says. Its event is then the one that measured the new low. False if the file
// could not be written, or a new line would take it past EXTRAS_HEALTH_MAX_BYTES
// (existing lines are kept). `line` changes only when the file did.
bool saveExtrasHealth(ExtrasHealthLine& line, const ExtrasHealth& health);

// Logs the current numbers and keeps this boot's lowest ones in the file, one
// line per task. Best effort: a failure changes nothing for the caller, and the
// next call tries again. Does nothing in the simulator and in host tests.
#if !defined(SIMULATOR) && !defined(POKEMON_SERVICE_HOST_TEST)
void noteExtrasHealth(const char* event);
#else
inline void noteExtrasHealth(const char*) {}
#endif

}  // namespace pokemon

#endif

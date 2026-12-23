// The file part of the health log: one line per task per boot that holds the
// lowest numbers, in a file that never passes its cap.

#include <HalStorage.h>

#include <cstdio>
#include <string>

#include "pokemon/PokemonExtrasHealth.h"

namespace {

int failures = 0;

#define CHECK(condition)                                                                \
  do {                                                                                  \
    if (!(condition)) {                                                                 \
      std::fprintf(stderr, "%s:%d check failed: %s\n", __FILE__, __LINE__, #condition); \
      ++failures;                                                                       \
    }                                                                                   \
  } while (false)

std::string readLog() {
  FsFile file = Storage.open(pokemon::EXTRAS_HEALTH_PATH, O_RDONLY);
  if (!file) return {};
  std::string text(static_cast<size_t>(file.fileSize64()), '\0');
  if (!text.empty()) file.read(text.data(), text.size());
  return text;
}

using pokemon::ExtrasHealthLine;
using pokemon::saveExtrasHealth;

const pokemon::ExtrasHealth READING{"Reading checkpoint", "loopTask", 5120, 9000, 41000};
const std::string READING_LINE =
    "Reading checkpoint   : task loopTask        stack free    5120, screen task stack free    9000, "
    "internal heap low   41000\n";

void aLowerMeasurementRewritesTheLineOfThisBoot() {
  Storage.clear();
  ExtrasHealthLine earlierBoot;
  CHECK(saveExtrasHealth(earlierBoot, READING));
  ExtrasHealthLine thisBoot;
  CHECK(saveExtrasHealth(thisBoot, READING));
  CHECK(readLog() == READING_LINE + READING_LINE);

  // The screen needs more of both stacks; the heap low is not lower.
  CHECK(saveExtrasHealth(thisBoot, {"Pokemon screen closed", "loopTask", 900, 8000, 42000}));
  const std::string lowest =
      "Pokemon screen closed: task loopTask        stack free     900, screen task stack free    8000, "
      "internal heap low   41000\n";
  CHECK(readLog() == READING_LINE + lowest);

  // Nothing lower: the line stays as it is, without a write.
  Storage.setFailWritableOpen(true);
  CHECK(saveExtrasHealth(thisBoot, READING));
  Storage.setFailWritableOpen(false);
  CHECK(readLog() == READING_LINE + lowest);
}

void theFileStopsAtItsCapAndKeepsItsLines() {
  Storage.clear();
  size_t lines = 0;
  ExtrasHealthLine last;
  while (lines < 1000) {
    ExtrasHealthLine next;
    if (!saveExtrasHealth(next, READING)) break;
    last = next;
    ++lines;
  }
  const std::string full = readLog();
  CHECK(lines == pokemon::EXTRAS_HEALTH_MAX_BYTES / READING_LINE.size());
  CHECK(full.size() == lines * READING_LINE.size());

  // The newest line can still go lower in a full file.
  CHECK(saveExtrasHealth(last, {"Reading checkpoint", "loopTask", 5119, 9000, 41000}));
  CHECK(readLog().size() == full.size());
  CHECK(readLog() != full);
}

void aFailedWriteIsReportedAndTriedAgain() {
  Storage.clear();
  ExtrasHealthLine line;
  Storage.setFailWritableOpen(true);
  CHECK(!saveExtrasHealth(line, READING));
  Storage.setFailWritableOpen(false);
  CHECK(saveExtrasHealth(line, READING));
  CHECK(readLog() == READING_LINE);
}

void aDeletedFileStartsAgain() {
  Storage.clear();
  ExtrasHealthLine line;
  CHECK(saveExtrasHealth(line, READING));
  CHECK(saveExtrasHealth(line = ExtrasHealthLine{}, READING));  // second line
  CHECK(Storage.remove(pokemon::EXTRAS_HEALTH_PATH));
  CHECK(saveExtrasHealth(line, {"Reading checkpoint", "loopTask", 5000, 9000, 41000}));
  CHECK(readLog().size() == READING_LINE.size());
}

}  // namespace

int main() {
  aLowerMeasurementRewritesTheLineOfThisBoot();
  theFileStopsAtItsCapAndKeepsItsLines();
  aFailedWriteIsReportedAndTriedAgain();
  aDeletedFileStartsAgain();
  if (failures == 0) std::printf("PokemonExtrasHealthTest: all checks passed\n");
  return failures == 0 ? 0 : 1;
}

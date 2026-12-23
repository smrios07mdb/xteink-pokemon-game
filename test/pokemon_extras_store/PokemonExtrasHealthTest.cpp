// The file part of the health log: lines are appended, and the file never passes its cap.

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

const pokemon::ExtrasHealth SAMPLE{"Reading checkpoint", "loopTask", 5120, 9000, 41000};
const std::string LINE =
    "Reading checkpoint: task loopTask stack free 5120, screen task stack free 9000, internal heap low 41000\n";

void linesAreAppended() {
  Storage.clear();
  CHECK(pokemon::appendExtrasHealth(SAMPLE));
  CHECK(readLog() == LINE);
  CHECK(pokemon::appendExtrasHealth(SAMPLE));
  CHECK(readLog() == LINE + LINE);
}

void theFileStopsAtItsCapAndKeepsItsLines() {
  Storage.clear();
  size_t lines = 0;
  while (lines < 1000 && pokemon::appendExtrasHealth(SAMPLE)) ++lines;
  const std::string full = readLog();
  CHECK(lines == pokemon::EXTRAS_HEALTH_MAX_BYTES / LINE.size());
  CHECK(full.size() == lines * LINE.size());
  CHECK(!pokemon::appendExtrasHealth(SAMPLE));
  CHECK(readLog() == full);
}

void aCardThatCannotBeWrittenIsReported() {
  Storage.clear();
  Storage.setFailWritableOpen(true);
  CHECK(!pokemon::appendExtrasHealth(SAMPLE));
  Storage.setFailWritableOpen(false);
  CHECK(pokemon::appendExtrasHealth(SAMPLE));
}

}  // namespace

int main() {
  linesAreAppended();
  theFileStopsAtItsCapAndKeepsItsLines();
  aCardThatCannotBeWrittenIsReported();
  if (failures == 0) std::printf("PokemonExtrasHealthTest: all checks passed\n");
  return failures == 0 ? 0 : 1;
}

// These rules once kept a full copy of the 1.6 KB state on the stack to compare
// or undo with. They now track single fields; the answers must stay the same as
// comparing the whole state before and after.

#include <cstdio>
#include <random>
#include <vector>

#include "PokemonCrc32.h"
#include "PokemonExtras.h"
#include "PokemonExtrasCodec.h"
#include "PokemonExtrasKindle.h"
#include "PokemonExtrasQuests.h"

namespace {

using namespace pokemon;
using namespace pokemon::extras;

int failures = 0;

#define CHECK(condition)                                                                \
  do {                                                                                  \
    if (!(condition)) {                                                                 \
      std::fprintf(stderr, "%s:%d check failed: %s\n", __FILE__, __LINE__, #condition); \
      ++failures;                                                                       \
    }                                                                                   \
  } while (false)

void aKindleMarkReportsExactlyWhetherTheStateChanged() {
  std::mt19937 random(1);
  ExtrasState state{};
  size_t unchanged = 0;
  for (int step = 0; step < 20000; ++step) {
    const ExtrasState before = state;
    // Few ids at first, then more than fit, so marks repeat, append and drop out.
    const uint32_t hash = 1U + random() % (step < 5000 ? 3U : 80U);
    const bool changed = raiseKindleMark(state, hash, static_cast<uint16_t>(random() % 1200U));
    CHECK(changed == !(state == before));
    CHECK(validateExtrasState(state));
    if (!changed) ++unchanged;
  }
  CHECK(unchanged > 0);

  // A file may hold one document twice; the first one is found.
  ExtrasState twice{};
  twice.kindleMarkCount = 2;
  twice.kindleMarks[0] = {7, 500};
  twice.kindleMarks[1] = {7, 500};
  const ExtrasState before = twice;
  CHECK(!raiseKindleMark(twice, 7, 500));
  CHECK(twice == before);
}

void dailyQuestsReportExactlyWhetherTheStateChanged() {
  std::mt19937 random(2);
  ExtrasState state{};
  seedRandom(state, 3);
  size_t unchanged = 0;
  uint32_t today = 100;
  for (int step = 0; step < 20000; ++step) {
    const ExtrasState before = state;
    if (random() % 8U == 0) ++today;
    QuestClock clock{};
    clock.clockValid = random() % 4U != 0;
    clock.todayIndex = today;
    QuestRewards expired{};
    const uint16_t minutes = static_cast<uint16_t>(random() % 3U * 10U);
    CHECK(updateDailyQuests(state, clock, random() % 2U == 0, minutes, expired) == !(state == before));
    CHECK(validateExtrasState(state));
    if (state == before) ++unchanged;
  }
  CHECK(unchanged > 0);
}

void aSignedFileWithAnInvalidStateLeavesTheOutputAlone() {
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(ExtrasState{}, 5, bytes));
  constexpr size_t EGG_FLAGS_OFFSET = EXTRAS_HEADER_BYTES + 9;
  bytes[EGG_FLAGS_OFFSET] = 0xFF;
  const size_t crcOffset = bytes.size() - EXTRAS_CRC_BYTES;
  const uint32_t crc = updatePokemonCrc32(0xFFFFFFFFU, bytes.data(), crcOffset) ^ 0xFFFFFFFFU;
  for (size_t index = 0; index < 4; ++index) bytes[crcOffset + index] = static_cast<uint8_t>(crc >> (8U * index));

  ExtrasState output{};
  output.ribbonCount = 9;
  const ExtrasState before = output;
  uint32_t sequence = 77;
  CHECK(decodeExtrasFile(bytes.data(), bytes.size(), output, sequence) == DecodeStatus::Invalid);
  CHECK(output == before);
  CHECK(sequence == 77);
}

void clearingGivesTheEmptyState() {
  ExtrasState state{};
  state.featureMask = 0;
  state.rngState = 5;
  state.safariBookHashes.fill(1);
  clearExtrasState(state);
  CHECK(state == ExtrasState{});
}

}  // namespace

int main() {
  aKindleMarkReportsExactlyWhetherTheStateChanged();
  dailyQuestsReportExactlyWhetherTheStateChanged();
  aSignedFileWithAnInvalidStateLeavesTheOutputAlone();
  clearingGivesTheEmptyState();
  if (failures == 0) std::printf("PokemonExtrasInPlaceTest: all checks passed\n");
  return failures == 0 ? 0 : 1;
}

// The simulator has no real task stacks, so it leaves this file out.
#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS) && !defined(SIMULATOR)

#include "PokemonExtrasHealth.h"

#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>

#if !defined(POKEMON_SERVICE_HOST_TEST)
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <array>

#include "activities/Activity.h"
#include "activities/ActivityManager.h"
#endif

namespace pokemon {

namespace {

// Every line has the same length, so that a later one fits exactly over it.
constexpr size_t LINE_BYTES = 122;

bool formatLine(const ExtrasHealth& health, char (&text)[LINE_BYTES + 1]) {
  const int length = std::snprintf(
      text, sizeof(text), "%-21s: task %-15s stack free %7lu, screen task stack free %7lu, internal heap low %7lu\n",
      health.event, health.task, static_cast<unsigned long>(health.stackFreeBytes),
      static_cast<unsigned long>(health.screenStackFreeBytes), static_cast<unsigned long>(health.heapLowBytes));
  return length == static_cast<int>(LINE_BYTES);
}

}  // namespace

bool saveExtrasHealth(ExtrasHealthLine& line, const ExtrasHealth& health) {
  ExtrasHealth lowest = health;
  if (line.written) {
    const ExtrasHealth& known = line.lowest;
    if (health.stackFreeBytes >= known.stackFreeBytes && health.screenStackFreeBytes >= known.screenStackFreeBytes &&
        health.heapLowBytes >= known.heapLowBytes) {
      return true;
    }
    lowest.stackFreeBytes = std::min(health.stackFreeBytes, known.stackFreeBytes);
    lowest.screenStackFreeBytes = std::min(health.screenStackFreeBytes, known.screenStackFreeBytes);
    lowest.heapLowBytes = std::min(health.heapLowBytes, known.heapLowBytes);
  }
  char text[LINE_BYTES + 1];
  if (!formatLine(lowest, text)) return false;

  if (!Storage.ensureDirectoryExists("/.crosspoint")) return false;
  FsFile file = Storage.open(EXTRAS_HEALTH_PATH, O_WRONLY | O_CREAT);
  if (!file) return false;
  const uint64_t size = file.fileSize64();
  // A file that no longer reaches the line was deleted since: start a new line.
  const uint64_t offset = line.written && line.offset + LINE_BYTES <= size ? line.offset : size;
  const bool saved = offset + LINE_BYTES <= EXTRAS_HEALTH_MAX_BYTES && file.seek(static_cast<size_t>(offset)) &&
                     file.write(text, LINE_BYTES) == LINE_BYTES;
  if (!file.close() || !saved) return false;
  line.written = true;
  line.offset = static_cast<uint32_t>(offset);
  line.lowest = lowest;
  return true;
}

#if !defined(POKEMON_SERVICE_HOST_TEST)
void noteExtrasHealth(const char* event) {
  const TaskHandle_t task = xTaskGetCurrentTaskHandle();
  ExtrasHealth health{};
  health.event = event;
  health.task = pcTaskGetName(task);
  // ESP-IDF counts stack in bytes, not words.
  health.stackFreeBytes = uxTaskGetStackHighWaterMark(nullptr);
  health.screenStackFreeBytes = uxTaskGetStackHighWaterMark(activityManager.screenTask());
  health.heapLowBytes = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  LOG_INF("PokemonExtras", "%s: task %s stack free %lu, screen task stack free %lu, internal heap low %lu",
          health.event, health.task, static_cast<unsigned long>(health.stackFreeBytes),
          static_cast<unsigned long>(health.screenStackFreeBytes), static_cast<unsigned long>(health.heapLowBytes));

  // Both callers run on the loop task today; the other places are spare.
  struct TaskLine {
    TaskHandle_t task = nullptr;
    ExtrasHealthLine line{};
  };
  static std::array<TaskLine, 4> lines{};
  for (TaskLine& entry : lines) {
    if (entry.task != nullptr && entry.task != task) continue;
    entry.task = task;
    if (!saveExtrasHealth(entry.line, health)) LOG_ERR("PokemonExtras", "Did not write %s", EXTRAS_HEALTH_PATH);
    return;
  }
}
#endif

}  // namespace pokemon

#endif

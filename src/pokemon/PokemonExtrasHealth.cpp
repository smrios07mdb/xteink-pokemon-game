// The simulator has no real task stacks, so it leaves this file out.
#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS) && !defined(SIMULATOR)

#include "PokemonExtrasHealth.h"

#include <HalStorage.h>
#include <Logging.h>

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

bool appendExtrasHealth(const ExtrasHealth& health) {
  char line[160];
  const int length = std::snprintf(
      line, sizeof(line), "%s: task %s stack free %lu, screen task stack free %lu, internal heap low %lu\n",
      health.event, health.task, static_cast<unsigned long>(health.stackFreeBytes),
      static_cast<unsigned long>(health.screenStackFreeBytes), static_cast<unsigned long>(health.heapLowBytes));
  if (length <= 0 || static_cast<size_t>(length) >= sizeof(line)) return false;
  const size_t size = static_cast<size_t>(length);

  if (!Storage.ensureDirectoryExists("/.crosspoint")) return false;
  FsFile file = Storage.open(EXTRAS_HEALTH_PATH, O_WRONLY | O_CREAT);
  if (!file) return false;
  const uint64_t existing = file.fileSize64();
  const bool written = existing + size <= EXTRAS_HEALTH_MAX_BYTES && file.seek(static_cast<size_t>(existing)) &&
                       file.write(line, size) == size;
  return file.close() && written;
}

#if !defined(POKEMON_SERVICE_HOST_TEST)
void noteExtrasHealth(const char* event) {
  const TaskHandle_t task = xTaskGetCurrentTaskHandle();
  const TaskHandle_t screenTask = activityManager.screenTask();
  ExtrasHealth health{};
  health.event = event;
  health.task = pcTaskGetName(task);
  // ESP-IDF counts stack in bytes, not words.
  health.stackFreeBytes = uxTaskGetStackHighWaterMark(nullptr);
  health.screenStackFreeBytes = screenTask != nullptr ? uxTaskGetStackHighWaterMark(screenTask) : 0;
  health.heapLowBytes = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  LOG_INF("PokemonExtras", "%s: task %s stack free %lu, screen task stack free %lu, internal heap low %lu",
          health.event, health.task, static_cast<unsigned long>(health.stackFreeBytes),
          static_cast<unsigned long>(health.screenStackFreeBytes), static_cast<unsigned long>(health.heapLowBytes));

  // One file line per task per boot. Tried once: a full or missing card is not
  // retried at every checkpoint. Both callers run on the loop task today.
  static std::array<TaskHandle_t, 4> written{};
  for (TaskHandle_t& slot : written) {
    if (slot == task) return;
    if (slot != nullptr) continue;
    slot = task;
    if (!appendExtrasHealth(health)) LOG_ERR("PokemonExtras", "Did not write %s", EXTRAS_HEALTH_PATH);
    return;
  }
}
#endif

}  // namespace pokemon

#endif

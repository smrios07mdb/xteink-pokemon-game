#pragma once

#include "I18nKeys.h"
#include "activities/Activity.h"
#include "activities/ScreenTransitionRefresh.h"
#include "network/OtaUpdater.h"

class OtaUpdateActivity : public Activity {
#ifdef SIMULATOR
  friend struct ScreenCalibrationSmokeTest;
#endif
  enum State {
    WIFI_SELECTION,
    CHECKING_FOR_UPDATE,
    WAITING_CONFIRMATION,
#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)
    ASKING_WITHOUT_SAVE_COPY,  // Extras: only the header, behind the question
#endif
    UPDATE_IN_PROGRESS,
    NO_UPDATE,
    FAILED,
    FINISHED,
    SHUTTING_DOWN
  };

  // Can't initialize this to 0 or the first render doesn't happen
  static constexpr unsigned int UNINITIALIZED_PERCENTAGE = 111;

  State state = WIFI_SELECTION;
  ScreenTransitionRefresh screenTransitionRefresh;
  unsigned int lastUpdaterPercentage = UNINITIALIZED_PERCENTAGE;
  StrId failureMessage = StrId::STR_UPDATE_FAILED;
  OtaUpdater updater;

  void onWifiSelectionComplete(bool success);
  void runUpdateInstall();
#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)
  // Extras: set by a Yes to "Update anyway?", for one update.
  bool updateWithoutSaveCopy = false;
  void askUpdateWithoutSaveCopy();
#endif

 public:
  explicit OtaUpdateActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("OtaUpdate", renderer, mappedInput), updater() {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return state == CHECKING_FOR_UPDATE || state == UPDATE_IN_PROGRESS; }
  bool skipLoopDelay() override { return true; }  // Prevent power-saving mode
};

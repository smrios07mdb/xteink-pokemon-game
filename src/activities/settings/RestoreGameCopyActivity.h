#pragma once

#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include <FreeInkApp.h>
#include <FreeInkUIGfxRenderer.h>

#include <atomic>
#include <string>
#include <vector>

#include "activities/Activity.h"
#include "pokemon/PokemonExtrasSaveCopy.h"
#include "util/ButtonNavigator.h"

// Extras: Settings > System > Restore game copy. Lists the copies of the game on
// the card, asks, and puts the picked one back (restorePokemonSave()).
//
// Once a file of the game was written, every way out restarts the reader: the
// running game still holds the old save in memory and would write it back.
class RestoreGameCopyActivity final : public Activity {
 public:
  RestoreGameCopyActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return state == State::RESTORING || state == State::RESTORED; }
  bool skipLoopDelay() override { return state == State::RESTORING; }

 private:
  enum class State { LIST, RESTORING, RESTORED, FAILED };

  struct Row {
    std::string label;
    std::string version;
    std::string folder;
  };

  using UiApp = freeink::ui::FreeInkApp<20, 4>;

  State state = State::LIST;
  std::vector<Row> rows;
  bool listFailed = false;
  bool restartNeeded = false;
  bool ignoreNextConfirmRelease = false;
  std::string errorMessage;

  freeink::ui::GfxRendererTarget uiTarget;
  UiApp app;
  std::atomic<bool> uiReady{false};
  ButtonNavigator buttonNavigator;
  int selectedIndex = 0;
  int topIndex = 0;
  int visibleRows = 1;

  static void listScreen(UiApp::ScreenType& screen, void* user);
  static void onRowEvent(const freeink::ui::ActionEvent& event, void* user);
  void buildListScreen(UiApp::ScreenType& screen);
  void loadRows();
  void ask();
  void restore(const std::string& folder);
  void loopList();
  bool showsList() const { return state == State::LIST && !rows.empty(); }
};

#endif

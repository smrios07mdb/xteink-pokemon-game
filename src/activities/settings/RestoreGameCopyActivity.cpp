#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include "RestoreGameCopyActivity.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <utility>

#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "fontIds.h"

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId ACTION_ROW = 1;

// "2026-12-24 09:05", or "Copy 12" for one made without a clock.
std::string copyLabel(const pokemon::SaveCopy& copy) {
  char text[48];
  if (copy.dated) {
    std::snprintf(text, sizeof(text), "%04u-%02u-%02u %02u:%02u", static_cast<unsigned>(copy.time.year),
                  static_cast<unsigned>(copy.time.month), static_cast<unsigned>(copy.time.day),
                  static_cast<unsigned>(copy.time.hour), static_cast<unsigned>(copy.time.minute));
  } else {
    std::snprintf(text, sizeof(text), tr(STR_POKEMON_RESTORE_COPY_NUMBER), static_cast<unsigned long>(copy.number));
  }
  return text;
}

// "2026-12-24 09:05, 2026-12-25 10:00"
std::string copyLabels(const std::vector<pokemon::SaveCopy>& copies) {
  std::string text;
  for (const pokemon::SaveCopy& copy : copies) {
    if (!text.empty()) text += ", ";
    text += copyLabel(copy);
  }
  return text;
}
}  // namespace

RestoreGameCopyActivity::RestoreGameCopyActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : Activity("RestoreGameCopy", renderer, mappedInput),
      uiTarget(makeUiTarget(renderer)),
      app(uiTarget, uiTarget.deviceContext()) {}

void RestoreGameCopyActivity::onEnter() {
  Activity::onEnter();
  // Only when the press that opened this screen is still down.
  ignoreNextConfirmRelease = mappedInput.isPressed(MappedInputManager::Button::Confirm);
  loadRows();
  applySharedUiTheme(app, uiTarget);
  app.on(ACTION_ROW, &RestoreGameCopyActivity::onRowEvent, this);
  app.setScreen(&RestoreGameCopyActivity::listScreen, this);
  requestUpdate();
}

void RestoreGameCopyActivity::onExit() {
  Activity::onExit();
  // Does nothing when the reader is going to sleep: waking up is a restart too.
  if (restartNeeded) silentRestart();
}

void RestoreGameCopyActivity::loadRows() {
  std::vector<pokemon::SaveCopy> copies;
  const bool listed = pokemon::listPokemonSaveCopies(copies);
  RenderLock lock(*this);
  listFailed = !listed;
  rows.clear();
  rows.reserve(copies.size());
  for (pokemon::SaveCopy& copy : copies) {
    rows.push_back({copyLabel(copy), std::move(copy.version), std::move(copy.folder)});
  }
  selectedIndex = 0;
  topIndex = 0;
  uiReady = false;
}

void RestoreGameCopyActivity::ask() {
  if (selectedIndex < 0 || selectedIndex >= static_cast<int>(rows.size())) return;
  requestUpdateAndWait();  // marks the picked copy behind the question
  auto question = std::make_unique<ConfirmationActivity>(renderer, mappedInput, tr(STR_POKEMON_RESTORE_COPY_CONFIRM),
                                                         "", /*ignoreInitialConfirmRelease=*/true);
  question->setOptionLabels(StrId::STR_NO, StrId::STR_YES);
  question->setCancelAsPrimary();
  startActivityForResult(std::move(question),
                         [this, folder = rows[selectedIndex].folder](const ActivityResult& result) {
                           if (result.isCancelled) {
                             requestUpdate();
                             return;
                           }
                           restore(folder);
                         });
}

void RestoreGameCopyActivity::restore(const std::string& folder) {
  {
    RenderLock lock(*this);
    state = State::RESTORING;
  }
  requestUpdateAndWait();

  const pokemon::SaveRestoreReport report = pokemon::restorePokemonSave(folder);
  using Result = pokemon::SaveRestoreResult;
  restartNeeded = report.result == Result::Restored || report.result == Result::FileFailed;
  {
    RenderLock lock(*this);
    state = report.result == Result::Restored ? State::RESTORED : State::FAILED;
    if (report.result == Result::CopyUnusable) {
      errorMessage = tr(STR_POKEMON_RESTORE_COPY_UNUSABLE);
    } else if (report.result == Result::CurrentGameNotSaved) {
      errorMessage = tr(STR_POKEMON_RESTORE_NOT_SAVED);
    } else if (report.result == Result::CardUnreadable) {
      errorMessage = tr(STR_POKEMON_RESTORE_CARD_UNREADABLE);
    } else if (report.result == Result::NoNoteLeft) {
      errorMessage = tr(STR_POKEMON_RESTORE_NO_NOTE_LEFT);
    } else if (report.result == Result::FileFailed) {
      char text[96];
      std::snprintf(text, sizeof(text), tr(STR_POKEMON_RESTORE_FILE_FAILED), report.failedFile.c_str());
      errorMessage = text;
      errorMessage += ' ';
      const bool noGameBefore = report.gameBefore.folder.empty();
      if (noGameBefore && report.gameLater.empty()) {
        errorMessage += tr(STR_POKEMON_RESTORE_TRY_AGAIN);
      } else {
        char goBack[384];  // room for a date for each later copy
        const std::string later = copyLabels(report.gameLater);
        if (noGameBefore) {
          std::snprintf(goBack, sizeof(goBack), tr(STR_POKEMON_RESTORE_FILES_KEPT), later.c_str());
        } else if (later.empty()) {
          std::snprintf(goBack, sizeof(goBack), tr(STR_POKEMON_RESTORE_GO_BACK), copyLabel(report.gameBefore).c_str());
        } else {
          std::snprintf(goBack, sizeof(goBack), tr(STR_POKEMON_RESTORE_GO_BACK_EITHER),
                        copyLabel(report.gameBefore).c_str(), later.c_str());
        }
        errorMessage += goBack;
      }
    }
  }
  requestUpdateAndWait();
  if (state == State::RESTORED) {
    delay(1500);
    silentRestart();
  }
}

void RestoreGameCopyActivity::onRowEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<RestoreGameCopyActivity*>(user);
  if (event.value < 0 || event.value >= static_cast<int>(self->rows.size())) return;
  self->selectedIndex = event.value;
  self->app.clearTapFlash();
  self->ask();
}

void RestoreGameCopyActivity::loop() {
  if (state == State::LIST) {
    loopList();
    return;
  }
  if (state != State::FAILED) return;
  int x = 0;
  int y = 0;
  if (TouchHeaderBackButton::wasTapped(mappedInput, renderer) ||
      mappedInput.wasPressed(MappedInputManager::Button::Back) ||
      mappedInput.wasPressed(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
    finish();  // onExit() restarts when a file was written
  }
}

void RestoreGameCopyActivity::loopList() {
  if (TouchHeaderBackButton::wasTapped(mappedInput, renderer) ||
      mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    // The release of the press that opened this screen.
    if (!std::exchange(ignoreNextConfirmRelease, false)) ask();
    return;
  }
  if (rows.empty()) return;

  if (uiReady) {
    const fui::InputSnapshot snap = touchSnapshotFrom(mappedInput);
    if (snap.touchPressed || snap.touchReleased) {
      const auto event = app.route(snap);
      if (app.invalidated()) requestUpdate();
      if (event) return;
    }
  }

  const int total = static_cast<int>(rows.size());
  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
    const int next = scrollListBy(topIndex, swipe == MappedInputManager::SwipeDir::Up ? visibleRows : -visibleRows,
                                  visibleRows, total);
    if (next != topIndex) {
      topIndex = next;
      requestUpdate();
    }
    return;
  }

  const auto moveTo = [this, total](const int next) {
    selectedIndex = next;
    topIndex = followListSelection(selectedIndex, topIndex, visibleRows, total);
    requestUpdate();
  };
  buttonNavigator.onNextRelease([&] { moveTo(ButtonNavigator::nextIndex(selectedIndex, total)); });
  buttonNavigator.onPreviousRelease([&] { moveTo(ButtonNavigator::previousIndex(selectedIndex, total)); });
  buttonNavigator.onNextContinuous([&] { moveTo(ButtonNavigator::nextPageIndex(selectedIndex, total, visibleRows)); });
  buttonNavigator.onPreviousContinuous(
      [&] { moveTo(ButtonNavigator::previousPageIndex(selectedIndex, total, visibleRows)); });
}

void RestoreGameCopyActivity::listScreen(UiApp::ScreenType& screen, void* user) {
  static_cast<RestoreGameCopyActivity*>(user)->buildListScreen(screen);
}

void RestoreGameCopyActivity::buildListScreen(UiApp::ScreenType& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  setUiContentMargin(screen, renderer,
                     fui::Insets{static_cast<int16_t>(TouchHeaderBackButton::contentTop(renderer, mappedInput)), 0,
                                 static_cast<int16_t>(UITheme::getButtonHintsReserve(renderer)), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  std::vector<fui::ListItem> items;
  items.reserve(rows.size());
  for (size_t index = 0; index < rows.size(); ++index) {
    fui::ListItem item;
    item.label = rows[index].label.c_str();
    item.value = rows[index].version.c_str();
    item.actionValue = static_cast<int16_t>(index);
    items.push_back(item);
  }
  fui::ListProps props;
  props.items = items.data();
  props.count = static_cast<uint16_t>(items.size());
  props.selectedIndex = static_cast<int16_t>(selectedIndex);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.valueInset = 8;
  props.labelText = screen.theme().bodyText;
  const int shown = configureUiList(props, screen.theme(), screen.body());
  visibleRows = std::max(shown, 1);
  topIndex = scrollListBy(topIndex, 0, visibleRows, static_cast<int>(rows.size()));
  props.topIndex = static_cast<uint16_t>(topIndex);
  screen.list(props);
}

void RestoreGameCopyActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const bool canLeave = state == State::LIST || state == State::FAILED;

  renderer.clearScreen();
  const Rect header = TouchHeaderBackButton::headerRect(renderer, mappedInput);
  if (canLeave && mappedInput.hasTouchHardware()) {
    TouchHeaderBackButton::draw(renderer, uiTarget, header, tr(STR_POKEMON_RESTORE_COPY), false);
  } else {
    GUI.drawHeader(renderer, header, tr(STR_POKEMON_RESTORE_COPY));
  }

  uiReady = false;
  if (showsList()) {
    renderUiApp(app, uiTarget);
    uiReady = true;
  } else {
    const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
    const int top = (pageHeight - lineHeight) / 2;
    const int below = top + lineHeight + metrics.verticalSpacing;
    const Rect textArea{metrics.contentSidePadding, 0, pageWidth - metrics.contentSidePadding * 2, pageHeight};
    const char* title = nullptr;
    const char* text = nullptr;
    if (state == State::LIST) {
      title = listFailed ? tr(STR_POKEMON_RESTORE_LIST_FAILED) : tr(STR_POKEMON_RESTORE_NO_COPIES);
      text = listFailed ? nullptr : tr(STR_POKEMON_RESTORE_NO_COPIES_HINT);
    } else if (state == State::RESTORING) {
      title = tr(STR_POKEMON_RESTORE_WORKING);
      text = tr(STR_FIRMWARE_UPDATE_DO_NOT_POWER_OFF);
    } else if (state == State::RESTORED) {
      title = tr(STR_POKEMON_RESTORE_DONE);
      text = tr(STR_RESTARTING_HINT);
    } else {
      title = tr(STR_POKEMON_RESTORE_FAILED);
      text = errorMessage.c_str();
    }
    UITheme::drawCenteredWrappedText(renderer, textArea, UI_10_FONT_ID, top, title, 1, true, EpdFontFamily::BOLD);
    if (text != nullptr) UITheme::drawCenteredWrappedText(renderer, textArea, UI_10_FONT_ID, below, text, 12);
  }

  if (canLeave) {
    const auto labels = showsList() ? mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_SELECT),
                                                            tr(STR_DIR_UP), tr(STR_DIR_DOWN))
                                    : mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer();
}

#endif

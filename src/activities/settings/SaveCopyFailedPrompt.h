#pragma once

#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include <memory>

#include "activities/util/ConfirmationActivity.h"

// Extras: asked by both firmware update screens when the game could not be
// copied first. No is the default; Back and a tap outside also mean No.
inline std::unique_ptr<Activity> makeSaveCopyFailedPrompt(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  auto prompt = std::make_unique<ConfirmationActivity>(renderer, mappedInput, tr(STR_POKEMON_SAVE_COPY_FAILED), "",
                                                       /*ignoreInitialConfirmRelease=*/true);
  prompt->setOptionLabels(StrId::STR_NO, StrId::STR_YES);
  prompt->setCancelAsPrimary();
  return prompt;
}

#endif

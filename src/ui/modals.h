#pragma once
#include "ui/app_state.h"

namespace kinetik::ui {
bool TryAppendAssetWithMismatchCheck(AppState& state, EntityId assetId, TickTime dropTick,
                                     int targetVideoTrack = -1, int targetAudioTrack = -1);
void OpenSpeedDurationModal(AppState& state, EntityId clipId);
void OpenAudioGainModal(AppState& state, EntityId clipId);
void DrawModals(AppState& state);
} // namespace kinetik::ui

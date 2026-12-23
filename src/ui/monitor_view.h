#pragma once
#include "render/gpu_compositor.h"
#include "ui/app_state.h"

namespace kinetik::ui {
void DrawMonitorView(AppState& state, GpuCompositor& compositor);
void DrawSourceMonitorView(AppState& state, GpuCompositor& compositor);
} // namespace kinetik::ui

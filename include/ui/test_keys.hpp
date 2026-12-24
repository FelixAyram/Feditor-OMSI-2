#pragma once
// While a UI test script runs (OMSI_UI_SCRIPT) the keys are the script's, not the keyboard's, and the editor counts as
// the window in front: a test behaves the same with the PC locked or in use. Otherwise these are the Windows calls.
// Included last in the files that read the keyboard directly.
#include <windows.h>

namespace omsi::ui {
[[nodiscard]] SHORT async_key(int vk);
[[nodiscard]] HWND front_window();
} // namespace omsi::ui

#define GetAsyncKeyState(vk) omsi::ui::async_key(vk)
#define GetForegroundWindow() omsi::ui::front_window()

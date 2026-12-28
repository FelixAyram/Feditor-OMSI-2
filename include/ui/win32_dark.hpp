#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace omsi::ui::dark {

// Dark mode for every native window of the process (title bars, menus, file dialogs, the old Win32 dialogs) and no
// white "not responding" ghost over a busy window. Call once, on the UI thread, before the first window.
void enable_process();

// Dark title bar in the editor's own colours (DWM) for a Win32 window.
void apply(HWND hwnd);
void round_corners(HWND hwnd);
// Center the window on the work area of its monitor.
void center(HWND hwnd);
// A cloaked window exists, has a size and can be drawn to, but the desktop does not show it yet.
void cloak(HWND hwnd, bool on);
// Over every other window, and with the keyboard where Windows allows it: after an update nobody clicked on this process, so
// SetForegroundWindow alone leaves it behind the others. In automated runs only that.
void to_front(HWND hwnd);
// Fills the window with the editor's background now: until something is drawn to a new window Windows shows it white
// (GLFW leaves WM_ERASEBKGND undone), also in the taskbar's previews.
void paint_now(HWND hwnd);

// MessageBoxW in the editor's palette: same arguments, same return values.
int message_box(HWND owner, const wchar_t* text, const wchar_t* title, UINT type);

// Paint handlers to call from a WndProc. Return true when handled.
bool handle_ctlcolor(UINT msg, WPARAM wp, LRESULT& out);
bool handle_erase(HWND hwnd, WPARAM wp, LRESULT& out);

HBRUSH bg_brush();
HBRUSH panel_brush();

} // namespace omsi::ui::dark

#pragma once
// Feditor's update check: at start-up the latest GitHub release of the project is looked up on a worker
// thread; when it is newer than this build the editor asks whether to update. Updating downloads the
// release zip, closes the editor, unpacks it over the install folder and opens the editor again.
// FEDITOR_NO_UPDATE_CHECK=1 turns the check off, and the one-time user count (FEDITOR_NO_COUNT=1: only that).
#include <string>

namespace omsi::updater {

inline constexpr const char* kRepo = "FelixAyram/Feditor-OMSI-2"; // owner/name on GitHub

enum class State { Idle, Checking, UpToDate, Available, Downloading, ReadyToRestart, Failed };

struct Status {
    State state = State::Idle;
    std::string latest;     // release tag without the leading 'v'
    std::string notes;      // release notes (first lines)
    std::string error;
    float progress = 0.f;   // download 0..1
};

void start_check();                 // once per run (no-op after the first call)
void check_again();                 // the editor left open for hours: asks GitHub again, every 3 h at most
// The user's choice, kept beside the .exe: a version that comes out while the editor is open is downloaded meanwhile. Off at first
[[nodiscard]] bool downloads_alone();
void set_downloads_alone(bool on);
[[nodiscard]] Status status();
void start_download_and_install();  // State::Available -> Downloading -> ReadyToRestart
// Runs the helper that waits for this process to exit, unpacks the downloaded release over the install
// folder and starts the editor again. The caller closes the editor right after.
bool launch_installer();
// Start-up, before the map picker: checks (a window only if it takes long), asks, downloads with a progress
// window and starts the installer. A newer version has to be installed to go
// on, but with no internet or after a failed try. True = the installer runs, or the user would not: the caller exits at once.
bool run_startup_update();
// Once after an update (never on a first install, never twice): the window of ui/news_window.hpp says what is new in
// kNewsVersion, the version its cards belong to (a build older than that says nothing).
// The version seen last is kept beside the .exe (feditor_version.txt).
inline constexpr const char* kNewsVersion = "1.49";
[[nodiscard]] bool news_pending();
void news_seen();                   // it is on the screen: not again for this version
// The thank-you after the first map made, updated or extended from a line, once for each version (feditor_gracias.txt, beside the .exe).
[[nodiscard]] bool map_thanks_pending();
void map_thanks_seen();
void dismiss();                     // "not now": no more prompts this run
[[nodiscard]] bool dismissed();

} // namespace omsi::updater

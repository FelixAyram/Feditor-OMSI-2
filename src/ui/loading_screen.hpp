#pragma once

#include <memory>
#include <string>

namespace omsi::ui {

struct LoadingCard;

// Start-up / update progress card. It lives on its own thread, so the bar keeps moving smoothly while the UI thread
// is busy; pump_messages() keeps the caller's own windows responsive during blocking work.
class LoadingScreen {
public:
    LoadingScreen() = default;
    ~LoadingScreen() { close(); }
    LoadingScreen(const LoadingScreen&) = delete;
    LoadingScreen& operator=(const LoadingScreen&) = delete;

    bool open(const wchar_t* title);
    void update(float fraction, const std::string& status_utf8);
    void close();
    void pump_messages();

private:
    std::shared_ptr<LoadingCard> card_;
};

} // namespace omsi::ui

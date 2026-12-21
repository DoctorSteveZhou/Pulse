#pragma once
#include "platform.hpp"
namespace pulse {
// All driver calls stay off the window thread. Messages only signal data availability.
class Sampler {
    HWND target{};
    HANDLE wake{}, stopEvent{}, handle{};
    SRWLOCK lock = SRWLOCK_INIT;
    Data latest{};
    uint64_t selected = 0;
    bool paused = false;
    static unsigned __stdcall entry(void*);
    void loop();
public:
    static constexpr UINT changed = WM_APP + 5;
    bool start(HWND hwnd);
    void setMode(bool asleep, uint64_t nic);
    Data read();
    void stop();
};
} // namespace pulse

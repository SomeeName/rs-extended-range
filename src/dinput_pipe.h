#pragma once
#include <windows.h>
#include <cstddef>

struct DIDEVICEOBJECTDATA;  // dinput.h

// The key pipe of background test driving: \\.\pipe\rsxr takes lines "k <DIK hex> <1 down|0 up>"
// (scripts/rsdrive.py) and overlay commands "o ..." (overlay/overlaycmd.h, tools/rsoverlay.py). The keys go into an
// injected keyboard state and event queue that the DirectInput wrapper (dinput_wrap.cpp) adds to the game's reads.

// Splits the bytes read from the pipe into lines. A '\r' is dropped. A line longer than the buffer is passed on in
// parts, and the byte that did not fit starts the next part.
class RsxrPipeLineSplitter {
public:
    // Calls onLine(const char*) for every complete line in data[0..len).
    template <class OnLine>
    void Feed(const char* data, size_t len, OnLine&& onLine) {
        for (size_t i = 0; i < len; ++i) {
            const char c = data[i];

            if (c == '\n') {
                Flush(onLine);
                continue;
            }

            if (n_ + 1 >= sizeof(line_)) {
                Flush(onLine);
            }

            if (c != '\r') {
                line_[n_++] = c;
            }
        }
    }

private:
    template <class OnLine>
    void Flush(OnLine& onLine) {
        line_[n_] = 0;
        n_ = 0;
        onLine(static_cast<const char*>(line_));
    }

    char line_[400] = {};
    size_t n_ = 0;
};

// Sets up the injected keyboard and starts the pipe thread, once per process. Later calls do nothing.
void RsxrDinputPipe_Start();
// ORs the injected key state into a keyboard GetDeviceState result of `cb` bytes.
void RsxrDinputPipe_OrKeys(void* data, DWORD cb);
// Appends queued injected events to out[used..cap) (only counts them when `out` is nullptr) and removes them from the
// queue unless `peek`. Returns the new count of events in `out`.
DWORD RsxrDinputPipe_ReadEvents(DIDEVICEOBJECTDATA* out, DWORD used, DWORD cap, bool peek);

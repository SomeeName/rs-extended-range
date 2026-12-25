#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>

struct DIDEVICEOBJECTDATA;  // dinput.h

// The key pipe for background test driving. \\.\pipe\rsxr takes key lines "k <DIK hex> <1 down|0 up>"
// and overlay commands "o ...". The keys are added to the game's DirectInput reads.

// Splits pipe bytes into lines and drops '\r'. A line longer than the buffer is passed on in parts.
class RsxrPipeLineSplitter {
public:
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

// Sets up the injected keyboard and starts the pipe thread, once per process.
void RsxrDinputPipe_Start();
// One injected key press or release. The pipe thread calls it for each key line.
void RsxrDinputPipe_Push(uint8_t dik, bool down);
// Adds the injected keys to a DirectInput keyboard state of cb bytes.
void RsxrDinputPipe_OrKeys(void* data, DWORD cb);
// Appends queued injected events to out[used..cap) and removes those unless `peek`. Like DirectInput, a null `out`
// counts all of them without a limit, and without `peek` also removes them. Returns the new event count.
DWORD RsxrDinputPipe_ReadEvents(DIDEVICEOBJECTDATA* out, DWORD used, DWORD cap, bool peek);

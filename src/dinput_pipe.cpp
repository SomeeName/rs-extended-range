#include "dinput_pipe.h"
#include "dinput_wrap.h"
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <deque>
#define DIRECTINPUT_VERSION 0x0800
#include "overlay/overlaycmd.h"
#include "platform/log.h"
#include <dinput.h>

bool RsxrDinput_ParseKeyLine(const char* line, uint8_t* dik, bool* down) {
    if (!line || *line != 'k') {
        return false;
    }

    const char* p = line + 1;
    auto number = [&](int base, unsigned long max, unsigned long* value) {
        while (std::isspace(static_cast<unsigned char>(*p))) {
            ++p;
        }

        if (*p == '-') {
            return false;
        }

        char* end = nullptr;

        errno = 0;
        const unsigned long n = std::strtoul(p, &end, base);
        if (end == p || errno == ERANGE || n > max) {
            return false;
        }

        p = end;
        *value = n;

        return true;
    };
    unsigned long code = 0, d = 0;
    if (!number(16, 0xFF, &code) || code == 0 || !number(10, 1, &d)) {
        return false;
    }

    while (std::isspace(static_cast<unsigned char>(*p))) {
        ++p;
    }

    if (*p) {
        return false;
    }

    *dik = uint8_t(code);
    *down = d != 0;

    return true;
}

namespace {
// Injected keyboard (background test driving): fed by the pipe thread, read by the game thread.
SRWLOCK g_lock = SRWLOCK_INIT;
uint8_t g_keys[256];  // current injected key state (0x80 = down)
DWORD g_seq;
constexpr size_t kMaxEvents = 256;

// Buffered events not yet read by GetDeviceData. Never freed, because the pipe thread runs until the process ends.
std::deque<DIDEVICEOBJECTDATA>& Events() {
    static auto* events = new std::deque<DIDEVICEOBJECTDATA>();

    return *events;
}

// Same-user only (default pipe security). Only started in background mode.
DWORD WINAPI PipeThread(LPVOID) {
    for (;;) {
        const HANDLE p = CreateNamedPipeW(L"\\\\.\\pipe\\rsxr", PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                          PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                          1, 0, 4096, 0, nullptr);

        if (p == INVALID_HANDLE_VALUE) {
            RsxrLog("dinput: cannot create the key pipe (%lu) - no injected keys", GetLastError());
            return 0;
        }

        if (ConnectNamedPipe(p, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) {
            char buf[512];
            DWORD got = 0;
            RsxrPipeLineSplitter lines;

            while (ReadFile(p, buf, sizeof(buf), &got, nullptr) && got) {
                lines.Feed(buf, got, [](const char* line) {
                    uint8_t dik;
                    bool down;

                    if (RsxrDinput_ParseKeyLine(line, &dik, &down)) {
                        RsxrDinputPipe_Push(dik, down);
                    } else if (line[0] == 'o' && line[1] == ' ') {
                        RsxrCmd_Post(line);
                    }
                });
            }
        }

        DisconnectNamedPipe(p);
        CloseHandle(p);
    }
}
}  // namespace

void RsxrDinputPipe_Start() {
    static bool started;

    if (!started) {
        started = true;
        const HANDLE t = CreateThread(nullptr, 0, PipeThread, nullptr, 0, nullptr);

        if (t) {
            CloseHandle(t);
        }
    }
}

void RsxrDinputPipe_Push(uint8_t dik, bool down) {
    AcquireSRWLockExclusive(&g_lock);
    g_keys[dik] = down ? 0x80 : 0;
    DIDEVICEOBJECTDATA e{};

    e.dwOfs = dik;
    e.dwData = down ? 0x80 : 0;
    e.dwTimeStamp = GetTickCount();
    e.dwSequence = ++g_seq;
    if (Events().size() < kMaxEvents) {
        Events().push_back(e);
    }
    ReleaseSRWLockExclusive(&g_lock);
}

void RsxrDinputPipe_OrKeys(void* data, DWORD cb) {
    AcquireSRWLockExclusive(&g_lock);

    for (DWORD i = 0; i < cb && i < 256; ++i) {
        static_cast<uint8_t*>(data)[i] |= g_keys[i];
    }

    ReleaseSRWLockExclusive(&g_lock);
}

DWORD RsxrDinputPipe_ReadEvents(DIDEVICEOBJECTDATA* out, DWORD used, DWORD cap, bool peek) {
    AcquireSRWLockExclusive(&g_lock);
    std::deque<DIDEVICEOBJECTDATA>& events = Events();
    size_t i = 0;

    for (; i < events.size() && (!out || used < cap); ++i, ++used) {
        if (out) {
            out[used] = events[i];
        }
    }

    if (!peek) {
        events.erase(events.begin(), events.begin() + std::ptrdiff_t(i));
    }
    ReleaseSRWLockExclusive(&g_lock);

    return used;
}

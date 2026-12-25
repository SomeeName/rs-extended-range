#pragma once
#include "platform/log.h"
#include <string>
#include <vector>

namespace rsxrtest {
inline std::vector<std::string>& LogLines() {
    static std::vector<std::string> v;

    return v;
}

// Collects the lines of RsxrLog in LogLines while it lives.
struct LogCapture {
    LogCapture() {
        LogLines().clear();
        RsxrLog_SetSink([](const char* msg) { LogLines().push_back(msg); });
    }

    ~LogCapture() { RsxrLog_SetSink(nullptr); }

    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    // How many lines contain `part`.
    int Count(const char* part) const {
        int n = 0;

        for (const std::string& line : LogLines()) {
            n += line.find(part) != std::string::npos;
        }

        return n;
    }
};
}  // namespace rsxrtest

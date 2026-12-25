#pragma once
#include <intrin.h>
#include <string>
#include <vector>

// Where the previous start's log is kept. "rsxr.log" becomes "rsxr.previous.log".
std::wstring RsxrLog_PreviousPath(const std::wstring& path);

// Opens and truncates the log file once. Later calls are ignored. The previous log is kept first, so a failed start's
// log survives one more start. With `redact`, every message loses the Windows user name, profile path and computer
// name before it reaches the file, the overlay or a test sink.
void RsxrLog_Open(const std::wstring& path, bool redact = true);
// printf-style line with a timestamp, cut to 1023 bytes. Wide text (%ls) is written as UTF-8. Thread-safe. Before
// RsxrLog_Open it reaches only the tail and the sink, without redaction.
void RsxrLog(const char* fmt, ...);
// One log line as written, "[sssssss.mmm] msg\n". Exposed for tests.
std::string RsxrLog_Format(unsigned ms, const char* msg);
// Tests also get every formatted message without timestamp and newline. nullptr turns it off.
using RsxrLogSink = void (*)(const char* msg);
void RsxrLog_SetSink(RsxrLogSink sink);
constexpr unsigned kRsxrLogTailLen = 240;
// The newest min(max, 200) lines, oldest first, into out[0..*got). A line longer than the buffer is cut and then has no
// newline. Returns the number of lines ever logged.
unsigned long RsxrLog_Tail(char (*out)[kRsxrLogTailLen], unsigned max, unsigned* got);

// Rate limit. True for the first `max` calls on a counter. Thread-safe. Give each limited line its own counter.
inline bool RsxrLog_Upto(volatile long* counter, long max) {
    return _InterlockedIncrement(counter) <= max;
}

// A once-only log line. True for the first call on a flag. Reset the flag to 0 to arm it again.
inline bool RsxrLog_Once(volatile long* flag) {
    return _InterlockedExchange(flag, 1) == 0;
}

// `text` as UTF-8, the encoding of the log.
std::string RsxrLog_Utf8(const std::wstring& text);

// What to hide in a log message. A name is listed as UTF-8, which wide text is written in, and as ANSI for text that
// was already narrow.
struct RsxrLogRedactor {
    std::vector<std::string> profiles;   // user profile path, e.g. "C:\Users\Name"          -> %USERPROFILE%
    std::vector<std::string> users;      // account name and profile folder name             -> <user>
    std::vector<std::string> computers;  // computer name                                    -> <pc>
};

// `msg` with every profile path, user name and computer name replaced, in one left-to-right pass. Case-insensitive,
// '/' equals '\'. A user or computer name is replaced only as a whole path segment, so "max 7 strings" stays readable.
std::string RsxrLog_Redact(const std::string& msg, const RsxrLogRedactor& r);
// This session's USERPROFILE, USERNAME and COMPUTERNAME.
RsxrLogRedactor RsxrLog_CurrentIdentity();

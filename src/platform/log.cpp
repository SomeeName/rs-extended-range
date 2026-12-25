#include "platform/log.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <locale.h>
#include <share.h>

namespace {
CRITICAL_SECTION g_cs;
INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
FILE* g_file = nullptr;
DWORD g_start = 0;
RsxrLogSink g_sink = nullptr;
// The last kTail lines as written, for the overlay's log panel.
constexpr unsigned kTail = 200, kTailLen = kRsxrLogTailLen;
char g_tail[kTail][kTailLen];
unsigned long g_tailSeq = 0;

// Set once by RsxrLog_Open and never freed. null means no redaction.
std::atomic<const RsxrLogRedactor*> g_redactor{nullptr};

BOOL CALLBACK InitCs(PINIT_ONCE, PVOID, PVOID*) {
    InitializeCriticalSection(&g_cs);

    return TRUE;
}

bool IsSep(char c) {
    return c == '\\' || c == '/';
}

bool IsWordChar(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

// ASCII lowercase, with '/' as '\' so paths match in either spelling.
char Fold(char c) {
    if (c == '/') {
        return '\\';
    }

    return (c >= 'A' && c <= 'Z') ? char(c + 'a' - 'A') : c;
}

bool MatchesAt(const std::string& s, size_t i, const std::string& needle) {
    if (needle.empty() || s.size() - i < needle.size()) {
        return false;
    }

    for (size_t k = 0; k < needle.size(); ++k) {
        if (Fold(s[i + k]) != Fold(needle[k])) {
            return false;
        }
    }

    return true;
}

// A name counts only as a whole path segment. "max 7 strings" is log text, "\max\" is a path.
bool NameFitsAt(const std::string& s, size_t i, const std::string& name) {
    if (i == 0 || !IsSep(s[i - 1])) {
        return false;
    }

    const size_t end = i + name.size();

    if (end == s.size()) {
        return true;
    }

    const char c = s[end];

    return IsSep(c) || c == ':' || c == '=' || c == '"' || c == '\'' || std::isspace(static_cast<unsigned char>(c));
}

// The replacement for the text at s[i..] with its length in *len, or nullptr.
const char* HideAt(const std::string& s, size_t i, const RsxrLogRedactor& r, size_t* len) {
    for (const std::string& p : r.profiles) {
        if (MatchesAt(s, i, p) && (i + p.size() == s.size() || !IsWordChar(s[i + p.size()]))) {
            *len = p.size();

            return "%USERPROFILE%";
        }
    }

    for (const std::string& n : r.computers) {
        if (MatchesAt(s, i, n) && NameFitsAt(s, i, n)) {
            *len = n.size();

            return "<pc>";
        }
    }

    for (const std::string& n : r.users) {
        if (MatchesAt(s, i, n) && NameFitsAt(s, i, n)) {
            *len = n.size();

            return "<user>";
        }
    }

    return nullptr;
}

// The locale for formatting messages, so wide text (%ls) comes out as UTF-8. In the default "C" locale a character
// above U+00FF makes the whole call fail. Only LC_CTYPE is set, so numbers keep their decimal point.
_locale_t Utf8Locale() {
    static const _locale_t locale = _create_locale(LC_CTYPE, ".UTF-8");

    return locale;
}

// Drops the start of a UTF-8 character that the end of the buffer cut off.
void DropCutCharacter(char* text) {
    const size_t size = std::strlen(text);
    size_t lead = size;

    while (lead > 0 && size - lead < 3 && (text[lead - 1] & 0xC0) == 0x80) {
        --lead;
    }

    if (lead == 0) {
        return;
    }

    const auto c = static_cast<unsigned char>(text[--lead]);
    const size_t want = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;

    if (size - lead < want) {
        text[lead] = '\0';
    }
}

std::string Narrow(const std::wstring& w, UINT codePage) {
    if (w.empty()) {
        return {};
    }

    const int n = WideCharToMultiByte(codePage, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n > 0 ? n : 0), '\0');

    if (n > 0) {
        WideCharToMultiByte(codePage, 0, w.data(), int(w.size()), &out[0], n, nullptr, nullptr);
    }

    return out;
}

// `w` as UTF-8 and as ANSI, without empties and duplicates.
void AddNames(std::vector<std::string>* list, const std::wstring& w) {
    for (const UINT cp : {UINT(CP_UTF8), UINT(CP_ACP)}) {
        const std::string s = Narrow(w, cp);

        if (!s.empty() && std::find(list->begin(), list->end(), s) == list->end()) {
            list->push_back(s);
        }
    }
}

std::wstring Env(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 2];
    const DWORD n = GetEnvironmentVariableW(name, buf, DWORD(std::size(buf)));

    return n && n < std::size(buf) ? std::wstring(buf, n) : std::wstring();
}
}  // namespace

std::string RsxrLog_Utf8(const std::wstring& text) {
    return Narrow(text, CP_UTF8);
}

std::string RsxrLog_Redact(const std::string& msg, const RsxrLogRedactor& r) {
    std::string out;

    out.reserve(msg.size());

    for (size_t i = 0; i < msg.size();) {
        size_t len = 0;
        const char* hide = HideAt(msg, i, r, &len);

        if (hide) {
            out += hide;
            i += len;
        } else {
            out += msg[i++];
        }
    }

    return out;
}

RsxrLogRedactor RsxrLog_CurrentIdentity() {
    RsxrLogRedactor r;
    std::wstring profile = Env(L"USERPROFILE");

    while (!profile.empty() && (profile.back() == L'\\' || profile.back() == L'/')) {
        profile.pop_back();
    }

    // "C:" alone (a profile at a drive root) would hide every path on the drive.
    if (profile.size() > 3) {
        AddNames(&r.profiles, profile);
        AddNames(&r.users, profile.substr(profile.find_last_of(L"\\/") + 1));
    }

    AddNames(&r.users, Env(L"USERNAME"));
    AddNames(&r.computers, Env(L"COMPUTERNAME"));

    wchar_t pc[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD n = DWORD(std::size(pc));

    if (GetComputerNameW(pc, &n)) {
        AddNames(&r.computers, std::wstring(pc, n));
    }

    return r;
}

std::string RsxrLog_Format(unsigned ms, const char* msg) {
    char head[32];

    std::snprintf(head, sizeof head, "[%7u.%03u] ", ms / 1000, ms % 1000);

    return std::string(head) + msg + "\n";
}

std::wstring RsxrLog_PreviousPath(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    const size_t dot = path.find_last_of(L'.');
    const bool hasExtension = dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash);

    if (!hasExtension) {
        return path + L".previous";
    }

    return path.substr(0, dot) + L".previous" + path.substr(dot);
}

void RsxrLog_Open(const std::wstring& path, bool redact) {
    InitOnceExecuteOnce(&g_once, InitCs, nullptr, nullptr);
    EnterCriticalSection(&g_cs);

    if (!g_file) {
        if (redact) {
            g_redactor.store(new RsxrLogRedactor(RsxrLog_CurrentIdentity()), std::memory_order_release);
        }

        // Best effort. The new log still opens without an earlier one or while another program holds it.
        MoveFileExW(path.c_str(), RsxrLog_PreviousPath(path).c_str(), MOVEFILE_REPLACE_EXISTING);
        g_file = _wfsopen(path.c_str(), L"w", _SH_DENYWR);  // others may read it while the game runs
        g_start = GetTickCount();
    }

    LeaveCriticalSection(&g_cs);
}

void RsxrLog(const char* fmt, ...) {
    InitOnceExecuteOnce(&g_once, InitCs, nullptr, nullptr);
    char msg[1024];
    va_list ap;

    va_start(ap, fmt);

    if (_vsnprintf_s_l(msg, sizeof msg, _TRUNCATE, fmt, Utf8Locale(), ap) < 0) {
        if (msg[0]) {
            DropCutCharacter(msg);  // longer than the buffer
        } else {
            std::snprintf(msg, sizeof msg, "log: this line has text that can't be written: %s", fmt);
        }
    }

    va_end(ap);
    // The one place personal data is removed. Formatted before taking the lock, so a throw doesn't leave it held.
    const RsxrLogRedactor* redactor = g_redactor.load(std::memory_order_acquire);
    const std::string clean = redactor ? RsxrLog_Redact(msg, *redactor) : std::string();
    const char* text = redactor ? clean.c_str() : msg;
    const std::string line = RsxrLog_Format(GetTickCount() - g_start, text);

    EnterCriticalSection(&g_cs);
    std::snprintf(g_tail[g_tailSeq % kTail], kTailLen, "%s", line.c_str());
    DropCutCharacter(g_tail[g_tailSeq % kTail]);
    ++g_tailSeq;

    if (g_sink) {
        try {
            g_sink(text);
        } catch (...) {
            LeaveCriticalSection(&g_cs);
            throw;
        }
    }

    if (g_file) {
        std::fputs(line.c_str(), g_file);
        std::fflush(g_file);
    }

    LeaveCriticalSection(&g_cs);
}

void RsxrLog_SetSink(RsxrLogSink sink) {
    InitOnceExecuteOnce(&g_once, InitCs, nullptr, nullptr);
    EnterCriticalSection(&g_cs);
    g_sink = sink;
    LeaveCriticalSection(&g_cs);
}

unsigned long RsxrLog_Tail(char (*out)[kRsxrLogTailLen], unsigned max, unsigned* got) {
    InitOnceExecuteOnce(&g_once, InitCs, nullptr, nullptr);
    EnterCriticalSection(&g_cs);
    const unsigned long seq = g_tailSeq;
    const unsigned have = seq < kTail ? unsigned(seq) : kTail;
    const unsigned n = have < max ? have : max;

    for (unsigned i = 0; i < n; ++i) {
        const unsigned long idx = seq - n + i;

        std::memcpy(out[i], g_tail[idx % kTail], kTailLen);
    }

    LeaveCriticalSection(&g_cs);
    *got = n;

    return seq;
}

#include "features/string7/string7.h"  // g_rsxr_frame_global (X_DT): *0x135FBFC, the localisation context
#include "features/tuner/hooks.h"
#include "features/tuner/state.h"
#include "features/tuner/tuningname.h"
#include "features/tuner/tuningsort.h"
#include "model/extendedsongs.h"
#include "model/gamestring.h"
#include "model/manifest.h"
#include "model/slots.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include "platform/seh.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <intrin.h>
#include <string_view>

// Extended tuning names, the game side (TJ TU TUT TN, tuningname.h): reads the arrangement's Tuning, asks the
// name logic (tuningname.cpp) and writes the game's strings through its own string routines (callref sites).

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_tn_on = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_strcon = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_strasg = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_loc = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_strdtor = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_vstrins = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_vintgrow = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_tnuuid = 0;
}

uintptr_t g_rsxr_tn_filter = 1;  // tuner.h
uintptr_t g_rsxr_tn_labels = 1;  // tuner.h

thread_local rsxrtuner::NameCalls rsxrtuner::g_nameCalls{};

namespace {
using rsxr::JsonNumber;
using rsxr::JsonOffset;
using rsxrtuner::g_nameCalls;
using rsxrtuner::g_state;
using rsxrtuner::NameCall;
constexpr long kMaxLogs = 60;

// The song list is rebuilt often: each distinct line is logged once.
__declspec(noinline) void Log(const char* fmt, ...) {
    try {
        char buf[512];
        va_list ap;

        va_start(ap, fmt);
        vsnprintf(buf, sizeof buf, fmt, ap);
        va_end(ap);
        uint32_t h = 2166136261u;

        for (const char* p = buf; *p; ++p) {
            h = (h ^ uint8_t(*p)) * 16777619u;
        }

        for (uint32_t x : g_state.nameSeen) {
            if (x == h) {
                return;
            }
        }

        g_state.nameSeen[_InterlockedIncrement(&g_state.nameSeenNext) % 64] = h;
        if (_InterlockedIncrement(&g_state.nameLogs) > kMaxLogs) {
            return;
        }

        RsxrLog("%s", buf);
    } catch (...) {
    }
}

// string0..5 of a Tuning object into t[0..5]; false when one is missing.
bool ReadSix(void* tuning, int t[6]) {
    char key[16];

    for (int s = 0; s < 6; ++s) {
        std::snprintf(key, sizeof key, "string%d", s);
        if (!JsonOffset(tuning, key, &t[s])) {
            return false;
        }
    }

    return true;
}

// A Tuning object with RsxrString6 and all of string0..5: t[0..6]. Anything else: false (stock).
bool ReadSeven(void* tuning, int t[7]) {
    return JsonOffset(tuning, rsxrtn::kKey, &t[6]) && ReadSix(tuning, t);
}

// A Tuning object with RsxrString4 (+ RsxrString5) and all of string0..5: t[0..5], returns 5 / 6. Anything else: 0.
int ReadBass(void* tuning, int t[6]) {
    int b = 0;

    if (!JsonOffset(tuning, rsxrtn::kKeyBass4, &b) || !ReadSix(tuning, t)) {
        return 0;
    }

    return JsonOffset(tuning, rsxrtn::kKeyBass5, &b) ? 6 : 5;
}

// The extended tuning of a Tuning object, as the song list (TJ) and the arrangement names (TUT) read it.
struct Extended {
    int t[8];    // string0..5, RsxrString6, RsxrString7
    int bass;    // 5 / 6: a 5/6-string bass chart
    bool eight;  // an 8-string chart
};

// A 7/8-string or 5/6-string bass Tuning object: true and *e filled. Anything else: false (stock).
bool ReadExtended(void* tuning, Extended* e) {
    *e = Extended{};

    const bool seven = ReadSeven(tuning, e->t);

    e->bass = seven ? 0 : ReadBass(tuning, e->t);

    if (!seven && !e->bass) {
        return false;
    }

    e->eight = seven && JsonOffset(tuning, rsxrtn::kKey8, &e->t[7]);

    return true;
}

// The game's 0x18-byte string: inline 16 bytes at +0 while +14h == &+10h, else the data pointer
// at +0; +10h = end.
std::string StrRead(const void* s) {
    char text[1025];
    size_t length = 0;

    return rsxr::ReadGameString(s, text, sizeof text, false, &length) ? std::string(text, length) : std::string();
}

// The game's string routines (callref sites). Custom register ABIs: every register saved around them. Assign
// (0x407840) and construct (0x4079D0) share one: EAX = the string, [esp+4] / [esp+8] = begin / end of the text.
bool CallStringFn(uintptr_t fn, void* s, const char* b, const char* e) {
    if (!fn || !s) {
        return false;
    }

    __try {
        __asm {
            pushad
            push e
            push b
            mov eax, s
            call fn
            popad
        }

        return true;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

bool CallAssign(void* s, const char* b, const char* e) {
    return CallStringFn(g_rsxr_fn_strasg, s, b, e);
}

bool CallConstruct(void* s, const char* b, const char* e) {
    if (!g_rsxr_fn_strcon || !s) {
        return false;
    }

    __try {
        uint8_t* d = static_cast<uint8_t*>(s);

        *reinterpret_cast<uint8_t**>(d + 0x10) = d;  // empty inline string, as 0x56C31B..
        *reinterpret_cast<uint8_t**>(d + 0x14) = d + 0x10;
        d[0] = 0;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }

    return CallStringFn(g_rsxr_fn_strcon, s, b, e);
}

bool CallLocalise(void* dst, const char* text) {
    const uintptr_t fn = g_rsxr_fn_loc;
    uint8_t* app = g_rsxr_frame_global ? *reinterpret_cast<uint8_t**>(g_rsxr_frame_global) : nullptr;
    if (!fn || !app || !dst) {
        return false;
    }

    __try {
        __asm {
            pushad
            push text
            push 1
            push app
            mov ecx, dst
            call fn
            add esp, 0Ch
            popad
        }

        return true;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

void CallDestroy(void* s) {
    const uintptr_t fn = g_rsxr_fn_strdtor;
    if (!fn || !s) {
        return;
    }

    __try {
        __asm {
            pushad
            mov ecx, s
            call fn
            popad
        }
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
    }
}

bool Assign(void* s, const std::string& v) {
    return CallAssign(s, v.data(), v.data() + v.size());
}

// The string count of a named arrangement: 5 / 6 extended bass, 8, else 7.
int StringCount(int bass, bool eight) {
    return bass ? bass : eight ? 8 : 7;
}

// The configured mark for an arrangement of `strings` strings: the 7-string suffix as set, else SuffixN.
std::string MarkFor(int strings) {
    return strings == 7 ? std::string(g_state.names.suffix) : rsxrtn::SuffixN(g_state.names.suffix, strings);
}

// The known name's display text for t[0..7] (t[7] only with `eight`), or empty.
std::string KnownFor(const int t[8], int bass, bool eight, int cents, bool decorate) {
    return bass    ? rsxrtn::KnownDisplayBass(t, bass, g_state.names, cents, decorate)
           : eight ? rsxrtn::KnownDisplay8(t, g_state.names, cents, decorate)
                   : rsxrtn::KnownDisplay(t, g_state.names, cents, decorate);
}

// "$[17874]E Standard" -> "E STANDARD" through the game's localisation; plain text unchanged.
std::string Localise(const std::string& token) {
    if (token.empty() || token[0] != '$') {
        return token;
    }

    alignas(8) uint8_t buf[0x18] = {};
    if (!CallLocalise(buf, token.c_str())) {
        return token;
    }

    std::string out = StrRead(buf);

    CallDestroy(buf);

    return out.empty() ? token : out;
}

std::string Offsets(const int t[8], int bass, bool eight) {
    std::string s = std::to_string(t[0]);

    for (int i = 1; i < 6; ++i) {
        s += " " + std::to_string(t[i]);
    }

    if (!bass) {
        s += " | 7th " + std::to_string(t[6]) + (eight ? ", 8th " + std::to_string(t[7]) : "");
    }

    return s;
}

// Open calls (TJ / TU, state.h NameCall): Pre fills one, Post consumes it.
uint32_t Open(void* raw, void* disp, int cents) {
    for (int i = 0; i < rsxrtuner::kNameCalls; ++i) {
        if (!g_nameCalls.entries[i].used) {
            NameCall& c = g_nameCalls.entries[i];

            c = NameCall{};
            c.previous = g_nameCalls.top;
            c.raw = raw;
            c.disp = disp;
            c.cents = cents;
            c.used = true;
            g_nameCalls.top = uint32_t(i + 1);
            return uint32_t(i + 1);
        }
    }

    return 0;  // all busy: stock
}

NameCall* Get(uint32_t h) {
    return (h >= 1 && h <= rsxrtuner::kNameCalls && g_nameCalls.entries[h - 1].used) ? &g_nameCalls.entries[h - 1]
                                                                                     : nullptr;
}

void Close(NameCall* c) {
    if (c) {
        uint32_t* link = &g_nameCalls.top;

        while (*link) {
            NameCall& active = g_nameCalls.entries[*link - 1];

            if (&active == c) {
                *link = c->previous;
                break;
            }

            link = &active.previous;
        }

        c->used = false;
    }
}

// ---- TFLL / TFLM: the tuning filter's extended entries (tuningsort.h FilterEntry) ----

// The game's vectors in the song list menu: begin, end, capacity.
struct GameVector {
    uint8_t* begin;
    uint8_t* end;
    uint8_t* cap;
};

constexpr size_t kGameStringSize = 0x18;  // the game's string (inline buffer, +10h / +14h end and self pointers)

// Appends one int (X_VINTGROW 0x5C5A50 when full: EDI = vector, EAX = position, [esp+4] = int*; ret 4).
bool PushInt(GameVector* v, uint32_t value) {
    const uintptr_t fn = g_rsxr_fn_vintgrow;
    if (!fn || !v) {
        return false;
    }

    __try {
        if (v->end != v->cap) {
            *reinterpret_cast<uint32_t*>(v->end) = value;
            v->end += sizeof value;
            return true;
        }

        uint32_t* p = &value;
        uint8_t* pos = v->end;

        __asm {
            pushad
            push p
            mov edi, v
            mov eax, pos
            call fn
            popad
        }

        return true;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

// Appends one game string (X_VSTRINS 0x417540 when full: stdcall (vector, position, const string*, count, 1), the
// same arguments as the stock C Standard label at 0x67B34E).
bool PushString(GameVector* v, const std::string& text) {
    const uintptr_t fn = g_rsxr_fn_vstrins;
    const char* b = text.c_str();
    const char* e = b + text.size();
    if (!fn || !v) {
        return false;
    }

    __try {
        if (v->end != v->cap) {
            if (!CallConstruct(v->end, b, e)) {
                return false;
            }

            v->end += kGameStringSize;
            return true;
        }

        alignas(8) uint8_t tmp[kGameStringSize] = {};
        if (!CallConstruct(tmp, b, e)) {
            return false;
        }

        using Insert = void(__stdcall*)(GameVector*, uint8_t* pos, const void* str, uint32_t count, uint32_t flag);
        constexpr uint32_t kOne = 1;

        reinterpret_cast<Insert>(fn)(v, v->end, tmp, kOne, kOne);
        CallDestroy(tmp);
        return true;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

// A song's Tuning JSON as the filter sees it: kind (tuningsort.h) and offsets in FilterEntry::t layout.
uint32_t FilterRead(void* json, int t[8]) {
    if (ReadSeven(json, t)) {
        return JsonOffset(json, rsxrtn::kKey8, &t[7]) ? rsxrtn::kSortEight : rsxrtn::kSortSeven;
    }

    const int bass = ReadBass(json, t);

    return bass == 6 ? rsxrtn::kSortBass6 : bass == 5 ? rsxrtn::kSortBass5 : rsxrtn::kSortStock;
}

// The stock filter matches only songs without a capo and without a cent offset (0x4ED620..0x4ED661 read both from
// the song attributes with 0x889C50, missing = 0).
constexpr char kCapoKey[] = "CapoFret";
constexpr char kCentKey[] = "CentOffset";

bool NonZero(void* attrs, const char* key) {
    double d = 0.0;

    return JsonNumber(attrs, key, &d) && d != 0.0;
}

// Set by Rsxr_TnUuidPost: the label's string count for the last arrangement 0x56C300 named on this thread, 0 = none.
thread_local int g_uuidStrings = 0;

// The string count for the label of an arrangement, 0 = stock label. A six-string guitar or four-string bass only gets
// one when another arrangement of its song is extended.
int LabelStrings(void* tuning, void* attributes) {
    Extended e;

    if (ReadExtended(tuning, &e)) {
        return StringCount(e.bass, e.eight);
    }

    constexpr size_t kMaxText = 256;
    char song[kMaxText], name[kMaxText];
    int offsets[rsxr::kStockGuitarStrings];

    if (!rsxr::JsonString(attributes, "SongKey", song, sizeof song) || !rsxr::IsExtendedSong(song) ||
        !rsxr::JsonString(attributes, "ArrangementName", name, sizeof name) || !ReadSix(tuning, offsets)) {
        return 0;
    }

    // The four names the arrangement record builder 0x625E70 accepts. Vocals and show lights are not among them.
    const std::string_view arrangement = name;
    const bool bass = arrangement == "Bass";

    if (!bass && arrangement != "Lead" && arrangement != "Rhythm" && arrangement != "Combo") {
        return 0;
    }

    return static_cast<int>(rsxr::StockStrings(bass));
}

// The string count for the label of the arrangement with this id, 0 = stock label. The game's own tuning name lookup
// finds the arrangement, and our TU and TUT hooks read its Tuning on the way.
int UuidStrings(void* id) {
    const uintptr_t fn = g_rsxr_fn_tnuuid;
    if (!fn || !id) {
        return 0;
    }

    using TuningName = void*(__fastcall*)(void* id, void* out);
    alignas(8) uint8_t name[kGameStringSize] = {};

    g_uuidStrings = 0;

    __try {
        reinterpret_cast<TuningName>(fn)(id, name);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return 0;
    }

    CallDestroy(name);

    return g_uuidStrings;
}

void AddLabelCount(void* label, int strings, rsxrtn::CountStyle style) {
    if (!label || !strings) {
        return;
    }

    try {
        const std::string stock = StrRead(label);
        const std::string marked = rsxrtn::LabelWithCount(stock, strings, style);

        if (marked != stock && Assign(label, marked)) {
            Log("arrangement label: \"%s\" -> \"%s\"", stock.c_str(), marked.c_str());
        }
    } catch (...) {
    }
}
}  // namespace

void RsxrTn_Configure(const rsxrtn::Config& c) {
    g_state.names = c;
}

// ---- TJ: 0x56C950 ----
extern "C" uint32_t __cdecl Rsxr_TnJsonPre(void* raw, void* disp, void* json, int cents) {
    if (!g_rsxr_tn_on || !json) {
        return 0;
    }

    Extended e;

    if (!ReadExtended(json, &e)) {
        return 0;
    }

    const uint32_t h = Open(raw, disp, cents);

    if (NameCall* c = Get(h)) {
        c->extended = true;
        c->bass = e.bass;
        c->eight = e.eight;
        std::memcpy(c->t, e.t, sizeof e.t);
    }

    return h;
}

extern "C" void __cdecl Rsxr_TnJsonPost(uint32_t h) {
    NameCall* c = Get(h);
    if (!c) {
        return;
    }

    try {
        const std::string raw0 = StrRead(c->raw), disp0 = StrRead(c->disp);
        const std::string known = KnownFor(c->t, c->bass, c->eight, 0, false);
        std::string raw = raw0, disp;

        if (!known.empty()) {
            // Raw token (row +150h, the tuning sort's group equality) and the display text: the
            // extended name; the display decorated like a matched stock name.
            raw = known;
            disp = raw + rsxrtn::Decoration(c->cents);
            Assign(c->raw, raw);
        } else {
            const std::string mark = MarkFor(StringCount(c->bass, c->eight));

            disp = rsxrtn::MarkStock(Localise(disp0), g_state.names.prefix, mark.c_str());
        }

        Assign(c->disp, disp);
        Log("tuning name [song list/details 0x56C950]: %s, CentOffset %d: stock \"%s\" / \"%s\" -> \"%s\" / \"%s\"",
            Offsets(c->t, c->bass, c->eight).c_str(), c->cents, raw0.c_str(), disp0.c_str(), raw.c_str(), disp.c_str());
    } catch (...) {
    }

    Close(c);
}

// ---- TSUM / TFLT: sorting and filtering by tuning (tuningsort.h) ----
extern "C" uint32_t __cdecl Rsxr_TnSortKind(void* json) {
    if (!g_rsxr_tn_on || !json) {
        return 0;
    }

    int t[7] = {};

    if (ReadSeven(json, t)) {
        int t7 = 0;
        const bool eight = JsonOffset(json, rsxrtn::kKey8, &t7);

        return rsxrtn::SortPack(eight ? rsxrtn::kSortEight : rsxrtn::kSortSeven, t[6], t7);
    }

    const int bass = ReadBass(json, t);

    return bass ? rsxrtn::SortPack(bass == 6 ? rsxrtn::kSortBass6 : rsxrtn::kSortBass5, 0, 0) : 0;
}

extern "C" void __cdecl Rsxr_TnSortPost(uint32_t packed, int* sum, void* key) {
    int stock = 0;

    if (!packed || !sum || !key || !Rsxr_SafeCopy(&stock, sum, sizeof stock)) {
        return;
    }

    const int moved = rsxrtn::SortSum(packed, stock);

    Rsxr_SafeStore(sum, &moved, sizeof moved);
    Assign(key, rsxrtn::SortKey(packed, StrRead(key)));
}

// ---- TU / TUT: 0x56C300 ----
extern "C" uint32_t __cdecl Rsxr_TnUuidPre(void* out) {
    if (!g_rsxr_tn_on || !out) {
        return 0;
    }

    return Open(nullptr, out, 0);
}

extern "C" void __cdecl Rsxr_TnUuidTuning(void* tuning, void* attributes) {
    NameCall* c = nullptr;

    for (uint32_t h = g_nameCalls.top; h; h = g_nameCalls.entries[h - 1].previous) {
        NameCall& x = g_nameCalls.entries[h - 1];

        if (!x.raw && !x.extended) {
            c = &x;
            break;
        }
    }

    if (!c) {
        return;
    }

    c->labelStrings = LabelStrings(tuning, attributes);

    Extended e;

    if (!ReadExtended(tuning, &e)) {
        return;
    }

    double cents = 0.0;

    c->cents = JsonNumber(attributes, "CentOffset", &cents) && cents > -1200.0 && cents < 1200.0 ? int(cents) : 0;
    std::memcpy(c->t, e.t, sizeof e.t);
    c->extended = true;
    c->bass = e.bass;
    c->eight = e.eight;
}

// TUT - 0x56C408 in 0x56C300: EDI = the arrangement's Tuning object, [ebp-88h] = its Attributes.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TUT(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    if (g_rsxr_tn_on) {
        Rsxr_TnUuidTuning(reinterpret_cast<void*>(c.edi), reinterpret_cast<void*>(rsxrtuner::Dword(c.ebp - 0x88)));
    }
}

extern "C" void __cdecl Rsxr_TnUuidPost(uint32_t h) {
    NameCall* c = Get(h);
    if (!c) {
        return;
    }

    g_uuidStrings = c->labelStrings;

    try {
        if (c->extended) {
            const std::string stock = StrRead(c->disp);
            std::string out = KnownFor(c->t, c->bass, c->eight, c->cents, true);

            if (out.empty()) {
                const std::string mark = MarkFor(StringCount(c->bass, c->eight));

                out = rsxrtn::MarkStock(Localise(stock), g_state.names.prefix, mark.c_str());
            }

            Assign(c->disp, out);
            Log("tuning name [arrangement 0x56C300]: %s, CentOffset %d: stock \"%s\" -> \"%s\"",
                Offsets(c->t, c->bass, c->eight).c_str(), c->cents, stock.c_str(), out.c_str());
        }
    } catch (...) {
    }

    Close(c);
}

// ---- LBREC / LBSA / LBNSP: the arrangement labels ----
extern "C" void __cdecl Rsxr_TnLabelAttributes(void* label, void* attributes) {
    AddLabelCount(label, LabelStrings(rsxr::JsonObject(attributes, "Tuning"), attributes), rsxrtn::CountStyle::Full);
}

extern "C" void __cdecl Rsxr_TnLabelUuid(void* label, void* id) {
    AddLabelCount(label, UuidStrings(id), rsxrtn::CountStyle::Short);
}

// ---- TN: 0x5B7750 ----
extern "C" uint32_t __cdecl Rsxr_TnArrayPre(void* out, const int* offs, uint32_t* post) {
    if (post) {
        *post = 0;
    }
    if (!g_rsxr_tn_on || !out || !offs) {
        return 0;
    }

    rsxrtuner::Key k{};
    int t[8] = {};

    RsxrTuner_KeyFor(offs, &k);

    const bool seven = k.found;
    const int bass = k.bass;  // a 5/6-string bass arrangement

    if (!seven && !bass) {
        return 0;
    }
    if (!Rsxr_SafeCopyZero(t, offs, 6 * sizeof(int))) {
        return 0;
    }

    const bool eight = k.found7;  // an 8-string arrangement: its own name (Name8)

    if (seven) {
        t[6] = k.t6;
    }
    if (eight) {
        t[7] = k.t7;
    }

    try {
        const std::string name = KnownFor(t, bass, eight, 0, false);

        if (name.empty()) {
            if (post) {
                // The stock name, marked after the original: the string count (7 / 8, 5 / 6 bass; never 0).
                *post = uint32_t(StringCount(bass, eight));
            }

            return 0;
        }

        if (!CallConstruct(out, name.data(), name.data() + name.size())) {
            return 0;
        }

        Log("tuning name [tuner 0x5B7750]: %s -> \"%s\"", Offsets(t, bass, eight).c_str(), name.c_str());
        return 1;
    } catch (...) {
        return 0;
    }
}

extern "C" void __cdecl Rsxr_TnArrayPost(void* out, uint32_t post) {
    if (!post || !out) {
        return;
    }

    try {
        const std::string stock = StrRead(out);
        const std::string mark = MarkFor(int(post));
        const std::string marked = rsxrtn::MarkStock(Localise(stock), g_state.names.prefix, mark.c_str());

        Assign(out, marked);
        Log("tuning name [tuner 0x5B7750]: unknown tuning (%d strings): stock \"%s\" -> \"%s\"", int(post),
            stock.c_str(), marked.c_str());
    } catch (...) {
    }
}

// ---- TFLL / TFLM ----
extern "C" void __cdecl Rsxr_TnFilterAppend(void* menu) {
    if (!g_rsxr_tn_on || !menu) {
        return;
    }

    try {
        auto* ids = reinterpret_cast<GameVector*>(static_cast<uint8_t*>(menu) + rsxrtn::kFilterIdsAt);
        auto* labels = reinterpret_cast<GameVector*>(static_cast<uint8_t*>(menu) + rsxrtn::kFilterLabelsAt);
        GameVector a{}, b{};

        if (!Rsxr_SafeCopy(&a, ids, sizeof a) || !Rsxr_SafeCopy(&b, labels, sizeof b) ||
            (a.end - a.begin) / ptrdiff_t(sizeof(uint32_t)) != (b.end - b.begin) / ptrdiff_t(kGameStringSize)) {
            return;  // not the list the stock code just built: leave it alone
        }

        for (uint32_t i = 0; i < rsxrtn::FilterCount(); ++i) {
            const rsxrtn::FilterEntry& e = *rsxrtn::FilterAt(i);
            const int strings = rsxrtn::FilterStrings(e);
            const bool bass = e.kind == rsxrtn::kSortBass5 || e.kind == rsxrtn::kSortBass6;
            const std::string label = KnownFor(e.t, bass ? strings : 0, e.kind == rsxrtn::kSortEight, 0, false);

            if (label.empty() || !PushString(labels, label)) {
                break;
            }

            if (!PushInt(ids, rsxrtn::kFilterBase + i)) {
                break;
            }

            Log("tuning filter entry %u: \"%s\"", rsxrtn::kFilterBase + i, label.c_str());
        }
    } catch (...) {
    }
}

extern "C" uint32_t __cdecl Rsxr_TnFilterMatch(void* json, void* attrs, uint32_t id) {
    const rsxrtn::FilterEntry* e = rsxrtn::FilterOf(id);
    if (!e || !json || !attrs) {
        return 0;
    }

    int t[8] = {};
    const uint32_t kind = FilterRead(json, t);

    return !NonZero(attrs, kCapoKey) && !NonZero(attrs, kCentKey) && rsxrtn::FilterMatch(*e, kind, t) ? 1u : 0u;
}

#pragma once
// Fake JSON objects and game strings for the tuning name tests.
#include "model/gamestring.h"
#include "platform/midhook.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace rsxrtest {
// The game's string: inline text, or a pointer to it once it is longer.
struct GameString {
    union {
        char text[16];
        const char* data;
    };

    const char* end;
    const void* self;

    explicit GameString(const char* s) : text{}, end(text + std::strlen(s)), self(&end) {
        std::memcpy(text, s, std::strlen(s));
    }

    std::string Read() const {
        char out[128];

        return rsxr::ReadGameString(this, out, sizeof out) ? out : "<unreadable>";
    }
};

static_assert(sizeof(GameString) == 0x18);

// A JSON node with the vtable slots the readers use: +14h and +18h find a member, +50h gives the number object
// (double at +8), +5Ch the object and +60h the string object (pointer to the game's string at +8).
struct Node {
    uintptr_t* vt;
    uint32_t pad = 0;
    double number = 0.0;
    std::vector<std::pair<std::string, Node*>> members;

    explicit Node(double n = 0.0);
};

inline void* __fastcall Find(Node* self, void*, const char* key) {
    for (const auto& [name, node] : self->members) {
        if (name == key) {
            return node;
        }
    }

    return nullptr;
}

inline void* __fastcall Self(Node* self) {
    return self;
}

inline uintptr_t g_vtable[25] = {};

inline Node::Node(double n) : vt(g_vtable), number(n) {
    g_vtable[0x14 / 4] = g_vtable[0x18 / 4] = reinterpret_cast<uintptr_t>(&Find);
    g_vtable[0x50 / 4] = g_vtable[0x5C / 4] = g_vtable[0x60 / 4] = reinterpret_cast<uintptr_t>(&Self);
}

static_assert(offsetof(Node, number) == 8);

struct TextNode : Node {
    GameString text;

    explicit TextNode(const char* s) : text(s) {
        const GameString* pointer = &text;

        std::memcpy(&number, &pointer, sizeof pointer);
    }
};

// Attributes with a Tuning that has string0..5 and the given extra keys, all 0. The short texts fit in the string.
struct Song {
    Node attributes, tuning, zero;
    TextNode song, name;

    explicit Song(const std::vector<const char*>& extra, const char* songKey = "Song", const char* arrangement = "Lead")
        : song(songKey), name(arrangement) {
        for (const char* key : {"string0", "string1", "string2", "string3", "string4", "string5"}) {
            tuning.members.emplace_back(key, &zero);
        }

        for (const char* key : extra) {
            tuning.members.emplace_back(key, &zero);
        }

        attributes.members.emplace_back("Tuning", &tuning);
        attributes.members.emplace_back("SongKey", &song);
        attributes.members.emplace_back("ArrangementName", &name);
    }
};

inline char g_heap[128];

// The ABI of 0x407840: EAX = the string, begin and end on the stack, ret 8.
inline void AssignCallback(RsxrMid::Context& c) {
    auto* s = RsxrMid::Ptr<GameString>(c.eax);
    const char* begin = RsxrMid::Ptr<const char>(RsxrMid::Dword(c.esp + 4));
    const size_t n = RsxrMid::Dword(c.esp + 8) - RsxrMid::Dword(c.esp + 4);

    std::memcpy(g_heap, begin, n);
    g_heap[n] = 0;
    s->data = g_heap;
    s->end = g_heap + n;
    s->self = nullptr;
}

inline RsxrMid::CallIn g_assign{&AssignCallback, RsxrMid::Mode::Full, 8};
}  // namespace rsxrtest

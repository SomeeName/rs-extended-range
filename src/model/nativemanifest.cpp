#include "model/nativemanifest.h"
#include "model/slots.h"
#include <algorithm>
#include <cstring>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace rsxrnative {
namespace {
constexpr int kMaxDepth = 64;
constexpr int kMaxStrings = rsxr::kMaxFormatStrings;
constexpr std::string_view kBom = "\xEF\xBB\xBF";
constexpr std::string_view kMarker = "\"ExtendedRange\"";
constexpr std::string_view kOurKeys = "\"Rsxr";  // the start of kSharedSection and of the older extra Tuning keys
constexpr std::string_view kEntries = "Entries";
constexpr size_t kPersistentIdLength = 32;  // hex digits, the key of an arrangement in the entry list

struct Member {
    size_t begin = 0;
    size_t keyBegin = 0, keyEnd = 0;
    size_t valueBegin = 0, valueEnd = 0;
    int object = -1;  // -1 when the value is not an object
};

struct Object {
    std::vector<Member> members;
};

struct Edit {
    size_t begin, end;
    std::string text;
};

struct Fail {};

// The objects of a JSON text and their members as spans. Throws Fail on text it does not accept.
class Scanner {
public:
    Scanner(const char* text, size_t size) : s_(text, size) {}

    std::vector<Object> objects;

    void Run() {
        if (s_.substr(0, kBom.size()) == kBom) {
            at_ = kBom.size();
        }

        Space();
        Value(0);
        Space();

        if (at_ != s_.size()) {
            throw Fail{};
        }
    }

    std::string_view Text(size_t begin, size_t end) const { return s_.substr(begin, end - begin); }

private:
    static bool IsAlnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

    char Peek() const { return at_ < s_.size() ? s_[at_] : '\0'; }

    void Space() {
        while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\t' || s_[at_] == '\r' || s_[at_] == '\n')) {
            ++at_;
        }
    }

    void Expect(char c) {
        if (Peek() != c) {
            throw Fail{};
        }

        ++at_;
    }

    void String() {
        Expect('"');

        while (at_ < s_.size() && s_[at_] != '"') {
            at_ += s_[at_] == '\\' ? 2 : 1;
        }

        Expect('"');
    }

    void Array(int depth) {
        ++at_;
        Space();

        if (Peek() == ']') {
            ++at_;
            return;
        }

        for (;;) {
            Value(depth + 1);
            Space();

            if (Peek() != ',') {
                break;
            }

            ++at_;
            Space();
        }

        Expect(']');
    }

    int Value(int depth) {
        if (depth > kMaxDepth) {
            throw Fail{};
        }

        const char c = Peek();

        if (c == '{') {
            return ObjectValue(depth);
        }

        if (c == '[') {
            Array(depth);
            return -1;
        }

        if (c == '"') {
            String();
            return -1;
        }

        const size_t begin = at_;  // a number or a literal, never a quote or bracket

        while (at_ < s_.size() && (IsAlnum(s_[at_]) || s_[at_] == '-' || s_[at_] == '+' || s_[at_] == '.')) {
            ++at_;
        }

        if (at_ == begin) {
            throw Fail{};
        }

        return -1;
    }

    int ObjectValue(int depth) {
        const size_t index = objects.size();

        objects.emplace_back();
        ++at_;
        Space();

        if (Peek() != '}') {
            for (;;) {
                Member m;

                m.begin = at_;
                String();
                m.keyBegin = m.begin + 1;
                m.keyEnd = at_ - 1;
                Space();
                Expect(':');
                Space();
                m.valueBegin = at_;
                m.object = Value(depth + 1);
                m.valueEnd = at_;
                objects[index].members.push_back(m);
                Space();

                if (Peek() != ',') {
                    break;
                }

                ++at_;
                Space();
            }
        }

        Expect('}');

        return static_cast<int>(index);
    }

    std::string_view s_;
    size_t at_ = 0;
};

const Member* Find(const Scanner& sc, const Object& o, std::string_view key) {
    for (const Member& m : o.members) {
        if (sc.Text(m.keyBegin, m.keyEnd) == key) {
            return &m;
        }
    }

    return nullptr;
}

bool IsDigit(char c) {
    return c >= '0' && c <= '9';
}

// Whole semitones from -24 to 24, with no fraction, exponent or leading zero.
bool IsOffset(std::string_view v) {
    if (!v.empty() && v[0] == '-') {
        v.remove_prefix(1);
    }

    if (v.empty() || v.size() > 2 || !IsDigit(v[0]) || (v.size() == 2 && (v[0] == '0' || !IsDigit(v[1])))) {
        return false;
    }

    return (v.size() == 1 ? v[0] - '0' : (v[0] - '0') * 10 + (v[1] - '0')) <= 24;
}

static_assert(kMaxStrings == 16, "StringIndex accepts the two-digit indices 10 to 15 only");

// Returns I for "stringI" with no leading zero, else -1.
int StringIndex(std::string_view key) {
    constexpr std::string_view prefix = "string";

    if (key.size() <= prefix.size() || key.size() > prefix.size() + 2 || key.substr(0, prefix.size()) != prefix) {
        return -1;
    }

    const std::string_view n = key.substr(prefix.size());

    if (n.size() == 1) {
        return IsDigit(n[0]) ? n[0] - '0' : -1;
    }

    return n[0] == '1' && n[1] >= '0' && n[1] <= '5' ? 10 + (n[1] - '0') : -1;
}

void Put(std::string* s, const char* key, std::string_view value) {
    if (s->size() > 1) {
        *s += ", ";
    }

    *s += '"';
    *s += key;
    *s += "\": ";
    s->append(value.data(), value.size());
}

// A bass when ArrangementName is "Bass". *valid goes out false for an invalid native arrangement.
std::string Tuning(const Scanner& sc, const Object& arrangement, const Object& marker, const Object& tuning,
                   bool* valid) {
    static const char* const kStock[6] = {"string0", "string1", "string2", "string3", "string4", "string5"};
    std::string_view native[kMaxStrings];
    bool seen[kMaxStrings]{};
    const int count = static_cast<int>(std::min<size_t>(tuning.members.size(), kMaxStrings + 1));
    const Member* version = Find(sc, marker, "Version");
    const Member* name = Find(sc, arrangement, "ArrangementName");
    const bool bass = name && sc.Text(name->valueBegin, name->valueEnd) == "\"Bass\"";

    *valid = *valid && version && sc.Text(version->valueBegin, version->valueEnd) == "1" &&
             rsxr::NativeSlot(bass, count, 0) >= 0;

    for (const Member& m : tuning.members) {
        const int i = StringIndex(sc.Text(m.keyBegin, m.keyEnd));
        const std::string_view value = sc.Text(m.valueBegin, m.valueEnd);

        if (i < 0 || i >= count || i >= kMaxStrings || seen[i] || !IsOffset(value)) {
            *valid = false;
            continue;
        }

        seen[i] = true;
        native[i] = value;
    }

    std::string_view slots[rsxr::kStringCapacity];

    for (std::string_view& v : slots) {
        v = "0";
    }

    for (int i = 0; i < count && i < kMaxStrings; ++i) {
        const int slot = *valid ? rsxr::NativeSlot(bass, count, i) : i < 6 ? i : -1;

        if (slot >= 0 && seen[i]) {
            slots[slot] = native[i];
        }
    }

    std::string out = "{";

    for (int s = 0; s < 6; ++s) {
        Put(&out, kStock[s], slots[s]);
    }

    for (int s = int(rsxr::StockStrings(bass)); *valid && s < count; ++s) {
        Put(&out, rsxr::kSlotKeys[s], slots[s]);
    }

    return out + "}";
}

void AddSong(const Scanner& sc, const Object& arrangement, ManifestStats* stats) {
    const Member* key = Find(sc, arrangement, "SongKey");
    const std::string_view value = key ? sc.Text(key->valueBegin, key->valueEnd) : std::string_view();

    if (value.size() > 2 && value.front() == '"') {
        stats->extendedSongs.emplace_back(value.substr(1, value.size() - 2));
    }
}

// Removes the member at `index` together with one of the commas next to it.
Edit RemoveMember(const Object& o, size_t index) {
    const Member& m = o.members[index];

    if (index + 1 < o.members.size()) {
        return {m.begin, o.members[index + 1].begin, {}};
    }

    return {index > 0 ? o.members[index - 1].valueEnd : m.begin, m.valueEnd, {}};
}

// Applies edits that are sorted by position and don't overlap.
std::string Apply(std::string_view text, const std::vector<Edit>& edits) {
    std::string result;
    size_t at = 0;

    for (const Edit& e : edits) {
        result.append(text.substr(at, e.begin - at));
        result += e.text;
        at = e.end;
    }

    result.append(text.substr(at));

    return result;
}

// Adds the edits that turn a marked arrangement into the internal form. False if the arrangement is invalid, the edits
// then leave it with six strings.
bool ConvertArrangement(const Scanner& sc, const Object& o, const Member& marker, std::vector<Edit>* edits) {
    static const Object kNone;
    const Object& info = marker.object >= 0 ? sc.objects[static_cast<size_t>(marker.object)] : kNone;
    size_t tunings = 0;

    edits->push_back(RemoveMember(o, static_cast<size_t>(&marker - o.members.data())));

    for (const Member& m : o.members) {
        tunings += sc.Text(m.keyBegin, m.keyEnd) == "Tuning";
    }

    bool valid = tunings == 1;

    // Every Tuning member is rewritten, since the game's parser may keep the first or last repeated key.
    for (const Member& m : o.members) {
        if (sc.Text(m.keyBegin, m.keyEnd) != "Tuning") {
            continue;
        }

        if (m.object < 0) {
            valid = false;
            continue;
        }

        bool one = tunings == 1;
        std::string current = Tuning(sc, o, info, sc.objects[static_cast<size_t>(m.object)], &one);

        valid = valid && one;
        edits->push_back({m.valueBegin, m.valueEnd, std::move(current)});
    }

    return valid;
}

// The object value of the only member called `key`, else nullptr.
const Object* OnlyObject(const Scanner& sc, const Object& o, std::string_view key) {
    const Member* found = nullptr;

    for (const Member& m : o.members) {
        if (sc.Text(m.keyBegin, m.keyEnd) == key) {
            if (found) {
                return nullptr;
            }

            found = &m;
        }
    }

    return found && found->object >= 0 ? &sc.objects[static_cast<size_t>(found->object)] : nullptr;
}

// The key of an entry in upper case, or an empty string if it is not a PersistentID.
std::string EntryId(std::string_view key) {
    std::string id;

    if (key.size() != kPersistentIdLength) {
        return id;
    }

    for (char c : key) {
        if (c >= 'a' && c <= 'f') {
            c = static_cast<char>(c - 'a' + 'A');
        }

        if (!IsDigit(c) && (c < 'A' || c > 'F')) {
            return {};
        }

        id += c;
    }

    return id;
}

// Why the shared section can't be used, or nullptr if it is valid.
const char* CheckShared(const Scanner& sc, const Object* section, const Object* entries) {
    if (!section || section->members.empty()) {
        return "the section is not one object with entries";
    }

    if (!entries) {
        return "there is no single entry list";
    }

    std::unordered_set<std::string> ids;
    std::vector<Edit> unused;

    for (const Member& m : entries->members) {
        ids.insert(EntryId(sc.Text(m.keyBegin, m.keyEnd)));
    }

    for (const Member& m : section->members) {
        std::string id = EntryId(sc.Text(m.keyBegin, m.keyEnd));

        if (id.empty()) {
            return "an entry has no valid PersistentID";
        }

        if (!ids.insert(std::move(id)).second) {
            return "a PersistentID is used twice";
        }

        const Object* entry = m.object >= 0 ? &sc.objects[static_cast<size_t>(m.object)] : nullptr;
        const Object* attributes = entry ? OnlyObject(sc, *entry, "Attributes") : nullptr;

        if (!attributes || !OnlyObject(sc, *attributes, "ExtendedRange")) {
            return "an entry has no ExtendedRange marker";
        }

        unused.clear();

        if (!ConvertArrangement(sc, *attributes, *Find(sc, *attributes, "ExtendedRange"), &unused)) {
            return "an arrangement is invalid or needs a newer version of the mod";
        }
    }

    return nullptr;
}

// Moves the entries of the shared section to the end of the entry list. An invalid section is emptied instead, so that
// its arrangements are not converted. False if the text has no section.
bool MergeShared(const Scanner& sc, std::string_view text, std::string* out, ManifestStats* stats) {
    const size_t start = text.find_first_not_of(" \t\r\n", text.substr(0, kBom.size()) == kBom ? kBom.size() : 0);

    if (text[start] != '{') {
        return false;  // the first object is only the outermost one if the text starts with it
    }

    const Object& root = sc.objects[0];
    const Member* member = Find(sc, root, kSharedSection);

    if (!member) {
        return false;
    }

    const Object* section = OnlyObject(sc, root, kSharedSection);
    const Object* entries = OnlyObject(sc, root, kEntries);
    std::vector<Edit> edits;

    stats->sectionProblem = CheckShared(sc, section, entries);

    if (stats->sectionProblem) {
        for (const Member& m : root.members) {
            if (sc.Text(m.keyBegin, m.keyEnd) == kSharedSection) {
                edits.push_back({m.valueBegin, m.valueEnd, "null"});
            }
        }

        *out = Apply(text, edits);

        return true;
    }

    const size_t first = section->members.front().begin, last = section->members.back().valueEnd;
    const bool empty = entries->members.empty();
    const size_t at = empty ? Find(sc, root, kEntries)->valueBegin + 1 : entries->members.back().valueEnd;

    edits.push_back({at, at, (empty ? "" : ", ") + std::string(sc.Text(first, last))});
    edits.push_back(RemoveMember(root, static_cast<size_t>(member - root.members.data())));
    std::sort(edits.begin(), edits.end(), [](const Edit& a, const Edit& b) { return a.begin < b.begin; });
    *out = Apply(text, edits);
    stats->shared = static_cast<int>(section->members.size());

    return true;
}

// Converts the marked arrangements to the internal form. False if there are none.
bool ConvertMarked(const Scanner& sc, std::string_view text, std::string* out, ManifestStats* found) {
    std::vector<Edit> edits;

    for (const Object& o : sc.objects) {
        const Member* marker = Find(sc, o, "ExtendedRange");

        if (!marker) {
            continue;
        }

        const bool valid = ConvertArrangement(sc, o, *marker, &edits);

        ++(valid ? found->rewritten : found->bad);

        if (valid) {
            AddSong(sc, o, found);
        }
    }

    if (edits.empty()) {
        return false;
    }

    // Spans nest, so an overlapping edit lies inside the outer one.
    std::sort(edits.begin(), edits.end(), [](const Edit& a, const Edit& b) { return a.begin < b.begin; });

    size_t kept = 0;

    for (size_t i = 1; i < edits.size(); ++i) {
        if (edits[i].begin >= edits[kept].end) {
            edits[++kept] = std::move(edits[i]);
        }
    }

    edits.resize(kept + 1);
    *out = Apply(text, edits);

    return true;
}

bool Rewrite(const char* text, size_t size, std::string* out, ManifestStats* stats) {
    const std::string_view all(text, size);
    Scanner sc(text, size);
    ManifestStats found;
    std::string merged;
    bool changed;

    sc.Run();

    if (MergeShared(sc, all, &merged, &found)) {
        Scanner again(merged.data(), merged.size());

        again.Run();
        changed = ConvertMarked(again, merged, out, &found);
    } else {
        changed = ConvertMarked(sc, all, out, &found);
    }

    if (stats) {
        *stats = std::move(found);
    }

    return changed;
}
}  // namespace

size_t JsonExtent(const char* text, size_t limit) {
    if (!text) {
        return 0;
    }

    size_t at = 0;

    // Byte by byte: a two-byte "{}" need not have a third byte behind it.
    if (limit >= kBom.size() && text[0] == kBom[0] && text[1] == kBom[1] && text[2] == kBom[2]) {
        at = kBom.size();
    }

    while (at < limit && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r' || text[at] == '\n')) {
        ++at;
    }

    if (at >= limit || (text[at] != '{' && text[at] != '[')) {
        return 0;
    }

    size_t depth = 0;
    bool inString = false;

    for (; at < limit && text[at]; ++at) {
        const char c = text[at];

        if (inString) {
            if (c == '\\') {
                if (++at >= limit || !text[at]) {
                    return 0;
                }
            } else if (c == '"') {
                inString = false;
            }
        } else if (c == '"') {
            inString = true;
        } else if (c == '{' || c == '[') {
            ++depth;
        } else if ((c == '}' || c == ']') && --depth == 0) {
            return at + 1;
        }
    }

    return 0;
}

bool RewriteManifest(const char* text, size_t size, std::string* out, ManifestStats* stats) {
    if (!text || !out || size > kMaxManifestText) {
        return false;
    }

    const std::string_view all(text, size);

    if (all.find(kMarker) == std::string_view::npos && all.find(kOurKeys) == std::string_view::npos) {
        return false;
    }

    try {
        return Rewrite(text, size, out, stats);
    } catch (...) {
        if (stats && all.find(kSharedSection) != std::string_view::npos) {
            stats->sectionProblem = "the text is not valid";
        }

        return false;  // not accepted or out of memory, the game parses the original
    }
}
}  // namespace rsxrnative

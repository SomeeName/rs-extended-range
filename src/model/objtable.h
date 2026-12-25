#pragma once
#include <cstddef>

// A small fixed table of per-object state keyed by object address, with Key{} marking a free entry. A full table
// evicts round robin. No heap and no locks, each caller keeps its own threading rule.

namespace rsxr {
template <class Key, class Value, size_t N>
class ObjTable {
public:
    struct Entry {
        Key key;
        Value value;
    };

    Value* Find(Key key) {
        if (key == Key{}) {
            return nullptr;
        }

        for (Entry& e : entries_) {
            if (e.key == key) {
                return &e.value;
            }
        }

        return nullptr;
    }

    const Value* Find(Key key) const { return const_cast<ObjTable*>(this)->Find(key); }

    // Uses the key's entry, else a free one, else the next in turn. Key{} goes to a scratch slot.
    Value& Put(Key key, const Value& value) {
        if (key == Key{}) {
            scratch_ = value;
            return scratch_;
        }

        Entry* slot = nullptr;

        for (Entry& e : entries_) {
            if (e.key == key) {
                slot = &e;
                break;
            }
        }

        if (!slot) {
            for (Entry& e : entries_) {
                if (e.key == Key{}) {
                    slot = &e;
                    break;
                }
            }
        }

        if (!slot) {
            slot = &entries_[next_];
            next_ = (next_ + 1) % N;
        }

        slot->key = key;
        slot->value = value;

        return slot->value;
    }

    // The value is reset to Value{}.
    void Erase(Key key) {
        if (key == Key{}) {
            return;
        }

        for (Entry& e : entries_) {
            if (e.key == key) {
                e = Entry{};
            }
        }
    }

    void Clear() {
        for (Entry& e : entries_) {
            e = Entry{};
        }
    }

    Entry* begin() { return entries_; }

    Entry* end() { return entries_ + N; }

    const Entry* begin() const { return entries_; }

    const Entry* end() const { return entries_ + N; }

private:
    Entry entries_[N] = {};
    size_t next_ = 0;
    Value scratch_{};  // Put(Key{})'s result
};
}  // namespace rsxr

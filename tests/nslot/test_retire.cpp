// Deferred free of unpublished T8/C8 arrays. Lookups run without the lock, so an array is freed only after a later
// song free and at least one second after it was unpublished.
#include "features/extras/extras.h"
#include "features/nslot/hooks.h"
#include "features/nslot/nslot.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <exception>
#include <memory>
#include <type_traits>
#include <vector>

// The allocation counters are private extras. A public build checks only the retired-array count.
#if RSXR_PRIVATE
#define CHECK_LIVE(kind, n) CHECK_EQ(RsxrAlloc_Live(kind), n)
#define ALLOC_RESET() RsxrAlloc_ResetForTests()
#else
#define CHECK_LIVE(kind, n) ((void)0)
#define ALLOC_RESET() ((void)0)
#endif

namespace {
struct FakeSong {
    alignas(16) uint8_t b[0x200] = {};
    std::vector<uint8_t> tpl, cn, tuning;

    FakeSong(uint32_t templates, uint32_t chordNotes)
        : tpl(templates * rsxrns::kTplSize + 1), cn(chordNotes * rsxrns::kCnSize + 1), tuning(12) {
        auto vec = [&](uint32_t off, std::vector<uint8_t>& v, size_t used) {
            const uintptr_t begin = reinterpret_cast<uintptr_t>(v.data());
            const uintptr_t end = begin + used;

            std::memcpy(b + off, &begin, 4);
            std::memcpy(b + off + 4, &end, 4);
        };

        vec(0x94, tpl, templates * rsxrns::kTplSize);
        vec(0xAC, cn, chordNotes * rsxrns::kCnSize);
        vec(0x110, tuning, 12);
        vec(0x40, tpl, 0);

        for (uint32_t t = 0; t < templates; ++t) {
            tpl[t * rsxrns::kTplSize + rsxrns::kTplFrets] = static_cast<uint8_t>(kFret + t);  // string 0 fret per id
        }
    }

    static constexpr uint8_t kFret = 5;

    // A recycled song object reloaded with fewer, or again all, of its templates.
    void SetTemplates(uint32_t n) {
        const uintptr_t end = reinterpret_cast<uintptr_t>(tpl.data()) + n * rsxrns::kTplSize;

        std::memcpy(b + 0x98, &end, 4);
    }

    uint32_t TplBegin() const { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(tpl.data())); }
};

volatile uint64_t g_now = 0;

uint64_t ManualTick() {
    return g_now;
}

// A registered song that is never loaded. Freeing it is a song free, the safe point of the deferred free.
void OtherSongFreed() {
    static uint8_t other[0x200];

    RsxrNs_OnSongFree(other);
}

void Begin(uint64_t (*tick)()) {
    RsxrNs_FreeRetiredForTests();
    ALLOC_RESET();
    g_now = 0;
    RsxrNs_SetTickForTests(tick);
}

void End() {
    RsxrNs_FreeRetiredForTests();
    RsxrNs_SetPoisonForTests(false);
    RsxrNs_SetTickForTests(nullptr);
    ALLOC_RESET();
}
}  // namespace

TEST(nslot_retired_arrays_survive_the_free_that_retired_them) {
    Begin(ManualTick);

    {
        FakeSong song(3, 2);

        RsxrNs_OnSngLoaded(song.b);
        RsxrNs_OnPostProcessed(song.b);
        const uint8_t* t8 = RsxrNs_T8ForSong(song.b, 1);

        CHECK(t8 != nullptr);
        uint8_t before[rsxrns::kT8Size];

        std::memcpy(before, t8, sizeof before);

        RsxrNs_OnSongFree(song.b);
        CHECK(RsxrNs_T8ForSong(song.b, 1) == nullptr);
        CHECK_EQ(RsxrNs_RetiredArrays(), 3);  // and the load's T8, which post-process replaced
        CHECK_LIVE(kAkNsT8, 2);
        CHECK_LIVE(kAkNsC8, 1);
        CHECK(std::memcmp(before, t8, sizeof before) == 0);  // a reader that kept the record still reads it

        g_now = 500;
        OtherSongFreed();  // a later song free, but too soon
        CHECK_EQ(RsxrNs_RetiredArrays(), 3);

        g_now = 5000;
        FakeSong next(3, 2);

        RsxrNs_OnSngLoaded(next.b);  // loads are not a safe point
        CHECK_EQ(RsxrNs_RetiredArrays(), 3);

        OtherSongFreed();  // a later song free after more than a second frees it
        CHECK_EQ(RsxrNs_RetiredArrays(), 0);
        CHECK_LIVE(kAkNsC8, 0);
        CHECK_LIVE(kAkNsT8, 1);

        RsxrNs_OnSongFree(next.b);
        g_now = 7000;
        OtherSongFreed();
        CHECK_LIVE(kAkNsT8, 0);
        CHECK_LIVE(kAkNsC8, 0);
    }

    End();
}

// Growing the list of the records Fixup added can fail. The next song load needs the same lock.
TEST(nslot_a_failed_fixup_lookup_does_not_keep_the_lock) {
    Begin(ManualTick);

    {
        FakeSong song(1, 2);
        auto block = std::make_shared<rsxrext::Block>();

        RsxrExt_Store(song.b, block);
        RsxrNs_OnSngLoaded(song.b);  // two loaded records, so record 2 was added by Fixup

        const uintptr_t cnEnd = reinterpret_cast<uintptr_t>(song.cn.data()) + rsxrns::kCnSize;
        bool threw = false;

        std::memcpy(song.b + rsxrnslot::kSongChordNotes + 4, &cnEnd,
                    4);  // fewer records than loaded: an impossible size

        try {
            RsxrNs_FixupKeepsMatch(song.b, 2, 0, 0);
        } catch (const std::exception&) {
            threw = true;
        }

        CHECK(threw);

        const HANDLE load = CreateThread(
            nullptr, 0,
            [](void* p) -> DWORD {
                RsxrNs_OnSngLoaded(p);

                return 0;
            },
            song.b, 0, nullptr);

        CHECK(load != nullptr);

        if (load) {
            rsxrtest::Join(load);
        }

        RsxrNs_OnSongFree(song.b);
        RsxrExt_Store(song.b, nullptr);
    }

    End();
}

TEST(nslot_rebuilds_retire_the_replaced_arrays) {
    Begin(ManualTick);

    {
        FakeSong song(2, 2);

        RsxrNs_OnSngLoaded(song.b);
        RsxrNs_OnPostProcessed(song.b);
        const uint8_t* held = RsxrNs_T8ForSong(song.b, 1);

        RsxrNs_OnPostProcessed(song.b);  // the held record is never rewritten
        CHECK_EQ(RsxrNs_RetiredArrays(), 3);
        CHECK_LIVE(kAkNsT8, 3);
        CHECK_LIVE(kAkNsC8, 2);
        CHECK(RsxrNs_T8ForSong(song.b, 1) != held);
        CHECK_EQ(held[rsxrns::kT8Frets], FakeSong::kFret + 1);

        g_now = 2000;
        OtherSongFreed();
        CHECK_EQ(RsxrNs_RetiredArrays(), 0);
        CHECK_LIVE(kAkNsT8, 1);
        CHECK_LIVE(kAkNsC8, 1);
        CHECK(RsxrNs_T8ForSong(song.b, 0) != nullptr);

        RsxrNs_OnSongFree(song.b);
    }

    End();
}

TEST(nslot_poisoned_free_is_visible_to_a_late_reader) {
    // The stress tests rely on this. With poisoning on, a freed array reads as RsxrNs_kPoison.
    Begin(ManualTick);
    RsxrNs_SetPoisonForTests(true);

    {
        FakeSong song(2, 2);

        RsxrNs_OnSngLoaded(song.b);
        const uint8_t* t8 = RsxrNs_T8ForSong(song.b, 0);

        CHECK(t8 != nullptr);
        CHECK_EQ(t8[rsxrns::kT8Frets], FakeSong::kFret);

        RsxrNs_OnSongFree(song.b);
        CHECK_EQ(t8[rsxrns::kT8Frets], FakeSong::kFret);  // retired, not freed
        g_now = 2000;
        OtherSongFreed();
        CHECK_EQ(t8[rsxrns::kT8Frets], RsxrNs_kPoison);
    }

    End();
}

TEST(nslot_read_entry_copies_a_registered_entry) {
    Begin(ManualTick);

    {
        FakeSong song(3, 2);

        RsxrNs_OnSngLoaded(song.b);
        int found = 0;

        for (int i = 0; i < kRsxrNsEntries; ++i) {
            RsxrNsEntry e;

            CHECK(RsxrNs_ReadEntry(i, &e));

            if (e.song == reinterpret_cast<uintptr_t>(song.b)) {
                ++found;
                CHECK_EQ(e.tplBegin, static_cast<uintptr_t>(song.TplBegin()));
                CHECK_EQ(e.tplCount, 3u);
                CHECK(e.t8 == reinterpret_cast<uintptr_t>(RsxrNs_T8ForSong(song.b, 0)));
            }
        }

        CHECK_EQ(found, 1);
        RsxrNsEntry e;

        CHECK(!RsxrNs_ReadEntry(-1, &e));
        CHECK(!RsxrNs_ReadEntry(kRsxrNsEntries, &e));

        RsxrNs_OnSongFree(song.b);
    }

    End();
}

namespace {
constexpr int kStressReaders = 3;

struct StressShared {
    volatile uint32_t begin = 0;  // stable for the test
    volatile long stop = 0;
    volatile long started = 0;
    volatile long passes[kStressReaders] = {};  // finished passes of each reader
    volatile long bad = 0;
    uint8_t slots = 0;
    uint8_t emptySlots = 0;
};

// A lookup returns the song's record `id` or the empty record. A freed array reads as poison, and a record mixing a
// new array with an old count reads past the new block.
bool Valid(const StressShared& s, uint32_t id, const uint8_t* copy) {
    const uint8_t fret = copy[rsxrns::kT8Frets], slots = copy[rsxrns::kT8Slots];

    return (fret == FakeSong::kFret + id && slots == s.slots) || (fret == 0xFF && slots == s.emptySlots);
}

DWORD WINAPI StressReader(LPVOID arg) {
    auto* s = static_cast<StressShared*>(arg);
    const long reader = InterlockedIncrement(&s->started) - 1;

    while (!InterlockedCompareExchange(&s->stop, 0, 0)) {
        for (uint32_t id = 0; id < 4; ++id) {
            const auto* r = reinterpret_cast<const uint8_t*>(RsxrNs_TplRecord(s->begin, id));
            uint8_t copy[rsxrns::kT8Size];

            std::memcpy(copy, r, sizeof copy);
            if (!Valid(*s, id, copy)) {
                InterlockedIncrement(&s->bad);
            }
        }

        InterlockedIncrement(&s->passes[reader]);
        SwitchToThread();  // lets the writer run when there are fewer free cores than threads
    }

    return 0;
}

// Waits until no reader can still hold a record it looked up before this call. Each one has to finish the pass it is in
// and a whole new one.
void WaitForReaders(StressShared& s) {
    long before[kStressReaders];

    for (int i = 0; i < kStressReaders; ++i) {
        before[i] = InterlockedCompareExchange(&s.passes[i], 0, 0);
    }

    for (int i = 0; i < kStressReaders; ++i) {
        while (InterlockedCompareExchange(&s.passes[i], 0, 0) - before[i] < 2) {
            SwitchToThread();
        }
    }
}
}  // namespace

TEST(nslot_lock_free_readers_never_see_a_freed_or_torn_array_under_song_churn) {
    Begin(ManualTick);
    RsxrNs_SetPoisonForTests(true);

    {
        FakeSong song(4, 2);
        StressShared shared;

        RsxrNs_OnSngLoaded(song.b);
        RsxrNs_OnPostProcessed(song.b);
        shared.begin = song.TplBegin();
        shared.slots = reinterpret_cast<const uint8_t*>(RsxrNs_TplRecord(shared.begin, 0))[rsxrns::kT8Slots];
        shared.emptySlots = reinterpret_cast<const uint8_t*>(RsxrNs_TplRecord(0, 0))[rsxrns::kT8Slots];
        CHECK_EQ(reinterpret_cast<const uint8_t*>(RsxrNs_TplRecord(shared.begin, 3))[rsxrns::kT8Frets],
                 FakeSong::kFret + 3);
        CHECK(RsxrNs_kPoison != shared.slots && RsxrNs_kPoison != shared.emptySlots);

        HANDLE readers[kStressReaders];

        for (HANDLE& h : readers) {
            h = rsxrtest::Must(CreateThread(nullptr, 0, StressReader, &shared, 0, nullptr), "CreateThread");
        }

        // The writer churns the same song object. It reloads with four or one templates, post-processes and frees.
        // A second passes only after all readers moved on. In the game no read takes that long, but on a busy PC a
        // reader of this test can be paused for longer than the loop needs for many rounds.
        for (int i = 0; i < 3000; ++i) {
            if (i % 4 == 0) {
                WaitForReaders(shared);
                g_now += 1000;
            }

            song.SetTemplates((i % 2 != 0) ? 1u : 4u);
            RsxrNs_OnSngLoaded(song.b);
            if (i % 5 == 0) {
                RsxrNs_OnPostProcessed(song.b);
            }
            if (i % 3 == 0) {
                RsxrNs_OnSongFree(song.b);
            } else {
                OtherSongFreed();
            }
            CHECK(RsxrNs_RetiredArrays() < 128);  // frees release everything older than a second
        }

        InterlockedExchange(&shared.stop, 1);
        WaitForMultipleObjects(kStressReaders, readers, TRUE, INFINITE);

        for (HANDLE h : readers) {
            CloseHandle(h);
        }

        CHECK_EQ(shared.bad, 0);

        RsxrNs_OnSongFree(song.b);
        g_now += 2000;
        OtherSongFreed();
        CHECK_EQ(RsxrNs_RetiredArrays(), 0);
        CHECK_LIVE(kAkNsT8, 0);
        CHECK_LIVE(kAkNsC8, 0);
    }

    End();
}

namespace {
struct TornShared {
    uint32_t begin = 0;
    volatile long stop = 0;
    volatile long reads = 0;
    volatile long bad = 0;
};

DWORD WINAPI TornReader(LPVOID arg) {
    auto* s = static_cast<TornShared*>(arg);

    while (!InterlockedCompareExchange(&s->stop, 0, 0)) {
        const auto* r = reinterpret_cast<const uint8_t*>(RsxrNs_TplRecord(s->begin, 3));
        const uint8_t fret = r[rsxrns::kT8Frets];

        if (fret != FakeSong::kFret + 3 && fret != 0xFF) {  // record 3 of the big array, or the empty record
            InterlockedIncrement(&s->bad);
        }
        InterlockedIncrement(&s->reads);
    }

    return 0;
}
}  // namespace

TEST(nslot_lookups_never_combine_an_array_and_a_count_from_different_builds) {
    // A writer republishes the same begin with a smaller array. Array and count change in two steps with a pause
    // between, and the write sequence makes a reader treat that as a miss.
    std::vector<uint8_t> big(4 * rsxrns::kT8Size), small(4 * rsxrns::kT8Size, RsxrNs_kPoison);

    for (uint32_t id = 0; id < 4; ++id) {
        big[id * rsxrns::kT8Size + rsxrns::kT8Frets] = static_cast<uint8_t>(FakeSong::kFret + id);
    }

    small[rsxrns::kT8Frets] = FakeSong::kFret;  // one record, the rest is poison

    static uint8_t stockTemplates[4 * rsxrns::kTplSize];
    RsxrNsEntry& e = g_rsxr_ns[kRsxrNsEntries - 1];
    rsxrtest::Restore restore(e);
    const uintptr_t bigArray = reinterpret_cast<uintptr_t>(big.data());
    const uintptr_t smallArray = reinterpret_cast<uintptr_t>(small.data());
    TornShared shared;

    shared.begin = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(stockTemplates));
    e = {shared.begin, 4, bigArray, 0, 0, 0, reinterpret_cast<uintptr_t>(stockTemplates), 0};

    HANDLE readers[3];

    for (HANDLE& h : readers) {
        h = rsxrtest::Must(CreateThread(nullptr, 0, TornReader, &shared, 0, nullptr), "CreateThread");
    }

    auto volatileStore = [](auto& field, auto value) {
        *reinterpret_cast<volatile std::remove_reference_t<decltype(field)>*>(&field) = value;
    };

    for (int i = 0; i < 20000; ++i) {
        const bool toSmall = (i % 2) == 0;
        RsxrNsWriteGuard w(&e);

        InterlockedExchange(reinterpret_cast<volatile LONG*>(&e.tplBegin), 0);
        volatileStore(e.t8, toSmall ? smallArray : bigArray);

        for (int spin = 0; spin < 200; ++spin) {
            YieldProcessor();
        }

        volatileStore(e.tplCount, toSmall ? 1u : 4u);
        InterlockedExchange(reinterpret_cast<volatile LONG*>(&e.tplBegin), static_cast<LONG>(shared.begin));
    }

    InterlockedExchange(&shared.stop, 1);
    WaitForMultipleObjects(3, readers, TRUE, INFINITE);

    for (HANDLE h : readers) {
        CloseHandle(h);
    }

    CHECK(shared.reads > 0);
    CHECK_EQ(shared.bad, 0);
}

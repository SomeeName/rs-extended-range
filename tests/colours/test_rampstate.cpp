#include "features/colours/colours.h"
#include "features/pitch/pitch.h"
#include "hook_rules.h"
#include "platform/log.h"
#include "test.h"
#include <cstring>
#include <string>
#include <vector>

namespace {
std::vector<std::string>& Lines() {
    static std::vector<std::string> v;

    return v;
}

void Capture(const char* msg) {
    Lines().push_back(msg);
}

struct Capturing {
    Capturing() {
        Lines().clear();
        RsxrLog_SetSink(Capture);
    }

    ~Capturing() { RsxrLog_SetSink(nullptr); }
};

// Distinct fake texture pointers: compared, never dereferenced.
void* Tex(uintptr_t i) {
    return reinterpret_cast<void*>(0x10000000u + i * 0x100u);
}

void SetState(void* d3d, RsxrCandState s) {
    RsxrCand* c = RsxrCand_Find(d3d);

    CHECK(c != nullptr);
    if (c) {
        c->state = s;
    }
}
}  // namespace

TEST(repaint_all_sends_painted_ramps_back_to_pending_only) {
    RsxrCand_ResetForTests();
    RsxrCand_Add(Tex(1), RsxrFamily::Note, "n");
    RsxrCand_Add(Tex(2), RsxrFamily::Additive, "a");
    RsxrCand_Add(Tex(3), RsxrFamily::Note, "r");
    RsxrCand_Add(Tex(4), RsxrFamily::Embedded, "e");
    SetState(Tex(1), RsxrCandState::Painted);
    SetState(Tex(2), RsxrCandState::Painted);
    SetState(Tex(3), RsxrCandState::Refused);
    SetState(Tex(4), RsxrCandState::Busy);
    CHECK_EQ(RsxrCand_RepaintAll(), 2u);
    CHECK(RsxrCand_Find(Tex(1))->state == RsxrCandState::Pending);
    CHECK(RsxrCand_Find(Tex(2))->state == RsxrCandState::Pending);
    CHECK(RsxrCand_Find(Tex(3))->state == RsxrCandState::Refused);  // left as it is: no new colours help
    CHECK(RsxrCand_Find(Tex(4))->state == RsxrCandState::Busy);     // the render thread owns it
    CHECK_EQ(RsxrCand_RepaintAll(), 0u);
    RsxrCand_ResetForTests();
}

TEST(cand_add_is_idempotent_and_bounded) {
    RsxrCand_ResetForTests();
    const int a = RsxrCand_Add(Tex(1), RsxrFamily::Note, "n");

    CHECK_EQ(a, 0);
    CHECK_EQ(RsxrCand_Add(Tex(1), RsxrFamily::Note, "n"), a);

    for (int i = 1; i < kRsxrMaxCands; ++i) {
        CHECK_EQ(RsxrCand_Add(Tex(1 + i), RsxrFamily::Additive, "a"), i);
    }

    CHECK_EQ(RsxrCand_Count(), kRsxrMaxCands);
    CHECK_EQ(RsxrCand_Add(Tex(100), RsxrFamily::Note, "one too many"), -1);
    CHECK_EQ(RsxrCand_Count(), kRsxrMaxCands);
    CHECK(RsxrCand_Find(Tex(1))->state == RsxrCandState::Pending);
    CHECK(RsxrCand_Find(Tex(1))->family == RsxrFamily::Note);
    RsxrCand_ResetForTests();
    CHECK_EQ(RsxrCand_Count(), 0);
}

TEST(cand_add_truncates_the_path) {
    RsxrCand_ResetForTests();
    const std::string longPath(300, 'x');

    RsxrCand_Add(Tex(1), RsxrFamily::Note, longPath.c_str());
    RsxrCand_Add(Tex(2), RsxrFamily::Note, nullptr);
    CHECK_EQ(std::strlen(RsxrCand_Find(Tex(1))->path), sizeof(RsxrCand::path) - 1);
    CHECK_EQ(RsxrCand_Find(Tex(2))->path[0], '\0');
    RsxrCand_ResetForTests();
}

TEST(cand_find_compares_pointers_only) {
    RsxrCand_ResetForTests();
    CHECK(RsxrCand_Find(reinterpret_cast<void*>(0x1)) == nullptr);
    RsxrCand_Add(Tex(1), RsxrFamily::Note, "n");
    CHECK(RsxrCand_Find(reinterpret_cast<void*>(0x1)) == nullptr);
    CHECK(RsxrCand_Find(nullptr) == nullptr);
    CHECK(RsxrCand_Find(Tex(1)) != nullptr);
    RsxrCand_ResetForTests();
}

TEST(log_stats_line_format) {
    RsxrCand_ResetForTests();
    RsxrCand_Add(Tex(1), RsxrFamily::Note, "n");
    SetState(Tex(1), RsxrCandState::Painted);
    Capturing cap;

    RsxrRamp_LogStats();
    CHECK_EQ(Lines().size(), size_t(1));
    if (!Lines().empty()) {
        CHECK_EQ(Lines()[0], std::string("ramp stats: paints=0 paint-failures=0 faults=0 candidates 1 (painted 1, "
                                         "refused 0, retry 0, pending 0)"));
    }
    Lines().clear();
    RsxrRamp_CountPaint(true);
    RsxrRamp_CountPaint(true);
    RsxrRamp_CountPaint(false);
    RsxrRamp_CountFault();
    RsxrCand_Add(Tex(2), RsxrFamily::Additive, "a");
    RsxrRamp_LogStats();
    if (!Lines().empty()) {
        CHECK_EQ(Lines()[0], std::string("ramp stats: paints=2 paint-failures=1 faults=1 candidates 2 (painted 1, "
                                         "refused 0, retry 0, pending 1)"));
    }
    RsxrCand_ResetForTests();
}

// Batch B review: stale entries must leave the table (no match after address reuse, no exhaustion by re-walks).
TEST(cand_retire_frees_the_slot) {
    RsxrCand_ResetForTests();
    RsxrCand_Add(Tex(1), RsxrFamily::Note, "n", 0x1000);
    RsxrCand_Add(Tex(2), RsxrFamily::Additive, "a", 0x2000);
    SetState(Tex(1), RsxrCandState::Painted);
    SetState(Tex(2), RsxrCandState::Refused);
    RsxrCand* a = RsxrCand_Find(Tex(2));

    CHECK(a && a->obj == 0x2000);
    CHECK(!RsxrCand_Retire(a, Tex(3), false));  // another pointer: not this entry
    CHECK(RsxrCand_Retire(a, Tex(2), false));
    CHECK(RsxrCand_Find(Tex(2)) == nullptr);  // never matches again
    // The retired slot is reused: the table never grows past live entries + 1.
    CHECK_EQ(RsxrCand_Add(Tex(4), RsxrFamily::Note, "n4", 0x4000), 1);
    CHECK(RsxrCand_Find(Tex(4)) && RsxrCand_Find(Tex(4))->state == RsxrCandState::Pending);
    CHECK_EQ(RsxrCand_Count(), 2);
    // A painted entry holds no reference: the worker retires it at once (slot 0 reused next).
    CHECK(RsxrCand_Retire(RsxrCand_Find(Tex(1)), Tex(1), false));
    CHECK_EQ(RsxrCand_Add(Tex(5), RsxrFamily::Note, "n5", 0x5000), 0);
    RsxrCand_ResetForTests();
}

TEST(cand_claim_is_exclusive_and_blocks_retire) {
    RsxrCand_ResetForTests();
    RsxrCand_Add(Tex(1), RsxrFamily::Note, "n", 0x1000);
    RsxrCand* c = RsxrCand_Find(Tex(1));

    CHECK(c && RsxrCand_Claim(c, Tex(1)));
    CHECK(c->state == RsxrCandState::Busy);
    CHECK(!RsxrCand_Claim(c, Tex(1)));          // already busy
    CHECK(!RsxrCand_Retire(c, Tex(1), false));  // the worker cannot retire it while busy
    c->state = RsxrCandState::Retry;
    CHECK(RsxrCand_Claim(c, Tex(1)));  // Retry can be claimed again
    c->state = RsxrCandState::Refused;
    CHECK(!RsxrCand_Claim(c, Tex(1)));  // Refused is final for Claim
    c->state = RsxrCandState::Painted;
    CHECK(!RsxrCand_Claim(c, Tex(1)));  // Painted waits for RepaintAll
    CHECK(!RsxrCand_Claim(c, Tex(2)));
    c->state = RsxrCandState::Busy;
    CHECK(RsxrCand_Retire(c, Tex(1), true));  // the render thread (owner) can
    RsxrCand_ResetForTests();
}

TEST(cand_retired_and_busy_in_the_stats) {
    RsxrCand_ResetForTests();
    RsxrCand_Add(Tex(1), RsxrFamily::Note, "n", 0);
    RsxrCand_Add(Tex(2), RsxrFamily::Note, "n", 0);
    RsxrCand_Claim(RsxrCand_Find(Tex(1)), Tex(1));          // busy counts as pending
    RsxrCand_Retire(RsxrCand_Find(Tex(2)), Tex(2), false);  // retired is not a candidate any more
    CHECK(RsxrCand_At(1) && RsxrCand_At(1)->state == RsxrCandState::Retired);
    CHECK(RsxrCand_At(2) == nullptr && RsxrCand_At(-1) == nullptr);
    Capturing cap;

    RsxrRamp_LogStats();
    if (!Lines().empty()) {
        CHECK_EQ(Lines()[0], std::string("ramp stats: paints=0 paint-failures=0 faults=0 candidates 1 (painted 0, "
                                         "refused 0, retry 0, pending 1)"));
    }
    RsxrCand_ResetForTests();
}

TEST(song_setup_logs_the_ramp_stats) {
    RsxrCand_ResetForTests();
    Capturing cap;
    std::vector<uint8_t> det(0x13B8);  // detector without owner: no matcher
    std::vector<int16_t> tuning(6, 0);
    const RsxrInt16Vec v{tuning.data(), tuning.data() + tuning.size()};

    Rsxr_OnSongTuning(nullptr, det.data(), &v);
    // The song setup line, then the ramp stats. Before them a pitch floor line may come, only for a detector address
    // not seen before (the heap may hand out an earlier test's buffer address), so it is not counted.
    const size_t n = Lines().size();

    CHECK(n == 2 || n == 3);

    if (n >= 2) {
        CHECK_EQ(Lines()[n - 2].rfind("song setup: ", 0), size_t(0));
        CHECK_EQ(Lines()[n - 1], std::string("ramp stats: paints=0 paint-failures=0 faults=0 candidates 0 (painted 0, "
                                             "refused 0, retry 0, pending 0)"));
    }
}

TEST(eager_pick_takes_pending_and_due_ramps_never_embedded_or_settled_ones) {
    constexpr uint32_t kNow = 5000, kLater = kNow + 1;

    RsxrCand_ResetForTests();
    CHECK(RsxrCand_NextEager(kNow) == nullptr);
    RsxrCand_Add(Tex(1), RsxrFamily::Embedded, "(NIF texture)");
    CHECK(RsxrCand_NextEager(kNow) == nullptr);  // embedded: candidates by size only, processed at their bind
    RsxrCand_Add(Tex(2), RsxrFamily::Note, "gameplay/tail/note_gradient_map.dds");
    CHECK(RsxrCand_NextEager(kNow) == RsxrCand_Find(Tex(2)));
    SetState(Tex(2), RsxrCandState::Busy);
    CHECK(RsxrCand_NextEager(kNow) == nullptr);
    SetState(Tex(2), RsxrCandState::Painted);
    RsxrCand_Add(Tex(3), RsxrFamily::Additive, "gameplay/stem/gradient_map_additive.dds");
    CHECK(RsxrCand_NextEager(kNow) == RsxrCand_Find(Tex(3)));
    SetState(Tex(3), RsxrCandState::Refused);
    CHECK(RsxrCand_NextEager(kNow) == nullptr);
    RsxrCand_Add(Tex(4), RsxrFamily::Note, "gameplay/note/note_gradient_map.dds");
    SetState(Tex(4), RsxrCandState::Retry);
    RsxrCand_Find(Tex(4))->retryAtMs = kLater;
    CHECK(RsxrCand_NextEager(kNow) == nullptr);  // retry not due yet
    CHECK(RsxrCand_NextEager(kLater) == RsxrCand_Find(Tex(4)));
    RsxrCand_Retire(RsxrCand_Find(Tex(4)), Tex(4), false);
    CHECK(RsxrCand_NextEager(kLater) == nullptr);  // retired slot
    RsxrCand_ResetForTests();
}

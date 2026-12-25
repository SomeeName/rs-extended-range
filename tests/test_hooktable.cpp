#include "platform/hooktable.h"
#include "platform/retry.h"
#include "test.h"
#include <cstring>

namespace {
const RsxrHook kFirstHooks[] = {Rsxr_Site("A1"), Rsxr_Site("SHARED"), Rsxr_Site("A2")};
const RsxrHook kSecondHooks[] = {Rsxr_Site("SHARED"), Rsxr_Site("B1")};
const RsxrHookTable kFirst{1, kFirstHooks, 3};
const RsxrHookTable kSecond{2, kSecondHooks, 2};
const RsxrHookTable kEmpty{3, nullptr, 0};
const RsxrHookTable* const kTables[] = {&kEmpty, &kFirst, &kSecond};
}  // namespace

TEST(hooktable_find_returns_the_row_of_the_first_table_that_has_the_id) {
    struct Case {
        const char* id;
        const RsxrHook* expected;
    };

    const Case cases[] = {
        {"A1", &kFirstHooks[0]},
        {"A2", &kFirstHooks[2]},
        {"SHARED", &kFirstHooks[1]},
        {"B1", &kSecondHooks[1]},
        {"A", nullptr},
        {"B1x", nullptr},
        {"", nullptr},
    };

    for (const Case& c : cases) {
        CHECK(Rsxr_FindHookIn(kTables, 3, c.id) == c.expected);
    }

    // Only the first n tables are searched.
    CHECK(Rsxr_FindHookIn(kTables, 2, "B1") == nullptr);
    CHECK(Rsxr_FindHookIn(kTables, 0, "A1") == nullptr);
}

TEST(hooktable_table_of_matches_rows_by_address_not_by_id) {
    CHECK(Rsxr_TableOf(kTables, 3, kFirstHooks[1]) == &kFirst);
    CHECK(Rsxr_TableOf(kTables, 3, kSecondHooks[0]) == &kSecond);
    CHECK(Rsxr_TableOf(kTables, 3, kSecondHooks[1]) == &kSecond);
    CHECK(Rsxr_TableOf(kTables, 2, kSecondHooks[1]) == nullptr);

    // A copy with the same id is a different row and belongs to no table.
    const RsxrHook copy = kFirstHooks[0];

    CHECK(std::strcmp(copy.id, "A1") == 0);
    CHECK(Rsxr_TableOf(kTables, 3, copy) == nullptr);
    CHECK(!kFirst.Has(copy));
    CHECK(kFirst.Has(kFirstHooks[0]));
    CHECK(!kEmpty.Has(kFirstHooks[0]));
}

TEST(retry_calls_the_attempt_until_it_succeeds_or_the_tries_run_out) {
    struct Case {
        int tries;
        int succeedOn;  // the call that returns true, or 0 for never
        int expectedCalls;
    };

    const Case cases[] = {
        {5, 1, 1}, {5, 3, 3}, {5, 5, 5}, {5, 0, 5}, {1, 0, 1}, {3, 4, 3}, {0, 1, 0},
    };

    for (const Case& c : cases) {
        int attempts = 0;
        const int calls = Rsxr_Retry(c.tries, 0, [&] {
            ++attempts;

            return attempts == c.succeedOn;
        });

        CHECK_EQ(calls, c.expectedCalls);
        CHECK_EQ(attempts, c.expectedCalls);
    }
}

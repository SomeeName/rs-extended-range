#include "test.h"
#include <cstring>
#include <exception>

namespace {
// Runs one test; an escaping C++ exception is a failure, not a crash that loses the summary.
void Run(const rsxrtest::Case& c) {
    try {
        c.fn();
    } catch (const std::exception& e) {
        std::printf("  exception: %s\n", e.what());
        rsxrtest::Fail(__FILE__, __LINE__, "test threw a C++ exception");
    } catch (...) {
        rsxrtest::Fail(__FILE__, __LINE__, "test threw a C++ exception");
    }
}

struct Options {
    const char* filter = nullptr;  // run only the tests whose name contains this text
    bool quiet = false;            // -q: print only failures, expected failures, skips and the summary
};

struct Totals {
    int ran = 0, expectedFailures = 0, skipped = 0;
};

// Runs one test with its retries and prints its result line.
void RunCase(const rsxrtest::Case& c, const Options& options, Totals& totals) {
    const int before = rsxrtest::Failures(), checksBefore = rsxrtest::Checks();

    ++totals.ran;
    rsxrtest::Skipped() = false;

    for (int attempt = 1; attempt <= c.attempts; ++attempt) {
        rsxrtest::SetupRetry() = nullptr;
        Run(c);
        if (!rsxrtest::SetupRetry() || rsxrtest::Failures() > before) {
            break;
        }

        if (attempt == c.attempts) {
            rsxrtest::Fail(__FILE__, __LINE__, rsxrtest::SetupRetry());
            break;
        }

        if (!options.quiet) {
            std::printf("RETRY %s (attempt %d of %d: %s)\n", c.name, attempt + 1, c.attempts, rsxrtest::SetupRetry());
        }
    }

    const bool ranChecks = rsxrtest::Checks() > checksBefore;

    // A test that evaluated no CHECK and did not Skip proved nothing: its setup returned early or it lost its
    // assertions. An expected failure must fail a real CHECK too, so this does not count as its failure.
    if (!ranChecks && !rsxrtest::Skipped() && !c.expectedFailure) {
        rsxrtest::Fail(__FILE__, __LINE__, "no CHECK ran (call rsxrtest::Skip for an environment skip)");
    }

    if (c.expectedFailure) {
        if (rsxrtest::Failures() > before) {
            rsxrtest::Failures() = before;
            ++totals.expectedFailures;
            std::printf("XFAIL %s: %s\n", c.name, c.expectedFailure);
        } else {
            rsxrtest::Fail(__FILE__, __LINE__, "unexpected pass: remove the XFAIL marker");
            std::printf("XPASS %s: %s\n", c.name, c.expectedFailure);
        }

        return;
    }

    const bool failed = rsxrtest::Failures() > before;

    if (!failed && rsxrtest::Skipped()) {
        ++totals.skipped;
    }

    if (failed || !ranChecks || !options.quiet) {
        std::printf("%s %s\n", failed ? "FAIL" : !ranChecks ? "skip" : "ok  ", c.name);
    }
}

// Reads the optional -q flag and test name filter. Returns false for an unknown flag or a second filter.
bool ParseArgs(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "-q") == 0) {
            options.quiet = true;
        } else if (argv[i][0] == '-' || options.filter) {
            return false;
        } else {
            options.filter = argv[i];
        }
    }

    return true;
}
}  // namespace

// Usage: rsxr_tests [-q] [filter]. With no arguments every test runs and each prints its result line.
int main(int argc, char** argv) {
    Options options;

    if (!ParseArgs(argc, argv, options)) {
        std::printf("usage: rsxr_tests [-q] [name filter]\n");
        return 2;
    }

    Totals totals;

    std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash must not swallow the name of the last finished test

    for (auto& c : rsxrtest::Cases()) {
        if (!options.filter || std::strstr(c.name, options.filter)) {
            RunCase(c, options, totals);
        }
    }

    if (totals.ran == 0) {
        std::printf("no test matches \"%s\"\n", options.filter ? options.filter : "");
        return 1;
    }

    std::printf("%d tests, %d failures, %d expected failures, %d skipped\n", totals.ran, rsxrtest::Failures(),
                totals.expectedFailures, totals.skipped);

    return rsxrtest::Failures() == 0 ? 0 : 1;
}

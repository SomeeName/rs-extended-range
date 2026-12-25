#pragma once

void Rsxr_SleepMs(unsigned ms);

// Calls attempt() until it returns true, at most `tries` times, sleeping pauseMs after every false. Used to wait for
// the game, like VMProtect unpacking .text. Returns the number of calls.
template <class Attempt>
int Rsxr_Retry(int tries, unsigned pauseMs, Attempt attempt) {
    int calls = 0;

    while (calls < tries) {
        ++calls;
        if (attempt()) {
            break;
        }

        Rsxr_SleepMs(pauseMs);
    }

    return calls;
}

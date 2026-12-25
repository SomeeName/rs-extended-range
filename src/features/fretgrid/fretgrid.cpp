// Native FretGrid logic without game access. The native-grid registry, grid migration and extra cells 6/7.
#include "features/fretgrid/fretgrid.h"
#include "model/instrument.h"
#include <cstring>

namespace rsxrfg {
namespace {
// Native-layout grids, game thread only. Registration cannot allocate or throw into FGCT. Only the end of its guitar
// removes a grid, since age cannot prove it dead. Exhaustion disables migration, so a native block is never treated as
// stock.
struct RegEntry {
    uintptr_t addr;
    const uint8_t* guitar;
};

RegEntry g_reg[kRegistryCapacity] = {};
bool g_regFault = false, g_regInject = false;
}  // namespace

void ResetRegistry() noexcept {
    for (auto& e : g_reg) {
        e = RegEntry{};
    }

    g_regFault = g_regInject = false;
}

bool MarkNative(const uint8_t* grid, const uint8_t* guitar) noexcept {
    if (!grid) {
        return true;
    }

    if (g_regInject) {
        g_regFault = true;
        return false;
    }  // test hook: a failed registration

    const uintptr_t a = reinterpret_cast<uintptr_t>(grid);
    RegEntry* slot = nullptr;

    for (auto& e : g_reg) {
        if (e.addr == a) {
            slot = &e;
            break;
        }

        if (!slot && !e.addr) {
            slot = &e;
        }
    }

    if (!slot) {
        g_regFault = true;
        return false;
    }

    *slot = RegEntry{a, guitar};

    return true;
}

void ForgetGuitar(const uint8_t* guitar) noexcept {
    if (!guitar) {
        return;
    }

    for (auto& e : g_reg) {
        if (e.guitar == guitar) {
            e = RegEntry{};
        }
    }
}

bool IsNative(const uint8_t* grid) noexcept {
    if (!grid) {
        return false;
    }

    const uintptr_t a = reinterpret_cast<uintptr_t>(grid);

    for (const auto& e : g_reg) {
        if (e.addr == a) {
            return true;
        }
    }

    return false;
}

bool NeedsMigration(const uint8_t* grid) noexcept {
    // After a failed registration an unknown grid may be native or stock: neither migrate nor update it.
    return grid && !g_regFault && !IsNative(grid);
}

unsigned RegistrySize() noexcept {
    unsigned n = 0;

    for (const auto& e : g_reg) {
        n += e.addr != 0;
    }

    return n;
}

bool RegistryFailed() noexcept {
    return g_regFault;
}

void DisableMigration() noexcept {
    g_regFault = true;
}

void InjectRegistryFailure(bool on) noexcept {
    g_regInject = on;
}

void MigrateGrid(const uint8_t* old, uint8_t* fresh) {
    std::memcpy(fresh, old, 4);  // header (owner)

    for (uint32_t r = 0; r < kFrets; ++r) {
        std::memcpy(fresh + kCellsOff + r * kRowNative, old + kCellsOff + r * kRowStock,
                    kRowStock);  // flag + cells 0-5
        std::memcpy(fresh + kWireBaseNative + r * kWireRowNative, old + kWireBaseStock + r * kWireRowStock,
                    kWireRowStock);
    }

    // the tail (fret bars, spans, flags) sits at the same offsets in both layouts
    constexpr uint32_t tail = rsxr::kGridTail;
    static_assert(tail == kWireBaseStock + kFrets * kWireRowStock, "the tail follows the stock wire rows");

    std::memcpy(fresh + tail, old + tail, kSizeStock - tail);
}

int FillExtraCells(uint8_t* grid, uint32_t frets) {
    if (frets > kFrets) {
        frets = kFrets;
    }
    int done = 0;

    for (uint32_t f = 0; f < frets; ++f) {
        const uint8_t* c0 = Cell(grid, f, 0);
        const uint8_t* c1 = Cell(grid, f, 1);

        if (!c0[0] || !c1[0]) {
            for (uint32_t s = kStock; s < kCapacity; ++s) {
                Cell(grid, f, s)[0] = 0;
            }

            continue;
        }

        // The extra strings continue the step from string 1 to string 0: string kStock + k - 1 sits k steps past
        // string 0, at (k + 1) a - k b.
        for (uint32_t s = kStock; s < kCapacity; ++s) {
            uint8_t* c = Cell(grid, f, s);
            const float k = float(s - kStock + 1);

            for (uint32_t i = 0; i < kCellLocalFloats; ++i) {
                float a, b;

                std::memcpy(&a, c0 + kCellLocal + 4 * i, 4);
                std::memcpy(&b, c1 + kCellLocal + 4 * i, 4);
                const float v = (k + 1.0f) * a - k * b;

                std::memcpy(c + kCellLocal + 4 * i, &v, 4);
            }

            c[0] = 1;
        }

        ++done;
    }

    return done;
}
}  // namespace rsxrfg

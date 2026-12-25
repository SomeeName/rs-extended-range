#include <cstdint>
#include <windows.h>
#include <cstdio>
static uint64_t nowMs = 0;
static uint64_t TestClock() { return nowMs; }
#define GetTickCount64 TestClock
#include "features/publish/grid.cpp"
#include "features/publish/hooks_grid.cpp"
#undef GetTickCount64
extern "C" uintptr_t g_rsxr_native_fretgrid = 1, g_rsxr_fg_row = rsxrfg::kRowNative;
extern "C" uintptr_t g_rsxr_publish_ports = 1;
void RsxrLog(const char*, ...) {}
int RsxrConfig_ReadInt(const wchar_t*, const wchar_t*, int def, const wchar_t*, int, int, bool*) { return def; }
const uint8_t* RsxrNs_AsT8(const void*) { return nullptr; }
extern "C" int RsxrGs_ExtraReady(uint8_t*) { return 0; }
extern "C" int RsxrGs_ExtraWhy(uint8_t*) { return 1; }
int rsxrfg::FillExtraCells(uint8_t*, uint32_t) { return 0; }
int main() {
    uint8_t grid[16] = {};
    // The null guitar makes GridBuild fault. A fault after a prior ordinary wait shares its original deadline.
    nowMs = 1000;
    if (NotReady(grid, 2) != 1) return 1;
    nowMs = 5999;
    if (RsxrPublish_GridBuild(grid, nullptr) != 1) return 2;
    nowMs = 6000;
    if (RsxrPublish_GridBuild(grid, nullptr) != 2) {
        std::puts("FAIL: persistent GridBuild fault bypasses shared 5s deadline"); return 4;
    }
    nowMs = 6001;
    if (RsxrPublish_GridBuild(grid, nullptr) != 2) return 5;
    std::puts("PASS: GridBuild faults share the bounded fallback");
}

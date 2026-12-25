#pragma once
#include <cstdint>

// Switches a hook row can depend on. Rsxr_ShouldPatch writes a row only when every switch its bits name is satisfied.
constexpr uint32_t kRsxrGatePegs = 1u << 0;  // native N-slot PegSet
constexpr uint32_t kRsxrGateStrings = 1u << 1;
constexpr uint32_t kRsxrGateFretgrid = 1u << 2;
constexpr uint32_t kRsxrGatePitch = 1u << 3;
constexpr uint32_t kRsxrGateNextgrid = 1u << 4;
constexpr uint32_t kRsxrGatePublish = 1u << 5;  // request + all five native prerequisites
constexpr uint32_t kRsxrGateTuner = 1u << 6;
constexpr uint32_t kRsxrGateClite = 1u << 7;
constexpr uint32_t kRsxrGateString7Line = 1u << 9;  // [neck] string7_line
constexpr uint32_t kRsxrGateChordloops = 1u << 11;
constexpr uint32_t kRsxrGateColours = 1u << 12;
constexpr uint32_t kRsxrGateTestVariant = 1u << 13;
constexpr uint32_t kRsxrGateGlow = 1u << 14;
constexpr uint32_t kRsxrGateDiagrams = 1u << 15;
constexpr uint32_t kRsxrGateMenuLoad = 1u << 16;
// Written later on the game thread instead of in the main batch. Only a marker, it switches nothing.
constexpr uint32_t kRsxrGateFgDeferred = 1u << 17;
constexpr uint32_t kRsxrGateTones = 1u << 18;
constexpr uint32_t kRsxrGateTuningFilter = 1u << 19;
constexpr uint32_t kRsxrGateArrangementLabels = 1u << 20;
constexpr uint32_t kRsxrGateSongLoad = 1u << 21;  // [fixes] song_load or its test delay

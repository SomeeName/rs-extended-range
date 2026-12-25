#pragma once
#include <cstdint>

// Native N-slot chord tracking for the technique tracker's chord evals over strings 0-7. A tracked chord (note mask
// 0x2000) gets a parent eval and, when its strings carry different techniques, one child eval per sounding string
// (Play_Tracker_AddNoteOrChord 0x874AB0). Children of strings 0-5 live in the parent's subEval[6] at +0xC04. The eval
// cannot grow (100 inline slots of 0xC28 bytes), so the children of strings 6/7 are bytes at +0xC1E/+0xC1F.
//
// RsxrNs_Aggregate replaces the three unrolled child queries 0x875780, 0x875A10 and 0x875C90 with one loop over eight
// strings. The result for strings 0-5 is the same bit for bit. The whole chord (eval +0xC1D) uses the parent's own
// flag pair. Per string, it ANDs the children's flag pair (field, field + 0x20). A child with neither +0x64 nor +0x84
// set fails the chord in 0x875780 and is skipped in the other two. A string query (stringPtr set, 0x875A10 and
// 0x875C90 only) reads that string's child alone.
namespace rsxrtrack {
constexpr uint32_t kEvalSize = 0xC28;
constexpr uint32_t kEvIsChord = 0xC1C, kEvWhole = 0xC1D, kEvSub = 0xC04;
// Child eval slot of string s of a parent eval (-1 = none).
int Child(const uint8_t* eval, int s);
uint8_t Aggregate(const uint8_t* eval, const uint8_t* tracker, int field, bool zeroOnEmpty, const uint8_t* stringPtr);

// The per-string technique checks UP1-UP3 and PD2-PD5 run their stock body over strings 0-5, then the same test on
// the eval's N-slot tails for strings 6/7. A tail string sounds when its midi is above 0.
// UP1-UP3 ask whether every sounding string is unpitched. True when a sounding tail string's mask lacks 0x400000,
// and the stock accumulator is cleared then.
bool TailPitched(const uint8_t* eval);
// PD2-PD4 ask whether all or no sounding strings pass a test. Each sounding tail string ANDs `result` with
// (mask & bits) != 0, or == 0 with `none`. With `byteMask` the mask is a byte. *lastTest gets the last test made and
// stays unchanged if no tail sounds.
uint8_t FoldTails(const uint8_t* eval, uint32_t bits, bool byteMask, bool none, uint8_t result, uint8_t* lastTest);
// PD5 continues the stock min/max of the slide distance slideTo - fret over the fretted tails (fret != 0).
// *lastDistance gets the last fretted tail's distance and stays unchanged if there is none.
int32_t ExtremeSlide(const uint8_t* eval, int32_t extreme, int32_t* lastDistance);
}  // namespace rsxrtrack

// AG1-AG3 (C++ mid-hooks, hooks_eval.cpp): ESI = parent eval, EDI = tracker (+8 = evals[0]), EDX = string pointer or 0.
extern "C" __declspec(dllexport) uint8_t __cdecl RsxrNs_Aggregate(const uint8_t* eval, const uint8_t* tracker,
                                                                  int field, int zeroOnEmpty, const uint8_t* stringPtr);

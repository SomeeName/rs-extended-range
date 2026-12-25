#pragma once
#include <cstdint>
#include <string>

// Extended tuning names for 7 and 8 string guitar and 5 and 6 string bass (issue #15). This is the logic only.
// The game side is hooks_names.cpp.
//
// The game names a tuning by matching strings 0..5 against the six-offset TuningDefinitions. Its matchers are
// 0x56C950 and 0x56C300 for the manifest and 0x5B7750 for the tuner. On a 7-string chart those offsets mean something
// else, so B Standard is all zero and showed as "E STANDARD". The hooks answer with the extended name instead.
//  - TJ hooks 0x56C950, which has the tuning JSON. It reads the keys before the original runs, because the original
//    frees the JSON, and sets both outputs afterwards.
//  - TU hooks 0x56C300, used by the eight UUID-based UI callers. TUT at 0x56C408 sees EDI = tuning and
//    [ebp-0x88] = attributes.
//  - TN hooks 0x5B7750, which gets an int[6]. It serves the tuner screens. We name it when TK read the extra keys
//    for exactly that array, or when the array is a native session's +0x50.
//
// Names follow the game's spelling and use flats. All six strings at offset k with the 7th string at k give
// "<note> Standard". The 7th string at k - 2 gives a drop such as "Drop A" or "Bb Drop Ab", and 3 to 5 below k
// gives a deeper drop such as "Drop G". A few exact alternates exist, such as Extended Drop D and Open G7.
// The name gets a mark, by default the suffix "7Str". Other extended charts get the game's own name with the mark.
// Charts without an Rsxr key are left alone.
//
// The game shows the localized name in upper case with the Unicode flat and sharp signs. We only do English,
// because 0x7BF420 passes text without "$" through unchanged. With a CentOffset the stock matchers append
// ": A<pitch>" (0x56C42C, 0x56CC2F), and we do the same.

namespace rsxrtn {

constexpr char kKey[] = "RsxrString6";

// t[0..5] are strings 0..5 and t[6] is RsxrString6, based on B1. Returns nullptr when there's no 7-string name.
const char* Name7(const int t[7]);
// String 6 is based on B1 and string 7 on F#1.
const char* Name8(const int t[8]);
constexpr char kKey8[] = "RsxrString7";

// prefix + " " + base + " " + suffix, leaving out empty parts.
std::string Compose(const char* base, const char* prefix, const char* suffix);

// Upper case, and note names like "Bb" get the Unicode flat or sharp sign in UTF-8.
std::string Display(const std::string& name);

// (int)(440 * 2^(cents / 1200)) with the game's float rounding (0x56C44D..0x56C480).
int ReferenceA(int cents);
// ": A<ReferenceA>", or "" for 0 cents like the game.
std::string Decoration(int cents);

// Adds the mark to a stock display text, before any ": A<n>" part. "E STANDARD: A436" gives "E STANDARD 7STR: A436".
std::string MarkStock(const std::string& stock, const char* prefix, const char* suffix);

// [tuner] names, name_prefix and name_suffix.
struct Config {
    bool on = true;
    char prefix[32] = "";
    char suffix[32] = "7Str";
};

// Display text for a known 7-string tuning. Empty for an unknown one, which the caller marks with MarkStock.
std::string KnownDisplay(const int t[7], const Config& c, int cents, bool decorate);
// The same for 8 strings.
std::string KnownDisplay8(const int t[8], const Config& c, int cents, bool decorate);

// Extended bass. RsxrString4 marks the low B (string 4) of a 5-string bass, RsxrString5 the high C of a 6-string.
// All offsets are in t[0..5]. When all other strings share one offset, the low B names the tuning like on the
// 7-string guitar, so BEADG is "B Standard". Otherwise it returns nullptr and the stock name gets marked.
constexpr char kKeyBass4[] = "RsxrString4";
constexpr char kKeyBass5[] = "RsxrString5";
const char* NameBass(const int t[6], int strings);
// Replaces the first '7' of the mark with the string count, so "7Str" becomes "5Str". Without a '7' it gives "<n>Str".
std::string SuffixN(const char* suffix7, int strings);
std::string KnownDisplayBass(const int t[6], int strings, const Config& c, int cents, bool decorate);

// Full: "Bass (5 str)". Short: "Bass (5)", for the Nonstop Play hub, whose narrow field cuts the full one off.
enum class CountStyle { Full, Short };

// The arrangement label with the string count. An empty label or a count of 0 stays as is.
std::string LabelWithCount(const std::string& label, int strings, CountStyle style);

}  // namespace rsxrtn

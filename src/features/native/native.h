#pragma once
#include "platform/hooktable.h"
#include <cstdint>

// Native N-string charts (docs/NATIVE-FORMAT.md). The game and the rest of the mod use the internal form, a stock
// six-string chart plus the extension block and the RsxrString manifest keys. Three hooks translate a native package
// while the game loads it:
//   PN1  accepts the PSARC magic "PSXR" where the game expects "PSAR"
//   JM1  rewrites native Tuning objects before the game's JSON parser reads them
//   XI1  converts an SNXR chart body in place before the game parses it
extern const RsxrHookTable kRsxrNativeHooks;

namespace rsxrnative {
// "PSAR" and "PSXR" as the loader compares them, the first four header bytes read big-endian.
constexpr uint32_t kStockMagic = 0x50534152, kPackageMagic = 0x50535852;
}  // namespace rsxrnative

extern "C" {
// Converts the body buffer of an SNG being loaded. Returns false if the body is SNXR and couldn't be converted.
bool __cdecl RsxrNative_OnBody(uintptr_t buffer, uint32_t size);
// Rewrites a JSON text with native arrangements into a buffer of the calling thread and moves *cursor there.
// The buffer stays valid until that thread's next rewrite.
void __cdecl RsxrNative_OnJson(const char** cursor);
}

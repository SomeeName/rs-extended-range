#pragma once
/* The C interface for a DLL that hosts RS Extended Range (RSXR) inside Rocksmith 2014.

   RSXR is built as a static library (rsxr_core.lib, rsxr_core.vcxproj). A host links it with
   /WHOLEARCHIVE:rsxr_core.lib and calls RsxrApi_Init from its DllMain. The dinput8.dll proxy of this repository
   (src/dllmain.cpp, src/proxy.cpp) is such a host. docs/PORTING-RSMODS.md explains how RSMods can be another one.

   All functions use the C calling convention and may be called from C or C++. Strings are UTF-16. */

#include <stddef.h> /* wchar_t in C */

#ifdef __cplusplus
extern "C" {
#endif

/* Bumped when a function or a field of RsxrHostConfig changes meaning. New fields are only appended. */
#define RSXR_API_VERSION 1

/* Receives every RSXR log line after redaction (no timestamp, no newline). It runs under the log lock on any
   thread, so it must return quickly and must not call back into RSXR. */
typedef void(__cdecl* RsxrApiLogSink)(void* user, const char* line);

typedef struct RsxrHostConfig {
    unsigned int size;         /* sizeof(RsxrHostConfig); fields beyond `size` count as zero */
    void* module;              /* the host's HMODULE; NULL: the module that contains RSXR */
    const wchar_t* dir;        /* folder for rsxr.log and the default rsxr.ini, with or without a trailing
                                  separator; NULL: the folder of `module`. Normally the game folder. */
    const wchar_t* ini_path;   /* the settings file; NULL: <dir>rsxr.ini. RSXR's data files (headstock kits,
                                  chord diagrams) are looked up next to it. */
    RsxrApiLogSink log_sink;   /* optional; NULL: the log goes to <dir>rsxr.log only */
    void* log_user;            /* passed to log_sink */
} RsxrHostConfig;

/* Starts RSXR. Call it once from DllMain(DLL_PROCESS_ATTACH), before the game creates its window. It opens the log,
   installs the window hooks, starts the console thread and the startup worker thread, and returns without waiting
   for the game. Returns 1 when RSXR started, 0 when it was already started or `cfg` is invalid. */
int __cdecl RsxrApi_Init(const RsxrHostConfig* cfg);

/* Hands RSXR the IDirectInput8 object the game created (the result of DirectInput8Create). RSXR wraps its keyboard
   and mouse so the F9 overlay can take their input and test tools can inject keys. Optional: without it the
   overlay still draws, but clicks and typing in it also reach the game. */
void __cdecl RsxrApi_OnDirectInput8(void* directInput8);

/* Detaches the log sink so that RSXR does not call into a host that is going away. Patches, hooks and threads stay
   in place: RSXR cannot be unloaded while the game runs. Call it from DllMain(DLL_PROCESS_DETACH). */
void __cdecl RsxrApi_Shutdown(void);

/* RSXR_API_VERSION of the library that was linked. */
unsigned int __cdecl RsxrApi_ApiVersion(void);

/* The RSXR release, for example "1.0.0-beta.5". */
const char* __cdecl RsxrApi_Version(void);

#ifdef __cplusplus
}
#endif

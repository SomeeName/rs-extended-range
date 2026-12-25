#pragma once
/* The C interface for a DLL that hosts RS Extended Range (RSXR) inside Rocksmith 2014. A host links rsxr_core.lib
   with /WHOLEARCHIVE:rsxr_core.lib and calls RsxrApi_Init from its DllMain, as src/dllmain.cpp does.
   All functions use the C calling convention. Strings are UTF-16. */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bumped when a function or a field of RsxrHostConfig changes meaning. New fields are only appended. */
#define RSXR_API_VERSION 1

/* Receives every log line after redaction. It runs under the log lock on any thread, so it must return quickly
   and must not call back into RSXR. */
typedef void(__cdecl* RsxrApiLogSink)(void* user, const char* line);

typedef struct RsxrHostConfig {
    unsigned int size;         /* sizeof(RsxrHostConfig), fields past it count as zero */
    void* module;              /* the host's HMODULE, NULL for the module that contains RSXR */
    const wchar_t* dir;        /* folder for rsxr.log and rsxr.ini, NULL for the folder of `module` */
    const wchar_t* ini_path;   /* NULL for <dir>rsxr.ini. Data files are looked up next to it. */
    RsxrApiLogSink log_sink;   /* optional, NULL logs to <dir>rsxr.log only */
    void* log_user;
} RsxrHostConfig;

/* Call once from DllMain(DLL_PROCESS_ATTACH), before the game creates its window. Returns without waiting for the
   game. Returns 1 when RSXR started, 0 when it was already started, `cfg` is invalid or the startup thread could not
   be created. */
int __cdecl RsxrApi_Init(const RsxrHostConfig* cfg);

/* Pass the result of DirectInput8Create. Optional, but without it clicks and typing in the overlay also reach the
   game. */
void __cdecl RsxrApi_OnDirectInput8(void* directInput8);

/* Detaches the log sink. Patches, hooks and threads stay, RSXR cannot be unloaded. Call from DLL_PROCESS_DETACH. */
void __cdecl RsxrApi_Shutdown(void);

unsigned int __cdecl RsxrApi_ApiVersion(void);

/* For example "1.0.0-beta.5". */
const char* __cdecl RsxrApi_Version(void);

#ifdef __cplusplus
}
#endif

#pragma once
#include <string>

// The paths the host chose in RsxrApi_Init. They are set once, before the startup worker runs.

// The folder of the module that contains RSXR, with a trailing separator. Empty when it cannot be read in full.
const std::wstring& Rsxr_ModuleDir();
// The folder for rsxr.log and the default rsxr.ini, with a trailing separator.
const std::wstring& Rsxr_HostDir();
// The settings file, by default <host dir>rsxr.ini.
const std::wstring& Rsxr_IniPath();

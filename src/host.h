#pragma once
#include <string>

// The paths the host chose (RsxrApi_Init, include/rsxr_api.h). They are set once, before the startup worker runs.

// The folder of the module that contains RSXR, with a trailing separator, computed once; empty when the path cannot
// be read in full.
const std::wstring& Rsxr_ModuleDir();
// The folder for rsxr.log and the default rsxr.ini, with a trailing separator (RsxrHostConfig::dir).
const std::wstring& Rsxr_HostDir();
// The settings file (RsxrHostConfig::ini_path, by default <host dir>rsxr.ini).
const std::wstring& Rsxr_IniPath();

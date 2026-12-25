#pragma once

// The app's startup notice sources: the startup outcome and the groups switched off by failure isolation.

// Registers the sources. Called on the startup worker before the device worker starts.
void Rsxr_RegisterNotices();
// Logs every current notice once, with where the overlay shows it. Called at the end of startup on every path.
void Rsxr_LogNotices(const char* where);

// Loader-only kernel runtime pieces.
//
// XThread is now compiled from Edge's real source into nxbox-kernel-lite, so
// this file only supplies cvars whose usual home (emulator.cc /
// plugin_loader.cc) is not part of the reduced build.

#include "xenia/base/cvar.h"

DEFINE_bool(dump_xex, false, "Loader probe stub.", "Kernel");
DEFINE_bool(allow_plugins, false, "Loader probe stub.", "General");
DEFINE_int32(license_mask, 0, "Loader probe stub.", "Content");
DEFINE_string(cl, "", "Loader probe stub.", "General");

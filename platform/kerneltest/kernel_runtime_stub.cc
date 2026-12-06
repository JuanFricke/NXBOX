// Loader-only kernel runtime pieces.
//
// This slice has no guest threads yet, so XThread is not compiled. The object
// table only needs the special-handle translation hook; it returns 0 because
// no guest thread handle exists. The two cvars live in emulator.cc and
// plugin_loader.cc in the full build.

#include "xenia/base/cvar.h"
#include "xenia/kernel/xthread.h"

DEFINE_bool(dump_xex, false, "Loader probe stub.", "Kernel");
DEFINE_bool(allow_plugins, false, "Loader probe stub.", "General");
DEFINE_int32(license_mask, 0, "Loader probe stub.", "Content");

namespace xe {
namespace kernel {

uint32_t XThread::GetCurrentThreadHandle() { return 0; }

}  // namespace kernel
}  // namespace xe

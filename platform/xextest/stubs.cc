// Loader-probe stubs.
//
// Real mbedtls AES/SHA1 comes from nxbox-mbedtls. mspack LZX, KernelState,
// UserModule and the VFS kernel wiring are not part of the Horizon build yet.
// These definitions satisfy the linker for an uncompressed, unencrypted,
// import-free XEX so XexModule::Load/LoadContinue and the entry point can be
// exercised. They are not a substitute for the real kernel; do not ship them
// in the product.

#include "xenia/base/cvar.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/user_module.h"
#include "xenia/kernel/xobject.h"
#include "xenia/vfs/virtual_file_system.h"

#include <cstring>

#include "third_party/mspack/lzx.h"
#include "third_party/mspack/mspack.h"

DEFINE_bool(allow_plugins, false, "Loader probe stub.", "General");

extern "C" {

struct lzxd_stream* lzxd_init(struct mspack_system* system,
                              struct mspack_file* input,
                              struct mspack_file* output, int window_bits,
                              int reset_interval, int input_buffer_size,
                              off_t output_length, char is_delta) {
  (void)system;
  (void)input;
  (void)output;
  (void)window_bits;
  (void)reset_interval;
  (void)input_buffer_size;
  (void)output_length;
  (void)is_delta;
  return nullptr;
}

int lzxd_decompress(struct lzxd_stream* lzx, off_t out_bytes) {
  (void)lzx;
  (void)out_bytes;
  return MSPACK_ERR_DECRUNCH;
}

void lzxd_free(struct lzxd_stream* lzx) { (void)lzx; }

}  // extern "C"

namespace xe {
namespace kernel {

bool KernelState::IsKernelModule(const std::string_view name) {
  (void)name;
  return false;
}

bool KernelState::IsModuleLoaded(const std::string_view name) {
  (void)name;
  return false;
}

object_ref<XModule> KernelState::GetModule(const std::string_view name,
                                           bool user_only) {
  (void)name;
  (void)user_only;
  return object_ref<XModule>();
}

object_ref<UserModule> KernelState::LoadUserModule(
    const std::string_view name, bool call_entry, X_STATUS* out_status) {
  (void)name;
  (void)call_entry;
  if (out_status) {
    *out_status = X_STATUS_NOT_FOUND;
  }
  return object_ref<UserModule>();
}

X_RESULT KernelState::FinishLoadingUserModule(
    const object_ref<UserModule> module, bool call_entry) {
  (void)module;
  (void)call_entry;
  return X_STATUS_NOT_FOUND;
}

void XObject::Retain() {}

void XObject::Release() {}

}  // namespace kernel

namespace vfs {

Entry* VirtualFileSystem::ResolvePath(const std::string_view path) {
  (void)path;
  return nullptr;
}

}  // namespace vfs
}  // namespace xe

// Loader-probe stubs.
//
// The real mbedtls/mspack objects, KernelState, UserModule and VFS are not part
// of the Horizon build yet. These definitions satisfy the linker for an
// uncompressed, unencrypted, import-free XEX so XexModule::Load/LoadContinue and
// the entry point can be exercised. They are not a substitute for the real
// kernel; do not ship them in the product.

#include "xenia/base/cvar.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/user_module.h"
#include "xenia/kernel/xobject.h"
#include "xenia/vfs/virtual_file_system.h"

#include <cstring>

#include "third_party/mbedtls/include/mbedtls/aes.h"
#include "third_party/mbedtls/include/mbedtls/sha1.h"
#include "third_party/mspack/lzx.h"
#include "third_party/mspack/mspack.h"

DEFINE_bool(allow_plugins, false, "Loader probe stub.", "General");

extern "C" {

int mbedtls_sha1(const unsigned char* input, size_t ilen,
                 unsigned char output[20]) {
  (void)input;
  (void)ilen;
  std::memset(output, 0, 20);
  return 0;
}

void mbedtls_aes_init(mbedtls_aes_context* ctx) { (void)ctx; }

int mbedtls_aes_setkey_dec(mbedtls_aes_context* ctx, const unsigned char* key,
                           unsigned int keybits) {
  (void)ctx;
  (void)key;
  (void)keybits;
  return 0;
}

int mbedtls_aes_crypt_cbc(mbedtls_aes_context* ctx, int mode, size_t length,
                          unsigned char iv[16],
                          const unsigned char* input,
                          unsigned char* output) {
  (void)ctx;
  (void)mode;
  (void)iv;
  std::memcpy(output, input, length);
  return 0;
}

void mbedtls_aes_free(mbedtls_aes_context* ctx) { (void)ctx; }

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

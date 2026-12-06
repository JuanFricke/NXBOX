// LZX is still stubbed on Horizon (mspack is not part of the minimal build).
// The kernel probe's XEX is uncompressed, so the loader never reaches these.
// This is not a KernelState/UserModule substitute.

#include <sys/types.h>

#include "third_party/mspack/lzx.h"
#include "third_party/mspack/mspack.h"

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

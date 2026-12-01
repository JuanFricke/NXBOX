#include "third_party/capstone/include/capstone/capstone.h"

#include <cstddef>

// Horizon capstone stub.
//
// Capstone is used only by A64Assembler::DumpMachineCode when JIT disassembly
// debug info is requested. The minimal Horizon third-party build does not
// compile capstone yet; this stub lets the assembler construct and makes the
// disassembly produce nothing instead of failing to link. Build the real
// library before relying on machine-code dumps.

extern "C" {

cs_err cs_open(cs_arch arch, cs_mode mode, csh* handle) {
  (void)arch;
  (void)mode;
  if (!handle) {
    return CS_ERR_CSH;
  }
  // Nonzero so A64Assembler treats the handle as initialized.
  *handle = 1;
  return CS_ERR_OK;
}

cs_err cs_close(csh* handle) {
  if (!handle) {
    return CS_ERR_CSH;
  }
  *handle = 0;
  return CS_ERR_OK;
}

cs_err cs_option(csh handle, cs_opt_type type, size_t value) {
  (void)handle;
  (void)type;
  (void)value;
  return CS_ERR_OK;
}

bool cs_disasm_iter(csh handle, const uint8_t** code, size_t* size,
                    uint64_t* address, cs_insn* insn) {
  (void)handle;
  (void)code;
  (void)size;
  (void)address;
  (void)insn;
  return false;
}

}  // extern "C"

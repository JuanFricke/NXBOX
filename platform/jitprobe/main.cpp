#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {

FILE* g_file = nullptr;

void Line(const char* fmt, ...) {
  char buffer[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);
  if (g_file) {
    fprintf(g_file, "%s\n", buffer);
    fflush(g_file);
    fsync(fileno(g_file));
  }
  svcOutputDebugString(buffer, std::strlen(buffer));
  svcOutputDebugString("\n", 1);
}

uint64_t NowMs() { return svcGetSystemTick() / 19200; }

using JitFunction = uint32_t (*)();

// mov w0, #imm; ret
void WriteReturn(uint8_t* code, uint32_t value) {
  uint32_t* insns = reinterpret_cast<uint32_t*>(code);
  insns[0] = 0x52800000u | ((value & 0xFFFF) << 5);  // movz w0, #imm
  insns[1] = 0xD65F03C0u;                            // ret
}

bool RunBufferTest(size_t size) {
  Jit jit{};
  const uint64_t create_start = NowMs();
  Result rc = jitCreate(&jit, size);
  const uint64_t create_ms = NowMs() - create_start;
  if (R_FAILED(rc)) {
    Line("jitCreate(%zu KiB) failed: 0x%x", size / 1024, rc);
    return false;
  }

  Line("jitCreate(%zu KiB) ok in %llu ms, type=%d rw=%p rx=%p",
       size / 1024, static_cast<unsigned long long>(create_ms),
       static_cast<int>(jit.type), jitGetRwAddr(&jit), jitGetRxAddr(&jit));

  WriteReturn(static_cast<uint8_t*>(jitGetRwAddr(&jit)), 42);
  armDCacheFlush(jitGetRwAddr(&jit), 16);
  armICacheInvalidate(jitGetRxAddr(&jit), 16);

  const uint64_t exec_start = NowMs();
  rc = jitTransitionToExecutable(&jit);
  const uint64_t exec_ms = NowMs() - exec_start;
  if (R_FAILED(rc)) {
    Line("jitTransitionToExecutable failed: 0x%x", rc);
    jitClose(&jit);
    return false;
  }

  const uint32_t result = reinterpret_cast<JitFunction>(jitGetRxAddr(&jit))();
  Line("transition to executable: %llu ms; call -> %u",
       static_cast<unsigned long long>(exec_ms), result);

  const uint64_t write_start = NowMs();
  rc = jitTransitionToWritable(&jit);
  const uint64_t write_ms = NowMs() - write_start;
  if (R_FAILED(rc)) {
    Line("jitTransitionToWritable failed: 0x%x", rc);
    jitClose(&jit);
    return false;
  }
  WriteReturn(static_cast<uint8_t*>(jitGetRwAddr(&jit)), 7);
  armDCacheFlush(jitGetRwAddr(&jit), 16);
  armICacheInvalidate(jitGetRxAddr(&jit), 16);
  const uint64_t rewrite_start = NowMs();
  jitTransitionToExecutable(&jit);
  const uint64_t rewrite_ms = NowMs() - rewrite_start;
  const uint32_t patched =
      reinterpret_cast<JitFunction>(jitGetRxAddr(&jit))();
  Line("transition to writable: %llu ms; patched transition: %llu ms; call -> %u",
       static_cast<unsigned long long>(write_ms),
       static_cast<unsigned long long>(rewrite_ms), patched);

  jitClose(&jit);
  return result == 42 && patched == 7;
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/jitprobe.log", "w");

  Line("NXBOX libnx JIT probe");

  int failures = 0;
  const size_t sizes[] = {64 * 1024,       1 * 1024 * 1024, 16 * 1024 * 1024,
                          64 * 1024 * 1024, 256 * 1024 * 1024};
  for (size_t size : sizes) {
    if (!RunBufferTest(size)) {
      ++failures;
    }
  }

  Line("failures: %d", failures);
  if (g_file) {
    fclose(g_file);
  }
  return failures == 0 ? 0 : 1;
}

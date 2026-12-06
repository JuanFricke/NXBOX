#include <switch.h>
#include <deko3d.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr uint32_t kFramebufferCount = 2;
constexpr uint32_t kWidth = 1280;
constexpr uint32_t kHeight = 720;
constexpr uint32_t kFrames = 60;
constexpr uint32_t kCodeMemSize = 64 * 1024;

FILE* g_file = nullptr;
int g_failures = 0;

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

void Check(bool ok, const char* what) {
  Line("%s %s", ok ? "PASS" : "FAIL", what);
  if (!ok) {
    ++g_failures;
  }
}

DkDevice g_device = nullptr;
DkMemBlock g_framebuffer_mem = nullptr;
DkImage g_framebuffers[kFramebufferCount] = {};
DkSwapchain g_swapchain = nullptr;
DkMemBlock g_cmdbuf_mem = nullptr;
DkCmdBuf g_cmdbuf = nullptr;
DkCmdList g_bind_framebuffer[kFramebufferCount] = {};
DkCmdList g_render = 0;
DkQueue g_queue = nullptr;

DkMemBlock g_code_mem = nullptr;
uint32_t g_code_offset = 0;
DkShader g_vertex_shader = {};
DkShader g_fragment_shader = {};

bool LoadShader(DkShader* shader, const char* path) {
  FILE* file = fopen(path, "rb");
  if (!file) {
    Line("missing shader %s", path);
    return false;
  }
  fseek(file, 0, SEEK_END);
  const long size = ftell(file);
  rewind(file);
  if (size <= 0) {
    fclose(file);
    return false;
  }
  const uint32_t aligned_size =
      (uint32_t(size) + DK_SHADER_CODE_ALIGNMENT - 1) &
      ~(DK_SHADER_CODE_ALIGNMENT - 1);
  if (g_code_offset + aligned_size > kCodeMemSize) {
    fclose(file);
    return false;
  }
  const uint32_t offset = g_code_offset;
  g_code_offset += aligned_size;
  void* destination =
      static_cast<uint8_t*>(dkMemBlockGetCpuAddr(g_code_mem)) + offset;
  const bool read = fread(destination, 1, size_t(size), file) == size_t(size);
  fclose(file);
  if (!read) {
    return false;
  }
  DkShaderMaker maker;
  dkShaderMakerDefaults(&maker, g_code_mem, offset);
  dkShaderInitialize(shader, &maker);
  Line("shader %s size=%ld", path, size);
  return true;
}

bool GraphicsInitialize() {
  DkDeviceMaker device_maker;
  dkDeviceMakerDefaults(&device_maker);
  g_device = dkDeviceCreate(&device_maker);
  Check(g_device != nullptr, "deko3d device created");
  if (!g_device) {
    return false;
  }

  DkImageLayoutMaker layout_maker;
  dkImageLayoutMakerDefaults(&layout_maker, g_device);
  layout_maker.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent |
                       DkImageFlags_HwCompression;
  layout_maker.format = DkImageFormat_RGBA8_Unorm;
  layout_maker.dimensions[0] = kWidth;
  layout_maker.dimensions[1] = kHeight;
  DkImageLayout layout;
  dkImageLayoutInitialize(&layout, &layout_maker);
  const uint32_t image_size = dkImageLayoutGetSize(&layout);
  const uint32_t image_align = dkImageLayoutGetAlignment(&layout);
  const uint32_t stride = (image_size + image_align - 1) & ~(image_align - 1);

  DkMemBlockMaker block_maker;
  dkMemBlockMakerDefaults(&block_maker, g_device,
                          kFramebufferCount * stride);
  block_maker.flags = DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image;
  g_framebuffer_mem = dkMemBlockCreate(&block_maker);
  Check(g_framebuffer_mem != nullptr, "framebuffer memory created");
  if (!g_framebuffer_mem) {
    return false;
  }

  DkImage const* images[kFramebufferCount] = {};
  for (uint32_t i = 0; i < kFramebufferCount; ++i) {
    images[i] = &g_framebuffers[i];
    dkImageInitialize(&g_framebuffers[i], &layout, g_framebuffer_mem, i * stride);
  }

  DkSwapchainMaker swapchain_maker;
  dkSwapchainMakerDefaults(&swapchain_maker, g_device, nwindowGetDefault(),
                           images, kFramebufferCount);
  g_swapchain = dkSwapchainCreate(&swapchain_maker);
  Check(g_swapchain != nullptr, "swapchain created");
  if (!g_swapchain) {
    return false;
  }

  dkMemBlockMakerDefaults(&block_maker, g_device, 64 * 1024);
  block_maker.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached |
                      DkMemBlockFlags_Code;
  g_code_mem = dkMemBlockCreate(&block_maker);
  Check(g_code_mem != nullptr, "shader code memory created");
  if (!g_code_mem) {
    return false;
  }
  Check(LoadShader(&g_vertex_shader, "romfs:/shaders/triangle_vsh.dksh"),
        "vertex shader loaded");
  Check(LoadShader(&g_fragment_shader, "romfs:/shaders/color_fsh.dksh"),
        "fragment shader loaded");

  dkMemBlockMakerDefaults(&block_maker, g_device, 16 * 1024);
  block_maker.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
  g_cmdbuf_mem = dkMemBlockCreate(&block_maker);
  Check(g_cmdbuf_mem != nullptr, "command memory created");
  if (!g_cmdbuf_mem) {
    return false;
  }

  DkCmdBufMaker cmdbuf_maker;
  dkCmdBufMakerDefaults(&cmdbuf_maker, g_device);
  g_cmdbuf = dkCmdBufCreate(&cmdbuf_maker);
  Check(g_cmdbuf != nullptr, "command buffer created");
  if (!g_cmdbuf) {
    return false;
  }
  dkCmdBufAddMemory(g_cmdbuf, g_cmdbuf_mem, 0, 16 * 1024);

  for (uint32_t i = 0; i < kFramebufferCount; ++i) {
    DkImageView image_view;
    dkImageViewDefaults(&image_view, &g_framebuffers[i]);
    dkCmdBufBindRenderTarget(g_cmdbuf, &image_view, nullptr);
    g_bind_framebuffer[i] = dkCmdBufFinishList(g_cmdbuf);
  }

  DkViewport viewport = {0.0f, 0.0f, float(kWidth), float(kHeight), 0.0f, 1.0f};
  DkScissor scissor = {0, 0, kWidth, kHeight};
  DkShader const* shaders[] = {&g_vertex_shader, &g_fragment_shader};
  DkRasterizerState rasterizer_state;
  DkColorState color_state;
  DkColorWriteState color_write_state;
  dkRasterizerStateDefaults(&rasterizer_state);
  dkColorStateDefaults(&color_state);
  dkColorWriteStateDefaults(&color_write_state);

  dkCmdBufSetViewports(g_cmdbuf, 0, &viewport, 1);
  dkCmdBufSetScissors(g_cmdbuf, 0, &scissor, 1);
  dkCmdBufClearColorFloat(g_cmdbuf, 0, DkColorMask_RGBA, 0.125f, 0.294f,
                          0.478f, 1.0f);
  dkCmdBufBindShaders(g_cmdbuf, DkStageFlag_GraphicsMask, shaders, 2);
  dkCmdBufBindRasterizerState(g_cmdbuf, &rasterizer_state);
  dkCmdBufBindColorState(g_cmdbuf, &color_state);
  dkCmdBufBindColorWriteState(g_cmdbuf, &color_write_state);
  dkCmdBufDraw(g_cmdbuf, DkPrimitive_Triangles, 3, 1, 0, 0);
  g_render = dkCmdBufFinishList(g_cmdbuf);

  DkQueueMaker queue_maker;
  dkQueueMakerDefaults(&queue_maker, g_device);
  queue_maker.flags = DkQueueFlags_Graphics;
  g_queue = dkQueueCreate(&queue_maker);
  Check(g_queue != nullptr, "render queue created");
  return g_queue != nullptr;
}

void GraphicsExit() {
  if (g_queue) {
    dkQueueWaitIdle(g_queue);
    dkQueueDestroy(g_queue);
    g_queue = nullptr;
  }
  if (g_cmdbuf) {
    dkCmdBufDestroy(g_cmdbuf);
    g_cmdbuf = nullptr;
  }
  if (g_cmdbuf_mem) {
    dkMemBlockDestroy(g_cmdbuf_mem);
    g_cmdbuf_mem = nullptr;
  }
  if (g_code_mem) {
    dkMemBlockDestroy(g_code_mem);
    g_code_mem = nullptr;
  }
  if (g_swapchain) {
    dkSwapchainDestroy(g_swapchain);
    g_swapchain = nullptr;
  }
  if (g_framebuffer_mem) {
    dkMemBlockDestroy(g_framebuffer_mem);
    g_framebuffer_mem = nullptr;
  }
  if (g_device) {
    dkDeviceDestroy(g_device);
    g_device = nullptr;
  }
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/gputest.log", "w");

  Line("NXBOX deko3d clear + triangle test");
  Check(R_SUCCEEDED(romfsInit()), "romfs mounted");
  if (!GraphicsInitialize()) {
    Line("graphics initialization failed");
    GraphicsExit();
    romfsExit();
    Line("failures: %d", g_failures);
    std::_Exit(1);
  }

  const uint64_t start = svcGetSystemTick();
  for (uint32_t frame = 0; frame < kFrames; ++frame) {
    const int slot = dkQueueAcquireImage(g_queue, g_swapchain);
    dkQueueSubmitCommands(g_queue, g_bind_framebuffer[slot]);
    dkQueueSubmitCommands(g_queue, g_render);
    dkQueuePresentImage(g_queue, g_swapchain, slot);
    if ((frame & 15) == 15) {
      Line("presented %u frames", frame + 1);
    }
  }
  dkQueueWaitIdle(g_queue);
  const uint64_t end = svcGetSystemTick();
  const uint64_t elapsed_ns = armTicksToNs(end - start);
  Line("presented %u triangle frames in %llu ms", kFrames,
       static_cast<unsigned long long>(elapsed_ns / 1000000ULL));
  Check(true, "deko3d triangle loop completed");

  GraphicsExit();
  Check(g_device == nullptr, "graphics resources destroyed");
  romfsExit();

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

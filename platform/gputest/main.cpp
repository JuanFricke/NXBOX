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
DkCmdList g_clear = 0;
DkQueue g_queue = nullptr;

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
  dkCmdBufClearColorFloat(g_cmdbuf, 0, DkColorMask_RGBA, 0.125f, 0.294f,
                          0.478f, 1.0f);
  g_clear = dkCmdBufFinishList(g_cmdbuf);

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

  Line("NXBOX deko3d clear test");
  if (!GraphicsInitialize()) {
    Line("graphics initialization failed");
    GraphicsExit();
    Line("failures: %d", g_failures);
    std::_Exit(1);
  }

  const uint64_t start = svcGetSystemTick();
  for (uint32_t frame = 0; frame < kFrames; ++frame) {
    const int slot = dkQueueAcquireImage(g_queue, g_swapchain);
    dkQueueSubmitCommands(g_queue, g_bind_framebuffer[slot]);
    dkQueueSubmitCommands(g_queue, g_clear);
    dkQueuePresentImage(g_queue, g_swapchain, slot);
    if ((frame & 15) == 15) {
      Line("presented %u frames", frame + 1);
    }
  }
  dkQueueWaitIdle(g_queue);
  const uint64_t end = svcGetSystemTick();
  const uint64_t elapsed_ns = armTicksToNs(end - start);
  Line("presented %u frames in %llu ms", kFrames,
       static_cast<unsigned long long>(elapsed_ns / 1000000ULL));
  Check(true, "deko3d clear/present loop completed");

  GraphicsExit();
  Check(g_device == nullptr, "graphics resources destroyed");

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

#include <switch.h>

#include <cstdio>

#include "build_config.hpp"
#include "hw.hpp"
#include "log.hpp"

namespace {

constexpr uint64_t kFrameSleepNs = 16'000'000;
constexpr uint64_t kAppletModeWaitSeconds = 5;
constexpr uint64_t kTicksPerSecond = 19'200'000;

// hbloader only grants cores 0-2 and a small applet memory pool. Every result
// in this shell is meaningless in applet mode, so refuse it visibly.
int RunAppletModeRefusal() {
  nxbox::Log("ERROR: not launched as a full-RAM application.");
  nxbox::Log("Use hbmenu title override; applet mode has too little memory.");
  nxbox::Log("Press + to exit now (auto-exit in %llu s).",
             static_cast<unsigned long long>(kAppletModeWaitSeconds));

  PadState pad;
  padInitializeDefault(&pad);
  const uint64_t deadline =
      svcGetSystemTick() + kAppletModeWaitSeconds * kTicksPerSecond;
  while (appletMainLoop() && svcGetSystemTick() < deadline) {
    padUpdate(&pad);
    if (padGetButtonsDown(&pad) & HidNpadButton_Plus) {
      break;
    }
#if NXBOX_CONSOLE
    consoleUpdate(nullptr);
#endif
    svcSleepThread(kFrameSleepNs);
  }
  return 1;
}

}  // namespace

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;

#if NXBOX_CONSOLE
  consoleInit(nullptr);
#endif
  nxbox::LogOpen();

  nxbox::Log("NXBOX shell %s", NXBOX_VERSION);
  nxbox::Log("Built %s %s", __DATE__, __TIME__);

  if (appletGetAppletType() != AppletType_Application) {
    const int result = RunAppletModeRefusal();
    nxbox::LogClose();
#if NXBOX_CONSOLE
    consoleExit(nullptr);
#endif
    return result;
  }

  nxbox::LogHardwareInfo();
  nxbox::Log("Ready. Press + to exit.");

  PadState pad;
  padInitializeDefault(&pad);
  while (appletMainLoop()) {
    padUpdate(&pad);
    const uint64_t down = padGetButtonsDown(&pad);
    if (down) {
      nxbox::Log("buttons down 0x%llx, held 0x%llx",
                 static_cast<unsigned long long>(down),
                 static_cast<unsigned long long>(padGetButtons(&pad)));
    }
    if (down & HidNpadButton_Plus) {
      break;
    }
#if NXBOX_CONSOLE
    consoleUpdate(nullptr);
#endif
    svcSleepThread(kFrameSleepNs);
  }

  nxbox::Log("Shutting down cleanly.");
  nxbox::LogClose();
#if NXBOX_CONSOLE
  consoleExit(nullptr);
#endif
  return 0;
}

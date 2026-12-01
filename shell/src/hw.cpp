#include "hw.hpp"

#include <switch.h>

#include <malloc.h>

#include "log.hpp"

namespace nxbox {
namespace {

const char* ProductModelName(SetSysProductModel model) {
  switch (model) {
    case SetSysProductModel_Nx:
      return "Erista (NX)";
    case SetSysProductModel_Copper:
      return "Erista (Copper)";
    case SetSysProductModel_Iowa:
      return "Mariko (Iowa)";
    case SetSysProductModel_Hoag:
      return "Mariko (Hoag, Lite)";
    case SetSysProductModel_Calcio:
      return "Mariko (Calcio)";
    case SetSysProductModel_Aula:
      return "Mariko (Aula, OLED)";
    default:
      return "unknown";
  }
}

const char* HardwareTypeName(u64 hardware_type) {
  // SPL's value is coarser than the product model: Aula reports Mariko.
  switch (hardware_type) {
    case 0:
      return "Erista";
    case 1:
      return "Mariko";
    default:
      return "unknown";
  }
}

void LogClock(const char* label, PcvModuleId module) {
  ClkrstSession session{};
  Result rc = clkrstOpenSession(&session, module, 3);
  if (R_FAILED(rc)) {
    Log("%s: clkrstOpenSession failed (0x%x)", label, rc);
    return;
  }
  u32 hz = 0;
  rc = clkrstGetClockRate(&session, &hz);
  clkrstCloseSession(&session);
  if (R_FAILED(rc)) {
    Log("%s: clkrstGetClockRate failed (0x%x)", label, rc);
    return;
  }
  Log("%s: %u Hz (%u.%03u MHz)", label, hz, hz / 1000000,
      (hz % 1000000) / 1000);
}

}  // namespace

void LogHardwareInfo() {
  const AppletType applet_type = appletGetAppletType();
  Log("Applet type: %d (%s)", static_cast<int>(applet_type),
      applet_type == AppletType_Application ? "full-RAM application"
                                            : "NOT a full-RAM application");
  Log("Operation mode: %s",
      appletGetOperationMode() == AppletOperationMode_Console ? "docked"
                                                              : "handheld");

  if (R_SUCCEEDED(setsysInitialize())) {
    SetSysProductModel model = SetSysProductModel_Invalid;
    if (R_SUCCEEDED(setsysGetProductModel(&model))) {
      Log("Product model: %s (%d)", ProductModelName(model),
          static_cast<int>(model));
    } else {
      Log("Product model: unavailable");
    }

    SetSysFirmwareVersion version{};
    if (R_SUCCEEDED(setsysGetFirmwareVersion(&version))) {
      Log("Firmware: %s (%u.%u.%u)", version.display_version, version.major,
          version.minor, version.micro);
    } else {
      Log("Firmware: unavailable");
    }
    setsysExit();
  } else {
    Log("setsys: initialize failed");
  }

  if (R_SUCCEEDED(splInitialize())) {
    u64 hardware_type = 0;
    if (R_SUCCEEDED(
            splGetConfig(SplConfigItem_HardwareType, &hardware_type))) {
      Log("Hardware type: %s (spl value %llu)",
          HardwareTypeName(hardware_type),
          static_cast<unsigned long long>(hardware_type));
    } else {
      Log("Hardware type: unavailable");
    }
    splExit();
  } else {
    Log("spl: initialize failed");
  }

  if (R_SUCCEEDED(clkrstInitialize())) {
    LogClock("CPU clock", PcvModuleId_CpuBus);
    LogClock("GPU clock", PcvModuleId_GPU);
    LogClock("Memory clock", PcvModuleId_EMC);
    clkrstExit();
  } else {
    // clkrst is 8.0.0+.
    Log("clkrst: initialize failed (clocks unavailable)");
  }

  u64 total_memory = 0;
  u64 used_memory = 0;
  if (R_SUCCEEDED(svcGetInfo(&total_memory, InfoType_TotalMemorySize,
                             CUR_PROCESS_HANDLE, 0))) {
    Log("Process memory total: %llu MiB",
        static_cast<unsigned long long>(total_memory / (1024 * 1024)));
  }
  if (R_SUCCEEDED(svcGetInfo(&used_memory, InfoType_UsedMemorySize,
                             CUR_PROCESS_HANDLE, 0))) {
    Log("Process memory used: %llu MiB",
        static_cast<unsigned long long>(used_memory / (1024 * 1024)));
  }

  const struct mallinfo heap = mallinfo();
  Log("Heap free: %u KiB (arena %u KiB)",
      static_cast<unsigned>(heap.fordblks / 1024),
      static_cast<unsigned>(heap.arena / 1024));
}

}  // namespace nxbox

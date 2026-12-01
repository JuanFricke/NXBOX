#pragma once

namespace nxbox {

// Logs product model, hardware type, firmware, operation mode, clocks and
// memory. Every probe is independent: a missing service logs a failure instead
// of aborting startup.
void LogHardwareInfo();

}  // namespace nxbox

#pragma once

namespace nxbox {

// Opens the on-SD log (sdmc:/nxbox/nxbox.log) in append mode. Safe to call when
// the SD card is unavailable: logging then goes to the console only.
void LogOpen();
void LogClose();

// Writes one line to the console and the log file, prefixed with a monotonic
// [NXBOX] timestamp in milliseconds.
void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

}  // namespace nxbox

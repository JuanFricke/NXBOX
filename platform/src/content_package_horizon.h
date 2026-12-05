#ifndef NXBOX_PLATFORM_CONTENT_PACKAGE_HORIZON_H_
#define NXBOX_PLATFORM_CONTENT_PACKAGE_HORIZON_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace nxbox {

// The EXEC block of an XNA Indie Games GameInfo.bin, plus the TITL chunk.
struct GameInfoBin {
  std::string virtual_title_id;
  std::string executable_name;
  std::string platform;
  uint32_t title_id = 0;
  std::string title_name;
};

// Finds the first file under |root| whose first four bytes are an XContent
// package magic (CON / LIVE / PIRS). Returns an empty path when none exists.
std::filesystem::path FindContentPackage(const std::filesystem::path& root);

// Parses GameInfo.bin. Returns nullopt when the EXEC header or its fixed
// fields are missing.
std::optional<GameInfoBin> ParseGameInfoBin(std::span<const uint8_t> data);

}  // namespace nxbox

#endif  // NXBOX_PLATFORM_CONTENT_PACKAGE_HORIZON_H_

#pragma once

#include "TextureDb.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <utility>

namespace imageio {

texdb::ImageRGBA LoadRGBA(const std::filesystem::path& file);
// Width and height read from the image header, without decoding the pixels. nullopt if unreadable.
std::optional<std::pair<std::uint32_t, std::uint32_t>> ReadSize(const std::filesystem::path& file);
void SavePNG(const std::filesystem::path& file, const texdb::ImageRGBA& image);

} // namespace imageio

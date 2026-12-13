#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

namespace ps1
{
    namespace fs = std::filesystem;

    constexpr std::size_t SECTOR_SIZE = 2048;
    constexpr std::uint32_t PVD_SECTOR = 16;

    struct DiscFormat
    {
        std::size_t sector_size;
        std::size_t data_offset;
    };

    std::string NormalizeSerial(std::string serial);

    std::uint32_t ReadLE32(const std::uint8_t *data);

    std::optional<fs::path> ResolveCue(const fs::path &cue);

    std::optional<DiscFormat> DetectDiscFormat(std::ifstream &file);

    std::optional<std::string> ReadSystemCnf(
        std::ifstream &file,
        std::uint64_t offset,
        std::uint32_t size);

    std::optional<std::string> GetGameIdentifier(const fs::path &input);
}
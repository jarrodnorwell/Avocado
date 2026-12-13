#include "identifier.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <regex>
#include <vector>

namespace ps1
{
    std::string NormalizeSerial(std::string serial)
    {
        serial.erase(
            std::remove_if(
                serial.begin(),
                serial.end(),
                [](unsigned char c)
                {
                    return !std::isalnum(c);
                }),
            serial.end());

        std::transform(
            serial.begin(),
            serial.end(),
            serial.begin(),
            [](unsigned char c)
            {
                return static_cast<char>(std::toupper(c));
            });

        if (serial.size() != 9)
            return {};

        for (std::size_t i = 0; i < 4; ++i)
        {
            if (!std::isalpha(static_cast<unsigned char>(serial[i])))
                return {};
        }

        for (std::size_t i = 4; i < 9; ++i)
        {
            if (!std::isdigit(static_cast<unsigned char>(serial[i])))
                return {};
        }

        serial.insert(4, "-");
        return serial;
    }

    std::uint32_t ReadLE32(const std::uint8_t *data)
    {
        return static_cast<std::uint32_t>(data[0]) |
               (static_cast<std::uint32_t>(data[1]) << 8) |
               (static_cast<std::uint32_t>(data[2]) << 16) |
               (static_cast<std::uint32_t>(data[3]) << 24);
    }

    std::optional<fs::path> ResolveCue(const fs::path &cue)
    {
        std::ifstream file(cue);

        if (!file)
            return std::nullopt;

        std::string line;
        const std::regex pattern(
            R"cue(^\s*FILE\s+"?(.+?)"?\s+(?:BINARY|MOTOROLA|AIFF|WAVE)\s*$)cue",
            std::regex::icase);

        while (std::getline(file, line))
        {
            std::smatch match;

            if (!std::regex_match(line, match, pattern))
                continue;

            const auto image = cue.parent_path() / match[1].str();

            if (fs::exists(image))
                return image;
        }

        return std::nullopt;
    }

    std::optional<DiscFormat> DetectDiscFormat(std::ifstream &file)
    {
        std::array<std::uint8_t, SECTOR_SIZE> sector{};

        file.clear();
        file.seekg(static_cast<std::streamoff>(PVD_SECTOR) * 2048);

        if (file.read(
                reinterpret_cast<char *>(sector.data()),
                static_cast<std::streamsize>(sector.size())))
        {
            if (sector[0] == 1 &&
                std::memcmp(sector.data() + 1, "CD001", 5) == 0)
            {
                return DiscFormat{2048, 0};
            }
        }

        file.clear();
        file.seekg(static_cast<std::streamoff>(PVD_SECTOR) * 2352 + 16);

        if (file.read(
                reinterpret_cast<char *>(sector.data()),
                static_cast<std::streamsize>(sector.size())))
        {
            if (sector[0] == 1 &&
                std::memcmp(sector.data() + 1, "CD001", 5) == 0)
            {
                return DiscFormat{2352, 16};
            }
        }

        file.clear();
        file.seekg(static_cast<std::streamoff>(PVD_SECTOR) * 2352 + 24);

        if (file.read(
                reinterpret_cast<char *>(sector.data()),
                static_cast<std::streamsize>(sector.size())))
        {
            if (sector[0] == 1 &&
                std::memcmp(sector.data() + 1, "CD001", 5) == 0)
            {
                return DiscFormat{2352, 24};
            }
        }

        return std::nullopt;
    }

    std::optional<std::string> ReadSystemCnf(
        std::ifstream &file,
        std::uint64_t offset,
        std::uint32_t size)
    {
        constexpr std::uint32_t MAX_CNF_SIZE = 1024 * 1024;

        if (size == 0 || size > MAX_CNF_SIZE)
            return std::nullopt;

        std::string contents(size, '\0');

        file.clear();
        file.seekg(static_cast<std::streamoff>(offset));

        if (!file.read(contents.data(), static_cast<std::streamsize>(size)))
            return std::nullopt;

        return contents;
    }

    std::optional<std::string> GetGameIdentifier(const fs::path &input)
    {
        fs::path image = input;

        auto extension = input.extension().string();
        std::transform(
            extension.begin(),
            extension.end(),
            extension.begin(),
            [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });

        if (extension == ".cue")
        {
            const auto resolved = ResolveCue(input);

            if (!resolved)
                return std::nullopt;

            image = *resolved;
        }

        std::ifstream file(image, std::ios::binary);

        if (!file)
            return std::nullopt;

        const auto format = DetectDiscFormat(file);

        if (!format)
            return std::nullopt;

        const auto read_sector = [&](std::uint32_t lba)
            -> std::optional<std::array<std::uint8_t, SECTOR_SIZE>>
        {
            std::array<std::uint8_t, SECTOR_SIZE> data{};

            const auto offset =
                static_cast<std::uint64_t>(lba) * format->sector_size +
                format->data_offset;

            file.clear();
            file.seekg(static_cast<std::streamoff>(offset));

            if (!file.read(
                    reinterpret_cast<char *>(data.data()),
                    static_cast<std::streamsize>(data.size())))
            {
                return std::nullopt;
            }

            return data;
        };

        const auto pvd = read_sector(PVD_SECTOR);

        if (!pvd)
            return std::nullopt;

        const auto *root = pvd->data() + 156;
        const auto root_extent = ReadLE32(root + 2);
        const auto root_size = ReadLE32(root + 10);

        if (root_size == 0 || root_size > 16 * 1024 * 1024)
            return std::nullopt;

        std::vector<std::uint8_t> directory(root_size);

        const auto directory_offset =
            static_cast<std::uint64_t>(root_extent) * format->sector_size +
            format->data_offset;

        file.clear();
        file.seekg(static_cast<std::streamoff>(directory_offset));

        if (!file.read(
                reinterpret_cast<char *>(directory.data()),
                static_cast<std::streamsize>(directory.size())))
        {
            return std::nullopt;
        }

        for (std::size_t i = 0; i < directory.size();)
        {
            const auto record_size = directory[i];

            if (record_size == 0)
            {
                i = ((i / SECTOR_SIZE) + 1) * SECTOR_SIZE;
                continue;
            }

            if (record_size < 34 || i + record_size > directory.size())
                break;

            const auto *record = directory.data() + i;
            const auto extent = ReadLE32(record + 2);
            const auto size = ReadLE32(record + 10);
            const auto name_length = record[32];

            if (33 + name_length <= record_size)
            {
                std::string name(
                    reinterpret_cast<const char *>(record + 33),
                    name_length);

                std::transform(
                    name.begin(),
                    name.end(),
                    name.begin(),
                    [](unsigned char c)
                    {
                        return static_cast<char>(std::toupper(c));
                    });

                if (name == "SYSTEM.CNF;1" || name == "SYSTEM.CNF")
                {
                    const auto cnf_offset =
                        static_cast<std::uint64_t>(extent) *
                            format->sector_size +
                        format->data_offset;

                    const auto cnf = ReadSystemCnf(file, cnf_offset, size);

                    if (!cnf)
                        return std::nullopt;

                    const std::regex boot(
                        R"(BOOT\s*=\s*cdrom:\s*\\?([A-Z]{4}[-_]\d{3}\.\d{2}))",
                        std::regex::icase);

                    std::smatch match;

                    if (!std::regex_search(*cnf, match, boot))
                        return std::nullopt;

                    return NormalizeSerial(match[1].str());
                }
            }

            i += record_size;
        }

        return std::nullopt;
    }
}

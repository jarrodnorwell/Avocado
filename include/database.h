#pragma once

#include <filesystem>
#include <optional>
#include <unordered_map>

class GameDatabase
{
public:
    bool Load(const std::filesystem::path &path);

    std::optional<std::string> GetTitle(
        const std::string &serial) const;

private:
    std::unordered_map<std::string, std::string> games;
};
#include "database.h"

#include <fstream>

#include <nlohmann/json.hpp>

bool GameDatabase::Load(const std::filesystem::path &path)
{
    std::ifstream file(path);

    if (!file)
        return false;

    try
    {
        const auto json = nlohmann::json::parse(file);

        games.clear();

        for (auto it = json.begin(); it != json.end(); ++it)
        {
            if (it.value().is_string())
            {
                games.emplace(it.key(), it.value().get<std::string>());
            }
        }

        return !games.empty();
    }
    catch (const nlohmann::json::exception &)
    {
        return false;
    }
}

std::optional<std::string> GameDatabase::GetTitle(
    const std::string &serial) const
{
    const auto it = games.find(serial);

    if (it == games.end())
        return std::nullopt;

    return it->second;
}
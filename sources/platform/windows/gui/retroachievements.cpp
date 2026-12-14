#include "platform/windows/retroachievements.h"

#include "config.h"
#include "platform/windows/config_parser.h"
#include "system.h"
#include "utils/event.h"

#include <curl/curl.h>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <rc_consoles.h>
#include <rc_client.h>
#include <SDL.h>

#include <algorithm>

struct RetroAchievements::PendingResponse
{
    rc_client_server_callback_t callback;
    void *callbackData;
    std::string body;
    long statusCode = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
};

RetroAchievements retroAchievements;

namespace
{
    size_t receiveBody(char *data, size_t size, size_t count, void *userdata)
    {
        auto *body = static_cast<std::string *>(userdata);
        body->append(data, size * count);
        return size * count;
    }

}

RetroAchievements::RetroAchievements()
{
}

void RetroAchievements::initialize()
{
    if (initialized)
        return;
    initialized = true;
    curl_global_init(CURL_GLOBAL_DEFAULT);
    if (config.options.emulator.timeTravel)
        config.retroAchievements.hardcore = false;
    client = rc_client_create(readMemory, serverCall);
    if (client)
    {
        rc_client_set_userdata(client, this);
        rc_client_set_event_handler(client, eventHandler);
        rc_client_set_hardcore_enabled(client, config.retroAchievements.hardcore);
        rc_client_set_encore_mode_enabled(client, config.retroAchievements.encore);
        rc_client_set_unofficial_enabled(client, config.retroAchievements.unofficial);
        rc_client_set_allow_background_memory_reads(client, 0);
        if (!config.retroAchievements.token.empty() && !config.retroAchievements.username.empty())
        {
            status = "Signing in...";
            loginPending = true;
            rc_client_begin_login_with_token(client, config.retroAchievements.username.c_str(), config.retroAchievements.token.c_str(), loginCallback, this);
        }
    }
}

RetroAchievements::~RetroAchievements()
{
    for (auto &worker : workers)
        if (worker.joinable())
            worker.join();
    for (auto *response : responses)
        delete response;
    if (client)
        rc_client_destroy(client);
    if (initialized)
        curl_global_cleanup();
}

uint32_t RetroAchievements::readMemory(uint32_t address, uint8_t *buffer, uint32_t size, rc_client_t *client)
{
    auto *self = static_cast<RetroAchievements *>(rc_client_get_userdata(client));
    if (!self || !self->system || !buffer)
        return 0;

    for (uint32_t i = 0; i < size; ++i)
    {
        const uint32_t current = address + i;
        if (current < 0x00200000)
        {
            buffer[i] = self->system->ram[current & (self->system->ram.size() - 1)];
        }
        else if (current >= 0x00200000 && current < 0x00200400)
        {
            buffer[i] = self->system->scratchpad[current - 0x00200000];
        }
        else if (current >= System::SCRATCHPAD_BASE && current < System::SCRATCHPAD_BASE + System::SCRATCHPAD_SIZE)
        {
            buffer[i] = self->system->scratchpad[current - System::SCRATCHPAD_BASE];
        }
        else
        {
            return i;
        }
    }
    return size;
}

void RetroAchievements::serverCall(const rc_api_request_t *request, rc_client_server_callback_t callback, void *callbackData, rc_client_t *client)
{
    auto *self = static_cast<RetroAchievements *>(rc_client_get_userdata(client));
    if (!self || !request || !callback)
        return;

    std::string url = request->url ? request->url : "";
    std::string postData = request->post_data ? request->post_data : "";
    std::string contentType = request->content_type ? request->content_type : "application/x-www-form-urlencoded";
    std::string userAgent = "Avocado/1.0 (Desktop)";
    char userAgentClause[128]{};
    const auto clauseSize = rc_client_get_user_agent_clause(client, userAgentClause, sizeof(userAgentClause));
    if (clauseSize > 0 && clauseSize < sizeof(userAgentClause))
        userAgent += " ";
    if (clauseSize > 0 && clauseSize < sizeof(userAgentClause))
        userAgent += userAgentClause;

    auto *pending = new PendingResponse{callback, callbackData};
    self->workers.emplace_back([self, pending, url = std::move(url), postData = std::move(postData), contentType = std::move(contentType), userAgent = std::move(userAgent)]()
                               {
        CURL *curl = curl_easy_init();
        if (curl)
        {
            curl_slist *headers = nullptr;
            headers = curl_slist_append(headers, ("Content-Type: " + contentType).c_str());
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_USERAGENT, userAgent.c_str());
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receiveBody);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &pending->body);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            if (!postData.empty())
            {
                curl_easy_setopt(curl, CURLOPT_POST, 1L);
                curl_easy_setopt(curl, CURLOPT_POSTFIELDS, postData.data());
                curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(postData.size()));
            }
            const auto result = curl_easy_perform(curl);
            if (result == CURLE_OK)
                curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &pending->statusCode);
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
        }
        std::lock_guard lock(self->responseMutex);
        self->responses.push_back(pending); });
}

void RetroAchievements::eventHandler(const rc_client_event_t *event, rc_client_t *client)
{
    if (!event)
        return;
    switch (event->type)
    {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
        if (event->achievement)
            toast(std::string("Achievement unlocked: ") + event->achievement->title);
        break;
    case RC_CLIENT_EVENT_RESET:
        bus.notify(Event::System::HardReset{});
        break;
    case RC_CLIENT_EVENT_SERVER_ERROR:
        if (event->server_error && event->server_error->error_message)
            toast(std::string("RetroAchievements: ") + event->server_error->error_message);
        break;
    default:
        break;
    }
}

void RetroAchievements::loginCallback(int result, const char *error, rc_client_t *client, void *userdata)
{
    auto *self = static_cast<RetroAchievements *>(userdata);
    if (!self)
        return;
    self->loginPending = false;
    if (result != RC_OK)
    {
        self->status = error ? error : "Sign in failed";
        toast(self->status);
        return;
    }

    const auto *user = rc_client_get_user_info(client);
    if (user)
    {
        config.retroAchievements.username = user->username ? user->username : "";
        config.retroAchievements.token = user->token ? user->token : "";
        self->status = std::string("Signed in as ") + config.retroAchievements.username;
        saveConfigFile();
        toast(self->status);
    }
}

void RetroAchievements::drawMenu()
{
    initialize();
    if (!client)
        return;
    ImGui::Separator();
    bool enabled = config.retroAchievements.enabled;
    if (ImGui::MenuItem("Enabled", nullptr, &enabled))
    {
        config.retroAchievements.enabled = enabled;
        if (enabled && config.options.emulator.timeTravel)
        {
            config.retroAchievements.hardcore = false;
            rc_client_set_hardcore_enabled(client, 0);
        }
    }
    ImGui::Separator();
    if (!config.retroAchievements.enabled)
    {
        ImGui::TextDisabled("RetroAchievements disabled");
        return;
    }

    ImGui::TextUnformatted(status.c_str());
    const auto *user = rc_client_get_user_info(client);
    if (!user)
    {
        static std::string username = config.retroAchievements.username;
        static std::string passwordInput;
        ImGui::SetNextItemWidth(220.f);
        ImGui::InputText("Username", &username);
        ImGui::SetNextItemWidth(220.f);
        ImGui::InputText("Password", &passwordInput, ImGuiInputTextFlags_Password);
        if (ImGui::Button(loginPending ? "Signing in..." : "Sign in") && !loginPending && !username.empty() && !passwordInput.empty())
        {
            config.retroAchievements.username = username;
            status = "Signing in...";
            loginPending = true;
            rc_client_begin_login_with_password(client, username.c_str(), passwordInput.c_str(), loginCallback, this);
            std::fill(passwordInput.begin(), passwordInput.end(), '\0');
            passwordInput.clear();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Create account"))
            SDL_OpenURL("https://retroachievements.org/createaccount.php");
    }
    else
    {
        const char *displayName = user->display_name ? user->display_name : (user->username ? user->username : "");
        ImGui::Text("%s  |  %u points", displayName, user->score);
        if (ImGui::Button("Sign out"))
        {
            rc_client_logout(client);
            config.retroAchievements.token.clear();
            status = "Not signed in";
            saveConfigFile();
        }
        if (rc_client_is_game_loaded(client))
        {
            const auto *game = rc_client_get_game_info(client);
            if (game && game->title)
                ImGui::Text("Game: %s", game->title);
            rc_client_user_game_summary_t summary{};
            rc_client_get_user_game_summary(client, &summary);
            ImGui::Text("Unlocked: %u / %u  |  %u points", summary.num_unlocked_achievements, summary.num_core_achievements, summary.points_unlocked);

            auto *list = rc_client_create_achievement_list(client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
            if (list)
            {
                if (ImGui::BeginMenu("Achievements"))
                {
                    for (uint32_t b = 0; b < list->num_buckets; ++b)
                    {
                        const auto &bucket = list->buckets[b];
                        if (!bucket.label || !ImGui::BeginMenu(bucket.label))
                            continue;
                        for (uint32_t i = 0; i < bucket.num_achievements; ++i)
                        {
                            const auto *achievement = bucket.achievements[i];
                            if (achievement)
                            {
                                ImGui::MenuItem(achievement->title, nullptr, false, false);
                                ImGui::TextDisabled("%s (%u points)", achievement->description ? achievement->description : "", achievement->points);
                            }
                        }
                        ImGui::EndMenu();
                    }
                    ImGui::EndMenu();
                }
                rc_client_destroy_achievement_list(list);
            }
            char richPresence[256]{};
            if (rc_client_get_rich_presence_message(client, richPresence, sizeof(richPresence)) > 0)
                ImGui::Text("%s", richPresence);
        }
    }

    bool hardcore = config.retroAchievements.hardcore;
    if (ImGui::MenuItem("Hardcore", nullptr, &hardcore, !config.options.emulator.timeTravel))
    {
        config.retroAchievements.hardcore = hardcore;
        rc_client_set_hardcore_enabled(client, hardcore);
    }
    bool encore = config.retroAchievements.encore;
    if (ImGui::MenuItem("Encore mode", nullptr, &encore))
    {
        config.retroAchievements.encore = encore;
        rc_client_set_encore_mode_enabled(client, encore);
    }
    bool unofficial = config.retroAchievements.unofficial;
    if (ImGui::MenuItem("Unofficial achievements", nullptr, &unofficial))
    {
        config.retroAchievements.unofficial = unofficial;
        rc_client_set_unofficial_enabled(client, unofficial);
    }
}

void RetroAchievements::update(System *currentSystem, bool running)
{
    initialize();
    if (!client)
        return;
    system = currentSystem;

    std::vector<PendingResponse *> completed;
    {
        std::lock_guard lock(responseMutex);
        completed.swap(responses);
    }
    for (auto *pending : completed)
    {
        rc_api_server_response_t response{};
        response.body = pending->body.c_str();
        response.body_length = pending->body.size();
        response.http_status_code = static_cast<int>(pending->statusCode);
        pending->callback(&response, pending->callbackData);
        delete pending;
    }

    if (!config.retroAchievements.enabled || !rc_client_get_user_info(client))
    {
        if (rc_client_is_game_loaded(client))
            rc_client_unload_game(client);
        lastGamePath.clear();
        return;
    }

    std::string currentPath;
    if (currentSystem && currentSystem->cdrom && currentSystem->cdrom->disc)
        currentPath = currentSystem->cdrom->disc->getFile();
    if (currentPath != lastGamePath)
    {
        lastGamePath = currentPath;
        if (rc_client_is_game_loaded(client))
            rc_client_unload_game(client);
        if (!currentPath.empty())
        {
            status = "Identifying game...";
            rc_client_begin_identify_and_load_game(client, RC_CONSOLE_PLAYSTATION, currentPath.c_str(), nullptr, 0, [](int result, const char *error, rc_client_t *, void *userdata)
                                                   {
                    auto *self = static_cast<RetroAchievements *>(userdata);
                    if (result == RC_OK)
                    {
                        const auto *game = rc_client_get_game_info(self->client);
                        self->status = game && game->title ? std::string("Playing ") + game->title : "Game loaded";
                    }
                    else self->status = error ? error : "No achievements found for this game"; }, this);
        }
    }

    if (running && rc_client_is_processing_required(client))
        rc_client_do_frame(client);
    else
        rc_client_idle(client);
}

void RetroAchievements::notifyReset()
{
    if (client && rc_client_is_game_loaded(client))
        rc_client_reset(client);
}

bool RetroAchievements::blocksStateChanges() const
{
    return client && config.retroAchievements.enabled && rc_client_get_hardcore_enabled(client) && rc_client_is_game_loaded(client);
}

#pragma once

#include <rc_client.h>

#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct System;

class RetroAchievements
{
    struct PendingResponse;
    rc_client_t *client = nullptr;
    System *system = nullptr;
    std::mutex responseMutex;
    std::vector<PendingResponse *> responses;
    std::vector<std::thread> workers;
    std::string lastGamePath;
    std::string status = "Not signed in";
    bool loginPending = false;
    bool initialized = false;
    void initialize();

    static uint32_t readMemory(uint32_t address, uint8_t *buffer, uint32_t size, rc_client_t *client);
    static void serverCall(const rc_api_request_t *request, rc_client_server_callback_t callback, void *callbackData, rc_client_t *client);
    static void eventHandler(const rc_client_event_t *event, rc_client_t *client);
    static void loginCallback(int result, const char *error, rc_client_t *client, void *userdata);

public:
    RetroAchievements();
    ~RetroAchievements();
    RetroAchievements(const RetroAchievements &) = delete;
    RetroAchievements &operator=(const RetroAchievements &) = delete;

    void drawMenu();
    void update(System *system, bool running);
    void notifyReset();
    bool blocksStateChanges() const;
};

extern RetroAchievements retroAchievements;

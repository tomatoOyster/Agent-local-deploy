// config.h - config.json 读写
#pragma once

#include "common.h"

struct Config {
    std::wstring model;
    bool showThinking = false;
    bool saveHistory = true;
};

Config LoadConfig();
void SaveConfig(const Config& cfg);

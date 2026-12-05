// config.cpp
#include "config.h"

#include "json.h"

#include <cstdio>

Config LoadConfig() {
    Config cfg;
    FILE* f = _wfopen(Paths::ConfigFile().c_str(), L"rb");
    if (!f) return cfg;
    std::string text;
    char buf[4096];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, n);
    fclose(f);

    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF) {
        text.erase(0, 3);
    }

    Json root = Json::Parse(text);
    if (const Json* m = root.Find("model")) cfg.model = U82W(m->AsStr());
    if (const Json* s = root.Find("show_thinking")) cfg.showThinking = s->AsBool();
    if (const Json* h = root.Find("save_history")) cfg.saveHistory = h->AsBool();
    if (const Json* w = root.Find("workspaces"); w && w->IsArr()) {
        for (const Json& item : w->arr) {
            std::wstring p = U82W(item.AsStr());
            if (!p.empty()) cfg.workspaces.push_back(p);
        }
    }
    if (const Json* c = root.Find("current_workspace"))
        cfg.currentWorkspace = U82W(c->AsStr());
    return cfg;
}

void SaveConfig(const Config& cfg) {
    Json root = Json::MakeObject();
    root["model"] = Json::MakeString(W2U8(cfg.model));
    root["show_thinking"] = Json::MakeBool(cfg.showThinking);
    root["save_history"] = Json::MakeBool(cfg.saveHistory);
    Json ws = Json::MakeArray();
    for (const auto& p : cfg.workspaces) ws.Push(Json::MakeString(W2U8(p)));
    root["workspaces"] = ws;
    root["current_workspace"] = Json::MakeString(W2U8(cfg.currentWorkspace));
    std::string text = root.Dump(true);

    FILE* f = _wfopen(Paths::ConfigFile().c_str(), L"wb");
    if (!f) return;
    fwrite(text.data(), 1, text.size(), f);
    fclose(f);
}

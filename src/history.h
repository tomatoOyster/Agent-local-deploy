// history.h - 本地历史对话存储
#pragma once

#include "common.h"

#include <cstdint>
#include <string>
#include <vector>

struct HistoryMessage {
    std::wstring role;  // "user" / "assistant"
    std::wstring content;
    std::wstring thinking;
    double tps = 0;
    int tokens = 0;
    bool aborted = false;
    int64_t ts = 0;
};

struct HistorySession {
    std::wstring id;
    std::wstring title;
    int64_t created = 0;
    int64_t updated = 0;
    std::wstring model;
    std::vector<HistoryMessage> messages;
};

class HistoryStore {
public:
    HistoryStore() = default;
    explicit HistoryStore(fs::path file) : file_(std::move(file)) {}
    void SetFile(fs::path file) { file_ = std::move(file); }
    const fs::path& FilePath() const { return file_; }

    static int64_t Now();
    static std::wstring TimeText(int64_t ts);

    bool Load(std::wstring* err);
    bool Save(std::wstring* err);

    std::wstring Create(const std::wstring& model, const std::wstring& firstUserText);
    HistorySession* Find(const std::wstring& id);
    void Remove(const std::wstring& id);
    void Rename(const std::wstring& id, const std::wstring& title);
    void Clear();
    void AddMessage(const std::wstring& id, const HistoryMessage& msg);
    std::vector<HistorySession*> Ordered();

    std::vector<HistorySession>& Sessions() { return sessions_; }

private:
    fs::path file_;
    std::vector<HistorySession> sessions_;
};

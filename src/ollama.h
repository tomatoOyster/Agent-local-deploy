// ollama.h - Ollama 运行环境与 API
#pragma once

#include "common.h"
#include "http.h"

namespace Ollama {

struct ModelInfo {
    std::wstring name;
    uint64_t size = 0;
};

std::wstring FindExe();
bool ApiAlive(int timeoutMs = 2000);
std::vector<ModelInfo> ListModelInfos(std::wstring* err = nullptr);
std::vector<std::wstring> ListModels(std::wstring* err = nullptr);

// 若服务未运行则启动（失败抛 AppError）
void EnsureServer(const std::wstring& exe, const LogFn& log, std::atomic<bool>& stop,
                  const std::wstring& proxy);

// 通过官方源拉取模型（/api/pull）
void PullModel(const std::wstring& name, const LogFn& log, const ProgressFn& progress,
               std::atomic<bool>& stop);

// 用 GGUF 注册模型（ollama create）
void CreateFromGguf(const std::wstring& exe, const fs::path& gguf, const std::wstring& name,
                    const LogFn& log, std::atomic<bool>& stop);

// 一次对话的生成统计（来自 Ollama 最后一个 NDJSON 事件）
struct ChatStats {
    int64_t evalCount = 0;          // 生成的 token 数
    int64_t evalDurationNs = 0;     // 生成耗时（纳秒）
    int64_t promptEvalCount = 0;    // 提示词 token 数
    int64_t promptEvalDurationNs = 0;
};

// 流式对话；内容按增量回调。返回 false 表示出错（err 有值）
bool ChatStream(const std::wstring& model,
                const std::vector<std::pair<std::string, std::string>>& messages,
                bool showThinking,
                const std::function<void(const std::string&)>& onContent,
                const std::function<void(const std::string&)>& onThinking,
                const std::atomic<bool>& stop, ChatStats* stats, std::wstring* err,
                bool* aborted);

}  // namespace Ollama

// agent.h - 只读 Agent 工具层（第一版）
#pragma once

#include "common.h"
#include "json.h"

#include <string>
#include <vector>

namespace Agent {

struct ToolCall {
    std::string name;
    Json args = Json::MakeObject();
};

struct ToolResult {
    bool ok = false;
    std::string output;
};

// 从模型回复中提取唯一的工具调用；没有工具调用时返回 false 且 err 为空。
bool ParseToolCall(const std::wstring& reply, ToolCall* out, std::wstring* err);

// 当前版本的只读工具。permission 用于系统提示和后续扩展。
std::wstring SystemPrompt(const fs::path& workspace, const std::wstring& permission);

ToolResult Execute(const ToolCall& call, const fs::path& workspace,
                   const std::wstring& permission);

}  // namespace Agent

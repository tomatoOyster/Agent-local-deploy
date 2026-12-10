// agent.cpp - 只读 Agent 工具层（第一版）
#include "agent.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace Agent {

namespace {

std::string LowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

std::string TrimCopy(std::string s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') ++a;
    while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
    return s.substr(a, b - a);
}

bool IsInside(const fs::path& root, const fs::path& p) {
    std::wstring rs = root.wstring();
    std::wstring ps = p.wstring();
    for (auto& c : rs) c = (wchar_t)::towlower(c);
    for (auto& c : ps) c = (wchar_t)::towlower(c);
    if (!rs.empty() && (rs.back() == L'\\' || rs.back() == L'/')) rs.pop_back();
    if (ps == rs) return true;
    return ps.size() > rs.size() && ps.compare(0, rs.size(), rs) == 0 &&
           (ps[rs.size()] == L'\\' || ps[rs.size()] == L'/');
}

bool Resolve(const fs::path& workspace, const std::string& input, fs::path* out,
             std::string* err) {
    try {
        if (workspace.empty()) {
            *err = "当前没有工作区";
            return false;
        }
        std::string raw = TrimCopy(input);
        fs::path p = raw.empty() ? fs::path(L".") : fs::path(U82W(raw));
        if (p.is_relative()) p = workspace / p;
        std::error_code ec;
        fs::path canonical = fs::weakly_canonical(p, ec);
        if (ec) {
            *err = "路径无效：" + ec.message();
            return false;
        }
        fs::path root = fs::weakly_canonical(workspace, ec);
        if (ec || !IsInside(root, canonical)) {
            *err = "拒绝访问工作区以外的路径：" + raw;
            return false;
        }
        *out = canonical;
        return true;
    } catch (const std::exception& e) {
        *err = std::string("路径处理失败：") + e.what();
        return false;
    }
}

std::string ReadTextFile(const fs::path& p, size_t maxBytes, bool* binary, std::string* err) {
    try {
        std::error_code ec;
        auto size = fs::file_size(p, ec);
        if (ec) {
            *err = "无法读取文件大小：" + ec.message();
            return {};
        }
        if (size > maxBytes) {
            *err = "文件过大（" + std::to_string(size) + " 字节），超过限制";
            return {};
        }
        std::ifstream in(p, std::ios::binary);
        if (!in) {
            *err = "无法打开文件";
            return {};
        }
        std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (data.find('\0') != std::string::npos) {
            *binary = true;
            *err = "二进制文件，不能按文本读取";
            return {};
        }
        if (data.size() >= 3 && (unsigned char)data[0] == 0xEF &&
            (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF)
            data.erase(0, 3);
        return data;
    } catch (const std::exception& e) {
        *err = std::string("读取失败：") + e.what();
        return {};
    }
}

std::string RelativeUtf8(const fs::path& root, const fs::path& p) {
    std::error_code ec;
    fs::path rel = fs::relative(p, root, ec);
    if (ec) rel = p.filename();
    return W2U8(rel.wstring());
}

bool SkipDir(const std::string& name) {
    return name == ".git" || name == ".agent-local-deploy" || name == "build" ||
           name == "models" || name == "ollama" || name == "downloads";
}

std::string ToolListDir(const Json& args, const fs::path& root) {
    std::string rel = args.Find("path") ? args.Find("path")->AsStr(".") : ".";
    bool recursive = args.Find("recursive") ? args.Find("recursive")->AsBool(false) : false;
    int maxEntries = args.Find("max_entries") ? (int)args.Find("max_entries")->AsInt(200) : 200;
    if (maxEntries < 1) maxEntries = 1;
    if (maxEntries > 500) maxEntries = 500;

    fs::path p;
    std::string err;
    if (!Resolve(root, rel, &p, &err)) return "[错误] " + err;
    std::error_code ec;
    if (!fs::is_directory(p, ec)) return "[错误] 不是目录：" + rel;

    std::vector<std::string> rows;
    auto addEntry = [&](const fs::directory_entry& e) {
        std::string name = RelativeUtf8(root, e.path());
        std::error_code ec2;
        bool dir = e.is_directory(ec2);
        std::string row = dir ? "[D] " : "[F] ";
        row += name;
        if (!dir) {
            auto sz = e.file_size(ec2);
            if (!ec2) row += "  (" + std::to_string(sz) + " B)";
        }
        rows.push_back(row);
    };
    if (recursive) {
        fs::recursive_directory_iterator it(p, fs::directory_options::skip_permission_denied, ec);
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (it->is_directory(ec)) {
                std::string n = W2U8(it->path().filename().wstring());
                if (SkipDir(n)) it.disable_recursion_pending();
            }
            addEntry(*it);
            if ((int)rows.size() >= maxEntries) break;
        }
    } else {
        for (fs::directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            addEntry(*it);
            if ((int)rows.size() >= maxEntries) break;
        }
    }
    std::sort(rows.begin(), rows.end());
    std::string out;
    for (const auto& r : rows) out += r + "\n";
    if ((int)rows.size() >= maxEntries) out += "（已截断）\n";
    return out.empty() ? "（空目录）\n" : out;
}

std::string ToolReadFile(const Json& args, const fs::path& root) {
    std::string rel = args.Find("path") ? args.Find("path")->AsStr("") : "";
    if (rel.empty()) return "[错误] read_file 缺少 path";
    fs::path p;
    std::string err;
    if (!Resolve(root, rel, &p, &err)) return "[错误] " + err;
    bool binary = false;
    std::string data = ReadTextFile(p, 512 * 1024, &binary, &err);
    if (!err.empty()) return "[错误] " + err;
    int start = args.Find("start_line") ? (int)args.Find("start_line")->AsInt(1) : 1;
    int end = args.Find("end_line") ? (int)args.Find("end_line")->AsInt(400) : 400;
    if (start < 1) start = 1;
    if (end < start) end = start;
    if (end - start > 500) end = start + 500;

    std::istringstream in(data);
    std::string line;
    int no = 1;
    std::string out;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (no >= start && no <= end) {
            out += std::to_string(no);
            out += " | ";
            out += line;
            out += "\n";
            if (out.size() > 28 * 1024) {
                out += "（已截断）\n";
                break;
            }
        }
        ++no;
        if (no > end) break;
    }
    return out.empty() ? "（空文件或指定行范围为空）\n" : out;
}

std::string ToolSearchText(const Json& args, const fs::path& root) {
    std::string q = args.Find("query") ? args.Find("query")->AsStr("") : "";
    if (q.empty()) return "[错误] search_text 缺少 query";
    std::string rel = args.Find("path") ? args.Find("path")->AsStr(".") : ".";
    int maxResults = args.Find("max_results") ? (int)args.Find("max_results")->AsInt(40) : 40;
    if (maxResults < 1) maxResults = 1;
    if (maxResults > 100) maxResults = 100;
    fs::path p;
    std::string err;
    if (!Resolve(root, rel, &p, &err)) return "[错误] " + err;
    std::error_code ec;
    if (!fs::is_directory(p, ec)) return "[错误] 搜索路径不是目录：" + rel;

    std::string qLower = LowerAscii(q);
    std::string out;
    int hits = 0, files = 0;
    fs::recursive_directory_iterator it(p, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator() && hits < maxResults;
         it.increment(ec)) {
        if (it->is_directory(ec)) {
            std::string n = W2U8(it->path().filename().wstring());
            if (SkipDir(n)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        if (++files > 1200) break;
        auto sz = it->file_size(ec);
        if (ec || sz > 256 * 1024) continue;
        bool binary = false;
        std::string fe;
        std::string data = ReadTextFile(it->path(), 256 * 1024, &binary, &fe);
        if (!fe.empty() || data.empty()) continue;
        std::string lower = LowerAscii(data);
        size_t pos = 0;
        while ((pos = lower.find(qLower, pos)) != std::string::npos && hits < maxResults) {
            size_t lineStart = data.rfind('\n', pos);
            lineStart = (lineStart == std::string::npos) ? 0 : lineStart + 1;
            size_t lineEnd = data.find('\n', pos);
            if (lineEnd == std::string::npos) lineEnd = data.size();
            std::string line = data.substr(lineStart, lineEnd - lineStart);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.size() > 180) line = line.substr(0, 180) + "...";
            int lineNo = (int)std::count(data.begin(), data.begin() + (ptrdiff_t)lineStart, '\n') + 1;
            out += RelativeUtf8(root, it->path()) + ":" + std::to_string(lineNo) + ": " + line +
                   "\n";
            ++hits;
            pos += qLower.size();
        }
    }
    if (out.empty()) return "（没有找到匹配内容）\n";
    if (hits >= maxResults) out += "（结果已截断）\n";
    return out;
}

std::string ToolFileInfo(const Json& args, const fs::path& root) {
    std::string rel = args.Find("path") ? args.Find("path")->AsStr("") : "";
    if (rel.empty()) return "[错误] file_info 缺少 path";
    fs::path p;
    std::string err;
    if (!Resolve(root, rel, &p, &err)) return "[错误] " + err;
    std::error_code ec;
    if (!fs::exists(p, ec)) return "[错误] 文件不存在：" + rel;
    std::string out = "路径: " + RelativeUtf8(root, p) + "\n";
    out += std::string("类型: ") + (fs::is_directory(p, ec) ? "目录" : "文件") + "\n";
    if (!fs::is_directory(p, ec)) {
        auto sz = fs::file_size(p, ec);
        if (!ec) out += "大小: " + std::to_string(sz) + " 字节\n";
    }
    return out;
}

}  // namespace

bool ParseToolCall(const std::wstring& reply, ToolCall* out, std::wstring* err) {
    std::string text = W2U8(reply);
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '{') continue;
        int depth = 0;
        bool inStr = false, esc = false;
        size_t end = std::string::npos;
        for (size_t j = i; j < text.size(); ++j) {
            char c = text[j];
            if (inStr) {
                if (esc)
                    esc = false;
                else if (c == '\\')
                    esc = true;
                else if (c == '"')
                    inStr = false;
            } else {
                if (c == '"') inStr = true;
                else if (c == '{') ++depth;
                else if (c == '}') {
                    if (--depth == 0) {
                        end = j;
                        break;
                    }
                }
            }
        }
        if (end == std::string::npos) continue;
        std::string candidate = text.substr(i, end - i + 1);
        std::string jerr;
        Json obj = Json::Parse(candidate, &jerr);
        if (!jerr.empty() || !obj.IsObj()) {
            i = end;
            continue;
        }
        const Json* name = obj.Find("tool");
        if (!name) name = obj.Find("name");
        if (!name || name->type != Json::Type::Str || name->str.empty()) {
            i = end;
            continue;
        }
        ToolCall call;
        call.name = LowerAscii(name->str);
        const Json* a = obj.Find("arguments");
        if (a && a->type == Json::Type::Str) {
            Json parsed = Json::Parse(a->str);
            if (parsed.IsObj()) call.args = parsed;
        } else if (a && a->IsObj()) {
            call.args = *a;
        }
        *out = std::move(call);
        if (err) err->clear();
        return true;
    }
    if (err) err->clear();
    return false;
}

std::wstring SystemPrompt(const fs::path& workspace, const std::wstring& permission) {
    std::wstring s;
    s += L"你是 Agent-local-deploy 的本地只读 Agent。\n";
    s += L"当前工作区根目录：" + workspace.wstring() + L"\n";
    s += L"当前权限：" + permission + L"。本版本只允许读取文件，不允许写入、删除或执行命令。\n\n";
    s += L"你可以调用以下只读工具：\n";
    s += L"- list_dir {\"path\":\".\", \"recursive\":false, \"max_entries\":200}\n";
    s += L"- read_file {\"path\":\"src/ui.cpp\", \"start_line\":1, \"end_line\":200}\n";
    s += L"- search_text {\"query\":\"关键词\", \"path\":\".\", \"max_results\":40}\n";
    s += L"- file_info {\"path\":\"src/ui.cpp\"}\n\n";
    s += L"需要工具时，只输出一个 JSON 对象，格式严格如下：\n";
    s += L"{\"tool\":\"read_file\",\"arguments\":{\"path\":\"src/ui.cpp\",\"start_line\":1,\"end_line\":120}}\n";
    s += L"一次只调用一个工具。不要输出 Markdown 代码块，不要输出解释文字。\n";
    s += L"所有路径必须使用相对工作区的路径。不要访问工作区以外的位置。\n";
    s += L"不需要工具时，直接用中文回答用户，不要输出 JSON。\n";
    s += L"不要编造文件内容；不确定时先调用 read_file 或 search_text 查看。\n";
    s += L"回答中说明你查看了哪些文件。\n";
    return s;
}

ToolResult Execute(const ToolCall& call, const fs::path& workspace,
                   const std::wstring& permission) {
    ToolResult r;
    (void)permission;  // 第一版只有只读工具
    try {
        if (call.name == "list_dir") {
            r.output = ToolListDir(call.args, workspace);
        } else if (call.name == "read_file") {
            r.output = ToolReadFile(call.args, workspace);
        } else if (call.name == "search_text") {
            r.output = ToolSearchText(call.args, workspace);
        } else if (call.name == "file_info") {
            r.output = ToolFileInfo(call.args, workspace);
        } else {
            r.output = "[错误] 未知工具：" + call.name + "（当前只有只读工具）";
        }
        r.ok = r.output.rfind("[错误]", 0) != 0;
    } catch (const std::exception& e) {
        r.ok = false;
        r.output = std::string("[错误] ") + e.what();
    }
    return r;
}

}  // namespace Agent

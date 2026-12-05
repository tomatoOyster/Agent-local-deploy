// ollama.cpp
#include "ollama.h"

#include "json.h"
#include "process.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>

namespace {

using Clock = std::chrono::steady_clock;

const wchar_t* kApi = L"http://127.0.0.1:11434";

std::wstring JoinTail(const std::deque<std::wstring>& tail, size_t count, const wchar_t* sep) {
    std::vector<std::wstring> parts;
    size_t start = tail.size() > count ? tail.size() - count : 0;
    for (size_t i = start; i < tail.size(); ++i) parts.push_back(tail[i]);
    return Join(parts, sep);
}

}  // namespace

namespace Ollama {

std::wstring FindExe() {
    wchar_t buf[4096];
    DWORD n = SearchPathW(nullptr, L"ollama.exe", nullptr, _countof(buf), buf, nullptr);
    if (n > 0 && n < _countof(buf) && FileExists(fs::path(buf))) return fs::path(buf).wstring();

    std::vector<fs::path> candidates;
    candidates.push_back(Paths::Ollama() / L"ollama.exe");
    std::wstring local = GetEnvVar(L"LOCALAPPDATA");
    if (!local.empty())
        candidates.push_back(fs::path(local) / L"Programs" / L"Ollama" / L"ollama.exe");
    std::wstring pf = GetEnvVar(L"ProgramFiles");
    if (!pf.empty()) candidates.push_back(fs::path(pf) / L"Ollama" / L"ollama.exe");

    for (const auto& c : candidates) {
        if (FileExists(c)) return c.wstring();
    }
    return {};
}

bool ApiAlive(int timeoutMs) {
    HttpClient hc;
    HttpResult r = hc.Get(L"http://127.0.0.1:11434/api/version", (DWORD)timeoutMs);
    return r.error.empty() && r.status == 200;
}

std::vector<ModelInfo> ListModelInfos(std::wstring* err) {
    HttpClient hc;
    HttpResult r = hc.Get(std::wstring(kApi) + L"/api/tags", 6000);
    if (!r.error.empty()) {
        if (err) *err = r.error;
        return {};
    }
    if (r.status != 200) {
        if (err) *err = Format(L"服务返回 %d", r.status);
        return {};
    }
    Json root = Json::Parse(r.body);
    std::vector<ModelInfo> infos;
    if (const Json* models = root.Find("models")) {
        if (models->IsArr()) {
            for (const Json& m : models->arr) {
                ModelInfo info;
                if (const Json* n = m.Find("name")) info.name = U82W(n->AsStr());
                if (const Json* s = m.Find("size")) info.size = (uint64_t)s->AsInt();
                if (!info.name.empty()) infos.push_back(std::move(info));
            }
        }
    }
    return infos;
}

std::vector<std::wstring> ListModels(std::wstring* err) {
    std::vector<std::wstring> names;
    for (const auto& m : ListModelInfos(err)) names.push_back(m.name);
    return names;
}

void EnsureServer(const std::wstring& exe, const LogFn& log, std::atomic<bool>& stop,
                  const std::wstring& proxy) {
    if (ApiAlive()) {
        log(L"Ollama 服务已在运行", Tag::None);
        return;
    }

    std::vector<std::pair<std::wstring, std::wstring>> env;
    env.emplace_back(L"OLLAMA_MODELS", Paths::Models().wstring());
    env.emplace_back(L"OLLAMA_HOST", L"127.0.0.1:11434");
    if (!proxy.empty()) {
        env.emplace_back(L"HTTPS_PROXY", proxy);
        env.emplace_back(L"HTTP_PROXY", proxy);
        log(L"服务将走代理访问官方模型仓库：" + proxy, Tag::None);
    }

    Proc* proc = new Proc();
    std::wstring err;
    if (!proc->Start({exe, L"serve"}, env, &err)) {
        delete proc;
        throw AppError(err);
    }

    struct State {
        std::mutex mu;
        std::deque<std::wstring> tail;
    };
    State* state = new State();
    std::thread([proc, state] {
        std::wstring line;
        while (proc->ReadLine(line)) {
            std::lock_guard<std::mutex> lk(state->mu);
            state->tail.push_back(line);
            if (state->tail.size() > 100) state->tail.erase(state->tail.begin(), state->tail.begin() + 50);
        }
    }).detach();

    auto deadline = Clock::now() + std::chrono::seconds(90);
    while (Clock::now() < deadline) {
        if (stop.load()) throw Interrupted{};
        if (ApiAlive()) return;
        if (!proc->Running()) {
            std::wstring tail;
            {
                std::lock_guard<std::mutex> lk(state->mu);
                tail = JoinTail(state->tail, 6, L"\n");
            }
            throw AppError(L"Ollama 服务启动失败：\n" + tail);
        }
        Sleep(1000);
    }
    throw AppError(L"Ollama 服务启动超时（可能端口被占用），请检查后重试");
}

void PullModel(const std::wstring& name, const LogFn& log, const ProgressFn& progress,
               std::atomic<bool>& stop) {
    Json payload = Json::MakeObject();
    payload["model"] = Json::MakeString(W2U8(name));
    payload["stream"] = Json::MakeBool(true);

    HttpClient hc;
    HttpResult res;
    bool aborted = false;
    auto last = Clock::now();

    hc.StreamLines(
        std::wstring(kApi) + L"/api/pull", payload.Dump(), 600000,
        [&](const std::string& line) -> bool {
            if (stop.load()) return false;
            Json ev = Json::Parse(line);
            if (const Json* e = ev.Find("error")) {
                std::string msg = e->AsStr();
                if (!msg.empty()) throw AppError(U82W(msg));
            }
            int64_t total = 0, done = 0;
            if (const Json* t = ev.Find("total")) total = t->AsInt();
            if (const Json* c = ev.Find("completed")) done = c->AsInt();
            if (total > 0) {
                auto now = Clock::now();
                if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count() > 600) {
                    last = now;
                    int pct = (int)(done * 100 / total);
                    progress(pct, Format(L"下载模型 %s / %s（%d%%）", HumanSize((uint64_t)done).c_str(),
                                         HumanSize((uint64_t)total).c_str(), pct));
                }
            } else if (const Json* st = ev.Find("status")) {
                log(L"  " + U82W(st->AsStr()), Tag::None);
            }
            return true;
        },
        &res, &aborted);

    if (!res.error.empty()) throw AppError(res.error);
    if (res.status != 0 && res.status != 200)
        throw AppError(Format(L"服务返回 %d：%s", res.status, U82W(res.body).c_str()));
    if (aborted && stop.load()) throw Interrupted{};
}

void CreateFromGguf(const std::wstring& exe, const fs::path& gguf, const std::wstring& name,
                    const LogFn& log, std::atomic<bool>& stop) {
    std::wstring stem = name;
    std::replace(stem.begin(), stem.end(), L':', L'_');
    fs::path modelfile = Paths::Downloads() / (stem + L".Modelfile");

    std::vector<std::wstring> lines = {
        L"FROM \"" + gguf.wstring() + L"\"",
        L"PARAMETER temperature 0.6",
        L"PARAMETER top_p 0.95",
        L"PARAMETER repeat_penalty 1.1",
        L"PARAMETER num_ctx 4096",
        L"",
    };
    std::string content = W2U8(Join(lines, L"\n"));
    FILE* f = _wfopen(modelfile.c_str(), L"wb");
    if (!f) throw AppError(L"无法写入 Modelfile：" + modelfile.wstring());
    fwrite(content.data(), 1, content.size(), f);
    fclose(f);

    log(L"正在把模型注册进 Ollama（约 1-3 分钟）…", Tag::None);

    Proc proc;
    std::wstring err;
    if (!proc.Start({exe, L"create", name, L"-f", modelfile.wstring()}, {}, &err))
        throw AppError(err);

    std::deque<std::wstring> tail;
    std::wstring line;
    while (proc.ReadLine(line)) {
        if (stop.load()) {
            proc.Terminate();
            throw Interrupted{};
        }
        if (line.empty()) continue;
        tail.push_back(line);
        if (tail.size() > 6) tail.pop_front();
        if (line.rfind(L"time=", 0) != 0) log(L"  " + line, Tag::None);
    }
    proc.Wait(120000);
    if (proc.ExitCode() != 0) throw AppError(L"模型注册失败：\n" + JoinTail(tail, 6, L"\n"));
}

bool ChatStream(const std::wstring& model,
                const std::vector<std::pair<std::string, std::string>>& messages,
                bool showThinking, const std::function<void(const std::string&)>& onContent,
                const std::function<void(const std::string&)>& onThinking,
                const std::atomic<bool>& stop, ChatStats* stats, std::wstring* err,
                bool* aborted) {
    Json payload = Json::MakeObject();
    payload["model"] = Json::MakeString(W2U8(model));
    Json arr = Json::MakeArray();
    for (const auto& m : messages) {
        Json item = Json::MakeObject();
        item["role"] = Json::MakeString(m.first);
        item["content"] = Json::MakeString(m.second);
        arr.Push(item);
    }
    payload["messages"] = arr;
    payload["stream"] = Json::MakeBool(true);

    HttpClient hc;
    HttpResult res;
    bool stopFlag = false;
    bool ok = hc.StreamLines(
        std::wstring(kApi) + L"/api/chat", payload.Dump(), 600000,
        [&](const std::string& line) -> bool {
            if (stop.load()) return false;
            Json ev = Json::Parse(line);
            if (const Json* e = ev.Find("error")) {
                std::string msg = e->AsStr();
                if (!msg.empty()) {
                    *err = U82W(msg);
                    return false;
                }
            }
            if (stats) {
                if (const Json* v = ev.Find("eval_count")) stats->evalCount = v->AsInt();
                if (const Json* v = ev.Find("eval_duration"))
                    stats->evalDurationNs = v->AsInt();
                if (const Json* v = ev.Find("prompt_eval_count"))
                    stats->promptEvalCount = v->AsInt();
                if (const Json* v = ev.Find("prompt_eval_duration"))
                    stats->promptEvalDurationNs = v->AsInt();
            }
            const Json* msg = ev.Find("message");
            if (!msg) return true;
            if (const Json* th = msg->Find("thinking")) {
                std::string t = th->AsStr();
                if (!t.empty() && showThinking && onThinking) onThinking(t);
            }
            if (const Json* c = msg->Find("content")) {
                std::string t = c->AsStr();
                if (!t.empty() && onContent) onContent(t);
            }
            return true;
        },
        &res, &stopFlag);

    *aborted = stopFlag;
    if (!res.error.empty()) {
        *err = res.error;
        return false;
    }
    if (res.status != 0 && res.status != 200) {
        *err = Format(L"服务返回 %d：%s", res.status, U82W(res.body).c_str());
        return false;
    }
    if (!err->empty()) return false;
    return ok;
}

}  // namespace Ollama

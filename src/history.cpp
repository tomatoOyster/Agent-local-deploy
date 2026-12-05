// history.cpp - history/sessions.json 读写（原子替换、损坏隔离、容量上限）
#include "history.h"

#include "json.h"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace {

const size_t kMaxSessions = 200;
const size_t kMaxMessages = 400;

std::wstring TrimTitle(const std::wstring& text) {
    std::wstring t = Trim(text);
    std::wstring out;
    out.reserve(t.size());
    bool space = false;
    for (wchar_t c : t) {
        if (c == L'\r' || c == L'\n' || c == L'\t' || c == L' ') {
            if (!out.empty()) space = true;
            continue;
        }
        if (space) {
            out += L' ';
            space = false;
        }
        out += c;
        if (out.size() >= 40) break;
    }
    if (out.empty()) return L"新对话";
    if (t.size() > out.size()) out += L"…";
    return out;
}

std::wstring MakeId() {
    time_t now = time(nullptr);
    tm lt{};
    localtime_s(&lt, &now);
    wchar_t buf[32] = {};
    wcsftime(buf, 32, L"%Y%m%d-%H%M%S", &lt);
    static int seq = 0;
    return std::wstring(buf) + L"-" + std::to_wstring(seq++ % 100);
}

std::wstring W(const Json* obj, const char* key) {
    if (!obj) return {};
    const Json* v = obj->Find(key);
    return v ? U82W(v->AsStr()) : std::wstring{};
}

int64_t I(const Json* obj, const char* key, int64_t def = 0) {
    if (!obj) return def;
    const Json* v = obj->Find(key);
    return v ? v->AsInt() : def;
}

}  // namespace

int64_t HistoryStore::Now() { return (int64_t)time(nullptr); }

std::wstring HistoryStore::TimeText(int64_t ts) {
    if (ts <= 0) return {};
    time_t t = (time_t)ts;
    tm lt{};
    localtime_s(&lt, &t);
    wchar_t buf[32] = {};
    wcsftime(buf, 32, L"%Y-%m-%d %H:%M", &lt);
    return buf;
}

bool HistoryStore::Load(std::wstring* err) {
    sessions_.clear();
    if (file_.empty()) return true;
    fs::path path = file_;
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return true;  // 没有历史文件不是错误

    std::string text;
    char buf[8192];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, n);
    fclose(f);

    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF) {
        text.erase(0, 3);
    }
    if (text.empty()) return true;

    std::string perr;
    Json root = Json::Parse(text, &perr);
    if (!perr.empty()) {
        std::error_code ec;
        fs::path bad = path;
        bad += L".corrupt-" + std::to_wstring(Now()) + L".json";
        fs::rename(path, bad, ec);
        if (err) *err = L"历史文件损坏，已备份到 " + bad.filename().wstring() + L"（" +
                        U82W(perr) + L"）";
        return false;
    }

    const Json* arr = root.Find("sessions");
    if (!arr || !arr->IsArr()) return true;
    for (const Json& item : arr->arr) {
        HistorySession s;
        s.id = W(&item, "id");
        s.title = W(&item, "title");
        s.created = I(&item, "created_at");
        s.updated = I(&item, "updated_at");
        s.model = W(&item, "model");
        if (s.title.empty()) s.title = L"未命名对话";
        if (s.updated <= 0) s.updated = s.created;

        if (const Json* msgs = item.Find("messages"); msgs && msgs->IsArr()) {
            for (const Json& m : msgs->arr) {
                HistoryMessage hm;
                hm.role = W(&m, "role");
                hm.content = W(&m, "content");
                hm.thinking = W(&m, "thinking");
                hm.tps = m.Find("tps") ? m.Find("tps")->AsNum() : 0;
                hm.tokens = (int)I(&m, "tokens");
                hm.aborted = m.Find("aborted") ? m.Find("aborted")->AsBool() : false;
                hm.ts = I(&m, "ts");
                s.messages.push_back(std::move(hm));
            }
        }
        if (!s.id.empty()) sessions_.push_back(std::move(s));
    }
    return true;
}

bool HistoryStore::Save(std::wstring* err) {
    try {
        if (sessions_.size() > kMaxSessions) {
            std::sort(sessions_.begin(), sessions_.end(), [](const HistorySession& a,
                                                            const HistorySession& b) {
                return a.updated > b.updated;
            });
            sessions_.resize(kMaxSessions);
        }
        for (auto& s : sessions_) {
            if (s.messages.size() > kMaxMessages)
                s.messages.erase(s.messages.begin(),
                                 s.messages.begin() + (s.messages.size() - kMaxMessages));
        }

        Json root = Json::MakeObject();
        root["version"] = Json::MakeInt(1);
        Json arr = Json::MakeArray();
        for (const auto& s : sessions_) {
            Json o = Json::MakeObject();
            o["id"] = Json::MakeString(W2U8(s.id));
            o["title"] = Json::MakeString(W2U8(s.title));
            o["created_at"] = Json::MakeInt(s.created);
            o["updated_at"] = Json::MakeInt(s.updated);
            o["model"] = Json::MakeString(W2U8(s.model));
            Json msgs = Json::MakeArray();
            for (const auto& m : s.messages) {
                Json mo = Json::MakeObject();
                mo["role"] = Json::MakeString(W2U8(m.role));
                mo["content"] = Json::MakeString(W2U8(m.content));
                if (!m.thinking.empty()) mo["thinking"] = Json::MakeString(W2U8(m.thinking));
                if (m.tps > 0) mo["tps"] = Json::MakeNumber(m.tps);
                if (m.tokens > 0) mo["tokens"] = Json::MakeInt(m.tokens);
                if (m.aborted) mo["aborted"] = Json::MakeBool(true);
                mo["ts"] = Json::MakeInt(m.ts);
                msgs.Push(mo);
            }
            o["messages"] = msgs;
            arr.Push(o);
        }
        root["sessions"] = arr;

        fs::path path = file_;
        EnsureDir(path.parent_path());
        fs::path tmp = path;
        tmp += L".tmp";
        std::string text = root.Dump(true);
        FILE* f = _wfopen(tmp.c_str(), L"wb");
        if (!f) throw AppError(L"无法写入历史文件");
        fwrite(text.data(), 1, text.size(), f);
        fflush(f);
        fclose(f);
        MoveReplace(tmp, path);
        return true;
    } catch (AppError& e) {
        if (err) *err = e.msg;
    } catch (std::exception& e) {
        if (err) *err = U82W(e.what());
    }
    return false;
}

std::wstring HistoryStore::Create(const std::wstring& model, const std::wstring& firstUserText) {
    HistorySession s;
    s.id = MakeId();
    s.title = TrimTitle(firstUserText);
    s.created = Now();
    s.updated = s.created;
    s.model = model;
    sessions_.push_back(std::move(s));
    return sessions_.back().id;
}

HistorySession* HistoryStore::Find(const std::wstring& id) {
    for (auto& s : sessions_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

void HistoryStore::Remove(const std::wstring& id) {
    sessions_.erase(std::remove_if(sessions_.begin(), sessions_.end(),
                                   [&](const HistorySession& s) { return s.id == id; }),
                    sessions_.end());
}

void HistoryStore::Rename(const std::wstring& id, const std::wstring& title) {
    HistorySession* s = Find(id);
    if (!s) return;
    std::wstring t = Trim(title);
    if (t.empty()) return;
    s->title = t;
    s->updated = Now();
}

void HistoryStore::Clear() { sessions_.clear(); }

void HistoryStore::AddMessage(const std::wstring& id, const HistoryMessage& msg) {
    HistorySession* s = Find(id);
    if (!s) return;
    s->messages.push_back(msg);
    s->updated = Now();
    if (s->messages.size() > kMaxMessages) {
        s->messages.erase(s->messages.begin(),
                          s->messages.begin() + (s->messages.size() - kMaxMessages));
    }
}

std::vector<HistorySession*> HistoryStore::Ordered() {
    std::vector<HistorySession*> out;
    out.reserve(sessions_.size());
    for (auto& s : sessions_) out.push_back(&s);
    std::sort(out.begin(), out.end(), [](const HistorySession* a, const HistorySession* b) {
        return a->updated > b->updated;
    });
    return out;
}

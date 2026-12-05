// http.cpp - WinHTTP 实现
#include "http.h"

#include <winhttp.h>

#include <cstdio>
#include <chrono>

namespace {

using Clock = std::chrono::steady_clock;

std::wstring WinHttpError(DWORD code) {
    static HMODULE lib = LoadLibraryW(L"winhttp.dll");
    wchar_t* buf = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_HMODULE |
                                 FORMAT_MESSAGE_IGNORE_INSERTS,
                             lib, code, 0, (LPWSTR)&buf, 0, nullptr);
    std::wstring msg = (n && buf) ? std::wstring(buf, n) : std::wstring();
    if (buf) LocalFree(buf);
    while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n')) msg.pop_back();
    if (msg.empty()) return Format(L"网络错误 %lu", (unsigned long)code);
    return msg;
}

struct ParsedUrl {
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = 80;
    bool https = false;
};

bool ParseUrl(const std::wstring& url, ParsedUrl& out, std::wstring* err) {
    size_t schemeEnd = url.find(L"://");
    if (schemeEnd == std::wstring::npos) {
        if (err) *err = L"无效网址：" + url;
        return false;
    }
    out.https = _wcsnicmp(url.c_str(), L"https", 5) == 0;
    size_t hostStart = schemeEnd + 3;
    size_t pathStart = url.find_first_of(L"/?#", hostStart);
    std::wstring hostPort =
        url.substr(hostStart, pathStart == std::wstring::npos ? std::wstring::npos : pathStart - hostStart);
    std::wstring path = (pathStart == std::wstring::npos) ? L"/" : url.substr(pathStart);
    if (!path.empty() && path[0] == L'?') path = L"/" + path;

    size_t colon = hostPort.rfind(L':');
    if (colon != std::wstring::npos && hostPort.find(L':') == colon) {
        out.port = (INTERNET_PORT)_wtoi(hostPort.substr(colon + 1).c_str());
        out.host = hostPort.substr(0, colon);
    } else {
        out.host = hostPort;
        out.port = out.https ? 443 : 80;
    }
    out.path = path;
    if (out.host.empty()) {
        if (err) *err = L"网址缺少主机名：" + url;
        return false;
    }
    return true;
}

std::wstring StripScheme(const std::wstring& proxy) {
    size_t p = proxy.find(L"://");
    return p == std::wstring::npos ? proxy : proxy.substr(p + 3);
}

struct Request {
    HINTERNET session = nullptr;
    HINTERNET conn = nullptr;
    HINTERNET req = nullptr;
    ParsedUrl url;

    ~Request() { Close(); }

    void Close() {
        if (req) {
            WinHttpCloseHandle(req);
            req = nullptr;
        }
        if (conn) {
            WinHttpCloseHandle(conn);
            conn = nullptr;
        }
        if (session) {
            WinHttpCloseHandle(session);
            session = nullptr;
        }
    }

    bool Open(const ParsedUrl& u, const std::wstring& verb, const std::wstring& proxy,
              const std::wstring& ua, DWORD connectMs, DWORD receiveMs, std::wstring* err) {
        url = u;
        std::wstring proxyServer = StripScheme(proxy);
        session = WinHttpOpen(ua.c_str(),
                              proxyServer.empty() ? WINHTTP_ACCESS_TYPE_NO_PROXY
                                                  : WINHTTP_ACCESS_TYPE_NAMED_PROXY,
                              proxyServer.empty() ? WINHTTP_NO_PROXY_NAME : proxyServer.c_str(),
                              WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session) {
            if (err) *err = L"初始化网络失败：" + WinHttpError(GetLastError());
            return false;
        }
        WinHttpSetTimeouts(session, connectMs, connectMs, connectMs, receiveMs);

        conn = WinHttpConnect(session, u.host.c_str(), u.port, 0);
        if (!conn) {
            if (err) *err = L"连接服务器失败：" + WinHttpError(GetLastError());
            return false;
        }
        req = WinHttpOpenRequest(conn, verb.c_str(), u.path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, u.https ? WINHTTP_FLAG_SECURE : 0);
        if (!req) {
            if (err) *err = L"创建请求失败：" + WinHttpError(GetLastError());
            return false;
        }
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
        WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
        return true;
    }

    bool Send(const std::string& body, const std::wstring& extraHeaders, const std::wstring& ua,
              std::wstring* err) {
        std::wstring headers = L"User-Agent: " + ua + L"\r\n" + extraHeaders;
        BOOL ok = WinHttpSendRequest(
            req, headers.c_str(), (DWORD)-1L,
            body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(), (DWORD)body.size(),
            (DWORD)body.size(), 0);
        if (!ok) {
            if (err) *err = L"发送请求失败：" + WinHttpError(GetLastError());
            return false;
        }
        if (!WinHttpReceiveResponse(req, nullptr)) {
            if (err) *err = L"接收响应失败：" + WinHttpError(GetLastError());
            return false;
        }
        return true;
    }

    bool Status(int* status, std::wstring* err) {
        DWORD code = 0, len = sizeof(code);
        if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &code, &len,
                                 WINHTTP_NO_HEADER_INDEX)) {
            if (err) *err = L"读取状态码失败：" + WinHttpError(GetLastError());
            return false;
        }
        *status = (int)code;
        return true;
    }

    bool ContentLength(uint64_t* length) {
        DWORD len = 0, sz = sizeof(len);
        if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &len, &sz,
                                 WINHTTP_NO_HEADER_INDEX)) {
            return false;
        }
        *length = len;
        return true;
    }

    bool Read(char* buf, DWORD size, DWORD* got, std::wstring* err) {
        DWORD read = 0;
        *got = 0;
        if (!WinHttpReadData(req, buf, size, &read)) {
            if (err) *err = L"读取数据失败：" + WinHttpError(GetLastError());
            return false;
        }
        *got = read;
        return read > 0;
    }
};

std::string ReadBody(Request& r, size_t limit = 0) {
    std::string body;
    char buf[8192];
    std::wstring err;
    DWORD got = 0;
    while (r.Read(buf, sizeof(buf), &got, &err)) {
        body.append(buf, got);
        if (limit && body.size() >= limit) break;
    }
    return body;
}

}  // namespace

HttpResult HttpClient::Get(const std::wstring& url, DWORD timeoutMs) const {
    HttpResult res;
    ParsedUrl u;
    std::wstring err;
    if (!ParseUrl(url, u, &err)) {
        res.error = err;
        return res;
    }
    Request r;
    if (!r.Open(u, L"GET", proxy_, ua_, timeoutMs, timeoutMs, &err)) {
        res.error = err;
        return res;
    }
    if (!r.Send({}, L"", ua_, &err) || !r.Status(&res.status, &err)) {
        res.error = err;
        return res;
    }
    char buf[16384];
    DWORD got = 0;
    while (r.Read(buf, sizeof(buf), &got, &err)) res.body.append(buf, got);
    if (!err.empty()) res.error = err;
    return res;
}

HttpResult HttpClient::PostJson(const std::wstring& url, const std::string& body,
                                DWORD timeoutMs) const {
    HttpResult res;
    ParsedUrl u;
    std::wstring err;
    if (!ParseUrl(url, u, &err)) {
        res.error = err;
        return res;
    }
    Request r;
    if (!r.Open(u, L"POST", proxy_, ua_, timeoutMs, timeoutMs, &err)) {
        res.error = err;
        return res;
    }
    if (!r.Send(body, L"Content-Type: application/json\r\n", ua_, &err) ||
        !r.Status(&res.status, &err)) {
        res.error = err;
        return res;
    }
    char buf[16384];
    DWORD got = 0;
    while (r.Read(buf, sizeof(buf), &got, &err)) res.body.append(buf, got);
    if (!err.empty()) res.error = err;
    return res;
}

bool HttpClient::StreamLines(const std::wstring& url, const std::string& postBody,
                             DWORD timeoutMs,
                             const std::function<bool(const std::string&)>& onLine,
                             HttpResult* result, bool* aborted) const {
    *aborted = false;
    *result = HttpResult{};

    ParsedUrl u;
    std::wstring err;
    if (!ParseUrl(url, u, &err)) {
        result->error = err;
        return false;
    }
    Request r;
    if (!r.Open(u, L"POST", proxy_, ua_, 30000, timeoutMs, &err)) {
        result->error = err;
        return false;
    }
    if (!r.Send(postBody, L"Content-Type: application/json\r\n", ua_, &err) ||
        !r.Status(&result->status, &err)) {
        result->error = err;
        return false;
    }
    if (result->status != 200) {
        result->body = ReadBody(r, 4096);
        return true;
    }

    std::string pending;
    char chunk[16384];
    DWORD got = 0;
    for (;;) {
        if (!r.Read(chunk, sizeof(chunk), &got, &err)) {
            if (!err.empty()) result->error = err;
            break;
        }
        pending.append(chunk, got);
        size_t pos = 0;
        while ((pos = pending.find('\n')) != std::string::npos) {
            std::string line = pending.substr(0, pos);
            pending.erase(0, pos + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            if (!onLine(line)) {
                *aborted = true;
                return true;
            }
        }
    }
    if (!pending.empty()) {
        std::string line = Trim(pending);
        if (!line.empty() && !onLine(line)) *aborted = true;
    }
    return true;
}

HttpResult HttpClient::Download(const std::wstring& url, const fs::path& partPath, bool resume,
                                const std::function<void(uint64_t, uint64_t)>& onProgress,
                                const std::atomic<bool>* stop) const {
    HttpResult res;
    ParsedUrl u;
    std::wstring err;
    if (!ParseUrl(url, u, &err)) {
        res.error = err;
        return res;
    }

    uint64_t have = resume ? FileSizeOf(partPath) : 0;
    std::wstring extra;
    if (have > 0) extra = L"Range: bytes=" + std::to_wstring(have) + L"-\r\n";

    Request r;
    if (!r.Open(u, L"GET", proxy_, ua_, 30000, 30000, &err)) {
        res.error = err;
        return res;
    }
    if (!r.Send({}, extra, ua_, &err) || !r.Status(&res.status, &err)) {
        res.error = err;
        return res;
    }
    if (res.status != 200 && res.status != 206) {
        std::string body = ReadBody(r, 300);
        res.error = Format(L"服务返回 %d：%s", res.status, U82W(body).c_str());
        return res;
    }

    uint64_t contentLen = 0;
    bool hasLen = r.ContentLength(&contentLen);
    bool append = (res.status == 206 && have > 0);
    if (!append) have = 0;
    uint64_t total = append ? have + contentLen : contentLen;
    if (!hasLen) total = 0;

    EnsureDir(partPath.parent_path());
    FILE* f = _wfopen(partPath.c_str(), append ? L"ab" : L"wb");
    if (!f) {
        res.error = L"无法写入文件：" + partPath.wstring();
        return res;
    }

    static const size_t kChunk = 512 * 1024;
    std::vector<char> buf(kChunk);
    uint64_t done = have;
    auto lastReport = Clock::now();
    auto winStart = Clock::now();
    uint64_t winBytes = 0;
    std::wstring readErr;

    for (;;) {
        if (stop && stop->load()) {
            fclose(f);
            res.error = L"已取消";
            return res;
        }
        DWORD got = 0;
        if (!r.Read(buf.data(), (DWORD)buf.size(), &got, &readErr)) break;
        fwrite(buf.data(), 1, got, f);
        done += got;
        winBytes += got;

        auto now = Clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastReport).count() > 600) {
            lastReport = now;
            if (onProgress) onProgress(done, total);
        }
        if (std::chrono::duration_cast<std::chrono::seconds>(now - winStart).count() > 20) {
            if (winBytes < 1536 * 1024) {
                fclose(f);
                res.error = L"链路过慢，换连接重试";
                return res;
            }
            winStart = now;
            winBytes = 0;
        }
    }
    fclose(f);

    if (!readErr.empty()) res.error = readErr;
    if (res.error.empty() && total > 0 && done < total) {
        res.error = Format(L"下载不完整（%s / %s）", HumanSize(done).c_str(),
                           HumanSize(total).c_str());
    }
    if (res.error.empty() && onProgress) onProgress(done, total);
    return res;
}


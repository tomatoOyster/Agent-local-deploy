// http.h - 基于 WinHTTP 的 HTTP 客户端（无第三方库）
#pragma once

#include "common.h"

struct HttpResult {
    int status = 0;
    std::string body;
    std::wstring error;

    bool ok() const { return error.empty() && status >= 200 && status < 300; }
};

class HttpClient {
public:
    explicit HttpClient(std::wstring proxy = L"",
                        std::wstring ua = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64)")
        : proxy_(std::move(proxy)), ua_(std::move(ua)) {}

    HttpResult Get(const std::wstring& url, DWORD timeoutMs) const;
    HttpResult PostJson(const std::wstring& url, const std::string& body, DWORD timeoutMs) const;

    // 逐行读取 NDJSON 流；onLine 返回 false 表示主动停止（aborted=true）
    bool StreamLines(const std::wstring& url, const std::string& postBody, DWORD timeoutMs,
                     const std::function<bool(const std::string&)>& onLine, HttpResult* result,
                     bool* aborted) const;

    // 断点续传下载到 partPath（调用方负责最后改名）
    HttpResult Download(const std::wstring& url, const fs::path& partPath, bool resume,
                        const std::function<void(uint64_t, uint64_t)>& onProgress,
                        const std::atomic<bool>* stop) const;

private:
    std::wstring proxy_;
    std::wstring ua_;
};

// common.h - 基础工具：编码、路径、环境探测、错误类型
#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <string>
#include <vector>
#include <functional>
#include <filesystem>
#include <atomic>
#include <cstdint>

namespace fs = std::filesystem;

// ------------------------------------------------------------------ 常量

inline const wchar_t* kAppTitle = L"Agent-local-deploy";
inline const wchar_t* kOllamaHost = L"127.0.0.1";
inline const int kOllamaPort = 11434;

// ------------------------------------------------------------------ 编码

std::string W2U8(const std::wstring& s);
std::wstring U82W(const std::string& s);
std::wstring Format(const wchar_t* fmt, ...);
std::wstring Trim(const std::wstring& s);
std::string Trim(const std::string& s);
std::wstring Join(const std::vector<std::wstring>& parts, const std::wstring& sep);
std::wstring Base64(const std::vector<unsigned char>& data);
std::wstring Base64(const unsigned char* data, size_t size);

// ------------------------------------------------------------------ 错误

class AppError {
public:
    explicit AppError(std::wstring m) : msg(std::move(m)) {}
    const std::wstring& what() const { return msg; }
    std::wstring msg;
};

// 校验失败（不触发官方安装包回退）
class IntegrityError {
public:
    explicit IntegrityError(std::wstring m) : msg(std::move(m)) {}
    std::wstring msg;
};

// 用户取消（对应 Python 的 InterruptedError）
struct Interrupted {};

enum class Tag { None, Ok, Warn, Err };

using LogFn = std::function<void(const std::wstring&, Tag)>;
// pct < 0 表示不确定进度（对应 Python 的 progress(None, text)）
using ProgressFn = std::function<void(int pct, const std::wstring& text)>;

// ------------------------------------------------------------------ 路径

namespace Paths {
fs::path Root();          // exe 所在目录
fs::path Models();        // <root>\models
fs::path Ollama();        // <root>\ollama
fs::path Downloads();     // <root>\downloads
fs::path Gguf();          // <root>\downloads\gguf
fs::path LogFile();       // <root>\deploy.log
fs::path ConfigFile();    // <root>\config.json
}  // namespace Paths

void EnsureDir(const fs::path& p);
bool FileExists(const fs::path& p);
uint64_t FileSizeOf(const fs::path& p);  // 不存在返回 0
void MoveReplace(const fs::path& from, const fs::path& to);  // 覆盖式移动

// ------------------------------------------------------------------ 杂项

std::wstring NowHms();                     // HH:MM:SS
void AppendLogFile(const std::wstring& line);  // 追加一行到 deploy.log（UTF-8）
std::wstring HumanSize(uint64_t n);        // 1.0 GB / 512 KB / 12 B
double TotalRamGB();
std::wstring DetectGpu();
std::wstring GetEnvVar(const wchar_t* name);
void SetUserEnv(const std::wstring& name, const std::wstring& value);
std::wstring DetectProxy();
bool PortOpen(int port, int timeoutMs);
uint64_t DiskFreeBytes(const fs::path& p);
std::wstring QuoteArg(const std::wstring& a);
std::wstring BuildCommandLine(const std::vector<std::wstring>& args);
void ShowErrorBox(const std::wstring& text, const std::wstring& caption);
std::wstring Win32ErrorMessage(DWORD code);

// 计算文件 SHA256（小写十六进制）；失败返回空
std::wstring Sha256File(const fs::path& p, std::wstring* err = nullptr);

// 运行命令并抓取输出（用于 GPU 探测等），超时会终止子进程
bool RunCapture(const std::vector<std::wstring>& args, DWORD timeoutMs,
                std::wstring& out, DWORD& exitCode);

// 控制台输出（UTF-8 管道 / Unicode 控制台）
void Out(const std::wstring& text);

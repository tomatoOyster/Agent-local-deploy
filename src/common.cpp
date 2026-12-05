// common.cpp - 基础工具实现
#include <winsock2.h>
#include <ws2tcpip.h>

#include "common.h"

#include <cstdarg>
#include <cstdio>
#include <cmath>
#include <mutex>
#include <vector>

#include <wincrypt.h>

// ------------------------------------------------------------------ 编码

std::string W2U8(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring U82W(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), n);
    return out;
}

std::wstring Format(const wchar_t* fmt, ...) {
    wchar_t buf[4096];
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnwprintf_s(buf, _countof(buf), _TRUNCATE, fmt, ap);
    va_end(ap);
    if (n < 0) n = _countof(buf) - 1;
    return std::wstring(buf, (size_t)n);
}

std::wstring Trim(const std::wstring& s) {
    size_t b = 0, e = s.size();
    while (b < e && iswspace(s[b])) ++b;
    while (e > b && iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::string Trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && isspace((unsigned char)s[b])) ++b;
    while (e > b && isspace((unsigned char)s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::wstring Join(const std::vector<std::wstring>& parts, const std::wstring& sep) {
    std::wstring out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += sep;
        out += parts[i];
    }
    return out;
}

std::wstring Base64(const unsigned char* data, size_t size) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::wstring out;
    size_t i = 0;
    while (i + 2 < size) {
        unsigned int v = (data[i] << 16) | (data[i + 1] << 8) | data[i + 2];
        out += (wchar_t)tbl[(v >> 18) & 63];
        out += (wchar_t)tbl[(v >> 12) & 63];
        out += (wchar_t)tbl[(v >> 6) & 63];
        out += (wchar_t)tbl[v & 63];
        i += 3;
    }
    if (i + 1 == size) {
        unsigned int v = data[i] << 16;
        out += (wchar_t)tbl[(v >> 18) & 63];
        out += (wchar_t)tbl[(v >> 12) & 63];
        out += L"==";
    } else if (i + 2 == size) {
        unsigned int v = (data[i] << 16) | (data[i + 1] << 8);
        out += (wchar_t)tbl[(v >> 18) & 63];
        out += (wchar_t)tbl[(v >> 12) & 63];
        out += (wchar_t)tbl[(v >> 6) & 63];
        out += L"=";
    }
    return out;
}

std::wstring Base64(const std::vector<unsigned char>& data) {
    return Base64(data.data(), data.size());
}

// ------------------------------------------------------------------ 路径

namespace {

const fs::path& ExeDir() {
    static fs::path dir = [] {
        std::vector<wchar_t> buf(MAX_PATH);
        for (;;) {
            DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
            if (n == 0) return fs::current_path();
            if (n < buf.size()) return fs::path(std::wstring(buf.data(), n)).parent_path();
            buf.resize(buf.size() * 2);
        }
    }();
    return dir;
}

}  // namespace

namespace Paths {
fs::path Root() { return ExeDir(); }
fs::path Models() { return Root() / L"models"; }
fs::path Ollama() { return Root() / L"ollama"; }
fs::path Downloads() { return Root() / L"downloads"; }
fs::path Gguf() { return Downloads() / L"gguf"; }
fs::path LogFile() { return Root() / L"deploy.log"; }
fs::path ConfigFile() { return Root() / L"config.json"; }
}  // namespace Paths

void EnsureDir(const fs::path& p) {
    std::error_code ec;
    fs::create_directories(p, ec);
}

bool FileExists(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

uint64_t FileSizeOf(const fs::path& p) {
    std::error_code ec;
    auto sz = fs::file_size(p, ec);
    return ec ? 0 : (uint64_t)sz;
}

void MoveReplace(const fs::path& from, const fs::path& to) {
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        throw AppError(Format(L"移动文件失败：%s", Win32ErrorMessage(GetLastError()).c_str()));
    }
}

// ------------------------------------------------------------------ 杂项

std::wstring NowHms() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return Format(L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
}

void AppendLogFile(const std::wstring& line) {
    EnsureDir(Paths::Root());
    FILE* f = _wfopen(Paths::LogFile().c_str(), L"ab");
    if (!f) return;
    std::string u8 = W2U8(line) + "\r\n";
    fwrite(u8.data(), 1, u8.size(), f);
    fclose(f);
}

std::wstring HumanSize(uint64_t n) {
    const wchar_t* units[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    double d = (double)n;
    int u = 0;
    while (u < 4 && d >= 1024.0) {
        d /= 1024.0;
        ++u;
    }
    if (u == 0) return Format(L"%llu B", (unsigned long long)n);
    return Format(L"%.1f %s", d, units[u]);
}

double TotalRamGB() {
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (!GlobalMemoryStatusEx(&ms)) return 0.0;
    double gb = (double)ms.ullTotalPhys / 1073741824.0;
    return std::round(gb * 10.0) / 10.0;
}

std::wstring DetectGpu() {
    static const wchar_t* kScript =
        L"[Console]::OutputEncoding=[Text.Encoding]::UTF8;"
        L"Get-CimInstance Win32_VideoController | "
        L"Where-Object {$_.Name -notmatch 'Virtual|Parsec|GameViewer|Basic|Remote'} | "
        L"Select-Object -First 2 -ExpandProperty Name";

    std::wstring script(kScript);
    std::vector<unsigned char> raw;
    raw.reserve(script.size() * 2);
    for (wchar_t c : script) {
        raw.push_back((unsigned char)(c & 0xFF));
        raw.push_back((unsigned char)((c >> 8) & 0xFF));
    }
    std::wstring encoded = Base64(raw);

    std::wstring out;
    DWORD code = 0;
    if (!RunCapture({L"powershell", L"-NoProfile", L"-NonInteractive", L"-EncodedCommand", encoded},
                    20000, out, code)) {
        return L"未知";
    }

    std::vector<std::wstring> names;
    size_t pos = 0;
    while (pos < out.size()) {
        size_t e = out.find_first_of(L"\r\n", pos);
        std::wstring line = out.substr(pos, e == std::wstring::npos ? std::wstring::npos : e - pos);
        pos = (e == std::wstring::npos) ? out.size() : e + 1;
        line = Trim(line);
        if (!line.empty()) names.push_back(line);
    }
    if (names.empty()) return L"未检测到独显";
    if (names.size() > 2) names.resize(2);
    return Join(names, L" / ");
}

std::wstring GetEnvVar(const wchar_t* name) {
    DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (n == 0) return {};
    std::wstring v(n, L'\0');
    GetEnvironmentVariableW(name, v.data(), n);
    if (!v.empty() && v.back() == L'\0') v.pop_back();
    return v;
}

void SetUserEnv(const std::wstring& name, const std::wstring& value) {
    SetEnvironmentVariableW(name.c_str(), value.c_str());
    HKEY key = nullptr;
    DWORD disp = 0;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Environment", 0, nullptr, 0, KEY_SET_VALUE,
                        nullptr, &key, &disp) == ERROR_SUCCESS) {
        RegSetValueExW(key, name.c_str(), 0, REG_SZ, (const BYTE*)value.c_str(),
                       (DWORD)((value.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }
    DWORD_PTR dummy = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"Environment",
                        SMTO_ABORTIFHUNG, 1000, &dummy);
}

static bool StartsWithNoCase(const std::wstring& s, const wchar_t* prefix) {
    size_t n = wcslen(prefix);
    return s.size() >= n && _wcsnicmp(s.c_str(), prefix, n) == 0;
}

std::wstring DetectProxy() {
    const wchar_t* keys[] = {L"HTTPS_PROXY", L"https_proxy", L"HTTP_PROXY", L"http_proxy",
                             L"ALL_PROXY", L"all_proxy"};
    for (const wchar_t* k : keys) {
        std::wstring v = GetEnvVar(k);
        if (!v.empty()) return v.find(L"://") != std::wstring::npos ? v : L"http://" + v;
    }

    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings", 0,
                      KEY_READ, &key) == ERROR_SUCCESS) {
        DWORD enable = 0, size = sizeof(enable), type = 0;
        RegQueryValueExW(key, L"ProxyEnable", nullptr, &type, (LPBYTE)&enable, &size);
        if (enable) {
            wchar_t buf[2048] = {};
            DWORD len = sizeof(buf), t2 = 0;
            if (RegQueryValueExW(key, L"ProxyServer", nullptr, &t2, (LPBYTE)buf, &len) ==
                ERROR_SUCCESS) {
                std::wstring server = buf;
                if (server.find(L'=') != std::wstring::npos) {
                    size_t start = 0;
                    while (start <= server.size()) {
                        size_t semi = server.find(L';', start);
                        std::wstring part =
                            server.substr(start, semi == std::wstring::npos ? std::wstring::npos
                                                                           : semi - start);
                        if (StartsWithNoCase(part, L"http=") || StartsWithNoCase(part, L"https=")) {
                            server = part.substr(part.find(L'=') + 1);
                            break;
                        }
                        if (semi == std::wstring::npos) break;
                        start = semi + 1;
                    }
                }
                if (!Trim(server).empty()) {
                    if (!StartsWithNoCase(server, L"http")) server = L"http://" + server;
                    RegCloseKey(key);
                    return server;
                }
            }
        }
        RegCloseKey(key);
    }

    static const int ports[] = {7890, 7897, 10809, 10808, 1080, 2080, 8889, 8080};
    for (int p : ports) {
        if (PortOpen(p, 300)) return Format(L"http://127.0.0.1:%d", p);
    }
    return {};
}

bool PortOpen(int port, int timeoutMs) {
    static std::once_flag init;
    std::call_once(init, [] {
        WSADATA d{};
        WSAStartup(MAKEWORD(2, 2), &d);
    });
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);
    addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    connect(s, (sockaddr*)&addr, sizeof(addr));

    fd_set wf;
    FD_ZERO(&wf);
    FD_SET(s, &wf);
    timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    bool ok = false;
    if (select(0, nullptr, &wf, nullptr, &tv) > 0) {
        int err = 0, len = sizeof(err);
        getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &len);
        ok = (err == 0);
    }
    closesocket(s);
    return ok;
}

uint64_t DiskFreeBytes(const fs::path& p) {
    ULARGE_INTEGER freeBytes{};
    if (!GetDiskFreeSpaceExW(p.c_str(), &freeBytes, nullptr, nullptr)) return 0;
    return freeBytes.QuadPart;
}

std::wstring QuoteArg(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : a) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out += L'"';
            backslashes = 0;
            continue;
        }
        out.append(backslashes, L'\\');
        backslashes = 0;
        out += c;
    }
    out.append(backslashes * 2, L'\\');
    out += L'"';
    return out;
}

std::wstring BuildCommandLine(const std::vector<std::wstring>& args) {
    std::wstring out;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) out += L' ';
        out += QuoteArg(args[i]);
    }
    return out;
}

std::wstring Win32ErrorMessage(DWORD code) {
    wchar_t* buf = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                 FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, code, 0, (LPWSTR)&buf, 0, nullptr);
    std::wstring msg = (n && buf) ? std::wstring(buf, n) : Format(L"错误码 %lu", code);
    if (buf) LocalFree(buf);
    while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n')) msg.pop_back();
    return msg;
}

void ShowErrorBox(const std::wstring& text, const std::wstring& caption) {
    MessageBoxW(nullptr, text.c_str(), caption.c_str(), MB_OK | MB_ICONERROR);
}

void Out(const std::wstring& text) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h && h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode)) {
        DWORD written = 0;
        WriteConsoleW(h, text.c_str(), (DWORD)text.size(), &written, nullptr);
        return;
    }
    std::string u8 = W2U8(text);
    fwrite(u8.data(), 1, u8.size(), stdout);
    fflush(stdout);
}

std::wstring Sha256File(const fs::path& path, std::wstring* err) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) {
        if (err) *err = L"无法打开文件：" + path.wstring();
        return {};
    }

    HCRYPTPROV prov = 0;
    HCRYPTHASH hash = 0;
    bool ok = true;
    if (!CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        ok = false;
        if (err) *err = L"初始化加密库失败：" + Win32ErrorMessage(GetLastError());
    }
    if (ok && !CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
        ok = false;
        if (err) *err = L"创建 SHA256 上下文失败：" + Win32ErrorMessage(GetLastError());
    }

    std::vector<unsigned char> buf(1024 * 1024);
    while (ok) {
        size_t n = fread(buf.data(), 1, buf.size(), f);
        if (n == 0) break;
        if (!CryptHashData(hash, buf.data(), (DWORD)n, 0)) {
            ok = false;
            if (err) *err = L"计算 SHA256 失败：" + Win32ErrorMessage(GetLastError());
            break;
        }
    }
    fclose(f);

    std::wstring result;
    if (ok) {
        BYTE digest[32] = {};
        DWORD len = sizeof(digest);
        if (CryptGetHashParam(hash, HP_HASHVAL, digest, &len, 0)) {
            static const wchar_t* hex = L"0123456789abcdef";
            for (DWORD i = 0; i < len; ++i) {
                result += hex[digest[i] >> 4];
                result += hex[digest[i] & 0x0F];
            }
        } else {
            if (err) *err = L"读取 SHA256 结果失败：" + Win32ErrorMessage(GetLastError());
        }
    }

    if (hash) CryptDestroyHash(hash);
    if (prov) CryptReleaseContext(prov, 0);
    return result;
}

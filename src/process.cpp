// process.cpp
#include "process.h"

#include <cstring>
#include <thread>

namespace {

const std::wstring* FindOverride(
    const std::vector<std::pair<std::wstring, std::wstring>>& overrides, const std::wstring& key) {
    for (const auto& ov : overrides) {
        if (_wcsicmp(ov.first.c_str(), key.c_str()) == 0) return &ov.second;
    }
    return nullptr;
}

std::vector<wchar_t> BuildEnvBlock(
    const std::vector<std::pair<std::wstring, std::wstring>>& overrides) {
    std::vector<std::wstring> lines;

    LPWCH env = GetEnvironmentStringsW();
    if (env) {
        for (LPWCH p = env; *p; p += wcslen(p) + 1) {
            std::wstring entry = p;
            size_t eq = entry.find(L'=');
            if (eq != std::wstring::npos && eq > 0) {
                std::wstring key = entry.substr(0, eq);
                if (const std::wstring* v = FindOverride(overrides, key)) {
                    lines.push_back(key + L"=" + *v);
                    continue;
                }
            }
            lines.push_back(std::move(entry));
        }
        FreeEnvironmentStringsW(env);
    }

    for (const auto& ov : overrides) {
        bool exists = false;
        for (const auto& line : lines) {
            size_t eq = line.find(L'=');
            if (eq != std::wstring::npos && eq > 0 &&
                _wcsicmp(line.substr(0, eq).c_str(), ov.first.c_str()) == 0) {
                exists = true;
                break;
            }
        }
        if (!exists) lines.push_back(ov.first + L"=" + ov.second);
    }

    std::vector<wchar_t> block;
    for (const auto& line : lines) {
        block.insert(block.end(), line.begin(), line.end());
        block.push_back(0);
    }
    block.push_back(0);
    return block;
}

}  // namespace

Proc::~Proc() { Close(); }

bool Proc::Start(const std::vector<std::wstring>& args,
                 const std::vector<std::pair<std::wstring, std::wstring>>& envOverrides,
                 std::wstring* err, bool discardStderr) {
    if (args.empty()) {
        if (err) *err = L"命令为空";
        return false;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) {
        if (err) *err = L"创建管道失败：" + Win32ErrorMessage(GetLastError());
        return false;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    HANDLE nulHandle = INVALID_HANDLE_VALUE;
    if (discardStderr) {
        nulHandle = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = (nulHandle != INVALID_HANDLE_VALUE) ? nulHandle : writePipe;
    si.hStdInput = nullptr;

    std::wstring cmd = BuildCommandLine(args);
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(0);

    // CreateProcess 的 lpApplicationName 不会搜索 PATH，这里补上（例如 powershell）
    std::wstring app = args[0];
    if (app.find_first_of(L"\\/") == std::wstring::npos) {
        wchar_t resolved[4096] = {};
        DWORD n = SearchPathW(nullptr, app.c_str(), L".exe", _countof(resolved), resolved, nullptr);
        if (n > 0 && n < _countof(resolved)) app = resolved;
    }

    std::vector<wchar_t> envBlock = BuildEnvBlock(envOverrides);

    BOOL ok = CreateProcessW(app.c_str(), cmdBuf.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, envBlock.data(),
                             nullptr, &si, &pi_);
    DWORD createErr = GetLastError();
    CloseHandle(writePipe);
    if (nulHandle != INVALID_HANDLE_VALUE) CloseHandle(nulHandle);

    if (!ok) {
        CloseHandle(readPipe);
        if (err) *err = L"启动进程失败：" + Win32ErrorMessage(createErr) + L"（" + args[0] + L"）";
        return false;
    }
    outRead_ = readPipe;
    started_ = true;
    return true;
}

bool Proc::ReadLine(std::wstring& line) {
    for (;;) {
        size_t pos = buf_.find('\n');
        if (pos != std::string::npos) {
            std::string l = buf_.substr(0, pos);
            buf_.erase(0, pos + 1);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            line = U82W(l);
            return true;
        }
        if (eof_) {
            if (!buf_.empty()) {
                line = U82W(buf_);
                buf_.clear();
                return true;
            }
            return false;
        }
        if (!outRead_) {
            eof_ = true;
            continue;
        }
        char chunk[65536];
        DWORD got = 0;
        if (!ReadFile(outRead_, chunk, sizeof(chunk), &got, nullptr) || got == 0) {
            eof_ = true;
            continue;
        }
        buf_.append(chunk, got);
    }
}

std::wstring Proc::ReadAll() {
    std::wstring all;
    std::wstring line;
    while (ReadLine(line)) {
        if (!all.empty()) all += L"\n";
        all += line;
    }
    return all;
}

bool Proc::Running() const {
    if (!started_ || !pi_.hProcess) return false;
    return WaitForSingleObject(pi_.hProcess, 0) == WAIT_TIMEOUT;
}

bool Proc::Wait(DWORD timeoutMs) {
    if (!started_ || !pi_.hProcess) return true;
    return WaitForSingleObject(pi_.hProcess, timeoutMs) == WAIT_OBJECT_0;
}

DWORD Proc::ExitCode() const {
    DWORD code = 0;
    if (started_ && pi_.hProcess) GetExitCodeProcess(pi_.hProcess, &code);
    return code;
}

void Proc::Terminate() {
    if (started_ && pi_.hProcess) TerminateProcess(pi_.hProcess, 1);
}

void Proc::Close() {
    if (outRead_) {
        CloseHandle(outRead_);
        outRead_ = nullptr;
    }
    if (pi_.hThread) {
        CloseHandle(pi_.hThread);
        pi_.hThread = nullptr;
    }
    if (pi_.hProcess) {
        CloseHandle(pi_.hProcess);
        pi_.hProcess = nullptr;
    }
    started_ = false;
}

bool RunCapture(const std::vector<std::wstring>& args, DWORD timeoutMs,
                std::wstring& out, DWORD& exitCode) {
    Proc proc;
    std::wstring err;
    if (!proc.Start(args, {}, &err, true)) {
        out = err;
        exitCode = 1;
        return false;
    }

    std::wstring captured;
    std::thread reader([&proc, &captured] { captured = proc.ReadAll(); });

    DWORD wait = WaitForSingleObject(proc.Handle(), timeoutMs);
    bool timedOut = (wait == WAIT_TIMEOUT);
    if (timedOut) {
        proc.Terminate();
        WaitForSingleObject(proc.Handle(), 3000);
    }
    reader.join();

    exitCode = proc.ExitCode();
    out = std::move(captured);
    return !timedOut;
}

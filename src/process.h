// process.h - 子进程（管道捕获 stdout+stderr，不弹黑窗）
#pragma once

#include "common.h"

class Proc {
public:
    Proc() = default;
    ~Proc();
    Proc(const Proc&) = delete;
    Proc& operator=(const Proc&) = delete;

    bool Start(const std::vector<std::wstring>& args,
               const std::vector<std::pair<std::wstring, std::wstring>>& envOverrides,
               std::wstring* err, bool discardStderr = false);

    // 读取一行（阻塞）。返回 false 表示输出结束。
    bool ReadLine(std::wstring& line);
    std::wstring ReadAll();

    bool Running() const;
    bool Wait(DWORD timeoutMs);
    DWORD ExitCode() const;
    void Terminate();
    void Close();

    HANDLE Handle() const { return pi_.hProcess; }
    DWORD Pid() const { return pi_.dwProcessId; }

private:
    PROCESS_INFORMATION pi_{};
    HANDLE outRead_ = nullptr;
    std::string buf_;
    bool eof_ = false;
    bool started_ = false;
};

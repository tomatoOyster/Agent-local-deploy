// main.cpp - 入口：GUI / --selftest / --deploy
#include "common.h"
#include "deploy.h"
#include "ui.h"

#include <chrono>
#include <cstdio>

namespace {

int CliDeploy(const std::wstring& modelName, bool official) {
    const ModelSpec* spec = SpecOf(modelName);
    if (!spec) {
        std::vector<std::wstring> names;
        for (const auto& m : ModelSpecs()) names.push_back(L"'" + m.name + L"'");
        Out(Format(L"未知模型 %s，可选：[%s]\n", modelName.c_str(), Join(names, L", ").c_str()));
        return 2;
    }

    auto last = std::chrono::steady_clock::now();
    auto log = [](const std::wstring& msg, Tag) { Out(L"[" + NowHms() + L"] " + msg + L"\n"); };
    auto progress = [&](int pct, const std::wstring& text) {
        auto now = std::chrono::steady_clock::now();
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count();
        if (pct < 0 || ms > 2000) {
            last = now;
            Out(L"    " + text + L"\n");
        }
    };

    std::atomic<bool> stop{false};
    try {
        DeployPipeline(*spec, log, stop, progress, official);
        log(L"部署完成", Tag::None);
        return 0;
    } catch (Interrupted&) {
        log(L"任务已停止", Tag::None);
        return 1;
    } catch (AppError& e) {
        log(L"部署失败：" + e.msg, Tag::None);
        AppendLogFile(L"部署失败：" + e.msg);
        return 1;
    } catch (std::exception& e) {
        std::wstring msg = U82W(e.what());
        log(L"部署失败：" + msg, Tag::None);
        AppendLogFile(L"部署失败：" + msg);
        return 1;
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    bool selftest = false, deploy = false, official = false;
    std::wstring model = L"deepseek-r1:7b";
    std::wstring shaPath;

    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--selftest") {
            selftest = true;
        } else if (a == L"--deploy") {
            deploy = true;
            if (i + 1 < argc && argv[i + 1][0] != L'-') model = argv[++i];
        } else if (a == L"--official") {
            official = true;
        } else if (a == L"--sha256") {
            if (i + 1 < argc) shaPath = argv[++i];
        }
    }

    if (!shaPath.empty()) {
        std::wstring err;
        std::wstring hash = Sha256File(fs::path(shaPath), &err);
        if (hash.empty()) {
            Out(L"SHA256 失败：" + err + L"\n");
            return 1;
        }
        Out(hash + L"\n");
        return 0;
    }
    if (selftest) {
        RunSelftest();
        return 0;
    }
    if (deploy) return CliDeploy(model, official);

    // GUI 模式：双启动（资源管理器）时隐藏自动分配的黑色控制台；
    // 从已有终端启动时不动用户的窗口。
    HWND console = GetConsoleWindow();
    if (console) {
        DWORD pids[4] = {};
        if (GetConsoleProcessList(pids, 4) <= 1) ShowWindow(console, SW_HIDE);
    }

    return RunGui(GetModuleHandleW(nullptr));
}

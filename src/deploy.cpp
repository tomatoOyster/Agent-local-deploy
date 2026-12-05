// deploy.cpp - 部署流水线（对应 Python 版 deploy_pipeline / install_ollama_runtime）
#include "deploy.h"

#include "json.h"
#include "process.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

using Clock = std::chrono::steady_clock;

namespace {

const wchar_t* kInstallerVersionFallback = L"v0.40.19";

const uint64_t kGiB = 1024ull * 1024 * 1024;
const uint64_t kInstallerMinBytes = 1500ull * 1024 * 1024;
const uint64_t kInstallerSkipBytes = 1500ull * 1024 * 1024;

const wchar_t* kServerRuntimeUrl = L"https://hfsdr.cn/ollama";
// 服务器下载的运行环境 SHA256
const wchar_t* kOllamaArchiveSha256 =
    L"be684af9917fa78439d576ee5c7611f38fbee5a641e3d2de0c6ad33009377dbe";
const wchar_t* kPortableMinBytesLabel = L"1.9GB";
const uint64_t kPortableMinBytes = 1024ull * 1024 * 1024;

std::vector<std::wstring> ResolveInstallerUrls(const std::wstring& proxy) {
    std::wstring ver = kInstallerVersionFallback;
    HttpClient hc(proxy);
    HttpResult r = hc.Get(L"https://api.github.com/repos/ollama/ollama/releases/latest", 10000);
    if (r.ok()) {
        Json j = Json::Parse(r.body);
        if (const Json* tag = j.Find("tag_name")) {
            std::wstring v = U82W(tag->AsStr());
            if (!v.empty()) ver = v;
        }
    }
    std::wstring gh =
        L"https://github.com/ollama/ollama/releases/download/" + ver + L"/OllamaSetup.exe";
    std::vector<std::wstring> urls;
    urls.push_back(gh);
    urls.push_back(L"https://gh-proxy.com/" + gh);
    urls.push_back(L"https://ollama.com/download/OllamaSetup.exe");
    urls.push_back(L"https://ollama.ac.cn/download/OllamaSetup.exe");
    return urls;
}

void DownloadPatient(const std::vector<std::wstring>& urls, const fs::path& dest,
                     const std::function<void(uint64_t, uint64_t)>& onProgress,
                     std::atomic<bool>& stop, int minutes, uint64_t minSize,
                     const std::wstring& proxy) {
    EnsureDir(dest.parent_path());
    fs::path part = dest;
    part += L".part";

    auto deadline = Clock::now() + std::chrono::minutes(minutes);
    int attempt = 0;
    std::wstring lastErr = L"未知错误";

    while (Clock::now() < deadline) {
        if (stop.load()) throw Interrupted{};
        const std::wstring& url = urls[(size_t)attempt % urls.size()];
        ++attempt;
        try {
            HttpClient hc(proxy);
            HttpResult r = hc.Download(url, part, true, onProgress, &stop);
            if (stop.load()) throw Interrupted{};
            if (!r.error.empty()) throw AppError(r.error);
            uint64_t size = FileSizeOf(part);
            if (minSize && size < minSize)
                throw AppError(Format(L"文件不完整（%s）", HumanSize(size).c_str()));
            MoveReplace(part, dest);
            return;
        } catch (Interrupted&) {
            throw;
        } catch (AppError& e) {
            lastErr = e.msg;
            Sleep(3000);
        }
    }
    throw AppError(
        Format(L"下载超时（%d 分钟，已尝试 %d 次）：%s", minutes, attempt, lastErr.c_str()));
}

std::wstring InstallOfficialInstaller(const LogFn& log, std::atomic<bool>& stop,
                                      const ProgressFn& progress) {
    fs::path installer = Paths::Downloads() / L"OllamaSetup.exe";
    if (!(FileExists(installer) && FileSizeOf(installer) > kInstallerSkipBytes)) {
        std::wstring proxy = DetectProxy();
        if (!proxy.empty()) log(L"检测到本地代理 " + proxy + L"，安装包将走代理下载", Tag::None);

        std::vector<std::wstring> urls = ResolveInstallerUrls(proxy);
        log(L"开始下载 Ollama 运行环境（约 1.9GB，链路不稳时会自动换源续传）…", Tag::None);

        auto onProgress = [&](uint64_t d, uint64_t t) {
            if (t) {
                int pct = (int)(d * 100 / t);
                progress(pct, Format(L"下载安装包 %s / %s（%d%%）", HumanSize(d).c_str(),
                                     HumanSize(t).c_str(), pct));
            } else {
                progress(0, L"下载安装包 " + HumanSize(d));
            }
        };

        try {
            DownloadPatient(urls, installer, onProgress, stop, 25, kInstallerMinBytes, proxy);
        } catch (Interrupted&) {
            throw;
        } catch (AppError& e) {
            throw AppError(Format(
                L"%s\n\n可手动解决：自行下载 OllamaSetup.exe（任意渠道），放到 %s 目录后，重新点“一键部署”。",
                e.msg.c_str(), Paths::Downloads().wstring().c_str()));
        }
    }

    log(L"下载完成，开始静默安装（约 1-3 分钟，请勿关闭窗口）…", Tag::None);
    progress(100, L"正在安装 Ollama 运行环境…");

    Proc proc;
    std::wstring err;
    std::vector<std::pair<std::wstring, std::wstring>> env;
    env.emplace_back(L"OLLAMA_MODELS", Paths::Models().wstring());
    if (!proc.Start({installer.wstring(), L"/VERYSILENT", L"/NORESTART", L"/SUPPRESSMSGBOXES",
                     L"/DIR=" + Paths::Ollama().wstring()},
                    env, &err)) {
        throw AppError(err);
    }

    auto deadline = Clock::now() + std::chrono::minutes(10);
    while (proc.Running()) {
        if (stop.load()) {
            proc.Terminate();
            throw Interrupted{};
        }
        if (Clock::now() > deadline) throw AppError(L"安装超时，请手动运行 downloads\\OllamaSetup.exe 安装");
        Sleep(1000);
    }
    log(Format(L"安装程序退出码：%lu", (unsigned long)proc.ExitCode()), Tag::None);

    std::wstring exe = Ollama::FindExe();
    if (exe.empty()) throw AppError(L"安装后未找到 ollama.exe，请手动安装后重试");
    return exe;
}

bool LooksLikeZip(const fs::path& p) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return false;
    unsigned char head[4] = {};
    size_t n = fread(head, 1, 4, f);
    fclose(f);
    return n == 4 && head[0] == 'P' && head[1] == 'K' && head[2] == 3 && head[3] == 4;
}

// 首次使用：从 hfsdr.cn 下载便携运行环境 zip，校验后解压到程序目录
std::wstring InstallPortableRuntime(const LogFn& log, std::atomic<bool>& stop,
                                    const ProgressFn& progress) {
    fs::path archive = Paths::Downloads() / L"ollama.zip";
    fs::path part = archive;
    part += L".part";
    bool cached = FileExists(archive) && FileSizeOf(archive) > kPortableMinBytes &&
                  LooksLikeZip(archive);
    bool downloaded = false;

    if (!cached) {
        std::error_code ec;
        fs::remove(archive, ec);
        fs::remove(part, ec);
        log(L"首次运行需要下载 Ollama 运行环境（约 " + std::wstring(kPortableMinBytesLabel) +
                L"）…",
            Tag::None);
        log(L"下载地址：" + std::wstring(kServerRuntimeUrl), Tag::None);

        auto onProgress = [&](uint64_t d, uint64_t t) {
            if (t) {
                int pct = (int)(d * 100 / t);
                progress(pct, Format(L"下载运行环境 %s / %s（%d%%）", HumanSize(d).c_str(),
                                     HumanSize(t).c_str(), pct));
            } else {
                progress(0, L"下载运行环境 " + HumanSize(d));
            }
        };
        DownloadPatient({kServerRuntimeUrl}, archive, onProgress, stop, 60, kPortableMinBytes,
                        L"");
        downloaded = true;
    } else {
        log(L"发现已下载的运行环境安装包，跳过下载", Tag::None);
    }

    if (!LooksLikeZip(archive)) {
        std::error_code ec;
        fs::remove(archive, ec);
        throw AppError(L"运行环境安装包不是有效的 zip 文件");
    }

    if (downloaded) {
        progress(-1, L"正在校验 SHA256…");
        log(L"正在校验运行环境 SHA256（下载后必须校验）…", Tag::None);
        std::wstring hashErr;
        std::wstring actual = Sha256File(archive, &hashErr);
        if (actual.empty()) {
            std::error_code ec;
            fs::remove(archive, ec);
            throw AppError(L"SHA256 计算失败：" + hashErr);
        }
        if (_wcsicmp(actual.c_str(), kOllamaArchiveSha256) != 0) {
            std::error_code ec;
            fs::remove(archive, ec);
            throw IntegrityError(Format(L"SHA256 校验不通过（期望 %s，实际 %s），文件已删除",
                                        kOllamaArchiveSha256, actual.c_str()));
        }
        log(L"SHA256 校验通过", Tag::Ok);
    }

    progress(-1, L"正在解压运行环境…");
    log(L"开始解压 Ollama 运行环境（约 1-3 分钟）…", Tag::None);

    Proc tar;
    std::wstring err;
    if (!tar.Start({L"tar.exe", L"-xf", archive.wstring(), L"-C", Paths::Root().wstring()}, {},
                   &err)) {
        throw AppError(err);
    }

    std::thread drain([&tar] {
        std::wstring line;
        while (tar.ReadLine(line)) {
        }
    });
    auto finishTar = [&] {
        tar.Wait(20000);
        drain.join();
    };

    auto deadline = Clock::now() + std::chrono::minutes(20);
    try {
        while (tar.Running()) {
            if (stop.load()) {
                tar.Terminate();
                throw Interrupted{};
            }
            if (Clock::now() > deadline) {
                tar.Terminate();
                throw AppError(L"解压运行环境超时");
            }
            Sleep(300);
        }
    } catch (...) {
        finishTar();
        throw;
    }
    finishTar();

    std::error_code ec;
    if (tar.ExitCode() != 0 || !FileExists(Paths::Ollama() / L"ollama.exe")) {
        fs::remove(archive, ec);
        throw AppError(
            Format(L"解压运行环境失败（tar 退出码 %lu）", (unsigned long)tar.ExitCode()));
    }

    if (FileExists(archive)) {
        fs::remove(archive, ec);
        log(L"已删除临时安装包，释放空间", Tag::None);
    }
    log(L"Ollama 运行环境已就绪", Tag::Ok);
    return (Paths::Ollama() / L"ollama.exe").wstring();
}

// 便携包（hfsdr.cn）→ 官方安装包
std::wstring InstallOllamaRuntime(const LogFn& log, std::atomic<bool>& stop,
                                  const ProgressFn& progress) {
    try {
        return InstallPortableRuntime(log, stop, progress);
    } catch (Interrupted&) {
        throw;
    } catch (IntegrityError& e) {
        log(L"运行环境校验失败：" + e.msg, Tag::Err);
        throw AppError(e.msg);
    } catch (AppError& e) {
        log(L"获取运行环境失败：" + e.msg, Tag::Warn);
        log(L"改为从官方源下载安装包（较慢，可能弹出权限确认）…", Tag::Warn);
        return InstallOfficialInstaller(log, stop, progress);
    }
}

bool Contains(const std::vector<std::wstring>& names, const std::wstring& name) {
    for (const auto& n : names) {
        if (n == name) return true;
    }
    return false;
}

std::wstring ModelscopeUrl(const ModelSpec& spec) {
    return L"https://modelscope.cn/api/v1/models/" + spec.repo +
           L"/repo?Revision=master&FilePath=" + spec.file;
}

void PrependPath(const std::wstring& dir) {
    std::wstring old = GetEnvVar(L"PATH");
    SetEnvironmentVariableW(L"PATH", (dir + L";" + old).c_str());
}

}  // namespace

const std::vector<ModelSpec>& ModelSpecs() {
    static const std::vector<ModelSpec> kModels = {
        {L"deepseek-r1:1.5b", L"轻量版", 8, L"速度很快，适合低配机器",
         L"unsloth/DeepSeek-R1-Distill-Qwen-1.5B-GGUF",
         L"DeepSeek-R1-Distill-Qwen-1.5B-Q4_K_M.gguf", 1.04},
        {L"deepseek-r1:7b", L"推荐版", 16, L"通用问答/写作用，CPU 约 5-10 字每秒",
         L"unsloth/DeepSeek-R1-Distill-Qwen-7B-GGUF",
         L"DeepSeek-R1-Distill-Qwen-7B-Q4_K_M.gguf", 4.36},
        {L"deepseek-r1:8b", L"进阶版", 16, L"质量与 7B 接近，略慢",
         L"unsloth/DeepSeek-R1-Distill-Llama-8B-GGUF",
         L"DeepSeek-R1-Distill-Llama-8B-Q4_K_M.gguf", 4.58},
        {L"deepseek-r1:14b", L"高配版", 24, L"回答更细致，纯 CPU 运行较慢",
         L"unsloth/DeepSeek-R1-Distill-Qwen-14B-GGUF",
         L"DeepSeek-R1-Distill-Qwen-14B-Q4_K_M.gguf", 8.37},
        {L"deepseek-r1:32b", L"顶配版", 32, L"质量最好，纯 CPU 很慢，需耐心",
         L"unsloth/DeepSeek-R1-Distill-Qwen-32B-GGUF",
         L"DeepSeek-R1-Distill-Qwen-32B-Q4_K_M.gguf", 18.49},
    };
    return kModels;
}

const ModelSpec* SpecOf(const std::wstring& name) {
    for (const auto& s : ModelSpecs()) {
        if (s.name == name) return &s;
    }
    return nullptr;
}

std::wstring RecommendModel(double ramGb) {
    if (ramGb >= 64) return L"deepseek-r1:14b";
    return ramGb >= 16 ? L"deepseek-r1:7b" : L"deepseek-r1:1.5b";
}

std::wstring SizeText(const ModelSpec& spec) { return Format(L"%.2f", spec.sizeGb); }

void DeployPipeline(const ModelSpec& spec, const LogFn& log, std::atomic<bool>& stop,
                    const ProgressFn& progress, bool useOfficial) {
    EnsureDir(Paths::Models());
    EnsureDir(Paths::Downloads());
    EnsureDir(Paths::Gguf());

    SetUserEnv(L"OLLAMA_MODELS", Paths::Models().wstring());
    log(L"模型目录：" + Paths::Models().wstring(), Tag::None);

    std::wstring exe = Ollama::FindExe();
    if (exe.empty()) {
        log(L"未检测到 Ollama 运行环境", Tag::None);
        exe = InstallOllamaRuntime(log, stop, progress);
    } else {
        PrependPath(fs::path(exe).parent_path().wstring());
    }
    log(L"Ollama：" + exe, Tag::Ok);

    if (stop.load()) throw Interrupted{};
    progress(-1, L"正在启动服务…");
    Ollama::EnsureServer(exe, log, stop, useOfficial ? DetectProxy() : L"");
    log(L"服务已就绪", Tag::Ok);

    std::vector<std::wstring> installed = Ollama::ListModels();
    if (Contains(installed, spec.name)) {
        log(spec.name + L" 已存在，跳过下载", Tag::Ok);
        progress(100, L"已就绪");
        return;
    }

    if (useOfficial) {
        log(L"使用 Ollama 官方源下载 " + spec.name + L"（国际网络慢时会很慢）…", Tag::None);
        Ollama::PullModel(spec.name, log, progress, stop);
    } else {
        fs::path gguf = Paths::Gguf() / spec.file;
        bool sizeOk = FileExists(gguf) &&
                      std::fabs((double)FileSizeOf(gguf) / (double)kGiB - spec.sizeGb) < 0.3;
        if (!sizeOk) {
            log(L"从国内源下载模型（约 " + SizeText(spec) + L"GB）…", Tag::None);
            auto onProgress = [&](uint64_t d, uint64_t t) {
                int pct = t ? (int)(d * 100 / t) : 0;
                progress(pct, Format(L"下载模型 %s / %s（%d%%）", HumanSize(d).c_str(),
                                     HumanSize(t).c_str(), pct));
            };
            DownloadPatient({ModelscopeUrl(spec)}, gguf, onProgress, stop, 20,
                            (uint64_t)(spec.sizeGb * (double)kGiB * 0.95), L"");
        }

        if (stop.load()) throw Interrupted{};
        progress(-1, L"正在注册模型…");
        Ollama::CreateFromGguf(exe, gguf, spec.name, log, stop);

        try {
            if (FileExists(gguf)) {
                fs::remove(gguf);
                log(L"已删除临时 GGUF 文件，释放空间", Tag::None);
            }
        } catch (...) {
        }
    }

    std::vector<std::wstring> names = Ollama::ListModels();
    if (!Contains(names, spec.name)) throw AppError(L"部署后未在模型列表中找到目标模型");
    progress(100, L"部署完成");
}

// ------------------------------------------------------------------ 自检

std::wstring SelftestJson() {
    Json root = Json::MakeObject();
    root["root"] = Json::MakeString(W2U8(Paths::Root().wstring()));
    root["models_dir"] = Json::MakeString(W2U8(Paths::Models().wstring()));
    root["ram_gb"] = Json::MakeNumber(TotalRamGB());
    root["gpu"] = Json::MakeString(W2U8(DetectGpu()));
    root["ollama_exe"] = Json::MakeString(W2U8(Ollama::FindExe()));
    root["api_alive"] = Json::MakeBool(Ollama::ApiAlive());
    root["recommend"] = Json::MakeString(W2U8(RecommendModel(TotalRamGB())));
    double freeGb = (double)DiskFreeBytes(Paths::Root()) / (double)kGiB;
    root["disk_free_gb"] = Json::MakeNumber(std::round(freeGb * 10.0) / 10.0);
    Json models = Json::MakeArray();
    for (const auto& m : ModelSpecs()) {
        Json item = Json::MakeObject();
        item["name"] = Json::MakeString(W2U8(m.name));
        item["size_gb"] = Json::MakeNumber(m.sizeGb);
        models.Push(item);
    }
    root["models"] = models;
    return U82W(root.Dump(true));
}

void RunSelftest() {
    std::wstring text = SelftestJson();
    FILE* f = _wfopen((Paths::Root() / L"selftest.txt").c_str(), L"wb");
    if (f) {
        std::string u8 = W2U8(text);
        fwrite(u8.data(), 1, u8.size(), f);
        fclose(f);
    }
    Out(text + L"\n");
}

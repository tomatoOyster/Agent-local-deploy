#include "ui_app.h"
#include "ui_helpers.h"
#include "ollama.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <thread>
#include <shellapi.h>

using namespace ui;

// ---------------- LayoutDeployPage ----------------
void App::LayoutDeployPage(int w, int h) {
    const int pad = S(18);

    int envH = S(92);
    SetWindowPos(envCard_, nullptr, 0, S(14), w, envH, SWP_NOZORDER);
    SetWindowPos(envTitle_, nullptr, pad, S(14), w - pad * 2, S(18), SWP_NOZORDER);
    int colW0 = (w - pad * 2) * 22 / 100;
    int colW1 = (w - pad * 2) * 50 / 100;
    int colW2 = (w - pad * 2) - colW0 - colW1;
    int colXs[3] = {pad, pad + colW0, pad + colW0 + colW1};
    int colWs[3] = {colW0 - S(10), colW1 - S(10), colW2 - S(10)};
    HWND caps[] = {capRam_, capGpu_, capOllama_};
    HWND vals[] = {valRam_, valGpu_, valOllama_};
    for (int i = 0; i < 3; ++i) {
        SetWindowPos(caps[i], nullptr, colXs[i], S(42), colWs[i], S(16), SWP_NOZORDER);
        SetWindowPos(vals[i], nullptr, colXs[i], S(62), colWs[i], S(20), SWP_NOZORDER);
    }

    int modelY = S(14) + envH + S(12);
    int modelH = S(114);
    SetWindowPos(modelCard_, nullptr, 0, modelY, w, modelH, SWP_NOZORDER);
    SetWindowPos(modelTitle_, nullptr, pad, S(14), w / 2, S(18), SWP_NOZORDER);
    SetWindowPos(modelNote_, nullptr, w - pad - S(260), S(14), S(260), S(18), SWP_NOZORDER);
    SetWindowPos(cmbModel_, nullptr, pad, S(40), S(210), S(200), SWP_NOZORDER);
    SetWindowPos(lblModelDesc_, nullptr, pad, S(78), w - pad * 2, S(28), SWP_NOZORDER);

    int btnY = modelY + modelH + S(14);
    int btnH = S(36);
    int bx = 0;
    int wDeploy = TextWidth(f10b_, L"一键部署") + S(36);
    SetWindowPos(btnDeploy_, nullptr, bx, btnY, wDeploy, btnH, SWP_NOZORDER);
    bx += wDeploy + S(8);
    int wStop = TextWidth(f10_, L"停止") + S(36);
    SetWindowPos(btnStop_, nullptr, bx, btnY, wStop, btnH, SWP_NOZORDER);
    bx += wStop + S(8);
    int wModels = TextWidth(f10_, L"打开模型目录") + S(36);
    SetWindowPos(btnOpenModels_, nullptr, bx, btnY, wModels, btnH, SWP_NOZORDER);
    bx += wModels + S(8);
    int wLog = TextWidth(f10_, L"查看日志") + S(36);
    SetWindowPos(btnOpenLog_, nullptr, bx, btnY, wLog, btnH, SWP_NOZORDER);
    bx += wLog + S(8);
    int wRefresh = TextWidth(f10_, L"刷新") + S(36);
    SetWindowPos(btnDeployRefresh_, nullptr, bx, btnY, wRefresh, btnH, SWP_NOZORDER);
    int chkW = TextWidth(f9_, L"模型走官方源") + S(30);
    SetWindowPos(chkOfficial_, nullptr, w - chkW - S(2), btnY + S(3), chkW, S(30),
                 SWP_NOZORDER);

    int progY = btnY + btnH + S(14);
    SetWindowPos(prog_, nullptr, 0, progY, w, S(7), SWP_NOZORDER);
    SetWindowPos(lblProgress_, nullptr, 0, progY + S(7) + S(7), w, S(15), SWP_NOZORDER);

    int logY = progY + S(7) + S(7) + S(15) + S(14);
    int logH = h - logY - S(2);
    if (logH < S(120)) logH = S(120);
    SetWindowPos(logCard_, nullptr, 0, logY, w, logH, SWP_NOZORDER);
    SetWindowPos(logTitle_, nullptr, pad, S(14), w / 2, S(18), SWP_NOZORDER);
    SetWindowPos(logNote_, nullptr, w - pad - S(160), S(14), S(160), S(18), SWP_NOZORDER);
    int hostY = S(42);
    int hostH = logH - hostY - S(14);
    SetWindowPos(logHost_, nullptr, S(14), hostY, w - S(28), hostH, SWP_NOZORDER);
    SetWindowPos(log_, nullptr, S(1), S(1), w - S(30), hostH - S(2), SWP_NOZORDER);
    SetRichPadding(log_, S(10), S(8), S(8), S(6));
}
// ---------------- LayoutChatPage ----------------
void App::LayoutChatPage(int w, int h) {
    int topH = S(56);
    int ox = sidebarOffset_;
    int cardW = w - ox;
    int sideW = S(270);
    int comboW = ox > 0 ? S(150) : S(200);
    SetWindowPos(chatTopCard_, nullptr, ox, S(14), cardW, topH, SWP_NOZORDER);
    int comboY = (topH - S(30)) / 2;
    SetWindowPos(lblChatCap_, nullptr, S(16), comboY + S(7), S(36), S(16), SWP_NOZORDER);
    SetWindowPos(cmbChatModel_, nullptr, S(56), comboY, comboW, S(200), SWP_NOZORDER);
    int bx = S(56) + comboW + S(10);
    int wRefresh = TextWidth(f10_, L"刷新") + S(36);
    SetWindowPos(btnRefresh_, nullptr, bx, comboY, wRefresh, S(30), SWP_NOZORDER);
    bx += wRefresh + S(8);
    int wNew = TextWidth(f10_, L"新对话") + S(36);
    SetWindowPos(btnNew_, nullptr, bx, comboY, wNew, S(30), SWP_NOZORDER);
    bx += wNew + S(8);
    int wHist = TextWidth(f10_, L"历史") + S(36);
    SetWindowPos(btnHistory_, nullptr, bx, comboY, wHist, S(30), SWP_NOZORDER);
    ShowWindow(btnHistory_, ox > 0 ? SW_HIDE : SW_SHOW);
    int wThink = TextWidth(f9_, L"显示思考过程") + S(30);
    SetWindowPos(chkThink_, nullptr, cardW - wThink - S(16), comboY, wThink, S(30),
                 SWP_NOZORDER);

    int inputH = S(130);
    int inputY = h - inputH;
    SetWindowPos(inputCard_, nullptr, ox, inputY, w - ox, inputH, SWP_NOZORDER);
    int innerX = S(14), innerY = S(12);
    int sendW = TextWidth(f10b_, L"发送") + S(36);
    int inputW = (w - ox) - innerX * 2 - sendW - S(10);
    SetWindowPos(inputHost_, nullptr, innerX, innerY, inputW, S(68), SWP_NOZORDER);
    SetWindowPos(input_, nullptr, S(1), S(1), inputW - S(2), S(66), SWP_NOZORDER);
    SetRichPadding(input_, S(12), S(10), S(12), S(8));
    SetWindowPos(btnSend_, nullptr, innerX + inputW + S(10), innerY, sendW, S(68), SWP_NOZORDER);
    SetWindowPos(lblHint_, nullptr, innerX, innerY + S(68) + S(9), (w - ox) - innerX * 2, S(15),
                 SWP_NOZORDER);

    int chatY = S(14) + topH + S(12);
    int chatH = inputY - S(12) - chatY;
    if (chatH < S(100)) chatH = S(100);
    SetWindowPos(chatCard_, nullptr, ox, chatY, w - ox, chatH, SWP_NOZORDER);
    SetWindowPos(chat_, nullptr, S(6), S(6), (w - ox) - S(12), chatH - S(12), SWP_NOZORDER);
    SetRichPadding(chat_, S(12), S(10), S(10), S(8));

    // 左侧历史侧边栏
    SetWindowPos(historyPanel_, nullptr, -sideW + ox, 0, sideW, h, SWP_NOZORDER);
    int pad = S(14);
    SetWindowPos(histTitle_, nullptr, pad, S(16), sideW - pad * 2 - S(34), S(24),
                 SWP_NOZORDER);
    SetWindowPos(btnHistClose_, nullptr, sideW - pad - S(28), S(12), S(28), S(28),
                 SWP_NOZORDER);
    int listY = S(52);
    int listH = h - listY - S(108);
    if (listH < S(80)) listH = S(80);
    SetWindowPos(histList_, nullptr, pad, listY, sideW - pad * 2, listH, SWP_NOZORDER);
    int by = h - S(72);
    int bw = (sideW - pad * 2 - S(16)) / 3;
    SetWindowPos(btnHistOpen_, nullptr, pad, by, bw, S(30), SWP_NOZORDER);
    SetWindowPos(btnHistDelete_, nullptr, pad + bw + S(8), by, bw, S(30), SWP_NOZORDER);
    SetWindowPos(btnHistClear_, nullptr, pad + (bw + S(8)) * 2, by, bw, S(30), SWP_NOZORDER);
    SetWindowPos(chkHistSave_, nullptr, pad, h - S(36), sideW - pad * 2, S(24),
                 SWP_NOZORDER);
}
// ---------------- ForceFullRepaint ----------------
void App::ForceFullRepaint() {
    if (!hwnd_) return;
    // 最大化/还原后，窗口尺寸、DPI 缓存和所有子控件都可能需要完整重画。
    RedrawWindow(hwnd_, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);

    HWND panels[] = {chatPage_, sidebar_, main_, header_, hTab_, pageDeploy_, pageChat_,
                     chatView_, input_};
    for (HWND panel : panels) {
        if (!panel) continue;
        InvalidateRect(panel, nullptr, TRUE);
        UpdateWindow(panel);
    }
    if (chatEmpty_) {
        InvalidateRect(main_, nullptr, TRUE);
        UpdateWindow(main_);
    }
    UpdateWindow(hwnd_);
}
// ---------------- DrawTab ----------------
void App::DrawTab(DRAWITEMSTRUCT* dis) {
    bool selected = (dis->itemState & ODS_SELECTED) != 0;
    Fill(dis->hDC, dis->rcItem, selected ? kCard : kTabBg);
    wchar_t buf[64] = {};
    TCITEMW item{};
    item.mask = TCIF_TEXT;
    item.pszText = buf;
    item.cchTextMax = 64;
    TabCtrl_GetItem(hTab_, (int)dis->itemID, &item);
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, selected ? kAccent : kTabFg);
    SelectObject(dis->hDC, f10_);
    DrawTextW(dis->hDC, buf, -1, &dis->rcItem,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
// ---------------- DrawItem ----------------
void App::DrawItem(DRAWITEMSTRUCT* dis) {
    if (dis->CtlType == ODT_TAB && dis->CtlID == ID_TAB) {
        DrawTab(dis);
        return;
    }
    auto it = buttons_.find(dis->hwndItem);
    if (it == buttons_.end() || dis->CtlType != ODT_BUTTON) return;
    ButtonInfo info = it->second;
    HDC dc = dis->hDC;
    RECT rc = dis->rcItem;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    wchar_t text[256] = {};
    GetWindowTextW(dis->hwndItem, text, 256);

    if (info.kind == 2) {
        Fill(dc, rc, info.parentBg);
        int box = S(15);
        RECT br{rc.left, rc.top + (rc.bottom - rc.top - box) / 2, rc.left + box,
                rc.top + (rc.bottom - rc.top - box) / 2 + box};
        bool checked = checked_[dis->hwndItem];
        HPEN pen = CreatePen(PS_SOLID, 1, checked ? kAccent : kCheckBorder);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        if (checked) {
            HGDIOBJ oldBrush = SelectObject(dc, Brush(kAccent));
            Rectangle(dc, br.left, br.top, br.right, br.bottom);
            SelectObject(dc, oldBrush);
            HPEN check = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
            SelectObject(dc, check);
            MoveToEx(dc, br.left + S(4), br.top + S(8), nullptr);
            LineTo(dc, br.left + S(7), br.top + S(11));
            LineTo(dc, br.left + S(11), br.top + S(4));
            DeleteObject(check);
        } else {
            HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, br.left, br.top, br.right, br.bottom);
            SelectObject(dc, oldBrush);
        }
        SelectObject(dc, oldPen);
        DeleteObject(pen);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, kMuted);
        SelectObject(dc, f9_);
        RECT tr = rc;
        tr.left = br.right + S(7);
        DrawTextW(dc, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        return;
    }

    COLORREF bg = info.kind == 1 ? (pressed ? kAccentD : kAccent)
                                 : (pressed ? RGB(0xe1, 0xe6, 0xee) : RGB(0xed, 0xf0, 0xf5));
    Fill(dc, rc, bg);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, info.kind == 1 ? RGB(255, 255, 255)
                                    : (disabled ? RGB(0xae, 0xb5, 0xc0) : kBody));
    SelectObject(dc, info.kind == 1 ? f10b_ : f10_);
    DrawTextW(dc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
// ---------------- OnModelChange ----------------
void App::OnModelChange() {
    model_ = ComboText(cmbModel_);
    UpdateModelDesc();
    if (!model_.empty()) SelectComboByText(cmbChatModel_, model_);
    SaveCfg();
}
// ---------------- StartDeploy ----------------
void App::StartDeploy() {
    if (deploying_) return;
    const ModelSpec* spec = SpecOf(model_);
    if (!spec) {
        Log(L"请先选择模型", Tag::Warn);
        return;
    }

    deployStop_ = false;
    deploying_ = true;
    SetWindowTextW(btnDeploy_, L"部署中…");
    InvalidateRect(btnDeploy_, nullptr, TRUE);
    EnableWindow(btnDeploy_, FALSE);
    EnableWindow(btnStop_, TRUE);
    InvalidateRect(btnStop_, nullptr, TRUE);
    SetProgress(0, L"准备中…");
    Log(std::wstring(46, L'='), Tag::None);
    Log(L"开始部署：" + spec->name, Tag::None);

    ModelSpec copy = *spec;
    std::thread([this, copy] { DeployWorker(copy, official_); }).detach();
}
// ---------------- StopDeploy ----------------
void App::StopDeploy() {
    deployStop_ = true;
    Log(L"已请求停止，正在中断…", Tag::Warn);
}
// ---------------- DeployWorker ----------------
void App::DeployWorker(ModelSpec spec, bool official) {
    bool ok = false;
    try {
        DeployPipeline(
            spec, [this](const std::wstring& m, Tag t) { Log(m, t); }, deployStop_,
            [this](int p, const std::wstring& t) { SetProgress(p, t); }, official);
        Log(Format(L"部署完成，可以切到“对话”页使用 %s", spec.name.c_str()), Tag::Ok);
        RefreshModels(false);
        Post([this] { SelectTab(1); });
        ok = true;
    } catch (Interrupted&) {
        Log(L"任务已停止", Tag::Warn);
        SetProgress(0, L"已停止");
    } catch (AppError& e) {
        Log(L"部署失败：" + e.msg, Tag::Err);
        SetProgress(0, L"部署失败，详见日志");
    } catch (std::exception& e) {
        Log(L"部署失败：" + U82W(e.what()), Tag::Err);
        SetProgress(0, L"部署失败，详见日志");
    }
    Post([this, ok] { FinishDeploy(ok); });
}
// ---------------- FinishDeploy ----------------
void App::FinishDeploy(bool ok) {
    deploying_ = false;
    EnableWindow(btnDeploy_, TRUE);
    SetWindowTextW(btnDeploy_, L"一键部署");
    InvalidateRect(btnDeploy_, nullptr, TRUE);
    EnableWindow(btnStop_, FALSE);
    InvalidateRect(btnStop_, nullptr, TRUE);
    if (ok) {
        SetWindowTextW(
            lblStatus_,
            Format(L"服务已就绪 · 模型：%s · 目录：%s", model_.c_str(),
                   Paths::Models().wstring().c_str())
                .c_str());
    }
}
// ---------------- OpenModelsDir ----------------
void App::OpenModelsDir() {
    try {
        EnsureDir(Paths::Models());
        ShellExecuteW(nullptr, L"open", Paths::Models().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } catch (...) {
        Log(L"打开目录失败", Tag::Err);
    }
}
// ---------------- OpenLogFile ----------------
void App::OpenLogFile() {
    if (!FileExists(Paths::LogFile())) {
        FILE* f = _wfopen(Paths::LogFile().c_str(), L"wb");
        if (f) {
            std::string text = W2U8(L"暂无日志\n");
            fwrite(text.data(), 1, text.size(), f);
            fclose(f);
        }
    }
    ShellExecuteW(nullptr, L"open", Paths::LogFile().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
// ---------------- RefreshModels ----------------
void App::RefreshModels(bool async) {
    if (async) {
        std::thread([this] { RefreshModels(false); }).detach();
        return;
    }
    if (!Ollama::ApiAlive()) return;
    std::vector<Ollama::ModelInfo> infos = Ollama::ListModelInfos();
    if (infos.empty()) return;

    Post([this, infos] {
        std::wstring current = ComboText(cmbChatModel_);
        chatModels_.clear();
        for (const auto& m : infos) chatModels_.push_back(m.name);
        SendMessageW(cmbChatModel_, CB_RESETCONTENT, 0, 0);
        for (const auto& m : infos)
            SendMessageW(cmbChatModel_, CB_ADDSTRING, 0, (LPARAM)m.name.c_str());

        int sel = -1;
        for (size_t i = 0; i < infos.size(); ++i) {
            if (infos[i].name == current) {
                sel = (int)i;
                break;
            }
        }
        if (sel < 0) {
            for (size_t i = 0; i < infos.size(); ++i) {
                if (infos[i].name == model_) {
                    sel = (int)i;
                    break;
                }
            }
        }
        if (sel < 0) {
            uint64_t best = UINT64_MAX;
            for (size_t i = 0; i < infos.size(); ++i) {
                std::wstring lower = infos[i].name;
                std::transform(lower.begin(), lower.end(), lower.begin(),
                               [](wchar_t c) { return (wchar_t)::towlower(c); });
                if (lower.find(L"deepseek") != std::wstring::npos && infos[i].size < best) {
                    best = infos[i].size;
                    sel = (int)i;
                }
            }
            if (sel < 0) {
                best = UINT64_MAX;
                for (size_t i = 0; i < infos.size(); ++i) {
                    if (infos[i].size < best) {
                        best = infos[i].size;
                        sel = (int)i;
                    }
                }
            }
        }
        if (sel < 0) sel = 0;
        SendMessageW(cmbChatModel_, CB_SETCURSEL, (WPARAM)sel, 0);
        InvalidateRect(cmbChatModel_, nullptr, TRUE);

        std::vector<std::wstring> names;
        for (const auto& m : infos) names.push_back(m.name);
        Log(L"已安装模型：" + Join(names, L", "), Tag::None);
    });
}
// ---------------- OnEnvCheck ----------------
void App::OnEnvCheck() {
    std::thread([this] {
        double ram = TotalRamGB();
        std::wstring gpu = DetectGpu();
        std::wstring exe = Ollama::FindExe();
        bool alive = Ollama::ApiAlive();

        Post([this, ram, gpu, exe, alive] {
            SetWindowTextW(valRam_, Format(L"%.1f GB", ram).c_str());
            SetWindowTextW(valGpu_, gpu.c_str());
            std::wstring state = alive ? L"已就绪（服务运行中）"
                                       : (exe.empty() ? L"未安装（点“一键部署”自动安装）"
                                                      : L"已安装，服务未启动");
            SetWindowTextW(valOllama_, state.c_str());
            if (model_.empty()) {
                SelectComboByText(cmbModel_, RecommendModel(ram));
                OnModelChange();
            }
            Log(Format(L"环境检测：内存 %.1f GB，显卡 %s", ram, gpu.c_str()), Tag::None);
        });
        RefreshModels(false);
    }).detach();
}


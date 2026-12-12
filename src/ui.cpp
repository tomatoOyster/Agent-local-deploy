// ui.cpp - Win32 界面（对应新版 Python 卡片式 UI）
#include "ui.h"

#include "agent.h"
#include "ui_helpers.h"
#include "ui_theme.h"
#include "config.h"
#include "deploy.h"
#include "history.h"
#include "ollama.h"

#include <commctrl.h>
#include <richedit.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

using namespace ui;

namespace {

LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* style = reinterpret_cast<PanelStyle*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (m) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            GetClientRect(h, &rc);
            Fill(dc, rc, style ? style->bg : kCard);
            if (style && style->border) {
                HPEN pen = CreatePen(PS_SOLID, 1, kBorder);
                HGDIOBJ oldPen = SelectObject(dc, pen);
                HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
                Rectangle(dc, rc.left, rc.top, rc.right, rc.bottom);
                SelectObject(dc, oldBrush);
                SelectObject(dc, oldPen);
                DeleteObject(pen);
            }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            if (style) {
                SetWindowLongPtrW(h, GWLP_USERDATA, 0);
                delete style;
            }
            break;
        case WM_COMMAND:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_DRAWITEM:
            return SendMessageW(GetAncestor(h, GA_ROOT), m, w, l);
        default:
            break;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK ProgressProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* st = reinterpret_cast<ProgressState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (m) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            GetClientRect(h, &rc);
            Fill(dc, rc, kTrough);
            if (st) {
                if (st->marquee) {
                    int wpx = rc.right - rc.left;
                    int seg = std::max(30, wpx / 4);
                    int x = (int)((long long)(wpx + seg) * st->phase / 100) - seg;
                    RECT f{std::max(0L, (long)x), 0, std::min((long)wpx, (long)(x + seg)),
                           rc.bottom};
                    if (f.right > f.left) Fill(dc, f, kAccent);
                } else if (st->pct > 0) {
                    RECT f{0, 0, (rc.right - rc.left) * std::min(100, st->pct) / 100, rc.bottom};
                    Fill(dc, f, kAccent);
                }
            }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_TIMER:
            if (st && st->marquee) {
                st->phase = (st->phase + 4) % 100;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case kProgressSet:
            if (st) {
                st->pct = (int)w;
                st->marquee = false;
                KillTimer(h, 1);
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case kProgressMarquee:
            if (st) {
                st->marquee = (w != 0);
                if (st->marquee) {
                    SetTimer(h, 1, 30, nullptr);
                } else {
                    KillTimer(h, 1);
                }
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_NCDESTROY:
            if (st) {
                SetWindowLongPtrW(h, GWLP_USERDATA, 0);
                delete st;
            }
            break;
        default:
            break;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK PromptProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* st = reinterpret_cast<PromptState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    if (!st) return DefWindowProcW(h, m, w, l);
    if (m == WM_CREATE) {
        RECT rc{};
        GetClientRect(h, &rc);
        st->edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 20, 20,
                                   rc.right - 40, 30, h, (HMENU)100, nullptr, nullptr);
        SendMessageW(st->edit, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
        CreateWindowExW(0, L"BUTTON", L"确定",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, rc.right - 190,
                        rc.bottom - 48, 80, 30, h, (HMENU)IDOK, nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"取消",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, rc.right - 100,
                        rc.bottom - 48, 80, 30, h, (HMENU)IDCANCEL, nullptr, nullptr);
        return 0;
    }
    if (m == WM_COMMAND) {
        int id = LOWORD(w);
        if (id == IDOK) {            int len = GetWindowTextLengthW(st->edit);
            std::wstring text((size_t)len + 1, L'\0');
            GetWindowTextW(st->edit, text.data(), len + 1);
            text.resize((size_t)len);
            if (st->out) *st->out = text;
            if (st->ok) *st->ok = true;
            DestroyWindow(h);
        } else if (id == IDCANCEL) {
            DestroyWindow(h);
        }
        return 0;
    }
    if (m == WM_CLOSE) {
        DestroyWindow(h);
        return 0;
    }
    if (m == WM_KEYDOWN && w == VK_RETURN) {
        SendMessageW(h, WM_COMMAND, IDOK, 0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

class App {
public:
    explicit App(HINSTANCE inst) : hInst_(inst) {}
    ~App() {
        if (logoSide_) DeleteObject(logoSide_);
        if (logoMain_) DeleteObject(logoMain_);
        if (copyIcon_) DeleteObject(copyIcon_);
        if (folderBlue_) DeleteObject(folderBlue_);
        if (folderGray_) DeleteObject(folderGray_);
        if (folderTriangle_) DeleteObject(folderTriangle_);
        if (folderTriangleRight_) DeleteObject(folderTriangleRight_);
        if (iconSearch_) DeleteObject(iconSearch_);
        if (iconView_) DeleteObject(iconView_);
        if (iconAdd_) DeleteObject(iconAdd_);
        if (iconSearchHover_) DeleteObject(iconSearchHover_);
        if (iconViewHover_) DeleteObject(iconViewHover_);
        if (iconAddHover_) DeleteObject(iconAddHover_);
        if (eggImage_) DeleteObject(eggImage_);
        if (copyTip_) DestroyWindow(copyTip_);
    }

    bool Create();
    int Run();

private:
    static LRESULT CALLBACK WndProcStatic(HWND h, UINT m, WPARAM w, LPARAM l);
    LRESULT WndProc(HWND h, UINT m, WPARAM w, LPARAM l);
    static LRESULT CALLBACK InputSubclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id,
                                          DWORD_PTR ref);

    int S(int v) const { return MulDiv(v, dpi_, 96); }
    int Twips(int px) const { return MulDiv(px, 1440, dpi_); }

    void BuildUi();
    void Layout();
    void LayoutDeployPage(int w, int h);
    void LayoutChatPage(int w, int h);
    HFONT MakeFont(int pt, bool bold, const wchar_t* face);
    HWND MakePanel(HWND parent, COLORREF bg, bool border, int id = 0);
    HWND MakeLabel(HWND parent, const wchar_t* text, HFONT font, COLORREF color, COLORREF bg,
                   DWORD style = SS_LEFT);
    HWND MakeButton(HWND parent, const wchar_t* text, bool primary, int id, COLORREF parentBg);
    HWND MakeCheckbox(HWND parent, const wchar_t* text, int id, COLORREF parentBg);
    HWND MakeCombo(HWND parent, int id);
    HWND MakeTextArea(HWND parent, const wchar_t* text, bool readOnly, COLORREF bg, int pt,
                      const wchar_t* face, COLORREF fg);
    void SetRichPadding(HWND h, int l, int t, int r, int b);
    void InitRich(HWND h, int pt, const wchar_t* face, COLORREF fg);
    bool EnsureRichLoaded();
    int TextWidth(HFONT font, const std::wstring& text);
    int LineHeight(HFONT font);

    void Post(std::function<void()> task);
    void Log(const std::wstring& msg, Tag tag = Tag::None);
    void SetProgress(int pct, const std::wstring& text);
    void SetStatus(const std::wstring& text);
    void ApplyRich(HWND h, const std::wstring& text, const CharFmt& cf, bool hasPara,
                   const ParaFmt& pf);

    void StartDeploy();
    void StopDeploy();
    void DeployWorker(ModelSpec spec, bool official);
    void FinishDeploy(bool ok);
    void OpenModelsDir();
    void OpenLogFile();
    void OnModelChange();
    void UpdateModelDesc();
    void SelectComboByText(HWND combo, const std::wstring& text);
    std::wstring ComboText(HWND combo) const;
    void SaveCfg();

    void RefreshModels(bool async);
    void OnSend();
    void ChatWorker(std::wstring model, std::vector<std::pair<std::string, std::string>> msgs,
                    bool showThink);
    void ChatFinish(std::wstring reply, std::wstring err, bool aborted, double tps, int tokens,
                    std::wstring think);
    void ToggleHistorySidebar(bool open);
    void AnimateSidebar();
    void RefreshHistorySidebar();
    void BuildChatUi();
    void LayoutChatFull(int w, int h);
    void LayoutChatItems();
    void ScrollChatToBottom();
    void ScrollChat(int delta);
    void PaintChatView(HDC dc, const RECT& rc);
    void OnChatViewClick(int x, int y);
    void OnChatViewMouseMove(int x, int y);
    void CheckCopyHover();
    void SetCopyHoverTarget(int hit);
    void UpdateCopyTip(int index);
    void HideCopyTip();
    void CopyToClipboard(const std::wstring& text);
    std::wstring ClockText(int64_t ts) const;
    int MeasureRichHeight(HWND rich, int width, bool code = false);
    void CreateAiRich(ChatViewItem& item);
    void ClearChatItems();
    static LRESULT CALLBACK ChatViewProc(HWND h, UINT m, WPARAM w, LPARAM l);
    static LRESULT CALLBACK ChatRichSubclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id,
                                             DWORD_PTR ref);
    static LRESULT CALLBACK CopyTipProc(HWND h, UINT m, WPARAM w, LPARAM l);
    void ForceFullRepaint();
    void LoadWorkspaces(const Config& cfg);
    void AddWorkspace();
    void RemoveWorkspace(size_t index);
    bool PickFolder(std::wstring& out);
    HistoryStore* CurrentStore();
    void RenameConversation(size_t wsIndex, const std::wstring& id);
    void DeleteConversation(size_t wsIndex, const std::wstring& id);
    void OnSidebarRightClick(int x, int y);
    void PromptText(const std::wstring& title, const std::wstring& initial, std::wstring& out,
                    bool& ok);
    void PaintSidebar(HDC dc, const RECT& rc);
    void PaintChatMain(HDC dc, const RECT& rc);
    void OnSidebarClick(int x, int y);
    void OnSidebarMouseMove(int x, int y);
    void EnsureWsAnim();
    void OpenSearch();
    void CloseSearch();
    void LayoutSearchEdit();
    void OnSearchChanged();
    bool SessionMatches(const HistorySession& s) const;
    std::vector<HistorySession*> OrderedForWorkspace(size_t wi);
    void BeginSessionDrag(int x, int y);
    void UpdateSessionDrag(int x, int y);
    void EndSessionDrag(bool cancel);
    void UpdateSidebarTip(int icon);
    void HideSidebarTip();
    static LRESULT CALLBACK SearchSubclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id,
                                           DWORD_PTR ref);
    void OnChatMainClick(int x, int y);
    void RegisterBigLogoClick();
    void ActivateEasterEgg();
    void PaintEasterEgg(HDC dc, const RECT& rc);
    void ShowWorkspaceMenu(HWND owner, RECT anchor);
    void ShowModeMenu(HWND owner, RECT anchor);
    void ShowPermMenu(HWND owner, RECT anchor);
    void AgentWorker(std::wstring model, std::vector<std::pair<std::string, std::string>> msgs,
                     std::wstring workspace, std::wstring permission);
    void AgentStatus(const std::wstring& text);
    void ShowModelMenu(HWND owner, RECT anchor);
    void UpdateChatEmpty();
    void ScrollSidebar(int delta);
    void SetChatModel(const std::wstring& name);
    std::wstring RelTime(int64_t ts) const;
    HBITMAP LoadLogo(int width, int height);
    static LRESULT CALLBACK SidebarProc(HWND h, UINT m, WPARAM w, LPARAM l);
    static LRESULT CALLBACK ChatMainProc(HWND h, UINT m, WPARAM w, LPARAM l);
    void LoadSession(const std::wstring& id);
    void RenderHistorySession(const HistorySession& s);
    void RenderMarkdown(const std::wstring& text);
    void RenderCodeLine(HWND target, const std::wstring& line, const std::wstring& lang,
                        bool& blockComment, bool fullLine);
    void BuildAiSegments(ChatViewItem& item, const std::wstring& content,
                         const std::wstring& think, bool aborted);
    HWND CreateMessageRich(COLORREF bg);
    void RenderMathBlock(const std::wstring& tex);
    void RenderInline(const std::wstring& text, const CharFmt& base, const ParaFmt& pf,
                      bool hasPara);
    void ChatUser(const std::wstring& text);
    void ChatRole(const std::wstring& model);
    void ChatBot(const std::wstring& chunk, bool first);
    void ChatThink(const std::wstring& chunk, bool first);
    void ChatError(const std::wstring& text);
    void NewChat();
    void SelectTab(int index);
    void DrawItem(DRAWITEMSTRUCT* dis);
    void DrawTab(DRAWITEMSTRUCT* dis);

    void OnEnvCheck();
    void OnClose();
    void OnCommand(int id, int code);

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    bool built_ = false;
    int dpi_ = 96;

    HWND hTab_ = nullptr, pageDeploy_ = nullptr, pageChat_ = nullptr;
    HWND header_ = nullptr, accentBar_ = nullptr, divider_ = nullptr;
    HWND lblTitle_ = nullptr, lblSub_ = nullptr, lblBadge_ = nullptr, lblStatus_ = nullptr;

    HWND envCard_ = nullptr, envTitle_ = nullptr;
    HWND capRam_ = nullptr, capGpu_ = nullptr, capOllama_ = nullptr;
    HWND valRam_ = nullptr, valGpu_ = nullptr, valOllama_ = nullptr;
    HWND modelCard_ = nullptr, modelTitle_ = nullptr, modelNote_ = nullptr;
    HWND cmbModel_ = nullptr, lblModelDesc_ = nullptr;
    HWND btnDeploy_ = nullptr, btnStop_ = nullptr, btnOpenModels_ = nullptr, btnOpenLog_ = nullptr,
         btnDeployRefresh_ = nullptr;
    HWND chkOfficial_ = nullptr;
    HWND prog_ = nullptr, lblProgress_ = nullptr;
    HWND logCard_ = nullptr, logTitle_ = nullptr, logNote_ = nullptr, logHost_ = nullptr,
         log_ = nullptr;

    HWND chatTopCard_ = nullptr, lblChatCap_ = nullptr, cmbChatModel_ = nullptr,
         btnRefresh_ = nullptr, btnNew_ = nullptr, btnHistory_ = nullptr, chkThink_ = nullptr;
    HWND historyPanel_ = nullptr, histTitle_ = nullptr, btnHistClose_ = nullptr,
         histList_ = nullptr, btnHistOpen_ = nullptr, btnHistDelete_ = nullptr,
         btnHistClear_ = nullptr, chkHistSave_ = nullptr;
    std::vector<std::wstring> histIds_;
    int sidebarOffset_ = 0;
    int sidebarTarget_ = 0;
    int sidebarStartOffset_ = 0;
    ULONGLONG sidebarStartTick_ = 0;
    bool sidebarOpen_ = false;
    HWND inputCard_ = nullptr, inputHost_ = nullptr, input_ = nullptr, btnSend_ = nullptr,
         lblHint_ = nullptr;
    HWND chatCard_ = nullptr, chat_ = nullptr;

    // 新版全屏对话界面
    HWND chatPage_ = nullptr, sidebar_ = nullptr, main_ = nullptr;
    HWND chatView_ = nullptr;
    std::vector<ChatViewItem> chatItems_;
    int chatScroll_ = 0;
    int chatContentH_ = 0;
    bool chatMode_ = false;
    bool chatEmpty_ = true;
    bool inputPlaceholder_ = true;
    bool lastMaximized_ = false;
    std::vector<Workspace> workspaces_;
    std::vector<std::wstring> chatModels_;
    std::wstring currentWorkspacePath_;
    int currentWsIndex_ = -1;
    bool missingWorkspace_ = false;
    int sidebarScroll_ = 0;
    int sidebarMaxScroll_ = 0;
    std::wstring mode_ = L"标准模式";
    std::wstring permission_ = L"仅查看";
    RECT inputRect_{};
    RECT sbNew_{}, sbAutomation_{}, sbAdd_{}, sbSearch_{}, sbSort_{}, sbDeploy_{}, sbLogo_{};
    RECT cmWorkspace_{}, cmMode_{}, cmPerm_{}, cmModel_{}, cmSend_{}, cmHelp_{}, cmPanel_{};
    struct SidebarWsHit {
        RECT rc;
        std::wstring name;
        size_t index = 0;
    };
    struct SidebarSessHit {
        RECT rc;
        std::wstring id;
        size_t wsIndex = 0;
    };
    std::vector<SidebarWsHit> sbWs_;
    std::vector<SidebarSessHit> sbSess_;
    HBITMAP logoSide_ = nullptr;
    HBITMAP logoMain_ = nullptr;
    HBITMAP copyIcon_ = nullptr;
    HBITMAP folderBlue_ = nullptr;
    HBITMAP folderGray_ = nullptr;
    HBITMAP folderTriangle_ = nullptr;
    HBITMAP folderTriangleRight_ = nullptr;
    HBITMAP iconSearch_ = nullptr;
    HBITMAP iconView_ = nullptr;
    HBITMAP iconAdd_ = nullptr;
    HBITMAP iconSearchHover_ = nullptr;
    HBITMAP iconViewHover_ = nullptr;
    HBITMAP iconAddHover_ = nullptr;
    HBITMAP eggImage_ = nullptr;
    bool easterEgg_ = false;
    int eggClicks_ = 0;
    ULONGLONG eggLast_ = 0;
    RECT mainLogoHit_{};
    HWND copyTip_ = nullptr;
    int hoverCopyIndex_ = -1;
    float hoverCopyT_ = 0.0f;
    bool chatMouseTracking_ = false;
    int hoverWsIndex_ = -1;
    int hoverSessIndex_ = -1;
    int hoverSideIcon_ = -1;
    float sidebarHoverT_ = 0.0f;
    bool sidebarTracking_ = false;
    std::vector<bool> wsCollapsed_;
    std::vector<float> wsAnim_;
    bool searchOpen_ = false;
    float searchAnim_ = 0.0f;
    std::wstring searchQuery_;
    HWND searchEdit_ = nullptr;
    RECT sbSearchClose_{};
    RECT sbSearchInput_{};
    bool viewMenuOpen_ = false;
    int hoverMenu_ = -1;
    float menuHoverT_ = 0.0f;
    int groupMode_ = 0;  // 0 工作区, 1 工作区树, 2 单列表
    int sortMode_ = 1;   // 0 手动, 1 最近更新
    RECT mvWs_{}, mvTree_{}, mvFlat_{}, mvManual_{}, mvRecent_{}, mvRect_{};
    std::vector<std::vector<std::wstring>> wsManualOrder_;
    bool dragPending_ = false;
    bool dragging_ = false;
    int dragWs_ = -1;
    std::wstring dragId_;
    POINT dragStart_{};
    std::wstring tipText_ = L"复制";

    HFONT f16b_ = nullptr, f18b_ = nullptr, f11b_ = nullptr, f10_ = nullptr, f10b_ = nullptr, f9_ = nullptr,
          f9b_ = nullptr, fMono_ = nullptr;
    std::map<HWND, COLORREF> labelColors_;
    std::map<HWND, HBRUSH> labelBrushes_;
    std::map<HWND, bool> rich_;
    std::map<HWND, ButtonInfo> buttons_;
    std::map<HWND, bool> checked_;
    std::wstring richClass_;
    HMODULE richLib_ = nullptr;

    std::wstring model_;
    bool showThinking_ = false;
    bool saveHistory_ = true;
    bool official_ = false;
    bool generating_ = false, deploying_ = false;
    std::wstring chatModelNow_;
    int chatAnswerStart_ = 0;
    HistoryStore history_;
    std::wstring currentSessionId_;
    std::atomic<bool> deployStop_{false}, chatStop_{false};
    std::vector<std::pair<std::string, std::string>> messages_;

    std::deque<std::function<void()>> tasks_;
    std::mutex tasksMu_;
};


// ------------------------------------------------------------------ 基础创建

bool App::EnsureRichLoaded() {
    if (!richClass_.empty()) return true;
    richLib_ = LoadLibraryW(L"Msftedit.dll");
    if (richLib_) {
        richClass_ = L"RICHEDIT50W";
        return true;
    }
    richLib_ = LoadLibraryW(L"Riched20.dll");
    if (richLib_) {
        richClass_ = L"RichEdit20W";
        return true;
    }
    return false;
}

HFONT App::MakeFont(int pt, bool bold, const wchar_t* face) {
    return CreateFontW(-MulDiv(pt, dpi_, 72), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE,
                       FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

HWND App::MakePanel(HWND parent, COLORREF bg, bool border, int id) {
    auto* style = new PanelStyle{bg, border};
    HWND h = CreateWindowExW(0, kPanelClass, L"",
                             WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0,
                             0, parent, (HMENU)(INT_PTR)id, hInst_, style);
    if (!h) delete style;
    return h;
}

HWND App::MakeLabel(HWND parent, const wchar_t* text, HFONT font, COLORREF color, COLORREF bg,
                    DWORD style) {
    HWND h = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0,
                             parent, nullptr, hInst_, nullptr);
    SendMessageW(h, WM_SETFONT, (WPARAM)font, TRUE);
    labelColors_[h] = color;
    labelBrushes_[h] = Brush(bg);
    return h;
}

HWND App::MakeButton(HWND parent, const wchar_t* text, bool primary, int id, COLORREF parentBg) {
    HWND h = CreateWindowExW(0, L"BUTTON", text,
                             WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0, 0, 0, 0, parent,
                             (HMENU)(INT_PTR)id, hInst_, nullptr);
    buttons_[h] = ButtonInfo{primary ? 1 : 0, parentBg};
    return h;
}

HWND App::MakeCheckbox(HWND parent, const wchar_t* text, int id, COLORREF parentBg) {
    HWND h = CreateWindowExW(0, L"BUTTON", text,
                             WS_CHILD | WS_VISIBLE | BS_OWNERDRAW |
                                 BS_NOTIFY | WS_TABSTOP,
                             0, 0, 0, 0, parent, (HMENU)(INT_PTR)id, hInst_, nullptr);
    buttons_[h] = ButtonInfo{2, parentBg};
    checked_[h] = false;
    return h;
}

HWND App::MakeCombo(HWND parent, int id) {
    HWND h = CreateWindowExW(0, L"COMBOBOX", nullptr,
                             WS_CHILD | WS_VISIBLE | WS_VSCROLL | CBS_DROPDOWNLIST | WS_TABSTOP, 0,
                             0, 0, 0, parent, (HMENU)(INT_PTR)id, hInst_, nullptr);
    SendMessageW(h, WM_SETFONT, (WPARAM)f10_, TRUE);
    return h;
}

void App::InitRich(HWND h, int pt, const wchar_t* face, COLORREF fg) {
    if (!rich_[h]) return;
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BACKCOLOR;
    cf.dwEffects = CFE_AUTOBACKCOLOR;
    wcsncpy_s(cf.szFaceName, face, _TRUNCATE);
    cf.yHeight = pt * 20;
    cf.crTextColor = fg;
    SendMessageW(h, EM_SETCHARFORMAT, SCF_ALL | SCF_DEFAULT, (LPARAM)&cf);
}

HWND App::MakeTextArea(HWND parent, const wchar_t* text, bool readOnly, COLORREF bg, int pt,
                       const wchar_t* face, COLORREF fg) {
    HWND h = nullptr;
    bool rich = false;
    if (EnsureRichLoaded()) {
        h = CreateWindowExW(0, richClass_.c_str(), text,
                            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                                ES_NOHIDESEL,
                            0, 0, 0, 0, parent, nullptr, hInst_, nullptr);
        rich = (h != nullptr);
    }
    if (!h) {
        h = CreateWindowExW(0, L"EDIT", text,
                            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                                ES_NOHIDESEL,
                            0, 0, 0, 0, parent, nullptr, hInst_, nullptr);
    }
    rich_[h] = rich;
    SendMessageW(h, WM_SETFONT, (WPARAM)(pt >= 10 ? f10_ : f9_), TRUE);
    if (rich) {
        SendMessageW(h, EM_SETBKGNDCOLOR, 0, (LPARAM)bg);
        SendMessageW(h, EM_SETUNDOLIMIT, 0, 0);
        InitRich(h, pt, face, fg);
    }
    return h;
}

void App::SetRichPadding(HWND h, int l, int t, int r, int b) {
    RECT rc;
    GetClientRect(h, &rc);
    rc.left += l;
    rc.top += t;
    rc.right -= r;
    rc.bottom -= b;
    SendMessageW(h, EM_SETRECT, 0, (LPARAM)&rc);
}

int App::TextWidth(HFONT font, const std::wstring& text) {
    HDC dc = GetDC(hwnd_);
    HGDIOBJ old = SelectObject(dc, font);
    SIZE sz{};
    GetTextExtentPoint32W(dc, text.c_str(), (int)text.size(), &sz);
    SelectObject(dc, old);
    ReleaseDC(hwnd_, dc);
    return sz.cx;
}

int App::LineHeight(HFONT font) {
    HDC dc = GetDC(hwnd_);
    HGDIOBJ old = SelectObject(dc, font);
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(hwnd_, dc);
    return tm.tmHeight;
}

// ------------------------------------------------------------------ 构建 UI

void App::BuildUi() {
    dpi_ = GetDpiForWindow(hwnd_);
    if (dpi_ == 0) dpi_ = 96;

    // 类和样式
    WNDCLASSEXW pc{};
    pc.cbSize = sizeof(pc);
    pc.lpfnWndProc = PanelProc;
    pc.hInstance = hInst_;
    pc.hbrBackground = nullptr;
    pc.lpszClassName = kPanelClass;
    RegisterClassExW(&pc);

    pc.lpfnWndProc = ProgressProc;
    pc.lpszClassName = kProgressClass;
    RegisterClassExW(&pc);

    f16b_ = MakeFont(16, true, kFontFace);
    f18b_ = MakeFont(18, true, kFontFace);
    f11b_ = MakeFont(11, true, kFontFace);
    f10_ = MakeFont(10, false, kFontFace);
    f10b_ = MakeFont(10, true, kFontFace);
    f9_ = MakeFont(9, false, kFontFace);
    f9b_ = MakeFont(9, true, kFontFace);
    fMono_ = MakeFont(9, false, L"Consolas");

    // ---------------- 顶部标题栏
    header_ = MakePanel(hwnd_, kCard, false);
    accentBar_ = MakePanel(header_, kAccent, false);
    lblTitle_ = MakeLabel(header_, kAppTitle, f16b_, kText, kCard);
    lblSub_ = MakeLabel(header_, L"自动装环境 · 模型存本地 · 对话不出本机", f9_, kMuted, kCard);
    lblBadge_ = MakeLabel(header_, L"本地运行", f9_, kAccent, kBadgeBg, SS_CENTER);
    divider_ = MakePanel(hwnd_, kBorder, false);

    lblStatus_ = MakeLabel(hwnd_, L"", f9_, kMuted, kBg);

    // ---------------- 标签页
    hTab_ = CreateWindowExW(0, WC_TABCONTROLW, nullptr,
                            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN |
                                TCS_TABS | TCS_OWNERDRAWFIXED | TCS_FIXEDWIDTH |
                                TCS_FOCUSNEVER,
                            0, 0, 0, 0, hwnd_, (HMENU)(INT_PTR)ID_TAB, hInst_, nullptr);
    SendMessageW(hTab_, WM_SETFONT, (WPARAM)f10_, TRUE);
    TCITEMW item{};
    item.mask = TCIF_TEXT;
    item.pszText = (LPWSTR)L"部署";
    TabCtrl_InsertItem(hTab_, 0, &item);
    item.pszText = (LPWSTR)L"对话";
    TabCtrl_InsertItem(hTab_, 1, &item);
    int tabW = std::max(TextWidth(f10_, L"部署"), TextWidth(f10_, L"对话")) + S(52);
    int tabH = LineHeight(f10_) + S(18);
    TabCtrl_SetItemSize(hTab_, tabW, tabH);

    pageDeploy_ = MakePanel(hTab_, kBg, false);
    pageChat_ = MakePanel(hTab_, kBg, false);

    // ---------------- 部署页
    envCard_ = MakePanel(pageDeploy_, kCard, true);
    envTitle_ = MakeLabel(envCard_, L"运 行 环 境", f9b_, kMuted, kCard);
    capRam_ = MakeLabel(envCard_, L"内存", f9_, kMuted, kCard);
    capGpu_ = MakeLabel(envCard_, L"显卡", f9_, kMuted, kCard);
    capOllama_ = MakeLabel(envCard_, L"运行环境", f9_, kMuted, kCard);
    valRam_ = MakeLabel(envCard_, L"检测中…", f11b_, kText, kCard);
    valGpu_ = MakeLabel(envCard_, L"检测中…", f11b_, kText, kCard);
    valOllama_ = MakeLabel(envCard_, L"检测中…", f11b_, kText, kCard);

    modelCard_ = MakePanel(pageDeploy_, kCard, true);
    modelTitle_ = MakeLabel(modelCard_, L"选 择 模 型", f9b_, kMuted, kCard);
    modelNote_ = MakeLabel(modelCard_, L"下载到 models 文件夹，不占 C 盘", f9_, kMuted, kCard,
                           SS_RIGHT);
    cmbModel_ = MakeCombo(modelCard_, ID_CMB_MODEL);
    for (const auto& spec : ModelSpecs())
        SendMessageW(cmbModel_, CB_ADDSTRING, 0, (LPARAM)spec.name.c_str());
    lblModelDesc_ = MakeLabel(modelCard_, L"", f9_, kBody, kCard);

    btnDeploy_ = MakeButton(pageDeploy_, L"一键部署", true, ID_BTN_DEPLOY, kBg);
    btnStop_ = MakeButton(pageDeploy_, L"停止", false, ID_BTN_STOP, kBg);
    EnableWindow(btnStop_, FALSE);
    btnOpenModels_ = MakeButton(pageDeploy_, L"打开模型目录", false, ID_BTN_OPEN_MODELS, kBg);
    btnOpenLog_ = MakeButton(pageDeploy_, L"查看日志", false, ID_BTN_OPEN_LOG, kBg);
    btnDeployRefresh_ = MakeButton(pageDeploy_, L"刷新界面UI", false, ID_BTN_DEPLOY_REFRESH, kBg);
    chkOfficial_ = MakeCheckbox(pageDeploy_, L"模型走官方源", ID_CHK_OFFICIAL, kBg);

    prog_ = CreateWindowExW(0, kProgressClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0,
                            pageDeploy_, nullptr, hInst_, new ProgressState());
    lblProgress_ = MakeLabel(pageDeploy_, L"就绪", f9_, kMuted, kBg);

    logCard_ = MakePanel(pageDeploy_, kCard, true);
    logTitle_ = MakeLabel(logCard_, L"运 行 日 志", f9b_, kMuted, kCard);
    logNote_ = MakeLabel(logCard_, L"出问题看这里", f9_, kMuted, kCard, SS_RIGHT);
    logHost_ = MakePanel(logCard_, kInputBg, true);
    log_ = MakeTextArea(logHost_, L"", true, kInputBg, 9, L"Consolas", kBody);

    // ---------------- 对话页
    chatTopCard_ = MakePanel(pageChat_, kCard, true);
    lblChatCap_ = MakeLabel(chatTopCard_, L"模型", f9_, kMuted, kCard);
    cmbChatModel_ = MakeCombo(chatTopCard_, ID_CMB_CHAT_MODEL);
    btnRefresh_ = MakeButton(chatTopCard_, L"刷新", false, ID_BTN_REFRESH, kCard);
    btnNew_ = MakeButton(chatTopCard_, L"新对话", false, ID_BTN_NEW, kCard);
    btnHistory_ = MakeButton(chatTopCard_, L"历史", false, ID_BTN_HISTORY, kCard);
    chkThink_ = MakeCheckbox(chatTopCard_, L"显示思考过程", ID_CHK_THINK, kCard);

    chatCard_ = MakePanel(pageChat_, kCard, true);
    chat_ = MakeTextArea(chatCard_, L"", true, kCard, 10, kFontFace, kBody);

    inputCard_ = MakePanel(pageChat_, kCard, true);
    inputHost_ = MakePanel(inputCard_, kInputBg, true);
    input_ = CreateWindowExW(0, L"EDIT", L"",
                             WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | WS_TABSTOP, 0,
                             0, 0, 0, inputHost_, nullptr, hInst_, nullptr);
    SendMessageW(input_, WM_SETFONT, (WPARAM)f10_, TRUE);
    SetWindowSubclass(input_, InputSubclass, 1, (DWORD_PTR)this);
    btnSend_ = MakeButton(inputCard_, L"发送", true, ID_BTN_SEND, kCard);
    lblHint_ = MakeLabel(inputCard_, L"Enter 发送 · Shift+Enter 换行 · 回答由本机模型生成，请自行甄别",
                         f9_, kMuted, kCard);

    Config cfg = LoadConfig();
    model_ = cfg.model;
    showThinking_ = cfg.showThinking;
    saveHistory_ = cfg.saveHistory;
    checked_[chkThink_] = showThinking_;
    InvalidateRect(chkThink_, nullptr, TRUE);
    if (!model_.empty()) SelectComboByText(cmbModel_, model_);
    UpdateModelDesc();
    SetWindowTextW(lblStatus_, (L"模型目录：" + Paths::Models().wstring()).c_str());

    std::wstring herr;
    if (!history_.Load(&herr) && !herr.empty()) AppendLogFile(L"历史加载失败：" + herr);

    BuildChatUi();
    LoadWorkspaces(cfg);

    built_ = true;
    Layout();
    SelectTab(0);
}

HBITMAP App::LoadLogo(int width, int height) {
    return (HBITMAP)LoadImageW(hInst_, L"LOGO", IMAGE_BITMAP, width, height, LR_DEFAULTCOLOR);
}

void App::BuildChatUi() {
    WNDCLASSEXW sc{};
    sc.cbSize = sizeof(sc);
    sc.hInstance = hInst_;
    sc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    sc.lpfnWndProc = SidebarProc;
    sc.lpszClassName = kSidebarClass;
    RegisterClassExW(&sc);
    sc.lpfnWndProc = ChatMainProc;
    sc.lpszClassName = kChatMainClass;
    RegisterClassExW(&sc);
    sc.lpfnWndProc = ChatViewProc;
    sc.lpszClassName = kChatViewClass;
    RegisterClassExW(&sc);

    chatPage_ = MakePanel(hwnd_, kChatBg, false);
    sidebar_ = CreateWindowExW(0, kSidebarClass, L"",
                               WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0,
                               0, 0, chatPage_, nullptr, hInst_, this);
    searchEdit_ = CreateWindowExW(0, L"EDIT", L"",
                                  WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP, 0, 0, 0, 0, sidebar_,
                                  nullptr, hInst_, nullptr);
    SendMessageW(searchEdit_, WM_SETFONT, (WPARAM)f10_, TRUE);
    SendMessageW(searchEdit_, EM_SETCUEBANNER, TRUE, (LPARAM)L"搜索会话名称");
    SendMessageW(searchEdit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(0, 0));
    SetWindowSubclass(searchEdit_, SearchSubclass, 1, (DWORD_PTR)this);
    main_ = CreateWindowExW(0, kChatMainClass, L"",
                            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                            0, 0, 0, 0, chatPage_, nullptr, hInst_, this);

    chatView_ = CreateWindowExW(0, kChatViewClass, L"",
                                WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN |
                                    WS_TABSTOP,
                                0, 0, 0, 0, main_, nullptr, hInst_, this);
    input_ = CreateWindowExW(0, L"EDIT", L"",
                             WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | WS_TABSTOP, 0,
                             0, 0, 0, main_, nullptr, hInst_, nullptr);
    SendMessageW(input_, WM_SETFONT, (WPARAM)f10_, TRUE);
    SendMessageW(input_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(S(14), S(14)));
    SetWindowSubclass(input_, InputSubclass, 1, (DWORD_PTR)this);
    SendMessageW(input_, 0x1501, TRUE,
                 (LPARAM)L"描述你想要构建的内容");
    inputPlaceholder_ = true;

    workspaces_.clear();
    logoSide_ = LoadLogo(S(190), S(48));
    logoMain_ = LoadLogo(S(420), S(107));
    copyIcon_ = (HBITMAP)LoadImageW(hInst_, L"COPYICON", IMAGE_BITMAP, 0, 0, LR_DEFAULTCOLOR);
    folderBlue_ = (HBITMAP)LoadImageW(hInst_, L"FOLDER_BLUE", IMAGE_BITMAP, 0, 0,
                                     LR_DEFAULTCOLOR);
    folderGray_ = (HBITMAP)LoadImageW(hInst_, L"FOLDER_GRAY", IMAGE_BITMAP, 0, 0,
                                     LR_DEFAULTCOLOR);
    folderTriangle_ = (HBITMAP)LoadImageW(hInst_, L"FOLDER_TRI", IMAGE_BITMAP, 0, 0,
                                         LR_DEFAULTCOLOR);
    folderTriangleRight_ = (HBITMAP)LoadImageW(hInst_, L"FOLDER_RIGHT", IMAGE_BITMAP, 0, 0,
                                              LR_DEFAULTCOLOR);
    iconSearch_ = (HBITMAP)LoadImageW(hInst_, L"SIDEBAR_SEARCH", IMAGE_BITMAP, 0, 0,
                                     LR_DEFAULTCOLOR);
    iconView_ = (HBITMAP)LoadImageW(hInst_, L"SIDEBAR_VIEW", IMAGE_BITMAP, 0, 0,
                                   LR_DEFAULTCOLOR);
    iconAdd_ = (HBITMAP)LoadImageW(hInst_, L"SIDEBAR_ADD", IMAGE_BITMAP, 0, 0,
                                  LR_DEFAULTCOLOR);
    iconSearchHover_ = (HBITMAP)LoadImageW(hInst_, L"SIDEBAR_SEARCH_HOVER", IMAGE_BITMAP, 0, 0,
                                          LR_DEFAULTCOLOR);
    iconViewHover_ = (HBITMAP)LoadImageW(hInst_, L"SIDEBAR_VIEW_HOVER", IMAGE_BITMAP, 0, 0,
                                        LR_DEFAULTCOLOR);
    iconAddHover_ = (HBITMAP)LoadImageW(hInst_, L"SIDEBAR_ADD_HOVER", IMAGE_BITMAP, 0, 0,
                                       LR_DEFAULTCOLOR);
    LoadJpegResource(hInst_, L"EASTEREGG", &eggImage_);

    WNDCLASSEXW tipClass{};
    tipClass.cbSize = sizeof(tipClass);
    tipClass.hInstance = hInst_;
    tipClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    tipClass.lpfnWndProc = CopyTipProc;
    tipClass.lpszClassName = kCopyTipClass;
    RegisterClassExW(&tipClass);
    copyTip_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kCopyTipClass, L"复制",
                               WS_POPUP, 0, 0, S(31), S(20), hwnd_, nullptr, hInst_, this);
    if (copyTip_) {
        HRGN region = CreateRoundRectRgn(0, 0, S(31) + 1, S(20) + 1, S(6), S(6));
        SetWindowRgn(copyTip_, region, TRUE);
        ShowWindow(copyTip_, SW_HIDE);
    }

    HWND old[] = {chatTopCard_, chatCard_, inputCard_, lblChatCap_, cmbChatModel_,
                  btnRefresh_, btnNew_, btnHistory_, chkThink_, inputHost_, btnSend_, lblHint_};
    for (HWND h : old) {
        if (h) ShowWindow(h, SW_HIDE);
    }
    ShowWindow(chatPage_, SW_HIDE);
    if (chat_) ShowWindow(chat_, SW_HIDE);
    ShowWindow(chatView_, SW_HIDE);
}

void App::LoadWorkspaces(const Config& cfg) {
    workspaces_.clear();
    currentWsIndex_ = -1;
    currentWorkspacePath_ = cfg.currentWorkspace;
    for (const auto& raw : cfg.workspaces) {
        if (raw.empty()) continue;
        fs::path p(raw);
        Workspace ws;
        ws.path = p;
        ws.name = p.filename().wstring();
        if (ws.name.empty()) ws.name = p.wstring();
        std::error_code ec;
        ws.missing = !fs::is_directory(p, ec);
        ws.store.SetFile(p / L".agent-local-deploy" / L"history.json");
        if (!ws.missing) {
            EnsureDir(p / L".agent-local-deploy");
            SetFileAttributesW((p / L".agent-local-deploy").c_str(), FILE_ATTRIBUTE_HIDDEN);
            std::wstring err;
            if (!ws.store.Load(&err) && !err.empty())
                AppendLogFile(L"工作区历史加载失败：" + err);
        }
        if (raw == currentWorkspacePath_) currentWsIndex_ = (int)workspaces_.size();
        workspaces_.push_back(std::move(ws));
    }
    if (currentWsIndex_ < 0 && !workspaces_.empty()) {
        currentWsIndex_ = 0;
        currentWorkspacePath_ = workspaces_[0].path.wstring();
    }
    if (workspaces_.empty()) currentWorkspacePath_.clear();
}

HistoryStore* App::CurrentStore() {
    if (currentWsIndex_ < 0 || currentWsIndex_ >= (int)workspaces_.size()) return nullptr;
    if (workspaces_[currentWsIndex_].missing) return nullptr;
    return &workspaces_[currentWsIndex_].store;
}

bool App::PickFolder(std::wstring& out) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dlg))))
        return false;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    bool ok = false;
    if (SUCCEEDED(dlg->Show(hwnd_))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                out = path;
                CoTaskMemFree(path);
                ok = true;
            }
            item->Release();
        }
    }
    dlg->Release();
    return ok;
}

void App::AddWorkspace() {
    std::wstring picked;
    if (!PickFolder(picked)) return;
    std::error_code ec;
    fs::path p = fs::weakly_canonical(fs::path(picked), ec);
    if (ec) p = fs::path(picked);

    for (size_t i = 0; i < workspaces_.size(); ++i) {
        if (workspaces_[i].path == p) {
            bool changed = ((int)i != currentWsIndex_);
            currentWsIndex_ = (int)i;
            currentWorkspacePath_ = p.wstring();
            SaveCfg();
            if (changed) NewChat();
            InvalidateRect(sidebar_, nullptr, TRUE);
            InvalidateRect(main_, nullptr, TRUE);
            return;
        }
    }

    Workspace ws;
    ws.path = p;
    ws.name = p.filename().wstring();
    if (ws.name.empty()) ws.name = p.wstring();
    ws.missing = false;
    EnsureDir(p / L".agent-local-deploy");
    SetFileAttributesW((p / L".agent-local-deploy").c_str(), FILE_ATTRIBUTE_HIDDEN);
    ws.store.SetFile(p / L".agent-local-deploy" / L"history.json");
    workspaces_.push_back(std::move(ws));
    currentWsIndex_ = (int)workspaces_.size() - 1;
    currentWorkspacePath_ = p.wstring();
    SaveCfg();
    NewChat();
    InvalidateRect(sidebar_, nullptr, TRUE);
    InvalidateRect(main_, nullptr, TRUE);
}

void App::RemoveWorkspace(size_t index) {
    if (index >= workspaces_.size()) return;
    std::wstring msg = L"移除工作区“" + workspaces_[index].name +
                       L"”并删除其中的对话记录？\n\n只会删除该目录下的 .agent-local-deploy，"
                       L"不会删除目录里的其他文件。";
    if (MessageBoxW(sidebar_, msg.c_str(), L"移除工作区",
                    MB_YESNO | MB_ICONWARNING) != IDYES)
        return;

    if (!workspaces_[index].missing) {
        std::error_code ec;
        fs::remove_all(workspaces_[index].path / L".agent-local-deploy", ec);
    }
    bool wasCurrent = ((int)index == currentWsIndex_);
    workspaces_.erase(workspaces_.begin() + index);
    if (wasCurrent) {
        currentWsIndex_ = workspaces_.empty() ? -1 : std::min<int>((int)index, (int)workspaces_.size() - 1);
        currentWorkspacePath_ = currentWsIndex_ >= 0 ? workspaces_[currentWsIndex_].path.wstring() : L"";
        NewChat();
    } else if (currentWsIndex_ > (int)index) {
        --currentWsIndex_;
    }
    SaveCfg();
    InvalidateRect(sidebar_, nullptr, TRUE);
    InvalidateRect(main_, nullptr, TRUE);
}

void App::PromptText(const std::wstring& title, const std::wstring& initial, std::wstring& out,
                     bool& ok) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpfnWndProc = PromptProc;
        wc.lpszClassName = L"AgentPromptDialog";
        RegisterClassExW(&wc);
        registered = true;
    }
    PromptState st;
    st.out = &out;
    st.ok = &ok;
    ok = false;

    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT wr{0, 0, S(460), S(170)};
    AdjustWindowRectEx(&wr, style, FALSE, WS_EX_DLGMODALFRAME);
    RECT pr{};
    GetWindowRect(hwnd_, &pr);
    int w = wr.right - wr.left;
    int h = wr.bottom - wr.top;
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"AgentPromptDialog", title.c_str(), style,
                               pr.left + ((pr.right - pr.left) - w) / 2,
                               pr.top + ((pr.bottom - pr.top) - h) / 2, w, h, hwnd_, nullptr,
                               hInst_, &st);
    if (!dlg) return;
    SetWindowTextW(st.edit, initial.c_str());
    SendMessageW(st.edit, EM_SETSEL, 0, -1);
    EnableWindow(hwnd_, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);
    SetFocus(st.edit);
    MSG msg;
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(hwnd_, TRUE);
    SetForegroundWindow(hwnd_);
}

void App::RenameConversation(size_t wsIndex, const std::wstring& id) {
    if (wsIndex >= workspaces_.size()) return;
    HistorySession* s = workspaces_[wsIndex].store.Find(id);
    if (!s) return;
    std::wstring title = s->title;
    bool ok = false;
    PromptText(L"重命名对话", title, title, ok);
    if (!ok || Trim(title).empty()) return;
    workspaces_[wsIndex].store.Rename(id, title);
    std::wstring err;
    workspaces_[wsIndex].store.Save(&err);
    InvalidateRect(sidebar_, nullptr, TRUE);
}

void App::DeleteConversation(size_t wsIndex, const std::wstring& id) {
    if (wsIndex >= workspaces_.size()) return;
    if (MessageBoxW(sidebar_, L"确定删除这个对话？", L"删除对话",
                    MB_YESNO | MB_ICONWARNING) != IDYES)
        return;
    workspaces_[wsIndex].store.Remove(id);
    std::wstring err;
    workspaces_[wsIndex].store.Save(&err);
    if (currentSessionId_ == id) NewChat();
    InvalidateRect(sidebar_, nullptr, TRUE);
}

void App::SelectComboByText(HWND combo, const std::wstring& text) {
    int count = (int)SendMessageW(combo, CB_GETCOUNT, 0, 0);
    for (int i = 0; i < count; ++i) {
        wchar_t buf[512] = {};
        SendMessageW(combo, CB_GETLBTEXT, i, (LPARAM)buf);
        if (text == buf) {
            SendMessageW(combo, CB_SETCURSEL, i, 0);
            InvalidateRect(combo, nullptr, TRUE);
            return;
        }
    }
}

std::wstring App::ComboText(HWND combo) const {
    wchar_t buf[512] = {};
    GetWindowTextW(combo, buf, 512);
    return Trim(buf);
}

void App::UpdateModelDesc() {
    const ModelSpec* spec = SpecOf(model_);
    std::wstring desc;
    if (spec) {
        desc = Format(L"%s · 约 %sGB · 建议 %dGB 内存 · %s", spec->desc.c_str(),
                      SizeText(*spec).c_str(), spec->ram, spec->note.c_str());
    }
    SetWindowTextW(lblModelDesc_, desc.c_str());
}

void App::SaveCfg() {
    Config cfg;
    cfg.model = model_;
    cfg.showThinking = showThinking_;
    cfg.saveHistory = saveHistory_;
    for (const auto& ws : workspaces_) cfg.workspaces.push_back(ws.path.wstring());
    cfg.currentWorkspace = currentWorkspacePath_;
    SaveConfig(cfg);
}

// ------------------------------------------------------------------ 布局

void App::Layout() {
    if (!built_ || !hwnd_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int cx = rc.right, cy = rc.bottom;

    if (chatMode_) {
        SetWindowPos(chatPage_, nullptr, 0, 0, cx, cy, SWP_NOZORDER);
        LayoutChatFull(cx, cy);
        return;
    }

    int headerH = S(68);
    SetWindowPos(header_, nullptr, 0, 0, cx, headerH, SWP_NOZORDER);
    SetWindowPos(accentBar_, nullptr, 0, 0, S(4), headerH, SWP_NOZORDER);
    SetWindowPos(lblTitle_, nullptr, S(20), S(12), cx - S(40), S(26), SWP_NOZORDER);
    SetWindowPos(lblSub_, nullptr, S(20), S(40), cx - S(200), S(16), SWP_NOZORDER);
    SetWindowPos(lblBadge_, nullptr, cx - S(18) - S(72), S(21), S(72), S(24), SWP_NOZORDER);
    SetWindowPos(divider_, nullptr, 0, headerH, cx, 1, SWP_NOZORDER);

    int statusH = S(15);
    int statusY = cy - S(10) - statusH;
    SetWindowPos(lblStatus_, nullptr, S(20), statusY, cx - S(40), statusH, SWP_NOZORDER);

    int tabY = headerH + 1 + S(6);
    int tabH = statusY - S(8) - tabY;
    if (tabH < S(120)) tabH = S(120);
    SetWindowPos(hTab_, nullptr, S(18), tabY, cx - S(36), tabH, SWP_NOZORDER);

    RECT pr;
    GetClientRect(hTab_, &pr);
    TabCtrl_AdjustRect(hTab_, FALSE, &pr);
    int pw = pr.right - pr.left;
    int ph = pr.bottom - pr.top;
    SetWindowPos(pageDeploy_, nullptr, pr.left, pr.top, pw, ph, SWP_NOZORDER);
    SetWindowPos(pageChat_, nullptr, pr.left, pr.top, pw, ph, SWP_NOZORDER);

    LayoutDeployPage(pw, ph);
    LayoutChatPage(pw, ph);
}





void App::UpdateChatEmpty() {
    chatEmpty_ = chatItems_.empty();
    ShowWindow(chatView_, chatEmpty_ ? SW_HIDE : SW_SHOW);
    InvalidateRect(main_, nullptr, TRUE);
}

void App::ScrollSidebar(int delta) {
    sidebarScroll_ -= (delta / 120) * S(42);
    if (sidebarScroll_ < 0) sidebarScroll_ = 0;
    if (sidebarScroll_ > sidebarMaxScroll_) sidebarScroll_ = sidebarMaxScroll_;
    InvalidateRect(sidebar_, nullptr, FALSE);
}

std::wstring App::RelTime(int64_t ts) const {
    if (ts <= 0) return L"";
    int64_t d = HistoryStore::Now() - ts;
    if (d < 60) return L"刚刚";
    if (d < 3600) return std::to_wstring(d / 60) + L" 分钟";
    if (d < 86400) return std::to_wstring(d / 3600) + L" 小时";
    if (d < 30 * 86400) return std::to_wstring(d / 86400) + L" 天";
    time_t t = (time_t)ts;
    tm lt{};
    localtime_s(&lt, &t);
    wchar_t buf[32] = {};
    wcsftime(buf, 32, L"%m-%d", &lt);
    return buf;
}







































void App::OnChatMainClick(int x, int y) {
    POINT p{x, y};
    if (!easterEgg_ && chatEmpty_ && PtInRect(&mainLogoHit_, p)) {
        RegisterBigLogoClick();
        return;
    }
    if (PtInRect(&cmSend_, p)) {
        OnSend();
        return;
    }
    if (PtInRect(&cmWorkspace_, p)) {
        ShowWorkspaceMenu(main_, cmWorkspace_);
        return;
    }
    if (PtInRect(&cmMode_, p)) {
        ShowModeMenu(main_, cmMode_);
        return;
    }
    if (PtInRect(&cmPerm_, p)) {
        ShowPermMenu(main_, cmPerm_);
        return;
    }
    if (PtInRect(&cmModel_, p)) {
        ShowModelMenu(main_, cmModel_);
        return;
    }
    if (PtInRect(&cmHelp_, p)) {
        ShellExecuteW(nullptr, L"open", L"https://github.com/tomatoOyster/Agent-local-deploy",
                      nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    if (PtInRect(&cmPanel_, p)) {
        SelectTab(0);
        return;
    }
    SetFocus(input_);
}

void App::ShowWorkspaceMenu(HWND owner, RECT anchor) {
    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < workspaces_.size(); ++i) {
        AppendMenuW(menu,
                    MF_STRING | ((int)i == currentWsIndex_ ? MF_CHECKED : 0),
                    7000 + (UINT)i, workspaces_[i].name.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 7999, L"添加工作区…");
    POINT pt{anchor.left, anchor.bottom};
    ClientToScreen(owner, &pt);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0,
                             owner, nullptr);
    DestroyMenu(menu);
    if (cmd == 7999) {
        AddWorkspace();
        return;
    }
    if (cmd >= 7000) {
        size_t idx = (size_t)(cmd - 7000);
        if (idx < workspaces_.size()) {
            bool changed = ((int)idx != currentWsIndex_);
            currentWsIndex_ = (int)idx;
            currentWorkspacePath_ = workspaces_[idx].path.wstring();
            SaveCfg();
            if (changed) NewChat();
            InvalidateRect(sidebar_, nullptr, TRUE);
            InvalidateRect(main_, nullptr, TRUE);
        }
    }
}

void App::ShowModeMenu(HWND owner, RECT anchor) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | (mode_ == L"标准模式" ? MF_CHECKED : 0), 7100, L"标准模式");
    AppendMenuW(menu, MF_STRING | (mode_ == L"深度思考" ? MF_CHECKED : 0), 7101, L"深度思考");
    AppendMenuW(menu, MF_STRING | (mode_ == L"Agent 模式" ? MF_CHECKED : 0), 7102,
                L"Agent 模式（只读）");
    POINT pt{anchor.left, anchor.bottom};
    ClientToScreen(owner, &pt);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0,
                             owner, nullptr);
    DestroyMenu(menu);
    if (cmd == 7100) mode_ = L"标准模式";
    if (cmd == 7101) mode_ = L"深度思考";
    if (cmd == 7102) mode_ = L"Agent 模式";
    InvalidateRect(main_, nullptr, TRUE);
}

void App::ShowPermMenu(HWND owner, RECT anchor) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | (permission_ == L"仅查看" ? MF_CHECKED : 0), 7201, L"仅查看");
    AppendMenuW(menu, MF_STRING | (permission_ == L"工作区内修改" ? MF_CHECKED : 0), 7202,
                L"工作区内修改");
    AppendMenuW(menu, MF_STRING | (permission_ == L"完全权限" ? MF_CHECKED : 0), 7200,
                L"完全权限");
    POINT pt{anchor.left, anchor.bottom};
    ClientToScreen(owner, &pt);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0,
                             owner, nullptr);
    DestroyMenu(menu);
    if (cmd == 7200) permission_ = L"完全权限";
    if (cmd == 7201) permission_ = L"仅查看";
    if (cmd == 7202) permission_ = L"工作区内修改";
    InvalidateRect(main_, nullptr, TRUE);
}

void App::ShowModelMenu(HWND owner, RECT anchor) {
    std::vector<std::wstring> names = chatModels_;
    if (names.empty()) {
        for (const auto& s : ModelSpecs()) names.push_back(s.name);
    }
    HMENU menu = CreatePopupMenu();
    std::wstring cur = ComboText(cmbChatModel_);
    for (size_t i = 0; i < names.size(); ++i) {
        AppendMenuW(menu, MF_STRING | (names[i] == cur ? MF_CHECKED : 0), 7300 + (UINT)i,
                    names[i].c_str());
    }
    POINT pt{anchor.left, anchor.bottom};
    ClientToScreen(owner, &pt);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0,
                             owner, nullptr);
    DestroyMenu(menu);
    if (cmd >= 7300) {
        size_t idx = (size_t)(cmd - 7300);
        if (idx < names.size()) SetChatModel(names[idx]);
    }
}

void App::SetChatModel(const std::wstring& name) {
    int idx = (int)SendMessageW(cmbChatModel_, CB_FINDSTRINGEXACT, (WPARAM)-1,
                                (LPARAM)name.c_str());
    if (idx < 0) {
        SendMessageW(cmbChatModel_, CB_ADDSTRING, 0, (LPARAM)name.c_str());
        idx = (int)SendMessageW(cmbChatModel_, CB_GETCOUNT, 0, 0) - 1;
    }
    SendMessageW(cmbChatModel_, CB_SETCURSEL, (WPARAM)idx, 0);
    chatModelNow_ = name;
    InvalidateRect(main_, nullptr, TRUE);
}






// ------------------------------------------------------------------ 通用

void App::Post(std::function<void()> task) {
    {
        std::lock_guard<std::mutex> lk(tasksMu_);
        tasks_.push_back(std::move(task));
    }
    if (hwnd_) PostMessageW(hwnd_, kTaskMsg, 0, 0);
}

void App::Log(const std::wstring& msg, Tag tag) {
    std::wstring line = L"[" + NowHms() + L"] " + msg;
    AppendLogFile(line);
    COLORREF color = kBody;
    if (tag == Tag::Ok) color = kOk;
    else if (tag == Tag::Warn) color = kWarn;
    else if (tag == Tag::Err) color = kErr;
    CharFmt cf;
    cf.color = color;
    cf.face = L"Consolas";
    cf.pt = 9;
    Post([this, line, cf] {
        ApplyRich(log_, line + L"\n", cf, false, ParaFmt{});
    });
}

void App::SetProgress(int pct, const std::wstring& text) {
    Post([this, pct, text] {
        if (pct < 0) {
            SendMessageW(prog_, kProgressMarquee, TRUE, 0);
        } else {
            SendMessageW(prog_, kProgressMarquee, FALSE, 0);
            SendMessageW(prog_, kProgressSet, (WPARAM)std::max(0, std::min(100, pct)), 0);
        }
        if (!text.empty()) SetWindowTextW(lblProgress_, text.c_str());
    });
}

void App::SetStatus(const std::wstring& text) {
    Post([this, text] { SetWindowTextW(lblStatus_, text.c_str()); });
}

void App::ApplyRich(HWND h, const std::wstring& text, const CharFmt& cf, bool hasPara,
                    const ParaFmt& pf) {
    if (!h || text.empty()) return;
    bool rich = rich_[h];
    SendMessageW(h, EM_SETREADONLY, FALSE, 0);
    int len = GetWindowTextLengthW(h);
    SendMessageW(h, EM_SETSEL, len, len);
    if (rich && hasPara) {
        PARAFORMAT2 para{};
        para.cbSize = sizeof(para);
        para.dwMask = PFM_STARTINDENT | PFM_RIGHTINDENT | PFM_SPACEBEFORE | PFM_SPACEAFTER;
        para.dxStartIndent = Twips(pf.left);
        para.dxRightIndent = Twips(pf.right);
        para.dySpaceBefore = Twips(pf.before);
        para.dySpaceAfter = Twips(pf.after);
        SendMessageW(h, EM_SETPARAFORMAT, 0, (LPARAM)&para);
    }
    if (rich) {
        CHARFORMAT2W c{};
        c.cbSize = sizeof(c);
        c.dwMask = CFM_COLOR | CFM_BOLD | CFM_ITALIC | CFM_FACE | CFM_SIZE | CFM_BACKCOLOR |
                   CFM_STRIKEOUT;
        c.crTextColor = cf.color;
        c.crBackColor = cf.back;
        c.dwEffects = (cf.bold ? CFE_BOLD : 0) | (cf.italic ? CFE_ITALIC : 0) |
                      (cf.strike ? CFE_STRIKEOUT : 0) | (cf.hasBack ? 0 : CFE_AUTOBACKCOLOR);
        wcsncpy_s(c.szFaceName, cf.face, _TRUNCATE);
        c.yHeight = cf.pt * 20;
        SendMessageW(h, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&c);
    }
    SendMessageW(h, EM_REPLACESEL, FALSE, (LPARAM)text.c_str());
    int end = GetWindowTextLengthW(h);
    SendMessageW(h, EM_SETSEL, end, end);
    SendMessageW(h, EM_SCROLLCARET, 0, 0);
    SendMessageW(h, EM_SETREADONLY, TRUE, 0);
}

// ------------------------------------------------------------------ 绘制



// ------------------------------------------------------------------ 部署








void App::SelectTab(int index) {
    if (index < 0) index = 0;
    chatMode_ = (index == 1);
    TabCtrl_SetCurSel(hTab_, index);
    ShowWindow(header_, chatMode_ ? SW_HIDE : SW_SHOW);
    ShowWindow(accentBar_, chatMode_ ? SW_HIDE : SW_SHOW);
    ShowWindow(divider_, chatMode_ ? SW_HIDE : SW_SHOW);
    ShowWindow(lblBadge_, chatMode_ ? SW_HIDE : SW_SHOW);
    ShowWindow(lblStatus_, chatMode_ ? SW_HIDE : SW_SHOW);
    ShowWindow(hTab_, chatMode_ ? SW_HIDE : SW_SHOW);
    ShowWindow(pageDeploy_, chatMode_ ? SW_HIDE : SW_SHOW);
    ShowWindow(pageChat_, SW_HIDE);
    ShowWindow(chatPage_, chatMode_ ? SW_SHOW : SW_HIDE);
    Layout();
    if (chatMode_) {
        SetTimer(hwnd_, kHoverPollTimer, 30, nullptr);
        UpdateChatEmpty();
        InvalidateRect(sidebar_, nullptr, TRUE);
        SetFocus(input_);
    } else {
        KillTimer(hwnd_, kHoverPollTimer);
        SetCopyHoverTarget(-1);
        InvalidateRect(hTab_, nullptr, FALSE);
    }
}

// ------------------------------------------------------------------ 对话


void App::NewChat() {
    messages_.clear();
    currentSessionId_.clear();
    chatAnswerStart_ = 0;
    ClearChatItems();
    UpdateChatEmpty();
    InvalidateRect(sidebar_, nullptr, TRUE);
    SetFocus(input_);
}



void App::AnimateSidebar() {
    double t = (double)(GetTickCount64() - sidebarStartTick_) / 220.0;
    if (t > 1.0) t = 1.0;
    double e = 1.0 - std::pow(1.0 - t, 3.0);
    sidebarOffset_ = sidebarStartOffset_ + (int)((sidebarTarget_ - sidebarStartOffset_) * e);

    RECT rc{};
    GetClientRect(pageChat_, &rc);
    LayoutChatPage(rc.right, rc.bottom);
    HWND panels[] = {pageChat_, chatTopCard_, chatCard_, inputCard_, historyPanel_};
    for (HWND h : panels) {
        InvalidateRect(h, nullptr, TRUE);
        UpdateWindow(h);
    }
    RedrawWindow(hwnd_, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);

    if (t >= 1.0) {
        KillTimer(hwnd_, kSidebarTimer);
        sidebarOffset_ = sidebarTarget_;
        LayoutChatPage(rc.right, rc.bottom);
        RedrawWindow(hwnd_, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
}















// ------------------------------------------------------------------ 事件



void App::OnClose() {
    deployStop_ = true;
    chatStop_ = true;
    SaveCfg();
    for (auto& ws : workspaces_) {
        std::wstring herr;
        ws.store.Save(&herr);
    }
    DestroyWindow(hwnd_);
}

LRESULT CALLBACK App::InputSubclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id,
                                    DWORD_PTR ref) {
    App* self = reinterpret_cast<App*>(ref);
    if (m == WM_PAINT) {
        LRESULT r = DefSubclassProc(h, m, w, l);
        if (self->inputPlaceholder_ && GetWindowTextLengthW(h) == 0) {
            HDC dc = GetDC(h);
            if (dc) {
                RECT rc{};
                GetClientRect(h, &rc);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, kMuted);
                HGDIOBJ old = SelectObject(dc, self->f10_);
                RECT tr{rc.left + self->S(14), rc.top + self->S(8), rc.right - self->S(14),
                        rc.bottom};
                DrawTextW(dc, L"描述你想要构建的内容", -1, &tr,
                          DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(dc, old);
                ReleaseDC(h, dc);
            }
        }
        return r;
    }
    if (m == WM_MOUSEWHEEL) {
        POINT pt{};
        GetCursorPos(&pt);
        RECT cr{};
        GetWindowRect(self->chatView_, &cr);
        if (PtInRect(&cr, pt)) {
            self->ScrollChat(GET_WHEEL_DELTA_WPARAM(w));
            return 0;
        }
        RECT sr{};
        GetWindowRect(self->sidebar_, &sr);
        if (PtInRect(&sr, pt)) {
            self->ScrollSidebar(GET_WHEEL_DELTA_WPARAM(w));
            return 0;
        }
    }
    if (m == WM_KEYDOWN && w == VK_F2) {
        if (!self->currentSessionId_.empty() && self->currentWsIndex_ >= 0)
            self->RenameConversation((size_t)self->currentWsIndex_, self->currentSessionId_);
        return 0;
    }
    if (m == WM_KEYDOWN && GetKeyState(VK_CONTROL) & 0x8000) {
        if (w == 'K') {
            self->OpenSearch();
            return 0;
        }
        if (w == 'O') {
            self->AddWorkspace();
            return 0;
        }
    }
    if (m == WM_KEYDOWN && w == VK_RETURN) {
        if (GetKeyState(VK_SHIFT) & 0x8000) {
            SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"\r\n");
            return 0;
        }
        self->OnSend();
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

void App::OnCommand(int id, int code) {
    switch (id) {
        case ID_BTN_DEPLOY:
            if (code == BN_CLICKED) StartDeploy();
            break;
        case ID_BTN_STOP:
            if (code == BN_CLICKED) StopDeploy();
            break;
        case ID_BTN_OPEN_MODELS:
            if (code == BN_CLICKED) OpenModelsDir();
            break;
        case ID_BTN_OPEN_LOG:
            if (code == BN_CLICKED) OpenLogFile();
            break;
        case ID_BTN_DEPLOY_REFRESH:
            if (code == BN_CLICKED) {
                ForceFullRepaint();
                InvalidateRect(pageDeploy_, nullptr, TRUE);
            }
            break;
        case ID_BTN_REFRESH:
            if (code == BN_CLICKED) RefreshModels(true);
            break;
        case ID_BTN_NEW:
            if (code == BN_CLICKED) NewChat();
            break;
        case ID_BTN_HISTORY:
            if (code == BN_CLICKED) ToggleHistorySidebar(!sidebarOpen_);
            break;
        case ID_BTN_HIST_CLOSE:
            if (code == BN_CLICKED) ToggleHistorySidebar(false);
            break;
        case ID_BTN_HIST_OPEN: {
            int sel = (int)SendMessageW(histList_, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)histIds_.size()) {
                std::wstring id = histIds_[sel];
                LoadSession(id);
                ToggleHistorySidebar(false);
            }
            break;
        }
        case ID_LST_HISTORY:
            if (code == LBN_DBLCLK) {
                int sel = (int)SendMessageW(histList_, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)histIds_.size()) {
                    std::wstring id = histIds_[sel];
                    LoadSession(id);
                    ToggleHistorySidebar(false);
                }
            }
            break;
        case ID_BTN_HIST_DEL: {
            int sel = (int)SendMessageW(histList_, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)histIds_.size()) {
                if (MessageBoxW(hwnd_, L"确定删除选中的历史对话？", L"删除历史",
                                MB_YESNO | MB_ICONWARNING) == IDYES) {
                    std::wstring sid = histIds_[sel];
                    history_.Remove(sid);
                    if (currentSessionId_ == sid) currentSessionId_.clear();
                    std::wstring err;
                    if (!history_.Save(&err)) Log(L"历史保存失败：" + err, Tag::Warn);
                    RefreshHistorySidebar();
                }
            }
            break;
        }
        case ID_BTN_HIST_CLEAR:
            if (MessageBoxW(hwnd_, L"确定清空全部历史对话？此操作不可恢复。", L"清空历史",
                            MB_YESNO | MB_ICONWARNING) == IDYES) {
                history_.Clear();
                currentSessionId_.clear();
                std::wstring err;
                if (!history_.Save(&err)) Log(L"历史保存失败：" + err, Tag::Warn);
                RefreshHistorySidebar();
            }
            break;
        case ID_CHK_HIST_SAVE:
            if (code == BN_CLICKED) {
                saveHistory_ = !saveHistory_;
                checked_[chkHistSave_] = saveHistory_;
                if (!saveHistory_) currentSessionId_.clear();
                SaveCfg();
                InvalidateRect(chkHistSave_, nullptr, TRUE);
            }
            break;
        case ID_BTN_SEND:
            if (code == BN_CLICKED) OnSend();
            break;
        case ID_CMB_MODEL:
            if (code == CBN_SELCHANGE) OnModelChange();
            break;
        case ID_CHK_THINK:
            if (code == BN_CLICKED) {
                showThinking_ = !showThinking_;
                checked_[chkThink_] = showThinking_;
                SaveCfg();
                InvalidateRect(chkThink_, nullptr, TRUE);
            }
            break;
        case ID_CHK_OFFICIAL:
            if (code == BN_CLICKED) {
                official_ = !official_;
                checked_[chkOfficial_] = official_;
                InvalidateRect(chkOfficial_, nullptr, TRUE);
            }
            break;
        default:
            break;
    }
}

LRESULT App::WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_CREATE:
            BuildUi();
            return 0;
        case WM_ERASEBKGND:
            if (easterEgg_) return 1;
            break;
        case WM_PAINT:
            if (easterEgg_) {
                PAINTSTRUCT ps{};
                HDC dc = BeginPaint(h, &ps);
                RECT rc{};
                GetClientRect(h, &rc);
                PaintEasterEgg(dc, rc);
                EndPaint(h, &ps);
                return 0;
            }
            break;
        case WM_SIZE: {
            if (easterEgg_) {
                InvalidateRect(h, nullptr, TRUE);
                return 0;
            }
            bool maximized = (w == SIZE_MAXIMIZED);
            bool transition = (maximized != lastMaximized_);
            lastMaximized_ = maximized;
            Layout();
            if (transition) {
                // 等窗口状态切换完成后再整体重绘，避免残留旧尺寸的像素。
                Post([this] { ForceFullRepaint(); });
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                if (w == 'K') {
                    if (!chatMode_) SelectTab(1);
                    OpenSearch();
                    return 0;
                }
                if (w == 'O') {
                    AddWorkspace();
                    return 0;
                }
            }
            break;
        case WM_TIMER:
            if (w == kMenuHoverTimer) {
                float target = (hoverMenu_ >= 0) ? 1.0f : 0.0f;
                menuHoverT_ += (target - menuHoverT_) * 0.28f;
                if (fabs(menuHoverT_ - target) < 0.01f) {
                    menuHoverT_ = target;
                    KillTimer(hwnd_, kMenuHoverTimer);
                }
                InvalidateRect(sidebar_, nullptr, FALSE);
                return 0;
            }
            if (w == kDragHoldTimer) {
                if (dragPending_) dragging_ = true;
                KillTimer(hwnd_, kDragHoldTimer);
                return 0;
            }
            if (w == kSearchAnimTimer) {
                float target = searchOpen_ ? 1.0f : 0.0f;
                if (searchOpen_) {
                    searchAnim_ += 0.025f + searchAnim_ * 0.10f;
                    if (searchAnim_ > 1.0f) searchAnim_ = 1.0f;
                } else {
                    searchAnim_ += (0.0f - searchAnim_) * 0.24f;
                }
                if (fabs(searchAnim_ - target) < 0.01f) {
                    searchAnim_ = target;
                    if (!searchOpen_ && searchEdit_) ShowWindow(searchEdit_, SW_HIDE);
                    KillTimer(hwnd_, kSearchAnimTimer);
                }
                LayoutSearchEdit();
                InvalidateRect(sidebar_, nullptr, FALSE);
                return 0;
            }
            if (w == kSidebarCollapseTimer) {
                EnsureWsAnim();
                bool active = false;
                for (size_t i = 0; i < wsAnim_.size(); ++i) {
                    float target = wsCollapsed_[i] ? 0.0f : 1.0f;
                    wsAnim_[i] += (target - wsAnim_[i]) * 0.32f;
                    if (fabs(wsAnim_[i] - target) < 0.01f)
                        wsAnim_[i] = target;
                    else
                        active = true;
                }
                InvalidateRect(sidebar_, nullptr, FALSE);
                if (!active) KillTimer(hwnd_, kSidebarCollapseTimer);
                return 0;
            }
            if (w == kSidebarHoverTimer) {
                float target =
                    (hoverWsIndex_ >= 0 || hoverSessIndex_ >= 0 || hoverSideIcon_ >= 0)
                        ? 1.0f
                        : 0.0f;
                sidebarHoverT_ += (target - sidebarHoverT_) * 0.28f;
                if (fabs(sidebarHoverT_ - target) < 0.01f) {
                    sidebarHoverT_ = target;
                    KillTimer(hwnd_, kSidebarHoverTimer);
                }
                InvalidateRect(sidebar_, nullptr, FALSE);
                return 0;
            }
            if (w == kHoverPollTimer) {
                CheckCopyHover();
                return 0;
            }
            if (w == kHoverTimer) {
                float target = hoverCopyIndex_ >= 0 ? 1.0f : 0.0f;
                hoverCopyT_ += (target - hoverCopyT_) * 0.28f;
                if (fabs(hoverCopyT_ - target) < 0.01f) {
                    hoverCopyT_ = target;
                    KillTimer(hwnd_, kHoverTimer);
                }
                InvalidateRect(chatView_, nullptr, TRUE);
                return 0;
            }
            if (w == kSidebarTimer) {
                AnimateSidebar();
                return 0;
            }
            break;
        case WM_GETMINMAXINFO: {
            auto mmi = reinterpret_cast<MINMAXINFO*>(l);
            mmi->ptMinTrackSize.x = S(1000);
            mmi->ptMinTrackSize.y = S(700);
            return 0;
        }
        case WM_COMMAND: {
            HWND from = reinterpret_cast<HWND>(l);
            int code = HIWORD(w);
            if (from == input_) {
                if (code == EN_CHANGE || code == EN_KILLFOCUS) {
                    bool empty = (GetWindowTextLengthW(input_) == 0);
                    inputPlaceholder_ = empty;
                    InvalidateRect(input_, nullptr, TRUE);
                    InvalidateRect(main_, nullptr, TRUE);
                }
            }
            OnCommand(LOWORD(w), HIWORD(w));
            return 0;
        }
        case WM_DRAWITEM:
            DrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(l));
            return TRUE;
        case WM_NOTIFY: {
            auto* nh = reinterpret_cast<NMHDR*>(l);
            if (nh->hwndFrom == hTab_ && nh->code == TCN_SELCHANGE) {
                SelectTab(TabCtrl_GetCurSel(hTab_));
            }
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(w);
            auto it = labelColors_.find(reinterpret_cast<HWND>(l));
            if (it != labelColors_.end()) SetTextColor(dc, it->second);
            SetBkMode(dc, TRANSPARENT);
            auto bt = labelBrushes_.find(reinterpret_cast<HWND>(l));
            return (LRESULT)(bt != labelBrushes_.end() ? bt->second : Brush(kCard));
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(w);
            HWND edit = reinterpret_cast<HWND>(l);
            if (edit == input_) {
                SetTextColor(dc, inputPlaceholder_ ? kMuted : kText);
                SetBkColor(dc, kCard);
                return (LRESULT)Brush(kCard);
            }
            SetTextColor(dc, kText);
            SetBkColor(dc, kInputBg);
            return (LRESULT)Brush(kInputBg);
        }
        case WM_CTLCOLORLISTBOX:
            return (LRESULT)Brush(kCard);
        case kTaskMsg: {
            for (;;) {
                std::function<void()> task;
                {
                    std::lock_guard<std::mutex> lk(tasksMu_);
                    if (tasks_.empty()) break;
                    task = std::move(tasks_.front());
                    tasks_.pop_front();
                }
                task();
            }
            return 0;
        }
        case WM_CLOSE:
            OnClose();
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK App::WndProcStatic(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* self = reinterpret_cast<App*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        auto cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = reinterpret_cast<App*>(cs->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
        self->hwnd_ = h;
    }
    if (self) return self->WndProc(h, m, w, l);
    return DefWindowProcW(h, m, w, l);
}

bool App::Create() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProcStatic;
    wc.hInstance = hInst_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = Brush(kBg);
    wc.lpszClassName = kMainClass;
    wc.hIcon = (HICON)LoadImageW(hInst_, MAKEINTRESOURCEW(101), IMAGE_ICON, 0, 0,
                                 LR_DEFAULTCOLOR | LR_SHARED);
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = (HICON)LoadImageW(hInst_, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!wc.hIconSm) wc.hIconSm = wc.hIcon;
    if (!RegisterClassExW(&wc)) return false;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    UINT dpi = GetDpiForSystem();
    if (dpi == 0) dpi = 96;
    RECT client{0, 0, MulDiv(1280, (int)dpi, 96), MulDiv(800, (int)dpi, 96)};
    AdjustWindowRectEx(&client, WS_OVERLAPPEDWINDOW, FALSE, 0);
    int w = client.right - client.left;
    int hgt = client.bottom - client.top;
    int workW = work.right - work.left;
    int workH = work.bottom - work.top;
    if (w > workW) w = workW;
    if (hgt > workH) hgt = workH;
    int x = work.left + (workW - w) / 2;
    int y = work.top + (workH - hgt) / 2 - 20;
    if (y < work.top) y = work.top;

    hwnd_ = CreateWindowExW(0, kMainClass, kAppTitle, WS_OVERLAPPEDWINDOW, x, y, w, hgt, nullptr,
                            nullptr, hInst_, this);
    if (!hwnd_) return false;

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    // 组合框在 WM_CREATE 里设置选中项后，首次显示可能不绘制文字，这里强制重绘
    InvalidateRect(cmbModel_, nullptr, TRUE);
    UpdateWindow(cmbModel_);
    InvalidateRect(cmbChatModel_, nullptr, TRUE);
    UpdateWindow(cmbChatModel_);
    OnEnvCheck();
    return true;
}

int App::Run() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}

#include "ui_sidebar.inc"
#include "ui_markdown.inc"
#include "ui_chat.inc"
#include "ui_deploy.inc"
}  // namespace

int RunGui(HINSTANCE hInst) {
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_TAB_CLASSES | ICC_PROGRESS_CLASS | ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);

    App* app = new App(hInst);
    if (!app->Create()) {
        ShowErrorBox(L"窗口创建失败", kAppTitle);
        return 1;
    }
    return app->Run();
}

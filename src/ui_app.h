// ui_app.h - App 主窗口类声明
#pragma once

#include "common.h"
#include "config.h"
#include "deploy.h"
#include "history.h"
#include "ui_theme.h"

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

using namespace ui;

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

// ui_theme.h - 共享的 UI 常量、颜色和轻量数据结构
#pragma once

#include "common.h"
#include "history.h"

#include <string>
#include <vector>

namespace ui {

inline const wchar_t* kMainClass = L"AgentLocalDeployMain";
inline const wchar_t* kPanelClass = L"AgentLocalDeployPanel";
inline const wchar_t* kProgressClass = L"AgentLocalDeployProgress";
inline const wchar_t* kSidebarClass = L"AgentLocalDeploySidebar";
inline const wchar_t* kChatMainClass = L"AgentLocalDeployChatMain";
inline const wchar_t* kChatViewClass = L"AgentLocalDeployChatView";
inline const wchar_t* kCopyTipClass = L"AgentLocalDeployCopyTip";

inline constexpr UINT kTaskMsg = WM_APP + 1;
inline constexpr UINT kProgressSet = WM_APP + 20;
inline constexpr UINT kProgressMarquee = WM_APP + 21;
inline constexpr UINT_PTR kSidebarTimer = 1;
inline constexpr UINT_PTR kHoverTimer = 2;
inline constexpr UINT_PTR kHoverPollTimer = 3;
inline constexpr UINT_PTR kSidebarHoverTimer = 4;
inline constexpr UINT_PTR kSidebarCollapseTimer = 5;
inline constexpr UINT_PTR kSearchAnimTimer = 6;
inline constexpr UINT_PTR kDragHoldTimer = 7;
inline constexpr UINT_PTR kMenuHoverTimer = 8;

inline const wchar_t* kFontFace = L"Microsoft YaHei UI";

inline const COLORREF kBg = RGB(0xf1, 0xf3, 0xf6);
inline const COLORREF kCard = RGB(0xff, 0xff, 0xff);
inline const COLORREF kBorder = RGB(0xe2, 0xe6, 0xed);
inline const COLORREF kText = RGB(0x1a, 0x1d, 0x21);
inline const COLORREF kBody = RGB(0x3d, 0x44, 0x4d);
inline const COLORREF kMuted = RGB(0x8a, 0x91, 0x9c);
inline const COLORREF kAccent = RGB(0x3b, 0x6c, 0xf5);
inline const COLORREF kAccentD = RGB(0x2f, 0x58, 0xcc);
inline const COLORREF kOk = RGB(0x15, 0x93, 0x5b);
inline const COLORREF kWarn = RGB(0xb5, 0x6a, 0x09);
inline const COLORREF kErr = RGB(0xc0, 0x39, 0x2b);
inline const COLORREF kBadgeBg = RGB(0xee, 0xf3, 0xff);
inline const COLORREF kInputBg = RGB(0xfb, 0xfc, 0xfd);
inline const COLORREF kTabBg = RGB(0xe6, 0xea, 0xf1);
inline const COLORREF kTabFg = RGB(0x77, 0x80, 0x8c);
inline const COLORREF kChatBg = RGB(0xfb, 0xfb, 0xfc);
inline const COLORREF kSidebarBg = RGB(0xfa, 0xfb, 0xfc);
inline const COLORREF kHoverBg = RGB(0xf0, 0xf2, 0xf6);
inline const COLORREF kTrough = RGB(0xe7, 0xeb, 0xf2);
inline const COLORREF kThink = RGB(0x9a, 0xa2, 0xad);
inline const COLORREF kUserBg = RGB(0xee, 0xf4, 0xff);
inline const COLORREF kCheckBorder = RGB(0xc6, 0xcc, 0xd6);

enum ControlId {
    ID_TAB = 1000,
    ID_BTN_DEPLOY = 1001,
    ID_BTN_STOP,
    ID_BTN_OPEN_MODELS,
    ID_BTN_OPEN_LOG,
    ID_BTN_DEPLOY_REFRESH,
    ID_CMB_MODEL,
    ID_CHK_OFFICIAL,
    ID_CMB_CHAT_MODEL,
    ID_BTN_REFRESH,
    ID_BTN_NEW,
    ID_CHK_THINK,
    ID_BTN_SEND,
    ID_BTN_HISTORY,
    ID_BTN_HIST_CLOSE,
    ID_BTN_HIST_OPEN,
    ID_BTN_HIST_DEL,
    ID_BTN_HIST_CLEAR,
    ID_CHK_HIST_SAVE,
    ID_LST_HISTORY,
};

struct PanelStyle {
    COLORREF bg;
    bool border;
};

struct ButtonInfo {
    int kind = 0;
    COLORREF parentBg = kBg;
};

struct CharFmt {
    COLORREF color = kBody;
    COLORREF back = RGB(0, 0, 0);
    bool hasBack = false;
    bool bold = false;
    bool italic = false;
    bool strike = false;
    const wchar_t* face = kFontFace;
    int pt = 10;
};

struct ParaFmt {
    int left = 0;
    int right = 0;
    int before = 0;
    int after = 0;
};

struct MdSpan {
    std::wstring text;
    bool bold = false;
    bool italic = false;
    bool code = false;
    bool strike = false;
    bool muted = false;
    bool math = false;
};

struct ProgressState {
    int pct = 0;
    bool marquee = false;
    int phase = 0;
};

struct PromptState {
    std::wstring* out = nullptr;
    bool* ok = nullptr;
    HWND edit = nullptr;
};

struct ChatViewItem {
    struct Segment {
        HWND rich = nullptr;
        bool code = false;
        int height = 0;
    };
    bool user = false;
    std::wstring text;
    std::wstring model;
    std::wstring thinking;
    int64_t ts = 0;
    HWND rich = nullptr;
    std::vector<Segment> segments;
    int y = 0;
    int height = 0;
    RECT bubble{};
    RECT copy{};
    RECT icon{};
};

struct Workspace {
    fs::path path;
    std::wstring name;
    HistoryStore store;
    bool missing = false;
};

}  // namespace ui

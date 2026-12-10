// ui.cpp - Win32 界面（对应新版 Python 卡片式 UI）
#include "ui.h"

#include "agent.h"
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

namespace {

const wchar_t* kMainClass = L"AgentLocalDeployMain";
const wchar_t* kPanelClass = L"AgentLocalDeployPanel";
const wchar_t* kProgressClass = L"AgentLocalDeployProgress";
const wchar_t* kSidebarClass = L"AgentLocalDeploySidebar";
const wchar_t* kChatMainClass = L"AgentLocalDeployChatMain";
const wchar_t* kChatViewClass = L"AgentLocalDeployChatView";
const wchar_t* kCopyTipClass = L"AgentLocalDeployCopyTip";
const UINT kTaskMsg = WM_APP + 1;
const UINT kProgressSet = WM_APP + 20;
const UINT kProgressMarquee = WM_APP + 21;
const UINT_PTR kSidebarTimer = 1;
const UINT_PTR kHoverTimer = 2;
const UINT_PTR kHoverPollTimer = 3;
const UINT_PTR kSidebarHoverTimer = 4;
const UINT_PTR kSidebarCollapseTimer = 5;
const UINT_PTR kSearchAnimTimer = 6;
const UINT_PTR kDragHoldTimer = 7;
const UINT_PTR kMenuHoverTimer = 8;


const wchar_t* kFontFace = L"Microsoft YaHei UI";

// 配色（与 Python 版一致）
const COLORREF kBg = RGB(0xf1, 0xf3, 0xf6);
const COLORREF kCard = RGB(0xff, 0xff, 0xff);
const COLORREF kBorder = RGB(0xe2, 0xe6, 0xed);
const COLORREF kText = RGB(0x1a, 0x1d, 0x21);
const COLORREF kBody = RGB(0x3d, 0x44, 0x4d);
const COLORREF kMuted = RGB(0x8a, 0x91, 0x9c);
const COLORREF kAccent = RGB(0x3b, 0x6c, 0xf5);
const COLORREF kAccentD = RGB(0x2f, 0x58, 0xcc);
const COLORREF kOk = RGB(0x15, 0x93, 0x5b);
const COLORREF kWarn = RGB(0xb5, 0x6a, 0x09);
const COLORREF kErr = RGB(0xc0, 0x39, 0x2b);
const COLORREF kBadgeBg = RGB(0xee, 0xf3, 0xff);
const COLORREF kInputBg = RGB(0xfb, 0xfc, 0xfd);
const COLORREF kTabBg = RGB(0xe6, 0xea, 0xf1);
const COLORREF kTabFg = RGB(0x77, 0x80, 0x8c);
const COLORREF kChatBg = RGB(0xfb, 0xfb, 0xfc);
const COLORREF kSidebarBg = RGB(0xfa, 0xfb, 0xfc);
const COLORREF kHoverBg = RGB(0xf0, 0xf2, 0xf6);
const COLORREF kTrough = RGB(0xe7, 0xeb, 0xf2);
const COLORREF kThink = RGB(0x9a, 0xa2, 0xad);
const COLORREF kUserBg = RGB(0xee, 0xf4, 0xff);
const COLORREF kCheckBorder = RGB(0xc6, 0xcc, 0xd6);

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
    int kind = 0;  // 0 次要按钮, 1 主按钮, 2 复选框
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

// ---------------------------------------------------------------- Markdown
struct MdSpan {
    std::wstring text;
    bool bold = false;
    bool italic = false;
    bool code = false;
    bool strike = false;
    bool muted = false;
    bool math = false;
};

void AddMdSpan(std::vector<MdSpan>& out, const std::wstring& text, bool bold, bool italic,
               bool code, bool strike, bool muted = false, bool math = false) {
    if (text.empty()) return;
    if (!out.empty() && !code && !muted && !math) {
        MdSpan& b = out.back();
        if (b.bold == bold && b.italic == italic && b.strike == strike && !b.code && !b.muted &&
            !b.math) {
            b.text += text;
            return;
        }
    }
    MdSpan s;
    s.text = text;
    s.bold = bold;
    s.italic = italic;
    s.code = code;
    s.strike = strike;
    s.muted = muted;
    s.math = math;
    out.push_back(std::move(s));
}

bool IsWordChar(wchar_t c) { return iswalnum(c) != 0 || c == L'_'; }

// ---------------------------------------------------------------- LaTeX 符号
// 只做符号级转换：命令 → Unicode 数学符号，上下标 → Unicode 上下标字符。
// 不追求完整排版（分式/根式用线性写法）。
const std::map<std::wstring, std::wstring>& LatexSymbols() {
    static const std::map<std::wstring, std::wstring> m = {
        {L"alpha", L"α"},       {L"beta", L"β"},        {L"gamma", L"γ"},
        {L"delta", L"δ"},       {L"epsilon", L"ε"},     {L"varepsilon", L"ε"},
        {L"zeta", L"ζ"},        {L"eta", L"η"},         {L"theta", L"θ"},
        {L"vartheta", L"ϑ"},    {L"iota", L"ι"},        {L"kappa", L"κ"},
        {L"lambda", L"λ"},      {L"mu", L"μ"},          {L"nu", L"ν"},
        {L"xi", L"ξ"},          {L"pi", L"π"},          {L"varpi", L"ϖ"},
        {L"rho", L"ρ"},         {L"varrho", L"ϱ"},      {L"sigma", L"σ"},
        {L"varsigma", L"ς"},    {L"tau", L"τ"},         {L"upsilon", L"υ"},
        {L"phi", L"φ"},         {L"varphi", L"ϕ"},      {L"chi", L"χ"},
        {L"psi", L"ψ"},         {L"omega", L"ω"},
        {L"Gamma", L"Γ"},       {L"Delta", L"Δ"},       {L"Theta", L"Θ"},
        {L"Lambda", L"Λ"},      {L"Xi", L"Ξ"},          {L"Pi", L"Π"},
        {L"Sigma", L"Σ"},       {L"Upsilon", L"Υ"},     {L"Phi", L"Φ"},
        {L"Psi", L"Ψ"},         {L"Omega", L"Ω"},
        {L"times", L"×"},       {L"div", L"÷"},         {L"pm", L"±"},
        {L"mp", L"∓"},          {L"cdot", L"·"},        {L"ast", L"∗"},
        {L"le", L"≤"},          {L"leq", L"≤"},         {L"ge", L"≥"},
        {L"geq", L"≥"},         {L"ne", L"≠"},          {L"neq", L"≠"},
        {L"approx", L"≈"},      {L"equiv", L"≡"},       {L"sim", L"∼"},
        {L"propto", L"∝"},      {L"infty", L"∞"},
        {L"sum", L"∑"},         {L"prod", L"∏"},        {L"int", L"∫"},
        {L"iint", L"∬"},        {L"iiint", L"∭"},       {L"oint", L"∮"},
        {L"partial", L"∂"},     {L"nabla", L"∇"},       {L"forall", L"∀"},
        {L"exists", L"∃"},      {L"nexists", L"∄"},
        {L"in", L"∈"},          {L"notin", L"∉"},       {L"ni", L"∋"},
        {L"subset", L"⊂"},      {L"subseteq", L"⊆"},    {L"supset", L"⊃"},
        {L"supseteq", L"⊇"},    {L"cup", L"∪"},         {L"cap", L"∩"},
        {L"setminus", L"∖"},    {L"emptyset", L"∅"},    {L"varnothing", L"∅"},
        {L"to", L"→"},          {L"rightarrow", L"→"}, {L"leftarrow", L"←"},
        {L"leftrightarrow", L"↔"}, {L"Rightarrow", L"⇒"}, {L"Leftarrow", L"⇐"},
        {L"Leftrightarrow", L"⇔"}, {L"mapsto", L"↦"},  {L"uparrow", L"↑"},
        {L"downarrow", L"↓"},   {L"updownarrow", L"↕"},
        {L"cdots", L"⋯"},       {L"ldots", L"…"},       {L"dots", L"…"},
        {L"vdots", L"⋮"},       {L"ddots", L"⋱"},
        {L"angle", L"∠"},       {L"perp", L"⊥"},        {L"parallel", L"∥"},
        {L"circ", L"∘"},        {L"degree", L"°"},      {L"prime", L"′"},
        {L"doubleprime", L"″"}, {L"star", L"⋆"},        {L"bullet", L"•"},
        {L"oplus", L"⊕"},       {L"otimes", L"⊗"},      {L"odot", L"⊙"},
        {L"langle", L"⟨"},      {L"rangle", L"⟩"},      {L"lceil", L"⌈"},
        {L"rceil", L"⌉"},       {L"lfloor", L"⌊"},      {L"rfloor", L"⌋"},
        {L"sin", L"sin"},       {L"cos", L"cos"},       {L"tan", L"tan"},
        {L"cot", L"cot"},       {L"sec", L"sec"},       {L"csc", L"csc"},
        {L"log", L"log"},       {L"ln", L"ln"},         {L"exp", L"exp"},
        {L"lim", L"lim"},       {L"max", L"max"},       {L"min", L"min"},
        {L"arg", L"arg"},       {L"det", L"det"},       {L"gcd", L"gcd"},
    };
    return m;
}

bool ReadLatexGroup(const std::wstring& s, size_t& i, std::wstring& out) {
    if (i >= s.size() || s[i] != L'{') return false;
    int depth = 0;
    size_t start = i + 1;
    for (size_t j = i; j < s.size(); ++j) {
        if (s[j] == L'{') {
            ++depth;
        } else if (s[j] == L'}') {
            --depth;
            if (depth == 0) {
                out = s.substr(start, j - start);
                i = j + 1;
                return true;
            }
        }
    }
    return false;
}

wchar_t ScriptChar(wchar_t c, bool sup) {
    if (sup) {
        switch (c) {
            case L'0': return L'⁰'; case L'1': return L'¹'; case L'2': return L'²';
            case L'3': return L'³'; case L'4': return L'⁴'; case L'5': return L'⁵';
            case L'6': return L'⁶'; case L'7': return L'⁷'; case L'8': return L'⁸';
            case L'9': return L'⁹'; case L'+': return L'⁺'; case L'-': return L'⁻';
            case L'=': return L'⁼'; case L'(': return L'⁽'; case L')': return L'⁾';
            case L'a': return L'ᵃ'; case L'b': return L'ᵇ'; case L'c': return L'ᶜ';
            case L'd': return L'ᵈ'; case L'e': return L'ᵉ'; case L'f': return L'ᶠ';
            case L'g': return L'ᵍ'; case L'h': return L'ʰ'; case L'i': return L'ⁱ';
            case L'j': return L'ʲ'; case L'k': return L'ᵏ'; case L'l': return L'ˡ';
            case L'm': return L'ᵐ'; case L'n': return L'ⁿ'; case L'o': return L'ᵒ';
            case L'p': return L'ᵖ'; case L'r': return L'ʳ'; case L's': return L'ˢ';
            case L't': return L'ᵗ'; case L'u': return L'ᵘ'; case L'v': return L'ᵛ';
            case L'w': return L'ʷ'; case L'x': return L'ˣ'; case L'y': return L'ʸ';
            case L'z': return L'ᶻ'; default: return 0;
        }
    }
    switch (c) {
        case L'0': return L'₀'; case L'1': return L'₁'; case L'2': return L'₂';
        case L'3': return L'₃'; case L'4': return L'₄'; case L'5': return L'₅';
        case L'6': return L'₆'; case L'7': return L'₇'; case L'8': return L'₈';
        case L'9': return L'₉'; case L'+': return L'₊'; case L'-': return L'₋';
        case L'=': return L'₌'; case L'(': return L'₍'; case L')': return L'₎';
        case L'a': return L'ₐ'; case L'e': return L'ₑ'; case L'h': return L'ₕ';
        case L'i': return L'ᵢ'; case L'j': return L'ⱼ'; case L'k': return L'ₖ';
        case L'l': return L'ₗ'; case L'm': return L'ₘ'; case L'n': return L'ₙ';
        case L'o': return L'ₒ'; case L'p': return L'ₚ'; case L'r': return L'ᵣ';
        case L's': return L'ₛ'; case L't': return L'ₜ'; case L'u': return L'ᵤ';
        case L'v': return L'ᵥ'; case L'x': return L'ₓ'; default: return 0;
    }
}

std::wstring LatexToUnicode(const std::wstring& src) {
    std::wstring out;
    size_t i = 0;
    while (i < src.size()) {
        wchar_t c = src[i];
        if (c == L'\\') {
            size_t j = i + 1;
            if (j >= src.size()) break;
            if (!iswalpha(src[j])) {
                wchar_t d = src[j];
                if (d == L',') out += L"\u2009";
                else if (d == L';') out += L"\u2005";
                else if (d == L' ') out += L' ';
                else if (d == L'\\') out += L'\n';
                else if (d != L'!') out += d;
                i = j + 1;
                continue;
            }
            size_t k = j;
            while (k < src.size() && iswalpha(src[k])) ++k;
            std::wstring cmd = src.substr(j, k - j);
            i = k;

            auto readArg = [&](std::wstring& g) -> bool {
                size_t p = i;
                while (p < src.size() && iswspace(src[p])) ++p;
                if (p < src.size() && src[p] == L'{') {
                    i = p;
                    return ReadLatexGroup(src, i, g);
                }
                if (p < src.size() && src[p] != L'}') {
                    g = src.substr(p, 1);
                    i = p + 1;
                    return true;
                }
                return false;
            };

            if (cmd == L"frac") {
                std::wstring a, b;
                if (readArg(a) && readArg(b)) {
                    out += L"(" + LatexToUnicode(a) + L")/(" + LatexToUnicode(b) + L")";
                }
                continue;
            }
            if (cmd == L"sqrt") {
                std::wstring idx, a;
                if (i < src.size() && src[i] == L'[') {
                    size_t rb = src.find(L']', i + 1);
                    if (rb != std::wstring::npos) {
                        idx = src.substr(i + 1, rb - i - 1);
                        i = rb + 1;
                    }
                }
                if (readArg(a)) {
                    std::wstring body = LatexToUnicode(a);
                    out += (idx.empty() ? L"√" : LatexToUnicode(idx) + L"√") + L"(" + body + L")";
                }
                continue;
            }
            if (cmd == L"text" || cmd == L"mathrm" || cmd == L"mathbf" || cmd == L"mathit" ||
                cmd == L"textbf" || cmd == L"textit" || cmd == L"operatorname") {
                std::wstring a;
                if (readArg(a)) out += a;
                continue;
            }
            if (cmd == L"mathbb") {
                std::wstring a;
                if (readArg(a)) {
                    if (a == L"R") out += L"ℝ";
                    else if (a == L"N") out += L"ℕ";
                    else if (a == L"Z") out += L"ℤ";
                    else if (a == L"Q") out += L"ℚ";
                    else if (a == L"C") out += L"ℂ";
                    else out += a;
                }
                continue;
            }
            if (cmd == L"vec" || cmd == L"hat" || cmd == L"bar" || cmd == L"dot" ||
                cmd == L"ddot" || cmd == L"overline") {
                std::wstring a;
                if (readArg(a)) {
                    std::wstring body = LatexToUnicode(a);
                    wchar_t mark = L'\u0304';
                    if (cmd == L"vec") mark = L'\u20D7';
                    else if (cmd == L"hat") mark = L'\u0302';
                    else if (cmd == L"dot") mark = L'\u0307';
                    else if (cmd == L"ddot") mark = L'\u0308';
                    else if (cmd == L"overline") mark = L'\u0305';
                    if (cmd == L"overline") {
                        for (wchar_t ch : body) {
                            out += ch;
                            out += mark;
                        }
                    } else {
                        out += body;
                        out += mark;
                    }
                }
                continue;
            }
            if (cmd == L"left" || cmd == L"right" || cmd == L"big" || cmd == L"Big" ||
                cmd == L"bigg" || cmd == L"Bigg" || cmd == L"displaystyle" ||
                cmd == L"textstyle" || cmd == L"limits" || cmd == L"nolimits") {
                continue;
            }
            if (cmd == L"quad") { out += L"\u2003"; continue; }
            if (cmd == L"qquad") { out += L"\u2003\u2003"; continue; }
            auto it = LatexSymbols().find(cmd);
            if (it != LatexSymbols().end()) out += it->second;
            else out += cmd;
            continue;
        }
        if (c == L'^' || c == L'_') {
            bool sup = (c == L'^');
            ++i;
            std::wstring g;
            if (i < src.size() && src[i] == L'{') {
                ReadLatexGroup(src, i, g);
            } else if (i < src.size() && src[i] == L'\\') {
                size_t k = i + 1;
                while (k < src.size() && iswalpha(src[k])) ++k;
                g = src.substr(i, k - i);
                i = k;
            } else if (i < src.size() && src[i] != L'}' && src[i] != L' ') {
                g = src.substr(i, 1);
                ++i;
            }
            std::wstring conv = LatexToUnicode(g);
            std::wstring mapped;
            bool ok = !conv.empty();
            for (wchar_t ch : conv) {
                wchar_t m = ScriptChar(ch, sup);
                if (!m) {
                    ok = false;
                    break;
                }
                mapped += m;
            }
            if (ok) {
                out += mapped;
            } else {
                out += sup ? L"^" : L"_";
                if (conv.size() > 1) out += L"(" + conv + L")";
                else out += conv;
            }
            continue;
        }
        if (c == L'{' || c == L'}') {
            ++i;
            continue;
        }
        out += c;
        ++i;
    }
    return out;
}

// 解析行内 Markdown：**粗体**、*斜体*、`代码`、~~删除线~~、[文字](链接)
void ParseMdInline(const std::wstring& s, bool bold, bool italic, std::vector<MdSpan>& out,
                   int depth) {
    if (depth > 6) {
        AddMdSpan(out, s, bold, italic, false, false);
        return;
    }
    size_t i = 0;
    while (i < s.size()) {
        wchar_t c = s[i];
        if (c == L'\\' && i + 1 < s.size() && (s[i + 1] == L'(' || s[i + 1] == L'[')) {
            wchar_t close = (s[i + 1] == L'(') ? L')' : L']';
            std::wstring end = std::wstring(L"\\") + close;
            size_t j = s.find(end, i + 2);
            if (j != std::wstring::npos) {
                AddMdSpan(out, LatexToUnicode(s.substr(i + 2, j - i - 2)), bold, italic, false,
                          false, false, true);
                i = j + 2;
                continue;
            }
        }
        if (c == L'$') {
            bool display = (i + 1 < s.size() && s[i + 1] == L'$');
            size_t start = i + (display ? 2 : 1);
            std::wstring close = display ? L"$$" : L"$";
            size_t j = s.find(close, start);
            bool ok = (j != std::wstring::npos && j > start);
            if (ok && !display) {
                ok = !iswspace(s[start]) && !iswspace(s[j - 1]);
            }
            if (ok) {
                AddMdSpan(out, LatexToUnicode(s.substr(start, j - start)), bold, italic, false,
                          false, false, true);
                i = j + close.size();
                continue;
            }
        }
        if (c == L'\\' && i + 1 < s.size()) {
            AddMdSpan(out, s.substr(i + 1, 1), bold, italic, false, false);
            i += 2;
            continue;
        }
        if (c == L'`') {
            size_t j = s.find(L'`', i + 1);
            if (j != std::wstring::npos) {
                AddMdSpan(out, s.substr(i + 1, j - i - 1), bold, italic, true, false);
                i = j + 1;
                continue;
            }
        }
        if (c == L'*' && i + 1 < s.size() && s[i + 1] == L'*') {
            size_t j = s.find(L"**", i + 2);
            if (j != std::wstring::npos) {
                ParseMdInline(s.substr(i + 2, j - i - 2), true, italic, out, depth + 1);
                i = j + 2;
                continue;
            }
        }
        if (c == L'_' && i + 1 < s.size() && s[i + 1] == L'_') {
            size_t j = s.find(L"__", i + 2);
            if (j != std::wstring::npos) {
                ParseMdInline(s.substr(i + 2, j - i - 2), true, italic, out, depth + 1);
                i = j + 2;
                continue;
            }
        }
        if (c == L'~' && i + 1 < s.size() && s[i + 1] == L'~') {
            size_t j = s.find(L"~~", i + 2);
            if (j != std::wstring::npos) {
                AddMdSpan(out, s.substr(i + 2, j - i - 2), bold, italic, false, true);
                i = j + 2;
                continue;
            }
        }
        if (c == L'*') {
            size_t j = s.find(L'*', i + 1);
            if (j != std::wstring::npos && j > i + 1) {
                ParseMdInline(s.substr(i + 1, j - i - 1), bold, true, out, depth + 1);
                i = j + 1;
                continue;
            }
        }
        if (c == L'_') {
            bool leftOk = (i == 0 || !IsWordChar(s[i - 1]));
            bool rightOk = (i + 1 < s.size() && !iswspace(s[i + 1]));
            if (leftOk && rightOk) {
                size_t j = s.find(L'_', i + 1);
                if (j != std::wstring::npos && j > i + 1) {
                    bool closeOk = (j + 1 >= s.size() || !IsWordChar(s[j + 1]));
                    if (closeOk) {
                        ParseMdInline(s.substr(i + 1, j - i - 1), bold, true, out, depth + 1);
                        i = j + 1;
                        continue;
                    }
                }
            }
        }
        if (c == L'[') {
            size_t rb = s.find(L"](", i + 1);
            if (rb != std::wstring::npos) {
                size_t rp = s.find(L')', rb + 2);
                if (rp != std::wstring::npos) {
                    ParseMdInline(s.substr(i + 1, rb - i - 1), bold, italic, out, depth + 1);
                    AddMdSpan(out, L" (" + s.substr(rb + 2, rp - rb - 2) + L")", false, false,
                              false, false, true);
                    i = rp + 1;
                    continue;
                }
            }
        }
        size_t j = i + 1;
        while (j < s.size()) {
            wchar_t d = s[j];
            if (d == L'\\' || d == L'`' || d == L'*' || d == L'_' || d == L'~' || d == L'[' ||
                d == L'$')
                break;
            ++j;
        }
        AddMdSpan(out, s.substr(i, j - i), bold, italic, false, false);
        i = j;
    }
}

HBRUSH Brush(COLORREF c) {
    static std::map<COLORREF, HBRUSH> cache;
    auto it = cache.find(c);
    if (it != cache.end()) return it->second;
    HBRUSH b = CreateSolidBrush(c);
    cache[c] = b;
    return b;
}

void Fill(HDC dc, const RECT& rc, COLORREF c) { FillRect(dc, &rc, Brush(c)); }

void FillRound(HDC dc, const RECT& rc, int radius, COLORREF c) {
    HGDIOBJ oldBrush = SelectObject(dc, Brush(c));
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
}

void StrokeRound(HDC dc, const RECT& rc, int radius, COLORREF c, int width = 1) {
    HPEN pen = CreatePen(PS_SOLID, width, c);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void TextLine(HDC dc, const std::wstring& text, RECT rc, HFONT font, COLORREF color,
              UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    HGDIOBJ old = SelectObject(dc, font);
    DrawTextW(dc, text.c_str(), (int)text.size(), &rc, flags | DT_NOPREFIX);
    SelectObject(dc, old);
}

void FolderIcon(HDC dc, int x, int y, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    MoveToEx(dc, x, y + 3, nullptr);
    LineTo(dc, x + 3, y + 1);
    LineTo(dc, x + 7, y + 1);
    LineTo(dc, x + 8, y + 3);
    LineTo(dc, x + 13, y + 3);
    LineTo(dc, x + 13, y + 11);
    LineTo(dc, x, y + 11);
    LineTo(dc, x, y + 3);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void DrawBitmapFit(HDC dc, HBITMAP bmp, int x, int y, int w, int h) {
    if (!bmp) return;
    BITMAP bm{};
    if (!GetObjectW(bmp, sizeof(bm), &bm)) return;
    HDC mem = CreateCompatibleDC(dc);
    if (!mem) return;
    HGDIOBJ old = SelectObject(mem, bmp);
    SetStretchBltMode(dc, HALFTONE);
    StretchBlt(dc, x, y, w, h, mem, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
}

void DrawBitmapTransparent(HDC dc, HBITMAP bmp, int x, int y, int w, int h) {
    if (!bmp) return;
    BITMAP bm{};
    if (!GetObjectW(bmp, sizeof(bm), &bm)) return;
    HDC mem = CreateCompatibleDC(dc);
    if (!mem) return;
    HGDIOBJ old = SelectObject(mem, bmp);
    SetStretchBltMode(dc, HALFTONE);
    TransparentBlt(dc, x, y, w, h, mem, 0, 0, bm.bmWidth, bm.bmHeight, RGB(255, 255, 255));
    SelectObject(mem, old);
    DeleteDC(mem);
}

bool LoadJpegResource(HINSTANCE inst, const wchar_t* name, HBITMAP* out) {
    if (!out) return false;
    HRSRC res = FindResourceW(inst, name, RT_RCDATA);
    if (!res) return false;
    DWORD size = SizeofResource(inst, res);
    HGLOBAL loaded = LoadResource(inst, res);
    if (!loaded || !size) return false;
    void* data = LockResource(loaded);
    if (!data) return false;

    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    HBITMAP result = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) hr = factory->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromMemory((BYTE*)data, size);
    if (SUCCEEDED(hr))
        hr = factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand,
                                              &decoder);
    if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
    if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr))
        hr = converter->Initialize(frame, GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone,
                                   nullptr, 0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr)) {
        UINT w = 0, h = 0;
        hr = converter->GetSize(&w, &h);
        if (SUCCEEDED(hr) && w > 0 && h > 0) {
            int stride = ((int)w * 3 + 3) & ~3;
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = (LONG)w;
            bi.bmiHeader.biHeight = -(LONG)h;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 24;
            bi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            result = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (result && bits) {
                hr = converter->CopyPixels(nullptr, (UINT)stride, (UINT)(stride * h),
                                           (BYTE*)bits);
                if (FAILED(hr)) {
                    DeleteObject(result);
                    result = nullptr;
                }
            } else {
                if (result) DeleteObject(result);
                result = nullptr;
            }
        }
    }
    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (stream) stream->Release();
    if (factory) factory->Release();
    *out = result;
    return result != nullptr;
}

// 4x 超采样绘制发送按钮，避免 GDI 圆/箭头的锯齿。
void DrawSendButton(HDC dc, const RECT& rc, COLORREF color, bool stop) {
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;
    const int ss = 4;
    int W = w * ss, H = h * ss;

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC mem = CreateCompatibleDC(dc);
    if (!mem) return;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp) {
        DeleteDC(mem);
        return;
    }
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    RECT all{0, 0, W, H};
    FillRect(mem, &all, (HBRUSH)GetStockObject(WHITE_BRUSH));

    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ oldBrush = SelectObject(mem, brush);
    HGDIOBJ oldPen = SelectObject(mem, GetStockObject(NULL_PEN));
    Ellipse(mem, 0, 0, W, H);

    if (stop) {
        double side = W * 0.34;
        int left = (int)((W - side) / 2.0);
        int top = (int)((H - side) / 2.0);
        int right = (int)(left + side);
        int bottom = (int)(top + side);
        HGDIOBJ white = SelectObject(mem, GetStockObject(WHITE_BRUSH));
        RoundRect(mem, left, top, right, bottom, (int)(side * 0.24), (int)(side * 0.24));
        SelectObject(mem, white);
    } else {
        double cx = W / 2.0, cy = H / 2.0;
        double d = (double)W;
        double top = cy - d * 0.165;
        double headY = cy - d * 0.011;
        double bottom = cy + d * 0.1575;
        double headHalf = d * 0.145;

        LOGBRUSH lb{BS_SOLID, RGB(255, 255, 255), 0};
        int penW = std::max(2, (int)(d * 0.082));
        HPEN arrowPen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                                     penW, &lb, 0, nullptr);
        if (arrowPen) {
            HGDIOBJ oldArrowPen = SelectObject(mem, arrowPen);
            POINT chevron[3] = {
                {(LONG)(cx - headHalf), (LONG)headY},
                {(LONG)cx, (LONG)top},
                {(LONG)(cx + headHalf), (LONG)headY},
            };
            Polyline(mem, chevron, 3);
            MoveToEx(mem, (int)cx, (int)top, nullptr);
            LineTo(mem, (int)cx, (int)bottom);
            SelectObject(mem, oldArrowPen);
            DeleteObject(arrowPen);
        }
    }

    SelectObject(mem, oldPen);
    SelectObject(mem, oldBrush);
    DeleteObject(brush);

    SetStretchBltMode(dc, HALFTONE);
    StretchBlt(dc, rc.left, rc.top, w, h, mem, 0, 0, W, H, SRCCOPY);

    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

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

struct ProgressState {
    int pct = 0;
    bool marquee = false;
    int phase = 0;
};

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

struct PromptState {
    std::wstring* out = nullptr;
    bool* ok = nullptr;
    HWND edit = nullptr;
};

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

void App::LayoutChatFull(int w, int h) {
    int margin = S(5);
    int sideW = S(270);
    SetWindowPos(sidebar_, nullptr, margin, 0, sideW, h, SWP_NOZORDER);
    LayoutSearchEdit();
    SetWindowPos(main_, nullptr, margin + sideW, 0, w - margin - sideW, h, SWP_NOZORDER);

    int mw = w - margin - sideW;
    int inputW = mw - S(100);
    if (inputW < S(420)) inputW = std::max(S(300), mw - S(20));
    int inputH = S(106);
    int ix = S(50);
    int iy = h - inputH - S(40);
    inputRect_ = RECT{ix, iy, ix + inputW, iy + inputH};

    SetWindowPos(input_, nullptr, ix + S(20), iy + S(12), inputW - S(40), S(40),
                 SWP_NOZORDER);
    {
        RECT er{};
        GetClientRect(input_, &er);
        RECT fmt{S(14), S(3), er.right - S(14), er.bottom - S(2)};
        SendMessageW(input_, EM_SETRECT, 0, (LPARAM)&fmt);
    }
    SetWindowPos(chatView_, nullptr, ix, S(56), inputW,
                 std::max(S(120), iy - S(70)), SWP_NOZORDER);
    LayoutChatItems();
}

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

void App::EnsureWsAnim() {
    size_t n = workspaces_.size();
    if (wsCollapsed_.size() != n) wsCollapsed_.resize(n, false);
    if (wsAnim_.size() != n) wsAnim_.resize(n, 1.0f);
}

void App::PaintSidebar(HDC dc, const RECT& rc) {
    Fill(dc, rc, kSidebarBg);
    Fill(dc, RECT{rc.right - 1, 0, rc.right, rc.bottom}, RGB(0xe8, 0xea, 0xee));

    if (logoSide_) {
        DrawBitmapFit(dc, logoSide_, S(16), S(18), S(190), S(48));
        sbLogo_ = RECT{S(8), S(8), S(214), S(76)};
    } else {
        TextLine(dc, L"HFSDR.CN", RECT{S(18), S(18), rc.right - S(16), S(66)}, f16b_, kText);
        sbLogo_ = RECT{S(8), S(8), rc.right - S(8), S(76)};
    }

    int w = rc.right;
    RECT nr{S(16), S(80), w - S(16), S(118)};
    FillRound(dc, nr, S(9), kCard);
    StrokeRound(dc, nr, S(9), RGB(0xe1, 0xe4, 0xe9));
    TextLine(dc, L"＋  新会话", nr, f10_, kBody, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    sbNew_ = nr;

    RECT ar{S(16), S(132), w - S(16), S(160)};
    Ellipse(dc, S(22), S(140), S(34), S(152));
    TextLine(dc, L"自动化任务", RECT{S(42), S(134), w - S(16), S(158)}, f9_, kMuted);
    sbAutomation_ = ar;

    int iconTop = S(177), iconH = S(22);
    int addX = w - S(16) - S(24);
    sbAdd_ = RECT{addX, iconTop, addX + S(24), iconTop + iconH};
    int viewX = addX - S(8) - S(22);
    sbSort_ = RECT{viewX, iconTop, viewX + S(22), iconTop + iconH};
    int searchX = viewX - S(8) - S(24);
    sbSearch_ = RECT{searchX, iconTop, searchX + S(24), iconTop + iconH};

    auto drawSideIcon = [&](const RECT& r, HBITMAP bmp, int index, int iw, int ih) {
        if (!bmp) return;
        int dx = r.left + (r.right - r.left - iw) / 2;
        int dy = r.top + (r.bottom - r.top - ih) / 2;
        if (hoverSideIcon_ == index) {
            HBITMAP hover = nullptr;
            int bl = 0, bt = 0, br = 0, bb = 0;
            if (index == 0) {
                hover = iconSearchHover_;
                bl = 10; bt = 12; br = 28; bb = 30;
            } else if (index == 1) {
                hover = iconViewHover_;
                bl = 11; bt = 14; br = 29; bb = 28;
            } else {
                hover = iconAddHover_;
                bl = 10; bt = 12; br = 30; bb = 30;
            }
            if (hover) {
                BITMAP bm{};
                if (GetObjectW(hover, sizeof(bm), &bm)) {
                    float s = std::min((float)iw / (br - bl), (float)ih / (bb - bt));
                    int dw = (int)std::lround(bm.bmWidth * s);
                    int dh = (int)std::lround(bm.bmHeight * s);
                    float innerCx = (bl + br) * 0.5f;
                    float innerCy = (bt + bb) * 0.5f;
                    int cx = r.left + (r.right - r.left) / 2;
                    int cy = r.top + (r.bottom - r.top) / 2;
                    int x = cx - (int)std::lround(innerCx * s);
                    int y = cy - (int)std::lround(innerCy * s);
                    DrawBitmapTransparent(dc, hover, x, y, dw, dh);
                    return;
                }
            }
        }
        DrawBitmapTransparent(dc, bmp, dx, dy, iw, ih);
    };

    if (searchOpen_ || searchAnim_ > 0.001f) {
        RECT pill = sbSearchInput_;
        if (pill.right <= pill.left) pill = sbSearch_;
        FillRound(dc, pill, S(16), kCard);
        StrokeRound(dc, pill, S(16), RGB(0xe3, 0xe6, 0xeb));
        if (iconSearch_) {
            DrawBitmapTransparent(dc, iconSearch_, pill.left + S(13),
                                  pill.top + (pill.bottom - pill.top - S(11)) / 2, S(12),
                                  S(11));
        }
        if (pill.right - pill.left > S(80)) {
            TextLine(dc, L"×", sbSearchClose_, f11b_, kMuted,
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    } else {
        TextLine(dc, L"工作区", RECT{S(18), S(178), w - S(112), S(200)}, f9b_, kMuted);
        drawSideIcon(sbSearch_, iconSearch_, 0, S(12), S(11));
        drawSideIcon(sbSort_, iconView_, 1, S(11), S(9));
        drawSideIcon(sbAdd_, iconAdd_, 2, S(12), S(11));
    }

    EnsureWsAnim();
    sbWs_.clear();
    sbSess_.clear();
    int y = S(210) - sidebarScroll_;
    for (size_t wi = 0; wi < workspaces_.size(); ++wi) {
        Workspace& ws = workspaces_[wi];
        std::vector<HistorySession*> ordered;
        if (!ws.missing) ordered = OrderedForWorkspace(wi);
        if (searchOpen_ && !searchQuery_.empty()) {
            ordered.erase(std::remove_if(ordered.begin(), ordered.end(),
                                         [&](HistorySession* s) { return !SessionMatches(*s); }),
                          ordered.end());
            if (ordered.empty()) continue;
        }
        bool flat = (groupMode_ == 2);
        bool selected = ((int)wi == currentWsIndex_);
        bool hoverWs = ((int)wi == hoverWsIndex_);
        bool collapsed = flat ? false : wsCollapsed_[wi];
        float anim = flat ? 1.0f : wsAnim_[wi];
        if (!flat) {
        RECT wr{S(10), y, w - S(10), y + S(28)};
        if (selected)
            FillRound(dc, wr, S(7), RGB(0xed, 0xf0, 0xf5));
        else if (hoverWs && sidebarHoverT_ > 0.01f) {
            int t = (int)(sidebarHoverT_ * 255.0f);
            FillRound(dc, wr, S(7),
                      RGB(255 - (255 - 0xf2) * t / 255, 255 - (255 - 0xf3) * t / 255,
                          255 - (255 - 0xf4) * t / 255));
        }

        int iconX = S(20);
        if (collapsed && folderTriangleRight_) {
            DrawBitmapTransparent(dc, folderTriangleRight_, iconX + S(7), y + S(8), S(9), S(12));
        } else if (hoverWs && folderTriangle_) {
            DrawBitmapTransparent(dc, folderTriangle_, iconX + S(6), y + S(10), S(12), S(9));
        } else if (folderBlue_ && folderGray_) {
            DrawBitmapTransparent(dc, selected ? folderBlue_ : folderGray_, iconX, y + S(4),
                                  S(23), S(21));
        } else {
            FolderIcon(dc, iconX, y + S(8), ws.missing ? kWarn : (selected ? kBody : kMuted));
        }
        TextLine(dc, ws.missing ? ws.name + L"（目录不存在）" : ws.name,
                 RECT{S(52), y, w - S(20), y + S(28)}, f10_,
                 ws.missing ? kWarn : (selected ? kText : kBody),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        sbWs_.push_back(SidebarWsHit{wr, ws.name, wi});
        y += S(31);
        }

        if (ws.missing) {
            y += S(6);
            continue;
        }
        int stride = S(29);
        int sessionsH = (int)ordered.size() * stride;
        int shownH = (int)(sessionsH * anim);
        if (anim > 0.001f && !ordered.empty()) {
            int drawY = y - (int)((1.0f - anim) * sessionsH);
            int saved = SaveDC(dc);
            IntersectClipRect(dc, 0, y, w, y + shownH);
            size_t sessIndex = sbSess_.size();
            for (HistorySession* s : ordered) {
                bool hoverSess = ((int)sessIndex == hoverSessIndex_);
                RECT rr{S(26), drawY, w - S(12), drawY + S(25)};
                if (dragging_ && s->id == dragId_) {
                    FillRound(dc, rr, S(7), RGB(0xe6, 0xee, 0xfc));
                } else if (s->id == currentSessionId_) {
                    FillRound(dc, rr, S(7), RGB(0xed, 0xf0, 0xf5));
                } else if (hoverSess && sidebarHoverT_ > 0.01f) {
                    int t = (int)(sidebarHoverT_ * 255.0f);
                    FillRound(dc, rr, S(7),
                              RGB(255 - (255 - 0xf2) * t / 255,
                                  255 - (255 - 0xf3) * t / 255,
                                  255 - (255 - 0xf4) * t / 255));
                }
                std::wstring title = s->title;
                if (title.size() > 14) title = title.substr(0, 14) + L"…";
                TextLine(dc, title, RECT{S(48), drawY, w - S(72), drawY + S(25)}, f9_,
                         s->id == currentSessionId_ ? kAccent : kMuted,
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                TextLine(dc, RelTime(s->updated),
                         RECT{w - S(68), drawY, w - S(16), drawY + S(25)}, f9_, kMuted,
                         DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                if (anim > 0.9f)
                    sbSess_.push_back(SidebarSessHit{rr, s->id, wi});
                ++sessIndex;
                drawY += stride;
            }
            RestoreDC(dc, saved);
            y += shownH;
        }
        y += S(8);
    }
    if (searchOpen_ && !searchQuery_.empty() && sbSess_.empty()) {
        TextLine(dc, L"没有找到相关对话", RECT{S(20), S(220), w - S(20), S(250)}, f9_, kMuted,
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    sidebarMaxScroll_ = std::max<int>(0, y - (rc.bottom - S(80)));
    if (sidebarScroll_ > sidebarMaxScroll_) sidebarScroll_ = sidebarMaxScroll_;
    if (sidebarScroll_ < 0) sidebarScroll_ = 0;
    if (workspaces_.empty()) {
        RECT er{S(16), S(214), w - S(16), S(244)};
        FillRound(dc, er, S(9), kCard);
        StrokeRound(dc, er, S(9), RGB(0xe1, 0xe4, 0xe9));
        TextLine(dc, L"＋ 添加工作区", er, f10_, kMuted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        sbAdd_ = er;
    }

    int by = rc.bottom - S(48);
    TextLine(dc, L"⚙  部署管理", RECT{S(22), by, w - S(16), by + S(24)}, f9_, kMuted);
    sbDeploy_ = RECT{S(14), by - S(2), w - S(14), by + S(26)};
    TextLine(dc, L"v1.2.0", RECT{S(22), rc.bottom - S(24), w - S(16), rc.bottom - S(6)}, f9_,
             RGB(0xb0, 0xb5, 0xbd));

    if (viewMenuOpen_) {
        int mx = S(8), my = S(204), mw = w - S(16);
        int rowH = S(34), headerH = S(26), pad = S(10);
        int mh = S(16) + headerH + rowH * 3 + S(10) + headerH + rowH * 2 + S(10);
        mvRect_ = RECT{mx, my, mx + mw, my + mh};
        FillRound(dc, mvRect_, S(16), kCard);
        StrokeRound(dc, mvRect_, S(16), RGB(0xe3, 0xe6, 0xeb));
        int yy = my + S(8);
        auto header = [&](const wchar_t* text) {
            TextLine(dc, text, RECT{mx + pad, yy, mx + mw - pad, yy + headerH}, f9_, kMuted);
            yy += headerH;
        };
        auto option = [&](int idx, const wchar_t* text, bool checked, RECT& out) {
            out = RECT{mx + S(4), yy, mx + mw - S(4), yy + rowH};
            if (idx == hoverMenu_ && menuHoverT_ > 0.01f) {
                int t = (int)(menuHoverT_ * 255.0f);
                FillRound(dc, out, S(8),
                          RGB(255 - (255 - 0xe6) * t / 255, 255 - (255 - 0xea) * t / 255,
                              255 - (255 - 0xf1) * t / 255));
            } else if (checked) {
                FillRound(dc, out, S(8), RGB(0xf2, 0xf3, 0xf4));
            }
            TextLine(dc, text, RECT{out.left + S(12), yy, out.right - S(28), yy + rowH}, f10_,
                     kBody, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            if (checked)
                TextLine(dc, L"✓", RECT{out.right - S(28), yy, out.right - S(8), yy + rowH},
                         f10b_, kAccent, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            yy += rowH;
        };
        header(L"分组方式");
        option(0, L"按工作区", groupMode_ == 0, mvWs_);
        option(1, L"按工作区树", groupMode_ == 1, mvTree_);
        option(2, L"单列表", groupMode_ == 2, mvFlat_);
        Fill(dc, RECT{mx + pad, yy + S(2), mx + mw - pad, yy + S(3)}, RGB(0xe8, 0xea, 0xee));
        yy += S(10);
        header(L"排序方式");
        option(3, L"手动排序", sortMode_ == 0, mvManual_);
        option(4, L"最近更新", sortMode_ == 1, mvRecent_);
    }
}

void App::PaintChatMain(HDC dc, const RECT& rc) {
    Fill(dc, rc, kCard);
    int w = rc.right;

    if (chatEmpty_ && logoMain_) {
        int lw = S(630), lh = S(160);
        int ly = std::max<int>(S(80), (inputRect_.top - lh) / 2 - S(20));
        int maxLy = std::max<int>(S(80), inputRect_.top - lh - S(24));
        ly += (maxLy - ly) * 2 / 3;
        ly = std::max<int>(S(20), ly - S(32) - S(100));
        int lx = (w - lw) / 2;
        DrawBitmapFit(dc, logoMain_, lx, ly, lw, lh);
        mainLogoHit_ = RECT{lx, ly, lx + lw, ly + lh};

        SYSTEMTIME st{};
        GetLocalTime(&st);
        int hm = st.wHour * 60 + st.wMinute;
        const wchar_t* greeting = L"晚上好，想做些什么";
        if (hm >= 180 && hm <= 270)
            greeting = L"时间不早了，要休息吗?";
        else if (hm < 540)
            greeting = L"早上好，新的一天";
        else if (hm < 690)
            greeting = L"上午好，说出你的想法";
        else if (hm < 810)
            greeting = L"中午好，想做些什么";
        else if (hm < 1080)
            greeting = L"下午好，想做些什么";
        int gy = ly + lh + S(10);
        TextLine(dc, greeting, RECT{S(80), gy, w - S(80), gy + S(52)}, f18b_, kBody,
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    RECT ir = inputRect_;
    FillRound(dc, ir, S(20), kCard);
    StrokeRound(dc, ir, S(20), RGB(0xe4, 0xe7, 0xec));

    int rowY = ir.bottom - S(38);
    std::wstring wsName = L"选择工作区";
    if (currentWsIndex_ >= 0 && currentWsIndex_ < (int)workspaces_.size())
        wsName = workspaces_[currentWsIndex_].name;
    RECT wr{ir.left + S(18), rowY, ir.left + S(150), rowY + S(30)};
    FolderIcon(dc, wr.left, rowY + S(9), kMuted);
    TextLine(dc, wsName + L"  ⌄", RECT{wr.left + S(22), rowY, wr.right, rowY + S(30)},
             f10_, kBody);
    cmWorkspace_ = wr;

    RECT mr{ir.left + S(174), rowY, ir.left + S(322), rowY + S(30)};
    Ellipse(dc, mr.left, rowY + S(9), mr.left + S(11), rowY + S(20));
    TextLine(dc, mode_ + L"  ⌄", RECT{mr.left + S(20), rowY, mr.right, rowY + S(30)}, f10_,
             kBody);
    cmMode_ = mr;

    RECT pr{ir.left + S(346), rowY, ir.left + S(500), rowY + S(30)};
    TextLine(dc, permission_ + L"  ⌄", pr, f10_, kBody);
    cmPerm_ = pr;

    std::wstring modelNow = ComboText(cmbChatModel_);
    if (modelNow.empty()) modelNow = model_;
    if (modelNow.empty()) modelNow = L"（这里显示当前模型）";
    int sendCx = ir.right - S(42);
    RECT mlr{ir.right - S(300), rowY, ir.right - S(72), rowY + S(30)};
    TextLine(dc, modelNow + L"  ⌄", mlr, f9_, kMuted, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    cmModel_ = mlr;

    int sr = S(16);
    int sy = rowY + S(16) - sr;
    RECT sendR{sendCx - sr, sy, sendCx + sr, sy + sr * 2};
    bool hasText = !inputPlaceholder_ && GetWindowTextLengthW(input_) > 0;
    COLORREF sendBg;
    if (generating_)
        sendBg = RGB(0x41, 0x76, 0xE6);       // 生成中：深色停止按钮
    else if (hasText)
        sendBg = RGB(0x41, 0x76, 0xE6);       // 有内容：深色发送按钮
    else
        sendBg = RGB(0xB3, 0xC8, 0xF5);       // 空输入：浅色发送图标
    DrawSendButton(dc, sendR, sendBg, generating_);
    cmSend_ = sendR;

    RECT hr{w - S(66), S(18), w - S(40), S(44)};
    StrokeRound(dc, hr, S(13), RGB(0xdc, 0xe0, 0xe6));
    TextLine(dc, L"?", hr, f9b_, kMuted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    cmHelp_ = hr;
    RECT qr{w - S(34), S(18), w - S(8), S(44)};
    StrokeRound(dc, qr, S(6), RGB(0xdc, 0xe0, 0xe6));
    TextLine(dc, L"▤", qr, f9_, kMuted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    cmPanel_ = qr;
}

void App::ClearChatItems() {
    for (auto& item : chatItems_) {
        if (item.rich) DestroyWindow(item.rich);
        for (auto& seg : item.segments) {
            if (seg.rich) DestroyWindow(seg.rich);
        }
    }
    chatItems_.clear();
    chat_ = nullptr;
    chatScroll_ = 0;
    chatContentH_ = 0;
    hoverCopyIndex_ = -1;
    hoverCopyT_ = 0.0f;
    HideCopyTip();
}

void App::CreateAiRich(ChatViewItem& item) {
    if (EnsureRichLoaded()) {
        item.rich = CreateWindowExW(0, richClass_.c_str(), L"",
                                    WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY |
                                        ES_NOHIDESEL,
                                    0, 0, 0, 0, chatView_, nullptr, hInst_, nullptr);
        if (item.rich) {
            rich_[item.rich] = true;
            SendMessageW(item.rich, WM_SETFONT, (WPARAM)f10_, TRUE);
            SendMessageW(item.rich, EM_SETBKGNDCOLOR, 0, (LPARAM)kCard);
            SendMessageW(item.rich, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                         MAKELPARAM(0, 0));
            InitRich(item.rich, 10, kFontFace, kBody);
            SetWindowSubclass(item.rich, ChatRichSubclass, 2, (DWORD_PTR)this);
            ShowWindow(item.rich, SW_SHOW);
        }
    }
}

HWND App::CreateMessageRich(COLORREF bg) {
    if (!EnsureRichLoaded()) return nullptr;
    HWND h = CreateWindowExW(0, richClass_.c_str(), L"",
                             WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_NOHIDESEL,
                             0, 0, 0, 0, chatView_, nullptr, hInst_, nullptr);
    if (!h) return nullptr;
    rich_[h] = true;
    SendMessageW(h, WM_SETFONT, (WPARAM)f10_, TRUE);
    SendMessageW(h, EM_SETEVENTMASK, 0, (LPARAM)ENM_REQUESTRESIZE);
    SendMessageW(h, EM_SETBKGNDCOLOR, 0, (LPARAM)bg);
    SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(10), S(10)));
    InitRich(h, 10, kFontFace, kBody);
    SetWindowSubclass(h, ChatRichSubclass, 2, (DWORD_PTR)this);
    ShowWindow(h, SW_SHOW);
    return h;
}

void App::BuildAiSegments(ChatViewItem& item, const std::wstring& content,
                          const std::wstring& think, bool aborted) {
    if (item.rich) {
        DestroyWindow(item.rich);
        item.rich = nullptr;
    }
    for (auto& seg : item.segments) {
        if (seg.rich) DestroyWindow(seg.rich);
    }
    item.segments.clear();

    RECT cv{};
    GetClientRect(chatView_, &cv);
    int width = std::max<int>(S(100), cv.right - S(8));
    auto addSegment = [&](HWND rich, bool code) {
        if (!rich) return;
        SetWindowPos(rich, nullptr, 0, 0, width, S(10),
                     SWP_NOZORDER | SWP_NOREDRAW | SWP_NOACTIVATE);
        ChatViewItem::Segment seg;
        seg.rich = rich;
        seg.code = code;
        seg.height = MeasureRichHeight(rich, width, code);
        item.segments.push_back(seg);
        SendMessageW(rich, EM_REQUESTRESIZE, 0, 0);
    };

    if (showThinking_ && !think.empty()) {
        HWND h = CreateMessageRich(kCard);
        if (h) {
            chat_ = h;
            CharFmt tf;
            tf.color = kThink;
            tf.pt = 9;
            std::wstring tn;
            for (wchar_t c : think)
                if (c != L'\r') tn += c;
            size_t p = 0;
            while (p <= tn.size()) {
                size_t nl = tn.find(L'\n', p);
                std::wstring line =
                    (nl == std::wstring::npos) ? tn.substr(p) : tn.substr(p, nl - p);
                ApplyRich(h, line + L"\n", tf, true, ParaFmt{6, 6, 0, 3});
                if (nl == std::wstring::npos) break;
                p = nl + 1;
            }
            addSegment(h, false);
        }
    }

    std::wstring text;
    text.reserve(content.size());
    for (wchar_t c : content)
        if (c != L'\r') text += c;
    std::vector<std::wstring> lines;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        if (nl == std::wstring::npos) {
            lines.push_back(text.substr(pos));
            break;
        }
        lines.push_back(text.substr(pos, nl - pos));
        pos = nl + 1;
    }

    std::wstring textBuf;
    std::vector<std::wstring> codeLines;
    bool inCode = false;
    std::wstring codeLang;
    auto flushText = [&]() {
        if (Trim(textBuf).empty()) {
            textBuf.clear();
            return;
        }
        HWND h = CreateMessageRich(kCard);
        if (h) {
            chat_ = h;
            RenderMarkdown(textBuf);
            addSegment(h, false);
        }
        textBuf.clear();
    };
    auto flushCode = [&]() {
        if (codeLines.empty()) {
            codeLines.clear();
            return;
        }
        HWND h = CreateMessageRich(RGB(0xf2, 0xf3, 0xf4));
        if (h) {
            chat_ = h;
            bool blockComment = false;
            for (const auto& line : codeLines)
                RenderCodeLine(h, line, codeLang, blockComment, false);
            addSegment(h, true);
        }
        codeLines.clear();
    };

    for (size_t li = 0; li < lines.size(); ++li) {
        const std::wstring& line = lines[li];
        std::wstring t = Trim(line);
        if (t.rfind(L"```", 0) == 0) {
            bool opening = !inCode;
            inCode = opening;
            if (opening) {
                flushText();
                codeLang = Trim(t.substr(3));
                std::transform(codeLang.begin(), codeLang.end(), codeLang.begin(),
                               [](wchar_t c) { return (wchar_t)::towlower(c); });
                if (codeLang == L"c++" || codeLang == L"cxx" || codeLang == L"cc" ||
                    codeLang == L"hpp" || codeLang == L"h")
                    codeLang = L"cpp";
                if (codeLang == L"py") codeLang = L"python";
                if (codeLang.empty()) {
                    for (size_t k = li + 1; k < lines.size(); ++k) {
                        std::wstring x = Trim(lines[k]);
                        if (x.rfind(L"```", 0) == 0) break;
                        if (x.find(L"#include") != std::wstring::npos ||
                            x.find(L"std::") != std::wstring::npos ||
                            x.find(L"int main") != std::wstring::npos) {
                            codeLang = L"cpp";
                            break;
                        }
                        if (x.rfind(L"def ", 0) == 0 || x.rfind(L"class ", 0) == 0 ||
                            x.rfind(L"import ", 0) == 0 ||
                            x.find(L"print(") != std::wstring::npos) {
                            codeLang = L"python";
                            break;
                        }
                    }
                }
                codeLines.clear();
            } else {
                flushCode();
                codeLang.clear();
            }
            continue;
        }
        if (inCode)
            codeLines.push_back(line);
        else
            textBuf += line + L"\n";
    }
    flushText();
    flushCode();
    if (aborted) {
        HWND h = CreateMessageRich(kCard);
        if (h) {
            chat_ = h;
            CharFmt af;
            af.color = kMuted;
            af.pt = 9;
            ApplyRich(h, L"（已停止）\n", af, true, ParaFmt{});
            addSegment(h, false);
        }
    }
    chat_ = nullptr;
    LayoutChatItems();
}

int App::MeasureRichHeight(HWND rich, int width, bool code) {
    if (!rich) return S(30);
    (void)width;
    int lines = (int)SendMessageW(rich, EM_GETLINECOUNT, 0, 0);
    if (lines < 1) lines = 1;
    if (code && lines > 1) --lines;
    int lineH = code ? (LineHeight(fMono_) + S(2)) : (LineHeight(f10_) + S(4));
    return std::max<int>(S(30), lines * lineH + (code ? S(14) : S(20)));
}

void App::LayoutChatItems() {
    if (!chatView_) return;
    RECT cr{};
    GetClientRect(chatView_, &cr);
    int cw = cr.right;
    int ch = cr.bottom;
    if (cw <= 0) return;

    int y = S(8);
    for (auto& item : chatItems_) {
        if (item.user) {
            int maxW = std::min<int>(cw - S(60), S(760));
            if (maxW < S(160)) maxW = std::max<int>(S(100), cw - S(30));
            HDC dc = GetDC(chatView_);
            HGDIOBJ old = SelectObject(dc, f10_);
            RECT tr{0, 0, maxW - S(30), 0};
            DrawTextW(dc, item.text.c_str(), -1, &tr,
                      DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            SelectObject(dc, old);
            ReleaseDC(chatView_, dc);
            int tw = std::min(maxW - S(30), (int)tr.right);
            int th = std::max<int>(LineHeight(f10_), (int)tr.bottom);
            int bw = std::max<int>(S(90), tw + S(48));
            int bh = th + S(22);
            int right = cw - S(12);
            item.y = y;
            item.bubble = RECT{right - bw, y, right, y + bh};
            item.copy = RECT{right - S(120), y + bh + S(4), right, y + bh + S(42)};
            item.icon = RECT{right - S(30), y + bh + S(4), right - S(3), y + bh + S(31)};
            item.height = bh + S(46);
            y += item.height;
        } else {
            int labelH = item.model.empty() ? 0 : S(20);
            int rw = cw - S(8);
            if (!item.segments.empty()) {
                int total = 0;
                for (auto& seg : item.segments) {
                    if (seg.height <= 0)
                        seg.height = MeasureRichHeight(seg.rich, rw, seg.code);
                    total += seg.height;
                }
                item.y = y;
                item.height = labelH + total + S(12);
                y += item.height;
            } else {
                int rh = S(30);
                if (item.rich) {
                    SetWindowPos(item.rich, nullptr, 0, 0, rw, S(10),
                                 SWP_NOZORDER | SWP_NOREDRAW | SWP_NOACTIVATE);
                    rh = MeasureRichHeight(item.rich, rw);
                }
                item.y = y;
                item.height = labelH + rh + S(12);
                y += item.height;
            }
        }
    }
    chatContentH_ = y + S(8);
    int maxScroll = std::max<int>(0, chatContentH_ - ch);
    if (chatScroll_ > maxScroll) chatScroll_ = maxScroll;
    if (chatScroll_ < 0) chatScroll_ = 0;

    for (auto& item : chatItems_) {
        int labelH = item.model.empty() ? 0 : S(20);
        int rw = cw - S(8);
        if (!item.segments.empty()) {
            int yy = item.y + labelH - chatScroll_;
            for (auto& seg : item.segments) {
                SetWindowPos(seg.rich, nullptr, S(4), yy, rw, seg.height,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                yy += seg.height;
            }
        } else if (item.rich) {
            int rh = item.height - labelH - S(12);
            SetWindowPos(item.rich, nullptr, S(4), item.y + labelH - chatScroll_, rw, rh,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    InvalidateRect(chatView_, nullptr, TRUE);
}

void App::ScrollChatToBottom() {
    LayoutChatItems();
    RECT cr{};
    GetClientRect(chatView_, &cr);
    chatScroll_ = std::max<int>(0, chatContentH_ - cr.bottom);
    LayoutChatItems();
}

void App::ScrollChat(int delta) {
    chatScroll_ -= (delta / 120) * S(45);
    LayoutChatItems();
}

std::wstring App::ClockText(int64_t ts) const {
    time_t t = (time_t)(ts > 0 ? ts : HistoryStore::Now());
    tm lt{};
    localtime_s(&lt, &t);
    wchar_t buf[16] = {};
    wcsftime(buf, 16, L"%H:%M", &lt);
    return buf;
}

void App::CopyToClipboard(const std::wstring& text) {
    if (!OpenClipboard(chatView_)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem) {
        void* dst = GlobalLock(mem);
        if (dst) {
            memcpy(dst, text.c_str(), bytes);
            GlobalUnlock(mem);
            SetClipboardData(CF_UNICODETEXT, mem);
        } else {
            GlobalFree(mem);
        }
    }
    CloseClipboard();
}

void App::PaintChatView(HDC dc, const RECT& rc) {
    Fill(dc, rc, kCard);
    int scroll = chatScroll_;
    for (size_t idx = 0; idx < chatItems_.size(); ++idx) {
        const auto& item = chatItems_[idx];
        if (item.user) {
            RECT br = item.bubble;
            OffsetRect(&br, 0, -scroll);
            if (br.bottom < rc.top || br.top > rc.bottom) continue;
            FillRound(dc, br, S(15), RGB(0xED, 0xF3, 0xFE));
            RECT tr = br;
            InflateRect(&tr, -S(15), -S(11));
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, kText);
            HGDIOBJ old = SelectObject(dc, f10_);
            DrawTextW(dc, item.text.c_str(), -1, &tr,
                      DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
            SelectObject(dc, old);

            int ty = br.bottom + S(8);
            TextLine(dc, ClockText(item.ts),
                     RECT{br.right - S(104), ty, br.right - S(40), ty + S(20)}, f9_, kMuted,
                     DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

            RECT ir = item.icon;
            OffsetRect(&ir, 0, -scroll);
            if ((int)idx == hoverCopyIndex_ && hoverCopyT_ > 0.01f) {
                RECT hr = ir;
                InflateRect(&hr, S(3) / 2, S(3) / 2);
                int t = (int)(hoverCopyT_ * 255.0f);
                COLORREF hover = RGB(255 - (255 - 0xf2) * t / 255, 255 - (255 - 0xf3) * t / 255,
                                     255 - (255 - 0xf4) * t / 255);
                FillRound(dc, hr, S(6), hover);
            }
            if (copyIcon_) {
                DrawBitmapTransparent(dc, copyIcon_, ir.left, ir.top, S(27), S(27));
            } else {
                StrokeRound(dc, RECT{ir.left, ir.top + S(3), ir.left + S(11), ir.top + S(14)},
                            S(3), kMuted);
                StrokeRound(dc, RECT{ir.left + S(4), ir.top, ir.left + S(15), ir.top + S(11)},
                            S(3), kMuted);
            }
        } else if (!item.model.empty()) {
            int y = item.y - scroll;
            if (y > rc.bottom || y + S(20) < rc.top) continue;
            TextLine(dc, item.model, RECT{S(6), y, rc.right - S(8), y + S(20)}, f9_, kMuted,
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }
}

void App::OnChatViewClick(int x, int y) {
    POINT p{x, y};
    if (chatEmpty_) {
        POINT q = p;
        MapWindowPoints(chatView_, main_, &q, 1);
        if (PtInRect(&mainLogoHit_, q)) {
            RegisterBigLogoClick();
            return;
        }
    }
    for (const auto& item : chatItems_) {
        if (!item.user) continue;
        RECT cp = item.copy;
        OffsetRect(&cp, 0, -chatScroll_);
        if (PtInRect(&cp, p)) {
            CopyToClipboard(item.text);
            return;
        }
    }
}

void App::SetCopyHoverTarget(int hit) {
    if (hit == hoverCopyIndex_) return;
    hoverCopyIndex_ = hit;
    SetTimer(hwnd_, kHoverTimer, 15, nullptr);
    if (hit >= 0)
        UpdateCopyTip(hit);
    else
        HideCopyTip();
    InvalidateRect(chatView_, nullptr, TRUE);
}

void App::OnChatViewMouseMove(int x, int y) {
    POINT p{x, y};
    int hit = -1;
    for (size_t i = 0; i < chatItems_.size(); ++i) {
        if (!chatItems_[i].user) continue;
        RECT ir = chatItems_[i].icon;
        OffsetRect(&ir, 0, -chatScroll_);
        if (PtInRect(&ir, p)) {
            hit = (int)i;
            break;
        }
    }
    SetCopyHoverTarget(hit);
}

void App::CheckCopyHover() {
    if (!chatMode_ || !chatView_) return;
    POINT pt{};
    GetCursorPos(&pt);
    RECT cr{};
    GetWindowRect(chatView_, &cr);
    int hit = -1;
    if (PtInRect(&cr, pt)) {
        POINT cp = pt;
        ScreenToClient(chatView_, &cp);
        for (size_t i = 0; i < chatItems_.size(); ++i) {
            if (!chatItems_[i].user) continue;
            RECT ir = chatItems_[i].icon;
            OffsetRect(&ir, 0, -chatScroll_);
            if (PtInRect(&ir, cp)) {
                hit = (int)i;
                break;
            }
        }
    }
    SetCopyHoverTarget(hit);
}

void App::UpdateCopyTip(int index) {
    if (!copyTip_ || index < 0 || index >= (int)chatItems_.size()) return;
    RECT ir = chatItems_[index].icon;
    OffsetRect(&ir, 0, -chatScroll_);
    tipText_ = L"复制";
    int tipW = S(31), tipH = S(20);
    POINT pt{ir.left + (ir.right - ir.left) / 2 - tipW / 2, ir.bottom + S(4)};
    ClientToScreen(chatView_, &pt);
    SetWindowPos(copyTip_, HWND_TOPMOST, pt.x, pt.y, tipW, tipH,
                 SWP_SHOWWINDOW | SWP_NOACTIVATE);
    HRGN region = CreateRoundRectRgn(0, 0, tipW + 1, tipH + 1, S(6), S(6));
    SetWindowRgn(copyTip_, region, TRUE);
    InvalidateRect(copyTip_, nullptr, TRUE);
}

void App::UpdateSidebarTip(int icon) {
    if (!copyTip_) return;
    if (icon == 0) {
        tipText_ = L"搜索 Ctrl + K";
        int tipW = TextWidth(f9_, tipText_) + S(27), tipH = S(27);
        RECT r = sbSearch_;
        POINT pt{r.left + (r.right - r.left) / 2 - tipW / 2, r.bottom + S(4)};
        ClientToScreen(sidebar_, &pt);
        SetWindowPos(copyTip_, HWND_TOPMOST, pt.x, pt.y, tipW, tipH,
                     SWP_SHOWWINDOW | SWP_NOACTIVATE);
        HRGN region = CreateRoundRectRgn(0, 0, tipW + 1, tipH + 1, S(6), S(6));
        SetWindowRgn(copyTip_, region, TRUE);
        InvalidateRect(copyTip_, nullptr, TRUE);
    } else if (icon == 2) {
        tipText_ = L"添加工作区 Ctrl + O";
        int tipW = TextWidth(f9_, tipText_) + S(27), tipH = S(27);
        RECT r = sbAdd_;
        POINT pt{r.left + (r.right - r.left) / 2 - tipW / 2, r.bottom + S(4)};
        ClientToScreen(sidebar_, &pt);
        SetWindowPos(copyTip_, HWND_TOPMOST, pt.x, pt.y, tipW, tipH,
                     SWP_SHOWWINDOW | SWP_NOACTIVATE);
        HRGN region = CreateRoundRectRgn(0, 0, tipW + 1, tipH + 1, S(6), S(6));
        SetWindowRgn(copyTip_, region, TRUE);
        InvalidateRect(copyTip_, nullptr, TRUE);
    } else {
        ShowWindow(copyTip_, SW_HIDE);
    }
}

void App::HideSidebarTip() {
    if (copyTip_) ShowWindow(copyTip_, SW_HIDE);
}

void App::HideCopyTip() {
    if (copyTip_) ShowWindow(copyTip_, SW_HIDE);
}

void App::LayoutSearchEdit() {
    if (!sidebar_) return;
    RECT cr{};
    GetClientRect(sidebar_, &cr);
    int w = cr.right;
    int targetX = S(16), targetW = w - S(32);
    int startX = sbSearch_.left, startW = std::max<int>(S(28), sbSearch_.right - sbSearch_.left);
    float a = searchAnim_;
    int x = startX + (int)((targetX - startX) * a);
    int cw = startW + (int)((targetW - startW) * a);
    int y = S(173), h = S(30);
    sbSearchInput_ = RECT{x, y, x + cw, y + h};
    sbSearchClose_ = RECT{x + cw - S(30), y + S(8), x + cw - S(8), y + h - S(8)};
    if (searchEdit_) {
        if (cw > S(90)) {
            ShowWindow(searchEdit_, SW_SHOW);
            SetWindowPos(searchEdit_, HWND_TOP, x + S(38), y + S(4), cw - S(70), h - S(8),
                         SWP_NOACTIVATE);
        } else {
            ShowWindow(searchEdit_, SW_HIDE);
        }
    }
}

void App::OpenSearch() {
    if (searchOpen_) return;
    searchOpen_ = true;
    searchAnim_ = 0.0f;
    searchQuery_.clear();
    if (searchEdit_) {
        SetWindowTextW(searchEdit_, L"");
        ShowWindow(searchEdit_, SW_SHOW);
        SetFocus(searchEdit_);
    }
    LayoutSearchEdit();
    SetTimer(hwnd_, kSearchAnimTimer, 15, nullptr);
    InvalidateRect(sidebar_, nullptr, FALSE);
}

void App::CloseSearch() {
    if (!searchOpen_) return;
    searchOpen_ = false;
    searchQuery_.clear();
    if (searchEdit_) {
        SetWindowTextW(searchEdit_, L"");
        ShowWindow(searchEdit_, SW_HIDE);
    }
    HideSidebarTip();
    SetTimer(hwnd_, kSearchAnimTimer, 15, nullptr);
    SetFocus(input_);
    InvalidateRect(sidebar_, nullptr, FALSE);
}

void App::OnSearchChanged() {
    if (!searchEdit_) return;
    int len = GetWindowTextLengthW(searchEdit_);
    std::wstring q((size_t)len + 1, L'\0');
    GetWindowTextW(searchEdit_, q.data(), len + 1);
    q.resize((size_t)len);
    searchQuery_ = q;
    InvalidateRect(sidebar_, nullptr, FALSE);
}

bool App::SessionMatches(const HistorySession& s) const {
    if (searchQuery_.empty()) return true;
    std::wstring q = searchQuery_;
    std::wstring title = s.title;
    auto lower = [](std::wstring& v) {
        std::transform(v.begin(), v.end(), v.begin(),
                       [](wchar_t c) { return (wchar_t)::towlower(c); });
    };
    lower(q);
    lower(title);
    if (title.find(q) != std::wstring::npos) return true;
    for (const auto& m : s.messages) {
        std::wstring text = m.content;
        lower(text);
        if (text.find(q) != std::wstring::npos) return true;
    }
    return false;
}

LRESULT CALLBACK App::SearchSubclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id,
                                     DWORD_PTR ref) {
    App* self = reinterpret_cast<App*>(ref);
    if (m == WM_KEYDOWN) {
        if (w == VK_ESCAPE) {
            self->CloseSearch();
            return 0;
        }
        if (GetKeyState(VK_CONTROL) & 0x8000) {
            if (w == 'O') {
                self->AddWorkspace();
                return 0;
            }
            if (w == 'K') {
                self->CloseSearch();
                return 0;
            }
        }
        if (w == VK_RETURN) return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

std::vector<HistorySession*> App::OrderedForWorkspace(size_t wi) {
    if (wi >= workspaces_.size()) return {};
    auto ordered = workspaces_[wi].store.Ordered();
    if (sortMode_ != 0) return ordered;
    if (wsManualOrder_.size() != workspaces_.size()) wsManualOrder_.resize(workspaces_.size());
    auto& ids = wsManualOrder_[wi];
    if (ids.empty()) {
        for (auto* s : ordered) ids.push_back(s->id);
    }
    ids.erase(std::remove_if(ids.begin(), ids.end(),
                             [&](const std::wstring& id) {
                                 return workspaces_[wi].store.Find(id) == nullptr;
                             }),
              ids.end());
    std::vector<HistorySession*> result;
    for (const auto& id : ids) {
        if (auto* s = workspaces_[wi].store.Find(id)) {
            bool dup = false;
            for (auto* r : result)
                if (r->id == s->id) {
                    dup = true;
                    break;
                }
            if (!dup) result.push_back(s);
        }
    }
    for (auto* s : ordered) {
        bool found = false;
        for (auto* r : result)
            if (r->id == s->id) {
                found = true;
                break;
            }
        if (!found) result.push_back(s);
    }
    ids.clear();
    for (auto* s : result) ids.push_back(s->id);
    return result;
}

void App::BeginSessionDrag(int x, int y) {
    if (sortMode_ != 0) return;
    POINT p{x, y};
    for (const auto& hit : sbSess_) {
        if (PtInRect(&hit.rc, p)) {
            dragPending_ = true;
            dragging_ = false;
            dragWs_ = hit.wsIndex;
            dragId_ = hit.id;
            dragStart_ = p;
            SetTimer(hwnd_, kDragHoldTimer, 180, nullptr);
            SetCapture(sidebar_);
            SetCursor(LoadCursor(nullptr, IDC_SIZENS));
            return;
        }
    }
}

void App::UpdateSessionDrag(int x, int y) {
    if (!dragPending_ && !dragging_) return;
    if (dragPending_ && !dragging_) {
        if (abs(x - dragStart_.x) > S(4) || abs(y - dragStart_.y) > S(4)) {
            dragPending_ = false;
            KillTimer(hwnd_, kDragHoldTimer);
            ReleaseCapture();
        }
        return;
    }
    if (!dragging_ || dragWs_ < 0 || dragWs_ >= (int)workspaces_.size()) return;
    RECT cr{};
    GetClientRect(sidebar_, &cr);
    if (y < S(80))
        ScrollSidebar(120);
    else if (y > cr.bottom - S(80))
        ScrollSidebar(-120);
    POINT p{x, y};
    for (const auto& hit : sbSess_) {
        if ((int)hit.wsIndex != dragWs_ || !PtInRect(&hit.rc, p)) continue;
        auto& ids = wsManualOrder_[dragWs_];
        auto src = std::find(ids.begin(), ids.end(), dragId_);
        auto dst = std::find(ids.begin(), ids.end(), hit.id);
        if (src != ids.end() && dst != ids.end() && src != dst) {
            std::wstring moved = *src;
            ids.erase(src);
            dst = std::find(ids.begin(), ids.end(), hit.id);
            if (dst != ids.end()) ids.insert(dst, moved);
            InvalidateRect(sidebar_, nullptr, FALSE);
        }
        break;
    }
}

void App::EndSessionDrag(bool cancel) {
    if (!dragPending_ && !dragging_) return;
    KillTimer(hwnd_, kDragHoldTimer);
    bool wasDragging = dragging_;
    dragPending_ = false;
    dragging_ = false;
    dragWs_ = -1;
    dragId_.clear();
    ReleaseCapture();
    SetCursor(LoadCursor(nullptr, IDC_ARROW));
    if (wasDragging && !cancel) InvalidateRect(sidebar_, nullptr, FALSE);
}

void App::OnSidebarMouseMove(int x, int y) {
    POINT p{x, y};
    if (viewMenuOpen_) {
        int opt = -1;
        if (PtInRect(&mvWs_, p)) opt = 0;
        else if (PtInRect(&mvTree_, p)) opt = 1;
        else if (PtInRect(&mvFlat_, p)) opt = 2;
        else if (PtInRect(&mvManual_, p)) opt = 3;
        else if (PtInRect(&mvRecent_, p)) opt = 4;
        if (opt != hoverMenu_) {
            hoverMenu_ = opt;
            menuHoverT_ = 0.0f;
            SetTimer(hwnd_, kMenuHoverTimer, 15, nullptr);
            InvalidateRect(sidebar_, nullptr, FALSE);
        }
        return;
    }
    if (searchOpen_) {
        HideSidebarTip();
        hoverSideIcon_ = -1;
        return;
    }
    int icon = -1;
    if (PtInRect(&sbSearch_, p)) icon = 0;
    else if (PtInRect(&sbSort_, p)) icon = 1;
    else if (PtInRect(&sbAdd_, p)) icon = 2;
    if (icon >= 0) {
        if (icon != hoverSideIcon_) {
            hoverSideIcon_ = icon;
            hoverWsIndex_ = -1;
            hoverSessIndex_ = -1;
            sidebarHoverT_ = 0.7f;
            SetTimer(hwnd_, kSidebarHoverTimer, 15, nullptr);
        }
        UpdateSidebarTip(icon);
        InvalidateRect(sidebar_, nullptr, FALSE);
        return;
    }
    if (hoverSideIcon_ >= 0) {
        hoverSideIcon_ = -1;
        HideSidebarTip();
        sidebarHoverT_ = 0.0f;
        SetTimer(hwnd_, kSidebarHoverTimer, 15, nullptr);
    }
    int ws = -1, sess = -1;
    for (const auto& hit : sbWs_) {
        if (PtInRect(&hit.rc, p)) {
            ws = (int)hit.index;
            break;
        }
    }
    if (ws < 0) {
        for (size_t i = 0; i < sbSess_.size(); ++i) {
            if (PtInRect(&sbSess_[i].rc, p)) {
                sess = (int)i;
                break;
            }
        }
    }
    if (ws == hoverWsIndex_ && sess == hoverSessIndex_) return;
    hoverWsIndex_ = ws;
    hoverSessIndex_ = sess;
    HideSidebarTip();
    sidebarHoverT_ = 0.0f;
    SetTimer(hwnd_, kSidebarHoverTimer, 15, nullptr);
    InvalidateRect(sidebar_, nullptr, FALSE);
}

void App::OnSidebarClick(int x, int y) {
    EnsureWsAnim();
    POINT p{x, y};
    if (viewMenuOpen_) {
        bool changed = false;
        if (PtInRect(&mvWs_, p)) {
            groupMode_ = 0;
            changed = true;
        } else if (PtInRect(&mvTree_, p)) {
            groupMode_ = 1;
            changed = true;
        } else if (PtInRect(&mvFlat_, p)) {
            groupMode_ = 2;
            changed = true;
        } else if (PtInRect(&mvManual_, p)) {
            sortMode_ = 0;
            changed = true;
        } else if (PtInRect(&mvRecent_, p)) {
            sortMode_ = 1;
            changed = true;
        }
        if (changed || !PtInRect(&mvRect_, p)) {
            viewMenuOpen_ = false;
            hoverMenu_ = -1;
            menuHoverT_ = 0.0f;
            sidebarScroll_ = 0;
            InvalidateRect(sidebar_, nullptr, FALSE);
        }
        return;
    }
    if (searchOpen_) {
        if (PtInRect(&sbSearchClose_, p)) {
            CloseSearch();
            return;
        }
        if (PtInRect(&sbSearchInput_, p)) return;
        CloseSearch();
        return;
    }
    if (PtInRect(&sbSearch_, p)) {
        OpenSearch();
        return;
    }
    if (PtInRect(&sbSort_, p)) {
        viewMenuOpen_ = !viewMenuOpen_;
        hoverMenu_ = -1;
        menuHoverT_ = 0.0f;
        InvalidateRect(sidebar_, nullptr, FALSE);
        return;
    }
    if (PtInRect(&sbAdd_, p)) {
        AddWorkspace();
        return;
    }
    if (PtInRect(&sbLogo_, p)) {
        ShellExecuteW(hwnd_, L"open", L"https://hfsdr.cn", nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    if (PtInRect(&sbNew_, p)) {
        if (!CurrentStore()) AddWorkspace();
        if (!CurrentStore()) return;
        NewChat();
        return;
    }
    if (PtInRect(&sbDeploy_, p)) {
        SelectTab(0);
        return;
    }
    if (PtInRect(&sbAdd_, p)) {
        AddWorkspace();
        return;
    }
    for (const auto& ws : sbWs_) {
        if (PtInRect(&ws.rc, p)) {
            int idx = (int)ws.index;
            if (idx == currentWsIndex_) {
                wsCollapsed_[idx] = !wsCollapsed_[idx];
                SetTimer(hwnd_, kSidebarCollapseTimer, 15, nullptr);
                InvalidateRect(sidebar_, nullptr, FALSE);
                return;
            }
            bool changed = (idx != currentWsIndex_);
            currentWsIndex_ = idx;
            currentWorkspacePath_ = workspaces_[idx].path.wstring();
            if (wsCollapsed_[idx]) {
                wsCollapsed_[idx] = false;
                SetTimer(hwnd_, kSidebarCollapseTimer, 15, nullptr);
            }
            SaveCfg();
            if (changed) NewChat();
            InvalidateRect(sidebar_, nullptr, FALSE);
            InvalidateRect(main_, nullptr, TRUE);
            return;
        }
    }
    for (const auto& s : sbSess_) {
        if (PtInRect(&s.rc, p)) {
            currentWsIndex_ = (int)s.wsIndex;
            currentWorkspacePath_ = workspaces_[s.wsIndex].path.wstring();
            LoadSession(s.id);
            InvalidateRect(sidebar_, nullptr, TRUE);
            return;
        }
    }
}

void App::OnSidebarRightClick(int x, int y) {
    POINT p{x, y};
    for (const auto& ws : sbWs_) {
        if (PtInRect(&ws.rc, p)) {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, 7400, L"移除工作区（同时删除对话）");
            POINT pt{x, y};
            ClientToScreen(sidebar_, &pt);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x,
                                     pt.y, 0, sidebar_, nullptr);
            DestroyMenu(menu);
            if (cmd == 7400) RemoveWorkspace(ws.index);
            return;
        }
    }
    for (const auto& s : sbSess_) {
        if (PtInRect(&s.rc, p)) {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, 7500, L"重命名对话");
            AppendMenuW(menu, MF_STRING, 7501, L"删除对话");
            POINT pt{x, y};
            ClientToScreen(sidebar_, &pt);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x,
                                     pt.y, 0, sidebar_, nullptr);
            DestroyMenu(menu);
            if (cmd == 7500) RenameConversation(s.wsIndex, s.id);
            if (cmd == 7501) DeleteConversation(s.wsIndex, s.id);
            return;
        }
    }
}

void App::RegisterBigLogoClick() {
    if (!chatEmpty_ || easterEgg_) return;
    ULONGLONG now = GetTickCount64();
    if (eggLast_ == 0 || now - eggLast_ > 1000) eggClicks_ = 0;
    eggLast_ = now;
    if (++eggClicks_ >= 10) ActivateEasterEgg();
}

void App::PaintEasterEgg(HDC dc, const RECT& rc) {
    Fill(dc, rc, RGB(255, 255, 255));
    if (!eggImage_) return;
    BITMAP bm{};
    if (!GetObjectW(eggImage_, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return;
    HDC mem = CreateCompatibleDC(dc);
    if (!mem) return;
    HGDIOBJ old = SelectObject(mem, eggImage_);
    double sx = (double)rc.right / bm.bmWidth;
    double sy = (double)rc.bottom / bm.bmHeight;
    double s = std::max(sx, sy);
    int dw = (int)std::lround(bm.bmWidth * s);
    int dh = (int)std::lround(bm.bmHeight * s);
    int dx = (rc.right - dw) / 2;
    int dy = (rc.bottom - dh) / 2;
    SetStretchBltMode(dc, HALFTONE);
    StretchBlt(dc, dx, dy, dw, dh, mem, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
}

void App::ActivateEasterEgg() {
    if (easterEgg_) return;
    easterEgg_ = true;
    if (copyTip_) ShowWindow(copyTip_, SW_HIDE);
    LONG_PTR style = GetWindowLongPtrW(hwnd_, GWL_STYLE);
    style &= ~(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX |
               WS_BORDER | WS_DLGFRAME);
    SetWindowLongPtrW(hwnd_, GWL_STYLE, style);
    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    EnumChildWindows(
        hwnd_,
        [](HWND h, LPARAM) -> BOOL {
            ShowWindow(h, SW_HIDE);
            return TRUE;
        },
        0);
    InvalidateRect(hwnd_, nullptr, TRUE);
    UpdateWindow(hwnd_);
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

LRESULT CALLBACK App::SidebarProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    if (!app) return DefWindowProcW(h, m, w, l);
    switch (m) {
        case WM_COMMAND:
            if (reinterpret_cast<HWND>(l) == app->searchEdit_ &&
                HIWORD(w) == EN_CHANGE) {
                app->OnSearchChanged();
                return 0;
            }
            break;
        case WM_KEYDOWN:
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                if (w == 'K') {
                    app->OpenSearch();
                    return 0;
                }
                if (w == 'O') {
                    app->AddWorkspace();
                    return 0;
                }
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);
            app->PaintSidebar(mem, rc);
            BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            SetFocus(h);
            app->BeginSessionDrag(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            return 0;
        case WM_LBUTTONUP: {
            if (app->dragging_) {
                app->EndSessionDrag(false);
                return 0;
            }
            if (app->dragPending_) app->EndSessionDrag(false);
            app->OnSidebarClick(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            return 0;
        }
        case WM_RBUTTONUP: {
            app->OnSidebarRightClick(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (app->dragPending_ || app->dragging_) {
                app->UpdateSessionDrag(GET_X_LPARAM(l), GET_Y_LPARAM(l));
                return 0;
            }
            if (!app->sidebarTracking_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
                app->sidebarTracking_ = true;
            }
            app->OnSidebarMouseMove(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            return 0;
        }
        case WM_MOUSELEAVE:
            app->sidebarTracking_ = false;
            app->hoverWsIndex_ = -1;
            app->hoverSessIndex_ = -1;
            app->hoverSideIcon_ = -1;
            app->hoverMenu_ = -1;
            SetTimer(app->hwnd_, kMenuHoverTimer, 15, nullptr);
            app->HideSidebarTip();
            SetTimer(app->hwnd_, kSidebarHoverTimer, 15, nullptr);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(w);
            app->sidebarScroll_ -= (delta / 120) * app->S(42);
            if (app->sidebarScroll_ < 0) app->sidebarScroll_ = 0;
            if (app->sidebarScroll_ > app->sidebarMaxScroll_)
                app->sidebarScroll_ = app->sidebarMaxScroll_;
            InvalidateRect(h, nullptr, TRUE);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK App::ChatMainProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    if (!app) return DefWindowProcW(h, m, w, l);
    switch (m) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            app->PaintChatMain(dc, rc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_LBUTTONUP: {
            app->OnChatMainClick(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            return 0;
        }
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

LRESULT CALLBACK App::ChatRichSubclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id,
                                       DWORD_PTR ref) {
    App* self = reinterpret_cast<App*>(ref);
    if (m == WM_MOUSEWHEEL) {
        self->ScrollChat(GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

LRESULT CALLBACK App::CopyTipProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    if (!app) return DefWindowProcW(h, m, w, l);
    switch (m) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            FillRound(dc, rc, app->S(6), RGB(0x2c, 0x2c, 0x2e));
            TextLine(dc, app->tipText_, rc, app->f9_, RGB(255, 255, 255),
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            EndPaint(h, &ps);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK App::ChatViewProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    if (!app) return DefWindowProcW(h, m, w, l);
    switch (m) {
        case WM_NOTIFY: {
            auto* nh = reinterpret_cast<NMHDR*>(l);
            if (nh && nh->code == EN_REQUESTRESIZE && nh->hwndFrom) {
                auto* rq = reinterpret_cast<REQRESIZE*>(l);
                int contentH = rq->rc.bottom + app->S(8);
                if (contentH > app->S(20)) {
                    for (auto& item : app->chatItems_) {
                        for (auto& seg : item.segments) {
                            if (seg.rich == nh->hwndFrom) {
                                if (std::abs(seg.height - contentH) > app->S(1))
                                    seg.height = contentH;
                                return 0;
                            }
                        }
                    }
                }
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            app->PaintChatView(dc, rc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_MOUSEWHEEL:
            app->ScrollChat(GET_WHEEL_DELTA_WPARAM(w));
            return 0;
        case WM_MOUSEMOVE: {
            if (!app->chatMouseTracking_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
                app->chatMouseTracking_ = true;
            }
            app->OnChatViewMouseMove(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            return 0;
        }
        case WM_MOUSELEAVE:
            app->chatMouseTracking_ = false;
            app->hoverCopyIndex_ = -1;
            app->HideCopyTip();
            SetTimer(app->hwnd_, kHoverTimer, 15, nullptr);
            InvalidateRect(h, nullptr, TRUE);
            return 0;
        case WM_LBUTTONUP:
            app->OnChatViewClick(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            return 0;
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

// ------------------------------------------------------------------ 部署

void App::OnModelChange() {
    model_ = ComboText(cmbModel_);
    UpdateModelDesc();
    if (!model_.empty()) SelectComboByText(cmbChatModel_, model_);
    SaveCfg();
}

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

void App::StopDeploy() {
    deployStop_ = true;
    Log(L"已请求停止，正在中断…", Tag::Warn);
}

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

void App::OpenModelsDir() {
    try {
        EnsureDir(Paths::Models());
        ShellExecuteW(nullptr, L"open", Paths::Models().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } catch (...) {
        Log(L"打开目录失败", Tag::Err);
    }
}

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

void App::NewChat() {
    messages_.clear();
    currentSessionId_.clear();
    chatAnswerStart_ = 0;
    ClearChatItems();
    UpdateChatEmpty();
    InvalidateRect(sidebar_, nullptr, TRUE);
    SetFocus(input_);
}

void App::RefreshHistorySidebar() {
    SendMessageW(histList_, LB_RESETCONTENT, 0, 0);
    histIds_.clear();
    auto ordered = history_.Ordered();
    for (HistorySession* s : ordered) {
        std::wstring title = s->title;
        if (title.size() > 22) title = title.substr(0, 22) + L"…";
        std::wstring item = title + L"  (" + std::to_wstring(s->messages.size()) + L")";
        SendMessageW(histList_, LB_ADDSTRING, 0, (LPARAM)item.c_str());
        histIds_.push_back(s->id);
    }
    if (histIds_.empty()) {
        SendMessageW(histList_, LB_ADDSTRING, 0, (LPARAM)L"（暂无历史对话）");
    } else {
        SendMessageW(histList_, LB_SETCURSEL, 0, 0);
    }
}

void App::ToggleHistorySidebar(bool open) {
    sidebarTarget_ = open ? S(270) : 0;
    sidebarStartOffset_ = sidebarOffset_;
    sidebarStartTick_ = GetTickCount64();
    sidebarOpen_ = open;
    if (open) RefreshHistorySidebar();
    SetTimer(hwnd_, kSidebarTimer, 15, nullptr);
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

void App::LoadSession(const std::wstring& id) {
    HistorySession* s = nullptr;
    size_t wsIndex = 0;
    for (size_t i = 0; i < workspaces_.size(); ++i) {
        s = workspaces_[i].store.Find(id);
        if (s) {
            wsIndex = i;
            break;
        }
    }
    if (!s) return;
    currentWsIndex_ = (int)wsIndex;
    currentWorkspacePath_ = workspaces_[wsIndex].path.wstring();

    chatAnswerStart_ = 0;
    messages_.clear();
    currentSessionId_ = s->id;
    RenderHistorySession(*s);
    chatModelNow_ = s->model;

    if (!s->model.empty()) {
        SelectComboByText(cmbChatModel_, s->model);
        if (ComboText(cmbChatModel_) != s->model)
            Log(L"历史模型 " + s->model + L" 当前不可用，仅查看", Tag::Warn);
    }

    UpdateChatEmpty();
    InvalidateRect(sidebar_, nullptr, TRUE);
    InvalidateRect(main_, nullptr, TRUE);
    SetWindowTextW(lblStatus_,
                   Format(L"已加载历史 · %s%s", s->title.c_str(),
                          s->model.empty() ? L"" : (L" · " + s->model).c_str())
                       .c_str());
    SaveCfg();
    SetFocus(input_);
}

void App::RenderHistorySession(const HistorySession& s) {
    ClearChatItems();
    messages_.clear();
    for (const auto& m : s.messages) {
        if (m.role == L"user") {
            ChatViewItem item;
            item.user = true;
            item.text = m.content;
            item.ts = m.ts;
            chatItems_.push_back(std::move(item));
            messages_.emplace_back("user", W2U8(m.content));
        } else if (m.role == L"assistant") {
            ChatViewItem item;
            item.user = false;
            item.model = s.model;
            item.ts = m.ts;
            item.thinking = m.thinking;
            chatItems_.push_back(std::move(item));
            BuildAiSegments(chatItems_.back(), m.content, m.thinking, m.aborted);
            messages_.emplace_back("assistant", W2U8(m.content));
        }
    }
    if (!chatItems_.empty()) {
        LayoutChatItems();
        ScrollChatToBottom();
    }
    UpdateChatEmpty();
}
void App::ChatUser(const std::wstring& text) {
    ChatViewItem item;
    item.user = true;
    item.text = text;
    item.ts = HistoryStore::Now();
    chatItems_.push_back(std::move(item));
    UpdateChatEmpty();
    LayoutChatItems();
    ScrollChatToBottom();
}

void App::ChatRole(const std::wstring& model) {
    ChatViewItem item;
    item.user = false;
    item.model = model;
    item.ts = HistoryStore::Now();
    chatItems_.push_back(std::move(item));
    CreateAiRich(chatItems_.back());
    chat_ = chatItems_.back().rich;
    UpdateChatEmpty();
    LayoutChatItems();
    ScrollChatToBottom();
}

void App::ChatBot(const std::wstring& chunk, bool first) {
    HWND target = chat_;
    if (!target) return;
    CharFmt cf;
    cf.color = kText;
    cf.pt = 10;
    ParaFmt pf{2, 2, 0, 6};
    Post([this, target, chunk, cf, first, pf] {
        ApplyRich(target, chunk, cf, first, pf);
        LayoutChatItems();
        ScrollChatToBottom();
    });
}

void App::ChatThink(const std::wstring& chunk, bool first) {
    HWND target = chat_;
    if (!target) return;
    CharFmt cf;
    cf.color = kThink;
    cf.pt = 9;
    ParaFmt pf{6, 6, 0, 3};
    Post([this, target, chunk, cf, first, pf] {
        ApplyRich(target, chunk, cf, first, pf);
        LayoutChatItems();
        ScrollChatToBottom();
    });
}

void App::ChatError(const std::wstring& text) {
    if (!chat_) {
        ChatViewItem item;
        item.user = false;
        item.ts = HistoryStore::Now();
        chatItems_.push_back(std::move(item));
        CreateAiRich(chatItems_.back());
        chat_ = chatItems_.back().rich;
    }
    HWND target = chat_;
    if (!target) return;
    CharFmt cf;
    cf.color = kErr;
    cf.pt = 10;
    Post([this, target, text, cf] {
        ApplyRich(target, text, cf, false, ParaFmt{});
        LayoutChatItems();
        ScrollChatToBottom();
    });
}
void App::OnSend() {
    if (inputPlaceholder_) return;
    if (generating_) {
        chatStop_ = true;
        return;
    }
    std::wstring text;
    {
        int len = GetWindowTextLengthW(input_);
        text.resize((size_t)len + 1);
        GetWindowTextW(input_, text.data(), len + 1);
        text.resize((size_t)len);
    }
    text = Trim(text);
    if (text.empty()) return;

    std::wstring model = ComboText(cmbChatModel_);
    if (model.empty()) model = model_;
    if (model.empty()) {
        ChatError(L"\n[提示] 还没有可用模型，请先到“部署”页完成一键部署。\n\n");
        return;
    }

    HistoryStore* store = CurrentStore();
    if (!store) {
        AddWorkspace();
        store = CurrentStore();
    }
    if (!store) {
        ChatError(L"\n[提示] 请先在左侧添加一个工作区目录。\n\n");
        return;
    }
    if (mode_ == L"Agent 模式" && currentWorkspacePath_.empty()) {
        ChatError(L"\n[提示] Agent 模式需要先选择工作区。\n\n");
        return;
    }

    inputPlaceholder_ = true;
    SetWindowTextW(input_, L"");
    InvalidateRect(input_, nullptr, TRUE);
    SendMessageW(input_, EM_SETSEL, 0, 0);
    InvalidateRect(input_, nullptr, TRUE);
    ChatUser(text);
    ChatRole(model);

    messages_.emplace_back("user", W2U8(text));
    if (messages_.size() > 20) {
        messages_.erase(messages_.begin(), messages_.begin() + (messages_.size() - 20));
    }
    UpdateChatEmpty();

    if (saveHistory_) {
        if (currentSessionId_.empty() || !store->Find(currentSessionId_)) {
            currentSessionId_ = store->Create(model, text);
        }
        HistoryMessage hm;
        hm.role = L"user";
        hm.content = text;
        hm.ts = HistoryStore::Now();
        store->AddMessage(currentSessionId_, hm);
        std::wstring herr;
        if (!store->Save(&herr)) Log(L"历史保存失败：" + herr, Tag::Warn);
        InvalidateRect(sidebar_, nullptr, TRUE);
        InvalidateRect(main_, nullptr, TRUE);
    }

    chatStop_ = false;
    generating_ = true;
    chatModelNow_ = model;
    SetWindowTextW(btnSend_, L"停止");
    InvalidateRect(btnSend_, nullptr, TRUE);
    InvalidateRect(main_, nullptr, TRUE);
    SetStatus(Format(L"正在生成…（%s）", model.c_str()));

    auto msgs = messages_;
    bool showThink = showThinking_;
    std::wstring modeNow = mode_;
    std::wstring permissionNow = permission_;
    std::wstring workspaceNow = currentWorkspacePath_;
    if (modeNow == L"Agent 模式") {
        std::thread([this, model, msgs, workspaceNow, permissionNow] {
            AgentWorker(model, msgs, workspaceNow, permissionNow);
        }).detach();
    } else {
        std::thread([this, model, msgs, showThink] { ChatWorker(model, msgs, showThink); })
            .detach();
    }
}

void App::AgentStatus(const std::wstring& text) {
    Post([this, text] { SetStatus(text); });
}

void App::AgentWorker(std::wstring model, std::vector<std::pair<std::string, std::string>> msgs,
                      std::wstring workspace, std::wstring permission) {
    std::vector<std::pair<std::string, std::string>> conv;
    conv.emplace_back("system", W2U8(Agent::SystemPrompt(fs::path(workspace), permission)));
    for (const auto& m : msgs) conv.push_back(m);

    std::wstring err;
    std::wstring finalReply;
    std::wstring trace;
    bool aborted = false;
    Ollama::ChatStats lastStats;
    auto tStart = std::chrono::steady_clock::now();
    const int maxSteps = 8;

    for (int step = 1; step <= maxSteps; ++step) {
        if (chatStop_) {
            aborted = true;
            break;
        }
        AgentStatus(Format(L"Agent 第 %d/%d 步：思考中…", step, maxSteps));
        std::string acc;
        bool stepAborted = false;
        std::wstring stepErr;
        try {
            Ollama::ChatStream(
                model, conv, false,
                [&](const std::string& c) {
                    if (!c.empty()) acc += c;
                },
                nullptr, chatStop_, &lastStats, &stepErr, &stepAborted);
        } catch (AppError& e) {
            stepErr = e.msg;
        } catch (const std::exception& e) {
            stepErr = U82W(e.what());
        }
        if (!stepErr.empty()) {
            err = stepErr;
            break;
        }
        if (stepAborted || chatStop_) {
            aborted = true;
            break;
        }

        std::wstring reply = Trim(U82W(acc));
        if (reply.empty()) {
            err = L"Agent 没有返回内容";
            break;
        }

        Agent::ToolCall call;
        std::wstring parseErr;
        if (Agent::ParseToolCall(reply, &call, &parseErr)) {
            AgentStatus(L"Agent 正在调用工具：" + U82W(call.name) + L"…");
            Agent::ToolResult tr = Agent::Execute(call, fs::path(workspace), permission);
            trace += L"> Agent 调用工具：";
            trace += U82W(call.name);
            trace += tr.ok ? L"（成功）\n" : L"（失败）\n";
            std::string obs = "[工具结果 " + call.name + "]\n";
            if (!tr.ok) obs += "[失败]\n";
            obs += tr.output;
            if (obs.size() > 24000) obs = obs.substr(0, 24000) + "\n[工具输出已截断]\n";
            conv.emplace_back("assistant", W2U8(reply));
            conv.emplace_back("user", obs);
            continue;
        }

        finalReply = reply;
        break;
    }

    if (finalReply.empty() && err.empty() && !aborted)
        err = L"Agent 在限定步数内没有给出最终回答";
    if (!trace.empty() && !finalReply.empty()) finalReply = trace + L"\n" + finalReply;

    double tps = 0;
    int tokens = 0;
    if (lastStats.evalCount > 0 && lastStats.evalDurationNs > 0) {
        tokens = (int)lastStats.evalCount;
        tps = (double)lastStats.evalCount * 1e9 / (double)lastStats.evalDurationNs;
    } else if (finalReply.size() > 0) {
        double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - tStart).count();
        if (secs > 0.1) {
            tokens = (int)finalReply.size();
            tps = tokens / secs;
        }
    }
    Post([this, finalReply, err, aborted, tps, tokens] {
        ChatFinish(finalReply, err, aborted, tps, tokens, L"");
    });
}

void App::ChatWorker(std::wstring model, std::vector<std::pair<std::string, std::string>> msgs,
                     bool showThink) {
    using Clock = std::chrono::steady_clock;
    std::string acc;
    std::wstring err;
    bool aborted = false;
    bool firstContent = true;
    bool firstThink = true;
    bool thinkShown = false;
    std::wstring thinkAcc;

    Ollama::ChatStats stats;
    auto tStart = Clock::now();
    auto tFirst = tStart;
    auto tLast = tStart;
    auto tLastStatus = tStart;
    int chunks = 0;
    bool firstChunk = true;
    auto noteChunk = [&] {
        auto now = Clock::now();
        if (firstChunk) {
            tFirst = now;
            firstChunk = false;
        }
        tLast = now;
        ++chunks;
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - tLastStatus).count() >=
            250) {
            double secs = std::chrono::duration<double>(now - tFirst).count();
            if (secs >= 0.2) {
                tLastStatus = now;
                SetStatus(Format(L"生成中… %.1f token/s · %s", chunks / secs, model.c_str()));
            }
        }
    };

    try {
        Ollama::ChatStream(
            model, msgs, showThink,
            [&](const std::string& chunk) {
                std::string c = chunk;
                if (acc.empty()) {
                    size_t p = 0;
                    while (p < c.size() && c[p] == '\n') ++p;
                    c = c.substr(p);
                }
                if (c.empty()) return;
                noteChunk();
                acc += c;
                ChatBot(U82W(c), firstContent && !thinkShown);
                firstContent = false;
            },
            [&](const std::string& chunk) {
                if (chunk.empty()) return;
                noteChunk();
                thinkShown = true;
                std::wstring w = U82W(chunk);
                if (showThink) thinkAcc += w;
                ChatThink(w, firstThink);
                firstThink = false;
            },
            chatStop_, &stats, &err, &aborted);
    } catch (AppError& e) {
        err = e.msg;
    }

    double tps = 0;
    int tokens = 0;
    if (stats.evalCount > 0 && stats.evalDurationNs > 0) {
        tokens = (int)stats.evalCount;
        tps = (double)stats.evalCount * 1e9 / (double)stats.evalDurationNs;
    } else if (chunks > 0) {
        double secs = std::chrono::duration<double>(tLast - tFirst).count();
        if (secs < 0.05) secs = std::chrono::duration<double>(tLast - tStart).count();
        tokens = chunks;
        if (secs >= 0.05) tps = chunks / secs;
    }

    std::wstring reply = U82W(acc);
    Post([this, reply, err, aborted, tps, tokens, thinkAcc] {
        ChatFinish(reply, err, aborted, tps, tokens, thinkAcc);
    });
}

void App::RenderInline(const std::wstring& text, const CharFmt& base, const ParaFmt& pf,
                       bool hasPara) {
    std::vector<MdSpan> spans;
    ParseMdInline(text, base.bold, base.italic, spans, 0);
    if (spans.empty()) {
        if (hasPara) ApplyRich(chat_, L" ", base, true, pf);
        return;
    }
    bool first = hasPara;
    for (const MdSpan& sp : spans) {
        CharFmt cf = base;
        if (sp.bold) cf.bold = true;
        if (sp.italic) cf.italic = true;
        if (sp.strike) cf.strike = true;
        if (sp.muted) cf.color = kMuted;
        if (sp.code) {
            cf.face = L"Consolas";
            cf.pt = 9;
            cf.back = RGB(0xef, 0xf2, 0xf7);
            cf.hasBack = true;
        }
        if (sp.math) {
            cf.face = L"Cambria Math";
            cf.pt = base.pt;
            cf.italic = false;
        }
        ApplyRich(chat_, sp.text, cf, first, pf);
        first = false;
    }
}

void App::RenderMathBlock(const std::wstring& tex) {
    std::wstring s = LatexToUnicode(tex);
    if (s.empty()) return;
    CharFmt cf;
    cf.color = kText;
    cf.face = L"Cambria Math";
    cf.pt = 13;
    ApplyRich(chat_, s + L"\n", cf, true, ParaFmt{18, 18, 8, 8});
}

void App::RenderCodeLine(HWND target, const std::wstring& line, const std::wstring& lang,
                         bool& blockComment, bool fullLine) {
    const COLORREF codeBg = RGB(0xf2, 0xf3, 0xf4);
    const COLORREF kw = RGB(0x00, 0x33, 0xb3);
    const COLORREF str = RGB(0x06, 0x7d, 0x17);
    const COLORREF com = RGB(0x8a, 0x91, 0x9c);
    const COLORREF num = RGB(0x17, 0x50, 0xeb);
    const COLORREF pre = RGB(0x9e, 0x50, 0x00);

    bool cpp = (lang == L"cpp" || lang == L"c++" || lang == L"cxx" || lang == L"cc" ||
                lang == L"h" || lang == L"hpp");
    bool py = (lang == L"python" || lang == L"py");
    bool generic = !cpp && !py;

    CharFmt base;
    base.color = kBody;
    base.face = L"Consolas";
    base.pt = 9;
    base.back = codeBg;
    base.hasBack = true;
    ParaFmt pf{10, 10, 0, 0};
    bool first = true;

    auto emit = [&](const std::wstring& token, COLORREF color, bool bold = false) {
        if (token.empty()) return;
        CharFmt cf = base;
        cf.color = color;
        cf.bold = bold;
        ApplyRich(target, token, cf, first, pf);
        first = false;
    };

    static const wchar_t* cppKw[] = {
        L"alignas", L"alignof", L"auto", L"bool", L"break", L"case", L"catch", L"char",
        L"class", L"const", L"constexpr", L"continue", L"default", L"delete", L"do", L"double",
        L"else", L"enum", L"explicit", L"export", L"extern", L"false", L"float", L"for",
        L"friend", L"if", L"inline", L"int", L"long", L"mutable", L"namespace", L"new",
        L"noexcept", L"nullptr", L"operator", L"override", L"private", L"protected", L"public",
        L"return", L"short", L"signed", L"sizeof", L"static", L"struct", L"switch", L"template",
        L"throw", L"true", L"try", L"typedef", L"typename", L"union", L"unsigned", L"using",
        L"virtual", L"void", L"volatile", L"while", L"std"};
    static const wchar_t* pyKw[] = {
        L"False", L"None", L"True", L"and", L"as", L"assert", L"async", L"await", L"break",
        L"class", L"continue", L"def", L"del", L"elif", L"else", L"except", L"finally", L"for",
        L"from", L"global", L"if", L"import", L"in", L"is", L"lambda", L"nonlocal", L"not",
        L"or", L"pass", L"raise", L"return", L"try", L"while", L"with", L"yield"};

    auto isKw = [&](const std::wstring& s) {
        if (cpp) {
            for (const wchar_t* k : cppKw)
                if (s == k) return true;
        } else if (py) {
            for (const wchar_t* k : pyKw)
                if (s == k) return true;
        }
        return false;
    };

    size_t i = 0;
    size_t firstNonSpace = line.find_first_not_of(L" \t");
    if (cpp && firstNonSpace != std::wstring::npos && line[firstNonSpace] == L'#') {
        if (firstNonSpace > 0) emit(line.substr(0, firstNonSpace), kBody);
        emit(line.substr(firstNonSpace), pre);
        i = line.size();
    }

    while (i < line.size()) {
        if (blockComment) {
            size_t end = line.find(L"*/", i);
            if (end == std::wstring::npos) {
                emit(line.substr(i), com);
                i = line.size();
            } else {
                emit(line.substr(i, end + 2 - i), com);
                i = end + 2;
                blockComment = false;
            }
            continue;
        }

        wchar_t c = line[i];
        if (c == L' ' || c == L'\t') {
            size_t j = i;
            while (j < line.size() && (line[j] == L' ' || line[j] == L'\t')) ++j;
            emit(line.substr(i, j - i), kBody);
            i = j;
            continue;
        }
        if (cpp && c == L'/' && i + 1 < line.size() && line[i + 1] == L'/') {
            emit(line.substr(i), com);
            break;
        }
        if (cpp && c == L'/' && i + 1 < line.size() && line[i + 1] == L'*') {
            blockComment = true;
            i += 2;
            continue;
        }
        if (py && c == L'#') {
            emit(line.substr(i), com);
            break;
        }
        if (py && line.compare(i, 3, L"\"\"\"") == 0) {
            size_t end = line.find(L"\"\"\"", i + 3);
            size_t j = end == std::wstring::npos ? line.size() : end + 3;
            emit(line.substr(i, j - i), str);
            i = j;
            continue;
        }
        if (py && line.compare(i, 3, L"'''") == 0) {
            size_t end = line.find(L"'''", i + 3);
            size_t j = end == std::wstring::npos ? line.size() : end + 3;
            emit(line.substr(i, j - i), str);
            i = j;
            continue;
        }
        if (c == L'"' || c == L'\'') {
            size_t j = i + 1;
            while (j < line.size()) {
                if (line[j] == L'\\') {
                    j += 2;
                    continue;
                }
                if (line[j] == c) {
                    ++j;
                    break;
                }
                ++j;
            }
            emit(line.substr(i, j - i), str);
            i = j;
            continue;
        }
        if (iswdigit(c)) {
            size_t j = i;
            while (j < line.size() &&
                   (iswalnum(line[j]) || line[j] == L'.' || line[j] == L'_' ||
                    line[j] == L'x' || line[j] == L'X'))
                ++j;
            emit(line.substr(i, j - i), num);
            i = j;
            continue;
        }
        if (iswalpha(c) || c == L'_') {
            size_t j = i;
            while (j < line.size() && (iswalnum(line[j]) || line[j] == L'_')) ++j;
            std::wstring ident = line.substr(i, j - i);
            bool keyword = isKw(ident);
            emit(ident, keyword ? kw : (generic ? kBody : RGB(0x1f, 0x23, 0x28)),
                 keyword);
            i = j;
            continue;
        }
        emit(std::wstring(1, c), kBody);
        ++i;
    }

    if (first) {
        // 空行也需要一小段背景，避免代码块中间出现白色断行
        CharFmt empty = base;
        ApplyRich(target, L"\u00A0", empty, true, pf);
        first = false;
    }

    if (chatView_) {
        RECT cv{};
        GetClientRect(chatView_, &cv);
        int avail = cv.right - S(28);
        if (avail > S(40)) {
            int lineW = TextWidth(fMono_, line);
            int spaceW = std::max(1, TextWidth(fMono_, L"\u00A0"));
            int spaces = (avail - lineW) / spaceW;
            if (spaces > 0) {
                CharFmt pad = base;
                ApplyRich(target, std::wstring((size_t)spaces, L'\u00A0'), pad, false, pf);
                first = false;
            }
        }
    }

    ApplyRich(target, L"\n", base, false, pf);
}

void App::RenderMarkdown(const std::wstring& raw) {
    std::wstring text;
    text.reserve(raw.size());
    for (wchar_t c : raw) {
        if (c != L'\r') text += c;
    }
    size_t lead = 0;
    while (lead < text.size() && text[lead] == L'\n') ++lead;
    text.erase(0, lead);
    if (text.empty()) return;

    std::vector<std::wstring> lines;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        if (nl == std::wstring::npos) {
            lines.push_back(text.substr(pos));
            break;
        }
        lines.push_back(text.substr(pos, nl - pos));
        pos = nl + 1;
    }

    auto isTableSep = [](const std::wstring& t) {
        if (t.find(L'|') == std::wstring::npos || t.find(L'-') == std::wstring::npos)
            return false;
        for (wchar_t c : t) {
            if (c != L'|' && c != L'-' && c != L':' && c != L' ') return false;
        }
        return true;
    };
    auto cells = [](const std::wstring& row) {
        std::wstring s = Trim(row);
        if (!s.empty() && s.front() == L'|') s.erase(0, 1);
        if (!s.empty() && s.back() == L'|') s.pop_back();
        std::vector<std::wstring> out;
        size_t p = 0;
        while (true) {
            size_t q = s.find(L'|', p);
            if (q == std::wstring::npos) {
                out.push_back(Trim(s.substr(p)));
                break;
            }
            out.push_back(Trim(s.substr(p, q - p)));
            p = q + 1;
        }
        return out;
    };
    auto joinCells = [](const std::vector<std::wstring>& v) {
        std::wstring s;
        for (size_t i = 0; i < v.size(); ++i) {
            if (i) s += L"  │  ";
            s += v[i];
        }
        return s;
    };

    CharFmt base;
    base.color = kText;
    base.pt = 10;

    bool inCode = false;
    std::wstring codeLang;
    bool cppBlockComment = false;
    for (size_t li = 0; li < lines.size(); ++li) {
        const std::wstring& line = lines[li];
        std::wstring t = Trim(line);

        if (t.rfind(L"```", 0) == 0) {
            bool opening = !inCode;
            inCode = opening;
            if (opening) {
                codeLang = Trim(t.substr(3));
                std::transform(codeLang.begin(), codeLang.end(), codeLang.begin(),
                               [](wchar_t c) { return (wchar_t)::towlower(c); });
                if (codeLang == L"c++" || codeLang == L"cxx" || codeLang == L"cc" ||
                    codeLang == L"hpp" || codeLang == L"h")
                    codeLang = L"cpp";
                if (codeLang == L"py") codeLang = L"python";
                if (codeLang.empty()) {
                    for (size_t k = li + 1; k < lines.size(); ++k) {
                        std::wstring x = Trim(lines[k]);
                        if (x.rfind(L"```", 0) == 0) break;
                        if (x.find(L"#include") != std::wstring::npos ||
                            x.find(L"std::") != std::wstring::npos ||
                            x.find(L"int main") != std::wstring::npos ||
                            x.find(L"nullptr") != std::wstring::npos) {
                            codeLang = L"cpp";
                            break;
                        }
                        if (x.rfind(L"def ", 0) == 0 || x.rfind(L"class ", 0) == 0 ||
                            x.rfind(L"import ", 0) == 0 || x.rfind(L"from ", 0) == 0 ||
                            x.find(L"print(") != std::wstring::npos) {
                            codeLang = L"python";
                            break;
                        }
                    }
                }
                cppBlockComment = false;
            } else {
                CharFmt end;
                end.color = kBody;
                end.back = RGB(0xf2, 0xf3, 0xf4);
                end.hasBack = true;
                end.face = L"Consolas";
                end.pt = 9;
                ApplyRich(chat_, L"\n", end, false, ParaFmt{});
                codeLang.clear();
                cppBlockComment = false;
            }
            continue;
        }
        if (inCode) {
            RenderCodeLine(chat_, line, codeLang, cppBlockComment, true);
            continue;
        }
        if (t.empty()) {
            ApplyRich(chat_, L"\n", base, false, ParaFmt{});
            continue;
        }
        if (t.rfind(L"$$", 0) == 0) {
            std::wstring body;
            if (t.size() >= 4 && t.substr(t.size() - 2) == L"$$") {
                body = t.substr(2, t.size() - 4);
            } else {
                body = t.substr(2);
                while (++li < lines.size()) {
                    std::wstring x = Trim(lines[li]);
                    if (x.size() >= 2 && x.substr(x.size() - 2) == L"$$") {
                        body += L" " + x.substr(0, x.size() - 2);
                        break;
                    }
                    body += L" " + x;
                }
            }
            RenderMathBlock(body);
            continue;
        }
        if (t.rfind(L"\\[", 0) == 0) {
            std::wstring body;
            size_t close = t.find(L"\\]", 2);
            if (close != std::wstring::npos) {
                body = t.substr(2, close - 2);
            } else {
                body = t.substr(2);
                while (++li < lines.size()) {
                    std::wstring x = Trim(lines[li]);
                    size_t c2 = x.find(L"\\]");
                    if (c2 != std::wstring::npos) {
                        body += L" " + x.substr(0, c2);
                        break;
                    }
                    body += L" " + x;
                }
            }
            RenderMathBlock(body);
            continue;
        }
        if (t.find(L'|') != std::wstring::npos && li + 1 < lines.size() &&
            isTableSep(Trim(lines[li + 1]))) {
            auto header = cells(line);
            ++li;
            CharFmt cf;
            cf.color = kText;
            cf.bold = true;
            cf.face = L"Consolas";
            cf.pt = 9;
            cf.back = RGB(0xf6, 0xf8, 0xfb);
            cf.hasBack = true;
            ApplyRich(chat_, joinCells(header) + L"\n", cf, true, ParaFmt{4, 4, 4, 0});
            cf.bold = false;
            while (li + 1 < lines.size()) {
                std::wstring row = lines[li + 1];
                if (Trim(row).empty() || Trim(row).find(L'|') == std::wstring::npos) break;
                ++li;
                ApplyRich(chat_, joinCells(cells(row)) + L"\n", cf, false, ParaFmt{4, 4, 0, 0});
            }
            ApplyRich(chat_, L"\n", base, false, ParaFmt{});
            continue;
        }
        int level = 0;
        while (level < 6 && level < (int)t.size() && t[level] == L'#') ++level;
        if (level > 0 && level < (int)t.size() && t[level] == L' ') {
            std::wstring h = Trim(t.substr(level + 1));
            CharFmt hf = base;
            hf.bold = true;
            hf.pt = level == 1 ? 15 : (level == 2 ? 13 : 11);
            ParaFmt hpf{0, 0, level == 1 ? 8 : 6, 4};
            RenderInline(h, hf, hpf, true);
            ApplyRich(chat_, L"\n", base, false, ParaFmt{});
            continue;
        }
        if (t == L"---" || t == L"***" || t == L"___") {
            CharFmt cf = base;
            cf.color = kMuted;
            ApplyRich(chat_, L"────────────\n", cf, true, ParaFmt{0, 0, 6, 6});
            continue;
        }
        if (!t.empty() && t[0] == L'>') {
            std::wstring q = Trim(t.substr(1));
            CharFmt qf = base;
            qf.color = kMuted;
            qf.italic = true;
            ParaFmt qpf{14, 6, 0, 2};
            ApplyRich(chat_, L"▎ ", qf, true, qpf);
            RenderInline(q, qf, qpf, false);
            ApplyRich(chat_, L"\n", base, false, ParaFmt{});
            continue;
        }
        size_t indent = 0;
        while (indent < line.size() && (line[indent] == L' ' || line[indent] == L'\t')) ++indent;
        std::wstring rest = line.substr(indent);
        bool bullet = rest.size() >= 2 &&
                      (rest[0] == L'-' || rest[0] == L'*' || rest[0] == L'+') && rest[1] == L' ';
        size_t numLen = 0;
        while (numLen < rest.size() && iswdigit(rest[numLen])) ++numLen;
        bool numbered = numLen > 0 && numLen + 1 < rest.size() &&
                        (rest[numLen] == L'.' || rest[numLen] == L')') && rest[numLen + 1] == L' ';
        if (bullet || numbered) {
            int depth = (int)(indent / 2);
            ParaFmt lpf{18 + depth * 14, 4, 0, 3};
            CharFmt mf = base;
            mf.color = kAccent;
            mf.bold = true;
            std::wstring marker, content;
            if (bullet) {
                marker = L"• ";
                content = rest.substr(2);
            } else {
                marker = rest.substr(0, numLen + 1) + L" ";
                content = rest.substr(numLen + 2);
            }
            ApplyRich(chat_, marker, mf, true, lpf);
            RenderInline(content, base, lpf, false);
            ApplyRich(chat_, L"\n", base, false, ParaFmt{});
            continue;
        }
        RenderInline(line, base, ParaFmt{2, 2, 0, 4}, true);
        ApplyRich(chat_, L"\n", base, false, ParaFmt{});
    }
}

void App::ChatFinish(std::wstring reply, std::wstring err, bool aborted, double tps, int tokens,
                     std::wstring think) {
    generating_ = false;
    SetWindowTextW(btnSend_, L"发送");
    InvalidateRect(btnSend_, nullptr, TRUE);

    chatAnswerStart_ = 0;

    if (err.empty() && !chatItems_.empty() && !chatItems_.back().user) {
        BuildAiSegments(chatItems_.back(), reply, think, aborted);
    } else {
        if (chat_) SetWindowTextW(chat_, L"");
        if (!think.empty()) {
            CharFmt tf;
            tf.color = kThink;
            tf.pt = 9;
            std::wstring tn;
            for (wchar_t c : think) {
                if (c != L'\r') tn += c;
            }
            size_t p = 0;
            while (p <= tn.size()) {
                size_t nl = tn.find(L'\n', p);
                std::wstring line =
                    (nl == std::wstring::npos) ? tn.substr(p) : tn.substr(p, nl - p);
                ApplyRich(chat_, line + L"\n", tf, true, ParaFmt{6, 6, 0, 3});
                if (nl == std::wstring::npos) break;
                p = nl + 1;
            }
        }
        if (!reply.empty()) RenderMarkdown(reply);
        CharFmt base;
        base.color = kText;
        ApplyRich(chat_, L"\n", base, false, ParaFmt{});
    }
    UpdateChatEmpty();
    LayoutChatItems();
    ScrollChatToBottom();
    InvalidateRect(main_, nullptr, TRUE);
    InvalidateRect(sidebar_, nullptr, TRUE);

    if (!err.empty()) {
        ChatError(L"\n[出错] " + err + L"\n");
        std::wstring msg = L"生成中断：" + err;
        if (tps > 0) msg += Format(L"（%.1f token/s）", tps);
        SetWindowTextW(lblStatus_, msg.c_str());
        return;
    }
    std::wstring trimmed = Trim(reply);
    if (!trimmed.empty()) messages_.emplace_back("assistant", W2U8(trimmed));
    bool stopped = chatStop_.load() || aborted;
    HistoryStore* store = CurrentStore();
    if (saveHistory_ && store && !currentSessionId_.empty() && !trimmed.empty()) {
        HistoryMessage hm;
        hm.role = L"assistant";
        hm.content = trimmed;
        hm.thinking = think;
        hm.tps = tps;
        hm.tokens = tokens;
        hm.aborted = stopped;
        hm.ts = HistoryStore::Now();
        store->AddMessage(currentSessionId_, hm);
        std::wstring herr;
        if (!store->Save(&herr)) Log(L"历史保存失败：" + herr, Tag::Warn);
    }
    std::wstring speed;
    if (tps > 0) {
        speed = tokens > 0 ? Format(L" · %.1f token/s（%d tokens）", tps, tokens)
                           : Format(L" · %.1f token/s", tps);
    }
    SetWindowTextW(lblStatus_,
                   Format(L"就绪 · %s%s%s", chatModelNow_.c_str(), stopped ? L"（已停止）" : L"",
                          speed.c_str())
                       .c_str());
}

// ------------------------------------------------------------------ 事件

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

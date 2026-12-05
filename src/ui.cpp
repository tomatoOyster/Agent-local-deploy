// ui.cpp - Win32 界面（对应新版 Python 卡片式 UI）
#include "ui.h"

#include "config.h"
#include "deploy.h"
#include "history.h"
#include "ollama.h"

#include <commctrl.h>
#include <richedit.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

namespace {

const wchar_t* kMainClass = L"DeepSeekLocalMain";
const wchar_t* kPanelClass = L"DeepSeekLocalPanel";
const wchar_t* kProgressClass = L"DeepSeekLocalProgress";
const UINT kTaskMsg = WM_APP + 1;
const UINT kProgressSet = WM_APP + 20;
const UINT kProgressMarquee = WM_APP + 21;

const int kHistList = 3000;
const int kHistOpen = 3001;
const int kHistDelete = 3002;
const int kHistClear = 3003;
const int kHistSave = 3004;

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
    ID_CMB_MODEL,
    ID_CHK_OFFICIAL,
    ID_CMB_CHAT_MODEL,
    ID_BTN_REFRESH,
    ID_BTN_NEW,
    ID_CHK_THINK,
    ID_BTN_SEND,
    ID_BTN_HISTORY,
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

class App {
public:
    explicit App(HINSTANCE inst) : hInst_(inst) {}
    ~App() = default;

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
    void ShowHistory();
    void LoadSession(const std::wstring& id);
    void RenderHistorySession(const HistorySession& s);
    static void FillHistoryList(App* app, HWND list, std::vector<std::wstring>& ids);
    static LRESULT CALLBACK HistoryProc(HWND h, UINT m, WPARAM w, LPARAM l);
    void RenderMarkdown(const std::wstring& text);
    void RenderMathBlock(const std::wstring& tex);
    void RenderInline(const std::wstring& text, const CharFmt& base, const ParaFmt& pf,
                      bool hasPara);
    void ChatUser(const std::wstring& text);
    void ChatRole();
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
    HWND btnDeploy_ = nullptr, btnStop_ = nullptr, btnOpenModels_ = nullptr, btnOpenLog_ = nullptr;
    HWND chkOfficial_ = nullptr;
    HWND prog_ = nullptr, lblProgress_ = nullptr;
    HWND logCard_ = nullptr, logTitle_ = nullptr, logNote_ = nullptr, logHost_ = nullptr,
         log_ = nullptr;

    HWND chatTopCard_ = nullptr, lblChatCap_ = nullptr, cmbChatModel_ = nullptr,
         btnRefresh_ = nullptr, btnNew_ = nullptr, btnHistory_ = nullptr, chkThink_ = nullptr;
    HWND inputCard_ = nullptr, inputHost_ = nullptr, input_ = nullptr, btnSend_ = nullptr,
         lblHint_ = nullptr;
    HWND chatCard_ = nullptr, chat_ = nullptr;

    HFONT f16b_ = nullptr, f11b_ = nullptr, f10_ = nullptr, f10b_ = nullptr, f9_ = nullptr,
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

struct HistoryDlgState {
    App* app = nullptr;
    HWND list = nullptr;
    HWND check = nullptr;
    std::vector<std::wstring> ids;
    std::wstring selected;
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
                            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_TABS |
                                TCS_OWNERDRAWFIXED | TCS_FIXEDWIDTH | TCS_FOCUSNEVER,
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

    built_ = true;
    Layout();
    SelectTab(0);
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

void App::SaveCfg() { SaveConfig({model_, showThinking_, saveHistory_}); }

// ------------------------------------------------------------------ 布局

void App::Layout() {
    if (!built_ || !hwnd_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int cx = rc.right, cy = rc.bottom;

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
    SetWindowPos(chatTopCard_, nullptr, 0, S(14), w, topH, SWP_NOZORDER);
    int comboY = (topH - S(30)) / 2;
    SetWindowPos(lblChatCap_, nullptr, S(16), comboY + S(7), S(36), S(16), SWP_NOZORDER);
    SetWindowPos(cmbChatModel_, nullptr, S(56), comboY, S(200), S(200), SWP_NOZORDER);
    int bx = S(56) + S(200) + S(10);
    int wRefresh = TextWidth(f10_, L"刷新") + S(36);
    SetWindowPos(btnRefresh_, nullptr, bx, comboY, wRefresh, S(30), SWP_NOZORDER);
    bx += wRefresh + S(8);
    int wNew = TextWidth(f10_, L"新对话") + S(36);
    SetWindowPos(btnNew_, nullptr, bx, comboY, wNew, S(30), SWP_NOZORDER);
    bx += wNew + S(8);
    int wHist = TextWidth(f10_, L"历史") + S(36);
    SetWindowPos(btnHistory_, nullptr, bx, comboY, wHist, S(30), SWP_NOZORDER);
    int wThink = TextWidth(f9_, L"显示思考过程") + S(30);
    SetWindowPos(chkThink_, nullptr, w - wThink - S(16), comboY, wThink, S(30), SWP_NOZORDER);

    int inputH = S(130);
    int inputY = h - inputH;
    SetWindowPos(inputCard_, nullptr, 0, inputY, w, inputH, SWP_NOZORDER);
    int innerX = S(14), innerY = S(12);
    int sendW = TextWidth(f10b_, L"发送") + S(36);
    int inputW = w - innerX * 2 - sendW - S(10);
    SetWindowPos(inputHost_, nullptr, innerX, innerY, inputW, S(68), SWP_NOZORDER);
    SetWindowPos(input_, nullptr, S(1), S(1), inputW - S(2), S(66), SWP_NOZORDER);
    SetRichPadding(input_, S(12), S(10), S(12), S(8));
    SetWindowPos(btnSend_, nullptr, innerX + inputW + S(10), innerY, sendW, S(68), SWP_NOZORDER);
    SetWindowPos(lblHint_, nullptr, innerX, innerY + S(68) + S(9), w - innerX * 2, S(15),
                 SWP_NOZORDER);

    int chatY = S(14) + topH + S(12);
    int chatH = inputY - S(12) - chatY;
    if (chatH < S(100)) chatH = S(100);
    SetWindowPos(chatCard_, nullptr, 0, chatY, w, chatH, SWP_NOZORDER);
    SetWindowPos(chat_, nullptr, S(6), S(6), w - S(12), chatH - S(12), SWP_NOZORDER);
    SetRichPadding(chat_, S(12), S(10), S(10), S(8));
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
    TabCtrl_SetCurSel(hTab_, index);
    ShowWindow(pageDeploy_, index == 0 ? SW_SHOW : SW_HIDE);
    ShowWindow(pageChat_, index == 1 ? SW_SHOW : SW_HIDE);
    InvalidateRect(hTab_, nullptr, FALSE);
    if (index == 1) SetFocus(input_);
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
    SendMessageW(chat_, EM_SETREADONLY, FALSE, 0);
    SetWindowTextW(chat_, L"");
    SendMessageW(chat_, EM_SETREADONLY, TRUE, 0);
    SetFocus(input_);
}

void App::FillHistoryList(App* app, HWND list, std::vector<std::wstring>& ids) {
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    ids.clear();
    if (!app) return;
    auto ordered = app->history_.Ordered();
    for (HistorySession* s : ordered) {
        std::wstring title = s->title;
        if (title.size() > 36) title = title.substr(0, 36) + L"…";
        std::wstring item = title + L"   ·   " + HistoryStore::TimeText(s->updated) + L"   ·   " +
                            std::to_wstring(s->messages.size()) + L" 条";
        SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)item.c_str());
        ids.push_back(s->id);
    }
    if (ids.empty()) {
        SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)L"（暂无历史对话）");
    } else {
        SendMessageW(list, LB_SETCURSEL, 0, 0);
    }
}

void App::ShowHistory() {
    if (generating_) {
        Log(L"生成中，暂不能切换历史", Tag::Warn);
        return;
    }

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = HistoryProc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"DeepSeekHistoryDlg";
        RegisterClassExW(&wc);
        registered = true;
    }

    HistoryDlgState st;
    st.app = this;
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    RECT wr{0, 0, S(720), S(480)};
    AdjustWindowRectEx(&wr, style, FALSE, exStyle);
    int ww = wr.right - wr.left;
    int wh = wr.bottom - wr.top;
    RECT pr{};
    GetWindowRect(hwnd_, &pr);
    int x = pr.left + ((pr.right - pr.left) - ww) / 2;
    int y = pr.top + ((pr.bottom - pr.top) - wh) / 2;

    HWND dlg = CreateWindowExW(exStyle, L"DeepSeekHistoryDlg", L"历史对话", style, x, y, ww, wh,
                               hwnd_, nullptr, hInst_, &st);
    if (!dlg) return;
    EnableWindow(hwnd_, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG msg;
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(hwnd_, TRUE);
    SetForegroundWindow(hwnd_);
    if (!st.selected.empty()) LoadSession(st.selected);
}

LRESULT CALLBACK App::HistoryProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    HistoryDlgState* st = reinterpret_cast<HistoryDlgState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (m == WM_CREATE) {
        CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        st = reinterpret_cast<HistoryDlgState*>(cs->lpCreateParams);
        if (!st) return -1;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)st);
        App* app = st->app;
        RECT rc{};
        GetClientRect(h, &rc);
        int pad = app->S(14);
        int btnH = app->S(30);
        int listH = rc.bottom - pad * 2 - btnH - app->S(12);

        st->list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                                   WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY |
                                       LBS_NOINTEGRALHEIGHT,
                                   pad, pad, rc.right - pad * 2, listH, h, (HMENU)kHistList,
                                   app->hInst_, nullptr);
        SendMessageW(st->list, WM_SETFONT, (WPARAM)app->f10_, TRUE);

        int by = rc.bottom - pad - btnH;
        int bw = app->S(82);
        int gap = app->S(8);

        HWND clearBtn = CreateWindowExW(0, L"BUTTON", L"清空全部",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, pad, by,
                                        bw + app->S(24), btnH, h, (HMENU)kHistClear, app->hInst_,
                                        nullptr);
        SendMessageW(clearBtn, WM_SETFONT, (WPARAM)app->f10_, TRUE);

        st->check = CreateWindowExW(0, L"BUTTON", L"保存对话历史",
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                    pad + bw + app->S(38), by + app->S(3), app->S(170), app->S(24),
                                    h, (HMENU)kHistSave, app->hInst_, nullptr);
        SendMessageW(st->check, WM_SETFONT, (WPARAM)app->f9_, TRUE);
        SendMessageW(st->check, BM_SETCHECK, app->saveHistory_ ? BST_CHECKED : BST_UNCHECKED, 0);

        int right = rc.right - pad;
        HWND closeBtn = CreateWindowExW(0, L"BUTTON", L"关闭",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                        right - bw, by, bw, btnH, h, (HMENU)IDCANCEL, app->hInst_,
                                        nullptr);
        SendMessageW(closeBtn, WM_SETFONT, (WPARAM)app->f10_, TRUE);
        right -= bw + gap;
        HWND openBtn = CreateWindowExW(0, L"BUTTON", L"打开",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                       right - bw, by, bw, btnH, h, (HMENU)kHistOpen, app->hInst_,
                                       nullptr);
        SendMessageW(openBtn, WM_SETFONT, (WPARAM)app->f10_, TRUE);
        right -= bw + gap;
        HWND delBtn = CreateWindowExW(0, L"BUTTON", L"删除",
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                      right - bw, by, bw, btnH, h, (HMENU)kHistDelete, app->hInst_,
                                      nullptr);
        SendMessageW(delBtn, WM_SETFONT, (WPARAM)app->f10_, TRUE);

        FillHistoryList(app, st->list, st->ids);
        SetFocus(st->list);
        return 0;
    }
    if (!st) return DefWindowProcW(h, m, w, l);

    switch (m) {
        case WM_SIZE: {
            int cw = LOWORD(l), ch = HIWORD(l);
            int pad = st->app->S(14);
            int btnH = st->app->S(30);
            if (st->list) {
                MoveWindow(st->list, pad, pad, cw - pad * 2,
                           ch - pad * 2 - btnH - st->app->S(12), TRUE);
            }
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(w);
            int code = HIWORD(w);
            App* app = st->app;
            if (id == kHistList && code == LBN_DBLCLK) {
                int sel = (int)SendMessageW(st->list, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)st->ids.size()) {
                    st->selected = st->ids[sel];
                    DestroyWindow(h);
                }
                return 0;
            }
            if (id == kHistOpen || id == IDOK) {
                int sel = (int)SendMessageW(st->list, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)st->ids.size()) {
                    st->selected = st->ids[sel];
                    DestroyWindow(h);
                }
                return 0;
            }
            if (id == IDCANCEL) {
                DestroyWindow(h);
                return 0;
            }
            if (id == kHistDelete) {
                int sel = (int)SendMessageW(st->list, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)st->ids.size()) {
                    if (MessageBoxW(h, L"确定删除选中的历史对话？", L"删除历史",
                                    MB_YESNO | MB_ICONWARNING) == IDYES) {
                        std::wstring sid = st->ids[sel];
                        app->history_.Remove(sid);
                        if (app->currentSessionId_ == sid) app->currentSessionId_.clear();
                        std::wstring err;
                        if (!app->history_.Save(&err))
                            MessageBoxW(h, (L"保存历史失败：" + err).c_str(), L"错误",
                                        MB_OK | MB_ICONERROR);
                        FillHistoryList(app, st->list, st->ids);
                    }
                }
                return 0;
            }
            if (id == kHistClear) {
                if (MessageBoxW(h, L"确定清空全部历史对话？此操作不可恢复。", L"清空历史",
                                MB_YESNO | MB_ICONWARNING) == IDYES) {
                    app->history_.Clear();
                    app->currentSessionId_.clear();
                    std::wstring err;
                    if (!app->history_.Save(&err))
                        MessageBoxW(h, (L"保存历史失败：" + err).c_str(), L"错误",
                                    MB_OK | MB_ICONERROR);
                    FillHistoryList(app, st->list, st->ids);
                }
                return 0;
            }
            if (id == kHistSave) {
                app->saveHistory_ =
                    SendMessageW(st->check, BM_GETCHECK, 0, 0) == BST_CHECKED;
                if (!app->saveHistory_) app->currentSessionId_.clear();
                app->SaveCfg();
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(h);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(h, m, w, l);
}

void App::LoadSession(const std::wstring& id) {
    HistorySession* s = history_.Find(id);
    if (!s) return;

    SendMessageW(chat_, EM_SETREADONLY, FALSE, 0);
    SetWindowTextW(chat_, L"");
    SendMessageW(chat_, EM_SETREADONLY, TRUE, 0);
    chatAnswerStart_ = 0;
    messages_.clear();
    currentSessionId_ = s->id;
    RenderHistorySession(*s);

    if (!s->model.empty()) {
        SelectComboByText(cmbChatModel_, s->model);
        if (ComboText(cmbChatModel_) != s->model)
            Log(L"历史模型 " + s->model + L" 当前不可用，仅查看", Tag::Warn);
    }

    int len = GetWindowTextLengthW(chat_);
    SendMessageW(chat_, EM_SETSEL, len, len);
    SendMessageW(chat_, EM_SCROLLCARET, 0, 0);
    SetWindowTextW(lblStatus_,
                   Format(L"已加载历史 · %s%s", s->title.c_str(),
                          s->model.empty() ? L"" : (L" · " + s->model).c_str())
                       .c_str());
    SetFocus(input_);
}

void App::RenderHistorySession(const HistorySession& s) {
    CharFmt base;
    base.color = kBody;
    for (const auto& m : s.messages) {
        if (m.role == L"user") {
            ApplyRich(chat_, L"\n", base, false, ParaFmt{});
            CharFmt cf;
            cf.color = kAccentD;
            cf.back = kUserBg;
            cf.hasBack = true;
            cf.bold = true;
            cf.pt = 10;
            ParaFmt pf{12, 12, 8, 8};
            ApplyRich(chat_, L"你：" + m.content + L" ", cf, true, pf);
            messages_.emplace_back("user", W2U8(m.content));
        } else if (m.role == L"assistant") {
            ApplyRich(chat_, L"\n", base, false, ParaFmt{});
            CharFmt rf;
            rf.color = kMuted;
            rf.bold = true;
            rf.pt = 9;
            ApplyRich(chat_, L"DeepSeek\n", rf, true, ParaFmt{0, 0, 6, 2});

            if (showThinking_ && !m.thinking.empty()) {
                CharFmt tf;
                tf.color = kThink;
                tf.pt = 9;
                std::wstring tn;
                for (wchar_t c : m.thinking) {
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
            RenderMarkdown(m.content);
            if (m.aborted) {
                CharFmt af;
                af.color = kMuted;
                af.pt = 9;
                ApplyRich(chat_, L"（已停止）\n", af, false, ParaFmt{});
            }
            ApplyRich(chat_, L"\n", base, false, ParaFmt{});
            messages_.emplace_back("assistant", W2U8(m.content));
        }
    }
}

void App::ChatUser(const std::wstring& text) {
    CharFmt base;
    base.color = kBody;
    Post([this, base] { ApplyRich(chat_, L"\n", base, false, ParaFmt{}); });
    CharFmt cf;
    cf.color = kAccentD;
    cf.back = kUserBg;
    cf.hasBack = true;
    cf.bold = true;
    cf.pt = 10;
    ParaFmt pf{12, 12, 8, 8};
    Post([this, text, cf, pf] { ApplyRich(chat_, L"你：" + text + L" ", cf, true, pf); });
}

void App::ChatRole() {
    CharFmt base;
    base.color = kBody;
    Post([this, base] { ApplyRich(chat_, L"\n", base, false, ParaFmt{}); });
    CharFmt cf;
    cf.color = kMuted;
    cf.bold = true;
    cf.pt = 9;
    ParaFmt pf{0, 0, 6, 2};
    Post([this, cf, pf] {
        ApplyRich(chat_, L"DeepSeek\n", cf, true, pf);
        chatAnswerStart_ = GetWindowTextLengthW(chat_);
    });
}

void App::ChatBot(const std::wstring& chunk, bool first) {
    CharFmt cf;
    cf.color = kText;
    cf.pt = 10;
    ParaFmt pf{2, 2, 0, 6};
    Post([this, chunk, cf, first, pf] { ApplyRich(chat_, chunk, cf, first, pf); });
}

void App::ChatThink(const std::wstring& chunk, bool first) {
    CharFmt cf;
    cf.color = kThink;
    cf.pt = 9;
    ParaFmt pf{6, 6, 0, 3};
    Post([this, chunk, cf, first, pf] { ApplyRich(chat_, chunk, cf, first, pf); });
}

void App::ChatError(const std::wstring& text) {
    CharFmt cf;
    cf.color = kErr;
    cf.pt = 10;
    Post([this, text, cf] { ApplyRich(chat_, text, cf, false, ParaFmt{}); });
}

void App::OnSend() {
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

    SetWindowTextW(input_, L"");
    ChatUser(text);
    ChatRole();

    messages_.emplace_back("user", W2U8(text));
    if (messages_.size() > 20) {
        messages_.erase(messages_.begin(), messages_.begin() + (messages_.size() - 20));
    }

    if (saveHistory_) {
        if (currentSessionId_.empty() || !history_.Find(currentSessionId_)) {
            currentSessionId_ = history_.Create(model, text);
        }
        HistoryMessage hm;
        hm.role = L"user";
        hm.content = text;
        hm.ts = HistoryStore::Now();
        history_.AddMessage(currentSessionId_, hm);
        std::wstring herr;
        if (!history_.Save(&herr)) Log(L"历史保存失败：" + herr, Tag::Warn);
    }

    chatStop_ = false;
    generating_ = true;
    chatModelNow_ = model;
    SetWindowTextW(btnSend_, L"停止");
    InvalidateRect(btnSend_, nullptr, TRUE);
    SetStatus(Format(L"正在生成…（%s）", model.c_str()));

    auto msgs = messages_;
    bool showThink = showThinking_;
    std::thread([this, model, msgs, showThink] { ChatWorker(model, msgs, showThink); }).detach();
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
    for (size_t li = 0; li < lines.size(); ++li) {
        const std::wstring& line = lines[li];
        std::wstring t = Trim(line);

        if (t.rfind(L"```", 0) == 0) {
            inCode = !inCode;
            if (!inCode) ApplyRich(chat_, L"\n", base, false, ParaFmt{});
            continue;
        }
        if (inCode) {
            CharFmt cf;
            cf.color = kBody;
            cf.face = L"Consolas";
            cf.pt = 9;
            cf.back = RGB(0xed, 0xf1, 0xf7);
            cf.hasBack = true;
            ApplyRich(chat_, line + L"\n", cf, true, ParaFmt{10, 10, 0, 0});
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

    int len = GetWindowTextLengthW(chat_);
    if (chatAnswerStart_ > 0 && chatAnswerStart_ <= len) {
        SendMessageW(chat_, EM_SETREADONLY, FALSE, 0);
        SendMessageW(chat_, EM_SETSEL, chatAnswerStart_, len);
        SendMessageW(chat_, EM_REPLACESEL, FALSE, (LPARAM)L"");
        SendMessageW(chat_, EM_SETREADONLY, TRUE, 0);
    }
    chatAnswerStart_ = 0;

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
            std::wstring line = (nl == std::wstring::npos) ? tn.substr(p) : tn.substr(p, nl - p);
            ApplyRich(chat_, line + L"\n", tf, true, ParaFmt{6, 6, 0, 3});
            if (nl == std::wstring::npos) break;
            p = nl + 1;
        }
    }
    if (!reply.empty()) RenderMarkdown(reply);
    CharFmt base;
    base.color = kText;
    ApplyRich(chat_, L"\n", base, false, ParaFmt{});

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
    if (saveHistory_ && !currentSessionId_.empty() && !trimmed.empty()) {
        HistoryMessage hm;
        hm.role = L"assistant";
        hm.content = trimmed;
        hm.thinking = think;
        hm.tps = tps;
        hm.tokens = tokens;
        hm.aborted = stopped;
        hm.ts = HistoryStore::Now();
        history_.AddMessage(currentSessionId_, hm);
        std::wstring herr;
        if (!history_.Save(&herr)) Log(L"历史保存失败：" + herr, Tag::Warn);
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
    std::wstring herr;
    history_.Save(&herr);
    DestroyWindow(hwnd_);
}

LRESULT CALLBACK App::InputSubclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id,
                                    DWORD_PTR ref) {
    App* self = reinterpret_cast<App*>(ref);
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
        case ID_BTN_REFRESH:
            if (code == BN_CLICKED) RefreshModels(true);
            break;
        case ID_BTN_NEW:
            if (code == BN_CLICKED) NewChat();
            break;
        case ID_BTN_HISTORY:
            if (code == BN_CLICKED) ShowHistory();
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
        case WM_SIZE:
            Layout();
            return 0;
        case WM_GETMINMAXINFO: {
            auto mmi = reinterpret_cast<MINMAXINFO*>(l);
            mmi->ptMinTrackSize.x = S(840);
            mmi->ptMinTrackSize.y = S(660);
            return 0;
        }
        case WM_COMMAND:
            OnCommand(LOWORD(w), HIWORD(w));
            return 0;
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
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    if (!RegisterClassExW(&wc)) return false;

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    UINT dpi = GetDpiForSystem();
    if (dpi == 0) dpi = 96;
    RECT client{0, 0, MulDiv(900, (int)dpi, 96), MulDiv(760, (int)dpi, 96)};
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

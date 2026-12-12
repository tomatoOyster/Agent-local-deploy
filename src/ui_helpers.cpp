// ui_helpers.cpp - UI 绘制与 Markdown 解析辅助函数
#include "ui_helpers.h"

#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <map>
#include <string>
#include <vector>

namespace ui {
void AddMdSpan(std::vector<MdSpan>& out, const std::wstring& text, bool bold, bool italic,
               bool code, bool strike, bool muted, bool math) {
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
                   size_t depth) {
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

void StrokeRound(HDC dc, const RECT& rc, int radius, COLORREF c, int width) {
    HPEN pen = CreatePen(PS_SOLID, width, c);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void TextLine(HDC dc, const std::wstring& text, RECT rc, HFONT font, COLORREF color,
              UINT flags) {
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
}  // namespace ui

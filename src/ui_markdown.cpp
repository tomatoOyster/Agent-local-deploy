#include "ui_app.h"
#include "ui_helpers.h"

#include <cwctype>
#include <algorithm>

using namespace ui;

// ---------------- RenderInline ----------------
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
// ---------------- RenderMathBlock ----------------
void App::RenderMathBlock(const std::wstring& tex) {
    std::wstring s = LatexToUnicode(tex);
    if (s.empty()) return;
    CharFmt cf;
    cf.color = kText;
    cf.face = L"Cambria Math";
    cf.pt = 13;
    ApplyRich(chat_, s + L"\n", cf, true, ParaFmt{18, 18, 8, 8});
}
// ---------------- RenderCodeLine ----------------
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
// ---------------- RenderMarkdown ----------------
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


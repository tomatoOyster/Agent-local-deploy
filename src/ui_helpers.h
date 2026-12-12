// ui_helpers.h - 绘制、Markdown 解析等无状态 UI 辅助函数
#pragma once

#include "ui_theme.h"

#include <string>
#include <vector>

namespace ui {

HBRUSH Brush(COLORREF c);
void Fill(HDC dc, const RECT& rc, COLORREF c);
void FillRound(HDC dc, const RECT& rc, int radius, COLORREF c);
void StrokeRound(HDC dc, const RECT& rc, int radius, COLORREF c, int width = 1);
void TextLine(HDC dc, const std::wstring& text, RECT rc, HFONT font, COLORREF color,
              UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE);
void FolderIcon(HDC dc, int x, int y, COLORREF color);
void DrawBitmapFit(HDC dc, HBITMAP bmp, int x, int y, int w, int h);
void DrawBitmapTransparent(HDC dc, HBITMAP bmp, int x, int y, int w, int h);
bool LoadJpegResource(HINSTANCE inst, const wchar_t* name, HBITMAP* out);
void DrawSendButton(HDC dc, const RECT& rc, COLORREF color, bool stop);

void AddMdSpan(std::vector<MdSpan>& out, const std::wstring& text, bool bold, bool italic,
               bool code, bool strike, bool muted = false, bool math = false);
void ParseMdInline(const std::wstring& s, bool bold, bool italic, std::vector<MdSpan>& out,
                   size_t depth = 0);
std::wstring LatexToUnicode(const std::wstring& src);

}  // namespace ui

#include "ui_app.h"
#include "ui_helpers.h"
#include "agent.h"
#include "ollama.h"

#include <commctrl.h>
#include <richedit.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

using namespace ui;

// ---------------- LayoutChatFull ----------------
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
// ---------------- PaintChatMain ----------------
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
// ---------------- ClearChatItems ----------------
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
// ---------------- CreateAiRich ----------------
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
// ---------------- CreateMessageRich ----------------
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
// ---------------- BuildAiSegments ----------------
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
// ---------------- MeasureRichHeight ----------------
int App::MeasureRichHeight(HWND rich, int width, bool code) {
    if (!rich) return S(30);
    (void)width;
    int lines = (int)SendMessageW(rich, EM_GETLINECOUNT, 0, 0);
    if (lines < 1) lines = 1;
    if (code && lines > 1) --lines;
    int lineH = code ? (LineHeight(fMono_) + S(2)) : (LineHeight(f10_) + S(4));
    return std::max<int>(S(30), lines * lineH + (code ? S(14) : S(20)));
}
// ---------------- LayoutChatItems ----------------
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
// ---------------- ScrollChatToBottom ----------------
void App::ScrollChatToBottom() {
    LayoutChatItems();
    RECT cr{};
    GetClientRect(chatView_, &cr);
    chatScroll_ = std::max<int>(0, chatContentH_ - cr.bottom);
    LayoutChatItems();
}
// ---------------- ScrollChat ----------------
void App::ScrollChat(int delta) {
    chatScroll_ -= (delta / 120) * S(45);
    LayoutChatItems();
}
// ---------------- ClockText ----------------
std::wstring App::ClockText(int64_t ts) const {
    time_t t = (time_t)(ts > 0 ? ts : HistoryStore::Now());
    tm lt{};
    localtime_s(&lt, &t);
    wchar_t buf[16] = {};
    wcsftime(buf, 16, L"%H:%M", &lt);
    return buf;
}
// ---------------- CopyToClipboard ----------------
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
// ---------------- PaintChatView ----------------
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
// ---------------- OnChatViewClick ----------------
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
// ---------------- SetCopyHoverTarget ----------------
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
// ---------------- OnChatViewMouseMove ----------------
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
// ---------------- CheckCopyHover ----------------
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
// ---------------- UpdateCopyTip ----------------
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
// ---------------- HideCopyTip ----------------
void App::HideCopyTip() {
    if (copyTip_) ShowWindow(copyTip_, SW_HIDE);
}
// ---------------- RegisterBigLogoClick ----------------
void App::RegisterBigLogoClick() {
    if (!chatEmpty_ || easterEgg_) return;
    ULONGLONG now = GetTickCount64();
    if (eggLast_ == 0 || now - eggLast_ > 1000) eggClicks_ = 0;
    eggLast_ = now;
    if (++eggClicks_ >= 10) ActivateEasterEgg();
}
// ---------------- PaintEasterEgg ----------------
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
// ---------------- ActivateEasterEgg ----------------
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
// ---------------- ChatMainProc ----------------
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
// ---------------- ChatRichSubclass ----------------
LRESULT CALLBACK App::ChatRichSubclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id,
                                       DWORD_PTR ref) {
    App* self = reinterpret_cast<App*>(ref);
    if (m == WM_MOUSEWHEEL) {
        self->ScrollChat(GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}
// ---------------- CopyTipProc ----------------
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
// ---------------- ChatViewProc ----------------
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
// ---------------- ChatUser ----------------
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
// ---------------- ChatRole ----------------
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
// ---------------- ChatBot ----------------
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
// ---------------- ChatThink ----------------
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
// ---------------- ChatError ----------------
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
// ---------------- OnSend ----------------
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
// ---------------- AgentStatus ----------------
void App::AgentStatus(const std::wstring& text) {
    Post([this, text] { SetStatus(text); });
}
// ---------------- AgentWorker ----------------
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
// ---------------- ChatWorker ----------------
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
// ---------------- ChatFinish ----------------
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


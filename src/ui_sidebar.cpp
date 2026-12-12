#include "ui_app.h"
#include "ui_helpers.h"

#include <shellapi.h>
#include <windowsx.h>
#include <commctrl.h>

#include <algorithm>
#include <cmath>

using namespace ui;

// ---------------- EnsureWsAnim ----------------
void App::EnsureWsAnim() {
    size_t n = workspaces_.size();
    if (wsCollapsed_.size() != n) wsCollapsed_.resize(n, false);
    if (wsAnim_.size() != n) wsAnim_.resize(n, 1.0f);
}
// ---------------- PaintSidebar ----------------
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
// ---------------- UpdateSidebarTip ----------------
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
// ---------------- HideSidebarTip ----------------
void App::HideSidebarTip() {
    if (copyTip_) ShowWindow(copyTip_, SW_HIDE);
}
// ---------------- LayoutSearchEdit ----------------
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
// ---------------- OpenSearch ----------------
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
// ---------------- CloseSearch ----------------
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
// ---------------- OnSearchChanged ----------------
void App::OnSearchChanged() {
    if (!searchEdit_) return;
    int len = GetWindowTextLengthW(searchEdit_);
    std::wstring q((size_t)len + 1, L'\0');
    GetWindowTextW(searchEdit_, q.data(), len + 1);
    q.resize((size_t)len);
    searchQuery_ = q;
    InvalidateRect(sidebar_, nullptr, FALSE);
}
// ---------------- SessionMatches ----------------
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
// ---------------- SearchSubclass ----------------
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
// ---------------- OrderedForWorkspace ----------------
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
// ---------------- BeginSessionDrag ----------------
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
// ---------------- UpdateSessionDrag ----------------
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
// ---------------- EndSessionDrag ----------------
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
// ---------------- OnSidebarMouseMove ----------------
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
// ---------------- OnSidebarClick ----------------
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
// ---------------- OnSidebarRightClick ----------------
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
// ---------------- SidebarProc ----------------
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
// ---------------- RefreshHistorySidebar ----------------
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
// ---------------- ToggleHistorySidebar ----------------
void App::ToggleHistorySidebar(bool open) {
    sidebarTarget_ = open ? S(270) : 0;
    sidebarStartOffset_ = sidebarOffset_;
    sidebarStartTick_ = GetTickCount64();
    sidebarOpen_ = open;
    if (open) RefreshHistorySidebar();
    SetTimer(hwnd_, kSidebarTimer, 15, nullptr);
}
// ---------------- LoadSession ----------------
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
// ---------------- RenderHistorySession ----------------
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


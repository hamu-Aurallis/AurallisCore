#pragma once

#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <string>
#include "theme.hpp"

namespace aurallis {

// Theme-aware Win32 modal text/numeric input dialog (for PEQ direct value input, Rename, Playlists)
inline bool PromptTextInput(HWND owner, const std::wstring& title, const std::wstring& prompt,
                            const std::wstring& initial, std::wstring& out_text) {
    const bool light = theme::IsLightMode();
    struct State {
        std::wstring result;
        bool accepted = false;
        bool done = false;
        bool light = false;
        HWND edit = nullptr;
        HFONT font = nullptr;
        HBRUSH bg_brush = nullptr;
        HBRUSH edit_brush = nullptr;
    } st;
    st.light = light;

    auto wnd_proc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        auto* s = reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        switch (msg) {
            case WM_CREATE: {
                auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
                s = reinterpret_cast<State*>(cs->lpCreateParams);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
                return 0;
            }
            case WM_ERASEBKGND: {
                if (s && s->bg_brush) {
                    RECT rc{};
                    GetClientRect(hwnd, &rc);
                    FillRect(reinterpret_cast<HDC>(wp), &rc, s->bg_brush);
                    return 1;
                }
                break;
            }
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLORDLG: {
                HDC hdc = reinterpret_cast<HDC>(wp);
                if (s && s->light) {
                    SetTextColor(hdc, RGB(28, 36, 52));
                    SetBkColor(hdc, RGB(244, 248, 254));
                } else {
                    SetTextColor(hdc, RGB(224, 230, 240));
                    SetBkColor(hdc, RGB(19, 24, 34));
                }
                return reinterpret_cast<LRESULT>(s ? s->bg_brush : GetStockObject(BLACK_BRUSH));
            }
            case WM_CTLCOLOREDIT: {
                HDC hdc = reinterpret_cast<HDC>(wp);
                if (s && s->light) {
                    SetTextColor(hdc, RGB(20, 26, 38));
                    SetBkColor(hdc, RGB(255, 255, 255));
                } else {
                    SetTextColor(hdc, RGB(244, 247, 252));
                    SetBkColor(hdc, RGB(11, 14, 19));
                }
                return reinterpret_cast<LRESULT>(s ? s->edit_brush : GetStockObject(BLACK_BRUSH));
            }
            case WM_COMMAND: {
                if (LOWORD(wp) == IDOK && s) {
                    int len = GetWindowTextLengthW(s->edit);
                    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
                    GetWindowTextW(s->edit, buf.data(), len + 1);
                    buf.resize(static_cast<size_t>(len));
                    size_t a = buf.find_first_not_of(L" \t\r\n");
                    size_t b = buf.find_last_not_of(L" \t\r\n");
                    if (a != std::wstring::npos) s->result = buf.substr(a, b - a + 1);
                    else s->result.clear();
                    s->accepted = !s->result.empty();
                    s->done = true;
                    DestroyWindow(hwnd);
                    return 0;
                }
                if (LOWORD(wp) == IDCANCEL && s) {
                    s->accepted = false;
                    s->done = true;
                    DestroyWindow(hwnd);
                    return 0;
                }
                break;
            }
            case WM_CLOSE:
                if (s) { s->accepted = false; s->done = true; }
                DestroyWindow(hwnd);
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    };

    static const wchar_t* kCls = L"AurallisPromptDialog";
    static bool registered = false;
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kCls;
        RegisterClassExW(&wc);
        registered = true;
    }

    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    auto sx = [dpi](int v) { return MulDiv(v, static_cast<int>(dpi), 96); };

    int w = sx(400), h = sx(158);
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (owner) {
        RECT orc{};
        GetWindowRect(owner, &orc);
        x = orc.left + ((orc.right - orc.left) - w) / 2;
        y = orc.top + ((orc.bottom - orc.top) - h) / 2;
    }

    st.bg_brush = CreateSolidBrush(light ? RGB(244, 248, 254) : RGB(19, 24, 34));
    st.edit_brush = CreateSolidBrush(light ? RGB(255, 255, 255) : RGB(11, 14, 19));
    st.font = CreateFontW(-sx(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, kCls, title.c_str(),
                               WS_POPUP | WS_CAPTION | WS_SYSMENU,
                               x, y, w, h, owner, nullptr, hinst, &st);
    if (!dlg) {
        DeleteObject(st.bg_brush); DeleteObject(st.edit_brush); DeleteObject(st.font);
        return false;
    }

    BOOL dark = light ? FALSE : TRUE;
    DwmSetWindowAttribute(dlg, 20, &dark, sizeof(dark));

    RECT cr{};
    GetClientRect(dlg, &cr);
    int cw = cr.right - cr.left;
    int pad = sx(16);

    HWND lbl = CreateWindowExW(0, L"STATIC", prompt.c_str(),
                               WS_CHILD | WS_VISIBLE | SS_LEFT,
                               pad, sx(12), cw - pad * 2, sx(20), dlg, nullptr, hinst, nullptr);
    st.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", initial.c_str(),
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                              pad, sx(36), cw - pad * 2, sx(28), dlg, reinterpret_cast<HMENU>(101), hinst, nullptr);
    HWND cancel_btn = CreateWindowExW(0, L"BUTTON", L"キャンセル",
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                      cw - pad - sx(184), sx(76), sx(86), sx(30), dlg, reinterpret_cast<HMENU>(IDCANCEL), hinst, nullptr);
    HWND ok_btn = CreateWindowExW(0, L"BUTTON", L"決定",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                  cw - pad - sx(90), sx(76), sx(90), sx(30), dlg, reinterpret_cast<HMENU>(IDOK), hinst, nullptr);

    SendMessageW(lbl, WM_SETFONT, reinterpret_cast<WPARAM>(st.font), TRUE);
    SendMessageW(st.edit, WM_SETFONT, reinterpret_cast<WPARAM>(st.font), TRUE);
    SendMessageW(cancel_btn, WM_SETFONT, reinterpret_cast<WPARAM>(st.font), TRUE);
    SendMessageW(ok_btn, WM_SETFONT, reinterpret_cast<WPARAM>(st.font), TRUE);
    SendMessageW(st.edit, EM_SETSEL, 0, -1);

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetFocus(st.edit);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_RETURN) {
                SendMessageW(dlg, WM_COMMAND, IDOK, 0);
                continue;
            }
            if (msg.wParam == VK_ESCAPE) {
                SendMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
                continue;
            }
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    DeleteObject(st.bg_brush);
    DeleteObject(st.edit_brush);
    DeleteObject(st.font);

    if (st.accepted) {
        out_text = st.result;
        return true;
    }
    return false;
}

} // namespace aurallis

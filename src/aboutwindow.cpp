#include "mainwindow.hpp"
#include <commctrl.h>
#include <gdiplus.h>
#include <mmsystem.h>
#include <objidl.h>
#include <windowsx.h>
#include <winver.h>
#include <sddl.h>
#include <fstream>
#include <memory>
#include <map>
#include <string>
#include <vector>
#include <cstring>

#include "net.hpp"
#include "res.hpp"
#include "resource.h"
#include "translations.hpp"
#include <winerror.h>

using namespace Gdiplus;
using namespace l10n;

static const wchar_t kAboutRepoUrl[] = L"https://github.com/DanielMTeam/lunabox";
static const BYTE kKonamiSequence[] = {
    VK_UP, VK_UP, VK_DOWN, VK_DOWN,
    VK_LEFT, VK_RIGHT, VK_LEFT, VK_RIGHT,
    'B', 'A'
};
static HWND g_AboutDialog = NULL;
static HWND g_AboutLogo = NULL;
static HWND g_AboutName = NULL;
static HWND g_AboutVersion = NULL;
static HWND g_AboutLicense = NULL;
static HWND g_AboutLink = NULL;
static HWND g_AboutCopyright = NULL;
static HFONT g_AboutFont = NULL;
static HFONT g_AboutTitleFont = NULL;
static HFONT g_AboutLinkFont = NULL;
static HICON g_AboutIcon = NULL;
static int g_AboutAngle = 0;
static int g_AboutStage = 0;
static int g_AboutKonamiPos = 0;

static std::wstring AboutVersionText() {
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(NULL, path, MAX_PATH)) return L"v0.0.1";
    DWORD dummy = 0;
    DWORD size = GetFileVersionInfoSizeW(path, &dummy);
    if (!size) return L"v0.0.1";
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path, 0, size, data.data())) return L"v0.0.1";
    VS_FIXEDFILEINFO* version = NULL;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&version), &length))
        return L"v0.0.1";
    if (!version || version->dwSignature != 0xfeef04bd) return L"v0.0.1";
    wchar_t text[64];
    wsprintfW(text, L"v%u.%u.%u", HIWORD(version->dwFileVersionMS),
              LOWORD(version->dwFileVersionMS), HIWORD(version->dwFileVersionLS));
    return text;
}

static void AboutApplySecret() {
    SetWindowTextW(g_AboutName,
                   L"\x41A\x43E\x440\x43E\x431\x43A\x430 \x434\x43B\x44F \x43B\x443\x43D\x43D\x44B\x445 "
                   L"\x43F\x440\x438\x43B\x43E\x436\x435\x43D\x438\x439");
    ShowWindow(g_AboutLicense, SW_HIDE);
    ShowWindow(g_AboutLink, SW_HIDE);
    SetWindowTextW(g_AboutCopyright, L"With love from DM Team, <ivan2282@ivan2282.com>");
    InvalidateRect(g_AboutDialog, NULL, TRUE);
}

static LRESULT CALLBACK AboutWindowProc(HWND window, UINT message,
                                        WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_KEYDOWN:
            if (wParam == kKonamiSequence[g_AboutKonamiPos]) {
                ++g_AboutKonamiPos;
            } else {
                g_AboutKonamiPos = wParam == kKonamiSequence[0] ? 1 : 0;
            }
            if (g_AboutKonamiPos == (int)(sizeof(kKonamiSequence) / sizeof(kKonamiSequence[0]))) {
                g_AboutKonamiPos = 0;
                if (g_AboutStage == 0) {
                    g_AboutStage = 1;
                    SetTimer(window, 1, 30, NULL);
                    InvalidateRect(g_AboutLogo, NULL, FALSE);
                }
            }
            break;
            return 0;

        case WM_TIMER:
            if (wParam == 1 && g_AboutStage >= 1) {
                g_AboutAngle = (g_AboutAngle + 6) % 360;
                InvalidateRect(g_AboutLogo, NULL, FALSE);
            }
            return 0;

        case WM_COMMAND:
            if (LOWORD(wParam) == 2004) {
                DestroyWindow(window);
                return 0;
            }
            if (HIWORD(wParam) == STN_CLICKED && LOWORD(wParam) == 2005) {
                ShellExecuteW(NULL, L"open", kAboutRepoUrl, NULL, NULL, SW_SHOWNORMAL);
                return 0;
            }
            break;

        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wParam;
            SetBkMode(dc, TRANSPARENT);
            if ((HWND)lParam == g_AboutLink)
                SetTextColor(dc, RGB(0, 0, 170));
            return (LRESULT)GetStockObject(WHITE_BRUSH);
        }

        case WM_CLOSE:
            DestroyWindow(window);
            return 0;

        case WM_DESTROY:
            if (g_AboutFont) { DeleteObject(g_AboutFont); g_AboutFont = NULL; }
            if (g_AboutTitleFont) { DeleteObject(g_AboutTitleFont); g_AboutTitleFont = NULL; }
            if (g_AboutLinkFont) { DeleteObject(g_AboutLinkFont); g_AboutLinkFont = NULL; }
            if (g_AboutIcon) { DestroyIcon(g_AboutIcon); g_AboutIcon = NULL; }
            g_AboutDialog = NULL;
            g_AboutLogo = NULL;
            g_AboutName = NULL;
            g_AboutVersion = NULL;
            g_AboutLicense = NULL;
            g_AboutLink = NULL;
            g_AboutCopyright = NULL;
            g_AboutStage = 0;
            g_AboutAngle = 0;
            g_AboutKonamiPos = 0;
            return 0;

        default:
            return DefWindowProcW(window, message, wParam, lParam);
    }
    return 0;
}

static LRESULT CALLBACK AboutLogoWindowProc(HWND window, UINT message,
                                            WPARAM wParam, LPARAM lParam) {
    if (message == WM_SETCURSOR) {
        SetCursor(LoadCursorW(NULL, g_AboutStage >= 1 ? IDC_HAND : IDC_ARROW));
        return TRUE;
    }
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP) {
        if (message == WM_LBUTTONUP && g_AboutStage == 1) {
            g_AboutStage = 2;
            AboutApplySecret();
        }
        return 0;
    }
    if (message == WM_PAINT) {
        PAINTSTRUCT paint;
        HDC hdc = BeginPaint(window, &paint);
        RECT rect;
        GetClientRect(window, &rect);
        Graphics graphics(hdc);
        graphics.SetSmoothingMode(SmoothingModeAntiAlias);
        graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        if (g_AboutIcon) {
            std::unique_ptr<Bitmap> bitmap(Bitmap::FromHICON(g_AboutIcon));
            if (bitmap) {
                REAL sourceWidth = (REAL)bitmap->GetWidth();
                REAL sourceHeight = (REAL)bitmap->GetHeight();
                if (sourceWidth > 0 && sourceHeight > 0) {
                    graphics.TranslateTransform((REAL)rect.right / 2.0f,
                                                (REAL)rect.bottom / 2.0f);
                    if (g_AboutStage >= 1)
                        graphics.RotateTransform((REAL)g_AboutAngle);
                    graphics.TranslateTransform(-(REAL)rect.right / 2.0f,
                                                -(REAL)rect.bottom / 2.0f);
                    RectF destination(0, 0, (REAL)rect.right, (REAL)rect.bottom);
                    graphics.DrawImage(bitmap.get(), destination, 0, 0,
                                       sourceWidth, sourceHeight, UnitPixel);
                }
            }
        }
        EndPaint(window, &paint);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void ShowAbout(HWND owner) {
    const wchar_t* aboutClass = L"LunaBoxAbout";
    const wchar_t* logoClass = L"LunaBoxAboutLogo";
    static bool registered = false;
    if (!registered) {
        WNDCLASSW windowClass = {};
        windowClass.lpfnWndProc = AboutWindowProc;
        windowClass.hInstance = GetModuleHandleW(NULL);
        windowClass.hCursor = LoadCursorW(NULL, IDC_ARROW);
        windowClass.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        windowClass.lpszClassName = aboutClass;

        WNDCLASSW logoClassDef = {};
        logoClassDef.lpfnWndProc = AboutLogoWindowProc;
        logoClassDef.hInstance = GetModuleHandleW(NULL);
        logoClassDef.hCursor = LoadCursorW(NULL, IDC_ARROW);
        logoClassDef.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        logoClassDef.lpszClassName = logoClass;

        registered = RegisterClassW(&windowClass) != 0 &&
                     RegisterClassW(&logoClassDef) != 0;
    }
    if (!registered || g_AboutDialog) return;

    EnableWindow(owner, FALSE);
    g_AboutDialog = CreateWindowExW(WS_EX_DLGMODALFRAME, aboutClass,
                                    l10n::Tr(STR_ABOUT_TITLE),
                                    WS_CAPTION | WS_SYSMENU,
                                    CW_USEDEFAULT, CW_USEDEFAULT, ScaleDpi(470), ScaleDpi(225),
                                    owner, NULL, GetModuleHandleW(NULL), NULL);
    if (!g_AboutDialog) {
        EnableWindow(owner, TRUE);
        return;
    }

    g_AboutIcon = static_cast<HICON>(LoadImageW(GetModuleHandleW(NULL),
                                                MAKEINTRESOURCEW(IDI_LOGO),
                                                IMAGE_ICON, 256, 256, LR_DEFAULTCOLOR));
    g_AboutFont = CreateUIFont(15);
    g_AboutTitleFont = CreateUIFont(18);
    g_AboutLinkFont = CreateUIFont(15);
    LOGFONTW linkLogFont;
    GetObjectW(g_AboutLinkFont, sizeof(linkLogFont), &linkLogFont);
    linkLogFont.lfUnderline = TRUE;
    HFONT linkFont = CreateFontIndirectW(&linkLogFont);
    DeleteObject(g_AboutLinkFont);
    g_AboutLinkFont = linkFont;

    g_AboutLogo = CreateWindowExW(0, logoClass, NULL, WS_CHILD | WS_VISIBLE,
                                  ScaleDpi(20), ScaleDpi(28), ScaleDpi(96), ScaleDpi(96), g_AboutDialog, NULL,
                                  GetModuleHandleW(NULL), NULL);

    g_AboutName = CreateWindowExW(0, L"STATIC", L"LunaBox", WS_CHILD | WS_VISIBLE,
                                  ScaleDpi(130), ScaleDpi(20), ScaleDpi(320), ScaleDpi(28), g_AboutDialog, NULL,
                                  GetModuleHandleW(NULL), NULL);
    g_AboutVersion = CreateWindowExW(0, L"STATIC", AboutVersionText().c_str(),
                                     WS_CHILD | WS_VISIBLE,
                                     ScaleDpi(130), ScaleDpi(52), ScaleDpi(320), ScaleDpi(18), g_AboutDialog, NULL,
                                     GetModuleHandleW(NULL), NULL);
    g_AboutLicense = CreateWindowExW(0, L"STATIC", L"Licensed under GPLv2 - ",
                                     WS_CHILD | WS_VISIBLE,
                                     ScaleDpi(130), ScaleDpi(82), ScaleDpi(320), ScaleDpi(18), g_AboutDialog, NULL,
                                     GetModuleHandleW(NULL), NULL);

    std::wstring licensePrefix = L"Licensed under GPLv2 - ";
    HDC dc = GetDC(g_AboutDialog);
    HFONT previousFont = (HFONT)SelectObject(dc, g_AboutFont);
    SIZE prefixSize;
    GetTextExtentPoint32W(dc, licensePrefix.c_str(), (INT)licensePrefix.size(),
                          &prefixSize);
    SelectObject(dc, previousFont);
    ReleaseDC(g_AboutDialog, dc);

    g_AboutLink = CreateWindowExW(0, L"STATIC", L"Repo",
                                  WS_CHILD | WS_VISIBLE | SS_NOTIFY,
                                  ScaleDpi(130) + prefixSize.cx, ScaleDpi(82), ScaleDpi(80), ScaleDpi(18),
                                  g_AboutDialog, (HMENU)2005,
                                  GetModuleHandleW(NULL), NULL);
    g_AboutCopyright = CreateWindowExW(0, L"STATIC", L"Copyright 2026 - DM Team, ivan2282",
                                       WS_CHILD | WS_VISIBLE,
                                       ScaleDpi(130), ScaleDpi(106), ScaleDpi(320), ScaleDpi(18), g_AboutDialog, NULL,
                                       GetModuleHandleW(NULL), NULL);
    HWND okButton = CreateWindowExW(0, L"BUTTON", L"OK",
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                    ScaleDpi(375), ScaleDpi(155), ScaleDpi(70), ScaleDpi(26), g_AboutDialog, (HMENU)2004,
                                    GetModuleHandleW(NULL), NULL);

    SendMessageW(g_AboutDialog, WM_SETFONT, (WPARAM)g_AboutFont, TRUE);
    SendMessageW(g_AboutLogo, WM_SETFONT, (WPARAM)g_AboutFont, TRUE);
    SendMessageW(g_AboutName, WM_SETFONT, (WPARAM)g_AboutTitleFont, TRUE);
    SendMessageW(g_AboutVersion, WM_SETFONT, (WPARAM)g_AboutFont, TRUE);
    SendMessageW(g_AboutLicense, WM_SETFONT, (WPARAM)g_AboutFont, TRUE);
    SendMessageW(g_AboutLink, WM_SETFONT, (WPARAM)g_AboutLinkFont, TRUE);
    SendMessageW(g_AboutCopyright, WM_SETFONT, (WPARAM)g_AboutFont, TRUE);
    SendMessageW(okButton, WM_SETFONT, (WPARAM)g_AboutFont, TRUE);

    ShowWindow(g_AboutDialog, SW_SHOW);
    UpdateWindow(g_AboutDialog);
    SetFocus(g_AboutDialog);

    MSG message;
    while (g_AboutDialog && GetMessageW(&message, NULL, 0, 0)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
}

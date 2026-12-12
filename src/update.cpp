#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <string>
#include <memory>
#include <cstring>
#include <stdarg.h>
#include <stdio.h>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <vector>
#include "net.hpp"
#include "resource.h"
#include "main.hpp"
#include "translations.hpp"
#include "main.hpp"

using namespace l10n;

constexpr const wchar_t* UPDATE_MUTEX_NAME = L"Local\\com.ivan2282.lunabox";

bool kill_process_by_image_path(const std::wstring& imagePath) noexcept {
    wchar_t canonical[MAX_PATH];
    if (GetFullPathNameW(imagePath.c_str(), MAX_PATH, canonical, nullptr) == 0)
        return false;

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;

    bool killed = false;
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (entry.th32ProcessID == GetCurrentProcessId())
                continue;
            HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ |
                                             PROCESS_TERMINATE, FALSE, entry.th32ProcessID);
            wchar_t path[MAX_PATH];
            if (process && GetModuleFileNameExW(process, nullptr, path, MAX_PATH)) {
                wchar_t processPath[MAX_PATH];
                if (GetFullPathNameW(path, MAX_PATH, processPath, nullptr) &&
                    lstrcmpiW(canonical, processPath) == 0) {
                    if (TerminateProcess(process, 0)) {
                        WaitForSingleObject(process, 2000);
                        killed = true;
                    }
                }
            }
            if (process) CloseHandle(process);
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return killed;
}

struct UpdateContext {
    std::wstring targetPath;
};

HWND g_update_window = nullptr;
HWND g_update_progress = nullptr;
HFONT g_update_font = nullptr;
HICON g_update_icon = nullptr;
bool g_update_result = false;
bool g_done_continue = false;
DWORD g_update_start_ticks = 0;
DWORD g_update_done_ticks = 0;
bool g_update_finish_pending = false;

constexpr UINT_PTR UPDATE_TIMER_ID = 1;
constexpr UINT UPDATE_TIMER_TICK_MS = 100;
constexpr int UPDATE_PROGRESS_MAX = 85;
constexpr DWORD UPDATE_HOLD_MS = 600;

constexpr int UPDATE_ICON_SIZE = 44;
constexpr int UPDATE_ICON_LEFT = 24;
constexpr int UPDATE_ICON_TOP = 20;
constexpr int UPDATE_LABEL_LEFT = UPDATE_ICON_LEFT + UPDATE_ICON_SIZE + 8;
constexpr int UPDATE_LABEL_WIDTH = WINDOW_WIDTH - UPDATE_LABEL_LEFT - CONTROL_PADDING;
constexpr int UPDATE_PROGRESS_TOP = 80;

constexpr int DONE_WINDOW_WIDTH = 400;
constexpr int DONE_WINDOW_HEIGHT = 150;
constexpr int DONE_ICON_LEFT = 24;
constexpr int DONE_ICON_TOP = 32;
constexpr int DONE_LABEL_LEFT = DONE_ICON_LEFT + UPDATE_ICON_SIZE + 8;
constexpr int DONE_BUTTON_TOP = 108;
constexpr int DONE_BUTTON_WIDTH = 80;
constexpr int DONE_BUTTON_HEIGHT = 26;
constexpr int DONE_BUTTON_GAP = 12;
constexpr int DLG_DONE_CLOSE = 1000;
constexpr int DLG_DONE_CONTINUE = 1001;

void draw_icon_at(HDC target, HICON icon, int x, int y, int width, int height) noexcept {
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC mem = CreateCompatibleDC(target);
    HBITMAP dib = CreateDIBSection(target, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!mem || !dib || !bits) {
        if (dib) DeleteObject(dib);
        if (mem) DeleteDC(mem);
        return;
    }
    memset(bits, 0, static_cast<size_t>(width) * height * 4);
    HBITMAP old = static_cast<HBITMAP>(SelectObject(mem, dib));
    DrawIconEx(mem, 0, 0, icon, width, height, 0, nullptr, DI_NORMAL);
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    AlphaBlend(target, x, y, width, height, mem, 0, 0, width, height, blend);
    SelectObject(mem, old);
    DeleteObject(dib);
    DeleteDC(mem);
}

void try_close_update_window(HWND hwnd) noexcept {
    if (!g_update_finish_pending)
        return;
    DWORD elapsed = g_update_done_ticks - g_update_start_ticks;
    if (elapsed < UPDATE_HOLD_MS) {
        DWORD held = GetTickCount() - g_update_done_ticks;
        if (held < UPDATE_HOLD_MS)
            return;
    }
    DestroyWindow(hwnd);
}

LRESULT CALLBACK update_window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept {
    switch (msg) {
        case WM_UPDATE_DONE:
            g_update_result = (wParam != 0);
            if (g_update_result && g_update_progress)
                SendMessageW(g_update_progress, PBM_SETPOS, 100, 0);
            g_update_finish_pending = true;
            g_update_done_ticks = GetTickCount();
            try_close_update_window(hwnd);
            return 0;
        case WM_TIMER:
            if (wParam == UPDATE_TIMER_ID) {
                LRESULT position = SendMessageW(g_update_progress, PBM_GETPOS, 0, 0);
                if (position < UPDATE_PROGRESS_MAX)
                    SendMessageW(g_update_progress, PBM_SETPOS, position + 1, 0);
                try_close_update_window(hwnd);
            }
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, UPDATE_TIMER_ID);
            if (g_update_font) {
                DeleteObject(g_update_font);
                g_update_font = nullptr;
            }
            PostQuitMessage(0);
            return 0;
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wParam;
            SetBkColor(dc, GetSysColor(COLOR_BTNFACE));
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

DWORD WINAPI update_thread_proc(LPVOID param) noexcept {
    std::unique_ptr<UpdateContext> ctx(static_cast<UpdateContext*>(param));

    wchar_t self_path[MAX_PATH];
    DWORD self_len = GetModuleFileNameW(nullptr, self_path, MAX_PATH);
    bool copied = false;
    if (self_len > 0 && self_len < MAX_PATH) {
        for (int attempt = 0; attempt < 25; ++attempt) {
            if (CopyFileW(self_path, ctx->targetPath.c_str(), FALSE)) {
                copied = true;
                break;
            }
            Sleep(200);
        }
    }

    PostMessageW(g_update_window, WM_UPDATE_DONE, copied ? 1 : 0, 0);
    return 0;
}

bool show_update_ui(HINSTANCE instance, const std::wstring& targetPath) noexcept {
    g_update_result = false;

    WNDCLASSW wc = {};
    wc.lpfnWndProc   = update_window_proc;
    wc.hInstance     = instance;
    wc.lpszClassName = L"LunaBoxUpdate";
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    if (!RegisterClassW(&wc))
        return false;

    g_update_window = CreateWindowExW(
        0, L"LunaBoxUpdate", l10n::Tr(STR_TITLE),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        CW_USEDEFAULT, CW_USEDEFAULT,
        ScaleDpi(WINDOW_WIDTH), ScaleDpi(WINDOW_HEIGHT),
        nullptr, nullptr, instance, nullptr);
    if (!g_update_window)
        return false;

    NONCLIENTMETRICSW ncm = { sizeof(NONCLIENTMETRICSW) };
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICSW), &ncm, 0))
        g_update_font = CreateFontIndirectW(&ncm.lfMessageFont);

    HWND label = CreateWindowExW(
        0, L"STATIC", l10n::Tr(STR_UPDATING),
        WS_CHILD | WS_VISIBLE,
        ScaleDpi(CONTROL_PADDING), ScaleDpi(CONTROL_PADDING),
        ScaleDpi(CONTROL_WIDTH), ScaleDpi(LABEL_HEIGHT),
        g_update_window, nullptr, instance, nullptr);

    HWND progress = CreateWindowExW(
        0, PROGRESS_CLASSW, nullptr,
        WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
        ScaleDpi(CONTROL_PADDING), ScaleDpi(CONTROL_PADDING) + ScaleDpi(LABEL_HEIGHT) + ScaleDpi(10),
        ScaleDpi(CONTROL_WIDTH), ScaleDpi(PROGRESS_HEIGHT),
        g_update_window, nullptr, instance, nullptr);

    if (!label || !progress)
        return false;

    g_update_progress = progress;
    SendMessageW(progress, PBM_SETRANGE32, 0, 100);
    SendMessageW(progress, PBM_SETPOS, 0, 0);
    if (g_update_font && label)
        SendMessageW(label, WM_SETFONT, (WPARAM)g_update_font, TRUE);

    g_update_start_ticks = GetTickCount();
    SetTimer(g_update_window, UPDATE_TIMER_ID, UPDATE_TIMER_TICK_MS, nullptr);

    ShowWindow(g_update_window, SW_SHOW);
    UpdateWindow(g_update_window);

    std::unique_ptr<UpdateContext> ctx(new UpdateContext());
    ctx->targetPath = targetPath;
    CreateThread(nullptr, 0, update_thread_proc, ctx.release(), 0, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return g_update_result;
}

bool run_update(HINSTANCE instance, const std::wstring& targetPath) noexcept {
    HANDLE mutex = CreateMutexW(nullptr, FALSE, UPDATE_MUTEX_NAME);
    kill_process_by_image_path(targetPath);
    if (mutex) {
        WaitForSingleObject(mutex, 3000);
    }
    bool ok = show_update_ui(instance, targetPath);
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return ok;
}

void show_error_message(std::wstring_view message, HWND parent = nullptr) noexcept {
    MessageBoxW(parent, message.data(), l10n::Tr(STR_TITLE), MB_ICONERROR);
}

int run_update_mode(HINSTANCE instance, const std::wstring& targetPath) noexcept {
    if (!run_update(instance, targetPath)) {
        show_error_message(l10n::Tr(STR_UPDATE_FAILED));
        return 1;
    }

    wchar_t self_path[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, self_path, MAX_PATH)) {
        show_error_message(l10n::Tr(STR_UPDATE_FAILED));
        return 1;
    }

    std::wstring cmdline = L"\"" + targetPath + L"\" --finishme \"" + self_path + L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(targetPath.c_str(), &cmdline[0], nullptr, nullptr, FALSE, 0,
                        nullptr, nullptr, &si, &pi))
        return 1;
    if (pi.hProcess) CloseHandle(pi.hProcess);
    if (pi.hThread) CloseHandle(pi.hThread);
    return 0;
}

int run_finisher_mode(const std::wstring& cleanupPath) noexcept {
    wchar_t self_path[MAX_PATH];
    DWORD self_len = GetModuleFileNameW(nullptr, self_path, MAX_PATH);
    bool cleaning_self = (self_len > 0 && self_len < MAX_PATH) &&
                         (lstrcmpiW(self_path, cleanupPath.c_str()) == 0);

    if (!cleaning_self) {
        kill_process_by_image_path(cleanupPath);
        for (int attempt = 0; attempt < 15; ++attempt) {
            if (DeleteFileW(cleanupPath.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND)
                break;
            Sleep(150);
        }
    }

    MessageBoxW(nullptr, l10n::Tr(STR_UPDATE_FINISHED), l10n::Tr(STR_TITLE),
                MB_OK | MB_ICONINFORMATION);

    std::wstring cmdline = L"\"" + std::wstring(self_path) + L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(self_path, &cmdline[0], nullptr, nullptr, FALSE, 0,
                        nullptr, nullptr, &si, &pi)) {
        if (pi.hProcess) CloseHandle(pi.hProcess);
        if (pi.hThread) CloseHandle(pi.hThread);
    }
    return 0;
}


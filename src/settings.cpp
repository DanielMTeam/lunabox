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
#include <shlwapi.h>

#include "net.hpp"
#include "res.hpp"
#include "resource.h"
#include "translations.hpp"
#include <winerror.h>


using namespace l10n;

static HWND g_SettingsDialog = NULL;
static HWND g_SettingsLanguageCombo = NULL;
static HWND g_SettingsCacheCombo = NULL;
static HWND g_SettingsPlatformCombo = NULL;
static HFONT g_SettingsFont = NULL;

static const DWORD kOneDaySeconds = 24 * 60 * 60;
static const DWORD kThirtyDaysSeconds = 30 * kOneDaySeconds;

enum CacheMode {
    CACHE_NONE = 0,
    CACHE_SESSION = 1,
    CACHE_MEDIA = 2,
    CACHE_PERSISTENT = 3
};

static void LoadContentLanguage() {
    HKEY key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\LunaBox", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        wchar_t language[16] = L"en";
        DWORD size = sizeof(language);
        DWORD type = REG_SZ;
        if (RegQueryValueExW(key, L"Language", NULL, &type,
                             reinterpret_cast<BYTE*>(language), &size) == ERROR_SUCCESS)
            g_ContentLanguage = language;
        RegCloseKey(key);
    }
    if (g_ContentLanguage != L"en" && g_ContentLanguage != L"ru" &&
        g_ContentLanguage != L"kk" && g_ContentLanguage != L"ua" &&
        g_ContentLanguage != L"be")
        g_ContentLanguage = L"en";
    l10n::SetLanguage(g_ContentLanguage);
}

static void SaveContentLanguage() {
    HKEY key = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LunaBox", 0, NULL, 0,
                        KEY_WRITE, NULL, &key, NULL) == ERROR_SUCCESS) {
        RegSetValueExW(key, L"Language", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(g_ContentLanguage.c_str()),
                       (DWORD)((g_ContentLanguage.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }
}

static void LoadCacheMode() {
    HKEY key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\LunaBox", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        DWORD value = (DWORD)CACHE_MEDIA;
        DWORD size = sizeof(value);
        DWORD type = REG_DWORD;
        if (RegQueryValueExW(key, L"CacheMode", NULL, &type,
                             reinterpret_cast<BYTE*>(&value), &size) == ERROR_SUCCESS &&
            value >= CACHE_NONE && value <= CACHE_PERSISTENT)
            g_CacheMode = (int)value;
        RegCloseKey(key);
    }
}

static void SaveCacheMode() {
    HKEY key = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LunaBox", 0, NULL, 0,
                        KEY_WRITE, NULL, &key, NULL) == ERROR_SUCCESS) {
        DWORD value = (DWORD)g_CacheMode;
        RegSetValueExW(key, L"CacheMode", 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&value), sizeof(value));
        RegCloseKey(key);
    }
}

static void LoadPlatformPreference() {
    HKEY key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\LunaBox", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        wchar_t platform[32] = L"auto";
        DWORD size = sizeof(platform);
        DWORD type = REG_SZ;
        if (RegQueryValueExW(key, L"Platform", NULL, &type,
                             reinterpret_cast<BYTE*>(platform), &size) == ERROR_SUCCESS)
            g_PlatformPreference = platform;
        RegCloseKey(key);
    }
    if (g_PlatformPreference != L"auto" && g_PlatformPreference != L"all" &&
        g_PlatformPreference != L"windows_xp" && g_PlatformPreference != L"windows_vista" &&
        g_PlatformPreference != L"windows_7")
        g_PlatformPreference = L"auto";
}

static void SavePlatformPreference() {
    HKEY key = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LunaBox", 0, NULL, 0,
                        KEY_WRITE, NULL, &key, NULL) == ERROR_SUCCESS) {
        RegSetValueExW(key, L"Platform", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(g_PlatformPreference.c_str()),
                       (DWORD)((g_PlatformPreference.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }
}

static bool DataSessionEnabled() {
    return g_CacheMode != CACHE_NONE;
}

static bool DataDiskEnabled() {
    return g_CacheMode == CACHE_PERSISTENT;
}

static bool MediaDiskEnabled() {
    return g_CacheMode != CACHE_NONE;
}

static DWORD DataTtlSeconds() {
    return kThirtyDaysSeconds;
}

static DWORD MediaTtlSeconds() {
    return g_CacheMode == CACHE_PERSISTENT ? kThirtyDaysSeconds : kOneDaySeconds;
}

static void ClearCatalogCache();

static void ApplyCacheModePolicy() {
    switch (g_CacheMode) {
        case CACHE_NONE:
        case CACHE_SESSION:
            ClearLunaBoxCache();
            break;
        case CACHE_MEDIA:
            ClearCatalogCache();
            break;
        case CACHE_PERSISTENT:
            break;
    }
}

static LRESULT CALLBACK SettingsWindowProc(HWND window, UINT message,
                                           WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_COMMAND:
            if (LOWORD(wParam) == 2002) {
                static const wchar_t* languages[] = {L"en", L"ru", L"kk", L"ua", L"be"};
                static const wchar_t* platforms[] = {L"auto", L"all", L"windows_xp", L"windows_vista", L"windows_7"};
                LRESULT selected = SendMessageW(g_SettingsLanguageCombo, CB_GETCURSEL, 0, 0);
                LRESULT previousLanguage = -1;
                for (INT index = 0; index < 5; ++index)
                    if (g_ContentLanguage == languages[index]) previousLanguage = index;
                bool cacheChanged = false;
                LRESULT cacheSelection = SendMessageW(g_SettingsCacheCombo, CB_GETCURSEL, 0, 0);
                if (cacheSelection >= 0 && cacheSelection <= CACHE_PERSISTENT &&
                    (int)cacheSelection != g_CacheMode) {
                    cacheChanged = true;
                    g_CacheMode = (int)cacheSelection;
                    SaveCacheMode();
                }
                bool platformChanged = false;
                LRESULT platformSelection = SendMessageW(g_SettingsPlatformCombo, CB_GETCURSEL, 0, 0);
                if (platformSelection >= 0 && platformSelection < 5 &&
                    g_PlatformPreference != platforms[platformSelection]) {
                    platformChanged = true;
                    g_PlatformPreference = platforms[platformSelection];
                    SavePlatformPreference();
                }
                if (selected >= 0 && selected < 5) {
                    g_ContentLanguage = languages[selected];
                    SaveContentLanguage();
                    l10n::SetLanguage(g_ContentLanguage);
                    UpdateUILanguage();
                }
                HWND owner = GetWindow(window, GW_OWNER);
                if (selected != previousLanguage) {
                    ClearSessionCatalogs();
                    ClearLunaBoxCache();
                } else {
                    if (platformChanged) ClearSessionCatalogs();
                    if (cacheChanged) ApplyCacheModePolicy();
                }
                if (owner) PostMessageW(owner, WM_COMMAND, BUTTON_REFRESH, 0);
                DestroyWindow(window);
                return 0;
            }
            break;
        case WM_DESTROY:
            if (g_SettingsFont) {
                DeleteObject(g_SettingsFont);
                g_SettingsFont = NULL;
            }
            g_SettingsDialog = NULL;
            g_SettingsLanguageCombo = NULL;
            g_SettingsCacheCombo = NULL;
            g_SettingsPlatformCombo = NULL;
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

static void ShowSettings(HWND owner) {
    static bool registered = false;
    const wchar_t* className = L"LunaBoxSettings";
    if (!registered) {
        WNDCLASSW windowClass = {};
        windowClass.lpfnWndProc = SettingsWindowProc;
        windowClass.hInstance = GetModuleHandleW(NULL);
        windowClass.hCursor = LoadCursorW(NULL, IDC_ARROW);
        windowClass.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        windowClass.lpszClassName = className;
        registered = RegisterClassW(&windowClass) != 0;
    }
    if (!registered) return;

    EnableWindow(owner, FALSE);
    g_SettingsDialog = CreateWindowExW(WS_EX_DLGMODALFRAME, className, l10n::Tr(STR_SETTINGS_TITLE),
                                       WS_CAPTION | WS_SYSMENU,
                                       CW_USEDEFAULT, CW_USEDEFAULT, ScaleDpi(300), ScaleDpi(262),
                                       owner, NULL, GetModuleHandleW(NULL), NULL);
    if (!g_SettingsDialog) {
        EnableWindow(owner, TRUE);
        return;
    }
    HWND languageLabel = CreateWindowW(L"STATIC", l10n::Tr(STR_LANGUAGE), WS_CHILD | WS_VISIBLE,
                                       ScaleDpi(20), ScaleDpi(15), ScaleDpi(240), ScaleDpi(18), g_SettingsDialog, NULL,
                                       GetModuleHandleW(NULL), NULL);
    g_SettingsLanguageCombo = CreateWindowW(WC_COMBOBOXW, NULL,
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                             ScaleDpi(20), ScaleDpi(36), ScaleDpi(240), ScaleDpi(120), g_SettingsDialog,
                                             (HMENU)2001, GetModuleHandleW(NULL), NULL);
    const wchar_t* labels[] = {l10n::Tr(STR_LANG_EN), l10n::Tr(STR_LANG_RU),
                               l10n::Tr(STR_LANG_KZ), l10n::Tr(STR_LANG_UK),
                               l10n::Tr(STR_LANG_BE)};
    const wchar_t* codes[] = {L"en", L"ru", L"kk", L"ua", L"be"};
    for (INT index = 0; index < 5; ++index) {
        INT item = (INT)SendMessageW(g_SettingsLanguageCombo, CB_ADDSTRING, 0,
                                     (LPARAM)labels[index]);
        SendMessageW(g_SettingsLanguageCombo, CB_SETITEMDATA, item, (LPARAM)codes[index]);
        if (g_ContentLanguage == codes[index])
            SendMessageW(g_SettingsLanguageCombo, CB_SETCURSEL, item, 0);
    }
    HWND cacheLabel = CreateWindowW(L"STATIC", l10n::Tr(STR_CACHE_MODE), WS_CHILD | WS_VISIBLE,
                                    ScaleDpi(20), ScaleDpi(70), ScaleDpi(240), ScaleDpi(18), g_SettingsDialog, NULL,
                                    GetModuleHandleW(NULL), NULL);
    g_SettingsCacheCombo = CreateWindowW(WC_COMBOBOXW, NULL,
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                         ScaleDpi(20), ScaleDpi(91), ScaleDpi(240), ScaleDpi(140), g_SettingsDialog,
                                         (HMENU)2003, GetModuleHandleW(NULL), NULL);
    const wchar_t* cacheLabels[] = {
        l10n::Tr(STR_CACHE_NONE),
        l10n::Tr(STR_CACHE_SESSION),
        l10n::Tr(STR_CACHE_MEDIA),
        l10n::Tr(STR_CACHE_PERSISTENT)
    };
    for (INT index = 0; index < 4; ++index) {
        INT item = (INT)SendMessageW(g_SettingsCacheCombo, CB_ADDSTRING, 0,
                                     (LPARAM)cacheLabels[index]);
        if (g_CacheMode == index)
            SendMessageW(g_SettingsCacheCombo, CB_SETCURSEL, item, 0);
    }
    HWND platformLabel = CreateWindowW(L"STATIC", l10n::Tr(STR_PLATFORM), WS_CHILD | WS_VISIBLE,
                                       ScaleDpi(20), ScaleDpi(125), ScaleDpi(240), ScaleDpi(18), g_SettingsDialog, NULL,
                                       GetModuleHandleW(NULL), NULL);
    g_SettingsPlatformCombo = CreateWindowW(WC_COMBOBOXW, NULL,
                                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                            ScaleDpi(20), ScaleDpi(146), ScaleDpi(240), ScaleDpi(150), g_SettingsDialog,
                                            (HMENU)2004, GetModuleHandleW(NULL), NULL);
    WCHAR autoPlatformLabel[128];
    wsprintfW(autoPlatformLabel, l10n::Tr(STR_PLATFORM_AUTO),
              PlatformDisplayName(DetectedPlatformCode()).c_str());
    const wchar_t* platformLabels[] = {
        autoPlatformLabel,
        l10n::Tr(STR_PLATFORM_ALL),
        L"Windows XP",
        L"Windows Vista",
        L"Windows 7"
    };
    const wchar_t* platformCodes[] = {L"auto", L"all", L"windows_xp", L"windows_vista", L"windows_7"};
    for (INT index = 0; index < 5; ++index) {
        INT item = (INT)SendMessageW(g_SettingsPlatformCombo, CB_ADDSTRING, 0,
                                     (LPARAM)platformLabels[index]);
        if (g_PlatformPreference == platformCodes[index])
            SendMessageW(g_SettingsPlatformCombo, CB_SETCURSEL, item, 0);
    }
    HWND apply = CreateWindowW(L"BUTTON", l10n::Tr(STR_APPLY), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                               ScaleDpi(185), ScaleDpi(200), ScaleDpi(75), ScaleDpi(26), g_SettingsDialog, (HMENU)2002,
                               GetModuleHandleW(NULL), NULL);
    g_SettingsFont = CreateUIFont(15);
    SendMessageW(g_SettingsDialog, WM_SETFONT, (WPARAM)g_SettingsFont, TRUE);
    SendMessageW(languageLabel, WM_SETFONT, (WPARAM)g_SettingsFont, TRUE);
    SendMessageW(g_SettingsLanguageCombo, WM_SETFONT, (WPARAM)g_SettingsFont, TRUE);
    SendMessageW(cacheLabel, WM_SETFONT, (WPARAM)g_SettingsFont, TRUE);
    SendMessageW(g_SettingsCacheCombo, WM_SETFONT, (WPARAM)g_SettingsFont, TRUE);
    SendMessageW(platformLabel, WM_SETFONT, (WPARAM)g_SettingsFont, TRUE);
    SendMessageW(g_SettingsPlatformCombo, WM_SETFONT, (WPARAM)g_SettingsFont, TRUE);
    SendMessageW(apply, WM_SETFONT, (WPARAM)g_SettingsFont, TRUE);
    ShowWindow(g_SettingsDialog, SW_SHOW);
    UpdateWindow(g_SettingsDialog);
    SetFocus(g_SettingsCacheCombo);

    MSG message;
    while (g_SettingsDialog && GetMessageW(&message, NULL, 0, 0)) {
        if (!IsDialogMessageW(g_SettingsDialog, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
}


#pragma once
#include "main.hpp"

extern HWND WindowHandle;

INT WINAPI InitGUI(HINSTANCE Instance, INT ShowCmd);

enum AppListMode {
    AppListMode_Available = 0,
    AppListMode_SelectedForInstall = 1,
    AppListMode_InstalledViaLuna = 2,
    AppListMode_InstalledInSystem = 3
};

extern std::wstring g_ContentLanguage;
extern std::wstring g_PlatformPreference;
extern int g_CacheMode;
void ClearLunaBoxCache();
void ClearSessionCatalogs();
std::wstring DetectedPlatformCode();
std::wstring ActivePlatformCode();
VOID WINAPI UpdateUILanguage();
HFONT WINAPI CreateUIFont(INT Height);

#define BUTTON_INSTALL 101
#define BUTTON_REFRESH 102
#define BUTTON_SETTINGS 103
#define BUTTON_SEARCH 104
#define BUTTON_EXIT 105
#define BUTTON_ABOUT 106
#define BUTTON_STATUSBAR 107
#define BUTTON_SEARCHFOCUS 108
#define BUTTON_OPEN_STORE 109
#define BUTTON_EXPAND_DETAILS 110
#define BUTTON_SCREENSHOT_NEXT 112
#define BUTTON_UNINSTALL 113
#define BUTTON_MODIFY 114
#define BUTTON_OPEN_LOCATION 115
#define BUTTON_VERSIONS 116
#define BUTTON_DISABLE_SYSTEMWIDE 117
#define BUTTON_OPEN_APP 118
#define BUTTON_UPDATE_APP 119
#define BUTTON_CHECK_UPDATES 120
#define COMBO_DETAILS_VERSION 121
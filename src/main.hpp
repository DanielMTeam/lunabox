#pragma once
#include <windows.h>
#include <string_view>

constexpr int WINDOW_WIDTH = 450;
constexpr int WINDOW_HEIGHT = 140;
constexpr int CONTROL_PADDING = 20;
constexpr int CONTROL_WIDTH = 390;
constexpr int LABEL_HEIGHT = 20;
constexpr int PROGRESS_HEIGHT = 25;
constexpr int PROGRESS_MARQUEE_SPEED = 30;

#define API_URL L"https://api.lunastore.app"
#define APP_URL L"https://lunastore.app"
#define UPDATE_RELEASES_URL L"https://api.github.com/repos/DanielMTeam/lunabox/releases/latest"
#define WM_APPS_LOADED (WM_APP + 1)
#define WM_SCREENSHOT_LOADED (WM_APP + 2)
#define WM_ICON_LOADED (WM_APP + 3)
#define WM_CATEGORIES_LOADED (WM_APP + 4)
#define WM_CATEGORY_ICON_LOADED (WM_APP + 5)
#define WM_INSTALLED_APPS_LOADED (WM_APP + 6)
#define WM_INSTALLED_ICON_LOADED (WM_APP + 7)
#define WM_FOCUS_REQUESTED (WM_APP + 8)
#define WM_UPDATE_DONE (WM_APP + 9)
#define WM_VERSION_LOADED (WM_APP + 10)
#define WM_INSTALL_STATUS (WM_APP + 11)
#define WM_INSTALL_COMPLETE (WM_APP + 12)
#define WM_BACKGROUND_IDLE (WM_APP + 13)
#define WM_INSTALL_PROGRESS (WM_APP + 14)
#define WM_SELF_UPDATE_CHECKED (WM_APP + 15)
#define WM_SELF_UPDATE_READY (WM_APP + 16)
#define WM_APPS_PARTIAL (WM_APP + 17)
#define WM_ICONS_BATCH (WM_APP + 18)
#define WM_APP_DISTRIBUTIONS_LOADED (WM_APP + 19)
#define WM_CHOOSE_DISTRIBUTION (WM_APP + 20)
// #define RUNABOX_SOUND // Easter egg disabled sadly:3

void InitializeDpi() noexcept;
int ScaleDpi(int value) noexcept;

int run_update_mode(HINSTANCE instance, const std::wstring& targetPath) noexcept;
INT WINAPI InitGUI(HINSTANCE Instance, INT ShowCmd);
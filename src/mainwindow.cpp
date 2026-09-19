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
#include "settings.cpp"
#include "aboutwindow.cpp"

using namespace Gdiplus;
using namespace l10n;




std::wstring g_ContentLanguage = L"en";
int g_CacheMode = CACHE_MEDIA;


HFONT WINAPI CreateUIFont(INT Height);
void ClearLunaBoxCache();
static VOID WINAPI BuildToolbarButtons();
static VOID WINAPI SetInstalledToolbarState();

PCWSTR MainClassName = L"LunaBox";

HWND g_WindowHandle = NULL,
    g_TreeHandle = NULL,
    g_ToolbarHandle = NULL,
    g_ListViewHandle = NULL,
    g_DetailsHandle = NULL,
    g_DetailsIcon = NULL,
    g_DetailsName = NULL,
    g_DetailsVersion = NULL,
    g_DetailsDescription = NULL,
    g_DetailsScreenshot = NULL,
    g_ScreenshotNextButton = NULL,
    g_DetailsOpenButton = NULL,
    g_DetailsExpandButton = NULL,
    g_EditCtl = NULL,
    g_SplitterHandle = NULL,
    g_StatusHandle = NULL;

static HTREEITEM g_AvailableRoot = NULL;
static HTREEITEM g_SelectedRoot = NULL;

static HTREEITEM g_InstalledRoot = NULL,
    g_InstalledSystemNode = NULL,
    g_InstalledLunaBoxNode = NULL;

static int g_AppListMode = AppListMode_Available;
static volatile LONG g_InstalledLoadInProgress = 0;
static volatile LONG g_InstalledIconLoaderRunning = 0;

static int g_ToolbarInstallIcon = 0,
    g_ToolbarRefreshIcon = 0,
    g_ToolbarSettingsIcon = 0,
    g_ToolbarSearchIcon = 0,
    g_ToolbarOpenLocationIcon = 0;
    
static DWORD g_TreeWidth = 180;
static BOOL g_Dragging = FALSE;
static BOOL g_DetailsExpanded = FALSE;
static BOOL g_DetailsVisible = FALSE;
static volatile LONG g_LoadInProgress = 0;
static int g_ScreenshotRequestedAppId = 0;
static int g_ScreenshotIndex = 0;
static volatile LONG g_SelectedCategoryId = 0;
static volatile LONG g_PriorityIconAppId = 0;
static volatile LONG g_IconLoaderRunning = 0;
static volatile LONG g_VersionLoaderRunning = 0;
static volatile LONG g_PriorityVersionAppId = 0;
static volatile LONG g_PriorityCategoryIconId = 0;
static volatile LONG g_CategoryIconLoaderRunning = 0;
static HBITMAP g_ScreenshotBitmap = NULL;
static HBITMAP g_DetailsAppIconBitmap = NULL;
static std::wstring g_ScreenshotPath;
static ULONG_PTR g_GdiplusToken = 0;
static WNDPROC g_OriginalScreenshotProc = NULL;
static WNDPROC g_OriginalEditProc = NULL;

HIMAGELIST g_hImageList = NULL,
    g_hTreeImageList = NULL,
    g_hAppImageList = NULL;

static HMENU g_FileMenu = NULL,
    g_ViewMenu = NULL,
    g_HelpMenu = NULL;

VOID WINAPI UpdateUILanguage();
static VOID WINAPI Reposition(HWND WindowHandle);

static std::wstring ClampDescription(const std::wstring& text, size_t max = 512) {
    if (text.size() <= max) return text;
    return text.substr(0, max) + L"...";
}

static std::wstring ContentLanguageHeader() {
    return L"Content-Language: " + g_ContentLanguage + L"\r\n"
           L"Cookie: django_language=" + g_ContentLanguage + L"\r\n";
}

static HWND WINAPI AddSplitter(HWND WindowHandle) {
    return CreateWindowExW(
        0,
        L"STATIC",
        NULL,
        WS_CHILD | WS_VISIBLE,
        180, 0, 4, 400,
        WindowHandle,
        NULL,
        GetModuleHandle(NULL),
        NULL
    );
}

static HTREEITEM WINAPI AddTreeItem(HWND Tree, PWSTR String, HTREEITEM ParentItem,
                                    INT ImageIndex = 0, LPARAM Data = 0) {
    TVINSERTSTRUCTW TvInstr;
    ZeroMemory(&TvInstr, sizeof(TvInstr));
    TvInstr.hParent = ParentItem;
    TvInstr.hInsertAfter = TVI_LAST;
    TvInstr.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM;
    TvInstr.item.pszText = String;
    TvInstr.item.iImage = ImageIndex;
    TvInstr.item.iSelectedImage = ImageIndex;
    TvInstr.item.lParam = Data;

    return TreeView_InsertItem(Tree, &TvInstr);
}

static HWND WINAPI AddToolbar(HWND WindowHandle) {
    CONST DWORD ImageListID = 0,
        BitmapSize = 20,
        NumButtons = 5;

    HWND ToolbarHandle = CreateWindowExW(
        0, 
        TOOLBARCLASSNAME, 
        NULL,          
        WS_CHILD | TBSTYLE_LIST | CCS_NOPARENTALIGN | CCS_NORESIZE, 
        0, 0, 0, 24, 
        WindowHandle, 
        NULL, 
        GetModuleHandle(NULL), 
        NULL
    );
        
    if (ToolbarHandle == NULL) return NULL;

    g_hImageList = ImageList_Create(BitmapSize, BitmapSize, ILC_COLOR32 | ILC_MASK, NumButtons, 0);

    SendMessageW(ToolbarHandle, TB_SETIMAGELIST, (WPARAM)ImageListID, (LPARAM)g_hImageList);
    
    g_ToolbarInstallIcon = ImageList_AddIcon(g_hImageList, LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_SETUP)));
    g_ToolbarSettingsIcon = ImageList_AddIcon(g_hImageList, LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_SETTINGS)));
    g_ToolbarRefreshIcon = ImageList_AddIcon(g_hImageList, LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_REFRESH)));
    g_ToolbarSearchIcon = ImageList_AddIcon(g_hImageList, LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_GLOBE)));
    g_ToolbarOpenLocationIcon = ImageList_AddIcon(g_hImageList, LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));

    SendMessageW(ToolbarHandle, TB_LOADIMAGES, (WPARAM)IDB_STD_SMALL_COLOR, (LPARAM)HINST_COMMCTRL);

    ShowWindow(ToolbarHandle, TRUE);

    SendMessageW(ToolbarHandle, TB_BUTTONSTRUCTSIZE, (WPARAM)sizeof(TBBUTTON), 0);
    SendMessageW(ToolbarHandle, TB_SETPADDING, 0, MAKELPARAM(4, 0));
    SendMessageW(ToolbarHandle, TB_SETBUTTONSIZE, 0, MAKELPARAM(0, 24));

    BuildToolbarButtons();

    return ToolbarHandle;
}

static VOID WINAPI BuildToolbarButtons() {
    if (!g_ToolbarHandle) return;

    INT count = (INT)SendMessageW(g_ToolbarHandle, TB_BUTTONCOUNT, 0, 0);
    for (INT index = count - 1; index >= 0; --index)
        SendMessageW(g_ToolbarHandle, TB_DELETEBUTTON, (WPARAM)index, 0);

    CONST DWORD ButtonStyle = BTNS_AUTOSIZE;

    if (g_AppListMode == AppListMode_Available) {
        TBBUTTON TbButtons[] = {
            {g_ToolbarInstallIcon, BUTTON_INSTALL, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_INSTALL)},
            {g_ToolbarRefreshIcon, BUTTON_REFRESH, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_REFRESH)},
            {g_ToolbarSettingsIcon, BUTTON_SETTINGS, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_SETTINGS)},
            // {g_ToolbarSearchIcon, BUTTON_SEARCH, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_SEARCH)}
        };
        SendMessageW(g_ToolbarHandle, TB_ADDBUTTONS, (WPARAM)ARRAYSIZE(TbButtons), (LPARAM)&TbButtons);
        ShowWindow(g_EditCtl, g_EditCtl ? SW_SHOW : SW_HIDE);
    } else {
        TBBUTTON TbButtons[] = {
            {g_ToolbarInstallIcon, BUTTON_UNINSTALL, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_UNINSTALL)},
            {g_ToolbarSettingsIcon, BUTTON_MODIFY, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_MODIFY)},
            {g_ToolbarOpenLocationIcon, BUTTON_OPEN_LOCATION, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_OPEN_LOCATION)},
            {g_ToolbarRefreshIcon, BUTTON_REFRESH, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_REFRESH)}
        };
        SendMessageW(g_ToolbarHandle, TB_ADDBUTTONS, (WPARAM)ARRAYSIZE(TbButtons), (LPARAM)&TbButtons);
        ShowWindow(g_EditCtl, g_EditCtl ? SW_HIDE : SW_HIDE);
        SetInstalledToolbarState();
    }

    SendMessageW(g_ToolbarHandle, TB_AUTOSIZE, 0, 0);
}

static HWND WINAPI AddTreeView(HWND WindowHandle) {
    return CreateWindowExW(
        0,
        WC_TREEVIEW,
        L"",
        WS_VISIBLE | WS_CHILD | WS_BORDER | TVS_HASLINES | TVS_LINESATROOT | TVS_HASBUTTONS,
        0, 0, 300, 400,
        WindowHandle, 
        NULL, 
        GetModuleHandle(NULL), 
        NULL
    );
}

static VOID WINAPI ApplyIconList(HWND TreeHandle) {
    CONST DWORD BitmapSize = 20,
        NumItems = 13;
    CONST INT IconIds[NumItems] = {
        IDI_LOGO, IDI_SETUP, IDI_CHECKLIST, IDI_PROGRAMS,
        IDI_GAMES, IDI_GRAPHICS, IDI_GLOBE, IDI_MEDIA,
        IDI_DOCUMENT, IDI_QUESTIONMARK, IDI_PROGRAMMING,
        IDI_THEMES, IDI_TOOLS
    };

    g_hTreeImageList = ImageList_Create(BitmapSize, BitmapSize, ILC_COLOR32 | ILC_MASK, NumItems, 0);

    for (DWORD i = 0; i < NumItems; i++)
        ImageList_AddIcon(g_hTreeImageList, LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IconIds[i])));

    TreeView_SetImageList(TreeHandle, g_hTreeImageList, TVSIL_NORMAL);
}

struct AppRow {
    int id;
    std::wstring name;
    std::wstring version;
    std::wstring description;
    std::vector<std::wstring> screenshotUrls;
    std::wstring iconUrl;
    std::wstring iconPath;
};

struct InstalledApp {
    std::wstring name;
    std::wstring version;
    std::wstring publisher;
    std::wstring installLocation;
    std::wstring uninstallString;
    std::wstring quietUninstallString;
    std::wstring modifyPath;
    std::wstring displayIcon;
};

struct InstalledIconMessage {
    int index;
    HBITMAP bitmap;
};

struct AppsLoadedMessage {
    std::vector<AppRow> apps;
    bool fromCache;
    std::wstring query;
};

struct AppVersionMessage {
    int appId;
    std::wstring version;
};

struct CategoryRow {
    int id;
    std::wstring name;
    std::wstring iconUrl;
    std::wstring iconPath;
};

struct CategoriesLoadedMessage {
    std::vector<CategoryRow> categories;
};

static std::vector<AppRow> g_Apps;
static std::map<int, std::wstring> g_AppVersions;
static std::map<std::wstring, std::vector<AppRow>> g_SearchCatalogs;
static std::vector<CategoryRow> g_Categories;
static bool g_CategoriesLoaded = false;
static std::map<int, std::vector<AppRow>> g_CategoryCatalogs;
static std::vector<InstalledApp> g_InstalledApps;

static std::wstring JsonString(const std::wstring& object, const wchar_t* key) {
    std::wstring marker = L"\"" + std::wstring(key) + L"\"";
    size_t keyPos = object.find(marker);
    if (keyPos == std::wstring::npos) return L"";
    size_t colon = object.find(L':', keyPos + marker.size());
    size_t start = colon == std::wstring::npos ? std::wstring::npos : object.find(L'\"', colon + 1);
    if (start == std::wstring::npos) return L"";
    std::wstring value;
    bool escaped = false;
    for (size_t i = start + 1; i < object.size(); ++i) {
        wchar_t c = object[i];
        if (escaped) {
            if (c == L'n') value += L'\n';
            else if (c == L'r') value += L'\r';
            else if (c == L't') value += L'\t';
            else value += c;
            escaped = false;
        } else if (c == L'\\') {
            escaped = true;
        } else if (c == L'\"') {
            break;
        } else {
            value += c;
        }
    }
    return value;
}

static std::vector<std::wstring> JsonArrayStrings(const std::wstring& object, const wchar_t* key) {
    std::vector<std::wstring> values;
    std::wstring marker = L"\"" + std::wstring(key) + L"\"";
    size_t keyPos = object.find(marker);
    if (keyPos == std::wstring::npos) return values;
    size_t open = object.find(L'[', keyPos + marker.size());
    size_t close = open == std::wstring::npos ? std::wstring::npos : object.find(L']', open + 1);
    if (close == std::wstring::npos) return values;
    size_t position = open + 1;
    while ((position = object.find(L'\"', position)) != std::wstring::npos && position < close) {
        size_t end = object.find(L'\"', position + 1);
        if (end == std::wstring::npos || end > close) break;
        values.push_back(object.substr(position + 1, end - position - 1));
        position = end + 1;
    }
    return values;
}

static int JsonInteger(const std::wstring& object, const wchar_t* key) {
    std::wstring marker = L"\"" + std::wstring(key) + L"\"";
    size_t keyPos = object.find(marker);
    size_t colon = keyPos == std::wstring::npos ? std::wstring::npos : object.find(L':', keyPos + marker.size());
    return colon == std::wstring::npos ? 0 : _wtoi(object.c_str() + colon + 1);
}

static std::vector<AppRow> ParseApps(const std::wstring& json) {
    std::vector<AppRow> apps;
    size_t position = 0;
    while ((position = json.find(L"\"id\"", position)) != std::wstring::npos) {
        size_t begin = json.rfind(L'{', position);
        size_t end = json.find(L'}', position);
        if (begin == std::wstring::npos || end == std::wstring::npos) break;
        std::wstring object = json.substr(begin, end - begin + 1);
        AppRow app;
        app.id = JsonInteger(object, L"id");
        app.name = JsonString(object, L"title");
        app.description = JsonString(object, L"description");
        app.screenshotUrls = JsonArrayStrings(object, L"screenshot_urls");
        app.iconUrl = JsonString(object, L"icon_url");
        if (app.id && !app.name.empty()) apps.push_back(app);
        position = end + 1;
    }
    return apps;
}

static std::wstring CachePath();
void ClearLunaBoxCache();
static void ClearCatalogCache();
static bool ReadFileText(const std::wstring& path, std::wstring& text);
static bool WriteFileText(const std::wstring& path, const std::wstring& text);

static std::wstring GeneralAppsCachePath(const std::wstring& query) {
    unsigned long hash = 2166136261u;
    for (wchar_t character : query) {
        hash ^= (unsigned long)character;
        hash *= 16777619u;
    }
    std::wstring appsPath = CachePath();
    size_t slash = appsPath.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    wchar_t filename[64];
    wsprintfW(filename, L"apps_%08lx.json", hash);
    return appsPath.substr(0, slash + 1) + filename;
}

static std::wstring CategoryAppsCachePath(int categoryId) {
    std::wstring appsPath = CachePath();
    size_t slash = appsPath.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    wchar_t filename[64];
    wsprintfW(filename, L"category_apps_%d.json", categoryId);
    return appsPath.substr(0, slash + 1) + filename;
}

static bool CacheFileValid(const std::wstring& path, DWORD ttlSeconds) {
    if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        return false;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    FILETIME writeTime;
    if (!GetFileTime(file, NULL, NULL, &writeTime)) {
        CloseHandle(file);
        return false;
    }
    CloseHandle(file);
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER written = {writeTime.dwLowDateTime, writeTime.dwHighDateTime};
    ULARGE_INTEGER current = {now.dwLowDateTime, now.dwHighDateTime};
    if (current.QuadPart < written.QuadPart) return false;
    unsigned __int64 elapsedSeconds = (current.QuadPart - written.QuadPart) / 10000000ULL;
    return elapsedSeconds <= ttlSeconds;
}

static bool ReadFileText(const std::wstring& path, std::wstring& text) {
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) return false;
    std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (bytes.empty()) return false;
    int length = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), NULL, 0);
    if (!length) return false;
    text.resize(length);
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), &text[0], length);
    return true;
}

static bool WriteFileText(const std::wstring& path, const std::wstring& text) {
    if (path.empty()) return false;
    std::ofstream file(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!file) return false;
    int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), NULL, 0, NULL, NULL);
    if (size <= 0) return false;
    std::string bytes(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), &bytes[0], size, NULL, NULL);
    file.write(bytes.data(), bytes.size());
    return file.good();
}

static std::wstring CategoriesCachePath() {
    std::wstring appsPath = CachePath();
    size_t slash = appsPath.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : appsPath.substr(0, slash + 1) + L"categories.json";
}

static std::wstring CategoryIconPath(int categoryId) {
    std::wstring categoriesPath = CategoriesCachePath();
    size_t slash = categoriesPath.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    wchar_t filename[64];
    wsprintfW(filename, L"category_icon_%d.img", categoryId);
    return categoriesPath.substr(0, slash + 1) + filename;
}

static std::wstring IconPath(int appId) {
    std::wstring appsPath = CachePath();
    size_t slash = appsPath.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    wchar_t filename[64];
    wsprintfW(filename, L"icon_%d.img", appId);
    return appsPath.substr(0, slash + 1) + filename;
}

static std::wstring ScreenshotPath(int appId, int index) {
    std::wstring appsPath = CachePath();
    size_t slash = appsPath.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    wchar_t filename[64];
    wsprintfW(filename, L"screenshot_%d_%d.img", appId, index);
    return appsPath.substr(0, slash + 1) + filename;
}

static void ClearScreenshot() {
    if (g_DetailsScreenshot)
        SendMessageW(g_DetailsScreenshot, STM_SETIMAGE, IMAGE_BITMAP, 0);
    if (g_ScreenshotBitmap) {
        DeleteObject(g_ScreenshotBitmap);
        g_ScreenshotBitmap = NULL;
    }
    if (g_DetailsScreenshot) InvalidateRect(g_DetailsScreenshot, NULL, TRUE);
    if (g_CacheMode == CACHE_NONE && !g_ScreenshotPath.empty())
        DeleteFileW(g_ScreenshotPath.c_str());
    g_ScreenshotPath.clear();
}

struct ScreenshotContext {
    HWND window;
    int appId;
    int index;
    std::wstring url;
};

struct ScreenshotLoadedMessage {
    int appId;
    int index;
    std::wstring path;
};

static DWORD WINAPI ScreenshotThread(LPVOID parameter) {
    std::unique_ptr<ScreenshotContext> context(static_cast<ScreenshotContext*>(parameter));
    std::wstring url = lunacompanion::ToHttps(context->url);
    std::wstring path = ScreenshotPath(context->appId, context->index);
    if (!path.empty()) {
        bool present = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        bool fresh = MediaDiskEnabled() && present && CacheFileValid(path, MediaTtlSeconds());
        if (!present || !fresh) {
            if (present) DeleteFileW(path.c_str());
            if (!lunacompanion::HttpsDownload(url, path, L""))
                path.clear();
        }
    }
    PostMessageW(context->window, WM_SCREENSHOT_LOADED, 0,
                 reinterpret_cast<LPARAM>(new ScreenshotLoadedMessage{context->appId, context->index, path}));
    return 0;
}

static void StartScreenshotLoad(HWND window, int appId, int index, const std::wstring& url) {
    if (url.empty()) {
        SetWindowTextW(g_DetailsScreenshot, l10n::Tr(STR_SCREENSHOT_UNAVAILABLE));
        return;
    }
    SetWindowTextW(g_DetailsScreenshot, l10n::Tr(STR_LOADING_SCREENSHOT));
    HANDLE thread = CreateThread(NULL, 0, ScreenshotThread,
                                 new ScreenshotContext{window, appId, index, url}, 0, NULL);
    if (thread) CloseHandle(thread);
}

static void RenderScreenshot() {
    if (g_ScreenshotPath.empty() || !g_DetailsScreenshot) return;

    Bitmap image(g_ScreenshotPath.c_str());
    if (image.GetLastStatus() != Ok || image.GetWidth() == 0 || image.GetHeight() == 0)
        return;

    RECT bounds;
    GetClientRect(g_DetailsScreenshot, &bounds);
    UINT containerWidth = bounds.right > 0 ? (UINT)bounds.right : 1;
    UINT containerHeight = bounds.bottom > 0 ? (UINT)bounds.bottom : 1;
    UINT imageWidth = image.GetWidth();
    UINT imageHeight = image.GetHeight();
    double scale = 1.0;

    if (imageWidth > containerWidth || imageHeight > containerHeight) {
        scale = std::min((double)containerWidth / imageWidth,
                         (double)containerHeight / imageHeight);
    } else if (imageWidth <= containerWidth / 2 && imageHeight <= containerHeight / 2) {
        scale = std::min(4.0,
                         std::min((double)containerWidth / imageWidth,
                                  (double)containerHeight / imageHeight));
    }

    UINT scaledWidth = std::max(1U, (UINT)(imageWidth * scale));
    UINT scaledHeight = std::max(1U, (UINT)(imageHeight * scale));
    Bitmap scaled(scaledWidth, scaledHeight, PixelFormat32bppARGB);
    Graphics graphics(&scaled);
    graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    graphics.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    graphics.DrawImage(&image, 0, 0, scaledWidth, scaledHeight);

    HBITMAP bitmap = NULL;
    if (scaled.GetLastStatus() != Ok ||
        scaled.GetHBITMAP(Color(255, 255, 255, 255), &bitmap) != Ok)
        return;

    if (g_ScreenshotBitmap) DeleteObject(g_ScreenshotBitmap);
    g_ScreenshotBitmap = bitmap;
    InvalidateRect(g_DetailsScreenshot, NULL, TRUE);
}

static void ShowScreenshot(const ScreenshotLoadedMessage& result) {
    LVITEMW item;
    ZeroMemory(&item, sizeof(item));
    item.mask = LVIF_PARAM;
    item.iItem = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_SELECTED);
    if (item.iItem < 0 || !ListView_GetItem(g_ListViewHandle, &item) ||
        (int)item.lParam != result.appId || result.index != g_ScreenshotIndex)
        return;
    ClearScreenshot();
    if (result.path.empty()) {
        SetWindowTextW(g_DetailsScreenshot, l10n::Tr(STR_SCREENSHOT_UNAVAILABLE));
        return;
    }
    g_ScreenshotPath = result.path;
    if (g_ScreenshotPath.empty()) {
        SetWindowTextW(g_DetailsScreenshot, l10n::Tr(STR_SCREENSHOT_UNAVAILABLE));
        return;
    }
    SetWindowTextW(g_DetailsScreenshot, L"");
    RenderScreenshot();
}

static LRESULT CALLBACK ScreenshotWindowProc(HWND window, UINT message,
                                             WPARAM wParam, LPARAM lParam) {
    if (message == WM_COMMAND) {
        SendMessageW(g_WindowHandle, message, wParam, lParam);
        return 0;
    }
    if (message == WM_PAINT && g_ScreenshotBitmap) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        RECT client;
        GetClientRect(window, &client);
        HDC bitmapDc = CreateCompatibleDC(dc);
        HGDIOBJ previous = SelectObject(bitmapDc, g_ScreenshotBitmap);
        BITMAP bitmap;
        GetObjectW(g_ScreenshotBitmap, sizeof(bitmap), &bitmap);
        INT x = (client.right - bitmap.bmWidth) / 2;
        INT y = (client.bottom - bitmap.bmHeight) / 2;
        SetStretchBltMode(dc, HALFTONE);
        StretchBlt(dc, x, y, bitmap.bmWidth, bitmap.bmHeight,
                   bitmapDc, 0, 0, bitmap.bmWidth, bitmap.bmHeight, SRCCOPY);
        SelectObject(bitmapDc, previous);
        DeleteDC(bitmapDc);
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_ERASEBKGND && g_ScreenshotBitmap)
        return 1;
    return CallWindowProcW(g_OriginalScreenshotProc, window, message, wParam, lParam);
}

static std::wstring CachePath() {
    wchar_t temp[MAX_PATH] = L"";
    if (!GetTempPathW(ARRAYSIZE(temp), temp)) return L"";
    std::wstring directory = std::wstring(temp) + L"LunaBox\\";
    CreateDirectoryW(directory.c_str(), NULL);
    return directory + L"apps.json";
}

static void ClearCatalogCache() {
    std::wstring appsPath = CachePath();
    size_t slash = appsPath.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return;
    std::wstring directory = appsPath.substr(0, slash + 1);
    const wchar_t* patterns[] = {L"apps_*.json", L"category_apps_*.json", L"categories.json"};
    for (const wchar_t* pattern : patterns) {
        WIN32_FIND_DATAW data;
        HANDLE find = FindFirstFileW((directory + pattern).c_str(), &data);
        if (find == INVALID_HANDLE_VALUE) continue;
        do {
            if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                DeleteFileW((directory + data.cFileName).c_str());
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
}

void ClearLunaBoxCache() {
    std::wstring appsPath = CachePath();
    size_t slash = appsPath.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return;
    std::wstring directory = appsPath.substr(0, slash + 1);
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((directory + L"*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            DeleteFileW((directory + data.cFileName).c_str());
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

static bool FetchText(const std::wstring& url, std::wstring& text) {
    std::wstring headers = ContentLanguageHeader();
    return lunacompanion::HttpsFetch(url, headers, text);
}

static bool DownloadAsset(const std::wstring& sourceUrl, const std::wstring& path) {
    if (sourceUrl.empty() || path.empty()) return false;
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    std::wstring url = lunacompanion::ToHttps(sourceUrl);
    return lunacompanion::HttpsDownload(url, path, L"");
}

static std::vector<CategoryRow> ParseCategories(const std::wstring& json) {
    std::vector<CategoryRow> categories;
    size_t position = json.find(L"\"results\"");
    if (position == std::wstring::npos) return categories;
    while ((position = json.find(L"\"id\"", position)) != std::wstring::npos) {
        size_t begin = json.rfind(L'{', position);
        size_t end = json.find(L'}', position);
        if (begin == std::wstring::npos || end == std::wstring::npos) break;
        std::wstring object = json.substr(begin, end - begin + 1);
        CategoryRow category;
        category.id = JsonInteger(object, L"id");
        category.name = JsonString(object, L"name");
        category.iconUrl = JsonString(object, L"icon_url");
        if (category.id && !category.name.empty()) categories.push_back(category);
        position = end + 1;
    }
    return categories;
}

struct CategoriesLoadContext {
    HWND window;
    bool forceRefresh;
};

static DWORD WINAPI CategoriesLoadThread(LPVOID parameter) {
    std::unique_ptr<CategoriesLoadContext> context(static_cast<CategoriesLoadContext*>(parameter));
    std::vector<CategoryRow> categories;
    if (context->forceRefresh || !DataSessionEnabled() || !g_CategoriesLoaded) {
        std::wstring response;
        std::wstring cachePath = DataDiskEnabled() ? CategoriesCachePath() : L"";
        bool fromDisk = false;
        if (DataDiskEnabled() && !context->forceRefresh &&
            CacheFileValid(cachePath, DataTtlSeconds()) && ReadFileText(cachePath, response)) {
            fromDisk = true;
        } else if (FetchText(std::wstring(API_URL) + L"/method/v2/category/?limit=100", response) &&
                   !response.empty()) {
            if (!fromDisk && DataDiskEnabled()) WriteFileText(cachePath, response);
        } else if (DataDiskEnabled()) {
            fromDisk = ReadFileText(cachePath, response);
        }
        if (!response.empty())
            categories = ParseCategories(response);
        if (DataSessionEnabled()) {
            g_Categories = categories;
            g_CategoriesLoaded = true;
        }
    } else {
        categories = g_Categories;
    }
    for (CategoryRow& category : categories) {
        category.iconPath = CategoryIconPath(category.id);
    }
    PostMessageW(context->window, WM_CATEGORIES_LOADED, 0,
                 reinterpret_cast<LPARAM>(new CategoriesLoadedMessage{categories}));
    return 0;
}

static void StartCategoriesLoad(HWND window, bool forceRefresh) {
    HANDLE thread = CreateThread(NULL, 0, CategoriesLoadThread,
                                 new CategoriesLoadContext{window, forceRefresh}, 0, NULL);
    if (thread) CloseHandle(thread);
}

struct CategoryIconLoadContext {
    HWND window;
    std::vector<CategoryRow> categories;
};

static DWORD WINAPI CategoryIconLoaderThread(LPVOID parameter) {
    std::unique_ptr<CategoryIconLoadContext> context(static_cast<CategoryIconLoadContext*>(parameter));
    std::vector<bool> completed(context->categories.size(), false);
    for (size_t completedCount = 0; completedCount < context->categories.size();) {
        LONG priorityId = InterlockedExchangeAdd(&g_PriorityCategoryIconId, 0);
        size_t selected = context->categories.size();
        if (priorityId) {
            for (size_t index = 0; index < context->categories.size(); ++index) {
                if (!completed[index] && context->categories[index].id == priorityId) {
                    selected = index;
                    break;
                }
            }
        }
        if (selected == context->categories.size()) {
            for (size_t index = 0; index < context->categories.size(); ++index) {
                if (!completed[index]) {
                    selected = index;
                    break;
                }
            }
        }
        if (selected == context->categories.size()) break;
        CategoryRow& category = context->categories[selected];
        bool present = GetFileAttributesW(category.iconPath.c_str()) != INVALID_FILE_ATTRIBUTES;
        bool fresh = MediaDiskEnabled() && present &&
                     CacheFileValid(category.iconPath, MediaTtlSeconds());
        if (!present || !fresh) {
            if (present) DeleteFileW(category.iconPath.c_str());
            if (DownloadAsset(category.iconUrl, category.iconPath))
                PostMessageW(context->window, WM_CATEGORY_ICON_LOADED, 0,
                             reinterpret_cast<LPARAM>(new CategoryRow(category)));
        }
        completed[selected] = true;
        ++completedCount;
        if (priorityId == category.id)
            InterlockedExchange(&g_PriorityCategoryIconId, 0);
    }
    InterlockedExchange(&g_CategoryIconLoaderRunning, 0);
    return 0;
}

static void StartCategoryIconLoader(HWND window, const std::vector<CategoryRow>& categories) {
    if (InterlockedExchange(&g_CategoryIconLoaderRunning, 1)) return;
    CategoryIconLoadContext* context = new CategoryIconLoadContext{window, categories};
    HANDLE thread = CreateThread(NULL, 0, CategoryIconLoaderThread, context, 0, NULL);
    if (thread) CloseHandle(thread);
    else {
        delete context;
        InterlockedExchange(&g_CategoryIconLoaderRunning, 0);
    }
}

struct CategoryAppsLoadContext {
    HWND window;
    int categoryId;
};

static DWORD WINAPI CategoryAppsLoadThread(LPVOID parameter) {
    std::unique_ptr<CategoryAppsLoadContext> context(static_cast<CategoryAppsLoadContext*>(parameter));
    std::vector<AppRow> apps;
    wchar_t url[256];
    wsprintfW(url, API_URL L"/method/category/getAppList/?id=%d", context->categoryId);
    std::wstring response;
    bool fromCache = false;
    std::wstring cachePath = DataDiskEnabled() ? CategoryAppsCachePath(context->categoryId) : L"";
    if (DataDiskEnabled() && CacheFileValid(cachePath, DataTtlSeconds()) &&
        ReadFileText(cachePath, response) && !response.empty()) {
        fromCache = true;
    } else if (FetchText(url, response) && !response.empty()) {
        if (DataDiskEnabled()) WriteFileText(cachePath, response);
    } else if (DataDiskEnabled()) {
        fromCache = ReadFileText(cachePath, response) && !response.empty();
    }
    if (!response.empty())
        apps = ParseApps(response);
    for (AppRow& app : apps) app.iconPath = IconPath(app.id);
    PostMessageW(context->window, WM_APPS_LOADED, (WPARAM)context->categoryId,
                 reinterpret_cast<LPARAM>(new AppsLoadedMessage{apps, fromCache, L""}));
    return 0;
}

static void StartCategoryAppsLoad(HWND window, int categoryId) {
    SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_LOADING_CATEGORY_APPS));
    if (DataSessionEnabled()) {
        std::map<int, std::vector<AppRow>>::const_iterator cached = g_CategoryCatalogs.find(categoryId);
        if (cached != g_CategoryCatalogs.end()) {
            PostMessageW(window, WM_APPS_LOADED, (WPARAM)categoryId,
                         reinterpret_cast<LPARAM>(new AppsLoadedMessage{cached->second, true, L""}));
            return;
        }
    }
    HANDLE thread = CreateThread(NULL, 0, CategoryAppsLoadThread,
                                 new CategoryAppsLoadContext{window, categoryId}, 0, NULL);
    if (thread) CloseHandle(thread);
}

struct LoadAppsContext {
    HWND window;
    std::wstring query;
    bool forceRefresh;
};

static DWORD WINAPI LoadAppsThread(LPVOID parameter) {
    std::unique_ptr<LoadAppsContext> context(static_cast<LoadAppsContext*>(parameter));
    wchar_t escaped[1024] = L"";
    DWORD escapedSize = ARRAYSIZE(escaped);
    if (FAILED(UrlEscapeW(context->query.c_str(), escaped, &escapedSize, 0)))
        escaped[0] = L'\0';
    std::wstring url = std::wstring(API_URL) + L"/method/marketplace/search/?query=" + escaped;
    std::wstring response;
    bool fromCache = false;
    std::wstring cachePath = DataDiskEnabled() ? GeneralAppsCachePath(context->query) : L"";
    if (DataDiskEnabled() && !context->forceRefresh &&
        CacheFileValid(cachePath, DataTtlSeconds()) && ReadFileText(cachePath, response)) {
        fromCache = true;
    } else if (FetchText(url, response) && !response.empty()) {
        if (DataDiskEnabled()) WriteFileText(cachePath, response);
    } else if (DataDiskEnabled() && !context->forceRefresh) {
        fromCache = ReadFileText(cachePath, response);
    }
    std::vector<AppRow> apps;
    if (!response.empty())
        apps = ParseApps(response);
    for (AppRow& app : apps) app.iconPath = IconPath(app.id);
    PostMessageW(context->window, WM_APPS_LOADED, 0,
                 reinterpret_cast<LPARAM>(new AppsLoadedMessage{apps, fromCache, context->query}));
    return 0;
}

struct IconLoadContext {
    HWND window;
    std::vector<AppRow> apps;
};

static HBITMAP LoadScaledBitmap(const std::wstring& path, UINT width, UINT height);

static void NotifyIconLoaded(HWND window, const AppRow& app) {
    if (app.iconPath.empty()) return;
    bool present = GetFileAttributesW(app.iconPath.c_str()) != INVALID_FILE_ATTRIBUTES;
    bool fresh = MediaDiskEnabled() && present && CacheFileValid(app.iconPath, MediaTtlSeconds());
    if (!present || !fresh) {
        if (present) DeleteFileW(app.iconPath.c_str());
        if (!DownloadAsset(app.iconUrl, app.iconPath)) return;
    }
    if (!LoadScaledBitmap(app.iconPath, 16, 16)) {
        DeleteFileW(app.iconPath.c_str());
        if (!DownloadAsset(app.iconUrl, app.iconPath)) return;
    }
    PostMessageW(window, WM_ICON_LOADED, 0,
                 reinterpret_cast<LPARAM>(new AppRow(app)));
}

static DWORD WINAPI IconLoaderThread(LPVOID parameter) {
    std::unique_ptr<IconLoadContext> context(static_cast<IconLoadContext*>(parameter));
    std::vector<bool> completed(context->apps.size(), false);
    for (size_t completedCount = 0; completedCount < context->apps.size();) {
        LONG priorityId = InterlockedExchangeAdd(&g_PriorityIconAppId, 0);
        size_t selected = context->apps.size();
        if (priorityId) {
            for (size_t index = 0; index < context->apps.size(); ++index) {
                if (!completed[index] && context->apps[index].id == priorityId) {
                    selected = index;
                    break;
                }
            }
        }
        if (selected == context->apps.size()) {
            for (size_t index = 0; index < context->apps.size(); ++index) {
                if (!completed[index]) {
                    selected = index;
                    break;
                }
            }
        }
        if (selected == context->apps.size()) break;
        NotifyIconLoaded(context->window, context->apps[selected]);
        completed[selected] = true;
        ++completedCount;
        if (priorityId == context->apps[selected].id)
            InterlockedExchange(&g_PriorityIconAppId, 0);
    }
    InterlockedExchange(&g_IconLoaderRunning, 0);
    return 0;
}

static void StartIconLoader(HWND window) {
    if (InterlockedExchange(&g_IconLoaderRunning, 1)) return;
    IconLoadContext* context = new IconLoadContext{window, g_Apps};
    HANDLE thread = CreateThread(NULL, 0, IconLoaderThread, context, 0, NULL);
    if (thread) CloseHandle(thread);
    else {
        delete context;
        InterlockedExchange(&g_IconLoaderRunning, 0);
    }
}

static std::wstring ParseLatestVersion(const std::wstring& json) {
    std::wstring bestVersion;
    std::wstring bestPublished;
    size_t position = 0;
    while ((position = json.find(L"\"published\"", position)) != std::wstring::npos) {
        size_t colon = json.find(L':', position);
        size_t startQuote = colon == std::wstring::npos
                                ? std::wstring::npos
                                : json.find(L'\"', colon + 1);
        if (startQuote == std::wstring::npos) {
            position += 1;
            continue;
        }
        size_t endQuote = json.find(L'\"', startQuote + 1);
        if (endQuote == std::wstring::npos) {
            position += 1;
            continue;
        }
        std::wstring published = json.substr(startQuote + 1, endQuote - startQuote - 1);
        size_t objectBegin = json.rfind(L'{', position);
        size_t objectEnd = json.find(L'}', endQuote);
        if (objectBegin == std::wstring::npos || objectEnd == std::wstring::npos) {
            position = endQuote + 1;
            continue;
        }
        std::wstring object = json.substr(objectBegin, objectEnd - objectBegin + 1);
        std::wstring version = JsonString(object, L"version");
        position = endQuote + 1;
        if (version.empty()) continue;
        if (bestVersion.empty() || published.compare(bestPublished) > 0) {
            bestVersion = version;
            bestPublished = published;
        }
    }
    return bestVersion;
}

static std::wstring FetchLatestAvailableVersion(int appId) {
    wchar_t url[192];
    wsprintfW(url, API_URL L"/method/v2/distribution/by_app/?app_id=%d", appId);
    std::wstring response;
    if (!FetchText(url, response)) return L"";
    return ParseLatestVersion(response);
}

struct VersionLoadContext {
    HWND window;
    std::vector<AppRow> apps;
    std::map<int, std::wstring> known;
};

static DWORD WINAPI VersionLoaderThread(LPVOID parameter) {
    std::unique_ptr<VersionLoadContext> context(static_cast<VersionLoadContext*>(parameter));
    std::vector<bool> completed(context->apps.size(), false);
    for (size_t completedCount = 0; completedCount < context->apps.size();) {
        LONG priorityId = InterlockedExchangeAdd(&g_PriorityVersionAppId, 0);
        size_t selected = context->apps.size();
        if (priorityId) {
            for (size_t index = 0; index < context->apps.size(); ++index) {
                if (!completed[index] && context->apps[index].id == priorityId) {
                    selected = index;
                    break;
                }
            }
        }
        if (selected == context->apps.size()) {
            for (size_t index = 0; index < context->apps.size(); ++index) {
                if (!completed[index]) {
                    selected = index;
                    break;
                }
            }
        }
        if (selected == context->apps.size()) break;
        const AppRow& app = context->apps[selected];
        std::wstring version;
        std::map<int, std::wstring>::const_iterator knownIt = context->known.find(app.id);
        if (knownIt == context->known.end())
            version = FetchLatestAvailableVersion(app.id);
        if (!version.empty())
            PostMessageW(context->window, WM_VERSION_LOADED, 0,
                         reinterpret_cast<LPARAM>(new AppVersionMessage{app.id, version}));
        completed[selected] = true;
        ++completedCount;
        if (priorityId == app.id)
            InterlockedExchange(&g_PriorityVersionAppId, 0);
    }
    InterlockedExchange(&g_VersionLoaderRunning, 0);
    return 0;
}

static void StartVersionLoader(HWND window) {
    if (InterlockedExchange(&g_VersionLoaderRunning, 1)) return;
    if (g_Apps.empty()) {
        InterlockedExchange(&g_VersionLoaderRunning, 0);
        return;
    }
    VersionLoadContext* context = new VersionLoadContext{window, g_Apps, g_AppVersions};
    HANDLE thread = CreateThread(NULL, 0, VersionLoaderThread, context, 0, NULL);
    if (thread) CloseHandle(thread);
    else {
        delete context;
        InterlockedExchange(&g_VersionLoaderRunning, 0);
    }
}

static HBITMAP LoadScaledBitmap(const std::wstring& path, UINT width, UINT height) {
    if (path.empty()) return NULL;
    Bitmap source(path.c_str());
    if (source.GetLastStatus() != Ok || source.GetWidth() == 0 || source.GetHeight() == 0)
        return NULL;
    Bitmap scaled(width, height, PixelFormat32bppARGB);
    Graphics graphics(&scaled);
    graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    graphics.DrawImage(&source, 0, 0, width, height);
    HBITMAP bitmap = NULL;
    if (scaled.GetLastStatus() != Ok ||
        scaled.GetHBITMAP(Color(255, 255, 255, 0), &bitmap) != Ok)
        return NULL;
    return bitmap;
}

static HBITMAP LoadScaledBitmap(const std::wstring& path, UINT width, UINT height);

static HICON LoadCategoryIcon(int categoryId) {
    static const struct {
        int categoryId;
        int resourceId;
    } categoryResources[] = {
        {9, IDI_DOCUMENT}, {17, IDI_SETUP}, {1, IDI_GAMES},
        {14, IDI_GRAPHICS}, {5, IDI_GLOBE}, {3, IDI_MEDIA},
        {4, IDI_CHECKLIST}, {6, IDI_QUESTIONMARK}, {15, IDI_PROGRAMMING},
        {16, IDI_PROGRAMS}, {7, IDI_THEMES}, {2, IDI_TOOLS}
    };
    int resourceId = 0;
    for (const auto& entry : categoryResources) {
        if (entry.categoryId == categoryId) {
            resourceId = entry.resourceId;
            break;
        }
    }
    return resourceId ? LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(resourceId)) : NULL;
}

static void ApplyCachedCategoryIcon(const CategoryRow& category) {
    HBITMAP icon = LoadScaledBitmap(category.iconPath, 20, 20);
    if (!icon) return;
    INT imageIndex = ImageList_Add(g_hTreeImageList, icon, NULL);
    DeleteObject(icon);
    if (imageIndex < 0) return;

    HTREEITEM item = TreeView_GetChild(g_TreeHandle, g_AvailableRoot);
    while (item) {
        TVITEMW treeItem;
        ZeroMemory(&treeItem, sizeof(treeItem));
        treeItem.mask = TVIF_PARAM | TVIF_IMAGE | TVIF_SELECTEDIMAGE;
        treeItem.hItem = item;
        if (TreeView_GetItem(g_TreeHandle, &treeItem) && treeItem.lParam == category.id) {
            treeItem.iImage = imageIndex;
            treeItem.iSelectedImage = imageIndex;
            TreeView_SetItem(g_TreeHandle, &treeItem);
            return;
        }
        item = TreeView_GetNextSibling(g_TreeHandle, item);
    }
}

static HBITMAP CreatePlaceholderBitmap(UINT width, UINT height) {
    Bitmap placeholder(width, height, PixelFormat32bppARGB);
    Graphics graphics(&placeholder);
    graphics.Clear(Color(255, 224, 224, 224));
    HBITMAP bitmap = NULL;
    if (placeholder.GetHBITMAP(Color(255, 224, 224, 224), &bitmap) != Ok)
        return NULL;
    return bitmap;
}

static VOID WINAPI AddListViewRow(HWND ListView, INT Index, const AppRow& app, INT ImageIndex) {
    LVITEMW Item;
    ZeroMemory(&Item, sizeof(Item));
    Item.mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE;
    Item.iItem = Index;
    Item.iSubItem = 0;
    Item.pszText = const_cast<PWSTR>(app.name.c_str());
    Item.lParam = app.id;
    Item.iImage = ImageIndex;
    ListView_InsertItem(ListView, &Item);
    ListView_SetItemText(ListView, Index, 1, const_cast<PWSTR>(app.version.c_str()));
    std::wstring DescriptionText = ClampDescription(app.description, 512);
    ListView_SetItemText(ListView, Index, 2, const_cast<PWSTR>(DescriptionText.c_str()));
}

static void ApplyCachedAppIcons() {
    for (INT index = 0; index < (INT)g_Apps.size(); ++index) {
        HBITMAP icon = LoadScaledBitmap(g_Apps[index].iconPath, 16, 16);
        if (!icon) continue;
        INT imageIndex = ImageList_Add(g_hAppImageList, icon, NULL);
        DeleteObject(icon);
        if (imageIndex < 0) continue;
        LVITEMW item;
        ZeroMemory(&item, sizeof(item));
        item.mask = LVIF_PARAM | LVIF_IMAGE;
        item.iItem = index;
        if (ListView_GetItem(g_ListViewHandle, &item)) {
            item.iImage = imageIndex;
            ListView_SetItem(g_ListViewHandle, &item);
        }
    }
}

static std::wstring ReadRegString(HKEY key, const wchar_t* valueName) {
    WCHAR buffer[2048] = L"";
    DWORD size = sizeof(buffer);
    DWORD type = 0;
    if (RegQueryValueExW(key, valueName, NULL, &type,
                         reinterpret_cast<BYTE*>(buffer), &size) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ))
        return buffer;
    return L"";
}

static void ExpandEnvStrings(std::wstring& text) {
    if (text.find(L'%') == std::wstring::npos) return;
    wchar_t expanded[2048] = L"";
    DWORD length = ExpandEnvironmentStringsW(text.c_str(), expanded, ARRAYSIZE(expanded));
    if (length && length < ARRAYSIZE(expanded))
        text = expanded;
}

static bool RegDwordIs(HKEY key, const wchar_t* valueName, DWORD expected) {
    DWORD data = 0;
    DWORD size = sizeof(data);
    DWORD type = 0;
    return RegQueryValueExW(key, valueName, NULL, &type,
                            reinterpret_cast<BYTE*>(&data), &size) == ERROR_SUCCESS &&
           type == REG_DWORD && data == expected;
}

static bool AlreadyListed(const std::vector<InstalledApp>& apps, const std::wstring& name,
                          const std::wstring& version) {
    for (const InstalledApp& app : apps)
        if (app.name == name && app.version == version)
            return true;
    return false;
}

static void CollectUninstallKey(HKEY root, const wchar_t* subKey, DWORD access,
                                std::vector<InstalledApp>& apps) {
    HKEY key = NULL;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ | access, &key) != ERROR_SUCCESS)
        return;
    WCHAR name[MAX_PATH] = L"";
    for (DWORD index = 0; ; ++index) {
        DWORD nameSize = MAX_PATH;
        LONG result = RegEnumKeyExW(key, index, name, &nameSize, NULL, NULL, NULL, NULL);
        if (result == ERROR_NO_MORE_ITEMS) break;
        if (result != ERROR_SUCCESS) continue;
        HKEY appKey = NULL;
        if (RegOpenKeyExW(key, name, 0, KEY_READ, &appKey) != ERROR_SUCCESS)
            continue;
        std::wstring displayName = ReadRegString(appKey, L"DisplayName");
        std::wstring systemComponent = ReadRegString(appKey, L"SystemComponent");
        std::wstring parentKey = ReadRegString(appKey, L"ParentKeyName");
        std::wstring version = ReadRegString(appKey, L"DisplayVersion");
        std::wstring publisher = ReadRegString(appKey, L"Publisher");
        std::wstring installLocation = ReadRegString(appKey, L"InstallLocation");
        std::wstring uninstallString = ReadRegString(appKey, L"UninstallString");
        std::wstring quietUninstallString = ReadRegString(appKey, L"QuietUninstallString");
        std::wstring modifyPath = ReadRegString(appKey, L"ModifyPath");
        std::wstring displayIcon = ReadRegString(appKey, L"DisplayIcon");
        BOOL systemComponentFlag = (systemComponent == L"1") || RegDwordIs(appKey, L"SystemComponent", 1);
        RegCloseKey(appKey);

        if (displayName.empty() || systemComponentFlag) continue;
        if (!parentKey.empty()) continue;
        if (AlreadyListed(apps, displayName, version)) continue;

        ExpandEnvStrings(installLocation);
        apps.push_back(InstalledApp{displayName, version, publisher, installLocation,
                                    uninstallString, quietUninstallString, modifyPath,
                                    displayIcon});
    }
    RegCloseKey(key);
}

static std::vector<InstalledApp> EnumerateRegisteredApps() {
    std::vector<InstalledApp> apps;
    CollectUninstallKey(HKEY_LOCAL_MACHINE,
                        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
                        KEY_WOW64_64KEY, apps);
    CollectUninstallKey(HKEY_LOCAL_MACHINE,
                        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
                        KEY_WOW64_32KEY, apps);
    CollectUninstallKey(HKEY_CURRENT_USER,
                        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
                        0, apps);
    return apps;
}

struct InstalledLoadContext {
    HWND window;
};

static DWORD WINAPI InstalledAppsLoadThread(LPVOID parameter) {
    std::unique_ptr<InstalledLoadContext> context(static_cast<InstalledLoadContext*>(parameter));
    std::vector<InstalledApp> apps = EnumerateRegisteredApps();
    PostMessageW(context->window, WM_INSTALLED_APPS_LOADED, 0,
                 reinterpret_cast<LPARAM>(new std::vector<InstalledApp>(std::move(apps))));
    return 0;
}

static void StartInstalledAppsLoad(HWND window) {
    if (InterlockedExchange(&g_InstalledLoadInProgress, 1)) return;
    SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_LOADING_REGISTERED));
    HANDLE thread = CreateThread(NULL, 0, InstalledAppsLoadThread,
                                 new InstalledLoadContext{window}, 0, NULL);
    if (thread) CloseHandle(thread);
    else InterlockedExchange(&g_InstalledLoadInProgress, 0);
}

static VOID WINAPI AddInstalledRow(HWND ListView, INT Index, const InstalledApp& app, INT ImageIndex) {
    LVITEMW Item;
    ZeroMemory(&Item, sizeof(Item));
    Item.mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE;
    Item.iItem = Index;
    Item.iSubItem = 0;
    Item.pszText = const_cast<PWSTR>(app.name.c_str());
    Item.lParam = Index;
    Item.iImage = ImageIndex;
    ListView_InsertItem(ListView, &Item);
    const wchar_t* versionText = app.version.empty() ? l10n::Tr(STR_UNKNOWN) : app.version.c_str();
    ListView_SetItemText(ListView, Index, 1, const_cast<PWSTR>(versionText));
    ListView_SetItemText(ListView, Index, 2, const_cast<PWSTR>(app.publisher.c_str()));
}

static HICON LoadInstalledAppIcon(const InstalledApp& app) {
    std::wstring path = app.displayIcon;
    int index = 0;
    size_t comma = path.rfind(L',');
    if (comma != std::wstring::npos) {
        index = _wtoi(path.c_str() + comma + 1);
        if (index < 0) index = 0;
        path = path.substr(0, comma);
    }
    if (path.size() >= 2 && path.front() == L'"' && path.back() == L'"')
        path = path.substr(1, path.size() - 2);
    if (path.empty()) return NULL;
    HICON icon = NULL;
    ExtractIconExW(path.c_str(), index, &icon, NULL, 1);
    if (!icon)
        ExtractIconExW(path.c_str(), index, NULL, &icon, 1);
    return icon;
}

static HBITMAP InstalledAppIconBitmap(const InstalledApp& app, UINT width, UINT height) {
    HICON icon = LoadInstalledAppIcon(app);
    if (!icon) return NULL;
    Bitmap source(icon);
    DestroyIcon(icon);
    if (source.GetLastStatus() != Ok || source.GetWidth() == 0 || source.GetHeight() == 0)
        return NULL;
    Bitmap scaled(width, height, PixelFormat32bppARGB);
    Graphics graphics(&scaled);
    graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    graphics.DrawImage(&source, 0, 0, width, height);
    HBITMAP bitmap = NULL;
    if (scaled.GetLastStatus() != Ok ||
        scaled.GetHBITMAP(Color(255, 224, 224, 224), &bitmap) != Ok)
        return NULL;
    return bitmap;
}

struct InstalledIconLoadContext {
    HWND window;
    std::vector<InstalledApp> apps;
};

static DWORD WINAPI InstalledIconLoaderThread(LPVOID parameter) {
    std::unique_ptr<InstalledIconLoadContext> context(static_cast<InstalledIconLoadContext*>(parameter));
    for (INT index = 0; index < (INT)context->apps.size(); ++index) {
        HBITMAP bitmap = InstalledAppIconBitmap(context->apps[index], 16, 16);
        if (!bitmap) continue;
        PostMessageW(context->window, WM_INSTALLED_ICON_LOADED, 0,
                     reinterpret_cast<LPARAM>(new InstalledIconMessage{index, bitmap}));
    }
    InterlockedExchange(&g_InstalledIconLoaderRunning, 0);
    return 0;
}

static void StartInstalledIconLoader(HWND window) {
    if (InterlockedExchange(&g_InstalledIconLoaderRunning, 1)) return;
    if (g_InstalledApps.empty()) {
        InterlockedExchange(&g_InstalledIconLoaderRunning, 0);
        return;
    }
    HANDLE thread = CreateThread(NULL, 0, InstalledIconLoaderThread,
                                 new InstalledIconLoadContext{window, g_InstalledApps}, 0, NULL);
    if (thread) CloseHandle(thread);
    else InterlockedExchange(&g_InstalledIconLoaderRunning, 0);
}

static const InstalledApp* SelectedInstalledApp() {
    if (g_AppListMode != AppListMode_InstalledInSystem || !g_ListViewHandle) return NULL;
    INT selected = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_SELECTED);
    if (selected < 0)
        selected = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_FOCUSED);
    if (selected < 0) return NULL;
    LVITEMW item;
    ZeroMemory(&item, sizeof(item));
    item.mask = LVIF_PARAM;
    item.iItem = selected;
    if (!ListView_GetItem(g_ListViewHandle, &item)) return NULL;
    INT index = (INT)item.lParam;
    if (index < 0 || index >= (INT)g_InstalledApps.size()) return NULL;
    return &g_InstalledApps[index];
}

static VOID WINAPI SetInstalledToolbarState() {
    if (!g_ToolbarHandle || g_AppListMode != AppListMode_InstalledInSystem) return;
    const InstalledApp* app = SelectedInstalledApp();
    BOOL uninstallOk = app && (!app->uninstallString.empty() || !app->quietUninstallString.empty());
    BOOL modifyOk = app && !app->modifyPath.empty();
    BOOL locationOk = app && !app->installLocation.empty();
    SendMessageW(g_ToolbarHandle, TB_SETSTATE, BUTTON_UNINSTALL, uninstallOk ? TBSTATE_ENABLED : 0);
    SendMessageW(g_ToolbarHandle, TB_SETSTATE, BUTTON_MODIFY, modifyOk ? TBSTATE_ENABLED : 0);
    SendMessageW(g_ToolbarHandle, TB_SETSTATE, BUTTON_OPEN_LOCATION, locationOk ? TBSTATE_ENABLED : 0);
}

static VOID WINAPI ApplyInstalledColumns() {
    if (!g_ListViewHandle) return;
    LVCOLUMNW column;
    ZeroMemory(&column, sizeof(column));
    column.mask = LVCF_TEXT;
    column.pszText = (PWSTR)l10n::Tr(STR_COL_PUBLISHER);
    ListView_SetColumn(g_ListViewHandle, 2, &column);
}

static VOID WINAPI ApplyAppColumns() {
    if (!g_ListViewHandle) return;
    LVCOLUMNW column;
    ZeroMemory(&column, sizeof(column));
    column.mask = LVCF_TEXT;
    column.pszText = (PWSTR)l10n::Tr(STR_COL_DESCRIPTION);
    ListView_SetColumn(g_ListViewHandle, 2, &column);
}

static VOID WINAPI LeaveInstalledView() {
    if (g_AppListMode == AppListMode_Available) return;
    g_AppListMode = AppListMode_Available;
    g_InstalledApps.clear();
    g_DetailsVisible = FALSE;
    g_DetailsExpanded = FALSE;
    ShowWindow(g_DetailsHandle, SW_HIDE);
    BuildToolbarButtons();
    ApplyAppColumns();
    Reposition(g_WindowHandle);
}

static VOID WINAPI EnterInstalledView(HWND window) {
    if (g_AppListMode == AppListMode_InstalledInSystem) return;
    g_AppListMode = AppListMode_InstalledInSystem;
    g_DetailsVisible = FALSE;
    g_DetailsExpanded = FALSE;
    ShowWindow(g_DetailsHandle, SW_HIDE);
    BuildToolbarButtons();
    ApplyInstalledColumns();
    ListView_DeleteAllItems(g_ListViewHandle);
    ImageList_RemoveAll(g_hAppImageList);
    ImageList_AddIcon(g_hAppImageList,
                      LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
    StartInstalledAppsLoad(window);
    Reposition(window);
}

static VOID WINAPI EnterViaLunaBoxPlaceholder() {
    if (g_AppListMode != AppListMode_Available) LeaveInstalledView();
    g_AppListMode = AppListMode_InstalledViaLuna;
    g_DetailsVisible = FALSE;
    g_DetailsExpanded = FALSE;
    ShowWindow(g_DetailsHandle, SW_HIDE);
    ListView_DeleteAllItems(g_ListViewHandle);
    ImageList_RemoveAll(g_hAppImageList);
    ImageList_AddIcon(g_hAppImageList,
                      LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
    SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_VIA_LUNABOX_PLACEHOLDER));
    Reposition(g_WindowHandle);
}

static VOID WINAPI EnterSelectedForInstallPlaceholder() {
    if (g_AppListMode != AppListMode_Available) LeaveInstalledView();
    g_AppListMode = AppListMode_SelectedForInstall;
    g_DetailsVisible = FALSE;
    g_DetailsExpanded = FALSE;
    ShowWindow(g_DetailsHandle, SW_HIDE);
    ListView_DeleteAllItems(g_ListViewHandle);
    ImageList_RemoveAll(g_hAppImageList);
    ImageList_AddIcon(g_hAppImageList,
                      LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
    SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_SELECTED));
    Reposition(g_WindowHandle);
}

static std::wstring ParseCommandFile(const std::wstring& commandLine) {
    if (commandLine.empty()) return L"";
    if (commandLine[0] == L'"') {
        size_t end = commandLine.find(L'"', 1);
        return (end == std::wstring::npos) ? commandLine.substr(1) : commandLine.substr(1, end - 1);
    }
    size_t end = commandLine.find_first_of(L" \t");
    return (end == std::wstring::npos) ? commandLine : commandLine.substr(0, end);
}

static std::wstring ParseCommandArgs(const std::wstring& commandLine) {
    if (commandLine.empty()) return L"";
    size_t start = 0;
    if (commandLine[0] == L'"') {
        size_t end = commandLine.find(L'"', 1);
        start = (end == std::wstring::npos) ? commandLine.size() : end + 1;
    } else {
        size_t end = commandLine.find_first_of(L" \t");
        start = (end == std::wstring::npos) ? commandLine.size() : end;
    }
    size_t first = commandLine.find_first_not_of(L" \t", start);
    return (first == std::wstring::npos) ? L"" : commandLine.substr(first);
}

static bool LaunchProgram(const std::wstring& commandLine, HWND window) {
    if (commandLine.empty()) return false;
    std::wstring file = ParseCommandFile(commandLine);
    if (file.empty()) return false;

    std::vector<wchar_t> buffer(commandLine.begin(), commandLine.end());
    buffer.push_back(L'\0');

    STARTUPINFOW startup;
    ZeroMemory(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process;
    ZeroMemory(&process, sizeof(process));

    if (CreateProcessW(file.c_str(), buffer.data(), NULL, NULL, FALSE, 0,
                       NULL, NULL, &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
    }

    std::wstring args = ParseCommandArgs(commandLine);
    const wchar_t* argsPtr = args.empty() ? NULL : args.c_str();
    HINSTANCE result = ShellExecuteW(window, L"runas", file.c_str(), argsPtr, NULL, SW_SHOWNORMAL);
    if ((INT_PTR)result <= 32)
        result = ShellExecuteW(window, L"open", file.c_str(), argsPtr, NULL, SW_SHOWNORMAL);
    return (INT_PTR)result > 32;
}

static void UpdateInstalledDetails() {
    const InstalledApp* app = SelectedInstalledApp();
    if (!app) {
        g_ScreenshotRequestedAppId = 0;
        g_DetailsExpanded = FALSE;
        g_DetailsVisible = FALSE;
        ShowWindow(g_DetailsHandle, SW_HIDE);
        SetInstalledToolbarState();
        Reposition(g_WindowHandle);
        return;
    }
    WCHAR Details[1024] = L"";
    wsprintfW(Details, l10n::Tr(STR_NAME_LABEL), app->name.c_str());
    SetWindowTextW(g_DetailsName, Details);
    const wchar_t* versionText = app->version.empty() ? l10n::Tr(STR_UNKNOWN) : app->version.c_str();
    wsprintfW(Details, l10n::Tr(STR_VERSION_LABEL), versionText);
    SetWindowTextW(g_DetailsVersion, Details);
    std::wstring publisher = ClampDescription(app->publisher, 512);
    if (publisher.empty()) publisher = l10n::Tr(STR_NO_DESCRIPTION);
    wsprintfW(Details, l10n::Tr(STR_DESCRIPTION_LABEL), publisher.c_str());
    SetWindowTextW(g_DetailsDescription, Details);

    if (g_DetailsAppIconBitmap) {
        DeleteObject(g_DetailsAppIconBitmap);
        g_DetailsAppIconBitmap = NULL;
    }
    g_DetailsAppIconBitmap = InstalledAppIconBitmap(*app, 48, 48);
    if (!g_DetailsAppIconBitmap)
        g_DetailsAppIconBitmap = CreatePlaceholderBitmap(48, 48);
    SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                 (LPARAM)g_DetailsAppIconBitmap);

    g_ScreenshotRequestedAppId = 0;
    ClearScreenshot();
    g_DetailsExpanded = FALSE;
    g_DetailsVisible = TRUE;
    ShowWindow(g_DetailsHandle, SW_SHOW);
    SetWindowTextW(g_DetailsExpandButton, L"^");
    InvalidateRect(g_DetailsHandle, NULL, TRUE);
    SetInstalledToolbarState();
    Reposition(g_WindowHandle);
}

static VOID WINAPI StartAppsLoad(HWND WindowHandle, bool forceRefresh = false) {
    if (InterlockedExchange(&g_LoadInProgress, 1)) return;
    WCHAR query[256] = L"*";
    if (g_EditCtl) {
        GetWindowTextW(g_EditCtl, query, ARRAYSIZE(query));
        if (!query[0]) wcscpy(query, L"*");
    }
    std::wstring key = query;
    if (DataSessionEnabled() && !forceRefresh) {
        std::map<std::wstring, std::vector<AppRow>>::const_iterator cached = g_SearchCatalogs.find(key);
        if (cached != g_SearchCatalogs.end()) {
            PostMessageW(WindowHandle, WM_APPS_LOADED, 0,
                         reinterpret_cast<LPARAM>(new AppsLoadedMessage{cached->second, true, key}));
            return;
        }
    }
    SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_LOADING_APPS));
    LoadAppsContext* context = new LoadAppsContext{WindowHandle, key, forceRefresh};
    HANDLE thread = CreateThread(NULL, 0, LoadAppsThread, context, 0, NULL);
    if (thread) CloseHandle(thread);
    else {
        delete context;
        InterlockedExchange(&g_LoadInProgress, 0);
        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_UNABLE_START_REQUEST));
    }
}

static VOID WINAPI PerformSearch(HWND window) {
    if (g_TreeHandle && g_AvailableRoot) {
        InterlockedExchange(&g_SelectedCategoryId, 0);
        if (TreeView_GetSelection(g_TreeHandle) != g_AvailableRoot)
            TreeView_SelectItem(g_TreeHandle, g_AvailableRoot);
    }
    StartAppsLoad(window);
}

static LRESULT CALLBACK EditControlProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg == WM_KEYDOWN && wParam == VK_RETURN) {
        PerformSearch(g_WindowHandle);
        return 0;
    }
    if (uMsg == WM_KEYDOWN && wParam == VK_ESCAPE) {
        SetWindowTextW(hwnd, L"");
        PerformSearch(g_WindowHandle);
        return 0;
    }
    return CallWindowProcW(g_OriginalEditProc, hwnd, uMsg, wParam, lParam);
}

static INT WINAPI MeasureStaticHeight(HWND Control, INT Width, INT MinimumHeight) {
    HDC Dc = GetDC(Control);
    if (!Dc) return MinimumHeight;

    HFONT Font = (HFONT)SendMessageW(Control, WM_GETFONT, 0, 0);
    HGDIOBJ PreviousFont = Font ? SelectObject(Dc, Font) : NULL;
    RECT TextRect = {0, 0, Width, 0};
    WCHAR Text[1024] = L"";
    GetWindowTextW(Control, Text, ARRAYSIZE(Text));
    DrawTextW(Dc, Text, -1, &TextRect, DT_CALCRECT | DT_NOPREFIX | DT_WORDBREAK);

    if (PreviousFont) SelectObject(Dc, PreviousFont);
    ReleaseDC(Control, Dc);
    return (TextRect.bottom > MinimumHeight) ? TextRect.bottom : MinimumHeight;
}

static VOID WINAPI UpdateDetails() {
    if (g_AppListMode == AppListMode_InstalledInSystem) {
        UpdateInstalledDetails();
        return;
    }
    INT SelectedIndex = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_SELECTED);
    if (SelectedIndex < 0)
        SelectedIndex = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_FOCUSED);

    if (SelectedIndex < 0) {
        g_ScreenshotRequestedAppId = 0;
        ClearScreenshot();
        g_DetailsExpanded = FALSE;
        g_DetailsVisible = FALSE;
        ShowWindow(g_DetailsHandle, SW_HIDE);
        Reposition(g_WindowHandle);
        return;
    }

    WCHAR Name[256] = L"",
        Version[128] = L"",
        Description[512] = L"",
        Details[1024] = L"";

    ListView_GetItemText(g_ListViewHandle, SelectedIndex, 0, Name, ARRAYSIZE(Name));
    ListView_GetItemText(g_ListViewHandle, SelectedIndex, 1, Version, ARRAYSIZE(Version));
    ListView_GetItemText(g_ListViewHandle, SelectedIndex, 2, Description, ARRAYSIZE(Description));

    LVITEMW SelectedItem;
    ZeroMemory(&SelectedItem, sizeof(SelectedItem));
    SelectedItem.mask = LVIF_PARAM;
    SelectedItem.iItem = SelectedIndex;
    ListView_GetItem(g_ListViewHandle, &SelectedItem);
    std::wstring FullDescription;
        for (const AppRow& app : g_Apps) {
            if (app.id == (int)SelectedItem.lParam) {
                FullDescription = app.description;
                if (g_DetailsAppIconBitmap) {
                    DeleteObject(g_DetailsAppIconBitmap);
                    g_DetailsAppIconBitmap = NULL;
                }
                g_DetailsAppIconBitmap = LoadScaledBitmap(app.iconPath, 48, 48);
                if (g_DetailsAppIconBitmap)
                    SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                                 (LPARAM)g_DetailsAppIconBitmap);
                else {
                    g_DetailsAppIconBitmap = CreatePlaceholderBitmap(48, 48);
                    SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                                 (LPARAM)g_DetailsAppIconBitmap);
                }
                InterlockedExchange(&g_PriorityIconAppId, app.id);
                InterlockedExchange(&g_PriorityVersionAppId, app.id);
                if (g_AppVersions.find(app.id) == g_AppVersions.end())
                    StartVersionLoader(g_WindowHandle);
                if (g_ScreenshotRequestedAppId != app.id) {
                    g_ScreenshotRequestedAppId = app.id;
                    g_ScreenshotIndex = 0;
                    ClearScreenshot();
                    if (!app.screenshotUrls.empty())
                        StartScreenshotLoad(g_WindowHandle, app.id, g_ScreenshotIndex, app.screenshotUrls[0]);
                }
                break;
            }
        }

    wsprintfW(Details, l10n::Tr(STR_NAME_LABEL), Name);
    SetWindowTextW(g_DetailsName, Details);
    wsprintfW(Details, l10n::Tr(STR_VERSION_LABEL), Version[0] ? Version : l10n::Tr(STR_UNKNOWN));
    SetWindowTextW(g_DetailsVersion, Details);
    std::wstring Desc = ClampDescription(FullDescription, 512);
    if (Desc.empty()) Desc = l10n::Tr(STR_NO_DESCRIPTION);
    wsprintfW(Details, l10n::Tr(STR_DESCRIPTION_LABEL), Desc.c_str());
    SetWindowTextW(g_DetailsDescription, Details);

    g_DetailsVisible = TRUE;
    ShowWindow(g_DetailsHandle, SW_SHOW);
    SetWindowTextW(g_DetailsExpandButton, g_DetailsExpanded ? L"v" : L"^");
    InvalidateRect(g_DetailsHandle, NULL, TRUE);
    Reposition(g_WindowHandle);
}

static void NavigateScreenshot(HWND window, INT direction) {
    INT selectedIndex = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_SELECTED);
    if (selectedIndex < 0) return;

    LVITEMW item;
    ZeroMemory(&item, sizeof(item));
    item.mask = LVIF_PARAM;
    item.iItem = selectedIndex;
    if (!ListView_GetItem(g_ListViewHandle, &item)) return;

    for (const AppRow& app : g_Apps) {
        if (app.id != (int)item.lParam || app.screenshotUrls.size() < 2) continue;
        INT count = (INT)app.screenshotUrls.size();
        g_ScreenshotIndex = (g_ScreenshotIndex + direction + count) % count;
        ClearScreenshot();
        StartScreenshotLoad(window, app.id, g_ScreenshotIndex,
                           app.screenshotUrls[g_ScreenshotIndex]);
        return;
    }
}

static HWND WINAPI AddListView(HWND WindowHandle) {
    HWND ListView = CreateWindowExW(
        0,
        WC_LISTVIEW,
        L"",
        WS_CHILD | WS_VISIBLE | LVS_REPORT,
        0, 0, 0, 0,
        WindowHandle,
        NULL,
        GetModuleHandle(NULL),
        NULL
    );

    ListView_SetExtendedListViewStyle(ListView, LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES);

    g_hAppImageList = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 1, 16);
    ImageList_AddIcon(g_hAppImageList,
                      LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
    ListView_SetImageList(ListView, g_hAppImageList, LVSIL_SMALL);

    LVCOLUMN Column;

    Column.mask = LVCF_TEXT | LVCF_WIDTH;
    Column.cx = 180;
    Column.pszText = (PWSTR)l10n::Tr(STR_COL_NAME);
    ListView_InsertColumn(ListView, 0, &Column);

    Column.mask = LVCF_TEXT | LVCF_WIDTH;
    Column.cx = 90;
    Column.pszText = (PWSTR)l10n::Tr(STR_COL_VERSION);
    ListView_InsertColumn(ListView, 1, &Column);

    Column.mask = LVCF_TEXT | LVCF_WIDTH;
    Column.cx = 220;
    Column.pszText = (PWSTR)l10n::Tr(STR_COL_DESCRIPTION);
    ListView_InsertColumn(ListView, 2, &Column);

    return ListView;
}

static HWND WINAPI AddDetails(HWND WindowHandle) {
    HWND DetailsHandle = CreateWindowExW(
        WS_EX_CLIENTEDGE,
        L"STATIC",
        NULL,
        WS_CHILD | WS_CLIPCHILDREN | SS_LEFT | SS_NOPREFIX,
        0, 0, 0, 0,
        WindowHandle,
        NULL,
        GetModuleHandle(NULL),
        NULL
    );

    g_DetailsIcon = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD | SS_BITMAP,
                                    0, 0, 48, 48, DetailsHandle, NULL,
                                    GetModuleHandle(NULL), NULL);
    g_DetailsAppIconBitmap = CreatePlaceholderBitmap(48, 48);
    SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                 (LPARAM)g_DetailsAppIconBitmap);

    g_DetailsName = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD | SS_LEFT | SS_NOPREFIX,
                                    0, 0, 300, 24, DetailsHandle, NULL,
                                    GetModuleHandle(NULL), NULL);
    g_DetailsVersion = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD | SS_LEFT | SS_NOPREFIX,
                                        0, 0, 300, 24, DetailsHandle, NULL,
                                        GetModuleHandle(NULL), NULL);
    g_DetailsDescription = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD | SS_LEFT | SS_NOPREFIX,
                                           0, 0, 300, 40, DetailsHandle, NULL,
                                           GetModuleHandle(NULL), NULL);
    g_DetailsScreenshot = CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", l10n::Tr(STR_SCREENSHOT_UNAVAILABLE),
                                          WS_CHILD | SS_CENTER | SS_CENTERIMAGE | SS_BITMAP | SS_NOPREFIX,
                                          0, 0, 180, 80, DetailsHandle, NULL,
                                          GetModuleHandle(NULL), NULL);
    g_OriginalScreenshotProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        g_DetailsScreenshot, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ScreenshotWindowProc)));
        g_ScreenshotNextButton = CreateWindowExW(0, L"BUTTON", L">",
                                                 WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                                                 0, 0, 28, 24, g_DetailsScreenshot,
                                                 (HMENU)BUTTON_SCREENSHOT_NEXT,
                                                 GetModuleHandle(NULL), NULL);
    g_DetailsOpenButton = CreateWindowExW(0, L"BUTTON", l10n::Tr(STR_OPEN_IN_STORE),
                                          WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                                          0, 0, 180, 26, WindowHandle,
                                          (HMENU)BUTTON_OPEN_STORE,
                                          GetModuleHandle(NULL), NULL);
    g_DetailsExpandButton = CreateWindowExW(0, L"BUTTON", L"^",
                                            WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                                            0, 0, 28, 24, WindowHandle,
                                            (HMENU)BUTTON_EXPAND_DETAILS,
                                            GetModuleHandle(NULL), NULL);

    return DetailsHandle;
}

static HWND WINAPI AddEditCtl(HWND WindowHandle) {
    return CreateWindowExW(
        WS_EX_CLIENTEDGE,
        L"EDIT",
        L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 180, 24,
        WindowHandle,
        (HMENU)BUTTON_SEARCH,
        GetModuleHandleW(NULL),
        NULL
    );
}

HFONT WINAPI CreateUIFont(INT Height) {
    LOGFONTW LogFont;

    ZeroMemory(&LogFont, sizeof(LOGFONTW));

    LogFont.lfHeight = Height;
    LogFont.lfWeight = FW_NORMAL;
    wcscpy(LogFont.lfFaceName, L"Tahoma");

    return CreateFontIndirectW(&LogFont);
}

static VOID WINAPI AddMenuBar(HWND WindowHandle) {
    HMENU MenuBar = CreateMenu(),
        FileMenu = CreatePopupMenu(),
        ViewMenu = CreatePopupMenu(),
        HelpMenu = CreatePopupMenu();

    AppendMenuW(FileMenu, MF_STRING, BUTTON_INSTALL, l10n::Tr(STR_INSTALL));
    AppendMenuW(FileMenu, MF_STRING, BUTTON_REFRESH, l10n::Tr(STR_REFRESH));
    AppendMenuW(FileMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(FileMenu, MF_STRING, BUTTON_SETTINGS, l10n::Tr(STR_SETTINGS));
    AppendMenuW(FileMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(FileMenu, MF_STRING, BUTTON_EXIT, l10n::Tr(STR_EXIT));

    AppendMenuW(ViewMenu, MF_STRING, BUTTON_STATUSBAR, l10n::Tr(STR_STATUSBAR));
    CheckMenuItem(ViewMenu, BUTTON_STATUSBAR, MF_BYCOMMAND | MF_CHECKED);

    AppendMenuW(HelpMenu, MF_STRING, BUTTON_ABOUT, l10n::Tr(STR_ABOUT));

    AppendMenuW(MenuBar, MF_POPUP, (UINT_PTR)FileMenu, l10n::Tr(STR_FILE));
    AppendMenuW(MenuBar, MF_POPUP, (UINT_PTR)ViewMenu, l10n::Tr(STR_VIEW));
    AppendMenuW(MenuBar, MF_POPUP, (UINT_PTR)HelpMenu, l10n::Tr(STR_HELP));

    g_FileMenu = FileMenu;
    g_ViewMenu = ViewMenu;
    g_HelpMenu = HelpMenu;

    SetMenu(WindowHandle, MenuBar);
}

static HWND WINAPI AddStatusBar(HWND WindowHandle) {
    HWND StatusHandle = CreateWindowExW(
        0,
        STATUSCLASSNAMEW,
        NULL,
        WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
        0, 0, 0, 0,
        WindowHandle,
        (HMENU)105,
        GetModuleHandleW(NULL),
        NULL
    );

    if (!StatusHandle) return NULL;

    CONST INT StatusWidths[3] = { 
        300, 200, 1
    };

    SendMessageW(StatusHandle, SB_SETPARTS, 3, (LPARAM)StatusWidths);
    SendMessageW(StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_APPS_COUNT));
    SendMessageW(StatusHandle, SB_SETTEXTW, 1, (LPARAM)l10n::Tr(STR_APPS_SELECTED));

    return StatusHandle;
}

static VOID WINAPI GuiAddElements(HWND WindowHandle) {
    INITCOMMONCONTROLSEX InitComms;
    InitComms.dwSize = sizeof(InitComms);
    InitComms.dwICC = ICC_TREEVIEW_CLASSES | ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&InitComms);
    
    AddMenuBar(WindowHandle);

    g_TreeHandle = AddTreeView(WindowHandle);

    ApplyIconList(g_TreeHandle);

    HFONT UiFont = CreateUIFont(15);
    HFONT TreeFont = CreateUIFont(15);

    SendMessageW(g_TreeHandle, WM_SETFONT, (WPARAM)TreeFont, TRUE);
    TreeView_SetItemHeight(g_TreeHandle, 22);

    g_AvailableRoot = AddTreeItem(g_TreeHandle, (PWSTR)l10n::Tr(STR_AVAILABLE), TVI_ROOT, 0);
    TreeView_Expand(g_TreeHandle, g_AvailableRoot, TVE_EXPAND);

    g_SelectedRoot = AddTreeItem(g_TreeHandle, (PWSTR)l10n::Tr(STR_SELECTED), TVI_ROOT, 1);
    g_InstalledRoot = AddTreeItem(g_TreeHandle, (PWSTR)l10n::Tr(STR_INSTALLED), TVI_ROOT, 2);
    g_InstalledSystemNode = AddTreeItem(g_TreeHandle, (PWSTR)l10n::Tr(STR_INSTALLED_ON_SYSTEM),
                                        g_InstalledRoot, 3);
    g_InstalledLunaBoxNode = AddTreeItem(g_TreeHandle, (PWSTR)l10n::Tr(STR_INSTALLED_VIA_LUNABOX),
                                         g_InstalledRoot, 3);

    g_ToolbarHandle = AddToolbar(WindowHandle);
    g_ListViewHandle = AddListView(WindowHandle);
    g_DetailsHandle = AddDetails(WindowHandle);
    g_SplitterHandle = AddSplitter(WindowHandle);
    g_StatusHandle = AddStatusBar(WindowHandle);
    g_EditCtl = AddEditCtl(g_ToolbarHandle);
    g_OriginalEditProc = (WNDPROC)SetWindowLongPtrW(g_EditCtl, GWLP_WNDPROC,
                                                     (LONG_PTR)EditControlProc);
    BuildToolbarButtons();

    SendMessageW(g_EditCtl, EM_SETCUEBANNER, TRUE, (LPARAM)l10n::Tr(STR_SEARCH));
    SendMessageW(g_ListViewHandle, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_DetailsName, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_DetailsVersion, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_DetailsDescription, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_DetailsScreenshot, WM_SETFONT, (WPARAM)UiFont, TRUE);
        SendMessageW(g_ScreenshotNextButton, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_DetailsOpenButton, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_DetailsExpandButton, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_ToolbarHandle, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_EditCtl, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_StatusHandle, WM_SETFONT, (WPARAM)UiFont, TRUE);
    StartAppsLoad(WindowHandle);
    StartCategoriesLoad(WindowHandle, false);
}

static VOID WINAPI Reposition(HWND WindowHandle) {
    RECT Rect;
    GetClientRect(WindowHandle, &Rect);

    DWORD Width = Rect.right,
          Height = Rect.bottom;

    DWORD SplitterSz = 4;
    DWORD ToolbarHeight = 36;
    DWORD DetailsGap = 6;

    DWORD EditWidth = 140,
        EditHeight = 24,
        EditMargin = 8;

    DWORD MinTree = 120,
        MinRight = 280;

    DWORD StatusHeight = 0;

    if (g_StatusHandle && IsWindowVisible(g_StatusHandle)) {
        SendMessageW(g_StatusHandle, WM_SIZE, 0, 0);

        INT parts[3];
        parts[0] = (INT)((LONG)Width * 60 / 100);
        parts[1] = (INT)((LONG)Width * 30 / 100);
        parts[2] = 1;
        if (parts[0] < 160) parts[0] = 160;
        SendMessageW(g_StatusHandle, SB_SETPARTS, 3, (LPARAM)parts);

        RECT StatusRect;
        GetWindowRect(g_StatusHandle, &StatusRect);

        StatusHeight = StatusRect.bottom - StatusRect.top;
    }

    Height = (Height > StatusHeight) ? (Height - StatusHeight) : 0;

    if (Width < MinTree + SplitterSz + MinRight) Width = MinTree + SplitterSz + MinRight;

    if (g_TreeWidth < MinTree) g_TreeWidth = MinTree;
    if (g_TreeWidth > Width - MinRight) g_TreeWidth = Width - MinRight;

        DWORD LeftWidth = g_TreeWidth,
          RightX = g_TreeWidth + SplitterSz,
          RightWidth = Width - RightX,
          ContentHeight = (Height > ToolbarHeight) ? (Height - ToolbarHeight) : 0,
            DetailsVisible = g_DetailsVisible;

                INT DetailsX = 16,
                    DetailsY = 48,
                    TextWidth = RightWidth - DetailsX - 62 - 16;
        if (TextWidth < 160) TextWidth = 160;

        INT DescriptionHeight = MeasureStaticHeight(g_DetailsDescription, TextWidth, 20);
        DWORD DetailsHeight = DetailsY + 56 + DescriptionHeight + 16,
            DetailsPanelHeight = g_DetailsExpanded ? ContentHeight : DetailsHeight,
          ListHeight = (!DetailsVisible)
              ? ContentHeight
              : (g_DetailsExpanded
              ? 0
              : ((ContentHeight > DetailsHeight + DetailsGap)
              ? (ContentHeight - DetailsHeight - DetailsGap)
              : 0));

DWORD TbPad = (DWORD)SendMessageW(g_ToolbarHandle, TB_GETPADDING, 0, 0);
    INT TbPadCy = (INT)HIWORD(TbPad);
    SIZE TbRow;
    if (SendMessageW(g_ToolbarHandle, TB_GETMAXSIZE, 0, (LPARAM)&TbRow) && TbRow.cy > 0) {
        INT ContentCy = TbRow.cy - 2 * TbPadCy;
        if (ContentCy > 0) {
            INT NewCy = ((INT)ToolbarHeight - ContentCy) / 2;
            if (NewCy > 0 && NewCy != TbPadCy)
                SendMessageW(g_ToolbarHandle, TB_SETPADDING, 0,
                             MAKELPARAM((WORD)LOWORD(TbPad), (WORD)NewCy));
        }
    }

    MoveWindow(g_TreeHandle, 0, 0, LeftWidth, Height, TRUE);
    MoveWindow(g_SplitterHandle, LeftWidth, 0, SplitterSz, Height, TRUE);
    MoveWindow(g_ToolbarHandle, RightX, 0, RightWidth, ToolbarHeight, TRUE);
    MoveWindow(g_ListViewHandle, RightX, ToolbarHeight, RightWidth, ListHeight, TRUE);
    MoveWindow(g_DetailsHandle, RightX, ToolbarHeight + ListHeight + DetailsGap,
               RightWidth, DetailsPanelHeight, TRUE);

    INT DetailsTop = ToolbarHeight + ListHeight + DetailsGap,
        ScreenshotY = DetailsY + 56 + DescriptionHeight + 16,
        ScreenshotWidth = RightWidth - DetailsX * 2,
        ScreenshotHeight = DetailsPanelHeight - ScreenshotY - 16;

    MoveWindow(g_DetailsIcon, DetailsX, DetailsY + 2, 48, 48, TRUE);
    MoveWindow(g_DetailsName, DetailsX + 62, DetailsY, TextWidth, 24, TRUE);
    MoveWindow(g_DetailsVersion, DetailsX + 62, DetailsY + 28, TextWidth, 24, TRUE);
    MoveWindow(g_DetailsDescription, DetailsX + 62, DetailsY + 56,
               TextWidth, DescriptionHeight, TRUE);
    MoveWindow(g_DetailsOpenButton, RightX + RightWidth - 40 - 180 - 8,
               DetailsTop + 8,
               180, 26, TRUE);
    MoveWindow(g_DetailsExpandButton, RightX + RightWidth - 40,
               DetailsTop + 8, 28, 24, TRUE);

    BOOL ShowScreenshot = g_AppListMode == AppListMode_Available && DetailsVisible && g_DetailsExpanded &&
                          ScreenshotWidth >= 160 && ScreenshotHeight >= 80;
    ShowWindow(g_DetailsScreenshot, ShowScreenshot ? SW_SHOW : SW_HIDE);
    INT ScreenshotCount = 0;
    INT SelectedScreenshotIndex = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_SELECTED);
    if (SelectedScreenshotIndex >= 0) {
        LVITEMW item;
        ZeroMemory(&item, sizeof(item));
        item.mask = LVIF_PARAM;
        item.iItem = SelectedScreenshotIndex;
        if (ListView_GetItem(g_ListViewHandle, &item)) {
            for (const AppRow& app : g_Apps) {
                if (app.id == (int)item.lParam) {
                    ScreenshotCount = (INT)app.screenshotUrls.size();
                    break;
                }
            }
        }
    }
    BOOL ShowScreenshotNavigation = ShowScreenshot && ScreenshotCount > 1;
    ShowWindow(g_ScreenshotNextButton, ShowScreenshotNavigation ? SW_SHOW : SW_HIDE);
    if (ShowScreenshot) {
        MoveWindow(g_DetailsScreenshot, DetailsX, ScreenshotY,
                  ScreenshotWidth, ScreenshotHeight, TRUE);
        RenderScreenshot();
        if (ShowScreenshotNavigation)
            SetWindowPos(g_ScreenshotNextButton, HWND_TOP,
                         ScreenshotWidth - 36, ScreenshotHeight - 32,
                         28, 24, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    }

    BOOL ShowControls = DetailsVisible;
    ShowWindow(g_ListViewHandle, g_DetailsExpanded ? SW_HIDE : SW_SHOW);
    ShowWindow(g_DetailsIcon, ShowControls ? SW_SHOW : SW_HIDE);
    ShowWindow(g_DetailsName, ShowControls ? SW_SHOW : SW_HIDE);
    ShowWindow(g_DetailsVersion, ShowControls ? SW_SHOW : SW_HIDE);
    ShowWindow(g_DetailsDescription, ShowControls ? SW_SHOW : SW_HIDE);
ShowWindow(g_DetailsOpenButton, g_AppListMode == AppListMode_Available && DetailsVisible && g_DetailsExpanded ? SW_SHOW : SW_HIDE);
ShowWindow(g_DetailsExpandButton, g_AppListMode == AppListMode_Available && DetailsVisible ? SW_SHOW : SW_HIDE);

    if (DetailsVisible) {
        if (g_AppListMode == AppListMode_Available)
            SetWindowPos(g_DetailsExpandButton, HWND_TOP, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
        if (g_DetailsExpanded && g_AppListMode == AppListMode_Available) {
            SetWindowPos(g_DetailsOpenButton, HWND_TOP,
                         RightX + RightWidth - 40 - 180 - 8,
                         DetailsTop + 8,
                         180, 26, SWP_SHOWWINDOW | SWP_NOACTIVATE);
        }
    }

    RedrawWindow(g_DetailsHandle, NULL, NULL,
                 RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    UpdateWindow(g_DetailsExpandButton);
    UpdateWindow(g_DetailsOpenButton);

    INT EditX = RightWidth - EditWidth - EditMargin;
    if (EditX < 8) EditX = 8;

    INT EditY = ((INT)ToolbarHeight - (INT)EditHeight) / 2;
    if (EditY < 0) EditY = 0;

    ShowWindow(g_EditCtl, g_AppListMode == AppListMode_Available ? SW_SHOW : SW_HIDE);
    MoveWindow(g_EditCtl, EditX, 2, EditWidth, EditHeight, TRUE);
}

VOID WINAPI UpdateUILanguage() {
    if (!g_WindowHandle) return;

    if (g_FileMenu) {
        ModifyMenuW(g_FileMenu, BUTTON_INSTALL, MF_BYCOMMAND | MF_STRING, BUTTON_INSTALL, l10n::Tr(STR_INSTALL));
        ModifyMenuW(g_FileMenu, BUTTON_REFRESH, MF_BYCOMMAND | MF_STRING, BUTTON_REFRESH, l10n::Tr(STR_REFRESH));
        ModifyMenuW(g_FileMenu, BUTTON_SETTINGS, MF_BYCOMMAND | MF_STRING, BUTTON_SETTINGS, l10n::Tr(STR_SETTINGS));
        ModifyMenuW(g_FileMenu, BUTTON_EXIT, MF_BYCOMMAND | MF_STRING, BUTTON_EXIT, l10n::Tr(STR_EXIT));
    }
    if (g_ViewMenu) {
        ModifyMenuW(g_ViewMenu, BUTTON_STATUSBAR, MF_BYCOMMAND | MF_STRING, BUTTON_STATUSBAR, l10n::Tr(STR_STATUSBAR));
    }
    if (g_HelpMenu) {
        ModifyMenuW(g_HelpMenu, BUTTON_ABOUT, MF_BYCOMMAND | MF_STRING, BUTTON_ABOUT, l10n::Tr(STR_ABOUT));
    }
    HMENU menuBar = GetMenu(g_WindowHandle);
    if (menuBar) {
        ModifyMenuW(menuBar, (UINT_PTR)g_FileMenu, MF_BYCOMMAND | MF_POPUP | MF_STRING,
                    (UINT_PTR)g_FileMenu, l10n::Tr(STR_FILE));
        ModifyMenuW(menuBar, (UINT_PTR)g_ViewMenu, MF_BYCOMMAND | MF_POPUP | MF_STRING,
                    (UINT_PTR)g_ViewMenu, l10n::Tr(STR_VIEW));
        ModifyMenuW(menuBar, (UINT_PTR)g_HelpMenu, MF_BYCOMMAND | MF_POPUP | MF_STRING,
                    (UINT_PTR)g_HelpMenu, l10n::Tr(STR_HELP));
        DrawMenuBar(g_WindowHandle);
    }

    if (g_AvailableRoot) {
        TVITEMW item;
        ZeroMemory(&item, sizeof(item));
        item.hItem = g_AvailableRoot;
        item.mask = TVIF_TEXT;
        item.pszText = (PWSTR)l10n::Tr(STR_AVAILABLE);
        TreeView_SetItem(g_TreeHandle, &item);
        HTREEITEM sibling = TreeView_GetNextSibling(g_TreeHandle, g_AvailableRoot);
        if (sibling) {
            ZeroMemory(&item, sizeof(item));
            item.hItem = sibling;
            item.mask = TVIF_TEXT;
            item.pszText = (PWSTR)l10n::Tr(STR_SELECTED);
            TreeView_SetItem(g_TreeHandle, &item);
        }
        sibling = sibling ? TreeView_GetNextSibling(g_TreeHandle, sibling) : NULL;
        if (sibling) {
            ZeroMemory(&item, sizeof(item));
            item.hItem = sibling;
            item.mask = TVIF_TEXT;
            item.pszText = (PWSTR)l10n::Tr(STR_INSTALLED);
            TreeView_SetItem(g_TreeHandle, &item);
        }
    }
    if (g_InstalledSystemNode) {
        TVITEMW item;
        ZeroMemory(&item, sizeof(item));
        item.mask = TVIF_TEXT;
        item.hItem = g_InstalledSystemNode;
        item.pszText = (PWSTR)l10n::Tr(STR_INSTALLED_ON_SYSTEM);
        TreeView_SetItem(g_TreeHandle, &item);
    }
    if (g_InstalledLunaBoxNode) {
        TVITEMW item;
        ZeroMemory(&item, sizeof(item));
        item.mask = TVIF_TEXT;
        item.hItem = g_InstalledLunaBoxNode;
        item.pszText = (PWSTR)l10n::Tr(STR_INSTALLED_VIA_LUNABOX);
        TreeView_SetItem(g_TreeHandle, &item);
    }

    if (g_ListViewHandle) {
        const wchar_t* columnNames[] = {l10n::Tr(STR_COL_NAME), l10n::Tr(STR_COL_VERSION),
                                        g_AppListMode == AppListMode_InstalledInSystem ? l10n::Tr(STR_COL_PUBLISHER)
                                                        : l10n::Tr(STR_COL_DESCRIPTION)};
        for (INT column = 0; column < 3; ++column) {
            LVCOLUMNW columnInfo;
            ZeroMemory(&columnInfo, sizeof(columnInfo));
            columnInfo.mask = LVCF_TEXT;
            columnInfo.pszText = (PWSTR)columnNames[column];
            ListView_SetColumn(g_ListViewHandle, column, &columnInfo);
        }
    }

    if (g_ToolbarHandle) {
        BuildToolbarButtons();
    }

    if (g_EditCtl)
        SendMessageW(g_EditCtl, EM_SETCUEBANNER, TRUE, (LPARAM)l10n::Tr(STR_SEARCH));

    SetWindowTextW(g_WindowHandle, l10n::Tr(STR_TITLE));

    if (g_StatusHandle) {
        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_APPS_COUNT));
        SendMessageW(g_StatusHandle, SB_SETTEXTW, 1, (LPARAM)l10n::Tr(STR_APPS_SELECTED));
    }

    UpdateDetails();
    Reposition(g_WindowHandle);
}

LRESULT CALLBACK WindowProc(HWND Hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
        case WM_CREATE: {
            g_WindowHandle = Hwnd;
            GuiAddElements(Hwnd);
            Reposition(Hwnd);
            return FALSE;
        }

        case WM_SIZE: {
            Reposition(Hwnd);
            break;
        }

        case WM_INSTALLED_APPS_LOADED: {
            std::unique_ptr<std::vector<InstalledApp>> apps(reinterpret_cast<std::vector<InstalledApp>*>(lParam));
            InterlockedExchange(&g_InstalledLoadInProgress, 0);
            g_InstalledApps = std::move(*apps);
            if (g_AppListMode != AppListMode_InstalledInSystem) break;
            ListView_DeleteAllItems(g_ListViewHandle);
            ImageList_RemoveAll(g_hAppImageList);
            ImageList_AddIcon(g_hAppImageList,
                              LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
            for (INT index = 0; index < (INT)g_InstalledApps.size(); ++index)
                AddInstalledRow(g_ListViewHandle, index, g_InstalledApps[index], 0);
            StartInstalledIconLoader(Hwnd);
            if (g_InstalledApps.empty()) {
                SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_NO_REGISTERED_APPS));
            } else {
                WCHAR status[256];
                wsprintfW(status, l10n::Tr(STR_LOADED), (INT)g_InstalledApps.size());
                SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)status);
            }
            UpdateDetails();
            SetInstalledToolbarState();
            break;
        }

        case WM_INSTALLED_ICON_LOADED: {
            std::unique_ptr<InstalledIconMessage> message(reinterpret_cast<InstalledIconMessage*>(lParam));
            if (g_AppListMode == AppListMode_InstalledInSystem && message->index >= 0 &&
                message->index < (INT)g_InstalledApps.size()) {
                INT imageIndex = ImageList_Add(g_hAppImageList, message->bitmap, NULL);
                if (imageIndex >= 0) {
                    LVITEMW item;
                    ZeroMemory(&item, sizeof(item));
                    item.mask = LVIF_IMAGE;
                    item.iItem = message->index;
                    item.iImage = imageIndex;
                    ListView_SetItem(g_ListViewHandle, &item);

                    INT selected = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_SELECTED);
                    if (selected == message->index) {
                        if (g_DetailsAppIconBitmap) {
                            DeleteObject(g_DetailsAppIconBitmap);
                            g_DetailsAppIconBitmap = NULL;
                        }
                        g_DetailsAppIconBitmap = InstalledAppIconBitmap(g_InstalledApps[message->index], 48, 48);
                        if (!g_DetailsAppIconBitmap)
                            g_DetailsAppIconBitmap = CreatePlaceholderBitmap(48, 48);
                        SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                                     (LPARAM)g_DetailsAppIconBitmap);
                    }
                }
            }
            DeleteObject(message->bitmap);
            break;
        }

        case WM_APPS_LOADED: {
            std::unique_ptr<AppsLoadedMessage> result(reinterpret_cast<AppsLoadedMessage*>(lParam));
            if (g_AppListMode != AppListMode_Available) {
                if (wParam == 0) InterlockedExchange(&g_LoadInProgress, 0);
                break;
            }
            if (wParam != 0 && (LONG)wParam != InterlockedExchangeAdd(&g_SelectedCategoryId, 0))
                break;
            if (wParam == 0) {
                if (DataSessionEnabled()) g_SearchCatalogs[result->query] = result->apps;
            } else {
                if (DataSessionEnabled()) g_CategoryCatalogs[(INT)wParam] = result->apps;
            }
            g_Apps = result->apps;
            for (size_t index = 0; index < g_Apps.size(); ++index) {
                std::map<int, std::wstring>::const_iterator vit = g_AppVersions.find(g_Apps[index].id);
                if (vit != g_AppVersions.end())
                    g_Apps[index].version = vit->second;
            }
            ListView_DeleteAllItems(g_ListViewHandle);
            ImageList_RemoveAll(g_hAppImageList);
            ImageList_AddIcon(g_hAppImageList,
                              LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
            for (INT index = 0; index < (INT)g_Apps.size(); ++index) {
                AddListViewRow(g_ListViewHandle, index, g_Apps[index], 0);
            }
            ApplyCachedAppIcons();
            StartIconLoader(Hwnd);
            StartVersionLoader(Hwnd);
            InterlockedExchange(&g_LoadInProgress, 0);
            if (result->apps.empty()) {
                SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)(result->fromCache
                    ? l10n::Tr(STR_BACKEND_UNAVAILABLE)
                    : l10n::Tr(STR_BACKEND_NO_APPS)));
            } else {
                WCHAR status[256];
                wsprintfW(status, result->fromCache ? l10n::Tr(STR_LOADED_FROM_CACHE)
                                                    : l10n::Tr(STR_LOADED),
                          (INT)result->apps.size());
                SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)status);
            }
            break;
        }

        case WM_CATEGORIES_LOADED: {
            std::unique_ptr<CategoriesLoadedMessage> result(reinterpret_cast<CategoriesLoadedMessage*>(lParam));
            HTREEITEM child = TreeView_GetChild(g_TreeHandle, g_AvailableRoot);
            while (child) {
                HTREEITEM next = TreeView_GetNextSibling(g_TreeHandle, child);
                TreeView_DeleteItem(g_TreeHandle, child);
                child = next;
            }
            for (INT index = 0; index < (INT)result->categories.size(); ++index) {
                PWSTR name = const_cast<PWSTR>(result->categories[index].name.c_str());
                INT imageIndex = 4 + (index % 9);
                HICON icon = LoadCategoryIcon(result->categories[index].id);
                if (icon) {
                    INT backendImageIndex = ImageList_AddIcon(g_hTreeImageList, icon);
                    if (backendImageIndex >= 0) imageIndex = backendImageIndex;
                }
                AddTreeItem(g_TreeHandle, name, g_AvailableRoot, imageIndex,
                            result->categories[index].id);
            }
            for (const CategoryRow& category : result->categories)
                ApplyCachedCategoryIcon(category);
            StartCategoryIconLoader(Hwnd, result->categories);
            TreeView_Expand(g_TreeHandle, g_AvailableRoot, TVE_EXPAND);
            SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_CATEGORIES_LOADED));
            break;
        }

        case WM_VERSION_LOADED: {
            std::unique_ptr<AppVersionMessage> message(reinterpret_cast<AppVersionMessage*>(lParam));
            if (message->version.empty() || g_AppListMode != AppListMode_Available) break;
            g_AppVersions[message->appId] = message->version;
            bool found = false;
            for (size_t index = 0; index < g_Apps.size(); ++index) {
                if (g_Apps[index].id == message->appId) {
                    g_Apps[index].version = message->version;
                    found = true;
                    break;
                }
            }
            if (!found) break;
            for (INT index = 0; index < ListView_GetItemCount(g_ListViewHandle); ++index) {
                LVITEMW item;
                ZeroMemory(&item, sizeof(item));
                item.mask = LVIF_PARAM;
                item.iItem = index;
                if (ListView_GetItem(g_ListViewHandle, &item) &&
                    (int)item.lParam == message->appId) {
                    ListView_SetItemText(g_ListViewHandle, index, 1,
                                         const_cast<PWSTR>(message->version.c_str()));
                    break;
                }
            }
            INT selected = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_SELECTED);
            if (selected >= 0) {
                LVITEMW item;
                ZeroMemory(&item, sizeof(item));
                item.mask = LVIF_PARAM;
                item.iItem = selected;
                if (ListView_GetItem(g_ListViewHandle, &item) &&
                    (int)item.lParam == message->appId) {
                    WCHAR Details[1024] = L"";
                    wsprintfW(Details, l10n::Tr(STR_VERSION_LABEL), message->version.c_str());
                    SetWindowTextW(g_DetailsVersion, Details);
                }
            }
            break;
        }

        case WM_ICON_LOADED: {
            std::unique_ptr<AppRow> app(reinterpret_cast<AppRow*>(lParam));
            HBITMAP icon = LoadScaledBitmap(app->iconPath, 16, 16);
            if (!icon) break;
            INT imageIndex = ImageList_Add(g_hAppImageList, icon, NULL);
            DeleteObject(icon);
            if (imageIndex < 0) break;
            for (INT index = 0; index < ListView_GetItemCount(g_ListViewHandle); ++index) {
                LVITEMW item;
                ZeroMemory(&item, sizeof(item));
                item.mask = LVIF_PARAM | LVIF_IMAGE;
                item.iItem = index;
                if (ListView_GetItem(g_ListViewHandle, &item) && (int)item.lParam == app->id) {
                    item.iImage = imageIndex;
                    ListView_SetItem(g_ListViewHandle, &item);
                    break;
                }
            }
            if (app->id == g_ScreenshotRequestedAppId) {
                if (g_DetailsAppIconBitmap) DeleteObject(g_DetailsAppIconBitmap);
                g_DetailsAppIconBitmap = LoadScaledBitmap(app->iconPath, 48, 48);
                if (g_DetailsAppIconBitmap)
                    SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                                 (LPARAM)g_DetailsAppIconBitmap);
            }
            break;
        }

        case WM_CATEGORY_ICON_LOADED: {
            std::unique_ptr<CategoryRow> category(reinterpret_cast<CategoryRow*>(lParam));
            ApplyCachedCategoryIcon(*category);
            break;
        }

        case WM_SCREENSHOT_LOADED: {
            std::unique_ptr<ScreenshotLoadedMessage> result(reinterpret_cast<ScreenshotLoadedMessage*>(lParam));
            ShowScreenshot(*result);
            break;
        }

        case WM_GETMINMAXINFO: {
            LPMINMAXINFO Minmaxinf = (LPMINMAXINFO)lParam;
            Minmaxinf->ptMinTrackSize.x = 640;
            Minmaxinf->ptMinTrackSize.y = 280;
            break;
        }   

        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case BUTTON_INSTALL: {
                    if (g_AppListMode == AppListMode_Available)
                        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_INSTALL_REQUESTED));
                    break;
                }

                case BUTTON_REFRESH: {
                    if (g_AppListMode == AppListMode_InstalledInSystem) {
                        StartInstalledAppsLoad(Hwnd);
                        break;
                    }
                    bool clearCache = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    if (clearCache) ClearLunaBoxCache();
                    StartAppsLoad(Hwnd, true);
                    StartCategoriesLoad(Hwnd, true);
                    break;
                }

                case BUTTON_UNINSTALL: {
                    const InstalledApp* app = SelectedInstalledApp();
                    if (!app) break;
                    std::wstring command = app->uninstallString;
                    if (command.empty()) command = app->quietUninstallString;
                    if (command.empty() || !LaunchProgram(command, Hwnd)) {
                        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                     (LPARAM)l10n::Tr(STR_APP_CONTROL_NOT_AVAILABLE));
                        break;
                    }
                    SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                 (LPARAM)l10n::Tr(STR_UNINSTALL_REQUESTED));
                    break;
                }

                case BUTTON_MODIFY: {
                    const InstalledApp* app = SelectedInstalledApp();
                    if (app && !app->modifyPath.empty() && LaunchProgram(app->modifyPath, Hwnd)) {
                        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                     (LPARAM)l10n::Tr(STR_MODIFY_REQUESTED));
                    } else {
                        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                     (LPARAM)l10n::Tr(STR_APP_CONTROL_NOT_AVAILABLE));
                    }
                    break;
                }

                case BUTTON_OPEN_LOCATION: {
                    const InstalledApp* app = SelectedInstalledApp();
                    if (app && !app->installLocation.empty()) {
                        HINSTANCE result = ShellExecuteW(Hwnd, L"open",
                                                         app->installLocation.c_str(),
                                                         NULL, NULL, SW_SHOWNORMAL);
                        if ((INT_PTR)result > 32)
                            SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                         (LPARAM)l10n::Tr(STR_OPEN_LOCATION_REQUESTED));
                        else
                            SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                         (LPARAM)l10n::Tr(STR_APP_CONTROL_NOT_AVAILABLE));
                    } else {
                        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                     (LPARAM)l10n::Tr(STR_APP_CONTROL_NOT_AVAILABLE));
                    }
                    break;
                }

                case BUTTON_SEARCH: {
                    if (HIWORD(wParam) == BN_CLICKED)
                        PerformSearch(Hwnd);
                    break;
                }

                case BUTTON_SETTINGS: {
                    ShowSettings(Hwnd);
                    break;
                }

                case BUTTON_OPEN_STORE: {
                    INT SelectedIndex = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_SELECTED);
                    WCHAR StoreUrl[512] = L"";
                    LVITEMW Item;
                    ZeroMemory(&Item, sizeof(Item));
                    Item.mask = LVIF_PARAM;
                    Item.iItem = SelectedIndex;
                    if (SelectedIndex >= 0 && ListView_GetItem(g_ListViewHandle, &Item)) {
                        wsprintfW(StoreUrl, APP_URL L"/app.php?id=%d", (INT)Item.lParam);
                        ShellExecuteW(Hwnd, L"open", StoreUrl, NULL, NULL, SW_SHOWNORMAL);
                    }
                    break;
                }

                case BUTTON_EXPAND_DETAILS: {
                    g_DetailsExpanded = !g_DetailsExpanded;
                    SetWindowTextW(g_DetailsExpandButton, g_DetailsExpanded ? L"v" : L"^");
                    InvalidateRect(g_DetailsHandle, NULL, TRUE);
                    Reposition(Hwnd);
                    break;
                }

                case BUTTON_SCREENSHOT_NEXT: {
                    NavigateScreenshot(Hwnd, 1);
                    break;
                }

                case BUTTON_EXIT: {
                    DestroyWindow(Hwnd);
                    break;
                }

                case BUTTON_ABOUT: {
                    ShowAbout(Hwnd);
                    break;
                }

                case BUTTON_STATUSBAR: {
                    ShowWindow(g_StatusHandle, IsWindowVisible(g_StatusHandle) ? SW_HIDE : SW_SHOW);
                    Reposition(Hwnd);
                    break;
                }
            }
            break;
        }

        case WM_NOTIFY: {
            LPNMHDR Notification = (LPNMHDR)lParam;
            if (Notification->hwndFrom == g_TreeHandle &&
                Notification->code == TVN_SELCHANGEDW) {
                NMTREEVIEWW* treeNotification = reinterpret_cast<NMTREEVIEWW*>(lParam);
                HTREEITEM selectedItem = treeNotification->itemNew.hItem;
                if (selectedItem == g_AvailableRoot) {
                    InterlockedExchange(&g_SelectedCategoryId, 0);
                    if (g_AppListMode != AppListMode_Available) LeaveInstalledView();
                    StartAppsLoad(Hwnd);
                } else if (selectedItem == g_SelectedRoot) {
                    EnterSelectedForInstallPlaceholder();
                } else if (selectedItem == g_InstalledRoot) {
                    TreeView_Expand(g_TreeHandle, g_InstalledRoot, TVE_EXPAND);
                    if (g_InstalledSystemNode &&
                        TreeView_GetSelection(g_TreeHandle) != g_InstalledSystemNode)
                        TreeView_SelectItem(g_TreeHandle, g_InstalledSystemNode);
                    else
                        EnterInstalledView(Hwnd);
                } else if (selectedItem == g_InstalledSystemNode) {
                    EnterInstalledView(Hwnd);
                } else if (selectedItem == g_InstalledLunaBoxNode) {
                    EnterViaLunaBoxPlaceholder();
                } else if (treeNotification->itemNew.lParam > 0) {
                    InterlockedExchange(&g_SelectedCategoryId,
                                        (LONG)treeNotification->itemNew.lParam);
                    InterlockedExchange(&g_PriorityCategoryIconId,
                                        (LONG)treeNotification->itemNew.lParam);
                    if (g_AppListMode != AppListMode_Available) LeaveInstalledView();
                    StartCategoryAppsLoad(Hwnd, (INT)treeNotification->itemNew.lParam);
                }
            }
            if (Notification->hwndFrom == g_ListViewHandle &&
                (Notification->code == LVN_ITEMCHANGED ||
                 Notification->code == NM_CLICK ||
                 Notification->code == NM_SETFOCUS)) {
                UpdateDetails();
            }
            break;
        }

        case WM_SETCURSOR: {
            POINT CurPoint;
            GetCursorPos(&CurPoint);
            ScreenToClient(Hwnd, &CurPoint);

            if (CurPoint.x >= (LONG)g_TreeWidth && CurPoint.x <= (LONG)(g_TreeWidth + 4)){
                SetCursor(LoadCursorW(NULL, IDC_SIZEWE));
                return TRUE;
            }

            return DefWindowProcW(Hwnd, uMsg, wParam, lParam);
        }

        case WM_MOUSEMOVE: {
            if (g_Dragging) {
                POINT CurPoint;
                GetCursorPos(&CurPoint);
                ScreenToClient(Hwnd, &CurPoint);

                RECT Rect;
                GetClientRect(Hwnd, &Rect);

                DWORD MaxSize = Rect.right - 280,
                      MinSize = 120;

                g_TreeWidth = CurPoint.x;

                if (g_TreeWidth < MinSize) g_TreeWidth = MinSize;
                if (g_TreeWidth > MaxSize) g_TreeWidth = MaxSize;
                Reposition(Hwnd);
            }
            break;
        }

        case WM_LBUTTONUP: {
            if (g_Dragging) {
                g_Dragging = FALSE;
                ReleaseCapture();
            }
            break;
        }

        case WM_LBUTTONDOWN: {
            POINT CurPoint;
            GetCursorPos(&CurPoint);
            ScreenToClient(Hwnd, &CurPoint);

            if (CurPoint.x >= (INT)g_TreeWidth && CurPoint.x - (INT)g_TreeWidth <= 4) {
                g_Dragging = TRUE;
                SetCapture(Hwnd);
            }
            break;
        }

        case WM_FOCUS_REQUESTED: {
            if (IsIconic(Hwnd) || !IsWindowVisible(Hwnd))
                ShowWindow(Hwnd, SW_RESTORE);
            SetWindowPos(Hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
            SetWindowPos(Hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE);
            SetForegroundWindow(Hwnd);
            SetActiveWindow(Hwnd);
            SetFocus(Hwnd);
            return 0;
        }

        case WM_DESTROY: {
            PostQuitMessage(0);
            return 0;
        }

        default:
            return DefWindowProcW(Hwnd, uMsg, wParam, lParam);
    }
    return 0;
}

static const wchar_t kSingleInstanceMutexName[] = L"Local\\com.ivan2282.lunabox";
static HANDLE g_SingleInstanceMutex = NULL;

static std::wstring BuildUserIdentifier() {
    HANDLE token = NULL;
    std::wstring identifier = L"unknown";
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        DWORD size = 0;
        GetTokenInformation(token, TokenUser, NULL, 0, &size);
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && size > 0) {
            std::vector<BYTE> buffer(size);
            if (GetTokenInformation(token, TokenUser, buffer.data(), size, &size)) {
                TOKEN_USER* user = reinterpret_cast<TOKEN_USER*>(buffer.data());
                wchar_t* text = NULL;
                if (ConvertSidToStringSidW(user->User.Sid, &text) && text) {
                    identifier = text;
                    LocalFree(text);
                }
            }
        }
        CloseHandle(token);
    }
    return identifier;
}

static std::wstring FocusPipePath() {
    return L"\\\\.\\pipe\\com.ivan2282.lunabox-" + BuildUserIdentifier();
}

static void RequestFocus() {
    std::wstring pipePath = FocusPipePath();
    for (int attempt = 0; attempt < 10; ++attempt) {
        HANDLE pipe = CreateFileW(pipePath.c_str(), GENERIC_WRITE, 0, NULL,
                                  OPEN_EXISTING, 0, NULL);
        if (pipe != INVALID_HANDLE_VALUE) {
            static const char kFocusCommand[] = "FOCUS";
            DWORD written = 0;
            WriteFile(pipe, kFocusCommand, (DWORD)strlen(kFocusCommand), &written, NULL);
            FlushFileBuffers(pipe);
            CloseHandle(pipe);
            return;
        }
        DWORD error = GetLastError();
        if (error == ERROR_PIPE_BUSY || error == ERROR_FILE_NOT_FOUND) {
            Sleep(100);
            continue;
        }
        break;
    }
}

static DWORD WINAPI FocusPipeServerProc(LPVOID) {
    std::wstring pipePath = FocusPipePath();
    for (;;) {
        HANDLE pipe = CreateNamedPipeW(pipePath.c_str(),
                                       PIPE_ACCESS_DUPLEX,
                                       PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                                       1, 64, 64, 0, NULL);
        if (pipe == INVALID_HANDLE_VALUE)
            break;
        if (!ConnectNamedPipe(pipe, NULL) && GetLastError() != ERROR_PIPE_CONNECTED) {
            CloseHandle(pipe);
            continue;
        }
        char buffer[64] = "";
        DWORD bytesRead = 0;
        if (ReadFile(pipe, buffer, sizeof(buffer), &bytesRead, NULL) &&
            bytesRead >= 5 && memcmp(buffer, "FOCUS", 5) == 0) {
            PostMessageW(g_WindowHandle, WM_FOCUS_REQUESTED, 0, 0);
        }
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
    }
    return 0;
}

static bool AcquireSingleInstanceAndFocus() {
    g_SingleInstanceMutex = CreateMutexW(NULL, TRUE, kSingleInstanceMutexName);
    if (g_SingleInstanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        RequestFocus();
        return false;
    }
    HANDLE thread = CreateThread(NULL, 0, FocusPipeServerProc, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
    return true;
}

INT WINAPI InitGUI(HINSTANCE Instance, INT ShowCmd) {
    if (!AcquireSingleInstanceAndFocus())
        return 0;

    LoadContentLanguage();
    LoadCacheMode();
    ApplyCacheModePolicy();
    GdiplusStartupInput gdiplusInput;
    ZeroMemory(&gdiplusInput, sizeof(gdiplusInput));
    gdiplusInput.GdiplusVersion = 1;
    if (GdiplusStartup(&g_GdiplusToken, &gdiplusInput, NULL) != Ok)
        g_GdiplusToken = 0;

    WNDCLASSEXW WindowClass;
    WindowClass.cbSize = sizeof(WNDCLASSEXW);
    WindowClass.style = CS_HREDRAW | CS_VREDRAW;
    WindowClass.lpfnWndProc = WindowProc;
    WindowClass.cbClsExtra = 0;
    WindowClass.cbWndExtra = 0;
    WindowClass.hInstance = Instance;
    WindowClass.hIcon = LoadIconW(Instance, MAKEINTRESOURCEW(IDI_LOGO));
    WindowClass.hCursor = LoadCursor(NULL, IDC_ARROW);
    WindowClass.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    WindowClass.lpszMenuName = NULL;
    WindowClass.lpszClassName = MainClassName;
    WindowClass.hIconSm = LoadIconW(Instance, MAKEINTRESOURCEW(IDI_LOGO));

    RegisterClassExW(&WindowClass);

    HWND Hwnd = CreateWindowExW(
        0,
        WindowClass.lpszClassName,
        l10n::Tr(STR_TITLE),
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        780, 520,
        NULL, NULL, Instance, NULL
    );

    ShowWindow(Hwnd, ShowCmd);
    UpdateWindow(Hwnd);

#ifdef RUNABOX_SOUND
    PlaySoundW(MAKEINTRESOURCEW(IDR_RUNABOX_SOUND), Instance, SND_RESOURCE | SND_ASYNC);
#endif

    MSG Msg;

    while (GetMessageW(&Msg, NULL, 0, 0)) {
            TranslateMessage(&Msg);
            DispatchMessageW(&Msg);
    }

    ClearScreenshot();
    if (g_DetailsAppIconBitmap) {
        DeleteObject(g_DetailsAppIconBitmap);
        g_DetailsAppIconBitmap = NULL;
    }
    if (g_GdiplusToken) GdiplusShutdown(g_GdiplusToken);

    return Msg.wParam;
}

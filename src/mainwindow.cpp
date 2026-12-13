#include "mainwindow.hpp"

#include <commctrl.h>
#include <richedit.h>
#include <gdiplus.h>
#include <mmsystem.h>
#include <objidl.h>
#include <windowsx.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <winver.h>
#include <sddl.h>
#include <shlobj.h>
#include <oleauto.h>
#include <fstream>
#include <memory>
#include <map>
#include <string>
#include <vector>
#include <cstring>
#include <shlwapi.h>

#include "core_helpers.hpp"
#include "net.hpp"
#include "res.hpp"
#include "resource.h"
#include "translations.hpp"
#include <winerror.h>
#include "settings.cpp"
#include "aboutwindow.cpp"

using namespace Gdiplus;
using namespace l10n;

static UINT g_Dpi = 96;

void InitializeDpi() noexcept {
    UINT dpi = 0;
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        typedef UINT (WINAPI *GetDpiForSystemFn)();
        GetDpiForSystemFn getDpiForSystem =
            reinterpret_cast<GetDpiForSystemFn>(GetProcAddress(user32, "GetDpiForSystem"));
        if (getDpiForSystem)
            dpi = getDpiForSystem();
    }
    if (!dpi) {
        HDC dc = GetDC(NULL);
        if (dc) {
            dpi = static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
            ReleaseDC(NULL, dc);
        }
    }
    g_Dpi = dpi ? dpi : 96;
}

int ScaleDpi(int value) noexcept {
    return MulDiv(value, static_cast<int>(g_Dpi), 96);
}

std::wstring g_ContentLanguage = L"en";
int g_CacheMode = CACHE_MEDIA;
std::wstring g_PlatformPreference = L"auto";

std::wstring DetectedPlatformCode() {
    static std::wstring cached;
    if (!cached.empty()) return cached;

    DWORD major = 5;
    DWORD minor = 1;
    bool detected = false;

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll) {
        typedef LONG (WINAPI *RtlGetVersionFn)(OSVERSIONINFOW*);
        RtlGetVersionFn rtlGetVersion =
            reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
        if (rtlGetVersion) {
            OSVERSIONINFOW vi;
            ZeroMemory(&vi, sizeof(vi));
            vi.dwOSVersionInfoSize = sizeof(vi);
            if (rtlGetVersion(&vi) == 0) {
                major = vi.dwMajorVersion;
                minor = vi.dwMinorVersion;
                detected = true;
            }
        }
    }
    if (!detected) {
        OSVERSIONINFOW vi;
        ZeroMemory(&vi, sizeof(vi));
        vi.dwOSVersionInfoSize = sizeof(vi);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
        if (GetVersionExW(&vi)) {
            major = vi.dwMajorVersion;
            minor = vi.dwMinorVersion;
        }
#pragma GCC diagnostic pop
    }
    cached = PlatformCodeForWindowsVersion(major, minor);
    return cached;
}

std::wstring ActivePlatformCode() {
    return ResolveActivePlatformCode(g_PlatformPreference, DetectedPlatformCode());
}


HFONT WINAPI CreateUIFont(INT Height);
void ClearLunaBoxCache();
static VOID WINAPI BuildToolbarButtons();
static VOID WINAPI SetInstalledToolbarState();
static void UpdateStatusProgress();

PCWSTR MainClassName = L"LunaBox";

HWND g_WindowHandle = NULL,
    g_TreeHandle = NULL,
    g_ToolbarHandle = NULL,
    g_ListViewHandle = NULL,
    g_DetailsHandle = NULL,
    g_DetailsIcon = NULL,
    g_DetailsName = NULL,
    g_DetailsVersion = NULL,
    g_DetailsVersionCombo = NULL,
    g_DetailsDescription = NULL,
    g_DetailsScreenshot = NULL,
    g_ScreenshotNextButton = NULL,
    g_DetailsOpenButton = NULL,
    g_DetailsExpandButton = NULL,
    g_EditCtl = NULL,
    g_SplitterHandle = NULL,
    g_StatusHandle = NULL,
    g_StatusProgress = NULL;

static HTREEITEM g_AvailableRoot = NULL;
static HTREEITEM g_SelectedRoot = NULL;

static HTREEITEM g_InstalledRoot = NULL,
    g_InstalledSystemNode = NULL,
    g_InstalledLunaBoxNode = NULL;

static int g_AppListMode = AppListMode_Available;
static volatile LONG g_InstalledLoadInProgress = 0;
static volatile LONG g_InstalledIconLoaderRunning = 0;
static volatile LONG g_InstallInProgress = 0;
static volatile LONG g_InstallCancelRequested = 0;
static volatile LONG g_SelfUpdateCheckRunning = 0;
static bool g_StatusProgressDeterminate = false;

static int g_ToolbarInstallIcon = 0,
    g_ToolbarRefreshIcon = 0,
    g_ToolbarSettingsIcon = 0,
    g_ToolbarSearchIcon = 0,
    g_ToolbarOpenLocationIcon = 0;
    
static DWORD g_TreeWidth = 0;
static BOOL g_Dragging = FALSE;
static BOOL g_DetailsExpanded = FALSE;
static BOOL g_DetailsVisible = FALSE;
static volatile LONG g_GeneralAppsLoadCount = 0;
static volatile LONG g_CatalogGeneration = 0;
static LONG g_PartialAppsGeneration = 0;
static int g_ScreenshotRequestedAppId = 0;
static int g_ScreenshotIndex = 0;
static volatile LONG g_SelectedCategoryId = 0;
static volatile LONG g_PriorityIconAppId = 0;
static volatile LONG g_IconLoaderGeneration = 0;
static volatile LONG g_IconLoaderActiveThreads = 0;
static volatile LONG g_PriorityCategoryIconId = 0;
static volatile LONG g_CategoryIconLoaderRunning = 0;
static volatile LONG g_CategoriesLoadCount = 0;
static volatile LONG g_CategoryAppsLoadCount = 0;
static bool g_StatusProgressActive = false;
static bool g_SyncingChecks = false;
static bool g_RebuildingCategoriesTree = false;
static bool g_SystemWideMode = false;
static HBITMAP g_ScreenshotBitmap = NULL;
static HBITMAP g_DetailsAppIconBitmap = NULL;
static std::wstring g_ScreenshotPath;
static ULONG_PTR g_GdiplusToken = 0;
static WNDPROC g_OriginalScreenshotProc = NULL;
static WNDPROC g_OriginalEditProc = NULL;
static WNDPROC g_OriginalDetailsProc = NULL;
static HMODULE g_RichEditModule = NULL;
static bool g_DetailsDescriptionIsRichEdit = false;
static std::wstring g_DetailsDescriptionPlain;
static std::vector<MarkdownLink> g_DetailsDescriptionLinks;
static int g_DetailsAppId = 0;
static bool g_DetailsHasVersionCombo = false;
static bool g_SyncingVersionCombo = false;
static std::vector<DistributionInfo> g_DetailsDistributions;
static std::map<int, std::vector<DistributionInfo>> g_AppDistributionsCache;
static std::map<int, int> g_SelectedDistributionIds;
static volatile LONG g_DistFetchGeneration = 0;

HIMAGELIST g_hImageList = NULL,
    g_hTreeImageList = NULL,
    g_hAppImageList = NULL;

static HMENU g_FileMenu = NULL,
    g_ViewMenu = NULL,
    g_HelpMenu = NULL;

VOID WINAPI UpdateUILanguage();
static VOID WINAPI Reposition(HWND WindowHandle);
static VOID WINAPI SetSelectedToolbarState();
static void StartSelectedAppsInstall(HWND window);
static std::wstring ReadRegString(HKEY key, const wchar_t* valueName);

static std::wstring ClampDescription(const std::wstring& text, size_t max = 512) {
    if (text.size() <= max) return text;
    return text.substr(0, max) + L"...";
}

static std::wstring ContentLanguageHeader() {
    std::wstring apiLanguage = g_ContentLanguage == L"ua" ? L"uk" : g_ContentLanguage;
    return L"Accept-Language: " + apiLanguage + L"\r\n";
}

static HWND WINAPI AddSplitter(HWND WindowHandle) {
    return CreateWindowExW(
        0,
        L"STATIC",
        NULL,
        WS_CHILD | WS_VISIBLE,
        ScaleDpi(180), 0, ScaleDpi(4), ScaleDpi(400),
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

#pragma pack(push, 1)
struct LunaGrpIconDirHeader {
    WORD Reserved;
    WORD Type;
    WORD Count;
};

struct LunaGrpIconDirEntry {
    BYTE Width;
    BYTE Height;
    BYTE ColorCount;
    BYTE Reserved;
    WORD Planes;
    WORD BitCount;
    DWORD BytesInRes;
    WORD Id;
};
#pragma pack(pop)

static HICON LoadBestSupportedIcon(HINSTANCE Instance, INT IconId, INT TargetSize,
                                   INT* NativeSize) {
    if (NativeSize) *NativeSize = 0;

    HRSRC GroupResource = FindResourceW(Instance, MAKEINTRESOURCEW(IconId), RT_GROUP_ICON);
    if (GroupResource) {
        HGLOBAL GroupMemory = LoadResource(Instance, GroupResource);
        if (GroupMemory) {
            CONST BYTE* GroupBytes = (CONST BYTE*)LockResource(GroupMemory);
            CONST LunaGrpIconDirHeader* Header = (CONST LunaGrpIconDirHeader*)GroupBytes;
            CONST LunaGrpIconDirEntry* Entries =
                (CONST LunaGrpIconDirEntry*)(GroupBytes + sizeof(LunaGrpIconDirHeader));
            CONST WORD Count = Header->Count < 64 ? Header->Count : 64;
            BOOL Tried[64] = {};

            for (INT Rank = 0; Rank < 3; ++Rank) {
                for (;;) {
                    CONST LunaGrpIconDirEntry* Best = NULL;
                    INT BestIndex = -1;
                    DWORD BestDistance = 0;
                    for (WORD Index = 0; Index < Count; ++Index) {
                        if (Tried[Index]) continue;
                        DWORD Size = Entries[Index].Width ? Entries[Index].Width : 256;
                        INT EntryRank = Size == (DWORD)TargetSize ? 0 : (Size > (DWORD)TargetSize ? 1 : 2);
                        if (EntryRank != Rank) continue;
                        DWORD Distance = Size > (DWORD)TargetSize
                            ? Size - TargetSize
                            : TargetSize - Size;
                        if (!Best || Distance < BestDistance) {
                            BestDistance = Distance;
                            Best = &Entries[Index];
                            BestIndex = Index;
                        }
                    }
                    if (!Best) break;
                    Tried[BestIndex] = TRUE;

                    HRSRC IconResource = FindResourceW(Instance, MAKEINTRESOURCEW(Best->Id), RT_ICON);
                    if (!IconResource) continue;
                    HGLOBAL IconMemory = LoadResource(Instance, IconResource);
                    if (!IconMemory) continue;
                    LPVOID IconData = LockResource(IconMemory);
                    DWORD IconSize = SizeofResource(Instance, IconResource);
                    if (!IconData || !IconSize) continue;

                    DWORD FrameSize = Best->Width ? Best->Width : 256;
                    HICON Icon = CreateIconFromResourceEx((BYTE*)IconData, IconSize, TRUE, 0x00030000,
                                                          (INT)FrameSize, (INT)FrameSize,
                                                          LR_DEFAULTCOLOR);
                    if (Icon) {
                        if (NativeSize) *NativeSize = (INT)FrameSize;
                        return Icon;
                    }
                }
            }
        }
    }

    HICON Fallback = (HICON)LoadImageW(Instance, MAKEINTRESOURCEW(IconId), IMAGE_ICON,
                                       TargetSize, TargetSize, LR_DEFAULTCOLOR);
    if (NativeSize && Fallback) *NativeSize = TargetSize;
    return Fallback;
}

static HBITMAP RenderScaledIcon(HICON SourceIcon, UINT Size) {
    HBITMAP Result = NULL;
    Bitmap* Source = Bitmap::FromHICON(SourceIcon);
    if (Source && Source->GetLastStatus() == Ok &&
        Source->GetWidth() > 0 && Source->GetHeight() > 0) {
        Bitmap Scaled(Size, Size, PixelFormat32bppARGB);
        if (Scaled.GetLastStatus() == Ok) {
            Graphics graphics(&Scaled);
            graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
            graphics.DrawImage(Source, 0, 0, Size, Size);
            if (Scaled.GetLastStatus() == Ok)
                Scaled.GetHBITMAP(Color(255, 255, 255, 0), &Result);
        }
    }

    delete Source;
    return Result;
}

static INT AddResourceIcon(HIMAGELIST ImageList, HINSTANCE Instance, INT IconId, UINT Size) {
    INT NativeSize = 0;
    HICON Icon = LoadBestSupportedIcon(Instance, IconId, (INT)Size, &NativeSize);
    if (!Icon) return -1;

    INT Result = -1;
    if (NativeSize == (INT)Size) {
        Result = ImageList_AddIcon(ImageList, Icon);
    } else {
        HBITMAP Scaled = RenderScaledIcon(Icon, Size);
        if (Scaled) {
            Result = ImageList_Add(ImageList, Scaled, NULL);
            DeleteObject(Scaled);
        } else {
            Result = ImageList_AddIcon(ImageList, Icon);
        }
    }

    DestroyIcon(Icon);
    return Result;
}

static HWND WINAPI AddToolbar(HWND WindowHandle) {
    CONST DWORD ImageListID = 0,
        BitmapSize = ScaleDpi(20),
        NumButtons = 5;

    HWND ToolbarHandle = CreateWindowExW(
        0, 
        TOOLBARCLASSNAME, 
        NULL,          
        WS_CHILD | TBSTYLE_LIST | CCS_NOPARENTALIGN | CCS_NORESIZE, 
        0, 0, 0, ScaleDpi(24), 
        WindowHandle, 
        NULL, 
        GetModuleHandle(NULL), 
        NULL
    );
        
    if (ToolbarHandle == NULL) return NULL;

    g_hImageList = ImageList_Create(BitmapSize, BitmapSize, ILC_COLOR32 | ILC_MASK, NumButtons, 0);

    SendMessageW(ToolbarHandle, TB_LOADIMAGES, (WPARAM)IDB_STD_SMALL_COLOR, (LPARAM)HINST_COMMCTRL);
    SendMessageW(ToolbarHandle, TB_SETIMAGELIST, (WPARAM)ImageListID, (LPARAM)g_hImageList);

    CONST struct {
        INT IconId;
        INT* Index;
    } ToolbarIcons[] = {
        {IDI_INSTALL, &g_ToolbarInstallIcon},
        {IDI_SETTINGS, &g_ToolbarSettingsIcon},
        {IDI_REFRESH, &g_ToolbarRefreshIcon},
        {IDI_GLOBE, &g_ToolbarSearchIcon},
        {IDI_PROGRAMS, &g_ToolbarOpenLocationIcon}
    };

    for (CONST auto& Entry : ToolbarIcons) {
        *Entry.Index = AddResourceIcon(g_hImageList, GetModuleHandleW(NULL), Entry.IconId, BitmapSize);
        if (*Entry.Index < 0) {
            *Entry.Index = ImageList_AddIcon(
                g_hImageList,
                LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(Entry.IconId)));
        }
    }

    ShowWindow(ToolbarHandle, TRUE);

    SendMessageW(ToolbarHandle, TB_BUTTONSTRUCTSIZE, (WPARAM)sizeof(TBBUTTON), 0);
    SendMessageW(ToolbarHandle, TB_SETPADDING, 0, MAKELPARAM(ScaleDpi(4), 0));
    SendMessageW(ToolbarHandle, TB_SETBUTTONSIZE, 0, MAKELPARAM(0, ScaleDpi(24)));

    BuildToolbarButtons();

    return ToolbarHandle;
}

static VOID WINAPI BuildToolbarButtons() {
    if (!g_ToolbarHandle) return;

    INT count = (INT)SendMessageW(g_ToolbarHandle, TB_BUTTONCOUNT, 0, 0);
    for (INT index = count - 1; index >= 0; --index)
        SendMessageW(g_ToolbarHandle, TB_DELETEBUTTON, (WPARAM)index, 0);

    CONST DWORD ButtonStyle = BTNS_AUTOSIZE;

    if (g_AppListMode == AppListMode_Available ||
        g_AppListMode == AppListMode_SelectedForInstall) {
        TBBUTTON TbButtons[] = {
            {g_ToolbarInstallIcon, BUTTON_INSTALL, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_INSTALL)},
            {g_ToolbarRefreshIcon, BUTTON_REFRESH, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_REFRESH)},
            {g_ToolbarSettingsIcon, BUTTON_SETTINGS, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_SETTINGS)},
            // {g_ToolbarSearchIcon, BUTTON_SEARCH, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_SEARCH)}
        };
        SendMessageW(g_ToolbarHandle, TB_ADDBUTTONS, (WPARAM)ARRAYSIZE(TbButtons), (LPARAM)&TbButtons);
        ShowWindow(g_EditCtl, g_AppListMode == AppListMode_Available ? SW_SHOW : SW_HIDE);
    } else if (g_AppListMode == AppListMode_InstalledViaLuna) {
        TBBUTTON TbButtons[] = {
            {g_ToolbarInstallIcon, BUTTON_UNINSTALL, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_UNINSTALL)},
            {g_ToolbarOpenLocationIcon, BUTTON_OPEN_APP, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)L"Open"},
            {g_ToolbarOpenLocationIcon, BUTTON_OPEN_LOCATION, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_OPEN_LOCATION)},
            {g_ToolbarRefreshIcon, BUTTON_UPDATE_APP, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)L"Update"},
            {g_ToolbarRefreshIcon, BUTTON_REFRESH, TBSTATE_ENABLED, ButtonStyle, {0}, 0, (INT_PTR)l10n::Tr(STR_REFRESH)}
        };
        SendMessageW(g_ToolbarHandle, TB_ADDBUTTONS, (WPARAM)ARRAYSIZE(TbButtons), (LPARAM)&TbButtons);
        ShowWindow(g_EditCtl, SW_HIDE);
        SetInstalledToolbarState();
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
    if (g_AppListMode == AppListMode_Available ||
        g_AppListMode == AppListMode_SelectedForInstall)
        SetSelectedToolbarState();
}

static HWND WINAPI AddTreeView(HWND WindowHandle) {
    return CreateWindowExW(
        0,
        WC_TREEVIEW,
        L"",
        WS_VISIBLE | WS_CHILD | WS_BORDER | TVS_HASLINES | TVS_LINESATROOT | TVS_HASBUTTONS,
        0, 0, ScaleDpi(300), ScaleDpi(400),
        WindowHandle, 
        NULL, 
        GetModuleHandle(NULL), 
        NULL
    );
}

static VOID WINAPI ApplyIconList(HWND TreeHandle) {
    CONST DWORD BitmapSize = ScaleDpi(20),
        NumItems = 13;
    CONST INT IconIds[NumItems] = {
        IDI_LOGO, IDI_SELECTED, IDI_INSTALLED, IDI_PROGRAMS,
        IDI_GAMES, IDI_GRAPHICS, IDI_GLOBE, IDI_MEDIA,
        IDI_DOCUMENT, IDI_QUESTIONMARK, IDI_PROGRAMMING,
        IDI_THEMES, IDI_TOOLS
    };

    g_hTreeImageList = ImageList_Create(BitmapSize, BitmapSize, ILC_COLOR32 | ILC_MASK, NumItems, 0);

    for (DWORD i = 0; i < NumItems; i++) {
        INT Index = AddResourceIcon(g_hTreeImageList, GetModuleHandleW(NULL), IconIds[i], BitmapSize);
        if (Index < 0)
            ImageList_AddIcon(g_hTreeImageList,
                              LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IconIds[i])));
    }

    TreeView_SetImageList(TreeHandle, g_hTreeImageList, TVSIL_NORMAL);
}

struct InstalledApp {
    std::wstring name;
    std::wstring version;
    std::wstring publisher;
    std::wstring installLocation;
    std::wstring uninstallString;
    std::wstring quietUninstallString;
    std::wstring modifyPath;
    std::wstring displayIcon;
    std::wstring executablePath;
    bool openLocationOnly;
    bool systemWide;
    int appId;
};

struct InstalledIconMessage {
    int index;
    HBITMAP bitmap;
};

struct AppsLoadedMessage {
    std::vector<AppRow> apps;
    bool fromCache;
    std::wstring query;
    std::wstring platform;
    LONG generation;
    int totalExpected;
};

struct ReadyIcon {
    int appId;
    HBITMAP bitmap;
};

struct IconBatchMessage {
    LONG generation;
    std::vector<ReadyIcon> icons;
};

struct AppVersionMessage {
    int appId;
    std::wstring version;
};

struct CategoriesLoadedMessage {
    std::vector<CategoryRow> categories;
};

static std::vector<AppRow> g_Apps;
static std::map<int, INT> g_AppRowIndex;
static std::map<int, INT> g_AppImageIndex;
static std::map<int, std::wstring> g_AppVersions;
static std::map<std::wstring, std::vector<AppRow>> g_SearchCatalogs;
static std::vector<CategoryRow> g_Categories;
static bool g_CategoriesLoaded = false;
static std::map<int, std::vector<AppRow>> g_CategoryCatalogs;
static std::vector<InstalledApp> g_InstalledApps;
static std::vector<int> g_SelectedAppIds;
static std::map<int, AppRow> g_SelectedAppMetadata;
static std::map<int, INT> g_SelectedImageIndices;

void ClearSessionCatalogs() {
    g_SearchCatalogs.clear();
    g_CategoryCatalogs.clear();
    g_AppDistributionsCache.clear();
    g_CategoriesLoaded = false;
}

static bool IsAppSelected(int appId) {
    return std::find(g_SelectedAppIds.begin(), g_SelectedAppIds.end(), appId) !=
           g_SelectedAppIds.end();
}

static std::wstring CachePath();
void ClearLunaBoxCache();
static void ClearCatalogCache();
static bool ReadFileText(const std::wstring& path, std::wstring& text);
static bool WriteFileText(const std::wstring& path, const std::wstring& text);

static std::wstring GeneralAppsCachePath(const std::wstring& query, const std::wstring& platform) {
    std::wstring cacheKey = (platform.empty() ? std::wstring(L"all") : platform) + L"\n" + query;
    unsigned long hash = 2166136261u;
    for (wchar_t character : cacheKey) {
        hash ^= (unsigned long)character;
        hash *= 16777619u;
    }
    std::wstring appsPath = CachePath();
    size_t slash = appsPath.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    wchar_t filename[64];
    wsprintfW(filename, L"apps_v3_%08lx.json", hash);
    return appsPath.substr(0, slash + 1) + filename;
}

static std::wstring CategoryAppsCachePath(int categoryId, const std::wstring& platform) {
    std::wstring appsPath = CachePath();
    size_t slash = appsPath.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    std::wstring platTag = platform.empty() ? L"all" : platform;
    wchar_t filename[96];
    wsprintfW(filename, L"category_apps_v3_%s_%d.json", platTag.c_str(), categoryId);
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
    return slash == std::wstring::npos ? L"" : appsPath.substr(0, slash + 1) + L"categories_v3.json";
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
        INT width = client.right - client.left;
        INT height = client.bottom - client.top;
        if (width > 0 && height > 0) {
            HDC memDc = CreateCompatibleDC(dc);
            HBITMAP memBitmap = CreateCompatibleBitmap(dc, width, height);
            HGDIOBJ oldMemBitmap = SelectObject(memDc, memBitmap);

            FillRect(memDc, &client, GetSysColorBrush(COLOR_BTNFACE));

            HDC bitmapDc = CreateCompatibleDC(dc);
            HGDIOBJ previous = SelectObject(bitmapDc, g_ScreenshotBitmap);
            BITMAP bitmap;
            GetObjectW(g_ScreenshotBitmap, sizeof(bitmap), &bitmap);
            INT x = (width - bitmap.bmWidth) / 2;
            INT y = (height - bitmap.bmHeight) / 2;
            SetStretchBltMode(memDc, HALFTONE);
            StretchBlt(memDc, x, y, bitmap.bmWidth, bitmap.bmHeight,
                       bitmapDc, 0, 0, bitmap.bmWidth, bitmap.bmHeight, SRCCOPY);
            SelectObject(bitmapDc, previous);
            DeleteDC(bitmapDc);

            BitBlt(dc, 0, 0, width, height, memDc, 0, 0, SRCCOPY);
            SelectObject(memDc, oldMemBitmap);
            DeleteObject(memBitmap);
            DeleteDC(memDc);
        }
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_ERASEBKGND) {
        if (g_ScreenshotBitmap) return 1;
        RECT client;
        GetClientRect(window, &client);
        FillRect(reinterpret_cast<HDC>(wParam), &client, GetSysColorBrush(COLOR_BTNFACE));
        return 1;
    }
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
    const wchar_t* patterns[] = {L"apps_*.json", L"category_apps_*.json", L"categories.json", L"categories_v3.json"};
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

struct PageFetchTask {
    std::wstring baseUrl;
    wchar_t separator;
    int pageSize;
    std::vector<int> offsets;
    std::vector<std::wstring> results;
    volatile LONG nextIndex;
    volatile LONG* generationPtr;
    LONG expectedGeneration;
};

static DWORD WINAPI PageFetchWorkerThread(LPVOID parameter) {
    PageFetchTask* task = static_cast<PageFetchTask*>(parameter);
    for (;;) {
        if (task->generationPtr &&
            InterlockedExchangeAdd(task->generationPtr, 0) != task->expectedGeneration)
            break;
        LONG idx = InterlockedIncrement(&task->nextIndex) - 1;
        if (idx < 0 || (size_t)idx >= task->offsets.size())
            break;
        int offset = task->offsets[(size_t)idx];
        std::wstring url = task->baseUrl + task->separator +
                           L"limit=" + std::to_wstring(task->pageSize) +
                           L"&offset=" + std::to_wstring(offset);
        std::wstring page;
        if (!FetchText(url, page) || page.empty()) {
            if (task->generationPtr &&
                InterlockedExchangeAdd(task->generationPtr, 0) != task->expectedGeneration)
                break;
            page.clear();
            FetchText(url, page);
        }
        if (!page.empty()) {
            task->results[(size_t)idx] = std::move(page);
        }
    }
    return 0;
}

typedef void (*FirstPageCallback)(const std::wstring& page0, int totalCount, void* userData);

static bool FetchAllPages(const std::wstring& baseUrl, std::wstring& response,
                          FirstPageCallback onFirstPage = NULL, void* userData = NULL,
                          volatile LONG* generationPtr = NULL, LONG expectedGeneration = 0) {
    const int pageSize = 100;
    const wchar_t separator = baseUrl.find(L'?') == std::wstring::npos ? L'?' : L'&';
    response.clear();

    std::wstring firstUrl = baseUrl + separator + L"limit=" + std::to_wstring(pageSize) + L"&offset=0";
    std::wstring firstPage;
    if (!FetchText(firstUrl, firstPage) || firstPage.empty())
        return false;

    bool hasNext = PageHasNext(firstPage);
    int totalCount = PageTotalCount(firstPage);
    if (onFirstPage && hasNext) {
        onFirstPage(firstPage, totalCount, userData);
    }

    if (!hasNext) {
        response = std::move(firstPage);
        return true;
    }

    if (generationPtr && InterlockedExchangeAdd(generationPtr, 0) != expectedGeneration)
        return false;

    std::vector<int> offsets = BuildRemainingPageOffsets(totalCount, pageSize);
    if (!offsets.empty()) {
        PageFetchTask task;
        task.baseUrl = baseUrl;
        task.separator = separator;
        task.pageSize = pageSize;
        task.offsets = std::move(offsets);
        task.results.resize(task.offsets.size());
        task.nextIndex = 0;
        task.generationPtr = generationPtr;
        task.expectedGeneration = expectedGeneration;

        const size_t kMaxWorkers = 4;
        size_t workerCount = task.offsets.size() < kMaxWorkers ? task.offsets.size() : kMaxWorkers;
        HANDLE threads[kMaxWorkers] = {};
        DWORD created = 0;
        for (size_t i = 0; i < workerCount; ++i) {
            HANDLE h = CreateThread(NULL, 0, PageFetchWorkerThread, &task, 0, NULL);
            if (h) threads[created++] = h;
        }
        if (created > 0) {
            WaitForMultipleObjects(created, threads, TRUE, INFINITE);
            for (DWORD i = 0; i < created; ++i) CloseHandle(threads[i]);
        } else {
            PageFetchWorkerThread(&task);
        }

        if (generationPtr && InterlockedExchangeAdd(generationPtr, 0) != expectedGeneration)
            return false;

        size_t totalChars = firstPage.size();
        for (const std::wstring& p : task.results) totalChars += p.size();
        response.reserve(totalChars);
        response = std::move(firstPage);
        for (const std::wstring& p : task.results) {
            if (!p.empty()) response += p;
        }
        return true;
    }

    response = std::move(firstPage);
    for (int offset = pageSize;; offset += pageSize) {
        if (generationPtr && InterlockedExchangeAdd(generationPtr, 0) != expectedGeneration)
            return false;
        std::wstring url = baseUrl + separator + L"limit=" + std::to_wstring(pageSize) +
                           L"&offset=" + std::to_wstring(offset);
        std::wstring page;
        if (!FetchText(url, page) || page.empty()) break;
        response += page;
        if (!PageHasNext(page)) break;
    }
    return true;
}

struct PartialLoadCallbackData {
    HWND window;
    WPARAM categoryWParam;
    std::wstring query;
    std::wstring platform;
    LONG generation;
};

static void OnFirstAppsPageLoaded(const std::wstring& page0, int totalCount, void* userData) {
    PartialLoadCallbackData* cb = static_cast<PartialLoadCallbackData*>(userData);
    if (!cb || InterlockedExchangeAdd(&g_CatalogGeneration, 0) != cb->generation)
        return;
    std::vector<AppRow> partialApps = ParseApps(page0);
    if (partialApps.empty()) return;
    for (AppRow& app : partialApps) app.iconPath = IconPath(app.id);
    AppsLoadedMessage* msg = new AppsLoadedMessage{
        std::move(partialApps), false, cb->query, cb->platform, cb->generation, totalCount};
    if (!PostMessageW(cb->window, WM_APPS_PARTIAL, cb->categoryWParam, reinterpret_cast<LPARAM>(msg)))
        delete msg;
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
        } else if (FetchAllPages(std::wstring(API_URL) + L"/v3/categories/", response) &&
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
    InterlockedIncrement(&g_CategoriesLoadCount);
    UpdateStatusProgress();
    CategoriesLoadContext* context = new CategoriesLoadContext{window, forceRefresh};
    HANDLE thread = CreateThread(NULL, 0, CategoriesLoadThread, context, 0, NULL);
    if (thread) CloseHandle(thread);
    else {
        delete context;
        InterlockedDecrement(&g_CategoriesLoadCount);
        UpdateStatusProgress();
    }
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
    PostMessageW(context->window, WM_BACKGROUND_IDLE, 0, 0);
    return 0;
}

static void StartCategoryIconLoader(HWND window, const std::vector<CategoryRow>& categories) {
    if (InterlockedExchange(&g_CategoryIconLoaderRunning, 1)) return;
    CategoryIconLoadContext* context = new CategoryIconLoadContext{window, categories};
    HANDLE thread = CreateThread(NULL, 0, CategoryIconLoaderThread, context, 0, NULL);
    if (thread) {
        CloseHandle(thread);
        UpdateStatusProgress();
    } else {
        delete context;
        InterlockedExchange(&g_CategoryIconLoaderRunning, 0);
    }
}

struct CategoryAppsLoadContext {
    HWND window;
    int categoryId;
    std::wstring platform;
    bool forceRefresh;
    LONG generation;
};

static bool FetchAllCategoryPages(int categoryId, const std::wstring& platform, std::wstring& response,
                                  PartialLoadCallbackData* cbData = NULL) {
    std::wstring baseUrl = std::wstring(API_URL) + L"/v3/categories/" +
                           std::to_wstring(categoryId) + L"/apps/";
    if (!platform.empty())
        baseUrl += L"?platform=" + platform;
    return FetchAllPages(baseUrl, response,
                         cbData ? OnFirstAppsPageLoaded : NULL, cbData,
                         &g_CatalogGeneration, cbData ? cbData->generation : 0);
}

static DWORD WINAPI CategoryAppsLoadThread(LPVOID parameter) {
    std::unique_ptr<CategoryAppsLoadContext> context(static_cast<CategoryAppsLoadContext*>(parameter));
    std::vector<AppRow> apps;
    std::wstring response;
    bool fromCache = false;
    std::wstring cachePath = DataDiskEnabled() ? CategoryAppsCachePath(context->categoryId, context->platform) : L"";
    PartialLoadCallbackData cbData{
        context->window, (WPARAM)context->categoryId, L"", context->platform, context->generation};
    if (DataDiskEnabled() && !context->forceRefresh &&
        CacheFileValid(cachePath, DataTtlSeconds()) &&
        ReadFileText(cachePath, response) && !response.empty()) {
        fromCache = true;
    } else if (FetchAllCategoryPages(context->categoryId, context->platform, response, &cbData) && !response.empty()) {
        if (DataDiskEnabled()) WriteFileText(cachePath, response);
    } else if (DataDiskEnabled() && !context->forceRefresh) {
        fromCache = ReadFileText(cachePath, response) && !response.empty();
    }
    if (!response.empty() &&
        InterlockedExchangeAdd(&g_CatalogGeneration, 0) == context->generation) {
        apps = ParseApps(response);
        for (AppRow& app : apps) app.iconPath = IconPath(app.id);
    }
    int totalCount = (int)apps.size();
    PostMessageW(context->window, WM_APPS_LOADED, (WPARAM)context->categoryId,
                 reinterpret_cast<LPARAM>(new AppsLoadedMessage{
                     std::move(apps), fromCache, L"", context->platform, context->generation, totalCount}));
    return 0;
}

static void StartCategoryAppsLoad(HWND window, int categoryId, bool forceRefresh = false) {
    LONG generation = InterlockedIncrement(&g_CatalogGeneration);
    InterlockedIncrement(&g_CategoryAppsLoadCount);
    UpdateStatusProgress();
    SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_LOADING_CATEGORY_APPS));
    std::wstring platform = ActivePlatformCode();
    if (DataSessionEnabled() && !forceRefresh) {
        std::map<int, std::vector<AppRow>>::const_iterator cached = g_CategoryCatalogs.find(categoryId);
        if (cached != g_CategoryCatalogs.end()) {
            int total = (int)cached->second.size();
            PostMessageW(window, WM_APPS_LOADED, (WPARAM)categoryId,
                         reinterpret_cast<LPARAM>(new AppsLoadedMessage{
                             cached->second, true, L"", platform, generation, total}));
            return;
        }
    }
    CategoryAppsLoadContext* context = new CategoryAppsLoadContext{
        window, categoryId, platform, forceRefresh, generation};
    HANDLE thread = CreateThread(NULL, 0, CategoryAppsLoadThread, context, 0, NULL);
    if (thread) CloseHandle(thread);
    else {
        delete context;
        InterlockedDecrement(&g_CategoryAppsLoadCount);
        UpdateStatusProgress();
    }
}

struct LoadAppsContext {
    HWND window;
    std::wstring query;
    std::wstring platform;
    bool forceRefresh;
    LONG generation;
};

static bool FetchAllSearchPages(const std::wstring& escapedQuery, const std::wstring& platform,
                                std::wstring& response, PartialLoadCallbackData* cbData = NULL) {
    std::wstring baseUrl = std::wstring(API_URL) + L"/v3/apps/";
    bool hasQuery = false;
    if (!escapedQuery.empty() && escapedQuery != L"*" && escapedQuery != L"%2A" &&
        escapedQuery != L"%2a") {
        baseUrl += L"?q=" + escapedQuery;
        hasQuery = true;
    }
    if (!platform.empty()) {
        baseUrl += hasQuery ? L"&platform=" : L"?platform=";
        baseUrl += platform;
    }
    return FetchAllPages(baseUrl, response,
                         cbData ? OnFirstAppsPageLoaded : NULL, cbData,
                         &g_CatalogGeneration, cbData ? cbData->generation : 0);
}

static DWORD WINAPI LoadAppsThread(LPVOID parameter) {
    std::unique_ptr<LoadAppsContext> context(static_cast<LoadAppsContext*>(parameter));
    std::wstring escapedQuery;
    if (!context->query.empty() && context->query != L"*") {
        wchar_t escaped[1024] = L"";
        DWORD escapedSize = ARRAYSIZE(escaped);
        if (SUCCEEDED(UrlEscapeW(context->query.c_str(), escaped, &escapedSize, 0)))
            escapedQuery = escaped;
    }
    std::wstring response;
    bool fromCache = false;
    std::wstring cachePath = DataDiskEnabled() ? GeneralAppsCachePath(context->query, context->platform) : L"";
    PartialLoadCallbackData cbData{
        context->window, 0, context->query, context->platform, context->generation};
    if (DataDiskEnabled() && !context->forceRefresh &&
        CacheFileValid(cachePath, DataTtlSeconds()) && ReadFileText(cachePath, response)) {
        fromCache = true;
    } else if (FetchAllSearchPages(escapedQuery, context->platform, response, &cbData)) {
        if (DataDiskEnabled()) WriteFileText(cachePath, response);
    } else if (DataDiskEnabled() && !context->forceRefresh) {
        fromCache = ReadFileText(cachePath, response);
    }
    std::vector<AppRow> apps;
    if (!response.empty() &&
        InterlockedExchangeAdd(&g_CatalogGeneration, 0) == context->generation) {
        apps = ParseApps(response);
        for (AppRow& app : apps) app.iconPath = IconPath(app.id);
    }
    int totalCount = (int)apps.size();
    PostMessageW(context->window, WM_APPS_LOADED, 0,
                 reinterpret_cast<LPARAM>(new AppsLoadedMessage{
                     std::move(apps), fromCache, context->query, context->platform,
                     context->generation, totalCount}));
    return 0;
}

struct IconLoadContext {
    HWND window;
    LONG generation;
    std::vector<AppRow> apps;
    std::vector<bool> completed;
};

static HBITMAP LoadScaledBitmap(const std::wstring& path, UINT width, UINT height);

static void FlushIconBatch(HWND window, LONG generation, std::vector<ReadyIcon>& batch) {
    if (batch.empty()) return;
    IconBatchMessage* msg = new IconBatchMessage{generation, std::move(batch)};
    batch.clear();
    if (!PostMessageW(window, WM_ICONS_BATCH, 0, reinterpret_cast<LPARAM>(msg))) {
        for (ReadyIcon& item : msg->icons) {
            if (item.bitmap) DeleteObject(item.bitmap);
        }
        delete msg;
    }
}

static void DiscardIconBatch(std::vector<ReadyIcon>& batch) {
    for (ReadyIcon& item : batch) {
        if (item.bitmap) DeleteObject(item.bitmap);
    }
    batch.clear();
}

static HBITMAP PrepareAppIconBitmap(const AppRow& app, bool allowNetwork) {
    if (app.iconPath.empty()) return NULL;
    bool present = GetFileAttributesW(app.iconPath.c_str()) != INVALID_FILE_ATTRIBUTES;
    bool fresh = MediaDiskEnabled() && present && CacheFileValid(app.iconPath, MediaTtlSeconds());
    if (!present || !fresh) {
        if (!allowNetwork) return NULL;
        if (present) DeleteFileW(app.iconPath.c_str());
        if (!DownloadAsset(app.iconUrl, app.iconPath)) return NULL;
    }
    UINT iconSize = (UINT)ScaleDpi(32);
    HBITMAP bmp = LoadScaledBitmap(app.iconPath, iconSize, iconSize);
    if (!bmp && allowNetwork) {
        DeleteFileW(app.iconPath.c_str());
        if (DownloadAsset(app.iconUrl, app.iconPath))
            bmp = LoadScaledBitmap(app.iconPath, iconSize, iconSize);
    }
    return bmp;
}

static DWORD WINAPI IconLoaderThread(LPVOID parameter) {
    std::unique_ptr<IconLoadContext> context(static_cast<IconLoadContext*>(parameter));
    std::vector<ReadyIcon> batch;
    batch.reserve(16);
    DWORD lastFlush = GetTickCount();

    auto isCancelled = [&]() -> bool {
        return InterlockedExchangeAdd(&g_IconLoaderGeneration, 0) != context->generation;
    };

    auto processPriority = [&]() {
        LONG priorityId = InterlockedExchangeAdd(&g_PriorityIconAppId, 0);
        if (!priorityId) return;
        for (size_t i = 0; i < context->apps.size(); ++i) {
            if (!context->completed[i] && context->apps[i].id == priorityId) {
                HBITMAP bmp = PrepareAppIconBitmap(context->apps[i], true);
                context->completed[i] = true;
                if (bmp) {
                    batch.push_back(ReadyIcon{context->apps[i].id, bmp});
                    FlushIconBatch(context->window, context->generation, batch);
                    lastFlush = GetTickCount();
                }
                InterlockedCompareExchange(&g_PriorityIconAppId, 0, priorityId);
                return;
            }
        }
    };

    // Pass 1: decode icons already cached on disk (no network blocking)
    for (size_t i = 0; i < context->apps.size(); ++i) {
        if (isCancelled()) {
            DiscardIconBatch(batch);
            InterlockedDecrement(&g_IconLoaderActiveThreads);
            PostMessageW(context->window, WM_BACKGROUND_IDLE, 0, 0);
            return 0;
        }
        processPriority();
        if (context->completed[i]) continue;
        HBITMAP bmp = PrepareAppIconBitmap(context->apps[i], false);
        if (bmp) {
            context->completed[i] = true;
            batch.push_back(ReadyIcon{context->apps[i].id, bmp});
            DWORD now = GetTickCount();
            if (batch.size() >= 16 || (now - lastFlush) >= 80) {
                FlushIconBatch(context->window, context->generation, batch);
                lastFlush = now;
            }
        }
    }
    FlushIconBatch(context->window, context->generation, batch);
    lastFlush = GetTickCount();

    // Pass 2: download & decode remaining icons
    for (size_t i = 0; i < context->apps.size(); ++i) {
        if (isCancelled()) {
            DiscardIconBatch(batch);
            InterlockedDecrement(&g_IconLoaderActiveThreads);
            PostMessageW(context->window, WM_BACKGROUND_IDLE, 0, 0);
            return 0;
        }
        processPriority();
        if (context->completed[i]) continue;
        HBITMAP bmp = PrepareAppIconBitmap(context->apps[i], true);
        context->completed[i] = true;
        if (bmp) {
            batch.push_back(ReadyIcon{context->apps[i].id, bmp});
            DWORD now = GetTickCount();
            if (batch.size() >= 8 || (now - lastFlush) >= 120) {
                FlushIconBatch(context->window, context->generation, batch);
                lastFlush = now;
            }
        }
    }
    FlushIconBatch(context->window, context->generation, batch);

    InterlockedDecrement(&g_IconLoaderActiveThreads);
    PostMessageW(context->window, WM_BACKGROUND_IDLE, 0, 0);
    return 0;
}

static void StartIconLoader(HWND window) {
    LONG generation = InterlockedIncrement(&g_IconLoaderGeneration);
    if (g_Apps.empty()) {
        UpdateStatusProgress();
        return;
    }
    std::vector<bool> completed(g_Apps.size(), false);
    bool anyPending = false;
    for (size_t i = 0; i < g_Apps.size(); ++i) {
        if (g_AppImageIndex.find(g_Apps[i].id) != g_AppImageIndex.end()) {
            completed[i] = true;
        } else {
            anyPending = true;
        }
    }
    if (!anyPending) {
        UpdateStatusProgress();
        return;
    }
    IconLoadContext* context = new IconLoadContext{window, generation, g_Apps, std::move(completed)};
    InterlockedIncrement(&g_IconLoaderActiveThreads);
    HANDLE thread = CreateThread(NULL, 0, IconLoaderThread, context, 0, NULL);
    if (thread) {
        CloseHandle(thread);
        UpdateStatusProgress();
    } else {
        delete context;
        InterlockedDecrement(&g_IconLoaderActiveThreads);
        UpdateStatusProgress();
    }
}

static HBITMAP ScaleBitmapToSize(Bitmap* Source, UINT Width, UINT Height, Color Background) {
    if (!Source || Source->GetLastStatus() != Ok || !Width || !Height ||
        Source->GetWidth() == 0 || Source->GetHeight() == 0)
        return NULL;

    UINT SourceWidth = (UINT)Source->GetWidth();
    UINT SourceHeight = (UINT)Source->GetHeight();
    HBITMAP Result = NULL;

    if (SourceWidth == Width && SourceHeight == Height) {
        if (Source->GetHBITMAP(Background, &Result) == Ok) return Result;
        return NULL;
    }

    bool smallIcon = (Width <= 64 && Height <= 64);
    UINT chainFactor = smallIcon ? 4 : 2;
    InterpolationMode interpMode = smallIcon
        ? InterpolationModeHighQualityBilinear
        : InterpolationModeHighQualityBicubic;
    CompositingQuality compQuality = smallIcon
        ? CompositingQualityHighSpeed
        : CompositingQualityHighQuality;

    std::unique_ptr<Bitmap> Chain;
    Bitmap* Current = Source;
    UINT CurrentWidth = SourceWidth;
    UINT CurrentHeight = SourceHeight;
    while (CurrentWidth > Width * chainFactor && CurrentHeight > Height * chainFactor) {
        UINT NextWidth = CurrentWidth / 2;
        UINT NextHeight = CurrentHeight / 2;
        if (NextWidth < Width) NextWidth = Width;
        if (NextHeight < Height) NextHeight = Height;

        std::unique_ptr<Bitmap> Step = std::make_unique<Bitmap>(
            NextWidth, NextHeight, PixelFormat32bppARGB);
        if (Step->GetLastStatus() != Ok) break;

        Graphics StepGraphics(Step.get());
        StepGraphics.SetInterpolationMode(interpMode);
        StepGraphics.SetPixelOffsetMode(PixelOffsetModeHalf);
        StepGraphics.SetCompositingQuality(compQuality);
        StepGraphics.DrawImage(Current, 0, 0, (INT)NextWidth, (INT)NextHeight);

        Current = Step.get();
        CurrentWidth = NextWidth;
        CurrentHeight = NextHeight;
        Chain = std::move(Step);
    }

    Bitmap Scaled(Width, Height, PixelFormat32bppARGB);
    if (Scaled.GetLastStatus() != Ok) return NULL;

    Graphics Graphics2(&Scaled);
    Graphics2.SetInterpolationMode(interpMode);
    Graphics2.SetPixelOffsetMode(PixelOffsetModeHalf);
    Graphics2.SetCompositingQuality(compQuality);
    Graphics2.DrawImage(Current, 0, 0, (INT)Width, (INT)Height);

    if (Scaled.GetLastStatus() != Ok ||
        Scaled.GetHBITMAP(Background, &Result) != Ok)
        return NULL;
    return Result;
}

static HBITMAP LoadScaledBitmap(const std::wstring& path, UINT width, UINT height) {
    if (path.empty()) return NULL;
    Bitmap source(path.c_str());
    if (source.GetLastStatus() != Ok || source.GetWidth() == 0 || source.GetHeight() == 0)
        return NULL;
    return ScaleBitmapToSize(&source, width, height, Color(255, 255, 255, 0));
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
    HBITMAP icon = LoadScaledBitmap(category.iconPath, ScaleDpi(20), ScaleDpi(20));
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

static void SetListViewItemCheckState(HWND ListView, INT Index, bool Checked) {
    ListView_SetCheckState(ListView, Index, Checked);
    RECT Bounds;
    if (ListView_GetItemRect(ListView, Index, &Bounds, LVIR_BOUNDS))
        InvalidateRect(ListView, &Bounds, FALSE);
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
    std::wstring DescriptionText = ClampDescription(MarkdownToPlainText(app.description, true), 512);
    ListView_SetItemText(ListView, Index, 2, const_cast<PWSTR>(DescriptionText.c_str()));
    if ((g_AppListMode == AppListMode_Available || g_AppListMode == AppListMode_SelectedForInstall) &&
        IsAppSelected(app.id))
        ListView_SetCheckState(ListView, Index, TRUE);
}

static std::wstring SelectedAppRegistryKey(int appId) {
    WCHAR name[64];
    wsprintfW(name, L"Software\\LunaBox\\SelectedApps\\App-%d", appId);
    return name;
}

static void WriteRegistryString(HKEY key, const wchar_t* name, const std::wstring& value) {
    RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                   (DWORD)((value.size() + 1) * sizeof(wchar_t)));
}

static void SaveSelectedAppIds() {
    HKEY key = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LunaBox\\SelectedApps", 0, NULL,
                        0, KEY_WRITE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;
    std::vector<wchar_t> ids;
    for (int appId : g_SelectedAppIds) {
        WCHAR id[32];
        wsprintfW(id, L"%d", appId);
        ids.insert(ids.end(), id, id + wcslen(id));
        ids.push_back(L'\0');
    }
    ids.push_back(L'\0');
    if (g_SelectedAppIds.empty()) ids.push_back(L'\0');
    RegSetValueExW(key, L"Ids", 0, REG_MULTI_SZ, reinterpret_cast<const BYTE*>(ids.data()),
                   (DWORD)(ids.size() * sizeof(wchar_t)));
    RegCloseKey(key);
}

static void SaveSelectedAppMetadata(const AppRow& app) {
    HKEY key = NULL;
    std::wstring subKey = SelectedAppRegistryKey(app.id);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, NULL, 0,
                        KEY_WRITE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;
    WriteRegistryString(key, L"Name", app.name);
    WriteRegistryString(key, L"Version", app.version);
    WriteRegistryString(key, L"Description", app.description);
    WriteRegistryString(key, L"IconUrl", app.iconUrl);
    std::map<int, int>::const_iterator distIt = g_SelectedDistributionIds.find(app.id);
    if (distIt != g_SelectedDistributionIds.end() && distIt->second > 0) {
        DWORD distId = static_cast<DWORD>(distIt->second);
        RegSetValueExW(key, L"DistributionId", 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&distId), sizeof(distId));
    }
    RegCloseKey(key);
}

static void LoadSelectedAppIds() {
    HKEY key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\LunaBox\\SelectedApps", 0,
                      KEY_READ, &key) != ERROR_SUCCESS)
        return;
    DWORD size = 0;
    DWORD type = 0;
    if (RegQueryValueExW(key, L"Ids", NULL, &type, NULL, &size) == ERROR_SUCCESS &&
        type == REG_MULTI_SZ && size >= 2 * sizeof(wchar_t)) {
        std::vector<wchar_t> ids(size / sizeof(wchar_t) + 1, L'\0');
        if (RegQueryValueExW(key, L"Ids", NULL, &type, reinterpret_cast<BYTE*>(ids.data()),
                             &size) == ERROR_SUCCESS) {
            const wchar_t* id = ids.data();
            while (*id) {
                int appId = _wtoi(id);
                if (appId > 0 && !IsAppSelected(appId)) {
                    g_SelectedAppIds.push_back(appId);
                    AppRow app = {};
                    app.id = appId;
                    std::wstring metadataKey = SelectedAppRegistryKey(appId);
                    HKEY metadata = NULL;
                    if (RegOpenKeyExW(HKEY_CURRENT_USER, metadataKey.c_str(), 0,
                                      KEY_READ, &metadata) == ERROR_SUCCESS) {
                        app.name = ReadRegString(metadata, L"Name");
                        app.version = ReadRegString(metadata, L"Version");
                        app.description = ReadRegString(metadata, L"Description");
                        app.iconUrl = ReadRegString(metadata, L"IconUrl");
                        DWORD distId = 0;
                        DWORD distSize = sizeof(distId);
                        DWORD distType = 0;
                        if (RegQueryValueExW(metadata, L"DistributionId", NULL, &distType,
                                             reinterpret_cast<BYTE*>(&distId), &distSize) == ERROR_SUCCESS &&
                            distType == REG_DWORD && distId > 0) {
                            g_SelectedDistributionIds[appId] = static_cast<int>(distId);
                        }
                        RegCloseKey(metadata);
                    }
                    app.iconPath = IconPath(appId);
                    if (app.name.empty()) {
                        WCHAR fallback[32];
                        wsprintfW(fallback, L"App %d", appId);
                        app.name = fallback;
                    }
                    g_SelectedAppMetadata[appId] = app;
                }
                id += wcslen(id) + 1;
            }
        }
    }
    RegCloseKey(key);
}

static void UpdateAppSelection(int appId, bool selected, const AppRow* app) {
    if (appId <= 0) return;
    std::vector<int>::iterator it = std::find(g_SelectedAppIds.begin(), g_SelectedAppIds.end(), appId);
    if (selected && it == g_SelectedAppIds.end()) g_SelectedAppIds.push_back(appId);
    if (!selected && it != g_SelectedAppIds.end()) g_SelectedAppIds.erase(it);
    if (selected && app) {
        AppRow copy = *app;
        std::map<int, std::wstring>::const_iterator vit = g_AppVersions.find(appId);
        if (vit != g_AppVersions.end() && !vit->second.empty())
            copy.version = vit->second;
        g_SelectedAppMetadata[appId] = copy;
        SaveSelectedAppMetadata(copy);
    } else if (!selected) {
        g_SelectedAppMetadata.erase(appId);
        std::wstring key = SelectedAppRegistryKey(appId);
        RegDeleteKeyW(HKEY_CURRENT_USER, key.c_str());
    }
    SaveSelectedAppIds();
    SetSelectedToolbarState();
}

static INT SelectedAppImageIndex(int appId, const AppRow* app) {
    std::map<int, INT>::const_iterator cached = g_SelectedImageIndices.find(appId);
    if (cached != g_SelectedImageIndices.end()) return cached->second;
    INT imageIndex = 0;
    std::wstring iconPath = (app && !app->iconPath.empty()) ? app->iconPath : IconPath(appId);
    HBITMAP icon = LoadScaledBitmap(iconPath, ScaleDpi(32), ScaleDpi(32));
    if (icon) {
        INT added = ImageList_Add(g_hAppImageList, icon, NULL);
        DeleteObject(icon);
        if (added >= 0) imageIndex = added;
    }
    g_SelectedImageIndices[appId] = imageIndex;
    return imageIndex;
}

static void PopulateSelectedList() {
    if (!g_ListViewHandle || !g_hAppImageList ||
        g_AppListMode != AppListMode_SelectedForInstall) return;
    SendMessageW(g_ListViewHandle, WM_SETREDRAW, FALSE, 0);
    g_SyncingChecks = true;
    ListView_DeleteAllItems(g_ListViewHandle);
    ListView_SetItemCount(g_ListViewHandle, (INT)g_SelectedAppIds.size());
    g_AppRowIndex.clear();
    for (INT index = 0; index < (INT)g_SelectedAppIds.size(); ++index) {
        int appId = g_SelectedAppIds[index];
        g_AppRowIndex[appId] = index;
        std::map<int, AppRow>::const_iterator app = g_SelectedAppMetadata.find(appId);
        if (app != g_SelectedAppMetadata.end()) {
            AddListViewRow(g_ListViewHandle, index, app->second,
                           SelectedAppImageIndex(appId, &app->second));
        } else {
            AppRow fallback = {};
            fallback.id = appId;
            fallback.iconPath = IconPath(appId);
            WCHAR name[32];
            wsprintfW(name, L"App %d", appId);
            fallback.name = name;
            AddListViewRow(g_ListViewHandle, index, fallback,
                           SelectedAppImageIndex(appId, &fallback));
        }
    }
    g_SyncingChecks = false;
    SendMessageW(g_ListViewHandle, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_ListViewHandle, NULL, FALSE);
    SetSelectedToolbarState();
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

static std::vector<InstalledApp> EnumerateLunaPrograms(HKEY root, bool systemWide) {
    std::vector<InstalledApp> apps;
    HKEY programs = NULL;
    if (RegOpenKeyExW(root, L"Software\\LunaStore\\Programs", 0, KEY_READ,
                      &programs) != ERROR_SUCCESS)
        return apps;
    WCHAR name[MAX_PATH] = L"";
    for (DWORD index = 0; ; ++index) {
        DWORD nameSize = ARRAYSIZE(name);
        LONG result = RegEnumKeyExW(programs, index, name, &nameSize, NULL, NULL, NULL, NULL);
        if (result == ERROR_NO_MORE_ITEMS) break;
        if (result != ERROR_SUCCESS) continue;
        HKEY appKey = NULL;
        if (RegOpenKeyExW(programs, name, 0, KEY_READ, &appKey) != ERROR_SUCCESS) continue;
        std::wstring displayName = ReadRegString(appKey, L"DisplayName");
        std::wstring version = ReadRegString(appKey, L"DisplayVersion");
        std::wstring installLocation = ReadRegString(appKey, L"InstallLocation");
        std::wstring executable = ReadRegString(appKey, L"ExecutablePath");
        std::wstring icon = ReadRegString(appKey, L"DisplayIcon");
        bool openLocationOnly = RegDwordIs(appKey, L"OpenLocationOnly", 1);
        RegCloseKey(appKey);
        if (displayName.empty()) continue;
        if (icon.empty()) icon = executable;
        apps.push_back(InstalledApp{displayName, version, L"LunaStore", installLocation,
                                    L"", L"", L"", icon, executable,
                                    openLocationOnly, systemWide});
    }
    RegCloseKey(programs);
    return apps;
}

static std::vector<InstalledApp> EnumerateLunaPrograms() {
    std::vector<InstalledApp> apps = EnumerateLunaPrograms(HKEY_LOCAL_MACHINE, true);
    std::vector<InstalledApp> userApps = EnumerateLunaPrograms(HKEY_CURRENT_USER, false);
    apps.insert(apps.end(), userApps.begin(), userApps.end());
    return apps;
}

struct InstalledLoadContext {
    HWND window;
    bool lunaStore;
};

static DWORD WINAPI InstalledAppsLoadThread(LPVOID parameter) {
    std::unique_ptr<InstalledLoadContext> context(static_cast<InstalledLoadContext*>(parameter));
    std::vector<InstalledApp> apps = context->lunaStore ? EnumerateLunaPrograms()
                                                        : EnumerateRegisteredApps();
    PostMessageW(context->window, WM_INSTALLED_APPS_LOADED, context->lunaStore ? 1 : 0,
                 reinterpret_cast<LPARAM>(new std::vector<InstalledApp>(std::move(apps))));
    return 0;
}

static void StartInstalledAppsLoad(HWND window, bool lunaStore = false) {
    if (InterlockedExchange(&g_InstalledLoadInProgress, 1)) return;
    SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_LOADING_REGISTERED));
    InstalledLoadContext* context = new InstalledLoadContext{window, lunaStore};
    HANDLE thread = CreateThread(NULL, 0, InstalledAppsLoadThread, context, 0, NULL);
    if (thread) {
        CloseHandle(thread);
        UpdateStatusProgress();
    } else {
        delete context;
        InterlockedExchange(&g_InstalledLoadInProgress, 0);
    }
}

static VOID WINAPI AddInstalledRow(HWND ListView, INT Index, const InstalledApp& app, INT ImageIndex) {
    LVITEMW Item;
    ZeroMemory(&Item, sizeof(Item));
    Item.mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE;
    Item.iItem = Index;
    Item.iSubItem = 0;
    std::wstring displayName = app.name;
    if (app.systemWide) displayName += L" (SystemWide)";
    Item.pszText = const_cast<PWSTR>(displayName.c_str());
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
    return ScaleBitmapToSize(&source, width, height, Color(255, 224, 224, 224));
}

struct InstalledIconLoadContext {
    HWND window;
    std::vector<InstalledApp> apps;
};

static DWORD WINAPI InstalledIconLoaderThread(LPVOID parameter) {
    std::unique_ptr<InstalledIconLoadContext> context(static_cast<InstalledIconLoadContext*>(parameter));
    for (INT index = 0; index < (INT)context->apps.size(); ++index) {
        HBITMAP bitmap = InstalledAppIconBitmap(context->apps[index], ScaleDpi(32), ScaleDpi(32));
        if (!bitmap) continue;
        PostMessageW(context->window, WM_INSTALLED_ICON_LOADED, 0,
                     reinterpret_cast<LPARAM>(new InstalledIconMessage{index, bitmap}));
    }
    InterlockedExchange(&g_InstalledIconLoaderRunning, 0);
    PostMessageW(context->window, WM_BACKGROUND_IDLE, 0, 0);
    return 0;
}

static void StartInstalledIconLoader(HWND window) {
    if (InterlockedExchange(&g_InstalledIconLoaderRunning, 1)) return;
    if (g_InstalledApps.empty()) {
        InterlockedExchange(&g_InstalledIconLoaderRunning, 0);
        return;
    }
    InstalledIconLoadContext* context = new InstalledIconLoadContext{window, g_InstalledApps};
    HANDLE thread = CreateThread(NULL, 0, InstalledIconLoaderThread, context, 0, NULL);
    if (thread) {
        CloseHandle(thread);
        UpdateStatusProgress();
    } else {
        delete context;
        InterlockedExchange(&g_InstalledIconLoaderRunning, 0);
    }
}

static const InstalledApp* SelectedInstalledApp() {
        if ((g_AppListMode != AppListMode_InstalledInSystem &&
            g_AppListMode != AppListMode_InstalledViaLuna) || !g_ListViewHandle) return NULL;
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

static void UpdateSelectedCountStatus() {
    if (!g_StatusHandle) return;
    WCHAR text[128];
    wsprintfW(text, L"%s %d", l10n::Tr(STR_APPS_SELECTED), (INT)g_SelectedAppIds.size());
    SendMessageW(g_StatusHandle, SB_SETTEXTW, 1, (LPARAM)text);
}

static VOID WINAPI SetSelectedToolbarState() {
    UpdateSelectedCountStatus();
    if (!g_ToolbarHandle || (g_AppListMode != AppListMode_Available &&
                             g_AppListMode != AppListMode_SelectedForInstall))
        return;
    BOOL enabled = !g_SelectedAppIds.empty() && !InterlockedExchangeAdd(&g_InstallInProgress, 0);
    SendMessageW(g_ToolbarHandle, TB_SETSTATE, BUTTON_INSTALL, enabled ? TBSTATE_ENABLED : 0);
}

static VOID WINAPI SetInstalledToolbarState() {
    if (!g_ToolbarHandle || (g_AppListMode != AppListMode_InstalledInSystem &&
                             g_AppListMode != AppListMode_InstalledViaLuna)) return;
    const InstalledApp* app = SelectedInstalledApp();
    BOOL lunaBoxMode = g_AppListMode == AppListMode_InstalledViaLuna;
    BOOL uninstallOk = lunaBoxMode ? (app && app->appId > 0)
                                   : (app && (!app->uninstallString.empty() || !app->quietUninstallString.empty()));
    BOOL modifyOk = app && !app->modifyPath.empty();
    BOOL locationOk = lunaBoxMode ? (app != NULL) : (app && !app->installLocation.empty());
    SendMessageW(g_ToolbarHandle, TB_SETSTATE, BUTTON_UNINSTALL, uninstallOk ? TBSTATE_ENABLED : 0);
    if (!lunaBoxMode)
        SendMessageW(g_ToolbarHandle, TB_SETSTATE, BUTTON_MODIFY, modifyOk ? TBSTATE_ENABLED : 0);
    SendMessageW(g_ToolbarHandle, TB_SETSTATE, BUTTON_OPEN_LOCATION, locationOk ? TBSTATE_ENABLED : 0);
    if (lunaBoxMode) {
        BOOL openOk = app && !app->openLocationOnly && !app->executablePath.empty() &&
                      GetFileAttributesW(app->executablePath.c_str()) != INVALID_FILE_ATTRIBUTES;
        SendMessageW(g_ToolbarHandle, TB_SETSTATE, BUTTON_OPEN_APP, openOk ? TBSTATE_ENABLED : 0);
        SendMessageW(g_ToolbarHandle, TB_SETSTATE, BUTTON_UPDATE_APP,
                     app && app->appId > 0 && !InterlockedExchangeAdd(&g_InstallInProgress, 0)
                         ? TBSTATE_ENABLED : 0);
    }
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
    InterlockedIncrement(&g_IconLoaderGeneration);
    g_AppImageIndex.clear();
    g_PartialAppsGeneration = 0;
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
    InterlockedIncrement(&g_IconLoaderGeneration);
    g_AppImageIndex.clear();
    g_PartialAppsGeneration = 0;
    g_AppListMode = AppListMode_InstalledViaLuna;
    g_DetailsVisible = FALSE;
    g_DetailsExpanded = FALSE;
    ShowWindow(g_DetailsHandle, SW_HIDE);
    BuildToolbarButtons();
    ApplyInstalledColumns();
    ListView_DeleteAllItems(g_ListViewHandle);
    ImageList_RemoveAll(g_hAppImageList);
    ImageList_AddIcon(g_hAppImageList,
                      LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
    StartInstalledAppsLoad(g_WindowHandle, true);
    Reposition(g_WindowHandle);
}

static VOID WINAPI EnterSelectedForInstallPlaceholder() {
    if (g_AppListMode != AppListMode_Available) LeaveInstalledView();
    InterlockedIncrement(&g_IconLoaderGeneration);
    g_AppImageIndex.clear();
    g_PartialAppsGeneration = 0;
    g_AppListMode = AppListMode_SelectedForInstall;
    g_DetailsVisible = FALSE;
    g_DetailsExpanded = FALSE;
    ShowWindow(g_DetailsHandle, SW_HIDE);
    BuildToolbarButtons();
    ApplyAppColumns();
    ListView_DeleteAllItems(g_ListViewHandle);
    ImageList_RemoveAll(g_hAppImageList);
    ImageList_AddIcon(g_hAppImageList,
                      LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
    g_SelectedImageIndices.clear();
    PopulateSelectedList();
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

static bool CreateDirectories(const std::wstring& path) {
    if (path.empty()) return false;
    std::wstring current = path;
    for (size_t index = 3; index < current.size(); ++index) {
        if (current[index] != L'\\' && current[index] != L'/') continue;
        std::wstring parent = current.substr(0, index);
        if (!parent.empty() && GetFileAttributesW(parent.c_str()) == INVALID_FILE_ATTRIBUTES &&
            !CreateDirectoryW(parent.c_str(), NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            return false;
    }
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES ||
           CreateDirectoryW(path.c_str(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

static std::wstring ProgramDirectory(int appId, bool systemWide) {
    wchar_t base[MAX_PATH] = L"";
    int folder = systemWide ? CSIDL_PROGRAM_FILES : CSIDL_LOCAL_APPDATA;
    if (FAILED(SHGetFolderPathW(NULL, folder, NULL, SHGFP_TYPE_CURRENT, base))) return L"";
    WCHAR id[32];
    wsprintfW(id, L"%d", appId);
    return std::wstring(base) + (systemWide ? L"\\LunaStorePrograms\\" :
                                                 L"\\LunaStore\\Programs\\") + id;
}

static bool DeleteDirectoryContents(const std::wstring& directory) {
    std::wstring pattern = directory + L"\\*";
    WIN32_FIND_DATAW entry;
    HANDLE find = FindFirstFileW(pattern.c_str(), &entry);
    if (find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    bool success = true;
    do {
        if (wcscmp(entry.cFileName, L".") == 0 || wcscmp(entry.cFileName, L"..") == 0)
            continue;
        std::wstring child = directory + L"\\" + entry.cFileName;
        if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (entry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                if (!RemoveDirectoryW(child.c_str())) success = false;
            } else if (!DeleteDirectoryContents(child) || !RemoveDirectoryW(child.c_str())) {
                success = false;
            }
        } else if (!DeleteFileW(child.c_str())) {
            success = false;
        }
    } while (FindNextFileW(find, &entry));
    FindClose(find);
    return success;
}

static bool DeleteManagedProgram(const InstalledApp& app) {
    if (app.appId <= 0) return false;
    std::wstring folder = ProgramDirectory(app.appId, app.systemWide);
    if (folder.empty()) return false;
    DWORD attributes = GetFileAttributesW(folder.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES &&
        (!DeleteDirectoryContents(folder) || !RemoveDirectoryW(folder.c_str())))
        return false;
    WCHAR key[128];
    wsprintfW(key, L"Software\\LunaStore\\Programs\\%d", app.appId);
    return RegDeleteKeyW(app.systemWide ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, key) == ERROR_SUCCESS;
}

static bool InvokeDispatch(IDispatch* object, const wchar_t* method, WORD flags,
                           VARIANT* arguments, UINT argumentCount, VARIANT* result) {
    if (!object) return false;
    LPOLESTR name = const_cast<LPOLESTR>(method);
    DISPID id = DISPID_UNKNOWN;
    if (FAILED(object->GetIDsOfNames(IID_NULL, &name, 1, LOCALE_USER_DEFAULT, &id)))
        return false;
    DISPPARAMS params = {arguments, NULL, argumentCount, 0};
    if (result) VariantInit(result);
    return SUCCEEDED(object->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flags,
                                    &params, result, NULL, NULL));
}

static IDispatch* ShellNamespace(IDispatch* shell, const std::wstring& path) {
    VARIANT argument;
    VariantInit(&argument);
    V_VT(&argument) = VT_BSTR;
    V_BSTR(&argument) = SysAllocString(path.c_str());
    VARIANT result;
    bool ok = V_BSTR(&argument) && InvokeDispatch(shell, L"NameSpace", DISPATCH_METHOD,
                                                  &argument, 1, &result);
    VariantClear(&argument);
    if (!ok || V_VT(&result) != VT_DISPATCH) {
        if (ok) VariantClear(&result);
        return NULL;
    }
    IDispatch* folder = V_DISPATCH(&result);
    folder->AddRef();
    VariantClear(&result);
    return folder;
}

static std::vector<ZipFileEntry> ReadZipEntries(const std::wstring& archivePath) {
    std::vector<ZipFileEntry> entries;
    HANDLE file = CreateFileW(archivePath.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return entries;

    LARGE_INTEGER fileSizeLi;
    if (!GetFileSizeEx(file, &fileSizeLi) || fileSizeLi.QuadPart < 22) {
        CloseHandle(file);
        return entries;
    }
    unsigned long long fileSize = (unsigned long long)fileSizeLi.QuadPart;
    DWORD tailSize = fileSize > 65557ULL ? 65557U : (DWORD)fileSize;
    LARGE_INTEGER tailOffset;
    tailOffset.QuadPart = (LONGLONG)(fileSize - tailSize);
    if (!SetFilePointerEx(file, tailOffset, NULL, FILE_BEGIN)) {
        CloseHandle(file);
        return entries;
    }

    std::vector<BYTE> tail(tailSize);
    DWORD bytesRead = 0;
    if (!ReadFile(file, tail.data(), tailSize, &bytesRead, NULL) || bytesRead != tailSize) {
        CloseHandle(file);
        return entries;
    }

    int eocdPos = -1;
    for (int i = (int)tailSize - 22; i >= 0; --i) {
        if (ReadLe32(tail.data() + i) == 0x06054b50U) {
            WORD commentLen = ReadLe16(tail.data() + i + 20);
            if ((DWORD)(i + 22 + commentLen) == tailSize) {
                eocdPos = i;
                break;
            }
        }
    }
    if (eocdPos < 0) {
        CloseHandle(file);
        return entries;
    }

    WORD totalEntries = ReadLe16(tail.data() + eocdPos + 10);
    DWORD cdSize = ReadLe32(tail.data() + eocdPos + 12);
    DWORD cdOffset = ReadLe32(tail.data() + eocdPos + 16);
    if (cdSize == 0 || cdSize > 32U * 1024U * 1024U ||
        (unsigned long long)cdOffset + (unsigned long long)cdSize > fileSize) {
        CloseHandle(file);
        return entries;
    }

    LARGE_INTEGER cdPos;
    cdPos.QuadPart = (LONGLONG)cdOffset;
    std::vector<BYTE> cd(cdSize);
    if (!SetFilePointerEx(file, cdPos, NULL, FILE_BEGIN) ||
        !ReadFile(file, cd.data(), cdSize, &bytesRead, NULL) || bytesRead != cdSize) {
        CloseHandle(file);
        return entries;
    }
    CloseHandle(file);

    return ParseZipCentralDirectory(cd.data(), cd.size(), totalEntries,
        [](const char* rawName, size_t nameLen, bool isUtf8) -> std::wstring {
            UINT cp = isUtf8 ? CP_UTF8 : CP_OEMCP;
            int wlen = MultiByteToWideChar(cp, 0, rawName, (int)nameLen, NULL, 0);
            if (wlen <= 0) return L"";
            std::wstring wname(wlen, L'\0');
            MultiByteToWideChar(cp, 0, rawName, (int)nameLen, &wname[0], wlen);
            return wname;
        });
}

static bool FileExtractedWithSize(const std::wstring& fullPath, unsigned long long minSize) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(fullPath.c_str(), GetFileExInfoStandard, &data))
        return false;
    if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        return false;
    unsigned long long size = ((unsigned long long)data.nFileSizeHigh << 32) |
                              (unsigned long long)data.nFileSizeLow;
    return size >= minSize;
}

static void PostInstallStage(HWND window, int itemIndex, int itemTotal,
                             const std::wstring& appName, const std::wstring& stage,
                             const std::wstring& logLine, bool finished);

static bool ExtractZipArchive(const std::wstring& archive, const std::wstring& destination,
                              const std::wstring& relativePath, std::wstring& resolvedOut,
                              HWND window, int itemIndex, int itemTotal,
                              const std::wstring& appName) {
    std::wstring safePath = relativePath;
    if (!SafeArchivePath(safePath) || !CreateDirectories(destination)) return false;

    std::vector<ZipFileEntry> entries = ReadZipEntries(archive);
    std::wstring targetRel = ResolveZipExecutable(entries, safePath);
    resolvedOut = targetRel;

    HRESULT initialized = CoInitialize(NULL);
    bool uninitialize = SUCCEEDED(initialized);
    CLSID shellClass;
    IDispatch* shell = NULL;
    IDispatch* source = NULL;
    IDispatch* target = NULL;
    IDispatch* items = NULL;
    bool invoked = false;
    if (SUCCEEDED(CLSIDFromProgID(L"Shell.Application", &shellClass)) &&
        SUCCEEDED(CoCreateInstance(shellClass, NULL, CLSCTX_INPROC_SERVER,
                                   IID_IDispatch, (void**)&shell))) {
        source = ShellNamespace(shell, archive);
        target = ShellNamespace(shell, destination);
        if (source && target) {
            VARIANT itemsResult;
            VariantInit(&itemsResult);
            if (InvokeDispatch(source, L"Items", DISPATCH_METHOD, NULL, 0, &itemsResult) &&
                V_VT(&itemsResult) == VT_DISPATCH) {
                items = V_DISPATCH(&itemsResult);
                items->AddRef();
                VARIANT arguments[2];
                VariantInit(&arguments[0]);
                VariantInit(&arguments[1]);
                V_VT(&arguments[0]) = VT_I4;
                V_I4(&arguments[0]) = 4 | 16 | 1024;
                V_VT(&arguments[1]) = VT_DISPATCH;
                V_DISPATCH(&arguments[1]) = items;
                items->AddRef();
                invoked = InvokeDispatch(target, L"CopyHere", DISPATCH_METHOD,
                                         arguments, 2, NULL);
                VariantClear(&arguments[1]);
                VariantClear(&arguments[0]);
            }
            VariantClear(&itemsResult);
        }
    }
    if (items) items->Release();
    if (target) target->Release();
    if (source) source->Release();
    if (shell) shell->Release();
    if (uninitialize) CoUninitialize();
    if (!invoked) return false;

    std::wstring expected = destination + L"\\" + targetRel;
    if (!entries.empty()) {
        int lastDone = -1;
        DWORD lastProgressTicks = GetTickCount();
        for (int attempt = 0; attempt < 480; ++attempt) {
            if (InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0) return false;
            int done = 0;
            for (const ZipFileEntry& e : entries) {
                if (FileExtractedWithSize(destination + L"\\" + e.path, e.uncompressedSize))
                    ++done;
            }
            if (done != lastDone) {
                lastDone = done;
                lastProgressTicks = GetTickCount();
                wchar_t stageBuf[160];
                wsprintfW(stageBuf, L"%s (%d / %d)",
                          l10n::Tr(STR_STAGE_EXTRACTING), done, (int)entries.size());
                PostInstallStage(window, itemIndex, itemTotal, appName, stageBuf, L"", false);
            }
            if (done >= (int)entries.size()) {
                Sleep(150);
                return GetFileAttributesW(expected.c_str()) != INVALID_FILE_ATTRIBUTES;
            }
            if (GetTickCount() - lastProgressTicks >= 15000) {
                return GetFileAttributesW(expected.c_str()) != INVALID_FILE_ATTRIBUTES;
            }
            Sleep(200);
        }
        return GetFileAttributesW(expected.c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    int stableChecks = 0;
    for (int attempt = 0; attempt < 120; ++attempt) {
        if (InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0) return false;
        if (GetFileAttributesW(expected.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (++stableChecks >= 3) return true;
        } else {
            stableChecks = 0;
        }
        Sleep(250);
    }
    return false;
}

static std::wstring DownloadedExtension(const std::wstring& path) {
    unsigned char header[4] = {};
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(header), sizeof(header))) return L".bin";
    if (header[0] == 'P' && header[1] == 'K') return L".zip";
    if (header[0] == 'M' && header[1] == 'Z') return L".exe";
    if (header[0] == 0xd0 && header[1] == 0xcf && header[2] == 0x11 && header[3] == 0xe0)
        return L".msi";
    return L".bin";
}

static bool LaunchInstaller(const std::wstring& path) {
    if (DownloadedExtension(path) == L".exe") {
        std::vector<wchar_t> command(path.begin(), path.end());
        command.push_back(L'\0');
        STARTUPINFOW startup;
        ZeroMemory(&startup, sizeof(startup));
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process;
        ZeroMemory(&process, sizeof(process));
        if (CreateProcessW(path.c_str(), command.data(), NULL, NULL, FALSE, 0,
                           NULL, NULL, &startup, &process)) {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return true;
        }
    }
    return (INT_PTR)ShellExecuteW(NULL, L"open", path.c_str(), NULL, NULL,
                                  SW_SHOWNORMAL) > 32;
}

static bool RegisterLunaProgram(int appId, const std::wstring& name, const std::wstring& version,
                                const std::wstring& installLocation, const std::wstring& executable,
                                bool openLocationOnly, bool systemWide) {
    WCHAR subKey[128];
    wsprintfW(subKey, L"Software\\LunaStore\\Programs\\%d", appId);
    HKEY root = systemWide ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    HKEY key = NULL;
    if (RegCreateKeyExW(root, subKey, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL) != ERROR_SUCCESS)
        return false;
    WriteRegistryString(key, L"DisplayName", name);
    WriteRegistryString(key, L"DisplayVersion", version);
    WriteRegistryString(key, L"InstallLocation", installLocation);
    WriteRegistryString(key, L"ExecutablePath", executable);
    WriteRegistryString(key, L"DisplayIcon", executable);
    DWORD flag = openLocationOnly ? 1 : 0;
    RegSetValueExW(key, L"OpenLocationOnly", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&flag), sizeof(flag));
    flag = systemWide ? 1 : 0;
    RegSetValueExW(key, L"SystemWide", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&flag), sizeof(flag));
    RegCloseKey(key);
    return true;
}

static bool CopyIntoProgramFolder(const std::wstring& source, const std::wstring& folder,
                                  std::wstring& copiedPath) {
    size_t slash = source.find_last_of(L"\\/");
    std::wstring filename = slash == std::wstring::npos ? source : source.substr(slash + 1);
    if (filename.empty() || !CreateDirectories(folder)) return false;
    copiedPath = folder + L"\\" + filename;
    return CopyFileW(source.c_str(), copiedPath.c_str(), FALSE) != FALSE;
}

static bool RegisterFallbackFile(int appId, const std::wstring& name, const std::wstring& version,
                                 const std::wstring& source, bool systemWide) {
    std::wstring folder = ProgramDirectory(appId, systemWide);
    if (folder.empty() || !CreateDirectories(folder)) {
        systemWide = false;
        folder = ProgramDirectory(appId, false);
    }
    std::wstring copied;
    if (!folder.empty() && !CopyIntoProgramFolder(source, folder, copied)) copied = source;
    size_t slash = copied.find_last_of(L"\\/");
    std::wstring location = slash == std::wstring::npos ? L"" : copied.substr(0, slash);
    return RegisterLunaProgram(appId, name, version, location, copied, true, systemWide);
}

struct InstallBatchContext {
    HWND window;
    std::vector<int> appIds;
    std::map<int, AppRow> apps;
    bool systemWide;
    std::wstring platform;
    std::map<int, int> chosenDistributionIds;
};

struct ChooseDistributionRequest {
    int appId;
    std::wstring appName;
    std::vector<DistributionInfo> options;
    int defaultDistId;
    int chosenDistId;
    bool cancelled;
    ChooseDistributionRequest()
        : appId(0), defaultDistId(0), chosenDistId(0), cancelled(true) {}
};

static std::wstring DistributionTypeLabel(const std::wstring& manifestType, bool emptyIfNone) {
    if (manifestType == L"installer") return l10n::Tr(STR_DIST_TYPE_INSTALLER);
    if (manifestType == L"program") return l10n::Tr(STR_DIST_TYPE_PROGRAM);
    if (manifestType == L"file") return l10n::Tr(STR_DIST_TYPE_FILE);
    return emptyIfNone ? L"" : l10n::Tr(STR_DIST_TYPE_OTHER);
}

struct InstallProgressUpdate {
    int itemIndex;
    int itemTotal;
    std::wstring appName;
    std::wstring stage;
    std::wstring logLine;
    bool downloading;
    unsigned long long bytesDownloaded;
    long long totalBytes;
    double bytesPerSec;
    DWORD stalledSeconds;
    bool finished;
};

static std::wstring CurrentLogTimestamp() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[32];
    swprintf(buf, ARRAYSIZE(buf), L"[%02u:%02u:%02u] ", st.wHour, st.wMinute, st.wSecond);
    return buf;
}

static void SetProgressBarMode(HWND bar, bool determinate, int pos = 0) {
    if (!bar) return;
    LONG_PTR style = GetWindowLongPtrW(bar, GWL_STYLE);
    bool isMarquee = (style & PBS_MARQUEE) != 0;
    if (determinate) {
        if (isMarquee) {
            SendMessageW(bar, PBM_SETMARQUEE, FALSE, 0);
            SetWindowLongPtrW(bar, GWL_STYLE, style & ~PBS_MARQUEE);
            SendMessageW(bar, PBM_SETRANGE32, 0, 1000);
        }
        if (pos < 0) pos = 0;
        if (pos > 1000) pos = 1000;
        SendMessageW(bar, PBM_SETPOS, (WPARAM)pos, 0);
    } else {
        if (!isMarquee) {
            SetWindowLongPtrW(bar, GWL_STYLE, style | PBS_MARQUEE);
        }
        SendMessageW(bar, PBM_SETMARQUEE, TRUE, PROGRESS_MARQUEE_SPEED);
    }
}

static HWND g_InstallDialog = NULL;
static HWND g_InstallHeaderLabel = NULL;
static HWND g_InstallStageLabel = NULL;
static HWND g_InstallProgressBar = NULL;
static HWND g_InstallBytesLabel = NULL;
static HWND g_InstallSpeedLabel = NULL;
static HWND g_InstallLogEdit = NULL;
static HWND g_InstallHideButton = NULL;
static HWND g_InstallActionButton = NULL;
static HFONT g_InstallFont = NULL;
static HFONT g_InstallTitleFont = NULL;
static bool g_InstallDialogFinished = false;

enum {
    IDC_INSTALL_HIDE = 3101,
    IDC_INSTALL_ACTION = 3102
};

static void AppendInstallLogLine(const std::wstring& line) {
    if (!g_InstallLogEdit || line.empty()) return;
    std::wstring entry = CurrentLogTimestamp() + line + L"\r\n";
    int length = GetWindowTextLengthW(g_InstallLogEdit);
    SendMessageW(g_InstallLogEdit, EM_SETSEL, (WPARAM)length, (LPARAM)length);
    SendMessageW(g_InstallLogEdit, EM_REPLACESEL, FALSE, (LPARAM)entry.c_str());
    SendMessageW(g_InstallLogEdit, EM_SCROLLCARET, 0, 0);
}

static LRESULT CALLBACK InstallProgressWindowProc(HWND window, UINT message,
                                                  WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDC_INSTALL_HIDE) {
                ShowWindow(window, SW_HIDE);
                return 0;
            }
            if (id == IDC_INSTALL_ACTION) {
                if (g_InstallDialogFinished || !InterlockedExchangeAdd(&g_InstallInProgress, 0)) {
                    DestroyWindow(window);
                } else {
                    InterlockedExchange(&g_InstallCancelRequested, 1);
                    EnableWindow(g_InstallActionButton, FALSE);
                    SetWindowTextW(g_InstallActionButton, l10n::Tr(STR_CANCELLING));
                    AppendInstallLogLine(l10n::Tr(STR_CANCELLING));
                }
                return 0;
            }
            break;
        }

        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wParam;
            SetBkMode(dc, TRANSPARENT);
            if ((HWND)lParam == g_InstallLogEdit)
                return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }

        case WM_CLOSE: {
            if (g_InstallDialogFinished || !InterlockedExchangeAdd(&g_InstallInProgress, 0))
                DestroyWindow(window);
            else
                ShowWindow(window, SW_HIDE);
            return 0;
        }

        case WM_DESTROY: {
            if (g_InstallFont) { DeleteObject(g_InstallFont); g_InstallFont = NULL; }
            if (g_InstallTitleFont) { DeleteObject(g_InstallTitleFont); g_InstallTitleFont = NULL; }
            g_InstallDialog = NULL;
            g_InstallHeaderLabel = NULL;
            g_InstallStageLabel = NULL;
            g_InstallProgressBar = NULL;
            g_InstallBytesLabel = NULL;
            g_InstallSpeedLabel = NULL;
            g_InstallLogEdit = NULL;
            g_InstallHideButton = NULL;
            g_InstallActionButton = NULL;
            g_InstallDialogFinished = false;
            return 0;
        }

        default:
            return DefWindowProcW(window, message, wParam, lParam);
    }
    return 0;
}

static void ShowInstallProgressWindow(HWND owner, bool resetLog) {
    static bool registered = false;
    const wchar_t* className = L"LunaBoxInstallProgress";
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = InstallProgressWindowProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = className;
        registered = RegisterClassW(&wc) != 0;
    }
    if (!registered) return;

    if (!g_InstallDialog) {
        int dlgWidth = ScaleDpi(490);
        int dlgHeight = ScaleDpi(325);
        int x = CW_USEDEFAULT;
        int y = CW_USEDEFAULT;
        RECT ownerRect;
        if (owner && GetWindowRect(owner, &ownerRect)) {
            x = ownerRect.left + ((ownerRect.right - ownerRect.left) - dlgWidth) / 2;
            y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - dlgHeight) / 2;
        }
        g_InstallDialog = CreateWindowExW(
            WS_EX_DLGMODALFRAME,
            className,
            l10n::Tr(STR_INSTALL_PROGRESS_TITLE),
            WS_CAPTION | WS_SYSMENU,
            x, y, dlgWidth, dlgHeight,
            owner, NULL, GetModuleHandleW(NULL), NULL
        );
        if (!g_InstallDialog) return;

        g_InstallFont = CreateUIFont(15);
        g_InstallTitleFont = CreateUIFont(17);
        LOGFONTW lf;
        if (g_InstallTitleFont && GetObjectW(g_InstallTitleFont, sizeof(lf), &lf)) {
            lf.lfWeight = FW_SEMIBOLD;
            HFONT boldFont = CreateFontIndirectW(&lf);
            if (boldFont) {
                DeleteObject(g_InstallTitleFont);
                g_InstallTitleFont = boldFont;
            }
        }

        RECT client;
        GetClientRect(g_InstallDialog, &client);
        int margin = ScaleDpi(14);
        int innerW = (client.right - client.left) - margin * 2;
        int cy = margin;

        g_InstallHeaderLabel = CreateWindowExW(0, L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            margin, cy, innerW, ScaleDpi(22), g_InstallDialog, NULL,
            GetModuleHandleW(NULL), NULL);
        cy += ScaleDpi(24);

        g_InstallStageLabel = CreateWindowExW(0, L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            margin, cy, innerW, ScaleDpi(20), g_InstallDialog, NULL,
            GetModuleHandleW(NULL), NULL);
        cy += ScaleDpi(24);

        g_InstallProgressBar = CreateWindowExW(0, PROGRESS_CLASSW, NULL,
            WS_CHILD | WS_VISIBLE | PBS_MARQUEE,
            margin, cy, innerW, ScaleDpi(20), g_InstallDialog, NULL,
            GetModuleHandleW(NULL), NULL);
        SendMessageW(g_InstallProgressBar, PBM_SETMARQUEE, TRUE, PROGRESS_MARQUEE_SPEED);
        cy += ScaleDpi(26);

        g_InstallBytesLabel = CreateWindowExW(0, L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            margin, cy, innerW, ScaleDpi(18), g_InstallDialog, NULL,
            GetModuleHandleW(NULL), NULL);
        cy += ScaleDpi(20);

        g_InstallSpeedLabel = CreateWindowExW(0, L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            margin, cy, innerW, ScaleDpi(18), g_InstallDialog, NULL,
            GetModuleHandleW(NULL), NULL);
        cy += ScaleDpi(24);

        int btnW = ScaleDpi(92);
        int btnH = ScaleDpi(26);
        int btnY = (client.bottom - client.top) - margin - btnH;
        int logH = btnY - cy - ScaleDpi(10);
        if (logH < ScaleDpi(60)) logH = ScaleDpi(60);

        g_InstallLogEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
            margin, cy, innerW, logH, g_InstallDialog, NULL,
            GetModuleHandleW(NULL), NULL);

        g_InstallHideButton = CreateWindowExW(0, L"BUTTON", l10n::Tr(STR_HIDE),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            client.right - margin - btnW * 2 - ScaleDpi(8), btnY, btnW, btnH,
            g_InstallDialog, (HMENU)IDC_INSTALL_HIDE, GetModuleHandleW(NULL), NULL);

        g_InstallActionButton = CreateWindowExW(0, L"BUTTON", l10n::Tr(STR_CANCEL),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            client.right - margin - btnW, btnY, btnW, btnH,
            g_InstallDialog, (HMENU)IDC_INSTALL_ACTION, GetModuleHandleW(NULL), NULL);

        SendMessageW(g_InstallHeaderLabel, WM_SETFONT, (WPARAM)g_InstallTitleFont, TRUE);
        SendMessageW(g_InstallStageLabel, WM_SETFONT, (WPARAM)g_InstallFont, TRUE);
        SendMessageW(g_InstallBytesLabel, WM_SETFONT, (WPARAM)g_InstallFont, TRUE);
        SendMessageW(g_InstallSpeedLabel, WM_SETFONT, (WPARAM)g_InstallFont, TRUE);
        SendMessageW(g_InstallLogEdit, WM_SETFONT, (WPARAM)g_InstallFont, TRUE);
        SendMessageW(g_InstallHideButton, WM_SETFONT, (WPARAM)g_InstallFont, TRUE);
        SendMessageW(g_InstallActionButton, WM_SETFONT, (WPARAM)g_InstallFont, TRUE);
    }

    if (resetLog) {
        g_InstallDialogFinished = false;
        SetWindowTextW(g_InstallDialog, l10n::Tr(STR_INSTALL_PROGRESS_TITLE));
        SetWindowTextW(g_InstallHeaderLabel, L"");
        SetWindowTextW(g_InstallStageLabel, L"");
        SetWindowTextW(g_InstallBytesLabel, L"");
        SetWindowTextW(g_InstallSpeedLabel, L"");
        SetWindowTextW(g_InstallLogEdit, L"");
        SetProgressBarMode(g_InstallProgressBar, false);
        ShowWindow(g_InstallHideButton, SW_SHOW);
        EnableWindow(g_InstallActionButton, TRUE);
        SetWindowTextW(g_InstallActionButton, l10n::Tr(STR_CANCEL));
    }

    ShowWindow(g_InstallDialog, SW_SHOW);
    SetForegroundWindow(g_InstallDialog);
}

static void HandleInstallProgressUpdate(const InstallProgressUpdate& u) {
    std::wstring prefix;
    if (u.itemTotal > 1 && u.itemIndex > 0) {
        wchar_t p[32];
        swprintf(p, ARRAYSIZE(p), L"[%d/%d] ", u.itemIndex, u.itemTotal);
        prefix = p;
    }
    std::wstring header = prefix + u.appName;

    std::wstring downloadedText;
    std::wstring speedText;
    std::wstring statusBarText;
    bool hasDeterminate = false;
    int barPos = 0;

    if (u.downloading) {
        std::wstring dlStr = FormatByteSize(u.bytesDownloaded);
        if (u.totalBytes > 0) {
            double pct = (double)u.bytesDownloaded * 100.0 / (double)u.totalBytes;
            if (pct > 100.0) pct = 100.0;
            barPos = (int)(pct * 10.0);
            hasDeterminate = true;
            wchar_t ratioBuf[128];
            wsprintfW(ratioBuf, L"%s / %s (%d%%)",
                      dlStr.c_str(), FormatByteSize((unsigned long long)u.totalBytes).c_str(),
                      (int)pct);
            wchar_t dlLabel[160];
            wsprintfW(dlLabel, l10n::Tr(STR_DOWNLOADED_LABEL), ratioBuf);
            downloadedText = dlLabel;
        } else {
            wchar_t dlLabel[160];
            wsprintfW(dlLabel, l10n::Tr(STR_DOWNLOADED_LABEL), dlStr.c_str());
            downloadedText = dlLabel;
        }

        std::wstring spdStr = FormatTransferSpeed(u.bytesPerSec);
        wchar_t spdLabel[128];
        wsprintfW(spdLabel, l10n::Tr(STR_SPEED_LABEL), spdStr.c_str());
        speedText = spdLabel;

        if (u.stalledSeconds >= 3) {
            wchar_t stallBuf[128];
            wsprintfW(stallBuf, l10n::Tr(STR_STALLED_LABEL),
                      (unsigned long)u.stalledSeconds);
            speedText += L"   |   ";
            speedText += stallBuf;
        } else if (u.totalBytes > 0 && u.bytesPerSec >= 100.0 &&
                   u.bytesDownloaded < (unsigned long long)u.totalBytes) {
            unsigned long long rem = (unsigned long long)u.totalBytes - u.bytesDownloaded;
            unsigned long long etaSec = (unsigned long long)((double)rem / u.bytesPerSec);
            wchar_t etaBuf[128];
            wsprintfW(etaBuf, l10n::Tr(STR_ETA_LABEL),
                      FormatEtaSeconds(etaSec).c_str());
            speedText += L"   |   ";
            speedText += etaBuf;
        }

        statusBarText = header + L" - " + u.stage + L" " + downloadedText + L", " + speedText;
    } else {
        statusBarText = header.empty() ? u.stage : (header + L" - " + u.stage);
    }

    if (g_StatusHandle) {
        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)statusBarText.c_str());
    }
    if (g_StatusProgress && g_StatusHandle && IsWindowVisible(g_StatusHandle)) {
        if (hasDeterminate) {
            g_StatusProgressDeterminate = true;
            ShowWindow(g_StatusProgress, SW_SHOW);
            SetProgressBarMode(g_StatusProgress, true, barPos);
        } else if (g_StatusProgressDeterminate && !u.finished) {
            g_StatusProgressDeterminate = false;
            SetProgressBarMode(g_StatusProgress, false);
        }
    }

    if (g_InstallDialog) {
        if (!header.empty()) SetWindowTextW(g_InstallHeaderLabel, header.c_str());
        if (!u.stage.empty()) SetWindowTextW(g_InstallStageLabel, u.stage.c_str());
        SetWindowTextW(g_InstallBytesLabel, downloadedText.c_str());
        SetWindowTextW(g_InstallSpeedLabel, speedText.c_str());
        if (u.finished) {
            g_InstallDialogFinished = true;
            SetProgressBarMode(g_InstallProgressBar, true, 1000);
            ShowWindow(g_InstallHideButton, SW_HIDE);
            EnableWindow(g_InstallActionButton, TRUE);
            SetWindowTextW(g_InstallActionButton, l10n::Tr(STR_UPDATE_CLOSE));
        } else if (hasDeterminate) {
            SetProgressBarMode(g_InstallProgressBar, true, barPos);
        } else {
            SetProgressBarMode(g_InstallProgressBar, false);
        }
        if (!u.logLine.empty()) {
            AppendInstallLogLine(u.logLine);
        }
    }
}

static void PostInstallProgress(HWND window, InstallProgressUpdate* update) {
    PostMessageW(window, WM_INSTALL_PROGRESS, 0, reinterpret_cast<LPARAM>(update));
}

static void PostInstallStage(HWND window, int itemIndex, int itemTotal,
                             const std::wstring& appName, const std::wstring& stage,
                             const std::wstring& logLine = L"", bool finished = false) {
    InstallProgressUpdate* u = new InstallProgressUpdate();
    u->itemIndex = itemIndex;
    u->itemTotal = itemTotal;
    u->appName = appName;
    u->stage = stage;
    u->logLine = logLine;
    u->downloading = false;
    u->bytesDownloaded = 0;
    u->totalBytes = -1;
    u->bytesPerSec = 0.0;
    u->stalledSeconds = 0;
    u->finished = finished;
    PostInstallProgress(window, u);
}

struct InstallDownloadTracker {
    HWND window;
    int itemIndex;
    int itemTotal;
    std::wstring appName;
    unsigned long long lastBytes;
    unsigned long long lastSampleBytes;
    DWORD lastDataTicks;
    DWORD lastSampleTicks;
    double smoothedSpeed;
    bool loggedTotal;
};

static bool InstallDownloadCallback(const lunacompanion::DownloadProgress& progress, void* userData) {
    if (InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0)
        return false;
    InstallDownloadTracker* tracker = static_cast<InstallDownloadTracker*>(userData);
    DWORD now = GetTickCount();
    if (progress.bytesDownloaded > tracker->lastBytes) {
        tracker->lastBytes = progress.bytesDownloaded;
        tracker->lastDataTicks = now;
    }
    DWORD sampleElapsed = now - tracker->lastSampleTicks;
    if (sampleElapsed >= 400) {
        unsigned long long deltaBytes = progress.bytesDownloaded >= tracker->lastSampleBytes
            ? (progress.bytesDownloaded - tracker->lastSampleBytes) : 0;
        double instantSpeed = (double)deltaBytes * 1000.0 / (double)sampleElapsed;
        if (tracker->smoothedSpeed <= 0.0)
            tracker->smoothedSpeed = instantSpeed;
        else
            tracker->smoothedSpeed = tracker->smoothedSpeed * 0.6 + instantSpeed * 0.4;
        tracker->lastSampleBytes = progress.bytesDownloaded;
        tracker->lastSampleTicks = now;
    }
    DWORD idleMs = now - tracker->lastDataTicks;
    DWORD stalledSec = 0;
    if (idleMs >= 2000) {
        tracker->smoothedSpeed = 0.0;
        stalledSec = idleMs / 1000;
    }

    InstallProgressUpdate* u = new InstallProgressUpdate();
    u->itemIndex = tracker->itemIndex;
    u->itemTotal = tracker->itemTotal;
    u->appName = tracker->appName;
    u->stage = l10n::Tr(STR_STAGE_DOWNLOADING);
    if (!tracker->loggedTotal && progress.totalBytes > 0) {
        tracker->loggedTotal = true;
        u->logLine = tracker->appName + L": " + l10n::Tr(STR_STAGE_DOWNLOADING) +
                     L" (" + FormatByteSize((unsigned long long)progress.totalBytes) + L")";
    }
    u->downloading = true;
    u->bytesDownloaded = progress.bytesDownloaded;
    u->totalBytes = progress.totalBytes;
    u->bytesPerSec = tracker->smoothedSpeed;
    u->stalledSeconds = stalledSec;
    u->finished = false;
    PostInstallProgress(tracker->window, u);
    return InterlockedExchangeAdd(&g_InstallCancelRequested, 0) == 0;
}

static bool InstallOneApp(int appId, const std::wstring& name, bool systemWide, HWND window,
                          int itemIndex, int itemTotal, const std::wstring& platform,
                          const std::wstring& installedVersion = L"", bool* alreadyCurrent = NULL,
                          int preferredDistributionId = 0, bool allowUserPicker = true) {
    if (alreadyCurrent) *alreadyCurrent = false;
    if (InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0) return false;

    PostInstallStage(window, itemIndex, itemTotal, name,
                     l10n::Tr(STR_STAGE_FETCHING),
                     name + L": " + l10n::Tr(STR_STAGE_FETCHING));
    WCHAR url[256];
    wsprintfW(url, API_URL L"/v3/apps/%d/distributions/?limit=100", appId);
    std::wstring response;
    if (!FetchText(url, response)) return false;
    if (InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0) return false;

    std::vector<DistributionInfo> allDists = ParseDistributions(response);
    if (allDists.empty()) return false;
    std::vector<DistributionInfo> filtered = FilterDistributionsForPlatform(allDists, platform);

    DistributionInfo chosen;
    bool found = false;
    bool explicitlyChosen = false;

    if (preferredDistributionId > 0) {
        int idx = FindDistributionIndexById(filtered, preferredDistributionId);
        if (idx >= 0) {
            chosen = filtered[(size_t)idx];
            found = true;
            explicitlyChosen = true;
        } else {
            idx = FindDistributionIndexById(allDists, preferredDistributionId);
            if (idx >= 0) {
                chosen = allDists[(size_t)idx];
                found = true;
                explicitlyChosen = true;
            }
        }
    }

    if (!found && filtered.size() > 1 && allowUserPicker && window) {
        ChooseDistributionRequest req;
        req.appId = appId;
        req.appName = name;
        req.options = filtered;
        req.defaultDistId = preferredDistributionId > 0 ? preferredDistributionId : filtered[0].id;
        SendMessageW(window, WM_CHOOSE_DISTRIBUTION, 0, reinterpret_cast<LPARAM>(&req));
        if (req.cancelled || req.chosenDistId <= 0) {
            if (itemTotal == 1)
                InterlockedExchange(&g_InstallCancelRequested, 1);
            return false;
        }
        int idx = FindDistributionIndexById(filtered, req.chosenDistId);
        if (idx >= 0) {
            chosen = filtered[(size_t)idx];
            found = true;
            explicitlyChosen = true;
        }
    }

    if (!found) {
        chosen = filtered[0];
    }

    std::wstring link = chosen.downloadUrl;
    if (link.empty()) return false;
    std::wstring downloadUrl = link[0] == L'/' ? std::wstring(API_URL) + link : lunacompanion::ToHttps(link);
    std::wstring type = chosen.manifestType;
    std::wstring archivePath = chosen.archivePath;
    std::wstring version = chosen.version;
    if (!installedVersion.empty() && !explicitlyChosen && CompareVersions(version, installedVersion) <= 0) {
        if (alreadyCurrent) *alreadyCurrent = true;
        return false;
    }
    std::wstring displayLabel = version.empty() ? name : (name + L" (" + version + L")");
    wchar_t temp[MAX_PATH] = L"";
    DWORD tempLength = GetTempPathW(ARRAYSIZE(temp), temp);
    if (!tempLength || tempLength >= ARRAYSIZE(temp)) return false;
    std::wstring downloadDirectory = std::wstring(temp) + L"LunaBox\\downloads";
    if (!CreateDirectories(downloadDirectory)) return false;
    WCHAR filename[64];
    wsprintfW(filename, L"distribution_%d.tmp", appId);
    std::wstring downloadPath = downloadDirectory + L"\\" + filename;
    DeleteFileW(downloadPath.c_str());

    PostInstallStage(window, itemIndex, itemTotal, displayLabel, l10n::Tr(STR_STAGE_DOWNLOADING));
    DWORD now = GetTickCount();
    InstallDownloadTracker tracker{window, itemIndex, itemTotal, displayLabel, 0, 0, now, now, 0.0, false};
    if (!lunacompanion::HttpsDownload(downloadUrl, downloadPath, L"", InstallDownloadCallback, &tracker)) {
        DeleteFileW(downloadPath.c_str());
        return false;
    }
    if (InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0) {
        DeleteFileW(downloadPath.c_str());
        return false;
    }

    PostInstallStage(window, itemIndex, itemTotal, name,
                     l10n::Tr(STR_STAGE_PREPARING),
                     name + L": " + l10n::Tr(STR_STAGE_PREPARING));
    std::wstring extension = archivePath.empty() ? DownloadedExtension(downloadPath) : L".zip";
    std::wstring packagePath = downloadDirectory + L"\\distribution_" + std::to_wstring(appId) + extension;
    DeleteFileW(packagePath.c_str());
    if (!MoveFileW(downloadPath.c_str(), packagePath.c_str())) return false;
    if (!archivePath.empty() && !SafeArchivePath(archivePath))
        return RegisterFallbackFile(appId, name, version, packagePath, systemWide);

    bool installer = type == L"installer";
    bool program = type == L"program";
    if (archivePath.empty() && installer) {
        PostInstallStage(window, itemIndex, itemTotal, name,
                         l10n::Tr(STR_STAGE_INSTALLER),
                         name + L": " + l10n::Tr(STR_STAGE_INSTALLER));
        if (LaunchInstaller(packagePath)) return true;
        return RegisterFallbackFile(appId, name, version, packagePath, systemWide);
    }

    std::wstring folder = ProgramDirectory(appId, systemWide);
    if (folder.empty() || !CreateDirectories(folder)) {
        systemWide = false;
        folder = ProgramDirectory(appId, false);
    }
    if (folder.empty() || !CreateDirectories(folder))
        return RegisterFallbackFile(appId, name, version, packagePath, systemWide);

    if (!archivePath.empty()) {
        if (installer) {
            std::wstring staging = downloadDirectory + L"\\installer_" + std::to_wstring(appId);
            std::wstring resolvedPath;
            std::wstring executable;
            PostInstallStage(window, itemIndex, itemTotal, name,
                             l10n::Tr(STR_STAGE_EXTRACTING),
                             name + L": " + l10n::Tr(STR_STAGE_EXTRACTING));
            if (ExtractZipArchive(packagePath, staging, archivePath, resolvedPath,
                                  window, itemIndex, itemTotal, name)) {
                executable = staging + L"\\" + resolvedPath;
                PostInstallStage(window, itemIndex, itemTotal, name,
                                 l10n::Tr(STR_STAGE_INSTALLER),
                                 name + L": " + l10n::Tr(STR_STAGE_INSTALLER));
                if (LaunchInstaller(executable)) return true;
                if (RegisterFallbackFile(appId, name, version, executable, systemWide)) return true;
            }
            if (InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0) return false;
            return RegisterFallbackFile(appId, name, version, packagePath, systemWide);
        }
        std::wstring resolvedPath;
        std::wstring executable;
        PostInstallStage(window, itemIndex, itemTotal, name,
                         l10n::Tr(STR_STAGE_EXTRACTING),
                         name + L": " + l10n::Tr(STR_STAGE_EXTRACTING));
        if (program && ExtractZipArchive(packagePath, folder, archivePath, resolvedPath,
                                         window, itemIndex, itemTotal, name)) {
            executable = folder + L"\\" + resolvedPath;
            PostInstallStage(window, itemIndex, itemTotal, name,
                             l10n::Tr(STR_STAGE_INSTALLING),
                             name + L": " + l10n::Tr(STR_STAGE_INSTALLING));
            if (GetFileAttributesW(executable.c_str()) != INVALID_FILE_ATTRIBUTES)
                return RegisterLunaProgram(appId, name, version, folder, executable, false, systemWide);
        }
        if (InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0) return false;
        return RegisterFallbackFile(appId, name, version, packagePath, systemWide);
    }

    PostInstallStage(window, itemIndex, itemTotal, name,
                     l10n::Tr(STR_STAGE_INSTALLING),
                     name + L": " + l10n::Tr(STR_STAGE_INSTALLING));
    if (program) {
        std::wstring executable;
        if (CopyIntoProgramFolder(packagePath, folder, executable))
            return RegisterLunaProgram(appId, name, version, folder, executable, false, systemWide);
        return RegisterFallbackFile(appId, name, version, packagePath, systemWide);
    }
    return RegisterFallbackFile(appId, name, version, packagePath, systemWide);
}

struct LunaUpdateContext {
    HWND window;
    InstalledApp app;
    std::wstring platform;
    int preferredDistributionId;
};

static DWORD WINAPI LunaUpdateThread(LPVOID parameter) {
    std::unique_ptr<LunaUpdateContext> context(static_cast<LunaUpdateContext*>(parameter));
    bool alreadyCurrent = false;
    bool installed = InstallOneApp(context->app.appId, context->app.name,
                                   context->app.systemWide, context->window,
                                   1, 1, context->platform, context->app.version, &alreadyCurrent,
                                   context->preferredDistributionId, true);
    bool cancelled = InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0;
    std::wstring summary;
    if (cancelled)
        summary = l10n::Tr(STR_STAGE_CANCELLED);
    else if (alreadyCurrent)
        summary = l10n::Tr(STR_STAGE_UP_TO_DATE);
    else if (installed)
        summary = l10n::Tr(STR_STAGE_DONE);
    else
        summary = l10n::Tr(STR_STAGE_FAILED);
    PostInstallStage(context->window, 1, 1, context->app.name, summary,
                     context->app.name + L": " + summary, true);
    InterlockedExchange(&g_InstallInProgress, 0);
    PostMessageW(context->window, WM_INSTALL_COMPLETE, 0, 0);
    return 0;
}

static void StartLunaUpdate(HWND window) {
    const InstalledApp* app = SelectedInstalledApp();
    if (!app || app->appId <= 0 || InterlockedExchange(&g_InstallInProgress, 1)) return;
    InterlockedExchange(&g_InstallCancelRequested, 0);
    ShowInstallProgressWindow(window, true);
    int preferredDistId = 0;
    std::map<int, int>::const_iterator distIt = g_SelectedDistributionIds.find(app->appId);
    if (distIt != g_SelectedDistributionIds.end()) preferredDistId = distIt->second;
    LunaUpdateContext* context = new LunaUpdateContext{window, *app, ActivePlatformCode(), preferredDistId};
    SetInstalledToolbarState();
    HANDLE thread = CreateThread(NULL, 0, LunaUpdateThread, context, 0, NULL);
    if (thread) {
        CloseHandle(thread);
        UpdateStatusProgress();
    } else {
        delete context;
        InterlockedExchange(&g_InstallInProgress, 0);
        SetInstalledToolbarState();
    }
}

static DWORD WINAPI InstallSelectedAppsThread(LPVOID parameter) {
    std::unique_ptr<InstallBatchContext> context(static_cast<InstallBatchContext*>(parameter));
    int completed = 0;
    int total = (int)context->appIds.size();
    for (int idx = 0; idx < total; ++idx) {
        if (InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0) break;
        int appId = context->appIds[idx];
        std::map<int, AppRow>::const_iterator app = context->apps.find(appId);
        std::wstring name = app == context->apps.end() ? L"App" : app->second.name;
        int preferredDistId = 0;
        std::map<int, int>::const_iterator distIt = context->chosenDistributionIds.find(appId);
        if (distIt != context->chosenDistributionIds.end()) preferredDistId = distIt->second;
        bool ok = InstallOneApp(appId, name, context->systemWide, context->window,
                                idx + 1, total, context->platform, L"", NULL,
                                preferredDistId, true);
        if (ok) {
            ++completed;
            PostInstallStage(context->window, idx + 1, total, name,
                             l10n::Tr(STR_STAGE_DONE),
                             name + L": " + l10n::Tr(STR_STAGE_DONE));
        } else if (InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0) {
            PostInstallStage(context->window, idx + 1, total, name,
                             l10n::Tr(STR_STAGE_CANCELLED),
                             name + L": " + l10n::Tr(STR_STAGE_CANCELLED));
            break;
        } else {
            PostInstallStage(context->window, idx + 1, total, name,
                             l10n::Tr(STR_STAGE_FAILED),
                             name + L": " + l10n::Tr(STR_STAGE_FAILED));
        }
    }
    bool cancelled = InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0;
    WCHAR result[160];
    wsprintfW(result, L"%s (%d / %d)",
              cancelled ? l10n::Tr(STR_STAGE_CANCELLED) : l10n::Tr(STR_STAGE_DONE),
              completed, total);
    PostInstallStage(context->window, total, total, l10n::Tr(STR_INSTALL_PROGRESS_TITLE),
                     result, result, true);
    InterlockedExchange(&g_InstallInProgress, 0);
    PostMessageW(context->window, WM_INSTALL_COMPLETE, 0, 0);
    return 0;
}

static void StartSelectedAppsInstall(HWND window) {
    if (g_SelectedAppIds.empty()) {
        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)L"No apps selected");
        return;
    }
    if (InterlockedExchange(&g_InstallInProgress, 1)) return;
    InterlockedExchange(&g_InstallCancelRequested, 0);
    ShowInstallProgressWindow(window, true);
    InstallBatchContext* context = new InstallBatchContext;
    context->window = window;
    context->appIds = g_SelectedAppIds;
    context->apps = g_SelectedAppMetadata;
    context->systemWide = g_SystemWideMode;
    context->platform = ActivePlatformCode();
    context->chosenDistributionIds = g_SelectedDistributionIds;
    SetSelectedToolbarState();
    HANDLE thread = CreateThread(NULL, 0, InstallSelectedAppsThread, context, 0, NULL);
    if (thread) {
        CloseHandle(thread);
        UpdateStatusProgress();
    } else {
        delete context;
        InterlockedExchange(&g_InstallInProgress, 0);
    }
}

// ======================== Self-Updater ========================

static std::wstring CurrentClientVersion() {
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(NULL, path, MAX_PATH)) return L"1.0.0";
    DWORD dummy = 0;
    DWORD size = GetFileVersionInfoSizeW(path, &dummy);
    if (!size) return L"1.0.0";
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path, 0, size, data.data())) return L"1.0.0";
    VS_FIXEDFILEINFO* version = NULL;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&version), &length))
        return L"1.0.0";
    if (!version || version->dwSignature != 0xfeef04bd) return L"1.0.0";
    wchar_t text[64];
    wsprintfW(text, L"%u.%u.%u", HIWORD(version->dwFileVersionMS),
              LOWORD(version->dwFileVersionMS), HIWORD(version->dwFileVersionLS));
    return text;
}

struct SelfUpdateCheckContext {
    HWND window;
    bool manual;
};

struct SelfUpdateCheckResult {
    bool manual;
    bool ok;
    bool hasUpdate;
    std::wstring currentVersion;
    ReleaseInfo release;
};

static DWORD WINAPI SelfUpdateCheckThread(LPVOID parameter) {
    std::unique_ptr<SelfUpdateCheckContext> context(static_cast<SelfUpdateCheckContext*>(parameter));
    if (!context->manual) Sleep(1500);

    std::wstring currentVer = CurrentClientVersion();
    std::wstring headers = L"User-Agent: LunaBox/" + currentVer + L"\r\n"
                           L"Accept: application/vnd.github+json\r\n";
    std::wstring body;
    SelfUpdateCheckResult* result = new SelfUpdateCheckResult();
    result->manual = context->manual;
    result->ok = false;
    result->hasUpdate = false;
    result->currentVersion = currentVer;

    if (lunacompanion::HttpsFetch(UPDATE_RELEASES_URL, headers, body) && !body.empty()) {
        ReleaseInfo rel;
        if (ParseGitHubRelease(body, rel)) {
            result->ok = true;
            result->release = rel;
            result->hasUpdate = CompareVersions(rel.tagName, currentVer) > 0;
        }
    }

    InterlockedExchange(&g_SelfUpdateCheckRunning, 0);
    PostMessageW(context->window, WM_SELF_UPDATE_CHECKED, 0, reinterpret_cast<LPARAM>(result));
    return 0;
}

static void StartSelfUpdateCheck(HWND window, bool manual) {
    if (InterlockedExchange(&g_SelfUpdateCheckRunning, 1)) return;
    SelfUpdateCheckContext* ctx = new SelfUpdateCheckContext{window, manual};
    HANDLE thread = CreateThread(NULL, 0, SelfUpdateCheckThread, ctx, 0, NULL);
    if (thread) {
        CloseHandle(thread);
    } else {
        delete ctx;
        InterlockedExchange(&g_SelfUpdateCheckRunning, 0);
    }
}

struct SelfUpdateDownloadContext {
    HWND window;
    ReleaseInfo release;
};

static DWORD WINAPI SelfUpdateDownloadThread(LPVOID parameter) {
    std::unique_ptr<SelfUpdateDownloadContext> context(static_cast<SelfUpdateDownloadContext*>(parameter));
    std::wstring label = L"LunaBox " + context->release.tagName;
    std::wstring currentVer = CurrentClientVersion();
    std::wstring headers = L"User-Agent: LunaBox/" + currentVer + L"\r\n";

    wchar_t temp[MAX_PATH] = L"";
    DWORD tempLen = GetTempPathW(ARRAYSIZE(temp), temp);
    if (!tempLen || tempLen >= ARRAYSIZE(temp)) {
        PostInstallStage(context->window, 1, 1, label, l10n::Tr(STR_STAGE_FAILED),
                         label + L": " + l10n::Tr(STR_FAILTMPFIND), true);
        InterlockedExchange(&g_InstallInProgress, 0);
        PostMessageW(context->window, WM_INSTALL_COMPLETE, 0, 0);
        return 0;
    }

    std::wstring dir = std::wstring(temp) + L"LunaBox";
    CreateDirectories(dir);
    std::wstring updatePath = dir + L"\\lunabox_update.exe";
    DeleteFileW(updatePath.c_str());

    PostInstallStage(context->window, 1, 1, label, l10n::Tr(STR_STAGE_DOWNLOADING),
                     label + L": " + l10n::Tr(STR_STAGE_DOWNLOADING));
    DWORD now = GetTickCount();
    InstallDownloadTracker tracker{context->window, 1, 1, label, 0, 0, now, now, 0.0, false};
    bool downloaded = lunacompanion::HttpsDownload(context->release.downloadUrl, updatePath, headers,
                                                   InstallDownloadCallback, &tracker);
    bool cancelled = InterlockedExchangeAdd(&g_InstallCancelRequested, 0) != 0;
    if (!downloaded || cancelled) {
        DeleteFileW(updatePath.c_str());
        std::wstring status = cancelled ? l10n::Tr(STR_STAGE_CANCELLED) : l10n::Tr(STR_STAGE_FAILED);
        PostInstallStage(context->window, 1, 1, label, status, label + L": " + status, true);
        InterlockedExchange(&g_InstallInProgress, 0);
        PostMessageW(context->window, WM_INSTALL_COMPLETE, 0, 0);
        return 0;
    }

    PostInstallStage(context->window, 1, 1, label, l10n::Tr(STR_STAGE_VERIFYING),
                     label + L": " + l10n::Tr(STR_STAGE_VERIFYING));
    bool verified = (DownloadedExtension(updatePath) == L".exe");
    if (verified && !context->release.sha256Url.empty()) {
        std::wstring shaText;
        if (lunacompanion::HttpsFetch(context->release.sha256Url, headers, shaText)) {
            std::wstring expectedHex = ExtractSha256Token(shaText);
            std::wstring actualHex;
            if (!expectedHex.empty()) {
                verified = lunacompanion::FileSha256Hex(updatePath, actualHex) &&
                           EqualsIgnoreCase(expectedHex, actualHex);
            }
        }
    }

    if (!verified) {
        DeleteFileW(updatePath.c_str());
        PostInstallStage(context->window, 1, 1, label, l10n::Tr(STR_STAGE_FAILED),
                         l10n::Tr(STR_UPDATE_VERIFY_FAILED), true);
        InterlockedExchange(&g_InstallInProgress, 0);
        PostMessageW(context->window, WM_INSTALL_COMPLETE, 0, 0);
        return 0;
    }

    PostInstallStage(context->window, 1, 1, label, l10n::Tr(STR_STAGE_APPLYING_UPDATE),
                     label + L": " + l10n::Tr(STR_STAGE_APPLYING_UPDATE));
    InterlockedExchange(&g_InstallInProgress, 0);
    PostMessageW(context->window, WM_SELF_UPDATE_READY, 0,
                 reinterpret_cast<LPARAM>(new std::wstring(updatePath)));
    return 0;
}

static void StartSelfUpdateDownload(HWND window, const ReleaseInfo& release) {
    if (InterlockedExchange(&g_InstallInProgress, 1)) return;
    InterlockedExchange(&g_InstallCancelRequested, 0);
    ShowInstallProgressWindow(window, true);
    SelfUpdateDownloadContext* ctx = new SelfUpdateDownloadContext{window, release};
    HANDLE thread = CreateThread(NULL, 0, SelfUpdateDownloadThread, ctx, 0, NULL);
    if (thread) {
        CloseHandle(thread);
        UpdateStatusProgress();
    } else {
        delete ctx;
        InterlockedExchange(&g_InstallInProgress, 0);
    }
}

struct RtfStreamState {
    const char* data;
    size_t size;
    size_t offset;
};

static DWORD CALLBACK RtfStreamInCallback(DWORD_PTR dwCookie, LPBYTE pbBuff, LONG cb, LONG* pcb) {
    RtfStreamState* state = reinterpret_cast<RtfStreamState*>(dwCookie);
    if (!state || state->offset >= state->size) {
        if (pcb) *pcb = 0;
        return 0;
    }
    size_t remaining = state->size - state->offset;
    size_t toCopy = (size_t)cb < remaining ? (size_t)cb : remaining;
    memcpy(pbBuff, state->data + state->offset, toCopy);
    state->offset += toCopy;
    if (pcb) *pcb = (LONG)toCopy;
    return 0;
}

static void SetDetailsDescriptionMarkdown(const std::wstring& markdown, bool allowMarkdown = true) {
    if (!g_DetailsDescription) return;
    std::wstring body = markdown;
    if (body.empty()) body = l10n::Tr(STR_NO_DESCRIPTION);
    if (body.size() > 4096) body = body.substr(0, 4096) + L"...";

    std::wstring prefix = ExtractLabelPrefix(l10n::Tr(STR_DESCRIPTION_LABEL));
    g_DetailsDescriptionPlain = prefix + (allowMarkdown ? MarkdownToPlainText(body, false) : body);
    g_DetailsDescriptionLinks.clear();

    if (g_DetailsDescriptionIsRichEdit) {
        std::string rtf;
        if (allowMarkdown) {
            rtf = MarkdownToRtf(prefix, body, 18, &g_DetailsDescriptionLinks);
        } else {
            rtf = "{\\rtf1\\ansi\\ansicpg1251\\deff0"
                  "{\\fonttbl{\\f0\\fswiss\\fcharset0 Tahoma;}}"
                  "{\\colortbl;\\red0\\green0\\blue0;}"
                  "\\viewkind4\\uc1\\pard\\f0\\fs18\\cf1 ";
            AppendRtfEscaped(rtf, g_DetailsDescriptionPlain);
            rtf += "}";
        }
        RtfStreamState state{rtf.data(), rtf.size(), 0};
        EDITSTREAM es;
        ZeroMemory(&es, sizeof(es));
        es.dwCookie = reinterpret_cast<DWORD_PTR>(&state);
        es.pfnCallback = RtfStreamInCallback;
        SendMessageW(g_DetailsDescription, EM_STREAMIN, SF_RTF, reinterpret_cast<LPARAM>(&es));
        SendMessageW(g_DetailsDescription, EM_SETSEL, 0, 0);
        SendMessageW(g_DetailsDescription, EM_SCROLLCARET, 0, 0);
    } else {
        SetWindowTextW(g_DetailsDescription, g_DetailsDescriptionPlain.c_str());
    }
}

struct AppDistributionsMessage {
    int appId;
    LONG generation;
    std::vector<DistributionInfo> dists;
};

struct AppDistributionsLoadContext {
    HWND window;
    int appId;
    LONG generation;
};

static DWORD WINAPI AppDistributionsLoadThread(LPVOID parameter) {
    std::unique_ptr<AppDistributionsLoadContext> context(
        static_cast<AppDistributionsLoadContext*>(parameter));
    WCHAR url[256];
    wsprintfW(url, API_URL L"/v3/apps/%d/distributions/?limit=100", context->appId);
    std::wstring response;
    std::vector<DistributionInfo> dists;
    if (FetchText(url, response) && !response.empty()) {
        dists = ParseDistributions(response);
    }
    AppDistributionsMessage* msg = new AppDistributionsMessage{
        context->appId, context->generation, std::move(dists)};
    if (!PostMessageW(context->window, WM_APP_DISTRIBUTIONS_LOADED, 0,
                      reinterpret_cast<LPARAM>(msg))) {
        delete msg;
    }
    return 0;
}

static void StartAppDistributionsLoad(HWND window, int appId) {
    if (!window || appId <= 0) return;
    LONG gen = InterlockedIncrement(&g_DistFetchGeneration);
    AppDistributionsLoadContext* ctx = new AppDistributionsLoadContext{window, appId, gen};
    HANDLE thread = CreateThread(NULL, 0, AppDistributionsLoadThread, ctx, 0, NULL);
    if (thread) CloseHandle(thread);
    else delete ctx;
}

static void SyncSelectedDistributionToUi(int appId, const DistributionInfo& chosen) {
    g_SelectedDistributionIds[appId] = chosen.id;
    g_AppVersions[appId] = chosen.version;
    for (AppRow& app : g_Apps) {
        if (app.id == appId) {
            app.version = chosen.version;
            break;
        }
    }
    std::map<int, AppRow>::iterator metaIt = g_SelectedAppMetadata.find(appId);
    if (metaIt != g_SelectedAppMetadata.end()) {
        metaIt->second.version = chosen.version;
        if (IsAppSelected(appId))
            SaveSelectedAppMetadata(metaIt->second);
    } else if (IsAppSelected(appId)) {
        AppRow row = {};
        row.id = appId;
        for (const AppRow& a : g_Apps) {
            if (a.id == appId) { row = a; break; }
        }
        row.version = chosen.version;
        g_SelectedAppMetadata[appId] = row;
        SaveSelectedAppMetadata(row);
    }
    if (g_ListViewHandle &&
        (g_AppListMode == AppListMode_Available || g_AppListMode == AppListMode_SelectedForInstall)) {
        std::map<int, INT>::const_iterator rowIt = g_AppRowIndex.find(appId);
        if (rowIt != g_AppRowIndex.end()) {
            ListView_SetItemText(g_ListViewHandle, rowIt->second, 1,
                                 const_cast<PWSTR>(chosen.version.c_str()));
        }
    }
}

static void ApplyDetailsDistributions(int appId, const std::vector<DistributionInfo>& allDists) {
    if (appId != g_DetailsAppId || !g_DetailsVersionCombo || !g_DetailsVisible) return;
    std::wstring platform = ActivePlatformCode();
    std::vector<DistributionInfo> filtered = FilterDistributionsForPlatform(allDists, platform);
    if (filtered.size() <= 1) {
        g_DetailsHasVersionCombo = false;
        g_DetailsDistributions.clear();
        ShowWindow(g_DetailsVersionCombo, SW_HIDE);
        if (filtered.size() == 1 && !filtered[0].version.empty()) {
            WCHAR Details[256] = L"";
            wsprintfW(Details, l10n::Tr(STR_VERSION_LABEL), filtered[0].version.c_str());
            SetWindowTextW(g_DetailsVersion, Details);
        }
        Reposition(g_WindowHandle);
        return;
    }

    g_DetailsDistributions = std::move(filtered);
    g_DetailsHasVersionCombo = true;

    std::wstring prefix = ExtractLabelPrefix(l10n::Tr(STR_VERSION_LABEL));
    while (!prefix.empty() && prefix.back() == L' ') prefix.pop_back();
    SetWindowTextW(g_DetailsVersion, prefix.c_str());

    g_SyncingVersionCombo = true;
    SendMessageW(g_DetailsVersionCombo, CB_RESETCONTENT, 0, 0);
    bool showPlatform = platform.empty();
    for (size_t i = 0; i < g_DetailsDistributions.size(); ++i) {
        std::wstring typeLabel = DistributionTypeLabel(g_DetailsDistributions[i].manifestType, true);
        std::wstring label = FormatDistributionComboLabel(
            g_DetailsDistributions[i], typeLabel, showPlatform);
        SendMessageW(g_DetailsVersionCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    int selectIdx = 0;
    std::map<int, int>::const_iterator savedIt = g_SelectedDistributionIds.find(appId);
    if (savedIt != g_SelectedDistributionIds.end()) {
        int found = FindDistributionIndexById(g_DetailsDistributions, savedIt->second);
        if (found >= 0) selectIdx = found;
    }
    SendMessageW(g_DetailsVersionCombo, CB_SETCURSEL, (WPARAM)selectIdx, 0);
    g_SyncingVersionCombo = false;

    Reposition(g_WindowHandle);
}

struct DistPickerDialogState {
    ChooseDistributionRequest* req;
    HWND list;
    HWND label;
    HWND installBtn;
    HWND cancelBtn;
    HFONT font;
    bool confirmed;
    bool closed;
};

static DistPickerDialogState* g_DistPickerState = NULL;

static LRESULT CALLBACK DistPickerWindowProc(HWND window, UINT message,
                                             WPARAM wParam, LPARAM lParam) {
    DistPickerDialogState* st = g_DistPickerState;
    switch (message) {
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK && st && !st->closed) {
                INT sel = ListView_GetNextItem(st->list, -1, LVNI_SELECTED);
                if (sel < 0) sel = 0;
                if (sel >= 0 && sel < (INT)st->req->options.size()) {
                    st->req->chosenDistId = st->req->options[(size_t)sel].id;
                    st->req->cancelled = false;
                    st->confirmed = true;
                }
                st->closed = true;
                DestroyWindow(window);
                return 0;
            }
            if (LOWORD(wParam) == IDCANCEL && st && !st->closed) {
                st->req->cancelled = true;
                st->closed = true;
                DestroyWindow(window);
                return 0;
            }
            break;
        case WM_NOTIFY:
            if (st && lParam) {
                LPNMHDR hdr = reinterpret_cast<LPNMHDR>(lParam);
                if (hdr->hwndFrom == st->list &&
                    (hdr->code == LVN_ITEMACTIVATE || hdr->code == NM_DBLCLK)) {
                    PostMessageW(window, WM_COMMAND, IDOK, 0);
                    return 0;
                }
            }
            break;
        case WM_CLOSE:
            if (st && !st->closed) {
                st->req->cancelled = true;
                st->closed = true;
            }
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            if (st) st->closed = true;
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

static void ShowDistributionPickerDialog(HWND owner, ChooseDistributionRequest& req) {
    if (req.options.empty()) return;
    static bool registered = false;
    const wchar_t* className = L"LunaBoxDistPicker";
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = DistPickerWindowProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = className;
        registered = RegisterClassW(&wc) != 0;
    }
    if (!registered) {
        req.chosenDistId = req.options[0].id;
        req.cancelled = false;
        return;
    }

    int dlgW = ScaleDpi(500);
    int dlgH = ScaleDpi(320);
    int x = CW_USEDEFAULT;
    int y = CW_USEDEFAULT;
    RECT ownerRect;
    if (owner && GetWindowRect(owner, &ownerRect)) {
        x = ownerRect.left + ((ownerRect.right - ownerRect.left) - dlgW) / 2;
        y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - dlgH) / 2;
    }

    WCHAR title[320];
    wsprintfW(title, l10n::Tr(STR_CHOOSE_DISTRIBUTION_TITLE), req.appName.c_str());

    DistPickerDialogState state = {};
    state.req = &req;
    state.font = CreateUIFont(15);
    g_DistPickerState = &state;

    bool reenableMain = (g_WindowHandle && g_WindowHandle != owner && IsWindowEnabled(g_WindowHandle));
    bool reenableInst = (g_InstallDialog && g_InstallDialog != owner && IsWindowEnabled(g_InstallDialog));
    bool reenableOwner = (owner && IsWindowEnabled(owner));
    if (reenableMain) EnableWindow(g_WindowHandle, FALSE);
    if (reenableInst) EnableWindow(g_InstallDialog, FALSE);
    if (reenableOwner) EnableWindow(owner, FALSE);

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, className, title,
        WS_CAPTION | WS_SYSMENU,
        x, y, dlgW, dlgH,
        owner, NULL, GetModuleHandleW(NULL), NULL);

    if (!dlg) {
        if (reenableOwner) EnableWindow(owner, TRUE);
        if (reenableInst) EnableWindow(g_InstallDialog, TRUE);
        if (reenableMain) EnableWindow(g_WindowHandle, TRUE);
        if (state.font) DeleteObject(state.font);
        g_DistPickerState = NULL;
        req.chosenDistId = req.options[0].id;
        req.cancelled = false;
        return;
    }

    RECT client;
    GetClientRect(dlg, &client);
    int margin = ScaleDpi(12);
    int innerW = (client.right - client.left) - margin * 2;
    int innerH = (client.bottom - client.top) - margin * 2;

    WCHAR prompt[512];
    wsprintfW(prompt, l10n::Tr(STR_CHOOSE_DISTRIBUTION_PROMPT), req.appName.c_str());
    state.label = CreateWindowExW(
        0, L"STATIC", prompt,
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
        margin, margin, innerW, ScaleDpi(34),
        dlg, NULL, GetModuleHandleW(NULL), NULL);

    int btnW = ScaleDpi(100);
    int btnH = ScaleDpi(26);
    int btnY = client.bottom - margin - btnH;
    int listY = margin + ScaleDpi(38);
    int listH = btnY - listY - ScaleDpi(10);
    if (listH < ScaleDpi(90)) listH = ScaleDpi(90);

    state.list = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        margin, listY, innerW, listH,
        dlg, (HMENU)3001, GetModuleHandleW(NULL), NULL);
    ListView_SetExtendedListViewStyle(state.list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

    const wchar_t* colNames[] = {
        l10n::Tr(STR_COL_VERSION),
        l10n::Tr(STR_COL_TYPE),
        l10n::Tr(STR_COL_PLATFORM),
        l10n::Tr(STR_COL_PUBLISHED)
    };
    INT colWidths[] = {
        ScaleDpi(165), ScaleDpi(95), ScaleDpi(110), ScaleDpi(90)
    };
    for (int c = 0; c < 4; ++c) {
        LVCOLUMNW col = {};
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        col.pszText = const_cast<PWSTR>(colNames[c]);
        col.cx = colWidths[c];
        col.iSubItem = c;
        ListView_InsertColumn(state.list, c, &col);
    }

    int defaultIdx = FindDistributionIndexById(req.options, req.defaultDistId);
    if (defaultIdx < 0) defaultIdx = 0;

    for (INT i = 0; i < (INT)req.options.size(); ++i) {
        const DistributionInfo& d = req.options[(size_t)i];
        std::wstring verText = d.version.empty() ? l10n::Tr(STR_UNKNOWN) : d.version;
        std::wstring typeText = DistributionTypeLabel(d.manifestType, false);
        std::wstring platText = d.platformLabel.empty() ? l10n::Tr(STR_UNKNOWN) : d.platformLabel;
        std::wstring pubText = d.published;

        LVITEMW item = {};
        item.mask = LVIF_TEXT | LVIF_STATE;
        item.iItem = i;
        item.pszText = const_cast<PWSTR>(verText.c_str());
        if (i == defaultIdx) {
            item.state = LVIS_SELECTED | LVIS_FOCUSED;
            item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
        }
        ListView_InsertItem(state.list, &item);
        ListView_SetItemText(state.list, i, 1, const_cast<PWSTR>(typeText.c_str()));
        ListView_SetItemText(state.list, i, 2, const_cast<PWSTR>(platText.c_str()));
        ListView_SetItemText(state.list, i, 3, const_cast<PWSTR>(pubText.c_str()));
    }
    ListView_EnsureVisible(state.list, defaultIdx, FALSE);

    state.installBtn = CreateWindowExW(
        0, L"BUTTON", l10n::Tr(STR_INSTALL),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        client.right - margin - btnW * 2 - ScaleDpi(8), btnY, btnW, btnH,
        dlg, (HMENU)IDOK, GetModuleHandleW(NULL), NULL);
    state.cancelBtn = CreateWindowExW(
        0, L"BUTTON", l10n::Tr(STR_CANCEL),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        client.right - margin - btnW, btnY, btnW, btnH,
        dlg, (HMENU)IDCANCEL, GetModuleHandleW(NULL), NULL);
    (void)innerH;

    if (state.font) {
        SendMessageW(state.label, WM_SETFONT, (WPARAM)state.font, TRUE);
        SendMessageW(state.list, WM_SETFONT, (WPARAM)state.font, TRUE);
        SendMessageW(state.installBtn, WM_SETFONT, (WPARAM)state.font, TRUE);
        SendMessageW(state.cancelBtn, WM_SETFONT, (WPARAM)state.font, TRUE);
    }

    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);
    SetFocus(state.list);

    MSG msg;
    while (!state.closed && GetMessageW(&msg, NULL, 0, 0)) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (reenableOwner) EnableWindow(owner, TRUE);
    if (reenableInst) EnableWindow(g_InstallDialog, TRUE);
    if (reenableMain) EnableWindow(g_WindowHandle, TRUE);
    if (owner) SetActiveWindow(owner);
    if (IsWindow(dlg)) DestroyWindow(dlg);
    if (state.font) DeleteObject(state.font);
    g_DistPickerState = NULL;
}

static LRESULT CALLBACK DetailsContainerProc(HWND window, UINT message,
                                             WPARAM wParam, LPARAM lParam) {
    if (message == WM_COMMAND &&
        LOWORD(wParam) == COMBO_DETAILS_VERSION &&
        HIWORD(wParam) == CBN_SELCHANGE &&
        !g_SyncingVersionCombo &&
        g_DetailsAppId > 0) {
        LRESULT sel = SendMessageW(g_DetailsVersionCombo, CB_GETCURSEL, 0, 0);
        if (sel >= 0 && (size_t)sel < g_DetailsDistributions.size()) {
            const DistributionInfo& chosen = g_DetailsDistributions[(size_t)sel];
            SyncSelectedDistributionToUi(g_DetailsAppId, chosen);
        }
        return 0;
    }
    if (message == WM_NOTIFY) {
        LPNMHDR hdr = reinterpret_cast<LPNMHDR>(lParam);
        if (hdr && hdr->hwndFrom == g_DetailsDescription && hdr->code == EN_LINK) {
            ENLINK* link = reinterpret_cast<ENLINK*>(lParam);
            if (link->msg == WM_LBUTTONUP && link->chrg.cpMax > link->chrg.cpMin) {
                LONG len = link->chrg.cpMax - link->chrg.cpMin;
                if (len > 0 && len < 2048) {
                    std::wstring text((size_t)len + 1, L'\0');
                    TEXTRANGEW tr;
                    tr.chrg = link->chrg;
                    tr.lpstrText = &text[0];
                    LRESULT got = SendMessageW(g_DetailsDescription, EM_GETTEXTRANGE, 0,
                                               reinterpret_cast<LPARAM>(&tr));
                    if (got > 0) {
                        text.resize((size_t)got);
                        std::wstring targetUrl;
                        if (IsSafeWebUrl(text)) {
                            targetUrl = text;
                        } else {
                            for (const MarkdownLink& item : g_DetailsDescriptionLinks) {
                                if ((item.label == text || text.find(item.url) != std::wstring::npos) &&
                                    IsSafeWebUrl(item.url)) {
                                    targetUrl = item.url;
                                    break;
                                }
                            }
                        }
                        if (!targetUrl.empty()) {
                            ShellExecuteW(g_WindowHandle, L"open", targetUrl.c_str(),
                                          NULL, NULL, SW_SHOWNORMAL);
                        }
                    }
                }
            }
            return 0;
        }
    }
    return CallWindowProcW(g_OriginalDetailsProc, window, message, wParam, lParam);
}

static void UpdateInstalledDetails() {
    g_DetailsAppId = 0;
    g_DetailsHasVersionCombo = false;
    g_DetailsDistributions.clear();
    if (g_DetailsVersionCombo) ShowWindow(g_DetailsVersionCombo, SW_HIDE);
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
    SetDetailsDescriptionMarkdown(publisher, false);

    if (g_DetailsAppIconBitmap) {
        DeleteObject(g_DetailsAppIconBitmap);
        g_DetailsAppIconBitmap = NULL;
    }
    g_DetailsAppIconBitmap = InstalledAppIconBitmap(*app, ScaleDpi(48), ScaleDpi(48));
    if (!g_DetailsAppIconBitmap)
        g_DetailsAppIconBitmap = CreatePlaceholderBitmap(ScaleDpi(48), ScaleDpi(48));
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
    LONG generation = InterlockedIncrement(&g_CatalogGeneration);
    InterlockedIncrement(&g_GeneralAppsLoadCount);
    WCHAR query[256] = L"";
    if (g_EditCtl) {
        GetWindowTextW(g_EditCtl, query, ARRAYSIZE(query));
    }
    std::wstring key = query;
    std::wstring platform = ActivePlatformCode();
    if (DataSessionEnabled() && !forceRefresh) {
        std::map<std::wstring, std::vector<AppRow>>::const_iterator cached = g_SearchCatalogs.find(key);
        if (cached != g_SearchCatalogs.end()) {
            int total = (int)cached->second.size();
            PostMessageW(WindowHandle, WM_APPS_LOADED, 0,
                         reinterpret_cast<LPARAM>(new AppsLoadedMessage{
                             cached->second, true, key, platform, generation, total}));
            return;
        }
    }
    SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_LOADING_APPS));
    LoadAppsContext* context = new LoadAppsContext{WindowHandle, key, platform, forceRefresh, generation};
    HANDLE thread = CreateThread(NULL, 0, LoadAppsThread, context, 0, NULL);
    if (thread) {
        CloseHandle(thread);
        UpdateStatusProgress();
    } else {
        delete context;
        InterlockedDecrement(&g_GeneralAppsLoadCount);
        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_UNABLE_START_REQUEST));
        UpdateStatusProgress();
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

static INT WINAPI MeasureDescriptionHeight(HWND Control, INT Width, INT MinimumHeight) {
    HDC Dc = GetDC(Control);
    if (!Dc) return MinimumHeight;

    HFONT Font = (HFONT)SendMessageW(g_DetailsName ? g_DetailsName : Control, WM_GETFONT, 0, 0);
    HGDIOBJ PreviousFont = Font ? SelectObject(Dc, Font) : NULL;
    INT innerWidth = Width > ScaleDpi(24) ? (Width - ScaleDpi(24)) : Width;
    RECT TextRect = {0, 0, innerWidth, 0};
    const std::wstring& text = g_DetailsDescriptionPlain;
    if (!text.empty()) {
        DrawTextW(Dc, text.c_str(), (int)text.size(), &TextRect,
                  DT_CALCRECT | DT_NOPREFIX | DT_WORDBREAK);
    }

    if (PreviousFont) SelectObject(Dc, PreviousFont);
    ReleaseDC(Control, Dc);
    INT measured = TextRect.bottom + ScaleDpi(12);
    return (measured > MinimumHeight) ? measured : MinimumHeight;
}

static VOID WINAPI UpdateDetails() {
    if (g_AppListMode == AppListMode_InstalledInSystem ||
        g_AppListMode == AppListMode_InstalledViaLuna) {
        UpdateInstalledDetails();
        return;
    }
    INT SelectedIndex = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_SELECTED);
    if (SelectedIndex < 0)
        SelectedIndex = ListView_GetNextItem(g_ListViewHandle, -1, LVNI_FOCUSED);

    if (SelectedIndex < 0) {
        if (!g_DetailsVisible && g_ScreenshotRequestedAppId == 0)
            return;
        g_DetailsAppId = 0;
        g_DetailsHasVersionCombo = false;
        g_DetailsDistributions.clear();
        if (g_DetailsVersionCombo) ShowWindow(g_DetailsVersionCombo, SW_HIDE);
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
    int appId = (int)SelectedItem.lParam;
    const AppRow* foundApp = NULL;
    for (const AppRow& app : g_Apps) {
        if (app.id == appId) {
            foundApp = &app;
            break;
        }
    }
    if (!foundApp) {
        std::map<int, AppRow>::const_iterator metaIt = g_SelectedAppMetadata.find(appId);
        if (metaIt != g_SelectedAppMetadata.end())
            foundApp = &metaIt->second;
    }

    std::wstring FullDescription;
    if (foundApp) {
        FullDescription = foundApp->description;
        if (g_DetailsAppIconBitmap) {
            DeleteObject(g_DetailsAppIconBitmap);
            g_DetailsAppIconBitmap = NULL;
        }
        g_DetailsAppIconBitmap = LoadScaledBitmap(foundApp->iconPath, ScaleDpi(48), ScaleDpi(48));
        if (g_DetailsAppIconBitmap)
            SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                         (LPARAM)g_DetailsAppIconBitmap);
        else {
            g_DetailsAppIconBitmap = CreatePlaceholderBitmap(ScaleDpi(48), ScaleDpi(48));
            SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                         (LPARAM)g_DetailsAppIconBitmap);
        }
        InterlockedExchange(&g_PriorityIconAppId, foundApp->id);
        if (g_ScreenshotRequestedAppId != foundApp->id) {
            g_ScreenshotRequestedAppId = foundApp->id;
            g_ScreenshotIndex = 0;
            ClearScreenshot();
            if (!foundApp->screenshotUrls.empty())
                StartScreenshotLoad(g_WindowHandle, foundApp->id, g_ScreenshotIndex, foundApp->screenshotUrls[0]);
        }
    }

    wsprintfW(Details, l10n::Tr(STR_NAME_LABEL), Name);
    SetWindowTextW(g_DetailsName, Details);
    wsprintfW(Details, l10n::Tr(STR_VERSION_LABEL), Version[0] ? Version : l10n::Tr(STR_UNKNOWN));
    SetWindowTextW(g_DetailsVersion, Details);
    SetDetailsDescriptionMarkdown(FullDescription, true);

    g_DetailsAppId = appId;
    g_DetailsHasVersionCombo = false;
    g_DetailsDistributions.clear();
    if (g_DetailsVersionCombo) ShowWindow(g_DetailsVersionCombo, SW_HIDE);

    g_DetailsVisible = TRUE;
    ShowWindow(g_DetailsHandle, SW_SHOW);
    SetWindowTextW(g_DetailsExpandButton, g_DetailsExpanded ? L"v" : L"^");
    InvalidateRect(g_DetailsHandle, NULL, TRUE);

    std::map<int, std::vector<DistributionInfo>>::const_iterator cachedDists =
        g_AppDistributionsCache.find(appId);
    if (cachedDists != g_AppDistributionsCache.end()) {
        ApplyDetailsDistributions(appId, cachedDists->second);
    } else {
        Reposition(g_WindowHandle);
        if (appId > 0)
            StartAppDistributionsLoad(g_WindowHandle, appId);
    }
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

    g_hAppImageList = ImageList_Create(ScaleDpi(32), ScaleDpi(32), ILC_COLOR32 | ILC_MASK, 1, 16);
    ImageList_AddIcon(g_hAppImageList,
                      LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
    ListView_SetImageList(ListView, g_hAppImageList, LVSIL_SMALL);

    INT RowHeight = ScaleDpi(32);

    INT CheckSize = ScaleDpi(16);
    if (CheckSize > RowHeight) CheckSize = RowHeight;
    HTHEME Theme = OpenThemeData(ListView, L"BUTTON");

    HIMAGELIST StateImageList = ImageList_Create(CheckSize, RowHeight, ILC_COLOR24 | ILC_MASK, 2, 0);
    if (StateImageList) {
        HDC ScreenDc = GetDC(NULL);
        HDC MemoryDc = CreateCompatibleDC(ScreenDc);
        HBITMAP Bitmap = CreateCompatibleBitmap(ScreenDc, CheckSize * 2, RowHeight);
        HBITMAP OldBitmap = (HBITMAP)SelectObject(MemoryDc, Bitmap);

        COLORREF Background = ListView_GetBkColor(ListView);
        if (Background == CLR_NONE) Background = GetSysColor(COLOR_WINDOW);
        HBRUSH BackgroundBrush = CreateSolidBrush(Background);
        RECT All = { 0, 0, CheckSize * 2, RowHeight };
        FillRect(MemoryDc, &All, BackgroundBrush);
        DeleteObject(BackgroundBrush);

        INT CheckY = (RowHeight - CheckSize) / 2;
        for (INT State = 0; State < 2; ++State) {
            RECT Check = { State * CheckSize, CheckY, (State + 1) * CheckSize, CheckY + CheckSize };
            BOOL Drawn = FALSE;
            if (Theme) {
                Drawn = SUCCEEDED(DrawThemeBackground(
                    Theme, MemoryDc, BP_CHECKBOX,
                    State ? CBS_CHECKEDNORMAL : CBS_UNCHECKEDNORMAL,
                    &Check, NULL));
            }
            if (!Drawn) {
                UINT Flags = DFCS_BUTTONCHECK;
                if (State) Flags |= DFCS_CHECKED;
                DrawFrameControl(MemoryDc, &Check, DFC_BUTTON, Flags);
            }
        }

        SelectObject(MemoryDc, OldBitmap);
        ImageList_AddMasked(StateImageList, Bitmap, Background);
        DeleteObject(Bitmap);
        DeleteDC(MemoryDc);
        ReleaseDC(NULL, ScreenDc);

        HIMAGELIST PreviousStateImages = (HIMAGELIST)SendMessageW(
            ListView, LVM_SETIMAGELIST, (WPARAM)LVSIL_STATE, (LPARAM)StateImageList);
        if (PreviousStateImages && PreviousStateImages != StateImageList)
            ImageList_Destroy(PreviousStateImages);
    }
    if (Theme) CloseThemeData(Theme);

    LVCOLUMN Column;

    Column.mask = LVCF_TEXT | LVCF_WIDTH;
    Column.cx = ScaleDpi(180);
    Column.pszText = (PWSTR)l10n::Tr(STR_COL_NAME);
    ListView_InsertColumn(ListView, 0, &Column);

    Column.mask = LVCF_TEXT | LVCF_WIDTH;
    Column.cx = ScaleDpi(90);
    Column.pszText = (PWSTR)l10n::Tr(STR_COL_VERSION);
    ListView_InsertColumn(ListView, 1, &Column);

    Column.mask = LVCF_TEXT | LVCF_WIDTH;
    Column.cx = ScaleDpi(220);
    Column.pszText = (PWSTR)l10n::Tr(STR_COL_DESCRIPTION);
    ListView_InsertColumn(ListView, 2, &Column);
    SetWindowPos(ListView, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    InvalidateRect(ListView, NULL, TRUE);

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
                                    0, 0, ScaleDpi(48), ScaleDpi(48), DetailsHandle, NULL,
                                    GetModuleHandle(NULL), NULL);
    g_DetailsAppIconBitmap = CreatePlaceholderBitmap(ScaleDpi(48), ScaleDpi(48));
    SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                 (LPARAM)g_DetailsAppIconBitmap);

    g_DetailsName = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD | SS_LEFT | SS_NOPREFIX,
                                    0, 0, ScaleDpi(300), ScaleDpi(24), DetailsHandle, NULL,
                                    GetModuleHandle(NULL), NULL);
    g_DetailsVersion = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD | SS_LEFT | SS_NOPREFIX,
                                        0, 0, ScaleDpi(300), ScaleDpi(24), DetailsHandle, NULL,
                                        GetModuleHandle(NULL), NULL);
    g_DetailsVersionCombo = CreateWindowExW(0, WC_COMBOBOXW, NULL,
                                             WS_CHILD | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                             0, 0, ScaleDpi(240), ScaleDpi(200), DetailsHandle,
                                             (HMENU)COMBO_DETAILS_VERSION, GetModuleHandle(NULL), NULL);
    g_OriginalDetailsProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        DetailsHandle, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(DetailsContainerProc)));

    const wchar_t* richClass = NULL;
    if (!g_RichEditModule) {
        g_RichEditModule = LoadLibraryW(L"msftedit.dll");
        if (g_RichEditModule) richClass = MSFTEDIT_CLASS;
        else {
            g_RichEditModule = LoadLibraryW(L"riched20.dll");
            if (g_RichEditModule) richClass = RICHEDIT_CLASSW;
        }
    } else {
        richClass = GetModuleHandleW(L"msftedit.dll") ? MSFTEDIT_CLASS : RICHEDIT_CLASSW;
    }

    g_DetailsDescription = NULL;
    g_DetailsDescriptionIsRichEdit = false;
    if (richClass) {
        g_DetailsDescription = CreateWindowExW(
            0, richClass, L"",
            WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
            0, 0, ScaleDpi(300), ScaleDpi(40), DetailsHandle, NULL,
            GetModuleHandle(NULL), NULL);
        if (g_DetailsDescription) {
            g_DetailsDescriptionIsRichEdit = true;
            SendMessageW(g_DetailsDescription, EM_SETBKGNDCOLOR, 0, (LPARAM)GetSysColor(COLOR_BTNFACE));
            SendMessageW(g_DetailsDescription, EM_AUTOURLDETECT, TRUE, 0);
            SendMessageW(g_DetailsDescription, EM_SETEVENTMASK, 0, ENM_LINK);
        }
    }
    if (!g_DetailsDescription) {
        g_DetailsDescription = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD | SS_LEFT | SS_NOPREFIX,
                                               0, 0, ScaleDpi(300), ScaleDpi(40), DetailsHandle, NULL,
                                               GetModuleHandle(NULL), NULL);
    }
    g_DetailsScreenshot = CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", l10n::Tr(STR_SCREENSHOT_UNAVAILABLE),
                                          WS_CHILD | WS_CLIPCHILDREN | SS_CENTER | SS_CENTERIMAGE | SS_BITMAP | SS_NOPREFIX,
                                          0, 0, ScaleDpi(180), ScaleDpi(80), DetailsHandle, NULL,
                                          GetModuleHandle(NULL), NULL);
    g_OriginalScreenshotProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        g_DetailsScreenshot, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ScreenshotWindowProc)));
        g_ScreenshotNextButton = CreateWindowExW(0, L"BUTTON", L">",
                                                 WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                                                 0, 0, ScaleDpi(28), ScaleDpi(24), g_DetailsScreenshot,
                                                 (HMENU)BUTTON_SCREENSHOT_NEXT,
                                                 GetModuleHandle(NULL), NULL);
    g_DetailsOpenButton = CreateWindowExW(0, L"BUTTON", l10n::Tr(STR_OPEN_IN_STORE),
                                          WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                                          0, 0, ScaleDpi(180), ScaleDpi(26), WindowHandle,
                                          (HMENU)BUTTON_OPEN_STORE,
                                          GetModuleHandle(NULL), NULL);
    g_DetailsExpandButton = CreateWindowExW(0, L"BUTTON", L"^",
                                            WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                                            0, 0, ScaleDpi(28), ScaleDpi(24), WindowHandle,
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
        0, 0, ScaleDpi(180), ScaleDpi(24),
        WindowHandle,
        (HMENU)BUTTON_SEARCH,
        GetModuleHandleW(NULL),
        NULL
    );
}

HFONT WINAPI CreateUIFont(INT Height) {
    LOGFONTW LogFont;

    ZeroMemory(&LogFont, sizeof(LOGFONTW));

    LogFont.lfHeight = ScaleDpi(Height);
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
    if (IsUserAnAdmin()) {
        AppendMenuW(FileMenu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(FileMenu, MF_STRING, BUTTON_DISABLE_SYSTEMWIDE, L"Disable SystemWide mode");
        g_SystemWideMode = true;
    }
    AppendMenuW(FileMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(FileMenu, MF_STRING, BUTTON_EXIT, l10n::Tr(STR_EXIT));

    AppendMenuW(ViewMenu, MF_STRING, BUTTON_STATUSBAR, l10n::Tr(STR_STATUSBAR));
    CheckMenuItem(ViewMenu, BUTTON_STATUSBAR, MF_BYCOMMAND | MF_CHECKED);

    AppendMenuW(HelpMenu, MF_STRING, BUTTON_CHECK_UPDATES, l10n::Tr(STR_CHECK_UPDATES));
    AppendMenuW(HelpMenu, MF_SEPARATOR, 0, NULL);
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
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | SBARS_SIZEGRIP,
        0, 0, 0, 0,
        WindowHandle,
        (HMENU)105,
        GetModuleHandleW(NULL),
        NULL
    );

    if (!StatusHandle) return NULL;

    INT StatusWidths[3] = {
        ScaleDpi(300), ScaleDpi(480), -1
    };

    SendMessageW(StatusHandle, SB_SETPARTS, 3, (LPARAM)StatusWidths);
    SendMessageW(StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_APPS_COUNT));
    WCHAR selectedText[128];
    wsprintfW(selectedText, L"%s %d", l10n::Tr(STR_APPS_SELECTED), (INT)g_SelectedAppIds.size());
    SendMessageW(StatusHandle, SB_SETTEXTW, 1, (LPARAM)selectedText);

    g_StatusProgress = CreateWindowExW(
        0,
        PROGRESS_CLASSW,
        NULL,
        WS_CHILD | PBS_MARQUEE,
        0, 0, 0, 0,
        StatusHandle,
        (HMENU)106,
        GetModuleHandleW(NULL),
        NULL
    );

    return StatusHandle;
}

static bool StatusBarBusy() {
    return InterlockedExchangeAdd(&g_GeneralAppsLoadCount, 0) > 0 ||
           InterlockedExchangeAdd(&g_InstalledLoadInProgress, 0) ||
           InterlockedExchangeAdd(&g_InstallInProgress, 0) ||
           InterlockedExchangeAdd(&g_CategoriesLoadCount, 0) > 0 ||
           InterlockedExchangeAdd(&g_CategoryAppsLoadCount, 0) > 0 ||
           InterlockedExchangeAdd(&g_IconLoaderActiveThreads, 0) > 0 ||
           InterlockedExchangeAdd(&g_InstalledIconLoaderRunning, 0) ||
           InterlockedExchangeAdd(&g_CategoryIconLoaderRunning, 0);
}

static void UpdateStatusProgress() {
    if (!g_StatusProgress) return;
    bool Busy = StatusBarBusy() && g_StatusHandle && IsWindowVisible(g_StatusHandle);
    if (Busy == g_StatusProgressActive) return;
    g_StatusProgressActive = Busy;
    if (Busy) {
        ShowWindow(g_StatusProgress, SW_SHOW);
        if (!g_StatusProgressDeterminate)
            SetProgressBarMode(g_StatusProgress, false);
    } else {
        g_StatusProgressDeterminate = false;
        LONG_PTR style = GetWindowLongPtrW(g_StatusProgress, GWL_STYLE);
        if ((style & PBS_MARQUEE) == 0)
            SetWindowLongPtrW(g_StatusProgress, GWL_STYLE, style | PBS_MARQUEE);
        SendMessageW(g_StatusProgress, PBM_SETMARQUEE, FALSE, 0);
        ShowWindow(g_StatusProgress, SW_HIDE);
    }
}

static void LayoutStatusProgress() {
    if (!g_StatusProgress || !g_StatusHandle || !IsWindowVisible(g_StatusHandle)) return;
    RECT Part;
    if (!SendMessageW(g_StatusHandle, SB_GETRECT, 2, (LPARAM)&Part)) return;
    INT Pad = ScaleDpi(4);
    INT Grip = IsZoomed(g_WindowHandle) ? 0 : GetSystemMetrics(SM_CXVSCROLL);
    INT Left = Part.left + Pad;
    INT Top = Part.top + Pad;
    INT Right = Part.right - Pad - Grip;
    INT Bottom = Part.bottom - Pad;
    if (Right <= Left || Bottom <= Top) return;
    SetWindowPos(g_StatusProgress, NULL, Left, Top, Right - Left, Bottom - Top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

static VOID WINAPI GuiAddElements(HWND WindowHandle) {
    INITCOMMONCONTROLSEX InitComms;
    InitComms.dwSize = sizeof(InitComms);
    InitComms.dwICC = ICC_TREEVIEW_CLASSES | ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES |
                      ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&InitComms);
    
    AddMenuBar(WindowHandle);

    g_TreeHandle = AddTreeView(WindowHandle);

    ApplyIconList(g_TreeHandle);

    HFONT UiFont = CreateUIFont(15);
    HFONT TreeFont = CreateUIFont(15);

    SendMessageW(g_TreeHandle, WM_SETFONT, (WPARAM)TreeFont, TRUE);
    TreeView_SetItemHeight(g_TreeHandle, ScaleDpi(22));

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
    LoadSelectedAppIds();
    SetSelectedToolbarState();
    SendMessageW(g_ListViewHandle, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_DetailsName, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_DetailsVersion, WM_SETFONT, (WPARAM)UiFont, TRUE);
    SendMessageW(g_DetailsVersionCombo, WM_SETFONT, (WPARAM)UiFont, TRUE);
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
    StartSelfUpdateCheck(WindowHandle, false);
}

static VOID WINAPI Reposition(HWND WindowHandle) {
    RECT Rect;
    GetClientRect(WindowHandle, &Rect);

    DWORD Width = Rect.right,
          Height = Rect.bottom;

    DWORD SplitterSz = ScaleDpi(4);
    DWORD ToolbarHeight = ScaleDpi(36);
    DWORD DetailsGap = ScaleDpi(6);

    DWORD EditWidth = ScaleDpi(140),
        EditHeight = ScaleDpi(24),
        EditMargin = ScaleDpi(8);

    DWORD MinTree = ScaleDpi(120),
        MinRight = ScaleDpi(280);

    DWORD StatusHeight = 0;

    if (g_StatusHandle && IsWindowVisible(g_StatusHandle)) {
        SendMessageW(g_StatusHandle, WM_SIZE, 0, 0);

        INT ProgressZone = ScaleDpi(200);
        if (ProgressZone > (INT)Width / 3) ProgressZone = (INT)Width / 3;
        INT parts[3];
        parts[2] = -1;
        parts[1] = (INT)Width - ProgressZone;
        parts[0] = parts[1] - ScaleDpi(150);
        if (parts[0] < ScaleDpi(160)) parts[0] = ScaleDpi(160);
        if (parts[1] < parts[0] + ScaleDpi(60)) parts[1] = parts[0] + ScaleDpi(60);
        SendMessageW(g_StatusHandle, SB_SETPARTS, 3, (LPARAM)parts);

        RECT StatusRect;
        GetWindowRect(g_StatusHandle, &StatusRect);

        StatusHeight = StatusRect.bottom - StatusRect.top;
        LayoutStatusProgress();
    }

    Height = (Height > StatusHeight) ? (Height - StatusHeight) : 0;

    if (Width < MinTree + SplitterSz + MinRight) Width = MinTree + SplitterSz + MinRight;

    if (g_TreeWidth == 0) g_TreeWidth = ScaleDpi(220);
    DWORD LeftWidth = g_TreeWidth;
    if (LeftWidth < MinTree) LeftWidth = MinTree;
    if (LeftWidth > Width - MinRight - SplitterSz) LeftWidth = Width - MinRight - SplitterSz;

    DWORD RightX = LeftWidth + SplitterSz,
          RightWidth = Width - RightX,
          ContentHeight = (Height > ToolbarHeight) ? (Height - ToolbarHeight) : 0,
            DetailsVisible = g_DetailsVisible;

                INT DetailsX = ScaleDpi(16),
                    DetailsY = ScaleDpi(48),
                    TextWidth = RightWidth - DetailsX - ScaleDpi(62) - ScaleDpi(16);
        if (TextWidth < ScaleDpi(160)) TextWidth = ScaleDpi(160);

        INT DescriptionHeight = MeasureDescriptionHeight(g_DetailsDescription, TextWidth, ScaleDpi(24));
        INT MaxDescHeight = g_DetailsExpanded
            ? (ContentHeight > (DWORD)(DetailsY + ScaleDpi(180))
                   ? (INT)(ContentHeight * 45 / 100)
                   : ScaleDpi(120))
            : (ContentHeight > (DWORD)ScaleDpi(240)
                   ? (INT)(ContentHeight * 35 / 100)
                   : ScaleDpi(80));
        if (MaxDescHeight < ScaleDpi(60)) MaxDescHeight = ScaleDpi(60);
        if (DescriptionHeight > MaxDescHeight) DescriptionHeight = MaxDescHeight;
        DWORD DetailsHeight = DetailsY + ScaleDpi(56) + DescriptionHeight + ScaleDpi(16),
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
        ScreenshotY = DetailsY + ScaleDpi(56) + DescriptionHeight + ScaleDpi(16),
        ScreenshotWidth = RightWidth - DetailsX * 2,
        ScreenshotHeight = DetailsPanelHeight - ScreenshotY - ScaleDpi(16);

    MoveWindow(g_DetailsIcon, DetailsX, DetailsY + ScaleDpi(2), ScaleDpi(48), ScaleDpi(48), TRUE);
    MoveWindow(g_DetailsName, DetailsX + ScaleDpi(62), DetailsY, TextWidth, ScaleDpi(24), TRUE);
    bool showVersionCombo = DetailsVisible && g_DetailsHasVersionCombo &&
                            (g_AppListMode == AppListMode_Available ||
                             g_AppListMode == AppListMode_SelectedForInstall);
    if (showVersionCombo && g_DetailsVersionCombo) {
        INT labelW = ScaleDpi(64);
        HDC dc = GetDC(g_DetailsVersion);
        if (dc) {
            HFONT fnt = (HFONT)SendMessageW(g_DetailsVersion, WM_GETFONT, 0, 0);
            HGDIOBJ prevFnt = fnt ? SelectObject(dc, fnt) : NULL;
            WCHAR lblBuf[128] = L"";
            int lblLen = GetWindowTextW(g_DetailsVersion, lblBuf, ARRAYSIZE(lblBuf));
            SIZE sz = {};
            if (lblLen > 0 && GetTextExtentPoint32W(dc, lblBuf, lblLen, &sz))
                labelW = sz.cx + ScaleDpi(4);
            if (prevFnt) SelectObject(dc, prevFnt);
            ReleaseDC(g_DetailsVersion, dc);
        }
        if (labelW < ScaleDpi(48)) labelW = ScaleDpi(48);
        if (labelW > ScaleDpi(120)) labelW = ScaleDpi(120);
        INT gap = ScaleDpi(6);
        INT comboW = TextWidth - labelW - gap;
        if (comboW > ScaleDpi(320)) comboW = ScaleDpi(320);
        if (comboW < ScaleDpi(120)) comboW = ScaleDpi(120);
        MoveWindow(g_DetailsVersion, DetailsX + ScaleDpi(62), DetailsY + ScaleDpi(28),
                   labelW, ScaleDpi(24), TRUE);
        MoveWindow(g_DetailsVersionCombo, DetailsX + ScaleDpi(62) + labelW + gap,
                   DetailsY + ScaleDpi(25), comboW, ScaleDpi(200), TRUE);
        ShowWindow(g_DetailsVersionCombo, SW_SHOW);
    } else {
        MoveWindow(g_DetailsVersion, DetailsX + ScaleDpi(62), DetailsY + ScaleDpi(28),
                   TextWidth, ScaleDpi(24), TRUE);
        if (g_DetailsVersionCombo) ShowWindow(g_DetailsVersionCombo, SW_HIDE);
    }
    MoveWindow(g_DetailsDescription, DetailsX + ScaleDpi(62), DetailsY + ScaleDpi(56),
               TextWidth, DescriptionHeight, TRUE);
    MoveWindow(g_DetailsOpenButton, RightX + RightWidth - ScaleDpi(40) - ScaleDpi(180) - ScaleDpi(8),
               DetailsTop + ScaleDpi(8),
               ScaleDpi(180), ScaleDpi(26), TRUE);
    MoveWindow(g_DetailsExpandButton, RightX + RightWidth - ScaleDpi(40),
               DetailsTop + ScaleDpi(8), ScaleDpi(28), ScaleDpi(24), TRUE);

    BOOL ShowScreenshot = g_AppListMode == AppListMode_Available && DetailsVisible && g_DetailsExpanded &&
                          ScreenshotWidth >= ScaleDpi(160) && ScreenshotHeight >= ScaleDpi(80);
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
                         ScreenshotWidth - ScaleDpi(36), ScreenshotHeight - ScaleDpi(32),
                         ScaleDpi(28), ScaleDpi(24), SWP_SHOWWINDOW | SWP_NOACTIVATE);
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
                         RightX + RightWidth - ScaleDpi(40) - ScaleDpi(180) - ScaleDpi(8),
                         DetailsTop + ScaleDpi(8),
                         ScaleDpi(180), ScaleDpi(26), SWP_SHOWWINDOW | SWP_NOACTIVATE);
        }
    }

    RedrawWindow(g_DetailsHandle, NULL, NULL,
                 RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    RedrawWindow(g_DetailsExpandButton, NULL, NULL,
                 RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    RedrawWindow(g_DetailsOpenButton, NULL, NULL,
                 RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    RedrawWindow(g_DetailsScreenshot, NULL, NULL,
                 RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);

    INT EditX = RightWidth - EditWidth - EditMargin;
    if (EditX < ScaleDpi(8)) EditX = ScaleDpi(8);

    INT EditY = ((INT)ToolbarHeight - (INT)EditHeight) / 2;
    if (EditY < 0) EditY = 0;

    ShowWindow(g_EditCtl, g_AppListMode == AppListMode_Available ? SW_SHOW : SW_HIDE);
    MoveWindow(g_EditCtl, EditX, ScaleDpi(2), EditWidth, EditHeight, TRUE);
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
        ModifyMenuW(g_HelpMenu, BUTTON_CHECK_UPDATES, MF_BYCOMMAND | MF_STRING, BUTTON_CHECK_UPDATES, l10n::Tr(STR_CHECK_UPDATES));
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
        UpdateSelectedCountStatus();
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
            bool expectedMode = (wParam == 0 && g_AppListMode == AppListMode_InstalledInSystem) ||
                                (wParam != 0 && g_AppListMode == AppListMode_InstalledViaLuna);
            if (!expectedMode) {
                if (g_AppListMode == AppListMode_InstalledInSystem ||
                    g_AppListMode == AppListMode_InstalledViaLuna)
                    StartInstalledAppsLoad(Hwnd, g_AppListMode == AppListMode_InstalledViaLuna);
                UpdateStatusProgress();
                break;
            }
            g_InstalledApps = std::move(*apps);
            SendMessageW(g_ListViewHandle, WM_SETREDRAW, FALSE, 0);
            ListView_DeleteAllItems(g_ListViewHandle);
            ListView_SetItemCount(g_ListViewHandle, (INT)g_InstalledApps.size());
            ImageList_RemoveAll(g_hAppImageList);
            ImageList_AddIcon(g_hAppImageList,
                              LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
            for (INT index = 0; index < (INT)g_InstalledApps.size(); ++index)
                AddInstalledRow(g_ListViewHandle, index, g_InstalledApps[index], 0);
            SendMessageW(g_ListViewHandle, WM_SETREDRAW, TRUE, 0);
            InvalidateRect(g_ListViewHandle, NULL, FALSE);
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
            Reposition(Hwnd);
            UpdateStatusProgress();
            break;
        }

        case WM_INSTALLED_ICON_LOADED: {
            std::unique_ptr<InstalledIconMessage> message(reinterpret_cast<InstalledIconMessage*>(lParam));
              if ((g_AppListMode == AppListMode_InstalledInSystem ||
                  g_AppListMode == AppListMode_InstalledViaLuna) && message->index >= 0 &&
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
                        g_DetailsAppIconBitmap = InstalledAppIconBitmap(g_InstalledApps[message->index], ScaleDpi(48), ScaleDpi(48));
                        if (!g_DetailsAppIconBitmap)
                            g_DetailsAppIconBitmap = CreatePlaceholderBitmap(ScaleDpi(48), ScaleDpi(48));
                        SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                                     (LPARAM)g_DetailsAppIconBitmap);
                    }
                }
            }
            DeleteObject(message->bitmap);
            break;
        }

        case WM_INSTALL_STATUS: {
            std::unique_ptr<std::wstring> status(reinterpret_cast<std::wstring*>(lParam));
            SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)status->c_str());
            break;
        }

        case WM_INSTALL_PROGRESS: {
            std::unique_ptr<InstallProgressUpdate> update(reinterpret_cast<InstallProgressUpdate*>(lParam));
            HandleInstallProgressUpdate(*update);
            break;
        }

        case WM_APP_DISTRIBUTIONS_LOADED: {
            std::unique_ptr<AppDistributionsMessage> msg(
                reinterpret_cast<AppDistributionsMessage*>(lParam));
            if (msg && !msg->dists.empty()) {
                g_AppDistributionsCache[msg->appId] = msg->dists;
                if (msg->appId == g_DetailsAppId && g_DetailsVisible &&
                    (g_AppListMode == AppListMode_Available ||
                     g_AppListMode == AppListMode_SelectedForInstall)) {
                    ApplyDetailsDistributions(msg->appId, msg->dists);
                }
            }
            break;
        }

        case WM_CHOOSE_DISTRIBUTION: {
            ChooseDistributionRequest* req =
                reinterpret_cast<ChooseDistributionRequest*>(lParam);
            if (req) {
                HWND owner = (g_InstallDialog && IsWindowVisible(g_InstallDialog))
                                 ? g_InstallDialog : Hwnd;
                ShowDistributionPickerDialog(owner, *req);
                if (!req->cancelled && req->chosenDistId > 0) {
                    int idx = FindDistributionIndexById(req->options, req->chosenDistId);
                    if (idx >= 0) {
                        SyncSelectedDistributionToUi(req->appId, req->options[(size_t)idx]);
                        if (req->appId == g_DetailsAppId && g_DetailsVisible &&
                            g_DetailsVersionCombo && g_DetailsHasVersionCombo) {
                            int comboIdx = FindDistributionIndexById(g_DetailsDistributions, req->chosenDistId);
                            if (comboIdx >= 0) {
                                g_SyncingVersionCombo = true;
                                SendMessageW(g_DetailsVersionCombo, CB_SETCURSEL, (WPARAM)comboIdx, 0);
                                g_SyncingVersionCombo = false;
                            }
                        }
                    }
                }
            }
            return 0;
        }

        case WM_INSTALL_COMPLETE: {
            g_StatusProgressDeterminate = false;
            if (g_AppListMode == AppListMode_InstalledViaLuna) {
                SetInstalledToolbarState();
                StartInstalledAppsLoad(Hwnd, true);
            } else {
                SetSelectedToolbarState();
            }
            UpdateStatusProgress();
            break;
        }

        case WM_SELF_UPDATE_CHECKED: {
            std::unique_ptr<SelfUpdateCheckResult> result(reinterpret_cast<SelfUpdateCheckResult*>(lParam));
            if (result->ok && result->hasUpdate) {
                WCHAR prompt[512];
                std::wstring currentLabel = L"v" + result->currentVersion;
                wsprintfW(prompt, l10n::Tr(STR_UPDATE_AVAILABLE_PROMPT),
                          result->release.tagName.c_str(), currentLabel.c_str());
                if (MessageBoxW(Hwnd, prompt, l10n::Tr(STR_TITLE),
                                MB_YESNO | MB_ICONINFORMATION) == IDYES) {
                    StartSelfUpdateDownload(Hwnd, result->release);
                }
            } else if (result->manual) {
                if (result->ok) {
                    WCHAR msg[256];
                    std::wstring currentLabel = L"v" + result->currentVersion;
                    wsprintfW(msg, l10n::Tr(STR_UPDATE_UP_TO_DATE), currentLabel.c_str());
                    MessageBoxW(Hwnd, msg, l10n::Tr(STR_TITLE), MB_OK | MB_ICONINFORMATION);
                } else {
                    MessageBoxW(Hwnd, l10n::Tr(STR_UPDATE_CHECK_FAILED), l10n::Tr(STR_TITLE),
                                MB_OK | MB_ICONWARNING);
                }
            }
            break;
        }

        case WM_SELF_UPDATE_READY: {
            std::unique_ptr<std::wstring> updatePath(reinterpret_cast<std::wstring*>(lParam));
            wchar_t currentExe[MAX_PATH] = L"";
            if (GetModuleFileNameW(NULL, currentExe, MAX_PATH) && !updatePath->empty()) {
                std::wstring cmdline = L"\"" + *updatePath + L"\" --updateme \"" +
                                       std::wstring(currentExe) + L"\"";
                STARTUPINFOW si = {};
                si.cb = sizeof(si);
                PROCESS_INFORMATION pi = {};
                if (CreateProcessW(updatePath->c_str(), &cmdline[0], NULL, NULL, FALSE, 0,
                                   NULL, NULL, &si, &pi)) {
                    if (pi.hProcess) CloseHandle(pi.hProcess);
                    if (pi.hThread) CloseHandle(pi.hThread);
                    DestroyWindow(Hwnd);
                    break;
                }
            }
            MessageBoxW(Hwnd, l10n::Tr(STR_UPDATE_FAILED), l10n::Tr(STR_TITLE),
                        MB_OK | MB_ICONERROR);
            break;
        }

        case WM_BACKGROUND_IDLE: {
            UpdateStatusProgress();
            break;
        }

        case WM_APPS_PARTIAL: {
            std::unique_ptr<AppsLoadedMessage> result(reinterpret_cast<AppsLoadedMessage*>(lParam));
            if (result->generation != InterlockedExchangeAdd(&g_CatalogGeneration, 0) ||
                result->platform != ActivePlatformCode() ||
                g_AppListMode != AppListMode_Available) {
                break;
            }
            LONG selectedCategoryId = InterlockedExchangeAdd(&g_SelectedCategoryId, 0);
            if ((wParam != 0 && (LONG)wParam != selectedCategoryId) ||
                (wParam == 0 && selectedCategoryId != 0)) {
                break;
            }
            g_PartialAppsGeneration = result->generation;
            g_Apps = std::move(result->apps);
            g_AppRowIndex.clear();
            g_AppImageIndex.clear();
            for (size_t index = 0; index < g_Apps.size(); ++index) {
                if (g_SelectedDistributionIds.find(g_Apps[index].id) != g_SelectedDistributionIds.end()) {
                    std::map<int, std::wstring>::const_iterator vit = g_AppVersions.find(g_Apps[index].id);
                    if (vit != g_AppVersions.end() && !vit->second.empty())
                        g_Apps[index].version = vit->second;
                } else if (!g_Apps[index].version.empty()) {
                    g_AppVersions[g_Apps[index].id] = g_Apps[index].version;
                }
                g_AppRowIndex[g_Apps[index].id] = (INT)index;
            }
            SendMessageW(g_ListViewHandle, WM_SETREDRAW, FALSE, 0);
            ListView_DeleteAllItems(g_ListViewHandle);
            INT reserveCount = result->totalExpected > (INT)g_Apps.size()
                                   ? result->totalExpected : (INT)g_Apps.size();
            ListView_SetItemCount(g_ListViewHandle, reserveCount);
            ImageList_RemoveAll(g_hAppImageList);
            ImageList_AddIcon(g_hAppImageList,
                              LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
            g_SyncingChecks = true;
            for (INT index = 0; index < (INT)g_Apps.size(); ++index) {
                AddListViewRow(g_ListViewHandle, index, g_Apps[index], 0);
            }
            g_SyncingChecks = false;
            SendMessageW(g_ListViewHandle, WM_SETREDRAW, TRUE, 0);
            InvalidateRect(g_ListViewHandle, NULL, FALSE);
            StartIconLoader(Hwnd);
            WCHAR status[256];
            if (result->totalExpected > (INT)g_Apps.size()) {
                wsprintfW(status, L"%s (%d / %d)",
                          wParam != 0 ? l10n::Tr(STR_LOADING_CATEGORY_APPS) : l10n::Tr(STR_LOADING_APPS),
                          (INT)g_Apps.size(), result->totalExpected);
            } else {
                wsprintfW(status, L"%s (%d)",
                          wParam != 0 ? l10n::Tr(STR_LOADING_CATEGORY_APPS) : l10n::Tr(STR_LOADING_APPS),
                          (INT)g_Apps.size());
            }
            SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)status);
            break;
        }

        case WM_APPS_LOADED: {
            std::unique_ptr<AppsLoadedMessage> result(reinterpret_cast<AppsLoadedMessage*>(lParam));
            if (wParam != 0) {
                if (InterlockedExchangeAdd(&g_CategoryAppsLoadCount, 0) > 0)
                    InterlockedDecrement(&g_CategoryAppsLoadCount);
            } else {
                if (InterlockedExchangeAdd(&g_GeneralAppsLoadCount, 0) > 0)
                    InterlockedDecrement(&g_GeneralAppsLoadCount);
            }
            if (result->generation != InterlockedExchangeAdd(&g_CatalogGeneration, 0) ||
                result->platform != ActivePlatformCode()) {
                UpdateStatusProgress();
                break;
            }
            if (g_AppListMode != AppListMode_Available) {
                UpdateStatusProgress();
                break;
            }
            LONG selectedCategoryId = InterlockedExchangeAdd(&g_SelectedCategoryId, 0);
            if ((wParam != 0 && (LONG)wParam != selectedCategoryId) ||
                (wParam == 0 && selectedCategoryId != 0)) {
                UpdateStatusProgress();
                break;
            }
            if (wParam == 0) {
                if (DataSessionEnabled()) g_SearchCatalogs[result->query] = result->apps;
            } else {
                if (DataSessionEnabled()) g_CategoryCatalogs[(INT)wParam] = result->apps;
            }

            // Check if we already rendered the first page for this exact generation
            bool canAppend = (g_PartialAppsGeneration == result->generation &&
                              !g_Apps.empty() &&
                              result->apps.size() >= g_Apps.size());
            if (canAppend) {
                for (size_t i = 0; i < g_Apps.size(); ++i) {
                    if (g_Apps[i].id != result->apps[i].id) {
                        canAppend = false;
                        break;
                    }
                }
            }
            g_PartialAppsGeneration = 0;

            SendMessageW(g_ListViewHandle, WM_SETREDRAW, FALSE, 0);
            if (canAppend) {
                size_t oldCount = g_Apps.size();
                g_Apps = std::move(result->apps);
                ListView_SetItemCount(g_ListViewHandle, (INT)g_Apps.size());
                g_SyncingChecks = true;
                for (size_t index = oldCount; index < g_Apps.size(); ++index) {
                    if (g_SelectedDistributionIds.find(g_Apps[index].id) != g_SelectedDistributionIds.end()) {
                        std::map<int, std::wstring>::const_iterator vit = g_AppVersions.find(g_Apps[index].id);
                        if (vit != g_AppVersions.end() && !vit->second.empty())
                            g_Apps[index].version = vit->second;
                    } else if (!g_Apps[index].version.empty()) {
                        g_AppVersions[g_Apps[index].id] = g_Apps[index].version;
                    }
                    g_AppRowIndex[g_Apps[index].id] = (INT)index;
                    AddListViewRow(g_ListViewHandle, (INT)index, g_Apps[index], 0);
                }
                g_SyncingChecks = false;
            } else {
                g_Apps = std::move(result->apps);
                g_AppRowIndex.clear();
                g_AppImageIndex.clear();
                for (size_t index = 0; index < g_Apps.size(); ++index) {
                    if (g_SelectedDistributionIds.find(g_Apps[index].id) != g_SelectedDistributionIds.end()) {
                        std::map<int, std::wstring>::const_iterator vit = g_AppVersions.find(g_Apps[index].id);
                        if (vit != g_AppVersions.end() && !vit->second.empty())
                            g_Apps[index].version = vit->second;
                    } else if (!g_Apps[index].version.empty()) {
                        g_AppVersions[g_Apps[index].id] = g_Apps[index].version;
                    }
                    g_AppRowIndex[g_Apps[index].id] = (INT)index;
                }
                ListView_DeleteAllItems(g_ListViewHandle);
                ListView_SetItemCount(g_ListViewHandle, (INT)g_Apps.size());
                ImageList_RemoveAll(g_hAppImageList);
                ImageList_AddIcon(g_hAppImageList,
                                  LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_PROGRAMS)));
                g_SyncingChecks = true;
                for (INT index = 0; index < (INT)g_Apps.size(); ++index) {
                    AddListViewRow(g_ListViewHandle, index, g_Apps[index], 0);
                }
                g_SyncingChecks = false;
            }
            SendMessageW(g_ListViewHandle, WM_SETREDRAW, TRUE, 0);
            InvalidateRect(g_ListViewHandle, NULL, FALSE);
            StartIconLoader(Hwnd);
            UpdateStatusProgress();
            if (g_Apps.empty()) {
                SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)(result->fromCache
                    ? l10n::Tr(STR_BACKEND_UNAVAILABLE)
                    : l10n::Tr(STR_BACKEND_NO_APPS)));
            } else {
                WCHAR status[256];
                wsprintfW(status, result->fromCache ? l10n::Tr(STR_LOADED_FROM_CACHE)
                                                    : l10n::Tr(STR_LOADED),
                          (INT)g_Apps.size());
                SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)status);
            }
            if (!canAppend)
                Reposition(Hwnd);
            break;
        }

        case WM_CATEGORIES_LOADED: {
            std::unique_ptr<CategoriesLoadedMessage> result(reinterpret_cast<CategoriesLoadedMessage*>(lParam));
            if (InterlockedExchangeAdd(&g_CategoriesLoadCount, 0) > 0)
                InterlockedDecrement(&g_CategoriesLoadCount);
            LONG selectedCategoryId = InterlockedExchangeAdd(&g_SelectedCategoryId, 0);
            HTREEITEM restoredSelection = NULL;
            g_RebuildingCategoriesTree = true;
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
                HTREEITEM added = AddTreeItem(g_TreeHandle, name, g_AvailableRoot, imageIndex,
                                              result->categories[index].id);
                if (selectedCategoryId > 0 && result->categories[index].id == selectedCategoryId)
                    restoredSelection = added;
            }
            for (const CategoryRow& category : result->categories)
                ApplyCachedCategoryIcon(category);
            StartCategoryIconLoader(Hwnd, result->categories);
            TreeView_Expand(g_TreeHandle, g_AvailableRoot, TVE_EXPAND);
            if (restoredSelection)
                TreeView_SelectItem(g_TreeHandle, restoredSelection);
            g_RebuildingCategoriesTree = false;
            SendMessageW(g_StatusHandle, SB_SETTEXTW, 0, (LPARAM)l10n::Tr(STR_CATEGORIES_LOADED));
            UpdateStatusProgress();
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

        case WM_ICONS_BATCH: {
            std::unique_ptr<IconBatchMessage> batch(reinterpret_cast<IconBatchMessage*>(lParam));
            bool apply = (batch->generation == InterlockedExchangeAdd(&g_IconLoaderGeneration, 0)) &&
                         (g_AppListMode == AppListMode_Available ||
                          g_AppListMode == AppListMode_SelectedForInstall);
            for (ReadyIcon& entry : batch->icons) {
                if (!entry.bitmap) continue;
                if (apply) {
                    INT imageIndex = ImageList_Add(g_hAppImageList, entry.bitmap, NULL);
                    if (imageIndex >= 0) {
                        g_AppImageIndex[entry.appId] = imageIndex;
                        if (g_AppListMode == AppListMode_SelectedForInstall)
                            g_SelectedImageIndices[entry.appId] = imageIndex;
                        std::map<int, INT>::const_iterator rowIt = g_AppRowIndex.find(entry.appId);
                        if (rowIt != g_AppRowIndex.end()) {
                            LVITEMW item;
                            ZeroMemory(&item, sizeof(item));
                            item.mask = LVIF_IMAGE;
                            item.iItem = rowIt->second;
                            item.iImage = imageIndex;
                            ListView_SetItem(g_ListViewHandle, &item);
                        }
                        if (entry.appId == g_ScreenshotRequestedAppId) {
                            std::map<int, INT>::const_iterator rowIt2 = g_AppRowIndex.find(entry.appId);
                            if (rowIt2 != g_AppRowIndex.end() && rowIt2->second >= 0 &&
                                rowIt2->second < (INT)g_Apps.size()) {
                                if (g_DetailsAppIconBitmap) DeleteObject(g_DetailsAppIconBitmap);
                                g_DetailsAppIconBitmap = LoadScaledBitmap(
                                    g_Apps[rowIt2->second].iconPath, ScaleDpi(48), ScaleDpi(48));
                                if (g_DetailsAppIconBitmap)
                                    SendMessageW(g_DetailsIcon, STM_SETIMAGE, IMAGE_BITMAP,
                                                 (LPARAM)g_DetailsAppIconBitmap);
                            }
                        }
                    }
                }
                DeleteObject(entry.bitmap);
            }
            break;
        }

        case WM_ICON_LOADED: {
            std::unique_ptr<AppRow> app(reinterpret_cast<AppRow*>(lParam));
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
            Reposition(Hwnd);
            break;
        }

        case WM_GETMINMAXINFO: {
            LPMINMAXINFO Minmaxinf = (LPMINMAXINFO)lParam;
            Minmaxinf->ptMinTrackSize.x = ScaleDpi(640);
            Minmaxinf->ptMinTrackSize.y = ScaleDpi(280);
            break;
        }   

        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case BUTTON_INSTALL: {
                    if (g_AppListMode == AppListMode_Available ||
                        g_AppListMode == AppListMode_SelectedForInstall)
                        StartSelectedAppsInstall(Hwnd);
                    break;
                }

                case BUTTON_DISABLE_SYSTEMWIDE: {
                    g_SystemWideMode = false;
                    if (g_FileMenu) DeleteMenu(g_FileMenu, BUTTON_DISABLE_SYSTEMWIDE, MF_BYCOMMAND);
                    DrawMenuBar(Hwnd);
                    SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                 (LPARAM)L"SystemWide mode disabled for this session");
                    break;
                }

                case BUTTON_REFRESH: {
                    if (g_AppListMode == AppListMode_InstalledInSystem) {
                        StartInstalledAppsLoad(Hwnd);
                        break;
                    }
                    if (g_AppListMode == AppListMode_InstalledViaLuna) {
                        StartInstalledAppsLoad(Hwnd, true);
                        break;
                    }
                    bool clearCache = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    if (clearCache) ClearLunaBoxCache();
                    ClearSessionCatalogs();
                    LONG selectedCategoryId = InterlockedExchangeAdd(&g_SelectedCategoryId, 0);
                    if (selectedCategoryId > 0)
                        StartCategoryAppsLoad(Hwnd, (INT)selectedCategoryId, true);
                    else
                        StartAppsLoad(Hwnd, true);
                    StartCategoriesLoad(Hwnd, true);
                    break;
                }

                case BUTTON_UNINSTALL: {
                    const InstalledApp* app = SelectedInstalledApp();
                    if (!app) break;
                    if (g_AppListMode == AppListMode_InstalledViaLuna) {
                        if (DeleteManagedProgram(*app)) {
                            SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                         (LPARAM)l10n::Tr(STR_UNINSTALL_REQUESTED));
                            StartInstalledAppsLoad(Hwnd, true);
                        } else {
                            SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                         (LPARAM)l10n::Tr(STR_APP_CONTROL_NOT_AVAILABLE));
                        }
                        break;
                    }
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
                    if (app && g_AppListMode == AppListMode_InstalledViaLuna) {
                        std::wstring location = app->installLocation;
                        if (location.empty() || GetFileAttributesW(location.c_str()) == INVALID_FILE_ATTRIBUTES)
                            location = ProgramDirectory(app->appId, app->systemWide);
                        if (!location.empty() && GetFileAttributesW(location.c_str()) == INVALID_FILE_ATTRIBUTES)
                            CreateDirectories(location);
                        HINSTANCE result = location.empty() ? (HINSTANCE)SE_ERR_FNF
                            : ShellExecuteW(Hwnd, L"open", location.c_str(), NULL, NULL, SW_SHOWNORMAL);
                        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                     (LPARAM)((INT_PTR)result > 32
                                         ? l10n::Tr(STR_OPEN_LOCATION_REQUESTED)
                                         : l10n::Tr(STR_APP_CONTROL_NOT_AVAILABLE)));
                    } else if (app && !app->installLocation.empty()) {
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

                case BUTTON_OPEN_APP: {
                    const InstalledApp* app = SelectedInstalledApp();
                    if (app && g_AppListMode == AppListMode_InstalledViaLuna &&
                        !app->openLocationOnly && !app->executablePath.empty() &&
                        GetFileAttributesW(app->executablePath.c_str()) != INVALID_FILE_ATTRIBUTES &&
                        (INT_PTR)ShellExecuteW(Hwnd, L"open", app->executablePath.c_str(),
                                               NULL, NULL, SW_SHOWNORMAL) > 32) {
                        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                     (LPARAM)L"App opened");
                    } else {
                        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                     (LPARAM)l10n::Tr(STR_APP_CONTROL_NOT_AVAILABLE));
                    }
                    break;
                }

                case BUTTON_UPDATE_APP: {
                    if (g_AppListMode == AppListMode_InstalledViaLuna)
                        StartLunaUpdate(Hwnd);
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

                case BUTTON_CHECK_UPDATES: {
                    StartSelfUpdateCheck(Hwnd, true);
                    break;
                }

                case BUTTON_ABOUT: {
                    ShowAbout(Hwnd);
                    break;
                }

                case BUTTON_STATUSBAR: {
                    ShowWindow(g_StatusHandle, IsWindowVisible(g_StatusHandle) ? SW_HIDE : SW_SHOW);
                    Reposition(Hwnd);
                    UpdateStatusProgress();
                    break;
                }
            }
            break;
        }

        case WM_NOTIFY: {
            LPNMHDR Notification = (LPNMHDR)lParam;
            if (Notification->hwndFrom == g_StatusHandle &&
                Notification->code == NM_CLICK) {
                if (g_InstallDialog) {
                    ShowWindow(g_InstallDialog, SW_SHOW);
                    SetForegroundWindow(g_InstallDialog);
                }
                break;
            }
            if (Notification->hwndFrom == g_TreeHandle &&
                Notification->code == TVN_SELCHANGEDW &&
                !g_RebuildingCategoriesTree) {
                NMTREEVIEWW* treeNotification = reinterpret_cast<NMTREEVIEWW*>(lParam);
                HTREEITEM selectedItem = treeNotification->itemNew.hItem;
                if (selectedItem == g_AvailableRoot) {
                    LONG prevCat = InterlockedExchange(&g_SelectedCategoryId, 0);
                    bool modeChanged = (g_AppListMode != AppListMode_Available);
                    if (modeChanged) LeaveInstalledView();
                    if (modeChanged || prevCat != 0 ||
                        (g_Apps.empty() && InterlockedExchangeAdd(&g_GeneralAppsLoadCount, 0) == 0)) {
                        StartAppsLoad(Hwnd);
                    }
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
                Notification->code == LVN_ITEMACTIVATE &&
                g_AppListMode == AppListMode_InstalledViaLuna) {
                NMLISTVIEW* activated = reinterpret_cast<NMLISTVIEW*>(lParam);
                if (activated->iItem >= 0 && activated->iItem < (INT)g_InstalledApps.size()) {
                    const InstalledApp& app = g_InstalledApps[activated->iItem];
                    const std::wstring& target = app.openLocationOnly
                        ? app.installLocation : app.executablePath;
                    HINSTANCE result = target.empty() ? (HINSTANCE)SE_ERR_FNF
                        : ShellExecuteW(Hwnd, L"open", target.c_str(), NULL, NULL, SW_SHOWNORMAL);
                    if ((INT_PTR)result <= 32)
                        SendMessageW(g_StatusHandle, SB_SETTEXTW, 0,
                                     (LPARAM)l10n::Tr(STR_APP_CONTROL_NOT_AVAILABLE));
                }
            }
            if (Notification->hwndFrom == g_ListViewHandle &&
                (Notification->code == LVN_ITEMCHANGED ||
                 Notification->code == NM_CLICK ||
                 Notification->code == NM_SETFOCUS)) {
                bool shouldUpdateDetails = (Notification->code != LVN_ITEMCHANGED);
                if (Notification->code == LVN_ITEMCHANGED && !g_SyncingChecks) {
                    NMLISTVIEW* changed = reinterpret_cast<NMLISTVIEW*>(lParam);
                    if ((changed->uChanged & LVIF_STATE) &&
                        ((changed->uOldState ^ changed->uNewState) & (LVIS_SELECTED | LVIS_FOCUSED))) {
                        shouldUpdateDetails = true;
                    }
                    if ((g_AppListMode == AppListMode_Available ||
                         g_AppListMode == AppListMode_SelectedForInstall) &&
                        (changed->uChanged & LVIF_STATE) &&
                        ((changed->uOldState ^ changed->uNewState) & LVIS_STATEIMAGEMASK)) {
                        LVITEMW item;
                        ZeroMemory(&item, sizeof(item));
                        item.mask = LVIF_PARAM;
                        item.iItem = changed->iItem;
                        if (ListView_GetItem(g_ListViewHandle, &item)) {
                            int appId = (int)item.lParam;
                            const AppRow* app = NULL;
                            std::map<int, INT>::const_iterator rowIt = g_AppRowIndex.find(appId);
                            if (rowIt != g_AppRowIndex.end() && rowIt->second >= 0 &&
                                rowIt->second < (INT)g_Apps.size() &&
                                g_Apps[rowIt->second].id == appId) {
                                app = &g_Apps[rowIt->second];
                            }
                            if (!app) {
                                for (const AppRow& candidate : g_Apps)
                                    if (candidate.id == appId) { app = &candidate; break; }
                            }
                            if (!app) {
                                std::map<int, AppRow>::const_iterator cached = g_SelectedAppMetadata.find(appId);
                                if (cached != g_SelectedAppMetadata.end()) app = &cached->second;
                            }
                            bool Checked = (changed->uNewState & LVIS_STATEIMAGEMASK) ==
                                           INDEXTOSTATEIMAGEMASK(2);
                            SetListViewItemCheckState(g_ListViewHandle, changed->iItem, Checked);
                            UpdateAppSelection(appId, Checked, app);
                            if (g_AppListMode == AppListMode_SelectedForInstall)
                                PopulateSelectedList();
                        }
                    }
                }
                if (shouldUpdateDetails)
                    UpdateDetails();
            }
            break;
        }

        case WM_SETCURSOR: {
            POINT CurPoint;
            GetCursorPos(&CurPoint);
            ScreenToClient(Hwnd, &CurPoint);

            if (CurPoint.x >= (LONG)g_TreeWidth && CurPoint.x <= (LONG)(g_TreeWidth + ScaleDpi(4))){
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

                DWORD MaxSize = Rect.right - ScaleDpi(280),
                      MinSize = ScaleDpi(120);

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
            InterlockedIncrement(&g_CatalogGeneration);
            InterlockedIncrement(&g_IconLoaderGeneration);
            if (g_InstallDialog) DestroyWindow(g_InstallDialog);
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
    LoadPlatformPreference();
    DetectedPlatformCode();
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
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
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

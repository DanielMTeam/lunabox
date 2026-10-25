#define UNICODE
#define _UNICODE

#define GTS get_translated_string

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
#include <winreg.h>
#include "update.cpp"

using namespace l10n;

extern "C" {
    int __ms_vsnprintf(char *s, size_t n, const char *format, va_list arg) {
        return vsnprintf(s, n, format, arg);
    }
}
namespace lunacompanion {

// ======================== RAII Helpers ========================

class RegistryKey {
public:
    RegistryKey() noexcept : key_(nullptr) {}
    ~RegistryKey() { close(); }

    // Non-copyable
    RegistryKey(const RegistryKey&) = delete;
    RegistryKey& operator=(const RegistryKey&) = delete;

    // Movable
    RegistryKey(RegistryKey&& other) noexcept : key_(other.key_) {
        other.key_ = nullptr;
    }
    RegistryKey& operator=(RegistryKey&& other) noexcept {
        if (this != &other) {
            close();
            key_ = other.key_;
            other.key_ = nullptr;
        }
        return *this;
    }

    HKEY get() const noexcept { return key_; }
    explicit operator bool() const noexcept { return key_ != nullptr; }

    LONG create(HKEY root, const wchar_t* subkey, DWORD options = 0,
                REGSAM access = KEY_WRITE) noexcept {
        close();
        return RegCreateKeyExW(root, subkey, 0, nullptr, options, access,
                               nullptr, &key_, nullptr);
    }

    LONG open(HKEY root, const wchar_t* subkey, REGSAM access = KEY_READ) noexcept {
        close();
        return RegOpenKeyExW(root, subkey, 0, access, &key_);
    }

    void close() noexcept {
        if (key_) {
            RegCloseKey(key_);
            key_ = nullptr;
        }
    }

private:
    HKEY key_;
};

// ======================== Constants ========================

// constexpr int WINDOW_WIDTH = 450;
// constexpr int WINDOW_HEIGHT = 140;
// constexpr int CONTROL_PADDING = 20;
// constexpr int CONTROL_WIDTH = 390;
// constexpr int LABEL_HEIGHT = 20;
// constexpr int PROGRESS_HEIGHT = 25;
// constexpr int PROGRESS_MARQUEE_SPEED = 30;

constexpr const wchar_t* CLASS_NAME = L"LunaBox";

constexpr const wchar_t* PROTOCOL_SCHEME = L"lunastore";
constexpr const wchar_t* PROTOCOL_PREFIX = L"lunastore://install/dist_file/";

// ======================== Global UI Handles ========================

HWND g_main_window = nullptr;
HWND g_label_control = nullptr;
HWND g_progress_bar = nullptr;

// ======================== Utility Functions ========================
std::wstring_view get_translated_string(UINT id) {
    wchar_t* ptr = nullptr;
    // Передаем адрес указателя. Windows запишет туда ссылку на данные внутри секции ресурсов PE-файла.
    int len = LoadStringW(NULL, id, reinterpret_cast<LPWSTR>(&ptr), 0);
    
    if (len > 0 && ptr != nullptr) {
        return std::wstring_view(ptr, len);
    }
    return L""; // Возвращаем пустую строку, если ресурс не найден
}
namespace fs = std::filesystem;

// Функция преобразования обычной строки в UTF-16 LE (бинарный вид с нулями)
std::vector<char> convert_to_utf16_bytes(const std::string& str) {
    std::vector<char> bytes;
    bytes.reserve(str.size() * 2);
    for (char c : str) {
        bytes.push_back(c);
        bytes.push_back(0); // Нулевой байт для UTF-16
    }
    return bytes;
}

bool process_binary_lnk(const fs::path& filePath, const std::string& oldUrl, const std::string& newUrl) {

    std::ifstream inFile(filePath, std::ios::binary);
    if (!inFile) return false;

    std::vector<char> buffer((std::istreambuf_iterator<char>(inFile)), std::istreambuf_iterator<char>());
    inFile.close();

    std::vector<char> oldBytes = convert_to_utf16_bytes(oldUrl);
    std::vector<char> newBytes = convert_to_utf16_bytes(newUrl);

    auto it = std::search(buffer.begin(), buffer.end(), oldBytes.begin(), oldBytes.end());
    if (it == buffer.end()) {
        return false; // Ссылка не найдена в этом файле
    }

    size_t pos = std::distance(buffer.begin(), it);

    std::copy(newBytes.begin(), newBytes.end(), buffer.begin() + pos);

    size_t bytesToClear = oldBytes.size() - newBytes.size();
    std::fill_n(buffer.begin() + pos + newBytes.size(), bytesToClear, 0);

    std::ofstream outFile(filePath, std::ios::binary | std::ios::trunc);
    if (!outFile) return false;

    outFile.write(buffer.data(), buffer.size());
    return outFile.good();
}

void replace_links_in_windowscatalog() {
    const fs::path targetDir = "C:\\Documents and Settings\\All Users\\Start Menu";
    const std::string oldUrl = "http://go.microsoft.com/fwlink/?LinkId=374";
    const std::string newUrl = "http://lunastore.app/index.php";
    if (!fs::exists(targetDir) || !fs::is_directory(targetDir)) {
        std::cerr << "Error: Directory not found: " << targetDir << '\n';
        return;
    }

    int modifiedCount = 0;
    try {
    for (const auto& entry : fs::directory_iterator(targetDir)) {
        if (!entry.is_regular_file()) continue;
        
        const fs::path filePath = entry.path();
        std::string ext = filePath.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
        
        if (ext != ".lnk") continue;

        if (process_binary_lnk(filePath, oldUrl, newUrl)) {
            std::cout << "Successfully matched link and updated: " << filePath.filename().string() << '\n';
            ++modifiedCount;
        }
    }
    }    
    catch (const std::runtime_error& e) {
        // Перехватываем конкретную ошибку
        // std::cout << "Перехвачена ошибка: " << e.what() << "\n";
    }

    std::cout << "Finished. Modified " << modifiedCount << " file(s).\n";
}


void open_url(const wchar_t* url) noexcept {
    ShellExecuteW(nullptr, L"open", url, nullptr, nullptr, SW_SHOWNORMAL);
}

// ======================== Protocol Registration ========================

std::wstring get_current_exe_path() noexcept {
    wchar_t exe_path[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe_path, MAX_PATH))
        return L"";
    return std::wstring(exe_path);
}

// Build the command string exactly as we write it during registration:
//   "\"exe_path\" \"%1\""
std::wstring build_command_string(const std::wstring& exe_path) noexcept {
    return L"\"" + exe_path + L"\" \"%1\"";
}

bool is_protocol_installed_to_this_exe() noexcept {
    RegistryKey key;
    if (key.open(HKEY_CURRENT_USER, L"Software\\Classes\\lunastore\\shell\\open\\command") != ERROR_SUCCESS)
        return false;

    wchar_t existing_cmd[1024];
    DWORD size = sizeof(existing_cmd);
    DWORD type = REG_SZ;
    LONG result = RegQueryValueExW(key.get(), nullptr, nullptr, &type,
                                    reinterpret_cast<BYTE*>(existing_cmd), &size);
    if (result != ERROR_SUCCESS || type != REG_SZ)
        return false;

    std::wstring current_exe = get_current_exe_path();
    if (current_exe.empty())
        return false;

    std::wstring expected = build_command_string(current_exe);
    return (_wcsicmp(existing_cmd, expected.c_str()) == 0);
}

bool register_protocol_handler() noexcept {
    std::wstring exe_path = get_current_exe_path();
    if (exe_path.empty())
        return false;

    // Create lunastore protocol key
    RegistryKey protocol_key;
    if (protocol_key.create(HKEY_CURRENT_USER, L"Software\\Classes\\lunastore") != ERROR_SUCCESS)
        return false;

    const wchar_t* description = L"URL:LunaStore";
    RegSetValueExW(protocol_key.get(), nullptr, 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(description),
                   static_cast<DWORD>((wcslen(description) + 1) * sizeof(wchar_t)));

    const wchar_t empty[] = L"";
    RegSetValueExW(protocol_key.get(), L"URL Protocol", 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(empty), sizeof(empty));

    // Create command key under shell\open
    RegistryKey command_key;
    if (command_key.create(protocol_key.get(), L"shell\\open\\command") != ERROR_SUCCESS)
        return false;

    std::wstring command = build_command_string(exe_path);

    RegSetValueExW(command_key.get(), nullptr, 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(command.c_str()),
                   static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    
        RegistryKey menu_key;
    // Создаем путь для нашей программы в ассоциациях системных файлов
    if (menu_key.create(HKEY_CURRENT_USER, L"Software\\Classes\\SystemFileAssociations\\.exe\\shell\\LunaStore") != ERROR_SUCCESS)
        return false;

    // Текст, который пользователь увидит в меню ПКМ
    std::wstring menu_text = std::wstring(l10n::Tr(STR_FIND_IN_LUNASTORE));  
    RegSetValueExW(menu_key.get(), nullptr, 0, REG_SZ,
                reinterpret_cast<const BYTE*>(menu_text.c_str()),
                static_cast<DWORD>((menu_text.length() + 1) * sizeof(wchar_t)));


    // Фильтр AppliesTo, гарантирующий показ только для расширения .exe (для Win 7+)
    const wchar_t* applies_to = L"System.FileExtension:=.exe";
    RegSetValueExW(menu_key.get(), L"AppliesTo", 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(applies_to),
                   static_cast<DWORD>((wcslen(applies_to) + 1) * sizeof(wchar_t)));

    // Чтобы на Windows 11 пункт не прятался в "Показать дополнительные параметры"
    const wchar_t* win11_handler = L"";
    RegSetValueExW(menu_key.get(), L"ExplorerCommandHandler", 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(win11_handler), sizeof(win11_handler));

    // Создаем подраздел command для запуска
    RegistryKey menu_command_key;
    if (menu_command_key.create(menu_key.get(), L"command") != ERROR_SUCCESS)
        return false;

    // Формируем строку запуска вида: "C:\path\to\app.exe" "%1"
    std::wstring menu_command = L"\"" + exe_path + L"\" -es \"%1\"";
    RegSetValueExW(menu_command_key.get(), nullptr, 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(menu_command.c_str()),
                   static_cast<DWORD>((menu_command.size() + 1) * sizeof(wchar_t)));


    // Notify shell of association change
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
}


// ======================== Window Procedure ========================
HFONT g_ui_font = nullptr; // Global handle for the modern font

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept {
    switch (msg) {
    case WM_DESTROY:
        if (g_ui_font) {
            DeleteObject(g_ui_font);
        }
        PostQuitMessage(0);
        return 0;
    case WM_CTLCOLORSTATIC: 
        HDC hdcStatic = (HDC)wParam;
        SetBkColor(hdcStatic, GetSysColor(COLOR_BTNFACE));
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }  
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}


} // namespace lunacompanion

// ======================== Entry Point ========================

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    InitializeDpi();
    l10n::LoadStoredLanguage();
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        // Стандартный freopen безопасен и работает на любых старых CRT
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
        
        // Синхронизируем std::cout с потоком C
        std::ios_base::sync_with_stdio();
    }
    // Initialize common controls (required for progress bar)
    INITCOMMONCONTROLSEX icex = {};
    icex.dwSize = sizeof(icex);
    icex.dwICC = ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&icex);

    int argc;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return 1;

    if (argc > 1 && std::wstring(argv[1]) == L"--updateme" && argc > 2) {
        std::wstring update_target = argv[2];
        LocalFree(argv);
        return run_update_mode(instance, update_target);
    }

    if (argc > 1 && std::wstring(argv[1]) == L"--finishme" && argc > 2) {
        std::wstring cleanup_target = argv[2];
        LocalFree(argv);
        return run_finisher_mode(cleanup_target);
    }

    // No arguments → handle protocol registration / launch open page
    if (argc <= 1) {
        lunacompanion::replace_links_in_windowscatalog();
        lunacompanion::register_protocol_handler();
        LocalFree(argv);
        return InitGUI(instance, SW_SHOW);
    }

    if (argc > 1 && std::wstring(argv[1]) == L"-es" && argc > 2) {
        std::wstring file_path = argv[2];
        LocalFree(argv);

        // Находим имя файла после последнего слэша
        size_t last_slash = file_path.find_last_of(L"\\/");
        std::wstring file_name = (last_slash == std::wstring::npos) 
            ? file_path 
            : file_path.substr(last_slash + 1);

        // Убираем расширение (например, .exe), если оно есть
        size_t last_dot = file_name.find_last_of(L".");
        if (last_dot != std::wstring::npos) {
            file_name = file_name.substr(0, last_dot);
        }

        // Формируем URL для поиска и открываем его (добавлен .c_str())
        std::wstring search_url = L"https://lunastore.app/search.php?q=" + file_name;
        lunacompanion::open_url(search_url.c_str());
        
        return 0;
    }
    // ======================================

    std::wstring argument = argv[1];
    LocalFree(argv);

    return 0;
}

#include "mainwindow.cpp"

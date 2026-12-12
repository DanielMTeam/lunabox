#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

struct AppRow {
    int id;
    std::wstring name;
    std::wstring version;
    std::wstring description;
    std::wstring manifest;
    std::vector<std::wstring> screenshotUrls;
    std::wstring iconUrl;
    std::wstring iconPath;
};

struct CategoryRow {
    int id;
    std::wstring name;
    std::wstring iconUrl;
    std::wstring iconPath;
};

struct ZipFileEntry {
    std::wstring path;
    unsigned long long uncompressedSize;
};

struct ReleaseInfo {
    std::wstring tagName;
    std::wstring downloadUrl;
    std::wstring sha256Url;
    long long assetSize;
    ReleaseInfo() : assetSize(-1) {}
};

inline bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    }
    return true;
}

inline bool EndsWithNoCase(const std::wstring& value, const wchar_t* suffix) {
    size_t suffixLen = std::wcslen(suffix);
    if (value.size() < suffixLen) return false;
    for (size_t i = 0; i < suffixLen; ++i) {
        if (std::towlower(value[value.size() - suffixLen + i]) != std::towlower(suffix[i]))
            return false;
    }
    return true;
}

inline size_t SkipJsonWhitespace(const std::wstring& text, size_t position) {
    while (position < text.size() &&
           (text[position] == L' ' || text[position] == L'\t' ||
            text[position] == L'\r' || text[position] == L'\n'))
        ++position;
    return position;
}

inline size_t MatchJsonBrace(const std::wstring& json, size_t open) {
    int depth = 0;
    bool inString = false;
    bool escaped = false;
    for (size_t i = open; i < json.size(); ++i) {
        wchar_t c = json[i];
        if (inString) {
            if (escaped) escaped = false;
            else if (c == L'\\') escaped = true;
            else if (c == L'"') inString = false;
        } else if (c == L'"') {
            inString = true;
        } else if (c == L'{' || c == L'[') {
            ++depth;
        } else if (c == L'}' || c == L']') {
            --depth;
            if (depth == 0) return i;
        }
    }
    return std::wstring::npos;
}

inline std::wstring JsonString(const std::wstring& object, const wchar_t* key) {
    std::wstring marker = L"\"" + std::wstring(key) + L"\"";
    size_t keyPos = object.find(marker);
    if (keyPos == std::wstring::npos) return L"";
    size_t colon = object.find(L':', keyPos + marker.size());
    if (colon == std::wstring::npos) return L"";
    size_t start = SkipJsonWhitespace(object, colon + 1);
    if (start >= object.size() || object[start] != L'\"') return L"";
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

inline std::vector<std::wstring> JsonArrayStrings(const std::wstring& object, const wchar_t* key) {
    std::vector<std::wstring> values;
    std::wstring marker = L"\"" + std::wstring(key) + L"\"";
    size_t keyPos = object.find(marker);
    if (keyPos == std::wstring::npos) return values;
    size_t colon = object.find(L':', keyPos + marker.size());
    if (colon == std::wstring::npos) return values;
    size_t open = SkipJsonWhitespace(object, colon + 1);
    if (open >= object.size() || object[open] != L'[') return values;
    size_t close = MatchJsonBrace(object, open);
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

inline int JsonInteger(const std::wstring& object, const wchar_t* key) {
    std::wstring marker = L"\"" + std::wstring(key) + L"\"";
    size_t keyPos = object.find(marker);
    size_t colon = keyPos == std::wstring::npos ? std::wstring::npos : object.find(L':', keyPos + marker.size());
    if (colon == std::wstring::npos) return 0;
    return static_cast<int>(std::wcstol(object.c_str() + colon + 1, nullptr, 10));
}

inline std::wstring JsonObject(const std::wstring& object, const wchar_t* key) {
    std::wstring marker = L"\"" + std::wstring(key) + L"\"";
    size_t keyPos = object.find(marker);
    if (keyPos == std::wstring::npos) return L"";
    size_t colon = object.find(L':', keyPos + marker.size());
    if (colon == std::wstring::npos) return L"";
    size_t open = SkipJsonWhitespace(object, colon + 1);
    if (open >= object.size() || object[open] != L'{') return L"";
    size_t close = MatchJsonBrace(object, open);
    return close == std::wstring::npos ? L"" : object.substr(open, close - open + 1);
}

inline bool PageHasNext(const std::wstring& page) {
    size_t key = page.find(L"\"next\"");
    if (key == std::wstring::npos) return false;
    size_t colon = page.find(L':', key);
    if (colon == std::wstring::npos) return false;
    size_t position = SkipJsonWhitespace(page, colon + 1);
    return position < page.size() && page[position] != L'n';
}

inline int PageTotalCount(const std::wstring& page) {
    int count = JsonInteger(page, L"count");
    return count > 0 ? count : 0;
}

inline std::vector<int> BuildRemainingPageOffsets(int totalCount, int pageSize) {
    std::vector<int> offsets;
    if (pageSize <= 0 || totalCount <= pageSize) return offsets;
    int maxPages = 100; // safety cap (10,000 items)
    for (int offset = pageSize, pages = 0; offset < totalCount && pages < maxPages;
         offset += pageSize, ++pages) {
        offsets.push_back(offset);
    }
    return offsets;
}

inline std::vector<AppRow> ParseApps(const std::wstring& json) {
    std::vector<AppRow> apps;
    apps.reserve(128);
    size_t searchPos = 0;
    while ((searchPos = json.find(L"\"results\"", searchPos)) != std::wstring::npos) {
        size_t arrayOpen = json.find(L'[', searchPos + 9);
        if (arrayOpen == std::wstring::npos) break;
        size_t arrayClose = MatchJsonBrace(json, arrayOpen);
        if (arrayClose == std::wstring::npos) break;
        size_t position = arrayOpen + 1;
        while (position < arrayClose) {
            size_t begin = json.find(L'{', position);
            if (begin == std::wstring::npos || begin >= arrayClose) break;
            size_t end = MatchJsonBrace(json, begin);
            if (end == std::wstring::npos || end > arrayClose) break;
            std::wstring object = json.substr(begin, end - begin + 1);
            AppRow app;
            app.id = JsonInteger(object, L"id");
            app.name = JsonString(object, L"title");
            app.version = JsonString(object, L"version");
            app.description = JsonString(object, L"description");
            app.manifest = JsonObject(object, L"lunabox_manifest");
            app.screenshotUrls = JsonArrayStrings(object, L"screenshot_urls");
            app.iconUrl = JsonString(object, L"icon_url");
            if (app.id && !app.name.empty()) apps.push_back(std::move(app));
            position = end + 1;
        }
        searchPos = arrayClose + 1;
    }
    return apps;
}

inline std::vector<CategoryRow> ParseCategories(const std::wstring& json) {
    std::vector<CategoryRow> categories;
    size_t searchPos = 0;
    while ((searchPos = json.find(L"\"results\"", searchPos)) != std::wstring::npos) {
        size_t arrayOpen = json.find(L'[', searchPos + 9);
        if (arrayOpen == std::wstring::npos) break;
        size_t arrayClose = MatchJsonBrace(json, arrayOpen);
        if (arrayClose == std::wstring::npos) break;
        size_t position = arrayOpen + 1;
        while (position < arrayClose) {
            size_t begin = json.find(L'{', position);
            if (begin == std::wstring::npos || begin >= arrayClose) break;
            size_t end = MatchJsonBrace(json, begin);
            if (end == std::wstring::npos || end > arrayClose) break;
            std::wstring object = json.substr(begin, end - begin + 1);
            CategoryRow category;
            category.id = JsonInteger(object, L"id");
            category.name = JsonString(object, L"name");
            category.iconUrl = JsonString(object, L"icon_url");
            if (category.id && !category.name.empty()) categories.push_back(category);
            position = end + 1;
        }
        searchPos = arrayClose + 1;
    }
    return categories;
}

inline bool DistributionMatchesPlatform(const std::wstring& distObject,
                                        const std::wstring& platformCode) {
    if (platformCode.empty()) return true;
    std::wstring needle = L"\"" + platformCode + L"\"";
    size_t pos = distObject.find(L"\"platforms\"");
    if (pos != std::wstring::npos) {
        size_t arrayOpen = distObject.find(L'[', pos + 11);
        if (arrayOpen != std::wstring::npos) {
            size_t arrayClose = MatchJsonBrace(distObject, arrayOpen);
            if (arrayClose != std::wstring::npos) {
                std::wstring arr = distObject.substr(arrayOpen, arrayClose - arrayOpen + 1);
                if (arr.find(needle) != std::wstring::npos) return true;
            }
        }
    }
    std::wstring singlePlatform = JsonObject(distObject, L"platform");
    if (!singlePlatform.empty() && EqualsIgnoreCase(JsonString(singlePlatform, L"code"), platformCode))
        return true;
    return false;
}

inline std::wstring FirstDownloadableDistribution(const std::wstring& json,
                                                  const std::wstring& preferredPlatform = L"") {
    size_t resultsPos = json.find(L"\"results\"");
    if (resultsPos == std::wstring::npos) return L"";
    size_t arrayOpen = json.find(L'[', resultsPos + 9);
    if (arrayOpen == std::wstring::npos) return L"";
    size_t arrayClose = MatchJsonBrace(json, arrayOpen);
    if (arrayClose == std::wstring::npos) return L"";
    std::wstring fallback;
    size_t position = arrayOpen + 1;
    while (position < arrayClose) {
        size_t begin = json.find(L'{', position);
        if (begin == std::wstring::npos || begin >= arrayClose) break;
        size_t end = MatchJsonBrace(json, begin);
        if (end == std::wstring::npos || end > arrayClose) break;
        std::wstring item = json.substr(begin, end - begin + 1);
        if (!JsonString(item, L"download_url").empty()) {
            if (preferredPlatform.empty() || DistributionMatchesPlatform(item, preferredPlatform))
                return item;
            if (fallback.empty())
                fallback = item;
        }
        position = end + 1;
    }
    return fallback;
}

inline bool SafeArchivePath(std::wstring& path) {
    for (wchar_t& character : path)
        if (character == L'/') character = L'\\';
    if (path.empty() || path[0] == L'\\' || path.find(L':') != std::wstring::npos)
        return false;
    size_t start = 0;
    while (start < path.size()) {
        size_t end = path.find(L'\\', start);
        std::wstring part = path.substr(start, end == std::wstring::npos ? end : end - start);
        if (part == L"..") return false;
        if (end == std::wstring::npos) break;
        start = end + 1;
    }
    return true;
}

inline std::wstring PathBasename(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

inline uint16_t ReadLe16(const uint8_t* p) {
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8));
}

inline uint32_t ReadLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

template <typename DecodeNameFn>
inline std::vector<ZipFileEntry> ParseZipCentralDirectory(const uint8_t* cd,
                                                          size_t cdSize,
                                                          uint16_t totalEntries,
                                                          DecodeNameFn decodeName) {
    std::vector<ZipFileEntry> entries;
    size_t pos = 0;
    for (uint16_t idx = 0; idx < totalEntries && pos + 46 <= cdSize; ++idx) {
        if (ReadLe32(cd + pos) != 0x02014b50U) break;
        uint16_t flags = ReadLe16(cd + pos + 8);
        uint32_t uncompSize = ReadLe32(cd + pos + 24);
        uint16_t nameLen = ReadLe16(cd + pos + 28);
        uint16_t extraLen = ReadLe16(cd + pos + 30);
        uint16_t commentLen = ReadLe16(cd + pos + 32);
        if (pos + 46U + nameLen + extraLen + commentLen > cdSize) break;

        if (nameLen > 0) {
            const char* rawName = reinterpret_cast<const char*>(cd + pos + 46);
            if (rawName[nameLen - 1] != '/' && rawName[nameLen - 1] != '\\') {
                std::wstring wname = decodeName(rawName, nameLen, (flags & 0x0800U) != 0);
                if (!wname.empty() && SafeArchivePath(wname)) {
                    entries.push_back(ZipFileEntry{wname, static_cast<unsigned long long>(uncompSize)});
                }
            }
        }
        pos += 46U + nameLen + extraLen + commentLen;
    }
    return entries;
}

inline std::wstring ResolveZipExecutable(const std::vector<ZipFileEntry>& entries,
                                         const std::wstring& requestedPath) {
    if (entries.empty()) return requestedPath;
    for (const ZipFileEntry& e : entries) {
        if (EqualsIgnoreCase(e.path, requestedPath))
            return e.path;
    }
    std::wstring reqBase = PathBasename(requestedPath);
    std::wstring bestMatch;
    for (const ZipFileEntry& e : entries) {
        if (EqualsIgnoreCase(PathBasename(e.path), reqBase)) {
            if (bestMatch.empty() || e.path.size() < bestMatch.size())
                bestMatch = e.path;
        }
    }
    if (!bestMatch.empty()) return bestMatch;

    for (const ZipFileEntry& e : entries) {
        if (EndsWithNoCase(e.path, L".exe")) {
            if (bestMatch.empty() || e.path.size() < bestMatch.size())
                bestMatch = e.path;
        }
    }
    if (!bestMatch.empty()) return bestMatch;

    for (const ZipFileEntry& e : entries) {
        if (EndsWithNoCase(e.path, L".msi")) {
            if (bestMatch.empty() || e.path.size() < bestMatch.size())
                bestMatch = e.path;
        }
    }
    return bestMatch.empty() ? requestedPath : bestMatch;
}

inline int CompareVersions(const std::wstring& left, const std::wstring& right) {
    std::vector<unsigned long> leftParts;
    std::vector<unsigned long> rightParts;
    const std::wstring* inputs[2] = {&left, &right};
    std::vector<unsigned long>* outputs[2] = {&leftParts, &rightParts};
    for (int versionIndex = 0; versionIndex < 2; ++versionIndex) {
        const std::wstring& version = *inputs[versionIndex];
        size_t position = 0;
        while (position < version.size()) {
            while (position < version.size() && (version[position] < L'0' || version[position] > L'9'))
                ++position;
            if (position == version.size()) break;
            unsigned long part = 0;
            while (position < version.size() && version[position] >= L'0' && version[position] <= L'9') {
                part = part * 10 + (unsigned long)(version[position] - L'0');
                ++position;
            }
            outputs[versionIndex]->push_back(part);
        }
    }
    size_t count = std::max(leftParts.size(), rightParts.size());
    for (size_t index = 0; index < count; ++index) {
        unsigned long leftPart = index < leftParts.size() ? leftParts[index] : 0;
        unsigned long rightPart = index < rightParts.size() ? rightParts[index] : 0;
        if (leftPart < rightPart) return -1;
        if (leftPart > rightPart) return 1;
    }
    return 0;
}

inline std::wstring FormatByteSize(unsigned long long bytes) {
    wchar_t buf[64];
    if (bytes < 1024ULL) {
        std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%llu B", bytes);
    } else if (bytes < 1024ULL * 1024ULL) {
        std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%.1f KB", (double)bytes / 1024.0);
    } else if (bytes < 1024ULL * 1024ULL * 1024ULL) {
        std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%.2f MB", (double)bytes / (1024.0 * 1024.0));
    } else {
        std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%.2f GB", (double)bytes / (1024.0 * 1024.0 * 1024.0));
    }
    return buf;
}

inline std::wstring FormatTransferSpeed(double bytesPerSec) {
    if (bytesPerSec < 1.0) return L"0 B/s";
    return FormatByteSize((unsigned long long)bytesPerSec) + L"/s";
}

inline std::wstring FormatEtaSeconds(unsigned long long seconds) {
    wchar_t buf[64];
    unsigned long long hours = seconds / 3600ULL;
    unsigned long long minutes = (seconds % 3600ULL) / 60ULL;
    unsigned long long secs = seconds % 60ULL;
    if (hours > 0)
        std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%llu:%02llu:%02llu", hours, minutes, secs);
    else
        std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%02llu:%02llu", minutes, secs);
    return buf;
}

inline std::wstring ExtractSha256Token(const std::wstring& text) {
    std::wstring hex;
    size_t i = SkipJsonWhitespace(text, 0);
    while (i < text.size() && hex.size() < 64) {
        wchar_t c = text[i];
        bool isHex = (c >= L'0' && c <= L'9') ||
                     (c >= L'a' && c <= L'f') ||
                     (c >= L'A' && c <= L'F');
        if (!isHex) break;
        hex.push_back(static_cast<wchar_t>(std::towlower(c)));
        ++i;
    }
    return hex.size() == 64 ? hex : L"";
}

inline bool ParseGitHubRelease(const std::wstring& json, ReleaseInfo& out) {
    out = ReleaseInfo();
    out.tagName = JsonString(json, L"tag_name");
    if (out.tagName.empty()) return false;

    size_t assetsPos = json.find(L"\"assets\"");
    if (assetsPos == std::wstring::npos) return false;
    size_t arrayOpen = json.find(L'[', assetsPos + 8);
    if (arrayOpen == std::wstring::npos) return false;
    size_t arrayClose = MatchJsonBrace(json, arrayOpen);
    if (arrayClose == std::wstring::npos) return false;

    std::wstring fallbackExeUrl;
    long long fallbackExeSize = -1;
    size_t position = arrayOpen + 1;
    while (position < arrayClose) {
        size_t begin = json.find(L'{', position);
        if (begin == std::wstring::npos || begin >= arrayClose) break;
        size_t end = MatchJsonBrace(json, begin);
        if (end == std::wstring::npos || end > arrayClose) break;
        std::wstring asset = json.substr(begin, end - begin + 1);
        std::wstring name = JsonString(asset, L"name");
        std::wstring url = JsonString(asset, L"browser_download_url");
        int size = JsonInteger(asset, L"size");
        if (!name.empty() && !url.empty()) {
            if (EqualsIgnoreCase(name, L"lunabox.exe")) {
                out.downloadUrl = url;
                out.assetSize = size > 0 ? size : -1;
            } else if (EqualsIgnoreCase(name, L"lunabox.exe.sha256")) {
                out.sha256Url = url;
            } else if (fallbackExeUrl.empty() && EndsWithNoCase(name, L".exe")) {
                fallbackExeUrl = url;
                fallbackExeSize = size > 0 ? size : -1;
            }
        }
        position = end + 1;
    }
    if (out.downloadUrl.empty()) {
        out.downloadUrl = fallbackExeUrl;
        out.assetSize = fallbackExeSize;
    }
    return !out.downloadUrl.empty();
}

inline std::wstring PlatformCodeForWindowsVersion(unsigned long major, unsigned long minor) {
    if (major < 6) return L"windows_xp";
    if (major == 6 && minor == 0) return L"windows_vista";
    return L"windows_7";
}

inline std::wstring PlatformDisplayName(const std::wstring& code) {
    if (code == L"windows_xp") return L"Windows XP";
    if (code == L"windows_vista") return L"Windows Vista";
    if (code == L"windows_7") return L"Windows 7";
    return code;
}

inline std::wstring ResolveActivePlatformCode(const std::wstring& preference,
                                              const std::wstring& detectedCode) {
    if (preference == L"all") return L"";
    if (preference == L"windows_xp" || preference == L"windows_vista" || preference == L"windows_7")
        return preference;
    return detectedCode;
}

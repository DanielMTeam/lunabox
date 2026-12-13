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

inline std::wstring PlatformDisplayName(const std::wstring& code);

struct DistributionInfo {
    int id;
    std::wstring version;
    std::wstring downloadUrl;
    std::wstring published;
    std::wstring manifestType;
    std::wstring archivePath;
    std::vector<std::wstring> platformCodes;
    std::wstring platformLabel;
    std::wstring rawJson;
    DistributionInfo() : id(0) {}
};

inline std::vector<DistributionInfo> ParseDistributions(const std::wstring& json) {
    std::vector<DistributionInfo> list;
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
            std::wstring item = json.substr(begin, end - begin + 1);
            std::wstring dl = JsonString(item, L"download_url");
            if (!dl.empty()) {
                DistributionInfo d;
                d.id = JsonInteger(item, L"id");
                d.version = JsonString(item, L"version");
                d.downloadUrl = std::move(dl);
                std::wstring pub = JsonString(item, L"published");
                d.published = pub.size() >= 10 ? pub.substr(0, 10) : pub;
                std::wstring manifest = JsonObject(item, L"lunabox_manifest");
                if (!manifest.empty()) {
                    d.manifestType = JsonString(manifest, L"type");
                    d.archivePath = JsonString(manifest, L"path");
                }
                size_t platsPos = item.find(L"\"platforms\"");
                if (platsPos != std::wstring::npos) {
                    size_t pOpen = item.find(L'[', platsPos + 11);
                    if (pOpen != std::wstring::npos) {
                        size_t pClose = MatchJsonBrace(item, pOpen);
                        if (pClose != std::wstring::npos) {
                            size_t pCur = pOpen + 1;
                            while (pCur < pClose) {
                                size_t pb = item.find(L'{', pCur);
                                if (pb == std::wstring::npos || pb >= pClose) break;
                                size_t pe = MatchJsonBrace(item, pb);
                                if (pe == std::wstring::npos || pe > pClose) break;
                                std::wstring pObj = item.substr(pb, pe - pb + 1);
                                std::wstring code = JsonString(pObj, L"code");
                                if (!code.empty()) {
                                    bool dup = false;
                                    for (const auto& ex : d.platformCodes) {
                                        if (EqualsIgnoreCase(ex, code)) { dup = true; break; }
                                    }
                                    if (!dup) d.platformCodes.push_back(code);
                                }
                                pCur = pe + 1;
                            }
                        }
                    }
                }
                std::wstring singlePlat = JsonObject(item, L"platform");
                if (!singlePlat.empty()) {
                    std::wstring code = JsonString(singlePlat, L"code");
                    if (!code.empty()) {
                        bool dup = false;
                        for (const auto& ex : d.platformCodes) {
                            if (EqualsIgnoreCase(ex, code)) { dup = true; break; }
                        }
                        if (!dup) d.platformCodes.push_back(code);
                    }
                }
                for (size_t pi = 0; pi < d.platformCodes.size(); ++pi) {
                    if (pi > 0) d.platformLabel += L", ";
                    d.platformLabel += PlatformDisplayName(d.platformCodes[pi]);
                }
                d.rawJson = std::move(item);
                list.push_back(std::move(d));
            }
            position = end + 1;
        }
        searchPos = arrayClose + 1;
    }
    return list;
}

inline std::vector<DistributionInfo> FilterDistributionsForPlatform(
    const std::vector<DistributionInfo>& all, const std::wstring& platformCode) {
    if (platformCode.empty()) return all;
    std::vector<DistributionInfo> filtered;
    for (const DistributionInfo& d : all) {
        bool matches = false;
        for (const std::wstring& code : d.platformCodes) {
            if (EqualsIgnoreCase(code, platformCode)) {
                matches = true;
                break;
            }
        }
        if (!matches && DistributionMatchesPlatform(d.rawJson, platformCode))
            matches = true;
        if (matches) filtered.push_back(d);
    }
    return filtered.empty() ? all : filtered;
}

inline int FindDistributionIndexById(const std::vector<DistributionInfo>& dists, int distId) {
    if (distId <= 0) return -1;
    for (size_t i = 0; i < dists.size(); ++i) {
        if (dists[i].id == distId) return static_cast<int>(i);
    }
    return -1;
}

inline std::wstring FormatDistributionComboLabel(const DistributionInfo& dist,
                                                 const std::wstring& typeLabel,
                                                 bool includePlatform) {
    std::wstring label = dist.version.empty() ? (L"#" + std::to_wstring(dist.id)) : dist.version;
    std::wstring suffix;
    if (!typeLabel.empty()) suffix = typeLabel;
    if (includePlatform && !dist.platformLabel.empty()) {
        if (!suffix.empty()) suffix += L", ";
        suffix += dist.platformLabel;
    }
    if (!suffix.empty()) {
        label += L"  [" + suffix + L"]";
    }
    return label;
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

struct MarkdownLink {
    std::wstring label;
    std::wstring url;
};

inline bool IsSafeWebUrl(const std::wstring& url) {
    if (url.size() > 7 && EqualsIgnoreCase(url.substr(0, 7), L"http://")) return true;
    if (url.size() > 8 && EqualsIgnoreCase(url.substr(0, 8), L"https://")) return true;
    return false;
}

inline std::wstring ExtractLabelPrefix(const wchar_t* formatTemplate) {
    if (!formatTemplate) return L"";
    std::wstring tmpl(formatTemplate);
    size_t pos = tmpl.find(L"%s");
    if (pos == std::wstring::npos) return tmpl;
    return tmpl.substr(0, pos);
}

inline void AppendRtfChar(std::string& out, wchar_t ch) {
    unsigned long code = static_cast<unsigned long>(ch);
    if (code == '\\' || code == '{' || code == '}') {
        out.push_back('\\');
        out.push_back(static_cast<char>(code));
    } else if (code == '\t') {
        out += "\\tab ";
    } else if (code >= 0x20 && code < 0x80) {
        out.push_back(static_cast<char>(code));
    } else if (code >= 0x80 && code <= 0xFFFF) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "\\u%d?", static_cast<int>(static_cast<int16_t>(code)));
        out += buf;
    } else if (code > 0xFFFF) {
        unsigned long cp = code - 0x10000UL;
        int16_t hi = static_cast<int16_t>(0xD800UL + (cp >> 10));
        int16_t lo = static_cast<int16_t>(0xDC00UL + (cp & 0x3FFUL));
        char buf[32];
        std::snprintf(buf, sizeof(buf), "\\u%d?\\u%d?", static_cast<int>(hi), static_cast<int>(lo));
        out += buf;
    }
}

inline void AppendRtfEscaped(std::string& out, const std::wstring& text) {
    for (wchar_t ch : text) AppendRtfChar(out, ch);
}

inline bool IsMarkdownEscapable(wchar_t c) {
    return c == L'\\' || c == L'`' || c == L'*' || c == L'_' || c == L'{' || c == L'}' ||
           c == L'[' || c == L']' || c == L'(' || c == L')' || c == L'#' || c == L'+' ||
           c == L'-' || c == L'.' || c == L'!' || c == L'~' || c == L'>';
}

inline bool IsWordChar(wchar_t c) {
    return std::iswalnum(c) != 0;
}

inline size_t FindClosingDelimiter(const std::wstring& s, size_t start, const wchar_t* delim,
                                   size_t delimLen, bool requireWordBoundary) {
    for (size_t i = start; i + delimLen <= s.size(); ++i) {
        if (s[i] == L'\\' && i + 1 < s.size()) {
            ++i;
            continue;
        }
        if (s[i] == L'`') {
            size_t endCode = s.find(L'`', i + 1);
            if (endCode != std::wstring::npos) {
                i = endCode;
                continue;
            }
        }
        if (s.compare(i, delimLen, delim, delimLen) == 0) {
            if (i > start && s[i - 1] == L' ') continue;
            if (delimLen == 1 && i + 1 < s.size() && s[i + 1] == delim[0]) {
                ++i;
                continue;
            }
            if (requireWordBoundary && i + delimLen < s.size() && IsWordChar(s[i + delimLen]))
                continue;
            return i;
        }
    }
    return std::wstring::npos;
}

inline void RenderInlineMarkdown(const std::wstring& text, bool toRtf,
                                 std::string* rtfOut, std::wstring* plainOut,
                                 std::vector<MarkdownLink>* links, int depth = 0) {
    if (depth > 6) {
        if (toRtf && rtfOut) AppendRtfEscaped(*rtfOut, text);
        if (plainOut) *plainOut += text;
        return;
    }
    size_t i = 0;
    const size_t n = text.size();
    while (i < n) {
        // Backslash escape
        if (text[i] == L'\\' && i + 1 < n && IsMarkdownEscapable(text[i + 1])) {
            if (toRtf && rtfOut) AppendRtfChar(*rtfOut, text[i + 1]);
            if (plainOut) plainOut->push_back(text[i + 1]);
            i += 2;
            continue;
        }
        // Inline code: `code`
        if (text[i] == L'`') {
            size_t close = text.find(L'`', i + 1);
            if (close != std::wstring::npos && close > i + 1) {
                std::wstring code = text.substr(i + 1, close - i - 1);
                if (toRtf && rtfOut) {
                    *rtfOut += "{\\f1 ";
                    AppendRtfEscaped(*rtfOut, code);
                    *rtfOut += "}";
                }
                if (plainOut) *plainOut += code;
                i = close + 1;
                continue;
            }
        }
        // Image ![alt](url) or Link [label](url)
        bool isImage = (text[i] == L'!' && i + 1 < n && text[i + 1] == L'[');
        if (isImage || text[i] == L'[') {
            size_t labelStart = isImage ? i + 2 : i + 1;
            size_t labelEnd = std::wstring::npos;
            for (size_t j = labelStart; j < n; ++j) {
                if (text[j] == L'\\' && j + 1 < n) { ++j; continue; }
                if (text[j] == L']') { labelEnd = j; break; }
            }
            if (labelEnd != std::wstring::npos && labelEnd + 1 < n && text[labelEnd + 1] == L'(') {
                size_t urlEnd = text.find(L')', labelEnd + 2);
                if (urlEnd != std::wstring::npos) {
                    std::wstring label = text.substr(labelStart, labelEnd - labelStart);
                    std::wstring url = text.substr(labelEnd + 2, urlEnd - (labelEnd + 2));
                    // Trim spaces around URL
                    while (!url.empty() && url.front() == L' ') url.erase(url.begin());
                    while (!url.empty() && url.back() == L' ') url.pop_back();
                    if (isImage) {
                        if (toRtf && rtfOut) AppendRtfEscaped(*rtfOut, label);
                        if (plainOut) *plainOut += label;
                    } else if (IsSafeWebUrl(url)) {
                        std::wstring plainLabel;
                        RenderInlineMarkdown(label, false, nullptr, &plainLabel, nullptr, depth + 1);
                        if (plainLabel.empty()) plainLabel = url;
                        if (links) links->push_back(MarkdownLink{plainLabel, url});
                        if (toRtf && rtfOut) {
                            *rtfOut += "{\\field{\\*\\fldinst{HYPERLINK \"";
                            AppendRtfEscaped(*rtfOut, url);
                            *rtfOut += "\"}}{\\fldrslt{\\cf2\\ul ";
                            RenderInlineMarkdown(label, true, rtfOut, nullptr, nullptr, depth + 1);
                            *rtfOut += "}}}";
                        }
                        if (plainOut) *plainOut += plainLabel;
                    } else {
                        RenderInlineMarkdown(label, toRtf, rtfOut, plainOut, links, depth + 1);
                    }
                    i = urlEnd + 1;
                    continue;
                }
            }
        }
        // Bold + Italic: ***text***
        if (i + 3 < n && text.compare(i, 3, L"***") == 0 && text[i + 3] != L' ') {
            size_t close = FindClosingDelimiter(text, i + 3, L"***", 3, false);
            if (close != std::wstring::npos && close > i + 3) {
                std::wstring inner = text.substr(i + 3, close - (i + 3));
                if (toRtf && rtfOut) *rtfOut += "{\\b\\i ";
                RenderInlineMarkdown(inner, toRtf, rtfOut, plainOut, links, depth + 1);
                if (toRtf && rtfOut) *rtfOut += "}";
                i = close + 3;
                continue;
            }
        }
        // Bold: **text**
        if (i + 2 < n && text.compare(i, 2, L"**") == 0 && text[i + 2] != L' ') {
            size_t close = FindClosingDelimiter(text, i + 2, L"**", 2, false);
            if (close != std::wstring::npos && close > i + 2) {
                std::wstring inner = text.substr(i + 2, close - (i + 2));
                if (toRtf && rtfOut) *rtfOut += "{\\b ";
                RenderInlineMarkdown(inner, toRtf, rtfOut, plainOut, links, depth + 1);
                if (toRtf && rtfOut) *rtfOut += "}";
                i = close + 2;
                continue;
            }
        }
        // Bold: __text__ (word-boundary safe)
        if (i + 2 < n && text.compare(i, 2, L"__") == 0 && text[i + 2] != L' ' &&
            (i == 0 || !IsWordChar(text[i - 1]))) {
            size_t close = FindClosingDelimiter(text, i + 2, L"__", 2, true);
            if (close != std::wstring::npos && close > i + 2) {
                std::wstring inner = text.substr(i + 2, close - (i + 2));
                if (toRtf && rtfOut) *rtfOut += "{\\b ";
                RenderInlineMarkdown(inner, toRtf, rtfOut, plainOut, links, depth + 1);
                if (toRtf && rtfOut) *rtfOut += "}";
                i = close + 2;
                continue;
            }
        }
        // Strikethrough: ~~text~~
        if (i + 2 < n && text.compare(i, 2, L"~~") == 0 && text[i + 2] != L' ') {
            size_t close = FindClosingDelimiter(text, i + 2, L"~~", 2, false);
            if (close != std::wstring::npos && close > i + 2) {
                std::wstring inner = text.substr(i + 2, close - (i + 2));
                if (toRtf && rtfOut) *rtfOut += "{\\strike ";
                RenderInlineMarkdown(inner, toRtf, rtfOut, plainOut, links, depth + 1);
                if (toRtf && rtfOut) *rtfOut += "}";
                i = close + 2;
                continue;
            }
        }
        // Italic: *text*
        if (text[i] == L'*' && i + 1 < n && text[i + 1] != L' ' && text[i + 1] != L'*') {
            size_t close = FindClosingDelimiter(text, i + 1, L"*", 1, false);
            if (close != std::wstring::npos && close > i + 1) {
                std::wstring inner = text.substr(i + 1, close - (i + 1));
                if (toRtf && rtfOut) *rtfOut += "{\\i ";
                RenderInlineMarkdown(inner, toRtf, rtfOut, plainOut, links, depth + 1);
                if (toRtf && rtfOut) *rtfOut += "}";
                i = close + 1;
                continue;
            }
        }
        // Italic: _text_ (word-boundary safe so windows_xp is never touched)
        if (text[i] == L'_' && i + 1 < n && text[i + 1] != L' ' && text[i + 1] != L'_' &&
            (i == 0 || !IsWordChar(text[i - 1]))) {
            size_t close = FindClosingDelimiter(text, i + 1, L"_", 1, true);
            if (close != std::wstring::npos && close > i + 1) {
                std::wstring inner = text.substr(i + 1, close - (i + 1));
                if (toRtf && rtfOut) *rtfOut += "{\\i ";
                RenderInlineMarkdown(inner, toRtf, rtfOut, plainOut, links, depth + 1);
                if (toRtf && rtfOut) *rtfOut += "}";
                i = close + 1;
                continue;
            }
        }

        if (toRtf && rtfOut) AppendRtfChar(*rtfOut, text[i]);
        if (plainOut) plainOut->push_back(text[i]);
        ++i;
    }
}

inline std::vector<std::wstring> SplitMarkdownLines(const std::wstring& markdown) {
    std::vector<std::wstring> lines;
    std::wstring current;
    for (size_t i = 0; i < markdown.size(); ++i) {
        wchar_t c = markdown[i];
        if (c == L'\r') {
            if (i + 1 < markdown.size() && markdown[i + 1] == L'\n') ++i;
            lines.push_back(std::move(current));
            current.clear();
        } else if (c == L'\n') {
            lines.push_back(std::move(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    lines.push_back(std::move(current));
    return lines;
}

inline bool IsHorizontalRuleLine(const std::wstring& trimmed) {
    if (trimmed.size() < 3) return false;
    wchar_t marker = trimmed[0];
    if (marker != L'-' && marker != L'*' && marker != L'_') return false;
    int count = 0;
    for (wchar_t c : trimmed) {
        if (c == marker) ++count;
        else if (c != L' ' && c != L'\t') return false;
    }
    return count >= 3;
}

inline int ParseHeadingLevel(const std::wstring& trimmed, std::wstring& bodyOut) {
    size_t hashes = 0;
    while (hashes < trimmed.size() && hashes < 6 && trimmed[hashes] == L'#') ++hashes;
    if (hashes == 0 || hashes >= trimmed.size() || trimmed[hashes] != L' ') return 0;
    size_t start = hashes + 1;
    while (start < trimmed.size() && trimmed[start] == L' ') ++start;
    bodyOut = trimmed.substr(start);
    while (!bodyOut.empty() && bodyOut.back() == L'#') bodyOut.pop_back();
    while (!bodyOut.empty() && bodyOut.back() == L' ') bodyOut.pop_back();
    return static_cast<int>(hashes);
}

inline bool ParseUnorderedListItem(const std::wstring& line, int& indentLevel, std::wstring& bodyOut) {
    size_t spaces = 0;
    while (spaces < line.size() && (line[spaces] == L' ' || line[spaces] == L'\t'))
        spaces += (line[spaces] == L'\t' ? 2 : 1);
    size_t pos = 0;
    while (pos < line.size() && (line[pos] == L' ' || line[pos] == L'\t')) ++pos;
    if (pos + 1 < line.size() &&
        (line[pos] == L'-' || line[pos] == L'*' || line[pos] == L'+') &&
        (line[pos + 1] == L' ' || line[pos + 1] == L'\t')) {
        indentLevel = static_cast<int>(spaces / 2);
        size_t start = pos + 2;
        while (start < line.size() && (line[start] == L' ' || line[start] == L'\t')) ++start;
        bodyOut = line.substr(start);
        return true;
    }
    return false;
}

inline bool ParseOrderedListItem(const std::wstring& line, int& indentLevel,
                                 std::wstring& prefixOut, std::wstring& bodyOut) {
    size_t spaces = 0;
    size_t pos = 0;
    while (pos < line.size() && (line[pos] == L' ' || line[pos] == L'\t')) {
        spaces += (line[pos] == L'\t' ? 2 : 1);
        ++pos;
    }
    size_t digitStart = pos;
    while (pos < line.size() && line[pos] >= L'0' && line[pos] <= L'9') ++pos;
    if (pos > digitStart && pos + 1 < line.size() &&
        (line[pos] == L'.' || line[pos] == L')') && line[pos + 1] == L' ') {
        indentLevel = static_cast<int>(spaces / 2);
        prefixOut = line.substr(digitStart, pos - digitStart + 1);
        size_t start = pos + 2;
        while (start < line.size() && line[start] == L' ') ++start;
        bodyOut = line.substr(start);
        return true;
    }
    return false;
}

inline std::wstring TrimLineSpaces(const std::wstring& line) {
    size_t start = 0;
    while (start < line.size() && (line[start] == L' ' || line[start] == L'\t')) ++start;
    size_t end = line.size();
    while (end > start && (line[end - 1] == L' ' || line[end - 1] == L'\t')) --end;
    return line.substr(start, end - start);
}

inline std::wstring MarkdownToPlainText(const std::wstring& markdown, bool singleLine = false) {
    std::vector<std::wstring> lines = SplitMarkdownLines(markdown);
    std::wstring out;
    bool inCodeFence = false;
    bool prevBlank = true;

    for (size_t idx = 0; idx < lines.size(); ++idx) {
        std::wstring trimmed = TrimLineSpaces(lines[idx]);
        if (trimmed.size() >= 3 && trimmed.compare(0, 3, L"```") == 0) {
            inCodeFence = !inCodeFence;
            continue;
        }
        if (trimmed.empty()) {
            if (!singleLine && !out.empty() && !prevBlank) {
                out += L"\r\n";
                prevBlank = true;
            }
            continue;
        }

        std::wstring rendered;
        if (inCodeFence) {
            rendered = lines[idx];
        } else if (IsHorizontalRuleLine(trimmed)) {
            if (singleLine) continue;
            rendered = L"---";
        } else {
            std::wstring headingBody;
            std::wstring listBody;
            std::wstring orderedPrefix;
            int indent = 0;
            if (ParseHeadingLevel(trimmed, headingBody) > 0) {
                RenderInlineMarkdown(headingBody, false, nullptr, &rendered, nullptr);
            } else if (trimmed[0] == L'>') {
                size_t q = 1;
                if (q < trimmed.size() && trimmed[q] == L' ') ++q;
                RenderInlineMarkdown(trimmed.substr(q), false, nullptr, &rendered, nullptr);
            } else if (ParseUnorderedListItem(lines[idx], indent, listBody)) {
                if (!singleLine) rendered += L"\x2022 ";
                RenderInlineMarkdown(listBody, false, nullptr, &rendered, nullptr);
            } else if (ParseOrderedListItem(lines[idx], indent, orderedPrefix, listBody)) {
                if (!singleLine) rendered += orderedPrefix + L" ";
                RenderInlineMarkdown(listBody, false, nullptr, &rendered, nullptr);
            } else {
                RenderInlineMarkdown(trimmed, false, nullptr, &rendered, nullptr);
            }
        }

        if (rendered.empty()) continue;
        if (!out.empty()) {
            if (singleLine) {
                if (out.back() != L' ') out.push_back(L' ');
            } else {
                out += L"\r\n";
            }
        }
        out += rendered;
        prevBlank = false;
    }

    if (singleLine) {
        std::wstring collapsed;
        collapsed.reserve(out.size());
        bool lastSpace = false;
        for (wchar_t c : out) {
            bool isSpace = (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n');
            if (isSpace) {
                if (!collapsed.empty() && !lastSpace) collapsed.push_back(L' ');
                lastSpace = true;
            } else {
                collapsed.push_back(c);
                lastSpace = false;
            }
        }
        while (!collapsed.empty() && collapsed.back() == L' ') collapsed.pop_back();
        return collapsed;
    }
    return out;
}

inline std::string MarkdownToRtf(const std::wstring& labelPrefix,
                                 const std::wstring& markdown,
                                 int baseHalfPt = 18,
                                 std::vector<MarkdownLink>* outLinks = nullptr) {
    if (outLinks) outLinks->clear();
    char fsBuf[32];
    std::snprintf(fsBuf, sizeof(fsBuf), "%d", baseHalfPt);
    std::string rtf;
    rtf.reserve(markdown.size() * 2 + 256);
    rtf += "{\\rtf1\\ansi\\ansicpg1251\\deff0"
           "{\\fonttbl{\\f0\\fswiss\\fcharset0 Tahoma;}{\\f1\\fmodern\\fcharset0 Courier New;}}"
           "{\\colortbl;\\red0\\green0\\blue0;\\red0\\green102\\blue204;\\red96\\green96\\blue96;}"
           "\\viewkind4\\uc1\\pard\\f0\\fs";
    rtf += fsBuf;
    rtf += "\\cf1 ";

    std::vector<std::wstring> lines = SplitMarkdownLines(markdown);
    size_t firstNonEmpty = lines.size();
    for (size_t i = 0; i < lines.size(); ++i) {
        if (!TrimLineSpaces(lines[i]).empty()) {
            firstNonEmpty = i;
            break;
        }
    }

    bool prefixInline = false;
    if (!labelPrefix.empty()) {
        if (firstNonEmpty < lines.size()) {
            std::wstring firstTrimmed = TrimLineSpaces(lines[firstNonEmpty]);
            std::wstring dummyBody, dummyPrefix;
            int dummyIndent = 0;
            bool startsWithBlock =
                (firstTrimmed.size() >= 3 && firstTrimmed.compare(0, 3, L"```") == 0) ||
                ParseHeadingLevel(firstTrimmed, dummyBody) > 0 ||
                firstTrimmed[0] == L'>' ||
                IsHorizontalRuleLine(firstTrimmed) ||
                ParseUnorderedListItem(lines[firstNonEmpty], dummyIndent, dummyBody) ||
                ParseOrderedListItem(lines[firstNonEmpty], dummyIndent, dummyPrefix, dummyBody);
            prefixInline = !startsWithBlock;
        }
        AppendRtfEscaped(rtf, labelPrefix);
        if (!prefixInline && firstNonEmpty < lines.size()) {
            rtf += "\\par\\pard\\f0\\fs";
            rtf += fsBuf;
            rtf += "\\cf1 ";
        }
    }

    bool inCodeFence = false;
    bool firstBlockEmitted = false;
    bool pendingParaGap = false;

    auto startParagraph = [&](int leftIndentTwips, bool extraGap) {
        if (firstBlockEmitted) {
            rtf += "\\par";
        }
        if (firstBlockEmitted || !prefixInline) {
            rtf += "\\pard\\f0\\fs";
            rtf += fsBuf;
            rtf += "\\cf1";
            if (extraGap) rtf += "\\sb90";
            if (leftIndentTwips > 0) {
                char liBuf[32];
                std::snprintf(liBuf, sizeof(liBuf), "\\li%d", leftIndentTwips);
                rtf += liBuf;
            }
            rtf += " ";
        }
        firstBlockEmitted = true;
        prefixInline = false;
        pendingParaGap = false;
    };

    for (size_t idx = firstNonEmpty; idx < lines.size(); ++idx) {
        std::wstring trimmed = TrimLineSpaces(lines[idx]);
        if (trimmed.size() >= 3 && trimmed.compare(0, 3, L"```") == 0) {
            inCodeFence = !inCodeFence;
            if (inCodeFence && firstBlockEmitted) pendingParaGap = true;
            else if (!inCodeFence) pendingParaGap = true;
            continue;
        }
        if (trimmed.empty()) {
            if (firstBlockEmitted) pendingParaGap = true;
            continue;
        }

        if (inCodeFence) {
            startParagraph(180, pendingParaGap);
            rtf += "{\\f1 ";
            AppendRtfEscaped(rtf, lines[idx]);
            rtf += "}";
            continue;
        }

        if (IsHorizontalRuleLine(trimmed)) {
            startParagraph(0, pendingParaGap);
            rtf += "{\\cf3 \\u8212?\\u8212?\\u8212?\\u8212?\\u8212?\\u8212?\\u8212?\\u8212?}";
            pendingParaGap = true;
            continue;
        }

        std::wstring headingBody;
        int headingLevel = ParseHeadingLevel(trimmed, headingBody);
        if (headingLevel > 0) {
            startParagraph(0, firstBlockEmitted);
            int hFs = headingLevel == 1 ? (baseHalfPt + 6)
                    : (headingLevel == 2 ? (baseHalfPt + 3) : baseHalfPt);
            char hBuf[32];
            std::snprintf(hBuf, sizeof(hBuf), "{\\b\\fs%d ", hFs);
            rtf += hBuf;
            RenderInlineMarkdown(headingBody, true, &rtf, nullptr, outLinks);
            rtf += "}";
            pendingParaGap = true;
            continue;
        }

        if (trimmed[0] == L'>') {
            size_t q = 1;
            if (q < trimmed.size() && trimmed[q] == L' ') ++q;
            startParagraph(240, pendingParaGap);
            rtf += "{\\i\\cf3 ";
            RenderInlineMarkdown(trimmed.substr(q), true, &rtf, nullptr, outLinks);
            rtf += "}";
            continue;
        }

        std::wstring listBody;
        int indentLevel = 0;
        if (ParseUnorderedListItem(lines[idx], indentLevel, listBody)) {
            startParagraph(180 + indentLevel * 180, pendingParaGap);
            rtf += "\\u8226? ";
            RenderInlineMarkdown(listBody, true, &rtf, nullptr, outLinks);
            continue;
        }

        std::wstring orderedPrefix;
        if (ParseOrderedListItem(lines[idx], indentLevel, orderedPrefix, listBody)) {
            startParagraph(180 + indentLevel * 180, pendingParaGap);
            AppendRtfEscaped(rtf, orderedPrefix);
            rtf += " ";
            RenderInlineMarkdown(listBody, true, &rtf, nullptr, outLinks);
            continue;
        }

        // Normal paragraph line
        startParagraph(0, pendingParaGap);
        RenderInlineMarkdown(trimmed, true, &rtf, nullptr, outLinks);
    }

    rtf += "}";
    return rtf;
}

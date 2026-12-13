#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../src/core_helpers.hpp"
#include "../src/translations.hpp"

namespace {

int g_passed = 0;
int g_failed = 0;

void Check(bool condition, const char* expr, int line) {
    if (condition) {
        ++g_passed;
    } else {
        ++g_failed;
        std::fprintf(stderr, "FAIL [line %d]: %s\n", line, expr);
    }
}

#define EXPECT(cond) Check((cond), #cond, __LINE__)

void AppendLe16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void AppendLe32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

void AppendCentralDirEntry(std::vector<uint8_t>& cd,
                           const std::string& name,
                           uint32_t uncompressedSize,
                           uint16_t flags = 0) {
    AppendLe32(cd, 0x02014b50U); // signature
    AppendLe16(cd, 20);          // version made by
    AppendLe16(cd, 20);          // version needed
    AppendLe16(cd, flags);       // general purpose bit flag
    AppendLe16(cd, 8);           // compression method (deflate)
    AppendLe16(cd, 0);           // mod time
    AppendLe16(cd, 0);           // mod date
    AppendLe32(cd, 0);           // crc32
    AppendLe32(cd, uncompressedSize); // compressed size
    AppendLe32(cd, uncompressedSize); // uncompressed size
    AppendLe16(cd, static_cast<uint16_t>(name.size()));
    AppendLe16(cd, 0);           // extra len
    AppendLe16(cd, 0);           // comment len
    AppendLe16(cd, 0);           // disk number
    AppendLe16(cd, 0);           // internal attr
    AppendLe32(cd, 0);           // external attr
    AppendLe32(cd, 0);           // local header offset
    cd.insert(cd.end(), name.begin(), name.end());
}

std::wstring DecodeAsciiName(const char* raw, size_t len, bool) {
    std::wstring out;
    out.reserve(len);
    for (size_t i = 0; i < len; ++i)
        out.push_back(static_cast<unsigned char>(raw[i]));
    return out;
}

std::vector<std::wstring> ExtractFormatSpecifiers(const wchar_t* text) {
    std::vector<std::wstring> specs;
    for (size_t i = 0; text[i] != L'\0'; ++i) {
        if (text[i] != L'%') continue;
        if (text[i + 1] == L'%') {
            ++i;
            continue;
        }
        std::wstring spec(1, L'%');
        ++i;
        while (text[i] == L'l' || text[i] == L'h' || text[i] == L'0' ||
               (text[i] >= L'1' && text[i] <= L'9') || text[i] == L'.') {
            spec.push_back(text[i]);
            ++i;
        }
        if (text[i] != L'\0') spec.push_back(text[i]);
        specs.push_back(spec);
    }
    return specs;
}

void TestJsonNullHandlingAndNestedObjects() {
    // Regression test for API v3 where version/icon_url/description/lunabox_manifest can be null,
    // and nested user/platforms/categories objects also have id/description/icon_url keys.
    const std::wstring v3AppsPage =
        L"{\"count\":2,\"next\":\"https://api.lunastore.app/v3/apps/?limit=2&offset=2\","
        L"\"previous\":null,\"results\":["
        L"{\"id\":938,\"title\":\"CoolPlayer\",\"description\":null,"
        L"\"screenshot_urls\":[],\"icon_url\":null,"
        L"\"user\":{\"id\":513,\"username\":\"robman\",\"description\":\"nested user desc\"},"
        L"\"version\":null,"
        L"\"platforms\":[{\"id\":1,\"code\":\"windows_xp\",\"name\":\"Windows XP\"}],"
        L"\"categories\":[{\"id\":3,\"name\":\"Multimedia\",\"icon_url\":\"https://lunastore.app/cat.png\"}]},"
        L"{\"id\":42,\"title\":\"7-Zip\",\"description\":\"Line1\\nLine2\\t\\\"quoted\\\"\","
        L"\"screenshot_urls\":[\"https://spire.lunastore.app/s1.png\",\"https://spire.lunastore.app/s2.png\"],"
        L"\"icon_url\":\"https://spire.lunastore.app/icon.png\","
        L"\"user\":{\"id\":20,\"username\":\"mryoshi\",\"description\":\"u\"},"
        L"\"version\":\"26.06\","
        L"\"platforms\":[{\"id\":1,\"code\":\"windows_xp\",\"name\":\"Windows XP\"}],"
        L"\"categories\":[{\"id\":2,\"name\":\"Utilities\",\"icon_url\":\"https://lunastore.app/util.png\"}]}"
        L"]}";

    EXPECT(PageHasNext(v3AppsPage));
    EXPECT(!PageHasNext(L"{\"count\":1,\"next\":null,\"previous\":null,\"results\":[]}"));
    EXPECT(!PageHasNext(L"{\"count\":1,\"next\":   null,\"results\":[]}"));

    std::vector<AppRow> apps = ParseApps(v3AppsPage);
    EXPECT(apps.size() == 2);
    if (apps.size() == 2) {
        EXPECT(apps[0].id == 938);
        EXPECT(apps[0].name == L"CoolPlayer");
        EXPECT(apps[0].version.empty());     // must NOT grab "platforms"
        EXPECT(apps[0].iconUrl.empty());     // must NOT grab category icon_url
        EXPECT(apps[0].description.empty()); // must NOT grab user description
        EXPECT(apps[0].screenshotUrls.empty());

        EXPECT(apps[1].id == 42);
        EXPECT(apps[1].name == L"7-Zip");
        EXPECT(apps[1].version == L"26.06");
        EXPECT(apps[1].description == L"Line1\nLine2\t\"quoted\"");
        EXPECT(apps[1].iconUrl == L"https://spire.lunastore.app/icon.png");
        EXPECT(apps[1].screenshotUrls.size() == 2);
        EXPECT(apps[1].screenshotUrls[0] == L"https://spire.lunastore.app/s1.png");
        EXPECT(apps[1].screenshotUrls[1] == L"https://spire.lunastore.app/s2.png");
    }

    // Multi-page concatenation test
    std::wstring multiPage =
        L"{\"count\":2,\"next\":\"https://api.lunastore.app/v3/apps/?offset=1\",\"results\":["
        L"{\"id\":1,\"title\":\"First\",\"version\":\"1.0\",\"description\":\"A\",\"screenshot_urls\":[],\"icon_url\":null}]}"
        L"{\"count\":2,\"next\":null,\"results\":["
        L"{\"id\":2,\"title\":\"Second\",\"version\":\"2.0\",\"description\":\"B\",\"screenshot_urls\":[],\"icon_url\":null}]}";
    std::vector<AppRow> multiApps = ParseApps(multiPage);
    EXPECT(multiApps.size() == 2);
    EXPECT(multiApps[0].id == 1 && multiApps[1].id == 2);
}

void TestCategoriesAndDistributions() {
    const std::wstring v3Categories =
        L"{\"count\":2,\"next\":null,\"previous\":null,\"results\":["
        L"{\"id\":9,\"name\":\"Editor's choice\",\"description\":\"Top\",\"icon_url\":\"https://lunastore.app/top.png\",\"banner_url\":null},"
        L"{\"id\":16,\"name\":\"System\",\"description\":\"Sys\",\"icon_url\":null,\"banner_url\":null}"
        L"]}";
    std::vector<CategoryRow> cats = ParseCategories(v3Categories);
    EXPECT(cats.size() == 2);
    if (cats.size() == 2) {
        EXPECT(cats[0].id == 9);
        EXPECT(cats[0].name == L"Editor's choice");
        EXPECT(cats[0].iconUrl == L"https://lunastore.app/top.png");
        EXPECT(cats[1].id == 16);
        EXPECT(cats[1].name == L"System");
        EXPECT(cats[1].iconUrl.empty());
    }

    // First distribution has download_url: null; second has a real download_url and null manifest.
    const std::wstring v3Dists =
        L"{\"count\":2,\"next\":null,\"previous\":null,\"results\":["
        L"{\"id\":100,\"app\":403,\"version\":\"2.0\",\"download_url\":null,\"has_download\":false,"
        L"\"lunabox_manifest\":null,\"platform\":{\"id\":1,\"code\":\"windows_xp\"}},"
        L"{\"id\":4760,\"app\":403,\"version\":\"1.0\","
        L"\"download_url\":\"https://api.lunastore.app/v3/distributions/4760/download/\","
        L"\"has_download\":true,\"lunabox_manifest\":null,\"platform\":{\"id\":1,\"code\":\"windows_xp\"}}"
        L"]}";
    std::wstring dist = FirstDownloadableDistribution(v3Dists);
    EXPECT(!dist.empty());
    EXPECT(JsonInteger(dist, L"id") == 4760);
    EXPECT(JsonString(dist, L"version") == L"1.0");
    EXPECT(JsonString(dist, L"download_url") == L"https://api.lunastore.app/v3/distributions/4760/download/");
    EXPECT(JsonObject(dist, L"lunabox_manifest").empty()); // must NOT skip null and grab "platform"
}

void TestSafeArchivePathAndZipResolver() {
    std::wstring p1 = L"OldYM-Desktop/OldYM.exe";
    EXPECT(SafeArchivePath(p1) && p1 == L"OldYM-Desktop\\OldYM.exe");

    std::wstring bad1 = L"../evil.exe";
    std::wstring bad2 = L"sub/../../evil.exe";
    std::wstring bad3 = L"/absolute/evil.exe";
    std::wstring bad4 = L"C:\\Windows\\evil.exe";
    std::wstring bad5 = L"";
    EXPECT(!SafeArchivePath(bad1));
    EXPECT(!SafeArchivePath(bad2));
    EXPECT(!SafeArchivePath(bad3));
    EXPECT(!SafeArchivePath(bad4));
    EXPECT(!SafeArchivePath(bad5));

    // Build synthetic ZIP Central Directory matching the OldYM bug:
    // Manifest says "OldYM-Desktop/OldYM.exe", but ZIP has "OldYM.exe" at root.
    std::vector<uint8_t> cd;
    AppendCentralDirEntry(cd, "assets/", 0);
    AppendCentralDirEntry(cd, "assets/oldym.ico", 1024);
    AppendCentralDirEntry(cd, "../zipslip.exe", 999);
    AppendCentralDirEntry(cd, "OldYM.exe", 512000, 0x0800);
    AppendCentralDirEntry(cd, "lib/helper.exe", 12000);

    std::vector<ZipFileEntry> entries =
        ParseZipCentralDirectory(cd.data(), cd.size(), 5, DecodeAsciiName);
    // Directory entry ("assets/") and Zip Slip ("../zipslip.exe") must be filtered out.
    EXPECT(entries.size() == 3);
    EXPECT(entries[1].path == L"OldYM.exe" && entries[1].uncompressedSize == 512000);

    // Mismatched folder in manifest resolves cleanly to root OldYM.exe
    EXPECT(ResolveZipExecutable(entries, L"OldYM-Desktop\\OldYM.exe") == L"OldYM.exe");
    // Exact match still wins
    EXPECT(ResolveZipExecutable(entries, L"lib\\helper.exe") == L"lib\\helper.exe");
    // Unknown name falls back to shallowest .exe
    EXPECT(ResolveZipExecutable(entries, L"nonexistent.exe") == L"OldYM.exe");
}

void TestVersionsAndFormatters() {
    EXPECT(CompareVersions(L"1.0", L"1.0.0") == 0);
    EXPECT(CompareVersions(L"1.0.0", L"1.0.1") < 0);
    EXPECT(CompareVersions(L"2.10", L"2.2") > 0);
    EXPECT(CompareVersions(L"v2025.09.28", L"v2026.01.01") < 0);

    EXPECT(FormatByteSize(512) == L"512 B");
    EXPECT(FormatByteSize(2048) == L"2.0 KB");
    EXPECT(FormatByteSize(1024ULL * 1024ULL) == L"1.00 MB");
    EXPECT(FormatTransferSpeed(0.0) == L"0 B/s");
    EXPECT(FormatTransferSpeed(2048.0) == L"2.0 KB/s");
    EXPECT(FormatEtaSeconds(5) == L"00:05");
    EXPECT(FormatEtaSeconds(125) == L"02:05");
    EXPECT(FormatEtaSeconds(3661) == L"1:01:01");
}

void TestTranslationsIntegrity() {
    const wchar_t* langs[] = {L"en", L"ru", L"ua", L"be", L"kk"};
    for (int id = 0; id < l10n::STR_COUNT; ++id) {
        l10n::SetLanguage(L"en");
        const wchar_t* enText = l10n::Tr(static_cast<l10n::StringId>(id));
        EXPECT(enText != nullptr && enText[0] != L'\0');
        std::vector<std::wstring> enSpecs = ExtractFormatSpecifiers(enText);

        for (const wchar_t* lang : langs) {
            l10n::SetLanguage(lang);
            const wchar_t* text = l10n::Tr(static_cast<l10n::StringId>(id));
            EXPECT(text != nullptr && text[0] != L'\0');
            std::vector<std::wstring> specs = ExtractFormatSpecifiers(text);
            EXPECT(specs == enSpecs);
        }
    }
    l10n::SetLanguage(L"en");
}

void TestGitHubReleaseParserAndSha256() {
    const std::wstring ghRelease =
        L"{\"tag_name\":\"v1.2.0\",\"name\":\"LunaBox v1.2.0\",\"assets\":["
        L"{\"name\":\"lunabox.exe.sha256\",\"size\":78,"
        L"\"browser_download_url\":\"https://github.com/DanielMTeam/lunabox/releases/download/v1.2.0/lunabox.exe.sha256\"},"
        L"{\"name\":\"lunabox.exe\",\"size\":10894562,"
        L"\"browser_download_url\":\"https://github.com/DanielMTeam/lunabox/releases/download/v1.2.0/lunabox.exe\"}"
        L"]}";
    ReleaseInfo rel;
    EXPECT(ParseGitHubRelease(ghRelease, rel));
    EXPECT(rel.tagName == L"v1.2.0");
    EXPECT(rel.assetSize == 10894562);
    EXPECT(rel.downloadUrl == L"https://github.com/DanielMTeam/lunabox/releases/download/v1.2.0/lunabox.exe");
    EXPECT(rel.sha256Url == L"https://github.com/DanielMTeam/lunabox/releases/download/v1.2.0/lunabox.exe.sha256");
    EXPECT(CompareVersions(rel.tagName, L"1.0.0") > 0);
    EXPECT(CompareVersions(rel.tagName, L"1.2.0") == 0);
    EXPECT(CompareVersions(rel.tagName, L"1.3.0") < 0);

    // Release without any .exe asset must return false
    ReleaseInfo emptyRel;
    EXPECT(!ParseGitHubRelease(L"{\"tag_name\":\"v1.2.0\",\"assets\":[]}", emptyRel));

    // SHA-256 token extraction from standard sha256sum output
    const std::wstring shaLine =
        L"  A1B2C3D4E5F60718293A4B5C6D7E8F90A1B2C3D4E5F60718293A4B5C6D7E8F90  lunabox.exe\n";
    EXPECT(ExtractSha256Token(shaLine) ==
           L"a1b2c3d4e5f60718293a4b5c6d7e8f90a1b2c3d4e5f60718293a4b5c6d7e8f90");
    EXPECT(ExtractSha256Token(L"short123").empty());
}

void TestPlatformDetectionAndFiltering() {
    // Windows version mapping -> LunaStore API v3 platform codes
    EXPECT(PlatformCodeForWindowsVersion(5, 0) == L"windows_xp");    // Windows 2000
    EXPECT(PlatformCodeForWindowsVersion(5, 1) == L"windows_xp");    // Windows XP
    EXPECT(PlatformCodeForWindowsVersion(5, 2) == L"windows_xp");    // Windows XP x64 / 2003
    EXPECT(PlatformCodeForWindowsVersion(6, 0) == L"windows_vista"); // Windows Vista
    EXPECT(PlatformCodeForWindowsVersion(6, 1) == L"windows_7");     // Windows 7
    EXPECT(PlatformCodeForWindowsVersion(6, 2) == L"windows_7");     // Windows 8
    EXPECT(PlatformCodeForWindowsVersion(6, 3) == L"windows_7");     // Windows 8.1
    EXPECT(PlatformCodeForWindowsVersion(10, 0) == L"windows_7");    // Windows 10/11

    // Display names
    EXPECT(PlatformDisplayName(L"windows_xp") == L"Windows XP");
    EXPECT(PlatformDisplayName(L"windows_vista") == L"Windows Vista");
    EXPECT(PlatformDisplayName(L"windows_7") == L"Windows 7");
    EXPECT(PlatformDisplayName(L"custom_os") == L"custom_os");

    // Preference resolution
    EXPECT(ResolveActivePlatformCode(L"auto", L"windows_xp") == L"windows_xp");
    EXPECT(ResolveActivePlatformCode(L"auto", L"windows_7") == L"windows_7");
    EXPECT(ResolveActivePlatformCode(L"all", L"windows_xp").empty());
    EXPECT(ResolveActivePlatformCode(L"windows_xp", L"windows_7") == L"windows_xp");
    EXPECT(ResolveActivePlatformCode(L"windows_vista", L"windows_xp") == L"windows_vista");
    EXPECT(ResolveActivePlatformCode(L"windows_7", L"windows_xp") == L"windows_7");
    EXPECT(ResolveActivePlatformCode(L"unknown_pref", L"windows_vista") == L"windows_vista");

    // Platform-aware FirstDownloadableDistribution:
    // #1 is windows_7 (downloadable), #2 is windows_xp (download_url: null), #3 is windows_xp (downloadable)
    const std::wstring multiPlatDists =
        L"{\"count\":3,\"next\":null,\"previous\":null,\"results\":["
        L"{\"id\":10,\"app\":5,\"version\":\"7.0\",\"download_url\":\"https://api.lunastore.app/v3/distributions/10/download/\","
        L"\"has_download\":true,\"lunabox_manifest\":null,\"platform\":{\"id\":2,\"code\":\"windows_7\"}},"
        L"{\"id\":11,\"app\":5,\"version\":\"1.0\",\"download_url\":null,"
        L"\"has_download\":false,\"lunabox_manifest\":null,\"platform\":{\"id\":1,\"code\":\"windows_xp\"}},"
        L"{\"id\":12,\"app\":5,\"version\":\"2.0\",\"download_url\":\"https://api.lunastore.app/v3/distributions/12/download/\","
        L"\"has_download\":true,\"lunabox_manifest\":null,\"platform\":{\"id\":1,\"code\":\"windows_xp\"}}"
        L"]}";

    std::wstring xpDist = FirstDownloadableDistribution(multiPlatDists, L"windows_xp");
    EXPECT(JsonInteger(xpDist, L"id") == 12);
    EXPECT(JsonString(xpDist, L"version") == L"2.0");

    std::wstring win7Dist = FirstDownloadableDistribution(multiPlatDists, L"windows_7");
    EXPECT(JsonInteger(win7Dist, L"id") == 10);
    EXPECT(JsonString(win7Dist, L"version") == L"7.0");

    // When preferred platform is not present, fall back to first downloadable distribution
    std::wstring vistaFallback = FirstDownloadableDistribution(multiPlatDists, L"windows_vista");
    EXPECT(JsonInteger(vistaFallback, L"id") == 10);

    // Empty preferred platform ("all") picks first downloadable distribution
    std::wstring anyDist = FirstDownloadableDistribution(multiPlatDists, L"");
    EXPECT(JsonInteger(anyDist, L"id") == 10);
}

void TestPaginationHelpers() {
    EXPECT(PageTotalCount(L"{\"count\":865,\"next\":\"https://api.lunastore.app/v3/apps/?offset=100\"}") == 865);
    EXPECT(PageTotalCount(L"{\"count\":0,\"next\":null}") == 0);
    EXPECT(PageTotalCount(L"{\"next\":null}") == 0);

    std::vector<int> xpOffsets = BuildRemainingPageOffsets(865, 100);
    EXPECT(xpOffsets.size() == 8);
    if (xpOffsets.size() == 8) {
        EXPECT(xpOffsets[0] == 100);
        EXPECT(xpOffsets[1] == 200);
        EXPECT(xpOffsets[7] == 800);
    }

    std::vector<int> exactOffsets = BuildRemainingPageOffsets(200, 100);
    EXPECT(exactOffsets.size() == 1 && exactOffsets[0] == 100);

    std::vector<int> singlePage = BuildRemainingPageOffsets(100, 100);
    EXPECT(singlePage.empty());

    std::vector<int> emptyOffsets = BuildRemainingPageOffsets(0, 100);
    EXPECT(emptyOffsets.empty());
}

void TestMarkdownConverters() {
    EXPECT(ExtractLabelPrefix(L"Description: %s") == L"Description: ");
    EXPECT(ExtractLabelPrefix(L"\x41E\x43F\x438\x441\x430\x43D\x438\x435: %s") ==
           L"\x41E\x43F\x438\x441\x430\x43D\x438\x435: ");

    EXPECT(IsSafeWebUrl(L"https://lunastore.app/"));
    EXPECT(IsSafeWebUrl(L"http://example.com"));
    EXPECT(!IsSafeWebUrl(L"javascript:alert(1)"));
    EXPECT(!IsSafeWebUrl(L"file:///C:/Windows/win.ini"));

    // Plain text single-line mode (for ListView column)
    std::wstring sample = L"**VideoPad** — _fast_ editor for windows_xp.\n\n- **Feature 1**\n- [Site](https://lunastore.app)";
    std::wstring plainOneLine = MarkdownToPlainText(sample, true);
    EXPECT(plainOneLine.find(L"**") == std::wstring::npos);
    EXPECT(plainOneLine.find(L"\n") == std::wstring::npos);
    EXPECT(plainOneLine.find(L"VideoPad") != std::wstring::npos);
    EXPECT(plainOneLine.find(L"windows_xp") != std::wstring::npos); // underscores inside word preserved
    EXPECT(plainOneLine.find(L"Site") != std::wstring::npos);
    EXPECT(plainOneLine.find(L"https://") == std::wstring::npos);

    // Multi-line plain text keeps bullets and line breaks
    std::wstring plainMulti = MarkdownToPlainText(L"# Title\n\n- Item A\n- Item B", false);
    EXPECT(plainMulti.find(L"Title") != std::wstring::npos);
    EXPECT(plainMulti.find(L"\x2022 Item A") != std::wstring::npos);
    EXPECT(plainMulti.find(L"\x2022 Item B") != std::wstring::npos);

    // Inline code preserves literal markdown markers
    EXPECT(MarkdownToPlainText(L"Run `**raw**` now", true) == L"Run **raw** now");

    // RTF output checks
    std::vector<MarkdownLink> links;
    std::string rtf = MarkdownToRtf(
        L"Description: ",
        L"**Bold** and *italic* and ***both*** and ~~old~~ and `code` on windows_xp.\n\n"
        L"## Features\n- First item\n- [LunaStore](https://lunastore.app) and [Bad](javascript:void(0))\n"
        L"> Quote line\n```\nint x = 1;\n```",
        18, &links);
    EXPECT(rtf.rfind("{\\rtf1", 0) == 0);
    EXPECT(!rtf.empty() && rtf.back() == '}');
    EXPECT(rtf.find("{\\b Bold}") != std::string::npos);
    EXPECT(rtf.find("{\\i italic}") != std::string::npos);
    EXPECT(rtf.find("{\\b\\i both}") != std::string::npos);
    EXPECT(rtf.find("{\\strike old}") != std::string::npos);
    EXPECT(rtf.find("{\\f1 code}") != std::string::npos);
    EXPECT(rtf.find("windows_xp") != std::string::npos); // NOT italicized
    EXPECT(rtf.find("\\u8226? First item") != std::string::npos);
    EXPECT(rtf.find("HYPERLINK \"https://lunastore.app\"") != std::string::npos);
    EXPECT(rtf.find("javascript:") == std::string::npos);
    EXPECT(links.size() == 1 && links[0].label == L"LunaStore" && links[0].url == L"https://lunastore.app");

    // Cyrillic Unicode escaping in RTF
    std::string ruRtf = MarkdownToRtf(L"\x41E\x43F\x438\x441\x430\x43D\x438\x435: ",
                                      L"**\x41F\x440\x438\x432\x435\x442**", 18);
    EXPECT(ruRtf.find("{\\b \\u1055?") != std::string::npos);
}

void TestDistributionParsingAndFiltering() {
    const std::wstring json =
        L"{\"count\":4,\"next\":null,\"previous\":null,\"results\":["
        L"{\"id\":100,\"app\":151,\"version\":\"0.9\",\"download_url\":null,\"published\":\"2026-01-01T00:00:00Z\","
        L"\"lunabox_manifest\":null,\"platform\":{\"id\":1,\"code\":\"windows_xp\"}},"
        L"{\"id\":4661,\"app\":151,\"version\":\"2.7.15\",\"download_url\":\"https://api.lunastore.app/v3/distributions/4661/download/\","
        L"\"published\":\"2026-11-20T14:43:53Z\",\"lunabox_manifest\":{\"path\":\"\",\"type\":\"installer\"},"
        L"\"platform\":{\"id\":1,\"code\":\"windows_xp\"},\"platforms\":[{\"id\":1,\"code\":\"windows_xp\"}]},"
        L"{\"id\":4660,\"app\":151,\"version\":\"2.7.15 (x64)\",\"download_url\":\"https://api.lunastore.app/v3/distributions/4660/download/\","
        L"\"published\":\"2026-11-20T14:43:53Z\",\"lunabox_manifest\":{\"path\":\"app.exe\",\"type\":\"program\"},"
        L"\"platform\":{\"id\":1,\"code\":\"windows_xp\"},\"platforms\":[{\"id\":1,\"code\":\"windows_xp\"},{\"id\":2,\"code\":\"windows_7\"}]},"
        L"{\"id\":4462,\"app\":151,\"version\":\"3.4.3\",\"download_url\":\"https://api.lunastore.app/v3/distributions/4462/download/\","
        L"\"published\":\"2026-11-21T09:00:00Z\",\"lunabox_manifest\":null,"
        L"\"platform\":{\"id\":2,\"code\":\"windows_7\"}}"
        L"]}";

    std::vector<DistributionInfo> parsed = ParseDistributions(json);
    EXPECT(parsed.size() == 3);
    if (parsed.size() == 3) {
        EXPECT(parsed[0].id == 4661);
        EXPECT(parsed[0].version == L"2.7.15");
        EXPECT(parsed[0].published == L"2026-11-20");
        EXPECT(parsed[0].manifestType == L"installer");
        EXPECT(parsed[0].platformLabel == L"Windows XP");

        EXPECT(parsed[1].id == 4660);
        EXPECT(parsed[1].manifestType == L"program");
        EXPECT(parsed[1].archivePath == L"app.exe");
        EXPECT(parsed[1].platformCodes.size() == 2);
        EXPECT(parsed[1].platformLabel == L"Windows XP, Windows 7");

        EXPECT(parsed[2].id == 4462);
        EXPECT(parsed[2].manifestType.empty());
        EXPECT(parsed[2].platformLabel == L"Windows 7");
    }

    std::vector<DistributionInfo> xpList = FilterDistributionsForPlatform(parsed, L"windows_xp");
    EXPECT(xpList.size() == 2);
    if (xpList.size() == 2) {
        EXPECT(xpList[0].id == 4661);
        EXPECT(xpList[1].id == 4660);
    }

    std::vector<DistributionInfo> win7List = FilterDistributionsForPlatform(parsed, L"windows_7");
    EXPECT(win7List.size() == 2);
    if (win7List.size() == 2) {
        EXPECT(win7List[0].id == 4660);
        EXPECT(win7List[1].id == 4462);
    }

    // All platforms returns everything
    EXPECT(FilterDistributionsForPlatform(parsed, L"").size() == 3);

    // Fallback when no distributions match requested platform
    EXPECT(FilterDistributionsForPlatform(parsed, L"windows_vista").size() == 3);

    EXPECT(FindDistributionIndexById(parsed, 4660) == 1);
    EXPECT(FindDistributionIndexById(parsed, 9999) == -1);
    EXPECT(FindDistributionIndexById(parsed, 0) == -1);

    EXPECT(FormatDistributionComboLabel(parsed[0], L"Installer", false) == L"2.7.15  [Installer]");
    EXPECT(FormatDistributionComboLabel(parsed[0], L"", false) == L"2.7.15");
    EXPECT(FormatDistributionComboLabel(parsed[2], L"Installer", true) == L"3.4.3  [Installer, Windows 7]");
}

} // namespace

int main() {
    TestJsonNullHandlingAndNestedObjects();
    TestCategoriesAndDistributions();
    TestSafeArchivePathAndZipResolver();
    TestVersionsAndFormatters();
    TestTranslationsIntegrity();
    TestGitHubReleaseParserAndSha256();
    TestPlatformDetectionAndFiltering();
    TestPaginationHelpers();
    TestMarkdownConverters();
    TestDistributionParsingAndFiltering();

    std::printf("LunaBox unit tests: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}

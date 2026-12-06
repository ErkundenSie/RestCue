#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../updater.hpp"
#include <cstdio>
#include <cstdlib>

namespace {
unsigned checks = 0;
void expect(bool ok, const char* description) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", description);
        std::exit(1);
    }
}
} // namespace

int main() {
    using namespace restcue;

    // --- Version parsing ---
    {
        const auto v = parseVersion("v2.7.0");
        expect(v.valid && v.major == 2 && v.minor == 7 && v.patch == 0 && v.prerelease.empty(),
               "parse standard v-prefixed SemVer");
        const auto v2 = parseVersion(" 2.8 ");
        expect(v2.valid && v2.major == 2 && v2.minor == 8 && v2.patch == 0,
               "parse 2-component version with whitespace");
        const auto v3 = parseVersion("V3.1.4.0+build.42");
        expect(v3.valid && v3.major == 3 && v3.minor == 1 && v3.patch == 4 && v3.prerelease.empty(),
               "parse 4-component version with build metadata");
        const auto pre = parseVersion("v2.8.0-beta.2");
        expect(pre.valid && pre.major == 2 && pre.minor == 8 && pre.patch == 0 && pre.prerelease == "beta.2",
               "parse prerelease version");
        expect(!parseVersion("").valid, "reject empty version");
        expect(!parseVersion("v").valid, "reject bare v");
        expect(!parseVersion("latest").valid, "reject non-numeric tag");
        expect(!parseVersion("2.7.0-").valid, "reject empty prerelease");
        expect(!parseVersion("2..0").valid, "reject malformed dots");
    }

    // --- Version comparison ---
    {
        expect(isNewerVersion(parseVersion("v2.8.0"), parseVersion("2.7.0")), "minor bump is newer");
        expect(isNewerVersion(parseVersion("v3.0.0"), parseVersion("2.9.9")), "major bump is newer");
        expect(isNewerVersion(parseVersion("v2.7.1"), parseVersion("2.7.0")), "patch bump is newer");
        expect(!isNewerVersion(parseVersion("v2.7.0"), parseVersion("2.7.0")), "same version is not newer");
        expect(!isNewerVersion(parseVersion("v2.6.9"), parseVersion("2.7.0")), "older version is not newer");
        expect(isNewerVersion(parseVersion("v2.8.0"), parseVersion("2.8.0-rc.1")), "stable beats prerelease");
        expect(!isNewerVersion(parseVersion("v2.8.0-rc.1"), parseVersion("2.8.0")), "prerelease does not beat stable");
        expect(isNewerVersion(parseVersion("v2.8.0-beta.10"), parseVersion("2.8.0-beta.2")),
               "numeric prerelease identifiers compare numerically");
    }

    // --- GitHub Release JSON parsing ---
    {
        const std::string payload = R"json({
            "url": "https://api.github.com/repos/ErkundenSie/RestCue/releases/462427661",
            "author": {
                "login": "ErkundenSie",
                "html_url": "https://github.com/ErkundenSie",
                "name": "Wrong Nested Name"
            },
            "html_url": "https://github.com/ErkundenSie/RestCue/releases/tag/v2.8.0",
            "tag_name": "v2.8.0",
            "name": "RestCue v2.8.0",
            "draft": false,
            "prerelease": false,
            "assets": [
                {
                    "name": "checksums.txt",
                    "browser_download_url": "https://github.com/ErkundenSie/RestCue/releases/download/v2.8.0/checksums.txt"
                },
                {
                    "name": "RestCue.exe",
                    "browser_download_url": "https://github.com/ErkundenSie/RestCue/releases/download/v2.8.0/RestCue.exe"
                }
            ],
            "body": "\u65b0\u589e\u68c0\u67e5\u66f4\u65b0\r\n- \u9ed8\u8ba4 30 \u5206\u949f / 10 \u79d2"
        })json";

        ReleaseInfo info;
        expect(parseGitHubReleaseJson(payload, info), "parse full GitHub release JSON");
        expect(info.tagName == L"v2.8.0", "extract top-level tag_name");
        expect(info.name == L"RestCue v2.8.0", "extract top-level name without nested author collision");
        expect(info.htmlUrl == L"https://github.com/ErkundenSie/RestCue/releases/tag/v2.8.0",
               "extract top-level html_url instead of author.html_url");
        expect(info.downloadUrl == L"https://github.com/ErkundenSie/RestCue/releases/download/v2.8.0/RestCue.exe",
               "extract RestCue.exe asset download URL");
        expect(info.body == L"新增检查更新\r\n- 默认 30 分钟 / 10 秒",
               "decode escaped unicode release notes");
        expect(info.version.major == 2 && info.version.minor == 8 && info.version.patch == 0,
               "populate parsed SemVer");
    }

    // --- Unsafe URL sanitization ---
    {
        const std::string malicious = R"json({
            "tag_name": "v2.9.0",
            "html_url": "https://evil.example/RestCue",
            "assets": [{"name": "RestCue.exe", "browser_download_url": "http://evil.example/RestCue.exe"}]
        })json";
        ReleaseInfo info;
        expect(parseGitHubReleaseJson(malicious, info), "parse JSON with untrusted URLs");
        expect(info.htmlUrl == ReleasesPageUrl, "untrusted html_url falls back to official releases page");
        expect(info.downloadUrl.empty(), "untrusted download URL is discarded");
        expect(!isSafeReleaseUrl(L"https://github.com/OtherUser/RestCue/releases"), "reject foreign GitHub repo");
        expect(!isSafeReleaseUrl(L"http://github.com/ErkundenSie/RestCue/releases"), "reject non-HTTPS URL");
        expect(isSafeReleaseUrl(L"https://github.com/ErkundenSie/RestCue/releases/tag/v2.8.0"), "accept official HTTPS URL");
    }

    // --- Redirect location parsing ---
    {
        ReleaseInfo info;
        expect(parseRedirectReleaseLocation(L"https://github.com/ErkundenSie/RestCue/releases/tag/v2.8.1", info),
               "parse absolute redirect location");
        expect(info.tagName == L"v2.8.1" && info.version.patch == 1, "extract tag from redirect");
        expect(parseRedirectReleaseLocation(L"/ErkundenSie/RestCue/releases/tag/v3.0.0?from=latest", info),
               "parse relative redirect location with query");
        expect(info.tagName == L"v3.0.0" && info.version.major == 3, "strip query from redirected tag");
        expect(!parseRedirectReleaseLocation(L"https://github.com/ErkundenSie/RestCue/releases", info),
               "reject redirect without /releases/tag/");
    }

    // --- Release notes formatting ---
    {
        const auto notes = formatReleaseNotes(L"\r\n\r\n  第一行\r\n\r\n\r\n第二行  \r\n");
        expect(notes == L"第一行\n\n第二行", "normalize newlines and collapse excessive blank lines");
        std::wstring longText(320, L'A');
        const auto trimmed = formatReleaseNotes(longText, 50);
        expect(trimmed.size() == 51 && trimmed.back() == L'…', "truncate long release notes with ellipsis");
    }

    // --- End-to-end checkForUpdates with mocked HTTP ---
    {
        const auto available = checkForUpdates(L"2.7.0", [](const std::wstring&, const std::wstring&,
                                                            const std::wstring&, bool) {
            HttpResponse r;
            r.transportOk = true;
            r.statusCode = 200;
            r.body = R"({"tag_name":"v2.8.0","html_url":"https://github.com/ErkundenSie/RestCue/releases/tag/v2.8.0","body":"更新内容"})";
            return r;
        });
        expect(available.status == UpdateStatus::UpdateAvailable, "report UpdateAvailable when remote is newer");
        expect(available.currentVersion == L"v2.7.0" && available.latest.tagName == L"v2.8.0",
               "normalize displayed current and latest tags");

        const auto upToDate = checkForUpdates(L"2.7.0", [](const std::wstring&, const std::wstring&,
                                                           const std::wstring&, bool) {
            HttpResponse r;
            r.transportOk = true;
            r.statusCode = 200;
            r.body = R"({"tag_name":"v2.7.0","html_url":"https://github.com/ErkundenSie/RestCue/releases/tag/v2.7.0"})";
            return r;
        });
        expect(upToDate.status == UpdateStatus::UpToDate, "report UpToDate when versions match");

        const auto noRelease = checkForUpdates(L"2.7.0", [](const std::wstring&, const std::wstring&,
                                                            const std::wstring&, bool) {
            HttpResponse r;
            r.transportOk = true;
            r.statusCode = 404;
            return r;
        });
        expect(noRelease.status == UpdateStatus::NoRelease, "report NoRelease on HTTP 404");

        int calls = 0;
        const auto rateLimitFallback = checkForUpdates(L"2.7.0", [&](const std::wstring& host, const std::wstring&,
                                                                     const std::wstring&, bool follow) {
            ++calls;
            HttpResponse r;
            r.transportOk = true;
            if (host == LatestReleaseApiHost) {
                r.statusCode = 403;
            } else {
                expect(!follow, "fallback redirect check disables auto-redirect");
                r.statusCode = 302;
                r.locationHeader = L"https://github.com/ErkundenSie/RestCue/releases/tag/v2.9.0";
            }
            return r;
        });
        expect(calls == 2 && rateLimitFallback.status == UpdateStatus::UpdateAvailable &&
               rateLimitFallback.latest.tagName == L"v2.9.0",
               "HTTP 403 rate limit falls back to web redirect successfully");

        const auto netErr = checkForUpdates(L"2.7.0", [](const std::wstring&, const std::wstring&,
                                                         const std::wstring&, bool) {
            HttpResponse r;
            r.transportOk = false;
            r.win32Error = ERROR_WINHTTP_TIMEOUT;
            return r;
        });
        expect(netErr.status == UpdateStatus::Error && netErr.win32Error == ERROR_WINHTTP_TIMEOUT &&
               !netErr.errorMessage.empty(), "network timeout returns friendly error");
    }

    std::printf("%u updater checks passed\n", checks);
    return 0;
}

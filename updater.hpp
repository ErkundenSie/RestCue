#pragma once

#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

namespace restcue {

constexpr wchar_t RepoOwner[] = L"ErkundenSie";
constexpr wchar_t RepoName[] = L"RestCue";
constexpr wchar_t ReleasesPageUrl[] = L"https://github.com/ErkundenSie/RestCue/releases";
constexpr wchar_t LatestReleaseApiHost[] = L"api.github.com";
constexpr wchar_t LatestReleaseApiPath[] = L"/repos/ErkundenSie/RestCue/releases/latest";
constexpr wchar_t LatestReleaseWebHost[] = L"github.com";
constexpr wchar_t LatestReleaseWebPath[] = L"/ErkundenSie/RestCue/releases/latest";

struct Version {
    unsigned major = 0;
    unsigned minor = 0;
    unsigned patch = 0;
    std::string prerelease;
    bool valid = false;
};

struct ReleaseInfo {
    std::wstring tagName;
    std::wstring name;
    std::wstring htmlUrl;
    std::wstring downloadUrl;
    std::wstring body;
    Version version;
    bool draft = false;
    bool prerelease = false;
};

enum class UpdateStatus {
    UpToDate,
    UpdateAvailable,
    NoRelease,
    Error
};

struct UpdateCheckResult {
    UpdateStatus status = UpdateStatus::Error;
    std::wstring currentVersion;
    ReleaseInfo latest;
    std::wstring errorMessage;
    DWORD win32Error = 0;
    int httpStatus = 0;
};

struct HttpResponse {
    bool transportOk = false;
    DWORD win32Error = ERROR_SUCCESS;
    int statusCode = 0;
    std::string body;
    std::wstring locationHeader;
};

using HttpFetchFn = std::function<HttpResponse(const std::wstring& host,
                                               const std::wstring& path,
                                               const std::wstring& acceptHeader,
                                               bool followRedirects)>;

inline std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

inline std::string wideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                        out.data(), needed, nullptr, nullptr);
    return out;
}

inline std::wstring normalizeVersionTag(const std::wstring& tag) {
    if (tag.empty()) return {};
    if (tag.front() == L'v' || tag.front() == L'V') return L"v" + tag.substr(1);
    return L"v" + tag;
}

inline Version parseVersion(const std::string& raw) {
    size_t start = 0;
    while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start]))) ++start;
    size_t end = raw.size();
    while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1]))) --end;
    if (start >= end) return {};
    if (raw[start] == 'v' || raw[start] == 'V') ++start;
    if (start >= end) return {};

    // Strip build metadata (+...)
    const size_t plus = raw.find('+', start);
    if (plus != std::string::npos && plus < end) end = plus;

    // Split prerelease (-...)
    size_t coreEnd = end;
    std::string prerelease;
    const size_t dash = raw.find('-', start);
    if (dash != std::string::npos && dash < end) {
        coreEnd = dash;
        prerelease = raw.substr(dash + 1, end - dash - 1);
        if (prerelease.empty()) return {};
    }

    auto parsePart = [&](size_t& pos, unsigned& out) -> bool {
        if (pos >= coreEnd || !std::isdigit(static_cast<unsigned char>(raw[pos]))) return false;
        unsigned long long value = 0;
        while (pos < coreEnd && std::isdigit(static_cast<unsigned char>(raw[pos]))) {
            value = value * 10 + static_cast<unsigned long long>(raw[pos] - '0');
            if (value > 999999ULL) return false;
            ++pos;
        }
        out = static_cast<unsigned>(value);
        return true;
    };

    Version v;
    size_t pos = start;
    if (!parsePart(pos, v.major)) return {};
    if (pos < coreEnd) {
        if (raw[pos] != '.') return {};
        ++pos;
        if (!parsePart(pos, v.minor)) return {};
    }
    if (pos < coreEnd) {
        if (raw[pos] != '.') return {};
        ++pos;
        if (!parsePart(pos, v.patch)) return {};
    }
    if (pos < coreEnd) {
        // Allow optional 4th numeric Windows version component (e.g. 2.7.0.0)
        if (raw[pos] != '.') return {};
        ++pos;
        unsigned extra = 0;
        if (!parsePart(pos, extra)) return {};
    }
    if (pos != coreEnd) return {};

    v.prerelease = std::move(prerelease);
    v.valid = true;
    return v;
}

inline Version parseVersion(const std::wstring& raw) {
    return parseVersion(wideToUtf8(raw));
}

inline int comparePrerelease(const std::string& a, const std::string& b) {
    if (a.empty() && b.empty()) return 0;
    if (a.empty()) return 1;  // Stable release > prerelease
    if (b.empty()) return -1;

    size_t pa = 0, pb = 0;
    while (pa < a.size() && pb < b.size()) {
        const size_t da = a.find('.', pa);
        const size_t db = b.find('.', pb);
        const std::string sa = a.substr(pa, da == std::string::npos ? std::string::npos : da - pa);
        const std::string sb = b.substr(pb, db == std::string::npos ? std::string::npos : db - pb);
        auto isNumeric = [](const std::string& s) {
            return !s.empty() && std::all_of(s.begin(), s.end(),
                [](unsigned char ch) { return std::isdigit(ch) != 0; });
        };
        const bool na = isNumeric(sa);
        const bool nb = isNumeric(sb);
        if (na && nb) {
            // Compare numeric identifiers without leading-zero issues
            size_t za = 0, zb = 0;
            while (za + 1 < sa.size() && sa[za] == '0') ++za;
            while (zb + 1 < sb.size() && sb[zb] == '0') ++zb;
            const std::string ta = sa.substr(za);
            const std::string tb = sb.substr(zb);
            if (ta.size() != tb.size()) return ta.size() < tb.size() ? -1 : 1;
            if (ta != tb) return ta < tb ? -1 : 1;
        } else if (na != nb) {
            return na ? -1 : 1; // SemVer: numeric identifiers have lower precedence than non-numeric
        } else if (sa != sb) {
            return sa < sb ? -1 : 1;
        }
        if (da == std::string::npos && db == std::string::npos) return 0;
        if (da == std::string::npos) return -1;
        if (db == std::string::npos) return 1;
        pa = da + 1;
        pb = db + 1;
    }
    return 0;
}

inline int compareVersions(const Version& a, const Version& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    return comparePrerelease(a.prerelease, b.prerelease);
}

inline bool isNewerVersion(const Version& candidate, const Version& current) {
    return candidate.valid && current.valid && compareVersions(candidate, current) > 0;
}

inline bool isSafeReleaseUrl(const std::wstring& url) {
    const std::wstring prefix = L"https://github.com/ErkundenSie/RestCue/";
    if (url.size() < prefix.size()) return false;
    return CompareStringOrdinal(url.c_str(), static_cast<int>(prefix.size()),
                                prefix.c_str(), static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL;
}

inline std::wstring formatReleaseNotes(const std::wstring& body, size_t maxChars = 280) {
    std::wstring clean;
    clean.reserve(std::min(body.size(), maxChars + 8));
    bool lastWasNewline = false;
    bool lastWasBlank = false;
    for (size_t i = 0; i < body.size(); ++i) {
        const wchar_t ch = body[i];
        if (ch == L'\r') continue;
        if (ch == L'\n') {
            if (clean.empty()) continue;
            if (lastWasNewline) {
                if (!lastWasBlank) {
                    clean.push_back(L'\n');
                    lastWasBlank = true;
                }
            } else {
                clean.push_back(L'\n');
                lastWasNewline = true;
            }
            continue;
        }
        lastWasNewline = false;
        lastWasBlank = false;
        clean.push_back(ch);
    }
    while (!clean.empty() && (clean.back() == L'\n' || clean.back() == L' ' || clean.back() == L'\t'))
        clean.pop_back();
    size_t lead = 0;
    while (lead < clean.size() && (clean[lead] == L' ' || clean[lead] == L'\t' || clean[lead] == L'\n'))
        ++lead;
    if (lead > 0) clean.erase(0, lead);

    if (clean.size() > maxChars) {
        size_t cut = maxChars;
        // Avoid splitting a UTF-16 surrogate pair
        if (cut > 0 && clean[cut - 1] >= 0xD800 && clean[cut - 1] <= 0xDBFF) --cut;
        clean.resize(cut);
        while (!clean.empty() && (clean.back() == L' ' || clean.back() == L'\t' || clean.back() == L'\n'))
            clean.pop_back();
        clean += L"…";
    }
    return clean;
}

namespace detail {

inline void appendUtf8CodePoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

class JsonCursor {
public:
    explicit JsonCursor(const std::string& input) : s_(input) {}

    void skipWs() {
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
            else break;
        }
    }

    bool consume(char expected) {
        skipWs();
        if (pos_ < s_.size() && s_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    char peek() {
        skipWs();
        return pos_ < s_.size() ? s_[pos_] : '\0';
    }

    bool parseString(std::string& out) {
        skipWs();
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) return false;
                const char esc = s_[pos_++];
                switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t code = 0;
                    if (!readHex4(code)) return false;
                    if (code >= 0xD800 && code <= 0xDBFF && pos_ + 6 <= s_.size() &&
                        s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                        pos_ += 2;
                        uint32_t low = 0;
                        if (!readHex4(low)) return false;
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            code = 0x10000 + (((code - 0xD800) << 10) | (low - 0xDC00));
                        }
                    }
                    appendUtf8CodePoint(out, code);
                    break;
                }
                default: return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parseBool(bool& out) {
        skipWs();
        if (s_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out = true;
            return true;
        }
        if (s_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out = false;
            return true;
        }
        return false;
    }

    bool skipValue(int depth = 0) {
        if (depth > 32) return false;
        skipWs();
        if (pos_ >= s_.size()) return false;
        const char c = s_[pos_];
        if (c == '"') {
            std::string dummy;
            return parseString(dummy);
        }
        if (c == '{') {
            ++pos_;
            if (consume('}')) return true;
            while (true) {
                std::string key;
                if (!parseString(key) || !consume(':') || !skipValue(depth + 1)) return false;
                if (consume('}')) return true;
                if (!consume(',')) return false;
            }
        }
        if (c == '[') {
            ++pos_;
            if (consume(']')) return true;
            while (true) {
                if (!skipValue(depth + 1)) return false;
                if (consume(']')) return true;
                if (!consume(',')) return false;
            }
        }
        if (s_.compare(pos_, 4, "true") == 0) { pos_ += 4; return true; }
        if (s_.compare(pos_, 5, "false") == 0) { pos_ += 5; return true; }
        if (s_.compare(pos_, 4, "null") == 0) { pos_ += 4; return true; }
        // Number
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            if (s_[pos_] == '-') ++pos_;
            if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) return false;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
            if (pos_ < s_.size() && s_[pos_] == '.') {
                ++pos_;
                while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
            }
            if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
                ++pos_;
                if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
                while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
            }
            return true;
        }
        return false;
    }

private:
    bool readHex4(uint32_t& out) {
        if (pos_ + 4 > s_.size()) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char ch = s_[pos_++];
            out <<= 4;
            if (ch >= '0' && ch <= '9') out |= static_cast<uint32_t>(ch - '0');
            else if (ch >= 'a' && ch <= 'f') out |= static_cast<uint32_t>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') out |= static_cast<uint32_t>(ch - 'A' + 10);
            else return false;
        }
        return true;
    }

    const std::string& s_;
    size_t pos_ = 0;
};

inline bool parseAssetsArray(JsonCursor& cursor, std::wstring& downloadUrlOut) {
    if (!cursor.consume('[')) return false;
    if (cursor.consume(']')) return true;
    while (true) {
        if (cursor.peek() == '{') {
            cursor.consume('{');
            std::string assetName, assetUrl;
            if (!cursor.consume('}')) {
                while (true) {
                    std::string key;
                    if (!cursor.parseString(key) || !cursor.consume(':')) return false;
                    if (key == "name" && cursor.peek() == '"') {
                        if (!cursor.parseString(assetName)) return false;
                    } else if (key == "browser_download_url" && cursor.peek() == '"') {
                        if (!cursor.parseString(assetUrl)) return false;
                    } else {
                        if (!cursor.skipValue(2)) return false;
                    }
                    if (cursor.consume('}')) break;
                    if (!cursor.consume(',')) return false;
                }
            }
            if (downloadUrlOut.empty() && !assetUrl.empty()) {
                const auto wideName = utf8ToWide(assetName);
                if (CompareStringOrdinal(wideName.c_str(), -1, L"RestCue.exe", -1, TRUE) == CSTR_EQUAL) {
                    downloadUrlOut = utf8ToWide(assetUrl);
                }
            }
        } else {
            if (!cursor.skipValue(1)) return false;
        }
        if (cursor.consume(']')) return true;
        if (!cursor.consume(',')) return false;
    }
}

} // namespace detail

inline bool parseGitHubReleaseJson(const std::string& json, ReleaseInfo& out) {
    out = {};
    detail::JsonCursor cursor(json);
    if (!cursor.consume('{')) return false;
    if (cursor.consume('}')) return false;

    std::string tag, name, htmlUrl, body;
    while (true) {
        std::string key;
        if (!cursor.parseString(key) || !cursor.consume(':')) return false;
        if (key == "tag_name" && cursor.peek() == '"') {
            if (!cursor.parseString(tag)) return false;
        } else if (key == "name" && cursor.peek() == '"') {
            if (!cursor.parseString(name)) return false;
        } else if (key == "html_url" && cursor.peek() == '"') {
            if (!cursor.parseString(htmlUrl)) return false;
        } else if (key == "body" && cursor.peek() == '"') {
            if (!cursor.parseString(body)) return false;
        } else if (key == "draft" && (cursor.peek() == 't' || cursor.peek() == 'f')) {
            if (!cursor.parseBool(out.draft)) return false;
        } else if (key == "prerelease" && (cursor.peek() == 't' || cursor.peek() == 'f')) {
            if (!cursor.parseBool(out.prerelease)) return false;
        } else if (key == "assets" && cursor.peek() == '[') {
            if (!detail::parseAssetsArray(cursor, out.downloadUrl)) return false;
        } else {
            if (!cursor.skipValue(1)) return false;
        }
        if (cursor.consume('}')) break;
        if (!cursor.consume(',')) return false;
    }

    if (tag.empty()) return false;
    out.tagName = utf8ToWide(tag);
    out.name = utf8ToWide(name);
    out.htmlUrl = utf8ToWide(htmlUrl);
    out.body = utf8ToWide(body);
    out.version = parseVersion(tag);
    if (out.htmlUrl.empty() || !isSafeReleaseUrl(out.htmlUrl)) {
        out.htmlUrl = ReleasesPageUrl;
    }
    if (!out.downloadUrl.empty() && !isSafeReleaseUrl(out.downloadUrl)) {
        out.downloadUrl.clear();
    }
    return out.version.valid;
}

inline bool parseRedirectReleaseLocation(const std::wstring& location, ReleaseInfo& out) {
    out = {};
    if (location.empty()) return false;
    std::wstring resolved = location;
    if (!resolved.empty() && resolved.front() == L'/') {
        resolved = L"https://github.com" + resolved;
    }
    const std::wstring marker = L"/releases/tag/";
    const size_t idx = resolved.find(marker);
    if (idx == std::wstring::npos) return false;
    std::wstring tag = resolved.substr(idx + marker.size());
    const size_t cut = tag.find_first_of(L"?#/");
    if (cut != std::wstring::npos) tag.resize(cut);
    if (tag.empty()) return false;

    out.tagName = tag;
    out.version = parseVersion(tag);
    out.htmlUrl = isSafeReleaseUrl(resolved) ? resolved : ReleasesPageUrl;
    return out.version.valid;
}

inline std::wstring friendlyNetworkError(DWORD err) {
    switch (err) {
    case ERROR_WINHTTP_TIMEOUT:
        return L"连接超时，请检查网络或代理设置。";
    case ERROR_WINHTTP_NAME_NOT_RESOLVED:
        return L"无法解析 GitHub 服务器地址，请检查网络连接。";
    case ERROR_WINHTTP_CANNOT_CONNECT:
        return L"无法连接到 GitHub 服务器，请检查网络或代理设置。";
    case ERROR_WINHTTP_SECURE_FAILURE:
        return L"安全连接（TLS）校验失败，请检查系统时间或代理证书。";
    case ERROR_WINHTTP_OPERATION_CANCELLED:
        return L"已取消检查更新。";
    default:
        return L"无法连接到 GitHub（错误码 " + std::to_wstring(err) + L"）。";
    }
}

class UpdateCancelToken {
public:
    bool attach(HINTERNET session) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (cancelled_) {
            if (session) WinHttpCloseHandle(session);
            return false;
        }
        session_ = session;
        return true;
    }

    void closeSession() {
        HINTERNET toClose = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            toClose = session_;
            session_ = nullptr;
        }
        if (toClose) WinHttpCloseHandle(toClose);
    }

    void cancel() {
        HINTERNET toClose = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            cancelled_ = true;
            toClose = session_;
            session_ = nullptr;
        }
        if (toClose) WinHttpCloseHandle(toClose);
    }

    bool cancelled() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return cancelled_;
    }

private:
    mutable std::mutex mutex_;
    HINTERNET session_ = nullptr;
    bool cancelled_ = false;
};

inline HttpResponse fetchWithWinHttp(const std::wstring& userAgent,
                                     const std::wstring& host,
                                     const std::wstring& path,
                                     const std::wstring& acceptHeader,
                                     bool followRedirects,
                                     UpdateCancelToken* cancelToken = nullptr) {
    HttpResponse resp;
    if (cancelToken && cancelToken->cancelled()) {
        resp.win32Error = ERROR_WINHTTP_OPERATION_CANCELLED;
        return resp;
    }

    HINTERNET session = WinHttpOpen(userAgent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        session = WinHttpOpen(userAgent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session) {
        resp.win32Error = GetLastError();
        return resp;
    }
    if (cancelToken && !cancelToken->attach(session)) {
        resp.win32Error = ERROR_WINHTTP_OPERATION_CANCELLED;
        return resp;
    }

    auto cleanup = [&](HINTERNET request, HINTERNET connect) {
        if (request) WinHttpCloseHandle(request);
        if (connect) WinHttpCloseHandle(connect);
        if (cancelToken) cancelToken->closeSession();
        else WinHttpCloseHandle(session);
    };

    WinHttpSetTimeouts(session, 5000, 8000, 8000, 10000);

    HINTERNET connect = WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connect) {
        resp.win32Error = GetLastError();
        cleanup(nullptr, nullptr);
        return resp;
    }

    HINTERNET request = WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr,
                                           WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                           WINHTTP_FLAG_SECURE);
    if (!request) {
        resp.win32Error = GetLastError();
        cleanup(nullptr, connect);
        return resp;
    }

    if (!followRedirects) {
        DWORD disable = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable));
    }

    if (!acceptHeader.empty()) {
        const std::wstring header = L"Accept: " + acceptHeader + L"\r\n";
        WinHttpAddRequestHeaders(request, header.c_str(), static_cast<DWORD>(-1L),
                                 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr)) {
        resp.win32Error = GetLastError();
        cleanup(request, connect);
        return resp;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                            WINHTTP_NO_HEADER_INDEX)) {
        resp.statusCode = static_cast<int>(status);
    }

    DWORD locBytes = 0;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                        nullptr, &locBytes, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && locBytes >= sizeof(wchar_t)) {
        std::wstring location(locBytes / sizeof(wchar_t), L'\0');
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                location.data(), &locBytes, WINHTTP_NO_HEADER_INDEX)) {
            location.resize(wcslen(location.c_str()));
            resp.locationHeader = std::move(location);
        }
    }

    constexpr size_t MaxResponseBytes = 512 * 1024;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) {
            resp.win32Error = GetLastError();
            cleanup(request, connect);
            return resp;
        }
        if (available == 0) break;
        const size_t remaining = resp.body.size() < MaxResponseBytes ? MaxResponseBytes - resp.body.size() : 0;
        if (remaining == 0) break;
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(available, std::min<size_t>(remaining, 16384)));
        const size_t offset = resp.body.size();
        resp.body.resize(offset + chunk);
        DWORD read = 0;
        if (!WinHttpReadData(request, resp.body.data() + offset, chunk, &read)) {
            resp.win32Error = GetLastError();
            cleanup(request, connect);
            return resp;
        }
        resp.body.resize(offset + read);
        if (read == 0) break;
    }

    resp.transportOk = true;
    cleanup(request, connect);
    return resp;
}

inline UpdateCheckResult checkForUpdates(const std::wstring& currentVersionStr,
                                         const HttpFetchFn& fetcher) {
    UpdateCheckResult result;
    result.currentVersion = normalizeVersionTag(currentVersionStr);
    const Version current = parseVersion(currentVersionStr);
    if (!current.valid) {
        result.status = UpdateStatus::Error;
        result.errorMessage = L"当前版本号格式无效。";
        return result;
    }

    const HttpResponse api = fetcher(LatestReleaseApiHost, LatestReleaseApiPath,
                                     L"application/vnd.github+json", true);
    if (!api.transportOk) {
        result.status = UpdateStatus::Error;
        result.win32Error = api.win32Error;
        result.errorMessage = friendlyNetworkError(api.win32Error);
        return result;
    }
    result.httpStatus = api.statusCode;

    ReleaseInfo latest;
    bool parsed = false;

    if (api.statusCode == 200) {
        parsed = parseGitHubReleaseJson(api.body, latest);
        if (!parsed) {
            result.status = UpdateStatus::Error;
            result.errorMessage = L"无法解析 GitHub 发布信息。";
            return result;
        }
    } else if (api.statusCode == 404) {
        result.status = UpdateStatus::NoRelease;
        result.latest.htmlUrl = ReleasesPageUrl;
        result.errorMessage = L"当前仓库尚未发布正式版本。";
        return result;
    } else if (api.statusCode == 403 || api.statusCode == 429) {
        // GitHub API rate-limited: fall back to the web /releases/latest redirect.
        const HttpResponse web = fetcher(LatestReleaseWebHost, LatestReleaseWebPath, L"text/html", false);
        if (web.transportOk && web.statusCode >= 300 && web.statusCode < 400 &&
            parseRedirectReleaseLocation(web.locationHeader, latest)) {
            parsed = true;
        } else {
            result.status = UpdateStatus::Error;
            result.httpStatus = api.statusCode;
            result.errorMessage = L"GitHub API 访问频率受限，请稍后再试。";
            return result;
        }
    } else {
        result.status = UpdateStatus::Error;
        result.errorMessage = L"GitHub 返回异常状态码（HTTP " + std::to_wstring(api.statusCode) + L"）。";
        return result;
    }

    latest.tagName = normalizeVersionTag(latest.tagName);
    result.latest = std::move(latest);
    if (isNewerVersion(result.latest.version, current)) {
        result.status = UpdateStatus::UpdateAvailable;
    } else {
        result.status = UpdateStatus::UpToDate;
    }
    return result;
}

inline UpdateCheckResult checkForUpdatesOnline(const std::wstring& currentVersionStr,
                                               UpdateCancelToken* cancelToken = nullptr) {
    const std::wstring ua = L"RestCue/" + currentVersionStr;
    return checkForUpdates(currentVersionStr, [&](const std::wstring& host,
                                                  const std::wstring& path,
                                                  const std::wstring& accept,
                                                  bool followRedirects) {
        return fetchWithWinHttp(ua, host, path, accept, followRedirects, cancelToken);
    });
}

} // namespace restcue

#include "util.h"

#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <fstream>

namespace util {

std::wstring FormatHResult(HRESULT hr) {
    wchar_t buf[64]{};
    swprintf_s(buf, L"0x%08X", static_cast<unsigned>(hr));
    return buf;
}

std::wstring FormatDuration(double seconds) {
    if (seconds < 0.0) seconds = 0.0;
    const int total = static_cast<int>(seconds + 0.0005);
    const int h = total / 3600;
    const int m = (total % 3600) / 60;
    const int s = total % 60;
    wchar_t buf[32]{};
    if (h > 0) swprintf_s(buf, L"%02d:%02d:%02d", h, m, s);
    else swprintf_s(buf, L"%02d:%02d", m, s);
    return buf;
}

std::wstring FormatFileSize(uint64_t bytes) {
    wchar_t buf[64]{};
    if (bytes >= 1024ull * 1024ull * 1024ull) {
        swprintf_s(buf, L"%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= 1024ull * 1024ull) {
        swprintf_s(buf, L"%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ull) {
        swprintf_s(buf, L"%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        swprintf_s(buf, L"%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

std::wstring FormatBitrate(uint32_t bitsPerSecond) {
    wchar_t buf[64]{};
    if (bitsPerSecond >= 1000000u) {
        swprintf_s(buf, L"%.1f Mbps", static_cast<double>(bitsPerSecond) / 1000000.0);
    } else {
        swprintf_s(buf, L"%u kbps", bitsPerSecond / 1000u);
    }
    return buf;
}

std::wstring FormatMbps(uint32_t bitsPerSecond) {
    wchar_t buf[64]{};
    swprintf_s(buf, L"%.1f Mbps", static_cast<double>(bitsPerSecond) / 1000000.0);
    return buf;
}

std::wstring TimestampForFile() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[64]{};
    swprintf_s(buf, L"%04u%02u%02u_%02u%02u%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}

std::wstring FileNameOf(const std::wstring& path) {
    const size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}

std::wstring ParentPath(const std::wstring& path) {
    const size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? L"" : path.substr(0, p);
}

std::wstring JoinPath(const std::wstring& dir, const std::wstring& name) {
    if (dir.empty()) return name;
    if (dir.back() == L'\\' || dir.back() == L'/') return dir + name;
    return dir + L"\\" + name;
}

bool EnsureDirectory(const std::wstring& dir) {
    if (dir.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(dir), ec);
    if (!ec) return true;
    return GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool FileExists(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring ExeDirectory() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return ParentPath(buf);
}

std::wstring DefaultOutputDir() {
    PWSTR videos = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &videos)) && videos) {
        result = JoinPath(videos, L"Shunlu");
        CoTaskMemFree(videos);
    }
    if (!result.empty() && EnsureDirectory(result)) return result;

    wchar_t localAppData[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH) > 0) {
        result = JoinPath(localAppData, L"Shunlu\\Recordings");
        if (EnsureDirectory(result)) return result;
    }
    result = JoinPath(ExeDirectory(), L"Recordings");
    EnsureDirectory(result);
    return result;
}

bool OpenFolder(const std::wstring& dir) {
    if (dir.empty()) return false;
    EnsureDirectory(dir);
    return reinterpret_cast<intptr_t>(ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

bool RevealFile(const std::wstring& file) {
    if (file.empty() || !FileExists(file)) {
        return OpenFolder(ParentPath(file));
    }
    std::wstring params = L"/select,\"" + file + L"\"";
    return reinterpret_cast<intptr_t>(ShellExecuteW(nullptr, L"open", L"explorer.exe", params.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
}

std::wstring GetEncoderShortName(const std::wstring& friendlyName) {
    const std::wstring lower = Lower(friendlyName);
    if (lower.find(L"nvidia") != std::wstring::npos) return L"NVIDIA 硬件编码";
    if (lower.find(L"intel") != std::wstring::npos || lower.find(L"quick sync") != std::wstring::npos) return L"Intel 硬件编码";
    if (lower.find(L"amd") != std::wstring::npos) return L"AMD 硬件编码";
    if (lower.find(L"hevc") != std::wstring::npos && lower.find(L"h264") != std::wstring::npos) return L"H.264 硬件编码";
    if (lower.empty()) return L"Media Foundation 编码";
    return friendlyName.size() > 22 ? friendlyName.substr(0, 21) + L"…" : friendlyName;
}

std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len, nullptr, nullptr);
    return out;
}

bool SaveUtf8File(const std::wstring& path, const std::string& utf8) {
    std::ofstream f(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
    return f.good();
}

std::wstring JsonEscape(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 8);
    for (wchar_t c : s) {
        switch (c) {
            case L'"': out += L"\\\""; break;
            case L'\\': out += L"\\\\"; break;
            case L'\n': out += L"\\n"; break;
            case L'\r': out += L"\\r"; break;
            case L'\t': out += L"\\t"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

void DebugLog(const std::wstring& message) {
    wchar_t path[MAX_PATH * 2]{};
    const DWORD n = GetEnvironmentVariableW(L"SHUNLU_LOG", path, static_cast<DWORD>(std::size(path)));
    if (n == 0 || n >= std::size(path)) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t prefix[48]{};
    swprintf_s(prefix, L"[%02u:%02u:%02u.%03u] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    const std::string utf8 = WideToUtf8(std::wstring(prefix) + message + L"\r\n");
    HANDLE h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
        CloseHandle(h);
    }
}

}  // namespace util

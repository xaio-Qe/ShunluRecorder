#pragma once

#include "common.h"

namespace util {

std::wstring FormatHResult(HRESULT hr);
std::wstring FormatDuration(double seconds);
std::wstring FormatFileSize(uint64_t bytes);
std::wstring FormatBitrate(uint32_t bitsPerSecond);
std::wstring FormatMbps(uint32_t bitsPerSecond);
std::wstring TimestampForFile();
std::wstring Lower(std::wstring s);
std::wstring FileNameOf(const std::wstring& path);
std::wstring ParentPath(const std::wstring& path);
std::wstring JoinPath(const std::wstring& dir, const std::wstring& name);
bool EnsureDirectory(const std::wstring& dir);
bool FileExists(const std::wstring& path);
std::wstring DefaultOutputDir();
std::wstring ExeDirectory();
bool OpenFolder(const std::wstring& dir);
bool RevealFile(const std::wstring& file);
std::wstring GetEncoderShortName(const std::wstring& friendlyName);
bool SaveUtf8File(const std::wstring& path, const std::string& utf8);
std::string WideToUtf8(const std::wstring& s);
std::wstring JsonEscape(const std::wstring& s);
void DebugLog(const std::wstring& message);

}  // namespace util

// Turns what the user typed (or the hub passed) into the address the viewer may open.
#pragma once
#include <string>

namespace viewer {

// "https://host:port", lower case. Empty if the text is not a plain http(s) address.
inline std::wstring originOf(const std::wstring &url) {
    std::wstring s;
    for (wchar_t c : url) s += (c >= L'A' && c <= L'Z') ? wchar_t(c + 32) : c;
    const bool tls = s.rfind(L"https://", 0) == 0;
    if (!tls && s.rfind(L"http://", 0) != 0) return {};
    const size_t start = tls ? 8 : 7;
    const size_t end = s.find_first_of(L"/?#\\", start);
    std::wstring host = s.substr(start, end == std::wstring::npos ? end : end - start);
    if (host.empty()) return {};
    for (wchar_t c : host)
        if (!((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'.' || c == L'-' || c == L'_' ||
              c == L':' || c == L'[' || c == L']'))
            return {}; // also refuses user:password@host
    const std::wstring port = tls ? L":443" : L":80";
    if (host.size() > port.size() && host[0] != L'[' && host.compare(host.size() - port.size(), port.size(), port) == 0)
        host.resize(host.size() - port.size());
    return s.substr(0, start) + host;
}

inline std::wstring normalizeAddress(std::wstring text) {
    while (!text.empty() && text.front() <= L' ') text.erase(text.begin());
    while (!text.empty() && text.back() <= L' ') text.pop_back();
    if (text.find(L"://") == std::wstring::npos) {
        if (text.empty()) return {};
        const size_t slash = text.find(L'/');
        std::wstring host = text.substr(0, slash);
        while (!host.empty() && host.back() == L'.') host.pop_back();
        if (host.find(L':') == std::wstring::npos) host += L":7443";
        // LAN / VPN mode is plain HTTP; 7444 is its default port.
        const bool lan = host.size() > 5 && host.compare(host.size() - 5, 5, L":7444") == 0;
        text = (lan ? L"http://" : L"https://") + host + (slash == std::wstring::npos ? L"" : text.substr(slash));
    }
    return originOf(text).empty() ? std::wstring{} : text;
}

} // namespace viewer

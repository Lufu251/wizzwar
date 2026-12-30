#include "web.hpp"
#include <format>
#include <memory>
#include <windows.h>
#include <winhttp.h>

namespace wz::launcher {

namespace {
struct Close { void operator()(void* h) const { WinHttpCloseHandle(h); } };
using Handle = std::unique_ptr<void, Close>;
[[noreturn]] void failed(const char* what) { throw NoConnection(std::format("{} (Windows error {})", what, GetLastError())); }
std::wstring wide(const std::string& s) {
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}
} // namespace

Answer get(const std::string& url, std::uint64_t most, const std::function<void(std::uint64_t)>& got) {
    const std::wstring address = wide(url);
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof u;
    u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(address.c_str(), 0, 0, &u)) throw std::runtime_error("the address makes no sense: " + url);
    const std::wstring host(u.lpszHostName, u.dwHostNameLength), path = std::wstring(u.lpszUrlPath, u.dwUrlPathLength) + std::wstring(u.lpszExtraInfo, u.dwExtraInfoLength);

    const std::wstring name = wide(kUserAgent);
    Handle session(WinHttpOpen(name.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) session.reset(WinHttpOpen(name.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) failed("cannot start the network");
    WinHttpSetTimeouts(session.get(), 10000, 10000, 20000, 20000);
    const Handle connection(WinHttpConnect(session.get(), host.c_str(), u.nPort, 0));
    if (!connection) failed("no connection");
    // Follows to other addresses by itself, but never from https to http
    const Handle request(WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!request) failed("no connection");
    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.get(), nullptr)) failed("no answer");
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) failed("no answer");
    Answer a;
    a.status = int(status);
    std::string part(64 * 1024, '\0');
    for (;;) {
        DWORD n = 0;
        if (!WinHttpReadData(request.get(), part.data(), DWORD(part.size()), &n)) failed("the connection was lost");
        if (!n) return a;
        a.body.append(part, 0, n);
        if (a.body.size() > most) throw std::runtime_error("GitHub sends more than expected");
        if (got) got(a.body.size());
    }
}

} // namespace wz::launcher

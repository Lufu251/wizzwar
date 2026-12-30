// libcurl of the system, looked up while running: it is kept up to date there, and it knows where the certificates are.
#include "web.hpp"
#include <dlfcn.h>
#include <exception>
#include <memory>

namespace wz::launcher {

namespace {
// From curl/curl.h. These numbers never change
constexpr int kUrl = 10002, kWriteData = 10001, kWriteFunction = 20011, kUserAgentName = 10018, kFollow = 52, kMostRedirects = 68, kNoSignal = 99, kConnectTimeout = 78,
              kSlowLimit = 19, kSlowTime = 20, kProtocols = 181, kRedirectProtocols = 182, kStatus = 0x200002;
constexpr long kHttp = 1, kHttps = 2;

struct Curl {
    void* lib = nullptr;
    int (*globalInit)(long) = nullptr;
    void* (*init)() = nullptr;
    int (*set)(void*, int, ...) = nullptr;
    int (*perform)(void*) = nullptr;
    int (*info)(void*, int, ...) = nullptr;
    void (*cleanup)(void*) = nullptr;
    const char* (*error)(int) = nullptr;

    Curl() {
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl-nss.so.4"})
            if ((lib = dlopen(name, RTLD_NOW | RTLD_LOCAL))) break;
        if (!lib) throw std::runtime_error("libcurl is missing. Please install it with the package manager of your system (libcurl4 on Ubuntu and Debian, curl elsewhere).");
        auto find = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(dlsym(lib, name));
            if (!f) throw std::runtime_error(std::string("libcurl does not work: ") + name + " is missing");
        };
        find(globalInit, "curl_global_init"), find(init, "curl_easy_init"), find(set, "curl_easy_setopt"), find(perform, "curl_easy_perform");
        find(info, "curl_easy_getinfo"), find(cleanup, "curl_easy_cleanup"), find(error, "curl_easy_strerror");
        globalInit(3);
    }
};
struct Reading {
    Answer answer;
    std::uint64_t most;
    const std::function<void(std::uint64_t)>& got;
    std::exception_ptr stopped = {};
};
size_t write(char* data, size_t, size_t n, void* user) {
    Reading& r = *static_cast<Reading*>(user);
    try {
        r.answer.body.append(data, n);
        if (r.answer.body.size() > r.most) throw std::runtime_error("GitHub sends more than expected");
        if (r.got) r.got(r.answer.body.size());
    } catch (...) { // not through the C code
        r.stopped = std::current_exception();
        return 0;
    }
    return n;
}
} // namespace

Answer get(const std::string& url, std::uint64_t most, const std::function<void(std::uint64_t)>& got) {
    static const Curl c;
    std::unique_ptr<void, void (*)(void*)> h(c.init(), c.cleanup);
    if (!h) throw std::runtime_error("libcurl does not work");
    Reading r{{}, most, got};
    const long protocols = url.starts_with("http://") ? kHttp : kHttps; // http only for --api
    c.set(h.get(), kUrl, url.c_str());
    c.set(h.get(), kUserAgentName, kUserAgent);
    c.set(h.get(), kWriteFunction, &write);
    c.set(h.get(), kWriteData, static_cast<void*>(&r));
    c.set(h.get(), kFollow, 1L);
    c.set(h.get(), kMostRedirects, 10L);
    c.set(h.get(), kProtocols, protocols);
    c.set(h.get(), kRedirectProtocols, protocols);
    c.set(h.get(), kNoSignal, 1L);
    c.set(h.get(), kConnectTimeout, 10L);
    c.set(h.get(), kSlowLimit, 100L); // less than 100 bytes per second for 20 seconds: the connection is gone
    c.set(h.get(), kSlowTime, 20L);
    const int code = c.perform(h.get());
    if (r.stopped) std::rethrow_exception(r.stopped);
    if (code) throw NoConnection(c.error(code));
    long status = 0;
    c.info(h.get(), kStatus, &status);
    r.answer.status = int(status);
    return std::move(r.answer);
}

} // namespace wz::launcher

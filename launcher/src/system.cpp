#include "system.hpp"
#include "archive.hpp"
#include "json_util.hpp"
#include "release.hpp"
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#else
#include <fcntl.h>
#include <pwd.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace wz::launcher {
namespace fs = std::filesystem;

#ifdef _WIN32
static constexpr const char* kLauncher = "wizzwar-launcher.exe";

static fs::path known(const KNOWNFOLDERID& id) {
    PWSTR p = nullptr;
    const HRESULT ok = SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p);
    const fs::path r = SUCCEEDED(ok) ? fs::path(p) : fs::path();
    CoTaskMemFree(p);
    if (r.empty()) throw std::runtime_error("cannot find your folder for programs");
    return r;
}
fs::path homeFolder() { return known(FOLDERID_LocalAppData) / "Wizzwar"; }

bool isRunning(const fs::path& folder) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(folder, ec)) {
        if (e.path().extension() != ".exe") continue;
        bool busy = true; // Windows does not let anybody write to a program that runs. A virus scanner only looks for a moment
        for (int i = 0; i < 5 && busy; ++i) {
            if (i) Sleep(200);
            const HANDLE h = CreateFileW(e.path().c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            busy = h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        }
        if (busy) return true;
    }
    return false;
}

std::unique_ptr<Lock> Lock::take(const fs::path& root) {
    const HANDLE h = CreateFileW((root / "launcher.lock").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) return std::unique_ptr<Lock>(new Lock(h));
    if (GetLastError() == ERROR_SHARING_VIOLATION) return nullptr;
    throw std::runtime_error("cannot write to the folder " + toUtf8(root));
}
Lock::~Lock() { CloseHandle(m_handle); }

static fs::path thisProgram() {
    std::wstring s(32768, L'\0');
    s.resize(GetModuleFileNameW(nullptr, s.data(), DWORD(s.size())));
    return s;
}

static void addToMenu(const fs::path&, const fs::path& program, const std::vector<Icon>&) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW* link = nullptr;
    HRESULT ok = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&link));
    if (SUCCEEDED(ok)) {
        link->SetPath(program.c_str());
        link->SetWorkingDirectory(program.parent_path().c_str());
        link->SetDescription(L"A chaotic wizard arena for 1 to 8 friends");
        IPersistFile* file = nullptr;
        ok = link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file));
        if (SUCCEEDED(ok)) {
            ok = file->Save((known(FOLDERID_Programs) / "Wizzwar.lnk").c_str(), TRUE);
            file->Release();
        }
        link->Release();
    }
    if (SUCCEEDED(com)) CoUninitialize();
    if (FAILED(ok)) throw std::runtime_error("cannot add Wizzwar to the start menu");
}
#else
static constexpr const char* kLauncher = "wizzwar-launcher";

static fs::path dataHome() {
    if (const char* x = std::getenv("XDG_DATA_HOME"); x && *x == '/') return x;
    const char* home = std::getenv("HOME");
    if (!home || !*home)
        if (const passwd* p = getpwuid(getuid())) home = p->pw_dir;
    if (!home || !*home) throw std::runtime_error("cannot find your home folder");
    return fs::path(home) / ".local/share";
}
fs::path homeFolder() { return dataHome() / "Wizzwar"; }

bool isRunning(const fs::path& folder) {
    std::error_code ec;
    const std::string in = fs::weakly_canonical(folder, ec).string() + "/";
    for (const auto& e : fs::directory_iterator("/proc", ec)) {
        std::error_code no; // most belong to somebody else
        if (!std::isdigit(static_cast<unsigned char>(e.path().filename().string()[0]))) continue;
        if (fs::read_symlink(e.path() / "exe", no).string().starts_with(in)) return true;
    }
    return false;
}

std::unique_ptr<Lock> Lock::take(const fs::path& root) {
    const int f = open((root / "launcher.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644); // the game does not inherit it
    if (f < 0) throw std::runtime_error("cannot write to the folder " + root.string());
    if (flock(f, LOCK_EX | LOCK_NB) == 0) return std::unique_ptr<Lock>(new Lock(reinterpret_cast<void*>(std::intptr_t(f))));
    close(f);
    return nullptr;
}
Lock::~Lock() { close(int(reinterpret_cast<std::intptr_t>(m_handle))); }

static fs::path thisProgram() { return fs::read_symlink("/proc/self/exe"); }

// The same entry as the one of scripts/release/install-menu-entry.sh, so that there is never a second one
static void addToMenu(const fs::path& root, const fs::path& program, const std::vector<Icon>& icons) {
    const fs::path share = root.parent_path();
    for (const Icon& i : icons) {
        const fs::path f = share / "icons/hicolor" / (std::to_string(i.size) + "x" + std::to_string(i.size)) / "apps/wizzwar.png";
        fs::create_directories(f.parent_path());
        writeFile(f, i.png);
    }
    fs::create_directories(share / "applications");
    writeFile(share / "applications/wizzwar.desktop", menuEntry(program));
    std::error_code ec;
    fs::last_write_time(share / "icons/hicolor", fs::file_time_type::clock::now(), ec); // so that desktops notice it
}
#endif

std::string menuEntry(const fs::path& program) {
    std::string exec; // \ " ` $ need a backslash, which itself has to be doubled, and % is written twice
    for (const char c : program.string()) {
        if (c == '\\') exec += "\\\\\\\\";
        else if (c == '"' || c == '`' || c == '$') exec += std::string("\\\\") + c;
        else if (c == '%') exec += "%%";
        else exec += c;
    }
    return "[Desktop Entry]\nType=Application\nName=Wizzwar\nComment=A chaotic wizard arena for 1 to 8 friends\nExec=\"" + exec +
           "\"\nIcon=wizzwar\nTerminal=false\nCategories=Game;ActionGame;\nStartupWMClass=wizzwar\n";
}

void settleDown(const fs::path& root, const char* version, std::string_view licenses, const std::vector<Icon>& icons) {
    const fs::path me = thisProgram(), home = root / kLauncher, note = root / "launcher.txt"; // which version is there
    std::error_code ec;
    if (fs::equivalent(me, home, ec)) return;
    if (fs::exists(home, ec)) {
        std::string there;
        try {
            there = readTextFile(note);
        } catch (const std::exception&) {
        }
        while (!there.empty() && std::isspace(static_cast<unsigned char>(there.back()))) there.pop_back();
        if (const auto v = parseVersion(there); v && *v >= parseVersion(version).value_or(Version{})) return;
    }
    const fs::path next = root / (std::string(kLauncher) + ".new");
    writeFile(next, readTextFile(me)); // not as a copy: Windows would also copy the mark that it is from the internet
#ifndef _WIN32
    fs::permissions(next, fs::perms(0755));
#endif
    fs::rename(next, home);
    writeFile(root / "licenses.txt", licenses);
    addToMenu(root, home, icons);
    writeFile(note, std::string(version) + "\n");
}

} // namespace wz::launcher

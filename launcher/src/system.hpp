// What differs between Windows and Linux: folders, the menu of the desktop, running programs.
#pragma once
#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

namespace wz::launcher {

std::filesystem::path homeFolder(); // where everything goes: %LOCALAPPDATA%\Wizzwar or ~/.local/share/Wizzwar
bool isRunning(const std::filesystem::path& folder); // any program out of this folder

// Only one launcher at a time. Nothing: there is another one
class Lock {
public:
    static std::unique_ptr<Lock> take(const std::filesystem::path& root);
    ~Lock();

private:
    explicit Lock(void* h) : m_handle(h) {}
    void* m_handle;
};

struct Icon { int size; std::string_view png; };
// Copies this program to the root and puts it into the menu, unless the same or a newer one is there. It is not fatal if that fails: throws
void settleDown(const std::filesystem::path& root, const char* version, std::string_view licenses, const std::vector<Icon>& icons);
std::string menuEntry(const std::filesystem::path& program); // the text of wizzwar.desktop

} // namespace wz::launcher

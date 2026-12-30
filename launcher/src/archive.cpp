#include "archive.hpp"
#include "sha256.hpp"
#include <cstring>
#include <fstream>
#include <memory>
#include <miniz.h>
#include <stdexcept>
#include <utility>

namespace wz::launcher {
namespace fs = std::filesystem;

static constexpr std::uint64_t kMost = 2ull << 30; // bytes unpacked. Far more than the game will ever need

[[noreturn]] static void broken(const std::string& what) { throw std::runtime_error("the package is damaged: " + what); }

void writeFile(const fs::path& file, std::string_view content) {
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    f.write(content.data(), std::streamsize(content.size()));
    f.close();
    if (!f) throw std::runtime_error("cannot write " + toUtf8(file) + ". Is the disk full?");
}

namespace {
struct Unpacker {
    const fs::path& to;
    const Progress& progress;
    std::uint64_t total; // compressed bytes
    std::string top = {}; // the one folder that holds everything
    FileList files = {};

    // Where in the game's folder it belongs. Empty: it is the folder itself
    std::string place(std::string_view name) {
        while (name.starts_with("./")) name.remove_prefix(2);
        if (name.ends_with('/')) name.remove_suffix(1);
        std::string rest;
        bool first = true;
        for (size_t at = 0; at <= name.size();) {
            const size_t end = std::min(name.find('/', at), name.size());
            const std::string_view part = name.substr(at, end - at);
            if (part.empty() || part == "." || part == "..") broken("a file has the wrong place");
            for (const char c : part)
                if (static_cast<unsigned char>(c) < 32 || c == '\\' || c == ':') broken("a file has a wrong name");
            if (first) {
                if (top.empty()) top = part;
                else if (top != part) broken("there is more than one folder in it");
            } else rest += (rest.empty() ? "" : "/") + std::string(part);
            first = false;
            at = end + 1;
        }
        return rest;
    }
    void folder(std::string_view name) {
        if (const std::string p = place(name); !p.empty()) fs::create_directories(to / fromUtf8(p));
    }
    void file(std::string_view name, std::string_view content, bool runs) {
        const std::string p = place(name);
        if (p.empty()) broken("a file lies outside of the folder");
        const fs::path f = to / fromUtf8(p);
        fs::create_directories(f.parent_path());
        writeFile(f, content);
        if (runs) fs::permissions(f, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add);
        files[p] = {content.size(), sha256(content)};
    }
    void tell(std::uint64_t done) {
        if (progress) progress(done, total);
    }
};

void unzip(std::string_view package, Unpacker& u) {
    mz_zip_archive z{};
    if (!mz_zip_reader_init_mem(&z, package.data(), package.size(), 0)) broken("it cannot be opened");
    std::unique_ptr<mz_zip_archive, void (*)(mz_zip_archive*)> close(&z, [](mz_zip_archive* a) { mz_zip_reader_end(a); });
    std::uint64_t all = 0, read = 0;
    const mz_uint n = mz_zip_reader_get_num_files(&z);
    for (mz_uint i = 0; i < n; ++i) {
        mz_zip_archive_file_stat s;
        if (!mz_zip_reader_file_stat(&z, i, &s)) broken("its list of files cannot be read");
        const unsigned mode = s.m_external_attr >> 16; // of Unix, if it was made there
        if ((mode & 0170000) == 0120000) broken("there is a link in it");
        if (mz_zip_reader_is_file_a_directory(&z, i)) {
            u.folder(s.m_filename);
            continue;
        }
        if ((all += s.m_uncomp_size) > kMost) broken("it is far too large");
        size_t size = 0;
        std::unique_ptr<void, void (*)(void*)> content(mz_zip_reader_extract_to_heap(&z, i, &size, 0), mz_free);
        if (size != s.m_uncomp_size || (!content && size)) broken(s.m_filename);
        u.file(s.m_filename, {static_cast<const char*>(content.get()), size}, mode & 0100);
        u.tell(read += s.m_comp_size);
    }
}

std::string gunzip(std::string_view p) {
    auto byte = [&](size_t i) { return i < p.size() ? static_cast<unsigned char>(p[i]) : 0u; };
    auto number = [&](size_t i) { return byte(i) | byte(i + 1) << 8 | byte(i + 2) << 16 | byte(i + 3) << 24; };
    if (p.size() < 18 || byte(2) != 8) broken("it cannot be opened");
    const unsigned flags = byte(3);
    size_t at = 10;
    if (flags & 4) at += 2 + byte(at) + (byte(at + 1) << 8);
    for (const unsigned text : {8u, 16u}) // a name and a remark, both end with a zero
        if (flags & text) {
            const size_t end = p.find('\0', at);
            if (end == p.npos) broken("it cannot be opened");
            at = end + 1;
        }
    if (flags & 2) at += 2;
    if (at + 8 > p.size()) broken("it cannot be opened");
    std::string out(number(p.size() - 4), '\0'); // the last number is the size
    if (out.size() > kMost) broken("it is far too large");
    const size_t got = tinfl_decompress_mem_to_mem(out.data(), out.size(), p.data() + at, p.size() - at - 8, 0);
    if (got != out.size() || mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char*>(out.data()), out.size()) != number(p.size() - 8)) broken("its content is not complete");
    return out;
}

void untar(std::string_view t, Unpacker& u) {
    constexpr size_t kBlock = 512;
    std::string longName; // for the file after it
    size_t at = 0;
    for (; at + kBlock <= t.size() && t[at];) {
        const std::string_view h = t.substr(at, kBlock);
        auto text = [&](size_t from, size_t most) { return std::string(h.substr(from, std::min(h.substr(from, most).find('\0'), most))); };
        auto octal = [&](size_t from, size_t most) {
            std::uint64_t v = 0;
            for (const char c : h.substr(from, most))
                if (c >= '0' && c <= '7') v = v * 8 + std::uint64_t(c - '0');
                else if (c != ' ' && c != '\0') broken("a number in it makes no sense");
            return v;
        };
        unsigned sum = 0;
        for (size_t i = 0; i < kBlock; ++i) sum += i >= 148 && i < 156 ? ' ' : static_cast<unsigned char>(h[i]);
        if (sum != octal(148, 8)) broken("a file has a wrong checksum");
        const std::uint64_t size = octal(124, 12);
        at += kBlock;
        if (size > t.size() - at) broken("it ends too early");
        const std::string_view content = t.substr(at, size);
        std::string name = text(0, 100);
        if (h.substr(257, 6) == std::string_view("ustar\0", 6) && h[345]) name = text(345, 155) + "/" + name;
        const char kind = h[156];
        if (kind == 'L') longName = content.substr(0, content.find('\0'));
        else if (kind == 'x') { // lines like "30 path=a/very/long/name\n"
            for (size_t i = 0; i < content.size();) {
                const size_t length = size_t(std::strtoul(std::string(content.substr(i, 12)).c_str(), nullptr, 10));
                if (length < 5 || length > content.size() - i) broken("a name in it makes no sense");
                const std::string_view l = content.substr(i, length - 1);
                if (const size_t s = l.find(' '); s != l.npos && l.substr(s + 1).starts_with("path=")) longName = l.substr(s + 6);
                i += length;
            }
        } else if (kind != 'g') { // a remark about the whole archive
            if (!longName.empty()) name = std::exchange(longName, {});
            if (kind == '5') u.folder(name);
            else if (kind == '0' || kind == '\0') u.file(name, content, octal(100, 8) & 0100);
            else broken("there is something in it that is neither a file nor a folder");
        }
        at += (size + kBlock - 1) / kBlock * kBlock;
        u.tell(std::uint64_t(double(std::min(at, t.size())) / double(t.size()) * double(u.total)));
    }
    if (at + kBlock > t.size()) broken("it ends too early"); // an empty block is the end
}
} // namespace

FileList unpack(std::string_view package, const fs::path& to, const Progress& progress) {
    Unpacker u{to, progress, package.size()};
    fs::create_directories(to);
    if (package.starts_with("PK")) unzip(package, u);
    else if (package.starts_with("\x1f\x8b")) untar(gunzip(package), u);
    else broken("it is neither .zip nor .tar.gz");
    u.tell(u.total);
    return std::move(u.files);
}

} // namespace wz::launcher

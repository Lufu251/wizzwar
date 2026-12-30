#include "release.hpp"
#include "json_util.hpp"
#include <charconv>
#include <format>

namespace wz::launcher {

std::optional<Version> parseVersion(std::string_view s) {
    if (s.starts_with('v')) s.remove_prefix(1);
    Version v;
    int* const parts[] = {&v.major, &v.minor, &v.patch};
    for (int i = 0; i < 3; ++i) {
        if (i) {
            if (!s.starts_with('.')) return {};
            s.remove_prefix(1);
        }
        const auto r = std::from_chars(s.data(), s.data() + s.size(), *parts[i]);
        if (r.ec != std::errc() || *parts[i] < 0) return {};
        s.remove_prefix(size_t(r.ptr - s.data()));
    }
    return s.empty() ? std::optional(v) : std::nullopt;
}
std::string toText(const Version& v) { return std::format("{}.{}.{}", v.major, v.minor, v.patch); }

Release parseRelease(const std::string& answer, std::string_view system) {
    const json j = parseJson(answer, "the answer of GitHub");
    auto text = [](const json& o, const char* key) { return o.contains(key) && o.at(key).is_string() ? o.at(key).get<std::string>() : std::string(); };
    const auto v = parseVersion(text(j, "tag_name"));
    if (!v) throw std::runtime_error("the newest release on GitHub has no version number");
    Release r;
    r.version = *v;
    r.notes = text(j, "body");
    const std::string name = std::format("wizzwar-{}-{}", toText(*v), system);
    if (j.contains("assets") && j.at("assets").is_array())
        for (const json& a : j.at("assets")) {
            if (text(a, "name") != name || (a.contains("state") && text(a, "state") != "uploaded")) continue;
            r.url = text(a, "browser_download_url");
            r.size = a.value("size", std::uint64_t(0));
            if (const std::string d = text(a, "digest"); d.starts_with("sha256:")) r.sha256 = d.substr(7);
        }
    return r;
}

std::string NoteLine::text() const {
    std::string s;
    for (const Piece& p : pieces) s += p.text;
    return s;
}

// **strong**, *leaning*, `code` and [links](address): only strong is shown, of the others the text stays
static std::vector<NoteLine::Piece> pieces(std::string_view s) {
    std::vector<NoteLine::Piece> all;
    std::string now;
    bool strong = false, leaning = false, code = false;
    auto done = [&] {
        if (!now.empty()) all.push_back({now, strong});
        now.clear();
    };
    for (size_t i = 0; i < s.size(); ++i) {
        const std::string_view rest = s.substr(i);
        const char next = i + 1 < s.size() ? s[i + 1] : ' ';
        if (rest[0] == '`') code = !code;
        else if (code) now += rest[0];
        else if (rest.starts_with("**")) done(), strong = !strong, ++i;
        else if (rest[0] == '*' && (leaning || next != ' ')) leaning = !leaning;
        else if (rest[0] == '\\' && std::ispunct(static_cast<unsigned char>(next))) now += next, ++i;
        else if (rest[0] == '[') {
            const size_t close = rest.find("]("), end = close == rest.npos ? close : rest.find(')', close);
            if (end == rest.npos) now += '[';
            else {
                for (const char c : rest.substr(1, close - 1))
                    if (c != '`' && c != '*') now += c;
                i += end;
            }
        } else now += rest[0];
    }
    done();
    return all;
}

std::vector<NoteLine> readNotes(const std::string& markdown) {
    std::vector<NoteLine> all;
    std::istringstream in(markdown);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
        const size_t indent = line.find_first_not_of(" \t");
        if (indent == line.npos) continue;
        std::string_view s = std::string_view(line).substr(indent);
        if (s[0] == '|' || s.starts_with("---") || s.starts_with("<!--")) continue; // tables and lines
        NoteLine l;
        if (const size_t marks = s.find_first_not_of('#'); s[0] == '#' && marks != s.npos && s[marks] == ' ') {
            s.remove_prefix(marks + 1);
            if (s.starts_with("Download")) break;
            if (s == "What's new") continue; // the window says so itself
            l.kind = NoteLine::Heading;
        } else if (s.starts_with("- ") || s.starts_with("* ")) {
            s.remove_prefix(2);
            l.kind = NoteLine::Bullet;
            l.depth = int(std::min<size_t>(indent / 2, 3));
        }
        l.pieces = pieces(s);
        if (l.pieces.empty()) continue;
        if (l.kind == NoteLine::Text && l.pieces.size() == 1 && l.pieces[0].strong) l.kind = NoteLine::Heading; // a line that is strong as a whole
        all.push_back(std::move(l));
    }
    return all;
}

} // namespace wz::launcher

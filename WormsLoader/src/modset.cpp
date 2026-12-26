// Compares two players' mod lists. The other player's list comes from the network: anything malformed is skipped.
#include "loader.h"
#include <sstream>

struct Entry { std::string name, version, hash; bool client; };

// "name@version[@file hash@n|c];..." The short form is the net-affecting list of loaders before 1.2.0.
static std::vector<Entry> parse(const std::string& list) {
    std::vector<Entry> out;
    std::istringstream in(list);
    for (std::string item; std::getline(in, item, ';') && out.size() < 100;) {
        std::vector<std::string> f;
        std::istringstream is(item);
        for (std::string s; std::getline(is, s, '@');) f.push_back(s.substr(0, 40));
        if (f.size() < 2 || f[0].empty() || f[1].empty()) continue;
        if (f.size() == 2) out.push_back({f[0], f[1], "", false});
        if (f.size() == 4) out.push_back({f[0], f[1], f[2], f[3] == "c"});
    }
    return out;
}

std::vector<ModDiff> modset_diff(const std::string& host, const std::string& player) {
    std::vector<ModDiff> out;
    auto h = parse(host), p = parse(player);
    auto find = [](const std::vector<Entry>& v, const std::string& name) -> const Entry* {
        for (auto& e : v) if (!e.client && e.name == name) return &e;
        return nullptr;
    };
    for (auto& e : h) {
        if (e.client) continue;
        const Entry* o = find(p, e.name);
        bool same_file = o && (e.hash.empty() || o->hash.empty() || e.hash == o->hash);
        if (!o || o->version != e.version || !same_file) out.push_back({e.name, e.version, o ? o->version : ""});
    }
    for (auto& e : p)
        if (!e.client && !find(h, e.name)) out.push_back({e.name, "", e.version});
    return out;
}

std::string moddiff_text(const ModDiff& d) {
    if (d.need.empty()) return d.mod + " " + d.has + ": the host doesn't have it";
    if (d.has.empty()) return d.mod + " " + d.need + ": not installed";
    if (d.need == d.has) return d.mod + " " + d.need + ": same version, but a different file than the host's";
    return d.mod + ": has " + d.has + ", needs " + d.need;
}

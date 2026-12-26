// Updater: compares the installed loader and mods with update.txt of the latest GitHub release and, when the
// player asks for it, downloads only the files of the outdated ones. A loaded DLL can be renamed but not
// overwritten, so the old file moves to *.wl_old (deleted on the next launch) and the new one takes its place.
// The Nexus Mods build (WL_NEXUS) only reads the two text lists; the download and install code isn't compiled in.
#include "loader.h"
#include <bcrypt.h>
#include <winhttp.h>
#include <filesystem>
#include <mutex>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;

const char* g_update_url = "https://github.com/BassGaming/WormsLoader/releases/latest/download/";
static std::vector<Update*> s_updates; // written once by the check thread, then only read
static std::atomic<bool> s_ready;

const std::vector<Update*>& updater_list() {
    static const std::vector<Update*> none;
    return s_ready ? s_updates : none;
}

struct WinHttp { // closes the handle on every return path
    HINTERNET h;
    ~WinHttp() { if (h) WinHttpCloseHandle(h); }
};

static bool http_get(const std::string& url, std::string* out, std::string* err) {
    std::wstring w(url.begin(), url.end()); // ASCII: fixed base + validated asset name
    wchar_t host[256];
    URL_COMPONENTS u = {sizeof u};
    u.lpszHostName = host; u.dwHostNameLength = 256;
    u.dwUrlPathLength = (DWORD)-1;
    auto fail = [&](const char* what) { *err = std::string(what) + " (error " + std::to_string(GetLastError()) + ")"; return false; };
    if (!WinHttpCrackUrl(w.c_str(), 0, 0, &u)) return fail("bad URL");
    WinHttp ses{WinHttpOpen(L"WormsLoader", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0)};
    if (!ses.h) return fail("cannot start WinHTTP");
    WinHttpSetTimeouts(ses.h, 10000, 10000, 10000, 15000);
    DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2; // off by default before Windows 8.1
    WinHttpSetOption(ses.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls);
    WinHttp con{WinHttpConnect(ses.h, host, u.nPort, 0)};
    if (!con.h) return fail("cannot connect");
    WinHttp req{WinHttpOpenRequest(con.h, L"GET", u.lpszUrlPath, nullptr, nullptr, nullptr,
                                   u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)};
    if (!req.h || !WinHttpSendRequest(req.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(req.h, nullptr))
        return fail("no connection to the update server");
    DWORD status = 0, n = sizeof status;
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &n, nullptr);
    if (status != 200) { *err = "update server answered HTTP " + std::to_string(status); return false; }
    char buf[16384];
    for (;;) {
        if (!WinHttpReadData(req.h, buf, sizeof buf, &n)) return fail("download interrupted");
        if (!n) return true;
        out->append(buf, n);
        if (out->size() > 64u << 20) { *err = "file too large"; return false; }
    }
}

#ifndef WL_NEXUS
static std::string sha256_hex(const std::string& data) { // "" on failure
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    BYTE d[32];
    char hex[65] = {};
    if (!BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) {
        if (!BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0)) {
            if (!BCryptHashData(h, (PUCHAR)data.data(), (ULONG)data.size(), 0) && !BCryptFinishHash(h, d, sizeof d, 0))
                for (int i = 0; i < 32; i++) sprintf_s(hex + 2 * i, 3, "%02x", d[i]);
            BCryptDestroyHash(h);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return hex;
}
#endif

bool version_newer(const std::string& a, const std::string& b) { // a > b; an unreadable version counts as 0
    int x[3] = {}, y[3] = {};
    sscanf_s(a.c_str(), "%d.%d.%d", x, x + 1, x + 2);
    sscanf_s(b.c_str(), "%d.%d.%d", y, y + 1, y + 2);
    return std::lexicographical_compare(y, y + 3, x, x + 3);
}

// The list comes from the network: a component may only write its own files, never the player's settings.
static bool path_ok(const std::string& name, const std::string& path) {
    if (name == kLoaderName) return path == "dinput8.dll";
    std::string dir = "Mods\\" + name + "\\";
    return name.find_first_of("\\/:.") == std::string::npos && path.size() > dir.size() && !path.compare(0, dir.size(), dir) &&
           path.find("..") == std::string::npos && path.find_first_of("/:") == std::string::npos &&
           _stricmp(path.c_str() + dir.size(), "settings.ini");
}

// Lines: name|version|path in the game folder|release asset|sha256 (written by release.ps1).
// Any malformed line rejects the whole list, so a mod is never updated by half.
bool update_parse(const std::string& text, const std::vector<std::pair<std::string, std::string>>& installed,
                  std::vector<Update*>* out) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> f;
        std::istringstream ls(line);
        for (std::string s; std::getline(ls, s, '|');) f.push_back(s);
        if (f.size() != 5 || f[0].empty() || !path_ok(f[0], f[2]) || f[4].size() != 64) return false;
        for (char c : f[3]) if (!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-", c)) return false;
        const std::string* have = nullptr;
        for (auto& i : installed) if (!_stricmp(i.first.c_str(), f[0].c_str())) have = &i.second;
        if (have && !version_newer(f[1], *have)) continue;
        Update* u = nullptr;
        for (Update* x : *out) if (x->name == f[0]) u = x;
        if (!u) { u = new Update(); u->name = f[0]; u->version = f[1]; u->fresh = !have; out->push_back(u); }
        u->files.push_back({f[2], f[3], f[4]});
    }
    return true;
}

#ifndef WL_NEXUS
static std::mutex s_install_mx;

static bool install(Update* u) {
    // Download and check everything first; only then touch the installed files.
    for (auto& f : u->files) {
        std::string data, full = g_game_dir + f.path;
        if (!http_get(g_update_url + f.asset, &data, &u->error)) return false;
        if (_stricmp(sha256_hex(data).c_str(), f.sha256.c_str())) { u->error = f.asset + ": checksum mismatch"; return false; }
        std::error_code ec;
        fs::create_directories(fs::path(full).parent_path(), ec);
        FILE* o = nullptr;
        bool ok = !fopen_s(&o, (full + ".wl_new").c_str(), "wb");
        if (ok) {
            ok = fwrite(data.data(), 1, data.size(), o) == data.size();
            ok = !fclose(o) && ok;
        }
        if (!ok) { u->error = "cannot write " + f.path; return false; }
    }
    for (size_t i = 0; i < u->files.size(); i++) {
        std::string full = g_game_dir + u->files[i].path, old = full + ".wl_old";
        DeleteFileA(old.c_str());
        bool moved = MoveFileA(full.c_str(), old.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND;
        if (moved && MoveFileA((full + ".wl_new").c_str(), full.c_str())) continue;
        u->error = "cannot replace " + u->files[i].path + " (error " + std::to_string(GetLastError()) + ")";
        if (moved) MoveFileA(old.c_str(), full.c_str());
        while (i-- > 0) { // put the already replaced files back
            full = g_game_dir + u->files[i].path;
            if (!MoveFileExA((full + ".wl_old").c_str(), full.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(full.c_str());
        }
        return false;
    }
    return true;
}

static void run(Update* u) { // call with s_install_mx held
    if (u->state == Update::Done) return;
    u->state = Update::Busy;
    u->error.clear();
    bool ok = install(u);
    wl_log("update %s -> %s: %s", u->name.c_str(), u->version.c_str(), ok ? "installed, active after a restart" : u->error.c_str());
    u->state = ok ? Update::Done : Update::Failed;
}

void updater_start(Update* u) {
    if (u->state == Update::Busy || u->state == Update::Done) return;
    u->state = Update::Busy;
    std::thread([u] {
        std::lock_guard<std::mutex> lk(s_install_mx);
        // A new mod may need the new loader's API, so an outdated loader always goes first.
        for (Update* l : s_updates) {
            if (l->name != kLoaderName || l == u) continue;
            run(l);
            if (l->state != Update::Done) { u->error = "WormsLoader itself could not be updated"; u->state = Update::Failed; return; }
        }
        run(u);
    }).detach();
}
#endif

// Leftovers of the last update. If the game was killed between the two renames, the old file goes back.
static void cleanup() {
    std::vector<fs::path> left{g_game_dir + "dinput8.dll.wl_old", g_game_dir + "dinput8.dll.wl_new"};
    std::error_code ec;
    for (fs::recursive_directory_iterator it(g_game_dir + "Mods", ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == L".wl_old" || it->path().extension() == L".wl_new") left.push_back(it->path());
    for (auto& p : left) {
        fs::path target = p;
        target.replace_extension();
        std::error_code e;
        if (p.extension() == L".wl_old" && fs::exists(p, e) && !fs::exists(target, e)) fs::rename(p, target, e);
        else fs::remove(p, e);
    }
}

void updater_check() {
    cleanup();
    std::string text, err;
    if (!http_get(std::string(g_update_url) + "update.txt", &text, &err)) { wl_log("update check: %s", err.c_str()); return; }
    std::vector<std::pair<std::string, std::string>> installed{{kLoaderName, kLoaderVersion}};
    for (Mod* m : g_mods) installed.push_back({m->name, m->version});
    if (!update_parse(text, installed, &s_updates)) { s_updates.clear(); wl_log("update check: invalid update list"); return; }
    text.clear();
    if (http_get(std::string(g_update_url) + "mods.txt", &text, &err)) { // lines: name|description
        std::istringstream in(text);
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t bar = line.find('|');
            if (bar == std::string::npos) continue;
            for (Update* u : s_updates) if (u->name == line.substr(0, bar)) u->description = line.substr(bar + 1);
        }
    }
    for (Update* u : s_updates) wl_log("%s available: %s %s", u->fresh ? "new mod" : "update", u->name.c_str(), u->version.c_str());
    if (s_updates.empty()) wl_log("update check: everything is up to date");
    s_ready = true;
}

void updater_init() { std::thread(updater_check).detach(); }

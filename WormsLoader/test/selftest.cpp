// wl_selftest: checks what can be checked without the game. Exit code 0 = pass.
#undef NDEBUG // asserts are the test
#include "loader.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <fstream>

std::string g_game_dir;
std::vector<Mod*> g_mods;
void wl_log(const char* fmt, ...) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); puts(""); }

// updater.cpp internals
extern const char* g_update_url;
void updater_check();
bool update_parse(const std::string& text, const std::vector<std::pair<std::string, std::string>>& installed, std::vector<Update*>* out);

static std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
#ifndef WL_NEXUS
static int finish(Update* u) {
    updater_start(u);
    while (u->state == Update::Busy) Sleep(10);
    return u->state;
}
#endif

// Driven by test_update.py, which serves the release files and prepares the game folder.
static int test_update(const char* url, const char* dir) {
    g_update_url = url;
    g_game_dir = dir;
    for (const char* n : {"Good", "Bad", "Current"}) {
        Mod* m = new Mod();
        m->name = n;
        m->version = "1.0.0";
        g_mods.push_back(m);
    }
    std::string mods = g_game_dir + "Mods\\", good = mods + "Good\\Good.dll";
    assert(LoadLibraryA(good.c_str())); // in use, like in the game
    updater_check();
    assert(slurp(mods + "Current\\Current.dll") == "current"); // interrupted update rolled back
    auto& l = updater_list();
    assert(l.size() == 4 && l[0]->name == "WormsLoader" && l[1]->name == "Good" && l[2]->name == "Bad");
    assert(!l[1]->fresh && l[3]->fresh && l[3]->name == "NotInstalled" && l[3]->description == "A | new mod");
#ifdef WL_NEXUS // reports the same updates, leaves the files alone
    assert(slurp(g_game_dir + "dinput8.dll") == "old loader" && !std::ifstream(mods + "NotInstalled\\NotInstalled.dll"));
#else
    assert(finish(l[1]) == Update::Done);
    assert(l[0]->state == Update::Done && slurp(g_game_dir + "dinput8.dll") == "new loader"); // came along first
    assert(slurp(good) == "new good" && slurp(mods + "Good\\data\\a.txt") == "new data");
    assert(finish(l[2]) == Update::Failed); // wrong checksum: nothing touched
    assert(slurp(mods + "Bad\\Bad.dll") == "old bad");
    assert(finish(l[3]) == Update::Done && slurp(mods + "NotInstalled\\NotInstalled.dll") == "x");
#endif
    puts("update test ok");
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 3) return test_update(argv[1], argv[2]);

    assert(version_newer("1.10.0", "1.9.9") && version_newer("1.0.0", "") && !version_newer("1.0.0", "1.0.0") && !version_newer("0.9.0", "1.0.0"));
    const std::string sha(64, 'a');
    auto parses = [&](const std::string& head) {
        std::vector<Update*> out;
        return update_parse(head + "|" + sha + "\r\n", {{"A", "1.0.0"}}, &out) && out.size() == 1;
    };
    assert(parses("A|2.0.0|Mods\\A\\A.dll|A.dll"));
    for (const char* bad : {"A|2.0.0|Mods\\B\\B.dll|A.dll", "A|2.0.0|Mods\\A\\..\\..\\x.dll|A.dll", "A|2.0.0|C:\\x.dll|A.dll",
                            "A|2.0.0|Mods\\A\\settings.ini|A.dll", "A|2.0.0|Mods\\A\\A.dll|../x", "WormsLoader|2.0.0|x.dll|x.dll", "<html>"})
        assert(!parses(bad));

    // Must match the game's hash (exe 0x9c0410); value cross-checked against the exe's algorithm in Python.
    assert(djb2x("ScreenMain") == 0x7d25f4c2);

    const std::string host = "A@2.0.0@11@n;B@1.0.0@22@n;C@1.0.0@33@c;D@1.0.0@44@n;";
    auto d = modset_diff(host, "A@1.0.0@10@n;D@1.0.0@45@n;E@1.0.0@55@n;F@1.0.0@66@c;junk;@@@@;x@");
    assert(d.size() == 4);
    assert(moddiff_text(d[0]) == "A: has 1.0.0, needs 2.0.0" && moddiff_text(d[1]) == "B 1.0.0: not installed");
    assert(d[2].mod == "D" && d[2].need == d[2].has && d[3].mod == "E" && d[3].need.empty());
    assert(modset_diff(host, host).empty() && modset_diff("A@2.0.0;B@1.0.0;D@1.0.0;", host).empty()); // host older than 1.2.0

    char tmp[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    Mod m;
    m.dir = std::string(tmp) + "wl_selftest_";
    DeleteFileA((m.dir + "settings.ini").c_str());
    Setting b{"b", "B", SettingType::Bool}, i{"i", "I", SettingType::Int}, f{"f", "F", SettingType::Float};
    b.value.b = true; i.value.i = 7; i.imin = 0; i.imax = 10; f.value.f = 1.5f; f.fmin = 0; f.fmax = 2;
    m.settings = {&b, &i, &f};
    m.hotkeys.push_back({"k", "K", 0x75});
    config_save(&m);

    b.value.b = false; i.value.i = 0; f.value.f = 0; m.hotkeys[0].vk = 0;
    config_load(&m);
    assert(b.value.b && i.value.i == 7 && f.value.f == 1.5f && m.hotkeys[0].vk == 0x75);

    WritePrivateProfileStringA("settings", "i", "999", (m.dir + "settings.ini").c_str()); // hand-edited ini
    config_load(&m);
    assert(i.value.i == 10); // clamped

    DeleteFileA((m.dir + "settings.ini").c_str());

    const std::string logs = std::string(tmp) + "wl_selftest_logs\\";
    auto log_n = [&](int n) { return logs + "WormsLoader." + std::to_string(n) + ".log"; };
    CreateDirectoryA(logs.c_str(), nullptr);
    for (int s = 1; s <= 12; s++) { // 12 sessions
        log_rotate(logs);
        std::ofstream(logs + "WormsLoader.log") << s;
    }
    assert(slurp(log_n(1)) == "11" && slurp(log_n(10)) == "2" && !std::ifstream(log_n(11)) && !std::ifstream(log_n(0)));
    {
        std::ifstream running(logs + "WormsLoader.log"); // a second game start must not push out old logs
        log_rotate(logs);
    }
    assert(slurp(logs + "WormsLoader.log") == "12" && slurp(log_n(1)) == "11" && slurp(log_n(10)) == "2");
    for (int n = 1; n <= 10; n++) DeleteFileA(log_n(n).c_str());
    DeleteFileA((logs + "WormsLoader.log").c_str());
    RemoveDirectoryA(logs.c_str());
    puts("selftest ok");
    return 0;
}

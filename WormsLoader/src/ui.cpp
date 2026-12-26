// Overlay: Dear ImGui drawn in the system opengl32!wglSwapBuffers, i.e. after ReShade's effects.
// Shows the "Mods" button on the main menu and the Mods screen; routes hotkeys; blocks game
// input (window messages + DirectInput) while the overlay has focus.
#include "loader.h"
#include <MinHook.h>
#include <algorithm>
#include <map>
#include <GL/gl.h>
#define IMGUI_DEFINE_MATH_OPERATORS
#include <imgui.h>
#include <imgui_internal.h> // ImClamp
#include <backends/imgui_impl_opengl2.h>
#include <backends/imgui_impl_win32.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

typedef BOOL(WINAPI* SwapBuffers_t)(HDC);
static SwapBuffers_t o_Swap;
static HWND s_hwnd;
static HGLRC s_glrc;
static bool s_open;          // Mods screen visible
static bool s_capture;       // overlay owns input this frame
enum { kPageLoader = -1, kPageLobby = -2, kPageNew = 1000 }; // other values: index into g_mods
static int s_selected = kPageLoader; // kPageNew + i = updater_list()[i], a mod to download
static Hotkey s_menu_key{"menu_key", "Open/close this menu", VK_INSERT}; // not F1-F12: weapon shortcuts in a match
static Hotkey* s_rebinding;
static Mod* s_rebinding_mod;
static unsigned s_screen;
static int s_key_up_vk; // pending WM_KEYUP of WL_Api.press_key
static double s_key_up_at;
static void release_key();
static char s_relay_buf[128];
static std::string s_seen_new;
static const ImVec4 kYellow(1, .85f, .35f, 1);
static const unsigned kScreenMain = djb2x("ScreenMain");

static unsigned read_screen_hash() {
    __try {
        int depth = *(int*)g_game->screen_depth;
        if (depth <= 0 || depth > 64) return 0;
        BYTE* obj = *(BYTE**)(g_game->screen_stack + 8 * depth);
        return obj ? *(unsigned*)(obj + 8) : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static std::string key_name(int vk) {
    if (!vk) return "(unbound)";
    char buf[64] = {};
    LONG sc = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC) << 16;
    if (vk >= VK_PRIOR && vk <= VK_HELP) sc |= 1 << 24; // extended keys (arrows, ins/del, ...)
    if (!GetKeyNameTextA(sc, buf, sizeof buf)) sprintf_s(buf, "VK 0x%02X", vk);
    return buf;
}

static void save_hotkey(Hotkey* h, Mod* m) { // m null = the loader's own key
    if (m) config_save(m);
    else loader_ini_set(h->id.c_str(), std::to_string(h->vk));
}

static LRESULT CALLBACK h_WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        bool repeat = (lp >> 30) & 1;
        if (s_rebinding && !repeat) {
            s_rebinding->vk = wp == VK_ESCAPE ? 0 : (int)wp;
            save_hotkey(s_rebinding, s_rebinding_mod);
            s_rebinding = nullptr;
            return 0;
        }
        if (s_menu_key.vk && (int)wp == s_menu_key.vk && !repeat && !(s_open && ImGui::GetIO().WantTextInput)) {
            s_open = !s_open;
            return 0;
        }
        if (s_open && wp == VK_ESCAPE) { s_open = false; return 0; }
        if (!s_open && !repeat) api_dispatch_hotkey((int)wp);
    }
    if (ImGui::GetCurrentContext()) {
        // Mouse position and buttons come from the game's cursor and DirectInput (see h_Swap). Windows mouse
        // messages carry the Windows cursor position, which is elsewhere, so ImGui never sees them.
        bool mouse = (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_MOUSELEAVE ||
                     (msg >= WM_NCMOUSEMOVE && msg <= WM_NCMBUTTONDBLCLK) || msg == WM_SETCURSOR;
        if (!mouse) ImGui_ImplWin32_WndProcHandler(h, msg, wp, lp);
        // Mouse moves always reach the game (it hides the Windows cursor on them); clicks, wheel and keys don't
        // while the overlay has input.
        bool blocked = (msg > WM_MOUSEMOVE && msg <= WM_MOUSELAST) || (msg >= WM_KEYFIRST && msg <= WM_KEYLAST);
        if (blocked && s_capture) return 0;
    }
    return CallWindowProcA((WNDPROC)GetPropA(h, "wl_wndproc"), h, msg, wp, lp);
}

static void draw_setting(Mod* m, Setting* s) {
    bool changed = false, edited = false;
    // Numbers get a slider plus a typed input box; both save on release.
    float w = ImGui::CalcItemWidth();
    ImGui::PushID(s);
    switch (s->type) {
    case SettingType::Bool: changed = ImGui::Checkbox(s->label.c_str(), &s->value.b); break;
    case SettingType::Int:
        ImGui::SetNextItemWidth(w * .7f);
        ImGui::SliderInt("##slider", &s->value.i, s->imin, s->imax);
        edited = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(w * .3f - ImGui::GetStyle().ItemSpacing.x);
        ImGui::InputInt(s->label.c_str(), &s->value.i, 0, 0);
        s->value.i = s->value.i < s->imin ? s->imin : s->value.i > s->imax ? s->imax : s->value.i;
        break;
    case SettingType::Float:
        ImGui::SetNextItemWidth(w * .7f);
        ImGui::SliderFloat("##slider", &s->value.f, s->fmin, s->fmax);
        edited = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(w * .3f - ImGui::GetStyle().ItemSpacing.x);
        ImGui::InputFloat(s->label.c_str(), &s->value.f, 0, 0, "%.2f");
        s->value.f = s->value.f < s->fmin ? s->fmin : s->value.f > s->fmax ? s->fmax : s->value.f;
        break;
    case SettingType::Enum: {
        std::vector<const char*> items;
        for (auto& o : s->options) items.push_back(o.c_str());
        changed = ImGui::Combo(s->label.c_str(), &s->value.i, items.data(), (int)items.size());
        break;
    }
    }
    if (!s->help.empty()) {
        if (s->type == SettingType::Bool) ImGui::SameLine(ImMax(ImGui::GetFontSize() * 14, ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + 8));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", s->help.c_str());
        ImGui::PopStyleColor();
    }
    // Sliders fire every drag step; saving on release keeps the ini writes cheap.
    if (changed || edited || ImGui::IsItemDeactivatedAfterEdit()) config_save(m);
    ImGui::PopID();
}

// One category: a fold with a count, and buttons that switch all its checkboxes.
static void draw_group(Mod* m, const std::string& title) {
    std::vector<Setting*> list, checks;
    for (Setting* s : m->settings) if (s->group == title) { list.push_back(s); if (s->type == SettingType::Bool) checks.push_back(s); }
    int on = 0;
    for (Setting* s : checks) on += s->value.b;
    std::string label = title;
    if (!checks.empty()) label += "  (" + std::to_string(on) + " of " + std::to_string(checks.size()) + " on)";
    ImGui::PushID((m->name + title).c_str());
    bool open = ImGui::CollapsingHeader((label + "###fold").c_str(), ImGuiTreeNodeFlags_AllowOverlap);
    if (checks.size() > 1) {
        const ImGuiStyle& st = ImGui::GetStyle();
        float w = ImGui::CalcTextSize("All onAll off").x + 4 * st.FramePadding.x + 2 * st.ItemSpacing.x;
        ImGui::SameLine(ImGui::GetContentRegionMax().x - w);
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg)); // or they vanish in the header
        bool all = ImGui::Button("All on");
        ImGui::SameLine();
        bool none = ImGui::Button("All off");
        ImGui::PopStyleColor();
        if (all || none) { for (Setting* s : checks) s->value.b = all; config_save(m); }
    }
    if (open) {
        ImGui::Indent();
        for (Setting* s : list) draw_setting(m, s);
        ImGui::Unindent();
        ImGui::Spacing();
    }
    ImGui::PopID();
}

static Update* find_update(const std::string& name) {
    for (Update* u : updater_list()) if (u->name == name) return u;
    return nullptr;
}

#ifdef WL_NEXUS
static const char* const kEdition = "  (Nexus Mods version)";
static const char* const kNewLabel = "  (not installed)";
static const char* const kNexusNote =
    "You are using the Nexus Mods version. Nexus Mods does not allow auto-updaters, so you have to download updates "
    "manually:\nnexusmods.com/wormsclanwars/mods/1\nOnly the GitHub version has the auto-updater.";

static void draw_nexus_note() {
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImMin(ImGui::GetFontSize() * 34, ImMax(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 20)));
    ImGui::TextUnformatted(kNexusNote);
    ImGui::PopTextWrapPos();
}

static void draw_update(const std::string& name) {
    if (Update* u = find_update(name))
        ImGui::TextColored(kYellow, u->fresh ? "New mod: %s %s" : "Update available: %s %s", name.c_str(), u->version.c_str());
}
#else
static const char* const kEdition = "";
static const char* const kNewLabel = "  (download)";
static void draw_nexus_note() {}

static void draw_update(const std::string& name) {
    Update* u = find_update(name);
    if (!u) return;
    int state = u->state;
    if (state == Update::Busy) ImGui::Text("Downloading %s %s...", name.c_str(), u->version.c_str());
    else if (state == Update::Done) ImGui::TextColored(kYellow, "%s %s installed. Restart the game to use it.", name.c_str(), u->version.c_str());
    else {
        if (state == Update::Failed) ImGui::TextColored(ImVec4(1, .4f, .4f, 1), "Download failed: %s", u->error.c_str());
        if (ImGui::Button(((u->fresh ? "Download " : "Update ") + name + (u->fresh ? " " : " to ") + u->version).c_str())) updater_start(u);
    }
}
#endif

// Big message at the top of the main menu for 20 s. The text lets clicks through; only the button takes them.
static void draw_update_banner(bool visible) {
    static int shown_phase = -1;
    static float shown;
    std::string names[4];
    for (Update* u : updater_list()) {
        if (u->fresh && u->state == Update::Available) continue; // offered in the Mods menu, not here
        std::string& n = names[u->state];
        n += (n.empty() ? "" : ", ") + u->name + " " + u->version;
    }
    int phase = -1;
    for (int p : {Update::Busy, Update::Failed, Update::Done, Update::Available})
        if (phase < 0 && !names[p].empty()) phase = p;
    if (phase != shown_phase) { shown_phase = phase; shown = 0; }
    if (phase < 0 || !visible || shown >= 20) return;
    ImGuiIO& io = ImGui::GetIO();
    shown += io.DeltaTime < .1f ? io.DeltaTime : .1f; // a loading stall doesn't use up the 20 s

    static const char* const title[] = {"UPDATE AVAILABLE!", "UPDATING...", "RESTART THE GAME!", "UPDATE FAILED"};
    static const char* const info[] = {"Your mods are out of date: ", "Downloading ", "Updated: ", "See the Mods menu. Failed: "};
    float y = io.DisplaySize.y * .03f, cx = io.DisplaySize.x * .5f;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.75f, .12f, .05f, .95f));
    ImGui::PushStyleColor(ImGuiCol_Border, kYellow);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 4);
    ImGui::SetNextWindowPos(ImVec2(cx, y), ImGuiCond_Always, ImVec2(.5f, 0));
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x * .6f, 0));
    ImGui::Begin("##wlupdate", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::SetWindowFontScale(4);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(title[phase]).x) * .5f);
    ImGui::TextColored(kYellow, "%s", title[phase]);
    ImGui::SetWindowFontScale(1.5f);
    ImGui::TextWrapped("%s%s", info[phase], names[phase].c_str());
#ifdef WL_NEXUS
    ImGui::TextWrapped("%s", kNexusNote);
#endif
    y += ImGui::GetWindowHeight();
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);

#ifndef WL_NEXUS
    if (phase != Update::Available) return;
    ImGui::SetNextWindowPos(ImVec2(cx, y), ImGuiCond_Always, ImVec2(.5f, 0));
    ImGui::Begin("##wlupdatebtn", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::SetWindowFontScale(2);
    if (ImGui::Button("Update now"))
        for (Update* u : updater_list()) if (!u->fresh) updater_start(u);
    ImGui::End();
#endif
}

static void draw_hotkey(Hotkey& h, Mod* m) {
    ImGui::PushID(&h);
    std::string label = s_rebinding == &h ? "Press a key... (Esc = unbind)" : key_name(h.vk);
    if (ImGui::Button(label.c_str(), ImVec2(ImGui::GetFontSize() * 14, 0))) { s_rebinding = &h; s_rebinding_mod = m; }
    ImGui::SameLine();
    ImGui::TextUnformatted(h.label.c_str());
    ImGui::PopID();
}

static const ImVec4 kRed(1, .4f, .4f, 1), kGreen(.5f, .9f, .4f, 1);

static void draw_diffs(const std::vector<ModDiff>& diffs) { // names come from other players: never a format string
    for (auto& d : diffs) ImGui::BulletText("%s", moddiff_text(d).c_str());
}

// Why this lobby was refused and how to fix it, until dismissed.
static void draw_refusal() {
    if (!g_refusal.show) return;
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(io.DisplaySize * 0.5f, ImGuiCond_Always, ImVec2(.5f, .5f));
    ImGui::Begin("You can't join this lobby", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
    ImGui::TextUnformatted(g_refusal.vanilla_host ? "The host plays without WormsLoader mods. Your mods differ:"
                                                  : "Your mods differ from the host's:");
    draw_diffs(g_refusal.diffs);
    if (g_refusal.diffs.empty()) ImGui::BulletText("The host has another game version.");
    ImGui::Separator();
    bool host_behind = false, update = false;
    for (auto& d : g_refusal.diffs) {
        if (!d.has.empty() && (d.need.empty() || version_newer(d.has, d.need))) { host_behind = true; continue; }
        if (find_update(d.mod)) { draw_update(d.mod); update = true; }
    }
    if (update) draw_nexus_note();
    if (g_refusal.vanilla_host) ImGui::TextUnformatted("Ask the host to install WormsLoader, or remove these mods from your Mods folder.");
    else if (host_behind) ImGui::TextUnformatted("The host is missing something you have: ask the host to update.");
    if (ImGui::Button("OK")) g_refusal.show = false;
    ImGui::End();
}

static std::string member_status(const LobbyMember& m) {
    if (m.state == LobbyMember::Unknown) return "no mod info (no WormsLoader, or older than 1.2.0)";
    if (m.state == LobbyMember::Mismatch) return "different mods, can't play in this lobby";
    return m.diffs.empty() ? "OK" : "OK, but check:";
}

// Everybody else sees who has the wrong mods: 20 s after every change, click-through. Details on the Lobby page.
static void draw_lobby_warning() {
    static std::string shown_text;
    static float shown;
    std::string text;
    for (auto& m : g_lobby) {
        if (m.state == LobbyMember::Ok && m.diffs.empty()) continue;
        text += m.name + ": " + member_status(m) + "\n";
        for (auto& d : m.diffs) text += "   " + moddiff_text(d) + "\n";
    }
    if (text != shown_text) { shown_text = text; shown = 0; }
    if (text.empty() || s_open || g_refusal.show || shown >= 20) return;
    ImGuiIO& io = ImGui::GetIO();
    shown += io.DeltaTime < .1f ? io.DeltaTime : .1f;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * .5f, io.DisplaySize.y * .03f), ImGuiCond_Always, ImVec2(.5f, 0));
    ImGui::Begin("##wllobby", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::SetWindowFontScale(1.5f);
    ImGui::TextColored(kYellow, "Mod check");
    ImGui::TextUnformatted(text.c_str());
    ImGui::End();
}

static void draw_mod_versions(const std::string& loader, const std::string& mods) { // mods as in g_modlist; shows name and version
    std::string list = "WormsLoader " + loader.substr(0, 40);
    size_t at = 0;
    for (size_t end; (end = mods.find(';', at)) != std::string::npos; at = end + 1) {
        std::string item = mods.substr(at, end - at);
        size_t v = item.find('@');
        if (v != std::string::npos) list += ", " + item.substr(0, v) + " " + item.substr(v + 1, item.find('@', v + 1) - v - 1);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", list.c_str());
    ImGui::PopStyleColor();
}

static void draw_lobby_page() {
    if (g_lobby.empty()) {
        ImGui::TextWrapped("You are not in an online lobby. Once you join or host one, this page compares everyone's mods and versions with the host's.");
        ImGui::Separator();
        ImGui::TextUnformatted("The other players will see that you have:");
        draw_mod_versions(kLoaderVersion, g_modlist);
        return;
    }
    ImGui::TextWrapped("Mods of everyone in this lobby, compared with the host's. Mods that only change a player's own screen don't have to match.");
    for (auto& m : g_lobby) {
        ImGui::Separator();
        ImGui::TextUnformatted((m.name + (m.host ? "  (host)" : "") + (m.me ? "  (you)" : "")).c_str());
        ImGui::SameLine();
        ImGui::TextColored(m.state == LobbyMember::Ok ? m.diffs.empty() ? kGreen : kYellow : m.state == LobbyMember::Unknown ? kYellow : kRed,
                           "%s", member_status(m).c_str());
        draw_diffs(m.diffs);
        if (!m.loader.empty()) draw_mod_versions(m.loader, m.mods);
    }
}

static void draw_new_page(Update* u) {
    ImGui::Text("%s  v%s", u->name.c_str(), u->version.c_str());
    ImGui::TextDisabled(u->state == Update::Done ? "new mod, active after a restart" : "new mod, not installed");
    ImGui::Separator();
    ImGui::TextWrapped("%s", u->description.c_str());
    ImGui::Spacing();
    draw_update(u->name);
    draw_nexus_note();
}

// New mods are announced on the Mods button until the player has opened the menu once.
static std::string new_mods() {
    std::string s;
    for (Update* u : updater_list()) if (u->fresh) s += u->name + ";";
    return s;
}

static void draw_loader_page() {
    ImGui::Text("%s  v%s%s", kLoaderName, kLoaderVersion, kEdition);
    draw_update(kLoaderName);
    draw_nexus_note();
    ImGui::TextWrapped("WormsLoader loads the mods in <game>\\Mods. Online, everyone in a lobby must run the same "
                       "game build and the same mods (client-only mods excepted); other lobbies are refused.");
    ImGui::Separator();
    if (g_game) ImGui::Text("Game: %s %s (supported)", g_game->id, g_game->build);
    else ImGui::Text("Game: unsupported game or build - mods disabled");
    ImGui::Text("Network: %s", g_net_status.c_str());
    ImGui::Text("Mod set: %08x  %s", g_modset_hash, g_modset.empty() ? "(none)" : g_modset.c_str());
    ImGui::Separator();
    ImGui::TextWrapped("Relay server (host:port). Used for lobbies YOU host; joiners follow the host. Empty = Steam P2P.");
    if (ImGui::InputText("Relay", s_relay_buf, sizeof s_relay_buf, ImGuiInputTextFlags_EnterReturnsTrue) ||
        ImGui::IsItemDeactivatedAfterEdit())
        loader_ini_set("relay", s_relay_buf);
    ImGui::SeparatorText("Hotkeys");
    draw_hotkey(s_menu_key, nullptr);
    ImGui::TextWrapped("Works on every screen, also in lobbies and matches. The game uses F1-F12 as weapon shortcuts in a match.");
}

static void draw_mod_page(Mod* m) {
    ImGui::Text("%s  v%s", m->name.c_str(), m->version.c_str());
    if (!m->author.empty()) ImGui::TextDisabled("by %s", m->author.c_str());
    draw_update(m->name); // before the error: an update may fix a mod that doesn't load
    if (find_update(m->name)) draw_nexus_note();
    if (m->client_only) ImGui::TextDisabled("client-only (does not affect other players)");
    if (!m->error.empty()) { ImGui::TextColored(ImVec4(1, .4f, .4f, 1), "Error: %s", m->error.c_str()); return; }
    ImGui::Separator();
    ImGui::TextWrapped("%s", m->description.c_str());
    if (!m->settings.empty()) {
        ImGui::SeparatorText("Settings");
        for (Setting* s : m->settings) if (s->group.empty()) draw_setting(m, s);
        ImGui::Spacing();
        std::vector<std::string> done;
        for (Setting* s : m->settings) {
            if (s->group.empty() || std::find(done.begin(), done.end(), s->group) != done.end()) continue;
            done.push_back(s->group);
            draw_group(m, s->group);
        }
    }
    if (!m->hotkeys.empty()) {
        ImGui::SeparatorText("Hotkeys");
        for (Hotkey& h : m->hotkeys) draw_hotkey(h, m);
    }
}

struct Label { std::string text; float bottom = 1; };
static std::map<std::string, Label> s_labels;
void ui_set_label(const char* mod, const char* text, float bottom) { s_labels[mod] = {text, bottom}; }

struct Overlay { float x = 0, y = 0, radius = 0; std::string text; };
static std::map<std::string, Overlay> s_markers, s_spots;
void ui_set_marker(const char* mod, float x, float y, const char* text) { s_markers[mod] = {x, y, 0, text}; }
void ui_set_spotlight(const char* mod, float x, float y, float radius) { s_spots[mod] = {x, y, radius}; }

static void draw_overlays() {
    ImVec2 size = ImGui::GetIO().DisplaySize;
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    auto pixel = [&](float x, float y) { return ImVec2((x / 1024 + .5f) * size.x, (.5f - y / 576) * size.y); };
    for (auto& [mod, o] : s_spots) {
        if (o.radius <= 0) continue;
        float r = o.radius / 576 * size.y, w = size.x + size.y; // a ring this thick covers the screen from any centre on it
        d->AddCircle(pixel(o.x, o.y), r + w / 2, IM_COL32_BLACK, 96, w);
    }
    for (auto& [mod, o] : s_markers) {
        if (o.text.empty()) continue;
        float font = size.y * .03f;
        ImVec2 t = ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0, o.text.c_str()), p = pixel(o.x, o.y);
        p.x -= t.x / 2; p.y -= t.y;
        d->AddRectFilled(ImVec2(p.x - 6, p.y - 2), ImVec2(p.x + t.x + 6, p.y + t.y + 2), IM_COL32(0, 0, 0, 160), 4);
        d->AddText(ImGui::GetFont(), font, p, IM_COL32(255, 210, 60, 255), o.text.c_str());
    }
}

static void draw_labels() {
    float y = ImGui::GetIO().DisplaySize.y;
    for (auto& [mod, label] : s_labels) {
        const std::string& text = label.text;
        if (text.empty()) continue;
        y = ImMin(y, ImGui::GetIO().DisplaySize.y * label.bottom); // several labels stack upwards
        ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * .985f, y), ImGuiCond_Always, ImVec2(1, 1));
        ImGui::SetNextWindowBgAlpha(.55f);
        ImGui::Begin(("##wllabel" + mod).c_str(), nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing);
        size_t nl = text.find('\n');
        ImGui::SetWindowFontScale(1.8f);
        ImGui::TextColored(kYellow, "%s", text.substr(0, nl).c_str());
        ImGui::SetWindowFontScale(1.3f);
        if (nl != std::string::npos) ImGui::TextUnformatted(text.c_str() + nl + 1);
        y -= ImGui::GetWindowHeight() + 8;
        ImGui::End();
    }
}

static void draw() {
    ImGuiIO& io = ImGui::GetIO();
    unsigned screen = g_known_build ? read_screen_hash() : 0;
    if (screen != s_screen) { wl_log("screen -> %08x", screen); s_screen = screen; }

    if (!g_known_build && ImGui::GetTime() < 20) {
        ImGui::SetNextWindowPos(ImVec2(10, 10));
        ImGui::Begin("##wlwarn", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
        ImGui::TextColored(ImVec4(1, .6f, .2f, 1), "WormsLoader: unknown game build, mods disabled.");
        ImGui::End();
    }

    draw_refusal();
    draw_lobby_warning();
    draw_overlays();
    draw_labels();

    // An unknown build has no known main menu: show the message right away.
    draw_update_banner(!s_open && (screen == kScreenMain || !g_known_build));

    if (screen == kScreenMain && !s_open) {
        // Bottom-left, above the game's news ticker (which sits at ~88-93% of the height).
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * .02f, io.DisplaySize.y * .86f), ImGuiCond_Always, ImVec2(0, 1));
        ImGui::Begin("##wlbtn", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
        ImGui::SetWindowFontScale(1.5f);
        if (ImGui::Button("Mods", ImVec2(io.DisplaySize.x * .1f, 0))) s_open = true;
        if (!new_mods().empty() && new_mods() != s_seen_new) {
            ImGui::SameLine();
            ImGui::TextColored(kYellow, "New mods available!");
        }
        ImGui::End();
    }

    if (s_open) {
        if (!new_mods().empty() && new_mods() != s_seen_new) { s_seen_new = new_mods(); loader_ini_set("seen_new", s_seen_new); }
        io.MouseDrawCursor = true;
        ImGui::SetNextWindowPos(io.DisplaySize * 0.5f, ImGuiCond_Appearing, ImVec2(.5f, .5f));
        ImGui::SetNextWindowSize(io.DisplaySize * ImVec2(.6f, .65f), ImGuiCond_Appearing);
        if (ImGui::Begin("Mods", &s_open, ImGuiWindowFlags_NoCollapse)) {
            ImGui::BeginGroup();
            ImGui::BeginChild("list", ImVec2(ImGui::GetContentRegionAvail().x * .3f, -ImGui::GetTextLineHeightWithSpacing()), ImGuiChildFlags_Borders);
            if (ImGui::Selectable(find_update(kLoaderName) ? "WormsLoader  (update)" : "WormsLoader", s_selected == kPageLoader)) s_selected = kPageLoader;
            if (ImGui::Selectable("Lobby mod check", s_selected == kPageLobby)) s_selected = kPageLobby;
            ImGui::Separator();
            for (int i = 0; i < (int)g_mods.size(); i++) {
                Mod* m = g_mods[i];
                std::string label = m->name + "  v" + m->version + (m->error.empty() ? "" : "  (error)") + (find_update(m->name) ? "  (update)" : "");
                if (ImGui::Selectable(label.c_str(), s_selected == i)) s_selected = i;
            }
            for (int done = 1; done >= 0; done--) { // just downloaded mods count as installed, the others follow as new
                bool header = done;
                for (int i = 0; i < (int)updater_list().size(); i++) {
                    Update* u = updater_list()[i];
                    if (!u->fresh || (u->state == Update::Done) != (done == 1)) continue;
                    if (!header) { ImGui::SeparatorText("New mods"); header = true; }
                    std::string label = u->name + (done ? "  v" + u->version + "  (restart)" : kNewLabel);
                    if (ImGui::Selectable(label.c_str(), s_selected == kPageNew + i)) s_selected = kPageNew + i;
                }
            }
            if (g_mods.empty()) ImGui::TextDisabled(g_known_build ? "No mods installed" : "Mods disabled");
            ImGui::EndChild();
            ImGui::TextUnformatted("Made by BassGaming");
            ImGui::EndGroup();
            ImGui::SameLine();
            ImGui::BeginChild("detail", ImVec2(0, 0));
            if (s_selected == kPageLobby) draw_lobby_page();
            else if (s_selected >= kPageNew) draw_new_page(updater_list()[s_selected - kPageNew]);
            else if (s_selected >= 0 && s_selected < (int)g_mods.size()) draw_mod_page(g_mods[s_selected]);
            else draw_loader_page();
            ImGui::EndChild();
        }
        ImGui::End();
    } else {
        io.MouseDrawCursor = false;
        s_rebinding = nullptr;
    }
    s_capture = s_open || io.WantCaptureMouse;
}

static void create_context(HWND hwnd) {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    // Designed at 720p; scale fonts and sizes to the window height.
    RECT rc; GetClientRect(hwnd, &rc);
    float scale = (rc.bottom - rc.top) / 720.0f;
    if (scale < 1) scale = 1;
    ImFontConfig font;
    font.SizePixels = 13.0f * scale;
    io.Fonts->AddFontDefault(&font);
    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = st.FrameRounding = st.ChildRounding = 6;
    st.FramePadding = ImVec2(8, 4);
    ImVec4* c = st.Colors; // the game's brown/cream menu palette
    c[ImGuiCol_WindowBg] = ImVec4(.24f, .16f, .10f, .96f);
    c[ImGuiCol_ChildBg] = ImVec4(.18f, .12f, .07f, .60f);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = ImVec4(.45f, .28f, .15f, 1);
    c[ImGuiCol_Button] = c[ImGuiCol_FrameBg] = c[ImGuiCol_Header] = ImVec4(.55f, .36f, .20f, 1);
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_HeaderHovered] = ImVec4(.70f, .48f, .26f, 1);
    c[ImGuiCol_ButtonActive] = c[ImGuiCol_FrameBgActive] = c[ImGuiCol_HeaderActive] = ImVec4(.85f, .60f, .30f, 1);
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] = ImVec4(1, .85f, .35f, 1);
    c[ImGuiCol_Border] = c[ImGuiCol_Separator] = ImVec4(.75f, .55f, .30f, .6f);
    c[ImGuiCol_Text] = ImVec4(.98f, .93f, .80f, 1);
    c[ImGuiCol_TextDisabled] = ImVec4(.75f, .68f, .55f, 1);
    st.ScaleAllSizes(scale);
    ImGui_ImplOpenGL2_Init();
    strncpy_s(s_relay_buf, loader_ini("relay", "").c_str(), _TRUNCATE);
    s_menu_key.vk = atoi(loader_ini("menu_key", std::to_string(VK_INSERT).c_str()).c_str()) & 0xff;
    s_seen_new = loader_ini("seen_new", "");
}

// Alt-tab / focus loss makes the game recreate its window and GL context: follow it.
static void attach(HWND hwnd, HGLRC glrc) {
    if (!ImGui::GetCurrentContext()) create_context(hwnd);
    if (hwnd != s_hwnd) {
        if (s_hwnd) ImGui_ImplWin32_Shutdown();
        ImGui_ImplWin32_Init(hwnd);
        if (!GetPropA(hwnd, "wl_wndproc"))
            SetPropA(hwnd, "wl_wndproc", (HANDLE)SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)h_WndProc));
    }
    // New context = our font texture is gone. Not deleted first: in the new context that id may be a game texture.
    if (s_glrc && glrc != s_glrc) ImGui_ImplOpenGL2_CreateFontsTexture();
    wl_log("overlay attached to window %p, GL context %p", hwnd, glrc);
    s_hwnd = hwnd;
    s_glrc = glrc;
}

// The game may own the mouse through DirectInput, in which case no WM_LBUTTON* arrive:
// the button state is also taken from the DirectInput hooks below.
static volatile bool s_di_lmb;

// While the Mods window is open it has its own cursor, moved by the raw DirectInput deltas: in a match the mouse
// moves the camera and no cursor slot follows it. The game doesn't get the movement then.
static volatile LONG s_dx, s_dy;
static int s_delta_src; // 1 = GetDeviceState, 2 = GetDeviceData; the game may call both for the same movement
static void mouse_delta(int src, LONG dx, LONG dy) {
    if (!dx && !dy) return;
    if (!s_delta_src) s_delta_src = src;
    if (src != s_delta_src) return;
    InterlockedExchangeAdd(&s_dx, dx);
    InterlockedExchangeAdd(&s_dy, dy);
}

// The game draws its own cursor, moved by DirectInput deltas only, so it drifts away from the Windows cursor.
// Each local player has a cursor slot (float x, y in GUI space, centre 0,0, Y up). Which slot the mouse drives
// differs between launches, so the overlay follows the slot that moved last. GUI bounds sit after the slots.
static bool game_cursor(ImVec2 display, float* x, float* y) {
    if (!g_known_build) return false;
    const float* bd = (const float*)g_game->cursor_bounds; // min x, min y, max x, max y
    float w = bd[2] - bd[0], h = bd[3] - bd[1];
    if (!(w > 1 && h > 1)) return false;
    static float last[kCursorSlotsMax][2];
    static int active = -1;
    for (int k = 0; k < g_game->cursor_slots && k < kCursorSlotsMax; k++) {
        const float* c = (const float*)(g_game->cursor_slot0 + k * g_game->cursor_stride);
        if (c[0] == last[k][0] && c[1] == last[k][1]) continue;
        bool inside = c[0] >= bd[0] && c[0] <= bd[2] && c[1] >= bd[1] && c[1] <= bd[3];
        if (inside && (last[k][0] != 0 || last[k][1] != 0)) active = k; // a move, not the first read
        last[k][0] = c[0]; last[k][1] = c[1];
    }
    if (active < 0) return false;
    *x = (last[active][0] - bd[0]) / w * display.x;
    *y = (bd[3] - last[active][1]) / h * display.y;
    return true;
}

static bool s_lmb_sent;

// Frame-time stats for the perf log: 0.1 ms buckets up to 100 ms.
static unsigned s_hist[1001];
static void perf_frame(double now, double overlay) {
    static double prev, spent, since;
    static int frames;
    if (prev) { int b = (int)((now - prev) * 1e4); s_hist[b > 1000 ? 1000 : b]++; }
    else since = now;
    prev = now;
    spent += overlay;
    frames++;
    if (now - since < 60) return;
    double p99 = 0, worst = 0;
    unsigned n = 0, need = frames / 100;
    for (int b = 1000; b >= 0; b--) {
        if (s_hist[b] && !worst) worst = b / 10.0;
        n += s_hist[b];
        if (n > need) { p99 = b / 10.0; break; }
    }
    wl_log("perf: %.1f fps, 1%% low %.1f fps (frame %.1f ms), worst %.1f ms, overlay %.3f ms/frame", frames / (now - since),
           p99 ? 1000 / p99 : 0, p99, worst, spent * 1000 / frames);
    memset(s_hist, 0, sizeof s_hist);
    spent = 0; frames = 0; since = now;
}

// The ImGui GL2 backend draws with whatever program/FBO/VBO/texture unit is bound. The game leaves its own
// bound at swap time (ReShade happens to reset them, so without ReShade the overlay was invisible): unbind them
// around our draw, then restore.
typedef void(APIENTRY* GlBind_t)(GLenum, GLuint);
typedef void(APIENTRY* GlUse_t)(GLuint);
typedef void(APIENTRY* GlUnit_t)(GLenum);
static void render_overlay() {
    static HGLRC loaded;
    static GlBind_t bind_fbo, bind_buf;
    static GlUse_t use_prog;
    static GlUnit_t active_tex, client_tex, disable_attrib;
    if (loaded != s_glrc) { // extension pointers are per context
        bind_fbo = (GlBind_t)wglGetProcAddress("glBindFramebufferEXT");
        bind_buf = (GlBind_t)wglGetProcAddress("glBindBufferARB");
        use_prog = (GlUse_t)wglGetProcAddress("glUseProgramObjectARB");
        active_tex = (GlUnit_t)wglGetProcAddress("glActiveTextureARB");
        client_tex = (GlUnit_t)wglGetProcAddress("glClientActiveTextureARB");
        disable_attrib = (GlUnit_t)wglGetProcAddress("glDisableVertexAttribArrayARB");
        loaded = s_glrc;
    }
    GLint fbo = 0, prog = 0, vbo = 0, ibo = 0, unit = 0x84C0 /*TEXTURE0*/, cunit = 0x84C0 /*TEXTURE0*/;
    glGetIntegerv(0x8CA6 /*FRAMEBUFFER_BINDING*/, &fbo);
    glGetIntegerv(0x8B8D /*CURRENT_PROGRAM*/, &prog);
    glGetIntegerv(0x8894 /*ARRAY_BUFFER_BINDING*/, &vbo);
    glGetIntegerv(0x8895 /*ELEMENT_ARRAY_BUFFER_BINDING*/, &ibo);
    glGetIntegerv(0x84E0 /*ACTIVE_TEXTURE*/, &unit);
    glGetIntegerv(0x84E1 /*CLIENT_ACTIVE_TEXTURE*/, &cunit);
    if (bind_fbo) bind_fbo(0x8D40 /*FRAMEBUFFER*/, 0);
    if (use_prog) use_prog(0);
    if (bind_buf) { bind_buf(0x8892 /*ARRAY_BUFFER*/, 0); bind_buf(0x8893 /*ELEMENT_ARRAY_BUFFER*/, 0); }
    if (active_tex) active_tex(0x84C0 /*TEXTURE0*/);
    if (client_tex) client_tex(0x84C0 /*TEXTURE0*/);
    // Everything else the game may leave set that the GL2 backend doesn't touch. Push/pop restores it for the game.
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_ALL_ATTRIB_BITS);
    glColorMask(1, 1, 1, 1);
    glDrawBuffer(GL_BACK);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_FOG);
    // The game's Cg shaders are ARB assembly programs, which glUseProgram(0) doesn't turn off. FXAA (/AA:Fxaa) is the
    // last pass and leaves them on: the overlay was then drawn with the FXAA shader and invisible.
    glDisable(0x8620 /*VERTEX_PROGRAM_ARB*/);
    glDisable(0x8804 /*FRAGMENT_PROGRAM_ARB*/);
    glDisable(GL_TEXTURE_GEN_S); glDisable(GL_TEXTURE_GEN_T);
    if (active_tex)
        for (int u = 1; u < 4; u++) { active_tex(0x84C0 + u); glDisable(GL_TEXTURE_2D); glDisable(GL_TEXTURE_1D); }
    if (active_tex) active_tex(0x84C0);
    if (disable_attrib) for (unsigned a = 0; a < 16; a++) disable_attrib(a);
    glMatrixMode(GL_TEXTURE); glPushMatrix(); glLoadIdentity();
    ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
    glMatrixMode(GL_TEXTURE); glPopMatrix();
    glPopClientAttrib();
    glPopAttrib();
    if (client_tex) client_tex(cunit);
    if (active_tex) active_tex(unit);
    if (bind_buf) { bind_buf(0x8892, vbo); bind_buf(0x8893, ibo); }
    if (use_prog) use_prog(prog);
    if (bind_fbo) bind_fbo(0x8D40, fbo);
}

static BOOL WINAPI h_Swap(HDC dc) {
    HWND hwnd = WindowFromDC(dc);
    HGLRC glrc = wglGetCurrentContext();
    if (hwnd && glrc && (hwnd != s_hwnd || glrc != s_glrc)) attach(hwnd, glrc);
    if (!hwnd || hwnd != s_hwnd) return o_Swap(dc);
    double t0 = wl_time();
    ImGui_ImplOpenGL2_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    POINT p;
    float gx, gy;
    static ImVec2 cur; // last overlay cursor position
    static bool was_open;
    LONG dx = InterlockedExchange(&s_dx, 0), dy = InterlockedExchange(&s_dy, 0);
    if (s_open && s_delta_src) {
        if (!was_open && g_known_build && read_screen_hash() != kScreenMain) cur = io.DisplaySize * .5f; // no visible cursor to continue from
        cur.x = ImClamp(cur.x + dx, 0.f, io.DisplaySize.x - 1);
        cur.y = ImClamp(cur.y + dy, 0.f, io.DisplaySize.y - 1);
    }
    else if (game_cursor(io.DisplaySize, &gx, &gy)) cur = ImVec2(gx, gy);
    else if (GetForegroundWindow() == hwnd && GetCursorPos(&p) && ScreenToClient(hwnd, &p)) cur = ImVec2((float)p.x, (float)p.y);
    was_open = s_open;
    io.AddMousePosEvent(cur.x, cur.y);
    if (s_di_lmb != s_lmb_sent) { io.AddMouseButtonEvent(0, s_di_lmb); s_lmb_sent = s_di_lmb; }
    ImGui::NewFrame();
    draw();
    ImGui::Render();
    // Nothing visible (e.g. in a match): skip the GL state save/restore, whose glGet calls can stall the driver.
    if (ImGui::GetDrawData()->TotalVtxCount) render_overlay();
    double overlay = wl_time() - t0;
    BOOL r = o_Swap(dc);
    // Mod frame callbacks run AFTER the present: a frame limiter (FpsCap) then waits before the game reads
    // input for the next frame, not between reading input and showing it (which adds a frame of lag).
    release_key();
    assets_frame();
    net_lobby_tick();
    api_run_frame();
    perf_frame(wl_time(), overlay);
    return r;
}

void ui_install() {
    char path[MAX_PATH];
    GetSystemDirectoryA(path, MAX_PATH);
    strcat_s(path, "\\opengl32.dll"); // the real one; <game>\opengl32.dll is ReShade
    HMODULE gl = LoadLibraryA(path);
    void* swap = gl ? (void*)GetProcAddress(gl, "wglSwapBuffers") : nullptr;
    if (!swap || g_api.hook(swap, (void*)h_Swap, (void**)&o_Swap)) wl_log("overlay: cannot hook wglSwapBuffers");
}

// ---- DirectInput: hide input from the game while the overlay has it -------------------
typedef HRESULT(WINAPI* CreateDevice_t)(void*, REFGUID, void**, void*);
typedef HRESULT(WINAPI* GetDeviceState_t)(void*, DWORD, void*);
typedef HRESULT(WINAPI* GetDeviceData_t)(void*, DWORD, void*, DWORD*, DWORD);
static CreateDevice_t o_CreateDevice;
static GetDeviceState_t o_GetDeviceState;
static GetDeviceData_t o_GetDeviceData;
static void* s_mouse;
static const GUID kSysMouse = {0x6F1D2B60, 0xD5A0, 0x11CF, {0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};

bool ui_on_screen(const char* name) { return g_known_build && read_screen_hash() == djb2x(name); }
// The game's GUI screens (e.g. ScreenTitle) take keys from window messages; DirectInput is for gameplay.
// The key is released 0.1 s later (in h_Swap): a down and up in the same frame is usually missed.
void ui_press_key(int vk) {
    if (!s_hwnd || vk <= 0 || vk > 255) return;
    PostMessageW(s_hwnd, WM_KEYDOWN, vk, (MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16) | 1);
    s_key_up_vk = vk;
    s_key_up_at = wl_time() + 0.1;
}
static void release_key() {
    if (!s_key_up_vk || wl_time() < s_key_up_at) return;
    PostMessageW(s_hwnd, WM_KEYUP, s_key_up_vk, (MapVirtualKeyW(s_key_up_vk, MAPVK_VK_TO_VSC) << 16) | 0xC0000001);
    s_key_up_vk = 0;
}

// While the overlay has input, the game sees no keys, buttons or wheel; releases always pass, so a key held while
// the menu opens doesn't get stuck. Mouse MOVEMENT is only hidden while the Mods window is open: otherwise the
// overlay follows the game's own cursor (see game_cursor), which only moves on DirectInput deltas.
static HRESULT WINAPI h_GetDeviceState(void* self, DWORD n, void* out) {
    HRESULT hr = o_GetDeviceState(self, n, out);
    if (FAILED(hr) || !out) return hr;
    if (self == s_mouse && (n == 16 || n == 20)) { // DIMOUSESTATE(2): lX, lY, lZ, rgbButtons[]
        s_di_lmb = ((BYTE*)out)[12] & 0x80;
        mouse_delta(1, ((LONG*)out)[0], ((LONG*)out)[1]);
        if (s_open) memset(out, 0, 8);
        if (s_capture) memset((BYTE*)out + 8, 0, n - 8);
    } else if (s_capture) memset(out, 0, n);
    return hr;
}
static HRESULT WINAPI h_GetDeviceData(void* self, DWORD sz, void* out, DWORD* count, DWORD flags) {
    HRESULT hr = o_GetDeviceData(self, sz, out, count, flags);
    if (FAILED(hr) || !out || !count) return hr;
    DWORD kept = 0;
    for (DWORD i = 0; i < *count; i++) {
        BYTE* item = (BYTE*)out + i * sz; // DIDEVICEOBJECTDATA: dwOfs, dwData, ...
        DWORD ofs = *(DWORD*)item, val = ((DWORD*)item)[1];
        if (self == s_mouse) {
            if (ofs == 12) s_di_lmb = val & 0x80; // DIMOFS_BUTTON0
            if (!(flags & 1 /*DIGDD_PEEK*/) && ofs <= 4) mouse_delta(2, ofs ? 0 : (LONG)val, ofs ? (LONG)val : 0);
            if (s_open && ofs < 8) continue;
            if (s_capture && (ofs == 8 || (ofs >= 12 && (val & 0x80)))) continue; // wheel and button presses
        } else if (s_capture && (val & 0x80)) continue;
        if (kept != i) memmove((BYTE*)out + kept * sz, item, sz);
        kept++;
    }
    *count = kept;
    return hr;
}
static HRESULT WINAPI h_CreateDevice(void* self, REFGUID g, void** dev, void* outer) {
    HRESULT hr = o_CreateDevice(self, g, dev, outer);
    if (SUCCEEDED(hr) && dev && *dev && IsEqualGUID(g, kSysMouse)) s_mouse = *dev;
    if (SUCCEEDED(hr) && dev && *dev && !o_GetDeviceState) { // one implementation shared by all devices
        void** vt = *(void***)*dev;
        g_api.hook(vt[9], (void*)h_GetDeviceState, (void**)&o_GetDeviceState);
        g_api.hook(vt[10], (void*)h_GetDeviceData, (void**)&o_GetDeviceData);
    }
    return hr;
}
void dinput_wrap(void* di) {
    if (!o_CreateDevice) g_api.hook((*(void***)di)[3], (void*)h_CreateDevice, (void**)&o_CreateDevice);
}


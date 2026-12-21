// BYTE Engineering — Call of Duty: Mobile (Unity IL2CPP) Stage 3.2 Pure-External Visuals Overlay (Smooth Pill + Multi-Slot Touch)
// 100% STRICTLY READ-ONLY (Zero memory writes, zero .text patches, zero touch injection)
// Strict All-OFF on boot (True Zero-Background Idle: 0 ioctls / 0 /proc scans until enabled)
// Shares ByteOverlayHost.java + StudioFonts + LUV/EUN StudioUI (EGL + GLES3 + Dear ImGui)

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "imgui.h"
#include "imgui_impl_opengl3.h"

#include "StudioFonts.h"
#include "byte_mem_client.hpp"
#include "codm_offsets.hpp"

namespace {

static constexpr int kConfigVersion = 301;
static constexpr const char* kCodmOffsetsIniPath = "/data/local/tmp/codm_offsets.ini";
static constexpr const char* kSkillMapPath       = "/data/local/tmp/byte_skills.ini";
static constexpr const char* kProbeOutPath       = "/data/local/tmp/byte_probe.txt";
static constexpr const char* kConfigPath         = "/data/local/tmp/.sys_codm_cfg.dat";

enum StudioThemeId {
    THEME_FRIEREN_DAWN = 0,
    THEME_FRIEREN_SKY = 1,
    THEME_FRIEREN_NIGHT = 2,
    THEME_CHRONICLE_AMBER = 3,
    THEME_WINTER_SNOW = 4,
    THEME_EMERALD_GLADE = 5,
    THEME_WHITE_SKY = 6,
    THEME_SAKURA = 7,
    THEME_COUNT = 8
};

struct RuntimeCodmOffsets {
    bool ini_loaded = false;
    std::string target_pkg;
    std::string game_ver;

    uint64_t rva_match_game_slot    = codm::kRvaMatchGameTypeInfoSlot;
    uint64_t il2cpp_static_fields   = codm::kIl2CppStaticFieldsOff;
    uint64_t match_game_static_off  = codm::kMatchGameStaticOff;
    uint64_t rva_local_pawn_slot    = codm::kRvaLocalPawnTypeInfoSlot;
    uint64_t local_pawn_ctrl_field  = codm::kLocalPawnCtrlFieldOff;
    uint64_t rva_native_main_cam    = codm::kRvaNativeMainCameraSlot;
    uint64_t native_cam_vp_off      = codm::kNativeCamVpMatrixOff;

    uint32_t tr_access_off          = codm::kTransformAccessOff;
    uint32_t tr_matrices_off        = codm::kTransformMatricesOff;
    uint32_t tr_indices_off         = codm::kTransformIndicesOff;
    uint32_t tr_matrix_stride       = codm::kTransformMatrixStride;

    uint64_t base_enemy_pawns       = codm::kBaseGameEnemyPawns;
    uint64_t base_all_vehicles      = codm::kBaseGameAllVehicles;

    uint64_t pawn_attackable_info   = codm::kPawnAttackableInfo;
    uint64_t pawn_collider_list     = codm::kPawnColliderList;
    uint64_t pawn_head_bone         = codm::kPawnHeadBone;
    uint64_t pawn_is_alive          = codm::kPawnIsAlive;
    uint64_t pawn_is_bot            = codm::kPawnIsBot;
    uint64_t pawn_player_info       = codm::kPawnPlayerInfo;
    uint64_t pawn_mesh              = codm::kPawnMesh;
    uint64_t pawn_spine_bone        = codm::kPawnSpineBone;
    uint64_t pawn_neck_bone         = codm::kPawnNeckBone;
    uint64_t pawn_hips_bone         = codm::kPawnHipsBone;
    uint64_t pawn_left_ankle_bone   = codm::kPawnLeftAnkleBone;
    uint64_t pawn_right_ankle_bone  = codm::kPawnRightAnkleBone;

    uint64_t attack_health          = codm::kAttackHealth;
    uint64_t attack_max_health      = codm::kAttackMaxHealth;

    uint64_t info_is_dead           = codm::kInfoIsPlayerDead;
    uint64_t info_player_id         = codm::kInfoPlayerId;
    uint64_t info_team_id           = codm::kInfoTeamId;
    uint64_t info_nick_name         = codm::kInfoNickName;
    uint64_t info_ult_skill_id      = codm::kInfoUltSkillId;
    uint64_t info_wildcard_skill_id = codm::kInfoWildCardSkillId;
    uint64_t info_small_skill_id    = codm::kInfoSmallSkillId;
};

// Strict All-OFF feature defaults on boot (True Zero-Background Idle until user toggles ON!)
struct OverlayConfig {
    bool menu_open = false;
    int active_page = 0; // 0=Home, 1=Visuals, 2=Radar, 3=Settings
    int theme_id = THEME_WHITE_SKY;
    float ui_alpha = 0.96f;
    bool show_touch_dot = false;
    bool streamproof = false;
    int touch_rot_override = -1; // -1=Auto, 0..3

    // Pure Read-Only ESP (ALL OFF on boot!)
    bool esp_enabled = false;
    bool esp_box = false;
    int esp_box_style = 0; // 0=Corner, 1=Full Box
    bool esp_filled_box = false;
    bool esp_skeleton = false;
    float skel_thick = 1.6f;
    bool esp_health = false;
    bool esp_name = false;
    bool esp_distance = false;
    bool esp_skill = false;
    bool esp_line = false;
    int esp_line_target = 0; // 0=Top, 1=Center, 2=Bottom
    bool esp_count = false;
    bool esp_alert = false;
    bool esp_threat_warn = false;
    bool esp_hide_bots = false;
    float threat_dist_m = 30.0f;
    float max_dist = 320.0f;
    bool crosshair_fov = false;
    int crosshair_type = 0; // 0=Circle, 1=Plus, 2=Cross
    float fov_radius = 140.0f;

    // Draggable 2D Circular Mini-Radar (OFF on boot!)
    bool radar_enabled = false;
    bool radar_rotate = true;
    float radar_range = 140.0f;
    float radar_size = 185.0f;

    // System Stretch Screen (OFF on boot, auto-resets on OFF/Exit)
    bool stretch_enabled = false;
    int stretch_preset = 0; // 0=16:10, 1=4:3, 2=iPad
};

struct BoneSeg3D {
    byte_mem::Vec3 a{};
    byte_mem::Vec3 b{};
};

struct EnemySnap {
    uint64_t pawn = 0;
    bool is_bot = false;
    float hp = 100.0f;
    float max_hp = 100.0f;
    int32_t team_id = -1;
    int32_t ult_skill_id = 0;
    int32_t wild_skill_id = 0;
    int32_t small_skill_id = 0;
    std::string nick;
    std::string skill_tag;
    byte_mem::Vec3 head{};
    byte_mem::Vec3 root{};
    float dist = 0.0f;
    int skel_cnt = 0;
    BoneSeg3D skel[12]{};
};

struct WorldSnapshot {
    int32_t codm_pid = -1;
    std::string pkg_name;
    uint64_t unity_base = 0;
    uint64_t match_game = 0;
    uint64_t local_ctrl = 0;
    uint64_t local_pawn = 0;
    uint64_t native_cam = 0;
    bool ini_loaded = false;
    std::string ini_ver;
    bool has_vp = false;
    float vp[16]{};
    bool has_cam_pos = false;
    byte_mem::Vec3 cam_pos{};
    float cam_fwd_x = 0.0f;
    float cam_fwd_z = 1.0f;
    bool has_local_pos = false;
    byte_mem::Vec3 local_pos{};
    std::string status = "Idle (All OFF)";
    int raw_list_cnt = 0;
    int drop_alive = 0;
    int drop_dead = 0;
    int drop_pos = 0;
    int drop_dist = 0;
    int drop_self = 0;
    std::vector<EnemySnap> enemies;
};

struct TouchEvent {
    float x = 0.0f;
    float y = 0.0f;
    bool down = false;
};

struct ScrollState {
    bool active = false;
    bool dragging = false;
    bool suppress_clicks = false;
    bool slider_locked = false;
    int last_page = -1;
    ImVec2 start_pos{0.0f, 0.0f};
    ImVec2 last_pos{0.0f, 0.0f};
    float velocity = 0.0f;
};

struct EngineState {
    std::string dev_path = "/dev/diag_ipc0";
    std::atomic<bool> running{false};
    std::atomic<bool> exit_requested{false};
    std::atomic<bool> streamproof_flag{false};
    std::atomic<int> touch_rot_override{-1};
    std::atomic<uint64_t> active_vp_off{codm::kNativeCamVpMatrixOff};
    std::atomic<int> screen_w{1080};
    std::atomic<int> screen_h{2400};
    std::atomic<int> display_rot{0};
    std::atomic<bool> cfg_dirty{false};
    std::atomic<bool> touch_dirty{false};
    std::atomic<bool> dump_probe_req{false};
    std::atomic<bool> reload_ini_req{false};
    std::atomic<bool> stretch_applied{false};
    std::atomic<int> stretch_active_preset{-1};
    std::atomic<pid_t> record_pid{-1};

    std::mutex win_mtx;
    ANativeWindow* active_win = nullptr;
    ANativeWindow* pending_win = nullptr;
    bool has_pending_win = false;

    std::mutex cfg_mtx;
    OverlayConfig cfg{};

    std::mutex snap_mtx;
    WorldSnapshot snap{};

    std::mutex skill_mtx;
    std::unordered_map<int32_t, std::string> skill_map;

    std::mutex touch_mtx;
    std::vector<TouchEvent> touch_queue;
    bool touch_active = false;
    float last_touch_x = 0.0f;
    float last_touch_y = 0.0f;
    std::string touch_dev_name = "init";

    std::mutex toast_mtx;
    std::string toast_msg;
    std::chrono::steady_clock::time_point toast_until{};

    std::mutex shot_mtx;
    bool shot_req = false;
    bool shot_ready = false;
    bool shot_include_overlay = true;
    int shot_w = 0;
    int shot_h = 0;
    std::vector<uint8_t> shot_rgba;

    ImFont* body_font = nullptr;
    ImFont* title_font = nullptr;
    float pill_off_x = 0.0f, pill_off_y = 0.0f;
    bool dragging_pill = false;
    float menu_x = -1.0f, menu_y = -1.0f;
    bool dragging_menu = false;
    float drag_off_x = 0.0f, drag_off_y = 0.0f;
    float radar_x = -1.0f, radar_y = -1.0f;
    bool dragging_radar = false;
    float radar_off_x = 0.0f, radar_off_y = 0.0f;
    ScrollState scroll_l{}, scroll_r{};

    std::thread touch_thread;
    std::thread reader_thread;
    std::thread render_thread;
};

static EngineState g_eng{};

static void SetToast(const std::string& msg, int duration_ms = 2400) {
    std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
    g_eng.toast_msg = msg;
    g_eng.toast_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(duration_ms);
}

static bool IsPlausibleWorldCoord(const byte_mem::Vec3& v) {
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    if (std::fabs(v.x) > 50000.0f || std::fabs(v.y) > 50000.0f || std::fabs(v.z) > 50000.0f) return false;
    return (std::fabs(v.x) + std::fabs(v.y) + std::fabs(v.z)) > 0.05f;
}

static float Vec3Dist(const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static RuntimeCodmOffsets LoadCodmOffsetsIni(const char* path) {
    RuntimeCodmOffsets o{};
    std::ifstream f(path);
    if (!f.is_open()) return o;
    int loaded = 0;
    std::string line;
    while (std::getline(f, line)) {
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string s) {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.erase(s.begin());
            while (!s.empty() && (s.back()  == ' ' || s.back()  == '\t' || s.back()  == '\r')) s.pop_back();
            return s;
        };
        const std::string k = trim(line.substr(0, eq));
        const std::string v = trim(line.substr(eq + 1));
        if (k.empty() || v.empty()) continue;
        if (k == "TargetPackage") { o.target_pkg = v; continue; }
        if (k == "GameVersion")   { o.game_ver   = v; continue; }
        char* endp = nullptr;
        const uint64_t uv = std::strtoull(v.c_str(), &endp, 0);
        if (endp == v.c_str()) continue;
        if (k == "kRvaMatchGameTypeInfoSlot" && uv) { o.rva_match_game_slot = uv; ++loaded; }
        else if (k == "kIl2CppStaticFieldsOff" && uv) { o.il2cpp_static_fields = uv; ++loaded; }
        else if (k == "kMatchGameStaticOff") { o.match_game_static_off = uv; ++loaded; }
        else if (k == "kRvaLocalPawnTypeInfoSlot" && uv) { o.rva_local_pawn_slot = uv; ++loaded; }
        else if (k == "kLocalPawnCtrlFieldOff" && uv) { o.local_pawn_ctrl_field = uv; ++loaded; }
        else if (k == "kRvaNativeMainCameraSlot" && uv) { o.rva_native_main_cam = uv; ++loaded; }
        else if (k == "kNativeCamVpMatrixOff" && uv) { o.native_cam_vp_off = uv; ++loaded; }
        else if (k == "kTransformAccessOff" && uv) { o.tr_access_off = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kTransformMatricesOff" && uv) { o.tr_matrices_off = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kTransformIndicesOff" && uv) { o.tr_indices_off = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kTransformMatrixStride" && uv) { o.tr_matrix_stride = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kBaseGameEnemyPawns" && uv) { o.base_enemy_pawns = uv; ++loaded; }
        else if (k == "kBaseGameAllVehicles" && uv) { o.base_all_vehicles = uv; ++loaded; }
        else if (k == "kPawnAttackableInfo" && uv) { o.pawn_attackable_info = uv; ++loaded; }
        else if (k == "kPawnColliderList" && uv) { o.pawn_collider_list = uv; ++loaded; }
        else if (k == "kPawnHeadBone" && uv) { o.pawn_head_bone = uv; ++loaded; }
        else if (k == "kPawnIsAlive" && uv) { o.pawn_is_alive = uv; ++loaded; }
        else if (k == "kPawnIsBot" && uv) { o.pawn_is_bot = uv; ++loaded; }
        else if (k == "kPawnPlayerInfo" && uv) { o.pawn_player_info = uv; ++loaded; }
        else if (k == "kPawnMesh" && uv) { o.pawn_mesh = uv; ++loaded; }
        else if (k == "kPawnSpineBone" && uv) { o.pawn_spine_bone = uv; ++loaded; }
        else if (k == "kPawnNeckBone" && uv) { o.pawn_neck_bone = uv; ++loaded; }
        else if (k == "kPawnHipsBone" && uv) { o.pawn_hips_bone = uv; ++loaded; }
        else if (k == "kPawnLeftAnkleBone" && uv) { o.pawn_left_ankle_bone = uv; ++loaded; }
        else if (k == "kPawnRightAnkleBone" && uv) { o.pawn_right_ankle_bone = uv; ++loaded; }
        else if (k == "kAttackHealth" && uv) { o.attack_health = uv; ++loaded; }
        else if (k == "kAttackMaxHealth" && uv) { o.attack_max_health = uv; ++loaded; }
        else if (k == "kInfoIsPlayerDead" && uv) { o.info_is_dead = uv; ++loaded; }
        else if (k == "kInfoPlayerId" && uv) { o.info_player_id = uv; ++loaded; }
        else if (k == "kInfoTeamId" && uv) { o.info_team_id = uv; ++loaded; }
        else if (k == "kInfoNickName" && uv) { o.info_nick_name = uv; ++loaded; }
        else if (k == "kInfoUltSkillId" && uv) { o.info_ult_skill_id = uv; ++loaded; }
        else if (k == "kInfoWildCardSkillId" && uv) { o.info_wildcard_skill_id = uv; ++loaded; }
        else if (k == "kInfoSmallSkillId" && uv) { o.info_small_skill_id = uv; ++loaded; }
    }
    o.ini_loaded = (loaded >= 5);
    return o;
}

static void LoadSkillMapFromFile() {
    std::unordered_map<int32_t, std::string> tmp;
    std::ifstream f(kSkillMapPath);
    if (f.is_open()) {
        std::string line;
        while (std::getline(f, line)) {
            const size_t hash = line.find('#');
            if (hash != std::string::npos) line.resize(hash);
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            auto trim = [](std::string s) {
                while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.erase(s.begin());
                while (!s.empty() && (s.back()  == ' ' || s.back()  == '\t' || s.back()  == '\r')) s.pop_back();
                return s;
            };
            const std::string ks = trim(line.substr(0, eq));
            const std::string vs = trim(line.substr(eq + 1));
            if (ks.empty() || vs.empty()) continue;
            int32_t id = std::atoi(ks.c_str());
            if (id > 0) tmp[id] = vs;
        }
    }
    std::lock_guard<std::mutex> lk(g_eng.skill_mtx);
    g_eng.skill_map = std::move(tmp);
}

static std::string LookupSkillName(int32_t skill_id) {
    if (skill_id <= 0) return "";
    std::lock_guard<std::mutex> lk(g_eng.skill_mtx);
    auto it = g_eng.skill_map.find(skill_id);
    if (it != g_eng.skill_map.end()) return it->second;
    auto it7 = g_eng.skill_map.find(skill_id / 100);
    if (it7 != g_eng.skill_map.end()) return it7->second;
    return "";
}

static void SaveConfigToFile(const OverlayConfig& c) {
    FILE* f = std::fopen(kConfigPath, "wb");
    if (!f) { SetToast("Save failed"); return; }
    std::fprintf(f, "cfg_ver=%d\n", kConfigVersion);
    std::fprintf(f, "theme_id=%d\nui_alpha=%.3f\nshow_touch_dot=%d\nstreamproof=%d\ntouch_rot=%d\n",
                 c.theme_id, c.ui_alpha, c.show_touch_dot ? 1 : 0, c.streamproof ? 1 : 0, c.touch_rot_override);
    std::fprintf(f, "esp_enabled=%d\nesp_box=%d\nesp_box_style=%d\nesp_filled_box=%d\nesp_skeleton=%d\nskel_thick=%.2f\n",
                 c.esp_enabled ? 1 : 0, c.esp_box ? 1 : 0, c.esp_box_style, c.esp_filled_box ? 1 : 0,
                 c.esp_skeleton ? 1 : 0, c.skel_thick);
    std::fprintf(f, "esp_health=%d\nesp_name=%d\nesp_distance=%d\nesp_skill=%d\nesp_line=%d\nesp_line_target=%d\n",
                 c.esp_health ? 1 : 0, c.esp_name ? 1 : 0, c.esp_distance ? 1 : 0, c.esp_skill ? 1 : 0,
                 c.esp_line ? 1 : 0, c.esp_line_target);
    std::fprintf(f, "esp_count=%d\nesp_alert=%d\nesp_threat_warn=%d\nesp_hide_bots=%d\nthreat_dist_m=%.1f\nmax_dist=%.1f\n",
                 c.esp_count ? 1 : 0, c.esp_alert ? 1 : 0, c.esp_threat_warn ? 1 : 0, c.esp_hide_bots ? 1 : 0,
                 c.threat_dist_m, c.max_dist);
    std::fprintf(f, "crosshair_fov=%d\ncrosshair_type=%d\nfov_radius=%.1f\n",
                 c.crosshair_fov ? 1 : 0, c.crosshair_type, c.fov_radius);
    std::fprintf(f, "radar_enabled=%d\nradar_rotate=%d\nradar_range=%.1f\nradar_size=%.1f\n",
                 c.radar_enabled ? 1 : 0, c.radar_rotate ? 1 : 0, c.radar_range, c.radar_size);
    std::fclose(f);
    SetToast("CODM config saved");
}

static void LoadConfigFromFile(OverlayConfig& c) {
    std::ifstream f(kConfigPath);
    if (!f.is_open()) return;
    std::unordered_map<std::string, std::string> kv;
    std::string line;
    while (std::getline(f, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    auto itv = kv.find("cfg_ver");
    if (itv == kv.end() || std::atoi(itv->second.c_str()) != kConfigVersion) return;
    auto gi = [&](const char* k, int def) { auto i = kv.find(k); return i == kv.end() ? def : std::atoi(i->second.c_str()); };
    auto gf = [&](const char* k, float def) { auto i = kv.find(k); return i == kv.end() ? def : std::strtof(i->second.c_str(), nullptr); };
    c.theme_id = std::clamp(gi("theme_id", c.theme_id), 0, THEME_COUNT - 1);
    c.ui_alpha = std::clamp(gf("ui_alpha", c.ui_alpha), 0.45f, 1.0f);
    c.show_touch_dot = gi("show_touch_dot", 0) != 0;
    c.streamproof = gi("streamproof", 0) != 0;
    c.touch_rot_override = std::clamp(gi("touch_rot", -1), -1, 3);
    c.esp_enabled = gi("esp_enabled", 0) != 0;
    c.esp_box = gi("esp_box", 0) != 0;
    c.esp_box_style = std::clamp(gi("esp_box_style", 0), 0, 1);
    c.esp_filled_box = gi("esp_filled_box", 0) != 0;
    c.esp_skeleton = gi("esp_skeleton", 0) != 0;
    c.skel_thick = std::clamp(gf("skel_thick", 1.6f), 1.0f, 3.5f);
    c.esp_health = gi("esp_health", 0) != 0;
    c.esp_name = gi("esp_name", 0) != 0;
    c.esp_distance = gi("esp_distance", 0) != 0;
    c.esp_skill = gi("esp_skill", 0) != 0;
    c.esp_line = gi("esp_line", 0) != 0;
    c.esp_line_target = std::clamp(gi("esp_line_target", 0), 0, 2);
    c.esp_count = gi("esp_count", 0) != 0;
    c.esp_alert = gi("esp_alert", 0) != 0;
    c.esp_threat_warn = gi("esp_threat_warn", 0) != 0;
    c.esp_hide_bots = gi("esp_hide_bots", 0) != 0;
    c.threat_dist_m = std::clamp(gf("threat_dist_m", 30.0f), 10.0f, 80.0f);
    c.max_dist = std::clamp(gf("max_dist", 320.0f), 50.0f, 500.0f);
    c.crosshair_fov = gi("crosshair_fov", 0) != 0;
    c.crosshair_type = std::clamp(gi("crosshair_type", 0), 0, 2);
    c.fov_radius = std::clamp(gf("fov_radius", 140.0f), 40.0f, 350.0f);
    c.radar_enabled = gi("radar_enabled", 0) != 0;
    c.radar_rotate = gi("radar_rotate", 1) != 0;
    c.radar_range = std::clamp(gf("radar_range", 140.0f), 40.0f, 320.0f);
    c.radar_size = std::clamp(gf("radar_size", 185.0f), 120.0f, 280.0f);
}

static void ApplyStretchScreenState(bool enable, int preset) {
    if (!enable) {
        if (g_eng.stretch_applied.exchange(false)) {
            g_eng.stretch_active_preset.store(-1);
            std::system("wm size reset >/dev/null 2>&1");
            SetToast("Screen reset");
        }
        return;
    }
    if (g_eng.stretch_applied.load() && g_eng.stretch_active_preset.load() == preset) return;
    const char* cmd = "wm size 1220x1952 >/dev/null 2>&1";
    if (preset == 1) cmd = "wm size 1220x1626 >/dev/null 2>&1";
    else if (preset == 2) cmd = "wm size 1440x1920 >/dev/null 2>&1";
    std::system(cmd);
    g_eng.stretch_applied.store(true);
    g_eng.stretch_active_preset.store(preset);
    SetToast("Stretch applied");
}

static void ToggleRootScreenRecord() {
    pid_t cur = g_eng.record_pid.load();
    if (cur > 0) {
        kill(cur, SIGINT);
        int st = 0;
        waitpid(cur, &st, WNOHANG);
        g_eng.record_pid.store(-1);
        SetToast("Recording saved");
        return;
    }
    char out_path[128];
    std::snprintf(out_path, sizeof(out_path), "/sdcard/Movies/byte_codm_%ld.mp4", static_cast<long>(std::time(nullptr)));
    pid_t pid = fork();
    if (pid == 0) {
        execlp("screenrecord", "screenrecord", "--time-limit", "180", out_path, static_cast<char*>(nullptr));
        _exit(127);
    } else if (pid > 0) {
        g_eng.record_pid.store(pid);
        SetToast("Recording started");
    }
}

// =========================================================================
// Touchscreen Evdev Reader Thread
// =========================================================================
static int OpenTouchscreenDevice(int& out_min_x, int& out_max_x, int& out_min_y, int& out_max_y, std::string& out_name) {
    int best_fd = -1;
    int best_score = -1;
    DIR* dir = opendir("/dev/input");
    if (!dir) return -1;
    struct dirent* de = nullptr;
    while ((de = readdir(dir)) != nullptr) {
        if (std::strncmp(de->d_name, "event", 5) != 0) continue;
        char path[300];
        std::snprintf(path, sizeof(path), "/dev/input/%s", de->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long ev_bits[(EV_MAX + 31) / 32]{};
        unsigned long abs_bits[(ABS_MAX + 31) / 32]{};
        if (ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) < 0 ||
            ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) < 0) {
            close(fd); continue;
        }
        auto has_bit = [](const unsigned long* bits, int b) {
            return (bits[b / (8 * sizeof(unsigned long))] & (1UL << (b % (8 * sizeof(unsigned long))))) != 0UL;
        };
        if (!has_bit(abs_bits, ABS_MT_POSITION_X) || !has_bit(abs_bits, ABS_MT_POSITION_Y)) {
            close(fd); continue;
        }
        struct input_absinfo ax{}, ay{};
        if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) < 0 ||
            ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) < 0 ||
            ax.maximum <= ax.minimum || ay.maximum <= ay.minimum) {
            close(fd); continue;
        }
        char name[128]{};
        ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
        int score = 10;
        std::string nm = name;
        for (char& ch : nm) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (nm.find("touch") != std::string::npos || nm.find("fts") != std::string::npos || nm.find("goodix") != std::string::npos) score += 20;
        if (has_bit(abs_bits, ABS_MT_TRACKING_ID)) score += 10;
        if (score > best_score) {
            if (best_fd >= 0) close(best_fd);
            best_fd = fd; best_score = score;
            out_min_x = ax.minimum; out_max_x = ax.maximum;
            out_min_y = ay.minimum; out_max_y = ay.maximum;
            out_name = name[0] ? name : de->d_name;
        } else {
            close(fd);
        }
    }
    closedir(dir);
    return best_fd;
}

static void TouchThreadMain() {
    prctl(PR_SET_NAME, "InputReader", 0, 0, 0);
    int min_x = 0, max_x = 1220, min_y = 0, max_y = 2712;
    std::string dev_name = "not found";
    int fd = OpenTouchscreenDevice(min_x, max_x, min_y, max_y, dev_name);
    { std::lock_guard<std::mutex> lk(g_eng.touch_mtx); g_eng.touch_dev_name = dev_name; }
    if (fd < 0) return;

    struct MtSlot {
        bool down = false;
        int x = 0;
        int y = 0;
        bool has_pos = false;
    };
    static constexpr int kMaxSlots = 10;
    MtSlot slots[kMaxSlots]{};
    int cur_slot = 0;
    int active_slot = -1;
    bool active_dirty = false;
    bool pending_lift = false;
    int lift_x = 0, lift_y = 0;

    auto map_and_push = [&](int rx, int ry, bool down) {
        const float nx = std::clamp(static_cast<float>(rx - min_x) / static_cast<float>(std::max(1, max_x - min_x)), 0.0f, 1.0f);
        const float ny = std::clamp(static_cast<float>(ry - min_y) / static_cast<float>(std::max(1, max_y - min_y)), 0.0f, 1.0f);
        const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
        const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
        int rot = g_eng.display_rot.load(std::memory_order_relaxed);
        const int rot_ov = g_eng.touch_rot_override.load(std::memory_order_relaxed);
        if (rot_ov >= 0 && rot_ov <= 3) rot = rot_ov;
        float sx = nx * sw, sy = ny * sh;
        if (rot == 1) { sx = ny * sw; sy = (1.0f - nx) * sh; }
        else if (rot == 2) { sx = (1.0f - nx) * sw; sy = (1.0f - ny) * sh; }
        else if (rot == 3) { sx = (1.0f - ny) * sw; sy = nx * sh; }
        {
            std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
            // Coalesce consecutive move events while preserving every down/up state transition!
            if (down && !g_eng.touch_queue.empty() && g_eng.touch_queue.back().down &&
                g_eng.touch_queue.size() >= 2 && g_eng.touch_queue[g_eng.touch_queue.size() - 2].down) {
                g_eng.touch_queue.back().x = sx;
                g_eng.touch_queue.back().y = sy;
            } else if (g_eng.touch_queue.size() < 96) {
                g_eng.touch_queue.push_back(TouchEvent{ sx, sy, down });
            }
            g_eng.touch_active = down;
            g_eng.last_touch_x = sx;
            g_eng.last_touch_y = sy;
        }
        g_eng.touch_dirty.store(true, std::memory_order_release);
    };

    while (g_eng.running.load(std::memory_order_relaxed)) {
        struct pollfd pfd{ fd, POLLIN, 0 };
        if (poll(&pfd, 1, 50) <= 0) continue;
        struct input_event evs[64];
        ssize_t n = read(fd, evs, sizeof(evs));
        if (n <= 0) continue;
        const size_t cnt = static_cast<size_t>(n) / sizeof(struct input_event);
        for (size_t i = 0; i < cnt; ++i) {
            const auto& e = evs[i];
            if (e.type == EV_ABS) {
                if (e.code == ABS_MT_SLOT) {
                    cur_slot = std::clamp(static_cast<int>(e.value), 0, kMaxSlots - 1);
                } else if (e.code == ABS_MT_TRACKING_ID) {
                    if (e.value >= 0) {
                        const bool was_down = slots[cur_slot].down;
                        slots[cur_slot].down = true;
                        // Switch focus to newly pressed finger so tapping pill/menu works even while holding joystick!
                        if (!was_down || active_slot < 0) {
                            active_slot = cur_slot;
                            active_dirty = true;
                        }
                    } else {
                        slots[cur_slot].down = false;
                        if (cur_slot == active_slot) {
                            pending_lift = true;
                            lift_x = slots[cur_slot].x;
                            lift_y = slots[cur_slot].y;
                            active_slot = -1;
                        }
                    }
                } else if (e.code == ABS_MT_POSITION_X) {
                    slots[cur_slot].x = e.value;
                    slots[cur_slot].has_pos = true;
                    if (cur_slot == active_slot) active_dirty = true;
                } else if (e.code == ABS_MT_POSITION_Y) {
                    slots[cur_slot].y = e.value;
                    slots[cur_slot].has_pos = true;
                    if (cur_slot == active_slot) active_dirty = true;
                }
            } else if (e.type == EV_KEY && e.code == BTN_TOUCH) {
                if (e.value == 0) {
                    if (active_slot >= 0) {
                        pending_lift = true;
                        lift_x = slots[active_slot].x;
                        lift_y = slots[active_slot].y;
                        active_slot = -1;
                    }
                    for (int s = 0; s < kMaxSlots; ++s) slots[s].down = false;
                }
            } else if (e.type == EV_SYN && e.code == SYN_REPORT) {
                if (pending_lift) {
                    pending_lift = false;
                    map_and_push(lift_x, lift_y, false);
                }
                if (active_dirty && active_slot >= 0 && slots[active_slot].down && slots[active_slot].has_pos) {
                    active_dirty = false;
                    map_and_push(slots[active_slot].x, slots[active_slot].y, true);
                }
            }
        }
    }
    close(fd);
}

// =========================================================================
// CODM Unity IL2CPP Engine Helpers (100% Read-Only)
// =========================================================================
static int32_t FindCodmPidAuto(const RuntimeCodmOffsets& o, std::string& out_pkg) {
    if (!o.target_pkg.empty()) {
        int32_t p = byte_mem::Client::FindPidByPackage(o.target_pkg.c_str());
        if (p > 0) { out_pkg = o.target_pkg; return p; }
    }
    static const char* kPkgs[] = {
        "com.garena.game.codm",
        "com.activision.callofduty.shooter",
        "com.vng.codmvn",
        "com.tencent.tmgp.cod"
    };
    for (const char* pkg : kPkgs) {
        int32_t p = byte_mem::Client::FindPidByPackage(pkg);
        if (p > 0) { out_pkg = pkg; return p; }
    }
    out_pkg.clear();
    return -1;
}

static bool SolveCameraWorldPosFromVP(const float m[16], byte_mem::Vec3& out_cam) {
    const double a00 = m[0], a01 = m[4], a02 = m[8],  b0 = -static_cast<double>(m[12]);
    const double a10 = m[1], a11 = m[5], a12 = m[9],  b1 = -static_cast<double>(m[13]);
    const double a20 = m[3], a21 = m[7], a22 = m[11], b2 = -static_cast<double>(m[15]);
    const double det =
        a00 * (a11 * a22 - a12 * a21) -
        a01 * (a10 * a22 - a12 * a20) +
        a02 * (a10 * a21 - a11 * a20);
    if (!std::isfinite(det) || std::fabs(det) < 1e-4) return false;

    const double det_x = b0 * (a11 * a22 - a12 * a21) - a01 * (b1 * a22 - a12 * b2) + a02 * (b1 * a21 - a11 * b2);
    const double det_y = a00 * (b1 * a22 - a12 * b2) - b0 * (a10 * a22 - a12 * a20) + a02 * (a10 * b2 - b1 * a20);
    const double det_z = a00 * (a11 * b2 - b1 * a21) - a01 * (a10 * b2 - b1 * a20) + b0 * (a10 * a21 - a11 * a20);

    byte_mem::Vec3 cam{
        static_cast<float>(det_x / det),
        static_cast<float>(det_y / det),
        static_cast<float>(det_z / det)
    };
    if (!IsPlausibleWorldCoord(cam)) return false;
    out_cam = cam;
    return true;
}

static bool WorldToScreenVP(const float m[16], const byte_mem::Vec3& p, float sw, float sh,
                            float& out_x, float& out_y, float* out_w = nullptr) {
    const float cx = p.x * m[0] + p.y * m[4] + p.z * m[8]  + m[12];
    const float cy = p.x * m[1] + p.y * m[5] + p.z * m[9]  + m[13];
    const float cw = p.x * m[3] + p.y * m[7] + p.z * m[11] + m[15];
    if (out_w) *out_w = cw;
    if (!std::isfinite(cw) || cw < 0.05f) return false;
    const float inv_w = 1.0f / cw;
    const float ndc_x = cx * inv_w;
    const float ndc_y = cy * inv_w;
    if (!std::isfinite(ndc_x) || !std::isfinite(ndc_y)) return false;
    out_x = (ndc_x + 1.0f) * 0.5f * sw;
    out_y = (1.0f - ndc_y) * 0.5f * sh;
    return true;
}

static bool ReadLockedTransform(const byte_mem::Client& cli, uint64_t managed_tr,
                                const RuntimeCodmOffsets& co, byte_mem::Vec3& out_pos) {
    managed_tr = byte_mem::Client::UntagUserPtr(managed_tr);
    if (!byte_mem::Client::IsLikelyUserPtr(managed_tr)) return false;
    uint64_t native_tr = 0;
    if (!cli.Read<uint64_t>(managed_tr + 0x10ULL, native_tr)) return false;
    native_tr = byte_mem::Client::UntagUserPtr(native_tr);
    if (!byte_mem::Client::IsLikelyUserPtr(native_tr)) return false;

    uint64_t tr_data = 0;
    int32_t index = -1;
    if (!cli.Read<uint64_t>(native_tr + co.tr_access_off, tr_data)) return false;
    if (!cli.Read<int32_t>(native_tr + co.tr_access_off + 8ULL, index)) return false;
    tr_data = byte_mem::Client::UntagUserPtr(tr_data);
    if (!byte_mem::Client::IsLikelyUserPtr(tr_data) || index < 0 || index > 65535) return false;

    uint64_t p_matrices = 0, p_indices = 0;
    if (!cli.Read<uint64_t>(tr_data + co.tr_matrices_off, p_matrices)) return false;
    if (!cli.Read<uint64_t>(tr_data + co.tr_indices_off, p_indices)) return false;
    p_matrices = byte_mem::Client::UntagUserPtr(p_matrices);
    p_indices  = byte_mem::Client::UntagUserPtr(p_indices);
    if (!byte_mem::Client::IsLikelyUserPtr(p_matrices) || !byte_mem::Client::IsLikelyUserPtr(p_indices)) return false;

    byte_mem::UnityMatrix34 cur_mat{};
    if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(index) * co.tr_matrix_stride, &cur_mat, sizeof(cur_mat))) return false;
    byte_mem::Vec3 result{ cur_mat.vec0.x, cur_mat.vec0.y, cur_mat.vec0.z };
    int32_t parent_idx = -1;
    if (!cli.Read<int32_t>(p_indices + static_cast<uint64_t>(index) * sizeof(int32_t), parent_idx)) return false;

    int hops = 0;
    while (parent_idx >= 0 && parent_idx < 65536 && hops < 64) {
        byte_mem::UnityMatrix34 pm{};
        if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(parent_idx) * co.tr_matrix_stride, &pm, sizeof(pm))) return false;
        const float sx = result.x * pm.vec2.x;
        const float sy = result.y * pm.vec2.y;
        const float sz = result.z * pm.vec2.z;
        const float qx = pm.vec1.x, qy = pm.vec1.y, qz = pm.vec1.z, qw = pm.vec1.w;
        const float tx = 2.0f * (qy * sz - qz * sy);
        const float ty = 2.0f * (qz * sx - qx * sz);
        const float tz = 2.0f * (qx * sy - qy * sx);
        result.x = pm.vec0.x + sx + qw * tx + (qy * tz - qz * ty);
        result.y = pm.vec0.y + sy + qw * ty + (qz * tx - qx * tz);
        result.z = pm.vec0.z + sz + qw * tz + (qx * ty - qy * tx);
        int32_t next_idx = -1;
        if (!cli.Read<int32_t>(p_indices + static_cast<uint64_t>(parent_idx) * sizeof(int32_t), next_idx)) return false;
        if (next_idx == parent_idx) break;
        parent_idx = next_idx;
        ++hops;
    }
    if (!IsPlausibleWorldCoord(result)) return false;
    out_pos = result;
    return true;
}

static bool ReadPawnFieldTransform(const byte_mem::Client& cli, uint64_t pawn,
                                   uint64_t field_off, const RuntimeCodmOffsets& co,
                                   byte_mem::Vec3& out_pos) {
    uint64_t tr = 0;
    if (!cli.Read<uint64_t>(pawn + field_off, tr)) return false;
    return ReadLockedTransform(cli, tr, co, out_pos);
}

static void DumpCodmLiveProbe(const WorldSnapshot& ws) {
    FILE* f = std::fopen(kProbeOutPath, "wb");
    if (!f) { SetToast("Probe dump failed"); return; }
    std::fprintf(f, "=== BYTE CODM Stage 3.2 Live Probe (INI=%d Ver=%s) ===\n",
                 ws.ini_loaded ? 1 : 0, ws.ini_ver.empty() ? "default" : ws.ini_ver.c_str());
    std::fprintf(f, "PID=%d Pkg=%s Unity=0x%llx MatchGame=0x%llx LocalPawn=0x%llx Cam=0x%llx HasVP=%d\n",
                 ws.codm_pid, ws.pkg_name.c_str(),
                 static_cast<unsigned long long>(ws.unity_base),
                 static_cast<unsigned long long>(ws.match_game),
                 static_cast<unsigned long long>(ws.local_pawn),
                 static_cast<unsigned long long>(ws.native_cam),
                 ws.has_vp ? 1 : 0);
    std::fprintf(f, "EnemyList: raw=%d drawn=%zu (drop: self=%d alive=%d dead=%d pos=%d dist=%d)\n",
                 ws.raw_list_cnt, ws.enemies.size(),
                 ws.drop_self, ws.drop_alive, ws.drop_dead, ws.drop_pos, ws.drop_dist);
    std::fprintf(f, "Enemies (%zu):\n", ws.enemies.size());
    for (const auto& e : ws.enemies) {
        std::fprintf(f, "  nick=%s bot=%d hp=%.0f/%.0f dist=%.1fm ult=%d wild=%d small=%d\n",
                     e.nick.c_str(), e.is_bot ? 1 : 0, e.hp, e.max_hp, e.dist,
                     e.ult_skill_id, e.wild_skill_id, e.small_skill_id);
    }
    std::fclose(f);
    SetToast("Dumped /data/local/tmp/byte_probe.txt");
}

// =========================================================================
// Kernel Memory Reader Thread (~100 Hz, True Zero-Background Idle when All OFF!)
// =========================================================================
static void ReaderThreadMain() {
    prctl(PR_SET_NAME, "Binder:2", 0, 0, 0);
    byte_mem::Client cli;
    if (!cli.Open(g_eng.dev_path) && !cli.Open(BYTE_DEV_PATH)) return;

    RuntimeCodmOffsets co = LoadCodmOffsetsIni(kCodmOffsetsIniPath);
    LoadSkillMapFromFile();
    g_eng.active_vp_off.store(co.native_cam_vp_off, std::memory_order_relaxed);
    if (co.ini_loaded) SetToast("Loaded codm_offsets.ini!");

    int32_t cached_pid = -1;
    std::string cached_pkg;
    uint64_t cached_unity = 0;
    int pid_tick = 0;
    bool was_idle = false;
    auto last_telem_tp = std::chrono::steady_clock::now();

    while (g_eng.running.load(std::memory_order_relaxed)) {
        const auto loop_start = std::chrono::steady_clock::now();
        OverlayConfig cfg{};
        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
        g_eng.touch_rot_override.store(cfg.touch_rot_override, std::memory_order_relaxed);

        if (g_eng.reload_ini_req.exchange(false, std::memory_order_acq_rel)) {
            co = LoadCodmOffsetsIni(kCodmOffsetsIniPath);
            g_eng.active_vp_off.store(co.native_cam_vp_off, std::memory_order_relaxed);
            LoadSkillMapFromFile();
            SetToast(co.ini_loaded ? "Reloaded codm_offsets.ini + skills!" : "Reloaded skills (using default offsets)");
        }

        const bool dump_req = g_eng.dump_probe_req.load(std::memory_order_relaxed);
        const bool want_read = cfg.esp_enabled || cfg.radar_enabled || cfg.esp_threat_warn || dump_req;
        const bool want_telem = cfg.menu_open && (cfg.active_page == 0);

        if (!want_read && !want_telem) {
            if (!was_idle) {
                was_idle = true;
                WorldSnapshot empty{};
                empty.codm_pid = cached_pid;
                empty.pkg_name = cached_pkg;
                empty.unity_base = cached_unity;
                empty.ini_loaded = co.ini_loaded;
                empty.ini_ver = co.game_ver;
                empty.status = "Idle (All OFF)";
                { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(empty); }
            }
            for (int sl = 0; sl < 10 && g_eng.running.load(std::memory_order_relaxed); ++sl) {
                if (g_eng.cfg_dirty.exchange(false, std::memory_order_acq_rel) ||
                    g_eng.dump_probe_req.load(std::memory_order_relaxed) ||
                    g_eng.reload_ini_req.load(std::memory_order_relaxed)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            continue;
        }
        was_idle = false;

        if (!want_read && want_telem) {
            if (std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_telem_tp).count() < 500) {
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
                continue;
            }
            last_telem_tp = loop_start;
        }

        if (cached_pid <= 0 || cached_unity == 0 || (++pid_tick % 120) == 0) {
            std::string found_pkg;
            int32_t pid = FindCodmPidAuto(co, found_pkg);
            if (pid != cached_pid) {
                cached_pid = pid;
                cached_pkg = found_pkg;
                cached_unity = 0;
            }
            if (cached_pid > 0) {
                cli.SetTargetPid(cached_pid);
                uint64_t base = 0, sz = 0;
                if (cli.GetModuleBase("libunity.so", base, sz) && base != 0) cached_unity = base;
            }
        }

        WorldSnapshot ws{};
        ws.codm_pid = cached_pid;
        ws.pkg_name = cached_pkg;
        ws.unity_base = cached_unity;
        ws.ini_loaded = co.ini_loaded;
        ws.ini_ver = co.game_ver;

        if (cached_pid <= 0 || cached_unity == 0) {
            ws.status = "Waiting for CODM...";
        } else {
            ws.status = "Attached (In Lobby)";
            cli.ReadChain<uint64_t>(cached_unity,
                { co.rva_match_game_slot, 0x0ULL, co.il2cpp_static_fields, co.match_game_static_off },
                ws.match_game);
            ws.match_game = byte_mem::Client::UntagUserPtr(ws.match_game);

            cli.ReadChain<uint64_t>(cached_unity,
                { co.rva_local_pawn_slot, 0x0ULL, co.il2cpp_static_fields, 0x0ULL },
                ws.local_ctrl);
            ws.local_ctrl = byte_mem::Client::UntagUserPtr(ws.local_ctrl);
            if (byte_mem::Client::IsLikelyUserPtr(ws.local_ctrl)) {
                cli.Read<uint64_t>(ws.local_ctrl + co.local_pawn_ctrl_field, ws.local_pawn);
                ws.local_pawn = byte_mem::Client::UntagUserPtr(ws.local_pawn);
            }

            // In Story/PVE modes, LocalCtrl+0x70 can hold PVEPlayerController whose +0x78 is the real StoryPlayerPawn!
            if (byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) {
                ws.has_local_pos = ReadPawnFieldTransform(cli, ws.local_pawn, co.pawn_mesh, co, ws.local_pos);
                if (!ws.has_local_pos) {
                    ws.has_local_pos = ReadPawnFieldTransform(cli, ws.local_pawn, co.pawn_head_bone, co, ws.local_pos);
                }
                if (!ws.has_local_pos) {
                    uint64_t unwrapped = 0;
                    if (cli.Read<uint64_t>(ws.local_pawn + 0x78ULL, unwrapped)) {
                        unwrapped = byte_mem::Client::UntagUserPtr(unwrapped);
                        if (byte_mem::Client::IsLikelyUserPtr(unwrapped)) {
                            byte_mem::Vec3 upos{};
                            if (ReadPawnFieldTransform(cli, unwrapped, co.pawn_mesh, co, upos) ||
                                ReadPawnFieldTransform(cli, unwrapped, co.pawn_head_bone, co, upos)) {
                                ws.local_pawn = unwrapped;
                                ws.local_pos = upos;
                                ws.has_local_pos = true;
                            }
                        }
                    }
                }
            }

            uint32_t local_player_id = 0;
            if (byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) {
                uint64_t lp_info = 0;
                if (cli.Read<uint64_t>(ws.local_pawn + co.pawn_player_info, lp_info)) {
                    lp_info = byte_mem::Client::UntagUserPtr(lp_info);
                    if (byte_mem::Client::IsLikelyUserPtr(lp_info)) {
                        cli.Read<uint32_t>(lp_info + co.info_player_id, local_player_id);
                    }
                }
            }

            uint64_t ncam = 0;
            if (cli.Read<uint64_t>(cached_unity + co.rva_native_main_cam, ncam)) {
                ws.native_cam = byte_mem::Client::UntagUserPtr(ncam);
                if (byte_mem::Client::IsLikelyUserPtr(ws.native_cam)) {
                    ws.has_vp = cli.ReadRaw(ws.native_cam + co.native_cam_vp_off, ws.vp, sizeof(ws.vp));
                    if (ws.has_vp) {
                        const float hlen = std::sqrt(ws.vp[3] * ws.vp[3] + ws.vp[11] * ws.vp[11]);
                        if (std::isfinite(hlen) && hlen > 0.05f) {
                            ws.cam_fwd_x = ws.vp[3] / hlen;
                            ws.cam_fwd_z = ws.vp[11] / hlen;
                        }
                        ws.has_cam_pos = SolveCameraWorldPosFromVP(ws.vp, ws.cam_pos);
                    }
                }
            }

            if (!ws.has_local_pos && ws.has_cam_pos) {
                ws.local_pos = ws.cam_pos;
                ws.has_local_pos = true;
            }

            if (byte_mem::Client::IsLikelyUserPtr(ws.match_game)) {
                ws.status = "In Match (Live)";
                uint64_t list_ptr = 0;
                if (cli.Read<uint64_t>(ws.match_game + co.base_enemy_pawns, list_ptr)) {
                    list_ptr = byte_mem::Client::UntagUserPtr(list_ptr);
                    if (byte_mem::Client::IsLikelyUserPtr(list_ptr)) {
                        uint64_t items = 0; int32_t count = 0;
                        cli.Read<uint64_t>(list_ptr + 0x10ULL, items);
                        cli.Read<int32_t>(list_ptr + 0x18ULL, count);
                        items = byte_mem::Client::UntagUserPtr(items);
                        ws.raw_list_cnt = count;
                        if (byte_mem::Client::IsLikelyUserPtr(items) && count > 0 && count <= 128) {
                            const int n = std::min(count, 64);
                            std::vector<uint64_t> pawns(static_cast<size_t>(n), 0ULL);
                            if (cli.ReadRaw(items + 0x20ULL, pawns.data(), static_cast<uint32_t>(n * 8))) {
                                ws.enemies.reserve(static_cast<size_t>(n));
                                for (int i = 0; i < n; ++i) {
                                    const uint64_t pawn = byte_mem::Client::UntagUserPtr(pawns[static_cast<size_t>(i)]);
                                    if (!byte_mem::Client::IsLikelyUserPtr(pawn)) continue;
                                    if (ws.local_pawn != 0 && pawn == ws.local_pawn) { ++ws.drop_self; continue; }

                                    uint8_t alive = 0, is_bot = 0, is_dead = 0;
                                    cli.Read<uint8_t>(pawn + co.pawn_is_alive, alive);
                                    if (alive == 0) { ++ws.drop_alive; continue; }

                                    uint64_t pinfo = 0;
                                    cli.Read<uint64_t>(pawn + co.pawn_player_info, pinfo);
                                    pinfo = byte_mem::Client::UntagUserPtr(pinfo);
                                    if (byte_mem::Client::IsLikelyUserPtr(pinfo)) {
                                        cli.Read<uint8_t>(pinfo + co.info_is_dead, is_dead);
                                        if (is_dead != 0) { ++ws.drop_dead; continue; }
                                        if (local_player_id != 0) {
                                            uint32_t pid_val = 0;
                                            if (cli.Read<uint32_t>(pinfo + co.info_player_id, pid_val) && pid_val == local_player_id) {
                                                ++ws.drop_self;
                                                continue;
                                            }
                                        }
                                    }

                                    cli.Read<uint8_t>(pawn + co.pawn_is_bot, is_bot);
                                    if (cfg.esp_hide_bots && is_bot != 0) continue;

                                    EnemySnap es{};
                                    es.pawn = pawn;
                                    es.is_bot = (is_bot != 0);

                                    bool head_ok = ReadPawnFieldTransform(cli, pawn, co.pawn_head_bone, co, es.head);
                                    bool root_ok = ReadPawnFieldTransform(cli, pawn, co.pawn_mesh, co, es.root);
                                    if (!head_ok) head_ok = ReadPawnFieldTransform(cli, pawn, co.pawn_neck_bone, co, es.head);
                                    if (!root_ok) root_ok = ReadPawnFieldTransform(cli, pawn, co.pawn_hips_bone, co, es.root);
                                    if (!head_ok && !root_ok) { ++ws.drop_pos; continue; }
                                    if (!head_ok) es.head = { es.root.x, es.root.y + 1.65f, es.root.z };
                                    if (!root_ok) es.root = { es.head.x, es.head.y - 1.65f, es.head.z };
                                    if (std::fabs(es.head.y - es.root.y) < 0.25f || std::fabs(es.head.y - es.root.y) > 2.6f) {
                                        es.root = { es.head.x, es.head.y - 1.55f, es.head.z };
                                    }

                                    if (ws.has_local_pos) {
                                        es.dist = Vec3Dist(ws.local_pos, es.root);
                                        if (es.dist > cfg.max_dist && !dump_req) { ++ws.drop_dist; continue; }
                                    }

                                    uint64_t ainfo = 0;
                                    if (cli.Read<uint64_t>(pawn + co.pawn_attackable_info, ainfo)) {
                                        ainfo = byte_mem::Client::UntagUserPtr(ainfo);
                                        if (byte_mem::Client::IsLikelyUserPtr(ainfo)) {
                                            cli.Read<float>(ainfo + co.attack_health, es.hp);
                                            cli.Read<float>(ainfo + co.attack_max_health, es.max_hp);
                                        }
                                    }
                                    if (!std::isfinite(es.max_hp) || es.max_hp < 1.0f || es.max_hp > 2000.0f) es.max_hp = 100.0f;
                                    if (!std::isfinite(es.hp) || es.hp < 0.0f) es.hp = es.max_hp;

                                    // NOTE: BaseGame::EnemyPawns already contains ONLY hostile pawns (do NOT filter team_id == 0!)
                                    if (byte_mem::Client::IsLikelyUserPtr(pinfo)) {
                                        cli.Read<int32_t>(pinfo + co.info_team_id, es.team_id);
                                        uint64_t nick_ptr = 0;
                                        if (cli.Read<uint64_t>(pinfo + co.info_nick_name, nick_ptr)) {
                                            cli.ReadIl2CppString(nick_ptr, es.nick, 24);
                                        }
                                        if (cfg.esp_skill || dump_req) {
                                            cli.Read<int32_t>(pinfo + co.info_ult_skill_id, es.ult_skill_id);
                                            cli.Read<int32_t>(pinfo + co.info_wildcard_skill_id, es.wild_skill_id);
                                            cli.Read<int32_t>(pinfo + co.info_small_skill_id, es.small_skill_id);
                                            es.skill_tag = LookupSkillName(es.ult_skill_id);
                                            if (es.skill_tag.empty()) es.skill_tag = LookupSkillName(es.wild_skill_id);
                                            if (es.skill_tag.empty()) es.skill_tag = LookupSkillName(es.small_skill_id);
                                            if (es.skill_tag.empty() && es.ult_skill_id > 100000) {
                                                char sb[24];
                                                std::snprintf(sb, sizeof(sb), "SK:%d", es.ult_skill_id / 100);
                                                es.skill_tag = sb;
                                            }
                                        }
                                    }
                                    if (es.nick.empty()) es.nick = es.is_bot ? "BOT" : "ENEMY";

                                    // Direct Pawn 3D Skeleton (Head -> Neck -> Spine -> Hips -> Ankles)
                                    if (cfg.esp_skeleton && es.dist <= 180.0f) {
                                        byte_mem::Vec3 neck{}, spine{}, hips{}, l_ank{}, r_ank{};
                                        const bool ok_neck  = ReadPawnFieldTransform(cli, pawn, co.pawn_neck_bone, co, neck) && Vec3Dist(neck, es.head) < 0.7f;
                                        const bool ok_spine = ReadPawnFieldTransform(cli, pawn, co.pawn_spine_bone, co, spine) && Vec3Dist(spine, es.head) < 1.2f;
                                        const bool ok_hips  = ReadPawnFieldTransform(cli, pawn, co.pawn_hips_bone, co, hips) && Vec3Dist(hips, es.head) < 1.5f;
                                        const bool ok_la    = ReadPawnFieldTransform(cli, pawn, co.pawn_left_ankle_bone, co, l_ank) && Vec3Dist(l_ank, es.root) < 1.2f;
                                        const bool ok_ra    = ReadPawnFieldTransform(cli, pawn, co.pawn_right_ankle_bone, co, r_ank) && Vec3Dist(r_ank, es.root) < 1.2f;

                                        auto add_seg = [&](const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
                                            if (es.skel_cnt < 12) es.skel[es.skel_cnt++] = BoneSeg3D{ a, b };
                                        };
                                        const byte_mem::Vec3 p_neck  = ok_neck  ? neck  : byte_mem::Vec3{ es.head.x, es.head.y - 0.22f, es.head.z };
                                        const byte_mem::Vec3 p_spine = ok_spine ? spine : byte_mem::Vec3{ (p_neck.x + es.root.x) * 0.5f, es.head.y - 0.58f, (p_neck.z + es.root.z) * 0.5f };
                                        const byte_mem::Vec3 p_hips  = ok_hips  ? hips  : byte_mem::Vec3{ es.root.x, es.root.y + 0.85f, es.root.z };
                                        add_seg(es.head, p_neck);
                                        add_seg(p_neck, p_spine);
                                        add_seg(p_spine, p_hips);
                                        if (ok_la) add_seg(p_hips, l_ank);
                                        if (ok_ra) add_seg(p_hips, r_ank);
                                        if (!ok_la && !ok_ra) add_seg(p_hips, es.root);
                                    }

                                    ws.enemies.push_back(std::move(es));
                                }
                            }
                        }
                    }
                }
            }
        }

        if (g_eng.dump_probe_req.exchange(false)) DumpCodmLiveProbe(ws);
        { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(ws); }

        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - loop_start).count();
        if (elapsed < 10) std::this_thread::sleep_for(std::chrono::milliseconds(10 - elapsed));
    }
}

// =========================================================================
// StudioUI Styling & Drawing Helpers (Matching AB v3.14 Light/Dark Glass)
// =========================================================================
static ImU32 WithAlphaU32(ImU32 c, float a_mult) {
    const uint32_t a = static_cast<uint32_t>(std::clamp(static_cast<float>((c >> 24) & 0xFFU) * a_mult, 0.0f, 255.0f));
    return (c & 0x00FFFFFFU) | (a << 24);
}

static ImU32 ThemeAccentCol(int theme_id) {
    switch (std::clamp(theme_id, 0, THEME_COUNT - 1)) {
        case THEME_FRIEREN_DAWN:    return IM_COL32(184, 148, 255, 255);
        case THEME_FRIEREN_SKY:     return IM_COL32(62, 158, 255, 255);
        case THEME_FRIEREN_NIGHT:   return IM_COL32(229, 9, 20, 255);
        case THEME_CHRONICLE_AMBER: return IM_COL32(242, 164, 56, 255);
        case THEME_WINTER_SNOW:     return IM_COL32(72, 204, 238, 255);
        case THEME_EMERALD_GLADE:   return IM_COL32(64, 214, 146, 255);
        case THEME_WHITE_SKY:       return IM_COL32(59, 130, 246, 255);
        case THEME_SAKURA:          return IM_COL32(244, 102, 164, 255);
        default:                    return IM_COL32(59, 130, 246, 255);
    }
}

static bool IsDarkTheme(int theme_id) { return theme_id != THEME_WHITE_SKY; }

static void DrawUiText(ImDrawList* dl, const ImVec2& pos, float sz, ImU32 col, const char* txt, bool bold = false) {
    ImFont* f = bold ? g_eng.title_font : g_eng.body_font;
    if (!f) f = ImGui::GetFont();
    dl->AddText(f, sz, pos, col, txt);
}

static void DrawOutlinedText(ImDrawList* dl, const ImVec2& pos, float sz, ImU32 col, const char* txt, bool bold = false) {
    const ImU32 sh = IM_COL32(0, 0, 0, 220);
    DrawUiText(dl, ImVec2(pos.x + 1.0f, pos.y + 1.0f), sz, sh, txt, bold);
    DrawUiText(dl, pos, sz, col, txt, bold);
}

static inline ImVec2 CalcTextSz(const char* txt, float sz, bool bold = false) {
    ImFont* f = bold ? g_eng.title_font : g_eng.body_font;
    if (!f) f = ImGui::GetFont();
    return f->CalcTextSizeA(sz, FLT_MAX, 0.0f, txt);
}

static inline void DrawStudioRect(ImDrawList* d, ImVec2 p0, ImVec2 p1, float r,
                                  ImU32 fill, ImU32 border, float border_th,
                                  bool dark, float ui_alpha, bool shadow = false) {
    if (shadow) {
        const ImU32 sh = WithAlphaU32(dark ? IM_COL32(0, 0, 0, 255) : IM_COL32(20, 24, 38, 255),
                                      (dark ? 0.36f : 0.16f) * ui_alpha);
        d->AddRectFilled(ImVec2(p0.x, p0.y + 3.0f), ImVec2(p1.x, p1.y + 5.0f), sh, r + 1.0f);
    }
    if ((fill >> 24) > 0) d->AddRectFilled(p0, p1, fill, r);
    if ((border >> 24) > 0 && border_th > 0.05f) d->AddRect(p0, p1, border, r, 0, border_th);
}

static inline bool IsScrollSafeTap(const ScrollState& st) {
    return !st.dragging && !st.suppress_clicks &&
           ImGui::IsItemHovered() && ImGui::IsMouseReleased(0);
}

static void UpdateSmoothTouchScroll(ScrollState& st, ImVec2 pane_pos, ImVec2 pane_size, float S, int active_page) {
    ImGuiIO& io = ImGui::GetIO();
    if (st.last_page != active_page) {
        st.last_page = active_page;
        st.active = st.dragging = st.suppress_clicks = st.slider_locked = false;
        st.velocity = 0.0f;
        ImGui::SetScrollY(0.0f);
    }
    st.suppress_clicks = false;
    const float maxScroll = ImGui::GetScrollMaxY();
    const bool inside = io.MousePos.x >= pane_pos.x && io.MousePos.x <= pane_pos.x + pane_size.x &&
                        io.MousePos.y >= pane_pos.y && io.MousePos.y <= pane_pos.y + pane_size.y;
    if (ImGui::IsMouseClicked(0)) {
        st.slider_locked = false;
        if (inside && maxScroll > 1.0f) {
            st.active = true; st.dragging = false;
            st.start_pos = st.last_pos = io.MousePos;
            st.velocity = 0.0f;
        } else {
            st.active = st.dragging = false;
        }
    }
    if (st.active) {
        if (st.slider_locked) {
            st.active = st.dragging = false;
            st.velocity = 0.0f;
        } else if (ImGui::IsMouseDown(0)) {
            const float dyT = std::fabs(io.MousePos.y - st.start_pos.y);
            const float dxT = std::fabs(io.MousePos.x - st.start_pos.x);
            if (!st.dragging && dyT > 12.0f * S && dyT >= dxT * 0.80f) st.dragging = true;
            if (st.dragging) {
                const float dy = st.last_pos.y - io.MousePos.y;
                if (std::fabs(dy) > 0.01f) {
                    ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + dy, 0.0f, maxScroll));
                    st.velocity = st.velocity * 0.35f + (dy / std::max(io.DeltaTime, 1.0f / 240.0f)) * 0.65f;
                }
            }
            st.last_pos = io.MousePos;
        } else {
            if (st.dragging) st.suppress_clicks = true;
            st.active = st.dragging = false;
        }
    } else if (!ImGui::IsMouseDown(0) && std::fabs(st.velocity) > 8.0f && maxScroll > 1.0f) {
        const float dt = std::clamp(io.DeltaTime, 1.0f / 240.0f, 0.05f);
        const float nextY = ImGui::GetScrollY() + st.velocity * dt;
        if (nextY <= 0.0f || nextY >= maxScroll) {
            ImGui::SetScrollY(std::clamp(nextY, 0.0f, maxScroll));
            st.velocity = 0.0f;
        } else {
            ImGui::SetScrollY(nextY);
            st.velocity *= std::exp(-7.5f * dt);
        }
    } else if (!ImGui::IsMouseDown(0)) {
        st.velocity = 0.0f;
        st.slider_locked = false;
    }
}

static bool DrawToggleRow(ImDrawList* dl, const char* id, const char* label, bool& val,
                          float w, float h, float S, ImU32 accent, ImU32 ink, ImU32 trackBg,
                          bool dark, float op, const ScrollState& sc) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);
    if (tap) { val = !val; g_eng.cfg_dirty.store(true, std::memory_order_release); }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDown(0) && !sc.dragging) {
        dl->AddRectFilled(p0, p1, WithAlphaU32(accent, 0.11f * op), 10.0f * S);
    }
    const float cy = p0.y + h * 0.5f;
    const float fsz = 14.2f * S;
    const ImVec2 tsz = CalcTextSz(label, fsz, true);
    DrawUiText(dl, ImVec2(p0.x + 6.0f * S, cy - tsz.y * 0.5f), fsz, ink, label, true);
    const float pw = 46.0f * S, ph = 26.0f * S;
    const ImVec2 sp0(p1.x - pw - 6.0f * S, cy - ph * 0.5f);
    const ImVec2 sp1(sp0.x + pw, sp0.y + ph);
    dl->AddRectFilled(sp0, sp1, val ? WithAlphaU32(accent, op) : trackBg, ph * 0.5f);
    const float r = ph * 0.39f;
    const float kx = val ? (sp1.x - ph * 0.5f) : (sp0.x + ph * 0.5f);
    dl->AddCircleFilled(ImVec2(kx, cy + 1.0f), r, IM_COL32(0, 0, 0, 42), 18);
    dl->AddCircleFilled(ImVec2(kx, cy), r, IM_COL32(255, 255, 255, 255), 18);
    const ImU32 divC = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 34, 58, 255), (dark ? 0.08f : 0.07f) * op);
    dl->AddLine(ImVec2(p0.x + 4.0f * S, p1.y), ImVec2(p1.x - 4.0f * S, p1.y), divC, 1.0f);
    return tap;
}

static void DrawSliderRow(ImDrawList* dl, const char* id, const char* label, float& val, float vmin, float vmax,
                          const char* fmt, float w, float S, ImU32 accent, ImU32 ink, ImU32 muted,
                          ImU32 trackBg, float op, ScrollState& sc) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float h = 48.0f * S;
    ImGui::InvisibleButton(id, ImVec2(w, h));
    if (ImGui::IsItemActive() && !sc.dragging) {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const float dx = std::fabs(mp.x - sc.start_pos.x);
        const float dy = std::fabs(mp.y - sc.start_pos.y);
        if (dx > 5.0f * S && dx >= dy) sc.slider_locked = true;
        if (sc.slider_locked || (dx < 6.0f * S && dy < 10.0f * S)) {
            const float tL = p0.x + 8.0f * S, tR = p0.x + w - 8.0f * S;
            const float t = std::clamp((mp.x - tL) / std::max(1.0f, tR - tL), 0.0f, 1.0f);
            val = vmin + t * (vmax - vmin);
            g_eng.cfg_dirty.store(true, std::memory_order_release);
        }
    }
    DrawUiText(dl, ImVec2(p0.x + 6.0f * S, p0.y + 4.0f * S), 13.0f * S, ink, label, true);
    char vb[32]; std::snprintf(vb, sizeof(vb), fmt, val);
    const ImVec2 vsz = CalcTextSz(vb, 12.8f * S, true);
    DrawUiText(dl, ImVec2(p0.x + w - vsz.x - 6.0f * S, p0.y + 4.0f * S), 12.8f * S, WithAlphaU32(accent, op), vb, true);
    const float ty = p0.y + 32.0f * S;
    const float tL = p0.x + 8.0f * S, tR = p0.x + w - 8.0f * S;
    const float t = std::clamp((val - vmin) / std::max(0.001f, vmax - vmin), 0.0f, 1.0f);
    dl->AddRectFilled(ImVec2(tL, ty - 3.5f * S), ImVec2(tR, ty + 3.5f * S), trackBg, 3.5f * S);
    dl->AddRectFilled(ImVec2(tL, ty - 3.5f * S), ImVec2(tL + (tR - tL) * t, ty + 3.5f * S), WithAlphaU32(accent, op), 3.5f * S);
    dl->AddCircleFilled(ImVec2(tL + (tR - tL) * t, ty), 8.5f * S, WithAlphaU32(accent, op), 18);
    dl->AddCircleFilled(ImVec2(tL + (tR - tL) * t, ty), 4.0f * S, IM_COL32(255, 255, 255, 255), 14);
    (void)muted;
}

static bool DrawPillBtn(ImDrawList* dl, const char* id, const char* label, float w, float h, float S,
                        ImU32 bg, ImU32 fg, ImU32 border, const ScrollState* sc = nullptr) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = sc ? IsScrollSafeTap(*sc) : (ImGui::IsItemHovered() && ImGui::IsMouseReleased(0));
    const bool pressed = ImGui::IsItemHovered() && ImGui::IsMouseDown(0) && (!sc || !sc->dragging);
    dl->AddRectFilled(p0, p1, pressed ? WithAlphaU32(bg, 0.80f) : bg, h * 0.34f);
    if (border) dl->AddRect(p0, p1, border, h * 0.34f, 0, 1.1f);
    const ImVec2 tsz = CalcTextSz(label, 13.2f * S, true);
    DrawUiText(dl, ImVec2(p0.x + (w - tsz.x) * 0.5f, p0.y + (h - tsz.y) * 0.5f), 13.2f * S, fg, label, true);
    return tap;
}

// =========================================================================
// Tactical ESP & 2D Mini-Radar Rendering (100% Read-Only)
// =========================================================================
static void DrawEspAndRadar(const WorldSnapshot& ws, const float live_vp[16], bool has_live_vp,
                            const OverlayConfig& cfg, float sw, float sh, float S) {
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const ImU32 accent = ThemeAccentCol(cfg.theme_id);

    if (cfg.crosshair_fov) {
        const ImVec2 c(sw * 0.5f, sh * 0.5f);
        if (cfg.crosshair_type == 0) {
            bg->AddCircle(c, cfg.fov_radius * S, WithAlphaU32(accent, 0.85f), 64, 1.5f);
        } else if (cfg.crosshair_type == 1) {
            const float arm = 10.0f * S;
            bg->AddLine(ImVec2(c.x - arm, c.y), ImVec2(c.x + arm, c.y), accent, 1.8f);
            bg->AddLine(ImVec2(c.x, c.y - arm), ImVec2(c.x, c.y + arm), accent, 1.8f);
        } else {
            const float arm = 8.0f * S;
            bg->AddLine(ImVec2(c.x - arm, c.y - arm), ImVec2(c.x + arm, c.y + arm), accent, 1.8f);
            bg->AddLine(ImVec2(c.x + arm, c.y - arm), ImVec2(c.x - arm, c.y + arm), accent, 1.8f);
        }
    }

    int real_players = 0, bot_cnt = 0;
    float closest_m = 9999.0f;

    if (cfg.esp_enabled && has_live_vp) {
        for (const auto& e : ws.enemies) {
            if (e.is_bot) ++bot_cnt; else ++real_players;
            if (e.dist > 0.1f && e.dist < closest_m) closest_m = e.dist;

            float hx = 0, hy = 0, rx = 0, ry = 0, hw = -1.0f;
            const bool h_vis = WorldToScreenVP(live_vp, e.head, sw, sh, hx, hy, &hw);
            const bool r_vis = WorldToScreenVP(live_vp, e.root, sw, sh, rx, ry);

            const ImU32 col = e.is_bot ? IM_COL32(88, 214, 255, 255) : IM_COL32(255, 76, 86, 255);

            if (!h_vis || !r_vis || hx < 0 || hx > sw || hy < 0 || hy > sh) {
                if (cfg.esp_alert && ws.has_local_pos) {
                    const float dx = e.root.x - ws.local_pos.x;
                    const float dz = e.root.z - ws.local_pos.z;
                    const float fwd = dx * ws.cam_fwd_x + dz * ws.cam_fwd_z;
                    const float right = dx * (-ws.cam_fwd_z) + dz * ws.cam_fwd_x;
                    const float ang = std::atan2(right, fwd);
                    const float rad = std::min(sw, sh) * 0.34f;
                    const float ax = sw * 0.5f + std::sin(ang) * rad;
                    const float ay = sh * 0.5f - std::cos(ang) * rad;
                    const float sz = 9.0f * S;
                    const ImVec2 tip(ax + std::sin(ang) * sz, ay - std::cos(ang) * sz);
                    const ImVec2 p1(ax + std::sin(ang + 2.4f) * sz, ay - std::cos(ang + 2.4f) * sz);
                    const ImVec2 p2(ax + std::sin(ang - 2.4f) * sz, ay - std::cos(ang - 2.4f) * sz);
                    bg->AddTriangleFilled(tip, p1, p2, WithAlphaU32(col, 0.85f));
                }
                continue;
            }

            const float box_h = std::clamp(std::fabs(ry - hy) * 1.16f, 14.0f * S, sh * 0.72f);
            const float box_w = box_h * 0.52f;
            const float x0 = (hx + rx) * 0.5f - box_w * 0.5f;
            const float y0 = std::min(hy, ry) - box_h * 0.08f;
            const float x1 = x0 + box_w;
            const float y1 = y0 + box_h;

            if (cfg.esp_filled_box) {
                bg->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), WithAlphaU32(col, 0.14f), 2.0f);
            }
            if (cfg.esp_box) {
                if (cfg.esp_box_style == 1) {
                    bg->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), col, 0.0f, 0, 1.6f * S);
                } else {
                    const float cl = box_w * 0.28f;
                    const float th = 1.8f * S;
                    bg->AddLine(ImVec2(x0, y0), ImVec2(x0 + cl, y0), col, th);
                    bg->AddLine(ImVec2(x0, y0), ImVec2(x0, y0 + cl), col, th);
                    bg->AddLine(ImVec2(x1, y0), ImVec2(x1 - cl, y0), col, th);
                    bg->AddLine(ImVec2(x1, y0), ImVec2(x1, y0 + cl), col, th);
                    bg->AddLine(ImVec2(x0, y1), ImVec2(x0 + cl, y1), col, th);
                    bg->AddLine(ImVec2(x0, y1), ImVec2(x0, y1 - cl), col, th);
                    bg->AddLine(ImVec2(x1, y1), ImVec2(x1 - cl, y1), col, th);
                    bg->AddLine(ImVec2(x1, y1), ImVec2(x1, y1 - cl), col, th);
                }
            }

            if (cfg.esp_skeleton && e.skel_cnt > 0) {
                const ImU32 scol = e.is_bot ? IM_COL32(140, 235, 255, 230) : IM_COL32(255, 235, 110, 235);
                for (int si = 0; si < e.skel_cnt; ++si) {
                    float ax = 0, ay = 0, bx = 0, by = 0;
                    if (WorldToScreenVP(live_vp, e.skel[si].a, sw, sh, ax, ay) &&
                        WorldToScreenVP(live_vp, e.skel[si].b, sw, sh, bx, by)) {
                        bg->AddLine(ImVec2(ax, ay), ImVec2(bx, by), scol, cfg.skel_thick * S);
                    }
                }
            }

            if (cfg.esp_health) {
                const float frac = std::clamp(e.hp / std::max(1.0f, e.max_hp), 0.0f, 1.0f);
                const float bw = 3.5f * S;
                const float bx0 = x0 - bw - 3.0f * S;
                bg->AddRectFilled(ImVec2(bx0, y0), ImVec2(bx0 + bw, y1), IM_COL32(15, 18, 24, 210));
                const ImU32 hc = (frac > 0.55f) ? IM_COL32(68, 224, 128, 255)
                               : (frac > 0.25f) ? IM_COL32(250, 200, 62, 255)
                                                : IM_COL32(242, 68, 76, 255);
                bg->AddRectFilled(ImVec2(bx0, y1 - box_h * frac), ImVec2(bx0 + bw, y1), hc);
            }

            if (cfg.esp_line) {
                const float sy = (cfg.esp_line_target == 0) ? 0.0f : (cfg.esp_line_target == 1 ? sh * 0.5f : sh);
                bg->AddLine(ImVec2(sw * 0.5f, sy), ImVec2((x0 + x1) * 0.5f, y0), WithAlphaU32(col, 0.72f), 1.2f * S);
            }

            if (cfg.esp_name || cfg.esp_distance || (cfg.esp_skill && !e.skill_tag.empty())) {
                std::string tag;
                if (cfg.esp_name) tag += e.is_bot ? "[BOT] " + e.nick : e.nick;
                if (cfg.esp_distance) {
                    char db[24]; std::snprintf(db, sizeof(db), "%s%.0fm", tag.empty() ? "" : " · ", e.dist);
                    tag += db;
                }
                if (cfg.esp_skill && !e.skill_tag.empty()) {
                    tag += tag.empty() ? e.skill_tag : (" [" + e.skill_tag + "]");
                }
                ImFont* f = g_eng.body_font ? g_eng.body_font : ImGui::GetFont();
                const float fsz = 12.2f * S;
                const ImVec2 tsz = f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, tag.c_str());
                DrawOutlinedText(bg, ImVec2((x0 + x1 - tsz.x) * 0.5f, y0 - tsz.y - 3.0f * S), fsz, IM_COL32(255, 255, 255, 255), tag.c_str(), false);
            }
        }

        if (cfg.esp_count) {
            char cb[64];
            std::snprintf(cb, sizeof(cb), "PLAYERS %d  |  BOTS %d", real_players, bot_cnt);
            ImFont* f = g_eng.title_font ? g_eng.title_font : ImGui::GetFont();
            const float fsz = 14.0f * S;
            const ImVec2 tsz = f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, cb);
            const float px = (sw - tsz.x) * 0.5f, py = 46.0f * S;
            bg->AddRectFilled(ImVec2(px - 14.0f * S, py - 5.0f * S), ImVec2(px + tsz.x + 14.0f * S, py + tsz.y + 5.0f * S),
                              IM_COL32(14, 18, 28, 195), 14.0f * S);
            DrawUiText(bg, ImVec2(px, py), fsz, IM_COL32(248, 250, 255, 255), cb, true);
        }

        if (cfg.esp_threat_warn && closest_m <= cfg.threat_dist_m) {
            char tb[48];
            std::snprintf(tb, sizeof(tb), "THREAT NEARBY: %.0fm", closest_m);
            ImFont* f = g_eng.title_font ? g_eng.title_font : ImGui::GetFont();
            const ImVec2 tsz = f->CalcTextSizeA(14.0f * S, FLT_MAX, 0.0f, tb);
            DrawOutlinedText(bg, ImVec2((sw - tsz.x) * 0.5f, 78.0f * S), 14.0f * S, IM_COL32(255, 86, 92, 255), tb, true);
        }
    }

    if (cfg.radar_enabled && ws.has_local_pos) {
        const float rsz = cfg.radar_size * S;
        if (g_eng.radar_x < 0.0f) { g_eng.radar_x = sw - rsz - 24.0f * S; g_eng.radar_y = 90.0f * S; }
        g_eng.radar_x = std::clamp(g_eng.radar_x, 8.0f * S, std::max(8.0f * S, sw - rsz - 8.0f * S));
        g_eng.radar_y = std::clamp(g_eng.radar_y, 8.0f * S, std::max(8.0f * S, sh - rsz - 8.0f * S));
        const ImVec2 ctr(g_eng.radar_x + rsz * 0.5f, g_eng.radar_y + rsz * 0.5f);
        const float rad = rsz * 0.5f;

        bg->AddCircleFilled(ctr, rad, IM_COL32(12, 16, 24, 195), 48);
        bg->AddCircle(ctr, rad, WithAlphaU32(accent, 0.85f), 48, 1.8f * S);
        bg->AddCircle(ctr, rad * 0.5f, IM_COL32(255, 255, 255, 40), 36, 1.0f);
        bg->AddLine(ImVec2(ctr.x - rad, ctr.y), ImVec2(ctr.x + rad, ctr.y), IM_COL32(255, 255, 255, 32), 1.0f);
        bg->AddLine(ImVec2(ctr.x, ctr.y - rad), ImVec2(ctr.x, ctr.y + rad), IM_COL32(255, 255, 255, 32), 1.0f);
        bg->AddCircleFilled(ctr, 3.8f * S, IM_COL32(72, 232, 148, 255), 14);

        for (const auto& e : ws.enemies) {
            const float dx = e.root.x - ws.local_pos.x;
            const float dz = e.root.z - ws.local_pos.z;
            float rx = dx, ry = -dz;
            if (cfg.radar_rotate) {
                const float fwd = dx * ws.cam_fwd_x + dz * ws.cam_fwd_z;
                const float right = dx * (-ws.cam_fwd_z) + dz * ws.cam_fwd_x;
                rx = right;
                ry = -fwd;
            }
            const float scale = (rad - 8.0f * S) / std::max(20.0f, cfg.radar_range);
            float px = rx * scale, py = ry * scale;
            const float len = std::sqrt(px * px + py * py);
            if (len > rad - 6.0f * S) { px *= (rad - 6.0f * S) / len; py *= (rad - 6.0f * S) / len; }
            const ImU32 dc = e.is_bot ? IM_COL32(88, 214, 255, 255) : IM_COL32(255, 76, 86, 255);
            bg->AddCircleFilled(ImVec2(ctr.x + px, ctr.y + py), 4.0f * S, dc, 14);
        }
    }
}

// =========================================================================
// Dynamic Island Pill + StudioUI Menu
// =========================================================================
static void DrawDynamicIslandAndMenu(OverlayConfig& cfg, const WorldSnapshot& ws, float sw, float sh, float S) {
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const bool dark = IsDarkTheme(cfg.theme_id);
    const ImU32 accent = ThemeAccentCol(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);

    // 0. Draggable 2D Radar touch zone (when radar is ON)
    if (cfg.radar_enabled && ws.has_local_pos && g_eng.radar_x >= 0.0f) {
        const float rsz = cfg.radar_size * S;
        ImGui::SetNextWindowPos(ImVec2(g_eng.radar_x, g_eng.radar_y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(rsz, rsz), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::Begin("##codm_radar_drag", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::InvisibleButton("##codm_radar_hit", ImVec2(rsz, rsz));
            if (ImGui::IsItemActivated()) {
                g_eng.dragging_radar = true;
                g_eng.radar_off_x = ImGui::GetIO().MousePos.x - g_eng.radar_x;
                g_eng.radar_off_y = ImGui::GetIO().MousePos.y - g_eng.radar_y;
            }
            if (g_eng.dragging_radar) {
                if (ImGui::IsMouseDown(0)) {
                    g_eng.radar_x = ImGui::GetIO().MousePos.x - g_eng.radar_off_x;
                    g_eng.radar_y = ImGui::GetIO().MousePos.y - g_eng.radar_off_y;
                } else {
                    g_eng.dragging_radar = false;
                }
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    // 1. Big, Easy-to-Tap, Draggable Dynamic Island Pill (246x46 + 12px invisible touch halo!)
    {
        const float pillW = 246.0f * S, pillH = 46.0f * S, halo = 12.0f * S;
        const ImVec2 winSz(pillW + halo * 2.0f, pillH + halo * 2.0f);
        const float baseX = (sw - winSz.x) * 0.5f;
        const float baseY = 14.0f * S;
        const ImVec2 winPos(std::clamp(baseX + g_eng.pill_off_x, 2.0f, std::max(2.0f, sw - winSz.x - 2.0f)),
                            std::clamp(baseY + g_eng.pill_off_y, 2.0f, std::max(2.0f, sh - winSz.y - 2.0f)));

        ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(winSz, ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::Begin("##codm_island", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            // Full window (pill + 12px touch halo) is tappable for effortless thumb hits!
            ImGui::SetCursorScreenPos(winPos);
            ImGui::InvisibleButton("##codm_pill_btn", winSz);
            if (ImGui::IsItemActivated()) g_eng.dragging_pill = false;
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 12.0f * S)) {
                g_eng.dragging_pill = true;
                g_eng.pill_off_x += ImGui::GetIO().MouseDelta.x;
                g_eng.pill_off_y += ImGui::GetIO().MouseDelta.y;
            }
            if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) && !g_eng.dragging_pill) {
                cfg.menu_open = !cfg.menu_open;
                g_eng.cfg_dirty.store(true, std::memory_order_release);
            }

            const ImVec2 p(winPos.x + halo, winPos.y + halo);
            const ImVec2 q(p.x + pillW, p.y + pillH);
            const ImU32 fill = WithAlphaU32(IM_COL32(16, 18, 26, 255), 0.95f * op);
            const ImU32 brd  = WithAlphaU32(cfg.menu_open ? accent : IM_COL32(255, 255, 255, 255),
                                            (cfg.menu_open ? 0.80f : 0.18f) * op);
            const ImU32 inkP = WithAlphaU32(IM_COL32(246, 248, 254, 255), 0.98f * op);
            ImDrawList* d = ImGui::GetWindowDrawList();
            DrawStudioRect(d, p, q, pillH * 0.5f, fill, brd, 1.35f, true, op, true);

            const char* lbl = cfg.menu_open ? "Tap to Close Menu" : "Tap to Open Menu";
            const float lpx = 15.0f * S;
            const ImVec2 tsz = CalcTextSz(lbl, lpx, true);
            const float dotR = 4.6f * S;
            const float totalW = dotR * 2.0f + 10.0f * S + tsz.x;
            const float sx = p.x + (pillW - totalW) * 0.5f;
            const float cy = p.y + pillH * 0.5f;
            const ImU32 dotCol = (g_eng.record_pid.load() > 0)
                ? WithAlphaU32(IM_COL32(255, 68, 84, 255), op)
                : (ws.codm_pid > 0 ? WithAlphaU32(IM_COL32(74, 222, 128, 255), op)
                                   : WithAlphaU32(IM_COL32(246, 178, 56, 255), op));
            d->AddCircleFilled(ImVec2(sx + dotR, cy), dotR, dotCol, 16);
            DrawUiText(d, ImVec2(sx + dotR * 2.0f + 10.0f * S, cy - tsz.y * 0.5f), lpx, inkP, lbl, true);
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    // 2. Toast banner
    {
        std::string tm;
        {
            std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
            if (!g_eng.toast_msg.empty() && std::chrono::steady_clock::now() < g_eng.toast_until) tm = g_eng.toast_msg;
        }
        if (!tm.empty()) {
            ImFont* f = g_eng.body_font ? g_eng.body_font : ImGui::GetFont();
            const ImVec2 tsz = f->CalcTextSizeA(13.0f * S, FLT_MAX, 0.0f, tm.c_str());
            const float tx = (sw - tsz.x) * 0.5f, ty = sh - 68.0f * S;
            fg->AddRectFilled(ImVec2(tx - 16.0f * S, ty - 7.0f * S), ImVec2(tx + tsz.x + 16.0f * S, ty + tsz.y + 7.0f * S),
                              IM_COL32(16, 20, 30, 230), 14.0f * S);
            DrawUiText(fg, ImVec2(tx, ty), 13.0f * S, IM_COL32(250, 252, 255, 255), tm.c_str(), false);
        }
    }

    if (!cfg.menu_open) return;

    const float mw = std::min(sw - 22.0f * S, 660.0f * S);
    const float mh = std::min(sh - 96.0f * S, 456.0f * S);
    if (g_eng.menu_x < 0.0f) { g_eng.menu_x = (sw - mw) * 0.5f; g_eng.menu_y = std::max(72.0f * S, (sh - mh) * 0.5f); }
    g_eng.menu_x = std::clamp(g_eng.menu_x, 8.0f * S, std::max(8.0f * S, sw - mw - 8.0f * S));
    g_eng.menu_y = std::clamp(g_eng.menu_y, 68.0f * S, std::max(68.0f * S, sh - mh - 8.0f * S));

    const ImVec2 pos(g_eng.menu_x, g_eng.menu_y);
    const ImU32 cardBg  = WithAlphaU32(dark ? IM_COL32(18, 22, 32, 246) : IM_COL32(248, 250, 255, 246), op);
    const ImU32 panelBg = WithAlphaU32(dark ? IM_COL32(26, 30, 44, 242) : IM_COL32(238, 242, 250, 242), op);
    const ImU32 trackBg = WithAlphaU32(dark ? IM_COL32(46, 52, 70, 255) : IM_COL32(214, 220, 234, 255), op);
    const ImU32 border  = WithAlphaU32(dark ? IM_COL32(72, 82, 108, 175) : IM_COL32(198, 206, 224, 210), op);
    const ImU32 ink     = dark ? IM_COL32(244, 246, 255, 255) : IM_COL32(18, 24, 36, 255);
    const ImU32 muted   = dark ? IM_COL32(162, 172, 198, 255) : IM_COL32(96, 106, 128, 255);

    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(mw, mh), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##codm_studio_win", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        DrawStudioRect(dl, pos, ImVec2(pos.x + mw, pos.y + mh), 18.0f * S, cardBg, border, 1.25f, dark, op, true);

        // Top Bar (Drag handle + Generous Pill Tabs)
        const float topH = 54.0f * S;
        ImGui::SetCursorScreenPos(pos);
        ImGui::InvisibleButton("##codm_drag_bar", ImVec2(170.0f * S, topH));
        if (ImGui::IsItemActivated()) {
            g_eng.dragging_menu = true;
            g_eng.drag_off_x = ImGui::GetIO().MousePos.x - g_eng.menu_x;
            g_eng.drag_off_y = ImGui::GetIO().MousePos.y - g_eng.menu_y;
        }
        if (g_eng.dragging_menu) {
            if (ImGui::IsMouseDown(0)) {
                g_eng.menu_x = ImGui::GetIO().MousePos.x - g_eng.drag_off_x;
                g_eng.menu_y = ImGui::GetIO().MousePos.y - g_eng.drag_off_y;
            } else {
                g_eng.dragging_menu = false;
            }
        }
        DrawUiText(dl, ImVec2(pos.x + 18.0f * S, pos.y + 17.0f * S), 16.0f * S, ink, "BYTE CODM · 3.2", true);

        static const char* kTabs[4] = { "Home", "Visuals", "Radar", "Settings" };
        const float tabW = 86.0f * S, tabH = 34.0f * S;
        float tx = pos.x + mw - (4 * tabW + 3 * 6.0f * S) - 14.0f * S;
        for (int i = 0; i < 4; ++i) {
            const bool sel = (cfg.active_page == i);
            ImGui::SetCursorScreenPos(ImVec2(tx, pos.y + 10.0f * S));
            char tid[24]; std::snprintf(tid, sizeof(tid), "##ctab_%d", i);
            if (DrawPillBtn(dl, tid, kTabs[i], tabW, tabH, S,
                            sel ? WithAlphaU32(accent, op) : panelBg,
                            sel ? IM_COL32(255, 255, 255, 255) : ink, sel ? 0 : border, nullptr)) {
                cfg.active_page = i;
            }
            tx += tabW + 6.0f * S;
        }

        // Body (Two scroll-enabled columns with kinetic finger-drag scroll!)
        const float pad = 14.0f * S;
        const float bodyY = pos.y + topH + 4.0f * S;
        const float bodyH = mh - topH - 18.0f * S;
        const float colW = (mw - pad * 3.0f) * 0.5f;

        const ImVec2 lp0(pos.x + pad, bodyY);
        const ImVec2 rp0(pos.x + pad * 2.0f + colW, bodyY);
        dl->AddRectFilled(lp0, ImVec2(lp0.x + colW, bodyY + bodyH), panelBg, 14.0f * S);
        dl->AddRectFilled(rp0, ImVec2(rp0.x + colW, bodyY + bodyH), panelBg, 14.0f * S);

        const ImVec2 lPanePos(lp0.x + 10.0f * S, bodyY + 10.0f * S);
        const ImVec2 lPaneSz(colW - 20.0f * S, bodyH - 20.0f * S);
        ImGui::SetCursorScreenPos(lPanePos);
        if (ImGui::BeginChild("##codm_left", lPaneSz, false, ImGuiWindowFlags_NoScrollbar)) {
            UpdateSmoothTouchScroll(g_eng.scroll_l, lPanePos, lPaneSz, S, cfg.active_page);
            ImDrawList* ld = ImGui::GetWindowDrawList();
            const float lw = lPaneSz.x - 4.0f * S;
            const float rh = 46.0f * S;
            if (cfg.active_page == 0) {
                char buf[128];
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 14.5f * S, ink, "Live Engine Telemetry", true);
                ImGui::Dummy(ImVec2(1, 24.0f * S));
                std::snprintf(buf, sizeof(buf), "Status: %s", ws.status.c_str());
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 13.0f * S, muted, buf); ImGui::Dummy(ImVec2(1, 19.0f * S));
                std::snprintf(buf, sizeof(buf), "PID: %d (%s)", ws.codm_pid, ws.pkg_name.empty() ? "none" : ws.pkg_name.c_str());
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 13.0f * S, muted, buf); ImGui::Dummy(ImVec2(1, 19.0f * S));
                std::snprintf(buf, sizeof(buf), "Offsets INI: %s (%s)", ws.ini_loaded ? "LOADED" : "DEFAULTS",
                              ws.ini_ver.empty() ? "1.6.59" : ws.ini_ver.c_str());
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 13.0f * S, ws.ini_loaded ? IM_COL32(48, 200, 118, 255) : muted, buf);
                ImGui::Dummy(ImVec2(1, 19.0f * S));
                std::snprintf(buf, sizeof(buf), "VP:%s | Enemies:%zu (raw=%d a=%d d=%d p=%d)",
                              ws.has_vp ? "OK" : "OFF", ws.enemies.size(), ws.raw_list_cnt, ws.drop_alive, ws.drop_dead, ws.drop_pos);
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 12.6f * S, muted, buf); ImGui::Dummy(ImVec2(1, 26.0f * S));

                if (DrawPillBtn(ld, "##p_combat", "Quick Preset: Combat ESP", lw, 44.0f * S, S,
                                WithAlphaU32(accent, op), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_l)) {
                    cfg.esp_enabled = true; cfg.esp_box = true; cfg.esp_skeleton = true;
                    cfg.esp_health = true; cfg.esp_name = true; cfg.esp_distance = true;
                    cfg.esp_count = true; cfg.esp_alert = true;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("Preset: Combat ESP ON");
                }
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                if (DrawPillBtn(ld, "##p_alloff", "Panic: All OFF (Zero Idle)", lw, 44.0f * S, S,
                                trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.esp_enabled = false; cfg.radar_enabled = false; cfg.esp_threat_warn = false;
                    cfg.crosshair_fov = false;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("All features OFF (Idle)");
                }
            } else if (cfg.active_page == 1) {
                DrawToggleRow(ld, "##v_en",   "Master ESP",       cfg.esp_enabled,    lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_box",  "2D Box",           cfg.esp_box,        lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_fill", "Filled Box",       cfg.esp_filled_box, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_skel", "3D Skeleton",      cfg.esp_skeleton,   lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_hp",   "Health Bar",       cfg.esp_health,     lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_nm",   "Player Name",      cfg.esp_name,       lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_dist", "Distance",         cfg.esp_distance,   lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_skl",  "BR Class / Skill", cfg.esp_skill,      lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
            } else if (cfg.active_page == 2) {
                DrawToggleRow(ld, "##r_en",   "2D Circular Radar", cfg.radar_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##r_rot",  "Rotate With View",  cfg.radar_rotate,  lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawSliderRow(ld, "##r_rng",  "Radar Range",       cfg.radar_range, 40.0f, 320.0f, "%.0fm",  lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##r_sz",   "Radar Size",        cfg.radar_size, 120.0f, 280.0f, "%.0fpx", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
            } else {
                DrawToggleRow(ld, "##s_sp",   "Streamproof",      cfg.streamproof,    lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##s_td",   "Touch Debug Dot",  cfg.show_touch_dot, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                if (DrawToggleRow(ld, "##s_st", "Stretch Screen", cfg.stretch_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l)) {
                    ApplyStretchScreenState(cfg.stretch_enabled, cfg.stretch_preset);
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawSliderRow(ld, "##s_op",   "UI Opacity",       cfg.ui_alpha, 0.55f, 1.0f, "%.2f", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                static const char* kRotLbl[5] = { "Touch Rot: Auto", "Touch Rot: 0 deg", "Touch Rot: 90 deg", "Touch Rot: 180 deg", "Touch Rot: 270 deg" };
                const int ridx = std::clamp(cfg.touch_rot_override + 1, 0, 4);
                if (DrawPillBtn(ld, "##s_rot", kRotLbl[ridx], lw, 40.0f * S, S, trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.touch_rot_override = (cfg.touch_rot_override >= 3) ? -1 : (cfg.touch_rot_override + 1);
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
            }
            ImGui::Dummy(ImVec2(1, 10.0f * S));
        }
        ImGui::EndChild();

        const ImVec2 rPanePos(rp0.x + 10.0f * S, bodyY + 10.0f * S);
        const ImVec2 rPaneSz(colW - 20.0f * S, bodyH - 20.0f * S);
        ImGui::SetCursorScreenPos(rPanePos);
        if (ImGui::BeginChild("##codm_right", rPaneSz, false, ImGuiWindowFlags_NoScrollbar)) {
            UpdateSmoothTouchScroll(g_eng.scroll_r, rPanePos, rPaneSz, S, cfg.active_page);
            ImDrawList* rd = ImGui::GetWindowDrawList();
            const float rw = rPaneSz.x - 4.0f * S;
            const float rh = 46.0f * S;
            if (cfg.active_page == 0) {
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.5f * S, ink, "Quick Actions", true);
                ImGui::Dummy(ImVec2(1, 24.0f * S));
                if (DrawPillBtn(rd, "##h_ini", "Reload Offsets + Skills INI", rw, 42.0f * S, S,
                                WithAlphaU32(accent, op), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                    g_eng.reload_ini_req.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 9.0f * S));
                if (DrawPillBtn(rd, "##h_sav", "Save Config", rw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    SaveConfigToFile(cfg);
                }
                ImGui::Dummy(ImVec2(1, 9.0f * S));
                const bool isRec = (g_eng.record_pid.load() > 0);
                if (DrawPillBtn(rd, "##h_rec", isRec ? "Stop Screen Record" : "Start Screen Record", rw, 42.0f * S, S,
                                isRec ? IM_COL32(226, 56, 72, 255) : trackBg,
                                isRec ? IM_COL32(255, 255, 255, 255) : ink, border, &g_eng.scroll_r)) {
                    ToggleRootScreenRecord();
                }
                ImGui::Dummy(ImVec2(1, 9.0f * S));
                if (DrawPillBtn(rd, "##h_prb", "Dump Live Probe", rw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    g_eng.dump_probe_req.store(true, std::memory_order_release);
                }
            } else if (cfg.active_page == 1) {
                DrawToggleRow(rd, "##v_ln",   "Snaplines",        cfg.esp_line,        rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##v_cnt",  "Enemy Counter",    cfg.esp_count,       rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##v_alrt", "Offscreen Arrows", cfg.esp_alert,       rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##v_thr",  "Threat Warning",   cfg.esp_threat_warn, rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##v_hb",   "Hide Bots",        cfg.esp_hide_bots,   rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##v_xh",   "Crosshair / FOV",  cfg.crosshair_fov,   rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                if (DrawPillBtn(rd, "##v_bst", cfg.esp_box_style == 0 ? "Box Style: Corner" : "Box Style: Full Box",
                                rw, 40.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    cfg.esp_box_style = (cfg.esp_box_style == 0) ? 1 : 0;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 8.0f * S));
                static const char* kLineLbl[3] = { "Snapline: Top", "Snapline: Center", "Snapline: Bottom" };
                if (DrawPillBtn(rd, "##v_lnt", kLineLbl[std::clamp(cfg.esp_line_target, 0, 2)],
                                rw, 40.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    cfg.esp_line_target = (cfg.esp_line_target + 1) % 3;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 8.0f * S));
                DrawSliderRow(rd, "##v_md", "Max ESP Distance", cfg.max_dist, 60.0f, 500.0f, "%.0fm", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
                DrawSliderRow(rd, "##v_st", "Skeleton Width",   cfg.skel_thick, 1.0f, 3.5f, "%.1fpx", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
            } else if (cfg.active_page == 2) {
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.5f * S, ink, "Radar Position (or Drag)", true);
                ImGui::Dummy(ImVec2(1, 24.0f * S));
                if (DrawPillBtn(rd, "##r_tl", "Snap Top-Left", rw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    g_eng.radar_x = 24.0f * S; g_eng.radar_y = 90.0f * S;
                }
                ImGui::Dummy(ImVec2(1, 9.0f * S));
                if (DrawPillBtn(rd, "##r_tr", "Snap Top-Right", rw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    g_eng.radar_x = sw - cfg.radar_size * S - 24.0f * S; g_eng.radar_y = 90.0f * S;
                }
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                DrawSliderRow(rd, "##r_td", "Threat Alert Dist", cfg.threat_dist_m, 10.0f, 80.0f, "%.0fm", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
            } else {
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.5f * S, ink, "Studio Theme", true);
                ImGui::Dummy(ImVec2(1, 22.0f * S));
                static const char* kTh[THEME_COUNT] = { "Dawn", "Sky", "Night", "Amber", "Cyan", "Emerald", "Light Glass", "Sakura" };
                const float tw = (rw - 8.0f * S) * 0.5f, th = 36.0f * S;
                for (int ti = 0; ti < THEME_COUNT; ti += 2) {
                    const ImVec2 r0 = ImGui::GetCursorScreenPos();
                    for (int k = 0; k < 2 && (ti + k) < THEME_COUNT; ++k) {
                        const int idx = ti + k;
                        ImGui::SetCursorScreenPos(ImVec2(r0.x + k * (tw + 8.0f * S), r0.y));
                        char bid[24]; std::snprintf(bid, sizeof(bid), "##th_%d", idx);
                        const bool sel = (cfg.theme_id == idx);
                        if (DrawPillBtn(rd, bid, kTh[idx], tw, th, S,
                                        sel ? WithAlphaU32(ThemeAccentCol(idx), op) : trackBg,
                                        sel ? IM_COL32(255, 255, 255, 255) : ink, sel ? 0 : border, &g_eng.scroll_r)) {
                            cfg.theme_id = idx;
                        }
                    }
                    ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + th + 7.0f * S));
                }
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                const ImVec2 b0 = ImGui::GetCursorScreenPos();
                if (DrawPillBtn(rd, "##s_rst", "Reset Defaults", tw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    const int kt = cfg.theme_id; const float ka = cfg.ui_alpha;
                    cfg = OverlayConfig{}; cfg.menu_open = true; cfg.active_page = 3;
                    cfg.theme_id = kt; cfg.ui_alpha = ka;
                    g_eng.pill_off_x = 0.0f; g_eng.pill_off_y = 0.0f;
                    ApplyStretchScreenState(false, 0);
                    SetToast("Defaults restored (All OFF)");
                }
                ImGui::SetCursorScreenPos(ImVec2(b0.x + tw + 8.0f * S, b0.y));
                if (DrawPillBtn(rd, "##s_exit", "Exit Overlay", tw, 42.0f * S, S,
                                IM_COL32(220, 48, 66, 255), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                    g_eng.exit_requested.store(true); g_eng.running.store(false);
                }
            }
            ImGui::Dummy(ImVec2(1, 10.0f * S));
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

// =========================================================================
// EGL + GLES3 Render Thread (0ms Live Camera VP Projection)
// =========================================================================
static void RenderThreadMain() {
    prctl(PR_SET_NAME, "RenderThread", 0, 0, 0);
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr)) { g_eng.running.store(false); return; }

    const EGLint cfg_attr[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE
    };
    EGLConfig egl_cfg = nullptr; EGLint num_cfg = 0;
    if (!eglChooseConfig(dpy, cfg_attr, &egl_cfg, 1, &num_cfg) || num_cfg < 1) { eglTerminate(dpy); g_eng.running.store(false); return; }
    const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, egl_cfg, EGL_NO_CONTEXT, ctx_attr);
    if (ctx == EGL_NO_CONTEXT) { eglTerminate(dpy); g_eng.running.store(false); return; }

    EGLSurface egl_surf = EGL_NO_SURFACE;
    auto bind_win = [&](ANativeWindow* w) -> bool {
        if (egl_surf != EGL_NO_SURFACE) {
            eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroySurface(dpy, egl_surf);
            egl_surf = EGL_NO_SURFACE;
        }
        if (!w) return false;
        egl_surf = eglCreateWindowSurface(dpy, egl_cfg, w, nullptr);
        if (egl_surf == EGL_NO_SURFACE || !eglMakeCurrent(dpy, egl_surf, egl_surf, ctx)) return false;
        eglSwapInterval(dpy, 1);
        return true;
    };
    {
        std::lock_guard<std::mutex> lk(g_eng.win_mtx);
        if (!bind_win(g_eng.active_win)) { eglDestroyContext(dpy, ctx); eglTerminate(dpy); g_eng.running.store(false); return; }
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.MouseDragThreshold = 10.0f;

    ImFontConfig fc; fc.FontDataOwnedByAtlas = false; fc.OversampleH = 2; fc.OversampleV = 1;
    g_eng.body_font  = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::RegularFontData), StudioUI::RegularFontDataSize, 24.0f, &fc);
    g_eng.title_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::HeadingFontData), StudioUI::HeadingFontDataSize, 26.0f, &fc);
    if (!g_eng.body_font) g_eng.body_font = io.Fonts->AddFontDefault();
    if (!g_eng.title_font) g_eng.title_font = g_eng.body_font;
    io.FontDefault = g_eng.body_font;
    ImGui::GetStyle().ScrollbarSize = 12.0f;
    ImGui::GetStyle().ScrollbarRounding = 6.0f;
    ImGui_ImplOpenGL3_Init("#version 300 es");

    byte_mem::Client cam_cli;
    cam_cli.Open(g_eng.dev_path);
    int32_t cam_cli_pid = 0;

    auto prev_tp = std::chrono::steady_clock::now();
    while (g_eng.running.load(std::memory_order_relaxed)) {
        {
            std::lock_guard<std::mutex> lk(g_eng.win_mtx);
            if (g_eng.has_pending_win) {
                ANativeWindow* old = g_eng.active_win;
                g_eng.active_win = g_eng.pending_win;
                g_eng.pending_win = nullptr;
                g_eng.has_pending_win = false;
                bind_win(g_eng.active_win);
                if (old) ANativeWindow_release(old);
            }
        }
        const auto now_tp = std::chrono::steady_clock::now();
        io.DeltaTime = std::clamp(std::chrono::duration<float>(now_tp - prev_tp).count(), 1.0f / 240.0f, 0.1f);
        prev_tp = now_tp;

        const int w = g_eng.screen_w.load(std::memory_order_relaxed);
        const int h = g_eng.screen_h.load(std::memory_order_relaxed);
        if (w <= 0 || h <= 0) { std::this_thread::sleep_for(std::chrono::milliseconds(16)); continue; }
        io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));

        // Frame-split touch drain: NEVER collapse down=true followed by down=false into the same ImGui frame!
        // Guarantees Frame N sees hover+press and Frame N+1 sees hover+release on even a 10ms thumb tap.
        std::vector<TouchEvent> tevs;
        bool has_more_touch = false;
        bool t_active = false; float t_x = 0.0f, t_y = 0.0f;
        {
            std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
            t_active = g_eng.touch_active; t_x = g_eng.last_touch_x; t_y = g_eng.last_touch_y;
            if (!g_eng.touch_queue.empty()) {
                size_t take = 0;
                const bool first_down = g_eng.touch_queue[0].down;
                while (take < g_eng.touch_queue.size() && g_eng.touch_queue[take].down == first_down) {
                    ++take;
                }
                tevs.assign(g_eng.touch_queue.begin(), g_eng.touch_queue.begin() + static_cast<ptrdiff_t>(take));
                g_eng.touch_queue.erase(g_eng.touch_queue.begin(), g_eng.touch_queue.begin() + static_cast<ptrdiff_t>(take));
                has_more_touch = !g_eng.touch_queue.empty();
            }
        }
        if (has_more_touch) g_eng.touch_dirty.store(true, std::memory_order_release);
        for (const auto& te : tevs) {
            io.AddMousePosEvent(te.x, te.y);
            io.AddMouseButtonEvent(0, te.down);
        }

        OverlayConfig cfg{};
        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        WorldSnapshot ws{};
        { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); ws = g_eng.snap; }

        // 0ms live VP matrix read right before drawing (0 ioctls when ESP is OFF!)
        float live_vp[16]{};
        bool has_live_vp = ws.has_vp;
        if (has_live_vp) std::memcpy(live_vp, ws.vp, sizeof(live_vp));
        if (cfg.esp_enabled && ws.codm_pid > 0 && byte_mem::Client::IsLikelyUserPtr(ws.native_cam) && cam_cli.IsOpen()) {
            if (cam_cli_pid != ws.codm_pid) { cam_cli.SetTargetPid(ws.codm_pid); cam_cli_pid = ws.codm_pid; }
            float fresh[16]{};
            if (cam_cli.ReadRaw(ws.native_cam + g_eng.active_vp_off.load(std::memory_order_relaxed), fresh, sizeof(fresh))) {
                std::memcpy(live_vp, fresh, sizeof(live_vp));
                has_live_vp = true;
            }
        }

        const float sw = static_cast<float>(w), sh = static_cast<float>(h);
        const float S = std::clamp(std::min(sw, sh) / 720.0f, 0.85f, 1.55f);

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();

        DrawEspAndRadar(ws, live_vp, has_live_vp, cfg, sw, sh, S);
        DrawDynamicIslandAndMenu(cfg, ws, sw, sh, S);
        if (cfg.show_touch_dot && t_active) {
            ImGui::GetForegroundDrawList()->AddCircleFilled(ImVec2(t_x, t_y), 8.0f * S, IM_COL32(255, 92, 92, 220), 16);
        }

        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); g_eng.cfg = cfg; }

        ImGui::Render();
        glViewport(0, 0, w, h);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        {
            std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
            if (g_eng.shot_req) {
                g_eng.shot_req = false;
                g_eng.shot_w = w; g_eng.shot_h = h;
                g_eng.shot_rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4U);
                glFinish();
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, g_eng.shot_rgba.data());
                g_eng.shot_ready = true;
            }
        }

        eglSwapBuffers(dpy, egl_surf);
        const bool any_vis = cfg.esp_enabled || cfg.radar_enabled || cfg.menu_open || cfg.crosshair_fov || cfg.esp_threat_warn;
        if (!any_vis && !has_more_touch && !g_eng.touch_dirty.exchange(false, std::memory_order_acq_rel)) {
            // Wake within <= 6ms the instant a finger touches the screen!
            for (int sl = 0; sl < 10 && g_eng.running.load(std::memory_order_relaxed); ++sl) {
                if (g_eng.touch_dirty.load(std::memory_order_acquire) ||
                    g_eng.cfg_dirty.load(std::memory_order_relaxed)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(6));
            }
        }
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    if (egl_surf != EGL_NO_SURFACE) {
        eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(dpy, egl_surf);
    }
    eglDestroyContext(dpy, ctx);
    eglTerminate(dpy);
    std::lock_guard<std::mutex> lk(g_eng.win_mtx);
    if (g_eng.active_win)  { ANativeWindow_release(g_eng.active_win);  g_eng.active_win = nullptr; }
    if (g_eng.pending_win) { ANativeWindow_release(g_eng.pending_win); g_eng.pending_win = nullptr; }
}

} // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_ByteOverlayHost_nativeStart(
    JNIEnv* env, jclass, jstring jdev, jobject jsurface, jint w, jint h, jint rot) {
    if (g_eng.running.load()) return 0;
    const char* cdev = env->GetStringUTFChars(jdev, nullptr);
    g_eng.dev_path = cdev ? cdev : "/dev/diag_ipc0";
    if (cdev) env->ReleaseStringUTFChars(jdev, cdev);
    { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); LoadConfigFromFile(g_eng.cfg); }
    ANativeWindow* win = ANativeWindow_fromSurface(env, jsurface);
    if (!win) return -1;
    g_eng.screen_w.store(w); g_eng.screen_h.store(h); g_eng.display_rot.store(rot);
    { std::lock_guard<std::mutex> lk(g_eng.win_mtx); g_eng.active_win = win; g_eng.pending_win = nullptr; g_eng.has_pending_win = false; }
    g_eng.exit_requested.store(false);
    g_eng.running.store(true);
    g_eng.touch_thread  = std::thread(TouchThreadMain);
    g_eng.reader_thread = std::thread(ReaderThreadMain);
    g_eng.render_thread = std::thread(RenderThreadMain);
    return 0;
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeSwapSurface(
    JNIEnv* env, jclass, jobject jsurface, jint w, jint h, jint rot) {
    ANativeWindow* win = ANativeWindow_fromSurface(env, jsurface);
    if (!win) return;
    g_eng.screen_w.store(w); g_eng.screen_h.store(h); g_eng.display_rot.store(rot);
    std::lock_guard<std::mutex> lk(g_eng.win_mtx);
    if (g_eng.pending_win) ANativeWindow_release(g_eng.pending_win);
    g_eng.pending_win = win; g_eng.has_pending_win = true;
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeStop(JNIEnv*, jclass) {
    g_eng.running.store(false);
    if (g_eng.render_thread.joinable()) g_eng.render_thread.join();
    if (g_eng.reader_thread.joinable()) g_eng.reader_thread.join();
    if (g_eng.touch_thread.joinable())  g_eng.touch_thread.join();
    if (g_eng.stretch_applied.exchange(false)) std::system("wm size reset >/dev/null 2>&1");
}

JNIEXPORT jboolean JNICALL Java_ByteOverlayHost_nativeIsRunning(JNIEnv*, jclass) {
    return g_eng.running.load() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_ByteOverlayHost_nativeIsStreamproof(JNIEnv*, jclass) {
    return g_eng.streamproof_flag.load(std::memory_order_relaxed) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jbyteArray JNICALL Java_ByteOverlayHost_nativeTakeOverlayFrame(
    JNIEnv* env, jclass, jintArray jmeta) {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0; bool inc = true;
    {
        std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
        if (!g_eng.shot_ready) return nullptr;
        g_eng.shot_ready = false;
        w = g_eng.shot_w; h = g_eng.shot_h; inc = g_eng.shot_include_overlay;
        rgba.swap(g_eng.shot_rgba);
    }
    if (jmeta && env->GetArrayLength(jmeta) >= 3) {
        jint meta[3] = { w, h, inc ? 1 : 0 };
        env->SetIntArrayRegion(jmeta, 0, 3, meta);
    }
    const jsize len = static_cast<jsize>(rgba.size());
    jbyteArray out = env->NewByteArray(len);
    if (out && len > 0) env->SetByteArrayRegion(out, 0, len, reinterpret_cast<const jbyte*>(rgba.data()));
    return out;
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeNotifyToast(
    JNIEnv* env, jclass, jstring jmsg) {
    if (!jmsg) return;
    const char* cmsg = env->GetStringUTFChars(jmsg, nullptr);
    if (cmsg) { SetToast(cmsg, 3000); env->ReleaseStringUTFChars(jmsg, cmsg); }
}

} // extern "C"

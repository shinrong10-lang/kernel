// Call of Duty: Mobile (Unity IL2CPP) Stage 3.8 External Display Host Module (Layer 1 + 2 + 3 + 4)
// Strict All-OFF gameplay defaults on boot; Frame-0 Protected Layer; automatic vanilla restore on OFF/Panic/Exit
// Shares DisplayCompositorHost.java + StudioFonts + StudioUI (EGL + GLES3 + Dear ImGui)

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
#include <random>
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

static constexpr int kConfigVersion = 306;
/* Layer 4: stack-decoded helpers (no plaintext in .rodata or permanent heap globals). */
static inline std::string kCodmOffsetsIniPath() { return DC_STR("/data/local/tmp/.dc_c_off.dat"); }
static inline std::string PathSkillMap()        { return DC_STR("/data/local/tmp/.dc_c_map.dat"); }
static inline std::string PathProbeOut()        { return DC_STR("/data/local/tmp/.dc_c_diag.txt"); }
static inline std::string PathConfigFile()      { return DC_STR("/data/local/tmp/.dc_c_prefs.dat"); }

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
    uint64_t pawn_melee_radius      = codm::kPawnMeleeRadius;
    uint64_t pawn_collider_list     = codm::kPawnColliderList;
    uint64_t pawn_bounds_x          = codm::kPawnBoundsX;
    uint64_t pawn_bounds_y          = codm::kPawnBoundsY;
    uint64_t pawn_bounds_z          = codm::kPawnBoundsZ;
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

    uint64_t collider_box_x         = codm::kColliderBoxX;
    uint64_t collider_box_y         = codm::kColliderBoxY;
    uint64_t collider_box_z         = codm::kColliderBoxZ;
    uint64_t collider_hit_group     = codm::kColliderHitGroup;

    uint32_t pawn_aim_rot0          = codm::kPawnAimRot0;
    uint32_t pawn_aim_rot1          = codm::kPawnAimRot1;
    uint32_t pawn_aim_rot2          = codm::kPawnAimRot2;
    uint32_t pawn_aim_rot3          = codm::kPawnAimRot3;
    uint64_t rva_get_assit_speed    = codm::kRvaGetAssitAimSpeed;
    uint64_t rva_get_assit_impl     = codm::kRvaGetAssitAimSpeedImpl;
};

// Strict All-OFF feature defaults on boot (True Zero-Background Idle until user toggles ON!)
struct OverlayConfig {
    bool menu_open = false;
    int active_page = 0; // 0=Home, 1=Visuals, 2=Combat, 3=Radar, 4=Settings
    int theme_id = THEME_WHITE_SKY;
    float ui_alpha = 0.96f;
    bool show_touch_dot = false;
    bool streamproof = true;     // Layer 1 Stealth: ON by default (hidden from screenshots & screen recorders)
    int pill_mode = 0;           // 0=Full Pill, 1=Stealth Dot (faint 10px dot), 2=Ghost Zone (100% invisible when closed)
    bool hide_toasts = false;    // Silence bottom toast banners when screen-peeking
    int touch_rot_override = -1; // -1=Auto, 0..3

    // Pure Read-Only ESP (ALL OFF on boot!)
    bool esp_enabled = false;
    int esp_style = 0;     // 0=Classic, 1=Ghibli (Kitsune Box + No-Face Nameplate)
    int player_col_id = 0; // 0=SkyBlue, 1=Crimson, 2=Sakura, 3=Gold, 4=White
    int bot_col_id = 0;    // 0=Emerald, 1=Cyan, 2=Amber, 3=Lavender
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

    // Native COW Aim Assist (GetAssitAimSpeed) + Soft Aimlock (Strictly OFF on boot; auto-restores on OFF/Exit!)
    bool aa_native_enabled = false;
    float aa_strength = 3.5f;        // Native GetAssitAimSpeed return float (1.0 .. 12.0)
    bool aim_lock_enabled = false;   // Optional external quaternion smooth pull
    bool aim_touch_only = true;      // Passive safety filter: Soft Aimlock only pulls while screen is touched
    int aim_target_bone = 0;         // 0=Head, 1=Chest
    float aim_smooth = 0.16f;        // Blend factor per tick (0.05 .. 0.45)

    // External Hitbox Expansion (Strictly OFF on boot; auto-restores vanilla floats on OFF/Exit!)
    bool hb_enabled = false;
    float hb_head = 0.0f;  // 0.0 .. 10.0 -> multiplier = 1.0 + hb_head (clamped 1.0..15.0)
    float hb_body = 0.0f;  // 0.0 .. 10.0 -> multiplier = 1.0 + hb_body (clamped 1.0..15.0)
    bool hb_skip_bots = false;
    bool hb_safe_cap = true;  // Layer 4: clamp mHead/mBody to 1.45x unless user opts out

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

static constexpr int kMaxSkelSegs = 16;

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
    byte_mem::Vec3 vel{}; // EMA m/s for silky 120Hz render-time micro-extrapolation
    float dist = 0.0f;
    bool full_16_skel = false;
    int skel_cnt = 0;
    BoneSeg3D skel[kMaxSkelSegs]{};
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
    int skel_16_cnt = 0;
    bool hb_active = false;
    int hb_pawns = 0;
    int hb_colliders = 0;
    bool aa_native_active = false;
    bool drv_has_cow = false;
    uint64_t aa_patched_rva = 0;
    std::string aa_diag = "VANILLA";
    bool aim_lock_locked = false;
    std::chrono::steady_clock::time_point snap_tp{};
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
    std::string dev_path;
    std::atomic<bool> running{false};
    std::atomic<bool> exit_requested{false};
    std::atomic<bool> streamproof_flag{true};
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

    /*
     * Layer 4 shared fd + seal state.
     *   - shared_drv_fd: published once by ReaderThreadMain via cli.DupFd(); the
     *     RenderThread's cam_cli calls AdoptFd(shared_drv_fd) to take ownership.
     *     -1 means not yet published.
     *   - seal_hook_req: set by the "Seal Kernel Hook" button in Settings.
     *     ReaderThreadMain consumes it via exchange() and calls cli.SealHandshake().
     *   - hook_sealed: mirrors BYTE_FLAG_SEALED; the button reads this to switch
     *     its label to "Hook Sealed".
     */
    std::atomic<int> shared_drv_fd{-1};
    std::atomic<bool> seal_hook_req{false};
    std::atomic<bool> hook_sealed{false};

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

static EngineState g_eng;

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
        else if (k == "kPawnMeleeRadius" && uv) { o.pawn_melee_radius = uv; ++loaded; }
        else if (k == "kPawnBoundsX" && uv) { o.pawn_bounds_x = uv; ++loaded; }
        else if (k == "kPawnBoundsY" && uv) { o.pawn_bounds_y = uv; ++loaded; }
        else if (k == "kPawnBoundsZ" && uv) { o.pawn_bounds_z = uv; ++loaded; }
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
        else if (k == "kColliderBoxX" && uv) { o.collider_box_x = uv; ++loaded; }
        else if (k == "kColliderBoxY" && uv) { o.collider_box_y = uv; ++loaded; }
        else if (k == "kColliderBoxZ" && uv) { o.collider_box_z = uv; ++loaded; }
        else if (k == "kColliderHitGroup" && uv) { o.collider_hit_group = uv; ++loaded; }
        else if (k == "kPawnAimRot0" && uv) { o.pawn_aim_rot0 = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kPawnAimRot1" && uv) { o.pawn_aim_rot1 = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kPawnAimRot2" && uv) { o.pawn_aim_rot2 = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kPawnAimRot3" && uv) { o.pawn_aim_rot3 = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kRvaGetAssitAimSpeed" && uv) { o.rva_get_assit_speed = uv; ++loaded; }
        else if (k == "kRvaGetAssitAimSpeedImpl" && uv) { o.rva_get_assit_impl = uv; ++loaded; }
    }
    o.ini_loaded = (loaded >= 5);
    return o;
}

static void LoadSkillMapFromFile() {
    std::unordered_map<int32_t, std::string> tmp;
    const std::string p_sk = PathSkillMap();
    std::ifstream f(p_sk);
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
    const std::string p_cfg = PathConfigFile();
    FILE* f = std::fopen(p_cfg.c_str(), "wb");
    if (!f) { SetToast("Save failed"); return; }
    std::fprintf(f, "cfg_ver=%d\n", kConfigVersion);
    std::fprintf(f, "theme_id=%d\nui_alpha=%.3f\nshow_touch_dot=%d\nprotected_layer=%d\npill_mode=%d\nhide_toasts=%d\ntouch_rot=%d\n",
                 c.theme_id, c.ui_alpha, c.show_touch_dot ? 1 : 0, c.streamproof ? 1 : 0,
                 c.pill_mode, c.hide_toasts ? 1 : 0, c.touch_rot_override);
    std::fprintf(f, "esp_style=%d\nplayer_col_id=%d\nbot_col_id=%d\n", c.esp_style, c.player_col_id, c.bot_col_id);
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
    std::fprintf(f, "aa_strength=%.2f\naim_touch_only=%d\naim_target_bone=%d\naim_smooth=%.2f\n",
                 c.aa_strength, c.aim_touch_only ? 1 : 0, c.aim_target_bone, c.aim_smooth);
    std::fprintf(f, "hb_head=%.2f\nhb_body=%.2f\nhb_skip_bots=%d\nhb_safe_cap=%d\n",
                 c.hb_head, c.hb_body, c.hb_skip_bots ? 1 : 0, c.hb_safe_cap ? 1 : 0);
    std::fprintf(f, "radar_enabled=%d\nradar_rotate=%d\nradar_range=%.1f\nradar_size=%.1f\n",
                 c.radar_enabled ? 1 : 0, c.radar_rotate ? 1 : 0, c.radar_range, c.radar_size);
    std::fclose(f);
    SetToast("Config saved");
}

static void LoadConfigFromFile(OverlayConfig& c) {
    const std::string p_cfg = PathConfigFile();
    std::ifstream f(p_cfg);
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
    c.streamproof = gi("protected_layer", 1) != 0;
    c.pill_mode   = std::clamp(gi("pill_mode", 0), 0, 2);
    c.hide_toasts = gi("hide_toasts", 0) != 0;
    c.touch_rot_override = std::clamp(gi("touch_rot", -1), -1, 3);
    c.esp_style = std::clamp(gi("esp_style", 0), 0, 1);
    c.player_col_id = std::clamp(gi("player_col_id", 0), 0, 4);
    c.bot_col_id = std::clamp(gi("bot_col_id", 0), 0, 3);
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
    c.aa_native_enabled = false;
    c.aim_lock_enabled  = false;
    c.aa_strength       = std::clamp(gf("aa_strength", 3.5f), 1.0f, 12.0f);
    c.aim_touch_only    = gi("aim_touch_only", 1) != 0;
    c.aim_target_bone   = std::clamp(gi("aim_target_bone", 0), 0, 1);
    c.aim_smooth        = std::clamp(gf("aim_smooth", 0.16f), 0.05f, 0.45f);
    c.hb_enabled = false;
    c.hb_head = std::clamp(gf("hb_head", 0.0f), 0.0f, 10.0f);
    c.hb_body = std::clamp(gf("hb_body", 0.0f), 0.0f, 10.0f);
    c.hb_skip_bots = gi("hb_skip_bots", 0) != 0;
    c.hb_safe_cap  = gi("hb_safe_cap", 1) != 0;
    c.radar_enabled = gi("radar_enabled", 0) != 0;
    c.radar_rotate = gi("radar_rotate", 1) != 0;
    c.radar_range = std::clamp(gf("radar_range", 140.0f), 40.0f, 320.0f);
    c.radar_size = std::clamp(gf("radar_size", 185.0f), 120.0f, 280.0f);
}

static void ApplyStretchScreenState(bool enable, int preset) {
    if (!enable) {
        if (g_eng.stretch_applied.exchange(false)) {
            g_eng.stretch_active_preset.store(-1);
            std::system(DC_STR("wm size reset >/dev/null 2>&1").c_str());
            SetToast("Screen reset");
        }
        return;
    }
    if (g_eng.stretch_applied.load() && g_eng.stretch_active_preset.load() == preset) return;
    std::string cmd = DC_STR("wm size 1220x1952 >/dev/null 2>&1");
    if (preset == 1) cmd = DC_STR("wm size 1220x1626 >/dev/null 2>&1");
    else if (preset == 2) cmd = DC_STR("wm size 1440x1920 >/dev/null 2>&1");
    std::system(cmd.c_str());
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
    const std::string rec_fmt = DC_STR("/sdcard/Movies/VID_%ld.mp4");
    std::snprintf(out_path, sizeof(out_path), rec_fmt.c_str(), static_cast<long>(std::time(nullptr)));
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
    DIR* dir = opendir(DC_STR("/dev/input").c_str());
    if (!dir) return -1;
    struct dirent* de = nullptr;
    const std::string input_prefix = DC_STR("/dev/input/");
    while ((de = readdir(dir)) != nullptr) {
        if (std::strncmp(de->d_name, "event", 5) != 0) continue;
        char path[300];
        std::snprintf(path, sizeof(path), "%s%s", input_prefix.c_str(), de->d_name);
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

    struct MtSlot { bool down = false; int x = 0; int y = 0; bool has_pos = false; };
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
    const std::string kPkgs[] = {
        DC_STR("com.garena.game.codm"),
        DC_STR("com.activision.callofduty.shooter"),
        DC_STR("com.vng.codmvn"),
        DC_STR("com.tencent.tmgp.cod")
    };
    for (const auto& pkg : kPkgs) {
        int32_t p = byte_mem::Client::FindPidByPackage(pkg.c_str());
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
                                   byte_mem::Vec3& out_pos, uint64_t* out_managed_tr = nullptr) {
    uint64_t tr = 0;
    if (!cli.Read<uint64_t>(pawn + field_off, tr)) return false;
    tr = byte_mem::Client::UntagUserPtr(tr);
    if (out_managed_tr) *out_managed_tr = tr;
    return ReadLockedTransform(cli, tr, co, out_pos);
}

// Batched 16-Bone AttackableColliders (Pawn + 0xA8) Skeleton Reader (exact DrawESP.h EspBoneMap layout!)
static bool BuildFull16BoneSkeleton(const byte_mem::Client& cli, uint64_t pawn,
                                    uint64_t transform_klass, const byte_mem::Vec3& ref_head,
                                    const byte_mem::Vec3& direct_neck, bool has_direct_neck,
                                    const byte_mem::Vec3& direct_spine, bool has_direct_spine,
                                    const byte_mem::Vec3& direct_hips, bool has_direct_hips,
                                    const RuntimeCodmOffsets& co, int& cached_col_tr_off,
                                    EnemySnap& es) {
    if (!byte_mem::Client::IsLikelyUserPtr(transform_klass)) return false;

    uint64_t col_list = 0;
    uint64_t col_items = 0;
    int32_t col_cnt = 0;
    auto try_list = [&](uint64_t list_off) -> bool {
        uint64_t lp = 0;
        if (!cli.Read<uint64_t>(pawn + list_off, lp)) return false;
        lp = byte_mem::Client::UntagUserPtr(lp);
        if (!byte_mem::Client::IsLikelyUserPtr(lp)) return false;
        uint64_t it = 0; int32_t cnt = 0;
        cli.Read<uint64_t>(lp + 0x10ULL, it);
        cli.Read<int32_t>(lp + 0x18ULL, cnt);
        it = byte_mem::Client::UntagUserPtr(it);
        if (!byte_mem::Client::IsLikelyUserPtr(it) || cnt < codm::bone_map::kBoneCount || cnt > 48) return false;
        col_list = lp; col_items = it; col_cnt = cnt;
        return true;
    };
    if (!try_list(co.pawn_collider_list)) {
        if (co.pawn_collider_list == codm::kPawnColliderList || !try_list(codm::kPawnColliderList)) return false;
    }
    (void)col_list; (void)col_cnt;

    uint64_t cols[codm::bone_map::kBoneCount]{};
    if (!cli.ReadRaw(col_items + 0x20ULL, cols, sizeof(cols))) return false;
    for (int i = 0; i < codm::bone_map::kBoneCount; ++i) cols[i] = byte_mem::Client::UntagUserPtr(cols[i]);

    if (cached_col_tr_off < 0) {
        static const int kCandOffs[] = { 0x40, 0x38, 0x48, 0x30, 0x50, 0x28, 0x58, 0x60, 0x68, 0x20, 0x18, 0x10 };
        const int probe_slots[2] = { codm::bone_map::kHead, codm::bone_map::kBody };
        for (int ps : probe_slots) {
            if (!byte_mem::Client::IsLikelyUserPtr(cols[ps])) continue;
            uint8_t cbuf[0x70]{};
            if (!cli.ReadRaw(cols[ps], cbuf, sizeof(cbuf))) continue;
            for (int off : kCandOffs) {
                uint64_t tr = 0;
                std::memcpy(&tr, cbuf + off, 8);
                tr = byte_mem::Client::UntagUserPtr(tr);
                if (!byte_mem::Client::IsLikelyUserPtr(tr)) continue;
                uint64_t tk = 0;
                if (!cli.Read<uint64_t>(tr, tk) || byte_mem::Client::UntagUserPtr(tk) != transform_klass) continue;
                byte_mem::Vec3 pos{};
                if (ReadLockedTransform(cli, tr, co, pos) && Vec3Dist(pos, ref_head) <= 2.6f) {
                    cached_col_tr_off = off;
                    break;
                }
            }
            if (cached_col_tr_off >= 0) break;
        }
    }
    if (cached_col_tr_off < 0) return false;

    uint64_t trs[codm::bone_map::kBoneCount]{};
    std::vector<byte_batch_item> ops;
    ops.reserve(codm::bone_map::kBoneCount);
    for (int i = 0; i < codm::bone_map::kBoneCount; ++i) {
        if (!byte_mem::Client::IsLikelyUserPtr(cols[i])) continue;
        byte_batch_item it{};
        it.target_addr = cols[i] + static_cast<uint64_t>(cached_col_tr_off);
        it.user_buf    = reinterpret_cast<uint64_t>(&trs[i]);
        it.size        = 8U;
        ops.push_back(it);
    }
    if (ops.empty() || !cli.BatchRead(ops)) return false;

    struct TrHdr { uint64_t klass; uint64_t monitor; uint64_t native_tr; };
    TrHdr hdrs[codm::bone_map::kBoneCount]{};
    ops.clear();
    for (int i = 0; i < codm::bone_map::kBoneCount; ++i) {
        trs[i] = byte_mem::Client::UntagUserPtr(trs[i]);
        if (!byte_mem::Client::IsLikelyUserPtr(trs[i])) continue;
        byte_batch_item it{};
        it.target_addr = trs[i];
        it.user_buf    = reinterpret_cast<uint64_t>(&hdrs[i]);
        it.size        = sizeof(TrHdr);
        ops.push_back(it);
    }
    if (ops.empty() || !cli.BatchRead(ops)) return false;

    struct TrAcc { uint64_t tr_data; int32_t index; int32_t pad; };
    TrAcc accs[codm::bone_map::kBoneCount]{};
    bool acc_valid[codm::bone_map::kBoneCount]{};
    ops.clear();
    for (int i = 0; i < codm::bone_map::kBoneCount; ++i) {
        if (byte_mem::Client::UntagUserPtr(hdrs[i].klass) != transform_klass) continue;
        const uint64_t ntr = byte_mem::Client::UntagUserPtr(hdrs[i].native_tr);
        if (!byte_mem::Client::IsLikelyUserPtr(ntr)) continue;
        byte_batch_item it{};
        it.target_addr = ntr + co.tr_access_off;
        it.user_buf    = reinterpret_cast<uint64_t>(&accs[i]);
        it.size        = sizeof(TrAcc);
        ops.push_back(it);
        acc_valid[i] = true;
    }
    if (ops.empty() || !cli.BatchRead(ops)) return false;

    struct HierCache {
        uint64_t tr_data = 0;
        uint64_t p_matrices = 0;
        uint64_t p_indices = 0;
        int32_t max_idx = -1;
        std::vector<byte_mem::UnityMatrix34> mats;
        std::vector<int32_t> idxs;
        bool loaded = false;
    };
    HierCache hc{};

    uint64_t dom_td = 0;
    int32_t max_i = -1;
    for (int i = 0; i < codm::bone_map::kBoneCount; ++i) {
        if (!acc_valid[i]) continue;
        const uint64_t td = byte_mem::Client::UntagUserPtr(accs[i].tr_data);
        if (!byte_mem::Client::IsLikelyUserPtr(td) || accs[i].index < 0 || accs[i].index > 2048) continue;
        if (dom_td == 0) dom_td = td;
        if (td == dom_td && accs[i].index > max_i) max_i = accs[i].index;
    }
    if (dom_td != 0 && max_i >= 0 && max_i <= 1024) {
        uint64_t pm = 0, pi = 0;
        cli.Read<uint64_t>(dom_td + co.tr_matrices_off, pm);
        cli.Read<uint64_t>(dom_td + co.tr_indices_off, pi);
        pm = byte_mem::Client::UntagUserPtr(pm);
        pi = byte_mem::Client::UntagUserPtr(pi);
        if (byte_mem::Client::IsLikelyUserPtr(pm) && byte_mem::Client::IsLikelyUserPtr(pi)) {
            const size_t cnt = static_cast<size_t>(max_i + 1);
            if (cnt * co.tr_matrix_stride <= BYTE_MAX_RW_SIZE && co.tr_matrix_stride == sizeof(byte_mem::UnityMatrix34)) {
                hc.mats.resize(cnt);
                hc.idxs.resize(cnt);
                if (cli.ReadRaw(pm, hc.mats.data(), static_cast<uint32_t>(cnt * sizeof(byte_mem::UnityMatrix34))) &&
                    cli.ReadRaw(pi, hc.idxs.data(), static_cast<uint32_t>(cnt * sizeof(int32_t)))) {
                    hc.tr_data = dom_td; hc.p_matrices = pm; hc.p_indices = pi;
                    hc.max_idx = max_i; hc.loaded = true;
                }
            }
        }
    }

    auto resolve_cached = [&](int idx, byte_mem::Vec3& out_pos) -> bool {
        if (!hc.loaded || idx < 0 || idx > hc.max_idx) return false;
        const auto& cur_mat = hc.mats[static_cast<size_t>(idx)];
        byte_mem::Vec3 res{ cur_mat.vec0.x, cur_mat.vec0.y, cur_mat.vec0.z };
        int32_t pidx = hc.idxs[static_cast<size_t>(idx)];
        int hops = 0;
        while (pidx >= 0 && pidx <= hc.max_idx && hops < 64) {
            const auto& pm = hc.mats[static_cast<size_t>(pidx)];
            const float sx = res.x * pm.vec2.x, sy = res.y * pm.vec2.y, sz = res.z * pm.vec2.z;
            const float qx = pm.vec1.x, qy = pm.vec1.y, qz = pm.vec1.z, qw = pm.vec1.w;
            const float tx = 2.0f * (qy * sz - qz * sy);
            const float ty = 2.0f * (qz * sx - qx * sz);
            const float tz = 2.0f * (qx * sy - qy * sx);
            res.x = pm.vec0.x + sx + qw * tx + (qy * tz - qz * ty);
            res.y = pm.vec0.y + sy + qw * ty + (qz * tx - qx * tz);
            res.z = pm.vec0.z + sz + qw * tz + (qx * ty - qy * tx);
            const int32_t nidx = hc.idxs[static_cast<size_t>(pidx)];
            if (nidx == pidx) break;
            pidx = nidx;
            ++hops;
        }
        if (!IsPlausibleWorldCoord(res)) return false;
        out_pos = res;
        return true;
    };

    byte_mem::Vec3 bm[codm::bone_map::kBoneCount]{};
    bool bm_ok[codm::bone_map::kBoneCount]{};
    for (int i = 0; i < codm::bone_map::kBoneCount; ++i) {
        if (!acc_valid[i]) continue;
        const uint64_t td = byte_mem::Client::UntagUserPtr(accs[i].tr_data);
        bool ok = false;
        if (hc.loaded && td == hc.tr_data && accs[i].index >= 0 && accs[i].index <= hc.max_idx) {
            ok = resolve_cached(accs[i].index, bm[i]);
        } else if (byte_mem::Client::IsLikelyUserPtr(trs[i])) {
            ok = ReadLockedTransform(cli, trs[i], co, bm[i]);
        }
        if (ok && Vec3Dist(bm[i], ref_head) <= 2.6f) bm_ok[i] = true;
    }

    using namespace codm::bone_map;
    const bool head_aligned = bm_ok[kHead] && (Vec3Dist(bm[kHead], ref_head) < 0.75f);
    const bool neck_aligned = bm_ok[kNeck] && has_direct_neck && (Vec3Dist(bm[kNeck], direct_neck) < 0.75f);
    if (!head_aligned && !neck_aligned) return false;

    auto add_seg = [&](const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
        if (es.skel_cnt < kMaxSkelSegs && Vec3Dist(a, b) <= 1.5f) {
            es.skel[es.skel_cnt++] = BoneSeg3D{ a, b };
        }
    };
    auto add_chain = [&](const byte_mem::Vec3* pts, const bool* ok, int cnt) {
        int prev = -1;
        for (int i = 0; i < cnt; ++i) {
            if (!ok[i]) continue;
            if (prev >= 0) add_seg(pts[prev], pts[i]);
            prev = i;
        }
    };

    const byte_mem::Vec3 headP = bm_ok[kHead] ? bm[kHead] : ref_head;
    const bool neckOk = bm_ok[kNeck] || has_direct_neck;
    const byte_mem::Vec3 neckP = bm_ok[kNeck] ? bm[kNeck] : direct_neck;
    const bool bodyOk = bm_ok[kBody] || has_direct_spine;
    const byte_mem::Vec3 bodyP = bm_ok[kBody] ? bm[kBody] : direct_spine;
    const bool hipsOk = bm_ok[kHips] || has_direct_hips;
    const byte_mem::Vec3 hipsP = bm_ok[kHips] ? bm[kHips] : direct_hips;

    if (neckOk) add_seg(headP, neckP);
    if (neckOk && bodyOk) add_seg(neckP, bodyP);
    else if (!neckOk && bodyOk) add_seg(headP, bodyP);
    if (bodyOk && hipsOk) add_seg(bodyP, hipsP);

    const byte_mem::Vec3 lArmPts[4] = { neckP, bm[kLeftUpperArm], bm[kLeftArm], bm[kLeftHand] };
    const bool lArmOk[4] = { neckOk, bm_ok[kLeftUpperArm], bm_ok[kLeftArm], bm_ok[kLeftHand] };
    add_chain(lArmPts, lArmOk, 4);

    const byte_mem::Vec3 rArmPts[4] = { neckP, bm[kRightUpperArm], bm[kRightArm], bm[kRightHand] };
    const bool rArmOk[4] = { neckOk, bm_ok[kRightUpperArm], bm_ok[kRightArm], bm_ok[kRightHand] };
    add_chain(rArmPts, rArmOk, 4);

    const byte_mem::Vec3 lLegPts[4] = { hipsP, bm[kLeftThigh], bm[kLeftCalf], bm[kLeftToe] };
    const bool lLegOk[4] = { hipsOk, bm_ok[kLeftThigh], bm_ok[kLeftCalf], bm_ok[kLeftToe] };
    add_chain(lLegPts, lLegOk, 4);

    const byte_mem::Vec3 rLegPts[4] = { hipsP, bm[kRightThigh], bm[kRightCalf], bm[kRightToe] };
    const bool rLegOk[4] = { hipsOk, bm_ok[kRightThigh], bm_ok[kRightCalf], bm_ok[kRightToe] };
    add_chain(rLegPts, rLegOk, 4);

    if (es.skel_cnt >= 3) {
        es.full_16_skel = true;
        return true;
    }
    es.skel_cnt = 0;
    return false;
}

static void DumpCodmLiveProbe(const WorldSnapshot& ws) {
    const std::string p_prb = PathProbeOut();
    FILE* f = std::fopen(p_prb.c_str(), "wb");
    if (!f) { SetToast("Diag save failed"); return; }
    std::fprintf(f, "=== Runtime Diag (Cache=%d Ver=%s) ===\n",
                 ws.ini_loaded ? 1 : 0, ws.ini_ver.empty() ? "default" : ws.ini_ver.c_str());
    std::fprintf(f, "PID=%d Pkg=%s Unity=0x%llx MatchGame=0x%llx LocalPawn=0x%llx Cam=0x%llx HasVP=%d\n",
                 ws.codm_pid, ws.pkg_name.c_str(),
                 static_cast<unsigned long long>(ws.unity_base),
                 static_cast<unsigned long long>(ws.match_game),
                 static_cast<unsigned long long>(ws.local_pawn),
                 static_cast<unsigned long long>(ws.native_cam),
                 ws.has_vp ? 1 : 0);
    std::fprintf(f, "AimAssist: native=%d cow=%d rva=0x%llx diag=%s soft_locked=%d\n",
                 ws.aa_native_active ? 1 : 0, ws.drv_has_cow ? 1 : 0,
                 static_cast<unsigned long long>(ws.aa_patched_rva), ws.aa_diag.c_str(), ws.aim_lock_locked ? 1 : 0);
    std::fprintf(f, "Hitbox: active=%d scaled_pawns=%d scaled_colliders=%d\n", ws.hb_active ? 1 : 0, ws.hb_pawns, ws.hb_colliders);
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
    SetToast("Saved diag log");
}

// =========================================================================
// Native Aim Assist Engine (Private COW .text Patch on GetAssitAimSpeed)
//   - Layer 4: guarded by #ifndef BYTE_NO_TEXT_PATCH so the whole .text patch
//     path is strippable at build time.
// =========================================================================
#ifdef BYTE_NO_TEXT_PATCH

struct NativeAimAssistState {
    bool patched = false;
    bool warned_no_cow = false;
    int drv_has_cow = 0;
    int32_t patched_pid = -1;
    uint64_t patched_va = 0;
    uint64_t patched_rva = 0;
    float applied_strength = 0.0f;
    std::string diag = "DISABLED (READ-ONLY)";

    void ClearForDeadProcess() {
        patched = false;
        patched_pid = -1;
        patched_va = 0;
        patched_rva = 0;
        applied_strength = 0.0f;
    }
    void Restore(const byte_mem::Client&) { ClearForDeadProcess(); }
    void Tick(const byte_mem::Client&, const RuntimeCodmOffsets&, const OverlayConfig&,
              int32_t, uint64_t) {}
};

#else

struct NativeAimAssistState {
    bool patched = false;
    bool warned_no_cow = false;
    int drv_has_cow = -1;
    int32_t patched_pid = -1;
    uint64_t patched_va = 0;
    uint64_t patched_rva = 0;
    float applied_strength = 0.0f;
    uint8_t orig_bytes[16]{};
    std::string diag = "VANILLA";

    static void EncodeReturnFloatStub(float val, uint32_t out_insns[4]) {
        uint32_t bits = 0;
        std::memcpy(&bits, &val, sizeof(bits));
        const uint32_t lo16 = bits & 0xFFFFU;
        const uint32_t hi16 = (bits >> 16) & 0xFFFFU;
        out_insns[0] = 0x52800000U | (lo16 << 5);
        out_insns[1] = 0x72A00000U | (hi16 << 5);
        out_insns[2] = 0x1E270000U;
        out_insns[3] = 0xD65F03C0U;
    }

    static bool IsOurStub(const uint8_t bytes[16]) {
        uint32_t w[4]{};
        std::memcpy(w, bytes, 16);
        return ((w[0] & 0xFFE0001FU) == 0x52800000U) &&
               ((w[1] & 0xFFE0001FU) == 0x72A00000U) &&
               (w[2] == 0x1E270000U) &&
               (w[3] == 0xD65F03C0U);
    }

    void ClearForDeadProcess() {
        patched = false;
        patched_pid = -1;
        patched_va = 0;
        patched_rva = 0;
        applied_strength = 0.0f;
        std::memset(orig_bytes, 0, sizeof(orig_bytes));
        diag = "VANILLA";
    }

    void Restore(const byte_mem::Client& cli) {
        if (!patched) return;
        if (cli.IsOpen() && cli.TargetPid() == patched_pid && patched_va != 0) {
            cli.WriteTextPatch(patched_va, orig_bytes, sizeof(orig_bytes));
        }
        ClearForDeadProcess();
    }

    void Tick(const byte_mem::Client& cli, const RuntimeCodmOffsets& co, const OverlayConfig& cfg,
              int32_t pid, uint64_t unity_base) {
        if (drv_has_cow < 0 && cli.IsOpen()) {
            drv_has_cow = cli.HasTextPatch() ? 1 : 0;
        }
        if (patched && pid != patched_pid) {
            ClearForDeadProcess();
        }

        if (!cfg.aa_native_enabled) {
            warned_no_cow = false;
            if (patched) Restore(cli);
            else diag = (drv_has_cow == 0) ? "DRV UPDATE" : "VANILLA";
            return;
        }

        if (pid <= 0 || unity_base == 0 || !cli.IsOpen()) {
            diag = "WAITING";
            return;
        }
        if (drv_has_cow != 1) {
            diag = "DRV UPDATE";
            if (!warned_no_cow) {
                warned_no_cow = true;
                SetToast("Driver update required (reboot & reload)", 3200);
            }
            return;
        }

        const float target_strength = std::clamp(cfg.aa_strength, 1.0f, 12.0f);
        if (patched && std::fabs(target_strength - applied_strength) < 0.01f) {
            return;
        }

        uint64_t target_va = patched_va;
        uint64_t target_rva = patched_rva;
        if (!patched) {
            target_rva = co.rva_get_assit_speed;
            target_va  = unity_base + target_rva;
            uint32_t first_w = 0;
            if (cli.ReadTextPatch(target_va, &first_w, sizeof(first_w))) {
                if ((first_w & 0xFC000000U) == 0x14000000U) {
                    int32_t imm26 = static_cast<int32_t>(first_w & 0x03FFFFFFU);
                    if (imm26 & 0x02000000) imm26 |= ~0x03FFFFFF;
                    const uint64_t branch_va = static_cast<uint64_t>(static_cast<int64_t>(target_va) + static_cast<int64_t>(imm26) * 4LL);
                    if (branch_va >= unity_base && branch_va < unity_base + (512ULL << 20)) {
                        target_va  = branch_va;
                        target_rva = branch_va - unity_base;
                    } else if (co.rva_get_assit_impl != 0) {
                        target_rva = co.rva_get_assit_impl;
                        target_va  = unity_base + target_rva;
                    }
                }
            } else if (co.rva_get_assit_impl != 0) {
                target_rva = co.rva_get_assit_impl;
                target_va  = unity_base + target_rva;
            }

            uint8_t cur_bytes[16]{};
            if (!cli.ReadTextPatch(target_va, cur_bytes, sizeof(cur_bytes))) {
                diag = "READ FAIL";
                return;
            }
            bool all_zero = true;
            for (uint8_t b : cur_bytes) if (b != 0) { all_zero = false; break; }
            if (all_zero) {
                diag = "INVALID PAGE";
                return;
            }
            if (!IsOurStub(cur_bytes)) {
                std::memcpy(orig_bytes, cur_bytes, sizeof(orig_bytes));
            }
        }

        uint32_t stub[4]{};
        EncodeReturnFloatStub(target_strength, stub);
        if (!cli.WriteTextPatch(target_va, stub, sizeof(stub))) {
            diag = "COW WRITE FAIL";
            return;
        }
        uint32_t verify[4]{};
        if (!cli.ReadTextPatch(target_va, verify, sizeof(verify)) ||
            std::memcmp(stub, verify, sizeof(stub)) != 0) {
            diag = "VERIFY FAIL";
            return;
        }

        patched = true;
        patched_pid = pid;
        patched_va = target_va;
        patched_rva = target_rva;
        applied_strength = target_strength;
        char db[48];
        std::snprintf(db, sizeof(db), "ACTIVE %.1fx @0x%llX", target_strength, static_cast<unsigned long long>(target_rva));
        diag = db;
    }
};

#endif /* BYTE_NO_TEXT_PATCH */

// =========================================================================
// External Soft Aimlock (Smooth Unity LH Quaternion Pull on LocalPawn AimRot)
//   - Layer 4 humanization:
//       * ease-out angular gain (dampens smoothly near the crosshair)
//       * 160ms dwell timer on target switch
//       * subtle micro-jitter on the per-tick gain
// =========================================================================
struct Quat4 { float x, y, z, w; };

static Quat4 MakeUnityLookQuat(const byte_mem::Vec3& from, const byte_mem::Vec3& to, bool& ok) {
    ok = false;
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float dz = to.z - from.z;
    const float horiz = std::sqrt(dx * dx + dz * dz);
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!std::isfinite(dist) || dist < 0.5f || horiz < 0.05f) return Quat4{ 0, 0, 0, 1 };

    const float yaw   = std::atan2(dx, dz);
    const float pitch = std::clamp(-std::atan2(dy, horiz), -1.35f, 1.35f);
    const float cy = std::cos(yaw * 0.5f),   sy = std::sin(yaw * 0.5f);
    const float cp = std::cos(pitch * 0.5f), sp = std::sin(pitch * 0.5f);
    ok = true;
    return Quat4{ cy * sp, sy * cp, -sy * sp, cy * cp };
}

static Quat4 NlerpQuat(const Quat4& a, const Quat4& b, float t) {
    float bx = b.x, by = b.y, bz = b.z, bw = b.w;
    const float dot = a.x * bx + a.y * by + a.z * bz + a.w * bw;
    if (dot < 0.0f) { bx = -bx; by = -by; bz = -bz; bw = -bw; }
    Quat4 r{
        a.x + (bx - a.x) * t,
        a.y + (by - a.y) * t,
        a.z + (bz - a.z) * t,
        a.w + (bw - a.w) * t
    };
    const float len = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
    if (!std::isfinite(len) || len < 1e-5f) return a;
    const float inv = 1.0f / len;
    return Quat4{ r.x * inv, r.y * inv, r.z * inv, r.w * inv };
}

static bool TickSoftAimlock(const byte_mem::Client& cli, const RuntimeCodmOffsets& co,
                            const OverlayConfig& cfg, const WorldSnapshot& ws, bool is_touching) {
    static uint64_t last_target_pawn = 0;
    static std::chrono::steady_clock::time_point dwell_until{};
    if (!cfg.aim_lock_enabled || !ws.has_vp || ws.enemies.empty()) { last_target_pawn = 0; return false; }
    if (cfg.aim_touch_only && !is_touching) { last_target_pawn = 0; return false; }
    if (!byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) { last_target_pawn = 0; return false; }

    const byte_mem::Vec3 eye = ws.has_cam_pos ? ws.cam_pos :
                               (ws.has_local_pos ? byte_mem::Vec3{ ws.local_pos.x, ws.local_pos.y + 1.55f, ws.local_pos.z } : byte_mem::Vec3{});
    if (!IsPlausibleWorldCoord(eye)) return false;

    const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
    const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
    if (sw <= 10.0f || sh <= 10.0f) return false;
    const float S = std::clamp(std::min(sw, sh) / 720.0f, 0.85f, 1.55f);
    const float cx = sw * 0.5f, cy = sh * 0.5f;
    const float max_r = std::clamp(cfg.fov_radius * S, 30.0f, std::max(sw, sh) * 0.6f);
    const float max_r2 = max_r * max_r;

    const EnemySnap* best = nullptr;
    byte_mem::Vec3 best_pt{};
    float best_d2 = max_r2;

    for (const auto& e : ws.enemies) {
        if (cfg.hb_skip_bots && e.is_bot) continue;
        byte_mem::Vec3 aim_pt = e.head;
        if (cfg.aim_target_bone == 1) {
            aim_pt = byte_mem::Vec3{ (e.head.x + e.root.x) * 0.5f, e.head.y - 0.38f, (e.head.z + e.root.z) * 0.5f };
        }
        float sx = 0, sy = 0;
        if (!WorldToScreenVP(ws.vp, aim_pt, sw, sh, sx, sy)) continue;
        const float dx = sx - cx, dy = sy - cy;
        const float d2 = dx * dx + dy * dy;
        if (d2 < best_d2) {
            best_d2 = d2;
            best = &e;
            best_pt = aim_pt;
        }
    }
    if (!best) { last_target_pawn = 0; return false; }

    /* Layer 4: 160ms target-switch dwell timer. */
    const auto now_tp = std::chrono::steady_clock::now();
    if (best->pawn != last_target_pawn) {
        last_target_pawn = best->pawn;
        dwell_until = now_tp + std::chrono::milliseconds(160);
        return false;
    }
    if (now_tp < dwell_until) return false;

    bool qok = false;
    const Quat4 tgt_q = MakeUnityLookQuat(eye, best_pt, qok);
    if (!qok) return false;

    Quat4 cur_q{};
    if (!cli.ReadRaw(ws.local_pawn + co.pawn_aim_rot0, &cur_q, sizeof(cur_q))) return false;
    const float cur_len = std::sqrt(cur_q.x * cur_q.x + cur_q.y * cur_q.y + cur_q.z * cur_q.z + cur_q.w * cur_q.w);
    if (!std::isfinite(cur_len) || cur_len < 0.85f || cur_len > 1.15f) return false;

    /* Layer 4: ease-out angular gain. */
    const float dot = cur_q.x * tgt_q.x + cur_q.y * tgt_q.y + cur_q.z * tgt_q.z + cur_q.w * tgt_q.w;
    const float abs_dot = std::min(1.0f, std::fabs(dot));
    const float ang = 2.0f * std::acos(abs_dot);
    const float ease = std::clamp(ang / 0.30f, 0.0f, 1.0f);

    /* Layer 4: subtle micro-jitter. */
    static std::mt19937 jitter_rng(static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
    static std::uniform_real_distribution<float> jdist(0.93f, 1.07f);
    const float smooth = std::clamp(cfg.aim_smooth, 0.05f, 0.45f);
    const float gain = std::clamp(smooth * ease * jdist(jitter_rng), 0.0f, 0.45f);
    if (gain <= 1e-4f) return false;

    const Quat4 next_q = NlerpQuat(cur_q, tgt_q, gain);
    const uint32_t q_offs[4] = { co.pawn_aim_rot0, co.pawn_aim_rot1, co.pawn_aim_rot2, co.pawn_aim_rot3 };
    bool any_wrote = false;
    for (int i = 0; i < 4; ++i) {
        if (q_offs[i] == 0) continue;
        if (i > 0) {
            Quat4 neighbor{};
            if (!cli.ReadRaw(ws.local_pawn + q_offs[i], &neighbor, sizeof(neighbor))) continue;
            const float nlen = std::sqrt(neighbor.x * neighbor.x + neighbor.y * neighbor.y + neighbor.z * neighbor.z + neighbor.w * neighbor.w);
            if (!std::isfinite(nlen) || nlen < 0.85f || nlen > 1.15f) continue;
        }
        if (cli.WriteRaw(ws.local_pawn + q_offs[i], &next_q, sizeof(next_q))) any_wrote = true;
    }
    return any_wrote;
}

// =========================================================================
// External Hitbox Expansion Manager (Ported from jni/Main.cpp::ApplyHitboxSize)
//   - Layer 4: hb_safe_cap clamps mHead/mBody to 1.45x unless the user opts out
// =========================================================================
struct PawnBoundBackup {
    bool captured = false;
    float melee_r = 0.0f;
    float bx = 0.0f, by = 0.0f, bz = 0.0f;
};

struct ColliderBoxBackup {
    bool captured = false;
    uint16_t hit_group = 0;
    float bx = 0.0f, by = 0.0f, bz = 0.0f;
};

struct ExternalHitboxState {
    uint64_t last_match_game = 0;
    float last_m_head = 1.0f;
    float last_m_body = 1.0f;
    bool was_active = false;
    int scaled_pawns = 0;
    int scaled_colliders = 0;
    std::chrono::steady_clock::time_point last_apply_tp{};
    std::unordered_map<uint64_t, PawnBoundBackup> pawn_map;
    std::unordered_map<uint64_t, ColliderBoxBackup> col_map;

    bool HasBackups() const { return was_active || !pawn_map.empty() || !col_map.empty(); }

    void ClearLocalMaps() {
        pawn_map.clear();
        col_map.clear();
        last_m_head = 1.0f;
        last_m_body = 1.0f;
        was_active = false;
        scaled_pawns = 0;
        scaled_colliders = 0;
    }

    void RestoreAll(const byte_mem::Client& cli, const RuntimeCodmOffsets& co) {
        if (!HasBackups()) return;
        if (cli.IsOpen() && cli.TargetPid() > 0) {
            for (const auto& kv : pawn_map) {
                const uint64_t pawn = kv.first;
                const auto& pb = kv.second;
                if (!pb.captured || !byte_mem::Client::IsLikelyUserPtr(pawn)) continue;
                if (pb.melee_r > 0.01f && pb.melee_r < 25.0f) {
                    cli.WriteRaw(pawn + co.pawn_melee_radius, &pb.melee_r, sizeof(float));
                }
                if (pb.bx > 0.01f && pb.bx < 25.0f) cli.WriteRaw(pawn + co.pawn_bounds_x, &pb.bx, sizeof(float));
                if (pb.by > 0.01f && pb.by < 25.0f) cli.WriteRaw(pawn + co.pawn_bounds_y, &pb.by, sizeof(float));
                if (pb.bz > 0.01f && pb.bz < 25.0f) cli.WriteRaw(pawn + co.pawn_bounds_z, &pb.bz, sizeof(float));
            }
            for (const auto& kv : col_map) {
                const uint64_t ac = kv.first;
                const auto& cb = kv.second;
                if (!cb.captured || !byte_mem::Client::IsLikelyUserPtr(ac)) continue;
                if (cb.bx > 0.001f && cb.bx < 20.0f) cli.WriteRaw(ac + co.collider_box_x, &cb.bx, sizeof(float));
                if (cb.by > 0.001f && cb.by < 20.0f) cli.WriteRaw(ac + co.collider_box_y, &cb.by, sizeof(float));
                if (cb.bz > 0.001f && cb.bz < 20.0f) cli.WriteRaw(ac + co.collider_box_z, &cb.bz, sizeof(float));
            }
        }
        ClearLocalMaps();
    }

    void Tick(const byte_mem::Client& cli, const RuntimeCodmOffsets& co, const OverlayConfig& cfg,
              uint64_t match_game, uint64_t local_pawn, const std::vector<uint64_t>& enemy_pawns) {
        float mHead = cfg.hb_enabled ? std::clamp(1.0f + std::max(0.0f, cfg.hb_head), 1.0f, 15.0f) : 1.0f;
        float mBody = cfg.hb_enabled ? std::clamp(1.0f + std::max(0.0f, cfg.hb_body), 1.0f, 15.0f) : 1.0f;
        /* Layer 4: Safe Cap clamps both to 1.45x unless the user explicitly turned it off. */
        if (cfg.hb_safe_cap) {
            mHead = std::min(mHead, 1.45f);
            mBody = std::min(mBody, 1.45f);
        }
        const bool all_vanilla = (!cfg.hb_enabled) || (mHead <= 1.001f && mBody <= 1.001f);

        if (!byte_mem::Client::IsLikelyUserPtr(match_game)) {
            if (HasBackups()) ClearLocalMaps();
            last_match_game = 0;
            return;
        }
        if (match_game != last_match_game) {
            ClearLocalMaps();
            last_match_game = match_game;
        }

        if (all_vanilla) {
            if (HasBackups()) RestoreAll(cli, co);
            return;
        }

        const auto now = std::chrono::steady_clock::now();
        const bool slider_changed = (std::fabs(mHead - last_m_head) > 0.001f) ||
                                    (std::fabs(mBody - last_m_body) > 0.001f) ||
                                    !was_active;
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_apply_tp).count();
        if (!slider_changed && elapsed_ms < 120) return;

        last_apply_tp = now;
        last_m_head = mHead;
        last_m_body = mBody;
        was_active = true;

        const float maxMult = std::max(mHead, mBody);
        int cur_pawns = 0;
        int cur_cols = 0;

        for (uint64_t pawn : enemy_pawns) {
            if (!byte_mem::Client::IsLikelyUserPtr(pawn)) continue;
            if (local_pawn != 0 && pawn == local_pawn) continue;

            uint8_t alive = 0;
            if (!cli.Read<uint8_t>(pawn + co.pawn_is_alive, alive) || alive == 0) continue;
            if (cfg.hb_skip_bots) {
                uint8_t is_bot = 0;
                if (cli.Read<uint8_t>(pawn + co.pawn_is_bot, is_bot) && is_bot != 0) continue;
            }

            auto& pb = pawn_map[pawn];
            if (!pb.captured) {
                float mr = 0.0f, bx = 0.0f, by = 0.0f, bz = 0.0f;
                cli.Read<float>(pawn + co.pawn_melee_radius, mr);
                cli.Read<float>(pawn + co.pawn_bounds_x, bx);
                cli.Read<float>(pawn + co.pawn_bounds_y, by);
                cli.Read<float>(pawn + co.pawn_bounds_z, bz);
                if (std::isfinite(mr) && std::isfinite(bx) && std::isfinite(by) && std::isfinite(bz)) {
                    pb.melee_r = mr; pb.bx = bx; pb.by = by; pb.bz = bz;
                    pb.captured = true;
                }
            }
            if (pb.captured) {
                bool touched = false;
                if (pb.melee_r > 0.05f && pb.melee_r < 25.0f) {
                    const float nv = pb.melee_r * maxMult;
                    if (cli.WriteRaw(pawn + co.pawn_melee_radius, &nv, sizeof(float))) touched = true;
                }
                if (pb.bx > 0.05f && pb.bx < 25.0f) {
                    const float nv = pb.bx * maxMult;
                    if (cli.WriteRaw(pawn + co.pawn_bounds_x, &nv, sizeof(float))) touched = true;
                }
                if (pb.by > 0.05f && pb.by < 25.0f) {
                    const float nv = pb.by * maxMult;
                    if (cli.WriteRaw(pawn + co.pawn_bounds_y, &nv, sizeof(float))) touched = true;
                }
                if (pb.bz > 0.05f && pb.bz < 25.0f) {
                    const float nv = pb.bz * maxMult;
                    if (cli.WriteRaw(pawn + co.pawn_bounds_z, &nv, sizeof(float))) touched = true;
                }
                if (touched) ++cur_pawns;
            }

            uint64_t col_items = 0;
            int32_t col_cnt = 0;
            auto try_col_list = [&](uint64_t list_off) -> bool {
                uint64_t lp = 0;
                if (!cli.Read<uint64_t>(pawn + list_off, lp)) return false;
                lp = byte_mem::Client::UntagUserPtr(lp);
                if (!byte_mem::Client::IsLikelyUserPtr(lp)) return false;
                uint64_t it = 0; int32_t cnt = 0;
                cli.Read<uint64_t>(lp + 0x10ULL, it);
                cli.Read<int32_t>(lp + 0x18ULL, cnt);
                it = byte_mem::Client::UntagUserPtr(it);
                if (!byte_mem::Client::IsLikelyUserPtr(it) || cnt <= 0 || cnt > 32) return false;
                col_items = it; col_cnt = cnt;
                return true;
            };
            if (!try_col_list(co.pawn_collider_list)) {
                if (co.pawn_collider_list == codm::kPawnColliderList || !try_col_list(codm::kPawnColliderList)) continue;
            }

            uint64_t cols[32]{};
            if (!cli.ReadRaw(col_items + 0x20ULL, cols, static_cast<uint32_t>(col_cnt * 8))) continue;
            for (int j = 0; j < col_cnt; ++j) {
                const uint64_t ac = byte_mem::Client::UntagUserPtr(cols[j]);
                if (!byte_mem::Client::IsLikelyUserPtr(ac)) continue;

                auto& cb = col_map[ac];
                if (!cb.captured) {
                    uint16_t hg = 0;
                    float bx = 0.0f, by = 0.0f, bz = 0.0f;
                    cli.Read<uint16_t>(ac + co.collider_hit_group, hg);
                    cli.Read<float>(ac + co.collider_box_x, bx);
                    cli.Read<float>(ac + co.collider_box_y, by);
                    cli.Read<float>(ac + co.collider_box_z, bz);
                    if (!std::isfinite(bx) || !std::isfinite(by) || !std::isfinite(bz)) continue;
                    cb.hit_group = hg; cb.bx = bx; cb.by = by; cb.bz = bz;
                    cb.captured = true;
                }

                const float mult = (cb.hit_group == 1U || cb.hit_group == 2U) ? mHead : mBody;
                bool wrote_col = false;
                if (cb.bx > 0.001f && cb.bx < 20.0f) {
                    const float nv = cb.bx * mult;
                    if (cli.WriteRaw(ac + co.collider_box_x, &nv, sizeof(float))) wrote_col = true;
                }
                if (cb.by > 0.001f && cb.by < 20.0f) {
                    const float nv = cb.by * mult;
                    if (cli.WriteRaw(ac + co.collider_box_y, &nv, sizeof(float))) wrote_col = true;
                }
                if (cb.bz > 0.001f && cb.bz < 20.0f) {
                    const float nv = cb.bz * mult;
                    if (cli.WriteRaw(ac + co.collider_box_z, &nv, sizeof(float))) wrote_col = true;
                }
                if (wrote_col) ++cur_cols;
            }
        }

        scaled_pawns = cur_pawns;
        scaled_colliders = cur_cols;
    }
};

// =========================================================================
// Kernel Memory Reader Thread (~100 Hz, True Zero-Background Idle when All OFF!)
// =========================================================================
static void ReaderThreadMain() {
    prctl(PR_SET_NAME, "Binder:2", 0, 0, 0);
    byte_mem::Client cli;
    if (!cli.Open(g_eng.dev_path)) {
        const std::string fb = DC_STR("/dev/diag_ipc0");
        if (!cli.Open(fb)) return;
    }

    /*
     * Layer 4: publish a dup'd fd once for the render thread's cam_cli to AdoptFd.
     */
    if (cli.IsOpen()) {
        const int shared = cli.DupFd();
        if (shared >= 0) {
            const int prev = g_eng.shared_drv_fd.exchange(shared, std::memory_order_acq_rel);
            if (prev >= 0) ::close(prev);
        }
    }
    if (cli.IsOpen() && cli.IsSealed()) {
        g_eng.hook_sealed.store(true, std::memory_order_release);
    }

    RuntimeCodmOffsets co = LoadCodmOffsetsIni(kCodmOffsetsIniPath().c_str());
    LoadSkillMapFromFile();
    g_eng.active_vp_off.store(co.native_cam_vp_off, std::memory_order_relaxed);
    if (co.ini_loaded) SetToast("Profile loaded");

    int32_t cached_pid = -1;
    std::string cached_pkg;
    uint64_t cached_unity = 0;
    int pid_tick = 0;
    bool was_idle = false;
    auto last_telem_tp = std::chrono::steady_clock::now();
    uint64_t cached_tr_klass = 0;
    int cached_col_tr_off = -1;
    struct PawnVelTrack {
        byte_mem::Vec3 pos{};
        byte_mem::Vec3 vel{};
        std::chrono::steady_clock::time_point tp{};
        uint32_t last_seen = 0;
    };
    std::unordered_map<uint64_t, PawnVelTrack> vel_map;
    uint32_t frame_seq = 0;
    ExternalHitboxState hb_state{};
    NativeAimAssistState aa_state{};

    while (g_eng.running.load(std::memory_order_relaxed)) {
        const auto loop_start = std::chrono::steady_clock::now();
        ++frame_seq;
        OverlayConfig cfg{};
        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
        g_eng.touch_rot_override.store(cfg.touch_rot_override, std::memory_order_relaxed);

        if (g_eng.seal_hook_req.exchange(false, std::memory_order_acq_rel)) {
            if (cli.IsOpen() && cli.SealHandshake()) {
                g_eng.hook_sealed.store(true, std::memory_order_release);
                SetToast("Kernel hook sealed", 2400);
            } else {
                SetToast("Seal failed (no active fd?)", 2400);
            }
        }

        if (g_eng.reload_ini_req.exchange(false, std::memory_order_acq_rel)) {
            co = LoadCodmOffsetsIni(kCodmOffsetsIniPath().c_str());
            g_eng.active_vp_off.store(co.native_cam_vp_off, std::memory_order_relaxed);
            LoadSkillMapFromFile();
            SetToast(co.ini_loaded ? "Reloaded profile + map" : "Reloaded map (defaults)");
        }

        const bool dump_req = g_eng.dump_probe_req.load(std::memory_order_relaxed);
        const bool want_read = cfg.esp_enabled || cfg.radar_enabled || cfg.esp_threat_warn || cfg.hb_enabled || hb_state.HasBackups() || cfg.aa_native_enabled || aa_state.patched || cfg.aim_lock_enabled || dump_req;
        const bool want_telem = cfg.menu_open && (cfg.active_page == 0 || cfg.active_page == 2);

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
                    g_eng.reload_ini_req.load(std::memory_order_relaxed) ||
                    g_eng.seal_hook_req.load(std::memory_order_relaxed)) break;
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
                cached_tr_klass = 0;
                cached_col_tr_off = -1;
                vel_map.clear();
                hb_state.ClearLocalMaps();
                aa_state.ClearForDeadProcess();
            }
            if (cached_pid > 0) {
                cli.SetTargetPid(cached_pid);
                uint64_t base = 0, sz = 0;
                const std::string mod_unity = DC_STR("libunity.so");
                if (cli.GetModuleBase(mod_unity.c_str(), base, sz) && base != 0) cached_unity = base;
            }
        }

        WorldSnapshot ws{};
        ws.codm_pid = cached_pid;
        ws.pkg_name = cached_pkg;
        ws.unity_base = cached_unity;
        ws.ini_loaded = co.ini_loaded;
        ws.ini_ver = co.game_ver;

        if (cached_pid <= 0 || cached_unity == 0) {
            ws.status = "Waiting for target...";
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
                                if (cfg.hb_enabled || hb_state.HasBackups()) {
                                    std::vector<uint64_t> hb_pawns;
                                    hb_pawns.reserve(static_cast<size_t>(n));
                                    for (int hi = 0; hi < n; ++hi) hb_pawns.push_back(byte_mem::Client::UntagUserPtr(pawns[static_cast<size_t>(hi)]));
                                    hb_state.Tick(cli, co, cfg, ws.match_game, ws.local_pawn, hb_pawns);
                                }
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

                                    uint64_t head_tr_obj = 0;
                                    bool head_ok = ReadPawnFieldTransform(cli, pawn, co.pawn_head_bone, co, es.head, &head_tr_obj);
                                    bool root_ok = ReadPawnFieldTransform(cli, pawn, co.pawn_mesh, co, es.root);
                                    if (cached_tr_klass == 0 && head_ok && byte_mem::Client::IsLikelyUserPtr(head_tr_obj)) {
                                        uint64_t tk = 0;
                                        if (cli.Read<uint64_t>(head_tr_obj, tk)) {
                                            tk = byte_mem::Client::UntagUserPtr(tk);
                                            if (byte_mem::Client::IsLikelyUserPtr(tk)) cached_tr_klass = tk;
                                        }
                                    }
                                    if (!head_ok) head_ok = ReadPawnFieldTransform(cli, pawn, co.pawn_neck_bone, co, es.head);
                                    if (!root_ok) root_ok = ReadPawnFieldTransform(cli, pawn, co.pawn_hips_bone, co, es.root);
                                    if (!head_ok && !root_ok) { ++ws.drop_pos; continue; }
                                    if (!head_ok) es.head = { es.root.x, es.root.y + 1.65f, es.root.z };
                                    if (!root_ok) es.root = { es.head.x, es.head.y - 1.65f, es.head.z };
                                    if (std::fabs(es.head.y - es.root.y) < 0.25f || std::fabs(es.head.y - es.root.y) > 2.6f) {
                                        es.root = { es.head.x, es.head.y - 1.55f, es.head.z };
                                    }

                                    {
                                        auto& vt = vel_map[pawn];
                                        if (vt.last_seen != 0 && (frame_seq - vt.last_seen) <= 8U) {
                                            const float dt = std::chrono::duration<float>(loop_start - vt.tp).count();
                                            if (dt >= 0.004f && dt <= 0.15f) {
                                                const float vx = (es.root.x - vt.pos.x) / dt;
                                                const float vy = (es.root.y - vt.pos.y) / dt;
                                                const float vz = (es.root.z - vt.pos.z) / dt;
                                                const float spd = std::sqrt(vx * vx + vy * vy + vz * vz);
                                                if (std::isfinite(spd) && spd <= 16.0f) {
                                                    vt.vel.x = vt.vel.x * 0.45f + vx * 0.55f;
                                                    vt.vel.y = vt.vel.y * 0.45f + vy * 0.55f;
                                                    vt.vel.z = vt.vel.z * 0.45f + vz * 0.55f;
                                                } else {
                                                    vt.vel = {};
                                                }
                                            }
                                        } else {
                                            vt.vel = {};
                                        }
                                        vt.pos = es.root;
                                        vt.tp  = loop_start;
                                        vt.last_seen = frame_seq;
                                        es.vel = vt.vel;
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

                                    if (cfg.esp_skeleton && es.dist <= 200.0f) {
                                        byte_mem::Vec3 neck{}, spine{}, hips{};
                                        const bool ok_neck  = ReadPawnFieldTransform(cli, pawn, co.pawn_neck_bone, co, neck) && Vec3Dist(neck, es.head) < 0.7f;
                                        const bool ok_spine = ReadPawnFieldTransform(cli, pawn, co.pawn_spine_bone, co, spine) && Vec3Dist(spine, es.head) < 1.2f;
                                        const bool ok_hips  = ReadPawnFieldTransform(cli, pawn, co.pawn_hips_bone, co, hips) && Vec3Dist(hips, es.head) < 1.5f;

                                        if (BuildFull16BoneSkeleton(cli, pawn, cached_tr_klass, es.head,
                                                                    neck, ok_neck, spine, ok_spine, hips, ok_hips,
                                                                    co, cached_col_tr_off, es)) {
                                            ++ws.skel_16_cnt;
                                        } else {
                                            byte_mem::Vec3 l_ank{}, r_ank{};
                                            const bool ok_la = ReadPawnFieldTransform(cli, pawn, co.pawn_left_ankle_bone, co, l_ank) && Vec3Dist(l_ank, es.root) < 1.2f;
                                            const bool ok_ra = ReadPawnFieldTransform(cli, pawn, co.pawn_right_ankle_bone, co, r_ank) && Vec3Dist(r_ank, es.root) < 1.2f;
                                            auto add_seg = [&](const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
                                                if (es.skel_cnt < kMaxSkelSegs) es.skel[es.skel_cnt++] = BoneSeg3D{ a, b };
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
                                    }

                                    ws.enemies.push_back(std::move(es));
                                }
                            }
                        }
                    }
                }
            }
        }

        if ((frame_seq & 63U) == 0U && vel_map.size() > 64U) {
            for (auto it = vel_map.begin(); it != vel_map.end(); ) {
                if (frame_seq - it->second.last_seen > 60U) it = vel_map.erase(it);
                else ++it;
            }
        }
        if (!byte_mem::Client::IsLikelyUserPtr(ws.match_game) && hb_state.HasBackups()) {
            hb_state.ClearLocalMaps();
            hb_state.last_match_game = 0;
        } else if ((!cfg.hb_enabled || (cfg.hb_head <= 0.001f && cfg.hb_body <= 0.001f)) && hb_state.HasBackups()) {
            hb_state.RestoreAll(cli, co);
        }
        aa_state.Tick(cli, co, cfg, cached_pid, cached_unity);
        bool cur_touching = false;
        if (cfg.aim_lock_enabled && cfg.aim_touch_only) {
            std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
            cur_touching = g_eng.touch_active;
        }
        ws.aim_lock_locked  = TickSoftAimlock(cli, co, cfg, ws, cur_touching);
        ws.aa_native_active = aa_state.patched;
        ws.drv_has_cow      = (aa_state.drv_has_cow == 1);
        ws.aa_patched_rva   = aa_state.patched_rva;
        ws.aa_diag          = aa_state.diag;
        ws.hb_active        = hb_state.was_active;
        ws.hb_pawns         = hb_state.scaled_pawns;
        ws.hb_colliders     = hb_state.scaled_colliders;
        ws.snap_tp = std::chrono::steady_clock::now();
        if (g_eng.dump_probe_req.exchange(false)) DumpCodmLiveProbe(ws);
        { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(ws); }

        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - loop_start).count();
        if (elapsed < 10) std::this_thread::sleep_for(std::chrono::milliseconds(10 - elapsed));
    }
    if (aa_state.patched) aa_state.Restore(cli);
    if (hb_state.HasBackups()) hb_state.RestoreAll(cli, co);
}

// =========================================================================
// StudioUI Styling & Drawing Helpers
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
// jni.zip DrawESP.h Visuals Port — Classic & Ghibli ESP + 4D Arrows + Mini-Radar
// =========================================================================
struct ClipPt4 { float x, y, w; };

static inline ClipPt4 TransformToClip4(const float m[16], const byte_mem::Vec3& p) {
    return ClipPt4{
        m[0] * p.x + m[4] * p.y + m[8]  * p.z + m[12],
        m[1] * p.x + m[5] * p.y + m[9]  * p.z + m[13],
        m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15]
    };
}

static inline ImU32 EspSetAlpha(ImU32 col, int alpha) {
    return (col & 0x00FFFFFFu) | (static_cast<ImU32>(std::clamp(alpha, 0, 255)) << 24);
}

static inline ImU32 EspTintLight(ImU32 col, float blendToWhite, int alpha = 255) {
    const int r = static_cast<int>(col & 0xFFu);
    const int g = static_cast<int>((col >> 8) & 0xFFu);
    const int b = static_cast<int>((col >> 16) & 0xFFu);
    const float t = std::clamp(blendToWhite, 0.0f, 1.0f);
    const int nr = std::clamp(static_cast<int>(std::lround(r + (255 - r) * t)), 0, 255);
    const int ng = std::clamp(static_cast<int>(std::lround(g + (255 - g) * t)), 0, 255);
    const int nb = std::clamp(static_cast<int>(std::lround(b + (255 - b) * t)), 0, 255);
    return IM_COL32(nr, ng, nb, std::clamp(alpha, 0, 255));
}

static inline ImU32 EspTintDark(ImU32 col, float factor, int alpha = 255) {
    const int r = static_cast<int>(col & 0xFFu);
    const int g = static_cast<int>((col >> 8) & 0xFFu);
    const int b = static_cast<int>((col >> 16) & 0xFFu);
    const float f = std::clamp(factor, 0.0f, 1.0f);
    return IM_COL32(static_cast<int>(r * f), static_cast<int>(g * f), static_cast<int>(b * f), std::clamp(alpha, 0, 255));
}

static inline ImU32 PlayerPresetColor(int id) {
    switch (std::clamp(id, 0, 4)) {
        case 0: return IM_COL32(76, 166, 255, 255);
        case 1: return IM_COL32(255, 76, 86, 255);
        case 2: return IM_COL32(246, 118, 178, 255);
        case 3: return IM_COL32(252, 198, 66, 255);
        default:return IM_COL32(246, 250, 255, 255);
    }
}

static inline ImU32 BotPresetColor(int id) {
    switch (std::clamp(id, 0, 3)) {
        case 0: return IM_COL32(66, 224, 138, 255);
        case 1: return IM_COL32(78, 214, 255, 255);
        case 2: return IM_COL32(248, 176, 62, 255);
        default:return IM_COL32(186, 152, 255, 255);
    }
}

static void DrawEspEllipseFilled(ImDrawList* draw, ImVec2 center, float rx, float ry, ImU32 col, int segs = 18) {
    if (!draw || rx <= 0.2f || ry <= 0.2f) return;
    if (segs > 32) segs = 32;
    ImVec2 pts[32];
    const float step = 6.28318530718f / static_cast<float>(segs);
    for (int i = 0; i < segs; ++i) {
        const float a = step * static_cast<float>(i);
        pts[i] = ImVec2(center.x + std::cos(a) * rx, center.y + std::sin(a) * ry);
    }
    draw->AddConvexPolyFilled(pts, segs, col);
}

static void DrawGhibliVerticalKana(ImDrawList* draw, float cx, float topY, float botY, ImU32 col) {
    const float availH = std::max(14.0f, botY - topY);
    const float step = availH / 7.0f;
    const float r = std::clamp(step * 0.34f, 1.4f, 2.8f);
    const float th = std::clamp(r * 0.52f, 0.9f, 1.35f);
    for (int i = 0; i < 7; ++i) {
        const float cy = topY + step * (static_cast<float>(i) + 0.5f);
        switch (i) {
            case 0:
                draw->AddLine(ImVec2(cx - r * 0.35f, cy - r), ImVec2(cx - r * 0.15f, cy + r * 0.15f), col, th);
                draw->AddLine(ImVec2(cx + r * 0.70f, cy - r * 0.35f), ImVec2(cx - r * 0.45f, cy + r * 0.35f), col, th);
                draw->AddLine(ImVec2(cx - r * 0.45f, cy + r * 0.35f), ImVec2(cx + r * 0.75f, cy + r * 0.85f), col, th);
                break;
            case 1:
                draw->AddLine(ImVec2(cx - r * 0.80f, cy - r * 0.55f), ImVec2(cx + r * 0.15f, cy - r * 0.55f), col, th);
                draw->AddLine(ImVec2(cx - r * 0.35f, cy - r), ImVec2(cx - r * 0.60f, cy + r * 0.65f), col, th);
                draw->AddLine(ImVec2(cx + r * 0.35f, cy - r * 0.70f), ImVec2(cx + r * 0.80f, cy - r * 0.25f), col, th);
                draw->AddCircle(ImVec2(cx + r * 0.25f, cy + r * 0.48f), r * 0.42f, col, 10, th);
                break;
            case 2:
                draw->AddLine(ImVec2(cx - r * 0.48f, cy - r * 0.80f), ImVec2(cx - r * 0.48f, cy + r * 0.25f), col, th);
                draw->AddLine(ImVec2(cx + r * 0.45f, cy - r * 0.90f), ImVec2(cx + r * 0.45f, cy + r * 0.45f), col, th);
                draw->AddLine(ImVec2(cx + r * 0.45f, cy + r * 0.45f), ImVec2(cx - r * 0.15f, cy + r * 0.95f), col, th);
                break;
            case 3:
                draw->AddCircle(ImVec2(cx, cy + r * 0.05f), r * 0.75f, col, 12, th);
                draw->AddLine(ImVec2(cx + r * 0.10f, cy - r * 0.70f), ImVec2(cx - r * 0.45f, cy + r * 0.55f), col, th);
                break;
            case 4:
            case 5:
                draw->AddLine(ImVec2(cx - r * 0.25f, cy - r), ImVec2(cx - r * 0.25f, cy + r), col, th);
                draw->AddLine(ImVec2(cx - r * 0.20f, cy - r * 0.10f), ImVec2(cx + r * 0.75f, cy + r * 0.35f), col, th);
                break;
            default:
                draw->AddRect(ImVec2(cx - r * 0.68f, cy - r * 0.62f),
                              ImVec2(cx + r * 0.68f, cy + r * 0.62f), col, 0.5f, 0, th);
                break;
        }
    }
}

static void DrawGhibliNoFaceMask(ImDrawList* draw, ImVec2 center, float rx, float ry, ImU32 maskCol, ImU32 inkCol) {
    DrawEspEllipseFilled(draw, ImVec2(center.x, center.y + ry * 0.22f), rx * 1.42f, ry * 1.18f, inkCol, 16);
    DrawEspEllipseFilled(draw, center, rx, ry, maskCol, 20);
    const float markDX = rx * 0.42f;
    const float topY0 = center.y - ry * 0.64f, topY1 = center.y - ry * 0.28f;
    for (int side = -1; side <= 1; side += 2) {
        const float mx = center.x + static_cast<float>(side) * markDX;
        draw->AddTriangleFilled(ImVec2(mx, topY0), ImVec2(mx - rx * 0.14f, topY1), ImVec2(mx + rx * 0.14f, topY1), inkCol);
    }
    const float eyeY = center.y - ry * 0.08f;
    DrawEspEllipseFilled(draw, ImVec2(center.x - markDX, eyeY), rx * 0.24f, ry * 0.095f, inkCol, 12);
    DrawEspEllipseFilled(draw, ImVec2(center.x + markDX, eyeY), rx * 0.24f, ry * 0.095f, inkCol, 12);
    const float botY0 = center.y + ry * 0.12f, botY1 = center.y + ry * 0.64f;
    for (int side = -1; side <= 1; side += 2) {
        const float mx = center.x + static_cast<float>(side) * markDX;
        draw->AddTriangleFilled(ImVec2(mx - rx * 0.15f, botY0), ImVec2(mx + rx * 0.15f, botY0), ImVec2(mx, botY1), inkCol);
    }
    DrawEspEllipseFilled(draw, ImVec2(center.x, center.y + ry * 0.66f), rx * 0.26f, ry * 0.09f, inkCol, 12);
}

static void DrawGhibliNameplate(ImDrawList* draw, float anchorCenterX, float headTopY,
                                const char* nameTxt, const char* distTxt, bool showDist,
                                bool showHealth, int curHp, ImU32 espCol, float uiScale) {
    const float namePx = 17.5f * uiScale;
    const float distPx = 14.5f * uiScale;
    const ImVec2 nameSz = CalcTextSz(nameTxt, namePx, true);
    const ImVec2 distSz = showDist ? CalcTextSz(distTxt, distPx, false) : ImVec2(0.0f, 0.0f);

    const float scrollW = 14.5f * uiScale;
    const float padL    = 10.0f * uiScale;
    const float gapND   = showDist ? (6.0f * uiScale) : 0.0f;
    const float maskW   = 25.0f * uiScale;
    const float hpExtra = showHealth ? (7.0f * uiScale) : 0.0f;

    const float textRowW = nameSz.x + distSz.x + gapND;
    const float textRowH = std::max(nameSz.y, distSz.y);

    const float mainW  = std::max(84.0f * uiScale, padL + textRowW + 8.0f * uiScale + maskW);
    const float mainH  = std::max(27.0f * uiScale, textRowH + 8.0f * uiScale + hpExtra);
    const float totalW = scrollW + mainW;
    const float dropH  = 5.5f * uiScale;

    const float boxX  = anchorCenterX - totalW * 0.5f;
    const float boxY  = headTopY - mainH - dropH - 5.0f * uiScale;
    const float mainX = boxX + scrollW;
    const float mainR = mainX + mainW;
    const float mainB = boxY + mainH;

    const ImU32 inkBg    = IM_COL32(10, 10, 14, 224);
    const ImU32 solidInk = IM_COL32(10, 10, 14, 255);
    const float borderTh = 1.45f;

    draw->AddRectFilled(ImVec2(mainX, boxY), ImVec2(mainR, mainB), inkBg, 5.5f * uiScale, ImDrawFlags_RoundCornersAll);
    draw->AddRectFilled(ImVec2(mainR - maskW - 6.0f * uiScale, mainB - 5.0f * uiScale),
                        ImVec2(mainR, mainB + 2.5f * uiScale), inkBg, 4.5f * uiScale, ImDrawFlags_RoundCornersBottomRight);
    draw->AddRect(ImVec2(mainX, boxY), ImVec2(mainR, mainB), espCol, 5.5f * uiScale, ImDrawFlags_RoundCornersAll, borderTh);

    const float scrB = mainB + dropH;
    draw->AddRectFilled(ImVec2(boxX, boxY), ImVec2(mainX, scrB), inkBg, 3.8f * uiScale, ImDrawFlags_RoundCornersAll);
    draw->AddRect(ImVec2(boxX, boxY), ImVec2(mainX, scrB), espCol, 3.8f * uiScale, ImDrawFlags_RoundCornersAll, borderTh);
    DrawGhibliVerticalKana(draw, boxX + scrollW * 0.5f, boxY + 2.5f * uiScale, scrB - 2.5f * uiScale, espCol);

    {
        const float clBaseY = scrB - 0.8f * uiScale;
        const float clX0 = mainX - 1.0f * uiScale;
        const float clX1 = std::min(mainX + 34.0f * uiScale, mainR - maskW - 8.0f * uiScale);
        if (clX1 > clX0 + 10.0f * uiScale) {
            const float cxMid = clX0 + (clX1 - clX0) * 0.48f;
            draw->AddLine(ImVec2(clX0, clBaseY), ImVec2(clX1 + 4.0f * uiScale, clBaseY), espCol, 1.35f);
            DrawEspEllipseFilled(draw, ImVec2(cxMid - 5.5f * uiScale, clBaseY - 2.0f * uiScale), 5.2f * uiScale, 2.5f * uiScale, espCol, 12);
            DrawEspEllipseFilled(draw, ImVec2(cxMid,                   clBaseY - 3.6f * uiScale), 5.6f * uiScale, 3.8f * uiScale, espCol, 14);
            DrawEspEllipseFilled(draw, ImVec2(cxMid + 5.8f * uiScale, clBaseY - 1.8f * uiScale), 4.8f * uiScale, 2.3f * uiScale, espCol, 12);
            draw->AddRectFilled(ImVec2(cxMid - 9.5f * uiScale, clBaseY - 1.6f * uiScale),
                                ImVec2(cxMid + 9.5f * uiScale, clBaseY + 0.4f * uiScale), espCol, 0.8f);
        }
    }

    {
        const float maskAreaH = mainH - (showHealth ? 3.5f * uiScale : 0.0f);
        const float ry = std::clamp(maskAreaH * 0.34f, 6.8f * uiScale, 10.5f * uiScale);
        const float rx = ry * 0.62f;
        DrawGhibliNoFaceMask(draw, ImVec2(mainR - maskW * 0.52f, boxY + maskAreaH * 0.48f), rx, ry, espCol, solidInk);
    }

    {
        const float crX = mainR - maskW - 1.0f * uiScale;
        const float crY = mainB + 1.2f * uiScale;
        draw->AddTriangleFilled(ImVec2(crX - 18.0f * uiScale, crY - 0.6f * uiScale),
                                ImVec2(crX - 3.0f * uiScale,  crY - 2.8f * uiScale),
                                ImVec2(crX - 2.0f * uiScale,  crY + 1.0f * uiScale), espCol);
        draw->AddTriangleFilled(ImVec2(crX + 19.0f * uiScale, crY + 2.4f * uiScale),
                                ImVec2(crX + 4.0f * uiScale,  crY + 0.2f * uiScale),
                                ImVec2(crX + 3.0f * uiScale,  crY + 3.8f * uiScale), espCol);
        DrawEspEllipseFilled(draw, ImVec2(crX - 4.5f * uiScale, crY - 2.4f * uiScale), 6.2f * uiScale, 4.2f * uiScale, espCol, 14);
        DrawEspEllipseFilled(draw, ImVec2(crX + 3.2f * uiScale, crY - 0.6f * uiScale), 5.6f * uiScale, 3.6f * uiScale, espCol, 14);
        DrawEspEllipseFilled(draw, ImVec2(crX + 1.0f * uiScale, crY + 2.6f * uiScale), 6.8f * uiScale, 2.8f * uiScale, espCol, 14);
        const ImVec2 swirl1[5] = {
            ImVec2(crX - 7.0f * uiScale, crY - 2.6f * uiScale), ImVec2(crX - 4.8f * uiScale, crY - 4.2f * uiScale),
            ImVec2(crX - 2.6f * uiScale, crY - 2.8f * uiScale), ImVec2(crX - 3.6f * uiScale, crY - 1.2f * uiScale),
            ImVec2(crX - 5.2f * uiScale, crY - 1.8f * uiScale)
        };
        const ImVec2 swirl2[4] = {
            ImVec2(crX + 1.6f * uiScale, crY - 1.2f * uiScale), ImVec2(crX + 4.4f * uiScale, crY - 1.4f * uiScale),
            ImVec2(crX + 5.2f * uiScale, crY + 0.6f * uiScale), ImVec2(crX + 2.8f * uiScale, crY + 1.2f * uiScale)
        };
        draw->AddPolyline(swirl1, 5, solidInk, 0, 1.15f);
        draw->AddPolyline(swirl2, 4, solidInk, 0, 1.10f);
    }

    const float textZoneL = mainX + padL;
    const float textZoneR = mainR - maskW - 4.0f * uiScale;
    const float textZoneW = std::max(12.0f, textZoneR - textZoneL);
    const float textStartX = textZoneL + std::max(0.0f, (textZoneW - textRowW) * 0.5f);
    const float contentH = mainH - hpExtra;
    const float nameY = boxY + (contentH - nameSz.y) * 0.5f;
    DrawOutlinedText(draw, ImVec2(textStartX, nameY), namePx, espCol, nameTxt, true);
    if (showDist) {
        const float distX = textStartX + nameSz.x + gapND;
        const float distY = boxY + (contentH - distSz.y) * 0.5f;
        DrawOutlinedText(draw, ImVec2(distX, distY), distPx, IM_COL32(238, 240, 246, 248), distTxt, false);
    }

    if (showHealth) {
        const float barL = mainX + 8.0f * uiScale;
        const float barR = mainR - maskW - 6.0f * uiScale;
        const float barW = std::max(16.0f, barR - barL);
        const float barY = mainB - 5.5f * uiScale;
        const float hpFrac = std::clamp(static_cast<float>(curHp) / 100.0f, 0.0f, 1.0f);
        const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                    std::min(510 * curHp / 100, 255), 40, 255);
        draw->AddRectFilled(ImVec2(barL, barY), ImVec2(barL + barW, barY + 3.2f * uiScale), IM_COL32(34, 34, 42, 235), 1.6f);
        draw->AddRectFilled(ImVec2(barL, barY), ImVec2(barL + barW * hpFrac, barY + 3.2f * uiScale), hCol, 1.6f);
    }
}

static void DrawEspPetal(ImDrawList* draw, ImVec2 center, float len, float angleRad, ImU32 fillCol, ImU32 inkCol) {
    const float ca = std::cos(angleRad), sa = std::sin(angleRad);
    const float px = -sa, py = ca;
    const float w = len * 0.42f;
    ImVec2 pts[4] = {
        ImVec2(center.x - ca * len * 0.65f, center.y - sa * len * 0.65f),
        ImVec2(center.x + px * w,           center.y + py * w),
        ImVec2(center.x + ca * len * 0.72f, center.y + sa * len * 0.72f),
        ImVec2(center.x - px * w,           center.y - py * w)
    };
    draw->AddConvexPolyFilled(pts, 4, fillCol);
    draw->AddLine(pts[0], ImVec2(center.x - ca * len * 0.98f, center.y - sa * len * 0.98f), inkCol, 1.0f);
}

static void DrawGhibliKitsuneMask(ImDrawList* draw, ImVec2 c, float r, ImU32 espCol) {
    const ImU32 inkCol   = IM_COL32(12, 10, 16, 255);
    const ImU32 faceCol  = EspTintLight(espCol, 0.48f, 255);
    const ImU32 earInCol = EspTintDark(espCol, 0.78f, 245);
    for (int side = -1; side <= 1; side += 2) {
        const float s = static_cast<float>(side);
        ImVec2 earOut[3] = {
            ImVec2(c.x + s * r * 0.24f, c.y - r * 0.68f),
            ImVec2(c.x + s * r * 0.86f, c.y - r * 1.48f),
            ImVec2(c.x + s * r * 0.90f, c.y - r * 0.34f)
        };
        draw->AddTriangleFilled(earOut[0], earOut[1], earOut[2], faceCol);
        draw->AddPolyline(earOut, 3, inkCol, ImDrawFlags_Closed, 1.4f);
        ImVec2 earIn[3] = {
            ImVec2(c.x + s * r * 0.40f, c.y - r * 0.66f),
            ImVec2(c.x + s * r * 0.78f, c.y - r * 1.24f),
            ImVec2(c.x + s * r * 0.78f, c.y - r * 0.46f)
        };
        draw->AddTriangleFilled(earIn[0], earIn[1], earIn[2], earInCol);
    }
    ImVec2 maskPoly[8] = {
        ImVec2(c.x,             c.y - r * 0.74f), ImVec2(c.x + r * 0.86f, c.y - r * 0.40f),
        ImVec2(c.x + r * 0.94f, c.y + r * 0.14f), ImVec2(c.x + r * 0.44f, c.y + r * 0.74f),
        ImVec2(c.x,             c.y + r * 0.98f), ImVec2(c.x - r * 0.44f, c.y + r * 0.74f),
        ImVec2(c.x - r * 0.94f, c.y + r * 0.14f), ImVec2(c.x - r * 0.86f, c.y - r * 0.40f)
    };
    draw->AddConvexPolyFilled(maskPoly, 8, faceCol);
    draw->AddPolyline(maskPoly, 8, inkCol, ImDrawFlags_Closed, 1.5f);
    ImVec2 crest[4] = {
        ImVec2(c.x, c.y - r * 0.56f), ImVec2(c.x + r * 0.15f, c.y - r * 0.24f),
        ImVec2(c.x, c.y + r * 0.04f), ImVec2(c.x - r * 0.15f, c.y - r * 0.24f)
    };
    draw->AddConvexPolyFilled(crest, 4, espCol);
    const float eyeTh = std::clamp(r * 0.14f, 1.1f, 2.2f);
    for (int side = -1; side <= 1; side += 2) {
        const float s = static_cast<float>(side);
        ImVec2 eye[3] = {
            ImVec2(c.x + s * r * 0.24f, c.y + r * 0.14f),
            ImVec2(c.x + s * r * 0.54f, c.y - r * 0.02f),
            ImVec2(c.x + s * r * 0.78f, c.y - r * 0.20f)
        };
        draw->AddPolyline(eye, 3, inkCol, 0, eyeTh);
        draw->AddLine(ImVec2(c.x + s * r * 0.30f, c.y - r * 0.14f), ImVec2(c.x + s * r * 0.68f, c.y - r * 0.34f), espCol, std::max(1.0f, eyeTh * 0.65f));
        draw->AddLine(ImVec2(c.x + s * r * 0.44f, c.y + r * 0.38f), ImVec2(c.x + s * r * 0.76f, c.y + r * 0.24f), espCol, std::max(0.9f, eyeTh * 0.60f));
        draw->AddLine(ImVec2(c.x + s * r * 0.40f, c.y + r * 0.54f), ImVec2(c.x + s * r * 0.68f, c.y + r * 0.42f), espCol, std::max(0.85f, eyeTh * 0.55f));
    }
    draw->AddCircleFilled(ImVec2(c.x, c.y + r * 0.64f), std::max(1.1f, r * 0.10f), inkCol, 10);
}

static float DrawGhibliKitsuneBox(ImDrawList* draw, float x, float y, float bW, float bH,
                                  ImU32 col, float boxThick, float animTime) {
    const float midX = x + bW * 0.5f, right = x + bW, bot = y + bH;
    const ImU32 inkCol = IM_COL32(10, 10, 14, 245);
    const float maskR = std::clamp(bW * 0.23f, 6.2f, 18.5f);

    if (bW >= 22.0f && bH >= 32.0f) {
        const ImU32 mist   = EspSetAlpha(EspTintLight(col, 0.35f, 255), 108);
        const ImU32 mistHi = EspSetAlpha(EspTintLight(col, 0.60f, 255), 165);
        const float sw = std::clamp(bW * 0.20f, 5.0f, 16.0f);

        DrawEspEllipseFilled(draw, ImVec2(x - sw * 0.35f, y + sw * 0.15f), sw * 0.85f, sw * 0.42f, mist, 12);
        DrawEspEllipseFilled(draw, ImVec2(x + sw * 0.15f, y - sw * 0.38f), sw * 0.95f, sw * 0.36f, mist, 12);
        const ImVec2 wispTL[4] = { ImVec2(x - sw * 0.80f, y + sw * 0.45f), ImVec2(x - sw * 0.55f, y - sw * 0.25f),
                                   ImVec2(x + sw * 0.25f, y - sw * 0.55f), ImVec2(x + sw * 1.15f, y - sw * 0.32f) };
        draw->AddPolyline(wispTL, 4, mistHi, 0, 1.35f);

        DrawEspEllipseFilled(draw, ImVec2(right + sw * 0.38f, y + sw * 0.22f), sw * 0.82f, sw * 0.36f, mist, 12);
        const ImVec2 wispTR[4] = { ImVec2(right - sw * 0.65f, y - sw * 0.15f), ImVec2(right + sw * 0.35f, y - sw * 0.05f),
                                   ImVec2(right + sw * 0.95f, y + sw * 0.30f), ImVec2(right + sw * 0.18f, y + sw * 0.72f) };
        draw->AddPolyline(wispTR, 4, mistHi, 0, 1.30f);

        DrawEspEllipseFilled(draw, ImVec2(x - sw * 0.42f, bot - sw * 0.12f), sw * 0.92f, sw * 0.34f, mist, 12);
        const ImVec2 wispBL[4] = { ImVec2(x + sw * 0.55f, bot + sw * 0.38f), ImVec2(x - sw * 0.55f, bot + sw * 0.22f),
                                   ImVec2(x - sw * 0.95f, bot - sw * 0.18f), ImVec2(x - sw * 0.18f, bot - sw * 0.48f) };
        draw->AddPolyline(wispBL, 4, mistHi, 0, 1.30f);

        DrawEspEllipseFilled(draw, ImVec2(right + sw * 0.52f, bot - bH * 0.20f), sw * 0.90f, sw * 0.46f, mist, 14);
        DrawEspEllipseFilled(draw, ImVec2(right + sw * 0.28f, bot - bH * 0.08f), sw * 0.78f, sw * 0.36f, mist, 12);
        const ImVec2 wispBR[5] = { ImVec2(right - sw * 0.70f, bot - sw * 0.25f), ImVec2(right + sw * 0.40f, bot - bH * 0.08f),
                                   ImVec2(right + sw * 1.15f, bot - bH * 0.20f), ImVec2(right + sw * 0.85f, bot - bH * 0.34f),
                                   ImVec2(right + sw * 0.08f, bot - bH * 0.38f) };
        draw->AddPolyline(wispBR, 5, mistHi, 0, 1.40f);

        const float leafLen = std::clamp(bW * 0.14f, 4.0f, 10.5f);
        const ImU32 leafCol = EspSetAlpha(col, 225);
        const float bob1 = std::sin(animTime * 1.9f + x * 0.03f) * 2.0f;
        const float bob2 = std::cos(animTime * 1.6f + y * 0.03f) * 2.0f;
        DrawEspPetal(draw, ImVec2(x - sw * 0.82f,     y + bH * 0.33f + bob1), leafLen, -0.55f, leafCol, inkCol);
        DrawEspPetal(draw, ImVec2(x - sw * 0.48f,     y + bH * 0.68f - bob2), leafLen,  0.65f, leafCol, inkCol);
        DrawEspPetal(draw, ImVec2(right + sw * 0.88f, y + bH * 0.27f + bob2), leafLen, -0.45f, leafCol, inkCol);
    }

    const float maskGap = maskR * 0.65f;
    auto edge = [&](ImVec2 a, ImVec2 b) {
        draw->AddLine(a, b, inkCol, boxThick + 1.5f);
        draw->AddLine(a, b, col, boxThick);
    };
    if (midX - maskGap > x + 2.0f) {
        edge(ImVec2(x, y), ImVec2(midX - maskGap, y));
        edge(ImVec2(midX + maskGap, y), ImVec2(right, y));
    } else {
        edge(ImVec2(x, y), ImVec2(right, y));
    }
    edge(ImVec2(x, y), ImVec2(x, bot));
    edge(ImVec2(right, y), ImVec2(right, bot));
    edge(ImVec2(x, bot), ImVec2(right, bot));

    DrawGhibliKitsuneMask(draw, ImVec2(midX, y - maskR * 0.12f), maskR, col);

    const float starV = std::clamp(bW * 0.15f, 4.5f, 10.5f);
    const float starH = starV * 0.62f, inner = starV * 0.22f;
    const ImVec2 sc(midX, bot);
    ImVec2 vPoly[4] = { ImVec2(sc.x, sc.y - starV), ImVec2(sc.x + inner, sc.y), ImVec2(sc.x, sc.y + starV), ImVec2(sc.x - inner, sc.y) };
    ImVec2 hPoly[4] = { ImVec2(sc.x - starH, sc.y), ImVec2(sc.x, sc.y - inner), ImVec2(sc.x + starH, sc.y), ImVec2(sc.x, sc.y + inner) };
    const ImU32 starCol = EspTintLight(col, 0.35f, 255);
    draw->AddConvexPolyFilled(vPoly, 4, starCol);
    draw->AddConvexPolyFilled(hPoly, 4, starCol);
    draw->AddPolyline(vPoly, 4, inkCol, ImDrawFlags_Closed, 1.0f);
    draw->AddPolyline(hPoly, 4, inkCol, ImDrawFlags_Closed, 1.0f);
    return maskR * 1.55f;
}

struct OffscreenArrowCand {
    float dx = 0.0f, dy = 0.0f, distM = 9999.0f;
    ImU32 col = 0;
};

static void DrawOffscreenEnemyArrow(ImDrawList* draw, float sW, float sH, float uiScale,
                                    float dirX, float dirY, float distM, ImU32 baseCol) {
    const float len = std::sqrt(dirX * dirX + dirY * dirY);
    if (!std::isfinite(len) || len < 1e-4f) return;
    const float ux = dirX / len, uy = dirY / len;
    const float px = -uy, py = ux;
    const float minDim = std::min(sW, sH);
    const float rx = std::min(minDim * 0.34f, sW * 0.40f);
    const float ry = std::min(minDim * 0.31f, sH * 0.38f);
    const float cx = sW * 0.5f + ux * rx;
    const float cy = sH * 0.5f + uy * ry;
    const float distT = std::clamp((distM - 30.0f) / 130.0f, 0.0f, 1.0f);
    const float alpha = 0.96f - 0.24f * distT;
    const ImU32 fillCol = WithAlphaU32(baseCol, alpha);
    const ImU32 edgeCol = IM_COL32(8, 10, 14, static_cast<int>(235.0f * alpha));

    const float tipLen = 15.0f * uiScale, wingBck = 7.8f * uiScale, wingW = 8.2f * uiScale, notchBk = 2.8f * uiScale;
    const ImVec2 tip(cx + ux * tipLen, cy + uy * tipLen);
    const ImVec2 left(cx - ux * wingBck + px * wingW, cy - uy * wingBck + py * wingW);
    const ImVec2 right(cx - ux * wingBck - px * wingW, cy - uy * wingBck - py * wingW);
    const ImVec2 notch(cx - ux * notchBk, cy - uy * notchBk);
    ImVec2 dart[4] = { tip, left, notch, right };
    draw->AddTriangleFilled(tip, left, notch, fillCol);
    draw->AddTriangleFilled(tip, notch, right, fillCol);
    draw->AddPolyline(dart, 4, edgeCol, ImDrawFlags_Closed, 1.6f * uiScale);

    if (distM <= 120.0f) {
        char dBuf[12];
        std::snprintf(dBuf, sizeof(dBuf), "%.0fm", distM);
        const float fontPx = 13.5f * uiScale;
        const ImVec2 ts = CalcTextSz(dBuf, fontPx, true);
        const float offsetBack = wingBck + 13.0f * uiScale;
        DrawOutlinedText(draw, ImVec2(cx - ux * offsetBack - ts.x * 0.5f, cy - uy * offsetBack - ts.y * 0.5f),
                         fontPx, IM_COL32(250, 252, 255, static_cast<int>(248.0f * alpha)), dBuf, true);
    }
}

static void DrawEspAndRadar(const WorldSnapshot& ws, const float live_vp[16], bool has_live_vp,
                            const OverlayConfig& cfg, float sw, float sh, float S, float animTime) {
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const ImU32 accent = ThemeAccentCol(cfg.theme_id);
    const float uiScale = std::clamp(sh / 1080.0f, 0.90f, 1.35f);
    const ImU32 playerCol = PlayerPresetColor(cfg.player_col_id);
    const ImU32 botCol    = BotPresetColor(cfg.bot_col_id);
    const bool useGhibli  = (cfg.esp_style == 1);

    if (cfg.crosshair_fov || cfg.aim_lock_enabled) {
        ImDrawList* xdl = cfg.menu_open ? ImGui::GetForegroundDrawList() : bg;
        const ImVec2 c(sw * 0.5f, sh * 0.5f);
        if (cfg.crosshair_type == 0) {
            const float rad = std::clamp(cfg.fov_radius * S, 10.0f, std::max(sw, sh));
            xdl->AddCircle(c, rad, IM_COL32(0, 0, 0, 100), 64, 2.6f);
            xdl->AddCircle(c, rad, IM_COL32(232, 248, 255, 185), 64, 1.5f);
        } else if (cfg.crosshair_type == 1) {
            const float arm = 10.0f * S;
            xdl->AddLine(ImVec2(c.x - arm, c.y), ImVec2(c.x + arm, c.y), accent, 1.8f);
            xdl->AddLine(ImVec2(c.x, c.y - arm), ImVec2(c.x, c.y + arm), accent, 1.8f);
        } else {
            const float arm = 8.0f * S;
            xdl->AddLine(ImVec2(c.x - arm, c.y - arm), ImVec2(c.x + arm, c.y + arm), accent, 1.8f);
            xdl->AddLine(ImVec2(c.x + arm, c.y - arm), ImVec2(c.x - arm, c.y + arm), accent, 1.8f);
        }
    }

    int real_players = 0, bot_cnt = 0;
    float closest_m = 9999.0f;
    OffscreenArrowCand offscreen[32];
    int off_cnt = 0;

    if (cfg.esp_enabled && has_live_vp) {
        const float boxThick = 1.45f * uiScale;
        for (const auto& e : ws.enemies) {
            if (e.is_bot) ++bot_cnt; else ++real_players;
            if (e.dist > 0.1f && e.dist < closest_m) closest_m = e.dist;

            const ImU32 baseCol = e.is_bot ? botCol : playerCol;
            const ClipPt4 headClip = TransformToClip4(live_vp, e.head);
            float hx = 0, hy = 0, rx = 0, ry = 0;
            const bool h_vis = (headClip.w > 0.05f && std::isfinite(headClip.w));
            if (h_vis) {
                const float invW = 1.0f / headClip.w;
                hx = (headClip.x * invW + 1.0f) * 0.5f * sw;
                hy = (1.0f - headClip.y * invW) * 0.5f * sh;
            }
            const bool r_vis = WorldToScreenVP(live_vp, e.root, sw, sh, rx, ry);
            const bool in_front = h_vis && r_vis;
            const bool on_screen = in_front && hx >= 12.0f && hx <= sw - 12.0f && hy >= 12.0f && hy <= sh - 12.0f;

            if (cfg.esp_alert && !on_screen && e.dist <= 150.0f && off_cnt < 32) {
                float dx = 0.0f, dy = 0.0f;
                if (std::isfinite(headClip.x) && std::isfinite(headClip.y) && std::isfinite(headClip.w)) {
                    if (headClip.w <= 0.05f) {
                        dx = headClip.x;
                        dy = std::max(0.25f, -headClip.w);
                    } else {
                        const float invW = 1.0f / headClip.w;
                        dx = (headClip.x * invW) * (sw * 0.5f);
                        dy = -(headClip.y * invW) * (sh * 0.5f);
                    }
                }
                if (dx * dx + dy * dy > 1e-6f) {
                    offscreen[off_cnt++] = OffscreenArrowCand{ dx, dy, e.dist, baseCol };
                }
            }
            if (!in_front) continue;
            if (hx < -sw * 0.6f || hx > sw * 1.6f || hy < -sh * 0.6f || hy > sh * 1.6f) continue;

            const float lineFade = std::clamp(1.0f - (e.dist - 140.0f) / 280.0f, 0.72f, 1.0f);
            const float bH = std::clamp(std::fabs(ry - hy) * 1.12f, 12.0f * uiScale, sh * 0.72f);
            const float bW = std::max(6.0f, bH * 0.56f);
            const float x0 = rx - bW * 0.5f;
            const float y0 = std::min(hy, ry) - bH * 0.06f;

            if (cfg.esp_line) {
                const float sy = (cfg.esp_line_target == 0) ? (76.0f * uiScale) : (cfg.esp_line_target == 1 ? sh * 0.5f : sh);
                bg->AddLine(ImVec2(sw * 0.5f, sy), ImVec2(hx, hy), WithAlphaU32(baseCol, 0.58f * lineFade), 1.25f * uiScale);
            }

            if (cfg.esp_skeleton && e.skel_cnt > 0) {
                const float sThick = std::clamp(cfg.skel_thick * uiScale, 1.1f, 3.4f);
                const float headR  = std::clamp(bH * 0.105f, 2.8f, 5.8f * uiScale);
                const ImU32 sCol   = WithAlphaU32(baseCol, 0.92f * lineFade);
                bg->AddCircle(ImVec2(hx, hy), headR, sCol, 14, sThick);
                for (int si = 0; si < e.skel_cnt; ++si) {
                    float ax = 0, ay = 0, bx = 0, by = 0;
                    if (WorldToScreenVP(live_vp, e.skel[si].a, sw, sh, ax, ay) &&
                        WorldToScreenVP(live_vp, e.skel[si].b, sw, sh, bx, by)) {
                        bg->AddLine(ImVec2(ax, ay), ImVec2(bx, by), sCol, sThick);
                    }
                }
            }

            float nameplateLift = 0.0f;
            if (cfg.esp_filled_box) {
                bg->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + bW, y0 + bH), WithAlphaU32(baseCol, 0.14f * lineFade), 2.0f);
            }
            if (cfg.esp_box) {
                const ImU32 edgeCol = WithAlphaU32(baseCol, 0.96f * lineFade);
                if (useGhibli) {
                    nameplateLift = DrawGhibliKitsuneBox(bg, x0, y0, bW, bH, edgeCol, boxThick, animTime);
                } else if (cfg.esp_box_style == 1) {
                    const ImU32 shCol = IM_COL32(0, 0, 0, static_cast<int>(185.0f * lineFade));
                    bg->AddRect(ImVec2(x0, y0), ImVec2(x0 + bW, y0 + bH), shCol, 0.0f, 0, boxThick + 1.3f);
                    bg->AddRect(ImVec2(x0, y0), ImVec2(x0 + bW, y0 + bH), edgeCol, 0.0f, 0, boxThick);
                } else {
                    const float lW = std::max(4.0f, bW * 0.24f);
                    const float lH = std::max(4.0f, bH * 0.19f);
                    const ImU32 shCol = IM_COL32(0, 0, 0, static_cast<int>(185.0f * lineFade));
                    const ImVec2 corners[8][2] = {
                        {ImVec2(x0, y0),           ImVec2(x0 + lW, y0)},
                        {ImVec2(x0, y0),           ImVec2(x0, y0 + lH)},
                        {ImVec2(x0 + bW, y0),      ImVec2(x0 + bW - lW, y0)},
                        {ImVec2(x0 + bW, y0),      ImVec2(x0 + bW, y0 + lH)},
                        {ImVec2(x0, y0 + bH),      ImVec2(x0 + lW, y0 + bH)},
                        {ImVec2(x0, y0 + bH),      ImVec2(x0, y0 + bH - lH)},
                        {ImVec2(x0 + bW, y0 + bH), ImVec2(x0 + bW - lW, y0 + bH)},
                        {ImVec2(x0 + bW, y0 + bH), ImVec2(x0 + bW, y0 + bH - lH)}
                    };
                    for (int ci = 0; ci < 8; ++ci) {
                        bg->AddLine(corners[ci][0], corners[ci][1], shCol, boxThick + 1.2f);
                        bg->AddLine(corners[ci][0], corners[ci][1], edgeCol, boxThick);
                    }
                }
            }

            const bool showSkill = cfg.esp_skill && !e.skill_tag.empty();
            if (cfg.esp_name || cfg.esp_distance || cfg.esp_health || showSkill) {
                const int curHp = std::clamp(static_cast<int>(std::lround(e.hp / std::max(1.0f, e.max_hp) * 100.0f)), 0, 100);
                char dTxt[20];
                std::snprintf(dTxt, sizeof(dTxt), "%dm", static_cast<int>(std::lround(e.dist)));
                std::string nameStr = e.nick;
                if (showSkill) nameStr += " [" + e.skill_tag + "]";
                const float anchorY = y0 - nameplateLift;

                if (useGhibli && (cfg.esp_name || showSkill)) {
                    DrawGhibliNameplate(bg, hx, anchorY, nameStr.c_str(), dTxt, cfg.esp_distance,
                                        cfg.esp_health, curHp, baseCol, uiScale);
                } else {
                    const bool hasText = cfg.esp_name || cfg.esp_distance || showSkill;
                    if (!hasText && cfg.esp_health) {
                        const float barW = std::clamp(bW, 36.0f * uiScale, 60.0f * uiScale);
                        const float barH = 4.2f * uiScale;
                        const float bx = hx - barW * 0.5f, by = anchorY - barH - 5.0f * uiScale;
                        const float hpW = barW * static_cast<float>(curHp) / 100.0f;
                        const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                                    std::min(510 * curHp / 100, 255), 55, 255);
                        bg->AddRectFilled(ImVec2(bx - 1.0f, by - 1.0f), ImVec2(bx + barW + 1.0f, by + barH + 1.0f), IM_COL32(8, 10, 14, 225), 2.5f);
                        if (hpW > 0.5f) bg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + hpW, by + barH), hCol, 2.0f);
                    } else if (hasText) {
                        const float namePx = 15.5f * uiScale, distPx = 14.0f * uiScale;
                        const float padX = 7.0f * uiScale, padY = 3.2f * uiScale, gapX = 6.0f * uiScale;
                        const float dotSpace = 10.5f * uiScale;
                        const bool showN = cfg.esp_name || showSkill;
                        const ImVec2 nameSz = showN ? CalcTextSz(nameStr.c_str(), namePx, true) : ImVec2(0.0f, 0.0f);
                        const ImVec2 distSz = cfg.esp_distance ? CalcTextSz(dTxt, distPx, false) : ImVec2(0.0f, 0.0f);
                        const float rowW = dotSpace + nameSz.x + distSz.x + ((showN && cfg.esp_distance) ? gapX : 0.0f);
                        const float rowH = std::max(nameSz.y, distSz.y);
                        const float hpExtra = cfg.esp_health ? (6.8f * uiScale) : 0.0f;
                        const float pillW = std::max(54.0f * uiScale, rowW + padX * 2.0f);
                        const float pillH = rowH + padY * 2.0f + hpExtra;
                        const float bx = hx - pillW * 0.5f, by = anchorY - pillH - 6.0f * uiScale;

                        bg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + pillW, by + pillH), IM_COL32(10, 12, 18, 222), 5.0f * uiScale);
                        bg->AddRect(ImVec2(bx, by), ImVec2(bx + pillW, by + pillH), WithAlphaU32(baseCol, 0.85f), 5.0f * uiScale, 0, 1.15f);

                        float curX = bx + padX;
                        const float midY = by + padY + rowH * 0.5f;
                        const float dotR = 3.2f * uiScale;
                        if (e.is_bot) bg->AddCircle(ImVec2(curX + dotR, midY), dotR, baseCol, 12, 1.4f * uiScale);
                        else          bg->AddCircleFilled(ImVec2(curX + dotR, midY), dotR, baseCol, 12);
                        curX += dotSpace;

                        if (showN) {
                            DrawUiText(bg, ImVec2(curX, by + padY), namePx, IM_COL32(252, 254, 255, 255), nameStr.c_str(), true);
                            curX += nameSz.x + gapX;
                        }
                        if (cfg.esp_distance) {
                            DrawUiText(bg, ImVec2(curX, by + padY + (rowH - distSz.y) * 0.5f), distPx, baseCol, dTxt, false);
                        }
                        if (cfg.esp_health) {
                            const float barW = pillW - padX * 2.0f, barH = 3.5f * uiScale;
                            const float barY = by + pillH - barH - 2.5f * uiScale;
                            const float hpW = barW * static_cast<float>(curHp) / 100.0f;
                            const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                                        std::min(510 * curHp / 100, 255), 55, 255);
                            bg->AddRectFilled(ImVec2(bx + padX, barY), ImVec2(bx + padX + barW, barY + barH), IM_COL32(255, 255, 255, 42), 2.0f);
                            if (hpW > 0.5f) bg->AddRectFilled(ImVec2(bx + padX, barY), ImVec2(bx + padX + hpW, barY + barH), hCol, 2.0f);
                        }
                    }
                }
            }
        }

        if (cfg.esp_alert && off_cnt > 0) {
            constexpr int kMaxArrows = 6;
            if (off_cnt > kMaxArrows) {
                std::partial_sort(offscreen, offscreen + kMaxArrows, offscreen + off_cnt,
                    [](const OffscreenArrowCand& a, const OffscreenArrowCand& b) { return a.distM < b.distM; });
                off_cnt = kMaxArrows;
            }
            for (int ai = 0; ai < off_cnt; ++ai) {
                DrawOffscreenEnemyArrow(bg, sw, sh, uiScale, offscreen[ai].dx, offscreen[ai].dy, offscreen[ai].distM, offscreen[ai].col);
            }
        }

        if (cfg.esp_count) {
            char pT[16], bT[16];
            std::snprintf(pT, sizeof(pT), "%d", real_players);
            std::snprintf(bT, sizeof(bT), "%d", bot_cnt);
            const float numPx = 20.0f * uiScale, lblPx = 13.0f * uiScale;
            const ImVec2 pSz = CalcTextSz(pT, numPx, true), bSz = CalcTextSz(bT, numPx, true);
            const ImVec2 plSz = CalcTextSz("PLY", lblPx, false), btSz = CalcTextSz("BOT", lblPx, false);
            const float pillH = 34.0f * uiScale, padX = 14.0f * uiScale;
            const float dotR = 4.4f * uiScale, dotAdv = 13.0f * uiScale, lblGap = 6.0f * uiScale, midGap = 20.0f * uiScale;
            const float pillW = padX * 2.0f + dotAdv + plSz.x + lblGap + pSz.x + midGap + dotAdv + btSz.x + lblGap + bSz.x;
            const float px = (sw - pillW) * 0.5f;
            const float py = 74.0f * S;
            const float r = pillH * 0.5f;

            bg->AddRectFilled(ImVec2(px, py), ImVec2(px + pillW, py + pillH), IM_COL32(12, 14, 20, 226), r);
            bg->AddRect(ImVec2(px, py), ImVec2(px + pillW, py + pillH), IM_COL32(255, 255, 255, 72), r, 0, 1.25f);
            float cx = px + padX;
            const float cy = py + pillH * 0.5f;
            bg->AddCircleFilled(ImVec2(cx + dotR, cy), dotR, IM_COL32(244, 72, 84, 255), 14);
            cx += dotAdv;
            DrawUiText(bg, ImVec2(cx, cy - plSz.y * 0.5f), lblPx, IM_COL32(196, 204, 218, 240), "PLY", false);
            cx += plSz.x + lblGap;
            DrawUiText(bg, ImVec2(cx, cy - pSz.y * 0.5f), numPx, IM_COL32(255, 255, 255, 255), pT, true);
            cx += pSz.x + midGap * 0.5f;
            bg->AddLine(ImVec2(cx, py + 7.0f * uiScale), ImVec2(cx, py + pillH - 7.0f * uiScale), IM_COL32(255, 255, 255, 58), 1.2f);
            cx += midGap * 0.5f;
            bg->AddCircleFilled(ImVec2(cx + dotR, cy), dotR, botCol, 14);
            cx += dotAdv;
            DrawUiText(bg, ImVec2(cx, cy - btSz.y * 0.5f), lblPx, IM_COL32(196, 204, 218, 240), "BOT", false);
            cx += btSz.x + lblGap;
            DrawUiText(bg, ImVec2(cx, cy - bSz.y * 0.5f), numPx, IM_COL32(255, 255, 255, 255), bT, true);
        }

        if (cfg.esp_threat_warn && closest_m <= cfg.threat_dist_m) {
            char tb[48];
            std::snprintf(tb, sizeof(tb), "THREAT NEARBY: %.0fm", closest_m);
            const float wPx = 15.5f * uiScale;
            const ImVec2 tsz = CalcTextSz(tb, wPx, true);
            const float pX = 14.0f * uiScale, pY = 5.0f * uiScale;
            const float pw = tsz.x + pX * 2.0f, ph = tsz.y + pY * 2.0f;
            const float bx = (sw - pw) * 0.5f, by = cfg.esp_count ? (116.0f * S) : (76.0f * S);
            const float pulse = 0.78f + 0.22f * std::sin(animTime * 6.5f);
            bg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + pw, by + ph), IM_COL32(132, 16, 24, static_cast<int>(232.0f * pulse)), ph * 0.5f);
            bg->AddRect(ImVec2(bx, by), ImVec2(bx + pw, by + ph), IM_COL32(255, 86, 98, 250), ph * 0.5f, 0, 1.4f);
            DrawUiText(bg, ImVec2(bx + pX, by + pY), wPx, IM_COL32(255, 245, 246, 255), tb, true);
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
            const ImU32 dc = e.is_bot ? botCol : playerCol;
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

    if (cfg.radar_enabled && ws.has_local_pos && g_eng.radar_x >= 0.0f) {
        const float rsz = cfg.radar_size * S;
        ImGui::SetNextWindowPos(ImVec2(g_eng.radar_x, g_eng.radar_y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(rsz, rsz), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::Begin("##dc_r_drag", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::InvisibleButton("##dc_r_hit", ImVec2(rsz, rsz));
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

    {
        const bool collapsed_stealth = (!cfg.menu_open && cfg.pill_mode == 1);
        const bool collapsed_ghost   = (!cfg.menu_open && cfg.pill_mode == 2);
        const float pillW = 246.0f * S, pillH = 46.0f * S, halo = 12.0f * S;
        const ImVec2 winSz = collapsed_stealth ? ImVec2(120.0f * S, 56.0f * S)
                           : collapsed_ghost   ? ImVec2(180.0f * S, 58.0f * S)
                                               : ImVec2(pillW + halo * 2.0f, pillH + halo * 2.0f);
        const float baseX = (sw - winSz.x) * 0.5f;
        const float baseY = (collapsed_stealth || collapsed_ghost) ? (6.0f * S) : (14.0f * S);
        const ImVec2 winPos(std::clamp(baseX + g_eng.pill_off_x, 2.0f, std::max(2.0f, sw - winSz.x - 2.0f)),
                            std::clamp(baseY + g_eng.pill_off_y, 2.0f, std::max(2.0f, sh - winSz.y - 2.0f)));

        ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(winSz, ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::Begin("##dc_bar", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::SetCursorScreenPos(winPos);
            ImGui::InvisibleButton("##dc_bar_btn", winSz);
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

            ImDrawList* d = ImGui::GetWindowDrawList();
            const ImU32 dotCol = (g_eng.record_pid.load() > 0)
                ? WithAlphaU32(IM_COL32(255, 68, 84, 255), op)
                : (ws.codm_pid > 0 ? WithAlphaU32(IM_COL32(74, 222, 128, 255), op)
                                   : WithAlphaU32(IM_COL32(246, 178, 56, 255), op));

            if (collapsed_ghost) {
                /* 0 pixels drawn when menu is closed */
            } else if (collapsed_stealth) {
                const ImVec2 ctr(winPos.x + winSz.x * 0.5f, winPos.y + 18.0f * S);
                d->AddCircleFilled(ctr, 6.2f * S, IM_COL32(16, 18, 26, 56), 16);
                d->AddCircleFilled(ctr, 3.6f * S, WithAlphaU32(dotCol, 0.28f), 14);
            } else {
                const ImVec2 p(winPos.x + halo, winPos.y + halo);
                const ImVec2 q(p.x + pillW, p.y + pillH);
                const ImU32 fill = WithAlphaU32(IM_COL32(16, 18, 26, 255), 0.95f * op);
                const ImU32 brd  = WithAlphaU32(cfg.menu_open ? accent : IM_COL32(255, 255, 255, 255),
                                                (cfg.menu_open ? 0.80f : 0.18f) * op);
                const ImU32 inkP = WithAlphaU32(IM_COL32(246, 248, 254, 255), 0.98f * op);
                DrawStudioRect(d, p, q, pillH * 0.5f, fill, brd, 1.35f, true, op, true);

                const char* lbl = cfg.menu_open ? "Tap to Close Menu" : "Tap to Open Menu";
                const float lpx = 15.0f * S;
                const ImVec2 tsz = CalcTextSz(lbl, lpx, true);
                const float dotR = 4.6f * S;
                const float totalW = dotR * 2.0f + 10.0f * S + tsz.x;
                const float sx = p.x + (pillW - totalW) * 0.5f;
                const float cy = p.y + pillH * 0.5f;
                d->AddCircleFilled(ImVec2(sx + dotR, cy), dotR, dotCol, 16);
                DrawUiText(d, ImVec2(sx + dotR * 2.0f + 10.0f * S, cy - tsz.y * 0.5f), lpx, inkP, lbl, true);
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    {
        std::string tm;
        {
            std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
            if (!g_eng.toast_msg.empty() && std::chrono::steady_clock::now() < g_eng.toast_until) tm = g_eng.toast_msg;
        }
        if (!tm.empty() && !cfg.hide_toasts) {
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

    if (ImGui::Begin("##dc_win", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        DrawStudioRect(dl, pos, ImVec2(pos.x + mw, pos.y + mh), 18.0f * S, cardBg, border, 1.25f, dark, op, true);

        const float topH = 54.0f * S;
        ImGui::SetCursorScreenPos(pos);
        ImGui::InvisibleButton("##dc_drag", ImVec2(148.0f * S, topH));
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
        DrawUiText(dl, ImVec2(pos.x + 18.0f * S, pos.y + 17.0f * S), 16.0f * S, ink, "STUDIO · 3.8", true);

        static const char* kTabs[5] = { "Home", "Visuals", "Combat", "Radar", "Settings" };
        const float tabW = 76.0f * S, tabH = 34.0f * S;
        float tx = pos.x + mw - (5 * tabW + 4 * 5.0f * S) - 12.0f * S;
        for (int i = 0; i < 5; ++i) {
            const bool sel = (cfg.active_page == i);
            ImGui::SetCursorScreenPos(ImVec2(tx, pos.y + 10.0f * S));
            char tid[24]; std::snprintf(tid, sizeof(tid), "##ctab_%d", i);
            if (DrawPillBtn(dl, tid, kTabs[i], tabW, tabH, S,
                            sel ? WithAlphaU32(accent, op) : panelBg,
                            sel ? IM_COL32(255, 255, 255, 255) : ink, sel ? 0 : border, nullptr)) {
                cfg.active_page = i;
            }
            tx += tabW + 5.0f * S;
        }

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
        if (ImGui::BeginChild("##dc_left", lPaneSz, false, ImGuiWindowFlags_NoScrollbar)) {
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
                std::snprintf(buf, sizeof(buf), "Profile Cache: %s (%s)", ws.ini_loaded ? "LOADED" : "DEFAULTS",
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
                if (DrawPillBtn(ld, "##p_alloff", "Panic: All OFF (Restore Vanilla)", lw, 44.0f * S, S,
                                trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.esp_enabled = false; cfg.radar_enabled = false; cfg.esp_threat_warn = false;
                    cfg.crosshair_fov = false; cfg.hb_enabled = false;
                    cfg.aa_native_enabled = false; cfg.aim_lock_enabled = false;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("All OFF + Vanilla Restored");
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
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "Native Aim Assist (COW)", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                char aabuf[96];
                std::snprintf(aabuf, sizeof(aabuf), "Status: %s", ws.aa_diag.c_str());
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 12.2f * S,
                           ws.aa_native_active ? IM_COL32(58, 218, 128, 255) : muted, aabuf, true);
                ImGui::Dummy(ImVec2(1, 18.0f * S));
                DrawToggleRow(ld, "##aa_nat",  "Native Aim Assist",    cfg.aa_native_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##aa_str",  "Assist Strength",      cfg.aa_strength, 1.0f, 12.0f, "%.1fx", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "Soft Aimlock (External)", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                DrawToggleRow(ld, "##al_en",   "Enable Soft Aimlock",  cfg.aim_lock_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##al_tch",  "Only While Touching",  cfg.aim_touch_only,   lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                if (DrawPillBtn(ld, "##al_bn", cfg.aim_target_bone == 0 ? "Target Bone: Head" : "Target Bone: Chest",
                                lw, 38.0f * S, S, trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.aim_target_bone = (cfg.aim_target_bone == 0) ? 1 : 0;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawSliderRow(ld, "##al_sm",   "Lock Smoothness",      cfg.aim_smooth, 0.05f, 0.45f, "%.2f", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##al_fv",   "Lock FOV Radius",      cfg.fov_radius, 40.0f, 320.0f, "%.0fpx", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
            } else if (cfg.active_page == 3) {
                DrawToggleRow(ld, "##r_en",   "2D Circular Radar", cfg.radar_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##r_rot",  "Rotate With View",  cfg.radar_rotate,  lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawSliderRow(ld, "##r_rng",  "Radar Range",       cfg.radar_range, 40.0f, 320.0f, "%.0fm",  lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##r_sz",   "Radar Size",        cfg.radar_size, 120.0f, 280.0f, "%.0fpx", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
            } else {
                if (DrawToggleRow(ld, "##s_sp", "Protected Layer (Screen Hide)", cfg.streamproof, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l)) {
                    g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
                }
                DrawToggleRow(ld, "##s_ht", "Hide Toast Banners", cfg.hide_toasts, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                static const char* kPillLbl[3] = { "Pill: Full Island", "Pill: Stealth Dot", "Pill: Ghost (Invisible)" };
                if (DrawPillBtn(ld, "##s_pm", kPillLbl[std::clamp(cfg.pill_mode, 0, 2)], lw, 40.0f * S, S,
                                cfg.pill_mode > 0 ? WithAlphaU32(accent, op) : trackBg,
                                cfg.pill_mode > 0 ? IM_COL32(255, 255, 255, 255) : ink, cfg.pill_mode > 0 ? 0 : border, &g_eng.scroll_l)) {
                    cfg.pill_mode = (cfg.pill_mode + 1) % 3;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    if (cfg.pill_mode == 2) SetToast("Ghost Pill: tap top-center to reopen");
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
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
                /* === LAYER 4: Seal Kernel Hook button === */
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                const bool sealed = g_eng.hook_sealed.load(std::memory_order_acquire);
                if (DrawPillBtn(ld, "##s_seal",
                                sealed ? "Hook Sealed" : "Seal Kernel Hook",
                                lw, 40.0f * S, S,
                                sealed ? trackBg : WithAlphaU32(accent, op),
                                sealed ? ink : IM_COL32(255, 255, 255, 255),
                                sealed ? border : 0,
                                &g_eng.scroll_l)) {
                    if (!sealed) {
                        g_eng.seal_hook_req.store(true, std::memory_order_release);
                        g_eng.cfg_dirty.store(true, std::memory_order_release);
                    } else {
                        SetToast("Already sealed for this boot", 1800);
                    }
                }
            }
            ImGui::Dummy(ImVec2(1, 10.0f * S));
        }
        ImGui::EndChild();

        const ImVec2 rPanePos(rp0.x + 10.0f * S, bodyY + 10.0f * S);
        const ImVec2 rPaneSz(colW - 20.0f * S, bodyH - 20.0f * S);
        ImGui::SetCursorScreenPos(rPanePos);
        if (ImGui::BeginChild("##dc_right", rPaneSz, false, ImGuiWindowFlags_NoScrollbar)) {
            UpdateSmoothTouchScroll(g_eng.scroll_r, rPanePos, rPaneSz, S, cfg.active_page);
            ImDrawList* rd = ImGui::GetWindowDrawList();
            const float rw = rPaneSz.x - 4.0f * S;
            const float rh = 46.0f * S;
            if (cfg.active_page == 0) {
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.5f * S, ink, "Quick Actions", true);
                ImGui::Dummy(ImVec2(1, 24.0f * S));
                if (DrawPillBtn(rd, "##h_ini", "Reload Profile + Map", rw, 42.0f * S, S,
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
                if (DrawPillBtn(rd, "##h_prb", "Save Diag Log", rw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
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
                if (DrawPillBtn(rd, "##v_sty", cfg.esp_style == 0 ? "ESP Theme: Classic" : "ESP Theme: Ghibli",
                                rw, 42.0f * S, S, WithAlphaU32(accent, op), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                    cfg.esp_style = (cfg.esp_style == 0) ? 1 : 0;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 8.0f * S));
                static const char* kPCol[5] = { "Player: Sky Blue", "Player: Crimson", "Player: Sakura", "Player: Gold", "Player: White" };
                static const char* kBCol[4] = { "Bot: Emerald", "Bot: Cyan", "Bot: Amber", "Bot: Lavender" };
                const float cw2 = (rw - 8.0f * S) * 0.5f;
                const ImVec2 cp0 = ImGui::GetCursorScreenPos();
                if (DrawPillBtn(rd, "##v_pcol", kPCol[std::clamp(cfg.player_col_id, 0, 4)],
                                cw2, 38.0f * S, S, trackBg, PlayerPresetColor(cfg.player_col_id), border, &g_eng.scroll_r)) {
                    cfg.player_col_id = (cfg.player_col_id + 1) % 5;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::SetCursorScreenPos(ImVec2(cp0.x + cw2 + 8.0f * S, cp0.y));
                if (DrawPillBtn(rd, "##v_bcol", kBCol[std::clamp(cfg.bot_col_id, 0, 3)],
                                cw2, 38.0f * S, S, trackBg, BotPresetColor(cfg.bot_col_id), border, &g_eng.scroll_r)) {
                    cfg.bot_col_id = (cfg.bot_col_id + 1) % 4;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::SetCursorScreenPos(ImVec2(cp0.x, cp0.y + 46.0f * S));
                if (DrawPillBtn(rd, "##v_bst", cfg.esp_box_style == 0 ? "Classic Box: Corner" : "Classic Box: Full",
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
                DrawSliderRow(rd, "##v_fv", "FOV Circle Size",  cfg.fov_radius, 40.0f, 320.0f, "%.0fpx", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
            } else if (cfg.active_page == 2) {
                char hst[96];
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "External Hitbox (HB)", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                std::snprintf(hst, sizeof(hst), "HB: %s | Pawns:%d Cols:%d",
                              ws.hb_active ? "EXPANDED" : "VANILLA", ws.hb_pawns, ws.hb_colliders);
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 12.2f * S,
                           ws.hb_active ? IM_COL32(250, 178, 56, 255) : IM_COL32(58, 212, 128, 255), hst, true);
                ImGui::Dummy(ImVec2(1, 18.0f * S));
                DrawToggleRow(rd, "##hb_en",  "Master Hitbox (HB)",     cfg.hb_enabled,   rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##hb_nob", "Players Only (No Bots)", cfg.hb_skip_bots, rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                /* === LAYER 4: Legit Safe Cap toggle === */
                DrawToggleRow(rd, "##hb_safe", "Legit Safe Cap (1.45x)", cfg.hb_safe_cap, rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawSliderRow(rd, "##hb_hd",  "Head Expand",            cfg.hb_head, 0.0f, 10.0f, "+%.2f", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
                DrawSliderRow(rd, "##hb_bd",  "Body Expand",            cfg.hb_body, 0.0f, 10.0f, "+%.2f", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                const float pw2 = (rw - 8.0f * S) * 0.5f;
                const ImVec2 hp0 = ImGui::GetCursorScreenPos();
                if (DrawPillBtn(rd, "##hb_legit", "Legit 1.35x", pw2, 38.0f * S, S,
                                WithAlphaU32(accent, op), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                    cfg.hb_enabled = true; cfg.hb_head = 0.35f; cfg.hb_body = 0.35f;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("Hitbox: Legit 1.35x ON");
                }
                ImGui::SetCursorScreenPos(ImVec2(hp0.x + pw2 + 8.0f * S, hp0.y));
                if (DrawPillBtn(rd, "##hb_semi", "Semi 2.20x", pw2, 38.0f * S, S,
                                trackBg, ink, border, &g_eng.scroll_r)) {
                    cfg.hb_enabled = true; cfg.hb_head = 1.20f; cfg.hb_body = 1.00f;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast(cfg.hb_safe_cap ? "Semi 2.20x set (clamped by Safe Cap)" : "Hitbox: Semi 2.20x ON");
                }
                ImGui::SetCursorScreenPos(ImVec2(hp0.x, hp0.y + 46.0f * S));
                if (DrawPillBtn(rd, "##hb_off", "Restore All Combat (OFF)", rw, 40.0f * S, S,
                                IM_COL32(214, 54, 70, 255), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                    cfg.hb_enabled = false; cfg.hb_head = 0.0f; cfg.hb_body = 0.0f;
                    cfg.aa_native_enabled = false; cfg.aim_lock_enabled = false;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("Restoring Vanilla AA + Hitbox...");
                }
            } else if (cfg.active_page == 3) {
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
                    cfg = OverlayConfig{}; cfg.menu_open = true; cfg.active_page = 4;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    cfg.theme_id = kt; cfg.ui_alpha = ka;
                    g_eng.pill_off_x = 0.0f; g_eng.pill_off_y = 0.0f;
                    ApplyStretchScreenState(false, 0);
                    SetToast("Defaults restored (All OFF)");
                }
                ImGui::SetCursorScreenPos(ImVec2(b0.x + tw + 8.0f * S, b0.y));
                if (DrawPillBtn(rd, "##s_exit", "Exit Menu", tw, 42.0f * S, S,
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
//   - Layer 4: adopts the shared fd published by ReaderThreadMain (DupFd)
//              via Client::AdoptFd.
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

    /*
     * Layer 4: cam_cli tries to adopt the shared [sync_file] fd published by the
     * reader thread (DupFd). Retries briefly so the reader's first loop iteration
     * has time to publish. If the reader failed to open, fall back to its own
     * getsockopt handshake (still available until the user seals).
     */
    byte_mem::Client cam_cli;
    for (int attempt = 0; attempt < 20 && g_eng.running.load(std::memory_order_relaxed); ++attempt) {
        const int shared = g_eng.shared_drv_fd.exchange(-1, std::memory_order_acq_rel);
        if (shared >= 0) {
            cam_cli.AdoptFd(shared);
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    if (!cam_cli.IsOpen() && !g_eng.hook_sealed.load(std::memory_order_acquire)) {
        if (!cam_cli.Open(g_eng.dev_path)) {
            const std::string fb = DC_STR("/dev/diag_ipc0");
            cam_cli.Open(fb);
        }
    }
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

        if (cfg.esp_enabled && !ws.enemies.empty() && ws.snap_tp.time_since_epoch().count() > 0) {
            const float render_dt = std::clamp(std::chrono::duration<float>(now_tp - ws.snap_tp).count(), 0.0f, 0.040f);
            if (render_dt > 0.001f) {
                for (auto& e : ws.enemies) {
                    const float spd2 = e.vel.x * e.vel.x + e.vel.y * e.vel.y + e.vel.z * e.vel.z;
                    if (spd2 < 0.04f || spd2 > 256.0f) continue;
                    const float dx = e.vel.x * render_dt, dy = e.vel.y * render_dt, dz = e.vel.z * render_dt;
                    e.head.x += dx; e.head.y += dy; e.head.z += dz;
                    e.root.x += dx; e.root.y += dy; e.root.z += dz;
                    for (int si = 0; si < e.skel_cnt; ++si) {
                        e.skel[si].a.x += dx; e.skel[si].a.y += dy; e.skel[si].a.z += dz;
                        e.skel[si].b.x += dx; e.skel[si].b.y += dy; e.skel[si].b.z += dz;
                    }
                }
            }
        }

        const float sw = static_cast<float>(w), sh = static_cast<float>(h);
        const float S = std::clamp(std::min(sw, sh) / 720.0f, 0.85f, 1.55f);
        const float animTime = static_cast<float>(std::chrono::duration<double>(now_tp.time_since_epoch()).count());

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();

        DrawEspAndRadar(ws, live_vp, has_live_vp, cfg, sw, sh, S, animTime);
        DrawDynamicIslandAndMenu(cfg, ws, sw, sh, S);
        if (cfg.show_touch_dot && t_active) {
            ImGui::GetForegroundDrawList()->AddCircleFilled(ImVec2(t_x, t_y), 8.0f * S, IM_COL32(255, 92, 92, 220), 16);
        }

        g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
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

JNIEXPORT jint JNICALL Java_DisplayCompositorHost_nativeStart(
    JNIEnv* env, jclass, jstring jdev, jobject jsurface, jint w, jint h, jint rot) {
    if (g_eng.running.load()) return 0;
    const char* cdev = env->GetStringUTFChars(jdev, nullptr);
    g_eng.dev_path = cdev ? cdev : "";
    if (cdev) env->ReleaseStringUTFChars(jdev, cdev);
    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        LoadConfigFromFile(g_eng.cfg);
        g_eng.streamproof_flag.store(g_eng.cfg.streamproof, std::memory_order_relaxed);
    }
    ANativeWindow* win = ANativeWindow_fromSurface(env, jsurface);
    if (!win) return -1;
    g_eng.screen_w.store(w); g_eng.screen_h.store(h); g_eng.display_rot.store(rot);
    { std::lock_guard<std::mutex> lk(g_eng.win_mtx); g_eng.active_win = win; g_eng.pending_win = nullptr; g_eng.has_pending_win = false; }
    g_eng.exit_requested.store(false);
    g_eng.shared_drv_fd.store(-1, std::memory_order_release);
    g_eng.seal_hook_req.store(false, std::memory_order_release);
    g_eng.hook_sealed.store(false, std::memory_order_release);
    g_eng.running.store(true);
    g_eng.touch_thread  = std::thread(TouchThreadMain);
    g_eng.reader_thread = std::thread(ReaderThreadMain);
    g_eng.render_thread = std::thread(RenderThreadMain);
    return 0;
}

JNIEXPORT void JNICALL Java_DisplayCompositorHost_nativeSwapSurface(
    JNIEnv* env, jclass, jobject jsurface, jint w, jint h, jint rot) {
    ANativeWindow* win = ANativeWindow_fromSurface(env, jsurface);
    if (!win) return;
    g_eng.screen_w.store(w); g_eng.screen_h.store(h); g_eng.display_rot.store(rot);
    std::lock_guard<std::mutex> lk(g_eng.win_mtx);
    if (g_eng.pending_win) ANativeWindow_release(g_eng.pending_win);
    g_eng.pending_win = win; g_eng.has_pending_win = true;
}

JNIEXPORT void JNICALL Java_DisplayCompositorHost_nativeStop(JNIEnv*, jclass) {
    g_eng.running.store(false);
    if (g_eng.render_thread.joinable()) g_eng.render_thread.join();
    if (g_eng.reader_thread.joinable()) g_eng.reader_thread.join();
    if (g_eng.touch_thread.joinable())  g_eng.touch_thread.join();
    {
        const int rem = g_eng.shared_drv_fd.exchange(-1, std::memory_order_acq_rel);
        if (rem >= 0) ::close(rem);
    }
    g_eng.seal_hook_req.store(false, std::memory_order_release);
    if (g_eng.stretch_applied.exchange(false))
        std::system(DC_STR("wm size reset >/dev/null 2>&1").c_str());
}

JNIEXPORT jboolean JNICALL Java_DisplayCompositorHost_nativeIsRunning(JNIEnv*, jclass) {
    return g_eng.running.load() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_DisplayCompositorHost_nativeIsProtected(JNIEnv*, jclass) {
    return g_eng.streamproof_flag.load(std::memory_order_relaxed) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jbyteArray JNICALL Java_DisplayCompositorHost_nativeTakeFrame(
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

JNIEXPORT void JNICALL Java_DisplayCompositorHost_nativeNotifyToast(
    JNIEnv* env, jclass, jstring jmsg) {
    if (!jmsg) return;
    const char* cmsg = env->GetStringUTFChars(jmsg, nullptr);
    if (cmsg) { SetToast(cmsg, 3000); env->ReleaseStringUTFChars(jmsg, cmsg); }
}

} // extern "C"
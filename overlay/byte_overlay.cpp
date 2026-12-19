// Stage 2.11 - Pure-External LUV/EUN StudioUI (Write-Verified Soft Aimlock + 96-Insn ARM64 Decoder + Live BR Skill Map)
// 100% Read-Only by Default (Zero .so injection, zero .text hooks)
// Hardware-verified on Redmi Turbo 3 (Snapdragon 8s Gen 3, GKI 6.1 kcfi=1, byte_mem.ko v3.2)

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/prctl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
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

static constexpr float kPi = 3.14159265358979323846f;
static constexpr int kMaxSkeletonSegs = 16;
static constexpr int kConfigVersion = 31;
static constexpr const char* kSkillMapPath = "/data/local/tmp/byte_skills.ini";
static constexpr const char* kProbeOutPath = "/data/local/tmp/byte_probe.txt";
static constexpr const char* kConfigPath = "/data/local/tmp/.sys_cfg.dat";

struct BoneSeg3D {
    byte_mem::Vec3 from{};
    byte_mem::Vec3 to{};
};

struct ClipPt4 {
    float x = 0.0f;
    float y = 0.0f;
    float w = -1.0f;
};

struct OffscreenArrowCand {
    float dx = 0.0f;
    float dy = 0.0f;
    float dist_m = 0.0f;
    ImU32 col = 0;
};

struct CachedPawnBones {
    byte_mem::Vec3 rel_off[codm::bone_map::kBoneCount]{};
    bool has_slot[codm::bone_map::kBoneCount]{};
    uint8_t stale_cnt[codm::bone_map::kBoneCount]{};
    uint32_t last_seen_tick = 0;
};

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

// Clean All-OFF defaults: nothing auto-opens or auto-enables on startup!
struct OverlayConfig {
    // UI / Appearance (starts CLOSED — tap the left Dynamic Island pill to open)
    bool menu_open = false;
    int active_page = 0;         // 0=Home, 1=Visuals, 2=Radar, 3=Hitbox, 4=Settings
    int theme_id = THEME_FRIEREN_DAWN;
    float ui_alpha = 0.96f;
    bool show_touch_dot = false;
    bool streamproof = false;
    int touch_rot_override = -1; // -1=Auto, 0..3

    // Original DrawESP.h Settings (all OFF by default until user enables them)
    bool esp_enabled = false;
    int esp_style = 0;           // 0=Classic (DrawESP.h), 1=Ghibli (Kitsune + No-Face)
    bool esp_box = false;
    bool esp_skeleton = false;
    bool esp_line = false;
    int esp_line_target = 0;     // 0=Top, 1=Center, 2=Bottom
    bool esp_name = false;
    bool esp_distance = false;
    bool esp_health = false;
    bool esp_count = false;
    bool esp_alert = false;
    bool hide_bots = false;

    bool crosshair_fov = false;
    int crosshair_type = 0;      // 0=Circle, 1=Plus, 2=Ekis
    float fov_radius = 180.0f;

    float line_thick = 1.4f;
    float skel_thick = 1.5f;

    float player_col[4] = { 76.0f / 255.0f, 166.0f / 255.0f, 1.00f, 1.00f };
    float bot_col[4]    = { 66.0f / 255.0f, 224.0f / 255.0f, 138.0f / 255.0f, 1.00f };

    // Original Circular Draggable 2D Mini-Radar (OFF by default)
    bool radar_enabled = false;
    bool radar_rotate = true;
    float radar_range = 140.0f;
    float radar_size = 185.0f;

    // Optional Pure-External Collider Hitbox (OFF by default -> 100% Read-Only)
    bool hitbox_enabled = false;
    float hitbox_head = 1.6f;
    float hitbox_body = 1.3f;

    // Stage 2.8 Pure Read-Only Tactical Visuals (all OFF by default)
    bool esp_filled_box = false;   // Wallhack-style translucent filled box + joint glow (zero .text patches)
    bool esp_skill = false;        // Operator Skill / BR Class badge on nameplate
    bool esp_closest_lock = false; // Highlight closest enemy inside FOV + bottom lock pill
    bool esp_threat_warn = false;  // Close-range / behind-you directional threat banner
    float threat_dist_m = 25.0f;

    // Stage 2.11 Write-Verified External Soft Aimlock (OFF by default -> 100% Read-Only until enabled!)
    bool soft_aim_enabled = false;
    int soft_aim_trigger = 0;      // 0=Fire/ADS, 1=Fire Only, 2=ADS Only, 3=Always (In FOV)
    int soft_aim_bone = 0;         // 0=Head, 1=Neck, 2=Chest
    float soft_aim_fov = 160.0f;   // px around crosshair
    float soft_aim_smooth = 6.5f;  // Higher = softer / more human pull
    float soft_aim_max_step = 3.2f;// Max degrees per 10ms tick (prevents snaps)
    float soft_aim_max_dist = 150.0f;
    bool soft_aim_skip_bots = false;
    bool soft_aim_humanize = true;

    // Stage 2.8 System Stretch Screen via wm size (OFF by default, auto-resets on OFF/Exit)
    bool stretch_enabled = false;
    int stretch_preset = 0;        // 0=16:10 Wide, 1=4:3 Stretched, 2=iPad 4:3

    // Live Server UDP HUD (OFF by default)
    bool server_hud = false;
};

struct PawnSnapshot {
    uint64_t pawn = 0;
    std::string nick;
    float hp = 100.0f;
    float max_hp = 100.0f;
    int32_t team_id = -1;
    bool alive = false;
    bool is_bot = false;
    int32_t chip_skill_id = 0;
    int32_t ult_skill_id = 0;
    int32_t wildcard_skill_id = 0;
    int32_t small_skill_id = 0;
    byte_mem::Vec3 head{};
    byte_mem::Vec3 neck{};
    byte_mem::Vec3 chest{};
    byte_mem::Vec3 root{};
    bool has_neck_pos = false;
    bool has_chest_pos = false;
    float dist = 0.0f;
    bool has_pos = false;
    int bone_count = 0;
    BoneSeg3D bones[kMaxSkeletonSegs]{};
};

struct WorldSnapshot {
    int32_t codm_pid = -1;
    uint64_t unity_base = 0;
    uint64_t match_game = 0;
    uint64_t local_ctrl = 0;
    uint64_t local_pawn = 0;
    uint64_t native_cam = 0;
    bool has_vp = false;
    float vp[16]{};
    float cam_fwd_x = 0.0f;
    float cam_fwd_y = 0.0f;
    float cam_fwd_z = 1.0f;
    int32_t local_chip_skill = 0;
    int32_t local_ult_skill = 0;
    int32_t local_wild_skill = 0;
    int32_t local_small_skill = 0;
    bool has_cam_pos = false;
    byte_mem::Vec3 cam_pos{};
    bool has_local_pos = false;
    byte_mem::Vec3 local_pos{};
    int total_real = 0;
    int total_bots = 0;
    std::vector<PawnSnapshot> enemies;
    std::vector<std::string> udp_endpoints;
    std::string skill_decode_status;
    std::string aim_lock_status;
    bool aim_is_writable = false;
    bool local_is_firing = false;
    bool local_is_aiming = false;
};

struct OrigCollider {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    uint16_t hit_group = 0;
};

struct OrigPawnBounds {
    float melee_r = 0.0f;
    float bx = 0.0f;
    float by = 0.0f;
    float bz = 0.0f;
};

struct TouchEvent {
    float x = 0.0f;
    float y = 0.0f;
    bool down = false;
};

// Smooth Finger Touch-Drag Scroll State (pure public ImGui API — zero accidental toggles while scrolling!)
struct TouchScrollState {
    bool active = false;         // Finger went down inside the scroll pane
    bool dragging = false;       // Vertical drag exceeded threshold -> actively scrolling
    bool suppress_clicks = false;// True on release frame after a scroll drag
    bool slider_locked = false;  // True while a horizontal slider owns the drag
    ImVec2 start_pos{0, 0};
    ImVec2 last_pos{0, 0};
    float velocity = 0.0f;       // px/sec for smooth inertial coasting after finger lift
    int last_page = -1;
};

struct EngineState {
    std::atomic<bool> running{false};
    std::atomic<bool> exit_requested{false};
    std::atomic<bool> streamproof_flag{false};
    std::atomic<int> screen_w{2712};
    std::atomic<int> screen_h{1220};
    std::atomic<int> display_rot{1};

    std::string dev_path = "/dev/diag_ipc0";

    std::mutex win_mtx;
    ANativeWindow* active_win = nullptr;
    ANativeWindow* pending_win = nullptr;
    bool has_pending_win = false;

    std::mutex cfg_mtx;
    OverlayConfig cfg;

    std::mutex snap_mtx;
    WorldSnapshot snap;

    std::mutex touch_mtx;
    std::vector<TouchEvent> touch_queue;
    std::string touch_dev_name = "scanning...";
    bool touch_active = false;
    float last_touch_x = 0.0f;
    float last_touch_y = 0.0f;
    // Runtime-decoded IL2CPP 1-hop / 2-hop field chain (100% read-only ARM64 decode)
    struct FieldChain {
        bool valid = false;
        int hops = 0;
        uint32_t off1 = 0;
        uint32_t off2 = 0;
    };

    enum AimFieldKind {
        AIM_KIND_NONE = 0,
        AIM_KIND_QUAT = 1,       // Unity Quaternion {x,y,z,w}
        AIM_KIND_EULER_PY = 2,   // Unity Euler {pitch, yaw, (roll)} in degrees
        AIM_KIND_EULER_YP = 3    // Reversed {yaw, pitch} in degrees
    };

    struct AimCand {
        bool on_ctrl = false;    // false = LocalPawn, true = LocalController
        int hops = 1;            // 1 = base+off1, 2 = *(base+off1)+off2
        uint32_t off1 = 0;
        uint32_t off2 = 0;
        AimFieldKind kind = AIM_KIND_NONE;
        bool yaw_360 = false;
        bool pitch_neg_up = true;
        bool from_setter = false;
        bool rejected_ro = false; // Rejected because live +1.8 deg nudge didn't move ws.vp!
        float last_delta_deg = 0.0f;
    };

    struct AimFieldTarget {
        bool valid = false;
        bool writable_verified = false;
        bool on_ctrl = false;
        int hops = 1;
        uint32_t off1 = 0;
        uint32_t off2 = 0;
        AimFieldKind kind = AIM_KIND_NONE;
        bool yaw_360 = false;
        bool pitch_neg_up = true;
        float yaw_sign = 1.0f;   // +1 normal, -1 inverted if camera moved opposite to nudge
    };

    // Live write-verify nudge state machine (prevents locking read-only shadows like Pawn+0x3C0!)
    struct WriteVerifyState {
        bool testing = false;
        size_t cand_idx = 0;
        int ticks_left = 0;
        uint64_t test_addr = 0;
        uint8_t orig_bytes[16]{};
        uint32_t orig_len = 0;
        float base_cam_yaw = 0.0f;
        float base_cam_pitch = 0.0f;
        float nudged_yaw = 0.0f;
        float nudged_pitch = 0.0f;
    };

    bool decoders_ready = false;
    FieldChain chain_chip_skill{};
    FieldChain chain_ult_skill{};
    FieldChain chain_wild_skill{};
    FieldChain chain_small_skill{};
    FieldChain chain_cur_weapon{};
    FieldChain chain_is_aiming{};
    FieldChain chain_is_firing{};

    std::vector<AimCand> setter_cands;    // Directly decoded from Pawn::set_AimRotation
    std::vector<AimCand> pose1_cands;     // Found at camera pose 1
    std::vector<AimCand> verified_cands;  // Passed pose-2 match, ready for live write-verify
    bool scan_has_pose1 = false;
    float scan_pose1_pitch = 0.0f;
    float scan_pose1_yaw = 0.0f;
    WriteVerifyState wv{};
    AimFieldTarget aim_field{};

    std::string skill_decode_status = "waiting...";
    std::string aim_decode_status = "waiting...";

    std::atomic<bool> rescan_aim_req{false};
    std::atomic<bool> dump_probe_req{false};

    std::mutex skill_map_mtx;
    std::unordered_map<int32_t, std::string> custom_skill_exact;
    std::unordered_map<int32_t, std::string> custom_skill_family;

    std::atomic<int> collider_tr_off{-1};

    std::unordered_map<uint64_t, CachedPawnBones> bone_cache;
    uint32_t reader_tick = 0;

    std::unordered_map<uint64_t, OrigCollider> orig_colliders;
    std::unordered_map<uint64_t, OrigPawnBounds> orig_bounds;
    bool hitbox_applied_any = false;
    std::atomic<bool> force_restore_hitboxes{false};

    std::mutex toast_mtx;
    std::string toast_msg;
    std::chrono::steady_clock::time_point toast_until{};
    std::atomic<pid_t> record_pid{-1};
    std::string record_path;

    // Stage 2.7/2.8 GPU Composite Screenshot handshake
    std::atomic<bool> shot_requested{false};
    std::mutex shot_mtx;
    bool shot_ready = false;
    int shot_w = 0;
    int shot_h = 0;
    bool shot_include_overlay = true;
    std::vector<uint8_t> shot_rgba;

    // Stage 2.8 System Stretch Screen (wm size) tracker
    std::atomic<bool> stretch_applied{false};
    int applied_stretch_preset = -1;
    int phys_disp_w = 0;
    int phys_disp_h = 0;

    // Stage 2.11 Locked Target (for Closest Lock HUD + Soft Aimlock)
    struct LockedTarget {
        bool valid = false;
        float sx = 0.0f;
        float sy = 0.0f;
        float dist_m = 0.0f;
        float hp = 0.0f;
        bool is_bot = false;
        std::string nick;
    };
    std::mutex lock_mtx;
    LockedTarget locked_target{};

    ImFont* body_font = nullptr;
    ImFont* title_font = nullptr;
    TouchScrollState scroll{};

    std::thread render_thread;
    std::thread reader_thread;
    std::thread touch_thread;
};

static EngineState g_eng;

static void SetToast(const std::string& msg, int duration_ms = 2600) {
    std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
    g_eng.toast_msg = msg;
    g_eng.toast_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(duration_ms);
}

static void SaveConfigToFile(const OverlayConfig& c) {
    FILE* f = std::fopen(kConfigPath, "w");
    if (!f) {
        SetToast("Save failed");
        return;
    }
    std::fprintf(f, "cfg_ver=%d\n", kConfigVersion);
    std::fprintf(f, "theme_id=%d\n", c.theme_id);
    std::fprintf(f, "ui_alpha=%.3f\n", c.ui_alpha);
    std::fprintf(f, "streamproof=%d\n", c.streamproof ? 1 : 0);
    std::fprintf(f, "touch_rot=%d\n", c.touch_rot_override);
    std::fprintf(f, "esp_enabled=%d\n", c.esp_enabled ? 1 : 0);
    std::fprintf(f, "esp_style=%d\n", c.esp_style);
    std::fprintf(f, "esp_box=%d\n", c.esp_box ? 1 : 0);
    std::fprintf(f, "esp_skeleton=%d\n", c.esp_skeleton ? 1 : 0);
    std::fprintf(f, "esp_line=%d\n", c.esp_line ? 1 : 0);
    std::fprintf(f, "esp_line_target=%d\n", c.esp_line_target);
    std::fprintf(f, "esp_name=%d\n", c.esp_name ? 1 : 0);
    std::fprintf(f, "esp_distance=%d\n", c.esp_distance ? 1 : 0);
    std::fprintf(f, "esp_health=%d\n", c.esp_health ? 1 : 0);
    std::fprintf(f, "esp_count=%d\n", c.esp_count ? 1 : 0);
    std::fprintf(f, "esp_alert=%d\n", c.esp_alert ? 1 : 0);
    std::fprintf(f, "hide_bots=%d\n", c.hide_bots ? 1 : 0);
    std::fprintf(f, "crosshair_fov=%d\n", c.crosshair_fov ? 1 : 0);
    std::fprintf(f, "crosshair_type=%d\n", c.crosshair_type);
    std::fprintf(f, "fov_radius=%.1f\n", c.fov_radius);
    std::fprintf(f, "skel_thick=%.2f\n", c.skel_thick);
    std::fprintf(f, "radar_enabled=%d\n", c.radar_enabled ? 1 : 0);
    std::fprintf(f, "radar_rotate=%d\n", c.radar_rotate ? 1 : 0);
    std::fprintf(f, "radar_range=%.1f\n", c.radar_range);
    std::fprintf(f, "radar_size=%.1f\n", c.radar_size);
    std::fprintf(f, "hitbox_enabled=%d\n", c.hitbox_enabled ? 1 : 0);
    std::fprintf(f, "hitbox_head=%.2f\n", c.hitbox_head);
    std::fprintf(f, "hitbox_body=%.2f\n", c.hitbox_body);
    std::fprintf(f, "esp_filled_box=%d\n", c.esp_filled_box ? 1 : 0);
    std::fprintf(f, "esp_skill=%d\n", c.esp_skill ? 1 : 0);
    std::fprintf(f, "esp_closest_lock=%d\n", c.esp_closest_lock ? 1 : 0);
    std::fprintf(f, "esp_threat_warn=%d\n", c.esp_threat_warn ? 1 : 0);
    std::fprintf(f, "threat_dist_m=%.1f\n", c.threat_dist_m);
    std::fprintf(f, "soft_aim_enabled=%d\n", c.soft_aim_enabled ? 1 : 0);
    std::fprintf(f, "soft_aim_trigger=%d\n", c.soft_aim_trigger);
    std::fprintf(f, "soft_aim_bone=%d\n", c.soft_aim_bone);
    std::fprintf(f, "soft_aim_fov=%.1f\n", c.soft_aim_fov);
    std::fprintf(f, "soft_aim_smooth=%.2f\n", c.soft_aim_smooth);
    std::fprintf(f, "soft_aim_max_step=%.2f\n", c.soft_aim_max_step);
    std::fprintf(f, "soft_aim_max_dist=%.1f\n", c.soft_aim_max_dist);
    std::fprintf(f, "soft_aim_skip_bots=%d\n", c.soft_aim_skip_bots ? 1 : 0);
    std::fprintf(f, "soft_aim_humanize=%d\n", c.soft_aim_humanize ? 1 : 0);
    std::fprintf(f, "stretch_preset=%d\n", c.stretch_preset);
    std::fprintf(f, "server_hud=%d\n", c.server_hud ? 1 : 0);
    std::fclose(f);
    SetToast("Config saved!");
}

static void LoadConfigFromFile(OverlayConfig& c) {
    std::ifstream ifs(kConfigPath);
    if (!ifs.is_open()) return;

    std::vector<std::pair<std::string, std::string>> kvs;
    std::string line;
    int found_ver = 0;
    while (std::getline(ifs, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        if (k == "cfg_ver") found_ver = std::atoi(v.c_str());
        kvs.emplace_back(std::move(k), std::move(v));
    }
    // Ignore pre-2.6 saved files so old auto-enabled flags don't re-open everything
    if (found_ver != kConfigVersion) return;

    for (const auto& kv : kvs) {
        const std::string& k = kv.first;
        const int iv = std::atoi(kv.second.c_str());
        const float fv = static_cast<float>(std::atof(kv.second.c_str()));
        if (k == "theme_id") c.theme_id = std::clamp(iv, 0, THEME_COUNT - 1);
        else if (k == "ui_alpha") c.ui_alpha = std::clamp(fv, 0.55f, 1.0f);
        else if (k == "streamproof") c.streamproof = (iv != 0);
        else if (k == "touch_rot") c.touch_rot_override = std::clamp(iv, -1, 3);
        else if (k == "esp_enabled") c.esp_enabled = (iv != 0);
        else if (k == "esp_style") c.esp_style = std::clamp(iv, 0, 1);
        else if (k == "esp_box") c.esp_box = (iv != 0);
        else if (k == "esp_skeleton") c.esp_skeleton = (iv != 0);
        else if (k == "esp_line") c.esp_line = (iv != 0);
        else if (k == "esp_line_target") c.esp_line_target = std::clamp(iv, 0, 2);
        else if (k == "esp_name") c.esp_name = (iv != 0);
        else if (k == "esp_distance") c.esp_distance = (iv != 0);
        else if (k == "esp_health") c.esp_health = (iv != 0);
        else if (k == "esp_count") c.esp_count = (iv != 0);
        else if (k == "esp_alert") c.esp_alert = (iv != 0);
        else if (k == "hide_bots") c.hide_bots = (iv != 0);
        else if (k == "crosshair_fov") c.crosshair_fov = (iv != 0);
        else if (k == "crosshair_type") c.crosshair_type = std::clamp(iv, 0, 2);
        else if (k == "fov_radius") c.fov_radius = std::clamp(fv, 40.0f, 420.0f);
        else if (k == "skel_thick") c.skel_thick = std::clamp(fv, 1.0f, 3.5f);
        else if (k == "radar_enabled") c.radar_enabled = (iv != 0);
        else if (k == "radar_rotate") c.radar_rotate = (iv != 0);
        else if (k == "radar_range") c.radar_range = std::clamp(fv, 40.0f, 350.0f);
        else if (k == "radar_size") c.radar_size = std::clamp(fv, 130.0f, 300.0f);
        else if (k == "hitbox_enabled") c.hitbox_enabled = (iv != 0);
        else if (k == "hitbox_head") c.hitbox_head = std::clamp(fv, 1.0f, 6.0f);
        else if (k == "hitbox_body") c.hitbox_body = std::clamp(fv, 1.0f, 6.0f);
        else if (k == "esp_filled_box") c.esp_filled_box = (iv != 0);
        else if (k == "esp_skill") c.esp_skill = (iv != 0);
        else if (k == "esp_closest_lock") c.esp_closest_lock = (iv != 0);
        else if (k == "esp_threat_warn") c.esp_threat_warn = (iv != 0);
        else if (k == "threat_dist_m") c.threat_dist_m = std::clamp(fv, 10.0f, 60.0f);
        else if (k == "soft_aim_enabled") c.soft_aim_enabled = (iv != 0);
        else if (k == "soft_aim_trigger") c.soft_aim_trigger = std::clamp(iv, 0, 3);
        else if (k == "soft_aim_bone") c.soft_aim_bone = std::clamp(iv, 0, 2);
        else if (k == "soft_aim_fov") c.soft_aim_fov = std::clamp(fv, 40.0f, 360.0f);
        else if (k == "soft_aim_smooth") c.soft_aim_smooth = std::clamp(fv, 2.0f, 20.0f);
        else if (k == "soft_aim_max_step") c.soft_aim_max_step = std::clamp(fv, 0.5f, 8.0f);
        else if (k == "soft_aim_max_dist") c.soft_aim_max_dist = std::clamp(fv, 20.0f, 260.0f);
        else if (k == "soft_aim_skip_bots") c.soft_aim_skip_bots = (iv != 0);
        else if (k == "soft_aim_humanize") c.soft_aim_humanize = (iv != 0);
        else if (k == "stretch_preset") c.stretch_preset = std::clamp(iv, 0, 2);
        else if (k == "server_hud") c.server_hud = (iv != 0);
    }
    // Safety: never auto-stretch display on cold boot; user toggles Stretch ON explicitly
    c.stretch_enabled = false;
    // Always launch with menu closed until user taps the Dynamic Island pill
    c.menu_open = false;
}

static void TriggerRootScreenshot() {
    g_eng.shot_requested.store(true, std::memory_order_release);
    SetToast("Capturing composite PNG...", 1600);
}

static void QueryPhysicalWmSize(int& out_w, int& out_h) {
    if (g_eng.phys_disp_w > 200 && g_eng.phys_disp_h > 200) {
        out_w = g_eng.phys_disp_w;
        out_h = g_eng.phys_disp_h;
        return;
    }
    FILE* fp = popen("wm size 2>/dev/null", "r");
    if (fp) {
        char buf[256];
        while (std::fgets(buf, sizeof(buf), fp)) {
            if (std::strstr(buf, "Physical size:")) {
                int pw = 0, ph = 0;
                if (std::sscanf(std::strchr(buf, ':') + 1, " %dx%d", &pw, &ph) == 2 && pw > 200 && ph > 200) {
                    g_eng.phys_disp_w = pw;
                    g_eng.phys_disp_h = ph;
                    break;
                }
            }
        }
        pclose(fp);
    }
    if (g_eng.phys_disp_w <= 200 || g_eng.phys_disp_h <= 200) {
        const int cw = g_eng.screen_w.load();
        const int ch = g_eng.screen_h.load();
        g_eng.phys_disp_w = std::min(cw, ch);
        g_eng.phys_disp_h = std::max(cw, ch);
    }
    out_w = g_eng.phys_disp_w;
    out_h = g_eng.phys_disp_h;
}

static void ApplyStretchScreenState(bool enable, int preset) {
    if (!enable) {
        if (g_eng.stretch_applied.exchange(false)) {
            g_eng.applied_stretch_preset = -1;
            std::thread([]() {
                std::system("wm size reset >/dev/null 2>&1");
            }).detach();
            SetToast("Display reset to native");
        }
        return;
    }
    if (g_eng.stretch_applied.load() && g_eng.applied_stretch_preset == preset) return;
    int pw = 1220, ph = 2712;
    QueryPhysicalWmSize(pw, ph);
    // Keep short edge crisp, reduce long edge so landscape aspect ratio widens (16:10, 4:3, iPad)
    const int short_e = std::min(pw, ph);
    const int long_e  = std::max(pw, ph);
    float target_ratio = 1.60f; // 16:10 Wide
    if (preset == 1) target_ratio = 1.45f; // 4:3 Stretched
    else if (preset == 2) target_ratio = 1.333f; // iPad 4:3
    int new_long = std::clamp(static_cast<int>(std::lround(static_cast<float>(short_e) * target_ratio)),
                              short_e + 120, long_e);
    new_long = (new_long / 4) * 4;
    const int out_w = (pw < ph) ? short_e : new_long;
    const int out_h = (pw < ph) ? new_long : short_e;

    g_eng.stretch_applied.store(true);
    g_eng.applied_stretch_preset = preset;
    std::thread([out_w, out_h]() {
        char cmd[128];
        std::snprintf(cmd, sizeof(cmd), "wm size %dx%d >/dev/null 2>&1", out_w, out_h);
        std::system(cmd);
    }).detach();
    char msg[64];
    std::snprintf(msg, sizeof(msg), "Stretch %dx%d applied", out_w, out_h);
    SetToast(msg);
}

static void LoadCustomSkillMap(bool show_toast = false) {
    std::unordered_map<int32_t, std::string> exact;
    std::unordered_map<int32_t, std::string> family;
    std::ifstream ifs(kSkillMapPath);
    int loaded = 0;
    if (ifs.is_open()) {
        std::string line;
        while (std::getline(ifs, line)) {
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string ks = line.substr(0, eq);
            std::string vs = line.substr(eq + 1);
            while (!vs.empty() && (vs.back() == '\r' || vs.back() == '\n' || vs.back() == ' ')) vs.pop_back();
            size_t lead = 0;
            while (lead < vs.size() && vs[lead] == ' ') ++lead;
            vs = vs.substr(lead);
            const int32_t id = std::atoi(ks.c_str());
            if (id > 0 && !vs.empty()) {
                exact[id] = vs;
                if (id >= 100000000) family[id / 100] = vs;
                else if (id >= 1500000 && id < 1600000) family[id] = vs;
                ++loaded;
            }
        }
    }
    {
        std::lock_guard<std::mutex> lk(g_eng.skill_map_mtx);
        g_eng.custom_skill_exact.swap(exact);
        g_eng.custom_skill_family.swap(family);
    }
    if (show_toast) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "Loaded %d skill names", loaded);
        SetToast(buf);
    }
}

static std::string FormatOperatorSkillLabel(int32_t chip_id, int32_t ult_id,
                                            int32_t wild_id, int32_t small_id) {
    int32_t id = 0;
    if (chip_id > 0 && chip_id < 2000000000) id = chip_id;
    else if (ult_id > 0 && ult_id < 2000000000) id = ult_id;
    else if (wild_id > 0 && wild_id < 2000000000) id = wild_id;
    else if (small_id > 0 && small_id < 2000000000) id = small_id;
    if (id <= 0) return "";

    // 1. Live dictionary (/data/local/tmp/byte_skills.ini) overrides everything (exact OR 7-digit family id/100)
    {
        std::lock_guard<std::mutex> lk(g_eng.skill_map_mtx);
        auto it = g_eng.custom_skill_exact.find(id);
        if (it != g_eng.custom_skill_exact.end()) return it->second;
        if (id >= 100000000) {
            auto itf = g_eng.custom_skill_family.find(id / 100);
            if (itf != g_eng.custom_skill_family.end()) return itf->second;
        }
    }

    char buf[28];
    if (id >= 150000000 && id < 160000000) {
        // Show clean family#tier (e.g. "BR:039-L5" for 150003905) until mapped in byte_skills.ini
        std::snprintf(buf, sizeof(buf), "BR:%03d", (id / 100) % 1000);
    } else {
        std::snprintf(buf, sizeof(buf), "SK:%d", id);
    }
    return std::string(buf);
}

static void ToggleRootScreenRecord() {
    const pid_t cur = g_eng.record_pid.load();
    if (cur > 0) {
        kill(cur, SIGINT);
        g_eng.record_pid.store(-1);
        std::string saved = g_eng.record_path;
        std::thread([cur, saved]() {
            int st = 0;
            waitpid(cur, &st, 0);
            if (!saved.empty()) {
                char cmd[512];
                std::snprintf(cmd, sizeof(cmd),
                              "am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d 'file://%s' >/dev/null 2>&1",
                              saved.c_str());
                std::system(cmd);
            }
        }).detach();
        SetToast("Recording saved to Movies/");
        return;
    }

    const std::time_t now = std::time(nullptr);
    char path[128];
    std::snprintf(path, sizeof(path), "/sdcard/Movies/REC_%lld.mp4",
                  static_cast<long long>(now));
    std::system("mkdir -p /sdcard/Movies");

    pid_t pid = fork();
    if (pid == 0) {
        execl("/system/bin/screenrecord", "screenrecord", "--time-limit", "180", path, nullptr);
        _exit(127);
    } else if (pid > 0) {
        g_eng.record_path = path;
        g_eng.record_pid.store(pid);
        SetToast("Recording started (full display)...");
    } else {
        SetToast("Record start failed");
    }
}

static inline bool TestBit(const uint8_t* bits, int bit) {
    return (bits[bit / 8] & (1u << (bit % 8))) != 0;
}

template <typename T>
static inline bool WriteVal(const byte_mem::Client& cli, uint64_t addr, const T& val) {
    return cli.WriteRaw(addr, &val, static_cast<uint32_t>(sizeof(T)));
}

static inline float Vec3Dist(const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static bool IsPlausibleWorldCoord(const byte_mem::Vec3& v) {
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    const float mag2 = v.x * v.x + v.y * v.y + v.z * v.z;
    return mag2 > 0.001f && std::fabs(v.x) < 15000.0f &&
           std::fabs(v.y) < 15000.0f && std::fabs(v.z) < 15000.0f;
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

    const double det_x =
        b0  * (a11 * a22 - a12 * a21) -
        a01 * (b1  * a22 - a12 * b2 ) +
        a02 * (b1  * a21 - a11 * b2 );
    const double det_y =
        a00 * (b1  * a22 - a12 * b2 ) -
        b0  * (a10 * a22 - a12 * a20) +
        a02 * (a10 * b2  - b1  * a20);
    const double det_z =
        a00 * (a11 * b2  - b1  * a21) -
        a01 * (a10 * b2  - b1  * a20) +
        b0  * (a10 * a21 - a11 * a20);

    byte_mem::Vec3 cam{
        static_cast<float>(det_x / det),
        static_cast<float>(det_y / det),
        static_cast<float>(det_z / det)
    };
    if (!IsPlausibleWorldCoord(cam)) return false;
    out_cam = cam;
    return true;
}

static bool ReadLockedTransform(const byte_mem::Client& cli, uint64_t managed_tr,
                                byte_mem::Vec3& out_pos) {
    managed_tr = byte_mem::Client::UntagUserPtr(managed_tr);
    if (!byte_mem::Client::IsLikelyUserPtr(managed_tr)) return false;

    uint64_t native_tr = 0;
    if (!cli.Read<uint64_t>(managed_tr + 0x10ULL, native_tr)) return false;
    native_tr = byte_mem::Client::UntagUserPtr(native_tr);
    if (!byte_mem::Client::IsLikelyUserPtr(native_tr)) return false;

    uint64_t tr_data = 0;
    int32_t index = -1;
    if (!cli.Read<uint64_t>(native_tr + codm::kTransformAccessOff, tr_data)) return false;
    if (!cli.Read<int32_t>(native_tr + codm::kTransformAccessOff + 8ULL, index)) return false;
    tr_data = byte_mem::Client::UntagUserPtr(tr_data);
    if (!byte_mem::Client::IsLikelyUserPtr(tr_data) || index < 0 || index > 65535) return false;

    uint64_t p_matrices = 0;
    uint64_t p_indices = 0;
    if (!cli.Read<uint64_t>(tr_data + codm::kTransformMatricesOff, p_matrices)) return false;
    if (!cli.Read<uint64_t>(tr_data + codm::kTransformIndicesOff, p_indices)) return false;
    p_matrices = byte_mem::Client::UntagUserPtr(p_matrices);
    p_indices = byte_mem::Client::UntagUserPtr(p_indices);
    if (!byte_mem::Client::IsLikelyUserPtr(p_matrices) ||
        !byte_mem::Client::IsLikelyUserPtr(p_indices)) {
        return false;
    }

    byte_mem::UnityMatrix34 cur_mat{};
    if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(index) * codm::kTransformMatrixStride,
                     &cur_mat, sizeof(cur_mat))) {
        return false;
    }

    byte_mem::Vec3 result{ cur_mat.vec0.x, cur_mat.vec0.y, cur_mat.vec0.z };
    int32_t parent_idx = -1;
    if (!cli.Read<int32_t>(p_indices + static_cast<uint64_t>(index) * sizeof(int32_t), parent_idx)) {
        return false;
    }

    int hops = 0;
    while (parent_idx >= 0 && parent_idx < 65536 && hops < 64) {
        byte_mem::UnityMatrix34 pm{};
        if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(parent_idx) * codm::kTransformMatrixStride,
                         &pm, sizeof(pm))) {
            return false;
        }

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
        if (!cli.Read<int32_t>(p_indices + static_cast<uint64_t>(parent_idx) * sizeof(int32_t),
                               next_idx)) {
            return false;
        }
        if (next_idx == parent_idx) break;
        parent_idx = next_idx;
        ++hops;
    }

    if (!IsPlausibleWorldCoord(result)) return false;
    out_pos = result;
    return true;
}

static bool ReadPawnFieldTransform(const byte_mem::Client& cli, uint64_t pawn,
                                   uint64_t field_off, byte_mem::Vec3& out_pos,
                                   uint64_t* out_tr_ptr = nullptr) {
    uint64_t tr = 0;
    if (!cli.Read<uint64_t>(pawn + field_off, tr)) return false;
    tr = byte_mem::Client::UntagUserPtr(tr);
    if (!byte_mem::Client::IsLikelyUserPtr(tr)) return false;
    if (out_tr_ptr) *out_tr_ptr = tr;
    return ReadLockedTransform(cli, tr, out_pos);
}

static bool ReadColliderBoneExternal(const byte_mem::Client& cli, uint64_t collider,
                                     uint64_t transform_klass, const byte_mem::Vec3& ref_head,
                                     const byte_mem::Vec3& ref_root, byte_mem::Vec3& out_pos) {
    collider = byte_mem::Client::UntagUserPtr(collider);
    if (!byte_mem::Client::IsLikelyUserPtr(collider) || !transform_klass) return false;

    auto try_off = [&](int off) -> bool {
        uint64_t cand = 0;
        if (!cli.Read<uint64_t>(collider + static_cast<uint64_t>(off), cand)) return false;
        cand = byte_mem::Client::UntagUserPtr(cand);
        if (!byte_mem::Client::IsLikelyUserPtr(cand)) return false;
        uint64_t klass = 0;
        if (!cli.Read<uint64_t>(cand, klass)) return false;
        klass = byte_mem::Client::UntagUserPtr(klass);
        if (klass != transform_klass) return false;
        byte_mem::Vec3 p{};
        if (!ReadLockedTransform(cli, cand, p)) return false;
        if (Vec3Dist(p, ref_head) > 2.2f || Vec3Dist(p, ref_root) > 2.4f) return false;
        out_pos = p;
        return true;
    };

    const int cached = g_eng.collider_tr_off.load(std::memory_order_acquire);
    if (cached >= 0) return try_off(cached);

    static constexpr int kCandidates[] = {
        0x40, 0x38, 0x48, 0x30, 0x50, 0x28, 0x58, 0x60, 0x68, 0x20, 0x18, 0x10
    };
    for (int off : kCandidates) {
        if (try_off(off)) {
            g_eng.collider_tr_off.store(off, std::memory_order_release);
            return true;
        }
    }
    return false;
}

static void BuildExternalSkeleton(const byte_mem::Client& cli, uint64_t pawn,
                                  uint64_t head_tr, const byte_mem::Vec3& head_world,
                                  const byte_mem::Vec3& root_world, PawnSnapshot& ps) {
    ps.bone_count = 0;
    auto add_bone = [&](const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
        if (ps.bone_count >= kMaxSkeletonSegs) return;
        if (!IsPlausibleWorldCoord(a) || !IsPlausibleWorldCoord(b)) return;
        const float seg_len = Vec3Dist(a, b);
        if (!std::isfinite(seg_len) || seg_len < 0.02f || seg_len > 0.85f) return;
        ps.bones[ps.bone_count++] = BoneSeg3D{ a, b };
    };
    auto add_chain = [&](const byte_mem::Vec3* pts, const bool* ok, int n) {
        int prev = -1;
        for (int k = 0; k < n; ++k) {
            if (!ok[k]) continue;
            if (prev >= 0) add_bone(pts[prev], pts[k]);
            prev = k;
        }
    };

    byte_mem::Vec3 d_neck{}, d_spine{}, d_hips{};
    const bool has_neck  = ReadPawnFieldTransform(cli, pawn, codm::kPawnNeckBone,  d_neck)
                           && Vec3Dist(d_neck, head_world) < 0.65f;
    const bool has_spine = ReadPawnFieldTransform(cli, pawn, codm::kPawnSpineBone, d_spine)
                           && Vec3Dist(d_spine, head_world) < 1.15f;
    const bool has_hips  = ReadPawnFieldTransform(cli, pawn, codm::kPawnHipsBone,  d_hips)
                           && Vec3Dist(d_hips, root_world) < 1.35f;

    uint64_t tr_klass = 0;
    if (byte_mem::Client::IsLikelyUserPtr(head_tr)) {
        cli.Read<uint64_t>(head_tr, tr_klass);
        tr_klass = byte_mem::Client::UntagUserPtr(tr_klass);
    }

    auto& bc = g_eng.bone_cache[pawn];
    bc.last_seen_tick = g_eng.reader_tick;

    bool built_full = false;
    byte_mem::Vec3 bm[codm::bone_map::kBoneCount]{};
    bool bm_ok[codm::bone_map::kBoneCount]{};
    bool has_col_arms = false;

    if (byte_mem::Client::IsLikelyUserPtr(tr_klass)) {
        uint64_t col_list = 0;
        if (cli.Read<uint64_t>(pawn + codm::kPawnColliderList, col_list)) {
            col_list = byte_mem::Client::UntagUserPtr(col_list);
            if (byte_mem::Client::IsLikelyUserPtr(col_list)) {
                uint64_t col_items = 0;
                int32_t col_cnt = 0;
                cli.Read<uint64_t>(col_list + 0x10ULL, col_items);
                cli.Read<int32_t>(col_list + 0x18ULL, col_cnt);
                col_items = byte_mem::Client::UntagUserPtr(col_items);
                if (byte_mem::Client::IsLikelyUserPtr(col_items) &&
                    col_cnt >= codm::bone_map::kBoneCount && col_cnt <= 48) {
                    uint64_t slot_ptrs[codm::bone_map::kBoneCount]{};
                    if (cli.ReadRaw(col_items + 0x20ULL, slot_ptrs, sizeof(slot_ptrs))) {
                        for (int bi = 0; bi < codm::bone_map::kBoneCount; ++bi) {
                            byte_mem::Vec3 raw_p{};
                            bool ok = ReadColliderBoneExternal(cli, slot_ptrs[bi], tr_klass, head_world, root_world, raw_p);
                            if (ok) {
                                byte_mem::Vec3 rel{ raw_p.x - root_world.x, raw_p.y - root_world.y, raw_p.z - root_world.z };
                                if (bc.has_slot[bi] && bc.stale_cnt[bi] < 3 && Vec3Dist(rel, bc.rel_off[bi]) > 0.55f) {
                                    bm[bi] = { root_world.x + bc.rel_off[bi].x, root_world.y + bc.rel_off[bi].y, root_world.z + bc.rel_off[bi].z };
                                    bm_ok[bi] = true;
                                    ++bc.stale_cnt[bi];
                                } else {
                                    bc.rel_off[bi] = rel;
                                    bc.has_slot[bi] = true;
                                    bc.stale_cnt[bi] = 0;
                                    bm[bi] = raw_p;
                                    bm_ok[bi] = true;
                                }
                            } else if (bc.has_slot[bi] && bc.stale_cnt[bi] < 3) {
                                bm[bi] = { root_world.x + bc.rel_off[bi].x, root_world.y + bc.rel_off[bi].y, root_world.z + bc.rel_off[bi].z };
                                bm_ok[bi] = true;
                                ++bc.stale_cnt[bi];
                            }
                        }

                        const bool head_aligned = bm_ok[codm::bone_map::kHead] &&
                            Vec3Dist(bm[codm::bone_map::kHead], head_world) < 0.75f;
                        const bool neck_aligned = bm_ok[codm::bone_map::kNeck] && has_neck &&
                            Vec3Dist(bm[codm::bone_map::kNeck], d_neck) < 0.75f;

                        if (head_aligned || neck_aligned) {
                            const byte_mem::Vec3 head_p = bm_ok[codm::bone_map::kHead] ? bm[codm::bone_map::kHead] : head_world;
                            const bool neck_v = bm_ok[codm::bone_map::kNeck] || has_neck;
                            const byte_mem::Vec3 neck_p = bm_ok[codm::bone_map::kNeck] ? bm[codm::bone_map::kNeck] : d_neck;
                            const bool body_v = bm_ok[codm::bone_map::kBody] || has_spine;
                            const byte_mem::Vec3 body_p = bm_ok[codm::bone_map::kBody] ? bm[codm::bone_map::kBody] : d_spine;
                            const bool hips_v = bm_ok[codm::bone_map::kHips] || has_hips;
                            const byte_mem::Vec3 hips_p = bm_ok[codm::bone_map::kHips] ? bm[codm::bone_map::kHips] : d_hips;

                            if (neck_v) add_bone(head_p, neck_p);
                            if (neck_v && body_v) add_bone(neck_p, body_p);
                            else if (!neck_v && body_v) add_bone(head_p, body_p);
                            if (body_v && hips_v) add_bone(body_p, hips_p);

                            byte_mem::Vec3 l_arm[4] = { neck_p, bm[codm::bone_map::kLeftUpperArm], bm[codm::bone_map::kLeftArm], bm[codm::bone_map::kLeftHand] };
                            bool l_arm_ok[4] = { neck_v, bm_ok[codm::bone_map::kLeftUpperArm], bm_ok[codm::bone_map::kLeftArm], bm_ok[codm::bone_map::kLeftHand] };
                            add_chain(l_arm, l_arm_ok, 4);

                            byte_mem::Vec3 r_arm[4] = { neck_p, bm[codm::bone_map::kRightUpperArm], bm[codm::bone_map::kRightArm], bm[codm::bone_map::kRightHand] };
                            bool r_arm_ok[4] = { neck_v, bm_ok[codm::bone_map::kRightUpperArm], bm_ok[codm::bone_map::kRightArm], bm_ok[codm::bone_map::kRightHand] };
                            add_chain(r_arm, r_arm_ok, 4);

                            byte_mem::Vec3 l_leg[4] = { hips_p, bm[codm::bone_map::kLeftThigh], bm[codm::bone_map::kLeftCalf], bm[codm::bone_map::kLeftToe] };
                            bool l_leg_ok[4] = { hips_v, bm_ok[codm::bone_map::kLeftThigh], bm_ok[codm::bone_map::kLeftCalf], bm_ok[codm::bone_map::kLeftToe] };
                            add_chain(l_leg, l_leg_ok, 4);

                            byte_mem::Vec3 r_leg[4] = { hips_p, bm[codm::bone_map::kRightThigh], bm[codm::bone_map::kRightCalf], bm[codm::bone_map::kRightToe] };
                            bool r_leg_ok[4] = { hips_v, bm_ok[codm::bone_map::kRightThigh], bm_ok[codm::bone_map::kRightCalf], bm_ok[codm::bone_map::kRightToe] };
                            add_chain(r_leg, r_leg_ok, 4);

                            built_full = (ps.bone_count >= 3);
                        } else {
                            has_col_arms = bm_ok[codm::bone_map::kLeftHand] || bm_ok[codm::bone_map::kRightHand];
                        }
                    }
                }
            }
        }
    }

    if (!built_full && has_neck && has_spine && has_hips) {
        add_bone(head_world, d_neck);
        add_bone(d_neck, d_spine);
        add_bone(d_spine, d_hips);

        if (has_col_arms) {
            byte_mem::Vec3 l_arm[4] = { d_neck, bm[codm::bone_map::kLeftUpperArm], bm[codm::bone_map::kLeftArm], bm[codm::bone_map::kLeftHand] };
            bool l_ok[4] = {
                true,
                bm_ok[codm::bone_map::kLeftUpperArm] && Vec3Dist(bm[codm::bone_map::kLeftUpperArm], d_neck) < 1.2f,
                bm_ok[codm::bone_map::kLeftArm] && Vec3Dist(bm[codm::bone_map::kLeftArm], d_neck) < 1.2f,
                bm_ok[codm::bone_map::kLeftHand] && Vec3Dist(bm[codm::bone_map::kLeftHand], d_neck) < 1.2f
            };
            add_chain(l_arm, l_ok, 4);

            byte_mem::Vec3 r_arm[4] = { d_neck, bm[codm::bone_map::kRightUpperArm], bm[codm::bone_map::kRightArm], bm[codm::bone_map::kRightHand] };
            bool r_ok[4] = {
                true,
                bm_ok[codm::bone_map::kRightUpperArm] && Vec3Dist(bm[codm::bone_map::kRightUpperArm], d_neck) < 1.2f,
                bm_ok[codm::bone_map::kRightArm] && Vec3Dist(bm[codm::bone_map::kRightArm], d_neck) < 1.2f,
                bm_ok[codm::bone_map::kRightHand] && Vec3Dist(bm[codm::bone_map::kRightHand], d_neck) < 1.2f
            };
            add_chain(r_arm, r_ok, 4);
        }

        byte_mem::Vec3 l_ank{}, r_ank{};
        if (ReadPawnFieldTransform(cli, pawn, codm::kPawnLeftAnkleBone, l_ank) &&
            ReadPawnFieldTransform(cli, pawn, codm::kPawnRightAnkleBone, r_ank)) {
            byte_mem::Vec3 l_knee{ (l_ank.x + d_hips.x) * 0.5f, (l_ank.y + d_hips.y) * 0.5f, (l_ank.z + d_hips.z) * 0.5f };
            byte_mem::Vec3 r_knee{ (r_ank.x + d_hips.x) * 0.5f, (r_ank.y + d_hips.y) * 0.5f, (r_ank.z + d_hips.z) * 0.5f };
            add_bone(d_hips, l_knee);
            add_bone(l_knee, l_ank);
            add_bone(d_hips, r_knee);
            add_bone(r_knee, r_ank);
        }
    }
}

static inline ClipPt4 TransformToClip4(const float m[16], const byte_mem::Vec3& p) {
    return ClipPt4{
        m[0] * p.x + m[4] * p.y + m[8]  * p.z + m[12],
        m[1] * p.x + m[5] * p.y + m[9]  * p.z + m[13],
        m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15]
    };
}

static inline bool ProjectColMajor(const float m[16], const byte_mem::Vec3& w,
                                   float screen_w, float screen_h,
                                   float& out_sx, float& out_sy, float& out_w) {
    const ClipPt4 c = TransformToClip4(m, w);
    out_w = c.w;
    if (!std::isfinite(c.w) || c.w <= 0.01f) return false;
    const float inv_w = 1.0f / c.w;
    const float sx = (c.x * inv_w + 1.0f) * 0.5f * screen_w;
    const float sy = (1.0f - c.y * inv_w) * 0.5f * screen_h;
    if (!std::isfinite(sx) || !std::isfinite(sy)) return false;
    out_sx = sx;
    out_sy = sy;
    return true;
}

static std::vector<std::string> ReadActiveUdpEndpoints(int32_t pid) {
    std::vector<std::string> res;
    if (pid <= 0) return res;
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/net/udp", pid);
    std::ifstream ifs(path);
    if (!ifs.is_open()) return res;

    std::string line;
    std::getline(ifs, line);
    while (std::getline(ifs, line)) {
        std::istringstream iss(line);
        std::string sl, local_addr, rem_addr;
        if (!(iss >> sl >> local_addr >> rem_addr)) continue;
        unsigned int ip = 0, port = 0;
        if (std::sscanf(rem_addr.c_str(), "%8X:%4X", &ip, &port) == 2 && ip != 0 && port != 0) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u:%u",
                          (ip & 0xFFu), ((ip >> 8) & 0xFFu),
                          ((ip >> 16) & 0xFFu), ((ip >> 24) & 0xFFu), port);
            if (std::find(res.begin(), res.end(), buf) == res.end()) {
                res.emplace_back(buf);
                if (res.size() >= 6) break;
            }
        }
    }
    return res;
}

static void RestoreAllHitboxes(byte_mem::Client& cli) {
    if (!g_eng.hitbox_applied_any) return;
    for (const auto& kv : g_eng.orig_colliders) {
        const uint64_t ac = kv.first;
        const OrigCollider& oc = kv.second;
        WriteVal(cli, ac + codm::kColliderBoxX, oc.x);
        WriteVal(cli, ac + codm::kColliderBoxY, oc.y);
        WriteVal(cli, ac + codm::kColliderBoxZ, oc.z);
    }
    for (const auto& kv : g_eng.orig_bounds) {
        const uint64_t pawn = kv.first;
        const OrigPawnBounds& ob = kv.second;
        if (ob.melee_r > 0.01f) WriteVal(cli, pawn + codm::kPawnMeleeRadius, ob.melee_r);
        if (ob.bx > 0.01f) WriteVal(cli, pawn + codm::kPawnBoundsX, ob.bx);
        if (ob.by > 0.01f) WriteVal(cli, pawn + codm::kPawnBoundsY, ob.by);
        if (ob.bz > 0.01f) WriteVal(cli, pawn + codm::kPawnBoundsZ, ob.bz);
    }
    g_eng.orig_colliders.clear();
    g_eng.orig_bounds.clear();
    g_eng.hitbox_applied_any = false;
}

static void ApplyHitboxesForPawn(byte_mem::Client& cli, uint64_t pawn,
                                 const OverlayConfig& cfg) {
    if (!byte_mem::Client::IsLikelyUserPtr(pawn)) return;

    const float m_head = std::clamp(cfg.hitbox_head, 1.0f, 6.0f);
    const float m_body = std::clamp(cfg.hitbox_body, 1.0f, 6.0f);
    const float max_m  = std::max(m_head, m_body);

    auto it_b = g_eng.orig_bounds.find(pawn);
    if (it_b == g_eng.orig_bounds.end()) {
        OrigPawnBounds ob{};
        if (cli.Read<float>(pawn + codm::kPawnMeleeRadius, ob.melee_r) &&
            cli.Read<float>(pawn + codm::kPawnBoundsX, ob.bx) &&
            cli.Read<float>(pawn + codm::kPawnBoundsY, ob.by) &&
            cli.Read<float>(pawn + codm::kPawnBoundsZ, ob.bz) &&
            std::isfinite(ob.melee_r) && std::isfinite(ob.bx) &&
            std::isfinite(ob.by) && std::isfinite(ob.bz)) {
            it_b = g_eng.orig_bounds.emplace(pawn, ob).first;
        }
    }
    if (it_b != g_eng.orig_bounds.end()) {
        const auto& ob = it_b->second;
        if (ob.melee_r > 0.05f && ob.melee_r < 25.0f) WriteVal(cli, pawn + codm::kPawnMeleeRadius, ob.melee_r * max_m);
        if (ob.bx > 0.05f && ob.bx < 25.0f) WriteVal(cli, pawn + codm::kPawnBoundsX, ob.bx * max_m);
        if (ob.by > 0.05f && ob.by < 25.0f) WriteVal(cli, pawn + codm::kPawnBoundsY, ob.by * max_m);
        if (ob.bz > 0.05f && ob.bz < 25.0f) WriteVal(cli, pawn + codm::kPawnBoundsZ, ob.bz * max_m);
        g_eng.hitbox_applied_any = true;
    }

    uint64_t col_list = 0;
    if (!cli.Read<uint64_t>(pawn + codm::kPawnColliderList, col_list)) return;
    col_list = byte_mem::Client::UntagUserPtr(col_list);
    if (!byte_mem::Client::IsLikelyUserPtr(col_list)) return;

    uint64_t items = 0;
    int32_t count = 0;
    cli.Read<uint64_t>(col_list + 0x10ULL, items);
    cli.Read<int32_t>(col_list + 0x18ULL, count);
    items = byte_mem::Client::UntagUserPtr(items);
    if (!byte_mem::Client::IsLikelyUserPtr(items) || count <= 0 || count > 32) return;

    for (int i = 0; i < count; ++i) {
        uint64_t ac = 0;
        if (!cli.Read<uint64_t>(items + 0x20ULL + static_cast<uint64_t>(i) * 8ULL, ac)) continue;
        ac = byte_mem::Client::UntagUserPtr(ac);
        if (!byte_mem::Client::IsLikelyUserPtr(ac)) continue;

        auto it_c = g_eng.orig_colliders.find(ac);
        if (it_c == g_eng.orig_colliders.end()) {
            OrigCollider oc{};
            if (cli.Read<float>(ac + codm::kColliderBoxX, oc.x) &&
                cli.Read<float>(ac + codm::kColliderBoxY, oc.y) &&
                cli.Read<float>(ac + codm::kColliderBoxZ, oc.z) &&
                cli.Read<uint16_t>(ac + codm::kColliderHitGroup, oc.hit_group) &&
                std::isfinite(oc.x) && std::isfinite(oc.y) && std::isfinite(oc.z)) {
                it_c = g_eng.orig_colliders.emplace(ac, oc).first;
            } else {
                continue;
            }
        }
        const auto& oc = it_c->second;
        const bool is_head = (oc.hit_group == 1 || oc.hit_group == 2);
        const float mult = is_head ? m_head : m_body;
        if (oc.x > 0.001f && oc.x < 20.0f) WriteVal(cli, ac + codm::kColliderBoxX, oc.x * mult);
        if (oc.y > 0.001f && oc.y < 20.0f) WriteVal(cli, ac + codm::kColliderBoxY, oc.y * mult);
        if (oc.z > 0.001f && oc.z < 20.0f) WriteVal(cli, ac + codm::kColliderBoxZ, oc.z * mult);
        g_eng.hitbox_applied_any = true;
    }
}

// =========================================================================
// Root Linux /dev/input/event* Read-Only Touch Reader (Menu & Radar UI Only - Zero Touch Injection!)
// =========================================================================
static int OpenTouchscreenDevice(int& out_min_x, int& out_max_x,
                                 int& out_min_y, int& out_max_y,
                                 std::string& out_name) {
    DIR* dir = opendir("/dev/input");
    if (!dir) return -1;

    int best_fd = -1;
    int best_area = 0;

    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        if (std::strncmp(ent->d_name, "event", 5) != 0) continue;
        std::string path = std::string("/dev/input/") + ent->d_name;
        int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;

        uint8_t ev_bits[(EV_MAX + 7) / 8]{};
        uint8_t abs_bits[(ABS_MAX + 7) / 8]{};
        if (ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) >= 0 &&
            TestBit(ev_bits, EV_ABS) &&
            ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) >= 0 &&
            TestBit(abs_bits, ABS_MT_POSITION_X) &&
            TestBit(abs_bits, ABS_MT_POSITION_Y)) {
            struct input_absinfo abs_x{};
            struct input_absinfo abs_y{};
            if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &abs_x) == 0 &&
                ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &abs_y) == 0 &&
                abs_x.maximum > 100 && abs_y.maximum > 100) {
                const int area = (abs_x.maximum - abs_x.minimum) + (abs_y.maximum - abs_y.minimum);
                if (area > best_area) {
                    if (best_fd >= 0) close(best_fd);
                    best_fd = fd;
                    best_area = area;
                    out_min_x = abs_x.minimum;
                    out_max_x = abs_x.maximum;
                    out_min_y = abs_y.minimum;
                    out_max_y = abs_y.maximum;
                    char name[128] = "touchscreen";
                    ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
                    out_name = std::string(ent->d_name) + " (" + name + ")";
                    continue;
                }
            }
        }
        close(fd);
    }
    closedir(dir);
    return best_fd;
}

static void TouchThreadMain() {
    prctl(PR_SET_NAME, "InputReader", 0, 0, 0);
    int min_x = 0, max_x = 1220, min_y = 0, max_y = 2712;
    std::string dev_name = "not found";
    int fd = OpenTouchscreenDevice(min_x, max_x, min_y, max_y, dev_name);
    {
        std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
        g_eng.touch_dev_name = dev_name;
    }
    if (fd < 0) return;

    int cur_slot = 0;
    int raw_x = 0;
    int raw_y = 0;
    bool slot0_down = false;
    bool dirty = false;

    while (g_eng.running.load(std::memory_order_relaxed)) {
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        int pr = poll(&pfd, 1, 50);
        if (pr <= 0) continue;

        struct input_event evs[64];
        ssize_t n = read(fd, evs, sizeof(evs));
        if (n <= 0) continue;
        const size_t count = static_cast<size_t>(n) / sizeof(struct input_event);

        for (size_t i = 0; i < count; ++i) {
            const auto& e = evs[i];
            if (e.type == EV_ABS) {
                if (e.code == ABS_MT_SLOT) {
                    cur_slot = e.value;
                } else if (cur_slot == 0) {
                    if (e.code == ABS_MT_TRACKING_ID) {
                        slot0_down = (e.value >= 0);
                        dirty = true;
                    } else if (e.code == ABS_MT_POSITION_X) {
                        raw_x = e.value;
                        dirty = true;
                    } else if (e.code == ABS_MT_POSITION_Y) {
                        raw_y = e.value;
                        dirty = true;
                    }
                }
            } else if (e.type == EV_KEY && e.code == BTN_TOUCH) {
                slot0_down = (e.value != 0);
                dirty = true;
            } else if (e.type == EV_SYN && e.code == SYN_REPORT && dirty) {
                dirty = false;
                const float nx = std::clamp(
                    static_cast<float>(raw_x - min_x) / static_cast<float>(std::max(1, max_x - min_x)),
                    0.0f, 1.0f);
                const float ny = std::clamp(
                    static_cast<float>(raw_y - min_y) / static_cast<float>(std::max(1, max_y - min_y)),
                    0.0f, 1.0f);

                const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
                const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
                int rot = g_eng.display_rot.load(std::memory_order_relaxed);
                {
                    std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
                    if (g_eng.cfg.touch_rot_override >= 0 && g_eng.cfg.touch_rot_override <= 3) {
                        rot = g_eng.cfg.touch_rot_override;
                    }
                }

                float sx = nx * sw;
                float sy = ny * sh;
                if (rot == 1) { sx = ny * sw; sy = (1.0f - nx) * sh; }
                else if (rot == 2) { sx = (1.0f - nx) * sw; sy = (1.0f - ny) * sh; }
                else if (rot == 3) { sx = (1.0f - ny) * sw; sy = nx * sh; }

                std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
                if (g_eng.touch_queue.size() < 64) {
                    g_eng.touch_queue.push_back(TouchEvent{ sx, sy, slot0_down });
                }
                g_eng.touch_active = slot0_down;
                g_eng.last_touch_x = sx;
                g_eng.last_touch_y = sy;
            }
        }
    }
    close(fd);
}

// =========================================================================
// Stage 2.11 Deep 96-Insn ARM64 Decoders + Live Write-Verified Soft Aimlock
// =========================================================================
static inline float WrapAngle180(float deg) {
    float a = std::fmod(deg + 180.0f, 360.0f);
    if (a < 0.0f) a += 360.0f;
    return a - 180.0f;
}

static inline float WrapAngle360(float deg) {
    float a = std::fmod(deg, 360.0f);
    if (a < 0.0f) a += 360.0f;
    return a;
}

static inline void DirToUnityPitchYaw(float dx, float dy, float dz, float& out_pitch, float& out_yaw) {
    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!std::isfinite(len) || len < 1e-5f) { out_pitch = 0.0f; out_yaw = 0.0f; return; }
    const float nx = dx / len;
    const float ny = std::clamp(dy / len, -1.0f, 1.0f);
    const float nz = dz / len;
    out_yaw   = std::atan2(nx, nz) * (180.0f / kPi);
    out_pitch = -std::asin(ny) * (180.0f / kPi);
}

static inline void UnityEulerToQuat(float pitch_deg, float yaw_deg, float out_q[4]) {
    const float hp = pitch_deg * (kPi / 180.0f) * 0.5f;
    const float hy = yaw_deg   * (kPi / 180.0f) * 0.5f;
    const float sp = std::sin(hp), cp = std::cos(hp);
    const float sy = std::sin(hy), cy = std::cos(hy);
    out_q[0] =  cy * sp;
    out_q[1] =  sy * cp;
    out_q[2] = -sy * sp;
    out_q[3] =  cy * cp;
}

static inline void QuatToUnityFwd(const float q[4], float& fx, float& fy, float& fz) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    fx = 2.0f * (x * z + w * y);
    fy = 2.0f * (y * z - w * x);
    fz = 1.0f - 2.0f * (x * x + y * y);
}

static EngineState::FieldChain DecodeIl2CppPtrGetter(const byte_mem::Client& cli,
                                                     uint64_t unity_base, uint64_t rva) {
    EngineState::FieldChain res{};
    if (!unity_base || !rva) return res;
    uint64_t pc = unity_base + rva;
    for (int hop = 0; hop < 3; ++hop) {
        uint32_t insns[32]{};
        if (!cli.ReadRaw(pc, insns, sizeof(insns))) break;
        if ((insns[0] & 0xFC000000u) == 0x14000000u) {
            int32_t imm26 = static_cast<int32_t>(insns[0] & 0x03FFFFFFu);
            if (imm26 & 0x02000000) imm26 |= ~0x03FFFFFF;
            pc = static_cast<uint64_t>(static_cast<int64_t>(pc) + static_cast<int64_t>(imm26) * 4LL);
            continue;
        }
        bool from_x0[32]{};
        uint32_t ptr_off[32]{};
        bool is_ptr[32]{};
        from_x0[0] = true;
        for (int i = 0; i < 32; ++i) {
            const uint32_t insn = insns[i];
            if (insn == 0xD65F03C0u) break;
            if ((insn & 0xFFE0FFE0u) == 0xAA0003E0u) {
                const uint32_t rd = insn & 31u, rm = (insn >> 16) & 31u;
                if (rd < 31u && rm < 31u) { from_x0[rd] = from_x0[rm]; is_ptr[rd] = is_ptr[rm]; ptr_off[rd] = ptr_off[rm]; }
                continue;
            }
            if ((insn & 0xFFC00000u) == 0xF9400000u) {
                const uint32_t rt = insn & 31u, rn = (insn >> 5) & 31u;
                const uint32_t off = ((insn >> 10) & 0xFFFu) * 8u;
                if (rt < 31u && rn < 31u && from_x0[rn] && off >= 0x10u && off <= 0x2400u) {
                    if (rt == 0u) {
                        if (!is_ptr[rn]) { res.valid = true; res.hops = 1; res.off1 = off; return res; }
                        else { res.valid = true; res.hops = 2; res.off1 = ptr_off[rn]; res.off2 = off; return res; }
                    }
                    if (!is_ptr[rn]) { from_x0[rt] = true; is_ptr[rt] = true; ptr_off[rt] = off; }
                }
            }
        }
        break;
    }
    return res;
}

static EngineState::FieldChain DecodeIl2CppScalarGetter(const byte_mem::Client& cli,
                                                        uint64_t unity_base, uint64_t rva,
                                                        bool is_bool, uint32_t fallback_off) {
    EngineState::FieldChain res{};
    if (unity_base != 0 && rva != 0) {
        uint64_t pc = unity_base + rva;
        for (int branch_hops = 0; branch_hops < 3; ++branch_hops) {
            uint32_t insns[48]{};
            if (!cli.ReadRaw(pc, insns, sizeof(insns))) break;

            if ((insns[0] & 0xFC000000u) == 0x14000000u) {
                int32_t imm26 = static_cast<int32_t>(insns[0] & 0x03FFFFFFu);
                if (imm26 & 0x02000000) imm26 |= ~0x03FFFFFF;
                pc = static_cast<uint64_t>(static_cast<int64_t>(pc) + static_cast<int64_t>(imm26) * 4LL);
                continue;
            }

            bool reg_from_x0[32]{};
            uint32_t reg_ptr_off[32]{};
            uint32_t reg_add_off[32]{};
            bool reg_is_ptr[32]{};
            reg_from_x0[0] = true;

            for (int i = 0; i < 48; ++i) {
                const uint32_t insn = insns[i];
                if (insn == 0xD65F03C0u) break;

                // Recognize BL Pawn::get_CurrentWeapon -> result in X0 is [this + m_CurrentWeapon]!
                if ((insn & 0xFC000000u) == 0x94000000u) {
                    int32_t imm26 = static_cast<int32_t>(insn & 0x03FFFFFFu);
                    if (imm26 & 0x02000000) imm26 |= ~0x03FFFFFF;
                    const uint64_t target = static_cast<uint64_t>(static_cast<int64_t>(pc + static_cast<uint64_t>(i) * 4ULL) + static_cast<int64_t>(imm26) * 4LL);
                    // Clear caller-saved regs X0..X15
                    for (int r = 0; r < 16; ++r) { reg_from_x0[r] = false; reg_is_ptr[r] = false; }
                    if (target == unity_base + codm::kRvaPawnGetCurrentWeapon &&
                        g_eng.chain_cur_weapon.valid && g_eng.chain_cur_weapon.hops == 1) {
                        reg_from_x0[0] = true;
                        reg_is_ptr[0]  = true;
                        reg_ptr_off[0] = g_eng.chain_cur_weapon.off1;
                        reg_add_off[0] = 0;
                    }
                    continue;
                }

                if ((insn & 0xFFE0FFE0u) == 0xAA0003E0u) {
                    const uint32_t rd = insn & 31u;
                    const uint32_t rm = (insn >> 16) & 31u;
                    if (rd < 31u && rm < 31u) {
                        reg_from_x0[rd] = reg_from_x0[rm];
                        reg_is_ptr[rd]  = reg_is_ptr[rm];
                        reg_ptr_off[rd] = reg_ptr_off[rm];
                        reg_add_off[rd] = reg_add_off[rm];
                    }
                    continue;
                }
                if ((insn & 0xFFC00000u) == 0x91000000u) {
                    const uint32_t rd = insn & 31u;
                    const uint32_t rn = (insn >> 5) & 31u;
                    const uint32_t imm12 = (insn >> 10) & 0xFFFu;
                    if (rd < 31u && rn < 31u && reg_from_x0[rn] && !reg_is_ptr[rn]) {
                        reg_from_x0[rd] = true;
                        reg_is_ptr[rd]  = false;
                        reg_add_off[rd] = reg_add_off[rn] + imm12;
                    }
                    continue;
                }
                if ((insn & 0xFFC00000u) == 0xF9400000u) {
                    const uint32_t rt = insn & 31u;
                    const uint32_t rn = (insn >> 5) & 31u;
                    const uint32_t off = ((insn >> 10) & 0xFFFu) * 8u;
                    if (rt < 31u && rn < 31u && reg_from_x0[rn] && !reg_is_ptr[rn] &&
                        off >= 0x10u && off <= 0x2400u) {
                        reg_from_x0[rt] = true;
                        reg_is_ptr[rt]  = true;
                        reg_ptr_off[rt] = reg_add_off[rn] + off;
                        reg_add_off[rt] = 0;
                    }
                    continue;
                }

                if (is_bool) {
                    if ((insn & 0xFFC00000u) == 0x39400000u) {
                        const uint32_t rt = insn & 31u;
                        const uint32_t rn = (insn >> 5) & 31u;
                        const uint32_t off = (insn >> 10) & 0xFFFu;
                        if (rt < 16u && rn < 31u && reg_from_x0[rn]) {
                            if (!reg_is_ptr[rn]) {
                                const uint32_t total = reg_add_off[rn] + off;
                                if (total >= 0x10u && total <= 0x2800u) {
                                    res.valid = true; res.hops = 1; res.off1 = total;
                                    return res;
                                }
                            } else if (off >= 0x10u && off <= 0x1800u) {
                                res.valid = true; res.hops = 2; res.off1 = reg_ptr_off[rn]; res.off2 = off;
                                return res;
                            }
                        }
                    }
                } else {
                    if ((insn & 0xFFC00000u) == 0xB9400000u || (insn & 0xFFC00000u) == 0xB9800000u) {
                        const uint32_t rt = insn & 31u;
                        const uint32_t rn = (insn >> 5) & 31u;
                        const uint32_t off = ((insn >> 10) & 0xFFFu) * 4u;
                        if (rt == 0u && rn < 31u && reg_from_x0[rn]) {
                            if (!reg_is_ptr[rn]) {
                                const uint32_t total = reg_add_off[rn] + off;
                                if (total >= 0x10u && total <= 0x2400u) {
                                    res.valid = true; res.hops = 1; res.off1 = total;
                                    return res;
                                }
                            } else if (off <= 0x1800u) {
                                res.valid = true; res.hops = 2; res.off1 = reg_ptr_off[rn]; res.off2 = off;
                                return res;
                            }
                        }
                    }
                }
            }
            break;
        }
    }

    if (fallback_off != 0) {
        res.valid = true; res.hops = 1; res.off1 = fallback_off;
    }
    return res;
}

static int32_t ReadIntChain(const byte_mem::Client& cli, uint64_t obj, const EngineState::FieldChain& ch) {
    if (!ch.valid || !byte_mem::Client::IsLikelyUserPtr(obj)) return 0;
    int32_t val = 0;
    if (ch.hops == 1) {
        if (cli.Read<int32_t>(obj + static_cast<uint64_t>(ch.off1), val)) return val;
    } else if (ch.hops == 2) {
        uint64_t sub = 0;
        if (cli.Read<uint64_t>(obj + static_cast<uint64_t>(ch.off1), sub)) {
            sub = byte_mem::Client::UntagUserPtr(sub);
            if (byte_mem::Client::IsLikelyUserPtr(sub) &&
                cli.Read<int32_t>(sub + static_cast<uint64_t>(ch.off2), val)) {
                return val;
            }
        }
    }
    return 0;
}

static bool ReadBoolChain(const byte_mem::Client& cli, uint64_t obj, const EngineState::FieldChain& ch) {
    if (!ch.valid || !byte_mem::Client::IsLikelyUserPtr(obj)) return false;
    uint8_t val = 0;
    if (ch.hops == 1) {
        if (cli.Read<uint8_t>(obj + static_cast<uint64_t>(ch.off1), val)) return val != 0;
    } else if (ch.hops == 2) {
        uint64_t sub = 0;
        if (cli.Read<uint64_t>(obj + static_cast<uint64_t>(ch.off1), sub)) {
            sub = byte_mem::Client::UntagUserPtr(sub);
            if (byte_mem::Client::IsLikelyUserPtr(sub) &&
                cli.Read<uint8_t>(sub + static_cast<uint64_t>(ch.off2), val)) {
                return val != 0;
            }
        }
    }
    return false;
}

// Deep 96-instruction ARM64 decoder for Pawn::set_AimRotation (scans past all 4 float.IsNaN checks!)
static void DecodeAimRotationSetterCands(const byte_mem::Client& cli, uint64_t unity_base, uint64_t rva,
                                         std::vector<EngineState::AimCand>& out_cands) {
    out_cands.clear();
    if (!unity_base || !rva) return;

    auto add_unique = [&](const EngineState::AimCand& c) {
        for (const auto& ex : out_cands) {
            if (ex.on_ctrl == c.on_ctrl && ex.hops == c.hops && ex.off1 == c.off1 &&
                ex.off2 == c.off2 && ex.kind == c.kind) return;
        }
        out_cands.push_back(c);
    };

    uint64_t pc = unity_base + rva;
    for (int hop = 0; hop < 3; ++hop) {
        uint32_t insns[96]{};
        if (!cli.ReadRaw(pc, insns, sizeof(insns))) break;

        if ((insns[0] & 0xFC000000u) == 0x14000000u) {
            int32_t imm26 = static_cast<int32_t>(insns[0] & 0x03FFFFFFu);
            if (imm26 & 0x02000000) imm26 |= ~0x03FFFFFF;
            pc = static_cast<uint64_t>(static_cast<int64_t>(pc) + static_cast<int64_t>(imm26) * 4LL);
            continue;
        }

        bool reg_from_x0[32]{};
        bool reg_is_ptr[32]{};
        uint32_t reg_ptr_off[32]{};
        uint32_t reg_add_off[32]{};
        reg_from_x0[0] = true;

        for (int i = 0; i < 96; ++i) {
            const uint32_t insn = insns[i];
            if (insn == 0xD65F03C0u) break; // RET

            // BL: clear caller-saved X0..X15, keep callee-saved X19..X28 (where X19 holds `this`!)
            if ((insn & 0xFC000000u) == 0x94000000u) {
                for (int r = 0; r < 16; ++r) { reg_from_x0[r] = false; reg_is_ptr[r] = false; }
                continue;
            }
            // MOV Xd, Xn
            if ((insn & 0xFFE0FFE0u) == 0xAA0003E0u) {
                const uint32_t rd = insn & 31u, rm = (insn >> 16) & 31u;
                if (rd < 31u && rm < 31u) {
                    reg_from_x0[rd] = reg_from_x0[rm];
                    reg_is_ptr[rd]  = reg_is_ptr[rm];
                    reg_ptr_off[rd] = reg_ptr_off[rm];
                    reg_add_off[rd] = reg_add_off[rm];
                }
                continue;
            }
            // ADD Xd, Xn, #imm12
            if ((insn & 0xFFC00000u) == 0x91000000u) {
                const uint32_t rd = insn & 31u, rn = (insn >> 5) & 31u;
                const uint32_t imm12 = (insn >> 10) & 0xFFFu;
                if (rd < 31u && rn < 31u && reg_from_x0[rn] && !reg_is_ptr[rn]) {
                    reg_from_x0[rd] = true;
                    reg_is_ptr[rd]  = false;
                    reg_add_off[rd] = reg_add_off[rn] + imm12;
                }
                continue;
            }
            // LDR Xt, [Xn, #uimm12*8]
            if ((insn & 0xFFC00000u) == 0xF9400000u) {
                const uint32_t rt = insn & 31u, rn = (insn >> 5) & 31u;
                const uint32_t off = ((insn >> 10) & 0xFFFu) * 8u;
                if (rt < 31u && rn < 31u && reg_from_x0[rn] && !reg_is_ptr[rn] &&
                    off >= 0x10u && off <= 0x2400u) {
                    reg_from_x0[rt] = true;
                    reg_is_ptr[rt]  = true;
                    reg_ptr_off[rt] = reg_add_off[rn] + off;
                    reg_add_off[rt] = 0;
                }
                continue;
            }
            // STR Qt, [Xn, #uimm12*16] (0x3D800000)
            if ((insn & 0xFFC00000u) == 0x3D800000u) {
                const uint32_t rn = (insn >> 5) & 31u;
                const uint32_t off = ((insn >> 10) & 0xFFFu) * 16u;
                if (rn < 31u && reg_from_x0[rn]) {
                    EngineState::AimCand c{};
                    c.kind = EngineState::AIM_KIND_QUAT;
                    c.from_setter = true;
                    if (!reg_is_ptr[rn]) { c.hops = 1; c.off1 = reg_add_off[rn] + off; }
                    else { c.hops = 2; c.off1 = reg_ptr_off[rn]; c.off2 = off; }
                    if (c.off1 >= 0x10u && c.off1 <= 0x2400u) add_unique(c);
                }
                continue;
            }
            // STP Dt1, Dt2, [Xn, #simm7*8] (0x6D000000)
            if ((insn & 0xFFC00000u) == 0x6D000000u) {
                const uint32_t rn = (insn >> 5) & 31u;
                int32_t imm7 = static_cast<int32_t>((insn >> 15) & 0x7Fu);
                if (imm7 & 0x40) imm7 |= ~0x7F;
                const int32_t off = imm7 * 8;
                if (rn < 31u && reg_from_x0[rn] && off >= 0) {
                    EngineState::AimCand c{};
                    c.kind = EngineState::AIM_KIND_QUAT;
                    c.from_setter = true;
                    if (!reg_is_ptr[rn]) { c.hops = 1; c.off1 = reg_add_off[rn] + static_cast<uint32_t>(off); }
                    else { c.hops = 2; c.off1 = reg_ptr_off[rn]; c.off2 = static_cast<uint32_t>(off); }
                    if (c.off1 >= 0x10u && c.off1 <= 0x2400u) add_unique(c);
                }
                continue;
            }
            // STP St1, St2, [Xn, #simm7*4] (0x2D000000) or STR St, [Xn, #uimm12*4] (0xBD000000)
            if ((insn & 0xFFC00000u) == 0x2D000000u || (insn & 0xFFC00000u) == 0xBD000000u) {
                const bool is_stp = ((insn & 0xFFC00000u) == 0x2D000000u);
                const uint32_t rn = (insn >> 5) & 31u;
                int32_t off = 0;
                if (is_stp) {
                    int32_t imm7 = static_cast<int32_t>((insn >> 15) & 0x7Fu);
                    if (imm7 & 0x40) imm7 |= ~0x7F;
                    off = imm7 * 4;
                } else {
                    off = static_cast<int32_t>(((insn >> 10) & 0xFFFu) * 4u);
                }
                if (rn < 31u && reg_from_x0[rn] && off >= 0) {
                    const uint32_t uoff = static_cast<uint32_t>(off);
                    EngineState::AimCand cq{};
                    cq.kind = EngineState::AIM_KIND_QUAT;
                    cq.from_setter = true;
                    if (!reg_is_ptr[rn]) { cq.hops = 1; cq.off1 = reg_add_off[rn] + uoff; }
                    else { cq.hops = 2; cq.off1 = reg_ptr_off[rn]; cq.off2 = uoff; }
                    if (cq.off1 >= 0x10u && cq.off1 <= 0x2400u) {
                        add_unique(cq);
                        EngineState::AimCand ce = cq;
                        ce.kind = EngineState::AIM_KIND_EULER_PY;
                        add_unique(ce);
                    }
                }
            }
        }
        break;
    }
}

static uint64_t ResolveCandAddr(const byte_mem::Client& cli, bool on_ctrl, int hops,
                                uint32_t off1, uint32_t off2,
                                uint64_t local_pawn, uint64_t local_ctrl) {
    const uint64_t base = on_ctrl ? local_ctrl : local_pawn;
    if (!byte_mem::Client::IsLikelyUserPtr(base)) return 0;
    if (hops == 1) return base + static_cast<uint64_t>(off1);
    if (hops == 2) {
        uint64_t sub = 0;
        if (!cli.Read<uint64_t>(base + static_cast<uint64_t>(off1), sub)) return 0;
        sub = byte_mem::Client::UntagUserPtr(sub);
        if (!byte_mem::Client::IsLikelyUserPtr(sub)) return 0;
        return sub + static_cast<uint64_t>(off2);
    }
    return 0;
}

static bool ReadAimAngles(const byte_mem::Client& cli, EngineState::AimFieldKind kind,
                          bool pitch_neg_up, uint64_t addr, float& out_pitch, float& out_yaw) {
    if (!byte_mem::Client::IsLikelyUserPtr(addr)) return false;
    if (kind == EngineState::AIM_KIND_QUAT) {
        float q[4]{};
        if (!cli.ReadRaw(addr, q, sizeof(q))) return false;
        const float n2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
        if (!std::isfinite(n2) || std::fabs(n2 - 1.0f) > 0.06f) return false;
        float fx = 0, fy = 0, fz = 1;
        QuatToUnityFwd(q, fx, fy, fz);
        DirToUnityPitchYaw(fx, fy, fz, out_pitch, out_yaw);
        return true;
    } else if (kind == EngineState::AIM_KIND_EULER_PY || kind == EngineState::AIM_KIND_EULER_YP) {
        float v[2]{};
        if (!cli.ReadRaw(addr, v, sizeof(v))) return false;
        if (!std::isfinite(v[0]) || !std::isfinite(v[1])) return false;
        const float raw_p = (kind == EngineState::AIM_KIND_EULER_PY) ? v[0] : v[1];
        const float raw_y = (kind == EngineState::AIM_KIND_EULER_PY) ? v[1] : v[0];
        if (std::fabs(raw_p) > 95.0f || std::fabs(raw_y) > 365.0f) return false;
        out_pitch = pitch_neg_up ? raw_p : -raw_p;
        out_yaw   = WrapAngle180(raw_y);
        return true;
    }
    return false;
}

static bool WriteAimAngles(const byte_mem::Client& cli, EngineState::AimFieldKind kind,
                           bool yaw_360, bool pitch_neg_up, uint64_t addr,
                           float pitch_deg, float yaw_deg) {
    if (!byte_mem::Client::IsLikelyUserPtr(addr)) return false;
    pitch_deg = std::clamp(pitch_deg, -85.0f, 85.0f);
    if (kind == EngineState::AIM_KIND_QUAT) {
        float q[4]{};
        UnityEulerToQuat(pitch_deg, WrapAngle180(yaw_deg), q);
        return cli.WriteRaw(addr, q, sizeof(q));
    } else if (kind == EngineState::AIM_KIND_EULER_PY || kind == EngineState::AIM_KIND_EULER_YP) {
        const float out_p = pitch_neg_up ? pitch_deg : -pitch_deg;
        const float out_y = yaw_360 ? WrapAngle360(yaw_deg) : WrapAngle180(yaw_deg);
        float v[2];
        if (kind == EngineState::AIM_KIND_EULER_PY) { v[0] = out_p; v[1] = out_y; }
        else { v[0] = out_y; v[1] = out_p; }
        return cli.WriteRaw(addr, v, sizeof(v));
    }
    return false;
}

// Stage 2.11 Deep 2-Pose Scanner: collects ALL matching candidates across Pawn, LocalCtrl, AND 1-hop sub-components!
static void StepDeepAimScanner(const byte_mem::Client& cli, uint64_t local_pawn, uint64_t local_ctrl,
                               float cam_pitch, float cam_yaw, float cam_fx, float cam_fy, float cam_fz) {
    auto scan_buf = [&](const float* buf, size_t n, bool on_ctrl, int hops, uint32_t off1_base,
                        std::vector<EngineState::AimCand>& out) {
        for (size_t i = 4; i + 4 <= n; ++i) {
            if (out.size() >= 180) return;
            const uint32_t cur_off = static_cast<uint32_t>(i * 4);
            const float f0 = buf[i], f1 = buf[i + 1], f2 = buf[i + 2], f3 = buf[i + 3];
            if (std::isfinite(f0) && std::isfinite(f1) && std::isfinite(f2) && std::isfinite(f3)) {
                const float n2 = f0 * f0 + f1 * f1 + f2 * f2 + f3 * f3;
                if (std::fabs(n2 - 1.0f) < 0.015f) {
                    float qfx = 0, qfy = 0, qfz = 1;
                    QuatToUnityFwd(&buf[i], qfx, qfy, qfz);
                    const float dot = qfx * cam_fx + qfy * cam_fy + qfz * cam_fz;
                    if (dot > 0.975f) {
                        EngineState::AimCand c{};
                        c.on_ctrl = on_ctrl;
                        c.hops = hops;
                        c.off1 = (hops == 1) ? cur_off : off1_base;
                        c.off2 = (hops == 1) ? 0u : cur_off;
                        c.kind = EngineState::AIM_KIND_QUAT;
                        out.push_back(c);
                    }
                }
            }
            if (std::isfinite(f0) && std::isfinite(f1)) {
                if (std::fabs(f0) <= 89.5f && std::fabs(f1) <= 360.5f && (std::fabs(f0) > 0.1f || std::fabs(f1) > 0.1f)) {
                    const float dy = std::fabs(WrapAngle180(f1 - cam_yaw));
                    if (dy < 6.0f && (std::fabs(f0 - cam_pitch) < 6.0f || std::fabs(-f0 - cam_pitch) < 6.0f)) {
                        EngineState::AimCand c{};
                        c.on_ctrl = on_ctrl;
                        c.hops = hops;
                        c.off1 = (hops == 1) ? cur_off : off1_base;
                        c.off2 = (hops == 1) ? 0u : cur_off;
                        c.kind = EngineState::AIM_KIND_EULER_PY;
                        c.yaw_360 = (f1 > 180.0f);
                        c.pitch_neg_up = (std::fabs(f0 - cam_pitch) < 6.0f);
                        out.push_back(c);
                    }
                }
                if (std::fabs(f1) <= 89.5f && std::fabs(f0) <= 360.5f && (std::fabs(f0) > 0.1f || std::fabs(f1) > 0.1f)) {
                    const float dy = std::fabs(WrapAngle180(f0 - cam_yaw));
                    if (dy < 6.0f && (std::fabs(f1 - cam_pitch) < 6.0f || std::fabs(-f1 - cam_pitch) < 6.0f)) {
                        EngineState::AimCand c{};
                        c.on_ctrl = on_ctrl;
                        c.hops = hops;
                        c.off1 = (hops == 1) ? cur_off : off1_base;
                        c.off2 = (hops == 1) ? 0u : cur_off;
                        c.kind = EngineState::AIM_KIND_EULER_YP;
                        c.yaw_360 = (f0 > 180.0f);
                        c.pitch_neg_up = (std::fabs(f1 - cam_pitch) < 6.0f);
                        out.push_back(c);
                    }
                }
            }
        }
    };

    if (!g_eng.scan_has_pose1) {
        g_eng.pose1_cands.clear();
        // Seed with decoded set_AimRotation candidates first!
        for (const auto& sc : g_eng.setter_cands) g_eng.pose1_cands.push_back(sc);

        std::vector<uint64_t> seen_sub;
        auto scan_obj_and_subs = [&](uint64_t base, bool on_ctrl, size_t direct_bytes, size_t ptr_scan_bytes) {
            if (!byte_mem::Client::IsLikelyUserPtr(base)) return;
            std::vector<uint8_t> raw(direct_bytes, 0);
            if (!cli.ReadRaw(base, raw.data(), static_cast<uint32_t>(direct_bytes))) return;
            scan_buf(reinterpret_cast<const float*>(raw.data()), direct_bytes / 4, on_ctrl, 1, 0, g_eng.pose1_cands);

            // Follow 1-hop sub-object pointers (CameraController / AimController / InputController)
            const size_t ptr_end = std::min(direct_bytes, ptr_scan_bytes);
            std::vector<float> sub_buf(0x280 / 4, 0.0f);
            for (size_t off = 0x18; off + 8 <= ptr_end; off += 8) {
                uint64_t ptr = 0;
                std::memcpy(&ptr, raw.data() + off, sizeof(ptr));
                ptr = byte_mem::Client::UntagUserPtr(ptr);
                if (!byte_mem::Client::IsLikelyUserPtr(ptr) || ptr == base || ptr == local_pawn || ptr == local_ctrl) continue;
                if (std::find(seen_sub.begin(), seen_sub.end(), ptr) != seen_sub.end()) continue;
                seen_sub.push_back(ptr);
                if (seen_sub.size() > 64) break;
                if (cli.ReadRaw(ptr, sub_buf.data(), static_cast<uint32_t>(sub_buf.size() * 4))) {
                    scan_buf(sub_buf.data(), sub_buf.size(), on_ctrl, 2, static_cast<uint32_t>(off), g_eng.pose1_cands);
                }
            }
        };

        scan_obj_and_subs(local_ctrl, true,  0x1000, 0x300);
        scan_obj_and_subs(local_pawn, false, 0x2400, 0x900);

        if (!g_eng.pose1_cands.empty()) {
            g_eng.scan_has_pose1 = true;
            g_eng.scan_pose1_pitch = cam_pitch;
            g_eng.scan_pose1_yaw   = cam_yaw;
            char sbuf[96];
            std::snprintf(sbuf, sizeof(sbuf), "Turn camera >8 deg (%zu pose-1 cands)", g_eng.pose1_cands.size());
            g_eng.aim_decode_status = sbuf;
        } else {
            g_eng.aim_decode_status = "Waiting for in-match pawn...";
        }
        return;
    }

    const float turned = std::hypot(cam_pitch - g_eng.scan_pose1_pitch, WrapAngle180(cam_yaw - g_eng.scan_pose1_yaw));
    if (turned < 8.0f) return;

    // Keep ALL pose-2 surviving candidates (do NOT stop at Pawn+0x3C0!)
    g_eng.verified_cands.clear();
    for (const auto& c : g_eng.pose1_cands) {
        const uint64_t addr = ResolveCandAddr(cli, c.on_ctrl, c.hops, c.off1, c.off2, local_pawn, local_ctrl);
        float rp = 0.0f, ry = 0.0f;
        if (ReadAimAngles(cli, c.kind, c.pitch_neg_up, addr, rp, ry)) {
            if (std::fabs(rp - cam_pitch) < 6.0f && std::fabs(WrapAngle180(ry - cam_yaw)) < 6.0f) {
                bool dup = false;
                for (const auto& ex : g_eng.verified_cands) {
                    if (ex.on_ctrl == c.on_ctrl && ex.hops == c.hops &&
                        ex.off1 == c.off1 && ex.off2 == c.off2 && ex.kind == c.kind) {
                        dup = true; break;
                    }
                }
                if (!dup && g_eng.verified_cands.size() < 32) {
                    g_eng.verified_cands.push_back(c);
                }
            }
        }
    }

    g_eng.scan_has_pose1 = false;
    g_eng.pose1_cands.clear();
    g_eng.wv = EngineState::WriteVerifyState{};

    if (!g_eng.verified_cands.empty()) {
        char sbuf[96];
        std::snprintf(sbuf, sizeof(sbuf), "Found %zu live cands - verifying write...", g_eng.verified_cands.size());
        g_eng.aim_decode_status = sbuf;
    } else {
        g_eng.aim_decode_status = "0 pose-2 matches - turn camera again";
    }
}

// Live +1.8 deg yaw write-verify test: automatically rejects read-only copies like Pawn+0x3C0!
static void StepWriteVerifyAim(const byte_mem::Client& cli, uint64_t local_pawn, uint64_t local_ctrl,
                               float cam_pitch, float cam_yaw) {
    if (g_eng.aim_field.writable_verified || g_eng.verified_cands.empty()) return;

    auto& wv = g_eng.wv;
    if (wv.testing) {
        // Keep nudging for ticks_left ticks so CODM renders at least 2 frames
        const auto& cand = g_eng.verified_cands[wv.cand_idx];
        const float moved_yaw = WrapAngle180(cam_yaw - wv.base_cam_yaw);
        if (--wv.ticks_left > 0) {
            WriteAimAngles(cli, cand.kind, cand.yaw_360, cand.pitch_neg_up,
                           wv.test_addr, wv.nudged_pitch, wv.nudged_yaw);
            return;
        }

        // Restore original bytes cleanly first
        if (wv.orig_len > 0) {
            cli.WriteRaw(wv.test_addr, wv.orig_bytes, wv.orig_len);
        }
        wv.testing = false;
        g_eng.verified_cands[wv.cand_idx].last_delta_deg = moved_yaw;

        // Did CODM's REAL rendered camera (ws.vp) actually rotate by 0.45..12 deg?
        if (std::fabs(moved_yaw) >= 0.45f && std::fabs(moved_yaw) <= 14.0f) {
            g_eng.aim_field.valid = true;
            g_eng.aim_field.writable_verified = true;
            g_eng.aim_field.on_ctrl = cand.on_ctrl;
            g_eng.aim_field.hops = cand.hops;
            g_eng.aim_field.off1 = cand.off1;
            g_eng.aim_field.off2 = cand.off2;
            g_eng.aim_field.kind = cand.kind;
            g_eng.aim_field.yaw_360 = cand.yaw_360;
            g_eng.aim_field.pitch_neg_up = cand.pitch_neg_up;
            g_eng.aim_field.yaw_sign = (moved_yaw >= 0.0f) ? 1.0f : -1.0f;

            char abuf[96];
            if (cand.hops == 2) {
                std::snprintf(abuf, sizeof(abuf), "WRITABLE [%s %s+0x%X->0x%X]",
                              cand.kind == EngineState::AIM_KIND_QUAT ? "QUAT" : "EULER",
                              cand.on_ctrl ? "Ctrl" : "Pawn", cand.off1, cand.off2);
            } else {
                std::snprintf(abuf, sizeof(abuf), "WRITABLE [%s %s+0x%X]",
                              cand.kind == EngineState::AIM_KIND_QUAT ? "QUAT" : "EULER",
                              cand.on_ctrl ? "Ctrl" : "Pawn", cand.off1);
            }
            g_eng.aim_decode_status = abuf;
            return;
        }

        // Didn't move ws.vp -> read-only shadow (like Pawn+0x3C0)! Reject and try next candidate!
        g_eng.verified_cands[wv.cand_idx].rejected_ro = true;
        ++wv.cand_idx;
    }

    // Start testing the next unrejected candidate
    while (wv.cand_idx < g_eng.verified_cands.size()) {
        const auto& cand = g_eng.verified_cands[wv.cand_idx];
        if (cand.rejected_ro) { ++wv.cand_idx; continue; }
        const uint64_t addr = ResolveCandAddr(cli, cand.on_ctrl, cand.hops, cand.off1, cand.off2, local_pawn, local_ctrl);
        float rp = 0.0f, ry = 0.0f;
        const uint32_t blen = (cand.kind == EngineState::AIM_KIND_QUAT) ? 16u : 8u;
        if (!byte_mem::Client::IsLikelyUserPtr(addr) ||
            !cli.ReadRaw(addr, wv.orig_bytes, blen) ||
            !ReadAimAngles(cli, cand.kind, cand.pitch_neg_up, addr, rp, ry)) {
            g_eng.verified_cands[wv.cand_idx].rejected_ro = true;
            ++wv.cand_idx;
            continue;
        }

        wv.testing = true;
        wv.ticks_left = 4; // ~40 ms
        wv.test_addr = addr;
        wv.orig_len = blen;
        wv.base_cam_yaw = cam_yaw;
        wv.base_cam_pitch = cam_pitch;
        wv.nudged_pitch = rp;
        wv.nudged_yaw = WrapAngle180(ry + 1.8f);
        WriteAimAngles(cli, cand.kind, cand.yaw_360, cand.pitch_neg_up,
                       wv.test_addr, wv.nudged_pitch, wv.nudged_yaw);
        char sbuf[96];
        std::snprintf(sbuf, sizeof(sbuf), "Testing cand %zu/%zu (%s+0x%X)...",
                      wv.cand_idx + 1, g_eng.verified_cands.size(),
                      cand.on_ctrl ? "Ctrl" : "Pawn", cand.off1);
        g_eng.aim_decode_status = sbuf;
        return;
    }

    g_eng.aim_decode_status = "All cands read-only - tap Dump Probe!";
}

static void DumpLiveProbeFile(const byte_mem::Client& cli, const WorldSnapshot& ws) {
    FILE* f = std::fopen(kProbeOutPath, "w");
    if (!f) {
        SetToast("Probe write failed");
        return;
    }
    std::fprintf(f, "=== BYTE Stage 2.11 Live Probe ===\n");
    std::fprintf(f, "PID=%d Unity=0x%llx MatchGame=0x%llx LocalCtrl=0x%llx LocalPawn=0x%llx\n",
                 ws.codm_pid,
                 static_cast<unsigned long long>(ws.unity_base),
                 static_cast<unsigned long long>(ws.match_game),
                 static_cast<unsigned long long>(ws.local_ctrl),
                 static_cast<unsigned long long>(ws.local_pawn));
    std::fprintf(f, "SkillsDecoded: %s | CurWeapon: valid=%d off1=0x%X\n",
                 g_eng.skill_decode_status.c_str(),
                 g_eng.chain_cur_weapon.valid ? 1 : 0, g_eng.chain_cur_weapon.off1);
    std::fprintf(f, "AimStatus: %s (writable=%d on_ctrl=%d hops=%d off1=0x%X off2=0x%X kind=%d sign=%.1f)\n",
                 g_eng.aim_decode_status.c_str(),
                 g_eng.aim_field.writable_verified ? 1 : 0,
                 g_eng.aim_field.on_ctrl ? 1 : 0, g_eng.aim_field.hops,
                 g_eng.aim_field.off1, g_eng.aim_field.off2,
                 static_cast<int>(g_eng.aim_field.kind), g_eng.aim_field.yaw_sign);
    std::fprintf(f, "IsAiming: valid=%d hops=%d off1=0x%X off2=0x%X | IsFiring: valid=%d hops=%d off1=0x%X off2=0x%X\n",
                 g_eng.chain_is_aiming.valid ? 1 : 0, g_eng.chain_is_aiming.hops, g_eng.chain_is_aiming.off1, g_eng.chain_is_aiming.off2,
                 g_eng.chain_is_firing.valid ? 1 : 0, g_eng.chain_is_firing.hops, g_eng.chain_is_firing.off1, g_eng.chain_is_firing.off2);
    std::fprintf(f, "LocalSkill: chip=%d ult=%d wild=%d small=%d\n",
                 ws.local_chip_skill, ws.local_ult_skill, ws.local_wild_skill, ws.local_small_skill);

    // Dump full instruction bodies so we never run short of bytes again!
    auto dump_insns = [&](const char* name, uint64_t rva, int nwords) {
        std::vector<uint32_t> ins(static_cast<size_t>(nwords), 0);
        if (ws.unity_base && cli.ReadRaw(ws.unity_base + rva, ins.data(), static_cast<uint32_t>(nwords * 4))) {
            std::fprintf(f, "\n%s (0x%llx, %d words):\n", name, static_cast<unsigned long long>(rva), nwords);
            for (int i = 0; i < nwords; ++i) {
                std::fprintf(f, "%08X%s", ins[static_cast<size_t>(i)], ((i % 16) == 15 || i == nwords - 1) ? "\n" : " ");
            }
        }
    };
    dump_insns("set_AimRotation",   codm::kRvaPawnSetAimRotation, 80);
    dump_insns("get_CurrentWeapon", codm::kRvaPawnGetCurrentWeapon, 32);
    dump_insns("IsAiming",          codm::kRvaPawnIsAiming, 48);
    dump_insns("get_IsFiring",      codm::kRvaPawnGetIsFiring, 48);
    dump_insns("GetAssitAimSpeed",  codm::kRvaGetAssitAimSpeed, 48);

    std::fprintf(f, "\n--- Setter Decoded Cands (%zu) ---\n", g_eng.setter_cands.size());
    for (const auto& c : g_eng.setter_cands) {
        std::fprintf(f, "  setter hops=%d off1=0x%X off2=0x%X kind=%d\n", c.hops, c.off1, c.off2, static_cast<int>(c.kind));
    }
    std::fprintf(f, "\n--- Pose-2 Verified Aim Cands (%zu) ---\n", g_eng.verified_cands.size());
    for (const auto& c : g_eng.verified_cands) {
        std::fprintf(f, "  %s hops=%d off1=0x%X off2=0x%X kind=%d ro=%d moved=%.2f deg\n",
                     c.on_ctrl ? "Ctrl" : "Pawn", c.hops, c.off1, c.off2,
                     static_cast<int>(c.kind), c.rejected_ro ? 1 : 0, c.last_delta_deg);
    }

    // Dump LocalPawn PlayerInfo+0x210..0x29C to spot any other BR skill IDs
    if (byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) {
        uint64_t pinfo = 0;
        if (cli.Read<uint64_t>(ws.local_pawn + codm::kPawnPlayerInfo, pinfo)) {
            pinfo = byte_mem::Client::UntagUserPtr(pinfo);
            if (byte_mem::Client::IsLikelyUserPtr(pinfo)) {
                int32_t vals[36]{};
                if (cli.ReadRaw(pinfo + 0x210ULL, vals, sizeof(vals))) {
                    std::fprintf(f, "\n--- Local PlayerInfo+0x210..0x29C ---\n");
                    for (int i = 0; i < 36; ++i) {
                        if (vals[i] != 0) std::fprintf(f, "  +0x%X = %d\n", 0x210 + i * 4, vals[i]);
                    }
                }
            }
        }
    }

    std::fprintf(f, "\n--- Live Enemy Skill IDs (%zu enemies) ---\n", ws.enemies.size());
    for (const auto& e : ws.enemies) {
        std::fprintf(f, "nick=%s bot=%d chip=%d ult=%d wild=%d small=%d dist=%.1f\n",
                     e.nick.c_str(), e.is_bot ? 1 : 0,
                     e.chip_skill_id, e.ult_skill_id, e.wildcard_skill_id, e.small_skill_id, e.dist);
    }
    std::fclose(f);
    SetToast("Dumped /data/local/tmp/byte_probe.txt");
}

// =========================================================================
// Kernel Memory Reader Thread (~100 Hz)
// =========================================================================
static void ReaderThreadMain() {
    prctl(PR_SET_NAME, "Binder:2", 0, 0, 0);
    byte_mem::Client cli;
    if (!cli.Open(g_eng.dev_path)) {
        return;
    }

    int net_tick = 0;
    int pid_tick = 0;
    int32_t cached_pid = -1;
    uint64_t cached_unity = 0;

    while (g_eng.running.load(std::memory_order_relaxed)) {
        ++g_eng.reader_tick;
        OverlayConfig cfg;
        {
            std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
            cfg = g_eng.cfg;
        }
        g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);

        if (cached_pid <= 0 || cached_unity == 0 || (++pid_tick % 120) == 0) {
            int32_t pid = byte_mem::Client::FindPidByPackage("com.garena.game.codm");
            if (pid != cached_pid) {
                cached_pid = pid;
                cached_unity = 0;
                g_eng.collider_tr_off.store(-1, std::memory_order_release);
                g_eng.bone_cache.clear();
                g_eng.orig_colliders.clear();
                g_eng.orig_bounds.clear();
                g_eng.hitbox_applied_any = false;
                g_eng.decoders_ready = false;
                g_eng.setter_cands.clear();
                g_eng.pose1_cands.clear();
                g_eng.verified_cands.clear();
                g_eng.scan_has_pose1 = false;
                g_eng.wv = EngineState::WriteVerifyState{};
                g_eng.aim_field = EngineState::AimFieldTarget{};
                g_eng.skill_decode_status = "waiting...";
                g_eng.aim_decode_status = "waiting...";
            }
            if (cached_pid > 0) {
                cli.SetTargetPid(cached_pid);
                uint64_t base = 0, sz = 0;
                if (cli.GetModuleBase("libunity.so", base, sz)) {
                    cached_unity = base;
                }
            }
        }

        WorldSnapshot ws{};
        ws.codm_pid = cached_pid;
        ws.unity_base = cached_unity;

        if (cached_pid > 0 && cached_unity != 0) {
            if (!g_eng.decoders_ready) {
                g_eng.chain_cur_weapon  = DecodeIl2CppPtrGetter(cli, cached_unity, codm::kRvaPawnGetCurrentWeapon);
                g_eng.chain_chip_skill  = DecodeIl2CppScalarGetter(cli, cached_unity, codm::kRvaGetChipUltSkillId, false, 0);
                g_eng.chain_ult_skill   = DecodeIl2CppScalarGetter(cli, cached_unity, codm::kRvaGetUltSkillId, false, static_cast<uint32_t>(codm::kInfoUltSkillId));
                g_eng.chain_wild_skill  = DecodeIl2CppScalarGetter(cli, cached_unity, codm::kRvaGetWildCardSkillId, false, static_cast<uint32_t>(codm::kInfoWildCardSkillId));
                g_eng.chain_small_skill = DecodeIl2CppScalarGetter(cli, cached_unity, codm::kRvaGetSmallUltSkillId, false, static_cast<uint32_t>(codm::kInfoSmallSkillId));
                g_eng.chain_is_aiming   = DecodeIl2CppScalarGetter(cli, cached_unity, codm::kRvaPawnIsAiming, true, 0);
                g_eng.chain_is_firing   = DecodeIl2CppScalarGetter(cli, cached_unity, codm::kRvaPawnGetIsFiring, true, 0);
                DecodeAimRotationSetterCands(cli, cached_unity, codm::kRvaPawnSetAimRotation, g_eng.setter_cands);
                g_eng.decoders_ready    = true;

                char sbuf[96];
                std::snprintf(sbuf, sizeof(sbuf), "Chip:0x%X Ult:0x%X",
                              g_eng.chain_chip_skill.valid ? g_eng.chain_chip_skill.off1 : 0u,
                              g_eng.chain_ult_skill.off1);
                g_eng.skill_decode_status = sbuf;

                if (!g_eng.setter_cands.empty()) {
                    char abuf[96];
                    std::snprintf(abuf, sizeof(abuf), "Setter decoded (%zu) - turn cam >8 deg", g_eng.setter_cands.size());
                    g_eng.aim_decode_status = abuf;
                } else {
                    g_eng.aim_decode_status = "Turn camera in-match >8 deg to lock";
                }
            }

            if (g_eng.rescan_aim_req.exchange(false)) {
                g_eng.aim_field = EngineState::AimFieldTarget{};
                g_eng.pose1_cands.clear();
                g_eng.verified_cands.clear();
                g_eng.scan_has_pose1 = false;
                g_eng.wv = EngineState::WriteVerifyState{};
                g_eng.aim_decode_status = "Rescanning - turn camera >8 deg";
            }

            ws.skill_decode_status = g_eng.skill_decode_status;

            cli.ReadChain<uint64_t>(cached_unity,
                { codm::kRvaMatchGameTypeInfoSlot, 0x0ULL,
                  codm::kIl2CppStaticFieldsOff, codm::kMatchGameStaticOff },
                ws.match_game);
            ws.match_game = byte_mem::Client::UntagUserPtr(ws.match_game);

            cli.ReadChain<uint64_t>(cached_unity,
                { codm::kRvaLocalPawnTypeInfoSlot, 0x0ULL,
                  codm::kIl2CppStaticFieldsOff, 0x0ULL },
                ws.local_ctrl);
            ws.local_ctrl = byte_mem::Client::UntagUserPtr(ws.local_ctrl);
            if (byte_mem::Client::IsLikelyUserPtr(ws.local_ctrl)) {
                cli.Read<uint64_t>(ws.local_ctrl + codm::kLocalPawnCtrlFieldOff, ws.local_pawn);
                ws.local_pawn = byte_mem::Client::UntagUserPtr(ws.local_pawn);
            }

            uint32_t local_player_id = 0;
            if (byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) {
                uint64_t lp_info = 0;
                if (cli.Read<uint64_t>(ws.local_pawn + codm::kPawnPlayerInfo, lp_info)) {
                    lp_info = byte_mem::Client::UntagUserPtr(lp_info);
                    if (byte_mem::Client::IsLikelyUserPtr(lp_info)) {
                        cli.Read<uint32_t>(lp_info + codm::kInfoPlayerId, local_player_id);
                        ws.local_chip_skill  = ReadIntChain(cli, lp_info, g_eng.chain_chip_skill);
                        ws.local_ult_skill   = ReadIntChain(cli, lp_info, g_eng.chain_ult_skill);
                        ws.local_wild_skill  = ReadIntChain(cli, lp_info, g_eng.chain_wild_skill);
                        ws.local_small_skill = ReadIntChain(cli, lp_info, g_eng.chain_small_skill);
                    }
                }
                ws.local_is_aiming = ReadBoolChain(cli, ws.local_pawn, g_eng.chain_is_aiming);
                ws.local_is_firing = ReadBoolChain(cli, ws.local_pawn, g_eng.chain_is_firing);
            }

            uint64_t ncam = 0;
            if (cli.Read<uint64_t>(cached_unity + codm::kRvaNativeMainCameraSlot, ncam)) {
                ws.native_cam = byte_mem::Client::UntagUserPtr(ncam);
                if (byte_mem::Client::IsLikelyUserPtr(ws.native_cam)) {
                    ws.has_vp = cli.ReadRaw(ws.native_cam + codm::kNativeCamVpMatrixOff,
                                            ws.vp, sizeof(ws.vp));
                    if (ws.has_vp) {
                        const float hlen = std::sqrt(ws.vp[3] * ws.vp[3] + ws.vp[11] * ws.vp[11]);
                        if (std::isfinite(hlen) && hlen > 0.05f) {
                            ws.cam_fwd_x = ws.vp[3] / hlen;
                            ws.cam_fwd_z = ws.vp[11] / hlen;
                        }
                        const float flen3 = std::sqrt(ws.vp[3] * ws.vp[3] + ws.vp[7] * ws.vp[7] + ws.vp[11] * ws.vp[11]);
                        if (std::isfinite(flen3) && flen3 > 0.05f) {
                            ws.cam_fwd_y = ws.vp[7] / flen3;
                        }
                        ws.has_cam_pos = SolveCameraWorldPosFromVP(ws.vp, ws.cam_pos);
                    }
                }
            }

            if (byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) {
                ws.has_local_pos = ReadPawnFieldTransform(cli, ws.local_pawn, codm::kPawnMesh, ws.local_pos);
                if (!ws.has_local_pos) {
                    ws.has_local_pos = ReadPawnFieldTransform(cli, ws.local_pawn, codm::kPawnHeadBone, ws.local_pos);
                }
            }
            if (!ws.has_local_pos && ws.has_cam_pos) {
                ws.local_pos = ws.cam_pos;
                ws.has_local_pos = true;
            }

            if (byte_mem::Client::IsLikelyUserPtr(ws.match_game)) {
                uint64_t list_ptr = 0;
                if (cli.Read<uint64_t>(ws.match_game + codm::kBaseGameEnemyPawns, list_ptr)) {
                    list_ptr = byte_mem::Client::UntagUserPtr(list_ptr);
                    if (byte_mem::Client::IsLikelyUserPtr(list_ptr)) {
                        uint64_t items = 0;
                        int32_t count = 0;
                        cli.Read<uint64_t>(list_ptr + 0x10ULL, items);
                        cli.Read<int32_t>(list_ptr + 0x18ULL, count);
                        items = byte_mem::Client::UntagUserPtr(items);
                        if (byte_mem::Client::IsLikelyUserPtr(items) && count > 0 && count <= 128) {
                            const int n = std::min(count, 64);
                            ws.enemies.reserve(static_cast<size_t>(n));
                            for (int i = 0; i < n; ++i) {
                                uint64_t pawn = 0;
                                if (!cli.Read<uint64_t>(items + 0x20ULL + static_cast<uint64_t>(i) * 8ULL, pawn))
                                    continue;
                                pawn = byte_mem::Client::UntagUserPtr(pawn);
                                if (!byte_mem::Client::IsLikelyUserPtr(pawn)) continue;
                                if (ws.local_pawn != 0 && pawn == ws.local_pawn) continue;

                                uint8_t alive = 0, is_bot = 0, is_dead = 0;
                                cli.Read<uint8_t>(pawn + codm::kPawnIsAlive, alive);
                                if (alive == 0) continue;
                                cli.ReadChain<uint8_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoIsPlayerDead }, is_dead);
                                if (is_dead != 0) continue;

                                if (local_player_id != 0) {
                                    uint32_t pid_val = 0;
                                    if (cli.ReadChain<uint32_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoPlayerId }, pid_val) &&
                                        pid_val == local_player_id) {
                                        continue;
                                    }
                                }

                                cli.Read<uint8_t>(pawn + codm::kPawnIsBot, is_bot);

                                PawnSnapshot ps{};
                                ps.pawn = pawn;
                                ps.alive = true;
                                ps.is_bot = (is_bot != 0);

                                cli.ReadChain<float>(pawn, { codm::kPawnAttackableInfo, codm::kAttackHealth }, ps.hp);
                                cli.ReadChain<float>(pawn, { codm::kPawnAttackableInfo, codm::kAttackMaxHealth }, ps.max_hp);
                                if (!std::isfinite(ps.hp) || ps.hp <= 0.0f) continue;
                                if (!std::isfinite(ps.max_hp) || ps.max_hp <= 1.0f) ps.max_hp = 100.0f;

                                cli.ReadChain<int32_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoTeamId }, ps.team_id);

                                uint64_t nick_ptr = 0;
                                cli.ReadChain<uint64_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoNickName }, nick_ptr);
                                ps.nick = ps.is_bot ? "Bot" : "Player";
                                cli.ReadIl2CppString(nick_ptr, ps.nick);

                                if (cfg.esp_enabled && cfg.esp_skill) {
                                    uint64_t pinfo = 0;
                                    if (cli.Read<uint64_t>(pawn + codm::kPawnPlayerInfo, pinfo)) {
                                        pinfo = byte_mem::Client::UntagUserPtr(pinfo);
                                        if (byte_mem::Client::IsLikelyUserPtr(pinfo)) {
                                            ps.chip_skill_id     = ReadIntChain(cli, pinfo, g_eng.chain_chip_skill);
                                            ps.ult_skill_id      = ReadIntChain(cli, pinfo, g_eng.chain_ult_skill);
                                            ps.wildcard_skill_id = ReadIntChain(cli, pinfo, g_eng.chain_wild_skill);
                                            ps.small_skill_id    = ReadIntChain(cli, pinfo, g_eng.chain_small_skill);
                                        }
                                    }
                                }

                                uint64_t head_tr = 0;
                                const bool head_ok = ReadPawnFieldTransform(cli, pawn, codm::kPawnHeadBone, ps.head, &head_tr);
                                const bool root_ok = ReadPawnFieldTransform(cli, pawn, codm::kPawnMesh, ps.root);

                                if (root_ok) {
                                    ps.has_pos = true;
                                    if (!head_ok || std::fabs(ps.head.y - ps.root.y) < 0.25f) {
                                        ps.head = { ps.root.x, ps.root.y + 1.55f, ps.root.z };
                                    }
                                } else if (head_ok) {
                                    ps.has_pos = true;
                                    ps.root = { ps.head.x, ps.head.y - 1.55f, ps.head.z };
                                }

                                if (ps.has_pos && ws.has_cam_pos && Vec3Dist(ps.head, ws.cam_pos) < 0.55f) {
                                    continue;
                                }

                                if (ps.has_pos && (cfg.esp_closest_lock || cfg.soft_aim_enabled)) {
                                    ps.has_neck_pos = ReadPawnFieldTransform(cli, pawn, codm::kPawnNeckBone, ps.neck)
                                                      && Vec3Dist(ps.neck, ps.head) < 0.70f;
                                    ps.has_chest_pos = ReadPawnFieldTransform(cli, pawn, codm::kPawnSpineBone, ps.chest)
                                                       && Vec3Dist(ps.chest, ps.head) < 1.20f;
                                }
                                if (ps.has_pos && ws.has_local_pos) {
                                    ps.dist = Vec3Dist(ws.local_pos, ps.root);
                                }
                                if (ps.dist > 350.0f) continue;

                                if (ps.is_bot) ++ws.total_bots;
                                else ++ws.total_real;

                                if (cfg.esp_enabled && cfg.esp_skeleton && ps.has_pos &&
                                    (!cfg.hide_bots || !ps.is_bot) &&
                                    (!ws.has_local_pos || ps.dist <= 120.0f)) {
                                    BuildExternalSkeleton(cli, pawn, head_tr, ps.head, ps.root, ps);
                                }

                                if (cfg.hitbox_enabled) {
                                    ApplyHitboxesForPawn(cli, pawn, cfg);
                                }
                                ws.enemies.push_back(std::move(ps));
                            }
                        }
                    }
                }
            }

            if ((g_eng.reader_tick & 63u) == 0u && g_eng.bone_cache.size() > 32) {
                for (auto it = g_eng.bone_cache.begin(); it != g_eng.bone_cache.end();) {
                    if (g_eng.reader_tick - it->second.last_seen_tick > 180u) {
                        it = g_eng.bone_cache.erase(it);
                    } else {
                        ++it;
                    }
                }
            }

            if (!cfg.hitbox_enabled || g_eng.force_restore_hitboxes.exchange(false)) {
                RestoreAllHitboxes(cli);
            }

            // Stage 2.11 Write-Verified External Soft Aimlock
            if (ws.has_vp && ws.has_cam_pos && byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) {
                const float flen3 = std::sqrt(ws.vp[3] * ws.vp[3] + ws.vp[7] * ws.vp[7] + ws.vp[11] * ws.vp[11]);
                const float cfx = (flen3 > 0.05f) ? (ws.vp[3] / flen3) : ws.cam_fwd_x;
                const float cfy = (flen3 > 0.05f) ? (ws.vp[7] / flen3) : ws.cam_fwd_y;
                const float cfz = (flen3 > 0.05f) ? (ws.vp[11] / flen3) : ws.cam_fwd_z;
                float cam_p = 0.0f, cam_y = 0.0f;
                DirToUnityPitchYaw(cfx, cfy, cfz, cam_p, cam_y);

                // Phase 1: Deep 2-pose scan (read-only) whenever Soft Aim is ON or Aim tab is open
                if (!g_eng.aim_field.writable_verified && g_eng.verified_cands.empty() &&
                    (cfg.soft_aim_enabled || (cfg.menu_open && cfg.active_page == 2))) {
                    if ((g_eng.reader_tick % 10u) == 0u) {
                        StepDeepAimScanner(cli, ws.local_pawn, ws.local_ctrl, cam_p, cam_y, cfx, cfy, cfz);
                    }
                }

                // Phase 2: Live +1.8 deg write-verify nudge (only when Soft Aim is ON!) to skip read-only shadows like Pawn+0x3C0
                if (cfg.soft_aim_enabled && !g_eng.aim_field.writable_verified && !g_eng.verified_cands.empty()) {
                    StepWriteVerifyAim(cli, ws.local_pawn, ws.local_ctrl, cam_p, cam_y);
                }

                // Phase 3: Smooth humanized Soft Aimlock on PROVEN WRITABLE aim field!
                if (cfg.soft_aim_enabled && g_eng.aim_field.writable_verified && !cfg.menu_open) {
                    bool trigger_ok = false;
                    const bool have_fire_dec = g_eng.chain_is_firing.valid;
                    const bool have_ads_dec  = g_eng.chain_is_aiming.valid;
                    if (cfg.soft_aim_trigger == 3) {
                        trigger_ok = true;
                    } else if (cfg.soft_aim_trigger == 1) {
                        trigger_ok = have_fire_dec ? ws.local_is_firing : true;
                    } else if (cfg.soft_aim_trigger == 2) {
                        trigger_ok = have_ads_dec ? ws.local_is_aiming : true;
                    } else {
                        trigger_ok = (have_fire_dec || have_ads_dec) ? (ws.local_is_firing || ws.local_is_aiming) : true;
                    }

                    if (trigger_ok && !ws.enemies.empty()) {
                        const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
                        const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
                        float best_d2d = FLT_MAX;
                        byte_mem::Vec3 best_pt{};
                        bool has_best = false;

                        for (const auto& e : ws.enemies) {
                            if (!e.alive || !e.has_pos) continue;
                            if (cfg.hide_bots && e.is_bot) continue;
                            if (cfg.soft_aim_skip_bots && e.is_bot) continue;
                            if (e.dist > cfg.soft_aim_max_dist) continue;

                            byte_mem::Vec3 pt = e.head;
                            if (cfg.soft_aim_bone == 1) {
                                pt = e.has_neck_pos ? e.neck : byte_mem::Vec3{ e.head.x, e.head.y - 0.16f, e.head.z };
                            } else if (cfg.soft_aim_bone == 2) {
                                pt = e.has_chest_pos ? e.chest : byte_mem::Vec3{ e.head.x, e.head.y - 0.36f, e.head.z };
                            }
                            float sx = 0, sy = 0, wv = 0;
                            if (ProjectColMajor(ws.vp, pt, sw, sh, sx, sy, wv)) {
                                const float d2d = std::hypot(sx - sw * 0.5f, sy - sh * 0.5f);
                                if (d2d <= cfg.soft_aim_fov && d2d < best_d2d) {
                                    best_d2d = d2d;
                                    best_pt = pt;
                                    has_best = true;
                                }
                            }
                        }

                        if (has_best) {
                            const auto& af = g_eng.aim_field;
                            const uint64_t addr = ResolveCandAddr(cli, af.on_ctrl, af.hops, af.off1, af.off2, ws.local_pawn, ws.local_ctrl);
                            float cur_p = 0.0f, cur_y = 0.0f;
                            if (ReadAimAngles(cli, af.kind, af.pitch_neg_up, addr, cur_p, cur_y) &&
                                std::fabs(cur_p - cam_p) < 35.0f && std::fabs(WrapAngle180(cur_y - cam_y)) < 35.0f) {
                                float tgt_p = 0.0f, tgt_y = 0.0f;
                                DirToUnityPitchYaw(best_pt.x - ws.cam_pos.x,
                                                   best_pt.y - ws.cam_pos.y,
                                                   best_pt.z - ws.cam_pos.z,
                                                   tgt_p, tgt_y);
                                const float dp = tgt_p - cur_p;
                                const float dy = WrapAngle180(tgt_y - cur_y) * af.yaw_sign;
                                const float ang_err = std::hypot(dp, dy);
                                const float dz = cfg.soft_aim_humanize ? 0.30f : 0.08f;
                                if (ang_err > dz && ang_err < 45.0f) {
                                    const float sm = std::clamp(cfg.soft_aim_smooth, 2.0f, 20.0f);
                                    const float mx = std::clamp(cfg.soft_aim_max_step, 0.5f, 8.0f);
                                    float step_p = dp / sm;
                                    float step_y = dy / sm;
                                    const float step_len = std::hypot(step_p, step_y);
                                    if (step_len > mx && step_len > 1e-4f) {
                                        const float k = mx / step_len;
                                        step_p *= k;
                                        step_y *= k;
                                    }
                                    WriteAimAngles(cli, af.kind, af.yaw_360, af.pitch_neg_up,
                                                   addr, cur_p + step_p, cur_y + step_y);
                                }
                            }
                        }
                    }
                }
            }

            ws.aim_lock_status = g_eng.aim_decode_status;
            ws.aim_is_writable = g_eng.aim_field.writable_verified;
            if (g_eng.dump_probe_req.exchange(false)) {
                DumpLiveProbeFile(cli, ws);
            }

            if (cfg.server_hud && (++net_tick % 40) == 0) {
                ws.udp_endpoints = ReadActiveUdpEndpoints(cached_pid);
            } else {
                std::lock_guard<std::mutex> lk(g_eng.snap_mtx);
                ws.udp_endpoints = g_eng.snap.udp_endpoints;
            }
        }

        {
            std::lock_guard<std::mutex> lk(g_eng.snap_mtx);
            g_eng.snap = std::move(ws);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    RestoreAllHitboxes(cli);
}

// =========================================================================
// StudioUI Helpers
// =========================================================================
static inline ImFont* SafeBodyFont() {
    return g_eng.body_font ? g_eng.body_font : ImGui::GetFont();
}

static inline ImFont* SafeTitleFont() {
    return g_eng.title_font ? g_eng.title_font : SafeBodyFont();
}

static inline ImVec2 CalcFontSz(const char* text, float px, bool heading = false) {
    ImFont* f = heading ? SafeTitleFont() : SafeBodyFont();
    return f ? f->CalcTextSizeA(px, FLT_MAX, 0.0f, text) : ImGui::CalcTextSize(text);
}

static inline void DrawUiText(ImDrawList* d, ImVec2 pos, float px, ImU32 col, const char* text, bool heading = false) {
    ImFont* f = heading ? SafeTitleFont() : SafeBodyFont();
    d->AddText(f, px, pos, col, text);
}

static inline ImU32 WithAlphaU32(ImU32 col, float a) {
    const uint32_t ua = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(a * 255.0f)), 0, 255));
    return (col & 0x00FFFFFFu) | (ua << 24);
}

static inline ImU32 ScaleColorAlpha(ImU32 col, float alpha_scale) {
    const uint32_t a = (col >> 24) & 0xFFu;
    const uint32_t na = static_cast<uint32_t>(std::clamp(static_cast<float>(a) * alpha_scale, 0.0f, 255.0f));
    return (col & 0x00FFFFFFu) | (na << 24);
}

static inline ImU32 Float4ToU32(const float col[4], ImU32 fallback) {
    if (!col || col[3] <= 0.01f) return fallback;
    const int r = std::clamp(static_cast<int>(std::lround(col[0] * 255.0f)), 0, 255);
    const int g = std::clamp(static_cast<int>(std::lround(col[1] * 255.0f)), 0, 255);
    const int b = std::clamp(static_cast<int>(std::lround(col[2] * 255.0f)), 0, 255);
    return IM_COL32(r, g, b, 255);
}

static inline ImU32 TintLightU32(ImU32 col, float t, int a = 255) {
    const int r = static_cast<int>(col & 0xFFu);
    const int g = static_cast<int>((col >> 8) & 0xFFu);
    const int b = static_cast<int>((col >> 16) & 0xFFu);
    return IM_COL32(
        std::clamp(static_cast<int>(r + (255 - r) * t), 0, 255),
        std::clamp(static_cast<int>(g + (255 - g) * t), 0, 255),
        std::clamp(static_cast<int>(b + (255 - b) * t), 0, 255),
        std::clamp(a, 0, 255));
}

static inline ImU32 TintDarkU32(ImU32 col, float f, int a = 255) {
    const int r = static_cast<int>(col & 0xFFu);
    const int g = static_cast<int>((col >> 8) & 0xFFu);
    const int b = static_cast<int>((col >> 16) & 0xFFu);
    return IM_COL32(static_cast<int>(r * f), static_cast<int>(g * f), static_cast<int>(b * f), std::clamp(a, 0, 255));
}

static inline ImU32 ThemeAccentCol(int theme_id) {
    switch (std::clamp(theme_id, 0, THEME_COUNT - 1)) {
        case THEME_FRIEREN_DAWN:    return IM_COL32(184, 148, 255, 255);
        case THEME_FRIEREN_SKY:     return IM_COL32(62, 158, 255, 255);
        case THEME_FRIEREN_NIGHT:   return IM_COL32(229, 9, 20, 255);
        case THEME_CHRONICLE_AMBER: return IM_COL32(242, 164, 56, 255);
        case THEME_WINTER_SNOW:     return IM_COL32(72, 204, 238, 255);
        case THEME_EMERALD_GLADE:   return IM_COL32(64, 214, 146, 255);
        case THEME_WHITE_SKY:       return IM_COL32(75, 140, 232, 255);
        case THEME_SAKURA:          return IM_COL32(244, 102, 164, 255);
        default:                    return IM_COL32(184, 148, 255, 255);
    }
}

static inline bool IsDarkStudioTheme(int theme_id) {
    return theme_id != THEME_WHITE_SKY;
}

static inline void DrawStudioRect(ImDrawList* d, ImVec2 p0, ImVec2 p1, float r,
                                  ImU32 fill, ImU32 border, float border_th,
                                  bool dark, float ui_alpha, bool shadow = false) {
    if (shadow) {
        const ImU32 sh = WithAlphaU32(dark ? IM_COL32(0, 0, 0, 255) : IM_COL32(20, 24, 38, 255),
                                      (dark ? 0.34f : 0.14f) * ui_alpha);
        d->AddRectFilled(ImVec2(p0.x, p0.y + 3.0f), ImVec2(p1.x, p1.y + 5.0f), sh, r + 1.0f);
    }
    if ((fill >> 24) > 0) d->AddRectFilled(p0, p1, fill, r);
    if ((border >> 24) > 0 && border_th > 0.05f) d->AddRect(p0, p1, border, r, 0, border_th);
}

// =========================================================================
// Exact DrawESP.h Visuals
// =========================================================================
static inline void DrawEllipseFilled(ImDrawList* dl, ImVec2 c, float rx, float ry, ImU32 col, int segs = 18) {
    if (rx <= 0.2f || ry <= 0.2f) return;
    if (segs > 28) segs = 28;
    ImVec2 pts[28];
    const float step = (2.0f * kPi) / static_cast<float>(segs);
    for (int i = 0; i < segs; ++i) {
        const float a = step * static_cast<float>(i);
        pts[i] = ImVec2(c.x + std::cos(a) * rx, c.y + std::sin(a) * ry);
    }
    dl->AddConvexPolyFilled(pts, segs, col);
}

static inline void DrawGhibliVerticalKana(ImDrawList* dl, float cx, float topY, float botY, ImU32 col) {
    const float availH = std::max(14.0f, botY - topY);
    const float step = availH / 7.0f;
    const float r = std::clamp(step * 0.34f, 1.4f, 2.8f);
    const float th = std::clamp(r * 0.52f, 0.9f, 1.35f);
    for (int i = 0; i < 7; ++i) {
        const float cy = topY + step * (static_cast<float>(i) + 0.5f);
        switch (i) {
            case 0:
                dl->AddLine(ImVec2(cx - r * 0.35f, cy - r), ImVec2(cx - r * 0.15f, cy + r * 0.15f), col, th);
                dl->AddLine(ImVec2(cx + r * 0.70f, cy - r * 0.35f), ImVec2(cx - r * 0.45f, cy + r * 0.35f), col, th);
                dl->AddLine(ImVec2(cx - r * 0.45f, cy + r * 0.35f), ImVec2(cx + r * 0.75f, cy + r * 0.85f), col, th);
                break;
            case 1:
                dl->AddLine(ImVec2(cx - r * 0.80f, cy - r * 0.55f), ImVec2(cx + r * 0.15f, cy - r * 0.55f), col, th);
                dl->AddLine(ImVec2(cx - r * 0.35f, cy - r), ImVec2(cx - r * 0.60f, cy + r * 0.65f), col, th);
                dl->AddLine(ImVec2(cx + r * 0.35f, cy - r * 0.70f), ImVec2(cx + r * 0.80f, cy - r * 0.25f), col, th);
                dl->AddCircle(ImVec2(cx + r * 0.25f, cy + r * 0.48f), r * 0.42f, col, 10, th);
                break;
            case 2:
                dl->AddLine(ImVec2(cx - r * 0.48f, cy - r * 0.80f), ImVec2(cx - r * 0.48f, cy + r * 0.25f), col, th);
                dl->AddLine(ImVec2(cx + r * 0.45f, cy - r * 0.90f), ImVec2(cx + r * 0.45f, cy + r * 0.45f), col, th);
                dl->AddLine(ImVec2(cx + r * 0.45f, cy + r * 0.45f), ImVec2(cx - r * 0.15f, cy + r * 0.95f), col, th);
                break;
            case 3:
                dl->AddCircle(ImVec2(cx, cy + r * 0.05f), r * 0.75f, col, 12, th);
                dl->AddLine(ImVec2(cx + r * 0.10f, cy - r * 0.70f), ImVec2(cx - r * 0.45f, cy + r * 0.55f), col, th);
                break;
            case 4:
            case 5:
                dl->AddLine(ImVec2(cx - r * 0.25f, cy - r), ImVec2(cx - r * 0.25f, cy + r), col, th);
                dl->AddLine(ImVec2(cx - r * 0.20f, cy - r * 0.10f), ImVec2(cx + r * 0.75f, cy + r * 0.35f), col, th);
                break;
            default:
                dl->AddRect(ImVec2(cx - r * 0.68f, cy - r * 0.62f), ImVec2(cx + r * 0.68f, cy + r * 0.62f), col, 0.5f, 0, th);
                break;
        }
    }
}

static inline void DrawGhibliNoFaceMask(ImDrawList* dl, ImVec2 center, float rx, float ry, ImU32 maskCol, ImU32 inkCol) {
    DrawEllipseFilled(dl, ImVec2(center.x, center.y + ry * 0.22f), rx * 1.42f, ry * 1.18f, inkCol, 16);
    DrawEllipseFilled(dl, center, rx, ry, maskCol, 20);
    const float markDX = rx * 0.42f;
    for (int side = -1; side <= 1; side += 2) {
        const float mx = center.x + static_cast<float>(side) * markDX;
        dl->AddTriangleFilled(ImVec2(mx, center.y - ry * 0.64f), ImVec2(mx - rx * 0.14f, center.y - ry * 0.28f), ImVec2(mx + rx * 0.14f, center.y - ry * 0.28f), inkCol);
        dl->AddTriangleFilled(ImVec2(mx - rx * 0.15f, center.y + ry * 0.12f), ImVec2(mx + rx * 0.15f, center.y + ry * 0.12f), ImVec2(mx, center.y + ry * 0.64f), inkCol);
    }
    DrawEllipseFilled(dl, ImVec2(center.x - markDX, center.y - ry * 0.08f), rx * 0.24f, ry * 0.095f, inkCol, 10);
    DrawEllipseFilled(dl, ImVec2(center.x + markDX, center.y - ry * 0.08f), rx * 0.24f, ry * 0.095f, inkCol, 10);
    DrawEllipseFilled(dl, ImVec2(center.x, center.y + ry * 0.66f), rx * 0.26f, ry * 0.09f, inkCol, 10);
}

static inline void DrawGhibliKitsuneMask(ImDrawList* dl, ImVec2 c, float r, ImU32 espCol) {
    const ImU32 inkCol = IM_COL32(12, 10, 16, 255);
    const ImU32 faceCol = TintLightU32(espCol, 0.48f, 255);
    const ImU32 earInCol = TintDarkU32(espCol, 0.78f, 245);
    for (int side = -1; side <= 1; side += 2) {
        const float s = static_cast<float>(side);
        ImVec2 earOut[3] = {
            ImVec2(c.x + s * r * 0.24f, c.y - r * 0.68f),
            ImVec2(c.x + s * r * 0.86f, c.y - r * 1.48f),
            ImVec2(c.x + s * r * 0.90f, c.y - r * 0.34f)
        };
        dl->AddTriangleFilled(earOut[0], earOut[1], earOut[2], faceCol);
        dl->AddTriangle(earOut[0], earOut[1], earOut[2], inkCol, 1.4f);
        ImVec2 earIn[3] = {
            ImVec2(c.x + s * r * 0.40f, c.y - r * 0.66f),
            ImVec2(c.x + s * r * 0.78f, c.y - r * 1.24f),
            ImVec2(c.x + s * r * 0.78f, c.y - r * 0.46f)
        };
        dl->AddTriangleFilled(earIn[0], earIn[1], earIn[2], earInCol);
    }
    ImVec2 poly[8] = {
        ImVec2(c.x, c.y - r * 0.74f), ImVec2(c.x + r * 0.86f, c.y - r * 0.40f),
        ImVec2(c.x + r * 0.94f, c.y + r * 0.14f), ImVec2(c.x + r * 0.44f, c.y + r * 0.74f),
        ImVec2(c.x, c.y + r * 0.98f), ImVec2(c.x - r * 0.44f, c.y + r * 0.74f),
        ImVec2(c.x - r * 0.94f, c.y + r * 0.14f), ImVec2(c.x - r * 0.86f, c.y - r * 0.40f)
    };
    dl->AddConvexPolyFilled(poly, 8, faceCol);
    dl->AddPolyline(poly, 8, inkCol, ImDrawFlags_Closed, 1.5f);
    ImVec2 crest[4] = {
        ImVec2(c.x, c.y - r * 0.56f), ImVec2(c.x + r * 0.15f, c.y - r * 0.24f),
        ImVec2(c.x, c.y + r * 0.04f), ImVec2(c.x - r * 0.15f, c.y - r * 0.24f)
    };
    dl->AddConvexPolyFilled(crest, 4, espCol);
    const float eyeTh = std::clamp(r * 0.14f, 1.1f, 2.2f);
    for (int side = -1; side <= 1; side += 2) {
        const float s = static_cast<float>(side);
        ImVec2 eye[3] = {
            ImVec2(c.x + s * r * 0.24f, c.y + r * 0.14f),
            ImVec2(c.x + s * r * 0.54f, c.y - r * 0.02f),
            ImVec2(c.x + s * r * 0.78f, c.y - r * 0.20f)
        };
        dl->AddPolyline(eye, 3, inkCol, 0, eyeTh);
        dl->AddLine(ImVec2(c.x + s * r * 0.30f, c.y - r * 0.14f), ImVec2(c.x + s * r * 0.68f, c.y - r * 0.34f), espCol, std::max(1.0f, eyeTh * 0.65f));
    }
    dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.64f), std::max(1.1f, r * 0.10f), inkCol);
}

static inline float DrawGhibliKitsuneBox(ImDrawList* dl, float x, float y, float bW, float bH, ImU32 col, float th) {
    const float midX = x + bW * 0.5f;
    const float right = x + bW;
    const float bot = y + bH;
    const ImU32 inkCol = IM_COL32(10, 10, 14, 245);
    const float maskR = std::clamp(bW * 0.23f, 6.2f, 18.5f);
    const float maskGap = maskR * 0.65f;

    auto draw_seg = [&](ImVec2 a, ImVec2 b) {
        dl->AddLine(a, b, inkCol, th + 1.5f);
        dl->AddLine(a, b, col, th);
    };
    if (midX - maskGap > x + 2.0f) {
        draw_seg(ImVec2(x, y), ImVec2(midX - maskGap, y));
        draw_seg(ImVec2(midX + maskGap, y), ImVec2(right, y));
    } else {
        draw_seg(ImVec2(x, y), ImVec2(right, y));
    }
    draw_seg(ImVec2(x, y), ImVec2(x, bot));
    draw_seg(ImVec2(right, y), ImVec2(right, bot));
    draw_seg(ImVec2(x, bot), ImVec2(right, bot));

    DrawGhibliKitsuneMask(dl, ImVec2(midX, y - maskR * 0.12f), maskR, col);

    const float starV = std::clamp(bW * 0.15f, 4.5f, 10.5f);
    const float starH = starV * 0.62f;
    const float inner = starV * 0.22f;
    ImVec2 vPoly[4] = { ImVec2(midX, bot - starV), ImVec2(midX + inner, bot), ImVec2(midX, bot + starV), ImVec2(midX - inner, bot) };
    ImVec2 hPoly[4] = { ImVec2(midX - starH, bot), ImVec2(midX, bot - inner), ImVec2(midX + starH, bot), ImVec2(midX, bot + inner) };
    const ImU32 starCol = TintLightU32(col, 0.35f, 255);
    dl->AddConvexPolyFilled(vPoly, 4, starCol);
    dl->AddConvexPolyFilled(hPoly, 4, starCol);
    return maskR * 1.55f;
}

static inline void DrawGhibliNameplate(ImDrawList* dl, float anchorX, float headTopY,
                                       const char* nameTxt, const char* distTxt,
                                       bool showDist, bool showHealth, int curHp, ImU32 espCol, float uiScale) {
    const float namePx = 17.5f * uiScale;
    const float distPx = 15.5f * uiScale;
    const ImVec2 nameSz = CalcFontSz(nameTxt, namePx, true);
    const ImVec2 distSz = showDist ? CalcFontSz(distTxt, distPx, false) : ImVec2(0.0f, 0.0f);
    const float scrollW = 14.5f * uiScale;
    const float padL = 10.0f * uiScale;
    const float gapND = showDist ? (6.0f * uiScale) : 0.0f;
    const float maskW = 25.0f * uiScale;
    const float hpExtra = showHealth ? (7.0f * uiScale) : 0.0f;
    const float textRowW = nameSz.x + distSz.x + gapND;
    const float textRowH = std::max(nameSz.y, distSz.y);

    const float mainW = std::max(84.0f * uiScale, padL + textRowW + 8.0f * uiScale + maskW);
    const float mainH = std::max(27.0f * uiScale, textRowH + 8.0f * uiScale + hpExtra);
    const float totalW = scrollW + mainW;
    const float dropH = 5.5f * uiScale;

    const float boxX = anchorX - totalW * 0.5f;
    const float boxY = headTopY - mainH - dropH - 5.0f * uiScale;
    const float mainX = boxX + scrollW;
    const float mainR = mainX + mainW;
    const float mainB = boxY + mainH;
    const ImU32 inkBg = IM_COL32(10, 10, 14, 222);
    const ImU32 solidInk = IM_COL32(10, 10, 14, 255);

    dl->AddRectFilled(ImVec2(mainX, boxY), ImVec2(mainR, mainB), inkBg, 5.5f * uiScale);
    dl->AddRect(ImVec2(mainX, boxY), ImVec2(mainR, mainB), espCol, 5.5f * uiScale, 0, 1.45f);

    const float scrB = mainB + dropH;
    dl->AddRectFilled(ImVec2(boxX, boxY), ImVec2(mainX, scrB), inkBg, 3.8f * uiScale);
    dl->AddRect(ImVec2(boxX, boxY), ImVec2(mainX, scrB), espCol, 3.8f * uiScale, 0, 1.45f);
    DrawGhibliVerticalKana(dl, boxX + scrollW * 0.5f, boxY + 2.5f, scrB - 2.5f, espCol);

    const float maskAreaH = mainH - (showHealth ? 3.5f * uiScale : 0.0f);
    const float ry = std::clamp(maskAreaH * 0.34f, 6.8f * uiScale, 10.5f * uiScale);
    DrawGhibliNoFaceMask(dl, ImVec2(mainR - maskW * 0.52f, boxY + maskAreaH * 0.48f), ry * 0.62f, ry, espCol, solidInk);

    const float textZoneL = mainX + padL;
    const float textZoneR = mainR - maskW - 4.0f;
    const float textStartX = textZoneL + std::max(0.0f, (std::max(12.0f, textZoneR - textZoneL) - textRowW) * 0.5f);
    const float contentH = mainH - hpExtra;
    const float nameY = boxY + (contentH - nameSz.y) * 0.5f;
    DrawUiText(dl, ImVec2(textStartX + 1.0f, nameY + 1.0f), namePx, IM_COL32(0, 0, 0, 225), nameTxt, true);
    DrawUiText(dl, ImVec2(textStartX, nameY), namePx, espCol, nameTxt, true);
    if (showDist) {
        const float distX = textStartX + nameSz.x + gapND;
        const float distY = boxY + (contentH - distSz.y) * 0.5f;
        DrawUiText(dl, ImVec2(distX + 1.0f, distY + 1.0f), distPx, IM_COL32(0, 0, 0, 210), distTxt, false);
        DrawUiText(dl, ImVec2(distX, distY), distPx, IM_COL32(236, 236, 242, 245), distTxt, false);
    }
    if (showHealth) {
        const float barL = mainX + 8.0f * uiScale;
        const float barW = std::max(16.0f, (mainR - maskW - 6.0f) - barL);
        const float barY = mainB - 5.5f * uiScale;
        const float hpFrac = std::clamp(static_cast<float>(curHp) / 100.0f, 0.0f, 1.0f);
        const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                    std::min(510 * curHp / 100, 255), 55, 255);
        dl->AddRectFilled(ImVec2(barL, barY), ImVec2(barL + barW, barY + 3.2f * uiScale), IM_COL32(34, 34, 42, 235), 1.6f);
        dl->AddRectFilled(ImVec2(barL, barY), ImVec2(barL + barW * hpFrac, barY + 3.2f * uiScale), hCol, 1.6f);
    }
}

static inline void DrawOffscreenEnemyArrow(ImDrawList* draw, float sW, float sH, float uiScale,
                                           float dirX, float dirY, float distM, ImU32 baseCol) {
    const float len = std::sqrt(dirX * dirX + dirY * dirY);
    if (!std::isfinite(len) || len < 1e-4f) return;
    const float ux = dirX / len;
    const float uy = dirY / len;
    const float px = -uy;
    const float py =  ux;

    const float minDim = std::min(sW, sH);
    const float rx = std::min(minDim * 0.34f, sW * 0.40f);
    const float ry = std::min(minDim * 0.31f, sH * 0.38f);
    const float cx = sW * 0.5f + ux * rx;
    const float cy = sH * 0.5f + uy * ry;

    const float distT = std::clamp((distM - 30.0f) / 130.0f, 0.0f, 1.0f);
    const float alpha = 0.96f - 0.24f * distT;
    const ImU32 fillCol = ScaleColorAlpha(baseCol, alpha);
    const ImU32 edgeCol = IM_COL32(8, 10, 14, static_cast<int>(235.0f * alpha));

    const float tipLen  = 15.0f * uiScale;
    const float wingBck =  7.8f * uiScale;
    const float wingW   =  8.2f * uiScale;
    const float notchBk =  2.8f * uiScale;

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
        const float fontPx = 14.0f * uiScale;
        const ImVec2 ts = CalcFontSz(dBuf, fontPx, true);
        const float offsetBack = wingBck + 13.0f * uiScale;
        const float tx = cx - ux * offsetBack - ts.x * 0.5f;
        const float ty = cy - uy * offsetBack - ts.y * 0.5f;
        DrawUiText(draw, ImVec2(tx + 1.0f, ty + 1.0f), fontPx, IM_COL32(0, 0, 0, static_cast<int>(215.0f * alpha)), dBuf, true);
        DrawUiText(draw, ImVec2(tx, ty), fontPx, IM_COL32(250, 252, 255, static_cast<int>(248.0f * alpha)), dBuf, true);
    }
}

static void RenderOriginalEsp(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh) {
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float uiScale   = std::clamp(sh / 1080.0f, 0.90f, 1.35f);
    const float lineThick = std::clamp(cfg.line_thick, 0.8f, 4.5f);
    const float boxThick  = 1.4f * uiScale;
    const bool useGhibliStyle = (cfg.esp_style == 1);

    // Draw Soft Aimlock FOV circle when Soft Aim is active
    if (cfg.soft_aim_enabled && cfg.soft_aim_fov > 10.0f) {
        const ImVec2 center(sw * 0.5f, sh * 0.5f);
        const ImU32 fovC = ws.aim_is_writable ? ThemeAccentCol(cfg.theme_id) : IM_COL32(242, 164, 56, 255);
        draw->AddCircle(center, cfg.soft_aim_fov, WithAlphaU32(fovC, 0.55f), 44, 1.5f);
    }
    if (cfg.esp_enabled && cfg.crosshair_fov && cfg.fov_radius > 1.0f) {
        const ImVec2 center(sw * 0.5f, sh * 0.5f);
        const ImU32 fovCol = IM_COL32(225, 255, 255, 120);
        draw->AddCircle(center, cfg.fov_radius, fovCol, 36, 1.5f);
        if (cfg.crosshair_type == 1) {
            const float s = cfg.fov_radius * 0.7071f;
            draw->AddLine(ImVec2(center.x - s, center.y), ImVec2(center.x + s, center.y), fovCol, 1.5f);
            draw->AddLine(ImVec2(center.x, center.y - s), ImVec2(center.x, center.y + s), fovCol, 1.5f);
        } else if (cfg.crosshair_type == 2) {
            const float s = cfg.fov_radius * 0.7071f;
            draw->AddLine(ImVec2(center.x - s, center.y - s), ImVec2(center.x + s, center.y + s), fovCol, 1.5f);
            draw->AddLine(ImVec2(center.x + s, center.y - s), ImVec2(center.x - s, center.y + s), fovCol, 1.5f);
        }
    }

    const ImU32 playerBaseCol = Float4ToU32(cfg.player_col, IM_COL32(76, 166, 255, 255));
    const ImU32 botBaseCol    = Float4ToU32(cfg.bot_col,    IM_COL32(66, 224, 138, 255));

    OffscreenArrowCand offscreenCands[32];
    int offscreenCount = 0;

    // Stage 2.8 Closest Enemy Lock & Directional Threat Warning trackers
    EngineState::LockedTarget bestLock{};
    float bestLockDist2D = FLT_MAX;
    const float lockFov = cfg.soft_aim_enabled ? cfg.soft_aim_fov
                        : (cfg.crosshair_fov ? cfg.fov_radius : std::min(sw, sh) * 0.32f);

    bool hasThreat = false;
    float closestThreatM = FLT_MAX;
    std::string threatName;
    const char* threatDir = "NEAR";
    int threatCount = 0;

    if ((cfg.esp_enabled || cfg.soft_aim_enabled || cfg.esp_closest_lock || cfg.esp_threat_warn) && ws.has_vp) {
        for (const auto& e : ws.enemies) {
            if (!e.alive || !e.has_pos) continue;
            if (cfg.hide_bots && e.is_bot) continue;

            const ImU32 color = e.is_bot ? botBaseCol : playerBaseCol;
            const ClipPt4 headClip = TransformToClip4(ws.vp, e.head);

            float hx = 0.0f, hy = 0.0f, hw = -1.0f;
            float rx = 0.0f, ry = 0.0f, rw = -1.0f;
            const bool h_ok = ProjectColMajor(ws.vp, e.head, sw, sh, hx, hy, hw);
            const bool r_ok = ProjectColMajor(ws.vp, e.root, sw, sh, rx, ry, rw);
            const bool inFront = (h_ok && r_ok);
            const bool onScreen = inFront &&
                hx >= 12.0f && hx <= sw - 12.0f &&
                hy >= 12.0f && hy <= sh - 12.0f;

            if (cfg.esp_alert && !onScreen && e.dist <= 150.0f && offscreenCount < 32) {
                float dx = 0.0f, dy = 0.0f;
                if (std::isfinite(headClip.x) && std::isfinite(headClip.y) && std::isfinite(headClip.w)) {
                    if (headClip.w <= 0.01f) {
                        dx = headClip.x;
                        dy = std::max(0.25f, -headClip.w);
                    } else {
                        const float invW = 1.0f / headClip.w;
                        dx = (headClip.x * invW) * (sw * 0.5f);
                        dy = -(headClip.y * invW) * (sh * 0.5f);
                    }
                }
                if (dx * dx + dy * dy > 1e-6f) {
                    offscreenCands[offscreenCount++] = { dx, dy, e.dist, color };
                }
            }

            // Directional Threat Warning check (runs even if enemy is BEHIND you!)
            if (cfg.esp_threat_warn && ws.has_local_pos && e.dist > 0.5f && e.dist <= cfg.threat_dist_m) {
                ++threatCount;
                if (e.dist < closestThreatM) {
                    closestThreatM = e.dist;
                    threatName = e.nick.empty() ? (e.is_bot ? "Bot" : "Player") : e.nick;
                    hasThreat = true;
                    const float dxw = e.root.x - ws.local_pos.x;
                    const float dzw = e.root.z - ws.local_pos.z;
                    const float fwdDot   = dxw * ws.cam_fwd_x + dzw * ws.cam_fwd_z;
                    const float rightDot = dxw * ws.cam_fwd_z - dzw * ws.cam_fwd_x;
                    if (std::fabs(fwdDot) >= std::fabs(rightDot)) {
                        threatDir = (fwdDot >= 0.0f) ? "FRONT" : "BEHIND";
                    } else {
                        threatDir = (rightDot >= 0.0f) ? "RIGHT" : "LEFT";
                    }
                }
            }

            if (!inFront) continue;

            // Closest Enemy Lock / Touch-Aim target selection (strictly inside FOV)
            if ((cfg.esp_closest_lock || cfg.soft_aim_enabled) &&
                (!cfg.soft_aim_skip_bots || !e.is_bot)) {
                byte_mem::Vec3 aimPt = e.head;
                if (cfg.soft_aim_bone == 1) {
                    aimPt = e.has_neck_pos ? e.neck : byte_mem::Vec3{ e.head.x, e.head.y - 0.16f, e.head.z };
                } else if (cfg.soft_aim_bone == 2) {
                    aimPt = e.has_chest_pos ? e.chest : byte_mem::Vec3{ e.head.x, e.head.y - 0.36f, e.head.z };
                }
                float ax = hx, ay = hy, aw = hw;
                if (ProjectColMajor(ws.vp, aimPt, sw, sh, ax, ay, aw)) {
                    const float d2d = std::hypot(ax - sw * 0.5f, ay - sh * 0.5f);
                    if (d2d <= lockFov && d2d < bestLockDist2D) {
                        bestLockDist2D = d2d;
                        bestLock.valid = true;
                        bestLock.sx = ax;
                        bestLock.sy = ay;
                        bestLock.dist_m = e.dist;
                        bestLock.hp = e.hp;
                        bestLock.is_bot = e.is_bot;
                        bestLock.nick = e.nick.empty() ? (e.is_bot ? "Bot" : "Player") : e.nick;
                    }
                }
            }

            if (!cfg.esp_enabled) continue;

            const float marginX = sw * 1.2f;
            const float marginY = sh * 1.2f;
            if (hx < -marginX || hx > marginX + sw || hy < -marginY || hy > marginY + sh) continue;
            if (rx < -marginX || rx > marginX + sw || ry < -marginY || ry > marginY + sh) continue;

            float bH = std::fabs(ry - hy);
            if (bH < 10.0f) bH = 10.0f;

            const float lineFade = std::clamp(1.0f - (e.dist - 140.0f) / 280.0f, 0.72f, 1.0f);

            if (cfg.esp_line) {
                ImVec2 start(sw * 0.5f, cfg.esp_line_target == 0 ? (80.0f * uiScale)
                                      : (cfg.esp_line_target == 1 ? (sh * 0.5f) : sh));
                const ImU32 lineCol = ScaleColorAlpha(color, 0.52f * lineFade);
                draw->AddLine(start, ImVec2(hx, hy), lineCol, std::max(1.0f, lineThick * 0.88f));
            }

            if (cfg.esp_skeleton && e.bone_count > 0) {
                const float sThick = std::clamp(cfg.skel_thick * 0.88f * uiScale, 1.1f, 3.2f);
                const float headR  = std::clamp(bH * 0.105f, 2.8f, 5.8f * uiScale);
                const ImU32 headCol = ScaleColorAlpha(color, 0.92f * lineFade);
                const ImU32 boneCol = ScaleColorAlpha(color, 0.90f * lineFade);
                draw->AddCircle(ImVec2(hx, hy), headR, headCol, 14, sThick);
                for (int b = 0; b < e.bone_count; ++b) {
                    float ax = 0, ay = 0, aw = 0, bx = 0, by = 0, bw = 0;
                    if (ProjectColMajor(ws.vp, e.bones[b].from, sw, sh, ax, ay, aw) &&
                        ProjectColMajor(ws.vp, e.bones[b].to,   sw, sh, bx, by, bw)) {
                        draw->AddLine(ImVec2(ax, ay), ImVec2(bx, by), boneCol, sThick);
                        if (cfg.esp_filled_box) {
                            draw->AddCircleFilled(ImVec2(ax, ay), std::max(1.8f, sThick * 0.9f), ScaleColorAlpha(color, 0.85f), 8);
                        }
                    }
                }
            }

            const float bW = std::max(6.0f, bH * 0.58f);
            const float x = rx - (bW * 0.5f);
            const float y = hy;
            float nameplateTopLift = 0.0f;

            if (cfg.esp_filled_box) {
                const ImU32 fillTop = ScaleColorAlpha(color, 0.24f * lineFade);
                const ImU32 fillBot = ScaleColorAlpha(color, 0.08f * lineFade);
                draw->AddRectFilledMultiColor(ImVec2(x, y), ImVec2(x + bW, y + bH), fillTop, fillTop, fillBot, fillBot);
                if (!cfg.esp_box) {
                    draw->AddRect(ImVec2(x, y), ImVec2(x + bW, y + bH), ScaleColorAlpha(color, 0.65f * lineFade), 2.0f, 0, boxThick);
                }
            }
            if (cfg.esp_box) {
                const ImU32 boxCol = ScaleColorAlpha(color, 0.95f * lineFade);
                if (useGhibliStyle) {
                    nameplateTopLift = DrawGhibliKitsuneBox(draw, x, y, bW, bH, boxCol, boxThick);
                } else {
                    const float lW = std::max(4.0f, bW * 0.24f);
                    const float lH = std::max(4.0f, bH * 0.19f);
                    const ImU32 shCol = IM_COL32(0, 0, 0, static_cast<int>(180.0f * lineFade));
                    const ImVec2 corners[8][2] = {
                        { ImVec2(x, y),           ImVec2(x + lW, y) },
                        { ImVec2(x, y),           ImVec2(x, y + lH) },
                        { ImVec2(x + bW, y),      ImVec2(x + bW - lW, y) },
                        { ImVec2(x + bW, y),      ImVec2(x + bW, y + lH) },
                        { ImVec2(x, y + bH),      ImVec2(x + lW, y + bH) },
                        { ImVec2(x, y + bH),      ImVec2(x, y + bH - lH) },
                        { ImVec2(x + bW, y + bH), ImVec2(x + bW - lW, y + bH) },
                        { ImVec2(x + bW, y + bH), ImVec2(x + bW, y + bH - lH) }
                    };
                    for (int c = 0; c < 8; ++c) {
                        draw->AddLine(corners[c][0], corners[c][1], shCol, boxThick + 1.2f);
                        draw->AddLine(corners[c][0], corners[c][1], boxCol, boxThick);
                    }
                }
            }

            if (cfg.esp_skill) {
                const std::string sk = FormatOperatorSkillLabel(e.chip_skill_id, e.ult_skill_id, e.wildcard_skill_id, e.small_skill_id);
                if (!sk.empty()) {
                    const float skPx = 13.0f * uiScale;
                    const ImVec2 skSz = CalcFontSz(sk.c_str(), skPx, true);
                    const float spW = skSz.x + 12.0f * uiScale;
                    const float spH = skSz.y + 5.0f * uiScale;
                    const float spX = hx - spW * 0.5f;
                    const float spY = y + bH + 4.0f * uiScale;
                    const ImU32 skCol = ThemeAccentCol(cfg.theme_id);
                    draw->AddRectFilled(ImVec2(spX, spY), ImVec2(spX + spW, spY + spH), IM_COL32(12, 14, 22, 220), spH * 0.5f);
                    draw->AddRect(ImVec2(spX, spY), ImVec2(spX + spW, spY + spH), WithAlphaU32(skCol, 0.85f), spH * 0.5f, 0, 1.1f);
                    DrawUiText(draw, ImVec2(spX + 6.0f * uiScale, spY + 2.5f * uiScale), skPx, TintLightU32(skCol, 0.45f, 255), sk.c_str(), true);
                }
            }

            if (cfg.esp_name || cfg.esp_distance || cfg.esp_health) {
                char dTxt[16];
                std::snprintf(dTxt, sizeof(dTxt), "%dm", static_cast<int>(e.dist));
                const char* nameTxt = e.nick.empty() ? (e.is_bot ? "Bot" : "Player") : e.nick.c_str();
                const int curHp = std::clamp(static_cast<int>((e.hp * 100.0f) / std::max(1.0f, e.max_hp)), 0, 100);
                const float headAnchorY = y - nameplateTopLift;

                if (useGhibliStyle && cfg.esp_name) {
                    DrawGhibliNameplate(draw, hx, headAnchorY, nameTxt, dTxt, cfg.esp_distance, cfg.esp_health, curHp, color, uiScale);
                } else {
                    const float namePx = 18.5f * uiScale;
                    const float distPx = 16.5f * uiScale;
                    const bool showName = cfg.esp_name;
                    const bool showDist = cfg.esp_distance;
                    const bool showHp   = cfg.esp_health;
                    const bool hasText  = showName || showDist;

                    if (!hasText && showHp) {
                        const float barW = std::clamp(bW, 36.0f * uiScale, 60.0f * uiScale);
                        const float barH = 4.2f * uiScale;
                        const float bx   = hx - barW * 0.5f;
                        const float by   = headAnchorY - barH - 5.0f * uiScale;
                        const float hpW  = barW * static_cast<float>(curHp) / 100.0f;
                        const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                                    std::min(510 * curHp / 100, 255), 55, 255);
                        draw->AddRectFilled(ImVec2(bx - 1.0f, by - 1.0f), ImVec2(bx + barW + 1.0f, by + barH + 1.0f),
                                            IM_COL32(8, 10, 14, 225), 2.5f);
                        if (hpW > 0.5f) draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + hpW, by + barH), hCol, 2.0f);
                    } else if (hasText) {
                        const float padX = 7.0f * uiScale, padY = 3.2f * uiScale, gapX = 6.0f * uiScale;
                        const float dotSpace = 10.5f * uiScale;
                        const ImVec2 nameSz = showName ? CalcFontSz(nameTxt, namePx, true) : ImVec2(0.0f, 0.0f);
                        const ImVec2 distSz = showDist ? CalcFontSz(dTxt, distPx, false)   : ImVec2(0.0f, 0.0f);
                        const float rowW = dotSpace + nameSz.x + distSz.x + ((showName && showDist) ? gapX : 0.0f);
                        const float rowH = std::max(nameSz.y, distSz.y);
                        const float hpExtra = showHp ? (6.8f * uiScale) : 0.0f;
                        const float boxW = std::max(54.0f * uiScale, rowW + padX * 2.0f);
                        const float boxH = rowH + padY * 2.0f + hpExtra;
                        const float boxX = hx - boxW * 0.5f;
                        const float boxY = headAnchorY - boxH - 6.0f * uiScale;

                        draw->AddRectFilled(ImVec2(boxX, boxY), ImVec2(boxX + boxW, boxY + boxH),
                                            IM_COL32(10, 12, 18, 222), 5.0f * uiScale);
                        draw->AddRect(ImVec2(boxX, boxY), ImVec2(boxX + boxW, boxY + boxH),
                                      ScaleColorAlpha(color, 0.85f), 5.0f * uiScale, 0, 1.15f);

                        float curX = boxX + padX;
                        const float midY = boxY + padY + rowH * 0.5f;
                        const float dotR = 3.3f * uiScale;
                        if (e.is_bot) draw->AddCircle(ImVec2(curX + dotR, midY), dotR, color, 12, 1.4f * uiScale);
                        else draw->AddCircleFilled(ImVec2(curX + dotR, midY), dotR, color, 12);
                        curX += dotSpace;

                        if (showName) {
                            DrawUiText(draw, ImVec2(curX, boxY + padY), namePx, IM_COL32(252, 254, 255, 255), nameTxt, true);
                            curX += nameSz.x + gapX;
                        }
                        if (showDist) {
                            DrawUiText(draw, ImVec2(curX, boxY + padY + (rowH - distSz.y) * 0.5f), distPx, color, dTxt, false);
                        }
                        if (showHp) {
                            const float barW = boxW - padX * 2.0f;
                            const float barH = 3.6f * uiScale;
                            const float barY = boxY + boxH - barH - 2.6f * uiScale;
                            const float hpW  = barW * static_cast<float>(curHp) / 100.0f;
                            const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                                        std::min(510 * curHp / 100, 255), 55, 255);
                            draw->AddRectFilled(ImVec2(boxX + padX, barY), ImVec2(boxX + padX + barW, barY + barH),
                                                IM_COL32(255, 255, 255, 42), 2.0f);
                            if (hpW > 0.5f) {
                                draw->AddRectFilled(ImVec2(boxX + padX, barY), ImVec2(boxX + padX + hpW, barY + barH), hCol, 2.0f);
                            }
                        }
                    }
                }
            }
        }
    }

    {
        std::lock_guard<std::mutex> lk(g_eng.lock_mtx);
        g_eng.locked_target = bestLock;
    }

    // Closest Enemy Lock HUD + Target Reticle
    if (cfg.esp_closest_lock && bestLock.valid) {
        const ImU32 lockCol = IM_COL32(255, 214, 72, 235);
        const float dr = 9.0f * uiScale;
        ImVec2 diamond[4] = {
            ImVec2(bestLock.sx, bestLock.sy - dr),
            ImVec2(bestLock.sx + dr, bestLock.sy),
            ImVec2(bestLock.sx, bestLock.sy + dr),
            ImVec2(bestLock.sx - dr, bestLock.sy)
        };
        draw->AddLine(ImVec2(sw * 0.5f, sh * 0.5f), ImVec2(bestLock.sx, bestLock.sy), IM_COL32(255, 214, 72, 125), 1.3f * uiScale);
        draw->AddPolyline(diamond, 4, lockCol, ImDrawFlags_Closed, 1.8f * uiScale);

        char lbuf[96];
        std::snprintf(lbuf, sizeof(lbuf), "LOCK: %s | %.0fm | %.0fHP",
                      bestLock.nick.c_str(), bestLock.dist_m, bestLock.hp);
        const float lpx = 14.5f * uiScale;
        const ImVec2 lsz = CalcFontSz(lbuf, lpx, true);
        const float lpW = lsz.x + 22.0f * uiScale;
        const float lpH = 28.0f * uiScale;
        const float lpx0 = (sw - lpW) * 0.5f;
        const float lpy0 = sh - lpH - 36.0f * uiScale;
        draw->AddRectFilled(ImVec2(lpx0, lpy0), ImVec2(lpx0 + lpW, lpy0 + lpH), IM_COL32(14, 16, 24, 224), lpH * 0.5f);
        draw->AddRect(ImVec2(lpx0, lpy0), ImVec2(lpx0 + lpW, lpy0 + lpH), lockCol, lpH * 0.5f, 0, 1.25f);
        DrawUiText(draw, ImVec2(lpx0 + 11.0f * uiScale, lpy0 + (lpH - lsz.y) * 0.5f), lpx, lockCol, lbuf, true);
    }

    // Directional Close-Range Threat Warning Banner
    if (cfg.esp_threat_warn && hasThreat) {
        const bool isBehind = (std::strcmp(threatDir, "BEHIND") == 0);
        const ImU32 warnCol = isBehind ? IM_COL32(255, 62, 78, 245) : IM_COL32(255, 174, 52, 245);
        char wbuf[96];
        if (threatCount > 1) {
            std::snprintf(wbuf, sizeof(wbuf), "THREAT (%d) : %s %.0fm [%s]",
                          threatCount, threatName.c_str(), closestThreatM, threatDir);
        } else {
            std::snprintf(wbuf, sizeof(wbuf), "THREAT : %s %.0fm [%s]",
                          threatName.c_str(), closestThreatM, threatDir);
        }
        const float wpx = 16.0f * uiScale;
        const ImVec2 wsz = CalcFontSz(wbuf, wpx, true);
        const float wpW = wsz.x + 28.0f * uiScale;
        const float wpH = 34.0f * uiScale;
        const float wx0 = (sw - wpW) * 0.5f;
        const float wy0 = (cfg.esp_count ? 92.0f : 44.0f) * uiScale;
        draw->AddRectFilled(ImVec2(wx0, wy0), ImVec2(wx0 + wpW, wy0 + wpH), IM_COL32(24, 10, 14, 232), wpH * 0.5f);
        draw->AddRect(ImVec2(wx0, wy0), ImVec2(wx0 + wpW, wy0 + wpH), warnCol, wpH * 0.5f, 0, 1.6f);
        DrawUiText(draw, ImVec2(wx0 + 14.0f * uiScale, wy0 + (wpH - wsz.y) * 0.5f), wpx, warnCol, wbuf, true);
    }

    if (cfg.esp_enabled && cfg.esp_alert && offscreenCount > 0) {
        constexpr int kMaxArrows = 6;
        if (offscreenCount > kMaxArrows) {
            std::partial_sort(offscreenCands, offscreenCands + kMaxArrows, offscreenCands + offscreenCount,
                [](const OffscreenArrowCand& a, const OffscreenArrowCand& b) {
                    return a.dist_m < b.dist_m;
                });
            offscreenCount = kMaxArrows;
        }
        for (int ai = 0; ai < offscreenCount; ++ai) {
            const auto& c = offscreenCands[ai];
            DrawOffscreenEnemyArrow(draw, sw, sh, uiScale, c.dx, c.dy, c.dist_m, c.col);
        }
    }

    if (cfg.esp_enabled && cfg.esp_count && ws.match_game != 0) {
        char pT[16], bT[16];
        std::snprintf(pT, sizeof(pT), "%d", ws.total_real);
        std::snprintf(bT, sizeof(bT), "%d", cfg.hide_bots ? 0 : ws.total_bots);
        const float numPx = 23.0f * uiScale;
        const float lblPx = 14.5f * uiScale;
        const ImVec2 pSz     = CalcFontSz(pT, numPx, true);
        const ImVec2 bSz     = CalcFontSz(bT, numPx, true);
        const ImVec2 plLblSz = CalcFontSz("PLY", lblPx, true);
        const ImVec2 btLblSz = CalcFontSz("BOT", lblPx, true);

        const float pillH  = 40.0f * uiScale;
        const float padX   = 16.0f * uiScale;
        const float dotR   = 4.8f * uiScale;
        const float dotAdv = 14.0f * uiScale;
        const float lblGap = 7.0f * uiScale;
        const float midGap = 24.0f * uiScale;
        const float pillW  = padX * 2.0f + dotAdv + plLblSz.x + lblGap + pSz.x + midGap + dotAdv + btLblSz.x + lblGap + bSz.x;
        const float px = (sw - pillW) * 0.5f;
        const float py = 42.0f * uiScale;
        const float r  = pillH * 0.5f;

        draw->AddRectFilled(ImVec2(px, py), ImVec2(px + pillW, py + pillH), IM_COL32(12, 14, 20, 226), r);
        draw->AddRect(ImVec2(px, py), ImVec2(px + pillW, py + pillH), IM_COL32(255, 255, 255, 72), r, 0, 1.3f);

        float cx = px + padX;
        const float cy = py + pillH * 0.5f;
        draw->AddCircleFilled(ImVec2(cx + dotR, cy), dotR, IM_COL32(244, 72, 84, 255), 14);
        cx += dotAdv;
        DrawUiText(draw, ImVec2(cx, cy - plLblSz.y * 0.5f), lblPx, IM_COL32(196, 204, 218, 240), "PLY", true);
        cx += plLblSz.x + lblGap;
        DrawUiText(draw, ImVec2(cx, cy - pSz.y * 0.5f), numPx, IM_COL32(255, 255, 255, 255), pT, true);
        cx += pSz.x + midGap * 0.5f;

        draw->AddLine(ImVec2(cx, py + 8.0f * uiScale), ImVec2(cx, py + pillH - 8.0f * uiScale), IM_COL32(255, 255, 255, 58), 1.2f);
        cx += midGap * 0.5f;

        draw->AddCircleFilled(ImVec2(cx + dotR, cy), dotR, IM_COL32(66, 224, 138, 255), 14);
        cx += dotAdv;
        DrawUiText(draw, ImVec2(cx, cy - btLblSz.y * 0.5f), lblPx, IM_COL32(196, 204, 218, 240), "BOT", true);
        cx += btLblSz.x + lblGap;
        DrawUiText(draw, ImVec2(cx, cy - bSz.y * 0.5f), numPx, IM_COL32(255, 255, 255, 255), bT, true);
    }

    if (cfg.server_hud && !ws.udp_endpoints.empty()) {
        float sy_pos = sh - 34.0f - static_cast<float>(ws.udp_endpoints.size()) * 22.0f;
        DrawUiText(draw, ImVec2(24.0f, sy_pos - 22.0f), 15.0f * uiScale, IM_COL32(190, 148, 255, 235), "SERVER UDP:", true);
        for (const auto& ep : ws.udp_endpoints) {
            DrawUiText(draw, ImVec2(24.0f, sy_pos), 15.0f * uiScale, IM_COL32(235, 235, 255, 225), ep.c_str(), false);
            sy_pos += 22.0f;
        }
    }
}

// =========================================================================
// Smoothly Draggable Circular 2D Mini-Radar
// =========================================================================
static void RenderOriginalRadar2D(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh) {
    if (!cfg.radar_enabled) return;
    if (!ws.has_local_pos && !cfg.menu_open) return;

    const float radDiameter = std::clamp(cfg.radar_size, 130.0f, 300.0f);
    const float radRange = std::clamp(cfg.radar_range, 40.0f, 350.0f);
    const float footerH = 26.0f;
    const float winW = radDiameter + 14.0f;
    const float winH = radDiameter + footerH + 12.0f;

    static ImVec2 s_radarPos(-1.0f, -1.0f);
    if (s_radarPos.x < 0.0f || s_radarPos.y < 0.0f) {
        s_radarPos = ImVec2(sw - winW - 28.0f, std::max(36.0f, sh * 0.04f));
    }
    s_radarPos.x = std::clamp(s_radarPos.x, 4.0f, std::max(4.0f, sw - winW - 4.0f));
    s_radarPos.y = std::clamp(s_radarPos.y, 4.0f, std::max(4.0f, sh - winH - 4.0f));

    ImGui::SetNextWindowPos(s_radarPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##byte_radar2d", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImGui::SetCursorScreenPos(s_radarPos);
        ImGui::InvisibleButton("##byte_radar_drag", ImVec2(winW, winH));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4.0f)) {
            s_radarPos.x += ImGui::GetIO().MouseDelta.x;
            s_radarPos.y += ImGui::GetIO().MouseDelta.y;
        }

        ImDrawList* rdl = ImGui::GetWindowDrawList();
        const ImVec2 wPos = s_radarPos;
        const ImVec2 wEnd(wPos.x + winW, wPos.y + winH);
        const float r = radDiameter * 0.5f;
        const ImVec2 c(wPos.x + winW * 0.5f, wPos.y + 6.0f + r);

        const ImU32 accent  = ThemeAccentCol(cfg.theme_id);
        const ImU32 bgDisc  = IM_COL32(10, 13, 20, 224);
        const ImU32 rimCol  = WithAlphaU32(accent, 0.88f);
        const ImU32 gridCol = IM_COL32(150, 170, 205, 68);

        rdl->AddCircleFilled(c, r, bgDisc, 48);
        rdl->AddCircle(c, r * 0.33f, gridCol, 32, 1.0f);
        rdl->AddCircle(c, r * 0.66f, gridCol, 36, 1.0f);
        rdl->AddLine(ImVec2(c.x - r + 4.0f, c.y), ImVec2(c.x + r - 4.0f, c.y), gridCol, 1.0f);
        rdl->AddLine(ImVec2(c.x, c.y - r + 4.0f), ImVec2(c.x, c.y + r - 4.0f), gridCol, 1.0f);

        const float fx = ws.cam_fwd_x;
        const float fz = ws.cam_fwd_z;
        const float scale = (r - 8.0f) / radRange;

        {
            const float coneR = r * 0.92f;
            const float baseAng = cfg.radar_rotate ? (-kPi * 0.5f) : std::atan2(-fz, fx);
            const float halfFov = kPi * 0.25f;
            ImVec2 conePts[10];
            conePts[0] = c;
            for (int k = 0; k < 9; ++k) {
                const float a = baseAng - halfFov + (halfFov * 2.0f) * (static_cast<float>(k) / 8.0f);
                conePts[k + 1] = ImVec2(c.x + std::cos(a) * coneR, c.y + std::sin(a) * coneR);
            }
            rdl->AddConvexPolyFilled(conePts, 10, WithAlphaU32(accent, 0.18f));
            rdl->AddLine(c, conePts[1], WithAlphaU32(accent, 0.52f), 1.0f);
            rdl->AddLine(c, conePts[9], WithAlphaU32(accent, 0.52f), 1.0f);
        }

        {
            const char* dirs[4] = { "N", "E", "S", "W" };
            const float dVec[4][2] = { {0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {-1.0f, 0.0f} };
            const float cRad = r - 12.0f;
            for (int k = 0; k < 4; ++k) {
                const float vx = dVec[k][0], vz = dVec[k][1];
                const float px = cfg.radar_rotate ? (c.x + (vx * fz - vz * fx) * cRad) : (c.x + vx * cRad);
                const float py = cfg.radar_rotate ? (c.y - (vx * fx + vz * fz) * cRad) : (c.y - vz * cRad);
                const ImVec2 tsz = CalcFontSz(dirs[k], 14.0f, true);
                const ImU32 dCol = (k == 0) ? IM_COL32(255, 96, 104, 245) : IM_COL32(186, 198, 222, 185);
                DrawUiText(rdl, ImVec2(px - tsz.x * 0.5f, py - tsz.y * 0.5f), 14.0f, dCol, dirs[k], true);
            }
        }

        int shownReal = 0, shownBot = 0;
        if (ws.has_local_pos) {
            const float maxPlotR = r - 7.0f;
            const ImU32 colBot  = Float4ToU32(cfg.bot_col, IM_COL32(66, 224, 138, 245));
            const ImU32 colReal = IM_COL32(246, 56, 72, 255);
            const ImU32 colInk  = IM_COL32(10, 12, 16, 235);

            for (const auto& e : ws.enemies) {
                if (!e.alive || !e.has_pos) continue;
                if (cfg.hide_bots && e.is_bot) continue;

                const float dx = e.root.x - ws.local_pos.x;
                const float dy = e.root.y - ws.local_pos.y;
                const float dz = e.root.z - ws.local_pos.z;

                float bx = 0.0f, by = 0.0f;
                if (cfg.radar_rotate) {
                    const float localFwd   = dx * fx + dz * fz;
                    const float localRight = dx * fz - dz * fx;
                    bx = c.x + localRight * scale;
                    by = c.y - localFwd * scale;
                } else {
                    bx = c.x + dx * scale;
                    by = c.y - dz * scale;
                }

                const float ox = bx - c.x, oy = by - c.y;
                const float len = std::hypot(ox, oy);
                const bool clamped = (len > maxPlotR);
                if (clamped && len > 0.001f) {
                    const float k = maxPlotR / len;
                    bx = c.x + ox * k;
                    by = c.y + oy * k;
                }

                if (e.is_bot) {
                    ++shownBot;
                    const float dotR = clamped ? 3.5f : 4.5f;
                    rdl->AddCircleFilled(ImVec2(bx, by), dotR + 1.2f, colInk, 12);
                    rdl->AddCircleFilled(ImVec2(bx, by), dotR, colBot, 12);
                } else {
                    ++shownReal;
                    const float dotR = clamped ? 4.2f : 5.2f;
                    rdl->AddCircleFilled(ImVec2(bx, by), dotR + 1.3f, colInk, 12);
                    rdl->AddCircleFilled(ImVec2(bx, by), dotR, colReal, 12);
                    if (!clamped && std::fabs(dy) > 4.5f) {
                        const float dir = (dy > 0.0f) ? -1.0f : 1.0f;
                        const float cy = by + dir * (dotR + 3.5f);
                        rdl->AddTriangleFilled(
                            ImVec2(bx, cy + dir * 3.5f),
                            ImVec2(bx - 3.5f, cy - dir * 1.5f),
                            ImVec2(bx + 3.5f, cy - dir * 1.5f),
                            IM_COL32(255, 240, 240, 235));
                    }
                }
            }
        }

        rdl->AddCircle(c, r, rimCol, 48, 1.8f);
        {
            const float a = cfg.radar_rotate ? (-kPi * 0.5f) : std::atan2(-fz, fx);
            const float ca = std::cos(a), sa = std::sin(a);
            const ImVec2 tip(c.x + ca * 7.0f, c.y + sa * 7.0f);
            const ImVec2 lft(c.x - ca * 4.5f - sa * 4.5f, c.y - sa * 4.5f + ca * 4.5f);
            const ImVec2 rgt(c.x - ca * 4.5f + sa * 4.5f, c.y - sa * 4.5f - ca * 4.5f);
            rdl->AddTriangleFilled(tip, lft, rgt, IM_COL32(255, 255, 255, 255));
            rdl->AddCircleFilled(c, 2.4f, rimCol, 12);
        }

        char foot[48];
        if (!ws.has_local_pos) std::snprintf(foot, sizeof(foot), "%.0fm | WAIT MATCH", radRange);
        else std::snprintf(foot, sizeof(foot), "%.0fm | P:%d B:%d", radRange, shownReal, shownBot);

        const ImVec2 fSz = CalcFontSz(foot, 14.0f, true);
        const float fpW = std::min(winW - 4.0f, fSz.x + 18.0f);
        const float fpH = 22.0f;
        const ImVec2 fpMin(c.x - fpW * 0.5f, wEnd.y - fpH - 1.0f);
        const ImVec2 fpMax(c.x + fpW * 0.5f, wEnd.y - 1.0f);
        rdl->AddRectFilled(fpMin, fpMax, IM_COL32(12, 15, 22, 232), fpH * 0.5f);
        rdl->AddRect(fpMin, fpMax, WithAlphaU32(accent, 0.72f), fpH * 0.5f, 0, 1.0f);
        DrawUiText(rdl, ImVec2(c.x - fSz.x * 0.5f, fpMin.y + (fpH - fSz.y) * 0.5f), 14.0f,
                   IM_COL32(245, 240, 255, 255), foot, true);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

// =========================================================================
// Draggable Vertical Dynamic Island Pill
// =========================================================================
static void DrawStudioDynamicIsland(OverlayConfig& cfg, float sw, float sh, float S) {
    const float pillW = 44.0f * S;
    const float pillH = 138.0f * S;
    const float glow = 6.0f * S;
    const ImVec2 winSize(pillW + glow * 2.0f, pillH + glow * 2.0f);

    static ImVec2 s_offset(0.0f, 0.0f);
    static bool s_dragging = false;

    const float notchX = 10.0f * S;
    const ImVec2 winPos(
        std::clamp(notchX + s_offset.x, 0.0f, std::max(0.0f, sw - winSize.x)),
        std::clamp(((sh - winSize.y) * 0.5f) + s_offset.y, 0.0f, std::max(0.0f, sh - winSize.y)));

    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(winSize, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##luveun_dynamic_island", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const ImVec2 p(winPos.x + glow, winPos.y + glow);
        const ImVec2 q(p.x + pillW, p.y + pillH);
        const float r = pillW * 0.5f;

        ImGui::SetCursorScreenPos(p);
        ImGui::InvisibleButton("##luveun_island_hit", ImVec2(pillW, pillH));
        const bool hovered = ImGui::IsItemHovered();
        const bool active  = ImGui::IsItemActive();

        if (ImGui::IsItemActivated()) s_dragging = false;
        if (active && ImGui::IsMouseDragging(0, 6.0f * S)) {
            s_dragging = true;
            s_offset.x += ImGui::GetIO().MouseDelta.x;
            s_offset.y += ImGui::GetIO().MouseDelta.y;
        }
        if (hovered && ImGui::IsMouseReleased(0) && !s_dragging) {
            cfg.menu_open = !cfg.menu_open;
        }

        const bool dark = IsDarkStudioTheme(cfg.theme_id);
        const float op  = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
        const ImU32 cardFill = WithAlphaU32(dark ? IM_COL32(30, 32, 43, 255) : IM_COL32(246, 247, 250, 255), 0.97f * op);
        const ImU32 borderCol = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 28, 42, 255), 0.14f * op);
        const ImU32 ink = WithAlphaU32(dark ? IM_COL32(242, 244, 250, 255) : IM_COL32(24, 26, 34, 255), 0.96f * op);

        ImDrawList* d = ImGui::GetWindowDrawList();
        DrawStudioRect(d, p, q, r, cardFill, borderCol, 1.2f, dark, op, true);

        const ImVec2 c((p.x + q.x) * 0.5f, (p.y + q.y) * 0.5f);

        const ImVec2 plusC(c.x, p.y + 28.0f * S);
        d->AddLine(ImVec2(plusC.x - 6.0f * S, plusC.y), ImVec2(plusC.x + 6.0f * S, plusC.y), ink, 1.8f * S);
        d->AddLine(ImVec2(plusC.x, plusC.y - 6.0f * S), ImVec2(plusC.x, plusC.y + 6.0f * S), ink, 1.8f * S);

        const bool isRec = (g_eng.record_pid.load() > 0);
        const ImU32 dotCol = isRec
            ? WithAlphaU32(IM_COL32(255, 72, 88, 255), op)
            : WithAlphaU32(IM_COL32(110, 231, 168, 255), op);
        d->AddCircleFilled(c, (cfg.menu_open ? 4.2f : 3.4f) * S, dotCol, 16);

        const ImVec2 cc(c.x, q.y - 24.0f * S);
        if (cfg.menu_open) {
            d->AddLine(ImVec2(cc.x - 5.0f * S, cc.y + 2.2f * S), ImVec2(cc.x, cc.y - 3.0f * S), ink, 1.9f * S);
            d->AddLine(ImVec2(cc.x, cc.y - 3.0f * S), ImVec2(cc.x + 5.0f * S, cc.y + 2.2f * S), ink, 1.9f * S);
        } else {
            d->AddLine(ImVec2(cc.x - 5.0f * S, cc.y - 2.2f * S), ImVec2(cc.x, cc.y + 3.0f * S), ink, 1.9f * S);
            d->AddLine(ImVec2(cc.x, cc.y + 3.0f * S), ImVec2(cc.x + 5.0f * S, cc.y - 2.2f * S), ink, 1.9f * S);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

// =========================================================================
// Touch-Scroll Aware Tap Helper + StudioUI Widgets
// =========================================================================
static inline bool IsScrollSafeTap() {
    // Only fires on finger-UP if the user tapped cleanly (NOT after a swipe-scroll!)
    return !g_eng.scroll.dragging && !g_eng.scroll.suppress_clicks &&
           ImGui::IsItemHovered() && ImGui::IsMouseReleased(0);
}

static void UpdateSmoothTouchScroll(ImVec2 pane_pos, ImVec2 pane_size, float S, int active_page) {
    TouchScrollState& st = g_eng.scroll;
    ImGuiIO& io = ImGui::GetIO();

    if (st.last_page != active_page) {
        st.last_page = active_page;
        st.active = false;
        st.dragging = false;
        st.suppress_clicks = false;
        st.slider_locked = false;
        st.velocity = 0.0f;
        ImGui::SetScrollY(0.0f);
    }

    st.suppress_clicks = false;

    const float maxScroll = ImGui::GetScrollMaxY();
    const bool insidePane =
        io.MousePos.x >= pane_pos.x && io.MousePos.x <= (pane_pos.x + pane_size.x) &&
        io.MousePos.y >= pane_pos.y && io.MousePos.y <= (pane_pos.y + pane_size.y);

    if (ImGui::IsMouseClicked(0)) {
        st.slider_locked = false;
        if (insidePane && maxScroll > 1.0f) {
            st.active = true;
            st.dragging = false;
            st.start_pos = io.MousePos;
            st.last_pos  = io.MousePos;
            st.velocity  = 0.0f;
        } else {
            st.active = false;
            st.dragging = false;
        }
    }

    if (st.active) {
        if (st.slider_locked) {
            st.active = false;
            st.dragging = false;
            st.velocity = 0.0f;
        } else if (ImGui::IsMouseDown(0)) {
            const float dyTotal = std::fabs(io.MousePos.y - st.start_pos.y);
            const float dxTotal = std::fabs(io.MousePos.x - st.start_pos.x);
            if (!st.dragging && dyTotal > 10.0f * S && dyTotal >= dxTotal * 0.75f) {
                st.dragging = true;
            }
            if (st.dragging) {
                const float deltaY = st.last_pos.y - io.MousePos.y;
                if (std::fabs(deltaY) > 0.01f) {
                    const float curY = ImGui::GetScrollY();
                    ImGui::SetScrollY(std::clamp(curY + deltaY, 0.0f, maxScroll));
                    const float instVel = deltaY / std::max(io.DeltaTime, 1.0f / 240.0f);
                    st.velocity = st.velocity * 0.35f + instVel * 0.65f;
                }
            }
            st.last_pos = io.MousePos;
        } else {
            // Finger lifted: suppress tap on this release frame if we were scrolling
            if (st.dragging) {
                st.suppress_clicks = true;
            }
            st.active = false;
            st.dragging = false;
        }
    } else if (!ImGui::IsMouseDown(0) && std::fabs(st.velocity) > 8.0f && maxScroll > 1.0f) {
        // Gentle inertial glide after flicking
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

static void DrawStudioNavIcon(ImDrawList* d, int idx, ImVec2 c, float r, ImU32 col, float th) {
    switch (idx) {
        case 0: // Home
            d->AddLine(ImVec2(c.x - r, c.y - r * 0.1f), ImVec2(c.x, c.y - r * 0.95f), col, th);
            d->AddLine(ImVec2(c.x, c.y - r * 0.95f), ImVec2(c.x + r, c.y - r * 0.1f), col, th);
            d->AddRect(ImVec2(c.x - r * 0.65f, c.y - r * 0.15f), ImVec2(c.x + r * 0.65f, c.y + r * 0.85f), col, 1.5f, 0, th);
            break;
        case 1: // Visuals (Eye)
            d->AddCircle(c, r * 0.36f, col, 14, th);
            d->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x, c.y - r * 0.68f), col, th);
            d->AddLine(ImVec2(c.x, c.y - r * 0.68f), ImVec2(c.x + r, c.y), col, th);
            d->AddLine(ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r * 0.68f), col, th);
            d->AddLine(ImVec2(c.x, c.y + r * 0.68f), ImVec2(c.x - r, c.y), col, th);
            break;
        case 2: // Touch Aim (Crosshair)
            d->AddCircle(c, r * 0.68f, col, 16, th);
            d->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x - r * 0.35f, c.y), col, th);
            d->AddLine(ImVec2(c.x + r * 0.35f, c.y), ImVec2(c.x + r, c.y), col, th);
            d->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y - r * 0.35f), col, th);
            d->AddLine(ImVec2(c.x, c.y + r * 0.35f), ImVec2(c.x, c.y + r), col, th);
            break;
        case 3: // Radar
            d->AddCircle(c, r * 0.92f, col, 18, th);
            d->AddCircle(c, r * 0.45f, col, 14, th * 0.85f);
            d->AddLine(c, ImVec2(c.x + r * 0.68f, c.y - r * 0.62f), col, th);
            break;
        case 4: // Hitbox (Cube)
            d->AddRect(ImVec2(c.x - r * 0.72f, c.y - r * 0.72f), ImVec2(c.x + r * 0.72f, c.y + r * 0.72f), col, 2.0f, 0, th);
            d->AddCircleFilled(c, r * 0.25f, col, 10);
            break;
        default: // Settings (Gear)
            d->AddCircle(c, r * 0.52f, col, 14, th);
            for (int k = 0; k < 6; ++k) {
                const float a = static_cast<float>(k) * (kPi / 3.0f);
                d->AddLine(ImVec2(c.x + std::cos(a) * r * 0.55f, c.y + std::sin(a) * r * 0.55f),
                           ImVec2(c.x + std::cos(a) * r * 0.95f, c.y + std::sin(a) * r * 0.95f), col, th);
            }
            break;
    }
}

static bool DrawStudioToggleCard(const char* id, const char* label, const char* sub, bool* val,
                                 float card_w, float S, const OverlayConfig& cfg) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op  = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 accent = ThemeAccentCol(cfg.theme_id);
    const ImU32 cardBg = WithAlphaU32(dark ? IM_COL32(30, 32, 43, 255) : IM_COL32(242, 243, 247, 255), 0.96f * op);
    const ImU32 border = *val
        ? WithAlphaU32(accent, 0.55f * op)
        : WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 28, 42, 255), 0.12f * op);
    const ImU32 ink    = WithAlphaU32(dark ? IM_COL32(242, 244, 250, 255) : IM_COL32(24, 26, 34, 255), 0.96f * op);
    const ImU32 muted  = WithAlphaU32(dark ? IM_COL32(158, 164, 184, 255) : IM_COL32(102, 108, 124, 255), 0.90f * op);

    const float h = 56.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 q(p.x + card_w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();

    ImGui::InvisibleButton(id, ImVec2(card_w, h));
    const bool tapped = IsScrollSafeTap();
    if (tapped) *val = !(*val);

    DrawStudioRect(d, p, q, 14.0f * S, cardBg, border, 1.15f, dark, op, false);

    const float titlePx = 15.0f * S;
    const float subPx   = 11.8f * S;
    if (sub && sub[0]) {
        DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 10.0f * S), titlePx, ink, label, true);
        DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 30.0f * S), subPx, muted, sub, false);
    } else {
        const ImVec2 tsz = CalcFontSz(label, titlePx, true);
        DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + (h - tsz.y) * 0.5f), titlePx, ink, label, true);
    }

    const float swW = 44.0f * S;
    const float swH = 24.0f * S;
    const ImVec2 sw0(q.x - swW - 12.0f * S, p.y + (h - swH) * 0.5f);
    const ImVec2 sw1(sw0.x + swW, sw0.y + swH);
    const ImU32 swFill = *val
        ? WithAlphaU32(accent, op)
        : WithAlphaU32(dark ? IM_COL32(52, 56, 74, 255) : IM_COL32(204, 208, 220, 255), op);
    d->AddRectFilled(sw0, sw1, swFill, swH * 0.5f);

    const float knobR = (swH * 0.5f) - 3.2f * S;
    const float knobX = *val ? (sw1.x - swH * 0.5f) : (sw0.x + swH * 0.5f);
    d->AddCircleFilled(ImVec2(knobX, sw0.y + swH * 0.5f), knobR, WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 18);

    return tapped;
}

static bool DrawStudioSliderCard(const char* id, const char* label, float* val,
                                 float lo, float hi, const char* fmt,
                                 float card_w, float S, const OverlayConfig& cfg) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op  = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 accent = ThemeAccentCol(cfg.theme_id);
    const ImU32 cardBg = WithAlphaU32(dark ? IM_COL32(30, 32, 43, 255) : IM_COL32(242, 243, 247, 255), 0.96f * op);
    const ImU32 border = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 28, 42, 255), 0.12f * op);
    const ImU32 ink    = WithAlphaU32(dark ? IM_COL32(242, 244, 250, 255) : IM_COL32(24, 26, 34, 255), 0.96f * op);

    const float h = 58.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 q(p.x + card_w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();

    DrawStudioRect(d, p, q, 13.0f * S, cardBg, border, 1.0f, dark, op, false);

    char vbuf[32];
    std::snprintf(vbuf, sizeof(vbuf), fmt, *val);
    const float lblPx = 14.0f * S;
    DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 8.0f * S), lblPx, ink, label, true);
    const ImVec2 vsz = CalcFontSz(vbuf, lblPx, true);
    DrawUiText(d, ImVec2(q.x - vsz.x - 14.0f * S, p.y + 8.0f * S), lblPx, WithAlphaU32(accent, op), vbuf, true);

    const float trackL = p.x + 16.0f * S;
    const float trackR = q.x - 16.0f * S;
    const float trackY = p.y + 40.0f * S;
    const float trackH = 6.0f * S;

    ImGui::SetCursorScreenPos(ImVec2(trackL - 8.0f * S, p.y + 24.0f * S));
    ImGui::InvisibleButton(id, ImVec2((trackR - trackL) + 16.0f * S, 30.0f * S));
    bool changed = false;
    if (ImGui::IsItemActive() && !g_eng.scroll.dragging) {
        const ImVec2 mpos = ImGui::GetIO().MousePos;
        const float dx = std::fabs(mpos.x - g_eng.scroll.start_pos.x);
        const float dy = std::fabs(mpos.y - g_eng.scroll.start_pos.y);
        // Lock slider when dragging horizontally or tapping directly on track
        if (dx > 5.0f * S && dx >= dy) {
            g_eng.scroll.slider_locked = true;
        }
        if (g_eng.scroll.slider_locked || (dx < 5.0f * S && dy < 8.0f * S)) {
            const float t = std::clamp((mpos.x - trackL) / std::max(1.0f, trackR - trackL), 0.0f, 1.0f);
            *val = lo + t * (hi - lo);
            changed = true;
        }
    }

    const float frac = std::clamp((*val - lo) / std::max(0.0001f, hi - lo), 0.0f, 1.0f);
    const float thumbX = trackL + frac * (trackR - trackL);

    d->AddRectFilled(ImVec2(trackL, trackY - trackH * 0.5f), ImVec2(trackR, trackY + trackH * 0.5f),
                     WithAlphaU32(dark ? IM_COL32(55, 60, 80, 255) : IM_COL32(210, 214, 226, 255), op), trackH * 0.5f);
    d->AddRectFilled(ImVec2(trackL, trackY - trackH * 0.5f), ImVec2(thumbX, trackY + trackH * 0.5f),
                     WithAlphaU32(accent, op), trackH * 0.5f);
    d->AddCircleFilled(ImVec2(thumbX, trackY), 8.2f * S, WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 18);
    d->AddCircle(ImVec2(thumbX, trackY), 8.2f * S, WithAlphaU32(accent, op), 18, 2.0f * S);

    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 8.0f * S));
    return changed;
}

static bool DrawStudioSegmentRow(const char* id, const char* label, int* val,
                                 const char* const* items, int count,
                                 float card_w, float S, const OverlayConfig& cfg) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op  = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 accent = ThemeAccentCol(cfg.theme_id);
    const ImU32 cardBg = WithAlphaU32(dark ? IM_COL32(30, 32, 43, 255) : IM_COL32(242, 243, 247, 255), 0.96f * op);
    const ImU32 border = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 28, 42, 255), 0.12f * op);
    const ImU32 ink    = WithAlphaU32(dark ? IM_COL32(242, 244, 250, 255) : IM_COL32(24, 26, 34, 255), 0.96f * op);

    const float h = 64.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 q(p.x + card_w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();

    DrawStudioRect(d, p, q, 13.0f * S, cardBg, border, 1.0f, dark, op, false);
    DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 7.0f * S), 13.5f * S, ink, label, true);

    bool changed = false;
    const float pad = 10.0f * S;
    const float gap = 6.0f * S;
    const float btnW = (card_w - pad * 2.0f - gap * static_cast<float>(count - 1)) / static_cast<float>(std::max(1, count));
    const float btnH = 26.0f * S;
    const float btnY = p.y + 30.0f * S;

    for (int i = 0; i < count; ++i) {
        const ImVec2 b0(p.x + pad + static_cast<float>(i) * (btnW + gap), btnY);
        const ImVec2 b1(b0.x + btnW, b0.y + btnH);
        char bid[48];
        std::snprintf(bid, sizeof(bid), "%s_%d", id, i);
        ImGui::SetCursorScreenPos(b0);
        ImGui::InvisibleButton(bid, ImVec2(btnW, btnH));
        if (IsScrollSafeTap()) {
            *val = i;
            changed = true;
        }
        const bool sel = (*val == i);
        const ImU32 fill = sel
            ? WithAlphaU32(accent, op)
            : WithAlphaU32(dark ? IM_COL32(42, 46, 62, 255) : IM_COL32(226, 229, 238, 255), op);
        d->AddRectFilled(b0, b1, fill, btnH * 0.5f);
        const ImVec2 tsz = CalcFontSz(items[i], 12.6f * S, sel);
        const ImU32 tcol = sel ? WithAlphaU32(IM_COL32(255, 255, 255, 255), op) : ink;
        DrawUiText(d, ImVec2(b0.x + (btnW - tsz.x) * 0.5f, b0.y + (btnH - tsz.y) * 0.5f), 12.6f * S, tcol, items[i], sel);
    }

    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 8.0f * S));
    return changed;
}

// =========================================================================
// Main LUV / EUN Editorial StudioUI Window
// =========================================================================
static void RenderStudioControlCenter(const WorldSnapshot& ws, OverlayConfig& cfg, float sw, float sh, float S) {
    if (!cfg.menu_open) return;

    static ImVec2 s_winPos(-1.0f, -1.0f);
    static ImVec2 s_winSize(0.0f, 0.0f);
    static double s_lastTap = -10.0;

    if (s_winSize.x <= 0.0f || s_winSize.y <= 0.0f) {
        s_winSize = ImVec2(std::min(760.0f * S, sw - 28.0f), std::min(490.0f * S, sh - 28.0f));
    }
    const float minW = std::min(560.0f * S, sw - 12.0f);
    const float minH = std::min(380.0f * S, sh - 12.0f);
    s_winSize.x = std::clamp(s_winSize.x, minW, std::max(minW, sw - 12.0f));
    s_winSize.y = std::clamp(s_winSize.y, minH, std::max(minH, sh - 12.0f));

    if (s_winPos.x < 0.0f || s_winPos.y < 0.0f) {
        s_winPos = ImVec2(std::floor((sw - s_winSize.x) * 0.5f), std::floor((sh - s_winSize.y) * 0.5f));
    }
    s_winPos.x = std::clamp(s_winPos.x, 6.0f, std::max(6.0f, sw - s_winSize.x - 6.0f));
    s_winPos.y = std::clamp(s_winPos.y, 6.0f, std::max(6.0f, sh - s_winSize.y - 6.0f));

    const ImVec2 pos = s_winPos;
    const ImVec2 size = s_winSize;
    const ImVec2 end(pos.x + size.x, pos.y + size.y);

    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##luveun_studio_menu", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImDrawList* d = ImGui::GetWindowDrawList();
        const bool dark   = IsDarkStudioTheme(cfg.theme_id);
        const float op    = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
        const ImU32 accent = ThemeAccentCol(cfg.theme_id);
        const ImU32 winBg  = WithAlphaU32(dark ? IM_COL32(19, 21, 29, 255) : IM_COL32(252, 253, 255, 255), 0.97f * op);
        const ImU32 border = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 28, 42, 255), 0.14f * op);
        const ImU32 ink    = WithAlphaU32(dark ? IM_COL32(242, 244, 250, 255) : IM_COL32(24, 26, 34, 255), 0.96f * op);
        const ImU32 muted  = WithAlphaU32(dark ? IM_COL32(158, 164, 184, 255) : IM_COL32(102, 108, 124, 255), 0.88f * op);
        const ImU32 cardBg = WithAlphaU32(dark ? IM_COL32(30, 32, 43, 255) : IM_COL32(242, 243, 247, 255), 0.96f * op);
        const ImU32 mintBg = WithAlphaU32(IM_COL32(174, 244, 194, 255), op);

        DrawStudioRect(d, pos, end, 24.0f * S, winBg, border, 1.25f, dark, op, true);

        const float topY = pos.y + 13.0f * S;
        const float topH = 36.0f * S;
        const float topMidY = topY + topH * 0.5f;

        {
            const char* modeLbl = (cfg.hitbox_enabled || cfg.soft_aim_enabled) ? "READ+WRITE" : "READ-ONLY SAFE";
            const ImVec2 msz = CalcFontSz(modeLbl, 12.2f * S, true);
            const float pw = msz.x + 30.0f * S;
            const ImVec2 p0(pos.x + 18.0f * S, topY);
            const ImVec2 p1(p0.x + pw, topY + topH);
            DrawStudioRect(d, p0, p1, topH * 0.5f, cardBg, border, 1.0f, dark, op, false);
            const ImU32 dot = (cfg.hitbox_enabled || cfg.soft_aim_enabled) ? IM_COL32(242, 164, 56, 255) : IM_COL32(74, 214, 136, 255);
            d->AddCircleFilled(ImVec2(p0.x + 13.0f * S, topMidY), 3.8f * S, WithAlphaU32(dot, op), 14);
            DrawUiText(d, ImVec2(p0.x + 22.0f * S, p0.y + (topH - msz.y) * 0.5f), 12.2f * S, ink, modeLbl, true);
        }

        // Center Draggable "LUV / EUN" Header
        {
            const float dragW = 190.0f * S;
            const ImVec2 br0(pos.x + (size.x - dragW) * 0.5f, pos.y + 4.0f * S);
            ImGui::SetCursorScreenPos(br0);
            ImGui::InvisibleButton("##luveun_window_drag", ImVec2(dragW, topH + 10.0f * S));
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 3.0f * S)) {
                s_winPos.x += ImGui::GetIO().MouseDelta.x;
                s_winPos.y += ImGui::GetIO().MouseDelta.y;
            } else if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(0)) {
                const double nowT = ImGui::GetTime();
                if (nowT - s_lastTap < 0.35) {
                    s_winPos = ImVec2(std::floor((sw - size.x) * 0.5f), std::floor((sh - size.y) * 0.5f));
                    s_lastTap = -10.0;
                } else {
                    s_lastTap = nowT;
                }
            }
            const float centerX = pos.x + size.x * 0.5f;
            const ImVec2 l1 = CalcFontSz("LUV", 13.0f * S, true);
            const ImVec2 l2 = CalcFontSz("EUN", 13.0f * S, true);
            DrawUiText(d, ImVec2(centerX - l1.x * 0.5f, pos.y + 8.0f * S), 13.0f * S, ink, "LUV", true);
            DrawUiText(d, ImVec2(centerX - l2.x * 0.5f, pos.y + 22.0f * S), 13.0f * S, WithAlphaU32(accent, op), "EUN", true);
        }

        // Right Header Buttons
        {
            float rx = end.x - 16.0f * S;

            const float clsD = 32.0f * S;
            const ImVec2 clsP(rx - clsD, topMidY - clsD * 0.5f);
            ImGui::SetCursorScreenPos(clsP);
            if (ImGui::InvisibleButton("##luveun_close_btn", ImVec2(clsD, clsD))) {
                cfg.menu_open = false;
            }
            const ImVec2 clsC(clsP.x + clsD * 0.5f, topMidY);
            d->AddCircleFilled(clsC, clsD * 0.5f, cardBg, 20);
            d->AddCircle(clsC, clsD * 0.5f, border, 20, 1.1f);
            d->AddLine(ImVec2(clsC.x - 4.5f * S, clsC.y - 4.5f * S), ImVec2(clsC.x + 4.5f * S, clsC.y + 4.5f * S), ink, 1.6f * S);
            d->AddLine(ImVec2(clsC.x + 4.5f * S, clsC.y - 4.5f * S), ImVec2(clsC.x - 4.5f * S, clsC.y + 4.5f * S), ink, 1.6f * S);
            rx = clsP.x - 8.0f * S;

            const char* svLbl = "# Save";
            const ImVec2 svSz = CalcFontSz(svLbl, 12.2f * S, true);
            const float svW = svSz.x + 24.0f * S;
            const ImVec2 sv0(rx - svW, topY), sv1(rx, topY + topH);
            ImGui::SetCursorScreenPos(sv0);
            if (ImGui::InvisibleButton("##luveun_save_btn", ImVec2(svW, topH))) {
                SaveConfigToFile(cfg);
            }
            d->AddRectFilled(sv0, sv1, mintBg, topH * 0.5f);
            DrawUiText(d, ImVec2(sv0.x + (svW - svSz.x) * 0.5f, sv0.y + (topH - svSz.y) * 0.5f),
                       12.2f * S, WithAlphaU32(IM_COL32(20, 34, 24, 255), op), svLbl, true);
            rx = sv0.x - 8.0f * S;

            const char* shLbl = "Shot";
            const ImVec2 shSz = CalcFontSz(shLbl, 12.2f * S, true);
            const float shW = shSz.x + 22.0f * S;
            const ImVec2 sh0(rx - shW, topY), sh1(rx, topY + topH);
            ImGui::SetCursorScreenPos(sh0);
            if (ImGui::InvisibleButton("##luveun_shot_btn", ImVec2(shW, topH))) {
                TriggerRootScreenshot();
            }
            DrawStudioRect(d, sh0, sh1, topH * 0.5f, cardBg, border, 1.0f, dark, op, false);
            DrawUiText(d, ImVec2(sh0.x + (shW - shSz.x) * 0.5f, sh0.y + (topH - shSz.y) * 0.5f),
                       12.2f * S, ink, shLbl, true);
            rx = sh0.x - 8.0f * S;

            const char* hiLbl = "Hi, VaSsS";
            const ImVec2 hiSz = CalcFontSz(hiLbl, 12.0f * S, true);
            const float hiW = hiSz.x + 28.0f * S;
            const ImVec2 hi0(rx - hiW, topY), hi1(rx, topY + topH);
            ImGui::SetCursorScreenPos(hi0);
            if (ImGui::InvisibleButton("##luveun_hi_home", ImVec2(hiW, topH))) {
                cfg.active_page = 0;
            }
            DrawStudioRect(d, hi0, hi1, topH * 0.5f, cardBg, border, 1.0f, dark, op, false);
            d->AddCircleFilled(ImVec2(hi0.x + 12.0f * S, topMidY), 3.4f * S,
                               WithAlphaU32(IM_COL32(74, 214, 136, 255), op), 14);
            DrawUiText(d, ImVec2(hi0.x + 20.0f * S, hi0.y + (topH - hiSz.y) * 0.5f), 12.0f * S, ink, hiLbl, true);
        }

        // Left Vertical Icon Rail
        const float railW = 54.0f * S;
        const float railX = pos.x + 14.0f * S;
        const float bodyTopY = topY + topH + 14.0f * S;
        const float bodyBotY = end.y - 16.0f * S;

        static const char* kNavNames[6] = { "Home", "Visuals", "Soft Aim", "Radar", "Hitbox", "Settings" };
        const float btnD = 38.0f * S;
        const float btnGap = 8.0f * S;
        for (int i = 0; i < 6; ++i) {
            const ImVec2 np(railX + (railW - btnD) * 0.5f, bodyTopY + static_cast<float>(i) * (btnD + btnGap));
            char nid[32];
            std::snprintf(nid, sizeof(nid), "##nav_rail_%d", i);
            ImGui::SetCursorScreenPos(np);
            if (ImGui::InvisibleButton(nid, ImVec2(btnD, btnD))) {
                cfg.active_page = i;
            }
            const bool isCur = (cfg.active_page == i);
            const ImVec2 nc(np.x + btnD * 0.5f, np.y + btnD * 0.5f);
            if (isCur) {
                d->AddCircleFilled(nc, btnD * 0.5f, WithAlphaU32(accent, op), 24);
                DrawStudioNavIcon(d, i, nc, 9.0f * S, WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 1.75f * S);
            } else {
                d->AddCircleFilled(nc, btnD * 0.5f, cardBg, 24);
                d->AddCircle(nc, btnD * 0.5f, border, 24, 1.0f);
                DrawStudioNavIcon(d, i, nc, 8.6f * S, ink, 1.6f * S);
            }
        }

        // Content Body with Smooth Finger Touch-Drag Scrolling!
        const float cx = railX + railW + 14.0f * S;
        const float cw = std::max(260.0f * S, (end.x - 18.0f * S) - cx);
        const float ch = std::max(160.0f * S, bodyBotY - bodyTopY);

        const float hdrH = 30.0f * S;
        DrawUiText(d, ImVec2(cx, bodyTopY + 3.0f * S), 18.0f * S, ink, kNavNames[std::clamp(cfg.active_page, 0, 5)], true);
        {
            std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
            if (!g_eng.toast_msg.empty() && std::chrono::steady_clock::now() < g_eng.toast_until) {
                const ImVec2 tsz = CalcFontSz(g_eng.toast_msg.c_str(), 12.5f * S, true);
                const ImVec2 tp0(cx + cw - tsz.x - 20.0f * S, bodyTopY + 1.0f * S);
                const ImVec2 tp1(cx + cw, bodyTopY + 25.0f * S);
                d->AddRectFilled(tp0, tp1, mintBg, 12.0f * S);
                DrawUiText(d, ImVec2(tp0.x + 10.0f * S, tp0.y + (24.0f * S - tsz.y) * 0.5f),
                           12.5f * S, IM_COL32(20, 34, 24, 255), g_eng.toast_msg.c_str(), true);
            }
        }

        const float contentY = bodyTopY + hdrH + 6.0f * S;
        const float contentH = std::max(120.0f * S, ch - hdrH - 6.0f * S);
        const ImVec2 panePos(cx, contentY);
        const ImVec2 paneSz(cw, contentH);

        ImGui::SetCursorScreenPos(panePos);
        ImGui::BeginChild("##luveun_page_scroll", paneSz, false, ImGuiWindowFlags_NoBackground);
        {
            // Run touch-drag scroll BEFORE processing child taps so scroll suppresses clicks cleanly!
            UpdateSmoothTouchScroll(panePos, paneSz, S, cfg.active_page);

            const float availW = std::max(200.0f * S, ImGui::GetContentRegionAvail().x - 10.0f * S);
            const float colGap = 10.0f * S;
            const float halfW  = (availW - colGap) * 0.5f;

            auto two_col_toggles = [&](const char* id1, const char* l1, const char* s1, bool* v1,
                                       const char* id2, const char* l2, const char* s2, bool* v2) {
                const ImVec2 rowStart = ImGui::GetCursorScreenPos();
                DrawStudioToggleCard(id1, l1, s1, v1, halfW, S, cfg);
                ImGui::SetCursorScreenPos(ImVec2(rowStart.x + halfW + colGap, rowStart.y));
                DrawStudioToggleCard(id2, l2, s2, v2, halfW, S, cfg);
                ImGui::SetCursorScreenPos(ImVec2(rowStart.x, rowStart.y + 64.0f * S));
            };

            if (cfg.active_page == 0) {
                const ImVec2 hp0 = ImGui::GetCursorScreenPos();
                const ImVec2 hp1(hp0.x + availW, hp0.y + 84.0f * S);
                ImDrawList* cd = ImGui::GetWindowDrawList();
                DrawStudioRect(cd, hp0, hp1, 16.0f * S, cardBg, WithAlphaU32(accent, 0.45f * op), 1.2f, dark, op, false);
                DrawUiText(cd, ImVec2(hp0.x + 16.0f * S, hp0.y + 12.0f * S), 16.5f * S, ink, "Stage 2.11 - Pure External Engine", true);
                char st1[128], st2[128];
                std::snprintf(st1, sizeof(st1), "CODM PID: %d  |  PLY: %d  BOT: %d  |  VP: %s",
                              ws.codm_pid, ws.total_real, ws.total_bots, ws.has_vp ? "LOCKED" : "WAIT");
                int32_t my_sk = ws.local_chip_skill;
                if (my_sk <= 0) my_sk = ws.local_ult_skill;
                if (my_sk <= 0) my_sk = ws.local_wild_skill;
                if (my_sk <= 0) my_sk = ws.local_small_skill;
                std::snprintf(st2, sizeof(st2), "Skills: %s  |  MySkill: %d",
                              ws.skill_decode_status.empty() ? "wait" : ws.skill_decode_status.c_str(), my_sk);
                DrawUiText(cd, ImVec2(hp0.x + 16.0f * S, hp0.y + 38.0f * S), 13.0f * S, WithAlphaU32(accent, op), st1, true);
                DrawUiText(cd, ImVec2(hp0.x + 16.0f * S, hp0.y + 58.0f * S), 12.2f * S, muted, st2, false);
                ImGui::SetCursorScreenPos(ImVec2(hp0.x, hp1.y + 10.0f * S));

                two_col_toggles("##hm_esp", "Player ESP", "Master switch", &cfg.esp_enabled,
                                "##hm_rad", "2D Mini Radar", "Draggable circular", &cfg.radar_enabled);
                two_col_toggles("##hm_skel", "16-Bone Skeleton", "Anti-twitch filter", &cfg.esp_skeleton,
                                "##hm_bots", "Hide Bots", "Players only", &cfg.hide_bots);

                const ImVec2 capRow = ImGui::GetCursorScreenPos();
                const float capH = 46.0f * S;
                ImGui::SetCursorScreenPos(capRow);
                ImGui::InvisibleButton("##home_shot_btn", ImVec2(halfW, capH));
                if (IsScrollSafeTap()) TriggerRootScreenshot();
                DrawStudioRect(cd, capRow, ImVec2(capRow.x + halfW, capRow.y + capH), 13.0f * S,
                               WithAlphaU32(accent, 0.90f * op), border, 1.0f, dark, op, false);
                const char* shotTxt = "Take Full Screenshot (PNG)";
                const ImVec2 stSz = CalcFontSz(shotTxt, 13.5f * S, true);
                DrawUiText(cd, ImVec2(capRow.x + (halfW - stSz.x) * 0.5f, capRow.y + (capH - stSz.y) * 0.5f),
                           13.5f * S, IM_COL32(255, 255, 255, 255), shotTxt, true);

                const ImVec2 recP0(capRow.x + halfW + colGap, capRow.y);
                ImGui::SetCursorScreenPos(recP0);
                ImGui::InvisibleButton("##home_rec_btn", ImVec2(halfW, capH));
                if (IsScrollSafeTap()) ToggleRootScreenRecord();
                const bool isRec = (g_eng.record_pid.load() > 0);
                DrawStudioRect(cd, recP0, ImVec2(recP0.x + halfW, recP0.y + capH), 13.0f * S,
                               isRec ? WithAlphaU32(IM_COL32(226, 56, 72, 255), op) : cardBg,
                               isRec ? WithAlphaU32(IM_COL32(255, 110, 120, 255), op) : border, 1.1f, dark, op, false);
                const char* recTxt = isRec ? "Stop Screen Record (MP4)" : "Start Full Screen Record";
                const ImVec2 rtSz = CalcFontSz(recTxt, 13.5f * S, true);
                DrawUiText(cd, ImVec2(recP0.x + (halfW - rtSz.x) * 0.5f, recP0.y + (capH - rtSz.y) * 0.5f),
                           13.5f * S, isRec ? IM_COL32(255, 255, 255, 255) : ink, recTxt, true);
                ImGui::SetCursorScreenPos(ImVec2(capRow.x, capRow.y + capH + 14.0f * S));
            } else if (cfg.active_page == 1) {
                static const char* kStyles[2] = { "Classic (Original)", "Ghibli (Kitsune)" };
                DrawStudioSegmentRow("##esp_sty", "ESP Visual Theme", &cfg.esp_style, kStyles, 2, availW, S, cfg);

                two_col_toggles("##v_esp", "Enable ESP", "Master switch", &cfg.esp_enabled,
                                "##v_box", "Corner Box", "Crisp 0.58 ratio", &cfg.esp_box);
                two_col_toggles("##v_skel", "16-Bone Skeleton", "Clamped limbs", &cfg.esp_skeleton,
                                "##v_line", "Snaplines", "Translucent guide", &cfg.esp_line);
                two_col_toggles("##v_name", "Player Names", "DPI nameplate", &cfg.esp_name,
                                "##v_dist", "Distance", "Meters readout", &cfg.esp_distance);
                two_col_toggles("##v_hp", "Health Bar", "Gradient HP", &cfg.esp_health,
                                "##v_cnt", "Counter [PLY|BOT]", "Top capsule", &cfg.esp_count);
                two_col_toggles("##v_alt", "Off-Screen Darts", "6 closest threats", &cfg.esp_alert,
                                "##v_bot", "Hide Bots", "Real players only", &cfg.hide_bots);
                two_col_toggles("##v_fill", "Wallhack Fill+Glow", "Read-Only body fill", &cfg.esp_filled_box,
                                "##v_skl", "Operator Skills", "BR Class / Ult badge", &cfg.esp_skill);
                two_col_toggles("##v_lck", "Closest Enemy Lock", "FOV reticle + HUD", &cfg.esp_closest_lock,
                                "##v_thr", "Threat Warning", "Close/behind alert", &cfg.esp_threat_warn);
                if (cfg.esp_threat_warn) {
                    DrawStudioSliderCard("##v_tdst", "Threat Alert Distance", &cfg.threat_dist_m, 10.0f, 60.0f, "%.0f m", availW, S, cfg);
                }

                static const char* kAnchors[3] = { "Top", "Center", "Bottom" };
                DrawStudioSegmentRow("##esp_la", "Snapline Anchor", &cfg.esp_line_target, kAnchors, 3, availW, S, cfg);

                two_col_toggles("##v_fov", "FOV Crosshair", "Center overlay", &cfg.crosshair_fov,
                                "##v_udp", "Server UDP HUD", "Bottom-left IP", &cfg.server_hud);
                if (cfg.crosshair_fov) {
                    static const char* kCross[3] = { "Circle", "Plus (+)", "Ekis (X)" };
                    DrawStudioSegmentRow("##esp_ct", "Crosshair Shape", &cfg.crosshair_type, kCross, 3, availW, S, cfg);
                    DrawStudioSliderCard("##esp_fr", "FOV Radius", &cfg.fov_radius, 40.0f, 420.0f, "%.0f px", availW, S, cfg);
                }
                DrawStudioSliderCard("##esp_st", "Skeleton Thickness", &cfg.skel_thick, 1.0f, 3.5f, "%.1f px", availW, S, cfg);
                {
                    ImDrawList* cd = ImGui::GetWindowDrawList();
                    const ImVec2 skRow = ImGui::GetCursorScreenPos();
                    const float shb = 40.0f * S;
                    ImGui::SetCursorScreenPos(skRow);
                    ImGui::InvisibleButton("##v_rld_sk", ImVec2(halfW, shb));
                    if (IsScrollSafeTap()) LoadCustomSkillMap(true);
                    DrawStudioRect(cd, skRow, ImVec2(skRow.x + halfW, skRow.y + shb), 12.0f * S, cardBg, border, 1.0f, dark, op, false);
                    const char* rlt = "Reload byte_skills.ini";
                    const ImVec2 rls = CalcFontSz(rlt, 12.8f * S, true);
                    DrawUiText(cd, ImVec2(skRow.x + (halfW - rls.x) * 0.5f, skRow.y + (shb - rls.y) * 0.5f), 12.8f * S, ink, rlt, true);

                    const ImVec2 pr0(skRow.x + halfW + colGap, skRow.y);
                    ImGui::SetCursorScreenPos(pr0);
                    ImGui::InvisibleButton("##v_dmp_sk", ImVec2(halfW, shb));
                    if (IsScrollSafeTap()) g_eng.dump_probe_req.store(true);
                    DrawStudioRect(cd, pr0, ImVec2(pr0.x + halfW, pr0.y + shb), 12.0f * S, cardBg, WithAlphaU32(accent, 0.55f * op), 1.0f, dark, op, false);
                    const char* dmt = "Log Live Skill IDs";
                    const ImVec2 dms = CalcFontSz(dmt, 12.8f * S, true);
                    DrawUiText(cd, ImVec2(pr0.x + (halfW - dms.x) * 0.5f, pr0.y + (shb - dms.y) * 0.5f), 12.8f * S, ink, dmt, true);
                    ImGui::SetCursorScreenPos(ImVec2(skRow.x, skRow.y + shb + 16.0f * S));
                }
            } else if (cfg.active_page == 2) {
                const ImVec2 ab0 = ImGui::GetCursorScreenPos();
                const ImVec2 ab1(ab0.x + availW, ab0.y + 58.0f * S);
                ImDrawList* cd = ImGui::GetWindowDrawList();
                char astat[128];
                std::snprintf(astat, sizeof(astat), "Soft Aimlock: %s",
                              ws.aim_lock_status.empty() ? "waiting..." : ws.aim_lock_status.c_str());
                const ImU32 bannerCol = ws.aim_is_writable ? IM_COL32(74, 214, 136, 255) : accent;
                DrawStudioRect(cd, ab0, ab1, 13.0f * S, cardBg, WithAlphaU32(bannerCol, 0.65f * op), 1.2f, dark, op, false);
                DrawUiText(cd, ImVec2(ab0.x + 14.0f * S, ab0.y + 9.0f * S), 13.5f * S, ink, astat, true);
                char asub[128];
                std::snprintf(asub, sizeof(asub), "Live write-verified (skips read-only Pawn+0x3C0) | Fire:%s ADS:%s",
                              ws.local_is_firing ? "YES" : "no", ws.local_is_aiming ? "YES" : "no");
                DrawUiText(cd, ImVec2(ab0.x + 14.0f * S, ab0.y + 31.0f * S), 11.4f * S, muted, asub, false);
                ImGui::SetCursorScreenPos(ImVec2(ab0.x, ab1.y + 10.0f * S));

                two_col_toggles("##am_en", "Enable Soft Aimlock", "Write-verified pull", &cfg.soft_aim_enabled,
                                "##am_hm", "Humanize Deadzone", "No crosshair jitter", &cfg.soft_aim_humanize);
                two_col_toggles("##am_sb", "Skip Bots", "Real players only", &cfg.soft_aim_skip_bots,
                                "##am_lk", "Show Lock Reticle", "FOV diamond + HUD", &cfg.esp_closest_lock);

                static const char* kTrigs[4] = { "Fire/ADS", "Fire Only", "ADS Only", "Always" };
                DrawStudioSegmentRow("##am_tg", "Aim Trigger Mode", &cfg.soft_aim_trigger, kTrigs, 4, availW, S, cfg);

                static const char* kBones[3] = { "Head", "Neck", "Chest" };
                DrawStudioSegmentRow("##am_bn", "Target Aim Bone", &cfg.soft_aim_bone, kBones, 3, availW, S, cfg);

                DrawStudioSliderCard("##am_sm", "Smoothness (Higher = Softer)", &cfg.soft_aim_smooth, 2.0f, 20.0f, "%.1f", availW, S, cfg);
                DrawStudioSliderCard("##am_ms", "Max Pull Speed (deg/tick)", &cfg.soft_aim_max_step, 0.5f, 8.0f, "%.1f deg", availW, S, cfg);
                DrawStudioSliderCard("##am_fv", "Aim FOV Radius", &cfg.soft_aim_fov, 40.0f, 360.0f, "%.0f px", availW, S, cfg);
                DrawStudioSliderCard("##am_md", "Max Aim Distance", &cfg.soft_aim_max_dist, 20.0f, 260.0f, "%.0f m", availW, S, cfg);

                const ImVec2 btnRow = ImGui::GetCursorScreenPos();
                const float bh = 42.0f * S;
                ImGui::SetCursorScreenPos(btnRow);
                ImGui::InvisibleButton("##am_rescan", ImVec2(halfW, bh));
                if (IsScrollSafeTap()) {
                    g_eng.rescan_aim_req.store(true);
                    SetToast("Turn camera in-match >8 deg");
                }
                DrawStudioRect(cd, btnRow, ImVec2(btnRow.x + halfW, btnRow.y + bh), 12.0f * S, cardBg, border, 1.0f, dark, op, false);
                const char* rsTxt = "Re-Scan Writable Aim";
                const ImVec2 rsSz = CalcFontSz(rsTxt, 13.0f * S, true);
                DrawUiText(cd, ImVec2(btnRow.x + (halfW - rsSz.x) * 0.5f, btnRow.y + (bh - rsSz.y) * 0.5f), 13.0f * S, ink, rsTxt, true);

                const ImVec2 dp0(btnRow.x + halfW + colGap, btnRow.y);
                ImGui::SetCursorScreenPos(dp0);
                ImGui::InvisibleButton("##am_probe", ImVec2(halfW, bh));
                if (IsScrollSafeTap()) {
                    g_eng.dump_probe_req.store(true);
                }
                DrawStudioRect(cd, dp0, ImVec2(dp0.x + halfW, dp0.y + bh), 12.0f * S, WithAlphaU32(accent, 0.85f * op), border, 1.0f, dark, op, false);
                const char* dpTxt = "Dump Full Probe (80w)";
                const ImVec2 dpSz = CalcFontSz(dpTxt, 13.0f * S, true);
                DrawUiText(cd, ImVec2(dp0.x + (halfW - dpSz.x) * 0.5f, dp0.y + (bh - dpSz.y) * 0.5f), 13.0f * S, IM_COL32(255, 255, 255, 255), dpTxt, true);
                ImGui::SetCursorScreenPos(ImVec2(btnRow.x, btnRow.y + bh + 14.0f * S));
            } else if (cfg.active_page == 3) {
                two_col_toggles("##r_en", "Circular 2D Radar", "Drag to move", &cfg.radar_enabled,
                                "##r_rot", "Rotate With View", "Compass & FOV cone", &cfg.radar_rotate);
                DrawStudioSliderCard("##r_rng", "Radar Range", &cfg.radar_range, 40.0f, 350.0f, "%.0f m", availW, S, cfg);
                DrawStudioSliderCard("##r_sz",  "Radar Diameter", &cfg.radar_size, 130.0f, 300.0f, "%.0f px", availW, S, cfg);

                const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                const ImVec2 rp1(rp0.x + availW, rp0.y + 52.0f * S);
                ImDrawList* cd = ImGui::GetWindowDrawList();
                DrawStudioRect(cd, rp0, rp1, 13.0f * S, cardBg, border, 1.0f, dark, op, false);
                char rbuf[128];
                std::snprintf(rbuf, sizeof(rbuf), "Origin: %s (%.1f, %.1f, %.1f)",
                              ws.has_cam_pos ? "VP-CAMERA" : (ws.has_local_pos ? "LOCAL MESH" : "WAIT"),
                              ws.local_pos.x, ws.local_pos.y, ws.local_pos.z);
                DrawUiText(cd, ImVec2(rp0.x + 14.0f * S, rp0.y + 16.0f * S), 13.5f * S, ink, rbuf, true);
                ImGui::SetCursorScreenPos(ImVec2(rp0.x, rp1.y + 14.0f * S));
            } else if (cfg.active_page == 4) {
                const ImVec2 hb0 = ImGui::GetCursorScreenPos();
                const ImVec2 hb1(hb0.x + availW, hb0.y + 58.0f * S);
                ImDrawList* cd = ImGui::GetWindowDrawList();
                DrawStudioRect(cd, hb0, hb1, 13.0f * S, cardBg, WithAlphaU32(IM_COL32(242, 164, 56, 255), 0.55f * op), 1.1f, dark, op, false);
                DrawUiText(cd, ImVec2(hb0.x + 14.0f * S, hb0.y + 10.0f * S), 13.5f * S, ink, "OFF = 100% Read-Only Mode (Safest)", true);
                DrawUiText(cd, ImVec2(hb0.x + 14.0f * S, hb0.y + 32.0f * S), 12.0f * S, muted, "ON writes collider floats via BYTE_IOC_WRITE (zero hooks). Auto-restores on OFF/Exit.", false);
                ImGui::SetCursorScreenPos(ImVec2(hb0.x, hb1.y + 10.0f * S));

                DrawStudioToggleCard("##hb_en", "Enable Pure-External Hitbox", "Modest 1.2x-2.0x recommended", &cfg.hitbox_enabled, availW, S, cfg);
                ImGui::SetCursorScreenPos(ImVec2(hb0.x, ImGui::GetCursorScreenPos().y + 6.0f * S));
                DrawStudioSliderCard("##hb_hd", "Head Collider Scale", &cfg.hitbox_head, 1.0f, 6.0f, "%.2fx", availW, S, cfg);
                DrawStudioSliderCard("##hb_bd", "Body Collider Scale", &cfg.hitbox_body, 1.0f, 6.0f, "%.2fx", availW, S, cfg);

                const ImVec2 rp = ImGui::GetCursorScreenPos();
                const float bh = 42.0f * S;
                ImGui::InvisibleButton("##hb_restore_btn", ImVec2(availW, bh));
                if (IsScrollSafeTap()) {
                    cfg.hitbox_enabled = false;
                    g_eng.force_restore_hitboxes.store(true);
                    SetToast("Vanilla hitboxes restored");
                }
                DrawStudioRect(cd, rp, ImVec2(rp.x + availW, rp.y + bh), 12.0f * S, cardBg, border, 1.0f, dark, op, false);
                const char* rtxt = "Restore Vanilla Hitboxes Now";
                const ImVec2 rsz = CalcFontSz(rtxt, 13.5f * S, true);
                DrawUiText(cd, ImVec2(rp.x + (availW - rsz.x) * 0.5f, rp.y + (bh - rsz.y) * 0.5f), 13.5f * S, ink, rtxt, true);
                ImGui::Dummy(ImVec2(1.0f, 14.0f * S));
            } else {
                static const char* kThemeNames[THEME_COUNT] = {
                    "Dawn Violet", "Sky Blue", "Night Red", "Amber Gold",
                    "Winter Cyan", "Emerald", "Light White", "Sakura Pink"
                };
                const ImVec2 tp0 = ImGui::GetCursorScreenPos();
                ImDrawList* cd = ImGui::GetWindowDrawList();
                DrawUiText(cd, ImVec2(tp0.x + 2.0f * S, tp0.y), 14.0f * S, ink, "StudioUI Theme Palette", true);
                const float chipW = (availW - 3.0f * 8.0f * S) * 0.25f;
                const float chipH = 34.0f * S;
                for (int ti = 0; ti < THEME_COUNT; ++ti) {
                    const int row = ti / 4;
                    const int col = ti % 4;
                    const ImVec2 b0(tp0.x + static_cast<float>(col) * (chipW + 8.0f * S),
                                    tp0.y + 24.0f * S + static_cast<float>(row) * (chipH + 8.0f * S));
                    const ImVec2 b1(b0.x + chipW, b0.y + chipH);
                    char tid[24];
                    std::snprintf(tid, sizeof(tid), "##thm_%d", ti);
                    ImGui::SetCursorScreenPos(b0);
                    ImGui::InvisibleButton(tid, ImVec2(chipW, chipH));
                    if (IsScrollSafeTap()) cfg.theme_id = ti;
                    const ImU32 tAcc = ThemeAccentCol(ti);
                    const bool isSel = (cfg.theme_id == ti);
                    DrawStudioRect(cd, b0, b1, 10.0f * S, isSel ? WithAlphaU32(tAcc, op) : cardBg,
                                   isSel ? WithAlphaU32(tAcc, op) : border, 1.2f, dark, op, false);
                    cd->AddCircleFilled(ImVec2(b0.x + 12.0f * S, b0.y + chipH * 0.5f), 4.5f * S,
                                        isSel ? IM_COL32(255, 255, 255, 255) : tAcc, 14);
                    const ImVec2 tsz = CalcFontSz(kThemeNames[ti], 11.8f * S, isSel);
                    DrawUiText(cd, ImVec2(b0.x + 22.0f * S, b0.y + (chipH - tsz.y) * 0.5f),
                               11.8f * S, isSel ? IM_COL32(255, 255, 255, 255) : ink, kThemeNames[ti], isSel);
                }
                ImGui::SetCursorScreenPos(ImVec2(tp0.x, tp0.y + 24.0f * S + 2.0f * (chipH + 8.0f * S) + 4.0f * S));

                DrawStudioSliderCard("##st_op", "Menu Opacity", &cfg.ui_alpha, 0.55f, 1.0f, "%.2f", availW, S, cfg);
                two_col_toggles("##st_sp", "Streamproof (Hide)", "Hide from screencap", &cfg.streamproof,
                                "##st_td", "Touch Cursor Dot", "Debug tap point", &cfg.show_touch_dot);

                // Pure Read-Only System Stretch Screen (wm size — zero game memory writes!)
                if (DrawStudioToggleCard("##st_str", "Stretch Screen (wm size)", "Zero memory writes, auto-resets", &cfg.stretch_enabled, availW, S, cfg)) {
                    ApplyStretchScreenState(cfg.stretch_enabled, cfg.stretch_preset);
                }
                ImGui::SetCursorScreenPos(ImVec2(tp0.x, ImGui::GetCursorScreenPos().y + 6.0f * S));
                static const char* kStretchPresets[3] = { "16:10 Wide", "4:3 Stretched", "iPad 4:3" };
                if (DrawStudioSegmentRow("##st_spr", "Stretch Aspect Preset", &cfg.stretch_preset, kStretchPresets, 3, availW, S, cfg)) {
                    if (cfg.stretch_enabled) ApplyStretchScreenState(true, cfg.stretch_preset);
                }

                static const char* kRots[5] = { "Auto", "0 deg", "90 deg", "180 deg", "270 deg" };
                int ridx = cfg.touch_rot_override + 1;
                if (DrawStudioSegmentRow("##st_rot", "Touch Rotation Override", &ridx, kRots, 5, availW, S, cfg)) {
                    cfg.touch_rot_override = ridx - 1;
                }

                // Reset All Features OFF + Exit Buttons
                const ImVec2 actRow = ImGui::GetCursorScreenPos();
                const float eh = 44.0f * S;
                ImGui::SetCursorScreenPos(actRow);
                ImGui::InvisibleButton("##st_reset_btn", ImVec2(halfW, eh));
                if (IsScrollSafeTap()) {
                    const int keepTheme = cfg.theme_id;
                    const float keepAlpha = cfg.ui_alpha;
                    const int keepRot = cfg.touch_rot_override;
                    cfg = OverlayConfig{};
                    cfg.menu_open = true;
                    cfg.active_page = 5;
                    ApplyStretchScreenState(false, 0);
                    cfg.theme_id = keepTheme;
                    cfg.ui_alpha = keepAlpha;
                    cfg.touch_rot_override = keepRot;
                    g_eng.force_restore_hitboxes.store(true);
                    SetToast("All features turned OFF");
                }
                DrawStudioRect(cd, actRow, ImVec2(actRow.x + halfW, actRow.y + eh), 12.0f * S, cardBg, border, 1.0f, dark, op, false);
                const char* rstTxt = "Turn All Features OFF";
                const ImVec2 rstSz = CalcFontSz(rstTxt, 13.5f * S, true);
                DrawUiText(cd, ImVec2(actRow.x + (halfW - rstSz.x) * 0.5f, actRow.y + (eh - rstSz.y) * 0.5f),
                           13.5f * S, ink, rstTxt, true);

                const ImVec2 ex0(actRow.x + halfW + colGap, actRow.y);
                ImGui::SetCursorScreenPos(ex0);
                ImGui::InvisibleButton("##st_exit_btn", ImVec2(halfW, eh));
                if (IsScrollSafeTap()) {
                    g_eng.exit_requested.store(true);
                    g_eng.running.store(false);
                }
                DrawStudioRect(cd, ex0, ImVec2(ex0.x + halfW, ex0.y + eh), 12.0f * S,
                               WithAlphaU32(IM_COL32(214, 46, 62, 255), op), 0, 0.0f, dark, op, false);
                const char* etxt = "Exit Overlay Cleanly";
                const ImVec2 esz = CalcFontSz(etxt, 13.5f * S, true);
                DrawUiText(cd, ImVec2(ex0.x + (halfW - esz.x) * 0.5f, ex0.y + (eh - esz.y) * 0.5f),
                           13.5f * S, IM_COL32(255, 255, 255, 255), etxt, true);
                ImGui::SetCursorScreenPos(ImVec2(actRow.x, actRow.y + eh + 16.0f * S));
            }
        }
        ImGui::EndChild();

        // Bottom-Right Resize Grip
        const ImVec2 gripPos(end.x - 24.0f * S, end.y - 24.0f * S);
        ImGui::SetCursorScreenPos(gripPos);
        ImGui::InvisibleButton("##luveun_resize_grip", ImVec2(24.0f * S, 24.0f * S));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 2.0f * S)) {
            s_winSize.x += ImGui::GetIO().MouseDelta.x;
            s_winSize.y += ImGui::GetIO().MouseDelta.y;
        }
        d->AddLine(ImVec2(end.x - 14.0f * S, end.y - 6.0f * S), ImVec2(end.x - 6.0f * S, end.y - 14.0f * S), muted, 1.5f * S);
        d->AddLine(ImVec2(end.x - 9.0f * S,  end.y - 6.0f * S), ImVec2(end.x - 6.0f * S, end.y - 9.0f * S),  muted, 1.5f * S);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void RenderStudioUi(const WorldSnapshot& ws, float sw, float sh) {
    OverlayConfig cfg;
    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        cfg = g_eng.cfg;
    }

    const float S = std::clamp(std::min(sw, sh) / 700.0f, 0.72f, 1.42f);

    RenderOriginalRadar2D(ws, cfg, sw, sh);
    RenderStudioControlCenter(ws, cfg, sw, sh, S);
    DrawStudioDynamicIsland(cfg, sw, sh, S);

    if (cfg.show_touch_dot) {
        std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
        if (g_eng.touch_active) {
            ImGui::GetForegroundDrawList()->AddCircleFilled(
                ImVec2(g_eng.last_touch_x, g_eng.last_touch_y), 14.0f,
                IM_COL32(220, 120, 255, 220), 16);
        }
    }

    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        g_eng.cfg = cfg;
    }
}

// =========================================================================
// EGL + GLES3 Render Thread
// =========================================================================
static void RenderThreadMain() {
    prctl(PR_SET_NAME, "RenderThread", 0, 0, 0);
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr)) {
        g_eng.running.store(false);
        return;
    }

    const EGLint cfg_attribs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLConfig egl_cfg = nullptr;
    EGLint num_cfg = 0;
    if (!eglChooseConfig(dpy, cfg_attribs, &egl_cfg, 1, &num_cfg) || num_cfg < 1) {
        eglTerminate(dpy);
        g_eng.running.store(false);
        return;
    }

    const EGLint ctx_attribs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, egl_cfg, EGL_NO_CONTEXT, ctx_attribs);
    if (ctx == EGL_NO_CONTEXT) {
        eglTerminate(dpy);
        g_eng.running.store(false);
        return;
    }

    EGLSurface egl_surf = EGL_NO_SURFACE;
    auto bind_window = [&](ANativeWindow* win) -> bool {
        if (egl_surf != EGL_NO_SURFACE) {
            eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroySurface(dpy, egl_surf);
            egl_surf = EGL_NO_SURFACE;
        }
        if (!win) return false;
        egl_surf = eglCreateWindowSurface(dpy, egl_cfg, win, nullptr);
        if (egl_surf == EGL_NO_SURFACE) return false;
        if (!eglMakeCurrent(dpy, egl_surf, egl_surf, ctx)) return false;
        eglSwapInterval(dpy, 1);
        return true;
    };

    {
        std::lock_guard<std::mutex> lk(g_eng.win_mtx);
        if (!bind_window(g_eng.active_win)) {
            eglDestroyContext(dpy, ctx);
            eglTerminate(dpy);
            g_eng.running.store(false);
            return;
        }
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.MouseDragThreshold = 4.0f;

    ImFontConfig fcfg;
    fcfg.FontDataOwnedByAtlas = false;
    fcfg.OversampleH = 2;
    fcfg.OversampleV = 1;
    g_eng.body_font  = io.Fonts->AddFontFromMemoryTTF(
        const_cast<unsigned char*>(StudioUI::RegularFontData),
        StudioUI::RegularFontDataSize, 24.0f, &fcfg);
    g_eng.title_font = io.Fonts->AddFontFromMemoryTTF(
        const_cast<unsigned char*>(StudioUI::HeadingFontData),
        StudioUI::HeadingFontDataSize, 26.0f, &fcfg);
    if (!g_eng.body_font) g_eng.body_font = io.Fonts->AddFontDefault();
    if (!g_eng.title_font) g_eng.title_font = g_eng.body_font;
    io.FontDefault = g_eng.body_font;

    ImGui::GetStyle().ScrollbarSize = 12.0f;
    ImGui::GetStyle().ScrollbarRounding = 6.0f;
    ImGui_ImplOpenGL3_Init("#version 300 es");

    auto prev_tp = std::chrono::steady_clock::now();

    while (g_eng.running.load(std::memory_order_relaxed)) {
        {
            std::lock_guard<std::mutex> lk(g_eng.win_mtx);
            if (g_eng.has_pending_win) {
                ANativeWindow* old_w = g_eng.active_win;
                g_eng.active_win = g_eng.pending_win;
                g_eng.pending_win = nullptr;
                g_eng.has_pending_win = false;
                bind_window(g_eng.active_win);
                if (old_w) ANativeWindow_release(old_w);
            }
        }

        const auto now_tp = std::chrono::steady_clock::now();
        const float dt = std::chrono::duration<float>(now_tp - prev_tp).count();
        prev_tp = now_tp;
        io.DeltaTime = std::clamp(dt, 1.0f / 240.0f, 0.1f);

        const int w = g_eng.screen_w.load(std::memory_order_relaxed);
        const int h = g_eng.screen_h.load(std::memory_order_relaxed);
        io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));

        {
            std::vector<TouchEvent> events;
            {
                std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
                events.swap(g_eng.touch_queue);
            }
            for (const auto& ev : events) {
                io.AddMousePosEvent(ev.x, ev.y);
                io.AddMouseButtonEvent(0, ev.down);
            }
        }

        WorldSnapshot ws;
        {
            std::lock_guard<std::mutex> lk(g_eng.snap_mtx);
            ws = g_eng.snap;
        }
        OverlayConfig cfg;
        {
            std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
            cfg = g_eng.cfg;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();

        RenderOriginalEsp(ws, cfg, static_cast<float>(w), static_cast<float>(h));
        RenderStudioUi(ws, static_cast<float>(w), static_cast<float>(h));

        ImGui::Render();
        glViewport(0, 0, w, h);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        if (g_eng.shot_requested.exchange(false, std::memory_order_acq_rel)) {
            const bool include_ov = !cfg.streamproof;
            std::vector<uint8_t> flipped;
            if (include_ov && w > 0 && h > 0 && w <= 4096 && h <= 4096) {
                const size_t row_bytes = static_cast<size_t>(w) * 4u;
                std::vector<uint8_t> raw(row_bytes * static_cast<size_t>(h));
                glFinish();
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
                flipped.resize(raw.size());
                for (int row = 0; row < h; ++row) {
                    std::memcpy(flipped.data() + static_cast<size_t>(row) * row_bytes,
                                raw.data() + static_cast<size_t>(h - 1 - row) * row_bytes,
                                row_bytes);
                }
            }
            std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
            g_eng.shot_w = w;
            g_eng.shot_h = h;
            g_eng.shot_include_overlay = include_ov;
            g_eng.shot_rgba.swap(flipped);
            g_eng.shot_ready = true;
        }

        eglSwapBuffers(dpy, egl_surf);
    }

    const pid_t rec = g_eng.record_pid.exchange(-1);
    if (rec > 0) {
        kill(rec, SIGINT);
        int st = 0;
        waitpid(rec, &st, 0);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    g_eng.body_font = nullptr;
    g_eng.title_font = nullptr;

    if (egl_surf != EGL_NO_SURFACE) {
        eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(dpy, egl_surf);
    }
    eglDestroyContext(dpy, ctx);
    eglTerminate(dpy);

    std::lock_guard<std::mutex> lk(g_eng.win_mtx);
    if (g_eng.active_win) { ANativeWindow_release(g_eng.active_win); g_eng.active_win = nullptr; }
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

    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        LoadConfigFromFile(g_eng.cfg);
    }
    LoadCustomSkillMap(false);

    ANativeWindow* win = ANativeWindow_fromSurface(env, jsurface);
    if (!win) return -1;

    g_eng.screen_w.store(w);
    g_eng.screen_h.store(h);
    g_eng.display_rot.store(rot);
    {
        std::lock_guard<std::mutex> lk(g_eng.win_mtx);
        g_eng.active_win = win;
        g_eng.pending_win = nullptr;
        g_eng.has_pending_win = false;
    }

    g_eng.exit_requested.store(false);
    g_eng.running.store(true);
    g_eng.touch_thread = std::thread(TouchThreadMain);
    g_eng.reader_thread = std::thread(ReaderThreadMain);
    g_eng.render_thread = std::thread(RenderThreadMain);
    return 0;
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeSwapSurface(
    JNIEnv* env, jclass, jobject jsurface, jint w, jint h, jint rot) {
    ANativeWindow* win = ANativeWindow_fromSurface(env, jsurface);
    if (!win) return;
    g_eng.screen_w.store(w);
    g_eng.screen_h.store(h);
    g_eng.display_rot.store(rot);
    std::lock_guard<std::mutex> lk(g_eng.win_mtx);
    if (g_eng.pending_win) ANativeWindow_release(g_eng.pending_win);
    g_eng.pending_win = win;
    g_eng.has_pending_win = true;
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeStop(JNIEnv*, jclass) {
    g_eng.running.store(false);
    if (g_eng.render_thread.joinable()) g_eng.render_thread.join();
    if (g_eng.reader_thread.joinable()) g_eng.reader_thread.join();
    if (g_eng.touch_thread.joinable()) g_eng.touch_thread.join();
    if (g_eng.stretch_applied.exchange(false)) {
        std::system("wm size reset >/dev/null 2>&1");
    }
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
    int w = 0, h = 0;
    bool include_ov = true;
    {
        std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
        if (!g_eng.shot_ready) return nullptr;
        g_eng.shot_ready = false;
        w = g_eng.shot_w;
        h = g_eng.shot_h;
        include_ov = g_eng.shot_include_overlay;
        rgba.swap(g_eng.shot_rgba);
    }

    if (jmeta && env->GetArrayLength(jmeta) >= 3) {
        jint meta[3] = { w, h, include_ov ? 1 : 0 };
        env->SetIntArrayRegion(jmeta, 0, 3, meta);
    }

    const jsize len = static_cast<jsize>(rgba.size());
    jbyteArray out = env->NewByteArray(len);
    if (out && len > 0) {
        env->SetByteArrayRegion(out, 0, len, reinterpret_cast<const jbyte*>(rgba.data()));
    }
    return out;
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeNotifyToast(
    JNIEnv* env, jclass, jstring jmsg) {
    if (!jmsg) return;
    const char* cmsg = env->GetStringUTFChars(jmsg, nullptr);
    if (cmsg) {
        SetToast(cmsg, 3000);
        env->ReleaseStringUTFChars(jmsg, cmsg);
    }
}

} // extern "C"

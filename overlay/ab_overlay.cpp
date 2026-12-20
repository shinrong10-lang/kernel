// BYTE Engineering — Arena Breakout Global (UE4) Stage 1.5 Pure-External Visuals Overlay v1.5 (Dead-Guard Filter, PMC/Scav Roles, True Ground Loot, Runtime INI)
// 100% STRICTLY READ-ONLY (Zero memory writes, zero .text patches, zero touch injection!)
// Shares ByteOverlayHost.java + StudioFonts + LUV / EUN StudioUI (EGL + GLES3 + Dear ImGui)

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
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <functional>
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
#include "ab_offsets.hpp"

namespace {

static constexpr float kPi = 3.14159265358979323846f;
static constexpr float kDeg2Rad = kPi / 180.0f;
static constexpr int kConfigVersion = 105;
static constexpr const char* kRuntimeOffsetsIni = "/data/local/tmp/ab_offsets.ini";
static constexpr const char* kDebugDumpPath = "/data/local/tmp/ab_live_debug.txt";
static constexpr const char* kConfigPath = "/data/local/tmp/.ab_sys_cfg.dat";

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

enum ActorKind : uint8_t {
    ACTOR_CHARACTER = 0, // Alive PMC / Boss / Scav / AI PMC
    ACTOR_CONTAINER = 1, // Loot Crate / Safe / Corpse / DeathBox
    ACTOR_LOOT_ITEM = 2, // True Loose Ground Gear / Weapon / Item
    ACTOR_THROWABLE = 3  // Grenade / Smoke / Flash Projectile
};

enum ActorRole : uint8_t {
    ROLE_PMC    = 0, // Real Player PMC (Crimson/Red)
    ROLE_BOSS   = 1, // Boss / SafeKeeper (Gold)
    ROLE_AI_PMC = 2, // AI PMC Bot (Orange)
    ROLE_SCAV   = 3  // Scav / Guard (Cyan)
};

// Runtime offset table initialized from ab_offsets.hpp and optionally overridden by /data/local/tmp/ab_offsets.ini
struct RuntimeOffsets {
    uint64_t rva_fname_cur_block   = ab::kRvaFNamePoolCurBlock;
    uint64_t rva_fname_blocks      = ab::kRvaFNamePoolBlocks;
    uint64_t rva_guobject_objs     = ab::kRvaGUObjectArrayObjs;
    uint64_t rva_gworld            = ab::kRvaGWorld;
    uint32_t fname_header_bytes    = ab::kFNameHeaderBytes;
    uint32_t fname_len_shift       = ab::kFNameLenShift;
    uint32_t fname_stride          = ab::kFNameStride;
    uint8_t  fname_xor_key         = ab::kFNameXorKey;
    uint64_t world_persistent_lvl  = ab::kWorldPersistentLevel;
    uint64_t world_game_state      = ab::kWorldGameState;
    uint64_t world_owning_gi       = ab::kWorldOwningGameInst;
    uint64_t level_actors          = ab::kLevelActorsArray;
    uint64_t gi_local_players      = ab::kGameInstLocalPlayers;
    uint64_t lp_player_controller  = ab::kLocalPlayerController;
    uint64_t pc_ack_pawn           = ab::kControllerAckPawn;
    uint64_t pc_cam_mgr            = ab::kControllerCamManager;
    uint64_t cam_pov_primary       = ab::kCamMgrPovPrimary;
    uint64_t cam_pov_fallback      = ab::kCamMgrPovFallback;
    uint64_t actor_owner           = ab::kActorOwner;
    uint64_t actor_root_comp       = ab::kActorRootComponent;
    uint64_t scene_attach_parent   = ab::kSceneAttachParent;
    uint64_t scene_rel_loc         = ab::kSceneRelLocation;
    uint64_t char_mesh             = ab::kCharacterMesh;
    uint64_t gs_player_array       = ab::kGameStatePlayerArray;
    uint64_t ps_bot_flags          = ab::kPlayerStateBotFlags;
    uint8_t  ps_bot_mask           = ab::kPlayerStateBotMask;
    uint64_t ps_pawn_private       = ab::kPlayerStatePawn;
    uint64_t ps_player_name        = ab::kPlayerStateName;
    uint64_t sgps_character        = ab::kSGPSCharacter;
    uint64_t sgps_team_index       = ab::kSGPSTeamIndex;
    uint64_t sgps_zone_name        = ab::kSGPSZonePlayerName;
    uint64_t sgps_death_type       = ab::kSGPSDeathType;
    uint64_t sgai_team_index       = ab::kSGAITeamIndex;
    uint64_t sgai_active           = ab::kSGAIActive;
    uint64_t sgai_safe_keeper      = ab::kSGAISafeKeeper;
    uint64_t sgai_name             = ab::kSGAIName;
    uint64_t corpse_ready_loot     = ab::kCorpseReadyForLoot;
    uint64_t sgchar_corpse_comp    = ab::kSGCharCorpseComp;
    uint64_t sgchar_is_dead        = ab::kSGCharIsDead;
    uint8_t  sgchar_is_dead_mask   = ab::kSGCharIsDeadMask;
    bool     loaded_ini            = false;
};

static RuntimeOffsets LoadRuntimeOffsets() {
    RuntimeOffsets o{};
    std::ifstream ifs(kRuntimeOffsetsIni);
    if (!ifs.is_open()) return o;
    std::string line;
    int applied = 0;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();
        const uint64_t uv = std::strtoull(v.c_str(), nullptr, 0);
        if (k == "kRvaFNamePoolCurBlock" && uv) { o.rva_fname_cur_block = uv; applied++; }
        else if (k == "kRvaFNamePoolBlocks" && uv) { o.rva_fname_blocks = uv; applied++; }
        else if (k == "kRvaGUObjectArrayObjs" && uv) { o.rva_guobject_objs = uv; applied++; }
        else if (k == "kRvaGWorld" && uv) { o.rva_gworld = uv; applied++; }
        else if (k == "kFNameHeaderBytes" && uv) { o.fname_header_bytes = static_cast<uint32_t>(uv); }
        else if (k == "kFNameLenShift" && uv) { o.fname_len_shift = static_cast<uint32_t>(uv); }
        else if (k == "kFNameStride" && uv) { o.fname_stride = static_cast<uint32_t>(uv); }
        else if (k == "kFNameXorKey") { o.fname_xor_key = static_cast<uint8_t>(uv); }
        else if (k == "kWorldPersistentLevel" && uv) { o.world_persistent_lvl = uv; }
        else if (k == "kWorldGameState" && uv) { o.world_game_state = uv; }
        else if (k == "kWorldOwningGameInst" && uv) { o.world_owning_gi = uv; }
        else if (k == "kLevelActorsArray" && uv) { o.level_actors = uv; }
        else if (k == "kGameInstLocalPlayers" && uv) { o.gi_local_players = uv; }
        else if (k == "kLocalPlayerController" && uv) { o.lp_player_controller = uv; }
        else if (k == "kControllerAckPawn" && uv) { o.pc_ack_pawn = uv; }
        else if (k == "kControllerCamManager" && uv) { o.pc_cam_mgr = uv; }
        else if (k == "kCamMgrPovPrimary" && uv) { o.cam_pov_primary = uv; }
        else if (k == "kCamMgrPovFallback" && uv) { o.cam_pov_fallback = uv; }
        else if (k == "kActorOwner" && uv) { o.actor_owner = uv; }
        else if (k == "kActorRootComponent" && uv) { o.actor_root_comp = uv; }
        else if (k == "kSceneAttachParent" && uv) { o.scene_attach_parent = uv; }
        else if (k == "kSceneRelLocation" && uv) { o.scene_rel_loc = uv; }
        else if (k == "kCharacterMesh" && uv) { o.char_mesh = uv; }
        else if (k == "kGameStatePlayerArray" && uv) { o.gs_player_array = uv; }
        else if (k == "kPlayerStateBotFlags" && uv) { o.ps_bot_flags = uv; }
        else if (k == "kPlayerStateBotMask" && uv) { o.ps_bot_mask = static_cast<uint8_t>(uv); }
        else if (k == "kPlayerStatePawn" && uv) { o.ps_pawn_private = uv; }
        else if (k == "kPlayerStateName" && uv) { o.ps_player_name = uv; }
        else if (k == "kSGPSCharacter" && uv) { o.sgps_character = uv; }
        else if (k == "kSGPSTeamIndex" && uv) { o.sgps_team_index = uv; }
        else if (k == "kSGPSZonePlayerName" && uv) { o.sgps_zone_name = uv; }
        else if (k == "kSGPSDeathType" && uv) { o.sgps_death_type = uv; }
        else if (k == "kSGAITeamIndex" && uv) { o.sgai_team_index = uv; }
        else if (k == "kSGAIActive" && uv) { o.sgai_active = uv; }
        else if (k == "kSGAISafeKeeper" && uv) { o.sgai_safe_keeper = uv; }
        else if (k == "kSGAIName" && uv) { o.sgai_name = uv; }
        else if (k == "kCorpseReadyForLoot" && uv) { o.corpse_ready_loot = uv; }
        else if (k == "kSGCharCorpseComp" && uv) { o.sgchar_corpse_comp = uv; }
        else if (k == "kSGCharIsDead" && uv) { o.sgchar_is_dead = uv; }
        else if (k == "kSGCharIsDeadMask" && uv) { o.sgchar_is_dead_mask = static_cast<uint8_t>(uv); }
    }
    o.loaded_ini = (applied >= 3);
    return o;
}

// Clean All-OFF defaults (menu closed on boot until user taps the Dynamic Island pill)
struct OverlayConfig {
    bool menu_open = false;
    int active_page = 0; // 0=Home, 1=Players, 2=Loot, 3=Radar, 4=Settings
    int theme_id = THEME_FRIEREN_DAWN;
    float ui_alpha = 0.96f;
    bool show_touch_dot = false;
    bool streamproof = false;
    int touch_rot_override = -1; // -1=Auto, 0..3

    // Players / Characters ESP (100% Read-Only)
    bool esp_enabled = false;
    bool esp_box = true;
    bool esp_filled_box = false;
    bool esp_line = false;
    int esp_line_target = 0; // 0=Top, 1=Center, 2=Bottom
    bool esp_name = true;
    bool esp_show_ai_names = false; // OFF by default: guards show clean 'SCAV' instead of random AIName!
    bool esp_hide_ai = false;       // Hide Scavs/Guards, show Real PMCs + Bosses only
    bool esp_distance = true;
    bool esp_count = true;
    bool esp_alert = true;
    bool esp_threat_warn = false;
    float threat_dist_m = 30.0f;
    float player_max_dist = 280.0f;
    bool crosshair_fov = false;
    int crosshair_type = 0; // 0=Circle, 1=Plus, 2=Ekis
    float fov_radius = 150.0f;

    // Loot / Container / Throwable ESP (100% Read-Only)
    bool loot_containers = false;
    bool loot_corpses = true;       // Show lootable dead bodies as gold 'Corpse' tag (never red hostile!)
    bool loot_items = false;
    bool loot_throwables = true;
    float loot_max_dist = 80.0f;

    // Draggable 2D Circular Mini-Radar
    bool radar_enabled = false;
    bool radar_rotate = true;
    bool radar_show_loot = false;
    float radar_range = 140.0f;
    float radar_size = 185.0f;

    // System Stretch Screen (wm size — zero game writes, auto-resets)
    bool stretch_enabled = false;
    int stretch_preset = 0; // 0=16:10, 1=4:3, 2=iPad
};

struct ActorSnap {
    uint64_t actor = 0;
    ActorKind kind = ACTOR_CHARACTER;
    ActorRole role = ROLE_SCAV;
    std::string label;
    byte_mem::Vec3 pos{}; // UE4 world cm (X, Y, Z)
    float dist_m = 0.0f;
};

struct Ue4Camera {
    bool valid = false;
    byte_mem::Vec3 loc{}; // cm
    float pitch = 0.0f;
    float yaw = 0.0f;
    float roll = 0.0f;
    float fov = 75.0f;
    byte_mem::Vec3 fwd{ 1.0f, 0.0f, 0.0f };
    byte_mem::Vec3 right{ 0.0f, 1.0f, 0.0f };
    byte_mem::Vec3 up{ 0.0f, 0.0f, 1.0f };
};

struct WorldSnapshot {
    int32_t pid = -1;
    uint64_t ue4_base = 0;
    uint64_t gworld = 0;
    uint64_t local_pawn = 0;
    uint32_t root_loc_off = static_cast<uint32_t>(ab::kSceneRelLocation);
    std::string map_name = "WAIT";
    std::string gw_diag = "WAIT";
    Ue4Camera cam{};
    bool has_local_pos = false;
    byte_mem::Vec3 local_pos{};
    int total_actors = 0;
    int count_chars = 0;
    int count_pmcs = 0;
    int count_dead_filtered = 0;
    int count_containers = 0;
    int count_items = 0;
    int count_throwables = 0;
    std::vector<ActorSnap> entities;
};

struct TouchEvent {
    float x = 0.0f;
    float y = 0.0f;
    bool down = false;
};

struct TouchScrollState {
    bool active = false;
    bool dragging = false;
    bool suppress_clicks = false;
    bool slider_locked = false;
    ImVec2 start_pos{0, 0};
    ImVec2 last_pos{0, 0};
    float velocity = 0.0f;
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

    std::mutex toast_mtx;
    std::string toast_msg;
    std::chrono::steady_clock::time_point toast_until{};
    std::atomic<pid_t> record_pid{-1};
    std::string record_path;

    // GPU Composite Screenshot handshake (matches ByteOverlayHost.java 1:1)
    std::atomic<bool> shot_requested{false};
    std::mutex shot_mtx;
    bool shot_ready = false;
    int shot_w = 0;
    int shot_h = 0;
    bool shot_include_overlay = true;
    std::vector<uint8_t> shot_rgba;

    // Stretch screen tracker
    std::atomic<bool> dump_debug_req{false};
    std::atomic<bool> stretch_applied{false};
    int applied_stretch_preset = -1;
    int phys_disp_w = 0;
    int phys_disp_h = 0;

    ImFont* body_font = nullptr;
    ImFont* title_font = nullptr;
    TouchScrollState scroll{};

    std::thread render_thread;
    std::thread reader_thread;
    std::thread touch_thread;
};

static EngineState g_eng;

static void SetToast(const std::string& msg, int duration_ms = 2400) {
    std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
    g_eng.toast_msg = msg;
    g_eng.toast_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(duration_ms);
}

static inline bool TestBit(const uint8_t* bits, int bit) {
    return (bits[bit / 8] & (1u << (bit % 8))) != 0;
}

static inline bool IsValidPtr(uint64_t raw) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL;
}

// =========================================================================
// Config Persistence
// =========================================================================
static void SaveConfigToFile(const OverlayConfig& c) {
    FILE* f = std::fopen(kConfigPath, "w");
    if (!f) { SetToast("Save failed"); return; }
    std::fprintf(f, "cfg_ver=%d\n", kConfigVersion);
    std::fprintf(f, "theme_id=%d\n", c.theme_id);
    std::fprintf(f, "ui_alpha=%.3f\n", c.ui_alpha);
    std::fprintf(f, "streamproof=%d\n", c.streamproof ? 1 : 0);
    std::fprintf(f, "touch_rot=%d\n", c.touch_rot_override);
    std::fprintf(f, "esp_enabled=%d\n", c.esp_enabled ? 1 : 0);
    std::fprintf(f, "esp_box=%d\n", c.esp_box ? 1 : 0);
    std::fprintf(f, "esp_filled_box=%d\n", c.esp_filled_box ? 1 : 0);
    std::fprintf(f, "esp_line=%d\n", c.esp_line ? 1 : 0);
    std::fprintf(f, "esp_line_target=%d\n", c.esp_line_target);
    std::fprintf(f, "esp_name=%d\n", c.esp_name ? 1 : 0);
    std::fprintf(f, "esp_show_ai_names=%d\n", c.esp_show_ai_names ? 1 : 0);
    std::fprintf(f, "esp_hide_ai=%d\n", c.esp_hide_ai ? 1 : 0);
    std::fprintf(f, "esp_distance=%d\n", c.esp_distance ? 1 : 0);
    std::fprintf(f, "esp_count=%d\n", c.esp_count ? 1 : 0);
    std::fprintf(f, "esp_alert=%d\n", c.esp_alert ? 1 : 0);
    std::fprintf(f, "esp_threat_warn=%d\n", c.esp_threat_warn ? 1 : 0);
    std::fprintf(f, "threat_dist_m=%.1f\n", c.threat_dist_m);
    std::fprintf(f, "player_max_dist=%.1f\n", c.player_max_dist);
    std::fprintf(f, "crosshair_fov=%d\n", c.crosshair_fov ? 1 : 0);
    std::fprintf(f, "crosshair_type=%d\n", c.crosshair_type);
    std::fprintf(f, "fov_radius=%.1f\n", c.fov_radius);
    std::fprintf(f, "loot_containers=%d\n", c.loot_containers ? 1 : 0);
    std::fprintf(f, "loot_corpses=%d\n", c.loot_corpses ? 1 : 0);
    std::fprintf(f, "loot_items=%d\n", c.loot_items ? 1 : 0);
    std::fprintf(f, "loot_throwables=%d\n", c.loot_throwables ? 1 : 0);
    std::fprintf(f, "loot_max_dist=%.1f\n", c.loot_max_dist);
    std::fprintf(f, "radar_enabled=%d\n", c.radar_enabled ? 1 : 0);
    std::fprintf(f, "radar_rotate=%d\n", c.radar_rotate ? 1 : 0);
    std::fprintf(f, "radar_show_loot=%d\n", c.radar_show_loot ? 1 : 0);
    std::fprintf(f, "radar_range=%.1f\n", c.radar_range);
    std::fprintf(f, "radar_size=%.1f\n", c.radar_size);
    std::fprintf(f, "stretch_preset=%d\n", c.stretch_preset);
    std::fclose(f);
    SetToast("AB Config saved!");
}

static void LoadConfigFromFile(OverlayConfig& c) {
    std::ifstream ifs(kConfigPath);
    if (!ifs.is_open()) return;
    std::vector<std::pair<std::string, std::string>> kvs;
    std::string line;
    int ver = 0;
    while (std::getline(ifs, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        if (k == "cfg_ver") ver = std::atoi(v.c_str());
        kvs.emplace_back(std::move(k), std::move(v));
    }
    if (ver != kConfigVersion) return;
    for (const auto& kv : kvs) {
        const std::string& k = kv.first;
        const int iv = std::atoi(kv.second.c_str());
        const float fv = static_cast<float>(std::atof(kv.second.c_str()));
        if (k == "theme_id") c.theme_id = std::clamp(iv, 0, THEME_COUNT - 1);
        else if (k == "ui_alpha") c.ui_alpha = std::clamp(fv, 0.55f, 1.0f);
        else if (k == "streamproof") c.streamproof = (iv != 0);
        else if (k == "touch_rot") c.touch_rot_override = std::clamp(iv, -1, 3);
        else if (k == "esp_enabled") c.esp_enabled = (iv != 0);
        else if (k == "esp_box") c.esp_box = (iv != 0);
        else if (k == "esp_filled_box") c.esp_filled_box = (iv != 0);
        else if (k == "esp_line") c.esp_line = (iv != 0);
        else if (k == "esp_line_target") c.esp_line_target = std::clamp(iv, 0, 2);
        else if (k == "esp_name") c.esp_name = (iv != 0);
        else if (k == "esp_show_ai_names") c.esp_show_ai_names = (iv != 0);
        else if (k == "esp_hide_ai") c.esp_hide_ai = (iv != 0);
        else if (k == "esp_distance") c.esp_distance = (iv != 0);
        else if (k == "esp_count") c.esp_count = (iv != 0);
        else if (k == "esp_alert") c.esp_alert = (iv != 0);
        else if (k == "esp_threat_warn") c.esp_threat_warn = (iv != 0);
        else if (k == "threat_dist_m") c.threat_dist_m = std::clamp(fv, 10.0f, 80.0f);
        else if (k == "player_max_dist") c.player_max_dist = std::clamp(fv, 40.0f, 450.0f);
        else if (k == "crosshair_fov") c.crosshair_fov = (iv != 0);
        else if (k == "crosshair_type") c.crosshair_type = std::clamp(iv, 0, 2);
        else if (k == "fov_radius") c.fov_radius = std::clamp(fv, 40.0f, 400.0f);
        else if (k == "loot_containers") c.loot_containers = (iv != 0);
        else if (k == "loot_corpses") c.loot_corpses = (iv != 0);
        else if (k == "loot_items") c.loot_items = (iv != 0);
        else if (k == "loot_throwables") c.loot_throwables = (iv != 0);
        else if (k == "loot_max_dist") c.loot_max_dist = std::clamp(fv, 15.0f, 200.0f);
        else if (k == "radar_enabled") c.radar_enabled = (iv != 0);
        else if (k == "radar_rotate") c.radar_rotate = (iv != 0);
        else if (k == "radar_show_loot") c.radar_show_loot = (iv != 0);
        else if (k == "radar_range") c.radar_range = std::clamp(fv, 40.0f, 350.0f);
        else if (k == "radar_size") c.radar_size = std::clamp(fv, 130.0f, 300.0f);
        else if (k == "stretch_preset") c.stretch_preset = std::clamp(iv, 0, 2);
    }
    c.stretch_enabled = false;
    c.menu_open = false;
}

static void TriggerRootScreenshot() {
    g_eng.shot_requested.store(true, std::memory_order_release);
    SetToast("Capturing composite PNG...", 1600);
}

static void QueryPhysicalWmSize(int& out_w, int& out_h) {
    if (g_eng.phys_disp_w > 200 && g_eng.phys_disp_h > 200) {
        out_w = g_eng.phys_disp_w; out_h = g_eng.phys_disp_h; return;
    }
    FILE* fp = popen("wm size 2>/dev/null", "r");
    if (fp) {
        char buf[256];
        while (std::fgets(buf, sizeof(buf), fp)) {
            if (std::strstr(buf, "Physical size:")) {
                int pw = 0, ph = 0;
                if (std::sscanf(std::strchr(buf, ':') + 1, " %dx%d", &pw, &ph) == 2 && pw > 200 && ph > 200) {
                    g_eng.phys_disp_w = pw; g_eng.phys_disp_h = ph; break;
                }
            }
        }
        pclose(fp);
    }
    if (g_eng.phys_disp_w <= 200 || g_eng.phys_disp_h <= 200) {
        const int cw = g_eng.screen_w.load(), ch = g_eng.screen_h.load();
        g_eng.phys_disp_w = std::min(cw, ch);
        g_eng.phys_disp_h = std::max(cw, ch);
    }
    out_w = g_eng.phys_disp_w; out_h = g_eng.phys_disp_h;
}

static void ApplyStretchScreenState(bool enable, int preset) {
    if (!enable) {
        if (g_eng.stretch_applied.exchange(false)) {
            g_eng.applied_stretch_preset = -1;
            std::thread([]() { std::system("wm size reset >/dev/null 2>&1"); }).detach();
            SetToast("Display reset to native");
        }
        return;
    }
    if (g_eng.stretch_applied.load() && g_eng.applied_stretch_preset == preset) return;
    int pw = 1220, ph = 2712;
    QueryPhysicalWmSize(pw, ph);
    const int short_e = std::min(pw, ph);
    const int long_e = std::max(pw, ph);
    float ratio = (preset == 1) ? 1.45f : ((preset == 2) ? 1.333f : 1.60f);
    int new_long = std::clamp(static_cast<int>(std::lround(static_cast<float>(short_e) * ratio)),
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
    std::snprintf(path, sizeof(path), "/sdcard/Movies/AB_REC_%lld.mp4", static_cast<long long>(now));
    std::system("mkdir -p /sdcard/Movies");
    pid_t pid = fork();
    if (pid == 0) {
        execl("/system/bin/screenrecord", "screenrecord", "--time-limit", "180", path, nullptr);
        _exit(127);
    } else if (pid > 0) {
        g_eng.record_path = path;
        g_eng.record_pid.store(pid);
        SetToast("Recording started...");
    } else {
        SetToast("Record start failed");
    }
}

// =========================================================================
// Read-Only Touchscreen Reader (UI & Radar only — zero injection)
// =========================================================================
static int OpenTouchscreenDevice(int& out_min_x, int& out_max_x,
                                 int& out_min_y, int& out_max_y,
                                 std::string& out_name) {
    DIR* dir = opendir("/dev/input");
    if (!dir) return -1;
    int best_fd = -1, best_area = 0;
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
            TestBit(abs_bits, ABS_MT_POSITION_X) && TestBit(abs_bits, ABS_MT_POSITION_Y)) {
            struct input_absinfo ax{}, ay{};
            if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) == 0 &&
                ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) == 0 &&
                ax.maximum > 100 && ay.maximum > 100) {
                const int area = (ax.maximum - ax.minimum) + (ay.maximum - ay.minimum);
                if (area > best_area) {
                    if (best_fd >= 0) close(best_fd);
                    best_fd = fd; best_area = area;
                    out_min_x = ax.minimum; out_max_x = ax.maximum;
                    out_min_y = ay.minimum; out_max_y = ay.maximum;
                    char nm[128] = "touchscreen";
                    ioctl(fd, EVIOCGNAME(sizeof(nm) - 1), nm);
                    out_name = std::string(ent->d_name) + " (" + nm + ")";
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
    { std::lock_guard<std::mutex> lk(g_eng.touch_mtx); g_eng.touch_dev_name = dev_name; }
    if (fd < 0) return;

    int cur_slot = 0, raw_x = 0, raw_y = 0;
    bool slot0_down = false, dirty = false;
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
                if (e.code == ABS_MT_SLOT) cur_slot = e.value;
                else if (cur_slot == 0) {
                    if (e.code == ABS_MT_TRACKING_ID) { slot0_down = (e.value >= 0); dirty = true; }
                    else if (e.code == ABS_MT_POSITION_X) { raw_x = e.value; dirty = true; }
                    else if (e.code == ABS_MT_POSITION_Y) { raw_y = e.value; dirty = true; }
                }
            } else if (e.type == EV_KEY && e.code == BTN_TOUCH) {
                slot0_down = (e.value != 0); dirty = true;
            } else if (e.type == EV_SYN && e.code == SYN_REPORT && dirty) {
                dirty = false;
                const float nx = std::clamp(static_cast<float>(raw_x - min_x) / static_cast<float>(std::max(1, max_x - min_x)), 0.0f, 1.0f);
                const float ny = std::clamp(static_cast<float>(raw_y - min_y) / static_cast<float>(std::max(1, max_y - min_y)), 0.0f, 1.0f);
                const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
                const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
                int rot = g_eng.display_rot.load(std::memory_order_relaxed);
                {
                    std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
                    if (g_eng.cfg.touch_rot_override >= 0 && g_eng.cfg.touch_rot_override <= 3) rot = g_eng.cfg.touch_rot_override;
                }
                float sx = nx * sw, sy = ny * sh;
                if (rot == 1) { sx = ny * sw; sy = (1.0f - nx) * sh; }
                else if (rot == 2) { sx = (1.0f - nx) * sw; sy = (1.0f - ny) * sh; }
                else if (rot == 3) { sx = (1.0f - ny) * sw; sy = nx * sh; }

                std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
                if (g_eng.touch_queue.size() < 64) g_eng.touch_queue.push_back(TouchEvent{ sx, sy, slot0_down });
                g_eng.touch_active = slot0_down;
                g_eng.last_touch_x = sx;
                g_eng.last_touch_y = sy;
            }
        }
    }
    close(fd);
}

// =========================================================================
// UE4 Engine Helpers (Decoy-Safe libUE4.so + Plaintext FNamePool + W2S)
// =========================================================================
static bool ResolveRealLibUE4Base(int32_t pid, uint64_t& out_base) {
    out_base = 0;
    char pbuf[64];
    std::snprintf(pbuf, sizeof(pbuf), "/proc/%d/maps", pid);
    std::ifstream f(pbuf);
    if (!f.is_open()) return false;

    struct Seg { uint64_t s, e, off; bool exec; };
    std::vector<Seg> segs;
    std::string line;
    while (std::getline(f, line)) {
        if (line.find(ab::kTargetModule) == std::string::npos) continue;
        std::istringstream iss(line);
        std::string rng, perms, off_s;
        if (!(iss >> rng >> perms >> off_s)) continue;
        const size_t dash = rng.find('-');
        if (dash == std::string::npos) continue;
        Seg sg{};
        sg.s = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
        sg.e = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
        sg.off = std::strtoull(off_s.c_str(), nullptr, 16);
        sg.exec = (perms.size() >= 3 && perms[2] == 'x');
        segs.push_back(sg);
    }
    if (segs.empty()) return false;

    std::vector<std::vector<size_t>> clusters;
    for (size_t i = 0; i < segs.size(); ++i) {
        bool start_new = clusters.empty();
        if (!start_new) {
            const auto& prev = segs[clusters.back().back()];
            const uint64_t gap = (segs[i].s >= prev.e) ? (segs[i].s - prev.e) : UINT64_MAX;
            if (gap > (64ULL << 20)) start_new = true;
            else if (segs[i].off == 0 && prev.off == 0 && !prev.exec && (prev.e - prev.s) >= (16ULL << 20)) start_new = true;
        }
        if (start_new) clusters.emplace_back();
        clusters.back().push_back(i);
    }

    uint64_t best_span = 0;
    for (const auto& cl : clusters) {
        bool has_exec = false;
        for (size_t idx : cl) if (segs[idx].exec) has_exec = true;
        if (!has_exec) continue;
        const uint64_t span = segs[cl.back()].e - segs[cl.front()].s;
        if (span > best_span) {
            best_span = span;
            out_base = segs[cl.front()].s;
        }
    }
    return out_base != 0;
}

class CachedFNamePool {
public:
    void Reset(uint64_t ue4_base, const RuntimeOffsets& ro) {
        blocks_va_ = ue4_base ? (ue4_base + ro.rva_fname_blocks) : 0ULL;
        hdr_bytes_ = ro.fname_header_bytes;
        len_shift_ = ro.fname_len_shift;
        stride_    = ro.fname_stride;
        xor_key_   = ro.fname_xor_key;
        blocks_.clear();
        names_.clear();
    }

    std::string Get(const byte_mem::Client& cli, uint32_t idx) {
        if (!blocks_va_) return "";
        if (idx == 0) return "None";
        auto it = names_.find(idx);
        if (it != names_.end()) return it->second;

        const uint32_t blk = idx >> 16;
        const uint32_t off = (idx & 0xFFFFU) * stride_;
        if (blk >= 4096U) return "";

        uint64_t bptr = 0;
        auto bit = blocks_.find(blk);
        if (bit != blocks_.end()) {
            bptr = bit->second;
        } else {
            if (!cli.Read<uint64_t>(blocks_va_ + static_cast<uint64_t>(blk) * 8ULL, bptr)) return "";
            bptr = byte_mem::Client::UntagUserPtr(bptr);
            if (!IsValidPtr(bptr)) return "";
            blocks_[blk] = bptr;
        }

        uint8_t buf[136] = {};
        if (!cli.ReadRaw(bptr + off, buf, sizeof(buf))) return "";
        uint16_t hdr = 0;
        std::memcpy(&hdr, buf, 2);
        const bool wide = (hdr & 1U) != 0U;
        const uint32_t len = static_cast<uint32_t>(hdr >> len_shift_);
        if (len == 0 || len > 120U) return "";

        std::string out;
        out.reserve(len);
        if (!wide) {
            for (uint32_t i = 0; i < len; ++i) {
                const char c = static_cast<char>(buf[hdr_bytes_ + i] ^ xor_key_);
                if (c < 32 || c >= 127) return "";
                out.push_back(c);
            }
        } else {
            for (uint32_t i = 0; i < len && (i * 2 + 1) < 120U; ++i) {
                uint16_t wc = 0;
                std::memcpy(&wc, buf + hdr_bytes_ + i * 2, 2);
                wc ^= xor_key_;
                if (wc >= 32 && wc < 127) out.push_back(static_cast<char>(wc));
            }
        }
        if (names_.size() < 65536U) names_[idx] = out;
        return out;
    }

private:
    uint64_t blocks_va_ = 0;
    uint32_t hdr_bytes_ = 2;
    uint32_t len_shift_ = 6;
    uint32_t stride_    = 2;
    uint8_t  xor_key_   = 0;
    std::unordered_map<uint32_t, uint64_t> blocks_;
    std::unordered_map<uint32_t, std::string> names_;
};

// =========================================================================
// Runtime UE4 FField + SuperStruct Reflection Helper (100% Read-Only!)
// Auto-resolves AActor::Owner, AActor::bHidden, USceneComponent::AttachParent,
// and SGCharacter death/corpse properties directly from live UClass metadata.
// =========================================================================
struct LiveReflectionCache {
    bool calibrated = false;
    uint32_t actor_owner_off = static_cast<uint32_t>(ab::kActorOwner);
    bool has_owner = false;
    uint32_t actor_hidden_off = 0;
    uint8_t  actor_hidden_mask = 0;
    uint32_t scene_attach_off = static_cast<uint32_t>(ab::kSceneAttachParent);
    bool has_attach = false;

    // Discovered SGCharacter death/corpse fields (supports multiple independent signals!)
    struct BoolField { uint32_t off = 0; uint8_t mask = 0xFFU; std::string name; };
    std::vector<BoolField> char_dead_bools;
    uint32_t char_corpse_comp_off = static_cast<uint32_t>(ab::kSGCharCorpseComp);
    uint32_t corpse_ready_off     = static_cast<uint32_t>(ab::kCorpseReadyForLoot);
    uint32_t char_death_comp_off  = 0;
    std::vector<BoolField> death_comp_bools;
    uint32_t char_endurance_comp_off = 0;
    uint32_t mesh_anim_inst_off      = 0;
};

static void ScanClassFFields(const byte_mem::Client& cli, CachedFNamePool& fn,
                             uint64_t leaf_cls, int max_depth,
                             const std::function<void(const std::string& cls_nm, const std::string& prop_nm,
                                                      const std::string& prop_tp, uint32_t off, uint8_t bmask)>& cb) {
    uint64_t cur_cls = byte_mem::Client::UntagUserPtr(leaf_cls);
    for (int depth = 0; depth < max_depth && IsValidPtr(cur_cls); ++depth) {
        uint32_t cfidx = 0;
        std::string cls_nm;
        if (cli.Read<uint32_t>(cur_cls + ab::kUObjectNamePrivate, cfidx)) cls_nm = fn.Get(cli, cfidx);
        if (cls_nm == "Object") break;

        uint64_t head = 0;
        if (cli.Read<uint64_t>(cur_cls + 0x50ULL, head) && IsValidPtr(head)) {
            uint64_t cur = byte_mem::Client::UntagUserPtr(head);
            for (int step = 0; step < 512 && IsValidPtr(cur); ++step) {
                uint8_t buf[0x80] = {};
                if (!cli.ReadRaw(cur, buf, sizeof(buf))) break;
                uint64_t fcls = 0, nxt = 0;
                uint32_t nf = 0, poff = 0;
                std::memcpy(&fcls, buf + 0x08, 8);
                std::memcpy(&nxt,  buf + 0x20, 8);
                std::memcpy(&nf,   buf + 0x28, 4);
                std::memcpy(&poff, buf + 0x4C, 4);
                const std::string pnm = fn.Get(cli, nf);
                std::string ptp;
                fcls = byte_mem::Client::UntagUserPtr(fcls);
                if (IsValidPtr(fcls)) {
                    uint32_t tf = 0;
                    if (cli.Read<uint32_t>(fcls, tf)) ptp = fn.Get(cli, tf);
                }
                const uint8_t bmask = (buf[0x7A] != 0U) ? buf[0x7A] : 0xFFU;
                if (!pnm.empty() && pnm != "None" && poff < 0x10000U) {
                    cb(cls_nm, pnm, ptp, poff, bmask);
                }
                cur = byte_mem::Client::UntagUserPtr(nxt);
            }
        }
        uint64_t sup = 0;
        if (!cli.Read<uint64_t>(cur_cls + 0x40ULL, sup)) break;
        cur_cls = byte_mem::Client::UntagUserPtr(sup);
    }
}

static void CalibrateLiveReflection(const byte_mem::Client& cli, CachedFNamePool& fn,
                                    uint64_t local_pawn, uint64_t local_root,
                                    const RuntimeOffsets& ro, LiveReflectionCache& rc) {
    if (rc.calibrated || !IsValidPtr(local_pawn)) return;
    uint64_t pawn_cls = 0;
    if (!cli.Read<uint64_t>(local_pawn + ab::kUObjectClassPrivate, pawn_cls) || !IsValidPtr(pawn_cls)) return;
    pawn_cls = byte_mem::Client::UntagUserPtr(pawn_cls);

    // 1. Walk LocalPawn -> SGCharacter -> Character -> Pawn -> Actor
    ScanClassFFields(cli, fn, pawn_cls, 12,
        [&](const std::string& cls_nm, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t bmask) {
            if (cls_nm == "Actor") {
                if (pnm == "Owner") { rc.actor_owner_off = off; rc.has_owner = true; }
                else if (pnm == "bHidden" && ptp == "BoolProperty") { rc.actor_hidden_off = off; rc.actor_hidden_mask = bmask; }
            }
            if (ptp == "BoolProperty") {
                if (pnm == "bIsDead" || pnm == "bDead" || pnm == "bIsDeath" ||
                    pnm == "bIsDying" || pnm == "IsDead" || pnm == "bDied") {
                    if (rc.char_dead_bools.size() < 4U) {
                        rc.char_dead_bools.push_back({ off, bmask, cls_nm + "::" + pnm });
                    }
                }
            } else if (ptp == "ObjectProperty") {
                if (rc.char_corpse_comp_off == 0 &&
                    (pnm.find("BeUsedCorpse") != std::string::npos || pnm.find("CorpseComp") != std::string::npos)) {
                    rc.char_corpse_comp_off = off;
                }
                if (rc.char_death_comp_off == 0 &&
                    (pnm.find("DeathComp") != std::string::npos || pnm.find("CharacterDeath") != std::string::npos)) {
                    rc.char_death_comp_off = off;
                }
                if (rc.char_endurance_comp_off == 0 && pnm.find("EnduranceComp") != std::string::npos) {
                    rc.char_endurance_comp_off = off;
                }
            }
        });

    // If DeathComponent was found on SGCharacter, also reflect its dead bools!
    if (rc.char_death_comp_off != 0) {
        uint64_t dcomp = 0;
        if (cli.Read<uint64_t>(local_pawn + rc.char_death_comp_off, dcomp) && IsValidPtr(dcomp)) {
            uint64_t dcls = 0;
            if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(dcomp) + ab::kUObjectClassPrivate, dcls) && IsValidPtr(dcls)) {
                ScanClassFFields(cli, fn, dcls, 4,
                    [&](const std::string& cnm, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t bmask) {
                        if (ptp == "BoolProperty" &&
                            (pnm == "bIsDead" || pnm == "bDead" || pnm == "bIsDying" || pnm == "bIsDeath" || pnm == "IsDead")) {
                            if (rc.death_comp_bools.size() < 4U) {
                                rc.death_comp_bools.push_back({ off, bmask, cnm + "::" + pnm });
                            }
                        }
                    });
            }
        }
    }

    // 2. Walk LocalRoot -> CapsuleComponent -> SceneComponent for AttachParent
    if (IsValidPtr(local_root)) {
        uint64_t rcls = 0;
        if (cli.Read<uint64_t>(local_root + ab::kUObjectClassPrivate, rcls) && IsValidPtr(rcls)) {
            ScanClassFFields(cli, fn, rcls, 6,
                [&](const std::string& cls_nm, const std::string& pnm, const std::string&, uint32_t off, uint8_t) {
                    if (cls_nm == "SceneComponent" && pnm == "AttachParent") {
                        rc.scene_attach_off = off;
                        rc.has_attach = true;
                    }
                });
        }
    }

    // Also inherit any pre-reflected offsets from ab_offsets.ini
    if (ro.sgchar_is_dead != 0 && rc.char_dead_bools.empty()) {
        rc.char_dead_bools.push_back({ static_cast<uint32_t>(ro.sgchar_is_dead), ro.sgchar_is_dead_mask, "INI::bIsDead" });
    }
    if (ro.sgchar_corpse_comp != 0 && rc.char_corpse_comp_off == 0) {
        rc.char_corpse_comp_off = static_cast<uint32_t>(ro.sgchar_corpse_comp);
    }

    rc.calibrated = true;
}

static bool IsCharacterDeadLive(const byte_mem::Client& cli, uint64_t pawn,
                                const LiveReflectionCache& rc, const RuntimeOffsets& ro,
                                bool is_ai_char, bool ai_bactive_reliable) {
    // 1. Direct SGCharacter reflected dead bools
    for (const auto& bf : rc.char_dead_bools) {
        uint8_t b = 0;
        if (cli.Read<uint8_t>(pawn + bf.off, b) && (b & bf.mask) != 0U) return true;
    }
    // 2. SGCharacterBeUsedCorpseComponent::bIsReadyForLoot (+0x140 verified in ab_sdk_dump.txt!)
    if (rc.char_corpse_comp_off != 0) {
        uint64_t ccomp = 0;
        if (cli.Read<uint64_t>(pawn + rc.char_corpse_comp_off, ccomp) && IsValidPtr(ccomp)) {
            uint8_t ready = 0;
            if (cli.Read<uint8_t>(byte_mem::Client::UntagUserPtr(ccomp) + rc.corpse_ready_off, ready) && ready != 0U) {
                return true;
            }
        }
    }
    // 3. DeathComponent reflected dead bools
    if (rc.char_death_comp_off != 0 && !rc.death_comp_bools.empty()) {
        uint64_t dcomp = 0;
        if (cli.Read<uint64_t>(pawn + rc.char_death_comp_off, dcomp) && IsValidPtr(dcomp)) {
            dcomp = byte_mem::Client::UntagUserPtr(dcomp);
            for (const auto& bf : rc.death_comp_bools) {
                uint8_t b = 0;
                if (cli.Read<uint8_t>(dcomp + bf.off, b) && (b & bf.mask) != 0U) return true;
            }
        }
    }
    // 4. Self-verified SGAICharacter::bActive (+0x21D0 == 0 when dead)
    if (is_ai_char && ai_bactive_reliable && ro.sgai_active != 0) {
        uint8_t active = 1;
        if (cli.Read<uint8_t>(pawn + ro.sgai_active, active) && active == 0U) return true;
    }
    return false;
}

static inline void BuildUe4CameraAxes(Ue4Camera& cam) {
    const float rad_p = cam.pitch * kDeg2Rad;
    const float rad_y = cam.yaw   * kDeg2Rad;
    const float rad_r = cam.roll  * kDeg2Rad;
    const float sp = std::sin(rad_p), cp = std::cos(rad_p);
    const float sy = std::sin(rad_y), cy = std::cos(rad_y);
    const float sr = std::sin(rad_r), cr = std::cos(rad_r);

    cam.fwd   = { cp * cy, cp * sy, sp };
    cam.right = { sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp };
    cam.up    = { -(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp };
}

static inline bool ProjectUE4(const Ue4Camera& cam, const byte_mem::Vec3& world,
                              float sw, float sh, float& out_sx, float& out_sy, float& out_depth) {
    if (!cam.valid) return false;
    const float dx = world.x - cam.loc.x;
    const float dy = world.y - cam.loc.y;
    const float dz = world.z - cam.loc.z;

    const float tz = dx * cam.fwd.x   + dy * cam.fwd.y   + dz * cam.fwd.z;
    const float tx = dx * cam.right.x + dy * cam.right.y + dz * cam.right.z;
    const float ty = dx * cam.up.x    + dy * cam.up.y    + dz * cam.up.z;

    out_depth = tz;
    if (!std::isfinite(tz) || tz < 1.0f) return false;

    const float half_w = sw * 0.5f;
    const float half_h = sh * 0.5f;
    const float tan_hf = std::tan(std::clamp(cam.fov, 30.0f, 130.0f) * 0.5f * kDeg2Rad);
    if (tan_hf < 0.01f) return false;
    const float focal = half_w / tan_hf;

    out_sx = half_w + (tx * focal) / tz;
    out_sy = half_h - (ty * focal) / tz;
    return std::isfinite(out_sx) && std::isfinite(out_sy);
}

static std::string ReadUe4FString(const byte_mem::Client& cli, uint64_t fstr_addr, size_t max_chars = 32) {
    struct { uint64_t data; int32_t cnt; int32_t max; } fs{};
    if (!cli.Read(fstr_addr, fs) || !IsValidPtr(fs.data) || fs.cnt <= 1 || fs.cnt > 128) return "";
    fs.data = byte_mem::Client::UntagUserPtr(fs.data);
    const size_t n = std::min<size_t>(static_cast<size_t>(fs.cnt - 1), max_chars);
    std::vector<uint16_t> u16(n, 0);
    if (!cli.ReadRaw(fs.data, u16.data(), static_cast<uint32_t>(n * sizeof(uint16_t)))) return "";
    std::string out;
    out.reserve(n);
    for (uint16_t ch : u16) {
        if (ch == 0) break;
        if (ch < 0x80) out.push_back(static_cast<char>(ch));
        else if (ch < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (ch >> 6)));
            out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xE0 | (ch >> 12)));
            out.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
        }
    }
    return out;
}

static std::string CleanClassLabel(const std::string& cls) {
    std::string s = cls;
    if (s.rfind("BP_", 0) == 0) s = s.substr(3);
    else if (s.rfind("BPC_", 0) == 0) s = s.substr(4);
    else if (s.rfind("SG", 0) == 0 && s.size() > 4) s = s.substr(2);
    if (s.size() > 2 && s.substr(s.size() - 2) == "_C") s.resize(s.size() - 2);
    // Clean common trailing suffixes
    const char* suffixes[] = { "_Uam", "Base", "Template" };
    for (const char* suf : suffixes) {
        const size_t slen = std::strlen(suf);
        if (s.size() > slen + 3 && s.compare(s.size() - slen, slen, suf) == 0) {
            s.resize(s.size() - slen);
        }
    }
    if (s.size() > 22) s.resize(22);
    return s;
}

struct CachedClassMeta {
    std::string name;
    bool is_character   = false;
    bool is_ai_char     = false;
    bool is_inventory   = false;
    bool is_pickup      = false;
    bool is_container   = false;
    bool is_throwable   = false;
    bool rejected       = false;
    std::string clean_label;
};

static CachedClassMeta InspectClassHierarchyCached(const byte_mem::Client& cli,
                                                   CachedFNamePool& fn,
                                                   uint64_t cls_ptr) {
    CachedClassMeta m{};
    uint32_t cfidx = 0;
    if (cli.Read<uint32_t>(cls_ptr + ab::kUObjectNamePrivate, cfidx)) {
        m.name = fn.Get(cli, cfidx);
    }
    const std::string& cls = m.name;
    if (cls.empty() || cls == "None") { m.rejected = true; return m; }

    // Fast-reject non-visual engine actors
    if (cls.find("Controller") != std::string::npos ||
        cls.find("PlayerState") != std::string::npos ||
        cls.find("Camera") != std::string::npos ||
        cls.find("Preview") != std::string::npos ||
        cls.find("CaptureActor") != std::string::npos ||
        cls.find("SharedSecure") != std::string::npos ||
        cls.find("Pooled") != std::string::npos ||
        cls.find("Bullet_") != std::string::npos ||
        cls.find("Effect") != std::string::npos ||
        cls.find("GameMode") != std::string::npos ||
        cls.find("GameState") != std::string::npos ||
        cls.find("HUD") != std::string::npos ||
        cls.find("Volume") != std::string::npos ||
        cls.find("NavData") != std::string::npos ||
        cls.find("EmptyHand") != std::string::npos ||
        cls.find("Trajectory") != std::string::npos) {
        m.rejected = true;
        return m;
    }

    // Walk SuperStruct (+0x40) up to 10 hops (cached once per unique UClass*!)
    uint64_t cur = cls_ptr;
    for (int hop = 0; hop < 10 && IsValidPtr(cur); ++hop) {
        uint32_t fi = 0;
        std::string nm;
        if (cli.Read<uint32_t>(cur + ab::kUObjectNamePrivate, fi)) nm = fn.Get(cli, fi);
        if (nm == "Object" || nm == "Actor" || nm.empty()) break;

        if (nm == "SGAICharacter" || nm.find("AICharacter") != std::string::npos) { m.is_character = true; m.is_ai_char = true; }
        else if (nm == "SGCharacter" || nm == "Character") { m.is_character = true; }
        else if (nm == "SGInventory" || nm == "SGWeapon") { m.is_inventory = true; }
        else if (nm == "UALockLootContainer" || nm.find("Container") != std::string::npos ||
                 nm.find("LootBox") != std::string::npos || nm.find("RewardBox") != std::string::npos ||
                 nm.find("DeathBox") != std::string::npos) {
            m.is_container = true;
        } else if (nm.find("PickUp") != std::string::npos) {
            m.is_pickup = true;
        }

        uint64_t sup = 0;
        if (!cli.Read<uint64_t>(cur + 0x40ULL, sup)) break;
        cur = byte_mem::Client::UntagUserPtr(sup);
    }

    // Also check leaf class name keywords
    if (cls.find("Throwable") != std::string::npos || cls.find("Grenade") != std::string::npos ||
        cls.find("SGSmokeActor") != std::string::npos) {
        m.is_throwable = true;
        m.clean_label = CleanClassLabel(cls);
    } else if (m.is_character || cls.find("Character") != std::string::npos || cls.find("Dummy") != std::string::npos) {
        m.is_character = true;
        if (cls.find("AI") != std::string::npos || cls.find("Bot") != std::string::npos || cls.find("Scav") != std::string::npos) {
            m.is_ai_char = true;
        }
        m.clean_label = CleanClassLabel(cls);
    } else if (m.is_container || cls.find("Safe") != std::string::npos || cls.find("Crate") != std::string::npos ||
               cls.find("Cabinet") != std::string::npos || cls.find("DeadBody") != std::string::npos ||
               cls.find("Corpse") != std::string::npos || cls.find("AirDrop") != std::string::npos) {
        m.is_container = true;
        if (cls.find("DeathBoxPMC") != std::string::npos) m.clean_label = "PMC Box";
        else if (cls.find("DeathBoxScav") != std::string::npos) m.clean_label = "Scav Box";
        else if (cls.find("LockLoot") != std::string::npos || cls.find("Safe") != std::string::npos) m.clean_label = "LOCKED SAFE";
        else if (cls.find("DeadBody") != std::string::npos || cls.find("Corpse") != std::string::npos) m.clean_label = "Corpse";
        else m.clean_label = CleanClassLabel(cls);
    } else if (m.is_inventory || m.is_pickup || cls.find("ItemBase") != std::string::npos || cls.find("Loot") != std::string::npos) {
        m.is_inventory = true;
        m.clean_label = CleanClassLabel(cls);
    } else {
        m.rejected = true;
    }
    return m;
}

static bool ReadValidPov(const byte_mem::Client& cli, uint64_t cam_mgr, uint64_t pov_off, Ue4Camera& out) {
    float raw[7] = {};
    if (!cli.ReadRaw(cam_mgr + pov_off, raw, sizeof(raw))) return false;
    for (float v : raw) if (!std::isfinite(v)) return false;
    const float loc_mag = std::fabs(raw[0]) + std::fabs(raw[1]) + std::fabs(raw[2]);
    if (loc_mag < 5.0f || loc_mag > 5000000.0f) return false;
    if (std::fabs(raw[3]) > 89.9f || std::fabs(raw[4]) > 360.5f || std::fabs(raw[5]) > 25.0f) return false;
    if (raw[6] < 30.0f || raw[6] > 135.0f) return false;

    out.valid = true;
    out.loc   = { raw[0], raw[1], raw[2] };
    out.pitch = raw[3];
    out.yaw   = raw[4];
    out.roll  = raw[5];
    out.fov   = raw[6];
    BuildUe4CameraAxes(out);
    return true;
}

// =========================================================================
// 100% Read-Only Kernel Reader Thread (~100 Hz)
// =========================================================================
static void DumpLiveRaidDebug(const byte_mem::Client& cli, CachedFNamePool& fn,
                              const WorldSnapshot& ws, const RuntimeOffsets& ro,
                              const LiveReflectionCache& rc,
                              const std::vector<uint64_t>& aptrs) {
    FILE* f = std::fopen(kDebugDumpPath, "wb");
    if (!f) { SetToast("Debug write failed"); return; }
    std::fprintf(f, "=== BYTE Arena Breakout v1.5 Live Raid Debug ===\n");
    std::fprintf(f, "PID=%d Map=%s INI=%d CamValid=%d RootLoc=+0x%X\n",
                 ws.pid, ws.map_name.c_str(), ro.loaded_ini ? 1 : 0, ws.cam.valid ? 1 : 0, ws.root_loc_off);
    std::fprintf(f, "Reflection: Owner=+0x%X(%d) Hidden=+0x%X(0x%02X) AttachParent=+0x%X(%d)\n",
                 rc.actor_owner_off, rc.has_owner ? 1 : 0,
                 rc.actor_hidden_off, rc.actor_hidden_mask,
                 rc.scene_attach_off, rc.has_attach ? 1 : 0);
    std::fprintf(f, "DeadSignals: CorpseComp=+0x%X ReadyOff=+0x%X DeathComp=+0x%X DeadBools=%zu\n",
                 rc.char_corpse_comp_off, rc.corpse_ready_off, rc.char_death_comp_off, rc.char_dead_bools.size());
    for (const auto& bf : rc.char_dead_bools) {
        std::fprintf(f, "  DeadBool: %s @ +0x%X mask=0x%02X\n", bf.name.c_str(), bf.off, bf.mask);
    }
    for (const auto& bf : rc.death_comp_bools) {
        std::fprintf(f, "  DeathCompBool: %s @ +0x%X mask=0x%02X\n", bf.name.c_str(), bf.off, bf.mask);
    }

    std::fprintf(f, "\n--- Nearby Actors (<30m) ---\n");
    int printed = 0;
    for (uint64_t ap : aptrs) {
        if (!IsValidPtr(ap) || printed >= 60) continue;
        ap = byte_mem::Client::UntagUserPtr(ap);
        if (ap == ws.local_pawn) continue;
        uint64_t rt = 0;
        if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, rt) || !IsValidPtr(rt)) continue;
        rt = byte_mem::Client::UntagUserPtr(rt);
        byte_mem::Vec3 p{};
        if (!cli.Read<byte_mem::Vec3>(rt + ws.root_loc_off, p) || !std::isfinite(p.x)) continue;
        const float dm = std::sqrt((p.x - ws.local_pos.x)*(p.x - ws.local_pos.x) +
                                   (p.y - ws.local_pos.y)*(p.y - ws.local_pos.y) +
                                   (p.z - ws.local_pos.z)*(p.z - ws.local_pos.z)) * 0.01f;
        if (dm > 30.0f) continue;
        uint64_t cls = 0, own = 0, att = 0;
        cli.Read<uint64_t>(ap + ab::kUObjectClassPrivate, cls);
        if (rc.has_owner)  cli.Read<uint64_t>(ap + rc.actor_owner_off, own);
        if (rc.has_attach) cli.Read<uint64_t>(rt + rc.scene_attach_off, att);
        uint32_t cf = 0; std::string cnm;
        if (IsValidPtr(cls) && cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(cls) + ab::kUObjectNamePrivate, cf)) {
            cnm = fn.Get(cli, cf);
        }
        uint8_t b_act = 255, b_rdy = 255;
        if (cnm.find("AI") != std::string::npos) cli.Read<uint8_t>(ap + ro.sgai_active, b_act);
        if (rc.char_corpse_comp_off != 0) {
            uint64_t cc = 0;
            if (cli.Read<uint64_t>(ap + rc.char_corpse_comp_off, cc) && IsValidPtr(cc)) {
                cli.Read<uint8_t>(byte_mem::Client::UntagUserPtr(cc) + rc.corpse_ready_off, b_rdy);
            }
        }
        std::fprintf(f, "  %5.1fm  Class=%-32s Owner=%d Attach=%d bActive=%u corpseRdy=%u\n",
                     dm, cnm.c_str(), own != 0 ? 1 : 0, att != 0 ? 1 : 0, b_act, b_rdy);
        printed++;
    }
    std::fclose(f);
    std::system("cp /data/local/tmp/ab_live_debug.txt /sdcard/Download/ab_live_debug.txt 2>/dev/null || true");
    SetToast("Saved /sdcard/Download/ab_live_debug.txt");
}

static void ReaderThreadMain() {
    prctl(PR_SET_NAME, "Binder:2", 0, 0, 0);
    byte_mem::Client cli;
    if (!cli.Open(g_eng.dev_path) && !cli.Open(BYTE_DEV_PATH)) return;

    RuntimeOffsets ro = LoadRuntimeOffsets();
    if (ro.loaded_ini) SetToast("Loaded runtime ab_offsets.ini!");

    int32_t cached_pid = -1;
    uint64_t cached_ue4 = 0;
    uint64_t cached_gworld = 0;
    uint64_t cached_cam_mgr = 0;
    Ue4Camera last_good_cam{};
    int cam_miss_ticks = 0;
    int gw_miss_ticks = 0;
    uint32_t pid_tick = 0;
    uint32_t verified_loc_off = static_cast<uint32_t>(ro.scene_rel_loc);
    bool loc_off_calibrated = false;
    bool ai_bactive_seen_one = false;

    CachedFNamePool fnames;
    LiveReflectionCache refl{};
    std::unordered_map<uint64_t, CachedClassMeta> class_meta_cache;

    while (g_eng.running.load(std::memory_order_relaxed)) {
        OverlayConfig cfg;
        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);

        if (cached_pid <= 0 || cached_ue4 == 0 || (++pid_tick % 120U) == 0U) {
            const int32_t pid = byte_mem::Client::FindPidByPackage(ab::kTargetPackage);
            if (pid != cached_pid) {
                cached_pid = pid;
                cached_ue4 = 0;
                cached_gworld = 0;
                cached_cam_mgr = 0;
                last_good_cam = Ue4Camera{};
                cam_miss_ticks = 0;
                gw_miss_ticks = 0;
                loc_off_calibrated = false;
                ai_bactive_seen_one = false;
                verified_loc_off = static_cast<uint32_t>(ro.scene_rel_loc);
                refl = LiveReflectionCache{};
                fnames.Reset(0, ro);
                class_meta_cache.clear();
            }
            if (cached_pid > 0) {
                cli.SetTargetPid(cached_pid);
                if (cached_ue4 == 0) {
                    uint64_t base = 0;
                    if (ResolveRealLibUE4Base(cached_pid, base)) {
                        cached_ue4 = base;
                        fnames.Reset(cached_ue4, ro);
                    }
                }
            }
        }

        WorldSnapshot ws{};
        ws.pid = cached_pid;
        ws.ue4_base = cached_ue4;
        ws.root_loc_off = verified_loc_off;

        if (cached_pid > 0 && cached_ue4 != 0) {
            uint64_t raw_gw = 0;
            const bool gw_rd_ok = cli.Read<uint64_t>(cached_ue4 + ro.rva_gworld, raw_gw);
            uint64_t gworld = 0;

            if (gw_rd_ok && IsValidPtr(raw_gw)) {
                gworld = byte_mem::Client::UntagUserPtr(raw_gw);
                cached_gworld = gworld;
                gw_miss_ticks = 0;
                ws.gw_diag = "LIVE";
            } else if (cached_gworld != 0) {
                uint64_t chk_lvl = 0;
                if (cli.Read<uint64_t>(cached_gworld + ro.world_persistent_lvl, chk_lvl) && IsValidPtr(chk_lvl)) {
                    gworld = cached_gworld;
                    gw_miss_ticks = 0;
                    ws.gw_diag = gw_rd_ok ? "CACHE(0x0)" : "CACHE(EFAULT)";
                } else if (++gw_miss_ticks > 25) {
                    cached_gworld = 0;
                    cached_cam_mgr = 0;
                    last_good_cam = Ue4Camera{};
                    ws.gw_diag = "EXPIRED";
                }
            } else {
                ws.gw_diag = gw_rd_ok ? "SLOT=0x0" : "SLOT=EFAULT";
            }

            if (gworld != 0) {
                ws.gworld = gworld;
                uint32_t wfidx = 0;
                if (cli.Read<uint32_t>(gworld + ab::kUObjectNamePrivate, wfidx)) {
                    std::string wn = fnames.Get(cli, wfidx);
                    if (!wn.empty()) ws.map_name = wn;
                }

                // 1. OwningGameInstance -> LocalPlayers[0] -> PlayerController -> LocalPawn & CameraManager
                uint64_t gi = 0, lp_arr = 0, lp0 = 0, pc = 0, cam_mgr = 0;
                if (cli.Read<uint64_t>(gworld + ro.world_owning_gi, gi) && IsValidPtr(gi)) {
                    gi = byte_mem::Client::UntagUserPtr(gi);
                    if (cli.Read<uint64_t>(gi + ro.gi_local_players, lp_arr) && IsValidPtr(lp_arr)) {
                        lp_arr = byte_mem::Client::UntagUserPtr(lp_arr);
                        if (cli.Read<uint64_t>(lp_arr, lp0) && IsValidPtr(lp0)) {
                            lp0 = byte_mem::Client::UntagUserPtr(lp0);
                            if (cli.Read<uint64_t>(lp0 + ro.lp_player_controller, pc) && IsValidPtr(pc)) {
                                pc = byte_mem::Client::UntagUserPtr(pc);
                                uint64_t lpawn = 0;
                                if (cli.Read<uint64_t>(pc + ro.pc_ack_pawn, lpawn) && IsValidPtr(lpawn)) {
                                    ws.local_pawn = byte_mem::Client::UntagUserPtr(lpawn);
                                }
                                if (cli.Read<uint64_t>(pc + ro.pc_cam_mgr, cam_mgr) && IsValidPtr(cam_mgr)) {
                                    cached_cam_mgr = byte_mem::Client::UntagUserPtr(cam_mgr);
                                }
                            }
                        }
                    }
                }

                if (cached_cam_mgr != 0) {
                    if (!ReadValidPov(cli, cached_cam_mgr, ro.cam_pov_primary, ws.cam)) {
                        ReadValidPov(cli, cached_cam_mgr, ro.cam_pov_fallback, ws.cam);
                    }
                }
                if (ws.cam.valid) { last_good_cam = ws.cam; cam_miss_ticks = 0; }
                else if (last_good_cam.valid && ++cam_miss_ticks <= 15) { ws.cam = last_good_cam; }

                // 2. LocalPawn RootComponent + One-Time Runtime Reflection Calibration
                if (ws.local_pawn != 0 && ws.cam.valid) {
                    uint64_t lroot = 0;
                    if (cli.Read<uint64_t>(ws.local_pawn + ro.actor_root_comp, lroot) && IsValidPtr(lroot)) {
                        lroot = byte_mem::Client::UntagUserPtr(lroot);
                        if (!refl.calibrated) {
                            CalibrateLiveReflection(cli, fnames, ws.local_pawn, lroot, ro, refl);
                        }
                        if (!loc_off_calibrated) {
                            uint8_t cbuf[0x200] = {};
                            if (cli.ReadRaw(lroot, cbuf, sizeof(cbuf))) {
                                float best_err = FLT_MAX;
                                uint32_t best_off = verified_loc_off;
                                for (uint32_t cand : {0x154U, 0x148U, 0x138U, 0x11CU, 0x120U, 0x1D0U, 0x1E0U}) {
                                    float v[3] = {}; std::memcpy(v, cbuf + cand, sizeof(v));
                                    if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) continue;
                                    const float dxy = std::hypot(v[0] - ws.cam.loc.x, v[1] - ws.cam.loc.y);
                                    const float dz  = std::fabs(ws.cam.loc.z - v[2]);
                                    if (dxy < 120.0f && dz < 180.0f && (dxy + dz * 0.5f) < best_err) {
                                        best_err = dxy + dz * 0.5f; best_off = cand;
                                    }
                                }
                                verified_loc_off = best_off;
                                ws.root_loc_off = verified_loc_off;
                                if (best_err < 200.0f) loc_off_calibrated = true;
                            }
                        }
                        byte_mem::Vec3 lpos{};
                        if (cli.Read<byte_mem::Vec3>(lroot + verified_loc_off, lpos) &&
                            std::isfinite(lpos.x) && std::isfinite(lpos.y) && std::isfinite(lpos.z)) {
                            ws.local_pos = lpos; ws.has_local_pos = true;
                        }
                    }
                }
                if (!ws.has_local_pos && ws.cam.valid) { ws.local_pos = ws.cam.loc; ws.has_local_pos = true; }

                // 2.5 Build Pawn -> SGPlayerState lookup (TeamIndex, ZonePlayerName, DeathType, bIsABot)
                struct PsEntry {
                    int32_t team_idx = -1;
                    bool is_dead = false;
                    bool is_bot  = false;
                    std::string name;
                };
                std::unordered_map<uint64_t, PsEntry> pawn_ps_map;
                int32_t local_team_idx = -1;
                {
                    uint64_t gs = 0;
                    if (cli.Read<uint64_t>(gworld + ro.world_game_state, gs) && IsValidPtr(gs)) {
                        gs = byte_mem::Client::UntagUserPtr(gs);
                        struct { uint64_t data; int32_t cnt; int32_t max; } pa{};
                        if (cli.Read(gs + ro.gs_player_array, pa) && IsValidPtr(pa.data) && pa.cnt > 0 && pa.cnt <= 256) {
                            pa.data = byte_mem::Client::UntagUserPtr(pa.data);
                            const int32_t pn = std::min<int32_t>(pa.cnt, 128);
                            std::vector<uint64_t> ps_ptrs(static_cast<size_t>(pn), 0ULL);
                            if (cli.ReadRaw(pa.data, ps_ptrs.data(), static_cast<uint32_t>(ps_ptrs.size() * 8U))) {
                                for (uint64_t ps : ps_ptrs) {
                                    if (!IsValidPtr(ps)) continue;
                                    ps = byte_mem::Client::UntagUserPtr(ps);
                                    uint64_t pp = 0, sgc = 0;
                                    cli.Read<uint64_t>(ps + ro.ps_pawn_private, pp);
                                    cli.Read<uint64_t>(ps + ro.sgps_character, sgc);
                                    pp = byte_mem::Client::UntagUserPtr(pp);
                                    sgc = byte_mem::Client::UntagUserPtr(sgc);
                                    const uint64_t key_pawn = IsValidPtr(sgc) ? sgc : (IsValidPtr(pp) ? pp : 0ULL);
                                    if (key_pawn == 0ULL) continue;

                                    PsEntry pe{};
                                    cli.Read<int32_t>(ps + ro.sgps_team_index, pe.team_idx);
                                    uint8_t death_type = 0, bot_flags = 0;
                                    cli.Read<uint8_t>(ps + ro.sgps_death_type, death_type);
                                    cli.Read<uint8_t>(ps + ro.ps_bot_flags, bot_flags);
                                    pe.is_dead = (death_type != 0U);
                                    pe.is_bot  = (bot_flags & ro.ps_bot_mask) != 0U;
                                    pe.name = ReadUe4FString(cli, ps + ro.sgps_zone_name, 24);
                                    if (pe.name.empty()) pe.name = ReadUe4FString(cli, ps + ro.ps_player_name, 24);

                                    if (key_pawn == ws.local_pawn || pp == ws.local_pawn) local_team_idx = pe.team_idx;
                                    pawn_ps_map[key_pawn] = pe;
                                    if (IsValidPtr(pp) && pp != key_pawn) pawn_ps_map[pp] = pe;
                                }
                            }
                        }
                    }
                }

                // 3. Walk PersistentLevel -> Actors TArray
                const bool need_actors = cfg.esp_enabled || cfg.loot_containers || cfg.loot_items ||
                                         cfg.loot_throwables || cfg.radar_enabled || cfg.esp_threat_warn ||
                                         g_eng.dump_debug_req.load(std::memory_order_relaxed);
                uint64_t level = 0;
                if (need_actors && cli.Read<uint64_t>(gworld + ro.world_persistent_lvl, level) && IsValidPtr(level)) {
                    level = byte_mem::Client::UntagUserPtr(level);
                    struct { uint64_t data; int32_t cnt; int32_t max; } tarr{};
                    if (cli.Read(level + ro.level_actors, tarr) &&
                        IsValidPtr(tarr.data) && tarr.cnt > 0 && tarr.cnt <= 8192) {
                        tarr.data = byte_mem::Client::UntagUserPtr(tarr.data);
                        ws.total_actors = tarr.cnt;

                        const int32_t read_n = std::min<int32_t>(tarr.cnt, 1536);
                        std::vector<uint64_t> aptrs(static_cast<size_t>(read_n), 0ULL);
                        if (cli.ReadRaw(tarr.data, aptrs.data(), static_cast<uint32_t>(aptrs.size() * 8U))) {
                            if (g_eng.dump_debug_req.exchange(false)) {
                                DumpLiveRaidDebug(cli, fnames, ws, ro, refl, aptrs);
                            }

                            // Collect character positions first so equipped gear proximity guard works even if Owner/Attach isn't calibrated
                            std::vector<byte_mem::Vec3> char_positions;
                            std::vector<ActorSnap> pending_loot;
                            ws.entities.reserve(128);

                            for (uint64_t ap : aptrs) {
                                if (!IsValidPtr(ap)) continue;
                                ap = byte_mem::Client::UntagUserPtr(ap);
                                if (ap == ws.local_pawn) continue;

                                uint64_t cls_ptr = 0;
                                if (!cli.Read<uint64_t>(ap + ab::kUObjectClassPrivate, cls_ptr) || !IsValidPtr(cls_ptr)) continue;
                                cls_ptr = byte_mem::Client::UntagUserPtr(cls_ptr);

                                auto cit = class_meta_cache.find(cls_ptr);
                                if (cit == class_meta_cache.end()) {
                                    auto meta = InspectClassHierarchyCached(cli, fnames, cls_ptr);
                                    if (class_meta_cache.size() < 8192U) {
                                        cit = class_meta_cache.emplace(cls_ptr, std::move(meta)).first;
                                    } else {
                                        continue;
                                    }
                                }
                                const CachedClassMeta& cm = cit->second;
                                if (cm.rejected) continue;

                                uint64_t root = 0;
                                if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, root) || !IsValidPtr(root)) continue;
                                root = byte_mem::Client::UntagUserPtr(root);

                                byte_mem::Vec3 pos{};
                                if (!cli.Read<byte_mem::Vec3>(root + verified_loc_off, pos)) continue;
                                if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) continue;
                                if (std::fabs(pos.x) + std::fabs(pos.y) + std::fabs(pos.z) < 1.0f) continue;

                                float dist_m = 0.0f;
                                if (ws.has_local_pos) {
                                    const float dx = pos.x - ws.local_pos.x;
                                    const float dy = pos.y - ws.local_pos.y;
                                    const float dz = pos.z - ws.local_pos.z;
                                    dist_m = std::sqrt(dx * dx + dy * dy + dz * dz) * 0.01f;
                                }
                                if (dist_m < 0.75f) continue;

                                // --- 1. Throwables / Grenades ---
                                if (cm.is_throwable) {
                                    if (!cfg.loot_throwables) continue;
                                    ws.count_throwables++;
                                    ws.entities.push_back(ActorSnap{ ap, ACTOR_THROWABLE, ROLE_SCAV, cm.clean_label, pos, dist_m });
                                    continue;
                                }

                                // --- 2. Characters (PMC / Boss / AI PMC / Scav Guard) ---
                                if (cm.is_character) {
                                    char_positions.push_back(pos);

                                    // Self-verify SGAICharacter::bActive polarity across live guards
                                    if (cm.is_ai_char && !ai_bactive_seen_one && ro.sgai_active != 0) {
                                        uint8_t act = 0;
                                        if (cli.Read<uint8_t>(ap + ro.sgai_active, act) && act == 1U) {
                                            ai_bactive_seen_one = true;
                                        }
                                    }

                                    // Check PlayerState (PMC / AI PMC)
                                    auto pit = pawn_ps_map.find(ap);
                                    bool is_dead = false;
                                    ActorRole role = ROLE_SCAV;
                                    std::string label = "SCAV";

                                    if (pit != pawn_ps_map.end()) {
                                        if (local_team_idx >= 0 && pit->second.team_idx == local_team_idx) continue; // Skip teammate!
                                        is_dead = pit->second.is_dead;
                                        if (!pit->second.is_bot) {
                                            role = ROLE_PMC;
                                            label = pit->second.name.empty() ? "PMC" : ("[PMC] " + pit->second.name);
                                        } else {
                                            role = ROLE_AI_PMC;
                                            label = (cfg.esp_show_ai_names && !pit->second.name.empty())
                                                    ? ("[BOT] " + pit->second.name) : "AI PMC";
                                        }
                                    } else {
                                        // Guard / Scav / Boss (SGAICharacter)
                                        if (cm.is_ai_char) {
                                            int32_t ai_team = -1;
                                            cli.Read<int32_t>(ap + ro.sgai_team_index, ai_team);
                                            if (local_team_idx >= 0 && ai_team == local_team_idx) continue; // Skip ally AI!

                                            uint8_t safe_keeper = 0;
                                            cli.Read<uint8_t>(ap + ro.sgai_safe_keeper, safe_keeper);
                                            if (cm.name.find("Boss") != std::string::npos || safe_keeper != 0U) {
                                                role = ROLE_BOSS;
                                                label = "BOSS";
                                            } else {
                                                role = ROLE_SCAV;
                                                if (cfg.esp_show_ai_names) {
                                                    std::string an = ReadUe4FString(cli, ap + ro.sgai_name, 20);
                                                    label = an.empty() ? "SCAV" : ("[SCAV] " + an);
                                                } else {
                                                    label = "SCAV";
                                                }
                                            }
                                        } else {
                                            // Non-AI character outside PlayerArray (e.g. Range Dummy)
                                            role = ROLE_SCAV;
                                            label = (cm.name.find("Range") != std::string::npos) ? "RangeBot" : cm.clean_label;
                                        }
                                    }

                                    // Multi-layer live death check (catches dead guards & dead PMCs!)
                                    if (!is_dead) {
                                        is_dead = IsCharacterDeadLive(cli, ap, refl, ro, cm.is_ai_char, ai_bactive_seen_one);
                                    }

                                    if (is_dead) {
                                        ws.count_dead_filtered++;
                                        // Dead bodies NEVER draw as hostiles/threat/red radar!
                                        // Optionally show as gold 'Corpse' loot marker when Containers + Corpses are ON.
                                        if ((cfg.loot_containers || cfg.radar_show_loot) && cfg.loot_corpses && dist_m <= cfg.loot_max_dist) {
                                            ws.count_containers++;
                                            ws.entities.push_back(ActorSnap{ ap, ACTOR_CONTAINER, ROLE_SCAV, "Corpse", pos, dist_m });
                                        }
                                        continue;
                                    }

                                    if (cfg.esp_hide_ai && (role == ROLE_SCAV || role == ROLE_AI_PMC)) continue;
                                    if (dist_m > cfg.player_max_dist) continue;

                                    ws.count_chars++;
                                    if (role == ROLE_PMC) ws.count_pmcs++;
                                    ws.entities.push_back(ActorSnap{ ap, ACTOR_CHARACTER, role, std::move(label), pos, dist_m });
                                    continue;
                                }

                                // --- 3. Containers / Safes / Death Boxes ---
                                if (cm.is_container) {
                                    if (!cfg.loot_containers && !cfg.radar_show_loot) continue;
                                    if (dist_m > cfg.loot_max_dist) continue;
                                    ws.count_containers++;
                                    ws.entities.push_back(ActorSnap{ ap, ACTOR_CONTAINER, ROLE_SCAV, cm.clean_label, pos, dist_m });
                                    continue;
                                }

                                // --- 4. True Loose Ground Loot (SGInventory / PickUp, STRICTLY unowned & unattached!) ---
                                if (cm.is_inventory || cm.is_pickup) {
                                    if (!cfg.loot_items && !cfg.radar_show_loot) continue;
                                    if (dist_m > cfg.loot_max_dist) continue;

                                    // Reject equipped gear worn by players/guards or stored in backpacks!
                                    if (refl.has_owner) {
                                        uint64_t owner = 0;
                                        if (cli.Read<uint64_t>(ap + refl.actor_owner_off, owner) && owner != 0ULL) continue;
                                    }
                                    if (refl.has_attach) {
                                        uint64_t att = 0;
                                        if (cli.Read<uint64_t>(root + refl.scene_attach_off, att) && att != 0ULL) continue;
                                    }
                                    if (refl.actor_hidden_off != 0) {
                                        uint8_t hb = 0;
                                        if (cli.Read<uint8_t>(ap + refl.actor_hidden_off, hb) && (hb & refl.actor_hidden_mask) != 0U) continue;
                                    }

                                    pending_loot.push_back(ActorSnap{ ap, ACTOR_LOOT_ITEM, ROLE_SCAV, cm.clean_label, pos, dist_m });
                                }
                            }

                            // Final safety filter on loose ground loot: drop any unreflected gear sitting inside a character's body (<0.9m)
                            for (auto& lt : pending_loot) {
                                bool on_body = false;
                                for (const auto& cp : char_positions) {
                                    const float dx = lt.pos.x - cp.x, dy = lt.pos.y - cp.y, dz = lt.pos.z - cp.z;
                                    if ((dx*dx + dy*dy + dz*dz) < (90.0f * 90.0f)) { on_body = true; break; }
                                }
                                if (on_body) continue;
                                ws.count_items++;
                                ws.entities.push_back(std::move(lt));
                            }
                        }
                    }
                }
            }
        }

        {
            std::lock_guard<std::mutex> lk(g_eng.snap_mtx);
            g_eng.snap = std::move(ws);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// =========================================================================
// StudioUI Helpers (Exact LUV / EUN Aesthetic)
// =========================================================================
static inline ImFont* SafeBodyFont() { return g_eng.body_font ? g_eng.body_font : ImGui::GetFont(); }
static inline ImFont* SafeTitleFont() { return g_eng.title_font ? g_eng.title_font : SafeBodyFont(); }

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

static inline bool IsDarkStudioTheme(int theme_id) { return theme_id != THEME_WHITE_SKY; }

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
// Arena Breakout UE4 ESP Renderer (100% Read-Only)
// =========================================================================
struct OffscreenCand {
    float dx = 0.0f, dy = 0.0f, dist_m = 0.0f;
    ImU32 col = 0;
};

static void DrawOffscreenArrow(ImDrawList* draw, float sw, float sh, float uiScale,
                               float dx, float dy, float dist_m, ImU32 col) {
    const float len = std::hypot(dx, dy);
    if (!std::isfinite(len) || len < 1e-4f) return;
    const float ux = dx / len, uy = dy / len;
    const float px = -uy, py = ux;
    const float minD = std::min(sw, sh);
    const float rx = std::min(minD * 0.34f, sw * 0.40f);
    const float ry = std::min(minD * 0.31f, sh * 0.38f);
    const float cx = sw * 0.5f + ux * rx;
    const float cy = sh * 0.5f + uy * ry;
    const float tipL = 15.0f * uiScale, wingB = 8.0f * uiScale, wingW = 8.2f * uiScale, notchB = 2.8f * uiScale;
    const ImVec2 tip(cx + ux * tipL, cy + uy * tipL);
    const ImVec2 lft(cx - ux * wingB + px * wingW, cy - uy * wingB + py * wingW);
    const ImVec2 rgt(cx - ux * wingB - px * wingW, cy - uy * wingB - py * wingW);
    const ImVec2 ntc(cx - ux * notchB, cy - uy * notchB);
    ImVec2 poly[4] = { tip, lft, ntc, rgt };
    draw->AddTriangleFilled(tip, lft, ntc, col);
    draw->AddTriangleFilled(tip, ntc, rgt, col);
    draw->AddPolyline(poly, 4, IM_COL32(8, 10, 14, 235), ImDrawFlags_Closed, 1.5f * uiScale);
    if (dist_m <= 140.0f) {
        char db[12];
        std::snprintf(db, sizeof(db), "%.0fm", dist_m);
        const ImVec2 ts = CalcFontSz(db, 13.5f * uiScale, true);
        const float tx = cx - ux * (wingB + 13.0f * uiScale) - ts.x * 0.5f;
        const float ty = cy - uy * (wingB + 13.0f * uiScale) - ts.y * 0.5f;
        DrawUiText(draw, ImVec2(tx + 1.0f, ty + 1.0f), 13.5f * uiScale, IM_COL32(0, 0, 0, 215), db, true);
        DrawUiText(draw, ImVec2(tx, ty), 13.5f * uiScale, IM_COL32(252, 254, 255, 250), db, true);
    }
}

static void RenderArenaBreakoutEsp(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh) {
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float uiScale = std::clamp(sh / 1080.0f, 0.90f, 1.35f);
    const float boxThick = 1.5f * uiScale;

    if (cfg.esp_enabled && cfg.crosshair_fov && cfg.fov_radius > 1.0f) {
        const ImVec2 c(sw * 0.5f, sh * 0.5f);
        const ImU32 fc = IM_COL32(225, 255, 255, 125);
        draw->AddCircle(c, cfg.fov_radius, fc, 40, 1.5f);
        if (cfg.crosshair_type == 1) {
            const float s = cfg.fov_radius * 0.7071f;
            draw->AddLine(ImVec2(c.x - s, c.y), ImVec2(c.x + s, c.y), fc, 1.5f);
            draw->AddLine(ImVec2(c.x, c.y - s), ImVec2(c.x, c.y + s), fc, 1.5f);
        } else if (cfg.crosshair_type == 2) {
            const float s = cfg.fov_radius * 0.7071f;
            draw->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), fc, 1.5f);
            draw->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x - s, c.y + s), fc, 1.5f);
        }
    }

    OffscreenCand offCands[32];
    int offCount = 0;

    bool hasThreat = false;
    float closestThreatM = FLT_MAX;
    std::string threatName;
    const char* threatDir = "NEAR";
    int threatCount = 0;

    if (ws.cam.valid) {
        const ImU32 colContainer = IM_COL32(246, 184, 58, 255);
        const ImU32 colItem      = IM_COL32(66, 224, 178, 255);
        const ImU32 colThrow     = IM_COL32(255, 52, 68, 255);
        auto role_col = [](ActorRole r) -> ImU32 {
            switch (r) {
                case ROLE_PMC:    return IM_COL32(255, 68, 84, 255);  // Real PMC = Crimson Red
                case ROLE_BOSS:   return IM_COL32(255, 198, 56, 255); // Boss = Gold
                case ROLE_AI_PMC: return IM_COL32(255, 152, 64, 255); // AI PMC Bot = Orange
                default:          return IM_COL32(78, 206, 255, 255); // Guard / Scav = Cyan
            }
        };

        for (const auto& e : ws.entities) {
            if (e.kind == ACTOR_CHARACTER) {
                const ImU32 colChar = role_col(e.role);
                if (cfg.esp_threat_warn && ws.has_local_pos && e.dist_m <= cfg.threat_dist_m) {
                    ++threatCount;
                    if (e.dist_m < closestThreatM) {
                        closestThreatM = e.dist_m;
                        threatName = e.label;
                        hasThreat = true;
                        const float dx = e.pos.x - ws.cam.loc.x;
                        const float dy = e.pos.y - ws.cam.loc.y;
                        const float fwdDot   = dx * ws.cam.fwd.x   + dy * ws.cam.fwd.y;
                        const float rightDot = dx * ws.cam.right.x + dy * ws.cam.right.y;
                        if (std::fabs(fwdDot) >= std::fabs(rightDot)) threatDir = (fwdDot >= 0.0f) ? "FRONT" : "BEHIND";
                        else threatDir = (rightDot >= 0.0f) ? "RIGHT" : "LEFT";
                    }
                }
                if (!cfg.esp_enabled) continue;

                // Capsule center is at e.pos; head ~ +88 cm, feet ~ -88 cm in UE4 Z-up
                const byte_mem::Vec3 headW{ e.pos.x, e.pos.y, e.pos.z + 88.0f };
                const byte_mem::Vec3 feetW{ e.pos.x, e.pos.y, e.pos.z - 88.0f };
                float hx = 0, hy = 0, hd = 0, fx = 0, fy = 0, fd = 0;
                const bool h_ok = ProjectUE4(ws.cam, headW, sw, sh, hx, hy, hd);
                const bool f_ok = ProjectUE4(ws.cam, feetW, sw, sh, fx, fy, fd);
                const bool onScreen = h_ok && f_ok && hx >= 8.0f && hx <= sw - 8.0f && hy >= 8.0f && hy <= sh - 8.0f;

                if (cfg.esp_alert && !onScreen && e.dist_m <= 160.0f && offCount < 32) {
                    const float dx = e.pos.x - ws.cam.loc.x;
                    const float dy = e.pos.y - ws.cam.loc.y;
                    const float dz = e.pos.z - ws.cam.loc.z;
                    const float rx = dx * ws.cam.right.x + dy * ws.cam.right.y + dz * ws.cam.right.z;
                    const float rz = dx * ws.cam.fwd.x   + dy * ws.cam.fwd.y   + dz * ws.cam.fwd.z;
                    offCands[offCount++] = { rx, -rz, e.dist_m, colChar };
                }
                if (!h_ok || !f_ok) continue;

                const float bH = std::max(14.0f, std::fabs(fy - hy));
                const float bW = std::max(8.0f, bH * 0.52f);
                const float x = fx - bW * 0.5f;
                const float y = hy;

                if (cfg.esp_line) {
                    ImVec2 start(sw * 0.5f, cfg.esp_line_target == 0 ? (74.0f * uiScale) : (cfg.esp_line_target == 1 ? (sh * 0.5f) : sh));
                    draw->AddLine(start, ImVec2(hx, hy), WithAlphaU32(colChar, 0.58f), 1.3f * uiScale);
                }
                if (cfg.esp_filled_box) {
                    draw->AddRectFilledMultiColor(ImVec2(x, y), ImVec2(x + bW, y + bH),
                                                  WithAlphaU32(colChar, 0.24f), WithAlphaU32(colChar, 0.24f),
                                                  WithAlphaU32(colChar, 0.06f), WithAlphaU32(colChar, 0.06f));
                }
                if (cfg.esp_box) {
                    const float lW = std::max(4.0f, bW * 0.24f);
                    const float lH = std::max(4.0f, bH * 0.19f);
                    const ImU32 shC = IM_COL32(0, 0, 0, 185);
                    const ImVec2 cs[8][2] = {
                        { ImVec2(x, y), ImVec2(x + lW, y) }, { ImVec2(x, y), ImVec2(x, y + lH) },
                        { ImVec2(x + bW, y), ImVec2(x + bW - lW, y) }, { ImVec2(x + bW, y), ImVec2(x + bW, y + lH) },
                        { ImVec2(x, y + bH), ImVec2(x + lW, y + bH) }, { ImVec2(x, y + bH), ImVec2(x, y + bH - lH) },
                        { ImVec2(x + bW, y + bH), ImVec2(x + bW - lW, y + bH) }, { ImVec2(x + bW, y + bH), ImVec2(x + bW, y + bH - lH) }
                    };
                    for (int k = 0; k < 8; ++k) {
                        draw->AddLine(cs[k][0], cs[k][1], shC, boxThick + 1.2f);
                        draw->AddLine(cs[k][0], cs[k][1], colChar, boxThick);
                    }
                }
                if (cfg.esp_name || cfg.esp_distance) {
                    char buf[64];
                    if (cfg.esp_name && cfg.esp_distance) std::snprintf(buf, sizeof(buf), "%s  %.0fm", e.label.c_str(), e.dist_m);
                    else if (cfg.esp_name) std::snprintf(buf, sizeof(buf), "%s", e.label.c_str());
                    else std::snprintf(buf, sizeof(buf), "%.0fm", e.dist_m);
                    const float px = 15.5f * uiScale;
                    const ImVec2 ts = CalcFontSz(buf, px, true);
                    const float pw = ts.x + 14.0f * uiScale;
                    const float ph = ts.y + 6.0f * uiScale;
                    const float bx = hx - pw * 0.5f;
                    const float by = y - ph - 5.0f * uiScale;
                    draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + pw, by + ph), IM_COL32(10, 12, 18, 224), 5.0f * uiScale);
                    draw->AddRect(ImVec2(bx, by), ImVec2(bx + pw, by + ph), WithAlphaU32(colChar, 0.85f), 5.0f * uiScale, 0, 1.1f);
                    DrawUiText(draw, ImVec2(bx + 7.0f * uiScale, by + 3.0f * uiScale), px, IM_COL32(252, 254, 255, 255), buf, true);
                }
            } else {
                // Containers / Loot Items / Throwables
                if (e.kind == ACTOR_CONTAINER && !cfg.loot_containers) continue;
                if (e.kind == ACTOR_LOOT_ITEM && !cfg.loot_items) continue;
                if (e.kind == ACTOR_THROWABLE && !cfg.loot_throwables) continue;

                float sx = 0, sy = 0, dep = 0;
                if (!ProjectUE4(ws.cam, e.pos, sw, sh, sx, sy, dep)) continue;
                if (sx < -40.0f || sx > sw + 40.0f || sy < -40.0f || sy > sh + 40.0f) continue;

                const ImU32 col = (e.kind == ACTOR_THROWABLE) ? colThrow
                                : ((e.kind == ACTOR_CONTAINER) ? colContainer : colItem);
                char lbuf[64];
                if (e.kind == ACTOR_THROWABLE) std::snprintf(lbuf, sizeof(lbuf), "! %s %.0fm !", e.label.c_str(), e.dist_m);
                else std::snprintf(lbuf, sizeof(lbuf), "%s [%.0fm]", e.label.c_str(), e.dist_m);

                const float lpx = (e.kind == ACTOR_THROWABLE ? 14.5f : 12.8f) * uiScale;
                const ImVec2 ts = CalcFontSz(lbuf, lpx, true);
                const float pw = ts.x + 12.0f * uiScale;
                const float ph = ts.y + 5.0f * uiScale;
                const float bx = sx - pw * 0.5f;
                const float by = sy - ph * 0.5f;
                draw->AddCircleFilled(ImVec2(sx, sy + ph * 0.5f + 3.0f), 2.8f * uiScale, col, 10);
                draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + pw, by + ph), IM_COL32(10, 12, 18, 208), 4.5f * uiScale);
                draw->AddRect(ImVec2(bx, by), ImVec2(bx + pw, by + ph), WithAlphaU32(col, 0.80f), 4.5f * uiScale, 0, 1.0f);
                DrawUiText(draw, ImVec2(bx + 6.0f * uiScale, by + 2.5f * uiScale), lpx, col, lbuf, true);
            }
        }
    }

    if (cfg.esp_enabled && cfg.esp_alert && offCount > 0) {
        constexpr int kMaxA = 6;
        if (offCount > kMaxA) {
            std::partial_sort(offCands, offCands + kMaxA, offCands + offCount,
                              [](const OffscreenCand& a, const OffscreenCand& b) { return a.dist_m < b.dist_m; });
            offCount = kMaxA;
        }
        for (int i = 0; i < offCount; ++i) {
            DrawOffscreenArrow(draw, sw, sh, uiScale, offCands[i].dx, offCands[i].dy, offCands[i].dist_m, offCands[i].col);
        }
    }

    if (cfg.esp_threat_warn && hasThreat) {
        const bool behind = (std::strcmp(threatDir, "BEHIND") == 0);
        const ImU32 wc = behind ? IM_COL32(255, 62, 78, 245) : IM_COL32(255, 174, 52, 245);
        char wb[96];
        std::snprintf(wb, sizeof(wb), "THREAT (%d) : %s %.0fm [%s]", threatCount, threatName.c_str(), closestThreatM, threatDir);
        const float wpx = 15.5f * uiScale;
        const ImVec2 ws2 = CalcFontSz(wb, wpx, true);
        const float wpW = ws2.x + 26.0f * uiScale, wpH = 32.0f * uiScale;
        const float wx0 = (sw - wpW) * 0.5f, wy0 = (cfg.esp_count ? 88.0f : 40.0f) * uiScale;
        draw->AddRectFilled(ImVec2(wx0, wy0), ImVec2(wx0 + wpW, wy0 + wpH), IM_COL32(24, 10, 14, 232), wpH * 0.5f);
        draw->AddRect(ImVec2(wx0, wy0), ImVec2(wx0 + wpW, wy0 + wpH), wc, wpH * 0.5f, 0, 1.5f);
        DrawUiText(draw, ImVec2(wx0 + 13.0f * uiScale, wy0 + (wpH - ws2.y) * 0.5f), wpx, wc, wb, true);
    }

    if ((cfg.esp_enabled || cfg.loot_containers || cfg.loot_items) && cfg.esp_count && ws.gworld != 0) {
        char pT[16], lT[16];
        std::snprintf(pT, sizeof(pT), "%d", ws.count_chars);
        std::snprintf(lT, sizeof(lT), "%d", ws.count_containers + ws.count_items);
        const float numPx = 22.0f * uiScale, lblPx = 14.0f * uiScale;
        const ImVec2 pSz = CalcFontSz(pT, numPx, true), lSz = CalcFontSz(lT, numPx, true);
        const ImVec2 plL = CalcFontSz("HOSTILE", lblPx, true), ltL = CalcFontSz("LOOT", lblPx, true);
        const float pillH = 38.0f * uiScale, padX = 16.0f * uiScale, dotAdv = 14.0f * uiScale, gap = 7.0f * uiScale, mid = 22.0f * uiScale;
        const float pillW = padX * 2.0f + dotAdv + plL.x + gap + pSz.x + mid + dotAdv + ltL.x + gap + lSz.x;
        const float px = (sw - pillW) * 0.5f, py = 38.0f * uiScale;
        draw->AddRectFilled(ImVec2(px, py), ImVec2(px + pillW, py + pillH), IM_COL32(12, 14, 20, 226), pillH * 0.5f);
        draw->AddRect(ImVec2(px, py), ImVec2(px + pillW, py + pillH), IM_COL32(255, 255, 255, 72), pillH * 0.5f, 0, 1.25f);
        float cx = px + padX;
        const float cy = py + pillH * 0.5f;
        draw->AddCircleFilled(ImVec2(cx + 4.5f * uiScale, cy), 4.5f * uiScale, IM_COL32(255, 86, 98, 255), 14);
        cx += dotAdv;
        DrawUiText(draw, ImVec2(cx, cy - plL.y * 0.5f), lblPx, IM_COL32(196, 204, 218, 240), "HOSTILE", true);
        cx += plL.x + gap;
        DrawUiText(draw, ImVec2(cx, cy - pSz.y * 0.5f), numPx, IM_COL32(255, 255, 255, 255), pT, true);
        cx += pSz.x + mid * 0.5f;
        draw->AddLine(ImVec2(cx, py + 8.0f * uiScale), ImVec2(cx, py + pillH - 8.0f * uiScale), IM_COL32(255, 255, 255, 58), 1.2f);
        cx += mid * 0.5f;
        draw->AddCircleFilled(ImVec2(cx + 4.5f * uiScale, cy), 4.5f * uiScale, IM_COL32(246, 184, 58, 255), 14);
        cx += dotAdv;
        DrawUiText(draw, ImVec2(cx, cy - ltL.y * 0.5f), lblPx, IM_COL32(196, 204, 218, 240), "LOOT", true);
        cx += ltL.x + gap;
        DrawUiText(draw, ImVec2(cx, cy - lSz.y * 0.5f), numPx, IM_COL32(255, 255, 255, 255), lT, true);
    }
}

// =========================================================================
// Draggable Circular 2D Mini-Radar (UE4 XY Plane + Elevation Chevrons)
// =========================================================================
static void RenderRadar2D(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh) {
    if (!cfg.radar_enabled) return;
    if (!ws.has_local_pos && !cfg.menu_open) return;

    const float radD = std::clamp(cfg.radar_size, 130.0f, 300.0f);
    const float radRange = std::clamp(cfg.radar_range, 40.0f, 350.0f);
    const float footerH = 26.0f;
    const float winW = radD + 14.0f, winH = radD + footerH + 12.0f;

    static ImVec2 s_pos(-1.0f, -1.0f);
    if (s_pos.x < 0.0f || s_pos.y < 0.0f) s_pos = ImVec2(sw - winW - 28.0f, std::max(36.0f, sh * 0.04f));
    s_pos.x = std::clamp(s_pos.x, 4.0f, std::max(4.0f, sw - winW - 4.0f));
    s_pos.y = std::clamp(s_pos.y, 4.0f, std::max(4.0f, sh - winH - 4.0f));

    ImGui::SetNextWindowPos(s_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##ab_radar2d", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImGui::SetCursorScreenPos(s_pos);
        ImGui::InvisibleButton("##ab_radar_drag", ImVec2(winW, winH));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4.0f)) {
            s_pos.x += ImGui::GetIO().MouseDelta.x;
            s_pos.y += ImGui::GetIO().MouseDelta.y;
        }
        ImDrawList* rdl = ImGui::GetWindowDrawList();
        const float r = radD * 0.5f;
        const ImVec2 c(s_pos.x + winW * 0.5f, s_pos.y + 6.0f + r);
        const ImU32 acc = ThemeAccentCol(cfg.theme_id);
        const ImU32 gridC = IM_COL32(150, 170, 205, 68);
        rdl->AddCircleFilled(c, r, IM_COL32(10, 13, 20, 224), 48);
        rdl->AddCircle(c, r * 0.33f, gridC, 32, 1.0f);
        rdl->AddCircle(c, r * 0.66f, gridC, 36, 1.0f);
        rdl->AddLine(ImVec2(c.x - r + 4.0f, c.y), ImVec2(c.x + r - 4.0f, c.y), gridC, 1.0f);
        rdl->AddLine(ImVec2(c.x, c.y - r + 4.0f), ImVec2(c.x, c.y + r - 4.0f), gridC, 1.0f);

        const float yaw_rad = ws.cam.yaw * kDeg2Rad;
        const float fx = std::cos(yaw_rad), fy = std::sin(yaw_rad);
        const float rx = -fy, ry = fx; // UE4 left-handed right in XY plane
        const float scale = (r - 8.0f) / radRange;

        // FOV Cone
        {
            const float coneR = r * 0.92f;
            const float baseA = cfg.radar_rotate ? (-kPi * 0.5f) : (yaw_rad - kPi * 0.5f);
            const float halfF = (ws.cam.fov * 0.5f) * kDeg2Rad;
            ImVec2 pts[10]; pts[0] = c;
            for (int k = 0; k < 9; ++k) {
                const float a = baseA - halfF + (halfF * 2.0f) * (static_cast<float>(k) / 8.0f);
                pts[k + 1] = ImVec2(c.x + std::cos(a) * coneR, c.y + std::sin(a) * coneR);
            }
            rdl->AddConvexPolyFilled(pts, 10, WithAlphaU32(acc, 0.18f));
            rdl->AddLine(c, pts[1], WithAlphaU32(acc, 0.50f), 1.0f);
            rdl->AddLine(c, pts[9], WithAlphaU32(acc, 0.50f), 1.0f);
        }

        int plotted_chars = 0, plotted_loot = 0;
        if (ws.has_local_pos) {
            const float maxR = r - 7.0f;
            for (const auto& e : ws.entities) {
                if (e.kind != ACTOR_CHARACTER && e.kind != ACTOR_THROWABLE && !cfg.radar_show_loot) continue;
                const float dx_m = (e.pos.x - ws.local_pos.x) * 0.01f;
                const float dy_m = (e.pos.y - ws.local_pos.y) * 0.01f;
                const float dz_m = (e.pos.z - ws.local_pos.z) * 0.01f;

                float bx = 0.0f, by = 0.0f;
                if (cfg.radar_rotate) {
                    const float localFwd   = dx_m * fx + dy_m * fy;
                    const float localRight = dx_m * rx + dy_m * ry;
                    bx = c.x + localRight * scale;
                    by = c.y - localFwd   * scale;
                } else {
                    bx = c.x + dy_m * scale;
                    by = c.y - dx_m * scale;
                }
                const float ox = bx - c.x, oy = by - c.y;
                const float len = std::hypot(ox, oy);
                const bool clamped = (len > maxR);
                if (clamped && len > 0.001f) { bx = c.x + ox * (maxR / len); by = c.y + oy * (maxR / len); }

                if (e.kind == ACTOR_CHARACTER) {
                    ++plotted_chars;
                    const float dr = clamped ? 4.0f : 5.0f;
                    rdl->AddCircleFilled(ImVec2(bx, by), dr + 1.2f, IM_COL32(10, 12, 16, 235), 12);
                    const ImU32 rc = (e.role == ROLE_PMC) ? IM_COL32(255, 68, 84, 255)
                                   : ((e.role == ROLE_BOSS) ? IM_COL32(255, 198, 56, 255)
                                   : ((e.role == ROLE_AI_PMC) ? IM_COL32(255, 152, 64, 255)
                                                              : IM_COL32(78, 206, 255, 255)));
                    rdl->AddCircleFilled(ImVec2(bx, by), dr, rc, 12);
                    if (!clamped && std::fabs(dz_m) > 3.0f) {
                        const float dir = (dz_m > 0.0f) ? -1.0f : 1.0f;
                        const float cy = by + dir * (dr + 3.5f);
                        rdl->AddTriangleFilled(ImVec2(bx, cy + dir * 3.5f), ImVec2(bx - 3.5f, cy - dir * 1.5f),
                                               ImVec2(bx + 3.5f, cy - dir * 1.5f), IM_COL32(255, 240, 240, 235));
                    }
                } else if (e.kind == ACTOR_THROWABLE) {
                    rdl->AddCircleFilled(ImVec2(bx, by), 4.2f, IM_COL32(255, 36, 48, 255), 10);
                } else {
                    ++plotted_loot;
                    const ImU32 lc = (e.kind == ACTOR_CONTAINER) ? IM_COL32(246, 184, 58, 235) : IM_COL32(66, 224, 178, 220);
                    rdl->AddCircleFilled(ImVec2(bx, by), 3.0f, lc, 8);
                }
            }
        }

        rdl->AddCircle(c, r, WithAlphaU32(acc, 0.88f), 48, 1.8f);
        rdl->AddCircleFilled(c, 3.2f, IM_COL32(255, 255, 255, 255), 12);

        char foot[48];
        if (!ws.has_local_pos) std::snprintf(foot, sizeof(foot), "%.0fm | WAIT RAID", radRange);
        else std::snprintf(foot, sizeof(foot), "%.0fm | H:%d L:%d", radRange, plotted_chars, plotted_loot);
        const ImVec2 fSz = CalcFontSz(foot, 13.5f, true);
        const float fpW = std::min(winW - 4.0f, fSz.x + 18.0f), fpH = 22.0f;
        const ImVec2 fp0(c.x - fpW * 0.5f, s_pos.y + winH - fpH - 1.0f);
        const ImVec2 fp1(c.x + fpW * 0.5f, s_pos.y + winH - 1.0f);
        rdl->AddRectFilled(fp0, fp1, IM_COL32(12, 15, 22, 232), fpH * 0.5f);
        rdl->AddRect(fp0, fp1, WithAlphaU32(acc, 0.72f), fpH * 0.5f, 0, 1.0f);
        DrawUiText(rdl, ImVec2(c.x - fSz.x * 0.5f, fp0.y + (fpH - fSz.y) * 0.5f), 13.5f, IM_COL32(245, 240, 255, 255), foot, true);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

// =========================================================================
// Dynamic Island + Touch Scroll + StudioUI Control Center
// =========================================================================
static void DrawDynamicIsland(OverlayConfig& cfg, float sw, float sh, float S) {
    const float pillW = 44.0f * S, pillH = 138.0f * S, glow = 6.0f * S;
    const ImVec2 winSz(pillW + glow * 2.0f, pillH + glow * 2.0f);
    static ImVec2 s_off(0.0f, 0.0f);
    static bool s_drag = false;
    const ImVec2 winPos(std::clamp(10.0f * S + s_off.x, 0.0f, std::max(0.0f, sw - winSz.x)),
                        std::clamp((sh - winSz.y) * 0.5f + s_off.y, 0.0f, std::max(0.0f, sh - winSz.y)));

    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(winSz, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##ab_dynamic_island", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const ImVec2 p(winPos.x + glow, winPos.y + glow);
        const ImVec2 q(p.x + pillW, p.y + pillH);
        ImGui::SetCursorScreenPos(p);
        ImGui::InvisibleButton("##ab_island_hit", ImVec2(pillW, pillH));
        if (ImGui::IsItemActivated()) s_drag = false;
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 6.0f * S)) {
            s_drag = true;
            s_off.x += ImGui::GetIO().MouseDelta.x;
            s_off.y += ImGui::GetIO().MouseDelta.y;
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) && !s_drag) cfg.menu_open = !cfg.menu_open;

        const bool dark = IsDarkStudioTheme(cfg.theme_id);
        const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
        const ImU32 fill = WithAlphaU32(dark ? IM_COL32(30, 32, 43, 255) : IM_COL32(246, 247, 250, 255), 0.97f * op);
        const ImU32 brd  = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 28, 42, 255), 0.14f * op);
        const ImU32 ink  = WithAlphaU32(dark ? IM_COL32(242, 244, 250, 255) : IM_COL32(24, 26, 34, 255), 0.96f * op);
        ImDrawList* d = ImGui::GetWindowDrawList();
        DrawStudioRect(d, p, q, pillW * 0.5f, fill, brd, 1.2f, dark, op, true);
        const ImVec2 c((p.x + q.x) * 0.5f, (p.y + q.y) * 0.5f);
        d->AddLine(ImVec2(c.x - 6.0f * S, p.y + 28.0f * S), ImVec2(c.x + 6.0f * S, p.y + 28.0f * S), ink, 1.8f * S);
        d->AddLine(ImVec2(c.x, p.y + 22.0f * S), ImVec2(c.x, p.y + 34.0f * S), ink, 1.8f * S);
        const ImU32 dotC = (g_eng.record_pid.load() > 0) ? WithAlphaU32(IM_COL32(255, 72, 88, 255), op)
                                                         : WithAlphaU32(IM_COL32(110, 231, 168, 255), op);
        d->AddCircleFilled(c, (cfg.menu_open ? 4.2f : 3.4f) * S, dotC, 16);
        const ImVec2 cc(c.x, q.y - 24.0f * S);
        const float dir = cfg.menu_open ? -1.0f : 1.0f;
        d->AddLine(ImVec2(cc.x - 5.0f * S, cc.y - dir * 2.2f * S), ImVec2(cc.x, cc.y + dir * 3.0f * S), ink, 1.9f * S);
        d->AddLine(ImVec2(cc.x, cc.y + dir * 3.0f * S), ImVec2(cc.x + 5.0f * S, cc.y - dir * 2.2f * S), ink, 1.9f * S);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static inline bool IsScrollSafeTap() {
    return !g_eng.scroll.dragging && !g_eng.scroll.suppress_clicks &&
           ImGui::IsItemHovered() && ImGui::IsMouseReleased(0);
}

static void UpdateSmoothTouchScroll(ImVec2 pane_pos, ImVec2 pane_size, float S, int active_page) {
    TouchScrollState& st = g_eng.scroll;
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
        } else { st.active = st.dragging = false; }
    }
    if (st.active) {
        if (st.slider_locked) { st.active = st.dragging = false; st.velocity = 0.0f; }
        else if (ImGui::IsMouseDown(0)) {
            const float dyT = std::fabs(io.MousePos.y - st.start_pos.y);
            const float dxT = std::fabs(io.MousePos.x - st.start_pos.x);
            if (!st.dragging && dyT > 10.0f * S && dyT >= dxT * 0.75f) st.dragging = true;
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
        if (nextY <= 0.0f || nextY >= maxScroll) { ImGui::SetScrollY(std::clamp(nextY, 0.0f, maxScroll)); st.velocity = 0.0f; }
        else { ImGui::SetScrollY(nextY); st.velocity *= std::exp(-7.5f * dt); }
    } else if (!ImGui::IsMouseDown(0)) { st.velocity = 0.0f; st.slider_locked = false; }
}

static bool DrawToggleCard(const char* id, const char* label, const char* sub, bool* val,
                           float w, float S, const OverlayConfig& cfg) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 bg = WithAlphaU32(dark ? IM_COL32(30, 32, 43, 255) : IM_COL32(242, 243, 247, 255), 0.96f * op);
    const ImU32 brd = *val ? WithAlphaU32(acc, 0.55f * op)
                           : WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 28, 42, 255), 0.12f * op);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(242, 244, 250, 255) : IM_COL32(24, 26, 34, 255), 0.96f * op);
    const ImU32 mut = WithAlphaU32(dark ? IM_COL32(158, 164, 184, 255) : IM_COL32(102, 108, 124, 255), 0.90f * op);
    const float h = 56.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap();
    if (tap) *val = !(*val);
    DrawStudioRect(d, p, q, 14.0f * S, bg, brd, 1.15f, dark, op, false);
    DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 10.0f * S), 14.8f * S, ink, label, true);
    DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 30.0f * S), 11.6f * S, mut, sub, false);
    const float swW = 44.0f * S, swH = 24.0f * S;
    const ImVec2 s0(q.x - swW - 12.0f * S, p.y + (h - swH) * 0.5f), s1(s0.x + swW, s0.y + swH);
    d->AddRectFilled(s0, s1, *val ? WithAlphaU32(acc, op) : WithAlphaU32(dark ? IM_COL32(52, 56, 74, 255) : IM_COL32(204, 208, 220, 255), op), swH * 0.5f);
    d->AddCircleFilled(ImVec2(*val ? (s1.x - swH * 0.5f) : (s0.x + swH * 0.5f), s0.y + swH * 0.5f),
                       swH * 0.5f - 3.2f * S, WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 18);
    return tap;
}

static bool DrawSliderCard(const char* id, const char* label, float* val, float lo, float hi,
                           const char* fmt, float w, float S, const OverlayConfig& cfg) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 bg = WithAlphaU32(dark ? IM_COL32(30, 32, 43, 255) : IM_COL32(242, 243, 247, 255), 0.96f * op);
    const ImU32 brd = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 28, 42, 255), 0.12f * op);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(242, 244, 250, 255) : IM_COL32(24, 26, 34, 255), 0.96f * op);
    const float h = 58.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    DrawStudioRect(d, p, q, 13.0f * S, bg, brd, 1.0f, dark, op, false);
    char vb[32]; std::snprintf(vb, sizeof(vb), fmt, *val);
    DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 8.0f * S), 14.0f * S, ink, label, true);
    const ImVec2 vsz = CalcFontSz(vb, 14.0f * S, true);
    DrawUiText(d, ImVec2(q.x - vsz.x - 14.0f * S, p.y + 8.0f * S), 14.0f * S, WithAlphaU32(acc, op), vb, true);
    const float tL = p.x + 16.0f * S, tR = q.x - 16.0f * S, tY = p.y + 40.0f * S, tH = 6.0f * S;
    ImGui::SetCursorScreenPos(ImVec2(tL - 8.0f * S, p.y + 24.0f * S));
    ImGui::InvisibleButton(id, ImVec2((tR - tL) + 16.0f * S, 30.0f * S));
    bool changed = false;
    if (ImGui::IsItemActive() && !g_eng.scroll.dragging) {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const float dx = std::fabs(mp.x - g_eng.scroll.start_pos.x), dy = std::fabs(mp.y - g_eng.scroll.start_pos.y);
        if (dx > 5.0f * S && dx >= dy) g_eng.scroll.slider_locked = true;
        if (g_eng.scroll.slider_locked || (dx < 5.0f * S && dy < 8.0f * S)) {
            *val = lo + std::clamp((mp.x - tL) / std::max(1.0f, tR - tL), 0.0f, 1.0f) * (hi - lo);
            changed = true;
        }
    }
    const float thX = tL + std::clamp((*val - lo) / std::max(0.0001f, hi - lo), 0.0f, 1.0f) * (tR - tL);
    d->AddRectFilled(ImVec2(tL, tY - tH * 0.5f), ImVec2(tR, tY + tH * 0.5f),
                     WithAlphaU32(dark ? IM_COL32(55, 60, 80, 255) : IM_COL32(210, 214, 226, 255), op), tH * 0.5f);
    d->AddRectFilled(ImVec2(tL, tY - tH * 0.5f), ImVec2(thX, tY + tH * 0.5f), WithAlphaU32(acc, op), tH * 0.5f);
    d->AddCircleFilled(ImVec2(thX, tY), 8.2f * S, WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 18);
    d->AddCircle(ImVec2(thX, tY), 8.2f * S, WithAlphaU32(acc, op), 18, 2.0f * S);
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 8.0f * S));
    return changed;
}

static bool DrawSegmentRow(const char* id, const char* label, int* val, const char* const* items,
                           int count, float w, float S, const OverlayConfig& cfg) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 bg = WithAlphaU32(dark ? IM_COL32(30, 32, 43, 255) : IM_COL32(242, 243, 247, 255), 0.96f * op);
    const ImU32 brd = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 28, 42, 255), 0.12f * op);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(242, 244, 250, 255) : IM_COL32(24, 26, 34, 255), 0.96f * op);
    const float h = 64.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    DrawStudioRect(d, p, q, 13.0f * S, bg, brd, 1.0f, dark, op, false);
    DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 7.0f * S), 13.5f * S, ink, label, true);
    bool changed = false;
    const float pad = 10.0f * S, gap = 6.0f * S;
    const float bw = (w - pad * 2.0f - gap * static_cast<float>(count - 1)) / static_cast<float>(std::max(1, count));
    const float bh = 26.0f * S, by = p.y + 30.0f * S;
    for (int i = 0; i < count; ++i) {
        const ImVec2 b0(p.x + pad + static_cast<float>(i) * (bw + gap), by), b1(b0.x + bw, b0.y + bh);
        char bid[48]; std::snprintf(bid, sizeof(bid), "%s_%d", id, i);
        ImGui::SetCursorScreenPos(b0);
        ImGui::InvisibleButton(bid, ImVec2(bw, bh));
        if (IsScrollSafeTap()) { *val = i; changed = true; }
        const bool sel = (*val == i);
        d->AddRectFilled(b0, b1, sel ? WithAlphaU32(acc, op) : WithAlphaU32(dark ? IM_COL32(42, 46, 62, 255) : IM_COL32(226, 229, 238, 255), op), bh * 0.5f);
        const ImVec2 ts = CalcFontSz(items[i], 12.6f * S, sel);
        DrawUiText(d, ImVec2(b0.x + (bw - ts.x) * 0.5f, b0.y + (bh - ts.y) * 0.5f), 12.6f * S,
                   sel ? WithAlphaU32(IM_COL32(255, 255, 255, 255), op) : ink, items[i], sel);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 8.0f * S));
    return changed;
}

static void DrawNavIcon(ImDrawList* d, int idx, ImVec2 c, float r, ImU32 col, float th) {
    switch (idx) {
        case 0: // Home
            d->AddLine(ImVec2(c.x - r, c.y - r * 0.1f), ImVec2(c.x, c.y - r * 0.95f), col, th);
            d->AddLine(ImVec2(c.x, c.y - r * 0.95f), ImVec2(c.x + r, c.y - r * 0.1f), col, th);
            d->AddRect(ImVec2(c.x - r * 0.65f, c.y - r * 0.15f), ImVec2(c.x + r * 0.65f, c.y + r * 0.85f), col, 1.5f, 0, th);
            break;
        case 1: // Players (Eye)
            d->AddCircle(c, r * 0.36f, col, 14, th);
            d->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x, c.y - r * 0.68f), col, th);
            d->AddLine(ImVec2(c.x, c.y - r * 0.68f), ImVec2(c.x + r, c.y), col, th);
            d->AddLine(ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r * 0.68f), col, th);
            d->AddLine(ImVec2(c.x, c.y + r * 0.68f), ImVec2(c.x - r, c.y), col, th);
            break;
        case 2: // Loot (Crate)
            d->AddRect(ImVec2(c.x - r * 0.78f, c.y - r * 0.68f), ImVec2(c.x + r * 0.78f, c.y + r * 0.68f), col, 2.0f, 0, th);
            d->AddLine(ImVec2(c.x - r * 0.78f, c.y - r * 0.15f), ImVec2(c.x + r * 0.78f, c.y - r * 0.15f), col, th);
            d->AddCircleFilled(ImVec2(c.x, c.y + r * 0.15f), r * 0.18f, col, 10);
            break;
        case 3: // Radar
            d->AddCircle(c, r * 0.92f, col, 18, th);
            d->AddCircle(c, r * 0.45f, col, 14, th * 0.85f);
            d->AddLine(c, ImVec2(c.x + r * 0.68f, c.y - r * 0.62f), col, th);
            break;
        default: // Settings
            d->AddCircle(c, r * 0.52f, col, 14, th);
            for (int k = 0; k < 6; ++k) {
                const float a = static_cast<float>(k) * (kPi / 3.0f);
                d->AddLine(ImVec2(c.x + std::cos(a) * r * 0.55f, c.y + std::sin(a) * r * 0.55f),
                           ImVec2(c.x + std::cos(a) * r * 0.95f, c.y + std::sin(a) * r * 0.95f), col, th);
            }
            break;
    }
}

static void RenderControlCenter(const WorldSnapshot& ws, OverlayConfig& cfg, float sw, float sh, float S) {
    if (!cfg.menu_open) return;

    static ImVec2 s_pos(-1.0f, -1.0f);
    static ImVec2 s_sz(0.0f, 0.0f);
    if (s_sz.x <= 0.0f) s_sz = ImVec2(std::min(750.0f * S, sw - 28.0f), std::min(480.0f * S, sh - 28.0f));
    const float minW = std::min(540.0f * S, sw - 12.0f), minH = std::min(360.0f * S, sh - 12.0f);
    s_sz.x = std::clamp(s_sz.x, minW, std::max(minW, sw - 12.0f));
    s_sz.y = std::clamp(s_sz.y, minH, std::max(minH, sh - 12.0f));
    if (s_pos.x < 0.0f) s_pos = ImVec2(std::floor((sw - s_sz.x) * 0.5f), std::floor((sh - s_sz.y) * 0.5f));
    s_pos.x = std::clamp(s_pos.x, 6.0f, std::max(6.0f, sw - s_sz.x - 6.0f));
    s_pos.y = std::clamp(s_pos.y, 6.0f, std::max(6.0f, sh - s_sz.y - 6.0f));

    const ImVec2 pos = s_pos, size = s_sz, end(pos.x + size.x, pos.y + size.y);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##ab_studio_menu", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImDrawList* d = ImGui::GetWindowDrawList();
        const bool dark = IsDarkStudioTheme(cfg.theme_id);
        const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
        const ImU32 acc = ThemeAccentCol(cfg.theme_id);
        const ImU32 winBg  = WithAlphaU32(dark ? IM_COL32(19, 21, 29, 255) : IM_COL32(252, 253, 255, 255), 0.97f * op);
        const ImU32 border = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 28, 42, 255), 0.14f * op);
        const ImU32 ink    = WithAlphaU32(dark ? IM_COL32(242, 244, 250, 255) : IM_COL32(24, 26, 34, 255), 0.96f * op);
        const ImU32 muted  = WithAlphaU32(dark ? IM_COL32(158, 164, 184, 255) : IM_COL32(102, 108, 124, 255), 0.88f * op);
        const ImU32 cardBg = WithAlphaU32(dark ? IM_COL32(30, 32, 43, 255) : IM_COL32(242, 243, 247, 255), 0.96f * op);
        const ImU32 mintBg = WithAlphaU32(IM_COL32(174, 244, 194, 255), op);

        DrawStudioRect(d, pos, end, 24.0f * S, winBg, border, 1.25f, dark, op, true);
        const float topY = pos.y + 13.0f * S, topH = 36.0f * S, topMid = topY + topH * 0.5f;

        // Top-Left 100% Read-Only Badge
        {
            const char* lbl = "READ-ONLY SAFE";
            const ImVec2 msz = CalcFontSz(lbl, 12.2f * S, true);
            const ImVec2 p0(pos.x + 18.0f * S, topY), p1(p0.x + msz.x + 30.0f * S, topY + topH);
            DrawStudioRect(d, p0, p1, topH * 0.5f, cardBg, border, 1.0f, dark, op, false);
            d->AddCircleFilled(ImVec2(p0.x + 13.0f * S, topMid), 3.8f * S, WithAlphaU32(IM_COL32(74, 214, 136, 255), op), 14);
            DrawUiText(d, ImVec2(p0.x + 22.0f * S, p0.y + (topH - msz.y) * 0.5f), 12.2f * S, ink, lbl, true);
        }

        // Center Drag Handle
        {
            const float dw = 180.0f * S;
            ImGui::SetCursorScreenPos(ImVec2(pos.x + (size.x - dw) * 0.5f, pos.y + 4.0f * S));
            ImGui::InvisibleButton("##ab_win_drag", ImVec2(dw, topH + 10.0f * S));
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 3.0f * S)) {
                s_pos.x += ImGui::GetIO().MouseDelta.x;
                s_pos.y += ImGui::GetIO().MouseDelta.y;
            }
            const float cx = pos.x + size.x * 0.5f;
            const ImVec2 l1 = CalcFontSz("LUV / AB", 13.0f * S, true);
            const ImVec2 l2 = CalcFontSz("BYTE UE4", 12.0f * S, true);
            DrawUiText(d, ImVec2(cx - l1.x * 0.5f, pos.y + 8.0f * S), 13.0f * S, ink, "LUV / AB", true);
            DrawUiText(d, ImVec2(cx - l2.x * 0.5f, pos.y + 23.0f * S), 12.0f * S, WithAlphaU32(acc, op), "BYTE UE4", true);
        }

        // Right Header Controls (Close / Save / Shot)
        {
            float rx = end.x - 16.0f * S;
            const float clsD = 32.0f * S;
            const ImVec2 clsP(rx - clsD, topMid - clsD * 0.5f);
            ImGui::SetCursorScreenPos(clsP);
            if (ImGui::InvisibleButton("##ab_cls", ImVec2(clsD, clsD))) cfg.menu_open = false;
            const ImVec2 clsC(clsP.x + clsD * 0.5f, topMid);
            d->AddCircleFilled(clsC, clsD * 0.5f, cardBg, 20);
            d->AddCircle(clsC, clsD * 0.5f, border, 20, 1.1f);
            d->AddLine(ImVec2(clsC.x - 4.5f * S, clsC.y - 4.5f * S), ImVec2(clsC.x + 4.5f * S, clsC.y + 4.5f * S), ink, 1.6f * S);
            d->AddLine(ImVec2(clsC.x + 4.5f * S, clsC.y - 4.5f * S), ImVec2(clsC.x - 4.5f * S, clsC.y + 4.5f * S), ink, 1.6f * S);

            rx = clsP.x - 8.0f * S;
            const ImVec2 svSz = CalcFontSz("# Save", 12.2f * S, true);
            const float svW = svSz.x + 22.0f * S;
            const ImVec2 sv0(rx - svW, topY), sv1(rx, topY + topH);
            ImGui::SetCursorScreenPos(sv0);
            if (ImGui::InvisibleButton("##ab_save", ImVec2(svW, topH))) SaveConfigToFile(cfg);
            d->AddRectFilled(sv0, sv1, mintBg, topH * 0.5f);
            DrawUiText(d, ImVec2(sv0.x + (svW - svSz.x) * 0.5f, sv0.y + (topH - svSz.y) * 0.5f), 12.2f * S, IM_COL32(20, 34, 24, 255), "# Save", true);

            rx = sv0.x - 8.0f * S;
            const ImVec2 shSz = CalcFontSz("Shot", 12.2f * S, true);
            const float shW = shSz.x + 22.0f * S;
            const ImVec2 sh0(rx - shW, topY), sh1(rx, topY + topH);
            ImGui::SetCursorScreenPos(sh0);
            if (ImGui::InvisibleButton("##ab_shot", ImVec2(shW, topH))) TriggerRootScreenshot();
            DrawStudioRect(d, sh0, sh1, topH * 0.5f, cardBg, border, 1.0f, dark, op, false);
            DrawUiText(d, ImVec2(sh0.x + (shW - shSz.x) * 0.5f, sh0.y + (topH - shSz.y) * 0.5f), 12.2f * S, ink, "Shot", true);
        }

        // Left Nav Rail (5 pages)
        const float railW = 54.0f * S, railX = pos.x + 14.0f * S;
        const float bodyTopY = topY + topH + 14.0f * S, bodyBotY = end.y - 16.0f * S;
        static const char* kNav[5] = { "Home", "Players", "Loot", "Radar", "Settings" };
        const float btnD = 40.0f * S, btnGap = 10.0f * S;
        for (int i = 0; i < 5; ++i) {
            const ImVec2 np(railX + (railW - btnD) * 0.5f, bodyTopY + static_cast<float>(i) * (btnD + btnGap));
            char nid[24]; std::snprintf(nid, sizeof(nid), "##ab_nav_%d", i);
            ImGui::SetCursorScreenPos(np);
            if (ImGui::InvisibleButton(nid, ImVec2(btnD, btnD))) cfg.active_page = i;
            const bool cur = (cfg.active_page == i);
            const ImVec2 nc(np.x + btnD * 0.5f, np.y + btnD * 0.5f);
            if (cur) {
                d->AddCircleFilled(nc, btnD * 0.5f, WithAlphaU32(acc, op), 24);
                DrawNavIcon(d, i, nc, 9.0f * S, WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 1.75f * S);
            } else {
                d->AddCircleFilled(nc, btnD * 0.5f, cardBg, 24);
                d->AddCircle(nc, btnD * 0.5f, border, 24, 1.0f);
                DrawNavIcon(d, i, nc, 8.6f * S, ink, 1.6f * S);
            }
        }

        const float cx = railX + railW + 14.0f * S;
        const float cw = std::max(260.0f * S, (end.x - 18.0f * S) - cx);
        const float ch = std::max(160.0f * S, bodyBotY - bodyTopY);
        const float hdrH = 30.0f * S;
        DrawUiText(d, ImVec2(cx, bodyTopY + 3.0f * S), 18.0f * S, ink, kNav[std::clamp(cfg.active_page, 0, 4)], true);

        {
            std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
            if (!g_eng.toast_msg.empty() && std::chrono::steady_clock::now() < g_eng.toast_until) {
                const ImVec2 ts = CalcFontSz(g_eng.toast_msg.c_str(), 12.5f * S, true);
                const ImVec2 tp0(cx + cw - ts.x - 20.0f * S, bodyTopY + 1.0f * S);
                const ImVec2 tp1(cx + cw, bodyTopY + 25.0f * S);
                d->AddRectFilled(tp0, tp1, mintBg, 12.0f * S);
                DrawUiText(d, ImVec2(tp0.x + 10.0f * S, tp0.y + (24.0f * S - ts.y) * 0.5f), 12.5f * S,
                           IM_COL32(20, 34, 24, 255), g_eng.toast_msg.c_str(), true);
            }
        }

        const ImVec2 panePos(cx, bodyTopY + hdrH + 6.0f * S);
        const ImVec2 paneSz(cw, std::max(120.0f * S, ch - hdrH - 6.0f * S));
        ImGui::SetCursorScreenPos(panePos);
        ImGui::BeginChild("##ab_scroll", paneSz, false, ImGuiWindowFlags_NoBackground);
        {
            UpdateSmoothTouchScroll(panePos, paneSz, S, cfg.active_page);
            const float availW = std::max(200.0f * S, ImGui::GetContentRegionAvail().x - 10.0f * S);
            const float colGap = 10.0f * S, halfW = (availW - colGap) * 0.5f;
            auto two_col = [&](const char* i1, const char* l1, const char* s1, bool* v1,
                               const char* i2, const char* l2, const char* s2, bool* v2) {
                const ImVec2 r0 = ImGui::GetCursorScreenPos();
                DrawToggleCard(i1, l1, s1, v1, halfW, S, cfg);
                ImGui::SetCursorScreenPos(ImVec2(r0.x + halfW + colGap, r0.y));
                DrawToggleCard(i2, l2, s2, v2, halfW, S, cfg);
                ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + 64.0f * S));
            };

            if (cfg.active_page == 0) {
                const ImVec2 hp0 = ImGui::GetCursorScreenPos();
                const ImVec2 hp1(hp0.x + availW, hp0.y + 84.0f * S);
                ImDrawList* cd = ImGui::GetWindowDrawList();
                DrawStudioRect(cd, hp0, hp1, 16.0f * S, cardBg, WithAlphaU32(acc, 0.50f * op), 1.2f, dark, op, false);
                DrawUiText(cd, ImVec2(hp0.x + 16.0f * S, hp0.y + 11.0f * S), 16.0f * S, ink, "Arena Breakout Global - UE4 External v1.5", true);
                char st1[128], st2[128];
                std::snprintf(st1, sizeof(st1), "PID: %d | Map: %s | Cam: %s | Root:+0x%X",
                              ws.pid, ws.map_name.c_str(), ws.cam.valid ? "LOCKED" : "WAIT", ws.root_loc_off);
                std::snprintf(st2, sizeof(st2), "GW:%s | PMC:%d AI:%d DeadSkip:%d | C:%d I:%d",
                              ws.gw_diag.c_str(), ws.count_pmcs, ws.count_chars - ws.count_pmcs,
                              ws.count_dead_filtered, ws.count_containers, ws.count_items);
                DrawUiText(cd, ImVec2(hp0.x + 16.0f * S, hp0.y + 37.0f * S), 12.8f * S, WithAlphaU32(acc, op), st1, true);
                DrawUiText(cd, ImVec2(hp0.x + 16.0f * S, hp0.y + 57.0f * S), 12.0f * S, muted, st2, false);
                ImGui::SetCursorScreenPos(ImVec2(hp0.x, hp1.y + 10.0f * S));

                two_col("##hm_esp", "Player / AI ESP", "Master switch", &cfg.esp_enabled,
                        "##hm_rad", "2D Mini Radar", "Draggable UE4 XY", &cfg.radar_enabled);
                two_col("##hm_cnt", "Container / Safe", "Crates & corpses", &cfg.loot_containers,
                        "##hm_itm", "Loose Gear / Loot", "Helmets, vests, items", &cfg.loot_items);

                const ImVec2 cr = ImGui::GetCursorScreenPos();
                const float ch2 = 44.0f * S;
                ImGui::SetCursorScreenPos(cr);
                ImGui::InvisibleButton("##ab_hshot", ImVec2(halfW, ch2));
                if (IsScrollSafeTap()) TriggerRootScreenshot();
                DrawStudioRect(cd, cr, ImVec2(cr.x + halfW, cr.y + ch2), 13.0f * S, WithAlphaU32(acc, 0.90f * op), border, 1.0f, dark, op, false);
                const ImVec2 stSz = CalcFontSz("Take Full Screenshot (PNG)", 13.0f * S, true);
                DrawUiText(cd, ImVec2(cr.x + (halfW - stSz.x) * 0.5f, cr.y + (ch2 - stSz.y) * 0.5f), 13.0f * S, IM_COL32(255, 255, 255, 255), "Take Full Screenshot (PNG)", true);

                const ImVec2 r0(cr.x + halfW + colGap, cr.y);
                ImGui::SetCursorScreenPos(r0);
                ImGui::InvisibleButton("##ab_hrec", ImVec2(halfW, ch2));
                if (IsScrollSafeTap()) ToggleRootScreenRecord();
                const bool isRec = (g_eng.record_pid.load() > 0);
                DrawStudioRect(cd, r0, ImVec2(r0.x + halfW, r0.y + ch2), 13.0f * S,
                               isRec ? WithAlphaU32(IM_COL32(226, 56, 72, 255), op) : cardBg, border, 1.1f, dark, op, false);
                const char* rt = isRec ? "Stop Screen Record (MP4)" : "Start Full Screen Record";
                const ImVec2 rtSz = CalcFontSz(rt, 13.0f * S, true);
                DrawUiText(cd, ImVec2(r0.x + (halfW - rtSz.x) * 0.5f, r0.y + (ch2 - rtSz.y) * 0.5f), 13.0f * S,
                           isRec ? IM_COL32(255, 255, 255, 255) : ink, rt, true);
                ImGui::SetCursorScreenPos(ImVec2(cr.x, cr.y + ch2 + 14.0f * S));
            } else if (cfg.active_page == 1) {
                two_col("##p_en", "Enable Player ESP", "Master switch", &cfg.esp_enabled,
                        "##p_bx", "Corner Box", "3D capsule bounds", &cfg.esp_box);
                two_col("##p_fl", "Filled Box", "Translucent tint", &cfg.esp_filled_box,
                        "##p_ln", "Snaplines", "Guide lines", &cfg.esp_line);
                two_col("##p_nm", "Role / PMC Name", "Red=PMC Cyan=Scav", &cfg.esp_name,
                        "##p_ds", "Distance (m)", "UE4 cm -> meters", &cfg.esp_distance);
                two_col("##p_an", "Show Guard Names", "OFF = clean 'SCAV'", &cfg.esp_show_ai_names,
                        "##p_ha", "Hide AI / Scavs", "Real PMCs & Boss only", &cfg.esp_hide_ai);
                two_col("##p_ct", "Top Counter Pill", "Hostiles & Loot", &cfg.esp_count,
                        "##p_ar", "Off-Screen Darts", "6 closest threats", &cfg.esp_alert);
                two_col("##p_tw", "Threat Warning", "Close/behind alert", &cfg.esp_threat_warn,
                        "##p_fv", "Crosshair / FOV", "Center reticle", &cfg.crosshair_fov);
                DrawSliderCard("##p_md", "Max Player Distance", &cfg.player_max_dist, 40.0f, 450.0f, "%.0f m", availW, S, cfg);
                if (cfg.esp_threat_warn) DrawSliderCard("##p_td", "Threat Alert Distance", &cfg.threat_dist_m, 10.0f, 80.0f, "%.0f m", availW, S, cfg);
                static const char* kAnc[3] = { "Top", "Center", "Bottom" };
                DrawSegmentRow("##p_la", "Snapline Anchor", &cfg.esp_line_target, kAnc, 3, availW, S, cfg);
                if (cfg.crosshair_fov) {
                    static const char* kCr[3] = { "Circle", "Plus (+)", "Ekis (X)" };
                    DrawSegmentRow("##p_cty", "Crosshair Shape", &cfg.crosshair_type, kCr, 3, availW, S, cfg);
                    DrawSliderCard("##p_fr", "FOV Radius", &cfg.fov_radius, 40.0f, 400.0f, "%.0f px", availW, S, cfg);
                }
                ImGui::Dummy(ImVec2(1.0f, 12.0f * S));
            } else if (cfg.active_page == 2) {
                two_col("##l_ct", "Containers / Safes", "Crates, safes, boxes", &cfg.loot_containers,
                        "##l_cp", "Show Dead Corpses", "Gold tag (never red)", &cfg.loot_corpses);
                two_col("##l_it", "True Ground Loot", "Skips worn guard gear", &cfg.loot_items,
                        "##l_th", "Grenade / Smoke", "Red danger alert", &cfg.loot_throwables);
                DrawToggleCard("##l_rd", "Show Loot on Radar", "Gold containers / cyan loose loot", &cfg.radar_show_loot, availW, S, cfg);
                ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + 6.0f * S));
                DrawSliderCard("##l_md", "Max Loot ESP Distance", &cfg.loot_max_dist, 15.0f, 200.0f, "%.0f m", availW, S, cfg);
                ImGui::Dummy(ImVec2(1.0f, 12.0f * S));
            } else if (cfg.active_page == 3) {
                two_col("##r_en", "Circular 2D Radar", "Drag anywhere", &cfg.radar_enabled,
                        "##r_rt", "Rotate With View", "UE4 Yaw + FOV cone", &cfg.radar_rotate);
                DrawToggleCard("##r_lt", "Plot Containers & Loot", "Show loot dots on radar", &cfg.radar_show_loot, availW, S, cfg);
                ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + 6.0f * S));
                DrawSliderCard("##r_rg", "Radar Range", &cfg.radar_range, 40.0f, 350.0f, "%.0f m", availW, S, cfg);
                DrawSliderCard("##r_sz", "Radar Diameter", &cfg.radar_size, 130.0f, 300.0f, "%.0f px", availW, S, cfg);
                ImGui::Dummy(ImVec2(1.0f, 12.0f * S));
            } else {
                static const char* kTh[THEME_COUNT] = { "Dawn Violet", "Sky Blue", "Night Red", "Amber Gold", "Winter Cyan", "Emerald", "Light White", "Sakura Pink" };
                const ImVec2 tp0 = ImGui::GetCursorScreenPos();
                ImDrawList* cd = ImGui::GetWindowDrawList();
                DrawUiText(cd, ImVec2(tp0.x + 2.0f * S, tp0.y), 14.0f * S, ink, "StudioUI Theme Palette", true);
                const float chipW = (availW - 24.0f * S) * 0.25f, chipH = 34.0f * S;
                for (int ti = 0; ti < THEME_COUNT; ++ti) {
                    const ImVec2 b0(tp0.x + static_cast<float>(ti % 4) * (chipW + 8.0f * S),
                                    tp0.y + 24.0f * S + static_cast<float>(ti / 4) * (chipH + 8.0f * S));
                    const ImVec2 b1(b0.x + chipW, b0.y + chipH);
                    char tid[24]; std::snprintf(tid, sizeof(tid), "##ab_th_%d", ti);
                    ImGui::SetCursorScreenPos(b0);
                    ImGui::InvisibleButton(tid, ImVec2(chipW, chipH));
                    if (IsScrollSafeTap()) cfg.theme_id = ti;
                    const ImU32 ta = ThemeAccentCol(ti);
                    const bool sel = (cfg.theme_id == ti);
                    DrawStudioRect(cd, b0, b1, 10.0f * S, sel ? WithAlphaU32(ta, op) : cardBg, sel ? WithAlphaU32(ta, op) : border, 1.2f, dark, op, false);
                    cd->AddCircleFilled(ImVec2(b0.x + 12.0f * S, b0.y + chipH * 0.5f), 4.5f * S, sel ? IM_COL32(255, 255, 255, 255) : ta, 14);
                    const ImVec2 ts = CalcFontSz(kTh[ti], 11.6f * S, sel);
                    DrawUiText(cd, ImVec2(b0.x + 22.0f * S, b0.y + (chipH - ts.y) * 0.5f), 11.6f * S, sel ? IM_COL32(255, 255, 255, 255) : ink, kTh[ti], sel);
                }
                ImGui::SetCursorScreenPos(ImVec2(tp0.x, tp0.y + 24.0f * S + 2.0f * (chipH + 8.0f * S) + 4.0f * S));
                DrawSliderCard("##s_op", "Menu Opacity", &cfg.ui_alpha, 0.55f, 1.0f, "%.2f", availW, S, cfg);
                two_col("##s_sp", "Streamproof", "Hide from screencap", &cfg.streamproof,
                        "##s_td", "Touch Dot", "Debug tap point", &cfg.show_touch_dot);
                if (DrawToggleCard("##s_st", "Stretch Screen (wm size)", "Zero game writes, auto-resets", &cfg.stretch_enabled, availW, S, cfg)) {
                    ApplyStretchScreenState(cfg.stretch_enabled, cfg.stretch_preset);
                }
                ImGui::SetCursorScreenPos(ImVec2(tp0.x, ImGui::GetCursorScreenPos().y + 6.0f * S));
                static const char* kSp[3] = { "16:10 Wide", "4:3 Stretched", "iPad 4:3" };
                if (DrawSegmentRow("##s_sp2", "Stretch Aspect Preset", &cfg.stretch_preset, kSp, 3, availW, S, cfg)) {
                    if (cfg.stretch_enabled) ApplyStretchScreenState(true, cfg.stretch_preset);
                }
                static const char* kRot[5] = { "Auto", "0 deg", "90 deg", "180 deg", "270 deg" };
                int ridx = cfg.touch_rot_override + 1;
                if (DrawSegmentRow("##s_rt", "Touch Rotation Override", &ridx, kRot, 5, availW, S, cfg)) cfg.touch_rot_override = ridx - 1;

                {
                    const ImVec2 dbgP = ImGui::GetCursorScreenPos();
                    const float dbh = 40.0f * S;
                    ImGui::SetCursorScreenPos(dbgP);
                    ImGui::InvisibleButton("##s_dbg_dump", ImVec2(availW, dbh));
                    if (IsScrollSafeTap()) g_eng.dump_debug_req.store(true);
                    DrawStudioRect(cd, dbgP, ImVec2(dbgP.x + availW, dbgP.y + dbh), 12.0f * S, cardBg, WithAlphaU32(acc, 0.55f * op), 1.0f, dark, op, false);
                    const char* dt = "Dump Live Raid Debug (/sdcard/Download/ab_live_debug.txt)";
                    const ImVec2 dsz = CalcFontSz(dt, 12.4f * S, true);
                    DrawUiText(cd, ImVec2(dbgP.x + (availW - dsz.x) * 0.5f, dbgP.y + (dbh - dsz.y) * 0.5f), 12.4f * S, ink, dt, true);
                    ImGui::SetCursorScreenPos(ImVec2(dbgP.x, dbgP.y + dbh + 8.0f * S));
                }
                const ImVec2 ar = ImGui::GetCursorScreenPos();
                const float eh = 44.0f * S;
                ImGui::SetCursorScreenPos(ar);
                ImGui::InvisibleButton("##s_rst", ImVec2(halfW, eh));
                if (IsScrollSafeTap()) {
                    const int kt = cfg.theme_id, kr = cfg.touch_rot_override;
                    const float ka = cfg.ui_alpha;
                    cfg = OverlayConfig{};
                    cfg.menu_open = true; cfg.active_page = 4;
                    cfg.theme_id = kt; cfg.ui_alpha = ka; cfg.touch_rot_override = kr;
                    ApplyStretchScreenState(false, 0);
                    SetToast("All features OFF");
                }
                DrawStudioRect(cd, ar, ImVec2(ar.x + halfW, ar.y + eh), 12.0f * S, cardBg, border, 1.0f, dark, op, false);
                const ImVec2 rsz = CalcFontSz("Turn All Features OFF", 13.2f * S, true);
                DrawUiText(cd, ImVec2(ar.x + (halfW - rsz.x) * 0.5f, ar.y + (eh - rsz.y) * 0.5f), 13.2f * S, ink, "Turn All Features OFF", true);

                const ImVec2 ex0(ar.x + halfW + colGap, ar.y);
                ImGui::SetCursorScreenPos(ex0);
                ImGui::InvisibleButton("##s_exit", ImVec2(halfW, eh));
                if (IsScrollSafeTap()) { g_eng.exit_requested.store(true); g_eng.running.store(false); }
                DrawStudioRect(cd, ex0, ImVec2(ex0.x + halfW, ex0.y + eh), 12.0f * S, WithAlphaU32(IM_COL32(214, 46, 62, 255), op), 0, 0.0f, dark, op, false);
                const ImVec2 esz = CalcFontSz("Exit Overlay Cleanly", 13.2f * S, true);
                DrawUiText(cd, ImVec2(ex0.x + (halfW - esz.x) * 0.5f, ex0.y + (eh - esz.y) * 0.5f), 13.2f * S, IM_COL32(255, 255, 255, 255), "Exit Overlay Cleanly", true);
                ImGui::SetCursorScreenPos(ImVec2(ar.x, ar.y + eh + 14.0f * S));
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void RenderStudioUi(const WorldSnapshot& ws, float sw, float sh) {
    OverlayConfig cfg;
    { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
    const float S = std::clamp(std::min(sw, sh) / 700.0f, 0.72f, 1.42f);
    RenderRadar2D(ws, cfg, sw, sh);
    RenderControlCenter(ws, cfg, sw, sh, S);
    DrawDynamicIsland(cfg, sw, sh, S);
    if (cfg.show_touch_dot) {
        std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
        if (g_eng.touch_active) {
            ImGui::GetForegroundDrawList()->AddCircleFilled(
                ImVec2(g_eng.last_touch_x, g_eng.last_touch_y), 14.0f, IM_COL32(220, 120, 255, 220), 16);
        }
    }
    { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); g_eng.cfg = cfg; }
}

// =========================================================================
// EGL + GLES3 Render Thread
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
    io.MouseDragThreshold = 4.0f;

    ImFontConfig fc; fc.FontDataOwnedByAtlas = false; fc.OversampleH = 2; fc.OversampleV = 1;
    g_eng.body_font  = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::RegularFontData), StudioUI::RegularFontDataSize, 24.0f, &fc);
    g_eng.title_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::HeadingFontData), StudioUI::HeadingFontDataSize, 26.0f, &fc);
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
        io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));

        {
            std::vector<TouchEvent> evs;
            { std::lock_guard<std::mutex> lk(g_eng.touch_mtx); evs.swap(g_eng.touch_queue); }
            for (const auto& ev : evs) { io.AddMousePosEvent(ev.x, ev.y); io.AddMouseButtonEvent(0, ev.down); }
        }

        WorldSnapshot ws; { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); ws = g_eng.snap; }
        OverlayConfig cfg; { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        RenderArenaBreakoutEsp(ws, cfg, static_cast<float>(w), static_cast<float>(h));
        RenderStudioUi(ws, static_cast<float>(w), static_cast<float>(h));
        ImGui::Render();

        glViewport(0, 0, w, h);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        if (g_eng.shot_requested.exchange(false, std::memory_order_acq_rel)) {
            const bool inc = !cfg.streamproof;
            std::vector<uint8_t> flipped;
            if (inc && w > 0 && h > 0 && w <= 4096 && h <= 4096) {
                const size_t rb = static_cast<size_t>(w) * 4u;
                std::vector<uint8_t> raw(rb * static_cast<size_t>(h));
                glFinish();
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
                flipped.resize(raw.size());
                for (int row = 0; row < h; ++row) {
                    std::memcpy(flipped.data() + static_cast<size_t>(row) * rb,
                                raw.data() + static_cast<size_t>(h - 1 - row) * rb, rb);
                }
            }
            std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
            g_eng.shot_w = w; g_eng.shot_h = h; g_eng.shot_include_overlay = inc;
            g_eng.shot_rgba.swap(flipped);
            g_eng.shot_ready = true;
        }
        eglSwapBuffers(dpy, egl_surf);
    }

    const pid_t rec = g_eng.record_pid.exchange(-1);
    if (rec > 0) { kill(rec, SIGINT); int st = 0; waitpid(rec, &st, 0); }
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

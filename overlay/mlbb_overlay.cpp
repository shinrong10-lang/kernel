// Mobile Legends: Bang Bang (64-bit IL2CPP) Stage 4.9j External Display Host Module
// ZERO game hooks — Read-only in PvP; Bot-Match-Only kernel BotTools (1-Hit / God / Gold) + /dev/uinput Retri
// Shares DisplayCompositorHost.java + StudioFonts.h + byte_mem_client.hpp (EGL + GLES3 + Dear ImGui)

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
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
#include <sys/syscall.h>
#include <sys/uio.h>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <condition_variable>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "imgui.h"
#include "imgui_impl_opengl3.h"

#include "StudioFonts.h"
#include "byte_mem_client.hpp"
#include "mlbb_offsets.hpp"

namespace {

namespace mlbb_ext {
    inline constexpr uint64_t kUnityBloodVisible = 0x2B5ULL;
    namespace RoomData {
        inline constexpr uint64_t kUid               = 0x20ULL;
        inline constexpr uint64_t kCamp              = 0x30ULL;
        inline constexpr uint64_t kPos               = 0x34ULL;
        inline constexpr uint64_t kName              = 0x40ULL;
        inline constexpr uint64_t kRobot             = 0x48ULL;
        inline constexpr uint64_t kHeroId            = 0x4CULL;
        inline constexpr uint64_t kZoneId            = 0x60ULL;
        inline constexpr uint64_t kSummonSkillId     = 0x64ULL;
        inline constexpr uint64_t kBanHero           = 0xB0ULL;
        inline constexpr uint64_t kCountry           = 0xD0ULL;
        inline constexpr uint64_t kSquadTag          = 0x100ULL;
        inline constexpr uint64_t kRankLevel         = 0x120ULL;
        inline constexpr uint64_t kElo               = 0x12CULL;
        inline constexpr uint64_t kRoleLevel         = 0x130ULL;
        inline constexpr uint64_t kHeroUseCount      = 0x1C8ULL;
        inline constexpr uint64_t kMythPoint         = 0x1CCULL;
        inline constexpr uint64_t kAIType            = 0x1E0ULL;
        inline constexpr uint64_t kAiName            = 0x1E8ULL;
        inline constexpr uint64_t kWarmBattleAIRobot = 0x2B8ULL;
        inline constexpr uint64_t kFakeRole          = 0x300ULL;
    }
    namespace FightPlayerData {
        inline constexpr uint64_t kAccountId         = 0x10ULL;
        inline constexpr uint64_t kZoneId            = 0x18ULL;
        inline constexpr uint64_t kRankLevel         = 0x1CULL;
        inline constexpr uint64_t kElo               = 0x20ULL;
        inline constexpr uint64_t kHeroId            = 0x28ULL;
        inline constexpr uint64_t kCamp              = 0x4CULL;
        inline constexpr uint64_t kName              = 0x50ULL;
        inline constexpr uint64_t kCountry           = 0x68ULL;
        inline constexpr uint64_t kSquadTag          = 0x100ULL;
        inline constexpr uint64_t kRoleLevel         = 0x124ULL;
        inline constexpr uint64_t kHeroUseCount      = 0x140ULL;
        inline constexpr uint64_t kMythPoint         = 0x144ULL;
        inline constexpr uint64_t kAIType            = 0x150ULL;
    }
}

static constexpr int kConfigVersion = 218;
static inline std::string PathRuntimeOffsets() { return DC_STR("/data/local/tmp/.dc_m_off.dat"); }
static inline std::string PathDebugDump()      { return DC_STR("/data/local/tmp/.dc_m_diag.txt"); }
static inline std::string PathConfigFile()     { return DC_STR("/data/local/tmp/.dc_m_prefs.dat"); }

enum StudioThemeId {
    THEME_STRAWBERRY_SODA = 0,
    THEME_FRIEREN_NIGHT   = 1,
    THEME_FRIEREN_DAWN    = 2,
    THEME_FRIEREN_SKY     = 3,
    THEME_CHRONICLE_AMBER = 4,
    THEME_WINTER_SNOW     = 5,
    THEME_EMERALD_GLADE   = 6,
    THEME_WHITE_SKY       = 7,
    THEME_COUNT           = 8
};

struct RuntimeProfile {
    uint64_t rva_bm_typeinfo     = 0; // Optional pinned RVA in liblogic.so / libcsharp.so
    uint64_t rva_lbm_typeinfo    = 0;
    uint64_t rva_cam_typeinfo    = 0;
    uint64_t static_fields_off   = 0; // 0 = auto-calibrate (0xB8, 0xB0, 0xC0, ...)
    uint64_t cam_matrix_off      = 0; // 0 = auto-probe inside native Unity Camera
    int      cam_matrix_row_maj  = -1; // -1 = auto, 0 = col-major, 1 = row-major
    uint64_t attr_arr_off        = 0; // Optional pinned LogicAttrComp container offset (0 = auto-probe)
    int      attr_mode           = 0; // 0 = auto, 1 = int32[], 2 = obj*[]/int32[][], 3 = Dict<int,int>, 4 = Dict<int,obj*>
    uint32_t attr_sub_off        = 0; // Sub-offset inside AttrItem/int32[] when attr_mode == 2 or 4
    int32_t  attr_scale          = 0; // 0 = auto (1 / 100 / 1000 / 10000)
    bool     loaded_ini          = false;
};

struct OverlayConfig {
    bool  menu_open          = false;
    int   active_page        = 0; // 0=Home, 1=Visuals, 2=Ling, 3=Retri, 4=Room, 5=Bots, 6=Radar, 7=Settings
    int   theme_id           = THEME_STRAWBERRY_SODA;
    float ui_alpha           = 0.97f;
    bool  ui_compact         = true; // Compact retro rows (matches Strawberry Soda style)
    bool  streamproof        = true; // Protected Layer ON by default
    int   pill_mode          = 0;    // 0=Full, 1=Stealth Dot, 2=Ghost Zone
    int   touch_rot_override = -1;   // -1=Auto, 0..3
    bool  show_touch_dot     = false;

    // 3D World ESP (Strict All-OFF on boot)
    bool  esp_enabled        = false;
    bool  esp_enemy_callout  = true;
    bool  esp_enemy_hp       = true;
    bool  esp_enemy_dist     = true;
    bool  esp_snaplines      = false;
    bool  esp_snap_from_self = true;
    bool  esp_offscreen      = true;
    bool  esp_360_ring       = false;
    bool  esp_cooldowns      = true;  // Enemy S1/S2/ULT/Spell live cooldown pills
    bool  esp_jungle_callout = true;
    bool  esp_boss_only      = false;

    // Auto Ling Sword (Tempest of Blades 4-Sword Auto-Dash — Zero Hooks / Zero EVIOCGRAB!)
    bool  ling_enabled       = false; // Master Auto Ling Sword toggle
    bool  ling_auto_dash     = true;  // Automatically S2-dash through active swords when S2 is ready
    bool  ling_show_esp      = true;  // Draw 3D sword markers + numbered 1->2->3->4 dash chain
    bool  ling_only_ling     = true;  // Arm only when playing Ling (heroId == 84); OFF to test on any hero
    bool  ling_geo_fallback  = false; // Optional Ult geometric fallback (OFF: real id=8452 swords verified!)
    bool  ling_trigger_btn   = false; // Optional floating 1-tap SWORD trigger button (manual chain)
    bool  ling_calib_drag    = false; // Draggable purple SKILL 2 calibration ring
    float ling_s2_x_norm     = 0.760f;// Measured MLBB Skill 2 (Defiant Sword) center (2712x1220)
    float ling_s2_y_norm     = 0.694f;
    float ling_btn_x_norm    = 0.560f;// Floating 1-tap SWORD button anchor
    float ling_btn_y_norm    = 0.520f;
    int   ling_drag_px       = 130;   // S2 directional drag radius (px)
    int   ling_dash_delay_ms = 150;    // Minimum delay between S2 dashes (ms)
    float ling_max_range     = 10.0f; // Max S2 reach to a sword (m)
    int   ling_ult_delay_ms  = 1520;  // Ult slam recovery gate (ms)
    float ling_geo_radius    = 3.00f; // Geo fallback: exact MLBB 4-sword radius around landing (m)
    float ling_geo_angle_deg = 0.0f;  // Geo fallback: exact MLBB world 0-deg (+X,+Z,-X,-Z = screen X!)

    // External Room Info (Ported from jni/MLBB_RoomInfo.h — Draft/Loading + Live Battle)
    bool  room_show_badge    = false; // Floating compact top lobby verdict badge (Bots / Humans / WarmRank)

    // 45-Deg Fountain-Basis Minimap Maphack (Works immediately via verified offsets!)
    bool  radar_enabled      = false;
    bool  radar_align_box    = false;
    bool  radar_self_dot     = true;
    bool  radar_show_names   = false;
    bool  radar_show_minions = false;
    bool  radar_flip_axis    = false;
    int   radar_pos_x        = 93;
    int   radar_pos_y        = 0;
    int   radar_box_size     = 381;
    int   radar_icon_size    = 22;
    float radar_map_zoom     = 1.00f;

    // External Auto-Retribution (/dev/uinput Auto-Tap + Visual-Only RETRI!)
    bool  retri_enabled      = false;
    bool  retri_uinput_tap   = true;  // ON = external /dev/uinput auto-tap, OFF = Visual-Only RETRI!
    bool  retri_boss_only    = true;  // Lord / Turtle / Orange / Purple buffs only (ignores Wanderer & small creeps!)
    bool  retri_skip_wanderer= true;  // Always skip Lithowanderer / Gold Crab / Walkie Grass even if Boss-Only is OFF
    bool  retri_enemy_only   = false; // Only Auto-Retri when an enemy hero is contesting
    float retri_enemy_radius = 14.0f; // Enemy contest radius around objective (m)
    bool  retri_humanize     = false; // OFF = ultra-fast 3.5ms tap-release; ON = 20-55ms jitter
    bool  retri_show_banner  = true;  // Big top-center RETRI NOW! alert banner
    bool  retri_calib_drag   = false; // Draggable green target ring over MLBB Retri button
    float retri_btn_x_norm   = 0.634f; // Normalized screen X [0..1] of MLBB Retri skill button
    float retri_btn_y_norm   = 0.896f; // Normalized screen Y [0..1] of MLBB Retri skill button
    float retri_max_range    = 6.8f;  // Base cast range (+1.6m auto hitbox allowance on Lord, +0.8m on Turtle)
    // Counter-Enemy-Skill Retri (1000Hz Sniper Lock + Enemy Cast Reaction + Contest HUD)
    bool  retri_sniper_mode  = true;  // 1000Hz (1ms) dedicated HP lock when Lord/Turtle enters contest range
    bool  retri_contest_hud  = true;  // Live enemy stealer RT/S2/ULT + Skill+Retri danger threshold HUD
    bool  retri_contest_lead = false; // Optional ping-lead ONLY during active enemy contest (OFF by default -> zero 43HP early misfires!)
    int   retri_ping_ms      = 45;    // Network RTT lead (ms) used ONLY when retri_contest_lead is ON + enemy contesting

    // Bot-Match-Only Tools (Strictly locked OFF in PvP — ported from jni/MLBB_BotTools.h)
    bool  bot_one_hit        = false; // 1-Hit Attack Boost (+Phy/Mag Att & Pen via LogicAttrComp)
    int   bot_atk_boost      = 8000;  // Sane lethal default (2000..25000, avoids 0 DMG/Min overflow)
    bool  bot_god_mode       = false; // Invincible (LogicFighter::kCantBeHurt +0x760)
    bool  bot_keep_gold      = false; // Auto keep gold >= 9999 (PlayerData::kGold +0x60)
    bool  bot_allow_warm_rank= false; // Safety lock: OFF by default so Ranked stats aren't polluted

    bool SameAs(const OverlayConfig& o) const {
        return menu_open == o.menu_open && active_page == o.active_page &&
               theme_id == o.theme_id && ui_alpha == o.ui_alpha && ui_compact == o.ui_compact &&
               streamproof == o.streamproof && pill_mode == o.pill_mode &&
               touch_rot_override == o.touch_rot_override && show_touch_dot == o.show_touch_dot &&
               esp_enabled == o.esp_enabled && esp_enemy_callout == o.esp_enemy_callout &&
               esp_enemy_hp == o.esp_enemy_hp && esp_enemy_dist == o.esp_enemy_dist &&
               esp_snaplines == o.esp_snaplines && esp_snap_from_self == o.esp_snap_from_self &&
               esp_offscreen == o.esp_offscreen && esp_360_ring == o.esp_360_ring && esp_cooldowns == o.esp_cooldowns &&
               esp_jungle_callout == o.esp_jungle_callout && esp_boss_only == o.esp_boss_only &&
               ling_enabled == o.ling_enabled && ling_auto_dash == o.ling_auto_dash &&
               ling_show_esp == o.ling_show_esp && ling_only_ling == o.ling_only_ling &&
               ling_geo_fallback == o.ling_geo_fallback && ling_trigger_btn == o.ling_trigger_btn &&
               ling_calib_drag == o.ling_calib_drag && ling_s2_x_norm == o.ling_s2_x_norm &&
               ling_s2_y_norm == o.ling_s2_y_norm && ling_btn_x_norm == o.ling_btn_x_norm &&
               ling_btn_y_norm == o.ling_btn_y_norm && ling_drag_px == o.ling_drag_px &&
               ling_dash_delay_ms == o.ling_dash_delay_ms && ling_max_range == o.ling_max_range &&
               ling_ult_delay_ms == o.ling_ult_delay_ms && ling_geo_radius == o.ling_geo_radius &&
               ling_geo_angle_deg == o.ling_geo_angle_deg && room_show_badge == o.room_show_badge &&
               radar_enabled == o.radar_enabled && radar_align_box == o.radar_align_box &&
               radar_self_dot == o.radar_self_dot && radar_show_names == o.radar_show_names &&
               radar_show_minions == o.radar_show_minions && radar_flip_axis == o.radar_flip_axis &&
               radar_pos_x == o.radar_pos_x && radar_pos_y == o.radar_pos_y &&
               radar_box_size == o.radar_box_size && radar_icon_size == o.radar_icon_size &&
               radar_map_zoom == o.radar_map_zoom && retri_enabled == o.retri_enabled &&
               retri_uinput_tap == o.retri_uinput_tap && retri_boss_only == o.retri_boss_only &&
               retri_skip_wanderer == o.retri_skip_wanderer && retri_enemy_only == o.retri_enemy_only &&
               retri_enemy_radius == o.retri_enemy_radius && retri_humanize == o.retri_humanize &&
               retri_show_banner == o.retri_show_banner && retri_calib_drag == o.retri_calib_drag &&
               retri_btn_x_norm == o.retri_btn_x_norm && retri_btn_y_norm == o.retri_btn_y_norm &&
               retri_max_range == o.retri_max_range && retri_sniper_mode == o.retri_sniper_mode &&
               retri_contest_hud == o.retri_contest_hud && retri_contest_lead == o.retri_contest_lead &&
               retri_ping_ms == o.retri_ping_ms &&
               bot_one_hit == o.bot_one_hit && bot_atk_boost == o.bot_atk_boost &&
               bot_god_mode == o.bot_god_mode && bot_keep_gold == o.bot_keep_gold &&
               bot_allow_warm_rank == o.bot_allow_warm_rank;
    }
};

struct Mat4 {
    float m[16] = {};
};

struct CameraState {
    bool     valid      = false;
    bool     row_major  = false;
    uint64_t native_cam = 0;
    uint64_t mat_off    = 0;
    Mat4     vp{};
};

struct EnemySnap {
    uint64_t    hero_ptr     = 0;
    std::string name;
    char        short_tag[4] = "EN";
    int32_t     hp           = 0;
    int32_t     hp_max       = 1;
    float       hp_pct       = 1.0f;
    float       dist_m       = 0.0f;
    byte_mem::Vec3 world_pos{};
    float       radar_u      = 0.5f;
    float       radar_v      = 0.5f;
    float       cd_s1        = 0.0f;
    float       cd_s2        = 0.0f;
    float       cd_ult       = 0.0f;
    float       cd_spell     = 0.0f;
    bool        has_cd       = false;
    int32_t     spell_id     = 0;
    bool        has_retri    = false;
    int32_t     hero_id      = 0;
};

struct LingSwordSnap {
    uint64_t       ent_ptr        = 0;
    byte_mem::Vec3 world_pos{};
    float          dist_m         = 0.0f;
    int            order          = 0;     // 1..4 optimal traversal rank
    bool           from_mem       = false; // true=real memory sword (8451 live or 8452 latched), false=geo fallback
    bool           from_live_8451 = false; // true=ent_ptr is live LogicEffect* (id==8451) in LSkillComp+0x110
    bool           in_range       = false;
};

struct RoomPlayerSnap {
    uint64_t    uid          = 0;
    uint32_t    zone_id      = 0;
    uint32_t    camp         = 1;
    uint32_t    pos          = 0;
    uint32_t    hero_id      = 0;
    uint32_t    ban_hero_id  = 0;
    int32_t     spell_id     = 0;
    uint32_t    rank_level   = 0;
    uint32_t    myth_point   = 0;
    uint32_t    role_level   = 0;
    uint32_t    elo          = 0;
    uint32_t    hero_matches = 0;
    int32_t     kills        = -1;
    int32_t     deaths       = -1;
    bool        is_bot       = false;
    std::string bot_reason;
    std::string name;
    std::string squad_tag;
    std::string country;
    std::string hero_name;
    std::string ban_hero_name;
    std::string spell_name;
    std::string rank_text;
};

struct RoomInfoSnap {
    bool        has_room     = false;
    bool        is_warm_rank = false;
    int         bot_count    = 0;
    int         human_count  = 0;
    int         ally_bots    = 0;
    int         enemy_bots   = 0;
    uint32_t    self_camp    = 1;
    std::string source_name;
    std::string verdict      = "NO ACTIVE ROOM / LOBBY";
    std::vector<RoomPlayerSnap> players;
};

struct JungleSnap {
    uint64_t    mob_ptr      = 0;
    std::string name;
    int32_t     hp           = 0;
    int32_t     hp_max       = 1;
    float       hp_pct       = 1.0f;
    int32_t     wild_type    = 0;
    float       dist_m       = 0.0f;
    bool        in_range     = false;
    bool        killable_now = false;
    byte_mem::Vec3 world_pos{};
};

struct RadarDotSnap {
    float u       = 0.5f;
    float v       = 0.5f;
    bool  is_boss = false;
};

struct WorldSnapshot {
    int32_t  pid              = -1;
    uint64_t logic_base       = 0;
    uint64_t csharp_base      = 0;
    uint64_t unity_base       = 0;
    uint64_t bm_inst          = 0;
    uint64_t lbm_inst         = 0;
    uint64_t sbc_inst         = 0;
    bool     in_battle        = false;
    uint64_t self_show_ptr    = 0;
    bool     has_self         = false;
    int32_t  local_camp       = 0;
    int32_t  self_level       = 1;
    int32_t  self_spell_id    = 0;
    bool     has_retri_spell  = false;
    byte_mem::Vec3 self_pos{};
    float    self_radar_u     = 0.5f;
    float    self_radar_v     = 0.5f;
    CameraState cam{};

    // Live Auto-Retri telemetry
    int      computed_retri_dmg = 0;
    int      hunt_cache_dmg     = 0;
    int      time_formula_dmg   = 0;
    int      wild_mobs_visible  = 0;
    int      total_mobs_list    = 0;
    int      nearest_mob_hp     = 0;
    float    nearest_mob_dist   = 99.0f;
    bool     retri_alert_now    = false;
    std::string retri_alert_name;
    int      retri_alert_hp     = 0;
    int      retri_tap_count    = 0;
    int      retri_live_dps     = 0;
    bool     retri_sniper_lock  = false;
    bool     retri_enemy_casted = false;
    bool     retri_contest_warn = false;
    bool     retri_contest_rdy  = false;
    std::string retri_contest_txt;
    // Live Auto Ling Sword snapshot
    int32_t     self_hero_id    = 0;
    std::string self_hero_name;
    bool        is_ling_hero    = false;
    bool        ling_s2_ready   = true;
    float       ling_s2_cd      = 0.0f;
    float       ling_ult_cd     = 0.0f;
    int         ling_dash_count = 0;
    std::string ling_source_txt = "STANDBY";
    std::string ling_gate_txt   = "IDLE";
    std::vector<LingSwordSnap> ling_swords;

    // External Room Info snapshot (Draft/Loading + Live Battle)
    RoomInfoSnap room{};
    std::string status_diag     = "WAIT MLBB";
    std::string cam_diag        = "SCAN";
    std::string uinput_diag     = "INIT";

    // Bot-Match-Only Tools live telemetry
    bool     bot_is_bot_match   = false;
    bool     bot_is_warm_rank   = false;
    int      bot_real_players   = 0;
    int      bot_count          = 0;
    int      bot_other_humans   = 0;
    int32_t  bot_current_gold   = 0;
    int      bot_applied_atk    = 0;
    bool     bot_god_active     = false;
    uint64_t bot_self_logic     = 0;
    uint64_t bot_attr_comp      = 0;
    std::string bot_attr_diag   = "IDLE";

    std::vector<EnemySnap>    enemies;
    std::vector<JungleSnap>   jungles;
    std::vector<RadarDotSnap> radar_dots;
};

struct TouchEvent {
    float x = 0.0f;
    float y = 0.0f;
    bool  down = false;
};

struct DragCastTrace {
    int      rot       = 0;
    int      raw0_x    = 0;
    int      raw0_y    = 0;
    int      raw1_x    = 0;
    int      raw1_y    = 0;
    uint32_t user_mask = 0;
    int      hw_slot   = 0;
    int      used_slot = 8;
};

struct LingDashLogEntry {
    int32_t        seq       = 0;
    char           src[10]   = "";
    byte_mem::Vec3 self_pos{};
    byte_mem::Vec3 sword_pos{};
    float          dist_m    = 0.0f;
    float          joy_x     = 0.0f;
    float          joy_y     = 0.0f;
    float          btn_x     = 0.0f;
    float          btn_y     = 0.0f;
    float          drag_px   = 0.0f;
    DragCastTrace  tr{};
    bool           ok        = false;
};

struct TouchScrollState {
    bool   active = false;
    bool   dragging = false;
    bool   suppress_clicks = false;
    bool   slider_locked = false;
    ImVec2 start_pos{0, 0};
    ImVec2 last_pos{0, 0};
    float  velocity = 0.0f;
    int    last_page = -1;
};

struct PanelCalib {
    std::atomic<int> min_x{0};
    std::atomic<int> max_x{1220};
    std::atomic<int> min_y{0};
    std::atomic<int> max_y{2712};
    std::atomic<bool> ready{false};
};

struct EngineState {
    std::atomic<bool> running{false};
    std::atomic<bool> streamproof_flag{true};
    std::atomic<int>  screen_w{2712};
    std::atomic<int>  screen_h{1220};
    std::atomic<int>  display_rot{1};
    std::atomic<int>  touch_rot_override{-1};
    std::atomic<bool> touch_dirty{false};
    std::atomic<bool> cfg_dirty{true};

    // Shared fast camera refresh handle for RenderThread
    std::atomic<int32_t>  live_pid{0};
    std::atomic<uint64_t> live_native_cam{0};
    uint64_t last_cam_session_sig = 0;
    uint32_t cam_rescan_count = 0;
    uint32_t fallback_reject_count = 0;
    std::atomic<uint64_t> live_mat_off{0};
    std::atomic<bool>     live_mat_row_major{false};
    std::atomic<uint32_t> rt_cam_ok{0};
    std::atomic<uint32_t> rt_cam_fail{0};
    std::atomic<uint32_t> rt_batch_pos_ok{0};

    PanelCalib panel;
    std::string dev_path;

    std::mutex win_mtx;
    ANativeWindow* active_win = nullptr;
    ANativeWindow* pending_win = nullptr;
    bool has_pending_win = false;

    std::mutex cfg_mtx;
    OverlayConfig cfg;

    std::mutex snap_mtx;
    WorldSnapshot snap;

    std::atomic<uint32_t> user_slot_mask{0}; // Bitmask of active user fingers on slots 0..7
    std::atomic<int>      last_user_slot{0}; // Last physical MT slot touched by user (0..7)
    std::atomic<int>      hw_cur_slot{0};    // Exact last ABS_MT_SLOT emitted by hardware touchscreen
    std::mutex            input_write_mtx;   // Serializes ALL writes to phys/uinput fd
    std::atomic<bool>     room_refresh_req{false};
    std::mutex touch_mtx;
    std::vector<TouchEvent> touch_queue;
    std::string touch_dev_name = "scanning...";
    bool  touch_active = false;
    float last_touch_x = 0.0f;
    float last_touch_y = 0.0f;

    std::mutex toast_mtx;
    std::string toast_msg;
    std::chrono::steady_clock::time_point toast_until{};

    // GPU Composite Screenshot handshake (matches DisplayCompositorHost.java 1:1)
    std::atomic<bool> shot_requested{false};
    std::mutex shot_mtx;
    bool shot_ready = false;
    int  shot_w = 0;
    int  shot_h = 0;
    bool shot_include_overlay = true;
    std::vector<uint8_t> shot_rgba;

    // Shared driver fd + Manual Seal (NO auto-seal)
    std::atomic<int>  shared_drv_fd{-1};
    std::atomic<bool> seal_hook_req{false};
    std::atomic<bool> hook_sealed{false};
    std::atomic<bool> hook_sealable{false};

    // Control actions
    std::atomic<bool> dump_debug_req{false};
    std::atomic<bool> rescan_req{false};
    std::atomic<bool> test_tap_req{false};
    std::atomic<bool> ling_trigger_req{false}; // Manual 1-tap SWORD trigger or test geo spawn
    std::atomic<bool> ling_test_s2_req{false}; // Test 1 S2 drag dash
    std::atomic<int>  bot_add_gold_req{0};
    std::atomic<bool> bot_reprobe_req{false};

    // Non-blocking Ling S2 cast worker telemetry + Last-8-Dashes Ring Buffer
    std::atomic<int>  ling_dash_total{0};
    std::atomic<bool> ling_cast_busy{false};
    std::atomic<bool> calib_ring_dragging{false}; // True ONLY while finger is actively dragging a calib ring!
    std::atomic<int>  tapper_max_slot{9};
    std::mutex        cast_log_mtx;
    LingDashLogEntry  cast_log[8]{};
    int               cast_log_head  = 0;
    int               cast_log_count = 0;
    std::string       peak_ult_diag;        // Auto-captured at Ult+1.58s while 4 swords are on the ground
    std::string       last_sword_gate_diag; // Exact gate snapshot whenever >=1 sword is alive

    ImFont* body_font = nullptr;
    ImFont* title_font = nullptr;
    TouchScrollState scroll_l{};
    TouchScrollState scroll_r{};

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

static inline bool IsValidUserAddr(uint64_t raw) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL;
}

static inline bool IsValidPtr(uint64_t raw) {
    return IsValidUserAddr(raw) && (byte_mem::Client::UntagUserPtr(raw) & 0x7ULL) == 0ULL;
}

static inline bool IsValidAddr4(uint64_t raw) {
    return IsValidUserAddr(raw) && (byte_mem::Client::UntagUserPtr(raw) & 0x3ULL) == 0ULL;
}

// =========================================================================
// Config & Profile Persistence (Manual Save Only — Zero Auto Disk Writes)
// =========================================================================
static RuntimeProfile LoadRuntimeProfile() {
    RuntimeProfile p{};
    const std::string path = PathRuntimeOffsets();
    std::ifstream ifs(path);
    if (!ifs.is_open()) return p;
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
        if (k == "rva_bm_typeinfo" && uv) { p.rva_bm_typeinfo = uv; applied++; }
        else if (k == "rva_lbm_typeinfo" && uv) { p.rva_lbm_typeinfo = uv; applied++; }
        else if (k == "rva_cam_typeinfo" && uv) { p.rva_cam_typeinfo = uv; applied++; }
        else if (k == "static_fields_off" && uv >= 0x80ULL && uv <= 0x120ULL) { p.static_fields_off = uv; applied++; }
        else if (k == "cam_matrix_off" && uv >= 0x40ULL && uv <= 0x600ULL) { p.cam_matrix_off = uv; applied++; }
        else if (k == "cam_matrix_row_maj") { p.cam_matrix_row_maj = std::atoi(v.c_str()); }
        else if (k == "attr_arr_off" && uv >= 0x10ULL && uv <= 0x400ULL) { p.attr_arr_off = uv; applied++; }
        else if (k == "attr_mode") { p.attr_mode = std::clamp(std::atoi(v.c_str()), 0, 4); applied++; }
        else if (k == "attr_sub_off" && uv <= 0x100ULL) { p.attr_sub_off = static_cast<uint32_t>(uv); }
        else if (k == "attr_scale") { p.attr_scale = std::clamp(std::atoi(v.c_str()), 0, 100000); }
    }
    p.loaded_ini = (applied > 0);
    return p;
}

static void SaveConfigToFile(const OverlayConfig& c) {
    const std::string p_cfg = PathConfigFile();
    FILE* f = std::fopen(p_cfg.c_str(), "w");
    if (!f) { SetToast("Save failed"); return; }
    std::fprintf(f, "cfg_ver=%d\n", kConfigVersion);
    std::fprintf(f, "theme_id=%d\n", c.theme_id);
    std::fprintf(f, "ui_alpha=%.3f\n", c.ui_alpha);
    std::fprintf(f, "ui_compact=%d\n", c.ui_compact ? 1 : 0);
    std::fprintf(f, "protected_layer=%d\n", c.streamproof ? 1 : 0);
    std::fprintf(f, "pill_mode=%d\n", c.pill_mode);
    std::fprintf(f, "touch_rot=%d\n", c.touch_rot_override);
    std::fprintf(f, "esp_enabled=%d\n", c.esp_enabled ? 1 : 0);
    std::fprintf(f, "esp_enemy_callout=%d\n", c.esp_enemy_callout ? 1 : 0);
    std::fprintf(f, "esp_enemy_hp=%d\n", c.esp_enemy_hp ? 1 : 0);
    std::fprintf(f, "esp_enemy_dist=%d\n", c.esp_enemy_dist ? 1 : 0);
    std::fprintf(f, "esp_snaplines=%d\n", c.esp_snaplines ? 1 : 0);
    std::fprintf(f, "esp_snap_from_self=%d\n", c.esp_snap_from_self ? 1 : 0);
    std::fprintf(f, "esp_offscreen=%d\n", c.esp_offscreen ? 1 : 0);
    std::fprintf(f, "esp_360_ring=%d\n", c.esp_360_ring ? 1 : 0);
    std::fprintf(f, "esp_cooldowns=%d\n", c.esp_cooldowns ? 1 : 0);
    std::fprintf(f, "ling_enabled=%d\n", c.ling_enabled ? 1 : 0);
    std::fprintf(f, "ling_auto_dash=%d\n", c.ling_auto_dash ? 1 : 0);
    std::fprintf(f, "ling_show_esp=%d\n", c.ling_show_esp ? 1 : 0);
    std::fprintf(f, "ling_only_ling=%d\n", c.ling_only_ling ? 1 : 0);
    std::fprintf(f, "ling_geo_fallback=%d\n", c.ling_geo_fallback ? 1 : 0);
    std::fprintf(f, "ling_trigger_btn=%d\n", c.ling_trigger_btn ? 1 : 0);
    std::fprintf(f, "ling_s2_x_norm=%.4f\n", c.ling_s2_x_norm);
    std::fprintf(f, "ling_s2_y_norm=%.4f\n", c.ling_s2_y_norm);
    std::fprintf(f, "ling_btn_x_norm=%.4f\n", c.ling_btn_x_norm);
    std::fprintf(f, "ling_btn_y_norm=%.4f\n", c.ling_btn_y_norm);
    std::fprintf(f, "ling_drag_px=%d\n", c.ling_drag_px);
    std::fprintf(f, "ling_dash_delay_ms=%d\n", c.ling_dash_delay_ms);
    std::fprintf(f, "ling_max_range=%.2f\n", c.ling_max_range);
    std::fprintf(f, "ling_ult_delay_ms=%d\n", c.ling_ult_delay_ms);
    std::fprintf(f, "ling_geo_radius=%.2f\n", c.ling_geo_radius);
    std::fprintf(f, "ling_geo_angle_deg=%.1f\n", c.ling_geo_angle_deg);
    std::fprintf(f, "room_show_badge=%d\n", c.room_show_badge ? 1 : 0);
    std::fprintf(f, "esp_jungle_callout=%d\n", c.esp_jungle_callout ? 1 : 0);
    std::fprintf(f, "esp_boss_only=%d\n", c.esp_boss_only ? 1 : 0);
    std::fprintf(f, "radar_enabled=%d\n", c.radar_enabled ? 1 : 0);
    std::fprintf(f, "radar_align_box=%d\n", c.radar_align_box ? 1 : 0);
    std::fprintf(f, "radar_self_dot=%d\n", c.radar_self_dot ? 1 : 0);
    std::fprintf(f, "radar_show_names=%d\n", c.radar_show_names ? 1 : 0);
    std::fprintf(f, "radar_show_minions=%d\n", c.radar_show_minions ? 1 : 0);
    std::fprintf(f, "radar_flip_axis=%d\n", c.radar_flip_axis ? 1 : 0);
    std::fprintf(f, "radar_pos_x=%d\n", c.radar_pos_x);
    std::fprintf(f, "radar_pos_y=%d\n", c.radar_pos_y);
    std::fprintf(f, "radar_box_size=%d\n", c.radar_box_size);
    std::fprintf(f, "radar_icon_size=%d\n", c.radar_icon_size);
    std::fprintf(f, "radar_map_zoom=%.3f\n", c.radar_map_zoom);
    std::fprintf(f, "retri_enabled=%d\n", c.retri_enabled ? 1 : 0);
    std::fprintf(f, "retri_uinput_tap=%d\n", c.retri_uinput_tap ? 1 : 0);
    std::fprintf(f, "retri_boss_only=%d\n", c.retri_boss_only ? 1 : 0);
    std::fprintf(f, "retri_enemy_only=%d\n", c.retri_enemy_only ? 1 : 0);
    std::fprintf(f, "retri_enemy_radius=%.2f\n", c.retri_enemy_radius);
    std::fprintf(f, "retri_humanize=%d\n", c.retri_humanize ? 1 : 0);
    std::fprintf(f, "retri_show_banner=%d\n", c.retri_show_banner ? 1 : 0);
    std::fprintf(f, "retri_btn_x_norm=%.4f\n", c.retri_btn_x_norm);
    std::fprintf(f, "retri_btn_y_norm=%.4f\n", c.retri_btn_y_norm);
    std::fprintf(f, "retri_max_range=%.2f\n", c.retri_max_range);
    std::fprintf(f, "retri_skip_wanderer=%d\n", c.retri_skip_wanderer ? 1 : 0);
    std::fprintf(f, "retri_sniper_mode=%d\n", c.retri_sniper_mode ? 1 : 0);
    std::fprintf(f, "retri_contest_hud=%d\n", c.retri_contest_hud ? 1 : 0);
    std::fprintf(f, "retri_contest_lead=%d\n", c.retri_contest_lead ? 1 : 0);
    std::fprintf(f, "retri_ping_ms=%d\n", c.retri_ping_ms);
    std::fprintf(f, "bot_atk_boost=%d\n", c.bot_atk_boost);
    std::fprintf(f, "bot_allow_warm_rank=%d\n", c.bot_allow_warm_rank ? 1 : 0);
    std::fclose(f);
    SetToast("Config saved");
}

static void LoadConfigFromFile(OverlayConfig& c) {
    const std::string p_cfg = PathConfigFile();
    std::ifstream ifs(p_cfg);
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
    if (ver < 201 || ver > kConfigVersion) return;
    for (const auto& kv : kvs) {
        const std::string& k = kv.first;
        const int iv = std::atoi(kv.second.c_str());
        const float fv = static_cast<float>(std::atof(kv.second.c_str()));
        if (k == "theme_id" && ver >= 211) c.theme_id = std::clamp(iv, 0, THEME_COUNT - 1);
        else if (k == "ui_alpha") c.ui_alpha = std::clamp(fv, 0.55f, 1.0f);
        else if (k == "ui_compact") c.ui_compact = (iv != 0);
        else if (k == "protected_layer") c.streamproof = (iv != 0);
        else if (k == "pill_mode") c.pill_mode = std::clamp(iv, 0, 2);
        else if (k == "touch_rot") c.touch_rot_override = std::clamp(iv, -1, 3);
        else if (k == "esp_enabled") c.esp_enabled = (iv != 0);
        else if (k == "esp_enemy_callout") c.esp_enemy_callout = (iv != 0);
        else if (k == "esp_enemy_hp") c.esp_enemy_hp = (iv != 0);
        else if (k == "esp_enemy_dist") c.esp_enemy_dist = (iv != 0);
        else if (k == "esp_snaplines") c.esp_snaplines = (iv != 0);
        else if (k == "esp_snap_from_self") c.esp_snap_from_self = (iv != 0);
        else if (k == "esp_offscreen") c.esp_offscreen = (iv != 0);
        else if (k == "esp_360_ring") c.esp_360_ring = (iv != 0);
        else if (k == "esp_cooldowns") c.esp_cooldowns = (iv != 0);
        else if (k == "ling_enabled") c.ling_enabled = (iv != 0);
        else if (k == "ling_auto_dash") c.ling_auto_dash = (iv != 0);
        else if (k == "ling_show_esp") c.ling_show_esp = (iv != 0);
        else if (k == "ling_only_ling") c.ling_only_ling = (iv != 0);
        else if (k == "ling_geo_fallback" && ver >= 216) c.ling_geo_fallback = (iv != 0);
        else if (k == "ling_trigger_btn") c.ling_trigger_btn = (iv != 0);
        else if (k == "ling_s2_x_norm" && ver >= 212) c.ling_s2_x_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "ling_s2_y_norm" && ver >= 212) c.ling_s2_y_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "ling_btn_x_norm") c.ling_btn_x_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "ling_btn_y_norm") c.ling_btn_y_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "ling_drag_px" && ver >= 216) c.ling_drag_px = std::clamp(iv, 90, 180);
        else if (k == "ling_dash_delay_ms" && ver >= 218) c.ling_dash_delay_ms = std::clamp(iv, 120, 350);
        else if (k == "ling_max_range" && ver >= 216) c.ling_max_range = std::clamp(fv, 5.5f, 11.5f);
        else if (k == "ling_ult_delay_ms" && ver >= 211) c.ling_ult_delay_ms = std::clamp(iv, 1000, 2200);
        else if (k == "ling_geo_radius" && ver >= 211) c.ling_geo_radius = std::clamp(fv, 2.8f, 5.5f);
        else if (k == "ling_geo_angle_deg" && ver >= 211) c.ling_geo_angle_deg = std::clamp(fv, 0.0f, 90.0f);
        else if (k == "room_show_badge") c.room_show_badge = (iv != 0);
        else if (k == "esp_jungle_callout") c.esp_jungle_callout = (iv != 0);
        else if (k == "esp_boss_only") c.esp_boss_only = (iv != 0);
        else if (k == "radar_enabled") c.radar_enabled = (iv != 0);
        else if (k == "radar_align_box") c.radar_align_box = (iv != 0);
        else if (k == "radar_self_dot") c.radar_self_dot = (iv != 0);
        else if (k == "radar_show_names") c.radar_show_names = (iv != 0);
        else if (k == "radar_show_minions") c.radar_show_minions = (iv != 0);
        else if (k == "radar_flip_axis") c.radar_flip_axis = (iv != 0);
        else if (k == "radar_pos_x") c.radar_pos_x = std::clamp(iv, -40, 600);
        else if (k == "radar_pos_y") c.radar_pos_y = std::clamp(iv, -40, 400);
        else if (k == "radar_box_size") c.radar_box_size = std::clamp(iv, 80, 600);
        else if (k == "radar_icon_size") c.radar_icon_size = std::clamp(iv, 10, 40);
        else if (k == "radar_map_zoom") c.radar_map_zoom = std::clamp(fv, 0.60f, 1.60f);
        else if (k == "retri_enabled") c.retri_enabled = (iv != 0);
        else if (k == "retri_uinput_tap") c.retri_uinput_tap = (iv != 0);
        else if (k == "retri_boss_only") c.retri_boss_only = (iv != 0);
        else if (k == "retri_enemy_only") c.retri_enemy_only = (iv != 0);
        else if (k == "retri_enemy_radius") c.retri_enemy_radius = std::clamp(fv, 4.0f, 30.0f);
        else if (k == "retri_humanize") c.retri_humanize = (iv != 0);
        else if (k == "retri_show_banner") c.retri_show_banner = (iv != 0);
        else if (k == "retri_btn_x_norm") c.retri_btn_x_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "retri_btn_y_norm") c.retri_btn_y_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "retri_max_range") c.retri_max_range = std::clamp(fv, 3.5f, 10.5f);
        else if (k == "retri_skip_wanderer") c.retri_skip_wanderer = (iv != 0);
        else if (k == "retri_sniper_mode") c.retri_sniper_mode = (iv != 0);
        else if (k == "retri_contest_hud") c.retri_contest_hud = (iv != 0);
        else if (k == "retri_contest_lead") c.retri_contest_lead = (iv != 0);
        else if (k == "retri_ping_ms") c.retri_ping_ms = std::clamp(iv, 0, 180);
        else if (k == "bot_atk_boost") c.bot_atk_boost = std::clamp(iv, 2000, 25000);
        else if (k == "bot_allow_warm_rank") c.bot_allow_warm_rank = (iv != 0);
    }
    c.menu_open = false;
    c.retri_calib_drag = false;
    c.ling_calib_drag = false;
    // Safety-first: never auto-arm memory-write bot tools on cold boot
    c.bot_one_hit = false;
    c.bot_god_mode = false;
    c.bot_keep_gold = false;
}

// =========================================================================
// External /dev/uinput Touch Tapper (Zero Game Writes / Zero Hooks)
// =========================================================================
class UinputTapper {
public:
    ~UinputTapper() { Close(); }

    bool EnsureOpen() {
        std::lock_guard<std::mutex> olk(open_mtx_);
        if (fd_ >= 0) return true;
        if (failed_once_) return false;

        const std::string p1 = DC_STR("/dev/uinput");
        const std::string p2 = DC_STR("/dev/input/uinput");
        int fd = ::open(p1.c_str(), O_WRONLY | O_NONBLOCK);
        if (fd < 0) fd = ::open(p2.c_str(), O_WRONLY | O_NONBLOCK);
        if (fd < 0) {
            failed_once_ = true;
            status_ = "NO UINPUT (VISUAL ONLY)";
            return false;
        }

        const int min_x = g_eng.panel.min_x.load(std::memory_order_relaxed);
        const int max_x = std::max(min_x + 100, g_eng.panel.max_x.load(std::memory_order_relaxed));
        const int min_y = g_eng.panel.min_y.load(std::memory_order_relaxed);
        const int max_y = std::max(min_y + 100, g_eng.panel.max_y.load(std::memory_order_relaxed));
        {
            int px0 = 0, px1 = 0, py0 = 0, py1 = 0, pmax_slot = 9;
            const int pfd = OpenPhysTouchWrite(px0, px1, py0, py1, pmax_slot);
            if (pfd >= 0) {
                ::close(fd);
                fd_ = pfd; is_phys_ = true;
                min_x_ = px0; max_x_ = px1; min_y_ = py0; max_y_ = py1;
                max_slot_ = std::clamp(pmax_slot, 1, 15);
                g_eng.tapper_max_slot.store(max_slot_, std::memory_order_relaxed);
                status_ = "PHYS-MT READY";
                return true;
            }
        }

        auto fail = [&](const char* why) -> bool {
            ::close(fd);
            failed_once_ = true;
            status_ = why;
            return false;
        };

        if (ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0 ||
            ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 ||
            ioctl(fd, UI_SET_EVBIT, EV_ABS) < 0 ||
            ioctl(fd, UI_SET_KEYBIT, BTN_TOUCH) < 0 ||
            ioctl(fd, UI_SET_PROPBIT, INPUT_PROP_DIRECT) < 0) {
            return fail("UINPUT IOCTL ERR");
        }

        const int abs_codes[] = {
            ABS_MT_SLOT, ABS_MT_TRACKING_ID, ABS_MT_POSITION_X, ABS_MT_POSITION_Y,
            ABS_MT_TOUCH_MAJOR, ABS_MT_PRESSURE, ABS_X, ABS_Y
        };
        for (int code : abs_codes) {
            if (ioctl(fd, UI_SET_ABSBIT, code) < 0) return fail("UINPUT ABS ERR");
        }

        struct uinput_user_dev udev{};
        const std::string dev_nm = DC_STR("virtual_touch_input");
        std::snprintf(udev.name, UINPUT_MAX_NAME_SIZE, "%s", dev_nm.c_str());
        udev.id.bustype = BUS_VIRTUAL;
        udev.id.vendor  = 0x18D1;
        udev.id.product = 0x4EE7;
        udev.id.version = 1;

        udev.absmin[ABS_MT_SLOT]        = 0;     udev.absmax[ABS_MT_SLOT]        = 9;
        udev.absmin[ABS_MT_TRACKING_ID] = 0;     udev.absmax[ABS_MT_TRACKING_ID] = 65535;
        udev.absmin[ABS_MT_POSITION_X]  = min_x; udev.absmax[ABS_MT_POSITION_X]  = max_x;
        udev.absmin[ABS_MT_POSITION_Y]  = min_y; udev.absmax[ABS_MT_POSITION_Y]  = max_y;
        udev.absmin[ABS_MT_TOUCH_MAJOR] = 0;     udev.absmax[ABS_MT_TOUCH_MAJOR] = 100;
        udev.absmin[ABS_MT_PRESSURE]    = 0;     udev.absmax[ABS_MT_PRESSURE]    = 255;
        udev.absmin[ABS_X]              = min_x; udev.absmax[ABS_X]              = max_x;
        udev.absmin[ABS_Y]              = min_y; udev.absmax[ABS_Y]              = max_y;

        if (::write(fd, &udev, sizeof(udev)) != static_cast<ssize_t>(sizeof(udev))) {
            return fail("UINPUT WRITE ERR");
        }
        if (ioctl(fd, UI_DEV_CREATE) < 0) {
            return fail("UINPUT CREATE ERR");
        }

        fd_ = fd;
        min_x_ = min_x; max_x_ = max_x;
        min_y_ = min_y; max_y_ = max_y;
        status_ = "UINPUT READY";
        return true;
    }

    bool is_phys_ = false;
    static int OpenPhysTouchWrite(int& mn_x, int& mx_x, int& mn_y, int& mx_y, int& out_max_slot) {
        const std::string in_dir = DC_STR("/dev/input");
        DIR* dir = opendir(in_dir.c_str());
        if (!dir) return -1;
        int best = -1, best_area = 0;
        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (std::strncmp(ent->d_name, "event", 5) != 0) continue;
            std::string path = in_dir + "/" + ent->d_name;
            int fd = ::open(path.c_str(), O_RDWR | O_NONBLOCK);
            if (fd < 0) continue;
            char nm[128] = {};
            ioctl(fd, EVIOCGNAME(sizeof(nm) - 1), nm);
            if (std::strstr(nm, "virtual_touch_input") != nullptr) { ::close(fd); continue; }
            unsigned long ab[(ABS_MAX + 63) / 64] = {};
            if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(ab)), ab) >= 0) {
                auto has = [&](int c) { return (ab[c / 64] & (1UL << (c % 64))) != 0UL; };
                if (has(ABS_MT_POSITION_X) && has(ABS_MT_POSITION_Y)) {
                    struct input_absinfo ax{}, ay{};
                    if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) == 0 &&
                        ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) == 0 &&
                        ax.maximum > ax.minimum + 100 && ay.maximum > ay.minimum + 100) {
                        const int area = (ax.maximum - ax.minimum) + (ay.maximum - ay.minimum);
                        if (area > best_area) {
                            if (best >= 0) ::close(best);
                            best = fd; best_area = area;
                            mn_x = ax.minimum; mx_x = ax.maximum; mn_y = ay.minimum; mx_y = ay.maximum;
                            struct input_absinfo aslot{};
                            out_max_slot = (ioctl(fd, EVIOCGABS(ABS_MT_SLOT), &aslot) == 0 && aslot.maximum >= 1) ? aslot.maximum : 9;
                            continue;
                        }
                    }
                }
            }
            ::close(fd);
        }
        closedir(dir);
        return best;
    }
    void Close() {
        std::lock_guard<std::mutex> olk(open_mtx_);
        if (fd_ >= 0) {
            if (!is_phys_) ioctl(fd_, UI_DEV_DESTROY);
            ::close(fd_);
            fd_ = -1;
            is_phys_ = false;
        }
    }

    // Converts screen normalized (nx_scr, ny_scr) back to physical panel raw (rx, ry)
    // using the exact inverse of TouchThreadMain's display rotation transform!
    bool TapScreenNormalized(float sx_norm, float sy_norm, bool fast_mode = false, int mt_slot = 9) {
        if (!EnsureOpen()) return false;
        const float ux = std::clamp(sx_norm, 0.02f, 0.98f);
        const float uy = std::clamp(sy_norm, 0.02f, 0.98f);

        int rot = g_eng.display_rot.load(std::memory_order_relaxed);
        const int rot_ov = g_eng.touch_rot_override.load(std::memory_order_relaxed);
        if (rot_ov >= 0 && rot_ov <= 3) rot = rot_ov;

        float nx = ux, ny = uy;
        if (rot == 1)      { nx = 1.0f - uy; ny = ux; }
        else if (rot == 2) { nx = 1.0f - ux; ny = 1.0f - uy; }
        else if (rot == 3) { nx = uy;        ny = 1.0f - ux; }

        // Tiny +-2px micro-offset so successive taps don't hit an identical static integer coordinate
        const int jx = (std::rand() % 5) - 2;
        const int jy = (std::rand() % 5) - 2;
        const int rx = std::clamp(min_x_ + static_cast<int>(std::lround(nx * static_cast<float>(max_x_ - min_x_))) + jx, min_x_, max_x_);
        const int ry = std::clamp(min_y_ + static_cast<int>(std::lround(ny * static_cast<float>(max_y_ - min_y_))) + jy, min_y_, max_y_);

        const int tid = NextTrackId();

        const int out_fd = fd_;
        const bool shared_mt = is_phys_;
        const int slot = shared_mt ? std::clamp(mt_slot, 0, max_slot_) : 0;

        auto write_pkt = [&](const struct input_event* arr, int count) -> bool {
            std::lock_guard<std::mutex> lk(g_eng.input_write_mtx);
            return ::write(out_fd, arr, static_cast<size_t>(count) * sizeof(struct input_event)) > 0;
        };

        // Atomic single-write DOWN packet (restores hw_cur_slot so left joystick slot 0 is NEVER hijacked!)
        struct input_event evs[14]{};
        int n = 0;
        auto push_ev = [&](uint16_t t, uint16_t c, int32_t v) {
            evs[n].type = t; evs[n].code = c; evs[n].value = v; ++n;
        };
        const bool udown = shared_mt && (QueryPhysUserMask() != 0U);
        const int hw_slot0 = std::clamp(g_eng.hw_cur_slot.load(std::memory_order_relaxed), 0, 7);
        push_ev(EV_ABS, ABS_MT_SLOT, slot);
        push_ev(EV_ABS, ABS_MT_TRACKING_ID, tid);
        push_ev(EV_ABS, ABS_MT_POSITION_X, rx);
        push_ev(EV_ABS, ABS_MT_POSITION_Y, ry);
        push_ev(EV_ABS, ABS_MT_TOUCH_MAJOR, 20);
        push_ev(EV_ABS, ABS_MT_PRESSURE, 110);
        if (!udown) {
            push_ev(EV_ABS, ABS_X, rx);
            push_ev(EV_ABS, ABS_Y, ry);
            push_ev(EV_KEY, BTN_TOUCH, 1);
        }
        if (is_phys_) push_ev(EV_ABS, ABS_MT_SLOT, hw_slot0);
        push_ev(EV_SYN, SYN_REPORT, 0);
        if (!write_pkt(evs, n)) return false;

        // 15-19ms frame-safe hold so Unity/NGUI ALWAYS registers DOWN + UP across a 60Hz/90Hz/120Hz tick!
        const useconds_t hold_us = fast_mode
            ? static_cast<useconds_t>(15000 + (std::rand() % 4000))
            : static_cast<useconds_t>(22000 + (std::rand() % 14000));
        ::usleep(hold_us);

        // Atomic single-write UP packet (preserves active user fingers on slots 0..7!)
        const bool sdown = shared_mt && (QueryPhysUserMask() != 0U);
        const int hw_slot1 = std::clamp(g_eng.hw_cur_slot.load(std::memory_order_relaxed), 0, 7);
        n = 0;
        std::memset(evs, 0, sizeof(evs));
        push_ev(EV_ABS, ABS_MT_SLOT, slot);
        push_ev(EV_ABS, ABS_MT_TRACKING_ID, -1);
        if (!sdown) push_ev(EV_KEY, BTN_TOUCH, 0);
        if (is_phys_) push_ev(EV_ABS, ABS_MT_SLOT, hw_slot1);
        push_ev(EV_SYN, SYN_REPORT, 0);
        return write_pkt(evs, n);
    }

    // Smooth atomic directional drag-cast for MLBB skillshots (Press -> 4-step drag -> Release)
    bool DragCastNormalized(float btn_x_norm, float btn_y_norm,
                            float dir_sx, float dir_sy, float drag_px, int mt_slot = 8,
                            DragCastTrace* out_trace = nullptr, bool fast_ling = false) {
        if (!EnsureOpen()) return false;
        const float sw = static_cast<float>(std::max(1, g_eng.screen_w.load(std::memory_order_relaxed)));
        const float sh = static_cast<float>(std::max(1, g_eng.screen_h.load(std::memory_order_relaxed)));
        const float dlen = std::hypot(dir_sx, dir_sy);
        if (!std::isfinite(dlen) || dlen < 1e-4f) return false;
        const float ux_dir = dir_sx / dlen;
        const float uy_dir = dir_sy / dlen;

        int rot = g_eng.display_rot.load(std::memory_order_relaxed);
        const int rot_ov = g_eng.touch_rot_override.load(std::memory_order_relaxed);
        if (rot_ov >= 0 && rot_ov <= 3) rot = rot_ov;

        auto scr_to_raw = [&](float sx_n, float sy_n, int& out_rx, int& out_ry) {
            const float sx = std::clamp(sx_n, 0.02f, 0.98f);
            const float sy = std::clamp(sy_n, 0.02f, 0.98f);
            float nx = sx, ny = sy;
            if (rot == 1)      { nx = 1.0f - sy; ny = sx; }
            else if (rot == 2) { nx = 1.0f - sx; ny = 1.0f - sy; }
            else if (rot == 3) { nx = sy;        ny = 1.0f - sx; }
            out_rx = std::clamp(min_x_ + static_cast<int>(std::lround(nx * static_cast<float>(max_x_ - min_x_))), min_x_, max_x_);
            out_ry = std::clamp(min_y_ + static_cast<int>(std::lround(ny * static_cast<float>(max_y_ - min_y_))), min_y_, max_y_);
        };

        const int out_fd = fd_;
        const bool shared_mt = is_phys_;
        const int slot = shared_mt ? std::clamp(mt_slot, 0, max_slot_) : 0;

        auto write_pkt = [&](const struct input_event* arr, int count) -> bool {
            std::lock_guard<std::mutex> lk(g_eng.input_write_mtx);
            return ::write(out_fd, arr, static_cast<size_t>(count) * sizeof(struct input_event)) > 0;
        };

        const int tid = NextTrackId();

        int rx0 = 0, ry0 = 0;
        scr_to_raw(btn_x_norm, btn_y_norm, rx0, ry0);

        struct input_event evs[14]{};
        int n = 0;
        auto push_ev = [&](uint16_t t, uint16_t c, int32_t v) {
            evs[n].type = t; evs[n].code = c; evs[n].value = v; ++n;
        };

        // 1. Atomic DOWN on calibrated skill button (refresh live kernel MT slot mask via EVIOCGMTSLOTS!)
        const uint32_t umask0 = QueryPhysUserMask();
        const bool udown0 = shared_mt && (umask0 != 0U);
        const int hw_s0 = std::clamp(g_eng.hw_cur_slot.load(std::memory_order_relaxed), 0, 7);
        if (out_trace) {
            out_trace->rot = rot;
            out_trace->raw0_x = rx0; out_trace->raw0_y = ry0;
            out_trace->raw1_x = rx0; out_trace->raw1_y = ry0;
            out_trace->user_mask = umask0;
            out_trace->hw_slot = hw_s0;
            out_trace->used_slot = slot;
        }
        push_ev(EV_ABS, ABS_MT_SLOT, slot);
        push_ev(EV_ABS, ABS_MT_TRACKING_ID, tid);
        push_ev(EV_ABS, ABS_MT_POSITION_X, rx0);
        push_ev(EV_ABS, ABS_MT_POSITION_Y, ry0);
        push_ev(EV_ABS, ABS_MT_TOUCH_MAJOR, 22);
        push_ev(EV_ABS, ABS_MT_PRESSURE, 115);
        if (!udown0) {
            push_ev(EV_ABS, ABS_X, rx0);
            push_ev(EV_ABS, ABS_Y, ry0);
            push_ev(EV_KEY, BTN_TOUCH, 1);
        }
        if (is_phys_) push_ev(EV_ABS, ABS_MT_SLOT, hw_s0);
        push_ev(EV_SYN, SYN_REPORT, 0);
        if (!write_pkt(evs, n)) return false;

        ::usleep(fast_ling ? 16000 : 18000);

        // Enforce >= 95px drag radius to cleanly exit MLBB's ~50px skill-joystick deadzone on high-DPI screens,
        // while clamping upward drags so DragCast NEVER enters MLBB's top-right X Cancel circle (y < 0.33)!
        float eff_drag = std::clamp(drag_px, 95.0f, 180.0f);
        if (uy_dir < -0.15f) {
            const float max_up = std::max(85.0f, (btn_y_norm * sh) - (0.33f * sh));
            eff_drag = std::min(eff_drag, max_up / (-uy_dir));
        }

        // 2. Smooth directional drag outward along exact isotropic aim vector (55ms fast_ling = 3+ Unity frames @60Hz!)
        const float dx_norm = (ux_dir * eff_drag) / sw;
        const float dy_norm = (uy_dir * eff_drag) / sh;
        const float steps_fast[3] = { 0.45f, 0.80f, 1.00f };
        const float steps_norm[4] = { 0.30f, 0.62f, 0.88f, 1.00f };
        const float* sp = fast_ling ? steps_fast : steps_norm;
        const int    sc = fast_ling ? 3 : 4;
        for (int si = 0; si < sc; ++si) {
            const float t = sp[si];
            int rxt = 0, ryt = 0;
            scr_to_raw(btn_x_norm + dx_norm * t, btn_y_norm + dy_norm * t, rxt, ryt);
            if (out_trace) { out_trace->raw1_x = rxt; out_trace->raw1_y = ryt; }
            n = 0; std::memset(evs, 0, sizeof(evs));
            push_ev(EV_ABS, ABS_MT_SLOT, slot);
            push_ev(EV_ABS, ABS_MT_POSITION_X, rxt);
            push_ev(EV_ABS, ABS_MT_POSITION_Y, ryt);
            if (is_phys_) push_ev(EV_ABS, ABS_MT_SLOT, std::clamp(g_eng.hw_cur_slot.load(std::memory_order_relaxed), 0, 7));
            push_ev(EV_SYN, SYN_REPORT, 0);
            write_pkt(evs, n);
            ::usleep(fast_ling ? 9000 : 10000);
        }
        ::usleep(fast_ling ? 12000 : 14000);

        // 3. Atomic UP (fires skillshot!)
        const bool sdown = shared_mt && (QueryPhysUserMask() != 0U);
        n = 0; std::memset(evs, 0, sizeof(evs));
        push_ev(EV_ABS, ABS_MT_SLOT, slot);
        push_ev(EV_ABS, ABS_MT_TRACKING_ID, -1);
        if (!sdown) push_ev(EV_KEY, BTN_TOUCH, 0);
        if (is_phys_) push_ev(EV_ABS, ABS_MT_SLOT, std::clamp(g_eng.hw_cur_slot.load(std::memory_order_relaxed), 0, 7));
        push_ev(EV_SYN, SYN_REPORT, 0);
        return write_pkt(evs, n);
    }

    std::string Status() const {
        std::lock_guard<std::mutex> olk(open_mtx_);
        return status_;
    }

private:
    uint32_t QueryPhysUserMask() const {
        if (!is_phys_ || fd_ < 0) return g_eng.user_slot_mask.load(std::memory_order_acquire);
        struct { uint32_t code; int32_t values[8]; } req{};
        req.code = ABS_MT_TRACKING_ID;
        if (ioctl(fd_, EVIOCGMTSLOTS(sizeof(req)), &req) == 0) {
            uint32_t m = 0;
            for (int i = 0; i < 8; ++i) {
                if (req.values[i] >= 0) m |= (1U << i);
            }
            g_eng.user_slot_mask.store(m, std::memory_order_release);
            return m;
        }
        return g_eng.user_slot_mask.load(std::memory_order_acquire);
    }

    int NextTrackId() {
        int v = track_id_.fetch_add(1, std::memory_order_relaxed) + 1;
        if (v > 60000) {
            track_id_.store(100, std::memory_order_relaxed);
            v = 100;
        }
        return v;
    }

    mutable std::mutex open_mtx_;
    int fd_ = -1;
    bool failed_once_ = false;
    int min_x_ = 0, max_x_ = 1220;
    int min_y_ = 0, max_y_ = 2712;
    int max_slot_ = 9;
    std::atomic<int> track_id_{100};
    std::string status_ = "STANDBY";
};

// =========================================================================
// 100% Read-Only Multi-Touch Reader (Zero EVIOCGRAB — Zero Touch Interference!)
// =========================================================================
static int OpenTouchscreenDevice(int& out_min_x, int& out_max_x,
                                 int& out_min_y, int& out_max_y,
                                 std::string& out_name) {
    const std::string in_dir = DC_STR("/dev/input");
    DIR* dir = opendir(in_dir.c_str());
    if (!dir) return -1;
    int best_fd = -1, best_area = 0;
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        if (std::strncmp(ent->d_name, "event", 5) != 0) continue;
        std::string path = in_dir + "/" + ent->d_name;
        int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        char nm[128] = "touchscreen";
        ioctl(fd, EVIOCGNAME(sizeof(nm) - 1), nm);
        if (std::strstr(nm, "virtual_touch_input") != nullptr) { close(fd); continue; }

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

    g_eng.panel.min_x.store(min_x, std::memory_order_relaxed);
    g_eng.panel.max_x.store(max_x, std::memory_order_relaxed);
    g_eng.panel.min_y.store(min_y, std::memory_order_relaxed);
    g_eng.panel.max_y.store(max_y, std::memory_order_relaxed);
    g_eng.panel.ready.store(true, std::memory_order_release);

    struct SlotTrack { bool down = false; bool just_down = false; bool dirty = false; int rx = 0; int ry = 0; };
    SlotTrack slots[8]{};
    int cur_slot = 0, ui_slot = -1;
    uint32_t slot_mask = 0;

    while (g_eng.running.load(std::memory_order_relaxed)) {
        struct pollfd pfd{ fd, POLLIN, 0 };
        if (poll(&pfd, 1, 45) <= 0) continue;
        struct input_event evs[64];
        const ssize_t n = read(fd, evs, sizeof(evs));
        if (n <= 0) continue;
        const size_t cnt = static_cast<size_t>(n) / sizeof(struct input_event);
        const float sw = static_cast<float>(std::max(1, g_eng.screen_w.load(std::memory_order_relaxed)));
        const float sh = static_cast<float>(std::max(1, g_eng.screen_h.load(std::memory_order_relaxed)));
        int rot = g_eng.display_rot.load(std::memory_order_relaxed);
        const int rot_ov = g_eng.touch_rot_override.load(std::memory_order_relaxed);
        if (rot_ov >= 0 && rot_ov <= 3) rot = rot_ov;

        for (size_t i = 0; i < cnt; ++i) {
            const auto& e = evs[i];
            if (e.type == EV_ABS) {
                if (e.code == ABS_MT_SLOT) {
                    cur_slot = e.value;
                    if (cur_slot >= 0 && cur_slot <= 7) {
                        g_eng.hw_cur_slot.store(cur_slot, std::memory_order_relaxed);
                        g_eng.last_user_slot.store(cur_slot, std::memory_order_relaxed);
                    }
                } else if (cur_slot >= 0 && cur_slot <= 7) {
                    auto& sl = slots[cur_slot];
                    if (e.code == ABS_MT_TRACKING_ID) {
                        if (e.value >= 0) {
                            if (!sl.down) sl.just_down = true;
                            sl.down = true; sl.dirty = true;
                            slot_mask |= (1U << cur_slot);
                        } else {
                            sl.down = false; sl.dirty = true;
                            slot_mask &= ~(1U << cur_slot);
                        }
                        g_eng.user_slot_mask.store(slot_mask, std::memory_order_release);
                    } else if (e.code == ABS_MT_POSITION_X) { sl.rx = e.value; sl.dirty = true; }
                    else if (e.code == ABS_MT_POSITION_Y)   { sl.ry = e.value; sl.dirty = true; }
                }
            } else if (e.type == EV_KEY && e.code == BTN_TOUCH) {
                if (e.value == 0) {
                    for (int s = 0; s < 8; ++s) { if (slots[s].down) { slots[s].down = false; slots[s].dirty = true; } }
                    slot_mask = 0U;
                    g_eng.user_slot_mask.store(0U, std::memory_order_release);
                }
            } else if (e.type == EV_SYN && e.code == SYN_REPORT) {
                for (int s = 0; s < 8; ++s) {
                    auto& sl = slots[s];
                    if (!sl.dirty) continue;
                    sl.dirty = false;
                    if (sl.just_down && ui_slot < 0) ui_slot = s;
                    sl.just_down = false;
                    if (s != ui_slot) continue;

                    const float nx = std::clamp(static_cast<float>(sl.rx - min_x) / static_cast<float>(std::max(1, max_x - min_x)), 0.0f, 1.0f);
                    const float ny = std::clamp(static_cast<float>(sl.ry - min_y) / static_cast<float>(std::max(1, max_y - min_y)), 0.0f, 1.0f);
                    float sx = nx * sw, sy = ny * sh;
                    if (rot == 1)      { sx = ny * sw;        sy = (1.0f - nx) * sh; }
                    else if (rot == 2) { sx = (1.0f - nx) * sw; sy = (1.0f - ny) * sh; }
                    else if (rot == 3) { sx = (1.0f - ny) * sw; sy = nx * sh; }
                    {
                        std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
                        if (g_eng.touch_queue.size() < 64) g_eng.touch_queue.push_back(TouchEvent{ sx, sy, sl.down });
                        g_eng.touch_active = sl.down;
                        g_eng.last_touch_x = sx;
                        g_eng.last_touch_y = sy;
                    }
                    g_eng.touch_dirty.store(true, std::memory_order_release);
                    if (!sl.down) ui_slot = -1;
                }
            }
        }
    }
    close(fd);
}

// =========================================================================
// Process + Module + External IL2CPP Singleton Scanner (No script.json!)
// =========================================================================
static int32_t FindMlbbPid() {
    const std::string p_unity = DC_STR("com.mobile.legends:UnityKillsMe");
    const std::string p_main  = DC_STR("com.mobile.legends");

    // 1. Prefer :UnityKillsMe child process (hosts liblogic.so / libcsharp.so)
    DIR* dir = opendir("/proc");
    if (dir) {
        int32_t fallback_pid = -1;
        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (!std::isdigit(static_cast<unsigned char>(ent->d_name[0]))) continue;
            char cpath[64];
            std::snprintf(cpath, sizeof(cpath), "/proc/%s/cmdline", ent->d_name);
            int fd = ::open(cpath, O_RDONLY);
            if (fd < 0) continue;
            char buf[160] = {};
            const ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
            ::close(fd);
            if (n <= 0) continue;
            buf[n] = '\0';
            if (p_unity == buf) {
                closedir(dir);
                return std::atoi(ent->d_name);
            }
            if (p_main == buf) {
                fallback_pid = std::atoi(ent->d_name);
            }
        }
        closedir(dir);
        if (fallback_pid > 0) return fallback_pid;
    }

    int32_t p = byte_mem::Client::FindPidByPackage(p_unity.c_str());
    if (p > 0) return p;
    return byte_mem::Client::FindPidByPackage(p_main.c_str());
}

struct MemRange {
    uint64_t start = 0;
    uint64_t end   = 0;
    bool     is_rw = false;
    bool     is_exec = false;
};

struct ModuleMaps {
    uint64_t base = 0;
    std::vector<MemRange> rw_ranges;
};

static bool CollectModuleMaps(int32_t pid, const std::string& lib_name, ModuleMaps& out) {
    out.base = 0;
    out.rw_ranges.clear();
    char pbuf[64];
    const std::string maps_fmt = DC_STR("/proc/%d/maps");
    std::snprintf(pbuf, sizeof(pbuf), maps_fmt.c_str(), pid);
    std::ifstream f(pbuf);
    if (!f.is_open()) return false;

    bool prev_matched = false;
    uint64_t prev_end = 0;
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream iss(line);
        std::string rng, perms, off_s, dev, inode;
        if (!(iss >> rng >> perms >> off_s >> dev >> inode)) continue;
        std::string path;
        std::getline(iss, path);
        const size_t dash = rng.find('-');
        if (dash == std::string::npos) continue;
        const uint64_t s = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
        const uint64_t e = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
        const bool is_rw   = (perms.size() >= 2 && perms[0] == 'r' && perms[1] == 'w');
        const bool is_exec = (perms.size() >= 3 && perms[2] == 'x');

        const bool matched = (path.find(lib_name) != std::string::npos);
        const bool is_anon_bss = (!matched && prev_matched && s == prev_end && is_rw &&
                                  (path.find("[anon:.bss]") != std::string::npos ||
                                   path.find_first_not_of(" \t") == std::string::npos));

        if (matched) {
            if (out.base == 0) out.base = s;
            if (is_rw && (e - s) <= (32ULL << 20)) out.rw_ranges.push_back(MemRange{ s, e, is_rw, is_exec });
            prev_matched = true;
            prev_end = e;
        } else if (is_anon_bss) {
            if ((e - s) <= (32ULL << 20)) out.rw_ranges.push_back(MemRange{ s, e, true, false });
            prev_end = e;
        } else {
            prev_matched = false;
        }
    }
    return out.base != 0;
}

static std::string ReadCString(const byte_mem::Client& cli, uint64_t addr, size_t max_len = 48) {
    if (!IsValidUserAddr(addr)) return "";
    const uint64_t uaddr = byte_mem::Client::UntagUserPtr(addr);
    char buf[64] = {};
    const uint32_t want = static_cast<uint32_t>(std::min<size_t>(max_len, sizeof(buf) - 1));
    const uint32_t pg_rem = static_cast<uint32_t>(0x1000ULL - (uaddr & 0xFFFULL));
    uint32_t got = std::min(want, std::max<uint32_t>(1U, pg_rem));
    auto read_safe = [&](uint64_t a, void* dst, uint32_t sz) -> bool {
        if (cli.ReadRaw(a, dst, sz)) return true;
        if (cli.TargetPid() <= 0) return false;
        struct iovec liv{ dst, sz };
        struct iovec riv{ reinterpret_cast<void*>(static_cast<uintptr_t>(a)), sz };
        return ::syscall(__NR_process_vm_readv, cli.TargetPid(), &liv, 1UL, &riv, 1UL, 0UL) == static_cast<ssize_t>(sz);
    };
    if (!read_safe(uaddr, buf, got)) return "";
    if (got < want && std::memchr(buf, '\0', got) == nullptr) {
        if (read_safe(uaddr + got, buf + got, want - got)) got = want;
    }
    buf[got] = '\0';
    size_t len = 0;
    while (len < got && buf[len] != '\0') {
        const unsigned char c = static_cast<unsigned char>(buf[len]);
        if (c < 32 || c >= 127) return "";
        ++len;
    }
    return std::string(buf, len);
}

static std::string ReadMonoString(const byte_mem::Client& cli, uint64_t str_obj, size_t max_chars = 32) {
    if (!IsValidPtr(str_obj)) return "";
    str_obj = byte_mem::Client::UntagUserPtr(str_obj);
    int32_t len = 0;
    if (!cli.Read<int32_t>(str_obj + mlbb::MonoString::kLength, len) || len <= 0 || len > 128) return "";
    const size_t n = std::min<size_t>(static_cast<size_t>(len), max_chars);
    std::vector<uint16_t> u16(n, 0);
    if (!cli.ReadRaw(str_obj + mlbb::MonoString::kFirstChar, u16.data(), static_cast<uint32_t>(n * 2U))) return "";
    std::string out;
    out.reserve(n);
    for (uint16_t ch : u16) {
        if (ch == 0) break;
        if (ch >= 0x20 && ch <= 0x7E) out.push_back(static_cast<char>(ch));
    }
    return out;
}

static void ReadMonoPointerList(const byte_mem::Client& cli, uint64_t list_obj,
                                std::vector<uint64_t>& out, size_t max_count = 160) {
    out.clear();
    if (!IsValidPtr(list_obj)) return;
    list_obj = byte_mem::Client::UntagUserPtr(list_obj);
    uint64_t items_arr = 0;
    int32_t  count     = 0;
    if (!cli.Read<uint64_t>(list_obj + mlbb::MonoList::kItems, items_arr) || !IsValidPtr(items_arr)) return;
    if (!cli.Read<int32_t>(list_obj + mlbb::MonoList::kSize, count) || count <= 0 || count > 512) return;
    const size_t n = std::min<size_t>(static_cast<size_t>(count), max_count);
    std::vector<uint64_t> raw(n, 0ULL);
    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(items_arr) + mlbb::MonoList::kArrayFirstElement,
                     raw.data(), static_cast<uint32_t>(n * 8U))) return;
    out.reserve(n);
    for (uint64_t p : raw) {
        const uint64_t u = byte_mem::Client::UntagUserPtr(p);
        if (IsValidPtr(u)) out.push_back(u);
    }
}

struct MlbbTypeCache {
    uint64_t cls_bm          = 0; // BattleManager Il2CppClass*
    uint64_t cls_lbm         = 0; // LogicBattleManager Il2CppClass*
    uint64_t cls_sbc         = 0; // ShowBattleCamera Il2CppClass*
    uint64_t cls_ubm         = 0; // UIBattleMgr Il2CppClass*
    uint64_t cls_sysdata     = 0; // SystemData Il2CppClass*
    uint64_t static_off      = mlbb::Il2Cpp::kStaticFieldsDefault;
    bool     static_verified = false;
    bool     scan_attempted  = false;
    size_t   ranges_scanned  = 0;
    size_t   ptrs_checked    = 0;
    uint64_t split_base_ptr  = 0;
    uint64_t slot_tables[8]  = {};
    int      asm_count       = 0;
    std::vector<std::pair<std::string, uint64_t>> extra_mgrs; // Bullet/Effect/Trap/Skill/Summon Managers
    std::chrono::steady_clock::time_point last_scan_tp{};

    void Reset() {
        cls_bm = cls_lbm = cls_sbc = cls_ubm = cls_sysdata = 0;
        static_off = mlbb::Il2Cpp::kStaticFieldsDefault;
        static_verified = false;
        scan_attempted = false;
        ranges_scanned = ptrs_checked = 0;
        split_base_ptr = 0;
        for (int i = 0; i < 8; ++i) slot_tables[i] = 0;
        asm_count = 0;
        extra_mgrs.clear();
        last_scan_tp = std::chrono::steady_clock::time_point{};
    }
};

static bool LooksLikeBattleManagerInst(const byte_mem::Client& cli, uint64_t inst) {
    if (!IsValidPtr(inst)) return false;
    inst = byte_mem::Client::UntagUserPtr(inst);
    uint64_t plist = 0, mlist = 0;
    const bool p_ok = cli.Read<uint64_t>(inst + mlbb::BattleManager::kShowPlayers, plist) && IsValidPtr(plist);
    const bool m_ok = cli.Read<uint64_t>(inst + mlbb::BattleManager::kShowMonsters, mlist) && IsValidPtr(mlist);
    if (!p_ok && !m_ok) return false;
    if (p_ok) {
        int32_t cnt = -1;
        if (cli.Read<int32_t>(byte_mem::Client::UntagUserPtr(plist) + mlbb::MonoList::kSize, cnt) &&
            cnt >= 0 && cnt <= 32) return true;
    }
    if (m_ok) {
        int32_t cnt = -1;
        if (cli.Read<int32_t>(byte_mem::Client::UntagUserPtr(mlist) + mlbb::MonoList::kSize, cnt) &&
            cnt >= 0 && cnt <= 512) return true;
    }
    return false;
}

static bool ReadStaticSingleton(const byte_mem::Client& cli, uint64_t klass,
                                uint64_t& io_static_off, bool& io_verified,
                                uint64_t field_off, uint64_t& out_inst,
                                bool validate_bm = false) {
    out_inst = 0;
    if (!IsValidPtr(klass)) return false;
    klass = byte_mem::Client::UntagUserPtr(klass);

    auto try_off = [&](uint64_t sf_off) -> bool {
        uint64_t sf = 0;
        if (!cli.Read<uint64_t>(klass + sf_off, sf) || !IsValidPtr(sf)) return false;
        uint64_t inst = 0;
        if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(sf) + field_off, inst) || !IsValidPtr(inst)) return false;
        inst = byte_mem::Client::UntagUserPtr(inst);
        if (validate_bm && !LooksLikeBattleManagerInst(cli, inst)) return false;
        out_inst = inst;
        return true;
    };

    if (io_verified) {
        return try_off(io_static_off);
    }

    const uint64_t cands[] = { io_static_off, 0xB8ULL, 0xB0ULL, 0xC0ULL, 0xA8ULL, 0xC8ULL, 0xD0ULL, 0xA0ULL };
    for (uint64_t off : cands) {
        if (off < 0x80ULL || off > 0x120ULL) continue;
        if (try_off(off)) {
            io_static_off = off;
            io_verified = true;
            return true;
        }
    }
    return false;
}

struct NativeCamTracker {
    int32_t  pid = 0;
    uint64_t cls_uicam = 0;
    uint64_t ui_nat = 0;
    uint64_t cam_vt = 0;
    uint64_t native_cam = 0;
    uint32_t mat_off = 0xDCU;
    bool     row_major = false;
    std::string go_name;
    int64_t  last_scan_ms = 0;
    // Full process reset (ONLY when PID changes or manual Rescan)
    void Reset(int32_t new_pid) {
        pid = new_pid; cls_uicam = 0; ui_nat = 0; cam_vt = 0;
        native_cam = 0; mat_off = 0xDCU; row_major = false;
        go_name.clear(); last_scan_ms = 0;
    }
    // Match-transition reset (SAME PID: preserves cls_uicam, ui_nat, and cam_vt!)
    void ResetMatch() {
        native_cam = 0; mat_off = 0xDCU; row_major = false;
        go_name.clear(); last_scan_ms = 0;
    }
};
static NativeCamTracker g_ncam;

static void MatchIl2CppClassChunk(const byte_mem::Client& cli,
                                  const uint64_t* cls_ptrs, size_t n_cls,
                                  MlbbTypeCache& tc, bool allow_early_exit = true) {
    if (n_cls == 0) return;

    struct NamePair { uint64_t name_p; uint64_t ns_p; };
    std::vector<NamePair> pairs(n_cls, NamePair{0ULL, 0ULL});
    std::vector<byte_batch_item> batch;
    batch.reserve(n_cls);
    for (size_t i = 0; i < n_cls; ++i) {
        byte_batch_item it{};
        it.target_addr = cls_ptrs[i] + mlbb::Il2Cpp::kClassNameOff;
        it.user_buf    = reinterpret_cast<uint64_t>(&pairs[i]);
        it.size        = sizeof(NamePair);
        batch.push_back(it);
    }
    if (!cli.BatchRead(batch)) return;

    struct NameCand { size_t idx; uint64_t cls; uint64_t ns_p; char buf[24]; uint32_t sz; };
    std::vector<NameCand> cands;
    cands.reserve(n_cls);
    for (size_t i = 0; i < n_cls; ++i) {
        if (batch[i].status != 0 || !IsValidUserAddr(pairs[i].name_p)) continue;
        const uint64_t u_np = byte_mem::Client::UntagUserPtr(pairs[i].name_p);
        const uint32_t pg_rem = static_cast<uint32_t>(0x1000ULL - (u_np & 0xFFFULL));
        NameCand nc{};
        nc.idx  = i;
        nc.cls  = cls_ptrs[i];
        nc.ns_p = pairs[i].ns_p;
        nc.sz   = std::min<uint32_t>(23U, std::max<uint32_t>(1U, pg_rem));
        cands.push_back(nc);
    }
    if (cands.empty()) return;

    batch.clear();
    batch.reserve(cands.size());
    for (size_t i = 0; i < cands.size(); ++i) {
        byte_batch_item it{};
        it.target_addr = byte_mem::Client::UntagUserPtr(pairs[cands[i].idx].name_p);
        it.user_buf    = reinterpret_cast<uint64_t>(cands[i].buf);
        it.size        = cands[i].sz;
        batch.push_back(it);
    }
    if (!cli.BatchRead(batch)) return;

    for (size_t i = 0; i < cands.size(); ++i) {
        if (batch[i].status != 0) {
            struct iovec liv{ cands[i].buf, cands[i].sz };
            struct iovec riv{ reinterpret_cast<void*>(static_cast<uintptr_t>(byte_mem::Client::UntagUserPtr(pairs[cands[i].idx].name_p))), cands[i].sz };
            if (::syscall(__NR_process_vm_readv, cli.TargetPid(), &liv, 1UL, &riv, 1UL, 0UL) != static_cast<ssize_t>(cands[i].sz)) continue;
        }
        tc.ptrs_checked++;
        cands[i].buf[cands[i].sz] = '\0';
        const char c0 = cands[i].buf[0];
        const bool maybe_core = (c0 == 'B' || c0 == 'L' || c0 == 'S' || c0 == 'U');
        const bool maybe_mgr  = (tc.extra_mgrs.size() < 64U) &&
                                (std::strstr(cands[i].buf, "Mgr") != nullptr ||
                                 std::strstr(cands[i].buf, "Manager") != nullptr ||
                                 std::strstr(cands[i].buf, "Bullet") != nullptr ||
                                 std::strstr(cands[i].buf, "Effect") != nullptr ||
                                 std::strstr(cands[i].buf, "Trap") != nullptr ||
                                 std::strstr(cands[i].buf, "Sword") != nullptr);
        if (!maybe_core && !maybe_mgr) continue;

        std::string cname(cands[i].buf);
        if (cname.size() >= 22U || (cands[i].sz < 23U && cname.size() == cands[i].sz)) {
            std::string full = ReadCString(cli, pairs[cands[i].idx].name_p, 44);
            if (!full.empty()) cname = std::move(full);
        }

        const bool want_bm  = (tc.cls_bm == 0      && cname == "BattleManager");
        const bool want_lbm = (tc.cls_lbm == 0     && cname == "LogicBattleManager");
        const bool want_sbc = (tc.cls_sbc == 0     && cname == "ShowBattleCamera");
        const bool want_ubm = (tc.cls_ubm == 0     && cname == "UIBattleMgr");
        const bool want_sd  = (tc.cls_sysdata == 0 && cname == "SystemData");
        const bool want_uic = (g_ncam.cls_uicam == 0 && cname == "UICamera");
        bool want_mgr = false;
        if (!want_bm && !want_lbm && !want_sbc && !want_ubm && !want_sd && !want_uic && tc.extra_mgrs.size() < 64U) {
            const bool is_mgr = (cname.find("Manager") != std::string::npos || cname.find("Mgr") != std::string::npos);
            if (is_mgr && (cname.find("Bullet") != std::string::npos || cname.find("Effect") != std::string::npos ||
                           cname.find("Trap")   != std::string::npos || cname.find("Skill")  != std::string::npos ||
                           cname.find("Summon") != std::string::npos || cname.find("Field")  != std::string::npos ||
                           cname.find("Fly")    != std::string::npos || cname.find("Sword")  != std::string::npos ||
                           cname.find("Trigger")!= std::string::npos || cname.find("Scene")  != std::string::npos)) {
                want_mgr = true;
            }
        }
        if (!want_bm && !want_lbm && !want_sbc && !want_ubm && !want_sd && !want_uic && !want_mgr) continue;

        if (!want_mgr && IsValidUserAddr(cands[i].ns_p)) {
            uint8_t first_ns = 0;
            if (cli.Read<uint8_t>(byte_mem::Client::UntagUserPtr(cands[i].ns_p), first_ns) && first_ns != 0U) {
                continue;
            }
        }

        if (want_bm)       tc.cls_bm = cands[i].cls;
        else if (want_lbm) tc.cls_lbm = cands[i].cls;
        else if (want_sbc) tc.cls_sbc = cands[i].cls;
        else if (want_ubm) tc.cls_ubm = cands[i].cls;
        else if (want_sd)  tc.cls_sysdata = cands[i].cls;
        else if (want_uic) { g_ncam.cls_uicam = cands[i].cls; g_ncam.pid = cli.TargetPid(); }
        else if (want_mgr) {
            bool dup = false;
            for (const auto& em : tc.extra_mgrs) if (em.second == cands[i].cls) { dup = true; break; }
            if (!dup) tc.extra_mgrs.emplace_back(cname, cands[i].cls);
        }

        if (allow_early_exit && tc.cls_bm && tc.cls_lbm && tc.cls_sbc && tc.cls_sysdata && g_ncam.cls_uicam) return;
    }
}

static void ScanMlbbSplitMetadata(const byte_mem::Client& cli, uint64_t logic_base, MlbbTypeCache& tc) {
    if (!IsValidPtr(logic_base)) return;
    if (g_ncam.pid != cli.TargetPid()) g_ncam.Reset(cli.TargetPid());

    uint64_t base_slot_ptr = 0;
    if (!cli.Read<uint64_t>(logic_base + mlbb::Il2Cpp::kRvaSplitMetaTable, base_slot_ptr) ||
        !IsValidPtr(base_slot_ptr)) {
        return;
    }
    base_slot_ptr = byte_mem::Client::UntagUserPtr(base_slot_ptr);
    tc.split_base_ptr = base_slot_ptr;

    for (uint32_t s = 0; s < 8U; ++s) {
        const uint64_t slot_addr = base_slot_ptr + static_cast<uint64_t>(s) * mlbb::Il2Cpp::kSplitSlotStride;
        uint64_t tbl = 0;
        if (slot_addr > mlbb::Il2Cpp::kSplitTableNegOff &&
            cli.Read<uint64_t>(slot_addr - mlbb::Il2Cpp::kSplitTableNegOff, tbl) &&
            IsValidPtr(tbl)) {
            tc.slot_tables[s] = byte_mem::Client::UntagUserPtr(tbl);
        } else {
            tc.slot_tables[s] = 0ULL;
        }
    }

    auto scan_range = [&](uint64_t tbl, uint32_t start_idx, uint32_t count, bool allow_early_exit) {
        if (!IsValidPtr(tbl) || count == 0U) return;
        uint64_t raw[512];
        uint64_t valid[512];
        const uint64_t begin_a = tbl + static_cast<uint64_t>(start_idx) * 8ULL;
        const uint64_t end_a   = begin_a + static_cast<uint64_t>(count) * 8ULL;
        for (uint64_t cur = begin_a; cur < end_a; ) {
            const uint64_t pg_rem  = 0x1000ULL - (cur & 0xFFFULL);
            const uint64_t chunk_b = std::min<uint64_t>(pg_rem, end_a - cur);
            const uint32_t n       = static_cast<uint32_t>(chunk_b / 8ULL);
            const uint64_t raddr   = cur;
            cur += chunk_b;
            if (n == 0U) continue;
            if (!cli.ReadRaw(raddr, raw, n * 8U)) continue;
            size_t vc = 0;
            for (uint32_t k = 0; k < n; ++k) {
                if (IsValidPtr(raw[k])) valid[vc++] = byte_mem::Client::UntagUserPtr(raw[k]);
            }
            if (vc > 0) {
                MatchIl2CppClassChunk(cli, valid, vc, tc, allow_early_exit);
                if (allow_early_exit && tc.cls_bm && tc.cls_lbm && tc.cls_sbc && tc.cls_sysdata && g_ncam.cls_uicam) return;
            }
        }
    };

    bool used_assemblies = false;
    uint64_t vec_ptr = 0;
    if (cli.Read<uint64_t>(logic_base + mlbb::Il2Cpp::kRvaAssembliesVec, vec_ptr) && IsValidPtr(vec_ptr)) {
        uint64_t bounds[2] = {};
        if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(vec_ptr), bounds, sizeof(bounds)) &&
            IsValidPtr(bounds[0]) && IsValidPtr(bounds[1]) && bounds[1] > bounds[0]) {
            const uint64_t cnt = (byte_mem::Client::UntagUserPtr(bounds[1]) - byte_mem::Client::UntagUserPtr(bounds[0])) / 8ULL;
            if (cnt >= 1ULL && cnt <= 256ULL) {
                tc.asm_count = static_cast<int>(cnt);
                std::vector<uint64_t> asms(static_cast<size_t>(cnt), 0ULL);
                if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(bounds[0]), asms.data(), static_cast<uint32_t>(cnt * 8ULL))) {
                    struct ImgSpan { uint32_t slot; uint32_t local_start; uint32_t count; };
                    std::vector<ImgSpan> spans;
                    spans.reserve(asms.size());
                    for (uint64_t a : asms) {
                        if (!IsValidPtr(a)) continue;
                        uint64_t img = 0;
                        if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(a), img) || !IsValidPtr(img)) continue;
                        uint32_t tc_pair[2] = {};
                        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(img) + mlbb::Il2Cpp::kImageTypeStartOff, tc_pair, sizeof(tc_pair))) continue;
                        const uint32_t slot   = (tc_pair[0] >> 24) & 7U;
                        const uint32_t lstart = tc_pair[0] & 0x00FFFFFFU;
                        const uint32_t tcnt   = tc_pair[1];
                        if (tcnt > 0U && tcnt <= 200000U && IsValidPtr(tc.slot_tables[slot])) {
                            spans.push_back(ImgSpan{ slot, lstart, tcnt });
                        }
                    }
                    std::sort(spans.begin(), spans.end(),
                              [](const ImgSpan& a, const ImgSpan& b) { return a.count > b.count; });
                    for (size_t si = 0; si < spans.size(); ++si) {
                        const auto& sp = spans[si];
                        tc.ranges_scanned++;
                        // Finish scanning the main game assembly (spans[0]) completely so extra_mgrs captures Bullet/Effect/Skill managers!
                        const bool early_ok = (si > 0U);
                        scan_range(tc.slot_tables[sp.slot], sp.local_start, sp.count, early_ok);
                        used_assemblies = true;
                        if (tc.cls_bm && tc.cls_lbm && tc.cls_sbc && tc.cls_sysdata && g_ncam.cls_uicam) return;
                    }
                }
            }
        }
    }

    if (!used_assemblies || !(tc.cls_bm && tc.cls_lbm && tc.cls_sbc)) {
        for (uint32_t s = 0; s < 8U; ++s) {
            if (!IsValidPtr(tc.slot_tables[s])) continue;
            tc.ranges_scanned++;
            scan_range(tc.slot_tables[s], 0U, 65536U, true);
            if (tc.cls_bm && tc.cls_lbm && tc.cls_sbc && tc.cls_sysdata && g_ncam.cls_uicam) return;
        }
    }
}

// =========================================================================
// 3D Matrix Projection + Auto-Prober for Unity Native Camera
// =========================================================================
static bool ProjectMat4(const Mat4& m, bool row_major, const byte_mem::Vec3& wp,
                        float sw, float sh, float& out_sx, float& out_sy, float& out_w) {
    float cx = 0.0f, cy = 0.0f, cw = 0.0f;
    if (row_major) {
        cx = wp.x * m.m[0]  + wp.y * m.m[1]  + wp.z * m.m[2]  + m.m[3];
        cy = wp.x * m.m[4]  + wp.y * m.m[5]  + wp.z * m.m[6]  + m.m[7];
        cw = wp.x * m.m[12] + wp.y * m.m[13] + wp.z * m.m[14] + m.m[15];
    } else {
        cx = wp.x * m.m[0] + wp.y * m.m[4] + wp.z * m.m[8]  + m.m[12];
        cy = wp.x * m.m[1] + wp.y * m.m[5] + wp.z * m.m[9]  + m.m[13];
        cw = wp.x * m.m[3] + wp.y * m.m[7] + wp.z * m.m[11] + m.m[15];
    }
    out_w = cw;
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(cw) || cw < 0.05f) return false;
    const float inv_w = 1.0f / cw;
    const float ndc_x = cx * inv_w;
    const float ndc_y = cy * inv_w;
    if (!std::isfinite(ndc_x) || !std::isfinite(ndc_y)) return false;
    out_sx = (ndc_x * 0.5f + 0.5f) * sw;
    out_sy = (0.5f - ndc_y * 0.5f) * sh;
    return std::isfinite(out_sx) && std::isfinite(out_sy);
}

struct CamGroundBasis {
    float rx = 1.0f, rz = 0.0f; // Unit ground XZ vector pointing STRAIGHT RIGHT on screen
    float ux = 0.0f, uz = 1.0f; // Unit ground XZ vector pointing STRAIGHT UP on screen
    bool  valid = false;
};

// Exact foreshortening-free 2x2 ground Jacobian: fixes the 10.8-deg diagonal perspective error on MLBB's 43-deg camera!
static CamGroundBasis ComputeCameraGroundBasis(const Mat4& vp, bool rm,
                                               const byte_mem::Vec3& self_pos,
                                               float sw, float sh) {
    CamGroundBasis out{};
    float sx_xp = 0, sy_xp = 0, w_xp = 0, sx_xm = 0, sy_xm = 0, w_xm = 0;
    float sx_zp = 0, sy_zp = 0, w_zp = 0, sx_zm = 0, sy_zm = 0, w_zm = 0;
    const byte_mem::Vec3 pxp{ self_pos.x + 0.5f, self_pos.y, self_pos.z };
    const byte_mem::Vec3 pxm{ self_pos.x - 0.5f, self_pos.y, self_pos.z };
    const byte_mem::Vec3 pzp{ self_pos.x, self_pos.y, self_pos.z + 0.5f };
    const byte_mem::Vec3 pzm{ self_pos.x, self_pos.y, self_pos.z - 0.5f };
    if (!ProjectMat4(vp, rm, pxp, sw, sh, sx_xp, sy_xp, w_xp) ||
        !ProjectMat4(vp, rm, pxm, sw, sh, sx_xm, sy_xm, w_xm) ||
        !ProjectMat4(vp, rm, pzp, sw, sh, sx_zp, sy_zp, w_zp) ||
        !ProjectMat4(vp, rm, pzm, sw, sh, sx_zm, sy_zm, w_zm)) return out;
    const float a = (sx_xp - sx_xm), b = (sx_zp - sx_zm);
    const float c = (sy_xp - sy_xm), d = (sy_zp - sy_zm);
    const float det = a * d - b * c;
    if (!std::isfinite(det) || std::fabs(det) < 1e-4f) return out;
    // Screen RIGHT (1, 0) -> ground (d, -c)/det ; Screen UP (0, -1) -> ground (b, -a)/det
    const float rx = d / det, rz = -c / det;
    const float ux = b / det, uz = -a / det;
    const float rl = std::hypot(rx, rz), ul = std::hypot(ux, uz);
    if (rl < 1e-5f || ul < 1e-5f) return out;
    out.rx = rx / rl; out.rz = rz / rl;
    out.ux = ux / ul; out.uz = uz / ul;
    out.valid = true;
    return out;
}

static bool WorldDirToIsotropicJoy(const CamGroundBasis& cb, float wdx, float wdz,
                                   float& out_jx, float& out_jy) {
    const float wl = std::hypot(wdx, wdz);
    if (!cb.valid || wl < 1e-4f) return false;
    // MLBB's skill wheel compresses vertical input by ~0.682 relative to horizontal (measured across #69..#76, RMSE=1.10 deg).
    // Pre-stretching screen Y by 1/0.682 eliminates the systematic 8-11 deg diagonal drift toward horizontal!
    static constexpr float kMlbbWheelYSquash = 0.682f;
    const float nx = wdx / wl, nz = wdz / wl;
    const float jx = nx * cb.rx + nz * cb.rz;
    const float jy = -(nx * cb.ux + nz * cb.uz) / kMlbbWheelYSquash; // Screen +Y is DOWN
    const float jl = std::hypot(jx, jy);
    if (jl < 1e-4f) return false;
    out_jx = jx / jl;
    out_jy = jy / jl;
    return true;
}

static inline float SegDistXZRaw(float ax, float az, float bx, float bz, float px, float pz) {
    const float abx = bx - ax, abz = bz - az;
    const float apx = px - ax, apz = pz - az;
    const float ab2 = abx * abx + abz * abz;
    if (ab2 < 1e-6f) return std::hypot(apx, apz);
    const float t = std::clamp((apx * abx + apz * abz) / ab2, 0.0f, 1.0f);
    return std::hypot(px - (ax + abx * t), pz - (az + abz * t));
}

// Exact Mini-Max 4-Sword Chain Planner (Stage 4.7):
// Evaluates all 8 perimeter chains (for N=4) or all N! permutations (for N<=3) and chooses the exact
// (target sword, aim direction) that MINIMIZES the worst-case perpendicular miss across ALL remaining dashes!
// Keeps every dash <= ~0.73m from each blade (verified 150/150 4/4 clears at R_pickup=0.95m, +-1.5 deg noise).
static bool PlanOptimalLingChain(const byte_mem::Vec3& self_pos,
                                 const std::vector<LingSwordSnap>& swords,
                                 int& out_target_idx, float& out_dx, float& out_dz,
                                 int out_order[4], int& out_order_len) {
    out_target_idx = -1;
    out_order_len  = 0;
    int valid_idx[4] = {};
    float px[4] = {}, pz[4] = {};
    int n = 0;
    for (int i = 0; i < static_cast<int>(swords.size()) && n < 4; ++i) {
        if (!swords[i].in_range) continue;
        valid_idx[n] = i;
        px[n] = swords[i].world_pos.x;
        pz[n] = swords[i].world_pos.z;
        ++n;
    }
    if (n <= 0) return false;

    static constexpr float kLingLungeM = 3.32f;
    static constexpr float kPi         = 3.1415926535f;
    static constexpr float kDeg2Rad    = 0.0174532925f;

    if (n == 1) {
        out_target_idx = valid_idx[0];
        out_dx = px[0] - self_pos.x;
        out_dz = pz[0] - self_pos.z;
        out_order[0] = valid_idx[0];
        out_order_len = 1;
        return std::hypot(out_dx, out_dz) >= 1e-4f;
    }

    int chains[8][4] = {};
    int n_chains = 0;
    if (n == 4) {
        float cx = 0.25f * (px[0] + px[1] + px[2] + px[3]);
        float cz = 0.25f * (pz[0] + pz[1] + pz[2] + pz[3]);
        int ring[4] = { 0, 1, 2, 3 };
        float angs[4] = {};
        for (int i = 0; i < 4; ++i) angs[i] = std::atan2(pz[i] - cz, px[i] - cx);
        std::sort(ring, ring + 4, [&](int a, int b) { return angs[a] < angs[b]; });
        for (int sk = 0; sk < 4; ++sk) {
            for (int j = 0; j < 4; ++j) chains[n_chains][j] = ring[(sk + j) % 4];
            ++n_chains;
            for (int j = 0; j < 4; ++j) chains[n_chains][j] = ring[(sk - j + 4) % 4];
            ++n_chains;
        }
    } else if (n == 3) {
        static constexpr int kP3[6][3] = {
            {0,1,2}, {0,2,1}, {1,0,2}, {1,2,0}, {2,0,1}, {2,1,0}
        };
        for (int c = 0; c < 6; ++c) {
            for (int j = 0; j < 3; ++j) chains[n_chains][j] = kP3[c][j];
            ++n_chains;
        }
    } else {
        chains[0][0] = 0; chains[0][1] = 1;
        chains[1][0] = 1; chains[1][1] = 0;
        n_chains = 2;
    }

    struct EvalFn {
        const float* px;
        const float* pz;
        int n;
        float Run(float cur_x, float cur_z, const int* ord, int step,
                  float worst_so_far, float bound, float& out_ang) const {
            if (worst_so_far >= bound) return 99.0f;
            const int ti = ord[step];
            const float base_ang = std::atan2(pz[ti] - cur_z, px[ti] - cur_x);
            if (step == n - 1) {
                const float ex = cur_x + std::cos(base_ang) * kLingLungeM;
                const float ez = cur_z + std::sin(base_ang) * kLingLungeM;
                const float m = SegDistXZRaw(cur_x, cur_z, ex, ez, px[ti], pz[ti]);
                out_ang = base_ang;
                return std::max(worst_so_far, m);
            }
            const int ni = ord[step + 1];
            const float nxt_ang = std::atan2(pz[ni] - cur_z, px[ni] - cur_x);
            float diff = std::fmod(nxt_ang - base_ang + 3.0f * kPi, 2.0f * kPi) - kPi;
            const float sgn = (diff >= 0.0f) ? 1.0f : -1.0f;

            static constexpr int kB0[7] = { 0, 4, 8, 12, 16, 20, 24 };
            static constexpr int kB1[5] = { 0, 4, 8, 12, 16 };
            const int* bs = (step == 0) ? kB0 : kB1;
            const int  nb = (step == 0) ? 7 : 5;

            float best_w = bound;
            float best_a = base_ang;
            for (int bi = 0; bi < nb; ++bi) {
                const float ang = base_ang + sgn * static_cast<float>(bs[bi]) * kDeg2Rad;
                const float ex = cur_x + std::cos(ang) * kLingLungeM;
                const float ez = cur_z + std::sin(ang) * kLingLungeM;
                const float m = SegDistXZRaw(cur_x, cur_z, ex, ez, px[ti], pz[ti]);
                // Hard safety cap on Step 0: NEVER deflect current dash > 0.74m (or at all if d_ti > 3.75m -> prevents #18 0.92m graze!)
                const float d_step0 = (step == 0) ? std::hypot(px[ti] - cur_x, pz[ti] - cur_z) : 0.0f;
                if (step == 0 && bs[bi] > 0 && (m > 0.74f || d_step0 > 3.75f)) continue;
                const float nw = std::max(worst_so_far, m);
                if (nw >= best_w) continue;
                float dummy_a = 0.0f;
                const float sub = Run(ex, ez, ord, step + 1, nw, best_w, dummy_a);
                if (sub < best_w) {
                    best_w = sub;
                    best_a = ang;
                }
            }
            out_ang = best_a;
            return best_w;
        }
    };

    const EvalFn ev{ px, pz, n };
    float min_d0 = 99.0f;
    for (int i = 0; i < n; ++i) {
        min_d0 = std::min(min_d0, std::hypot(px[i] - self_pos.x, pz[i] - self_pos.z));
    }
    float best_score = 99.0f;
    float best_ang   = 0.0f;
    int   best_chain = 0;
    for (int c = 0; c < n_chains; ++c) {
        const float d0 = std::hypot(px[chains[c][0]] - self_pos.x, pz[chains[c][0]] - self_pos.z);
        // Never pick a long-shot (>3.90m) first target when a guaranteed point-blank blade (<=3.55m) exists!
        if (min_d0 <= 3.55f && d0 > 3.90f) continue;
        if (d0 - kLingLungeM >= best_score) continue;
        float ang = 0.0f;
        const float worst_m = ev.Run(self_pos.x, self_pos.z, chains[c], 0, 0.0f, best_score, ang);
        // Tiny tie-breaker prefers nearest first sword when symmetric from Ult center
        const float sc = worst_m + 0.006f * d0;
        if (sc < best_score) {
            best_score = sc;
            best_ang   = ang;
            best_chain = c;
        }
    }

    out_target_idx = valid_idx[chains[best_chain][0]];
    out_dx = std::cos(best_ang);
    out_dz = std::sin(best_ang);
    out_order_len = n;
    for (int j = 0; j < n; ++j) out_order[j] = valid_idx[chains[best_chain][j]];
    return true;
}

static inline Mat4 Mat4MulColMajor(const Mat4& p, const Mat4& v) {
    Mat4 r{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            r.m[col * 4 + row] =
                p.m[0 * 4 + row] * v.m[col * 4 + 0] +
                p.m[1 * 4 + row] * v.m[col * 4 + 1] +
                p.m[2 * 4 + row] * v.m[col * 4 + 2] +
                p.m[3 * 4 + row] * v.m[col * 4 + 3];
        }
    }
    return r;
}

static bool ValidateCameraMatrix(const Mat4& mat, bool row_major, const byte_mem::Vec3& self_pos,
                                 float sw, float sh) {
    float sum_abs = 0.0f;
    for (float v : mat.m) {
        if (!std::isfinite(v) || std::fabs(v) > 20000.0f) return false;
        sum_abs += std::fabs(v);
    }
    if (sum_abs < 0.5f || sum_abs > 50000.0f) return false;

    float sx0 = 0, sy0 = 0, w0 = 0;
    if (!ProjectMat4(mat, row_major, self_pos, sw, sh, sx0, sy0, w0)) return false;
    if (w0 < 0.5f || w0 > 400.0f) return false;
    if (sx0 < sw * 0.10f || sx0 > sw * 0.90f || sy0 < sh * 0.10f || sy0 > sh * 0.90f) return false;

    // Shifted test points must move cleanly on screen (rejects constant/degenerate matrices)
    float sx1 = 0, sy1 = 0, w1 = 0;
    float sx2 = 0, sy2 = 0, w2 = 0;
    const byte_mem::Vec3 p1{ self_pos.x + 4.0f, self_pos.y, self_pos.z };
    const byte_mem::Vec3 p2{ self_pos.x, self_pos.y, self_pos.z + 4.0f };
    if (!ProjectMat4(mat, row_major, p1, sw, sh, sx1, sy1, w1)) return false;
    if (!ProjectMat4(mat, row_major, p2, sw, sh, sx2, sy2, w2)) return false;
    const float d1 = std::hypot(sx1 - sx0, sy1 - sy0);
    const float d2 = std::hypot(sx2 - sx0, sy2 - sy0);
    return (d1 > 12.0f && d1 < sw * 0.65f && d2 > 12.0f && d2 < sw * 0.65f);
}

static bool IsValidPerspectiveVp(const Mat4& m, bool row_major, const byte_mem::Vec3& self_pos,
                                 float sw, float sh) {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m.m[i]) || std::fabs(m.m[i]) > 1e4f) return false;
    }
    const float w_a = row_major ? m.m[12] : m.m[3];
    const float w_b = row_major ? m.m[13] : m.m[7];
    const float w_c = row_major ? m.m[14] : m.m[11];
    if (std::fabs(w_a) + std::fabs(w_b) < 0.08f) return false;
    if (std::sqrt(w_a*w_a + w_b*w_b + w_c*w_c) < 0.15f) return false;
    float sx0 = 0, sy0 = 0, w0 = 0, sx1 = 0, sy1 = 0, w1 = 0, sx2 = 0, sy2 = 0, w2 = 0;
    if (!ProjectMat4(m, row_major, self_pos, sw, sh, sx0, sy0, w0)) return false;
    if (w0 < 5.0f || w0 > 75.0f || sx0 < sw * 0.05f || sx0 > sw * 0.95f || sy0 < sh * 0.05f || sy0 > sh * 0.95f) return false;
    const byte_mem::Vec3 p1{ self_pos.x + 4.0f, self_pos.y, self_pos.z };
    const byte_mem::Vec3 p2{ self_pos.x, self_pos.y, self_pos.z + 4.0f };
    if (!ProjectMat4(m, row_major, p1, sw, sh, sx1, sy1, w1) || !ProjectMat4(m, row_major, p2, sw, sh, sx2, sy2, w2)) return false;
    const float dx1 = sx1 - sx0, dy1 = sy1 - sy0, dx2 = sx2 - sx0, dy2 = sy2 - sy0;
    const float d1 = std::hypot(dx1, dy1), d2 = std::hypot(dx2, dy2);
    return d1 > 18.0f && d1 < sw * 0.65f && d2 > 18.0f && d2 < sw * 0.65f && std::fabs(dx1*dy2 - dy1*dx2) > 250.0f;
}

static bool IsLiveNativeCamMat(const Mat4& m, bool row_major) {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m.m[i]) || std::fabs(m.m[i]) > 1e4f) return false;
    }
    const float w_a = row_major ? m.m[12] : m.m[3];
    const float w_b = row_major ? m.m[13] : m.m[7];
    const float w_c = row_major ? m.m[14] : m.m[11];
    return (std::fabs(w_a) + std::fabs(w_b) > 0.05f) && (std::sqrt(w_a*w_a + w_b*w_b + w_c*w_c) > 0.10f);
}

// Reads live Unity VP matrix from native Camera:
// When mat_off == 0xDC (Unity WorldToClipMatrix), reads 0x5C..0x11C (View + Proj + CachedVP) in ONE 192B read
// and computes fresh P*V if valid (immune to cached +0xDC 1-frame lag during camera pan!).
static bool ReadFreshUnityVp(const byte_mem::Client& cli, uint64_t native_cam,
                             uint64_t mat_off, bool row_major, Mat4& out_vp) {
    if (!IsValidPtr(native_cam) || mat_off == 0) return false;
    if (mat_off == 0xDCULL && !row_major) {
        Mat4 mats[3]{}; // [0]=+0x5C View, [1]=+0x9C Proj, [2]=+0xDC CachedVP
        if (cli.ReadRaw(native_cam + 0x5CULL, mats, sizeof(mats))) {
            const bool v_ok = std::fabs(mats[0].m[3]) < 0.01f && std::fabs(mats[0].m[7]) < 0.01f &&
                              std::fabs(mats[0].m[11]) < 0.01f && std::fabs(mats[0].m[15] - 1.0f) < 0.05f;
            const bool p_ok = std::fabs(mats[1].m[11] + 1.0f) < 0.05f && std::fabs(mats[1].m[15]) < 0.05f &&
                              std::isfinite(mats[1].m[0]) && std::isfinite(mats[1].m[5]) &&
                              std::fabs(mats[1].m[0]) > 0.2f && std::fabs(mats[1].m[5]) > 0.2f;
            if (v_ok && p_ok) {
                const Mat4 pv = Mat4MulColMajor(mats[1], mats[0]);
                if (IsLiveNativeCamMat(pv, false)) {
                    out_vp = pv;
                    return true;
                }
            }
            if (IsLiveNativeCamMat(mats[2], false)) {
                out_vp = mats[2];
                return true;
            }
            return false;
        }
    }
    Mat4 m{};
    if (cli.Read(native_cam + mat_off, m) && IsLiveNativeCamMat(m, row_major)) {
        out_vp = m;
        return true;
    }
    return false;
}

static std::string ReadUnityGoName(const byte_mem::Client& cli, uint64_t cam_ptr) {
    uint64_t go = 0;
    if (!cli.Read<uint64_t>(cam_ptr + 0x30ULL, go) || !IsValidPtr(go)) return {};
    go = byte_mem::Client::UntagUserPtr(go);
    const uint64_t noffs[4] = { 0x60ULL, 0x68ULL, 0x58ULL, 0x70ULL };
    for (uint64_t no : noffs) {
        uint64_t np = 0;
        if (!cli.Read<uint64_t>(go + no, np) || !IsValidUserAddr(np)) continue;
        std::string nm = ReadCString(cli, np, 31);
        if (nm.size() >= 2) {
            bool ok = true;
            for (unsigned char ch : nm) if (ch < 32 || ch >= 127) { ok = false; break; }
            if (ok) return nm;
        }
    }
    return {};
}

static void ResolveUiCameraVtable(const byte_mem::Client& cli, uint64_t static_off, uint64_t unity_base) {
    if (IsValidPtr(g_ncam.cls_uicam)) {
        uint64_t sf = 0;
        if (cli.Read<uint64_t>(g_ncam.cls_uicam + static_off, sf) && IsValidPtr(sf)) {
            sf = byte_mem::Client::UntagUserPtr(sf);
            auto try_off = [&](uint64_t o) -> bool {
                uint64_t obj = 0, kl = 0, np = 0, nat = 0, vt = 0;
                if (!cli.Read<uint64_t>(sf + o, obj) || !IsValidPtr(obj)) return false;
                obj = byte_mem::Client::UntagUserPtr(obj);
                if (!cli.Read<uint64_t>(obj, kl) || !IsValidPtr(kl)) return false;
                if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(kl) + 0x10ULL, np) || !IsValidUserAddr(np)) return false;
                if (ReadCString(cli, np, 16) != "Camera") return false;
                if (!cli.Read<uint64_t>(obj + 0x10ULL, nat) || !IsValidPtr(nat)) return false;
                nat = byte_mem::Client::UntagUserPtr(nat);
                if (!cli.Read<uint64_t>(nat, vt) || !IsValidPtr(vt)) return false;
                g_ncam.ui_nat = nat;
                g_ncam.cam_vt = byte_mem::Client::UntagUserPtr(vt);
                return true;
            };
            if (try_off(0x88ULL)) return;
            for (uint64_t o = 0; o < 0x180ULL; o += 8ULL) if (o != 0x88ULL && try_off(o)) return;
        }
    }
    if (g_ncam.cam_vt == 0 && IsValidPtr(unity_base)) {
        g_ncam.cam_vt = byte_mem::Client::UntagUserPtr(unity_base) + 0x185A698ULL;
    }
}

struct HeroCooldowns {
    float s1_sec = 0.0f, s2_sec = 0.0f, ult_sec = 0.0f, spell_sec = 0.0f;
    bool  valid  = false;
};

static HeroCooldowns ReadHeroCooldowns(const byte_mem::Client& cli, uint64_t hero_ptr,
                                       int32_t summon_spell_id, uint32_t frame_ms) {
    HeroCooldowns out{};
    if (!IsValidPtr(hero_ptr) || frame_ms == 0U) return out;
    uint64_t cd_comp = 0, dic = 0, ents = 0;
    int32_t cnt = 0;
    if (!cli.Read<uint64_t>(hero_ptr + 0x108ULL, cd_comp) || !IsValidPtr(cd_comp)) return out;
    cd_comp = byte_mem::Client::UntagUserPtr(cd_comp);
    if (!cli.Read<uint64_t>(cd_comp + 0x18ULL, dic) || !IsValidPtr(dic)) return out;
    dic = byte_mem::Client::UntagUserPtr(dic);
    if (!cli.Read<uint64_t>(dic + 0x18ULL, ents) || !IsValidPtr(ents)) return out;
    if (!cli.Read<int32_t>(dic + 0x20ULL, cnt) || cnt <= 0) return out;
    ents = byte_mem::Client::UntagUserPtr(ents);
    const int n = std::min<int>(cnt, 24);
    struct DictEnt24 { int32_t hc; int32_t next; int32_t key; int32_t pad; uint64_t val; };
    DictEnt24 raw_ents[24];
    if (!cli.ReadRaw(ents + 0x20ULL, raw_ents, static_cast<uint32_t>(n * 24))) return out;
    out.valid = true;
    bool  has_ling_s2_8420 = false;
    float ling_s2_8420_sec = 0.0f;
    for (int i = 0; i < n; ++i) {
        if (raw_ents[i].hc < 0 || !IsValidPtr(raw_ents[i].val)) continue;
        const int32_t key = raw_ents[i].key;
        const bool is_retri_key = (key == 20020 || (key >= 23850 && key <= 23853));
        const bool is_retri_sum = (summon_spell_id == 20020 || (summon_spell_id >= 23850 && summon_spell_id <= 23853));
        const bool is_spell = (is_retri_sum && is_retri_key) || (summon_spell_id > 0 && key == summon_spell_id);
        const int32_t rem100 = (key >= 100 && key < 20000) ? (key % 100) : -1;
        const bool is_s1  = (rem100 >= 10 && rem100 <= 19);
        const bool is_s2  = (rem100 >= 20 && rem100 <= 29);
        const bool is_ult = (rem100 >= 30 && rem100 <= 39);
        const bool is_skill = (is_s1 || is_s2 || is_ult);
        if (!is_spell && !is_skill) continue;
        uint32_t cf[4] = {};
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(raw_ents[i].val) + 0x10ULL, cf, sizeof(cf))) continue;
        float rem_s = 0.0f;
        if (cf[1] > 0U && cf[1] <= 300000U && cf[3] > 0U && frame_ms >= cf[3]) {
            const uint64_t end_ms = static_cast<uint64_t>(cf[3]) + static_cast<uint64_t>(cf[1]);
            if (end_ms > static_cast<uint64_t>(frame_ms)) rem_s = static_cast<float>(end_ms - static_cast<uint64_t>(frame_ms)) * 0.001f;
        }
        if (key == 8425 || key == 8420) {
            has_ling_s2_8420 = true;
            ling_s2_8420_sec = rem_s;
        }
        if (is_spell)   out.spell_sec = std::max(out.spell_sec, rem_s);
        else if (is_s1) out.s1_sec    = std::max(out.s1_sec, rem_s);
        else if (is_s2) out.s2_sec    = std::max(out.s2_sec, rem_s);
        else if (is_ult)out.ult_sec   = std::max(out.ult_sec, rem_s);
    }
    if (has_ling_s2_8420) out.s2_sec = ling_s2_8420_sec;
    return out;
}

// Authoritative Logic-layer Ling Ground-S2 cooldown reader (LBM -> RealSelfPlayer -> SkillComp+0xD8 -> Dict+0x18: key 8420 ONLY!)
// Proven in dc_m_diag_8/9.txt: key=8420 is Ground S2 (REMOVED instantly on blade pickup!), while key=8425 is Wall S2 (stays 1.60s!).
// When LogicCoolDownComp's Dict is valid and key=8420 is absent (or expired), Ground S2 is 0.00s READY with zero 1.6s stall!
static bool ReadLogicLingS2Cd(const byte_mem::Client& cli, uint64_t lbm, uint32_t frame_ms, float& out_s2_sec) {
    if (!IsValidPtr(lbm) || frame_ms == 0U) return false;
    uint64_t self_logic = 0, lsc = 0, lcd = 0, dic = 0;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lbm) + mlbb::LogicBattleManager::kRealSelfPlayer, self_logic) || !IsValidPtr(self_logic)) return false;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(self_logic) + mlbb::LogicFighter::kSkillComp, lsc) || !IsValidPtr(lsc)) return false;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lsc) + mlbb::LogicSkillComp::kCoolDownComp, lcd) || !IsValidPtr(lcd)) return false;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lcd) + 0x18ULL, dic) || !IsValidPtr(dic)) return false;
    dic = byte_mem::Client::UntagUserPtr(dic);
    int32_t cnt = -1;
    if (!cli.Read<int32_t>(dic + 0x20ULL, cnt) || cnt < 0 || cnt > 64) return false;
    if (cnt == 0) {
        out_s2_sec = 0.0f;
        return true;
    }
    uint64_t ents = 0;
    if (!cli.Read<uint64_t>(dic + 0x18ULL, ents) || !IsValidPtr(ents)) return false;
    const int n = std::min<int>(cnt, 24);
    struct DictEnt24 { int32_t hc; int32_t next; int32_t key; int32_t pad; uint64_t val; };
    DictEnt24 raw_ents[24];
    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(ents) + 0x20ULL, raw_ents, static_cast<uint32_t>(n * 24))) return false;
    for (int i = 0; i < n; ++i) {
        if (raw_ents[i].hc < 0 || !IsValidPtr(raw_ents[i].val)) continue;
        if (raw_ents[i].key != 8420) continue; // ONLY Ground S2 (8420)! Never fall back to Wall S2 (8425)!
        uint32_t cf[4] = {};
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(raw_ents[i].val) + 0x10ULL, cf, sizeof(cf))) return false;
        float rem_s = 0.0f;
        if (cf[1] > 0U && cf[1] <= 300000U && cf[3] > 0U && frame_ms >= cf[3]) {
            const uint64_t end_ms = static_cast<uint64_t>(cf[3]) + static_cast<uint64_t>(cf[1]);
            if (end_ms > static_cast<uint64_t>(frame_ms)) rem_s = static_cast<float>(end_ms - static_cast<uint64_t>(frame_ms)) * 0.001f;
        }
        out_s2_sec = rem_s;
        return true;
    }
    // Dict valid & key=8420 absent -> Ground S2 was reset on blade pickup (0.00s READY!)
    out_s2_sec = 0.0f;
    return true;
}

// =========================================================================
// Hero/Spell Tables + Smooth Pos + Auto Ling Sword Tracker (Zero Hooks!)
// =========================================================================
static const char* LookupHeroNameById(uint32_t id) {
    switch (id) {
        case 1: return "Miya";        case 2: return "Balmond";      case 3: return "Saber";
        case 4: return "Alice";       case 5: return "Nana";         case 6: return "Tigreal";
        case 7: return "Alucard";     case 8: return "Karina";       case 9: return "Akai";
        case 10: return "Franco";     case 11: return "Bane";        case 12: return "Bruno";
        case 13: return "Clint";      case 14: return "Rafaela";     case 15: return "Eudora";
        case 16: return "Zilong";     case 17: return "Fanny";       case 18: return "Layla";
        case 19: return "Minotaur";   case 20: return "Lolita";      case 21: return "Hayabusa";
        case 22: return "Freya";      case 23: return "Gord";        case 24: return "Natalia";
        case 25: return "Kagura";     case 26: return "Chou";        case 27: return "Sun";
        case 28: return "Alpha";      case 29: return "Ruby";        case 30: return "Yi Sun-shin";
        case 31: return "Moskov";     case 32: return "Johnson";     case 33: return "Cyclops";
        case 34: return "Estes";      case 35: return "Hilda";       case 36: return "Aurora";
        case 37: return "Lapu-Lapu";  case 38: return "Vexana";      case 39: return "Roger";
        case 40: return "Karrie";     case 41: return "Gatotkaca";   case 42: return "Harley";
        case 43: return "Irithel";    case 44: return "Grock";       case 45: return "Argus";
        case 46: return "Odette";     case 47: return "Lancelot";    case 48: return "Diggie";
        case 49: return "Hylos";      case 50: return "Zhask";       case 51: return "Helcurt";
        case 52: return "Pharsa";     case 53: return "Lesley";      case 54: return "Jawhead";
        case 55: return "Angela";     case 56: return "Gusion";      case 57: return "Valir";
        case 58: return "Martis";     case 59: return "Uranus";      case 60: return "Hanabi";
        case 61: return "Chang'e";    case 62: return "Kaja";        case 63: return "Selena";
        case 64: return "Aldous";     case 65: return "Claude";      case 66: return "Vale";
        case 67: return "Leomord";    case 68: return "Lunox";       case 69: return "Hanzo";
        case 70: return "Belerick";   case 71: return "Kimmy";       case 72: return "Thamuz";
        case 73: return "Harith";     case 74: return "Minsitthar";  case 75: return "Kadita";
        case 76: return "Faramis";    case 77: return "Badang";      case 78: return "Khufra";
        case 79: return "Granger";    case 80: return "Guinevere";   case 81: return "Esmeralda";
        case 82: return "Terizla";    case 83: return "X.Borg";      case 84: return "Ling";
        case 85: return "Dyrroth";    case 86: return "Lylia";       case 87: return "Baxia";
        case 88: return "Masha";      case 89: return "Wanwan";      case 90: return "Silvanna";
        case 91: return "Cecilion";   case 92: return "Carmilla";    case 93: return "Atlas";
        case 94: return "Popol";      case 95: return "Yu Zhong";    case 96: return "Luo Yi";
        case 97: return "Benedetta";  case 98: return "Khaleed";     case 99: return "Barats";
        case 100: return "Brody";     case 101: return "Yve";        case 102: return "Mathilda";
        case 103: return "Paquito";   case 104: return "Gloo";       case 105: return "Beatrix";
        case 106: return "Phoveus";   case 107: return "Natan";      case 108: return "Aulus";
        case 109: return "Aamon";     case 110: return "Valentina";  case 111: return "Edith";
        case 112: return "Floryn";    case 113: return "Yin";        case 114: return "Melissa";
        case 115: return "Xavier";    case 116: return "Julian";     case 117: return "Fredrinn";
        case 118: return "Joy";       case 119: return "Arlott";     case 120: return "Novaria";
        case 121: return "Ixia";      case 122: return "Nolan";      case 123: return "Cici";
        case 124: return "Chip";      case 125: return "Zhuxin";     case 126: return "Suyou";
        case 127: return "Lukas";     case 128: return "Kalea";
        default: return nullptr;
    }
}

static const char* GetBattleSpellShortName(int32_t spell_id) {
    switch (spell_id) {
        case 20010: return "Execute";
        case 20020: case 23850: case 23851: case 23852: case 23853: return "Retri";
        case 20030: return "Inspire";
        case 20040: return "Sprint";
        case 20050: return "Revitalize";
        case 20060: return "Aegis";
        case 20070: return "Petrify";
        case 20080: return "Purify";
        case 20100: return "Flicker";
        case 20140: return "Arrival";
        case 20150: return "Vengeance";
        case 20160: return "Flameshot";
        default:    return nullptr;
    }
}

static bool ReadSmoothEntityPos(const byte_mem::Client& cli, uint64_t ent, byte_mem::Vec3& out_pos) {
    byte_mem::Vec3 cache_pos{}, unity_pos{};
    if (!cli.Read(ent + mlbb::ShowEntity::kCachePosition, cache_pos) ||
        !std::isfinite(cache_pos.x) || !std::isfinite(cache_pos.z)) return false;
    if (cli.Read(ent + mlbb::ShowEntity::kUnityCachePosition, unity_pos) &&
        std::isfinite(unity_pos.x) && std::isfinite(unity_pos.z)) {
        const float dx = unity_pos.x - cache_pos.x;
        const float dz = unity_pos.z - cache_pos.z;
        if ((dx * dx + dz * dz) < 16.0f && (std::fabs(unity_pos.x) > 0.01f || std::fabs(unity_pos.z) > 0.01f)) {
            out_pos = unity_pos;
            return true;
        }
    }
    out_pos = cache_pos;
    return true;
}

enum class SwordPosEnc : uint8_t {
    NONE           = 0,
    FLOAT_XYZ      = 1,  // float x, y, z (12B)
    FLOAT_XZ       = 2,  // float x, z (8B)
    DOUBLE_XYZ     = 3,  // double x, y, z (24B)
    DOUBLE_XZ      = 4,  // double x, z (16B)
    FIXED1000_XYZ  = 5,  // int32 x, y, z / 1000.0f
    FIXED1000_XZ   = 6,  // int32 x, z / 1000.0f
    FIXED10000_XYZ = 7,  // int32 x, y, z / 10000.0f
    FIXED10000_XZ  = 8,  // int32 x, z / 10000.0f
    FIX64_Q16_XZ   = 9,  // int64 x, z / 65536.0
    FIX64_Q32_XZ   = 10  // int64 x, z / 4294967296.0
};

struct LingMemLock {
    bool        valid        = false;
    uint64_t    container    = 0; // Live Mono List<T> or Dictionary<K,V> object pointer
    bool        is_dict      = false;
    uint32_t    dict_stride  = 24;
    uint32_t    dict_val_off = 16;
    uint32_t    sub_ptr_off  = 0; // 0 = inline on element, >0 = follow ptr at elem+sub_ptr_off
    uint32_t    pos_off      = 0;
    SwordPosEnc pos_enc      = SwordPosEnc::NONE;
    std::string tag;
    void Reset() {
        valid = false; container = 0; is_dict = false;
        sub_ptr_off = 0; pos_off = 0; pos_enc = SwordPosEnc::NONE; tag.clear();
    }
};

struct ContainerSnapEntry {
    std::string label;
    uint64_t    obj_ptr = 0;
    bool        is_dict = false;
    int32_t     size    = 0;
};

struct LingSwordTracker {
    static constexpr int32_t kVerifiedEffectSwordId = 8451; // Proven 4/4 in LSkillComp+0x110 (LogicEffect +0x28->+0x110 f64XZ, lives for full ground duration!)
    static constexpr int32_t kVerifiedSwordSkillId  = 8452; // 1-tick spawner fallback in LSkillComp+0x018 (+0x28->+0xF8 f64XZ)

    bool           ult_was_ready   = false;
    bool           ult_inited      = false;
    float          prev_ult_sec    = 0.0f;
    bool           ult_pending_lnd = false;
    bool           ult_peak_snap   = false;
    int64_t        ult_cast_ms     = 0;
    int64_t        dash_unlock_ms  = 0;
    int64_t        geo_expire_ms   = 0;
    int64_t        first_sword_ms  = 0;
    int64_t        last_sword_ms   = 0;

    // Primary: Live Persistent id==8451 Ground Swords (LSkillComp+0x110 List<LogicEffect>)
    bool                  live_8451_active        = false;
    int64_t               live_8451_first_ms      = 0;
    int64_t               live_8451_last_ms       = 0;
    int                   live_8451_pickups       = 0;
    int64_t               s2_reset_override_until = 0; // Set on confirmed live blade pickup -> bypasses stale ShowCoolDownComp 2.08s lag!
    std::vector<uint64_t> prev_live_8451_ptrs;

    // Latched Real-Memory id==8452 Ground Swords (survives after the 1-tick ~66ms spawner exits LSkillComp+0x018!)
    struct LatchedSword {
        uint64_t       ent_ptr   = 0;
        byte_mem::Vec3 pos{};
        bool           collected = false;
        int            attempts  = 0;
    };
    LatchedSword   latched[4]{};
    int            latched_count       = 0;
    bool           latched_active      = false;
    int64_t        latched_at_ms       = 0;
    int64_t        latched_expire_ms   = 0;
    byte_mem::Vec3 latched_center{};
    int            pending_latch_idx    = -1;
    int64_t        pending_latch_ms     = 0;
    byte_mem::Vec3 pending_latch_from{};
    byte_mem::Vec3 pending_last_pos{};
    float          pending_min_dist     = 99.0f;
    bool           pending_dash_started = false;
    bool           pending_hit_sword    = false;
    int64_t        pending_last_move_ms = 0;
    int64_t        pickup_settle_until  = 0; // Brief 22ms deceleration tail after true landing so Dash #N+1 aims from 100% stopped spot!
    std::string    latched_src_tag     = "MEM (8451)";
    std::string    last_latch_summary;

    // Optional Geo Fallback (only if 0 real id==8452 blades ever appeared)
    byte_mem::Vec3 geo_center{};
    struct GeoSword { byte_mem::Vec3 pos{}; bool collected = false; int attempts = 0; };
    GeoSword       geo[4]{};
    bool           geo_active      = false;
    int            pending_geo_idx = -1;
    int64_t        pending_geo_ms  = 0;
    byte_mem::Vec3 pending_dash_from{};

    LingMemLock                 mem_lock{};
    std::unordered_set<int32_t> learned_sword_ids{ kVerifiedSwordSkillId };
    std::unordered_set<int32_t> non_sword_ids;
    std::unordered_map<uint64_t, int32_t> pre_ult_sizes;

    // Self walking-velocity & segment-pickup tracker
    byte_mem::Vec3 prev_self_pos{};
    int64_t        prev_self_ms    = 0;
    bool           has_prev_self   = false;
    float          self_vx         = 0.0f;
    float          self_vz         = 0.0f;

    uint64_t       last_dashed_ptr = 0;
    int64_t        last_dashed_ms  = 0;

    void ClearLive8451() {
        live_8451_active = false;
        live_8451_first_ms = live_8451_last_ms = s2_reset_override_until = 0;
        live_8451_pickups = 0;
        prev_live_8451_ptrs.clear();
        last_dashed_ptr = 0;
        last_dashed_ms = 0;
    }

    void ClearLatched() {
        latched_count = 0;
        latched_active = false;
        latched_at_ms = latched_expire_ms = pending_latch_ms = pending_last_move_ms = pickup_settle_until = 0;
        pending_latch_idx = -1;
        pending_min_dist = 99.0f;
        pending_dash_started = false;
        pending_hit_sword = false;
        latched_center = byte_mem::Vec3{};
        pending_latch_from = byte_mem::Vec3{};
        pending_last_pos = byte_mem::Vec3{};
        for (int i = 0; i < 4; ++i) latched[i] = LatchedSword{};
    }

    void Reset() {
        ult_was_ready = ult_inited = ult_pending_lnd = ult_peak_snap = geo_active = false;
        prev_ult_sec = 0.0f;
        ult_cast_ms = dash_unlock_ms = geo_expire_ms = first_sword_ms = last_sword_ms = last_dashed_ms = pending_geo_ms = prev_self_ms = 0;
        last_dashed_ptr = 0;
        pending_geo_idx = -1;
        has_prev_self = false;
        geo_center = byte_mem::Vec3{};
        prev_self_pos = byte_mem::Vec3{};
        self_vx = self_vz = 0.0f;
        ClearLive8451();
        ClearLatched();
        last_latch_summary.clear();
        mem_lock.Reset();
        learned_sword_ids.clear();
        learned_sword_ids.insert(kVerifiedSwordSkillId);
        non_sword_ids.clear();
        pre_ult_sizes.clear();
        for (int i = 0; i < 4; ++i) geo[i] = GeoSword{};
    }

    void UpdateSelfVelocity(const byte_mem::Vec3& cur, int64_t now_ms) {
        if (has_prev_self && prev_self_ms > 0 && now_ms > prev_self_ms && (now_ms - prev_self_ms) <= 120) {
            const float dt = static_cast<float>(now_ms - prev_self_ms) * 0.001f;
            const float dx = cur.x - prev_self_pos.x;
            const float dz = cur.z - prev_self_pos.z;
            const float step_d = std::hypot(dx, dz);
            // Smooth walking velocity only (ignore S2 dash jumps > 1.4m/tick!)
            if (step_d <= 1.4f && dt >= 0.002f) {
                const float vx = std::clamp(dx / dt, -7.0f, 7.0f);
                const float vz = std::clamp(dz / dt, -7.0f, 7.0f);
                self_vx = self_vx * 0.60f + vx * 0.40f;
                self_vz = self_vz * 0.60f + vz * 0.40f;
            } else {
                self_vx = self_vz = 0.0f;
            }
        } else {
            self_vx = self_vz = 0.0f;
        }
        prev_self_pos = cur;
        prev_self_ms  = now_ms;
        has_prev_self = true;
    }

    void SpawnGeoCross(const byte_mem::Vec3& center, float radius, float angle_deg, int64_t now_ms, int64_t unlock_ms) {
        geo_center = center;
        const float base_rad = angle_deg * 0.0174532925f;
        for (int i = 0; i < 4; ++i) {
            const float a = base_rad + static_cast<float>(i) * 1.5707963268f;
            geo[i].pos = byte_mem::Vec3{ center.x + std::cos(a) * radius, center.y, center.z + std::sin(a) * radius };
            geo[i].collected = false;
            geo[i].attempts = 0;
        }
        pending_geo_idx = -1;
        geo_active = true;
        dash_unlock_ms = unlock_ms;
        geo_expire_ms = now_ms + 8000;
    }
};

// Shortest XZ distance from point P to segment A->B (catches high-speed S2 dash pass-through pickups!)
static float DistPointToSegXZ(const byte_mem::Vec3& a, const byte_mem::Vec3& b, const byte_mem::Vec3& p) {
    const float abx = b.x - a.x, abz = b.z - a.z;
    const float apx = p.x - a.x, apz = p.z - a.z;
    const float ab2 = abx * abx + abz * abz;
    if (ab2 < 1e-6f) return std::hypot(apx, apz);
    const float t = std::clamp((apx * abx + apz * abz) / ab2, 0.0f, 1.0f);
    const float cx = a.x + abx * t;
    const float cz = a.z + abz * t;
    return std::hypot(p.x - cx, p.z - cz);
}

static bool DecodePosFromBuf(const uint8_t* buf, size_t buf_sz, uint32_t off, SwordPosEnc enc, byte_mem::Vec3& out) {
    if (enc == SwordPosEnc::FLOAT_XYZ) {
        if (off + 12U > buf_sz) return false;
        float v[3] = {}; std::memcpy(v, buf + off, 12);
        if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2]) || std::fabs(v[1]) > 5.0f) return false;
        out = { v[0], v[1], v[2] }; return true;
    }
    if (enc == SwordPosEnc::FLOAT_XZ) {
        if (off + 8U > buf_sz) return false;
        float v[2] = {}; std::memcpy(v, buf + off, 8);
        if (!std::isfinite(v[0]) || !std::isfinite(v[1])) return false;
        out = { v[0], 0.0f, v[1] }; return true;
    }
    if (enc == SwordPosEnc::DOUBLE_XYZ) {
        if (off + 24U > buf_sz) return false;
        double v[3] = {}; std::memcpy(v, buf + off, 24);
        if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2]) || std::fabs(v[1]) > 5.0) return false;
        out = { static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]) }; return true;
    }
    if (enc == SwordPosEnc::DOUBLE_XZ) {
        if (off + 16U > buf_sz) return false;
        double v[2] = {}; std::memcpy(v, buf + off, 16);
        if (!std::isfinite(v[0]) || !std::isfinite(v[1])) return false;
        out = { static_cast<float>(v[0]), 0.0f, static_cast<float>(v[1]) }; return true;
    }
    if (enc == SwordPosEnc::FIXED1000_XYZ) {
        if (off + 12U > buf_sz) return false;
        int32_t v[3] = {}; std::memcpy(v, buf + off, 12);
        out = { v[0] * 0.001f, v[1] * 0.001f, v[2] * 0.001f };
        return std::fabs(out.y) <= 5.0f;
    }
    if (enc == SwordPosEnc::FIXED1000_XZ) {
        if (off + 8U > buf_sz) return false;
        int32_t v[2] = {}; std::memcpy(v, buf + off, 8);
        out = { v[0] * 0.001f, 0.0f, v[1] * 0.001f }; return true;
    }
    if (enc == SwordPosEnc::FIXED10000_XYZ) {
        if (off + 12U > buf_sz) return false;
        int32_t v[3] = {}; std::memcpy(v, buf + off, 12);
        out = { v[0] * 0.0001f, v[1] * 0.0001f, v[2] * 0.0001f };
        return std::fabs(out.y) <= 5.0f;
    }
    if (enc == SwordPosEnc::FIXED10000_XZ) {
        if (off + 8U > buf_sz) return false;
        int32_t v[2] = {}; std::memcpy(v, buf + off, 8);
        out = { v[0] * 0.0001f, 0.0f, v[1] * 0.0001f }; return true;
    }
    if (enc == SwordPosEnc::FIX64_Q16_XZ) {
        if (off + 16U > buf_sz) return false;
        int64_t v[2] = {}; std::memcpy(v, buf + off, 16);
        out = { static_cast<float>(static_cast<double>(v[0]) / 65536.0), 0.0f,
                static_cast<float>(static_cast<double>(v[1]) / 65536.0) }; return true;
    }
    if (enc == SwordPosEnc::FIX64_Q32_XZ) {
        if (off + 16U > buf_sz) return false;
        int64_t v[2] = {}; std::memcpy(v, buf + off, 16);
        out = { static_cast<float>(static_cast<double>(v[0]) / 4294967296.0), 0.0f,
                static_cast<float>(static_cast<double>(v[1]) / 4294967296.0) }; return true;
    }
    return false;
}

static bool ReadEncodedSwordPos(const byte_mem::Client& cli, uint64_t elem,
                                uint32_t sub_ptr_off, uint32_t pos_off,
                                SwordPosEnc enc, byte_mem::Vec3& out) {
    if (!IsValidPtr(elem) || enc == SwordPosEnc::NONE) return false;
    uint64_t base = byte_mem::Client::UntagUserPtr(elem);
    if (sub_ptr_off > 0U) {
        uint64_t sub = 0;
        if (!cli.Read<uint64_t>(base + sub_ptr_off, sub) || !IsValidPtr(sub)) return false;
        base = byte_mem::Client::UntagUserPtr(sub);
    }
    uint8_t raw[24] = {};
    const uint32_t need = (enc == SwordPosEnc::DOUBLE_XYZ) ? 24U
                        : (enc == SwordPosEnc::DOUBLE_XZ || enc == SwordPosEnc::FIX64_Q16_XZ || enc == SwordPosEnc::FIX64_Q32_XZ) ? 16U
                        : (enc == SwordPosEnc::FLOAT_XYZ || enc == SwordPosEnc::FIXED1000_XYZ || enc == SwordPosEnc::FIXED10000_XYZ) ? 12U
                        : 8U;
    if (!cli.ReadRaw(base + pos_off, raw, need)) return false;
    return DecodePosFromBuf(raw, need, 0U, enc, out);
}

static void ReadDictPtrValues(const byte_mem::Client& cli, uint64_t dict_obj, uint32_t stride, uint32_t val_off,
                              std::vector<uint64_t>& out, size_t max_n = 64) {
    out.clear();
    if (!IsValidPtr(dict_obj) || stride < 16U || val_off + 8U > stride) return;
    dict_obj = byte_mem::Client::UntagUserPtr(dict_obj);
    uint64_t ents = 0; int32_t cnt = 0;
    if (!cli.Read<uint64_t>(dict_obj + 0x18ULL, ents) || !IsValidPtr(ents)) return;
    if (!cli.Read<int32_t>(dict_obj + 0x20ULL, cnt) || cnt <= 0 || cnt > 256) return;
    const size_t n = std::min<size_t>(static_cast<size_t>(cnt), max_n);
    std::vector<uint8_t> buf(n * stride, 0U);
    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(ents) + 0x20ULL, buf.data(), static_cast<uint32_t>(buf.size()))) return;
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        int32_t hc = -1; uint64_t vp = 0;
        std::memcpy(&hc, buf.data() + i * stride, 4);
        if (hc < 0) continue;
        std::memcpy(&vp, buf.data() + i * stride + val_off, 8);
        if (IsValidPtr(vp)) out.push_back(byte_mem::Client::UntagUserPtr(vp));
    }
}

static bool IsKnownNonSwordLingId(int32_t sk_id) {
    if (sk_id <= 0) return true;
    switch (sk_id) {
        case 8400: case 8410: case 8411: case 8420: case 8421:
        case 8426: case 8428: case 8430: case 8431: case 8433:
        case 8499:
            return true;
        default:
            return (sk_id >= 20000 && sk_id <= 29999);
    }
}

// Verified Latched Real-Memory Ling Sword Detector (Stage 4.2):
//  1) Captures MLBB's 1-tick (~66ms) id==8452 LogicSkill spawners from LSkillComp+0x018 (+0x28->+0xF8 f64XZ)
//  2) Latches all 4 exact rotated ground sword coords for 8.2s (since ground swords NEVER move after landing!)
//  3) Tracks pickups via exact point-to-segment pass-through distance (<= 1.65m) + 55ms slide-settle for dead-center chaining!
static void DetectLingSwords(const byte_mem::Client& cli, uint64_t lbm, uint64_t local_show,
                             const byte_mem::Vec3& prev_pos, const byte_mem::Vec3& self_pos,
                             const std::vector<EnemySnap>& enemies,
                             const OverlayConfig& cfg, int64_t now_ms, bool s2_ready,
                             LingSwordTracker& lt, std::vector<LingSwordSnap>& out_swords,
                             std::string& out_source) {
    out_swords.clear();
    out_source = "STANDBY";

    // Resolve local Ling LogicSkillComp once
    uint64_t lsc = 0;
    if (IsValidPtr(lbm)) {
        uint64_t self_logic = 0;
        if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lbm) + mlbb::LogicBattleManager::kRealSelfPlayer, self_logic) &&
            IsValidPtr(self_logic)) {
            uint64_t tmp_lsc = 0;
            if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(self_logic) + mlbb::LogicFighter::kSkillComp, tmp_lsc) &&
                IsValidPtr(tmp_lsc)) {
                lsc = byte_mem::Client::UntagUserPtr(tmp_lsc);
            }
        }
    }

    struct RawCand { uint64_t ptr; byte_mem::Vec3 pos; };
    std::vector<RawCand> fresh;
    fresh.reserve(4);
    const char* fresh_tag = "MEM (8451)";

    // -------------------------------------------------------------------------
    // Source 1A (Primary): LSkillComp+0x110 (LogicEffect id==8451, +0x28->+0x110 f64XZ)
    // Lives ~60ms on landing -> MUST be latched immediately!
    // -------------------------------------------------------------------------
    if (lsc != 0ULL) {
        uint64_t leff_list = 0;
        if (cli.Read<uint64_t>(lsc + 0x110ULL, leff_list) && IsValidPtr(leff_list)) {
            std::vector<uint64_t> effs;
            ReadMonoPointerList(cli, byte_mem::Client::UntagUserPtr(leff_list), effs, 48);
            for (uint64_t ef : effs) {
                int32_t eid = 0;
                if (!cli.Read<int32_t>(ef + 0x14ULL, eid) || eid != LingSwordTracker::kVerifiedEffectSwordId) continue;
                byte_mem::Vec3 pos{};
                if (!ReadEncodedSwordPos(cli, ef, 0x28U, 0x110U, SwordPosEnc::DOUBLE_XZ, pos)) continue;
                if (std::fabs(pos.x) < 0.001f && std::fabs(pos.z) < 0.001f) continue;
                if (std::fabs(pos.x) > 120.0f || std::fabs(pos.z) > 120.0f) continue;
                const float dist = std::hypot(pos.x - self_pos.x, pos.z - self_pos.z);
                if (dist < 0.25f || dist > 13.5f) continue;
                fresh.push_back(RawCand{ ef, pos });
                if (fresh.size() >= 4U) break;
            }
        }
    }

    // -------------------------------------------------------------------------
    // Source 1B (Co-Primary): LSkillComp+0x018 (LogicSkill id==8452, +0x28->+0xF8 f64XZ)
    // -------------------------------------------------------------------------
    if (fresh.empty() && lsc != 0ULL) {
        uint64_t lskill_list = 0;
        if (cli.Read<uint64_t>(lsc + 0x18ULL, lskill_list) && IsValidPtr(lskill_list)) {
            std::vector<uint64_t> elems;
            ReadMonoPointerList(cli, byte_mem::Client::UntagUserPtr(lskill_list), elems, 32);
            struct SkCand { uint64_t ptr; int32_t sk_id; byte_mem::Vec3 pos; };
            std::vector<SkCand> fb_cands;
            for (uint64_t el : elems) {
                int32_t sk_id = 0;
                if (!cli.Read<int32_t>(el + 0x14ULL, sk_id)) continue;
                if (sk_id == LingSwordTracker::kVerifiedSwordSkillId ||
                    lt.learned_sword_ids.find(sk_id) != lt.learned_sword_ids.end()) {
                    byte_mem::Vec3 pos{};
                    if (!ReadEncodedSwordPos(cli, el, 0x28U, 0xF8U, SwordPosEnc::DOUBLE_XZ, pos)) continue;
                    if (std::fabs(pos.x) < 0.001f && std::fabs(pos.z) < 0.001f) continue;
                    if (std::fabs(pos.x) > 120.0f || std::fabs(pos.z) > 120.0f) continue;
                    const float dist = std::hypot(pos.x - self_pos.x, pos.z - self_pos.z);
                    if (dist < 0.25f || dist > 13.5f) continue;
                    fresh.push_back(RawCand{ el, pos });
                    fresh_tag = "MEM (8452)";
                } else if (sk_id >= 8440 && sk_id <= 8498 && !IsKnownNonSwordLingId(sk_id)) {
                    byte_mem::Vec3 pos{};
                    if (ReadEncodedSwordPos(cli, el, 0x28U, 0xF8U, SwordPosEnc::DOUBLE_XZ, pos)) {
                        const float dist = std::hypot(pos.x - self_pos.x, pos.z - self_pos.z);
                        if (dist >= 1.8f && dist <= 6.5f) fb_cands.push_back(SkCand{ el, sk_id, pos });
                    }
                }
            }
            if (fresh.empty() && fb_cands.size() >= 3U) {
                std::unordered_map<int32_t, std::vector<size_t>> by_id;
                for (size_t i = 0; i < fb_cands.size(); ++i) by_id[fb_cands[i].sk_id].push_back(i);
                for (const auto& kv : by_id) {
                    if (kv.second.size() < 3U) continue;
                    std::vector<size_t> sep;
                    for (size_t idx : kv.second) {
                        bool dup = false;
                        for (size_t s : sep) {
                            if (std::hypot(fb_cands[idx].pos.x - fb_cands[s].pos.x,
                                           fb_cands[idx].pos.z - fb_cands[s].pos.z) < 2.0f) { dup = true; break; }
                        }
                        if (!dup) sep.push_back(idx);
                    }
                    if (sep.size() >= 3U && sep.size() <= 4U) {
                        lt.learned_sword_ids.insert(kv.first);
                        for (size_t idx : sep) fresh.push_back(RawCand{ fb_cands[idx].ptr, fb_cands[idx].pos });
                        fresh_tag = "MEM (8452)";
                        break;
                    }
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // Source 1C (Zero-Miss Persistent Backup): SSkillComp+0x068 (List<ShowSkill>, +0x30->+0x54 f32XZ)
    // Proven in Stage 4.3 & 4.4 logs to STILL hold all 4 exact 3.00m swords AFTER 8451/8452 exit!
    // Only queries when ult_pending_lnd is waiting (Ult+1250ms..2400ms) and no wave latched yet.
    // -------------------------------------------------------------------------
    if (fresh.empty() && !lt.latched_active && lt.ult_pending_lnd && IsValidPtr(local_show)) {
        const int64_t udt = now_ms - lt.ult_cast_ms;
        if (udt >= 1250 && udt <= 2400) {
            uint64_t ssc = 0, ss_list = 0;
            if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(local_show) + mlbb::ShowEntity::kSkillComp, ssc) &&
                IsValidPtr(ssc) &&
                cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(ssc) + 0x68ULL, ss_list) &&
                IsValidPtr(ss_list)) {
                std::vector<uint64_t> selems;
                ReadMonoPointerList(cli, byte_mem::Client::UntagUserPtr(ss_list), selems, 24);
                std::vector<RawCand> valid_ss;
                valid_ss.reserve(selems.size());
                for (uint64_t se : selems) {
                    byte_mem::Vec3 p{};
                    if (!ReadEncodedSwordPos(cli, se, 0x30U, 0x54U, SwordPosEnc::FLOAT_XZ, p)) continue;
                    if (std::fabs(p.x) < 0.05f && std::fabs(p.z) < 0.05f) continue;
                    if (std::fabs(p.x) > 120.0f || std::fabs(p.z) > 120.0f) continue;
                    const float d = std::hypot(p.x - self_pos.x, p.z - self_pos.z);
                    if (d >= 1.5f && d <= 6.5f) valid_ss.push_back(RawCand{ se, p });
                }
                std::vector<RawCand> isolated;
                for (size_t i = 0; i < valid_ss.size(); ++i) {
                    int near_cnt = 0;
                    for (size_t j = 0; j < valid_ss.size(); ++j) {
                        if (i == j) continue;
                        if (std::hypot(valid_ss[i].pos.x - valid_ss[j].pos.x, valid_ss[i].pos.z - valid_ss[j].pos.z) < 0.65f) {
                            near_cnt++;
                        }
                    }
                    if (near_cnt == 0) isolated.push_back(valid_ss[i]);
                }
                if (isolated.size() == 4U) {
                    float cx = 0.0f, cz = 0.0f;
                    for (const auto& c : isolated) { cx += c.pos.x; cz += c.pos.z; }
                    cx *= 0.25f; cz *= 0.25f;
                    bool geom_ok = (std::hypot(cx - self_pos.x, cz - self_pos.z) <= 3.0f);
                    for (const auto& c : isolated) {
                        const float r = std::hypot(c.pos.x - cx, c.pos.z - cz);
                        if (r < 2.2f || r > 3.8f) { geom_ok = false; break; }
                    }
                    if (geom_ok) {
                        fresh = std::move(isolated);
                        fresh_tag = "MEM (Show)";
                    }
                }
            }
        }
    }

    // Latch fresh wave (POOL-REUSE-PROOF: any spawn >= 850ms after previous wave ALWAYS starts a new wave!)
    if (!fresh.empty()) {
        const bool is_new_wave = (!lt.latched_active) || ((now_ms - lt.latched_at_ms) >= 850);
        if (is_new_wave) {
            lt.ClearLatched();
            lt.latched_active    = true;
            lt.latched_at_ms     = now_ms;
            lt.latched_expire_ms = now_ms + 4600; // Real MLBB ground-sword lifetime (~4.2s)
            lt.latched_center    = self_pos;
            lt.latched_src_tag   = fresh_tag;
            lt.first_sword_ms    = now_ms;
            lt.geo_active        = false;
            lt.ult_pending_lnd   = false;
        }
        for (const auto& c : fresh) {
            int match_i = -1;
            for (int i = 0; i < lt.latched_count; ++i) {
                if (lt.latched[i].ent_ptr == c.ptr ||
                    std::hypot(lt.latched[i].pos.x - c.pos.x, lt.latched[i].pos.z - c.pos.z) < 0.55f) {
                    match_i = i; break;
                }
            }
            if (match_i >= 0) {
                lt.latched[match_i].pos = c.pos;
            } else if (lt.latched_count < 4 && (now_ms - lt.latched_at_ms) < 400) {
                lt.latched[lt.latched_count].ent_ptr   = c.ptr;
                lt.latched[lt.latched_count].pos       = c.pos;
                lt.latched[lt.latched_count].collected = false;
                lt.latched[lt.latched_count].attempts  = 0;
                lt.latched_count++;
            }
        }
        lt.last_sword_ms = now_ms;
        if (lt.latched_count > 0) {
            char sb[220];
            int n = std::snprintf(sb, sizeof(sb), "cnt=%d center=(%.1f,%.1f)",
                                  lt.latched_count, lt.latched_center.x, lt.latched_center.z);
            for (int i = 0; i < lt.latched_count && n < 200; ++i) {
                n += std::snprintf(sb + n, sizeof(sb) - static_cast<size_t>(n), " [%d](%.1f,%.1f)",
                                   i, lt.latched[i].pos.x, lt.latched[i].pos.z);
            }
            lt.last_latch_summary = sb;
        }
    }

    // -------------------------------------------------------------------------
    // Emit & maintain Latched Real-Memory Swords (Primary — 0.00m accuracy!)
    // -------------------------------------------------------------------------
    if (lt.latched_active && lt.latched_count > 0) {
        const float dist_from_center = std::hypot(self_pos.x - lt.latched_center.x, self_pos.z - lt.latched_center.z);
        if (now_ms > lt.latched_expire_ms || self_pos.y > 1.35f || dist_from_center > 15.0f) {
            lt.ClearLatched();
            lt.first_sword_ms = 0;
        } else {
            // Passive pickup detection for non-pending blades (walk-over or collateral clip inside real ~0.90m hitbox)
            for (int i = 0; i < lt.latched_count; ++i) {
                if (lt.latched[i].collected || i == lt.pending_latch_idx) continue;
                const float d_now = std::hypot(lt.latched[i].pos.x - self_pos.x, lt.latched[i].pos.z - self_pos.z);
                const float d_seg = lt.has_prev_self ? DistPointToSegXZ(prev_pos, self_pos, lt.latched[i].pos) : d_now;
                if (d_now <= 0.90f || d_seg <= 0.86f) {
                    lt.latched[i].collected = true;
                    lt.s2_reset_override_until = now_ms + 900;
                }
            }

            // Ping-Adaptive True-Landing Gate:
            // NEVER unlock Dash #N+1 mid-flight! Wait until Ling completes the 3.35m lunge (moved >= 3.08m)
            // OR stops dash-speed motion for >= 42ms (>2 full 60Hz frames, immune to user walking on left stick!).
            if (lt.pending_latch_idx >= 0 && lt.pending_latch_idx < lt.latched_count) {
                const int li = lt.pending_latch_idx;
                const float d_now_p = std::hypot(lt.latched[li].pos.x - self_pos.x, lt.latched[li].pos.z - self_pos.z);
                const float d_seg_p = lt.has_prev_self ? DistPointToSegXZ(prev_pos, self_pos, lt.latched[li].pos) : d_now_p;
                lt.pending_min_dist = std::min(lt.pending_min_dist, std::min(d_now_p, d_seg_p));
                if (lt.pending_min_dist <= 0.94f) {
                    lt.pending_hit_sword = true;
                }

                const float moved   = std::hypot(self_pos.x - lt.pending_latch_from.x, self_pos.z - lt.pending_latch_from.z);
                const float frame_d = std::hypot(self_pos.x - lt.pending_last_pos.x, self_pos.z - lt.pending_last_pos.z);
                if (moved >= 0.45f) lt.pending_dash_started = true;
                // A real 60Hz dash frame jumps ~0.33m; walking is <= 0.075m/frame.
                // Using 0.11m threshold detects dash stop cleanly even when user holds movement joystick!
                if (frame_d >= 0.11f) {
                    lt.pending_last_move_ms = now_ms;
                    lt.pending_last_pos     = self_pos;
                }
                const int64_t dt_ms       = now_ms - lt.pending_latch_ms;
                const int64_t quiet_ms    = (lt.pending_last_move_ms > 0) ? (now_ms - lt.pending_last_move_ms) : 0;
                const bool full_lunge     = (moved >= 3.08f);
                const bool wall_stopped   = lt.pending_dash_started && (moved >= 1.90f) && (quiet_ms >= 42);
                const bool no_move_to     = (!lt.pending_dash_started && dt_ms >= 230);
                const bool hard_cap       = (dt_ms >= 420);

                if (full_lunge || wall_stopped || no_move_to || hard_cap) {
                    const float d_dash_seg = DistPointToSegXZ(lt.pending_latch_from, self_pos, lt.latched[li].pos);
                    const float best_d     = std::min(lt.pending_min_dist, d_dash_seg);
                    if (lt.pending_dash_started && (lt.pending_hit_sword || best_d <= 0.94f)) {
                        // Confirmed real hitbox pickup -> mark collected & arm one-shot Normal-CD S2 reset override!
                        lt.latched[li].collected   = true;
                        lt.s2_reset_override_until = now_ms + 900;
                        lt.pickup_settle_until     = now_ms + (full_lunge ? 22 : 10);
                    } else if (lt.pending_dash_started) {
                        // Confirmed MISS (best_d > 0.94m): keep sword alive & respect real S2 cooldown!
                        lt.s2_reset_override_until = 0;
                        lt.pickup_settle_until     = now_ms + 25;
                    }
                    lt.pending_latch_idx    = -1;
                    lt.pending_min_dist     = 99.0f;
                    lt.pending_dash_started = false;
                    lt.pending_hit_sword    = false;
                    lt.pending_last_move_ms = 0;
                }
            }

            for (int i = 0; i < lt.latched_count; ++i) {
                if (lt.latched[i].collected) continue;
                const float d = std::hypot(lt.latched[i].pos.x - self_pos.x, lt.latched[i].pos.z - self_pos.z);
                LingSwordSnap sw{};
                sw.ent_ptr        = static_cast<uint64_t>(i + 1);
                sw.world_pos      = lt.latched[i].pos;
                sw.dist_m         = d;
                sw.from_mem       = true;
                sw.from_live_8451 = false;
                sw.in_range       = (d <= cfg.ling_max_range);
                out_swords.push_back(sw);
            }
            if (out_swords.empty()) {
                lt.ClearLatched();
                lt.first_sword_ms = 0;
            } else {
                lt.geo_active = false;
                out_source = lt.latched_src_tag;
            }
        }
    }

    // -------------------------------------------------------------------------
    // Optional Geometric Cross Fallback (ONLY if enabled AND 0 real swords exist)
    // -------------------------------------------------------------------------
    if (out_swords.empty() && cfg.ling_geo_fallback && lt.geo_active) {
        const float dist_from_center = std::hypot(self_pos.x - lt.geo_center.x, self_pos.z - lt.geo_center.z);
        if (now_ms > lt.geo_expire_ms || self_pos.y > 1.35f || dist_from_center > 14.0f) {
            lt.geo_active = false;
            lt.pending_geo_idx = -1;
        } else {
            if (lt.pending_geo_idx >= 0 && lt.pending_geo_idx < 4) {
                const int gi = lt.pending_geo_idx;
                const float d_now = std::hypot(lt.geo[gi].pos.x - self_pos.x, lt.geo[gi].pos.z - self_pos.z);
                const float moved = std::hypot(self_pos.x - lt.pending_dash_from.x, self_pos.z - lt.pending_dash_from.z);
                const int64_t dt_ms = now_ms - lt.pending_geo_ms;
                if (d_now <= 2.10f || (moved >= 2.25f && dt_ms >= 135)) {
                    lt.geo[gi].collected = true;
                    lt.pending_geo_idx = -1;
                } else if (dt_ms >= 260 && s2_ready) {
                    if (moved >= 0.70f || lt.geo[gi].attempts >= 2) lt.geo[gi].collected = true;
                    lt.pending_geo_idx = -1;
                }
            }
            for (int i = 0; i < 4; ++i) {
                if (lt.geo[i].collected) continue;
                const float d = std::hypot(lt.geo[i].pos.x - self_pos.x, lt.geo[i].pos.z - self_pos.z);
                if (d <= 1.85f) {
                    lt.geo[i].collected = true;
                    continue;
                }
                LingSwordSnap sw{};
                sw.ent_ptr        = static_cast<uint64_t>(i + 1);
                sw.world_pos      = lt.geo[i].pos;
                sw.dist_m         = d;
                sw.from_mem       = false;
                sw.from_live_8451 = false;
                sw.in_range       = (d <= cfg.ling_max_range);
                out_swords.push_back(sw);
            }
            if (out_swords.empty()) lt.geo_active = false;
            else out_source = "GEO (Fallback)";
        }
    }

    if (out_swords.empty()) return;

    // Order swords strictly nearest-first along perimeter (3.0m -> 4.24m -> 4.24m -> 4.24m)
    byte_mem::Vec3 en_ref = self_pos;
    bool has_en_ref = false;
    float best_ed = 14.0f;
    for (const auto& e : enemies) {
        if (e.dist_m < best_ed) { best_ed = e.dist_m; en_ref = e.world_pos; has_en_ref = true; }
    }

    std::vector<LingSwordSnap> ordered;
    ordered.reserve(out_swords.size());
    std::vector<bool> used(out_swords.size(), false);
    byte_mem::Vec3 cur = self_pos;
    for (size_t step = 0; step < out_swords.size(); ++step) {
        int best_i = -1;
        float best_sc = FLT_MAX;
        for (size_t i = 0; i < out_swords.size(); ++i) {
            if (used[i]) continue;
            const float d_cur = std::hypot(out_swords[i].world_pos.x - cur.x, out_swords[i].world_pos.z - cur.z);
            const float d_en  = (step == 0 && has_en_ref)
                ? std::hypot(out_swords[i].world_pos.x - en_ref.x, out_swords[i].world_pos.z - en_ref.z) * 0.08f
                : 0.0f;
            const float sc = d_cur + d_en;
            if (sc < best_sc) { best_sc = sc; best_i = static_cast<int>(i); }
        }
        if (best_i < 0) break;
        used[static_cast<size_t>(best_i)] = true;
        out_swords[static_cast<size_t>(best_i)].order = static_cast<int>(step) + 1;
        cur = out_swords[static_cast<size_t>(best_i)].world_pos;
        ordered.push_back(out_swords[static_cast<size_t>(best_i)]);
    }
    out_swords.swap(ordered);
}

// =========================================================================
// External Room Info Reader (Ported from jni/MLBB_RoomInfo.h — Zero Hooks!)
// Supports Draft/Hero-Pick/Loading (SystemData::RoomData) AND Live Battle (FightPlayerData)
// =========================================================================
static std::string FormatRankFromId(uint32_t rank_id, uint32_t myth_pts, bool is_bot) {
    if (rank_id == 0) return is_bot ? "Bot" : "Unranked";
    if (rank_id >= 136) {
        const uint32_t stars = (myth_pts > 0 && myth_pts < 10000) ? myth_pts : (rank_id - 135);
        const char* tier = (stars >= 100) ? "Immortal"
                         : (stars >= 50)  ? "Glory"
                         : (stars >= 25)  ? "Honor"
                                          : "Mythic";
        char b[48];
        if (stars > 0) std::snprintf(b, sizeof(b), "%s *%u", tier, stars);
        else           std::snprintf(b, sizeof(b), "Mythic");
        return b;
    }
    struct TierBand { uint32_t startId; uint32_t divs; uint32_t starsPerDiv; const char* name; };
    static constexpr TierBand kBands[] = {
        {   1, 3, 3, "Warrior"     },
        {  12, 3, 4, "Elite"       },
        {  27, 4, 4, "Master"      },
        {  47, 5, 4, "Grandmaster" },
        {  72, 5, 5, "Epic"        },
        { 102, 5, 5, "Legend"      },
    };
    static const char* kRoman[5] = { "V", "IV", "III", "II", "I" };
    for (size_t i = 0; i < sizeof(kBands) / sizeof(kBands[0]); ++i) {
        const uint32_t nextStart = (i + 1 < sizeof(kBands) / sizeof(kBands[0])) ? kBands[i + 1].startId : 136;
        if (rank_id >= kBands[i].startId && rank_id < nextStart) {
            const uint32_t off      = rank_id - kBands[i].startId;
            const uint32_t stride   = kBands[i].starsPerDiv + 1;
            const uint32_t dIdx     = std::min(off / stride, kBands[i].divs - 1);
            const uint32_t star     = off % stride;
            const uint32_t romanIdx = (5 - kBands[i].divs) + dIdx;
            char b[48];
            std::snprintf(b, sizeof(b), "%s %s *%u", kBands[i].name, kRoman[romanIdx], star);
            return b;
        }
    }
    char b[40];
    std::snprintf(b, sizeof(b), "Rank #%u", rank_id);
    return b;
}

static std::string FormatHeroName(uint32_t hero_id) {
    if (hero_id == 0) return "-";
    const char* nm = LookupHeroNameById(hero_id);
    if (nm) return nm;
    char b[24];
    std::snprintf(b, sizeof(b), "Hero#%u", hero_id);
    return b;
}

static RoomInfoSnap ReadExternalRoomInfo(const byte_mem::Client& cli, const MlbbTypeCache& tc,
                                         uint64_t bm, uint64_t lbm, int32_t local_camp) {
    RoomInfoSnap snap{};
    snap.self_camp = (local_camp > 0 && local_camp <= 4) ? static_cast<uint32_t>(local_camp) : 1U;
    constexpr uint64_t kMaxRobotUid = 100000ULL;

    // 1. Pre-Match / Draft / Loading Screen: probe SystemData static fields for MonoList<RoomData>
    if (IsValidPtr(tc.cls_sysdata)) {
        uint64_t sd_sf = 0;
        if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(tc.cls_sysdata) + tc.static_off, sd_sf) && IsValidPtr(sd_sf)) {
            sd_sf = byte_mem::Client::UntagUserPtr(sd_sf);
            uint64_t raw_f[128] = {};
            if (cli.ReadRaw(sd_sf, raw_f, sizeof(raw_f))) {
                std::vector<uint64_t> rlist;
                for (int i = 0; i < 128; ++i) {
                    if (!IsValidPtr(raw_f[i])) continue;
                    const uint64_t obj = byte_mem::Client::UntagUserPtr(raw_f[i]);
                    int32_t sz = 0;
                    uint64_t items = 0;
                    if (!cli.Read<uint64_t>(obj + mlbb::MonoList::kItems, items) || !IsValidPtr(items)) continue;
                    if (!cli.Read<int32_t>(obj + mlbb::MonoList::kSize, sz) || sz < 1 || sz > 20) continue;
                    uint64_t first = 0;
                    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(items) + mlbb::MonoList::kArrayFirstElement, first) ||
                        !IsValidPtr(first)) continue;
                    uint64_t kls = 0, np = 0;
                    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(first), kls) || !IsValidPtr(kls)) continue;
                    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(kls) + mlbb::Il2Cpp::kClassNameOff, np)) continue;
                    if (ReadCString(cli, np, 20) != "RoomData") continue;
                    ReadMonoPointerList(cli, obj, rlist, 20);
                    if (!rlist.empty()) { snap.source_name = "RoomData (Draft/Live)"; break; }
                }

                for (uint64_t rd : rlist) {
                    RoomPlayerSnap e{};
                    cli.Read<uint64_t>(rd + mlbb_ext::RoomData::kUid, e.uid);
                    cli.Read<uint32_t>(rd + mlbb_ext::RoomData::kZoneId, e.zone_id);
                    cli.Read<uint32_t>(rd + mlbb_ext::RoomData::kCamp, e.camp);
                    cli.Read<uint32_t>(rd + mlbb_ext::RoomData::kPos, e.pos);
                    cli.Read<uint32_t>(rd + mlbb_ext::RoomData::kHeroId, e.hero_id);
                    cli.Read<uint32_t>(rd + mlbb_ext::RoomData::kBanHero, e.ban_hero_id);
                    cli.Read<int32_t>(rd + mlbb_ext::RoomData::kSummonSkillId, e.spell_id);
                    cli.Read<uint32_t>(rd + mlbb_ext::RoomData::kRankLevel, e.rank_level);
                    cli.Read<uint32_t>(rd + mlbb_ext::RoomData::kMythPoint, e.myth_point);
                    cli.Read<uint32_t>(rd + mlbb_ext::RoomData::kRoleLevel, e.role_level);
                    cli.Read<uint32_t>(rd + mlbb_ext::RoomData::kElo, e.elo);
                    cli.Read<uint32_t>(rd + mlbb_ext::RoomData::kHeroUseCount, e.hero_matches);

                    uint64_t nm_p = 0, sq_p = 0, ct_p = 0, ai_p = 0;
                    cli.Read<uint64_t>(rd + mlbb_ext::RoomData::kName, nm_p);
                    cli.Read<uint64_t>(rd + mlbb_ext::RoomData::kSquadTag, sq_p);
                    cli.Read<uint64_t>(rd + mlbb_ext::RoomData::kCountry, ct_p);
                    cli.Read<uint64_t>(rd + mlbb_ext::RoomData::kAiName, ai_p);
                    e.name      = ReadMonoString(cli, nm_p, 28);
                    e.squad_tag = ReadMonoString(cli, sq_p, 12);
                    e.country   = ReadMonoString(cli, ct_p, 8);
                    if (e.name.empty()) e.name = "Player";

                    bool b_rob = false, b_warm = false, b_fake = false;
                    cli.Read<bool>(rd + mlbb_ext::RoomData::kRobot, b_rob);
                    cli.Read<bool>(rd + mlbb_ext::RoomData::kWarmBattleAIRobot, b_warm);
                    cli.Read<bool>(rd + mlbb_ext::RoomData::kFakeRole, b_fake);
                    if (b_warm) snap.is_warm_rank = true;
                    const bool uid_rob   = (e.uid > 0 && e.uid <= kMaxRobotUid);
                    const bool zero_zone = (e.zone_id == 0 && e.uid < 1000000ULL);
                    const std::string ai_nm = ReadMonoString(cli, ai_p, 16);

                    if (b_rob)                              { e.is_bot = true; e.bot_reason = "Robot"; }
                    else if (b_warm)                        { e.is_bot = true; e.bot_reason = "WarmAI"; }
                    else if (b_fake)                        { e.is_bot = true; e.bot_reason = "FakeRole"; }
                    else if (uid_rob || zero_zone)          { e.is_bot = true; e.bot_reason = "BotUID"; }
                    else if (!ai_nm.empty() && e.zone_id==0){ e.is_bot = true; e.bot_reason = "BotAI"; }

                    e.hero_name     = FormatHeroName(e.hero_id);
                    e.ban_hero_name = (e.ban_hero_id > 0) ? FormatHeroName(e.ban_hero_id) : "";
                    const char* sp  = GetBattleSpellShortName(e.spell_id);
                    e.spell_name    = sp ? sp : "";
                    e.rank_text     = FormatRankFromId(e.rank_level, e.myth_point, e.is_bot);
                    snap.players.push_back(std::move(e));
                }
            }
        }
    }

    // 2. Fallback / Live In-Match: LogicBattleManager CampA/CampB -> FightPlayerData (100% verified offsets!)
    if (snap.players.empty() && IsValidPtr(lbm)) {
        const uint64_t ulbm = byte_mem::Client::UntagUserPtr(lbm);
        // Optional ShowPlayer lookup for live Battle Spell & K/D
        struct ShowExtra { int32_t camp = 0; int32_t hero_id = 0; int32_t spell_id = 0; int32_t k = -1; int32_t d = -1; };
        std::vector<ShowExtra> show_ex;
        if (IsValidPtr(bm)) {
            uint64_t plist_p = 0;
            if (cli.Read<uint64_t>(bm + mlbb::BattleManager::kShowPlayers, plist_p)) {
                std::vector<uint64_t> sps;
                ReadMonoPointerList(cli, plist_p, sps, 20);
                for (uint64_t sp : sps) {
                    ShowExtra sx{};
                    cli.Read<int32_t>(sp + mlbb::ShowEntity::kEntityCampType, sx.camp);
                    cli.Read<int32_t>(sp + mlbb::ShowPlayer::kOriginHeroId, sx.hero_id);
                    cli.Read<int32_t>(sp + mlbb::ShowPlayer::kSummonSkillId, sx.spell_id);
                    cli.Read<int32_t>(sp + mlbb::ShowPlayer::kKillNum, sx.k);
                    cli.Read<int32_t>(sp + mlbb::ShowPlayer::kDeadNum, sx.d);
                    show_ex.push_back(sx);
                }
            }
        }

        const uint64_t camp_offs[2] = {
            mlbb::LogicBattleManager::kCampAPlayerList,
            mlbb::LogicBattleManager::kCampBPlayerList
        };
        std::vector<uint64_t> lps;
        for (int cIdx = 0; cIdx < 2; ++cIdx) {
            uint64_t lp_list = 0;
            if (!cli.Read<uint64_t>(ulbm + camp_offs[cIdx], lp_list) || !IsValidPtr(lp_list)) continue;
            ReadMonoPointerList(cli, lp_list, lps, 16);
            uint32_t slot_pos = 0;
            for (uint64_t lp : lps) {
                uint64_t fpd = 0;
                if (!cli.Read<uint64_t>(lp + mlbb::LogicPlayer::kSynFightData, fpd) || !IsValidPtr(fpd)) continue;
                fpd = byte_mem::Client::UntagUserPtr(fpd);

                RoomPlayerSnap e{};
                e.pos = slot_pos++;
                cli.Read<uint64_t>(fpd + mlbb_ext::FightPlayerData::kAccountId, e.uid);
                cli.Read<uint32_t>(fpd + mlbb_ext::FightPlayerData::kZoneId, e.zone_id);
                int32_t f_camp = cIdx + 1, f_hid = 0;
                cli.Read<int32_t>(fpd + mlbb_ext::FightPlayerData::kCamp, f_camp);
                cli.Read<int32_t>(fpd + mlbb_ext::FightPlayerData::kHeroId, f_hid);
                e.camp    = (f_camp > 0 && f_camp <= 4) ? static_cast<uint32_t>(f_camp) : static_cast<uint32_t>(cIdx + 1);
                e.hero_id = (f_hid > 0) ? static_cast<uint32_t>(f_hid) : 0U;
                cli.Read<uint32_t>(fpd + mlbb_ext::FightPlayerData::kRankLevel, e.rank_level);
                cli.Read<uint32_t>(fpd + mlbb_ext::FightPlayerData::kMythPoint, e.myth_point);
                cli.Read<uint32_t>(fpd + mlbb_ext::FightPlayerData::kRoleLevel, e.role_level);
                cli.Read<uint32_t>(fpd + mlbb_ext::FightPlayerData::kElo, e.elo);
                cli.Read<uint32_t>(fpd + mlbb_ext::FightPlayerData::kHeroUseCount, e.hero_matches);

                uint64_t nm_p = 0, sq_p = 0, ct_p = 0;
                cli.Read<uint64_t>(fpd + mlbb_ext::FightPlayerData::kName, nm_p);
                cli.Read<uint64_t>(fpd + mlbb_ext::FightPlayerData::kSquadTag, sq_p);
                cli.Read<uint64_t>(fpd + mlbb_ext::FightPlayerData::kCountry, ct_p);
                e.name      = ReadMonoString(cli, nm_p, 28);
                e.squad_tag = ReadMonoString(cli, sq_p, 12);
                e.country   = ReadMonoString(cli, ct_p, 8);
                if (e.name.empty()) e.name = "Player";

                bool lp_bot = false, fpd_bot = false, warm_bot = false, fake_bot = false;
                cli.Read<bool>(lp  + mlbb::LogicPlayer::kIsRobotPlayer, lp_bot);
                cli.Read<bool>(fpd + mlbb::FightPlayerData::kIsRobotPlayer, fpd_bot);
                cli.Read<bool>(fpd + mlbb::FightPlayerData::kWarmBattleAIRobot, warm_bot);
                cli.Read<bool>(fpd + mlbb::FightPlayerData::kFakeRole, fake_bot);
                if (warm_bot) snap.is_warm_rank = true;
                const bool uid_rob = (e.uid > 0 && e.uid <= kMaxRobotUid);
                e.is_bot = (lp_bot || fpd_bot || warm_bot || fake_bot || uid_rob);
                if (e.is_bot) e.bot_reason = lp_bot ? "Robot" : (warm_bot ? "WarmAI" : (fake_bot ? "FakeRole" : "Bot"));

                for (const auto& sx : show_ex) {
                    if (sx.camp == static_cast<int32_t>(e.camp) && sx.hero_id == static_cast<int32_t>(e.hero_id) && sx.hero_id > 0) {
                        e.spell_id = sx.spell_id;
                        e.kills    = sx.k;
                        e.deaths   = sx.d;
                        break;
                    }
                }
                const char* sp = GetBattleSpellShortName(e.spell_id);
                e.spell_name   = sp ? sp : "";
                e.hero_name    = FormatHeroName(e.hero_id);
                e.rank_text    = FormatRankFromId(e.rank_level, e.myth_point, e.is_bot);
                snap.players.push_back(std::move(e));
            }
        }
        if (!snap.players.empty()) snap.source_name = "FightPlayerData (Live)";
    }

    for (const auto& p : snap.players) {
        if (p.is_bot) {
            snap.bot_count++;
            if (p.camp == snap.self_camp) snap.ally_bots++;
            else                          snap.enemy_bots++;
        } else {
            snap.human_count++;
        }
    }
    snap.has_room = !snap.players.empty();
    if (!snap.has_room)                               snap.verdict = "NO ACTIVE ROOM / LOBBY";
    else if (snap.is_warm_rank)                       snap.verdict = "WARM RANK BOT LOBBY";
    else if (snap.bot_count > 0 && snap.human_count <= 1) snap.verdict = "FULL BOT LOBBY";
    else if (snap.bot_count > 0)                      snap.verdict = "MIXED BOT / HUMAN LOBBY";
    else                                              snap.verdict = "REAL PVP LOBBY (ALL HUMANS)";

    std::sort(snap.players.begin(), snap.players.end(), [&](const RoomPlayerSnap& a, const RoomPlayerSnap& b) {
        const bool a_ally = (a.camp == snap.self_camp);
        const bool b_ally = (b.camp == snap.self_camp);
        if (a_ally != b_ally) return a_ally > b_ally;
        if (a.camp != b.camp) return a.camp < b.camp;
        return a.pos < b.pos;
    });
    return snap;
}

// Objective HP-Velocity & Burst-Spike Tracker (Anti-Combo Retri Engine)
struct MobDpsSample { int64_t ms = 0; int32_t hp = 0; };
struct MobDpsTrack {
    MobDpsSample ring[12]{};
    int     head       = 0;
    int     count      = 0;
    int32_t prev_hp    = 0;
    int32_t last_drop  = 0;
    float   smooth_dps = 0.0f;
};
static std::unordered_map<uint64_t, MobDpsTrack> g_mob_dps;

static void UpdateMobDpsTrack(uint64_t mob, int32_t hp, int64_t now_ms, float& out_dps, int32_t& out_drop) {
    auto& tr = g_mob_dps[mob];
    out_drop = 0;
    if (tr.prev_hp > 0 && hp < tr.prev_hp) {
        out_drop = tr.prev_hp - hp;
    } else if (tr.prev_hp > 0 && hp > tr.prev_hp + 500) {
        tr.count = 0;
        tr.smooth_dps = 0.0f;
    }
    tr.prev_hp = hp;
    tr.last_drop = out_drop;

    tr.ring[tr.head] = MobDpsSample{ now_ms, hp };
    tr.head = (tr.head + 1) % 12;
    if (tr.count < 12) tr.count++;

    int32_t old_hp = hp;
    int64_t old_ms = now_ms;
    for (int i = 0; i < tr.count; ++i) {
        const auto& s = tr.ring[i];
        if (now_ms - s.ms <= 350 && s.ms < old_ms) {
            old_ms = s.ms;
            old_hp = s.hp;
        }
    }
    float inst_dps = 0.0f;
    if (now_ms - old_ms >= 35 && old_hp > hp) {
        inst_dps = static_cast<float>(old_hp - hp) / (static_cast<float>(now_ms - old_ms) * 0.001f);
        inst_dps = std::clamp(inst_dps, 0.0f, 15000.0f);
    }
    tr.smooth_dps = tr.smooth_dps * 0.55f + inst_dps * 0.45f;
    out_dps = tr.smooth_dps;
}

static int EstimateEnemyStealSkillDmg(const std::string& name) {
    if (name.find("Balmond")  != std::string::npos) return 1800; // Lethal Counter
    if (name.find("Fredrinn") != std::string::npos) return 1700; // Appraiser's Wrath
    if (name.find("Suyou")    != std::string::npos) return 1300; // Hold S2 Soul Sever
    if (name.find("Gusion")   != std::string::npos) return 1200; // S2 Dagger Recall
    if (name.find("Karina")   != std::string::npos) return 1100; // S1/Passive/Ult
    if (name.find("Julian")   != std::string::npos) return 1100; // Enhanced S1
    if (name.find("Martis")   != std::string::npos) return 1000; // Decimation
    if (name.find("Lancelot") != std::string::npos) return 1000; // S2 + Ult
    if (name.find("Nolan")    != std::string::npos) return 950;
    if (name.find("Ling")     != std::string::npos) return 900;
    if (name.find("Fanny")    != std::string::npos) return 950;
    if (name.find("Alpha")    != std::string::npos) return 900;
    if (name.find("Barats")   != std::string::npos) return 900;
    if (name.find("Roger")    != std::string::npos) return 850;
    if (name.find("Joy")      != std::string::npos) return 850;
    if (name.find("Yi Sun")   != std::string::npos) return 850;
    return 0;
}

static bool IsHighBurstStealerName(const std::string& name) {
    return EstimateEnemyStealSkillDmg(name) > 0;
}

static bool IsWandererOrCrabMonster(int32_t wt, const std::string& name) {
    if (wt == static_cast<int32_t>(mlbb::WildType::MONEYBOX) || wt >= 6) return true;
    std::string low = name;
    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return (low.find("walk") != std::string::npos ||
            low.find("litho") != std::string::npos ||
            low.find("wander") != std::string::npos ||
            low.find("crab") != std::string::npos);
}

static bool ScanScudoForNativeBattleCam(const byte_mem::Client& cli, const MlbbTypeCache& tc,
                                        uint64_t unity_base, bool has_self, const byte_mem::Vec3& self_pos,
                                        float sw, float sh, CameraState& out_cam) {
    const int32_t pid = cli.TargetPid();
    if (pid <= 0) return false;
    if (g_ncam.pid != pid) g_ncam.Reset(pid);

    if (IsValidPtr(g_ncam.native_cam) && IsValidPtr(g_ncam.cam_vt)) {
        uint64_t vt = 0; Mat4 m{};
        if (cli.Read<uint64_t>(g_ncam.native_cam, vt) &&
            byte_mem::Client::UntagUserPtr(vt) == g_ncam.cam_vt &&
            cli.Read(g_ncam.native_cam + g_ncam.mat_off, m) &&
            IsLiveNativeCamMat(m, g_ncam.row_major)) {
            float csx = 0.0f, csy = 0.0f, cw = 0.0f;
            if (!has_self || (ProjectMat4(m, g_ncam.row_major, self_pos, sw, sh, csx, csy, cw) && cw > 3.0f && cw < 120.0f)) {
                out_cam.valid = true; out_cam.native_cam = g_ncam.native_cam;
                out_cam.mat_off = g_ncam.mat_off; out_cam.row_major = g_ncam.row_major; out_cam.vp = m;
                return true;
            }
        }
        g_ncam.native_cam = 0;
    }
    if (!has_self) return false;

    const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    if (now_ms - g_ncam.last_scan_ms < 1200) return false;
    g_ncam.last_scan_ms = now_ms;

    ResolveUiCameraVtable(cli, tc.static_off, unity_base);
    if (!IsValidPtr(g_ncam.cam_vt)) return false;

    char mpath[64];
    std::snprintf(mpath, sizeof(mpath), "/proc/%d/maps", pid);
    FILE* mf = std::fopen(mpath, "r");
    if (!mf) return false;

    std::vector<std::pair<uint64_t, uint64_t>> prio, other;
    char line[512];
    while (std::fgets(line, sizeof(line), mf)) {
        if (!std::strstr(line, " rw-p ")) continue;
        char* dash = std::strchr(line, '-');
        if (!dash) continue;
        const uint64_t a = std::strtoull(line, nullptr, 16);
        const uint64_t b = std::strtoull(dash + 1, nullptr, 16);
        if (b <= a || (b - a) > (64ULL * 1024ULL * 1024ULL)) continue;
        if (g_ncam.ui_nat >= a && g_ncam.ui_nat < b) prio.emplace_back(a, b);
        else if (std::strstr(line, "scudo:primary")) other.emplace_back(a, b);
    }
    std::fclose(mf);

    uint64_t best_cam = 0; uint32_t best_off = 0xDCU; bool best_rm = false;
    int best_score = -1; Mat4 best_mat{}; std::string best_name;

    auto score_vp_mat = [&](const Mat4& m, bool rm, uint32_t abs_off, int base_bonus) -> int {
        if (!IsValidPerspectiveVp(m, rm, self_pos, sw, sh)) return -1;
        float sx0 = 0, sy0 = 0, w0 = 0, sx1 = 0, sy1 = 0, w1 = 0, sx2 = 0, sy2 = 0, w2 = 0;
        if (!ProjectMat4(m, rm, self_pos, sw, sh, sx0, sy0, w0)) return -1;
        const byte_mem::Vec3 p1{ self_pos.x + 4.0f, self_pos.y, self_pos.z };
        const byte_mem::Vec3 p2{ self_pos.x, self_pos.y, self_pos.z + 4.0f };
        if (!ProjectMat4(m, rm, p1, sw, sh, sx1, sy1, w1) ||
            !ProjectMat4(m, rm, p2, sw, sh, sx2, sy2, w2)) return -1;
        const float d1 = std::hypot(sx1 - sx0, sy1 - sy0);
        const float d2 = std::hypot(sx2 - sx0, sy2 - sy0);
        const float iso = std::min(d1, d2) / std::max(1.0f, std::max(d1, d2));
        if (iso < 0.25f) return -1; // Reject skewed/misaligned non-VP matrix slices!
        // Measure closeness of self_pos to screen center (true VP centers hero near 0.5, 0.5)
        const float cx_err = std::hypot((sx0 / std::max(1.0f, sw)) - 0.5f, (sy0 / std::max(1.0f, sh)) - 0.5f);
        int sc = base_bonus + (rm ? 80 : 160);
        if (abs_off == 0xDCU && !rm) sc += 2000; // Verified MLBB Unity 3DCamera_11 WorldToClipMatrix
        sc += static_cast<int>(iso * 240.0f);
        sc += static_cast<int>(std::max(0.0f, 1.0f - cx_err * 2.0f) * 320.0f);
        return sc;
    };

    auto eval_cam = [&](uint64_t cand) {
        if (cand == g_ncam.ui_nat) return;
        const std::string gname = ReadUnityGoName(cli, cand);
        int bonus = 0;
        if (gname.find("3DCamera") != std::string::npos) bonus = 1000;
        else if (gname.find("3D") != std::string::npos || gname.find("Battle") != std::string::npos) bonus = 250;
        if (gname.find("UI") != std::string::npos || gname.find("Outline") != std::string::npos ||
            gname.find("BgCamera") != std::string::npos || gname.find("EnterCamera") != std::string::npos) return;
        Mat4 m{};
        if (cli.Read(cand + 0xDCULL, m)) {
            const int sc_dc = score_vp_mat(m, false, 0xDCU, bonus);
            if (sc_dc > best_score) {
                best_score = sc_dc; best_cam = cand; best_off = 0xDCU;
                best_rm = false; best_mat = m; best_name = gname;
            }
            // If 3DCamera_11 +0xDC passed cleanly, no need to scan misaligned slices
            if (sc_dc >= 2500) return;
        }
        uint8_t buf[0x260];
        if (!cli.ReadRaw(cand + 0x40ULL, buf, sizeof(buf))) return;
        for (uint32_t off = 0; off + 64U <= sizeof(buf); off += 4U) {
            const uint32_t abs_off = 0x40U + off;
            std::memcpy(&m, buf + off, sizeof(Mat4));
            for (int rmi = 0; rmi < 2; ++rmi) {
                const int sc = score_vp_mat(m, rmi == 1, abs_off, bonus);
                if (sc > best_score) {
                    best_score = sc; best_cam = cand; best_off = abs_off;
                    best_rm = (rmi == 1); best_mat = m; best_name = gname;
                }
            }
        }
    };

    auto scan_segs = [&](const std::vector<std::pair<uint64_t, uint64_t>>& segs, size_t max_b) {
        uint64_t page[512]; size_t done = 0;
        for (const auto& sg : segs) {
            for (uint64_t cur = sg.first; cur < sg.second && done < max_b; cur += 4096ULL) {
                const uint32_t nb = static_cast<uint32_t>(std::min<uint64_t>(4096ULL, sg.second - cur));
                done += nb;
                if (!cli.ReadRaw(cur, page, nb)) continue;
                for (uint32_t k = 0; k < nb / 8U; ++k) {
                    if (byte_mem::Client::UntagUserPtr(page[k]) == g_ncam.cam_vt) {
                        eval_cam(cur + static_cast<uint64_t>(k) * 8ULL);
                    }
                }
            }
        }
    };

    scan_segs(prio, 24U * 1024U * 1024U);
    if (!IsValidPtr(best_cam)) scan_segs(other, 48U * 1024U * 1024U);

    if (IsValidPtr(best_cam)) {
        g_ncam.native_cam = best_cam; g_ncam.mat_off = best_off;
        g_ncam.row_major = best_rm; g_ncam.go_name = best_name;
        out_cam.valid = true; out_cam.native_cam = best_cam;
        out_cam.mat_off = best_off; out_cam.row_major = best_rm; out_cam.vp = best_mat;
        return true;
    }
    return false;
}

static bool ProbeNativeCameraForMatrix(const byte_mem::Client& cli, uint64_t native_cam,
                                       const byte_mem::Vec3& self_pos, float sw, float sh,
                                       const RuntimeProfile& rp, CameraState& out) {
    if (!IsValidPtr(native_cam)) return false;
    native_cam = byte_mem::Client::UntagUserPtr(native_cam);

    // 1. Honor pinned profile offset first
    if (rp.cam_matrix_off != 0) {
        Mat4 m{};
        if (cli.Read(native_cam + rp.cam_matrix_off, m)) {
            const bool try_rm[2] = { rp.cam_matrix_row_maj == 1, rp.cam_matrix_row_maj != 1 };
            for (int k = 0; k < (rp.cam_matrix_row_maj >= 0 ? 1 : 2); ++k) {
                if (ValidateCameraMatrix(m, try_rm[k], self_pos, sw, sh)) {
                    out.valid = true; out.native_cam = native_cam;
                    out.mat_off = rp.cam_matrix_off; out.row_major = try_rm[k]; out.vp = m;
                    return true;
                }
            }
        }
    }

    // 2. Scan native UnityEngine::Camera struct (+0x80..+0x480) for a valid 4x4 ViewProjection matrix
    uint8_t buf[0x480] = {};
    if (!cli.ReadRaw(native_cam, buf, sizeof(buf))) return false;

    const uint64_t priority_offs[] = {
        0xDCULL, 0xE0ULL, 0xECULL, 0xF0ULL, 0xFCULL, 0x100ULL, 0x104ULL,
        0x110ULL, 0x114ULL, 0x120ULL, 0x124ULL, 0x128ULL, 0x130ULL,
        0x2E4ULL, 0x30CULL, 0x310ULL
    };
    for (uint64_t off : priority_offs) {
        if (off + sizeof(Mat4) > sizeof(buf)) continue;
        Mat4 m{};
        std::memcpy(&m, buf + off, sizeof(Mat4));
        for (bool rm : { false, true }) {
            if (ValidateCameraMatrix(m, rm, self_pos, sw, sh)) {
                out.valid = true; out.native_cam = native_cam;
                out.mat_off = off; out.row_major = rm; out.vp = m;
                return true;
            }
        }
    }
    for (uint64_t off = 0x80ULL; off + sizeof(Mat4) <= sizeof(buf); off += 4ULL) {
        Mat4 m{};
        std::memcpy(&m, buf + off, sizeof(Mat4));
        for (bool rm : { false, true }) {
            if (ValidateCameraMatrix(m, rm, self_pos, sw, sh)) {
                out.valid = true; out.native_cam = native_cam;
                out.mat_off = off; out.row_major = rm; out.vp = m;
                return true;
            }
        }
    }
    return false;
}

static bool TryFindCameraFromShowBattleCamera(const byte_mem::Client& cli, uint64_t sbc_inst,
                                              const byte_mem::Vec3& self_pos, float sw, float sh,
                                              const RuntimeProfile& rp, CameraState& out) {
    if (!IsValidPtr(sbc_inst)) return false;
    sbc_inst = byte_mem::Client::UntagUserPtr(sbc_inst);

    uint64_t fields[80] = {};
    if (!cli.ReadRaw(sbc_inst + 0x10ULL, fields, sizeof(fields))) return false;

    for (uint64_t fptr : fields) {
        if (!IsValidPtr(fptr)) continue;
        const uint64_t obj = byte_mem::Client::UntagUserPtr(fptr);

        // Check if obj is a managed UnityEngine.Camera (klass->name == "Camera")
        uint64_t kls = 0, name_p = 0;
        if (!cli.Read<uint64_t>(obj, kls) || !IsValidPtr(kls)) continue;
        if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(kls) + mlbb::Il2Cpp::kClassNameOff, name_p)) continue;
        const std::string cnm = ReadCString(cli, name_p, 24);
        if (cnm != "Camera") continue;

        uint64_t native_cam = 0;
        if (!cli.Read<uint64_t>(obj + mlbb::UnityObj::kCachedPtr, native_cam) || !IsValidPtr(native_cam)) continue;
        if (ProbeNativeCameraForMatrix(cli, native_cam, self_pos, sw, sh, rp, out)) {
            return true;
        }
    }
    return false;
}

// =========================================================================
// MLBB Gameplay Helpers (Real Jungle Filter + Names + Retri Damage)
// =========================================================================
static std::string GetMonsterDisplayName(const byte_mem::Client& cli, uint64_t mob, int32_t wt) {
    if (wt == static_cast<int32_t>(mlbb::WildType::LINGZHU))  return "Lord";
    if (wt == static_cast<int32_t>(mlbb::WildType::SHENGUI))  return "Turtle";
    if (wt == static_cast<int32_t>(mlbb::WildType::SISHEN))   return "Orange Buff";
    if (wt == static_cast<int32_t>(mlbb::WildType::ZHUMO))    return "Purple Buff";
    if (wt == static_cast<int32_t>(mlbb::WildType::MONEYBOX)) return "Litho/Crab";

    uint64_t cfg_ptr = 0;
    if (cli.Read<uint64_t>(mob + mlbb::ShowMonster::kConfig, cfg_ptr) && IsValidPtr(cfg_ptr)) {
        uint64_t name_str = 0;
        if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(cfg_ptr) + mlbb::MonsterConfig::kMonsterName, name_str)) {
            std::string nm = ReadMonoString(cli, name_str, 24);
            if (!nm.empty() && !std::isdigit(static_cast<unsigned char>(nm[0]))) return nm;
        }
    }
    return "Jungle";
}

static bool IsRetributionSpellId(int32_t sid) {
    return sid == 20020 || sid == 23850 || sid == 23851 || sid == 23852 || sid == 23853;
}

static float DistXZ(const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
    const float dx = a.x - b.x;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}


// =========================================================================
// External Bot-Match-Only Tools (Strictly Locked OFF in PvP!)
// Ported from jni/MLBB_BotTools.h using kernel Read/WriteRaw (zero hooks)
// =========================================================================
struct BotAttrSlot {
    uint64_t addr = 0;
    int32_t  applied_delta = 0;
    int32_t  last_written = 0;
    float    applied_fdelta = 0.0f;
    float    last_fwritten = 0.0f;
    bool     is_float = false;
    bool     active = false;
};

struct BotToolsRuntime {
    uint64_t last_self_logic = 0;
    uint64_t last_attr_comp  = 0;
    bool     attr_probed     = false;
    bool     attr_locked     = false;
    int      attr_mode       = 0; // 1=int32[], 2=obj*[]/int32[][], 3=Dict<int,int>, 4=Dict<int,obj*>, 5=Attr44Dict
    uint64_t attr_container  = 0;
    uint64_t attr_entries_ptr= 0; // Cached Dictionary._entries (+0x18) to detect C# Dictionary.Resize()!
    uint64_t phy_entry_addr  = 0; // Attr44 entry base for k=102
    uint64_t mag_entry_addr  = 0; // Attr44 entry base for k=103
    uint32_t attr_sub_off    = 0;
    int32_t  attr_scale      = 1;
    BotAttrSlot phy_att{};      // +0x18 (AttrIndex::kAdd) or direct slot
    BotAttrSlot phy_att_c1{};   // +0x24 (44B AttrData cached total)
    BotAttrSlot mag_att{};      // +0x18 (AttrIndex::kAdd) or direct slot
    BotAttrSlot mag_att_c1{};   // +0x24 (44B AttrData cached total)
    BotAttrSlot phy_pen{};      // k=12 (+0x30 16B Dict or +0x38)
    BotAttrSlot mag_pen{};      // k=13 (+0x30 16B Dict or +0x38)
    int32_t     pen_scale = 1;
    bool     god_applied     = false;
    int      applied_atk     = 0;
    std::string diag         = "IDLE";

    void ResetTargetsOnly() {
        attr_probed = false;
        attr_locked = false;
        attr_mode = 0;
        attr_container = 0;
        attr_entries_ptr = 0;
        phy_entry_addr = 0;
        mag_entry_addr = 0;
        attr_sub_off = 0;
        attr_scale = 1;
        phy_att = BotAttrSlot{};
        phy_att_c1 = BotAttrSlot{};
        mag_att = BotAttrSlot{};
        mag_att_c1 = BotAttrSlot{};
        phy_pen = BotAttrSlot{};
        mag_pen = BotAttrSlot{};
        pen_scale = 1;
        applied_atk = 0;
        diag = "IDLE";
    }

    void ResetAll() {
        last_self_logic = 0;
        last_attr_comp = 0;
        god_applied = false;
        ResetTargetsOnly();
    }
};

static std::string ReadObjClassName(const byte_mem::Client& cli, uint64_t obj) {
    if (!IsValidPtr(obj)) return "";
    uint64_t k = 0, np = 0;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(obj), k) || !IsValidPtr(k)) return "";
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(k) + mlbb::Il2Cpp::kClassNameOff, np)) return "";
    return ReadCString(cli, np, 36);
}

static int32_t ReadRefMoveSpeed(const byte_mem::Client& cli, uint64_t local_show_player) {
    if (!IsValidPtr(local_show_player)) return 0;
    uint8_t raw[4] = {};
    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(local_show_player) + mlbb::ShowEntity::kMoveSpeed, raw, 4)) return 0;
    int32_t vi = 0;
    float vf = 0.0f;
    std::memcpy(&vi, raw, 4);
    std::memcpy(&vf, raw, 4);
    if (vi >= 150 && vi <= 650) return vi;
    if (std::isfinite(vf)) {
        if (vf >= 150.0f && vf <= 650.0f) return static_cast<int32_t>(std::lround(vf));
        if (vf >= 1.50f && vf <= 6.50f) return static_cast<int32_t>(std::lround(vf * 100.0f));
    }
    return 0;
}

static bool MatchMoveSpeedScale(int32_t val, int32_t ref_ms, int32_t& out_scale) {
    const int32_t scales[4] = { 1, 100, 1000, 10000 };
    for (int32_t sc : scales) {
        if (ref_ms > 0) {
            const int64_t target = static_cast<int64_t>(ref_ms) * static_cast<int64_t>(sc);
            const int64_t tol    = std::max<int64_t>(18LL * sc, target / 8LL);
            if (std::llabs(static_cast<int64_t>(val) - target) <= tol) {
                out_scale = sc;
                return true;
            }
        } else {
            const int64_t lo = 210LL * sc;
            const int64_t hi = 390LL * sc;
            if (val >= lo && val <= hi) {
                out_scale = sc;
                return true;
            }
        }
    }
    return false;
}

static bool SaneAttackVal(int32_t val, int32_t sc) {
    if (sc <= 0) return false;
    const int64_t unscaled = static_cast<int64_t>(val) / static_cast<int64_t>(sc);
    return unscaled >= 40 && unscaled <= 2500;
}


struct ProbedDictEntry {
    int32_t  key = 0;
    uint64_t entry_addr = 0;
    uint8_t  raw[64] = {};
};

// Auto-detects C# Dictionary<int/Enum, V>.Entry stride (16..64B) using hashCode == (key & 0x7FFFFFFF)!
static uint32_t DetectIntDictStride(const byte_mem::Client& cli, uint64_t dic_obj,
                                    uint64_t& out_ents_data, int32_t& out_cnt,
                                    std::vector<ProbedDictEntry>& out_entries) {
    out_ents_data = 0;
    out_cnt = 0;
    out_entries.clear();
    if (!IsValidPtr(dic_obj)) return 0U;
    dic_obj = byte_mem::Client::UntagUserPtr(dic_obj);
    uint64_t ents = 0;
    int32_t cnt = 0;
    if (!cli.Read<uint64_t>(dic_obj + 0x18ULL, ents) || !IsValidPtr(ents)) return 0U;
    if (!cli.Read<int32_t>(dic_obj + 0x20ULL, cnt) || cnt <= 0 || cnt > 256) return 0U;
    ents = byte_mem::Client::UntagUserPtr(ents);
    uint32_t alen = 0;
    if (!cli.Read<uint32_t>(ents + 0x18ULL, alen) || alen < static_cast<uint32_t>(cnt) || alen > 2048U) return 0U;

    const int32_t scan_n = std::min<int32_t>(cnt, 64);
    const size_t max_bytes = std::min<size_t>(static_cast<size_t>(scan_n) * 64U, 4096U);
    std::vector<uint8_t> buf(max_bytes, 0U);
    size_t got = 0;
    while (got < max_bytes) {
        const uint32_t chunk = static_cast<uint32_t>(std::min<size_t>(1024U, max_bytes - got));
        if (!cli.ReadRaw(ents + 0x20ULL + got, buf.data() + got, chunk)) break;
        got += chunk;
    }
    if (got < 32U) return 0U;

    const uint32_t strides[] = { 44U, 16U, 24U, 32U, 36U, 40U, 48U, 20U, 28U, 52U, 56U, 60U, 64U };
    uint32_t best_stride = 0U;
    int best_hits = 0;
    for (uint32_t st : strides) {
        const int max_i = std::min<int>(scan_n, static_cast<int>(got / st));
        if (max_i <= 0) continue;
        int hits = 0, bad = 0;
        for (int i = 0; i < max_i; ++i) {
            int32_t hc = 0, nxt = 0, ky = 0;
            std::memcpy(&hc,  buf.data() + static_cast<size_t>(i) * st + 0, 4);
            std::memcpy(&nxt, buf.data() + static_cast<size_t>(i) * st + 4, 4);
            std::memcpy(&ky,  buf.data() + static_cast<size_t>(i) * st + 8, 4);
            const bool nxt_ok = (nxt == -1 || (nxt >= 0 && nxt < static_cast<int32_t>(alen)));
            if (hc >= 0 && nxt_ok && ky >= 0 && ky < 500000 && hc == (ky & 0x7FFFFFFF)) {
                hits++;
            } else if (hc < -1 || !nxt_ok) {
                bad++;
            }
        }
        const int score = hits * 4 - bad * 3;
        if (hits >= std::min(max_i, 2) && score > best_hits) {
            best_hits = score;
            best_stride = st;
        }
    }
    if (best_stride == 0U) return 0U;

    out_ents_data = ents + 0x20ULL;
    out_cnt = cnt;
    const int avail = std::min<int>(scan_n, static_cast<int>(got / best_stride));
    out_entries.reserve(static_cast<size_t>(avail));
    for (int i = 0; i < avail; ++i) {
        const size_t o = static_cast<size_t>(i) * best_stride;
        int32_t hc = 0, ky = 0;
        std::memcpy(&hc, buf.data() + o + 0, 4);
        std::memcpy(&ky, buf.data() + o + 8, 4);
        if (hc < 0) continue;
        ProbedDictEntry pe{};
        pe.key = ky;
        pe.entry_addr = out_ents_data + o;
        std::memcpy(pe.raw, buf.data() + o, std::min<size_t>(best_stride, sizeof(pe.raw)));
        out_entries.push_back(pe);
    }
    return best_stride;
}

static bool MatchAnyAttackScalar(const uint8_t* bytes4, int32_t& out_scale, bool& out_is_float) {
    int32_t vi = 0; float vf = 0.0f;
    std::memcpy(&vi, bytes4, 4);
    std::memcpy(&vf, bytes4, 4);
    if (std::isfinite(vf) && vf >= 40.0f && vf <= 2500.0f) {
        // Distinguish real IEEE-754 float (exponent in 132..138 -> high bits ~0x42..0x45) from small int32
        uint32_t u = 0; std::memcpy(&u, bytes4, 4);
        if ((u & 0x7F800000U) >= 0x42000000U && (u & 0x7F800000U) <= 0x45800000U) {
            out_scale = 1; out_is_float = true; return true;
        }
    }
    const int32_t scales[4] = { 1, 100, 1000, 10000 };
    for (int32_t sc : scales) {
        if (SaneAttackVal(vi, sc)) {
            out_scale = sc; out_is_float = false; return true;
        }
    }
    return false;
}

static bool ProbeLogicAttrComp(const byte_mem::Client& cli, uint64_t attr_comp,
                               int32_t ref_ms, const RuntimeProfile& rp, BotToolsRuntime& rt) {
    rt.ResetTargetsOnly();
    rt.attr_probed = true;
    rt.last_attr_comp = attr_comp;
    if (!IsValidPtr(attr_comp)) { rt.diag = "NO ATTRCOMP"; return false; }
    attr_comp = byte_mem::Client::UntagUserPtr(attr_comp);

    auto try_slot = [&](uint64_t field_off, int forced_mode, uint32_t forced_sub, int32_t forced_sc) -> bool {
        uint64_t cand = 0;
        if (!cli.Read<uint64_t>(attr_comp + field_off, cand) || !IsValidPtr(cand)) return false;
        cand = byte_mem::Client::UntagUserPtr(cand);

        // Unwrap Mono List<T> wrapper if present (items at +0x10, size at +0x18)
        uint64_t arr_ptr = cand;
        uint32_t arr_len = 0;
        {
            uint64_t maybe_items = 0;
            int32_t maybe_sz = 0;
            if (cli.Read<uint64_t>(cand + mlbb::MonoList::kItems, maybe_items) && IsValidPtr(maybe_items) &&
                cli.Read<int32_t>(cand + mlbb::MonoList::kSize, maybe_sz) && maybe_sz >= 106 && maybe_sz <= 1024) {
                arr_ptr = byte_mem::Client::UntagUserPtr(maybe_items);
                arr_len = static_cast<uint32_t>(maybe_sz);
            } else {
                uint32_t raw_len = 0;
                if (cli.Read<uint32_t>(cand + 0x18ULL, raw_len) && raw_len >= 106U && raw_len <= 1024U) {
                    arr_ptr = cand;
                    arr_len = raw_len;
                }
            }
        }

        // Mode 1: Flat int32_t[] indexed directly by AttrKind (102=PhyAtt, 103=MagAtt, 105=MovSpeed, 12/13=Pen)
        if (arr_len >= 106U && (forced_mode == 0 || forced_mode == 1)) {
            int32_t v102 = 0, v103 = 0, v105 = 0;
            if (cli.Read<int32_t>(arr_ptr + mlbb::MonoList::kArrayFirstElement + 102ULL * 4ULL, v102) &&
                cli.Read<int32_t>(arr_ptr + mlbb::MonoList::kArrayFirstElement + 103ULL * 4ULL, v103) &&
                cli.Read<int32_t>(arr_ptr + mlbb::MonoList::kArrayFirstElement + 105ULL * 4ULL, v105)) {
                int32_t sc = forced_sc;
                const bool ms_ok = (forced_sc > 0) ? true : MatchMoveSpeedScale(v105, ref_ms, sc);
                if (ms_ok && SaneAttackVal(v102, sc) && v103 >= 0) {
                    rt.attr_locked = true;
                    rt.attr_mode = 1;
                    rt.attr_container = arr_ptr;
                    rt.attr_scale = sc;
                    rt.phy_att.addr = arr_ptr + mlbb::MonoList::kArrayFirstElement + static_cast<uint64_t>(mlbb::AttrKind::kPhyAtt) * 4ULL;
                    rt.mag_att.addr = arr_ptr + mlbb::MonoList::kArrayFirstElement + static_cast<uint64_t>(mlbb::AttrKind::kMagAtt) * 4ULL;
                    rt.phy_pen.addr = arr_ptr + mlbb::MonoList::kArrayFirstElement + static_cast<uint64_t>(mlbb::AttrKind::kPhyThrough) * 4ULL;
                    rt.mag_pen.addr = arr_ptr + mlbb::MonoList::kArrayFirstElement + static_cast<uint64_t>(mlbb::AttrKind::kMagThrough) * 4ULL;
                    char db[64];
                    std::snprintf(db, sizeof(db), "OK M1 +0x%llX x%d", static_cast<unsigned long long>(field_off), sc);
                    rt.diag = db;
                    return true;
                }
            }
        }

        // Mode 2: Pointer array AttrUnit*[] or int32_t[][] indexed by AttrKind
        if (arr_len >= 106U && (forced_mode == 0 || forced_mode == 2)) {
            uint64_t p102 = 0, p103 = 0, p105 = 0, p12 = 0, p13 = 0;
            if (cli.Read<uint64_t>(arr_ptr + mlbb::MonoList::kArrayFirstElement + 102ULL * 8ULL, p102) &&
                cli.Read<uint64_t>(arr_ptr + mlbb::MonoList::kArrayFirstElement + 105ULL * 8ULL, p105) &&
                IsValidPtr(p102) && IsValidPtr(p105)) {
                p102 = byte_mem::Client::UntagUserPtr(p102);
                p105 = byte_mem::Client::UntagUserPtr(p105);
                cli.Read<uint64_t>(arr_ptr + mlbb::MonoList::kArrayFirstElement + 103ULL * 8ULL, p103);
                cli.Read<uint64_t>(arr_ptr + mlbb::MonoList::kArrayFirstElement + 12ULL * 8ULL, p12);
                cli.Read<uint64_t>(arr_ptr + mlbb::MonoList::kArrayFirstElement + 13ULL * 8ULL, p13);
                p103 = byte_mem::Client::UntagUserPtr(p103);
                p12  = byte_mem::Client::UntagUserPtr(p12);
                p13  = byte_mem::Client::UntagUserPtr(p13);

                if (forced_sub != 0U) {
                    const int32_t sc = (forced_sc > 0) ? forced_sc : 1;
                    rt.attr_locked = true;
                    rt.attr_mode = 2;
                    rt.attr_container = arr_ptr;
                    rt.attr_sub_off = forced_sub;
                    rt.attr_scale = sc;
                    rt.phy_att.addr = p102 + forced_sub;
                    rt.mag_att.addr = IsValidPtr(p103) ? (p103 + forced_sub) : 0ULL;
                    rt.phy_pen.addr = IsValidPtr(p12)  ? (p12  + forced_sub) : 0ULL;
                    rt.mag_pen.addr = IsValidPtr(p13)  ? (p13  + forced_sub) : 0ULL;
                    char db[64];
                    std::snprintf(db, sizeof(db), "OK M2 +0x%llX/+0x%X x%d", static_cast<unsigned long long>(field_off), forced_sub, sc);
                    rt.diag = db;
                    return true;
                }

                // Scan candidate int32 sub-offsets inside p105 & p102 (e.g. Base/Add/Final at +0x10..+0x40)
                int32_t b105[16] = {}, b102[16] = {};
                if (cli.ReadRaw(p105 + 0x10ULL, b105, sizeof(b105)) &&
                    cli.ReadRaw(p102 + 0x10ULL, b102, sizeof(b102))) {
                    // Prefer the highest matching slot (Final/Total or Base if identical)
                    uint32_t best_sub = 0;
                    int32_t best_sc = 1;
                    for (int k = 0; k < 16; ++k) {
                        int32_t sc = 1;
                        if (MatchMoveSpeedScale(b105[k], ref_ms, sc) && SaneAttackVal(b102[k], sc)) {
                            best_sub = 0x10U + static_cast<uint32_t>(k) * 4U;
                            best_sc = sc;
                        }
                    }
                    if (best_sub != 0U) {
                        rt.attr_locked = true;
                        rt.attr_mode = 2;
                        rt.attr_container = arr_ptr;
                        rt.attr_sub_off = best_sub;
                        rt.attr_scale = best_sc;
                        rt.phy_att.addr = p102 + best_sub;
                        rt.mag_att.addr = IsValidPtr(p103) ? (p103 + best_sub) : 0ULL;
                        rt.phy_pen.addr = IsValidPtr(p12)  ? (p12  + best_sub) : 0ULL;
                        rt.mag_pen.addr = IsValidPtr(p13)  ? (p13  + best_sub) : 0ULL;
                        char db[64];
                        std::snprintf(db, sizeof(db), "OK M2 +0x%llX/+0x%X x%d", static_cast<unsigned long long>(field_off), best_sub, best_sc);
                        rt.diag = db;
                        return true;
                    }
                }
            }
        }

        // Mode 3 / 4: Mono Dictionary<int32_t, int32_t> (16B entries) or Dictionary<int32_t, Obj*> (24B entries)
        if (forced_mode == 0 || forced_mode == 3 || forced_mode == 4) {
            uint64_t ents = 0;
            int32_t cnt = 0;
            if (cli.Read<uint64_t>(cand + 0x18ULL, ents) && IsValidPtr(ents) &&
                cli.Read<int32_t>(cand + 0x20ULL, cnt) && cnt >= 6 && cnt <= 256) {
                ents = byte_mem::Client::UntagUserPtr(ents);
                const int n = std::min<int>(cnt, 160);

                // Mode 3: 16B entries { int32 hc, next, key, val }
                if (forced_mode == 0 || forced_mode == 3) {
                    struct Ent16 { int32_t hc; int32_t next; int32_t key; int32_t val; };
                    std::vector<Ent16> e16(static_cast<size_t>(n));
                    if (cli.ReadRaw(ents + 0x20ULL, e16.data(), static_cast<uint32_t>(n * 16))) {
                        int i102 = -1, i103 = -1, i105 = -1, i12 = -1, i13 = -1;
                        for (int i = 0; i < n; ++i) {
                            if (e16[i].hc < 0) continue;
                            if (e16[i].key == mlbb::AttrKind::kPhyAtt) i102 = i;
                            else if (e16[i].key == mlbb::AttrKind::kMagAtt) i103 = i;
                            else if (e16[i].key == mlbb::AttrKind::kMovSpeed) i105 = i;
                            else if (e16[i].key == mlbb::AttrKind::kPhyThrough) i12 = i;
                            else if (e16[i].key == mlbb::AttrKind::kMagThrough) i13 = i;
                        }
                        if (i102 >= 0 && i105 >= 0) {
                            int32_t sc = forced_sc;
                            const bool ms_ok = (forced_sc > 0) ? true : MatchMoveSpeedScale(e16[i105].val, ref_ms, sc);
                            if (ms_ok && SaneAttackVal(e16[i102].val, sc)) {
                                rt.attr_locked = true;
                                rt.attr_mode = 3;
                                rt.attr_container = cand;
                                rt.attr_scale = sc;
                                rt.phy_att.addr = ents + 0x20ULL + static_cast<uint64_t>(i102) * 16ULL + 12ULL;
                                rt.mag_att.addr = (i103 >= 0) ? (ents + 0x20ULL + static_cast<uint64_t>(i103) * 16ULL + 12ULL) : 0ULL;
                                rt.phy_pen.addr = (i12  >= 0) ? (ents + 0x20ULL + static_cast<uint64_t>(i12)  * 16ULL + 12ULL) : 0ULL;
                                rt.mag_pen.addr = (i13  >= 0) ? (ents + 0x20ULL + static_cast<uint64_t>(i13)  * 16ULL + 12ULL) : 0ULL;
                                char db[64];
                                std::snprintf(db, sizeof(db), "OK M3 +0x%llX x%d", static_cast<unsigned long long>(field_off), sc);
                                rt.diag = db;
                                return true;
                            }
                        }
                    }
                }

                // Mode 4: 24B entries { int32 hc, next, key, pad; uint64 val_ptr }
                if (forced_mode == 0 || forced_mode == 4) {
                    struct Ent24 { int32_t hc; int32_t next; int32_t key; int32_t pad; uint64_t val; };
                    std::vector<Ent24> e24(static_cast<size_t>(n));
                    if (cli.ReadRaw(ents + 0x20ULL, e24.data(), static_cast<uint32_t>(n * 24))) {
                        uint64_t p102 = 0, p103 = 0, p105 = 0, p12 = 0, p13 = 0;
                        for (int i = 0; i < n; ++i) {
                            if (e24[i].hc < 0 || !IsValidPtr(e24[i].val)) continue;
                            const uint64_t vp = byte_mem::Client::UntagUserPtr(e24[i].val);
                            if (e24[i].key == mlbb::AttrKind::kPhyAtt) p102 = vp;
                            else if (e24[i].key == mlbb::AttrKind::kMagAtt) p103 = vp;
                            else if (e24[i].key == mlbb::AttrKind::kMovSpeed) p105 = vp;
                            else if (e24[i].key == mlbb::AttrKind::kPhyThrough) p12 = vp;
                            else if (e24[i].key == mlbb::AttrKind::kMagThrough) p13 = vp;
                        }
                        if (p102 && p105) {
                            int32_t b105[16] = {}, b102[16] = {};
                            if (cli.ReadRaw(p105 + 0x10ULL, b105, sizeof(b105)) &&
                                cli.ReadRaw(p102 + 0x10ULL, b102, sizeof(b102))) {
                                uint32_t best_sub = forced_sub;
                                int32_t best_sc = (forced_sc > 0) ? forced_sc : 1;
                                if (best_sub == 0U) {
                                    for (int k = 0; k < 16; ++k) {
                                        int32_t sc = 1;
                                        if (MatchMoveSpeedScale(b105[k], ref_ms, sc) && SaneAttackVal(b102[k], sc)) {
                                            best_sub = 0x10U + static_cast<uint32_t>(k) * 4U;
                                            best_sc = sc;
                                        }
                                    }
                                }
                                if (best_sub != 0U) {
                                    rt.attr_locked = true;
                                    rt.attr_mode = 4;
                                    rt.attr_container = cand;
                                    rt.attr_sub_off = best_sub;
                                    rt.attr_scale = best_sc;
                                    rt.phy_att.addr = p102 + best_sub;
                                    rt.mag_att.addr = p103 ? (p103 + best_sub) : 0ULL;
                                    rt.phy_pen.addr = p12  ? (p12  + best_sub) : 0ULL;
                                    rt.mag_pen.addr = p13  ? (p13  + best_sub) : 0ULL;
                                    char db[64];
                                    std::snprintf(db, sizeof(db), "OK M4 +0x%llX/+0x%X x%d", static_cast<unsigned long long>(field_off), best_sub, best_sc);
                                    rt.diag = db;
                                    return true;
                                }
                            }
                        }
                    }
                }
            }
        }
        return false;
    };

    auto try_any_dict_slot = [&](uint64_t field_off) -> bool {
        uint64_t cand = 0;
        if (!cli.Read<uint64_t>(attr_comp + field_off, cand) || !IsValidPtr(cand)) return false;
        uint64_t edata = 0; int32_t dcnt = 0;
        std::vector<ProbedDictEntry> ents;
        const uint32_t stride = DetectIntDictStride(cli, cand, edata, dcnt, ents);
        if (stride == 0U || ents.empty()) return false;

        const ProbedDictEntry *e102 = nullptr, *e103 = nullptr, *e105 = nullptr, *e12 = nullptr, *e13 = nullptr;
        for (const auto& e : ents) {
            if (e.key == mlbb::AttrKind::kPhyAtt) e102 = &e;
            else if (e.key == mlbb::AttrKind::kMagAtt) e103 = &e;
            else if (e.key == mlbb::AttrKind::kMovSpeed) e105 = &e;
            else if (e.key == mlbb::AttrKind::kPhyThrough) e12 = &e;
            else if (e.key == mlbb::AttrKind::kMagThrough) e13 = &e;
        }
        if (!e102) return false;

        // Case A: Pointer value at +0x10 (stride >= 24) -> inspect pointed AttrUnit / int32[]!
        if (stride >= 24U) {
            uint64_t p102 = 0, p103 = 0, p105 = 0, p12 = 0, p13 = 0;
            std::memcpy(&p102, e102->raw + 16, 8);
            if (IsValidPtr(p102)) {
                p102 = byte_mem::Client::UntagUserPtr(p102);
                if (e103) { std::memcpy(&p103, e103->raw + 16, 8); p103 = byte_mem::Client::UntagUserPtr(p103); }
                if (e105) { std::memcpy(&p105, e105->raw + 16, 8); p105 = byte_mem::Client::UntagUserPtr(p105); }
                if (e12)  { std::memcpy(&p12,  e12->raw  + 16, 8); p12  = byte_mem::Client::UntagUserPtr(p12);  }
                if (e13)  { std::memcpy(&p13,  e13->raw  + 16, 8); p13  = byte_mem::Client::UntagUserPtr(p13);  }
                uint8_t b102[64] = {}, b105[64] = {};
                if (cli.ReadRaw(p102 + 0x10ULL, b102, sizeof(b102))) {
                    const bool has105 = IsValidPtr(p105) && cli.ReadRaw(p105 + 0x10ULL, b105, sizeof(b105));
                    uint32_t best_sub = 0; int32_t best_sc = 1; bool best_fl = false;
                    for (uint32_t k = 0; k + 4U <= sizeof(b102); k += 4U) {
                        int32_t sc = 1; bool is_fl = false;
                        if (has105) {
                            int32_t v5 = 0; std::memcpy(&v5, b105 + k, 4);
                            int32_t v2 = 0; std::memcpy(&v2, b102 + k, 4);
                            if (MatchMoveSpeedScale(v5, ref_ms, sc) && SaneAttackVal(v2, sc)) {
                                best_sub = 0x10U + k; best_sc = sc; best_fl = false;
                            }
                        } else if (MatchAnyAttackScalar(b102 + k, sc, is_fl)) {
                            best_sub = 0x10U + k; best_sc = sc; best_fl = is_fl;
                        }
                    }
                    if (best_sub != 0U) {
                        rt.attr_locked = true; rt.attr_mode = 4; rt.attr_container = cand;
                        rt.attr_sub_off = best_sub; rt.attr_scale = best_sc;
                        rt.phy_att.addr = p102 + best_sub; rt.phy_att.is_float = best_fl;
                        rt.mag_att.addr = IsValidPtr(p103) ? (p103 + best_sub) : 0ULL; rt.mag_att.is_float = best_fl;
                        rt.phy_pen.addr = IsValidPtr(p12)  ? (p12  + best_sub) : 0ULL; rt.phy_pen.is_float = best_fl;
                        rt.mag_pen.addr = IsValidPtr(p13)  ? (p13  + best_sub) : 0ULL; rt.mag_pen.is_float = best_fl;
                        char db[64];
                        std::snprintf(db, sizeof(db), "OK DP%u +0x%llX/+0x%X %s%d", stride,
                                      static_cast<unsigned long long>(field_off), best_sub, best_fl ? "f" : "x", best_sc);
                        rt.diag = db;
                        return true;
                    }
                }
            }
        }

        // Case B: Inline value / struct inside Dictionary Entry (+0x0C .. stride-4)
        uint32_t best_sub = 0; int32_t best_sc = 1; bool best_fl = false;
        for (uint32_t off_in = 12U; off_in + 4U <= stride; off_in += 4U) {
            int32_t sc = 1; bool is_fl = false;
            if (e105) {
                int32_t v5 = 0, v2 = 0;
                std::memcpy(&v5, e105->raw + off_in, 4);
                std::memcpy(&v2, e102->raw + off_in, 4);
                if (MatchMoveSpeedScale(v5, ref_ms, sc) && SaneAttackVal(v2, sc)) {
                    best_sub = off_in; best_sc = sc; best_fl = false;
                }
            } else if (MatchAnyAttackScalar(e102->raw + off_in, sc, is_fl)) {
                best_sub = off_in; best_sc = sc; best_fl = is_fl;
            }
        }
        if (best_sub != 0U) {
            rt.attr_locked = true; rt.attr_mode = 3; rt.attr_container = cand;
            rt.attr_sub_off = best_sub; rt.attr_scale = best_sc;
            rt.phy_att.addr = e102->entry_addr + best_sub; rt.phy_att.is_float = best_fl;
            rt.mag_att.addr = e103 ? (e103->entry_addr + best_sub) : 0ULL; rt.mag_att.is_float = best_fl;
            rt.phy_pen.addr = e12  ? (e12->entry_addr  + best_sub) : 0ULL; rt.phy_pen.is_float = best_fl;
            rt.mag_pen.addr = e13  ? (e13->entry_addr  + best_sub) : 0ULL; rt.mag_pen.is_float = best_fl;
            char db[64];
            std::snprintf(db, sizeof(db), "OK DI%u +0x%llX/+0x%X %s%d", stride,
                          static_cast<unsigned long long>(field_off), best_sub, best_fl ? "f" : "x", best_sc);
            rt.diag = db;
            return true;
        }
        return false;
    };

    // Priority 0: Exact 44-byte (0x2C) AttrData Dictionary (verified at PlayerAttributeComp +0x38 in dc_m_diag_2.txt!)
    // Entry layout: +0x00 hc, +0x04 next, +0x08 key, +0x0C kind(==key), +0x10 Base, +0x14 Per, +0x18 Add,
    //               +0x1C AddPer, +0x20 Extra, +0x24 CachedFinal1, +0x28 CachedFinal2
    auto try_attrdata44_dict = [&](uint64_t field_off) -> bool {
        uint64_t cand = 0;
        if (!cli.Read<uint64_t>(attr_comp + field_off, cand) || !IsValidPtr(cand)) return false;
        uint64_t edata = 0; int32_t dcnt = 0;
        std::vector<ProbedDictEntry> ents;
        const uint32_t stride = DetectIntDictStride(cli, cand, edata, dcnt, ents);
        if (stride != 44U || ents.empty()) return false;

        const ProbedDictEntry *e102 = nullptr, *e103 = nullptr, *e105 = nullptr, *e12 = nullptr, *e13 = nullptr;
        int kind_matches = 0;
        for (const auto& e : ents) {
            int32_t val_kind = -999;
            std::memcpy(&val_kind, e.raw + 12, 4);
            if (val_kind == e.key) kind_matches++;
            if (e.key == mlbb::AttrKind::kPhyAtt) e102 = &e;
            else if (e.key == mlbb::AttrKind::kMagAtt) e103 = &e;
            else if (e.key == mlbb::AttrKind::kMovSpeed) e105 = &e;
            else if (e.key == mlbb::AttrKind::kPhyThrough) e12 = &e;
            else if (e.key == mlbb::AttrKind::kMagThrough) e13 = &e;
        }
        if (kind_matches < 2 || (!e102 && !e103)) return false;

        // Detect scale from key 105 (Base=305 -> x1) or key 102 (Base=120..400 -> x1)
        int32_t sc = 1;
        if (e105) {
            int32_t ms_base = 0;
            std::memcpy(&ms_base, e105->raw + 16, 4);
            MatchMoveSpeedScale(ms_base, ref_ms, sc);
        } else if (e102) {
            int32_t atk_base = 0;
            std::memcpy(&atk_base, e102->raw + 16, 4);
            const int32_t cands_sc[4] = { 1, 100, 1000, 10000 };
            for (int32_t cs : cands_sc) { if (SaneAttackVal(atk_base, cs)) { sc = cs; break; } }
        }

        uint64_t ents_obj = 0;
        cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(cand) + 0x18ULL, ents_obj);
        ents_obj = byte_mem::Client::UntagUserPtr(ents_obj);

        auto bind_attr44 = [&](const ProbedDictEntry* e, uint64_t& out_entry_base, BotAttrSlot& s_add, BotAttrSlot& s_c1) {
            if (!e) return;
            out_entry_base = e->entry_addr;
            s_add.addr = e->entry_addr + 0x18ULL; // AttrIndex::kAdd (may be 4-byte aligned on odd index!)
            s_add.is_float = false;
            s_c1.addr = e->entry_addr + 0x24ULL;  // Live computed total c1 (DO NOT touch c2 at +0x28!)
            s_c1.is_float = false;
        };

        rt.attr_locked      = true;
        rt.attr_mode        = 5;
        rt.attr_container   = byte_mem::Client::UntagUserPtr(cand);
        rt.attr_entries_ptr = ents_obj;
        rt.attr_sub_off     = 0x18U;
        rt.attr_scale       = sc;
        bind_attr44(e102, rt.phy_entry_addr, rt.phy_att, rt.phy_att_c1);
        bind_attr44(e103, rt.mag_entry_addr, rt.mag_att, rt.mag_att_c1);
        if (e12) { rt.phy_pen.addr = e12->entry_addr + 0x18ULL; rt.pen_scale = sc; }
        if (e13) { rt.mag_pen.addr = e13->entry_addr + 0x18ULL; rt.pen_scale = sc; }

        // Also check sibling 16B Dictionary at +0x30 for PhyThrough(12) / MagThrough(13) (verified 3000 = 30%!)
        if (rt.phy_pen.addr == 0ULL || rt.mag_pen.addr == 0ULL) {
            uint64_t d30 = 0;
            if (cli.Read<uint64_t>(attr_comp + 0x30ULL, d30) && IsValidPtr(d30)) {
                uint64_t ed30 = 0; int32_t c30 = 0;
                std::vector<ProbedDictEntry> e30;
                if (DetectIntDictStride(cli, d30, ed30, c30, e30) == 16U) {
                    for (const auto& pe : e30) {
                        if (pe.key == mlbb::AttrKind::kPhyThrough && rt.phy_pen.addr == 0ULL) {
                            rt.phy_pen.addr = pe.entry_addr + 12ULL;
                            rt.pen_scale = 10; // 500 * 10 = +5000 (+50% pen)
                        } else if (pe.key == mlbb::AttrKind::kMagThrough && rt.mag_pen.addr == 0ULL) {
                            rt.mag_pen.addr = pe.entry_addr + 12ULL;
                            rt.pen_scale = 10;
                        }
                    }
                }
            }
        }

        char db[64];
        std::snprintf(db, sizeof(db), "OK AD44 +0x%llX x%d (P=%d M=%d)",
                      static_cast<unsigned long long>(field_off), sc, e102 ? 1 : 0, e103 ? 1 : 0);
        rt.diag = db;
        return true;
    };

    if (rp.attr_arr_off != 0ULL) {
        if (try_attrdata44_dict(rp.attr_arr_off)) return true;
        if (try_slot(rp.attr_arr_off, rp.attr_mode, rp.attr_sub_off, rp.attr_scale)) return true;
    }
    if (try_attrdata44_dict(0x38ULL)) return true;
    for (uint64_t off = 0x10ULL; off <= 0x240ULL; off += 8ULL) {
        if (off != 0x38ULL && try_attrdata44_dict(off)) return true;
    }
    for (uint64_t off = 0x10ULL; off <= 0x240ULL; off += 8ULL) {
        if (try_slot(off, 0, 0, 0)) return true;
    }
    for (uint64_t off = 0x10ULL; off <= 0x240ULL; off += 8ULL) {
        if (try_any_dict_slot(off)) return true;
    }
    rt.diag = "PROBE NEEDED (DUMP DIAG)";
    return false;
}

static void SyncBotAttrSlot(const byte_mem::Client& cli, BotAttrSlot& s, int32_t want_delta) {
    if (!IsValidAddr4(s.addr)) return;
    if (s.is_float) {
        float cur = 0.0f;
        if (!cli.Read<float>(s.addr, cur) || !std::isfinite(cur)) return;
        const float wd = static_cast<float>(want_delta);
        if (want_delta <= 0) {
            if (s.active && s.applied_fdelta > 0.0f) {
                const float restored = std::max(0.0f, cur - s.applied_fdelta);
                cli.WriteRaw(s.addr, &restored, sizeof(restored));
                s.applied_fdelta = 0.0f;
                s.last_fwritten = restored;
                s.active = false;
            }
            return;
        }
        if (!s.active) {
            if (cur >= wd * 0.9f && wd >= 1000.0f) {
                s.applied_fdelta = wd; s.last_fwritten = cur; s.active = true;
                return;
            }
            const float nv = cur + wd;
            if (cli.WriteRaw(s.addr, &nv, sizeof(nv))) {
                s.applied_fdelta = wd;
                s.last_fwritten = nv;
                s.active = true;
            }
        } else if (std::fabs(cur - s.last_fwritten) > 1.0f || std::fabs(s.applied_fdelta - wd) > 1.0f) {
            const float base_est = (cur + 250.0f < s.last_fwritten) ? cur : std::max(0.0f, cur - s.applied_fdelta);
            const float nv = base_est + wd;
            if (cli.WriteRaw(s.addr, &nv, sizeof(nv))) {
                s.applied_fdelta = wd;
                s.last_fwritten = nv;
            }
        }
        return;
    }
    int32_t cur = 0;
    if (!cli.Read<int32_t>(s.addr, cur)) return;
    if (want_delta <= 0) {
        if (s.active && s.applied_delta > 0) {
            const int32_t restored = std::max<int32_t>(0, cur - s.applied_delta);
            cli.WriteRaw(s.addr, &restored, sizeof(restored));
            s.applied_delta = 0;
            s.last_written = restored;
            s.active = false;
        }
        return;
    }
    if (!s.active) {
        // Anti-double-stack: if Dictionary.Resize() copied our previous boost into a new array, adopt instead of stacking!
        if (want_delta >= 1000 && cur >= want_delta) {
            s.applied_delta = want_delta;
            s.last_written = cur;
            s.active = true;
            return;
        }
        const int64_t nv = std::min<int64_t>(2000000000LL, static_cast<int64_t>(cur) + static_cast<int64_t>(want_delta));
        const int32_t nv32 = static_cast<int32_t>(nv);
        if (cli.WriteRaw(s.addr, &nv32, sizeof(nv32))) {
            s.applied_delta = nv32 - cur;
            s.last_written = nv32;
            s.active = true;
        }
    } else if (cur != s.last_written || s.applied_delta != want_delta) {
        const int64_t base_est = (cur + 250 < s.last_written) ? static_cast<int64_t>(cur)
                                                              : std::max<int64_t>(0LL, static_cast<int64_t>(cur) - static_cast<int64_t>(s.applied_delta));
        const int64_t nv = std::min<int64_t>(2000000000LL, base_est + static_cast<int64_t>(want_delta));
        const int32_t nv32 = static_cast<int32_t>(nv);
        if (cli.WriteRaw(s.addr, &nv32, sizeof(nv32))) {
            s.applied_delta = static_cast<int32_t>(nv - base_est);
            s.last_written = nv32;
        }
    }
}

// Exact Attr44 sync verified against all 18 entries in dc_m_diag1/2.txt:
//   c1 == floor(((base + ex/100) * (10000 + per) / 10000 + add) * (10000 + ap) / 10000)
// Updates BOTH add (+0x18) AND c1 (+0x24) with 4-byte alignment safety, never touches c2 (+0x28), never double-stacks!
static bool SyncAttr44Entry(const byte_mem::Client& cli, uint64_t entry_addr, int32_t expected_key,
                            BotAttrSlot& s_add, BotAttrSlot& s_c1, int32_t want_delta) {
    if (!IsValidAddr4(entry_addr)) return false;
    int32_t raw[11] = {}; // 44 bytes: [0]=hc, [1]=next, [2]=key, [3]=kind, [4]=base, [5]=per, [6]=add, [7]=ap, [8]=ex, [9]=c1, [10]=c2
    if (!cli.ReadRaw(entry_addr, raw, sizeof(raw))) return false;
    if (raw[0] < 0 || raw[2] != expected_key || raw[3] != expected_key) return false;

    const int64_t base_v = raw[4];
    const int64_t per_v  = raw[5];
    const int64_t cur_add = raw[6];
    const int64_t ap_v   = raw[7];
    const int64_t ex_v   = raw[8];
    const int64_t cur_c1 = raw[9];

    auto calc_c1 = [&](int64_t add_val) -> int32_t {
        const int64_t bg = ((base_v + (ex_v / 100LL)) * (10000LL + per_v)) / 10000LL;
        const int64_t tot = ((bg + add_val) * (10000LL + ap_v)) / 10000LL;
        return static_cast<int32_t>(std::clamp<int64_t>(tot, 0LL, 2000000000LL));
    };

    if (want_delta <= 0) {
        if (s_add.active && s_add.applied_delta > 0) {
            const int32_t restored_add = static_cast<int32_t>(std::max<int64_t>(0LL, cur_add - static_cast<int64_t>(s_add.applied_delta)));
            const int32_t restored_c1  = calc_c1(restored_add);
            cli.WriteRaw(entry_addr + 0x18ULL, &restored_add, sizeof(restored_add));
            cli.WriteRaw(entry_addr + 0x24ULL, &restored_c1, sizeof(restored_c1));
            s_add.applied_delta = 0; s_add.last_written = restored_add; s_add.active = false;
            s_c1.applied_delta  = 0; s_c1.last_written  = restored_c1;  s_c1.active  = false;
        }
        return true;
    }

    int64_t orig_add = cur_add;
    if (!s_add.active) {
        // Guard against already-boosted value copied during Dictionary.Resize()
        if (cur_add >= static_cast<int64_t>(want_delta) && want_delta >= 1000) {
            orig_add = cur_add - static_cast<int64_t>(want_delta);
        }
    } else {
        // If game changed real item/buff add, subtract our previous applied_delta cleanly
        if (cur_add >= static_cast<int64_t>(s_add.applied_delta)) {
            orig_add = cur_add - static_cast<int64_t>(s_add.applied_delta);
        } else {
            orig_add = cur_add; // Game completely reset add below our delta
        }
    }

    const int32_t new_add = static_cast<int32_t>(std::clamp<int64_t>(orig_add + static_cast<int64_t>(want_delta), 0LL, 2000000000LL));
    const int32_t new_c1  = calc_c1(new_add);

    if (cur_add != new_add) {
        cli.WriteRaw(entry_addr + 0x18ULL, &new_add, sizeof(new_add));
    }
    if (cur_c1 != new_c1) {
        cli.WriteRaw(entry_addr + 0x24ULL, &new_c1, sizeof(new_c1));
    }
    s_add.applied_delta = static_cast<int32_t>(new_add - orig_add);
    s_add.last_written  = new_add;
    s_add.active        = true;
    s_c1.last_written   = new_c1;
    s_c1.active         = true;
    return true;
}

static void RestoreBotToolsIfApplied(const byte_mem::Client& cli, BotToolsRuntime& rt) {
    if (rt.attr_locked) {
        if (rt.attr_mode == 5) {
            SyncAttr44Entry(cli, rt.phy_entry_addr, mlbb::AttrKind::kPhyAtt, rt.phy_att, rt.phy_att_c1, 0);
            SyncAttr44Entry(cli, rt.mag_entry_addr, mlbb::AttrKind::kMagAtt, rt.mag_att, rt.mag_att_c1, 0);
        } else {
            SyncBotAttrSlot(cli, rt.phy_att, 0);
            SyncBotAttrSlot(cli, rt.phy_att_c1, 0);
            SyncBotAttrSlot(cli, rt.mag_att, 0);
            SyncBotAttrSlot(cli, rt.mag_att_c1, 0);
        }
        SyncBotAttrSlot(cli, rt.phy_pen, 0);
        SyncBotAttrSlot(cli, rt.mag_pen, 0);
    }
    if (rt.god_applied && IsValidPtr(rt.last_self_logic)) {
        const uint8_t z = 0U;
        cli.WriteRaw(rt.last_self_logic + mlbb::LogicFighter::kCantBeHurt, &z, 1U);
        rt.god_applied = false;
    }
    rt.applied_atk = 0;
}

static void UpdateExternalBotTools(const byte_mem::Client& cli, uint64_t lbm,
                                   uint64_t local_show_player, const OverlayConfig& cfg,
                                   const RuntimeProfile& rp, BotToolsRuntime& rt,
                                   WorldSnapshot& ws) {
    if (!IsValidPtr(lbm)) {
        RestoreBotToolsIfApplied(cli, rt);
        rt.ResetAll();
        ws.bot_attr_diag = "NO LBM";
        return;
    }
    lbm = byte_mem::Client::UntagUserPtr(lbm);

    uint64_t self_logic = 0;
    if (!cli.Read<uint64_t>(lbm + mlbb::LogicBattleManager::kRealSelfPlayer, self_logic) || !IsValidPtr(self_logic)) {
        RestoreBotToolsIfApplied(cli, rt);
        rt.ResetAll();
        ws.bot_attr_diag = "NO SELF LOGIC";
        return;
    }
    self_logic = byte_mem::Client::UntagUserPtr(self_logic);
    ws.bot_self_logic = self_logic;

    if (self_logic != rt.last_self_logic) {
        rt.ResetAll();
        rt.last_self_logic = self_logic;
    }

    // 1. Bot-Match Safety Inspection (exact port of jni/MLBB_BotTools.h InspectPlayers)
    int32_t real_cnt = 99;
    cli.Read<int32_t>(lbm + mlbb::LogicBattleManager::kRealPlayerCount, real_cnt);
    ws.bot_real_players = real_cnt;

    int bots = 0, other_humans = 0, warm_bots = 0;
    const uint64_t list_offs[2] = {
        mlbb::LogicBattleManager::kCampAPlayerList,
        mlbb::LogicBattleManager::kCampBPlayerList
    };
    std::vector<uint64_t> lplayers;
    for (uint64_t loff : list_offs) {
        uint64_t lp_list = 0;
        if (!cli.Read<uint64_t>(lbm + loff, lp_list) || !IsValidPtr(lp_list)) continue;
        ReadMonoPointerList(cli, lp_list, lplayers, 24);
        for (uint64_t lp : lplayers) {
            if (!IsValidPtr(lp) || lp == self_logic) continue;
            bool is_bot = false;
            cli.Read<bool>(lp + mlbb::LogicPlayer::kIsRobotPlayer, is_bot);
            uint64_t fpd = 0;
            if (cli.Read<uint64_t>(lp + mlbb::LogicPlayer::kSynFightData, fpd) && IsValidPtr(fpd)) {
                fpd = byte_mem::Client::UntagUserPtr(fpd);
                bool f_rob = false, f_warm = false, f_fake = false;
                cli.Read<bool>(fpd + mlbb::FightPlayerData::kIsRobotPlayer, f_rob);
                cli.Read<bool>(fpd + mlbb::FightPlayerData::kWarmBattleAIRobot, f_warm);
                cli.Read<bool>(fpd + mlbb::FightPlayerData::kFakeRole, f_fake);
                if (f_warm) warm_bots++;
                uint64_t f_uid = 0;
                cli.Read<uint64_t>(fpd + mlbb_ext::FightPlayerData::kAccountId, f_uid);
                if (f_rob || f_warm || f_fake || (f_uid > 0 && f_uid <= 100000ULL)) is_bot = true;
            }
            if (is_bot) ++bots;
            else ++other_humans;
        }
    }
    ws.bot_count        = bots;
    ws.bot_other_humans = other_humans;
    ws.bot_is_warm_rank = (warm_bots > 0);
    const bool solo_bot_lobby = (real_cnt == 1) || (bots > 0 && other_humans == 0);
    ws.bot_is_bot_match = solo_bot_lobby && (!ws.bot_is_warm_rank || cfg.bot_allow_warm_rank);

    // Read live gold + AttrComp pointer (read-only telemetry)
    uint64_t self_pdata = 0;
    if (cli.Read<uint64_t>(self_logic + mlbb::LogicPlayer::kPlayerData, self_pdata) && IsValidPtr(self_pdata)) {
        self_pdata = byte_mem::Client::UntagUserPtr(self_pdata);
        cli.Read<int32_t>(self_pdata + mlbb::PlayerData::kGold, ws.bot_current_gold);
    }
    uint64_t attr_comp = 0;
    if (cli.Read<uint64_t>(self_logic + mlbb::LogicFighter::kAttrComp, attr_comp) && IsValidPtr(attr_comp)) {
        attr_comp = byte_mem::Client::UntagUserPtr(attr_comp);
        ws.bot_attr_comp = attr_comp;
    }

    // HARD SAFETY GATE: ZERO kernel writes in PvP or locked Warm-Rank!
    if (!ws.bot_is_bot_match) {
        RestoreBotToolsIfApplied(cli, rt);
        g_eng.bot_add_gold_req.store(0, std::memory_order_relaxed);
        ws.bot_applied_atk = 0;
        ws.bot_god_active = false;
        ws.bot_attr_diag = ws.bot_is_warm_rank ? "WARM-RANK LOCKED" : "PVP SAFE LOCKED";
        return;
    }

    if (g_eng.bot_reprobe_req.exchange(false, std::memory_order_acq_rel)) {
        RestoreBotToolsIfApplied(cli, rt);
        rt.ResetTargetsOnly();
    }

    // 2. External 1-Hit Attack Boost via auto-probed LogicAttrComp (handles C# Dictionary.Resize() live!)
    if (cfg.bot_one_hit) {
        bool need_probe = (attr_comp != 0ULL && (!rt.attr_probed || attr_comp != rt.last_attr_comp));
        // Detect C# Dictionary._entries[] reallocation mid-match (e.g. item buy / buff / level up!)
        if (!need_probe && rt.attr_locked && rt.attr_mode == 5 && IsValidPtr(rt.attr_container)) {
            uint64_t cur_ents = 0;
            if (!cli.Read<uint64_t>(rt.attr_container + 0x18ULL, cur_ents) ||
                byte_mem::Client::UntagUserPtr(cur_ents) != rt.attr_entries_ptr) {
                need_probe = true;
            }
        }
        if (need_probe) {
            const int32_t ref_ms = ReadRefMoveSpeed(cli, local_show_player);
            ProbeLogicAttrComp(cli, attr_comp, ref_ms, rp, rt);
        }
        if (rt.attr_locked) {
            const int32_t want_atk = std::clamp(cfg.bot_atk_boost, 1000, 25000);
            const int32_t scaled_atk = want_atk * rt.attr_scale;
            const int32_t scaled_pen = 500 * std::max<int32_t>(1, rt.pen_scale);
            if (rt.attr_mode == 5) {
                bool p_ok = (rt.phy_entry_addr == 0ULL) || SyncAttr44Entry(cli, rt.phy_entry_addr, mlbb::AttrKind::kPhyAtt, rt.phy_att, rt.phy_att_c1, scaled_atk);
                bool m_ok = (rt.mag_entry_addr == 0ULL) || SyncAttr44Entry(cli, rt.mag_entry_addr, mlbb::AttrKind::kMagAtt, rt.mag_att, rt.mag_att_c1, scaled_atk);
                if (!p_ok || !m_ok) {
                    rt.attr_probed = false; // Entry shifted -> re-probe next tick
                }
            } else {
                SyncBotAttrSlot(cli, rt.phy_att, scaled_atk);
                SyncBotAttrSlot(cli, rt.phy_att_c1, scaled_atk);
                SyncBotAttrSlot(cli, rt.mag_att, scaled_atk);
                SyncBotAttrSlot(cli, rt.mag_att_c1, scaled_atk);
            }
            SyncBotAttrSlot(cli, rt.phy_pen, scaled_pen);
            SyncBotAttrSlot(cli, rt.mag_pen, scaled_pen);
            rt.applied_atk = want_atk;
        }
    } else {
        if (rt.attr_locked && (rt.phy_att.active || rt.phy_att_c1.active ||
                               rt.mag_att.active || rt.mag_att_c1.active ||
                               rt.phy_pen.active || rt.mag_pen.active)) {
            if (rt.attr_mode == 5) {
                SyncAttr44Entry(cli, rt.phy_entry_addr, mlbb::AttrKind::kPhyAtt, rt.phy_att, rt.phy_att_c1, 0);
                SyncAttr44Entry(cli, rt.mag_entry_addr, mlbb::AttrKind::kMagAtt, rt.mag_att, rt.mag_att_c1, 0);
            } else {
                SyncBotAttrSlot(cli, rt.phy_att, 0);
                SyncBotAttrSlot(cli, rt.phy_att_c1, 0);
                SyncBotAttrSlot(cli, rt.mag_att, 0);
                SyncBotAttrSlot(cli, rt.mag_att_c1, 0);
            }
            SyncBotAttrSlot(cli, rt.phy_pen, 0);
            SyncBotAttrSlot(cli, rt.mag_pen, 0);
        }
        rt.applied_atk = 0;
    }

    // 3. External God Mode (LogicFighter::kCantBeHurt +0x760)
    if (cfg.bot_god_mode) {
        const uint8_t one = 1U;
        if (cli.WriteRaw(self_logic + mlbb::LogicFighter::kCantBeHurt, &one, 1U)) {
            rt.god_applied = true;
        }
    } else if (rt.god_applied) {
        const uint8_t zero = 0U;
        cli.WriteRaw(self_logic + mlbb::LogicFighter::kCantBeHurt, &zero, 1U);
        rt.god_applied = false;
    }

    // 4. External Gold (Auto Keep 9999 + Manual Add +9999)
    int add_gold = g_eng.bot_add_gold_req.exchange(0, std::memory_order_acq_rel);
    if (cfg.bot_keep_gold && ws.bot_current_gold < 9999) {
        add_gold = std::max(add_gold, 9999 - ws.bot_current_gold);
    }
    if (add_gold > 0 && IsValidPtr(self_pdata)) {
        const int32_t target_gold = std::min<int32_t>(999999, std::max<int32_t>(0, ws.bot_current_gold) + add_gold);
        if (cli.WriteRaw(self_pdata + mlbb::PlayerData::kGold, &target_gold, sizeof(target_gold))) {
            ws.bot_current_gold = target_gold;
        }
    }

    ws.bot_applied_atk = rt.applied_atk;
    ws.bot_god_active  = rt.god_applied;
    ws.bot_attr_diag   = rt.diag;
}

// =========================================================================

// =========================================================================
// Stage 4.9f Read-Only Internal Ling (No-Touch) Exact ABI & Ctrl Resolver
// Runs ONLY on manual Dump Diag (zero runtime overhead, zero game writes!):
//  1) Cold/zRAM-safe, page-clipped ReadDiagMem (ReadRaw -> ReadTextPatch -> process_vm_readv)
//  2) Uses EXACT disassembled il2cpp_method_get_name logic:
//       slot = (nidx >> 24) & 7 (1-based: slot 1..3 -> split_base + (slot-1)*0xC0, metaHdr@+0x18, metaBase@+0x28, strOff=*(metaHdr+0x1C))
//       plus dynamic name table fallback when (int8_t)mb[0x4B] < 0!
//  3) Auto-calibrates Il2CppClass->methods (+0x88), method_count (+0x100), AND MethodInfo->klass offset (no hardcoded +0x10!)
//  4) Decodes GlobalMetadata ParameterDefinition names for MD_HIT #0..#3 (BattleReceiveMessage::NewSendSkillBattleOperData,
//     CommonAttackOmniDirectional_New::SendSkillRequest, KeySkillContinuous::SendSkillMsg)!
//  5) Walks cls->methods[0..mcnt-1] directly on BattleReceiveMessage, CommonAttackOmniDirectional_New, KeySkillContinuous,
//     BattleBridge, UIKeySkill, BattleManager, ShowBattleCamera, ShowSelfPlayer, LogicSkillComp, ShowSkillComp —
//     dumping exact Fn (csharp+RVA / logic+RVA), STATIC/INST, LiveParamTypes, 24 ARM64 words, and live Ctrl (`this`)!
// =========================================================================
static bool ReadDiagMem(const byte_mem::Client& cli, uint64_t addr, void* out_buf, uint32_t size) {
    if (!out_buf || size == 0U || !IsValidUserAddr(addr)) return false;
    uint64_t cur = byte_mem::Client::UntagUserPtr(addr);
    uint8_t* dst = static_cast<uint8_t*>(out_buf);
    uint32_t rem = size;
    while (rem > 0U) {
        const uint32_t pg_rem = static_cast<uint32_t>(0x1000ULL - (cur & 0xFFFULL));
        const uint32_t chunk  = std::min(rem, pg_rem);
        bool ok = cli.ReadRaw(cur, dst, chunk);
        if (!ok) ok = cli.ReadTextPatch(cur, dst, chunk);
        if (!ok && cli.TargetPid() > 0) {
            struct iovec liv{ dst, chunk };
            struct iovec riv{ reinterpret_cast<void*>(static_cast<uintptr_t>(cur)), chunk };
            ok = (::syscall(__NR_process_vm_readv, cli.TargetPid(), &liv, 1UL, &riv, 1UL, 0UL) == static_cast<ssize_t>(chunk));
        }
        if (!ok) return false;
        cur += chunk;
        dst += chunk;
        rem -= chunk;
    }
    return true;
}

template <typename T>
static bool ReadDiagT(const byte_mem::Client& cli, uint64_t addr, T& out) {
    return ReadDiagMem(cli, addr, &out, static_cast<uint32_t>(sizeof(T)));
}

static const char* Il2CppTypeEnumName(uint8_t t) {
    switch (t) {
        case 0x01: return "void";    case 0x02: return "bool";   case 0x03: return "char";
        case 0x04: return "i8";      case 0x05: return "u8";     case 0x06: return "i16";
        case 0x07: return "u16";     case 0x08: return "i32";    case 0x09: return "u32";
        case 0x0A: return "i64";     case 0x0B: return "u64";    case 0x0C: return "f32";
        case 0x0D: return "f64";     case 0x0E: return "string"; case 0x0F: return "ptr";
        case 0x10: return "byref";   case 0x11: return "struct"; case 0x12: return "class";
        case 0x14: return "array";   case 0x15: return "geninst";case 0x18: return "intptr";
        case 0x19: return "uintptr"; case 0x1C: return "object"; case 0x1D: return "szarray";
        default:   return "unk";
    }
}

struct ProbeExecSeg { uint64_t s; uint64_t e; char tag[16]; char perms[8]; };

static bool AddrInExecSegs(uint64_t addr, const std::vector<ProbeExecSeg>& segs) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(addr);
    for (const auto& es : segs) if (u >= es.s && u < es.e) return true;
    return false;
}

static void DumpArm64Words(const byte_mem::Client& cli, const char* prefix, uint64_t addr,
                           int count, FILE* f) {
    if (!f || !IsValidAddr4(addr) || count <= 0) return;
    addr = byte_mem::Client::UntagUserPtr(addr);
    const int n = std::min(count, 96);
    uint32_t code[96] = {};
    if (!ReadDiagMem(cli, addr, code, static_cast<uint32_t>(n * 4))) {
        std::fprintf(f, "%s @0x%llx: <read failed>\n", prefix, static_cast<unsigned long long>(addr));
        return;
    }
    for (int row = 0; row < n; row += 8) {
        std::fprintf(f, "%s[%2d..%2d]:", prefix, row, std::min(n - 1, row + 7));
        for (int k = row; k < n && k < row + 8; ++k) std::fprintf(f, " %08X", code[k]);
        std::fprintf(f, "\n");
    }
}

static uint64_t FindElfExport(const byte_mem::Client& cli, uint64_t base, const char* want_name) {
    if (!IsValidPtr(base) || !want_name) return 0ULL;
    base = byte_mem::Client::UntagUserPtr(base);
    uint8_t ehdr[64] = {};
    if (!ReadDiagMem(cli, base, ehdr, sizeof(ehdr))) return 0ULL;
    if (ehdr[0] != 0x7F || ehdr[1] != 'E' || ehdr[2] != 'L' || ehdr[3] != 'F' || ehdr[4] != 2) return 0ULL;
    uint64_t e_phoff = 0; uint16_t e_phentsize = 0, e_phnum = 0;
    std::memcpy(&e_phoff, ehdr + 32, 8);
    std::memcpy(&e_phentsize, ehdr + 54, 2);
    std::memcpy(&e_phnum, ehdr + 56, 2);
    if (e_phentsize < 56 || e_phnum == 0 || e_phnum > 32) return 0ULL;

    uint64_t dyn_va = 0, dyn_sz = 0;
    for (uint16_t i = 0; i < e_phnum; ++i) {
        uint8_t ph[56] = {};
        if (!ReadDiagMem(cli, base + e_phoff + static_cast<uint64_t>(i) * e_phentsize, ph, 56)) continue;
        uint32_t p_type = 0; uint64_t p_vaddr = 0, p_memsz = 0;
        std::memcpy(&p_type, ph + 0, 4);
        std::memcpy(&p_vaddr, ph + 16, 8);
        std::memcpy(&p_memsz, ph + 40, 8);
        if (p_type == 2U) { dyn_va = base + p_vaddr; dyn_sz = std::min<uint64_t>(p_memsz, 4096ULL); break; }
    }
    if (!dyn_va || dyn_sz < 16ULL) return 0ULL;
    std::vector<uint64_t> dyn(static_cast<size_t>(dyn_sz / 8ULL), 0ULL);
    if (!ReadDiagMem(cli, dyn_va, dyn.data(), static_cast<uint32_t>(dyn_sz))) return 0ULL;
    uint64_t strtab = 0, symtab = 0, strsz = 0, hash_va = 0;
    for (size_t i = 0; i + 1 < dyn.size(); i += 2) {
        const uint64_t d_tag = dyn[i], d_val = dyn[i + 1];
        if (d_tag == 0ULL) break;
        if (d_tag == 5ULL)  strtab = (d_val < base) ? (base + d_val) : d_val;
        if (d_tag == 6ULL)  symtab = (d_val < base) ? (base + d_val) : d_val;
        if (d_tag == 10ULL) strsz  = d_val;
        if (d_tag == 4ULL)  hash_va = (d_val < base) ? (base + d_val) : d_val;
    }
    if (!strtab || !symtab) return 0ULL;
    uint32_t nsyms = 2048U;
    if (hash_va) {
        uint32_t h[2] = {};
        if (ReadDiagMem(cli, hash_va, h, 8) && h[1] > 0U && h[1] < 200000U) nsyms = std::min<uint32_t>(h[1], 12000U);
    }
    struct Elf64Sym { uint32_t st_name; uint8_t st_info; uint8_t st_other; uint16_t st_shndx; uint64_t st_value; uint64_t st_size; };
    std::vector<Elf64Sym> syms(128);
    for (uint32_t off = 0; off < nsyms; off += 128U) {
        const uint32_t cnt = std::min<uint32_t>(128U, nsyms - off);
        if (!ReadDiagMem(cli, symtab + static_cast<uint64_t>(off) * 24ULL, syms.data(), cnt * 24U)) break;
        for (uint32_t i = 0; i < cnt; ++i) {
            if (syms[i].st_value == 0ULL || syms[i].st_name == 0U) continue;
            if (strsz > 0ULL && syms[i].st_name >= strsz) continue;
            if (ReadCString(cli, strtab + syms[i].st_name, 48) == want_name) return base + syms[i].st_value;
        }
    }
    return 0ULL;
}

static void DumpNoTouchDiscoveryProbe(const byte_mem::Client& cli, const WorldSnapshot& ws,
                                      const MlbbTypeCache& tc, const ModuleMaps& logic_m,
                                      const ModuleMaps& csharp_m, const ModuleMaps& unity_m, FILE* f) {
    if (!f || ws.pid <= 0) return;
    std::fprintf(f, "\n=== Stage 4.9j Internal Ling (No-Touch) Exact ABI & CodeGen MethodPointers Resolver ===\n");
    std::fprintf(f, "DriverCaps: HasTextPatch=%d\n", cli.HasTextPatch() ? 1 : 0);

    // 1. UnityMain TID + Exec segments + global-csharp-metadata.dat VMA
    {
        char tdir[64];
        const std::string tk_fmt = DC_STR("/proc/%d/task");
        std::snprintf(tdir, sizeof(tdir), tk_fmt.c_str(), ws.pid);
        DIR* d = opendir(tdir);
        int unity_tid = -1, total_tids = 0;
        if (d) {
            struct dirent* e = nullptr;
            while ((e = readdir(d)) != nullptr) {
                if (!std::isdigit(static_cast<unsigned char>(e->d_name[0]))) continue;
                total_tids++;
                char cpath[96];
                std::snprintf(cpath, sizeof(cpath), "%s/%s/comm", tdir, e->d_name);
                std::ifstream cf(cpath);
                std::string comm;
                if (std::getline(cf, comm)) {
                    while (!comm.empty() && (comm.back() == '\n' || comm.back() == '\r')) comm.pop_back();
                    if (comm == "UnityMain") unity_tid = std::atoi(e->d_name);
                }
            }
            closedir(d);
        }
        std::fprintf(f, "ProcTask: pid=%d UnityMain_tid=%d totalThreads=%d\n", ws.pid, unity_tid, total_tids);
    }

    std::vector<ProbeExecSeg> exec_segs;
    std::vector<ProbeExecSeg> data_segs;
    uint64_t meta_s = 0, meta_e = 0;
    uint64_t bm_name_p = 0;
    if (IsValidPtr(tc.cls_bm)) {
        ReadDiagT<uint64_t>(cli, byte_mem::Client::UntagUserPtr(tc.cls_bm) + mlbb::Il2Cpp::kClassNameOff, bm_name_p);
        bm_name_p = byte_mem::Client::UntagUserPtr(bm_name_p);
    }
    {
        char mpath[64];
        const std::string mp_fmt = DC_STR("/proc/%d/maps");
        std::snprintf(mpath, sizeof(mpath), mp_fmt.c_str(), ws.pid);
        std::ifstream mf(mpath);
        const std::string s_log = DC_STR("liblogic.so");
        const std::string s_cs  = DC_STR("libcsharp.so");
        const std::string s_uni = DC_STR("libunity.so");
        std::string line;
        while (std::getline(mf, line)) {
            std::istringstream iss(line);
            std::string rng, perms;
            if (!(iss >> rng >> perms)) continue;
            const size_t dash = rng.find('-');
            if (dash == std::string::npos) continue;
            const uint64_t s = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
            const uint64_t e = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
            if (bm_name_p >= s && bm_name_p < e) { meta_s = s; meta_e = e; }
            if (perms.size() >= 3 && perms[2] == 'x') {
                const char* tag = nullptr;
                if (line.find(s_log) != std::string::npos)      tag = "logic";
                else if (line.find(s_cs) != std::string::npos)  tag = "csharp";
                else if (line.find(s_uni) != std::string::npos) tag = "unity";
                if (tag) {
                    ProbeExecSeg es{ s, e, "", "" };
                    std::snprintf(es.tag, sizeof(es.tag), "%s", tag);
                    std::snprintf(es.perms, sizeof(es.perms), "%s", perms.c_str());
                    exec_segs.push_back(es);
                }
            } else if (perms.size() >= 1 && perms[0] == 'r' && (e - s) <= (128ULL << 20)) {
                const char* dtag = nullptr;
                if (line.find(s_cs) != std::string::npos)       dtag = "csharp";
                else if (line.find(s_log) != std::string::npos) dtag = "logic";
                if (dtag) {
                    ProbeExecSeg ds{ s, e, "", "" };
                    std::snprintf(ds.tag, sizeof(ds.tag), "%s", dtag);
                    std::snprintf(ds.perms, sizeof(ds.perms), "%s", perms.c_str());
                    data_segs.push_back(ds);
                }
            }
        }
    }

    auto fmt_fn_rva = [&](uint64_t fn_addr, char* out_buf, size_t out_sz) {
        const uint64_t u = byte_mem::Client::UntagUserPtr(fn_addr);
        for (const auto& es : exec_segs) {
            if (u >= es.s && u < es.e) {
                const uint64_t base = (std::strcmp(es.tag, "logic") == 0)  ? logic_m.base
                                    : (std::strcmp(es.tag, "csharp") == 0) ? csharp_m.base
                                                                           : unity_m.base;
                std::snprintf(out_buf, out_sz, "%s+0x%llX", es.tag, static_cast<unsigned long long>(u - base));
                return;
            }
        }
        std::snprintf(out_buf, out_sz, "raw=0x%llx", static_cast<unsigned long long>(u));
    };

    // 2. Build 1-based SplitMeta string-table lookup matching il2cpp_method_get_name EXACTLY!
    //    slot = (nidx >> 24) & 7 (1-based: 1..3) -> desc = split_base + (slot - 1) * 0xC0
    //    metaHdr = *(desc + 0x18), metaBase = *(desc + 0x28), strOff = *(int32*)(metaHdr + 0x1C)
    uint64_t slot_str_base[8] = {};
    uint32_t slot_str_sz[8]   = {};
    if (IsValidPtr(tc.split_base_ptr)) {
        for (uint32_t s = 1U; s <= 4U; ++s) {
            const uint64_t desc = byte_mem::Client::UntagUserPtr(tc.split_base_ptr) +
                                  static_cast<uint64_t>(s - 1U) * mlbb::Il2Cpp::kSplitSlotStride;
            uint64_t meta_hdr = 0, meta_base = 0;
            if (!ReadDiagT<uint64_t>(cli, desc + 0x18ULL, meta_hdr) || !IsValidPtr(meta_hdr)) continue;
            if (!ReadDiagT<uint64_t>(cli, desc + 0x28ULL, meta_base) || !IsValidPtr(meta_base)) meta_base = meta_hdr;
            meta_hdr  = byte_mem::Client::UntagUserPtr(meta_hdr);
            meta_base = byte_mem::Client::UntagUserPtr(meta_base);
            uint32_t mag[12] = {};
            if (ReadDiagMem(cli, meta_hdr, mag, sizeof(mag)) && mag[0] == 0xFAB11BAFU) {
                const uint32_t s_off = mag[7]; // +0x1C! Verified directly from il2cpp_method_get_name+0x44!
                const uint32_t s_sz  = mag[8]; // +0x20
                slot_str_base[s] = meta_base + s_off;
                slot_str_sz[s]   = (s_sz > 0U && s_sz < 0x1000000U) ? s_sz : 0x500000U;
            }
        }
    }
    // Also decode dynamic name table base from il2cpp_method_get_name+0x54 (ADRP + ADD)
    uint64_t dyn_name_tbl = 0ULL;
    const uint64_t fn_get_name = FindElfExport(cli, logic_m.base, "il2cpp_method_get_name");
    if (fn_get_name) {
        uint32_t ins[2] = {};
        if (ReadDiagMem(cli, fn_get_name + 0x54ULL, ins, sizeof(ins))) {
            const uint32_t adrp = ins[0], add = ins[1];
            if ((adrp & 0x9F000000U) == 0x90000000U && (add & 0xFF800000U) == 0x91000000U) {
                int64_t imm = static_cast<int64_t>((((adrp >> 5) & 0x7FFFFU) << 2) | ((adrp >> 29) & 3U));
                if (imm & (1LL << 20)) imm -= (1LL << 21);
                const uint64_t pg = ((fn_get_name + 0x54ULL) & ~0xFFFULL) + static_cast<uint64_t>(imm << 12);
                const uint64_t aimm = ((add >> 10) & 0xFFFU) << ((add & (1U << 22)) ? 12 : 0);
                dyn_name_tbl = pg + aimm;
            }
        }
    }
    std::fprintf(f, "SplitStr(1-based): s1=0x%llx s2=0x%llx s3=0x%llx dynTbl=0x%llx\n",
                 static_cast<unsigned long long>(slot_str_base[1]),
                 static_cast<unsigned long long>(slot_str_base[2]),
                 static_cast<unsigned long long>(slot_str_base[3]),
                 static_cast<unsigned long long>(dyn_name_tbl));

    auto resolve_mi_name = [&](uint32_t nidx, int8_t b4b) -> std::string {
        const uint32_t low24 = nidx & 0x00FFFFFFU;
        if (b4b < 0 && IsValidPtr(dyn_name_tbl)) {
            uint64_t sp = 0;
            if (ReadDiagT<uint64_t>(cli, dyn_name_tbl + static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(nidx))) * 8ULL, sp) &&
                IsValidUserAddr(sp)) {
                return ReadCString(cli, sp, 56);
            }
        }
        const uint32_t slot = (nidx >> 24) & 7U;
        if (slot >= 1U && slot < 8U && slot_str_base[slot] != 0ULL && low24 < slot_str_sz[slot]) {
            return ReadCString(cli, slot_str_base[slot] + low24, 56);
        }
        return "";
    };

    // 3. Auto-calibrate Il2CppClass->methods, method_count, AND MethodInfo->klass offset on BattleManager!
    uint64_t anchor_fn0 = 0, anchor_fn1 = 0, anchor_md0 = 0, anchor_md1 = 0;
    uint32_t anchor_tok0 = 0, anchor_tok1 = 0;
    (void)anchor_md1;
    uint32_t cls_methods_off = 0x90U;
    uint32_t cls_mcnt_off    = 0x100U;
    uint32_t mi_cls_off      = 0x18U;
    uint32_t mi_params_off   = 0x28U;
    bool     cls_cal_ok      = false;
    if (IsValidPtr(tc.cls_bm)) {
        const uint64_t bmc = byte_mem::Client::UntagUserPtr(tc.cls_bm);
        uint64_t cq[40] = {};
        if (ReadDiagMem(cli, bmc, cq, sizeof(cq))) {
            // Score EVERY candidate pointer field in Il2CppClass (+0x50..+0xE0) across 8 entries!
            // cls+0x88 is PropertyInfo[] (~2/8 hits on get/set), whereas TRUE cls->methods (+0x90) hits 8/8!
            int best_m_hits = 0;
            for (uint32_t fi = 10U; fi < 28U; ++fi) {
                if (!IsValidPtr(cq[fi])) continue;
                const uint64_t cand_arr = byte_mem::Client::UntagUserPtr(cq[fi]);
                uint64_t mp[8] = {};
                if (!ReadDiagMem(cli, cand_arr, mp, sizeof(mp))) continue;
                int hits = 0;
                uint32_t found_j = 0;
                for (int k = 0; k < 8; ++k) {
                    if (!IsValidPtr(mp[k])) continue;
                    uint64_t mq[12] = {};
                    if (!ReadDiagMem(cli, mp[k], mq, sizeof(mq))) continue;
                    for (uint32_t j = 1U; j < 8U; ++j) {
                        if (byte_mem::Client::UntagUserPtr(mq[j]) == bmc && AddrInExecSegs(mq[0], exec_segs)) {
                            hits++; found_j = j; break;
                        }
                    }
                }
                if (hits >= 4 && hits > best_m_hits) {
                    best_m_hits     = hits;
                    cls_methods_off = fi * 8U;
                    mi_cls_off      = found_j * 8U;
                    cls_cal_ok      = true;
                }
            }
            if (cls_cal_ok) {
                const uint64_t bm_marr = byte_mem::Client::UntagUserPtr(cq[cls_methods_off / 8U]);
                uint16_t bm_mcnt = 126U;
                std::memcpy(&bm_mcnt, reinterpret_cast<const uint8_t*>(cq) + cls_mcnt_off, 2);
                const uint32_t bm_walk = (bm_mcnt > 0U && bm_mcnt <= 512U) ? bm_mcnt : 128U;
                std::vector<uint64_t> tmp_m(bm_walk, 0ULL);
                std::vector<uint64_t> valid_bm_mis;
                if (ReadDiagMem(cli, bm_marr, tmp_m.data(), bm_walk * 8U)) {
                    for (uint32_t k = 0; k < bm_walk; ++k) {
                        if (!IsValidPtr(tmp_m[k])) continue;
                        uint64_t k_chk = 0;
                        if (!ReadDiagT<uint64_t>(cli, byte_mem::Client::UntagUserPtr(tmp_m[k]) + mi_cls_off, k_chk)) continue;
                        if (byte_mem::Client::UntagUserPtr(k_chk) != bmc) continue;
                        valid_bm_mis.push_back(byte_mem::Client::UntagUserPtr(tmp_m[k]));
                    }
                }
                const uint32_t true_cnt = static_cast<uint32_t>(valid_bm_mis.size());
                std::fprintf(f, "Calibrated Layout: methods_off=+0x%X mcnt_off=+0x%X mi_cls_off=+0x%X (BM valid=%u/%u)\n",
                             cls_methods_off, cls_mcnt_off, mi_cls_off, true_cnt, bm_walk);
                // Capture anchor pair from consecutive BM MethodInfos (e.g. token 0x060059C1 & 0x060059C2)
                // to locate Il2CppCodeGenModule::methodPointers[] directly in libcsharp.so!
                for (int k = 0; k < 2 && k < static_cast<int>(true_cnt); ++k) {
                    const uint64_t mp = valid_bm_mis[static_cast<size_t>(k)];
                    uint64_t mq[12] = {};
                    if (ReadDiagMem(cli, mp, mq, sizeof(mq))) {
                        const uint8_t* mb = reinterpret_cast<const uint8_t*>(mq);
                        uint32_t tok = 0, nidx = 0;
                        std::memcpy(&tok,  mb + 0x40, 4);
                        std::memcpy(&nidx, mb + 0x4C, 4);
                        const std::string nm = resolve_mi_name(nidx, static_cast<int8_t>(mb[0x4B]));
                        if (k == 0) { anchor_fn0 = byte_mem::Client::UntagUserPtr(mq[0]); anchor_tok0 = tok; anchor_md0 = byte_mem::Client::UntagUserPtr(mq[5]); }
                        if (k == 1) { anchor_fn1 = byte_mem::Client::UntagUserPtr(mq[0]); anchor_tok1 = tok; anchor_md1 = byte_mem::Client::UntagUserPtr(mq[5]); }
                        std::fprintf(f, "  BM.mi[%d] '%s' @0x%llx tok=0x%08X fn=0x%llx\n",
                                     k, nm.c_str(), static_cast<unsigned long long>(mp), tok,
                                     static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(mq[0])));
                    }
                }
                // Auto-detect mi_params_off: find a BM method with pcnt >= 1 and check which qword points to ParameterInfo/Il2CppType*
                for (uint32_t k = 0; k < true_cnt && k < 64U; ++k) {
                    uint64_t mq[12] = {};
                    if (!ReadDiagMem(cli, valid_bm_mis[k], mq, sizeof(mq))) continue;
                    const uint8_t pcnt = reinterpret_cast<const uint8_t*>(mq)[0x4A];
                    if (pcnt == 0 || pcnt > 8) continue;
                    for (uint32_t pj : { 4U, 5U, 3U, 6U }) {
                        if (pj * 8U == mi_cls_off || !IsValidPtr(mq[pj])) continue;
                        uint64_t pe[2] = {};
                        if (!ReadDiagMem(cli, mq[pj], pe, 16)) continue;
                        // ParameterInfo is { const char* name; int32 pos; uint32 token; const Il2CppType* type; } OR { const Il2CppType* type; }
                        if (IsValidPtr(pe[0])) {
                            uint8_t tb[16] = {};
                            if (ReadDiagMem(cli, pe[0], tb, 16) && tb[10] >= 0x01 && tb[10] <= 0x1E) {
                                mi_params_off = pj * 8U; break;
                            }
                        }
                        if (IsValidPtr(pe[1])) {
                            uint8_t tb[16] = {};
                            if (ReadDiagMem(cli, pe[1], tb, 16) && tb[10] >= 0x01 && tb[10] <= 0x1E) {
                                mi_params_off = pj * 8U; break;
                            }
                        }
                    }
                    break;
                }
            }
        }
    }

    // 4. Parse GlobalMetadata header + Decode exact ParameterDefinition names for MD_HIT #0..#3!
    uint32_t str_off = 0, str_sz = 0, methods_off = 0, methods_sz = 0, params_off = 0, params_sz = 0;
    uint32_t tdefs_off = 0, tdefs_sz = 0, tdef_stride = 92U;
    struct MdHitRec {
        std::string owner;
        std::string name;
        uint32_t    token  = 0;
        uint32_t    gidx   = 0;
        uint16_t    pcnt   = 0;
        bool        is_static = false;
    };
    std::vector<MdHitRec> md_hit_recs;
    std::vector<std::string> discovered_owner_cls;
    if (meta_s != 0ULL && meta_e > meta_s) {
        const uint64_t meta_sz = meta_e - meta_s;
        uint32_t hdr[64] = {};
        if (ReadDiagMem(cli, meta_s, hdr, sizeof(hdr))) {
            const int base_hi = (hdr[3] > 0U && hdr[3] < 0x1000U && (hdr[3] + hdr[4] == hdr[5])) ? 3 : 2;
            str_off     = hdr[base_hi + 2 * 2];  str_sz     = hdr[base_hi + 2 * 2 + 1];
            methods_off = hdr[base_hi + 5 * 2];  methods_sz = hdr[base_hi + 5 * 2 + 1];
            params_off  = hdr[base_hi + 10 * 2]; params_sz  = hdr[base_hi + 10 * 2 + 1];
            tdefs_off   = hdr[base_hi + 19 * 2]; tdefs_sz   = hdr[base_hi + 19 * 2 + 1];
            if (tdefs_sz % 92U == 0U) tdef_stride = 92U;
            else if (tdefs_sz % 88U == 0U) tdef_stride = 88U;
            else if (tdefs_sz % 96U == 0U) tdef_stride = 96U;

            std::vector<uint32_t> target_nidxs;
            std::vector<std::string> target_names;
            if (str_off > 0U && static_cast<uint64_t>(str_off) + str_sz <= meta_sz) {
                const uint64_t scan_s = meta_s + str_off;
                const uint32_t ch_sz = 65536U;
                std::vector<char> sbuf(ch_sz + 32U, 0);
                const char* ndls[4] = { "SendSkillRequest", "NewSendSkillBattleOperData", "SendSkillMsg", "SendUseSkill" };
                for (uint32_t off = 0U; off < str_sz; off += ch_sz) {
                    const uint32_t nb = std::min<uint32_t>(ch_sz, str_sz - off);
                    if (!ReadDiagMem(cli, scan_s + off, sbuf.data(), nb)) continue;
                    for (int ni = 0; ni < 4 && target_nidxs.size() < 16U; ++ni) {
                        const size_t nlen = std::strlen(ndls[ni]);
                        for (uint32_t p = 0U; p + nlen < nb && target_nidxs.size() < 16U; ++p) {
                            if (sbuf[p] == ndls[ni][0] && std::memcmp(sbuf.data() + p, ndls[ni], nlen) == 0) {
                                uint32_t a = p;
                                while (a > 0 && p - a < 32 && sbuf[a - 1] >= 32 && sbuf[a - 1] < 127) --a;
                                uint32_t b = p + static_cast<uint32_t>(nlen);
                                while (b < nb && b - a < 64 && sbuf[b] >= 32 && sbuf[b] < 127) ++b;
                                const uint32_t nidx = off + a;
                                if (std::find(target_nidxs.begin(), target_nidxs.end(), nidx) == target_nidxs.end()) {
                                    target_nidxs.push_back(nidx);
                                    target_names.emplace_back(sbuf.data() + a, b - a);
                                }
                                p = b;
                            }
                        }
                    }
                }
                if (methods_off > 0U && (methods_sz % 32U) == 0U && !target_nidxs.empty()) {
                    const uint32_t total_m = methods_sz / 32U;
                    const uint32_t batch_m = 2048U;
                    std::vector<uint32_t> mb(batch_m * 8U, 0U);
                    int md_hits = 0;
                    for (uint32_t mi = 0U; mi < total_m && md_hits < 12; mi += batch_m) {
                        const uint32_t cnt = std::min<uint32_t>(batch_m, total_m - mi);
                        if (!ReadDiagMem(cli, meta_s + methods_off + static_cast<uint64_t>(mi) * 32ULL, mb.data(), cnt * 32U)) continue;
                        for (uint32_t j = 0U; j < cnt && md_hits < 12; ++j) {
                            const uint32_t* md = mb.data() + j * 8U;
                            const uint32_t lo0 = md[0] & 0x00FFFFFFU;
                            for (size_t ti = 0; ti < target_nidxs.size(); ++ti) {
                                if (lo0 != target_nidxs[ti]) continue;
                                std::string ocls = "?";
                                const uint32_t dti = md[1] & 0x00FFFFFFU;
                                if (dti < (tdefs_sz / tdef_stride)) {
                                    uint32_t td0 = 0;
                                    if (ReadDiagT<uint32_t>(cli, meta_s + tdefs_off + static_cast<uint64_t>(dti) * tdef_stride, td0)) {
                                        ocls = resolve_mi_name(td0, 0);
                                        if (!ocls.empty() && std::find(discovered_owner_cls.begin(), discovered_owner_cls.end(), ocls) == discovered_owner_cls.end())
                                            discovered_owner_cls.push_back(ocls);
                                    }
                                }
                                const uint16_t pcnt   = static_cast<uint16_t>((md[7] >> 16) & 0xFFFFU);
                                const uint32_t pstart = md[3] & 0x00FFFFFFU;
                                const uint16_t mflg   = static_cast<uint16_t>(md[6] & 0xFFFFU);
                                const uint32_t m_gidx  = mi + j;
                                const uint32_t m_token = md[5];
                                md_hit_recs.push_back(MdHitRec{ ocls, target_names[ti], m_token, m_gidx, pcnt, (mflg & 0x0010U) != 0U });
                                std::fprintf(f, "  MD_HIT #%d: %s::%s (%s pcnt=%u tok=0x%08X gidx=%u nidx=0x%08X)\n",
                                             md_hits++, ocls.c_str(), target_names[ti].c_str(),
                                             (mflg & 0x0010U) ? "STATIC" : "INST", pcnt, m_token, m_gidx, md[0]);
                                if (pcnt > 0 && pcnt <= 12 && md[3] != 0xFFFFFFFFU && params_off > 0U && pstart + pcnt <= (params_sz / 12U)) {
                                    std::fprintf(f, "    MetaParams:");
                                    for (uint16_t pk = 0; pk < pcnt; ++pk) {
                                        uint32_t pd[3] = {};
                                        if (ReadDiagMem(cli, meta_s + params_off + static_cast<uint64_t>(pstart + pk) * 12ULL, pd, 12)) {
                                            const std::string pnm = resolve_mi_name(pd[0], 0);
                                            std::fprintf(f, " [%u]'%s'(tidx=0x%X)", pk, pnm.c_str(), pd[2]);
                                        }
                                    }
                                    std::fprintf(f, "\n");
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // 5. Resolve focused high-value classes (BattleReceiveMessage, CommonAttackOmniDirectional_New, KeySkillContinuous,
    //    BattleBridge, UIKeySkill, BattleManager, ShowBattleCamera, ShowSelfPlayer, LogicSkillComp, ShowSkillComp)
    std::vector<std::pair<std::string, uint64_t>> resolved_classes;
    auto add_cls = [&](const std::string& cn, uint64_t cp) {
        if (!IsValidPtr(cp)) return;
        cp = byte_mem::Client::UntagUserPtr(cp);
        for (const auto& rc : resolved_classes) if (rc.second == cp) return;
        resolved_classes.emplace_back(cn, cp);
    };
    if (IsValidPtr(tc.cls_bm))  add_cls("BattleManager", tc.cls_bm);
    if (IsValidPtr(tc.cls_sbc)) add_cls("ShowBattleCamera", tc.cls_sbc);
    if (IsValidPtr(ws.self_show_ptr)) {
        uint64_t ssc = 0;
        if (ReadDiagT<uint64_t>(cli, ws.self_show_ptr, ssc) && IsValidPtr(ssc)) add_cls("ShowSelfPlayer", ssc);
    }

    auto want_cls_name = [&](const std::string& cn) -> bool {
        if (cn == "BattleReceiveMessage" || cn == "CommonAttackOmniDirectional_New" ||
            cn == "KeySkillContinuous" || cn == "BattleBridge" || cn == "UIKeySkill" ||
            cn == "UIBattleMgr" || cn == "ShowSkillComp" || cn == "LogicSkillComp" ||
            cn == "OperType_Battle_CastSkill") return true;
        for (const auto& oc : discovered_owner_cls) if (cn == oc) return true;
        return false;
    };

    for (uint32_t s = 0; s < 8U; ++s) {
        if (!IsValidPtr(tc.slot_tables[s])) continue;
        const uint64_t begin_a = tc.slot_tables[s];
        const uint64_t end_a   = begin_a + 65536ULL * 8ULL;
        uint64_t raw[512];
        int unmapped = 0;
        for (uint64_t cur = begin_a; cur < end_a; ) {
            const uint64_t pg_rem  = 0x1000ULL - (cur & 0xFFFULL);
            const uint64_t chunk_b = std::min<uint64_t>(pg_rem, end_a - cur);
            const uint32_t n       = static_cast<uint32_t>(chunk_b / 8ULL);
            const uint64_t raddr   = cur;
            cur += chunk_b;
            if (n == 0U || !ReadDiagMem(cli, raddr, raw, n * 8U)) {
                if (++unmapped >= 8) break;
                continue;
            }
            unmapped = 0;
            std::vector<uint64_t> cls_list;
            cls_list.reserve(n);
            for (uint32_t k = 0; k < n; ++k) if (IsValidPtr(raw[k])) cls_list.push_back(byte_mem::Client::UntagUserPtr(raw[k]));
            if (cls_list.empty()) continue;
            std::vector<uint64_t> nptrs(cls_list.size(), 0ULL);
            std::vector<byte_batch_item> batch;
            batch.reserve(cls_list.size());
            for (size_t i = 0; i < cls_list.size(); ++i) {
                batch.push_back({ cls_list[i] + mlbb::Il2Cpp::kClassNameOff, reinterpret_cast<uint64_t>(&nptrs[i]), 8U, 0 });
            }
            const bool bok = cli.BatchRead(batch);
            for (size_t i = 0; i < cls_list.size(); ++i) {
                uint64_t np = bok && batch[i].status == 0 ? nptrs[i] : 0ULL;
                if (np == 0ULL) ReadDiagT<uint64_t>(cli, cls_list[i] + mlbb::Il2Cpp::kClassNameOff, np);
                if (!IsValidUserAddr(np)) continue;
                const std::string cn = ReadCString(cli, np, 48);
                if (want_cls_name(cn)) add_cls(cn, cls_list[i]);
            }
        }
    }

    // 6. Walk cls->methods[0..mcnt-1] using calibrated cls_methods_off AND mi_cls_off!
    std::fprintf(f, "\nDirect MethodInfo Scan (%zu classes, methods_off=+0x%X, mi_cls_off=+0x%X, mi_params_off=+0x%X):\n",
                 resolved_classes.size(), cls_methods_off, mi_cls_off, mi_params_off);
    std::vector<uint64_t> hunt_classes;
    uint64_t uibattle_inst = 0;
    uint64_t verify_upd_fn = 0;
    uint32_t verify_upd_tok = 0;

    for (const auto& rc : resolved_classes) {
        const uint64_t cls = rc.second;
        uint64_t sf = 0, marr = 0;
        uint16_t mcnt = 0;
        ReadDiagT<uint64_t>(cli, cls + tc.static_off, sf);
        ReadDiagT<uint64_t>(cli, cls + cls_methods_off, marr);
        ReadDiagT<uint16_t>(cli, cls + cls_mcnt_off, mcnt);
        sf   = byte_mem::Client::UntagUserPtr(sf);
        marr = byte_mem::Client::UntagUserPtr(marr);
        std::fprintf(f, "  CLASS '%s' cls=0x%llx sf=0x%llx marr=0x%llx mcnt=%u\n",
                     rc.first.c_str(), static_cast<unsigned long long>(cls),
                     static_cast<unsigned long long>(sf), static_cast<unsigned long long>(marr), mcnt);

        if (IsValidPtr(sf)) {
            uint64_t sfq[16] = {};
            if (ReadDiagMem(cli, sf, sfq, sizeof(sfq))) {
                for (int si = 0; si < 16; ++si) {
                    if (!IsValidPtr(sfq[si])) continue;
                    const std::string scn = ReadObjClassName(cli, sfq[si]);
                    if (scn == rc.first || scn.find("Battle") != std::string::npos ||
                        scn.find("Skill") != std::string::npos || scn.find("Attack") != std::string::npos) {
                        std::fprintf(f, "    sf+0x%02X -> 0x%llx ('%s')\n",
                                     si * 8, static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(sfq[si])), scn.c_str());
                        if (rc.first == "UIBattleMgr" && scn == "UIBattleMgr") uibattle_inst = byte_mem::Client::UntagUserPtr(sfq[si]);
                    }
                }
            }
        }
        if (rc.first == "OperType_Battle_CastSkill") {
            uint64_t ocq[24] = {};
            if (ReadDiagMem(cli, cls, ocq, sizeof(ocq))) {
                for (uint32_t fi = 13U; fi < 20U; ++fi) {
                    if (!IsValidPtr(ocq[fi])) continue;
                    uint64_t f0[4] = {};
                    if (!ReadDiagMem(cli, ocq[fi], f0, sizeof(f0)) || byte_mem::Client::UntagUserPtr(f0[2]) != cls) continue;
                    const uint64_t farr = byte_mem::Client::UntagUserPtr(ocq[fi]);
                    std::fprintf(f, "    OperType_Battle_CastSkill fields@+0x%X = 0x%llx:\n", fi * 8U, static_cast<unsigned long long>(farr));
                    for (uint32_t fk = 0; fk < 48U; ++fk) {
                        uint64_t fe[4] = {};
                        if (!ReadDiagMem(cli, farr + static_cast<uint64_t>(fk) * 32ULL, fe, sizeof(fe))) break;
                        if (byte_mem::Client::UntagUserPtr(fe[2]) != cls) break;
                        const std::string fnm = IsValidUserAddr(fe[0]) ? ReadCString(cli, fe[0], 40) : "";
                        const int32_t foff = static_cast<int32_t>(fe[3] & 0xFFFFFFFFULL);
                        uint8_t ftb[16] = {}; const char* ftn = "?";
                        if (IsValidPtr(fe[1]) && ReadDiagMem(cli, fe[1], ftb, 16)) ftn = Il2CppTypeEnumName(ftb[10]);
                        std::fprintf(f, "      +0x%02X %-6s '%s'\n", foff, ftn, fnm.c_str());
                    }
                    break;
                }
            }
        }
        if (!IsValidPtr(marr)) continue;

        if (rc.first == "BattleReceiveMessage" && IsValidPtr(sf)) {
            uint64_t opt_obj = 0;
            if (ReadDiagT<uint64_t>(cli, sf + 0x78ULL, opt_obj) && IsValidPtr(opt_obj)) {
                opt_obj = byte_mem::Client::UntagUserPtr(opt_obj);
                uint64_t opt_cls = 0;
                if (ReadDiagT<uint64_t>(cli, opt_obj, opt_cls) && IsValidPtr(opt_cls)) {
                    opt_cls = byte_mem::Client::UntagUserPtr(opt_cls);
                    std::fprintf(f, "    CastSkill_Opt @0x%llx cls=0x%llx Field Layout:\n",
                                 static_cast<unsigned long long>(opt_obj), static_cast<unsigned long long>(opt_cls));
                    // Auto-locate FieldInfo* array on opt_cls (+0x68..+0x90) by matching FieldInfo->parent == opt_cls!
                    uint64_t ocq[24] = {};
                    if (ReadDiagMem(cli, opt_cls, ocq, sizeof(ocq))) {
                        for (uint32_t fi = 13U; fi < 20U; ++fi) {
                            if (!IsValidPtr(ocq[fi])) continue;
                            uint64_t f0[4] = {};
                            if (!ReadDiagMem(cli, ocq[fi], f0, sizeof(f0))) continue;
                            if (byte_mem::Client::UntagUserPtr(f0[2]) != opt_cls) continue;
                            const uint64_t farr = byte_mem::Client::UntagUserPtr(ocq[fi]);
                            std::fprintf(f, "      fields@+0x%X = 0x%llx:\n", fi * 8U, static_cast<unsigned long long>(farr));
                            for (uint32_t fk = 0; fk < 40U; ++fk) {
                                uint64_t fe[4] = {};
                                if (!ReadDiagMem(cli, farr + static_cast<uint64_t>(fk) * 32ULL, fe, sizeof(fe))) break;
                                if (byte_mem::Client::UntagUserPtr(fe[2]) != opt_cls) break;
                                const std::string fnm = IsValidUserAddr(fe[0]) ? ReadCString(cli, fe[0], 40) : "";
                                const int32_t foff = static_cast<int32_t>(fe[3] & 0xFFFFFFFFULL);
                                uint8_t ftb[16] = {};
                                const char* ftn = "?";
                                if (IsValidPtr(fe[1]) && ReadDiagMem(cli, fe[1], ftb, 16)) ftn = Il2CppTypeEnumName(ftb[10]);
                                uint64_t fval = 0;
                                if (foff >= 0x10 && foff <= 0x80) ReadDiagT<uint64_t>(cli, opt_obj + static_cast<uint64_t>(foff), fval);
                                std::fprintf(f, "        +0x%02X %-6s %-22s (live=0x%llx / %u)\n",
                                             foff, ftn, fnm.c_str(),
                                             static_cast<unsigned long long>(fval & 0xFFFFFFFFULL),
                                             static_cast<unsigned int>(fval & 0xFFFFFFFFULL));
                            }
                            break;
                        }
                        // Also check parent class (+0x50 / +0x58) for inherited fields (e.g. iSkillId / iOperType!)
                        for (uint32_t pi : { 10U, 11U, 12U }) {
                            if (!IsValidPtr(ocq[pi])) continue;
                            uint64_t pnp = 0;
                            if (!ReadDiagT<uint64_t>(cli, byte_mem::Client::UntagUserPtr(ocq[pi]) + mlbb::Il2Cpp::kClassNameOff, pnp)) continue;
                            const std::string pcn = ReadCString(cli, pnp, 40);
                            if (pcn.empty() || pcn == "Object" || pcn == "ValueType") continue;
                            std::fprintf(f, "      Parent(+0x%X): '%s' cls=0x%llx\n",
                                         pi * 8U, pcn.c_str(), static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(ocq[pi])));
                            uint64_t pcq[24] = {};
                            if (ReadDiagMem(cli, ocq[pi], pcq, sizeof(pcq))) {
                                const uint64_t pcls = byte_mem::Client::UntagUserPtr(ocq[pi]);
                                for (uint32_t pfi = 13U; pfi < 20U; ++pfi) {
                                    if (!IsValidPtr(pcq[pfi])) continue;
                                    uint64_t pf0[4] = {};
                                    if (!ReadDiagMem(cli, pcq[pfi], pf0, sizeof(pf0)) || byte_mem::Client::UntagUserPtr(pf0[2]) != pcls) continue;
                                    const uint64_t pfarr = byte_mem::Client::UntagUserPtr(pcq[pfi]);
                                    for (uint32_t fk = 0; fk < 24U; ++fk) {
                                        uint64_t fe[4] = {};
                                        if (!ReadDiagMem(cli, pfarr + static_cast<uint64_t>(fk) * 32ULL, fe, sizeof(fe))) break;
                                        if (byte_mem::Client::UntagUserPtr(fe[2]) != pcls) break;
                                        const std::string fnm = IsValidUserAddr(fe[0]) ? ReadCString(cli, fe[0], 40) : "";
                                        const int32_t foff = static_cast<int32_t>(fe[3] & 0xFFFFFFFFULL);
                                        uint8_t ftb[16] = {}; const char* ftn = "?";
                                        if (IsValidPtr(fe[1]) && ReadDiagMem(cli, fe[1], ftb, 16)) ftn = Il2CppTypeEnumName(ftb[10]);
                                        std::fprintf(f, "        [base]+0x%02X %-6s '%s'\n", foff, ftn, fnm.c_str());
                                    }
                                    break;
                                }
                            }
                            break;
                        }
                    }
                }
            }
        }

        const uint32_t walk_n = (mcnt > 0U && mcnt <= 1024U) ? mcnt : 256U;
        std::vector<uint64_t> mptrs(walk_n, 0ULL);
        if (!ReadDiagMem(cli, marr, mptrs.data(), walk_n * 8U)) {
            std::fprintf(f, "    <marr read failed @0x%llx bytes=%u>\n", static_cast<unsigned long long>(marr), walk_n * 8U);
            continue;
        }

        int matched_in_cls = 0;
        int non_null_mis   = 0;
        int named_mis      = 0;
        for (uint32_t idx = 0; idx < walk_n; ++idx) {
            if (!IsValidPtr(mptrs[idx])) continue; // MLBB lazy-initializes MethodInfo* slots! NEVER break on null!
            non_null_mis++;
            const uint64_t mi = byte_mem::Client::UntagUserPtr(mptrs[idx]);
            uint8_t mb[0x60] = {};
            if (!ReadDiagMem(cli, mi, mb, sizeof(mb))) continue;
            uint64_t mi_cls = 0;
            std::memcpy(&mi_cls, mb + mi_cls_off, 8);
            if (byte_mem::Client::UntagUserPtr(mi_cls) != cls) continue;

            uint32_t mi_nidx = 0;
            std::memcpy(&mi_nidx, mb + 0x4C, 4);
            const std::string mname = resolve_mi_name(mi_nidx, static_cast<int8_t>(mb[0x4B]));
            if (mname.empty()) continue;
            named_mis++;

            const bool is_upd = (mname == "Update" || mname == "LateUpdate") &&
                                (rc.first == "BattleManager" || rc.first == "BattleBridge" || rc.first == "ShowBattleCamera");
            const bool is_send = (mname.find("NewSendSkill") != std::string::npos ||
                                  mname.find("SendSkill") != std::string::npos ||
                                  mname.find("SendBattleOper") != std::string::npos ||
                                  mname.find("SendUseSkill") != std::string::npos ||
                                  mname.find("SendCastSkill") != std::string::npos ||
                                  mname.find("TryUseSkill") != std::string::npos ||
                                  mname.find("CastSkill") != std::string::npos ||
                                  mname.find("UseSkill") != std::string::npos ||
                                  mname.find("OnReleaseSkill") != std::string::npos ||
                                  mname.find("DoSkill") != std::string::npos);
            if (!is_upd && !is_send) continue;
            if (matched_in_cls >= 14) continue;
            matched_in_cls++;
            if (is_send && std::find(hunt_classes.begin(), hunt_classes.end(), cls) == hunt_classes.end()) {
                hunt_classes.push_back(cls);
            }

            uint64_t fn = 0, inv = 0, params_ptr = 0;
            std::memcpy(&fn, mb + 0x00, 8);
            std::memcpy(&inv, mb + 0x08, 8);
            std::memcpy(&params_ptr, mb + mi_params_off, 8);
            const uint8_t pcnt = mb[0x4A];
            uint16_t mflags = 0;
            std::memcpy(&mflags, mb + 0x44, 2);
            fn         = byte_mem::Client::UntagUserPtr(fn);
            inv        = byte_mem::Client::UntagUserPtr(inv);
            params_ptr = byte_mem::Client::UntagUserPtr(params_ptr);
            char rva_b[48] = {};
            fmt_fn_rva(fn, rva_b, sizeof(rva_b));
            uint32_t mi_tok = 0;
            std::memcpy(&mi_tok, mb + 0x40, 4);
            if (rc.first == "BattleManager" && mname == "Update") { verify_upd_fn = fn; verify_upd_tok = mi_tok; }
            std::fprintf(f, "    >>> LIVE FN %s::%s (idx=%u tok=0x%08X nidx=0x%08X flg=0x%04X(%s) pcnt=%u): mi=0x%llx Fn=0x%llx (%s)\n",
                         rc.first.c_str(), mname.c_str(), idx, mi_tok, mi_nidx, mflags,
                         (mflags & 0x0010U) ? "STATIC" : "INST", pcnt,
                         static_cast<unsigned long long>(mi), static_cast<unsigned long long>(fn), rva_b);

            if (IsValidPtr(params_ptr) && pcnt > 0 && pcnt <= 12) {
                std::fprintf(f, "      LiveParams(@0x%llx):", static_cast<unsigned long long>(params_ptr));
                for (uint8_t pk = 0; pk < pcnt; ++pk) {
                    // Check whether params_ptr is Il2CppType** (8B stride) or ParameterInfo[] (16B stride)
                    uint64_t tp = 0;
                    ReadDiagT<uint64_t>(cli, params_ptr + static_cast<uint64_t>(pk) * 8ULL, tp);
                    uint8_t tb[16] = {};
                    bool ok_t = IsValidPtr(tp) && ReadDiagMem(cli, tp, tb, 16) && tb[10] >= 0x01 && tb[10] <= 0x1E;
                    if (!ok_t) {
                        uint64_t pe[2] = {};
                        if (ReadDiagMem(cli, params_ptr + static_cast<uint64_t>(pk) * 16ULL, pe, 16) && IsValidPtr(pe[1])) {
                            tp = pe[1];
                            ok_t = ReadDiagMem(cli, tp, tb, 16) && tb[10] >= 0x01 && tb[10] <= 0x1E;
                        }
                    }
                    if (ok_t) {
                        uint64_t tdata = 0; std::memcpy(&tdata, tb + 0, 8);
                        const uint8_t tenum = tb[10];
                        std::string extra;
                        if ((tenum == 0x11 || tenum == 0x12) && tdefs_off > 0U) {
                            const uint32_t td_i = static_cast<uint32_t>(tdata & 0x00FFFFFFULL);
                            if (td_i < (tdefs_sz / tdef_stride)) {
                                uint32_t tnidx = 0;
                                if (ReadDiagT<uint32_t>(cli, meta_s + tdefs_off + static_cast<uint64_t>(td_i) * tdef_stride, tnidx)) {
                                    extra = "'" + resolve_mi_name(tnidx, 0) + "'";
                                }
                            }
                        }
                        std::fprintf(f, " [%u]%s(0x%02X%s%s)", pk, Il2CppTypeEnumName(tenum), tenum,
                                     extra.empty() ? "" : ":", extra.c_str());
                    }
                }
                std::fprintf(f, "\n");
            }
            if (is_upd || mname.find("NewSendSkill") != std::string::npos ||
                mname.find("SendSkill") != std::string::npos || mname.find("SendBattleOper") != std::string::npos) {
                DumpArm64Words(cli, "      FN_ARM64", fn, 32, f);
            }
        }
        if (matched_in_cls == 0) {
            std::fprintf(f, "    (walked %u slots: nonNull=%d named=%d matched=0)\n", walk_n, non_null_mis, named_mis);
        }
    }

    // 7. Live Ctrl (`this`) Pointer Hunt across BM, LBM, LocalPlayer, ShowSkillComp, SelfLogic, UIBattleMgr
    if (!hunt_classes.empty()) {
        std::fprintf(f, "\nLive Ctrl (`this`) Hunt for SendSkill Owner(s):\n");
        auto hunt_root = [&](const char* rlbl, uint64_t robj, uint32_t max_off) {
            if (!IsValidPtr(robj)) return;
            robj = byte_mem::Client::UntagUserPtr(robj);
            uint64_t rk = 0;
            if (ReadDiagT<uint64_t>(cli, robj, rk)) {
                rk = byte_mem::Client::UntagUserPtr(rk);
                if (std::find(hunt_classes.begin(), hunt_classes.end(), rk) != hunt_classes.end()) {
                    std::fprintf(f, "  CTRL DIRECT: %s = 0x%llx ('%s')\n", rlbl, static_cast<unsigned long long>(robj), ReadObjClassName(cli, robj).c_str());
                }
            }
            const uint32_t nq = std::min<uint32_t>(max_off / 8U, 320U);
            std::vector<uint64_t> q(nq, 0ULL);
            if (!ReadDiagMem(cli, robj, q.data(), nq * 8U)) return;
            for (uint32_t i = 2U; i < nq; ++i) {
                if (!IsValidPtr(q[i])) continue;
                const uint64_t p = byte_mem::Client::UntagUserPtr(q[i]);
                uint64_t k = 0;
                if (!ReadDiagT<uint64_t>(cli, p, k) || !IsValidPtr(k)) continue;
                k = byte_mem::Client::UntagUserPtr(k);
                if (std::find(hunt_classes.begin(), hunt_classes.end(), k) != hunt_classes.end()) {
                    std::fprintf(f, "  CTRL FIELD : %s+0x%03X -> 0x%llx ('%s')\n",
                                 rlbl, i * 8U, static_cast<unsigned long long>(p), ReadObjClassName(cli, p).c_str());
                }
            }
        };
        uint64_t show_skill_comp = 0;
        if (IsValidPtr(ws.self_show_ptr)) {
            ReadDiagT<uint64_t>(cli, byte_mem::Client::UntagUserPtr(ws.self_show_ptr) + mlbb::ShowEntity::kSkillComp, show_skill_comp);
        }
        hunt_root("BM",            ws.bm_inst,        0x480U);
        hunt_root("LBM",           ws.lbm_inst,       0x480U);
        hunt_root("LocalPlayer",   ws.self_show_ptr,  0xA00U);
        hunt_root("ShowSkillComp", show_skill_comp,   0x300U);
        hunt_root("SelfLogic",     ws.bot_self_logic, 0x600U);
        hunt_root("UIBattleMgr",   uibattle_inst,     0x400U);
    }

    // 8. Exact Il2CppCodeGenModule::methodPointers[] Resolver (4-byte ARM64 alignment safe!)
    std::fprintf(f, "\n=== Step 8: CodeGenModule methodPointers[] Exact AOT Resolution ===\n");
    if (IsValidAddr4(anchor_fn0) && IsValidAddr4(anchor_fn1) && (anchor_tok0 & 0x00FFFFFFU) > 0U && !md_hit_recs.empty()) {
        const uint32_t a0_rid  = anchor_tok0 & 0x00FFFFFFU;
        const uint32_t a0_gidx = (meta_s != 0ULL && methods_off > 0U && anchor_md0 >= meta_s + methods_off)
            ? static_cast<uint32_t>((anchor_md0 - (meta_s + methods_off)) / 32ULL) : 0U;
        const uint32_t rva0_u32 = (csharp_m.base != 0ULL && anchor_fn0 > csharp_m.base) ? static_cast<uint32_t>(anchor_fn0 - csharp_m.base) : 0U;
        const uint32_t rva1_u32 = (csharp_m.base != 0ULL && anchor_fn1 > csharp_m.base) ? static_cast<uint32_t>(anchor_fn1 - csharp_m.base) : 0U;
        std::fprintf(f, "Anchor: tok0=0x%08X(rid=%u,gidx=%u) fn0=0x%llx(rva=0x%X) | tok1=0x%08X fn1=0x%llx(rva=0x%X) | dataSegs=%zu\n",
                     anchor_tok0, a0_rid, a0_gidx, static_cast<unsigned long long>(anchor_fn0), rva0_u32,
                     anchor_tok1, static_cast<unsigned long long>(anchor_fn1), rva1_u32, data_segs.size());

        uint64_t mp_hit_addr = 0ULL;
        const char* mp_hit_tag = "";
        bool mp_is_u32_rva = false;
        std::vector<uint64_t> scan_buf(8192U, 0ULL); // 64KB chunks
        for (const auto& ds : data_segs) {
            if (mp_hit_addr != 0ULL) break;
            uint64_t prev_q = 0ULL;
            uint32_t prev_d = 0U;
            for (uint64_t cur = ds.s; cur < ds.e && mp_hit_addr == 0ULL; cur += 65536ULL) {
                const uint32_t nb = static_cast<uint32_t>(std::min<uint64_t>(65536ULL, ds.e - cur));
                if (nb < 16U) break;
                bool ok = false;
                if (ws.pid > 0) {
                    struct iovec liv{ scan_buf.data(), nb };
                    struct iovec riv{ reinterpret_cast<void*>(static_cast<uintptr_t>(cur)), nb };
                    ok = (::syscall(__NR_process_vm_readv, ws.pid, &liv, 1UL, &riv, 1UL, 0UL) == static_cast<ssize_t>(nb));
                }
                if (!ok) ok = ReadDiagMem(cli, cur, scan_buf.data(), nb);
                if (!ok) { prev_q = 0ULL; prev_d = 0U; continue; }

                const uint32_t nq = nb / 8U;
                if (prev_q == anchor_fn0 && byte_mem::Client::UntagUserPtr(scan_buf[0]) == anchor_fn1) {
                    mp_hit_addr = cur - 8ULL; mp_hit_tag = ds.tag; mp_is_u32_rva = false; break;
                }
                for (uint32_t k = 0U; k + 1U < nq; ++k) {
                    if (byte_mem::Client::UntagUserPtr(scan_buf[k]) == anchor_fn0 &&
                        byte_mem::Client::UntagUserPtr(scan_buf[k + 1U]) == anchor_fn1) {
                        mp_hit_addr = cur + static_cast<uint64_t>(k) * 8ULL;
                        mp_hit_tag  = ds.tag;
                        mp_is_u32_rva = false;
                        break;
                    }
                }
                if (mp_hit_addr != 0ULL) break;
                prev_q = byte_mem::Client::UntagUserPtr(scan_buf[nq - 1U]);

                if (rva0_u32 != 0U && rva1_u32 != 0U) {
                    const uint32_t* d32 = reinterpret_cast<const uint32_t*>(scan_buf.data());
                    const uint32_t nd = nb / 4U;
                    if (prev_d == rva0_u32 && d32[0] == rva1_u32) {
                        mp_hit_addr = cur - 4ULL; mp_hit_tag = ds.tag; mp_is_u32_rva = true; break;
                    }
                    for (uint32_t k = 0U; k + 1U < nd; ++k) {
                        if (d32[k] == rva0_u32 && d32[k + 1U] == rva1_u32) {
                            mp_hit_addr = cur + static_cast<uint64_t>(k) * 4ULL;
                            mp_hit_tag  = ds.tag;
                            mp_is_u32_rva = true;
                            break;
                        }
                    }
                    prev_d = d32[nd - 1U];
                }
            }
        }

        if (mp_hit_addr != 0ULL) {
            const uint64_t elem_sz      = mp_is_u32_rva ? 4ULL : 8ULL;
            const uint64_t mp_base_rid  = mp_hit_addr - static_cast<uint64_t>(a0_rid - 1U) * elem_sz;
            const uint64_t mp_base_gidx = (a0_gidx > 0U) ? (mp_hit_addr - static_cast<uint64_t>(a0_gidx) * elem_sz) : 0ULL;
            auto read_mp_fn = [&](uint64_t base_a, uint64_t idx_v) -> uint64_t {
                if (base_a == 0ULL) return 0ULL;
                if (mp_is_u32_rva) {
                    uint32_t rv = 0U;
                    if (!ReadDiagT<uint32_t>(cli, base_a + idx_v * 4ULL, rv) || rv == 0U) return 0ULL;
                    return csharp_m.base + rv;
                }
                uint64_t p = 0ULL;
                ReadDiagT<uint64_t>(cli, base_a + idx_v * 8ULL, p);
                return byte_mem::Client::UntagUserPtr(p);
            };

            bool rid_verified = false;
            if (IsValidAddr4(verify_upd_fn) && (verify_upd_tok & 0x00FFFFFFU) > 0U) {
                const uint64_t chk = read_mp_fn(mp_base_rid, static_cast<uint64_t>((verify_upd_tok & 0x00FFFFFFU) - 1U));
                rid_verified = (chk == verify_upd_fn);
                std::fprintf(f, "CrossCheck BM::Update (tok=0x%08X): expected=0x%llx got_rid=0x%llx -> %s\n",
                             verify_upd_tok, static_cast<unsigned long long>(verify_upd_fn),
                             static_cast<unsigned long long>(chk), rid_verified ? "EXACT MATCH!" : "MISMATCH");
            }
            std::fprintf(f, "FOUND methodPointers hit @0x%llx (%s, fmt=%s)! base_rid=0x%llx base_gidx=0x%llx\n",
                         static_cast<unsigned long long>(mp_hit_addr), mp_hit_tag,
                         mp_is_u32_rva ? "u32_rva" : "u64_ptr",
                         static_cast<unsigned long long>(mp_base_rid),
                         static_cast<unsigned long long>(mp_base_gidx));

            for (size_t i = 0; i < md_hit_recs.size(); ++i) {
                const auto& h = md_hit_recs[i];
                const uint32_t rid = h.token & 0x00FFFFFFU;
                const uint64_t fn_rid  = (rid > 0U) ? read_mp_fn(mp_base_rid, static_cast<uint64_t>(rid - 1U)) : 0ULL;
                const uint64_t fn_gidx = (mp_base_gidx != 0ULL) ? read_mp_fn(mp_base_gidx, static_cast<uint64_t>(h.gidx)) : 0ULL;
                const bool ok_rid  = AddrInExecSegs(fn_rid, exec_segs);
                const bool ok_gidx = AddrInExecSegs(fn_gidx, exec_segs);
                char rva_r[48] = {}, rva_g[48] = {};
                fmt_fn_rva(fn_rid, rva_r, sizeof(rva_r));
                fmt_fn_rva(fn_gidx, rva_g, sizeof(rva_g));
                std::fprintf(f, "  AOT_HIT #%zu: %s::%s (%s pcnt=%u tok=0x%08X gidx=%u)\n",
                             i, h.owner.c_str(), h.name.c_str(), h.is_static ? "STATIC" : "INST",
                             h.pcnt, h.token, h.gidx);
                std::fprintf(f, "    by_rid : 0x%llx (%s, exec=%d) | by_gidx: 0x%llx (%s, exec=%d)\n",
                             static_cast<unsigned long long>(fn_rid), rva_r, ok_rid ? 1 : 0,
                             static_cast<unsigned long long>(fn_gidx), rva_g, ok_gidx ? 1 : 0);
                if (ok_rid) {
                    DumpArm64Words(cli, "    RID_ARM64", fn_rid, 80, f);
                } else if (ok_gidx) {
                    DumpArm64Words(cli, "    GIDX_ARM64", fn_gidx, 80, f);
                }
            }
        } else {
            std::fprintf(f, "methodPointers pair NOT found in %zu data segments:\n", data_segs.size());
            for (const auto& ds : data_segs) {
                std::fprintf(f, "  seg %s %s 0x%llx-0x%llx (%.1fMB)\n", ds.tag, ds.perms,
                             static_cast<unsigned long long>(ds.s), static_cast<unsigned long long>(ds.e),
                             static_cast<double>(ds.e - ds.s) / (1024.0 * 1024.0));
            }
        }
    } else {
        std::fprintf(f, "Step 8 skipped: fn0=0x%llx fn1=0x%llx tok0=0x%08X hits=%zu\n",
                     static_cast<unsigned long long>(anchor_fn0), static_cast<unsigned long long>(anchor_fn1),
                     anchor_tok0, md_hit_recs.size());
    }
}

// Practice-Mode Diagnostic Dumper (Manual Trigger Only)
// =========================================================================
static void DumpMlbbDiagnostics(const byte_mem::Client& cli, const WorldSnapshot& ws,
                                const MlbbTypeCache& tc, const ModuleMaps& logic_m,
                                const ModuleMaps& csharp_m, const ModuleMaps& unity_m) {
    const std::string p_dbg = PathDebugDump();
    FILE* f = std::fopen(p_dbg.c_str(), "wb");
    if (!f) { SetToast("Diag write failed"); return; }

    std::fprintf(f, "=== MLBB External Kernel Diag (Stage 4.9j) ===\n");
    std::fprintf(f, "PID=%d liblogic=0x%llx(rw=%zu) libcsharp=0x%llx(rw=%zu) libunity=0x%llx\n",
                 ws.pid,
                 static_cast<unsigned long long>(logic_m.base), logic_m.rw_ranges.size(),
                 static_cast<unsigned long long>(csharp_m.base), csharp_m.rw_ranges.size(),
                 static_cast<unsigned long long>(unity_m.base));
    std::fprintf(f, "SplitMeta: base=0x%llx asms=%d slots=[0x%llx,0x%llx,0x%llx,0x%llx]\n",
                 static_cast<unsigned long long>(tc.split_base_ptr), tc.asm_count,
                 static_cast<unsigned long long>(tc.slot_tables[0]), static_cast<unsigned long long>(tc.slot_tables[1]),
                 static_cast<unsigned long long>(tc.slot_tables[2]), static_cast<unsigned long long>(tc.slot_tables[3]));
    std::fprintf(f, "TypeCache: BM_cls=0x%llx LBM_cls=0x%llx SBC_cls=0x%llx UBM_cls=0x%llx SD_cls=0x%llx static_off=+0x%llX(ok=%d) checked=%zu\n",
                 static_cast<unsigned long long>(tc.cls_bm),
                 static_cast<unsigned long long>(tc.cls_lbm),
                 static_cast<unsigned long long>(tc.cls_sbc),
                 static_cast<unsigned long long>(tc.cls_ubm),
                 static_cast<unsigned long long>(tc.cls_sysdata),
                 static_cast<unsigned long long>(tc.static_off),
                 tc.static_verified ? 1 : 0, tc.ptrs_checked);
    std::fprintf(f, "Instances: BM=0x%llx LBM=0x%llx SBC=0x%llx | InBattle=%d LocalCamp=%d Lv=%d Spell=%d RetriDmg=%d (HuntCache=%d TimeDmg=%d)\n",
                 static_cast<unsigned long long>(ws.bm_inst),
                 static_cast<unsigned long long>(ws.lbm_inst),
                 static_cast<unsigned long long>(ws.sbc_inst),
                 ws.in_battle ? 1 : 0, ws.local_camp, ws.self_level, ws.self_spell_id,
                 ws.computed_retri_dmg, ws.hunt_cache_dmg, ws.time_formula_dmg);
    std::fprintf(f, "SelfPos=(%.2f,%.2f,%.2f) Radar=(%.3f,%.3f) | Cam: valid=%d native=0x%llx mat_off=+0x%llX rm=%d (%s) | Uinput=%s\n",
                 ws.self_pos.x, ws.self_pos.y, ws.self_pos.z,
                 ws.self_radar_u, ws.self_radar_v,
                 ws.cam.valid ? 1 : 0,
                 static_cast<unsigned long long>(ws.cam.native_cam),
                 static_cast<unsigned long long>(ws.cam.mat_off),
                 ws.cam.row_major ? 1 : 0, ws.cam_diag.c_str(), ws.uinput_diag.c_str());

    std::fprintf(f, "Panel: rawX=[%d..%d] rawY=[%d..%d] rot=%d ov=%d maxSlot=%d sw=%d sh=%d\n",
                 g_eng.panel.min_x.load(std::memory_order_relaxed), g_eng.panel.max_x.load(std::memory_order_relaxed),
                 g_eng.panel.min_y.load(std::memory_order_relaxed), g_eng.panel.max_y.load(std::memory_order_relaxed),
                 g_eng.display_rot.load(std::memory_order_relaxed), g_eng.touch_rot_override.load(std::memory_order_relaxed),
                 g_eng.tapper_max_slot.load(std::memory_order_relaxed),
                 g_eng.screen_w.load(std::memory_order_relaxed), g_eng.screen_h.load(std::memory_order_relaxed));
    {
        OverlayConfig c_snap;
        { std::lock_guard<std::mutex> clk(g_eng.cfg_mtx); c_snap = g_eng.cfg; }
        std::string g_copy;
        { std::lock_guard<std::mutex> clk(g_eng.cast_log_mtx); g_copy = g_eng.last_sword_gate_diag; }
        std::fprintf(f, "LingSword: selfHero='%s'(id=%d) isLing=%d S2_CD=%.2fs ULT_CD=%.2fs src='%s' gate='%s' swords=%zu dashes=%d busy=%d\n",
                     ws.self_hero_name.c_str(), ws.self_hero_id, ws.is_ling_hero ? 1 : 0,
                     ws.ling_s2_cd, ws.ling_ult_cd, ws.ling_source_txt.c_str(), ws.ling_gate_txt.c_str(),
                     ws.ling_swords.size(), ws.ling_dash_count,
                     g_eng.ling_cast_busy.load(std::memory_order_relaxed) ? 1 : 0);
        std::fprintf(f, "LingCfg  : en=%d auto=%d esp=%d onlyLing=%d geo=%d calS2=%d calRt=%d menu=%d rng=%.1fm dly=%dms btn=(%.3f,%.3f)\n",
                     c_snap.ling_enabled ? 1 : 0, c_snap.ling_auto_dash ? 1 : 0, c_snap.ling_show_esp ? 1 : 0,
                     c_snap.ling_only_ling ? 1 : 0, c_snap.ling_geo_fallback ? 1 : 0,
                     c_snap.ling_calib_drag ? 1 : 0, c_snap.retri_calib_drag ? 1 : 0, c_snap.menu_open ? 1 : 0,
                     c_snap.ling_max_range, c_snap.ling_dash_delay_ms, c_snap.ling_s2_x_norm, c_snap.ling_s2_y_norm);
        if (!g_copy.empty()) {
            std::fprintf(f, "LastSwordGate: %s\n", g_copy.c_str());
        }
    }
    for (const auto& sw : ws.ling_swords) {
        std::fprintf(f, "  Sword #%d ptr=0x%llx %s dist=%.2fm inRng=%d Pos=(%.2f,%.2f,%.2f)\n",
                     sw.order, static_cast<unsigned long long>(sw.ent_ptr),
                     sw.from_mem ? "MEM" : "GEO", sw.dist_m, sw.in_range ? 1 : 0,
                     sw.world_pos.x, sw.world_pos.y, sw.world_pos.z);
    }
    {
        LingDashLogEntry ccopy[8]{};
        int ccnt = 0, chead = 0;
        {
            std::lock_guard<std::mutex> clk(g_eng.cast_log_mtx);
            ccnt  = g_eng.cast_log_count;
            chead = g_eng.cast_log_head;
            for (int i = 0; i < 8; ++i) ccopy[i] = g_eng.cast_log[i];
        }
        std::fprintf(f, "\n--- Ling Dash Log (last %d / total=%d) ---\n",
                     ccnt, g_eng.ling_dash_total.load(std::memory_order_relaxed));
        for (int i = 0; i < ccnt; ++i) {
            const int idx = (chead - ccnt + i + 8) % 8;
            const auto& c = ccopy[idx];
            std::fprintf(f, "  #%d [%s] d=%.2fm | self=(%.1f,%.1f) sw=(%.1f,%.1f) | joy=(%+.3f,%+.3f) btn=(%.3f,%.3f) r=%.0f | rot=%d raw=(%d,%d)->(%d,%d) sl=%d um=0x%x hw=%d ok=%d\n",
                         c.seq, c.src, c.dist_m,
                         c.self_pos.x, c.self_pos.z, c.sword_pos.x, c.sword_pos.z,
                         c.joy_x, c.joy_y, c.btn_x, c.btn_y, c.drag_px,
                         c.tr.rot, c.tr.raw0_x, c.tr.raw0_y, c.tr.raw1_x, c.tr.raw1_y,
                         c.tr.used_slot, c.tr.user_mask, c.tr.hw_slot, c.ok ? 1 : 0);
        }
    }

    // Ling Sword Memory Discovery Probe: dump nearby non-wild/non-soldier/non-tower ShowMonsters + BM List<T> fields!
    if (IsValidPtr(ws.bm_inst)) {
        std::fprintf(f, "\n--- Ling Sword Memory Probe (Nearby Non-Wild/Non-Tower Entities <= 20m) ---\n");
        uint64_t mlist_p = 0;
        if (cli.Read<uint64_t>(ws.bm_inst + mlbb::BattleManager::kShowMonsters, mlist_p)) {
            std::vector<uint64_t> mps;
            ReadMonoPointerList(cli, mlist_p, mps, 160);
            int dumped = 0;
            for (uint64_t m : mps) {
                bool sol = false, bld = false, twr = false, mtwr = false, cat = false, wild = false, dead = false, noatk = false;
                bool is_sum = false, is_psum = false;
                int32_t camp = 0, eid = 0;
                uint64_t own = 0;
                cli.Read<bool>(m + mlbb::ShowEntity::kIsSoldier,     sol);
                cli.Read<bool>(m + mlbb::ShowEntity::kIsBuilding,    bld);
                cli.Read<bool>(m + mlbb::ShowEntity::kIsTower,       twr);
                cli.Read<bool>(m + mlbb::ShowEntity::kIsMainTower,   mtwr);
                cli.Read<bool>(m + mlbb::ShowEntity::kIsCatapult,    cat);
                cli.Read<bool>(m + mlbb::ShowEntity::kIsWildMonster, wild);
                if (sol || bld || twr || mtwr || cat || wild) continue;
                byte_mem::Vec3 mp{};
                if (!ReadSmoothEntityPos(cli, m, mp)) continue;
                const float d = ws.has_self ? DistXZ(ws.self_pos, mp) : 99.0f;
                if (d > 20.0f) continue;
                cli.Read<bool>(m + mlbb::ShowEntity::kDeath, dead);
                cli.Read<bool>(m + mlbb::ShowEntity::kDontBeAtk, noatk);
                cli.Read<bool>(m + mlbb::ShowEntity::kIsSummons, is_sum);
                cli.Read<bool>(m + mlbb::ShowEntity::kIsPlayerSummons, is_psum);
                cli.Read<int32_t>(m + mlbb::ShowEntity::kEntityCampType, camp);
                cli.Read<int32_t>(m + mlbb::ShowEntity::kID, eid);
                cli.Read<uint64_t>(m + mlbb::ShowEntity::kOwner, own);
                const std::string cn = ReadObjClassName(cli, m);
                std::fprintf(f, "  0x%llx Class='%s' id=%d camp=%d sum=%d psum=%d ownMe=%d dead=%d noAtk=%d d=%.2fm Pos=(%.2f,%.2f,%.2f)\n",
                             static_cast<unsigned long long>(m), cn.c_str(), eid, camp,
                             is_sum ? 1 : 0, is_psum ? 1 : 0,
                             (byte_mem::Client::UntagUserPtr(own) == ws.self_show_ptr && ws.self_show_ptr != 0ULL) ? 1 : 0,
                             dead ? 1 : 0, noatk ? 1 : 0, d, mp.x, mp.y, mp.z);
                if (++dumped >= 24) break;
            }
        }
        std::fprintf(f, "\n--- BattleManager List/Dict Fields (+0x10..+0x200) ---\n");
        uint64_t bmf[62] = {};
        if (cli.ReadRaw(ws.bm_inst + 0x10ULL, bmf, sizeof(bmf))) {
            for (int i = 0; i < 62; ++i) {
                if (!IsValidPtr(bmf[i])) continue;
                const uint64_t uv = byte_mem::Client::UntagUserPtr(bmf[i]);
                const std::string cn = ReadObjClassName(cli, uv);
                if (cn.find("List") == std::string::npos && cn.find("Dictionary") == std::string::npos) continue;
                int32_t sz = 0;
                std::string el_cn;
                if (cn.find("List") != std::string::npos) {
                    cli.Read<int32_t>(uv + mlbb::MonoList::kSize, sz);
                    uint64_t items = 0, first = 0;
                    if (sz > 0 && cli.Read<uint64_t>(uv + mlbb::MonoList::kItems, items) && IsValidPtr(items) &&
                        cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(items) + mlbb::MonoList::kArrayFirstElement, first) && IsValidPtr(first)) {
                        el_cn = ReadObjClassName(cli, first);
                    }
                } else {
                    cli.Read<int32_t>(uv + 0x20ULL, sz);
                }
                std::fprintf(f, "  BM+0x%03X: 0x%llx Class='%s' sz=%d elem0='%s'\n",
                             0x10 + i * 8, static_cast<unsigned long long>(uv), cn.c_str(), sz, el_cn.c_str());
            }
        }
    }

    {
        std::string peak_copy;
        { std::lock_guard<std::mutex> clk(g_eng.cast_log_mtx); peak_copy = g_eng.peak_ult_diag; }
        if (!peak_copy.empty()) {
            std::fprintf(f, "\n--- Peak-Ult Auto Memory Diff & Sword Hunter (Captured @ Ult+1.58s vs Ult+0ms) ---\n%s", peak_copy.c_str());
        }
    }

    std::fprintf(f, "\n--- Live Enemies (%zu) ---\n", ws.enemies.size());
    for (const auto& e : ws.enemies) {
        std::fprintf(f, "  %-16s HP=%d/%d Dist=%.1fm Pos=(%.1f,%.1f,%.1f) UV=(%.3f,%.3f)\n",
                     e.name.c_str(), e.hp, e.hp_max, e.dist_m,
                     e.world_pos.x, e.world_pos.y, e.world_pos.z, e.radar_u, e.radar_v);
    }

    std::fprintf(f, "\n--- Live Jungle Monsters (%zu / total=%d) ---\n", ws.jungles.size(), ws.total_mobs_list);
    for (const auto& j : ws.jungles) {
        bool is_b = false, is_w = false, d_atk = false;
        uint64_t own = 0;
        if (IsValidPtr(j.mob_ptr)) {
            cli.Read<bool>(j.mob_ptr + mlbb::ShowEntity::kIsBoss, is_b);
            cli.Read<bool>(j.mob_ptr + mlbb::ShowEntity::kIsWildMonster, is_w);
            cli.Read<bool>(j.mob_ptr + mlbb::ShowEntity::kDontBeAtk, d_atk);
            cli.Read<uint64_t>(j.mob_ptr + mlbb::ShowEntity::kOwner, own);
        }
        std::fprintf(f, "  %-14s WT=%d boss=%d wild=%d noAtk=%d own=%d HP=%d/%d Dist=%.1fm Kill=%d Pos=(%.1f,%.1f,%.1f)\n",
                     j.name.c_str(), j.wild_type, is_b ? 1 : 0, is_w ? 1 : 0, d_atk ? 1 : 0, own ? 1 : 0,
                     j.hp, j.hp_max, j.dist_m, j.killable_now ? 1 : 0,
                     j.world_pos.x, j.world_pos.y, j.world_pos.z);
    }

    // Dump ShowBattleCamera pointer slots & LocalPlayer ShowCoolDownComp raw hex for Stage 2.0 tuning!
    if (IsValidPtr(ws.sbc_inst)) {
        std::fprintf(f, "\n--- ShowBattleCamera Pointer Fields (+0x10..+0x200) ---\n");
        uint64_t flds[62] = {};
        if (cli.ReadRaw(ws.sbc_inst + 0x10ULL, flds, sizeof(flds))) {
            for (int i = 0; i < 62; ++i) {
                if (!IsValidPtr(flds[i])) continue;
                const uint64_t o = byte_mem::Client::UntagUserPtr(flds[i]);
                uint64_t k = 0, np = 0;
                std::string cn = "?";
                if (cli.Read<uint64_t>(o, k) && IsValidPtr(k) &&
                    cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(k) + mlbb::Il2Cpp::kClassNameOff, np)) {
                    cn = ReadCString(cli, np, 32);
                }
                uint64_t cptr = 0;
                cli.Read<uint64_t>(o + mlbb::UnityObj::kCachedPtr, cptr);
                std::fprintf(f, "  +0x%03X: 0x%llx Class='%s' CachedPtr=0x%llx\n",
                             0x10 + i * 8, static_cast<unsigned long long>(o), cn.c_str(),
                             static_cast<unsigned long long>(cptr));
            }
        }
    }

    if (IsValidPtr(ws.bm_inst)) {
        uint64_t lp = 0;
        if (cli.Read<uint64_t>(ws.bm_inst + mlbb::BattleManager::kLocalPlayerShow, lp) && IsValidPtr(lp)) {
            uint64_t cd_comp = 0;
            if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lp) + mlbb::ShowEntity::kShowCoolDownComp, cd_comp) &&
                IsValidPtr(cd_comp)) {
                cd_comp = byte_mem::Client::UntagUserPtr(cd_comp);
                std::fprintf(f, "\n--- LocalPlayer ShowCoolDownComp @0x%llx (+0x10..+0x90) ---\n",
                             static_cast<unsigned long long>(cd_comp));
                uint64_t raw[16] = {};
                if (cli.ReadRaw(cd_comp + 0x10ULL, raw, sizeof(raw))) {
                    for (int i = 0; i < 16; i += 2) {
                        std::fprintf(f, "  +0x%02X: %016llx %016llx\n",
                                     0x10 + i * 8,
                                     static_cast<unsigned long long>(raw[i]),
                                     static_cast<unsigned long long>(raw[i + 1]));
                    }
                }
                uint64_t dic = 0, ents = 0;
                int32_t cnt = 0;
                if (cli.Read<uint64_t>(cd_comp + 0x18ULL, dic) && IsValidPtr(dic) &&
                    cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(dic) + 0x18ULL, ents) && IsValidPtr(ents) &&
                    cli.Read<int32_t>(byte_mem::Client::UntagUserPtr(dic) + 0x20ULL, cnt) && cnt > 0) {
                    const int dn = std::min<int>(cnt, 20);
                    struct DictEnt24 { int32_t hc; int32_t next; int32_t key; int32_t pad; uint64_t val; };
                    DictEnt24 dents[20];
                    if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(ents) + 0x20ULL, dents, static_cast<uint32_t>(dn * 24))) {
                        for (int di = 0; di < dn; ++di) {
                            if (dents[di].hc < 0 || !IsValidPtr(dents[di].val)) continue;
                            uint32_t cf[6] = {};
                            cli.ReadRaw(byte_mem::Client::UntagUserPtr(dents[di].val) + 0x10ULL, cf, sizeof(cf));
                            std::fprintf(f, "  CD[%2d] key=%-6d cf=(%u, %u, %u, %u, %u, %u)\n",
                                         di, dents[di].key, cf[0], cf[1], cf[2], cf[3], cf[4], cf[5]);
                        }
                    }
                }
            }
        }
    }

    std::fprintf(f, "\n--- Camera Recovery & BotTools Telemetry ---\n");
    std::fprintf(f, "CamRecovery: rescan_cnt=%u fallback_reject=%u | RT_Cam ok=%u fail=%u batchPos=%u | UICam=0x%llx vt=0x%llx uiNat=0x%llx\n",
                 g_eng.cam_rescan_count, g_eng.fallback_reject_count,
                 g_eng.rt_cam_ok.load(std::memory_order_relaxed),
                 g_eng.rt_cam_fail.load(std::memory_order_relaxed),
                 g_eng.rt_batch_pos_ok.load(std::memory_order_relaxed),
                 static_cast<unsigned long long>(g_ncam.cls_uicam),
                 static_cast<unsigned long long>(g_ncam.cam_vt),
                 static_cast<unsigned long long>(g_ncam.ui_nat));
    std::fprintf(f, "RoomInfo   : hasRoom=%d src='%s' verdict='%s' bots=%d humans=%d players=%zu\n", ws.room.has_room ? 1 : 0, ws.room.source_name.c_str(), ws.room.verdict.c_str(), ws.room.bot_count, ws.room.human_count, ws.room.players.size());
    std::fprintf(f, "BotTools   : isBot=%d warmRank=%d realCnt=%d bots=%d otherHumans=%d gold=%d atkApplied=%d god=%d diag='%s'\n",
                 ws.bot_is_bot_match ? 1 : 0, ws.bot_is_warm_rank ? 1 : 0,
                 ws.bot_real_players, ws.bot_count, ws.bot_other_humans,
                 ws.bot_current_gold, ws.bot_applied_atk, ws.bot_god_active ? 1 : 0,
                 ws.bot_attr_diag.c_str());

    if (IsValidPtr(ws.bm_inst)) {
        uint64_t lp_show = 0;
        if (cli.Read<uint64_t>(ws.bm_inst + mlbb::BattleManager::kLocalPlayerShow, lp_show) && IsValidPtr(lp_show)) {
            uint8_t ms_raw[4] = {};
            if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(lp_show) + mlbb::ShowEntity::kMoveSpeed, ms_raw, 4)) {
                int32_t msi = 0; float msf = 0.0f;
                std::memcpy(&msi, ms_raw, 4); std::memcpy(&msf, ms_raw, 4);
                std::fprintf(f, "ShowMoveSpeed(+0x238): i32=%d f32=%.3f ref=%d\n",
                             msi, std::isfinite(msf) ? msf : -1.0f, ReadRefMoveSpeed(cli, lp_show));
            }
        }
    }

    if (IsValidPtr(ws.bot_self_logic)) {
        const std::string sl_cls = ReadObjClassName(cli, ws.bot_self_logic);
        std::fprintf(f, "SelfLogic=0x%llx Class='%s' AttrComp=0x%llx\n",
                     static_cast<unsigned long long>(ws.bot_self_logic), sl_cls.c_str(),
                     static_cast<unsigned long long>(ws.bot_attr_comp));
        if (IsValidPtr(ws.cam.native_cam)) {
            const float dsw = static_cast<float>(std::max(1, g_eng.screen_w.load(std::memory_order_relaxed)));
            const float dsh = static_cast<float>(std::max(1, g_eng.screen_h.load(std::memory_order_relaxed)));
            std::fprintf(f, "\n--- NativeCam @0x%llx Matrix Probe (sw=%.0f sh=%.0f) ---\n",
                         static_cast<unsigned long long>(ws.cam.native_cam), dsw, dsh);
            const uint32_t moffs[] = { 0x5CU, 0x9CU, 0xB8U, 0xDCU, 0xF8U, 0x11CU };
            for (uint32_t mo : moffs) {
                Mat4 m{};
                if (!cli.Read(ws.cam.native_cam + mo, m)) continue;
                float sx0 = 0, sy0 = 0, w0 = 0;
                const bool ok0 = ProjectMat4(m, false, ws.self_pos, dsw, dsh, sx0, sy0, w0);
                float esx = 0, esy = 0, ew = 0;
                const bool oke = !ws.enemies.empty() && ProjectMat4(m, false, ws.enemies[0].world_pos, dsw, dsh, esx, esy, ew);
                std::fprintf(f, "  +0x%03X CM: self_ok=%d (%.0f,%.0f w=%.1f) en0_ok=%d (%.0f,%.0f w=%.1f) row3=(%.2f,%.2f,%.2f,%.2f)\n",
                             mo, ok0 ? 1 : 0, sx0, sy0, w0, oke ? 1 : 0, esx, esy, ew,
                             m.m[3], m.m[7], m.m[11], m.m[15]);
            }
            Mat4 mv{}, mp{};
            if (cli.Read(ws.cam.native_cam + 0x5CULL, mv) && cli.Read(ws.cam.native_cam + 0x9CULL, mp)) {
                const Mat4 pv = Mat4MulColMajor(mp, mv);
                float sx0 = 0, sy0 = 0, w0 = 0, esx = 0, esy = 0, ew = 0;
                const bool ok0 = ProjectMat4(pv, false, ws.self_pos, dsw, dsh, sx0, sy0, w0);
                const bool oke = !ws.enemies.empty() && ProjectMat4(pv, false, ws.enemies[0].world_pos, dsw, dsh, esx, esy, ew);
                std::fprintf(f, "  P*V    CM: self_ok=%d (%.0f,%.0f w=%.1f) en0_ok=%d (%.0f,%.0f w=%.1f) P00=%.3f P11=%.3f\n",
                             ok0 ? 1 : 0, sx0, sy0, w0, oke ? 1 : 0, esx, esy, ew, mp.m[0], mp.m[5]);
            }
            if (IsValidPtr(ws.self_show_ptr)) {
                byte_mem::Vec3 p29c{}, p2a8{}, p318{};
                cli.Read(ws.self_show_ptr + mlbb::ShowEntity::kCachePosition, p29c);
                cli.Read(ws.self_show_ptr + mlbb::ShowEntity::kUnityCachePosition, p2a8);
                cli.Read(ws.self_show_ptr + mlbb::ShowEntity::kEntityObjPos, p318);
                std::fprintf(f, "  SelfPosCmp: +0x29C=(%.2f,%.2f,%.2f) +0x2A8=(%.2f,%.2f,%.2f) +0x318=(%.2f,%.2f,%.2f)\n",
                             p29c.x, p29c.y, p29c.z, p2a8.x, p2a8.y, p2a8.z, p318.x, p318.y, p318.z);
            }
            if (!ws.enemies.empty() && IsValidPtr(ws.enemies[0].hero_ptr)) {
                byte_mem::Vec3 p29c{}, p2a8{}, p318{};
                cli.Read(ws.enemies[0].hero_ptr + mlbb::ShowEntity::kCachePosition, p29c);
                cli.Read(ws.enemies[0].hero_ptr + mlbb::ShowEntity::kUnityCachePosition, p2a8);
                cli.Read(ws.enemies[0].hero_ptr + mlbb::ShowEntity::kEntityObjPos, p318);
                std::fprintf(f, "  En0PosCmp : +0x29C=(%.2f,%.2f,%.2f) +0x2A8=(%.2f,%.2f,%.2f) +0x318=(%.2f,%.2f,%.2f)\n",
                             p29c.x, p29c.y, p29c.z, p2a8.x, p2a8.y, p2a8.z, p318.x, p318.y, p318.z);
            }
        }
        if (IsValidPtr(ws.bot_attr_comp)) {
            const std::string ac_cls = ReadObjClassName(cli, ws.bot_attr_comp);
            std::fprintf(f, "\n--- LogicAttrComp @0x%llx Class='%s' (+0x10..+0x240) ---\n",
                         static_cast<unsigned long long>(ws.bot_attr_comp), ac_cls.c_str());
            uint64_t raw[70] = {};
            if (cli.ReadRaw(ws.bot_attr_comp + 0x10ULL, raw, sizeof(raw))) {
                for (int i = 0; i < 70; ++i) {
                    const uint32_t off = 0x10U + static_cast<uint32_t>(i) * 8U;
                    const uint64_t v = raw[i];
                    if (IsValidPtr(v)) {
                        const uint64_t uv = byte_mem::Client::UntagUserPtr(v);
                        const std::string cn = ReadObjClassName(cli, uv);
                        uint32_t alen = 0;
                        cli.Read<uint32_t>(uv + 0x18ULL, alen);
                        int32_t dc = 0;
                        cli.Read<int32_t>(uv + 0x20ULL, dc);
                        std::fprintf(f, "  +0x%03X: ptr=0x%llx Class='%s' u32[+0x18]=%u i32[+0x20]=%d\n",
                                     off, static_cast<unsigned long long>(uv), cn.c_str(), alen, dc);
                        if (cn.find("Dictionary") != std::string::npos && dc > 0 && dc <= 256) {
                            uint64_t edata = 0; int32_t ecnt = 0;
                            std::vector<ProbedDictEntry> dents;
                            const uint32_t st = DetectIntDictStride(cli, uv, edata, ecnt, dents);
                            std::fprintf(f, "    Dict stride=%u live=%zu/%d edata=0x%llx\n",
                                         st, dents.size(), ecnt, static_cast<unsigned long long>(edata));
                            if (st == 0U) {
                                uint64_t eptr = 0;
                                if (cli.Read<uint64_t>(uv + 0x18ULL, eptr) && IsValidPtr(eptr)) {
                                    uint32_t el = 0; cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(eptr) + 0x18ULL, el);
                                    uint32_t rh[16] = {};
                                    cli.ReadRaw(byte_mem::Client::UntagUserPtr(eptr) + 0x20ULL, rh, sizeof(rh));
                                    std::fprintf(f, "    RawEnts(len=%u): %08x %08x %08x %08x | %08x %08x %08x %08x | %08x %08x %08x %08x\n",
                                                 el, rh[0], rh[1], rh[2], rh[3], rh[4], rh[5], rh[6], rh[7], rh[8], rh[9], rh[10], rh[11]);
                                }
                            } else {
                                const size_t dump_n = std::min<size_t>(dents.size(), 22U);
                                for (size_t di = 0; di < dump_n; ++di) {
                                    const auto& de = dents[di];
                                    int32_t iv12 = 0, iv16 = 0, iv20 = 0;
                                    uint64_t pv16 = 0;
                                    if (st >= 16U) std::memcpy(&iv12, de.raw + 12, 4);
                                    if (st >= 24U) {
                                        std::memcpy(&iv16, de.raw + 16, 4);
                                        std::memcpy(&iv20, de.raw + 20, 4);
                                        std::memcpy(&pv16, de.raw + 16, 8);
                                    }
                                    if (st >= 24U && IsValidPtr(pv16)) {
                                        const uint64_t upv = byte_mem::Client::UntagUserPtr(pv16);
                                        const std::string pcn = ReadObjClassName(cli, upv);
                                        int32_t sub[6] = {};
                                        cli.ReadRaw(upv + 0x10ULL, sub, sizeof(sub));
                                        std::fprintf(f, "      [%2zu] k=%-4d ptr=0x%llx('%s') sub=(%d,%d,%d,%d,%d,%d)\n",
                                                     di, de.key, static_cast<unsigned long long>(upv), pcn.c_str(),
                                                     sub[0], sub[1], sub[2], sub[3], sub[4], sub[5]);
                                    } else if (st == 44U) {
                                        int32_t flds[8] = {};
                                        std::memcpy(flds, de.raw + 12, sizeof(flds));
                                        std::fprintf(f, "      [%2zu] k=%-4d Attr44(kind=%d base=%d per=%d add=%d ap=%d ex=%d c1=%d c2=%d)\n",
                                                     di, de.key, flds[0], flds[1], flds[2], flds[3], flds[4], flds[5], flds[6], flds[7]);
                                    } else {
                                        std::fprintf(f, "      [%2zu] k=%-4d i32=(%d,%d,%d)\n", di, de.key, iv12, iv16, iv20);
                                    }
                                }
                            }
                        }
                    } else if (v != 0ULL) {
                        int32_t lo = static_cast<int32_t>(v & 0xFFFFFFFFULL);
                        int32_t hi = static_cast<int32_t>((v >> 32) & 0xFFFFFFFFULL);
                        std::fprintf(f, "  +0x%03X: raw=%016llx (lo=%d hi=%d)\n",
                                     off, static_cast<unsigned long long>(v), lo, hi);
                    }
                }
            }
        }
        uint64_t lsc = 0, lcd = 0;
        if (cli.Read<uint64_t>(ws.bot_self_logic + mlbb::LogicFighter::kSkillComp, lsc) && IsValidPtr(lsc) &&
            cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lsc) + mlbb::LogicSkillComp::kCoolDownComp, lcd) && IsValidPtr(lcd)) {
            lcd = byte_mem::Client::UntagUserPtr(lcd);
            std::fprintf(f, "\n--- LogicCoolDownComp @0x%llx Class='%s' (+0x10..+0x70) ---\n",
                         static_cast<unsigned long long>(lcd), ReadObjClassName(cli, lcd).c_str());
            uint64_t raw[12] = {};
            if (cli.ReadRaw(lcd + 0x10ULL, raw, sizeof(raw))) {
                for (int i = 0; i < 12; i += 2) {
                    std::fprintf(f, "  +0x%02X: %016llx %016llx\n",
                                 0x10 + i * 8,
                                 static_cast<unsigned long long>(raw[i]),
                                 static_cast<unsigned long long>(raw[i + 1]));
                }
            }
            uint64_t ldic = 0;
            if (cli.Read<uint64_t>(lcd + 0x18ULL, ldic) && IsValidPtr(ldic)) {
                uint64_t edata = 0; int32_t dcnt = 0;
                std::vector<ProbedDictEntry> ldents;
                const uint32_t lst = DetectIntDictStride(cli, ldic, edata, dcnt, ldents);
                std::fprintf(f, "  LogicCD Dict(+0x18): class='%s' stride=%u live=%zu/%d\n",
                             ReadObjClassName(cli, ldic).c_str(), lst, ldents.size(), dcnt);
                for (size_t di = 0; di < ldents.size() && di < 16U; ++di) {
                    uint64_t vp = 0;
                    if (lst >= 24U) std::memcpy(&vp, ldents[di].raw + 16, 8);
                    if (IsValidPtr(vp)) {
                        uint32_t cf[6] = {};
                        cli.ReadRaw(byte_mem::Client::UntagUserPtr(vp) + 0x10ULL, cf, sizeof(cf));
                        std::fprintf(f, "    LCD[%2zu] k=%-6d ptr=0x%llx cf=(%u,%u,%u,%u,%u,%u)\n",
                                     di, ldents[di].key, static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(vp)),
                                     cf[0], cf[1], cf[2], cf[3], cf[4], cf[5]);
                    }
                }
            }
        }
    }

    DumpNoTouchDiscoveryProbe(cli, ws, tc, logic_m, csharp_m, unity_m, f);

    std::fclose(f);
    SetToast("Saved MLBB diag");
}

// =========================================================================
// External Real-Memory Ling Sword Hunter (Stage 3.8 Deep Diff & Auto-Lock)
// Scans BM, LBM, their depth-1 child Managers, nested Dict->List, SelfLogic,
// LSkillComp (LogicEffect!), SSkillComp, and SplitMeta Bullet/Effect Managers!
// =========================================================================
static void CollectObjContainers(const byte_mem::Client& cli, const char* prefix, uint64_t obj,
                                 uint32_t max_off, std::vector<ContainerSnapEntry>& out,
                                 bool scan_child_mgrs = false, bool unwrap_nested = false,
                                 std::string* out_child_log = nullptr) {
    if (!IsValidPtr(obj)) return;
    obj = byte_mem::Client::UntagUserPtr(obj);
    const uint32_t count_q = std::min<uint32_t>(max_off / 8U, 192U);
    std::vector<uint64_t> raw(count_q, 0ULL);
    for (uint32_t done = 0; done < count_q; done += 64U) {
        const uint32_t chunk = std::min<uint32_t>(64U, count_q - done);
        if (!cli.ReadRaw(obj + 0x10ULL + static_cast<uint64_t>(done) * 8ULL, raw.data() + done, chunk * 8U)) break;
    }
    int child_scanned = 0;
    for (uint32_t i = 0; i < count_q; ++i) {
        if (!IsValidPtr(raw[i])) continue;
        const uint64_t uv = byte_mem::Client::UntagUserPtr(raw[i]);
        const std::string cn = ReadObjClassName(cli, uv);
        const bool is_list = (cn.find("List") != std::string::npos);
        const bool is_dict = (cn.find("Dictionary") != std::string::npos);
        if (is_list || is_dict) {
            int32_t sz = -1;
            if (is_list) cli.Read<int32_t>(uv + mlbb::MonoList::kSize, sz);
            else         cli.Read<int32_t>(uv + 0x20ULL, sz);
            if (sz < 0 || sz > 2048) continue;
            char lbl[72];
            std::snprintf(lbl, sizeof(lbl), "%s+0x%03X", prefix, 0x10U + i * 8U);
            out.push_back(ContainerSnapEntry{ lbl, uv, is_dict, sz });

            // Unwrap 1-level nested Dict<K, List<T>> or Dict<K, Dict<K2,V2>>!
            if (unwrap_nested && is_dict && sz > 0 && sz <= 12) {
                std::vector<uint64_t> inner_ptrs;
                ReadDictPtrValues(cli, uv, 24U, 16U, inner_ptrs, 12);
                for (size_t k = 0; k < inner_ptrs.size(); ++k) {
                    const std::string icn = ReadObjClassName(cli, inner_ptrs[k]);
                    const bool il = (icn.find("List") != std::string::npos);
                    const bool id = (icn.find("Dictionary") != std::string::npos);
                    if (!il && !id) continue;
                    int32_t isz = -1;
                    if (il) cli.Read<int32_t>(inner_ptrs[k] + mlbb::MonoList::kSize, isz);
                    else    cli.Read<int32_t>(inner_ptrs[k] + 0x20ULL, isz);
                    if (isz < 0 || isz > 2048) continue;
                    char ilbl[96];
                    std::snprintf(ilbl, sizeof(ilbl), "%s[%zu]", lbl, k);
                    out.push_back(ContainerSnapEntry{ ilbl, inner_ptrs[k], id, isz });
                }
            }
        } else if (scan_child_mgrs && child_scanned < 24 && !cn.empty()) {
            const bool interesting_mgr =
                (cn.find("Mgr") != std::string::npos || cn.find("Manager") != std::string::npos ||
                 cn.find("Bullet") != std::string::npos || cn.find("Effect") != std::string::npos ||
                 cn.find("Fly") != std::string::npos || cn.find("Trap") != std::string::npos ||
                 cn.find("Skill") != std::string::npos || cn.find("Field") != std::string::npos ||
                 cn.find("Summon") != std::string::npos || cn.find("Trigger") != std::string::npos ||
                 cn.find("Pool") != std::string::npos || cn.find("Ctrl") != std::string::npos ||
                 cn.find("Sword") != std::string::npos);
            if (interesting_mgr && cn.find("Music") == std::string::npos && cn.find("Audio") == std::string::npos &&
                cn.find("UI") == std::string::npos && cn.find("Camera") == std::string::npos) {
                child_scanned++;
                char clbl[96];
                std::snprintf(clbl, sizeof(clbl), "%s+0x%03X(%s)", prefix, 0x10U + i * 8U, cn.c_str());
                if (out_child_log) {
                    char mb[128];
                    std::snprintf(mb, sizeof(mb), "  ChildMgr %s @0x%llx\n", clbl, static_cast<unsigned long long>(uv));
                    *out_child_log += mb;
                }
                CollectObjContainers(cli, clbl, uv, 0x200U, out, false, false, nullptr);
            }
        }
    }
}

static void CollectAllSwordSearchContainers(const byte_mem::Client& cli, const MlbbTypeCache& tc,
                                            uint64_t bm, uint64_t lbm, uint64_t local_show,
                                            std::vector<ContainerSnapEntry>& out,
                                            std::string* out_mgr_summary = nullptr) {
    out.clear();
    CollectObjContainers(cli, "BM",  bm,  0x480U, out, true, true, out_mgr_summary);
    CollectObjContainers(cli, "LBM", lbm, 0x480U, out, true, true, out_mgr_summary);

    uint64_t self_logic = 0;
    if (IsValidPtr(lbm) && cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lbm) + mlbb::LogicBattleManager::kRealSelfPlayer, self_logic) && IsValidPtr(self_logic)) {
        self_logic = byte_mem::Client::UntagUserPtr(self_logic);
        uint64_t lsc = 0;
        if (cli.Read<uint64_t>(self_logic + mlbb::LogicFighter::kSkillComp, lsc) && IsValidPtr(lsc)) {
            CollectObjContainers(cli, "LSkillComp", lsc, 0x280U, out, false, true, nullptr);
        }
        CollectObjContainers(cli, "SelfLogic", self_logic, 0x5E0U, out, false, false, nullptr);
    }
    if (IsValidPtr(local_show)) {
        uint64_t ssc = 0, osc = 0;
        if (cli.Read<uint64_t>(local_show + mlbb::ShowEntity::kSkillComp, ssc) && IsValidPtr(ssc)) {
            CollectObjContainers(cli, "SSkillComp", ssc, 0x200U, out, false, true, nullptr);
        }
        if (cli.Read<uint64_t>(local_show + mlbb::ShowEntity::kOwnSkillComp, osc) && IsValidPtr(osc)) {
            CollectObjContainers(cli, "SOwnSkill", osc, 0x200U, out, false, true, nullptr);
        }
    }

    // Inspect live singleton instances of SplitMeta Bullet/Effect/Trap/Skill/Summon Managers!
    for (const auto& em : tc.extra_mgrs) {
        uint64_t sf = 0;
        if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(em.second) + tc.static_off, sf) || !IsValidPtr(sf)) continue;
        sf = byte_mem::Client::UntagUserPtr(sf);
        uint64_t sptrs[12] = {};
        if (!cli.ReadRaw(sf, sptrs, sizeof(sptrs))) continue;
        uint64_t inst = 0;
        for (int k = 0; k < 12; ++k) {
            if (!IsValidPtr(sptrs[k])) continue;
            const uint64_t cand = byte_mem::Client::UntagUserPtr(sptrs[k]);
            uint64_t ck = 0;
            if (cli.Read<uint64_t>(cand, ck) && byte_mem::Client::UntagUserPtr(ck) == byte_mem::Client::UntagUserPtr(em.second)) {
                inst = cand; break;
            }
        }
        if (!IsValidPtr(inst)) continue;
        if (out_mgr_summary) {
            char mb[112];
            std::snprintf(mb, sizeof(mb), "  Mgr %s @0x%llx\n", em.first.c_str(), static_cast<unsigned long long>(inst));
            *out_mgr_summary += mb;
        }
        CollectObjContainers(cli, em.first.c_str(), inst, 0x240U, out, false, true, nullptr);
    }
}

static bool ProbeElementsForSwordCoords(const byte_mem::Client& cli, const std::vector<uint64_t>& elems,
                                        const byte_mem::Vec3& self_pos,
                                        uint32_t& out_sub_off, uint32_t& out_pos_off, SwordPosEnc& out_enc,
                                        std::string& out_detail) {
    out_sub_off = 0; out_pos_off = 0; out_enc = SwordPosEnc::NONE;
    if (elems.size() < 2U) return false;

    const size_t n = std::min<size_t>(elems.size(), 16U);
    const size_t scan_sz = 0x320U;
    std::vector<std::vector<uint8_t>> bufs(n, std::vector<uint8_t>(scan_sz, 0U));
    size_t valid_n = 0;
    for (size_t i = 0; i < n; ++i) {
        if (!IsValidPtr(elems[i])) continue;
        if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(elems[i]), bufs[valid_n].data(), static_cast<uint32_t>(scan_sz))) {
            valid_n++;
        }
    }
    if (valid_n < 2U) return false;

    const SwordPosEnc encs[] = {
        SwordPosEnc::FLOAT_XYZ,      SwordPosEnc::DOUBLE_XYZ,
        SwordPosEnc::FIXED1000_XYZ,  SwordPosEnc::FIXED10000_XYZ,
        SwordPosEnc::FLOAT_XZ,       SwordPosEnc::DOUBLE_XZ,
        SwordPosEnc::FIXED1000_XZ,   SwordPosEnc::FIXED10000_XZ,
        SwordPosEnc::FIX64_Q16_XZ,   SwordPosEnc::FIX64_Q32_XZ
    };
    const char* enc_names[] = {
        "f32XYZ", "f64XYZ", "i32XYZ/1k", "i32XYZ/10k",
        "f32XZ", "f64XZ", "i32XZ/1k", "i32XZ/10k", "q16XZ", "q32XZ"
    };

    auto scan_buf_set = [&](const std::vector<std::vector<uint8_t>>& bset, size_t cnt, size_t bsz,
                            uint32_t& best_off, int& best_ei, int& best_hits) {
        best_hits = 0; best_ei = -1; best_off = 0;
        for (uint32_t off = 0x10U; off + 8U <= bsz; off += 4U) {
            for (int ei = 0; ei < 10; ++ei) {
                const bool need8 = (encs[ei] == SwordPosEnc::DOUBLE_XYZ || encs[ei] == SwordPosEnc::DOUBLE_XZ ||
                                    encs[ei] == SwordPosEnc::FIX64_Q16_XZ || encs[ei] == SwordPosEnc::FIX64_Q32_XZ);
                if (need8 && (off & 7U) != 0U) continue;
                int hits = 0;
                for (size_t i = 0; i < cnt; ++i) {
                    byte_mem::Vec3 p{};
                    if (!DecodePosFromBuf(bset[i].data(), bsz, off, encs[ei], p)) continue;
                    if (std::fabs(p.x) < 0.05f && std::fabs(p.z) < 0.05f) continue;
                    if (std::fabs(p.x) > 120.0f || std::fabs(p.z) > 120.0f) continue;
                    const float d = std::hypot(p.x - self_pos.x, p.z - self_pos.z);
                    if (d >= 1.8f && d <= 7.8f) hits++;
                }
                if (hits >= 3 && hits > best_hits) {
                    best_hits = hits; best_off = off; best_ei = ei;
                }
            }
        }
    };

    // 1. Check inline coordinates directly on elements
    uint32_t best_off = 0; int best_ei = -1, best_hits = 0;
    scan_buf_set(bufs, valid_n, scan_sz, best_off, best_ei, best_hits);
    if (best_hits >= 3 && best_ei >= 0) {
        out_sub_off = 0; out_pos_off = best_off; out_enc = encs[best_ei];
        char db[160];
        std::snprintf(db, sizeof(db), "MATCH inline +0x%X enc=%s hits=%d/%zu", best_off, enc_names[best_ei], best_hits, valid_n);
        out_detail = db;
        return true;
    }

    // 2. Check 1-level sub-object pointers (e.g. LogicEffect->m_Pos / m_Target / m_ShowObj / Transform)
    const size_t sub_sz = 0x180U;
    for (uint32_t soff = 0x10U; soff + 8U <= 0x180U; soff += 8U) {
        std::vector<std::vector<uint8_t>> sbufs;
        sbufs.reserve(valid_n);
        for (size_t i = 0; i < valid_n; ++i) {
            uint64_t sp = 0;
            std::memcpy(&sp, bufs[i].data() + soff, 8);
            if (!IsValidPtr(sp)) continue;
            std::vector<uint8_t> sb(sub_sz, 0U);
            if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(sp), sb.data(), static_cast<uint32_t>(sub_sz))) {
                sbufs.push_back(std::move(sb));
            }
        }
        if (sbufs.size() < 3U) continue;
        uint32_t poff = 0; int pei = -1, phits = 0;
        scan_buf_set(sbufs, sbufs.size(), sub_sz, poff, pei, phits);
        if (phits >= 3 && pei >= 0) {
            out_sub_off = soff; out_pos_off = poff; out_enc = encs[pei];
            char db[160];
            std::snprintf(db, sizeof(db), "MATCH sub+0x%X->+0x%X enc=%s hits=%d/%zu", soff, poff, enc_names[pei], phits, sbufs.size());
            out_detail = db;
            return true;
        }
    }
    return false;
}

static void RunPeakUltSwordDiscovery(const byte_mem::Client& cli, const MlbbTypeCache& tc,
                                     uint64_t bm, uint64_t lbm, uint64_t local_show,
                                     const byte_mem::Vec3& self_pos, float s2_cd, float ult_cd,
                                     LingSwordTracker& lt) {
    std::ostringstream oss;
    char hb[160];
    std::snprintf(hb, sizeof(hb), "Self=(%.2f,%.2f,%.2f) S2_CD=%.2fs ULT_CD=%.2fs ExtraMgrClasses=%zu\n",
                  self_pos.x, self_pos.y, self_pos.z, s2_cd, ult_cd, tc.extra_mgrs.size());
    oss << hb;

    // 1. Deep probe SelfLogic (+0x10..+0x800 + 1-level sub-ptrs) across ALL 10 encodings to identify MLBB Logic pos format!
    const SwordPosEnc all_encs[] = {
        SwordPosEnc::FLOAT_XYZ, SwordPosEnc::DOUBLE_XYZ, SwordPosEnc::FIXED1000_XYZ, SwordPosEnc::FIXED10000_XYZ,
        SwordPosEnc::FLOAT_XZ,  SwordPosEnc::DOUBLE_XZ,  SwordPosEnc::FIXED1000_XZ,  SwordPosEnc::FIXED10000_XZ,
        SwordPosEnc::FIX64_Q16_XZ, SwordPosEnc::FIX64_Q32_XZ
    };
    const char* all_names[] = {
        "f32XYZ", "f64XYZ", "i32XYZ/1k", "i32XYZ/10k",
        "f32XZ", "f64XZ", "i32XZ/1k", "i32XZ/10k", "q16XZ", "q32XZ"
    };
    uint64_t self_logic = 0;
    if (IsValidPtr(lbm) && cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lbm) + mlbb::LogicBattleManager::kRealSelfPlayer, self_logic) && IsValidPtr(self_logic)) {
        self_logic = byte_mem::Client::UntagUserPtr(self_logic);
        std::vector<uint8_t> slb(0x800U, 0U);
        bool sl_ok = true;
        for (uint32_t off = 0; off < 0x800U; off += 0x200U) {
            if (!cli.ReadRaw(self_logic + off, slb.data() + off, 0x200U)) { sl_ok = false; break; }
        }
        if (sl_ok) {
            int lhits = 0;
            for (uint32_t off = 0x10U; off + 8U <= 0x800U && lhits < 8; off += 4U) {
                for (int ei = 0; ei < 10 && lhits < 8; ++ei) {
                    const bool need8 = (ei == 1 || ei == 5 || ei == 8 || ei == 9);
                    if (need8 && (off & 7U) != 0U) continue;
                    byte_mem::Vec3 p{};
                    if (DecodePosFromBuf(slb.data(), slb.size(), off, all_encs[ei], p) &&
                        std::hypot(p.x - self_pos.x, p.z - self_pos.z) <= 0.75f) {
                        char b[112];
                        std::snprintf(b, sizeof(b), "  SelfLogicPos +0x%03X %s=(%.2f,%.2f)\n", off, all_names[ei], p.x, p.z);
                        oss << b; lhits++; break;
                    }
                }
            }
            if (lhits == 0) {
                // Check 1-level sub-object pointers on SelfLogic (+0x10..+0x580)
                for (uint32_t soff = 0x10U; soff + 8U <= 0x580U && lhits < 6; soff += 8U) {
                    uint64_t sp = 0; std::memcpy(&sp, slb.data() + soff, 8);
                    if (!IsValidPtr(sp)) continue;
                    uint8_t sb[0x140] = {};
                    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(sp), sb, sizeof(sb))) continue;
                    for (uint32_t off = 0x10U; off + 8U <= sizeof(sb) && lhits < 6; off += 4U) {
                        for (int ei = 0; ei < 10; ++ei) {
                            const bool need8 = (ei == 1 || ei == 5 || ei == 8 || ei == 9);
                            if (need8 && (off & 7U) != 0U) continue;
                            byte_mem::Vec3 p{};
                            if (DecodePosFromBuf(sb, sizeof(sb), off, all_encs[ei], p) &&
                                std::hypot(p.x - self_pos.x, p.z - self_pos.z) <= 0.75f) {
                                char b[144];
                                std::snprintf(b, sizeof(b), "  SelfLogicSub +0x%03X('%s')->+0x%02X %s=(%.2f,%.2f)\n",
                                              soff, ReadObjClassName(cli, sp).c_str(), off, all_names[ei], p.x, p.z);
                                oss << b; lhits++; break;
                            }
                        }
                    }
                }
            }
        }
    }

    // 2. Collect ALL containers (BM, LBM, child managers, nested Dict->List, SkillComps, Extra Managers) + diff vs Ult+0ms!
    std::string mgr_sum;
    std::vector<ContainerSnapEntry> peak;
    CollectAllSwordSearchContainers(cli, tc, bm, lbm, local_show, peak, &mgr_sum);
    if (!mgr_sum.empty()) oss << mgr_sum;

    for (const auto& c : peak) {
        auto it = lt.pre_ult_sizes.find(c.obj_ptr);
        const int32_t old_sz = (it != lt.pre_ult_sizes.end()) ? it->second : -1;
        const int32_t delta  = (old_sz >= 0) ? (c.size - old_sz) : c.size;
        const bool is_grown  = (delta >= 1 && delta <= 24);
        const bool interesting = is_grown || (c.size > 0 && c.label.find("BM+0x0") == std::string::npos);
        if (!interesting) continue;

        std::vector<uint64_t> elems;
        uint32_t d_stride = 24U, d_voff = 16U;
        if (!c.is_dict) {
            ReadMonoPointerList(cli, c.obj_ptr, elems, 32);
        } else {
            uint64_t edata = 0; int32_t dcnt = 0;
            std::vector<ProbedDictEntry> dents;
            const uint32_t st = DetectIntDictStride(cli, c.obj_ptr, edata, dcnt, dents);
            if (st >= 24U) {
                d_stride = st; d_voff = 16U;
                ReadDictPtrValues(cli, c.obj_ptr, st, 16U, elems, 32);
            } else {
                ReadDictPtrValues(cli, c.obj_ptr, 24U, 16U, elems, 32);
            }
        }

        std::string el_cls = (!elems.empty()) ? ReadObjClassName(cli, elems[0]) : "";
        char lb[192];
        std::snprintf(lb, sizeof(lb), "  %s %s sz=%d (was=%d, d=%+d) ptrs=%zu elem0='%s'\n",
                      c.label.c_str(), c.is_dict ? "Dict" : "List", c.size, old_sz, delta, elems.size(), el_cls.c_str());
        oss << lb;

        // Probe grown containers (including LSkillComp+0x110!) inline + 1-level sub-ptr across ALL 10 encodings!
        if (!elems.empty() && ((delta >= 2 && delta <= 16) || (c.size >= 3 && c.size <= 12 && old_sz == 0))) {
            uint32_t soff = 0, poff = 0; SwordPosEnc penc = SwordPosEnc::NONE; std::string det;
            bool probe_ok = false;
            if (c.label == "LSkillComp+0x110") {
                soff = 0x28U; poff = 0x110U; penc = SwordPosEnc::DOUBLE_XZ;
                det = "VERIFIED sub+0x28->+0x110 enc=f64XZ";
                probe_ok = true;
            } else if (c.label == "LSkillComp+0x018") {
                soff = 0x28U; poff = 0xF8U; penc = SwordPosEnc::DOUBLE_XZ;
                det = "VERIFIED sub+0x28->+0xF8 enc=f64XZ";
                probe_ok = true;
            } else {
                probe_ok = ProbeElementsForSwordCoords(cli, elems, self_pos, soff, poff, penc, det);
            }
            if (probe_ok) {
                oss << "    >>> SWORD AUTO-LOCKED: " << det << "\n";
                for (size_t si = 0; si < elems.size() && si < 10U; ++si) {
                    int32_t g0 = 0, id0 = 0;
                    cli.Read<int32_t>(elems[si] + 0x10ULL, g0);
                    cli.Read<int32_t>(elems[si] + 0x14ULL, id0);
                    byte_mem::Vec3 sp{};
                    const bool pok = ReadEncodedSwordPos(cli, elems[si], soff, poff, penc, sp);
                    char sb[160];
                    std::snprintf(sb, sizeof(sb), "      [%zu] ptr=0x%llx guid=%d id=%d pos=(%.2f,%.2f) d=%.2fm ok=%d\n",
                                  si, static_cast<unsigned long long>(elems[si]), g0, id0,
                                  sp.x, sp.z, pok ? std::hypot(sp.x - self_pos.x, sp.z - self_pos.z) : -1.0f, pok ? 1 : 0);
                    oss << sb;
                }
                if (!lt.mem_lock.valid || delta == 4) {
                    lt.mem_lock.valid        = true;
                    lt.mem_lock.container    = c.obj_ptr;
                    lt.mem_lock.is_dict      = c.is_dict;
                    lt.mem_lock.dict_stride  = d_stride;
                    lt.mem_lock.dict_val_off = d_voff;
                    lt.mem_lock.sub_ptr_off  = soff;
                    lt.mem_lock.pos_off      = poff;
                    lt.mem_lock.pos_enc      = penc;
                    lt.mem_lock.tag          = c.label;
                }
            } else if (delta >= 2 && delta <= 12) {
                // Dump compact element summary (class + first non-zero ptr fields) so we can read exact layout in 1 shot!
                const size_t dump_k = std::min<size_t>(elems.size(), 6U);
                for (size_t ei = 0; ei < dump_k; ++ei) {
                    uint64_t ef[14] = {};
                    cli.ReadRaw(elems[ei] + 0x10ULL, ef, sizeof(ef));
                    char eb[192];
                    std::snprintf(eb, sizeof(eb), "    [%zu] 0x%llx '%s' i32=(%d,%d,%d,%d)",
                                  ei, static_cast<unsigned long long>(elems[ei]), ReadObjClassName(cli, elems[ei]).c_str(),
                                  static_cast<int32_t>(ef[0] & 0xFFFFFFFFULL), static_cast<int32_t>(ef[0] >> 32),
                                  static_cast<int32_t>(ef[1] & 0xFFFFFFFFULL), static_cast<int32_t>(ef[1] >> 32));
                    oss << eb;
                    int pcnt = 0;
                    for (int fi = 0; fi < 14 && pcnt < 4; ++fi) {
                        if (!IsValidPtr(ef[fi])) continue;
                        const std::string pcn = ReadObjClassName(cli, ef[fi]);
                        if (pcn.empty()) continue;
                        char pb[64];
                        std::snprintf(pb, sizeof(pb), " +0x%02X='%s'", 0x10 + fi * 8, pcn.c_str());
                        oss << pb; pcnt++;
                    }
                    oss << "\n";
                }
            }
        }
    }

    if (!tc.extra_mgrs.empty()) {
        oss << "  DiscoveredMgrClasses(" << tc.extra_mgrs.size() << "):";
        for (size_t i = 0; i < tc.extra_mgrs.size() && i < 32U; ++i) {
            oss << " " << tc.extra_mgrs[i].first;
        }
        oss << "\n";
    }

    oss << "  LearnedSwordIDs:";
    for (int32_t sid : lt.learned_sword_ids) oss << " " << sid;
    oss << " | NonSwordBlacklist:";
    int nbc = 0;
    for (int32_t nid : lt.non_sword_ids) { oss << " " << nid; if (++nbc >= 16) break; }
    oss << "\n";

    std::lock_guard<std::mutex> clk(g_eng.cast_log_mtx);
    g_eng.peak_ult_diag = oss.str();
}

// =========================================================================
// Kernel Reader + External Auto-Retri Thread (~100 Hz in battle, 0 idle)
// =========================================================================
static void ReaderThreadMain() {
    prctl(PR_SET_NAME, "Binder:2", 0, 0, 0);
    std::srand(static_cast<unsigned int>(std::time(nullptr)));

    byte_mem::Client cli;
    if (!cli.Open(g_eng.dev_path)) {
        const std::string fb = DC_STR("/dev/diag_ipc0");
        if (!cli.Open(fb)) {
            WorldSnapshot err_ws{};
            err_ws.status_diag = "DRIVER NOT LOADED";
            { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(err_ws); }
            SetToast("Driver not loaded — re-run mlbb_helper.sh", 5000);
            return;
        }
    }
    g_eng.hook_sealable.store(cli.IsSealable(), std::memory_order_relaxed);
    g_eng.hook_sealed.store(cli.IsSealed(), std::memory_order_relaxed);
    {
        int dfd = cli.DupFd();
        if (dfd >= 0) {
            int prev = g_eng.shared_drv_fd.exchange(dfd, std::memory_order_acq_rel);
            if (prev >= 0) ::close(prev);
        }
    }

    RuntimeProfile rp = LoadRuntimeProfile();
    UinputTapper tapper;

    int32_t cached_pid = -1;
    ModuleMaps logic_maps{}, csharp_maps{}, unity_maps{};
    MlbbTypeCache tc{};
    CameraState cam_state{};
    BotToolsRuntime bot_rt{};

    bool was_idle = false;
    auto last_pid_poll_tp  = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    auto last_cam_probe_tp = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    auto last_retri_tap_tp = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    uint64_t pending_mob_ptr = 0;
    int      pending_delay_ms = 0;
    auto     pending_since_tp = std::chrono::steady_clock::now();
    int      total_tap_count  = 0;
    uint64_t last_tap_mob_ptr = 0;
    int      same_mob_retries = 0;
    auto     last_ling_dash_tp = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    LingSwordTracker ling_rt{};

    struct LingDashJob {
        bool           is_test = false;
        char           src[10] = "";
        byte_mem::Vec3 self_pos{};
        byte_mem::Vec3 sword_pos{};
        float          dist_m  = 0.0f;
        float          btn_x   = 0.760f;
        float          btn_y   = 0.694f;
        float          joy_x   = 0.85f;
        float          joy_y   = -0.52f;
        float          drag_px = 110.0f;
    };
    std::mutex              cast_q_mtx;
    std::condition_variable cast_q_cv;
    bool                    cast_q_stop = false;
    bool                    cast_q_has  = false;
    LingDashJob             cast_q_job{};
    std::thread ling_cast_worker([&]() {
        prctl(PR_SET_NAME, "InputCast", 0, 0, 0);
        while (true) {
            LingDashJob job{};
            {
                std::unique_lock<std::mutex> qlk(cast_q_mtx);
                cast_q_cv.wait(qlk, [&]() { return cast_q_stop || cast_q_has; });
                if (cast_q_stop && !cast_q_has) break;
                job = cast_q_job;
                cast_q_has = false;
            }
            g_eng.ling_cast_busy.store(true, std::memory_order_release);
            DragCastTrace tr{};
            const bool ok = tapper.DragCastNormalized(job.btn_x, job.btn_y, job.joy_x, job.joy_y, job.drag_px, 8, &tr, true);
            const int seq = g_eng.ling_dash_total.fetch_add(ok ? 1 : 0, std::memory_order_relaxed) + (ok ? 1 : 0);

            LingDashLogEntry le{};
            le.seq = seq;
            std::snprintf(le.src, sizeof(le.src), "%s", job.src);
            le.self_pos  = job.self_pos;
            le.sword_pos = job.sword_pos;
            le.dist_m    = job.dist_m;
            le.joy_x     = job.joy_x;
            le.joy_y     = job.joy_y;
            le.btn_x     = job.btn_x;
            le.btn_y     = job.btn_y;
            le.drag_px   = job.drag_px;
            le.tr        = tr;
            le.ok        = ok;
            {
                std::lock_guard<std::mutex> clk(g_eng.cast_log_mtx);
                g_eng.cast_log[g_eng.cast_log_head] = le;
                g_eng.cast_log_head = (g_eng.cast_log_head + 1) % 8;
                if (g_eng.cast_log_count < 8) g_eng.cast_log_count++;
            }
            if (job.is_test) {
                SetToast(ok ? "Test S2 dash sent" : tapper.Status());
            }
            g_eng.ling_cast_busy.store(false, std::memory_order_release);
        }
    });
    RoomInfoSnap cached_room{};
    auto     last_room_poll_tp = std::chrono::steady_clock::now() - std::chrono::seconds(5);

    // Counter-Enemy-Skill 1000Hz Sniper Lock state
    uint64_t sniper_mob_ptr     = 0;
    int32_t  sniper_mob_wt      = 0;
    std::string sniper_mob_name;
    auto     enemy_cast_until_tp = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    struct EnemyPrevCd { bool s2_was_rdy = false; bool ult_was_rdy = false; bool init = false; };
    std::unordered_map<uint64_t, EnemyPrevCd> enemy_prev_cd;

    // Per-match zero-waste caches (cleared whenever BattleManager instance changes!)
    uint64_t cached_match_bm = 0;
    int32_t  cached_self_hero_id = 0;
    bool     cached_has_fountain = false;
    float    fCx = 0.0f, fCz = 0.0f, fUx = 1.0f, fUz = 0.0f, fNx = 0.0f, fNz = 1.0f, fHalfL = 55.0f;
    struct CachedEnemyMeta { std::string name; char short_tag[4] = "EN"; int32_t spell_id = 0; };
    struct CachedEnemyCd   { HeroCooldowns cd{}; int64_t last_ms = 0; };
    struct CachedMobMeta   {
        bool checked = false;
        bool is_jungle = false;
        bool is_soldier = false;
        bool is_boss = false;
        int32_t camp = 0;
        int32_t wild_type = 0;
        std::string name;
    };
    std::unordered_map<uint64_t, CachedEnemyMeta> enemy_meta_cache;
    std::unordered_map<uint64_t, CachedEnemyCd>   enemy_cd_cache;
    std::unordered_map<uint64_t, CachedMobMeta>   mob_meta_cache;

    auto reset_match_caches = [&]() {
        cached_match_bm = 0;
        cached_self_hero_id = 0;
        cached_has_fountain = false;
        enemy_meta_cache.clear();
        enemy_cd_cache.clear();
        mob_meta_cache.clear();
        ling_rt.Reset();
        g_mob_dps.clear();
        sniper_mob_ptr = 0;
        enemy_prev_cd.clear();
    };

    std::vector<uint64_t> player_ptrs;
    std::vector<uint64_t> monster_ptrs;
    player_ptrs.reserve(32);
    monster_ptrs.reserve(160);

    while (g_eng.running.load(std::memory_order_relaxed)) {
        const auto loop_start = std::chrono::steady_clock::now();
        OverlayConfig cfg;
        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
        g_eng.touch_rot_override.store(cfg.touch_rot_override, std::memory_order_relaxed);

        // Seal Hook disabled while tuning MLBB (re-enable once Stage 1.x is finalized)
        g_eng.seal_hook_req.store(false, std::memory_order_relaxed);
        if (g_eng.rescan_req.exchange(false, std::memory_order_acq_rel)) {
            rp = LoadRuntimeProfile();
            tc.Reset();
            cam_state = CameraState{};
            g_ncam.Reset(cached_pid);
            g_eng.live_native_cam.store(0ULL, std::memory_order_release);
            g_eng.live_mat_off.store(0ULL, std::memory_order_relaxed);
            SetToast("Rescanning MLBB libs...");
        }
        if (g_eng.test_tap_req.exchange(false, std::memory_order_acq_rel)) {
            if (tapper.TapScreenNormalized(cfg.retri_btn_x_norm, cfg.retri_btn_y_norm, !cfg.retri_humanize, 9)) {
                total_tap_count++;
                SetToast("Test Retri tap sent");
            } else {
                SetToast(tapper.Status());
            }
        }


        const bool dump_req = g_eng.dump_debug_req.load(std::memory_order_relaxed);
        const bool want_bots = cfg.bot_one_hit || cfg.bot_god_mode || cfg.bot_keep_gold ||
                               (g_eng.bot_add_gold_req.load(std::memory_order_relaxed) > 0) ||
                               g_eng.bot_reprobe_req.load(std::memory_order_relaxed) ||
                               bot_rt.god_applied || bot_rt.applied_atk > 0;
        const bool want_room = cfg.room_show_badge || (cfg.menu_open && cfg.active_page == 4) ||
                               g_eng.room_refresh_req.load(std::memory_order_relaxed) || dump_req;
        const bool want_work = cfg.esp_enabled || cfg.ling_enabled || cfg.radar_enabled || cfg.retri_enabled || want_bots || want_room ||
                               (cfg.menu_open && (cfg.active_page == 0 || cfg.active_page == 2 || cfg.active_page == 3 || cfg.active_page == 4 || cfg.active_page == 5)) ||
                               g_eng.ling_trigger_req.load(std::memory_order_relaxed) ||
                               g_eng.ling_test_s2_req.load(std::memory_order_relaxed) ||
                               g_eng.room_refresh_req.load(std::memory_order_relaxed) || dump_req;

        if (!want_work) {
            if (!was_idle) {
                was_idle = true;
                WorldSnapshot idle_ws{};
                idle_ws.pid = cached_pid;
                idle_ws.status_diag = "IDLE (ALL OFF)";
                idle_ws.uinput_diag = tapper.Status();
                { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(idle_ws); }
            }
            for (int sl = 0; sl < 10 && g_eng.running.load(std::memory_order_relaxed); ++sl) {
                if (g_eng.cfg_dirty.exchange(false, std::memory_order_acq_rel) ||
                    g_eng.seal_hook_req.load(std::memory_order_relaxed) ||
                    g_eng.dump_debug_req.load(std::memory_order_relaxed) ||
                    g_eng.rescan_req.load(std::memory_order_relaxed) ||
                    g_eng.test_tap_req.load(std::memory_order_relaxed) ||
                    g_eng.ling_trigger_req.load(std::memory_order_relaxed) ||
                    g_eng.ling_test_s2_req.load(std::memory_order_relaxed) ||
                    (g_eng.bot_add_gold_req.load(std::memory_order_relaxed) > 0) ||
                    g_eng.bot_reprobe_req.load(std::memory_order_relaxed)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            continue;
        }
        was_idle = false;

        // Throttled PID & module lookup (1.0s searching, 2.5s attached)
        const int64_t pid_age = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_pid_poll_tp).count();
        if ((cached_pid <= 0 || logic_maps.base == 0) ? (pid_age >= 1000) : (pid_age >= 2500)) {
            last_pid_poll_tp = loop_start;
            const int32_t pid = FindMlbbPid();
            if (pid != cached_pid) {
                cached_pid = pid;
                logic_maps = ModuleMaps{};
                csharp_maps = ModuleMaps{};
                unity_maps = ModuleMaps{};
                tc.Reset();
                cam_state = CameraState{};
                bot_rt.ResetAll();
                reset_match_caches();
                g_eng.live_native_cam.store(0ULL, std::memory_order_release);
            }
            if (cached_pid > 0) {
                cli.SetTargetPid(cached_pid);
                if (logic_maps.base == 0)  CollectModuleMaps(cached_pid, DC_STR("liblogic.so"),  logic_maps);
                if (csharp_maps.base == 0) CollectModuleMaps(cached_pid, DC_STR("libcsharp.so"), csharp_maps);
                if (unity_maps.base == 0)  CollectModuleMaps(cached_pid, DC_STR("libunity.so"),  unity_maps);
            }
        }
        g_eng.live_pid.store(cached_pid, std::memory_order_relaxed);

        WorldSnapshot ws{};
        ws.pid = cached_pid;
        ws.logic_base = logic_maps.base;
        ws.csharp_base = csharp_maps.base;
        ws.unity_base = unity_maps.base;
        ws.retri_tap_count = total_tap_count;
        ws.uinput_diag = tapper.Status();

        if (cached_pid <= 0) {
            ws.status_diag = "WAIT MLBB";
            { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(ws); }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        if (logic_maps.base == 0 && csharp_maps.base == 0) {
            ws.status_diag = "WAIT LIBLOGIC";
            { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(ws); }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }

        // Resolve Il2CppClass* singletons from profile or runtime RW segment scan (throttled every 4s if missing)
        if (rp.static_fields_off != 0 && !tc.static_verified) {
            tc.static_off = rp.static_fields_off;
        }
        if (rp.rva_bm_typeinfo && tc.cls_bm == 0 && logic_maps.base) {
            uint64_t p = 0;
            if (cli.Read<uint64_t>(logic_maps.base + rp.rva_bm_typeinfo, p) && IsValidPtr(p)) tc.cls_bm = byte_mem::Client::UntagUserPtr(p);
        }
        if (rp.rva_lbm_typeinfo && tc.cls_lbm == 0 && logic_maps.base) {
            uint64_t p = 0;
            if (cli.Read<uint64_t>(logic_maps.base + rp.rva_lbm_typeinfo, p) && IsValidPtr(p)) tc.cls_lbm = byte_mem::Client::UntagUserPtr(p);
        }
        if (rp.rva_cam_typeinfo && tc.cls_sbc == 0 && logic_maps.base) {
            uint64_t p = 0;
            if (cli.Read<uint64_t>(logic_maps.base + rp.rva_cam_typeinfo, p) && IsValidPtr(p)) tc.cls_sbc = byte_mem::Client::UntagUserPtr(p);
        }

        if ((tc.cls_bm == 0 || tc.cls_lbm == 0 || tc.cls_sbc == 0 || tc.cls_sysdata == 0 || g_ncam.cls_uicam == 0) &&
            (!tc.scan_attempted || std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - tc.last_scan_tp).count() >= 2000)) {
            tc.scan_attempted = true;
            tc.last_scan_tp = loop_start;
            if (logic_maps.base) ScanMlbbSplitMetadata(cli, logic_maps.base, tc);
        }

        // Read live BattleManager / LogicBattleManager / ShowBattleCamera instances (ONLY what active features need!)
        const bool need_lbm = cfg.retri_enabled || cfg.ling_enabled || want_bots || want_room ||
                              (cfg.esp_enabled && cfg.esp_cooldowns) ||
                              (cfg.menu_open && (cfg.active_page == 0 || cfg.active_page == 2 || cfg.active_page == 3 || cfg.active_page == 4 || cfg.active_page == 5)) ||
                              dump_req;
        const bool need_sbc = cfg.esp_enabled || cfg.ling_enabled || dump_req;

        uint64_t bm = 0, lbm = 0, sbc = 0;
        ReadStaticSingleton(cli, tc.cls_bm, tc.static_off, tc.static_verified, mlbb::BattleManager::kStaticInstance, bm, true);
        if (need_lbm) ReadStaticSingleton(cli, tc.cls_lbm, tc.static_off, tc.static_verified, mlbb::LogicBattleManager::kStaticInstance, lbm, false);
        if (need_sbc) ReadStaticSingleton(cli, tc.cls_sbc, tc.static_off, tc.static_verified, mlbb::ShowBattleCamera::kStaticInstance, sbc, false);
        ws.bm_inst = bm;
        ws.lbm_inst = lbm;
        ws.sbc_inst = sbc;

        if (!IsValidPtr(bm)) {
            ws.status_diag = (tc.cls_bm == 0) ? "SCAN TYPEINFO" : "LOBBY / DRAFT";
            cam_state.valid = false;
            g_ncam.ResetMatch();
            reset_match_caches();
            bot_rt.ResetAll();
            g_eng.live_native_cam.store(0ULL, std::memory_order_release);
            g_eng.live_mat_off.store(0ULL, std::memory_order_relaxed);
            if (want_room) {
                const bool force_r = g_eng.room_refresh_req.exchange(false, std::memory_order_acq_rel);
                if (force_r || std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_room_poll_tp).count() >= 800) {
                    last_room_poll_tp = loop_start;
                    cached_room = ReadExternalRoomInfo(cli, tc, 0ULL, lbm, 1);
                }
                ws.room = cached_room;
                if (ws.room.has_room) ws.status_diag = "DRAFT / LOADING";
            }
            if (g_eng.dump_debug_req.exchange(false, std::memory_order_acq_rel)) {
                DumpMlbbDiagnostics(cli, ws, tc, logic_maps, csharp_maps, unity_maps);
            }
            { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(ws); }
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
            continue;
        }

        if (bm != cached_match_bm) {
            reset_match_caches();
            cached_match_bm = bm;
        }

        ws.in_battle = true;
        ws.status_diag = "IN MATCH";

        // 1. Local Player + Camp + Level + Spell ID + Position (Hero ID cached once per match!)
        uint64_t local_player = 0;
        cli.Read<uint64_t>(bm + mlbb::BattleManager::kLocalPlayerShow, local_player);
        local_player = byte_mem::Client::UntagUserPtr(local_player);

        const bool need_retri_info = cfg.retri_enabled ||
                                     (cfg.menu_open && (cfg.active_page == 0 || cfg.active_page == 3)) ||
                                     dump_req;
        const bool need_ling       = cfg.ling_enabled || (cfg.menu_open && cfg.active_page == 2) || dump_req;

        if (IsValidPtr(local_player)) {
            ws.self_show_ptr = local_player;
            cli.Read<int32_t>(local_player + mlbb::ShowEntity::kEntityCampType, ws.local_camp);
            if (need_retri_info) {
                cli.Read<int32_t>(local_player + mlbb::ShowPlayer::kSummonSkillId, ws.self_spell_id);
                ws.has_retri_spell = IsRetributionSpellId(ws.self_spell_id);
                cli.Read<int32_t>(local_player + mlbb::ShowEntity::kLevel, ws.self_level);
            }
            if ((need_ling || dump_req) && cached_self_hero_id == 0) {
                cli.Read<int32_t>(local_player + mlbb::ShowPlayer::kOriginHeroId, cached_self_hero_id);
            }
            bool self_dead = true;
            cli.Read<bool>(local_player + mlbb::ShowEntity::kDeath, self_dead);
            if (ReadSmoothEntityPos(cli, local_player, ws.self_pos)) {
                ws.has_self = !self_dead;
            }
        }
        ws.self_hero_id    = cached_self_hero_id;
        ws.is_ling_hero    = (cached_self_hero_id == 84);
        ws.ling_dash_count = g_eng.ling_dash_total.load(std::memory_order_relaxed);
        if (cached_self_hero_id > 0) ws.self_hero_name = FormatHeroName(static_cast<uint32_t>(cached_self_hero_id));

        // 1b. External Room Info refresh (throttled every 900ms when Room tab open or Mini Badge ON)
        if (want_room) {
            const bool force_r = g_eng.room_refresh_req.exchange(false, std::memory_order_acq_rel);
            if (force_r || !cached_room.has_room ||
                std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_room_poll_tp).count() >= 900) {
                last_room_poll_tp = loop_start;
                cached_room = ReadExternalRoomInfo(cli, tc, bm, lbm, ws.local_camp);
            }
            ws.room = cached_room;
        }

        // 2. 100% Automatic Exact Retribution Damage (LogicPlayer::kHuntDamageCache -> live match-time formula)
        if (need_retri_info) {
            int retri_dmg = 0;
            if (IsValidPtr(lbm)) {
                uint32_t frame_ms = 0;
                if (cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(lbm) + 0x13CULL, frame_ms) && frame_ms <= 7200000U) {
                    const uint32_t mins = std::min<uint32_t>(frame_ms / 60000U, 15U);
                    ws.time_formula_dmg = static_cast<int>(1000U + mins * 200U);
                }
                uint64_t self_logic = 0;
                if (cli.Read<uint64_t>(lbm + mlbb::LogicBattleManager::kRealSelfPlayer, self_logic) && IsValidPtr(self_logic)) {
                    uint32_t hcache = 0;
                    if (cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(self_logic) + mlbb::LogicPlayer::kHuntDamageCache, hcache) &&
                        hcache >= 400U && hcache <= 10000U) {
                        ws.hunt_cache_dmg = static_cast<int>(hcache);
                        retri_dmg = ws.hunt_cache_dmg;
                    }
                }
                // Live cross-check: if match minute just ticked over and kHuntDamageCache lags by 200, take the higher verified value;
                // if kHuntDamageCache hasn't populated yet (0), use exact match-time formula!
                if (retri_dmg == 0 && ws.time_formula_dmg >= 1000) {
                    retri_dmg = ws.time_formula_dmg;
                } else if (ws.time_formula_dmg > retri_dmg && (ws.time_formula_dmg - retri_dmg) <= 200) {
                    retri_dmg = ws.time_formula_dmg;
                }
            }
            if (retri_dmg <= 0) retri_dmg = 1000;
            ws.computed_retri_dmg = retri_dmg;
        }

        // 2b. Bot-Match-Only External Tools (Strictly locked OFF in PvP; skipped when all bot toggles OFF!)
        if (want_bots || (cfg.menu_open && cfg.active_page == 5) || dump_req) {
            UpdateExternalBotTools(cli, lbm, local_player, cfg, rp, bot_rt, ws);
        }

        // 3. 45-Degree Fountain-Basis Minimap Projection — ONLY read once per match when Radar or Diag is active!
        if ((cfg.radar_enabled || dump_req) && !cached_has_fountain) {
            uint64_t fA = 0, fB = 0;
            cli.Read<uint64_t>(bm + mlbb::BattleManager::kCampAFountain, fA);
            cli.Read<uint64_t>(bm + mlbb::BattleManager::kCampBFountain, fB);
            fA = byte_mem::Client::UntagUserPtr(fA);
            fB = byte_mem::Client::UntagUserPtr(fB);
            if (IsValidPtr(fA) && IsValidPtr(fB)) {
                byte_mem::Vec3 pA{}, pB{};
                if (cli.Read(fA + mlbb::ShowEntity::kCachePosition, pA) &&
                    cli.Read(fB + mlbb::ShowEntity::kCachePosition, pB)) {
                    const byte_mem::Vec3 pAlly  = (ws.local_camp == 2) ? pB : pA;
                    const byte_mem::Vec3 pEnemy = (ws.local_camp == 2) ? pA : pB;
                    const float dx = pEnemy.x - pAlly.x;
                    const float dz = pEnemy.z - pAlly.z;
                    const float dist = std::sqrt(dx * dx + dz * dz);
                    if (dist > 20.0f && dist < 400.0f) {
                        fCx = 0.5f * (pAlly.x + pEnemy.x);
                        fCz = 0.5f * (pAlly.z + pEnemy.z);
                        fUx = dx / dist; fUz = dz / dist;
                        fNx = -fUz;      fNz = fUx;
                        fHalfL = 0.5f * dist;
                        cached_has_fountain = true;
                    }
                }
            }
        }

        const float zoom = std::clamp(cfg.radar_map_zoom, 0.60f, 1.60f);
        const float kScale = 0.465f * zoom;
        const float bSign = cfg.radar_flip_axis ? -1.0f : 1.0f;

        auto world_to_uv = [&](const byte_mem::Vec3& wp, float& out_u, float& out_v) {
            if (cached_has_fountain) {
                const float rx = wp.x - fCx;
                const float rz = wp.z - fCz;
                const float a  = (rx * fUx + rz * fUz) / fHalfL;
                const float b  = ((rx * fNx + rz * fNz) / fHalfL) * bSign;
                out_u = std::clamp(0.5f + kScale * (a - b), 0.01f, 0.99f);
                out_v = std::clamp(0.5f + kScale * (a + b), 0.01f, 0.99f);
                return;
            }
            float a = wp.x / 55.0f;
            float b = (wp.z / 55.0f) * bSign;
            if (ws.local_camp == 2) { a = -a; b = -b; }
            out_u = std::clamp(0.5f + kScale * (a - b), 0.01f, 0.99f);
            out_v = std::clamp(0.5f + kScale * (a + b), 0.01f, 0.99f);
        };

        if ((cfg.radar_enabled || dump_req) && ws.has_self) {
            world_to_uv(ws.self_pos, ws.self_radar_u, ws.self_radar_v);
        }

        // 4. 3D Unity Camera Matrix Refresh / Auto-Probe — ZERO work when ESP is OFF!
        const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
        const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
        if ((cfg.esp_enabled || cfg.ling_enabled) && ws.has_self) {
            // Do NOT hash `lbm` (conditionally read) — prevents wiping g_vel_tracks & camera rescans!
            const uint64_t session_sig =
                (static_cast<uint64_t>(static_cast<uint32_t>(cli.TargetPid())) << 32) ^
                (byte_mem::Client::UntagUserPtr(bm) * 1315423911ULL) ^
                byte_mem::Client::UntagUserPtr(local_player);
            if (g_eng.last_cam_session_sig != session_sig) {
                g_eng.last_cam_session_sig = session_sig;
                cam_state.valid = false;
                g_ncam.ResetMatch();
                g_eng.live_native_cam.store(0ULL, std::memory_order_release);
                g_eng.live_mat_off.store(0ULL, std::memory_order_relaxed);
                ++g_eng.cam_rescan_count;
            }
            if (cam_state.valid && IsValidPtr(cam_state.native_cam)) {
                uint64_t vt_chk = 0;
                const bool vt_ok = (!IsValidPtr(g_ncam.cam_vt)) ||
                    (cli.Read<uint64_t>(cam_state.native_cam, vt_chk) &&
                     byte_mem::Client::UntagUserPtr(vt_chk) == g_ncam.cam_vt);
                Mat4 fresh{};
                if (vt_ok && ReadFreshUnityVp(cli, cam_state.native_cam, cam_state.mat_off, cam_state.row_major, fresh)) {
                    cam_state.vp = fresh;
                    g_eng.live_native_cam.store(cam_state.native_cam, std::memory_order_release);
                    g_eng.live_mat_off.store(cam_state.mat_off, std::memory_order_relaxed);
                    g_eng.live_mat_row_major.store(cam_state.row_major, std::memory_order_relaxed);
                } else {
                    cam_state.valid = false;
                    g_eng.live_native_cam.store(0ULL, std::memory_order_release);
                    g_eng.live_mat_off.store(0ULL, std::memory_order_relaxed);
                }
            }
            if (!cam_state.valid && IsValidPtr(sbc) &&
                std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_cam_probe_tp).count() >= 750) {
                last_cam_probe_tp = loop_start;
                if (TryFindCameraFromShowBattleCamera(cli, sbc, ws.self_pos, sw, sh, rp, cam_state)) {
                    g_eng.live_native_cam.store(cam_state.native_cam, std::memory_order_release);
                    g_eng.live_mat_off.store(cam_state.mat_off, std::memory_order_relaxed);
                    g_eng.live_mat_row_major.store(cam_state.row_major, std::memory_order_relaxed);
                }
            }
            ws.cam = cam_state;
            if (cam_state.valid) {
                char cb[48];
                std::snprintf(cb, sizeof(cb), "LOCK +0x%llX(%s)",
                              static_cast<unsigned long long>(cam_state.mat_off),
                              cam_state.row_major ? "RM" : "CM");
                ws.cam_diag = cb;
            } else {
                bool sbc_ok = false;
                {
                    const float sw_n = static_cast<float>(std::max(1, g_eng.screen_w.load(std::memory_order_relaxed)));
                    const float sh_n = static_cast<float>(std::max(1, g_eng.screen_h.load(std::memory_order_relaxed)));
                    if (ScanScudoForNativeBattleCam(cli, tc, unity_maps.base, ws.has_self, ws.self_pos, sw_n, sh_n, cam_state)) {
                        ws.cam = cam_state;
                        g_eng.live_native_cam.store(cam_state.native_cam, std::memory_order_release);
                        g_eng.live_mat_off.store(cam_state.mat_off, std::memory_order_relaxed);
                        g_eng.live_mat_row_major.store(cam_state.row_major, std::memory_order_relaxed);
                        char ncb[64];
                        std::snprintf(ncb, sizeof(ncb), "NAT %s +0x%X(%s)",
                                      g_ncam.go_name.empty() ? "3DCAM" : g_ncam.go_name.c_str(),
                                      static_cast<unsigned int>(cam_state.mat_off), cam_state.row_major ? "RM" : "CM");
                        ws.cam_diag = ncb;
                        sbc_ok = true;
                    }
                }
                uint64_t sbc_sf = 0;
                if (!sbc_ok && IsValidPtr(tc.cls_sbc) && ws.has_self &&
                    cli.Read<uint64_t>(tc.cls_sbc + tc.static_off, sbc_sf) && IsValidPtr(sbc_sf)) {
                    sbc_sf = byte_mem::Client::UntagUserPtr(sbc_sf);
                    byte_mem::Vec3 coff{}; float cq[4] = {}; int32_t cfov = 30;
                    if (cli.Read(sbc_sf + 0x10ULL, coff) && cli.ReadRaw(sbc_sf + 0x58ULL, cq, sizeof(cq))) {
                        cli.Read<int32_t>(sbc_sf + 0x8CULL, cfov);
                        const float qn = cq[0]*cq[0] + cq[1]*cq[1] + cq[2]*cq[2] + cq[3]*cq[3];
                        const bool sbc_ok_vals =
                            std::isfinite(coff.x) && std::isfinite(coff.y) && std::isfinite(coff.z) &&
                            std::isfinite(qn) && qn > 0.5f && qn < 1.5f;
                        if (!sbc_ok_vals) ++g_eng.fallback_reject_count;
                        if (sbc_ok_vals) {
                            const float iq = 1.0f / std::sqrt(qn);
                            const float qx = cq[0]*iq, qy = cq[1]*iq, qz = cq[2]*iq, qw = cq[3]*iq;
                            auto qr = [&](float vx, float vy, float vz) -> byte_mem::Vec3 {
                                const float tx = 2.0f*(qy*vz - qz*vy), ty = 2.0f*(qz*vx - qx*vz), tz = 2.0f*(qx*vy - qy*vx);
                                return byte_mem::Vec3{ vx + qw*tx + (qy*tz - qz*ty), vy + qw*ty + (qz*tx - qx*tz), vz + qw*tz + (qx*ty - qy*tx) };
                            };
                            const byte_mem::Vec3 rt = qr(1,0,0), up = qr(0,1,0), fw = qr(0,0,1);
                            const byte_mem::Vec3 cp{ ws.self_pos.x - coff.x, ws.self_pos.y - coff.y, ws.self_pos.z - coff.z };
                            const float sw_f = static_cast<float>(std::max(1, g_eng.screen_w.load(std::memory_order_relaxed)));
                            const float sh_f = static_cast<float>(std::max(1, g_eng.screen_h.load(std::memory_order_relaxed)));
                            const float fov_f = (cfov >= 15 && cfov <= 90) ? static_cast<float>(cfov) : 30.0f;
                            const float fy = 1.0f / std::tan(fov_f * 0.5f * 3.1415926535f / 180.0f);
                            const float fx = fy / std::max(0.5f, sw_f / sh_f);
                            auto dot = [](const byte_mem::Vec3& a, const byte_mem::Vec3& b){ return a.x*b.x + a.y*b.y + a.z*b.z; };
                            Mat4 m{};
                            m.m[0]=rt.x*fx; m.m[1]=rt.y*fx; m.m[2]=rt.z*fx;  m.m[3]=-dot(cp,rt)*fx;
                            m.m[4]=up.x*fy; m.m[5]=up.y*fy; m.m[6]=up.z*fy;  m.m[7]=-dot(cp,up)*fy;
                            m.m[8]=fw.x;    m.m[9]=fw.y;    m.m[10]=fw.z;    m.m[11]=-dot(cp,fw);
                            m.m[12]=fw.x;   m.m[13]=fw.y;   m.m[14]=fw.z;    m.m[15]=-dot(cp,fw);
                            CameraState fb{}; fb.vp = m; fb.row_major = true; fb.native_cam = 0ULL;
                            fb.mat_off = 0x10U; fb.valid = true;
                            cam_state.valid = false;
                            ws.cam = fb; ws.cam_diag = "SBC FALLBACK"; sbc_ok = true;
                        }
                    }
                }
                if (!sbc_ok) ws.cam_diag = IsValidPtr(sbc) ? "PROBING CAM" : "NO SBC";
            }
        } else {
            if (cam_state.valid) {
                cam_state.valid = false;
                g_eng.live_native_cam.store(0ULL, std::memory_order_release);
                g_eng.live_mat_off.store(0ULL, std::memory_order_relaxed);
            }
            ws.cam = CameraState{};
            ws.cam_diag = "OFF";
        }

        const bool need_any_cd = cfg.retri_enabled || need_ling || (cfg.esp_enabled && cfg.esp_cooldowns);
        uint32_t live_frame_ms = 0;
        if (need_any_cd && IsValidPtr(lbm)) {
            cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(lbm) + 0x13CULL, live_frame_ms);
        }
        const int64_t track_now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start.time_since_epoch()).count();
        const HeroCooldowns self_cds = ((cfg.retri_enabled || need_ling) && IsValidPtr(local_player) && live_frame_ms > 0U)
            ? ReadHeroCooldowns(cli, local_player, ws.self_spell_id, live_frame_ms) : HeroCooldowns{};
        const bool self_retri_ready = (!self_cds.valid || self_cds.spell_sec <= 0.05f);
        float logic_s2_sec = self_cds.valid ? self_cds.s2_sec : 0.0f;
        const bool has_logic_s2 = (need_ling && live_frame_ms > 0U && ReadLogicLingS2Cd(cli, lbm, live_frame_ms, logic_s2_sec));
        ws.ling_s2_cd    = has_logic_s2 ? logic_s2_sec : (self_cds.valid ? self_cds.s2_sec : 0.0f);
        ws.ling_ult_cd   = self_cds.valid ? self_cds.ult_sec : 0.0f;
        ws.ling_s2_ready = has_logic_s2 ? (logic_s2_sec <= 0.06f) : (!self_cds.valid || self_cds.s2_sec <= 0.08f);

        // 5. Read Enemy Heroes — ONLY when an enemy-using feature is actually ON!
        const bool need_enemies_esp = cfg.esp_enabled && (cfg.esp_enemy_callout || cfg.esp_snaplines ||
                                      cfg.esp_offscreen || cfg.esp_360_ring || cfg.esp_cooldowns);
        const bool need_enemies_retri = cfg.retri_enabled && (cfg.retri_enemy_only || cfg.retri_contest_hud || cfg.retri_sniper_mode || cfg.retri_contest_lead);
        const bool need_enemies = need_enemies_esp || cfg.ling_enabled || cfg.radar_enabled || need_enemies_retri || dump_req;
        if (need_enemies) {
            uint64_t plist_ptr = 0;
            if (cli.Read<uint64_t>(bm + mlbb::BattleManager::kShowPlayers, plist_ptr)) {
                ReadMonoPointerList(cli, plist_ptr, player_ptrs, 32);
                ws.enemies.reserve(player_ptrs.size());
                const bool want_enemy_cd = ((cfg.esp_enabled && cfg.esp_cooldowns) || (cfg.retri_enabled && (cfg.retri_contest_hud || cfg.retri_sniper_mode))) && live_frame_ms > 0U;

                for (uint64_t hero : player_ptrs) {
                    if (!IsValidPtr(hero) || hero == local_player) continue;
                    bool dead = true;
                    if (!cli.Read<bool>(hero + mlbb::ShowEntity::kDeath, dead) || dead) continue;
                    int32_t camp = 0;
                    cli.Read<int32_t>(hero + mlbb::ShowEntity::kEntityCampType, camp);
                    if (ws.local_camp != 0 && camp == ws.local_camp) continue;

                    int32_t hp = 0, hp_max = 1;
                    if (!cli.Read<int32_t>(hero + mlbb::ShowEntity::kHp, hp) || hp <= 0) continue;
                    if (!cli.Read<int32_t>(hero + mlbb::ShowEntity::kHpMax, hp_max) || hp_max <= 0) continue;

                    byte_mem::Vec3 pos{};
                    if (!ReadSmoothEntityPos(cli, hero, pos)) continue;

                    EnemySnap es{};
                    es.hero_ptr = hero;
                    es.hp = hp;
                    es.hp_max = hp_max;
                    es.hp_pct = std::clamp(static_cast<float>(hp) / static_cast<float>(hp_max), 0.0f, 1.0f);
                    es.world_pos = pos;
                    es.dist_m = ws.has_self ? DistXZ(ws.self_pos, pos) : 0.0f;
                    if (cfg.radar_enabled || dump_req) world_to_uv(pos, es.radar_u, es.radar_v);

                    // Cached hero name + spell ID (read ONCE per match per hero!)
                    auto it_m = enemy_meta_cache.find(hero);
                    if (it_m == enemy_meta_cache.end() || it_m->second.name == "Enemy") {
                        CachedEnemyMeta cm{};
                        uint64_t hname_p = 0;
                        if (cli.Read<uint64_t>(hero + mlbb::ShowPlayer::kHeroName, hname_p)) {
                            cm.name = ReadMonoString(cli, hname_p, 24);
                        }
                        if (cm.name.empty()) {
                            int32_t ehid = 0;
                            if (cli.Read<int32_t>(hero + mlbb::ShowPlayer::kOriginHeroId, ehid) && ehid > 0) {
                                const char* hnm = LookupHeroNameById(static_cast<uint32_t>(ehid));
                                if (hnm) cm.name = hnm;
                            }
                        }
                        if (cm.name.empty()) cm.name = "Enemy";
                        int k = 0;
                        for (size_t i = 0; i < cm.name.size() && k < 3; ++i) {
                            const unsigned char ch = static_cast<unsigned char>(cm.name[i]);
                            if (std::isalnum(ch)) cm.short_tag[k++] = static_cast<char>(ch);
                        }
                        if (k > 0) cm.short_tag[k] = '\0';
                        cli.Read<int32_t>(hero + mlbb::ShowPlayer::kSummonSkillId, cm.spell_id);
                        enemy_meta_cache[hero] = std::move(cm);
                        it_m = enemy_meta_cache.find(hero);
                    }
                    es.name = it_m->second.name;
                    std::memcpy(es.short_tag, it_m->second.short_tag, 4);
                    es.spell_id = it_m->second.spell_id;
                    es.has_retri = IsRetributionSpellId(es.spell_id);

                    // Enemy cooldowns: 33Hz (30ms) during active Retri contest to catch enemy S2/Ult casts live; 10Hz (100ms) otherwise!
                    if (want_enemy_cd) {
                        const int64_t cd_period = (cfg.retri_enabled && es.dist_m <= cfg.retri_enemy_radius + 4.0f) ? 30 : 100;
                        auto& cdc = enemy_cd_cache[hero];
                        if (cdc.last_ms == 0 || (track_now_ms - cdc.last_ms) >= cd_period) {
                            cdc.cd = ReadHeroCooldowns(cli, hero, es.spell_id, live_frame_ms);
                            cdc.last_ms = track_now_ms;
                        }
                        es.cd_s1 = cdc.cd.s1_sec; es.cd_s2 = cdc.cd.s2_sec;
                        es.cd_ult = cdc.cd.ult_sec; es.cd_spell = cdc.cd.spell_sec;
                        es.has_cd = cdc.cd.valid;

                        // Detect enemy jungler/stealer JUST casting S2 or Ult near objective -> arm 1000Hz Counter-Snipe!
                        if (cfg.retri_enabled && es.has_cd && es.dist_m <= cfg.retri_enemy_radius + 3.0f &&
                            (es.has_retri || IsHighBurstStealerName(es.name))) {
                            auto& pcd = enemy_prev_cd[hero];
                            const bool s2_rdy  = (es.cd_s2  <= 0.1f);
                            const bool ult_rdy = (es.cd_ult <= 0.1f);
                            if (pcd.init && ((pcd.s2_was_rdy && !s2_rdy && es.cd_s2 >= 1.5f) ||
                                             (pcd.ult_was_rdy && !ult_rdy && es.cd_ult >= 3.0f))) {
                                enemy_cast_until_tp = loop_start + std::chrono::milliseconds(1300);
                            }
                            pcd.s2_was_rdy  = s2_rdy;
                            pcd.ult_was_rdy = ult_rdy;
                            pcd.init = true;
                        }
                    }
                    ws.enemies.push_back(std::move(es));
                }
            }
        }

        // 6. Read Jungle Monsters + Fixed Lord/Wanderer Filter + 1000Hz Counter-Skill Sniper Auto-Retri
        bool retri_hot_zone = false;
        const bool enemy_cast_hot = (loop_start < enemy_cast_until_tp);
        ws.retri_enemy_casted = enemy_cast_hot;

        const bool need_monsters = cfg.retri_enabled || cfg.ling_enabled || (cfg.esp_enabled && cfg.esp_jungle_callout) ||
                                   (cfg.radar_enabled && cfg.radar_show_minions) || dump_req;
        if (!cfg.retri_enabled) {
            if (!g_mob_dps.empty()) g_mob_dps.clear();
            sniper_mob_ptr = 0;
            pending_mob_ptr = 0;
        }
        if (need_monsters) {
            uint64_t mlist_ptr = 0;
            if (cli.Read<uint64_t>(bm + mlbb::BattleManager::kShowMonsters, mlist_ptr)) {
                ReadMonoPointerList(cli, mlist_ptr, monster_ptrs, 160);
                ws.total_mobs_list = static_cast<int>(monster_ptrs.size());

                uint64_t best_retri_mob  = 0;
                int      best_prio       = -1;
                int32_t  best_hp         = 0;
                std::string best_name;

                uint64_t best_sniper_mob = 0;
                int      best_sniper_pri = -1;
                int32_t  best_sniper_wt  = 0;
                int32_t  best_sniper_lead = 0;
                bool     best_sniper_contest = false;
                std::string best_sniper_name;

                for (uint64_t mob : monster_ptrs) {
                    if (!IsValidPtr(mob)) continue;

                    // Cache ONLY static immutable flags (NEVER cache kDontBeAtk or kOwner -> fixes Lord spawn animation!)
                    auto it_mm = mob_meta_cache.find(mob);
                    if (it_mm == mob_meta_cache.end()) {
                        CachedMobMeta mm{};
                        mm.checked = true;
                        cli.Read<bool>(mob + mlbb::ShowEntity::kIsSoldier, mm.is_soldier);
                        cli.Read<bool>(mob + mlbb::ShowEntity::kIsBoss,    mm.is_boss);
                        cli.Read<int32_t>(mob + mlbb::ShowEntity::kEntityCampType, mm.camp);
                        int32_t tmp_wt = 0;
                        bool flg[7] = {};
                        cli.Read<bool>(mob + mlbb::ShowEntity::kIsBuilding,      flg[0]);
                        cli.Read<bool>(mob + mlbb::ShowEntity::kIsTower,         flg[1]);
                        cli.Read<bool>(mob + mlbb::ShowEntity::kIsMainTower,     flg[2]);
                        cli.Read<bool>(mob + mlbb::ShowEntity::kIsSoldier,       flg[3]);
                        cli.Read<bool>(mob + mlbb::ShowEntity::kIsCatapult,      flg[4]);
                        cli.Read<bool>(mob + mlbb::ShowEntity::kIsSummons,       flg[5]);
                        cli.Read<bool>(mob + mlbb::ShowEntity::kIsPlayerSummons, flg[6]);
                        bool bad = false;
                        for (int k = 0; k < 7; ++k) if (flg[k]) { bad = true; break; }
                        bool is_wild = false, is_small = false;
                        if (!bad) {
                            cli.Read<bool>(mob + mlbb::ShowEntity::kIsWildMonster, is_wild);
                            cli.Read<bool>(mob + mlbb::ShowEntity::kIsSmallBoss,   is_small);
                            if (!is_wild && !mm.is_boss && !is_small) bad = true;
                        }
                        if (!bad) {
                            cli.Read<int32_t>(mob + mlbb::ShowWildMonster::kWildType, tmp_wt);
                            // Allow is_boss even if evolved Lord uses a non-standard WildType!
                            if (!mm.is_boss && (tmp_wt < 0 || tmp_wt > 5)) bad = true;
                            if (mm.is_boss && (tmp_wt <= 0 || tmp_wt > 10)) tmp_wt = static_cast<int32_t>(mlbb::WildType::LINGZHU);
                        }
                        if (!bad) {
                            uint64_t cfg_ptr = 0;
                            if (cli.Read<uint64_t>(mob + mlbb::ShowMonster::kConfig, cfg_ptr) && IsValidPtr(cfg_ptr)) {
                                int32_t is_perf = 0;
                                if (cli.Read<int32_t>(byte_mem::Client::UntagUserPtr(cfg_ptr) + mlbb::MonsterConfig::kIsPerformance, is_perf) &&
                                    is_perf != 0) bad = true;
                            }
                        }
                        mm.is_jungle = !bad;
                        mm.wild_type = tmp_wt;
                        if (mm.is_jungle) mm.name = GetMonsterDisplayName(cli, mob, tmp_wt);
                        it_mm = mob_meta_cache.emplace(mob, std::move(mm)).first;
                    }
                    const auto& mm = it_mm->second;

                    const bool want_rad_dot = cfg.radar_enabled && cfg.radar_show_minions &&
                                              (mm.is_soldier || mm.is_boss || mm.wild_type == 3 || mm.wild_type == 4);
                    if (!mm.is_jungle && !want_rad_dot) continue;

                    bool dead = true;
                    int32_t hp = 0;
                    if (!cli.Read<bool>(mob + mlbb::ShowEntity::kDeath, dead) || dead) continue;
                    if (!cli.Read<int32_t>(mob + mlbb::ShowEntity::kHp, hp) || hp <= 0) continue;

                    byte_mem::Vec3 mpos{};
                    if (!cli.Read(mob + mlbb::ShowEntity::kCachePosition, mpos) ||
                        !std::isfinite(mpos.x) || !std::isfinite(mpos.z)) continue;

                    if (want_rad_dot) {
                        if (mm.is_soldier) {
                            if (ws.local_camp == 0 || mm.camp != ws.local_camp) {
                                RadarDotSnap rd{};
                                world_to_uv(mpos, rd.u, rd.v);
                                rd.is_boss = false;
                                ws.radar_dots.push_back(rd);
                            }
                        } else {
                            RadarDotSnap rd{};
                            world_to_uv(mpos, rd.u, rd.v);
                            rd.is_boss = true;
                            ws.radar_dots.push_back(rd);
                        }
                    }

                    if (!mm.is_jungle) continue;

                    // ALWAYS check dynamic kDontBeAtk & kOwner live (so Lord works immediately once emerging ends!)
                    bool dont_atk = false;
                    uint64_t owner = 0;
                    if (cli.Read<bool>(mob + mlbb::ShowEntity::kDontBeAtk, dont_atk) && dont_atk) continue;
                    if (cli.Read<uint64_t>(mob + mlbb::ShowEntity::kOwner, owner) && owner != 0ULL) continue;

                    int32_t hp_max = 1;
                    if (!cli.Read<int32_t>(mob + mlbb::ShowEntity::kHpMax, hp_max) || hp_max <= 0) continue;
                    ws.wild_mobs_visible++;

                    const int32_t wt = mm.wild_type;
                    const float dist = ws.has_self ? DistXZ(ws.self_pos, mpos) : 99.0f;
                    if (dist < ws.nearest_mob_dist) {
                        ws.nearest_mob_dist = dist;
                        ws.nearest_mob_hp   = hp;
                    }

                    const bool is_lord     = (wt == 4 || mm.is_boss);
                    const bool is_turtle   = (wt == 3);
                    const bool is_major    = (is_lord || is_turtle || wt == 1 || wt == 2);
                    const bool is_wanderer = IsWandererOrCrabMonster(wt, mm.name);
                    // Lord & Turtle have large model radii -> add hitbox allowance so center-to-center DistXZ never misses Lord!
                    const float eff_range  = cfg.retri_max_range + (is_lord ? 1.6f : (is_turtle ? 0.8f : 0.0f));
                    const bool in_range    = (dist <= eff_range);
                    const bool retri_eligible = (!cfg.retri_boss_only || is_major) &&
                                                (!cfg.retri_skip_wanderer || !is_wanderer);

                    // Enemy Contest Intelligence + Optional Contest-ONLY Ping Lead (NEVER fires early when solo!)
                    float mob_dps = 0.0f;
                    int32_t mob_drop = 0;
                    int32_t lead_margin = 0;
                    bool any_enemy_near = false;
                    bool stealer_near   = false;

                    if (cfg.retri_enabled && retri_eligible && dist <= eff_range + 6.0f) {
                        UpdateMobDpsTrack(mob, hp, track_now_ms, mob_dps, mob_drop);
                        ws.retri_live_dps = std::max(ws.retri_live_dps, static_cast<int>(mob_dps));

                        for (const auto& en : ws.enemies) {
                            const float ed = DistXZ(en.world_pos, mpos);
                            const float sd = ws.has_self ? DistXZ(en.world_pos, ws.self_pos) : 99.0f;
                            if (ed <= cfg.retri_enemy_radius || sd <= cfg.retri_enemy_radius) {
                                any_enemy_near = true;
                                const int est_skill = EstimateEnemyStealSkillDmg(en.name);
                                const bool is_stealer = en.has_retri || (est_skill > 0);
                                if (is_stealer) stealer_near = true;
                                if (cfg.retri_contest_hud && is_major && (!ws.retri_contest_warn || is_stealer)) {
                                    ws.retri_contest_warn = true;
                                    const bool rt_rdy  = en.has_retri && (!en.has_cd || en.cd_spell <= 0.1f);
                                    const bool ult_rdy = !en.has_cd || en.cd_ult <= 0.1f;
                                    const bool s2_rdy  = !en.has_cd || en.cd_s2 <= 0.1f;
                                    ws.retri_contest_rdy = rt_rdy || (est_skill > 0 && (ult_rdy || s2_rdy));
                                    const int danger_hp = (rt_rdy ? ws.computed_retri_dmg : 0) +
                                                          ((s2_rdy || ult_rdy) ? est_skill : 0);
                                    char cbuf[112];
                                    if (enemy_cast_hot) {
                                        std::snprintf(cbuf, sizeof(cbuf), "ENEMY CAST! SNIPING %s (%d HP)", mm.name.c_str(), hp);
                                    } else if (danger_hp > 0) {
                                        std::snprintf(cbuf, sizeof(cbuf), "CONTEST: %s [%s %s] DANGER <%d",
                                                      en.name.c_str(),
                                                      en.has_retri ? (rt_rdy ? "RT:RDY" : "RT:CD") : (s2_rdy ? "S2:RDY" : "S2:CD"),
                                                      ult_rdy ? "U:RDY" : "U:CD", danger_hp);
                                    } else {
                                        std::snprintf(cbuf, sizeof(cbuf), "CONTEST: %s [RT:CD %s]",
                                                      en.name.c_str(), ult_rdy ? "U:RDY" : "U:CD");
                                    }
                                    ws.retri_contest_txt = cbuf;
                                }
                            }
                        }

                        // Contest-ONLY Ping Lead (strictly requires: opt-in toggle ON + real enemy contesting + active DPS!)
                        if (cfg.retri_contest_lead && any_enemy_near && mob_dps >= 400.0f) {
                            const float lead_sec = std::clamp(static_cast<float>(cfg.retri_ping_ms) * 0.001f, 0.0f, 0.16f);
                            const int32_t dps_lead = static_cast<int32_t>(std::lround(mob_dps * lead_sec));
                            lead_margin = std::clamp(dps_lead, 0, std::min(220, ws.computed_retri_dmg / 8));
                        }
                    }

                    const bool enemy_contest_ok = (!cfg.retri_enemy_only) || any_enemy_near;
                    const int32_t retri_thresh = ws.computed_retri_dmg + lead_margin;
                    const bool killable = (ws.computed_retri_dmg > 0 && hp > 0 && hp <= retri_thresh && in_range);

                    if (cfg.retri_enabled && retri_eligible && self_retri_ready && enemy_contest_ok &&
                        in_range && hp <= ws.computed_retri_dmg + 2800) {
                        retri_hot_zone = true;
                        const int spri = is_lord ? 100 : is_turtle ? 90 : (wt == 1 || wt == 2) ? 70 : 20;
                        if (spri > best_sniper_pri) {
                            best_sniper_pri = spri;
                            best_sniper_mob = mob;
                            best_sniper_wt  = wt;
                            best_sniper_name = mm.name;
                            best_sniper_lead = lead_margin;
                            best_sniper_contest = any_enemy_near || stealer_near;
                        }
                    }

                    if ((!cfg.esp_boss_only || is_major) && ((cfg.esp_enabled && cfg.esp_jungle_callout) || dump_req)) {
                        JungleSnap js{};
                        js.mob_ptr = mob;
                        js.name = mm.name;
                        js.hp = hp;
                        js.hp_max = hp_max;
                        js.hp_pct = std::clamp(static_cast<float>(hp) / static_cast<float>(hp_max), 0.0f, 1.0f);
                        js.wild_type = wt;
                        js.dist_m = dist;
                        js.in_range = in_range;
                        js.killable_now = killable && retri_eligible;
                        js.world_pos = mpos;
                        ws.jungles.push_back(std::move(js));
                    }

                    if (cfg.retri_enabled && retri_eligible && killable && self_retri_ready && enemy_contest_ok) {
                        const int prio = is_lord ? 100 : is_turtle ? 90 : (wt == 1 || wt == 2) ? 70 : 20;
                        if (prio > best_prio) {
                            best_prio = prio;
                            best_retri_mob = mob;
                            best_hp = hp;
                            best_name = mm.name;
                        }
                    }
                }

                // 6b. 1000Hz (1ms) Dedicated Sniper Lock Burst-Poll (catches Suyou S2 / Balmond Ult / Fredrinn Ult / Gusion S2 gap in <5ms!)
                sniper_mob_ptr  = best_sniper_mob;
                sniper_mob_wt   = best_sniper_wt;
                sniper_mob_name = best_sniper_name;
                ws.retri_sniper_lock = (cfg.retri_sniper_mode && sniper_mob_ptr != 0ULL && (best_sniper_contest || enemy_cast_hot || best_sniper_wt == 3 || best_sniper_wt == 4));

                if (cfg.retri_enabled && cfg.retri_sniper_mode && cfg.retri_uinput_tap &&
                    !cfg.retri_calib_drag && !cfg.menu_open && best_retri_mob == 0ULL &&
                    sniper_mob_ptr != 0ULL && self_retri_ready && ws.has_self && ws.computed_retri_dmg > 0) {
                    const int64_t since_tap0 = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_retri_tap_tp).count();
                    const int64_t min_cd0 = (sniper_mob_ptr == last_tap_mob_ptr && same_mob_retries < 3) ? 110 : 380;
                    if (since_tap0 >= min_cd0) {
                        const float eff_rng = cfg.retri_max_range + ((sniper_mob_wt == 4) ? 1.6f : (sniper_mob_wt == 3 ? 0.8f : 0.0f));
                        const int32_t s_thresh = ws.computed_retri_dmg + best_sniper_lead;
                        // Poll up to 14ms at 1ms cadence using a SINGLE 5-item atomic kernel BatchRead (~0.02ms each!)
                        const int max_burst_iters = (enemy_cast_hot || best_sniper_contest) ? 14 : 6;
                        for (int bi = 0; bi < max_burst_iters && g_eng.running.load(std::memory_order_relaxed); ++bi) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(1));
                            int32_t bhp = 0;
                            bool bdead = true, bnoatk = false;
                            byte_mem::Vec3 bmpos{}, bspos{};
                            std::vector<byte_batch_item> sb(5);
                            sb[0] = { sniper_mob_ptr + mlbb::ShowEntity::kHp,            reinterpret_cast<uint64_t>(&bhp),    sizeof(bhp),    0 };
                            sb[1] = { sniper_mob_ptr + mlbb::ShowEntity::kDeath,         reinterpret_cast<uint64_t>(&bdead),  sizeof(bdead),  0 };
                            sb[2] = { sniper_mob_ptr + mlbb::ShowEntity::kDontBeAtk,     reinterpret_cast<uint64_t>(&bnoatk), sizeof(bnoatk), 0 };
                            sb[3] = { sniper_mob_ptr + mlbb::ShowEntity::kCachePosition, reinterpret_cast<uint64_t>(&bmpos),  sizeof(bmpos),  0 };
                            sb[4] = { local_player   + mlbb::ShowEntity::kCachePosition, reinterpret_cast<uint64_t>(&bspos),  sizeof(bspos),  0 };
                            if (!cli.BatchRead(sb) || sb[0].status != 0 || bdead || bnoatk || bhp <= 0) break;
                            if (sb[3].status == 0 && sb[4].status == 0 && DistXZ(bspos, bmpos) > eff_rng) break;
                            if (bhp <= s_thresh) {
                                best_retri_mob = sniper_mob_ptr;
                                best_hp        = bhp;
                                best_name      = sniper_mob_name;
                                break;
                            }
                        }
                    }
                }

                // 6c. Fire External Auto-Retri (/dev/uinput Fast 3.5ms Release Tap OR Visual-Only RETRI!)
                if (cfg.retri_enabled && ws.has_self && best_retri_mob != 0ULL) {
                    ws.retri_alert_now  = true;
                    ws.retri_alert_name = best_name;
                    ws.retri_alert_hp   = best_hp;

                    const auto now_fire = std::chrono::steady_clock::now();
                    const int64_t since_tap = std::chrono::duration_cast<std::chrono::milliseconds>(now_fire - last_retri_tap_tp).count();
                    // Fast 110ms self-healing retry if tap was dropped/interrupted and Retri is STILL ready on the same mob!
                    const int64_t min_cd = (best_retri_mob == last_tap_mob_ptr && same_mob_retries < 3) ? 110 : 380;
                    if (cfg.retri_uinput_tap && !cfg.retri_calib_drag && !cfg.menu_open && since_tap >= min_cd) {
                        bool fire_now = true;
                        if (cfg.retri_humanize && best_retri_mob != last_tap_mob_ptr) {
                            if (pending_mob_ptr != best_retri_mob) {
                                pending_mob_ptr = best_retri_mob;
                                pending_delay_ms = 20 + (std::rand() % 36);
                                pending_since_tp = now_fire;
                                fire_now = false;
                            } else if (std::chrono::duration_cast<std::chrono::milliseconds>(now_fire - pending_since_tp).count() < pending_delay_ms) {
                                fire_now = false;
                            }
                        }
                        if (fire_now) {
                            pending_mob_ptr = 0;
                            last_retri_tap_tp = now_fire;
                            if (best_retri_mob == last_tap_mob_ptr) same_mob_retries++;
                            else { last_tap_mob_ptr = best_retri_mob; same_mob_retries = 1; }
                            if (tapper.TapScreenNormalized(cfg.retri_btn_x_norm, cfg.retri_btn_y_norm, !cfg.retri_humanize, 9)) {
                                total_tap_count++;
                                ws.retri_tap_count = total_tap_count;
                            }
                            ws.uinput_diag = tapper.Status();
                        }
                    }
                } else {
                    pending_mob_ptr = 0;
                    if (!self_retri_ready) { last_tap_mob_ptr = 0; same_mob_retries = 0; }
                }
            }
        }

        // 6d. Auto Ling Sword Engine (Tempest of Blades 4-Sword Auto-Dash — Memory + Ult Geo Fallback)
        bool ling_hot_zone = false;
        if (cfg.ling_enabled && ws.has_self) {
            const bool hero_ok = (!cfg.ling_only_ling) || ws.is_ling_hero || (cached_self_hero_id == 0);

            // Detect Ling Ult (S3) cast in BOTH Practice Mode No-CD (0 -> 3.0s) AND Normal/Ranked (0 -> 10..52s)!
            if (hero_ok && self_cds.valid) {
                const bool ult_rdy    = (self_cds.ult_sec <= 0.25f);
                const bool ult_jumped = (self_cds.ult_sec >= 1.8f) &&
                                        (ling_rt.ult_was_ready || (self_cds.ult_sec > ling_rt.prev_ult_sec + 1.5f));
                if (ling_rt.ult_inited && ult_jumped && (track_now_ms - ling_rt.ult_cast_ms) >= 900) {
                    ling_rt.ult_cast_ms = track_now_ms;
                    ling_rt.ult_pending_lnd = true;
                    ling_rt.ult_peak_snap = false; // Zero-stall hot path: never freeze the 250Hz reader thread during Ult!
                    ling_rt.ClearLive8451();
                    ling_rt.ClearLatched();
                    ling_rt.geo_active = false;
                    ling_rt.pending_geo_idx = -1;
                }
                ling_rt.ult_was_ready = ult_rdy;
                ling_rt.prev_ult_sec  = self_cds.ult_sec;
                ling_rt.ult_inited    = true;
            }
            (void)RunPeakUltSwordDiscovery; // Kept available for offline diag builds without stalling live Ults

            // Manual 1-tap SWORD trigger
            const bool trig_req = g_eng.ling_trigger_req.exchange(false, std::memory_order_acq_rel);
            const bool test_s2  = g_eng.ling_test_s2_req.exchange(false, std::memory_order_acq_rel);

            const byte_mem::Vec3 prev_self_p = ling_rt.has_prev_self ? ling_rt.prev_self_pos : ws.self_pos;

            // Detect & latch real swords from 8451 (LSkillComp+0x110), 8452 (LSkillComp+0x018), or persistent ShowSkill (+0x68)!
            if (hero_ok) {
                DetectLingSwords(cli, lbm, local_player, prev_self_p, ws.self_pos, ws.enemies, cfg, track_now_ms, ws.ling_s2_ready,
                                 ling_rt, ws.ling_swords, ws.ling_source_txt);
                // Only arm optional GEO fallback if 0 real blades appeared by Ult + delay + 650ms!
                const int64_t geo_arm_ms = static_cast<int64_t>(cfg.ling_ult_delay_ms) + 650;
                if (ling_rt.ult_pending_lnd && (track_now_ms - ling_rt.ult_cast_ms) >= geo_arm_ms) {
                    ling_rt.ult_pending_lnd = false;
                    ling_rt.dash_unlock_ms  = ling_rt.ult_cast_ms + cfg.ling_ult_delay_ms;
                    if (!ling_rt.latched_active && ws.ling_swords.empty() && cfg.ling_geo_fallback) {
                        ling_rt.SpawnGeoCross(ws.self_pos, cfg.ling_geo_radius, cfg.ling_geo_angle_deg,
                                              track_now_ms, track_now_ms);
                        DetectLingSwords(cli, lbm, local_player, prev_self_p, ws.self_pos, ws.enemies, cfg, track_now_ms, ws.ling_s2_ready,
                                         ling_rt, ws.ling_swords, ws.ling_source_txt);
                    }
                }
                if (trig_req && ws.ling_swords.empty() && cfg.ling_geo_fallback) {
                    ling_rt.SpawnGeoCross(ws.self_pos, cfg.ling_geo_radius, cfg.ling_geo_angle_deg,
                                          track_now_ms, track_now_ms);
                    DetectLingSwords(cli, lbm, local_player, prev_self_p, ws.self_pos, ws.enemies, cfg, track_now_ms, ws.ling_s2_ready,
                                     ling_rt, ws.ling_swords, ws.ling_source_txt);
                }
            } else {
                ws.ling_source_txt = "NOT LING";
            }

            ling_rt.UpdateSelfVelocity(ws.self_pos, track_now_ms);

            // Flight & brief slide-settle hold so each S2 dash lands cleanly before aiming the next blade!
            const bool in_flight_to_mem = (ling_rt.pending_latch_idx >= 0) ||
                                          (ling_rt.pickup_settle_until > 0 && track_now_ms < ling_rt.pickup_settle_until);

            // Run Exact Mini-Max 4-Sword Chain Planner to pick optimal first target & 4-step aim vector!
            const LingSwordSnap* target_sw = nullptr;
            float planned_dx = 0.0f, planned_dz = 0.0f;
            bool  have_planned_dir = false;
            if (!in_flight_to_mem && !ws.ling_swords.empty()) {
                int plan_idx = -1;
                int plan_ord[4] = {};
                int plan_len = 0;
                const int64_t since_dash_pre = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_ling_dash_tp).count();
                const float lead_t = (since_dash_pre >= 260) ? 0.060f : 0.0f;
                const byte_mem::Vec3 aim_from{ ws.self_pos.x + ling_rt.self_vx * lead_t,
                                               ws.self_pos.y,
                                               ws.self_pos.z + ling_rt.self_vz * lead_t };
                if (PlanOptimalLingChain(aim_from, ws.ling_swords, plan_idx, planned_dx, planned_dz, plan_ord, plan_len) &&
                    plan_idx >= 0 && plan_idx < static_cast<int>(ws.ling_swords.size())) {
                    // Reorder ws.ling_swords to display exact Mini-Max chain (#1->#2->#3->#4) on 3D ESP
                    if (plan_len == static_cast<int>(ws.ling_swords.size())) {
                        std::vector<LingSwordSnap> reord;
                        reord.reserve(ws.ling_swords.size());
                        for (int j = 0; j < plan_len; ++j) {
                            LingSwordSnap swc = ws.ling_swords[static_cast<size_t>(plan_ord[j])];
                            swc.order = j + 1;
                            reord.push_back(swc);
                        }
                        ws.ling_swords.swap(reord);
                        plan_idx = 0;
                    }
                    const auto& cand_sw = ws.ling_swords[static_cast<size_t>(plan_idx)];
                    if (cand_sw.from_mem || ling_rt.pending_geo_idx < 0) {
                        target_sw = &cand_sw;
                        have_planned_dir = true;
                    }
                }
            }
            if (ws.ling_swords.empty() && ling_rt.ult_pending_lnd) {
                ws.ling_source_txt = "ULT AIRBORNE";
                ling_hot_zone = true;
            }
            if (!ws.ling_swords.empty()) ling_hot_zone = true;

            const int64_t since_dash     = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_ling_dash_tp).count();
            const int     eff_dash_dly   = std::max(cfg.ling_dash_delay_ms, 140);
            const int64_t sw_age_ms      = (ling_rt.latched_at_ms > 0) ? (track_now_ms - ling_rt.latched_at_ms) : 0;
            const bool ring_dragging     = g_eng.calib_ring_dragging.load(std::memory_order_relaxed);
            const bool cast_busy         = g_eng.ling_cast_busy.load(std::memory_order_acquire);
            const bool s2_override_on    = (!has_logic_s2) && (ling_rt.s2_reset_override_until > 0 && track_now_ms < ling_rt.s2_reset_override_until);
            const bool s2_ready_eff      = ws.ling_s2_ready || s2_override_on;
            // Wait 90ms after latching so Ling finishes Ult slam recovery (prevents Dash #1 being eaten!)
            const bool mem_landed        = ling_rt.latched_active && (sw_age_ms >= 90) && (ws.self_pos.y <= 2.2f);
            const bool dash_unlocked     = (target_sw != nullptr) &&
                                           (target_sw->from_mem ? mem_landed : (track_now_ms >= ling_rt.dash_unlock_ms));
            const bool want_auto_s2      = hero_ok && cfg.ling_auto_dash && !cfg.menu_open && !ring_dragging &&
                                           s2_ready_eff && dash_unlocked && since_dash >= eff_dash_dly;
            const bool want_man_s2       = hero_ok && trig_req && (target_sw != nullptr) && since_dash >= 140;

            // Live Gate Diagnostics (shown in overlay + Ling tab + dc_m_diag.txt whenever swords are alive!)
            if (!ws.ling_swords.empty()) {
                const char* gt = "FIRE";
                if (!hero_ok)                                gt = "NOT_LING";
                else if (!cfg.ling_auto_dash)                gt = "AUTO_OFF";
                else if (cfg.menu_open)                      gt = "MENU_OPEN";
                else if (ring_dragging)                      gt = "DRAGGING";
                else if (in_flight_to_mem)                   gt = "IN_FLIGHT";
                else if (target_sw == nullptr)               gt = "OUT_RNG";
                else if (!s2_ready_eff)                      gt = "S2_CD";
                else if (!dash_unlocked)                     gt = "LANDING";
                else if (since_dash < eff_dash_dly)          gt = "DELAY";
                else if (cast_busy)                          gt = "BUSY";
                else if (!ws.cam.valid)                      gt = "NO_CAM";
                ws.ling_gate_txt = gt;
                char gb[280];
                std::snprintf(gb, sizeof(gb),
                              "gate=%s src=%s nSw=%zu latch=%d swAge=%lldms selfY=%.2f s2Rdy=%d(%.2fs) s2Ovr=%d auto=%d menu=%d inFlt=%d tgt=%d since=%lld/%dms busy=%d cam=%d | %s",
                              gt, ws.ling_source_txt.c_str(), ws.ling_swords.size(), ling_rt.latched_count,
                              static_cast<long long>(sw_age_ms), ws.self_pos.y,
                              ws.ling_s2_ready ? 1 : 0, ws.ling_s2_cd, s2_override_on ? 1 : 0,
                              cfg.ling_auto_dash ? 1 : 0, cfg.menu_open ? 1 : 0, in_flight_to_mem ? 1 : 0,
                              target_sw ? 1 : 0, static_cast<long long>(since_dash), eff_dash_dly,
                              cast_busy ? 1 : 0, ws.cam.valid ? 1 : 0, ling_rt.last_latch_summary.c_str());
                std::lock_guard<std::mutex> glk(g_eng.cast_log_mtx);
                g_eng.last_sword_gate_diag = gb;
            } else {
                ws.ling_gate_txt = "IDLE";
            }

            if ((test_s2 || want_auto_s2 || want_man_s2) && !cast_busy) {
                float d_sx = 0.85f, d_sy = -0.52f;
                bool dir_ok = test_s2;
                if (target_sw != nullptr && ws.cam.valid) {
                    const float aim_dx = have_planned_dir ? planned_dx : (target_sw->world_pos.x - ws.self_pos.x);
                    const float aim_dz = have_planned_dir ? planned_dz : (target_sw->world_pos.z - ws.self_pos.z);
                    const CamGroundBasis cb = ComputeCameraGroundBasis(ws.cam.vp, ws.cam.row_major, ws.self_pos, sw, sh);
                    if (WorldDirToIsotropicJoy(cb, aim_dx, aim_dz, d_sx, d_sy)) {
                        dir_ok = true;
                    } else {
                        ws.ling_gate_txt = "DIR_ERR";
                    }
                }
                if (dir_ok) {
                    last_ling_dash_tp = loop_start;
                    // Consume one-shot pickup reset override so any genuine miss respects real S2 cooldown!
                    ling_rt.s2_reset_override_until = 0;
                    if (target_sw != nullptr) {
                        if (target_sw->from_mem && target_sw->ent_ptr >= 1ULL && target_sw->ent_ptr <= 4ULL) {
                            const int li = static_cast<int>(target_sw->ent_ptr - 1ULL);
                            ling_rt.pending_latch_idx    = li;
                            ling_rt.pending_latch_ms     = track_now_ms;
                            ling_rt.pending_latch_from   = ws.self_pos;
                            ling_rt.pending_last_pos     = ws.self_pos;
                            ling_rt.pending_min_dist     = target_sw->dist_m;
                            ling_rt.pending_dash_started = false;
                            ling_rt.pending_hit_sword    = false;
                            ling_rt.pending_last_move_ms = track_now_ms;
                            ling_rt.latched[li].attempts++;
                        } else if (!target_sw->from_mem && target_sw->ent_ptr >= 1ULL && target_sw->ent_ptr <= 4ULL) {
                            const int gi = static_cast<int>(target_sw->ent_ptr - 1ULL);
                            ling_rt.pending_geo_idx   = gi;
                            ling_rt.pending_geo_ms    = track_now_ms;
                            ling_rt.pending_dash_from = ws.self_pos;
                            ling_rt.geo[gi].attempts++;
                        }
                    }
                    LingDashJob job{};
                    job.is_test = test_s2;
                    std::snprintf(job.src, sizeof(job.src), "%s",
                                  test_s2 ? "TEST-S2" : (target_sw && target_sw->from_mem ? "MEM-S2" : "GEO-S2"));
                    job.self_pos  = ws.self_pos;
                    job.sword_pos = target_sw ? target_sw->world_pos : ws.self_pos;
                    job.dist_m    = target_sw ? target_sw->dist_m : 0.0f;
                    job.btn_x     = cfg.ling_s2_x_norm;
                    job.btn_y     = cfg.ling_s2_y_norm;
                    job.joy_x     = d_sx;
                    job.joy_y     = d_sy;
                    job.drag_px   = static_cast<float>(cfg.ling_drag_px);
                    {
                        std::lock_guard<std::mutex> qlk(cast_q_mtx);
                        if (!cast_q_has) {
                            cast_q_job = job;
                            cast_q_has = true;
                        }
                    }
                    cast_q_cv.notify_one();
                }
            }
        } else {
            ling_rt.Reset();
            g_eng.ling_trigger_req.store(false, std::memory_order_relaxed);
            if (g_eng.ling_test_s2_req.exchange(false, std::memory_order_acq_rel)) {
                SetToast("Enable Auto Ling Sword first");
            }
        }

        if (g_eng.dump_debug_req.exchange(false, std::memory_order_acq_rel)) {
            DumpMlbbDiagnostics(cli, ws, tc, logic_maps, csharp_maps, unity_maps);
        }

        {
            std::lock_guard<std::mutex> lk(g_eng.snap_mtx);
            g_eng.snap = std::move(ws);
        }

        // Adaptive Hz: 2ms in active Retri hot/sniper zone (+ 1ms BatchRead burst), 10ms (100Hz) 3D ESP, 16ms cruising Retri, 30ms Radar/Bot-only!
        const int sleep_ms = (retri_hot_zone || enemy_cast_hot) ? 2
                           : ling_hot_zone                       ? 4
                           : (cfg.esp_enabled || cfg.ling_enabled) ? 10
                           : cfg.retri_enabled                  ? 16
                                                                : 30;
        const auto wake_tp = loop_start + std::chrono::milliseconds(sleep_ms);
        if (std::chrono::steady_clock::now() < wake_tp) {
            std::this_thread::sleep_until(wake_tp);
        }
    }
    {
        std::lock_guard<std::mutex> qlk(cast_q_mtx);
        cast_q_stop = true;
    }
    cast_q_cv.notify_all();
    if (ling_cast_worker.joinable()) ling_cast_worker.join();
    tapper.Close();
}

// =========================================================================
// Strawberry Soda / Aurora-Style Retro Pixel Theme Engine (Zero External PNGs)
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

struct RetroPalette {
    ImU32 body_bg;
    ImU32 chrome_bg;    // Header, sidebar, footer
    ImU32 row_bg;
    ImU32 row_hi;       // Active/hovered row tint
    ImU32 border;       // Main pastel outer border
    ImU32 border_dark;  // Pixel outline shadow
    ImU32 accent;       // Primary accent (chips, active tab bar, sliders)
    ImU32 accent_soft;  // Secondary label highlight
    ImU32 toggle_on;    // Mint-green active toggle track
    ImU32 toggle_off;   // Off toggle track
    ImU32 close_bg;     // Coral-pink [x] button
    ImU32 ink;
    ImU32 muted;
};

static inline RetroPalette GetRetroPalette(int id) {
    switch (id) {
        case THEME_STRAWBERRY_SODA:
            return {
                IM_COL32(36, 22, 30, 255),   // body_bg (#24161E)
                IM_COL32(28, 17, 23, 255),   // chrome_bg (#1C1117)
                IM_COL32(52, 33, 43, 255),   // row_bg (#34212B)
                IM_COL32(70, 42, 56, 255),   // row_hi
                IM_COL32(246, 166, 198, 255),// border (pastel strawberry pink)
                IM_COL32(16, 8, 13, 255),    // border_dark
                IM_COL32(236, 94, 144, 255), // accent (strawberry soda pink)
                IM_COL32(248, 174, 202, 255),// accent_soft
                IM_COL32(118, 242, 184, 255),// toggle_on (signature mint green!)
                IM_COL32(66, 45, 56, 255),   // toggle_off
                IM_COL32(234, 106, 134, 255),// close_bg
                IM_COL32(252, 242, 246, 255),// ink
                IM_COL32(196, 158, 174, 255) // muted
            };
        case THEME_FRIEREN_NIGHT:
            return {
                IM_COL32(20, 19, 32, 255),   IM_COL32(15, 14, 25, 255),
                IM_COL32(32, 30, 50, 255),   IM_COL32(46, 42, 72, 255),
                IM_COL32(174, 148, 255, 255),IM_COL32(10, 9, 18, 255),
                IM_COL32(152, 118, 255, 255),IM_COL32(198, 178, 255, 255),
                IM_COL32(116, 240, 184, 255),IM_COL32(48, 45, 70, 255),
                IM_COL32(232, 98, 128, 255), IM_COL32(246, 246, 255, 255),
                IM_COL32(162, 160, 196, 255)
            };
        case THEME_FRIEREN_DAWN:
            return {
                IM_COL32(17, 24, 36, 255),   IM_COL32(12, 18, 28, 255),
                IM_COL32(28, 38, 56, 255),   IM_COL32(38, 54, 78, 255),
                IM_COL32(128, 196, 255, 255),IM_COL32(8, 12, 20, 255),
                IM_COL32(86, 168, 255, 255), IM_COL32(164, 214, 255, 255),
                IM_COL32(108, 238, 180, 255),IM_COL32(42, 54, 74, 255),
                IM_COL32(232, 96, 122, 255), IM_COL32(242, 248, 255, 255),
                IM_COL32(152, 174, 202, 255)
            };
        case THEME_FRIEREN_SKY:
            return {
                IM_COL32(20, 18, 22, 255),   IM_COL32(14, 12, 16, 255),
                IM_COL32(34, 28, 34, 255),   IM_COL32(52, 36, 44, 255),
                IM_COL32(242, 96, 118, 255), IM_COL32(8, 6, 10, 255),
                IM_COL32(229, 52, 78, 255),  IM_COL32(252, 148, 164, 255),
                IM_COL32(114, 240, 180, 255),IM_COL32(52, 42, 50, 255),
                IM_COL32(229, 52, 78, 255),  IM_COL32(250, 244, 246, 255),
                IM_COL32(180, 152, 162, 255)
            };
        case THEME_CHRONICLE_AMBER:
            return {
                IM_COL32(28, 22, 18, 255),   IM_COL32(21, 16, 13, 255),
                IM_COL32(44, 34, 26, 255),   IM_COL32(62, 46, 34, 255),
                IM_COL32(248, 190, 96, 255), IM_COL32(12, 8, 6, 255),
                IM_COL32(242, 164, 56, 255), IM_COL32(255, 210, 134, 255),
                IM_COL32(118, 238, 176, 255),IM_COL32(60, 48, 38, 255),
                IM_COL32(232, 104, 112, 255),IM_COL32(255, 248, 238, 255),
                IM_COL32(198, 174, 146, 255)
            };
        case THEME_WINTER_SNOW:
            return {
                IM_COL32(16, 26, 34, 255),   IM_COL32(12, 20, 27, 255),
                IM_COL32(26, 40, 52, 255),   IM_COL32(36, 56, 72, 255),
                IM_COL32(118, 224, 248, 255),IM_COL32(8, 14, 20, 255),
                IM_COL32(72, 204, 238, 255), IM_COL32(158, 236, 255, 255),
                IM_COL32(116, 242, 186, 255),IM_COL32(40, 58, 70, 255),
                IM_COL32(236, 104, 128, 255),IM_COL32(242, 252, 255, 255),
                IM_COL32(154, 190, 206, 255)
            };
        case THEME_EMERALD_GLADE:
            return {
                IM_COL32(16, 28, 24, 255),   IM_COL32(11, 21, 18, 255),
                IM_COL32(26, 44, 37, 255),   IM_COL32(36, 62, 52, 255),
                IM_COL32(110, 236, 174, 255),IM_COL32(8, 14, 12, 255),
                IM_COL32(64, 214, 146, 255), IM_COL32(154, 246, 202, 255),
                IM_COL32(118, 244, 186, 255),IM_COL32(40, 60, 52, 255),
                IM_COL32(236, 104, 126, 255),IM_COL32(242, 255, 248, 255),
                IM_COL32(154, 198, 178, 255)
            };
        case THEME_WHITE_SKY:
            return {
                IM_COL32(248, 242, 246, 255),IM_COL32(240, 230, 236, 255),
                IM_COL32(255, 250, 252, 255),IM_COL32(248, 228, 238, 255),
                IM_COL32(232, 120, 162, 255),IM_COL32(180, 140, 158, 255),
                IM_COL32(232, 92, 144, 255), IM_COL32(204, 72, 122, 255),
                IM_COL32(72, 214, 148, 255), IM_COL32(214, 198, 208, 255),
                IM_COL32(236, 98, 128, 255), IM_COL32(42, 26, 36, 255),
                IM_COL32(128, 96, 114, 255)
            };
        default:
            return GetRetroPalette(THEME_STRAWBERRY_SODA);
    }
}

static inline ImU32 ThemeAccentCol(int id) { return GetRetroPalette(id).accent; }

static inline const char* ThemeName(int id) {
    static const char* kNames[THEME_COUNT] = {
        "Strawberry Soda", "Violet", "Ocean", "Obsidian", "Amber", "Frost", "Emerald", "Milk Pink"
    };
    return kNames[std::clamp(id, 0, THEME_COUNT - 1)];
}

static inline ImU32 HpColorFromPct(float pct) {
    if (pct > 0.55f) return IM_COL32(62, 232, 132, 255);
    if (pct > 0.28f) return IM_COL32(252, 194, 52, 255);
    return IM_COL32(246, 56, 86, 255);
}

// Procedural Retro Pixel-Art Chibi Cats (drawn crisp with zero external images!)
static void DrawPixelSprite(ImDrawList* d, ImVec2 origin, float px, const char* const* rows, int h,
                            const ImU32* cmap, float alpha) {
    for (int r = 0; r < h; ++r) {
        const char* row = rows[r];
        for (int c = 0; row[c] != '\0'; ++c) {
            const char ch = row[c];
            if (ch == '.' || ch == ' ') continue;
            int idx = -1;
            if (ch >= '0' && ch <= '9') idx = ch - '0';
            if (idx < 0) continue;
            const ImU32 col = WithAlphaU32(cmap[idx], alpha);
            d->AddRectFilled(ImVec2(origin.x + c * px, origin.y + r * px),
                             ImVec2(origin.x + (c + 1) * px, origin.y + (r + 1) * px), col);
        }
    }
}

static void DrawPopCatMascot(ImDrawList* d, ImVec2 origin, float px, float alpha) {
    static const char* kCat[11] = {
        ".00.....00.",
        "0140...0410",
        "01100000110",
        "01111111110",
        "01011111010",
        "01311311310",
        "01113331110",
        "02111311120",
        ".021111120.",
        ".011111110.",
        "..0000000.."
    };
    const ImU32 pal[5] = {
        IM_COL32(34, 18, 24, 255),
        IM_COL32(252, 232, 206, 255),
        IM_COL32(226, 188, 154, 255),
        IM_COL32(246, 124, 158, 255),
        IM_COL32(244, 178, 196, 255)
    };
    DrawPixelSprite(d, origin, px, kCat, 11, pal, alpha);
}

static void DrawTabbyCatRoof(ImDrawList* d, ImVec2 origin, float px, float alpha) {
    static const char* kLoaf[9] = {
        ".00......00.",
        "0120....0210",
        "011000000110",
        "011111111110",
        "010111111010",
        "013112211310",
        "021111111120",
        "022111111220",
        ".0000000000."
    };
    const ImU32 pal[5] = {
        IM_COL32(30, 24, 38, 255),
        IM_COL32(246, 250, 255, 255),
        IM_COL32(158, 196, 238, 255),
        IM_COL32(248, 156, 186, 255),
        IM_COL32(255, 255, 255, 255)
    };
    DrawPixelSprite(d, origin, px, kLoaf, 9, pal, alpha);
}

static void DrawGoldCatRoof(ImDrawList* d, ImVec2 origin, float px, float alpha) {
    static const char* kMini[10] = {
        "..00..00..",
        ".01100110.",
        "0111111110",
        "0101111010",
        "0111331110",
        "0211111120",
        "0442222440",
        "0444224440",
        ".04400440.",
        "..00..00.."
    };
    const ImU32 pal[5] = {
        IM_COL32(28, 22, 30, 255),
        IM_COL32(255, 222, 108, 255),
        IM_COL32(236, 178, 68, 255),
        IM_COL32(246, 126, 156, 255),
        IM_COL32(96, 166, 244, 255)
    };
    DrawPixelSprite(d, origin, px, kMini, 10, pal, alpha);
}

static void DrawDashedHLine(ImDrawList* d, float x0, float x1, float y, ImU32 col, float dash, float gap, float thick = 1.2f) {
    for (float x = x0; x < x1; x += (dash + gap)) {
        d->AddLine(ImVec2(x, y), ImVec2(std::min(x1, x + dash), y), col, thick);
    }
}

// =========================================================================
// MLBB Overlay Renderer (45-Deg Minimap Maphack + 3D ESP + Retri HUD)
// =========================================================================
static void DrawDiamondEmblem(ImDrawList* dl, ImVec2 c, float r, ImU32 accentCol) {
    ImVec2 outer[4] = { {c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y} };
    const float ir = r * 0.48f;
    ImVec2 inner[4] = { {c.x, c.y - ir}, {c.x + ir, c.y}, {c.x, c.y + ir}, {c.x - ir, c.y} };
    dl->AddConvexPolyFilled(outer, 4, IM_COL32(14, 16, 22, 220));
    dl->AddPolyline(outer, 4, IM_COL32(235, 240, 248, 235), ImDrawFlags_Closed, 1.5f);
    dl->AddConvexPolyFilled(inner, 4, accentCol);
}

static void DrawTacticalCallout(ImDrawList* dl, ImVec2 anchor, float S,
                                const char* name_txt, const char* hp_txt,
                                float hp_pct, ImU32 dia_col, ImU32 bar_col,
                                bool flip_left, bool highlight, bool place_above = false) {
    dl->AddCircleFilled(anchor, 5.5f * S, WithAlphaU32(bar_col, 0.22f), 14);
    dl->AddCircleFilled(anchor, 2.6f * S, IM_COL32(255, 255, 255, 235), 12);
    dl->AddCircle(anchor, 3.2f * S, bar_col, 12, 1.2f);

    const float dir = flip_left ? -1.0f : 1.0f;
    const float voff = place_above ? (-24.0f * S) : (16.0f * S);
    const ImVec2 elbow(anchor.x + dir * 20.0f * S, anchor.y + voff);
    dl->AddLine(anchor, elbow, IM_COL32(0, 0, 0, 145), 2.4f);
    dl->AddLine(anchor, elbow, IM_COL32(235, 242, 250, 185), 1.15f);

    const float n_px = 13.0f * S;
    const ImVec2 n_sz = CalcFontSz(name_txt, n_px, true);
    const float dia_r = 7.0f * S;
    const float pad_x = 7.5f * S, pad_y = 3.0f * S, bar_h = 3.6f * S;
    const float pill_h = n_sz.y + pad_y * 2.0f;
    const float pill_w = std::max(n_sz.x + pad_x * 2.0f, 62.0f * S);

    ImVec2 dia_c;
    float px0;
    if (!flip_left) { dia_c = { elbow.x + dia_r, elbow.y }; px0 = dia_c.x + dia_r + 4.0f * S; }
    else            { dia_c = { elbow.x - dia_r, elbow.y }; px0 = dia_c.x - dia_r - 4.0f * S - pill_w; }
    const float py0 = dia_c.y - pill_h * 0.5f;
    const float px1 = px0 + pill_w, py1 = py0 + pill_h;

    const ImU32 bg = highlight ? IM_COL32(12, 42, 26, 224) : IM_COL32(12, 14, 20, 190);
    dl->AddRectFilled(ImVec2(px0, py0), ImVec2(px1, py1), bg, 5.0f * S);
    if (highlight) dl->AddRect(ImVec2(px0, py0), ImVec2(px1, py1), bar_col, 5.0f * S, 0, 1.4f);

    const float pct = std::clamp(hp_pct, 0.0f, 1.0f);
    const float by0 = py0 - bar_h - 2.0f * S, by1 = by0 + bar_h;
    dl->AddRectFilled(ImVec2(px0, by0), ImVec2(px1, by1), IM_COL32(10, 12, 16, 205), 2.0f * S);
    if (pct > 0.005f) dl->AddRectFilled(ImVec2(px0, by0), ImVec2(px0 + pill_w * pct, by1), bar_col, 2.0f * S);

    if (hp_txt && hp_txt[0]) {
        const float h_px = 11.5f * S;
        const ImVec2 h_sz = CalcFontSz(hp_txt, h_px, false);
        const float hx = px1 - h_sz.x - 2.0f * S;
        const float hy = by0 - h_sz.y - 1.5f * S;
        DrawUiText(dl, ImVec2(hx + 1.0f, hy + 1.0f), h_px, IM_COL32(0, 0, 0, 215), hp_txt, false);
        DrawUiText(dl, ImVec2(hx, hy), h_px, IM_COL32(246, 248, 252, 245), hp_txt, false);
    }

    DrawUiText(dl, ImVec2(px0 + pad_x + 1.0f, py0 + pad_y + 1.0f), n_px, IM_COL32(0, 0, 0, 215), name_txt, true);
    DrawUiText(dl, ImVec2(px0 + pad_x, py0 + pad_y), n_px, highlight ? bar_col : IM_COL32(248, 250, 255, 255), name_txt, true);
    DrawDiamondEmblem(dl, dia_c, dia_r, dia_col);
}

static void DrawOffscreenChevron(ImDrawList* dl, float sw, float sh, float S,
                                 float dx, float dy, const char* lbl, ImU32 col) {
    const float len = std::hypot(dx, dy);
    if (len < 0.001f) return;
    dx /= len; dy /= len;
    const float cx = sw * 0.5f, cy = sh * 0.5f;
    const float px = cx + dx * (sw * 0.43f);
    const float py = cy + dy * (sh * 0.39f);
    const float perp_x = -dy, perp_y = dx;
    const ImVec2 tip(px + dx * 12.0f * S, py + dy * 12.0f * S);
    const ImVec2 lft(px - dx * 8.0f * S + perp_x * 8.0f * S, py - dy * 8.0f * S + perp_y * 8.0f * S);
    const ImVec2 rgt(px - dx * 8.0f * S - perp_x * 8.0f * S, py - dy * 8.0f * S - perp_y * 8.0f * S);
    const ImVec2 tri[3] = { tip, lft, rgt };
    dl->AddTriangleFilled(tip, lft, rgt, col);
    dl->AddPolyline(tri, 3, IM_COL32(0, 0, 0, 180), ImDrawFlags_Closed, 1.2f);

    const float tpx = 12.0f * S;
    const ImVec2 ts = CalcFontSz(lbl, tpx, true);
    const float tx = std::clamp(px - ts.x * 0.5f, 14.0f, sw - ts.x - 14.0f);
    const float ty = std::clamp(py + 12.0f * S, 14.0f, sh - ts.y - 14.0f);
    dl->AddRectFilled(ImVec2(tx - 5.0f, ty - 2.0f), ImVec2(tx + ts.x + 5.0f, ty + ts.y + 2.0f), IM_COL32(12, 14, 20, 195), 4.0f);
    DrawUiText(dl, ImVec2(tx, ty), tpx, IM_COL32(250, 248, 255, 255), lbl, true);
}

static void RenderMlbbEspAndRadar(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh, float S) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;

    // 1. 45-Degree Fountain-Basis Minimap Maphack
    if (cfg.radar_enabled) {
        const float bx = static_cast<float>(cfg.radar_pos_x);
        const float by = static_cast<float>(cfg.radar_pos_y);
        const float bs = static_cast<float>(std::clamp(cfg.radar_box_size, 80, 600));
        const float ir = static_cast<float>(std::clamp(cfg.radar_icon_size, 10, 40)) * 0.5f;

        const bool show_frame = cfg.radar_align_box || (cfg.menu_open && cfg.active_page == 6);
        if (show_frame) {
            dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bs, by + bs), IM_COL32(10, 14, 22, 42), 4.0f);
            dl->AddRect(ImVec2(bx, by), ImVec2(bx + bs, by + bs), IM_COL32(64, 232, 142, 230), 4.0f, 0, 1.5f);
            dl->AddLine(ImVec2(bx + bs * 0.5f, by), ImVec2(bx + bs * 0.5f, by + bs), IM_COL32(255, 255, 255, 65), 1.0f);
            dl->AddLine(ImVec2(bx, by + bs * 0.5f), ImVec2(bx + bs, by + bs * 0.5f), IM_COL32(255, 255, 255, 65), 1.0f);
        }

        if (ws.in_battle) {
            for (const auto& rd : ws.radar_dots) {
                const ImVec2 pt(bx + rd.u * bs, by + (1.0f - rd.v) * bs);
                if (rd.is_boss) {
                    dl->AddCircleFilled(pt, 4.2f, IM_COL32(255, 206, 56, 240), 12);
                    dl->AddCircle(pt, 4.6f, IM_COL32(0, 0, 0, 220), 12, 1.0f);
                } else {
                    dl->AddCircleFilled(pt, 2.4f, IM_COL32(255, 92, 108, 220), 8);
                }
            }

            const ImU32 enemy_col = IM_COL32(246, 62, 92, 255);
            for (const auto& e : ws.enemies) {
                const ImVec2 pt(bx + e.radar_u * bs, by + (1.0f - e.radar_v) * bs);
                const ImU32 ring = (e.hp_pct <= 0.35f) ? IM_COL32(255, 200, 56, 255) : enemy_col;
                if (cfg.radar_show_names) {
                    dl->AddCircleFilled(pt, ir + 1.5f, IM_COL32(0, 0, 0, 175), 22);
                    dl->AddCircleFilled(pt, ir, IM_COL32(26, 16, 24, 230), 22);
                    dl->AddCircle(pt, ir, ring, 22, 2.0f);
                    const float tpx = std::max(10.0f, ir * 0.95f);
                    const ImVec2 tsz = CalcFontSz(e.short_tag, tpx, true);
                    DrawUiText(dl, ImVec2(pt.x - tsz.x * 0.5f, pt.y - tsz.y * 0.5f), tpx, IM_COL32(250, 252, 255, 255), e.short_tag, true);
                } else {
                    dl->AddCircleFilled(pt, ir, WithAlphaU32(ring, 0.22f), 22);
                    dl->AddCircle(pt, ir + 1.1f, IM_COL32(0, 0, 0, 195), 22, 2.8f);
                    dl->AddCircle(pt, ir, ring, 22, 2.1f);
                }
                const float bw = ir * 2.0f;
                const float bx0 = pt.x - bw * 0.5f, by0 = pt.y + ir + 2.0f;
                dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx0 + bw, by0 + 2.8f), IM_COL32(0, 0, 0, 210), 1.0f);
                dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx0 + bw * e.hp_pct, by0 + 2.8f), HpColorFromPct(e.hp_pct), 1.0f);
            }

            if ((cfg.radar_self_dot || show_frame) && ws.has_self) {
                const ImVec2 sp(bx + ws.self_radar_u * bs, by + (1.0f - ws.self_radar_v) * bs);
                dl->AddCircleFilled(sp, std::max(3.5f, ir * 0.35f), IM_COL32(72, 232, 255, 240), 14);
                dl->AddCircle(sp, std::max(4.5f, ir * 0.45f), IM_COL32(255, 255, 255, 225), 14, 1.2f);
            }
        }
    }

    // 2. Visual RETRI NOW! + Counter-Enemy-Skill Contest HUD Banner
    float banner_y = 74.0f * S;
    if (cfg.retri_enabled && cfg.retri_show_banner && ws.retri_alert_now) {
        char alert[96];
        std::snprintf(alert, sizeof(alert), "RETRI NOW!  %s (%d HP)",
                      ws.retri_alert_name.c_str(), ws.retri_alert_hp);
        const float px = 17.0f * S;
        const ImVec2 ts = CalcFontSz(alert, px, true);
        const float pw = ts.x + 28.0f * S, ph = ts.y + 12.0f * S;
        const ImVec2 p0((sw - pw) * 0.5f, banner_y);
        const ImVec2 p1(p0.x + pw, p0.y + ph);
        dl->AddRectFilled(p0, p1, IM_COL32(12, 46, 28, 235), ph * 0.5f);
        dl->AddRect(p0, p1, IM_COL32(62, 255, 148, 255), ph * 0.5f, 0, 2.0f);
        DrawUiText(dl, ImVec2(p0.x + 14.0f * S, p0.y + 6.0f * S), px, IM_COL32(120, 255, 178, 255), alert, true);
        banner_y += ph + 6.0f * S;
    }
    if (cfg.retri_enabled && cfg.retri_contest_hud && ws.retri_contest_warn && !ws.retri_contest_txt.empty()) {
        const float px = 13.0f * S;
        const ImVec2 ts = CalcFontSz(ws.retri_contest_txt.c_str(), px, true);
        const float pw = ts.x + 22.0f * S, ph = ts.y + 8.0f * S;
        const ImVec2 p0((sw - pw) * 0.5f, banner_y);
        const ImVec2 p1(p0.x + pw, p0.y + ph);
        const ImU32 bg = ws.retri_contest_rdy ? IM_COL32(64, 16, 24, 232) : IM_COL32(42, 34, 14, 222);
        const ImU32 bd = ws.retri_contest_rdy ? IM_COL32(255, 72, 96, 255) : IM_COL32(246, 196, 62, 235);
        const ImU32 tx = ws.retri_contest_rdy ? IM_COL32(255, 164, 176, 255) : IM_COL32(255, 226, 134, 255);
        dl->AddRectFilled(p0, p1, bg, ph * 0.5f);
        dl->AddRect(p0, p1, bd, ph * 0.5f, 0, 1.5f);
        DrawUiText(dl, ImVec2(p0.x + 11.0f * S, p0.y + 4.0f * S), px, tx, ws.retri_contest_txt.c_str(), true);
    }

    // 3. 3D World ESP (Enemies + Jungle Monsters when Unity Camera VP Matrix is locked)
    if (!cfg.esp_enabled || !ws.in_battle || !ws.cam.valid) return;

    float self_sx = sw * 0.5f, self_sy = 48.0f * S, self_w = 0.0f;
    const bool has_self_scr = ws.has_self &&
        ProjectMat4(ws.cam.vp, ws.cam.row_major, ws.self_pos, sw, sh, self_sx, self_sy, self_w) &&
        self_sx >= -120.0f && self_sx <= sw + 120.0f && self_sy >= -120.0f && self_sy <= sh + 120.0f;

    const ImVec2 snap_origin = (cfg.esp_snap_from_self && has_self_scr)
        ? ImVec2(self_sx, self_sy) : ImVec2(sw * 0.5f, 44.0f * S);

    if (cfg.esp_360_ring && has_self_scr) {
        dl->AddCircle(ImVec2(self_sx, self_sy), 74.0f * S, IM_COL32(255, 255, 255, 48), 48, 1.2f);
    }

    const ImU32 enemy_accent  = IM_COL32(246, 62, 92, 255);
    const ImU32 boss_accent   = IM_COL32(255, 204, 56, 255);
    const ImU32 jungle_accent = IM_COL32(66, 230, 144, 255);

    for (const auto& e : ws.enemies) {
        float sx = 0, sy = 0, ew = 0;
        const bool proj_ok = ProjectMat4(ws.cam.vp, ws.cam.row_major, e.world_pos, sw, sh, sx, sy, ew);
        const bool on_scr = proj_ok && sx >= 0.0f && sx <= sw && sy >= 0.0f && sy <= sh;
        const ImU32 accent = (e.hp_pct <= 0.35f) ? IM_COL32(255, 196, 54, 255) : enemy_accent;

        if (cfg.esp_360_ring && has_self_scr && e.dist_m < 32.0f) {
            float dx = sx - self_sx, dy = sy - self_sy;
            if (!proj_ok) { dx = -dx; dy = -dy; }
            const float l = std::hypot(dx, dy);
            if (l > 1.0f) {
                dx /= l; dy /= l;
                const ImVec2 tip(self_sx + dx * 82.0f * S, self_sy + dy * 82.0f * S);
                const ImVec2 lft(self_sx + dx * 70.0f * S - dy * 6.0f * S, self_sy + dy * 70.0f * S + dx * 6.0f * S);
                const ImVec2 rgt(self_sx + dx * 70.0f * S + dy * 6.0f * S, self_sy + dy * 70.0f * S - dx * 6.0f * S);
                dl->AddTriangleFilled(tip, lft, rgt, accent);
            }
        }

        if (!on_scr) {
            if (cfg.esp_offscreen) {
                float dx = sx - sw * 0.5f, dy = sy - sh * 0.5f;
                if (!proj_ok) { dx = -dx; dy = -dy; }
                char ol[64];
                std::snprintf(ol, sizeof(ol), "%s %.0fm", e.name.c_str(), e.dist_m);
                DrawOffscreenChevron(dl, sw, sh, S, dx, dy, ol, accent);
            }
            continue;
        }

        if (cfg.esp_snaplines) {
            dl->AddLine(snap_origin, ImVec2(sx, sy), WithAlphaU32(accent, 0.22f), 2.8f);
            dl->AddLine(snap_origin, ImVec2(sx, sy), accent, 1.2f);
        }

        const bool draw_cds = cfg.esp_cooldowns && e.has_cd;
        if (cfg.esp_enemy_callout) {
            char lbl[64], hpbuf[32] = "";
            if (cfg.esp_enemy_dist) std::snprintf(lbl, sizeof(lbl), "%s %.0fm", e.name.c_str(), e.dist_m);
            else                    std::snprintf(lbl, sizeof(lbl), "%s", e.name.c_str());
            if (cfg.esp_enemy_hp)   std::snprintf(hpbuf, sizeof(hpbuf), "%d/%d", e.hp, e.hp_max);
            // Place Name + HP callout cleanly ABOVE hero when cooldown pills sit below (zero overlap!)
            DrawTacticalCallout(dl, ImVec2(sx, sy), S, lbl, hpbuf, e.hp_pct, accent, HpColorFromPct(e.hp_pct),
                                sx > sw * 0.78f, false, draw_cds || (sy > sh * 0.80f));
        }
        if (draw_cds) {
            const char* tags[4] = { "S1", "S2", "U", "SP" };
            const float secs[4] = { e.cd_s1, e.cd_s2, e.cd_ult, e.cd_spell };
            const float fpx = 10.8f * S;
            const float pw = 32.0f * S, ph = 15.0f * S, gap = 3.0f * S;
            const float total_w = 4.0f * pw + 3.0f * gap;
            float bx = std::clamp(sx - total_w * 0.5f, 6.0f, std::max(6.0f, sw - total_w - 6.0f));
            const float by = std::min(sh - ph - 6.0f, sy + 14.0f * S);
            for (int ci = 0; ci < 4; ++ci) {
                const bool rdy = (secs[ci] <= 0.1f);
                char cbuf[16];
                if (rdy) std::snprintf(cbuf, sizeof(cbuf), "%s", tags[ci]);
                else if (secs[ci] < 10.0f) std::snprintf(cbuf, sizeof(cbuf), "%.0fs", secs[ci]);
                else std::snprintf(cbuf, sizeof(cbuf), "%ds", static_cast<int>(secs[ci] + 0.5f));
                const ImU32 bg = rdy ? IM_COL32(18, 62, 42, 210) : IM_COL32(58, 22, 28, 215);
                const ImU32 bd = rdy ? IM_COL32(62, 232, 144, 220) : IM_COL32(246, 98, 72, 220);
                const ImU32 tx = rdy ? IM_COL32(126, 255, 184, 255) : IM_COL32(255, 198, 120, 255);
                dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + pw, by + ph), bg, 4.0f * S);
                dl->AddRect(ImVec2(bx, by), ImVec2(bx + pw, by + ph), bd, 4.0f * S, 0, 1.0f);
                const ImVec2 ts = CalcFontSz(cbuf, fpx);
                DrawUiText(dl, ImVec2(bx + (pw - ts.x) * 0.5f, by + (ph - ts.y) * 0.5f), fpx, tx, cbuf);
                bx += pw + gap;
            }
        }
    }

    if (cfg.esp_jungle_callout) {
        for (const auto& j : ws.jungles) {
            float sx = 0, sy = 0, jw = 0;
            if (!ProjectMat4(ws.cam.vp, ws.cam.row_major, j.world_pos, sw, sh, sx, sy, jw)) continue;
            if (sx < -120.0f || sx > sw + 120.0f || sy < -120.0f || sy > sh + 120.0f) continue;

            const bool is_boss = (j.wild_type == 3 || j.wild_type == 4);
            const bool is_buff = (j.wild_type == 1 || j.wild_type == 2);
            const ImU32 dia_c = j.killable_now ? IM_COL32(62, 255, 148, 255)
                              : is_boss        ? boss_accent
                              : (j.wild_type == 1) ? IM_COL32(255, 134, 52, 255)
                              : (j.wild_type == 2) ? IM_COL32(168, 128, 255, 255)
                                                   : jungle_accent;
            const ImU32 bar_c = j.killable_now ? IM_COL32(62, 255, 148, 255)
                              : is_boss        ? IM_COL32(238, 62, 88, 255)
                                               : jungle_accent;
            char nbuf[64], hpbuf[24] = "";
            if (j.killable_now) std::snprintf(nbuf, sizeof(nbuf), "RETRI! %s", j.name.c_str());
            else                std::snprintf(nbuf, sizeof(nbuf), "%s", j.name.c_str());
            if (is_boss || is_buff || j.killable_now || j.hp < j.hp_max) std::snprintf(hpbuf, sizeof(hpbuf), "%d", j.hp);
            DrawTacticalCallout(dl, ImVec2(sx, sy), S, nbuf, hpbuf, j.hp_pct, dia_c, bar_c, sx > sw * 0.80f, j.killable_now);
        }
    }
}

// =========================================================================
// Draggable Retri Button Calibration Crosshair (Align Once Over Retri Icon!)
// =========================================================================
static void DrawDraggableButtonRing(const char* win_id, const char* btn_id, const char* tag,
                                    float& x_norm, float& y_norm, ImU32 col, ImU32 fill_col,
                                    float sw, float sh, float S) {
    const float rad = 34.0f * S;
    const float winD = rad * 2.0f + 16.0f * S;
    const float cx = std::clamp(x_norm * sw, rad + 8.0f, sw - rad - 8.0f);
    const float cy = std::clamp(y_norm * sh, rad + 8.0f, sh - rad - 8.0f);
    const ImVec2 winPos(cx - winD * 0.5f, cy - winD * 0.5f);

    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(winD, winD), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin(win_id, nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::SetCursorScreenPos(winPos);
        ImGui::InvisibleButton(btn_id, ImVec2(winD, winD));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 2.0f)) {
            g_eng.calib_ring_dragging.store(true, std::memory_order_relaxed);
            x_norm = std::clamp((cx + ImGui::GetIO().MouseDelta.x) / std::max(1.0f, sw), 0.05f, 0.98f);
            y_norm = std::clamp((cy + ImGui::GetIO().MouseDelta.y) / std::max(1.0f, sh), 0.05f, 0.98f);
        }
        ImDrawList* d = ImGui::GetWindowDrawList();
        const ImVec2 c(cx, cy);
        d->AddCircleFilled(c, rad, fill_col, 32);
        d->AddCircle(c, rad, col, 32, 2.2f);
        d->AddLine(ImVec2(c.x - rad * 0.7f, c.y), ImVec2(c.x + rad * 0.7f, c.y), col, 1.5f);
        d->AddLine(ImVec2(c.x, c.y - rad * 0.7f), ImVec2(c.x, c.y + rad * 0.7f), col, 1.5f);
        d->AddCircleFilled(c, 3.5f * S, IM_COL32(255, 255, 255, 255), 12);
        const ImVec2 ts = CalcFontSz(tag, 11.5f * S, true);
        DrawUiText(d, ImVec2(c.x - ts.x * 0.5f, c.y - rad - ts.y - 4.0f * S), 11.5f * S, col, tag, true);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void RenderLingSwordOverlay(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh, float S) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;

    // Draft/Loading/Match Room Info Mini Badge (ported from jni/MLBB_RoomInfo.h)
    if (cfg.room_show_badge && ws.room.has_room && !cfg.menu_open) {
        char mb[128];
        std::snprintf(mb, sizeof(mb), "%s  |  Bots:%d (A:%d E:%d)  Hum:%d",
                      ws.room.verdict.c_str(), ws.room.bot_count,
                      ws.room.ally_bots, ws.room.enemy_bots, ws.room.human_count);
        const float mpx = 12.2f * S;
        const ImVec2 msz = CalcFontSz(mb, mpx, true);
        const float pw = msz.x + 22.0f * S, ph = msz.y + 9.0f * S;
        const ImVec2 p0((sw - pw) * 0.5f, 58.0f * S);
        const ImU32 bcol = (ws.room.bot_count > 0 || ws.room.is_warm_rank)
                         ? IM_COL32(64, 224, 146, 240) : IM_COL32(246, 80, 102, 240);
        dl->AddRectFilled(p0, ImVec2(p0.x + pw, p0.y + ph), IM_COL32(10, 13, 22, 220), ph * 0.5f);
        dl->AddRect(p0, ImVec2(p0.x + pw, p0.y + ph), bcol, ph * 0.5f, 0, 1.3f);
        DrawUiText(dl, ImVec2(p0.x + 11.0f * S, p0.y + 4.5f * S), mpx, bcol, mb, true);
    }

    if (!cfg.ling_enabled || !cfg.ling_show_esp || !ws.in_battle || !ws.has_self || !ws.cam.valid) return;
    if (ws.ling_swords.empty()) return;

    float self_sx = 0.0f, self_sy = 0.0f, self_w = 0.0f;
    const bool has_self_scr = ProjectMat4(ws.cam.vp, ws.cam.row_major, ws.self_pos, sw, sh, self_sx, self_sy, self_w);

    const bool is_mem = ws.ling_swords[0].from_mem;
    const ImU32 main_col = is_mem ? IM_COL32(64, 246, 168, 250) : IM_COL32(72, 224, 255, 250);
    const ImU32 glow_col = is_mem ? IM_COL32(64, 246, 168, 72)  : IM_COL32(72, 224, 255, 72);

    ImVec2 prev_pt(self_sx, self_sy);
    bool have_prev = has_self_scr;

    for (const auto& swd : ws.ling_swords) {
        float sx = 0.0f, sy = 0.0f, sw_w = 0.0f;
        if (!ProjectMat4(ws.cam.vp, ws.cam.row_major, swd.world_pos, sw, sh, sx, sy, sw_w)) continue;
        if (sx < -60.0f || sx > sw + 60.0f || sy < -60.0f || sy > sh + 60.0f) continue;

        const ImVec2 cur_pt(sx, sy);
        if (have_prev) {
            const float lw = (swd.order == 1) ? 3.2f : 2.0f;
            dl->AddLine(prev_pt, cur_pt, glow_col, lw + 4.5f);
            dl->AddLine(prev_pt, cur_pt, swd.order == 1 ? main_col : WithAlphaU32(main_col, 0.72f), lw);
        }
        prev_pt = cur_pt;
        have_prev = true;

        // Sharp sword diamond + order badge (#1..#4)
        const float r = (swd.order == 1 ? 15.0f : 12.0f) * S;
        const ImVec2 dia[4] = { {sx, sy - r}, {sx + r * 0.78f, sy}, {sx, sy + r}, {sx - r * 0.78f, sy} };
        dl->AddConvexPolyFilled(dia, 4, WithAlphaU32(IM_COL32(10, 14, 24, 255), 0.85f));
        dl->AddPolyline(dia, 4, swd.in_range ? main_col : IM_COL32(255, 196, 56, 235), ImDrawFlags_Closed, swd.order == 1 ? 2.4f : 1.7f);
        dl->AddCircleFilled(cur_pt, 3.0f * S, IM_COL32(255, 255, 255, 255), 10);

        char tag[40];
        if (swd.order == 1 && !ws.ling_gate_txt.empty() && ws.ling_gate_txt != "FIRE" && ws.ling_gate_txt != "IDLE") {
            std::snprintf(tag, sizeof(tag), "#1 %.1fm [%s]", swd.dist_m, ws.ling_gate_txt.c_str());
        } else {
            std::snprintf(tag, sizeof(tag), "#%d %.1fm", swd.order, swd.dist_m);
        }
        const float tpx = 11.8f * S;
        const ImVec2 ts = CalcFontSz(tag, tpx, true);
        const float tx = std::clamp(sx - ts.x * 0.5f, 8.0f, std::max(8.0f, sw - ts.x - 8.0f));
        const float ty = std::clamp(sy - r - ts.y - 5.0f * S, 8.0f, std::max(8.0f, sh - ts.y - 8.0f));
        dl->AddRectFilled(ImVec2(tx - 5.0f, ty - 2.0f), ImVec2(tx + ts.x + 5.0f, ty + ts.y + 2.0f), IM_COL32(10, 12, 20, 215), 4.0f);
        DrawUiText(dl, ImVec2(tx, ty), tpx, swd.in_range ? main_col : IM_COL32(255, 196, 56, 245), tag, true);
    }
}

static void DrawRetriAndLingControls(const WorldSnapshot& ws, OverlayConfig& cfg, float sw, float sh, float S) {
    g_eng.calib_ring_dragging.store(false, std::memory_order_relaxed);
    if (cfg.retri_calib_drag) {
        DrawDraggableButtonRing("##retri_calib_ring", "##retri_calib_drag_btn", "RETRI",
                                cfg.retri_btn_x_norm, cfg.retri_btn_y_norm,
                                IM_COL32(62, 255, 148, 245), IM_COL32(16, 48, 30, 120), sw, sh, S);
    }
    if (cfg.ling_calib_drag) {
        DrawDraggableButtonRing("##ling_s2_ring", "##ling_s2_drag", "SKILL 2",
                                cfg.ling_s2_x_norm, cfg.ling_s2_y_norm,
                                IM_COL32(168, 128, 255, 248), IM_COL32(34, 20, 58, 125), sw, sh, S);
        if (cfg.ling_trigger_btn) {
            DrawDraggableButtonRing("##ling_btn_ring", "##ling_btn_drag", "SWORD BTN",
                                    cfg.ling_btn_x_norm, cfg.ling_btn_y_norm,
                                    IM_COL32(64, 246, 168, 248), IM_COL32(14, 48, 32, 125), sw, sh, S);
        }
    }

    // Optional Floating 1-Tap SWORD Trigger Button (for manual 4-sword chain)
    if (cfg.ling_enabled && cfg.ling_trigger_btn && !cfg.menu_open && !cfg.ling_calib_drag && ws.in_battle) {
        const float btnD = 58.0f * S;
        const float winD = btnD + 12.0f * S;
        const float cx = std::clamp(cfg.ling_btn_x_norm * sw, winD * 0.5f + 6.0f, sw - winD * 0.5f - 6.0f);
        const float cy = std::clamp(cfg.ling_btn_y_norm * sh, winD * 0.5f + 6.0f, sh - winD * 0.5f - 6.0f);
        const ImVec2 wp(cx - winD * 0.5f, cy - winD * 0.5f);

        ImGui::SetNextWindowPos(wp, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(winD, winD), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::Begin("##ling_sword_btn", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::SetCursorScreenPos(wp);
            ImGui::InvisibleButton("##ling_sw_tap", ImVec2(winD, winD));
            if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(0)) {
                g_eng.ling_trigger_req.store(true, std::memory_order_release);
            }
            ImDrawList* d = ImGui::GetWindowDrawList();
            const ImVec2 c(cx, cy);
            const bool has_sw = !ws.ling_swords.empty();
            const ImU32 ring = has_sw ? IM_COL32(64, 246, 168, 250) : IM_COL32(168, 128, 255, 220);
            d->AddCircleFilled(c, btnD * 0.5f, IM_COL32(12, 16, 28, 220), 28);
            d->AddCircle(c, btnD * 0.5f, ring, 28, 2.3f);
            char lbl[16];
            if (has_sw) std::snprintf(lbl, sizeof(lbl), "SW %zu", ws.ling_swords.size());
            else        std::snprintf(lbl, sizeof(lbl), "SWORD");
            const float fpx = 12.2f * S;
            const ImVec2 ts = CalcFontSz(lbl, fpx, true);
            DrawUiText(d, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), fpx, ring, lbl, true);
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }
}

// =========================================================================
// Strawberry Soda / Aurora-Style Retro Widgets + Sidebar Control Center
// =========================================================================
static inline bool IsScrollSafeTap(const TouchScrollState& st) {
    return !st.dragging && !st.suppress_clicks && ImGui::IsItemHovered() && ImGui::IsMouseReleased(0);
}

static void UpdateSmoothTouchScroll(TouchScrollState& st, ImVec2 pane_pos, ImVec2 pane_size, float S, int active_page) {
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

static void DrawSectionHeader(const char* title, float w, float S, const OverlayConfig& cfg) {
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const RetroPalette pal = GetRetroPalette(cfg.theme_id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float h = 24.0f * S, cy = p.y + h * 0.5f;
    char hdr[96];
    std::snprintf(hdr, sizeof(hdr), "+ %s", title);
    const ImVec2 ts = CalcFontSz(hdr, 12.6f * S, true);
    DrawUiText(d, ImVec2(p.x + 2.0f * S, cy - ts.y * 0.5f), 12.6f * S, WithAlphaU32(pal.accent_soft, op), hdr, true);
    DrawDashedHLine(d, p.x + ts.x + 12.0f * S, p.x + w, cy, WithAlphaU32(pal.border, 0.42f * op), 5.0f * S, 4.0f * S, 1.1f);
    ImGui::Dummy(ImVec2(w, h + 4.0f * S));
}

static bool DrawToggleRow(const char* id, const char* title, const char* desc, bool* val,
                          float w, float S, const OverlayConfig& cfg, const TouchScrollState& sc) {
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const RetroPalette pal = GetRetroPalette(cfg.theme_id);
    const bool compact = cfg.ui_compact;

    const float h = (compact ? 42.0f : 52.0f) * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);
    if (tap) *val = !(*val);

    const ImU32 bg = WithAlphaU32(ImGui::IsItemHovered() ? pal.row_hi : pal.row_bg, 0.94f * op);
    d->AddRectFilled(p, q, bg, 6.0f * S);
    d->AddRect(p, q, WithAlphaU32(*val ? pal.border : pal.border_dark, (*val ? 0.36f : 0.50f) * op), 6.0f * S, 0, 1.0f);

    const float cy = p.y + h * 0.5f;
    const float dotS = 4.2f * S;
    d->AddRectFilled(ImVec2(p.x + 11.0f * S, cy - dotS * 0.5f),
                     ImVec2(p.x + 11.0f * S + dotS, cy + dotS * 0.5f),
                     WithAlphaU32(*val ? pal.toggle_on : pal.accent_soft, op), 1.0f);

    const float tpx = (compact ? 14.2f : 14.8f) * S;
    if (!compact && desc && desc[0]) {
        DrawUiText(d, ImVec2(p.x + 22.0f * S, p.y + 7.5f * S), tpx, WithAlphaU32(pal.ink, op), title, true);
        DrawUiText(d, ImVec2(p.x + 22.0f * S, p.y + 28.5f * S), 11.4f * S, WithAlphaU32(pal.muted, op), desc, false);
    } else {
        const ImVec2 tsz = CalcFontSz(title, tpx, true);
        DrawUiText(d, ImVec2(p.x + 22.0f * S, cy - tsz.y * 0.5f), tpx, WithAlphaU32(pal.ink, op), title, true);
    }

    // Mint-Green Retro Pill Switch (square-rounded thumb matching 196420.jpg!)
    const float swW = 46.0f * S, swH = 22.0f * S;
    const ImVec2 s0(q.x - swW - 10.0f * S, cy - swH * 0.5f), s1(s0.x + swW, s0.y + swH);
    const ImU32 trackCol = WithAlphaU32(*val ? pal.toggle_on : pal.toggle_off, op);
    d->AddRectFilled(s0, s1, trackCol, 5.5f * S);
    d->AddRect(s0, s1, WithAlphaU32(pal.border_dark, 0.72f * op), 5.5f * S, 0, 1.1f);
    const float kPad = 2.6f * S;
    const float kW = 19.0f * S, kH = swH - kPad * 2.0f;
    const float kX = *val ? (s1.x - kPad - kW) : (s0.x + kPad);
    d->AddRectFilled(ImVec2(kX, s0.y + kPad), ImVec2(kX + kW, s0.y + kPad + kH),
                     WithAlphaU32(*val ? IM_COL32(255, 255, 255, 255) : IM_COL32(210, 186, 198, 255), op), 3.8f * S);

    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 5.0f * S));
    return tap;
}

static bool DrawChipPairRow(const char* id_prefix, const char* label, bool* is_first_active,
                            const char* lbl0, const char* lbl1,
                            float w, float S, const OverlayConfig& cfg, const TouchScrollState& sc) {
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const RetroPalette pal = GetRetroPalette(cfg.theme_id);
    const float h = 54.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, q, WithAlphaU32(pal.row_bg, 0.85f * op), 6.0f * S);
    char lb[80];
    std::snprintf(lb, sizeof(lb), "+ %s", label);
    DrawUiText(d, ImVec2(p.x + 10.0f * S, p.y + 5.0f * S), 12.2f * S, WithAlphaU32(pal.accent_soft, op), lb, true);

    const float ch = 24.0f * S, cy0 = p.y + 24.0f * S;
    const float cw = 104.0f * S, gap = 8.0f * S;
    bool changed = false;
    const char* lbls[2] = { lbl0, lbl1 };
    for (int i = 0; i < 2; ++i) {
        const float cx0 = p.x + 10.0f * S + i * (cw + gap);
        char bid[48];
        std::snprintf(bid, sizeof(bid), "%s_%d", id_prefix, i);
        ImGui::SetCursorScreenPos(ImVec2(cx0, cy0));
        ImGui::InvisibleButton(bid, ImVec2(cw, ch));
        const bool want = (i == 0);
        if (IsScrollSafeTap(sc) && *is_first_active != want) { *is_first_active = want; changed = true; }
        const bool act = (*is_first_active == want);
        d->AddRectFilled(ImVec2(cx0, cy0), ImVec2(cx0 + cw, cy0 + ch),
                         WithAlphaU32(act ? pal.accent : pal.chrome_bg, op), 4.0f * S);
        d->AddRect(ImVec2(cx0, cy0), ImVec2(cx0 + cw, cy0 + ch),
                   WithAlphaU32(act ? pal.border : pal.border_dark, op), 4.0f * S, 0, 1.0f);
        const ImVec2 ts = CalcFontSz(lbls[i], 12.5f * S, true);
        DrawUiText(d, ImVec2(cx0 + (cw - ts.x) * 0.5f, cy0 + (ch - ts.y) * 0.5f),
                   12.5f * S, act ? IM_COL32(255, 255, 255, 255) : WithAlphaU32(pal.muted, op), lbls[i], true);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 5.0f * S));
    return changed;
}

static bool DrawSliderFloatRow(const char* id, const char* label, float* val, float lo, float hi,
                               const char* fmt, float w, float S, const OverlayConfig& cfg, TouchScrollState& sc) {
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const RetroPalette pal = GetRetroPalette(cfg.theme_id);

    const float h = 54.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, q, WithAlphaU32(pal.row_bg, 0.94f * op), 6.0f * S);
    d->AddRect(p, q, WithAlphaU32(pal.border, 0.28f * op), 6.0f * S, 0, 1.0f);

    char vb[48];
    std::snprintf(vb, sizeof(vb), fmt, *val);
    const float lpx = 13.4f * S, vpx = 12.6f * S;
    const ImVec2 vsz = CalcFontSz(vb, vpx, true);
    DrawUiText(d, ImVec2(p.x + 12.0f * S, p.y + 7.0f * S), lpx, WithAlphaU32(pal.ink, op), label, true);
    const ImVec2 bp0(q.x - vsz.x - 18.0f * S, p.y + 4.5f * S);
    const ImVec2 bp1(q.x - 8.0f * S, p.y + 4.5f * S + vsz.y + 4.0f * S);
    d->AddRectFilled(bp0, bp1, WithAlphaU32(pal.accent, 0.28f * op), 4.0f * S);
    DrawUiText(d, ImVec2(bp0.x + 5.0f * S, bp0.y + 2.0f * S), vpx, WithAlphaU32(pal.accent_soft, op), vb, true);

    const float tL = p.x + 14.0f * S, tR = q.x - 14.0f * S, rY = p.y + 37.5f * S;
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 20.0f * S));
    ImGui::InvisibleButton(id, ImVec2(w, 32.0f * S));
    bool changed = false;
    if (ImGui::IsItemActive()) {
        sc.slider_locked = true;
        const float t = std::clamp((ImGui::GetIO().MousePos.x - tL) / std::max(1.0f, tR - tL), 0.0f, 1.0f);
        const float nv = lo + (hi - lo) * t;
        if (std::fabs(nv - *val) > 1e-4f) { *val = nv; changed = true; }
    }
    *val = std::clamp(*val, lo, hi);
    const float frac = std::clamp((*val - lo) / std::max(1e-5f, hi - lo), 0.0f, 1.0f);
    const float kx = tL + (tR - tL) * frac;
    d->AddRectFilled(ImVec2(tL, rY - 3.0f * S), ImVec2(tR, rY + 3.0f * S), WithAlphaU32(pal.chrome_bg, op), 3.0f * S);
    d->AddRectFilled(ImVec2(tL, rY - 3.0f * S), ImVec2(kx, rY + 3.0f * S), WithAlphaU32(pal.accent, op), 3.0f * S);
    d->AddRectFilled(ImVec2(kx - 7.0f * S, rY - 7.0f * S), ImVec2(kx + 7.0f * S, rY + 7.0f * S),
                     WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 3.5f * S);
    d->AddRect(ImVec2(kx - 7.0f * S, rY - 7.0f * S), ImVec2(kx + 7.0f * S, rY + 7.0f * S),
               WithAlphaU32(pal.border_dark, 0.8f * op), 3.5f * S, 0, 1.1f);

    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 5.0f * S));
    return changed;
}

static bool DrawSliderIntRow(const char* id, const char* label, int* val, int lo, int hi,
                             const char* fmt, float w, float S, const OverlayConfig& cfg, TouchScrollState& sc) {
    float fv = static_cast<float>(*val);
    char ffmt[32];
    std::snprintf(ffmt, sizeof(ffmt), "%s", (std::strstr(fmt, "%d") != nullptr) ? "%.0f" : fmt);
    const bool ch = DrawSliderFloatRow(id, label, &fv, static_cast<float>(lo), static_cast<float>(hi), ffmt, w, S, cfg, sc);
    const int nv = std::clamp(static_cast<int>(std::lround(fv)), lo, hi);
    if (nv != *val) { *val = nv; return true; }
    return ch;
}

static bool DrawActionButtonRow(const char* id, const char* title, const char* sub, ImU32 tint,
                                float w, float S, const OverlayConfig& cfg, const TouchScrollState& sc) {
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const RetroPalette pal = GetRetroPalette(cfg.theme_id);

    const float h = 48.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);

    d->AddRectFilled(p, q, WithAlphaU32(pal.row_bg, 0.96f * op), 6.0f * S);
    d->AddRectFilled(p, q, WithAlphaU32(tint, (ImGui::IsItemHovered() ? 0.24f : 0.12f) * op), 6.0f * S);
    d->AddRectFilled(p, ImVec2(p.x + 4.5f * S, q.y), WithAlphaU32(tint, op), 3.0f * S);
    d->AddRect(p, q, WithAlphaU32(tint, 0.62f * op), 6.0f * S, 0, 1.1f);
    DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 6.5f * S), 14.0f * S, WithAlphaU32(pal.ink, op), title, true);
    DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 26.0f * S), 11.4f * S, WithAlphaU32(tint, op), sub, false);

    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 5.0f * S));
    return tap;
}

static void DrawDynamicIsland(const WorldSnapshot& ws, OverlayConfig& cfg, float sw, float sh, float S) {
    (void)S;
    const float P = std::clamp(std::min(sw, sh) / 1080.0f, 0.88f, 1.18f);
    const bool stealth = (!cfg.menu_open && cfg.pill_mode == 1);
    const bool ghost   = (!cfg.menu_open && cfg.pill_mode == 2);
    const bool bot_alert = (!cfg.menu_open && cfg.room_show_badge && ws.room.has_room && (ws.room.bot_count > 0 || ws.room.is_warm_rank));
    const bool ling_act  = (!cfg.menu_open && cfg.ling_enabled && !ws.ling_swords.empty());

    const float tgtW = cfg.menu_open       ? (216.0f * P)
                     : ws.retri_alert_now  ? (224.0f * P)
                     : ling_act            ? (204.0f * P)
                     : bot_alert           ? (210.0f * P)
                                           : (184.0f * P);
    const float tgtH = 38.0f * P;
    static float curW = 184.0f, curH = 38.0f;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 1.0f / 240.0f, 0.05f);
    const float k  = 1.0f - std::exp(-16.0f * dt);
    curW += (tgtW - curW) * k;
    curH += (tgtH - curH) * k;

    const float padX = 10.0f * P, padTop = 5.0f * P, padBot = 9.0f * P;
    const ImVec2 winSz = stealth ? ImVec2(96.0f * P, 44.0f * P)
                       : ghost   ? ImVec2(140.0f * P, 44.0f * P)
                                 : ImVec2(curW + padX * 2.0f, curH + padTop + padBot);
    static ImVec2 s_off(0.0f, 0.0f);
    static bool s_drag = false;

    const float bx = (sw - winSz.x) * 0.5f;
    const float by = 4.0f * P;
    const ImVec2 winPos(std::clamp(bx + s_off.x, 4.0f, std::max(4.0f, sw - winSz.x - 4.0f)),
                        std::clamp(by + s_off.y, 0.0f, std::max(4.0f, sh - winSz.y - 4.0f)));

    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(winSz, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##mlbb_pill", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::SetCursorScreenPos(winPos);
        ImGui::InvisibleButton("##mlbb_pill_btn", winSz);
        if (ImGui::IsItemActivated()) s_drag = false;
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 10.0f * P)) {
            s_drag = true;
            s_off.x += ImGui::GetIO().MouseDelta.x;
            s_off.y += ImGui::GetIO().MouseDelta.y;
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) && !s_drag) {
            cfg.menu_open = !cfg.menu_open;
        }

        const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
        const RetroPalette pal = GetRetroPalette(cfg.theme_id);
        const ImU32 dotCol = cfg.menu_open       ? WithAlphaU32(pal.accent, op)
                           : ws.retri_alert_now  ? IM_COL32(118, 242, 184, 255)
                           : ling_act            ? IM_COL32(72, 236, 255, 255)
                                                 : pal.toggle_on;
        ImDrawList* d = ImGui::GetWindowDrawList();

        if (ghost) {
            // 0 pixels drawn
        } else if (stealth) {
            const ImVec2 ctr(winPos.x + winSz.x * 0.5f, winPos.y + 18.0f * P);
            d->AddCircleFilled(ctr, 6.2f * P, WithAlphaU32(pal.chrome_bg, 0.82f), 16);
            d->AddCircleFilled(ctr, 3.4f * P, WithAlphaU32(dotCol, 0.85f), 14);
        } else {
            const ImVec2 p(winPos.x + padX, winPos.y + padTop);
            const ImVec2 q(p.x + curW, p.y + curH);
            const float rad = curH * 0.5f;

            d->AddRectFilled(ImVec2(p.x - 1.0f, p.y + 2.0f), ImVec2(q.x + 1.0f, q.y + 3.0f), IM_COL32(0, 0, 0, 110), rad + 1.0f);
            d->AddRectFilled(p, q, WithAlphaU32(pal.chrome_bg, 0.96f * op), rad);
            d->AddRect(p, q, WithAlphaU32(pal.border, (cfg.menu_open || ws.retri_alert_now || ling_act) ? 0.85f * op : 0.48f * op), rad, 0, 1.3f);

            const float cy = p.y + curH * 0.5f;
            const float lensX = p.x + 20.0f * P;
            d->AddCircleFilled(ImVec2(lensX, cy), 6.8f * P, WithAlphaU32(pal.row_bg, op), 16);
            d->AddCircleFilled(ImVec2(lensX, cy), 3.8f * P, dotCol, 14);

            char ling_lbl[24] = "";
            if (ling_act) std::snprintf(ling_lbl, sizeof(ling_lbl), "LING x%zu", ws.ling_swords.size());
            const char* lbl = cfg.menu_open      ? "Hide Menu"
                            : ws.retri_alert_now ? "RETRI NOW!"
                            : ling_act           ? ling_lbl
                            : bot_alert          ? "BOT LOBBY"
                                                 : "STUDIO MLBB";
            const float lpx = 14.2f * P;
            const ImVec2 tsz = CalcFontSz(lbl, lpx, true);
            const float tx = p.x + 34.0f * P + std::max(0.0f, (curW - 44.0f * P - tsz.x) * 0.5f);
            DrawUiText(d, ImVec2(tx, cy - tsz.y * 0.5f), lpx, WithAlphaU32(pal.ink, op), lbl, true);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void RenderControlCenter(const WorldSnapshot& ws, OverlayConfig& cfg, float sw, float sh, float S) {
    // Always draw Toast even if menu is closed
    {
        std::string tmsg;
        {
            std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
            if (!g_eng.toast_msg.empty() && std::chrono::steady_clock::now() < g_eng.toast_until) tmsg = g_eng.toast_msg;
        }
        if (!tmsg.empty()) {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            const RetroPalette pal = GetRetroPalette(cfg.theme_id);
            const float px = 14.8f * S;
            const ImVec2 ts = CalcFontSz(tmsg.c_str(), px, true);
            const float pw = ts.x + 28.0f * S, ph = ts.y + 12.0f * S;
            const ImVec2 p0((sw - pw) * 0.5f, sh - ph - 24.0f * S);
            fg->AddRectFilled(p0, ImVec2(p0.x + pw, p0.y + ph), WithAlphaU32(pal.chrome_bg, 0.96f), 8.0f * S);
            fg->AddRect(p0, ImVec2(p0.x + pw, p0.y + ph), WithAlphaU32(pal.border, 0.92f), 8.0f * S, 0, 1.5f);
            DrawUiText(fg, ImVec2(p0.x + 14.0f * S, p0.y + 6.0f * S), px, pal.ink, tmsg.c_str(), true);
        }
    }

    if (!cfg.menu_open) return;

    const float roofPad = 32.0f * S;
    const float boxW = std::clamp(820.0f * S, 580.0f, sw - 48.0f);
    const float boxH = std::clamp(515.0f * S, 390.0f, sh - 108.0f - roofPad);
    const float winW = boxW;
    const float winH = boxH + roofPad;

    static ImVec2 s_pos(-1.0f, -1.0f);
    if (s_pos.x < 0.0f || s_pos.y < 0.0f) {
        s_pos = ImVec2((sw - winW) * 0.5f, std::max(44.0f * S, (sh - winH) * 0.5f));
    }
    s_pos.x = std::clamp(s_pos.x, 8.0f, std::max(8.0f, sw - winW - 8.0f));
    s_pos.y = std::clamp(s_pos.y, 4.0f, std::max(4.0f, sh - winH - 8.0f));

    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const RetroPalette pal = GetRetroPalette(cfg.theme_id);

    ImGui::SetNextWindowPos(s_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##mlbb_studio", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImDrawList* d = ImGui::GetWindowDrawList();
        const ImVec2 bPos(s_pos.x, s_pos.y + roofPad);
        const ImVec2 bEnd(bPos.x + boxW, bPos.y + boxH);
        const float topH = 46.0f * S;
        const float footH = 34.0f * S;
        const float sideW = std::clamp(168.0f * S, 136.0f, 210.0f);

        // 1. Cute Pixel Cats Perched on Top Window Roof
        const float catPx = 2.65f * S;
        DrawPopCatMascot(d, ImVec2(bEnd.x - 246.0f * S, bPos.y - 11.0f * catPx + 2.0f * S), catPx, op);
        DrawTabbyCatRoof(d, ImVec2(bEnd.x - 166.0f * S, bPos.y - 9.0f * catPx + 2.0f * S), catPx, op);
        DrawGoldCatRoof(d,  ImVec2(bEnd.x - 86.0f * S,  bPos.y - 10.0f * catPx + 2.0f * S), catPx, op);

        // 2. Retro Beveled Window Frame
        d->AddRectFilled(ImVec2(bPos.x + 3.0f, bPos.y + 4.0f), ImVec2(bEnd.x + 3.0f, bEnd.y + 4.0f), IM_COL32(0, 0, 0, 115), 10.0f * S);
        d->AddRectFilled(bPos, bEnd, WithAlphaU32(pal.body_bg, 0.97f * op), 9.0f * S);
        d->AddRectFilled(bPos, ImVec2(bEnd.x, bPos.y + topH), WithAlphaU32(pal.chrome_bg, 0.98f * op), 9.0f * S, ImDrawFlags_RoundCornersTop);
        d->AddRectFilled(ImVec2(bPos.x, bPos.y + topH), ImVec2(bPos.x + sideW, bEnd.y - footH), WithAlphaU32(pal.chrome_bg, 0.96f * op));
        d->AddRectFilled(ImVec2(bPos.x, bEnd.y - footH), bEnd, WithAlphaU32(pal.chrome_bg, 0.98f * op), 9.0f * S, ImDrawFlags_RoundCornersBottom);
        d->AddRect(ImVec2(bPos.x - 1.5f, bPos.y - 1.5f), ImVec2(bEnd.x + 1.5f, bEnd.y + 1.5f), WithAlphaU32(pal.border_dark, 0.92f * op), 10.5f * S, 0, 2.2f);
        d->AddRect(bPos, bEnd, WithAlphaU32(pal.border, 0.94f * op), 9.0f * S, 0, 2.0f);

        // 3. Top Header Bar
        const float btnS = 26.0f * S;
        const float btnY = bPos.y + (topH - btnS) * 0.5f;
        const float closeX = bEnd.x - btnS - 11.0f * S;
        const float minX   = closeX - btnS - 7.0f * S;

        ImGui::SetCursorScreenPos(bPos);
        ImGui::InvisibleButton("##mlbb_hdr_drag", ImVec2(std::max(100.0f, (minX - bPos.x) - 8.0f * S), topH));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4.0f)) {
            s_pos.x += ImGui::GetIO().MouseDelta.x;
            s_pos.y += ImGui::GetIO().MouseDelta.y;
        }

        DrawPopCatMascot(d, ImVec2(bPos.x + 12.0f * S, bPos.y + (topH - 22.0f * S) * 0.5f), 2.0f * S, op);
        const float titleY = bPos.y + (topH - 18.0f * S) * 0.5f;
        DrawUiText(d, ImVec2(bPos.x + 42.0f * S, titleY), 17.5f * S, WithAlphaU32(pal.ink, op), "Studio", true);
        DrawUiText(d, ImVec2(bPos.x + 122.0f * S, titleY + 2.0f * S), 14.0f * S, WithAlphaU32(pal.accent_soft, op), "MLBB", true);

        ImGui::SetCursorScreenPos(ImVec2(minX, btnY));
        if (ImGui::InvisibleButton("##btn_min", ImVec2(btnS, btnS))) cfg.menu_open = false;
        d->AddRectFilled(ImVec2(minX, btnY), ImVec2(minX + btnS, btnY + btnS), WithAlphaU32(pal.row_bg, op), 5.0f * S);
        d->AddRect(ImVec2(minX, btnY), ImVec2(minX + btnS, btnY + btnS), WithAlphaU32(pal.border, 0.72f * op), 5.0f * S, 0, 1.2f);
        d->AddLine(ImVec2(minX + 7.0f * S, btnY + btnS * 0.5f), ImVec2(minX + btnS - 7.0f * S, btnY + btnS * 0.5f), WithAlphaU32(pal.ink, op), 2.0f);

        ImGui::SetCursorScreenPos(ImVec2(closeX, btnY));
        if (ImGui::InvisibleButton("##btn_cls", ImVec2(btnS, btnS))) cfg.menu_open = false;
        d->AddRectFilled(ImVec2(closeX, btnY), ImVec2(closeX + btnS, btnY + btnS), WithAlphaU32(pal.close_bg, op), 5.0f * S);
        d->AddRect(ImVec2(closeX, btnY), ImVec2(closeX + btnS, btnY + btnS), WithAlphaU32(pal.border_dark, 0.85f * op), 5.0f * S, 0, 1.2f);
        const float xp = 7.5f * S;
        d->AddLine(ImVec2(closeX + xp, btnY + xp), ImVec2(closeX + btnS - xp, btnY + btnS - xp), IM_COL32(255, 255, 255, 255), 2.0f);
        d->AddLine(ImVec2(closeX + btnS - xp, btnY + xp), ImVec2(closeX + xp, btnY + btnS - xp), IM_COL32(255, 255, 255, 255), 2.0f);

        DrawDashedHLine(d, bPos.x + 8.0f * S, bEnd.x - 8.0f * S, bPos.y + topH, WithAlphaU32(pal.border, 0.72f * op), 6.0f * S, 4.0f * S, 1.3f);
        DrawDashedHLine(d, bPos.x + 8.0f * S, bEnd.x - 8.0f * S, bEnd.y - footH, WithAlphaU32(pal.border, 0.45f * op), 6.0f * S, 4.0f * S, 1.1f);
        d->AddLine(ImVec2(bPos.x + sideW, bPos.y + topH + 2.0f), ImVec2(bPos.x + sideW, bEnd.y - footH - 2.0f),
                   WithAlphaU32(pal.border, 0.35f * op), 1.2f);

        // 4. Left Vertical Sidebar
        static const char* kTabs[8] = { "Home", "Visuals", "Ling", "Retri", "Room", "Bots", "Radar", "Settings" };
        const float sideTop = bPos.y + topH + 8.0f * S;
        const float tabH = 34.0f * S;
        cfg.active_page = std::clamp(cfg.active_page, 0, 7);
        for (int i = 0; i < 8; ++i) {
            const float ty = sideTop + i * (tabH + 2.0f * S);
            char tid[24];
            std::snprintf(tid, sizeof(tid), "##stab_%d", i);
            ImGui::SetCursorScreenPos(ImVec2(bPos.x + 6.0f * S, ty));
            if (ImGui::InvisibleButton(tid, ImVec2(sideW - 12.0f * S, tabH))) cfg.active_page = i;
            const bool act = (cfg.active_page == i);
            if (act) {
                d->AddRectFilled(ImVec2(bPos.x + 6.0f * S, ty), ImVec2(bPos.x + sideW - 6.0f * S, ty + tabH),
                                 WithAlphaU32(pal.row_bg, 0.95f * op), 5.0f * S);
                d->AddRectFilled(ImVec2(bPos.x + 6.0f * S, ty + 4.0f * S), ImVec2(bPos.x + 10.5f * S, ty + tabH - 4.0f * S),
                                 WithAlphaU32(pal.accent, op), 2.0f * S);
                const float midY = ty + tabH * 0.5f;
                const ImVec2 a0(bPos.x + 17.0f * S, midY - 4.5f * S);
                const ImVec2 a1(bPos.x + 23.0f * S, midY);
                const ImVec2 a2(bPos.x + 17.0f * S, midY + 4.5f * S);
                d->AddTriangleFilled(a0, a1, a2, WithAlphaU32(pal.accent, op));
            }
            const float fpx = 14.2f * S;
            const ImVec2 tsz = CalcFontSz(kTabs[i], fpx, true);
            DrawUiText(d, ImVec2(bPos.x + (act ? 28.0f : 18.0f) * S, ty + (tabH - tsz.y) * 0.5f),
                       fpx, WithAlphaU32(act ? pal.ink : pal.muted, op), kTabs[i], true);
        }

        const float mascotSpaceY = (bEnd.y - footH) - (sideTop + 8.0f * (tabH + 2.0f * S));
        if (mascotSpaceY >= 36.0f * S) {
            const float mp = std::clamp(mascotSpaceY / 13.5f, 2.6f * S, 4.2f * S);
            const ImVec2 mPos(bPos.x + (sideW - 11.0f * mp) * 0.5f, bEnd.y - footH - 11.0f * mp - 6.0f * S);
            DrawPopCatMascot(d, mPos, mp, op);
            const ImVec2 sp1(mPos.x + 11.5f * mp, mPos.y + 3.0f * mp);
            d->AddLine(ImVec2(sp1.x - 4.0f * S, sp1.y), ImVec2(sp1.x + 4.0f * S, sp1.y), WithAlphaU32(pal.accent, op), 1.6f);
            d->AddLine(ImVec2(sp1.x, sp1.y - 4.0f * S), ImVec2(sp1.x, sp1.y + 4.0f * S), WithAlphaU32(pal.accent, op), 1.6f);
        }

        // 5. Right Single Scrollable Content Area
        const float padX = 14.0f * S, padY = 10.0f * S;
        const ImVec2 cPos(bPos.x + sideW + padX, bPos.y + topH + padY);
        const float cW = boxW - sideW - padX * 2.0f;
        const float cH = boxH - topH - footH - padY * 2.0f;
        ImGui::SetCursorScreenPos(cPos);
        if (ImGui::BeginChild("##mlbb_content", ImVec2(cW, cH), false, ImGuiWindowFlags_NoBackground)) {
            const float cw = cW - 6.0f * S;
            ImDrawList* cd = ImGui::GetWindowDrawList();

            if (cfg.active_page == 0) {
                DrawSectionHeader("LIVE KERNEL STATUS", cw, S, cfg);
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const float ch = 104.0f * S;
                cd->AddRectFilled(p0, ImVec2(p0.x + cw, p0.y + ch), WithAlphaU32(pal.row_bg, 0.94f * op), 7.0f * S);
                cd->AddRect(p0, ImVec2(p0.x + cw, p0.y + ch), WithAlphaU32(pal.border, 0.45f * op), 7.0f * S, 0, 1.1f);
                char l1[112], l2[112], l3[112], l4[112];
                std::snprintf(l1, sizeof(l1), "PID: %d  |  %s  |  Hero: %s",
                              ws.pid, ws.status_diag.c_str(), ws.self_hero_name.empty() ? "-" : ws.self_hero_name.c_str());
                std::snprintf(l2, sizeof(l2), "Cam: %s  |  Input: %s", ws.cam_diag.c_str(), ws.uinput_diag.c_str());
                std::snprintf(l3, sizeof(l3), "Auto Retri: %d Dmg  |  Ling: %s (%zu swords)",
                              ws.computed_retri_dmg, ws.ling_source_txt.c_str(), ws.ling_swords.size());
                std::snprintf(l4, sizeof(l4), "Enemies:%zu   Jungle:%d/%d   Retri:%d   LingS2:%d",
                              ws.enemies.size(), ws.wild_mobs_visible, ws.total_mobs_list, ws.retri_tap_count, ws.ling_dash_count);
                DrawUiText(cd, ImVec2(p0.x + 12.0f * S, p0.y + 9.0f * S),  13.2f * S, WithAlphaU32(pal.accent_soft, op), l1, true);
                DrawUiText(cd, ImVec2(p0.x + 12.0f * S, p0.y + 33.0f * S), 12.2f * S, WithAlphaU32(pal.ink, op), l2, false);
                DrawUiText(cd, ImVec2(p0.x + 12.0f * S, p0.y + 56.0f * S), 12.2f * S, WithAlphaU32(pal.ink, op), l3, false);
                DrawUiText(cd, ImVec2(p0.x + 12.0f * S, p0.y + 79.0f * S), 11.8f * S, WithAlphaU32(pal.muted, op), l4, false);
                ImGui::Dummy(ImVec2(cw, ch + 8.0f * S));

                DrawSectionHeader("QUICK PRESETS", cw, S, cfg);
                if (DrawActionButtonRow("##pre_ling", "Auto Ling 4-Sword Preset", "Auto S2 Sword Chain + 3D Sword Path + Auto Retri", pal.toggle_on, cw, S, cfg, g_eng.scroll_l)) {
                    cfg.esp_enabled = true; cfg.ling_enabled = true; cfg.ling_auto_dash = true;
                    cfg.ling_show_esp = true; cfg.retri_enabled = true; cfg.retri_uinput_tap = true;
                    SetToast("Auto Ling Sword ON");
                }
                if (DrawActionButtonRow("##pre_jg", "Jungler Safe Preset", "Maphack + Auto Retri + Jungle ESP", IM_COL32(118, 224, 248, 255), cw, S, cfg, g_eng.scroll_l)) {
                    cfg.radar_enabled = true; cfg.esp_enabled = true; cfg.esp_jungle_callout = true;
                    cfg.retri_enabled = true; cfg.retri_uinput_tap = true; cfg.retri_show_banner = true;
                    SetToast("Jungler preset ON");
                }
                if (DrawActionButtonRow("##pre_off", "Turn All Off", "Zero background kernel reads", pal.close_bg, cw, S, cfg, g_eng.scroll_l)) {
                    cfg.esp_enabled = false; cfg.ling_enabled = false; cfg.radar_enabled = false;
                    cfg.retri_enabled = false; cfg.retri_calib_drag = false; cfg.ling_calib_drag = false;
                    cfg.bot_one_hit = false; cfg.bot_god_mode = false; cfg.bot_keep_gold = false;
                    SetToast("All features OFF");
                }
                if (DrawActionButtonRow("##h_rescan", "Rescan MLBB Libs", "Re-resolve BattleManager & Camera", pal.accent, cw, S, cfg, g_eng.scroll_l)) {
                    g_eng.rescan_req.store(true, std::memory_order_release);
                }
            } else if (cfg.active_page == 1) {
                DrawSectionHeader("3D WORLD ESP (READ-ONLY)", cw, S, cfg);
                DrawToggleRow("##v_esp", "Master 3D ESP", "Requires Unity Camera lock", &cfg.esp_enabled, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_ec",  "Enemy Callouts", "Diamond emblem + HP bar", &cfg.esp_enemy_callout, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_ehp", "Numeric HP", "Exact current / max HP", &cfg.esp_enemy_hp, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_ed",  "Distance Tag", "Live meters to enemy", &cfg.esp_enemy_dist, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_cd",  "Enemy Cooldowns", "Live S1 / S2 / ULT / Spell CD", &cfg.esp_cooldowns, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_sn",  "Snaplines", "Thin tactical line to enemy", &cfg.esp_snaplines, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_sns", "Line From Self Hero", "OFF = from top center", &cfg.esp_snap_from_self, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_off", "Off-Screen Arrows", "Directional screen edge chevrons", &cfg.esp_offscreen, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_360", "360 Hero Ring", "Nearby enemy compass ring", &cfg.esp_360_ring, cw, S, cfg, g_eng.scroll_l);
                DrawSectionHeader("JUNGLE ESP", cw, S, cfg);
                DrawToggleRow("##v_jg",  "Jungle Callouts", "Real creeps/buffs + RETRI!", &cfg.esp_jungle_callout, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_bo",  "Boss & Buffs Only", "Lord / Turtle / Orange / Purple", &cfg.esp_boss_only, cw, S, cfg, g_eng.scroll_l);
            } else if (cfg.active_page == 2) {
                DrawSectionHeader("AUTO LING SWORD (TEMPEST OF BLADES)", cw, S, cfg);
                char lt1[128], lt2[128];
                std::snprintf(lt1, sizeof(lt1), "Hero: %s  |  %s (%zu) [%s]",
                              ws.self_hero_name.empty() ? "-" : ws.self_hero_name.c_str(),
                              ws.ling_source_txt.c_str(), ws.ling_swords.size(), ws.ling_gate_txt.c_str());
                std::snprintf(lt2, sizeof(lt2), "S2: %s (%.1fs)  |  ULT: %.1fs  |  Dashes: %d",
                              ws.ling_s2_ready ? "READY" : "CD", ws.ling_s2_cd, ws.ling_ult_cd, ws.ling_dash_count);
                const ImVec2 lp0 = ImGui::GetCursorScreenPos();
                const float lch = 50.0f * S;
                cd->AddRectFilled(lp0, ImVec2(lp0.x + cw, lp0.y + lch), WithAlphaU32(pal.chrome_bg, 0.94f * op), 6.0f * S);
                cd->AddRect(lp0, ImVec2(lp0.x + cw, lp0.y + lch), WithAlphaU32(pal.toggle_on, 0.55f * op), 6.0f * S, 0, 1.1f);
                DrawUiText(cd, ImVec2(lp0.x + 11.0f * S, lp0.y + 7.0f * S),  12.6f * S, WithAlphaU32(pal.ink, op), lt1, true);
                DrawUiText(cd, ImVec2(lp0.x + 11.0f * S, lp0.y + 27.0f * S), 11.8f * S, WithAlphaU32(pal.muted, op), lt2, false);
                ImGui::Dummy(ImVec2(cw, lch + 6.0f * S));

                DrawToggleRow("##l_en",  "Enable Auto Ling Sword", "4-sword auto S2 chain + 3D path", &cfg.ling_enabled, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##l_ad",  "Auto S2 Sword Dash", "Auto-dash through swords when S2 ready", &cfg.ling_auto_dash, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##l_esp", "3D Sword Path ESP", "Shows #1->#2->#3->#4 markers & line", &cfg.ling_show_esp, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##l_ol",  "Ling Hero Only (ID 84)", "OFF lets you test S2 dash on any hero", &cfg.ling_only_ling, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##l_geo", "Geo Fallback (Optional)", "OFF recommended: live id=8452 memory locked", &cfg.ling_geo_fallback, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##l_btn", "Floating SWORD Button", "Optional 1-tap manual dash trigger", &cfg.ling_trigger_btn, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##l_cal", "Drag SKILL 2 Ring", "Align purple ring over MLBB Skill 2", &cfg.ling_calib_drag, cw, S, cfg, g_eng.scroll_l);

                DrawSectionHeader("LING S2 DASH & SWORD TUNING", cw, S, cfg);
                DrawSliderIntRow("##l_dly",  "Dash Interval (ms)", &cfg.ling_dash_delay_ms, 120, 350, "%d ms", cw, S, cfg, g_eng.scroll_l);
                DrawSliderFloatRow("##l_rng","Max Sword Reach",    &cfg.ling_max_range, 5.5f, 11.5f, "%.1f m", cw, S, cfg, g_eng.scroll_l);
                DrawSliderIntRow("##l_px",   "S2 Drag Radius (px)",&cfg.ling_drag_px, 90, 180, "%d px", cw, S, cfg, g_eng.scroll_l);
                if (cfg.ling_geo_fallback) {
                    DrawSliderIntRow("##l_udly", "Ult Land Delay (ms)", &cfg.ling_ult_delay_ms, 1200, 2100, "%d ms", cw, S, cfg, g_eng.scroll_l);
                    DrawSliderFloatRow("##l_grad","Sword Radius (3.6m)", &cfg.ling_geo_radius, 2.8f, 5.2f, "%.2f m", cw, S, cfg, g_eng.scroll_l);
                    DrawSliderFloatRow("##l_gang","Cross Angle (0°=Exact)", &cfg.ling_geo_angle_deg, 0.0f, 90.0f, "%.0f deg", cw, S, cfg, g_eng.scroll_l);
                }
                if (DrawActionButtonRow("##l_rst2", "Reset SKILL 2 Ring (Default)", "Snaps purple SKILL 2 ring back to (0.760, 0.694)", pal.accent_soft, cw, S, cfg, g_eng.scroll_l)) {
                    cfg.ling_s2_x_norm = 0.760f; cfg.ling_s2_y_norm = 0.694f;
                    SetToast("SKILL 2 ring reset");
                }
                if (DrawActionButtonRow("##l_ts2", "Test S2 Dash Now", "Fires 1 fast 32ms PHYS-MT drag on SKILL 2", pal.accent, cw, S, cfg, g_eng.scroll_l)) {
                    g_eng.ling_test_s2_req.store(true, std::memory_order_release);
                }
                if (DrawActionButtonRow("##l_diag", "Dump Ling Sword Diag", "Includes auto-captured Ult+2.1s peak sword snapshot!", pal.toggle_on, cw, S, cfg, g_eng.scroll_l)) {
                    g_eng.dump_debug_req.store(true, std::memory_order_release);
                }
            } else if (cfg.active_page == 3) {
                DrawSectionHeader("EXTERNAL AUTO RETRIBUTION", cw, S, cfg);
                char rt[128];
                std::snprintf(rt, sizeof(rt), "Auto Dmg=%d  |  %s  |  DPS=%d/s  |  Near=%dHP @ %.1fm",
                              ws.computed_retri_dmg, ws.retri_sniper_lock ? "1000Hz LOCK" : "STANDBY",
                              ws.retri_live_dps, ws.nearest_mob_hp, ws.nearest_mob_dist);
                DrawUiText(cd, ImGui::GetCursorScreenPos(), 12.0f * S, WithAlphaU32(pal.accent_soft, op), rt, true);
                ImGui::Dummy(ImVec2(cw, 22.0f * S));

                DrawToggleRow("##r_en",  "Enable Auto Retri", "100% auto damage + Lord hitbox fix", &cfg.retri_enabled, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_ui",  "External uinput Tap", "OFF = Visual-Only RETRI!", &cfg.retri_uinput_tap, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_snp", "1000Hz Counter-Snipe", "1ms HP lock on enemy skill cast", &cfg.retri_sniper_mode, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_chd", "Contest Threat HUD", "Enemy RT/S2/U + steal HP warning", &cfg.retri_contest_hud, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_bo",  "Lord/Turtle/Buffs Only", "Skips small camps & Wanderer", &cfg.retri_boss_only, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_skw", "Skip Wanderer & Crabs", "Blocks Litho/Crab even if Boss OFF", &cfg.retri_skip_wanderer, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_eo",  "Enemy Nearby Only", "Hold Retri if uncontested", &cfg.retri_enemy_only, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_cld", "Contest Ping-Lead", "OFF=exact; ON=lead ONLY vs enemy", &cfg.retri_contest_lead, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_hum", "Humanized Jitter", "OFF = atomic 16ms frame-safe tap", &cfg.retri_humanize, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_ban", "Top RETRI! Banner", "Big green execute alert", &cfg.retri_show_banner, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_cal", "Drag RETRI Ring", "Align green ring on Retri", &cfg.retri_calib_drag, cw, S, cfg, g_eng.scroll_l);

                DrawSectionHeader("RETRI TUNING", cw, S, cfg);
                DrawSliderFloatRow("##r_rng", "Base Range (+1.6m Lord)", &cfg.retri_max_range, 4.0f, 10.0f, "%.1f m", cw, S, cfg, g_eng.scroll_l);
                DrawSliderFloatRow("##r_rad", "Enemy Contest Radius",    &cfg.retri_enemy_radius, 6.0f, 24.0f, "%.1f m", cw, S, cfg, g_eng.scroll_l);
                DrawSliderIntRow("##r_png",   "Contest Ping Lead (ms)",  &cfg.retri_ping_ms, 0, 160, "%d ms", cw, S, cfg, g_eng.scroll_l);
                if (DrawActionButtonRow("##r_test", "Test Retri Tap Now", "Fires 1 atomic tap at green RETRI ring", pal.toggle_on, cw, S, cfg, g_eng.scroll_l)) {
                    g_eng.test_tap_req.store(true, std::memory_order_release);
                }
            } else if (cfg.active_page == 4) {
                DrawSectionHeader("LOBBY VERDICT & BOT DETECTOR", cw, S, cfg);
                const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                const float rch = 78.0f * S;
                const ImU32 vCol = !ws.room.has_room ? pal.muted
                                 : (ws.room.bot_count > 0 || ws.room.is_warm_rank) ? pal.toggle_on : pal.close_bg;
                cd->AddRectFilled(rp0, ImVec2(rp0.x + cw, rp0.y + rch), WithAlphaU32(pal.row_bg, 0.94f * op), 7.0f * S);
                cd->AddRect(rp0, ImVec2(rp0.x + cw, rp0.y + rch), WithAlphaU32(vCol, 0.80f * op), 7.0f * S, 0, 1.2f);
                char rb2[128], rb3[96];
                std::snprintf(rb2, sizeof(rb2), "Bots:%d (Ally %d / Enemy %d)  |  Humans:%d",
                              ws.room.bot_count, ws.room.ally_bots, ws.room.enemy_bots, ws.room.human_count);
                std::snprintf(rb3, sizeof(rb3), "WarmRank: %s  |  Src: %s",
                              ws.room.is_warm_rank ? "YES" : "NO",
                              ws.room.source_name.empty() ? "Scanning..." : ws.room.source_name.c_str());
                DrawUiText(cd, ImVec2(rp0.x + 12.0f * S, rp0.y + 8.0f * S),  13.6f * S, WithAlphaU32(vCol, op), ws.room.verdict.c_str(), true);
                DrawUiText(cd, ImVec2(rp0.x + 12.0f * S, rp0.y + 33.0f * S), 12.2f * S, WithAlphaU32(pal.ink, op), rb2, false);
                DrawUiText(cd, ImVec2(rp0.x + 12.0f * S, rp0.y + 54.0f * S), 11.4f * S, WithAlphaU32(pal.muted, op), rb3, false);
                ImGui::Dummy(ImVec2(cw, rch + 6.0f * S));

                DrawToggleRow("##rm_bdg", "Draft / Match Mini Badge", "Top verdict pill when menu closed", &cfg.room_show_badge, cw, S, cfg, g_eng.scroll_l);
                if (DrawActionButtonRow("##rm_ref", "Refresh Room Now", "Re-scan Draft RoomData & Live FightPlayerData", pal.accent, cw, S, cfg, g_eng.scroll_l)) {
                    g_eng.room_refresh_req.store(true, std::memory_order_release);
                    SetToast("Refreshing Room Info...");
                }

                auto draw_team = [&](const char* hdr, bool want_ally) {
                    DrawSectionHeader(hdr, cw, S, cfg);
                    if (!ws.room.has_room) {
                        DrawUiText(cd, ImGui::GetCursorScreenPos(), 12.0f * S, WithAlphaU32(pal.muted, op), "Waiting for Hero Pick, Loading, or Match...", false);
                        ImGui::Dummy(ImVec2(cw, 24.0f * S));
                        return;
                    }
                    for (const auto& pl : ws.room.players) {
                        const bool is_ally = (pl.camp == ws.room.self_camp);
                        if (is_ally != want_ally) continue;
                        const ImVec2 cp = ImGui::GetCursorScreenPos();
                        const float ch = 54.0f * S;
                        const ImU32 bCol = pl.is_bot ? IM_COL32(252, 194, 52, 255) : (want_ally ? pal.toggle_on : pal.close_bg);
                        cd->AddRectFilled(cp, ImVec2(cp.x + cw, cp.y + ch), WithAlphaU32(pal.row_bg, 0.94f * op), 6.0f * S);
                        cd->AddRect(cp, ImVec2(cp.x + cw, cp.y + ch), WithAlphaU32(bCol, 0.50f * op), 6.0f * S, 0, 1.0f);
                        const float bw = 42.0f * S, bh = 20.0f * S;
                        const ImVec2 b0(cp.x + 8.0f * S, cp.y + (ch - bh) * 0.5f), b1(b0.x + bw, b0.y + bh);
                        cd->AddRectFilled(b0, b1, WithAlphaU32(bCol, 0.22f * op), 4.0f * S);
                        cd->AddRect(b0, b1, WithAlphaU32(bCol, 0.85f * op), 4.0f * S, 0, 1.0f);
                        const char* bt = pl.is_bot ? "BOT" : "HUM";
                        const ImVec2 bsz = CalcFontSz(bt, 10.6f * S, true);
                        DrawUiText(cd, ImVec2(b0.x + (bw - bsz.x) * 0.5f, b0.y + (bh - bsz.y) * 0.5f), 10.6f * S, bCol, bt, true);

                        const ImVec2 rsz = CalcFontSz(pl.rank_text.c_str(), 11.4f * S, true);
                        DrawUiText(cd, ImVec2(cp.x + cw - rsz.x - 10.0f * S, cp.y + 7.0f * S), 11.4f * S, WithAlphaU32(pal.accent_soft, op), pl.rank_text.c_str(), true);
                        char hbuf[72];
                        if (!pl.spell_name.empty()) std::snprintf(hbuf, sizeof(hbuf), "%s [%s]", pl.hero_name.c_str(), pl.spell_name.c_str());
                        else                        std::snprintf(hbuf, sizeof(hbuf), "%s", pl.hero_name.c_str());
                        const ImVec2 hsz = CalcFontSz(hbuf, 11.0f * S, false);
                        DrawUiText(cd, ImVec2(cp.x + cw - hsz.x - 10.0f * S, cp.y + 29.0f * S), 11.0f * S, WithAlphaU32(pal.ink, op), hbuf, false);

                        char topL[80], subL[112];
                        if (!pl.squad_tag.empty()) std::snprintf(topL, sizeof(topL), "[%s] %s", pl.squad_tag.c_str(), pl.name.c_str());
                        else                       std::snprintf(topL, sizeof(topL), "%s", pl.name.c_str());
                        if (pl.kills >= 0)
                            std::snprintf(subL, sizeof(subL), "UID:%llu (%u) | Lv%u | %d/%d",
                                          static_cast<unsigned long long>(pl.uid), pl.zone_id, pl.role_level, pl.kills, pl.deaths);
                        else
                            std::snprintf(subL, sizeof(subL), "UID:%llu (%u) | Lv%u | %uG",
                                          static_cast<unsigned long long>(pl.uid), pl.zone_id, pl.role_level, pl.hero_matches);
                        DrawUiText(cd, ImVec2(b1.x + 9.0f * S, cp.y + 7.0f * S),  12.8f * S, WithAlphaU32(pal.ink, op), topL, true);
                        DrawUiText(cd, ImVec2(b1.x + 9.0f * S, cp.y + 29.0f * S), 10.8f * S, WithAlphaU32(pal.muted, op), subL, false);
                        ImGui::Dummy(ImVec2(cw, ch + 5.0f * S));
                    }
                };
                draw_team("ENEMY TEAM ROSTER", false);
                draw_team("ALLY TEAM ROSTER", true);
            } else if (cfg.active_page == 5) {
                DrawSectionHeader("BOT-MATCH ONLY (PVP SAFE LOCKED)", cw, S, cfg);
                const ImVec2 bp0 = ImGui::GetCursorScreenPos();
                const float bch = 82.0f * S;
                const ImU32 bcol = ws.bot_is_bot_match ? pal.toggle_on : pal.close_bg;
                cd->AddRectFilled(bp0, ImVec2(bp0.x + cw, bp0.y + bch), WithAlphaU32(pal.row_bg, 0.94f * op), 7.0f * S);
                cd->AddRect(bp0, ImVec2(bp0.x + cw, bp0.y + bch), WithAlphaU32(bcol, 0.72f * op), 7.0f * S, 0, 1.2f);
                const char* bstatus = ws.bot_is_bot_match
                    ? (ws.bot_is_warm_rank ? "WARM-RANK BOTS - UNLOCKED" : "SOLO BOT / PRACTICE - UNLOCKED")
                    : (ws.bot_is_warm_rank ? "WARM-RANK MATCH - SAFE LOCKED" : "PVP / IDLE - SAFE LOCKED");
                char bl2[96], bl3[96];
                std::snprintf(bl2, sizeof(bl2), "Real:%d  Bots:%d  Humans:%d  Gold:%d",
                              ws.bot_real_players, ws.bot_count, ws.bot_other_humans, ws.bot_current_gold);
                std::snprintf(bl3, sizeof(bl3), "Attr: %s  |  Boost: +%d",
                              ws.bot_attr_diag.c_str(), ws.bot_applied_atk);
                DrawUiText(cd, ImVec2(bp0.x + 12.0f * S, bp0.y + 8.0f * S),  13.2f * S, WithAlphaU32(bcol, op), bstatus, true);
                DrawUiText(cd, ImVec2(bp0.x + 12.0f * S, bp0.y + 33.0f * S), 12.2f * S, WithAlphaU32(pal.ink, op), bl2, false);
                DrawUiText(cd, ImVec2(bp0.x + 12.0f * S, bp0.y + 55.0f * S), 11.6f * S, WithAlphaU32(pal.muted, op), bl3, false);
                ImGui::Dummy(ImVec2(cw, bch + 6.0f * S));

                DrawToggleRow("##b_1h",   "1-Hit Attack Boost", "Auto-probed LogicAttrComp (+Phy/Mag)", &cfg.bot_one_hit, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##b_god",  "God Mode (Invincible)", "LogicFighter::kCantBeHurt (+0x760)", &cfg.bot_god_mode, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##b_gld",  "Auto Keep 9999 Gold", "PlayerData::kGold (+0x60)", &cfg.bot_keep_gold, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##b_warm", "Allow Warm-Rank Bots", "OFF by default (Ranked safety)", &cfg.bot_allow_warm_rank, cw, S, cfg, g_eng.scroll_l);
                DrawSliderIntRow("##b_atk", "1-Hit Atk Boost (+)", &cfg.bot_atk_boost, 2000, 25000, "%d", cw, S, cfg, g_eng.scroll_l);
                if (DrawActionButtonRow("##b_addg", "Add +9999 Gold Now", "Writes PlayerData::kGold in bot lobby", IM_COL32(248, 198, 76, 255), cw, S, cfg, g_eng.scroll_l)) {
                    g_eng.bot_add_gold_req.fetch_add(9999, std::memory_order_relaxed);
                    SetToast("Queued +9999 Gold");
                }
                if (DrawActionButtonRow("##b_prob", "Re-Probe LogicAttrComp", "Re-scan AttrKind 102/103/105 layout", pal.accent, cw, S, cfg, g_eng.scroll_l)) {
                    g_eng.bot_reprobe_req.store(true, std::memory_order_release);
                    SetToast("Re-probing LogicAttrComp...");
                }
            } else if (cfg.active_page == 6) {
                DrawSectionHeader("45-DEG FOUNTAIN MINIMAP MAPHACK", cw, S, cfg);
                DrawToggleRow("##m_en",  "Enable Minimap Radar", "Works without 3D camera", &cfg.radar_enabled, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##m_box", "Keep Align Frame", "Green calibration border", &cfg.radar_align_box, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##m_slf", "Self Cyan Dot", "Verify alignment on your hero", &cfg.radar_self_dot, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##m_nam", "Show Hero Short Tag", "OFF = clean circle only", &cfg.radar_show_names, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##m_min", "Minion & Boss Dots", "Enemy waves + Lord/Turtle", &cfg.radar_show_minions, cw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##m_flp", "Flip Side Axis", "Mirror Top-L <-> Bot-R", &cfg.radar_flip_axis, cw, S, cfg, g_eng.scroll_l);
                DrawSectionHeader("MINIMAP ALIGNMENT", cw, S, cfg);
                DrawSliderIntRow("##m_x",   "Map Position X",  &cfg.radar_pos_x, -40, 450, "%d px", cw, S, cfg, g_eng.scroll_l);
                DrawSliderIntRow("##m_y",   "Map Position Y",  &cfg.radar_pos_y, -40, 320, "%d px", cw, S, cfg, g_eng.scroll_l);
                DrawSliderIntRow("##m_sz",  "Map Box Size",    &cfg.radar_box_size, 80, 600, "%d px", cw, S, cfg, g_eng.scroll_l);
                DrawSliderIntRow("##m_ic",  "Enemy Icon Size", &cfg.radar_icon_size, 10, 40, "%d px", cw, S, cfg, g_eng.scroll_l);
                DrawSliderFloatRow("##m_zm","Map Zoom",        &cfg.radar_map_zoom, 0.60f, 1.60f, "%.2fx", cw, S, cfg, g_eng.scroll_l);
            } else {
                DrawSectionHeader("APPEARANCE & STEALTH", cw, S, cfg);
                if (DrawToggleRow("##s_sp", "Protected Layer", "Hide overlay from screencap", &cfg.streamproof, cw, S, cfg, g_eng.scroll_l)) {
                    g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
                }
                DrawToggleRow("##s_td", "Show Touch Dot", "Debug touch calibration", &cfg.show_touch_dot, cw, S, cfg, g_eng.scroll_l);
                bool full_mode = !cfg.ui_compact;
                if (DrawChipPairRow("##s_dens", "Row Style Mode", &full_mode, "Full", "Compact", cw, S, cfg, g_eng.scroll_l)) {
                    cfg.ui_compact = !full_mode;
                }
                DrawSliderIntRow("##s_th",  ThemeName(cfg.theme_id), &cfg.theme_id, 0, THEME_COUNT - 1, "%d", cw, S, cfg, g_eng.scroll_l);
                DrawSliderFloatRow("##s_al","UI Opacity", &cfg.ui_alpha, 0.60f, 1.00f, "%.2f", cw, S, cfg, g_eng.scroll_l);
                DrawSliderIntRow("##s_pm",  "Pill Mode (0=Full 1=Dot 2=Ghost)", &cfg.pill_mode, 0, 2, "%d", cw, S, cfg, g_eng.scroll_l);
                DrawSliderIntRow("##s_tr",  "Touch Rot (-1=Auto 0..3)", &cfg.touch_rot_override, -1, 3, "%d", cw, S, cfg, g_eng.scroll_l);
                DrawSectionHeader("CONFIG & DIAGNOSTICS", cw, S, cfg);
                if (DrawActionButtonRow("##s_save", "Save Config", "Persists Ling, Retri, Room, Radar & Theme", pal.toggle_on, cw, S, cfg, g_eng.scroll_l)) {
                    SaveConfigToFile(cfg);
                }
                if (DrawActionButtonRow("##s_dbg", "Dump Practice Diag", "Writes /data/local/tmp/.dc_m_diag.txt", pal.accent, cw, S, cfg, g_eng.scroll_l)) {
                    g_eng.dump_debug_req.store(true, std::memory_order_release);
                }
            }
            UpdateSmoothTouchScroll(g_eng.scroll_l, cPos, ImVec2(cW, cH), S, cfg.active_page);
        }
        ImGui::EndChild();

        // 6. Bottom Status Footer Bar
        const float footMidY = bEnd.y - footH * 0.5f;
        char fLeft[96];
        std::snprintf(fLeft, sizeof(fLeft), "+ Studio 4.9j · %s", ws.status_diag.c_str());
        const ImVec2 flSz = CalcFontSz(fLeft, 12.2f * S, true);
        DrawUiText(d, ImVec2(bPos.x + 12.0f * S, footMidY - flSz.y * 0.5f), 12.2f * S, WithAlphaU32(pal.accent_soft, op), fLeft, true);

        const char* tName = ThemeName(cfg.theme_id);
        const ImVec2 frSz = CalcFontSz(tName, 12.2f * S, true);
        const float frX = bEnd.x - frSz.x - 14.0f * S;
        DrawUiText(d, ImVec2(frX, footMidY - frSz.y * 0.5f), 12.2f * S, WithAlphaU32(pal.accent, op), tName, true);
        for (int di = 0; di < 3; ++di) {
            const float dx = frX - (22.0f - di * 6.0f) * S;
            d->AddRectFilled(ImVec2(dx, footMidY - 2.0f * S), ImVec2(dx + 3.5f * S, footMidY + 1.5f * S),
                             WithAlphaU32(di == 2 ? pal.toggle_on : pal.accent, op));
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void RenderStudioUi(const WorldSnapshot& ws, float sw, float sh) {
    OverlayConfig cfg;
    { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
    const float S = std::clamp(std::min(sw, sh) / 620.0f, 0.85f, 1.72f);
    RenderMlbbEspAndRadar(ws, cfg, sw, sh, S);
    RenderLingSwordOverlay(ws, cfg, sw, sh, S);
    DrawRetriAndLingControls(ws, cfg, sw, sh, S);
    RenderControlCenter(ws, cfg, sw, sh, S);
    DrawDynamicIsland(ws, cfg, sw, sh, S);
    if (cfg.show_touch_dot) {
        std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
        if (g_eng.touch_active) {
            ImGui::GetForegroundDrawList()->AddCircleFilled(
                ImVec2(g_eng.last_touch_x, g_eng.last_touch_y), 14.0f, IM_COL32(59, 130, 246, 220), 16);
        }
    }
    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        if (!g_eng.cfg.SameAs(cfg)) {
            g_eng.cfg = cfg;
            g_eng.cfg_dirty.store(true, std::memory_order_release);
        }
    }
}

// =========================================================================
// EGL + GLES3 Render Thread (Matches DisplayCompositorHost.java 1:1)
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
    g_eng.body_font  = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::RegularFontData), StudioUI::RegularFontDataSize, 32.0f, &fc);
    g_eng.title_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::HeadingFontData), StudioUI::HeadingFontDataSize, 36.0f, &fc);
    if (!g_eng.body_font) g_eng.body_font = io.Fonts->AddFontDefault();
    if (!g_eng.title_font) g_eng.title_font = g_eng.body_font;
    io.FontDefault = g_eng.body_font;
    ImGui::GetStyle().ScrollbarSize = 10.0f;
    ImGui::GetStyle().ScrollbarRounding = 5.0f;
    ImGui_ImplOpenGL3_Init("#version 300 es");

    byte_mem::Client cam_cli;
    auto try_attach_cam_cli = [&]() {
        if (cam_cli.IsOpen()) return;
        int sfd = g_eng.shared_drv_fd.exchange(-1, std::memory_order_acq_rel);
        if (sfd >= 0 && cam_cli.AdoptFd(sfd)) return;
        if (!g_eng.hook_sealed.load(std::memory_order_relaxed)) {
            if (!cam_cli.Open(g_eng.dev_path)) {
                const std::string fb = DC_STR("/dev/diag_ipc0");
                cam_cli.Open(fb);
            }
        }
    };
    try_attach_cam_cli();
    int32_t cam_cli_pid = 0;

    auto prev_tp = std::chrono::steady_clock::now();
    int idle_clean_frames = 0;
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

        OverlayConfig cfg; { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        const bool any_visual = cfg.menu_open || cfg.esp_enabled || cfg.ling_enabled || cfg.radar_enabled || cfg.room_show_badge ||
                                cfg.retri_enabled || cfg.retri_calib_drag || cfg.ling_calib_drag || cfg.show_touch_dot;
        const bool had_touch = g_eng.touch_dirty.exchange(false, std::memory_order_acq_rel);
        const bool want_shot = g_eng.shot_requested.load(std::memory_order_relaxed);
        if (!any_visual && !had_touch && !want_shot) {
            if (++idle_clean_frames > 3) {
                for (int sl = 0; sl < 12 && g_eng.running.load(std::memory_order_relaxed); ++sl) {
                    if (g_eng.touch_dirty.load(std::memory_order_acquire) ||
                        g_eng.shot_requested.load(std::memory_order_relaxed) ||
                        g_eng.cfg_dirty.load(std::memory_order_relaxed)) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                continue;
            }
        } else {
            idle_clean_frames = 0;
        }

        WorldSnapshot ws; { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); ws = g_eng.snap; }
        if ((cfg.esp_enabled || cfg.ling_enabled) && ws.in_battle && ws.cam.valid && IsValidPtr(ws.cam.native_cam)) {
            const int32_t lpid = g_eng.live_pid.load(std::memory_order_relaxed);
            const uint64_t lcam = g_eng.live_native_cam.load(std::memory_order_acquire);
            const uint64_t loff = g_eng.live_mat_off.load(std::memory_order_relaxed);
            const bool lrm = g_eng.live_mat_row_major.load(std::memory_order_relaxed);
            if (lpid > 0 && IsValidPtr(lcam) && loff != 0) {
                try_attach_cam_cli();
                if (cam_cli.IsOpen()) {
                    if (lpid != cam_cli_pid) { cam_cli.SetTargetPid(lpid); cam_cli_pid = lpid; }
                    // Single atomic kernel BatchRead: live Camera (V+P+VP) + Self + Enemies + Jungles (~0.04ms)!
                    const bool use_pv_triple = (loff == 0xDCULL && !lrm);
                    Mat4 cam_mats[3]{};
                    Mat4 single_mat{};
                    byte_mem::Vec3 live_self{};
                    std::vector<byte_mem::Vec3> live_en(ws.enemies.size());
                    std::vector<byte_mem::Vec3> live_jg(ws.jungles.size());
                    std::vector<byte_batch_item> batch;
                    batch.reserve(2U + ws.enemies.size() + ws.jungles.size());

                    {
                        byte_batch_item bi{};
                        bi.target_addr = use_pv_triple ? (lcam + 0x5CULL) : (lcam + loff);
                        bi.user_buf    = reinterpret_cast<uint64_t>(use_pv_triple ? static_cast<void*>(cam_mats) : static_cast<void*>(&single_mat));
                        bi.size        = use_pv_triple ? static_cast<uint32_t>(sizeof(cam_mats)) : static_cast<uint32_t>(sizeof(Mat4));
                        batch.push_back(bi);
                    }
                    int self_bi = -1;
                    if (IsValidPtr(ws.self_show_ptr)) {
                        self_bi = static_cast<int>(batch.size());
                        byte_batch_item bi{};
                        bi.target_addr = ws.self_show_ptr + mlbb::ShowEntity::kCachePosition;
                        bi.user_buf    = reinterpret_cast<uint64_t>(&live_self);
                        bi.size        = sizeof(byte_mem::Vec3);
                        batch.push_back(bi);
                    }
                    const int en_bi0 = static_cast<int>(batch.size());
                    for (size_t i = 0; i < ws.enemies.size() && batch.size() < BYTE_MAX_BATCH_OPS; ++i) {
                        byte_batch_item bi{};
                        bi.target_addr = IsValidPtr(ws.enemies[i].hero_ptr) ? (ws.enemies[i].hero_ptr + mlbb::ShowEntity::kCachePosition) : 0ULL;
                        bi.user_buf    = reinterpret_cast<uint64_t>(&live_en[i]);
                        bi.size        = sizeof(byte_mem::Vec3);
                        batch.push_back(bi);
                    }
                    const int jg_bi0 = static_cast<int>(batch.size());
                    if (cfg.esp_jungle_callout)
                    for (size_t i = 0; i < ws.jungles.size() && batch.size() < BYTE_MAX_BATCH_OPS; ++i) {
                        byte_batch_item bi{};
                        bi.target_addr = IsValidPtr(ws.jungles[i].mob_ptr) ? (ws.jungles[i].mob_ptr + mlbb::ShowEntity::kCachePosition) : 0ULL;
                        bi.user_buf    = reinterpret_cast<uint64_t>(&live_jg[i]);
                        bi.size        = sizeof(byte_mem::Vec3);
                        batch.push_back(bi);
                    }

                    if (cam_cli.BatchRead(batch)) {
                        bool cam_ok = false;
                        if (batch[0].status == 0) {
                            if (use_pv_triple) {
                                const bool v_ok = std::fabs(cam_mats[0].m[3]) < 0.01f && std::fabs(cam_mats[0].m[7]) < 0.01f &&
                                                  std::fabs(cam_mats[0].m[11]) < 0.01f && std::fabs(cam_mats[0].m[15] - 1.0f) < 0.05f;
                                const bool p_ok = std::fabs(cam_mats[1].m[11] + 1.0f) < 0.05f && std::fabs(cam_mats[1].m[15]) < 0.05f &&
                                                  std::isfinite(cam_mats[1].m[0]) && std::isfinite(cam_mats[1].m[5]) &&
                                                  std::fabs(cam_mats[1].m[0]) > 0.2f && std::fabs(cam_mats[1].m[5]) > 0.2f;
                                if (v_ok && p_ok) {
                                    const Mat4 pv = Mat4MulColMajor(cam_mats[1], cam_mats[0]);
                                    if (IsLiveNativeCamMat(pv, false)) { ws.cam.vp = pv; ws.cam.row_major = false; cam_ok = true; }
                                }
                                if (!cam_ok && IsLiveNativeCamMat(cam_mats[2], false)) {
                                    ws.cam.vp = cam_mats[2]; ws.cam.row_major = false; cam_ok = true;
                                }
                            } else if (IsLiveNativeCamMat(single_mat, lrm)) {
                                ws.cam.vp = single_mat; ws.cam.row_major = lrm; cam_ok = true;
                            }
                        }
                        if (cam_ok) g_eng.rt_cam_ok.fetch_add(1U, std::memory_order_relaxed);
                        else        g_eng.rt_cam_fail.fetch_add(1U, std::memory_order_relaxed);

                        if (self_bi >= 0 && batch[static_cast<size_t>(self_bi)].status == 0 &&
                            std::isfinite(live_self.x) && std::isfinite(live_self.z)) {
                            ws.self_pos = live_self;
                        }
                        uint32_t pos_ok = 0;
                        for (size_t i = 0; i < ws.enemies.size(); ++i) {
                            const size_t bi = static_cast<size_t>(en_bi0) + i;
                            if (bi < batch.size() && batch[bi].status == 0 &&
                                std::isfinite(live_en[i].x) && std::isfinite(live_en[i].z)) {
                                ws.enemies[i].world_pos = live_en[i];
                                pos_ok++;
                            }
                        }
                        if (cfg.esp_jungle_callout)
                        for (size_t i = 0; i < ws.jungles.size(); ++i) {
                            const size_t bi = static_cast<size_t>(jg_bi0) + i;
                            if (bi < batch.size() && batch[bi].status == 0 &&
                                std::isfinite(live_jg[i].x) && std::isfinite(live_jg[i].z)) {
                                ws.jungles[i].world_pos = live_jg[i];
                                pos_ok++;
                            }
                        }
                        if (pos_ok > 0) g_eng.rt_batch_pos_ok.fetch_add(1U, std::memory_order_relaxed);
                    } else {
                        g_eng.rt_cam_fail.fetch_add(1U, std::memory_order_relaxed);
                    }
                } else {
                    g_eng.rt_cam_fail.fetch_add(1U, std::memory_order_relaxed);
                }
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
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
        int rem = g_eng.shared_drv_fd.exchange(-1, std::memory_order_acq_rel);
        if (rem >= 0) ::close(rem);
    }
    g_eng.seal_hook_req.store(false, std::memory_order_relaxed);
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

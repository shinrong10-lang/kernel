// Mobile Legends: Bang Bang (64-bit IL2CPP) Stage 3.3 External Display Host Module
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

static constexpr int kConfigVersion = 208;
static inline std::string PathRuntimeOffsets() { return DC_STR("/data/local/tmp/.dc_m_off.dat"); }
static inline std::string PathDebugDump()      { return DC_STR("/data/local/tmp/.dc_m_diag.txt"); }
static inline std::string PathConfigFile()     { return DC_STR("/data/local/tmp/.dc_m_prefs.dat"); }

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
    int   active_page        = 0; // 0=Home, 1=Visuals, 2=Aim, 3=Retri, 4=Room, 5=Bots, 6=Radar, 7=Settings
    int   theme_id           = THEME_FRIEREN_NIGHT;
    float ui_alpha           = 0.96f;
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

    // Dedicated JNI Aim Prediction Tab (Exact port of jni/MLBB_AutoSkill.h — Zero EVIOCGRAB!)
    bool  aim_enabled        = false; // Master Aim Prediction toggle (independent of 3D ESP)
    bool  aim_target_nearest = false; // Exact JNI target mode: ON = Nearest | OFF = Lowest HP%
    bool  aim_near_circle    = false; // Floating on-screen NEAR ON/OFF quick-toggle circle (from jni/Main.cpp)
    bool  aim_visible_only   = false; // Optional JNI visibility filter (OFF by default so targets never vanish!)
    bool  aim_all_enemies    = false; // OFF = JNI primary target reticle; ON = show reticles on all in-range enemies
    bool  aim_show_line      = true;  // Glowing 3D Aim Lock Line from hero -> predicted intercept
    bool  aim_show_fov       = true;  // 3D ground range / FOV ring (90..360 deg, default 360)
    bool  aim_show_reticle   = true;  // Exact JNI crosshair reticle + lead bridge + +ms badge
    float aim_fov_deg        = 360.0f;// Draggable Aim Degree: 90 .. 360 deg (360 = full JNI all-around)
    float aim_max_range      = 16.0f; // Draggable lock & aim line range (6..30 m)
    float aim_line_width     = 3.0f;  // Draggable Aim Line thickness (1.5..6.0 px)
    int   aim_skill_slot     = 0;     // Active ballistics profile slot: 0=S1, 1=S2, 2=ULT
    bool  aim_use_s1         = true;  // Optional Quick-Cast Bar S1
    bool  aim_use_s2         = true;  // Optional Quick-Cast Bar S2
    bool  aim_use_s3         = true;  // Optional Quick-Cast Bar ULT
    bool  aim_use_spell      = false; // Optional Quick-Cast Bar Spell (Flameshot)
    bool  aim_fire_btn       = false; // Floating 1-tap PHYS-MT quick-cast bar (S1/S2/ULT)
    bool  aim_auto_s1        = false; // Hands-free Auto Skill 1 via PHYS-MT (skips dashes)
    bool  aim_auto_s2        = false; // Hands-free Auto Skill 2 via PHYS-MT (skips dashes)
    bool  aim_auto_s3        = false; // Hands-free Auto Ult (S3) via PHYS-MT (skips dashes)
    bool  aim_calib_drag     = false; // Draggable S1/S2/ULT/QuickBar calibration rings
    float aim_s1_x_norm      = 0.713f;// Measured MLBB S1 button center (2712x1220)
    float aim_s1_y_norm      = 0.876f;
    float aim_s2_x_norm      = 0.760f;// Measured MLBB S2 button center (2712x1220)
    float aim_s2_y_norm      = 0.694f;
    float aim_s3_x_norm      = 0.841f;// Measured MLBB ULT button center (2712x1220)
    float aim_s3_y_norm      = 0.588f;
    float aim_sp_x_norm      = 0.634f;// Measured MLBB Battle Spell center
    float aim_sp_y_norm      = 0.893f;
    float aim_fire_x_norm    = 0.560f;// Floating Quick-Aim bar anchor (clear of Retri/Skills)
    float aim_fire_y_norm    = 0.520f;
    int   aim_drag_px        = 105;   // Directional drag radius for optional quick-cast (px)
    bool  aim_auto_hero      = true;  // Exact JNI hero ballistics (Xavier/Selena/Kimmy/Franco/Novaria/Moskov/Layla/etc.)
    float aim_proj_speed     = 18.0f; // Manual skillshot projectile speed (m/s)
    int   aim_windup_ms      = 160;   // Manual skill cast windup (ms)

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
               theme_id == o.theme_id && ui_alpha == o.ui_alpha &&
               streamproof == o.streamproof && pill_mode == o.pill_mode &&
               touch_rot_override == o.touch_rot_override && show_touch_dot == o.show_touch_dot &&
               esp_enabled == o.esp_enabled && esp_enemy_callout == o.esp_enemy_callout &&
               esp_enemy_hp == o.esp_enemy_hp && esp_enemy_dist == o.esp_enemy_dist &&
               esp_snaplines == o.esp_snaplines && esp_snap_from_self == o.esp_snap_from_self &&
               esp_offscreen == o.esp_offscreen && esp_360_ring == o.esp_360_ring && esp_cooldowns == o.esp_cooldowns &&
               esp_jungle_callout == o.esp_jungle_callout && esp_boss_only == o.esp_boss_only &&
               aim_enabled == o.aim_enabled && aim_target_nearest == o.aim_target_nearest &&
               aim_near_circle == o.aim_near_circle && aim_visible_only == o.aim_visible_only &&
               aim_all_enemies == o.aim_all_enemies && aim_skill_slot == o.aim_skill_slot &&
               aim_use_s1 == o.aim_use_s1 && aim_use_s2 == o.aim_use_s2 &&
               aim_use_s3 == o.aim_use_s3 && aim_use_spell == o.aim_use_spell &&
               aim_show_line == o.aim_show_line && aim_show_fov == o.aim_show_fov &&
               aim_show_reticle == o.aim_show_reticle && aim_fov_deg == o.aim_fov_deg &&
               aim_max_range == o.aim_max_range && aim_line_width == o.aim_line_width &&
               aim_fire_btn == o.aim_fire_btn && aim_auto_s1 == o.aim_auto_s1 &&
               aim_auto_s2 == o.aim_auto_s2 && aim_auto_s3 == o.aim_auto_s3 &&
               aim_calib_drag == o.aim_calib_drag &&
               room_show_badge == o.room_show_badge &&
               aim_s1_x_norm == o.aim_s1_x_norm && aim_s1_y_norm == o.aim_s1_y_norm &&
               aim_s2_x_norm == o.aim_s2_x_norm && aim_s2_y_norm == o.aim_s2_y_norm &&
               aim_s3_x_norm == o.aim_s3_x_norm && aim_s3_y_norm == o.aim_s3_y_norm &&
               aim_sp_x_norm == o.aim_sp_x_norm && aim_sp_y_norm == o.aim_sp_y_norm &&
               aim_fire_x_norm == o.aim_fire_x_norm && aim_fire_y_norm == o.aim_fire_y_norm &&
               aim_drag_px == o.aim_drag_px && aim_auto_hero == o.aim_auto_hero &&
               aim_proj_speed == o.aim_proj_speed && aim_windup_ms == o.aim_windup_ms &&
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
    bool        visible      = true;
    bool        vis_blood    = false;
    bool        vis_sight    = false;
    bool        vis_rend     = false;
    float       speed_mps    = 0.0f;
    byte_mem::Vec3 pred_pos{};
    float       pred_lead_s  = 0.0f;
    bool        pred_in_rng  = false;
    bool        has_pred     = false;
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
    // Live JNI Aim Prediction snapshot
    bool        aim_has_target  = false;
    bool        aim_has_lead    = false;
    uint64_t    aim_target_ptr  = 0;
    std::string aim_target_name;
    std::string self_hero_name;
    byte_mem::Vec3 aim_target_pos{};
    byte_mem::Vec3 aim_pred_pos{};
    float       aim_target_dist = 0.0f;
    float       aim_target_lead = 0.0f;
    float       aim_target_spd  = 0.0f;
    int         aim_cast_count  = 0;
    bool        aim_s1_ready    = true;
    bool        aim_s2_ready    = true;
    bool        aim_s3_ready    = true;
    std::string aim_profile_txt = "SKILL";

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

struct AimCastLogEntry {
    int32_t        seq       = 0;
    int            slot      = 0;
    char           src[8]    = "";
    char           prof[20]  = "";
    char           tgt[24]   = "";
    byte_mem::Vec3 self_pos{};
    byte_mem::Vec3 tgt_pos{};
    byte_mem::Vec3 pred_pos{};
    float          dist_m    = 0.0f;
    float          vel_spd   = 0.0f;
    float          lead_ms   = 0.0f;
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
    std::atomic<int>  aim_fire_slot_req{-1}; // -1=none, 0=S1, 1=S2, 2=ULT, 3=Spell
    std::atomic<int>  aim_test_slot_req{-1}; // -1=none, 0=S1, 1=S2, 2=ULT, 3=Spell
    std::atomic<int>  bot_add_gold_req{0};


    std::atomic<bool> bot_reprobe_req{false};

    // Non-blocking cast worker telemetry + Last-8-Casts Ring Buffer (for dc_m_diag.txt)
    std::atomic<int>  aim_cast_total{0};
    std::atomic<bool> aim_cast_busy{false};
    std::atomic<int>  tapper_max_slot{9};
    std::mutex        cast_log_mtx;
    AimCastLogEntry   cast_log[8]{};
    int               cast_log_head  = 0;
    int               cast_log_count = 0;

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
    std::fprintf(f, "aim_enabled=%d\n", c.aim_enabled ? 1 : 0);
    std::fprintf(f, "aim_target_nearest=%d\n", c.aim_target_nearest ? 1 : 0);
    std::fprintf(f, "aim_near_circle=%d\n", c.aim_near_circle ? 1 : 0);
    std::fprintf(f, "aim_visible_only=%d\n", c.aim_visible_only ? 1 : 0);
    std::fprintf(f, "aim_all_enemies=%d\n", c.aim_all_enemies ? 1 : 0);
    std::fprintf(f, "aim_skill_slot=%d\n", c.aim_skill_slot);
    std::fprintf(f, "aim_use_s1=%d\n", c.aim_use_s1 ? 1 : 0);
    std::fprintf(f, "aim_use_s2=%d\n", c.aim_use_s2 ? 1 : 0);
    std::fprintf(f, "aim_use_s3=%d\n", c.aim_use_s3 ? 1 : 0);
    std::fprintf(f, "aim_use_spell=%d\n", c.aim_use_spell ? 1 : 0);
    std::fprintf(f, "aim_show_line=%d\n", c.aim_show_line ? 1 : 0);
    std::fprintf(f, "aim_show_fov=%d\n", c.aim_show_fov ? 1 : 0);
    std::fprintf(f, "aim_show_reticle=%d\n", c.aim_show_reticle ? 1 : 0);
    std::fprintf(f, "aim_fov_deg=%.1f\n", c.aim_fov_deg);
    std::fprintf(f, "aim_max_range=%.2f\n", c.aim_max_range);
    std::fprintf(f, "aim_line_width=%.2f\n", c.aim_line_width);
    std::fprintf(f, "aim_fire_btn=%d\n", c.aim_fire_btn ? 1 : 0);
    std::fprintf(f, "aim_auto_s1=%d\n", c.aim_auto_s1 ? 1 : 0);
    std::fprintf(f, "aim_auto_s2=%d\n", c.aim_auto_s2 ? 1 : 0);
    std::fprintf(f, "aim_auto_s3=%d\n", c.aim_auto_s3 ? 1 : 0);
    std::fprintf(f, "room_show_badge=%d\n", c.room_show_badge ? 1 : 0);
    std::fprintf(f, "aim_s1_x_norm=%.4f\n", c.aim_s1_x_norm);
    std::fprintf(f, "aim_s1_y_norm=%.4f\n", c.aim_s1_y_norm);
    std::fprintf(f, "aim_s2_x_norm=%.4f\n", c.aim_s2_x_norm);
    std::fprintf(f, "aim_s2_y_norm=%.4f\n", c.aim_s2_y_norm);
    std::fprintf(f, "aim_s3_x_norm=%.4f\n", c.aim_s3_x_norm);
    std::fprintf(f, "aim_s3_y_norm=%.4f\n", c.aim_s3_y_norm);
    std::fprintf(f, "aim_sp_x_norm=%.4f\n", c.aim_sp_x_norm);
    std::fprintf(f, "aim_sp_y_norm=%.4f\n", c.aim_sp_y_norm);
    std::fprintf(f, "aim_fire_x_norm=%.4f\n", c.aim_fire_x_norm);
    std::fprintf(f, "aim_fire_y_norm=%.4f\n", c.aim_fire_y_norm);
    std::fprintf(f, "aim_drag_px=%d\n", c.aim_drag_px);
    std::fprintf(f, "aim_auto_hero=%d\n", c.aim_auto_hero ? 1 : 0);
    std::fprintf(f, "aim_proj_speed=%.2f\n", c.aim_proj_speed);
    std::fprintf(f, "aim_windup_ms=%d\n", c.aim_windup_ms);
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
        if (k == "theme_id") c.theme_id = std::clamp(iv, 0, THEME_COUNT - 1);
        else if (k == "ui_alpha") c.ui_alpha = std::clamp(fv, 0.55f, 1.0f);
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
        else if (k == "aim_enabled") c.aim_enabled = (iv != 0);
        else if (k == "aim_target_nearest") c.aim_target_nearest = (iv != 0);
        else if (k == "aim_near_circle") c.aim_near_circle = (iv != 0);
        else if (k == "aim_visible_only" && ver >= 208) c.aim_visible_only = (iv != 0);
        else if (k == "aim_all_enemies") c.aim_all_enemies = (iv != 0);
        else if (k == "aim_skill_slot") c.aim_skill_slot = std::clamp(iv, 0, 2);
        else if (k == "aim_use_s1") c.aim_use_s1 = (iv != 0);
        else if (k == "aim_use_s2") c.aim_use_s2 = (iv != 0);
        else if (k == "aim_use_s3") c.aim_use_s3 = (iv != 0);
        else if (k == "aim_use_spell") c.aim_use_spell = (iv != 0);
        else if (k == "aim_show_line") c.aim_show_line = (iv != 0);
        else if (k == "aim_show_fov") c.aim_show_fov = (iv != 0);
        else if (k == "aim_show_reticle") c.aim_show_reticle = (iv != 0);
        else if (k == "aim_fov_deg" && ver >= 207) c.aim_fov_deg = std::clamp(fv, 90.0f, 360.0f);
        else if (k == "aim_max_range") c.aim_max_range = std::clamp(fv, 6.0f, 30.0f);
        else if (k == "aim_line_width") c.aim_line_width = std::clamp(fv, 1.5f, 6.0f);
        else if (k == "aim_fire_btn" && ver >= 205) c.aim_fire_btn = (iv != 0);
        else if (k == "aim_auto_s1") c.aim_auto_s1 = (iv != 0);
        else if (k == "aim_auto_s2") c.aim_auto_s2 = (iv != 0);
        else if (k == "aim_auto_s3") c.aim_auto_s3 = (iv != 0);
        else if (k == "room_show_badge") c.room_show_badge = (iv != 0);
        else if (k == "aim_s1_x_norm" && ver >= 205) c.aim_s1_x_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "aim_s1_y_norm" && ver >= 205) c.aim_s1_y_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "aim_s2_x_norm" && ver >= 205) c.aim_s2_x_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "aim_s2_y_norm" && ver >= 205) c.aim_s2_y_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "aim_s3_x_norm" && ver >= 205) c.aim_s3_x_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "aim_s3_y_norm" && ver >= 205) c.aim_s3_y_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "aim_sp_x_norm" && ver >= 205) c.aim_sp_x_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "aim_sp_y_norm" && ver >= 205) c.aim_sp_y_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "aim_fire_x_norm" && ver >= 205) c.aim_fire_x_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "aim_fire_y_norm" && ver >= 205) c.aim_fire_y_norm = std::clamp(fv, 0.05f, 0.98f);
        else if (k == "aim_drag_px") c.aim_drag_px = std::clamp(iv, 60, 200);
        else if (k == "aim_auto_hero") c.aim_auto_hero = (iv != 0);
        else if (k == "aim_proj_speed") c.aim_proj_speed = std::clamp(fv, 6.0f, 35.0f);
        else if (k == "aim_windup_ms") c.aim_windup_ms = std::clamp(iv, 0, 850);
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
    c.aim_calib_drag = false;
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
        const bool udown = shared_mt && (g_eng.user_slot_mask.load(std::memory_order_acquire) != 0U);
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
        const bool sdown = shared_mt && (g_eng.user_slot_mask.load(std::memory_order_acquire) != 0U);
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
                            DragCastTrace* out_trace = nullptr) {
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

        // 1. Atomic DOWN on calibrated skill button
        const uint32_t umask0 = g_eng.user_slot_mask.load(std::memory_order_acquire);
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

        ::usleep(16000);

        // Clamp drag radius so DragCast NEVER enters MLBB's top-right X Cancel circle (y < 0.32)!
        float eff_drag = std::clamp(drag_px, 55.0f, 180.0f);
        if (uy_dir < -0.15f) {
            const float max_up = std::max(55.0f, (btn_y_norm * sh) - (0.33f * sh));
            eff_drag = std::min(eff_drag, max_up / (-uy_dir));
        }

        // 2. Smooth 4-step directional drag outward along exact isotropic aim vector
        const float dx_norm = (ux_dir * eff_drag) / sw;
        const float dy_norm = (uy_dir * eff_drag) / sh;
        const float steps[4] = { 0.30f, 0.62f, 0.88f, 1.00f };
        for (float t : steps) {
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
            ::usleep(10000);
        }
        ::usleep(12000);

        // 3. Atomic UP (fires skillshot!)
        const bool sdown = shared_mt && (g_eng.user_slot_mask.load(std::memory_order_acquire) != 0U);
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
    if (!cli.ReadRaw(uaddr, buf, got)) return "";
    if (got < want && std::memchr(buf, '\0', got) == nullptr) {
        if (cli.ReadRaw(uaddr + got, buf + got, want - got)) got = want;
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
                                  MlbbTypeCache& tc) {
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
        if (c0 != 'B' && c0 != 'L' && c0 != 'S' && c0 != 'U') continue;

        std::string cname(cands[i].buf);
        if (cands[i].sz < 23U && cname.size() == cands[i].sz) {
            cname = ReadCString(cli, pairs[cands[i].idx].name_p, 31);
        }

        const bool want_bm  = (tc.cls_bm == 0      && cname == "BattleManager");
        const bool want_lbm = (tc.cls_lbm == 0     && cname == "LogicBattleManager");
        const bool want_sbc = (tc.cls_sbc == 0     && cname == "ShowBattleCamera");
        const bool want_ubm = (tc.cls_ubm == 0     && cname == "UIBattleMgr");
        const bool want_sd  = (tc.cls_sysdata == 0 && cname == "SystemData");
        const bool want_uic = (g_ncam.cls_uicam == 0 && cname == "UICamera");
        if (!want_bm && !want_lbm && !want_sbc && !want_ubm && !want_sd && !want_uic) continue;

        if (IsValidUserAddr(cands[i].ns_p)) {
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

        if (tc.cls_bm && tc.cls_lbm && tc.cls_sbc && tc.cls_sysdata && g_ncam.cls_uicam) return;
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

    auto scan_range = [&](uint64_t tbl, uint32_t start_idx, uint32_t count) {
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
                MatchIl2CppClassChunk(cli, valid, vc, tc);
                if (tc.cls_bm && tc.cls_lbm && tc.cls_sbc && tc.cls_sysdata && g_ncam.cls_uicam) return;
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
                    for (const auto& sp : spans) {
                        tc.ranges_scanned++;
                        scan_range(tc.slot_tables[sp.slot], sp.local_start, sp.count);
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
            scan_range(tc.slot_tables[s], 0U, 65536U);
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
    float sx0 = 0, sy0 = 0, w0 = 0, sxx = 0, syx = 0, wx = 0, sxz = 0, syz = 0, wz = 0;
    const byte_mem::Vec3 px{ self_pos.x + 2.0f, self_pos.y, self_pos.z };
    const byte_mem::Vec3 pz{ self_pos.x, self_pos.y, self_pos.z + 2.0f };
    if (!ProjectMat4(vp, rm, self_pos, sw, sh, sx0, sy0, w0) ||
        !ProjectMat4(vp, rm, px,       sw, sh, sxx, syx, wx) ||
        !ProjectMat4(vp, rm, pz,       sw, sh, sxz, syz, wz)) return out;
    const float a = (sxx - sx0) * 0.5f, b = (sxz - sx0) * 0.5f;
    const float c = (syx - sy0) * 0.5f, d = (syz - sy0) * 0.5f;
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
    const float nx = wdx / wl, nz = wdz / wl;
    const float jx = nx * cb.rx + nz * cb.rz;
    const float jy = -(nx * cb.ux + nz * cb.uz); // Screen +Y is DOWN
    const float jl = std::hypot(jx, jy);
    if (jl < 1e-4f) return false;
    out_jx = jx / jl;
    out_jy = jy / jl;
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
    for (int i = 0; i < n; ++i) {
        if (raw_ents[i].hc < 0 || !IsValidPtr(raw_ents[i].val)) continue;
        const int32_t key = raw_ents[i].key;
        const bool is_retri_key = (key == 20020 || (key >= 23850 && key <= 23853));
        const bool is_retri_sum = (summon_spell_id == 20020 || (summon_spell_id >= 23850 && summon_spell_id <= 23853));
        const bool is_spell = (is_retri_sum && is_retri_key) || (summon_spell_id > 0 && key == summon_spell_id);
        const int32_t rem100 = (key >= 100 && key < 20000) ? (key % 100) : -1;
        const bool is_skill = (rem100 == 10 || rem100 == 20 || rem100 == 30);
        if (!is_spell && !is_skill) continue;
        uint32_t cf[4] = {};
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(raw_ents[i].val) + 0x10ULL, cf, sizeof(cf))) continue;
        float rem_s = 0.0f;
        if (cf[1] > 0U && cf[1] <= 300000U && cf[3] > 0U && frame_ms >= cf[3]) {
            const uint64_t end_ms = static_cast<uint64_t>(cf[3]) + static_cast<uint64_t>(cf[1]);
            if (end_ms > static_cast<uint64_t>(frame_ms)) rem_s = static_cast<float>(end_ms - static_cast<uint64_t>(frame_ms)) * 0.001f;
        }
        if (is_spell)          out.spell_sec = std::max(out.spell_sec, rem_s);
        else if (rem100 == 10) out.s1_sec    = std::max(out.s1_sec, rem_s);
        else if (rem100 == 20) out.s2_sec    = std::max(out.s2_sec, rem_s);
        else if (rem100 == 30) out.ult_sec   = std::max(out.ult_sec, rem_s);
    }
    return out;
}

// =========================================================================
// Exact Port of jni/MLBB_AutoSkill.h Aim Prediction Logic (External Read-Only)
// =========================================================================
struct SkillPredProfile {
    float       speed      = 18.0f;
    float       windup_sec = 0.14f;
    float       max_range  = 16.0f;
    float       max_lead   = 0.90f;
    bool        instant    = false;
    bool        is_global  = false;
    bool        skip_dash  = false;
    const char* label      = "SKILL";
};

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

// Exact port of jni/MLBB_AutoSkill.h::ClassifySkill (per-hero + per-skill slot ballistics)
static SkillPredProfile ResolveJniSkillProfile(int32_t hero_id, int skill_slot, int32_t self_spell,
                                               const OverlayConfig& cfg) {
    if (!cfg.aim_auto_hero) {
        SkillPredProfile m{};
        m.speed      = std::clamp(cfg.aim_proj_speed, 6.0f, 35.0f);
        m.windup_sec = std::clamp(static_cast<float>(cfg.aim_windup_ms) * 0.001f, 0.0f, 0.85f);
        m.max_range  = std::clamp(cfg.aim_max_range, 6.0f, 30.0f);
        m.max_lead   = 1.60f;
        m.label      = "MANUAL";
        return m;
    }
    if (skill_slot == 3) {
        if (self_spell == 20160) return { 22.0f, 0.16f, 160.0f, 2.20f, false, true,  false, "FLAMESHOT" };
        if (self_spell == 20010) return { 99.0f, 0.05f,   4.6f, 0.10f, true,  false, false, "EXECUTE"   };
        return { 20.0f, 0.12f, std::clamp(cfg.aim_max_range, 6.0f, 30.0f), 0.75f, false, false, false, "SPELL" };
    }
    const bool isS1 = (skill_slot == 0);
    const bool isS2 = (skill_slot == 1);
    const bool isS3 = (skill_slot == 2);

    if (hero_id == 115) { // Xavier
        if (isS3) return { 120.0f, 0.82f, 160.0f, 1.35f, true,  true,  false, "XAVIER-ULT" };
        if (isS2) return {  40.0f, 0.22f,   9.5f, 0.65f, false, false, false, "XAVIER-S2"  };
        return           {  18.0f, 0.18f,  11.5f, 0.90f, false, false, false, "XAVIER-S1"  };
    }
    if (hero_id == 63) { // Selena
        return           {  12.5f, 0.22f,  24.0f, 1.65f, false, false, false, "SELENA-ARROW" };
    }
    if (hero_id == 71) { // Kimmy
        if (isS2) return {  24.0f, 0.16f,  10.5f, 0.75f, false, false, false, "KIMMY-S2"  };
        if (isS3) return {  16.0f, 0.26f,  14.5f, 1.10f, false, false, false, "KIMMY-ULT" };
        return           {  20.0f, 0.04f,   8.2f, 0.55f, false, false, false, "KIMMY-GUN" };
    }
    if (hero_id == 10 && isS1)  return { 14.5f, 0.20f, 11.0f, 1.05f, false, false, false, "FRANCO-HOOK" };
    if (hero_id == 31 && isS3)  return { 20.0f, 0.28f,160.0f, 2.40f, false, true,  false, "MOSKOV-ULT"  };
    if (hero_id == 18 && isS3)  return { 80.0f, 0.45f, 16.5f, 0.85f, true,  false, false, "LAYLA-ULT"   };
    if (hero_id == 120) { // Novaria
        if (isS3) return {  18.0f, 0.24f,  22.0f, 1.30f, false, false, false, "NOVARIA-ULT" };
        return           {  21.0f, 0.18f,  19.0f, 1.25f, false, false, false, "NOVARIA-S2"  };
    }
    if (hero_id == 56)  return { 21.0f, 0.12f, 10.5f, 0.80f, false, false, false, "GUSION-S1"  };
    if (hero_id == 79)  return { 22.0f, 0.10f, 10.5f, 0.70f, false, false, false, "GRANGER-S1" };
    if (hero_id == 105) return { 24.0f, 0.12f, 13.5f, 0.85f, false, false, false, "BEATRIX"    };
    if (hero_id == 25)  return { 17.5f, 0.12f,  9.5f, 0.75f, false, false, false, "KAGURA-S1"  };
    if (hero_id == 23)  return { 16.0f, 0.18f, 11.5f, 0.90f, false, false, false, "GORD-S1"    };
    if (hero_id == 5)   return { 17.5f, 0.16f, 10.5f, 0.80f, false, false, false, "NANA-S1"    };
    if (hero_id == 91)  return { 22.0f, 0.24f, 11.5f, 0.85f, false, false, false, "CECILION"   };
    if (hero_id == 13)  return { 22.0f, 0.14f, 11.0f, 0.75f, false, false, false, "CLINT"      };
    if (hero_id == 57)  return { 18.0f, 0.16f, 11.5f, 0.85f, false, false, false, "VALIR-S1"   };
    if (hero_id == 61)  return { 20.0f, 0.14f, 12.0f, 0.85f, false, false, false, "CHANGE"     };
    if (self_spell == 20160 && isS3) return { 22.0f, 0.16f, 160.0f, 2.20f, false, true, false, "FLAMESHOT" };

    // Exact JNI dash-skip list so Auto-Skill never dashes you into towers/enemies
    if ((hero_id == 32 && isS3) || (hero_id == 63 && isS3) || (hero_id == 71 && isS1) ||
        (hero_id == 31 && isS1) || (hero_id == 79 && isS2) || (hero_id == 65 && isS2) ||
        (hero_id == 105 && isS2) || (hero_id == 73 && isS2) || (hero_id == 47 && isS1) ||
        (hero_id == 26 && isS2) || (hero_id == 21 && isS2) || (hero_id == 17 && isS2) ||
        (hero_id == 84 && (isS1 || isS2))) {
        return { 18.0f, 0.14f, std::clamp(cfg.aim_max_range, 6.0f, 30.0f), 0.75f, false, false, true, "DASH-SKIP" };
    }

    return { 18.0f, 0.14f, std::clamp(cfg.aim_max_range, 6.0f, 30.0f), 0.90f, false, false, false, "SKILL" };
}

// Exact port of jni/MLBB_AutoSkill.h::ReadSmoothEntityPos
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

// Exact port of jni/MLBB_AutoSkill.h::IsEntityVisible
static bool IsJniEntityVisible(const byte_mem::Client& cli, uint64_t ent,
                               bool& out_blood, bool& out_sight, bool& out_rend) {
    out_blood = out_sight = out_rend = false;
    cli.Read<bool>(ent + mlbb_ext::kUnityBloodVisible, out_blood);
    cli.Read<bool>(ent + mlbb::ShowEntity::kCanSight, out_sight);
    cli.Read<bool>(ent + mlbb::ShowEntity::kRendererVisible, out_rend);
    return out_blood || out_sight || out_rend;
}

struct EnemyVelTrack {
    byte_mem::Vec3 sample_pos{};
    float vx = 0.0f;
    float vz = 0.0f;
    float last_fx = 0.0f;
    float last_fz = 0.0f;
    float last_spd = 0.0f;
    int64_t sample_ms = 0;
    bool initialized = false;
};
static std::unordered_map<uint64_t, EnemyVelTrack> g_vel_tracks;

static void SolveJniInterceptFromVel(const byte_mem::Vec3& self_pos, const byte_mem::Vec3& cur_pos,
                                     float fx, float fz, const SkillPredProfile& prof,
                                     byte_mem::Vec3& out_pred, float& out_lead_sec, bool& out_in_rng) {
    const float spd  = std::hypot(fx, fz);
    const float dist = std::hypot(cur_pos.x - self_pos.x, cur_pos.z - self_pos.z);

    if (spd < 0.20f) {
        out_pred     = cur_pos;
        out_lead_sec = 0.0f;
        out_in_rng   = (dist <= prof.max_range);
        return;
    }

    const float delay_sec = prof.windup_sec + 0.055f;
    float total_t = 0.0f;
    if (prof.instant) {
        total_t = delay_sec + (dist / 140.0f);
    } else {
        const float s  = std::max(4.0f, prof.speed);
        const float rx = (cur_pos.x + fx * delay_sec) - self_pos.x;
        const float rz = (cur_pos.z + fz * delay_sec) - self_pos.z;
        const float a  = (fx * fx + fz * fz) - (s * s);
        const float b  = 2.0f * (rx * fx + rz * fz);
        const float c  = rx * rx + rz * rz;
        float t_flight = 0.0f;
        if (std::fabs(a) < 1e-4f) {
            if (std::fabs(b) > 1e-4f) t_flight = -c / b;
        } else {
            const float disc = b * b - 4.0f * a * c;
            if (disc >= 0.0f) {
                const float sq = std::sqrt(disc);
                const float t1 = (-b - sq) / (2.0f * a);
                const float t2 = (-b + sq) / (2.0f * a);
                if (t1 > 0.0f && t2 > 0.0f) t_flight = std::min(t1, t2);
                else if (t1 > 0.0f)         t_flight = t1;
                else if (t2 > 0.0f)         t_flight = t2;
            }
        }
        if (t_flight <= 0.0f) t_flight = std::sqrt(std::max(0.0f, c)) / s;
        total_t = t_flight + delay_sec;
    }

    total_t      = std::clamp(total_t, 0.0f, prof.max_lead);
    out_lead_sec = total_t;
    out_pred     = byte_mem::Vec3{ cur_pos.x + fx * total_t, cur_pos.y, cur_pos.z + fz * total_t };
    out_in_rng   = (std::hypot(out_pred.x - self_pos.x, out_pred.z - self_pos.z) <= prof.max_range);
}

// Exact port of jni/MLBB_AutoSkill.h::UpdateAndGetVelocity + SolveAutoIntercept!
static bool ComputeJniSkillLead(uint64_t hero_ptr, const byte_mem::Vec3& cur_pos,
                                const byte_mem::Vec3& move_dir, bool has_mdir,
                                const byte_mem::Vec3& self_pos, int64_t now_ms,
                                const SkillPredProfile& prof,
                                byte_mem::Vec3& out_pred, float& out_lead_sec,
                                float& out_speed_mps, bool& out_in_rng) {
    out_lead_sec = 0.0f;
    out_speed_mps = 0.0f;
    out_in_rng = false;

    auto& vt = g_vel_tracks[hero_ptr];
    if (!vt.initialized) {
        vt.initialized = true;
        vt.sample_pos  = cur_pos;
        vt.sample_ms   = now_ms;
        vt.vx = 0.0f; vt.vz = 0.0f;
    } else if (now_ms > vt.sample_ms) {
        const float dt = static_cast<float>(now_ms - vt.sample_ms) * 0.001f;
        if (dt >= 0.040f) {
            if (dt < 0.60f) {
                const float ivx = (cur_pos.x - vt.sample_pos.x) / dt;
                const float ivz = (cur_pos.z - vt.sample_pos.z) / dt;
                const float spd = std::hypot(ivx, ivz);
                if (spd < 28.0f) {
                    if (spd < 0.18f) {
                        vt.vx *= 0.25f;
                        vt.vz *= 0.25f;
                    } else {
                        vt.vx = vt.vx * 0.35f + ivx * 0.65f;
                        vt.vz = vt.vz * 0.35f + ivz * 0.65f;
                    }
                }
            } else {
                vt.vx = 0.0f; vt.vz = 0.0f;
            }
            vt.sample_pos = cur_pos;
            vt.sample_ms  = now_ms;
        }
    }

    const float meas_spd = std::hypot(vt.vx, vt.vz);
    float fx = vt.vx, fz = vt.vz;
    if (has_mdir && meas_spd > 0.35f) {
        const float dlen = std::hypot(move_dir.x, move_dir.z);
        if (dlen > 0.10f && dlen < 10.0f) {
            fx = vt.vx * 0.78f + (move_dir.x / dlen) * meas_spd * 0.22f;
            fz = vt.vz * 0.78f + (move_dir.z / dlen) * meas_spd * 0.22f;
        }
    } else if (meas_spd < 0.18f) {
        fx = 0.0f; fz = 0.0f;
    }

    vt.last_fx = fx;
    vt.last_fz = fz;
    vt.last_spd = std::hypot(fx, fz);
    out_speed_mps = vt.last_spd;

    SolveJniInterceptFromVel(self_pos, cur_pos, fx, fz, prof, out_pred, out_lead_sec, out_in_rng);
    return true;
}

static bool ComputePerSlotIntercept(uint64_t hero_ptr, const byte_mem::Vec3& cur_pos,
                                    const byte_mem::Vec3& self_pos, const SkillPredProfile& prof,
                                    byte_mem::Vec3& out_pred, float& out_lead_sec, float& out_spd) {
    float fx = 0.0f, fz = 0.0f;
    out_spd = 0.0f;
    auto it = g_vel_tracks.find(hero_ptr);
    if (it != g_vel_tracks.end() && it->second.initialized) {
        fx = it->second.last_fx;
        fz = it->second.last_fz;
        out_spd = it->second.last_spd;
    }
    bool dummy_rng = false;
    SolveJniInterceptFromVel(self_pos, cur_pos, fx, fz, prof, out_pred, out_lead_sec, dummy_rng);
    return true;
}

// Exact port of jni/MLBB_AutoSkill.h::ScoreEnemyTarget
static float ScoreJniEnemyTarget(const EnemySnap& e, bool nearest_mode, float dist_weight = 0.16f) {
    if (nearest_mode) return -e.dist_m;
    const float hp_ratio = static_cast<float>(e.hp) / static_cast<float>(std::max(1, e.hp_max));
    return (1.0f - hp_ratio) * 3.5f - e.dist_m * dist_weight;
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
// Practice-Mode Diagnostic Dumper (Manual Trigger Only)
// =========================================================================
static void DumpMlbbDiagnostics(const byte_mem::Client& cli, const WorldSnapshot& ws,
                                const MlbbTypeCache& tc, const ModuleMaps& logic_m,
                                const ModuleMaps& csharp_m, const ModuleMaps& unity_m) {
    const std::string p_dbg = PathDebugDump();
    FILE* f = std::fopen(p_dbg.c_str(), "wb");
    if (!f) { SetToast("Diag write failed"); return; }

    std::fprintf(f, "=== MLBB External Kernel Diag (Stage 3.3) ===\n");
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
    std::fprintf(f, "AimPred: hasTarget=%d tgt='%s' dist=%.1fm spd=%.2fm/s lead=%.0fms prof='%s' selfHero='%s' casts=%d busy=%d\n",
                 ws.aim_has_target ? 1 : 0, ws.aim_target_name.c_str(),
                 ws.aim_target_dist, ws.aim_target_spd, ws.aim_target_lead * 1000.0f,
                 ws.aim_profile_txt.c_str(), ws.self_hero_name.c_str(), ws.aim_cast_count,
                 g_eng.aim_cast_busy.load(std::memory_order_relaxed) ? 1 : 0);
    {
        AimCastLogEntry ccopy[8]{};
        int ccnt = 0, chead = 0;
        {
            std::lock_guard<std::mutex> clk(g_eng.cast_log_mtx);
            ccnt  = g_eng.cast_log_count;
            chead = g_eng.cast_log_head;
            for (int i = 0; i < 8; ++i) ccopy[i] = g_eng.cast_log[i];
        }
        static const char* kSlNm[4] = { "S1", "S2", "ULT", "SP" };
        std::fprintf(f, "\n--- Aim Cast Log (last %d / total=%d) ---\n",
                     ccnt, g_eng.aim_cast_total.load(std::memory_order_relaxed));
        for (int i = 0; i < ccnt; ++i) {
            const int idx = (chead - ccnt + i + 8) % 8;
            const auto& c = ccopy[idx];
            std::fprintf(f, "  #%d [%s %s %s] tgt='%s' d=%.1fm spd=%.2f lead=%.0fms | self=(%.1f,%.1f) tgt=(%.1f,%.1f) pred=(%.1f,%.1f) | joy=(%+.3f,%+.3f) btn=(%.3f,%.3f) r=%.0f | rot=%d raw=(%d,%d)->(%d,%d) sl=%d um=0x%x hw=%d ok=%d\n",
                         c.seq, c.src, kSlNm[std::clamp(c.slot, 0, 3)], c.prof, c.tgt,
                         c.dist_m, c.vel_spd, c.lead_ms,
                         c.self_pos.x, c.self_pos.z, c.tgt_pos.x, c.tgt_pos.z, c.pred_pos.x, c.pred_pos.z,
                         c.joy_x, c.joy_y, c.btn_x, c.btn_y, c.drag_px,
                         c.tr.rot, c.tr.raw0_x, c.tr.raw0_y, c.tr.raw1_x, c.tr.raw1_y,
                         c.tr.used_slot, c.tr.user_mask, c.tr.hw_slot, c.ok ? 1 : 0);
        }
    }

    std::fprintf(f, "\n--- Live Enemies (%zu) ---\n", ws.enemies.size());
    for (const auto& e : ws.enemies) {
        std::fprintf(f, "  %-16s HP=%d/%d Dist=%.1fm Vis=%d(b=%d,s=%d,r=%d) Spd=%.2f Lead=%.0fms Pos=(%.1f,%.1f,%.1f) Pred=(%.1f,%.1f,%.1f) UV=(%.3f,%.3f)\n",
                     e.name.c_str(), e.hp, e.hp_max, e.dist_m,
                     e.visible ? 1 : 0, e.vis_blood ? 1 : 0, e.vis_sight ? 1 : 0, e.vis_rend ? 1 : 0,
                     e.speed_mps, e.pred_lead_s * 1000.0f,
                     e.world_pos.x, e.world_pos.y, e.world_pos.z,
                     e.pred_pos.x, e.pred_pos.y, e.pred_pos.z, e.radar_u, e.radar_v);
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
        }
    }

    std::fclose(f);
    SetToast("Saved MLBB diag");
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
    auto     last_aim_cast_tp = std::chrono::steady_clock::now() - std::chrono::seconds(5);

    struct AimCastJob {
        int            slot      = 0;
        bool           is_test   = false;
        bool           has_tgt   = false;
        char           src[8]    = "";
        char           prof[20]  = "";
        char           tgt[24]   = "";
        byte_mem::Vec3 self_pos{};
        byte_mem::Vec3 tgt_pos{};
        byte_mem::Vec3 pred_pos{};
        float          dist_m    = 0.0f;
        float          vel_spd   = 0.0f;
        float          lead_ms   = 0.0f;
        float          btn_x     = 0.713f;
        float          btn_y     = 0.876f;
        float          joy_x     = 0.85f;
        float          joy_y     = -0.52f;
        float          drag_px   = 105.0f;
    };
    std::mutex              cast_q_mtx;
    std::condition_variable cast_q_cv;
    bool                    cast_q_stop = false;
    bool                    cast_q_has  = false;
    AimCastJob              cast_q_job{};
    std::thread aim_cast_worker([&]() {
        prctl(PR_SET_NAME, "InputCast", 0, 0, 0);
        while (true) {
            AimCastJob job{};
            {
                std::unique_lock<std::mutex> qlk(cast_q_mtx);
                cast_q_cv.wait(qlk, [&]() { return cast_q_stop || cast_q_has; });
                if (cast_q_stop && !cast_q_has) break;
                job = cast_q_job;
                cast_q_has = false;
            }
            g_eng.aim_cast_busy.store(true, std::memory_order_release);
            DragCastTrace tr{};
            const bool ok = tapper.DragCastNormalized(job.btn_x, job.btn_y, job.joy_x, job.joy_y, job.drag_px, 8, &tr);
            const int seq = g_eng.aim_cast_total.fetch_add(ok ? 1 : 0, std::memory_order_relaxed) + (ok ? 1 : 0);

            AimCastLogEntry le{};
            le.seq = seq;
            le.slot = job.slot;
            std::snprintf(le.src,  sizeof(le.src),  "%s", job.src);
            std::snprintf(le.prof, sizeof(le.prof), "%s", job.prof);
            std::snprintf(le.tgt,  sizeof(le.tgt),  "%s", job.tgt);
            le.self_pos = job.self_pos;
            le.tgt_pos  = job.tgt_pos;
            le.pred_pos = job.pred_pos;
            le.dist_m   = job.dist_m;
            le.vel_spd  = job.vel_spd;
            le.lead_ms  = job.lead_ms;
            le.joy_x    = job.joy_x;
            le.joy_y    = job.joy_y;
            le.btn_x    = job.btn_x;
            le.btn_y    = job.btn_y;
            le.drag_px  = job.drag_px;
            le.tr       = tr;
            le.ok       = ok;
            {
                std::lock_guard<std::mutex> clk(g_eng.cast_log_mtx);
                g_eng.cast_log[g_eng.cast_log_head] = le;
                g_eng.cast_log_head = (g_eng.cast_log_head + 1) % 8;
                if (g_eng.cast_log_count < 8) g_eng.cast_log_count++;
            }
            if (job.is_test) {
                static const char* kSn[4] = { "S1", "S2", "ULT", "Spell" };
                if (ok) {
                    SetToast(job.has_tgt ? (std::string(kSn[std::clamp(job.slot, 0, 3)]) + " -> " + job.tgt)
                                         : (std::string("Test ") + kSn[std::clamp(job.slot, 0, 3)] + " drag sent"));
                } else {
                    SetToast(tapper.Status());
                }
            }
            g_eng.aim_cast_busy.store(false, std::memory_order_release);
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
        g_vel_tracks.clear();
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
        const bool want_work = cfg.esp_enabled || cfg.aim_enabled || cfg.radar_enabled || cfg.retri_enabled || want_bots || want_room ||
                               (cfg.menu_open && (cfg.active_page == 0 || cfg.active_page == 2 || cfg.active_page == 3 || cfg.active_page == 4 || cfg.active_page == 5)) ||
                               (g_eng.aim_fire_slot_req.load(std::memory_order_relaxed) >= 0) ||
                               (g_eng.aim_test_slot_req.load(std::memory_order_relaxed) >= 0) ||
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
                    (g_eng.aim_fire_slot_req.load(std::memory_order_relaxed) >= 0) ||
                    (g_eng.aim_test_slot_req.load(std::memory_order_relaxed) >= 0) ||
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
        const bool want_aim_auto = cfg.aim_enabled && (cfg.aim_auto_s1 || cfg.aim_auto_s2 || cfg.aim_auto_s3);
        const bool need_lbm = cfg.retri_enabled || want_aim_auto || want_bots || want_room ||
                              (cfg.esp_enabled && cfg.esp_cooldowns) ||
                              (cfg.menu_open && (cfg.active_page == 0 || cfg.active_page == 3 || cfg.active_page == 4 || cfg.active_page == 5)) ||
                              dump_req;
        const bool need_sbc = cfg.esp_enabled || cfg.aim_enabled || dump_req;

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
        const bool need_aim_pred   = cfg.aim_enabled;

        if (IsValidPtr(local_player)) {
            ws.self_show_ptr = local_player;
            cli.Read<int32_t>(local_player + mlbb::ShowEntity::kEntityCampType, ws.local_camp);
            if (need_retri_info || need_aim_pred) {
                cli.Read<int32_t>(local_player + mlbb::ShowPlayer::kSummonSkillId, ws.self_spell_id);
                ws.has_retri_spell = IsRetributionSpellId(ws.self_spell_id);
            }
            if (need_retri_info) {
                cli.Read<int32_t>(local_player + mlbb::ShowEntity::kLevel, ws.self_level);
            }
            if (need_aim_pred && cached_self_hero_id == 0) {
                cli.Read<int32_t>(local_player + mlbb::ShowPlayer::kOriginHeroId, cached_self_hero_id);
            }
            bool self_dead = true;
            cli.Read<bool>(local_player + mlbb::ShowEntity::kDeath, self_dead);
            if (ReadSmoothEntityPos(cli, local_player, ws.self_pos)) {
                ws.has_self = !self_dead;
            }
        }
        ws.aim_cast_count = g_eng.aim_cast_total.load(std::memory_order_relaxed);
        if (cached_self_hero_id > 0) ws.self_hero_name = FormatHeroName(static_cast<uint32_t>(cached_self_hero_id));

        // Resolve exact JNI Skill Ballistics profile (jni/MLBB_AutoSkill.h::ClassifySkill)
        SkillPredProfile aim_prof{};
        if (need_aim_pred) {
            aim_prof = ResolveJniSkillProfile(cached_self_hero_id, cfg.aim_skill_slot, ws.self_spell_id, cfg);
            if (!aim_prof.is_global) aim_prof.max_range = std::clamp(cfg.aim_max_range, 6.0f, 30.0f);
            ws.aim_profile_txt = aim_prof.label;
        } else if (!g_vel_tracks.empty()) {
            g_vel_tracks.clear();
        }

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
        if ((cfg.esp_enabled || cfg.aim_enabled) && ws.has_self) {
            // Do NOT hash `lbm` (conditionally read) — prevents wiping g_vel_tracks & camera rescans!
            const uint64_t session_sig =
                (static_cast<uint64_t>(static_cast<uint32_t>(cli.TargetPid())) << 32) ^
                (byte_mem::Client::UntagUserPtr(bm) * 1315423911ULL) ^
                byte_mem::Client::UntagUserPtr(local_player);
            if (g_eng.last_cam_session_sig != session_sig) {
                g_eng.last_cam_session_sig = session_sig;
                cam_state.valid = false;
                g_ncam.ResetMatch();
                g_vel_tracks.clear();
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

        const bool need_any_cd = cfg.retri_enabled || want_aim_auto || (cfg.esp_enabled && cfg.esp_cooldowns);
        uint32_t live_frame_ms = 0;
        if (need_any_cd && IsValidPtr(lbm)) {
            cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(lbm) + 0x13CULL, live_frame_ms);
        }
        const int64_t track_now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start.time_since_epoch()).count();
        const HeroCooldowns self_cds = ((cfg.retri_enabled || want_aim_auto) && IsValidPtr(local_player) && live_frame_ms > 0U)
            ? ReadHeroCooldowns(cli, local_player, ws.self_spell_id, live_frame_ms) : HeroCooldowns{};
        const bool self_retri_ready = (!self_cds.valid || self_cds.spell_sec <= 0.05f);
        ws.aim_s1_ready = (!self_cds.valid || self_cds.s1_sec  <= 0.08f);
        ws.aim_s2_ready = (!self_cds.valid || self_cds.s2_sec  <= 0.08f);
        ws.aim_s3_ready = (!self_cds.valid || self_cds.ult_sec <= 0.08f);

        // 5. Read Enemy Heroes — ONLY when an enemy-using feature is actually ON!
        const bool need_enemies_esp = cfg.esp_enabled && (cfg.esp_enemy_callout || cfg.esp_snaplines ||
                                      cfg.esp_offscreen || cfg.esp_360_ring || cfg.esp_cooldowns);
        const bool need_enemies_retri = cfg.retri_enabled && (cfg.retri_enemy_only || cfg.retri_contest_hud || cfg.retri_sniper_mode || cfg.retri_contest_lead);
        const bool need_enemies = need_enemies_esp || cfg.aim_enabled || cfg.radar_enabled || need_enemies_retri || dump_req;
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
                    // Exact JNI Visibility + 40ms EMA Velocity + kMoveDir Fusion + Quadratic Intercept
                    if ((need_aim_pred || dump_req) && ws.has_self) {
                        es.visible = IsJniEntityVisible(cli, hero, es.vis_blood, es.vis_sight, es.vis_rend);
                        byte_mem::Vec3 mdir{};
                        const bool has_mdir = cli.Read(hero + mlbb::ShowEntity::kMoveDir, mdir) &&
                                              std::isfinite(mdir.x) && std::isfinite(mdir.z);
                        es.has_pred = ComputeJniSkillLead(hero, pos, mdir, has_mdir, ws.self_pos,
                                                          track_now_ms, aim_prof,
                                                          es.pred_pos, es.pred_lead_s, es.speed_mps, es.pred_in_rng);
                    }
                    ws.enemies.push_back(std::move(es));
                }
            }
        }

        // 5b. Exact JNI Aim Prediction Target Selector (ScoreEnemyTarget + VisibleOnly + Optional Quick-Cast)
        if (cfg.aim_enabled && ws.has_self) {
            const float eff_max_rng = aim_prof.is_global ? 160.0f : std::clamp(cfg.aim_max_range, 6.0f, 30.0f);
            const EnemySnap* best_en = nullptr;
            float best_score = -1e9f;

            for (const auto& en : ws.enemies) {
                if (cfg.aim_visible_only && !en.visible) continue;
                if (en.dist_m > eff_max_rng) continue;
                const float sc = ScoreJniEnemyTarget(en, cfg.aim_target_nearest, 0.16f);
                if (sc > best_score) {
                    best_score = sc;
                    best_en = &en;
                }
            }

            if (best_en) {
                ws.aim_has_target  = true;
                ws.aim_target_ptr  = best_en->hero_ptr;
                ws.aim_target_name = best_en->name;
                ws.aim_target_pos  = best_en->world_pos;
                ws.aim_pred_pos    = best_en->has_pred ? best_en->pred_pos : best_en->world_pos;
                ws.aim_target_dist = best_en->dist_m;
                ws.aim_target_lead = best_en->has_pred ? best_en->pred_lead_s : 0.0f;
                ws.aim_target_spd  = best_en->speed_mps;
                ws.aim_has_lead    = (ws.aim_target_lead > 0.02f && best_en->speed_mps >= 0.25f);
            }

            // 1-Tap Quick-Cast Bar, Test Button, OR Hands-Free Auto Skill 1/2/3 (PHYS-MT, zero EVIOCGRAB!)
            const int req_test_slot = g_eng.aim_test_slot_req.exchange(-1, std::memory_order_acq_rel);
            const int req_fire_slot = g_eng.aim_fire_slot_req.exchange(-1, std::memory_order_acq_rel);
            int auto_slot = -1;
            const int64_t since_cast_ms = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_aim_cast_tp).count();
            if (want_aim_auto && !cfg.menu_open && !cfg.aim_calib_drag && !cfg.retri_calib_drag &&
                ws.aim_has_target && since_cast_ms >= 550) {
                const bool want_s[3]  = { cfg.aim_auto_s1, cfg.aim_auto_s2, cfg.aim_auto_s3 };
                const bool ready_s[3] = { ws.aim_s1_ready, ws.aim_s2_ready, ws.aim_s3_ready };
                const int  order[3]   = { 1, 2, 0 }; // Exact JNI priority order (S2 -> ULT -> S1)
                for (int sl : order) {
                    if (!want_s[sl] || !ready_s[sl]) continue;
                    const SkillPredProfile sp = ResolveJniSkillProfile(cached_self_hero_id, sl, ws.self_spell_id, cfg);
                    if (sp.skip_dash) continue;
                    const float slot_rng = sp.is_global ? 160.0f : std::min(sp.max_range, eff_max_rng);
                    if (ws.aim_target_dist <= slot_rng) { auto_slot = sl; break; }
                }
            }
            const int cast_slot = (req_test_slot >= 0) ? req_test_slot
                                : (req_fire_slot >= 0) ? req_fire_slot
                                                       : auto_slot;
            if (cast_slot >= 0 && (ws.aim_has_target || req_test_slot >= 0) &&
                !g_eng.aim_cast_busy.load(std::memory_order_acquire)) {
                const float bx_tbl[4] = { cfg.aim_s1_x_norm, cfg.aim_s2_x_norm, cfg.aim_s3_x_norm, cfg.aim_sp_x_norm };
                const float by_tbl[4] = { cfg.aim_s1_y_norm, cfg.aim_s2_y_norm, cfg.aim_s3_y_norm, cfg.aim_sp_y_norm };
                const int cs = std::clamp(cast_slot, 0, 3);
                SkillPredProfile cast_prof = ResolveJniSkillProfile(cached_self_hero_id, cs, ws.self_spell_id, cfg);
                if (!cast_prof.is_global) cast_prof.max_range = std::clamp(cfg.aim_max_range, 6.0f, 30.0f);

                byte_mem::Vec3 cast_pred = ws.aim_pred_pos;
                float cast_lead_s = ws.aim_target_lead;
                float cast_spd = ws.aim_target_spd;
                if (ws.aim_has_target && ws.aim_target_ptr != 0ULL) {
                    ComputePerSlotIntercept(ws.aim_target_ptr, ws.aim_target_pos, ws.self_pos,
                                            cast_prof, cast_pred, cast_lead_s, cast_spd);
                }

                float d_sx = 0.85f, d_sy = -0.52f;
                bool dir_ok = (req_test_slot >= 0);
                if (ws.aim_has_target && ws.cam.valid) {
                    const CamGroundBasis cb = ComputeCameraGroundBasis(ws.cam.vp, ws.cam.row_major, ws.self_pos, sw, sh);
                    if (WorldDirToIsotropicJoy(cb, cast_pred.x - ws.self_pos.x, cast_pred.z - ws.self_pos.z, d_sx, d_sy)) {
                        dir_ok = true;
                    }
                }
                if (dir_ok && std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_aim_cast_tp).count() >= 180) {
                    last_aim_cast_tp = loop_start;
                    AimCastJob job{};
                    job.slot     = cs;
                    job.is_test  = (req_test_slot >= 0);
                    job.has_tgt  = ws.aim_has_target;
                    std::snprintf(job.src,  sizeof(job.src),  "%s", (req_test_slot >= 0) ? "TEST" : (req_fire_slot >= 0 ? "QBTN" : "AUTO"));
                    std::snprintf(job.prof, sizeof(job.prof), "%s", cast_prof.label ? cast_prof.label : "SKILL");
                    std::snprintf(job.tgt,  sizeof(job.tgt),  "%s", ws.aim_has_target ? ws.aim_target_name.c_str() : "NONE");
                    job.self_pos = ws.self_pos;
                    job.tgt_pos  = ws.aim_target_pos;
                    job.pred_pos = cast_pred;
                    job.dist_m   = ws.aim_target_dist;
                    job.vel_spd  = cast_spd;
                    job.lead_ms  = cast_lead_s * 1000.0f;
                    job.btn_x    = bx_tbl[cs];
                    job.btn_y    = by_tbl[cs];
                    job.joy_x    = d_sx;
                    job.joy_y    = d_sy;
                    job.drag_px  = static_cast<float>(cfg.aim_drag_px);
                    {
                        std::lock_guard<std::mutex> qlk(cast_q_mtx);
                        if (!cast_q_has) {
                            cast_q_job = job;
                            cast_q_has = true;
                        }
                    }
                    cast_q_cv.notify_one();
                }
            } else if (req_fire_slot >= 0 && !ws.aim_has_target) {
                SetToast("No visible enemy in range", 1100);
            }
        } else {
            g_eng.aim_fire_slot_req.store(-1, std::memory_order_relaxed);
            if (g_eng.aim_test_slot_req.exchange(-1, std::memory_order_acq_rel) >= 0) {
                SetToast("Enable Aim Prediction first");
            }
        }

        // 6. Read Jungle Monsters + Fixed Lord/Wanderer Filter + 1000Hz Counter-Skill Sniper Auto-Retri
        bool retri_hot_zone = false;
        const bool enemy_cast_hot = (loop_start < enemy_cast_until_tp);
        ws.retri_enemy_casted = enemy_cast_hot;

        const bool need_monsters = cfg.retri_enabled || (cfg.esp_enabled && cfg.esp_jungle_callout) ||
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

        if (g_eng.dump_debug_req.exchange(false, std::memory_order_acq_rel)) {
            DumpMlbbDiagnostics(cli, ws, tc, logic_maps, csharp_maps, unity_maps);
        }

        {
            std::lock_guard<std::mutex> lk(g_eng.snap_mtx);
            g_eng.snap = std::move(ws);
        }

        // Adaptive Hz: 2ms in active Retri hot/sniper zone (+ 1ms BatchRead burst), 10ms (100Hz) 3D ESP, 16ms cruising Retri, 30ms Radar/Bot-only!
        const int sleep_ms = (retri_hot_zone || enemy_cast_hot) ? 2
                           : (cfg.esp_enabled || cfg.aim_enabled) ? 10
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
    if (aim_cast_worker.joinable()) aim_cast_worker.join();
    tapper.Close();
}

// =========================================================================
// StudioUI Helpers & Theme Palettes (Zero Blur, Crisp Rounded Cards)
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

static inline bool IsDarkStudioTheme(int id) { return id != THEME_WHITE_SKY; }

static inline ImU32 ThemeAccentCol(int id) {
    switch (id) {
        case THEME_FRIEREN_DAWN:    return IM_COL32(92, 168, 255, 255);
        case THEME_FRIEREN_SKY:     return IM_COL32(229, 32, 48, 255);
        case THEME_FRIEREN_NIGHT:   return IM_COL32(158, 122, 255, 255);
        case THEME_CHRONICLE_AMBER: return IM_COL32(242, 164, 56, 255);
        case THEME_WINTER_SNOW:     return IM_COL32(72, 204, 238, 255);
        case THEME_EMERALD_GLADE:   return IM_COL32(64, 214, 146, 255);
        case THEME_WHITE_SKY:       return IM_COL32(59, 130, 246, 255);
        case THEME_SAKURA:          return IM_COL32(244, 102, 164, 255);
        default:                    return IM_COL32(158, 122, 255, 255);
    }
}

static inline const char* ThemeName(int id) {
    static const char* kNames[THEME_COUNT] = {
        "Ocean", "Obsidian", "Violet", "Amber", "Frost", "Emerald", "Light", "Sakura"
    };
    return kNames[std::clamp(id, 0, THEME_COUNT - 1)];
}

static inline ImU32 HpColorFromPct(float pct) {
    if (pct > 0.55f) return IM_COL32(62, 232, 132, 255);
    if (pct > 0.28f) return IM_COL32(252, 194, 52, 255);
    return IM_COL32(246, 56, 86, 255);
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

static void DrawJniPredictReticle(ImDrawList* dl, float sw, float sh, float S,
                                  const ImVec2& pT, bool t_ok, const ImVec2& pP,
                                  bool has_lead, bool near_mode, const char* badge_txt) {
    const ImU32 col = near_mode ? IM_COL32(255, 168, 52, 248)
                    : has_lead  ? IM_COL32(72, 236, 255, 248)
                                : IM_COL32(110, 246, 152, 248);

    if (has_lead && t_ok && std::hypot(pP.x - pT.x, pP.y - pT.y) > 4.0f) {
        dl->AddCircleFilled(pT, 3.8f * S, IM_COL32(255, 255, 255, 215), 12);
        dl->AddLine(pT, pP, IM_COL32(0, 0, 0, 190), 3.6f);
        dl->AddLine(pT, pP, col, 2.0f);
    }

    const float r = 11.5f * S;
    dl->AddCircleFilled(pP, r, WithAlphaU32(col, 0.14f), 22);
    dl->AddCircle(pP, r, IM_COL32(0, 0, 0, 210), 22, 3.4f);
    dl->AddCircle(pP, r, col, 22, 1.9f);
    dl->AddLine(ImVec2(pP.x - r - 4.5f * S, pP.y), ImVec2(pP.x - 4.0f * S, pP.y), col, 1.7f);
    dl->AddLine(ImVec2(pP.x + 4.0f * S, pP.y), ImVec2(pP.x + r + 4.5f * S, pP.y), col, 1.7f);
    dl->AddLine(ImVec2(pP.x, pP.y - r - 4.5f * S), ImVec2(pP.x, pP.y - 4.0f * S), col, 1.7f);
    dl->AddLine(ImVec2(pP.x, pP.y + 4.0f * S), ImVec2(pP.x, pP.y + r + 4.5f * S), col, 1.7f);
    dl->AddCircleFilled(pP, 2.6f * S, IM_COL32(255, 255, 255, 255), 10);

    if (badge_txt && badge_txt[0]) {
        const float lpx = 11.8f * S;
        const ImVec2 ts = CalcFontSz(badge_txt, lpx, true);
        const float tx = std::clamp(pP.x - ts.x * 0.5f, 8.0f, std::max(8.0f, sw - ts.x - 8.0f));
        const float ty = std::clamp(pP.y - r - ts.y - 7.0f * S, 8.0f, std::max(8.0f, sh - ts.y - 8.0f));
        dl->AddRectFilled(ImVec2(tx - 6.0f, ty - 2.5f), ImVec2(tx + ts.x + 6.0f, ty + ts.y + 2.5f),
                          IM_COL32(10, 12, 18, 215), 5.0f);
        DrawUiText(dl, ImVec2(tx, ty), lpx, col, badge_txt, true);
    }
}

static void RenderMlbbAimOverlay(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh, float S) {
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

    if (!cfg.aim_enabled || !ws.in_battle || !ws.has_self || !ws.cam.valid) return;

    float self_sx = 0.0f, self_sy = 0.0f, self_w = 0.0f;
    const bool has_self_scr = ProjectMat4(ws.cam.vp, ws.cam.row_major, ws.self_pos, sw, sh, self_sx, self_sy, self_w);

    const ImU32 ring_col  = cfg.aim_target_nearest ? IM_COL32(255, 168, 52, 200) : IM_COL32(72, 236, 255, 200);
    const ImU32 ring_fill = cfg.aim_target_nearest ? IM_COL32(255, 168, 52, 16)  : IM_COL32(72, 236, 255, 16);
    const ImU32 line_core = cfg.aim_target_nearest ? IM_COL32(255, 184, 68, 250) : IM_COL32(72, 240, 255, 250);
    const ImU32 line_glow = cfg.aim_target_nearest ? IM_COL32(255, 168, 52, 70)  : IM_COL32(56, 238, 255, 70);

    // 1. 3D Ground Range / FOV Arc (90..360 deg; 360 = clean full circle around hero!)
    if (cfg.aim_show_fov && has_self_scr) {
        const float fov_deg = std::clamp(cfg.aim_fov_deg, 90.0f, 360.0f);
        const bool  is_360  = (fov_deg >= 359.0f) || !ws.aim_has_target;
        const float vis_r   = std::clamp(cfg.aim_max_range, 5.0f, 18.0f);
        const float base_a  = ws.aim_has_target
                            ? std::atan2(ws.aim_pred_pos.z - ws.self_pos.z, ws.aim_pred_pos.x - ws.self_pos.x)
                            : 0.0f;
        const float half_r  = (fov_deg * 0.5f) * 0.0174532925f;
        const int   segs    = is_360 ? 48 : std::max(16, static_cast<int>(fov_deg / 6.0f));

        std::vector<ImVec2> pts;
        pts.reserve(static_cast<size_t>(segs) + 3U);
        if (!is_360) pts.push_back(ImVec2(self_sx, self_sy));
        for (int i = 0; i <= segs; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(segs);
            const float a = is_360 ? (t * 6.2831853f) : (base_a - half_r + t * 2.0f * half_r);
            const byte_mem::Vec3 wp{ ws.self_pos.x + std::cos(a) * vis_r, ws.self_pos.y, ws.self_pos.z + std::sin(a) * vis_r };
            float px = 0.0f, py = 0.0f, pw = 0.0f;
            if (ProjectMat4(ws.cam.vp, ws.cam.row_major, wp, sw, sh, px, py, pw)) pts.push_back(ImVec2(px, py));
        }
        if (pts.size() >= 3U) {
            if (!is_360) {
                for (size_t i = 1; i + 1 < pts.size(); ++i) dl->AddTriangleFilled(pts[0], pts[i], pts[i + 1], ring_fill);
                dl->AddLine(pts[0], pts[1], ring_col, 1.8f);
                dl->AddLine(pts[0], pts.back(), ring_col, 1.8f);
                dl->AddPolyline(pts.data() + 1, static_cast<int>(pts.size() - 1), ring_col, ImDrawFlags_None, 2.0f);
            } else {
                dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), ring_col, ImDrawFlags_Closed, 1.9f);
            }
        }
    }

    // 2. Optional Secondary Reticles on ALL visible in-range enemies
    if (cfg.aim_show_reticle && cfg.aim_all_enemies) {
        const float max_r = std::clamp(cfg.aim_max_range, 6.0f, 30.0f);
        for (const auto& e : ws.enemies) {
            if (ws.aim_has_target && e.hero_ptr == ws.aim_target_ptr) continue;
            if (cfg.aim_visible_only && !e.visible) continue;
            if (e.dist_m > max_r) continue;
            float tsx = 0, tsy = 0, tw = 0, psx = 0, psy = 0, pw = 0;
            const byte_mem::Vec3 ap = e.has_pred ? e.pred_pos : e.world_pos;
            const bool t_ok = ProjectMat4(ws.cam.vp, ws.cam.row_major, e.world_pos, sw, sh, tsx, tsy, tw);
            const bool p_ok = ProjectMat4(ws.cam.vp, ws.cam.row_major, ap, sw, sh, psx, psy, pw);
            if (!p_ok || psx < -40.0f || psx > sw + 40.0f || psy < -40.0f || psy > sh + 40.0f) continue;
            const bool has_ld = (e.has_pred && e.pred_lead_s > 0.02f && e.speed_mps >= 0.25f);
            char lbl[48];
            if (has_ld) std::snprintf(lbl, sizeof(lbl), "%.0fm +%.0fms", e.dist_m, e.pred_lead_s * 1000.0f);
            else        std::snprintf(lbl, sizeof(lbl), "%.0fm", e.dist_m);
            DrawJniPredictReticle(dl, sw, sh, S * 0.85f, ImVec2(tsx, tsy), t_ok, ImVec2(psx, psy), has_ld, false, lbl);
        }
    }

    if (!ws.aim_has_target) return;

    float esx = 0.0f, esy = 0.0f, ew = 0.0f;
    float psx = 0.0f, psy = 0.0f, pw = 0.0f;
    const bool e_ok = ProjectMat4(ws.cam.vp, ws.cam.row_major, ws.aim_target_pos, sw, sh, esx, esy, ew);
    const bool p_ok = ProjectMat4(ws.cam.vp, ws.cam.row_major, ws.aim_pred_pos,   sw, sh, psx, psy, pw);
    const bool p_on = p_ok && psx >= 0.0f && psx <= sw && psy >= 0.0f && psy <= sh;

    // 3. Glowing Aim Lock Line from Hero -> Predicted Intercept (works on-screen & off-screen!)
    if (cfg.aim_show_line && has_self_scr) {
        const float lw = std::clamp(cfg.aim_line_width, 1.5f, 6.0f);
        ImVec2 end_pt(psx, psy);
        bool have_end = p_on;
        if (!have_end) {
            const float wdx = ws.aim_pred_pos.x - ws.self_pos.x;
            const float wdz = ws.aim_pred_pos.z - ws.self_pos.z;
            const float wdl = std::hypot(wdx, wdz);
            if (wdl > 0.1f) {
                const byte_mem::Vec3 sp{ ws.self_pos.x + (wdx / wdl) * 3.0f, ws.self_pos.y, ws.self_pos.z + (wdz / wdl) * 3.0f };
                float sx1 = 0.0f, sy1 = 0.0f, w1 = 0.0f;
                if (ProjectMat4(ws.cam.vp, ws.cam.row_major, sp, sw, sh, sx1, sy1, w1)) {
                    const float rdx = sx1 - self_sx, rdy = sy1 - self_sy;
                    const float rl = std::hypot(rdx, rdy);
                    if (rl > 1.0f) {
                        const float ray_len = std::min(sw, sh) * 0.42f;
                        end_pt = ImVec2(std::clamp(self_sx + (rdx / rl) * ray_len, 24.0f, sw - 24.0f),
                                        std::clamp(self_sy + (rdy / rl) * ray_len, 24.0f, sh - 24.0f));
                        have_end = true;
                    }
                }
            }
        }
        if (have_end) {
            dl->AddLine(ImVec2(self_sx, self_sy), end_pt, line_glow, lw + 5.0f);
            dl->AddLine(ImVec2(self_sx, self_sy), end_pt, line_core, lw);
            dl->AddCircleFilled(ImVec2(self_sx, self_sy), 4.2f * S, line_core, 12);
        }
    }

    // 4. Primary JNI Prediction Reticle (`AUTO[N/L] Xm +Yms`)
    if (cfg.aim_show_reticle && p_on) {
        const char* m_tag = cfg.aim_target_nearest ? "N" : "L";
        char lbl[64];
        if (ws.aim_has_lead) {
            std::snprintf(lbl, sizeof(lbl), "AUTO[%s] %.0fm +%.0fms",
                          m_tag, ws.aim_target_dist, ws.aim_target_lead * 1000.0f);
        } else {
            std::snprintf(lbl, sizeof(lbl), "AUTO[%s] %.0fm", m_tag, ws.aim_target_dist);
        }
        DrawJniPredictReticle(dl, sw, sh, S, ImVec2(esx, esy), e_ok, ImVec2(psx, psy),
                              ws.aim_has_lead, cfg.aim_target_nearest, lbl);
    }
}

static void DrawRetriAndAimControls(const WorldSnapshot& ws, OverlayConfig& cfg, float sw, float sh, float S) {
    if (cfg.retri_calib_drag) {
        DrawDraggableButtonRing("##retri_calib_ring", "##retri_calib_drag_btn", "RETRI",
                                cfg.retri_btn_x_norm, cfg.retri_btn_y_norm,
                                IM_COL32(62, 255, 148, 245), IM_COL32(16, 48, 30, 120), sw, sh, S);
    }
    if (cfg.aim_calib_drag) {
        DrawDraggableButtonRing("##aim_s1_ring", "##aim_s1_drag", "SKILL 1",
                                cfg.aim_s1_x_norm, cfg.aim_s1_y_norm,
                                IM_COL32(56, 238, 255, 248), IM_COL32(12, 42, 54, 125), sw, sh, S);
        DrawDraggableButtonRing("##aim_s2_ring", "##aim_s2_drag", "SKILL 2",
                                cfg.aim_s2_x_norm, cfg.aim_s2_y_norm,
                                IM_COL32(168, 128, 255, 248), IM_COL32(34, 20, 58, 125), sw, sh, S);
        DrawDraggableButtonRing("##aim_s3_ring", "##aim_s3_drag", "ULT",
                                cfg.aim_s3_x_norm, cfg.aim_s3_y_norm,
                                IM_COL32(255, 196, 56, 248), IM_COL32(54, 36, 12, 125), sw, sh, S);
        if (cfg.aim_use_spell) {
            DrawDraggableButtonRing("##aim_sp_ring", "##aim_sp_drag", "SPELL",
                                    cfg.aim_sp_x_norm, cfg.aim_sp_y_norm,
                                    IM_COL32(246, 98, 128, 248), IM_COL32(54, 16, 28, 125), sw, sh, S);
        }
        if (cfg.aim_fire_btn) {
            DrawDraggableButtonRing("##aim_fire_ring", "##aim_fire_drag", "QUICK BAR",
                                    cfg.aim_fire_x_norm, cfg.aim_fire_y_norm,
                                    IM_COL32(92, 246, 168, 248), IM_COL32(14, 48, 32, 125), sw, sh, S);
        }
    }

    // Floating JNI Nearby Target Toggle Circle (ported from jni/Main.cpp!)
    if (cfg.aim_enabled && cfg.aim_near_circle && !cfg.menu_open && !cfg.aim_calib_drag && ws.in_battle) {
        static float s_nx = 0.08f, s_ny = 0.48f;
        static bool s_ndrag = false;
        const float rad = 30.0f * S, winD = rad * 2.0f + 12.0f * S;
        const float cx = std::clamp(s_nx * sw, rad + 6.0f, sw - rad - 6.0f);
        const float cy = std::clamp(s_ny * sh, rad + 6.0f, sh - rad - 6.0f);
        const ImVec2 wp(cx - winD * 0.5f, cy - winD * 0.5f);
        ImGui::SetNextWindowPos(wp, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(winD, winD), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::Begin("##aim_near_toggle", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::SetCursorScreenPos(wp);
            ImGui::InvisibleButton("##aim_near_btn", ImVec2(winD, winD));
            if (ImGui::IsItemActivated()) s_ndrag = false;
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 8.0f * S)) {
                s_ndrag = true;
                s_nx = std::clamp((cx + ImGui::GetIO().MouseDelta.x) / std::max(1.0f, sw), 0.04f, 0.96f);
                s_ny = std::clamp((cy + ImGui::GetIO().MouseDelta.y) / std::max(1.0f, sh), 0.06f, 0.94f);
            }
            if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) && !s_ndrag) {
                cfg.aim_target_nearest = !cfg.aim_target_nearest;
                SetToast(cfg.aim_target_nearest ? "Target: NEAREST" : "Target: LOWEST HP", 1100);
            }
            ImDrawList* d = ImGui::GetWindowDrawList();
            const ImVec2 c(cx, cy);
            const ImU32 rc = cfg.aim_target_nearest ? IM_COL32(255, 168, 52, 245) : IM_COL32(72, 236, 255, 245);
            d->AddCircleFilled(c, rad, IM_COL32(12, 16, 26, 215), 28);
            d->AddCircle(c, rad, rc, 28, 2.2f);
            const char* t1 = cfg.aim_target_nearest ? "NEAR" : "LOW";
            const char* t2 = cfg.aim_target_nearest ? "ON" : "HP";
            const ImVec2 s1 = CalcFontSz(t1, 11.2f * S, true);
            const ImVec2 s2 = CalcFontSz(t2, 10.5f * S, true);
            DrawUiText(d, ImVec2(c.x - s1.x * 0.5f, c.y - s1.y + 1.0f), 11.2f * S, rc, t1, true);
            DrawUiText(d, ImVec2(c.x - s2.x * 0.5f, c.y + 2.0f),        10.5f * S, IM_COL32(246, 248, 255, 240), t2, true);
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    // Optional Floating Quick-Cast Bar (multi-skill S1/S2/U buttons — OFF by default!)
    if (cfg.aim_enabled && cfg.aim_fire_btn && !cfg.menu_open && !cfg.aim_calib_drag && ws.in_battle) {
        int active_slots[4]; int n_btns = 0;
        if (cfg.aim_use_s1)    active_slots[n_btns++] = 0;
        if (cfg.aim_use_s2)    active_slots[n_btns++] = 1;
        if (cfg.aim_use_s3)    active_slots[n_btns++] = 2;
        if (cfg.aim_use_spell) active_slots[n_btns++] = 3;
        if (n_btns > 0) {
            const float btnD = 54.0f * S, gap = 8.0f * S;
            const float winW = n_btns * btnD + (n_btns - 1) * gap + 12.0f * S;
            const float winH = btnD + 12.0f * S;
            const float cx = std::clamp(cfg.aim_fire_x_norm * sw, winW * 0.5f + 6.0f, sw - winW * 0.5f - 6.0f);
            const float cy = std::clamp(cfg.aim_fire_y_norm * sh, winH * 0.5f + 6.0f, sh - winH * 0.5f - 6.0f);
            const ImVec2 wp(cx - winW * 0.5f, cy - winH * 0.5f);

            ImGui::SetNextWindowPos(wp, ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
            if (ImGui::Begin("##aim_quick_bar", nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                ImDrawList* d = ImGui::GetWindowDrawList();
                static const char* kLbls[4] = { "S1", "S2", "ULT", "SP" };
                const ImU32 kCols[4] = {
                    IM_COL32(56, 238, 255, 245), IM_COL32(168, 128, 255, 245),
                    IM_COL32(255, 196, 56, 245), IM_COL32(246, 98, 128, 245)
                };
                for (int bi = 0; bi < n_btns; ++bi) {
                    const int sk = active_slots[bi];
                    const float bx = wp.x + 6.0f * S + bi * (btnD + gap);
                    const float by = wp.y + 6.0f * S;
                    char bid[32];
                    std::snprintf(bid, sizeof(bid), "##aim_qbtn_%d", sk);
                    ImGui::SetCursorScreenPos(ImVec2(bx, by));
                    ImGui::InvisibleButton(bid, ImVec2(btnD, btnD));
                    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(0)) {
                        g_eng.aim_fire_slot_req.store(sk, std::memory_order_release);
                    }
                    const ImVec2 c(bx + btnD * 0.5f, by + btnD * 0.5f);
                    const ImU32 ring = ws.aim_has_target ? kCols[sk] : IM_COL32(140, 152, 180, 170);
                    d->AddCircleFilled(c, btnD * 0.5f, IM_COL32(14, 18, 30, 215), 28);
                    d->AddCircle(c, btnD * 0.5f, ring, 28, 2.2f);
                    const float fpx = 13.0f * S;
                    const ImVec2 ts = CalcFontSz(kLbls[sk], fpx, true);
                    DrawUiText(d, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), fpx, ring, kLbls[sk], true);
                }
            }
            ImGui::End();
            ImGui::PopStyleVar(2);
        }
    }
}

// =========================================================================
// StudioUI Widgets + Dual-Pane Control Center + Dynamic Island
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
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 ink = WithAlphaU32(IsDarkStudioTheme(cfg.theme_id) ? IM_COL32(244, 247, 255, 255) : IM_COL32(24, 30, 44, 255), op);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float h = 30.0f * S, cy = p.y + h * 0.5f;
    d->AddRectFilled(ImVec2(p.x, cy - 8.0f * S), ImVec2(p.x + 4.5f * S, cy + 8.0f * S), WithAlphaU32(acc, op), 2.5f);
    const ImVec2 ts = CalcFontSz(title, 13.8f * S, true);
    DrawUiText(d, ImVec2(p.x + 12.0f * S, cy - ts.y * 0.5f), 13.8f * S, ink, title, true);
    d->AddLine(ImVec2(p.x + 20.0f * S + ts.x, cy), ImVec2(p.x + w, cy), WithAlphaU32(acc, 0.34f * op), 1.2f);
    ImGui::Dummy(ImVec2(w, h + 6.0f * S));
}

static bool DrawToggleRow(const char* id, const char* title, const char* desc, bool* val,
                          float w, float S, const OverlayConfig& cfg, const TouchScrollState& sc) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(246, 248, 255, 255) : IM_COL32(22, 28, 42, 255), 0.98f * op);
    const ImU32 mut = WithAlphaU32(dark ? IM_COL32(158, 168, 192, 255) : IM_COL32(114, 124, 144, 255), 0.94f * op);
    const ImU32 cardBg = WithAlphaU32(dark ? IM_COL32(22, 26, 40, 255) : IM_COL32(248, 250, 255, 255), 0.92f * op);

    const float h = 56.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);
    if (tap) *val = !(*val);

    d->AddRectFilled(p, q, cardBg, 13.0f * S);
    d->AddRect(p, q, WithAlphaU32(*val ? acc : mut, (*val ? 0.45f : 0.14f) * op), 13.0f * S, 0, 1.1f);

    const float cy = p.y + h * 0.5f;
    const float tpx = 15.5f * S, dpx = 12.2f * S;
    if (desc && desc[0]) {
        DrawUiText(d, ImVec2(p.x + 13.0f * S, p.y + 9.0f * S), tpx, ink, title, true);
        DrawUiText(d, ImVec2(p.x + 13.0f * S, p.y + 32.0f * S), dpx, mut, desc, false);
    } else {
        const ImVec2 tsz = CalcFontSz(title, tpx, true);
        DrawUiText(d, ImVec2(p.x + 13.0f * S, cy - tsz.y * 0.5f), tpx, ink, title, true);
    }

    const float swW = 52.0f * S, swH = 28.0f * S;
    const ImVec2 s0(q.x - swW - 12.0f * S, cy - swH * 0.5f), s1(s0.x + swW, s0.y + swH);
    const ImU32 trackOff = WithAlphaU32(dark ? IM_COL32(52, 58, 78, 255) : IM_COL32(214, 220, 234, 255), op);
    d->AddRectFilled(s0, s1, *val ? WithAlphaU32(acc, op) : trackOff, swH * 0.5f);
    const float knR = swH * 0.5f - 3.5f * S;
    const float knX = *val ? (s1.x - swH * 0.5f) : (s0.x + swH * 0.5f);
    d->AddCircleFilled(ImVec2(knX, cy), knR, WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 18);
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 7.0f * S));
    return tap;
}

static bool DrawSliderFloatRow(const char* id, const char* label, float* val, float lo, float hi,
                               const char* fmt, float w, float S, const OverlayConfig& cfg, TouchScrollState& sc) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(242, 246, 255, 255) : IM_COL32(24, 30, 44, 255), op);
    const ImU32 bg  = WithAlphaU32(dark ? IM_COL32(24, 28, 44, 255) : IM_COL32(246, 248, 255, 255), op);

    const float h = 64.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, q, bg, 13.0f * S);
    d->AddRect(p, q, WithAlphaU32(acc, 0.30f * op), 13.0f * S, 0, 1.15f);

    char vb[48];
    std::snprintf(vb, sizeof(vb), fmt, *val);
    const float lpx = 14.5f * S, vpx = 13.8f * S;
    const ImVec2 vsz = CalcFontSz(vb, vpx, true);
    DrawUiText(d, ImVec2(p.x + 13.0f * S, p.y + 9.0f * S), lpx, ink, label, true);
    const ImVec2 bp0(q.x - vsz.x - 24.0f * S, p.y + 6.0f * S);
    const ImVec2 bp1(q.x - 10.0f * S, p.y + 6.0f * S + vsz.y + 6.0f * S);
    d->AddRectFilled(bp0, bp1, WithAlphaU32(acc, 0.20f * op), 7.0f * S);
    DrawUiText(d, ImVec2(bp0.x + 7.0f * S, bp0.y + 3.0f * S), vpx, WithAlphaU32(acc, op), vb, true);

    const float tL = p.x + 16.0f * S, tR = q.x - 16.0f * S, rY = p.y + 44.0f * S;
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 24.0f * S));
    ImGui::InvisibleButton(id, ImVec2(w, 36.0f * S));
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
    d->AddRectFilled(ImVec2(tL, rY - 3.2f * S), ImVec2(tR, rY + 3.2f * S), WithAlphaU32(ink, 0.20f), 3.2f * S);
    d->AddRectFilled(ImVec2(tL, rY - 3.2f * S), ImVec2(kx, rY + 3.2f * S), WithAlphaU32(acc, op), 3.2f * S);
    d->AddCircleFilled(ImVec2(kx, rY), 9.5f * S, WithAlphaU32(acc, 0.35f * op), 18);
    d->AddCircleFilled(ImVec2(kx, rY), 7.2f * S, IM_COL32(255, 255, 255, 255), 18);

    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 7.0f * S));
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

static bool DrawChipSelectorRow(const char* id_prefix, const char* label, int* selected,
                                const char* const* labels, int count,
                                float w, float S, const OverlayConfig& cfg, const TouchScrollState& sc) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(242, 246, 255, 255) : IM_COL32(24, 30, 44, 255), op);
    const ImU32 bg  = WithAlphaU32(dark ? IM_COL32(24, 28, 44, 255) : IM_COL32(246, 248, 255, 255), op);

    const float h = 64.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, q, bg, 13.0f * S);
    d->AddRect(p, q, WithAlphaU32(acc, 0.25f * op), 13.0f * S, 0, 1.0f);
    DrawUiText(d, ImVec2(p.x + 13.0f * S, p.y + 7.0f * S), 13.5f * S, ink, label, true);

    const float gap = 7.0f * S;
    const float padX = 10.0f * S;
    const float cw = (w - padX * 2.0f - gap * static_cast<float>(count - 1)) / static_cast<float>(std::max(1, count));
    const float ch = 28.0f * S;
    const float cy0 = p.y + 30.0f * S;
    bool changed = false;

    for (int i = 0; i < count; ++i) {
        const float cx0 = p.x + padX + static_cast<float>(i) * (cw + gap);
        char cid[48];
        std::snprintf(cid, sizeof(cid), "%s_%d", id_prefix, i);
        ImGui::SetCursorScreenPos(ImVec2(cx0, cy0));
        ImGui::InvisibleButton(cid, ImVec2(cw, ch));
        if (IsScrollSafeTap(sc) && *selected != i) { *selected = i; changed = true; }
        const bool act = (*selected == i);
        const ImU32 cbg = act ? WithAlphaU32(acc, 0.90f * op)
                              : WithAlphaU32(dark ? IM_COL32(36, 42, 62, 255) : IM_COL32(226, 232, 246, 255), op);
        d->AddRectFilled(ImVec2(cx0, cy0), ImVec2(cx0 + cw, cy0 + ch), cbg, 8.0f * S);
        const ImVec2 tsz = CalcFontSz(labels[i], 13.0f * S, true);
        DrawUiText(d, ImVec2(cx0 + (cw - tsz.x) * 0.5f, cy0 + (ch - tsz.y) * 0.5f),
                   13.0f * S, act ? IM_COL32(255, 255, 255, 255) : ink, labels[i], true);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 7.0f * S));
    return changed;
}

static bool DrawActionButtonRow(const char* id, const char* title, const char* sub, ImU32 tint,
                                float w, float S, const OverlayConfig& cfg, const TouchScrollState& sc) {
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const ImU32 bg  = WithAlphaU32(dark ? IM_COL32(24, 28, 44, 255) : IM_COL32(246, 248, 254, 255), op);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(248, 250, 255, 255) : IM_COL32(22, 28, 42, 255), op);

    const float h = 56.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);

    d->AddRectFilled(p, q, bg, 13.0f * S);
    d->AddRectFilled(p, q, WithAlphaU32(tint, (ImGui::IsItemHovered() ? 0.28f : 0.16f) * op), 13.0f * S);
    d->AddRect(p, q, WithAlphaU32(tint, 0.78f * op), 13.0f * S, 0, 1.35f);
    DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 9.0f * S), 14.8f * S, ink, title, true);
    DrawUiText(d, ImVec2(p.x + 14.0f * S, p.y + 31.0f * S), 12.2f * S, WithAlphaU32(tint, op), sub, false);

    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 7.0f * S));
    return tap;
}

static void DrawDynamicIsland(const WorldSnapshot& ws, OverlayConfig& cfg, float sw, float sh, float S) {
    (void)S;
    // Ergonomic iPhone Dynamic Island (sleek pure-black capsule, comfortably readable & tappable!)
    const float P = std::clamp(std::min(sw, sh) / 1080.0f, 0.88f, 1.18f);
    const bool stealth = (!cfg.menu_open && cfg.pill_mode == 1);
    const bool ghost   = (!cfg.menu_open && cfg.pill_mode == 2);
    const bool bot_alert = (!cfg.menu_open && cfg.room_show_badge && ws.room.has_room && (ws.room.bot_count > 0 || ws.room.is_warm_rank));

    const float tgtW = cfg.menu_open       ? (232.0f * P)
                     : ws.retri_alert_now  ? (226.0f * P)
                     : bot_alert           ? (216.0f * P)
                                           : (192.0f * P);
    const float tgtH = cfg.menu_open ? (42.0f * P) : (40.0f * P);
    static float curW = 192.0f, curH = 40.0f;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 1.0f / 240.0f, 0.05f);
    const float k  = 1.0f - std::exp(-16.0f * dt);
    curW += (tgtW - curW) * k;
    curH += (tgtH - curH) * k;

    const float padX = 12.0f * P, padTop = 6.0f * P, padBot = 10.0f * P;
    const ImVec2 winSz = stealth ? ImVec2(104.0f * P, 48.0f * P)
                       : ghost   ? ImVec2(150.0f * P, 48.0f * P)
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
        const ImU32 acc = ThemeAccentCol(cfg.theme_id);
        const ImU32 dotCol = cfg.menu_open       ? WithAlphaU32(acc, op)
                           : ws.retri_alert_now  ? IM_COL32(62, 255, 148, 255)
                           : ws.aim_has_target   ? IM_COL32(72, 236, 255, 255)
                                                 : IM_COL32(52, 211, 128, 255);
        ImDrawList* d = ImGui::GetWindowDrawList();

        if (ghost) {
            // 0 pixels drawn
        } else if (stealth) {
            const ImVec2 ctr(winPos.x + winSz.x * 0.5f, winPos.y + 18.0f * P);
            d->AddCircleFilled(ctr, 6.5f * P, IM_COL32(0, 0, 0, 175), 16);
            d->AddCircleFilled(ctr, 3.6f * P, WithAlphaU32(dotCol, 0.78f), 14);
        } else {
            const ImVec2 p(winPos.x + padX, winPos.y + padTop);
            const ImVec2 q(p.x + curW, p.y + curH);
            const float rad = curH * 0.5f;

            // Pure obsidian iPhone Dynamic Island capsule + soft drop shadow + glass hairline border
            d->AddRectFilled(ImVec2(p.x - 1.5f, p.y + 2.0f), ImVec2(q.x + 1.5f, q.y + 3.5f), IM_COL32(0, 0, 0, 105), rad + 1.5f);
            d->AddRectFilled(p, q, WithAlphaU32(IM_COL32(0, 0, 0, 255), 0.96f * op), rad);
            const ImU32 rimCol = (cfg.menu_open || ws.retri_alert_now)
                ? WithAlphaU32(dotCol, 0.58f * op)
                : IM_COL32(255, 255, 255, 44);
            d->AddRect(p, q, rimCol, rad, 0, 1.15f);

            const float cy = p.y + curH * 0.5f;
            // Left iPhone sensor/lens ring + glowing live indicator
            const float lensX = p.x + 21.0f * P;
            d->AddCircleFilled(ImVec2(lensX, cy), 7.4f * P, IM_COL32(18, 22, 30, 255), 18);
            d->AddCircle(ImVec2(lensX, cy), 7.4f * P, IM_COL32(48, 56, 72, 195), 18, 1.0f);
            d->AddCircleFilled(ImVec2(lensX, cy), 4.0f * P, dotCol, 14);

            const char* lbl = cfg.menu_open      ? "Close Menu"
                            : ws.retri_alert_now ? "RETRI NOW!"
                            : bot_alert          ? "BOT LOBBY"
                                                 : "Open Menu";
            const float lpx = 14.8f * P;
            const ImVec2 tsz = CalcFontSz(lbl, lpx, true);
            const float tx = p.x + 36.0f * P + std::max(0.0f, (curW - 48.0f * P - tsz.x) * 0.5f);
            DrawUiText(d, ImVec2(tx, cy - tsz.y * 0.5f), lpx, IM_COL32(248, 250, 255, 252), lbl, true);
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
            const float px = 15.5f * S;
            const ImVec2 ts = CalcFontSz(tmsg.c_str(), px, true);
            const float pw = ts.x + 30.0f * S, ph = ts.y + 14.0f * S;
            const ImVec2 p0((sw - pw) * 0.5f, sh - ph - 26.0f * S);
            fg->AddRectFilled(p0, ImVec2(p0.x + pw, p0.y + ph), IM_COL32(14, 16, 24, 238), ph * 0.5f);
            fg->AddRect(p0, ImVec2(p0.x + pw, p0.y + ph), WithAlphaU32(ThemeAccentCol(cfg.theme_id), 0.90f), ph * 0.5f, 0, 1.5f);
            DrawUiText(fg, ImVec2(p0.x + 15.0f * S, p0.y + 7.0f * S), px, IM_COL32(248, 250, 255, 255), tmsg.c_str(), true);
        }
    }

    if (!cfg.menu_open) return;

    // Bigger, spacious, super-readable Control Center (~74% width x ~84% height on 2712x1220!)
    const float winW = std::clamp(980.0f * S, 640.0f, sw - 40.0f);
    const float winH = std::clamp(585.0f * S, 420.0f, sh - 96.0f);
    static ImVec2 s_pos(-1.0f, -1.0f);
    if (s_pos.x < 0.0f || s_pos.y < 0.0f) {
        s_pos = ImVec2((sw - winW) * 0.5f, std::max(72.0f * S, (sh - winH) * 0.5f));
    }
    s_pos.x = std::clamp(s_pos.x, 8.0f, std::max(8.0f, sw - winW - 8.0f));
    s_pos.y = std::clamp(s_pos.y, 8.0f, std::max(8.0f, sh - winH - 8.0f));

    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 winBg = WithAlphaU32(dark ? IM_COL32(12, 15, 24, 255) : IM_COL32(240, 244, 252, 255), 0.97f * op);
    const ImU32 hdrBg = WithAlphaU32(dark ? IM_COL32(18, 22, 36, 255) : IM_COL32(232, 238, 250, 255), 0.98f * op);
    const ImU32 cardBg = WithAlphaU32(dark ? IM_COL32(22, 26, 40, 255) : IM_COL32(252, 253, 255, 255), op);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(246, 248, 255, 255) : IM_COL32(20, 26, 38, 255), op);
    const ImU32 muted = WithAlphaU32(dark ? IM_COL32(158, 168, 192, 255) : IM_COL32(106, 116, 138, 255), op);

    ImGui::SetNextWindowPos(s_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##mlbb_studio", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImDrawList* d = ImGui::GetWindowDrawList();
        const ImVec2 wEnd(s_pos.x + winW, s_pos.y + winH);
        const float topH = 60.0f * S;

        // Window body + top header bar
        d->AddRectFilled(s_pos, wEnd, winBg, 24.0f * S);
        d->AddRectFilled(s_pos, ImVec2(wEnd.x, s_pos.y + topH), hdrBg, 24.0f * S, ImDrawFlags_RoundCornersTop);
        d->AddRect(s_pos, wEnd, WithAlphaU32(acc, 0.68f * op), 24.0f * S, 0, 1.6f);

        // 8 Clean Tabs (Home, Visuals, Aim, Retri, Room, Bots, Radar, Settings)
        static const char* kTabs[8] = { "Home", "Visuals", "Aim", "Retri", "Room", "Bots", "Radar", "Settings" };
        const float tabGap = 5.0f * S;
        const float availTabsW = std::min(winW * 0.72f, 700.0f * S);
        const float tabW = (availTabsW - 7.0f * tabGap) / 8.0f;
        const float tabH = 36.0f * S;
        const float tabsTotal = 8.0f * tabW + 7.0f * tabGap;
        float tx = wEnd.x - tabsTotal - 16.0f * S;

        // Drag handle on brand area
        const float dragW = std::max(100.0f * S, (tx - s_pos.x) - 10.0f * S);
        ImGui::SetCursorScreenPos(s_pos);
        ImGui::InvisibleButton("##mlbb_hdr_drag", ImVec2(dragW, topH));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4.0f)) {
            s_pos.x += ImGui::GetIO().MouseDelta.x;
            s_pos.y += ImGui::GetIO().MouseDelta.y;
        }

        const char* brand = "STUDIO · MLBB 3.3";
        DrawUiText(d, ImVec2(s_pos.x + 18.0f * S, s_pos.y + 11.0f * S), 16.5f * S, WithAlphaU32(acc, op), brand, true);
        const ImU32 stCol = ws.in_battle ? IM_COL32(64, 232, 146, 255) : IM_COL32(252, 194, 52, 255);
        d->AddCircleFilled(ImVec2(s_pos.x + 23.0f * S, s_pos.y + 42.0f * S), 4.2f * S, WithAlphaU32(stCol, op), 12);
        DrawUiText(d, ImVec2(s_pos.x + 33.0f * S, s_pos.y + 34.0f * S), 12.2f * S, muted, ws.status_diag.c_str(), true);

        const float ty = s_pos.y + (topH - tabH) * 0.5f;
        cfg.active_page = std::clamp(cfg.active_page, 0, 7);
        for (int i = 0; i < 8; ++i) {
            char tid[24];
            std::snprintf(tid, sizeof(tid), "##mtab_%d", i);
            ImGui::SetCursorScreenPos(ImVec2(tx, ty));
            if (ImGui::InvisibleButton(tid, ImVec2(tabW, tabH))) cfg.active_page = i;
            const bool act = (cfg.active_page == i);
            d->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + tabW, ty + tabH),
                             act ? WithAlphaU32(acc, 0.92f * op) : cardBg, tabH * 0.5f);
            if (!act) {
                d->AddRect(ImVec2(tx, ty), ImVec2(tx + tabW, ty + tabH),
                           WithAlphaU32(acc, 0.24f * op), tabH * 0.5f, 0, 1.0f);
            }
            const float fpx = 12.8f * S;
            const ImVec2 tsz = CalcFontSz(kTabs[i], fpx, true);
            DrawUiText(d, ImVec2(tx + (tabW - tsz.x) * 0.5f, ty + (tabH - tsz.y) * 0.5f),
                       fpx, act ? IM_COL32(255, 255, 255, 255) : ink, kTabs[i], true);
            tx += tabW + tabGap;
        }
        d->AddLine(ImVec2(s_pos.x + 14.0f * S, s_pos.y + topH), ImVec2(wEnd.x - 14.0f * S, s_pos.y + topH),
                   WithAlphaU32(acc, 0.30f * op), 1.2f);

        // Two-column scrollable body
        const float bodyY = s_pos.y + topH + 12.0f * S;
        const float bodyH = winH - topH - 24.0f * S;
        const float padX = 16.0f * S, gapX = 16.0f * S;
        const float colW = (winW - padX * 2.0f - gapX) * 0.5f;

        // LEFT PANE
        const ImVec2 lPos(s_pos.x + padX, bodyY);
        ImGui::SetCursorScreenPos(lPos);
        if (ImGui::BeginChild("##mlbb_left", ImVec2(colW, bodyH), false, ImGuiWindowFlags_NoBackground)) {
            const float lw = colW - 8.0f * S;
            if (cfg.active_page == 0) {
                DrawSectionHeader("LIVE KERNEL TELEMETRY", lw, S, cfg);
                ImDrawList* ld = ImGui::GetWindowDrawList();
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const float ch = 122.0f * S;
                ld->AddRectFilled(p0, ImVec2(p0.x + lw, p0.y + ch), cardBg, 14.0f * S);
                ld->AddRect(p0, ImVec2(p0.x + lw, p0.y + ch), WithAlphaU32(acc, 0.45f * op), 14.0f * S, 0, 1.2f);
                char l1[96], l2[96], l3[96], l4[96];
                std::snprintf(l1, sizeof(l1), "PID: %d   |   Status: %s", ws.pid, ws.status_diag.c_str());
                std::snprintf(l2, sizeof(l2), "Cam: %s   |   Input: %s", ws.cam_diag.c_str(), ws.uinput_diag.c_str());
                std::snprintf(l3, sizeof(l3), "Auto Retri: %d Dmg   |   Aim: %s", ws.computed_retri_dmg, ws.aim_has_target ? ws.aim_target_name.c_str() : "STANDBY");
                std::snprintf(l4, sizeof(l4), "Enemies:%zu  Jungle:%d/%d  Retri:%d  AimCasts:%d", ws.enemies.size(), ws.wild_mobs_visible, ws.total_mobs_list, ws.retri_tap_count, ws.aim_cast_count);
                DrawUiText(ld, ImVec2(p0.x + 13.0f * S, p0.y + 12.0f * S), 14.0f * S, WithAlphaU32(acc, op), l1, true);
                DrawUiText(ld, ImVec2(p0.x + 13.0f * S, p0.y + 39.0f * S), 13.0f * S, ink, l2, false);
                DrawUiText(ld, ImVec2(p0.x + 13.0f * S, p0.y + 66.0f * S), 13.0f * S, ink, l3, false);
                DrawUiText(ld, ImVec2(p0.x + 13.0f * S, p0.y + 93.0f * S), 12.5f * S, muted, l4, false);
                ImGui::Dummy(ImVec2(lw, ch + 10.0f * S));

                DrawSectionHeader("QUICK PRESETS", lw, S, cfg);
                if (DrawActionButtonRow("##pre_jg", "Jungler Safe Preset", "Maphack + Auto Retri + Jungle ESP", IM_COL32(64, 214, 146, 255), lw, S, cfg, g_eng.scroll_l)) {
                    cfg.radar_enabled = true; cfg.esp_enabled = true; cfg.esp_jungle_callout = true;
                    cfg.retri_enabled = true; cfg.retri_uinput_tap = true; cfg.retri_show_banner = true;
                    SetToast("Jungler preset ON");
                }
                if (DrawActionButtonRow("##pre_aim", "JNI Aim Prediction Preset", "Lead Reticle + Aim Line + 1-Tap S1/S2/U Bar + ESP", IM_COL32(56, 238, 255, 255), lw, S, cfg, g_eng.scroll_l)) {
                    cfg.esp_enabled = true; cfg.aim_enabled = true; cfg.aim_visible_only = false;
                    cfg.aim_show_line = true; cfg.aim_show_fov = true; cfg.aim_show_reticle = true;
                    cfg.aim_fire_btn = true;
                    SetToast("JNI Aim + Quick-Cast ON");
                }
                if (DrawActionButtonRow("##pre_off", "Turn All Off", "Zero background kernel reads", IM_COL32(238, 62, 88, 255), lw, S, cfg, g_eng.scroll_l)) {
                    cfg.esp_enabled = false; cfg.aim_enabled = false; cfg.radar_enabled = false;
                    cfg.retri_enabled = false; cfg.retri_calib_drag = false; cfg.aim_calib_drag = false;
                    cfg.bot_one_hit = false; cfg.bot_god_mode = false; cfg.bot_keep_gold = false;
                    SetToast("All features OFF");
                }
            } else if (cfg.active_page == 1) {
                DrawSectionHeader("3D WORLD ESP (READ-ONLY)", lw, S, cfg);
                DrawToggleRow("##v_esp", "Master 3D ESP", "Requires Unity Camera lock", &cfg.esp_enabled, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_ec",  "Enemy Callouts", "Diamond emblem + HP bar", &cfg.esp_enemy_callout, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_ehp", "Numeric HP", "Exact current / max HP", &cfg.esp_enemy_hp, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_ed",  "Distance Tag", "Live meters to enemy", &cfg.esp_enemy_dist, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_off", "Off-Screen Arrows", "Directional screen edge chevrons", &cfg.esp_offscreen, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_360", "360 Hero Ring", "Nearby enemy compass ring", &cfg.esp_360_ring, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##v_cd",  "Enemy Cooldowns", "Live S1 / S2 / ULT / Spell CD", &cfg.esp_cooldowns, lw, S, cfg, g_eng.scroll_l);
            } else if (cfg.active_page == 2) {
                DrawSectionHeader("JNI AIM PREDICTION (READ-ONLY)", lw, S, cfg);
                DrawToggleRow("##a_en",   "Enable Aim Prediction", "Exact jni/MLBB_AutoSkill.h solver", &cfg.aim_enabled, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_near", "Hit Nearest Enemy", "ON = Nearest  |  OFF = Lowest HP%", &cfg.aim_target_nearest, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_ncir", "Floating Near Circle", "On-screen NEAR / LOW quick toggle", &cfg.aim_near_circle, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_vis",  "Visible Only", "Skip enemies hidden in fog of war", &cfg.aim_visible_only, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_ret",  "Show Aim Crosshair", "JNI intercept reticle + lead bridge", &cfg.aim_show_reticle, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_line", "Show Aim Lock Line", "Glowing ray from hero to intercept", &cfg.aim_show_line, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_fov",  "Show Range / FOV Ring", "3D ground 90°..360° range indicator", &cfg.aim_show_fov, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_all",  "Predict All Enemies", "Show reticles on all enemies in range", &cfg.aim_all_enemies, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_hero", "Auto Hero Ballistics", "Xavier/Selena/Kimmy/Franco/Novaria/etc.", &cfg.aim_auto_hero, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_fbtn", "Floating S1/S2/U Bar", "1-tap PHYS-MT predicted cast (no freeze)", &cfg.aim_fire_btn, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_as1",  "Auto Skill 1 (S1)", "Hands-free predicted S1 (skips dashes)", &cfg.aim_auto_s1, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_as2",  "Auto Skill 2 (S2)", "Hands-free predicted S2 (skips dashes)", &cfg.aim_auto_s2, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_as3",  "Auto Ult (S3)", "Hands-free predicted Ult (skips dashes)", &cfg.aim_auto_s3, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##a_cal",  "Drag Skill Rings", "Align S1/S2/ULT & Quick Bar positions", &cfg.aim_calib_drag, lw, S, cfg, g_eng.scroll_l);
            } else if (cfg.active_page == 3) {
                DrawSectionHeader("EXTERNAL AUTO RETRIBUTION", lw, S, cfg);
                DrawToggleRow("##r_en",  "Enable Auto Retri", "100% auto damage + Lord hitbox fix", &cfg.retri_enabled, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_ui",  "External uinput Tap", "OFF = Visual-Only RETRI!", &cfg.retri_uinput_tap, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_snp", "1000Hz Counter-Snipe", "1ms HP lock on enemy skill cast", &cfg.retri_sniper_mode, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_chd", "Contest Threat HUD", "Enemy RT/S2/U + steal HP warning", &cfg.retri_contest_hud, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_bo",  "Lord/Turtle/Buffs Only", "Skips small camps & Wanderer", &cfg.retri_boss_only, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_skw", "Skip Wanderer & Crabs", "Blocks Litho/Crab even if Boss OFF", &cfg.retri_skip_wanderer, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_eo",  "Enemy Nearby Only", "Hold Retri if uncontested", &cfg.retri_enemy_only, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_cld", "Contest Ping-Lead", "OFF=exact; ON=lead ONLY vs enemy", &cfg.retri_contest_lead, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_hum", "Humanized Jitter", "OFF = atomic 16ms frame-safe tap", &cfg.retri_humanize, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_ban", "Top RETRI! Banner", "Big green execute alert", &cfg.retri_show_banner, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##r_cal", "Drag RETRI Ring", "Align green ring on Retri", &cfg.retri_calib_drag, lw, S, cfg, g_eng.scroll_l);
            } else if (cfg.active_page == 4) {
                DrawSectionHeader("LOBBY VERDICT & BOT DETECTOR", lw, S, cfg);
                ImDrawList* ld = ImGui::GetWindowDrawList();
                const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                const float rch = 92.0f * S;
                const ImU32 vCol = !ws.room.has_room ? IM_COL32(150, 160, 178, 255)
                                 : (ws.room.bot_count > 0 || ws.room.is_warm_rank) ? IM_COL32(64, 224, 146, 255)
                                                                                   : IM_COL32(246, 80, 102, 255);
                ld->AddRectFilled(rp0, ImVec2(rp0.x + lw, rp0.y + rch), cardBg, 14.0f * S);
                ld->AddRect(rp0, ImVec2(rp0.x + lw, rp0.y + rch), WithAlphaU32(vCol, 0.78f * op), 14.0f * S, 0, 1.3f);
                char rb2[128], rb3[96];
                std::snprintf(rb2, sizeof(rb2), "Bots:%d (Ally %d / Enemy %d)  |  Humans:%d",
                              ws.room.bot_count, ws.room.ally_bots, ws.room.enemy_bots, ws.room.human_count);
                std::snprintf(rb3, sizeof(rb3), "WarmRank: %s  |  Src: %s",
                              ws.room.is_warm_rank ? "YES" : "NO",
                              ws.room.source_name.empty() ? "Scanning..." : ws.room.source_name.c_str());
                DrawUiText(ld, ImVec2(rp0.x + 13.0f * S, rp0.y + 11.0f * S), 14.0f * S, WithAlphaU32(vCol, op), ws.room.verdict.c_str(), true);
                DrawUiText(ld, ImVec2(rp0.x + 13.0f * S, rp0.y + 39.0f * S), 12.6f * S, ink, rb2, false);
                DrawUiText(ld, ImVec2(rp0.x + 13.0f * S, rp0.y + 64.0f * S), 12.0f * S, muted, rb3, false);
                ImGui::Dummy(ImVec2(lw, rch + 8.0f * S));

                DrawToggleRow("##rm_bdg", "Draft / Match Mini Badge", "Top verdict pill when menu closed", &cfg.room_show_badge, lw, S, cfg, g_eng.scroll_l);
                if (DrawActionButtonRow("##rm_ref", "Refresh Room Now", "Re-scan Draft RoomData & Live FightPlayerData", IM_COL32(72, 188, 255, 255), lw, S, cfg, g_eng.scroll_l)) {
                    g_eng.room_refresh_req.store(true, std::memory_order_release);
                    SetToast("Refreshing Room Info...");
                }

                DrawSectionHeader("ALLY TEAM ROSTER", lw, S, cfg);
                if (!ws.room.has_room) {
                    DrawUiText(ld, ImGui::GetCursorScreenPos(), 12.6f * S, muted, "Enter Hero Pick, Loading, or Match to view players.", false);
                    ImGui::Dummy(ImVec2(lw, 26.0f * S));
                } else {
                    for (const auto& pl : ws.room.players) {
                        if (pl.camp != ws.room.self_camp) continue;
                        const ImVec2 cp = ImGui::GetCursorScreenPos();
                        const float ch = 60.0f * S;
                        const ImU32 bCol = pl.is_bot ? IM_COL32(252, 194, 52, 255) : IM_COL32(64, 214, 146, 255);
                        ld->AddRectFilled(cp, ImVec2(cp.x + lw, cp.y + ch), cardBg, 12.0f * S);
                        ld->AddRect(cp, ImVec2(cp.x + lw, cp.y + ch), WithAlphaU32(pl.is_bot ? bCol : IM_COL32(72, 188, 255, 255), 0.48f * op), 12.0f * S, 0, 1.0f);
                        const float bw = 44.0f * S, bh = 22.0f * S;
                        const ImVec2 b0(cp.x + 8.0f * S, cp.y + (ch - bh) * 0.5f), b1(b0.x + bw, b0.y + bh);
                        ld->AddRectFilled(b0, b1, WithAlphaU32(bCol, 0.20f * op), 6.0f * S);
                        ld->AddRect(b0, b1, WithAlphaU32(bCol, 0.85f * op), 6.0f * S, 0, 1.0f);
                        const char* bt = pl.is_bot ? "BOT" : "HUM";
                        const ImVec2 bsz = CalcFontSz(bt, 10.8f * S, true);
                        DrawUiText(ld, ImVec2(b0.x + (bw - bsz.x) * 0.5f, b0.y + (bh - bsz.y) * 0.5f), 10.8f * S, bCol, bt, true);

                        const ImVec2 rsz = CalcFontSz(pl.rank_text.c_str(), 11.8f * S, true);
                        DrawUiText(ld, ImVec2(cp.x + lw - rsz.x - 10.0f * S, cp.y + 8.0f * S), 11.8f * S, WithAlphaU32(acc, op), pl.rank_text.c_str(), true);
                        char hbuf[72];
                        if (!pl.spell_name.empty()) std::snprintf(hbuf, sizeof(hbuf), "%s [%s]", pl.hero_name.c_str(), pl.spell_name.c_str());
                        else                        std::snprintf(hbuf, sizeof(hbuf), "%s", pl.hero_name.c_str());
                        const ImVec2 hsz = CalcFontSz(hbuf, 11.2f * S, false);
                        DrawUiText(ld, ImVec2(cp.x + lw - hsz.x - 10.0f * S, cp.y + 33.0f * S), 11.2f * S, ink, hbuf, false);

                        char topL[80], subL[112];
                        if (!pl.squad_tag.empty()) std::snprintf(topL, sizeof(topL), "[%s] %s", pl.squad_tag.c_str(), pl.name.c_str());
                        else                       std::snprintf(topL, sizeof(topL), "%s", pl.name.c_str());
                        if (pl.kills >= 0)
                            std::snprintf(subL, sizeof(subL), "UID:%llu (%u) | Lv%u | %d/%d",
                                          static_cast<unsigned long long>(pl.uid), pl.zone_id, pl.role_level, pl.kills, pl.deaths);
                        else
                            std::snprintf(subL, sizeof(subL), "UID:%llu (%u) | Lv%u | %uG",
                                          static_cast<unsigned long long>(pl.uid), pl.zone_id, pl.role_level, pl.hero_matches);
                        DrawUiText(ld, ImVec2(b1.x + 9.0f * S, cp.y + 8.0f * S),  13.2f * S, ink, topL, true);
                        DrawUiText(ld, ImVec2(b1.x + 9.0f * S, cp.y + 33.0f * S), 11.0f * S, muted, subL, false);
                        ImGui::Dummy(ImVec2(lw, ch + 6.0f * S));
                    }
                }
            } else if (cfg.active_page == 5) {
                DrawSectionHeader("BOT-MATCH ONLY (PVP SAFE LOCKED)", lw, S, cfg);
                ImDrawList* ld = ImGui::GetWindowDrawList();
                const ImVec2 bp0 = ImGui::GetCursorScreenPos();
                const float bch = 98.0f * S;
                const ImU32 bcol = ws.bot_is_bot_match ? IM_COL32(64, 214, 146, 255) : IM_COL32(238, 68, 92, 255);
                ld->AddRectFilled(bp0, ImVec2(bp0.x + lw, bp0.y + bch), cardBg, 14.0f * S);
                ld->AddRect(bp0, ImVec2(bp0.x + lw, bp0.y + bch), WithAlphaU32(bcol, 0.72f * op), 14.0f * S, 0, 1.3f);
                const char* bstatus = ws.bot_is_bot_match
                    ? (ws.bot_is_warm_rank ? "WARM-RANK BOTS - UNLOCKED" : "SOLO BOT / PRACTICE - UNLOCKED")
                    : (ws.bot_is_warm_rank ? "WARM-RANK MATCH - SAFE LOCKED" : "PVP / IDLE - SAFE LOCKED");
                char bl2[96], bl3[96];
                std::snprintf(bl2, sizeof(bl2), "Real:%d  Bots:%d  Humans:%d  Gold:%d",
                              ws.bot_real_players, ws.bot_count, ws.bot_other_humans, ws.bot_current_gold);
                std::snprintf(bl3, sizeof(bl3), "Attr: %s  |  Boost: +%d",
                              ws.bot_attr_diag.c_str(), ws.bot_applied_atk);
                DrawUiText(ld, ImVec2(bp0.x + 13.0f * S, bp0.y + 11.0f * S), 13.8f * S, WithAlphaU32(bcol, op), bstatus, true);
                DrawUiText(ld, ImVec2(bp0.x + 13.0f * S, bp0.y + 40.0f * S), 12.8f * S, ink, bl2, false);
                DrawUiText(ld, ImVec2(bp0.x + 13.0f * S, bp0.y + 66.0f * S), 12.4f * S, muted, bl3, false);
                ImGui::Dummy(ImVec2(lw, bch + 9.0f * S));

                DrawToggleRow("##b_1h",   "1-Hit Attack Boost", "Auto-probed LogicAttrComp (+Phy/Mag)", &cfg.bot_one_hit, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##b_god",  "God Mode (Invincible)", "LogicFighter::kCantBeHurt (+0x760)", &cfg.bot_god_mode, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##b_gld",  "Auto Keep 9999 Gold", "PlayerData::kGold (+0x60)", &cfg.bot_keep_gold, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##b_warm", "Allow Warm-Rank Bots", "OFF by default (Ranked safety)", &cfg.bot_allow_warm_rank, lw, S, cfg, g_eng.scroll_l);
            } else if (cfg.active_page == 6) {
                DrawSectionHeader("45-DEG FOUNTAIN MINIMAP MAPHACK", lw, S, cfg);
                DrawToggleRow("##m_en",  "Enable Minimap Radar", "Works without 3D camera", &cfg.radar_enabled, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##m_box", "Keep Align Frame", "Green calibration border", &cfg.radar_align_box, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##m_slf", "Self Cyan Dot", "Verify alignment on your hero", &cfg.radar_self_dot, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##m_nam", "Show Hero Short Tag", "OFF = clean circle only", &cfg.radar_show_names, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##m_min", "Minion & Boss Dots", "Enemy waves + Lord/Turtle", &cfg.radar_show_minions, lw, S, cfg, g_eng.scroll_l);
                DrawToggleRow("##m_flp", "Flip Side Axis", "Mirror Top-L <-> Bot-R", &cfg.radar_flip_axis, lw, S, cfg, g_eng.scroll_l);
            } else {
                DrawSectionHeader("STEALTH & HOST CONTROLS", lw, S, cfg);
                if (DrawToggleRow("##s_sp", "Protected Layer", "Hide overlay from screencap", &cfg.streamproof, lw, S, cfg, g_eng.scroll_l)) {
                    g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
                }
                DrawToggleRow("##s_td", "Show Touch Dot", "Debug touch calibration", &cfg.show_touch_dot, lw, S, cfg, g_eng.scroll_l);
                DrawSliderFloatRow("##s_al", "UI Opacity", &cfg.ui_alpha, 0.60f, 1.00f, "%.2f", lw, S, cfg, g_eng.scroll_l);
                DrawSliderIntRow("##s_pm", "Pill Mode (0=Full 1=Dot 2=Ghost)", &cfg.pill_mode, 0, 2, "%d", lw, S, cfg, g_eng.scroll_l);
                DrawSliderIntRow("##s_tr", "Touch Rot (-1=Auto 0..3)", &cfg.touch_rot_override, -1, 3, "%d", lw, S, cfg, g_eng.scroll_l);
            }
            UpdateSmoothTouchScroll(g_eng.scroll_l, lPos, ImVec2(colW, bodyH), S, cfg.active_page);
        }
        ImGui::EndChild();

        // RIGHT PANE
        const ImVec2 rPos(s_pos.x + padX + colW + gapX, bodyY);
        ImGui::SetCursorScreenPos(rPos);
        if (ImGui::BeginChild("##mlbb_right", ImVec2(colW, bodyH), false, ImGuiWindowFlags_NoBackground)) {
            const float rw = colW - 8.0f * S;
            if (cfg.active_page == 0) {
                DrawSectionHeader("SETUP GUIDE (PRACTICE MODE FIRST)", rw, S, cfg);
                ImDrawList* rd = ImGui::GetWindowDrawList();
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const float gh = 176.0f * S;
                rd->AddRectFilled(p0, ImVec2(p0.x + rw, p0.y + gh), cardBg, 14.0f * S);
                rd->AddRect(p0, ImVec2(p0.x + rw, p0.y + gh), WithAlphaU32(acc, 0.34f * op), 14.0f * S, 0, 1.1f);
                DrawUiText(rd, ImVec2(p0.x + 13.0f * S, p0.y + 12.0f * S),  13.2f * S, ink, "1. Aim Tab -> Enable Auto Aim + set 90°..360° FOV", false);
                DrawUiText(rd, ImVec2(p0.x + 13.0f * S, p0.y + 42.0f * S),  13.2f * S, ink, "2. Room Tab -> Check Ranks, UIDs & Bot/Human verdict", false);
                DrawUiText(rd, ImVec2(p0.x + 13.0f * S, p0.y + 72.0f * S),  13.2f * S, ink, "3. Aim Tab -> Exact JNI lead reticle + Aim Lock Line", false);
                DrawUiText(rd, ImVec2(p0.x + 13.0f * S, p0.y + 102.0f * S), 13.2f * S, ink, "4. Retri Tab -> align green ring on Retribution", false);
                DrawUiText(rd, ImVec2(p0.x + 13.0f * S, p0.y + 132.0f * S), 13.5f * S, WithAlphaU32(acc, op), "5. Settings -> Save Config (keeps all positions)", true);
                ImGui::Dummy(ImVec2(rw, gh + 10.0f * S));

                if (DrawActionButtonRow("##h_rescan", "Rescan MLBB Libs", "Re-resolve BattleManager & Camera", IM_COL32(158, 122, 255, 255), rw, S, cfg, g_eng.scroll_r)) {
                    g_eng.rescan_req.store(true, std::memory_order_release);
                }
            } else if (cfg.active_page == 1) {
                DrawSectionHeader("SNAPLINES & JUNGLE ESP", rw, S, cfg);
                DrawToggleRow("##v_sn",  "Snaplines", "Thin tactical line to enemy", &cfg.esp_snaplines, rw, S, cfg, g_eng.scroll_r);
                DrawToggleRow("##v_sns", "Line From Self Hero", "OFF = from top center", &cfg.esp_snap_from_self, rw, S, cfg, g_eng.scroll_r);
                DrawToggleRow("##v_jg",  "Jungle Callouts", "Real creeps/buffs + RETRI!", &cfg.esp_jungle_callout, rw, S, cfg, g_eng.scroll_r);
                DrawToggleRow("##v_bo",  "Boss & Buffs Only", "Lord / Turtle / Orange / Purple", &cfg.esp_boss_only, rw, S, cfg, g_eng.scroll_r);
            } else if (cfg.active_page == 2) {
                DrawSectionHeader("JNI BALLISTICS, LINE & RANGE", rw, S, cfg);
                static const char* kSlotChips[3] = { "Skill 1", "Skill 2", "Ultimate" };
                DrawChipSelectorRow("##a_slot", "Ballistics Profile Slot", &cfg.aim_skill_slot, kSlotChips, 3, rw, S, cfg, g_eng.scroll_r);
                DrawSliderFloatRow("##a_fovs", "FOV / Range Arc (90° - 360°)", &cfg.aim_fov_deg, 90.0f, 360.0f, "%.0f deg", rw, S, cfg, g_eng.scroll_r);
                int fov_preset = (cfg.aim_fov_deg <= 105.0f) ? 0
                               : (cfg.aim_fov_deg <= 200.0f) ? 1
                               : (cfg.aim_fov_deg <= 300.0f) ? 2 : 3;
                static const char* kFovChips[4] = { "90°", "180°", "270°", "360°" };
                if (DrawChipSelectorRow("##a_fovp", "Quick Arc Presets (360° = JNI Default)", &fov_preset, kFovChips, 4, rw, S, cfg, g_eng.scroll_r)) {
                    const float kAngles[4] = { 90.0f, 180.0f, 270.0f, 360.0f };
                    cfg.aim_fov_deg = kAngles[fov_preset];
                }
                DrawSliderFloatRow("##a_rngs", "Aim Line & Lock Range", &cfg.aim_max_range, 6.0f, 30.0f, "%.1f m", rw, S, cfg, g_eng.scroll_r);
                DrawSliderFloatRow("##a_lw",   "Aim Line Thickness", &cfg.aim_line_width, 1.5f, 6.0f, "%.1f px", rw, S, cfg, g_eng.scroll_r);
                if (!cfg.aim_auto_hero) {
                    DrawSliderFloatRow("##a_ps", "Manual Proj Speed", &cfg.aim_proj_speed, 6.0f, 35.0f, "%.1f m/s", rw, S, cfg, g_eng.scroll_r);
                    DrawSliderIntRow("##a_wu",   "Manual Windup (ms)", &cfg.aim_windup_ms, 0, 850, "%d ms", rw, S, cfg, g_eng.scroll_r);
                }
                DrawSliderIntRow("##a_dpx", "Cast Drag Radius (px)", &cfg.aim_drag_px, 60, 180, "%d px", rw, S, cfg, g_eng.scroll_r);
                int test_sel = -1;
                static const char* kTestChips[4] = { "Test S1", "Test S2", "Test ULT", "Test SP" };
                if (DrawChipSelectorRow("##a_tbtn", "Test Predicted Drag-Cast", &test_sel, kTestChips, 4, rw, S, cfg, g_eng.scroll_r)) {
                    g_eng.aim_test_slot_req.store(test_sel, std::memory_order_release);
                }
                char at1[128], at2[128];
                std::snprintf(at1, sizeof(at1), "Hero: %s  |  Profile: %s  |  Mode: %s",
                              ws.self_hero_name.empty() ? "-" : ws.self_hero_name.c_str(),
                              ws.aim_profile_txt.c_str(),
                              cfg.aim_target_nearest ? "NEAREST" : "LOW HP");
                std::snprintf(at2, sizeof(at2), "Target: %s (%.1fm)  |  Spd: %.1fm/s  |  Lead: +%.0fms",
                              ws.aim_has_target ? ws.aim_target_name.c_str() : "NONE",
                              ws.aim_target_dist, ws.aim_target_spd, ws.aim_target_lead * 1000.0f);
                ImDrawList* rd = ImGui::GetWindowDrawList();
                const ImVec2 tp = ImGui::GetCursorScreenPos();
                DrawUiText(rd, tp, 12.4f * S, ink, at1, true);
                DrawUiText(rd, ImVec2(tp.x, tp.y + 20.0f * S), 12.2f * S, muted, at2, false);
                ImGui::Dummy(ImVec2(rw, 44.0f * S));
            } else if (cfg.active_page == 3) {
                DrawSectionHeader("COUNTER-SNIPE & RETRI TUNING", rw, S, cfg);
                DrawSliderFloatRow("##r_rng", "Base Range (+1.6m Lord)", &cfg.retri_max_range, 4.0f, 10.0f, "%.1f m", rw, S, cfg, g_eng.scroll_r);
                DrawSliderFloatRow("##r_rad", "Enemy Contest Radius", &cfg.retri_enemy_radius, 6.0f, 24.0f, "%.1f m", rw, S, cfg, g_eng.scroll_r);
                DrawSliderIntRow("##r_png",   "Contest Ping Lead (ms)", &cfg.retri_ping_ms, 0, 160, "%d ms", rw, S, cfg, g_eng.scroll_r);
                if (DrawActionButtonRow("##r_test", "Test Retri Tap Now", "Fires 1 atomic tap at green RETRI ring", IM_COL32(64, 214, 146, 255), rw, S, cfg, g_eng.scroll_r)) {
                    g_eng.test_tap_req.store(true, std::memory_order_release);
                }
                if (DrawActionButtonRow("##r_rst", "Reset Retri Defaults", "100% Auto Dmg, Boss+Buffs, Skip Wanderer", IM_COL32(72, 168, 255, 255), rw, S, cfg, g_eng.scroll_r)) {
                    cfg.retri_boss_only = true; cfg.retri_skip_wanderer = true;
                    cfg.retri_contest_lead = false; cfg.retri_sniper_mode = true;
                    cfg.retri_max_range = 6.8f; cfg.retri_enemy_radius = 14.0f; cfg.retri_ping_ms = 45;
                    SetToast("Retri defaults restored");
                }
                char rt[120];
                std::snprintf(rt, sizeof(rt), "Auto Dmg=%d | %s | DPS=%d/s | Near=%dHP @ %.1fm",
                              ws.computed_retri_dmg, ws.retri_sniper_lock ? "1000Hz LOCK" : "STANDBY",
                              ws.retri_live_dps, ws.nearest_mob_hp, ws.nearest_mob_dist);
                DrawUiText(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), 12.6f * S, muted, rt, false);
                ImGui::Dummy(ImVec2(rw, 24.0f * S));
            } else if (cfg.active_page == 4) {
                DrawSectionHeader("ENEMY TEAM ROSTER & RANKS", rw, S, cfg);
                ImDrawList* rd = ImGui::GetWindowDrawList();
                if (!ws.room.has_room) {
                    DrawUiText(rd, ImGui::GetCursorScreenPos(), 12.6f * S, muted, "Waiting for Hero Pick, Loading, or Match...", false);
                    ImGui::Dummy(ImVec2(rw, 28.0f * S));
                } else {
                    for (const auto& pl : ws.room.players) {
                        if (pl.camp == ws.room.self_camp) continue;
                        const ImVec2 cp = ImGui::GetCursorScreenPos();
                        const float ch = 60.0f * S;
                        const ImU32 bCol = pl.is_bot ? IM_COL32(252, 194, 52, 255) : IM_COL32(246, 80, 102, 255);
                        rd->AddRectFilled(cp, ImVec2(cp.x + rw, cp.y + ch), cardBg, 12.0f * S);
                        rd->AddRect(cp, ImVec2(cp.x + rw, cp.y + ch), WithAlphaU32(bCol, 0.52f * op), 12.0f * S, 0, 1.0f);
                        const float bw = 44.0f * S, bh = 22.0f * S;
                        const ImVec2 b0(cp.x + 8.0f * S, cp.y + (ch - bh) * 0.5f), b1(b0.x + bw, b0.y + bh);
                        rd->AddRectFilled(b0, b1, WithAlphaU32(bCol, 0.20f * op), 6.0f * S);
                        rd->AddRect(b0, b1, WithAlphaU32(bCol, 0.85f * op), 6.0f * S, 0, 1.0f);
                        const char* bt = pl.is_bot ? "BOT" : "HUM";
                        const ImVec2 bsz = CalcFontSz(bt, 10.8f * S, true);
                        DrawUiText(rd, ImVec2(b0.x + (bw - bsz.x) * 0.5f, b0.y + (bh - bsz.y) * 0.5f), 10.8f * S, bCol, bt, true);

                        const ImVec2 rsz = CalcFontSz(pl.rank_text.c_str(), 11.8f * S, true);
                        DrawUiText(rd, ImVec2(cp.x + rw - rsz.x - 10.0f * S, cp.y + 8.0f * S), 11.8f * S, WithAlphaU32(acc, op), pl.rank_text.c_str(), true);
                        char hbuf[80];
                        if (!pl.spell_name.empty() && !pl.ban_hero_name.empty())
                            std::snprintf(hbuf, sizeof(hbuf), "%s [%s] (B:%s)", pl.hero_name.c_str(), pl.spell_name.c_str(), pl.ban_hero_name.c_str());
                        else if (!pl.spell_name.empty())
                            std::snprintf(hbuf, sizeof(hbuf), "%s [%s]", pl.hero_name.c_str(), pl.spell_name.c_str());
                        else if (!pl.ban_hero_name.empty())
                            std::snprintf(hbuf, sizeof(hbuf), "%s (Ban:%s)", pl.hero_name.c_str(), pl.ban_hero_name.c_str());
                        else
                            std::snprintf(hbuf, sizeof(hbuf), "%s", pl.hero_name.c_str());
                        const ImVec2 hsz = CalcFontSz(hbuf, 11.2f * S, false);
                        DrawUiText(rd, ImVec2(cp.x + rw - hsz.x - 10.0f * S, cp.y + 33.0f * S), 11.2f * S, ink, hbuf, false);

                        char topL[88], subL[120];
                        if (!pl.squad_tag.empty())
                            std::snprintf(topL, sizeof(topL), "[%s] %s%s%s", pl.squad_tag.c_str(), pl.name.c_str(),
                                          pl.country.empty() ? "" : " (", pl.country.empty() ? "" : (pl.country + ")").c_str());
                        else
                            std::snprintf(topL, sizeof(topL), "%s%s%s", pl.name.c_str(),
                                          pl.country.empty() ? "" : " (", pl.country.empty() ? "" : (pl.country + ")").c_str());
                        if (pl.is_bot && !pl.bot_reason.empty())
                            std::snprintf(subL, sizeof(subL), "UID:%llu (%u) | %s | Lv%u",
                                          static_cast<unsigned long long>(pl.uid), pl.zone_id, pl.bot_reason.c_str(), pl.role_level);
                        else if (pl.kills >= 0)
                            std::snprintf(subL, sizeof(subL), "UID:%llu (%u) | Lv%u | %d/%d | ELO:%u",
                                          static_cast<unsigned long long>(pl.uid), pl.zone_id, pl.role_level, pl.kills, pl.deaths, pl.elo);
                        else
                            std::snprintf(subL, sizeof(subL), "UID:%llu (%u) | Lv%u | %uG | ELO:%u",
                                          static_cast<unsigned long long>(pl.uid), pl.zone_id, pl.role_level, pl.hero_matches, pl.elo);
                        DrawUiText(rd, ImVec2(b1.x + 9.0f * S, cp.y + 8.0f * S),  13.2f * S, ink, topL, true);
                        DrawUiText(rd, ImVec2(b1.x + 9.0f * S, cp.y + 33.0f * S), 11.0f * S, muted, subL, false);
                        ImGui::Dummy(ImVec2(rw, ch + 6.0f * S));
                    }
                }
            } else if (cfg.active_page == 5) {
                DrawSectionHeader("BOT TOOLS TUNING & ACTIONS", rw, S, cfg);
                DrawSliderIntRow("##b_atk", "1-Hit Atk Boost (+)", &cfg.bot_atk_boost, 2000, 25000, "%d", rw, S, cfg, g_eng.scroll_r);
                if (DrawActionButtonRow("##b_addg", "Add +9999 Gold Now", "Writes PlayerData::kGold in bot lobby", IM_COL32(242, 184, 56, 255), rw, S, cfg, g_eng.scroll_r)) {
                    g_eng.bot_add_gold_req.fetch_add(9999, std::memory_order_relaxed);
                    SetToast("Queued +9999 Gold");
                }
                if (DrawActionButtonRow("##b_prob", "Re-Probe LogicAttrComp", "Re-scan AttrKind 102/103/105 layout", IM_COL32(158, 122, 255, 255), rw, S, cfg, g_eng.scroll_r)) {
                    g_eng.bot_reprobe_req.store(true, std::memory_order_release);
                    SetToast("Re-probing LogicAttrComp...");
                }
                if (DrawActionButtonRow("##b_diag", "Dump Practice Diag", "Dumps LogicAttrComp to .dc_m_diag.txt", IM_COL32(92, 168, 255, 255), rw, S, cfg, g_eng.scroll_r)) {
                    g_eng.dump_debug_req.store(true, std::memory_order_release);
                }
            } else if (cfg.active_page == 6) {
                DrawSectionHeader("MINIMAP ALIGNMENT SLIDERS", rw, S, cfg);
                DrawSliderIntRow("##m_x",   "Map Position X", &cfg.radar_pos_x, -40, 450, "%d px", rw, S, cfg, g_eng.scroll_r);
                DrawSliderIntRow("##m_y",   "Map Position Y", &cfg.radar_pos_y, -40, 320, "%d px", rw, S, cfg, g_eng.scroll_r);
                DrawSliderIntRow("##m_sz",  "Map Box Size",   &cfg.radar_box_size, 80, 600, "%d px", rw, S, cfg, g_eng.scroll_r);
                DrawSliderIntRow("##m_ic",  "Enemy Icon Size",&cfg.radar_icon_size, 10, 40, "%d px", rw, S, cfg, g_eng.scroll_r);
                DrawSliderFloatRow("##m_zm","Map Zoom",       &cfg.radar_map_zoom, 0.60f, 1.60f, "%.2fx", rw, S, cfg, g_eng.scroll_r);
            } else {
                DrawSectionHeader("THEME & ACTIONS", rw, S, cfg);
                DrawSliderIntRow("##s_th", ThemeName(cfg.theme_id), &cfg.theme_id, 0, THEME_COUNT - 1, "%d", rw, S, cfg, g_eng.scroll_r);
                if (DrawActionButtonRow("##s_save", "Save Config", "Persists Aim, Retri, Room, Radar & Theme", IM_COL32(64, 214, 146, 255), rw, S, cfg, g_eng.scroll_r)) {
                    SaveConfigToFile(cfg);
                }
                if (DrawActionButtonRow("##s_dbg", "Dump Practice Diag", "Writes /data/local/tmp/.dc_m_diag.txt", IM_COL32(92, 168, 255, 255), rw, S, cfg, g_eng.scroll_r)) {
                    g_eng.dump_debug_req.store(true, std::memory_order_release);
                }
            }
            UpdateSmoothTouchScroll(g_eng.scroll_r, rPos, ImVec2(colW, bodyH), S, cfg.active_page);
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void RenderStudioUi(const WorldSnapshot& ws, float sw, float sh) {
    OverlayConfig cfg;
    { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
    const float S = std::clamp(std::min(sw, sh) / 620.0f, 0.85f, 1.72f);
    RenderMlbbEspAndRadar(ws, cfg, sw, sh, S);
    RenderMlbbAimOverlay(ws, cfg, sw, sh, S);
    DrawRetriAndAimControls(ws, cfg, sw, sh, S);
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
        const bool any_visual = cfg.menu_open || cfg.esp_enabled || cfg.aim_enabled || cfg.radar_enabled || cfg.room_show_badge ||
                                cfg.retri_enabled || cfg.retri_calib_drag || cfg.aim_calib_drag || cfg.show_touch_dot;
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
        if ((cfg.esp_enabled || cfg.aim_enabled) && ws.in_battle && ws.cam.valid && IsValidPtr(ws.cam.native_cam)) {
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
                                const float dx = live_en[i].x - ws.enemies[i].world_pos.x;
                                const float dz = live_en[i].z - ws.enemies[i].world_pos.z;
                                ws.enemies[i].world_pos = live_en[i];
                                if (ws.enemies[i].has_pred) {
                                    ws.enemies[i].pred_pos.x += dx;
                                    ws.enemies[i].pred_pos.z += dz;
                                }
                                if (ws.aim_has_target && ws.enemies[i].hero_ptr == ws.aim_target_ptr) {
                                    ws.aim_target_pos = live_en[i];
                                    ws.aim_pred_pos.x += dx;
                                    ws.aim_pred_pos.z += dz;
                                }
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

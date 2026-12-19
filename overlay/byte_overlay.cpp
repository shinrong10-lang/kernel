// BYTE Engineering — Stage 2 External Luveun Overlay Engine (GLES3 + Dear ImGui + byte_mem.ko)
// Zero in-game injection, zero .text edits. Reads live RAM via /dev/diag_ipc0.

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "imgui.h"
#include "imgui_impl_opengl3.h"

#include "byte_mem_client.hpp"
#include "codm_offsets.hpp"

#define LOG_TAG "BYTE_OVERLAY"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

struct OverlayConfig {
    // ESP
    bool  esp_enabled       = true;
    bool  esp_box           = true;
    bool  esp_corner_box    = true;
    bool  esp_lines         = true;
    int   esp_line_anchor   = 0; // 0=Top, 1=Center, 2=Bottom
    bool  esp_head_dot      = true;
    bool  esp_health        = true;
    bool  esp_name          = true;
    bool  esp_distance      = true;
    bool  esp_counter       = true;
    bool  esp_arrows        = true;
    bool  hide_bots         = false;
    bool  show_fov_circle   = false;
    float fov_radius        = 180.0f;

    // 2D Radar & HUD
    bool  radar_enabled     = true;
    bool  radar_rotate      = true;
    float radar_range       = 80.0f;
    float radar_size        = 190.0f;
    bool  show_server_ip    = true;
    bool  show_status_pill  = true;

    // Resizable Hitbox (External BYTE_IOC_WRITE with auto-restore)
    bool  hitbox_enabled    = false;
    float hitbox_head_scale = 1.8f;
    float hitbox_body_scale = 1.4f;

    // UI
    float ui_alpha          = 0.92f;
};

struct PawnState {
    uint64_t       pawn       = 0;
    std::string    nick;
    float          hp         = 0.0f;
    float          max_hp     = 100.0f;
    int32_t        team_id    = 0;
    bool           alive      = false;
    bool           is_bot     = false;
    byte_mem::Vec3 head_pos{};
    byte_mem::Vec3 feet_pos{};
    float          dist       = 0.0f;
    bool           has_pos    = false;
};

struct FrameSnapshot {
    bool                   driver_ok   = false;
    int32_t                game_pid    = 0;
    uint64_t               unity_base  = 0;
    uint64_t               match_game  = 0;
    uint64_t               local_pawn  = 0;
    bool                   has_vp      = false;
    float                  vp[16]{};
    bool                   has_local   = false;
    byte_mem::Vec3         local_pos{};
    float                  cam_yaw_rad = 0.0f;
    std::vector<PawnState> enemies;
    std::string            server_ip;
};

struct OrigColliderBox {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct TouchEvent {
    int   action = 0; // 0=DOWN, 1=UP, 2=MOVE, 3=CANCEL
    float x      = 0.0f;
    float y      = 0.0f;
};

// Global shared state
std::mutex              g_cfg_mtx;
OverlayConfig           g_cfg;

std::mutex              g_snap_mtx;
FrameSnapshot           g_snap;

std::mutex              g_touch_mtx;
std::vector<TouchEvent> g_touch_queue;

std::mutex              g_win_mtx;
ANativeWindow*          g_window        = nullptr;
int                     g_surface_w     = 2712;
int                     g_surface_h     = 1220;
bool                    g_surface_dirty = false;

std::atomic<bool>       g_running{false};
std::atomic<bool>       g_menu_open{true};
std::atomic<bool>       g_force_rescan{false};
std::atomic<bool>       g_exit_requested{false};

std::string             g_dev_path = "/dev/diag_ipc0";
std::thread             g_reader_thread;
std::thread             g_render_thread;

static bool IsValidPtr(uint64_t p) {
    return byte_mem::Client::IsLikelyUserPtr(p);
}

static bool IsPlausibleCoord(const byte_mem::Vec3& v) {
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    const float m2 = v.x * v.x + v.y * v.y + v.z * v.z;
    return m2 > 0.001f && std::fabs(v.x) < 10000.0f &&
           std::fabs(v.y) < 10000.0f && std::fabs(v.z) < 10000.0f;
}

static bool ReadLockedTransformPos(const byte_mem::Client& cli, uint64_t managed_tr,
                                   byte_mem::Vec3& out_pos) {
    managed_tr = byte_mem::Client::UntagUserPtr(managed_tr);
    if (!IsValidPtr(managed_tr)) return false;

    uint64_t native_tr = 0;
    if (!cli.Read<uint64_t>(managed_tr + codm::kManagedTrCachedPtrOff, native_tr)) return false;
    native_tr = byte_mem::Client::UntagUserPtr(native_tr);
    if (!IsValidPtr(native_tr)) return false;

    uint64_t tr_data = 0;
    int32_t  index   = -1;
    if (!cli.Read<uint64_t>(native_tr + codm::kNativeTrAccessOff, tr_data)) return false;
    if (!cli.Read<int32_t>(native_tr + codm::kNativeTrAccessOff + 8, index)) return false;
    tr_data = byte_mem::Client::UntagUserPtr(tr_data);
    if (!IsValidPtr(tr_data) || index < 0 || index > 65535) return false;

    uint64_t p_matrices = 0;
    uint64_t p_indices  = 0;
    if (!cli.Read<uint64_t>(tr_data + codm::kTrMatricesOff, p_matrices)) return false;
    if (!cli.Read<uint64_t>(tr_data + codm::kTrIndicesOff,  p_indices))  return false;
    p_matrices = byte_mem::Client::UntagUserPtr(p_matrices);
    p_indices  = byte_mem::Client::UntagUserPtr(p_indices);
    if (!IsValidPtr(p_matrices) || !IsValidPtr(p_indices)) return false;

    byte_mem::UnityMatrix34 cur_mat{};
    if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(index) * codm::kTrMatrixStride,
                     &cur_mat, sizeof(cur_mat))) {
        return false;
    }

    byte_mem::Vec3 result = { cur_mat.vec0.x, cur_mat.vec0.y, cur_mat.vec0.z };
    int32_t parent_idx = -1;
    if (!cli.Read<int32_t>(p_indices + static_cast<uint64_t>(index) * sizeof(int32_t), parent_idx)) {
        return false;
    }

    int hops = 0;
    while (parent_idx >= 0 && parent_idx < 65536 && hops < 64) {
        byte_mem::UnityMatrix34 pm{};
        if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(parent_idx) * codm::kTrMatrixStride,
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

    if (!IsPlausibleCoord(result)) return false;
    out_pos = result;
    return true;
}

static bool WorldToScreen(const float m[16], const byte_mem::Vec3& w,
                          float sw, float sh, float& out_sx, float& out_sy, float& out_w) {
    // Column-major 4x4 VP matrix (locked at nativeCam + 0x0C0)
    const float cx = m[0] * w.x + m[4] * w.y + m[8]  * w.z + m[12];
    const float cy = m[1] * w.x + m[5] * w.y + m[9]  * w.z + m[13];
    const float cw = m[3] * w.x + m[7] * w.y + m[11] * w.z + m[15];
    out_w = cw;
    if (!std::isfinite(cw) || cw < 0.05f) return false;
    const float nx = cx / cw;
    const float ny = cy / cw;
    if (!std::isfinite(nx) || !std::isfinite(ny)) return false;
    out_sx = (sw * 0.5f) * (1.0f + nx);
    out_sy = (sh * 0.5f) * (1.0f - ny);
    return true;
}

static std::string ReadActiveGameUdpServer(int32_t pid) {
    if (pid <= 0) return "";
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/net/udp", pid);
    std::ifstream ifs(path);
    if (!ifs.is_open()) return "";

    std::string line;
    std::getline(ifs, line); // skip header
    while (std::getline(ifs, line)) {
        std::istringstream iss(line);
        std::string idx, local_s, rem_s;
        if (!(iss >> idx >> local_s >> rem_s)) continue;
        unsigned int ip_hex = 0, port_hex = 0;
        if (std::sscanf(rem_s.c_str(), "%X:%X", &ip_hex, &port_hex) != 2) continue;
        if (ip_hex == 0 || port_hex == 0) continue;
        if ((ip_hex & 0xFFU) == 127U) continue;
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u:%u",
                      ip_hex & 0xFFU, (ip_hex >> 8) & 0xFFU,
                      (ip_hex >> 16) & 0xFFU, (ip_hex >> 24) & 0xFFU, port_hex);
        return std::string(buf);
    }
    return "";
}

static void RestoreAllHitboxes(byte_mem::Client& cli,
                               std::unordered_map<uint64_t, OrigColliderBox>& cache) {
    for (const auto& kv : cache) {
        const float box[3] = { kv.second.x, kv.second.y, kv.second.z };
        cli.WriteRaw(kv.first + codm::kColliderBoxX, box, sizeof(box));
    }
    cache.clear();
}

static void ApplyHitboxForPawn(byte_mem::Client& cli, uint64_t pawn,
                               float head_scale, float body_scale,
                               std::unordered_map<uint64_t, OrigColliderBox>& cache) {
    uint64_t col_list = 0;
    if (!cli.Read<uint64_t>(pawn + codm::kPawnColliderList, col_list) || !IsValidPtr(col_list))
        return;

    uint64_t items = 0;
    int32_t  count = 0;
    cli.Read<uint64_t>(col_list + 0x10, items);
    cli.Read<int32_t>(col_list + 0x18, count);
    if (!IsValidPtr(items) || count <= 0 || count > 64) return;

    for (int32_t i = 0; i < count; ++i) {
        uint64_t ac = 0;
        if (!cli.Read<uint64_t>(items + 0x20 + static_cast<uint64_t>(i) * 8ULL, ac) ||
            !IsValidPtr(ac)) {
            continue;
        }
        uint16_t hg = 0;
        if (!cli.Read<uint16_t>(ac + codm::kColliderHitGroup, hg)) continue;

        auto it = cache.find(ac);
        if (it == cache.end()) {
            float orig_arr[3]{};
            if (!cli.ReadRaw(ac + codm::kColliderBoxX, orig_arr, sizeof(orig_arr))) {
                continue;
            }
            if (!std::isfinite(orig_arr[0]) || orig_arr[0] <= 0.001f || orig_arr[0] > 10.0f) continue;
            it = cache.emplace(ac, OrigColliderBox{ orig_arr[0], orig_arr[1], orig_arr[2] }).first;
        }

        const bool is_head = (hg == 1 || hg == 2);
        const float s = is_head ? head_scale : body_scale;
        const float scaled[3] = { it->second.x * s, it->second.y * s, it->second.z * s };
        cli.WriteRaw(ac + codm::kColliderBoxX, scaled, sizeof(scaled));
    }
}

static bool ReadPawnListRaw(const byte_mem::Client& cli, uint64_t match_game, uint64_t list_off,
                            uint64_t& out_items, int32_t& out_count) {
    uint64_t list_ptr = 0;
    if (!cli.Read<uint64_t>(match_game + list_off, list_ptr) || !IsValidPtr(list_ptr)) return false;
    out_items = 0;
    out_count = 0;
    cli.Read<uint64_t>(list_ptr + 0x10, out_items);
    cli.Read<int32_t>(list_ptr + 0x18, out_count);
    return IsValidPtr(out_items) && out_count > 0 && out_count <= 128;
}

static void ReaderLoop() {
    byte_mem::Client cli;
    bool driver_open = false;
    int32_t pid = 0;
    uint64_t unity_base = 0;
    uint64_t unity_size = 0;
    std::unordered_map<uint64_t, OrigColliderBox> hitbox_cache;
    bool hitbox_was_active = false;
    int tick = 0;

    while (g_running.load()) {
        OverlayConfig cfg;
        {
            std::lock_guard<std::mutex> lk(g_cfg_mtx);
            cfg = g_cfg;
        }

        if (g_force_rescan.exchange(false)) {
            if (hitbox_was_active && driver_open && pid > 0) {
                RestoreAllHitboxes(cli, hitbox_cache);
                hitbox_was_active = false;
            }
            cli.Close();
            driver_open = false;
            pid = 0;
            unity_base = 0;
        }

        if (!driver_open) {
            if (cli.Open(g_dev_path) || cli.Open("/dev/byte_kmem")) {
                driver_open = true;
                LOGI("Connected to kernel driver (%s)", g_dev_path.c_str());
            } else {
                FrameSnapshot empty{};
                {
                    std::lock_guard<std::mutex> lk(g_snap_mtx);
                    g_snap = std::move(empty);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                continue;
            }
        }

        if (pid <= 0 || unity_base == 0 || (tick % 240 == 0)) {
            int32_t found = byte_mem::Client::FindPidByPackage("com.garena.game.codm");
            if (found != pid) {
                hitbox_cache.clear();
                hitbox_was_active = false;
                pid = found;
                unity_base = 0;
            }
            if (pid > 0 && unity_base == 0) {
                cli.SetTargetPid(pid);
                cli.GetModuleBase("libunity.so", unity_base, unity_size);
            }
        }

        FrameSnapshot snap{};
        snap.driver_ok  = driver_open;
        snap.game_pid   = pid;
        snap.unity_base = unity_base;

        if (pid > 0 && unity_base != 0) {
            // 1. MatchGame (1-ioctl 4-hop chain)
            cli.ReadChain<uint64_t>(unity_base,
                                    { codm::kRvaMatchGameTypeInfoSlot, 0x0ULL,
                                      codm::kIl2CppStaticFieldsOff, codm::kMatchGameStaticOff },
                                    snap.match_game);

            // 2. LocalPawn (1-ioctl 5-hop chain)
            cli.ReadChain<uint64_t>(unity_base,
                                    { codm::kRvaLocalPawnTypeInfoSlot, 0x0ULL,
                                      codm::kIl2CppStaticFieldsOff, 0x0ULL,
                                      codm::kLocalPawnCtrlFieldOff },
                                    snap.local_pawn);

            // 3. Native Camera + 4x4 VP Matrix
            uint64_t native_cam = 0;
            if (cli.Read<uint64_t>(unity_base + codm::kRvaNativeMainCameraSlot, native_cam)) {
                native_cam = byte_mem::Client::UntagUserPtr(native_cam);
                if (IsValidPtr(native_cam) &&
                    cli.ReadRaw(native_cam + codm::kNativeCamVpMatrixOff, snap.vp, sizeof(snap.vp))) {
                    const float w2 = snap.vp[3] * snap.vp[3] + snap.vp[7] * snap.vp[7] + snap.vp[11] * snap.vp[11];
                    if (std::isfinite(w2) && w2 > 0.85f && w2 < 1.15f) {
                        snap.has_vp = true;
                        snap.cam_yaw_rad = std::atan2(snap.vp[3], snap.vp[11]);
                    }
                }
            }

            // 4. LocalPawn world pos & team ID
            int32_t local_team = -1;
            if (IsValidPtr(snap.local_pawn)) {
                cli.ReadChain<int32_t>(snap.local_pawn, { codm::kPawnPlayerInfo, codm::kInfoTeamId }, local_team);
                uint64_t lp_head = 0;
                if (cli.Read<uint64_t>(snap.local_pawn + codm::kPawnHeadBone, lp_head)) {
                    snap.has_local = ReadLockedTransformPos(cli, lp_head, snap.local_pos);
                }
            }

            // 5. EnemyPawns list (with AllPawns fallback)
            if (IsValidPtr(snap.match_game)) {
                uint64_t items_arr = 0;
                int32_t  count     = 0;
                bool used_all_fallback = false;
                if (!ReadPawnListRaw(cli, snap.match_game, codm::kBaseGameEnemyPawns, items_arr, count)) {
                    used_all_fallback = ReadPawnListRaw(cli, snap.match_game, codm::kBaseGameAllPawns, items_arr, count);
                }

                if (count > 0 && IsValidPtr(items_arr)) {
                    snap.enemies.reserve(static_cast<size_t>(count));
                    for (int32_t i = 0; i < count; ++i) {
                        uint64_t pawn = 0;
                        if (!cli.Read<uint64_t>(items_arr + 0x20 + static_cast<uint64_t>(i) * 8ULL, pawn) ||
                            !IsValidPtr(pawn)) {
                            continue;
                        }
                        if (pawn == snap.local_pawn) continue;

                        uint8_t alive = 0, is_bot = 0;
                        cli.Read<uint8_t>(pawn + codm::kPawnIsAlive, alive);
                        if (alive == 0) continue;

                        int32_t team_id = -1;
                        cli.ReadChain<int32_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoTeamId }, team_id);
                        if (used_all_fallback && local_team >= 0 && team_id == local_team) continue;

                        cli.Read<uint8_t>(pawn + codm::kPawnIsBot, is_bot);
                        PawnState ps{};
                        ps.pawn    = pawn;
                        ps.alive   = true;
                        ps.is_bot  = (is_bot != 0);
                        ps.team_id = team_id;

                        cli.ReadChain<float>(pawn, { codm::kPawnAttackableInfo, codm::kAttackHealth }, ps.hp);
                        cli.ReadChain<float>(pawn, { codm::kPawnAttackableInfo, codm::kAttackMaxHealth }, ps.max_hp);
                        if (ps.max_hp <= 0.0f) ps.max_hp = 100.0f;

                        uint64_t nick_ptr = 0;
                        cli.ReadChain<uint64_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoNickName }, nick_ptr);
                        ps.nick = ps.is_bot ? "BOT" : "ENEMY";
                        cli.ReadIl2CppString(nick_ptr, ps.nick);

                        uint64_t head_tr = 0;
                        if (cli.Read<uint64_t>(pawn + codm::kPawnHeadBone, head_tr) &&
                            ReadLockedTransformPos(cli, head_tr, ps.head_pos)) {
                            ps.has_pos  = true;
                            ps.feet_pos = { ps.head_pos.x, ps.head_pos.y - 1.55f, ps.head_pos.z };
                            if (snap.has_local) {
                                const float dx = ps.head_pos.x - snap.local_pos.x;
                                const float dy = ps.head_pos.y - snap.local_pos.y;
                                const float dz = ps.head_pos.z - snap.local_pos.z;
                                ps.dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                            }
                        }

                        if (cfg.hitbox_enabled) {
                            ApplyHitboxForPawn(cli, pawn, cfg.hitbox_head_scale, cfg.hitbox_body_scale, hitbox_cache);
                            hitbox_was_active = true;
                        }

                        snap.enemies.push_back(std::move(ps));
                    }
                }
            }

            if (!cfg.hitbox_enabled && hitbox_was_active) {
                RestoreAllHitboxes(cli, hitbox_cache);
                hitbox_was_active = false;
            }

            if (cfg.show_server_ip && (tick % 60 == 0)) {
                snap.server_ip = ReadActiveGameUdpServer(pid);
            } else {
                std::lock_guard<std::mutex> lk(g_snap_mtx);
                snap.server_ip = g_snap.server_ip;
            }
        }

        {
            std::lock_guard<std::mutex> lk(g_snap_mtx);
            g_snap = std::move(snap);
        }

        ++tick;
        std::this_thread::sleep_for(std::chrono::milliseconds(8)); // ~120 Hz
    }

    if (hitbox_was_active && driver_open && pid > 0) {
        RestoreAllHitboxes(cli, hitbox_cache);
    }
    cli.Close();
}

static void ApplyLuveunTheme(float alpha) {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 14.0f;
    s.FrameRounding     = 8.0f;
    s.GrabRounding      = 8.0f;
    s.TabRounding       = 8.0f;
    s.PopupRounding     = 10.0f;
    s.WindowBorderSize  = 1.2f;
    s.FrameBorderSize   = 0.8f;
    s.WindowPadding     = ImVec2(14.0f, 12.0f);
    s.FramePadding      = ImVec2(10.0f, 6.0f);
    s.ItemSpacing       = ImVec2(10.0f, 8.0f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.06f, 0.05f, 0.11f, alpha);
    c[ImGuiCol_TitleBg]          = ImVec4(0.11f, 0.07f, 0.20f, alpha);
    c[ImGuiCol_TitleBgActive]    = ImVec4(0.24f, 0.12f, 0.42f, alpha);
    c[ImGuiCol_Border]           = ImVec4(0.60f, 0.36f, 1.00f, 0.55f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.13f, 0.10f, 0.22f, 0.85f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.22f, 0.15f, 0.36f, 0.90f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.35f, 0.20f, 0.58f, 0.95f);
    c[ImGuiCol_CheckMark]        = ImVec4(0.75f, 0.52f, 1.00f, 1.00f);
    c[ImGuiCol_SliderGrab]       = ImVec4(0.62f, 0.36f, 1.00f, 1.00f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.80f, 0.58f, 1.00f, 1.00f);
    c[ImGuiCol_Button]           = ImVec4(0.32f, 0.18f, 0.55f, 0.85f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.48f, 0.26f, 0.78f, 0.95f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.62f, 0.36f, 1.00f, 1.00f);
    c[ImGuiCol_Tab]              = ImVec4(0.14f, 0.09f, 0.25f, 0.85f);
    c[ImGuiCol_TabHovered]       = ImVec4(0.45f, 0.24f, 0.75f, 0.95f);
    c[ImGuiCol_TabActive]        = ImVec4(0.55f, 0.30f, 0.92f, 1.00f);
    c[ImGuiCol_Text]             = ImVec4(0.95f, 0.93f, 1.00f, 1.00f);
}

static void DrawCornerBox(ImDrawList* dl, float x, float y, float w, float h, ImU32 col, float t) {
    const float lw = w * 0.28f;
    const float lh = h * 0.22f;
    dl->AddLine(ImVec2(x, y),         ImVec2(x + lw, y),         col, t);
    dl->AddLine(ImVec2(x, y),         ImVec2(x, y + lh),         col, t);
    dl->AddLine(ImVec2(x + w, y),     ImVec2(x + w - lw, y),     col, t);
    dl->AddLine(ImVec2(x + w, y),     ImVec2(x + w, y + lh),     col, t);
    dl->AddLine(ImVec2(x, y + h),     ImVec2(x + lw, y + h),     col, t);
    dl->AddLine(ImVec2(x, y + h),     ImVec2(x, y + h - lh),     col, t);
    dl->AddLine(ImVec2(x + w, y + h), ImVec2(x + w - lw, y + h), col, t);
    dl->AddLine(ImVec2(x + w, y + h), ImVec2(x + w, y + h - lh), col, t);
}

static void DrawEspAndHud(const FrameSnapshot& snap, const OverlayConfig& cfg, float sw, float sh, float fps) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    if (cfg.show_status_pill) {
        char status[160];
        std::snprintf(status, sizeof(status), "BYTE v2 | %s | PID:%d | %.0f FPS",
                      snap.driver_ok ? "DRV OK" : "NO DRV", snap.game_pid, fps);
        const ImVec2 ts = ImGui::CalcTextSize(status);
        dl->AddRectFilled(ImVec2(18, 14), ImVec2(36 + ts.x, 38), IM_COL32(16, 12, 28, 185), 8.0f);
        dl->AddRect(ImVec2(18, 14), ImVec2(36 + ts.x, 38), IM_COL32(155, 92, 255, 190), 8.0f, 0, 1.2f);
        dl->AddText(ImVec2(27, 19), IM_COL32(235, 225, 255, 255), status);
    }

    if (cfg.show_server_ip && !snap.server_ip.empty()) {
        char ipbuf[96];
        std::snprintf(ipbuf, sizeof(ipbuf), "SERVER %s", snap.server_ip.c_str());
        const ImVec2 ts = ImGui::CalcTextSize(ipbuf);
        dl->AddRectFilled(ImVec2(18, 44), ImVec2(36 + ts.x, 66), IM_COL32(16, 12, 28, 175), 7.0f);
        dl->AddText(ImVec2(27, 48), IM_COL32(140, 255, 190, 255), ipbuf);
    }

    if (cfg.show_fov_circle) {
        dl->AddCircle(ImVec2(sw * 0.5f, sh * 0.5f), cfg.fov_radius,
                      IM_COL32(175, 115, 255, 165), 64, 1.5f);
    }

    int visible_enemies = 0;
    for (const auto& e : snap.enemies) {
        if (cfg.hide_bots && e.is_bot) continue;
        ++visible_enemies;
    }

    if (cfg.esp_enabled && cfg.esp_counter && snap.match_game != 0) {
        char cnt[48];
        std::snprintf(cnt, sizeof(cnt), "ENEMIES: %d", visible_enemies);
        const ImVec2 ts = ImGui::CalcTextSize(cnt);
        const float cx = sw * 0.5f;
        dl->AddRectFilled(ImVec2(cx - ts.x * 0.5f - 18, 16),
                          ImVec2(cx + ts.x * 0.5f + 18, 46),
                          IM_COL32(18, 12, 32, 200), 12.0f);
        dl->AddRect(ImVec2(cx - ts.x * 0.5f - 18, 16),
                    ImVec2(cx + ts.x * 0.5f + 18, 46),
                    visible_enemies > 0 ? IM_COL32(255, 75, 130, 220) : IM_COL32(140, 95, 255, 180),
                    12.0f, 0, 1.5f);
        dl->AddText(ImVec2(cx - ts.x * 0.5f, 23), IM_COL32(255, 255, 255, 255), cnt);
    }

    if (cfg.esp_enabled && snap.has_vp) {
        const ImVec2 line_origin(sw * 0.5f,
                                 cfg.esp_line_anchor == 0 ? 48.0f :
                                 (cfg.esp_line_anchor == 1 ? sh * 0.5f : sh - 12.0f));

        for (const auto& e : snap.enemies) {
            if (cfg.hide_bots && e.is_bot) continue;
            if (!e.has_pos) continue;

            float hx = 0, hy = 0, hw = 0;
            float fx = 0, fy = 0, fw = 0;
            const bool front_h = WorldToScreen(snap.vp, e.head_pos, sw, sh, hx, hy, hw);
            const bool front_f = WorldToScreen(snap.vp, e.feet_pos, sw, sh, fx, fy, fw);
            const ImU32 col = e.is_bot ? IM_COL32(110, 220, 255, 240) : IM_COL32(185, 105, 255, 255);

            const bool on_screen = front_h && hx >= -40.0f && hx <= sw + 40.0f &&
                                   hy >= -40.0f && hy <= sh + 40.0f;

            if (!on_screen) {
                if (cfg.esp_arrows && snap.has_local) {
                    const float dx = e.head_pos.x - snap.local_pos.x;
                    const float dz = e.head_pos.z - snap.local_pos.z;
                    const float rel = std::atan2(dx, dz) - snap.cam_yaw_rad;
                    const float r   = std::min(sw, sh) * 0.36f;
                    const float ax  = sw * 0.5f + std::sin(rel) * r;
                    const float ay  = sh * 0.5f - std::cos(rel) * r;
                    dl->AddCircleFilled(ImVec2(ax, ay), 6.0f, col);
                }
                continue;
            }

            const float box_h = front_f ? std::clamp(std::fabs(fy - hy) * 1.12f, 24.0f, sh * 0.8f)
                                        : std::clamp(700.0f / std::max(hw, 1.0f), 24.0f, 360.0f);
            const float box_w = box_h * 0.52f;
            const float bx    = hx - box_w * 0.5f;
            const float by    = hy - box_h * 0.10f;

            if (cfg.esp_lines) {
                dl->AddLine(line_origin, ImVec2(hx, by), col, 1.4f);
            }
            if (cfg.esp_box) {
                if (cfg.esp_corner_box) {
                    DrawCornerBox(dl, bx, by, box_w, box_h, col, 2.0f);
                } else {
                    dl->AddRect(ImVec2(bx, by), ImVec2(bx + box_w, by + box_h), col, 2.0f, 0, 1.8f);
                }
            }
            if (cfg.esp_head_dot) {
                dl->AddCircle(ImVec2(hx, hy), std::clamp(box_w * 0.14f, 3.0f, 12.0f),
                              IM_COL32(255, 90, 150, 255), 16, 1.8f);
            }
            if (cfg.esp_health) {
                const float ratio = std::clamp(e.hp / std::max(e.max_hp, 1.0f), 0.0f, 1.0f);
                const float bar_x = bx - 7.0f;
                const ImU32 hp_col = ratio > 0.5f ? IM_COL32(90, 255, 145, 255)
                                                  : (ratio > 0.25f ? IM_COL32(255, 210, 70, 255)
                                                                   : IM_COL32(255, 70, 90, 255));
                dl->AddRectFilled(ImVec2(bar_x, by), ImVec2(bar_x + 4.0f, by + box_h), IM_COL32(0, 0, 0, 170));
                dl->AddRectFilled(ImVec2(bar_x, by + box_h * (1.0f - ratio)),
                                  ImVec2(bar_x + 4.0f, by + box_h), hp_col);
            }
            if (cfg.esp_name || cfg.esp_distance) {
                char label[96];
                if (cfg.esp_name && cfg.esp_distance && e.dist > 0.1f) {
                    std::snprintf(label, sizeof(label), "%s [%.0fm]", e.nick.c_str(), e.dist);
                } else if (cfg.esp_name) {
                    std::snprintf(label, sizeof(label), "%s", e.nick.c_str());
                } else {
                    std::snprintf(label, sizeof(label), "%.0fm", e.dist);
                }
                const ImVec2 ts = ImGui::CalcTextSize(label);
                dl->AddText(ImVec2(hx - ts.x * 0.5f + 1.0f, by - ts.y - 3.0f), IM_COL32(0, 0, 0, 220), label);
                dl->AddText(ImVec2(hx - ts.x * 0.5f, by - ts.y - 4.0f), IM_COL32(255, 255, 255, 255), label);
            }
        }
    }

    if (cfg.radar_enabled && snap.has_local) {
        const float rsz = cfg.radar_size;
        const float rx0 = sw - rsz - 24.0f;
        const float ry0 = 24.0f;
        const ImVec2 rc(rx0 + rsz * 0.5f, ry0 + rsz * 0.5f);
        const float rad = rsz * 0.5f;

        dl->AddCircleFilled(rc, rad, IM_COL32(14, 10, 26, 185), 48);
        dl->AddCircle(rc, rad, IM_COL32(155, 92, 255, 210), 48, 1.6f);
        dl->AddCircle(rc, rad * 0.5f, IM_COL32(155, 92, 255, 70), 32, 1.0f);
        dl->AddLine(ImVec2(rc.x - rad, rc.y), ImVec2(rc.x + rad, rc.y), IM_COL32(155, 92, 255, 65), 1.0f);
        dl->AddLine(ImVec2(rc.x, rc.y - rad), ImVec2(rc.x, rc.y + rad), IM_COL32(155, 92, 255, 65), 1.0f);
        dl->AddCircleFilled(rc, 4.0f, IM_COL32(120, 255, 190, 255));

        const float cs = cfg.radar_rotate ? std::cos(-snap.cam_yaw_rad) : 1.0f;
        const float sn = cfg.radar_rotate ? std::sin(-snap.cam_yaw_rad) : 0.0f;

        for (const auto& e : snap.enemies) {
            if (cfg.hide_bots && e.is_bot) continue;
            if (!e.has_pos) continue;
            const float dx = e.head_pos.x - snap.local_pos.x;
            const float dz = e.head_pos.z - snap.local_pos.z;
            const float rx = (dx * cs - dz * sn) / std::max(cfg.radar_range, 10.0f);
            const float ry = -(dx * sn + dz * cs) / std::max(cfg.radar_range, 10.0f);
            const float len = std::sqrt(rx * rx + ry * ry);
            const float clamp_s = (len > 0.94f) ? (0.94f / len) : 1.0f;
            const ImVec2 pt(rc.x + rx * clamp_s * rad, rc.y + ry * clamp_s * rad);
            dl->AddCircleFilled(pt, 4.2f, e.is_bot ? IM_COL32(110, 220, 255, 255) : IM_COL32(255, 80, 145, 255));
        }
    }
}

static void DrawLuveunMenu(const FrameSnapshot& snap) {
    if (!g_menu_open.load()) return;

    OverlayConfig cfg;
    {
        std::lock_guard<std::mutex> lk(g_cfg_mtx);
        cfg = g_cfg;
    }

    ApplyLuveunTheme(cfg.ui_alpha);
    ImGui::SetNextWindowSize(ImVec2(560.0f, 430.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(80.0f, 80.0f), ImGuiCond_FirstUseEver);

    if (ImGui::Begin("BYTE // External Luveun Stage 2", nullptr, ImGuiWindowFlags_NoCollapse)) {
        if (ImGui::BeginTabBar("ByteTabs")) {
            if (ImGui::BeginTabItem("ESP")) {
                ImGui::Checkbox("Enable ESP", &cfg.esp_enabled);
                ImGui::SameLine();
                ImGui::Checkbox("Hide Bots", &cfg.hide_bots);
                ImGui::Separator();
                ImGui::Checkbox("Player Boxes", &cfg.esp_box);
                ImGui::SameLine();
                ImGui::Checkbox("Corner Style", &cfg.esp_corner_box);
                ImGui::Checkbox("Snaplines", &cfg.esp_lines);
                ImGui::SameLine();
                ImGui::Combo("Anchor", &cfg.esp_line_anchor, "Top\0Center\0Bottom\0");
                ImGui::Checkbox("Head Dot", &cfg.esp_head_dot);
                ImGui::SameLine();
                ImGui::Checkbox("Health Bar", &cfg.esp_health);
                ImGui::Checkbox("Names", &cfg.esp_name);
                ImGui::SameLine();
                ImGui::Checkbox("Distance", &cfg.esp_distance);
                ImGui::Checkbox("Enemy Counter", &cfg.esp_counter);
                ImGui::SameLine();
                ImGui::Checkbox("Off-Screen Arrows", &cfg.esp_arrows);
                ImGui::Checkbox("Show FOV Circle", &cfg.show_fov_circle);
                if (cfg.show_fov_circle) {
                    ImGui::SliderFloat("FOV Radius", &cfg.fov_radius, 40.0f, 450.0f, "%.0f px");
                }
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Radar & HUD")) {
                ImGui::Checkbox("2D Mini Radar", &cfg.radar_enabled);
                ImGui::Checkbox("Rotate Radar With View", &cfg.radar_rotate);
                ImGui::SliderFloat("Radar Range", &cfg.radar_range, 20.0f, 200.0f, "%.0f m");
                ImGui::SliderFloat("Radar Size", &cfg.radar_size, 120.0f, 320.0f, "%.0f px");
                ImGui::Separator();
                ImGui::Checkbox("Live Server IP:Port HUD", &cfg.show_server_ip);
                ImGui::Checkbox("Driver Status Pill", &cfg.show_status_pill);
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Hitbox")) {
                ImGui::TextWrapped("External BYTE_IOC_WRITE collider scaler (auto-restores vanilla values when OFF).");
                ImGui::Separator();
                ImGui::Checkbox("Enable Resizable Hitbox", &cfg.hitbox_enabled);
                ImGui::SliderFloat("Head Hitbox Scale", &cfg.hitbox_head_scale, 1.0f, 4.0f, "%.2fx");
                ImGui::SliderFloat("Body Hitbox Scale", &cfg.hitbox_body_scale, 1.0f, 4.0f, "%.2fx");
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Status")) {
                ImGui::Text("Driver Node : %s (%s)", g_dev_path.c_str(), snap.driver_ok ? "CONNECTED" : "OFFLINE");
                ImGui::Text("CODM PID    : %d", snap.game_pid);
                ImGui::Text("libunity.so : 0x%016llx", static_cast<unsigned long long>(snap.unity_base));
                ImGui::Text("MatchGame   : 0x%016llx", static_cast<unsigned long long>(snap.match_game));
                ImGui::Text("LocalPawn   : 0x%016llx", static_cast<unsigned long long>(snap.local_pawn));
                ImGui::Text("Enemies     : %zu | VP Matrix: %s", snap.enemies.size(), snap.has_vp ? "LOCKED" : "WAIT");
                ImGui::SliderFloat("Menu Opacity", &cfg.ui_alpha, 0.45f, 1.0f, "%.2f");
                if (ImGui::Button("Rescan Game / Reconnect")) {
                    g_force_rescan.store(true);
                }
                ImGui::SameLine();
                if (ImGui::Button("Exit Overlay Cleanly")) {
                    g_exit_requested.store(true);
                    g_running.store(false);
                }
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();

    {
        std::lock_guard<std::mutex> lk(g_cfg_mtx);
        g_cfg = cfg;
    }
}

static void RenderLoop() {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLConfig  egl_cfg = nullptr;
    bool       imgui_ready = false;

    auto teardown = [&]() {
        if (imgui_ready) {
            ImGui_ImplOpenGL3_Shutdown();
            ImGui::DestroyContext();
            imgui_ready = false;
        }
        if (display != EGL_NO_DISPLAY) {
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
            if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
            eglTerminate(display);
        }
        display = EGL_NO_DISPLAY;
        context = EGL_NO_CONTEXT;
        surface = EGL_NO_SURFACE;
    };

    auto last_t = std::chrono::steady_clock::now();
    float fps = 60.0f;

    while (g_running.load()) {
        ANativeWindow* win = nullptr;
        int w = 0, h = 0;
        bool dirty = false;
        {
            std::lock_guard<std::mutex> lk(g_win_mtx);
            win   = g_window;
            w     = g_surface_w;
            h     = g_surface_h;
            dirty = g_surface_dirty;
            g_surface_dirty = false;
        }

        if (!win || w <= 0 || h <= 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            continue;
        }

        if (dirty || display == EGL_NO_DISPLAY) {
            teardown();
            display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
            if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr)) {
                LOGE("eglInitialize failed");
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                continue;
            }
            const EGLint cfg_attrs[] = {
                EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
                EGL_RED_SIZE,        8,
                EGL_GREEN_SIZE,      8,
                EGL_BLUE_SIZE,       8,
                EGL_ALPHA_SIZE,      8,
                EGL_DEPTH_SIZE,      0,
                EGL_NONE
            };
            EGLint num_cfg = 0;
            if (!eglChooseConfig(display, cfg_attrs, &egl_cfg, 1, &num_cfg) || num_cfg < 1) {
                LOGE("eglChooseConfig failed");
                teardown();
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                continue;
            }
            const EGLint ctx_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
            context = eglCreateContext(display, egl_cfg, EGL_NO_CONTEXT, ctx_attrs);
            surface = eglCreateWindowSurface(display, egl_cfg, win, nullptr);
            if (context == EGL_NO_CONTEXT || surface == EGL_NO_SURFACE ||
                !eglMakeCurrent(display, surface, surface, context)) {
                LOGE("EGL surface/context bind failed");
                teardown();
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                continue;
            }
            eglSwapInterval(display, 0);

            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.FontGlobalScale = 1.65f;
            ImGui_ImplOpenGL3_Init("#version 300 es");
            imgui_ready = true;
            LOGI("EGL + ImGui ready (%dx%d)", w, h);
        }

        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));

        const auto now = std::chrono::steady_clock::now();
        const float dt = std::chrono::duration<float>(now - last_t).count();
        last_t = now;
        if (dt > 0.0001f && dt < 0.5f) {
            io.DeltaTime = dt;
            fps = fps * 0.9f + (1.0f / dt) * 0.1f;
        }

        std::vector<TouchEvent> events;
        {
            std::lock_guard<std::mutex> lk(g_touch_mtx);
            events.swap(g_touch_queue);
        }
        for (const auto& ev : events) {
            io.AddMousePosEvent(ev.x, ev.y);
            if (ev.action == 0) io.AddMouseButtonEvent(0, true);
            else if (ev.action == 1 || ev.action == 3) io.AddMouseButtonEvent(0, false);
        }

        FrameSnapshot snap;
        {
            std::lock_guard<std::mutex> lk(g_snap_mtx);
            snap = g_snap;
        }
        OverlayConfig cfg;
        {
            std::lock_guard<std::mutex> lk(g_cfg_mtx);
            cfg = g_cfg;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();

        DrawEspAndHud(snap, cfg, static_cast<float>(w), static_cast<float>(h), fps);
        DrawLuveunMenu(snap);

        ImGui::Render();
        glViewport(0, 0, w, h);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        eglSwapBuffers(display, surface);
    }

    teardown();
}

} // namespace

extern "C" {

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeInit(JNIEnv* env, jclass, jstring jdev) {
    if (jdev) {
        const char* s = env->GetStringUTFChars(jdev, nullptr);
        if (s && s[0] != '\0') g_dev_path = s;
        if (s) env->ReleaseStringUTFChars(jdev, s);
    }
    if (!g_running.exchange(true)) {
        g_reader_thread = std::thread(ReaderLoop);
        g_render_thread = std::thread(RenderLoop);
    }
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeOnSurfaceCreated(JNIEnv* env, jclass,
                                                                   jobject surface, jint w, jint h) {
    ANativeWindow* nw = ANativeWindow_fromSurface(env, surface);
    std::lock_guard<std::mutex> lk(g_win_mtx);
    if (g_window) ANativeWindow_release(g_window);
    g_window        = nw;
    g_surface_w     = w;
    g_surface_h     = h;
    g_surface_dirty = true;
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeOnSurfaceChanged(JNIEnv*, jclass, jint w, jint h) {
    std::lock_guard<std::mutex> lk(g_win_mtx);
    g_surface_w     = w;
    g_surface_h     = h;
    g_surface_dirty = true;
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeOnSurfaceDestroyed(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lk(g_win_mtx);
    if (g_window) {
        ANativeWindow_release(g_window);
        g_window = nullptr;
    }
    g_surface_dirty = true;
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeOnTouch(JNIEnv*, jclass,
                                                          jint action, jfloat x, jfloat y) {
    std::lock_guard<std::mutex> lk(g_touch_mtx);
    g_touch_queue.push_back(TouchEvent{ action, x, y });
}

JNIEXPORT jboolean JNICALL Java_ByteOverlayHost_nativeToggleMenu(JNIEnv*, jclass) {
    const bool next = !g_menu_open.load();
    g_menu_open.store(next);
    return next ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_ByteOverlayHost_nativeShouldExit(JNIEnv*, jclass) {
    return g_exit_requested.load() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_ByteOverlayHost_nativeShutdown(JNIEnv*, jclass) {
    g_running.store(false);
    if (g_reader_thread.joinable()) g_reader_thread.join();
    if (g_render_thread.joinable()) g_render_thread.join();
    std::lock_guard<std::mutex> lk(g_win_mtx);
    if (g_window) {
        ANativeWindow_release(g_window);
        g_window = nullptr;
    }
}

} // extern "C"

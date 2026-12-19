// BYTE Stage 2.3 — External Luveun Overlay Engine (Exact Port of Original DrawESP.h + Circular 2D Radar + Vertical Hitbox)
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
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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

namespace {

static constexpr float kPi = 3.14159265358979323846f;
static constexpr int kMaxSkeletonSegs = 16;

struct BoneSeg3D {
    byte_mem::Vec3 from{};
    byte_mem::Vec3 to{};
};

struct OverlayConfig {
    // UI / System
    bool menu_open = true;
    bool show_touch_dot = false;
    bool streamproof = false;    // Default OFF = visible in screenshots!
    int touch_rot_override = -1; // -1=Auto, 0..3

    // Original ESP Settings (ported from DrawESP.h / Main.cpp)
    bool esp_enabled = true;
    int esp_style = 0;           // 0=Classic Original, 1=Ghibli Kitsune + No-Face
    bool esp_box = true;
    bool esp_skeleton = true;
    bool esp_line = true;
    int esp_line_target = 0;     // 0=Top (y=80), 1=Center, 2=Bottom
    bool esp_name = true;
    bool esp_distance = true;
    bool esp_health = true;
    bool esp_count = true;       // Dual [Player | Bot] top counter tabs
    bool esp_alert = true;       // 220px ring rotated alert triangles
    bool hide_bots = false;

    bool crosshair_fov = false;
    int crosshair_type = 0;      // 0=Circle, 1=Plus, 2=Ekis (X)
    float fov_radius = 180.0f;

    float line_thick = 1.6f;
    float skel_thick = 1.8f;

    // Original ESP colors (Main.cpp defaults: Player=Blue, Bot=Bright Green)
    float player_col[4] = { 0.20f, 0.56f, 1.00f, 1.00f };
    float bot_col[4]    = { 0.18f, 0.94f, 0.42f, 1.00f };

    // Original Circular Draggable 2D Mini-Radar (Main.cpp)
    bool radar_enabled = true;
    bool radar_rotate = true;
    float radar_range = 140.0f;
    float radar_size = 185.0f;

    // Resizable Hitbox (Original ApplyHitboxSize + Vertical Height Multiplier)
    bool hitbox_enabled = false;
    float hitbox_head = 2.0f;     // 1.0x .. 15.0x
    float hitbox_body = 1.5f;     // 1.0x .. 15.0x
    float hitbox_vert = 2.5f;     // Extra vertical Y boost (1.0x .. 15.0x)
    bool hitbox_vert_z = false;   // Also apply vertical boost to local Z axis if bone rotated

    // Live Server IP HUD
    bool server_hud = true;
};

struct PawnSnapshot {
    uint64_t pawn = 0;
    std::string nick;
    float hp = 100.0f;
    float max_hp = 100.0f;
    int32_t team_id = -1;
    bool alive = false;
    bool is_bot = false;
    byte_mem::Vec3 head{};
    byte_mem::Vec3 root{};
    float dist = 0.0f;
    bool has_pos = false;
    int bone_count = 0;
    BoneSeg3D bones[kMaxSkeletonSegs]{};
};

struct WorldSnapshot {
    int32_t codm_pid = -1;
    uint64_t unity_base = 0;
    uint64_t match_game = 0;
    uint64_t local_pawn = 0;
    uint64_t native_cam = 0;
    bool has_vp = false;
    float vp[16]{};
    float cam_fwd_x = 0.0f;
    float cam_fwd_z = 1.0f;
    bool has_local_pos = false;
    byte_mem::Vec3 local_pos{};
    int total_real = 0;
    int total_bots = 0;
    std::vector<PawnSnapshot> enemies;
    std::vector<std::string> udp_endpoints;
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
    bool valid = false;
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
    TouchEvent latest_touch{};
    std::string touch_dev_name = "scanning...";
    bool touch_active = false;
    float last_touch_x = 0.0f;
    float last_touch_y = 0.0f;

    // Cached collider -> Transform* offset (auto-calibrated like DrawESP.h)
    std::atomic<int> collider_tr_off{-1};

    // Hitbox backup for clean vanilla restore
    std::unordered_map<uint64_t, OrigCollider> orig_colliders;
    std::unordered_map<uint64_t, OrigPawnBounds> orig_bounds;
    bool hitbox_applied_any = false;
    std::atomic<bool> force_restore_hitboxes{false};

    std::thread render_thread;
    std::thread reader_thread;
    std::thread touch_thread;
};

static EngineState g_eng;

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

// External port of DrawESP.h::TryReadColliderBonePos (auto-calibrates Transform* offset inside AttackableCollider)
static bool ReadColliderBoneExternal(const byte_mem::Client& cli, uint64_t collider,
                                     uint64_t transform_klass, const byte_mem::Vec3& ref_head,
                                     byte_mem::Vec3& out_pos) {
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
        if (Vec3Dist(p, ref_head) > 2.6f) return false;
        out_pos = p;
        return true;
    };

    const int cached = g_eng.collider_tr_off.load(std::memory_order_acquire);
    if (cached >= 0) {
        return try_off(cached);
    }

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
                                  PawnSnapshot& ps) {
    ps.bone_count = 0;
    auto add_bone = [&](const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
        if (ps.bone_count >= kMaxSkeletonSegs) return;
        if (!IsPlausibleWorldCoord(a) || !IsPlausibleWorldCoord(b)) return;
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

    // Read direct spine/neck/hips bones first
    byte_mem::Vec3 d_neck{}, d_spine{}, d_hips{};
    const bool has_neck  = ReadPawnFieldTransform(cli, pawn, codm::kPawnNeckBone,  d_neck);
    const bool has_spine = ReadPawnFieldTransform(cli, pawn, codm::kPawnSpineBone, d_spine);
    const bool has_hips  = ReadPawnFieldTransform(cli, pawn, codm::kPawnHipsBone,  d_hips);

    uint64_t tr_klass = 0;
    if (byte_mem::Client::IsLikelyUserPtr(head_tr)) {
        cli.Read<uint64_t>(head_tr, tr_klass);
        tr_klass = byte_mem::Client::UntagUserPtr(tr_klass);
    }

    // Try full 16-bone AttackableColliders map (exact EspBoneMap from DrawESP.h!)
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
                            bm_ok[bi] = ReadColliderBoneExternal(cli, slot_ptrs[bi], tr_klass, head_world, bm[bi]);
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

    // Fallback: Direct Neck / Spine / Hips / Ankles (exact fallback from DrawESP.h)
    if (!built_full && has_neck && has_spine && has_hips) {
        add_bone(head_world, d_neck);
        add_bone(d_neck, d_spine);
        add_bone(d_spine, d_hips);

        if (has_col_arms) {
            byte_mem::Vec3 l_arm[4] = { d_neck, bm[codm::bone_map::kLeftUpperArm], bm[codm::bone_map::kLeftArm], bm[codm::bone_map::kLeftHand] };
            bool l_ok[4] = {
                true,
                bm_ok[codm::bone_map::kLeftUpperArm] && Vec3Dist(bm[codm::bone_map::kLeftUpperArm], d_neck) < 1.6f,
                bm_ok[codm::bone_map::kLeftArm] && Vec3Dist(bm[codm::bone_map::kLeftArm], d_neck) < 1.6f,
                bm_ok[codm::bone_map::kLeftHand] && Vec3Dist(bm[codm::bone_map::kLeftHand], d_neck) < 1.6f
            };
            add_chain(l_arm, l_ok, 4);

            byte_mem::Vec3 r_arm[4] = { d_neck, bm[codm::bone_map::kRightUpperArm], bm[codm::bone_map::kRightArm], bm[codm::bone_map::kRightHand] };
            bool r_ok[4] = {
                true,
                bm_ok[codm::bone_map::kRightUpperArm] && Vec3Dist(bm[codm::bone_map::kRightUpperArm], d_neck) < 1.6f,
                bm_ok[codm::bone_map::kRightArm] && Vec3Dist(bm[codm::bone_map::kRightArm], d_neck) < 1.6f,
                bm_ok[codm::bone_map::kRightHand] && Vec3Dist(bm[codm::bone_map::kRightHand], d_neck) < 1.6f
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

static bool ProjectColMajor(const float m[16], const byte_mem::Vec3& w,
                            float screen_w, float screen_h,
                            float& out_sx, float& out_sy, float& out_w) {
    const float cx = m[0] * w.x + m[4] * w.y + m[8] * w.z + m[12];
    const float cy = m[1] * w.x + m[5] * w.y + m[9] * w.z + m[13];
    const float cw = m[3] * w.x + m[7] * w.y + m[11] * w.z + m[15];
    out_w = cw;
    if (!std::isfinite(cw) || cw < 0.05f) return false;
    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    if (!std::isfinite(ndc_x) || !std::isfinite(ndc_y)) return false;
    out_sx = (screen_w * 0.5f) * (1.0f + ndc_x);
    out_sy = (screen_h * 0.5f) * (1.0f - ndc_y);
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

// =========================================================================
// External Hitbox Scaler (Original Main.cpp ApplyHitboxSize + Vertical Boost)
// =========================================================================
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

    const float m_head = std::clamp(cfg.hitbox_head, 1.0f, 15.0f);
    const float m_body = std::clamp(cfg.hitbox_body, 1.0f, 15.0f);
    const float m_vert = std::clamp(cfg.hitbox_vert, 1.0f, 15.0f);
    const float max_m  = std::max(m_head, m_body);
    const float vert_m = std::clamp(max_m * m_vert, 1.0f, 25.0f);

    // 1. Pawn broadphase bounding box (exact Main.cpp offsets 0x90, 0xB4, 0xB8, 0xBC)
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
        if (ob.melee_r > 0.05f && ob.melee_r < 25.0f) WriteVal(cli, pawn + codm::kPawnMeleeRadius, ob.melee_r * vert_m);
        if (ob.bx > 0.05f && ob.bx < 25.0f) WriteVal(cli, pawn + codm::kPawnBoundsX, ob.bx * max_m);
        if (ob.by > 0.05f && ob.by < 25.0f) WriteVal(cli, pawn + codm::kPawnBoundsY, ob.by * vert_m);
        if (ob.bz > 0.05f && ob.bz < 25.0f) WriteVal(cli, pawn + codm::kPawnBoundsZ, ob.bz * (cfg.hitbox_vert_z ? vert_m : max_m));
        g_eng.hitbox_applied_any = true;
    }

    // 2. All 16 AttackableColliders (Pawn + 0xA8 -> ac + 0x14/0x18/0x1C)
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
        const float y_mult = std::clamp(mult * m_vert, 1.0f, 25.0f);
        const float z_mult = cfg.hitbox_vert_z ? y_mult : mult;

        if (oc.x > 0.001f && oc.x < 20.0f) WriteVal(cli, ac + codm::kColliderBoxX, oc.x * mult);
        if (oc.y > 0.001f && oc.y < 20.0f) WriteVal(cli, ac + codm::kColliderBoxY, oc.y * y_mult);
        if (oc.z > 0.001f && oc.z < 20.0f) WriteVal(cli, ac + codm::kColliderBoxZ, oc.z * z_mult);
        g_eng.hitbox_applied_any = true;
    }
}

// =========================================================================
// Root Linux /dev/input/event* Multi-Touch Reader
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

        struct input_event evs[32];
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
                if (rot == 1) {
                    sx = ny * sw;
                    sy = (1.0f - nx) * sh;
                } else if (rot == 2) {
                    sx = (1.0f - nx) * sw;
                    sy = (1.0f - ny) * sh;
                } else if (rot == 3) {
                    sx = (1.0f - ny) * sw;
                    sy = nx * sh;
                }

                std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
                g_eng.latest_touch.x = sx;
                g_eng.latest_touch.y = sy;
                g_eng.latest_touch.down = slot0_down;
                g_eng.latest_touch.valid = true;
                g_eng.touch_active = slot0_down;
                g_eng.last_touch_x = sx;
                g_eng.last_touch_y = sy;
            }
        }
    }
    close(fd);
}

// =========================================================================
// Kernel Memory Reader Thread (~100 Hz)
// =========================================================================
static void ReaderThreadMain() {
    byte_mem::Client cli;
    if (!cli.Open(g_eng.dev_path)) {
        return;
    }

    int net_tick = 0;
    int pid_tick = 0;
    int32_t cached_pid = -1;
    uint64_t cached_unity = 0;

    while (g_eng.running.load(std::memory_order_relaxed)) {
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
                g_eng.orig_colliders.clear();
                g_eng.orig_bounds.clear();
                g_eng.hitbox_applied_any = false;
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
            cli.ReadChain<uint64_t>(cached_unity,
                { codm::kRvaMatchGameTypeInfoSlot, 0x0ULL,
                  codm::kIl2CppStaticFieldsOff, codm::kMatchGameStaticOff },
                ws.match_game);

            cli.ReadChain<uint64_t>(cached_unity,
                { codm::kRvaLocalPawnTypeInfoSlot, 0x0ULL,
                  codm::kIl2CppStaticFieldsOff, 0x0ULL,
                  codm::kLocalPawnCtrlFieldOff },
                ws.local_pawn);

            uint64_t ncam = 0;
            if (cli.Read<uint64_t>(cached_unity + codm::kRvaNativeMainCameraSlot, ncam)) {
                ws.native_cam = byte_mem::Client::UntagUserPtr(ncam);
                if (byte_mem::Client::IsLikelyUserPtr(ws.native_cam)) {
                    ws.has_vp = cli.ReadRaw(ws.native_cam + codm::kNativeCamVpMatrixOff,
                                            ws.vp, sizeof(ws.vp));
                    if (ws.has_vp) {
                        // Row 3 (vp[3], vp[7], vp[11]) is the live camera forward vector (+w in front)
                        const float hlen = std::sqrt(ws.vp[3] * ws.vp[3] + ws.vp[11] * ws.vp[11]);
                        if (std::isfinite(hlen) && hlen > 0.05f) {
                            ws.cam_fwd_x = ws.vp[3] / hlen;
                            ws.cam_fwd_z = ws.vp[11] / hlen;
                        }
                    }
                }
            }

            // CRITICAL RADAR FIX: Read LocalPawn's Root pos via m_Mesh (0x630), fallback m_HeadBone (0x310)
            if (byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) {
                ws.has_local_pos = ReadPawnFieldTransform(cli, ws.local_pawn, codm::kPawnMesh, ws.local_pos);
                if (!ws.has_local_pos) {
                    ws.has_local_pos = ReadPawnFieldTransform(cli, ws.local_pawn, codm::kPawnHeadBone, ws.local_pos);
                }
            }

            if (byte_mem::Client::IsLikelyUserPtr(ws.match_game)) {
                uint64_t list_ptr = 0;
                bool ok_list = cli.Read<uint64_t>(ws.match_game + codm::kBaseGameEnemyPawns, list_ptr);
                list_ptr = byte_mem::Client::UntagUserPtr(list_ptr);
                int32_t probe_cnt = 0;
                if (!ok_list || !byte_mem::Client::IsLikelyUserPtr(list_ptr) ||
                    !cli.Read<int32_t>(list_ptr + 0x18ULL, probe_cnt) || probe_cnt <= 0) {
                    ok_list = cli.Read<uint64_t>(ws.match_game + codm::kBaseGameAllPawns, list_ptr);
                    list_ptr = byte_mem::Client::UntagUserPtr(list_ptr);
                }
                if (ok_list && byte_mem::Client::IsLikelyUserPtr(list_ptr)) {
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
                            if (!byte_mem::Client::IsLikelyUserPtr(pawn) || pawn == ws.local_pawn)
                                continue;

                            uint8_t alive = 0, is_bot = 0, is_dead = 0;
                            cli.Read<uint8_t>(pawn + codm::kPawnIsAlive, alive);
                            if (alive == 0) continue;
                            cli.ReadChain<uint8_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoIsPlayerDead }, is_dead);
                            if (is_dead != 0) continue;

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

                            if (ps.has_pos && ws.has_local_pos) {
                                ps.dist = Vec3Dist(ws.local_pos, ps.root);
                            }

                            if (ps.is_bot) ++ws.total_bots;
                            else ++ws.total_real;

                            if (cfg.esp_enabled && cfg.esp_skeleton && ps.has_pos &&
                                (!cfg.hide_bots || !ps.is_bot) &&
                                (!ws.has_local_pos || ps.dist <= 120.0f)) {
                                BuildExternalSkeleton(cli, pawn, head_tr, ps.head, ps);
                            }

                            if (cfg.hitbox_enabled) {
                                ApplyHitboxesForPawn(cli, pawn, cfg);
                            }
                            ws.enemies.push_back(std::move(ps));
                        }
                    }
                }
            }

            if (!cfg.hitbox_enabled || g_eng.force_restore_hitboxes.exchange(false)) {
                RestoreAllHitboxes(cli);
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
// Original DrawESP.h Color & Ghibli / Classic Visual Helpers
// =========================================================================
static inline ImU32 Float4ToU32(const float col[4], ImU32 fallback) {
    if (!col || col[3] <= 0.01f) return fallback;
    const int r = std::clamp(static_cast<int>(std::lround(col[0] * 255.0f)), 0, 255);
    const int g = std::clamp(static_cast<int>(std::lround(col[1] * 255.0f)), 0, 255);
    const int b = std::clamp(static_cast<int>(std::lround(col[2] * 255.0f)), 0, 255);
    return IM_COL32(r, g, b, 255);
}

static inline ImU32 SetAlphaU32(ImU32 col, int a) {
    return (col & 0x00FFFFFFu) | (static_cast<ImU32>(std::clamp(a, 0, 255)) << 24);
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
                                       bool showDist, bool showHealth, int curHp, ImU32 espCol) {
    const ImVec2 nameSz = ImGui::CalcTextSize(nameTxt);
    const ImVec2 distSz = showDist ? ImGui::CalcTextSize(distTxt) : ImVec2(0.0f, 0.0f);
    const float scrollW = 14.5f;
    const float padL = 10.0f;
    const float gapND = showDist ? 6.0f : 0.0f;
    const float maskW = 25.0f;
    const float hpExtra = showHealth ? 7.0f : 0.0f;
    const float textRowW = nameSz.x + distSz.x + gapND;
    const float textRowH = std::max(nameSz.y, distSz.y);

    const float mainW = std::max(84.0f, padL + textRowW + 8.0f + maskW);
    const float mainH = std::max(27.0f, textRowH + 8.0f + hpExtra);
    const float totalW = scrollW + mainW;
    const float dropH = 5.5f;

    const float boxX = anchorX - totalW * 0.5f;
    const float boxY = headTopY - mainH - dropH - 5.0f;
    const float mainX = boxX + scrollW;
    const float mainR = mainX + mainW;
    const float mainB = boxY + mainH;
    const ImU32 inkBg = IM_COL32(10, 10, 14, 222);
    const ImU32 solidInk = IM_COL32(10, 10, 14, 255);

    dl->AddRectFilled(ImVec2(mainX, boxY), ImVec2(mainR, mainB), inkBg, 5.5f);
    dl->AddRect(ImVec2(mainX, boxY), ImVec2(mainR, mainB), espCol, 5.5f, 0, 1.45f);

    const float scrB = mainB + dropH;
    dl->AddRectFilled(ImVec2(boxX, boxY), ImVec2(mainX, scrB), inkBg, 3.8f);
    dl->AddRect(ImVec2(boxX, boxY), ImVec2(mainX, scrB), espCol, 3.8f, 0, 1.45f);
    DrawGhibliVerticalKana(dl, boxX + scrollW * 0.5f, boxY + 2.5f, scrB - 2.5f, espCol);

    const float maskAreaH = mainH - (showHealth ? 3.5f : 0.0f);
    const float ry = std::clamp(maskAreaH * 0.34f, 6.8f, 10.5f);
    DrawGhibliNoFaceMask(dl, ImVec2(mainR - maskW * 0.52f, boxY + maskAreaH * 0.48f), ry * 0.62f, ry, espCol, solidInk);

    const float textZoneL = mainX + padL;
    const float textZoneR = mainR - maskW - 4.0f;
    const float textStartX = textZoneL + std::max(0.0f, (std::max(12.0f, textZoneR - textZoneL) - textRowW) * 0.5f);
    const float contentH = mainH - hpExtra;
    const float nameY = boxY + (contentH - nameSz.y) * 0.5f;
    dl->AddText(ImVec2(textStartX + 1.0f, nameY + 1.0f), IM_COL32(0, 0, 0, 225), nameTxt);
    dl->AddText(ImVec2(textStartX, nameY), espCol, nameTxt);
    if (showDist) {
        const float distX = textStartX + nameSz.x + gapND;
        const float distY = boxY + (contentH - distSz.y) * 0.5f;
        dl->AddText(ImVec2(distX + 1.0f, distY + 1.0f), IM_COL32(0, 0, 0, 210), distTxt);
        dl->AddText(ImVec2(distX, distY), IM_COL32(236, 236, 242, 245), distTxt);
    }
    if (showHealth) {
        const float barL = mainX + 8.0f;
        const float barW = std::max(16.0f, (mainR - maskW - 6.0f) - barL);
        const float barY = mainB - 5.5f;
        const float hpFrac = std::clamp(static_cast<float>(curHp) / 100.0f, 0.0f, 1.0f);
        const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                    std::min(510 * curHp / 100, 255), 0, 255);
        dl->AddRectFilled(ImVec2(barL, barY), ImVec2(barL + barW, barY + 3.2f), IM_COL32(34, 34, 42, 235), 1.6f);
        dl->AddRectFilled(ImVec2(barL, barY), ImVec2(barL + barW * hpFrac, barY + 3.2f), hCol, 1.6f);
    }
}

static void ApplyLuveunStyle() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 14.0f;
    s.ChildRounding = 10.0f;
    s.FrameRounding = 8.0f;
    s.GrabRounding = 8.0f;
    s.TabRounding = 8.0f;
    s.WindowBorderSize = 1.2f;
    s.FramePadding = ImVec2(10.0f, 7.0f);
    s.ItemSpacing = ImVec2(10.0f, 8.0f);
    s.TouchExtraPadding = ImVec2(6.0f, 6.0f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.08f, 0.06f, 0.14f, 0.90f);
    c[ImGuiCol_Border]           = ImVec4(0.58f, 0.35f, 0.98f, 0.72f);
    c[ImGuiCol_TitleBg]          = ImVec4(0.14f, 0.09f, 0.24f, 0.95f);
    c[ImGuiCol_TitleBgActive]    = ImVec4(0.24f, 0.14f, 0.42f, 0.98f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.16f, 0.11f, 0.27f, 0.85f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.28f, 0.18f, 0.46f, 0.92f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.45f, 0.25f, 0.82f, 0.95f);
    c[ImGuiCol_CheckMark]        = ImVec4(0.78f, 0.55f, 1.00f, 1.00f);
    c[ImGuiCol_SliderGrab]       = ImVec4(0.68f, 0.40f, 1.00f, 1.00f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.84f, 0.62f, 1.00f, 1.00f);
    c[ImGuiCol_Button]           = ImVec4(0.36f, 0.20f, 0.64f, 0.90f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.50f, 0.28f, 0.85f, 0.96f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.62f, 0.35f, 1.00f, 1.00f);
    c[ImGuiCol_Tab]              = ImVec4(0.16f, 0.10f, 0.28f, 0.90f);
    c[ImGuiCol_TabHovered]       = ImVec4(0.42f, 0.24f, 0.72f, 0.95f);
    c[ImGuiCol_TabSelected]      = ImVec4(0.54f, 0.30f, 0.90f, 1.00f);
    c[ImGuiCol_Text]             = ImVec4(0.95f, 0.93f, 1.00f, 1.00f);
}

// =========================================================================
// Exact Port of Original DrawESP.h Renderer
// =========================================================================
static void RenderOriginalEsp(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // 1. Original FOV Crosshair (Circle / Plus / Ekis)
    if (cfg.esp_enabled && cfg.crosshair_fov && cfg.fov_radius > 1.0f) {
        const ImVec2 center(sw * 0.5f, sh * 0.5f);
        const ImU32 fovCol = IM_COL32(225, 255, 255, 120);
        dl->AddCircle(center, cfg.fov_radius, fovCol, 36, 1.5f);
        if (cfg.crosshair_type == 1) {
            const float s = cfg.fov_radius * 0.7071f;
            dl->AddLine(ImVec2(center.x - s, center.y), ImVec2(center.x + s, center.y), fovCol, 1.5f);
            dl->AddLine(ImVec2(center.x, center.y - s), ImVec2(center.x, center.y + s), fovCol, 1.5f);
        } else if (cfg.crosshair_type == 2) {
            const float s = cfg.fov_radius * 0.7071f;
            dl->AddLine(ImVec2(center.x - s, center.y - s), ImVec2(center.x + s, center.y + s), fovCol, 1.5f);
            dl->AddLine(ImVec2(center.x + s, center.y - s), ImVec2(center.x - s, center.y + s), fovCol, 1.5f);
        }
    }

    const ImU32 colPlayer = Float4ToU32(cfg.player_col, IM_COL32(51, 143, 255, 255));
    const ImU32 colBot    = Float4ToU32(cfg.bot_col,    IM_COL32(46, 240, 107, 255));
    const float boxThick  = 1.6f;

    if (cfg.esp_enabled && ws.has_vp) {
        for (const auto& e : ws.enemies) {
            if (!e.alive || !e.has_pos) continue;
            if (cfg.hide_bots && e.is_bot) continue;

            float hx = 0, hy = 0, hw = 0;
            float rx = 0, ry = 0, rw = 0;
            const bool h_ok = ProjectColMajor(ws.vp, e.head, sw, sh, hx, hy, hw);
            const bool r_ok = ProjectColMajor(ws.vp, e.root, sw, sh, rx, ry, rw);
            const ImU32 color = e.is_bot ? colBot : colPlayer;

            // Original 220px Alert Triangle Ring (DrawESP.h)
            if (cfg.esp_alert) {
                float dx = hx - sw * 0.5f;
                float dy = hy - sh * 0.5f;
                if (!h_ok) { dx = -dx; dy = -dy; }
                const float ang = std::atan2(dy, dx);
                const float nX = sw * 0.5f + 220.0f * std::cos(ang);
                const float nY = sh * 0.5f + 220.0f * std::sin(ang);
                const float ca = std::cos(ang), sa = std::sin(ang);
                auto rot_pt = [&](float lx, float ly) {
                    return ImVec2(nX + lx * ca - ly * sa, nY + lx * sa + ly * ca);
                };
                dl->AddTriangleFilled(rot_pt(-13.0f, -8.0f), rot_pt(6.0f, 0.0f), rot_pt(-13.0f, 8.0f), color);
            }

            if (!h_ok || !r_ok) continue;
            if (hx < -sw * 0.5f || hx > sw * 1.5f || hy < -sh * 0.5f || hy > sh * 1.5f) continue;

            // 1. Original Snapline (Top y=80 / Center / Bottom)
            if (cfg.esp_line) {
                ImVec2 start(sw * 0.5f, cfg.esp_line_target == 0 ? 80.0f
                                      : (cfg.esp_line_target == 1 ? sh * 0.5f : sh));
                dl->AddLine(start, ImVec2(hx, hy), color, cfg.line_thick);
            }

            // 2. Original 16-Bone Skeleton + Head Circle
            if (cfg.esp_skeleton && e.bone_count > 0) {
                dl->AddCircle(ImVec2(hx, hy), 5.0f, color, 12, cfg.skel_thick);
                for (int b = 0; b < e.bone_count; ++b) {
                    float ax = 0, ay = 0, aw = 0, bx = 0, by = 0, bw = 0;
                    if (ProjectColMajor(ws.vp, e.bones[b].from, sw, sh, ax, ay, aw) &&
                        ProjectColMajor(ws.vp, e.bones[b].to,   sw, sh, bx, by, bw)) {
                        dl->AddLine(ImVec2(ax, ay), ImVec2(bx, by), color, cfg.skel_thick);
                    }
                }
            }

            // 3. Original Box (Classic Corner Box with black outline OR Ghibli Kitsune Box)
            float bH = std::fabs(ry - hy);
            if (bH < 10.0f) bH = 10.0f;
            float bW = std::max(6.0f, bH * 0.65f);
            const float x = rx - bW * 0.5f;
            const float y = hy;
            float nameplateLift = 0.0f;

            if (cfg.esp_box) {
                if (cfg.esp_style == 1) {
                    nameplateLift = DrawGhibliKitsuneBox(dl, x, y, bW, bH, color, boxThick);
                } else {
                    const float lW = bW * 0.25f;
                    const float lH = bH * 0.20f;
                    const ImVec2 segs[8][2] = {
                        { ImVec2(x, y), ImVec2(x + lW, y) },
                        { ImVec2(x, y), ImVec2(x, y + lH) },
                        { ImVec2(x + bW, y), ImVec2(x + bW - lW, y) },
                        { ImVec2(x + bW, y), ImVec2(x + bW, y + lH) },
                        { ImVec2(x, y + bH), ImVec2(x + lW, y + bH) },
                        { ImVec2(x, y + bH), ImVec2(x, y + bH - lH) },
                        { ImVec2(x + bW, y + bH), ImVec2(x + bW - lW, y + bH) },
                        { ImVec2(x + bW, y + bH), ImVec2(x + bW, y + bH - lH) }
                    };
                    for (int s = 0; s < 8; ++s) {
                        dl->AddLine(segs[s][0], segs[s][1], IM_COL32(0, 0, 0, 255), boxThick + 1.5f);
                        dl->AddLine(segs[s][0], segs[s][1], color, boxThick);
                    }
                }
            }

            // 4. Original Nameplate (Classic dark pill with Bot/Player icon + HP bar OR Ghibli No-Face)
            if (cfg.esp_name || cfg.esp_distance || cfg.esp_health) {
                char dTxt[24];
                std::snprintf(dTxt, sizeof(dTxt), "%dm", static_cast<int>(e.dist));
                const char* nTxt = e.nick.empty() ? (e.is_bot ? "Bot" : "Player") : e.nick.c_str();
                const int curHp = std::clamp(static_cast<int>((e.hp * 100.0f) / std::max(1.0f, e.max_hp)), 0, 100);
                const float headAnchorY = y - nameplateLift;

                if (cfg.esp_style == 1 && cfg.esp_name) {
                    DrawGhibliNameplate(dl, hx, headAnchorY, nTxt, dTxt, cfg.esp_distance, cfg.esp_health, curHp, color);
                } else {
                    const float padX = 6.0f, gapX = 6.0f;
                    const bool hasText = cfg.esp_name || cfg.esp_distance;
                    const float iconW = hasText ? 18.0f : 0.0f;
                    const ImVec2 nameSz = cfg.esp_name ? ImGui::CalcTextSize(nTxt) : ImVec2(0, 0);
                    const ImVec2 distSz = cfg.esp_distance ? ImGui::CalcTextSize(dTxt) : ImVec2(0, 0);
                    const float textRowW = iconW + nameSz.x + distSz.x + ((cfg.esp_name && cfg.esp_distance) ? gapX : 0.0f);
                    const float textRowH = std::max(nameSz.y, distSz.y);
                    const float boxW = hasText ? std::max(64.0f, textRowW + padX * 2.0f) : 58.0f;
                    const float hpExtra = cfg.esp_health ? 8.0f : 0.0f;
                    const float boxH = hasText ? (textRowH + 8.0f + hpExtra) : 12.0f;
                    const float boxX = hx - boxW * 0.5f;
                    const float boxY = headAnchorY - boxH - 6.0f;

                    dl->AddRectFilled(ImVec2(boxX, boxY), ImVec2(boxX + boxW, boxY + boxH), IM_COL32(14, 14, 18, 215), 5.0f);
                    dl->AddRect(ImVec2(boxX, boxY), ImVec2(boxX + boxW, boxY + boxH), color, 5.0f, 0, 1.25f);

                    float curX = boxX + padX;
                    if (hasText) {
                        const float iX = curX + 7.0f;
                        const float iY = boxY + 4.0f + textRowH * 0.5f;
                        if (e.is_bot) {
                            dl->AddRectFilled(ImVec2(iX - 5, iY - 4), ImVec2(iX + 5, iY + 4), color, 1.5f);
                            dl->AddCircleFilled(ImVec2(iX - 2, iY - 1), 1.2f, IM_COL32(15, 15, 15, 255));
                            dl->AddCircleFilled(ImVec2(iX + 2, iY - 1), 1.2f, IM_COL32(15, 15, 15, 255));
                        } else {
                            dl->AddCircleFilled(ImVec2(iX, iY - 3), 3.5f, color);
                            dl->AddRectFilled(ImVec2(iX - 5, iY + 2), ImVec2(iX + 5, iY + 6), color, 3.0f);
                        }
                        curX += iconW;
                    }
                    if (cfg.esp_name) {
                        dl->AddText(ImVec2(curX, boxY + 4.0f), color, nTxt);
                        curX += nameSz.x + gapX;
                    }
                    if (cfg.esp_distance) {
                        dl->AddText(ImVec2(curX, boxY + 4.0f), IM_COL32(230, 230, 235, 255), dTxt);
                    }
                    if (cfg.esp_health) {
                        const float barY = boxY + boxH - 6.5f;
                        const float barW = boxW - padX * 2.0f;
                        const float hpW = barW * static_cast<float>(curHp) / 100.0f;
                        const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                                    std::min(510 * curHp / 100, 255), 0, 255);
                        dl->AddRectFilled(ImVec2(boxX + padX, barY), ImVec2(boxX + padX + barW, barY + 4.0f), IM_COL32(40, 40, 40, 255), 2.0f);
                        dl->AddRectFilled(ImVec2(boxX + padX, barY), ImVec2(boxX + padX + hpW, barY + 4.0f), hCol, 2.0f);
                    }
                }
            }
        }
    }

    // 5. Original Dual Player | Bot Counter Tabs (DrawESP.h)
    if (cfg.esp_enabled && cfg.esp_count && ws.match_game != 0) {
        const float lY = 42.0f, pH = 38.0f, spacing = 12.0f, tabW = 92.0f;
        const float totalW = (tabW * 2.0f) + spacing;
        const float startX = (sw - totalW) * 0.5f;
        char pT[16], bT[16];
        std::snprintf(pT, sizeof(pT), "%d", ws.total_real);
        std::snprintf(bT, sizeof(bT), "%d", cfg.hide_bots ? 0 : ws.total_bots);

        auto draw_tab = [&](float tx, ImU32 iconBg, bool isBot, const char* txt) {
            dl->AddRectFilled(ImVec2(tx, lY), ImVec2(tx + tabW, lY + pH), IM_COL32(20, 20, 24, 235), 6.0f);
            dl->AddRect(ImVec2(tx, lY), ImVec2(tx + tabW, lY + pH), IM_COL32(95, 95, 110, 190), 6.0f, 0, 1.2f);
            dl->AddRectFilled(ImVec2(tx + 3, lY + 3), ImVec2(tx + 32, lY + pH - 3), iconBg, 4.0f);
            const float iX = tx + 17.5f, iY = lY + pH * 0.5f;
            if (isBot) {
                dl->AddLine(ImVec2(iX - 4, iY - 6), ImVec2(iX - 2, iY - 4), IM_COL32(255, 255, 255, 255), 1.2f);
                dl->AddLine(ImVec2(iX + 4, iY - 6), ImVec2(iX + 2, iY - 4), IM_COL32(255, 255, 255, 255), 1.2f);
                dl->AddRectFilled(ImVec2(iX - 5, iY - 4), ImVec2(iX + 5, iY + 4), IM_COL32(255, 255, 255, 255), 1.5f);
                dl->AddCircleFilled(ImVec2(iX - 2.5f, iY - 1), 1.3f, IM_COL32(40, 150, 130, 255));
                dl->AddCircleFilled(ImVec2(iX + 2.5f, iY - 1), 1.3f, IM_COL32(40, 150, 130, 255));
            } else {
                dl->AddCircleFilled(ImVec2(iX, iY - 2), 4.0f, IM_COL32(255, 255, 255, 255));
                dl->AddRectFilled(ImVec2(iX - 5, iY + 3), ImVec2(iX + 5, iY + 7), IM_COL32(255, 255, 255, 255), 3.0f);
            }
            const ImVec2 ts = ImGui::CalcTextSize(txt);
            dl->AddText(ImVec2(tx + 34.0f + (tabW - 36.0f - ts.x) * 0.5f, lY + (pH - ts.y) * 0.5f),
                        IM_COL32(255, 255, 255, 255), txt);
        };
        draw_tab(startX, IM_COL32(180, 40, 40, 255), false, pT);
        draw_tab(startX + tabW + spacing, IM_COL32(40, 150, 130, 255), true, bT);
    }

    // 6. Live Server UDP HUD (bottom-left)
    if (cfg.server_hud && !ws.udp_endpoints.empty()) {
        float sy_pos = sh - 34.0f - static_cast<float>(ws.udp_endpoints.size()) * 24.0f;
        dl->AddText(ImVec2(24.0f, sy_pos - 24.0f), IM_COL32(190, 130, 255, 235), "SERVER UDP:");
        for (const auto& ep : ws.udp_endpoints) {
            dl->AddText(ImVec2(24.0f, sy_pos), IM_COL32(235, 235, 255, 225), ep.c_str());
            sy_pos += 24.0f;
        }
    }
}

// =========================================================================
// Exact Port of Original Draggable Circular 2D Mini-Radar (Main.cpp)
// =========================================================================
static void RenderOriginalRadar2D(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh) {
    if (!cfg.radar_enabled) return;
    if (!ws.has_local_pos && !cfg.menu_open) return;

    const float radDiameter = std::clamp(cfg.radar_size, 130.0f, 300.0f);
    const float radRange = std::clamp(cfg.radar_range, 40.0f, 350.0f);
    const float footerH = 26.0f;
    const float winW = radDiameter + 14.0f;
    const float winH = radDiameter + footerH + 12.0f;

    ImGui::SetNextWindowPos(ImVec2(sw - winW - 28.0f, std::max(36.0f, sh * 0.04f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));

    ImGui::Begin("##byte_radar2d", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoCollapse |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);

    ImDrawList* rdl = ImGui::GetWindowDrawList();
    const ImVec2 wPos = ImGui::GetWindowPos();
    const ImVec2 wEnd(wPos.x + winW, wPos.y + winH);
    const float r = radDiameter * 0.5f;
    const ImVec2 c(wPos.x + winW * 0.5f, wPos.y + 6.0f + r);

    const ImU32 bgDisc  = IM_COL32(10, 13, 20, 224);
    const ImU32 rimCol  = IM_COL32(160, 96, 255, 225);
    const ImU32 gridCol = IM_COL32(150, 170, 205, 68);

    rdl->AddCircleFilled(c, r, bgDisc, 48);
    rdl->AddCircle(c, r * 0.33f, gridCol, 32, 1.0f);
    rdl->AddCircle(c, r * 0.66f, gridCol, 36, 1.0f);
    rdl->AddLine(ImVec2(c.x - r + 4.0f, c.y), ImVec2(c.x + r - 4.0f, c.y), gridCol, 1.0f);
    rdl->AddLine(ImVec2(c.x, c.y - r + 4.0f), ImVec2(c.x, c.y + r - 4.0f), gridCol, 1.0f);

    const float fx = ws.cam_fwd_x;
    const float fz = ws.cam_fwd_z;
    const float scale = (r - 8.0f) / radRange;

    // 90-degree translucent purple FOV cone (Main.cpp)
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
        rdl->AddConvexPolyFilled(conePts, 10, IM_COL32(150, 88, 255, 42));
        rdl->AddLine(c, conePts[1], IM_COL32(165, 105, 255, 130), 1.0f);
        rdl->AddLine(c, conePts[9], IM_COL32(165, 105, 255, 130), 1.0f);
    }

    // Rotating N / E / S / W compass markers
    {
        const char* dirs[4] = { "N", "E", "S", "W" };
        const float dVec[4][2] = { {0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {-1.0f, 0.0f} };
        const float cRad = r - 12.0f;
        for (int k = 0; k < 4; ++k) {
            const float vx = dVec[k][0], vz = dVec[k][1];
            const float px = cfg.radar_rotate ? (c.x + (vx * fz - vz * fx) * cRad) : (c.x + vx * cRad);
            const float py = cfg.radar_rotate ? (c.y - (vx * fx + vz * fz) * cRad) : (c.y - vz * cRad);
            const ImVec2 tsz = ImGui::CalcTextSize(dirs[k]);
            const ImU32 dCol = (k == 0) ? IM_COL32(255, 96, 104, 245) : IM_COL32(186, 198, 222, 185);
            rdl->AddText(ImVec2(px - tsz.x * 0.5f, py - tsz.y * 0.5f), dCol, dirs[k]);
        }
    }

    // Enemy & Bot Blips (exact ProjectXZ formula from Main.cpp!)
    int shownReal = 0, shownBot = 0;
    if (ws.has_local_pos) {
        const float maxPlotR = r - 7.0f;
        const ImU32 colBot  = Float4ToU32(cfg.bot_col, IM_COL32(46, 240, 107, 245));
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
                rdl->AddCircleFilled(ImVec2(bx, by), dotR + 1.2f, colInk);
                rdl->AddCircleFilled(ImVec2(bx, by), dotR, colBot);
            } else {
                ++shownReal;
                const float dotR = clamped ? 4.2f : 5.2f;
                rdl->AddCircleFilled(ImVec2(bx, by), dotR + 1.3f, colInk);
                rdl->AddCircleFilled(ImVec2(bx, by), dotR, colReal);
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

    // Outer glowing ring + center local player arrow
    rdl->AddCircle(c, r, rimCol, 48, 1.8f);
    {
        const float a = cfg.radar_rotate ? (-kPi * 0.5f) : std::atan2(-fz, fx);
        const float ca = std::cos(a), sa = std::sin(a);
        const ImVec2 tip(c.x + ca * 7.0f, c.y + sa * 7.0f);
        const ImVec2 lft(c.x - ca * 4.5f - sa * 4.5f, c.y - sa * 4.5f + ca * 4.5f);
        const ImVec2 rgt(c.x - ca * 4.5f + sa * 4.5f, c.y - sa * 4.5f - ca * 4.5f);
        rdl->AddTriangleFilled(tip, lft, rgt, IM_COL32(255, 255, 255, 255));
        rdl->AddCircleFilled(c, 2.4f, rimCol);
    }

    // Compact bottom telemetry pill
    char foot[48];
    if (!ws.has_local_pos) {
        std::snprintf(foot, sizeof(foot), "%.0fm | WAIT MATCH", radRange);
    } else {
        std::snprintf(foot, sizeof(foot), "%.0fm | P:%d B:%d", radRange, shownReal, shownBot);
    }
    const ImVec2 fSz = ImGui::CalcTextSize(foot);
    const float fpW = std::min(winW - 4.0f, fSz.x + 18.0f);
    const float fpH = 22.0f;
    const ImVec2 fpMin(c.x - fpW * 0.5f, wEnd.y - fpH - 1.0f);
    const ImVec2 fpMax(c.x + fpW * 0.5f, wEnd.y - 1.0f);
    rdl->AddRectFilled(fpMin, fpMax, IM_COL32(12, 15, 22, 232), fpH * 0.5f);
    rdl->AddRect(fpMin, fpMax, SetAlphaU32(rimCol, 185), fpH * 0.5f, 0, 1.0f);
    rdl->AddText(ImVec2(c.x - fSz.x * 0.5f, fpMin.y + (fpH - fSz.y) * 0.5f), IM_COL32(245, 240, 255, 255), foot);

    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
}

// =========================================================================
// Luveun Violet-Glass Menu UI
// =========================================================================
static void RenderLuveunUi(const WorldSnapshot& ws, float sw, float sh) {
    OverlayConfig cfg;
    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        cfg = g_eng.cfg;
    }

    // Draggable circular 2D Mini-Radar
    RenderOriginalRadar2D(ws, cfg, sw, sh);

    // Floating draggable violet BYTE toggle pill
    ImGui::SetNextWindowPos(ImVec2(32.0f, 96.0f), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 20.0f);
    ImGui::Begin("##byte_pill", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);
    if (ImGui::Button(cfg.menu_open ? "  BYTE [ON]  " : "  BYTE  ", ImVec2(0, 44.0f))) {
        cfg.menu_open = !cfg.menu_open;
    }
    ImGui::End();
    ImGui::PopStyleVar(2);

    if (cfg.menu_open) {
        ImGui::SetNextWindowPos(ImVec2(170.0f, 80.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(600.0f, 470.0f), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("BYTE STAGE 2.3 — ORIGINAL ESP & RADAR", &cfg.menu_open,
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
            if (ImGui::BeginTabBar("byte_tabs")) {
                if (ImGui::BeginTabItem("ESP")) {
                    ImGui::Checkbox("Enable Player ESP", &cfg.esp_enabled);
                    const char* styles[] = { "Classic (Original)", "Ghibli (Kitsune + No-Face)" };
                    ImGui::Combo("ESP Style", &cfg.esp_style, styles, 2);
                    ImGui::Checkbox("Box", &cfg.esp_box);
                    ImGui::SameLine();
                    ImGui::Checkbox("16-Bone Skeleton", &cfg.esp_skeleton);
                    ImGui::Checkbox("Lines", &cfg.esp_line);
                    ImGui::SameLine();
                    const char* lpos[] = { "Top", "Center", "Bottom" };
                    ImGui::Combo("Line Anchor", &cfg.esp_line_target, lpos, 3);
                    ImGui::Checkbox("Name", &cfg.esp_name);
                    ImGui::SameLine();
                    ImGui::Checkbox("Distance", &cfg.esp_distance);
                    ImGui::SameLine();
                    ImGui::Checkbox("Health", &cfg.esp_health);
                    ImGui::Checkbox("Dual Counter [P|B]", &cfg.esp_count);
                    ImGui::SameLine();
                    ImGui::Checkbox("Alert Arrows", &cfg.esp_alert);
                    ImGui::Checkbox("Hide Bots", &cfg.hide_bots);
                    ImGui::SameLine();
                    ImGui::Checkbox("FOV Crosshair", &cfg.crosshair_fov);
                    if (cfg.crosshair_fov) {
                        const char* ctypes[] = { "Circle", "Plus (+)", "Ekis (X)" };
                        ImGui::Combo("Crosshair Type", &cfg.crosshair_type, ctypes, 3);
                        ImGui::SliderFloat("FOV Radius", &cfg.fov_radius, 40.0f, 420.0f, "%.0f px");
                    }
                    ImGui::SliderFloat("Skeleton Thick", &cfg.skel_thick, 1.0f, 4.0f, "%.1f");
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Radar")) {
                    ImGui::Checkbox("Enable Circular 2D Radar", &cfg.radar_enabled);
                    ImGui::Checkbox("Rotate Radar With Camera", &cfg.radar_rotate);
                    ImGui::SliderFloat("Radar Range", &cfg.radar_range, 40.0f, 350.0f, "%.0f m");
                    ImGui::SliderFloat("Radar Size", &cfg.radar_size, 130.0f, 300.0f, "%.0f px");
                    ImGui::Text("Local Root (0x630): %s", ws.has_local_pos ? "LOCKED" : "WAIT MATCH");
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Hitbox")) {
                    ImGui::TextWrapped("External BYTE_IOC_WRITE scaler matching original ApplyHitboxSize + Vertical Height Boost. Auto-restores vanilla on OFF/Exit.");
                    ImGui::Separator();
                    ImGui::Checkbox("Enable Resizable Hitbox", &cfg.hitbox_enabled);
                    ImGui::SliderFloat("Head Scale", &cfg.hitbox_head, 1.0f, 15.0f, "%.2fx");
                    ImGui::SliderFloat("Body Scale", &cfg.hitbox_body, 1.0f, 15.0f, "%.2fx");
                    ImGui::SliderFloat("Vertical Boost (Y)", &cfg.hitbox_vert, 1.0f, 15.0f, "%.2fx");
                    ImGui::Checkbox("Also Boost Local Z Axis", &cfg.hitbox_vert_z);
                    if (ImGui::Button("Restore Vanilla Hitboxes Now", ImVec2(-1.0f, 42.0f))) {
                        cfg.hitbox_enabled = false;
                        g_eng.force_restore_hitboxes.store(true);
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("System")) {
                    ImGui::Checkbox("Hide From Screenshots (Streamproof)", &cfg.streamproof);
                    ImGui::Checkbox("Live Server UDP HUD", &cfg.server_hud);
                    ImGui::Checkbox("Show Touch Cursor Dot", &cfg.show_touch_dot);
                    const char* rots[] = { "Auto (DisplayInfo)", "0 deg", "90 deg", "180 deg", "270 deg" };
                    int ridx = cfg.touch_rot_override + 1;
                    if (ImGui::Combo("Touch Rotation", &ridx, rots, 5)) {
                        cfg.touch_rot_override = ridx - 1;
                    }
                    ImGui::Separator();
                    ImGui::Text("CODM PID: %d | MatchGame: 0x%llx",
                                ws.codm_pid, static_cast<unsigned long long>(ws.match_game));
                    ImGui::Text("Real: %d | Bots: %d | VP: %s | LocalPos: %s",
                                ws.total_real, ws.total_bots,
                                ws.has_vp ? "OK" : "WAIT",
                                ws.has_local_pos ? "OK" : "WAIT");
                    {
                        std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
                        ImGui::Text("Touch Dev: %s", g_eng.touch_dev_name.c_str());
                    }
                    ImGui::Separator();
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.14f, 0.22f, 0.95f));
                    if (ImGui::Button("Exit Overlay Cleanly", ImVec2(-1.0f, 44.0f))) {
                        g_eng.exit_requested.store(true);
                        g_eng.running.store(false);
                    }
                    ImGui::PopStyleColor();
                    ImGui::EndTabItem();
                }

                ImGui::EndTabBar();
            }
        }
        ImGui::End();
    }

    if (cfg.show_touch_dot) {
        std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
        if (g_eng.touch_active) {
            ImGui::GetForegroundDrawList()->AddCircleFilled(
                ImVec2(g_eng.last_touch_x, g_eng.last_touch_y), 14.0f,
                IM_COL32(220, 120, 255, 220));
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
    io.FontGlobalScale = 1.85f;
    ApplyLuveunStyle();
    ImGui_ImplOpenGL3_Init("#version 300 es");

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

        const int w = g_eng.screen_w.load(std::memory_order_relaxed);
        const int h = g_eng.screen_h.load(std::memory_order_relaxed);
        io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));

        {
            std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
            if (g_eng.latest_touch.valid) {
                io.AddMousePosEvent(g_eng.latest_touch.x, g_eng.latest_touch.y);
                io.AddMouseButtonEvent(0, g_eng.latest_touch.down);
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
        RenderLuveunUi(ws, static_cast<float>(w), static_cast<float>(h));

        ImGui::Render();
        glViewport(0, 0, w, h);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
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
}

JNIEXPORT jboolean JNICALL Java_ByteOverlayHost_nativeIsRunning(JNIEnv*, jclass) {
    return g_eng.running.load() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_ByteOverlayHost_nativeIsStreamproof(JNIEnv*, jclass) {
    return g_eng.streamproof_flag.load(std::memory_order_relaxed) ? JNI_TRUE : JNI_FALSE;
}

} // extern "C"

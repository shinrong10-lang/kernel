// BYTE Engineering — CODM External Transform + Camera VP Matrix + W2S Calibrator (v3.5)
// Usage:
//   su -c "/data/local/tmp/byte_client com.garena.game.codm libunity.so --dev=/dev/diag_ipc0 --probe"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <errno.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "byte_mem_client.hpp"

// Verified CODM RVAs & field offsets from live v3.3 + v3.4 ARM64 dumps on Redmi Turbo 3
namespace codm {
    // Verified 1-ioctl MatchGame chain:
    //   *(libunity + 0xe9d4480) -> +0x0 -> +0x78 -> +0x8
    constexpr uint64_t kRvaMatchGameTypeInfoSlot = 0xE9D4480ULL;
    constexpr uint64_t kIl2CppStaticFieldsOff    = 0x78ULL;
    constexpr uint64_t kMatchGameStaticOff       = 0x8ULL;

    // Verified 1-ioctl LocalPawn chain:
    //   *(libunity + 0xe9d6370) -> +0x0 -> +0x78 -> +0x0 -> +0x70
    constexpr uint64_t kRvaLocalPawnTypeInfoSlot = 0xE9D6370ULL;
    constexpr uint64_t kLocalPawnCtrlFieldOff    = 0x70ULL;

    // Verified native Unity Camera* global cache from Camera::get_main -> 0x347cec8 dump:
    constexpr uint64_t kRvaNativeMainCameraSlot  = 0xF7FAF70ULL;

    // BaseGame pawn lists
    constexpr uint64_t kBaseGameAllPawns         = 0x160ULL;
    constexpr uint64_t kBaseGameEnemyPawns       = 0x178ULL;

    // Pawn fields
    constexpr uint64_t kPawnAttackableInfo       = 0x78ULL;
    constexpr uint64_t kPawnHeadBone             = 0x310ULL;
    constexpr uint64_t kPawnIsAlive              = 0x550ULL;
    constexpr uint64_t kPawnIsBot                = 0x5C1ULL;
    constexpr uint64_t kPawnPlayerInfo           = 0x5C8ULL;

    constexpr uint64_t kAttackHealth             = 0x34ULL;
    constexpr uint64_t kAttackMaxHealth          = 0x38ULL;
    constexpr uint64_t kInfoTeamId               = 0x120ULL;
    constexpr uint64_t kInfoNickName             = 0x170ULL;
}

struct TransformLayout {
    uint32_t access_off   = 0;
    uint32_t matrices_off = 0;
    uint32_t indices_off  = 0;
    uint32_t stride       = 48; // 48 = 3xVec4 (Unity standard), 40 = compact
    bool     valid        = false;
};

struct PawnSample {
    uint64_t       pawn     = 0;
    uint64_t       head_tr  = 0;
    std::string    nick;
    float          hp       = 0.0f;
    float          max_hp   = 0.0f;
    int32_t        team_id  = -1;
    bool           alive    = false;
    bool           is_bot   = false;
    byte_mem::Vec3 head_pos{};
    bool           has_pos  = false;
};

static bool IsLikelyUserPtr(uint64_t p) {
    return byte_mem::Client::IsLikelyUserPtr(p);
}

static bool IsPlausibleWorldCoord(const byte_mem::Vec3& v) {
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    const float mag2 = v.x * v.x + v.y * v.y + v.z * v.z;
    return mag2 > 0.01f && std::fabs(v.x) < 10000.0f &&
           std::fabs(v.y) < 10000.0f && std::fabs(v.z) < 10000.0f;
}

static bool ReadTransformWithLayout(const byte_mem::Client& cli, uint64_t managed_tr,
                                    const TransformLayout& lay, byte_mem::Vec3& out_pos) {
    managed_tr = byte_mem::Client::UntagUserPtr(managed_tr);
    if (!IsLikelyUserPtr(managed_tr)) return false;

    uint64_t native_tr = 0;
    if (!cli.Read<uint64_t>(managed_tr + 0x10, native_tr)) return false;
    native_tr = byte_mem::Client::UntagUserPtr(native_tr);
    if (!IsLikelyUserPtr(native_tr)) return false;

    uint64_t tr_data = 0;
    int32_t  index   = -1;
    if (!cli.Read<uint64_t>(native_tr + lay.access_off, tr_data)) return false;
    if (!cli.Read<int32_t>(native_tr + lay.access_off + 8, index)) return false;
    tr_data = byte_mem::Client::UntagUserPtr(tr_data);
    if (!IsLikelyUserPtr(tr_data) || index < 0 || index > 65535) return false;

    uint64_t p_matrices = 0;
    uint64_t p_indices  = 0;
    if (!cli.Read<uint64_t>(tr_data + lay.matrices_off, p_matrices)) return false;
    if (!cli.Read<uint64_t>(tr_data + lay.indices_off,  p_indices))  return false;
    p_matrices = byte_mem::Client::UntagUserPtr(p_matrices);
    p_indices  = byte_mem::Client::UntagUserPtr(p_indices);
    if (!IsLikelyUserPtr(p_matrices) || !IsLikelyUserPtr(p_indices)) return false;

    byte_mem::UnityMatrix34 cur_mat{};
    if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(index) * lay.stride,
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
        if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(parent_idx) * lay.stride,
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

static void DumpNativeTransformDebug(const byte_mem::Client& cli, const char* label,
                                     uint64_t managed_tr) {
    managed_tr = byte_mem::Client::UntagUserPtr(managed_tr);
    std::printf("\n[TR-DEBUG] %s managed_tr=0x%016llx\n",
                label, static_cast<unsigned long long>(managed_tr));
    if (!IsLikelyUserPtr(managed_tr)) return;

    uint64_t native_tr = 0;
    cli.Read<uint64_t>(managed_tr + 0x10, native_tr);
    native_tr = byte_mem::Client::UntagUserPtr(native_tr);
    std::printf("  m_CachedPtr (+0x10) -> native_tr=0x%016llx\n",
                static_cast<unsigned long long>(native_tr));
    if (!IsLikelyUserPtr(native_tr)) return;

    uint64_t qwords[20]{};
    if (!cli.ReadRaw(native_tr, qwords, sizeof(qwords))) return;
    for (int i = 0; i < 20; ++i) {
        const uint64_t q = qwords[i];
        const int32_t lo = static_cast<int32_t>(q & 0xFFFFFFFFULL);
        const int32_t hi = static_cast<int32_t>((q >> 32) & 0xFFFFFFFFULL);
        std::printf("  native_tr+0x%02x : 0x%016llx  (i32=%d, %d)%s\n",
                    i * 8, static_cast<unsigned long long>(q), lo, hi,
                    IsLikelyUserPtr(q) ? "  <PTR>" : "");
    }
}

static TransformLayout CalibrateTransformLayout(const byte_mem::Client& cli,
                                                const std::vector<PawnSample>& samples) {
    TransformLayout best{};
    int best_score = 0;

    static constexpr uint32_t kAccessOffs[] = { 0x38, 0x40, 0x30, 0x48, 0x50, 0x28, 0x58, 0x60 };
    static constexpr uint32_t kMatOffs[]    = { 0x18, 0x20, 0x10, 0x08, 0x28, 0x30, 0x00, 0x38 };

    for (uint32_t aoff : kAccessOffs) {
        for (uint32_t moff : kMatOffs) {
            TransformLayout cand{};
            cand.access_off   = aoff;
            cand.matrices_off = moff;
            cand.indices_off  = moff + 8;
            cand.stride       = 48;

            std::vector<byte_mem::Vec3> pts;
            for (const auto& s : samples) {
                byte_mem::Vec3 p{};
                if (ReadTransformWithLayout(cli, s.head_tr, cand, p)) {
                    pts.push_back(p);
                }
            }
            if (pts.empty()) continue;

            // Count distinct non-zero coordinates (distinct bots must not all collapse to 1 point)
            int distinct = 0;
            for (size_t i = 0; i < pts.size(); ++i) {
                bool dup = false;
                for (size_t j = 0; j < i; ++j) {
                    const float dx = pts[i].x - pts[j].x;
                    const float dy = pts[i].y - pts[j].y;
                    const float dz = pts[i].z - pts[j].z;
                    if (dx * dx + dy * dy + dz * dz < 0.01f) { dup = true; break; }
                }
                if (!dup) ++distinct;
            }

            const int score = static_cast<int>(pts.size()) * 10 + distinct * 25;
            if (score > best_score) {
                best_score = score;
                best = cand;
                best.valid = true;
            }
        }
    }
    return best;
}

static bool ProjectColMajor(const float m[16], const byte_mem::Vec3& w,
                            float screen_w, float screen_h,
                            float& out_sx, float& out_sy, float& out_w) {
    const float cx = m[0] * w.x + m[4] * w.y + m[8]  * w.z + m[12];
    const float cy = m[1] * w.x + m[5] * w.y + m[9]  * w.z + m[13];
    const float cw = m[3] * w.x + m[7] * w.y + m[11] * w.z + m[15];
    out_w = cw;
    if (!std::isfinite(cw) || cw < 0.1f) return false;
    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    if (!std::isfinite(ndc_x) || !std::isfinite(ndc_y)) return false;
    out_sx = (screen_w * 0.5f) * (1.0f + ndc_x);
    out_sy = (screen_h * 0.5f) * (1.0f - ndc_y);
    return true;
}

static bool ProjectRowMajor(const float m[16], const byte_mem::Vec3& w,
                            float screen_w, float screen_h,
                            float& out_sx, float& out_sy, float& out_w) {
    const float cx = m[0]  * w.x + m[1]  * w.y + m[2]  * w.z + m[3];
    const float cy = m[4]  * w.x + m[5]  * w.y + m[6]  * w.z + m[7];
    const float cw = m[12] * w.x + m[13] * w.y + m[14] * w.z + m[15];
    out_w = cw;
    if (!std::isfinite(cw) || cw < 0.1f) return false;
    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    if (!std::isfinite(ndc_x) || !std::isfinite(ndc_y)) return false;
    out_sx = (screen_w * 0.5f) * (1.0f + ndc_x);
    out_sy = (screen_h * 0.5f) * (1.0f - ndc_y);
    return true;
}

static bool IsLikelyVpMatrixColMajor(const float m[16]) {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m[i]) || std::fabs(m[i]) > 1e6f) return false;
    }
    // In Unity column-major VP = P * V, row 3 (m[3], m[7], m[11]) is +/- view forward (unit length)
    const float wnorm2 = m[3] * m[3] + m[7] * m[7] + m[11] * m[11];
    if (wnorm2 < 0.90f || wnorm2 > 1.10f) return false;
    // Upper rows must be non-zero (perspective-scaled right/up axes)
    const float r0n2 = m[0] * m[0] + m[4] * m[4] + m[8]  * m[8];
    const float r1n2 = m[1] * m[1] + m[5] * m[5] + m[9]  * m[9];
    if (r0n2 < 0.05f || r0n2 > 100.0f || r1n2 < 0.05f || r1n2 > 100.0f) return false;
    return true;
}

static bool IsLikelyVpMatrixRowMajor(const float m[16]) {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m[i]) || std::fabs(m[i]) > 1e6f) return false;
    }
    const float wnorm2 = m[12] * m[12] + m[13] * m[13] + m[14] * m[14];
    if (wnorm2 < 0.90f || wnorm2 > 1.10f) return false;
    const float r0n2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
    const float r1n2 = m[4] * m[4] + m[5] * m[5] + m[6] * m[6];
    if (r0n2 < 0.05f || r0n2 > 100.0f || r1n2 < 0.05f || r1n2 > 100.0f) return false;
    return true;
}

static void ScanNativeCameraMatrices(const byte_mem::Client& cli, uint64_t native_cam,
                                     const std::vector<PawnSample>& enemies,
                                     float screen_w, float screen_h) {
    std::printf("\n=== Native Camera VP Matrix Scan (nativeCam=0x%016llx, screen=%.0fx%.0f) ===\n",
                static_cast<unsigned long long>(native_cam), screen_w, screen_h);
    if (!IsLikelyUserPtr(native_cam)) {
        std::printf("[WARN] nativeCam is null or invalid.\n");
        return;
    }

    uint64_t managed_cam = 0;
    cli.Read<uint64_t>(native_cam + 0x28, managed_cam);
    std::printf("[INFO] nativeCam+0x28 (managed Camera) = 0x%016llx\n",
                static_cast<unsigned long long>(managed_cam));

    constexpr size_t kScanBytes = 0x800;
    std::vector<uint8_t> buf(kScanBytes, 0);
    if (!cli.ReadRaw(native_cam, buf.data(), static_cast<uint32_t>(buf.size()))) {
        std::printf("[WARN] Failed to read 0x%zx bytes from nativeCam.\n", kScanBytes);
        return;
    }

    int hits = 0;
    for (size_t off = 0; off + 64 <= kScanBytes; off += 4) {
        float m[16];
        std::memcpy(m, buf.data() + off, sizeof(m));

        const bool col_ok = IsLikelyVpMatrixColMajor(m);
        const bool row_ok = !col_ok && IsLikelyVpMatrixRowMajor(m);
        if (!col_ok && !row_ok) continue;

        ++hits;
        std::printf("\n[CAND #%d] nativeCam+0x%03zx (%s-major)\n",
                    hits, off, col_ok ? "COL" : "ROW");
        std::printf("  row0: %8.3f %8.3f %8.3f %8.3f\n",
                    col_ok ? m[0] : m[0], col_ok ? m[4] : m[1], col_ok ? m[8]  : m[2],  col_ok ? m[12] : m[3]);
        std::printf("  row1: %8.3f %8.3f %8.3f %8.3f\n",
                    col_ok ? m[1] : m[4], col_ok ? m[5] : m[5], col_ok ? m[9]  : m[6],  col_ok ? m[13] : m[7]);
        std::printf("  row2: %8.3f %8.3f %8.3f %8.3f\n",
                    col_ok ? m[2] : m[8], col_ok ? m[6] : m[9], col_ok ? m[10] : m[10], col_ok ? m[14] : m[11]);
        std::printf("  row3: %8.3f %8.3f %8.3f %8.3f\n",
                    col_ok ? m[3] : m[12], col_ok ? m[7] : m[13], col_ok ? m[11] : m[14], col_ok ? m[15] : m[15]);

        int printed = 0;
        for (const auto& e : enemies) {
            if (!e.has_pos) continue;
            float sx = 0, sy = 0, cw = 0;
            bool in_front = col_ok
                ? ProjectColMajor(m, e.head_pos, screen_w, screen_h, sx, sy, cw)
                : ProjectRowMajor(m, e.head_pos, screen_w, screen_h, sx, sy, cw);
            std::printf("    W2S %-18s world=(%6.1f,%6.1f,%6.1f) -> %s sx=%7.1f sy=%7.1f w=%6.2f\n",
                        e.nick.c_str(), e.head_pos.x, e.head_pos.y, e.head_pos.z,
                        in_front ? "FRONT " : "BEHIND", sx, sy, cw);
            if (++printed >= 6) break;
        }
    }

    if (hits == 0) {
        std::printf("[INFO] No VP matrix found in nativeCam+0x000..0x800; checking nested pointers...\n");
        for (size_t off = 0; off < 0x100; off += 8) {
            uint64_t p = 0;
            std::memcpy(&p, buf.data() + off, sizeof(p));
            if (IsLikelyUserPtr(p)) {
                std::printf("  nativeCam+0x%02zx -> ptr 0x%016llx\n",
                            off, static_cast<unsigned long long>(p));
            }
        }
    }
}

static bool ReadPawnSamples(const byte_mem::Client& cli, uint64_t match_game,
                            uint64_t list_off, std::vector<PawnSample>& out) {
    out.clear();
    uint64_t list_ptr = 0;
    if (!cli.Read<uint64_t>(match_game + list_off, list_ptr) || !IsLikelyUserPtr(list_ptr))
        return false;

    uint64_t items_arr = 0;
    int32_t  count     = 0;
    cli.Read<uint64_t>(list_ptr + 0x10, items_arr);
    cli.Read<int32_t>(list_ptr + 0x18, count);
    if (!IsLikelyUserPtr(items_arr) || count <= 0 || count > 128) return false;

    const int n = std::min(count, 20);
    for (int i = 0; i < n; ++i) {
        uint64_t pawn = 0;
        if (!cli.Read<uint64_t>(items_arr + 0x20 + static_cast<uint64_t>(i) * 8ULL, pawn) ||
            !IsLikelyUserPtr(pawn)) {
            continue;
        }

        PawnSample s{};
        s.pawn = pawn;

        uint8_t alive = 0, is_bot = 0;
        cli.Read<uint8_t>(pawn + codm::kPawnIsAlive, alive);
        cli.Read<uint8_t>(pawn + codm::kPawnIsBot, is_bot);
        s.alive  = (alive != 0);
        s.is_bot = (is_bot != 0);

        cli.ReadChain<float>(pawn, { codm::kPawnAttackableInfo, codm::kAttackHealth }, s.hp);
        cli.ReadChain<float>(pawn, { codm::kPawnAttackableInfo, codm::kAttackMaxHealth }, s.max_hp);
        cli.ReadChain<int32_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoTeamId }, s.team_id);

        uint64_t nick_ptr = 0;
        cli.ReadChain<uint64_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoNickName }, nick_ptr);
        s.nick = "<unknown>";
        cli.ReadIl2CppString(nick_ptr, s.nick);

        cli.Read<uint64_t>(pawn + codm::kPawnHeadBone, s.head_tr);
        out.push_back(std::move(s));
    }
    return !out.empty();
}

static void RunCalibrationProbe(byte_mem::Client& cli, uint64_t unity_base,
                                float screen_w, float screen_h) {
    std::printf("\n=== CODM v3.5 Transform + Camera VP Matrix Calibrator ===\n");

    // 1. Resolve MatchGame (1 ioctl)
    uint64_t match_game = 0;
    cli.ReadChain<uint64_t>(unity_base,
                            { codm::kRvaMatchGameTypeInfoSlot, 0x0ULL,
                              codm::kIl2CppStaticFieldsOff, codm::kMatchGameStaticOff },
                            match_game);
    std::printf("[OK] MatchGame = 0x%016llx\n", static_cast<unsigned long long>(match_game));

    // 2. Resolve LocalPawn (1 ioctl — 5-hop verified chain)
    uint64_t local_pawn = 0;
    cli.ReadChain<uint64_t>(unity_base,
                            { codm::kRvaLocalPawnTypeInfoSlot, 0x0ULL,
                              codm::kIl2CppStaticFieldsOff, 0x0ULL,
                              codm::kLocalPawnCtrlFieldOff },
                            local_pawn);
    std::printf("[OK] LocalPawn = 0x%016llx\n", static_cast<unsigned long long>(local_pawn));

    // 3. Resolve Native Main Camera (1 read)
    uint64_t native_cam = 0;
    cli.Read<uint64_t>(unity_base + codm::kRvaNativeMainCameraSlot, native_cam);
    native_cam = byte_mem::Client::UntagUserPtr(native_cam);
    std::printf("[OK] NativeCam = 0x%016llx (from libunity+0x%llx)\n",
                static_cast<unsigned long long>(native_cam),
                static_cast<unsigned long long>(codm::kRvaNativeMainCameraSlot));

    if (!IsLikelyUserPtr(match_game)) {
        std::printf("[INFO] MatchGame is null — enter Training Room or a live match and re-run.\n");
        return;
    }

    std::vector<PawnSample> enemies;
    std::vector<PawnSample> all_pawns;
    ReadPawnSamples(cli, match_game, codm::kBaseGameEnemyPawns, enemies);
    ReadPawnSamples(cli, match_game, codm::kBaseGameAllPawns,   all_pawns);
    std::printf("[OK] Loaded %zu EnemyPawns, %zu AllPawns\n", enemies.size(), all_pawns.size());

    // 4. Calibrate native Unity Transform layout across all live pawns
    const auto& probe_set = !all_pawns.empty() ? all_pawns : enemies;
    TransformLayout lay = CalibrateTransformLayout(cli, probe_set);

    if (lay.valid) {
        std::printf("\n[LOCKED] Unity Transform Layout: native_tr+0x%x -> pMatrices=+0x%x, pIndices=+0x%x (stride=%u)\n",
                    lay.access_off, lay.matrices_off, lay.indices_off, lay.stride);
        for (auto& e : enemies) {
            e.has_pos = ReadTransformWithLayout(cli, e.head_tr, lay, e.head_pos);
        }
        for (auto& a : all_pawns) {
            a.has_pos = ReadTransformWithLayout(cli, a.head_tr, lay, a.head_pos);
        }

        byte_mem::Vec3 local_pos{};
        bool has_local = false;
        if (IsLikelyUserPtr(local_pawn)) {
            uint64_t lp_head = 0;
            if (cli.Read<uint64_t>(local_pawn + codm::kPawnHeadBone, lp_head)) {
                has_local = ReadTransformWithLayout(cli, lp_head, lay, local_pos);
            }
        }
        if (has_local) {
            std::printf("[OK] LocalPawn Head World Pos: (%.2f, %.2f, %.2f)\n",
                        local_pos.x, local_pos.y, local_pos.z);
        }

        std::printf("\n--- Live Enemy 3D Coordinates ---\n");
        for (size_t i = 0; i < enemies.size(); ++i) {
            const auto& e = enemies[i];
            float dist = -1.0f;
            if (has_local && e.has_pos) {
                const float dx = e.head_pos.x - local_pos.x;
                const float dy = e.head_pos.y - local_pos.y;
                const float dz = e.head_pos.z - local_pos.z;
                dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            std::printf("  [%02zu] %-18s | %s | HP:%5.1f/%-5.1f | ",
                        i, e.nick.c_str(), e.alive ? "ALIVE" : "DEAD ", e.hp, e.max_hp);
            if (e.has_pos) {
                std::printf("Head=(%7.2f, %7.2f, %7.2f) | Dist=%5.1fm\n",
                            e.head_pos.x, e.head_pos.y, e.head_pos.z, dist);
            } else {
                std::printf("Head=<unmapped>\n");
            }
        }
    } else {
        std::printf("\n[WARN] Transform auto-calibration found no standard layout — dumping raw native_tr qwords!\n");
        if (!enemies.empty()) {
            DumpNativeTransformDebug(cli, "Enemy[0].HeadBone", enemies[0].head_tr);
        }
        if (IsLikelyUserPtr(local_pawn)) {
            uint64_t lp_head = 0;
            cli.Read<uint64_t>(local_pawn + codm::kPawnHeadBone, lp_head);
            DumpNativeTransformDebug(cli, "LocalPawn.HeadBone", lp_head);
        }
    }

    // 5. Scan Native Camera for 4x4 View-Projection matrix & test W2S on all live enemies
    ScanNativeCameraMatrices(cli, native_cam, enemies, screen_w, screen_h);
}

int main(int argc, char** argv) {
    std::string target_pkg = "com.garena.game.codm";
    std::string target_mod = "libunity.so";
    std::string dev_path   = BYTE_DEV_PATH;
    float       screen_w   = 2712.0f; // Redmi Turbo 3 landscape width (1220x2712)
    float       screen_h   = 1220.0f; // Redmi Turbo 3 landscape height

    int pos_arg = 0;
    for (int i = 1; i < argc; ++i) {
        if (std::strncmp(argv[i], "--dev=", 6) == 0) {
            dev_path = argv[i] + 6;
        } else if (std::strncmp(argv[i], "--res=", 6) == 0) {
            float w = 0, h = 0;
            if (std::sscanf(argv[i] + 6, "%fx%f", &w, &h) == 2 && w > 100 && h > 100) {
                screen_w = w;
                screen_h = h;
            }
        } else if (std::strcmp(argv[i], "--probe") == 0 || std::strcmp(argv[i], "--dump") == 0) {
            // always runs calibration probe in v3.5
        } else {
            if (pos_arg == 0) target_pkg = argv[i];
            else if (pos_arg == 1) target_mod = argv[i];
            ++pos_arg;
        }
    }

    byte_mem::Client cli;
    if (!cli.Open(dev_path)) {
        std::fprintf(stderr, "[ERR] open(%s) failed: %s\n",
                     dev_path.c_str(), std::strerror(errno));
        return 1;
    }

    byte_info_req info{};
    if (!cli.GetInfo(info)) {
        std::fprintf(stderr, "[ERR] BYTE_IOC_INFO failed: %s\n", std::strerror(errno));
        return 1;
    }
    std::printf("[OK] %s connected! api=0x%08x kcfi=%u page_size=%u flags=0x%x\n",
                dev_path.c_str(), info.api_version, info.kcfi_enabled, info.page_size, info.flags);

    int32_t pid = byte_mem::Client::FindPidByPackage(target_pkg.c_str());
    if (pid <= 0) {
        std::printf("[INFO] Process '%s' is not running.\n", target_pkg.c_str());
        return 0;
    }
    cli.SetTargetPid(pid);

    uint64_t mod_base = 0, mod_size = 0;
    if (!cli.GetModuleBase(target_mod.c_str(), mod_base, mod_size)) {
        std::fprintf(stderr, "[WARN] Module '%s' not found in PID %d\n", target_mod.c_str(), pid);
        return 0;
    }
    std::printf("[OK] %s PID=%d base=0x%016llx size=0x%llx\n",
                target_mod.c_str(), pid,
                static_cast<unsigned long long>(mod_base),
                static_cast<unsigned long long>(mod_size));

    RunCalibrationProbe(cli, mod_base, screen_w, screen_h);
    return 0;
}

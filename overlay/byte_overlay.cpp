// BYTE Stage 2.2 — Direct SurfaceControl External Luveun Overlay Engine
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

struct OverlayConfig {
    // UI state
    bool menu_open = true;
    bool show_touch_dot = false;
    int touch_rot_override = -1; // -1=Auto, 0=0deg, 1=90deg, 2=180deg, 3=270deg

    // ESP
    bool esp_enabled = true;
    int box_style = 1;       // 0=Off, 1=Corner, 2=Full
    int line_anchor = 1;     // 0=Off, 1=Top, 2=Center, 3=Bottom
    bool head_dot = true;
    bool health_bar = true;
    bool show_names = true;
    bool show_distance = true;
    bool enemy_counter = true;
    bool offscreen_arrows = true;
    bool hide_bots = false;
    bool fov_circle = false;
    float fov_radius = 180.0f;

    // 2D Mini Radar
    bool radar_enabled = true;
    bool radar_rotate = true;
    float radar_range = 80.0f;
    float radar_size = 210.0f;

    // Resizable Hitbox (BYTE_IOC_WRITE on verified Pawn+0xA8 colliders)
    bool hitbox_enabled = false;
    float head_scale = 1.6f;
    float body_scale = 1.3f;

    // Live Server IP HUD
    bool server_hud = true;
};

struct PawnSnapshot {
    uint64_t pawn = 0;
    std::string nick;
    float hp = 0.0f;
    float max_hp = 100.0f;
    int32_t team_id = -1;
    bool alive = false;
    bool is_bot = false;
    byte_mem::Vec3 head{};
    byte_mem::Vec3 feet{};
    bool has_pos = false;
};

struct WorldSnapshot {
    int32_t codm_pid = -1;
    uint64_t unity_base = 0;
    uint64_t match_game = 0;
    uint64_t local_pawn = 0;
    uint64_t native_cam = 0;
    bool has_vp = false;
    float vp[16]{};
    bool has_local_pos = false;
    byte_mem::Vec3 local_pos{};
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
    std::atomic<int> screen_w{2712};
    std::atomic<int> screen_h{1220};
    std::atomic<int> display_rot{1};

    std::string dev_path = "/dev/diag_ipc0";

    // Native window swap synchronization
    std::mutex win_mtx;
    ANativeWindow* active_win = nullptr;
    ANativeWindow* pending_win = nullptr;
    bool has_pending_win = false;

    // Config & world snapshots
    std::mutex cfg_mtx;
    OverlayConfig cfg;

    std::mutex snap_mtx;
    WorldSnapshot snap;

    // Touch events from /dev/input/event*
    std::mutex touch_mtx;
    TouchEvent latest_touch{};
    std::string touch_dev_name = "scanning...";
    bool touch_active = false;
    float last_touch_x = 0.0f;
    float last_touch_y = 0.0f;

    // Hitbox backup for clean vanilla restore
    std::unordered_map<uint64_t, OrigCollider> orig_colliders;
    std::unordered_map<uint64_t, OrigPawnBounds> orig_bounds;
    bool hitbox_applied_any = false;
    std::atomic<bool> force_restore_hitboxes{false};

    // Threads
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

static bool IsPlausibleWorldCoord(const byte_mem::Vec3& v) {
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    const float mag2 = v.x * v.x + v.y * v.y + v.z * v.z;
    return mag2 > 0.01f && std::fabs(v.x) < 10000.0f &&
           std::fabs(v.y) < 10000.0f && std::fabs(v.z) < 10000.0f;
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
    std::getline(ifs, line); // header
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
        WriteVal(cli, pawn + codm::kPawnMeleeRadius, ob.melee_r);
        WriteVal(cli, pawn + codm::kPawnBoundsX, ob.bx);
        WriteVal(cli, pawn + codm::kPawnBoundsY, ob.by);
        WriteVal(cli, pawn + codm::kPawnBoundsZ, ob.bz);
    }
    g_eng.orig_colliders.clear();
    g_eng.orig_bounds.clear();
    g_eng.hitbox_applied_any = false;
}

static void ApplyHitboxesForPawn(byte_mem::Client& cli, uint64_t pawn,
                                 float head_scale, float body_scale) {
    if (!byte_mem::Client::IsLikelyUserPtr(pawn)) return;

    auto it_b = g_eng.orig_bounds.find(pawn);
    if (it_b == g_eng.orig_bounds.end()) {
        OrigPawnBounds ob{};
        if (cli.Read<float>(pawn + codm::kPawnMeleeRadius, ob.melee_r) &&
            cli.Read<float>(pawn + codm::kPawnBoundsX, ob.bx) &&
            cli.Read<float>(pawn + codm::kPawnBoundsY, ob.by) &&
            cli.Read<float>(pawn + codm::kPawnBoundsZ, ob.bz) &&
            std::isfinite(ob.bx) && ob.bx > 0.01f && ob.bx < 10.0f) {
            it_b = g_eng.orig_bounds.emplace(pawn, ob).first;
        }
    }
    if (it_b != g_eng.orig_bounds.end()) {
        const float max_s = std::max(head_scale, body_scale);
        WriteVal(cli, pawn + codm::kPawnMeleeRadius, it_b->second.melee_r * max_s);
        WriteVal(cli, pawn + codm::kPawnBoundsX, it_b->second.bx * body_scale);
        WriteVal(cli, pawn + codm::kPawnBoundsY, it_b->second.by * max_s);
        WriteVal(cli, pawn + codm::kPawnBoundsZ, it_b->second.bz * body_scale);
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
                std::isfinite(oc.x) && std::isfinite(oc.y) && std::isfinite(oc.z) &&
                oc.x > 0.001f && oc.x < 5.0f && oc.y > 0.001f && oc.y < 5.0f) {
                it_c = g_eng.orig_colliders.emplace(ac, oc).first;
            } else {
                continue;
            }
        }
        const bool is_head = (it_c->second.hit_group == 1 || it_c->second.hit_group == 2);
        const float s = is_head ? head_scale : body_scale;
        WriteVal(cli, ac + codm::kColliderBoxX, it_c->second.x * s);
        WriteVal(cli, ac + codm::kColliderBoxY, it_c->second.y * s);
        WriteVal(cli, ac + codm::kColliderBoxZ, it_c->second.z * s);
        g_eng.hitbox_applied_any = true;
    }
}

// =========================================================================
// Root Linux /dev/input/event* Multi-Touch Reader (Zero WindowManager)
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
// Kernel Memory Reader + Resizable Hitbox Writer Thread (~100 Hz)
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

        if (cached_pid <= 0 || cached_unity == 0 || (++pid_tick % 120) == 0) {
            int32_t pid = byte_mem::Client::FindPidByPackage("com.garena.game.codm");
            if (pid != cached_pid) {
                cached_pid = pid;
                cached_unity = 0;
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
                }
            }

            if (byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) {
                uint64_t lp_head = 0;
                if (cli.Read<uint64_t>(ws.local_pawn + codm::kPawnHeadBone, lp_head)) {
                    ws.has_local_pos = ReadLockedTransform(cli, lp_head, ws.local_pos);
                }
            }

            if (byte_mem::Client::IsLikelyUserPtr(ws.match_game)) {
                uint64_t list_ptr = 0;
                bool ok_list = cli.Read<uint64_t>(ws.match_game + codm::kBaseGameEnemyPawns, list_ptr);
                list_ptr = byte_mem::Client::UntagUserPtr(list_ptr);
                int32_t probe_cnt = 0;
                if (!ok_list || !byte_mem::Client::IsLikelyUserPtr(list_ptr) ||
                    !cli.Read<int32_t>(list_ptr + 0x18ULL, probe_cnt) || probe_cnt <= 0) {
                    // Fallback to AllPawns (covers Free-For-All / Training Room solo spawns)
                    ok_list = cli.Read<uint64_t>(ws.match_game + codm::kBaseGameAllPawns, list_ptr);
                    list_ptr = byte_mem::Client::UntagUserPtr(list_ptr);
                }
                if (ok_list) {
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
                                if (!byte_mem::Client::IsLikelyUserPtr(pawn) || pawn == ws.local_pawn)
                                    continue;

                                PawnSnapshot ps{};
                                ps.pawn = pawn;
                                uint8_t alive = 0, is_bot = 0;
                                cli.Read<uint8_t>(pawn + codm::kPawnIsAlive, alive);
                                cli.Read<uint8_t>(pawn + codm::kPawnIsBot, is_bot);
                                ps.alive = (alive != 0);
                                ps.is_bot = (is_bot != 0);
                                if (!ps.alive) continue;

                                cli.ReadChain<float>(pawn, { codm::kPawnAttackableInfo, codm::kAttackHealth }, ps.hp);
                                cli.ReadChain<float>(pawn, { codm::kPawnAttackableInfo, codm::kAttackMaxHealth }, ps.max_hp);
                                if (ps.max_hp <= 1.0f) ps.max_hp = 100.0f;
                                cli.ReadChain<int32_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoTeamId }, ps.team_id);

                                uint64_t nick_ptr = 0;
                                cli.ReadChain<uint64_t>(pawn, { codm::kPawnPlayerInfo, codm::kInfoNickName }, nick_ptr);
                                ps.nick = ps.is_bot ? "BOT" : "ENEMY";
                                cli.ReadIl2CppString(nick_ptr, ps.nick);

                                uint64_t head_tr = 0;
                                if (cli.Read<uint64_t>(pawn + codm::kPawnHeadBone, head_tr)) {
                                    ps.has_pos = ReadLockedTransform(cli, head_tr, ps.head);
                                    if (ps.has_pos) {
                                        ps.feet = { ps.head.x, ps.head.y - 1.65f, ps.head.z };
                                    }
                                }

                                if (cfg.hitbox_enabled) {
                                    ApplyHitboxesForPawn(cli, pawn, cfg.head_scale, cfg.body_scale);
                                }
                                ws.enemies.push_back(std::move(ps));
                            }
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
// Luveun Violet-Glass Style + ESP / Radar / Pill Drawing
// =========================================================================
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

static void DrawCornerBox(ImDrawList* dl, float x, float y, float w, float h, ImU32 col, float th) {
    const float cw = w * 0.28f;
    const float ch = h * 0.22f;
    dl->AddLine(ImVec2(x, y), ImVec2(x + cw, y), col, th);
    dl->AddLine(ImVec2(x, y), ImVec2(x, y + ch), col, th);
    dl->AddLine(ImVec2(x + w, y), ImVec2(x + w - cw, y), col, th);
    dl->AddLine(ImVec2(x + w, y), ImVec2(x + w, y + ch), col, th);
    dl->AddLine(ImVec2(x, y + h), ImVec2(x + cw, y + h), col, th);
    dl->AddLine(ImVec2(x, y + h), ImVec2(x, y + h - ch), col, th);
    dl->AddLine(ImVec2(x + w, y + h), ImVec2(x + w - cw, y + h), col, th);
    dl->AddLine(ImVec2(x + w, y + h), ImVec2(x + w, y + h - ch), col, th);
}

static void RenderEspAndRadar(const WorldSnapshot& ws, const OverlayConfig& cfg,
                              float sw, float sh) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    if (cfg.fov_circle) {
        dl->AddCircle(ImVec2(sw * 0.5f, sh * 0.5f), cfg.fov_radius,
                      IM_COL32(180, 120, 255, 190), 64, 2.0f);
    }

    int visible_count = 0;
    for (const auto& e : ws.enemies) {
        if (!e.alive) continue;
        if (cfg.hide_bots && e.is_bot) continue;
        ++visible_count;

        if (!cfg.esp_enabled || !ws.has_vp || !e.has_pos) continue;

        float hx = 0, hy = 0, hw = 0;
        float fx = 0, fy = 0, fw = 0;
        const bool head_ok = ProjectColMajor(ws.vp, e.head, sw, sh, hx, hy, hw);
        const bool feet_ok = ProjectColMajor(ws.vp, e.feet, sw, sh, fx, fy, fw);
        const ImU32 col = e.is_bot ? IM_COL32(110, 230, 255, 240)
                                   : IM_COL32(255, 80, 130, 250);

        if (head_ok && feet_ok && hx > -200.0f && hx < sw + 200.0f && hy > -200.0f && hy < sh + 200.0f) {
            const float box_h = std::clamp(std::fabs(fy - hy) * 1.15f, 18.0f, sh * 0.85f);
            const float box_w = box_h * 0.48f;
            const float bx = hx - box_w * 0.5f;
            const float by = hy - box_h * 0.12f;

            if (cfg.box_style == 1) {
                DrawCornerBox(dl, bx, by, box_w, box_h, col, 2.2f);
            } else if (cfg.box_style == 2) {
                dl->AddRect(ImVec2(bx, by), ImVec2(bx + box_w, by + box_h), col, 2.0f, 0, 2.0f);
            }

            if (cfg.head_dot) {
                dl->AddCircleFilled(ImVec2(hx, hy), 4.0f, IM_COL32(255, 255, 255, 235));
            }

            if (cfg.line_anchor > 0) {
                const float ay = (cfg.line_anchor == 1) ? 0.0f
                               : (cfg.line_anchor == 2) ? (sh * 0.5f) : sh;
                dl->AddLine(ImVec2(sw * 0.5f, ay), ImVec2(hx, by), col, 1.5f);
            }

            if (cfg.health_bar) {
                const float ratio = std::clamp(e.hp / std::max(1.0f, e.max_hp), 0.0f, 1.0f);
                const float hb_x = bx - 7.0f;
                dl->AddRectFilled(ImVec2(hb_x, by), ImVec2(hb_x + 4.0f, by + box_h),
                                  IM_COL32(20, 20, 28, 200));
                const ImU32 hcol = (ratio > 0.5f) ? IM_COL32(80, 255, 130, 240)
                                 : (ratio > 0.25f) ? IM_COL32(255, 210, 60, 240)
                                                   : IM_COL32(255, 65, 65, 240);
                dl->AddRectFilled(ImVec2(hb_x, by + box_h * (1.0f - ratio)),
                                  ImVec2(hb_x + 4.0f, by + box_h), hcol);
            }

            if (cfg.show_names || cfg.show_distance) {
                char label[96];
                float dist = 0.0f;
                if (ws.has_local_pos) {
                    const float dx = e.head.x - ws.local_pos.x;
                    const float dy = e.head.y - ws.local_pos.y;
                    const float dz = e.head.z - ws.local_pos.z;
                    dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                }
                if (cfg.show_names && cfg.show_distance) {
                    std::snprintf(label, sizeof(label), "%s [%.0fm]", e.nick.c_str(), dist);
                } else if (cfg.show_names) {
                    std::snprintf(label, sizeof(label), "%s", e.nick.c_str());
                } else {
                    std::snprintf(label, sizeof(label), "%.0fm", dist);
                }
                const ImVec2 tsz = ImGui::CalcTextSize(label);
                dl->AddText(ImVec2(hx - tsz.x * 0.5f + 1.0f, by - tsz.y - 3.0f),
                            IM_COL32(0, 0, 0, 210), label);
                dl->AddText(ImVec2(hx - tsz.x * 0.5f, by - tsz.y - 4.0f),
                            IM_COL32(245, 240, 255, 255), label);
            }
        } else if (cfg.offscreen_arrows) {
            float dx = hx - sw * 0.5f;
            float dy = hy - sh * 0.5f;
            if (!head_ok) { dx = -dx; dy = -dy; }
            const float ang = std::atan2(dy, dx);
            const float rad = std::min(sw, sh) * 0.36f;
            const float px = sw * 0.5f + std::cos(ang) * rad;
            const float py = sh * 0.5f + std::sin(ang) * rad;
            const ImVec2 p0(px + std::cos(ang) * 14.0f, py + std::sin(ang) * 14.0f);
            const ImVec2 p1(px + std::cos(ang + 2.4f) * 10.0f, py + std::sin(ang + 2.4f) * 10.0f);
            const ImVec2 p2(px + std::cos(ang - 2.4f) * 10.0f, py + std::sin(ang - 2.4f) * 10.0f);
            dl->AddTriangleFilled(p0, p1, p2, col);
        }
    }

    // Enemy Counter Pill (top-center)
    if (cfg.enemy_counter && ws.match_game != 0) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "ENEMIES: %d", visible_count);
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        const float px = sw * 0.5f - ts.x * 0.5f - 18.0f;
        const float py = 24.0f;
        dl->AddRectFilled(ImVec2(px, py), ImVec2(px + ts.x + 36.0f, py + ts.y + 16.0f),
                          IM_COL32(22, 14, 40, 215), 10.0f);
        dl->AddRect(ImVec2(px, py), ImVec2(px + ts.x + 36.0f, py + ts.y + 16.0f),
                    IM_COL32(160, 95, 255, 220), 10.0f, 0, 1.8f);
        dl->AddText(ImVec2(px + 18.0f, py + 8.0f), IM_COL32(255, 255, 255, 255), buf);
    }

    // 2D Mini Radar (top-right)
    if (cfg.radar_enabled && ws.has_local_pos) {
        const float rsz = cfg.radar_size;
        const float rx = sw - rsz - 28.0f;
        const float ry = 28.0f;
        const ImVec2 rc(rx + rsz * 0.5f, ry + rsz * 0.5f);

        dl->AddRectFilled(ImVec2(rx, ry), ImVec2(rx + rsz, ry + rsz), IM_COL32(16, 12, 30, 200), 12.0f);
        dl->AddRect(ImVec2(rx, ry), ImVec2(rx + rsz, ry + rsz), IM_COL32(150, 90, 255, 200), 12.0f, 0, 1.5f);
        dl->AddLine(ImVec2(rx, rc.y), ImVec2(rx + rsz, rc.y), IM_COL32(130, 90, 210, 70), 1.0f);
        dl->AddLine(ImVec2(rc.x, ry), ImVec2(rc.x, ry + rsz), IM_COL32(130, 90, 210, 70), 1.0f);
        dl->AddCircleFilled(rc, 4.5f, IM_COL32(90, 255, 160, 255));

        float yaw = 0.0f;
        if (cfg.radar_rotate && ws.has_vp) {
            yaw = std::atan2(ws.vp[3], ws.vp[11]);
        }
        const float cy = std::cos(-yaw);
        const float sy_a = std::sin(-yaw);

        for (const auto& e : ws.enemies) {
            if (!e.alive || !e.has_pos) continue;
            if (cfg.hide_bots && e.is_bot) continue;
            float dx = e.head.x - ws.local_pos.x;
            float dz = e.head.z - ws.local_pos.z;
            if (cfg.radar_rotate) {
                const float nx = dx * cy - dz * sy_a;
                const float nz = dx * sy_a + dz * cy;
                dx = nx;
                dz = nz;
            }
            const float scale = (rsz * 0.46f) / std::max(10.0f, cfg.radar_range);
            const float px = std::clamp(rc.x + dx * scale, rx + 6.0f, rx + rsz - 6.0f);
            const float py = std::clamp(rc.y - dz * scale, ry + 6.0f, ry + rsz - 6.0f);
            const ImU32 dcol = e.is_bot ? IM_COL32(100, 230, 255, 240)
                                        : IM_COL32(255, 70, 120, 255);
            dl->AddCircleFilled(ImVec2(px, py), 4.0f, dcol);
        }
    }

    // Live Server IP HUD (bottom-left)
    if (cfg.server_hud && !ws.udp_endpoints.empty()) {
        float sy_pos = sh - 34.0f - static_cast<float>(ws.udp_endpoints.size()) * 22.0f;
        dl->AddText(ImVec2(24.0f, sy_pos - 22.0f), IM_COL32(190, 130, 255, 230), "SERVER UDP:");
        for (const auto& ep : ws.udp_endpoints) {
            dl->AddText(ImVec2(24.0f, sy_pos), IM_COL32(235, 235, 255, 220), ep.c_str());
            sy_pos += 22.0f;
        }
    }
}

static void RenderLuveunUi(const WorldSnapshot& ws) {
    OverlayConfig cfg;
    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        cfg = g_eng.cfg;
    }

    // Floating draggable violet BYTE toggle pill (always accessible!)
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
        ImGui::SetNextWindowPos(ImVec2(170.0f, 90.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(560.0f, 440.0f), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("BYTE STAGE 2.2 — EXTERNAL LUVEUN", &cfg.menu_open,
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
            if (ImGui::BeginTabBar("byte_tabs")) {
                if (ImGui::BeginTabItem("ESP")) {
                    ImGui::Checkbox("Enable Player ESP", &cfg.esp_enabled);
                    const char* boxes[] = { "Off", "Corner", "Full" };
                    ImGui::Combo("Box Style", &cfg.box_style, boxes, 3);
                    const char* lines[] = { "Off", "Top", "Center", "Bottom" };
                    ImGui::Combo("Snaplines", &cfg.line_anchor, lines, 4);
                    ImGui::Checkbox("Head Dot", &cfg.head_dot);
                    ImGui::SameLine();
                    ImGui::Checkbox("Health Bar", &cfg.health_bar);
                    ImGui::Checkbox("Names", &cfg.show_names);
                    ImGui::SameLine();
                    ImGui::Checkbox("Distance", &cfg.show_distance);
                    ImGui::Checkbox("Enemy Counter", &cfg.enemy_counter);
                    ImGui::SameLine();
                    ImGui::Checkbox("Off-Screen Arrows", &cfg.offscreen_arrows);
                    ImGui::Checkbox("Hide Bots", &cfg.hide_bots);
                    ImGui::SameLine();
                    ImGui::Checkbox("FOV Circle", &cfg.fov_circle);
                    if (cfg.fov_circle) {
                        ImGui::SliderFloat("FOV Radius", &cfg.fov_radius, 50.0f, 420.0f, "%.0f px");
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Radar")) {
                    ImGui::Checkbox("Enable 2D Mini Radar", &cfg.radar_enabled);
                    ImGui::Checkbox("Rotate Radar With View", &cfg.radar_rotate);
                    ImGui::SliderFloat("Radar Range", &cfg.radar_range, 25.0f, 200.0f, "%.0f m");
                    ImGui::SliderFloat("Radar Size", &cfg.radar_size, 140.0f, 320.0f, "%.0f px");
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Hitbox")) {
                    ImGui::TextWrapped("Writes scaled collider floats via BYTE_IOC_WRITE (Pawn+0xA8). Automatically restores vanilla values when toggled OFF or on exit.");
                    ImGui::Separator();
                    ImGui::Checkbox("Enable Resizable Hitbox", &cfg.hitbox_enabled);
                    ImGui::SliderFloat("Head Scale", &cfg.head_scale, 1.0f, 4.0f, "%.2fx");
                    ImGui::SliderFloat("Body Scale", &cfg.body_scale, 1.0f, 4.0f, "%.2fx");
                    if (ImGui::Button("Restore Vanilla Hitboxes Now", ImVec2(-1.0f, 42.0f))) {
                        cfg.hitbox_enabled = false;
                        g_eng.force_restore_hitboxes.store(true);
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("System")) {
                    ImGui::Checkbox("Live Server IP:Port HUD", &cfg.server_hud);
                    ImGui::Checkbox("Show Touch Cursor Dot", &cfg.show_touch_dot);
                    const char* rots[] = { "Auto (DisplayInfo)", "0 deg", "90 deg", "180 deg", "270 deg" };
                    int ridx = cfg.touch_rot_override + 1;
                    if (ImGui::Combo("Touch Rotation", &ridx, rots, 5)) {
                        cfg.touch_rot_override = ridx - 1;
                    }
                    ImGui::Separator();
                    ImGui::Text("CODM PID: %d | libunity: 0x%llx",
                                ws.codm_pid, static_cast<unsigned long long>(ws.unity_base));
                    ImGui::Text("MatchGame: 0x%llx | Enemies: %zu",
                                static_cast<unsigned long long>(ws.match_game), ws.enemies.size());
                    ImGui::Text("NativeCam: 0x%llx | VP: %s",
                                static_cast<unsigned long long>(ws.native_cam),
                                ws.has_vp ? "LOCKED" : "WAIT");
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
// EGL + GLES3 Render Thread (Supports Live SurfaceControl Hot-Swap)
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
    io.FontGlobalScale = 2.0f;
    ApplyLuveunStyle();
    ImGui_ImplOpenGL3_Init("#version 300 es");

    while (g_eng.running.load(std::memory_order_relaxed)) {
        // Handle hot-swapped SurfaceControl on screen rotation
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

        // Feed latest /dev/input/event* touch event into ImGui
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

        RenderEspAndRadar(ws, cfg, static_cast<float>(w), static_cast<float>(h));
        RenderLuveunUi(ws);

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

} // extern "C"

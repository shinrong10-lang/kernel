// BYTE Engineering — Arena Breakout Global (1.0.516.516) UE4 Reflection, Raid Loot & Skeleton Dumper v1.4
// Strictly 100% READ-ONLY (Zero Memory Writes, Zero .text Patches).

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "byte_mem_client.hpp"
#include "../overlay/ab_offsets.hpp"

namespace {

class DualLog {
public:
    bool Open(const std::string& path) {
        fp_ = std::fopen(path.c_str(), "wb");
        return fp_ != nullptr;
    }
    ~DualLog() { if (fp_) std::fclose(fp_); }

    void Printf(const char* fmt, ...) {
        char buf[4096];
        va_list ap;
        va_start(ap, fmt);
        int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        if (n <= 0) return;
        const size_t len = std::min<size_t>(static_cast<size_t>(n), sizeof(buf) - 1U);
        std::fwrite(buf, 1, len, stdout);
        if (fp_) std::fwrite(buf, 1, len, fp_);
        std::fflush(stdout);
        if (fp_) std::fflush(fp_);
    }

private:
    FILE* fp_ = nullptr;
};

static inline bool IsValidPtr(uint64_t raw) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL;
}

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

class PlainFNameReader {
public:
    void Init(const byte_mem::Client* cli, uint64_t ue4_base) {
        cli_ = cli;
        blocks_va_ = ue4_base + ab::kRvaFNamePoolBlocks;
        cur_block_ = 0;
        cli_->Read<uint32_t>(ue4_base + ab::kRvaFNamePoolCurBlock, cur_block_);
        if (cur_block_ == 0 || cur_block_ > 8192U) cur_block_ = 512U;
    }

    std::string Get(uint32_t idx) {
        if (!cli_) return "";
        if (idx == 0) return "None";
        auto it = cache_.find(idx);
        if (it != cache_.end()) return it->second;

        const uint32_t blk = idx >> 16;
        const uint32_t off = (idx & 0xFFFFU) * ab::kFNameStride;
        if (blk > cur_block_ + 32U || blk >= 8192U) return "";

        uint64_t bptr = 0;
        auto bit = blocks_.find(blk);
        if (bit != blocks_.end()) {
            bptr = bit->second;
        } else {
            if (!cli_->Read<uint64_t>(blocks_va_ + static_cast<uint64_t>(blk) * 8ULL, bptr)) return "";
            bptr = byte_mem::Client::UntagUserPtr(bptr);
            if (!IsValidPtr(bptr)) return "";
            blocks_[blk] = bptr;
        }

        uint8_t buf[136] = {};
        if (!cli_->ReadRaw(bptr + off, buf, sizeof(buf))) return "";
        uint16_t hdr = 0;
        std::memcpy(&hdr, buf, 2);
        const bool wide = (hdr & 1U) != 0U;
        const uint32_t len = static_cast<uint32_t>(hdr >> ab::kFNameLenShift);
        if (len == 0 || len > 128U) return "";

        std::string out;
        out.reserve(len);
        if (!wide) {
            for (uint32_t i = 0; i < len; ++i) {
                const char c = static_cast<char>(buf[ab::kFNameHeaderBytes + i]);
                if (c < 32 || c >= 127) return "";
                out.push_back(c);
            }
        } else {
            for (uint32_t i = 0; i < len && (i * 2 + 1) < 128U; ++i) {
                uint16_t wc = 0;
                std::memcpy(&wc, buf + ab::kFNameHeaderBytes + i * 2, 2);
                if (wc >= 32 && wc < 127) out.push_back(static_cast<char>(wc));
            }
        }
        if (cache_.size() < 131072U) cache_[idx] = out;
        return out;
    }

private:
    const byte_mem::Client* cli_ = nullptr;
    uint64_t blocks_va_ = 0;
    uint32_t cur_block_ = 0;
    std::unordered_map<uint32_t, uint64_t> blocks_;
    std::unordered_map<uint32_t, std::string> cache_;
};

// Verified FField layout from ab_sdk_dump_2.txt!
// Super=+0x40 ChildProps=+0x50 Next=+0x20 Name=+0x28 Off=+0x4C Class=+0x08
static constexpr uint32_t kUStructSuper      = 0x40U;
static constexpr uint32_t kUStructChildProps = 0x50U;
static constexpr uint32_t kFFieldClass       = 0x08U;
static constexpr uint32_t kFFieldNext        = 0x20U;
static constexpr uint32_t kFFieldName        = 0x28U;
static constexpr uint32_t kFPropOffset       = 0x4CU;
static constexpr uint32_t kFPropBoolMask     = 0x72U; // FBoolProperty::ByteMask / FieldMask (for info)

static std::string GetUObjectName(const byte_mem::Client& cli, PlainFNameReader& names, uint64_t obj) {
    if (!IsValidPtr(obj)) return "";
    uint32_t fidx = 0;
    if (!cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(obj) + ab::kUObjectNamePrivate, fidx)) return "";
    return names.Get(fidx);
}

static uint64_t GetUObjectClass(const byte_mem::Client& cli, uint64_t obj) {
    if (!IsValidPtr(obj)) return 0;
    uint64_t cls = 0;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(obj) + ab::kUObjectClassPrivate, cls)) return 0;
    cls = byte_mem::Client::UntagUserPtr(cls);
    return IsValidPtr(cls) ? cls : 0ULL;
}

static void DumpClassHierarchy(DualLog& log,
                               const byte_mem::Client& cli,
                               PlainFNameReader& names,
                               uint64_t leaf_cls,
                               std::set<uint64_t>& already_dumped) {
    uint64_t cur_cls = byte_mem::Client::UntagUserPtr(leaf_cls);
    int depth = 0;
    while (IsValidPtr(cur_cls) && depth < 16) {
        if (!already_dumped.insert(cur_cls).second) break;
        const std::string cname = GetUObjectName(cli, names, cur_cls);
        if (cname.empty() || cname == "Object") break;

        uint64_t sup = 0;
        cli.Read<uint64_t>(cur_cls + kUStructSuper, sup);
        sup = byte_mem::Client::UntagUserPtr(sup);
        const std::string sname = IsValidPtr(sup) ? GetUObjectName(cli, names, sup) : "None";

        // Walk ALL ChildProperties (up to 1024 props so huge classes like SGCharacter never truncate!)
        struct P { std::string nm, tp; uint32_t off; uint8_t bmask; };
        std::vector<P> props;
        uint64_t head = 0;
        if (cli.Read<uint64_t>(cur_cls + kUStructChildProps, head)) {
            uint64_t fcur = byte_mem::Client::UntagUserPtr(head);
            std::set<uint64_t> seen;
            int steps = 0;
            while (IsValidPtr(fcur) && steps < 1024 && seen.insert(fcur).second) {
                uint8_t buf[0x80] = {};
                if (!cli.ReadRaw(fcur, buf, sizeof(buf))) break;
                uint32_t nf = 0, poff = 0;
                uint64_t fcls = 0, fnxt = 0;
                std::memcpy(&fcls, buf + kFFieldClass, 8);
                std::memcpy(&fnxt, buf + kFFieldNext,  8);
                std::memcpy(&nf,   buf + kFFieldName,  4);
                std::memcpy(&poff, buf + kFPropOffset, 4);

                std::string pnm = names.Get(nf);
                std::string ptp;
                fcls = byte_mem::Client::UntagUserPtr(fcls);
                if (IsValidPtr(fcls)) {
                    uint32_t tf = 0;
                    if (cli.Read<uint32_t>(fcls, tf)) ptp = names.Get(tf);
                }
                if (!pnm.empty() && pnm != "None" && poff < 0x10000U) {
                    props.push_back(P{ std::move(pnm), std::move(ptp), poff, buf[kFPropBoolMask] });
                }
                fcur = byte_mem::Client::UntagUserPtr(fnxt);
                steps++;
            }
        }

        std::sort(props.begin(), props.end(), [](const P& a, const P& b) { return a.off < b.off; });
        log.Printf("\nclass %s : %s  // @ 0x%016llx (%zu props)\n",
                   cname.c_str(), sname.c_str(), static_cast<unsigned long long>(cur_cls), props.size());
        for (const auto& p : props) {
            if (p.tp == "BoolProperty") {
                log.Printf("  +0x%04X  %-22s  %s  (mask=0x%02X)\n", p.off, p.tp.c_str(), p.nm.c_str(), p.bmask);
            } else {
                log.Printf("  +0x%04X  %-22s  %s\n", p.off, p.tp.empty() ? "Prop" : p.tp.c_str(), p.nm.c_str());
            }
        }

        cur_cls = sup;
        depth++;
    }
}

static void InspectMeshSkeleton(DualLog& log,
                                const byte_mem::Client& cli,
                                const char* label,
                                uint64_t pawn,
                                uint64_t mesh) {
    if (!IsValidPtr(mesh)) return;
    mesh = byte_mem::Client::UntagUserPtr(mesh);

    float ref_pos[3] = {};
    bool has_ref = false;
    uint64_t root = 0;
    if (IsValidPtr(pawn) && cli.Read<uint64_t>(pawn + ab::kActorRootComponent, root) && IsValidPtr(root)) {
        root = byte_mem::Client::UntagUserPtr(root);
        if (cli.ReadRaw(root + ab::kSceneRelLocation, ref_pos, sizeof(ref_pos))) {
            has_ref = std::isfinite(ref_pos[0]) && (std::fabs(ref_pos[0]) + std::fabs(ref_pos[1]) > 1.0f);
        }
    }

    log.Printf("\n[SKELETON SCAN: %s] Pawn=0x%016llx Mesh=0x%016llx RootLoc=(%.1f, %.1f, %.1f)\n",
               label, static_cast<unsigned long long>(pawn), static_cast<unsigned long long>(mesh),
               ref_pos[0], ref_pos[1], ref_pos[2]);

    // Read 0x1400 bytes in bounded 0x400 chunks (zero overflow)
    std::vector<uint8_t> mbuf(0x1400, 0U);
    for (size_t off = 0; off < mbuf.size(); off += 0x400) {
        const uint32_t sz = static_cast<uint32_t>(std::min<size_t>(0x400, mbuf.size() - off));
        cli.ReadRaw(mesh + off, mbuf.data() + off, sz);
    }

    // 1. ComponentToWorld (FTransform: 16B Quat, 16B Trans, 16B Scale) anywhere in +0x100..+0x380
    log.Printf("  [ComponentToWorld FTransform Candidates (+0x100..+0x380)]\n");
    for (size_t off = 0x100; off + 0x30 <= 0x380; off += 0x10) {
        float f[12] = {};
        std::memcpy(f, mbuf.data() + off, sizeof(f));
        const float qn = f[0]*f[0] + f[1]*f[1] + f[2]*f[2] + f[3]*f[3];
        if (!std::isfinite(qn) || std::fabs(qn - 1.0f) > 0.08f) continue;
        if (!std::isfinite(f[4]) || !std::isfinite(f[5]) || !std::isfinite(f[6])) continue;
        if (std::fabs(f[8] - 1.0f) > 0.3f || std::fabs(f[9] - 1.0f) > 0.3f || std::fabs(f[10] - 1.0f) > 0.3f) continue;
        if (has_ref && std::hypot(f[4] - ref_pos[0], f[5] - ref_pos[1]) > 250.0f) continue;
        log.Printf("    Mesh+0x%03zX: Quat=(%.3f,%.3f,%.3f,%.3f) Trans=(%.1f,%.1f,%.1f) Scale=(%.2f,%.2f,%.2f)\n",
                   off, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[8], f[9], f[10]);
    }

    // 2. BoneArray TArray<FTransform> across +0x6C0..+0x1180 (AFTER MeshComponent which ends at +0x6C0!)
    log.Printf("  [BoneArray TArray<FTransform> Candidates (+0x6C0..+0x1180)]\n");
    for (size_t off = 0x6C0; off + 16 <= mbuf.size(); off += 8) {
        uint64_t data = 0;
        int32_t cnt = 0, mx = 0;
        std::memcpy(&data, mbuf.data() + off, 8);
        std::memcpy(&cnt,  mbuf.data() + off + 8, 4);
        std::memcpy(&mx,   mbuf.data() + off + 12, 4);
        if (!IsValidPtr(data) || cnt < 25 || cnt > 400 || mx < cnt || mx > 1024) continue;
        data = byte_mem::Client::UntagUserPtr(data);

        float bones[6 * 12] = {};
        if (!cli.ReadRaw(data, bones, sizeof(bones))) continue;
        int good = 0;
        for (int b = 0; b < 6; ++b) {
            const float* q = bones + b * 12;
            const float qn = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
            const bool sc_ok = std::fabs(q[8] - 1.0f) < 0.3f && std::fabs(q[9] - 1.0f) < 0.3f && std::fabs(q[10] - 1.0f) < 0.3f;
            const bool tr_ok = std::isfinite(q[4]) && std::isfinite(q[5]) && std::isfinite(q[6]) &&
                               (std::fabs(q[4]) + std::fabs(q[5]) + std::fabs(q[6]) < 5000.0f);
            if (std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.1f && sc_ok && tr_ok) good++;
        }
        if (good >= 4) {
            log.Printf("    Mesh+0x%03zX: Data=0x%016llx Count=%d Max=%d  B0=(%.1f,%.1f,%.1f) B1=(%.1f,%.1f,%.1f) B2=(%.1f,%.1f,%.1f)\n",
                       off, static_cast<unsigned long long>(data), cnt, mx,
                       bones[4], bones[5], bones[6], bones[16], bones[17], bones[18], bones[28], bones[29], bones[30]);
        }
    }
}

static uint64_t FindLiveWorld(const byte_mem::Client& cli, PlainFNameReader& names, uint64_t ue4_base) {
    // Try GWorld .bss slot up to 20 times @ 25ms (since it flickers to 0x0 ~75% of the time!)
    for (int i = 0; i < 20; ++i) {
        uint64_t gw = 0;
        if (cli.Read<uint64_t>(ue4_base + ab::kRvaGWorld, gw) && IsValidPtr(gw)) {
            gw = byte_mem::Client::UntagUserPtr(gw);
            uint64_t lvl = 0;
            if (cli.Read<uint64_t>(gw + ab::kWorldPersistentLevel, lvl) && IsValidPtr(lvl)) {
                return gw;
            }
        }
        usleep(25000);
    }

    // Fallback: scan GUObjectArray for live UWorld with valid OwningGameInstance
    uint8_t hdr[32] = {};
    if (!cli.ReadRaw(ue4_base + ab::kRvaGUObjectArrayObjs, hdr, sizeof(hdr))) return 0;
    uint64_t objs_ptr = 0;
    int32_t num_el = 0, num_ch = 0;
    std::memcpy(&objs_ptr, hdr + 0, 8);
    std::memcpy(&num_el,   hdr + 20, 4);
    std::memcpy(&num_ch,   hdr + 28, 4);
    objs_ptr = byte_mem::Client::UntagUserPtr(objs_ptr);
    if (!IsValidPtr(objs_ptr) || num_ch <= 0 || num_ch > 64) return 0;

    std::vector<uint64_t> chunks(static_cast<size_t>(num_ch), 0ULL);
    cli.ReadRaw(objs_ptr, chunks.data(), static_cast<uint32_t>(chunks.size() * 8U));
    std::vector<uint8_t> page_buf(4096U, 0U);
    for (int32_t ci = 0; ci < num_ch; ++ci) {
        const uint64_t cp = byte_mem::Client::UntagUserPtr(chunks[static_cast<size_t>(ci)]);
        if (!IsValidPtr(cp)) continue;
        const int32_t in_ch = std::min<int32_t>(static_cast<int32_t>(ab::kUObjectChunkSize),
                                                num_el - ci * static_cast<int32_t>(ab::kUObjectChunkSize));
        const size_t total_b = static_cast<size_t>(in_ch) * ab::kUObjectItemStride;
        for (size_t off = 0; off < total_b; off += 4096U) {
            const uint32_t sz = static_cast<uint32_t>(std::min<size_t>(4096U, total_b - off));
            if (!cli.ReadRaw(cp + off, page_buf.data(), sz)) continue;
            for (size_t k = 0; k + ab::kUObjectItemStride <= sz; k += ab::kUObjectItemStride) {
                uint64_t obj = 0;
                std::memcpy(&obj, page_buf.data() + k, 8);
                obj = byte_mem::Client::UntagUserPtr(obj);
                if (!IsValidPtr(obj)) continue;
                uint64_t cls = GetUObjectClass(cli, obj);
                if (cls && GetUObjectName(cli, names, cls) == "World") {
                    uint64_t gi = 0;
                    if (cli.Read<uint64_t>(obj + ab::kWorldOwningGameInst, gi) && IsValidPtr(gi)) {
                        return obj;
                    }
                }
            }
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    std::string dev_path = "/dev/diag_ipc0";
    std::string out_path = "/data/local/tmp/ab_sdk_dump.txt";
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dev") == 0 && i + 1 < argc) dev_path = argv[++i];
        else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_path = argv[++i];
    }

    DualLog log;
    log.Open(out_path);
    log.Printf("========================================================================\n");
    log.Printf("  BYTE Engineering — Arena Breakout Raid Loot + Hierarchy + Skeleton v1.4\n");
    log.Printf("  Mode: 100%% READ-ONLY (Zero Memory Writes, Zero .text Patches)\n");
    log.Printf("========================================================================\n");

    byte_mem::Client cli;
    if (!cli.Open(dev_path) && !cli.Open(BYTE_DEV_PATH)) {
        log.Printf("[ERROR] Cannot open %s\n", dev_path.c_str());
        return 1;
    }
    const int32_t pid = byte_mem::Client::FindPidByPackage(ab::kTargetPackage);
    if (pid <= 0) {
        log.Printf("[ERROR] %s not running.\n", ab::kTargetPackage);
        return 1;
    }
    cli.SetTargetPid(pid);

    uint64_t ue4_base = 0;
    if (!ResolveRealLibUE4Base(pid, ue4_base)) {
        log.Printf("[ERROR] Failed to resolve real libUE4.so\n");
        return 1;
    }
    log.Printf("PID=%d | REAL libUE4.so=0x%016llx\n", pid, static_cast<unsigned long long>(ue4_base));

    PlainFNameReader names;
    names.Init(&cli, ue4_base);
    log.Printf("FName[0]='%s' FName[3]='%s'\n", names.Get(0).c_str(), names.Get(3).c_str());

    const uint64_t gworld = FindLiveWorld(cli, names, ue4_base);
    if (!IsValidPtr(gworld)) {
        log.Printf("[ERROR] Live UWorld* not found. Load into a raid or Shooting Range first!\n");
        return 1;
    }
    log.Printf("Live UWorld=0x%016llx Name='%s'\n",
               static_cast<unsigned long long>(gworld), GetUObjectName(cli, names, gworld).c_str());

    // Resolve LocalPawn, PlayerState, LocalMesh, LocalPos
    uint64_t gi = 0, lp_arr = 0, lp0 = 0, pc = 0, local_pawn = 0, local_mesh = 0, local_root = 0, local_ps = 0;
    byte_mem::Vec3 local_pos{};
    bool has_local_pos = false;

    if (cli.Read<uint64_t>(gworld + ab::kWorldOwningGameInst, gi) && IsValidPtr(gi)) {
        gi = byte_mem::Client::UntagUserPtr(gi);
        if (cli.Read<uint64_t>(gi + ab::kGameInstLocalPlayers, lp_arr) && IsValidPtr(lp_arr)) {
            lp_arr = byte_mem::Client::UntagUserPtr(lp_arr);
            if (cli.Read<uint64_t>(lp_arr, lp0) && IsValidPtr(lp0)) {
                lp0 = byte_mem::Client::UntagUserPtr(lp0);
                if (cli.Read<uint64_t>(lp0 + ab::kLocalPlayerController, pc) && IsValidPtr(pc)) {
                    pc = byte_mem::Client::UntagUserPtr(pc);
                    cli.Read<uint64_t>(pc + ab::kControllerAckPawn, local_pawn);
                    local_pawn = byte_mem::Client::UntagUserPtr(local_pawn);
                    if (IsValidPtr(local_pawn)) {
                        cli.Read<uint64_t>(local_pawn + ab::kCharacterMesh, local_mesh);
                        local_mesh = byte_mem::Client::UntagUserPtr(local_mesh);
                        cli.Read<uint64_t>(local_pawn + ab::kActorRootComponent, local_root);
                        local_root = byte_mem::Client::UntagUserPtr(local_root);
                        if (IsValidPtr(local_root)) {
                            if (cli.Read<byte_mem::Vec3>(local_root + ab::kSceneRelLocation, local_pos) &&
                                std::isfinite(local_pos.x)) {
                                has_local_pos = true;
                            }
                        }
                    }
                }
            }
        }
    }

    // Grab Local PlayerState via GameState->PlayerArray[0] or PC scan
    uint64_t gs = 0;
    if (cli.Read<uint64_t>(gworld + ab::kWorldGameState, gs) && IsValidPtr(gs)) {
        gs = byte_mem::Client::UntagUserPtr(gs);
        struct { uint64_t data; int32_t cnt; int32_t max; } pa{};
        if (cli.Read(gs + 0x0318ULL, pa) && IsValidPtr(pa.data) && pa.cnt > 0 && pa.cnt <= 256) {
            pa.data = byte_mem::Client::UntagUserPtr(pa.data);
            for (int32_t i = 0; i < std::min<int32_t>(pa.cnt, 64); ++i) {
                uint64_t ps = 0;
                if (!cli.Read<uint64_t>(pa.data + static_cast<uint64_t>(i) * 8ULL, ps) || !IsValidPtr(ps)) continue;
                ps = byte_mem::Client::UntagUserPtr(ps);
                uint64_t pp = 0;
                cli.Read<uint64_t>(ps + 0x0360ULL, pp); // PlayerState::PawnPrivate
                if (byte_mem::Client::UntagUserPtr(pp) == local_pawn) {
                    local_ps = ps;
                    break;
                }
                if (local_ps == 0ULL) local_ps = ps;
            }
        }
    }

    // =========================================================================
    // [1] Full Live Raid Actor Histogram + Every Actor Within 25m (Ground Loot Discovery!)
    // =========================================================================
    uint64_t sample_enemy_pawn = 0;
    uint64_t sample_enemy_mesh = 0;
    uint64_t sample_inv_actor  = 0;
    uint64_t sample_pickup_actor = 0;

    uint64_t level = 0;
    if (cli.Read<uint64_t>(gworld + ab::kWorldPersistentLevel, level) && IsValidPtr(level)) {
        level = byte_mem::Client::UntagUserPtr(level);
        struct { uint64_t data; int32_t cnt; int32_t max; } tarr{};
        if (cli.Read(level + ab::kLevelActorsArray, tarr) && IsValidPtr(tarr.data) && tarr.cnt > 0 && tarr.cnt <= 8192) {
            tarr.data = byte_mem::Client::UntagUserPtr(tarr.data);
            const int32_t read_n = std::min<int32_t>(tarr.cnt, 2048);
            std::vector<uint64_t> aptrs(static_cast<size_t>(read_n), 0ULL);
            cli.ReadRaw(tarr.data, aptrs.data(), static_cast<uint32_t>(aptrs.size() * 8U));

            std::map<std::string, int> hist;
            struct NearEnt { float dist_m; uint64_t ptr; std::string cls; std::string nm; };
            std::vector<NearEnt> nearby;

            for (uint64_t ap : aptrs) {
                if (!IsValidPtr(ap)) continue;
                ap = byte_mem::Client::UntagUserPtr(ap);
                uint64_t cls = GetUObjectClass(cli, ap);
                if (!cls) continue;
                const std::string cnm = GetUObjectName(cli, names, cls);
                const std::string anm = GetUObjectName(cli, names, ap);
                if (cnm.empty()) continue;
                hist[cnm]++;

                if (ap != local_pawn && sample_enemy_pawn == 0ULL &&
                    (cnm.find("AICharacter") != std::string::npos || cnm.find("Character") != std::string::npos) &&
                    cnm.find("Preview") == std::string::npos && cnm.find("Capture") == std::string::npos) {
                    uint64_t em = 0;
                    if (cli.Read<uint64_t>(ap + ab::kCharacterMesh, em) && IsValidPtr(em)) {
                        sample_enemy_pawn = ap;
                        sample_enemy_mesh = byte_mem::Client::UntagUserPtr(em);
                    }
                }
                if (sample_inv_actor == 0ULL &&
                    (cnm.find("Container") != std::string::npos || cnm.find("Loot") != std::string::npos ||
                     cnm.find("Vest") != std::string::npos || cnm.find("Armor") != std::string::npos ||
                     cnm.find("Helmet") != std::string::npos || cnm.find("Item") != std::string::npos)) {
                    sample_inv_actor = ap;
                }
                if (sample_pickup_actor == 0ULL &&
                    (cnm.find("PickUp") != std::string::npos || cnm.find("Inventory") != std::string::npos)) {
                    sample_pickup_actor = ap;
                }

                if (has_local_pos && ap != local_pawn) {
                    uint64_t rt = 0;
                    if (cli.Read<uint64_t>(ap + ab::kActorRootComponent, rt) && IsValidPtr(rt)) {
                        byte_mem::Vec3 p{};
                        if (cli.Read<byte_mem::Vec3>(byte_mem::Client::UntagUserPtr(rt) + ab::kSceneRelLocation, p) &&
                            std::isfinite(p.x) && (std::fabs(p.x) + std::fabs(p.y) > 1.0f)) {
                            const float dm = std::sqrt((p.x - local_pos.x)*(p.x - local_pos.x) +
                                                       (p.y - local_pos.y)*(p.y - local_pos.y) +
                                                       (p.z - local_pos.z)*(p.z - local_pos.z)) * 0.01f;
                            if (dm <= 25.0f) {
                                nearby.push_back(NearEnt{ dm, ap, cnm, anm });
                            }
                        }
                    }
                }
            }

            log.Printf("\n========================================================================\n");
            log.Printf("[1] ALL LIVE RAID ACTOR CLASSES (total=%d, unique=%zu)\n", tarr.cnt, hist.size());
            std::vector<std::pair<std::string, int>> sh(hist.begin(), hist.end());
            std::sort(sh.begin(), sh.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
            for (const auto& kv : sh) {
                log.Printf("  %4dx  %s\n", kv.second, kv.first.c_str());
            }

            std::sort(nearby.begin(), nearby.end(), [](const NearEnt& a, const NearEnt& b) { return a.dist_m < b.dist_m; });
            log.Printf("\n[2] EVERY ACTOR WITHIN 25m OF YOU (%zu actors — Look here for ground vest / dead body!)\n", nearby.size());
            const size_t max_near = std::min<size_t>(nearby.size(), 80U);
            for (size_t i = 0; i < max_near; ++i) {
                log.Printf("  %5.1fm  0x%016llx  Class='%s'  Name='%s'\n",
                           nearby[i].dist_m, static_cast<unsigned long long>(nearby[i].ptr),
                           nearby[i].cls.c_str(), nearby[i].nm.c_str());
            }
        }
    }

    // =========================================================================
    // [3] Inspect ClientDummyInventoryMgr + SyncDummyNetItems on LocalPlayerState (Ground Loot System!)
    // =========================================================================
    uint64_t dummy_inv_mgr = 0;
    uint64_t dummy_corpse_mgr = 0;
    if (IsValidPtr(local_ps)) {
        cli.Read<uint64_t>(local_ps + 0x0E98ULL, dummy_inv_mgr);
        cli.Read<uint64_t>(local_ps + 0x0FD8ULL, dummy_corpse_mgr);
        dummy_inv_mgr    = byte_mem::Client::UntagUserPtr(dummy_inv_mgr);
        dummy_corpse_mgr = byte_mem::Client::UntagUserPtr(dummy_corpse_mgr);

        // Read FastArraySerializer TArray at SyncDummyNetItems (+0x0D70 + 0x110 = +0x0E80)
        struct { uint64_t data; int32_t cnt; int32_t max; } ditems{}, dcorpses{};
        cli.Read(local_ps + 0x0D70ULL + 0x110ULL, ditems);
        cli.Read(local_ps + 0x0EB0ULL + 0x110ULL, dcorpses);
        log.Printf("\n========================================================================\n");
        log.Printf("[3] DUMMY LOOT & CORPSE MANAGERS (LocalPlayerState=0x%016llx)\n",
                   static_cast<unsigned long long>(local_ps));
        log.Printf("  ClientDummyInventoryMgr (+0xE98) = 0x%016llx Class='%s'\n",
                   static_cast<unsigned long long>(dummy_inv_mgr),
                   IsValidPtr(dummy_inv_mgr) ? GetUObjectName(cli, names, GetUObjectClass(cli, dummy_inv_mgr)).c_str() : "null");
        log.Printf("  ClientDummyCorpseMgr    (+0xFD8) = 0x%016llx Class='%s'\n",
                   static_cast<unsigned long long>(dummy_corpse_mgr),
                   IsValidPtr(dummy_corpse_mgr) ? GetUObjectName(cli, names, GetUObjectClass(cli, dummy_corpse_mgr)).c_str() : "null");
        log.Printf("  SyncDummyNetItems.Items  (+0xE80): Data=0x%016llx Count=%d Max=%d\n",
                   static_cast<unsigned long long>(ditems.data), ditems.cnt, ditems.max);
        log.Printf("  SyncDummyNetCorpses.Items(+0xFC0): Data=0x%016llx Count=%d Max=%d\n",
                   static_cast<unsigned long long>(dcorpses.data), dcorpses.cnt, dcorpses.max);
    }

    // =========================================================================
    // [4] Guaranteed SuperStruct Chain Dump of Core Classes (Zero Missing Classes!)
    // =========================================================================
    log.Printf("\n========================================================================\n");
    log.Printf("[4] CORE CLASS HIERARCHIES (Direct SuperStruct Walk — SGCharacter / Mesh / Inventory / DummyMgr)\n");
    std::set<uint64_t> dumped_classes;
    if (IsValidPtr(local_pawn))       DumpClassHierarchy(log, cli, names, GetUObjectClass(cli, local_pawn), dumped_classes);
    if (IsValidPtr(sample_enemy_pawn))DumpClassHierarchy(log, cli, names, GetUObjectClass(cli, sample_enemy_pawn), dumped_classes);
    if (IsValidPtr(local_mesh))       DumpClassHierarchy(log, cli, names, GetUObjectClass(cli, local_mesh), dumped_classes);
    if (IsValidPtr(local_root))       DumpClassHierarchy(log, cli, names, GetUObjectClass(cli, local_root), dumped_classes);
    if (IsValidPtr(sample_inv_actor)) DumpClassHierarchy(log, cli, names, GetUObjectClass(cli, sample_inv_actor), dumped_classes);
    if (IsValidPtr(sample_pickup_actor)) DumpClassHierarchy(log, cli, names, GetUObjectClass(cli, sample_pickup_actor), dumped_classes);
    if (IsValidPtr(dummy_inv_mgr))    DumpClassHierarchy(log, cli, names, GetUObjectClass(cli, dummy_inv_mgr), dumped_classes);
    if (IsValidPtr(dummy_corpse_mgr)) DumpClassHierarchy(log, cli, names, GetUObjectClass(cli, dummy_corpse_mgr), dumped_classes);

    // Also grab SGInventoryCommonData + SGCharacterHealth/Death components from LocalPawn->OwnedComponents or GUObjectArray!
    // Check SGInventoryCommonData on sample_inv_actor (+0x920 from BP_ContainerBase_C!)
    if (IsValidPtr(sample_inv_actor)) {
        for (uint32_t off : {0x920U, 0x928U, 0x938U, 0x948U}) {
            uint64_t sub = 0;
            if (cli.Read<uint64_t>(sample_inv_actor + off, sub) && IsValidPtr(sub)) {
                DumpClassHierarchy(log, cli, names, GetUObjectClass(cli, sub), dumped_classes);
            }
        }
    }

    // =========================================================================
    // [5] Live Skeleton Calibration on BOTH LocalPawn AND 3P Enemy/AI Pawn!
    // =========================================================================
    log.Printf("\n========================================================================\n");
    log.Printf("[5] LIVE SKELETON CALIBRATION (FPP LocalPawn + 3P Enemy/AI Pawn)\n");
    InspectMeshSkeleton(log, cli, "LocalPawn", local_pawn, local_mesh);
    InspectMeshSkeleton(log, cli, "3P_Enemy_AI", sample_enemy_pawn, sample_enemy_mesh);

    log.Printf("\n========================================================================\n");
    log.Printf("  Raid SDK & Loot Dump v1.4 Complete -> %s\n", out_path.c_str());
    log.Printf("  BYTE Engineering — https://discord.gg/xbyte\n");
    log.Printf("========================================================================\n");
    return 0;
}

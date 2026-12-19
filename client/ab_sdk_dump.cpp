// BYTE Engineering — Arena Breakout Global (1.0.516.516) UE4 Reflection & Skeleton Dumper v1.3
// Strictly 100% READ-ONLY (BYTE_IOC_INFO / BYTE_IOC_READ / BYTE_IOC_BATCH_READ only).
// Uses locked FNamePool (0x10E233C8) + GUObjectArray (0x10E43330) + GWorld (0x1108BCB8).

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

struct MapSeg {
    uint64_t start = 0;
    uint64_t end = 0;
    uint64_t off = 0;
    std::string perms;
    std::string path;
    bool IsExec() const { return perms.size() >= 3 && perms[2] == 'x'; }
};

static bool ResolveRealLibUE4Base(int32_t pid, uint64_t& out_base, uint64_t& out_end) {
    out_base = 0;
    out_end = 0;
    char pbuf[64];
    std::snprintf(pbuf, sizeof(pbuf), "/proc/%d/maps", pid);
    std::ifstream f(pbuf);
    if (!f.is_open()) return false;

    std::vector<MapSeg> segs;
    std::string line;
    while (std::getline(f, line)) {
        if (line.find("libUE4.so") == std::string::npos) continue;
        std::istringstream iss(line);
        std::string rng, perms, off_s, dev, ino;
        if (!(iss >> rng >> perms >> off_s >> dev >> ino)) continue;
        const size_t dash = rng.find('-');
        if (dash == std::string::npos) continue;
        MapSeg s{};
        s.start = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
        s.end   = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
        s.off   = std::strtoull(off_s.c_str(), nullptr, 16);
        s.perms = perms;
        segs.push_back(s);
    }
    if (segs.empty()) return false;

    // Group clusters separated by >64 MB or repeated file_off==0 non-exec decoy blocks
    std::vector<std::vector<size_t>> clusters;
    for (size_t i = 0; i < segs.size(); ++i) {
        bool start_new = clusters.empty();
        if (!start_new) {
            const auto& prev = segs[clusters.back().back()];
            const uint64_t gap = (segs[i].start >= prev.end) ? (segs[i].start - prev.end) : UINT64_MAX;
            if (gap > (64ULL * 1024ULL * 1024ULL)) start_new = true;
            else if (segs[i].off == 0 && prev.off == 0 && !prev.IsExec() && (prev.end - prev.start) >= (16ULL << 20)) start_new = true;
        }
        if (start_new) clusters.emplace_back();
        clusters.back().push_back(i);
    }

    uint64_t best_span = 0;
    for (const auto& cl : clusters) {
        bool has_exec = false;
        for (size_t idx : cl) if (segs[idx].IsExec()) has_exec = true;
        if (!has_exec) continue;
        const uint64_t b = segs[cl.front()].start;
        const uint64_t e = segs[cl.back()].end;
        if (e - b > best_span) {
            best_span = e - b;
            out_base = b;
            out_end  = e;
        }
    }
    return out_base != 0;
}

static inline bool IsValidPtr(uint64_t raw) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL;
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
        if (blk > cur_block_ + 16U || blk >= 8192U) return "";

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

struct ReflectionLayout {
    bool calibrated        = false;
    bool is_ffield         = true;  // true = UE4.25+ FField/FProperty, false = legacy UProperty
    uint32_t super_off     = 0x40;
    uint32_t child_prop_off= 0x50;
    uint32_t prop_next_off = 0x20;
    uint32_t prop_name_off = 0x28;
    uint32_t prop_cls_off  = 0x08;  // FField::ClassPrivate (FFieldClass* -> +0x00 FName)
    uint32_t prop_off_off  = 0x4C;  // FProperty::Offset_Internal (i32)
    uint32_t prop_size_off = 0x3C;  // FProperty::ElementSize (i32)
};

struct PropInfo {
    std::string name;
    std::string type;
    uint32_t offset = 0;
    uint32_t size   = 0;
};

static std::string ReadFieldTypeName(const byte_mem::Client& cli, PlainFNameReader& names,
                                     uint64_t prop_ptr, const ReflectionLayout& ly) {
    uint64_t cls_ptr = 0;
    if (!cli.Read<uint64_t>(prop_ptr + ly.prop_cls_off, cls_ptr) || !IsValidPtr(cls_ptr)) return "";
    cls_ptr = byte_mem::Client::UntagUserPtr(cls_ptr);
    uint32_t fidx = 0;
    if (ly.is_ffield) {
        // FFieldClass::Name is at +0x00
        if (cli.Read<uint32_t>(cls_ptr, fidx)) {
            std::string s = names.Get(fidx);
            if (!s.empty() && s != "None") return s;
        }
    } else {
        // UObject::ClassPrivate -> NamePrivate at +0x18
        if (cli.Read<uint32_t>(cls_ptr + ab::kUObjectNamePrivate, fidx)) {
            return names.Get(fidx);
        }
    }
    return "";
}

static void DumpRawFFieldSample(DualLog& log, const byte_mem::Client& cli,
                                PlainFNameReader& names, uint64_t ffield_ptr, const char* tag) {
    if (!IsValidPtr(ffield_ptr)) return;
    ffield_ptr = byte_mem::Client::UntagUserPtr(ffield_ptr);
    uint8_t raw[0x80] = {};
    if (!cli.ReadRaw(ffield_ptr, raw, sizeof(raw))) {
        log.Printf("  [%s] Failed reading FField @ 0x%016llx\n", tag, static_cast<unsigned long long>(ffield_ptr));
        return;
    }
    log.Printf("  [%s] Raw FField @ 0x%016llx (+0x00..+0x78):\n", tag, static_cast<unsigned long long>(ffield_ptr));
    for (size_t off = 0; off < sizeof(raw); off += 8) {
        uint64_t q = 0;
        uint32_t d0 = 0, d1 = 0;
        std::memcpy(&q,  raw + off, 8);
        std::memcpy(&d0, raw + off, 4);
        std::memcpy(&d1, raw + off + 4, 4);
        std::string n0 = (d0 > 0 && d0 < 0x2000000U) ? names.Get(d0) : "";
        std::string n1 = (d1 > 0 && d1 < 0x2000000U) ? names.Get(d1) : "";
        log.Printf("    +0x%02zX: 0x%016llx (u32: 0x%04X '%s' | 0x%04X '%s')\n",
                   off, static_cast<unsigned long long>(q),
                   d0, n0.c_str(), d1, n1.c_str());
    }
}

static bool CalibrateLayoutOnClass(const byte_mem::Client& cli,
                                   PlainFNameReader& names,
                                   uint64_t cls_actor,
                                   uint64_t cls_pc,
                                   ReflectionLayout& out,
                                   DualLog* log = nullptr) {
    // 1. Detect UStruct::SuperStruct offset (verified +0x40 on Actor -> Object in ab_sdk_dump.txt!)
    for (uint32_t soff : {0x40U, 0x30U, 0x38U, 0x48U, 0x28U}) {
        uint64_t sup = 0;
        if (!cli.Read<uint64_t>(cls_actor + soff, sup) || !IsValidPtr(sup)) continue;
        sup = byte_mem::Client::UntagUserPtr(sup);
        uint32_t fidx = 0;
        if (cli.Read<uint32_t>(sup + ab::kUObjectNamePrivate, fidx) && names.Get(fidx) == "Object") {
            out.super_off = soff;
            break;
        }
    }

    // 2. Scan UStruct::ChildProperties (+0x50 verified!) & PropertyLink (+0x70) for FField / UProperty layout
    for (uint32_t cpoff : {0x50U, 0x70U, 0x48U, 0x58U, 0x60U}) {
        uint64_t head = 0;
        if (!cli.Read<uint64_t>(cls_actor + cpoff, head) || !IsValidPtr(head)) continue;
        head = byte_mem::Client::UntagUserPtr(head);

        for (uint32_t next_off : {0x20U, 0x18U, 0x28U, 0x10U, 0x30U, 0x38U, 0x50U}) {
            for (uint32_t name_off : {0x28U, 0x20U, 0x30U, 0x18U, 0x38U}) {
                if (name_off == next_off) continue;
                uint64_t cur = head;
                int steps = 0;
                uint64_t root_prop = 0;
                std::set<uint64_t> visited;

                while (IsValidPtr(cur) && steps < 1024 && visited.insert(cur).second) {
                    uint32_t fidx = 0;
                    if (!cli.Read<uint32_t>(cur + name_off, fidx)) break;
                    const std::string nm = names.Get(fidx);
                    if (nm == "RootComponent") {
                        root_prop = cur;
                        break;
                    }
                    uint64_t nxt = 0;
                    if (!cli.Read<uint64_t>(cur + next_off, nxt)) break;
                    cur = byte_mem::Client::UntagUserPtr(nxt);
                    steps++;
                }
                if (root_prop == 0ULL) continue;

                uint8_t pbuf[0x80] = {};
                if (!cli.ReadRaw(root_prop, pbuf, sizeof(pbuf))) continue;
                for (uint32_t ooff = 0x30U; ooff <= 0x74U; ooff += 4U) {
                    uint32_t val = 0;
                    std::memcpy(&val, pbuf + ooff, 4);
                    if (val != static_cast<uint32_t>(ab::kActorRootComponent)) continue;

                    uint32_t cls_off = 0x08U;
                    bool is_ff = (name_off != ab::kUObjectNamePrivate);
                    if (is_ff) {
                        for (uint32_t coff : {0x08U, 0x00U}) {
                            uint64_t cp = 0;
                            std::memcpy(&cp, pbuf + coff, 8);
                            if (IsValidPtr(cp)) {
                                uint32_t cfidx = 0;
                                if (cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(cp), cfidx)) {
                                    const std::string cnm = names.Get(cfidx);
                                    if (cnm.find("Property") != std::string::npos) {
                                        cls_off = coff;
                                        break;
                                    }
                                }
                            }
                        }
                    } else {
                        cls_off = 0x10U;
                    }

                    if (log && IsValidPtr(cls_pc)) {
                        uint64_t phead = 0;
                        if (cli.Read<uint64_t>(cls_pc + cpoff, phead)) {
                            uint64_t pcur = byte_mem::Client::UntagUserPtr(phead);
                            int psteps = 0;
                            while (IsValidPtr(pcur) && psteps < 1024) {
                                uint32_t pfidx = 0;
                                if (!cli.Read<uint32_t>(pcur + name_off, pfidx)) break;
                                if (names.Get(pfidx) == "PlayerCameraManager") {
                                    uint32_t pval = 0;
                                    if (cli.Read<uint32_t>(pcur + ooff, pval)) {
                                        log->Printf("  [Cross-Check] PC::PlayerCameraManager offset = +0x%X (live=0x398)\n", pval);
                                    }
                                    break;
                                }
                                uint64_t pnxt = 0;
                                if (!cli.Read<uint64_t>(pcur + next_off, pnxt)) break;
                                pcur = byte_mem::Client::UntagUserPtr(pnxt);
                                psteps++;
                            }
                        }
                    }

                    out.calibrated     = true;
                    out.is_ffield      = is_ff;
                    out.child_prop_off = cpoff;
                    out.prop_next_off  = next_off;
                    out.prop_name_off  = name_off;
                    out.prop_cls_off   = cls_off;
                    out.prop_off_off   = ooff;
                    out.prop_size_off  = (ooff >= 0x10U) ? (ooff - 0x10U) : 0x3CU;
                    return true;
                }
            }
        }
    }
    return false;
}

static std::vector<PropInfo> ReadClassProperties(const byte_mem::Client& cli,
                                                 PlainFNameReader& names,
                                                 uint64_t cls_ptr,
                                                 const ReflectionLayout& ly) {
    std::vector<PropInfo> props;
    if (!ly.calibrated || !IsValidPtr(cls_ptr)) return props;

    uint64_t head = 0;
    if (!cli.Read<uint64_t>(cls_ptr + ly.child_prop_off, head)) return props;
    uint64_t cur = byte_mem::Client::UntagUserPtr(head);

    int steps = 0;
    while (IsValidPtr(cur) && steps < 512) {
        uint8_t buf[0x70] = {};
        if (!cli.ReadRaw(cur, buf, sizeof(buf))) break;

        uint32_t fidx = 0, off_val = 0, sz_val = 0;
        uint64_t nxt = 0;
        std::memcpy(&fidx,    buf + ly.prop_name_off, 4);
        std::memcpy(&off_val, buf + ly.prop_off_off,  4);
        std::memcpy(&sz_val,  buf + ly.prop_size_off, 4);
        std::memcpy(&nxt,     buf + ly.prop_next_off, 8);

        std::string nm = names.Get(fidx);
        if (!nm.empty() && nm != "None" && off_val < 0x10000U) {
            PropInfo pi{};
            pi.name   = std::move(nm);
            pi.type   = ReadFieldTypeName(cli, names, cur, ly);
            pi.offset = off_val;
            pi.size   = (sz_val <= 0x4000U) ? sz_val : 0U;
            props.push_back(std::move(pi));
        }

        cur = byte_mem::Client::UntagUserPtr(nxt);
        steps++;
    }

    std::sort(props.begin(), props.end(), [](const auto& a, const auto& b) {
        return a.offset < b.offset;
    });
    return props;
}

static bool IsInterestingClass(const std::string& name) {
    static const char* kExact[] = {
        "World", "Level", "GameInstance", "LocalPlayer",
        "Actor", "Pawn", "Character", "PlayerController",
        "PlayerCameraManager", "PlayerState", "GameStateBase",
        "SceneComponent", "PrimitiveComponent", "MeshComponent",
        "SkinnedMeshComponent", "SkeletalMeshComponent", "CapsuleComponent",
        "CharacterMovementComponent"
    };
    for (const char* e : kExact) {
        if (name == e) return true;
    }

    static const char* kSub[] = {
        "SGCharacter", "UamCharacter", "RangeCharacter", "UamRange",
        "SGHealth", "HealthComp", "HealthComponent", "DamageComp", "DeathComp",
        "SGPlayerState", "UamPlayerState", "TeamInfo", "UamTeam",
        "SGAI", "AICharacter", "BotCharacter", "NPCCharacter",
        "ContainerBase", "Loot", "ItemBase", "InventoryItem", "PickUp",
        "DeadBody", "DeathBox", "Corpse", "SGWeapon", "UamWeapon",
        "UamPlayerCameraManager", "SkeletalMeshComponentBudgeted"
    };
    for (const char* s : kSub) {
        if (name.find(s) != std::string::npos) return true;
    }
    return false;
}

static void MonitorGWorldStability(DualLog& log, const byte_mem::Client& cli, uint64_t ue4_base) {
    log.Printf("\n========================================================================\n");
    log.Printf("[GWORLD SLOT STABILITY MONITOR] Polling RVA 0x%llx (40 samples @ 50ms = 2.0s)\n",
               static_cast<unsigned long long>(ab::kRvaGWorld));
    int ok_valid = 0, ok_zero = 0, ok_other = 0, efault_cnt = 0;
    uint64_t sample_valid = 0, sample_other = 0;
    for (int i = 0; i < 40; ++i) {
        uint64_t val = 0;
        if (!cli.Read<uint64_t>(ue4_base + ab::kRvaGWorld, val)) {
            efault_cnt++;
        } else if (val == 0ULL) {
            ok_zero++;
        } else if (IsValidPtr(val)) {
            ok_valid++;
            sample_valid = byte_mem::Client::UntagUserPtr(val);
        } else {
            ok_other++;
            sample_other = val;
        }
        usleep(50000);
    }
    log.Printf("  Results: valid_ptr=%d/40 (0x%016llx) | zero=%d/40 | other=%d/40 (0x%016llx) | EFAULT=%d/40\n",
               ok_valid, static_cast<unsigned long long>(sample_valid),
               ok_zero, ok_other, static_cast<unsigned long long>(sample_other), efault_cnt);
}

static void InspectLiveMeshForSkeleton(DualLog& log,
                                       const byte_mem::Client& cli,
                                       uint64_t ue4_base,
                                       uint64_t fallback_world) {
    uint64_t gworld = 0, gi = 0, lp_arr = 0, lp0 = 0, pc = 0, pawn = 0, mesh = 0, root = 0;
    if (cli.Read<uint64_t>(ue4_base + ab::kRvaGWorld, gworld) && IsValidPtr(gworld)) {
        gworld = byte_mem::Client::UntagUserPtr(gworld);
    } else if (IsValidPtr(fallback_world)) {
        gworld = byte_mem::Client::UntagUserPtr(fallback_world);
        log.Printf("\n[INFO] GWorld .bss slot was unavailable; using live UWorld* from GUObjectArray: 0x%016llx\n",
                   static_cast<unsigned long long>(gworld));
    } else {
        log.Printf("\n[WARN] Could not resolve live UWorld* for skeleton calibration.\n");
        return;
    }
    if (!cli.Read<uint64_t>(gworld + ab::kWorldOwningGameInst, gi) || !IsValidPtr(gi)) return;
    gi = byte_mem::Client::UntagUserPtr(gi);
    if (!cli.Read<uint64_t>(gi + ab::kGameInstLocalPlayers, lp_arr) || !IsValidPtr(lp_arr)) return;
    lp_arr = byte_mem::Client::UntagUserPtr(lp_arr);
    if (!cli.Read<uint64_t>(lp_arr, lp0) || !IsValidPtr(lp0)) return;
    lp0 = byte_mem::Client::UntagUserPtr(lp0);
    if (!cli.Read<uint64_t>(lp0 + ab::kLocalPlayerController, pc) || !IsValidPtr(pc)) return;
    pc = byte_mem::Client::UntagUserPtr(pc);
    if (!cli.Read<uint64_t>(pc + ab::kControllerAckPawn, pawn) || !IsValidPtr(pawn)) return;
    pawn = byte_mem::Client::UntagUserPtr(pawn);
    if (!cli.Read<uint64_t>(pawn + ab::kCharacterMesh, mesh) || !IsValidPtr(mesh)) return;
    mesh = byte_mem::Client::UntagUserPtr(mesh);

    float ref_pos[3] = {};
    bool has_ref = false;
    if (cli.Read<uint64_t>(pawn + ab::kActorRootComponent, root) && IsValidPtr(root)) {
        root = byte_mem::Client::UntagUserPtr(root);
        if (cli.ReadRaw(root + ab::kSceneRelLocation, ref_pos, sizeof(ref_pos))) {
            has_ref = std::isfinite(ref_pos[0]) && (std::fabs(ref_pos[0]) + std::fabs(ref_pos[1]) > 1.0f);
        }
    }

    log.Printf("\n========================================================================\n");
    log.Printf("[LIVE SKELETON CALIBRATION] LocalPawn=0x%016llx Mesh=0x%016llx\n",
               static_cast<unsigned long long>(pawn), static_cast<unsigned long long>(mesh));
    if (has_ref) {
        log.Printf("  Reference RootComp+0x154 = (%.1f, %.1f, %.1f)\n", ref_pos[0], ref_pos[1], ref_pos[2]);
    }

    std::vector<uint8_t> mbuf(0xA00, 0U);
    cli.ReadRaw(mesh, mbuf.data(), static_cast<uint32_t>(mbuf.size()));

    // 1. Scan for ComponentToWorld (FTransform: 16B Quat, 16B Translation matching ref_pos, 16B Scale~(1,1,1))
    log.Printf("  [ComponentToWorld FTransform Candidates (+0x100..+0x400)]\n");
    for (size_t off = 0x100; off + 0x30 <= 0x400; off += 0x10) {
        float f[12] = {};
        std::memcpy(f, mbuf.data() + off, sizeof(f));
        const float qn = f[0]*f[0] + f[1]*f[1] + f[2]*f[2] + f[3]*f[3];
        if (!std::isfinite(qn) || std::fabs(qn - 1.0f) > 0.05f) continue;
        if (!std::isfinite(f[4]) || !std::isfinite(f[5]) || !std::isfinite(f[6])) continue;
        if (std::fabs(f[8] - 1.0f) > 0.2f || std::fabs(f[9] - 1.0f) > 0.2f || std::fabs(f[10] - 1.0f) > 0.2f) continue;
        if (has_ref) {
            const float dxy = std::hypot(f[4] - ref_pos[0], f[5] - ref_pos[1]);
            if (dxy > 200.0f) continue;
        }
        log.Printf("    Mesh+0x%03zX: Quat=(%.3f,%.3f,%.3f,%.3f) Trans=(%.1f,%.1f,%.1f) Scale=(%.2f,%.2f,%.2f)\n",
                   off, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[8], f[9], f[10]);
    }

    // 2. Scan for CachedComponentSpaceTransforms / BoneArray TArray<FTransform> (+0x400..+0x980)
    log.Printf("  [BoneArray TArray<FTransform> Candidates (+0x400..+0x980)]\n");
    for (size_t off = 0x400; off + 16 <= mbuf.size(); off += 8) {
        uint64_t data = 0;
        int32_t cnt = 0, mx = 0;
        std::memcpy(&data, mbuf.data() + off, 8);
        std::memcpy(&cnt,  mbuf.data() + off + 8, 4);
        std::memcpy(&mx,   mbuf.data() + off + 12, 4);
        if (!IsValidPtr(data) || cnt < 30 || cnt > 400 || mx < cnt || mx > 1024) continue;
        data = byte_mem::Client::UntagUserPtr(data);

        // Check first 4 FTransforms (48 bytes each) for valid unit quaternions & unit scales
        float bones[4 * 12] = {};
        if (!cli.ReadRaw(data, bones, sizeof(bones))) continue;
        int good = 0;
        for (int b = 0; b < 4; ++b) {
            const float* q = bones + b * 12;
            const float qn = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
            const bool sc_ok = std::fabs(q[8] - 1.0f) < 0.25f && std::fabs(q[9] - 1.0f) < 0.25f && std::fabs(q[10] - 1.0f) < 0.25f;
            const bool tr_ok = std::isfinite(q[4]) && std::isfinite(q[5]) && std::isfinite(q[6]) &&
                               (std::fabs(q[4]) + std::fabs(q[5]) + std::fabs(q[6]) < 5000.0f);
            if (std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.08f && sc_ok && tr_ok) good++;
        }
        if (good >= 3) {
            log.Printf("    Mesh+0x%03zX: Data=0x%016llx Count=%d Max=%d  Bone0=(%.1f,%.1f,%.1f) Bone1=(%.1f,%.1f,%.1f)\n",
                       off, static_cast<unsigned long long>(data), cnt, mx,
                       bones[4], bones[5], bones[6], bones[16], bones[17], bones[18]);
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    std::string dev_path = "/dev/diag_ipc0";
    std::string out_path = "/data/local/tmp/ab_sdk_dump.txt";
    bool dump_all_uam = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dev") == 0 && i + 1 < argc) dev_path = argv[++i];
        else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_path = argv[++i];
        else if (std::strcmp(argv[i], "--all") == 0) dump_all_uam = true;
    }

    DualLog log;
    log.Open(out_path);

    log.Printf("========================================================================\n");
    log.Printf("  BYTE Engineering — Arena Breakout Global UE4 Reflection Dumper v1.3\n");
    log.Printf("  Mode: 100%% READ-ONLY (Zero Memory Writes, Zero .text Patches)\n");
    log.Printf("========================================================================\n");

    byte_mem::Client cli;
    if (!cli.Open(dev_path) && !cli.Open(BYTE_DEV_PATH)) {
        log.Printf("[ERROR] Cannot open %s\n", dev_path.c_str());
        return 1;
    }

    const int32_t pid = byte_mem::Client::FindPidByPackage(ab::kTargetPackage);
    if (pid <= 0) {
        log.Printf("[ERROR] %s not running. Enter Shooting Range first!\n", ab::kTargetPackage);
        return 1;
    }
    cli.SetTargetPid(pid);

    uint64_t ue4_base = 0, ue4_end = 0;
    if (!ResolveRealLibUE4Base(pid, ue4_base, ue4_end)) {
        log.Printf("[ERROR] Failed to resolve real libUE4.so cluster\n");
        return 1;
    }
    log.Printf("PID=%d | REAL libUE4.so=0x%016llx\n", pid, static_cast<unsigned long long>(ue4_base));

    PlainFNameReader names;
    names.Init(&cli, ue4_base);
    log.Printf("FName[0]='%s' FName[3]='%s' (Plaintext Verified)\n",
               names.Get(0).c_str(), names.Get(3).c_str());

    // Read GUObjectArray header
    uint64_t objs_ptr = 0;
    int32_t max_el = 0, num_el = 0, max_ch = 0, num_ch = 0;
    uint8_t gobj_hdr[32] = {};
    if (!cli.ReadRaw(ue4_base + ab::kRvaGUObjectArrayObjs, gobj_hdr, sizeof(gobj_hdr))) {
        log.Printf("[ERROR] Failed to read GUObjectArray @ RVA 0x%llx\n",
                   static_cast<unsigned long long>(ab::kRvaGUObjectArrayObjs));
        return 1;
    }
    std::memcpy(&objs_ptr, gobj_hdr + 0,  8);
    std::memcpy(&max_el,   gobj_hdr + 16, 4);
    std::memcpy(&num_el,   gobj_hdr + 20, 4);
    std::memcpy(&max_ch,   gobj_hdr + 24, 4);
    std::memcpy(&num_ch,   gobj_hdr + 28, 4);
    objs_ptr = byte_mem::Client::UntagUserPtr(objs_ptr);

    if (!IsValidPtr(objs_ptr) || num_el <= 0 || num_el > 2000000 || num_ch <= 0 || num_ch > 64) {
        log.Printf("[ERROR] Invalid GUObjectArray values: objs=0x%llx num=%d chunks=%d\n",
                   static_cast<unsigned long long>(objs_ptr), num_el, num_ch);
        return 1;
    }
    log.Printf("GUObjectArray: NumElements=%d / %d, NumChunks=%d\n", num_el, max_el, num_ch);

    // Collect all UClass / UScriptStruct objects from GUObjectArray chunks
    std::vector<uint64_t> chunk_ptrs(static_cast<size_t>(num_ch), 0ULL);
    cli.ReadRaw(objs_ptr, chunk_ptrs.data(), static_cast<uint32_t>(chunk_ptrs.size() * 8U));

    std::unordered_map<std::string, uint64_t> class_map;
    std::vector<std::pair<std::string, uint64_t>> target_classes;

    struct ObjMini {
        uint64_t vtbl;
        uint32_t flags;
        int32_t  idx;
        uint64_t cls;
        uint32_t name_idx;
        uint32_t name_num;
    };
    static_assert(sizeof(ObjMini) == 32, "ObjMini");

    std::vector<uint8_t> chunk_buf(ab::kUObjectChunkSize * ab::kUObjectItemStride);
    std::vector<uint64_t> batch_objs;
    std::vector<ObjMini> batch_hdrs(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch_req;

    uint64_t class_uclass_ptr = 0;
    uint64_t struct_uclass_ptr = 0;
    uint64_t bpclass_uclass_ptr = 0;

    uint64_t live_world_fallback = 0;
    uint64_t world_uclass_ptr = 0;
    int total_classes_seen = 0;
    for (int32_t ci = 0; ci < num_ch; ++ci) {
        const uint64_t cptr = byte_mem::Client::UntagUserPtr(chunk_ptrs[static_cast<size_t>(ci)]);
        if (!IsValidPtr(cptr)) continue;
        const int32_t in_chunk = std::min<int32_t>(
            static_cast<int32_t>(ab::kUObjectChunkSize),
            num_el - ci * static_cast<int32_t>(ab::kUObjectChunkSize));
        if (in_chunk <= 0) break;

        // Read chunk in 512 KB slices (under BYTE_MAX_RW_SIZE)
        const size_t bytes_needed = static_cast<size_t>(in_chunk) * ab::kUObjectItemStride;
        for (size_t off = 0; off < bytes_needed; off += 524288U) {
            const uint32_t sz = static_cast<uint32_t>(std::min<size_t>(524288U, bytes_needed - off));
            cli.ReadRaw(cptr + off, chunk_buf.data() + off, sz);
        }

        // Gather valid non-null UObject pointers in this chunk and batch-read their 32B header
        batch_objs.clear();
        for (int32_t i = 0; i < in_chunk; ++i) {
            uint64_t obj = 0;
            std::memcpy(&obj, chunk_buf.data() + static_cast<size_t>(i) * ab::kUObjectItemStride, 8);
            obj = byte_mem::Client::UntagUserPtr(obj);
            if (IsValidPtr(obj)) batch_objs.push_back(obj);
        }

        for (size_t base_i = 0; base_i < batch_objs.size(); base_i += BYTE_MAX_BATCH_OPS) {
            const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, batch_objs.size() - base_i);
            batch_req.clear();
            for (size_t k = 0; k < n; ++k) {
                batch_hdrs[k] = {};
                byte_batch_item it{};
                it.target_addr = batch_objs[base_i + k];
                it.user_buf    = reinterpret_cast<uint64_t>(&batch_hdrs[k]);
                it.size        = sizeof(ObjMini);
                batch_req.push_back(it);
            }
            if (!cli.BatchRead(batch_req)) continue;

            for (size_t k = 0; k < n; ++k) {
                if (batch_req[k].status != 0) continue;
                const uint64_t obj = batch_objs[base_i + k];
                const uint64_t cls = byte_mem::Client::UntagUserPtr(batch_hdrs[k].cls);
                if (!IsValidPtr(cls)) continue;

                bool is_struct_like = (cls == class_uclass_ptr || cls == struct_uclass_ptr || cls == bpclass_uclass_ptr);
                if (!is_struct_like) {
                    uint32_t cls_fidx = 0;
                    if (!cli.Read<uint32_t>(cls + ab::kUObjectNamePrivate, cls_fidx)) continue;
                    const std::string cnm = names.Get(cls_fidx);
                    if (cnm == "Class") { class_uclass_ptr = cls; is_struct_like = true; }
                    else if (cnm == "ScriptStruct") { struct_uclass_ptr = cls; is_struct_like = true; }
                    else if (cnm == "BlueprintGeneratedClass") { bpclass_uclass_ptr = cls; is_struct_like = true; }
                }
                if (!is_struct_like) {
                    if (live_world_fallback == 0ULL && cls == world_uclass_ptr && world_uclass_ptr != 0ULL) {
                        uint64_t test_gi = 0;
                        if (cli.Read<uint64_t>(obj + ab::kWorldOwningGameInst, test_gi) && IsValidPtr(test_gi)) {
                            live_world_fallback = obj;
                        }
                    }
                    continue;
                }

                total_classes_seen++;
                const std::string nm = names.Get(batch_hdrs[k].name_idx);
                if (nm.empty() || nm == "None") continue;

                if (nm == "World") world_uclass_ptr = obj;
                if (nm == "Actor" || nm == "PlayerController" || nm == "SceneComponent" ||
                    nm == "Character" || nm == "PlayerCameraManager") {
                    class_map[nm] = obj;
                }
                if (IsInterestingClass(nm) || (dump_all_uam && (nm.find("Uam") != std::string::npos || nm.find("SG") == 0))) {
                    if (class_map.find(nm) == class_map.end()) {
                        class_map[nm] = obj;
                        target_classes.emplace_back(nm, obj);
                    }
                }
            }
        }
    }

    log.Printf("Scanned %d UClass/UScriptStruct definitions | Matched %zu target classes\n",
               total_classes_seen, target_classes.size());

    // Calibrate reflection layout using ground-truth Actor::RootComponent (+0x158) & PC::PlayerCameraManager (+0x398)
    ReflectionLayout ly{};
    if (!CalibrateLayoutOnClass(cli, names, class_map["Actor"], class_map["PlayerController"], ly, &log)) {
        log.Printf("[ERROR] Auto-calibration failed on Actor=0x%llx PC=0x%llx!\n",
                   static_cast<unsigned long long>(class_map["Actor"]),
                   static_cast<unsigned long long>(class_map["PlayerController"]));
        if (IsValidPtr(class_map["Actor"])) {
            uint64_t cp0 = 0, ch0 = 0;
            cli.Read<uint64_t>(class_map["Actor"] + 0x50ULL, cp0);
            cli.Read<uint64_t>(class_map["Actor"] + 0x48ULL, ch0);
            DumpRawFFieldSample(log, cli, names, cp0, "Actor->ChildProperties(+0x50)[0]");
            DumpRawFFieldSample(log, cli, names, ch0, "Actor->Children(+0x48)[0]");
        }
        MonitorGWorldStability(log, cli, ue4_base);
        InspectLiveMeshForSkeleton(log, cli, ue4_base, live_world_fallback);
        return 0;
    }

    log.Printf("[CALIBRATED] Mode=%s | Super=+0x%X ChildProps=+0x%X Next=+0x%X Name=+0x%X Off=+0x%X Size=+0x%X\n",
               ly.is_ffield ? "FField(UE4.25+)" : "UProperty(UE4.24-)",
               ly.super_off, ly.child_prop_off, ly.prop_next_off, ly.prop_name_off, ly.prop_off_off, ly.prop_size_off);

    std::sort(target_classes.begin(), target_classes.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    for (const auto& kv : target_classes) {
        const auto props = ReadClassProperties(cli, names, kv.second, ly);
        if (props.empty()) continue;

        std::string super_nm;
        uint64_t sup = 0;
        if (cli.Read<uint64_t>(kv.second + ly.super_off, sup) && IsValidPtr(sup)) {
            uint32_t sfidx = 0;
            if (cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(sup) + ab::kUObjectNamePrivate, sfidx)) {
                super_nm = names.Get(sfidx);
            }
        }

        log.Printf("\nclass %s : %s  // @ 0x%016llx (%zu props)\n",
                   kv.first.c_str(), super_nm.empty() ? "None" : super_nm.c_str(),
                   static_cast<unsigned long long>(kv.second), props.size());
        for (const auto& p : props) {
            log.Printf("  +0x%04X  %-22s  %s  (sz=%u)\n",
                       p.offset, p.type.empty() ? "UnknownProp" : p.type.c_str(),
                       p.name.c_str(), p.size);
        }
    }

    MonitorGWorldStability(log, cli, ue4_base);
    // Live Skeleton ComponentToWorld + BoneArray scanner on LocalPawn->CharacterMesh0
    InspectLiveMeshForSkeleton(log, cli, ue4_base, live_world_fallback);

    log.Printf("\n========================================================================\n");
    log.Printf("  SDK Reflection Dump Complete -> %s\n", out_path.c_str());
    log.Printf("  BYTE Engineering — https://discord.gg/xbyte\n");
    log.Printf("========================================================================\n");
    return 0;
}

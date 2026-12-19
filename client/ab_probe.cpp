// BYTE Engineering — Arena Breakout Global (UE4 ARM64) Read-Only Kernel Recon Probe
// Strictly 100% Read-Only (BYTE_IOC_INFO / BYTE_IOC_READ / BYTE_IOC_BATCH_READ only).
// Designed for com.proximabeta.mf.uamo (arm64-v8a) on GKI 6.1 byte_mem.ko v3.3.

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <elf.h>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "byte_mem_client.hpp"

namespace {

// ============================================================================
// Dual Logger (stdout + /data/local/tmp/ab_probe.txt)
// ============================================================================
class DualLog {
public:
    bool Open(const std::string& path) {
        fp_ = std::fopen(path.c_str(), "wb");
        return fp_ != nullptr;
    }
    ~DualLog() {
        if (fp_) std::fclose(fp_);
    }

    void Printf(const char* fmt, ...) {
        char stack_buf[4096];
        va_list ap;
        va_start(ap, fmt);
        int n = std::vsnprintf(stack_buf, sizeof(stack_buf), fmt, ap);
        va_end(ap);

        if (n < 0) return;
        if (static_cast<size_t>(n) < sizeof(stack_buf)) {
            std::fwrite(stack_buf, 1, static_cast<size_t>(n), stdout);
            if (fp_) std::fwrite(stack_buf, 1, static_cast<size_t>(n), fp_);
        } else {
            std::vector<char> dyn(static_cast<size_t>(n) + 1U, '\0');
            va_start(ap, fmt);
            std::vsnprintf(dyn.data(), dyn.size(), fmt, ap);
            va_end(ap);
            std::fwrite(dyn.data(), 1, static_cast<size_t>(n), stdout);
            if (fp_) std::fwrite(dyn.data(), 1, static_cast<size_t>(n), fp_);
        }
        std::fflush(stdout);
        if (fp_) std::fflush(fp_);
    }

private:
    FILE* fp_ = nullptr;
};

// ============================================================================
// /proc/<pid>/maps Parser (Decoy-Safe Real libUE4.so Cluster Resolver)
// ============================================================================
struct MapSegment {
    uint64_t    start = 0;
    uint64_t    end   = 0;
    uint64_t    file_off = 0;
    std::string perms;
    std::string path;

    bool IsReadable() const { return perms.size() >= 1 && perms[0] == 'r'; }
    bool IsWritable() const { return perms.size() >= 2 && perms[1] == 'w'; }
    bool IsExec()     const { return perms.size() >= 3 && perms[2] == 'x'; }
    bool IsPrivate()  const { return perms.size() >= 4 && perms[3] == 'p'; }
    uint64_t Size()   const { return (end > start) ? (end - start) : 0; }
};

struct ModuleCluster {
    uint64_t base         = 0;
    uint64_t file_end     = 0;
    uint64_t bss_end      = 0;
    bool     has_exec     = false;
    uint32_t seg_count    = 0;
    uint32_t rwx_count    = 0;
    std::vector<MapSegment> file_segs;
    std::vector<MapSegment> writable_segs; // file-backed rw-p + adjacent anon .bss
};

static bool PathEndsWithModule(const std::string& path, const std::string& mod_name) {
    if (path.size() < mod_name.size()) return false;
    if (path == mod_name) return true;
    const size_t pos = path.size() - mod_name.size();
    return path[pos - 1] == '/' && path.compare(pos, mod_name.size(), mod_name) == 0;
}

static bool ParseMapsLine(const std::string& line, MapSegment& out) {
    // Format: start-end perms offset dev inode [pathname]
    std::istringstream iss(line);
    std::string range_str, perms_str, off_str, dev_str, inode_str;
    if (!(iss >> range_str >> perms_str >> off_str >> dev_str >> inode_str)) {
        return false;
    }
    const size_t dash = range_str.find('-');
    if (dash == std::string::npos) return false;

    out.start    = std::strtoull(range_str.substr(0, dash).c_str(), nullptr, 16);
    out.end      = std::strtoull(range_str.substr(dash + 1).c_str(), nullptr, 16);
    out.perms    = perms_str;
    out.file_off = std::strtoull(off_str.c_str(), nullptr, 16);

    std::string rest;
    std::getline(iss, rest);
    const size_t first_non_ws = rest.find_first_not_of(" \t\r\n");
    if (first_non_ws != std::string::npos) {
        size_t last_non_ws = rest.find_last_not_of(" \t\r\n");
        out.path = rest.substr(first_non_ws, last_non_ws - first_non_ws + 1);
    } else {
        out.path.clear();
    }
    return out.end > out.start;
}

static std::vector<MapSegment> ReadProcMaps(int32_t pid) {
    std::vector<MapSegment> segs;
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    std::ifstream f(path);
    if (!f.is_open()) return segs;
    std::string line;
    while (std::getline(f, line)) {
        MapSegment seg;
        if (ParseMapsLine(line, seg)) {
            segs.push_back(std::move(seg));
        }
    }
    return segs;
}

static bool IsAnonBssPath(const std::string& p) {
    if (p.empty()) return true;
    if (p == "[anon]") return true;
    if (p.find("[anon:.bss") == 0) return true;
    if (p.find("[anon:") == 0) {
        if (p.find("dalvik") != std::string::npos) return false;
        if (p.find("stack") != std::string::npos) return false;
        if (p.find("scudo") != std::string::npos) return false;
        if (p.find("malloc") != std::string::npos) return false;
        return true;
    }
    return false;
}

static bool RangeCoveredBySegments(const std::vector<MapSegment>& segs, uint64_t start, uint64_t end) {
    for (const auto& s : segs) {
        if (s.start <= start && s.end >= end) return true;
    }
    return false;
}

static void AttachElfPtLoadBss(uint64_t mod_base,
                               const std::vector<Elf64_Phdr>& phdrs,
                               uint32_t page_size,
                               ModuleCluster& mc,
                               DualLog* log = nullptr) {
    const uint64_t pg = (page_size >= 4096U) ? static_cast<uint64_t>(page_size) : 4096ULL;
    const uint64_t mask = pg - 1ULL;

    for (size_t i = 0; i < phdrs.size(); ++i) {
        const auto& ph = phdrs[i];
        if (ph.p_type != PT_LOAD) continue;
        if (ph.p_memsz <= ph.p_filesz) continue;

        const uint64_t file_tail_va = (mod_base + ph.p_vaddr + ph.p_filesz + mask) & ~mask;
        const uint64_t mem_end_va   = (mod_base + ph.p_vaddr + ph.p_memsz  + mask) & ~mask;
        if (mem_end_va <= file_tail_va) continue;
        if ((mem_end_va - file_tail_va) > (128ULL * 1024ULL * 1024ULL)) continue;

        if (!RangeCoveredBySegments(mc.writable_segs, file_tail_va, mem_end_va)) {
            MapSegment bss_seg{};
            bss_seg.start    = file_tail_va;
            bss_seg.end      = mem_end_va;
            bss_seg.file_off = 0;
            bss_seg.perms    = "rw-p";
            bss_seg.path     = "[elf:PT_LOAD.bss]";
            mc.writable_segs.push_back(bss_seg);
            if (mem_end_va > mc.bss_end) mc.bss_end = mem_end_va;
            if (log) {
                log->Printf("  [ELF .bss ATTACHED] PT_LOAD[%zu]: 0x%016llx - 0x%016llx (RVA 0x%08llx..0x%08llx, %.2f MB)\n",
                            i,
                            static_cast<unsigned long long>(file_tail_va),
                            static_cast<unsigned long long>(mem_end_va),
                            static_cast<unsigned long long>(file_tail_va - mod_base),
                            static_cast<unsigned long long>(mem_end_va - mod_base),
                            static_cast<double>(mem_end_va - file_tail_va) / 1048576.0);
            }
        }
    }
}

static bool ResolveRealModuleCluster(const std::vector<MapSegment>& all_maps,
                                     const std::string& mod_name,
                                     ModuleCluster& out_real,
                                     std::vector<ModuleCluster>& out_decoys) {
    out_real = {};
    out_decoys.clear();

    std::vector<size_t> mod_indices;
    for (size_t i = 0; i < all_maps.size(); ++i) {
        if (PathEndsWithModule(all_maps[i].path, mod_name)) {
            mod_indices.push_back(i);
        }
    }
    if (mod_indices.empty()) return false;

    // Group matching segments into clusters (gap > 64 MiB OR repeated file_off == 0 after r--p-only block)
    std::vector<std::vector<size_t>> clusters;
    for (size_t idx : mod_indices) {
        const auto& seg = all_maps[idx];
        bool start_new = clusters.empty();
        if (!start_new) {
            const auto& prev = all_maps[clusters.back().back()];
            const uint64_t gap = (seg.start >= prev.end) ? (seg.start - prev.end) : UINT64_MAX;
            // New full mapping starting at file_off 0 when previous mapping was already >= 16 MiB
            if (gap > (64ULL * 1024ULL * 1024ULL)) {
                start_new = true;
            } else if (seg.file_off == 0 && prev.file_off == 0 && !prev.IsExec() &&
                       prev.Size() >= (16ULL * 1024ULL * 1024ULL)) {
                start_new = true;
            }
        }
        if (start_new) clusters.emplace_back();
        clusters.back().push_back(idx);
    }

    int best_cluster = -1;
    uint64_t best_span = 0;
    std::vector<ModuleCluster> built(clusters.size());

    for (size_t ci = 0; ci < clusters.size(); ++ci) {
        auto& mc = built[ci];
        mc.base = all_maps[clusters[ci].front()].start;
        mc.file_end = all_maps[clusters[ci].back()].end;
        mc.bss_end = mc.file_end;
        mc.seg_count = static_cast<uint32_t>(clusters[ci].size());

        for (size_t idx : clusters[ci]) {
            const auto& seg = all_maps[idx];
            mc.file_segs.push_back(seg);
            if (seg.IsExec()) mc.has_exec = true;
            if (seg.IsWritable() && seg.IsExec()) mc.rwx_count++;
            if (seg.IsReadable() && seg.IsWritable() && !seg.IsExec()) {
                mc.writable_segs.push_back(seg);
            }
        }

        // Attach contiguous anonymous .bss rw-p segments immediately after the last file-backed segment
        if (mc.has_exec) {
            size_t last_idx = clusters[ci].back();
            uint64_t cursor_end = mc.file_end;
            uint64_t anon_added = 0;
            for (size_t k = last_idx + 1; k < all_maps.size(); ++k) {
                const auto& next = all_maps[k];
                if (next.start < cursor_end) break;
                const uint64_t gap = next.start - cursor_end;
                if (gap > (64ULL * 1024ULL)) break;
                if (!next.IsReadable() || !next.IsWritable() || next.IsExec()) break;
                if (!IsAnonBssPath(next.path)) break;
                if (anon_added + next.Size() > (128ULL * 1024ULL * 1024ULL)) break;
                mc.writable_segs.push_back(next);
                cursor_end = next.end;
                mc.bss_end = cursor_end;
                anon_added += next.Size();
            }

            const uint64_t span = mc.file_end - mc.base;
            if (best_cluster < 0 || span > best_span) {
                best_cluster = static_cast<int>(ci);
                best_span = span;
            }
        }
    }

    if (best_cluster < 0) return false;
    out_real = built[static_cast<size_t>(best_cluster)];
    for (size_t ci = 0; ci < built.size(); ++ci) {
        if (static_cast<int>(ci) != best_cluster) {
            out_decoys.push_back(built[ci]);
        }
    }
    return true;
}

// ============================================================================
// Page-Safe Passive Batch Reader (handles demand-zero .bss holes cleanly!)
// ============================================================================
struct MemoryRegionBuf {
    uint64_t start = 0;
    uint64_t size  = 0;
    std::string label;
    std::vector<uint8_t> data;
    std::vector<uint8_t> page_valid; // 1 byte per page
    uint32_t page_size     = 4096;
    uint32_t resident_pages = 0;
    uint32_t total_pages    = 0;
};

static bool ReadRegionPageSafe(const byte_mem::Client& cli,
                               const MapSegment& seg,
                               uint32_t page_size,
                               MemoryRegionBuf& out) {
    out = {};
    out.start = seg.start;
    out.size  = seg.Size();
    out.label = seg.path.empty() ? "[anon:.bss]" : seg.path;
    out.page_size = (page_size >= 4096U) ? page_size : 4096U;
    if (out.size == 0 || out.size > (128ULL * 1024ULL * 1024ULL)) return false;

    out.data.assign(static_cast<size_t>(out.size), 0U);
    out.total_pages = static_cast<uint32_t>((out.size + out.page_size - 1U) / out.page_size);
    out.page_valid.assign(out.total_pages, 0U);

    std::vector<byte_batch_item> batch;
    batch.reserve(BYTE_MAX_BATCH_OPS);

    uint32_t page_idx = 0;
    while (page_idx < out.total_pages) {
        batch.clear();
        const uint32_t batch_start = page_idx;
        const uint32_t batch_count = std::min<uint32_t>(BYTE_MAX_BATCH_OPS, out.total_pages - page_idx);

        for (uint32_t i = 0; i < batch_count; ++i) {
            const uint32_t p = batch_start + i;
            const uint64_t off = static_cast<uint64_t>(p) * out.page_size;
            const uint32_t len = static_cast<uint32_t>(std::min<uint64_t>(out.page_size, out.size - off));
            byte_batch_item item{};
            item.target_addr = out.start + off;
            item.user_buf    = reinterpret_cast<uint64_t>(out.data.data() + off);
            item.size        = len;
            item.status      = 0;
            batch.push_back(item);
        }

        if (cli.BatchRead(batch)) {
            for (uint32_t i = 0; i < batch_count; ++i) {
                if (batch[i].status == 0) {
                    out.page_valid[batch_start + i] = 1U;
                    out.resident_pages++;
                }
            }
        }
        page_idx += batch_count;
    }
    return out.resident_pages > 0;
}

static inline bool IsLikelyHeapPtr(uint64_t raw, uint64_t ue4_base, uint64_t ue4_end) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    if (u < 0x10000000ULL || u >= 0x0001000000000000ULL) return false;
    if ((u & 0x7ULL) != 0ULL) return false;
    // Exclude pointers inside libUE4 itself when looking for heap allocations
    if (u >= ue4_base && u < ue4_end) return false;
    return true;
}

static inline bool IsLikelyUe4Ptr(uint64_t raw, uint64_t ue4_base, uint64_t ue4_end) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= ue4_base && u < ue4_end && (u & 0x7ULL) == 0ULL;
}

static void HexDumpLine(DualLog& log, uint64_t addr, const uint8_t* data, size_t len) {
    for (size_t off = 0; off < len; off += 16) {
        log.Printf("    %016llx: ", static_cast<unsigned long long>(addr + off));
        const size_t n = std::min<size_t>(16, len - off);
        for (size_t i = 0; i < 16; ++i) {
            if (i < n) log.Printf("%02x ", data[off + i]);
            else       log.Printf("   ");
        }
        log.Printf(" |");
        for (size_t i = 0; i < n; ++i) {
            const uint8_t c = data[off + i];
            log.Printf("%c", (c >= 32 && c < 127) ? static_cast<char>(c) : '.');
        }
        log.Printf("|\n");
    }
}

// ============================================================================
// Anchor #1 — UE4.23+ FNamePool (GNames) Discovery & Decoder
// ============================================================================
struct FNamePoolCandidate {
    uint64_t blocks_va        = 0; // VA of Blocks[0]
    uint64_t blocks_rva       = 0;
    uint64_t cur_block_va     = 0; // VA of CurrentBlock
    uint32_t current_block    = 0;
    uint32_t current_cursor   = 0;
    uint64_t block0_ptr       = 0;
    int      score            = 0;
    int      header_size      = 2;
    int      len_shift        = 6; // UE4 default: len = hdr >> 6
    int      stride           = 2; // FNameEntry alignment stride (2 or 4)
    uint8_t  xor_key          = 0; // 0 = plaintext
    bool     plaintext_match  = false;
    bool     xor_match        = false;
    bool     length_seq_match = false;
    std::string mode_desc;
    std::array<uint8_t, 256> block0_sample{};
};

static bool ContainsBytes(const uint8_t* hay, size_t hay_len, const char* needle, size_t* out_pos = nullptr) {
    const size_t nlen = std::strlen(needle);
    if (nlen == 0 || hay_len < nlen) return false;
    for (size_t i = 0; i + nlen <= hay_len; ++i) {
        if (std::memcmp(hay + i, needle, nlen) == 0) {
            if (out_pos) *out_pos = i;
            return true;
        }
    }
    return false;
}

static bool TestLengthSequence(const uint8_t* buf, size_t len, int hdr_size, int shift, int stride) {
    // UE4 Block 0 always starts with:
    //   0: "None" (4)
    //   1: "ByteProperty" (12)
    //   2: "IntProperty" (11)
    //   3: "BoolProperty" (12)
    //   4: "FloatProperty" (13)
    //   5: "ObjectProperty" (14)
    static const int kExpectedLens[6] = {4, 12, 11, 12, 13, 14};
    size_t pos = 0;
    int matched = 0;
    for (int idx = 0; idx < 6; ++idx) {
        if (pos + static_cast<size_t>(hdr_size) > len) return false;
        uint16_t hdr = 0;
        std::memcpy(&hdr, buf + pos, 2);
        const int entry_len = static_cast<int>(hdr >> shift);
        if (entry_len != kExpectedLens[idx]) {
            return matched >= 4;
        }
        matched++;
        size_t adv = static_cast<size_t>(hdr_size + entry_len);
        if (stride > 1) {
            adv = (adv + static_cast<size_t>(stride - 1)) & ~static_cast<size_t>(stride - 1);
        }
        pos += adv;
    }
    return matched == 6;
}

static std::vector<FNamePoolCandidate> ScanFNamePool(
    const byte_mem::Client& cli,
    const std::vector<MemoryRegionBuf>& regions,
    uint64_t ue4_base,
    uint64_t ue4_end) {

    std::vector<FNamePoolCandidate> found;

    for (const auto& reg : regions) {
        if (reg.size < 0x100) continue;
        // Scan 4-byte aligned slots for { CurrentBlock (u32), CurrentByteCursor (u32), [pad], Blocks[0..N] }
        for (size_t off = 0; off + 0x40 <= reg.size; off += 4) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) {
                off = (static_cast<size_t>(page + 1) * reg.page_size) - 4;
                continue;
            }

            uint32_t cur_block = 0;
            uint32_t cur_cursor = 0;
            std::memcpy(&cur_block, reg.data.data() + off, 4);
            std::memcpy(&cur_cursor, reg.data.data() + off + 4, 4);

            // Plausible UE4 FNameEntryAllocator bounds (Shooting Range usually has 20..2000 blocks)
            if (cur_block < 2U || cur_block > 8192U) continue;
            if (cur_cursor == 0U || cur_cursor > 0x80000U) continue;

            // Blocks[0] is 8-byte aligned: usually at off+8 (if off is 8B-aligned) or off+12 (if off is +4 mod 8)
            const size_t blk_delta = ((off & 7U) == 0U) ? 8U : 12U;
            if (off + blk_delta + 24U > reg.size) continue;

            uint64_t b0 = 0, b1 = 0, b2 = 0;
            std::memcpy(&b0, reg.data.data() + off + blk_delta + 0,  8);
            std::memcpy(&b1, reg.data.data() + off + blk_delta + 8,  8);
            std::memcpy(&b2, reg.data.data() + off + blk_delta + 16, 8);

            if (!IsLikelyHeapPtr(b0, ue4_base, ue4_end)) continue;
            if (!IsLikelyHeapPtr(b1, ue4_base, ue4_end)) continue;
            if (cur_block >= 2U && !IsLikelyHeapPtr(b2, ue4_base, ue4_end)) continue;
            if (b0 == b1 || b1 == b2) continue;

            // Check that slot right after CurrentBlock is NULL (if within region)
            const size_t after_off = off + blk_delta + static_cast<size_t>(cur_block + 1U) * 8U;
            if (after_off + 8U <= reg.size) {
                uint64_t after_ptr = 0;
                std::memcpy(&after_ptr, reg.data.data() + after_off, 8);
                if (after_ptr != 0ULL) continue;
            }

            // Read first 256 bytes of Blocks[0]
            std::array<uint8_t, 256> sample{};
            if (!cli.ReadRaw(b0, sample.data(), static_cast<uint32_t>(sample.size()))) continue;

            FNamePoolCandidate cand{};
            cand.cur_block_va   = reg.start + off;
            cand.blocks_va      = reg.start + off + blk_delta;
            cand.blocks_rva     = cand.blocks_va - ue4_base;
            cand.current_block  = cur_block;
            cand.current_cursor = cur_cursor;
            cand.block0_ptr     = b0;
            cand.block0_sample  = sample;

            // 1. Plaintext check ("None" + "ByteProperty" / "IntProperty")
            size_t pos_none = 0;
            if (ContainsBytes(sample.data(), 64, "None", &pos_none)) {
                cand.score += 50;
                cand.header_size = (pos_none == 2 || pos_none == 4) ? static_cast<int>(pos_none) : 2;
                if (ContainsBytes(sample.data(), sample.size(), "ByteProperty") ||
                    ContainsBytes(sample.data(), sample.size(), "IntProperty") ||
                    ContainsBytes(sample.data(), sample.size(), "BoolProperty")) {
                    cand.score += 100;
                    cand.plaintext_match = true;
                    cand.mode_desc = "PLAINTEXT";
                    // Detect exact header bit-shift & stride
                    uint16_t h0 = 0;
                    std::memcpy(&h0, sample.data(), 2);
                    if ((h0 >> 6) == 4)      cand.len_shift = 6;
                    else if ((h0 >> 1) == 4) cand.len_shift = 1;
                    else if ((h0 >> 5) == 4) cand.len_shift = 5;
                    else                     cand.len_shift = 6;

                    size_t pos_bp = 0;
                    if (ContainsBytes(sample.data(), sample.size(), "ByteProperty", &pos_bp)) {
                        const int entry0_total = static_cast<int>(pos_bp) - cand.header_size;
                        if (entry0_total == 6)      cand.stride = 2;
                        else if (entry0_total == 8) cand.stride = 4;
                    }
                }
            }

            // 2. Single-byte XOR check against "None" + "ByteProperty"
            if (!cand.plaintext_match) {
                for (int hdr_sz : {2, 4}) {
                    const uint8_t k = static_cast<uint8_t>(sample[static_cast<size_t>(hdr_sz)] ^ 'N');
                    if (k == 0) continue;
                    if ((sample[static_cast<size_t>(hdr_sz + 1)] ^ k) == 'o' &&
                        (sample[static_cast<size_t>(hdr_sz + 2)] ^ k) == 'n' &&
                        (sample[static_cast<size_t>(hdr_sz + 3)] ^ k) == 'e') {
                        std::array<uint8_t, 256> dec{};
                        for (size_t i = 0; i < sample.size(); ++i) dec[i] = static_cast<uint8_t>(sample[i] ^ k);
                        if (ContainsBytes(dec.data(), dec.size(), "ByteProperty") ||
                            ContainsBytes(dec.data(), dec.size(), "IntProperty")) {
                            cand.score += 140;
                            cand.xor_match   = true;
                            cand.xor_key     = k;
                            cand.header_size = hdr_sz;
                            char desc[64];
                            std::snprintf(desc, sizeof(desc), "SINGLE_BYTE_XOR (key=0x%02X)", k);
                            cand.mode_desc = desc;
                            break;
                        }
                    }
                }
            }

            // 3. Structural FNameEntryHeader length-sequence check (catches rolling/custom ciphers!)
            if (!cand.plaintext_match && !cand.xor_match) {
                for (int hdr_sz : {2, 4}) {
                    for (int sh : {6, 1, 5, 4}) {
                        for (int st : {2, 4}) {
                            if (TestLengthSequence(sample.data(), sample.size(), hdr_sz, sh, st)) {
                                cand.score += 120;
                                cand.length_seq_match = true;
                                cand.header_size = hdr_sz;
                                cand.len_shift   = sh;
                                cand.stride      = st;
                                char desc[96];
                                std::snprintf(desc, sizeof(desc),
                                              "ENCRYPTED_STRINGS (hdr=%dB, len=hdr>>%d, stride=%d)",
                                              hdr_sz, sh, st);
                                cand.mode_desc = desc;
                                break;
                            }
                        }
                        if (cand.length_seq_match) break;
                    }
                    if (cand.length_seq_match) break;
                }
            }

            if (cand.score >= 50) {
                found.push_back(cand);
            }
        }
    }

    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return a.score > b.score;
    });
    return found;
}

class FNameResolver {
public:
    void Init(const byte_mem::Client* cli, const FNamePoolCandidate& pool) {
        cli_ = cli;
        pool_ = pool;
        ready_ = (pool.plaintext_match || pool.xor_match);
        block_cache_.clear();
        name_cache_.clear();
    }

    bool IsReady() const { return ready_; }

    std::string GetName(uint32_t fname_idx) {
        if (!ready_ || !cli_) return "";
        if (fname_idx == 0) return "None";
        auto it = name_cache_.find(fname_idx);
        if (it != name_cache_.end()) return it->second;

        const uint32_t block_idx = fname_idx >> 16;
        const uint32_t offset    = (fname_idx & 0xFFFFU) * static_cast<uint32_t>(pool_.stride);
        if (block_idx > pool_.current_block + 8U || block_idx >= 8192U) return "";

        uint64_t block_ptr = 0;
        auto bit = block_cache_.find(block_idx);
        if (bit != block_cache_.end()) {
            block_ptr = bit->second;
        } else {
            if (!cli_->Read<uint64_t>(pool_.blocks_va + static_cast<uint64_t>(block_idx) * 8ULL, block_ptr)) {
                return "";
            }
            block_ptr = byte_mem::Client::UntagUserPtr(block_ptr);
            if (block_ptr < 0x10000000ULL) return "";
            block_cache_[block_idx] = block_ptr;
        }

        uint8_t entry_buf[136] = {};
        if (!cli_->ReadRaw(block_ptr + offset, entry_buf, sizeof(entry_buf))) return "";

        uint16_t hdr = 0;
        std::memcpy(&hdr, entry_buf, 2);
        const bool is_wide = (hdr & 1U) != 0U;
        const uint32_t len = static_cast<uint32_t>(hdr >> pool_.len_shift);
        if (len == 0 || len > 128U) return "";

        std::string out;
        out.reserve(len);
        const uint8_t* str_bytes = entry_buf + pool_.header_size;
        if (!is_wide) {
            for (uint32_t i = 0; i < len; ++i) {
                char c = static_cast<char>(str_bytes[i] ^ pool_.xor_key);
                if (c < 32 || c >= 127) return "";
                out.push_back(c);
            }
        } else {
            for (uint32_t i = 0; i < len && (i * 2 + 1) < 128U; ++i) {
                uint16_t wc = 0;
                std::memcpy(&wc, str_bytes + i * 2, 2);
                wc ^= pool_.xor_key;
                if (wc >= 32 && wc < 127) out.push_back(static_cast<char>(wc));
            }
        }
        if (name_cache_.size() < 65536U) {
            name_cache_[fname_idx] = out;
        }
        return out;
    }

private:
    const byte_mem::Client* cli_ = nullptr;
    FNamePoolCandidate pool_{};
    bool ready_ = false;
    std::unordered_map<uint32_t, uint64_t> block_cache_;
    std::unordered_map<uint32_t, std::string> name_cache_;
};

// ============================================================================
// Anchor #2 — GUObjectArray (GObjects) Discovery
// ============================================================================
struct GUObjectArrayCandidate {
    uint64_t obj_objects_va  = 0; // VA of ObjObjects (TUObjectArray)
    uint64_t obj_objects_rva = 0;
    uint64_t objects_ptr     = 0; // FUObjectItem**
    uint64_t prealloc_ptr    = 0;
    int32_t  max_elements    = 0;
    int32_t  num_elements    = 0;
    int32_t  max_chunks      = 0;
    int32_t  num_chunks      = 0;
    uint32_t chunk_size      = 65536;
    uint32_t item_stride     = 24; // 16 or 24
    uint64_t chunk0_ptr      = 0;
};

static std::vector<GUObjectArrayCandidate> ScanGUObjectArray(
    const byte_mem::Client& cli,
    const std::vector<MemoryRegionBuf>& regions,
    uint64_t ue4_base,
    uint64_t ue4_end) {

    std::vector<GUObjectArrayCandidate> found;

    for (const auto& reg : regions) {
        if (reg.size < 0x40) continue;
        for (size_t off = 0; off + 32 <= reg.size; off += 8) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) {
                off = (static_cast<size_t>(page + 1) * reg.page_size) - 8;
                continue;
            }

            uint64_t objects_ptr = 0;
            std::memcpy(&objects_ptr, reg.data.data() + off, 8);
            if (!IsLikelyHeapPtr(objects_ptr, ue4_base, ue4_end)) continue;

            // Support Variant A (Objects + PreAllocatedObjects + 4x i32) and Variant B (Objects + 4x i32)
            uint64_t prealloc_ptr = 0;
            int32_t max_el = 0, num_el = 0, max_ch = 0, num_ch = 0;
            uint32_t detected_chunk_sz = 0;

            for (int variant = 0; variant < 2 && detected_chunk_sz == 0; ++variant) {
                const size_t i32_off = (variant == 0) ? 16U : 8U;
                if (off + i32_off + 16U > reg.size) continue;
                uint64_t pa = 0;
                if (variant == 0) {
                    std::memcpy(&pa, reg.data.data() + off + 8, 8);
                    if (pa != 0ULL && !IsLikelyHeapPtr(pa, ue4_base, ue4_end)) continue;
                }
                int32_t me = 0, ne = 0, mc = 0, nc = 0;
                std::memcpy(&me, reg.data.data() + off + i32_off + 0,  4);
                std::memcpy(&ne, reg.data.data() + off + i32_off + 4,  4);
                std::memcpy(&mc, reg.data.data() + off + i32_off + 8,  4);
                std::memcpy(&nc, reg.data.data() + off + i32_off + 12, 4);

                if (me < 16384 || me > 10000000) continue;
                if (ne < 4096 || ne > me) continue;
                if (mc < 1 || mc > 2048) continue;
                if (nc < 1 || nc > mc) continue;

                for (uint32_t csz : {65536U, 16384U, 32768U, 131072U}) {
                    const int32_t exp_mc = static_cast<int32_t>((static_cast<uint64_t>(me) + csz - 1U) / csz);
                    const int32_t exp_nc = static_cast<int32_t>((static_cast<uint64_t>(ne) + csz - 1U) / csz);
                    if (std::abs(mc - exp_mc) <= 1 && std::abs(nc - exp_nc) <= 1) {
                        prealloc_ptr = pa;
                        max_el = me; num_el = ne; max_ch = mc; num_ch = nc;
                        detected_chunk_sz = csz;
                        break;
                    }
                }
            }
            if (detected_chunk_sz == 0) continue;

            // Read chunk pointers Objects[0..min(num_ch, 4)]
            uint64_t chunk_ptrs[4] = {};
            const uint32_t check_n = static_cast<uint32_t>(std::min<int32_t>(num_ch, 4));
            if (!cli.ReadRaw(objects_ptr, chunk_ptrs, check_n * 8U)) continue;
            bool chunks_ok = true;
            for (uint32_t i = 0; i < check_n; ++i) {
                if (!IsLikelyHeapPtr(chunk_ptrs[i], ue4_base, ue4_end)) {
                    chunks_ok = false;
                    break;
                }
            }
            if (!chunks_ok) continue;

            // Detect FUObjectItem stride (16 vs 24 bytes) by inspecting first 192 bytes of chunk0
            uint8_t c0[192] = {};
            if (!cli.ReadRaw(chunk_ptrs[0], c0, sizeof(c0))) continue;

            auto score_stride = [&](uint32_t st) {
                int good = 0;
                for (uint32_t i = 0; i < 6; ++i) {
                    uint64_t obj = 0;
                    std::memcpy(&obj, c0 + i * st, 8);
                    if (IsLikelyHeapPtr(obj, ue4_base, ue4_end)) good++;
                }
                return good;
            };
            const int s24 = score_stride(24);
            const int s16 = score_stride(16);
            if (std::max(s24, s16) < 3) continue;

            GUObjectArrayCandidate c{};
            c.obj_objects_va  = reg.start + off;
            c.obj_objects_rva = c.obj_objects_va - ue4_base;
            c.objects_ptr     = objects_ptr;
            c.prealloc_ptr    = prealloc_ptr;
            c.max_elements    = max_el;
            c.num_elements    = num_el;
            c.max_chunks      = max_ch;
            c.num_chunks      = num_ch;
            c.chunk_size      = detected_chunk_sz;
            c.item_stride     = (s24 >= s16) ? 24U : 16U;
            c.chunk0_ptr      = chunk_ptrs[0];
            found.push_back(c);
        }
    }
    return found;
}

// ============================================================================
// Anchor #3 — GWorld (UWorld*) Discovery & Live Shooting Range Inspector
// ============================================================================
struct GWorldCandidate {
    uint64_t slot_va           = 0;
    uint64_t slot_rva          = 0;
    uint64_t world_ptr         = 0;
    uint64_t vtable_rva        = 0;
    uint32_t name_off          = 0;
    std::string world_name;
    std::string class_name;
    uint32_t level_off         = 0;
    uint64_t level_ptr         = 0;
    uint32_t actors_off        = 0;
    uint64_t actors_data       = 0;
    int32_t  actors_count      = 0;
    int32_t  actors_max        = 0;
    uint32_t game_inst_off     = 0;
    uint64_t game_inst_ptr     = 0;
    uint32_t local_players_off = 0;
    uint64_t local_player_ptr  = 0;
    uint32_t player_ctrl_off   = 0;
    uint64_t player_ctrl_ptr   = 0;
    int      score             = 0;
};

static bool TryResolveUObjectName(const byte_mem::Client& cli,
                                  FNameResolver& names,
                                  uint64_t obj,
                                  std::string& out_name,
                                  std::string& out_class,
                                  uint32_t* out_name_off = nullptr) {
    out_name.clear();
    out_class.clear();
    if (!names.IsReady()) return false;

    uint8_t hdr[0x30] = {};
    if (!cli.ReadRaw(obj, hdr, sizeof(hdr))) return false;

    // Standard UE4 UObject layout:
    //   +0x00 VTable (8)
    //   +0x08 ObjectFlags (4)
    //   +0x0C InternalIndex (4)
    //   +0x10 ClassPrivate (8)
    //   +0x18 NamePrivate (FName: ComparisonIndex u32, Number u32)
    //   +0x20 OuterPrivate (8)
    for (uint32_t noff : {0x18U, 0x1CU, 0x10U}) {
        uint32_t fidx = 0;
        std::memcpy(&fidx, hdr + noff, 4);
        std::string nm = names.GetName(fidx);
        if (!nm.empty() && nm != "None") {
            out_name = nm;
            if (out_name_off) *out_name_off = noff;
            break;
        }
    }

    uint64_t cls = 0;
    std::memcpy(&cls, hdr + 0x10, 8);
    cls = byte_mem::Client::UntagUserPtr(cls);
    if (cls >= 0x10000000ULL && cls < 0x0001000000000000ULL) {
        uint32_t cls_fidx = 0;
        if (cli.Read<uint32_t>(cls + 0x18, cls_fidx)) {
            out_class = names.GetName(cls_fidx);
        }
    }
    return !out_name.empty() || !out_class.empty();
}

static std::vector<GWorldCandidate> ScanGWorld(
    const byte_mem::Client& cli,
    FNameResolver& names,
    const std::vector<MemoryRegionBuf>& regions,
    uint64_t ue4_base,
    uint64_t ue4_file_end,
    uint64_t ue4_total_end) {

    // Collect unique heap pointers in .data/.bss -> list of static VAs pointing to them
    std::unordered_map<uint64_t, std::vector<uint64_t>> ptr_to_slots;
    ptr_to_slots.reserve(65536);

    for (const auto& reg : regions) {
        for (size_t off = 0; off + 8 <= reg.size; off += 8) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) {
                off = (static_cast<size_t>(page + 1) * reg.page_size) - 8;
                continue;
            }
            uint64_t val = 0;
            std::memcpy(&val, reg.data.data() + off, 8);
            if (!IsLikelyHeapPtr(val, ue4_base, ue4_total_end)) continue;
            const uint64_t untagged = byte_mem::Client::UntagUserPtr(val);
            auto& slots = ptr_to_slots[untagged];
            if (slots.size() < 4U) {
                slots.push_back(reg.start + off);
            }
        }
    }

    // Batch-read first 32 bytes of every unique heap pointer to filter for UObjects with libUE4 vtable
    std::vector<uint64_t> unique_ptrs;
    unique_ptrs.reserve(ptr_to_slots.size());
    for (const auto& kv : ptr_to_slots) unique_ptrs.push_back(kv.first);

    struct ObjHdr {
        uint64_t vtable;
        uint32_t flags;
        int32_t  internal_idx;
        uint64_t cls_ptr;
        uint32_t name_idx;
        uint32_t name_num;
    };
    static_assert(sizeof(ObjHdr) == 32, "ObjHdr size");

    std::vector<uint64_t> uobject_ptrs;
    uobject_ptrs.reserve(2048);

    std::vector<ObjHdr> hdr_buf(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch;
    batch.reserve(BYTE_MAX_BATCH_OPS);

    for (size_t idx = 0; idx < unique_ptrs.size(); idx += BYTE_MAX_BATCH_OPS) {
        const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, unique_ptrs.size() - idx);
        batch.clear();
        for (size_t i = 0; i < n; ++i) {
            hdr_buf[i] = {};
            byte_batch_item it{};
            it.target_addr = unique_ptrs[idx + i];
            it.user_buf    = reinterpret_cast<uint64_t>(&hdr_buf[i]);
            it.size        = sizeof(ObjHdr);
            batch.push_back(it);
        }
        if (!cli.BatchRead(batch)) continue;
        for (size_t i = 0; i < n; ++i) {
            if (batch[i].status != 0) continue;
            if (!IsLikelyUe4Ptr(hdr_buf[i].vtable, ue4_base, ue4_file_end)) continue;
            if (!IsLikelyHeapPtr(hdr_buf[i].cls_ptr, ue4_base, ue4_total_end)) continue;
            if (hdr_buf[i].internal_idx < 0 || hdr_buf[i].internal_idx > 10000000) continue;
            uobject_ptrs.push_back(unique_ptrs[idx + i]);
        }
    }

    // Evaluate each UObject candidate for UWorld characteristics
    std::vector<GWorldCandidate> results;
    for (uint64_t w : uobject_ptrs) {
        uint8_t wbuf[0x280] = {};
        if (!cli.ReadRaw(w, wbuf, sizeof(wbuf))) continue;

        GWorldCandidate cand{};
        cand.world_ptr = w;
        cand.slot_va   = ptr_to_slots[w][0];
        cand.slot_rva  = cand.slot_va - ue4_base;
        uint64_t vtbl = 0;
        std::memcpy(&vtbl, wbuf, 8);
        cand.vtable_rva = byte_mem::Client::UntagUserPtr(vtbl) - ue4_base;

        // 1. Check UObject class/name via FNamePool if available
        if (names.IsReady()) {
            TryResolveUObjectName(cli, names, w, cand.world_name, cand.class_name, &cand.name_off);
            if (cand.class_name == "World") {
                cand.score += 200;
            } else if (!cand.class_name.empty() && cand.class_name.find("World") != std::string::npos) {
                cand.score += 100;
            }
        }

        // 2. Check PersistentLevel -> Actors TArray (standard UE4: Level at +0x30, Actors at +0x98/+0xA0)
        for (uint32_t loff : {0x30U, 0x38U, 0x28U, 0x40U}) {
            uint64_t lvl = 0;
            std::memcpy(&lvl, wbuf + loff, 8);
            if (!IsLikelyHeapPtr(lvl, ue4_base, ue4_total_end)) continue;
            lvl = byte_mem::Client::UntagUserPtr(lvl);

            uint8_t lbuf[0x100] = {};
            if (!cli.ReadRaw(lvl, lbuf, sizeof(lbuf))) continue;
            uint64_t lvl_vtbl = 0;
            std::memcpy(&lvl_vtbl, lbuf, 8);
            if (!IsLikelyUe4Ptr(lvl_vtbl, ue4_base, ue4_file_end)) continue;

            std::string lvl_name, lvl_cls;
            if (names.IsReady()) {
                TryResolveUObjectName(cli, names, lvl, lvl_name, lvl_cls);
                if (lvl_cls == "Level") cand.score += 80;
            }

            // Look for TArray<AActor*> inside ULevel (+0x90 .. +0xD0)
            for (uint32_t aoff : {0x98U, 0xA0U, 0xA8U, 0xB0U, 0x90U, 0xB8U}) {
                uint64_t adata = 0;
                int32_t acnt = 0, amax = 0;
                std::memcpy(&adata, lbuf + aoff, 8);
                std::memcpy(&acnt,  lbuf + aoff + 8, 4);
                std::memcpy(&amax,  lbuf + aoff + 12, 4);
                if (!IsLikelyHeapPtr(adata, ue4_base, ue4_total_end)) continue;
                if (acnt < 5 || acnt > 30000 || amax < acnt || amax > 65536) continue;

                uint64_t sample_actors[8] = {};
                const uint32_t sn = static_cast<uint32_t>(std::min<int32_t>(acnt, 8));
                if (!cli.ReadRaw(adata, sample_actors, sn * 8U)) continue;
                int valid_a = 0;
                for (uint32_t k = 0; k < sn; ++k) {
                    if (sample_actors[k] == 0ULL) continue;
                    if (!IsLikelyHeapPtr(sample_actors[k], ue4_base, ue4_total_end)) continue;
                    uint64_t avtbl = 0;
                    if (cli.Read<uint64_t>(sample_actors[k], avtbl) &&
                        IsLikelyUe4Ptr(avtbl, ue4_base, ue4_file_end)) {
                        valid_a++;
                    }
                }
                if (valid_a >= 2) {
                    cand.level_off    = loff;
                    cand.level_ptr    = lvl;
                    cand.actors_off   = aoff;
                    cand.actors_data  = byte_mem::Client::UntagUserPtr(adata);
                    cand.actors_count = acnt;
                    cand.actors_max   = amax;
                    cand.score       += 120 + std::min(valid_a * 10, 60);
                    break;
                }
            }
            if (cand.actors_data != 0ULL) break;
        }

        // 3. Check OwningGameInstance (+0x140 .. +0x250) -> LocalPlayers[0] -> PlayerController
        if (cand.score >= 100) {
            for (uint32_t gioff = 0x140U; gioff <= 0x250U; gioff += 8U) {
                uint64_t gi = 0;
                std::memcpy(&gi, wbuf + gioff, 8);
                if (!IsLikelyHeapPtr(gi, ue4_base, ue4_total_end)) continue;
                gi = byte_mem::Client::UntagUserPtr(gi);

                uint8_t gibuf[0x80] = {};
                if (!cli.ReadRaw(gi, gibuf, sizeof(gibuf))) continue;
                uint64_t gi_vtbl = 0;
                std::memcpy(&gi_vtbl, gibuf, 8);
                if (!IsLikelyUe4Ptr(gi_vtbl, ue4_base, ue4_file_end)) continue;

                for (uint32_t lpoff : {0x38U, 0x40U, 0x30U, 0x48U, 0x50U}) {
                    uint64_t lp_arr = 0;
                    int32_t lp_cnt = 0, lp_max = 0;
                    std::memcpy(&lp_arr, gibuf + lpoff, 8);
                    std::memcpy(&lp_cnt, gibuf + lpoff + 8, 4);
                    std::memcpy(&lp_max, gibuf + lpoff + 12, 4);
                    if (lp_cnt != 1 || lp_max < 1 || lp_max > 16) continue;
                    if (!IsLikelyHeapPtr(lp_arr, ue4_base, ue4_total_end)) continue;

                    uint64_t lp0 = 0;
                    if (!cli.Read<uint64_t>(lp_arr, lp0)) continue;
                    if (!IsLikelyHeapPtr(lp0, ue4_base, ue4_total_end)) continue;
                    lp0 = byte_mem::Client::UntagUserPtr(lp0);

                    uint8_t lpbuf[0x60] = {};
                    if (!cli.ReadRaw(lp0, lpbuf, sizeof(lpbuf))) continue;
                    uint64_t lp_vtbl = 0;
                    std::memcpy(&lp_vtbl, lpbuf, 8);
                    if (!IsLikelyUe4Ptr(lp_vtbl, ue4_base, ue4_file_end)) continue;

                    for (uint32_t pcoff : {0x30U, 0x38U, 0x28U, 0x40U}) {
                        uint64_t pc = 0;
                        std::memcpy(&pc, lpbuf + pcoff, 8);
                        if (!IsLikelyHeapPtr(pc, ue4_base, ue4_total_end)) continue;
                        pc = byte_mem::Client::UntagUserPtr(pc);
                        uint64_t pc_vtbl = 0;
                        if (!cli.Read<uint64_t>(pc, pc_vtbl)) continue;
                        if (!IsLikelyUe4Ptr(pc_vtbl, ue4_base, ue4_file_end)) continue;

                        std::string pc_nm, pc_cls;
                        if (names.IsReady()) {
                            TryResolveUObjectName(cli, names, pc, pc_nm, pc_cls);
                            if (pc_cls.find("Controller") != std::string::npos ||
                                pc_nm.find("Controller") != std::string::npos) {
                                cand.score += 100;
                            }
                        }

                        cand.game_inst_off     = gioff;
                        cand.game_inst_ptr     = gi;
                        cand.local_players_off = lpoff;
                        cand.local_player_ptr  = lp0;
                        cand.player_ctrl_off   = pcoff;
                        cand.player_ctrl_ptr   = pc;
                        cand.score            += 60;
                        break;
                    }
                    if (cand.player_ctrl_ptr != 0ULL) break;
                }
                if (cand.player_ctrl_ptr != 0ULL) break;
            }
        }

        if (cand.class_name == "GameEngine" || cand.class_name == "GameViewportClient" ||
            cand.class_name == "World" || cand.class_name == "WorldProxy") {
            if (cand.score < 120) cand.score = 125;
        }

        if (cand.score >= 120) {
            results.push_back(cand);
        }
    }

    std::sort(results.begin(), results.end(), [](const auto& a, const auto& b) {
        return a.score > b.score;
    });
    return results;
}

static void InspectPlayerControllerAndCamera(DualLog& log,
                                             const byte_mem::Client& cli,
                                             FNameResolver& names,
                                             uint64_t pc_ptr,
                                             uint64_t ue4_base,
                                             uint64_t ue4_file_end,
                                             uint64_t ue4_total_end) {
    if (pc_ptr == 0ULL) return;
    log.Printf("\n  [PlayerController Deep Scan @ 0x%016llx]\n",
               static_cast<unsigned long long>(pc_ptr));

    std::vector<uint8_t> pcbuf(0x600, 0U);
    if (!cli.ReadRaw(pc_ptr, pcbuf.data(), static_cast<uint32_t>(pcbuf.size()))) {
        log.Printf("    Failed to read PlayerController\n");
        return;
    }

    uint64_t cam_mgr = 0;
    uint32_t cam_mgr_off = 0;
    uint64_t ack_pawn = 0;
    uint32_t ack_pawn_off = 0;

    for (uint32_t off = 0x200U; off + 8U <= pcbuf.size(); off += 8U) {
        uint64_t ptr = 0;
        std::memcpy(&ptr, pcbuf.data() + off, 8);
        if (!IsLikelyHeapPtr(ptr, ue4_base, ue4_total_end)) continue;
        ptr = byte_mem::Client::UntagUserPtr(ptr);

        uint64_t vtbl = 0;
        if (!cli.Read<uint64_t>(ptr, vtbl) || !IsLikelyUe4Ptr(vtbl, ue4_base, ue4_file_end)) continue;

        std::string nm, cls;
        if (names.IsReady()) {
            TryResolveUObjectName(cli, names, ptr, nm, cls);
            if (cls.find("CameraManager") != std::string::npos || nm.find("CameraManager") != std::string::npos) {
                log.Printf("    +0x%03X -> 0x%016llx  [CAMERA MGR] Class='%s' Name='%s'\n",
                           off, static_cast<unsigned long long>(ptr), cls.c_str(), nm.c_str());
                if (cam_mgr == 0ULL) { cam_mgr = ptr; cam_mgr_off = off; }
            } else if (cls.find("Character") != std::string::npos || cls.find("Pawn") != std::string::npos ||
                       nm.find("Character") != std::string::npos || nm.find("Pawn") != std::string::npos) {
                log.Printf("    +0x%03X -> 0x%016llx  [PAWN]       Class='%s' Name='%s'\n",
                           off, static_cast<unsigned long long>(ptr), cls.c_str(), nm.c_str());
                if (ack_pawn == 0ULL) { ack_pawn = ptr; ack_pawn_off = off; }
            }
        }
    }

    // If CameraManager found, scan for FMinimalViewInfo { FVector Loc, FRotator Rot, float FOV }
    if (cam_mgr != 0ULL) {
        log.Printf("\n  [PlayerCameraManager POV Scan @ PC+0x%03X -> 0x%016llx]\n",
                   cam_mgr_off, static_cast<unsigned long long>(cam_mgr));
        std::vector<uint8_t> cmbuf(0x2800, 0U);
        // Read in 4KB chunks so partial unmapped tail doesn't fail the whole read
        for (size_t off = 0; off < cmbuf.size(); off += 0x1000) {
            cli.ReadRaw(cam_mgr + off, cmbuf.data() + off, 0x1000);
        }

        int hits = 0;
        for (size_t off = 0x200; off + 0x28 <= cmbuf.size() && hits < 10; off += 4) {
            float f[10] = {};
            std::memcpy(f, cmbuf.data() + off, sizeof(f));
            // FMinimalViewInfo: Location(0,1,2), Rotation Pitch/Yaw/Roll(3,4,5), FOV at +0x18 (idx 6) or +0x1C (idx 7)
            auto finite3 = [](float a, float b, float c) {
                return std::isfinite(a) && std::isfinite(b) && std::isfinite(c);
            };
            if (!finite3(f[0], f[1], f[2]) || !finite3(f[3], f[4], f[5])) continue;
            const float loc_mag = std::fabs(f[0]) + std::fabs(f[1]) + std::fabs(f[2]);
            if (loc_mag < 10.0f || loc_mag > 2000000.0f) continue;
            if (std::fabs(f[3]) > 89.9f || std::fabs(f[4]) > 360.0f || std::fabs(f[5]) > 15.0f) continue;
            if (std::fabs(f[3]) < 0.0001f && std::fabs(f[4]) < 0.0001f) continue;

            for (int fov_idx : {6, 7}) {
                const float fov = f[fov_idx];
                if (std::isfinite(fov) && fov >= 35.0f && fov <= 130.0f) {
                    log.Printf("    POV cand @ +0x%04zX (FOV@+0x%02X): Loc=(%.1f, %.1f, %.1f) Rot=(P=%.2f, Y=%.2f, R=%.2f) FOV=%.1f\n",
                               off, fov_idx * 4, f[0], f[1], f[2], f[3], f[4], f[5], fov);
                    hits++;
                    break;
                }
            }
        }
        if (hits == 0) {
            log.Printf("    No standard float POV found in +0x200..+0x2800 (may use custom CameraCache offset or double/encrypted POV)\n");
        }
    }

    // If AcknowledgedPawn found, inspect its RootComponent + MeshComponent
    if (ack_pawn != 0ULL) {
        log.Printf("\n  [LocalPawn Component Scan @ PC+0x%03X -> 0x%016llx]\n",
                   ack_pawn_off, static_cast<unsigned long long>(ack_pawn));
        std::vector<uint8_t> pbuf(0x600, 0U);
        if (cli.ReadRaw(ack_pawn, pbuf.data(), static_cast<uint32_t>(pbuf.size()))) {
            for (uint32_t off = 0x100U; off + 8U <= pbuf.size(); off += 8U) {
                uint64_t comp = 0;
                std::memcpy(&comp, pbuf.data() + off, 8);
                if (!IsLikelyHeapPtr(comp, ue4_base, ue4_total_end)) continue;
                comp = byte_mem::Client::UntagUserPtr(comp);
                uint64_t vtbl = 0;
                if (!cli.Read<uint64_t>(comp, vtbl) || !IsLikelyUe4Ptr(vtbl, ue4_base, ue4_file_end)) continue;

                std::string nm, cls;
                if (names.IsReady()) {
                    TryResolveUObjectName(cli, names, comp, nm, cls);
                    if (cls.find("SceneComponent") != std::string::npos ||
                        cls.find("CapsuleComponent") != std::string::npos ||
                        cls.find("SkeletalMesh") != std::string::npos ||
                        nm.find("CollisionCylinder") != std::string::npos ||
                        nm.find("CharacterMesh") != std::string::npos) {
                        log.Printf("    Pawn+0x%03X -> 0x%016llx Class='%s' Name='%s'\n",
                                   off, static_cast<unsigned long long>(comp), cls.c_str(), nm.c_str());

                        // Check common RelativeLocation offsets on Root/Capsule component
                        if (cls.find("Capsule") != std::string::npos || cls.find("Scene") != std::string::npos) {
                            uint8_t cbuf[0x240] = {};
                            if (cli.ReadRaw(comp, cbuf, sizeof(cbuf))) {
                                for (uint32_t voff : {0x11CU, 0x120U, 0x128U, 0x130U, 0x150U, 0x160U, 0x170U, 0x1B0U, 0x1C0U}) {
                                    float v[3] = {};
                                    std::memcpy(v, cbuf + voff, sizeof(v));
                                    if (std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2])) {
                                        const float m = std::fabs(v[0]) + std::fabs(v[1]) + std::fabs(v[2]);
                                        if (m > 10.0f && m < 2000000.0f) {
                                            log.Printf("      Comp+0x%03X Vec3=(%.1f, %.1f, %.1f)\n",
                                                       voff, v[0], v[1], v[2]);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

static void InspectWorldActors(DualLog& log,
                               const byte_mem::Client& cli,
                               FNameResolver& names,
                               const GWorldCandidate& w,
                               uint64_t ue4_base,
                               uint64_t ue4_file_end,
                               uint64_t ue4_total_end) {
    if (w.actors_data == 0ULL || w.actors_count <= 0) return;

    const int32_t scan_n = std::min<int32_t>(w.actors_count, 2048);
    std::vector<uint64_t> ptrs(static_cast<size_t>(scan_n), 0ULL);

    // Read actor pointer array in chunks up to 64 KB
    size_t done = 0;
    const size_t total_bytes = ptrs.size() * sizeof(uint64_t);
    while (done < total_bytes) {
        const uint32_t chunk = static_cast<uint32_t>(std::min<size_t>(65536U, total_bytes - done));
        if (!cli.ReadRaw(w.actors_data + done, reinterpret_cast<uint8_t*>(ptrs.data()) + done, chunk)) break;
        done += chunk;
    }

    int valid_actors = 0;
    std::map<std::string, int> class_hist;
    std::vector<std::string> interesting;

    for (uint64_t ap : ptrs) {
        if (!IsLikelyHeapPtr(ap, ue4_base, ue4_total_end)) continue;
        ap = byte_mem::Client::UntagUserPtr(ap);
        uint64_t vtbl = 0;
        if (!cli.Read<uint64_t>(ap, vtbl) || !IsLikelyUe4Ptr(vtbl, ue4_base, ue4_file_end)) continue;
        valid_actors++;

        if (names.IsReady()) {
            std::string nm, cls;
            TryResolveUObjectName(cli, names, ap, nm, cls);
            const std::string key = cls.empty() ? (nm.empty() ? "<unknown>" : nm) : cls;
            class_hist[key]++;

            if (interesting.size() < 25U &&
                (key.find("Character") != std::string::npos ||
                 key.find("Player") != std::string::npos ||
                 key.find("Bot") != std::string::npos ||
                 key.find("AI") != std::string::npos ||
                 key.find("Dummy") != std::string::npos ||
                 key.find("Loot") != std::string::npos ||
                 key.find("Container") != std::string::npos ||
                 key.find("PickUp") != std::string::npos ||
                 key.find("Item") != std::string::npos)) {
                char line[256];
                std::snprintf(line, sizeof(line), "0x%016llx  Class='%s'  Name='%s'",
                              static_cast<unsigned long long>(ap), cls.c_str(), nm.c_str());
                interesting.emplace_back(line);
            }
        }
    }

    log.Printf("  [Actors Table Summary] total=%d scanned=%d valid_uobjects=%d unique_classes=%zu\n",
               w.actors_count, scan_n, valid_actors, class_hist.size());

    // Print top 40 most frequent actor classes
    std::vector<std::pair<std::string, int>> sorted_hist(class_hist.begin(), class_hist.end());
    std::sort(sorted_hist.begin(), sorted_hist.end(),
              [](const auto& a, const auto& b) { return a.second > b.second; });
    const size_t top_n = std::min<size_t>(sorted_hist.size(), 40U);
    for (size_t i = 0; i < top_n; ++i) {
        log.Printf("    %4dx  %s\n", sorted_hist[i].second, sorted_hist[i].first.c_str());
    }

    if (!interesting.empty()) {
        log.Printf("  [Sample Character / AI / Loot Actors]\n");
        for (const auto& s : interesting) {
            log.Printf("    %s\n", s.c_str());
        }
    }
}

static void DumpUWorldPointers(DualLog& log,
                               const byte_mem::Client& cli,
                               FNameResolver& names,
                               uint64_t world_ptr,
                               uint64_t ue4_base,
                               uint64_t ue4_file_end,
                               uint64_t ue4_total_end) {
    if (!names.IsReady() || world_ptr == 0ULL) return;
    uint8_t wbuf[0x280] = {};
    if (!cli.ReadRaw(world_ptr, wbuf, sizeof(wbuf))) return;

    log.Printf("  [UWorld Embedded UObject Pointers (+0x028..+0x278)]\n");
    int printed = 0;
    for (uint32_t off = 0x28U; off + 8U <= sizeof(wbuf) && printed < 24; off += 8U) {
        uint64_t p = 0;
        std::memcpy(&p, wbuf + off, 8);
        if (!IsLikelyHeapPtr(p, ue4_base, ue4_total_end)) continue;
        p = byte_mem::Client::UntagUserPtr(p);
        uint64_t vtbl = 0;
        if (!cli.Read<uint64_t>(p, vtbl) || !IsLikelyUe4Ptr(vtbl, ue4_base, ue4_file_end)) continue;
        std::string nm, cls;
        TryResolveUObjectName(cli, names, p, nm, cls);
        if (!cls.empty() || !nm.empty()) {
            log.Printf("    UWorld+0x%03X -> 0x%016llx  Class='%s'  Name='%s'\n",
                       off, static_cast<unsigned long long>(p), cls.c_str(), nm.c_str());
            printed++;
        }
    }
}


} // namespace

int main(int argc, char** argv) {
    std::string dev_path = "/dev/diag_ipc0";
    std::string pkg_name = "com.proximabeta.mf.uamo";
    std::string out_path = "/data/local/tmp/ab_probe.txt";
    bool dev_explicit = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dev") == 0 && i + 1 < argc) {
            dev_path = argv[++i];
            dev_explicit = true;
        } else if (std::strcmp(argv[i], "--pkg") == 0 && i + 1 < argc) {
            pkg_name = argv[++i];
        } else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            std::printf("Usage: %s [--dev /dev/diag_ipc0] [--pkg com.proximabeta.mf.uamo] [--out /data/local/tmp/ab_probe.txt]\n",
                        argv[0]);
            return 0;
        }
    }

    DualLog log;
    log.Open(out_path);

    log.Printf("========================================================================\n");
    log.Printf("  BYTE Engineering — Arena Breakout Global (UE4) Read-Only Kernel Recon Probe v1.1\n");
    log.Printf("  Mode: 100%% READ-ONLY (Zero Memory Writes, Zero .text Patches)\n");
    log.Printf("========================================================================\n");
    log.Printf("Target Package : %s\n", pkg_name.c_str());
    log.Printf("Output Dump    : %s\n", out_path.c_str());

    // 1. Open kernel driver
    byte_mem::Client cli;
    if (!cli.Open(dev_path)) {
        if (!dev_explicit && cli.Open(BYTE_DEV_PATH)) {
            dev_path = BYTE_DEV_PATH;
        } else {
            log.Printf("[ERROR] Failed to open %s (errno=%d: %s). Run as root after loading byte_mem.ko.\n",
                       dev_path.c_str(), errno, std::strerror(errno));
            return 1;
        }
    }

    byte_info_req info{};
    if (!cli.GetInfo(info)) {
        log.Printf("[ERROR] BYTE_IOC_INFO failed on %s (errno=%d: %s)\n",
                   dev_path.c_str(), errno, std::strerror(errno));
        return 1;
    }
    log.Printf("Driver Node    : %s (API=0x%08X, PageSize=%u, KCFI=%u, Flags=0x%X)\n",
               dev_path.c_str(), info.api_version, info.page_size, info.kcfi_enabled, info.flags);

    // 2. Find target PID
    const int32_t pid = byte_mem::Client::FindPidByPackage(pkg_name.c_str());
    if (pid <= 0) {
        log.Printf("[ERROR] Process '%s' not found. Launch Arena Breakout into Shooting Range first!\n",
                   pkg_name.c_str());
        return 1;
    }
    cli.SetTargetPid(pid);
    log.Printf("Target PID     : %d\n", pid);

    // 3. Parse /proc/<pid>/maps and bypass ACE decoy mappings
    const auto all_maps = ReadProcMaps(pid);
    if (all_maps.empty()) {
        log.Printf("[ERROR] Could not read /proc/%d/maps\n", pid);
        return 1;
    }

    ModuleCluster ue4{};
    std::vector<ModuleCluster> ue4_decoys;
    if (!ResolveRealModuleCluster(all_maps, "libUE4.so", ue4, ue4_decoys)) {
        log.Printf("[ERROR] Could not resolve real executable libUE4.so cluster in /proc/%d/maps\n", pid);
        return 1;
    }

    log.Printf("\n[1] Module Map & Decoy Bypass\n");
    log.Printf("  Skipped Decoy libUE4.so Mappings : %zu\n", ue4_decoys.size());
    for (size_t i = 0; i < ue4_decoys.size(); ++i) {
        log.Printf("    Decoy #%zu: 0x%016llx - 0x%016llx (%.2f MB, exec=%d)\n",
                   i + 1,
                   static_cast<unsigned long long>(ue4_decoys[i].base),
                   static_cast<unsigned long long>(ue4_decoys[i].file_end),
                   static_cast<double>(ue4_decoys[i].file_end - ue4_decoys[i].base) / 1048576.0,
                   ue4_decoys[i].has_exec ? 1 : 0);
    }

    log.Printf("  REAL libUE4.so Base              : 0x%016llx\n", static_cast<unsigned long long>(ue4.base));
    log.Printf("  REAL libUE4.so File End          : 0x%016llx (span %.2f MB)\n",
               static_cast<unsigned long long>(ue4.file_end),
               static_cast<double>(ue4.file_end - ue4.base) / 1048576.0);
    log.Printf("  REAL libUE4.so + .bss End        : 0x%016llx (total %.2f MB)\n",
               static_cast<unsigned long long>(ue4.bss_end),
               static_cast<double>(ue4.bss_end - ue4.base) / 1048576.0);
    log.Printf("  Segments=%u | ACE rwxp Hook Slices=%u | Writable (.data+.bss) Regions=%zu\n",
               ue4.seg_count, ue4.rwx_count, ue4.writable_segs.size());

    // Log libanogs.so / libtersafe.so if present
    for (const char* ac_name : {"libanogs.so", "libtersafe.so"}) {
        ModuleCluster ac{};
        std::vector<ModuleCluster> ac_dec;
        if (ResolveRealModuleCluster(all_maps, ac_name, ac, ac_dec)) {
            log.Printf("  Anti-Cheat Module %-14s : 0x%016llx - 0x%016llx (%.2f MB)\n",
                       ac_name,
                       static_cast<unsigned long long>(ac.base),
                       static_cast<unsigned long long>(ac.file_end),
                       static_cast<double>(ac.file_end - ac.base) / 1048576.0);
        }
    }

    // Log the next 8 /proc/<pid>/maps entries immediately after libUE4.so file_end (diagnoses Bionic .bss VMA tags)
    log.Printf("  [Maps Immediately After libUE4.so File End (0x%016llx)]\n",
               static_cast<unsigned long long>(ue4.file_end));
    {
        int shown = 0;
        for (const auto& m : all_maps) {
            if (m.start >= ue4.file_end) {
                log.Printf("    0x%016llx-0x%016llx %s off=0x%llx (%.2f MB) %s\n",
                           static_cast<unsigned long long>(m.start),
                           static_cast<unsigned long long>(m.end),
                           m.perms.c_str(),
                           static_cast<unsigned long long>(m.file_off),
                           static_cast<double>(m.Size()) / 1048576.0,
                           m.path.empty() ? "<blank>" : m.path.c_str());
                if (++shown >= 8) break;
            }
        }
    }

    // 4. Verify ELF64 header at REAL libUE4.so base via kernel driver & attach PT_LOAD .bss ranges directly!
    Elf64_Ehdr ehdr{};
    if (cli.Read<Elf64_Ehdr>(ue4.base, ehdr) &&
        std::memcmp(ehdr.e_ident, ELFMAG, SELFMAG) == 0 &&
        ehdr.e_ident[EI_CLASS] == ELFCLASS64) {
        log.Printf("  ELF64 Header Verified @ Base     : YES (e_machine=0x%X, phnum=%u)\n",
                   ehdr.e_machine, ehdr.e_phnum);
        if (ehdr.e_phnum > 0 && ehdr.e_phnum <= 32 && ehdr.e_phentsize == sizeof(Elf64_Phdr)) {
            std::vector<Elf64_Phdr> phdrs(ehdr.e_phnum);
            if (cli.ReadRaw(ue4.base + ehdr.e_phoff, phdrs.data(),
                            static_cast<uint32_t>(phdrs.size() * sizeof(Elf64_Phdr)))) {
                for (size_t i = 0; i < phdrs.size(); ++i) {
                    if (phdrs[i].p_type == PT_LOAD) {
                        log.Printf("    PT_LOAD[%zu] flags=%c%c%c vaddr=0x%08llx filesz=0x%08llx memsz=0x%08llx (bss=0x%llx)\n",
                                   i,
                                   (phdrs[i].p_flags & PF_R) ? 'R' : '-',
                                   (phdrs[i].p_flags & PF_W) ? 'W' : '-',
                                   (phdrs[i].p_flags & PF_X) ? 'X' : '-',
                                   static_cast<unsigned long long>(phdrs[i].p_vaddr),
                                   static_cast<unsigned long long>(phdrs[i].p_filesz),
                                   static_cast<unsigned long long>(phdrs[i].p_memsz),
                                   static_cast<unsigned long long>(
                                       phdrs[i].p_memsz > phdrs[i].p_filesz
                                           ? (phdrs[i].p_memsz - phdrs[i].p_filesz) : 0ULL));
                    }
                }
                AttachElfPtLoadBss(ue4.base, phdrs, info.page_size, ue4, &log);
            }
        }
    } else {
        log.Printf("  [WARN] ELF64 magic check failed at 0x%016llx (header page may be cold or stripped)\n",
                   static_cast<unsigned long long>(ue4.base));
    }

    // 5. Passive Page-Safe Snapshot of libUE4.so .data + .bss
    log.Printf("\n[2] Passive Batch-Reading Writable .data + .bss Regions\n");
    std::vector<MemoryRegionBuf> rw_regions;
    for (const auto& seg : ue4.writable_segs) {
        MemoryRegionBuf buf;
        const bool ok = ReadRegionPageSafe(cli, seg, info.page_size, buf);
        log.Printf("  0x%016llx - 0x%016llx (RVA 0x%08llx..0x%08llx, %.2f MB) resident=%u/%u pages  %s\n",
                   static_cast<unsigned long long>(seg.start),
                   static_cast<unsigned long long>(seg.end),
                   static_cast<unsigned long long>(seg.start - ue4.base),
                   static_cast<unsigned long long>(seg.end - ue4.base),
                   static_cast<double>(seg.Size()) / 1048576.0,
                   buf.resident_pages, buf.total_pages,
                   buf.label.c_str());
        if (ok) rw_regions.push_back(std::move(buf));
    }

    if (rw_regions.empty()) {
        log.Printf("[ERROR] Zero resident writable pages read from libUE4.so!\n");
        return 1;
    }

    // 6. Anchor #1 — FNamePool (GNames)
    log.Printf("\n[3] Scanning Anchor #1: FNamePool (GNames)\n");
    const auto fname_cands = ScanFNamePool(cli, rw_regions, ue4.base, ue4.bss_end);
    FNameResolver name_resolver;

    if (fname_cands.empty()) {
        log.Printf("  [NOT FOUND] No standard UE4.23+ FNamePool structure matched in .data/.bss.\n");
    } else {
        const size_t show_n = std::min<size_t>(fname_cands.size(), 5U);
        for (size_t i = 0; i < show_n; ++i) {
            const auto& c = fname_cands[i];
            log.Printf("  Cand #%zu [score=%d] %s\n", i + 1, c.score, c.mode_desc.c_str());
            log.Printf("    Entries.CurrentBlock VA : 0x%016llx (RVA 0x%08llx)  CurrentBlock=%u Cursor=0x%X\n",
                       static_cast<unsigned long long>(c.cur_block_va),
                       static_cast<unsigned long long>(c.cur_block_va - ue4.base),
                       c.current_block, c.current_cursor);
            log.Printf("    Entries.Blocks[0]    VA : 0x%016llx (RVA 0x%08llx)  -> Heap 0x%016llx\n",
                       static_cast<unsigned long long>(c.blocks_va),
                       static_cast<unsigned long long>(c.blocks_rva),
                       static_cast<unsigned long long>(c.block0_ptr));
            log.Printf("    Likely FNamePool Base   : RVA 0x%08llx (if 0x38 Bionic FRWLock) | RVA 0x%08llx (if 0x08 Lock)\n",
                       static_cast<unsigned long long>(c.cur_block_va - ue4.base - 0x38ULL),
                       static_cast<unsigned long long>(c.cur_block_va - ue4.base - 0x08ULL));
            log.Printf("    Header=%dB | LenShift=>>%d | Stride=%d | XorKey=0x%02X\n",
                       c.header_size, c.len_shift, c.stride, c.xor_key);
            log.Printf("    Blocks[0] First 128 Bytes:\n");
            HexDumpLine(log, c.block0_ptr, c.block0_sample.data(), 128);
        }
        if (fname_cands[0].plaintext_match || fname_cands[0].xor_match) {
            name_resolver.Init(&cli, fname_cands[0]);
            log.Printf("  [ACTIVE] FNameResolver initialized on Cand #1 (%s)\n", fname_cands[0].mode_desc.c_str());
        }
    }

    // 7. Anchor #2 — GUObjectArray (GObjects)
    log.Printf("\n[4] Scanning Anchor #2: GUObjectArray (GObjects)\n");
    const auto gobj_cands = ScanGUObjectArray(cli, rw_regions, ue4.base, ue4.bss_end);
    if (gobj_cands.empty()) {
        log.Printf("  [NOT FOUND] No standard FChunkedFixedUObjectArray matched in .data/.bss.\n");
    } else {
        const size_t show_n = std::min<size_t>(gobj_cands.size(), 3U);
        for (size_t i = 0; i < show_n; ++i) {
            const auto& g = gobj_cands[i];
            log.Printf("  Cand #%zu ObjObjects VA : 0x%016llx (RVA 0x%08llx | FUObjectArray Base ~RVA 0x%08llx)\n",
                       i + 1,
                       static_cast<unsigned long long>(g.obj_objects_va),
                       static_cast<unsigned long long>(g.obj_objects_rva),
                       static_cast<unsigned long long>(g.obj_objects_rva - 0x10ULL));
            log.Printf("    Objects=0x%016llx  NumElements=%d / MaxElements=%d  NumChunks=%d / MaxChunks=%d  ChunkSz=%u  ItemStride=%u\n",
                       static_cast<unsigned long long>(g.objects_ptr),
                       g.num_elements, g.max_elements, g.num_chunks, g.max_chunks,
                       g.chunk_size, g.item_stride);

            // Sample first 8 UObjects from Chunk 0
            uint8_t c0[256] = {};
            if (cli.ReadRaw(g.chunk0_ptr, c0, sizeof(c0))) {
                for (uint32_t k = 0; k < 8; ++k) {
                    uint64_t obj = 0;
                    std::memcpy(&obj, c0 + k * g.item_stride, 8);
                    obj = byte_mem::Client::UntagUserPtr(obj);
                    std::string nm, cls;
                    if (name_resolver.IsReady() && obj >= 0x10000000ULL) {
                        TryResolveUObjectName(cli, name_resolver, obj, nm, cls);
                    }
                    log.Printf("    Obj[%u] = 0x%016llx  Class='%s'  Name='%s'\n",
                               k, static_cast<unsigned long long>(obj), cls.c_str(), nm.c_str());
                }
            }
        }
    }

    // 8. Anchor #3 — GWorld (UWorld*) + Live Shooting Range Dump
    log.Printf("\n[5] Scanning Anchor #3: GWorld (UWorld*) & Live Shooting Range Structs\n");
    const auto world_cands = ScanGWorld(cli, name_resolver, rw_regions, ue4.base, ue4.file_end, ue4.bss_end);
    if (world_cands.empty()) {
        log.Printf("  [NOT FOUND] No live UWorld pointer matched in .data/.bss.\n");
        log.Printf("  Tip: Make sure you are loaded INSIDE the Shooting Range (not the main menu) and re-run.\n");
    } else {
        const size_t show_n = std::min<size_t>(world_cands.size(), 5U);
        for (size_t i = 0; i < show_n; ++i) {
            const auto& w = world_cands[i];
            log.Printf("\n  GWorld Cand #%zu [score=%d]\n", i + 1, w.score);
            log.Printf("    GWorld Static Slot   : 0x%016llx (RVA 0x%08llx)\n",
                       static_cast<unsigned long long>(w.slot_va),
                       static_cast<unsigned long long>(w.slot_rva));
            log.Printf("    UWorld* Pointer      : 0x%016llx (VTable RVA 0x%08llx)\n",
                       static_cast<unsigned long long>(w.world_ptr),
                       static_cast<unsigned long long>(w.vtable_rva));
            log.Printf("    UObject Info         : Class='%s' Name='%s' (NameOff=0x%X)\n",
                       w.class_name.c_str(), w.world_name.c_str(), w.name_off);
            log.Printf("    PersistentLevel      : +0x%03X -> 0x%016llx\n",
                       w.level_off, static_cast<unsigned long long>(w.level_ptr));
            log.Printf("    Actors TArray        : Level+0x%03X -> Data=0x%016llx Count=%d Max=%d\n",
                       w.actors_off, static_cast<unsigned long long>(w.actors_data),
                       w.actors_count, w.actors_max);
            log.Printf("    OwningGameInstance   : +0x%03X -> 0x%016llx\n",
                       w.game_inst_off, static_cast<unsigned long long>(w.game_inst_ptr));
            log.Printf("    LocalPlayers[0]      : GI+0x%03X -> 0x%016llx\n",
                       w.local_players_off, static_cast<unsigned long long>(w.local_player_ptr));
            log.Printf("    PlayerController     : LP+0x%03X -> 0x%016llx\n",
                       w.player_ctrl_off, static_cast<unsigned long long>(w.player_ctrl_ptr));

            if (i == 0) {
                DumpUWorldPointers(log, cli, name_resolver, w.world_ptr,
                                   ue4.base, ue4.file_end, ue4.bss_end);
                InspectWorldActors(log, cli, name_resolver, w, ue4.base, ue4.file_end, ue4.bss_end);
                InspectPlayerControllerAndCamera(log, cli, name_resolver, w.player_ctrl_ptr,
                                                 ue4.base, ue4.file_end, ue4.bss_end);
            }
        }
    }

    log.Printf("\n========================================================================\n");
    log.Printf("  Probe Complete. Dump saved to: %s\n", out_path.c_str());
    log.Printf("  BYTE Engineering — https://discord.gg/xbyte\n");
    log.Printf("========================================================================\n");
    return 0;
}

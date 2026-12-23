// Reusable C++17 Client Wrapper (v4.2 deviceless + one-shot seal + compile-time DC_STR)
// Shared by CLI updaters and external display host modules.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

#include "../include/byte_mem_uapi.h"

namespace dc_str {

template <size_t N, uint8_t Key>
struct Obf {
    uint8_t data[N]{};

    constexpr explicit Obf(const char (&lit)[N]) {
        for (size_t i = 0; i < N; ++i) {
            data[i] = static_cast<uint8_t>(lit[i]) ^
                      static_cast<uint8_t>(Key ^ static_cast<uint8_t>(i * 0x5Du + 0xA7u));
        }
    }

    std::string Decode() const {
        std::string out;
        if (N <= 1) return out;
        out.resize(N - 1);
        const volatile uint8_t* p = data;
        for (size_t i = 0; i + 1 < N; ++i) {
            out[i] = static_cast<char>(
                p[i] ^ static_cast<uint8_t>(Key ^ static_cast<uint8_t>(i * 0x5Du + 0xA7u)));
        }
        return out;
    }
};

} // namespace dc_str

#define DC_STR(lit)                                                                         \
    ([]() -> std::string {                                                                  \
        static constexpr dc_str::Obf<sizeof(lit),                                           \
            static_cast<uint8_t>(((__LINE__ * 37u) + (sizeof(lit) * 13u) + 0x5Bu) | 1u)>    \
            kEnc(lit);                                                                      \
        return kEnc.Decode();                                                               \
    }())

namespace byte_mem {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
};

// Matches Unity's internal TransformAccessReadOnly matrix entry (48 bytes)
struct UnityMatrix34 {
    Vec4 vec0; // translation (x, y, z, pad)
    Vec4 vec1; // quaternion  (x, y, z, w)
    Vec4 vec2; // scale       (x, y, z, pad)
};
static_assert(sizeof(UnityMatrix34) == 48, "UnityMatrix34 size mismatch");

struct Arm64AdrpRef {
    uint64_t insn_addr   = 0;
    uint64_t target_addr = 0;
    uint32_t reg         = 0;
    bool     is_load     = false; // true = ADRP+LDR (64-bit), false = ADRP+ADD
};

class Client {
public:
    Client() = default;
    ~Client() { Close(); }

    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    Client(Client&& other) noexcept
        : fd_(other.fd_), target_pid_(other.target_pid_), dev_path_(std::move(other.dev_path_)) {
        other.fd_ = -1;
        other.target_pid_ = -1;
    }

    Client& operator=(Client&& other) noexcept {
        if (this != &other) {
            Close();
            fd_ = other.fd_;
            target_pid_ = other.target_pid_;
            dev_path_ = std::move(other.dev_path_);
            other.fd_ = -1;
            other.target_pid_ = -1;
        }
        return *this;
    }

    /*
     * Layer 3 (BYTE-KCLOAK-v4.1) deviceless handshake:
     *   1. Open a throwaway UDP socket.
     *   2. Put BYTE_SOCKOPT_MAGIC into the 8-byte user buffer, len=8.
     *   3. getsockopt(s, SOL_IP, BYTE_SOCKOPT_OPT, buf, &len).
     *      Kernel side runs in sleepable process context (do_ip_getsockopt
     *      calls release_sock before nf_getsockopt), allocates an anon-inode
     *      file backed by byte_dev_fops, writes its fd number into buf[0..3],
     *      and sets len=4.
     *   4. Read fd from buf[0..3], close the socket.
     *   5. Use the fd for every BYTE_IOC_* call — same handlers as v3.3, so
     *      nothing else in Client changes.
     *
     * Falls back to open(dev_path, O_RDWR) if the handshake fails (e.g. a
     * pre-reboot v3.3 kernel is still loaded and only exports /dev/...).
     */
    bool Open(const std::string& dev_path = BYTE_DEV_PATH) {
        Close();

        int fd = TrySockoptHandshake();
        if (fd >= 0) {
            fd_ = fd;
            dev_path_ = DC_STR("anon_inode:[sync_file]");
            return true;
        }

        if (dev_path.empty()) return false;
        fd = ::open(dev_path.c_str(), O_RDWR);
        if (fd < 0) return false;
        fd_ = fd;
        dev_path_ = dev_path;
        return true;
    }

    int DupFd() const {
        if (fd_ < 0) return -1;
        return ::fcntl(fd_, F_DUPFD_CLOEXEC, 0);
    }

    bool AdoptFd(int fd, const std::string& label = "") {
        Close();
        if (fd < 0) return false;
        fd_ = fd;
        dev_path_ = label.empty() ? DC_STR("anon_inode:[sync_file]") : label;
        return true;
    }

    bool SealHandshake() const {
        if (fd_ < 0) return false;
        byte_seal_req req{};
        req.magic = BYTE_AUTH_MAGIC;
        return ::ioctl(fd_, BYTE_IOC_SEAL_HANDSHAKE, &req) == 0 && req.sealed != 0U;
    }

    bool IsSealable() const {
        byte_info_req info{};
        if (!GetInfo(info)) return false;
        return (info.flags & BYTE_FLAG_SEALABLE) != 0U;
    }

    bool IsSealed() const {
        byte_info_req info{};
        if (!GetInfo(info)) return false;
        return (info.flags & BYTE_FLAG_SEALED) != 0U;
    }

    void Close() {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    bool IsOpen() const { return fd_ >= 0; }
    int Fd() const { return fd_; }
    const std::string& DevicePath() const { return dev_path_; }

    void SetTargetPid(int32_t pid) { target_pid_ = pid; }
    int32_t TargetPid() const { return target_pid_; }

    static int32_t FindPidByPackage(const char* pkg) {
        if (!pkg || !pkg[0]) return -1;
        const std::string proc_dir = DC_STR("/proc");
        const std::string cmd_fmt  = DC_STR("/proc/%d/cmdline");
        DIR* dp = ::opendir(proc_dir.c_str());
        if (!dp) return -1;
        struct dirent* de = nullptr;
        int32_t found = -1;
        while ((de = ::readdir(dp)) != nullptr) {
            if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
            int32_t pid = std::atoi(de->d_name);
            if (pid <= 0) continue;

            char path[64];
            std::snprintf(path, sizeof(path), cmd_fmt.c_str(), pid);
            FILE* f = std::fopen(path, "rb");
            if (!f) continue;
            char cmd[256] = {};
            size_t n = std::fread(cmd, 1, sizeof(cmd) - 1, f);
            std::fclose(f);
            if (n > 0 && std::strcmp(cmd, pkg) == 0) {
                found = pid;
                break;
            }
        }
        ::closedir(dp);
        return found;
    }

    bool GetInfo(byte_info_req& out) const {
        if (fd_ < 0) return false;
        std::memset(&out, 0, sizeof(out));
        out.magic = BYTE_AUTH_MAGIC;
        return ::ioctl(fd_, BYTE_IOC_INFO, &out) == 0;
    }

    bool GetModuleBase(const char* mod_name, uint64_t& out_base, uint64_t& out_size,
                       int32_t pid_override = -1) const {
        if (fd_ < 0 || !mod_name || !mod_name[0]) return false;
        const int32_t pid = (pid_override > 0) ? pid_override : target_pid_;
        if (pid <= 0) return false;

        byte_mod_req req{};
        req.magic = BYTE_AUTH_MAGIC;
        req.pid   = pid;
        std::snprintf(req.name, sizeof(req.name), "%s", mod_name);
        if (::ioctl(fd_, BYTE_IOC_MOD_BASE, &req) != 0) return false;

        out_base = req.base;
        out_size = req.size;
        return out_base != 0;
    }

    bool ReadRaw(uint64_t addr, void* out_buf, uint32_t size,
                 int32_t pid_override = -1, uint32_t* out_done = nullptr) const {
        if (fd_ < 0 || !out_buf || size == 0 || size > BYTE_MAX_RW_SIZE) return false;
        const int32_t pid = (pid_override > 0) ? pid_override : target_pid_;
        if (pid <= 0) return false;

        byte_rw_req req{};
        req.magic       = BYTE_AUTH_MAGIC;
        req.pid         = pid;
        req.size        = size;
        req.target_addr = addr;
        req.user_buf    = reinterpret_cast<uint64_t>(out_buf);
        const int ret   = ::ioctl(fd_, BYTE_IOC_READ, &req);
        if (out_done) *out_done = req.bytes_done;
        return ret == 0 && req.bytes_done == size;
    }

    bool WriteRaw(uint64_t addr, const void* in_buf, uint32_t size,
                  int32_t pid_override = -1, uint32_t* out_done = nullptr) const {
        if (fd_ < 0 || !in_buf || size == 0 || size > BYTE_MAX_RW_SIZE) return false;
        const int32_t pid = (pid_override > 0) ? pid_override : target_pid_;
        if (pid <= 0) return false;

        byte_rw_req req{};
        req.magic       = BYTE_AUTH_MAGIC;
        req.pid         = pid;
        req.size        = size;
        req.target_addr = addr;
        req.user_buf    = reinterpret_cast<uint64_t>(in_buf);
        const int ret   = ::ioctl(fd_, BYTE_IOC_WRITE, &req);
        if (out_done) *out_done = req.bytes_done;
        return ret == 0 && req.bytes_done == size;
    }

    bool HasTextPatch() const {
        byte_info_req info{};
        if (!GetInfo(info)) return false;
        return (info.flags & BYTE_FLAG_TEXT_PATCH) != 0U;
    }

    bool ReadRawFlagged(uint64_t addr, void* out_buf, uint32_t size, uint32_t req_flags,
                        int32_t pid_override = -1, uint32_t* out_done = nullptr) const {
        if (fd_ < 0 || !out_buf || size == 0 || size > BYTE_MAX_RW_SIZE) return false;
        const int32_t pid = (pid_override > 0) ? pid_override : target_pid_;
        if (pid <= 0) return false;

        byte_rw_req req{};
        req.magic       = BYTE_AUTH_MAGIC;
        req.pid         = pid;
        req.size        = size;
        req.target_addr = addr;
        req.user_buf    = reinterpret_cast<uint64_t>(out_buf);
        req.flags       = req_flags;
        const int ret   = ::ioctl(fd_, BYTE_IOC_READ, &req);
        if (out_done) *out_done = req.bytes_done;
        return ret == 0 && req.bytes_done == size;
    }

    bool WriteRawFlagged(uint64_t addr, const void* in_buf, uint32_t size, uint32_t req_flags,
                         int32_t pid_override = -1, uint32_t* out_done = nullptr) const {
        if (fd_ < 0 || !in_buf || size == 0 || size > BYTE_MAX_RW_SIZE) return false;
        const int32_t pid = (pid_override > 0) ? pid_override : target_pid_;
        if (pid <= 0) return false;

        byte_rw_req req{};
        req.magic       = BYTE_AUTH_MAGIC;
        req.pid         = pid;
        req.size        = size;
        req.target_addr = addr;
        req.user_buf    = reinterpret_cast<uint64_t>(in_buf);
        req.flags       = req_flags;
        const int ret   = ::ioctl(fd_, BYTE_IOC_WRITE, &req);
        if (out_done) *out_done = req.bytes_done;
        return ret == 0 && req.bytes_done == size;
    }

    bool ReadTextPatch(uint64_t addr, void* out_buf, uint32_t size,
                       int32_t pid_override = -1, uint32_t* out_done = nullptr) const {
        return ReadRawFlagged(addr, out_buf, size, BYTE_RW_FLAG_TEXT_PATCH, pid_override, out_done);
    }

    bool WriteTextPatch(uint64_t addr, const void* in_buf, uint32_t size,
                        int32_t pid_override = -1, uint32_t* out_done = nullptr) const {
        return WriteRawFlagged(addr, in_buf, size, BYTE_RW_FLAG_TEXT_PATCH, pid_override, out_done);
    }

    template <typename T>
    bool Read(uint64_t addr, T& out, int32_t pid_override = -1) const {
        return ReadRaw(addr, &out, static_cast<uint32_t>(sizeof(T)), pid_override);
    }

    template <typename T>
    T ReadOr(uint64_t addr, const T& fallback = T{}, int32_t pid_override = -1) const {
        T val{};
        return Read<T>(addr, val, pid_override) ? val : fallback;
    }

    // Auto-chunked batch read (chunks into BYTE_MAX_BATCH_OPS = 128 per ioctl)
    bool BatchRead(std::vector<byte_batch_item>& items, int32_t pid_override = -1) const {
        if (fd_ < 0 || items.empty()) return false;
        const int32_t pid = (pid_override > 0) ? pid_override : target_pid_;
        if (pid <= 0) return false;

        size_t offset = 0;
        while (offset < items.size()) {
            const uint32_t chunk = static_cast<uint32_t>(
                std::min<size_t>(BYTE_MAX_BATCH_OPS, items.size() - offset));
            byte_batch_req req{};
            req.magic     = BYTE_AUTH_MAGIC;
            req.pid       = pid;
            req.count     = chunk;
            req.items_ptr = reinterpret_cast<uint64_t>(items.data() + offset);
            if (::ioctl(fd_, BYTE_IOC_BATCH_READ, &req) != 0) return false;
            offset += chunk;
        }
        return true;
    }

    /*
     * Packs an intuitive offset chain `{off0, off1, ..., offN}` representing:
     *   addr = *(u64*)(*(u64*)(base + off0) + off1) ... + offN
     * into driver/byte_mem.c v3's `byte_walk_chain_locked` convention:
     *   curr = base_addr (= base + off0)
     *   for i in 0 .. depth-2: curr = *(u64*)curr + offsets[i]
     *   curr += offsets[depth-1] (= 0)
     */
    static bool PackChainArgs(uint64_t base, const std::vector<uint64_t>& offsets,
                              __u64& out_base, __u64 out_offsets[BYTE_MAX_CHAIN_DEPTH],
                              __u32& out_depth) {
        std::memset(out_offsets, 0, sizeof(__u64) * BYTE_MAX_CHAIN_DEPTH);
        if (offsets.empty()) {
            out_base  = base;
            out_depth = 1;
            return true;
        }
        if (offsets.size() > BYTE_MAX_CHAIN_DEPTH) return false;
        out_base = base + offsets[0];
        for (size_t i = 1; i < offsets.size(); ++i) {
            out_offsets[i - 1] = offsets[i];
        }
        out_offsets[offsets.size() - 1] = 0;
        out_depth = static_cast<uint32_t>(offsets.size());
        return true;
    }

    bool ReadChainRaw(uint64_t base, const std::vector<uint64_t>& offsets,
                      void* out_buf, uint32_t size,
                      uint64_t* out_resolved = nullptr,
                      int32_t pid_override = -1) const {
        if (fd_ < 0 || !out_buf || size == 0 || size > BYTE_MAX_RW_SIZE) return false;
        const int32_t pid = (pid_override > 0) ? pid_override : target_pid_;
        if (pid <= 0) return false;

        byte_chain_req req{};
        req.magic    = BYTE_AUTH_MAGIC;
        req.pid      = pid;
        req.user_buf = reinterpret_cast<uint64_t>(out_buf);
        req.size     = size;
        if (!PackChainArgs(base, offsets, req.base_addr, req.offsets, req.depth))
            return false;

        const int ret = ::ioctl(fd_, BYTE_IOC_CHAIN_READ, &req);
        if (out_resolved) *out_resolved = req.resolved_addr;
        return ret == 0 && req.bytes_done == size;
    }

    template <typename T>
    bool ReadChain(uint64_t base, const std::vector<uint64_t>& offsets, T& out,
                   uint64_t* out_resolved = nullptr, int32_t pid_override = -1) const {
        return ReadChainRaw(base, offsets, &out, static_cast<uint32_t>(sizeof(T)),
                            out_resolved, pid_override);
    }

    static bool MakeChainItem(uint64_t base, const std::vector<uint64_t>& offsets,
                              void* out_buf, uint32_t size, byte_chain_batch_item& item) {
        std::memset(&item, 0, sizeof(item));
        if (!out_buf || size == 0 || size > BYTE_MAX_RW_SIZE) return false;
        item.user_buf = reinterpret_cast<uint64_t>(out_buf);
        item.size     = size;
        return PackChainArgs(base, offsets, item.base_addr, item.offsets, item.depth);
    }

    bool BatchChainRead(std::vector<byte_chain_batch_item>& items,
                        int32_t pid_override = -1) const {
        if (fd_ < 0 || items.empty()) return false;
        const int32_t pid = (pid_override > 0) ? pid_override : target_pid_;
        if (pid <= 0) return false;

        size_t offset = 0;
        while (offset < items.size()) {
            const uint32_t chunk = static_cast<uint32_t>(
                std::min<size_t>(BYTE_MAX_BATCH_OPS, items.size() - offset));
            byte_chain_batch_req req{};
            req.magic     = BYTE_AUTH_MAGIC;
            req.pid       = pid;
            req.count     = chunk;
            req.items_ptr = reinterpret_cast<uint64_t>(items.data() + offset);
            if (::ioctl(fd_, BYTE_IOC_BATCH_CHAIN_READ, &req) != 0) return false;
            offset += chunk;
        }
        return true;
    }

    static inline uint64_t UntagUserPtr(uint64_t addr) {
        if (((addr >> 55) & 1ULL) == 0ULL)
            return addr & 0x00FFFFFFFFFFFFFFULL;
        return addr;
    }

    static inline bool IsLikelyUserPtr(uint64_t addr) {
        const uint64_t u = UntagUserPtr(addr);
        return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL;
    }

    // Reads a Unity / IL2CPP System.String (length at +0x10, UTF-16 chars at +0x14)
    bool ReadIl2CppString(uint64_t str_ptr, std::string& out, size_t max_chars = 64,
                          int32_t pid_override = -1) const {
        out.clear();
        str_ptr = UntagUserPtr(str_ptr);
        if (str_ptr < 0x10000ULL) return false;
        int32_t len = 0;
        if (!Read<int32_t>(str_ptr + 0x10, len, pid_override)) return false;
        if (len <= 0 || len > 256) return false;

        const size_t n = std::min<size_t>(static_cast<size_t>(len), max_chars);
        std::vector<uint16_t> utf16(n, 0);
        if (!ReadRaw(str_ptr + 0x14, utf16.data(),
                     static_cast<uint32_t>(n * sizeof(uint16_t)), pid_override))
            return false;

        out.reserve(n);
        for (uint16_t ch : utf16) {
            if (ch == 0) break;
            if (ch < 0x80) {
                out.push_back(static_cast<char>(ch));
            } else if (ch < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (ch >> 6)));
                out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xE0 | (ch >> 12)));
                out.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
            }
        }
        return !out.empty();
    }

    /*
     * Pure ARM64 decoder: scans raw instruction words starting at `code_va`
     * for ADRP Xd, #page followed by LDR Xt, [Xd, #imm12*8] or ADD Xd, Xd, #imm12.
     */
    static std::vector<Arm64AdrpRef> DecodeArm64AdrpRefs(uint64_t code_va,
                                                         const uint32_t* insns,
                                                         size_t count) {
        std::vector<Arm64AdrpRef> refs;
        std::array<uint64_t, 32> adrp_page{};
        std::array<bool, 32>     adrp_valid{};

        for (size_t i = 0; i < count; ++i) {
            const uint32_t insn = insns[i];
            const uint64_t pc   = code_va + static_cast<uint64_t>(i * 4);

            // ADRP: op=1 (bit31), bits[28:24]=10000
            if ((insn & 0x9F000000u) == 0x90000000u) {
                const uint32_t rd    = insn & 0x1Fu;
                const uint32_t immlo = (insn >> 29) & 0x3u;
                const uint32_t immhi = (insn >> 5) & 0x7FFFFu;
                int64_t imm = static_cast<int64_t>((immhi << 2) | immlo);
                if (imm & (1LL << 20)) imm |= ~((1LL << 21) - 1);
                adrp_page[rd]  = (pc & ~0xFFFULL) + static_cast<uint64_t>(imm << 12);
                adrp_valid[rd] = true;
                continue;
            }

            // LDR (unsigned offset, 64-bit): bits[31:22] = 1111100101 (0xF9400000)
            if ((insn & 0xFFC00000u) == 0xF9400000u) {
                const uint32_t rt    = insn & 0x1Fu;
                const uint32_t rn    = (insn >> 5) & 0x1Fu;
                const uint32_t imm12 = (insn >> 10) & 0xFFFu;
                if (rn < 31 && adrp_valid[rn]) {
                    Arm64AdrpRef r{};
                    r.insn_addr   = pc;
                    r.target_addr = adrp_page[rn] + static_cast<uint64_t>(imm12) * 8ULL;
                    r.reg         = rt;
                    r.is_load     = true;
                    refs.push_back(r);
                }
                if (rt < 31) adrp_valid[rt] = false;
                continue;
            }

            // ADD (immediate, 64-bit, shift 0 or 12): bits[31:24] = 10010001 (0x91)
            if ((insn & 0xFF800000u) == 0x91000000u) {
                const uint32_t rd    = insn & 0x1Fu;
                const uint32_t rn    = (insn >> 5) & 0x1Fu;
                const uint32_t imm12 = (insn >> 10) & 0xFFFu;
                const uint32_t sh    = (insn >> 22) & 0x1u;
                if (rn < 31 && adrp_valid[rn]) {
                    Arm64AdrpRef r{};
                    r.insn_addr   = pc;
                    r.target_addr = adrp_page[rn] + (static_cast<uint64_t>(imm12) << (sh ? 12 : 0));
                    r.reg         = rd;
                    r.is_load     = false;
                    refs.push_back(r);
                }
                if (rd < 31) adrp_valid[rd] = false;
                continue;
            }

            // Stop at RET (0xD65F03C0)
            if (insn == 0xD65F03C0u) break;
        }
        return refs;
    }

    std::vector<Arm64AdrpRef> ScanFunctionAdrpRefs(uint64_t fn_addr, size_t max_insns = 24,
                                                   int32_t pid_override = -1) const {
        std::vector<uint32_t> code(max_insns, 0);
        if (!ReadRaw(fn_addr, code.data(),
                     static_cast<uint32_t>(max_insns * sizeof(uint32_t)), pid_override)) {
            return {};
        }
        return DecodeArm64AdrpRefs(fn_addr, code.data(), max_insns);
    }

    /*
     * External Unity Transform::get_position() reconstruction:
     *   managedTransform -> (+0x10) nativeTransform
     *   nativeTransform  -> (+0x38) TransformAccessReadOnly { pTransformData, index }
     *   pTransformData   -> (+0x18) pMatrices (UnityMatrix34[]), (+0x20) pIndices (int32_t[])
     */
    bool ReadUnityTransformPosition(uint64_t managed_transform, Vec3& out_pos,
                                    int32_t pid_override = -1) const {
        managed_transform = UntagUserPtr(managed_transform);
        if (managed_transform < 0x10000ULL) return false;

        uint64_t native_tr = 0;
        if (!Read<uint64_t>(managed_transform + 0x10, native_tr, pid_override)) return false;
        native_tr = UntagUserPtr(native_tr);
        if (native_tr < 0x10000ULL) {
            return false;
        }

        struct {
            uint64_t p_transform_data;
            int32_t  index;
            int32_t  pad;
        } access{};
        if (!Read(native_tr + 0x38, access, pid_override)) return false;
        access.p_transform_data = UntagUserPtr(access.p_transform_data);
        if (access.p_transform_data < 0x10000ULL || access.index < 0 || access.index > 65536)
            return false;

        struct {
            uint64_t p_matrices;
            uint64_t p_indices;
        } tr_arrays{};
        if (!Read(access.p_transform_data + 0x18, tr_arrays, pid_override)) return false;
        tr_arrays.p_matrices = UntagUserPtr(tr_arrays.p_matrices);
        tr_arrays.p_indices  = UntagUserPtr(tr_arrays.p_indices);
        if (tr_arrays.p_matrices < 0x10000ULL || tr_arrays.p_indices < 0x10000ULL)
            return false;

        UnityMatrix34 cur_mat{};
        if (!Read(tr_arrays.p_matrices + static_cast<uint64_t>(access.index) * sizeof(UnityMatrix34),
                  cur_mat, pid_override)) {
            return false;
        }

        Vec3 result = { cur_mat.vec0.x, cur_mat.vec0.y, cur_mat.vec0.z };
        int32_t parent_idx = -1;
        if (!Read<int32_t>(tr_arrays.p_indices + static_cast<uint64_t>(access.index) * sizeof(int32_t),
                           parent_idx, pid_override)) {
            return false;
        }

        int hops = 0;
        while (parent_idx >= 0 && parent_idx < 65536 && hops < 64) {
            UnityMatrix34 pm{};
            if (!Read(tr_arrays.p_matrices + static_cast<uint64_t>(parent_idx) * sizeof(UnityMatrix34),
                      pm, pid_override)) {
                return false;
            }

            // Scale
            const float sx = result.x * pm.vec2.x;
            const float sy = result.y * pm.vec2.y;
            const float sz = result.z * pm.vec2.z;

            // Rotate by quaternion pm.vec1 (x, y, z, w)
            const float qx = pm.vec1.x, qy = pm.vec1.y, qz = pm.vec1.z, qw = pm.vec1.w;
            const float tx = 2.0f * (qy * sz - qz * sy);
            const float ty = 2.0f * (qz * sx - qx * sz);
            const float tz = 2.0f * (qx * sy - qy * sx);

            result.x = pm.vec0.x + sx + qw * tx + (qy * tz - qz * ty);
            result.y = pm.vec0.y + sy + qw * ty + (qz * tx - qx * tz);
            result.z = pm.vec0.z + sz + qw * tz + (qx * ty - qy * tx);

            int32_t next_idx = -1;
            if (!Read<int32_t>(tr_arrays.p_indices + static_cast<uint64_t>(parent_idx) * sizeof(int32_t),
                               next_idx, pid_override)) {
                return false;
            }
            if (next_idx == parent_idx) break;
            parent_idx = next_idx;
            ++hops;
        }

        if (!std::isfinite(result.x) || !std::isfinite(result.y) || !std::isfinite(result.z))
            return false;
        out_pos = result;
        return true;
    }

private:
    /*
     * nf_sockopt handshake:
     *   s = socket(AF_INET, SOCK_DGRAM, 0)
     *   buf[0..7] = BYTE_SOCKOPT_MAGIC (little-endian)
     *   len = 8
     *   getsockopt(s, SOL_IP, BYTE_SOCKOPT_OPT, buf, &len)
     *   kernel: reads 8-byte magic, verifies, anon_inode_getfd("[sync_file]"),
     *           writes 4-byte fd into buf[0..3], sets len = 4
     *   fd = *(int*)buf
     *   close(s)
     *
     * Returns fd >= 0 on success, -1 on any failure so Open() can fall back.
     */
    static int TrySockoptHandshake() {
        int s = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (s < 0) return -1;

        uint64_t magic = static_cast<uint64_t>(BYTE_SOCKOPT_MAGIC);
        unsigned char buf[sizeof(uint64_t)] = {};
        std::memcpy(buf, &magic, sizeof(magic));
        socklen_t len = static_cast<socklen_t>(sizeof(buf));

        const int rc = ::getsockopt(s, SOL_IP, BYTE_SOCKOPT_OPT, buf, &len);
        ::close(s);
        if (rc != 0) return -1;
        if (len != static_cast<socklen_t>(sizeof(int))) return -1;

        int fd = -1;
        std::memcpy(&fd, buf, sizeof(fd));
        return fd >= 0 ? fd : -1;
    }

    int         fd_         = -1;
    int32_t     target_pid_ = -1;
    std::string dev_path_;
};

} // namespace byte_mem
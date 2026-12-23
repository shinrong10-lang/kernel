#ifndef BYTE_MEM_UAPI_H
#define BYTE_MEM_UAPI_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <linux/types.h>
#include <stdint.h>
#include <sys/ioctl.h>
#endif

/* Neutral legacy fallback path (only used if a pre-reboot v3.3 driver is active) */
#define BYTE_DEFAULT_DEV_NAME "diag_ipc0"
#define BYTE_DEV_NAME         BYTE_DEFAULT_DEV_NAME
#define BYTE_DEV_PATH         "/dev/" BYTE_DEFAULT_DEV_NAME
#define BYTE_API_VERSION      0x00040002U

/* Non-ASCII 64-bit authentication constants (no readable ASCII tag in .rodata) */
#define BYTE_AUTH_MAGIC       0x9D4A7C21E835F06BULL
#define BYTE_SOCKOPT_OPT      0x4711
#define BYTE_SOCKOPT_MAGIC    0x7A3E91C4528B0DF6ULL

#define BYTE_MAX_RW_SIZE      (1024U * 1024U)       /* 1 MiB per call */
#define BYTE_MAX_BATCH_OPS    128U
#define BYTE_MAX_CHAIN_DEPTH  8U
#define BYTE_MAX_MOD_NAME     128U

/*
 * Layer 3 + Layer 4 (v4.2) deviceless handshake via nf_register_sockopt:
 *   user:
 *     s = socket(AF_INET, SOCK_DGRAM, 0)
 *     buf[0..7] = BYTE_SOCKOPT_MAGIC (little-endian u64)
 *     len = 8
 *     getsockopt(s, SOL_IP, BYTE_SOCKOPT_OPT, buf, &len)
 *     kernel writes fd into buf[0..3], sets len = 4
 *     close(s)
 *
 *   Optional one-shot seal:
 *     ioctl(fd, BYTE_IOC_SEAL_HANDSHAKE, &seal_req)
 *     Unregisters nf_sockopt_ops for the rest of the boot while existing
 *     open anon-inode fds continue operating normally.
 */

/* Capability / runtime feature flags reported in byte_info_req.flags */
#define BYTE_FLAG_PAGE_PIN    (1U << 0) /* Safe get_page_unless_zero() pinning active */
#define BYTE_FLAG_SILENT_LOG  (1U << 1) /* dmesg output stripped at build time */
#define BYTE_FLAG_HIDDEN_MOD  (1U << 2) /* Module unlinked from lsmod / sysfs */
#define BYTE_FLAG_TBI_STRIP   (1U << 3) /* ARM64 TBI top-byte tag stripping (Android Scudo/MTE) */
#define BYTE_FLAG_TEXT_PATCH  (1U << 4) /* Safe COW (GUP FOLL_FORCE) + ARM64 I-cache sync active */
#define BYTE_FLAG_DEVICELESS  (1U << 5) /* v4.1+ nf_sockopt handshake active (no /dev node) */
#define BYTE_FLAG_SEALABLE    (1U << 6) /* v4.2+ supports BYTE_IOC_SEAL_HANDSHAKE */
#define BYTE_FLAG_SEALED      (1U << 7) /* v4.2+ nf_sockopt hook unregistered for this boot */

/* Per-request flags for byte_rw_req.flags */
#define BYTE_RW_FLAG_TEXT_PATCH (1U << 0) /* Fault-in / COW private copy + flush ARM64 I-cache */

struct byte_info_req {
    __u64 magic;
    __u32 api_version;
    __u32 kcfi_enabled;
    __u32 page_size;
    __u32 flags;
};

struct byte_mod_req {
    __u64 magic;
    __s32 pid;
    __u32 flags;
    char  name[BYTE_MAX_MOD_NAME];
    __u64 base;
    __u64 size;
};

struct byte_rw_req {
    __u64 magic;
    __s32 pid;
    __u32 size;
    __u64 target_addr;
    __u64 user_buf;
    __u32 bytes_done;
    __u32 flags;
};

struct byte_batch_item {
    __u64 target_addr;
    __u64 user_buf;
    __u32 size;
    __s32 status;
};

struct byte_batch_req {
    __u64 magic;
    __s32 pid;
    __u32 count;
    __u64 items_ptr; /* pointer to struct byte_batch_item[count] */
};

/*
 * Single-call pointer chain walk + final read:
 *   curr = untag(base_addr)
 *   for i in 0 .. (depth - 2): curr = untag(*(u64 *)curr) + offsets[i]
 *   curr += offsets[depth - 1]
 *   read `size` bytes from `curr` into `user_buf`
 *
 * Client helper `PackChainArgs(base, {off0, off1, ..., offN})` sets:
 *   base_addr = base + off0, offsets = {off1, ..., offN, 0}, depth = N + 1
 */
struct byte_chain_req {
    __u64 magic;
    __s32 pid;
    __u32 depth;
    __u64 base_addr;
    __u64 offsets[BYTE_MAX_CHAIN_DEPTH];
    __u64 user_buf;
    __u32 size;
    __u32 bytes_done;
    __u64 resolved_addr;
};

struct byte_chain_batch_item {
    __u64 base_addr;
    __u64 offsets[BYTE_MAX_CHAIN_DEPTH];
    __u64 user_buf;
    __u64 resolved_addr;
    __u32 depth;
    __u32 size;
    __s32 status;
    __u32 reserved;
};

struct byte_chain_batch_req {
    __u64 magic;
    __s32 pid;
    __u32 count;
    __u64 items_ptr; /* pointer to struct byte_chain_batch_item[count] */
};

struct byte_seal_req {
    __u64 magic;
    __u32 flags;
    __u32 sealed;
};

#define BYTE_IOC_MAGIC             0xD7
#define BYTE_IOC_INFO              _IOWR(BYTE_IOC_MAGIC, 0x01, struct byte_info_req)
#define BYTE_IOC_MOD_BASE          _IOWR(BYTE_IOC_MAGIC, 0x02, struct byte_mod_req)
#define BYTE_IOC_READ              _IOWR(BYTE_IOC_MAGIC, 0x03, struct byte_rw_req)
#define BYTE_IOC_WRITE             _IOWR(BYTE_IOC_MAGIC, 0x04, struct byte_rw_req)
#define BYTE_IOC_BATCH_READ        _IOWR(BYTE_IOC_MAGIC, 0x05, struct byte_batch_req)
#define BYTE_IOC_CHAIN_READ        _IOWR(BYTE_IOC_MAGIC, 0x06, struct byte_chain_req)
#define BYTE_IOC_BATCH_CHAIN_READ  _IOWR(BYTE_IOC_MAGIC, 0x07, struct byte_chain_batch_req)
#define BYTE_IOC_SEAL_HANDSHAKE    _IOWR(BYTE_IOC_MAGIC, 0x08, struct byte_seal_req)

#endif /* BYTE_MEM_UAPI_H */

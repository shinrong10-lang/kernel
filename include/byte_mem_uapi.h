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

#define BYTE_DEFAULT_DEV_NAME "byte_kmem"
#define BYTE_DEV_NAME         BYTE_DEFAULT_DEV_NAME
#define BYTE_DEV_PATH         "/dev/" BYTE_DEFAULT_DEV_NAME
#define BYTE_API_VERSION      0x00030003U
#define BYTE_AUTH_MAGIC       0x4259544536314B4DULL /* "BYTE61KM" */

#define BYTE_MAX_RW_SIZE      (1024U * 1024U)       /* 1 MiB per call */
#define BYTE_MAX_BATCH_OPS    128U
#define BYTE_MAX_CHAIN_DEPTH  8U
#define BYTE_MAX_MOD_NAME     128U

/* Capability / runtime feature flags reported in byte_info_req.flags */
#define BYTE_FLAG_PAGE_PIN    (1U << 0) /* Safe get_page_unless_zero() pinning active */
#define BYTE_FLAG_SILENT_LOG  (1U << 1) /* dmesg output stripped at build time */
#define BYTE_FLAG_HIDDEN_MOD  (1U << 2) /* Module unlinked from lsmod / sysfs */
#define BYTE_FLAG_TBI_STRIP   (1U << 3) /* ARM64 TBI top-byte tag stripping (Android Scudo/MTE) */
#define BYTE_FLAG_TEXT_PATCH  (1U << 4) /* Safe COW (GUP FOLL_FORCE) + ARM64 I-cache sync active */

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

#define BYTE_IOC_MAGIC             'B'
#define BYTE_IOC_INFO              _IOWR(BYTE_IOC_MAGIC, 0x01, struct byte_info_req)
#define BYTE_IOC_MOD_BASE          _IOWR(BYTE_IOC_MAGIC, 0x02, struct byte_mod_req)
#define BYTE_IOC_READ              _IOWR(BYTE_IOC_MAGIC, 0x03, struct byte_rw_req)
#define BYTE_IOC_WRITE             _IOWR(BYTE_IOC_MAGIC, 0x04, struct byte_rw_req)
#define BYTE_IOC_BATCH_READ        _IOWR(BYTE_IOC_MAGIC, 0x05, struct byte_batch_req)
#define BYTE_IOC_CHAIN_READ        _IOWR(BYTE_IOC_MAGIC, 0x06, struct byte_chain_req)
#define BYTE_IOC_BATCH_CHAIN_READ  _IOWR(BYTE_IOC_MAGIC, 0x07, struct byte_chain_batch_req)

#endif /* BYTE_MEM_UAPI_H */

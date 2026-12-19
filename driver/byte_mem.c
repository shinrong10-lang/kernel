// SPDX-License-Identifier: GPL-2.0
/*
 * BYTE Engineering — GKI android14-6.1 (6.1.138+) Physical Memory + Safe COW Text-Patch Kernel Driver v3.3
 *
 * Safety & Compatibility Design:
 *   - Uses ONLY exported GKI android14-6.1 KMI symbols (zero kallsyms hacks).
 *   - 100% Clang kCFI (CONFIG_CFI_CLANG=y) compliant standard miscdevice.
 *   - Safe page-table walking via find_vma() (Linux 6.1 Maple Tree compatible).
 *   - ARM64 4-level page-table walk with pfn_valid(), TASK_SIZE bounds, and
 *     ARM64 TBI (Top-Byte Ignore) untagging for Android Scudo/MTE heap pointers.
 *   - Safe page pinning via get_page_unless_zero() / put_page() on both R/W and
 *     pointer-chain walks, plus strict 8-byte alignment & overflow checks.
 *   - Never calls copy_to_user / copy_from_user while holding mmap_lock.
 *   - Single reusable scratch buffer across batch ioctls (zero per-op slab churn).
 *   - Root-only access (uid 0 + mode 0600 + 64-bit magic check).
 */

#include <linux/cred.h>
#include <linux/dcache.h>
#include <linux/fs.h>
#include <linux/highmem.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/mm_types.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/pagemap.h>
#include <linux/pgtable.h>
#include <linux/pid.h>
#include <linux/sched.h>
#include <linux/sched/mm.h>
#include <linux/sched/task.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/uidgid.h>
#include <linux/version.h>
#include <asm/io.h>

#include "../include/byte_mem_uapi.h"

#define BYTE_TAG "byte_mem: "

/*
 * Module parameter exposed as `dev_name=...` via module_param_named() so the
 * backing C identifier `byte_dev_name` never collides with dev_name() in <linux/device.h>.
 */
static char *byte_dev_name = BYTE_DEFAULT_DEV_NAME;
module_param_named(dev_name, byte_dev_name, charp, 0444);
MODULE_PARM_DESC(dev_name, "Name of the miscdevice node in /dev (default: byte_kmem)");

#ifdef BYTE_SILENT_LOG
#define byte_pr_info(fmt, ...) do { } while (0)
#define byte_pr_err(fmt, ...)  do { } while (0)
#else
#define byte_pr_info(fmt, ...) pr_info(BYTE_TAG fmt, ##__VA_ARGS__)
#define byte_pr_err(fmt, ...)  pr_err(BYTE_TAG fmt, ##__VA_ARGS__)
#endif

static inline bool byte_is_root_caller(void)
{
    return uid_eq(current_uid(), GLOBAL_ROOT_UID);
}

/*
 * Strip ARM64 TBI top-byte tag (bits [63:56]) ONLY for userspace (TTBR0, bit 55 == 0).
 * Kernel addresses (TTBR1, bit 55 == 1) remain untouched so TASK_SIZE checks reject them.
 */
static inline u64 byte_untag_user_va(u64 addr)
{
    if (((addr >> 55) & 1ULL) == 0ULL)
        return addr & 0x00FFFFFFFFFFFFFFULL;
    return addr;
}

static struct mm_struct *byte_get_mm_by_pid(pid_t pid)
{
    struct pid *pid_struct;
    struct task_struct *task;
    struct mm_struct *mm;

    if (pid <= 0)
        return NULL;

    pid_struct = find_get_pid(pid);
    if (!pid_struct)
        return NULL;

    task = get_pid_task(pid_struct, PIDTYPE_PID);
    put_pid(pid_struct);
    if (!task)
        return NULL;

    mm = get_task_mm(task);
    put_task_struct(task);
    return mm;
}

/*
 * Walk target mm's 4-level ARM64 page tables.
 * Caller MUST hold mmap_read_lock(mm).
 * Returns physical address on success, or 0 if unmapped / swapped / invalid PFN.
 */
static phys_addr_t byte_va_to_pa_locked(struct mm_struct *mm, unsigned long va)
{
    pgd_t *pgd;
    p4d_t *p4d;
    pud_t *pud;
    pmd_t *pmd;
    pte_t *ptep;
    pte_t pte;
    phys_addr_t pa = 0;

    if (va < PAGE_SIZE || va >= TASK_SIZE)
        return 0;

    pgd = pgd_offset(mm, va);
    if (pgd_none(*pgd) || pgd_bad(*pgd))
        return 0;

    p4d = p4d_offset(pgd, va);
    if (p4d_none(*p4d) || p4d_bad(*p4d))
        return 0;

    pud = pud_offset(p4d, va);
    if (pud_none(*pud))
        return 0;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 8, 0)
    if (pud_leaf(*pud)) {
        if (!pud_present(*pud))
            return 0;
        pa = ((phys_addr_t)pud_pfn(*pud) << PAGE_SHIFT) | (va & ~PUD_MASK);
        return pfn_valid(__phys_to_pfn(pa)) ? pa : 0;
    }
#endif
    if (pud_bad(*pud))
        return 0;

    pmd = pmd_offset(pud, va);
    if (pmd_none(*pmd))
        return 0;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 8, 0)
    if (pmd_leaf(*pmd)) {
        if (!pmd_present(*pmd))
            return 0;
        pa = ((phys_addr_t)pmd_pfn(*pmd) << PAGE_SHIFT) | (va & ~PMD_MASK);
        return pfn_valid(__phys_to_pfn(pa)) ? pa : 0;
    }
#endif
    if (pmd_bad(*pmd))
        return 0;

    ptep = pte_offset_map(pmd, va);
    if (!ptep)
        return 0;
    pte = *ptep;
    pte_unmap(ptep);

    if (!pte_present(pte))
        return 0;

    pa = ((phys_addr_t)pte_pfn(pte) << PAGE_SHIFT) | (va & ~PAGE_MASK);
    return pfn_valid(__phys_to_pfn(pa)) ? pa : 0;
}

/*
 * Read or write target memory page-by-page using a caller-supplied or temporary
 * PAGE_SIZE scratch buffer so copy_to/from_user never executes under mmap_lock.
 */
static int byte_rw_target_mm(struct mm_struct *mm, u64 target_va,
                             void __user *user_buf, u32 total_len,
                             bool is_write, u32 *out_done, u8 *scratch_kbuf)
{
    u8 *kbuf = scratch_kbuf;
    bool own_kbuf = false;
    u32 done = 0;
    int ret = 0;

    if (out_done)
        *out_done = 0;

    target_va = byte_untag_user_va(target_va);
    if (!mm || !user_buf || total_len == 0 || total_len > BYTE_MAX_RW_SIZE)
        return -EINVAL;
    if (target_va < PAGE_SIZE || target_va >= TASK_SIZE ||
        total_len > (TASK_SIZE - target_va))
        return -EFAULT;

    if (!kbuf) {
        kbuf = kmalloc(PAGE_SIZE, GFP_KERNEL);
        if (!kbuf)
            return -ENOMEM;
        own_kbuf = true;
    }

    while (done < total_len) {
        unsigned long cur_va = (unsigned long)(target_va + done);
        unsigned long page_off = cur_va & ~PAGE_MASK;
        u32 chunk = (u32)min_t(unsigned long, total_len - done, PAGE_SIZE - page_off);
        phys_addr_t pa;
        unsigned long pfn;
        struct page *pg;
        void *kaddr;

        if (is_write) {
            if (copy_from_user(kbuf, (const u8 __user *)user_buf + done, chunk)) {
                ret = -EFAULT;
                break;
            }
        }

        mmap_read_lock(mm);
        pa = byte_va_to_pa_locked(mm, cur_va);
        if (!pa) {
            mmap_read_unlock(mm);
            ret = -EFAULT;
            break;
        }

        pfn = __phys_to_pfn(pa);
        pg = pfn_to_page(pfn);
        if (!get_page_unless_zero(pg)) {
            mmap_read_unlock(mm);
            ret = -EFAULT;
            break;
        }

        kaddr = kmap_local_page(pg);
        if (is_write)
            memcpy((u8 *)kaddr + page_off, kbuf, chunk);
        else
            memcpy(kbuf, (const u8 *)kaddr + page_off, chunk);
        kunmap_local(kaddr);
        put_page(pg);
        mmap_read_unlock(mm);

        if (!is_write) {
            if (copy_to_user((u8 __user *)user_buf + done, kbuf, chunk)) {
                ret = -EFAULT;
                break;
            }
        }

        done += chunk;
    }

    if (own_kbuf)
        kfree(kbuf);
    if (out_done)
        *out_done = done;
    return (done == total_len) ? 0 : (ret ? ret : -EFAULT);
}

/*
 * Architectural ARM64 D-cache clean to PoU + inner-shareable I-cache invalidate.
 * Uses pure EL1 inline asm (zero GKI KMI symbol dependencies -> guaranteed MODPOST clean).
 */
static void byte_sync_icache_range(unsigned long start, unsigned long end)
{
#if defined(CONFIG_ARM64)
    unsigned long ctr, dline, addr;

    asm volatile("mrs %0, ctr_el0" : "=r"(ctr));
    dline = 4UL << ((ctr >> 16) & 0xfUL);
    if (dline < 16UL || dline > 256UL)
        dline = 64UL;

    for (addr = start & ~(dline - 1UL); addr < end; addr += dline)
        asm volatile("dc cvau, %0" : : "r"(addr) : "memory");

    asm volatile("dsb ish" : : : "memory");
    asm volatile("ic ialluis" : : : "memory");
    asm volatile("dsb ish" : : : "memory");
    asm volatile("isb" : : : "memory");
#else
    (void)start;
    (void)end;
#endif
}

/*
 * Safe COW (.text) read/write via get_user_pages_remote(FOLL_FORCE).
 *   - Read:  faults in cold file-backed .text pages cleanly without COW.
 *   - Write: triggers Copy-On-Write (private anonymous page for target mm only,
 *            leaving the shared page cache untouched), copies bytes, syncs
 *            ARM64 D-cache -> PoU + I-cache, and marks the COW page dirty.
 *   - Capped at PAGE_SIZE bytes per ioctl for safety.
 */
static int byte_rw_target_mm_text_patch(struct mm_struct *mm, u64 target_va,
                                        void __user *user_buf, u32 total_len,
                                        bool is_write, u32 *out_done)
{
    u8 *kbuf;
    u32 done = 0;
    int ret = 0;

    if (out_done)
        *out_done = 0;

    target_va = byte_untag_user_va(target_va);
    if (!mm || !user_buf || total_len == 0 || total_len > PAGE_SIZE)
        return -EINVAL;
    if (target_va < PAGE_SIZE || target_va >= TASK_SIZE ||
        total_len > (TASK_SIZE - target_va))
        return -EFAULT;

    kbuf = kmalloc(PAGE_SIZE, GFP_KERNEL);
    if (!kbuf)
        return -ENOMEM;

    while (done < total_len) {
        unsigned long cur_va = (unsigned long)(target_va + done);
        unsigned long page_off = cur_va & ~PAGE_MASK;
        u32 chunk = (u32)min_t(unsigned long, total_len - done, PAGE_SIZE - page_off);
        unsigned int gup_flags = FOLL_FORCE | (is_write ? FOLL_WRITE : 0U);
        struct page *pg = NULL;
        int locked = 1;
        long n;
        void *kaddr;

        if (is_write) {
            if (copy_from_user(kbuf, (const u8 __user *)user_buf + done, chunk)) {
                ret = -EFAULT;
                break;
            }
        }

        mmap_read_lock(mm);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 5, 0)
        n = get_user_pages_remote(mm, cur_va & PAGE_MASK, 1, gup_flags, &pg, &locked);
#elif LINUX_VERSION_CODE >= KERNEL_VERSION(5, 9, 0)
        n = get_user_pages_remote(mm, cur_va & PAGE_MASK, 1, gup_flags, &pg, NULL, &locked);
#else
        n = get_user_pages_remote(NULL, mm, cur_va & PAGE_MASK, 1, gup_flags, &pg, NULL, &locked);
#endif
        if (locked)
            mmap_read_unlock(mm);

        if (n != 1 || !pg) {
            ret = (n < 0) ? (int)n : -EFAULT;
            break;
        }

        kaddr = kmap_local_page(pg);
        if (is_write) {
            unsigned long dst = (unsigned long)((u8 *)kaddr + page_off);
            memcpy((void *)dst, kbuf, chunk);
            byte_sync_icache_range(dst, dst + chunk);
        } else {
            memcpy(kbuf, (const u8 *)kaddr + page_off, chunk);
        }
        kunmap_local(kaddr);

        if (is_write)
            set_page_dirty_lock(pg);
        put_page(pg);

        if (!is_write) {
            if (copy_to_user((u8 __user *)user_buf + done, kbuf, chunk)) {
                ret = -EFAULT;
                break;
            }
        }

        done += chunk;
    }

    kfree(kbuf);
    if (out_done)
        *out_done = done;
    return (done == total_len) ? 0 : (ret ? ret : -EFAULT);
}

/*
 * Safe, aligned, overflow-checked in-kernel pointer chain walk.
 * Caller MUST hold mmap_read_lock(mm).
 */
static int byte_walk_chain_locked(struct mm_struct *mm, u64 base_addr,
                                  const u64 *offsets, u32 depth, u64 *out_final_addr)
{
    u64 curr = byte_untag_user_va(base_addr);
    u32 i;

    *out_final_addr = 0;
    if (depth == 0 || depth > BYTE_MAX_CHAIN_DEPTH)
        return -EINVAL;

    for (i = 0; i < depth; ++i) {
        if (curr < PAGE_SIZE || curr >= TASK_SIZE)
            return -EFAULT;

        if (i < depth - 1) {
            unsigned long page_off;
            phys_addr_t pa;
            unsigned long pfn;
            struct page *pg;
            void *kaddr;
            u64 next_ptr = 0;

            /* Reject unaligned / cross-page 64-bit pointer slots cleanly */
            if ((curr & 7ULL) != 0ULL)
                return -EFAULT;
            page_off = (unsigned long)(curr & ~PAGE_MASK);
            if (page_off > PAGE_SIZE - sizeof(u64))
                return -EFAULT;

            pa = byte_va_to_pa_locked(mm, (unsigned long)curr);
            if (!pa)
                return -EFAULT;

            pfn = __phys_to_pfn(pa);
            pg = pfn_to_page(pfn);
            if (!get_page_unless_zero(pg))
                return -EFAULT;

            kaddr = kmap_local_page(pg);
            memcpy(&next_ptr, (const u8 *)kaddr + page_off, sizeof(u64));
            kunmap_local(kaddr);
            put_page(pg);

            next_ptr = byte_untag_user_va(next_ptr);
            if (next_ptr < PAGE_SIZE || next_ptr >= TASK_SIZE ||
                offsets[i] >= TASK_SIZE || next_ptr > (TASK_SIZE - offsets[i]))
                return -EFAULT;

            curr = next_ptr + offsets[i];
        } else {
            if (offsets[i] >= TASK_SIZE || curr > (TASK_SIZE - offsets[i]))
                return -EFAULT;
            curr += offsets[i];
        }
    }

    if (curr < PAGE_SIZE || curr >= TASK_SIZE)
        return -EFAULT;

    *out_final_addr = curr;
    return 0;
}

static int byte_find_module_base(struct byte_mod_req *req)
{
    struct mm_struct *mm;
    struct vm_area_struct *vma;
    unsigned long addr = 0;
    u64 found_base = 0;
    u64 found_end = 0;
    size_t want_len;

    req->name[BYTE_MAX_MOD_NAME - 1] = '\0';
    want_len = strnlen(req->name, BYTE_MAX_MOD_NAME - 1);
    if (want_len == 0)
        return -EINVAL;

    mm = byte_get_mm_by_pid(req->pid);
    if (!mm)
        return -ESRCH;

    mmap_read_lock(mm);
    while ((vma = find_vma(mm, addr)) != NULL) {
        if (vma->vm_file && vma->vm_file->f_path.dentry) {
            const char *dname = vma->vm_file->f_path.dentry->d_name.name;
            if (dname && strcmp(dname, req->name) == 0) {
                if (!found_base)
                    found_base = (u64)vma->vm_start;
                if ((u64)vma->vm_end > found_end)
                    found_end = (u64)vma->vm_end;
            }
        }
        if (vma->vm_end <= addr)
            break;
        addr = vma->vm_end;
    }
    mmap_read_unlock(mm);
    mmput(mm);

    if (!found_base)
        return -ENOENT;

    req->base = found_base;
    req->size = (found_end > found_base) ? (found_end - found_base) : 0;
    return 0;
}

static int byte_dev_open(struct inode *inode, struct file *filp)
{
    if (!byte_is_root_caller())
        return -EPERM;
    return 0;
}

static long byte_dev_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
    void __user *uarg = (void __user *)arg;

    if (!byte_is_root_caller())
        return -EPERM;

    switch (cmd) {
    case BYTE_IOC_INFO: {
        struct byte_info_req req;
        if (copy_from_user(&req, uarg, sizeof(req)))
            return -EFAULT;
        if (req.magic != BYTE_AUTH_MAGIC)
            return -EACCES;
        req.api_version  = BYTE_API_VERSION;
#ifdef CONFIG_CFI_CLANG
        req.kcfi_enabled = 1;
#else
        req.kcfi_enabled = 0;
#endif
        req.page_size    = (u32)PAGE_SIZE;
        req.flags        = BYTE_FLAG_PAGE_PIN | BYTE_FLAG_TBI_STRIP | BYTE_FLAG_TEXT_PATCH;
#ifdef BYTE_SILENT_LOG
        req.flags       |= BYTE_FLAG_SILENT_LOG;
#endif
#ifdef BYTE_HIDE_MODULE
        req.flags       |= BYTE_FLAG_HIDDEN_MOD;
#endif
        if (copy_to_user(uarg, &req, sizeof(req)))
            return -EFAULT;
        return 0;
    }

    case BYTE_IOC_MOD_BASE: {
        struct byte_mod_req req;
        int ret;
        if (copy_from_user(&req, uarg, sizeof(req)))
            return -EFAULT;
        if (req.magic != BYTE_AUTH_MAGIC)
            return -EACCES;
        req.base = 0;
        req.size = 0;
        ret = byte_find_module_base(&req);
        if (ret == 0 && copy_to_user(uarg, &req, sizeof(req)))
            return -EFAULT;
        return ret;
    }

    case BYTE_IOC_READ:
    case BYTE_IOC_WRITE: {
        struct byte_rw_req req;
        struct mm_struct *mm;
        u32 done = 0;
        int ret;

        if (copy_from_user(&req, uarg, sizeof(req)))
            return -EFAULT;
        if (req.magic != BYTE_AUTH_MAGIC)
            return -EACCES;

        mm = byte_get_mm_by_pid(req.pid);
        if (!mm)
            return -ESRCH;

        if (req.flags & BYTE_RW_FLAG_TEXT_PATCH) {
            ret = byte_rw_target_mm_text_patch(mm, req.target_addr,
                                               (void __user *)(uintptr_t)req.user_buf,
                                               req.size, (cmd == BYTE_IOC_WRITE), &done);
        } else {
            ret = byte_rw_target_mm(mm, req.target_addr,
                                    (void __user *)(uintptr_t)req.user_buf,
                                    req.size, (cmd == BYTE_IOC_WRITE), &done, NULL);
        }
        mmput(mm);

        req.bytes_done = done;
        if (copy_to_user(uarg, &req, sizeof(req)))
            return -EFAULT;
        return ret;
    }

    case BYTE_IOC_BATCH_READ: {
        struct byte_batch_req req;
        struct byte_batch_item *items;
        struct mm_struct *mm;
        u8 *scratch;
        size_t items_bytes;
        u32 i;

        if (copy_from_user(&req, uarg, sizeof(req)))
            return -EFAULT;
        if (req.magic != BYTE_AUTH_MAGIC)
            return -EACCES;
        if (req.count == 0 || req.count > BYTE_MAX_BATCH_OPS || !req.items_ptr)
            return -EINVAL;

        items_bytes = (size_t)req.count * sizeof(*items);
        items = kmalloc(items_bytes, GFP_KERNEL);
        if (!items)
            return -ENOMEM;

        if (copy_from_user(items, (const void __user *)(uintptr_t)req.items_ptr, items_bytes)) {
            kfree(items);
            return -EFAULT;
        }

        scratch = kmalloc(PAGE_SIZE, GFP_KERNEL);
        if (!scratch) {
            kfree(items);
            return -ENOMEM;
        }

        mm = byte_get_mm_by_pid(req.pid);
        if (!mm) {
            kfree(scratch);
            kfree(items);
            return -ESRCH;
        }

        for (i = 0; i < req.count; ++i) {
            u32 done = 0;
            items[i].status = byte_rw_target_mm(
                mm, items[i].target_addr,
                (void __user *)(uintptr_t)items[i].user_buf,
                items[i].size, false, &done, scratch);
        }
        mmput(mm);
        kfree(scratch);

        if (copy_to_user((void __user *)(uintptr_t)req.items_ptr, items, items_bytes)) {
            kfree(items);
            return -EFAULT;
        }
        kfree(items);
        return 0;
    }

    case BYTE_IOC_CHAIN_READ: {
        struct byte_chain_req req;
        struct mm_struct *mm;
        u64 final_addr = 0;
        u32 done = 0;
        int ret;

        if (copy_from_user(&req, uarg, sizeof(req)))
            return -EFAULT;
        if (req.magic != BYTE_AUTH_MAGIC)
            return -EACCES;
        if (req.depth == 0 || req.depth > BYTE_MAX_CHAIN_DEPTH)
            return -EINVAL;

        mm = byte_get_mm_by_pid(req.pid);
        if (!mm)
            return -ESRCH;

        mmap_read_lock(mm);
        ret = byte_walk_chain_locked(mm, req.base_addr, req.offsets, req.depth, &final_addr);
        mmap_read_unlock(mm);

        req.resolved_addr = final_addr;
        req.bytes_done = 0;
        if (ret == 0) {
            ret = byte_rw_target_mm(mm, final_addr,
                                    (void __user *)(uintptr_t)req.user_buf,
                                    req.size, false, &done, NULL);
            req.bytes_done = done;
        }
        mmput(mm);

        if (copy_to_user(uarg, &req, sizeof(req)))
            return -EFAULT;
        return ret;
    }

    case BYTE_IOC_BATCH_CHAIN_READ: {
        struct byte_chain_batch_req req;
        struct byte_chain_batch_item *items;
        struct mm_struct *mm;
        u8 *scratch;
        size_t items_bytes;
        u32 i;

        if (copy_from_user(&req, uarg, sizeof(req)))
            return -EFAULT;
        if (req.magic != BYTE_AUTH_MAGIC)
            return -EACCES;
        if (req.count == 0 || req.count > BYTE_MAX_BATCH_OPS || !req.items_ptr)
            return -EINVAL;

        items_bytes = (size_t)req.count * sizeof(*items);
        items = kmalloc(items_bytes, GFP_KERNEL);
        if (!items)
            return -ENOMEM;

        if (copy_from_user(items, (const void __user *)(uintptr_t)req.items_ptr, items_bytes)) {
            kfree(items);
            return -EFAULT;
        }

        scratch = kmalloc(PAGE_SIZE, GFP_KERNEL);
        if (!scratch) {
            kfree(items);
            return -ENOMEM;
        }

        mm = byte_get_mm_by_pid(req.pid);
        if (!mm) {
            kfree(scratch);
            kfree(items);
            return -ESRCH;
        }

        for (i = 0; i < req.count; ++i) {
            u64 final_addr = 0;
            int ret;

            if (items[i].depth == 0 || items[i].depth > BYTE_MAX_CHAIN_DEPTH) {
                items[i].resolved_addr = 0;
                items[i].status = -EINVAL;
                continue;
            }

            mmap_read_lock(mm);
            ret = byte_walk_chain_locked(mm, items[i].base_addr, items[i].offsets,
                                         items[i].depth, &final_addr);
            mmap_read_unlock(mm);

            items[i].resolved_addr = final_addr;
            if (ret == 0) {
                u32 done = 0;
                items[i].status = byte_rw_target_mm(
                    mm, final_addr,
                    (void __user *)(uintptr_t)items[i].user_buf,
                    items[i].size, false, &done, scratch);
            } else {
                items[i].status = ret;
            }
        }
        mmput(mm);
        kfree(scratch);

        if (copy_to_user((void __user *)(uintptr_t)req.items_ptr, items, items_bytes)) {
            kfree(items);
            return -EFAULT;
        }
        kfree(items);
        return 0;
    }

    default:
        return -ENOTTY;
    }
}

static const struct file_operations byte_dev_fops = {
    .owner          = THIS_MODULE,
    .open           = byte_dev_open,
    .unlocked_ioctl = byte_dev_ioctl,
#ifdef CONFIG_COMPAT
    .compat_ioctl   = byte_dev_ioctl,
#endif
};

static struct miscdevice byte_misc_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .fops  = &byte_dev_fops,
    .mode  = 0600,
};

static int __init byte_mem_init(void)
{
    int ret;

    if (!byte_dev_name || !byte_dev_name[0])
        byte_dev_name = BYTE_DEFAULT_DEV_NAME;

    byte_misc_dev.name = byte_dev_name;
    ret = misc_register(&byte_misc_dev);
    if (ret) {
        byte_pr_err("misc_register failed (%d)\n", ret);
        return ret;
    }

#ifdef BYTE_HIDE_MODULE
    list_del_init(&THIS_MODULE->list);
    kobject_del(&THIS_MODULE->mkobj.kobj);
#endif

    byte_pr_info("loaded v%x (/dev/%s, PAGE_SIZE=%lu)\n",
                 BYTE_API_VERSION, byte_dev_name, PAGE_SIZE);
    return 0;
}

static void __exit byte_mem_exit(void)
{
    misc_deregister(&byte_misc_dev);
    byte_pr_info("unloaded cleanly\n");
}

module_init(byte_mem_init);
module_exit(byte_mem_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("BYTE Engineering");
MODULE_DESCRIPTION("GKI 6.1 ARM64 Physical Memory R/W Hardened Kernel Module");
MODULE_VERSION("3.3");

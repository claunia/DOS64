// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file dos64_compat.h
 * @brief Linux's interface for network card drivers, on DOS64's driver interface (D128).
 *
 * NIC drivers are loadable .SYS files that import only what <dos64/driver.h> declares. This library, compiled into
 * each of them, gives them the part of Linux's kernel interface that network drivers use (net_device, sk_buff, NAPI,
 * pci_driver, DMA mapping, interrupts, timers and work), so that drivers port from Linux with few changes. It is
 * DOS64's own code, written from the interface's documentation; the <linux/...> headers only include this one.
 *
 * DOS64 runs one thing at a time: interrupt handlers run on their own, NAPI polls, timers and work run as the kernel's
 * deferred work, and none of them run at once. Spin locks only turn interrupts off. DMA memory is physically
 * contiguous and below 4 GiB, and streaming mappings are the buffer's physical address: socket buffers are allocated
 * contiguous, other buffers must not cross a page.
 *
 * DOS64 is LLP64, as Windows is: long is 32 bits wide, where Linux's is 64. A ported driver that keeps addresses or
 * 64-bit masks in long or unsigned long must use u64, uintptr_t or dma_addr_t instead; BIT() and GENMASK() are 64
 * bits wide here.
 */

#ifndef DOS64_LINUX_COMPAT_H
#define DOS64_LINUX_COMPAT_H

#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Types.

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t   s8;
typedef int16_t  s16;
typedef int32_t  s32;
typedef int64_t  s64;
typedef uint16_t __le16;
typedef uint32_t __le32;
typedef uint64_t __le64;
typedef uint16_t __be16;
typedef uint32_t __be32;
typedef uint16_t __u16;
typedef uint32_t __u32;
typedef uint8_t  __u8;
typedef uint64_t dma_addr_t;
typedef uint64_t resource_size_t;
typedef uint32_t gfp_t;

#define __iomem
#define __packed        __attribute__((packed))
#define __aligned(n)    __attribute__((aligned(n)))
#define __always_unused __attribute__((unused))
#define __maybe_unused  __attribute__((unused))
#define __init
#define __exit
#define likely(x)        __builtin_expect(!!(x), 1)
#define unlikely(x)      __builtin_expect(!!(x), 0)
#define READ_ONCE(x)     (*(const volatile __typeof__(x) *)&(x))
#define WRITE_ONCE(x, v) (*(volatile __typeof__(x) *)&(x) = (v))

#define BIT(n)                              (1ULL << (n))
#define BIT_ULL(n)                          (1ULL << (n))
#define GENMASK(h, l)                       (((~0ULL) >> (63 - (h))) & ((~0ULL) << (l)))
#define ARRAY_SIZE(a)                       (sizeof(a) / sizeof((a)[0]))
#define ALIGN(x, a)                         (((x) + (a) - 1) & ~((__typeof__(x))(a) - 1))
#define DIV_ROUND_UP(n, d)                  (((n) + (d) - 1) / (d))
#define container_of(pointer, type, member) ((type *)((char *)(pointer) - offsetof(type, member)))
#define min(a, b)                           ((a) < (b) ? (a) : (b))
#define max(a, b)                           ((a) > (b) ? (a) : (b))
#define min_t(type, a, b)                   ((type)(a) < (type)(b) ? (type)(a) : (type)(b))
#define max_t(type, a, b)                   ((type)(a) > (type)(b) ? (type)(a) : (type)(b))
#define upper_32_bits(n)                    ((u32)((u64)(n) >> 32))
#define lower_32_bits(n)                    ((u32)(n))

/// Byte order: x86 is little-endian.

#define cpu_to_le16(x) ((__le16)(x))
#define cpu_to_le32(x) ((__le32)(x))
#define cpu_to_le64(x) ((__le64)(x))
#define le16_to_cpu(x) ((u16)(x))
#define le32_to_cpu(x) ((u32)(x))
#define le64_to_cpu(x) ((u64)(x))
#define cpu_to_be16(x) ((__be16)__builtin_bswap16(x))
#define cpu_to_be32(x) ((__be32)__builtin_bswap32(x))
#define be16_to_cpu(x) ((u16)__builtin_bswap16(x))
#define be32_to_cpu(x) ((u32)__builtin_bswap32(x))
#define htons(x)       cpu_to_be16(x)
#define ntohs(x)       be16_to_cpu(x)
#define htonl(x)       cpu_to_be32(x)
#define ntohl(x)       be32_to_cpu(x)

/// Errors: Linux's numbers, given back negated.

#define EPERM      1
#define ENOENT     2
#define EIO        5
#define ENXIO      6
#define EAGAIN     11
#define ENOMEM     12
#define EFAULT     14
#define EBUSY      16
#define ENODEV     19
#define EINVAL     22
#define ENOSPC     28
#define ERANGE     34
#define EOPNOTSUPP 95
#define ETIMEDOUT  110

#define MAX_ERRNO       4095
#define IS_ERR_VALUE(x) ((uintptr_t)(void *)(x) >= (uintptr_t)-MAX_ERRNO)

static inline void *ERR_PTR(long error) { return (void *)(intptr_t)error; }

static inline long PTR_ERR(const void *pointer) { return (long)(intptr_t)pointer; }

static inline bool IS_ERR(const void *pointer) { return IS_ERR_VALUE(pointer); }

static inline bool IS_ERR_OR_NULL(const void *pointer) { return !pointer || IS_ERR_VALUE(pointer); }

/// Memory. What the kernel exports, which the compiler also calls.

void  *memcpy(void *destination, const void *source, size_t bytes);
void  *memmove(void *destination, const void *source, size_t bytes);
void  *memset(void *destination, int value, size_t bytes);
int    memcmp(const void *a, const void *b, size_t bytes);
size_t strlen(const char *text);
size_t strscpy(char *destination, const char *source, size_t size);

#define GFP_KERNEL   0
#define GFP_ATOMIC   1
#define __GFP_NOWARN 0

static inline void *kzalloc(size_t bytes, gfp_t flags)
{
    (void)flags;
    return dos64k_alloc(bytes);
}

static inline void *kmalloc(size_t bytes, gfp_t flags)
{
    (void)flags;
    return dos64k_alloc(bytes);
}

static inline void *kcalloc(size_t count, size_t bytes, gfp_t flags) { return kzalloc(count * bytes, flags); }

static inline void *kmalloc_array(size_t count, size_t bytes, gfp_t flags) { return kzalloc(count * bytes, flags); }

static inline void kfree(const void *block) { dos64k_free((void *)block); }

#define devm_kzalloc(device, bytes, flags) kzalloc(bytes, flags)

/// Logging.

#define KERN_EMERG   ""
#define KERN_ALERT   ""
#define KERN_CRIT    ""
#define KERN_ERR     ""
#define KERN_WARNING ""
#define KERN_NOTICE  ""
#define KERN_INFO    ""
#define KERN_DEBUG   ""

#ifndef DRV_NAME
#define DRV_NAME "net"
#endif

/** The driver's name in NET.CFG's Link Driver sections, upper case: DOS64_LINK_NAME, or DRV_NAME. */
extern const char dos64_link_name[];

#define printk(...)            dos64k_log(__VA_ARGS__)
#define pr_err(format, ...)    dos64k_log(DRV_NAME ": " format, ##__VA_ARGS__)
#define pr_warn(format, ...)   dos64k_log(DRV_NAME ": " format, ##__VA_ARGS__)
#define pr_notice(format, ...) dos64k_log(DRV_NAME ": " format, ##__VA_ARGS__)
#define pr_info(format, ...)   dos64k_log(DRV_NAME ": " format, ##__VA_ARGS__)
#define pr_debug(format, ...) \
    do                        \
    {                         \
    } while(0)

/// Time: jiffies are the kernel's milliseconds.

#define HZ                        1000
#define jiffies                   ((unsigned long)dos64k_ticks())
#define msecs_to_jiffies(ms)      ((unsigned long)(ms))
#define jiffies_to_msecs(j)       ((unsigned int)(j))
#define usecs_to_jiffies(us)      ((unsigned long)DIV_ROUND_UP(us, 1000))
#define time_after(a, b)          ((long)((b) - (a)) < 0)
#define time_before(a, b)         time_after(b, a)
#define time_after_eq(a, b)       ((long)((a) - (b)) >= 0)
#define time_is_before_jiffies(a) time_after(jiffies, a)

void udelay(unsigned long microseconds);
#define ndelay(ns) udelay(DIV_ROUND_UP(ns, 1000))

static inline void mdelay(unsigned long milliseconds)
{
    while(milliseconds--) udelay(1000);
}

static inline void msleep(unsigned int milliseconds) { dos64k_sleep(milliseconds); }

static inline void usleep_range(unsigned long low, unsigned long high)
{
    (void)high;
    udelay(low);
}

/// Ordering and port and memory-mapped I/O.

#define barrier()  __asm__ volatile("" ::: "memory")
#define mb()       __asm__ volatile("mfence" ::: "memory")
#define rmb()      __asm__ volatile("lfence" ::: "memory")
#define wmb()      __asm__ volatile("sfence" ::: "memory")
#define dma_rmb()  barrier()
#define dma_wmb()  barrier()
#define smp_mb()   mb()
#define smp_rmb()  barrier()
#define smp_wmb()  barrier()
#define virt_mb()  mb()
#define virt_rmb() barrier()
#define virt_wmb() barrier()

static inline u8 inb(u16 port)
{
    u8 v;
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static inline u16 inw(u16 port)
{
    u16 v;
    __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static inline u32 inl(u16 port)
{
    u32 v;
    __asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static inline void outb(u8 v, u16 port) { __asm__ volatile("outb %0, %1" ::"a"(v), "Nd"(port)); }

static inline void outw(u16 v, u16 port) { __asm__ volatile("outw %0, %1" ::"a"(v), "Nd"(port)); }

static inline void outl(u32 v, u16 port) { __asm__ volatile("outl %0, %1" ::"a"(v), "Nd"(port)); }

static inline u8 readb(const volatile void __iomem *a) { return *(const volatile u8 *)a; }

static inline u16 readw(const volatile void __iomem *a) { return *(const volatile u16 *)a; }

static inline u32 readl(const volatile void __iomem *a) { return *(const volatile u32 *)a; }

static inline u64 readq(const volatile void __iomem *a) { return *(const volatile u64 *)a; }

static inline void writeb(u8 v, volatile void __iomem *a) { *(volatile u8 *)a = v; }

static inline void writew(u16 v, volatile void __iomem *a) { *(volatile u16 *)a = v; }

static inline void writel(u32 v, volatile void __iomem *a) { *(volatile u32 *)a = v; }

static inline void writeq(u64 v, volatile void __iomem *a) { *(volatile u64 *)a = v; }

/** Copies from and to device memory a byte at a time, which every bus takes, 8-bit ISA cards' among them. */
static inline void memcpy_fromio(void *to, const volatile void __iomem *from, size_t bytes)
{
    u8                *t = to;
    const volatile u8 *f = from;

    while(bytes--) *t++ = *f++;
}

static inline void memcpy_toio(volatile void __iomem *to, const void *from, size_t bytes)
{
    volatile u8 *t = to;
    const u8    *f = from;

    while(bytes--) *t++ = *f++;
}

static inline void memset_io(volatile void __iomem *to, int value, size_t bytes)
{
    volatile u8 *t = to;

    while(bytes--) *t++ = (u8)value;
}

#define readl_relaxed(a)     readl(a)
#define writel_relaxed(v, a) writel(v, a)

/** pci_iomap() gives I/O ports as addresses below 64 KiB, as Linux's ioread and iowrite tell them apart. */
#define DOS64_PORT_LIMIT 0x10000U
#define DOS64_IS_PORT(a) ((uintptr_t)(a) < DOS64_PORT_LIMIT)

static inline u8 ioread8(const void __iomem *a) { return DOS64_IS_PORT(a) ? inb((u16)(uintptr_t)a) : readb(a); }

static inline u16 ioread16(const void __iomem *a) { return DOS64_IS_PORT(a) ? inw((u16)(uintptr_t)a) : readw(a); }

static inline u32 ioread32(const void __iomem *a) { return DOS64_IS_PORT(a) ? inl((u16)(uintptr_t)a) : readl(a); }

static inline void iowrite8(u8 v, void __iomem *a)
{
    if(DOS64_IS_PORT(a))
        outb(v, (u16)(uintptr_t)a);
    else
        writeb(v, a);
}

static inline void iowrite16(u16 v, void __iomem *a)
{
    if(DOS64_IS_PORT(a))
        outw(v, (u16)(uintptr_t)a);
    else
        writew(v, a);
}

static inline void iowrite32(u32 v, void __iomem *a)
{
    if(DOS64_IS_PORT(a))
        outl(v, (u16)(uintptr_t)a);
    else
        writel(v, a);
}

/// Locks: one thing runs at a time, so a lock only keeps interrupts away.

typedef struct
{
    unsigned long flags;
} spinlock_t;

#define DEFINE_SPINLOCK(name) spinlock_t name = {0}

/** RFLAGS before interrupts are turned off. long is 32 bits in DOS64's ABI, which holds IF (bit 9). */
static inline unsigned long dos64_irq_save(void)
{
    u64 flags;

    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags)::"memory");
    return (unsigned long)flags;
}

static inline void dos64_irq_restore(unsigned long flags)
{
    if(flags & 0x200) __asm__ volatile("sti" ::: "memory");
}

#define spin_lock_init(lock)                ((lock)->flags = 0)
#define spin_lock(lock)                     ((void)(lock))
#define spin_unlock(lock)                   ((void)(lock))
#define spin_lock_bh(lock)                  ((void)(lock))
#define spin_unlock_bh(lock)                ((void)(lock))
#define spin_lock_irq(lock)                 ((lock)->flags = dos64_irq_save())
#define spin_unlock_irq(lock)               dos64_irq_restore(0x200)
#define spin_lock_irqsave(lock, saved)      ((saved) = dos64_irq_save(), (void)(lock))
#define spin_unlock_irqrestore(lock, saved) ((void)(lock), dos64_irq_restore(saved))
#define local_irq_save(saved)               ((saved) = dos64_irq_save())
#define local_irq_restore(saved)            dos64_irq_restore(saved)

typedef struct
{
    int unused;
} mutex;

#define mutex_init(m)   ((void)(m))
#define mutex_lock(m)   ((void)(m))
#define mutex_unlock(m) ((void)(m))
#define rtnl_lock()     ((void)0)
#define rtnl_unlock()   ((void)0)

/// Devices.

struct pci_dev;

struct device
{
    const char     *name;
    void           *driver_data;
    struct pci_dev *pci;       ///< DOS64's: the PCI function it is, or NULL.
    u16             isa_port;  ///< DOS64's: an ISA card's first port, and how many it has, for the announcement.
    u16             isa_ports;
    s8              isa_irq;  ///< DOS64's: its IRQ, or -1 when it is polled.
    const char     *usb;      ///< DOS64's: a USB device's name, for the announcement.
    const char     *acpi;     ///< DOS64's: an ACPI device's path, such as a virtio-mmio one's, for the announcement.
    u64             mmio;     ///< DOS64's: an ACPI device's registers, and their length.
    u64             mmio_size;
    s64             gsi;  ///< DOS64's: an ACPI device's interrupt, or -1 when it is polled.
    const char     *xen;  ///< DOS64's: a Xen device's XenStore path, such as "device/vif/0", for the announcement.
};

static inline const char *dev_name(const struct device *device) { return device ? device->name : DRV_NAME; }

static inline void *dev_get_drvdata(const struct device *device) { return device->driver_data; }

static inline void dev_set_drvdata(struct device *device, void *data) { device->driver_data = data; }

#define dev_err(device, format, ...)    dos64k_log("%s: " format, dev_name(device), ##__VA_ARGS__)
#define dev_warn(device, format, ...)   dos64k_log("%s: " format, dev_name(device), ##__VA_ARGS__)
#define dev_info(device, format, ...)   dos64k_log("%s: " format, dev_name(device), ##__VA_ARGS__)
#define dev_notice(device, format, ...) dos64k_log("%s: " format, dev_name(device), ##__VA_ARGS__)
#define dev_dbg(device, format, ...) \
    do                               \
    {                                \
    } while(0)

/// DMA.

enum dma_data_direction
{
    DMA_BIDIRECTIONAL = 0,
    DMA_TO_DEVICE     = 1,
    DMA_FROM_DEVICE   = 2,
    DMA_NONE          = 3,
};

#define DMA_BIT_MASK(n) (((n) == 64) ? ~0ULL : ((1ULL << (n)) - 1))

void      *dma_alloc_coherent(struct device *device, size_t bytes, dma_addr_t *handle, gfp_t flags);
void       dma_free_coherent(struct device *device, size_t bytes, void *block, dma_addr_t handle);
dma_addr_t dma_map_single(struct device *device, void *block, size_t bytes, enum dma_data_direction direction);

static inline void dma_unmap_single(struct device *d, dma_addr_t a, size_t n, enum dma_data_direction r)
{ (void)d, (void)a, (void)n, (void)r; }

static inline int dma_mapping_error(struct device *device, dma_addr_t handle)
{
    (void)device;
    return handle == 0;
}

static inline int dma_set_mask_and_coherent(struct device *device, u64 mask)
{
    (void)device, (void)mask;
    return 0;
}

static inline int dma_set_mask(struct device *device, u64 mask)
{
    (void)device, (void)mask;
    return 0;
}

#define dma_sync_single_for_cpu(d, a, n, r)    ((void)0)
#define dma_sync_single_for_device(d, a, n, r) ((void)0)
#define dmam_alloc_coherent                    dma_alloc_coherent

/// PCI.

#define PCI_ANY_ID (~0U)

struct pci_device_id
{
    u32 vendor, device;
    u32 subvendor, subdevice;
    u32 class, class_mask;
    unsigned long driver_data;
};

// Its first fields are a dos64_pci_match, as INSTALLHW reads them (D175).
_Static_assert(offsetof(struct pci_device_id, class_mask) == offsetof(dos64_pci_match, class_mask) &&
                   sizeof(struct pci_device_id) >= sizeof(dos64_pci_match),
               "pci_device_id starts as a dos64_pci_match");

#define PCI_DEVICE(v, d)  .vendor = (v), .device = (d), .subvendor = PCI_ANY_ID, .subdevice = PCI_ANY_ID
#define PCI_VDEVICE(v, d) .vendor = PCI_VENDOR_ID_##v, .device = (d), .subvendor = PCI_ANY_ID, .subdevice = PCI_ANY_ID
#define PCI_DEVICE_CLASS(c, m)                                                                                  \
    .vendor = PCI_ANY_ID, .device = PCI_ANY_ID, .subvendor = PCI_ANY_ID, .subdevice = PCI_ANY_ID, .class = (c), \
    .class_mask = (m)
/// The driver's table of IDs goes in its .SYS's .hwids section, for INSTALLHW (D175).
#define DOS64_HWIDS_KIND_pci            DOS64_HWIDS_PCI
#define MODULE_DEVICE_TABLE(type, name) DOS64_DRIVER_HWIDS(DOS64_HWIDS_KIND_##type, name)
#define MODULE_LICENSE(x)
#define MODULE_AUTHOR(x)
#define MODULE_DESCRIPTION(x)
#define MODULE_VERSION(x)
#define MODULE_FIRMWARE(x)

#define PCI_VENDOR_ID_REDHAT_QUMRANET 0x1AF4
#define PCI_VENDOR_ID_INTEL           0x8086
#define PCI_VENDOR_ID_REALTEK         0x10EC

#define PCI_COMMAND         0x04
#define PCI_COMMAND_IO      0x1
#define PCI_COMMAND_MEMORY  0x2
#define PCI_COMMAND_MASTER  0x4
#define PCI_STATUS          0x06
#define PCI_STATUS_CAP_LIST 0x10
#define PCI_CAPABILITY_LIST 0x34
#define PCI_CAP_ID_MSI      0x05
#define PCI_CAP_ID_VNDR     0x09
#define PCI_CAP_ID_EXP      0x10
#define PCI_CAP_ID_MSIX     0x11

#define IORESOURCE_IO  0x100
#define IORESOURCE_MEM 0x200

struct pci_dev
{
    struct device dev;
    u16           vendor, device;
    u16           subsystem_vendor, subsystem_device;
    u32 class;  ///< Class, subclass and interface, as Linux keeps them.
    u8                          revision;
    unsigned int                irq;           ///< DOS64's: the function's index plus one, which request_irq() takes.
    u32                         index;         ///< The kernel's index of the function.
    bool                        msix_enabled;  ///< request_irq() got MSI-X,
    bool                        msi_enabled;   ///< or MSI; neither when it polls.
    bool                        intx_enabled;  ///< Or its INTx line, routed by ACPI's _PRT.
    u8                          bars_used;     ///< DOS64's: the BARs the driver mapped, for the announcement.
    char                        name[16];
    const struct pci_device_id *id;
    struct pci_driver          *driver;
    struct pci_dev             *next;
};

struct pci_driver
{
    const char                 *name;
    const struct pci_device_id *id_table;
    int (*probe)(struct pci_dev *device, const struct pci_device_id *id);
    void (*remove)(struct pci_dev *device);
    void (*shutdown)(struct pci_dev *device);
};

/**
 * Probes every PCI function that @p driver's table matches and no driver has. Unlike Linux's, it gives the number of
 * cards the driver took, so that DriverEntry can refuse to stay without one, or a negated errno when there is none.
 */
int  pci_register_driver(struct pci_driver *driver);
void pci_unregister_driver(struct pci_driver *driver);

static inline int pci_enable_device(struct pci_dev *pdev)
{
    dos64k_pci_enable(pdev->index);
    return 0;
}

#define pci_enable_device_mem pci_enable_device

static inline void pci_disable_device(struct pci_dev *pdev) { (void)pdev; }

static inline void pci_set_master(struct pci_dev *pdev) { dos64k_pci_enable(pdev->index); }

static inline void pci_clear_master(struct pci_dev *pdev) { (void)pdev; }

static inline int pci_request_regions(struct pci_dev *pdev, const char *name)
{
    (void)pdev, (void)name;
    return 0;
}

static inline void pci_release_regions(struct pci_dev *pdev) { (void)pdev; }

#define pci_request_selected_regions(p, b, n) pci_request_regions(p, n)
#define pci_release_selected_regions(p, b)    pci_release_regions(p)

static inline void pci_set_drvdata(struct pci_dev *pdev, void *data) { pdev->dev.driver_data = data; }

static inline void *pci_get_drvdata(struct pci_dev *pdev) { return pdev->dev.driver_data; }

static inline struct pci_dev *to_pci_dev(struct device *device) { return container_of(device, struct pci_dev, dev); }

resource_size_t pci_resource_start(struct pci_dev *pdev, int bar);
resource_size_t pci_resource_len(struct pci_dev *pdev, int bar);
unsigned long   pci_resource_flags(struct pci_dev *pdev, int bar);
void __iomem   *pci_iomap(struct pci_dev *pdev, int bar, unsigned long maximum);
void __iomem   *pci_iomap_range(struct pci_dev *pdev, int bar, unsigned long offset, unsigned long maximum);

static inline void pci_iounmap(struct pci_dev *pdev, void __iomem *address) { (void)pdev, (void)address; }

void __iomem *ioremap(resource_size_t physical, unsigned long bytes);

static inline void iounmap(volatile void __iomem *address) { (void)address; }

u8 pci_find_capability(struct pci_dev *pdev, int capability);
u8 pci_find_next_capability(struct pci_dev *pdev, u8 position, int capability);

static inline int pci_read_config_byte(struct pci_dev *pdev, int offset, u8 *value)
{
    *value = (u8)dos64k_pci_read(pdev->index, (u16)offset, 1);
    return 0;
}

static inline int pci_read_config_word(struct pci_dev *pdev, int offset, u16 *value)
{
    *value = (u16)dos64k_pci_read(pdev->index, (u16)offset, 2);
    return 0;
}

static inline int pci_read_config_dword(struct pci_dev *pdev, int offset, u32 *value)
{
    *value = dos64k_pci_read(pdev->index, (u16)offset, 4);
    return 0;
}

static inline int pci_write_config_byte(struct pci_dev *pdev, int offset, u8 value)
{
    dos64k_pci_write(pdev->index, (u16)offset, 1, value);
    return 0;
}

static inline int pci_write_config_word(struct pci_dev *pdev, int offset, u16 value)
{
    dos64k_pci_write(pdev->index, (u16)offset, 2, value);
    return 0;
}

static inline int pci_write_config_dword(struct pci_dev *pdev, int offset, u32 value)
{
    dos64k_pci_write(pdev->index, (u16)offset, 4, value);
    return 0;
}

/// Interrupts: MSI-X or MSI when the card has it, else polled (dos64k_pci_interrupt).

typedef enum
{
    IRQ_NONE        = 0,
    IRQ_HANDLED     = 1,
    IRQ_WAKE_THREAD = 2,
} irqreturn_t;

typedef irqreturn_t (*irq_handler_t)(int irq, void *context);

#define IRQF_SHARED       0x80
#define PCI_IRQ_LEGACY    1
#define PCI_IRQ_INTX      1
#define PCI_IRQ_MSI       2
#define PCI_IRQ_MSIX      4
#define PCI_IRQ_ALL_TYPES 7

int  request_irq(unsigned int irq, irq_handler_t handler, unsigned long flags, const char *name, void *context);
void free_irq(unsigned int irq, void *context);

static inline int pci_alloc_irq_vectors(struct pci_dev *pdev, unsigned min, unsigned max, unsigned flags)
{
    (void)pdev, (void)max, (void)flags;
    return (int)min;
}

static inline void pci_free_irq_vectors(struct pci_dev *pdev) { (void)pdev; }

static inline int pci_irq_vector(struct pci_dev *pdev, unsigned int number)
{
    (void)number;
    return (int)pdev->irq;
}

static inline int pci_enable_msi(struct pci_dev *pdev)
{
    (void)pdev;
    return 0;
}

static inline void pci_disable_msi(struct pci_dev *pdev) { (void)pdev; }

static inline void synchronize_irq(unsigned int irq) { (void)irq; }

static inline void disable_irq(unsigned int irq) { (void)irq; }

static inline void enable_irq(unsigned int irq) { (void)irq; }

/// Timers and work, from the kernel's deferred work.

struct timer_list
{
    void (*function)(struct timer_list *timer);
    unsigned long expires;
    int           id;  ///< The kernel's timer, or -1.
    bool          pending;
};

void timer_setup(struct timer_list *timer, void (*function)(struct timer_list *), unsigned int flags);
int  mod_timer(struct timer_list *timer, unsigned long expires);
int  del_timer(struct timer_list *timer);
#define del_timer_sync                     del_timer
#define timer_delete                       del_timer
#define timer_delete_sync                  del_timer
#define timer_pending(t)                   ((t)->pending)
#define from_timer(variable, timer, field) container_of(timer, __typeof__(*variable), field)

struct work_struct
{
    void (*function)(struct work_struct *work);
    bool pending;
};

struct delayed_work
{
    struct work_struct work;
    struct timer_list  timer;
};

#define INIT_WORK(w, f) ((w)->function = (f), (w)->pending = false)
bool schedule_work(struct work_struct *work);

static inline bool cancel_work_sync(struct work_struct *work)
{
    bool was      = work->pending;
    work->pending = false;
    return was;
}

void INIT_DELAYED_WORK(struct delayed_work *work, void (*function)(struct work_struct *));
bool schedule_delayed_work(struct delayed_work *work, unsigned long delay);
bool cancel_delayed_work_sync(struct delayed_work *work);
#define cancel_delayed_work cancel_delayed_work_sync
#define to_delayed_work(w)  container_of(w, struct delayed_work, work)

/// Firmware: files in \\DOS64\\FIRMWARE on the boot drive, as linux-firmware lays them out (D134).

struct firmware
{
    size_t    size;
    const u8 *data;
};

/** Reads firmware file @p name, such as "rtl_nic/rtl8125b-2.fw": 0, or -ENOENT when it is not there. */
int  request_firmware(const struct firmware **firmware, const char *name, struct device *device);
void release_firmware(const struct firmware *firmware);

#define firmware_request_nowarn(f, n, d) request_firmware(f, n, d)

/// Socket buffers: one physically contiguous piece each.

#define NET_IP_ALIGN 2
#define NET_SKB_PAD  32

struct skb_shared_info
{ u8 nr_frags; };

struct net_device;

struct sk_buff
{
    unsigned char         *head;  ///< The buffer, of size bytes.
    unsigned char         *data;
    unsigned int           len;
    unsigned int           data_len;  ///< Always 0: no fragments.
    unsigned int           size;
    unsigned char         *mac_header;
    __be16                 protocol;
    u8                     ip_summed;
    u16                    queue_mapping;
    struct net_device     *dev;
    struct sk_buff        *next;
    struct skb_shared_info shared;
    char                   cb[48];  ///< For the driver.
};

#define CHECKSUM_NONE        0
#define CHECKSUM_UNNECESSARY 1
#define CHECKSUM_COMPLETE    2
#define CHECKSUM_PARTIAL     3

struct sk_buff *alloc_skb(unsigned int size, gfp_t flags);
struct sk_buff *netdev_alloc_skb(struct net_device *device, unsigned int length);
void            kfree_skb(struct sk_buff *skb);
#define dev_alloc_skb(length)                  netdev_alloc_skb(NULL, length)
#define netdev_alloc_skb_ip_align(device, len) dos64_alloc_skb_aligned(device, len)
#define napi_alloc_skb(napi, length)           dos64_alloc_skb_aligned((napi)->dev, length)
#define dev_kfree_skb(skb)                     kfree_skb(skb)
#define dev_kfree_skb_any(skb)                 kfree_skb(skb)
#define dev_kfree_skb_irq(skb)                 kfree_skb(skb)
#define dev_consume_skb_any(skb)               kfree_skb(skb)
#define dev_consume_skb_irq(skb)               kfree_skb(skb)
#define consume_skb(skb)                       kfree_skb(skb)
#define napi_consume_skb(skb, budget)          kfree_skb(skb)
struct sk_buff *dos64_alloc_skb_aligned(struct net_device *device, unsigned int length);

static inline unsigned char *skb_tail_pointer(const struct sk_buff *skb) { return skb->data + skb->len; }

static inline unsigned int skb_headroom(const struct sk_buff *skb) { return (unsigned)(skb->data - skb->head); }

static inline unsigned int skb_tailroom(const struct sk_buff *skb) { return skb->size - skb_headroom(skb) - skb->len; }

static inline unsigned int skb_headlen(const struct sk_buff *skb) { return skb->len; }

static inline bool skb_is_nonlinear(const struct sk_buff *skb)
{
    (void)skb;
    return false;
}

static inline struct skb_shared_info *skb_shinfo(struct sk_buff *skb) { return &skb->shared; }

static inline void skb_reserve(struct sk_buff *skb, int length) { skb->data += length; }

static inline void *skb_put(struct sk_buff *skb, unsigned int length)
{
    unsigned char *tail = skb_tail_pointer(skb);

    skb->len += length;
    return tail;
}

static inline void *skb_put_data(struct sk_buff *skb, const void *data, unsigned int length)
{ return memcpy(skb_put(skb, length), data, length); }

static inline void *skb_push(struct sk_buff *skb, unsigned int length)
{
    skb->data -= length;
    skb->len += length;
    return skb->data;
}

static inline void *skb_pull(struct sk_buff *skb, unsigned int length)
{
    if(length > skb->len) return NULL;

    skb->len -= length;
    return skb->data += length;
}

static inline void skb_trim(struct sk_buff *skb, unsigned int length)
{
    if(skb->len > length) skb->len = length;
}

static inline void skb_copy_to_linear_data(struct sk_buff *skb, const void *from, unsigned int length)
{ memcpy(skb->data, from, length); }

static inline void skb_copy_from_linear_data(const struct sk_buff *skb, void *to, unsigned int length)
{ memcpy(to, skb->data, length); }

static inline int skb_padto(struct sk_buff *skb, unsigned int length)
{
    if(skb->len < length)
    {
        if(skb_tailroom(skb) < length - skb->len) return -ENOMEM;

        memset(skb_put(skb, length - skb->len), 0, length - skb->len);
    }

    return 0;
}

#define skb_checksum_none_assert(skb) ((void)(skb))
#define skb_tx_timestamp(skb)         ((void)(skb))
#define skb_record_rx_queue(skb, q)   ((void)(skb))
#define skb_get_queue_mapping(skb)    0

/// Ethernet.

#define ETH_ALEN      6
#define ETH_HLEN      14
#define ETH_ZLEN      60
#define ETH_DATA_LEN  1500
#define ETH_FRAME_LEN 1514
#define ETH_FCS_LEN   4
#define VLAN_HLEN     4
#define ETH_P_IP      0x0800
#define ETH_P_ARP     0x0806
#define ETH_P_IPV6    0x86DD
#define ETH_P_8021Q   0x8100

static inline bool is_zero_ether_addr(const u8 *a) { return !(a[0] | a[1] | a[2] | a[3] | a[4] | a[5]); }

static inline bool is_multicast_ether_addr(const u8 *a) { return a[0] & 1; }

static inline bool is_broadcast_ether_addr(const u8 *a) { return (a[0] & a[1] & a[2] & a[3] & a[4] & a[5]) == 0xFF; }

static inline bool is_valid_ether_addr(const u8 *a) { return !is_multicast_ether_addr(a) && !is_zero_ether_addr(a); }

static inline void ether_addr_copy(u8 *to, const u8 *from) { memcpy(to, from, ETH_ALEN); }

static inline bool ether_addr_equal(const u8 *a, const u8 *b) { return !memcmp(a, b, ETH_ALEN); }

void eth_random_addr(u8 *address);

static inline int eth_skb_pad(struct sk_buff *skb) { return skb_padto(skb, ETH_ZLEN); }

/// Network devices.

typedef enum
{
    NETDEV_TX_OK   = 0,
    NETDEV_TX_BUSY = 0x10,
} netdev_tx_t;

#define IFF_UP        0x1
#define IFF_BROADCAST 0x2
#define IFF_PROMISC   0x100
#define IFF_ALLMULTI  0x200
#define IFF_MULTICAST 0x1000

#define NETIF_F_SG      BIT(0)
#define NETIF_F_IP_CSUM BIT(1)
#define NETIF_F_HW_CSUM BIT(3)
#define NETIF_F_RXCSUM  BIT(4)
#define NETIF_F_HIGHDMA BIT(5)
typedef u64 netdev_features_t;

struct net_device_stats
{
    unsigned long rx_packets, tx_packets, rx_bytes, tx_bytes;
    unsigned long rx_errors, tx_errors, rx_dropped, tx_dropped;
    unsigned long multicast, collisions;
    unsigned long rx_length_errors, rx_over_errors, rx_crc_errors, rx_frame_errors, rx_fifo_errors, rx_missed_errors;
    unsigned long tx_aborted_errors, tx_carrier_errors, tx_fifo_errors, tx_heartbeat_errors, tx_window_errors;
};

struct net_device;

struct sockaddr
{
    u16  sa_family;
    char sa_data[14];
};

struct net_device_ops
{
    int (*ndo_open)(struct net_device *device);
    int (*ndo_stop)(struct net_device *device);
    netdev_tx_t (*ndo_start_xmit)(struct sk_buff *skb, struct net_device *device);
    void (*ndo_set_rx_mode)(struct net_device *device);
    int (*ndo_set_mac_address)(struct net_device *device, void *address);
    int (*ndo_validate_addr)(struct net_device *device);
    int (*ndo_change_mtu)(struct net_device *device, int mtu);
    void (*ndo_tx_timeout)(struct net_device *device, unsigned int queue);
    void (*ndo_get_stats64)(struct net_device *device, void *stats);
};

struct ethtool_ops;

struct napi_struct
{
    struct net_device *dev;
    int (*poll)(struct napi_struct *napi, int budget);
    int  weight;
    bool scheduled;
    bool enabled;
    int  retry;  ///< The kernel's timer that runs the poll when the deferred work queue was full, or -1.
};

#define NAPI_POLL_WEIGHT 64

struct net_device
{
    char                         name[16];
    unsigned char                dev_addr[ETH_ALEN];
    unsigned char                perm_addr[ETH_ALEN];
    unsigned int                 mtu, min_mtu, max_mtu;
    unsigned int                 flags;
    netdev_features_t            features, hw_features;
    unsigned short               hard_header_len;
    unsigned int                 watchdog_timeo;
    int                          irq;
    const struct net_device_ops *netdev_ops;
    const struct ethtool_ops    *ethtool_ops;
    struct net_device_stats      stats;
    struct device                dev;
    struct device               *parent;
    dos64_net_device             dos64;       ///< What the kernel knows of it.
    const char                  *dos64_card;  ///< DOS64's: the card's name, for the announcement.
    struct napi_struct          *dos64_napi;  ///< DOS64's: the NAPI context netif_napi_add() gave it, polled at open.
    bool                         registered, running, queue_stopped, carrier;
    void                        *priv;
};

struct net_device *alloc_etherdev(int private_bytes);
#define alloc_etherdev_mq(bytes, queues) alloc_etherdev(bytes)
void free_netdev(struct net_device *device);

static inline void *netdev_priv(const struct net_device *device) { return device->priv; }

#define SET_NETDEV_DEV(net, d) ((net)->parent = (d), (net)->dev.name = (d)->name)
int  register_netdev(struct net_device *device);
void unregister_netdev(struct net_device *device);
void eth_hw_addr_set(struct net_device *device, const u8 *address);

static inline void eth_hw_addr_random(struct net_device *device)
{
    u8 address[ETH_ALEN];

    eth_random_addr(address);
    eth_hw_addr_set(device, address);
}

#define dev_addr_set eth_hw_addr_set

static inline bool netif_running(const struct net_device *device) { return device->running; }

void netif_carrier_on(struct net_device *device);
void netif_carrier_off(struct net_device *device);

static inline bool netif_carrier_ok(const struct net_device *device) { return device->carrier; }

static inline void netif_start_queue(struct net_device *device) { device->queue_stopped = false; }

static inline void netif_stop_queue(struct net_device *device) { device->queue_stopped = true; }

void netif_wake_queue(struct net_device *device);

static inline bool netif_queue_stopped(const struct net_device *device) { return device->queue_stopped; }

#define netif_tx_start_all_queues netif_start_queue
#define netif_tx_stop_all_queues  netif_stop_queue
#define netif_tx_wake_all_queues  netif_wake_queue
#define netif_tx_disable          netif_stop_queue

static inline void netif_device_attach(struct net_device *device) { (void)device; }

static inline void netif_device_detach(struct net_device *device) { (void)device; }

static inline void netif_trans_update(struct net_device *device) { (void)device; }

#define netdev_err(device, format, ...)  dos64k_log("%s: " format, (device)->name, ##__VA_ARGS__)
#define netdev_warn(device, format, ...) dos64k_log("%s: " format, (device)->name, ##__VA_ARGS__)
#define netdev_info(device, format, ...) dos64k_log("%s: " format, (device)->name, ##__VA_ARGS__)
#define netdev_dbg(device, format, ...) \
    do                                  \
    {                                   \
    } while(0)
#define netif_err(priv, type, device, format, ...)  netdev_err(device, format, ##__VA_ARGS__)
#define netif_info(priv, type, device, format, ...) netdev_info(device, format, ##__VA_ARGS__)
#define netif_dbg(priv, type, device, format, ...) \
    do                                             \
    {                                              \
    } while(0)

/** Finds the protocol of a received frame, and pulls its Ethernet header, as Linux's does. */
__be16 eth_type_trans(struct sk_buff *skb, struct net_device *device);

/** Hands the kernel a received frame, from its Ethernet header; the buffer is freed. */
int netif_receive_skb(struct sk_buff *skb);
#define netif_rx(skb)               netif_receive_skb(skb)
#define napi_gro_receive(napi, skb) netif_receive_skb(skb)

void netif_napi_add(struct net_device *device, struct napi_struct *napi, int (*poll)(struct napi_struct *, int));
#define netif_napi_add_weight(d, n, p, w) netif_napi_add(d, n, p)

void napi_disable(struct napi_struct *napi);

static inline void netif_napi_del(struct napi_struct *napi) { napi_disable(napi); }

static inline void napi_enable(struct napi_struct *napi) { napi->enabled = true; }

bool napi_schedule_prep(struct napi_struct *napi);
void __napi_schedule(struct napi_struct *napi);

static inline void napi_schedule(struct napi_struct *napi)
{
    if(napi_schedule_prep(napi)) __napi_schedule(napi);
}

#define napi_schedule_irqoff   napi_schedule
#define __napi_schedule_irqoff __napi_schedule
bool napi_complete_done(struct napi_struct *napi, int done);

static inline bool napi_complete(struct napi_struct *napi) { return napi_complete_done(napi, 0); }

/// The module: DriverEntry, for one PCI driver.

/// True when the command line has /Q: the driver does not announce its cards on the console (D135).
extern bool dos64_quiet;

/** A switch of one driver's own, beyond /Q, as TG3.SYS's /NOMSI: its name, without the slash, and what it sets. */
typedef struct
{
    const char *name;
    bool       *set;
} dos64_switch;

/**
 * Reads the switches of the driver's command line: /Q, which every driver takes, and @p own, the driver's, which ends
 * with an entry without a name, or NULL. Anything else is an error, about which the driver says nothing: false then,
 * and DriverEntry returns DOS64_E_INVALID_PARAMETER, which the kernel tells the user of (D279).
 */
bool dos64_parse_arguments(const char *arguments, const dos64_switch *own);

/**
 * Defines DriverEntry for @p driver: it reads the command line, registers the driver, and refuses to stay when no card
 * is found, as Linux's module_pci_driver() registers a driver at load. A driver names its own switches with
 * DOS64_LINK_SWITCHES, an array of dos64_switch, and the oldest driver ABI it works with with DOS64_LINK_ABI.
 */
#ifndef DOS64_LINK_NAME
#define DOS64_LINK_NAME DRV_NAME
#endif

/// ABI 5 brought reading a card's firmware and lines on the console, which linux.c uses.
#ifndef DOS64_LINK_ABI
#define DOS64_LINK_ABI 5
#endif

#ifndef DOS64_LINK_SWITCHES
#define DOS64_LINK_SWITCHES NULL
#endif

#define module_pci_driver(driver)                                                                           \
    const char dos64_link_name[] = DOS64_LINK_NAME;                                                         \
    int        DriverEntry(const dos64_driver_info *info)                                                   \
    {                                                                                                       \
        if(info->abi < DOS64_LINK_ABI)                                                                      \
        {                                                                                                   \
            dos64k_print("%s.SYS: needs a DOS64 kernel of driver ABI %u or later; this one is of ABI %u",   \
                         dos64_link_name, (unsigned)DOS64_LINK_ABI, info->abi);                             \
            return -DOS64_E_NOT_SUPPORTED;                                                                  \
        }                                                                                                   \
        if(!dos64_parse_arguments(info->arguments, DOS64_LINK_SWITCHES)) return -DOS64_E_INVALID_PARAMETER; \
        int cards = pci_register_driver(&(driver));                                                         \
        if(cards <= 0) dos64k_log("%s: no card found", (driver).name);                                      \
        return cards > 0 ? 0 : -DOS64_E_FILE_NOT_FOUND;                                                     \
    }

#endif  // DOS64_LINUX_COMPAT_H
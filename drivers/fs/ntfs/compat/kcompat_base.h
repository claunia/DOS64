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
 * @file kcompat_base.h
 * @brief Types, compiler helpers, byte order, bits, lists, atomics, locks, errors and strings for Linux's NTFS.
 *
 * Part of kcompat.h. The reader is single threaded, so the atomics are plain operations and the locks do nothing.
 * DOS64 runs on little-endian x86-64 only, so the byte order conversions are identities.
 */

#ifndef DOS64_NTFS_KCOMPAT_BASE_H
#define DOS64_NTFS_KCOMPAT_BASE_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KBUILD_MODNAME "ntfs"

/* Types. */

typedef int8_t             s8;
typedef uint8_t            u8;
typedef int16_t            s16;
typedef uint16_t           u16;
typedef int32_t            s32;
typedef uint32_t           u32;
typedef long long          s64;
typedef unsigned long long u64;
typedef int8_t             __s8;
typedef uint8_t            __u8;
typedef int16_t            __s16;
typedef uint16_t           __u16;
typedef int32_t            __s32;
typedef uint32_t           __u32;
typedef long long          __s64;
typedef unsigned long long __u64;
typedef uint16_t           __le16;
typedef uint32_t           __le32;
typedef unsigned long long __le64;
typedef uint16_t           __be16;
typedef uint32_t           __be32;
typedef uint64_t           __be64;
typedef uint16_t           sle16;
typedef uint32_t           sle32;
typedef uint64_t           sle64;
typedef long long          loff_t;
typedef unsigned long      pgoff_t;
typedef unsigned long long sector_t;
typedef unsigned long long blkcnt_t;
typedef long               ssize_t;
typedef unsigned short     umode_t;
typedef unsigned int       gfp_t;
typedef unsigned int       fmode_t;
typedef unsigned int       blk_opf_t;
typedef unsigned char      blk_status_t;
typedef long long          time64_t;
typedef unsigned int       uid_t;
typedef unsigned int       gid_t;
typedef unsigned int       dev_t;
typedef unsigned int       errseq_t;
typedef uintptr_t          phys_addr_t;
typedef long long          ktime_t;

typedef struct
{
    uid_t val;
} kuid_t;

typedef struct
{
    gid_t val;
} kgid_t;

typedef struct
{
    int counter;
} atomic_t;

typedef struct
{
    long long counter;
} atomic64_t;

typedef struct
{
    long counter;
} atomic_long_t;

typedef struct
{
    int dummy;
} spinlock_t, rwlock_t, seqlock_t;

struct mutex
{ int dummy; };

struct rw_semaphore
{ int dummy; };

struct lock_class_key
{ int dummy; };

struct timespec64
{
    time64_t tv_sec;
    long     tv_nsec;
};

struct qstr
{
    const unsigned char *name;
    u32                  len;
    u32                  hash;
};

/* Compiler. */

#undef __always_inline
#define __always_inline inline __attribute__((always_inline))
#define noinline        __attribute__((noinline))
#define __printf(a, b)  __attribute__((format(printf, a, b)))
#define __packed        __attribute__((packed))
#define __aligned(x)    __attribute__((aligned(x)))
#define __maybe_unused  __attribute__((unused))
#define __always_unused __attribute__((unused))
#define __must_check    __attribute__((warn_unused_result))
#define __cold          __attribute__((cold))
#define __pure          __attribute__((pure))
#define __noreturn      __attribute__((noreturn))
#define __weak          __attribute__((weak))
#define __force
#define __user
#define __iomem
#define __rcu
#define __bitwise
#define __init
#define __exit
#define __read_mostly
#define __counted_by(m)
#define __nonstring
#define __acquires(x)
#define __releases(x)
#define __must_hold(x)
#define fallthrough             __attribute__((fallthrough))
#define likely(x)               __builtin_expect(!!(x), 1)
#define unlikely(x)             __builtin_expect(!!(x), 0)
#define barrier()               __asm__ __volatile__("" ::: "memory")
#define READ_ONCE(x)            (*(const volatile __typeof__(x) *)&(x))
#define WRITE_ONCE(x, v)        (*(volatile __typeof__(x) *)&(x) = (v))
#define smp_mb()                barrier()
#define smp_rmb()               barrier()
#define smp_wmb()               barrier()
#define smp_mb__after_atomic()  barrier()
#define smp_mb__before_atomic() barrier()
#define cpu_relax()             barrier()
#define might_sleep() \
    do                \
    {                 \
    } while(0)
#define cond_resched() \
    do                 \
    {                  \
    } while(0)
#define lockdep_off() \
    do                \
    {                 \
    } while(0)
#define lockdep_on() \
    do               \
    {                \
    } while(0)
#define lockdep_set_class(l, k) \
    do                          \
    {                           \
        (void)(l);              \
        (void)(k);              \
    } while(0)
#define lockdep_assert_held(l) \
    do { (void)(l); } while(0)
#define lockdep_assert_held_write(l) \
    do { (void)(l); } while(0)
#define unreachable()       __builtin_unreachable()
#define __same_type(a, b)   __builtin_types_compatible_p(__typeof__(a), __typeof__(b))
#define typeof_member(T, m) __typeof__(((T *)0)->m)
#define sizeof_field(T, m)  sizeof(((T *)0)->m)
#define offsetofend(T, m)   (offsetof(T, m) + sizeof_field(T, m))
#define __stringify_1(x)    #x
#define __stringify(x)      __stringify_1(x)

#define container_of(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))
#define static_assert(e, ...)           _Static_assert(e, #e)
#define BUILD_BUG_ON(e)                 ((void)sizeof(char[1 - 2 * !!(e)]))
#define BUILD_BUG_ON_ZERO(e)            ((int)(sizeof(struct { int : (-!!(e)); })))
#define EXPORT_SYMBOL(s)
#define EXPORT_SYMBOL_GPL(s)
#define MODULE_LICENSE(s)
#define MODULE_AUTHOR(s)
#define MODULE_DESCRIPTION(s)
#define MODULE_VERSION(s)
#define MODULE_ALIAS_FS(s)
#define MODULE_IMPORT_NS(s)
#define MODULE_PARM_DESC(a, b)
#define module_param(a, b, c)
/* The driver's initialisation and exit, given names the reader calls. */
#define module_init(f) \
    int dos64_ntfs_module_init(void) { return f(); }
#define module_exit(f) \
    void dos64_ntfs_module_exit(void) { f(); }
#define THIS_MODULE ((struct module *)0)

struct module;

/* Arithmetic. */

#define min(a, b)             ((a) < (b) ? (a) : (b))
#define max(a, b)             ((a) > (b) ? (a) : (b))
#define min3(a, b, c)         min(min(a, b), c)
#define max3(a, b, c)         max(max(a, b), c)
#define min_t(t, a, b)        ((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define max_t(t, a, b)        ((t)(a) > (t)(b) ? (t)(a) : (t)(b))
#define umin(a, b)            min_t(unsigned long long, a, b)
#define umax(a, b)            max_t(unsigned long long, a, b)
#define clamp(v, lo, hi)      min(max(v, lo), hi)
#define clamp_t(t, v, lo, hi) min_t(t, max_t(t, v, lo), hi)
#define clamp_val(v, lo, hi)  clamp_t(__typeof__(v), v, lo, hi)
#define abs(x)                ((x) < 0 ? -(x) : (x))
#define swap(a, b)                           \
    do                                       \
    {                                        \
        __typeof__(a) swap_tmp_ = (a);       \
        (a)                     = (b);       \
        (b)                     = swap_tmp_; \
    } while(0)
#define ARRAY_SIZE(a)            (sizeof(a) / sizeof((a)[0]))
#define DIV_ROUND_UP(n, d)       (((n) + (d) - 1) / (d))
#define DIV_ROUND_UP_ULL(n, d)   ((unsigned long long)DIV_ROUND_UP((unsigned long long)(n), (d)))
#define DIV_ROUND_DOWN_ULL(n, d) ((unsigned long long)(n) / (d))
#define roundup(x, y)            ((((x) + ((y) - 1)) / (y)) * (y))
#define rounddown(x, y)          ((x) - ((x) % (y)))
#define __round_mask(x, y)       ((__typeof__(x))((y) - 1))
#define round_up(x, y)           ((((x) - 1) | __round_mask(x, y)) + 1)
#define round_down(x, y)         ((x) & ~__round_mask(x, y))
#define ALIGN(x, a)              (((x) + ((__typeof__(x))(a) - 1)) & ~((__typeof__(x))(a) - 1))
#define ALIGN_DOWN(x, a)         ((x) & ~((__typeof__(x))(a) - 1))
#define IS_ALIGNED(x, a)         (((x) & ((__typeof__(x))(a) - 1)) == 0)
#define PTR_ALIGN(p, a)          ((__typeof__(p))ALIGN((uintptr_t)(p), (a)))
#define is_power_of_2(n)         ((n) != 0 && (((n) & ((n) - 1)) == 0))
#define U8_MAX                   ((u8)~0U)
#define U16_MAX                  ((u16)~0U)
#define U32_MAX                  ((u32)~0U)
#define U64_MAX                  ((u64)~0ULL)
#define S8_MAX                   ((s8)(U8_MAX >> 1))
#define S16_MAX                  ((s16)(U16_MAX >> 1))
#define S32_MAX                  ((s32)(U32_MAX >> 1))
#define S64_MAX                  ((s64)(U64_MAX >> 1))
#define S64_MIN                  (-S64_MAX - 1)
#define INT_MAX                  ((int)(~0U >> 1))
#define INT_MIN                  (-INT_MAX - 1)
#define UINT_MAX                 (~0U)
#define LONG_MAX                 ((long)(~0UL >> 1))
#define ULONG_MAX                (~0UL)
#define LLONG_MAX                ((long long)(~0ULL >> 1))
#define ULLONG_MAX               (~0ULL)
#define SIZE_MAX_K               (~(size_t)0)
#define LLONG_MIN                (-LLONG_MAX - 1)

static inline s64 div_s64_rem(s64 dividend, s32 divisor, s32 *remainder)
{
    *remainder = (s32)(dividend % divisor);
    return dividend / divisor;
}

static inline s64 div_s64(s64 dividend, s32 divisor) { return dividend / divisor; }

static inline u64 div_u64(u64 dividend, u32 divisor) { return dividend / divisor; }

static inline u64 div64_u64(u64 dividend, u64 divisor) { return dividend / divisor; }

static inline s64 div64_s64(s64 dividend, s64 divisor) { return dividend / divisor; }

static inline u64 div_u64_rem(u64 dividend, u32 divisor, u32 *remainder)
{
    *remainder = (u32)(dividend % divisor);
    return dividend / divisor;
}

#define do_div(n, base)                        \
    ({                                         \
        u32 do_div_rem_ = (u32)((n) % (base)); \
        (n)             = (n) / (base);        \
        do_div_rem_;                           \
    })

#define check_add_overflow(a, b, d) __builtin_add_overflow(a, b, d)
#define check_sub_overflow(a, b, d) __builtin_sub_overflow(a, b, d)
#define check_mul_overflow(a, b, d) __builtin_mul_overflow(a, b, d)

static inline size_t size_mul(size_t a, size_t b)
{
    size_t r;
    return __builtin_mul_overflow(a, b, &r) ? (size_t)-1 : r;
}

static inline size_t size_add(size_t a, size_t b)
{
    size_t r;
    return __builtin_add_overflow(a, b, &r) ? (size_t)-1 : r;
}

#define array_size(a, b)         size_mul(a, b)
#define array3_size(a, b, c)     size_mul(size_mul(a, b), c)
#define struct_size(p, m, n)     size_add(sizeof(*(p)), size_mul(sizeof(*(p)->m), n))
#define struct_size_t(T, m, n)   size_add(sizeof(T), size_mul(sizeof(((T *)0)->m[0]), n))
#define flex_array_size(p, m, n) size_mul(sizeof(*(p)->m), n)

/* Byte order. */

#define cpu_to_le16(x)       ((u16)(x))
#define cpu_to_le32(x)       ((u32)(x))
#define cpu_to_le64(x)       ((u64)(x))
#define le16_to_cpu(x)       ((u16)(x))
#define le32_to_cpu(x)       ((u32)(x))
#define le64_to_cpu(x)       ((u64)(x))
#define cpu_to_sle16(x)      ((u16)(x))
#define cpu_to_sle32(x)      ((u32)(x))
#define cpu_to_sle64(x)      ((u64)(x))
#define sle16_to_cpu(x)      ((s16)(x))
#define sle32_to_cpu(x)      ((s32)(x))
#define sle64_to_cpu(x)      ((s64)(x))
#define const_cpu_to_le16(x) ((u16)(x))
#define const_cpu_to_le32(x) ((u32)(x))
#define const_cpu_to_le64(x) ((u64)(x))
#define le16_to_cpup(p)      (*(const u16 *)(p))
#define le32_to_cpup(p)      (*(const u32 *)(p))
#define le64_to_cpup(p)      (*(const u64 *)(p))
#define le16_add_cpu(p, v)   (*(p) += (u16)(v))
#define le32_add_cpu(p, v)   (*(p) += (u32)(v))
#define le64_add_cpu(p, v)   (*(p) += (u64)(v))
#define cpu_to_be16(x)       __builtin_bswap16(x)
#define cpu_to_be32(x)       __builtin_bswap32(x)
#define be16_to_cpu(x)       __builtin_bswap16(x)
#define be32_to_cpu(x)       __builtin_bswap32(x)

#define DOS64_UNALIGNED_GET(T, p)                        \
    ({                                                   \
        T unaligned_v_;                                  \
        __builtin_memcpy(&unaligned_v_, (p), sizeof(T)); \
        unaligned_v_;                                    \
    })
#define DOS64_UNALIGNED_PUT(T, v, p)                     \
    do                                                   \
    {                                                    \
        T unaligned_v_ = (T)(v);                         \
        __builtin_memcpy((p), &unaligned_v_, sizeof(T)); \
    } while(0)
#define get_unaligned_le16(p)    DOS64_UNALIGNED_GET(u16, p)
#define get_unaligned_le32(p)    DOS64_UNALIGNED_GET(u32, p)
#define get_unaligned_le64(p)    DOS64_UNALIGNED_GET(u64, p)
#define put_unaligned_le16(v, p) DOS64_UNALIGNED_PUT(u16, v, p)
#define put_unaligned_le32(v, p) DOS64_UNALIGNED_PUT(u32, v, p)
#define put_unaligned_le64(v, p) DOS64_UNALIGNED_PUT(u64, v, p)
#define get_unaligned(p)         DOS64_UNALIGNED_GET(__typeof__(*(p)), p)
#define put_unaligned(v, p)      DOS64_UNALIGNED_PUT(__typeof__(*(p)), v, p)

/* Bits. */

#define BITS_PER_BYTE     8
#define BITS_PER_LONG     64
#define BIT(n)            (1UL << (n))
#define BIT_ULL(n)        (1ULL << (n))
#define BIT_MASK(n)       (1UL << ((n) % BITS_PER_LONG))
#define BIT_WORD(n)       ((n) / BITS_PER_LONG)
#define BITS_TO_LONGS(n)  DIV_ROUND_UP(n, BITS_PER_LONG)
#define GENMASK(h, l)     (((~0UL) << (l)) & (~0UL >> (BITS_PER_LONG - 1 - (h))))
#define GENMASK_ULL(h, l) (((~0ULL) << (l)) & (~0ULL >> (63 - (h))))

static inline bool test_bit(long nr, const volatile unsigned long *addr)
{ return (addr[BIT_WORD(nr)] >> (nr % BITS_PER_LONG)) & 1; }

static inline void set_bit(long nr, volatile unsigned long *addr) { addr[BIT_WORD(nr)] |= BIT_MASK(nr); }

static inline void clear_bit(long nr, volatile unsigned long *addr) { addr[BIT_WORD(nr)] &= ~BIT_MASK(nr); }

static inline bool test_and_set_bit(long nr, volatile unsigned long *addr)
{
    bool old = test_bit(nr, addr);
    set_bit(nr, addr);
    return old;
}

static inline bool test_and_clear_bit(long nr, volatile unsigned long *addr)
{
    bool old = test_bit(nr, addr);
    clear_bit(nr, addr);
    return old;
}

#define __set_bit(nr, addr)            set_bit(nr, addr)
#define __clear_bit(nr, addr)          clear_bit(nr, addr)
#define __test_and_set_bit(nr, addr)   test_and_set_bit(nr, addr)
#define __test_and_clear_bit(nr, addr) test_and_clear_bit(nr, addr)
#define clear_bit_unlock(nr, addr)     clear_bit(nr, addr)
#define test_and_set_bit_lock(nr, a)   test_and_set_bit(nr, a)

static inline int fls(unsigned int x) { return x ? 32 - __builtin_clz(x) : 0; }

static inline int fls64(u64 x) { return x ? 64 - __builtin_clzll(x) : 0; }

static inline int ffs(int x) { return __builtin_ffs(x); }

static inline unsigned long __ffs(unsigned long x) { return (unsigned long)__builtin_ctzl(x); }

static inline unsigned long __fls(unsigned long x) { return 63 - (unsigned long)__builtin_clzl(x); }

static inline unsigned long ffz(unsigned long x) { return __ffs(~x); }

static inline unsigned int hweight8(unsigned int x) { return (unsigned int)__builtin_popcount(x & 0xff); }

static inline unsigned int hweight32(unsigned int x) { return (unsigned int)__builtin_popcount(x); }

static inline unsigned long hweight64(u64 x) { return (unsigned long)__builtin_popcountll(x); }

static inline unsigned long hweight_long(unsigned long x) { return (unsigned long)__builtin_popcountl(x); }

#define ilog2(n)                ((int)(fls64((u64)(n)) - 1))
#define order_base_2(n)         ((n) > 1 ? ilog2((n) - 1) + 1 : 0)
#define roundup_pow_of_two(n)   (1UL << order_base_2(n))
#define rounddown_pow_of_two(n) (1UL << ilog2(n))

static inline unsigned long bitmap_weight(const unsigned long *src, unsigned int nbits)
{
    unsigned long w = 0;
    unsigned int  i;
    for(i = 0; i < nbits / BITS_PER_LONG; i++) w += hweight_long(src[i]);
    if(nbits % BITS_PER_LONG) w += hweight_long(src[i] & (~0UL >> (BITS_PER_LONG - nbits % BITS_PER_LONG)));
    return w;
}

unsigned long find_next_bit(const unsigned long *addr, unsigned long size, unsigned long offset);
unsigned long find_next_zero_bit(const unsigned long *addr, unsigned long size, unsigned long offset);
#define find_first_bit(a, s)      find_next_bit(a, s, 0)
#define find_first_zero_bit(a, s) find_next_zero_bit(a, s, 0)

/* Lists. */

struct list_head
{ struct list_head *next, *prev; };

struct hlist_node
{ struct hlist_node *next, **pprev; };

struct hlist_head
{ struct hlist_node *first; };

#define LIST_HEAD_INIT(name) {&(name), &(name)}
#define LIST_HEAD(name)      struct list_head name = LIST_HEAD_INIT(name)

static inline void INIT_LIST_HEAD(struct list_head *l)
{
    l->next = l;
    l->prev = l;
}

static inline void list_add_between_(struct list_head *n, struct list_head *prev, struct list_head *next)
{
    next->prev = n;
    n->next    = next;
    n->prev    = prev;
    prev->next = n;
}

static inline void list_add(struct list_head *n, struct list_head *head) { list_add_between_(n, head, head->next); }

static inline void list_add_tail(struct list_head *n, struct list_head *head)
{ list_add_between_(n, head->prev, head); }

static inline void list_del(struct list_head *e)
{
    e->next->prev = e->prev;
    e->prev->next = e->next;
    e->next       = e;
    e->prev       = e;
}

#define list_del_init(e) list_del(e)

static inline bool list_empty(const struct list_head *h) { return h->next == h; }

static inline void list_move_tail(struct list_head *e, struct list_head *head)
{
    list_del(e);
    list_add_tail(e, head);
}

#define list_entry(ptr, type, member)               container_of(ptr, type, member)
#define list_first_entry(ptr, type, member)         list_entry((ptr)->next, type, member)
#define list_last_entry(ptr, type, member)          list_entry((ptr)->prev, type, member)
#define list_first_entry_or_null(ptr, type, member) (list_empty(ptr) ? NULL : list_first_entry(ptr, type, member))
#define list_next_entry(pos, member)                list_entry((pos)->member.next, __typeof__(*(pos)), member)
#define list_for_each(pos, head)                    for(pos = (head)->next; pos != (head); pos = pos->next)
#define list_for_each_safe(pos, n, head) for(pos = (head)->next, n = pos->next; pos != (head); pos = n, n = pos->next)
#define list_for_each_entry(pos, head, member)                                          \
    for(pos = list_first_entry(head, __typeof__(*pos), member); &pos->member != (head); \
        pos = list_next_entry(pos, member))
#define list_for_each_entry_safe(pos, n, head, member)                                            \
    for(pos = list_first_entry(head, __typeof__(*pos), member), n = list_next_entry(pos, member); \
        &pos->member != (head); pos = n, n = list_next_entry(n, member))

/* Atomics, without other threads. */

#define ATOMIC_INIT(i)            {(i)}
#define atomic_read(v)            ((v)->counter)
#define atomic_set(v, i)          ((v)->counter = (i))
#define atomic_inc(v)             ((v)->counter++)
#define atomic_dec(v)             ((v)->counter--)
#define atomic_add(i, v)          ((v)->counter += (i))
#define atomic_sub(i, v)          ((v)->counter -= (i))
#define atomic_inc_return(v)      (++(v)->counter)
#define atomic_dec_return(v)      (--(v)->counter)
#define atomic_dec_and_test(v)    (--(v)->counter == 0)
#define atomic_inc_not_zero(v)    ((v)->counter ? ((v)->counter++, 1) : 0)
#define atomic64_read(v)          ((v)->counter)
#define atomic64_set(v, i)        ((v)->counter = (i))
#define atomic64_add(i, v)        ((v)->counter += (i))
#define atomic64_sub(i, v)        ((v)->counter -= (i))
#define atomic64_inc(v)           ((v)->counter++)
#define atomic64_dec(v)           ((v)->counter--)
#define atomic64_add_return(i, v) ((v)->counter += (i))
#define atomic64_sub_return(i, v) ((v)->counter -= (i))
#define atomic_long_read(v)       ((v)->counter)
#define atomic_long_set(v, i)     ((v)->counter = (i))
#define atomic_long_add(i, v)     ((v)->counter += (i))
#define atomic_long_sub(i, v)     ((v)->counter -= (i))
#define atomic_long_inc(v)        ((v)->counter++)
#define atomic_long_dec(v)        ((v)->counter--)

/* Locks, which do nothing in a single thread. */

#define DEFINE_SPINLOCK(n)            spinlock_t n
#define DEFINE_MUTEX(n)               struct mutex n
#define DECLARE_RWSEM(n)              struct rw_semaphore n
#define spin_lock_init(l)             ((void)(l))
#define spin_lock(l)                  ((void)(l))
#define spin_unlock(l)                ((void)(l))
#define spin_lock_irqsave(l, f)       ((void)(l), (f) = 0)
#define spin_unlock_irqrestore(l, f)  ((void)(l), (void)(f))
#define spin_lock_irq(l)              ((void)(l))
#define spin_unlock_irq(l)            ((void)(l))
#define spin_lock_bh(l)               ((void)(l))
#define spin_unlock_bh(l)             ((void)(l))
#define rwlock_init(l)                ((void)(l))
#define read_lock(l)                  ((void)(l))
#define read_unlock(l)                ((void)(l))
#define write_lock(l)                 ((void)(l))
#define write_unlock(l)               ((void)(l))
#define read_lock_irqsave(l, f)       ((void)(l), (f) = 0)
#define read_unlock_irqrestore(l, f)  ((void)(l), (void)(f))
#define write_lock_irqsave(l, f)      ((void)(l), (f) = 0)
#define write_unlock_irqrestore(l, f) ((void)(l), (void)(f))
#define mutex_init(m)                 ((void)(m))
#define mutex_destroy(m)              ((void)(m))
#define mutex_lock(m)                 ((void)(m))
#define mutex_lock_nested(m, c)       ((void)(m), (void)(c))
#define mutex_unlock(m)               ((void)(m))
#define mutex_trylock(m)              ((void)(m), 1)
#define mutex_is_locked(m)            ((void)(m), 1)
#define init_rwsem(s)                 ((void)(s))
#define down_read(s)                  ((void)(s))
#define down_read_nested(s, c)        ((void)(s), (void)(c))
#define up_read(s)                    ((void)(s))
#define down_write(s)                 ((void)(s))
#define down_write_nested(s, c)       ((void)(s), (void)(c))
#define up_write(s)                   ((void)(s))
#define down_read_trylock(s)          ((void)(s), 1)
#define down_write_trylock(s)         ((void)(s), 1)
#define downgrade_write(s)            ((void)(s))
#define rwsem_is_locked(s)            ((void)(s), 1)
#define local_irq_save(f)             ((f) = 0)
#define local_irq_restore(f)          ((void)(f))
#define preempt_disable() \
    do                    \
    {                     \
    } while(0)
#define preempt_enable() \
    do                   \
    {                    \
    } while(0)
#define rcu_read_lock() \
    do                  \
    {                   \
    } while(0)
#define rcu_read_unlock() \
    do                    \
    {                     \
    } while(0)

/* Errors. */

#define EPERM        1
#define ENOENT       2
#define ESRCH        3
#define EINTR        4
#define EIO          5
#define ENXIO        6
#define E2BIG        7
#define EBADF        9
#define EAGAIN       11
#define ENOMEM       12
#define EACCES       13
#define EFAULT       14
#define EBUSY        16
#define EEXIST       17
#define EXDEV        18
#define ENODEV       19
#define ENOTDIR      20
#define EISDIR       21
#define EINVAL       22
#define ENFILE       23
#define EMFILE       24
#define ENOTTY       25
#define EFBIG        27
#define ENOSPC       28
#define ESPIPE       29
#define EROFS        30
#define EMLINK       31
#define ERANGE       34
#define EDEADLK      35
#define ENAMETOOLONG 36
#define ENOLCK       37
#define ENOSYS       38
#define ENOTEMPTY    39
#define ELOOP        40
#define ENOMSG       42
#define ENODATA      61
#define EOVERFLOW    75
#define EILSEQ       84
#define EUSERS       87
#define EOPNOTSUPP   95
#define ENOTSUPP     524
#define EUCLEAN      117
#define EDQUOT       122
#define ESTALE       116
#define ECANCELED    125
#define EFSCORRUPTED EUCLEAN
#define ENOIOCTLCMD  515
#define ENOPARAM     519
#define MAX_ERRNO    4095

#define IS_ERR_VALUE(x) unlikely((unsigned long)(void *)(x) >= (unsigned long)-MAX_ERRNO)

static inline void *ERR_PTR(long error) { return (void *)error; }

static inline long PTR_ERR(const void *ptr) { return (long)ptr; }

static inline bool IS_ERR(const void *ptr) { return IS_ERR_VALUE((unsigned long)ptr); }

static inline bool IS_ERR_OR_NULL(const void *ptr) { return !ptr || IS_ERR_VALUE((unsigned long)ptr); }

static inline void *ERR_CAST(const void *ptr) { return (void *)ptr; }

static inline int PTR_ERR_OR_ZERO(const void *ptr) { return IS_ERR(ptr) ? (int)PTR_ERR(ptr) : 0; }

/* Messages, given to the host's log function. */

#define KERN_EMERG   ""
#define KERN_ALERT   ""
#define KERN_CRIT    ""
#define KERN_ERR     ""
#define KERN_WARNING ""
#define KERN_NOTICE  ""
#define KERN_INFO    ""
#define KERN_DEBUG   ""
#define KERN_CONT    ""

__printf(1, 2) int printk(const char *fmt, ...);
#define no_printk(fmt, ...)               \
    ({                                    \
        if(0) printk(fmt, ##__VA_ARGS__); \
        0;                                \
    })
#define printk_ratelimited(...)  printk(__VA_ARGS__)
#define pr_err(fmt, ...)         printk(fmt, ##__VA_ARGS__)
#define pr_warn(fmt, ...)        printk(fmt, ##__VA_ARGS__)
#define pr_notice(fmt, ...)      no_printk(fmt, ##__VA_ARGS__)
#define pr_info(fmt, ...)        no_printk(fmt, ##__VA_ARGS__)
#define pr_debug(fmt, ...)       no_printk(fmt, ##__VA_ARGS__)
#define pr_cont(fmt, ...)        printk(fmt, ##__VA_ARGS__)
#define pr_err_ratelimited(...)  pr_err(__VA_ARGS__)
#define pr_warn_ratelimited(...) pr_warn(__VA_ARGS__)
#define pr_info_ratelimited(...) pr_info(__VA_ARGS__)
#define pr_warn_once(...)        pr_warn(__VA_ARGS__)
#define pr_info_once(...)        pr_info(__VA_ARGS__)

struct va_format
{
    const char *fmt;
    va_list    *va;
};

void dos64_ntfs_bug(const char *file, int line) __noreturn;
#define BUG() dos64_ntfs_bug(__FILE__, __LINE__)
#define BUG_ON(c)              \
    do                         \
    {                          \
        if(unlikely(c)) BUG(); \
    } while(0)
#define WARN_ON(c)                                                                    \
    ({                                                                                \
        int warn_c_ = !!(c);                                                          \
        if(unlikely(warn_c_)) printk("ntfs: warning at %s:%d\n", __FILE__, __LINE__); \
        unlikely(warn_c_);                                                            \
    })
#define WARN_ON_ONCE(c) WARN_ON(c)
#define WARN(c, ...)                               \
    ({                                             \
        int warn_c_ = !!(c);                       \
        if(unlikely(warn_c_)) printk(__VA_ARGS__); \
        unlikely(warn_c_);                         \
    })
#define WARN_ONCE(c, ...)     WARN(c, __VA_ARGS__)
#define VM_BUG_ON(c)          BUG_ON(c)
#define VM_BUG_ON_FOLIO(c, f) BUG_ON(c)

struct ratelimit_state
{ int dummy; };

#define DEFINE_RATELIMIT_STATE(n, i, b) struct ratelimit_state n
#define __ratelimit(s)                  ((void)(s), 1)
#define ratelimit_state_init(s, i, b)   ((void)(s))
#define DEFAULT_RATELIMIT_INTERVAL      0
#define DEFAULT_RATELIMIT_BURST         0

/* Strings: the C library's few that every DOS64 environment has, and DOS64's own for the rest. */

void  *memcpy(void *__restrict dst, const void *__restrict src, size_t n);
void  *memmove(void *dst, const void *src, size_t n);
void  *memset(void *dst, int c, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, size_t n);

size_t base_strnlen(const char *s, size_t max);
size_t base_strlcpy(char *__restrict dst, const char *__restrict src, size_t size);
char  *base_strchr(const char *s, int c);
int    base_strcasecmp(const char *a, const char *b);
int    base_vsnprintf(char *buffer, size_t size, const char *format, va_list args);
int    base_snprintf(char *buffer, size_t size, const char *format, ...) __printf(3, 4);

#define strnlen(s, m)           base_strnlen(s, m)
#define strchr(s, c)            base_strchr(s, c)
#define strcasecmp(a, b)        base_strcasecmp(a, b)
#define snprintf                base_snprintf
#define vsnprintf               base_vsnprintf
#define scnprintf               dos64_ntfs_scnprintf
#define sprintf(b, ...)         base_snprintf(b, (size_t)-1 >> 1, __VA_ARGS__)
#define memzero_explicit(p, n)  memset(p, 0, n)
#define str_plural(n)           ((n) == 1 ? "" : "s")
#define str_yes_no(v)           ((v) ? "yes" : "no")
#define str_enabled_disabled(v) ((v) ? "enabled" : "disabled")

int  dos64_ntfs_scnprintf(char *buf, size_t size, const char *fmt, ...) __printf(3, 4);
long strscpy(char *dst, const char *src, size_t size);
#define strscpy_pad(d, s, n) strscpy(d, s, n)
char *kstrdup(const char *s, gfp_t gfp);
char *kstrndup(const char *s, size_t max, gfp_t gfp);
void *kmemdup(const void *src, size_t len, gfp_t gfp);
int   kstrtoint(const char *s, unsigned int base, int *res);

static inline void *memchr_inv(const void *start, int c, size_t bytes)
{
    const u8 *p = (const u8 *)start;
    size_t    i;
    for(i = 0; i < bytes; i++)
        if(p[i] != (u8)c) return (void *)(p + i);
    return NULL;
}

static inline bool mem_is_zero(const void *s, size_t n) { return memchr_inv(s, 0, n) == NULL; }

static inline int hex_to_bin(unsigned char ch)
{
    if(ch >= '0' && ch <= '9') return ch - '0';
    if(ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if(ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static inline char tolower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

static inline char toupper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c; }

/* Cleanup and checked arithmetic. */

static inline void dos64_ntfs_free_kfree_(void *p);
#define __free(f)                   __attribute__((cleanup(dos64_ntfs_free_##f##_)))
#define unsafe_memcpy(d, s, n, ...) memcpy(d, s, n)
#define overflows_type(x, T)                         \
    ({                                               \
        __typeof__(T) overflows_t_;                  \
        __builtin_add_overflow(x, 0, &overflows_t_); \
    })
#define check_shl_overflow(a, s, d)                                                                            \
    ({                                                                                                         \
        __typeof__(a)    shl_a_ = (a);                                                                         \
        unsigned int     shl_s_ = (unsigned int)(s);                                                           \
        __typeof__(*(d)) shl_r_ = shl_s_ < sizeof(shl_r_) * 8 ? (__typeof__(*(d)))((u64)shl_a_ << shl_s_) : 0; \
        *(d)                    = shl_r_;                                                                      \
        shl_a_ < 0 || shl_s_ >= sizeof(shl_r_) * 8 || (u64)(shl_r_ >> shl_s_) != (u64)shl_a_;                  \
    })
#define cmp_int(a, b)           (((a) > (b)) - ((a) < (b)))
#define DECLARE_BITMAP(n, bits) unsigned long n[BITS_TO_LONGS(bits)]
#define PATH_MAX                4096
#define ERESTARTSYS             512
#define pr_crit(fmt, ...)       printk(fmt, ##__VA_ARGS__)
#define pr_alert(fmt, ...)      printk(fmt, ##__VA_ARGS__)
#define pr_emerg(fmt, ...)      printk(fmt, ##__VA_ARGS__)
#define panic(...)              (printk(__VA_ARGS__), BUG())

static inline char *strreplace(char *s, char old, char new_c)
{
    for(; *s; s++)
        if(*s == old) *s = new_c;
    return s;
}

static inline void __set_bit_le(long nr, void *addr) { ((u8 *)addr)[nr >> 3] |= (u8)(1u << (nr & 7)); }

static inline void __clear_bit_le(long nr, void *addr) { ((u8 *)addr)[nr >> 3] &= (u8) ~(1u << (nr & 7)); }

static inline bool test_bit_le(long nr, const void *addr) { return (((const u8 *)addr)[nr >> 3] >> (nr & 7)) & 1; }

#define find_next_zero_bit_le(a, s, o) find_next_zero_bit((const unsigned long *)(a), s, o)
#define find_next_bit_le(a, s, o)      find_next_bit((const unsigned long *)(a), s, o)

/* Red-black trees, kept as plain binary trees: the driver uses them only for read-ahead hints. */

struct rb_node
{
    struct rb_node *rb_parent;
    struct rb_node *rb_right;
    struct rb_node *rb_left;
};

struct rb_root
{ struct rb_node *rb_node; };

#define RB_ROOT               ((struct rb_root){NULL})
#define RB_EMPTY_ROOT(r)      ((r)->rb_node == NULL)
#define rb_entry(p, T, m)     container_of(p, T, m)
#define rb_insert_color(n, r) ((void)(n), (void)(r))

static inline void rb_link_node(struct rb_node *node, struct rb_node *parent, struct rb_node **link)
{
    node->rb_parent = parent;
    node->rb_left = node->rb_right = NULL;
    *link                          = node;
}

struct rb_node *rb_first(const struct rb_root *root);
void            rb_erase(struct rb_node *node, struct rb_root *root);

void sort(void *base, size_t num, size_t size, int (*cmp)(const void *, const void *),
          void (*swap_fn)(void *, void *, int));

#endif
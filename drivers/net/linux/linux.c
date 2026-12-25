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
 * @file linux.c
 * @brief Linux's interface for network card drivers, on DOS64's driver interface (D128).
 */

#include <linux/dos64_compat.h>

/// The C library's few string functions a driver needs.

size_t strlen(const char *text)
{
    size_t length = 0;

    while(text[length]) length++;

    return length;
}

size_t strscpy(char *destination, const char *source, size_t size)
{
    size_t i = 0;

    if(size == 0) return 0;

    while(i + 1 < size && source[i])
    {
        destination[i] = source[i];
        i++;
    }

    destination[i] = '\0';
    return i;
}

void udelay(unsigned long microseconds)
{
    // The time stamp counter's rate is not known here: the kernel's millisecond clock bounds a pause loop.
    if(microseconds >= 1000)
    {
        uint64_t until = dos64k_ticks() + (microseconds + 999) / 1000;

        while(dos64k_ticks() < until) __asm__ volatile("pause");

        return;
    }

    // About a microsecond each: an I/O port read takes about that long on a PC.
    for(unsigned long i = 0; i < microseconds; i++) (void)inb(0x80);
}

void eth_random_addr(u8 *address)
{
    uint64_t seed = dos64k_ticks() * 6364136223846793005ULL + 1442695040888963407ULL;
    uint32_t low, high;

    __asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
    seed ^= (uint64_t)high << 32 | low;

    for(int i = 0; i < ETH_ALEN; i++)
    {
        seed       = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        address[i] = (u8)(seed >> 56);
    }

    address[0] &= 0xFE;  // Not a group address,
    address[0] |= 0x02;  // and locally administered.
}

/// DMA.

void *dma_alloc_coherent(struct device *device, size_t bytes, dma_addr_t *handle, gfp_t flags)
{
    (void)device, (void)flags;

    uint64_t physical = 0;
    void    *block    = dos64k_dma_alloc(bytes, &physical);

    *handle = block ? physical : 0;
    return block;
}

void dma_free_coherent(struct device *device, size_t bytes, void *block, dma_addr_t handle)
{
    (void)device, (void)handle;
    dos64k_dma_free(block, bytes);
}

dma_addr_t dma_map_single(struct device *device, void *block, size_t bytes, enum dma_data_direction direction)
{
    (void)device, (void)bytes, (void)direction;
    return dos64k_physical(block);
}

/// Firmware.

#define FIRMWARE_MAX (16u << 20)

int request_firmware(const struct firmware **firmware, const char *name, struct device *device)
{
    char path[256] = "FIRMWARE\\";
    int  error;

    *firmware = NULL;

    size_t length = strlen(path);

    for(const char *c = name; *c && length < sizeof(path) - 1; c++) path[length++] = *c == '/' ? '\\' : *c;

    path[length] = 0;

    struct firmware *loaded = kzalloc(sizeof(*loaded), GFP_KERNEL);

    if(!loaded) return -ENOMEM;

    void *data = dos64k_read_file(path, FIRMWARE_MAX, &loaded->size, &error);

    if(!data)
    {
        kfree(loaded);
        dev_warn(device, "no firmware \\DOS64\\%s (error %d)", path, -error);
        return -ENOENT;
    }

    loaded->data = data;
    *firmware    = loaded;
    return 0;
}

void release_firmware(const struct firmware *firmware)
{
    if(!firmware) return;

    kfree(firmware->data);
    kfree(firmware);
}

/// PCI.

static struct pci_dev *devices;
static struct pci_dev *probing;  ///< The function being probed, which request_irq() may be asked for.

static bool matches(const struct pci_device_id *id, const dos64_pci_info *info)
{
    uint32_t class = (uint32_t)info->class_code << 16 | (uint32_t)info->subclass << 8 | info->prog_if;

    return (id->vendor == PCI_ANY_ID || id->vendor == info->vendor_id) &&
           (id->device == PCI_ANY_ID || id->device == info->device_id) &&
           (id->subvendor == PCI_ANY_ID || id->subvendor == info->subsystem_vendor_id) &&
           (id->subdevice == PCI_ANY_ID || id->subdevice == info->subsystem_id) &&
           ((class ^ id->class) & id->class_mask) == 0;
}

/** The entry of @p table that matches, or NULL; the table ends with an entry of vendor 0. */
static const struct pci_device_id *match(const struct pci_device_id *table, const dos64_pci_info *info)
{
    for(; table->vendor || table->class_mask; table++)
        if(matches(table, info)) return table;

    return NULL;
}

int pci_register_driver(struct pci_driver *driver)
{
    dos64_pci_info info;
    int            cards = 0;

    for(uint32_t index = 0; dos64k_pci_get(index, &info) == 0; index++)
    {
        const struct pci_device_id *id = match(driver->id_table, &info);

        if(!id || info.claimed || !dos64k_pci_claim(index)) continue;

        struct pci_dev *pdev = kzalloc(sizeof(*pdev), GFP_KERNEL);

        if(!pdev) return cards ? cards : -ENOMEM;

        pdev->vendor           = info.vendor_id;
        pdev->device           = info.device_id;
        pdev->subsystem_vendor = info.subsystem_vendor_id;
        pdev->subsystem_device = info.subsystem_id;
        pdev->class            = (u32)info.class_code << 16 | (u32)info.subclass << 8 | info.prog_if;
        pdev->revision         = info.revision;
        pdev->index            = index;
        pdev->irq              = index + 1;
        pdev->id               = id;
        pdev->driver           = driver;

        // Linux's name of the function: 0000:00:03.0.
        static const char hex[] = "0123456789abcdef";
        char             *n     = pdev->name;

        for(int shift = 12; shift >= 0; shift -= 4) *n++ = hex[info.segment >> shift & 15];

        *n++ = ':';
        *n++ = hex[info.bus >> 4];
        *n++ = hex[info.bus & 15];
        *n++ = ':';
        *n++ = hex[info.device >> 4];
        *n++ = hex[info.device & 15];
        *n++ = '.';
        *n++ = hex[info.function & 7];
        *n   = '\0';

        pdev->dev.name = pdev->name;
        pdev->dev.pci  = pdev;

        probing = pdev;

        int r = driver->probe(pdev, id);

        probing = NULL;

        if(r < 0)
        {
            dos64k_log("%s: %s: probe failed, error %d", driver->name, pdev->name, -r);
            kfree(pdev);
            continue;
        }

        pdev->next = devices;
        devices    = pdev;
        cards++;
    }

    return cards;
}

void pci_unregister_driver(struct pci_driver *driver)
{
    for(struct pci_dev **link = &devices; *link;)
    {
        struct pci_dev *pdev = *link;

        if(pdev->driver != driver)
        {
            link = &pdev->next;
            continue;
        }

        if(driver->remove) driver->remove(pdev);

        *link = pdev->next;
        kfree(pdev);
    }
}

resource_size_t pci_resource_start(struct pci_dev *pdev, int bar)
{
    uint64_t address, size;
    bool     io;

    if(!dos64k_pci_bar(pdev->index, (uint32_t)bar, &address, &size, &io)) return 0;

    pdev->bars_used |= (u8)(1u << bar);
    return address;
}

resource_size_t pci_resource_len(struct pci_dev *pdev, int bar)
{
    uint64_t address, size;
    bool     io;

    return dos64k_pci_bar(pdev->index, (uint32_t)bar, &address, &size, &io) ? size : 0;
}

unsigned long pci_resource_flags(struct pci_dev *pdev, int bar)
{
    uint64_t address, size;
    bool     io;

    if(!dos64k_pci_bar(pdev->index, (uint32_t)bar, &address, &size, &io)) return 0;

    return io ? IORESOURCE_IO : IORESOURCE_MEM;
}

void __iomem *pci_iomap_range(struct pci_dev *pdev, int bar, unsigned long offset, unsigned long maximum)
{
    uint64_t address, size;
    bool     io;

    if(!dos64k_pci_bar(pdev->index, (uint32_t)bar, &address, &size, &io) || offset >= size) return NULL;

    pdev->bars_used |= (u8)(1u << bar);

    size -= offset;

    if(maximum && maximum < size) size = maximum;

    if(io) return (void __iomem *)(uintptr_t)(address + offset);

    return dos64k_map_device(address + offset, size);
}

void __iomem *pci_iomap(struct pci_dev *pdev, int bar, unsigned long maximum)
{ return pci_iomap_range(pdev, bar, 0, maximum); }

void __iomem *ioremap(resource_size_t physical, unsigned long bytes) { return dos64k_map_device(physical, bytes); }

/** Follows the capability list from the pointer at @p pointer to the first capability of @p capability, or 0. */
static u8 find_from(struct pci_dev *pdev, u8 pointer, int capability)
{
    // The list may loop on a broken device: at most 48 capabilities fit.
    for(int i = 0; i < 48; i++)
    {
        u8 position = (u8)dos64k_pci_read(pdev->index, pointer, 1) & 0xFC;

        if(position < 0x40) return 0;

        if((int)dos64k_pci_read(pdev->index, position, 1) == capability) return position;

        pointer = (u8)(position + 1);
    }

    return 0;
}

u8 pci_find_next_capability(struct pci_dev *pdev, u8 position, int capability)
{ return find_from(pdev, (u8)(position + 1), capability); }

u8 pci_find_capability(struct pci_dev *pdev, int capability)
{
    if(!(dos64k_pci_read(pdev->index, PCI_STATUS, 2) & PCI_STATUS_CAP_LIST)) return 0;

    return find_from(pdev, PCI_CAPABILITY_LIST, capability);
}

/// Interrupts.

typedef struct irq_action
{
    unsigned int       irq;
    irq_handler_t      handler;
    void              *context;
    struct irq_action *next;
} irq_action;

static irq_action *actions;

static void irq_trampoline(void *argument)
{
    irq_action *action = argument;

    action->handler((int)action->irq, action->context);
}

int request_irq(unsigned int irq, irq_handler_t handler, unsigned long flags, const char *name, void *context)
{
    (void)flags;

    if(irq == 0) return -EINVAL;

    irq_action *action = kzalloc(sizeof(*action), GFP_KERNEL);

    if(!action) return -ENOMEM;

    *action = (irq_action){irq, handler, context, actions};

    int r = dos64k_pci_interrupt(irq - 1, irq_trampoline, action);

    if(r < 0)
    {
        kfree(action);
        return -EBUSY;
    }

    actions = action;

    // Drivers such as virtio's need to know which: it decides how they program the card.
    struct pci_dev *pdev = probing && probing->irq == irq ? probing : NULL;

    for(struct pci_dev *d = devices; !pdev && d; d = d->next)
        if(d->irq == irq) pdev = d;

    if(pdev)
    {
        pdev->msix_enabled = r == 2;
        pdev->msi_enabled  = r == 1;
    }

    if(pdev) pdev->intx_enabled = r == 3;

    dos64k_log("%s: interrupts by %s", name, r == 3 ? "INTx" : r == 2 ? "MSI-X" : r == 1 ? "MSI" : "polling");
    return 0;
}

void free_irq(unsigned int irq, void *context)
{
    for(irq_action **link = &actions; *link; link = &(*link)->next)
        if((*link)->irq == irq && (*link)->context == context)
        {
            irq_action *action = *link;

            dos64k_pci_interrupt_free(irq - 1);
            *link = action->next;
            kfree(action);
            return;
        }
}

/// Timers and work.

static void timer_fire(void *argument)
{
    struct timer_list *timer = argument;

    // The kernel's timers repeat: a Linux timer fires once.
    dos64k_timer_remove(timer->id);
    timer->id      = -1;
    timer->pending = false;
    timer->function(timer);
}

void timer_setup(struct timer_list *timer, void (*function)(struct timer_list *), unsigned int flags)
{
    (void)flags;
    *timer = (struct timer_list){function, 0, -1, false};
}

int mod_timer(struct timer_list *timer, unsigned long expires)
{
    int was = timer->pending;

    del_timer(timer);

    long delay = (long)(expires - jiffies);

    timer->expires = expires;
    timer->id      = dos64k_timer_add(delay > 0 ? (uint32_t)delay : 1, timer_fire, timer);
    timer->pending = timer->id >= 0;
    return was;
}

int del_timer(struct timer_list *timer)
{
    int was = timer->pending;

    if(timer->id >= 0) dos64k_timer_remove(timer->id);

    timer->id      = -1;
    timer->pending = false;
    return was;
}

static void work_run(void *argument)
{
    struct work_struct *work = argument;

    if(!work->pending) return;

    work->pending = false;
    work->function(work);
}

bool schedule_work(struct work_struct *work)
{
    if(work->pending) return false;

    work->pending = dos64k_defer(work_run, work);
    return work->pending;
}

static void delayed_fire(struct timer_list *timer)
{
    struct delayed_work *work = container_of(timer, struct delayed_work, timer);

    schedule_work(&work->work);
}

void INIT_DELAYED_WORK(struct delayed_work *work, void (*function)(struct work_struct *))
{
    INIT_WORK(&work->work, function);
    timer_setup(&work->timer, delayed_fire, 0);
}

bool schedule_delayed_work(struct delayed_work *work, unsigned long delay)
{
    if(work->timer.pending || work->work.pending) return false;

    if(delay == 0) return schedule_work(&work->work);

    mod_timer(&work->timer, jiffies + delay);
    return true;
}

bool cancel_delayed_work_sync(struct delayed_work *work)
{
    bool was = del_timer(&work->timer) || work->work.pending;

    work->work.pending = false;
    return was;
}

/// Socket buffers.

struct sk_buff *alloc_skb(unsigned int size, gfp_t flags)
{
    (void)flags;

    struct sk_buff *skb = kzalloc(sizeof(*skb), GFP_KERNEL);

    if(!skb) return NULL;

    uint64_t physical;

    skb->size = (unsigned)ALIGN(size + NET_SKB_PAD, 64u);
    skb->head = dos64k_dma_alloc(skb->size, &physical);

    if(!skb->head)
    {
        kfree(skb);
        return NULL;
    }

    skb->data = skb->head;
    return skb;
}

struct sk_buff *netdev_alloc_skb(struct net_device *device, unsigned int length)
{
    struct sk_buff *skb = alloc_skb(length + NET_SKB_PAD, GFP_ATOMIC);

    if(skb)
    {
        skb_reserve(skb, NET_SKB_PAD);
        skb->dev = device;
    }

    return skb;
}

struct sk_buff *dos64_alloc_skb_aligned(struct net_device *device, unsigned int length)
{
    struct sk_buff *skb = netdev_alloc_skb(device, length + NET_IP_ALIGN);

    if(skb) skb_reserve(skb, NET_IP_ALIGN);

    return skb;
}

void kfree_skb(struct sk_buff *skb)
{
    if(!skb) return;

    dos64k_dma_free(skb->head, skb->size);
    kfree(skb);
}

/// Network devices.

struct net_device *alloc_etherdev(int private_bytes)
{
    struct net_device *device = kzalloc(sizeof(*device) + (size_t)ALIGN(private_bytes, 16), GFP_KERNEL);

    if(!device) return NULL;

    device->priv            = (char *)device + sizeof(*device);
    device->mtu             = ETH_DATA_LEN;
    device->min_mtu         = 68;
    device->max_mtu         = ETH_DATA_LEN;
    device->hard_header_len = ETH_HLEN;
    device->flags           = IFF_BROADCAST | IFF_MULTICAST;
    strscpy(device->name, "eth%d", sizeof(device->name));
    return device;
}

void free_netdev(struct net_device *device) { kfree(device); }

void eth_hw_addr_set(struct net_device *device, const u8 *address)
{
    ether_addr_copy(device->dev_addr, address);

    if(is_zero_ether_addr(device->perm_addr)) ether_addr_copy(device->perm_addr, address);
}

static int dos64_open(void *context)
{
    struct net_device *device = context;

    // NET.CFG may have given another address or a smaller MTU.
    if(!ether_addr_equal(device->dev_addr, device->dos64.mac))
    {
        if(device->netdev_ops->ndo_set_mac_address)
        {
            struct sockaddr address = {.sa_family = 1};

            memcpy(address.sa_data, device->dos64.mac, ETH_ALEN);

            if(device->netdev_ops->ndo_set_mac_address(device, &address) < 0)
                ether_addr_copy(device->dos64.mac, device->dev_addr);
        }
        else
            ether_addr_copy(device->dev_addr, device->dos64.mac);
    }

    if(device->dos64.mtu != device->mtu)
    {
        if(device->netdev_ops->ndo_change_mtu)
            device->netdev_ops->ndo_change_mtu(device, device->dos64.mtu);
        else
            device->mtu = device->dos64.mtu;
    }

    strscpy(device->name, device->dos64.name, sizeof(device->name));
    device->flags |= IFF_UP;
    device->running = true;

    int r = device->netdev_ops->ndo_open ? device->netdev_ops->ndo_open(device) : 0;

    if(r < 0)
    {
        device->running = false;
        device->flags &= ~IFF_UP;
        return -DOS64_E_GENERAL_FAILURE;
    }

    if(device->netdev_ops->ndo_set_rx_mode) device->netdev_ops->ndo_set_rx_mode(device);

    // The card's interrupt can come while ndo_open starts it, before NAPI is enabled: the handler then masked the
    // card's interrupts until a poll it could not schedule. A poll once the card is open enables them again.
    if(device->dos64_napi) napi_schedule(device->dos64_napi);

    return 0;
}

static void dos64_stop(void *context)
{
    struct net_device *device = context;

    if(!device->running) return;

    if(device->netdev_ops->ndo_stop) device->netdev_ops->ndo_stop(device);

    device->running = false;
    device->flags &= ~IFF_UP;
}

static void dos64_set_promiscuous(void *context, bool on)
{
    struct net_device *device = context;

    if(on)
        device->flags |= IFF_PROMISC;
    else
        device->flags &= ~IFF_PROMISC;

    if(device->running && device->netdev_ops->ndo_set_rx_mode) device->netdev_ops->ndo_set_rx_mode(device);
}

static int dos64_transmit(void *context, const void *frame, size_t length)
{
    struct net_device *device = context;

    if(!device->running) return -DOS64_E_NOT_READY;

    if(device->queue_stopped) return -DOS64_E_NOT_READY;

    struct sk_buff *skb = netdev_alloc_skb(device, (unsigned)(length < ETH_ZLEN ? ETH_ZLEN : length));

    if(!skb) return -DOS64_E_NO_MEMORY;

    skb_put_data(skb, frame, (unsigned)length);
    skb->protocol = *(const __be16 *)((const u8 *)frame + 12);

    netdev_tx_t r = device->netdev_ops->ndo_start_xmit(skb, device);

    if(r == NETDEV_TX_BUSY)
    {
        // The skb stays the caller's on NETDEV_TX_BUSY.
        kfree_skb(skb);
        return -DOS64_E_NOT_READY;
    }

    return 0;
}

/// The announcement.

bool dos64_quiet;

/** Whether the switch at @p s, after its slash, is @p name, as a whole word: case does not matter. */
static bool switch_is(const char *s, const char *name)
{
    for(; *name; s++, name++)
        if((*s | 0x20) != (*name | 0x20)) return false;

    return *s == 0 || *s == ' ' || *s == '\t' || *s == '/';
}

bool dos64_parse_arguments(const char *arguments, const dos64_switch *own)
{
    const char *s = arguments ? arguments : "";

    while(*s)
    {
        if(*s == ' ' || *s == '\t')
        {
            s++;
            continue;
        }

        const char *start = s;
        bool        known = false;

        if(*s == '/' || *s == '-')
        {
            s++;

            if(switch_is(s, "Q"))
            {
                dos64_quiet = true;
                known       = true;
            }

            for(const dos64_switch *w = own; w && w->name && !known; w++)
                if(switch_is(s, w->name))
                {
                    *w->set = true;
                    known   = true;
                }
        }

        // The word, up to the next blank or switch.
        while(*s && *s != ' ' && *s != '\t' && *s != '/') s++;

        if(!known)
        {
            char takes[64];
            int  n = 0;

            for(const dos64_switch *w = own; w && w->name && n < (int)sizeof(takes); w++)
                n += dos64k_format(takes + n, sizeof(takes) - (size_t)n, "/%s and ", w->name);

            if(n >= (int)sizeof(takes)) n = 0;

            takes[n] = '\0';
            dos64k_print("%s.SYS: unknown %s %.*s; use %s/Q", dos64_link_name,
                         *start == '/' || *start == '-' ? "switch" : "argument", (int)(s - start), start, takes);
            return false;
        }
    }

    return true;
}

/** Says on the console which card a new interface is, and what ports, memory and interrupt it uses (D135). */
static void announce(struct net_device *device)
{
    if(dos64_quiet) return;

    const u8 *a = device->dev_addr;

    dos64k_print("%s.SYS: %s, %s, address %02x:%02x:%02x:%02x:%02x:%02x", dos64_link_name, device->name,
                 device->dos64_card ? device->dos64_card : "network card", a[0], a[1], a[2], a[3], a[4], a[5]);

    char            text[160];
    size_t          length = 0;
    struct device  *parent = device->parent;
    struct pci_dev *pdev   = parent ? parent->pci : NULL;

#define APPEND(...) \
    length += (size_t)dos64k_format(text + length, length < sizeof(text) ? sizeof(text) - length : 0, __VA_ARGS__)

    if(pdev)
    {
        APPEND("    PCI %s", pdev->name + 5);  // Without the segment.

        for(int bar = 0; bar < 6; bar++)
        {
            uint64_t address, size;
            bool     io;

            if(!(pdev->bars_used & (1u << bar)) || !dos64k_pci_bar(pdev->index, (uint32_t)bar, &address, &size, &io))
                continue;

            if(io)
                APPEND(", ports %04llXh-%04llXh", (unsigned long long)address,
                       (unsigned long long)(address + size - 1));
            else
                APPEND(", memory %llXh-%llXh", (unsigned long long)address, (unsigned long long)(address + size - 1));
        }

        APPEND(", %s", pdev->msix_enabled   ? "MSI-X"
                       : pdev->msi_enabled  ? "MSI"
                       : pdev->intx_enabled ? "INTx"
                                            : "polled");
    }
    else if(parent && parent->usb)
        APPEND("    USB %s", parent->usb);
    else if(parent && parent->xen)
        APPEND("    Xen %s, event channel", parent->xen);
    else if(parent && parent->acpi)
    {
        APPEND("    ACPI %s, memory %llXh-%llXh", parent->acpi, (unsigned long long)parent->mmio,
               (unsigned long long)(parent->mmio + parent->mmio_size - 1));

        if(parent->gsi >= 0)
            APPEND(", GSI %lld", (long long)parent->gsi);
        else
            APPEND(", polled");
    }
    else if(parent && parent->isa_ports)
    {
        APPEND("    ISA, ports %03Xh-%03Xh", parent->isa_port, parent->isa_port + parent->isa_ports - 1);

        if(parent->isa_irq >= 0)
            APPEND(", IRQ %d", parent->isa_irq);
        else
            APPEND(", polled");
    }

#undef APPEND

    if(length) dos64k_print("%s", text);
}

int register_netdev(struct net_device *device)
{
    device->dos64.driver          = dos64_link_name;
    device->dos64.context         = device;
    device->dos64.mtu             = device->mtu;
    device->dos64.open            = dos64_open;
    device->dos64.stop            = dos64_stop;
    device->dos64.transmit        = dos64_transmit;
    // A card whose driver has no receive filter to set receives everything already.
    device->dos64.set_promiscuous = device->netdev_ops->ndo_set_rx_mode ? dos64_set_promiscuous : NULL;
    ether_addr_copy(device->dos64.mac, device->dev_addr);

    int r = dos64k_net_register(&device->dos64);

    if(r < 0) return -EIO;

    device->registered = true;
    announce(device);

    // The link may have come up while the card opened, before the kernel knew of it.
    if(device->carrier) dos64k_net_carrier(&device->dos64, true);

    return 0;
}

void unregister_netdev(struct net_device *device)
{
    if(!device->registered) return;

    dos64k_net_unregister(&device->dos64);
    device->registered = false;
}

void netif_carrier_on(struct net_device *device)
{
    device->carrier = true;

    if(device->registered) dos64k_net_carrier(&device->dos64, true);
}

void netif_carrier_off(struct net_device *device)
{
    device->carrier = false;

    if(device->registered) dos64k_net_carrier(&device->dos64, false);
}

void netif_wake_queue(struct net_device *device)
{
    device->queue_stopped = false;

    // From an interrupt handler the queue is refilled later, outside it.
    if(device->registered) dos64k_defer((dos64_callback)dos64k_net_transmit_ready, &device->dos64);
}

__be16 eth_type_trans(struct sk_buff *skb, struct net_device *device)
{
    skb->dev        = device;
    skb->mac_header = skb->data;
    skb_pull(skb, ETH_HLEN);

    __be16 type = *(const __be16 *)(skb->mac_header + 12);

    skb->protocol = type;
    return type;
}

int netif_receive_skb(struct sk_buff *skb)
{
    struct net_device *device = skb->dev;
    const u8          *frame  = skb->mac_header ? skb->mac_header : skb->data;
    size_t             length = (size_t)(skb->data + skb->len - frame);

    if(device && device->registered) dos64k_net_receive(&device->dos64, frame, length);

    kfree_skb(skb);
    return 0;
}

static void napi_defer(struct napi_struct *napi);

static void napi_run(void *argument)
{
    struct napi_struct *napi = argument;

    if(!napi->enabled)
    {
        napi->scheduled = false;
        return;
    }

    int done = napi->poll(napi, napi->weight);

    // A poll that used its whole budget did not complete: it runs again.
    if(done >= napi->weight && napi->scheduled) napi_defer(napi);
}

static void napi_retry(void *argument)
{
    struct napi_struct *napi = argument;

    dos64k_timer_remove(napi->retry);
    napi->retry = -1;
    napi_run(napi);
}

/**
 * Has the poll run, from deferred work. A driver that masks its card's interrupt until the poll is done would wait for
 * it forever if it were lost, so when the deferred work queue is full the poll runs from a timer of the kernel's,
 * whose own deferral is tried again at each tick.
 */
static void napi_defer(struct napi_struct *napi)
{
    if(dos64k_defer(napi_run, napi)) return;

    if(napi->retry < 0) napi->retry = dos64k_timer_add(1, napi_retry, napi);

    if(napi->retry < 0) napi->scheduled = false;
}

void netif_napi_add(struct net_device *device, struct napi_struct *napi, int (*poll)(struct napi_struct *, int))
{
    napi->dev       = device;
    napi->poll      = poll;
    napi->weight    = NAPI_POLL_WEIGHT;
    napi->scheduled = false;
    napi->enabled   = false;
    napi->retry     = -1;

    device->dos64_napi = napi;
}

void napi_disable(struct napi_struct *napi)
{
    napi->enabled = false;

    if(napi->retry >= 0) dos64k_timer_remove(napi->retry);

    napi->retry = -1;
}

bool napi_schedule_prep(struct napi_struct *napi) { return napi->enabled && !napi->scheduled; }

void __napi_schedule(struct napi_struct *napi)
{
    napi->scheduled = true;
    napi_defer(napi);
}

bool napi_complete_done(struct napi_struct *napi, int done)
{
    (void)done;
    napi->scheduled = false;
    return true;
}
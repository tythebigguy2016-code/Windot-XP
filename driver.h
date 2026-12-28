#ifndef WINDOT_DRIVERS_H
#define WINDOT_DRIVERS_H

#include <stdint.h>

static inline void outl(uint16_t port, uint32_t val) {
    __asm__ volatile ("outl %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint32_t inl(uint16_t port) {
    uint32_t ret;
    __asm__ volatile ("inl %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

typedef enum {
    DRV_NONE = 0,
    DRV_IDE_PATA,    // 2001 HDD & ATAPI CD/DVD
    DRV_SATA_AHCI,   // SATA SSD/HDD & SATA optical
    DRV_NVME,        // Modern M.2 / PCIe SSD (any size)
    DRV_USB_UHCI,    // USB 1.0 / 1.1 (Intel/VIA)
    DRV_USB_OHCI,    // USB 1.0 / 1.1 (Compaq/SiS/ALi)
    DRV_USB_EHCI,    // USB 2.0
    DRV_USB_XHCI     // USB 3.0 / 3.1
} windot_driver_t;

// Unified block device: 64-bit LBA supports any SSD/external/CD size
typedef struct block_device {
    const char *name;
    uint64_t total_sectors;
    uint32_t sector_size; // 512 or 4096 for SSD/USB, 2048 for CD/DVD
    int (*read)(struct block_device *dev, uint64_t lba, uint32_t count, void *buf);
} block_device_t;

static inline uint32_t pci_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t off) {
    uint32_t addr = 0x80000000U
                  | ((uint32_t)bus << 16)
                  | ((uint32_t)slot << 11)
                  | ((uint32_t)func << 8)
                  | (off & 0xFC);
    outl(0xCF8, addr);
    return inl(0xCFC);
}

static inline windot_driver_t pci_classify(uint8_t cls, uint8_t sub, uint8_t prog_if) {
    if (cls == 0x01) { // Mass storage controllers
        if (sub == 0x01) return DRV_IDE_PATA;
        if (sub == 0x06 && prog_if == 0x01) return DRV_SATA_AHCI;
        if (sub == 0x08 && prog_if == 0x02) return DRV_NVME;
    }
    if (cls == 0x0C && sub == 0x03) { // USB host controllers
        if (prog_if == 0x00) return DRV_USB_UHCI;
        if (prog_if == 0x10) return DRV_USB_OHCI;
        if (prog_if == 0x20) return DRV_USB_EHCI;
        if (prog_if == 0x30) return DRV_USB_XHCI;
    }
    return DRV_NONE;
}

static inline uint32_t pci_scan_legendxp(windot_driver_t *found, uint32_t max_out) {
    uint32_t n = 0;
    for (uint16_t bus = 0; bus < 256; bus++) {
        for (uint8_t slot = 0; slot < 32; slot++) {
            uint32_t id = pci_read32((uint8_t)bus, slot, 0, 0x00);
            if ((id & 0xFFFF) == 0xFFFF) continue;
            uint32_t class_reg = pci_read32((uint8_t)bus, slot, 0, 0x08);
            windot_driver_t drv = pci_classify(
                (class_reg >> 24) & 0xFF,
                (class_reg >> 16) & 0xFF,
                (class_reg >> 8) & 0xFF
            );
            if (drv != DRV_NONE && n < max_out) found[n++] = drv;
        }
    }
    return n;
}

#endif

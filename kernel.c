#include <stdint.h>

typedef struct {
    uint32_t flags;
    uint32_t mem_lower, mem_upper;
    uint32_t boot_device, cmdline, mods_count, mods_addr;
    uint32_t syms[4];
    uint32_t mmap_length, mmap_addr;
    uint32_t drives_length, drives_addr;
    uint32_t config_table, boot_loader_name, apm_table;
    uint32_t vbe_control_info, vbe_mode_info;
    uint16_t vbe_mode, vbe_interface_seg, vbe_interface_off, vbe_interface_len;
    uint64_t framebuffer_addr;
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint8_t  framebuffer_bpp;
    uint8_t  framebuffer_type;
} __attribute__((packed)) multiboot_info_t;

static uint8_t *fb;
static uint32_t pitch, screen_w, screen_h;

static void put_pixel(uint32_t x, uint32_t y, uint32_t argb) {
    if (x >= screen_w || y >= screen_h) return;
    *(uint32_t *)(fb + y * pitch + x * 4) = argb;
}

static void fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t argb) {
    for (uint32_t dy = 0; dy < h; dy++)
        for (uint32_t dx = 0; dx < w; dx++)
            put_pixel(x + dx, y + dy, argb);
}

// 5x7 uppercase glyphs for Windot XP (legendXP) by Tylersoft
static const uint8_t *glyph_for(char ch) {
    static const uint8_t A[7] = {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11};
    static const uint8_t B[7] = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E};
    static const uint8_t C[7] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E};
    static const uint8_t D[7] = {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E};
    static const uint8_t E[7] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F};
    static const uint8_t F[7] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10};
    static const uint8_t G[7] = {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F};
    static const uint8_t I[7] = {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E};
    static const uint8_t K[7] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11};
    static const uint8_t L[7] = {0x10,0x10,0x10,0x10,0x10,0x10,0x1F};
    static const uint8_t M[7] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11};
    static const uint8_t N[7] = {0x11,0x19,0x15,0x13,0x11,0x11,0x11};
    static const uint8_t O[7] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E};
    static const uint8_t P[7] = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10};
    static const uint8_t R[7] = {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11};
    static const uint8_t S[7] = {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E};
    static const uint8_t T[7] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04};
    static const uint8_t W[7] = {0x11,0x11,0x11,0x15,0x15,0x1B,0x11};
    static const uint8_t X[7] = {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11};
    static const uint8_t Y[7] = {0x11,0x11,0x0A,0x04,0x04,0x04,0x04};
    static const uint8_t SP[7] = {0,0,0,0,0,0,0};
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    switch (ch) {
        case 'A': return A; case 'B': return B; case 'C': return C;
        case 'D': return D; case 'E': return E; case 'F': return F;
        case 'G': return G; case 'I': return I; case 'K': return K;
        case 'L': return L; case 'M': return M; case 'N': return N;
        case 'O': return O; case 'P': return P; case 'R': return R;
        case 'S': return S; case 'T': return T; case 'W': return W;
        case 'X': return X; case 'Y': return Y; default:  return SP;
    }
}

static void draw_text(uint32_t x, uint32_t y, const char *s, uint32_t scale, uint32_t color) {
    while (*s) {
        const uint8_t *g = glyph_for(*s++);
        for (uint32_t r = 0; r < 7; r++)
            for (uint32_t c = 0; c < 5; c++)
                if (g[r] & (1 << (4 - c)))
                    fill_rect(x + c * scale, y + r * scale, scale, scale, color);
        x += 6 * scale;
    }
}

static const uint8_t PICKLES[10][8] = {
    {0,1,0,0,0,0,1,0},
    {0,1,1,1,1,1,1,0},
    {0,1,3,1,1,3,1,0},
    {0,1,2,2,4,2,1,0},
    {0,1,2,2,2,2,1,0},
    {0,0,1,2,2,1,0,0},
    {0,1,1,2,2,1,1,0},
    {0,1,1,2,2,1,1,0},
    {0,1,1,1,1,1,1,0},
    {0,2,0,0,0,0,2,0}
};

static void draw_pickles(uint32_t ox, uint32_t oy, uint32_t scale) {
    const uint32_t palette[5] = {
        0x00000000, // transparent
        0x0018181C, // black fur
        0x00F5F5F5, // white tuxedo chest & muzzle
        0x0055DC5F, // Minecraft green eyes
        0x00F08CA5  // pink nose
    };
    for (uint32_t r = 0; r < 10; r++)
        for (uint32_t c = 0; c < 8; c++)
            if (PICKLES[r][c] != 0)
                fill_rect(ox + c * scale, oy + r * scale, scale, scale, palette[PICKLES[r][c]]);
}

int pe32_check_header(const uint8_t *file, uint32_t size, uint32_t *entry_rva) {
    if (size < 64 || *(const uint16_t *)file != 0x5A4D) return -1;
    uint32_t pe_off = *(const uint32_t *)(file + 0x3C);
    if (pe_off + 24 + 28 > size) return -2;
    if (*(const uint32_t *)(file + pe_off) != 0x00004550) return -3;
    if (*(const uint16_t *)(file + pe_off + 24) != 0x010B) return -4;
    *entry_rva = *(const uint32_t *)(file + pe_off + 24 + 16);
    return 0;
}

void kmain(uint32_t magic, multiboot_info_t *mbi) {
    if (magic != 0x2BADB002 || !(mbi->flags & (1 << 12))) return;

    fb = (uint8_t *)(uintptr_t)mbi->framebuffer_addr;
    pitch = mbi->framebuffer_pitch;
    screen_w = mbi->framebuffer_width;
    screen_h = mbi->framebuffer_height;

    // Modern XP Bliss-inspired sky gradient + green horizon
    for (uint32_t y = 0; y < screen_h - 40; y++) {
        uint32_t color = (y < 460)
            ? (0x00245EDC + ((y / 8) << 8))
            : (0x004DA62B + (((y - 460) / 16) << 8));
        fill_rect(0, y, screen_w, 1, color);
    }

    // Welcome window for Windot XP (code name legendXP) by Tylersoft
    fill_rect(60, 60, 480, 210, 0x00ECE9D8);
    fill_rect(60, 60, 480, 34, 0x001E56D9);
    draw_text(74, 70, "WINDOT XP", 2, 0x00FFFFFF);
    draw_text(82, 120, "BY TYLERSOFT", 3, 0x00183B8C);
    draw_text(82, 174, "CODE NAME LEGENDXP", 2, 0x002E7D32);

    // Glossy XP taskbar + green Start button
    fill_rect(0, screen_h - 40, screen_w, 40, 0x00225AD8);
    fill_rect(0, screen_h - 40, 128, 40, 0x0039A845);
    draw_text(22, screen_h - 27, "START", 2, 0x00FFFFFF);
    draw_text(screen_w - 170, screen_h - 26, "TYLERSOFT", 2, 0x00E6F0FF);

    // Pickles + name badge
    draw_pickles(screen_w - 150, screen_h - 170, 12);
    draw_text(screen_w - 144, screen_h - 192, "PICKLES", 2, 0x00FFFFFF);
}

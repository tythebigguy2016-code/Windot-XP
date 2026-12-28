#include <stdint.h>
#include "drivers.h"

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

typedef enum {
    STATE_OOBE = 0,
    STATE_PARTY,
    STATE_DESKTOP,
    STATE_RSOD
} os_state_t;

typedef struct {
    int32_t x, y, z;
    uint32_t col;
    int32_t sort_z;
    int32_t sx, sy;
} voxel_t;

typedef struct {
    int32_t x, y, vx, vy;
    uint32_t col;
} confetti_t;

#define MAX_W 1024
#define MAX_H 768
#define MAX_VOXELS 140
#define MAX_CONFETTI 64

static uint32_t backbuf[MAX_W * MAX_H];
static uint8_t *fb;
static uint32_t pitch, screen_w, screen_h;

static voxel_t voxels[MAX_VOXELS];
static uint32_t voxel_count = 0;
static confetti_t confetti[MAX_CONFETTI];

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static uint32_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

static uint32_t lerp_rgb(uint32_t c1, uint32_t c2, uint32_t t, uint32_t max_t) {
    if (max_t == 0) return c1;
    if (t > max_t) t = max_t;
    uint32_t r1 = (c1 >> 16) & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = c1 & 0xFF;
    uint32_t r2 = (c2 >> 16) & 0xFF, g2 = (c2 >> 8) & 0xFF, b2 = c2 & 0xFF;
    uint8_t r = (uint8_t)(r1 + ((int32_t)(r2 - r1) * (int32_t)t) / (int32_t)max_t);
    uint8_t g = (uint8_t)(g1 + ((int32_t)(g2 - g1) * (int32_t)t) / (int32_t)max_t);
    uint8_t b = (uint8_t)(b1 + ((int32_t)(b2 - b1) * (int32_t)t) / (int32_t)max_t);
    return rgb(r, g, b);
}

static void put_px(int32_t x, int32_t y, uint32_t c) {
    if (x < 0 || y < 0 || (uint32_t)x >= screen_w || (uint32_t)y >= screen_h) return;
    backbuf[(uint32_t)y * screen_w + (uint32_t)x] = c;
}

static void fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) {
    if (w <= 0 || h <= 0) return;
    int32_t x0 = x < 0 ? 0 : x;
    int32_t y0 = y < 0 ? 0 : y;
    int32_t x1 = (x + w > (int32_t)screen_w) ? (int32_t)screen_w : x + w;
    int32_t y1 = (y + h > (int32_t)screen_h) ? (int32_t)screen_h : y + h;
    for (int32_t py = y0; py < y1; py++) {
        uint32_t *row = &backbuf[(uint32_t)py * screen_w];
        for (int32_t px = x0; px < x1; px++) row[px] = c;
    }
}

static void fill_grad_v(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t top, uint32_t bot) {
    for (int32_t dy = 0; dy < h; dy++) {
        uint32_t c = lerp_rgb(top, bot, (uint32_t)dy, h > 1 ? (uint32_t)(h - 1) : 1);
        fill_rect(x, y + dy, w, 1, c);
    }
}

static void present(void) {
    for (uint32_t y = 0; y < screen_h; y++) {
        uint32_t *dst = (uint32_t *)(fb + y * pitch);
        uint32_t *src = &backbuf[y * screen_w];
        for (uint32_t x = 0; x < screen_w; x++) dst[x] = src[x];
    }
}

static const uint8_t *glyph_for(char ch) {
    static const uint8_t A[7] = {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11};
    static const uint8_t B[7] = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E};
    static const uint8_t C[7] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E};
    static const uint8_t D[7] = {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E};
    static const uint8_t E[7] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F};
    static const uint8_t F[7] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10};
    static const uint8_t G[7] = {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F};
    static const uint8_t H[7] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11};
    static const uint8_t I[7] = {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E};
    static const uint8_t J[7] = {0x07,0x02,0x02,0x02,0x12,0x12,0x0C};
    static const uint8_t K[7] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11};
    static const uint8_t L[7] = {0x10,0x10,0x10,0x10,0x10,0x10,0x1F};
    static const uint8_t M[7] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11};
    static const uint8_t N[7] = {0x11,0x19,0x15,0x13,0x11,0x11,0x11};
    static const uint8_t O[7] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E};
    static const uint8_t P[7] = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10};
    static const uint8_t Q[7] = {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D};
    static const uint8_t R[7] = {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11};
    static const uint8_t S[7] = {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E};
    static const uint8_t T[7] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04};
    static const uint8_t U[7] = {0x11,0x11,0x11,0x11,0x11,0x11,0x0E};
    static const uint8_t V[7] = {0x11,0x11,0x11,0x11,0x11,0x0A,0x04};
    static const uint8_t W[7] = {0x11,0x11,0x11,0x15,0x15,0x1B,0x11};
    static const uint8_t X[7] = {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11};
    static const uint8_t Y[7] = {0x11,0x11,0x0A,0x04,0x04,0x04,0x04};
    static const uint8_t Z[7] = {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F};
    static const uint8_t N0[7] = {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E};
    static const uint8_t N1[7] = {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E};
    static const uint8_t N2[7] = {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F};
    static const uint8_t N3[7] = {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E};
    static const uint8_t COL[7] = {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00};
    static const uint8_t EX[7]  = {0x04,0x04,0x04,0x04,0x04,0x00,0x04};
    static const uint8_t SP[7]  = {0,0,0,0,0,0,0};
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    switch (ch) {
        case 'A': return A; case 'B': return B; case 'C': return C;
        case 'D': return D; case 'E': return E; case 'F': return F;
        case 'G': return G; case 'H': return H; case 'I': return I;
        case 'J': return J; case 'K': return K; case 'L': return L;
        case 'M': return M; case 'N': return N; case 'O': return O;
        case 'P': return P; case 'Q': return Q; case 'R': return R;
        case 'S': return S; case 'T': return T; case 'U': return U;
        case 'V': return V; case 'W': return W; case 'X': return X;
        case 'Y': return Y; case 'Z': return Z;
        case '0': return N0; case '1': return N1;
        case '2': return N2; case '3': return N3;
        case ':': return COL; case '!': return EX;
        default:  return SP;
    }
}

static void draw_text(int32_t x, int32_t y, const char *s, int32_t scale, uint32_t color) {
    while (*s) {
        const uint8_t *g = glyph_for(*s++);
        for (int32_t r = 0; r < 7; r++)
            for (int32_t c = 0; c < 5; c++)
                if (g[r] & (1 << (4 - c)))
                    fill_rect(x + c * scale, y + r * scale, scale, scale, color);
        x += 6 * scale;
    }
}

// 32-step sine table scaled by 256 (zero FPU needed)
static int32_t isin32(uint32_t a) {
    static const int16_t lut[32] = {
        0, 50, 98, 142, 181, 213, 237, 251,
        256, 251, 237, 213, 181, 142, 98, 50,
        0, -50, -98, -142, -181, -213, -237, -251,
        -256, -251, -237, -213, -181, -142, -98, -50
    };
    return lut[a & 31];
}

static int32_t icos32(uint32_t a) {
    return isin32(a + 8);
}

static void add_voxel(int32_t x, int32_t y, int32_t z, uint32_t col) {
    if (voxel_count < MAX_VOXELS) {
        voxels[voxel_count].x = x;
        voxels[voxel_count].y = y;
        voxels[voxel_count].z = z;
        voxels[voxel_count].col = col;
        voxel_count++;
    }
}

static void build_pickles_3d(void) {
    uint32_t fur = rgb(24, 24, 30);
    uint32_t tux = rgb(246, 246, 250);
    uint32_t eye = rgb(86, 226, 98);
    uint32_t nose = rgb(242, 138, 168);

    voxel_count = 0;
    // 3D blocky head (3x3x3) + ears
    for (int32_t y = -4; y <= -2; y++) {
        for (int32_t x = -1; x <= 1; x++) {
            for (int32_t z = -1; z <= 1; z++) {
                uint32_t c = fur;
                if (z == 1 && y == -3 && (x == -1 || x == 1)) c = eye;
                if (z == 1 && y == -2 && x == 0) c = nose;
                if (z == 1 && y == -2 && (x == -1 || x == 1)) c = tux;
                add_voxel(x, y, z, c);
            }
        }
    }
    add_voxel(-1, -5, 0, fur);
    add_voxel(1, -5, 0, fur);

    // Tuxedo torso (3x3x2)
    for (int32_t y = -1; y <= 1; y++) {
        for (int32_t x = -1; x <= 1; x++) {
            for (int32_t z = 0; z <= 1; z++) {
                uint32_t c = (z == 1 && x == 0) ? tux : fur;
                add_voxel(x, y, z, c);
            }
        }
    }
    // White tuxedo paws + wagging tail cubes
    add_voxel(-1, 2, 1, tux);
    add_voxel(1, 2, 1, tux);
    add_voxel(-1, 2, 0, fur);
    add_voxel(1, 2, 0, fur);
    add_voxel(0, 1, -1, fur);
    add_voxel(0, 0, -2, fur);
    add_voxel(0, -1, -2, tux);
}

static void draw_pickles_3d(int32_t cx, int32_t cy, uint32_t angle, int32_t bounce, int32_t blink) {
    int32_t sn = isin32(angle);
    int32_t cs = icos32(angle);
    uint32_t eye = rgb(86, 226, 98);
    uint32_t fur = rgb(24, 24, 30);

    for (uint32_t i = 0; i < voxel_count; i++) {
        int32_t vx = voxels[i].x * 16;
        int32_t vy = voxels[i].y * 16;
        int32_t vz = voxels[i].z * 16;
        int32_t rx = (vx * cs - vz * sn) >> 8;
        int32_t rz = (vx * sn + vz * cs) >> 8;
        int32_t ry = vy - bounce;
        int32_t persp = 240 + rz;
        if (persp < 80) persp = 80;
        voxels[i].sx = cx + (rx * 220) / persp;
        voxels[i].sy = cy + (ry * 220) / persp;
        voxels[i].sort_z = rz;
    }

    // Painter's algorithm sort (back to front)
    for (uint32_t i = 0; i < voxel_count; i++) {
        for (uint32_t j = i + 1; j < voxel_count; j++) {
            if (voxels[j].sort_z < voxels[i].sort_z) {
                voxel_t tmp = voxels[i];
                voxels[i] = voxels[j];
                voxels[j] = tmp;
            }
        }
    }

    for (uint32_t i = 0; i < voxel_count; i++) {
        uint32_t col = (blink && voxels[i].col == eye) ? fur : voxels[i].col;
        int32_t sz = 16 + (voxels[i].sort_z / 16);
        if (sz < 10) sz = 10;
        fill_rect(voxels[i].sx - sz / 2, voxels[i].sy - sz / 2, sz, sz, col);
        fill_rect(voxels[i].sx - sz / 2, voxels[i].sy - sz / 2, sz, 2, rgb(255, 255, 255));
    }
}

static void init_confetti(void) {
    uint32_t cols[5] = {
        rgb(255, 76, 76), rgb(255, 214, 52), rgb(72, 224, 108),
        rgb(64, 178, 255), rgb(244, 112, 232)
    };
    for (uint32_t i = 0; i < MAX_CONFETTI; i++) {
        confetti[i].x = (int32_t)((i * 73) % screen_w);
        confetti[i].y = (int32_t)((i * 29) % 240);
        confetti[i].vx = (int32_t)(i % 5) - 2;
        confetti[i].vy = 4 + (int32_t)(i % 4);
        confetti[i].col = cols[i % 5];
    }
}

static void draw_cursor(int32_t mx, int32_t my) {
    static const uint8_t ptr[12] = {
        0x80, 0xC0, 0xE0, 0xF0, 0xF8, 0xFC,
        0xFE, 0xF8, 0xD8, 0x8C, 0x0C, 0x00
    };
    for (int32_t r = 0; r < 12; r++) {
        for (int32_t c = 0; c < 8; c++) {
            if (ptr[r] & (0x80 >> c)) {
                put_px(mx + c + 1, my + r + 1, rgb(0, 0, 0));
                put_px(mx + c, my + r, rgb(255, 255, 255));
            }
        }
    }
}

static const char *daily_quest(uint32_t day_idx) {
    static const char *quests[4] = {
        "QUEST: PET 3D PICKLES",
        "QUEST: SCAN NVME DRIVES",
        "QUEST: CHECK USB 3.1 HUB",
        "QUEST: TEST A PE32 EXE"
    };
    return quests[day_idx & 3];
}

static void render_oobe(uint32_t frame, int32_t busy_mode) {
    fill_grad_v(0, 0, (int32_t)screen_w, (int32_t)screen_h, rgb(18, 66, 176), rgb(64, 152, 246));
    draw_text(64, 56, "WINDOT XP OOBE SETUP", 3, rgb(255, 255, 255));
    draw_text(64, 98, "BY TYLERSOFT CORP", 2, rgb(210, 232, 255));

    fill_rect(64, 150, 440, 260, rgb(242, 240, 232));
    fill_grad_v(64, 150, 440, 34, rgb(48, 134, 250), rgb(10, 74, 204));
    draw_text(80, 160, "CHOOSE YOUR MODE", 2, rgb(255, 255, 255));

    fill_rect(88, 210, 392, 52, busy_mode ? rgb(218, 222, 230) : rgb(82, 198, 92));
    draw_text(104, 228, "1: DAILY ADVENTURE", 2, busy_mode ? rgb(40, 44, 52) : rgb(255, 255, 255));

    fill_rect(88, 276, 392, 52, busy_mode ? rgb(82, 198, 92) : rgb(218, 222, 230));
    draw_text(104, 294, "2: BUSY QUIET MODE", 2, busy_mode ? rgb(255, 255, 255) : rgb(40, 44, 52));

    fill_rect(88, 344, 392, 46, rgb(28, 108, 232));
    draw_text(108, 360, "ENTER: INSTALL WINDOT", 2, rgb(255, 255, 255));

    int32_t bounce = isin32(frame) / 28;
    draw_pickles_3d(760, 340, frame / 2, bounce, (frame % 48) < 3);
    draw_text(672, 460, "3D PICKLES", 2, rgb(255, 255, 255));
}

static void render_party(uint32_t frame) {
    fill_grad_v(0, 0, (int32_t)screen_w, (int32_t)screen_h, rgb(42, 24, 118), rgb(24, 116, 218));
    for (uint32_t i = 0; i < MAX_CONFETTI; i++) {
        confetti[i].x = (confetti[i].x + confetti[i].vx + (int32_t)screen_w) % (int32_t)screen_w;
        confetti[i].y = (confetti[i].y + confetti[i].vy) % (int32_t)screen_h;
        fill_rect(confetti[i].x, confetti[i].y, 10, 10, confetti[i].col);
    }
    draw_text(220, 74, "PICKLES INSTALL PARTY!", 3, rgb(255, 236, 72));
    draw_text(286, 118, "WELCOME TO LEGENDXP", 2, rgb(255, 255, 255));
    int32_t jump = isin32(frame * 2);
    if (jump < 0) jump = -jump;
    draw_pickles_3d((int32_t)screen_w / 2, 390, frame, jump / 6, 0);
}

static void render_rsod(void) {
    fill_rect(0, 0, (int32_t)screen_w, (int32_t)screen_h, rgb(168, 16, 24));
    draw_text(72, 84, "TYLERSOFT RSOD", 4, rgb(255, 255, 255));
    draw_text(72, 152, "RED SCREEN OF DEATH", 2, rgb(255, 224, 128));
    draw_text(72, 212, "WINDOT XP LEGENDXP HALTED", 2, rgb(255, 255, 255));
    draw_text(72, 252, "STOP CODE: PICKLES CATNIP 001", 2, rgb(255, 255, 255));
    draw_text(72, 326, "PRESS ESC TO REBOOT DESKTOP", 2, rgb(255, 236, 150));
}

static void render_desktop(uint32_t frame, int32_t busy_mode, int32_t start_open) {
    fill_grad_v(0, 0, (int32_t)screen_w, 460, rgb(28, 102, 224), rgb(135, 198, 250));
    fill_grad_v(0, 440, (int32_t)screen_w, (int32_t)screen_h - 482, rgb(104, 192, 48), rgb(40, 124, 24));

    fill_rect(56, 56, 480, 220, rgb(240, 238, 226));
    fill_grad_v(56, 56, 480, 34, rgb(52, 138, 252), rgb(12, 76, 210));
    draw_text(70, 66, "WINDOT XP LEGENDXP", 2, rgb(255, 255, 255));
    draw_text(76, 112, busy_mode ? "MODE: BUSY QUIET" : "MODE: ADVENTURE", 2, rgb(22, 64, 148));
    draw_text(76, 152, busy_mode ? "QUESTS PAUSED" : daily_quest(frame >> 8), 2, rgb(36, 126, 46));
    draw_text(76, 194, "KEYS: B MODE P PARTY R RSOD", 2, rgb(60, 64, 72));

    int32_t bounce = busy_mode ? 0 : (isin32(frame) / 24);
    draw_pickles_3d((int32_t)screen_w - 190, (int32_t)screen_h - 210, busy_mode ? 4 : (frame / 2), bounce, (frame % 48) < 3);

    if (start_open) {
        int32_t my = (int32_t)screen_h - 262;
        fill_rect(0, my, 250, 220, rgb(252, 252, 252));
        fill_grad_v(0, my, 250, 40, rgb(34, 110, 226), rgb(14, 72, 182));
        draw_text(14, my + 12, "TYLERSOFT", 2, rgb(255, 255, 255));
        draw_text(14, my + 60, "B: TOGGLE BUSY", 2, rgb(28, 32, 40));
        draw_text(14, my + 98, "P: PICKLES PARTY", 2, rgb(28, 32, 40));
        draw_text(14, my + 136, "R: TRIGGER RSOD", 2, rgb(176, 20, 28));
    }

    fill_grad_v(0, (int32_t)screen_h - 42, (int32_t)screen_w, 42, rgb(49, 124, 240), rgb(22, 74, 184));
    fill_grad_v(0, (int32_t)screen_h - 42, 138, 42, rgb(84, 200, 88), rgb(38, 134, 44));
    draw_text(26, (int32_t)screen_h - 28, "START", 2, rgb(255, 255, 255));
    draw_text((int32_t)screen_w - 166, (int32_t)screen_h - 28, "TYLERSOFT", 2, rgb(240, 248, 255));
}

void kmain(uint32_t magic, multiboot_info_t *mbi) {
    if (magic != 0x2BADB002 || !(mbi->flags & (1 << 12))) return;

    fb = (uint8_t *)(uintptr_t)mbi->framebuffer_addr;
    pitch = mbi->framebuffer_pitch;
    screen_w = mbi->framebuffer_width <= MAX_W ? mbi->framebuffer_width : MAX_W;
    screen_h = mbi->framebuffer_height <= MAX_H ? mbi->framebuffer_height : MAX_H;

    build_pickles_3d();
    init_confetti();

    os_state_t state = STATE_OOBE;
    int32_t busy_mode = 0;
    int32_t start_open = 0;
    int32_t mx = (int32_t)screen_w / 2;
    int32_t my = (int32_t)screen_h / 2;
    uint32_t frame = 0;
    uint32_t party_end = 0;

    for (;;) {
        while (inb(0x64) & 1) {
            uint8_t sc = inb(0x60);
            if (sc == 0x02) busy_mode = 0;                         // '1' Adventure mode
            if (sc == 0x03) busy_mode = 1;                         // '2' Busy mode
            if (sc == 0x30) busy_mode = !busy_mode;                // 'B' toggle Busy
            if (sc == 0x13) state = STATE_RSOD;                    // 'R' test RSOD
            if (sc == 0x01 && state == STATE_RSOD) state = STATE_DESKTOP; // Esc
            if (sc == 0x19) { state = STATE_PARTY; party_end = frame + 90; } // 'P'
            if (sc == 0x48 || sc == 0x11) my -= 16;                // Up / W
            if (sc == 0x50 || sc == 0x1F) my += 16;                // Down / S
            if (sc == 0x4B || sc == 0x1E) mx -= 16;                // Left / A
            if (sc == 0x4D || sc == 0x20) mx += 16;                // Right / D
            if (sc == 0x1C || sc == 0x39) {                        // Enter / Space
                if (state == STATE_OOBE) {
                    state = STATE_PARTY;
                    party_end = frame + 90;
                } else if (state == STATE_DESKTOP) {
                    start_open = !start_open;
                }
            }
        }
        if (mx < 0) mx = 0;
        if (my < 0) my = 0;
        if (mx >= (int32_t)screen_w - 8) mx = (int32_t)screen_w - 8;
        if (my >= (int32_t)screen_h - 12) my = (int32_t)screen_h - 12;

        if (state == STATE_PARTY && frame >= party_end) state = STATE_DESKTOP;

        if (state == STATE_OOBE) render_oobe(frame, busy_mode);
        else if (state == STATE_PARTY) render_party(frame);
        else if (state == STATE_RSOD) render_rsod();
        else render_desktop(frame, busy_mode, start_open);

        if (state != STATE_RSOD) draw_cursor(mx, my);
        present();

        for (volatile uint32_t d = 0; d < 250000; d++) {}
        frame++;
    }
}

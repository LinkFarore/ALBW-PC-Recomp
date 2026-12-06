/* ALBW reference harness: a minimal libretro frontend around Azahar's core.
 *
 * Development tool only (never shipped). Drives the original game in the
 * emulator over a line protocol on stdin/stdout, so scenarios can run on both
 * the reference and the native port and be compared.
 *
 *   ref CORE.so ROM [--system DIR] [--save DIR]
 *
 * Commands (one per line; every reply ends with a line "ok" or "err ..."):
 *   frames N              run N frames
 *   hold KEYS             set held buttons (a,b,x,y,l,r,zl,zr,start,select,up,down,left,right)
 *   release               release all buttons and the touch screen
 *   stick X Y             circle pad, -32768..32767 (0 0 = centre)
 *   cstick X Y            C-stick
 *   touch X Y | untouch   bottom-screen touch in 3DS pixels (320x240)
 *   read ADDR LEN         hex dump of guest memory (current process)
 *   write ADDR HEX        write bytes
 *   regs                  r0..r15
 *   shot PATH             save the last frame as a binary PPM
 *   save PATH | load PATH savestate to/from a file
 *   quit
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "libretro.h"

static void (*p_retro_init)(void);
static void (*p_retro_set_environment)(retro_environment_t);
static void (*p_retro_set_video_refresh)(retro_video_refresh_t);
static void (*p_retro_set_audio_sample)(retro_audio_sample_t);
static void (*p_retro_set_audio_sample_batch)(retro_audio_sample_batch_t);
static void (*p_retro_set_input_poll)(retro_input_poll_t);
static void (*p_retro_set_input_state)(retro_input_state_t);
static bool (*p_retro_load_game)(const struct retro_game_info*);
static void (*p_retro_run)(void);
static size_t (*p_retro_serialize_size)(void);
static bool (*p_retro_serialize)(void*, size_t);
static bool (*p_retro_unserialize)(const void*, size_t);
static int (*p_read)(uint32_t, void*, uint32_t);
static int (*p_write)(uint32_t, const void*, uint32_t);
static int (*p_regs)(uint32_t*);

static const char* g_system_dir = ".";
static const char* g_save_dir = ".";
static enum retro_pixel_format g_fmt = RETRO_PIXEL_FORMAT_0RGB1555;
static uint8_t* g_frame;
static unsigned g_fw, g_fh;
static size_t g_fpitch;
static uint32_t g_buttons;
static int16_t g_stick[2], g_cstick[2];
static int g_touch, g_tx, g_ty;
static bool g_quiet_log = true;

static void log_cb(enum retro_log_level level, const char* fmt, ...) {
    if (g_quiet_log && level < RETRO_LOG_WARN) return;
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[core] ");
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

static const char* option_value(const char* key) {
    if (!strcmp(key, "citra_graphics_api")) return "Software";
    if (!strcmp(key, "citra_is_new_3ds")) return "Old 3DS";
    if (!strcmp(key, "citra_use_cpu_jit")) return "enabled";
    if (!strcmp(key, "citra_layout_option")) return "default";
    if (!strcmp(key, "citra_region_value")) return "Auto";
    if (!strcmp(key, "citra_language_value")) return "English";
    if (!strcmp(key, "citra_resolution_factor")) return "1";
    return NULL;
}

static bool env_cb(unsigned cmd, void* data) {
    switch (cmd & 0xFFFF) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback*)data)->log = log_cb;
        return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char**)data = g_system_dir;
        return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char**)data = g_save_dir;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        g_fmt = *(const enum retro_pixel_format*)data;
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable* v = data;
        v->value = option_value(v->key);
        return v->value != NULL;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool*)data = false;
        return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
        *(unsigned*)data = 0;
        return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool*)data = true;
        return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        return true;
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
        *(unsigned*)data = RETRO_HW_CONTEXT_NONE;
        return true;
    default:
        return false;
    }
}

static void video_cb(const void* data, unsigned w, unsigned h, size_t pitch) {
    if (!data) return; /* duplicate frame */
    size_t bpp = g_fmt == RETRO_PIXEL_FORMAT_XRGB8888 ? 4 : 2;
    if (w != g_fw || h != g_fh || !g_frame) {
        free(g_frame);
        g_frame = malloc((size_t)w * h * bpp);
        g_fw = w;
        g_fh = h;
    }
    g_fpitch = (size_t)w * bpp;
    for (unsigned y = 0; y < h; y++)
        memcpy(g_frame + y * g_fpitch, (const uint8_t*)data + y * pitch, g_fpitch);
}

/* Audio recording to WAV ("wav PATH" / "wav off"); the core's own rate. */
static FILE* g_wav;
static uint32_t g_wav_bytes;
static double g_sample_rate = 32728.0;
static void audio_cb(int16_t l, int16_t r) {
    if (g_wav) { int16_t f[2] = {l, r}; fwrite(f, 2, 2, g_wav); g_wav_bytes += 4; }
}
static size_t audio_batch_cb(const int16_t* d, size_t n) {
    if (g_wav) { fwrite(d, 4, n, g_wav); g_wav_bytes += (uint32_t)(n * 4); }
    return n;
}
static void wav_le32(unsigned char* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> (8 * i)); }
static void wav_close(void) {
    if (!g_wav) return;
    unsigned char h[44] = {0};
    uint32_t rate = (uint32_t)(g_sample_rate + 0.5);
    memcpy(h, "RIFF", 4); wav_le32(h + 4, 36 + g_wav_bytes); memcpy(h + 8, "WAVEfmt ", 8);
    wav_le32(h + 16, 16); h[20] = 1; h[22] = 2; wav_le32(h + 24, rate); wav_le32(h + 28, rate * 4);
    h[32] = 4; h[34] = 16; memcpy(h + 36, "data", 4); wav_le32(h + 40, g_wav_bytes);
    fseek(g_wav, 0, SEEK_SET); fwrite(h, 1, 44, g_wav); fclose(g_wav); g_wav = NULL;
}
static void poll_cb(void) {}

static int16_t input_cb(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (port != 0) return 0;
    switch (device) {
    case RETRO_DEVICE_JOYPAD:
        if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)g_buttons;
        return (g_buttons >> id) & 1;
    case RETRO_DEVICE_ANALOG:
        if (index == RETRO_DEVICE_INDEX_ANALOG_LEFT)
            return id == RETRO_DEVICE_ID_ANALOG_X ? g_stick[0] : g_stick[1];
        if (index == RETRO_DEVICE_INDEX_ANALOG_RIGHT)
            return id == RETRO_DEVICE_ID_ANALOG_X ? g_cstick[0] : g_cstick[1];
        return 0;
    case RETRO_DEVICE_POINTER:
        /* The default layout stacks top (400x240) above bottom (320x240,
         * centred). Map 3DS bottom-screen pixels to pointer space. */
        if (!g_touch || !g_fw || !g_fh) return 0;
        if (id == RETRO_DEVICE_ID_POINTER_PRESSED) return 1;
        if (id == RETRO_DEVICE_ID_POINTER_X) {
            int px = 40 + g_tx; /* bottom screen offset inside 400 wide */
            return (int16_t)((px * 65535) / 400 - 32768);
        }
        if (id == RETRO_DEVICE_ID_POINTER_Y) {
            int py = 240 + g_ty;
            return (int16_t)((py * 65535) / 480 - 32768);
        }
        return 0;
    default:
        return 0;
    }
}

static int button_id(const char* s) {
    static const struct { const char* n; int id; } map[] = {
        {"a", RETRO_DEVICE_ID_JOYPAD_A},       {"b", RETRO_DEVICE_ID_JOYPAD_B},
        {"x", RETRO_DEVICE_ID_JOYPAD_X},       {"y", RETRO_DEVICE_ID_JOYPAD_Y},
        {"l", RETRO_DEVICE_ID_JOYPAD_L},       {"r", RETRO_DEVICE_ID_JOYPAD_R},
        {"zl", RETRO_DEVICE_ID_JOYPAD_L2},     {"zr", RETRO_DEVICE_ID_JOYPAD_R2},
        {"start", RETRO_DEVICE_ID_JOYPAD_START}, {"select", RETRO_DEVICE_ID_JOYPAD_SELECT},
        {"up", RETRO_DEVICE_ID_JOYPAD_UP},     {"down", RETRO_DEVICE_ID_JOYPAD_DOWN},
        {"left", RETRO_DEVICE_ID_JOYPAD_LEFT}, {"right", RETRO_DEVICE_ID_JOYPAD_RIGHT},
    };
    for (size_t i = 0; i < sizeof map / sizeof *map; i++)
        if (!strcmp(map[i].n, s)) return map[i].id;
    return -1;
}

static void* sym(void* h, const char* name) {
    void* p = dlsym(h, name);
    if (!p) {
        fprintf(stderr, "missing symbol %s\n", name);
        exit(2);
    }
    return p;
}

static bool write_ppm(const char* path) {
    if (!g_frame) return false;
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "P6\n%u %u\n255\n", g_fw, g_fh);
    for (unsigned y = 0; y < g_fh; y++)
        for (unsigned x = 0; x < g_fw; x++) {
            uint8_t rgb[3];
            if (g_fmt == RETRO_PIXEL_FORMAT_XRGB8888) {
                uint32_t p = ((uint32_t*)(g_frame + y * g_fpitch))[x];
                rgb[0] = p >> 16; rgb[1] = p >> 8; rgb[2] = p;
            } else {
                uint16_t p = ((uint16_t*)(g_frame + y * g_fpitch))[x];
                if (g_fmt == RETRO_PIXEL_FORMAT_RGB565) {
                    rgb[0] = ((p >> 11) & 31) << 3; rgb[1] = ((p >> 5) & 63) << 2; rgb[2] = (p & 31) << 3;
                } else {
                    rgb[0] = ((p >> 10) & 31) << 3; rgb[1] = ((p >> 5) & 31) << 3; rgb[2] = (p & 31) << 3;
                }
            }
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
    return true;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: ref CORE.so ROM [--system DIR] [--save DIR] [--verbose]\n");
        return 2;
    }
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--system") && i + 1 < argc) g_system_dir = argv[++i];
        else if (!strcmp(argv[i], "--save") && i + 1 < argc) g_save_dir = argv[++i];
        else if (!strcmp(argv[i], "--verbose")) g_quiet_log = false;
    }
    void* h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return 2;
    }
    p_retro_init = sym(h, "retro_init");
    p_retro_set_environment = sym(h, "retro_set_environment");
    p_retro_set_video_refresh = sym(h, "retro_set_video_refresh");
    p_retro_set_audio_sample = sym(h, "retro_set_audio_sample");
    p_retro_set_audio_sample_batch = sym(h, "retro_set_audio_sample_batch");
    p_retro_set_input_poll = sym(h, "retro_set_input_poll");
    p_retro_set_input_state = sym(h, "retro_set_input_state");
    p_retro_load_game = sym(h, "retro_load_game");
    p_retro_run = sym(h, "retro_run");
    p_retro_serialize_size = sym(h, "retro_serialize_size");
    p_retro_serialize = sym(h, "retro_serialize");
    p_retro_unserialize = sym(h, "retro_unserialize");
    p_read = sym(h, "albwref_read");
    p_write = sym(h, "albwref_write");
    p_regs = sym(h, "albwref_regs");

    p_retro_set_environment(env_cb);
    p_retro_init();
    p_retro_set_video_refresh(video_cb);
    p_retro_set_audio_sample(audio_cb);
    p_retro_set_audio_sample_batch(audio_batch_cb);
    p_retro_set_input_poll(poll_cb);
    p_retro_set_input_state(input_cb);

    struct retro_game_info info = {argv[2], NULL, 0, NULL};
    if (!p_retro_load_game(&info)) {
        printf("err load_game\n");
        return 1;
    }
    {
        void (*get_av)(struct retro_system_av_info*) = sym(h, "retro_get_system_av_info");
        struct retro_system_av_info av;
        memset(&av, 0, sizeof av);
        get_av(&av);
        if (av.timing.sample_rate > 0) g_sample_rate = av.timing.sample_rate;
    }
    printf("ok ready\n");
    fflush(stdout);

    char line[1 << 16];
    while (fgets(line, sizeof line, stdin)) {
        char cmd[32] = {0};
        sscanf(line, "%31s", cmd);
        char* rest = line + strlen(cmd);
        if (!strcmp(cmd, "wav")) {
            char path[4096] = {0};
            sscanf(rest, "%4095s", path);
            wav_close();
            if (strcmp(path, "off")) {
                g_wav = fopen(path, "wb");
                g_wav_bytes = 0;
                if (g_wav) { unsigned char h[44] = {0}; fwrite(h, 1, 44, g_wav); }
                printf(g_wav ? "ok\n" : "err can't write\n");
            } else {
                printf("ok\n");
            }
        } else if (!strcmp(cmd, "frames")) {
            long n = strtol(rest, NULL, 0);
            for (long i = 0; i < n; i++) p_retro_run();
            printf("ok\n");
        } else if (!strcmp(cmd, "hold")) {
            g_buttons = 0;
            for (char* t = strtok(rest, " \t\r\n,"); t; t = strtok(NULL, " \t\r\n,")) {
                int id = button_id(t);
                if (id >= 0) g_buttons |= 1u << id;
            }
            printf("ok\n");
        } else if (!strcmp(cmd, "release")) {
            g_buttons = 0; g_touch = 0;
            g_stick[0] = g_stick[1] = g_cstick[0] = g_cstick[1] = 0;
            printf("ok\n");
        } else if (!strcmp(cmd, "stick") || !strcmp(cmd, "cstick")) {
            int x = 0, y = 0;
            sscanf(rest, "%d %d", &x, &y);
            int16_t* s = cmd[0] == 's' ? g_stick : g_cstick;
            s[0] = (int16_t)x; s[1] = (int16_t)y;
            printf("ok\n");
        } else if (!strcmp(cmd, "touch")) {
            sscanf(rest, "%d %d", &g_tx, &g_ty);
            g_touch = 1;
            printf("ok\n");
        } else if (!strcmp(cmd, "untouch")) {
            g_touch = 0;
            printf("ok\n");
        } else if (!strcmp(cmd, "read")) {
            unsigned long a = 0, n = 0;
            sscanf(rest, "%lx %lu", &a, &n);
            if (n > 1 << 20) n = 1 << 20;
            uint8_t* b = malloc(n ? n : 1);
            if (p_read((uint32_t)a, b, (uint32_t)n) != 0) printf("err read\n");
            else {
                for (unsigned long i = 0; i < n; i++) printf("%02x", b[i]);
                printf("\nok\n");
            }
            free(b);
        } else if (!strcmp(cmd, "write")) {
            unsigned long a = 0;
            char hex[1 << 15] = {0};
            sscanf(rest, "%lx %32767s", &a, hex);
            size_t n = strlen(hex) / 2;
            uint8_t* b = malloc(n ? n : 1);
            for (size_t i = 0; i < n; i++) sscanf(hex + 2 * i, "%2hhx", &b[i]);
            printf(p_write((uint32_t)a, b, (uint32_t)n) == 0 ? "ok\n" : "err write\n");
            free(b);
        } else if (!strcmp(cmd, "regs")) {
            uint32_t r[16];
            if (p_regs(r) != 0) printf("err regs\n");
            else {
                for (int i = 0; i < 16; i++) printf("%08x%c", r[i], i == 15 ? '\n' : ' ');
                printf("ok\n");
            }
        } else if (!strcmp(cmd, "shot")) {
            char path[4096] = {0};
            sscanf(rest, "%4095s", path);
            printf(write_ppm(path) ? "ok %u %u\n" : "err shot\n", g_fw, g_fh);
        } else if (!strcmp(cmd, "save") || !strcmp(cmd, "load")) {
            char path[4096] = {0};
            sscanf(rest, "%4095s", path);
            if (cmd[0] == 's') {
                size_t n = p_retro_serialize_size();
                void* b = malloc(n);
                bool okk = p_retro_serialize(b, n);
                FILE* f = okk ? fopen(path, "wb") : NULL;
                if (f) { fwrite(b, 1, n, f); fclose(f); }
                printf(f ? "ok %zu\n" : "err save\n", n);
                free(b);
            } else {
                FILE* f = fopen(path, "rb");
                if (!f) { printf("err load\n"); }
                else {
                    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
                    void* b = malloc(n);
                    fread(b, 1, n, f); fclose(f);
                    printf(p_retro_unserialize(b, n) ? "ok\n" : "err load\n");
                    free(b);
                }
            }
        } else if (!strcmp(cmd, "quit")) {
            wav_close();
            printf("ok\n");
            fflush(stdout);
            _exit(0);
        } else if (cmd[0]) {
            printf("err unknown %s\n", cmd);
        }
        fflush(stdout);
    }
    return 0;
}

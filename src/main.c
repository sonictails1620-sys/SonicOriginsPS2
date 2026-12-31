#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <sbv_patches.h>
#include <libpad.h>
#include <audsrv.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <dirent.h>
#include <sys/stat.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern unsigned char audsrv_irx[];
extern unsigned int size_audsrv_irx;

#define MAX_GAMES 5
#define AUDIO_CHUNK 4096
#define MAX_ENTRIES 64
#define CFG_PATH "mc0:/SONIC_ORIGINS.CFG"

typedef struct {
    const char *title;
    const char *subtitle;
    const char *elf_path;
    const char *bgm_path;
    u64 accent_color;
    int is_secret;
} GameEntry;

static GameEntry games[MAX_GAMES] = {
    { "SONIC 1 FOREVER",          "Green Hill Zone - RSDKv4",    "cdfs:/S1F/RSDKV4.ELF;1",     "cdfs:/AUDIO/BGM_S1.WAV;1",    GS_SETREG_RGBAQ(0x20, 0x80, 0xFF, 0x80, 0x00), 0 },
    { "SONIC 2 ABSOLUTE",         "Chemical Plant - RSDKv4",     "cdfs:/S2A/RSDKV4.ELF;1",     "cdfs:/AUDIO/BGM_S2.WAV;1",    GS_SETREG_RGBAQ(0xFF, 0xA5, 0x00, 0x80, 0x00), 0 },
    { "SONIC CD MIRACLE EDITION", "Stardust Speedway - RSDKv3",  "cdfs:/SCD/RSDKV3.ELF;1",     "cdfs:/AUDIO/BGM_SCD.WAV;1",   GS_SETREG_RGBAQ(0xD0, 0x40, 0xFF, 0x80, 0x00), 0 },
    { "SONIC 3 A.I.R.",           "Angel Island Zone - Edition", "cdfs:/S3AIR/PICODRIVE.ELF;1", "cdfs:/AUDIO/BGM_S3.WAV;1",    GS_SETREG_RGBAQ(0xFF, 0x30, 0x30, 0x80, 0x00), 0 },
    { "SONIC MANIA PLUS",         "Studiopolis Zone [SECRETO]",  "cdfs:/MANIA/RSDKV5.ELF;1",   "cdfs:/AUDIO/BGM_MANIA.WAV;1", GS_SETREG_RGBAQ(0xFF, 0xD7, 0x00, 0x80, 0x00), 1 }
};

static char custom_data_paths[MAX_GAMES][256];
static const char *s3_achievements[] = {
    "[*] Angel Island Act 1 - Superado",
    "[*] Hydrocity Zone - Escudo Burbuja",
    "[ ] Chaos Emeralds (5/7) - En progreso",
    "[ ] Super Emeralds - Bloqueado",
    "[ ] Doomsday Zone - Final Verdadero"
};

static char padBuf[256] __attribute__((aligned(64)));
static FILE *bgm_file = NULL;
static char audio_buf[AUDIO_CHUNK];

static void save_config(void) {
    FILE *f = fopen(CFG_PATH, "wb");
    if (f) { fwrite(custom_data_paths, sizeof(custom_data_paths), 1, f); fclose(f); }
}

static void load_config(void) {
    memset(custom_data_paths, 0, sizeof(custom_data_paths));
    FILE *f = fopen(CFG_PATH, "rb");
    if (f) { fread(custom_data_paths, sizeof(custom_data_paths), 1, f); fclose(f); }
}

static void reset_iop(void) {
    SifInitRpc(0);
    while (!SifIopReset("", 0)) {};
    while (!SifIopSync()) {};
    SifInitRpc(0);
    sbv_patch_enable_lmb();
    sbv_patch_disable_prefix_check();
}

static void init_modules(void) {
    int ret = 0;
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    SifLoadModule("rom0:MCMAN", 0, NULL);
    SifLoadModule("rom0:MCSERV", 0, NULL);
    SifLoadModule("rom0:LIBSD", 0, NULL);
    SifLoadModule("rom0:USBD", 0, NULL);
    SifLoadModule("rom0:USBHDFSD", 0, NULL);
    SifExecModuleBuffer(audsrv_irx, size_audsrv_irx, 0, NULL, &ret);
    audsrv_init();
}

static void start_bgm(const char *path) {
    if (bgm_file) { audsrv_stop_audio(); fclose(bgm_file); bgm_file = NULL; }
    bgm_file = fopen(path, "rb");
    if (!bgm_file) {
        char alt[64];
        snprintf(alt, sizeof(alt), "cdrom0:%s", path + 5);
        bgm_file = fopen(alt, "rb");
    }
    if (bgm_file) {
        fseek(bgm_file, 44, SEEK_SET);
        struct audsrv_fmt_t fmt = { 44100, 16, 2 };
        audsrv_set_format(&fmt);
        audsrv_set_volume(MAX_VOLUME);
    }
}

static void update_bgm_stream(void) {
    if (!bgm_file) return;
    if (audsrv_queued() < AUDIO_CHUNK * 2) {
        size_t n = fread(audio_buf, 1, AUDIO_CHUNK, bgm_file);
        if (n == 0) { fseek(bgm_file, 44, SEEK_SET); n = fread(audio_buf, 1, AUDIO_CHUNK, bgm_file); }
        if (n > 0) audsrv_play_audio(audio_buf, n);
    }
}
                    gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 240, 3, 0.46f, green, assigned);
                } else {
                    gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 240, 3, 0.46f, gray, "Archivo: Sin asignar");
                }
                gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 270, 3, 0.48f, gold, selected == 3 ? "[TRIANGULO] Logros   [CIRCULO] Elegir .BIN" : "[TRIANGULO] Elegir Data.rsdk (USB / MX4SIO)");
            }
            gsKit_prim_sprite(gsGlobal, 0, 392, 640, 448, 1, card_bg);
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 24, 408, 2, 0.58f, white, "[IZQ/DER] Cambiar    [X] Iniciar");
        }
        gsKit_queue_exec(gsGlobal); gsKit_sync_flip(gsGlobal);
        if (!show_warning && frame < 5) frame++;
    }
    return 0;
}

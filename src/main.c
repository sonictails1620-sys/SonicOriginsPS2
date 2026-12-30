#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <sbv_patches.h>
#include <libcdvd.h>
#include <libpad.h>
#include <audsrv.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern unsigned char audsrv_irx[];
extern unsigned int size_audsrv_irx;

#define MAX_GAMES 5
#define AUDIO_CHUNK 4096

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
    SifLoadModule("rom0:LIBSD", 0, NULL);
    sceCdInit(SCECdINoD);
    SifExecModuleBuffer(audsrv_irx, size_audsrv_irx, 0, NULL, &ret);
    audsrv_init();
}

static void start_bgm(const char *path) {
    if (bgm_file) {
        audsrv_stop_audio();
        fclose(bgm_file);
        bgm_file = NULL;
    }
    bgm_file = fopen(path, "rb");
    if (!bgm_file) {
        char fallback[64];
        snprintf(fallback, sizeof(fallback), "mass:%s", path + 5);
        char *semi = strchr(fallback, ';');
        if (semi) *semi = '\0';
        bgm_file = fopen(fallback, "rb");
    }
    if (bgm_file) {
        fseek(bgm_file, 44, SEEK_SET);
        struct audsrv_fmt_t fmt;
        fmt.bits = 16;
        fmt.freq = 44100;
        fmt.channels = 2;
        audsrv_set_format(&fmt);
        audsrv_set_volume(MAX_VOLUME);
    }
}

static void update_bgm_stream(void) {
    if (!bgm_file) return;
    if (audsrv_queued() < AUDIO_CHUNK * 2) {
        size_t n = fread(audio_buf, 1, AUDIO_CHUNK, bgm_file);
        if (n == 0) {
            fseek(bgm_file, 44, SEEK_SET);
            n = fread(audio_buf, 1, AUDIO_CHUNK, bgm_file);
        }
        if (n > 0) audsrv_play_audio(audio_buf, n);
    }
}

static void launch_game(const char *elf_path) {
    if (bgm_file) {
        audsrv_stop_audio();
        fclose(bgm_file);
        bgm_file = NULL;
    }
    audsrv_quit();
    char clean_path[128];
    strncpy(clean_path, elf_path, sizeof(clean_path) - 1);
    clean_path[sizeof(clean_path) - 1] = '\0';

    FILE *test = fopen(clean_path, "rb");
    if (!test) {
        snprintf(clean_path, sizeof(clean_path), "mass:%s", elf_path + 5);
        char *semi = strchr(clean_path, ';');
        if (semi) *semi = '\0';
    } else {
        fclose(test);
    }

    char *args[1] = { clean_path };
    LoadExecPS2(clean_path, 1, args);
}

int main(int argc, char *argv[]) {
    reset_iop();
    init_modules();

    padInit(0);
    padPortOpen(0, 0, padBuf);

    GSGLOBAL *gsGlobal = gsKit_init_global();
    gsGlobal->Mode = GS_MODE_NTSC;
    gsGlobal->Interlace = GS_INTERLACED;
    gsGlobal->Field = GS_FIELD;
    gsGlobal->Width = 640;
    gsGlobal->Height = 448;
    gsGlobal->PSM = GS_PSM_CT24;
    gsGlobal->PSMZ = GS_PSMZ_16S;
    gsGlobal->DoubleBuffering = GS_SETTING_ON;
    gsGlobal->ZBuffering = GS_SETTING_OFF;

    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);

    gsKit_init_screen(gsGlobal);
    gsKit_mode_switch(gsGlobal, GS_ONESHOT);

    GSFONTM *gsFontM = gsKit_init_fontm();
    gsKit_fontm_upload(gsGlobal, gsFontM);
    gsFontM->Spacing = 0.85f;

    u64 bg_dark  = GS_SETREG_RGBAQ(0x0B, 0x10, 0x24, 0x80, 0x00);
    u64 card_bg  = GS_SETREG_RGBAQ(0x16, 0x22, 0x48, 0x80, 0x00);
    u64 white    = GS_SETREG_RGBAQ(0xFF, 0xFF, 0xFF, 0x80, 0x00);
    u64 gray     = GS_SETREG_RGBAQ(0xA0, 0xB0, 0xD0, 0x80, 0x00);
    u64 gold     = GS_SETREG_RGBAQ(0xFF, 0xD7, 0x00, 0x80, 0x00);

    int selected = 0;
    int mania_unlocked = 0;
    int show_achievements = 0;
    u32 old_pad = 0;
    struct padButtonStatus buttons;

    start_bgm(games[selected].bgm_path);

    while (1) {
        update_bgm_stream();

        int state = padGetState(0, 0);
        if (state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1) {
            if (padRead(0, 0, &buttons) != 0) {
                u32 paddata = 0xffff ^ buttons.btns;
                u32 new_pad = paddata & ~old_pad;
                old_pad = paddata;

                int total_visible = mania_unlocked ? 5 : 4;

                if (new_pad & PAD_SELECT && !mania_unlocked) {
                    mania_unlocked = 1;
                    selected = 4;
                    start_bgm(games[selected].bgm_path);
                }
                if (new_pad & PAD_LEFT) {
                    selected = (selected - 1 + total_visible) % total_visible;
                    show_achievements = 0;
                    start_bgm(games[selected].bgm_path);
                }
                if (new_pad & PAD_RIGHT) {
                    selected = (selected + 1) % total_visible;
                    show_achievements = 0;
                    start_bgm(games[selected].bgm_path);
                }
                if ((new_pad & PAD_TRIANGLE) && selected == 3) {
                    show_achievements = !show_achievements;
                }
                if (new_pad & PAD_CROSS) {
                    launch_game(games[selected].elf_path);
                }
            }
        }

        gsKit_clear(gsGlobal, bg_dark);

        gsKit_prim_sprite(gsGlobal, 0, 0, 640, 56, 1, games[selected].accent_color);
        gsKit_fontm_print_scaled(gsGlobal, gsFontM, 24, 14, 2, 0.85f, white, "SONIC ORIGINS COLLECTION - PS2");

        gsKit_prim_sprite(gsGlobal, 40, 80, 600, 310, 1, card_bg);
        gsKit_prim_sprite(gsGlobal, 40, 80, 600, 88, 2, games[selected].accent_color);

        gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 110, 3, 0.90f,
            games[selected].is_secret ? gold : white, games[selected].title);
        gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 150, 3, 0.65f, gray, games[selected].subtitle);

        if (selected == 3 && show_achievements) {
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 185, 3, 0.60f, gold, "LOGROS SONIC 3 A.I.R.:");
            for (int i = 0; i < 5; i++) {
                gsKit_fontm_print_scaled(gsGlobal, gsFontM, 74, 210 + (i * 18), 3, 0.52f, white, s3_achievements[i]);
            }
        } else {
            char counter[64];
            snprintf(counter, sizeof(counter), "<  JUEGO %d DE %d  >", selected + 1, mania_unlocked ? 5 : 4);
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 220, 3, 0.70f, white, counter);
            if (selected == 3) {
                gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 260, 3, 0.55f, gold, "[TRIANGULO] Ver Logros y Extras de S3 A.I.R.");
            }
        }

        gsKit_prim_sprite(gsGlobal, 0, 392, 640, 448, 1, card_bg);
        gsKit_fontm_print_scaled(gsGlobal, gsFontM, 24, 408, 2, 0.58f, white, "[IZQ/DER] Cambiar Juego    [X] Iniciar");

        gsKit_queue_exec(gsGlobal);
        gsKit_sync_flip(gsGlobal);
    }

    return 0;
}

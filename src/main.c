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

typedef struct { const char *title, *subtitle, *elf_path, *bgm_path; u64 accent_color; int is_secret; } GameEntry;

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

static void save_config(void) { FILE *f = fopen(CFG_PATH, "wb"); if (f) { fwrite(custom_data_paths, sizeof(custom_data_paths), 1, f); fclose(f); } }
static void load_config(void) { memset(custom_data_paths, 0, sizeof(custom_data_paths)); FILE *f = fopen(CFG_PATH, "rb"); if (f) { fread(custom_data_paths, sizeof(custom_data_paths), 1, f); fclose(f); } }
static void reset_iop(void) { SifInitRpc(0); while (!SifIopReset("", 0)) {}; while (!SifIopSync()) {}; SifInitRpc(0); sbv_patch_enable_lmb(); sbv_patch_disable_prefix_check(); }

static void init_modules(void) {
    int ret = 0;
    SifLoadModule("rom0:SIO2MAN", 0, NULL); SifLoadModule("rom0:PADMAN", 0, NULL);
    SifLoadModule("rom0:MCMAN", 0, NULL); SifLoadModule("rom0:MCSERV", 0, NULL);
    SifLoadModule("rom0:LIBSD", 0, NULL); SifLoadModule("rom0:USBD", 0, NULL); SifLoadModule("rom0:USBHDFSD", 0, NULL);
    SifExecModuleBuffer(audsrv_irx, size_audsrv_irx, 0, NULL, &ret); audsrv_init();
}

static void start_bgm(const char *path) {
    if (bgm_file) { audsrv_stop_audio(); fclose(bgm_file); bgm_file = NULL; }
    bgm_file = fopen(path, "rb");
    if (!bgm_file) { char alt[64]; snprintf(alt, sizeof(alt), "cdrom0:%s", path + 5); bgm_file = fopen(alt, "rb"); }
    if (bgm_file) { fseek(bgm_file, 44, SEEK_SET); struct audsrv_fmt_t fmt = { 44100, 16, 2 }; audsrv_set_format(&fmt); audsrv_set_volume(MAX_VOLUME); }
}

static void update_bgm_stream(void) {
    if (!bgm_file) return;
    if (audsrv_queued() < AUDIO_CHUNK * 2) {
        size_t n = fread(audio_buf, 1, AUDIO_CHUNK, bgm_file);
        if (n == 0) { fseek(bgm_file, 44, SEEK_SET); n = fread(audio_buf, 1, AUDIO_CHUNK, bgm_file); }
        if (n > 0) audsrv_play_audio(audio_buf, n);
    }
}
static void launch_game(int idx) {
    if (bgm_file) { audsrv_stop_audio(); fclose(bgm_file); bgm_file = NULL; }
    audsrv_quit();
    char elf[128]; strncpy(elf, games[idx].elf_path, sizeof(elf) - 1); elf[sizeof(elf) - 1] = '\0';
    if (custom_data_paths[idx][0] != '\0') { char *args[2] = { elf, custom_data_paths[idx] }; LoadExecPS2(elf, 2, args); }
    else { char *args[1] = { elf }; LoadExecPS2(elf, 1, args); }
}

typedef struct { char name[128]; int is_dir; } FileItem;

static int list_directory(const char *path, FileItem *items) {
    int count = 0;
    if (strcmp(path, "ROOT") == 0) {
        const char *devs[] = { "mass:/", "mc0:/", "mc1:/", "cdfs:/" };
        for (int i = 0; i < 4; i++) { strcpy(items[count].name, devs[i]); items[count].is_dir = 1; count++; }
        return count;
    }
    strcpy(items[count].name, ".."); items[count].is_dir = 1; count++;
    DIR *d = opendir(path); if (!d) return count;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && count < MAX_ENTRIES) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        strncpy(items[count].name, ent->d_name, 127); items[count].name[127] = '\0';
        char full[256]; snprintf(full, sizeof(full), "%s%s", path, ent->d_name);
        struct stat st; items[count].is_dir = (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) ? 1 : 0; count++;
    }
    closedir(d); return count;
}

int main(int argc, char *argv[]) {
    reset_iop(); init_modules(); load_config(); padInit(0); padPortOpen(0, 0, padBuf);
    GSGLOBAL *gsGlobal = gsKit_init_global();
    gsGlobal->Mode = GS_MODE_NTSC; gsGlobal->Interlace = GS_INTERLACED; gsGlobal->Field = GS_FIELD;
    gsGlobal->Width = 640; gsGlobal->Height = 448; gsGlobal->PSM = GS_PSM_CT24; gsGlobal->PSMZ = GS_PSMZ_16S;
    gsGlobal->DoubleBuffering = GS_SETTING_ON; gsGlobal->ZBuffering = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF); gsKit_init_screen(gsGlobal); gsKit_mode_switch(gsGlobal, GS_ONESHOT);
    GSFONTM *gsFontM = gsKit_init_fontm(); gsKit_fontm_upload(gsGlobal, gsFontM); gsFontM->Spacing = 0.85f;
    u64 bg_dark = GS_SETREG_RGBAQ(0x0B, 0x10, 0x24, 0x80, 0x00), card_bg = GS_SETREG_RGBAQ(0x16, 0x22, 0x48, 0x80, 0x00);
    u64 white = GS_SETREG_RGBAQ(0xFF, 0xFF, 0xFF, 0x80, 0x00), gray = GS_SETREG_RGBAQ(0xA0, 0xB0, 0xD0, 0x80, 0x00);
    u64 gold = GS_SETREG_RGBAQ(0xFF, 0xD7, 0x00, 0x80, 0x00), green = GS_SETREG_RGBAQ(0x40, 0xFF, 0x80, 0x80, 0x00), warn_red = GS_SETREG_RGBAQ(0xD0, 0x30, 0x20, 0x80, 0x00);
    int show_warning = 1, selected = 0, mania_unlocked = 0, show_achievements = 0, frame = 0, browser_open = 0, browser_idx = 0, browser_count = 0;
    char browser_path[256] = "ROOT"; FileItem browser_items[MAX_ENTRIES]; u32 old_pad = 0; struct padButtonStatus buttons;

    while (1) {
        if (!show_warning && frame == 2) start_bgm(games[selected].bgm_path);
        update_bgm_stream();
        int state = padGetState(0, 0);
        if ((state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1) && padRead(0, 0, &buttons) != 0) {
            u32 paddata = 0xffff ^ buttons.btns, new_pad = paddata & ~old_pad; old_pad = paddata;
            if (show_warning) { if (new_pad & (PAD_CROSS | PAD_START)) { show_warning = 0; frame = 1; } }
            else if (browser_open) {
                if (new_pad & PAD_UP && browser_idx > 0) browser_idx--;
                if (new_pad & PAD_DOWN && browser_idx < browser_count - 1) browser_idx++;
                if (new_pad & PAD_CIRCLE) browser_open = 0;
                if (new_pad & PAD_CROSS && browser_count > 0) {
                    if (strcmp(browser_path, "ROOT") == 0) { strcpy(browser_path, browser_items[browser_idx].name); browser_idx = 0; browser_count = list_directory(browser_path, browser_items); }
                    else if (strcmp(browser_items[browser_idx].name, "..") == 0) { strcpy(browser_path, "ROOT"); browser_idx = 0; browser_count = list_directory(browser_path, browser_items); }
                    else if (browser_items[browser_idx].is_dir) { strcat(browser_path, browser_items[browser_idx].name); strcat(browser_path, "/"); browser_idx = 0; browser_count = list_directory(browser_path, browser_items); }
                    else { snprintf(custom_data_paths[selected], 256, "%s%s", browser_path, browser_items[browser_idx].name); save_config(); browser_open = 0; }
                }
            } else {
                int total_visible = mania_unlocked ? 5 : 4;
                if (new_pad & PAD_SELECT && !mania_unlocked) { mania_unlocked = 1; selected = 4; start_bgm(games[selected].bgm_path); }
                if (new_pad & PAD_LEFT) { selected = (selected - 1 + total_visible) % total_visible; show_achievements = 0; start_bgm(games[selected].bgm_path); }
                if (new_pad & PAD_RIGHT) { selected = (selected + 1) % total_visible; show_achievements = 0; start_bgm(games[selected].bgm_path); }
                if (new_pad & PAD_TRIANGLE) {
                    if (selected == 3) show_achievements = !show_achievements;
                    else { strcpy(browser_path, "ROOT"); browser_idx = 0; browser_count = list_directory(browser_path, browser_items); browser_open = 1; }
                }
                if ((new_pad & PAD_CIRCLE) && selected == 3) { strcpy(browser_path, "ROOT"); browser_idx = 0; browser_count = list_directory(browser_path, browser_items); browser_open = 1; }
                if (new_pad & PAD_CROSS) launch_game(selected);
            }
        }
        gsKit_clear(gsGlobal, bg_dark);
        if (show_warning) {
            gsKit_prim_sprite(gsGlobal, 0, 0, 640, 56, 1, warn_red);
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 24, 14, 2, 0.85f, white, "ADVERTENCIA - ARCHIVOS REQUERIDOS");
            gsKit_prim_sprite(gsGlobal, 32, 72, 608, 376, 1, card_bg);
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 48, 86, 3, 0.58f, gold, "Necesitas un USB o MX4SIO con lo siguiente:");
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 48, 122, 3, 0.52f, white, "- Sonic 1 Forever: Data.rsdk (+ mods/ opcional)");
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 48, 148, 3, 0.52f, white, "- Sonic 2 Absolute: Data.rsdk (+ mods/ opcional)");
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 48, 174, 3, 0.52f, white, "- Sonic CD Miracle: Data.rsdk (+ mods/ opcional)");
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 48, 200, 3, 0.52f, white, "- Sonic 3 A.I.R.: ROM Sonic 3 Complete (.bin)");
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 48, 226, 3, 0.52f, gold,  "- Secreto [SELECT]: Data.rsdk de Sonic Mania Plus");
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 48, 270, 3, 0.48f, gray,  "Usa [TRIANGULO] o [CIRCULO] en el menu para");
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 48, 290, 3, 0.48f, gray,  "buscar tus archivos y guardarlos en Memory Card.");
            gsKit_prim_sprite(gsGlobal, 0, 392, 640, 448, 1, card_bg);
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 24, 408, 2, 0.62f, green, "Presiona [X] o [START] para continuar...");
        } else if (browser_open) {
            gsKit_prim_sprite(gsGlobal, 0, 0, 640, 56, 1, games[selected].accent_color);
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 24, 14, 2, 0.85f, white, "SONIC ORIGINS COLLECTION - PS2");
            gsKit_prim_sprite(gsGlobal, 40, 72, 600, 376, 1, card_bg);
            char header[128]; snprintf(header, sizeof(header), "ELEGIR %s: %s", selected == 3 ? "ROM .BIN" : "DATA.RSDK", browser_path);
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 56, 84, 3, 0.55f, gold, header);
            int start = (browser_idx > 10) ? browser_idx - 10 : 0;
            for (int i = start; i < browser_count && i < start + 12; i++) {
                char line[160]; snprintf(line, sizeof(line), "%s %s%s", (i == browser_idx) ? ">" : " ", browser_items[i].name, browser_items[i].is_dir ? "/" : "");
                gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 114 + ((i - start) * 20), 3, 0.54f, (i == browser_idx) ? green : white, line);
            }
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 24, 408, 2, 0.55f, white, "[X] Seleccionar    [O] Volver");
        } else {
            gsKit_prim_sprite(gsGlobal, 0, 0, 640, 56, 1, games[selected].accent_color);
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 24, 14, 2, 0.85f, white, "SONIC ORIGINS COLLECTION - PS2");
            gsKit_prim_sprite(gsGlobal, 40, 80, 600, 310, 1, card_bg);
            gsKit_prim_sprite(gsGlobal, 40, 80, 600, 88, 2, games[selected].accent_color);
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 110, 3, 0.90f, games[selected].is_secret ? gold : white, games[selected].title);
            gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 150, 3, 0.65f, gray, games[selected].subtitle);
            if (selected == 3 && show_achievements) {
                gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 185, 3, 0.60f, gold, "LOGROS SONIC 3 A.I.R.:");
                for (int i = 0; i < 5; i++) gsKit_fontm_print_scaled(gsGlobal, gsFontM, 74, 210 + (i * 18), 3, 0.52f, white, s3_achievements[i]);
            } else {
                char counter[64]; snprintf(counter, sizeof(counter), "<  JUEGO %d DE %d  >", selected + 1, mania_unlocked ? 5 : 4);
                gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 205, 3, 0.70f, white, counter);
                if (custom_data_paths[selected][0] != '\0') {
                    char assigned[280]; snprintf(assigned, sizeof(assigned), "Archivo: %s", custom_data_paths[selected]);
                    gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 240, 3, 0.46f, green, assigned);
                } else { gsKit_fontm_print_scaled(gsGlobal, gsFontM, 64, 240, 3, 0.46f, gray, "Archivo: Sin asignar"); }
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

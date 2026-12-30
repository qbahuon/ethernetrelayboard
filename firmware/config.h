#include <stdarg.h>
#include <stdbool.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
#include "format.h"
#define EACH for (unsigned i = 0; i < 16; i++)
typedef struct {
    char name[16];
    u16 pulse, start, stop;
    u8 type, hide, boot, group, on, off;
} Channel;
typedef struct {
    u32 magic, generation, check;
    Channel ch[16];
    char title[25], user[17], pass[25], password[25], prefix[17];
    u8 ip[4], mask[4], gw[4], mac[6], broker[4], ntp[4];
    u16 http, port;
    int16_t zone;
    u8 dhcp, mqtt, discovery;
} Config;
static Config cfg;
static u32 slot, uid;
#define MAGIC 0x4e433131
_Static_assert(sizeof(Config) <= 1024 && sizeof(Config) % 4 == 0, "slot");
static u32 crc(void) {
    u32 c = ~0u;
    for (unsigned i = 12; i < sizeof cfg; i++) {
        c ^= ((u8 *)&cfg)[i];
        for (int j = 0; j < 8; j++)
            c = (c >> 1) ^ ((0 - (c & 1)) & 0xedb88320u);
    }
    return ~c ^ cfg.generation;
}
static void defaults(void) {
    cfg = (Config){.magic = MAGIC,
                   .ip = {192, 168, 1, 150},
                   .gw = {192, 168, 1, 1},
                   .mask = {255, 255, 255},
                   .mac = {0x54, 0x55, 0x58, 0x10, 0, 0x24},
                   .http = 80,
                   .port = 1883,
                   .discovery = 1,
                   .title = "NC1601"};
    sprintf(cfg.prefix, "nc%08lx", (unsigned long)uid);
    EACH {
        Channel *c = &cfg.ch[i];
        sprintf(c->name, "Relais %u", i + 1);
        c->pulse = 500;
        c->start = c->stop = 1440;
        c->type = (i == 6 || i == 7) ? 0 : 1;
        c->on = 1;
    }
}
static void load(void) {
    slot = 0;
    u32 gen = 0;
    for (u32 a = 0xf000; a <= 0xf400; a += 1024) {
        memcpy(&cfg, (const void *)a, sizeof cfg);
        if (cfg.magic == MAGIC && crc() == cfg.check && (!slot || cfg.generation > gen)) {
            slot = a;
            gen = cfg.generation;
        }
    }
    if (slot)
        memcpy(&cfg, (const void *)slot, sizeof cfg);
    else
        defaults();
}
static bool save(void) {
    u32 a = slot == 0xf000 ? 0xf400 : 0xf000;
    cfg.generation++;
    cfg.check = crc();
    SYS_UnlockReg();
    FMC_Open();
    FMC_ENABLE_AP_UPDATE();
    int fail = FMC_Erase(a) || FMC_Erase(a + 512);
    for (unsigned off = sizeof cfg; off && !fail;) {
        off -= 4;
        u32 v;
        memcpy(&v, (u8 *)&cfg + off, 4);
        fail = FMC_Write(a + off, v) || FMC_Read(a + off) != v;
    }
    FMC_DISABLE_AP_UPDATE();
    FMC_Close();
    SYS_LockReg();
    if (fail)
        load();
    else
        slot = a;
    return !fail;
}

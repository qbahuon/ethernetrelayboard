#include "../build/page.h"
#define EQ(a, b) (!strcmp(a, b))
#define DUE(t) ((int32_t)(ms - (t)) >= 0)
static volatile u32 ms, expires[16], seconds;
static volatile u16 dirty;
static u32 resetAt, epoch, syncAt;
static u8 ip[4], mask[4], gateway[4], mac[6];
static u16 http;
static bool online, clockOK, leased;
static unsigned bits(void) {
    unsigned b = 0;
    EACH if (cfg.ch[i].type) b |= 1u << i;
    return b & RELAY_MASK;
}
static void drive(unsigned i, bool on, u32 duration) {
    if (i >= 16 || !(bits() & (1u << i)))
        return;
    __disable_irq();
    u16 b = 1u << i;
    if (on)
        relay_state |= b;
    else
        relay_state &= ~b;
    expires[i] = (on && duration) ? (ms + duration) : 0;
    if (on && duration && !expires[i])
        expires[i] = 1;
    dirty |= b;
    Update_Relays();
    __enable_irq();
}
static void allOff(void) {
    __disable_irq();
    relay_state = 0;
    EACH expires[i] = 0;
    dirty = RELAY_MASK;
    Update_Relays();
    __enable_irq();
}
// Échantillonnage du temps hors scrutation, sur le tick existant.
static volatile u8 activity;
extern u8 __StackLimit[], __StackTop[], __HeapLimit[], __data_start__[];
static void mark_stack(void) {
    uintptr_t stop = __get_MSP() - 32u;
    for (volatile u32 *p = (volatile u32 *)__StackLimit; (uintptr_t)p < stop; ++p)
        *p = 0xa5a5a5a5;
}
static unsigned stack_peak(void) {
    uintptr_t p = (uintptr_t)__StackLimit;
    while (p < (uintptr_t)__StackTop && *(volatile u32 *)p == 0xa5a5a5a5)
        p += 4;
    return (uintptr_t)__StackTop - p;
}
void TMR0_IRQHandler(void) {
    static u16 work;
    if (!polling) ++work;
    static unsigned ticks;
    TIMER_ClearIntFlag(TIMER0);
    ms++;
    if (++ticks == 1000) {
        ticks = 0;
        activity = (work + 5) / 10;
        work = 0;
        seconds++;
    }
    EACH if (expires[i] && DUE(expires[i])) {
        expires[i] = 0;
        relay_state &= ~(1u << i);
        dirty |= 1u << i;
        Update_Relays();
    }
}
static __attribute__((noinline)) void schedule(void) {
    static u32 prev = ~0u;
    if (!clockOK)
        return;
    u32 minute = (epoch + seconds - syncAt) / 60 + cfg.zone;
    if (minute == prev)
        return;
    prev = minute;
    EACH {
        Channel *c = &cfg.ch[i];
        if (c->start == c->stop)
            continue;
        if (minute % 1440 == c->start)
            drive(i, 1, c->type == 3 ? c->pulse : 0);
        if (minute % 1440 == c->stop)
            drive(i, 0, 0);
    }
}
static u16 rd(const u8 *p) { return p[0] * 256 + p[1]; }
static u32 r32(const u8 *p) { return ((u32)rd(p) << 16) | rd(p + 2); }
static void wr(u8 *p, unsigned n) {
    p[0] = n >> 8;
    p[1] = n;
}
static void w32(u8 *p, u32 n) {
    wr(p, n >> 16);
    wr(p + 2, n);
}
#define RX rx_buf
#define TX tx_buf
#define BODY (TX + 54)
#define UDP (TX + 42)
static void packet(const u8 *m, const u8 *d, unsigned proto, unsigned n) {
    static u16 id;
    memcpy(TX, m, 6);
    memcpy(TX + 6, mac, 6);
    wr(TX + 12, 0x800);
    TX[14] = 0x45;
    TX[15] = 0;
    wr(TX + 16, n + 20);
    wr(TX + 18, ++id);
    wr(TX + 20, 0);
    TX[22] = 64;
    TX[23] = proto;
    wr(TX + 24, 0);
    memcpy(TX + 26, ip, 4);
    memcpy(TX + 30, d, 4);
    wr(TX + 24, checksum(TX + 14, 20, 0));
    if (proto == 6) {
        wr(TX + 50, 0);
        wr(TX + 50, checksum(TX + 26, n + 8, 2));
    }
    enc_packetSend(n + 34, TX);
}
typedef struct {
    u8 m[6], d[4];
    u16 src, dst;
    u32 seq, ack;
} Peer;
static void tcp(Peer *p, unsigned flags, unsigned n) {
    wr(TX + 34, p->src);
    wr(TX + 36, p->dst);
    w32(TX + 38, p->seq);
    w32(TX + 42, p->ack);
    TX[46] = flags & 2 ? 0x60 : 0x50;
    TX[47] = flags;
    wr(TX + 48, 512);
    wr(TX + 52, 0);
    if (flags & 2) {
        w32(BODY, 0x02040200);
        n += 4;
    }
    packet(p->m, p->d, 6, n + 20);
    p->seq += n + !!(flags & 1) - ((flags & 2) ? 3 : 0);
}
static const u8 broadcast[6] = {255, 255, 255, 255, 255, 255};
static void arp(const u8 *target, bool reply) {
    memset(TX, 0, 42);
    memcpy(TX, reply ? RX + 6 : broadcast, 6);
    memcpy(TX + 6, mac, 6);
    wr(TX + 12, 0x806);
    w32(TX + 14, 0x10800);
    wr(TX + 18, 0x604);
    wr(TX + 20, reply ? 2 : 1);
    memcpy(TX + 22, mac, 6);
    memcpy(TX + 28, ip, 4);
    if (reply)
        memcpy(TX + 32, RX + 22, 6);
    memcpy(TX + 38, target, 4);
    enc_packetSend(42, TX);
}
static const u8 *hop(const u8 *d) { return ((r32(d) ^ r32(ip)) & r32(mask)) ? gateway : d; }
static void udp(const u8 *m, const u8 *d, int src, int dst, unsigned n) {
    wr(TX + 34, src);
    wr(TX + 36, dst);
    wr(TX + 38, n + 8);
    wr(TX + 40, 0);
    packet(m, d, 17, n + 8);
}
#include "mqtt.h"
#include "services.h"
#include "http.h"
static __attribute__((noinline)) void receive(unsigned n) {
    if (n < 42)
        return;
    if (rd(RX + 12) == 0x806) {
        if (!r32(ip) || r32(RX + 38) != r32(ip))
            return;
        if (rd(RX + 20) == 1)
            arp(RX + 28, true);
        if (rd(RX + 20) == 2) {
            if (r32(RX + 28) == r32(hop(cfg.broker)))
                memcpy(mq.m, RX + 22, 6);
            if (r32(RX + 28) == r32(hop(cfg.ntp)))
                memcpy(ntpm, RX + 22, 6);
        }
        return;
    }
    unsigned len = rd(RX + 16);
    if (rd(RX + 12) != 0x800 || RX[14] != 0x45 || (rd(RX + 20) & 0x3fff) || len < 28 ||
        len + 14 > n || checksum(RX + 14, 20, 0))
        return;
    if (RX[23] == 17 && rd(RX + 38) >= 8 && rd(RX + 38) <= len - 20) {
        unsigned nUDP = rd(RX + 38);
        if (rd(RX + 40)) {
            u32 sum = 17 + nUDP;
            for (unsigned i = 26; i < 34 + nUDP; i += 2)
                sum += (RX[i] << 8) + (i + 1 < 34 + nUDP ? RX[i + 1] : 0);
            while (sum >> 16)
                sum = (sum & 65535) + (sum >> 16);
            if (sum != 65535)
                return;
        }
        services_rx(nUDP - 8);
        return;
    }
    if (!r32(ip) || r32(RX + 30) != r32(ip))
        return;
    if (RX[23] == 1 && rd(RX + 34) == 0x800 && !checksum(RX + 34, len - 20, 0)) {
        memcpy(TX + 34, RX + 34, len - 20);
        wr(TX + 34, 0);
        wr(TX + 36, 0);
        wr(TX + 36, checksum(TX + 34, len - 20, 0));
        packet(RX + 6, RX + 26, 1, len - 20);
        return;
    }
    if (RX[23] != 6 || len < 40 || checksum(RX + 26, len - 12, 2))
        return;
    unsigned h = 20 + (RX[46] >> 4) * 4;
    if (h < 40 || h > len)
        return;
    if (rd(RX + 36) == http)
        http_rx(RX + 14 + h, len - h);
    else if (mq.src && rd(RX + 36) == mq.src && rd(RX + 34) == mq.dst && r32(RX + 26) == r32(mq.d))
        mqtt_rx(RX + 14 + h, len - h);
}
int main(void) {
    mark_stack();
    SYS_Init();
    SYS_UnlockReg();
    FMC_Open();
    uid = FMC_ReadUID(0) ^ FMC_ReadUID(1) ^ FMC_ReadUID(2);
    FMC_Close();
    CLK_EnableModuleClock(TMR0_MODULE);
    CLK_SetModuleClock(TMR0_MODULE, CLK_CLKSEL1_TMR0_S_HIRC, 0);
    CLK_EnableModuleClock(WDT_MODULE);
    CLK_SetModuleClock(WDT_MODULE, CLK_CLKSEL1_WDT_S_HCLK_DIV2048, 0);
    WDT_Open(WDT_TIMEOUT_2POW16, WDT_RESET_DELAY_1026CLK, 1, 0);
    SYS_LockReg();
    load();
    http = cfg.http;
    memcpy(mac, cfg.mac, 6);
    network();
    TIMER_Open(TIMER0, TIMER_PERIODIC_MODE, 1000);
    TIMER_EnableInt(TIMER0);
    NVIC_EnableIRQ(TMR0_IRQn);
    TIMER_Start(TIMER0);
    SPI1_Init();
    enc_init();
    EACH if (cfg.ch[i].boot && cfg.ch[i].type != 3) drive(i, 1, 0);
    for (;;) {
        SYS_UnlockReg();
        WDT_RESET_COUNTER();
        SYS_LockReg();
        if (resetAt && DUE(resetAt)) {
            allOff();
            NVIC_SystemReset();
        }
        if (!enc_ready) {
            enc_init();
            continue;
        }
        polling = 1;
        receive(enc_packetReceive(sizeof RX, RX));
        services();
        mqtt_poll();
        schedule();
        http_tick();
    }
}

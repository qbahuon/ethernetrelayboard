#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "M051Series.h"

#ifdef NC_FULL
#include "firmware/config.h"
#else
/* ================= MEMOIRE FLASH & CONFIGURATION ================= */
#define CONFIG_FLASH_ADDR  0x0000F000
#define CONFIG_MAGIC       0x4E433136

typedef struct {
    uint32_t magic;
    uint8_t  ip[4];
    uint8_t  mac[6];
    char     title[24];
    char     names[16][16];
} Config_t;

_Static_assert(sizeof(Config_t) <= FMC_FLASH_PAGE_SIZE, "Configuration trop grande");
_Static_assert(CONFIG_FLASH_ADDR % FMC_FLASH_PAGE_SIZE == 0, "Page non alignee");
_Static_assert(sizeof(Config_t) % 4 == 0, "Alignement FMC");
static Config_t cfg;
#endif
static volatile uint16_t relay_state = 0x0000;

/* ================= BROCHAGE MATERIEL ================= */
// Brochage confirmé par lecture EREVID et changement de banque. P1.4 et P1.0 commandent les relais 2 et 6.
#define ENC_CS_LOW()  (P04 = 0)
#define ENC_CS_HIGH() (P04 = 1)
#ifdef NC_FULL
#define RELAY_MASK 0xFFFFu
static volatile uint8_t polling;
#else
#define RELAY_MASK 0xFF3Fu
#endif

/* ================= REGISTRES ENC28J60 ================= */
#define ADDR_MASK        0x1F
#define BANK_MASK        0x60
#define ECON1            0x1F
#define ECON2            0x1E
#define EIE              0x1B
#define ERDPTL           0x00
#define ERDPTH           0x01
#define EWRPTL           0x02
#define EWRPTH           0x03
#define ETXSTL           0x04
#define ETXSTH           0x05
#define ETXNDL           0x06
#define ETXNDH           0x07
#define ERXSTL           0x08
#define ERXSTH           0x09
#define ERXNDL           0x0A
#define ERXNDH           0x0B
#define ERXRDPTL         0x0C
#define ERXRDPTH         0x0D
#define ERXFCON          (0x18|0x20)
#define EPKTCNT          (0x19|0x20)
#define MACON1           (0x00|0x40|0x80)
#define MACON3           (0x02|0x40|0x80)
#define MABBIPG          (0x04|0x40|0x80)
#define MAIPGL           (0x06|0x40|0x80)
#define MAIPGH           (0x07|0x40|0x80)
#define MAMXFLL          (0x0A|0x40|0x80)
#define MAMXFLH          (0x0B|0x40|0x80)
// ENC28J60 : ordre physique des paires inversé dans la banque 3.
static const uint8_t mac_regs[6] = {0xE4, 0xE5, 0xE2, 0xE3, 0xE0, 0xE1};

#define ENC28J60_READ_CTRL_REG   0x00
#define ENC28J60_READ_BUF_MEM    0x3A
#define ENC28J60_WRITE_CTRL_REG  0x40
#define ENC28J60_WRITE_BUF_MEM   0x7A
#define ENC28J60_BIT_FIELD_SET   0x80
#define ENC28J60_BIT_FIELD_CLR   0xA0
#define ENC28J60_SOFT_RESET      0xFF

#define RXSTART_INIT     0x0000
#define RXSTOP_INIT      0x19FF
#define TXSTART_INIT     0x1A00
#define TXSTOP_INIT      0x1FFF

static uint8_t Enc28j60Bank;
static uint16_t NextPacketPtr;
#ifdef NC_FULL
static uint8_t rx_buf[620],tx_buf[620];
#else
static uint8_t rx_buf[768];
static uint8_t tx_buf[1100];

/* ================= GESTION FLASH INTERNE (FMC) ================= */
void Config_LoadDefault(void) {
    cfg.magic = CONFIG_MAGIC;
    cfg.ip[0] = 192; cfg.ip[1] = 168;
    cfg.ip[2] = 1;   cfg.ip[3] = 150;
    uint8_t def_mac[6] = {0x54, 0x55, 0x58, 0x10, 0x00, 0x24};
    memcpy(cfg.mac, def_mac, 6);
    strcpy(cfg.title, "Controleur 16 Relais");
    for (int i = 0; i < 16; i++) {
        sprintf(cfg.names[i], "Relais %d", i + 1);
    }
}

void Config_Save(void) {
    SYS_UnlockReg();
    FMC_Open();
    FMC_ENABLE_AP_UPDATE();
    // Ecrire la signature en dernier pour ignorer une sauvegarde interrompue.
    if (FMC_Erase(CONFIG_FLASH_ADDR) == 0) {
        for (size_t end = sizeof(cfg); end; end -= 4) {
            uint32_t word;
            memcpy(&word, (uint8_t *)&cfg + end - 4, 4);
            uint32_t addr = CONFIG_FLASH_ADDR + end - 4;
            if (FMC_Write(addr, word) || FMC_Read(addr) != word) break;
        }
    }
    FMC_DISABLE_AP_UPDATE();
    FMC_Close();
    SYS_LockReg();
}

void Config_Init(void) {
    SYS_UnlockReg();
    FMC_Open();
    uint32_t magic = FMC_Read(CONFIG_FLASH_ADDR);
    if (magic == CONFIG_MAGIC) {
        for (size_t off = 0; off < sizeof(cfg); off += 4) {
            uint32_t word = FMC_Read(CONFIG_FLASH_ADDR + off);
            memcpy((uint8_t *)&cfg + off, &word, 4);
        }
        cfg.title[23] = 0;
        for (int i = 0; i < 16; ++i) cfg.names[i][15] = 0;
        FMC_Close();
        SYS_LockReg();
    } else {
        FMC_Close();
        SYS_LockReg();
        Config_LoadDefault();
    }
}

#endif
/* ================= INITIALISATION SYSTEME & SPI ================= */
void SYS_Init(void) {
    SYS_UnlockReg();
    CLK_EnableXtalRC(CLK_PWRCON_OSC22M_EN_Msk);
    CLK_WaitClockReady(CLK_CLKSTATUS_OSC22M_STB_Msk);
    CLK_SetHCLK(CLK_CLKSEL0_HCLK_S_HIRC, CLK_CLKDIV_HCLK(1));

    CLK_EnableModuleClock(SPI1_MODULE);
    CLK_SetModuleClock(
        SPI1_MODULE, CLK_CLKSEL1_SPI1_S_HCLK, MODULE_NoMsk
    );

    SYS->P0_MFP &= ~(SYS_MFP_P04_Msk | SYS_MFP_P05_Msk |
                     SYS_MFP_P06_Msk | SYS_MFP_P07_Msk);
    ENC_CS_HIGH();
    GPIO_SetMode(P0, BIT4, GPIO_PMD_OUTPUT);
    SYS->P0_MFP |= SYS_MFP_P05_MOSI_1 | SYS_MFP_P06_MISO_1 | SYS_MFP_P07_SPICLK1;
    SYS_LockReg();
}

void SPI1_Init(void) {
    SPI_Open(SPI1, SPI_MASTER, SPI_MODE_0, 8, 1000000);
    SPI_DisableAutoSS(SPI1);
}

uint8_t SPI_Xfer(uint8_t data) {
    SPI_WRITE_TX0(SPI1, data);
    SPI_TRIGGER(SPI1);
    while (SPI_IS_BUSY(SPI1));
    return SPI_READ_RX0(SPI1);
}

void Update_Relays(void) {
    // Écritures individuelles actives à zéro, mode quasi-bidirectionnel.
#ifdef NC_FULL
    P00 = !(relay_state & BIT6);
    P01 = !(relay_state & BIT7);
#endif
    P42 = !(relay_state & BIT0);
    P14 = !(relay_state & BIT1);
    P13 = !(relay_state & BIT2);
    P12 = !(relay_state & BIT3);
    P11 = !(relay_state & BIT4);
    P10 = !(relay_state & BIT5);
    P02 = !(relay_state & BIT8);
    P03 = !(relay_state & BIT9);
    P21 = !(relay_state & BIT10);
    P22 = !(relay_state & BIT11);
    P23 = !(relay_state & BIT12);
    P24 = !(relay_state & BIT13);
    P40 = !(relay_state & BIT14);
    P41 = !(relay_state & BIT15);
}

/* ================= PILOTE ENC28J60 ================= */
uint8_t enc_readOp(uint8_t op, uint8_t address) {
    uint8_t dat;
    ENC_CS_LOW();
    SPI_Xfer(op | (address & ADDR_MASK));
    dat = SPI_Xfer(0x00);
    if (address & 0x80) dat = SPI_Xfer(0x00);
    ENC_CS_HIGH();
    return dat;
}

void enc_writeOp(uint8_t op, uint8_t address, uint8_t data) {
    ENC_CS_LOW();
    SPI_Xfer(op | (address & ADDR_MASK));
    SPI_Xfer(data);
    ENC_CS_HIGH();
}

void enc_setBank(uint8_t address) {
    if ((address & BANK_MASK) != Enc28j60Bank) {
        enc_writeOp(ENC28J60_BIT_FIELD_CLR, ECON1, 0x03);
        enc_writeOp(
            ENC28J60_BIT_FIELD_SET, ECON1,
            (address & BANK_MASK) >> 5
        );
        Enc28j60Bank = (address & BANK_MASK);
    }
}

uint8_t enc_read(uint8_t address) {
    enc_setBank(address);
    return enc_readOp(ENC28J60_READ_CTRL_REG, address);
}

void enc_write(uint8_t address, uint8_t data) {
    enc_setBank(address);
    enc_writeOp(ENC28J60_WRITE_CTRL_REG, address, data);
}

void enc_readBuffer(uint16_t len, uint8_t* data) {
    ENC_CS_LOW();
    SPI_Xfer(ENC28J60_READ_BUF_MEM);
    while (len--) *data++ = SPI_Xfer(0x00);
    ENC_CS_HIGH();
}

void enc_writeBuffer(uint16_t len, uint8_t* data) {
    ENC_CS_LOW();
    SPI_Xfer(ENC28J60_WRITE_BUF_MEM);
    while (len--) SPI_Xfer(*data++);
    ENC_CS_HIGH();
}

// Consultables via SWD pour distinguer une erreur SPI d'un probleme IP.
volatile uint8_t enc_revision;
volatile uint8_t enc_ready;
#ifdef PING_ONLY
volatile uint32_t counters[7]; // RX, ARP, ICMP TX, IPv4 local, écho reçu, TX OK, TX erreur
#define COUNT(i) (++counters[i])
#else
#define COUNT(i) ((void)0)
#endif

static int phy_write(uint8_t reg, uint16_t value) {
    enc_write(0x54, reg);          // MIREGADR
    enc_write(0x56, value);        // MIWRL
    enc_write(0x57, value >> 8);   // MIWRH
    CLK_SysTickDelay(15);
    for (unsigned i = 0; i < 100; ++i)
        if (!(enc_read(0xEA) & 1)) return 1; // MISTAT.BUSY
    return 0;
}

void enc_init(void) {
    enc_ready = 0;
    ENC_CS_HIGH();
    CLK_SysTickDelay(2000);
    ENC_CS_LOW();
    SPI_Xfer(ENC28J60_SOFT_RESET);
    ENC_CS_HIGH();
    Enc28j60Bank = 0;
    CLK_SysTickDelay(50000);

    enc_revision = enc_read(0x72); // EREVID
    if (!enc_revision || enc_revision == 0xFF) return;
    if (!phy_write(0x14, 0x0472)) return; // PHLCON: lien et activite
    if (!phy_write(0x10, 0x0100)) return; // PHCON2.HDLDIS
    NextPacketPtr = RXSTART_INIT;
    enc_write(ERXSTL, RXSTART_INIT & 0xFF);
    enc_write(ERXSTH, RXSTART_INIT >> 8);
    enc_write(ERXRDPTL, RXSTOP_INIT & 0xFF);
    enc_write(ERXRDPTH, RXSTOP_INIT >> 8);
    enc_write(ERXNDL, RXSTOP_INIT & 0xFF);
    enc_write(ERXNDH, RXSTOP_INIT >> 8);
    enc_write(ETXSTL, TXSTART_INIT & 0xFF);
    enc_write(ETXSTH, TXSTART_INIT >> 8);
    enc_write(ETXNDL, TXSTOP_INIT & 0xFF);
    enc_write(ETXNDH, TXSTOP_INIT >> 8);

    enc_write(ERXFCON, 0xA1);
    enc_write(MACON1, 0x0D);
    enc_write(MACON3, 0x32); // BFS/BFC interdits sur les registres MAC
    enc_write(MAIPGL, 0x12);
    enc_write(MAIPGH, 0x0C);
    enc_write(MABBIPG, 0x12);
    enc_write(MAMXFLL, 1518 & 0xFF);
    enc_write(MAMXFLH, 1518 >> 8);

    for (unsigned i = 0; i < 6; ++i) enc_write(mac_regs[i], cfg.mac[i]);
    for (unsigned i = 0; i < 6; ++i)
        if (enc_read(mac_regs[i]) != cfg.mac[i]) return;

    if (enc_read(MACON3) != 0x32 || enc_read(ERXFCON) != 0xA1) return;
    enc_writeOp(ENC28J60_BIT_FIELD_SET, ECON1, 0x04);
    enc_ready = !!(enc_read(ECON1) & 0x04);
}

void enc_packetSend(uint16_t len, uint8_t* packet) {
#ifdef NC_FULL
    polling = 0;
#endif
    for (unsigned i = 0; enc_read(ECON1) & 0x08; ++i) {
        if (i >= 256 || (enc_read(0x1C) & 0x02)) {
            enc_writeOp(ENC28J60_BIT_FIELD_SET, ECON1, 0x80);
            enc_writeOp(ENC28J60_BIT_FIELD_CLR, ECON1, 0x80);
            enc_writeOp(ENC28J60_BIT_FIELD_CLR, 0x1C, 0x0A);
            break;
        }
    }
    enc_write(EWRPTL, TXSTART_INIT & 0xFF);
    enc_write(EWRPTH, TXSTART_INIT >> 8);
    enc_write(ETXNDL, (TXSTART_INIT + len) & 0xFF);
    enc_write(ETXNDH, (TXSTART_INIT + len) >> 8);
    enc_writeOp(ENC28J60_WRITE_BUF_MEM, 0, 0x00);
    enc_writeBuffer(len, packet);
    // Purger les indicateurs précédents avant de lancer cet envoi.
    enc_writeOp(ENC28J60_BIT_FIELD_CLR, 0x1C, 0x0A);
    enc_writeOp(ENC28J60_BIT_FIELD_SET, ECON1, 0x08);
    for (unsigned i = 0; i < 512; ++i) {
        uint8_t flags = enc_read(0x1C);
        if (flags & 0x02) break; // TXERIF
        if ((flags & 0x08) && !(enc_read(ECON1) & 0x08)) {
            COUNT(5);
            return;
        }
    }
    COUNT(6);
    enc_writeOp(ENC28J60_BIT_FIELD_CLR, ECON1, 0x08);
    enc_writeOp(ENC28J60_BIT_FIELD_SET, ECON1, 0x80);
    enc_writeOp(ENC28J60_BIT_FIELD_CLR, ECON1, 0x80);
}

uint16_t enc_packetReceive(uint16_t maxlen, uint8_t* packet) {
    uint16_t rxstat, len;
    if (enc_read(EPKTCNT) == 0) return 0;
#ifdef NC_FULL
    polling = 0;
#endif

    enc_write(ERDPTL, NextPacketPtr & 0xFF);
    enc_write(ERDPTH, NextPacketPtr >> 8);
    NextPacketPtr  = enc_readOp(ENC28J60_READ_BUF_MEM, 0);
    NextPacketPtr |= enc_readOp(ENC28J60_READ_BUF_MEM, 0) << 8;
    len  = enc_readOp(ENC28J60_READ_BUF_MEM, 0);
    len |= enc_readOp(ENC28J60_READ_BUF_MEM, 0) << 8;
    len = len >= 4 ? len - 4 : 0;
    rxstat  = enc_readOp(ENC28J60_READ_BUF_MEM, 0);
    rxstat |= enc_readOp(ENC28J60_READ_BUF_MEM, 0) << 8;
    if (len > maxlen - 1) len = maxlen - 1;
    if ((rxstat & 0x80) == 0) len = 0;
    else enc_readBuffer(len, packet);

    // Errata ENC28J60: ERXRDPT doit rester impair.
    uint16_t last = NextPacketPtr ? NextPacketPtr - 1 : RXSTOP_INIT;
    enc_write(ERXRDPTL, last & 0xFF);
    enc_write(ERXRDPTH, last >> 8);
    enc_writeOp(ENC28J60_BIT_FIELD_SET, ECON2, 0x40);
    return len;
}

/* ================= RESEAU & TCP MULTI-PAQUETS ================= */
uint16_t checksum(uint8_t *b, uint16_t len, uint8_t type) {
    uint32_t sum = 0;
    if (type == 2) { sum += 6 + len - 8; }
    while (len > 1) {
        sum += 0xFFFF & (((uint32_t)*b << 8) | *(b + 1));
        b += 2;
        len -= 2;
    }
    if (len) sum += ((uint32_t)(0xFF & *b)) << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return ((uint16_t)sum ^ 0xFFFF);
}

#ifdef NC_FULL
#include "firmware/app.h"
#else
void build_tcp_packet(
    uint8_t *rx, uint32_t seq, uint32_t ack,
    uint8_t flags, const char *payload, uint16_t dlen
) {
    memcpy(tx_buf, rx + 6, 6);
    memcpy(tx_buf + 6, cfg.mac, 6);
    tx_buf[12] = 0x08; tx_buf[13] = 0x00;

    uint16_t tot = 40 + dlen;
    tx_buf[14] = 0x45; tx_buf[15] = 0x00;
    tx_buf[16] = tot >> 8; tx_buf[17] = tot & 0xFF;
    tx_buf[18] = 0x00; tx_buf[19] = 0x01;
    tx_buf[20] = 0x00; tx_buf[21] = 0x00;
    tx_buf[22] = 64;   tx_buf[23] = 6;
    tx_buf[24] = 0;    tx_buf[25] = 0;
    memcpy(tx_buf + 26, cfg.ip, 4);
    memcpy(tx_buf + 30, rx + 26, 4);
    uint16_t ip_ck = checksum(tx_buf + 14, 20, 0);
    tx_buf[24] = ip_ck >> 8; tx_buf[25] = ip_ck & 0xFF;

    tx_buf[34] = rx[36]; tx_buf[35] = rx[37];
    tx_buf[36] = rx[34]; tx_buf[37] = rx[35];
    tx_buf[38] = seq >> 24; tx_buf[39] = seq >> 16;
    tx_buf[40] = seq >> 8;  tx_buf[41] = seq;
    tx_buf[42] = ack >> 24; tx_buf[43] = ack >> 16;
    tx_buf[44] = ack >> 8;  tx_buf[45] = ack;
    tx_buf[46] = 0x50; tx_buf[47] = flags;
    uint16_t window = sizeof(rx_buf) - 14 - 20 - 60 - 1;
    tx_buf[48] = window >> 8; tx_buf[49] = window;
    tx_buf[50] = 0;    tx_buf[51] = 0;
    tx_buf[52] = 0;    tx_buf[53] = 0;

    if (dlen > 0 && payload != NULL && payload != (char *)tx_buf + 54) {
        memcpy(tx_buf + 54, payload, dlen);
    }
    uint16_t tcp_ck = checksum(tx_buf + 26, 8 + 20 + dlen, 2);
    tx_buf[50] = tcp_ck >> 8; tx_buf[51] = tcp_ck & 0xFF;
    enc_packetSend(14 + tot, tx_buf);
}

/* ================= DECODAGE URL & PARAMETRES ================= */
void url_decode(char *dst, const char *src, int maxlen) {
    int i = 0;
    while (*src && *src != '&' && *src != ' ' && i < maxlen - 1) {
        if (*src == '+') {
            dst[i++] = ' ';
            src++;
        } else if (*src == '%' && src[1] && src[2]) {
            char hex[3] = {src[1], src[2], 0};
            dst[i++] = (char)strtol(hex, NULL, 16);
            src += 3;
        } else {
            dst[i++] = *src++;
        }
    }
    dst[i] = '\0';
}

void parse_config_form(char *query) {
    char *p;
    char tmp[32];
    if ((p = strstr(query, "t=")) != NULL) {
        url_decode(cfg.title, p + 2, sizeof(cfg.title));
    }
    if ((p = strstr(query, "ip=")) != NULL) {
        url_decode(tmp, p + 3, sizeof(tmp));
        int a, b, c, d;
        char tail;
        if (sscanf(tmp, "%3d.%3d.%3d.%3d%c", &a, &b, &c, &d, &tail) == 4 &&
            (unsigned)a <= 255 && (unsigned)b <= 255 &&
            (unsigned)c <= 255 && (unsigned)d <= 255) {
            cfg.ip[0] = a; cfg.ip[1] = b;
            cfg.ip[2] = c; cfg.ip[3] = d;
        }
    }
    for (int i = 0; i < 16; i++) {
        char key[8];
        sprintf(key, "n%d=", i);
        if ((p = strstr(query, key)) != NULL) {
            url_decode(
                cfg.names[i], p + strlen(key),
                sizeof(cfg.names[i])
            );
        }
    }
    Config_Save();
}

/* ================= SERVEUR WEB RICHE ================= */
void send_http_response(
    uint8_t *rx, uint32_t seq, uint32_t ack, int page_type
) {
    char *chunk = (char *)tx_buf + 54;
    int len = 0;

    len = sprintf(chunk,
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Connection: close\r\n\r\n"
        "<!DOCTYPE html><html><head>"
        "<meta name='viewport' "
        "content='width=device-width,initial-scale=1'>"
        "<style>"
        "body{font-family:Arial;background:#1e1e2e;"
        "color:#fff;text-align:center;margin:0;padding:15px}"
        ".grid{display:grid;grid-template-columns:"
        "repeat(auto-fit,minmax(160px,1fr));gap:10px;"
        "max-width:800px;margin:auto}"
        ".card{background:#2a2a3c;padding:12px;"
        "border-radius:8px}"
        ".btn{display:block;padding:10px;margin-top:8px;"
        "border-radius:5px;text-decoration:none;"
        "color:#fff;font-weight:bold}"
        ".on{background:#2ecc71}.off{background:#e74c3c}"
        "input{padding:6px;margin:4px;"
        "border-radius:4px;border:none}"
        "</style></head><body><h2>%s</h2>", cfg.title
    );

    build_tcp_packet(rx, seq, ack, 0x18, chunk, len);
    seq += len;
    CLK_SysTickDelay(3000);

    if (page_type == 1) {
        len = sprintf(chunk,
            "<form action='/save' method='GET'>"
            "<div class='card' style='max-width:500px;margin:auto'>"
            "Titre: <input name='t' value='%s'><br>"
            "IP: <input name='ip' value='%d.%d.%d.%d'><hr>",
            cfg.title, cfg.ip[0], cfg.ip[1], cfg.ip[2], cfg.ip[3]
        );
        for (int i = 0; i < 8; i++) {
            len += sprintf(chunk + len,
                "R%d: <input name='n%d' value='%s'><br>",
                i + 1, i, cfg.names[i]
            );
        }
        build_tcp_packet(rx, seq, ack, 0x18, chunk, len);
        seq += len;
        CLK_SysTickDelay(3000);

        len = 0;
        for (int i = 8; i < 16; i++) {
            len += sprintf(chunk + len,
                "R%d: <input name='n%d' value='%s'><br>",
                i + 1, i, cfg.names[i]
            );
        }
        len += sprintf(chunk + len,
            "<br><input type='submit' "
            "value='Sauvegarder en Flash' "
            "style='background:#3498db;color:#fff;"
            "padding:10px 20px;cursor:pointer'>"
            "</div></form><br>"
            "<a href='/' style='color:#aaa'>Retour</a>"
            "</body></html>"
        );
        build_tcp_packet(rx, seq, ack, 0x19, chunk, len);
    } else {
        len = sprintf(chunk,
            "<p><a href='/?all=1' style='color:#2ecc71'>"
            "[Tout ON]</a> | "
            "<a href='/?all=0' style='color:#e74c3c'>"
            "[Tout OFF]</a> | "
            "<a href='/config' style='color:#3498db'>"
            "[Personnaliser]</a></p><div class='grid'>"
        );
        for (int i = 0; i < 8; i++) {
            if (!(RELAY_MASK & (1u << i))) {
                len += sprintf(chunk + len, "<div class='card'>%s (bloque)</div>", cfg.names[i]);
                continue;
            }
            int st = (relay_state >> i) & 1;
            len += sprintf(chunk + len,
                "<div class='card'><b>%s</b>"
                "<a class='btn %s' href='/?r=%d'>%s</a></div>",
                cfg.names[i], st ? "on" : "off",
                i, st ? "ALLUME" : "ETEINT"
            );
        }
        build_tcp_packet(rx, seq, ack, 0x18, chunk, len);
        seq += len;
        CLK_SysTickDelay(3000);

        len = 0;
        for (int i = 8; i < 16; i++) {
            int st = (relay_state >> i) & 1;
            len += sprintf(chunk + len,
                "<div class='card'><b>%s</b>"
                "<a class='btn %s' href='/?r=%d'>%s</a></div>",
                cfg.names[i], st ? "on" : "off",
                i, st ? "ALLUME" : "ETEINT"
            );
        }
        len += sprintf(chunk + len, "</div></body></html>");
        build_tcp_packet(rx, seq, ack, 0x19, chunk, len);
    }
}

/* ================= BOUCLE PRINCIPALE ================= */
#ifdef WEB_TEST
// L'état demandé figure dans le chemin pour rendre les répétitions inoffensives.
static void web_test(uint8_t *rx, uint32_t seq, uint32_t ack, const char *req) {
    if (!strncmp(req, "POST /r/", 8) && req[8] >= '0' && req[8] <= '9' &&
        req[9] >= '0' && req[9] <= '9' && req[10] == '/' &&
        (req[11] == '0' || req[11] == '1') && !strncmp(req + 12, " HTTP/", 6)) {
        unsigned n = 10 * (req[8] - '0') + req[9] - '0';
        if (n >= 1 && n <= 16 && (RELAY_MASK & (1u << (n - 1)))) {
            unsigned bit = 1u << (n - 1);
            if (req[11] == '1') relay_state |= bit;
            else relay_state &= ~bit;
            Update_Relays();
        }
        static const char redirect[] = "HTTP/1.1 303 See Other\r\nLocation: /\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        build_tcp_packet(rx, seq, ack, 0x19, redirect, sizeof redirect - 1);
        return;
    }
    static const char head[] =
        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
        "Cache-Control: no-store\r\nConnection: close\r\n\r\n"
        "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>NC1601</title><style>body{background:#122236;color:white;font:16px Arial;"
        "max-width:640px;margin:6vh auto;padding:12px}main{display:grid;grid-template-columns:"
        "repeat(auto-fit,minmax(125px,1fr));gap:10px}button{width:100%;padding:20px 0;"
        "font:bold 16px Arial;color:white;border:0;border-radius:9px;background:#34516e}"
        ".on{background:#08775f}button:disabled{opacity:.5}</style><h2>NC1601</h2>"
        "<p>Cliquer pour changer l'etat. Voies 7 et 8 bloquees.</p><main>";
    build_tcp_packet(rx, seq, ack, 0x18, head, sizeof head - 1);
    seq += sizeof head - 1;
    char *buf = (char *)tx_buf + 54;
    for (unsigned base = 0; base < 16; base += 4) {
        unsigned len = 0;
        for (unsigned i = base; i < base + 4; ++i) {
            unsigned on = !!(relay_state & (1u << i));
            if (!(RELAY_MASK & (1u << i)))
                len += sprintf(buf + len, "<button disabled>R%u -</button>", i+1);
            else
                len += sprintf(buf + len, "<form method=post action=/r/%02u/%u><button class=%s>R%u %s</button></form>",
                               i+1, !on, on ? "on":"off", i+1, on ? "ON":"OFF");
        }
        if (base == 12) len += sprintf(buf + len, "</main>");
        build_tcp_packet(rx, seq, ack, base == 12 ? 0x19 : 0x18, buf, len);
        seq += len;
    }
}
#endif

int main(void) {
    SYS_Init();
    // Conserver les GPIO des relais au repos comme dans Repos V2.
#if defined(PING_ONLY) || defined(WEB_TEST)
    Config_LoadDefault();
#else
    Config_Init();
#endif
    SPI1_Init();
    enc_init();

    while (1) {
        if (!enc_ready) { enc_init(); continue; }
        uint16_t plen = enc_packetReceive(sizeof(rx_buf), rx_buf);
        if (plen) COUNT(0);
        if (plen < 42) continue;

        if (rx_buf[20] == 0 && rx_buf[21] == 1 &&
            rx_buf[12] == 0x08 && rx_buf[13] == 0x06 &&
            memcmp(&rx_buf[38], cfg.ip, 4) == 0) {
            memcpy(tx_buf, rx_buf + 6, 6);
            memcpy(tx_buf + 6, cfg.mac, 6);
            tx_buf[12] = 0x08; tx_buf[13] = 0x06;
            tx_buf[14] = 0x00; tx_buf[15] = 0x01;
            tx_buf[16] = 0x08; tx_buf[17] = 0x00;
            tx_buf[18] = 0x06; tx_buf[19] = 0x04;
            tx_buf[20] = 0x00; tx_buf[21] = 0x02;
            memcpy(tx_buf + 22, cfg.mac, 6);
            memcpy(tx_buf + 28, cfg.ip, 4);
            memcpy(tx_buf + 32, rx_buf + 22, 6);
            memcpy(tx_buf + 38, rx_buf + 28, 4);
            enc_packetSend(42, tx_buf);
            COUNT(1);
            continue;
        }

        if (rx_buf[12] != 0x08 || rx_buf[13] != 0x00 ||
            memcmp(&rx_buf[30], cfg.ip, 4) != 0) continue;

        COUNT(3);
        if (rx_buf[23] == 1 && rx_buf[34] == 8) COUNT(4);
        uint16_t ip_tot = (rx_buf[16] << 8) | rx_buf[17];
        if (rx_buf[14] != 0x45 || (rx_buf[20] & 0x3F) || rx_buf[21] ||
            ip_tot < 28 || ip_tot > plen - 14 || checksum(rx_buf + 14, 20, 0)) continue;
        if (rx_buf[23] == 1 && rx_buf[34] == 8 && !rx_buf[35]) {
            if (checksum(rx_buf + 34, ip_tot - 20, 0)) continue;
            memcpy(tx_buf, rx_buf, plen);
            memcpy(tx_buf, rx_buf + 6, 6);
            memcpy(tx_buf + 6, cfg.mac, 6);
            memcpy(tx_buf + 26, cfg.ip, 4);
            memcpy(tx_buf + 30, rx_buf + 26, 4);
            tx_buf[24] = 0; tx_buf[25] = 0;
            uint16_t ck = checksum(tx_buf + 14, 20, 0);
            tx_buf[24] = ck >> 8; tx_buf[25] = ck & 0xFF;
            tx_buf[34] = 0;
            tx_buf[36] = tx_buf[37] = 0;
            ck = checksum(tx_buf + 34, ip_tot - 20, 0);
            tx_buf[36] = ck >> 8;
            tx_buf[37] = ck;
            enc_packetSend(plen, tx_buf);
            COUNT(2);
            continue;
        }

#ifdef PING_ONLY
        continue;
#endif
        if (ip_tot >= 40 && rx_buf[23] == 6 && !checksum(rx_buf + 26, ip_tot - 12, 2) &&
            rx_buf[36] == 0 && rx_buf[37] == 80) {
            uint8_t flags = rx_buf[47];
            uint32_t r_seq =
                ((uint32_t)rx_buf[38] << 24) |
                ((uint32_t)rx_buf[39] << 16) |
                ((uint32_t)rx_buf[40] << 8)  | rx_buf[41];
            uint32_t r_ack =
                ((uint32_t)rx_buf[42] << 24) |
                ((uint32_t)rx_buf[43] << 16) |
                ((uint32_t)rx_buf[44] << 8)  | rx_buf[45];

            if (flags & 0x02) {
                build_tcp_packet(
                    rx_buf, 0x1000, r_seq + 1, 0x12, NULL, 0
                );
            } else if (flags & 0x10) {
                uint16_t hdr_len = ((rx_buf[46] >> 4) * 4) + 20;
                if (hdr_len >= 40 && ip_tot > hdr_len) {
                    uint16_t dlen = ip_tot - hdr_len;
                    char *req = (char *)&rx_buf[14 + hdr_len];
                    req[dlen] = 0;

#ifdef WEB_TEST
                    web_test(rx_buf, r_ack, r_seq + dlen, req);
#else
                    int page = 0;
                    if (strncmp(req, "GET /config", 11) == 0) {
                        page = 1;
                    } else if (strncmp(req, "GET /save?", 10) == 0) {
                        parse_config_form(req + 10);
                        page = 0;
                    } else if (strncmp(req, "GET /?r=", 8) == 0) {
                        int idx = atoi(req + 8);
                        if (idx >= 0 && idx < 16 && (RELAY_MASK & (1u << idx))) {
                            relay_state ^= (1 << idx);
                            Update_Relays();
                        }
                    } else if (strncmp(req, "GET /?all=", 10) == 0) {
                        relay_state =
                            (req[10] == '1') ? RELAY_MASK : 0x0000;
                        Update_Relays();
                    }

                    send_http_response(
                        rx_buf, r_ack, r_seq + dlen, page
                    );
#endif
                }
            }
        }
    }
}

#endif

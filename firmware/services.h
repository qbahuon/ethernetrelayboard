static u8 ntpm[6], offer[4], server[4];
static u32 dhNext, ntNext, expiry, xid, nonce;
static void network(void) {
    memcpy(mask, cfg.mask, 4);
    memcpy(gateway, cfg.gw, 4);
    if (!cfg.dhcp)
        memcpy(ip, cfg.ip, 4);
    xid = uid ^ r32(mac + 2) ^ seconds;
}
static void dhcp(void) {
    memset(UDP, 0, 300);
    w32(UDP, 0x01010600);
    w32(UDP + 4, xid);
    if (leased)
        memcpy(UDP + 12, ip, 4);
    else
        wr(UDP + 10, 0x8000);
    memcpy(UDP + 28, mac, 6);
    w32(UDP + 236, 0x63825363);
    u8 *p = UDP + 240;
    *p++ = 53;
    *p++ = 1;
    *p++ = (leased || offer[0]) ? 3 : 1;
    if (offer[0] && !leased) {
        *p++ = 50;
        *p++ = 4;
        memcpy(p, offer, 4);
        p += 4;
        *p++ = 54;
        *p++ = 4;
        memcpy(p, server, 4);
        p += 4;
    }
    *p++ = 55;
    *p++ = 3;
    *p++ = 1;
    *p++ = 3;
    *p++ = 51;
    *p = 255;
    udp(broadcast, broadcast, 68, 67, 300);
    dhNext = seconds + 5;
}
static void services_rx(unsigned n) {
    const u8 *b = RX + 42;
    if (cfg.dhcp && rd(RX + 34) == 67 && rd(RX + 36) == 68 && n >= 241 && b[0] == 2 &&
        r32(b + 4) == xid && !memcmp(b + 28, mac, 6) && r32(b + 236) == 0x63825363) {
        u8 type = 0;
        u32 lease = 3600, srv = 0, m = 0, g = 0;
        for (unsigned i = 240; i < n;) {
            unsigned k = b[i++];
            if (k == 255)
                break;
            if (!k)
                continue;
            if (i >= n)
                return;
            unsigned l = b[i++];
            if (i + l > n)
                return;
            if (k == 53 && l == 1)
                type = b[i];
            if (l >= 4) {
                if (k == 54)
                    srv = r32(b + i);
                if (k == 51)
                    lease = r32(b + i);
                if (k == 1)
                    m = r32(b + i);
                if (k == 3)
                    g = r32(b + i);
            }
            i += l;
        }
        if (type == 2 && !leased && srv && !offer[0] && b[16]) {
            memcpy(offer, b + 16, 4);
            w32(server, srv);
            dhcp();
        }
        if (type == 5 && srv &&
            ((leased && r32(ip) == r32(b + 16)) ||
             (offer[0] && srv == r32(server) && r32(offer) == r32(b + 16)))) {
            if (lease > 604800)
                lease = 604800;
            memcpy(ip, offer, 4);
            if (m)
                w32(mask, m);
            if (g)
                w32(gateway, g);
            leased = true;
            dhNext = seconds + lease / 2;
            expiry = seconds + lease;
            offer[0] = 0;
            xid++;
        }
        if (type == 6 && offer[0]) {
            offer[0] = 0;
            dhNext = seconds + 1;
        }
    }
    if (n >= 48 && rd(RX + 34) == 123 && rd(RX + 36) == 49123 && r32(RX + 26) == r32(cfg.ntp) &&
        nonce && r32(b + 24) == nonce && (b[0] & 7) == 4 && b[1] && b[1] < 16 && (b[0] >> 6) != 3) {
        epoch = r32(b + 40) - 2208988800u;
        syncAt = seconds;
        clockOK = true;
        ntNext = seconds + 3600;
        nonce = 0;
    }
}
static __attribute__((noinline)) void services(void) {
    if (cfg.dhcp) {
        if (leased && seconds >= expiry) {
            leased = false;
            memset(ip, 0, 4);
        }
        if (seconds >= dhNext) {
            offer[0] = 0;
            dhcp();
        }
        if (!leased && seconds >= 30 && !r32(ip))
            memcpy(ip, cfg.ip, 4);
    }
    if (r32(ip) && r32(cfg.ntp) && seconds >= ntNext) {
        if (!r32(ntpm) && !rd(ntpm + 4)) {
            arp(hop(cfg.ntp), 0);
            ntNext = seconds + 2;
        } else {
            memset(UDP, 0, 48);
            UDP[0] = 0x23;
            nonce = (uid ^ ms) | 1;
            w32(UDP + 40, nonce);
            udp(ntpm, cfg.ntp, 49123, 123, 48);
            ntNext = seconds + 20;
            memset(ntpm, 0, 6);
        }
    }
}

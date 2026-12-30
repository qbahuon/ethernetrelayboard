#include "settings.h"
#define IP(x) x[0], x[1], x[2], x[3]
#define DOT "%u.%u.%u.%u"
static Peer web;
static u32 last, offset;
static unsigned line, len, need, flight, retries;
static bool post, auth, body, overflow, localpost;
// Ignorer une retransmission du même POST (impulsion ou inversion).
static u32 lastEnd, lastHost, lastAck, previousTime;
static u16 lastPort;
static char path[48], buf[176];
static void reply(const char *code, const char *fmt, ...) {
    char *b = (char *)BODY;
    unsigned k = sprintf(b,
                         "HTTP/1.1 %s\r\nConnection: close\r\nCache-Control: "
                         "no-store\r\nContent-Type: application/json\r\n\r\n",
                         code);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b + k, 512 - k, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= 512 - k) {
        web.src = 0;
        return;
    }
    tcp(&web, 0x19, k + n);
    web.src = 0;
}
static void page_send(void) {
    unsigned n = sizeof page - offset;
    if (n > 512)
        n = 512;
    memcpy(BODY, page + offset, n);
    flight = n;
    last = ms;
    tcp(&web, offset + n == sizeof page ? 0x19 : 0x18, n);
    if (offset + n == sizeof page)
        web.src = 0;
}
static void http_tick(void) {
    if (web.src && ms - last > 1200) {
        if (flight && retries++ < 3) {
            web.seq -= flight;
            page_send();
        } else
            web.src = 0;
    }
}
static bool command(char *s) {
    bool group = !strncmp(s, "group/", 6);
    if (!group && strncmp(s, "relay/", 6))
        return false;
    char *p = strchr(s + 6, '/');
    if (!p)
        return false;
    *p++ = 0;
    unsigned n = number(s + 6, 16);
    if (!n || n > (group ? 8 : 16))
        return false;
    unsigned b = 0;
    EACH if (group ? cfg.ch[i].group == n : i + 1 == n) b |= 1u << i;
    b &= bits();
    if (!b)
        return false;
    unsigned duration = 0;
    if (!strncmp(p, "pulse?ms=", 9)) {
        duration = number(p + 9, 60000);
        if (duration < 10 || duration > 60000)
            return false;
    } else if (!EQ(p, "on") && !EQ(p, "off") && !EQ(p, "toggle") && !EQ(p, "pulse"))
        return false;
    EACH if (b & (1u << i)) {
        bool on = EQ(p, "toggle") ? !(relay_state & (1u << i)) : !EQ(p, "off");
        drive(i, on,
              duration ? duration : (cfg.ch[i].type == 3 || EQ(p, "pulse") ? cfg.ch[i].pulse : 0));
    }
    return true;
}
static void route(void) {
    if (cfg.password[0] && !auth) {
        reply("401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"NC1601\"", "{}");
        return;
    }
    if (!post && EQ(path, "/")) {
        offset = retries = 0;
        page_send();
        return;
    }
    if (strncmp(path, "/api/", 5)) {
        reply("404 Not Found", "{}");
        return;
    }
    char *s = path + 5;
    if (post) {
        if (!localpost) {
            reply("403 Forbidden", "{}");
            return;
        }
        if (lastPort == web.dst && lastHost == r32(web.d) && lastEnd == web.ack &&
            lastAck == web.seq && ms - previousTime < 10000) {
            reply("409 Conflict", "{}");
            return;
        }
        lastPort = web.dst;
        lastHost = r32(web.d);
        lastEnd = web.ack;
        lastAck = web.seq;
        previousTime = ms;
        bool ok = true;
        if (EQ(s, "all/off"))
            allOff();
        else if (EQ(s, "all/on")) {
            EACH drive(i, true, cfg.ch[i].type == 3 ? cfg.ch[i].pulse : 0);
        } else if (EQ(s, "restart"))
            resetAt = ms + 500;
        else if (EQ(s, "config")) {
            EACH if (expires[i]) {
                reply("409 Conflict", "{}");
                return;
            }
            ok = settings(buf);
        } else
            ok = command(s);
        if (!ok) {
            reply("400 Bad Request", "{\"ok\":false}");
            return;
        }
        reply("200 OK", "{\"ok\":true,\"mask\":%u}", relay_state);
        return;
    }
    if (EQ(s, "status") || EQ(s, "version")) {
        char states[33];
        EACH {
            states[i * 2] = '0' + ((relay_state >> i) & 1);
            states[i * 2 + 1] = ',';
        }
        states[31] = 0;
        reply("200 OK",
              "{\"device\":\"NC1601\",\"version\":\"1.0-rc2\",\"uptime\":%lu,\"relays\":[%s],"
              "\"enabled\":%u,\"mqtt\":%u,\"ntp\":%u,\"dhcp\":%u,\"ip\":\"" DOT "\","
              "\"active_pct\":%u,\"ram_static\":%u,\"stack_peak\":%u}",
              (unsigned long)seconds, states, bits(), online, clockOK, leased, IP(ip),
              activity, (unsigned)((uintptr_t)__HeapLimit - (uintptr_t)__data_start__), stack_peak());
        return;
    }
    if (EQ(s, "config")) {
        reply("200 OK",
              "{\"title\":\"%s\",\"net\":[\"" DOT "\",\"" DOT "\",\"" DOT "\",\"" DOT
              ".%u.%u\",%u,%u,\"" DOT "\",%d],\"mqtt\":[%u,\"" DOT
              "\",%u,\"%s\",\"%s\",%u],\"auth\":%u}",
              cfg.title, IP(cfg.ip), IP(cfg.mask), IP(cfg.gw), IP(cfg.mac), cfg.mac[4], cfg.mac[5],
              cfg.http, cfg.dhcp, IP(cfg.ntp), cfg.zone, cfg.mqtt, IP(cfg.broker), cfg.port,
              cfg.prefix, cfg.user, cfg.discovery, !!cfg.password[0]);
        return;
    }
    if (!strncmp(s, "relay/", 6)) {
        unsigned n = number(s + 6, 16);
        if (n && n <= 16) {
            Channel *c = &cfg.ch[n - 1];
            reply("200 OK", "{\"id\":%u,\"state\":%u,\"cfg\":[\"%s\",%u,%u,%u,%u,%u,%u,%u,%u,%u]}",
                  n, (relay_state >> (n - 1)) & 1, c->name, c->type, c->hide, c->boot, c->group,
                  c->pulse, c->start, c->stop, c->on, c->off);
            return;
        }
    }
    reply("404 Not Found", "{}");
}
static void http_rx(u8 *p, unsigned n) {
    unsigned f = RX[47];
    u32 seq = r32(RX + 38), ack = r32(RX + 42);
    Peer peer = {.src = http, .dst = rd(RX + 34), .seq = ack, .ack = seq + n};
    memcpy(peer.m, RX + 6, 6);
    memcpy(peer.d, RX + 26, 4);
    if (f & 4)
        return;
    if (f & 2) {
        peer.seq = uid + ms;
        peer.ack++;
        tcp(&peer, 18, 0);
        return;
    }
    if (!(f & 16))
        return;
    bool same = web.src && peer.dst == web.dst && r32(web.d) == r32(peer.d);
    if (!n) {
        if (same && flight && ack == web.seq) {
            offset += flight;
            retries = 0;
            page_send();
        } else if (f & 1) {
            peer.ack++;
            tcp(&peer, 16, 0);
        }
        return;
    }
    if (!same || !web.src || flight) {
        if (n < 4 || (memcmp(p, "GET ", 4) && memcmp(p, "POST", 4)))
            return;
        web = peer;
        line = len = need = flight = 0;
        post = auth = body = overflow = localpost = false;
        path[0] = 0;
    } else {
        if (seq != web.ack) {
            tcp(&web, 16, 0);
            return;
        }
        web.ack += n;
    }
    last = ms;
    while (n--) {
        char c = *p++;
        if (body) {
            if (len < sizeof buf - 1)
                buf[len++] = c;
            if (len == need) {
                buf[len] = 0;
                route();
                return;
            }
            continue;
        }
        if (c == '\r')
            continue;
        if (c != '\n') {
            if (len < sizeof buf - 1)
                buf[len++] = c;
            else
                overflow = true;
            continue;
        }
        buf[len] = 0;
        if (!line++) {
            post = !strncmp(buf, "POST ", 5);
            char *a = buf + (post ? 5 : 4), *end = strchr(a, ' ');
            if (!end || end - a >= sizeof path || (!post && strncmp(buf, "GET ", 4))) {
                reply("400 Bad Request", "{}");
                return;
            }
            *end = 0;
            strcpy(path, a);
        } else if (!len) {
            if (need >= sizeof buf) {
                reply("413 Too Large", "{}");
                return;
            }
            if (!need) {
                route();
                return;
            }
            body = true;
        } else if (!strncasecmp(buf, "Authorization: Basic ", 21) && !overflow)
            auth = authorized(buf + 21);
        else if (!strcasecmp(buf, "X-NC: 1"))
            localpost = true;
        else if (!strncasecmp(buf, "Content-Length:", 15)) {
            char *a = buf + 15;
            while (*a == ' ')
                a++;
            need = number(a, sizeof buf);
        }
        len = 0;
        overflow = false;
    }
    tcp(&web, 16, 0);
}

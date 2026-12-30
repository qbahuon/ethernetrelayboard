// MQTT 3.1.1, QoS 0. Une seule trame TCP en vol. Reconnexion sur perte.
static Peer mq;
static u32 deadline, lastSend, lastReceive, lastProbe;
static u8 phase, disc, tele;
static bool pending, announce;
static u8 stream[100];
static unsigned used;
static void offline(void) {
    memset(&mq, 0, sizeof mq);
    phase = 0;
    pending = online = false;
    used = 0;
    deadline = ms + 5000;
}
static u8 *field(u8 *p, const char *s) {
    unsigned n = strlen(s);
    wr(p, n);
    memcpy(p + 2, s, n);
    return p + 2 + n;
}
static void emit(unsigned type, u8 *end) {
    unsigned n = end - BODY - 3;
    if (n > 509) {
        offline();
        return;
    }
    BODY[0] = type;
    if (n < 128) {
        BODY[1] = n;
        memmove(BODY + 2, BODY + 3, n);
        n += 2;
    } else {
        BODY[1] = (n & 127) | 128;
        BODY[2] = n >> 7;
        n += 3;
    }
    tcp(&mq, 0x18, n);
    pending = 1;
    lastSend = ms;
    deadline = ms + 6000;
}
static void connect_mqtt(void) {
    char t[40];
    u8 *p = field(BODY + 3, "MQTT");
    *p++ = 4;
    *p++ = 0x26 | (cfg.user[0] ? 0xc0 : 0);
    wr(p, 45);
    p += 2;
    sprintf(t, "nc%08lx", (unsigned long)uid);
    p = field(p, t);
    sprintf(t, "%s/available", cfg.prefix);
    p = field(p, t);
    p = field(p, "offline");
    if (cfg.user[0]) {
        p = field(p, cfg.user);
        p = field(p, cfg.pass);
    }
    emit(16, p);
    phase = 3;
}
static void subscribe(void) {
    char t[40];
    u8 *p = BODY + 3;
    wr(p, 1);
    p += 2;
    sprintf(t, "%s/set/+", cfg.prefix);
    p = field(p, t);
    *p++ = 0;
    p = field(p, "homeassistant/status");
    *p++ = 0;
    emit(0x82, p);
    phase = 5;
}
static void publish(const char *key, const char *value) {
    char t[48];
    sprintf(t, "%s/%s", cfg.prefix, key);
    u8 *p = field(BODY + 3, t);
    memcpy(p, value, strlen(value));
    emit(0x31, p + strlen(value));
}
static __attribute__((noinline)) void discovery(unsigned k) {
    // Effacer les anciennes entités lors d'un changement de type.
    static const char *const kind[] = {"switch", "light", "button", "sensor"};
    char t[70], attr[132], name[26];
    unsigned i = k / 3, j = k % 3;
    if (k < 48) {
        Channel *c = &cfg.ch[i];
        unsigned actual = c->type == 2 ? 1 : c->type == 3 ? 2 : 0;
        sprintf(t, "homeassistant/%s/nc%08lx/r%u/config", kind[j], (unsigned long)uid, i + 1);
        if (!(bits() & (1u << i)) || actual != j) {
            emit(0x31, field(BODY + 3, t));
            return;
        }
        strcpy(name, c->name);
        sprintf(attr, "\"cmd_t\":\"~/set/%u\"", i + 1);
        if (j != 2)
            sprintf(attr + strlen(attr), ",\"stat_t\":\"~/state/%u\"%s", i + 1,
                    c->type == 4 ? ",\"dev_cla\":\"outlet\"" : "");
    } else {
        unsigned a = k - 48;
        j = a < 2 ? 3 : 2;
        const char *key = a == 0 ? "uptime" : a == 1 ? "version" : a == 2 ? "off" : "restart";
        sprintf(t, "homeassistant/%s/nc%08lx/%s/config", kind[j], (unsigned long)uid, key);
        strcpy(name, a == 0   ? "Uptime"
                     : a == 1 ? "Firmware"
                     : a == 2 ? "Tout couper"
                              : "Redemarrer");
        sprintf(attr, "\"%s_t\":\"~/%s%s\"%s", a < 2 ? "stat" : "cmd", a < 2 ? "" : "set/", key,
                a == 0 ? ",\"unit_of_meas\":\"s\"" : "");
    }
    u8 *p = field(BODY + 3, t);
    int n = snprintf((char *)p, 512 - (p - BODY),
                     "{\"~\":\"%s\",\"name\":\"%s\",\"uniq_id\":\"nc%08lx_%u\",\"avty_t\":\"~/"
                     "available\",%s,\"dev\":{\"ids\":[\"nc%08lx\"],\"name\":\"%s\",\"mdl\":"
                     "\"NC1601\",\"sw\":\"1.0-rc2\"}}",
                     cfg.prefix, name, (unsigned long)uid, k, attr, (unsigned long)uid, cfg.title);
    if (n < 0 || n >= 512 - (p - BODY)) {
        offline();
        return;
    }
    emit(0x31, p + n);
}
static void message(unsigned type, u8 *b, unsigned n) {
    if (type == 0x20 && phase == 3 && n == 2 && !b[1]) {
        phase = 4;
        return;
    }
    if (type == 0x90 && phase == 5 && n == 4 && rd(b) == 1 && b[2] == 0 && b[3] == 0) {
        phase = 6;
        online = true;
        announce = true;
        disc = 0;
        tele = 0;
        dirty = RELAY_MASK;
        return;
    }
    if (type != 0x30 || !online || n < 3)
        return; // Pas de commandes conservées
    unsigned l = rd(b);
    if (l + 2 >= n)
        return;
    char *t = (char *)b + 2, *v = t + l;
    unsigned q = n - l - 2;
    if (l == 20 && !memcmp(t, "homeassistant/status", 20) && q == 6 && !memcmp(v, "online", 6)) {
        disc = tele = 0;
        dirty = RELAY_MASK;
        return;
    }
    unsigned a = strlen(cfg.prefix);
    if (l <= a + 5 || memcmp(t, cfg.prefix, a) || memcmp(t + a, "/set/", 5))
        return;
    t += a + 5;
    l -= a + 5;
    bool press = q == 5 && !memcmp(v, "PRESS", 5);
    if (press && l == 3 && !memcmp(t, "off", 3)) {
        allOff();
        return;
    }
    if (press && l == 7 && !memcmp(t, "restart", 7)) {
        resetAt = ms + 300;
        return;
    }
    if (l > 2)
        return;
    unsigned r = 0;
    while (l--) {
        if (*t < '0' || *t > '9')
            return;
        r = r * 10 + *t++ - '0';
    }
    if (!r || r > 16)
        return;
    r--;
    if (q == 3 && !memcmp(v, "OFF", 3))
        drive(r, false, 0);
    else if ((q == 2 && !memcmp(v, "ON", 2)) || press)
        drive(r, true, cfg.ch[r].type == 3 ? cfg.ch[r].pulse : 0);
}
static void mqtt_rx(u8 *p, unsigned n) {
    u8 f = RX[47];
    u32 seq = r32(RX + 38), ack = r32(RX + 42);
    if (f & 5) {
        offline();
        return;
    }
    if (phase == 1 && (f & 18) == 18 && ack == mq.seq) {
        mq.ack = seq + 1;
        phase = 2;
        pending = false;
        tcp(&mq, 16, 0);
        return;
    }
    if (phase < 2)
        return;
    if (ack == mq.seq)
        pending = false;
    if (seq != mq.ack) {
        tcp(&mq, 16, 0);
        return;
    }
    if (!n)
        return;
    mq.ack += n;
    tcp(&mq, 16, 0);
    lastReceive = ms;
    while (n--) {
        stream[used++] = *p++;
        if (used < 2)
            continue;
        if (stream[1] > sizeof stream - 2) {
            offline();
            return;
        }
        if (used == stream[1] + 2u) {
            message(stream[0], stream + 2, stream[1]);
            used = 0;
        }
    }
}
static __attribute__((noinline)) void mqtt_poll(void) {
    if (!cfg.mqtt || !r32(ip) || !r32(cfg.broker) || resetAt)
        return;
    if (!phase) {
        if (!DUE(deadline))
            return;
        if (!r32(mq.m) && !rd(mq.m + 4)) {
            arp(hop(cfg.broker), 0);
            deadline = ms + 1200;
            return;
        }
        memcpy(mq.d, cfg.broker, 4);
        mq.dst = cfg.port;
        mq.src = 50000 + ms % 14000;
        if (mq.src == http)
            mq.src++;
        mq.seq = uid + ms * 103;
        tcp(&mq, 2, 0);
        pending = true;
        phase = 1;
        deadline = ms + 5000;
        return;
    }
    if (pending || phase == 3 || phase == 5) {
        if (DUE(deadline))
            offline();
        return;
    }
    if (phase == 2) {
        connect_mqtt();
        return;
    }
    if (phase == 4) {
        subscribe();
        return;
    }
    if (!online)
        return;
    if (ms - lastReceive > 65000) {
        offline();
        return;
    }
    if (announce) {
        announce = false;
        publish("available", "online");
        return;
    }
    if (cfg.discovery && disc < 52) {
        discovery(disc++);
        return;
    }
    char t[22];
    if (!tele) {
        tele = 1;
        publish("version", "1.0-rc2");
        return;
    }
    EACH if (dirty & (1u << i)) {
        __disable_irq();
        dirty &= ~(1u << i);
        __enable_irq();
        sprintf(t, "state/%u", i + 1);
        publish(t, relay_state & (1u << i) ? "ON" : "OFF");
        return;
    }
    static u32 next;
    if (seconds >= next) {
        next = seconds + 60;
        sprintf(t, "%lu", (unsigned long)seconds);
        publish("uptime", t);
        return;
    }
    if (ms - lastSend > 18000 || (ms - lastReceive > 30000 && ms - lastProbe > 15000)) {
        lastProbe = ms;
        emit(0xc0, BODY + 3);
    }
}

static char *cursor;
static bool valid;
static char *part(void) {
    if (!cursor) {
        valid = false;
        return "";
    }
    char *s = cursor;
    cursor = strchr(s, '|');
    if (cursor)
        *cursor++ = 0;
    return s;
}
static void string_field(char *d, unsigned cap, bool secret) {
    char *s = part();
    if (secret && !strcmp(s, "*"))
        return;
    if (strlen(s) >= cap) {
        valid = false;
        return;
    }
    for (char *p = s; *p; p++)
        if ((unsigned char)*p < 32 || (!secret && strchr("\"\\<>", *p))) {
            valid = false;
            return;
        }
    strcpy(d, s);
}
static unsigned number(const char *s, unsigned max) {
    unsigned v = 0;
    if (!*s)
        return max + 1;
    while (*s) {
        if (*s < '0' || *s > '9')
            return max + 1;
        v = v * 10 + (*s++ - '0');
        if (v > max)
            return max + 1;
    }
    return v;
}
static unsigned val(unsigned max) {
    unsigned v = number(part(), max);
    if (v > max)
        valid = false;
    return v;
}
static void address(u8 *d, unsigned len) {
    char *s = part();
    for (unsigned i = 0; i < len; i++) {
        char *p = strchr(s, '.');
        if ((i + 1 < len) != !!p) {
            valid = false;
            return;
        }
        if (p)
            *p = 0;
        unsigned v = number(s, 255);
        if (v > 255)
            valid = false;
        d[i] = v;
        if (p)
            s = p + 1;
    }
}
static __attribute__((noinline)) bool settings(char *s) {
    cursor = s;
    valid = true;
    char *section = part();
    bool reboot = false;
    if (EQ(section, "relay")) {
        unsigned n = val(16);
        if (!n || n > 16)
            return false;
        Channel *c = &cfg.ch[n - 1];
        string_field(c->name, sizeof c->name, false);
        c->type = val(4);
        c->hide = val(1);
        c->boot = val(1);
        c->group = val(8);
        c->pulse = val(60000);
        c->start = val(1440);
        c->stop = val(1440);
        c->on = val(7);
        c->off = val(7);
        if (!c->name[0] || c->pulse < 10 || ((n == 7 || n == 8) && c->type))
            valid = false;
    } else if (EQ(section, "net")) {
        address(cfg.ip, 4);
        address(cfg.mask, 4);
        address(cfg.gw, 4);
        address(cfg.mac, 6);
        cfg.http = val(65535);
        cfg.dhcp = val(1);
        address(cfg.ntp, 4);
        cfg.zone = (int)val(1680) - 840;
        u32 inv = ~r32(cfg.mask);
        if ((inv & (inv + 1)) || !r32(cfg.mask))
            valid = false;
        if (!cfg.http || !cfg.ip[0] || cfg.ip[0] >= 224 || (cfg.mac[0] & 1) ||
            (!r32(cfg.mac) && !rd(cfg.mac + 4)))
            valid = false;
        reboot = true;
    } else if ((EQ(section, "mqtt") || EQ(section, "mqttImport"))) {
        cfg.mqtt = val(1);
        address(cfg.broker, 4);
        cfg.port = val(65535);
        string_field(cfg.prefix, sizeof cfg.prefix, false);
        string_field(cfg.user, sizeof cfg.user, false);
        string_field(cfg.pass, sizeof cfg.pass, true);
        cfg.discovery = val(1);
        if (!cfg.port || !cfg.prefix[0] || (cfg.mqtt && !cfg.broker[0]))
            valid = false;
        for (char *p = cfg.prefix; *p; p++)
            if (!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-", *p))
                valid = false;
        reboot = EQ(section, "mqtt");
    } else if (EQ(section, "ui")) {
        string_field(cfg.title, sizeof cfg.title, false);
        string_field(cfg.password, sizeof cfg.password, true);
        if (!cfg.title[0] || (cfg.password[0] && strlen(cfg.password) < 8))
            valid = false;
    } else if (EQ(section, "factory")) {
        u32 gen = cfg.generation;
        defaults();
        cfg.generation = gen;
        reboot = true;
    } else
        return false;
    if (cursor || !valid) {
        load();
        return false;
    }
    if (!save())
        return false;
    EACH if (!(bits() & (1u << i)) && (relay_state & (1u << i))) {
        __disable_irq();
        relay_state &= ~(1u << i);
        expires[i] = 0;
        Update_Relays();
        __enable_irq();
    }
    disc = 0;
    dirty = RELAY_MASK;
    if (reboot)
        resetAt = ms + 1500;
    return true;
}
static bool authorized(const char *s) {
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned acc = 0, count = 0, index = 0;
    for (; *s && *s != '='; s++) {
        const char *p = strchr(b64, *s);
        if (!p)
            return false;
        acc = acc * 64 + (p - b64);
        count += 6;
        if (count >= 8) {
            count -= 8;
            unsigned c = (acc >> count) & 255;
            if (index >= 6 + strlen(cfg.password) ||
                c != (u8)(index < 6 ? "admin:"[index] : cfg.password[index - 6]))
                return false;
            index++;
        }
    }
    return index == 6 + strlen(cfg.password);
}

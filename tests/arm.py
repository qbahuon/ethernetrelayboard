"""Run firmware handlers with simulated Ethernet and flash in Unicorn Cortex M0."""

import struct, subprocess, json, gzip, socket, os
from unicorn import *
from unicorn.arm_const import *
from struct import pack

S = {
    line.split()[-1]: int(line.split()[0], 16)
    for line in subprocess.check_output(
        ["arm-none-eabi-nm", "build/nc1601.elf"], text=True
    ).splitlines()
    if len(line.split()) == 3
}
u = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
u.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M0)
for a, n in [
    (0, 65536),
    (0x20000000, 4096),
    (0x50000000, 65536),
    (0x40000000, 131072),
    (0xE000E000, 4096),
]:
    u.mem_map(a, n)
b = open("build/nc1601.bin", "rb").read()
u.mem_write(0, b)
u.mem_write(0x20000000, b[S["__etext"] :][: S["__data_end__"] - 0x20000000])


def w(k, b):
    u.mem_write(S[k], b)


def get(k, n=1):
    return int.from_bytes(u.mem_read(S[k], n), "little")


out = []


def fmc(u, t, a, n, v, d):
    if t == UC_MEM_READ and int.from_bytes(u.mem_read(a, 4), "little"):
        base = a - 16
        dest = int.from_bytes(u.mem_read(base + 4, 4), "little")
        cmd = int.from_bytes(u.mem_read(base + 12, 4), "little")
        assert 0xF000 <= dest < 0xF800
        if cmd == 0x21:
            u.mem_write(dest, bytes(u.mem_read(base + 8, 4)))
        elif cmd == 0:
            u.mem_write(base + 8, bytes(u.mem_read(dest, 4)))
        else:
            raise Exception(cmd)
        u.mem_write(a, bytes(4))


u.hook_add(UC_HOOK_MEM_READ, fmc, begin=0x5000C010, end=0x5000C010)


def hook(u, a, n, d):
    if a == S["enc_packetSend"]:
        out.append(
            bytes(u.mem_read(u.reg_read(UC_ARM_REG_R1), u.reg_read(UC_ARM_REG_R0)))
        )
    elif a in (S.get("FMC_Erase"), S.get("FMC_Write"), S.get("FMC_Read")):
        dest = u.reg_read(UC_ARM_REG_R0)
        assert 0xF000 <= dest < 0xF800
        if a == S.get("FMC_Erase"):
            u.mem_write(dest, b"\xff" * 512)
        if a == S.get("FMC_Write"):
            u.mem_write(dest, pack("<I", u.reg_read(UC_ARM_REG_R1)))
        u.reg_write(
            UC_ARM_REG_R0,
            int.from_bytes(u.mem_read(dest, 4), "little")
            if a == S.get("FMC_Read")
            else 0,
        )
    else:
        u.reg_write(UC_ARM_REG_R0, 0)
    u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))


for k in (
    "enc_packetSend",
    "FMC_Erase",
    "FMC_Write",
    "FMC_Read",
    "FMC_Open",
    "FMC_Close",
    "SYS_UnlockReg",
    "SYS_LockReg",
):
    if k in S:
        u.hook_add(UC_HOOK_CODE, hook, begin=S[k], end=S[k])
bottom = S["__end__"]
u.mem_write(bottom, b"\xa5" * (0x20001000 - bottom))


def call(k, *args):
    u.reg_write(UC_ARM_REG_SP, 0x20001000)
    u.reg_write(UC_ARM_REG_LR, 0xE001)
    for i, a in enumerate(args):
        u.reg_write(UC_ARM_REG_R0 + i, a)
    try:
        u.emu_start(S[k] | 1, 0xE000, count=1000000)
    except:
        print(k, hex(u.reg_read(UC_ARM_REG_PC)))
        raise
    assert u.reg_read(UC_ARM_REG_PC) == 0xE000, (k, hex(u.reg_read(UC_ARM_REG_PC)))


call("defaults")
ip = bytes([192, 168, 1, 150])
host = bytes([192, 168, 1, 7])
w("ip", ip)
w("http", pack("<H", 80))
w("mac", bytes.fromhex("545558100024"))
w("mask", bytes.fromhex("ffffff00"))


def ck(b):
    if len(b) % 2:
        b += b"\0"
    a = sum(struct.unpack("!%dH" % (len(b) // 2), b))
    while a > 65535:
        a = (a & 65535) + (a >> 16)
    return a ^ 65535


def send(data, seq=1, ack=1, src=40000, dst=80, flags=16):
    out.clear()
    h = pack("!BBHHHBBH4s4s", 69, 0, 40 + len(data), 0, 0, 64, 6, 0, host, ip)
    t = pack("!HHIIBBHHH", src, dst, seq, ack, 80, flags, 4096, 0, 0) + data
    pkt = (
        bytes(12)
        + b"\x08\x00"
        + h[:10]
        + pack("!H", ck(h))
        + h[12:]
        + t[:16]
        + pack("!H", ck(host + ip + pack("!HH", 6, len(t)) + t))
        + t[18:]
    )
    w("rx_buf", pkt)
    call("receive", len(pkt))
    for r in out:
        assert ck(r[14:34]) == ck(r[26:34] + pack("!HH", 6, len(r) - 34) + r[34:]) == 0


client = 40100


def request(path, body=None, extra=""):
    global client
    client += 1
    data = (
        ("GET" if body is None else "POST")
        + " "
        + path
        + " HTTP/1.1\r\nHost: local\r\n"
        + extra
        + "X-NC: 1\r\nContent-Length: "
        + str(len((body or "").encode()))
        + "\r\n\r\n"
        + (body or "")
    ).encode()
    seq = 1
    for i in range(0, len(data), 45):
        d = data[i : i + 45]
        send(d, seq, src=client)
        seq += len(d)
    response = b""
    while True:
        r = out[-1]
        response += r[54:]
        if r[47] & 1:
            break
        send(b"", seq, len(response) + 1, src=client)
    return response.split(b"\r\n\r\n", 1)


if __name__ == "__main__":
    assert gzip.decompress(request("/")[1]) == open("firmware/index.html", "rb").read()
    for path in ["status", "config"] + ["relay/" + str(i) for i in range(1, 17)]:
        j = json.loads(request("/api/" + path)[1])
        if path == "config":
            print(j)
    for i in range(1, 17):
        for op in ("on", "off"):
            request("/api/relay/%d/%s" % (i, op), "")
            assert get("relay_state", 2) == (1 << (i - 1) & 0xFF3F if op == "on" else 0)
    print("HTTP + GPIO OK")
    print(request("/api/config", "relay|1|Jardin|2|0|0|1|500|1440|1440|1|0"))
    call("load")
    assert json.loads(request("/api/relay/1")[1])["cfg"][0] == "Jardin"
    for i in range(52):
        call("discovery", i)
        t = out[-1][54:]
        assert t[0] == 49
        t = t[3 if t[1] & 128 else 2 :]
        data = t[2 + int.from_bytes(t[:2], "big") :]
        if data:
            json.loads(data)
    print("Discovery + Flash OK")
    assert b"200" in request("/api/relay/1/pulse?ms=10", "")[0]
    assert get("relay_state", 2) == 1
    for i in range(10):
        call("TMR0_IRQHandler")
    assert not get("relay_state", 2)
    for n in (7,8):
        for enabled in (1,0):
            assert b"200" in request("/api/config", f"relay|{n}|X|{enabled}|0|0|1|500|1440|1440|1|0")[0]
            call("load")
            if enabled:
                request(f"/api/relay/{n}/on","")
            assert get("relay_state",2)==(enabled<<(n-1))
            assert u.mem_read(0x50004200+4*(n-7),1)[0]==1-enabled
    st=json.loads(request("/api/status")[1])
    print(st)
    assert 0<st["stack_peak"]<=1024 and st["ram_static"]<3072
    assert b"200" in request("/api/config", "ui|Atelier|password")[0]
    assert b"401" in request("/api/status")[0]
    import base64

    header = (
        "Authorization: Basic " + base64.b64encode(b"admin:password").decode() + "\r\n"
    )
    assert b"200" in request("/api/status", extra=header)[0]
    assert b"Atelier" in request("/api/config", extra=header)[1]
    print("Pulse and auth OK")
    # Corruption of the latest slot must restore the previous valid settings.
    u.mem_write(get("slot", 4), bytes(4))
    call("load")
    assert b"200" in request("/api/status")[0]
    assert b"Jardin" in request("/api/relay/1")[1]
    sentinel = bytes(u.mem_read(bottom, 0x20001000 - bottom))
    free = len(sentinel) - len(sentinel.lstrip(b"\xa5"))
    assert free > 128
    print("Flash fallback OK, untouched stack space in this test:", free)

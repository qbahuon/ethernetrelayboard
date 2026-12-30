"""Bridge emulated TCP payloads to a local Mosquitto test instance."""

from arm import *
import select

port = int(os.getenv("MOS_PORT", "31883"))


def tick():
    w("ms", pack("<I", get("ms", 4) + 10))
    out.clear()
    call("mqtt_poll")


assert b"200" in request("/api/config", "mqtt|1|192.168.1.7|1883|nctest|||1")[0]
w("resetAt", bytes(4))
call("load")
u.mem_write(S["mq"], b"\1" * 6)
tick()
syn = out[-1]
assert syn[47] == 2
sport = int.from_bytes(syn[34:36], "big")
m = socket.create_connection(("127.0.0.1", port), 2)
q = 130


def inject(d, flags=16):
    global q
    send(
        d, q, int.from_bytes(u.mem_read(S["mq"] + 16, 4), "little"), 1883, sport, flags
    )
    q += len(d) + int(flags == 18)


inject(b"", 18)
seen = []
for i in range(120):
    tick()
    if out:
        d = out[-1][54:]
        if d:
            seen.append(d)
            m.sendall(d)
            inject(b"")
    if select.select([m], [], [], 0.005)[0]:
        d = m.recv(512)
        assert d
        for x in d:
            inject(bytes([x]))
    if len(seen) == 70:
        break
print(len(seen), get("online"), get("disc"))
assert get("online") and get("disc") == 52
assert any(b"nctest/availableonline" in a for a in seen)
assert any(b"homeassistant/switch/" in a and b'"cmd_t"' in a for a in seen)
c = socket.create_connection(("127.0.0.1", port), 2)
c.sendall(b"\x10\x0f\0\x04MQTT\x04\x02\0\x3c\0\x03cli")
assert c.recv(4) == b"\x20\2\0\0"
for key, val in [(1, b"ON"), (1, b"OFF"), (7, b"ON")]:
    topic = ("nctest/set/%d" % key).encode()
    p = pack("!H", len(topic)) + topic + val
    c.sendall(bytes([48, len(p)]) + p)
    d = m.recv(512)
    inject(d)
    assert get("relay_state", 2) == int(key == 1 and val == b"ON")
    print(key, val, "OK")

from arm import *


def udp(src, dst, data):
    t = pack("!HHHH", src, dst, len(data) + 8, 0) + data
    h = pack("!BBHHHBBH4s4s", 69, 0, 20 + len(t), 0, 0, 64, 17, 0, host, ip)
    pkt = bytes(12) + b"\x08\x00" + h[:10] + pack("!H", ck(h)) + h[12:] + t
    w("rx_buf", pkt)
    call("receive", len(pkt))


assert (
    b"200"
    in request(
        "/api/config",
        "net|192.168.1.150|255.255.255.0|192.168.1.1|84.85.88.16.0.36|80|1|192.168.1.7|840",
    )[0]
)
w("ip", bytes(4))
call("services")
offer = bytearray(out[-1][42:])
assert offer[242] == 1
offer[0] = 2
offer[16:20] = ip
offer[240:] = (
    bytes([53, 1, 2, 54, 4]) + host + bytes([51, 4]) + pack("!I", 3600) + b"\xff"
)
udp(67, 68, bytes(offer))
assert out[-1][284] == 3
offer[242] = 5
udp(67, 68, bytes(offer))
assert get("leased") == 1
w("ntpm", bytes([1] * 6))
call("services")
assert out[-1][36:38] == b"\0{"
ntp = bytearray(48)
ntp[0] = 36
ntp[1] = 2
ntp[24:32] = out[-1][-8:]
ntp[40:44] = pack("!I", 2208988800 + 86400 * 20000 + 60)
udp(123, 49123, bytes(ntp))
assert get("clockOK") == 1
assert b"200" in request("/api/config", "relay|1|Jardin|1|0|0|1|500|1|2|1|0")[0]
call("schedule")
assert get("relay_state", 2) == 1
w("seconds", pack("<I", 60))
call("schedule")
assert not get("relay_state", 2)
print("DHCP NTP schedule OK")

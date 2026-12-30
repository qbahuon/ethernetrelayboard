import gzip, pathlib

p = pathlib.Path
data = gzip.compress(p("firmware/index.html").read_bytes(), mtime=0)
data = (
    b"HTTP/1.1 200 OK\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Type: text/html; charset=utf-8\r\nContent-Encoding: gzip\r\nContent-Length: "
    + str(len(data)).encode()
    + b"\r\n\r\n"
    + data
)
p("build").mkdir(exist_ok=True)
p("build/page.h").write_text(
    "static const unsigned char page[]={" + ",".join(map(str, data)) + "};"
)

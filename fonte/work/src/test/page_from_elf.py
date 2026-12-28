# Takes the web page out of an AnyPad fix13 ELF the way web_poll finds it (the lea at
# va 0xF7AE, the uint32 length at va 0x3417C, the content type from the lea at va 0xF7BE)
# and writes the HTTP answer the PS5 sends for "/" (fix6's respond() format), so the
# page test can serve exactly these bytes. Checks the page unpacks to index.html.
# usage: python3 -I page_from_elf.py AnyPad-Controles-Fix13.elf index.html out.bin
import gzip, struct, sys

elf = open(sys.argv[1], "rb").read()
html = open(sys.argv[2], "rb").read()
phoff, = struct.unpack_from("<Q", elf, 0x20)
phnum, = struct.unpack_from("<H", elf, 0x38)
loads = []
for i in range(phnum):
    t, fl, off, va, pa, fsz, msz, al = struct.unpack_from("<IIQQQQQQ", elf, phoff + 56 * i)
    if t == 1:
        loads.append((va, off, fsz))

def file_of(va, n=1):
    for v, o, s in loads:
        if v <= va and va + n <= v + s:
            return o + va - v
    sys.exit("va 0x%x is not in the file" % va)

def lea_target(va):
    o = file_of(va, 7)
    rel, = struct.unpack_from("<i", elf, o + 3)
    return va + 7 + rel

page_va, ctype_va = lea_target(0xF7AE), lea_target(0xF7BE)
n, = struct.unpack_from("<I", elf, file_of(0x3417C, 4))
gz = elf[file_of(page_va, n):file_of(page_va, n) + n]
o = file_of(ctype_va)
ctype = elf[o:elf.index(b"\0", o)]
if gzip.decompress(gz) != html:
    sys.exit("the page in the ELF is not this index.html")
hdr = (b"HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nCache-Control: no-store\r\n"
       b"X-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n") % (200, b"OK", ctype, n)
open(sys.argv[3], "wb").write(hdr + gz)
print("page at va 0x%x, %d bytes gzipped (%d unpacked), content type %r, header %d bytes"
      % (page_va, n, len(html), ctype.decode(), len(hdr)))

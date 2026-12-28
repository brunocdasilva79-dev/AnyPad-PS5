"""Rebuild the controller module and web page against an exact Fix23 image."""
from pathlib import Path
import sys
import struct
import gzip
import hashlib

BASE_HASH = '0ca503afa1d6a23176c68df2b3ea5a1f8a786869be895f86507242fa04ae52ff'

def die(msg):
    sys.exit(msg)

def read_elf_sections(data):
    if data[:4] != b"\x7fELF" or data[4] != 2:
        die("inject.elf is not ELF64")
    shoff, = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x3A)
    secs = []
    for i in range(shnum):
        name, typ, flags, addr, off, size, link, info, align, entsize = struct.unpack_from(
            "<IIQQQQIIQQ", data, shoff + i * shentsize)
        secs.append(dict(name=name, type=typ, addr=addr, off=off, size=size, link=link, entsize=entsize))
    strtab = secs[shstrndx]
    for s in secs:
        end = data.index(b"\0", strtab["off"] + s["name"])
        s["name"] = data[strtab["off"] + s["name"]:end].decode()
    return secs


def read_symbols(data, secs):
    syms = {}
    for s in secs:
        if s["type"] != 2:  # SHT_SYMTAB
            continue
        strs = secs[s["link"]]
        for i in range(s["size"] // 24):
            name, info, other, shndx, value, size = struct.unpack_from("<IBBHQQ", data, s["off"] + i * 24)
            end = data.index(b"\0", strs["off"] + name)
            syms[data[strs["off"] + name:end].decode()] = value
    return syms


def main():
    source, linked, page, out = map(Path, sys.argv[1:])
    img = bytearray(source.read_bytes())
    if hashlib.sha256(img).hexdigest() != BASE_HASH:
        die("This build needs the exact original AnyPad Fix23.")
    obj = linked.read_bytes()
    sections = read_elf_sections(obj)
    syms = read_symbols(obj, sections)
    regions = {
        '.fxlo': (0x1e80, 0x30e0),
        '.fxlo2': (0x30f0, 0x47d0),
        '.fxlo3': (0x47d0, 0x4d43),
        '.fxlo4': (0x14e26, 0x1504a),
        '.fxlo5': (0x10e80, 0x1151b),
        '.fxlo7': (0x155c0, 0x15970),
        '.fxlo6': (0x163e0, 0x171d0),
        '.fxlo8': (0x1b500, 0x1b9b0),
        '.fxlo9': (0x1bd00, 0x1c130),
        '.fxloa': (0x1f170, 0x1f510),
        '.fx': (0x1f620, 0x24000),
    }
    sec = {s['name']:s for s in sections}
    extra = sec.keys() - regions.keys() - {'','.fx2','.fxro','.fxbss','.symtab','.strtab','.shstrtab'}
    if extra:
        die(f"Unexpected sections {extra}")

    def data(s):
        return obj[s['off']:s['off'] + s['size']]

    for name, (lo, hi) in regions.items():
        s = sec[name]
        if s['addr'] != lo or not 0 < s['size'] <= hi-lo:
            die(f"Invalid layout for {name}")
        print(name, hex(lo), s['size'], "free", hi-lo-s['size'])
        img[lo+0x4000:hi+0x4000] = data(s).ljust(hi-lo,b'\xCC')
    size = 0x1f620 + sec['.fx']['size']
    struct.pack_into('<QQ',img,0x60,size,size)

    def target(sym):
        addr = syms[sym]
        if any(lo <= addr < lo+sec[k]['size'] for k,(lo,hi) in regions.items()):
            return addr
        if '.fx2' in sec:
            s2 = sec['.fx2']
            if s2['addr'] <= addr < s2['addr'] + s2['size']:
                return addr
        die(f"{sym} is outside code")

    def retarget(va, prefix, dest):
        prefix = bytes.fromhex(prefix)
        i = va+0x4000
        if img[i:i+len(prefix)] != prefix:
            die(f"Unexpected instruction at {va:x}")
        struct.pack_into('<i',img,i+len(prefix),dest-(va+len(prefix)+4))

    for op, hooks in {
        'e9': {0x1e70:'fx_generic_setup',0x30e0:'fx_generic_parse',
               0x14e20:'fx_log_read',0x162d0:'fx_on_state',0x16317:'fx_web_poll'},
        '67 e8': {0xbfbd:'fx_scan_enable',0x6d17:'fx_le_poll',
                 0x12bc:'fx_ds4_seal',0x1331:'fx_ds4_seal',0xcec1:'fx_le_send_cmd',
                 0x70c6:'fx_le_meta',0x14c1c:'fx_bind',0x162ea:'fx_vpad_remove',
                 0x15db7:'fx_web_poll',0x161e1:'fx_close',
                 0x105b2:'fx_host_pad_get',0x6644:'fx_profile_find',0xecdb:'fx_profile_find',
                 0xa613:'fx_cod_is_gamepad'},
        '0f 85': {0x19545:'fx_kernel_init_14xx'},
        'e8': {0x127a0:'fx_pump_sleep',0x626d:'fx_pump',0x14b8e:'fx_log_open',
               0x14a63:'fx_log_close',0x14d4c:'fx_log_close',0x11fff:'fx_use_fn',
               0x12567:'fx_cmd_ioctl',0xf770:'fx_route_stub'}
    }.items():
        for va,sym in hooks.items():
            retarget(va,op,target(sym))
    # notify's `call *memset(%rip)` (6 bytes) becomes a call to the stub that also changes its text
    if img[0x1805a:0x18060] != bytes.fromhex('ff15f07a0100'):
        die("Unexpected instruction at 1405a")
    img[0x1805a:0x1805c] = bytes.fromhex('67e8')
    retarget(0x1405a, '67 e8', target('fx_notice_stub'))
    # log_line's `call *fflush(%rip)` as well: the file is written at a calm moment
    if img[0x4255:0x425b] != bytes.fromhex('ff15edb80200'):
        die("Unexpected instruction at 255")
    img[0x4255:0x4257] = bytes.fromhex('67e8')
    retarget(0x255, '67 e8', target('fx_log_flush'))
    # hci_usb_open's `call *open(%rip)`: allow an external USB Bluetooth dongle before /dev/ugen0.2
    if img[0x15e6f:0x15e75] != bytes.fromhex('ff156b9d0100'):
        die("Unexpected instruction at 11e6f")
    img[0x15e6f:0x15e71] = bytes.fromhex('67e8')
    retarget(0x11e6f, '67 e8', target('fx_bt_open'))
    # api_state's `je 107d8` when g_host == NULL: still inspect slots 0..3 for USB/2.4G pads
    if img[0x1451c:0x14522] != bytes.fromhex('0f84b6020000'):
        die("Unexpected instruction at 1051c")
    img[0x1451c:0x14522] = b'\x90' * 6
    # main's end: Bluetooth closes first (it still serves the page), then the page's server
    retarget(0x161da, '48 8b 3d', 0x99038)
    retarget(0x161e7, '48 8b 3d', 0x99118)
    retarget(0x161ee, '67 e8', 0xfcf0)
    # the web server's queue: a browser opens six connections at once, more than the 4 that listen() had
    # room for; one that finds no room asks again only a second later
    if img[0x131d9:0x131de] != bytes.fromhex('be04000000'):
        die("Unexpected instruction at f1d9")
    img[0x131da] = 16
    for code, sym in [(13,'fx_hci_none'),(14,'fx_hci_cc'),(15,'fx_hci_cs'),
                      (18,'fx_hci_none'),(20,'fx_hci_none')]:
        struct.pack_into('<i',img,0x34888+4*(code-1),target(sym)-0x30888)
    for index,sym in [(0,'fx_op_cmd'),(1,'fx_op_acl_send'),(3,'fx_op_next_event'),(4,'fx_op_next_acl'),
                      (5,'fx_op_close')]:
        off = 0x2d3b8+index*24
        if struct.unpack_from('<QQ',img,off) != (0x2b1f8+index*8,8):
            die("USB table error")
        struct.pack_into('<q',img,off+16,target(sym))
    for pos in [0x337a5,0x60b6f]:
        old = b'0.7.4-controle-fix23'
        if img[pos:pos+len(old)+1] != old+b'\0':
            die("Version marker error")
        img[pos:pos+len(old)] = b'v3'.ljust(len(old), b'\0')

    bss, ro = sec['.fxbss'], sec['.fxro']
    if (bss['type'] != 8 or bss['addr'] != 0x99a80 or
        ro['addr'] < bss['addr'] + bss['size'] or ro['addr'] % 0x4000):
        die("Invalid constants / globals")
    html = page.read_bytes()
    gz = gzip.compress(html,9,mtime=0)
    html_va = (ro['addr'] + ro['size'] + 15) & ~15
    typ = b'text/html; charset=utf-8\r\nContent-Encoding: gzip\0'
    retarget(0xf7ae,"48 8d 0d",html_va)
    retarget(0xf7be,"48 8d 15",html_va+len(gz))
    struct.pack_into('<I',img,0x3817c,len(gz))
    # The section metadata for Fix23 follows PT_LOAD 2. Keep relative alignments.
    tail_start = 0xb1dbc
    tail = img[tail_start:]
    shoff, = struct.unpack_from('<Q',img,0x28)
    del img[0x6805c:]
    img.extend(bytes(0x4000+ro['addr']-len(img)))
    img.extend(data(ro))
    img.extend(bytes(0x4000+html_va-len(img)))
    img.extend(gz+typ)
    span = len(img)-0x68000
    struct.pack_into('<QQ',img,0xd0,span,span)
    if '.fx2' in sec and sec['.fx2']['size'] > 0:
        s2 = sec['.fx2']
        if s2['addr'] != 0x280000 or not 0 < s2['size'] <= 0x20000:
            die("Invalid layout for .fx2")
        if 0x64000 + span > s2['addr']:
            die("LOAD 2 overlaps .fx2")
        print('.fx2', hex(s2['addr']), s2['size'], "free", 0x20000 - s2['size'])
        fx2_off = (len(img) + 0x3fff) & ~0x3fff
        img.extend(bytes(fx2_off - len(img)))
        img.extend(data(s2))
        if img[0x120:0x158] != bytes(56):
            die("No room for PT_LOAD 3 header")
        # Move PT_DYNAMIC (ph[3] @ 0xe8) to ph[4] @ 0x120 and insert PT_LOAD 3 (RX) at ph[3]
        img[0x120:0x158] = img[0xe8:0x120]
        struct.pack_into('<IIQQQQQQ', img, 0xe8,
                         1, 5, fx2_off, s2['addr'], s2['addr'], s2['size'], s2['size'], 0x4000)
        struct.pack_into('<H', img, 0x38, 5)
    img.extend(bytes((tail_start-len(img))%16))
    delta = len(img)-tail_start
    img.extend(tail)
    struct.pack_into('<Q',img,0x28,shoff+delta)
    for i in range(20):
        at = shoff+delta+64*i+24
        prev, = struct.unpack_from('<Q',img,at)
        if prev>=tail_start:
            struct.pack_into('<Q',img,at,prev+delta)
    out.write_bytes(img)
    print("Built",out,len(img),hashlib.sha256(img).hexdigest())

if __name__ == "__main__":
    main()

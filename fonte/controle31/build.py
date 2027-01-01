#!/usr/bin/env python3
"""Compila a extensão de controles e empacota sobre o arquivo 3.0.1 do autor."""
# SPDX-License-Identifier: GPL-3.0-or-later
from __future__ import annotations
import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import shlex
from struct import pack, pack_into, unpack_from
import subprocess
import sys
from translations import catalogue
from offline import export

BASE = Path('../base/AnyPad-PS5-3.0.1.elf')
BASE_HASH = 'f2fd6fb978c0f5b01af53baaa32d51a6718964e53486390208aaf982d41b6cfd'
OUT = Path('build')
VERSION = 'v4'
IMAGE = OUT / f'AnyPad-PS5-{VERSION}.elf'
PH = 64
PH_SIZE = 56
TAIL = 0x242c8c
GX = 0x22b480
RX = 0x280000
RX_OFFSET = 0x23c000
RX_SIZE = 0x6c7d
PAGE = 0x4000
# O programa do overlay viaja dentro do ELF, num lugar de tamanho fixo.
OVERLAY = Path('../overlay/AnyPad-Overlay.elf')
OVERLAY_AT = 0x146880
OVERLAY_SIZE = 935504
OVERLAY_HASH = '02ccfcfbb4819392198ed28ef46ae6c9c22d23faca8c3954944c778f496b102d'
MIME = b'text/html; charset=utf-8\r\nContent-Encoding: gzip\0'
FLAGS = """-std=c11 -O2 -fPIE -fvisibility=hidden -fcf-protection=none
    -fno-stack-clash-protection -U_FORTIFY_SOURCE -ffreestanding -fno-builtin
    -fno-stack-protector -fno-asynchronous-unwind-tables -fno-strict-aliasing
    -mno-red-zone -fno-jump-tables -ffunction-sections -fdata-sections
    -fno-math-errno -Wall -Wextra -Werror -Wno-unused-parameter"""

# (VA da chamada original, instrução, destino anterior, função nova).
# Somente pontos do fluxo de controles e do painel. Cada destino é conferido.
CALLS = [
    (0x1e70,'e9',0x2644,'ap_setup'),
    (0x284f6d,'e8',0x2644,'ap_setup'),
    (0x30e0,'e9',0x30f0,'ap_parse'),
    (0x285979,'e8',0x30f0,'ap_parse'),
    (0x2858a8,'e8',0x28397b,'ap_usb4'),
    (0x285890,'e8',0x2837f9,'ap_usb3'),
    (0x2856e7,'e8',0x283b39,'ap_usb_switch'),
    (0x285739,'e8',0x2840c3,'ap_usb_steam'),
    (0x285769,'e8',0x284a3a,'ap_usb_init'),
    (0x286019,'e8',0x284a3a,'ap_usb_init'),
    (0x1629e,'67 e8',0x147a0,'ap_add_bt'),
    (0x2847e6,'e8',0x147a0,'ap_add_usb'),
    (0x22c5a,'e9',0x15540,'ap_remove'),
    (0x281703,'e8',0x15070,'ap_quiet'),
    (0x281b71,'e8',0x1f848,'ap_prec'),
    (0x281ba3,'e8',0x1faed,'ap_mute'),
    (0x281c03,'e8',0x1fcea,'ap_tp'),
    (0x2072a,'e8',0x1fcea,'ap_tp'),
    (0x281c6d,'e8',0x205cb,'ap_out'),
    (0x2077c,'e8',0x206d5,'ap_tick'),
    (0x2304b,'e9',0x1641c,'ap_route'),
    (0x286c3b,'e8',0x282e65,'ap_usb_match'),
    (0x286c5e,'e8',0x285012,'ap_usb_open'),
    (0x2850d1,'e8',0x284e40,'ap_usb_hid'),
    (0x28550d,'e8',0x284389,'ap_usb_first'),
    (0x285f5a,'e8',0x284389,'ap_usb_next'),
    (0x286044,'e8',0x284389,'ap_usb_next'),
    (0x285993,'e9',0x28561e,'ap_usb_push'),
    (0x285f23,'e8',0x285ca4,'ap_usb_fault'),
    (0x285efe,'e8',0x285670,'ap_usb_report'),
    (0x285fe0,'e8',0x284907,'ap_usb_gone'),
    (0x28471d,'e8',0x2845ea,'ap_usb_slot'),
    (0x28609a,'e9',0x2855d0,'ap_usb_scan'),
    (0x3cbd,'e8',0xf0,'ap_system_line'),
    (0x6d17,'67 e8',0x1b500,'ap_search'),
    (0x132c2,'67 e8',0x11570,'ap_event'),
    (0x62db,'67 e8',0xdd80,'ap_le_step'),
    (0x229fd,'e8',0x280263,'ap_silence'),
    (0x8008,'e8',0x4e00,'ap_link_again'),
    (0xc6bf,'e8',0x4e00,'ap_le_again'),
    (0x485f,'e9',0xbfe0,'ap_le_meta'),
    (0x8455,'67 e8',0xccd0,'ap_le_frame'),
    (0x6644,'67 e8',0x286697,'ap_profile_find'),
    (0xecdb,'67 e8',0x286697,'ap_profile_find'),
    (0x6b88,'e8',0x6020,'ap_bt_init'),
    (0x472e,'e8',0x20e70,'ap_bt_stop'),
    (0x473f,'e8',0x20e70,'ap_bt_stop'),
    (0x111e9,'e8',0x20e70,'ap_bt_stop'),
    (0x111f6,'e8',0x20e70,'ap_bt_stop'),
    (0x21383,'e8',0x20e70,'ap_bt_stop'),
    (0x213af,'e8',0x20e70,'ap_bt_stop'),
    (0x2817fc,'e8',0x20e70,'ap_bt_stop'),
    (0x281821,'e8',0x20e70,'ap_bt_stop'),
    (0x12822,'e8',0x13400,'ap_bt_start'),
    (0x20f4f,'e8',0x13400,'ap_bt_start'),
    (0x28236a,'e8',0x281d75,'ap_profile_switch'),
    (0x281fc2,'e8',0x20e10,'ap_switch_bt_state'),
    (0x280409,'e8',0x21d8f,'ap_bt_idle_ok'),
    (0x2805bb,'e8',0x2249c,'ap_bt_stats'),
    (0x15819,'e8',0x155e0,'ap_bt_wait'),
]
POINTERS = {0x2ab18:(0x10e0,'ap_bt4'),0x2ab58:(0x1340,'ap_bt5'),
            0x2abd8:(0x18b0,'ap_bt_switch'),0x2b218:(0x21d09,'ap_data')}


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def gz(data):
    result=io.BytesIO()
    with gzip.GzipFile(fileobj=result,mode='wb',compresslevel=9,mtime=0) as f:
        f.write(data)
    packed=result.getvalue()
    check(len(packed)<65000, 'recurso grande demais para a resposta HTTP')
    check(gzip.decompress(packed)==data,'gzip inválido')
    return packed


def sections(elf):
    check(elf[:6]==b'\x7fELF\x02\x01','objeto não é ELF64 little-endian')
    off,=unpack_from('<Q',elf,40)
    size,count,names=unpack_from('<HHH',elf,58)
    check(size==64 and off+size*count<=len(elf),'cabeçalhos de seção')
    table=unpack_from('<Q',elf,off+size*names+24)[0]
    for i in range(count):
        pos=off+size*i
        idx,kind,flags,va,at,n=unpack_from('<IIQQQQ',elf,pos)
        name=elf[table+idx:elf.index(0,table+idx)].decode('ascii')
        yield name, (kind,flags,va,at,n)


def run(*cmd, capture=False):
    return subprocess.run(list(map(str,cmd)),check=True,
                          stdout=subprocess.PIPE if capture else None,text=True).stdout


def compile_module(cc):
    objs=[]
    for f in sorted(Path('src').glob('*.c')):
        obj=OUT/(f.stem+'.o')
        run(cc,*shlex.split(FLAGS),'-c',f,'-o',obj)
        objs.append(obj)
    obj=OUT/'assets.o'
    run(cc,'-c','assets.S','-o',obj)
    mod=OUT/'modulo.elf'
    run('ld','-static','--no-undefined','--build-id=none','-T','module.ld',
        *objs,obj,'-o',mod)
    symbols={}
    for line in run('nm','-n',mod,capture=True).splitlines():
        addr,tag,name=line.split()
        if tag in 'TBRAtbr':
            symbols[name]=int(addr,16)
    (OUT/'simbolos.json').write_text(json.dumps(symbols,indent=2,sort_keys=True)+'\n')
    hdr='\n'.join(f'#define VA_{k} 0x{v:x}u' for k,v in symbols.items()
                  if k.isidentifier() and (k.startswith('ap_') or k=='profiles'))
    (OUT/'simbolos.h').write_text(hdr+'\n')
    return mod.read_bytes(),symbols


def branch(va,op,dest):
    op=bytes.fromhex(op)
    return op+pack('<i',dest-(va+len(op)+4))


def rewrite(img,off,old,new):
    check(len(old)==len(new) and img[off:off+len(old)]==old,
          f'divergência em 0x{off:x}, esperava {old.hex()}, li {img[off:off+len(old)].hex()}')
    img[off:off+len(old)]=new


def extend(buf, length):
    check(length>=len(buf),'sobreposição inesperada')
    buf.extend(bytes(length-len(buf)))


def aligned(n, a):
    return (n+a-1)//a*a


def fit_overlay(elf, room):
    """Estica o overlay até o tamanho do antigo. A folga fica antes da tabela de seções, e a tabela
    continua no fim: quem carrega o arquivo calcula o tamanho dele por ela."""
    check(elf[:6]==b'\x7fELF\x02\x01','o overlay não é ELF64 little-endian')
    off,=unpack_from('<Q',elf,40)
    size,count=unpack_from('<HH',elf,58)
    check(size==64 and off+size*count==len(elf),'a tabela de seções do overlay não está no fim')
    at=room-size*count
    check(at>=off and at%8==0,f'o overlay não cabe: {len(elf)} bytes, o lugar tem {room}')
    result=bytearray(elf[:off])+bytes(at-off)+elf[off:]
    pack_into('<Q',result,40,at)
    return bytes(result)


def overlay_matches_sources():
    folder=OVERLAY.parent
    lines=OVERLAY.with_suffix('.sha256').read_text().splitlines()
    return bool(lines) and all(digest((folder/name).read_bytes())==want
                               for want,name in (line.split('  ',1) for line in lines))


def put_overlay(img, elf):
    end=OVERLAY_AT+OVERLAY_SIZE
    check(digest(img[OVERLAY_AT:end])==OVERLAY_HASH,'o overlay da base não é o esperado')
    img[OVERLAY_AT:end]=fit_overlay(elf,OVERLAY_SIZE)


def assemble(base, module, symbols, html):
    img=bytearray(base)
    check(overlay_matches_sources(),'o overlay compilado não é o destas fontes; rode ../overlay/build.sh')
    put_overlay(img,OVERLAY.read_bytes())
    sec=dict(sections(module))
    for name,(kind,flags,_,_,n) in sec.items():
        check(not (kind in (4,9) and n),'relocações no novo módulo')
        if n and flags&2:
            check(name in ('.apcode','.apconst','.apstate'),'seção inesperada '+name)
    _,_,code,_,codesize=sec['.apcode']
    _,_,state,_,state_size=sec['.apstate']
    check(code==0x288000 and state==0x240000,'posições do módulo')
    check(state+state_size<=RX,'fim do estado')
    check(len(base)==0x24b180,'tamanho da base')

    def target(name):
        addr=symbols[name]
        check(code<=addr<code+codesize,'destino inválido '+name)
        return addr

    for va,op,old,name in CALLS:
        off=va+PAGE if va<RX else va-RX+RX_OFFSET
        rewrite(img,off,branch(va,op,old),branch(va,op,target(name)))
    rewrite(img,0x15415+PAGE,bytes.fromhex('ff1565690100'),
            branch(0x15415,'67 e8',target('ap_insert')))
    matched=set()
    rel=dict(sections(base))['.rela.dyn']
    for off in range(rel[3],rel[3]+rel[4],24):
        va,tag,old=unpack_from('<QQq',img,off)
        if va in POINTERS:
            original,name=POINTERS[va]
            check(tag==8 and old==original and va not in matched,'tabela Bluetooth')
            pack_into('<q',img,off+16,target(name))
            matched.add(va)
    check(matched==set(POINTERS),'faltou atualização Bluetooth')
    for off in (0x337a5,0x60b6f):
        rewrite(img,off,b'3.0.1\0',(VERSION.encode()+b'\0').ljust(6,b'\0'))

    # Manter as VAs e o alinhamento dos segmentos da 3.0.1.
    old_size=54020
    check(img[GX+old_size:GX+old_size+len(MIME)]==MIME,'identificação da página')
    check(img[0xf7ae+PAGE:0xf7ae+PAGE+7]==branch(0xf7ae,'48 8d 0d',GX-PAGE),
          'endereço da página')
    rewrite(img,0xf7be+PAGE,branch(0xf7be,'48 8d 15',GX+old_size-PAGE),
            branch(0xf7be,'48 8d 15',GX+len(html)-PAGE))
    rewrite(img,0x3817c,pack('<I',old_size),pack('<I',len(html)))
    result=img[:GX]+html+MIME
    extend(result,state+state_size+PAGE)
    size2=len(result)-0x68000
    pack_into('<QQ',result,PH+PH_SIZE*2+32,size2,size2)
    offset=aligned(len(result),PAGE)
    extend(result,offset)
    result.extend(img[RX_OFFSET:RX_OFFSET+RX_SIZE])
    for name in ('.apcode','.apconst'):
        _,_,va,at,n=sec[name]
        extend(result,offset+va-RX)
        result.extend(module[at:at+n])
    size3=len(result)-offset
    pack_into('<Q',result,PH+PH_SIZE*3+8,offset)
    pack_into('<QQ',result,PH+PH_SIZE*3+32,size3,size3)
    tail=aligned(len(result)-(TAIL%16),16)+TAIL%16
    extend(result,tail)
    result.extend(img[TAIL:])
    delta=tail-TAIL
    old_shoff=unpack_from('<Q',img,40)[0]
    shoff=old_shoff+delta
    pack_into('<Q',result,40,shoff)
    nsec=unpack_from('<H',img,60)[0]
    for i in range(nsec):
        field=shoff+i*64+24
        pos=unpack_from('<Q',result,field)[0]
        if pos>=TAIL:
            pack_into('<Q',result,field,pos+delta)

    # Verificações finais independentes do nome de saída.
    check(list(dict(sections(result)))==list(dict(sections(base))),'índice de seções')
    end=0
    for i in range(4):
        tag,flags,off,va,_,fs,ms,align=unpack_from('<II6Q',result,PH+i*PH_SIZE)
        check(tag==1 and fs==ms and off+fs<=len(result),'tamanho de segmento')
        check(flags==(7,6,6,5)[i] and align==PAGE and va%align==off%align==0,
              'alinhamento ou permissões')
        check(va>=end,'sobreposição de segmentos')
        end=aligned(va+ms,PAGE)
    check(end<=0x300000,'a imagem excede o limite do módulo')
    check(gzip.decompress(result[GX:GX+len(html)])==Path('web/index.html').read_bytes(),
          'conteúdo da página final')
    return result


def main():
    os.chdir(Path(__file__).resolve().parent)
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc',default=os.environ.get('CC','gcc-14'))
    args=parser.parse_args()
    base=BASE.read_bytes()
    check(digest(base)==BASE_HASH,'o arquivo de referência 3.0.1 não confere')
    OUT.mkdir(exist_ok=True)
    (OUT/'perfis-text.js').write_bytes(catalogue())
    (OUT/'perfis-text.js.gz').write_bytes(gz((OUT/'perfis-text.js').read_bytes()))
    for name in ('perfis.js','perfis.css'):
        (OUT/(name+'.gz')).write_bytes(gz((Path('web')/name).read_bytes()))
    html=gz(Path('web/index.html').read_bytes())
    export(base,OUT)
    mod,symbols=compile_module(args.cc)
    image=assemble(base,mod,symbols,html)
    tmp=IMAGE.with_suffix('.tmp')
    tmp.write_bytes(image)
    tmp.replace(IMAGE)
    print(f'{IMAGE}   {len(image)} bytes   SHA-256 {digest(image)}')


if __name__=='__main__':
    try:
        main()
    except (OSError,subprocess.CalledProcessError,ValueError) as e:
        sys.exit(f'Build interrompido. {e}')

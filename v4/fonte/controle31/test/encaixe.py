#!/usr/bin/env python3
"""O overlay novo entra no lugar do antigo dentro do ELF: mesmo tamanho, mesmo conteúdo, nada em volta muda."""
# SPDX-License-Identifier: GPL-3.0-or-later
import os
import sys
from pathlib import Path
from struct import pack_into, unpack_from

os.chdir(Path(__file__).resolve().parent.parent)
sys.path.insert(0, '.')
import build

falhas = 0


def confere(ok, o_que):
    global falhas
    if not ok:
        falhas += 1
        print('FALHOU:', o_que)


def recusa(f, *args):
    try:
        f(*args)
    except ValueError:
        return True
    return False


def conteudo(elf):
    """nome, tipo, marcas, endereço e bytes de cada seção"""
    r = []
    for nome, (tipo, marcas, va, at, n) in build.sections(elf):
        r.append((nome, tipo, marcas, va, b'' if tipo == 8 else elf[at:at + n]))
    return r


novo = Path('../overlay/AnyPad-Overlay.elf').read_bytes()
base = build.BASE.read_bytes()
espaco = build.OVERLAY_SIZE

justo = build.fit_overlay(novo, espaco)
confere(len(justo) == espaco, 'ocupa exatamente o espaço')
confere(conteudo(justo) == conteudo(novo), 'as seções são as mesmas, byte a byte')
tabela, = unpack_from('<Q', justo, 40)
quantas, = unpack_from('<H', justo, 60)
confere(tabela + quantas * 64 == espaco, 'a tabela de seções fecha o arquivo: nada sobra depois dela')
confere(tabela % 8 == 0, 'a tabela está alinhada')
confere(justo[:40] == novo[:40] and justo[48:len(novo) - quantas * 64] == novo[48:len(novo) - quantas * 64],
        'fora o endereço da tabela, o começo é idêntico')
confere(build.fit_overlay(justo, espaco) == justo, 'encaixar de novo não muda nada')
confere(recusa(build.fit_overlay, novo, len(novo) - 8), 'maior que o espaço: recusa')
confere(recusa(build.fit_overlay, b'nada' + novo[4:], espaco), 'não é ELF: recusa')
confere(recusa(build.fit_overlay, novo + bytes(8), espaco), 'sobra coisa depois da tabela: recusa')

# dentro do arquivo inteiro: só o lugar do overlay muda
img = bytearray(base)
build.put_overlay(img, novo)
a, b = build.OVERLAY_AT, build.OVERLAY_AT + espaco
confere(len(img) == len(base) and img[:a] == base[:a] and img[b:] == base[b:], 'nada em volta muda')
confere(img[a:b] == justo, 'e no lugar está o novo')
torto = bytearray(base)
torto[a + 5000] ^= 1
confere(recusa(build.put_overlay, torto, novo), 'se o que está lá não é o overlay original: recusa')

# o binário guardado é o destas fontes
confere(build.overlay_matches_sources(), 'AnyPad-Overlay.elf corresponde às fontes (rode fonte/overlay/build.sh)')

# o nome da versão no ELF montado: um texto mais curto que "3.0.1" ocupa o mesmo lugar
if build.IMAGE.exists():
    pronto = build.IMAGE.read_bytes()
    confere(build.IMAGE.name == 'AnyPad-PS5-v4.elf', 'nome do arquivo')
    confere(pronto.count(b'anypad-version v4\0') == 1, 'marca da versão')
    confere(pronto[0x337a5:0x337ab] == b'v4\0\0\0\0', 'versão do registro, do aviso na tela e da página')
    confere(b'3.0.1\0' not in pronto, 'sobrou o nome da base')
else:
    confere(False, 'falta montar o ELF: python3 build.py')

print('encaixe:', 'ok' if not falhas else f'{falhas} falha(s)')
sys.exit(falhas != 0)

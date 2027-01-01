#!/usr/bin/env python3
"""Verificação independente de uma leitura DualSense no Linux, sem enviar dados."""
from collections import Counter
from pathlib import Path
from statistics import mean, median
from struct import unpack_from
import argparse
import zlib


def frames(path):
    with path.open('rb') as stream:
        while header := stream.read(10):
            if len(header) != 10:
                raise ValueError('cabeçalho incompleto')
            t, n = unpack_from('<QH', header)
            r = stream.read(n)
            if n != 78 or len(r) != n or r[0] != 0x31:
                raise ValueError('esperado relatório completo Bluetooth 0x31')
            yield t, r


def stats(path, window):
    gyro = [[], [], []]
    grav = [[], [], []]
    clock = []
    keys = Counter()
    starts = []
    last = start = None
    pkt = failures = seen = 0
    max_step = 0
    for t, r in frames(path):
        if start is None:
            start = t
        if last is not None and t < last:
            raise ValueError('instantes fora de ordem')
        if last is not None:
            max_step = max(max_step, t-last)
        last = t
        pkt += 1
        if zlib.crc32(b'\xa1' + r[:-4]) != int.from_bytes(r[-4:], 'little'):
            failures += 1
            continue
        tick, = unpack_from('<I', r, 29)
        if starts:
            clock.append(((tick-starts[-1]) & 0xffffffff)/3)
        starts.append(tick)
        keys[r[9:12].hex()] += 1
        if t/1000000 < window[0] or t/1000000 >= window[1]:
            continue
        seen += 1
        sensor = unpack_from('<6h', r, 17)
        for i in range(3):
            gyro[i].append(sensor[i]*2000/32768)
            grav[i].append(sensor[3+i]/8192)
    if not seen:
        raise ValueError('nenhum quadro válido no intervalo selecionado')
    print('%s quadros, %s falhas de CRC, %.3f s, %.2f Hz' %
          (pkt, failures, (last-start)/1e6, (pkt-1)*1e6/max(last-start, 1)))
    if clock:
        print('Mediana dos passos do sensor %.1f µs. Maior intervalo no PC %d µs.' %
              (median(clock), max_step))
    print('Grupos de botões mais frequentes', keys.most_common(12))
    for name, series in [('giro °/s', gyro), ('aceleração g', grav)]:
        print(name, 'mín./média/máx. em', seen, 'amostras')
        for axis, values in zip('XYZ', series):
            print('   %s  %9.4f  %9.4f  %9.4f' % (axis, min(values), mean(values), max(values)))
    return failures


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('arquivo', type=Path)
    p.add_argument('--janela', nargs=2, type=float, default=[0, float('inf')],
                   metavar=('inicio_s', 'fim_s'))
    args = p.parse_args()
    raise SystemExit(int(stats(args.arquivo, args.janela) != 0))

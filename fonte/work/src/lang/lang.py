#!/usr/bin/env python3
"""AnyPad's languages. The texts stand in Portuguese in index.html: in the markup, and in the
script inside L("..."). pt-BR.txt lists them, one a line: number|text. Every other xx.txt has the
same numbers with that language's text. Lines nN are the PS5's own on-screen notices (inject.c).

  python3 -I lang.py index.html            check every language against the page
  python3 -I lang.py index.html --new      print the page's texts that pt-BR.txt has not
  python3 -I lang.py index.html OUT        ... and write OUT/xx.js, OUT/lang.bin, OUT/lang.h
"""
import gzip, os, re, sys
from html.parser import HTMLParser

HERE = os.path.dirname(os.path.abspath(__file__))
# the PS5's system languages; Portuguese is the page itself
LANGS = ('pt-BR pt-PT en es es-419 fr de it nl ru uk pl cs hu ro el tr ar sv da no fi ja ko '
         'zh-CN zh-TW th vi id').split()
SAME = re.compile(r'AnyPad|PS5|DualSense|Language|\bPS\b|\bL[123]\b|\bR[123]\b|\bHz\b|\bms\b|\bs\b')
FONT = set(map(chr, range(0x20, 0x7f))) | set(map(chr, range(0xa0, 0x100))) | set('\u2013\u2014\u2026')


def neutral(t):
    return not re.search(r'[^\W\d_]', SAME.sub('', t))


class Body(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.out, self.skip, self.on = [], 0, False

    def handle_starttag(self, tag, attrs):
        if tag == 'body':
            self.on = True
        if tag in ('script', 'style'):
            self.skip += 1
        for k, v in attrs:
            if k in ('title', 'placeholder', 'alt'):
                raise SystemExit('attribute not translated: %s=%s' % (k, v))
            if k == 'aria-label' and self.on:
                self.out.append(v)

    def handle_endtag(self, tag):
        if tag in ('script', 'style'):
            self.skip -= 1

    def handle_data(self, d):
        if self.on and not self.skip and d.strip():
            self.out.append(d.strip())


def js_tokens(js):
    i, n, prev = 0, len(js), ''
    while i < n:
        c = js[i]
        if c.isspace():
            i += 1
            continue
        if js.startswith('//', i):
            i = js.find('\n', i) % (n + 1)
            continue
        if js.startswith('/*', i):
            i = js.index('*/', i) + 2
            continue
        if c in '"\'`':
            j = i + 1
            while js[j] != c:
                j += 2 if js[j] == '\\' else 1
            prev = 's'
            yield 's', js[i + 1:j]
            i = j + 1
            continue
        if c == '/' and (prev in ('', '(', ',', '=', ':', '[', '!', '&', '|', '?', '{', '}', ';', '>', '+') or prev == 'return'):
            j, inside = i + 1, False
            while js[j] != '/' or inside:
                if js[j] == '\\':
                    j += 1
                elif js[j] == '[':
                    inside = True
                elif js[j] == ']':
                    inside = False
                j += 1
            prev = 'r'
            yield 'r', js[i:j]
            i = j + 1
            continue
        m = re.compile(r'[\w$]+|===|!==|==|!=|=>|[^\s]').match(js, i)
        prev = m.group(0)
        yield 'w', prev
        i = m.end()


def js_texts(js):
    tk = list(js_tokens(js))
    for i, (k, v) in enumerate(tk[:-1]):
        if (k, v) != ('w', 'L') or tk[i + 1] != ('w', '(') or (i and tk[i - 1][1] in ('.', 'function')):
            continue
        depth, j = 1, i + 2
        while depth and not (depth == 1 and tk[j] == ('w', ',')):
            if tk[j][0] == 'w' and tk[j][1] in '([{':
                depth += 1
            elif tk[j][0] == 'w' and tk[j][1] in ')]}':
                depth -= 1
            elif tk[j][0] == 's' and depth == 1 and tk[j - 1][1] not in ('===', '==', '!==') and tk[j + 1][1] not in ('===', '=='):
                if '\\' in tk[j][1]:
                    raise SystemExit('escape in a text: ' + tk[j][1])
                yield tk[j][1]
            j += 1


def page_texts(page):
    html = open(page, encoding='utf-8').read()
    b = Body()
    b.feed(html)
    out = []
    js = html[html.rindex('<script>') + 8:html.rindex('</script>')]
    for t in [x for s in b.out for x in s.split(' \u00b7 ')] + list(js_texts(js)):
        if not neutral(t) and t not in out:
            if '\n' in t or t != t.strip():
                raise SystemExit('text with a line break or a space at its end: %r' % t)
            out.append(t)
    return out


def read(code):
    out = {}
    for no, line in enumerate(open(os.path.join(HERE, code + '.txt'), encoding='utf-8'), 1):
        line = line.rstrip('\n')
        if not line or line[0] == '#':
            continue
        k, _, t = line.partition('|')
        if not re.fullmatch(r'n?\d+', k) or k in out or not t or t != t.strip():
            raise SystemExit('%s.txt:%d: bad line: %s' % (code, no, line))
        out[k] = t
    return out


def key(t):                                     # as L() in index.html
    h = 5381
    u = t.encode('utf-16-le')
    for i in range(0, len(u), 2):
        h = ((h ^ (u[i] | u[i + 1] << 8)) * 16777619) & 0xffffffff
    h %= 1679616
    s = ''
    while h or not s:
        s = '0123456789abcdefghijklmnopqrstuvwxyz'[h % 36] + s
        h //= 36
    return s


def variant(base, code):
    """es-419 and pt-PT say most things as their base does: xx.txt has only what differs, and
    lines s|from|to change words in the rest."""
    out, path = {}, os.path.join(HERE, code + '.txt')
    subs, own = [], {}
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if not line or line[0] == '#':
            continue
        if line.startswith('s|'):
            _, a, b = line.split('|')
            subs.append((re.compile(r'(?<!\w)' + re.escape(a) + r'(?!\w)'), b))
        else:
            k, _, t = line.partition('|')
            own[k] = t
    for k, t in base.items():
        for a, b in subs:
            t = a.sub(b, t)
        out[k] = own.pop(k, t)
    if own:
        raise SystemExit('%s: numbers its base has not: %s' % (code, ' '.join(own)))
    return out


def marks(k, t):                               # a notice is a printf format: every % counts, in its order
    return sorted(re.findall(r'\{\d\}', t)), re.findall('%.?', t) if k[0] == 'n' else []


def main():
    page, arg = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else ''
    texts, base = page_texts(page), read('pt-BR')
    lines = {t: k for k, t in base.items() if k[0] != 'n'}
    if arg == '--new':
        n = max([int(k) for k in lines.values()] or [0])
        for t in texts:
            if t not in lines:
                n += 1
                print('%d|%s' % (n, t))
        return
    bad = ['not in pt-BR.txt: ' + t for t in texts if t not in lines]
    bad += ['not on the page: %s|%s' % (k, t) for t, k in lines.items() if t not in texts]
    keys = {}
    for t in texts:
        if keys.setdefault(key(t), t) != t:
            bad.append('same code: %r and %r' % (t, keys[key(t)]))
    all_, files = {'pt-BR': base}, {}
    for code in LANGS[1:]:
        try:
            all_[code] = d = variant(base, code) if code == 'pt-PT' else variant(all_['es'], code) if code == 'es-419' else read(code)
        except FileNotFoundError:
            bad.append('no ' + code + '.txt')
            continue
        for k in base:
            if k not in d:
                bad.append('%s: %s missing: %s' % (code, k, base[k]))
            elif marks(k, d[k]) != marks(k, base[k]):
                bad.append('%s: %s: values differ: %s' % (code, k, d[k]))
        bad += ['%s: %s is not in pt-BR.txt' % (code, k) for k in d if k not in base]
        got = ''.join(d.values())
        w = [(key(base[k]), d[k]) for k in base if k[0] != 'n' and k in d and d[k] != base[k]]
        js = 'APL={' + ','.join('%s:"%s"' % (h if h[0].isalpha() else '"' + h + '"', t.replace('\\', '\\\\').replace('"', '\\"')) for h, t in w) + '}'
        if set(got) - FONT - set('\u201c\u201d\u201e\u25b3\u2713'):
            js += ';APF=1'
        files[code] = js.encode()
    if bad:
        print('\n'.join(bad))
        raise SystemExit('%d problems' % len(bad))
    if not arg:
        print('%d languages, %d texts, %d notices' % (len(all_), len(texts), sum(k[0] == 'n' for k in base)))
        return
    os.makedirs(arg, exist_ok=True)
    blob, notes, rows = b'', b'', []
    for code in LANGS:
        off = ln = 0
        if code in files:
            open(os.path.join(arg, code + '.js'), 'wb').write(files[code])
            z = gzip.compress(files[code], 9, mtime=0)
            off, ln = len(blob), len(z)
            blob += z
        rows.append('    { "%s", %d, %d, %d },' % (code, off, ln, len(notes)))
        d = all_[code]
        for i in range(1, sum(k[0] == 'n' for k in base) + 1):
            notes += d['n%d' % i].replace('\\n', '\n').encode() + b'\0'
    open(os.path.join(arg, 'lang.bin'), 'wb').write(blob)
    open(os.path.join(arg, 'notes.bin'), 'wb').write(notes)
    open(os.path.join(arg, 'lang.h'), 'w').write(
        '/* made by lang.py: code; its file in lang.bin (none: the page itself); its notices in notes.bin */\n'
        '#define LANG_N %d\n#define NOTES_N %d\n'
        'static const struct { char code[7]; uint32_t off; uint16_t len, notes; } k_lang[LANG_N] = {\n%s\n};\n' %
        (len(rows), sum(k[0] == 'n' for k in base), '\n'.join(rows)))
    print('%d languages, %d texts, %d notices: %d bytes of files, %d of notices' % (len(all_), len(texts), sum(k[0] == 'n' for k in base), len(blob), len(notes)))


main()

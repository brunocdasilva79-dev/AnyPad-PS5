"""Empacota o painel para abrir por file:// sem depender da rede ou do console."""
# SPDX-License-Identifier: GPL-3.0-or-later
import base64
from pathlib import Path
import re
import zlib
from translations import LANGUAGES
from build_local import offline_binary


def embed(html,tag,data):
    if html.count(tag)!=1:
        raise ValueError('tag ausente ou duplicada '+tag)
    return html.replace(tag,data)


def languages(base):
    """A tabela do 3.0.1 está ordenada como fonte/work/src/lang/lang.py."""
    offset=0xb2eb0
    result={}
    for code in LANGUAGES[1:]:
        stream=zlib.decompressobj(31)
        header=base[offset:offset+16384]
        js=stream.decompress(header).decode('utf-8')
        if not stream.eof or not js.startswith('APL={') or not js.endswith('}'):
            raise ValueError('idioma da base não reconhecido em '+hex(offset))
        if '</script' in js.lower():
            raise ValueError('fim de marcação em tabela de idioma')
        result[code]=js
        offset+=len(header)-len(stream.unused_data)
    return result


def export(base,out):
    index=Path('web/index.html').read_text(encoding='utf-8')
    css=Path('web/perfis.css').read_text(encoding='utf-8')
    old_lang=languages(base)
    # Aceitar somente o conteúdo já conferido como parte da imagem do autor.
    locales=out/'idiomas'
    locales.mkdir(exist_ok=True)
    for code,content in old_lang.items():
        (locales/(code+'.js')).write_text(content,encoding='utf-8')
    select=';'.join('case "'+key+'":window.'+value+';break' for key,value in old_lang.items())
    boot=r"""if(LANG!=="pt-BR")document.write('<script src="idiomas/'+LANG+'.js"><\/script>')"""
    index=embed(index,boot,'switch(LANG){'+select+'}')
    for asset in [out/'perfis-text.js',Path('web/perfis.js')]:
        js=asset.read_text(encoding='utf-8')
        if asset.name=='perfis.js':
            code=Path('local/simple.js').read_text(encoding='utf-8')
            wasm=offline_binary()
            if wasm:
                live=Path('local/live.js').read_text(encoding='utf-8')
                code+=embed(live,'__WASM__',base64.b64encode(wasm).decode('ascii'))
                code+='const preview=(()=>{try{return localPreview()}catch(e){return simplePreview()}})();'
            else:
                print('Aviso: HTML em modo simples. Recompile o núcleo local com build_local.py.')
                code+='const preview=simplePreview();'
            js=embed(js,'const preview=null; /* LOCAL_ONLY */',code)
        if '</script' in js.lower():
            raise ValueError('marcação HTML em '+str(asset))
        tag='<script src="'+asset.name+'"></script>'
        index=embed(index,tag,'<script>\n'+js+'</script>')
    license=Path('../../visual/OFL.txt').read_text(encoding='utf-8')
    css='/*\n'+license.replace('*/','* /')+'\n*/\n'+css
    index=embed(index,'<link rel="stylesheet" href="perfis.css">','<style>\n'+css+'</style>')
    mime={'.woff':'font/woff','.webp':'image/webp','.jpg':'image/jpeg'}
    paths=sorted(set(re.findall(r'visual/[a-z0-9.-]+',index)))
    for name in paths:
        p=Path('../..')/name
        raw=p.read_bytes()
        if raw not in base:
            raise ValueError('recurso diferente do 3.0.1 '+name)
        uri='data:'+mime[p.suffix]+';base64,'+base64.b64encode(raw).decode('ascii')
        index=index.replace('url('+name+')','url('+uri+')')
    if '<script src=' in index or 'url(visual/' in index or len(paths)!=14:
        raise ValueError('recursos externos no painel local')
    (out/'Teste-local.html').write_text(index,encoding='utf-8')

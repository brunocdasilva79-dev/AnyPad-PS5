"""Catálogo das telas de perfil. Uma chave por linha, sem enviar o nome de nenhum controle."""
from pathlib import Path
import json

LANGUAGES=('pt-BR pt-PT en es es-419 fr de it nl ru uk pl cs hu ro el tr ar sv da no fi ja ko '
           'zh-CN zh-TW th vi id').split()


def catalogue():
    root=Path('web/lang')
    result={}
    base={}
    for lang in ['pt-BR']+sorted(p.stem for p in root.glob('*.txt') if p.stem!='pt-BR'):
        values={}
        for row in (root/f'{lang}.txt').read_text(encoding='utf-8').splitlines():
            if not row or row.startswith('#'):
                continue
            name,sep,value=row.partition('|')
            if not sep or name in values or not name.isidentifier() or not value:
                raise ValueError(f'{lang}: chave inválida, {name!r}')
            values[name]=value
        if not base:
            base=values
            result['ids']=list(values)
        if set(base)!=set(values):
            raise ValueError(f'{lang}: faltam ou sobram {set(base)^set(values)}')
        result[lang]=[values[key] for key in base]
    return ('window.AP31Text='+json.dumps(result,ensure_ascii=False,
            separators=(',',':'))+';\n').encode('utf-8')

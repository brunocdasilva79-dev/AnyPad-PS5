# O desenho do controle

O controle do painel e do overlay sai de um modelo 3D feito para o AnyPad:

- `forma.py`: o contorno e o relevo de cada peça;
- `controle3d.py`: monta o modelo no Blender, com as luzes, e gera uma imagem de cada peça em `final/`;
- `pecas.py` e `exporta.py`: recortam as peças e fazem as imagens do painel e do overlay.

As peças já renderizadas estão em `final/`. Para refazer só as imagens (leva segundos), rode aqui dentro:

```sh
python exporta.py final ../overlay/arte ../work/src/visual ../work/src/index.html
```

Se você mudou o modelo, renderize antes (uns 15 minutos num PC de 4 núcleos):

```sh
python controle3d.py final 1.5 160 corpo pecas
```

Usamos Python 3.13 com `bpy` 5.2 (o Blender como módulo do Python), `numpy`, `scipy` e `Pillow`. Depois,
compile o overlay (`fonte/overlay/build.sh`).

Os caminhos do comando `exporta.py` acima são do código da v3; no código atual eles precisam ser ajustados.

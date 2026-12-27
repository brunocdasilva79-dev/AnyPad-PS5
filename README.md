# AnyPad PS5

Esse é um programa pra jogar no PS5 com o controle do PS4 ou com um controle Bluetooth genérico.
Ele tem um painel que abre no navegador do próprio PS5 ou no celular, onde dá pra testar o controle e
deixar do seu jeito.

Funciona no meu PS5 Slim, firmware 13.60.

> ⚠️ **Atenção com o overlay (o controle ao vivo na tela).** Ele ainda está em teste e eu não recomendo
> usar. Já travou o meu PS5 e deu kernel panic. Às vezes ele também nem aparece no jogo, só dá erro.
> Deixa desligado. Se for tentar mesmo assim, desliga os outros overlays e salva o jogo antes.

## Baixar

A versão mais nova é a [v2](release/AnyPad-PS5-v2.elf), que ainda está em teste. Se você quer a que eu
já testei no PS5, pega a [1.0.3](release/AnyPad-PS5-1.0.3.elf).

Também tem na página de [Releases](https://github.com/brunocdasilva79-dev/AnyPad-PS5/releases) e na
pasta `release/`, junto com as antigas ([1.0.2](release/AnyPad-PS5-1.0.2.elf),
[1.0.1](release/AnyPad-PS5-1.0.1.elf) e [1.0](release/AnyPad-PS5-1.0.elf)) e os
[códigos SHA-256](release/SHA256.txt) pra conferir o arquivo.

## O que mudou na v2

O desenho do controle foi refeito em 3D e ficou bem mais bonito. E chegou o tal overlay, que mostra o
controle se mexendo por cima do jogo (o do aviso ali em cima).

![O controle na tela, por cima do jogo](docs/fotos/overlay-1-no-jogo.jpg)

*Essa imagem é uma montagem em cima do [SuperTuxKart](https://supertuxkart.net), não é foto do PS5.*

| Aba Overlay | Aba Controles |
| --- | --- |
| ![Aba Overlay](docs/fotos/ps5-5-overlay.jpg) | ![Aba Controles](docs/fotos/ps5-1-controles.jpg) |

O resto das novidades está nas [notas da v2](docs/LEIAME-v2.md).

## Como usar

1. Se tiver um AnyPad antigo aberto, fecha ele em **Sistema → Encerrar AnyPad**. Quem vem da 1.0.2
   precisa reiniciar o PS5 uma vez.
2. Manda o arquivo `.elf` pelo seu carregador de ELF.
3. Abre o painel no navegador do PS5 ou do celular, com o endereço do PS5 na sua rede e a porta **8095**.
4. Vai em **Conectar → Novo controle**. No controle do PS4, tira o cabo, segura **SHARE + PS** até a
   luz piscar e toca em **Buscar controle de PS4**.

Depois disso é só jogar. O que você pareou e ajustou fica salvo.

## O que tem no painel

**Controles:** mostra cada controle com nome, bateria e um desenho que acende quando você aperta os
botões. Tem um modo teste, que deixa você mexer à vontade sem afetar o PS5 (pra sair, segura o botão PS
por 2 segundos).

**Precisão:** pra ajustar a mira. Tem perfis prontos e dá pra regular cada analógico separado.

**Overlay:** a parte em teste. Melhor não ligar.

**Conectar:** procurar controle novo e mexer nos ajustes. Também é onde fica a ajuda pro DualSense.

**Sistema:** idioma, tema, o log e o botão de encerrar. O relatório de diagnóstico já sai escondendo os
endereços Bluetooth, então pode mandar pra alguém sem medo.

| Precisão | Conectar |
| --- | --- |
| ![Aba Precisão](docs/fotos/ps5-2-precisao.jpg) | ![Aba Conectar](docs/fotos/ps5-3-conectar.jpg) |

| Sistema | No celular |
| --- | --- |
| ![Aba Sistema](docs/fotos/ps5-4-sistema.jpg) | <img src="docs/fotos/celular-1-controles.jpg" width="260"> |

O painel fala 29 idiomas. Quem traduziu foi uma IA, então se achar alguma coisa estranha, pode corrigir.

![Painel em inglês, espanhol, japonês e árabe](docs/fotos/idiomas.jpg)

## O que melhorou desde o anypad 0.5.5

Funciona com mais controles, o atraso diminuiu (dá pra sentir principalmente na mira), o painel ficou
novo e mais leve, ganhou os idiomas e o modo teste. A convivência com o DualSense também melhorou, mas
essa ainda não está do jeito que eu queria.

## Pra quem quiser mexer no código

O AnyPad roda dentro do PS5, conversa direto com o chip Bluetooth e cria um controle virtual que o
console trata como um controle normal. O código novo está em `fonte/work/src/`, e ele é encaixado em
cima do programa da versão 0.5.5.

Pra compilar precisa de Linux x86-64, GCC 14 (`gcc-14` e `g++`), binutils, Python 3 e Node.js:

```sh
sh fonte/reproduzir.sh
```

Isso gera o ELF em `fonte/work/build/` e roda os testes num console simulado. O overlay fica em
`fonte/overlay/` e já vai compilado; pra refazer, precisa do
[ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk):

```sh
PS5_PAYLOAD_SDK=/caminho/do/sdk sh fonte/overlay/build.sh pasta-de-saida
```

O modelo 3D do controle está em `fonte/arte/`. O arquivo `Teste-local.html` é o painel pra abrir direto
no navegador do computador (deixa as pastas `idiomas/` e `visual/` junto).

## Créditos

Quem criou o AnyPad PS5 foi o [sinfiltros](https://github.com/sinfiltros/AnyPad-PS5)
([@elmonomalvad0](https://x.com/elmonomalvad0) no X). Essa é uma versão modificada em cima do trabalho
dele, e segue a mesma licença, [GPL-3.0-or-later](LICENSE).

O overlay usa o caminho do [ps5-dualsense-overlay](https://github.com/erickdavestech/ps5-dualsense-overlay),
do erickdavestech, que vem do trabalho do porhe911 ([Common FPS](https://github.com/porhe911/Common-FPS-for-PS5))
e do khalifa007 ([SimpleFPS](https://github.com/khalifa007/SimpleFPS)). O carregador e o SDK são do John
Törnblom ([ps5-payload-dev](https://github.com/ps5-payload-dev)). Tudo GPL-3.0-or-later.

A fonte do painel é a [Inter](https://github.com/rsms/inter), com licença SIL OFL 1.1
([visual/OFL.txt](visual/OFL.txt)), e os ícones são da [Lucide](https://lucide.dev), licença ISC.
E o desenho do controle é nosso, feito no Blender.

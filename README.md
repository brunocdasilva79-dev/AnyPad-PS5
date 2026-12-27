# AnyPad PS5

Com o AnyPad você joga no PS5 usando o **controle do PS4** ou um **controle Bluetooth genérico**.
Ele também tem um painel que abre no navegador do PS5 ou no celular, para você testar e deixar cada
controle do seu jeito. E, agora, dá para ver o controle se mexendo **na tela, por cima do jogo**.

- **Versão:** v2, ainda em teste (leia o aviso abaixo). A [1.0.3](release/AnyPad-PS5-1.0.3.elf) já foi testada no PS5
- **Console:** PS5 Slim com firmware **13.60**
- **Idiomas do painel:** 29, do português ao japonês
- **Para baixar:** [`AnyPad-PS5-v2.elf`](release/AnyPad-PS5-v2.elf), na página de
  [Releases](https://github.com/brunocdasilva79-dev/AnyPad-PS5/releases) ou na pasta `release/`

> ⚠️ **Não deixe mais de um overlay ligado ao mesmo tempo. Isso pode derrubar o PS5 com kernel panic.**
> Já aconteceu com a v2 num PS5 Slim 13.60. Antes de ligar o **Controle na tela**, desligue todos os
> outros overlays (contador de FPS, Common FPS, SimpleFPS, o do seu HEN) e reinicie o console. Salve o
> jogo antes. Ainda não está confirmado que essa seja a única causa: se quiser algo já testado, use a 1.0.3.

Se alguma coisa ficar pior no seu console, é só voltar para a
[1.0.3](release/AnyPad-PS5-1.0.3.elf). A [1.0.2](release/AnyPad-PS5-1.0.2.elf), a
[1.0.1](release/AnyPad-PS5-1.0.1.elf) e a [1.0](release/AnyPad-PS5-1.0.elf) também continuam lá, e os
códigos de conferência estão em [`release/SHA256.txt`](release/SHA256.txt).

![O controle na tela, por cima do jogo](docs/fotos/overlay-1-no-jogo.jpg)

*Montagem: o desenho do overlay sobre uma foto do [SuperTuxKart](https://supertuxkart.net), um jogo livre.*

## O que há de novo na v2

- **Controle na tela.** Ligue na aba **Overlay**, abra um jogo e veja os botões, os analógicos e os
  gatilhos se mexendo ao vivo. Dá para pôr em qualquer canto ou lado, em três tamanhos, e deixar mais
  transparente. Segurar **L3 + R3** por 1 segundo esconde ou mostra, sem sair do jogo.
- **Desenho novo do controle.** Feito em 3D para o AnyPad, com sombra, brilho e textura. É o mesmo no
  painel e no jogo.
- **O controle continua rápido.** Numa simulação, o atraso ficou igual com o overlay ligado ou desligado.

| Escolha o lugar na TV | Desenho novo |
| --- | --- |
| ![Aba Overlay](docs/fotos/ps5-5-overlay.jpg) | ![Aba Controles](docs/fotos/ps5-1-controles.jpg) |

O overlay ainda está em teste e já travou um PS5 (veja o aviso no começo). Ele vem desligado e só entra em
ação quando você liga. Os detalhes estão nas [notas da versão](docs/LEIAME-v2.md).

| Tema claro | Dois controles |
| --- | --- |
| ![Tema claro](docs/fotos/claro-1-controles.jpg) | ![Dois controles](docs/fotos/ps5-1c-dois-controles.jpg) |

O painel fala 29 idiomas. As traduções foram feitas por IA, então, se algo soar estranho no seu,
pode corrigir.

![Painel em inglês, espanhol, japonês e árabe](docs/fotos/idiomas.jpg)

## Como usar

1. Se tiver uma versão antiga aberta, feche em **Sistema → Encerrar AnyPad**. Se você vem da 1.0.2,
   reinicie o PS5 uma vez.
2. Envie o `AnyPad-PS5-v2.elf` pelo seu carregador de ELF.
3. Abra o painel no navegador do PS5 ou no celular, usando o endereço do PS5 na sua rede e a porta
   **8095**. No topo deve aparecer **Versão 2**.
4. Conecte o controle em **Conectar → Novo controle**. Se for o do PS4, tire o cabo, segure
   **SHARE + PS** até a luz começar a piscar e toque em **Buscar controle de PS4**.
5. Para ver o controle no jogo, ligue **Overlay → Controle na tela** e abra um jogo. Deixe aberto o
   carregador de payload que você usa (o elfldr, por exemplo), porque é ele que liga o overlay.

Os controles que você já tinha pareado e os seus ajustes continuam salvos.

## O que tem no painel

### Controles
Cada controle aparece num cartão, com nome, bateria e um desenho em que os botões acendem quando
você aperta. Os analógicos e os gatilhos também se mexem na tela. Tem ainda o **modo teste**, em que
o controle para de mexer no PS5 enquanto você testa (segure PS por 2 segundos para sair), e a lista
de **controles pareados**.

| PS5 | Celular |
| --- | --- |
| ![Modo teste](docs/fotos/ps5-1b-controles-modo-teste.jpg) | <img src="docs/fotos/celular-1-controles.jpg" width="260"> |

### Precisão
Aqui você deixa a mira do seu gosto. Dá para escolher entre os perfis Padrão (4 ms), Rápido (2 ms) e
Mira fina, e ajustar cada analógico (zona morta, anti-zona morta, alcance e centro). A nota de
precisão mostra a taxa de atualização, o drift, a circularidade e o atraso. Também dá para testar
gatilhos, botões e vibração.

![Aba Precisão](docs/fotos/ps5-2-precisao.jpg)

### Overlay
Liga e desliga o controle na tela e escolhe o lugar, o tamanho e a opacidade. A TV da aba mostra como vai
ficar, com o seu controle se mexendo de verdade.

| Grande, em cima | Pequeno, embaixo |
| --- | --- |
| ![Overlay grande](docs/fotos/overlay-2-grande.jpg) | ![Overlay pequeno](docs/fotos/overlay-3-pequeno.jpg) |

### Conectar
É onde você procura controles novos e muda os ajustes: quem usa o controle, o botão do touchpad
(Create + Options), a taxa do controle do PS4, o envio ao PS5 e o Bluetooth. A ajuda para o
DualSense também fica aqui: o botão **Priorizar DualSense por 30 s** e a pausa que o AnyPad faz
sozinho quando o DualSense liga ou desliga.

| Ajustes | Pausa para o DualSense |
| --- | --- |
| ![Conectar](docs/fotos/ps5-3-conectar.jpg) | ![DualSense](docs/fotos/ps5-3b-conectar-dualsense.jpg) |

### Sistema
Idioma, tema (automático, escuro ou claro), efeitos leves ou completos, o log, o botão para encerrar
o AnyPad e o **relatório de diagnóstico**, que esconde os endereços Bluetooth para você compartilhar
sem preocupação.

![Aba Sistema](docs/fotos/ps5-4-sistema.jpg)

> Nas fotos, os controles são de demonstração. As do jogo são montagens com o SuperTuxKart.

## O que melhorou desde o anypad 0.5.5

- Funciona com mais controles: os genéricos e o do PS4, que o PS5 agora sempre reconhece.
- Menos atraso, principalmente na hora de mirar.
- Cada analógico pode ser ajustado separado, e há perfis de mira prontos.
- Uma aba só para medir e testar tudo.
- O controle na tela, por cima do jogo.
- Modo teste, sem mexer no PS5.
- Painel novo, com tema claro e escuro, leve no PS5 e que funciona no celular.
- 29 idiomas.
- Relatório de diagnóstico.
- Convivência com o DualSense: o AnyPad sai da frente quando ele liga ou desliga. Essa parte ainda
  pode melhorar.

## Como funciona por dentro

O AnyPad é um programa (um payload ELF) que roda no próprio PS5. Ele toma conta do chip Bluetooth
do console (um Marvell USB, 1286:2059), conversa direto com os controles e cria um **controle
virtual**, que o PS5 trata como um controle comum. Ele também tem um pequeno servidor web que
entrega o painel, os idiomas (`/idiomas/en.js`…), as letras, os fundos e o desenho do controle
(`/visual/…`) e a API (`/api/state`, `/api/precision`, `/api/overlay`…), tudo na porta 8095.

O overlay é um segundo programa, que já vem dentro do ELF. Quando você liga a chave, o AnyPad o entrega
ao carregador de payload do console. Ele espera um jogo abrir, entra na interface do PS5 e desenha o
controle ali, por cima de tudo. Os botões e analógicos vão de um para o outro por dentro do próprio PS5.

Esta versão foi feita em cima do programa do AnyPad 0.5.5, sem reescrever o original inteiro:

1. O código novo está em `fonte/work/src/inject.c`, em C, sem biblioteca padrão.
2. O `link.ld` encaixa esse código em espaços livres do ELF, e o `build.sh` diz onde ficam as
   funções e variáveis da 0.5.5 que ele usa.
3. Cada idioma é um arquivo de texto em `lang/`. O `lang.py` confere com a página e prepara o que
   vai dentro do ELF.
4. A fonte, os fundos e o desenho do controle ficam em `visual/`, e o `visual.py` coloca tudo dentro
   do ELF.
5. O overlay fica em `fonte/overlay/`, em C++, e o modelo 3D do controle em `fonte/arte/`.
6. No fim, o `assemble.py` junta as peças: grava o código novo, desvia algumas chamadas da 0.5.5
   para ele e embute o overlay e a página `index.html` compactada.

Em `fonte/base/` ficam os dois ELFs que o montador precisa: a base do AnyPad e o overlay já compilado.

## Quer compilar?

Você precisa de Linux x86-64, **GCC 14** (`gcc-14` e `g++`), binutils, Python 3 e Node.js. Depois é um
comando só:

```sh
sh fonte/reproduzir.sh
```

Ele monta o ELF em `fonte/work/build/` e já roda os testes automáticos, com o console simulado:

- `run_vpad`: executa trechos do próprio ELF;
- `run_all`: roda o programa inteiro, do começo ao fim, mede o atraso de cada sinal e confere o
  encerramento, inclusive se o programa travar, com o overlay ligado e desligado;
- `run_web` e `test-elfweb.cjs`: ligam o servidor web do ELF e pedem a página, os idiomas, as letras
  e as imagens;
- `test_fx`, `test_klog`, `test_qos`, `test_102`, `test_103`, `test_v2` e `test_ds`: testam o código C.
  O `test_ds` desliga e liga um DualSense, e o `test_v2` liga e desliga o overlay;
- `check-panel.cjs` e `check-ui.cjs`: testam a lógica da página;
- `overlay/test/testa.sh`: roda o overlay com uma interface do PS5 de mentira e confere o lugar de cada
  peça, os atalhos e as falhas.

Para refazer o overlay, use o [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk):

```sh
PS5_PAYLOAD_SDK=/caminho/do/sdk sh fonte/overlay/build.sh pasta-de-saida
```

Com Playwright e Chromium, `node build/check-lang.cjs` (dentro de `fonte/work`) confere os 29
idiomas em cada aba. Para corrigir uma tradução, edite o arquivo do idioma em `fonte/work/src/lang/`
e rode o `reproduzir.sh` de novo.

O ELF v2 publicado foi compilado com o GCC 14.2 do Ubuntu 24.04. Com ele, o script gera
exatamente o mesmo arquivo (dá para conferir pelo SHA-256). Outra versão do GCC pode mudar alguns
bytes.

A `Teste-local.html` é a página do painel para abrir direto no navegador e testar um controle ligado
no seu computador ou celular. Só deixe as pastas `idiomas/` e `visual/` junto dela.

## Onde está cada coisa

```
release/              ELF v2, os anteriores (1.0.3, 1.0.2, 1.0.1 e 1.0) e os SHA-256
docs/fotos/           fotos do painel e do overlay
docs/LEIAME-v2.md     notas da versão v2 (controle na tela e desenho novo)
docs/LEIAME-1.0.3.md  notas da versão 1.0.3 (atraso, encerramento e visual novo)
docs/LEIAME-1.0.2.md  notas da versão 1.0.2 (DualSense, idiomas, painel e bugs)
docs/LEIAME-1.0.1.md  notas da versão 1.0.1 (rádio Bluetooth e pausas do DualSense)
docs/LEIAME-1.0.md    notas da versão 1.0 (perfis de mira, números, reconexão)
Teste-local.html      página para testar controles no navegador
idiomas/              traduções usadas pela Teste-local.html
visual/               fonte, fundos e desenho do controle usados pela Teste-local.html
fonte/                código, base binária, scripts e testes
fonte/overlay/        o programa do controle na tela
fonte/arte/           o modelo 3D do controle
```

## Créditos e licença

O **AnyPad PS5** foi criado por **[sinfiltros](https://github.com/sinfiltros/AnyPad-PS5)**
(X/Twitter: [@elmonomalvad0](https://x.com/elmonomalvad0)). Esta é uma versão modificada,
feita em cima do binário do AnyPad 0.5.5: as mudanças estão em `fonte/work/src/` e são descritas
acima.

Como o original, esta versão é distribuída sob a **GPL-3.0-or-later**. Veja [LICENSE](LICENSE).

O jeito de desenhar por cima do jogo vem do
**[ps5-dualsense-overlay](https://github.com/erickdavestech/ps5-dualsense-overlay)**, de erickdavestech, que
usa o trabalho de porhe911 ([Common FPS](https://github.com/porhe911/Common-FPS-for-PS5)) e khalifa007
([SimpleFPS](https://github.com/khalifa007/SimpleFPS)). O carregador e o SDK são de John Törnblom
([ps5-payload-dev](https://github.com/ps5-payload-dev)). Tudo sob a GPL-3.0-or-later. O desenho do controle é
nosso, feito no Blender.

A fonte do painel é a **[Inter](https://github.com/rsms/inter)**, sob a SIL Open Font License 1.1
([visual/OFL.txt](visual/OFL.txt)). Os ícones são da **[Lucide](https://lucide.dev)**, sob a licença ISC.

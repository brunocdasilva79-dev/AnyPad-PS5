# AnyPad PS5

Com o AnyPad você joga no PS5 usando o **controle do PS4** ou um **controle Bluetooth genérico**.
Ele também tem um painel que abre no navegador do PS5 ou no celular, para você testar e deixar cada
controle do seu jeito.

- **Versão:** 1.0.3, já testada no PS5
- **Console:** PS5 Slim com firmware **13.60**
- **Idiomas do painel:** 29, do português ao japonês
- **Para baixar:** [`AnyPad-PS5-1.0.3.elf`](release/AnyPad-PS5-1.0.3.elf), na página de
  [Releases](https://github.com/brunocdasilva79-dev/AnyPad-PS5/releases) ou na pasta `release/`

Se alguma coisa ficar pior no seu console, é só voltar para a
[1.0.2](release/AnyPad-PS5-1.0.2.elf). A [1.0.1](release/AnyPad-PS5-1.0.1.elf) e a
[1.0](release/AnyPad-PS5-1.0.elf) também continuam lá, e os códigos de conferência estão em
[`release/SHA256.txt`](release/SHA256.txt).

![Aba Controles no PS5](docs/fotos/ps5-1-controles.jpg)

## O que há de novo na 1.0.3

- **O controle responde mais rápido.** O AnyPad agora reage assim que o sinal chega. Numa
  simulação, o atraso dentro dele caiu de 0,16 para 0,03 ms em média. O controle, o jogo e a TV
  continuam tendo o tempo deles.
- **Fechar o AnyPad não trava mais o Bluetooth.** Antes, se você encerrasse com um controle ligado,
  às vezes nenhum controle conectava depois, só reiniciando o PS5.
- **Cara nova.** O painel ganhou um visual inspirado no iPhone e no OPPO: cartões de vidro, desenho
  do controle maior, luz na cor de cada jogador e uma cápsula no topo que avisa o que está
  acontecendo.
- **O painel abre mais rápido.**

Uma dica: se você vem da 1.0.2, **reinicie o PS5 uma vez** antes de abrir a 1.0.3, para o Bluetooth
do console começar limpo. Os detalhes e os números estão nas
[notas da versão](docs/LEIAME-1.0.3.md).

| Tema claro | Dois controles |
| --- | --- |
| ![Tema claro](docs/fotos/claro-1-controles.jpg) | ![Dois controles](docs/fotos/ps5-1c-dois-controles.jpg) |

O painel fala 29 idiomas. As traduções foram feitas por IA, então, se algo soar estranho no seu,
pode corrigir.

![Painel em inglês, espanhol, japonês e árabe](docs/fotos/idiomas.jpg)

## Como usar

1. Se tiver uma versão antiga aberta, feche em **Sistema → Encerrar AnyPad**.
2. Envie o `AnyPad-PS5-1.0.3.elf` pelo seu carregador de ELF.
3. Abra o painel no navegador do PS5 ou no celular, usando o endereço do PS5 na sua rede e a porta
   **8095**. No topo deve aparecer **Versão 1.0.3**.
4. Conecte o controle em **Conectar → Novo controle**. Se for o do PS4, tire o cabo, segure
   **SHARE + PS** até a luz começar a piscar e toque em **Buscar controle de PS4**.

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

> Nas fotos, os controles são de demonstração.

## O que melhorou desde o anypad 0.5.5

- Funciona com mais controles: os genéricos e o do PS4, que o PS5 agora sempre reconhece.
- Menos atraso, principalmente na hora de mirar.
- Cada analógico pode ser ajustado separado, e há perfis de mira prontos.
- Uma aba só para medir e testar tudo.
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
entrega o painel, os idiomas (`/idiomas/en.js`…), as letras e os fundos (`/visual/…`) e a API
(`/api/state`, `/api/precision`, `/api/btsys`…), tudo na porta 8095.

Esta versão foi feita em cima do programa do AnyPad 0.5.5, sem reescrever o original inteiro:

1. O código novo está em `fonte/work/src/inject.c`, em C, sem biblioteca padrão.
2. O `link.ld` encaixa esse código em espaços livres do ELF, e o `build.sh` diz onde ficam as
   funções e variáveis da 0.5.5 que ele usa.
3. Cada idioma é um arquivo de texto em `lang/`. O `lang.py` confere com a página e prepara o que
   vai dentro do ELF.
4. A fonte e os fundos da página ficam em `visual/`, e o `visual.py` coloca tudo dentro do ELF.
5. No fim, o `assemble.py` junta as peças: grava o código novo, desvia algumas chamadas da 0.5.5
   para ele e embute a página `index.html` compactada.

O ELF em `fonte/base/` é a base que o montador precisa.

## Quer compilar?

Você precisa de Linux x86-64, **GCC 14**, binutils, Python 3 e Node.js. Depois é um comando só:

```sh
sh fonte/reproduzir.sh
```

Ele monta o ELF em `fonte/work/build/` e já roda os testes automáticos, com o console simulado:

- `run_vpad`: executa trechos do próprio ELF;
- `run_all`: roda o programa inteiro, do começo ao fim, mede o atraso de cada sinal e confere o
  encerramento, inclusive se o programa travar;
- `run_web` e `test-elfweb.cjs`: ligam o servidor web do ELF e pedem a página, os idiomas, as letras
  e os fundos;
- `test_fx`, `test_klog`, `test_qos`, `test_102`, `test_103` e `test_ds`: testam o código C. O
  `test_ds` desliga e liga um DualSense;
- `check-panel.cjs` e `check-ui.cjs`: testam a lógica da página.

Com Playwright e Chromium, `node build/check-lang.cjs` (dentro de `fonte/work`) confere os 29
idiomas em cada aba. Para corrigir uma tradução, edite o arquivo do idioma em `fonte/work/src/lang/`
e rode o `reproduzir.sh` de novo.

O ELF 1.0.3 publicado foi compilado com o GCC 14.2 do Ubuntu 24.04. Com ele, o script gera
exatamente o mesmo arquivo (dá para conferir pelo SHA-256). Outra versão do GCC pode mudar alguns
bytes.

A `Teste-local.html` é a página do painel para abrir direto no navegador e testar um controle ligado
no seu computador ou celular. Só deixe as pastas `idiomas/` e `visual/` junto dela.

## Onde está cada coisa

```
release/              ELF 1.0.3, os anteriores (1.0.2, 1.0.1 e 1.0) e os SHA-256
docs/fotos/           fotos do painel
docs/LEIAME-1.0.3.md  notas da versão 1.0.3 (atraso, encerramento e visual novo)
docs/LEIAME-1.0.2.md  notas da versão 1.0.2 (DualSense, idiomas, painel e bugs)
docs/LEIAME-1.0.1.md  notas da versão 1.0.1 (rádio Bluetooth e pausas do DualSense)
docs/LEIAME-1.0.md    notas da versão 1.0 (perfis de mira, números, reconexão)
Teste-local.html      página para testar controles no navegador
idiomas/              traduções usadas pela Teste-local.html
visual/               fonte e fundos usados pela Teste-local.html
fonte/                código, base binária, scripts e testes
```

## Créditos e licença

O **AnyPad PS5** foi criado por **[sinfiltros](https://github.com/sinfiltros/AnyPad-PS5)**
(X/Twitter: [@elmonomalvad0](https://x.com/elmonomalvad0)). Esta é uma versão modificada,
feita em cima do binário do AnyPad 0.5.5: as mudanças estão em `fonte/work/src/` e são descritas
acima.

Como o original, esta versão é distribuída sob a **GPL-3.0-or-later**. Veja [LICENSE](LICENSE).

A fonte do painel é a **[Inter](https://github.com/rsms/inter)**, sob a SIL Open Font License 1.1
([visual/OFL.txt](visual/OFL.txt)). Os ícones são da **[Lucide](https://lucide.dev)**, sob a licença ISC.

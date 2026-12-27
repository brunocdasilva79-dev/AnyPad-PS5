# AnyPad v2

> ⚠️ **Atenção com o overlay (o controle ao vivo na tela).** Ele ainda está em teste e eu não recomendo
> usar. Já travou o meu PS5 e deu kernel panic. Às vezes ele também nem aparece no jogo, só dá erro.
> Deixa desligado. Se for tentar mesmo assim, desliga os outros overlays e salva o jogo antes.

Essa versão trouxe duas coisas: o desenho novo do controle e o overlay.

## Desenho novo

Foi todo refeito em 3D, com sombra e brilho. Os botões acendem, os gatilhos descem quando você aperta e
o touchpad mostra a cor do jogador. No navegador do PS5 as imagens vão menores, pro painel não pesar.

## Overlay (em teste)

A ideia é ver o controle se mexendo em cima do jogo, podendo escolher o canto, o tamanho e a
transparência. Segurando **L3 + R3** por 1 segundo ele esconde ou mostra (no controle do PS4 e no
DualSense).

Ele fica na aba **Overlay** e vem desligado. Do jeito que está, pode travar o console, então não é pra
usar no dia a dia. Se o seu travar, guarda o log em **Sistema → Baixar log**.

## Atraso

Numa simulação no computador, mandar os botões pro overlay não deixou o controle mais lento.

## Pra instalar

Fecha o AnyPad antigo, manda o `AnyPad-PS5-v2.elf` e abre o painel na porta 8095. No topo tem que
aparecer **Versão 2**. Se alguma coisa ficar ruim, volta pra 1.0.3.

## O que vem no pacote

- `AnyPad-PS5-v2.elf`, o programa, e `SHA256.txt` pra conferir;
- `Teste-local.html`, pra testar um controle no navegador do computador (junto com as pastas
  `idiomas` e `visual`);
- `fonte`, com o código. Dá pra compilar com `sh fonte/reproduzir.sh` num Linux com GCC 14, Python 3 e
  Node.js.

Créditos: o AnyPad original é do [sinfiltros](https://github.com/sinfiltros/AnyPad-PS5), e o overlay usa o
caminho do [ps5-dualsense-overlay](https://github.com/erickdavestech/ps5-dualsense-overlay). Licença
GPL-3.0-or-later. Os outros créditos estão na página principal.

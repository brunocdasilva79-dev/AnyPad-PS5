# AnyPad v2 para PS5

> ⚠️ **Não deixe mais de um overlay ligado ao mesmo tempo. Isso pode derrubar o PS5 com kernel panic.**
> Já aconteceu com a v2 num PS5 Slim 13.60. Antes de ligar o **Controle na tela**, desligue todos os
> outros overlays (contador de FPS, Common FPS, SimpleFPS, o do seu HEN) e reinicie o console. Salve o
> jogo antes. Ainda não está confirmado que essa seja a única causa: se quiser algo já testado, use a 1.0.3.

Duas novidades grandes: agora dá para ver o controle se mexendo **na tela, por cima do jogo**, e o
desenho do controle foi refeito do zero, em 3D.

## O controle na tela

1. Abra o painel e entre na aba **Overlay**.
2. Ligue a chave **Controle na tela**.
3. Abra um jogo. Em alguns segundos o controle aparece no canto e acompanha tudo: os botões
   acendem, e os analógicos e gatilhos se mexem.

Do seu jeito:

- **Lugar:** toque em um canto ou lado da TV que aparece na aba. São oito lugares: os quatro cantos,
  em cima, embaixo e os dois lados.
- **Tamanho:** pequeno, médio ou grande.
- **Opacidade:** de 20% a 100%.
- **Esconder e mostrar sem sair do jogo:** segure **L3 + R3** por 1 segundo. Vale para o controle do
  PS4 e o DualSense. Nos genéricos esse atalho já é o botão PS.

A TV da aba mostra como vai ficar, com o seu controle se mexendo de verdade. Tudo fica salvo e, se
você deixar ligado, o overlay volta sozinho quando o AnyPad abrir de novo.

Ele já vem dentro do AnyPad, então não precisa enviar outro arquivo. Só deixe aberto o carregador de
payload que você usa (o elfldr, por exemplo), porque é ele que liga o overlay.

Não use junto com outro programa que desenha por cima do jogo, como o Common FPS ou o SimpleFPS. Eles
entram no mesmo lugar do sistema, e o console pode travar com kernel panic.

> **O overlay ainda está em teste.** Para desenhar por cima do jogo, ele entra na interface do console. Se
> algo der errado, a tela pode reiniciar ou o console pode travar com kernel panic. Ele vem desligado e só
> entra em ação quando você liga.

## Controle novo

O desenho do controle agora vem de um modelo 3D feito para o AnyPad, com sombra, brilho e textura.
Os botões acendem, os gatilhos descem quando você aperta e as luzes do touchpad ficam na cor do
jogador. É o mesmo desenho no painel e no jogo.

O navegador do PS5 recebe imagens menores que as do celular, para o painel continuar leve.

## O atraso continua o mesmo

Mandar os botões para o overlay não deixou o controle mais lento. Estes são os tempos dentro do
AnyPad, medidos numa simulação:

| Situação | Overlay desligado (média e pior caso) | Overlay ligado (média e pior caso) |
| --- | --- | --- |
| Controle de 200 sinais por segundo, como o do PS4 usado aqui | 0,03 ms e 0,75 ms | 0,03 ms e 0,75 ms |
| O mesmo, com o painel aberto e o rádio instável | 0,04 ms e 0,94 ms | 0,04 ms e 0,95 ms |
| Controle de 250 sinais por segundo | 0,04 ms e 0,75 ms | 0,04 ms e 0,75 ms |
| Controle de 1000 sinais por segundo | 0,54 ms e 1,99 ms | 0,55 ms e 1,99 ms |

## Depois de instalar

1. Confira **Versão 2** no topo do painel.
2. Conecte o controle, ligue o overlay e abra um jogo.
3. Se o overlay não aparecer, veja o aviso na aba **Overlay** e guarde o log (**Sistema → Baixar
   log**). As linhas dele têm a palavra `overlay`, e é com elas que dá para descobrir o que houve.
4. Se algo ficar pior, desligue o overlay ou volte para a 1.0.3.

## O que vem no pacote

- **AnyPad-PS5-v2.elf**: o programa para o PS5, com o overlay dentro. O SHA-256 está em
  **SHA256.txt**.
- **Teste-local.html**: a página para abrir num navegador e testar um controle ligado no próprio
  aparelho. Deixe as pastas **idiomas** e **visual** junto dela.
- **fonte**: o código em C, a página, as traduções, o overlay, o modelo 3D do controle, a base
  binária, os scripts e os testes. Parte do programa original só existe compilada.

Para compilar, rode `sh fonte/reproduzir.sh` em Linux x86-64, com GCC 14 (`gcc-14` e `g++`),
binutils, Python 3 e Node.js. O resultado fica em **fonte/work/build**, e os testes automáticos rodam
junto, com o console simulado. O overlay já vem compilado em **fonte/base**; para refazê-lo, use o
[ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk):
`PS5_PAYLOAD_SDK=/caminho/do/sdk sh fonte/overlay/build.sh pasta-de-saida`.

Os testes visuais são opcionais e precisam de Playwright e Chromium. Rode dentro de **fonte/work**,
depois do `reproduzir.sh`:

- `node build/test-web.cjs`: abre cada aba da página;
- `node build/test-elfweb.cjs`: abre a página servida pelo próprio ELF, em vários idiomas;
- `node build/check-names.cjs`: confere se o desenho não cobre o nome do controle;
- `node build/check-lang.cjs`: confere os 29 idiomas (leva uns 8 minutos).

Para corrigir uma tradução, edite o arquivo do idioma em **fonte/work/src/lang** e rode o
`reproduzir.sh` de novo. As traduções foram feitas por IA.

## Créditos e licença

O AnyPad original é de **sinfiltros** ([github.com/sinfiltros/AnyPad-PS5](https://github.com/sinfiltros/AnyPad-PS5)),
sob a licença GPL-3.0-or-later. Esta é uma versão modificada, distribuída sob a mesma licença.

O jeito de desenhar por cima do jogo vem do
**[ps5-dualsense-overlay](https://github.com/erickdavestech/ps5-dualsense-overlay)**, de erickdavestech,
que por sua vez usa o trabalho de **porhe911** ([Common FPS](https://github.com/porhe911/Common-FPS-for-PS5))
e **khalifa007** ([SimpleFPS](https://github.com/khalifa007/SimpleFPS)). O carregador e o SDK são de
**John Törnblom** ([ps5-payload-dev](https://github.com/ps5-payload-dev)). Tudo sob a GPL-3.0-or-later.
O desenho do controle é nosso, feito no **Blender**.

A fonte do painel é a **Inter** ([github.com/rsms/inter](https://github.com/rsms/inter)), sob a SIL
Open Font License 1.1 (**visual/OFL.txt**). Os ícones são da **Lucide**, sob a licença ISC.

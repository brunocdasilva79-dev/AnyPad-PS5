# AnyPad 1.0.3 para PS5

Testada no PS5 Slim, com firmware 13.60.

Nesta versão o controle responde mais rápido, um problema chato ao fechar o AnyPad foi consertado e
o painel ganhou cara nova.

> Se você vem da 1.0.2, **reinicie o PS5 uma vez** antes de abrir a 1.0.3. A 1.0.2 trava quando é
> fechada com um controle ligado, e isso pode deixar o Bluetooth do console parado.

## O controle responde mais rápido

Antes, o AnyPad olhava de tempos em tempos se tinha chegado algo do controle. Agora ele reage na
hora em que o sinal chega. O painel e os registros só são atendidos nos intervalos, quando o
próximo sinal ainda está longe.

Estes são os tempos dentro do AnyPad, medidos numa simulação:

| Situação | 1.0.2 (média e pior caso) | 1.0.3 (média e pior caso) |
| --- | --- | --- |
| Controle de 200 sinais por segundo, como o do PS4 usado aqui | 0,16 ms e 5,5 ms | 0,03 ms e 0,75 ms |
| O mesmo, com o painel aberto e o rádio instável | 0,34 ms e 5,3 ms | 0,04 ms e 0,94 ms |
| Controle de 250 sinais por segundo | 1,09 ms e 4,7 ms | 0,04 ms e 0,75 ms |
| Controle de 1000 sinais por segundo | 0,55 ms e 3,5 ms | 0,54 ms e 2,0 ms |

E o tal "atraso zero"? Não existe. O controle, o rádio, o jogo e a TV têm o tempo deles. O controle
de PS4 usado aqui, por exemplo, só manda um sinal a cada 5 ms. O que ainda ajuda é ligar o modo jogo
da TV e deixar o controle perto do console.

## Controles que não voltavam a conectar

Quando o AnyPad era fechado com um controle ligado, ele travava antes de devolver o Bluetooth ao
PS5. Depois disso, nem o controle do PS4 nem o DualSense conectavam até reiniciar o console.

Agora ele devolve o Bluetooth antes de sair, mesmo que trave por outro motivo. E, se o Bluetooth do
console já estiver parado, aparece um aviso na tela pedindo para reiniciar.

## Cara nova

- Visual inspirado no iPhone e no OPPO, com fundo luminoso, cartões de vidro, ícones coloridos e
  fonte nova.
- No PS5, o desenho do controle ficou maior, e as abas **Controles** (com um controle ligado) e
  **Sistema** cabem na tela sem rolar.
- A luz do controle no desenho tem a cor do jogador: azul, vermelho, verde ou rosa.
- Os analógicos e os gatilhos enchem como os botões da central de controle do iPhone.
- Uma cápsula preta no topo mostra o que está rolando (teste, busca ou a vez do DualSense) e quanto
  tempo falta.
- O tema é escolhido por miniaturas.
- O painel abre mais rápido, e o ✕, que aparecia como um quadradinho no navegador do PS5, agora
  aparece certo.

Mesmo com tudo isso, o painel continua leve: o uso do processador ficou quase igual ao da 1.0.2.

## Depois de instalar

1. Confira **Versão 1.0.3** no topo do painel.
2. Conecte o controle e veja o **Atraso no AnyPad** na aba **Precisão**.
3. Se algo ficar pior, volte para a 1.0.2 e guarde o log (**Sistema → Baixar log**). É com ele que
   dá para descobrir o que houve.

O log também mostra se o PS5 deixou o AnyPad esperar pelo sinal do chip. Se não deixou, ele volta a
olhar de tempos em tempos, com cerca de 0,16 ms de atraso em média.

## O que vem no pacote

- **AnyPad-PS5-1.0.3.elf**: o programa para o PS5. O SHA-256 está em **SHA256.txt**.
- **Teste-local.html**: a página para abrir num navegador e testar um controle ligado no próprio
  aparelho. Deixe as pastas **idiomas** e **visual** junto dela.
- **fonte**: o código em C, a página, as traduções, a base binária, os scripts e os testes. Parte do
  programa original só existe compilada.

Para compilar, rode `sh fonte/reproduzir.sh` em Linux x86-64, com GCC 14, binutils, Python 3 e
Node.js. O resultado fica em **fonte/work/build**, e os testes automáticos rodam junto, com o
console simulado.

Os testes visuais são opcionais e precisam de Playwright e Chromium. Rode dentro de **fonte/work**,
depois do `reproduzir.sh`:

- `node build/test-web.cjs`: abre cada aba da página;
- `node build/test-elfweb.cjs`: abre a página servida pelo próprio ELF, em vários idiomas;
- `node build/check-lang.cjs`: confere os 29 idiomas (leva uns 6 minutos).

Para corrigir uma tradução, edite o arquivo do idioma em **fonte/work/src/lang** e rode o
`reproduzir.sh` de novo. As traduções foram feitas por IA.

## Créditos e licença

O AnyPad original é de **sinfiltros** ([github.com/sinfiltros/AnyPad-PS5](https://github.com/sinfiltros/AnyPad-PS5)),
sob a licença GPL-3.0-or-later. Esta é uma versão modificada, distribuída sob a mesma licença.

A fonte do painel é a **Inter** ([github.com/rsms/inter](https://github.com/rsms/inter)), sob a SIL
Open Font License 1.1 (**visual/OFL.txt**). Os ícones são da **Lucide**, sob a licença ISC.

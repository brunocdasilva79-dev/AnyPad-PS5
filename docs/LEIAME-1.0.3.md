# AnyPad 1.0.3 para PS5

PS5 Slim, firmware 13.60. **Ainda não foi testada no PS5.** Os testes rodaram no PC, com o console simulado.

> **Reinicie o PS5 antes de abrir a 1.0.3 pela primeira vez.** A 1.0.2 trava quando é encerrada com um controle conectado, e isso pode deixar o Bluetooth do PS5 parado até o console reiniciar.

## O que mudou

### 1. O controle responde mais rápido

- O AnyPad age no instante em que o sinal do controle chega ao Bluetooth. Antes ele olhava de tempos em tempos.
- O site, o log e o log do PS5 só são atendidos logo depois de um sinal do controle, quando o próximo ainda está longe.
- Um sinal que chega um pouco adiantado não espera mais: vai na hora.

| Atraso dentro do AnyPad (simulação) | 1.0.2, média e pior caso | 1.0.3, média e pior caso |
| --- | --- | --- |
| Controle como o do seu log (200 sinais por segundo) | 0,16 ms e 5,5 ms | 0,03 ms e 0,75 ms |
| O mesmo, com o site aberto e o rádio instável | 0,34 ms e 5,3 ms | 0,04 ms e 0,94 ms |
| Controle de 250 sinais por segundo | 1,09 ms e 4,7 ms | 0,04 ms e 0,75 ms |
| Controle de 1000 sinais por segundo | 0,55 ms e 3,5 ms | 0,54 ms e 2,0 ms |

**Atraso zero não existe.** O AnyPad quase não atrasa mais, mas o controle, o rádio, o PS5, o jogo e a TV têm o tempo deles. No seu log, o controle de PS4 manda um sinal a cada 5 ms, mesmo quando o AnyPad pede mais. Esse limite é do próprio controle. O que ainda ajuda: o modo jogo da TV e o controle perto do console.

### 2. Controles que não conectavam depois de reabrir o AnyPad

**Causa, vista nos logs:** ao encerrar com um controle conectado, o AnyPad travava antes de devolver o Bluetooth ao PS5. Depois disso, nem o controle de PS4 nem o DualSense conectavam até reiniciar o console.

**Conserto:**

- O AnyPad fecha o Bluetooth primeiro e devolve tudo ao PS5 antes de sair.
- Se ele travar por outro motivo, o Bluetooth também é devolvido.
- Se o Bluetooth do PS5 já estiver parado, aparece um aviso na tela para reiniciar o console.

### 3. Visual novo, no estilo do iPhone e do OPPO

- Fundo luminoso, cartões de vidro, ícones coloridos e fonte nova.
- O desenho do controle ficou maior na tela do PS5. **Controles** (com um controle ligado) e **Sistema** cabem inteiras, sem rolar.
- A luz do desenho tem a cor do jogador: 1 azul, 2 vermelho, 3 verde e 4 rosa.
- Os analógicos e gatilhos enchem como os botões da central de controle do iPhone.
- A cápsula preta no topo mostra o que está acontecendo: teste, busca ou a vez do DualSense, com o tempo que falta.
- Os ajustes ficaram em linhas, com o valor atual em azul.
- O tema (automático, escuro ou claro) é escolhido por miniaturas.
- O site abre mais rápido: no teste, alguns pedidos esperavam 1 segundo na fila do servidor. Agora não esperam.
- O símbolo ✕ aparecia como um quadrado vazio no navegador do PS5. A fonte nova tem esse símbolo.

O site continua leve. No PC, com um navegador da mesma família do navegador do PS5, o uso do processador ficou quase igual ao da 1.0.2 (no pior caso, 8% maior).

## Como testar

1. Reinicie o PS5.
2. Abra o ELF 1.0.3 e confira **Versão 1.0.3** no topo da página.
3. Conecte o controle de PS4 e jogue. Em **Precisão**, veja o **Atraso no AnyPad**.
4. Com o controle conectado, use **Sistema → Encerrar AnyPad**. Abra o AnyPad de novo: o controle de PS4 e o DualSense devem conectar sem reiniciar o PS5.
5. Se algo falhar, mande o log: **Sistema → Baixar log**.

Se algo piorar, volte para a 1.0.2.

## O que não foi testado

- **Nada foi testado no PS5.** Os números de atraso vêm de um simulador.
- Não sei se o PS5 deixa o AnyPad esperar pelo sinal do chip. Se não deixar, ele volta a olhar de tempos em tempos, com 0,16 ms de atraso em média. O log diz qual dos dois está em uso.
- O visual foi conferido no PC, em dois navegadores. No PS5, o peso das imagens pode ser diferente.

No PC rodaram:

- 329 verificações executando o próprio ELF com o console simulado;
- 14 simulações do programa inteiro, do começo ao fim, com sinal instável, log lento e encerramento com controle conectado;
- 5576 verificações do código novo da 1.0.3, 537 do DualSense, 674 dos consertos da 1.0.2, 91 do leitor do log do PS5 e 24 do ajuste do Bluetooth;
- 110 com o servidor web do próprio ELF aberto num navegador;
- os 29 idiomas em cada aba, na janela do PS5 e na de um celular.

## Conteúdo do pacote

- **AnyPad-PS5-1.0.3.elf**: o programa para o PS5. O SHA-256 está em **SHA256.txt**.
- **Teste-local.html**: a página para abrir num navegador e testar controles do próprio aparelho. Deixe as pastas **idiomas** e **visual** ao lado dela.
- **fonte**: o módulo C, a página, as traduções, a base binária, os scripts e os testes.
  - O ELF em **fonte/base** é a base da compilação.
  - Parte do programa original só existe compilada.

**Para compilar e testar**, rode `sh fonte/reproduzir.sh` em Linux x86-64. Precisa de GCC 14, binutils, Python 3 e Node.js. O resultado fica em **fonte/work/build**.

Os testes visuais são opcionais e precisam de Playwright e Chromium. Rode dentro de **fonte/work**, depois do `reproduzir.sh`:

- `node build/test-web.cjs`: abre cada aba da página.
- `node build/test-elfweb.cjs`: abre a página servida pelo próprio ELF em vários idiomas.
- `node build/check-lang.cjs`: confere os 29 idiomas (leva uns 6 minutos).

**Para corrigir uma tradução**, edite o arquivo do idioma em **fonte/work/src/lang** e rode `reproduzir.sh` de novo. As traduções foram feitas por IA e não foram revisadas por falantes nativos.

## Créditos e licença

O AnyPad original é de **sinfiltros** ([github.com/sinfiltros/AnyPad-PS5](https://github.com/sinfiltros/AnyPad-PS5)), sob a licença GPL-3.0-or-later. Esta é uma versão modificada, distribuída sob a mesma licença.

A fonte da página é a **Inter** ([github.com/rsms/inter](https://github.com/rsms/inter)), sob a SIL Open Font License 1.1 (**visual/OFL.txt**). Os ícones são da **Lucide**, sob a licença ISC.

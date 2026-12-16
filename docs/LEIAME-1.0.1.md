# AnyPad 1.0.1 para PS5

Correção da 1.0 para o DualSense que parou de conectar. PS5 Slim, firmware 13.60.
**Ainda não foi testada no PS5.** Os testes rodaram no PC, com o console simulado.

## O que o log da 1.0 mostrou

- Com o controle de PS4 em uso, o AnyPad não pegou nenhum dado do Bluetooth do PS5 em cerca de 2 h e meia. O problema não é o AnyPad "roubando" o Bluetooth do sistema.
- As três pausas para o DualSense abriram normalmente (15 s cada), mas o DualSense não apareceu em nenhuma. O log da 1.0 não mostrava o que o PS5 fazia durante a pausa.
- Desde o fix19, toda conexão do controle de PS4 pedia ao chip Bluetooth um QoS **garantido** de 2,5 ms. Isso reserva cerca de metade do tempo do rádio só para o controle de PS4. O DualSense usa o mesmo rádio para ser encontrado e para manter a conexão dele. Os problemas do DualSense começaram depois do fix19.

**Causa mais provável:** essa reserva do rádio. Ela ainda não está confirmada, porque a 1.0 não registrava o que o PS5 fazia.

## O que mudou

1. **QoS sem reserva (novo padrão).** O AnyPad continua pedindo 2,5 ms, mas como "melhor esforço": sem reservar o rádio.
   - A reserva antiga virou a opção **Conectar → Ajuste do Bluetooth → Máximo · atrapalha o DualSense**.
   - Mesmo no Máximo, a reserva é desfeita quando uma pausa para o DualSense começa. Ela não volta até o AnyPad ser reiniciado.
2. **Pausas maiores.**

   | Pausa | 1.0 | 1.0.1 |
   | --- | --- | --- |
   | Botão **Priorizar DualSense** | 15 s | 30 s |
   | Tentativa de conexão detectada | 15 s | 45 s |
   | Canal fechado detectado | 12 s | 20 s |

3. **Fim automático.** Quando o PS5 registra o DualSense, a pausa acaba 10 s depois e o controle de PS4 volta. A página mostra "O PS5 encontrou o DualSense".
4. **Log do PS5 dentro do log do AnyPad.** Durante a pausa e por mais 30 s, as linhas do próprio PS5 sobre controles (mbus, DUALSENSE, desconexão) vão para o log do AnyPad começando com `ps5:`. O limite é 80 linhas por pausa. Se o DualSense falhar de novo, o próximo log mostra o que o PS5 fez.
5. **Espaço no ELF.** O código novo ocupa uma área do ELF que nunca era executada: rotinas de syscall do SDK sem uso. Nada da 1.0 foi removido.

Os perfis de mira, o painel e a reconexão do controle de PS4 são os mesmos da 1.0. O perfil de envio padrão continua **Padrão · 4 ms**.

## Como testar

1. Encerre o AnyPad em **Sistema → Encerrar AnyPad** e abra o ELF 1.0.1. Confira **Versão 1.0.1** no topo da página.
2. Desligue e ligue de novo o controle de PS4. O QoS novo só vale para conexões novas.
3. Em **Conectar**, toque em **Priorizar DualSense por 30 s** e logo depois aperte PS no DualSense.
4. Se o PS5 mostrar o DualSense, o controle de PS4 volta sozinho 10 s depois. Você também pode tocar em **Retomar controle de PS4**.
5. Se ainda não conectar:
   1. Escolha **Conectar → Ajuste do Bluetooth → Desligado**.
   2. Desligue e ligue o controle de PS4.
   3. Repita o passo 3.

   Isso desliga todos os ajustes de rádio do fix19. A mira pode ficar um pouco menos imediata.
6. Mande o log com o que aconteceu em cada tentativa: conectou ou não, e com qual ajuste.

## O que não foi testado

- **Nada foi testado no PS5.** No PC rodaram:
  - 280 verificações executando o próprio ELF com o console simulado;
  - 24 verificações do QoS;
  - 91 do leitor do log do sistema;
  - os testes da página, no Node e no Chromium.
- O rádio não dá para simular. Não está provado que o chip do PS5 (Marvell) deixa de reservar o rádio no modo "melhor esforço". Se o DualSense continuar falhando, o modo **Desligado** testa a mesma ideia sem nenhum pedido de QoS.
- O formato das linhas do PS5 veio dos logs anteriores. A linha exata do DualSense ao conectar nunca apareceu em nenhum log. Se ela for diferente, o fim automático de 10 s não dispara e a pausa dura o tempo cheio.
- No log da 1.0, o controle de PS4 caiu algumas vezes logo depois de reconectar, por perda de sinal (motivo 0x08). Pode ter a mesma origem. Vale observar se isso continua.

## Conteúdo do pacote

- **AnyPad-PS5-1.0.1.elf**: o programa para o PS5. O SHA-256 está em **SHA256.txt**.
- **Teste-local.html**: a página para abrir num navegador com a Gamepad API. Testa controles do próprio aparelho. Os recursos do PS5 só aparecem na página servida pelo ELF.
- **fonte**: o módulo C, a página, a base binária, os scripts e os testes.
  - O ELF em **fonte/base** é a base da compilação.
  - Parte do programa original só existe compilada.

**Para compilar e testar**, rode `sh fonte/reproduzir.sh` em Linux x86-64. Precisa de GCC 14, binutils, Python 3 e Node.js. O resultado fica em **fonte/work/build**. O teste visual opcional, **fonte/work/build/test-web.cjs**, precisa de Playwright e Chromium.

## Créditos e licença

O AnyPad original é de **sinfiltros** ([github.com/sinfiltros/AnyPad-PS5](https://github.com/sinfiltros/AnyPad-PS5)), sob a licença GPL-3.0-or-later. Esta é uma versão modificada, distribuída sob a mesma licença.

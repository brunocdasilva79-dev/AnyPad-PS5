# AnyPad 1.0.2 para PS5

PS5 Slim, firmware 13.60. **Ainda não foi testada no PS5.** Os testes rodaram no PC, com o console simulado.

## O que mudou

### 1. DualSense que desconecta e não liga mais

**Causa, vista nos logs:** o PS5 e o AnyPad leem o mesmo chip Bluetooth. Ao desligar, o DualSense manda uma resposta que o PS5 fica esperando. Quem pegava essa resposta era o AnyPad. Para o PS5, o DualSense nunca saía: ele ficava com a luz acesa e não conectava mais até reiniciar o console.

**Conserto:**

- O AnyPad acompanha o log do PS5 e para de ler o Bluetooth assim que o console começa a desligar um controle.
- Se mesmo assim ele pegar a resposta, ele fecha a conexão do DualSense e o PS5 termina de desligar.
- Quando o DualSense liga de novo, o AnyPad sai da frente. Se ele tiver pegado o primeiro pedido, aparece na tela um aviso para apertar PS de novo.

Os controles do AnyPad param por alguns segundos nessas horas e voltam sozinhos.

| Com o controle de PS4 em uso (simulação) | 1.0.1 | 1.0.2 |
| --- | --- | --- |
| DualSense desligado pelo menu ficou preso | 95% das vezes | nenhuma |
| Ligar o DualSense de novo | 2 toques em PS, 40 s | 1 toque em 99% das vezes, menos de 1 s |
| Controle de PS4 parado quando o DualSense desliga | 19 s | 1,5 s |
| Controle de PS4 parado quando o DualSense liga | 42 s | 4,5 s |

Esses números vêm de um simulador feito a partir de logs do PS5, não de um console de verdade.

### 2. 29 idiomas

Português (Brasil e Portugal), inglês, espanhol (Espanha e América Latina), francês, alemão, italiano, holandês, russo, ucraniano, polonês, tcheco, húngaro, romeno, grego, turco, árabe, sueco, dinamarquês, norueguês, finlandês, japonês, coreano, chinês (simplificado e tradicional), tailandês, vietnamita e indonésio.

- O site abre no idioma do navegador. Para trocar, use **Sistema → Idioma · Language**.
- Os avisos na tela do PS5 seguem o idioma do site aberto no PS5 ou o último escolhido nesse menu.
- O log e o relatório continuam em português.
- As traduções foram feitas por IA e não foram revisadas por falantes nativos.

### 3. Site mais leve

O trabalho da página no navegador caiu para um terço na aba **Controles** e para menos da metade na aba **Precisão**. Contando também o desenho na tela:

| Aba | Uso do processador, 1.0.1 → 1.0.2 |
| --- | --- |
| Controles, 1 controle | igual |
| Controles, 2 controles | cerca de 20% menor |
| Precisão, em movimento | cerca de 20% menor |
| Precisão, parada | cerca de 45% menor |
| Conectar | cerca de 85% menor |

Medido no PC, com um navegador da mesma família do navegador do PS5.

### 4. Bugs corrigidos no ELF

- **L2 e R2** agora funcionam em controles genéricos que só mandam esses gatilhos como botão.
- **Create + Options no touchpad:** toques curtos em só um dos dois botões não se perdem mais.
- **Controle de PS4 fora de alcance:** os analógicos voltam ao centro depois de 1 s. Antes, a última direção continuava valendo.
- **Controle que desconecta:** o próximo a usar o lugar dele não herda mais o estado antigo.
- **Modo teste:** agora mostra por que terminou.
- **Vigia do log do PS5:** não para mais quando o Bluetooth reinicia.
- Três mensagens de erro do Bluetooth saíam em espanhol. Agora saem no idioma do site.

## Como testar

1. Reinicie o PS5 uma vez. Isso limpa uma conexão do DualSense que tenha ficado presa.
2. Abra o ELF 1.0.2 e confira **Versão 1.0.2** no topo da página.
3. Conecte o controle de PS4. Ligue o DualSense, desligue-o pelo menu do PS5 e ligue de novo com o botão PS.
4. Se ele não voltar no primeiro toque, aperte PS mais uma vez.
5. Se ele ainda falhar, mande o log: **Sistema → Baixar log**.

Se algo piorar, volte para a 1.0.1.

## O que não foi testado

- **Nada foi testado no PS5.** O DualSense de verdade pode se comportar diferente do simulado.
- Não sei qual idioma o navegador do PS5 informa. Se o site abrir no idioma errado, troque em **Sistema → Idioma · Language**.
- Não sei se os avisos na tela do PS5 mostram bem acentos e outros alfabetos.
- Com controles genéricos, o AnyPad ainda usa o Bluetooth quase o tempo todo. Na simulação o DualSense volta, normalmente no segundo toque em PS.

No PC rodaram:

- 318 verificações executando o próprio ELF com o console simulado;
- 537 do DualSense, 644 dos outros consertos e dos idiomas, 91 do leitor do log do PS5 e 24 do ajuste do Bluetooth;
- 83 com o servidor web do próprio ELF aberto num navegador;
- os 29 idiomas em cada aba, na janela do PS5 e na de um celular.

## Conteúdo do pacote

- **AnyPad-PS5-1.0.2.elf**: o programa para o PS5. O SHA-256 está em **SHA256.txt**.
- **Teste-local.html**: a página para abrir num navegador e testar controles do próprio aparelho. Deixe a pasta **idiomas** ao lado dela. Sem a pasta, a página abre em português.
- **fonte**: o módulo C, a página, as traduções, a base binária, os scripts e os testes.
  - O ELF em **fonte/base** é a base da compilação.
  - Parte do programa original só existe compilada.

**Para compilar e testar**, rode `sh fonte/reproduzir.sh` em Linux x86-64. Precisa de GCC 14, binutils, Python 3 e Node.js. O resultado fica em **fonte/work/build**.

Os testes visuais são opcionais e precisam de Playwright e Chromium. Rode dentro de **fonte/work**, depois do `reproduzir.sh`:

- `node build/test-web.cjs`: abre cada aba da página.
- `node build/test-elfweb.cjs`: abre a página servida pelo próprio ELF em vários idiomas.
- `node build/check-lang.cjs`: confere os 29 idiomas (leva uns 6 minutos).

**Para corrigir uma tradução**, edite o arquivo do idioma em **fonte/work/src/lang** e rode `reproduzir.sh` de novo.

## Créditos e licença

O AnyPad original é de **sinfiltros** ([github.com/sinfiltros/AnyPad-PS5](https://github.com/sinfiltros/AnyPad-PS5)), sob a licença GPL-3.0-or-later. Esta é uma versão modificada, distribuída sob a mesma licença.

# AnyPad 1.0 para PS5

Versão experimental para testar no PS5 Slim com firmware 13.60. O painel vem dentro do ELF. A versão 1.0 reaproveita os controles pareados e os ajustes que o AnyPad já salvou.

## Primeiro uso

1. Guarde uma cópia da versão que funciona. Se o AnyPad estiver rodando, encerre em **Sistema → Encerrar AnyPad** antes de abrir a versão nova. Use somente o ELF que está na raiz deste pacote.
2. Reabra o painel e confira **Versão 1.0** no canto superior. Pelo celular, abra o endereço do PS5 na rede local, na porta 8095.
3. Conecte o controle pelo AnyPad. O DualSense ligado diretamente ao console continua usando os ajustes do PS5.

## Como testar a mira

Abra **Precisão → Resposta da mira**. O perfil só muda quando você toca na opção. A escolha vale para todos os controles do AnyPad e fica salva.

| Perfil | Intervalo configurado | O que muda |
| --- | --- | --- |
| Padrão | 4 ms | Mantém a resposta habitual e substitui leituras pendentes pela mais recente. |
| Rápido | 2 ms | Mantém a sensibilidade configurada. Prioriza a primeira volta do analógico direito ao centro. |
| Mira fina | 2 ms | Também prioriza a volta ao centro. Reduz a intensidade dos movimentos pequenos do analógico direito em até cerca de 20% e mantém o alcance na borda. |

Os três perfis dão prioridade ao apertar e soltar dos botões. A curva de Mira fina usa apenas a leitura atual. Nenhum perfil força uma nova frequência no rádio do controle.

- **Para comparar**, marque uma leitura no Padrão depois de movimentar o analógico por alguns segundos. Repita o movimento em Mira fina. A referência fica visível enquanto você testa o mesmo controle. Espere alguns segundos após cada troca. Compare também no jogo, com a mesma sensibilidade e no mesmo cenário.
- **Se a mira continua andando**, solte os dois analógicos, toque em **Medir centro (3 s)** e aguarde. Observe a entrada direita e a saída estimada. Se o desvio persistir em repouso, use **Ajustar centro direito** e confira os valores antes de confirmar. O botão aplica a zona morta medida, anti-zona morta de 0% e alcance de 100% à direita. Anote antes os valores que quiser recuperar. O ajuste preserva o lado esquerdo.
- **Se a mira está sensível demais**, experimente Mira fina com anti-zona morta direita em 0% e alcance em 100%. Se ainda estiver rápida, diminua um pouco a sensibilidade no próprio jogo. Se ficar lenta demais, teste Rápido.
- **Para voltar**, selecione Padrão. Os perfis não desfazem ajustes dos deslizadores. Para reverter esses ajustes, restaure os valores anotados. Se quiser voltar ao ELF anterior, selecione Padrão antes de encerrar o AnyPad, pois as versões anteriores interpretam de outra forma os valores novos de envio.

O modo teste é opcional. Ele mantém o controle em repouso para o PS5 enquanto o painel mostra as entradas. Segure PS por 2 segundos para sair ou use outro controle para clicar em Sair do teste. Saia do modo teste antes de jogar.

## Como interpretar os números

- **Atraso no AnyPad** mede da chegada da leitura ao programa até o fim da chamada de entrega ao PS5. Só inclui os comandos enviados. A referência é uma amostra da média recente.
- **Intervalo entre leituras** mede o tempo entre dados recebidos do controle.
- **QoS do link** é um parâmetro do Bluetooth. O tempo que o jogo e a tela demoram para mostrar o movimento fica fora dessas medições.

O intervalo configurado de 2 ms não garante atraso total de 2 ms nem taxa real de 500 Hz. O controle pode enviar dados com outra frequência. Se as leituras aparecerem em rajadas ou a mira piorar, volte ao Padrão. Em Sistema, você pode gerar um relatório para comparar os resultados.

## Painel e reconexão

O modo de efeitos leves é o padrão no navegador do PS5 quando não há uma preferência salva. O painel reduz as atualizações em repouso, interrompe as consultas de leitura quando está oculto e mantém um histórico limitado de pontos nos gráficos. As opções de aparência ficam em Sistema.

A contagem do DualSense mostra quanto tempo resta de pausa para o controle de PS4. Quando o DualSense já estiver conectado, use **Retomar controle de PS4** para encerrar a pausa antes do fim. O painel não mede o tempo que o DualSense levou para conectar. A rotina de reconexão foi preservada.

## Conteúdo do pacote

- O ELF da raiz é o programa para testar no console.
- **Teste-local.html** é uma cópia da página para abrir como arquivo em um navegador compatível com a Gamepad API. Testa controles do próprio aparelho. Os recursos exclusivos do PS5 aparecem ao acessar o painel servido pelo ELF.
- **fonte** reúne o módulo C, o painel, a base binária fornecida, scripts e testes. O ELF dentro de **fonte/base** é insumo da compilação. Parte do programa original está disponível apenas na forma compilada.

Para reproduzir a compilação em Linux x86-64 com GCC 14, binutils, Python 3 e Node.js recente, rode **sh fonte/reproduzir.sh** na raiz do pacote. O resultado fica em **fonte/work/build**. Os testes executam trechos do ELF com os serviços do console simulados, verificam a página extraída e exercitam a lógica da interface em Node. A validação do navegador real e do controle físico no PS5 continua pendente. O teste visual opcional em **fonte/work/build/test-web.cjs** exige Playwright e Chromium.

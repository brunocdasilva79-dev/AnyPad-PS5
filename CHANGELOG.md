# Histórico de mudanças

## v4

Vou explicar tudo que mudou da 3.0.1 pra cá, pq foi muita coisa.

Testei no meu PS5, mas não dá pra testar todo controle e todo jogo. Então pode ter bug. Se achar, me avisa.

### Giroscópio

- Agora tem giroscópio nos jogos compatíveis. Ainda falta confirmar jogo por jogo.
- Funciona com DualShock 4 (cabo, Bluetooth e o dongle oficial), Switch Pro, Joy-Con e clones, DualShock 3, Steam Controller e controles com sensor HID.
- A calibração de fábrica da Sony e do Switch é lida sozinha.
- Clone com calibração quebrada ou relógio fora do padrão tbm é tratado.
- Cada controle tem seus ajustes: sensibilidade, inverter eixos, zona morta, recentralizar e calibrar.

### Analógicos e gatilhos

- O Switch agora usa a calibração de fábrica e a do usuário, então o analógico fica no centro e vai até o fim.
- Tem um botão novo, **Centralizar analógicos**, na aba Precisão. Serve pra controle que fica torto parado. Fica salvo por controle.
- Arrumei o "Medir centro", que acusava movimento com o analógico parado fora do centro.
- A zona morta não volta mais sozinha quando vc arrasta, e ganhou botões de - e +.
- Melhorei a leitura de controles genéricos que mandam os dados de um jeito diferente.

### Mais controles

- Entraram mais modelos de GameSir, SCUF, Nacon, PowerA, Razer, Victrix, Brook, HORI, Qanba, Mayflash, Flydigi, GuliKit, 8BitDo, MOGA e Manba. A maioria eu não tenho aqui pra testar.
- A busca Bluetooth LE acha mais controles, sem puxar teclado e mouse.
- Controle BLE mais antigo, que recusava o pareamento novo, agora tenta o modo antigo sozinho.
- Xbox por Bluetooth LE ficou mais confiável.
- Corrigi Xbox One S, Series e PowerA no cabo, e clones de DualShock 3.
- Corrigi placas USB com muitas interfaces.

### Botão Home e fliperama

- Controle sem botão Home: **segura SELECT + START por 1 segundo** (no GameCube é Z + START). Não precisa configurar nada.
- Se quiser, dá pra escolher outro botão, uma combinação ou uma sequência. O botão PS dos controles que já têm continua normal.
- Dá pra remapear os botões de cada controle.
- Placa de fliperama com 2 a 4 jogadores: cada lado vira um controle quando aperta um botão.
- A alavanca é reconhecida sozinha depois de 4 movimentos de ponta a ponta.

### Bluetooth, DualSense e atraso

- Mais cuidado pra não derrubar o DualSense, já que o PS5 usa o mesmo chip Bluetooth.
- Controle salvo volta mais fácil quando vc aperta o Home.
- Corrigi botão que ficava preso ou soltava sozinho.
- Se o dongle cair e voltar em até 5 segundos, o jogo nem percebe.
- Reduzi o trabalho com o USB pra diminuir o atraso e os engasgos.
- O DS4 por Bluetooth tem mais chance de entrar no modo completo.

### Overlay (controle na tela)

A versão antiga travou meu GTA 6 e tive que reiniciar. Não tenho o log daquele dia, então **não posso afirmar qual foi a causa**. O que fiz:

- Agora ele só entra **sem nenhum jogo aberto**. Liga, espera aparecer "Pronto" e só depois abre o jogo.
- Se a tela do PS5 não responder em 4 segundos, ele desiste em vez de ficar esperando.
- Não fecha mais controle do próprio PS5.
- Tirei o modo reserva, que era arriscado.
- Se ficar pesado ou o PS5 recusar, ele desliga sozinho.
- No pior caso (tela do jogo trocando sem parar), ele criava umas 15 mil figuras por minuto. Agora são 36.
- O log guarda a memória da tela do PS5 e o motivo quando ele para.

**Ele ainda é experimental. Salve o jogo antes de usar.**

### Página

- **Conectar:** vc escolhe o tipo de controle e vê o passo certo. Se falhar, a página mostra o motivo quando ele aparece no log.
- **Overlay:** 3 passos e o uso de memória.
- **Controles** e **Precisão** ficaram mais simples, e os ajustes avançados ficaram escondidos numa gaveta.
- A aba Controles ficou mais leve (uns 25% menos trabalho no navegador, medido no PC).
- Textos novos em português, inglês e espanhol.
- Dá pra baixar o log completo, o atual e o anterior, com os endereços Bluetooth escondidos.

### Se der problema

Abre o AnyPad **uma vez só**, vai em **Sistema → Baixar log** e me manda o arquivo. Fala qual controle vc usou, se foi no cabo ou Bluetooth, e o jogo.

## v3

A v3 é a maior atualização até agora. A ideia foi fazer funcionar muito mais controle e arrumar o overlay.

Foi testada no meu PS5 Slim (13.60) e não deu kernel panic. Nem todos os controles listados foram testados de verdade. Se algum não funcionar, manda o log (Sistema → Baixar log) que eu olho.

### Overlay

- **Corrigido o overlay que não ligava.** O overlay procurava espaço em uma pasta que ficava cheia e parava no meio. Agora ele limpa os restos de execuções antigas e usa só as pastas certas da interface do PS5.
- **Comunicação mais segura entre as partes do overlay.** O pedido para desenhar por cima do jogo, a confirmação e os logs agora passam por uma conexão interna, em vez de depender de arquivos temporários. O status é salvo em `/data/anypad/overlay.st`, sem arquivo pela metade.
- **Menos chance de derrubar a interface do PS5.** Ajustes na forma como o AnyPad lê e escreve na memória da interface, para evitar que ela caia. A escrita no código agora usa o caminho que o kernel faz, com um plano B antes de qualquer mudança de proteção de memória.
- **Mais firmwares aceitos.** Nenhum firmware é recusado logo de cara. Se o método principal falhar, o programa tenta o próximo antes de desistir.

### Controles Bluetooth genéricos

- **Corrigido o erro de parear repetindo.** Os controles BLE travavam com `connection refused (0x0c)` e `pairing failed: timed out`, porque a busca Bluetooth clássica atrapalhava o pareamento. Agora a busca é cancelada antes de conectar, e se der erro ela se recupera sozinha.
- **Corrigido o travamento de 30 segundos.** Quando o PS5 recusa um controle que não é DualSense, o AnyPad encerra a espera em 0,4 segundo, em vez de travar os controles por 30.
- **Direcional que não ficava preso.** Controles que contam de 0 a 8 no direcional (0 neutro, 1 a 8 as direções) não ficam mais com "cima" travado.
- **L2 e R2 não apertam sozinhos.** Gatilhos parados em `0x80`, `0xFF` ou com ruído pequeno não contam como apertados. Gatilhos invertidos ou centrados também são ajustados.
- **Mais botões reconhecidos.** Pares alternativos do analógico direito (`Z+Rx` e `Rx+Rz`), gatilhos em `Slider+Dial`, e o botão Record (o Share do BLE) agora vira o Create.

### Controles com fio e 2.4 GHz (novo)

- **Xbox por cabo.** Xbox original, Xbox 360, One, One S/X, Elite 1 e 2, Adaptive e Series X|S. O botão Guide vira o PS, e o Share do Series X|S vira o clique do touchpad. Tem vibração.
- **Receptor sem fio do Xbox 360.** Até 4 controles no mesmo receptor, com ligar e desligar detectado.
- **PlayStation.** PS1 e PS2 por adaptador, DualShock 3 e DualShock 4 por cabo, com touchpad e vibração no DS4.
- **Nintendo.** Switch Pro e Joy-Con no grip por cabo, e o adaptador de GameCube com até 4 controles.
- **Dongles 2.4 GHz e XInput.** 8BitDo, GameSir, Flydigi, Gulikit, EasySMX, Machenike e outros, com LED de jogador e vibração.
- **Controles HID genéricos.** Lê o descritor do controle e ignora teclado, mouse e hub. Os arquivos de mapa em `/data/anypad/maps/` continuam funcionando.
- **Vários tipos juntos.** Controles com fio, 2.4 GHz e Bluetooth dividem os mesmos 4 slots, sem brigar entre si.

### Bluetooth

- **Dongle Bluetooth USB externo.** Se o AnyPad achar um dongle USB, ele usa o dongle, sem disputar o rádio interno com o DualSense. Se não achar, volta para o Bluetooth interno. Dá para forçar o interno criando `/data/anypad/btdongle` com `1`.
- **Mais Xbox pelo Bluetooth.** Além dos PIDs oficiais, o AnyPad reconhece alguns PIDs estendidos da Microsoft.
- **Descoberta de controles genéricos.** Controles que se anunciam como gamepad ou remoto são aceitos. Teclado, mouse e fone continuam bloqueados.

### Painel e idiomas

- **Mensagens de overlay mais claras.** Aviso se o overlay passar de 20 segundos sem confirmação, e a diferença entre "esperando o jogo" e "esperando o overlay responder".
- **29 idiomas atualizados.**

### Compatibilidade

- Pensado para o PS5 Fat, Slim e Pro.
- Outros firmwares têm suporte experimental. Só o 13.60 foi testado de verdade.

---

## v2

- **Controle na tela (overlay), em teste.** Dá para ver o controle se mexendo por cima do jogo. Pode ser ligado e desligado na aba Overlay, com o canto, o tamanho e a transparência escolhidos. Segurando L3 + R3 por 1 segundo ele some ou volta.
- **Desenho novo do controle.** Feito em 3D, com sombra e brilho. Os botões acendem, os gatilhos descem quando você aperta e o touchpad mostra a cor do jogador.
- **Aviso de kernel panic.** Uma versão anterior do overlay travou um PS5 com kernel panic. Por isso ele vem desligado.

## 1.0.3

- Menos atraso no controle.
- Corrigido o controle de PS4 e o DualSense não conectarem logo depois de reiniciar o AnyPad.
- Encerramento mais seguro.
- Interface nova no estilo iPhone (iOS 26) e OPPO (ColorOS 16).

## 1.0.2

- Corrigido o DualSense que desconectava e não voltava mais.
- Site mais leve no navegador do PS5.
- Idiomas do painel e dos avisos.

## 1.0.1

- Espaço de código liberado.
- QoS do DS4 sem reserva, para conviver com o DualSense.
- Janelas maiores e vigia do log do sistema.

## 1.0

- Primeira versão com fotos de cada aba do painel.

# AnyPad PS5

Use **controles de PS4 e controles Bluetooth genéricos no PS5**, com um painel web para testar,
medir e ajustar cada controle pelo navegador do PS5 ou pelo celular.

- **Versão:** 1.0.2 (experimental)
- **Console:** PS5 com firmware **13.60** (as versões anteriores rodaram num PS5 Slim)
- **Idiomas do painel:** 29, do português ao japonês
- **Download:** [`release/AnyPad-PS5-1.0.2.elf`](release/AnyPad-PS5-1.0.2.elf)
  (SHA-256 em [`release/SHA256.txt`](release/SHA256.txt)). As versões anteriores,
  [`1.0.1`](release/AnyPad-PS5-1.0.1.elf) e [`1.0`](release/AnyPad-PS5-1.0.elf), continuam na
  mesma pasta.

> ⚠️ **Projeto experimental.** A 1.0.2 ainda não foi testada no PS5: os testes rodaram no PC, com
> o console simulado. Se algo piorar, volte para a 1.0.1.

![Aba Controles no PS5](docs/fotos/ps5-1-controles.png)

## Novidades da 1.0.2

As [notas completas](docs/LEIAME-1.0.2.md) têm os números e o que ainda falta testar.

- **DualSense que desconectava e não ligava mais.** Ao desligar, o DualSense manda uma resposta que
  o PS5 fica esperando, e o AnyPad pegava essa resposta. Agora o AnyPad para de ler o Bluetooth
  quando o PS5 começa a desligar um controle e quando o DualSense volta. Os controles do AnyPad
  param por alguns segundos e voltam sozinhos.
- **29 idiomas** no painel e nos avisos na tela do PS5. O painel abre no idioma do navegador, e dá
  para trocar em **Sistema → Idioma · Language**. As traduções foram feitas por IA e não foram
  revisadas por falantes nativos.
- **Painel mais leve**, principalmente em **Precisão**, em **Conectar** e com dois controles.
- **Bugs corrigidos:** L2/R2 de controles genéricos, toques curtos em Create e Options, analógicos
  presos quando o controle de PS4 sai de alcance e o estado antigo que ficava depois de desconectar.

Antes de testar, **reinicie o PS5 uma vez**: isso limpa uma conexão do DualSense que tenha ficado
presa. Se o DualSense ainda falhar, guarde o log (**Sistema → Baixar log**).

![Painel em inglês, espanhol, japonês e árabe](docs/fotos/idiomas.png)

## Como usar

1. Se uma versão antiga estiver rodando, encerre em **Sistema → Encerrar AnyPad**.
2. Envie `AnyPad-PS5-1.0.2.elf` pelo seu carregador de ELF.
3. Abra o painel no navegador do PS5, ou no celular, pelo endereço do PS5 na rede local, na
   porta **8095**. O topo deve mostrar **Versão 1.0.2**.
4. Conecte o controle em **Conectar → Novo controle**. Para o controle de PS4, tire o cabo,
   segure **SHARE + PS** até a luz piscar e toque em **Buscar controle de PS4**.

Controles já pareados e ajustes salvos por versões anteriores continuam valendo.

## O painel

### Controles
Um cartão por controle: nome, bateria, botões acendendo no desenho, analógicos e gatilhos.
Também traz o **modo teste** (o controle para de mexer no PS5 enquanto você testa; segure PS por
2 s para sair) e a lista de **controles pareados**.

| PS5 | Celular |
| --- | --- |
| ![Modo teste](docs/fotos/ps5-1b-controles-modo-teste.png) | <img src="docs/fotos/celular-1-controles.png" width="260"> |

### Precisão
- **Resposta da mira:** perfis Padrão (4 ms), Rápido (2 ms) e Mira fina.
- **Nota de precisão:** taxa de atualização, intervalo entre leituras, drift no centro,
  circularidade, resolução, leituras em rajada e atraso dentro do AnyPad.
- **Analógicos:** desenho do caminho e "Medir centro (3 s)".
- **Ajuste dos analógicos** por lado: zona morta, anti-zona morta, alcance e ajuste do centro.
- **Gatilhos, botões e vibração.**

![Aba Precisão](docs/fotos/ps5-2-precisao.png)

### Conectar
Busca de controles e ajustes: quem usa o controle, botão do touchpad (Create + Options), taxa do
controle de PS4, envio ao PS5 e ajuste do Bluetooth (Ligado, Máximo ou Desligado). Também cuida
da convivência com o DualSense: o botão **Priorizar DualSense por 30 s** e a pausa automática dos
controles do AnyPad quando o DualSense liga ou desliga, com botão para retomar.

| Ajustes | Pausa para o DualSense |
| --- | --- |
| ![Conectar](docs/fotos/ps5-3-conectar.png) | ![DualSense](docs/fotos/ps5-3b-conectar-dualsense.png) |

### Sistema
Idioma; tema automático, escuro ou claro; efeitos leves ou completos; ver e baixar o log; encerrar
o AnyPad; e **relatório de diagnóstico** com os endereços Bluetooth escondidos.

![Aba Sistema](docs/fotos/ps5-4-sistema.png)

> As fotos foram tiradas no PC: a página veio de dentro do ELF 1.0.2 e os controles são simulados.

## O que melhorou desde o anypad 0.5.5

- **Mais controles funcionando:** genéricos e controle de PS4, que o PS5 agora sempre reconhece.
- **Menos atraso** do controle até o PS5, principalmente na mira.
- **Analógicos ajustáveis de cada lado** e **perfis de mira**.
- **Aba Precisão** para medir e testar tudo.
- **Modo teste** sem mexer no PS5.
- **Site novo:** tema claro e escuro, mais leve no PS5 e funciona no celular.
- **29 idiomas.**
- **Relatório de diagnóstico.**
- **DualSense junto com o AnyPad:** o AnyPad sai da frente quando ele liga ou desliga (ainda em
  teste no console).

## Como funciona

O AnyPad é um payload ELF que roda no PS5. Ele assume o chip Bluetooth USB do console (Marvell
1286:2059), conversa direto com os controles e cria um **controle virtual** que o PS5 enxerga
como um controle comum. Um servidor web pequeno, dentro do próprio ELF, serve o painel, os idiomas
(`/idiomas/en.js`…) e a API (`/api/state`, `/api/precision`, `/api/btsys`…) na porta 8095.

Esta versão é feita **em cima do binário do AnyPad 0.5.5**, sem reconstruir o código original
inteiro:

1. `fonte/work/src/inject.c` tem todo o código novo, em C, compilado sem biblioteca padrão.
2. `link.ld` coloca esse código em espaços livres do ELF, e `build.sh` diz ao linker onde estão
   as funções e variáveis da 0.5.5 que ele usa.
3. `lang/` tem um arquivo de texto por idioma. `lang.py` confere cada um com a página e gera os
   arquivos que vão dentro do ELF.
4. `assemble.py` junta tudo: grava o código novo, troca algumas chamadas do 0.5.5 por saltos para
   ele e embute a página `index.html` comprimida (gzip).

O ELF em `fonte/base/` é a base binária exigida pelo montador.

## Compilar e testar

Precisa de Linux x86-64, **GCC 14**, binutils, Python 3 e Node.js:

```sh
sh fonte/reproduzir.sh
```

O script compila o ELF em `fonte/work/build/` e roda os testes:

- `run_vpad`: executa trechos do ELF de verdade com o chip Bluetooth e os serviços do console
  simulados;
- `run_web` e `test-elfweb.cjs`: ligam o servidor web do próprio ELF no PC e pedem a página e os
  idiomas a ele;
- `test_fx`, `test_klog`, `test_qos`, `test_102` e `test_ds`: testam o código C com ASan/UBSan. O
  `test_ds` desliga e liga um DualSense simulado;
- `check-panel.cjs` e `check-ui.cjs`: testam a lógica da página extraída do ELF.

Com Playwright e Chromium, `node build/check-lang.cjs`, dentro de `fonte/work`, confere os 29
idiomas em cada aba. Para corrigir uma tradução, edite o arquivo do idioma em `fonte/work/src/lang/`
e rode o `reproduzir.sh` de novo.

O ELF 1.0.2 publicado foi compilado com o GCC 14.2 do Ubuntu 24.04. Com ele, o script gera o
mesmo arquivo, byte a byte (confira o SHA-256). Outra versão do GCC pode mudar alguns bytes.

`Teste-local.html` é uma cópia da página que abre direto no navegador e testa controles ligados
ao próprio aparelho (Gamepad API). Deixe a pasta `idiomas/` ao lado dela: sem a pasta, a página abre
em português.

## Estrutura

```
release/              ELF 1.0.2, os anteriores (1.0.1 e 1.0) e os SHA-256
docs/fotos/           fotos do painel
docs/LEIAME-1.0.2.md  notas da versão 1.0.2 (DualSense, idiomas, painel e bugs)
docs/LEIAME-1.0.1.md  notas da versão 1.0.1 (rádio Bluetooth e pausas do DualSense)
docs/LEIAME-1.0.md    notas da versão 1.0 (perfis de mira, números, reconexão)
Teste-local.html      página para testar controles no navegador
idiomas/              traduções usadas pela Teste-local.html
fonte/                código, base binária, scripts e testes
```

## Créditos e licença

O **AnyPad PS5** foi criado por **[sinfiltros](https://github.com/sinfiltros/AnyPad-PS5)**
(X/Twitter: [@elmonomalvad0](https://x.com/elmonomalvad0)). Esta é uma versão modificada,
feita em cima do binário do AnyPad 0.5.5: as mudanças estão em `fonte/work/src/` e são descritas
acima.

Como o original, esta versão é distribuída sob a **GPL-3.0-or-later**. Veja [LICENSE](LICENSE).

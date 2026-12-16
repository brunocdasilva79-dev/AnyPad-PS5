# AnyPad PS5

Use **controles de PS4 e controles Bluetooth genéricos no PS5**, com um painel web para testar,
medir e ajustar cada controle pelo navegador do PS5 ou pelo celular.

- **Versão:** 1.0 (experimental)
- **Console:** PS5 com firmware **13.60** (testado no PS5 Slim)
- **Download:** [`release/AnyPad-PS5-1.0.elf`](release/AnyPad-PS5-1.0.elf)
  (SHA-256 em [`release/SHA256.txt`](release/SHA256.txt))

> ⚠️ **Projeto experimental.** Guarde uma cópia da versão anterior que funcionava antes de trocar.
> A volta do DualSense depois de desligado, com o AnyPad rodando, ainda não foi confirmada no console.

![Aba Controles no PS5](docs/fotos/ps5-1-controles.png)

## Como usar

1. Se uma versão antiga estiver rodando, encerre em **Sistema → Encerrar AnyPad**.
2. Envie `AnyPad-PS5-1.0.elf` pelo seu carregador de ELF.
3. Abra o painel no navegador do PS5, ou no celular, pelo endereço do PS5 na rede local, na
   porta **8095**. O topo deve mostrar **v1.0**.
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
controle de PS4, envio ao PS5, ajuste do Bluetooth e convivência com o DualSense (pausa
automática do controle de PS4 para o DualSense conectar, com botão para retomar).

| Ajustes | Pausa para o DualSense |
| --- | --- |
| ![Conectar](docs/fotos/ps5-3-conectar.png) | ![DualSense](docs/fotos/ps5-3b-conectar-dualsense.png) |

### Sistema
Tema automático, escuro ou claro; efeitos leves ou completos; ver e baixar o log; encerrar o
AnyPad; e **relatório de diagnóstico** com os endereços Bluetooth escondidos.

![Aba Sistema](docs/fotos/ps5-4-sistema.png)

> As fotos foram tiradas no PC: a página veio de dentro do ELF 1.0 e os controles são simulados.

## O que melhorou desde o anypad 0.5.5

- **Mais controles funcionando:** genéricos e controle de PS4, que o PS5 agora sempre reconhece.
- **Menos atraso** do controle até o PS5, principalmente na mira.
- **Analógicos ajustáveis de cada lado** e **perfis de mira**.
- **Aba Precisão** para medir e testar tudo.
- **Modo teste** sem mexer no PS5.
- **Site novo:** tema claro e escuro, mais leve no PS5 e funciona no celular.
- **Relatório de diagnóstico.**
- **DualSense junto com o AnyPad:** agora ele desliga direito (a reconexão ainda está em teste).

## Como funciona

O AnyPad é um payload ELF que roda no PS5. Ele assume o chip Bluetooth USB do console (Marvell
1286:2059), conversa direto com os controles e cria um **controle virtual** que o PS5 enxerga
como um controle comum. Um servidor web pequeno, dentro do próprio ELF, serve o painel e a API
(`/api/state`, `/api/precision`, `/api/btsys`…) na porta 8095.

Esta versão é feita **em cima do binário do AnyPad 0.5.5**, sem reconstruir o código original
inteiro:

1. `fonte/work/src/inject.c` tem todo o código novo, em C, compilado sem biblioteca padrão.
2. `link.ld` coloca esse código em espaços livres do ELF, e `build.sh` diz ao linker onde estão
   as funções e variáveis da 0.5.5 que ele usa.
3. `assemble.py` junta tudo: grava o código novo, troca algumas chamadas do 0.5.5 por saltos para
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
- `test_fx` e `test_klog`: testam o código C com ASan/UBSan;
- `check-panel.cjs` e `check-ui.cjs`: testam a lógica da página extraída do ELF.

Com o GCC 14.2 do Ubuntu, o ELF sai igual ao publicado, menos 26 bytes (ordem de instruções do
compilador e um byte do cabeçalho gzip). O ELF publicado foi feito com o GCC 14.2 do Debian.

`Teste-local.html` é uma cópia da página que abre direto no navegador e testa controles ligados
ao próprio aparelho (Gamepad API).

## Estrutura

```
release/            ELF pronto e SHA-256
docs/fotos/         fotos do painel
docs/LEIAME-1.0.md  notas da versão 1.0 (perfis de mira, números, reconexão)
Teste-local.html    página para testar controles no navegador
fonte/              código, base binária, scripts e testes
```

## Créditos e licença

O **AnyPad PS5** foi criado por **[sinfiltros](https://github.com/sinfiltros/AnyPad-PS5)**
(X/Twitter: [@elmonomalvad0](https://x.com/elmonomalvad0)). Esta é uma versão modificada,
feita em cima do binário fix6 do AnyPad: as mudanças estão em `fonte/work/src/` e são descritas
acima.

Como o original, esta versão é distribuída sob a **GPL-3.0-or-later**. Veja [LICENSE](LICENSE).

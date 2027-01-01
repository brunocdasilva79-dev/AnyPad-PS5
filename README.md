# AnyPad PS5

Esse é um programa pra jogar no PS5 com o controle do PS4 ou com um controle Bluetooth genérico.
Ele tem um painel que abre no navegador do próprio PS5 ou no celular, onde dá pra testar o controle e
deixar do seu jeito.

Funciona no meu PS5 Slim, firmware 13.60.

> ⚠️ **Overlay (controle ao vivo na tela).** Numa versão anterior ele já derrubou o meu PS5 com kernel
> panic, e já travou meu jogo. Na v4 ele mudou bastante, mas continua experimental. Salve o jogo antes
> de ligar, porque ele mexe com a interface do console.

## Baixar

A versão mais nova é a [v4](release/AnyPad-PS5-v4.elf). Testei no meu PS5, mas ela mexe em muita coisa.
Se der problema, pega a [v3](release/AnyPad-PS5-v3.elf) ou a [1.0.3](release/AnyPad-PS5-1.0.3.elf).

Todas estão na pasta `release/`, junto com os [códigos SHA-256](release/SHA256.txt) pra conferir o arquivo.

## O que mudou na v4

- **Giroscópio** nos jogos compatíveis, com ajustes por controle.
- **Analógicos:** calibração do Switch e o botão **Centralizar analógicos**.
- **Mais controles** por cabo, Bluetooth e Bluetooth LE.
- **Botão Home** pra quem não tem: segura SELECT + START por 1 segundo. E dá pra remapear e montar atalhos.
- **Fliperama** com até 4 jogadores na mesma placa.
- **Overlay** refeito pra travar menos e parar sozinho quando algo dá errado.
- **Página nova**, mais simples e mais leve.

A lista completa está no [CHANGELOG](CHANGELOG.md).

![Aba Controles](docs/fotos/v4-ps5-1-controles.jpg)

| Conectar | Overlay |
| --- | --- |
| ![Aba Conectar](docs/fotos/v4-ps5-2-conectar.jpg) | ![Aba Overlay](docs/fotos/v4-ps5-4-overlay.jpg) |

| Precisão | Sistema |
| --- | --- |
| ![Aba Precisão](docs/fotos/v4-ps5-3-precisao.jpg) | ![Aba Sistema](docs/fotos/v4-ps5-5-sistema.jpg) |

No celular:

<p>
<img src="docs/fotos/v4-celular-1-controles.jpg" width="190"> <img src="docs/fotos/v4-celular-2-conectar.jpg" width="190"> <img src="docs/fotos/v4-celular-3-precisao.jpg" width="190"> <img src="docs/fotos/v4-celular-4-overlay.jpg" width="190">
</p>

*As fotos são da página com controles de exemplo, tiradas no computador.*

## Como usar

1. Se tiver um AnyPad antigo aberto, fecha ele em **Sistema → Encerrar AnyPad**. Quem vem da 1.0.2
   precisa reiniciar o PS5 uma vez.
2. Manda o arquivo `.elf` pelo seu carregador de ELF.
3. Abre o painel no navegador do PS5 ou do celular, com o endereço do PS5 na sua rede e a porta **8095**.
4. Vai em **Conectar → Novo controle**. No controle do PS4, tira o cabo, segura **SHARE + PS** até a
   luz piscar e toca em **Buscar controle de PS4**.

Depois disso é só jogar. O que você pareou e ajustou fica salvo.

## O que tem no painel

**Controles:** cada controle com nome, bateria e um desenho que acende quando você aperta os botões. Dali
você ajusta giroscópio, Home e botões. Tem o modo teste, pra mexer sem afetar o PS5 (pra sair, segura o
botão PS por 2 segundos).

**Conectar:** escolhe o tipo do controle e segue o passo. Se a busca falhar, mostra o motivo.

**Precisão:** nota do controle, centralizar os analógicos, zona morta e perfis de mira.

**Overlay:** o controle na tela, por cima do jogo. Ainda em teste.

**Sistema:** idioma, tema, o botão de encerrar e o log completo, já sem os endereços Bluetooth.

O painel fala 29 idiomas. Quem traduziu foi uma IA, então se achar alguma coisa estranha, pode corrigir.

![Painel em inglês, espanhol, japonês e árabe](docs/fotos/idiomas.jpg)

## O que melhorou desde o anypad 0.5.5

Funciona com mais controles, o atraso diminuiu, principalmente na hora de mirar, o painel ficou
novo e mais leve, ganhou os idiomas e o modo teste. A convivência com o DualSense também melhorou, mas
essa ainda não está do jeito que eu queria.

## Pra quem quiser mexer no código

O código da v4 está em [`v4/`](v4). Ele monta o AnyPad em cima do ELF da 3.0.1, que está em
`v4/fonte/base/`. Precisa de Linux x86-64, GCC 14, binutils e Python 3:

```sh
cd v4
python3 fonte/controle31/build.py --cc gcc-14
python3 fonte/controle31/verificar.py
sh fonte/overlay/test/testa.sh
```

Com Node, Playwright e Chrome, `verificar.py --web` testa a página também.

O que vem abaixo é o código da v3, que continua aqui.

O AnyPad roda dentro do PS5, conversa direto com o chip Bluetooth e cria um controle virtual que o
console trata como um controle normal. O código novo está em `fonte/work/src/`, e ele é encaixado em
cima do programa da versão 0.5.5.

Pra compilar precisa de Linux x86-64, GCC 14 (`gcc-14` e `g++`), binutils, Python 3 e Node.js:

```sh
sh fonte/reproduzir.sh
```

Isso gera o ELF em `fonte/work/build/` e roda os testes num console simulado. O overlay fica em
`fonte/overlay/` e já vai compilado; pra refazer, precisa do
[ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk):

```sh
PS5_PAYLOAD_SDK=/caminho/do/sdk sh fonte/overlay/build.sh pasta-de-saida
```

O modelo 3D do controle está em `fonte/arte/`. O arquivo `Teste-local.html` é o painel pra abrir direto
no navegador do computador (deixa as pastas `idiomas/` e `visual/` junto).

## Créditos

Quem criou o AnyPad PS5 foi o [sinfiltros](https://github.com/sinfiltros/AnyPad-PS5)
([@elmonomalvad0](https://x.com/elmonomalvad0) no X). Essa é uma versão modificada em cima do trabalho
dele, e segue a mesma licença, [GPL-3.0-or-later](LICENSE).

O overlay usa o caminho do [ps5-dualsense-overlay](https://github.com/erickdavestech/ps5-dualsense-overlay),
do erickdavestech, que vem do trabalho do porhe911 ([Common FPS](https://github.com/porhe911/Common-FPS-for-PS5))
e do khalifa007 ([SimpleFPS](https://github.com/khalifa007/SimpleFPS)). O carregador e o SDK são do John
Törnblom ([ps5-payload-dev](https://github.com/ps5-payload-dev)). Tudo GPL-3.0-or-later.

A fonte do painel é a [Inter](https://github.com/rsms/inter), com licença SIL OFL 1.1
([visual/OFL.txt](visual/OFL.txt)), e os ícones são da [Lucide](https://lucide.dev), licença ISC.
E o desenho do controle é nosso, feito no Blender.

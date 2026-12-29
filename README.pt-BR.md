<img src="docs/banner.jpg" alt="Maximo vs Army of Zin, port para Xbox 360">

# Maximo vs Army of Zin para Xbox 360

[Read in English](README.md)

Maximo vs Army of Zin saiu para PS2 em 2003 e nunca chegou ao Xbox 360. Este port leva o jogo para lá como um `.xex` nativo. O código do PS2 é convertido para C e compilado para o console, sem emulador rodando por baixo.

Você precisa da sua cópia do jogo. O download é um montador: ele lê a sua ISO e cria a versão de Xbox 360 no seu PC em um ou dois minutos. Aqui não tem nenhum arquivo do jogo.

**[Baixar o montador](../../releases/latest)**

| | |
|---|---|
| ![](docs/ship.jpg) | ![](docs/sea-monster.jpg) |
| ![](docs/village.jpg) | ![](docs/forest.jpg) |
| ![](docs/reef.jpg) | ![](docs/swamp.jpg) |

## O que tem

- 720p, tela larga de verdade, 60 fps. Nas lutas mais cheias pode cair para perto de 50.
- Texturas HD do Panda_Venom.
- Português do Brasil, inglês, francês, alemão e espanhol. O português entra no lugar do italiano. As vozes são em inglês.
- Botões do Xbox na tela, vibração e jogo salvo no dispositivo que você escolher.
- Vídeos com legenda. BACK pula.
- Duas capas e um fundo para o seu painel, na pasta do jogo.

O jogo inteiro foi zerado em um console de verdade.

## O que você precisa

- Um Xbox 360 desbloqueado que abra arquivos `.xex`. Testado com BadAvatar.
- A ISO da versão **europeia**, SLES-51759, feita do seu próprio disco. As versões americana, japonesa e coreana não funcionam.
- Windows 10 ou 11 de 64 bits com 6 GB livres. Não precisa instalar nada.
- 2 GB livres no HD do Xbox.

## Como montar

1. Baixe um dos dois zips na [página de downloads](../../releases/latest) e extraia em um caminho curto, como `C:\Maximo`.
2. Arraste a sua ISO para cima de `MONTAR.bat`.
3. Espere aparecer PRONTO.
4. Copie a pasta `Maximo vs Army of Zin` para a pasta de jogos no HD do Xbox.
5. Abra o `default.xex` no console.

| Arquivo | Texturas HD |
|---|---|
| `maximo-x360-builder-full.zip` | Já vêm junto |
| `maximo-x360-builder-lite.zip` | Não vêm. Baixe na [página do Panda_Venom](https://gbatemp.net/threads/maximo-vs-army-of-zin-usa-hd-remaster.621528/) e ponha o `.7z` ao lado de `MONTAR.bat`, ou jogue sem elas. |

Por favor, não compartilhe a pasta montada. Ela tem o jogo dentro.

## Controles

O jogo mostra em Opções. BACK + START fecha e volta para o painel.

## Problemas

**"Esta ISO não é a europeia"**  
Confira o SHA-1 da sua ISO. Tem que ser `b7b9f37270577c681193507a05a407ef8f65174e`.

**Tela preta no Xenia**  
O port é feito para o console. O Xenia roda, mas não mostra imagem.

**O Windows ou o antivírus reclamou**  
O montador é um script em Python que chama um compilador, e nenhum dos dois tem assinatura. O código está neste repositório e dentro do zip, se quiser ler antes.

**Outra coisa**  
Abra uma [issue](../../issues) com a fase, o que aconteceu e o arquivo `default.log` que fica na pasta do jogo no Xbox.

## Código

Em [`source/fonte`](source/fonte) está o código que vai no zip: o conversor de PS2 para C (`recomp`), a parte que faz o papel do hardware do PS2 (`runtime`) e a parte do Xbox 360 (`xex`). É tudo em Python e C. O compilador e as bibliotecas vêm nos zips.

## Créditos

- **Ryutta**: port, tradução para português do Brasil e testes no console.
- **Panda_Venom**: texturas HD. É por causa delas que o jogo está bonito assim. [Página](https://gbatemp.net/threads/maximo-vs-army-of-zin-usa-hd-remaster.621528/) e [Ko-fi](https://ko-fi.com/pandavenom).
- **Capcom**: o jogo original. Personagem de Susumu Matsushita.
- **[xsdk](https://github.com/xenosworks/xsdk)**: o SDK aberto de Xbox 360 usado aqui.

A lista completa está em [CREDITS.txt](CREDITS.txt).

O código deste port usa a [licença MIT](LICENSE). As partes de terceiros, as texturas HD e o jogo seguem os termos dos seus donos.

Projeto de fã, gratuito, sem ligação com a Capcom ou a Microsoft.

<p align="center"><img src="docs/img/logo.png" alt="Logo do Meda2 ReCore" width="200"></p>

# Meda2 ReCore

O Medabots de Game Boy Advance como jogo nativo de PC, feito a partir da decompilação do jogo, com parte do
conteúdo do [Medabots Expanded](https://github.com/jvsdm/medabots-expansion). O jogo roda como no GBA, então joga
igual, e ganha melhorias opcionais: texto em HD, tela larga, acelerar, vários espaços de save e mods.

O projeto não traz ROM e não emula o GBA. Os dados e os gráficos do jogo vêm da ROM que você fornece. Ela é
conferida uma vez, na primeira execução, e o jogo é preparado a partir dela. Depois disso ele abre direto.

[Read in English](README.md)

## Como começar

**O jeito fácil:** abra a [página de instalação](https://jvsdm.github.io/Meda2ReCore/), escolha a sua ROM e baixe o jogo
pronto para jogar. Tudo acontece no seu navegador e a ROM não sai do seu aparelho.

**Na mão:**

1. Baixe o jogo nos [releases](https://github.com/jvsdm/Meda2ReCore/releases) e descompacte em qualquer lugar:
   `meda2recore-<versão>-win64.zip` para Windows, `meda2recore-<versão>-linux64.tar.gz` para Linux (PC de 64 bits). Os
   dois existem a partir do 1.1-beta-2; o 1.0 é só para Windows (`win32.zip`).
2. Abra o `meda2recore.exe` (no Linux, `./meda2recore`).
3. Escolha o idioma e a sua ROM, ou arraste o arquivo `.gba` para a janela.
4. Opcional: as suas ROMs de Shingata Medarot e Medarot Navi acrescentam os Medabots delas.
5. Opcional: traga um save do Medabots Expanded.

As ROMs aceitas (com o SHA-1 de cada uma) estão no [README](README.md#quick-start). Precisa do Windows 10 ou mais
novo (64 bits), ou de um Linux de 64 bits (Debian 11, Ubuntu 20.04 ou mais novo).

O **Windows Defender** pode reclamar de um exe sem assinatura que ele ainda não conhece. Todo release publica o
`SHA256SUMS.txt` para você conferir o download.

## O que tem

- **Texto**: o do próprio jogo (GBA) ou redesenhado no tamanho da janela (HD).
- **Tela larga** no mapa do campo.
- **Seis espaços de save**, cada um com a sua Regra e uma imagem de onde você salvou.
- **Regras**: KABUTO, KUWAGATA, 2CORE, SHINGATA, NAVI, Expanded e NOVO JOGO+ a partir de um save zerado.
- **Idiomas**: inglês, espanhol, português do Brasil e japonês, trocados na hora.
- **Mods** em arquivos JSON simples: Medabots e Regras novos, sem mexer na ROM.
- **Modo portátil**: um `portable.txt` vazio ao lado do exe guarda tudo na pasta dele.

## Meda2Studio

O editor opcional para fazer mods: mapas, eventos e falas, Medabots, Medalhas, lutas, lojas, músicas, golpes e
Regras. Baixe o `meda2studio-<versão>-win-x64.zip` do mesmo release do jogo.

O Meda2Studio e o Meda2 ReCore andam sempre juntos. Baixe os dois do mesmo release e descompacte no mesmo lugar. O
Studio fica em `meda2recore-<versão>\studio` e acha o jogo na pasta de cima. Se forem de releases diferentes, o
Studio avisa e o Jogar fica desligado. Windows 10 ou mais novo, 64 bits.

O guia (em inglês) está em [docs/wiki](docs/wiki/Home.md). A referência dos mods em português está em
[docs/MODS.pt-BR.md](docs/MODS.pt-BR.md). As mecânicas de batalha, com as contas do jogo, estão em
[docs/BATTLE_MECHANICS.pt-BR.md](docs/BATTLE_MECHANICS.pt-BR.md).

## Código-fonte

O código-fonte está em [`source/`](source/SOURCE.md): a decompilação, o port de PC e as ferramentas. Nada do jogo
vai junto: os mapas e os gráficos são lidos da sua ROM. Dá para compilar o jogo a partir dele (veja o SOURCE.md).
O código do Meda2Studio está em [`studio/`](studio/SOURCE.md).

## Bugs

[Abra uma issue](https://github.com/jvsdm/Meda2ReCore/issues/new). Diga o que você fez, o que esperava e o que
aconteceu, qual ROM usa, qual Regra, e quais pacotes e mods estão ligados.

## Aviso legal

Este repositório e o download não trazem ROM nem parte de uma. Medabots é marca registrada dos seus donos. Este
projeto não tem ligação com eles.

## Créditos

- Os colaboradores do [rommer-gba](https://github.com/rommerhacks/rommer-gba), pela decompilação do Medabots:
  Rokusho Version (licença MIT).
- Simon Tulling (STulling), pelo Medabots Romhacking Toolkit.
- Fontes, ícones de botão, SDL2, cJSON e Lua: veja o [THIRD_PARTY.txt](THIRD_PARTY.txt).

## Uso de IA

Este projeto foi feito com muito uso de IA. A maior parte do código, a engenharia reversa do jogo, a expansão
feita sobre a decompilação e parte dos testes foram feitos por um assistente de IA, dirigido e revisado por jvsdm.

Nenhuma arte foi feita com IA. Parte dos diálogos foi traduzida ou inserida com IA.

Se isso é um problema para você, este projeto não é para você, e tudo bem. Aproveite o que fizer sentido e faça
algo totalmente humano.

## Apoio

Se quiser apoiar o projeto, dá para fazer isso no Ko-fi. Nunca é obrigatório.

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/J2X82BDCEW)

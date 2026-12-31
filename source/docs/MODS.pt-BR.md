# Mods: Medabots novos em arquivos comuns

A versão de PC lê Medabots novos de uma pasta `mods/` ao lado do `meda2recore.exe`. Um mod é uma pasta de arquivos
JSON: sem editar a ROM, sem ferramentas. Um bot de mod pega emprestados os desenhos, o esqueleto e os golpes de um
bot do jogo (a sua `base`) e tem nomes, atributos, paleta, lojas e encontros aleatórios próprios.

(English: [MODS.md](MODS.md).)

## Teste os exemplos

O jogo já vem com `mods/example_ruleset` ligado: a Regra EXEMPLO no NOVO JOGO (2CORE com dois Medabots
extras). Desligue na aba MODS, ou apague a pasta dele.

Copie `mods_example/sample_bot` para `mods/` e abra o jogo. O ESTRELINHA é vendido na loja 3 e aparece de vez em
quando nas lutas aleatórias de Riverview a partir da fase 1 da história. Em Opções, aba MODS, ele aparece na lista.

## A pasta

```
mods/
  meu_mod/
    manifest.json
    bots/
      starfinch.json
      outro_bot.json
```

`manifest.json`:

```json
{ "id": "meu_mod", "name": "Meu Mod", "version": "1.0", "api": 1, "author": "você" }
```

| campo | obrigatório | significado |
|---|---|---|
| `id` | sim | o id do mod (minúsculas, números, `_`; até 31): faça ele seu, `seunome_pacote`, não `meu_mod`; o save guarda os bots pelo id, e dois mods com o mesmo id: o segundo fica desligado |
| `name` | sim | aparece na aba MODS (mostra 18 caracteres) |
| `version` | sim | aparece na aba MODS (mostra 5 caracteres) |
| `api` | sim | `1` |
| `author` | não | |

Cada arquivo em `bots/` é um bot. O nome do arquivo (letras, números, `_`, `-`; até 31) é a chave do bot: o save guarda o
bot pelo id do mod e pela chave, então não renomeie um arquivo depois que alguém já tem as peças dele.

## Um bot

```json
{
  "base": "Noctobat",
  "names": {
    "en-US": { "bot": "STARFINCH", "head": "FINCH BEAK", "right_arm": "WING CUTTER",
               "left_arm": "WING GUARD", "legs": "TALON STEP" },
    "pt-BR": { "bot": "ESTRELINHA", "head": "BICO VELOZ" },
    "es":    { "bot": "PINZÓN" }
  },
  "parts": {
    "head": { "stats": { "armor": 30, "success": 40, "power": 12 } },
    "legs": { "stats": { "armor": 40, "evasion": 35 } }
  },
  "palette": ["#000000", "#101828", "...16 cores ao todo..."],
  "shop": [3],
  "encounters": [ { "area": 0, "from_phase": 1, "chance": 5, "level": 8 } ]
}
```

### `base` (obrigatório)

Um bot do jogo, pelo nome em inglês (`"Noctobat"`, maiúsculas tanto faz) ou pelo número. O bot de mod usa os
desenhos, o esqueleto, as animações e os ataques dele, e parte dos atributos dele. Para ter Medachange, o bot precisa do campo
[`medachange`](MODS.md#medachange-optional) (detalhes em inglês).

### `names` (obrigatório: `en-US`, os cinco)

`bot`, `head`, `right_arm`, `left_arm`, `legs`; no máximo 14 caracteres cada (o nome mais longo do jogo). `pt-BR` e
`es` são opcionais, campo a campo: o que faltar mostra o do `en-US`. Só valem caracteres que a fonte do jogo tem
(letras com acento servem; o `--mod-check` diz qual não serve).

### `parts.<peça>.stats` (opcional)

`<peça>` é `head`, `right_arm`, `left_arm` ou `legs`. Cada campo escrito troca o da base; o resto fica.

Cabeça e braços:

| campo | faixa | significado |
|---|---|---|
| `medal_compat` | 0-29 | compatibilidade de Medalha (uma das 30 do jogo) |
| `technique` | 0-70 | a técnica: a lista do jogo (0-59) ou uma ação do Medarot 3 (60-70, abaixo) |
| `speciality` | 0-7 | a especialidade da peça (as 8 do jogo) |
| `female` | 0-1 | peça feminina |
| `armor` | 1-255 | |
| `success` | 0-255 | |
| `power` | 0-255 | |
| `chain_reaction` | 0-1 | a marca ◎ |
| `uses_or_charge` | 0-255 | cabeça: usos; braços: carga |
| `radiation` | 0-255 | |
| `buy_price` | 0-255 | o preço na loja é isto × 100 |
| `u10`, `u12`-`u15` | 0-255 | bytes de uso desconhecido: mantenha os da base |

Ações do Medarot 3, técnicas 60-70 (só no Meda2 ReCore; nenhuma peça do jogo as tem):

| técnica | nome | o que faz |
|---|---|---|
| 60 | Reflect | Postura, como a do CntrAttk: qualquer golpe no bot é devolvido. Funciona com chance de 50% + sucesso (no máximo 95%). |
| 61 | DmgReduce | Postura: cada golpe perde o poder da peça (sobra pelo menos 1). Mesma chance. |
| 62 | PerfDisabl | Postura: o próximo golpe é anulado e a postura acaba. Mesma chance. |
| 63 | Countdown | Ataque; se acertar, o alvo ganha uma contagem e desliga na próxima ação depois que o tempo acaba. Quanto mais poder, menos tempo (400 / poder). Armadilha, defesa e postura não seguram. |
| 64 | Homesick | Ataque, como o Countdown; enquanto carrega, o alvo pode voltar sem agir (poder / 4 % a cada momento). |
| 65 | ScanClear | O time do alvo perde o bônus do Scout. Pode usar Scout de novo. |
| 66 | ConcealClr | O time do alvo perde o Conceal. Pode usar Conceal de novo. |
| 67 | Buff Clear | O alvo perde os efeitos bons (AutoRecover, Boost, Conceal, Power Up, Iron Wall, proteções contra status) e não ganha nenhum enquanto o status durar (sucesso = o tempo). |
| 68 | StanceBrk | O alvo que defende ou está em postura perde a peça com que faz isso (a cabeça: é derrotado). Senão, falha. |
| 69 | SpdChange | Como o Change: a peça vira uma peça sorteada com Sword, Hammer, Rifle, Chain Gun, Missile, Scout, Shot Trap ou Boost Chrg. |
| 70 | AilChange | O mesmo, para uma peça com Bug, Virus, Thunder, Freeze, Wave, Hold, Fire, Melt, Countdown ou Homesick. |

Pernas:

| campo | faixa | significado |
|---|---|---|
| `medal_compat` | 0-29 | |
| `leg_type` | 100-106 | o tipo de perna |
| `speciality` | 0 | |
| `female` | 0-1 | |
| `armor` | 1-255 | |
| `propulsion`, `evasion`, `defense`, `proximity`, `remoteness` | 0-255 | |
| `buy_price` | 0-255 | preço × 100 |
| `u10`, `u12`-`u15` | 0-255 | mantenha os da base |

### `palette` (opcional)

16 cores `"#RRGGBB"`; a cor 0 é transparente. Sem ela o bot fica com as cores da base. As mesmas 16 cores valem
para as quatro peças, em toda tela (luta, listas, loja). O GBA guarda 5 bits por canal: cores próximas podem sair
iguais.

### `shop` (opcional)

Números de loja 0-14 (os estoques do jogo; o estoque de uma loja muda conforme a história avança). As quatro peças
do bot são vendidas nas linhas que o jogo deixa livres: uma loja mostra quatro linhas, e os estoques 2, 7, 10 e 14
já estão cheios, então um bot posto neles não aparece.

### `encounters` (opcional, até 16)

| campo | faixa | significado |
|---|---|---|
| `area` | 0-191 | o mapa, pelo número: `include/constants/areas.h` (0 = Riverview) |
| `from_phase` | 0-255 | desta fase da história em diante (tabela abaixo) |
| `chance` | 1-100 | % das lutas aleatórias da área |
| `level` | 0-99 | o nível do bot; 0 mantém o do grupo |

A luta é o primeiro grupo aleatório da área com o primeiro adversário trocado pelo bot do mod (os outros
adversários ficam). No NEW GAME+ o nível sobe para o piso do jogo naquele ponto da história. Encontros de mod valem
em todo ruleset (KABUTO, KUWAGATA, 2CORE, SHINGATA, NAVI, Expanded) e no NEW GAME+.

Fases da história:

| fase | a partir de |
|---|---|
| 0 | jogo novo: Riverview, o primeiro Robattle da Erika, os Screws |
| 1 | a Medalha da Nae: o depósito, o Koji, o disfarce de Rubberobo |
| 2 | o Mapa da Cidade: Mt. Odoro, o pântano e a caverna |
| 3 | a carta da Medalha de Morcego: a Ilha Medabot, os torneios, o Castelo da Bruxa |
| 4 | a noite de volta em casa: Medaropolis, Rosewood, os Medalinks |
| 5 | Earthkrono: a estátua do cachorro, o esgoto, a base Rubberobo, a colônia |
| 6 | o pega-pega: o Reino de Kodine no passado, o Cafe Ole |
| 7 | a volta ao presente: o encontro, a Erika sequestrada, a Fortaleza Fiyun |

## Uma Regra

Um mod também pode acrescentar uma Regra à lista de REGRAS do NOVO JOGO (depois das seis do jogo).
`mods/example_ruleset` é uma: 2CORE com dois Medabots extras. Um mod com Regras não precisa da pasta
`bots/`. No `manifest.json`:

```json
"rulesets": [
  {
    "key": "example",
    "name": { "en-US": "EXAMPLE", "pt-BR": "EXEMPLO", "es": "EJEMPLO" },
    "description": { "pt-BR": "2CORE com dois Medabots extras:|uma Regra feita por mod.", "en-US": "..." },
    "base": "2core",
    "bots": ["binario/metalbeetle", "binario/headscissors"]
  }
]
```

| campo | significado |
|---|---|
| `key` | letras minúsculas, dígitos, `_`; até 15. O save guarda a Regra como `mod:<id do mod>:<key>`: não mude depois que houver saves |
| `name` | até 16 caracteres; um texto, ou um por idioma (`en-US` obrigatório) |
| `description` | até 90 caracteres, duas linhas na tela de REGRAS (`|` quebra a linha) |
| `base` | `2core`, `shingata` ou `navi`: a Regra de partida (história, medalhas, encontros fixos; `shingata` e `navi` precisam do pacote) |
| `bots` | chaves de bots dos encontros fixos do Expanded (`data/encounters_new.json`: `core/...`, `shingata/...`, `navi/...`, `binario/...`): todos os grupos de cada um entram junto com os da base. Opcional com `medachange` |
| `medachange` | `drive`: [o Drive paga a Medachange](#medachange-paga-pelo-drive). `gauge`, ou sem o campo: o jeito do jogo, com a barra cheia |

Até 4 Regras por mod, 32 bots por Regra. Um save feito com a Regra de um mod fica travado enquanto o mod estiver
desligado.

### Medachange paga pelo Drive

O jogo pede a barra de Medaforce cheia e uma ação inteira só para transformar. Com `"medachange": "drive"` na Regra:

- Transformar é de graça. Continua precisando das quatro peças do set, nenhuma quebrada.
- A transformação vem na mesma ação de um Drive: MF, Medachange e o Drive. O Medabot fica na forma, acertando ou errando,
  até você escolher voltar. Voltar funciona igual: ele volta e já usa a peça escolhida.
- Cada Drive tem um custo, de 0 a 80 da barra, pago a cada uso. A maioria é de graça. Os fortes custam 20, 40 ou 60. A barra
  mostra quanto vai sair. Com menos que isso, não dá para escolher o Drive ("MF low").
- Com Force Bind ninguém transforma. Quem já está na forma continua nela e usa os Drives.
- Os oponentes transformam em cerca de uma a cada quatro escolhas, se tiverem Medaforce para um Drive. Nunca escolhem um que não
  podem pagar.
- Luta por cabo continua do jeito do jogo.
- A cena do ataque mostra a transformação, cerca de um segundo, e depois o golpe. O movimento segue o `leg_type` da forma,
  que pode ser o do próprio mod. Um Drive sem essa cena (os de apoio, ou com a opção que pula as cenas de batalha) não
  mostra a transformação.

`mods_example/drive_medachange` é a NAVI com essa Regra (precisa do pacote Navi): copie para `mods/` para jogar. O bot de um
mod define o custo dos próprios Drives com o campo `mf` (0 a 80) em `medachange.drives.a`, `.b` e `.c`. Sem o campo, vale o
custo do Drive da forma.

## Ligar e desligar mods

Opções, aba MODS: uma linha por pasta em `mods/`, que liga ou desliga com esquerda / direita (ou A); um mod com erro
fica cinza, com o erro na caixa de mensagem. A escolha fica no `options.ini` (`mods = meu_mod,outro_mod`, na ordem
de carga) e vale a partir da próxima vez que o jogo abrir. Sem linha `mods`, todo mod da pasta fica ligado. Um mod tirado da
pasta continua na linha, e volta como estava. A aba mostra até 200 mods.

## Saves

Há 1672 vagas de bot para mods (os bots do jogo, depois os dos mods, até 2000). Na primeira vez que um save
encontra um bot de mod ele ganha uma vaga, e o save guarda qual bot está em qual vaga. Um mod retirado (ou
desligado) mantém as vagas e as peças no save; as peças ficam escondidas até ele voltar. Um mod cujos bots novos não cabem todos (sem vaga livre, ou o mapa de
vagas do save cheio) não ganha nenhum: fica desligado naquele save, com o motivo na aba MODS. Uma peça que um Medabot do time usa não some: até o mod
voltar ela funciona como a peça do bot da `base` (nome, atributos e visual). Um NEW GAME+ leva as vagas da save
terminada junto com as peças. Não reaproveite a chave de um bot para outro bot.

O save é o "save grande" de 64 KB. Um save de 8 KB do Expanded abre e é convertido (o arquivo antigo fica como
`.8k`). O caminho contrário, um save do PC de volta para 8 KB do GBA, ainda não existe.

## Conferir um mod

```
meda2recore.exe --mod-check mods/meu_mod
```

mostra `ok: N bots` ou o primeiro erro, por exemplo:

| mensagem | o que fazer |
|---|---|
| `manifest.json missing` / `manifest.json: version missing` | criar o arquivo / campo |
| `bots/x.json: invalid JSON at line 3` | vírgula ou aspas fora do lugar nessa linha |
| `bots/x.json: base "Y" is not a bot of the game` | o nome em inglês ou o número da base |
| `bots/x.json: head.technique 99 out of range 0-70` | as tabelas acima |
| `bots/x.json: names.en-US.head is longer than 14 characters` | encurtar |
| `bots/x.json: "★" is not in the pt-BR font` | um caractere que o jogo não desenha |
| `bots/x.json: key repeated` | dois nomes de arquivo que dão a mesma chave (`Big-Bot.json`, `big_bot.json`) |
| `manifest.json: id "x" is also the id of other_folder` | os ids precisam ser únicos |

O próprio jogo mostra a mesma mensagem (em inglês) na aba MODS e abre sem esse mod.

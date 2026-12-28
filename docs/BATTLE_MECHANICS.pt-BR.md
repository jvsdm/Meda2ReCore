# Mecânicas de batalha do Medabots (GBA): como o jogo calcula de verdade

Lido no código de batalha do Meda2 ReCore (a decomp do Rokusho EUA, igual ao jogo original), dezembro de 2026.
Os números das tabelas vêm da ROM.
Versão em inglês: [BATTLE_MECHANICS.md](BATTLE_MECHANICS.md).

Onde o texto diz **lido no código**, a regra está no C, mas ninguém mediu numa luta. O resto foi conferido.

Nomes como aparecem no jogo em pt-BR:
- Tipos de habilidade: **Golpe, Fúria, Tiro, Mira**, Defesa, Cura, Suporte, Impedir.
- Status da peça: TAXA DE ACERTO, POTÊNCIA, ARMADURA, CARGA, RADIAÇÃO.
- Status das pernas: PROPULSÃO, EVASÃO, DEFESA, PROXIMIDADE, DISTÂNCIA.

---

## 1. O resumo em uma tela

1. Toda ação calcula um **acerto**: a peça, a medalha, as pernas e um pouco de sorte.
2. O alvo tenta **esquivar**. A esquiva usa o nível da medalha dele, a compatibilidade dele, a EVASÃO das pernas e sorte. O que ele esquiva sai do acerto.
3. Se sobrou acerto, o alvo tenta **defender**. A defesa usa o nível, a compatibilidade, a DEFESA das pernas e sorte. Defender tira mais do acerto e manda o golpe para a peça mais inteira, nunca a cabeça.
4. **Dano = POTÊNCIA da peça + ¼ do acerto que sobrou** + alguns bônus.
5. Se o acerto for **muito maior** que a esquiva ou a defesa, é **golpe crítico**: não passa por esquiva nem defesa e leva o acerto inteiro para o dano.

Por isso a medalha pesa duas vezes, no acerto e no dano: cada 4 pontos de acerto que sobram viram 1 de dano.

---

## 2. Acerto (quem ataca)

```
acerto = TAXA DE ACERTO da peça
       + compatibilidade × (quantas das 4 peças têm o atributo da medalha)
       + sorte (0 a 7)
       + nível da habilidade da medalha no tipo da peça (Golpe, Fúria, Tiro ou Mira)
       + PROXIMIDADE das pernas (Golpe, Fúria, Defesa, Cura)
         ou DISTÂNCIA das pernas (Tiro, Mira, Suporte, Impedir)
       + extras
```

Os extras:
- **Quebra e Pressão:** a TAXA DE ACERTO da peça conta duas vezes. É o "dobra a taxa de sucesso" da ajuda.
- **Anti-ar contra pernas voadoras, Anti-mar contra pernas de água:** soma 16 vezes a TAXA DE ACERTO da peça.
- **Scout** do próprio time soma; **Conceal** do alvo subtrai.
- Peças **Strengthen** inteiras somam a TAXA DE ACERTO delas.
- **Bug e Virus** no atacante subtraem.

### Scout e Conceal: quanto somam

Os dois usam a conta de sempre das técnicas de suporte:

```
valor = (¼ do acerto do Scout/Conceal + POTÊNCIA da peça) ÷ divisor da peça   (mínimo 1)
```

O acerto aqui é o da seção 2 para a própria peça de Scout/Conceal: TAXA DE ACERTO dela, compatibilidade, sorte, a
habilidade **Suporte** da medalha e a **DISTÂNCIA** das pernas. Medalha de nível alto, com Suporte alto, faz um Scout
bem maior.

- **Scout:** o valor vai para um bônus **do time inteiro** e entra no acerto de **todo ataque** do time.
  - **Acumula:** cada Scout soma de novo, até o teto de **160**.
  - **Não tem duração** no código: fica até o fim da luta. Só cai com a Medaforça Spy Game do inimigo (que também
    soma o mesmo valor ao time de quem usou).
  - Não entra em cura, guarda nem nas outras técnicas de suporte: só no acerto de ataque.
  - A ajuda fala em "Power", mas a POTÊNCIA não muda. O dano sobe só pelo ¼ do acerto a mais.
- **Conceal:** o valor vai para quem usou, só ele. Sai do acerto de **todo ataque contra ele**.
  - Também acumula, até **120**.
  - Some quando aquele Medabot para de funcionar.

Por que "1 Scout e sempre acerta, 3 Scouts e é crítico": o bônus entra antes da esquiva. Um Scout de +30 já cobre a
esquiva de muito alvo; somando 3, o acerto passa da esquiva × 2 (Mira), × 4 (Golpe) ou × 8 (Tiro, Fúria) e vira crítico
(seção 4). Exemplo com números inventados: acerto do Scout 80 e POTÊNCIA 10, divisor 1 → (20 + 10) ÷ 1 = **+30** por Scout.

**Lido no código**, não medido numa luta: a subseção inteira.

A mesma conta vale para **cura, defesa e suporte**. Nessas ações o acerto vira a quantidade: quanto cura, quanto a guarda segura. Veja a seção 6.

### Compatibilidade: o que é e quanto vale

- A medalha tem um **atributo** (Luta, Tiro, Óptico, Bomba, Gravidade...) e um número de **compatibilidade**.
- Cada uma das **4 peças** (cabeça, braços e pernas) tem uma classe. Para cada peça com a mesma classe da medalha, entra **uma vez** o número de compatibilidade.
- Valores da ROM:

| Compatibilidade | Medalhas | Máximo com as 4 peças |
|---|---|---|
| 4 | Kuwagata, Kabuto | +16 |
| 5 | Unicórnio, Cavaleiro, Sereia, Pinguim | +20 |
| 6 | Rato | +24 |
| 7 | Jabuti, Água-viva, Urso, Aranha, Cobra, Rainha, Lula, Fênix, Morcego, Kappa, Coelho, Dragão, Ninja | +28 |
| 8 | Macaco | +32 |
| 9 | Alien | +36 |
| 10 | Fantasma, Camaleão, Diabo, Anjo | +40 |
| 0 | Gato, ?, Botro, ! | nada |

- A compatibilidade vale em **toda ação** e para **qualquer tipo**, inclusive ação de um tipo em que a medalha é fraca.
- Ela entra também **na defesa**, na esquiva e na defesa de quem a usa (seção 3). Um bot com o set combinando acerta mais e é mais difícil de acertar.

### Habilidade da medalha × compatibilidade (o que você disse)

A habilidade do tipo da peça entra sempre, com compatibilidade ou sem. As contas confirmam a sua leitura, com uma ressalva:
- **No começo,** as habilidades são baixas (6 a 10) e a compatibilidade cheia (+16 a +40) vale tanto quanto ou mais que a habilidade. É aí que ela decide.
- **Mais adiante,** a habilidade passa de 50 e chega a 100, e os +16 da Kabuto e da Kuwagata viram detalhe.
- **Golpes difíceis**, com TAXA DE ACERTO baixa, dependem mais de tudo o que soma, e a compatibilidade é um dos poucos bônus fixos.
- **A ressalva:** nas medalhas de compatibilidade 10 (Fantasma, Camaleão, Diabo, Anjo), +40 equivale a 40 níveis de habilidade **e** a 40 pontos de esquiva e de defesa. Aí a diferença dura o jogo inteiro.

Exemplo, um Rifle com TAXA DE ACERTO 40 e pernas com DISTÂNCIA 20:

| Situação | Sem compatibilidade | Kabuto com 4 peças (+16) | Medalha de compat. 10 com 4 peças (+40) |
|---|---|---|---|
| Habilidade Tiro 10 (começo) | ~73 | ~89 (+22%) | ~113 (+55%) |
| Habilidade Tiro 80 | ~143 | ~159 (+11%) | ~183 (+28%) |
| Dano a mais (¼ do acerto) | 0 | até +4 | até +10 |

### Como as habilidades crescem

- **As do jogador:** cada vez que o bot age com uma peça de um tipo, aquele tipo ganha 1 ponto de experiência. A cada 8 pontos, a habilidade sobe 1 nível (máximo 100). Só sobe a do tipo usado. **Lido no código:** o crescimento para quando a **medalha** chega ao nível 100.
- **Medalha nova:** começa com o passo de cada tipo + o passo × (nível ÷ 10). A Kabuto no nível 1, por exemplo, tem Tiro 10, Mira 10, Defesa 6, Suporte 6 e o resto 0.
- **As dos inimigos** não crescem por uso: valem a base do atributo × (nível da medalha ÷ 2), no máximo 100. Um inimigo de nível 20 com base 10 já está no 100. Por isso eles acertam tanto mais adiante.
- **O nível da medalha** sobe com a soma da "experiência" das peças dos inimigos vencidos. É no máximo **1 nível por luta**, e o próximo nível pede (nível + 1) × 100.

---

## 3. Esquiva e defesa (quem é atacado)

O alvo faz duas tentativas, nesta ordem.

### 3.1 Esquiva

```
esquiva = nível da medalha + compatibilidade × peças combinando + sorte (0 a 7) + EVASÃO das pernas
          (− 8 se o bot ainda puder defender)
```

- **Golpe crítico:** se o acerto passar da esquiva multiplicada pelo número abaixo, o golpe entra limpo (seção 4).
- Senão, o acerto **perde a esquiva**. Se chegar a 0, **o golpe errou**.
- **Míssil e Napalm nunca erram**, mesmo com o acerto zerado ("acerto garantido"). Entram só com a POTÊNCIA.

### 3.2 Defesa

Vem depois da esquiva, se o golpe não errou:

```
defesa = nível da medalha + compatibilidade × peças combinando + sorte (0 a 7) + DEFESA das pernas
         (− 8 se o bot ainda puder esquivar)
```

- Também tem golpe crítico, com os mesmos multiplicadores.
- Senão, **só defende se a defesa passar de 31**. Defendendo, o acerto perde a defesa e o golpe vai para a **peça com mais armadura** entre braços e pernas. A cabeça só é atingida se for a única peça inteira.
- Com nível baixo e pernas de DEFESA baixa, o bot quase nunca chega aos 31: ele **não defende**.

### 3.3 O que trava esquiva e defesa

Depois de agir, o bot fica "comprometido" até a **próxima ação** dele. **Lido no código:**

| O bot atacou com | Pode esquivar? | Pode defender? |
|---|---|---|
| Golpe | sim | **não** |
| Fúria | **não** | **não** |
| Tiro | sim | sim |
| Mira | **não** | sim |

Também travam:
- **Thunder e Freeze** (parado): não esquiva nem defende.
- **No Escape:** não esquiva.
- **No Defense:** não defende.

**Quem não pode esquivar nem defender toma golpe crítico de qualquer coisa que acerte.** É o preço da Fúria e de ficar parado.

O "−8" das fórmulas é o outro lado da mesma regra: quem ainda pode fazer as duas coisas tira 8 de cada.

---

## 4. Golpe crítico (o "acerto limpo")

Acontece quando o acerto passa da esquiva (ou da defesa) multiplicada por:

| Tipo do golpe | Multiplicador | Na prática |
|---|---|---|
| Anti-ar / Anti-mar no terreno certo | ×1 | passou, é crítico |
| **Mira** | ×2 | crítico fácil: é a identidade da Mira |
| **Golpe** | ×4 | |
| **Fúria, Tiro** (e o resto) | ×8 | crítico raro, a não ser contra quem está travado |

No crítico, a tela mostra o efeito de crítico, o golpe **não passa por esquiva nem defesa** e o **acerto inteiro** vai para o dano (¼ dele).

---

## 5. Dano

```
dano = POTÊNCIA da peça
     + ¼ do acerto que sobrou (depois da esquiva e da defesa)
     + bônus de suporte do atacante (força geral; de perto em Golpe/Fúria; de longe em Tiro/Mira)
     + metade da PROPULSÃO das pernas (só Fúria)
     + POTÊNCIA de novo (Laser e Raio: "dobra o poder")
     + POTÊNCIA das peças Strengthen inteiras
     − proteção do alvo (Iron Wall etc.)
     − a guarda (se um aliado defendeu com Defesa; seção 6)
```

Depois:
- Dano de 2 ou menos ganha 0 a 3 de sorte.
- Algumas peças dividem o dano por um número próprio, com mínimo 1.
- O dano sai da **armadura da peça atingida**. Peça com armadura 0 quebra. **Cabeça quebrada derruba o Medabot.**

**Em que peça cai**, se ninguém escolheu (sorteio da ROM, em oitavos):

| Peças inteiras | Cabeça | Braço dir. | Braço esq. | Pernas |
|---|---|---|---|---|
| Todas | 1/8 | 2/8 | 2/8 | 3/8 |
| Sem as pernas | 2/8 | 3/8 | 3/8 | — |
| Sem um braço | 1/8 | 3/8 (o que sobrou) | | 4/8 |
| Só a cabeça e as pernas | 3/8 | — | — | 5/8 |
| Só a cabeça e um braço | 4/8 | 4/8 | | — |

### Chain Reaction (◎)

- Com Chain Reaction, se o dano passar da armadura da peça, **o que sobra cai numa outra peça sorteada**, e assim por diante.
- Míssil e Napalm têm ("dano em cadeia").
- Na Forma Bomba (Medaforça) o resto ganha +10 a cada peça.
- Sem Chain Reaction, o dano que passa da armadura se perde.

---

## 6. Defesa de time: Defence, Full Block, Half Block, Counter

### Guarda (Defence, Full Block, Half Block)

- O bot que usa uma dessas fica **de guarda até a próxima ação dele**.
- Quando um **aliado** é atacado, o guarda entra na frente e toma o golpe no lugar dele. O guarda nunca se protege.
- A peça de guarda precisa estar inteira, e o guarda não pode estar com No Defense.
- **Valor da guarda** = (¼ do acerto da ação de guarda + POTÊNCIA da peça), dividido pelo número da peça. Usa a habilidade **Defesa** da medalha.

| Técnica | O que faz com o golpe |
|---|---|
| **Defence** | o dano perde o valor da guarda |
| **Half Block** | anula o golpe se o dano for **menor** que o valor da guarda; senão o dano entra inteiro |
| **Full Block** | anula o golpe inteiro |

### Counter (CntrAttk)

- O bot fica em postura até a próxima ação, e o golpe vai para a peça de Counter.
- Se o dano for **maior** que o valor dela, ele devolve o golpe ao atacante.

---

## 7. Velocidade (quem age primeiro)

- Cada bot tem um **atraso** de 0 a 31. A cada quadro ele anda **32 − atraso**: atraso 0 = velocidade máxima, atraso 31 = quase parado.
- O atraso é recalculado o tempo todo.

**O que soma no atraso:**
- **A ação escolhida:** a CARGA do braço na ida e a RADIAÇÃO na volta. A cabeça vale 6 fixos e a Medaforça, 12.
- **Pernas quebradas:** +6. Quebradas, elas também ficam com metade de todos os status.
- **O terreno** (tabela abaixo).
- **Wave, Hold e Drain Chrg:** + a força do status.

**O que tira do atraso:**
- **Nível da medalha ÷ 10:** nível 50 tira 5.
- **PROPULSÃO das pernas ÷ 20:** 60 de propulsão tira 3.
- **Time** (ficar rápido): a força do status.
- **Peças de Accel Chrg inteiras:** a POTÊNCIA delas.

**Terreno** (atraso por tipo de pernas):

| Pernas | Bom (0) | Médio (6) | 10 | Ruim (12) | Péssimo (14/18) |
|---|---|---|---|---|---|
| Voador | Deserto | Planície | — | Rocha a Interior | Praia / Água |
| Flutuante | — | Deserto, Vale, Bosque, Interior, Água | Planície, Rocha, Selva, Rua, Praia | — | — |
| Multipernas | Vale | Rocha | — | os outros | Rua / Interior |
| Bípede | Bosque | Vale, Selva, Interior | Rocha, Rua | — | Planície, Deserto, Praia, Água |
| Rodas | Interior | Deserto, Rua | Planície | — | Rocha, Vale, Selva, Bosque, Praia, Água |
| Tanque | — | — | — | todos | — |
| Aquático | Água | Praia | — | os outros | Planície / Deserto |

Ids dos campos: 0 Planície, 1 Deserto, 2 Rocha, 3 Vale, 4 Selva, 5 Bosque, 6 Rua, 7 Interior, 8 Praia, 9 Água;
o campo 10 dá 0 para todos.

O tanque "não sofre influência do campo": é 12 sempre, nem bom nem ruim.

### 7.1 Carga e Radiação: a ida e a volta

Ninguém tem "turno". Cada bot faz sempre o mesmo ciclo:

1. **Escolhe a ação** parado na linha de casa.
2. **Ida (CARGA):** anda até a linha de ação, no centro. Chegando lá, age na hora.
3. **Volta (RADIAÇÃO):** anda de volta para casa. Só lá escolhe a próxima ação.

A **radiação é o resfriamento** (o "cooldown"): é o mesmo número, só com o nome da tela da peça (RADIATION).

**Quanto demora cada perna da viagem**
- A distância é a mesma para todos: 64 pixels, nos dois sentidos.
- A cada quadro o bot anda (32 − atraso) dezesseis avos de pixel. Uma perna leva **1024 ÷ (32 − atraso)** quadros (60 quadros = 1 segundo):

| Atraso | Quadros por perna | Aprox. |
|---|---|---|
| 0 | 32 | 0,5 s |
| 8 | 43 | 0,7 s |
| 16 | 64 | 1,1 s |
| 24 | 128 | 2,1 s |
| 28 | 256 | 4,3 s |
| 31 | 1024 | 17 s |

A curva não é reta: os últimos pontos de atraso pesam muito mais que os primeiros. Tirar 4 de atraso de um bot lento (28 → 24) corta a viagem pela metade; num bot rápido (8 → 4) quase não muda.

**O que entra em cada perna**
- **Braço:** na ida soma a CARGA da peça; na volta, a RADIAÇÃO. Uma peça pode ser rápida para ir e lenta para voltar, ou o contrário.
- **Cabeça:** 6 nas duas pernas, seja qual for a peça.
- **Medaforça:** 12 nas duas pernas.
- **Peça escolhida quebrada no caminho:** a ação deixa de somar (o bot fica mais rápido, mas não tem mais o que fazer com ela).
- Tudo o mais da lista acima (terreno, pernas, nível, propulsão, status) vale igual nas duas pernas.
- O atraso é recalculado a cada quadro e fica sempre entre 0 e 31: se a soma passar de 31, o excesso se perde; se as reduções passarem da soma, para em 0.

Exemplo (números inventados): uma peça com carga 10 e radiação 4, pernas bípedes numa Rua (+10), medalha nível 20 (−2), propulsão 40 (−2).
- Ida: 10 + 10 − 2 − 2 = 16 → 64 quadros.
- Volta: 4 + 10 − 2 − 2 = 10 → 47 quadros.

**As técnicas de carga**
- **Boost Chrg** (o "Time"): põe no alvo um bônus que **tira** atraso nas duas pernas.
- **Drain Chrg:** põe no alvo um peso que **soma** atraso; quem usou ganha o mesmo valor como bônus (rouba a velocidade).
- Nas duas, o tamanho é (acerto ÷ 4 + POTÊNCIA) ÷ o divisor da peça, de 1 a 99. A duração vem do acerto: perde 4 a cada 32 quadros, então dura por volta de acerto × 8 quadros.
- **Rapid Chrg:** o alvo corre direto até a próxima linha (a de ação, se estava indo; a de casa, se estava voltando) com o resto da luta parado. Na prática, pula aquela perna inteira.
- **Accel Chrg:** passiva. Enquanto a peça está inteira, tira a POTÊNCIA dela do atraso, nas duas pernas.
- A Stability do alvo bloqueia Boost e Drain Chrg; o Drain Chrg também falha se quem usa tiver Stability.

Lido no código, não medido numa luta: o Rapid Chrg parar o resto da luta enquanto o alvo corre, e a Accel Chrg ser a técnica passiva 0x28.

### 7.2 Número de usos (só a cabeça)

- A cabeça não tem CARGA nem RADIAÇÃO (vale 6 fixo nos dois trechos). No lugar delas, tem o **NÚMERO DE USOS**: quantas vezes ela pode agir **numa luta**.
- O contador enche no começo de cada luta. Não passa de uma luta para a outra.
- O uso é gasto **quando a cabeça age**, lá no centro, não quando a ação é escolhida.
  - Com 0 usos, o menu não deixa escolher a cabeça.
  - Se os usos acabarem durante a ida (por um Use Drain do inimigo, por exemplo), o bot chega ao centro, não age e volta: perde a viagem inteira.
- Cabeça de ação passiva (as que funcionam só de estar equipadas) não gasta uso.
- **Use Drain:** tira usos da cabeça do alvo e passa para quem usou. A quantidade é (acerto ÷ 4 + POTÊNCIA) ÷ o divisor da peça; quem recebe não passa do próprio máximo. Falha se a cabeça do alvo já está em 0.
- Uma Medaforça de recuperação devolve usos de cabeça aos aliados, também até o máximo de cada um.
- A IA de Use Drain só mira bots cuja cabeça ainda tem usos.

---

## 8. Medaforça

- **A barra enche até 80:**
  - ser atingido: +20 (+40 com a habilidade Medaforce Up da medalha);
  - usar Charge MF: metade da barra (a barra toda com Medaforce Up).
- **Quando pode usar:**
  - a 1ª Medaforça, sempre;
  - a 2ª, com a medalha no **nível 30**;
  - a 3ª, com a medalha no **nível 60**;
  - todas só com a **barra cheia**.
- **O acerto da Medaforça** usa a habilidade da medalha no tipo daquela Medaforça.

---

## 9. Em poucas palavras, por tema

- **Acerto:** "A peça diz quanto ela acerta; a medalha diz o quanto você sabe usar aquele tipo de golpe. As pernas ajudam: PROXIMIDADE no golpe de perto, DISTÂNCIA no tiro."
- **Compatibilidade:** "Cada peça com o mesmo atributo da medalha soma a compatibilidade dela. Vale para atacar e para escapar. No começo faz muita diferença; com a medalha experiente, faz menos, a não ser nas medalhas de compatibilidade alta."
- **Habilidade:** "Use o tipo de golpe que você quer melhorar: a cada 8 usos, ele sobe um nível."
- **Esquiva × defesa:** "Primeiro o Medabot tenta sair da frente; o que não deu para esquivar, ele tenta aparar. Aparar joga o golpe na peça mais inteira, nunca na cabeça."
- **Comprometer-se:** "Quem bate com Golpe não consegue se defender até agir de novo. Com Mira, não consegue esquivar. Com Fúria, nenhum dos dois, e qualquer golpe que pegar vira crítico."
- **Crítico:** "Se você acerta muito mais do que o outro consegue esquivar, o golpe entra limpo. A Mira faz isso com muito mais facilidade."
- **Dano:** "O dano é a força da peça mais um quarto do acerto que sobrou. Acertar bem também é bater forte."
- **Laser/Raio, Quebra/Pressão, Míssil/Napalm:** "Laser e Raio dobram a força; Quebra e Pressão dobram a precisão; Míssil e Napalm sempre acertam e passam o dano adiante."
- **Guarda:** "Defence diminui o golpe no aliado; Half Block só para golpe fraco; Full Block para tudo. O guarda fica a postos até agir de novo."
- **Velocidade:** "Pernas com mais propulsão e medalha de nível alto chegam antes. O terreno certo para as pernas faz muita diferença."
- **Medaforça:** "Apanhar enche a Medaforça. A segunda Medaforça abre no nível 30 da medalha; a terceira, no 60."
- **Scout:** "Cada Scout deixa o time inteiro mais certeiro até o fim da luta, e um soma com o outro. Três seguidos e até golpe difícil vira crítico."
- **Conceal:** "Conceal protege só quem usou: fica mais difícil de acertar enquanto ele estiver de pé."
- **Nível do inimigo:** "Inimigos com medalha de nível alto já vêm com as habilidades lá em cima. Não é só a peça que muda."

---

**Carga e radiação**
- "Ninguém espera a vez: cada Medabot vai até o centro, age e volta para casa."
- "A CARGA é o tempo da ida; a RADIAÇÃO, o da volta. É na volta que ele esfria."
- "Num Medabot lento, cada ponto de carga a menos faz muita diferença; num rápido, quase nenhuma."

**Número de usos**
- "A cabeça é poderosa, mas tem poucos usos por luta. Guarde para quando valer."
- "O uso só sai quando a cabeça age. Se alguém roubar os usos no caminho, a viagem foi à toa."

## Onde está no código (Meda2 ReCore)

Os caminhos ficam dentro de [`source/`](../source/SOURCE.md).

| Tema | Arquivo / função |
|---|---|
| Acerto | `src/battle/combat_helpers.c` `calc_battle_action_speed`, `src/battle/action_calc.c` `battle_calc_attack_success` |
| Scout, Conceal | `src/battle/support_skills.c` `scout_apply_bonus` (teto 0xA0), `conceal_apply_evasion` (teto 0x78); valor em `skill_helpers.c` `calc_battle_stat_ratio`; Spy Game em `medaforce_effects.c` `medaforce_spy_game_apply_bonus` |
| Carga, radiação, atraso | `src/battle/bot_movement.c` `bot_calc_move_delay`, `battle_bot_move`; técnicas em `src/battle/support_skills.c` |
| Compatibilidade | `combat_helpers.c` `calc_bot_matching_part_power` |
| Esquiva, defesa, crítico | `action_calc.c` `battle_calculate_turn_speed`, `battle_process_speed_and_action`, `battle_calculate_damage_modifier` |
| O que trava esquiva/defesa | `src/battle/action_script.c` opcodes 0x0B e 0x0E |
| Dano, Half/Full Block, Counter | `action_script.c` `script_op_calc_damage`, opcodes 0x15 a 0x18 |
| Valor da guarda / cura | `src/battle/skill_helpers.c` `calc_battle_stat_ratio`, `src/battle/defend_heal_skills.c` `defence_apply` |
| Chain Reaction | `src/battle/action_steps.c` `attack_hit_check_carry_over` |
| Velocidade e terreno | `src/battle/bot_movement.c`; tabela `gTerrainMoveDelays` (ROM 0x3C4C10) |
| Sorteio da peça | `gRandomPartByIntactClass` (ROM 0x3AF330) |
| Habilidades e nível | `src/battle/battle_sprites.c` `increment_medal_skill_level`, `src/inventory/inventory.c` `medal_add_by_id`, `src/battle/prebattle.c` `battle_check_medal_level_up`, `src/battle/battle_bots.c` (inimigos) |
| Medaforça | `src/battle/closeup_scene.c` `charge_target_medaforce`, `src/battle/action_phase.c` |

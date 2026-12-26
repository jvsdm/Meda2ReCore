# Molde do motor

Um projeto do Studio = a decomp da Rokusho US na branch `main` (Release v1.0, MIT, monta a original) + esta pasta
`overlay/` copiada por cima + os recursos extraídos da ROM do usuário.

- `overlay/tools/scripts/label_data.py`: o stub de dados aceita linhas `.byte`/`.2byte` e `.incbin` de arquivo do
  projeto (escrito na branch `expansion` da decomp, código nosso).

Onde está a decomp limpa nesta máquina: `D:\claude-brain\Medabots\build\scratch\studio_main` (`git archive main` de
`Medabots/motor`, sem `build/`). Distribuição (F8): a decomp entra no pacote do Studio, sem o `baserom.gba`.

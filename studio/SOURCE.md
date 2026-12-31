# Meda2Studio: source code

This folder is the source code of Meda2Studio, the optional mod editor of Meda2 ReCore (commit 72adef8 of its development
repository). It is C# with Avalonia.

| Folder | What it is |
| --- | --- |
| `src/Medabots.Studio/` | The editor: its windows (maps, scripts, Medabots, moves, Medals, shops, battles, music, texts...) |
| `src/Medabots.Data/` | Reading and writing the game's formats and the Native's mods (no UI) |
| `src/Mbtool/` | A command-line tool over the same library |
| `tests/` | The tests |
| `engine/`, `tools/` | The decompilation overlay a project uses, and the packaging scripts |

## Building

You need the [.NET 10 SDK](https://dotnet.microsoft.com/download/dotnet/10.0). From this folder:

```
dotnet build src/Medabots.Studio/Medabots.Studio.csproj -c Release -o out
dotnet test tests/Medabots.Data.Tests
```

Run `out/Meda2Studio.exe`. The Studio edits mods for Meda2 ReCore, and its Play button runs the game: point it
at a Meda2 ReCore of the same version (the release's, or one you built from [`../source`](../source/SOURCE.md)).
It reads the game's data from your own ROM, which is never part of this repository.

## Licence

MIT (see [LICENSE](LICENSE)). The map names come from Simon Tulling's Medabots Romhacking Toolkit, used with his
permission (`src/Medabots.Data/Catalog/map_names.json`). Third-party libraries: see
[THIRD_PARTY.txt](tools/release/THIRD_PARTY.txt).

using System.Buffers.Binary;
using System.Globalization;
using System.Text.Json.Nodes;
using Medabots.Data.Gba;

namespace Medabots.Data.Graphics;

/// <summary>
/// What draws a Medabot of four given parts: the skeleton's molds (gMedabotSpriteNodeDescs, and the Navi's), which
/// nodes are the part layers, each part's list of pieces (g*PartSpriteNodes), their tiles and palettes. From the
/// player's Rokusho ROM (<see cref="FromRom"/>) or from Meda2 ReCore's <c>--rig-dump</c> (<see cref="FromDump"/>:
/// the game as the exe has it, packs and Medachange forms included). Sizes are the screen's: H vertical, W horizontal.
/// </summary>
public sealed class BotRig
{
    public sealed record Mold(int Pv, int Ph, int Jv, int Jh, int Depth, int Sibling, int Child, int H, int W, int Div, int Flags)
    {
        public int PieceH => (Div & 15) > 1 ? H / (Div & 15) : H;

        public int PieceW => (Div >> 4) > 1 ? W / (Div >> 4) : W;
    }

    public sealed record Entry(int Node, int Frame, bool Affine, bool Navi, int Lift = 0)
    {
        public string Key => $"{(Navi ? "navi" : "core")}/{Node}/{Frame}";
    }

    public Dictionary<int, Mold> Core { get; } = [];
    public Dictionary<int, Mold> Navi { get; } = [];

    /// <summary>Part layer node → part kind (0 head, 1 right arm, 2 left arm, 3 legs): its child is the part's root.</summary>
    public Dictionary<int, int> Layers { get; } = [];

    public List<Entry>[] Lists { get; } = [[], [], [], []];
    public Dictionary<string, byte[]> Tiles { get; } = [];
    public Dictionary<string, GbaColor[]> Palettes { get; } = [];
    public GbaColor[]? Family { get; set; }

    /// <summary>The legs' pose column (gLegPartPoseSets).</summary>
    public int LegsColumn { get; set; }

    /// <summary>The entry of a node in the four lists, or null (a node of the tree no part draws).</summary>
    public Entry? EntryOf(int node, out int kind, out int piece)
    {
        for (kind = 0; kind < 4; kind++)
        {
            for (piece = 0; piece < Lists[kind].Count; piece++)
            {
                if (Lists[kind][piece].Node == node)
                {
                    return Lists[kind][piece];
                }
            }
        }

        (kind, piece) = (-1, -1);
        return null;
    }

    /// <summary>The mold that draws node n: the Navi's when its entry says so; a layer's child is its part's root.</summary>
    public Mold? MoldOf(int node)
    {
        var e = EntryOf(node, out _, out _);
        if ((e?.Navi == true ? Navi : Core).TryGetValue(node, out var m) && Layers.TryGetValue(node, out var kind))
        {
            return m with { Child = Lists[kind].Count > 0 ? Lists[kind][0].Node : 0 };
        }

        return m;
    }

    // ---- the Rokusho US ROM ----

    private const int Gba = 0x08000000, Descs = 0x3D1BF8, Families = 0x3BEA14, MiniPalettes = 0x50DEF8, LegSets = 0x3CABF8;
    private static readonly (int At, int Size)[] Rows = [(0x7ED00, 16), (0x7F4A0, 16), (0x7FC40, 16), (0x803E0, 32)];

    // IWRAM part layer → (ROM template, part kind)
    private static readonly Dictionary<int, (int Template, int Kind)> RomLayers = new()
    {
        [0x030052D0] = (0x7ECA0, 0), [0x03005290] = (0x7ECD0, 1), [0x030052B0] = (0x7ECB8, 2), [0x030052F0] = (0x7ECE8, 3),
    };

    /// <summary>The bot whose parts are <paramref name="parts"/> (head, right arm, left arm, legs ids) in the Rokusho US ROM.</summary>
    public static BotRig FromRom(byte[] rom, int[] parts)
    {
        int U32(int at) => BinaryPrimitives.ReadInt32LittleEndian(rom.AsSpan(at));
        var rig = new BotRig { LegsColumn = rom[LegSets + parts[3]] };
        var frames = new Dictionary<int, int>();
        for (var n = 1; n < 64; n++)
        {
            var a = U32(Descs + 4 * n);
            if (RomLayers.TryGetValue(a, out var layer))
            {
                var t = layer.Template;
                rig.Core[n] = new Mold(0, 0, (sbyte)rom[t + 12], (sbyte)rom[t + 13], (sbyte)rom[t + 14], rom[t + 15], 0, 0, 0, 0, 0);
                rig.Layers[n] = layer.Kind;
                continue;
            }

            a -= Gba;
            if (a < 0 || a > rom.Length - 0x18)
            {
                continue;
            }

            rig.Core[n] = new Mold(U32(a + 4), U32(a + 8), (sbyte)rom[a + 12], (sbyte)rom[a + 13], (sbyte)rom[a + 14], rom[a + 15],
                rom[a + 16], rom[a + 18], rom[a + 19], rom[a + 20], rom[a + 21]);
            frames[n] = U32(a) - Gba;
        }

        for (var k = 0; k < 4; k++)
        {
            var (at, sz) = Rows[k];
            for (var i = 0; i < sz / 4; i++)
            {
                var e = U32(at + parts[k] * sz + 4 * i);
                if ((e & 0x3F) == 0)
                {
                    break;
                }

                var entry = new Entry(e & 0x3F, (e >> 6) & 0xFF, ((e >> 14) & 1) == 1, false);
                rig.Lists[k].Add(entry);
                if (!frames.TryGetValue(entry.Node, out var fr) || !rig.Core.TryGetValue(entry.Node, out var m))
                {
                    continue;
                }

                var (t, p) = (U32(fr + 8 * entry.Frame) - Gba, U32(fr + 8 * entry.Frame + 4) - Gba);
                if (t >= 0 && t < rom.Length)
                {
                    rig.Tiles[entry.Key] = rom[t] == 0x10 ? Lz77.Decompress(rom, t) : rom.AsSpan(t, Math.Min(m.PieceW * m.PieceH / 2, rom.Length - t)).ToArray();
                }

                if (p >= 0 && p != t && p < rom.Length - 32)
                {
                    rig.Palettes[entry.Key] = GbaColor.ReadPalette(rom.AsSpan(p), 16);
                }
            }
        }

        rig.Family = GbaColor.ReadPalette(rom.AsSpan(MiniPalettes + rom[Families + parts[0]] * 32), 16);
        return rig;
    }

    // ---- Meda2 ReCore's --rig-dump ----

    /// <summary>The JSON Meda2 ReCore's <c>--rig-dump H,R,L,G FILE</c> writes (platform/pc/port_rig_dump.c).</summary>
    public static BotRig FromDump(string json)
    {
        var j = JsonNode.Parse(json)!.AsObject();
        var rig = new BotRig { LegsColumn = (int)j["legs_column"]! };
        foreach (var (table, into) in new[] { ("core", rig.Core), ("navi", rig.Navi) })
        {
            foreach (var (n, v) in j[table]!.AsObject())
            {
                into[int.Parse(n, CultureInfo.InvariantCulture)] = new Mold((int)v!["pv"]!, (int)v["ph"]!, (int)v["jv"]!, (int)v["jh"]!,
                    (int)v["depth"]!, (int)v["sibling"]!, (int)v["child"]!, (int)v["h"]!, (int)v["w"]!, (int)v["div"]!, (int)v["flags"]!);
            }
        }

        foreach (var (n, kind) in j["layers"]!.AsObject())
        {
            rig.Layers[int.Parse(n, CultureInfo.InvariantCulture)] = (int)kind!;
        }

        var lists = j["lists"]!.AsArray();
        for (var k = 0; k < 4; k++)
        {
            foreach (var e in lists[k]!.AsArray())
            {
                rig.Lists[k].Add(new Entry((int)e!["node"]!, (int)e["frame"]!, (int)e["affine"]! != 0, (int)e["navi"]! != 0, (int?)e["lift"] ?? 0));
            }
        }

        foreach (var (key, hex) in j["tiles"]!.AsObject())
        {
            rig.Tiles[key] = Convert.FromHexString((string)hex!);
        }

        foreach (var (key, cols) in j["palettes"]!.AsObject())
        {
            rig.Palettes[key] = cols!.AsArray().Select(c => new GbaColor((ushort)(int)c!)).ToArray();
        }

        return rig;
    }
}

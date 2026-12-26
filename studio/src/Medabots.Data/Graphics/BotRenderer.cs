using Medabots.Data.Gba;
using Medabots.Data.Maps;

namespace Medabots.Data.Graphics;

/// <summary>
/// Draws a Medabot as the game assembles it (src/engine/sprite_engine.c, render_sprite_node_recursive): the sprite
/// tree from node 1; nodes 3-6 are the part layers whose child is the first piece of the part's list; each node turns
/// and shifts by its pose (<see cref="PoseFrame"/>) and draws its piece with the affine matrix the game sets. The data
/// is a <see cref="BotRig"/>: from the player's Rokusho ROM, or Meda2 ReCore's dump of any bot (packs, Medachange
/// forms). Left side only.
/// </summary>
public sealed class BotRenderer
{
    private const int Families = 0x3BEA14, MiniPalettes = 0x50DEF8;
    private readonly byte[] _rom;
    private readonly Dictionary<string, BotRig> _rigs = [];

    public BotRenderer(byte[] rom) => _rom = rom;

    /// <summary>
    /// One piece as the game puts it in the OAM: its node, top-left corner (y, x; with an affine matrix, of the box
    /// the matrix draws into), size, depth (lower = in front), matrix (8.8; 256,0,0,256 = as drawn), double-size box.
    /// </summary>
    public sealed record Sprite(int Node, int Y, int X, int W, int H, int Z, int Pa, int Pb, int Pc, int Pd, bool Double, bool HFlip, bool VFlip,
        int Kind, int Piece, string TileKey);

    /// <summary>Where a node hangs (screen pixels), how much the nodes above it turn it, and whether the game turns it (a one-piece arm only shifts).</summary>
    public sealed record Joint(double Y, double X, int ParentAngle, bool Turns)
    {
        /// <summary>A move on the screen as the node's own offset (which turns with the nodes above it).</summary>
        public (double Down, double Right) ToLocal(double down, double right)
        {
            var t = -ParentAngle * Math.PI / 32768;
            return ((Math.Cos(t) * down) + (Math.Sin(t) * right), (-Math.Sin(t) * down) + (Math.Cos(t) * right));
        }
    }

    /// <summary>One piece of a part: its skeleton node and size on screen (a Meda2 ReCore mod's bots/&lt;key&gt;/art/&lt;part&gt;_&lt;n&gt;.png is piece n).</summary>
    public sealed record PieceInfo(int Node, int W, int H);

    /// <summary>The rig of a bot of the ROM (head, right arm, left arm, legs ids).</summary>
    public BotRig Rig(int[] parts)
    {
        var key = string.Join(",", parts);
        if (!_rigs.TryGetValue(key, out var rig))
        {
            _rigs[key] = rig = BotRig.FromRom(_rom, parts);
        }

        return rig;
    }

    // ObjAffineSet as the BIOS (mGBA's): only the angle's high 8 bits count
    private static (int Pa, int Pb, int Pc, int Pd) Affine(int rot)
    {
        var theta = ((rot & 0xFFFF) >> 8) / 128.0 * Math.PI;
        var (c, s) = (Math.Cos(theta), Math.Sin(theta));
        return ((short)(int)(c * 256), (short)(int)(-s * 256), (short)(int)(s * 256), (short)(int)(c * 256));
    }

    public List<Sprite> Layout(int[] parts, PoseFrame? pose, int x, int y) => Layout(Rig(parts), pose, x, y);

    /// <summary>
    /// The pieces of the bot of <paramref name="rig"/> with its skeleton at (<paramref name="x"/>, <paramref name="y"/>)
    /// on the left side, in <paramref name="pose"/> (null: the neutral skeleton), front first, as
    /// render_sprite_node_recursive places them.
    /// </summary>
    /// <param name="joints">filled with where each node of the tree hangs, for an editor to turn and shift it</param>
    public static List<Sprite> Layout(BotRig rig, PoseFrame? pose, int x, int y, Dictionary<int, Joint>? joints = null)
    {
        var outList = new List<Sprite>();
        var lift = rig.Lists.SelectMany(l => l).FirstOrDefault(e => e.Navi && e.Lift != 0)?.Lift ?? 0;
        void Rec(int n, int a, int b, int dep, int angle, int guard)
        {
            if (n == 0 || guard > 64 || rig.MoldOf(n) is not { } d)
            {
                return;
            }

            if (n == 1)
            {
                a -= lift << 8; // a Navi bot's legs: the whole bot up to the Medabots' ground line
            }

            var (rot, ov, oh) = pose is null ? (0, 0, 0) : (pose.Rot[n], (int)pose.Down[n], (int)pose.Right[n]);
            var z = Math.Max(0, dep + d.Depth);
            var (dv, dh) = (d.Jv + (ov >> 8), d.Jh + (oh >> 8));
            var src = -angle & 0xFFFF;
            var (pa, pb, pc, pd) = Affine(src);
            var (oa, ob) = (a, b);
            a += pb * dh + pd * dv;
            b += pa * dh + pc * dv;
            var e = rig.EntryOf(n, out var kind, out var piece);
            var vis = e is null || e.Affine;
            joints?.TryAdd(n, new Joint(a / 256.0, b / 256.0, angle, vis));
            if (e is not null && !rig.Layers.ContainsKey(n))
            {
                var (h, w) = (d.PieceH, d.PieceW);
                int ya, xb;
                (int, int, int, int) mat = (256, 0, 0, 256);
                if (vis)
                {
                    src = (src - rot) & 0xFFFF;
                    mat = Affine(src);
                    var (hh, hw) = (d.H >> 1, d.W >> 1);
                    var (dv2, dh2) = (d.Pv - hh, d.Ph - hw);
                    ya = a - (mat.Item2 * dh2 + mat.Item4 * dv2 + (hh << 8));
                    xb = b - (mat.Item1 * dh2 + mat.Item3 * dv2 + (hw << 8));
                }
                else
                {
                    ya = a - (d.Pv << 8);
                    xb = b - (d.Ph << 8);
                }

                var sp = new Sprite(n, ya >> 8, xb >> 8, w, h, z, mat.Item1, mat.Item2, mat.Item3, mat.Item4,
                    vis && ((d.Flags >> 1) & 3) == 3, ((d.Flags >> 5) & 1) == 1, ((d.Flags >> 6) & 1) == 1, kind, piece, e.Key);
                var k = outList.Count;
                while (k > 0 && outList[k - 1].Z > z)
                {
                    k--;
                }

                outList.Insert(k, sp);
            }

            Rec(d.Child, a, b, z, vis ? (short)(rot + angle) : 0, guard + 1);
            Rec(d.Sibling, oa, ob, dep, angle, guard + 1);
        }

        Rec(1, y << 8, x << 8, 200, 0, 0);
        return outList;
    }

    /// <summary>
    /// The Medabot whose parts are <paramref name="parts"/> (head, right arm, left arm, legs ids), or only some kinds;
    /// with <paramref name="palette"/>, every piece in those 16 colours (a Meda2 ReCore mod bot's "palette").
    /// </summary>
    /// <param name="art">a mod's own pictures by (part kind, piece): colour indices, W * H, row by row</param>
    public MapRenderer.Frame Render(int[] parts, bool[]? kinds = null, int size = 128, GbaColor[]? palette = null, PoseFrame? pose = null, int? x = null,
        IReadOnlyDictionary<(int Kind, int Piece), byte[]>? art = null) => Render(Rig(parts), kinds, size, palette, pose, x, art);

    /// <summary>The bot of <paramref name="rig"/>; see the other Render.</summary>
    /// <param name="nodes">size * size: gets the skeleton node whose piece each pixel shows (0 none)</param>
    public static MapRenderer.Frame Render(BotRig rig, bool[]? kinds = null, int size = 128, GbaColor[]? palette = null, PoseFrame? pose = null, int? x = null,
        IReadOnlyDictionary<(int Kind, int Piece), byte[]>? art = null, int? y = null, byte[]? nodes = null)
    {
        // the palette of each part: its first piece with a palette of its own; then the family's (or any)
        var partPal = new GbaColor[4][];
        for (var k = 0; k < 4; k++)
        {
            partPal[k] = rig.Lists[k].Select(e => rig.Palettes.GetValueOrDefault(e.Key)).FirstOrDefault(p => p is not null)!;
        }

        var fallback = rig.Family ?? rig.Palettes.Values.FirstOrDefault() ?? new GbaColor[16];
        var px = new byte[size * size * 4];
        var sprites = Layout(rig, pose, x ?? size / 2, y ?? size * 5 / 8);
        for (var si = sprites.Count - 1; si >= 0; si--) // the first in the OAM is drawn on top
        {
            var sp = sprites[si];
            if (kinds is not null && !kinds[sp.Kind])
            {
                continue;
            }

            var pal = palette ?? rig.Palettes.GetValueOrDefault(sp.TileKey) ?? partPal[sp.Kind] ?? fallback;
            var tiles = rig.Tiles.GetValueOrDefault(sp.TileKey) ?? [];
            var tw = Math.Max(1, sp.W / 8);
            var own = art is not null && art.TryGetValue((sp.Kind, sp.Piece), out var a) && a.Length == sp.W * sp.H ? a : null;
            int Texel(int tx, int ty)
            {
                if (own is not null)
                {
                    return own[ty * sp.W + tx];
                }

                var o = ((ty / 8) * tw + tx / 8) * 32 + (ty % 8) * 4 + (tx % 8) / 2;
                return o < tiles.Length ? ((tx & 1) == 1 ? tiles[o] >> 4 : tiles[o] & 15) : 0;
            }

            void Put(int sx, int sy, int v)
            {
                if (v == 0 || sx < 0 || sy < 0 || sx >= size || sy >= size)
                {
                    return;
                }

                var c = pal[v];
                var o = (sy * size + sx) * 4;
                (px[o], px[o + 1], px[o + 2], px[o + 3]) = (c.B, c.G, c.R, 255);
                if (nodes is not null)
                {
                    nodes[sy * size + sx] = (byte)sp.Node;
                }
            }

            var (bw, bh) = sp.Double ? (sp.W * 2, sp.H * 2) : (sp.W, sp.H);
            for (var yy = 0; yy < bh; yy++)
            {
                for (var xx = 0; xx < bw; xx++)
                {
                    int tx, ty;
                    if (sp.Pa == 256 && sp.Pb == 0 && sp.Pc == 0 && sp.Pd == 256 && !sp.Double)
                    {
                        (tx, ty) = (sp.HFlip ? sp.W - 1 - xx : xx, sp.VFlip ? sp.H - 1 - yy : yy);
                    }
                    else
                    {
                        var (rx, ry) = (xx - bw / 2, yy - bh / 2);
                        tx = ((sp.Pa * rx + sp.Pb * ry) >> 8) + sp.W / 2;
                        ty = ((sp.Pc * rx + sp.Pd * ry) >> 8) + sp.H / 2;
                    }

                    if (tx >= 0 && ty >= 0 && tx < sp.W && ty < sp.H)
                    {
                        Put(sp.X + xx, sp.Y + yy, Texel(tx, ty));
                    }
                }
            }
        }

        return new MapRenderer.Frame(size, size, px);
    }

    /// <summary>The pieces of part <paramref name="kind"/> (0 head, 1 right arm, 2 left arm, 3 legs) of game bot <paramref name="bot"/>, in the game's order.</summary>
    public List<PieceInfo> Pieces(int bot, int kind) => Pieces(Rig([bot, bot, bot, bot]), kind);

    /// <summary>The pieces of part <paramref name="kind"/> of the bot of <paramref name="rig"/>.</summary>
    public static List<PieceInfo> Pieces(BotRig rig, int kind) => rig.Lists[kind]
        .Select(e => rig.MoldOf(e.Node) is { } m ? new PieceInfo(e.Node, m.PieceW, m.PieceH) : new PieceInfo(e.Node, 0, 0)).ToList();

    public MapRenderer.Frame RenderPiece(int bot, int kind, int piece, GbaColor[] palette, byte[]? own = null) =>
        RenderPiece(Rig([bot, bot, bot, bot]), kind, piece, palette, own);

    /// <summary>
    /// Piece <paramref name="piece"/> of part <paramref name="kind"/> alone, at its size, in <paramref name="palette"/>;
    /// with <paramref name="own"/> (colour indices) a mod's picture of it instead.
    /// </summary>
    public static MapRenderer.Frame RenderPiece(BotRig rig, int kind, int piece, GbaColor[] palette, byte[]? own = null)
    {
        var e = rig.Lists[kind][piece];
        var m = rig.MoldOf(e.Node)!;
        var (w, h) = (m.PieceW, m.PieceH);
        var px = new byte[w * h * 4];
        var tiles = own is null ? rig.Tiles.GetValueOrDefault(e.Key) ?? [] : [];
        for (var y = 0; y < h; y++)
        {
            for (var x = 0; x < w; x++)
            {
                int v;
                if (own is not null)
                {
                    v = own.Length == w * h ? own[y * w + x] : 0;
                }
                else
                {
                    var o = ((y / 8) * (w / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2;
                    v = o < tiles.Length ? ((x & 1) == 1 ? tiles[o] >> 4 : tiles[o] & 15) : 0;
                }

                if (v != 0)
                {
                    var c = palette[v];
                    (px[(y * w + x) * 4], px[(y * w + x) * 4 + 1], px[(y * w + x) * 4 + 2], px[(y * w + x) * 4 + 3]) = (c.B, c.G, c.R, 255);
                }
            }
        }

        return new MapRenderer.Frame(w, h, px);
    }

    /// <summary>The four parts of a Medabot of the game (all ids the same).</summary>
    public MapRenderer.Frame Render(int bot, int size = 128, GbaColor[]? palette = null) => Render([bot, bot, bot, bot], null, size, palette);

    /// <summary>The 16 colours of a game Medabot's head (where a mod bot's "palette" starts from).</summary>
    public GbaColor[] HeadPalette(int bot) => HeadPalette(Rig([bot, bot, bot, bot])) ?? GbaColor.ReadPalette(_rom.AsSpan(MiniPalettes + _rom[Families + bot] * 32), 16);

    /// <summary>The 16 colours of a rig's head: its first piece with a palette of its own (null none).</summary>
    public static GbaColor[]? HeadPalette(BotRig rig) => rig.Lists[0].Select(e => rig.Palettes.GetValueOrDefault(e.Key)).FirstOrDefault(p => p is not null);
}

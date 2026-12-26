using System.Diagnostics;
using System.Text.Json.Nodes;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Database;
using Medabots.Data.Graphics;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// A mod's shops (shops/NN.json), like RPG Maker's shop processing: the game's 15 shops on the left (green: the mod
/// changes it) and the mod's new ones (15-255), on the right who opens it (the script and the map that runs it), what
/// the game sells there and, for the mod, its rows: a bot (the game's or the mod's), its own price or the part's, the
/// order, whether the game's rows stay first and whose shopkeeper greets. Each change writes the file at once.
/// </summary>
public sealed class ModShopsWindow : Window
{
    private readonly StudioProject _project;
    private readonly StudioSettings _settings;
    private readonly Action<string> _status;
    private readonly Action<int> _goToArea;
    private readonly string _root = "";
    private readonly List<GameShop> _game = [];
    private readonly MedabotDatabase? _db;
    private readonly BotRenderer? _renderer;
    private readonly List<string> _modBots = [];
    private readonly ListBox _list = new();
    private readonly TextBox _search = new() { PlaceholderText = "Search a bot or a number…" };
    private readonly ContentControl _detail = new();
    private readonly TextBlock _check = new() { TextWrapping = TextWrapping.Wrap };
    private Dictionary<int, List<int>>? _scripts;
    private ProjectSearch? _places;
    private bool _filling;
    private bool _reading;

    public ModShopsWindow() : this(null!, new StudioSettings(), _ => { }, _ => { })
    {
    }

    public ModShopsWindow(StudioProject project, StudioSettings settings, Action<string> status, Action<int> goToArea)
    {
        _project = project;
        _settings = settings;
        _status = status;
        _goToArea = goToArea;
        Title = "Shops (mod) — " + (project?.Name ?? "");
        Width = 1160;
        Height = 780;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        if (project?.Mod is { } mod && project.BaseRomFile is { } romFile && File.Exists(romFile))
        {
            _root = mod.Root;
            var rom = File.ReadAllBytes(romFile);
            _game = ModShops.ReadGame(rom);
            _db = MedabotDatabase.Extract(rom);
            _renderer = new BotRenderer(rom);
            _modBots = [.. ModBots.Files(_root).Keys];
        }

        _search.TextChanged += (_, _) => Fill();
        _list.SelectionChanged += (_, _) =>
        {
            if (!_filling && _list.SelectedItem is ListBoxItem { Tag: int id })
            {
                Show(id);
            }
        };
        var check = new Button { Content = "Check with Meda2 ReCore", HorizontalAlignment = HorizontalAlignment.Stretch };
        check.Click += async (_, _) => await ModCheck();
        var add = new Button { Content = "+ New shop", HorizontalAlignment = HorizontalAlignment.Stretch };
        ToolTip.SetTip(add, "A shop of the mod's own, the first free number from 15 (up to 255): open it with open_shop N in a script");
        add.Click += (_, _) => NewShop();
        var left = new DockPanel { Width = 360, Margin = new Thickness(8) };
        DockPanel.SetDock(_search, Dock.Top);
        DockPanel.SetDock(check, Dock.Bottom);
        DockPanel.SetDock(add, Dock.Bottom);
        DockPanel.SetDock(_check, Dock.Bottom);
        left.Children.Add(_search);
        left.Children.Add(check);
        left.Children.Add(add);
        left.Children.Add(_check);
        left.Children.Add(_list);
        var dock = new DockPanel();
        DockPanel.SetDock(left, Dock.Left);
        dock.Children.Add(left);
        dock.Children.Add(new ScrollViewer { Content = _detail, Padding = new Thickness(10) });
        Content = dock;
        Fill();
    }

    /// <summary>Opens shop id (from Problems).</summary>
    public void Select(int id)
    {
        _search.Text = "";
        if (_list.ItemsSource is List<ListBoxItem> items && items.FirstOrDefault(i => Equals(i.Tag, id)) is { } item)
        {
            _list.SelectedItem = item;
            _list.ScrollIntoView(item);
        }
    }

    private string BotName(int id) => _db is not null && id >= 0 && id < _db.Count ? _db.BotNames.Text(id) : $"bot {id}";

    private string RowName(ShopRow r) => r.ModKey is { } k ? $"[{k}]" : BotName(r.Bot);

    private GameShop? Game(int id) => id < _game.Count ? _game[id] : null;

    /// <summary>The mod's bots whose "shop" names shop id (they come after the rows while the game's rows stay).</summary>
    private List<string> ModBotsIn(int id) => ModBots.Files(_root)
        .Where(f => { try { return ModBots.ShopList(ModBots.Load(f.Value)).Contains(id); } catch (System.Text.Json.JsonException) { return false; } })
        .Select(f => f.Key).ToList();

    private JsonObject? TryLoad(int id)
    {
        if (!File.Exists(ModShops.FileOf(_root, id)))
        {
            return null;
        }

        try
        {
            return ModShops.Load(_root, id);
        }
        catch (System.Text.Json.JsonException)
        {
            return null;
        }
    }

    private void NewShop()
    {
        if (_db is null || ModShops.NextFree(_root) is not (>= 0 and var id))
        {
            return;
        }

        ModShops.Save(_root, id, new JsonObject { ["stock"] = new JsonArray(0) });
        _status($"{Name(id)}: a new shop, one row (pick its bot); open it with open_shop {id} in a script.");
        _search.Text = "";
        Fill();
        Select(id);
    }

    private static string Name(int id) => "shops/" + Path.GetFileName(ModShops.FileOf("", id));

    private void Fill()
    {
        _filling = true;
        var keep = (_list.SelectedItem as ListBoxItem)?.Tag;
        var q = _search.Text?.Trim() ?? "";
        var mine = ModShops.Ids(_root).ToHashSet();
        var items = new List<ListBoxItem>();
        foreach (var id in Enumerable.Range(0, _game.Count).Concat(mine.Where(ModShops.IsNew).Order()))
        {
            var shop = TryLoad(id);
            var rows = ModShops.Effective(Game(id), shop, _db, ModBotsIn(id));
            var text = $"{id:D2}  " + (rows.Count == 0 ? "(nothing)" : string.Join(", ", rows.Take(5).Select(RowName)) + (rows.Count > 5 ? $" +{rows.Count - 5}" : ""));
            if (q.Length > 0 && !text.Contains(q, StringComparison.OrdinalIgnoreCase))
            {
                continue;
            }

            var item = new ListBoxItem { Content = text, Tag = id };
            if (mine.Contains(id))
            {
                item.Foreground = Brushes.LightGreen; // left unset otherwise: a null Foreground draws no text
            }

            items.Add(item);
        }

        _list.ItemsSource = items;
        _list.SelectedItem = items.FirstOrDefault(i => Equals(i.Tag, keep));
        _filling = false;
        if (_game.Count == 0)
        {
            _detail.Content = new TextBlock { Text = "The shops come from your Rokusho (USA) ROM: set it in File → Your original ROM.", TextWrapping = TextWrapping.Wrap };
        }
    }

    // ---- one shop ----

    private void Show(int id)
    {
        var panel = new StackPanel { Spacing = 8 };
        var isNew = ModShops.IsNew(id);
        panel.Children.Add(new TextBlock { Text = $"Shop {id:D2}", FontSize = 20, FontWeight = FontWeight.SemiBold });
        panel.Children.Add(WhoOpens(id));
        var game = Game(id);
        panel.Children.Add(new TextBlock
        {
            Text = isNew
                ? $"The game has shops 00-{ModShops.GameShops - 1:D2} (a shop's stock changes with the story because the scripts open another shop). From {ModShops.GameShops} up to {ModShops.MaxId} they are the mod's: open one with open_shop {id} in a script."
                : $"The game sells here: {(game is { Stock.Length: > 0 } ? string.Join(", ", game.Stock.Select(BotName)) : "nothing")}" +
                  (game?.Stock.Contains(0x20) == true ? $"  ({BotName(0x20)} only as legs)" : ""),
            Opacity = 0.8, TextWrapping = TextWrapping.Wrap,
        });
        var file = ModShops.FileOf(_root, id);
        var changes = new CheckBox { Content = isNew ? $"The mod adds this shop ({Name(id)})" : $"The mod changes this shop ({Name(id)})", IsChecked = File.Exists(file) };
        changes.IsCheckedChanged += (_, _) =>
        {
            if (changes.IsChecked == true)
            {
                // a game's shop starts from its own rows (the bots as the file's, so they can be moved and priced)
                var rows = new JsonArray([.. (game?.Stock ?? [0]).Select(b => (JsonNode)b)]);
                ModShops.Save(_root, id, new JsonObject { ["stock"] = rows });
                _status(isNew ? $"{Name(id)} made: a new shop, one row." : $"{Name(id)} made from the game's shop {id}.");
            }
            else
            {
                ModShops.Remove(_root, id);
                _status(isNew ? $"{Name(id)} deleted: the mod has no shop {id}." : $"{Name(id)} deleted: the game's shop {id} sells.");
            }

            Fill();
            Show(id);
        };
        panel.Children.Add(changes);
        var open = new Button { Content = "Open it now (Meda2 ReCore)" };
        open.Click += async (_, _) => await OpenNow(id);
        open.IsEnabled = !isNew || File.Exists(file);
        panel.Children.Add(new StackPanel
        {
            Orientation = Orientation.Horizontal, Spacing = 8,
            Children = { open, new TextBlock { Text = "a new game of the mod's first ruleset, then this shop opens (the start's \"money\" is the wallet)", Opacity = 0.7, VerticalAlignment = VerticalAlignment.Center, TextWrapping = TextWrapping.Wrap, MaxWidth = 420 } },
        });
        if (File.Exists(file))
        {
            try
            {
                panel.Children.Add(Editor(id, ModShops.Load(_root, id)));
            }
            catch (System.Text.Json.JsonException e)
            {
                panel.Children.Add(new TextBlock { Text = $"{Name(id)}: {e.Message}", Foreground = Brushes.OrangeRed });
            }
        }
        else
        {
            var mods = ModBotsIn(id);
            if (mods.Count > 0)
            {
                panel.Children.Add(new TextBlock { Text = "Then the mod's bots with \"shop\": [" + id + "]: " + string.Join(", ", mods), Opacity = 0.85 });
            }
        }

        _detail.Content = panel;
    }

    private Control WhoOpens(int id)
    {
        var box = new StackPanel { Spacing = 2 };
        if (_project is null)
        {
            return box;
        }

        if (_scripts is null || _places is null)
        {
            box.Children.Add(new TextBlock { Text = "Looking for the scripts that open it…", Opacity = 0.7 });
            if (!_reading)
            {
                _reading = true;
                var story = _project.Story;
                var places = new ProjectSearch(_project);
                _ = Task.Run(() =>
                {
                    var all = ModShops.AllScripts(story.ScriptSource, story.Scripts.Scripts.Count);
                    _ = places.Places;
                    Avalonia.Threading.Dispatcher.UIThread.Post(() =>
                    {
                        (_scripts, _places) = (all, places);
                        if (_list.SelectedItem is ListBoxItem { Tag: int shown })
                        {
                            Show(shown);
                        }
                    });
                });
            }

            return box;
        }

        var scripts = _scripts.GetValueOrDefault(id) ?? [];
        if (scripts.Count == 0)
        {
            box.Children.Add(new TextBlock { Text = "No script of the game opens it.", Opacity = 0.7 });
            return box;
        }

        foreach (var s in scripts.Take(8))
        {
            var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
            var edit = new Button { Content = $"Script {s}", Padding = new Thickness(6, 1) };
            edit.Click += (_, _) => new ScriptEditorWindow(_project, s, "", () => _status($"Script {s} changed.")).Show(this);
            row.Children.Add(edit);
            foreach (var (area, x, y) in (_places.Places.GetValueOrDefault(s) ?? []).Take(4))
            {
                var go = new Button { Content = $"map {area:D3} ({x}, {y})", Padding = new Thickness(6, 1) };
                go.Click += (_, _) =>
                {
                    _goToArea(area);
                    _status($"Map {area:D3}: the NPC or trigger at ({x}, {y}) runs script {s}, which opens shop {id}.");
                };
                row.Children.Add(go);
            }

            box.Children.Add(row);
        }

        return box;
    }

    private Control Editor(int id, JsonObject shop)
    {
        var box = new StackPanel { Spacing = 8 };
        var isNew = ModShops.IsNew(id);
        if (!isNew)
        {
            var keep = new CheckBox { Content = "The game's rows first, then these", IsChecked = ModShops.KeepsGame(shop) };
            ToolTip.SetTip(keep, "Off: these rows are the whole shop. On: the game's rows stay, these come after (and the mod's bots with \"shop\")");
            keep.IsCheckedChanged += (_, _) =>
            {
                if (keep.IsChecked == true)
                {
                    shop["game_stock"] = true;
                }
                else
                {
                    shop.Remove("game_stock");
                }

                Write(id, shop);
                Show(id);
            };
            box.Children.Add(keep);
        }

        var keepers = Enumerable.Range(0, ModShops.GameShops).Select(k => $"shop {k:D2}'s shopkeeper" + (k == (isNew ? 0 : id) ? "  (default)" : "")).ToList();
        var keeper = new ComboBox { ItemsSource = keepers, SelectedIndex = ModShops.Keeper(shop, id), MinWidth = 240 };
        keeper.SelectionChanged += (_, _) =>
        {
            if (keeper.SelectedIndex < 0)
            {
                return;
            }

            if (keeper.SelectedIndex == (isNew ? 0 : id))
            {
                shop.Remove("keeper");
            }
            else
            {
                shop["keeper"] = keeper.SelectedIndex;
            }

            Write(id, shop);
        };
        box.Children.Add(Labelled("Greets you", keeper));
        if (ModShops.KeepsGame(shop) && Game(id) is { Stock.Length: > 0 } g)
        {
            box.Children.Add(new TextBlock { Text = "The game's rows: " + string.Join(", ", g.Stock.Select(BotName)), Opacity = 0.85 });
        }

        var stock = ModShops.Stock(shop);
        box.Children.Add(new TextBlock { Text = $"Rows ({stock.Count} of {ModShops.MaxRows}; the list scrolls past four)", FontWeight = FontWeight.SemiBold, Margin = new Thickness(0, 6, 0, 0) });
        for (var i = 0; i < stock.Count; i++)
        {
            box.Children.Add(Row(id, shop, stock, i));
        }

        var add = new Button { Content = "+ Add a row" };
        add.IsEnabled = stock.Count < ModShops.MaxRows;
        add.Click += (_, _) =>
        {
            stock.Add(0);
            Write(id, shop);
            Show(id);
        };
        box.Children.Add(add);
        if (ModShops.KeepsGame(shop) && ModBotsIn(id) is { Count: > 0 } mods)
        {
            box.Children.Add(new TextBlock { Text = $"Then the mod's bots with \"shop\": [{id}]: " + string.Join(", ", mods), Opacity = 0.85 });
        }

        box.Children.Add(new TextBlock
        {
            Text = "A row sells the part the player picks (head, arms, legs) of that bot. Selling is the game's: any part the player owns, at half its price.",
            Opacity = 0.7, TextWrapping = TextWrapping.Wrap,
        });
        return box;
    }

    private Control Row(int id, JsonObject shop, JsonArray stock, int i)
    {
        var r = ModShops.RowOf(stock[i], _db);
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        row.Children.Add(BotImage(r) ?? (Control)new Border { Width = 64, Height = 64 });
        var bots = Enumerable.Range(0, _db?.Count ?? 0).Select(b => $"{b:D3}  {BotName(b)}").Concat(_modBots.Select(k => $"mod  {k}")).ToList();
        var bot = new ComboBox { ItemsSource = bots, Width = 230, MaxDropDownHeight = 420, VerticalAlignment = VerticalAlignment.Center };
        bot.SelectedIndex = r.ModKey is { } key ? (_modBots.IndexOf(key) is >= 0 and var mk ? (_db?.Count ?? 0) + mk : -1) : r.Bot;
        bot.SelectionChanged += (_, _) =>
        {
            var n = bot.SelectedIndex;
            if (n < 0)
            {
                return;
            }

            JsonNode value = n < (_db?.Count ?? 0) ? n : _modBots[n - (_db?.Count ?? 0)];
            var now = ModShops.RowOf(stock[i], _db).Price; // the price as it is now (Own price may have changed it)
            stock[i] = now > 0 ? new JsonObject { ["bot"] = value, ["price"] = now } : value;
            Write(id, shop);
            Show(id);
        };
        row.Children.Add(bot);
        var own = new CheckBox { Content = "Own price", IsChecked = r.Price > 0, VerticalAlignment = VerticalAlignment.Center };
        var price = new NumericUpDown
        {
            Minimum = 0.01m, Maximum = ModShops.MaxPrice / 100m, Increment = 1, FormatString = "$0.00", Width = 132,
            Value = r.Price > 0 ? r.Price / 100m : 10m, IsEnabled = r.Price > 0, VerticalAlignment = VerticalAlignment.Center,
        };
        ToolTip.SetTip(own, "Off: the part's own price (its buy_price × 100)");
        void SetPrice()
        {
            var b = ModShops.RowOf(stock[i], _db);
            JsonNode value = b.ModKey is { } k ? k : b.Bot;
            var cents = (int)Math.Round((price.Value ?? 10m) * 100m);
            stock[i] = own.IsChecked == true ? new JsonObject { ["bot"] = value, ["price"] = Math.Clamp(cents, 1, ModShops.MaxPrice) } : value;
            Write(id, shop);
        }

        own.IsCheckedChanged += (_, _) =>
        {
            price.IsEnabled = own.IsChecked == true;
            SetPrice();
        };
        price.ValueChanged += (_, _) =>
        {
            if (own.IsChecked == true)
            {
                SetPrice();
            }
        };
        row.Children.Add(own);
        row.Children.Add(price);
        foreach (var (label, tip, move) in new (string, string, int)[] { ("↑", "Up a row", -1), ("↓", "Down a row", 1), ("✕", "Take the row out", 0) })
        {
            var b = new Button { Content = label, Width = 34, HorizontalContentAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
            ToolTip.SetTip(b, tip);
            b.IsEnabled = move == 0 ? stock.Count > 1 || ModShops.KeepsGame(shop) : i + move >= 0 && i + move < stock.Count;
            b.Click += (_, _) =>
            {
                var node = stock[i];
                stock.RemoveAt(i);
                if (move != 0)
                {
                    stock.Insert(i + move, node);
                }

                Write(id, shop);
                Show(id);
            };
            row.Children.Add(b);
        }

        return row;
    }

    private static Control Labelled(string label, Control c)
    {
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        row.Children.Add(new TextBlock { Text = label, Width = 90, VerticalAlignment = VerticalAlignment.Center });
        row.Children.Add(c);
        return row;
    }

    private Image? BotImage(ShopRow r)
    {
        if (_renderer is null || _db is null)
        {
            return null;
        }

        Medabots.Data.Gba.GbaColor[]? palette = null;
        var b = r.Bot;
        if (r.ModKey is { } key && ModBots.Files(_root).TryGetValue(key, out var path))
        {
            var bot = ModBots.Load(path);
            b = Math.Max(0, ModBots.BaseOf(bot, _db));
            palette = ModBots.Palette(bot);
        }

        if (b < 0 || b >= _db.Count)
        {
            return null;
        }

        var frame = _renderer.Render([b, b, b, b], null, 96, palette);
        var image = new Image { Source = MainWindow.ToBitmapAlpha(frame), Width = 64, Height = 64, Stretch = Stretch.Uniform };
        RenderOptions.SetBitmapInterpolationMode(image, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        return image;
    }

    private void Write(int id, JsonObject shop)
    {
        ModShops.Save(_root, id, shop);
        if (_db is not null && ModShops.Check(shop, _db, _modBots.ToHashSet(), id) is { } error)
        {
            _status($"{Name(id)}: {error}");
        }

        Fill();
    }

    /// <summary>A new game of the mod's first ruleset (--playtest, at its start), then shop id opens (--shop).</summary>
    private async Task OpenNow(int id)
    {
        if (_project?.Mod is not { } mod || !File.Exists(_settings.NativeExe))
        {
            _status($"Meda2 ReCore not found ({_settings.NativeExe}): set \"native_exe\" in the Studio's settings.json.");
            return;
        }

        if (mod.FirstRuleset is not { } ruleset)
        {
            _status("The mod has no ruleset in manifest.json: the game has no new game to open the shop in.");
            return;
        }

        await ModCheck();
        if (!_check.Text?.StartsWith("Meda2 ReCore: ok", StringComparison.Ordinal) ?? true)
        {
            _status("The game does not take the mod (see the check under the list): the shop would be the game's.");
            return;
        }

        var (area, x, y) = mod.Start(ruleset) ?? (2, 3, 3);
        var psi = new ProcessStartInfo(_settings.NativeExe)
        {
            WorkingDirectory = Path.GetDirectoryName(_settings.NativeExe)!, UseShellExecute = false,
            ArgumentList = { "--mods", Path.GetDirectoryName(Path.GetFullPath(mod.Root))!, "--playtest", $"mod:{mod.Id}:{ruleset}@{area},{x},{y}", "--shop", $"{id}@{OpenAt}" },
        };
        try
        {
            Process.Start(psi);
            _status($"Shop {id:D2} in Meda2 ReCore (ruleset {ruleset}); its saves go to the playtest folder.");
        }
        catch (System.ComponentModel.Win32Exception ex)
        {
            _status($"Could not start Meda2 ReCore: {ex.Message}");
        }
    }

    private const int OpenAt = 800; // the frame the shop opens: the playtest's map is up

    private async Task ModCheck()
    {
        if (!File.Exists(_settings.NativeExe))
        {
            _check.Text = $"Meda2 ReCore not found ({_settings.NativeExe})";
            return;
        }

        var psi = new ProcessStartInfo(_settings.NativeExe)
        {
            WorkingDirectory = Path.GetDirectoryName(_settings.NativeExe)!, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, ArgumentList = { "--mod-check", _root },
        };
        _check.Text = "Checking…";
        using var p = Process.Start(psi)!;
        var output = p.StandardOutput.ReadToEndAsync();
        _ = p.StandardError.ReadToEndAsync();
        await p.WaitForExitAsync();
        var lines = (await output).Split('\n').Select(l => l.Trim()).Where(l => l.StartsWith("ok", StringComparison.Ordinal) || l.StartsWith("error", StringComparison.Ordinal) || l.StartsWith("shops", StringComparison.Ordinal)).ToList();
        _check.Text = "Meda2 ReCore: " + (lines.Count > 0 ? string.Join("; ", lines) : "no answer");
        _check.Foreground = lines.FirstOrDefault()?.StartsWith("ok", StringComparison.Ordinal) == true ? Brushes.LightGreen : Brushes.Orange;
    }
}

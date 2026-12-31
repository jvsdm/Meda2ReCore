using System.Diagnostics;
using System.Text.Json;
using System.Text.Json.Nodes;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Medabots.Data.Mods;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>
/// A Meda2 ReCore mod's manifest.json (docs/MODS.md: "The folder", "A ruleset", "start", "Where a mod plays"): name,
/// version, author, api; its rulesets (up to 4: key, names, descriptions, base, the Expanded's bots it adds) and how
/// each one's new game begins (map and tile, name entry, player's name and sprite, a scene, the money, a team, Medals, parts).
/// The manifest is edited in place (keys the Studio does not show survive) and written on "Save".
/// </summary>
public sealed class ModSettingsWindow : Window
{
    private readonly StudioProject _project;
    private readonly StudioSettings _settings;
    private readonly Action<string> _status;
    private readonly JsonObject _manifest;
    private readonly TabControl _tabs = new();
    private readonly TextBlock _verdict = new() { TextWrapping = TextWrapping.Wrap, VerticalAlignment = VerticalAlignment.Center };
    private static readonly string[] Bases = ["none", "2core", "shingata", "navi"];
    private static readonly string[] Dirs = ["north", "south", "west", "east"];
    private const int MaxRulesets = 4;

    public ModSettingsWindow() : this(null!, null!, _ => { })
    {
    }

    public ModSettingsWindow(StudioProject project, StudioSettings settings, Action<string> status)
    {
        _project = project;
        _settings = settings;
        _status = status;
        Title = "Mod settings — " + (project?.Name ?? "");
        Width = 1000;
        Height = 820;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        _manifest = project?.Mod?.Manifest ?? new JsonObject();
        var save = new Button { Content = "Save manifest.json" };
        save.Click += async (_, _) => await Save();
        var bar = new DockPanel { Margin = new Thickness(10, 8) };
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { save } };
        DockPanel.SetDock(buttons, Dock.Left);
        bar.Children.Add(buttons);
        _verdict.Margin = new Thickness(12, 0);
        bar.Children.Add(_verdict);
        var dock = new DockPanel();
        DockPanel.SetDock(bar, Dock.Bottom);
        dock.Children.Add(bar);
        dock.Children.Add(_tabs);
        Content = dock;
        if (project?.Mod is not null)
        {
            Fill();
        }
    }

    private void Fill()
    {
        var keep = _tabs.SelectedIndex;
        _tabs.Items.Clear();
        _tabs.Items.Add(new TabItem { Header = "Mod", Content = new ScrollViewer { Content = ModPage() } });
        var rulesets = _manifest["rulesets"] as JsonArray;
        for (var i = 0; rulesets is not null && i < rulesets.Count; i++)
        {
            if (rulesets[i] is JsonObject rs)
            {
                _tabs.Items.Add(new TabItem { Header = $"Ruleset {(string?)rs["key"] ?? "?"}", Content = new ScrollViewer { Content = RulesetPage(rs) } });
            }
        }

        _tabs.SelectedIndex = Math.Clamp(keep, 0, _tabs.ItemCount - 1);
    }

    // ---- the mod ----

    private Control ModPage()
    {
        var p = Page();
        p.Children.Add(Note($"id: {_project.Mod!.Id} (the folder's name and the saves' key: it does not change)"));
        p.Children.Add(Row("Name", Text(_manifest, "name", 18, "shown on the MODS tab (18 characters shown)")));
        p.Children.Add(Row("Version", Text(_manifest, "version", 5, "shown on the MODS tab (5 characters shown)")));
        p.Children.Add(Row("Author", Text(_manifest, "author", 40, "")));
        var api = new ComboBox { ItemsSource = new[] { "1: bots, rulesets, maps", "2: also scenes in Lua (main.lua)" }, SelectedIndex = ((int?)_manifest["api"] ?? 1) >= 2 ? 1 : 0, Width = 320 };
        api.SelectionChanged += (_, _) => _manifest["api"] = api.SelectedIndex + 1;
        p.Children.Add(Row("API", api));
        p.Children.Add(Section("Where the mod plays"));
        p.Children.Add(Note("With rulesets: in its own rulesets. Without: in CUSTOM (2CORE with every mod that has none). \"applies_to\" lists the places " +
                            "instead: CUSTOM and mods' rulesets (mod:<mod id>:<key>), one a line. Empty: the rule above."));
        var applies = new TextBox
        {
            AcceptsReturn = true, Height = 80, Width = 420, HorizontalAlignment = HorizontalAlignment.Left,
            Text = _manifest["applies_to"] is JsonArray a ? string.Join("\n", a.Select(n => (string?)n)) : "",
        };
        applies.TextChanged += (_, _) =>
        {
            var lines = (applies.Text ?? "").Split('\n').Select(l => l.Trim()).Where(l => l.Length > 0).ToList();
            if (lines.Count == 0)
            {
                _manifest.Remove("applies_to");
            }
            else
            {
                _manifest["applies_to"] = new JsonArray(lines.Select(l => (JsonNode)l).ToArray());
            }
        };
        p.Children.Add(applies);
        p.Children.Add(Section("Rulesets"));
        var count = (_manifest["rulesets"] as JsonArray)?.Count ?? 0;
        p.Children.Add(Note($"{count} of {MaxRulesets}. A ruleset is a line of NEW GAME's RULES list: the mod's story, bots and maps play there."));
        var add = new Button { Content = "+ Ruleset", IsEnabled = count < MaxRulesets };
        add.Click += (_, _) =>
        {
            var list = _manifest["rulesets"] as JsonArray ?? (JsonArray)(_manifest["rulesets"] = new JsonArray());
            var keys = list.Select(r => (string?)r?["key"]).ToHashSet();
            var key = "main";
            for (var i = 2; keys.Contains(key); i++)
            {
                key = $"rules{i}";
            }

            list.Add(new JsonObject { ["key"] = key, ["name"] = new JsonObject { ["en-US"] = key.ToUpperInvariant() }, ["base"] = "none" });
            Fill();
            _tabs.SelectedIndex = _tabs.ItemCount - 1;
        };
        p.Children.Add(add);
        return p;
    }

    // ---- a ruleset ----

    private Control RulesetPage(JsonObject rs)
    {
        var p = Page();
        var key = new TextBox { Text = (string?)rs["key"] ?? "", MaxLength = 15, Width = 200, HorizontalAlignment = HorizontalAlignment.Left };
        ToolTip.SetTip(key, "Lower case letters, digits, _; at most 15. Saves keep the ruleset as mod:<mod id>:<key>: do not change it once players have saves.");
        key.TextChanged += (_, _) => rs["key"] = key.Text ?? "";
        p.Children.Add(Row("Key", key));
        p.Children.Add(Section("Name (16 characters) and description (90; \"|\" breaks the line on the RULES screen)"));
        p.Children.Add(PerLanguage(rs, "name", 16));
        p.Children.Add(PerLanguage(rs, "description", 90));
        var baseBox = new ComboBox { ItemsSource = Bases, SelectedIndex = Math.Max(0, Array.IndexOf(Bases, (string?)rs["base"] ?? "none")), Width = 200 };
        baseBox.SelectionChanged += (_, _) => rs["base"] = Bases[Math.Max(0, baseBox.SelectedIndex)];
        p.Children.Add(Row("Base", baseBox));
        var paid = new CheckBox { Content = "Medachange paid by the Drive", IsChecked = (string?)rs["medachange"] == "drive" };
        ToolTip.SetTip(paid, "\"medachange\": \"drive\": transforming is free and comes in the same action as a Drive, which costs its own MF (a mod's bot: the Drives' mf field). Off: a full gauge and a whole action, as in the game.");
        paid.IsCheckedChanged += (_, _) =>
        {
            if (paid.IsChecked == true)
            {
                rs["medachange"] = "drive";
            }
            else
            {
                rs.Remove("medachange");
            }
        };
        p.Children.Add(Row("Rule", paid));
        p.Children.Add(Note("none: a total conversion on 2CORE's tables, the mod brings the rest. 2core / shingata / navi: that ruleset's story, Medals " +
                            "and fixed encounters (shingata and navi need the pack)."));
        p.Children.Add(Row("Bots", List(rs, "bots", "the Expanded's fixed encounters to add, one key a line (core/..., shingata/..., navi/..., binario/...); up to 32")));

        // start
        p.Children.Add(Section("How a new game begins (start)"));
        var start = rs["start"] as JsonObject;
        var on = new CheckBox { Content = "Its own start (off: the base's opening)", IsChecked = start is not null };
        on.IsCheckedChanged += (_, _) =>
        {
            if (on.IsChecked == true)
            {
                rs["start"] ??= new JsonObject();
            }
            else
            {
                rs.Remove("start");
            }

            Fill();
        };
        p.Children.Add(on);
        if (start is not null)
        {
            StartFields(p, start);
        }

        var remove = new Button { Content = "Remove this ruleset…", Margin = new Thickness(0, 16, 0, 0) };
        remove.Click += async (_, _) =>
        {
            if (await Ask($"Remove ruleset {(string?)rs["key"]}? Saves made with it stay locked until a ruleset with that key comes back."))
            {
                (_manifest["rulesets"] as JsonArray)?.Remove(rs);
                Fill();
            }
        };
        p.Children.Add(remove);
        return p;
    }

    private void StartFields(StackPanel p, JsonObject start)
    {
        var map = start["map"] as JsonObject;
        var areas = _project.Areas.Areas.Select(a => (a.Id, Label: $"{a.Id:D3}  {a.Title ?? a.Name}")).ToList();
        var mapOn = new CheckBox { Content = "Starts on a map (off: the base's opening)", IsChecked = map is not null };
        var area = new ComboBox { ItemsSource = areas.Select(a => a.Label).ToList(), Width = 360, MaxDropDownHeight = 500 };
        area.SelectedIndex = map is null ? -1 : areas.FindIndex(a => a.Id == ((int?)map["area"] ?? 0));
        var x = Number(0, 255, (int?)map?["x"] ?? 0);
        var y = Number(0, 255, (int?)map?["y"] ?? 0);
        var dir = new ComboBox { ItemsSource = Dirs, SelectedIndex = Math.Max(0, Array.IndexOf(Dirs, (string?)map?["dir"] ?? "south")), Width = 120 };
        void PutMap()
        {
            if (mapOn.IsChecked != true)
            {
                start.Remove("map");
                return;
            }

            start["map"] = new JsonObject
            {
                ["area"] = area.SelectedIndex >= 0 ? areas[area.SelectedIndex].Id : 0, ["x"] = (int)(x.Value ?? 0), ["y"] = (int)(y.Value ?? 0),
                ["dir"] = Dirs[Math.Max(0, dir.SelectedIndex)],
            };
        }

        mapOn.IsCheckedChanged += (_, _) => PutMap();
        area.SelectionChanged += (_, _) => PutMap();
        x.ValueChanged += (_, _) => PutMap();
        y.ValueChanged += (_, _) => PutMap();
        dir.SelectionChanged += (_, _) => PutMap();
        p.Children.Add(mapOn);
        p.Children.Add(new StackPanel
        {
            Orientation = Orientation.Horizontal, Spacing = 6,
            Children = { area, new TextBlock { Text = "x", VerticalAlignment = VerticalAlignment.Center }, x, new TextBlock { Text = "y", VerticalAlignment = VerticalAlignment.Center }, y, dir },
        });
        p.Children.Add(Note("x, y: the tile (16 px). In the map editor, the last clicked tile is where Play starts the playtest."));

        var nameEntry = new CheckBox { Content = "Name entry first (the player types a name)", IsChecked = (bool?)start["name_entry"] ?? false };
        nameEntry.IsCheckedChanged += (_, _) =>
        {
            if (nameEntry.IsChecked == true)
            {
                start["name_entry"] = true;
            }
            else
            {
                start.Remove("name_entry");
            }
        };
        p.Children.Add(nameEntry);
        p.Children.Add(Row("Player name", Text(start, "player_name", 10, "offered with the name entry, set without it; 10 characters of the game's font")));
        p.Children.Add(Row("Player sprite", OptionalNumber(start, "player_sprite", 0, 65534, "a field sheet: the game's or the mod's sheets/NNN.png (not 255); empty: the base's")));
        p.Children.Add(Row("Scene", OptionalNumber(start, "scene", 0, 4095, "a scene that runs once the player can walk: a game script, or one the mod replaces in Lua; empty: none")));
        p.Children.Add(Row("Money", OptionalNumber(start, "money", 0, 99999, "the wallet in cents (5000 is $50.00); empty: the game's $0")));

        p.Children.Add(Section("Team (up to 3 Medabots, already built)"));
        p.Children.Add(Note("A bot: its number, its name as the game writes it (METABEE) or a key of the Expanded's plan (binario/metalbeetle). " +
                            "A Medal: its number (0-29) or name (kabuto); each Medabot a different one. Parts left empty come from \"bot\"."));
        var team = start["team"] as JsonArray ?? [];
        var teamGrid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*,*,*,*,*"), RowDefinitions = new RowDefinitions("Auto,Auto,Auto,Auto") };
        string[] cols = ["bot", "head", "right_arm", "left_arm", "legs", "medal"];
        for (var c = 0; c < cols.Length; c++)
        {
            var t = new TextBlock { Text = cols[c], FontWeight = FontWeight.Bold, Margin = new Thickness(2) };
            Grid.SetColumn(t, c);
            teamGrid.Children.Add(t);
        }

        var boxes = new TextBox[3, cols.Length];
        void PutTeam()
        {
            var arr = new JsonArray();
            for (var r = 0; r < 3; r++)
            {
                var m = new JsonObject();
                for (var c = 0; c < cols.Length; c++)
                {
                    var v = (boxes[r, c].Text ?? "").Trim();
                    if (v.Length > 0)
                    {
                        m[cols[c]] = int.TryParse(v, out var n) ? n : v;
                    }
                }

                if (m.Count > 0)
                {
                    arr.Add(m);
                }
            }

            if (arr.Count == 0)
            {
                start.Remove("team");
            }
            else
            {
                start["team"] = arr;
            }
        }

        for (var r = 0; r < 3; r++)
        {
            for (var c = 0; c < cols.Length; c++)
            {
                var node = r < team.Count ? team[r]?[cols[c]] : null;
                var box = new TextBox { Text = node?.ToString() ?? "", Margin = new Thickness(2) };
                box.TextChanged += (_, _) => PutTeam();
                boxes[r, c] = box;
                Grid.SetRow(box, r + 1);
                Grid.SetColumn(box, c);
                teamGrid.Children.Add(box);
            }
        }

        p.Children.Add(teamGrid);
        p.Children.Add(Row("Medals", List(start, "medals", "Medals more in the Medals list: number or name, one a line")));
        p.Children.Add(Row("Parts", List(start, "parts", "Medaparts more: a bot (its four) or one part, <bot>/head (right_arm, left_arm, legs), one a line")));
    }

    // ---- fields ----

    private static StackPanel Page() => new() { Spacing = 8, Margin = new Thickness(14) };

    private static TextBlock Section(string text) => new() { Text = text, FontWeight = FontWeight.Bold, Margin = new Thickness(0, 12, 0, 0), TextWrapping = TextWrapping.Wrap };

    private static TextBlock Note(string text) => new() { Text = text, Opacity = 0.7, TextWrapping = TextWrapping.Wrap };

    private static Control Row(string label, Control c) => new DockPanel
    {
        Children = { new TextBlock { Text = label, Width = 120, VerticalAlignment = VerticalAlignment.Center, [DockPanel.DockProperty] = Dock.Left }, c },
    };

    private static NumericUpDown Number(int lo, int hi, int value) => new() { Minimum = lo, Maximum = hi, Value = Math.Clamp(value, lo, hi), FormatString = "0", Width = 120 };

    private static TextBox Text(JsonObject o, string key, int max, string tip)
    {
        var box = new TextBox { Text = o[key] is JsonValue v && v.TryGetValue<string>(out var s) ? s : o[key]?["en-US"]?.ToString() ?? "", MaxLength = max, Width = 360, HorizontalAlignment = HorizontalAlignment.Left };
        if (tip.Length > 0)
        {
            ToolTip.SetTip(box, tip);
        }

        box.TextChanged += (_, _) =>
        {
            var t = box.Text ?? "";
            if (t.Length == 0)
            {
                o.Remove(key);
            }
            else
            {
                o[key] = t;
            }
        };
        return box;
    }

    /// <summary>A number field that may be left empty (the key out of the file).</summary>
    private static TextBox OptionalNumber(JsonObject o, string key, int lo, int hi, string tip)
    {
        var box = new TextBox { Text = o[key]?.ToString() ?? "", Width = 120, HorizontalAlignment = HorizontalAlignment.Left };
        ToolTip.SetTip(box, $"{tip} ({lo}-{hi})");
        box.TextChanged += (_, _) =>
        {
            var t = (box.Text ?? "").Trim();
            if (t.Length == 0)
            {
                o.Remove(key);
            }
            else if (int.TryParse(t, out var n) && n >= lo && n <= hi)
            {
                o[key] = n;
            }
        };
        return box;
    }

    /// <summary>A list of numbers or names, one a line.</summary>
    private static TextBox List(JsonObject o, string key, string tip)
    {
        var box = new TextBox
        {
            AcceptsReturn = true, Height = 70, Width = 360, HorizontalAlignment = HorizontalAlignment.Left,
            Text = o[key] is JsonArray a ? string.Join("\n", a.Select(n => n?.ToString())) : "",
        };
        ToolTip.SetTip(box, tip);
        box.TextChanged += (_, _) =>
        {
            var lines = (box.Text ?? "").Split('\n').Select(l => l.Trim()).Where(l => l.Length > 0).ToList();
            if (lines.Count == 0)
            {
                o.Remove(key);
            }
            else
            {
                o[key] = new JsonArray(lines.Select(l => int.TryParse(l, out var n) ? (JsonNode)n : l).ToArray());
            }
        };
        return box;
    }

    /// <summary>A text per language: a plain string while only en-US has one, an object once another language does.</summary>
    private static Control PerLanguage(JsonObject o, string key, int max)
    {
        var host = new ContentControl();
        host.Content = PerLanguage(o, key, max, ModLangs.Of(o[key]), host);
        return host;
    }

    private static Control PerLanguage(JsonObject o, string key, int max, List<string> langs, ContentControl host)
    {
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("120," + string.Join(",", langs.Select(_ => "*")) + ",Auto") };
        var plus = LangPicker.Button(langs, code => host.Content = PerLanguage(o, key, max, [.. langs, code], host));
        Grid.SetColumn(plus, langs.Count + 1);
        grid.Children.Add(plus);
        grid.Children.Add(new TextBlock { Text = key, VerticalAlignment = VerticalAlignment.Center });
        string Get(string lang) => o[key] is JsonValue v && v.TryGetValue<string>(out var s) ? (lang == "en-US" ? s : "") : (string?)o[key]?[lang] ?? "";
        for (var l = 0; l < langs.Count; l++)
        {
            var lang = langs[l];
            var box = new TextBox { Text = Get(lang), MaxLength = max, Margin = new Thickness(2), PlaceholderText = lang };
            box.TextChanged += (_, _) =>
            {
                var texts = langs.ToDictionary(x => x, Get);
                texts[lang] = box.Text ?? "";
                var others = texts.Where(t => t.Key != "en-US" && t.Value.Length > 0).ToList();
                if (others.Count == 0)
                {
                    if (texts["en-US"].Length == 0)
                    {
                        o.Remove(key);
                    }
                    else
                    {
                        o[key] = texts["en-US"];
                    }

                    return;
                }

                var obj = new JsonObject();
                foreach (var (k, t) in texts.Where(t => t.Value.Length > 0))
                {
                    obj[k] = t;
                }

                o[key] = obj;
            };
            Grid.SetColumn(box, l + 1);
            grid.Children.Add(box);
        }

        return grid;
    }

    private async Task Save()
    {
        var path = Path.Combine(_project.Mod!.Root, "manifest.json");
        File.WriteAllText(path, _manifest.ToJsonString(new JsonSerializerOptions { WriteIndented = true, Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping }) + "\n");
        _status("manifest.json saved.");
        if (!File.Exists(_settings.NativeExe))
        {
            _verdict.Text = "manifest.json saved.";
            return;
        }

        var psi = new ProcessStartInfo(_settings.NativeExe)
        {
            WorkingDirectory = Path.GetDirectoryName(_settings.NativeExe)!, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, ArgumentList = { "--mod-check", _project.Mod.Root },
        };
        using var p = Process.Start(psi)!;
        var output = p.StandardOutput.ReadToEndAsync();
        _ = p.StandardError.ReadToEndAsync();
        await p.WaitForExitAsync();
        var lines = (await output).Split('\n').Select(l => l.Trim()).Where(l => l.Length > 0 && !l.StartsWith("port:", StringComparison.Ordinal)).ToList();
        var first = lines.FirstOrDefault() ?? "no answer";
        _verdict.Text = "Saved. Meda2 ReCore: " + string.Join(" · ", lines);
        _verdict.Foreground = first.StartsWith("ok", StringComparison.Ordinal) ? Brushes.LightGreen : Brushes.Orange;
        Fill();
    }

    private async Task<bool> Ask(string text)
    {
        var dialog = new Window { Title = "Sure?", Width = 460, SizeToContent = SizeToContent.Height, WindowStartupLocation = WindowStartupLocation.CenterOwner, CanResize = false };
        var yes = new Button { Content = "Yes" };
        yes.Click += (_, _) => dialog.Close(true);
        var no = new Button { Content = "Cancel" };
        no.Click += (_, _) => dialog.Close(false);
        dialog.Content = new StackPanel
        {
            Margin = new Thickness(16), Spacing = 12,
            Children = { new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap }, new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Children = { yes, no } } },
        };
        return await dialog.ShowDialog<bool>(this);
    }
}

using Avalonia.Controls;
using Medabots.Data.Project;

namespace Medabots.Studio;

/// <summary>Opens a search hit (or a problem's place) where it is edited: Find everywhere and Problems share it.</summary>
public static class HitOpener
{
    public static void Open(Window owner, StudioProject project, StudioSettings settings, Action<string> status, Action<int> goToArea, SearchHit h)
    {
        switch (h.Kind)
        {
            case HitKind.GameLine when h.Script < 0:
                status($"Line {h.Bank - 2}, {h.Id}: no script says it.");
                break;
            case HitKind.GameLine or HitKind.Script:
                var editor = new ScriptEditorWindow(project, h.Script, "", () => status($"Script {h.Script} changed."));
                editor.Show(owner);
                if (h.Kind == HitKind.GameLine)
                {
                    editor.GoToMessage(h.Bank, h.Id);
                }
                else if (h.Line > 0)
                {
                    editor.GoToLine(h.Line);
                }

                break;
            case HitKind.Place:
                goToArea(h.Area);
                status($"Map {h.Area:D3}: the NPC or trigger at ({h.X}, {h.Y}) runs script {h.Script} (Events mode, Ctrl+3).");
                break;
            case HitKind.Map:
                goToArea(h.Area);
                break;
            case HitKind.ModLine:
                var lines = new ModMessagesWindow(project, status);
                lines.Show(owner);
                lines.Find(h.Key);
                break;
            case HitKind.Lua:
                var scenes = new ModScriptsWindow(project, settings, status);
                scenes.Show(owner);
                scenes.ShowLuaLine(h.Line);
                break;
            case HitKind.Bot:
                var bots = new ModBotsWindow(project, settings, status);
                bots.Show(owner);
                bots.Find(h.Key);
                break;
            case HitKind.Battle:
                var battles = new ModBattlesWindow(project, settings, status, goToArea);
                battles.Show(owner);
                battles.Select(h.Id);
                break;
            case HitKind.Medal:
                var medals = new ModMedalsWindow(project, settings, status);
                medals.Show(owner);
                medals.Select(h.Id);
                break;
            case HitKind.Shop:
                var shops = new ModShopsWindow(project, settings, status, goToArea);
                shops.Show(owner);
                shops.Select(h.Id);
                break;
            case HitKind.Music:
                new MusicWindow(project, settings, status).Show(owner);
                status($"music/{h.Id:D3}.ogg: replace it in the Music window (an Ogg Vorbis file).");
                break;
        }
    }
}

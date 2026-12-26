using Medabots.Data.Mods;

namespace Medabots.Data.Tests;

public class ModTranslationTests
{
    [Fact]
    public void A_mods_lines_go_out_to_a_sheet_and_come_back_translated()
    {
        var root = Path.Combine(Path.GetTempPath(), "mbs_tr_" + Guid.NewGuid().ToString("N"));
        try
        {
            Directory.CreateDirectory(Path.Combine(root, "lang", "en-US"));
            Directory.CreateDirectory(Path.Combine(root, "events"));
            Directory.CreateDirectory(Path.Combine(root, "battles"));
            File.WriteAllText(ModMessageFile.FileOf(root, "en-US"),
                "# the mod's lines\nhello = Hello, \"friend\"!|How are you?\n5 = A line of a script\nbattle250_name = Rival Ace\nunused = Nobody says it\n");
            File.WriteAllText(Path.Combine(root, "main.lua"), "return function(mod)\n  mod:scene(1, function(s)\n    s:say(\"hello\")\n  end)\nend\n");
            File.WriteAllText(Path.Combine(root, "events", "0205.evt"), "Show_Message_A bank=mod, id=5   ; the guard\nEnd\n");
            File.WriteAllText(Path.Combine(root, "battles", "250.json"), "{\"speaker\": {\"portrait\": 4, \"name\": \"battle250_name\"}, \"opponents\": [{\"bot\": 7}]}");

            var where = ModTranslation.Contexts(root);
            Assert.Equal(["main.lua:3 say"], where["hello"]);
            Assert.Equal(["events/0205.evt:1"], where["5"]);
            Assert.StartsWith("battle 250: name", where["battle250_name"][0]);
            Assert.False(where.ContainsKey("unused"));

            var csv = Path.Combine(root, "lines.csv");
            Assert.Equal(4, ModTranslation.Export(root, csv));
            var rows = ModTranslation.Read(File.ReadAllText(csv));
            Assert.Equal(["key", "where", "en-US", "pt-BR", "es"], rows[0]);
            Assert.Equal("Hello, \"friend\"!|How are you?", rows[1][2]); // the comma and the quotes survive
            Assert.Equal("", rows[1][3]);

            // a translator fills pt-BR (one cell broken by a line break), adds a key of their own and saves with ';'
            var edited = "﻿key;where;en-US;pt-BR;es\r\n" +
                         "hello;main.lua:3 say;\"Hello, \"\"friend\"\"!|How are you?\";\"Olá, \"\"amigo\"\"!|Tudo bem?\";\r\n" +
                         "5;;A line of a script;\"Uma fala\nquebrada\";Una línea\r\n" +
                         "battle250_name;;Rival Ace;Rival Ás;\r\n" +
                         "invented;;;Inventada;\r\n";
            File.WriteAllText(csv, edited);
            var report = ModTranslation.Import(root, csv);
            Assert.Equal(3, report.Changed); // hello pt-BR, battle250_name pt-BR, 5 es
            Assert.Equal(["invented"], report.UnknownKeys);
            Assert.Single(report.Problems);
            Assert.Contains("row 3, pt-BR", report.Problems[0]);
            Assert.Equal(["pt-BR", "es"], report.NewLanguages);
            var pt = ModMessageFile.Load(ModMessageFile.FileOf(root, "pt-BR"));
            Assert.Equal("Olá, \"amigo\"!|Tudo bem?", pt.Get("hello"));
            Assert.Null(pt.Get("5"));
            Assert.Null(pt.Get("invented"));
            Assert.Equal("Una línea", ModMessageFile.Load(ModMessageFile.FileOf(root, "es")).Get("5"));
            Assert.StartsWith("# the mod's lines", File.ReadAllText(ModMessageFile.FileOf(root, "en-US"))); // en-US untouched

            // the same sheet again changes nothing
            report = ModTranslation.Import(root, csv);
            Assert.Equal(0, report.Changed);
            Assert.Equal(6, report.Same); // 3 en-US + the 3 imported

            File.WriteAllText(csv, "name,text\r\nhello,Oi\r\n");
            Assert.Throws<FormatException>(() => ModTranslation.Import(root, csv));
        }
        finally
        {
            Directory.Delete(root, true);
        }
    }
}

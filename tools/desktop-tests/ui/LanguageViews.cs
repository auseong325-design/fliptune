using DsiMusic.Desktop;

internal static partial class Program
{
    private static void CheckLanguages()
    {
        var languages = UiLanguage.All;
        var legacy = System.Text.Json.JsonSerializer.Deserialize<Preferences>("{\"English\":true}");
        Check(legacy?.Language == "en" && new Preferences().Language == "ko", "Legacy language settings");
        Check(languages.Count == 58 && languages.Select(x => x.Code).Distinct().Count() == 58, "Language codes");
        using var picker = new LanguagePicker(Prefs.Ui);
        var grid = picker.Controls[0];
        var search = grid.Controls.OfType<TextBox>().Single();
        var list = grid.Controls.OfType<ListBox>().Single();
        Check(list.Items.Count == 58 && picker.Selection == Prefs.Ui, "Initial language");
        search.Text = "no-such-language";
        Check(picker.Selection == null && !((Button)picker.AcceptButton!).Enabled, "Empty search");
        var original = Prefs.Ui;
        foreach (var language in languages)
        {
            search.Text = language.Code;
            Check(picker.Selection == language, "Code search " + language.Code);
            search.Text = language.Native;
            Check(list.Items.Contains(language), "Name search " + language.Code);
            form.ApplyLanguage(language);
            Check(Preferences.Read(settings).Language == language.Code, "Language restore " + language.Code);
            Render(language.Code is "es" or "ar" or "th" or "zh-Hant" ? "locale-" + language.Code : null);
            var header = Hits.Single(h => h.Key == "lang");
            Check(header.Label.Contains(language.Native), "Language title " + language.Code);
            string label = language.Text("언어", "Language");
            Check(label.Length > 0 && (language.Code == "en" || label != "Language"), "Translate " + language.Code);
            string name = "music/대기 중지.mp3";
            Check(LinkMessages.English("받기 완료  ·  " + name, language.Translate).EndsWith(name), "Untouched path");
        }
        form.ApplyLanguage(original);
        Render();
        Console.WriteLine("PASS 58 languages, picker, localized UI, save, reload and unchanged user paths");
    }
}

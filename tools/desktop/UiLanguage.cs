using System.Globalization;
using System.Text.Json;

namespace DsiMusic.Desktop;

// One immutable column per language. Keys are original UI strings, never filenames,
// tags, lyrics, diary entries or messages typed by the user.
internal sealed class UiLanguage
{
    private static readonly Dictionary<string, string[]> words = new(StringComparer.Ordinal);
    internal static IReadOnlyList<UiLanguage> All { get; }
    internal static UiLanguage Find(string? code) =>
        All.FirstOrDefault(x => x.Code == code) ?? All.First(x => x.Code == "en");

    static UiLanguage()
    {
        using var file = typeof(UiLanguage).Assembly.GetManifestResourceStream("Fliptune.Languages")!;
        var table = JsonSerializer.Deserialize<string[][]>(file)!;
        var languages = new List<UiLanguage>();
        for (int i = 0; i < table[0].Length; ++i)
            languages.Add(new(i, table[0][i], table[1][i], table[2][i]));
        All = languages.AsReadOnly();
        for (int i = 3; i < table.Length; ++i)
            words.Add(table[i][0], table[i]);
    }

    private readonly int column;
    internal string Code { get; }
    internal string Native { get; }
    internal string Name { get; }
    internal CultureInfo Culture { get; }
    internal bool RightToLeft => Code is "he" or "ar" or "fa";
    internal string ShortName => Code switch
    {
        "zh-Hans" => "简体", "zh-Hant" => "繁體",
        "pt-PT" => "PT-PT", "pt-BR" => "PT-BR",
        _ => Code.ToUpperInvariant()
    };

    private UiLanguage(int index, string code, string native, string name)
    {
        column = index + 1;
        Code = code;
        Native = native;
        Name = name;
        try { Culture = CultureInfo.GetCultureInfo(code); }
        catch (CultureNotFoundException) { Culture = CultureInfo.InvariantCulture; }
    }

    internal string Translate(string en) => Code is "ko" or "en" ? en :
        words.TryGetValue(en, out var row) ? row[column] : en;

    internal string Text(string ko, string en) => Code == "ko" ? ko : Translate(en);
    internal string Format(string ko, FormattableString en) => Code == "ko" ? ko :
        string.Format(Culture, Translate(en.Format), en.GetArguments());

    public override string ToString() => Native == Name ? Native : Native + "    ·    " + Name;
}

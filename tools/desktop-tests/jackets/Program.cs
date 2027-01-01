// Optional test directory shared with the ft-audio fixture test. Red (0-) and blue (2-)
// pictures exercise picture choice. Other FLACs only need to yield a decodable picture.
using DsiMusic.Desktop;

// Optional two-step exercise with the Windows Rust test, in a scratch directory.
if (args.Length == 2 && (args[0] == "--prepare" || args[0] == "--verify"))
{
    string folder = Path.GetFullPath(args[1]);
    string song = Path.Combine(folder, "여름 앨범", "01 A.flac"), other = Path.Combine(folder, "여름 앨범", "02 B.flac");
    string photos = Path.Combine(folder, "jackets"), title = "Old Radio #1";
    string red = Path.Combine(folder, "빨강.png"), blue = Path.Combine(folder, "Blue.png");
    static void Swatch(string path, Color c)
    {
        using var square = new Bitmap(24, 24);
        using (var g = Graphics.FromImage(square)) g.Clear(c);
        square.Save(path, System.Drawing.Imaging.ImageFormat.Png);
    }
    if (args[0] == "--prepare")
    {
        if (Directory.Exists(folder)) throw new InvalidDataException("Need a fresh test directory");
        Directory.CreateDirectory(folder);
        Swatch(red, Color.Red);
        Swatch(blue, Color.Blue);
        JacketFiles.Set(photos, song, title, red);
        JacketFiles.Set(photos, song, null, blue);
    }
    else
    {
        if (JacketFiles.Get(photos, song, null) != null || JacketFiles.Get(photos, other, title) != blue)
            throw new Exception("Rust update not visible in .NET");
        using var image = AlbumCover.Load(song, null, CancellationToken.None, true, photos, title);
        if (image==null || image.GetPixel(0,0).B < 200) throw new Exception("Album did not fall back");
        Console.WriteLine("PASS C# -> Rust -> C# cover choice, reset and actual pixels");
    }
    return 0;
}
int total = 0, success = 0;
foreach (var path in Directory.EnumerateFiles(args.Single(), "*.flac"))
{
    total++;
    string title = "", artist = "", album = "";
    var part = FileTags.Read(path, ref title, ref artist, ref album);
    using var small = AlbumCover.Load(path, part, CancellationToken.None);
    using var full = AlbumCover.Load(path, part, CancellationToken.None, true);
    string name = Path.GetFileName(path);
    bool Good(Bitmap? image) => image != null &&
        (!name.StartsWith("0-") || image.GetPixel(0, 0).R >= 165) &&
        (!name.StartsWith("2-") || image.GetPixel(0, 0).B >= 165);
    if (Good(small) && Good(full)) success++;
    else Console.Error.WriteLine($"Missing or wrong cover {name}");
}
Console.WriteLine($"{success}/{total} passed at both 192 and 512");
return total > 0 && success == total ? 0 : 1;

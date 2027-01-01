using System.Text;
using System.Text.Json;

namespace DsiMusic.Desktop;

// One versioned sidecar per scope, shared with the Rust app when it opens this library.
// Path references let users replace a photo without rewriting audio files.
internal static class JacketFiles
{
    private sealed record Choice(string id, string image);
    private static (string Id, string File) Location(string root, string song, string? album)
    {
        string path = Path.GetFullPath(song);
        string raw = album == null ? "song\n" + path : "album\n" + Path.GetDirectoryName(path) + "\n" + album.Trim();
        // The two runtimes can have different Unicode case tables. Fold ASCII only.
        string id = new(raw.Select(c => c is >= 'A' and <= 'Z' ? (char)(c + 32) : c).ToArray());
        ulong h = 14695981039346656037;
        foreach (byte b in Encoding.UTF8.GetBytes(id)) h = unchecked((h ^ b) * 1099511628211);
        return (id, Path.Combine(root, "v1", $"{h:x16}.json"));
    }
    private static byte[]? Read(string path)
    {
        if (!File.Exists(path)) return null;
        using var input = File.OpenRead(path);
        if (input.Length is < 1 or > 65536) throw new InvalidDataException();
        var data = new byte[(int)input.Length];
        input.ReadExactly(data);
        return data;
    }
    private static bool Image(string path) => Path.IsPathFullyQualified(path) &&
        Path.GetExtension(path).ToLowerInvariant() is ".jpg" or ".jpeg" or ".png";
    public static string? Get(string root, string song, string? album)
    {
        try
        {
            var (id, path) = Location(root, song, album);
            if (Read(path) is not { } bytes) return null;
            var item = JsonSerializer.Deserialize<Choice>(bytes);
            return item is { image.Length: > 0 } && item.id == id && Image(item.image) ? item.image : null;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or
            JsonException or NotSupportedException or InvalidDataException) { return null; }
    }
    public static void Set(string root, string song, string? album, string? image)
    {
        var (id, file) = Location(root, song, album);
        byte[]? was = Read(file);
        if (was != null && JsonSerializer.Deserialize<Choice>(was)?.id != id) throw new InvalidDataException();
        if (image == null)
        {
            if (was != null && was.AsSpan().SequenceEqual(Read(file))) File.Delete(file);
            return;
        }
        if (!Image(image)) throw new InvalidDataException();
        byte[] data = JsonSerializer.SerializeToUtf8Bytes(new Choice(id, image));
        if (data.Length > 65536) throw new InvalidDataException();
        Directory.CreateDirectory(Path.GetDirectoryName(file)!);
        string temp = file + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var writer = new FileStream(temp, FileMode.CreateNew, FileAccess.Write))
            {
                writer.Write(data);
                writer.Flush(true);
            }
            if (was != null && !was.AsSpan().SequenceEqual(Read(file))) throw new IOException();
            File.Move(temp, file, was != null);
        }
        finally { try { File.Delete(temp); } catch (IOException) { } catch (UnauthorizedAccessException) { } }
    }
}

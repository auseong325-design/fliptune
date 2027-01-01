using System.Buffers.Binary;
using System.Text;

namespace DsiMusic.Desktop;

// Keep only a bounded file range for the worker. Do not decode artwork on the UI thread.
internal static class FileTags
{
    public readonly record struct Picture(long Offset, int Size, bool Flac, bool Encoded = false)
    {
        // More ranges, never the pictures themselves. A broken first candidate must not hide the next.
        public Picture[]? More { get; init; }
    }
    public static Picture? Read(string path, ref string title, ref string artist, ref string album)
    {
        List<(int Rank, Picture Part)>? art = null;
        void Add(int rank, Picture p)
        {
            art ??= [];
            int i = art.FindIndex(it => rank < it.Rank);
            if (i < 0) i = art.Count;
            if (i >= 12) return;
            art.Insert(i, (rank, p));
            if (art.Count > 12) art.RemoveAt(12);
        }
        static int Rank(int kind) => kind switch { 3 => 0, 0 => 2, 1 or 2 => 5, _ => 4 };
        try
        {
            using var input = File.Open(path, FileMode.Open, FileAccess.Read, FileShare.Read);
            if (input.Length < 10) return null;
            Span<byte> header = stackalloc byte[10];
            input.ReadExactly(header);
            var tags = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            bool id3 = header[..3].SequenceEqual("ID3"u8);
            long flac = id3 ? 10 + Sync(header[6..]) + (header[3] == 4 && (header[5] & 16) != 0 ? 10 : 0) : 0;
            if (id3 && header[3] is 3 or 4 && (header[5] & 0xc0) == 0)
            {
                long end = Math.Min(input.Length, 10 + Sync(header[6..]));
                bool v4 = header[3] == 4;
                for (int i = 0; i < 128 && input.Position + 10 <= end; i++)
                {
                    input.ReadExactly(header);
                    int size = v4 ? Sync(header[4..8]) : BinaryPrimitives.ReadInt32BigEndian(header[4..]);
                    if (size <= 0 || size > end - input.Position) break;
                    string key = Encoding.ASCII.GetString(header[..4]) switch
                    { "TIT2" => "TITLE", "TPE1" => "ARTIST", "TALB" => "ALBUM", _ => "" };
                    if (header[..4].SequenceEqual("APIC"u8) && header[9] == 0 && size <= AlbumCover.Limit)
                    {
                        long pos = input.Position;
                        int length = Math.Min(96, size);
                        var probe = new byte[length];
                        input.ReadExactly(probe);
                        input.Position = pos;
                        int type = Array.IndexOf(probe, (byte)0, 1) + 1;
                        Add(type > 1 && type < length && probe[type] == 3 ? 1 : 3, new Picture(pos, size, false));
                    }
                    if (key == "" || size > 4096 || header[9] != 0) { input.Position += size; continue; }
                    byte[] text = new byte[size]; input.ReadExactly(text);
                    var codec = text[0] switch
                    {
                        1 => text.Length > 2 && text[1] == 0xfe ? Encoding.BigEndianUnicode : Encoding.Unicode,
                        2 => Encoding.BigEndianUnicode,
                        3 => Encoding.UTF8,
                        _ => Encoding.Latin1
                    };
                    tags[key] = codec.GetString(text, 1, size - 1);
                }
            }
            if (flac <= input.Length - 4)
            {
                input.Position = flac;
                input.ReadExactly(header[..4]);
                if (header[..4].SequenceEqual("fLaC"u8))
                {
                    for (int i = 0; i < 2048 && input.Position + 4 <= input.Length; i++)
                    {
                        input.ReadExactly(header[..4]);
                        int size = (header[1] << 16) | (header[2] << 8) | header[3];
                        if (input.Position + size > input.Length) break;
                        long start = input.Position, next = start + size;
                        int type = header[0] & 127;
                        bool last = (header[0] & 128) != 0;
                        if (type == 6 && size is >= 40 and <= AlbumCover.Limit)
                        {
                            input.ReadExactly(header[..4]);
                            Add(Rank(BinaryPrimitives.ReadInt32BigEndian(header)), new(start, size, true));
                        }
                        if (type == 4) Comments(input, next, tags, Add);
                        if (last) break;
                        input.Position = next;
                    }
                }
            }
            string Get(string key, string fallback)
            {
                string name = tags.GetValueOrDefault(key, "").Trim('\0', '\ufeff', ' ', '\r', '\n');
                if (name.Length == 0) return fallback;
                return name.Replace('\0', ' ').Replace('\r', ' ').Replace('\n', ' ');
            }
            title = Get("TITLE", title); artist = Get("ARTIST", artist); album = Get("ALBUM", album);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        if (art is not { Count: > 0 }) return null;
        var first = art[0].Part;
        return art.Count == 1 ? first : first with { More = art.Skip(1).Select(e => e.Part).ToArray() };
    }
    private static int Sync(ReadOnlySpan<byte> raw) => ((raw[0] & 127) << 21) | ((raw[1] & 127) << 14) | ((raw[2] & 127) << 7) | (raw[3] & 127);

    // Even a 10 MiB comment may have short text tags behind the picture. While indexing
    // seek across images and unknown values, reading only the key and the picture type.
    private static void Comments(FileStream input, long end, Dictionary<string, string> tags, Action<int, Picture> add)
    {
        int Number()
        {
            if (input.Position + 4 > end) return -1;
            Span<byte> n = stackalloc byte[4];
            input.ReadExactly(n);
            return BinaryPrimitives.ReadInt32LittleEndian(n);
        }
        int vendor = Number();
        if (vendor < 0 || vendor > end - input.Position) return;
        input.Position += vendor;
        int count = Number();
        Span<byte> head = stackalloc byte[64];
        for (int j = 0; j < Math.Min(4096, count); j++)
        {
            int n = Number();
            if (n < 0 || n > end - input.Position) break;
            long start = input.Position, next = start + n;
            var prefix = head[..Math.Min(n, head.Length)];
            input.ReadExactly(prefix);
            int i = prefix.IndexOf((byte)'=');
            if (i > 0)
            {
                var key = Encoding.ASCII.GetString(prefix[..i]);
                int len = n - i - 1;
                long data = start + i + 1;
                bool block = key.Equals("METADATA_BLOCK_PICTURE", StringComparison.OrdinalIgnoreCase);
                if ((block || key.Equals("COVERART", StringComparison.OrdinalIgnoreCase)) && len >= 12)
                {
                    // The first six symbols encode the big-endian type. Recheck in full in the worker.
                    int rank = 2;
                    if (block)
                    {
                        var b64 = prefix[(i + 1)..];
                        rank = b64.StartsWith("AAAAAw"u8) ? 0 : b64.StartsWith("AAAAAA"u8) ? 2 : 4;
                    }
                    add(rank, new(data, len, block, true));
                }
                else if (len is > 0 and <= 4096 && key.ToUpperInvariant() is "TITLE" or "ARTIST" or "ALBUM" && !tags.ContainsKey(key))
                {
                    byte[] text = new byte[len];
                    input.Position = data;
                    input.ReadExactly(text);
                    tags.Add(key, Encoding.UTF8.GetString(text));
                }
            }
            input.Position = next;
        }
    }
}

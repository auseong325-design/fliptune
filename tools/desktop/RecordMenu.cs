using System.Text;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private string jacketAlbum = "";
    private bool changingJacket;
    private string? JacketRoot => LibraryPath is { } file ? Path.Combine(Path.GetDirectoryName(file)!, "jackets") : null;

    private void RecordMenu(string song, Point at)
    {
        var tracks = Selected().Select(r => r.Path).ToArray();
        if (tracks.Length == 0) return;
        menu?.Dispose();
        var list = menu = new ContextMenuStrip
        {
            Font = fonts.Get(13 * zoom), ShowImageMargin = false, BackColor = skin.Panel,
            ForeColor = skin.Ink, Renderer = new MenuPaint(skin, fonts, zoom)
        };
        void Item(string label, Action run, bool enabled = true)
        {
            var item = list.Items.Add(label.Replace("&", "&&"));
            item.Enabled = enabled;
            item.BackColor = skin.Panel;
            item.ForeColor = skin.Ink;
            item.Padding = new Padding(8, 4, 16, 4);
            item.Click += (_, _) => Try(run);
        }
        Item(T("선택 재생", "Play selected"), OpenSelected, !USB);
        Item(T("선택곡 저장", "Save selected tracks"), () => SaveTracks(tracks, false));
        Item(T("재생목록에 추가", "Add to playlist"), () => SaveTracks(tracks, true));
        list.Items.Add(new ToolStripSeparator());
        bool available = JacketRoot != null && !changingJacket;
        Item(T("곡 표지 지정", "Set song cover"), () => ChangeJacket(song, false, false), available);
        Item(T("앨범 표지 지정", "Set album cover"), () => ChangeJacket(song, true, false), available);
        Item(T("곡 표지 초기화", "Reset song cover"), () => ChangeJacket(song, false, true), available);
        Item(T("앨범 표지 초기화", "Reset album cover"), () => ChangeJacket(song, true, true), available);
        list.Show(fileList, at);
    }
    private void SaveTracks(string[] tracks, bool append)
    {
        using FileDialog dialog = append ? new OpenFileDialog { CheckFileExists = true } :
            new SaveFileDialog { AddExtension = true, DefaultExt = "m3u8", FileName = Brand.Name + ".m3u8", OverwritePrompt = true };
        dialog.Title = append ? T("재생목록에 추가", "Add to playlist") : T("선택곡 저장", "Save selected tracks");
        dialog.Filter = "M3U8|*.m3u8";
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        if (append) AppendTracks(dialog.FileName, tracks);
        else WritePlaylist(dialog.FileName, tracks);
        Notify(dialog.Title + "  ·  " + tracks.Length + "  ·  " + Path.GetFileName(dialog.FileName));
    }

    internal static void AppendTracks(string file, string[] tracks)
    {
        string full = Path.GetFullPath(file);
        if (!string.Equals(Path.GetExtension(full), ".m3u8", StringComparison.OrdinalIgnoreCase) || tracks.Length == 0)
            throw new InvalidDataException();
        // Both desktop apps reserve the same sidecar. A live reader on the
        // destination can block atomic replacement on Windows, even with Share.Delete.
        using var writer = new FileStream(full + ".fliptune.lock", FileMode.CreateNew, FileAccess.Write,
            FileShare.None, 1, FileOptions.DeleteOnClose);
        byte[] old;
        using (var reader = new FileStream(full, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            if (reader.Length > PlaylistLimit) throw new InvalidDataException();
            old = new byte[(int)reader.Length];
            reader.ReadExactly(old);
        }
        string text = new UTF8Encoding(false, true).GetString(old).TrimStart('\ufeff');
        int count = text.Split('\n').Count(line => line.Trim() is { Length: > 0 } s && s[0] != '#');
        if (text.Contains('\0') || count + tracks.Length > MusicLimit) throw new InvalidDataException();
        bool lineBreak = text.Length > 0 && !text.EndsWith('\n');
        var extra = PlaylistText(full, Path.GetDirectoryName(full)!, tracks, text.Length == 0);
        if (old.Length + extra.Length + (lineBreak ? 2 : 0) > PlaylistLimit) throw new InvalidDataException();
        byte[] next = new byte[old.Length + extra.Length + (lineBreak ? 2 : 0)];
        old.CopyTo(next, 0);
        if (lineBreak) "\r\n"u8.CopyTo(next.AsSpan(old.Length));
        extra.CopyTo(next, next.Length - extra.Length);
        WriteAtomic(full, next, old);
    }

    private async void ChangeJacket(string song, bool album, bool reset)
    {
        if (changingJacket || JacketRoot is not { } root) return;
        string? image = null;
        if (!reset)
        {
            using var select = new OpenFileDialog
            {
                Title = album ? T("앨범 표지 지정", "Set album cover") : T("곡 표지 지정", "Set song cover"),
                CheckFileExists = true, Filter = "JPEG, PNG|*.jpg;*.jpeg;*.png", InitialDirectory = Path.GetDirectoryName(song)
            };
            if (select.ShowDialog(this) != DialogResult.OK) return;
            image = select.FileName;
        }
        changingJacket = true;
        try
        {
            await Task.Run(() =>
            {
                if (image != null && !AlbumCover.Accepts(image, CancellationToken.None)) throw new InvalidDataException();
                string title = "", artist = "", record = "";
                if (album) FileTags.Read(song, ref title, ref artist, ref record);
                JacketFiles.Set(root, song, album ? record : null, image);
            });
            if (closing || IsDisposed) return;
            ClearSleeves();
            if (currentSong is { } playingFile) LoadCover(playingFile, coverPart);
            Invalidate();
            Notify(T("표지", "Cover") + "  ·  " + (image == null ? T("자동", "Auto") : Path.GetFileName(image)));
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or
            ArgumentException or System.Text.Json.JsonException or NotSupportedException)
        {
            if (!closing && !IsDisposed) Notify(T("표지를 바꾸지 못했습니다", "Could not change the cover"));
        }
        finally { changingJacket = false; }
    }
}

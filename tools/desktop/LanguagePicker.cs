namespace DsiMusic.Desktop;

internal sealed class LanguagePicker : Form
{
    private readonly TextBox search = new() { Dock = DockStyle.Fill, MaxLength = 64 };
    private readonly ListBox list = new() { Dock = DockStyle.Fill, IntegralHeight = false };
    private readonly Button accept = new() { AutoSize = true, DialogResult = DialogResult.OK };
    internal UiLanguage? Selection => list.SelectedItem as UiLanguage;

    internal LanguagePicker(UiLanguage current)
    {
        Text = current.Code == "en" ? "Language" : current.Text("언어", "Language") + "   ·   Language";
        Font = SystemFonts.MessageBoxFont!;
        AutoScaleMode = AutoScaleMode.Dpi;
        AutoScaleDimensions = new SizeF(96, 96);
        StartPosition = FormStartPosition.CenterParent;
        MinimizeBox = MaximizeBox = ShowInTaskbar = false;
        ClientSize = new Size(406, 446);
        MinimumSize = new Size(320, 300);
        var grid = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 3, Padding = new Padding(10) };
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        grid.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        grid.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        grid.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        search.PlaceholderText = current.Text("언어 검색", "Search languages");
        search.AccessibleName = search.PlaceholderText;
        list.AccessibleName = Text;
        list.HorizontalScrollbar = true;
        accept.Text = current.Text("확인", "OK");
        var cancel = new Button { Text = current.Text("취소", "Cancel"), AutoSize = true, DialogResult = DialogResult.Cancel };
        var buttons = new FlowLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, FlowDirection = FlowDirection.RightToLeft };
        buttons.Controls.AddRange([cancel, accept]);
        grid.Controls.Add(search, 0, 0);
        grid.Controls.Add(list, 0, 1);
        grid.Controls.Add(buttons, 0, 2);
        Controls.Add(grid);
        if (current.RightToLeft) { RightToLeft = RightToLeft.Yes; RightToLeftLayout = true; }
        AcceptButton = accept;
        CancelButton = cancel;
        search.TextChanged += (_, _) => Filter(current);
        search.KeyDown += (_, e) =>
        {
            if (e.KeyCode == Keys.Down && accept.Enabled) { list.Focus(); e.SuppressKeyPress = true; }
        };
        list.MouseDoubleClick += (_, e) => { if (list.IndexFromPoint(e.Location) >= 0) accept.PerformClick(); };
        Filter(current);
    }

    private void Filter(UiLanguage current)
    {
        var query = search.Text.Trim();
        list.BeginUpdate();
        list.Items.Clear();
        foreach (var language in UiLanguage.All)
            if (language.ToString().Contains(query, StringComparison.OrdinalIgnoreCase) ||
                language.Code.StartsWith(query, StringComparison.OrdinalIgnoreCase))
                list.Items.Add(language);
        accept.Enabled = list.Items.Count > 0;
        if (accept.Enabled)
        {
            var match = query.Length == 0 ? current : UiLanguage.All.FirstOrDefault(l =>
                string.Equals(l.Code, query, StringComparison.OrdinalIgnoreCase));
            list.SelectedIndex = match != null && list.Items.Contains(match) ? list.Items.IndexOf(match) : 0;
        }
        list.EndUpdate();
    }
}

internal sealed partial class StudioForm
{
    private void ChooseLanguage()
    {
        using var dialog = new LanguagePicker(prefs.Ui);
        if (dialog.ShowDialog(this) == DialogResult.OK && dialog.Selection is { } language)
            ApplyLanguage(language);
    }

    internal void ApplyLanguage(UiLanguage language)
    {
        if (prefs.Ui == language) return;
        prefs.Language = language.Code;
        fonts.Language = language;
        messageUntil = 0;
        status = "";
        hover = focus = null;
        tip.Hide(this);
        Remember();
        ShowFiles();
        Invalidate();
    }
}

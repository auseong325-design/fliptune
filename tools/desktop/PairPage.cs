using System.Drawing.Drawing2D;
using System.Net.Sockets;
using DsiMusic.Wifi;
using QRCoder;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private WirelessPair? invite;
    private CancellationTokenSource? inviteStop;
    private WirelessPair.Screen? shownInvite;
    private QRCodeData? symbol;
    private int shownSeconds;
    private bool accepting;

    private void CancelInvite()
    {
        inviteStop?.Cancel();
        inviteStop = null;
        invite = null;
        shownInvite = null;
        accepting = false;
        symbol?.Dispose();
        symbol = null;
        if (!closing) Invalidate();
    }

    private async void BeginInvite()
    {
        if (adapter is not { } nic || link is not DeviceLink device || link.View.Listening ||
            invite != null || closing || page != Sheet.Devices || mini) return;
        using var stop = new CancellationTokenSource();
        inviteStop = stop;
        var running = invite = new WirelessPair(device.Store, nic);
        accepting = false;
        Invalidate();
        try
        {
            await Task.Run(() => running.Run(stop.Token));
            if (closing || stop.IsCancellationRequested || running != invite) return;
            CancelInvite();
            Try(() => device.Start(nic));
            if (device.View.Listening)
                Notify(T("DSi 등록 완료. 연결을 기다립니다.", "DSi paired. Waiting for the connection."));
        }
        catch (Exception ex) when (ex is IOException or SocketException or OperationCanceledException
            or System.Security.Authentication.AuthenticationException or System.Security.Cryptography.CryptographicException
            or UnauthorizedAccessException or ArgumentException or InvalidOperationException or InvalidDataException
            or System.Net.NetworkInformation.NetworkInformationException or System.Runtime.InteropServices.COMException)
        {
            if (closing || stop.IsCancellationRequested || running != invite) return;
            string message = ex switch {
                IOException e when e.Message == WirelessPair.Profile =>
                    T("Windows 개인 네트워크 또는 SD 카드를 사용하세요.", "Use a private Windows network or pair the SD card."),
                OperationCanceledException => T("등록 시간이 지났습니다. 다시 시도하세요.", "Pairing timed out. Try again."),
                SocketException => T("Wi-Fi 대기 포트가 사용 중입니다. 다른 연결 앱을 닫고 다시 시도하세요.",
                    "Check the network and close any other Fliptune listener."),
                _ => T("DSi 등록이 끝나지 않았습니다. 본체와 SD 카드를 확인하세요.",
                    "Pairing did not finish. Check the DSi and its SD card.")
            };
            Notify(message, 9000);
        }
        finally
        {
            if (running == invite) CancelInvite();
        }
    }

    private void InviteTick()
    {
        if (invite == null) return;
        if (mini || page != Sheet.Devices || usbPage || songPage || syncTab ||
            WindowState == FormWindowState.Minimized) { CancelInvite(); return; }
        var next = invite.View;
        if (next != shownInvite || next != null && next.Seconds != shownSeconds)
        {
            if (next?.Qr != shownInvite?.Qr)
            {
                symbol?.Dispose();
                symbol = null;
            }
            shownInvite = next;
            shownSeconds = next?.Seconds ?? 0;
            Invalidate();
        }
    }

    // Snap black modules to device pixels. No temp file, shell URL or clipboard.
    internal static QRCodeData MakeSymbol(string text) =>
        QRCodeGenerator.GenerateQrCode(text, QRCodeGenerator.ECCLevel.M);
    internal static void DrawSymbol(Graphics g, RectangleF box, QRCodeData qr)
    {
        var state = g.Save();
        try
        {
            PointF[] points = [box.Location, new(box.Right, box.Bottom)];
            g.TransformPoints(CoordinateSpace.Device, CoordinateSpace.World, points);
            g.ResetTransform();
            g.PixelOffsetMode = PixelOffsetMode.None;
            g.SmoothingMode = SmoothingMode.None;
            int n = qr.ModuleMatrix.Count;
            int d = Math.Max(1, (int)Math.Min(Math.Abs(points[1].X - points[0].X),
                                               Math.Abs(points[1].Y - points[0].Y)) / n);
            int x = (int)Math.Round((points[1].X + points[0].X - n*d) / 2);
            int y = (int)Math.Round((points[1].Y + points[0].Y - n*d) / 2);
            g.FillRectangle(Brushes.White, x, y, n*d, n*d);
            for (int row = 0; row < n; row++)
                for (int col = 0; col < n; col++)
                    if (qr.ModuleMatrix[row][col]) g.FillRectangle(Brushes.Black, x + col*d, y + row*d, d, d);
        }
        finally { g.Restore(state); }
    }

    private void DrawInvite(Canvas c, RectangleF area)
    {
        var s = skin;
        var current = shownInvite;
        var top = R(area.X, area.Y, area.Width, 43);
        c.Text(T("DSi 무선 등록", "Pair your DSi"), top, s.Ink, 19, true);
        c.Right($"{shownSeconds/60:00}:{shownSeconds%60:00}", top, s.Accent, 18, true, "Consolas");
        c.Line(area.X, top.Bottom, area.Right, top.Bottom, s.Edge);
        var band = R(area.X, top.Bottom + 8, area.Width, area.Height - 108);
        float mid = band.Y + band.Height / 2;
        float bw = Math.Min(185, (area.Width - 12) / 2);
        if (current is { Qr.Length: > 0 })
        {
            float side = Math.Min(band.Height, band.Width * 0.51f);
            symbol ??= MakeSymbol(current.Qr);
            DrawSymbol(c.G, R(band.X, mid-side/2, side, side), symbol);
            RectangleF Row(float dy, float height = 28) => R(band.X+side+6, mid+dy, band.Width-side-6, height);
            c.Mid("Wi-Fi  /  " + current.Address, Row(-107), s.Accent, 15, true);
            c.Mid(T("본체 PC Link에서 X", "Press X in PC Link"), Row(-73), s.Ink, 15, true);
            c.Mid(T("터치펜으로 선을 그으세요.", "Draw on the touch screen."), Row(-44), s.Subtle, 13);
            c.Mid(T("A로 QR 인식", "Press A to scan the QR code"), Row(-4), s.Ink, 15, true);
            c.Mid(T("X로 카메라 전환", "X switches cameras"), Row(22), s.Subtle, 13);
            c.Mid(T("카메라 없이 등록", "Without a camera"), Row(57), s.Ink, 15, true);
            c.Mid(T("Y로 PIN 선택 후 이 PC를 고르세요.", "Press Y for PIN and select this PC."), Row(83), s.Subtle, 13);
        }
        else if (current != null)
        {
            RectangleF Line(float dy, float height) => R(band.X, mid+dy, band.Width, height);
            c.Mid($"DSi  ·  {current.Address}  /  {(current.Scanned ? "QR" : "PIN")}", Line(-100, 30), s.Ink, 16, true);
            c.Mid(current.Code, Line(-64, 93), s.Accent, 52, true, "Consolas");
            string step = accepting ? T("본체에서 저장 확인 중", "Waiting for the DSi to save")
                : current.Ready ? T("두 화면의 번호가 같을 때만 승인하세요.", "Approve only if both screens show the same code.")
                : T("본체에 위 여섯 자리를 입력하고 OK를 누르세요.", "Enter these six digits on the console and press OK.");
            c.Mid(step, Line(51, 42), s.Ink, 15, true);
            c.Key("wifi.approve", T("번호가 같아요", "Codes match"), R(area.Right-bw, area.Bottom-40, bw, 38), () => {
                if (ReferenceEquals(current, shownInvite) && invite?.Approve(current) == true)
                {
                    accepting = true;
                    Invalidate();
                }
            }, true, !accepting && current.Ready && current.Seconds > 0);
        }
        else c.Mid(T("연결 준비 중", "Preparing…"), band, s.Ink, 15);
        c.Key("wifi.cancel", T("취소", "Cancel"), R(area.X, area.Bottom-40, bw, 38), CancelInvite);
    }
}

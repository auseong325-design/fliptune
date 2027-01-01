using System.Net;
using DsiMusic.Desktop;
using DsiMusic.Wifi;

internal static partial class Program
{
    // No sockets, camera, or local credentials. Render the real form and
    // exercise the same hit targets as a live invitation.
    private static void PairViews(string temp)
    {
        var nic = new Adapter("Wi-Fi", IPAddress.Parse("192.168.100.222"), IPAddress.Parse("255.255.255.0"));
        string path = Path.Combine(temp, "never-open");
        var service = new WirelessPair(path, nic);
        var field = typeof(WirelessPair).GetField("current", Private)!;
        var hash = string.Concat(Enumerable.Repeat("F0123456789ABCDE",4));
        Set("adapter", nic);
        Click("nav.Devices");
        foreach (var language in UiLanguage.All)
        {
            form.ApplyLanguage(language);
            bool samples = language.Code is "ko" or "en" or "es" or "fr" or "ja" or "ar" or "zh-Hant";
            foreach (int width in new[]{ 900, 1240 })
            {
                string prefix = $"dsi-{language.Code}-{width}-";
                form.ClientSize = new Size(width, width == 900 ? 560 : 730);
                Render(samples ? prefix + "link" : null);
                Check(Active("wifi.invite") && Active("pair"), "QR and SD options");
                Set("invite", service);
                void Show(string suffix, bool ready, bool scan=false, bool qr=false)
                {
                    var screen = new WirelessPair.Screen(qr ? $"FTD:1:{nic.Address}:{hash}:{hash[..32]}" : "",
                        qr ? nic.Address.ToString() : "192.168.100.179", Environment.TickCount64 + (qr ? 120000 : 44000),
                        qr ? "" : "007391", scan, ready);
                    field.SetValue(service,screen);
                    Call("InviteTick");
                    Render(samples ? prefix + suffix : null);
                    Check(Active("wifi.cancel") && !Active("listen") && !Active("pair"), "Invitation actions");
                    Check(Active("wifi.approve")==ready, "Approval follows the selected console");
                }
                Show("qr", false, qr:true);
                var qr = Read<object>("symbol");
                Set("shownSeconds", 1);
                Call("InviteTick");
                Check(qr != null && ReferenceEquals(Read<object>("symbol"), qr), "QR stays stable");
                Show("input", false);
                Show("confirm", true);
                Show("scan", true, true);
                if(width == 900) Click("wifi.cancel"); else Key(Keys.Escape);
                Check(Read<object?>("invite") == null && Read<object?>("shownInvite") == null &&
                      Read<object?>("symbol") == null && Active("wifi.invite"), "Clean dismissal");
            }
        }
        Check(!File.Exists(path), "No credentials");
        Console.WriteLine("PASS DSi QR, PIN, approvals and dismissal in 58 languages at two sizes");
    }
}

using System.Buffers.Binary;
using System.Globalization;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Security;
using System.Net.Sockets;
using System.Security.Authentication;
using System.Security.Cryptography;

namespace DsiMusic.Wifi;

// One explicit DSi invitation. Separate from the legacy listener and from FT3.
// Only public DER is advertised. Neither the card token nor the fresh card
// seed can be sent until the owner approves this particular TLS connection.
internal sealed class WirelessPair
{
    internal sealed record Screen(string Qr, string Address, long Until, string Code = "",
        bool Scanned = false, bool Ready = false)
    {
        internal int Seconds => (int)Math.Max(0, (Until - Environment.TickCount64 + 999) / 1000);
        public override string ToString() => "DSi pairing";
    }

    private readonly string path;
    private readonly Adapter nic;
    private readonly bool test;
    private readonly int lifetime, approval;
    private readonly TaskCompletionSource<bool> answer = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private volatile Screen? current;
    private int opened;
    internal Screen? View => current;
    internal int Port { get; private set; }
    internal const string Profile = "A private Windows network is required.";

    internal WirelessPair(string path, Adapter nic)
    {
        this.path = path;
        this.nic = nic;
        lifetime = 120;
        approval = 45;
        test = false;
    }

#if WIFI_TEST
    internal WirelessPair(string path, int lifetime = 120, int approval = 45)
        : this(path, new Adapter("test", IPAddress.Loopback, IPAddress.Parse("255.0.0.0")))
    {
        test = true;
        this.lifetime = lifetime;
        this.approval = approval;
    }
#endif
    private void CheckProfile()
    {
        if (test) return;
        if (PrivateLan.List().Contains(nic))
            foreach (var dev in NetworkInterface.GetAllNetworkInterfaces())
            {
                if (dev.Name != nic.Name || !Guid.TryParse(dev.Id, out var id)) continue;
                if (dev.GetIPProperties().UnicastAddresses.Any(u => u.Address.Equals(nic.Address))
                    && Com.PrivateProfile(id)) return;
            }
        throw new IOException(Profile);
    }

    private bool Allows(IPAddress peer) => test ? peer.Equals(IPAddress.Loopback) : PrivateLan.Allows(nic, peer);

    internal bool Approve(Screen shown) =>
        ReferenceEquals(shown, current) && shown.Ready && shown.Seconds > 0 && answer.TrySetResult(true);

    private async Task Announce(UdpClient socket, byte[] offer, CancellationToken stop)
    {
        var target = new IPEndPoint(PrivateLan.Broadcast(nic), Port);
        while (true)
        {
            stop.ThrowIfCancellationRequested();
            CheckProfile();
            if (!test)
            {
                try { await socket.SendAsync(offer, target, stop); }
                catch (SocketException) { } // A direct QR query may still succeed.
            }
            using var tick = CancellationTokenSource.CreateLinkedTokenSource(stop);
            tick.CancelAfter(1000);
            try
            {
                for (int i = 0; i < 8; i++)
                {
                    var message = await socket.ReceiveAsync(tick.Token);
                    var peer = message.RemoteEndPoint;
                    if (peer.Port > 0 && Allows(peer.Address) && message.Buffer.AsSpan().SequenceEqual("DII1"u8))
                        await socket.SendAsync(offer, peer, tick.Token);
                }
                await Task.Delay(Timeout.Infinite, tick.Token);
            }
            catch (OperationCanceledException) when (tick.IsCancellationRequested) { }
            catch (SocketException ex) when (ex.SocketErrorCode == SocketError.ConnectionReset)
            {
                await Task.Delay(100, stop);
            }
        }
    }

    private static string Number(byte[] fingerprint, byte[] request, byte[] challenge)
    {
        Span<byte> bytes = stackalloc byte[68];
        "DIP1"u8.CopyTo(bytes);
        fingerprint.CopyTo(bytes[4..]);
        request.AsSpan(20, 16).CopyTo(bytes[36..]);
        challenge.AsSpan(4, 16).CopyTo(bytes[52..]);
        uint n = BinaryPrimitives.ReadUInt32BigEndian(SHA256.HashData(bytes));
        return (n % 1000000).ToString("D6", CultureInfo.InvariantCulture);
    }

    private async Task Exchange(TcpListener listener, Identity key, byte[]? pending, byte[] ticket,
                                byte[] fingerprint, long deadline, CancellationToken stop)
    {
        while (true)
        {
            using var tcp = await listener.AcceptTcpClientAsync(stop);
            var peer = ((IPEndPoint)tcp.Client.RemoteEndPoint!).Address;
            if (!Allows(peer)) continue;
            tcp.NoDelay = true;
            using var tls = new SslStream(tcp.GetStream());
            var header = new byte[36];
            byte[] challenge = [.."DIC1"u8, ..RandomNumberGenerator.GetBytes(16)];
            bool scanned;
            try
            {
                using var login = CancellationTokenSource.CreateLinkedTokenSource(stop);
                login.CancelAfter(10000);
                await tls.AuthenticateAsServerAsync(new SslServerAuthenticationOptions {
                    ServerCertificate = key.Certificate, ClientCertificateRequired = false,
                    EnabledSslProtocols = SslProtocols.Tls12, AllowRenegotiation = false, AllowTlsResume = false
                }, login.Token);
                await tls.ReadExactlyAsync(header, login.Token);
                if (!header.AsSpan(0, 4).SequenceEqual("DIP1"u8) || !header.AsSpan(20).ContainsAnyExcept((byte)0))
                    continue;
                scanned = header.AsSpan(4, 16).ContainsAnyExcept((byte)0);
                if (scanned && !CryptographicOperations.FixedTimeEquals(ticket, header.AsSpan(4, 16))) continue;
                await tls.WriteAsync(challenge, login.Token);
            }
            catch (Exception ex) when (!stop.IsCancellationRequested &&
                ex is IOException or SocketException or AuthenticationException or OperationCanceledException) { continue; }
            finally { CryptographicOperations.ZeroMemory(header.AsSpan(4, 16)); }

            long until = Math.Min(deadline, Environment.TickCount64 + approval * 1000L);
            using var decision = CancellationTokenSource.CreateLinkedTokenSource(stop);
            decision.CancelAfter(TimeSpan.FromMilliseconds(Math.Max(0, until - Environment.TickCount64)));
            var token = decision.Token;
            var screen = new Screen("", peer.ToString(), until, Number(fingerprint, header, challenge), scanned, scanned);
            current = screen;
            var receipt = new byte[4];
            if (!scanned)
            {
                await tls.ReadExactlyAsync(receipt, token);
                if (!receipt.AsSpan().SequenceEqual("DIY1"u8)) throw new AuthenticationException();
                current = screen with { Ready = true };
            }
            while (!answer.Task.IsCompleted)
            {
                if (tcp.Client.Poll(0, SelectMode.SelectRead)) throw new EndOfStreamException();
                await Task.WhenAny(answer.Task, Task.Delay(100, token));
                token.ThrowIfCancellationRequested();
            }
            token.ThrowIfCancellationRequested();
            CheckProfile();
            if (tcp.Client.Poll(0, SelectMode.SelectRead)) throw new EndOfStreamException();
            if (Environment.TickCount64 >= until) throw new OperationCanceledException();
            // Same DPAPI identity and on-card format as offline registration.
            // A new PC key is not persisted by opening or cancelling a QR.
            if (pending != null)
            {
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                Identity.AtomicCreate(path, pending);
            }
            using var check = Identity.Load(path) ?? throw new IOException();
            if (!CryptographicOperations.FixedTimeEquals(key.Token, check.Token)
                || !key.Certificate.RawData.AsSpan().SequenceEqual(check.Certificate.RawData))
                throw new IOException();
            byte[] grant = new byte[68];
            try
            {
                "DMW1"u8.CopyTo(grant);
                key.Token.CopyTo(grant, 4);
                RandomNumberGenerator.Fill(grant.AsSpan(36));
                token.ThrowIfCancellationRequested();
                await tls.WriteAsync(grant, token);
                // Never report success for an unwritable or different card.
                await tls.ReadExactlyAsync(receipt, token);
                if (!receipt.AsSpan().SequenceEqual("DIA1"u8)) throw new IOException();
            }
            finally { CryptographicOperations.ZeroMemory(grant); }
            return;
        }
    }

    internal async Task Run(CancellationToken cancel)
    {
        if (Interlocked.Exchange(ref opened, 1) != 0) throw new InvalidOperationException();
        cancel.ThrowIfCancellationRequested();
        CheckProfile();
        using var key = Identity.Prepare(path, out var pending);
        byte[] der = key.Certificate.RawData;
        if (der.Length is 0 or > 1300) throw new InvalidDataException();
        byte[] hash = SHA256.HashData(der);
        byte[] ticket = RandomNumberGenerator.GetBytes(16);
        using var life = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        using var tcp = new TcpListener(nic.Address, test ? 0 : Identity.Port);
        tcp.Server.ExclusiveAddressUse = true;
        using var udp = new UdpClient(AddressFamily.InterNetwork) { ExclusiveAddressUse = true, EnableBroadcast = true };
        try
        {
            tcp.Start(2);
            udp.Client.Bind(tcp.LocalEndpoint);
            Port = ((IPEndPoint)tcp.LocalEndpoint).Port;
            life.CancelAfter(TimeSpan.FromSeconds(lifetime));
            long expires = Environment.TickCount64 + lifetime * 1000L;
            byte[] offer = [.."DIP1"u8, ..nic.Address.GetAddressBytes(), ..der];
            current = new($"FTD:1:{nic.Address}:{Convert.ToHexString(hash)}:{Convert.ToHexString(ticket)}",
                nic.Address.ToString(), expires);
            var advertise = Announce(udp, offer, life.Token);
            var connect = Exchange(tcp, key, pending, ticket, hash, expires, life.Token);
            try
            {
                var first = await Task.WhenAny(advertise, connect);
                await first;
                if (first != connect) throw new OperationCanceledException();
            }
            finally
            {
                await life.CancelAsync();
                await Task.WhenAll(advertise, connect).ConfigureAwait(ConfigureAwaitOptions.SuppressThrowing);
            }
        }
        finally
        {
            current = null;
            CryptographicOperations.ZeroMemory(ticket);
            if (pending != null) CryptographicOperations.ZeroMemory(pending);
        }
    }
}

using System.Buffers.Binary;
using System.Diagnostics;
using System.Net;
using System.Net.Security;
using System.Net.Sockets;
using System.Security.Cryptography;
using QRCoder;
using DsiMusic.Wifi;

static class PairTests
{
    private static string client = "";
    private static int checks;
    private static void Check(bool ok, string message)
    {
        if (!ok) throw new InvalidOperationException(message);
        ++checks;
    }

    private static async Task WaitUntil(Func<bool> ok, Task running, CancellationToken stop)
    {
        while (!ok())
        {
            if (running.IsCompleted)
            {
                await running;
                throw new Exception("request ended early");
            }
            await Task.Delay(10, stop);
        }
    }

    private static Process Open(string mode, string card)
    {
        var path = Path.GetFullPath(card).Replace('\\', '/');
        Check(path[1] == ':', "test card must be on a local drive");
        var start = new ProcessStartInfo("wsl.exe") { CreateNoWindow=true, UseShellExecute=false,
             RedirectStandardInput=true, RedirectStandardOutput=true, RedirectStandardError=true };
        foreach (var a in new[] { "-d","Ubuntu","--",client,mode,"/mnt/" + char.ToLowerInvariant(path[0])+path[2..]+"/" })
            start.ArgumentList.Add(a);
        return Process.Start(start)!;
    }

    private static async Task Splice(Process child, TcpClient tcp, CancellationToken stop)
    {
        var net=tcp.GetStream();
        var toPc=child.StandardOutput.BaseStream.CopyToAsync(net,stop);
        var toDsi=net.CopyToAsync(child.StandardInput.BaseStream,stop);
        try
        {
            if (await Task.WhenAny(toPc,toDsi)==toPc)
            {
                await toPc;
                tcp.Client.Shutdown(SocketShutdown.Send);
            }
            else
            {
                await toDsi;
                child.StandardInput.Close();
            }
        }
        finally
        {
            await Task.WhenAll(toPc,toDsi).WaitAsync(stop).ConfigureAwait(ConfigureAwaitOptions.SuppressThrowing);
        }
    }

    private static byte[] Frame(string text,bool mirror)
    {
        using var qr=QRCodeGenerator.GenerateQrCode(text,QRCodeGenerator.ECCLevel.M);
        byte[] pixels=Enumerable.Repeat((byte)240,256*192).ToArray();
        int modules=qr.ModuleMatrix.Count, scale=192/modules;
        Check(scale>=3,"viewfinder resolution");
        int n=modules*scale;
        for(int i=0;i<n;i++) for(int j=0;j<n;j++)
        {
            int x=(256-n)/2+i, y=(192-n)/2+j;
            if(qr.ModuleMatrix[j/scale][i/scale]) pixels[y*256+(mirror?255-x:x)]=19;
        }
        return pixels;
    }

    private static async Task Reconnect(string store,string card,int port,CancellationToken stop)
    {
        using var key=Identity.Load(store)!;
        using var socket=new TcpListener(IPAddress.Loopback,port);
        socket.Server.ExclusiveAddressUse=true;
        socket.Start();
        using var bridge=new TcpClient();
        await bridge.ConnectAsync((IPEndPoint)socket.LocalEndpoint,stop);
        using var tcp=await socket.AcceptTcpClientAsync(stop);
        using var child=Open("reconnect",card);
        var pipe=Splice(child,bridge,stop);
        string seed=Path.Combine(card,"_dsimusic","wifi","random.dat");
        byte[] before=File.ReadAllBytes(seed);
        using (var tls=new SslStream(tcp.GetStream()))
            await new Wire(tls,stop).Authenticate(key);
        await child.WaitForExitAsync(stop);
        await pipe;
        Check(child.ExitCode==0 && !before.SequenceEqual(File.ReadAllBytes(seed)), "ordinary login and seed rotation");
    }

    private static async Task Case(string dir,string mode,string store,CancellationToken timeout)
    {
        string card=Path.Combine(dir,mode), config=Path.Combine(card,"_dsimusic","wifi");
        Directory.CreateDirectory(config);
        File.WriteAllText(Path.Combine(card,"keep.txt"),"preserve");
        if(mode=="blocked") File.WriteAllText(Path.Combine(config,"pairing.tmp"),"preserve");
        byte[]? previous=File.Exists(store)?File.ReadAllBytes(store):null;
        using var cancel=CancellationTokenSource.CreateLinkedTokenSource(timeout);
        var service=new WirelessPair(store);
        var task=service.Run(cancel.Token);
        await WaitUntil(()=>service.View!=null,task,timeout);
        var first=service.View!;
        Check(!service.Approve(first) && !service.Approve(first with {Ready=true}),"no early approval");
        using var udp=new UdpClient(AddressFamily.InterNetwork);
        var end=new IPEndPoint(IPAddress.Loopback,service.Port);
        await udp.SendAsync("DII1"u8.ToArray(),end,timeout);
        var packet=(await udp.ReceiveAsync(timeout)).Buffer;
        Check(packet.Length>8 && packet.AsSpan(0,4).SequenceEqual("DIP1"u8),"DSi discovery");
        Check(first.Qr.Contains(Convert.ToHexString(SHA256.HashData(packet.AsSpan(8)))),"ticket fingerprint");
        // The transport is loopback. The real on-device parser only accepts
        // a private address. Give its synthetic LAN the same PC on 192.168.20.6.
        byte[] ip=[192,168,20,6];
        ip.CopyTo(packet,4);
        using var child=Open(mode,card);
        var stderr=child.StandardError.ReadLineAsync(timeout).AsTask();
        try
        {
            var input=child.StandardInput.BaseStream;
            bool scan=mode=="qr" || mode=="inner";
            if(scan) await input.WriteAsync(Frame(first.Qr.Replace("127.0.0.1","192.168.20.6"),mode=="inner"),timeout);
            await input.WriteAsync(BitConverter.GetBytes(packet.Length),timeout);
            await input.WriteAsync(packet,timeout);
            using var bridge=new TcpClient();
            await bridge.ConnectAsync(end,timeout);
            var pipe=Splice(child,bridge,timeout);
            string? number=await stderr;
            if(number==null || !number.StartsWith("TEST ")) throw new Exception(number??"no C response");
            if(mode=="wrong")
            {
                await task.ConfigureAwait(ConfigureAwaitOptions.SuppressThrowing);
                Check(task.IsFaulted && service.View==null,"three wrong PIN entries");
            }
            else
            {
                await WaitUntil(()=>service.View?.Ready==true,task,timeout);
                var shown=service.View!;
                Check(shown.Code.Length==6 && number[5..]==shown.Code && shown.Scanned==scan,"same six digits");
                Check(shown.Qr=="" && !service.Approve(first) && !service.Approve(shown with {}),"retired and stale prompts");
                if (mode=="cancel") cancel.Cancel();
                else Check(service.Approve(shown) && !service.Approve(shown),"one approval only");
                if(mode is "blocked" or "cancel")
                {
                    await task.ConfigureAwait(ConfigureAwaitOptions.SuppressThrowing);
                    Check(!task.IsCompletedSuccessfully,"no success on cancel or storage failure");
                }
                else await task;
            }
            await child.WaitForExitAsync(timeout);
            await pipe;
            Check(child.ExitCode==0, "unexpected C result "+child.ExitCode);
            Check(service.View==null,"invitation closed");
            if(mode is "wrong" or "blocked" or "cancel")
            {
                Check(!File.Exists(Path.Combine(config,"random.dat")) && !File.Exists(Path.Combine(config,"pairing.dat")),
                      "no card changes");
                if(mode=="blocked") Check(File.ReadAllText(Path.Combine(config,"pairing.tmp"))=="preserve","old file survives");
                else if(previous==null) Check(!File.Exists(store),"no new PC store");
            }
            else
            {
                using var key=Identity.Load(store)!;
                byte[] pair=File.ReadAllBytes(Path.Combine(config,"pairing.dat"));
                Check(pair.Length==68+key.Certificate.RawData.Length &&
                    pair.AsSpan(0,4).SequenceEqual("DMW1"u8) && pair.AsSpan(4,32).SequenceEqual(key.Token)
                    && pair.AsSpan(36,pair.Length-68).SequenceEqual(key.Certificate.RawData)
                    && pair.AsSpan(pair.Length-32).SequenceEqual(SHA256.HashData(pair.AsSpan(0,pair.Length-32))),
                    "SD pair format");
                await Reconnect(store,card,service.Port,timeout);
            }
            Check(File.ReadAllText(Path.Combine(card,"keep.txt"))=="preserve","untouched files");
            if(previous!=null) Check(previous.SequenceEqual(File.ReadAllBytes(store)),"original PC identity retained");
            Console.WriteLine($"{mode} OK");
        }
        finally
        {
            cancel.Cancel();
            if(!child.HasExited) child.Kill(true);
            if (stderr.IsCompletedSuccessfully && stderr.Result is { } error && !error.StartsWith("TEST "))
                Console.Error.WriteLine(error);
            await task.ConfigureAwait(ConfigureAwaitOptions.SuppressThrowing);
        }
    }
    public static async Task Main(string[] args)
    {
        if (args is ["--test-pattern",var target])
        {
            // Synthetic camera input for test_pair.py. No actual invitation.
            const string hex = "0123456789ABCDEF";
            using var qr = QRCodeGenerator.GenerateQrCode(
                $"FTD:1:192.168.123.246:{hex}{hex}{hex}{hex}:{hex}{hex}", QRCodeGenerator.ECCLevel.M);
            int n=qr.ModuleMatrix.Count, scale=440/n, left=(640-n*scale)/2, top=(480-n*scale)/2;
            using var pgm = new FileStream(target,FileMode.CreateNew);
            pgm.Write("P5\n640 480\n255\n"u8);
            for(int y=0;y<480;y++) for(int x=0;x<640;x++)
            {
                bool ink=x>=left && x<left+n*scale && y>=top && y<top+n*scale &&
                    qr.ModuleMatrix[(y-top)/scale][(x-left)/scale];
                pgm.WriteByte(ink?(byte)16:(byte)238);
            }
            return;
        }
        client=args[0];
        string root=Directory.CreateTempSubdirectory("dsipair-").FullName;
        try
        {
            string key=Path.Combine(root,"pc","identity.bin");
            using var timeout=new CancellationTokenSource(TimeSpan.FromSeconds(85));
            var expiry=new WirelessPair(key,1);
            try { await expiry.Run(timeout.Token); }
            catch (OperationCanceledException) when(!timeout.IsCancellationRequested) {}
            Check(expiry.View==null && !File.Exists(key),"expiry without storage");
            foreach(string mode in new[]{"wrong","cancel","pin","qr","inner","blocked"})
                await Case(root,mode,key,timeout.Token);
            Console.WriteLine($"PASS {checks} checks");
        }
        finally { Directory.Delete(root,true); }
    }
}

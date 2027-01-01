using System.Runtime.InteropServices;

namespace DsiMusic.Wifi;

// Slots and interface IDs from netlistmgr.h, including IDispatch (slots 3..6).
// The address can be private even at a public hotspot. Check the profile of
// the selected adapter, never the machine's default route or any other NIC.
internal readonly unsafe struct Com : IDisposable
{
    private readonly nint p;
    private Com(nint reference) => p = reference;
    private bool None => p == 0;
    public void Dispose() { if (p != 0) Marshal.Release(p); }
    private void* At(int slot) => p != 0 ? (*(void***)p)[slot] : throw new COMException();
    private static void Ok(int result) { if (result < 0) throw new COMException(null, result); }
    private T Value<T>(int place) where T : unmanaged
    {
        T value = default;
        Ok(((delegate* unmanaged<nint, T*, int>)At(place))(p, &value));
        return value;
    }
    private Com Get(int place) => new(Value<nint>(place));

    private static readonly Guid NetworkListManager = new("DCB00C01-570F-4A9B-8D69-199FDBA5723B");
    private static readonly Guid NetworkManager = new("DCB00000-570F-4A9B-8D69-199FDBA5723B");

    [DllImport("ole32.dll", ExactSpelling = true)]
    private static extern int CoCreateInstance(in Guid cls, nint outer, uint context, in Guid iid, out nint obj);
    [DllImport("ole32.dll", ExactSpelling = true)]
    private static extern int CoInitializeEx(nint reserved, uint apartment);
    [DllImport("ole32.dll", ExactSpelling = true)]
    private static extern void CoUninitialize();

    private Com NextConnection()
    {
        nint obj = 0;
        uint count = 0;
        Ok(((delegate* unmanaged<nint, uint, nint*, uint*, int>)At(8))(p, 1, &obj, &count));
        return new(obj);
    }

    internal static bool PrivateProfile(Guid adapter)
    {
        if (adapter == Guid.Empty) return false;
        int init = CoInitializeEx(0, 0);
        if (init < 0 && init != unchecked((int)0x80010106)) return false; // Already in another apartment.
        try
        {
            Ok(CoCreateInstance(NetworkListManager, 0, 5, NetworkManager, out var id));
            using var manager = new Com(id);
            using var list = manager.Get(9);
            bool found = false;
            while (true)
            {
                using var connection = list.NextConnection();
                if (connection.None) return found;
                if (connection.Value<Guid>(12) != adapter || connection.Value<short>(9) == 0) continue;
                using var network = connection.Get(7);
                if (network.Value<int>(18) is not (1 or 2)) return false;
                found = true;
            }
        }
        catch (COMException) { return false; }
        finally { if (init >= 0) CoUninitialize(); }
    }
}

using System;
using System.Text;
using Microsoft.Win32;
using System.Security.Cryptography;

public static class Derive {
    const string Alnum = "0123456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    static ulong _seed;

    static readonly string[] Cpus = {
        "AMD Ryzen 7 5800X 8-Core Processor",
        "Intel(R) Core(TM) i7-9700K CPU @ 3.60GHz",
        "AMD Ryzen 5 5600X 6-Core Processor",
        "Intel(R) Core(TM) i5-12600K"
    };

    public static ulong Init(bool reroll) {
        using (var k = Registry.LocalMachine.CreateSubKey(@"SOFTWARE\HWID")) {
            if (reroll) k.DeleteValue("Seed", false);
            object raw = k.GetValue("Seed");
            if (raw is long l && l != 0) { _seed = (ulong)l; return _seed; }
            var b = new byte[8];
            RandomNumberGenerator.Fill(b);
            _seed = BitConverter.ToUInt64(b, 0) | 1;
            k.SetValue("Seed", (long)_seed, RegistryValueKind.QWord);
            return _seed;
        }
    }

    static ulong Split(ref ulong s) {
        unchecked {
            ulong z = (s += 0x9E3779B97F4A7C15UL);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9UL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBUL;
            return z ^ (z >> 31);
        }
    }

    static ulong Stream(string tag) {
        unchecked {
            ulong h = 0xCBF29CE484222325UL;
            foreach (char c in tag) { h ^= (byte)c; h *= 0x100000001B3UL; }
            ulong s = _seed ^ h;
            Split(ref s);
            return s;
        }
    }

    public static string Uuid(string tag) {
        ulong s = Stream(tag);
        var b = new byte[16];
        BitConverter.GetBytes(Split(ref s)).CopyTo(b, 0);
        BitConverter.GetBytes(Split(ref s)).CopyTo(b, 8);
        b[7] = (byte)((b[7] & 0x0F) | 0x40);
        b[8] = (byte)((b[8] & 0x3F) | 0x80);
        return new Guid(b).ToString("D").ToUpperInvariant();
    }

    public static string Mac(string adapterId) {
        ulong s = Stream(adapterId);
        var sb = new StringBuilder("02");
        for (int i = 0; i < 5; i++) sb.Append(Split(ref s).ToString("X2").Substring(0, 2));
        return sb.ToString();
    }

    public static string ProductId() {
        ulong s = Stream("pid");
        return "00" + (Split(ref s) % 100000000UL).ToString("D8");
    }

    public static string CpuName() {
        ulong s = Stream("cpu");
        return Cpus[Split(ref s) % (ulong)Cpus.Length];
    }

    public static string VolumeSerial(string volGuid) {
        ulong s = Stream(volGuid);
        uint v = (uint)Split(ref s);
        return (v == 0 ? 1u : v).ToString("X8");
    }
}
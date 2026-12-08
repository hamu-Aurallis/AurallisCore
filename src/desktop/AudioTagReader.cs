using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Globalization;
using System.IO;
using System.Text;
using System.Xml;
using System.Xml.Serialization;

namespace AurallisCore.Desktop
{
    public sealed class PlayerPlaylist
    {
        public string Name = "Playlist";
        public List<string> Tracks = new List<string>();
    }

    public sealed class PlayerLibraryData
    {
        public List<string> RootFolders = new List<string>();
        public List<PlayerPlaylist> Playlists = new List<PlayerPlaylist>();
        public string LastFolder = "";
        public int LeftTab = 0;      // 0 = Folders, 1 = Playlists
        public int ViewMode = 0;     // 0 = Albums, 1 = Tracks, 2 = Artists
        public bool Shuffle = false;
        public int RepeatMode = 0;   // 0 = Off, 1 = All, 2 = One

        public void EnsureDefaults()
        {
            if (RootFolders == null) RootFolders = new List<string>();
            if (Playlists == null) Playlists = new List<PlayerPlaylist>();
            if (RootFolders.Count == 0)
            {
                string music = Environment.GetFolderPath(Environment.SpecialFolder.MyMusic);
                if (!String.IsNullOrWhiteSpace(music) && Directory.Exists(music))
                    RootFolders.Add(music);
            }
            if (Playlists.Count == 0)
            {
                Playlists.Add(new PlayerPlaylist { Name = "Favorites" });
            }
            if (LeftTab < 0 || LeftTab > 1) LeftTab = 0;
            if (ViewMode < 0 || ViewMode > 2) ViewMode = 0;
            if (RepeatMode < 0 || RepeatMode > 2) RepeatMode = 0;
        }
    }

    internal static class PlayerLibraryStore
    {
        internal static readonly string DefaultPath = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "AurallisCore", "player_library.xml");

        internal static PlayerLibraryData Read()
        {
            try
            {
                if (File.Exists(DefaultPath))
                {
                    using (var fs = File.OpenRead(DefaultPath))
                    using (var xr = XmlReader.Create(fs, new XmlReaderSettings { DtdProcessing = DtdProcessing.Prohibit }))
                    {
                        var data = (PlayerLibraryData)new XmlSerializer(typeof(PlayerLibraryData)).Deserialize(xr);
                        if (data != null) { data.EnsureDefaults(); return data; }
                    }
                }
            }
            catch (Exception) { }
            var def = new PlayerLibraryData();
            def.EnsureDefaults();
            return def;
        }

        internal static void Write(PlayerLibraryData data)
        {
            if (data == null) return;
            data.EnsureDefaults();
            string dir = Path.GetDirectoryName(DefaultPath);
            if (!String.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            string tmp = DefaultPath + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                using (var fs = File.Create(tmp))
                    new XmlSerializer(typeof(PlayerLibraryData)).Serialize(fs, data);
                if (File.Exists(DefaultPath)) File.Replace(tmp, DefaultPath, null);
                else File.Move(tmp, DefaultPath);
            }
            finally
            {
                if (File.Exists(tmp)) try { File.Delete(tmp); } catch (Exception) { }
            }
        }

        internal static List<string> LoadM3u(string m3uPath)
        {
            var result = new List<string>();
            if (String.IsNullOrWhiteSpace(m3uPath) || !File.Exists(m3uPath)) return result;
            string baseDir = Path.GetDirectoryName(m3uPath) ?? "";
            foreach (string raw in File.ReadAllLines(m3uPath, Encoding.UTF8))
            {
                string line = (raw ?? "").Trim();
                if (line.Length == 0 || line.StartsWith("#", StringComparison.Ordinal)) continue;
                try
                {
                    string full = Path.IsPathRooted(line) ? line : Path.GetFullPath(Path.Combine(baseDir, line));
                    if (File.Exists(full) && AudioTagReader.IsSupportedAudio(full))
                        result.Add(full);
                }
                catch (Exception) { }
            }
            return result;
        }

        internal static void SaveM3u(string m3uPath, IEnumerable<string> tracks)
        {
            var sb = new StringBuilder();
            sb.AppendLine("#EXTM3U");
            foreach (string t in tracks)
            {
                if (!String.IsNullOrWhiteSpace(t)) sb.AppendLine(t);
            }
            File.WriteAllText(m3uPath, sb.ToString(), new UTF8Encoding(false));
        }
    }

    internal sealed class PlayerTrack
    {
        internal string FilePath = "";
        internal string Title = "";
        internal string Artist = "";
        internal string Album = "";
        internal int TrackNumber;
        internal double DurationSec;
        internal int SampleRate;
        internal int BitDepth;
        internal string Codec = "";

        internal string FormatBadge()
        {
            var parts = new List<string>();
            if (!String.IsNullOrEmpty(Codec)) parts.Add(Codec);
            if (BitDepth > 1) parts.Add(BitDepth.ToString(CultureInfo.InvariantCulture) + "-bit");
            if (SampleRate > 0)
            {
                if (SampleRate >= 1000000)
                    parts.Add((SampleRate / 1000000.0).ToString("0.00", CultureInfo.InvariantCulture) + " MHz");
                else
                    parts.Add((SampleRate / 1000.0).ToString("0.#", CultureInfo.InvariantCulture) + " kHz");
            }
            return String.Join(" · ", parts.ToArray());
        }

        internal static string FormatTime(double sec)
        {
            if (sec < 0.0 || Double.IsNaN(sec) || Double.IsInfinity(sec)) sec = 0.0;
            int total = (int)Math.Floor(sec + 0.001);
            int h = total / 3600;
            int m = (total % 3600) / 60;
            int s = total % 60;
            if (h > 0) return String.Format(CultureInfo.InvariantCulture, "{0}:{1:00}:{2:00}", h, m, s);
            return String.Format(CultureInfo.InvariantCulture, "{0:00}:{1:00}", m, s);
        }
    }

    internal static class AudioTagReader
    {
        private static readonly HashSet<string> SupportedExts = new HashSet<string>(StringComparer.OrdinalIgnoreCase) {
            ".flac", ".wav", ".wave", ".dsf", ".aif", ".aiff", ".aifc",
            ".mp3", ".m4a", ".mp4", ".aac", ".wma", ".ogg", ".opus"
        };

        private static readonly Encoding StrictUtf8 = new UTF8Encoding(false, true);
        private static readonly Encoding StrictShiftJis = CreateStrictEncoding(932);
        private static readonly Encoding StrictEucJp = CreateStrictEncoding(51932);
        private static readonly Encoding FallbackLatin1 = CreateFallbackEncoding(1252);

        private static Encoding CreateStrictEncoding(int codePage)
        {
            try { return Encoding.GetEncoding(codePage, EncoderFallback.ExceptionFallback, DecoderFallback.ExceptionFallback); }
            catch (Exception) { return null; }
        }

        private static Encoding CreateFallbackEncoding(int codePage)
        {
            try { return Encoding.GetEncoding(codePage); }
            catch (Exception) { return Encoding.UTF8; }
        }

        // Smart decoder for tags across UTF-8, Shift-JIS (CP932), EUC-JP, UTF-16 BOM, and Windows-1252
        internal static string DecodeSmartText(byte[] buf, int offset, int len)
        {
            if (buf == null || len <= 0 || offset < 0 || offset + len > buf.Length) return "";
            while (len > 0 && buf[offset + len - 1] == 0) len--;
            if (len <= 0) return "";

            if (len >= 3 && buf[offset] == 0xEF && buf[offset + 1] == 0xBB && buf[offset + 2] == 0xBF)
                return Encoding.UTF8.GetString(buf, offset + 3, len - 3).TrimEnd('\0').Trim();
            if (len >= 2 && ((buf[offset] == 0xFF && buf[offset + 1] == 0xFE) || (buf[offset] == 0xFE && buf[offset + 1] == 0xFF)))
            {
                bool be = (buf[offset] == 0xFE);
                return (be ? Encoding.BigEndianUnicode : Encoding.Unicode).GetString(buf, offset + 2, len - 2).TrimEnd('\0').Trim();
            }

            bool hasHigh = false;
            for (int i = 0; i < len; i++)
            {
                if (buf[offset + i] >= 0x80) { hasHigh = true; break; }
            }
            if (!hasHigh) return Encoding.ASCII.GetString(buf, offset, len).TrimEnd('\0').Trim();

            try
            {
                string u8 = StrictUtf8.GetString(buf, offset, len).TrimEnd('\0').Trim();
                if (u8.IndexOf('\uFFFD') < 0) return u8;
            }
            catch (DecoderFallbackException) { }

            if (StrictShiftJis != null)
            {
                try { return StrictShiftJis.GetString(buf, offset, len).TrimEnd('\0').Trim(); }
                catch (DecoderFallbackException) { }
            }

            if (StrictEucJp != null)
            {
                try { return StrictEucJp.GetString(buf, offset, len).TrimEnd('\0').Trim(); }
                catch (DecoderFallbackException) { }
            }

            return FallbackLatin1.GetString(buf, offset, len).TrimEnd('\0').Trim();
        }

        internal static bool IsSupportedAudio(string path)
        {
            if (String.IsNullOrWhiteSpace(path)) return false;
            string ext = Path.GetExtension(path);
            return !String.IsNullOrEmpty(ext) && SupportedExts.Contains(ext);
        }

        internal static PlayerTrack ReadTrack(string path)
        {
            var t = new PlayerTrack {
                FilePath = path,
                Title = Path.GetFileNameWithoutExtension(path) ?? path,
                Artist = "",
                Album = ""
            };
            string ext = (Path.GetExtension(path) ?? "").ToLowerInvariant();
            t.Codec = ext.TrimStart('.').ToUpperInvariant();
            if (t.Codec == "WAVE") t.Codec = "WAV";
            if (t.Codec == "AIF" || t.Codec == "AIFC") t.Codec = "AIFF";

            try
            {
                if (ext == ".flac") ParseFlac(path, t);
                else if (ext == ".wav" || ext == ".wave") ParseWav(path, t);
                else if (ext == ".aif" || ext == ".aiff" || ext == ".aifc") ParseAiff(path, t);
                else if (ext == ".dsf") ParseDsf(path, t);
                else if (ext == ".mp3") ParseMp3(path, t);
                else if (ext == ".m4a" || ext == ".mp4") ParseMp4(path, t);
            }
            catch (Exception) { }

            if (String.IsNullOrWhiteSpace(t.Title)) t.Title = Path.GetFileNameWithoutExtension(path) ?? "";
            if (String.IsNullOrWhiteSpace(t.Album))
            {
                try
                {
                    string dir = Path.GetDirectoryName(path);
                    if (!String.IsNullOrEmpty(dir)) t.Album = Path.GetFileName(dir);
                }
                catch (Exception) { }
            }
            if (String.IsNullOrWhiteSpace(t.Album)) t.Album = "Unknown Album";
            if (String.IsNullOrWhiteSpace(t.Artist)) t.Artist = "Unknown Artist";
            return t;
        }

        internal static Bitmap LoadCoverArt(string audioPath, int maxSize)
        {
            if (String.IsNullOrWhiteSpace(audioPath)) return null;
            byte[] embedded = null;
            try
            {
                string ext = (Path.GetExtension(audioPath) ?? "").ToLowerInvariant();
                if (ext == ".flac") embedded = ExtractFlacPicture(audioPath);
                else if (ext == ".mp3") embedded = ExtractId3v2Picture(audioPath, 0);
                else if (ext == ".wav" || ext == ".wave") embedded = ExtractWavPicture(audioPath);
                else if (ext == ".aif" || ext == ".aiff" || ext == ".aifc") embedded = ExtractAiffPicture(audioPath);
                else if (ext == ".dsf") embedded = ExtractDsfPicture(audioPath);
                else if (ext == ".m4a" || ext == ".mp4") embedded = ExtractMp4Cover(audioPath);
            }
            catch (Exception) { }

            if (embedded != null && embedded.Length > 32)
            {
                var bmp = DecodeResizedBitmap(embedded, maxSize);
                if (bmp != null) return bmp;
            }

            try
            {
                string dir = Path.GetDirectoryName(audioPath);
                if (!String.IsNullOrEmpty(dir) && Directory.Exists(dir))
                {
                    string[] names = new[] {
                        "cover.jpg", "folder.jpg", "front.jpg", "album.jpg",
                        "cover.png", "folder.png", "front.png", "album.png",
                        "cover.jpeg", "folder.jpeg"
                    };
                    for (int i = 0; i < names.Length; i++)
                    {
                        string cand = Path.Combine(dir, names[i]);
                        if (File.Exists(cand))
                        {
                            var bmp = DecodeResizedBitmap(File.ReadAllBytes(cand), maxSize);
                            if (bmp != null) return bmp;
                        }
                    }
                }
            }
            catch (Exception) { }
            return null;
        }

        private static Bitmap DecodeResizedBitmap(byte[] bytes, int maxSize)
        {
            try
            {
                using (var ms = new MemoryStream(bytes, false))
                using (var src = Image.FromStream(ms, false, false))
                {
                    int w = src.Width, h = src.Height;
                    if (w <= 0 || h <= 0) return null;
                    int dstW = w, dstH = h;
                    if (w > maxSize || h > maxSize)
                    {
                        double scale = Math.Min((double)maxSize / w, (double)maxSize / h);
                        dstW = Math.Max(1, (int)Math.Round(w * scale));
                        dstH = Math.Max(1, (int)Math.Round(h * scale));
                    }
                    var bmp = new Bitmap(dstW, dstH);
                    using (var g = Graphics.FromImage(bmp))
                    {
                        g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                        g.SmoothingMode = SmoothingMode.HighQuality;
                        g.DrawImage(src, 0, 0, dstW, dstH);
                    }
                    return bmp;
                }
            }
            catch (Exception) { return null; }
        }

        private static uint RdU32BE(byte[] b, int o)
        {
            return ((uint)b[o] << 24) | ((uint)b[o + 1] << 16) | ((uint)b[o + 2] << 8) | b[o + 3];
        }
        private static uint RdU32LE(byte[] b, int o)
        {
            return (uint)b[o] | ((uint)b[o + 1] << 8) | ((uint)b[o + 2] << 16) | ((uint)b[o + 3] << 24);
        }
        private static ushort RdU16LE(byte[] b, int o)
        {
            return (ushort)(b[o] | (b[o + 1] << 8));
        }
        private static ushort RdU16BE(byte[] b, int o)
        {
            return (ushort)((b[o] << 8) | b[o + 1]);
        }
        private static ulong RdU64LE(byte[] b, int o)
        {
            return (ulong)RdU32LE(b, o) | ((ulong)RdU32LE(b, o + 4) << 32);
        }

        private static int ParseTrackNum(string s)
        {
            if (String.IsNullOrWhiteSpace(s)) return 0;
            int slash = s.IndexOf('/');
            if (slash >= 0) s = s.Substring(0, slash);
            int n;
            return Int32.TryParse(s.Trim(), NumberStyles.Integer, CultureInfo.InvariantCulture, out n) ? n : 0;
        }

        // ---- FLAC ----
        private static void ParseFlac(string path, PlayerTrack t)
        {
            using (var fs = File.OpenRead(path))
            {
                byte[] magic = new byte[4];
                if (fs.Read(magic, 0, 4) != 4) return;
                if (magic[0] == 'I' && magic[1] == 'D' && magic[2] == '3')
                {
                    long afterId3 = ParseId3v2At(fs, 0, t);
                    fs.Position = afterId3;
                    if (fs.Read(magic, 0, 4) != 4) return;
                }
                if (Encoding.ASCII.GetString(magic) != "fLaC") return;
                bool last = false;
                byte[] hdr = new byte[4];
                while (!last && fs.Read(hdr, 0, 4) == 4)
                {
                    last = (hdr[0] & 0x80) != 0;
                    int type = hdr[0] & 0x7F;
                    int len = (hdr[1] << 16) | (hdr[2] << 8) | hdr[3];
                    long nextPos = fs.Position + len;
                    if (type == 0 && len >= 34)
                    {
                        byte[] si = new byte[34];
                        if (fs.Read(si, 0, 34) == 34)
                        {
                            int sr = (si[10] << 12) | (si[11] << 4) | (si[12] >> 4);
                            int bps = (((si[12] & 1) << 4) | (si[13] >> 4)) + 1;
                            ulong samples = (((ulong)(si[13] & 0x0F)) << 32) | ((ulong)si[14] << 24) | ((ulong)si[15] << 16) | ((ulong)si[16] << 8) | si[17];
                            t.SampleRate = sr;
                            t.BitDepth = bps;
                            if (sr > 0 && samples > 0) t.DurationSec = (double)samples / sr;
                        }
                    }
                    else if (type == 4 && len > 8 && len < 2 * 1024 * 1024)
                    {
                        byte[] vc = new byte[len];
                        if (fs.Read(vc, 0, len) == len)
                        {
                            int pos = 0;
                            uint vlen = RdU32LE(vc, pos); pos += 4 + (int)vlen;
                            if (pos + 4 <= len)
                            {
                                uint count = RdU32LE(vc, pos); pos += 4;
                                for (uint i = 0; i < count && pos + 4 <= len; i++)
                                {
                                    uint clen = RdU32LE(vc, pos); pos += 4;
                                    if (pos + (int)clen > len) break;
                                    string entry = DecodeSmartText(vc, pos, (int)clen);
                                    pos += (int)clen;
                                    int eq = entry.IndexOf('=');
                                    if (eq <= 0) continue;
                                    string k = entry.Substring(0, eq).ToUpperInvariant();
                                    string v = entry.Substring(eq + 1).Trim();
                                    if (k == "TITLE" && v.Length > 0) t.Title = v;
                                    else if (k == "ARTIST" && v.Length > 0) t.Artist = v;
                                    else if (k == "ALBUMARTIST" && String.IsNullOrEmpty(t.Artist) && v.Length > 0) t.Artist = v;
                                    else if (k == "ALBUM" && v.Length > 0) t.Album = v;
                                    else if (k == "TRACKNUMBER") t.TrackNumber = ParseTrackNum(v);
                                }
                            }
                        }
                    }
                    fs.Position = nextPos;
                }
            }
        }

        private static byte[] ExtractFlacPicture(string path)
        {
            using (var fs = File.OpenRead(path))
            {
                byte[] magic = new byte[4];
                if (fs.Read(magic, 0, 4) != 4) return null;
                if (magic[0] == 'I' && magic[1] == 'D' && magic[2] == '3')
                {
                    fs.Position = 0;
                    byte[] h = new byte[10];
                    if (fs.Read(h, 0, 10) == 10)
                    {
                        int sz = ((h[6] & 0x7F) << 21) | ((h[7] & 0x7F) << 14) | ((h[8] & 0x7F) << 7) | (h[9] & 0x7F);
                        fs.Position = Math.Min(fs.Length, 10 + sz);
                    }
                    if (fs.Read(magic, 0, 4) != 4) return null;
                }
                if (Encoding.ASCII.GetString(magic) != "fLaC") return null;
                bool last = false;
                byte[] hdr = new byte[4];
                while (!last && fs.Read(hdr, 0, 4) == 4)
                {
                    last = (hdr[0] & 0x80) != 0;
                    int type = hdr[0] & 0x7F;
                    int len = (hdr[1] << 16) | (hdr[2] << 8) | hdr[3];
                    long nextPos = fs.Position + len;
                    if (type == 6 && len > 32 && len < 16 * 1024 * 1024)
                    {
                        byte[] buf = new byte[len];
                        if (fs.Read(buf, 0, len) == len)
                        {
                            int p = 4; // picType
                            uint mimeLen = RdU32BE(buf, p); p += 4 + (int)mimeLen;
                            if (p + 4 <= len)
                            {
                                uint descLen = RdU32BE(buf, p); p += 4 + (int)descLen;
                                p += 16; // w, h, depth, colors
                                if (p + 4 <= len)
                                {
                                    uint picLen = RdU32BE(buf, p); p += 4;
                                    if (picLen > 0 && p + (int)picLen <= len)
                                    {
                                        byte[] img = new byte[picLen];
                                        Array.Copy(buf, p, img, 0, (int)picLen);
                                        return img;
                                    }
                                }
                            }
                        }
                    }
                    fs.Position = nextPos;
                }
            }
            return null;
        }

        // ---- WAV ----
        private static void ParseWav(string path, PlayerTrack t)
        {
            using (var fs = File.OpenRead(path))
            {
                byte[] riff = new byte[12];
                if (fs.Read(riff, 0, 12) != 12 || Encoding.ASCII.GetString(riff, 0, 4) != "RIFF") return;
                int blockAlign = 0;
                byte[] hdr = new byte[8];
                while (fs.Read(hdr, 0, 8) == 8)
                {
                    string id = Encoding.ASCII.GetString(hdr, 0, 4);
                    uint sz = RdU32LE(hdr, 4);
                    long dataPos = fs.Position;
                    if (id == "fmt " && sz >= 16)
                    {
                        byte[] b = new byte[16];
                        if (fs.Read(b, 0, 16) == 16)
                        {
                            t.SampleRate = (int)RdU32LE(b, 4);
                            blockAlign = RdU16LE(b, 12);
                            t.BitDepth = RdU16LE(b, 14);
                        }
                    }
                    else if (id == "data" && blockAlign > 0 && t.SampleRate > 0)
                    {
                        t.DurationSec = (double)(sz / (uint)blockAlign) / t.SampleRate;
                    }
                    else if (id == "LIST" && sz >= 12 && sz < 256 * 1024)
                    {
                        byte[] lb = new byte[sz];
                        if (fs.Read(lb, 0, (int)sz) == (int)sz && Encoding.ASCII.GetString(lb, 0, 4) == "INFO")
                        {
                            int p = 4;
                            while (p + 8 <= lb.Length)
                            {
                                string sub = Encoding.ASCII.GetString(lb, p, 4);
                                uint ssz = RdU32LE(lb, p + 4);
                                p += 8;
                                if (p + (int)ssz > lb.Length) break;
                                string val = DecodeSmartText(lb, p, (int)ssz);
                                if (sub == "INAM" && val.Length > 0) t.Title = val;
                                else if (sub == "IART" && val.Length > 0) t.Artist = val;
                                else if (sub == "IPRD" && val.Length > 0) t.Album = val;
                                else if (sub == "ITRK") t.TrackNumber = ParseTrackNum(val);
                                p += (int)ssz + ((int)ssz & 1);
                            }
                        }
                    }
                    else if ((id == "id3 " || id == "ID3 ") && sz > 10 && sz < 16 * 1024 * 1024)
                    {
                        ParseId3v2At(fs, dataPos, t);
                    }
                    long next = dataPos + sz + (sz & 1);
                    if (next > fs.Length || next <= dataPos) break;
                    fs.Position = next;
                }
            }
        }

        private static byte[] ExtractWavPicture(string path)
        {
            using (var fs = File.OpenRead(path))
            {
                byte[] riff = new byte[12];
                if (fs.Read(riff, 0, 12) != 12 || Encoding.ASCII.GetString(riff, 0, 4) != "RIFF") return null;
                byte[] hdr = new byte[8];
                while (fs.Read(hdr, 0, 8) == 8)
                {
                    string id = Encoding.ASCII.GetString(hdr, 0, 4);
                    uint sz = RdU32LE(hdr, 4);
                    long dataPos = fs.Position;
                    if ((id == "id3 " || id == "ID3 ") && sz > 10 && sz < 16 * 1024 * 1024)
                        return ExtractId3v2PictureFromStream(fs, dataPos);
                    long next = dataPos + sz + (sz & 1);
                    if (next > fs.Length || next <= dataPos) break;
                    fs.Position = next;
                }
            }
            return null;
        }

        private static byte[] ExtractAiffPicture(string path)
        {
            using (var fs = File.OpenRead(path))
            {
                byte[] form = new byte[12];
                if (fs.Read(form, 0, 12) != 12 || Encoding.ASCII.GetString(form, 0, 4) != "FORM") return null;
                byte[] hdr = new byte[8];
                while (fs.Read(hdr, 0, 8) == 8)
                {
                    string id = Encoding.ASCII.GetString(hdr, 0, 4);
                    uint sz = RdU32BE(hdr, 4);
                    long dataPos = fs.Position;
                    if (id == "ID3 " && sz > 10 && sz < 16 * 1024 * 1024)
                        return ExtractId3v2PictureFromStream(fs, dataPos);
                    long next = dataPos + sz + (sz & 1);
                    if (next > fs.Length || next <= dataPos) break;
                    fs.Position = next;
                }
            }
            return null;
        }

        // ---- AIFF ----
        private static void ParseAiff(string path, PlayerTrack t)
        {
            using (var fs = File.OpenRead(path))
            {
                byte[] form = new byte[12];
                if (fs.Read(form, 0, 12) != 12 || Encoding.ASCII.GetString(form, 0, 4) != "FORM") return;
                byte[] hdr = new byte[8];
                while (fs.Read(hdr, 0, 8) == 8)
                {
                    string id = Encoding.ASCII.GetString(hdr, 0, 4);
                    uint sz = RdU32BE(hdr, 4);
                    long dataPos = fs.Position;
                    if (id == "COMM" && sz >= 18)
                    {
                        byte[] b = new byte[18];
                        if (fs.Read(b, 0, 18) == 18)
                        {
                            uint frames = RdU32BE(b, 2);
                            t.BitDepth = RdU16BE(b, 6);
                            int expon = ((b[8] & 0x7F) << 8) | b[9];
                            uint hi = RdU32BE(b, 10);
                            double sr = hi * Math.Pow(2.0, expon - 16383 - 31);
                            t.SampleRate = (int)Math.Round(sr);
                            if (t.SampleRate > 0) t.DurationSec = (double)frames / t.SampleRate;
                        }
                    }
                    else if (id == "ID3 " && sz > 10)
                    {
                        ParseId3v2At(fs, dataPos, t);
                    }
                    long next = dataPos + sz + (sz & 1);
                    if (next > fs.Length || next <= dataPos) break;
                    fs.Position = next;
                }
            }
        }

        // ---- DSF ----
        private static void ParseDsf(string path, PlayerTrack t)
        {
            using (var fs = File.OpenRead(path))
            {
                byte[] dsd = new byte[28];
                if (fs.Read(dsd, 0, 28) != 28 || Encoding.ASCII.GetString(dsd, 0, 4) != "DSD ") return;
                ulong metaOff = RdU64LE(dsd, 20);
                byte[] fmt = new byte[52];
                if (fs.Read(fmt, 0, 52) == 52 && Encoding.ASCII.GetString(fmt, 0, 4) == "fmt ")
                {
                    uint dsdRate = RdU32LE(fmt, 28);
                    ulong sampleCount = RdU64LE(fmt, 36);
                    t.SampleRate = (int)dsdRate;
                    t.BitDepth = 1;
                    if (dsdRate > 0)
                    {
                        t.DurationSec = (double)sampleCount / dsdRate;
                        uint ratio = (dsdRate % 44100 == 0) ? (dsdRate / 44100) : (dsdRate / 48000);
                        t.Codec = "DSD" + ratio.ToString(CultureInfo.InvariantCulture);
                    }
                }
                if (metaOff > 0 && (long)metaOff < fs.Length)
                    ParseId3v2At(fs, (long)metaOff, t);
            }
        }

        private static byte[] ExtractDsfPicture(string path)
        {
            using (var fs = File.OpenRead(path))
            {
                byte[] dsd = new byte[28];
                if (fs.Read(dsd, 0, 28) != 28 || Encoding.ASCII.GetString(dsd, 0, 4) != "DSD ") return null;
                ulong metaOff = RdU64LE(dsd, 20);
                if (metaOff > 0 && (long)metaOff < fs.Length)
                    return ExtractId3v2Picture(path, (long)metaOff);
            }
            return null;
        }

        // ---- MP3 & ID3v2 ----
        private static void ParseMp3(string path, PlayerTrack t)
        {
            using (var fs = File.OpenRead(path))
            {
                long audioStart = ParseId3v2At(fs, 0, t);
                fs.Position = audioStart;
                byte[] scan = new byte[Math.Min(16384, (int)Math.Max(0, fs.Length - audioStart))];
                int got = fs.Read(scan, 0, scan.Length);
                int[] brTable = new[] { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
                int[] srTable = new[] { 44100, 48000, 32000, 0 };
                for (int i = 0; i + 4 <= got; i++)
                {
                    if (scan[i] == 0xFF && (scan[i + 1] & 0xE0) == 0xE0)
                    {
                        int ver = (scan[i + 1] >> 3) & 3;
                        int layer = (scan[i + 1] >> 1) & 3;
                        int bri = (scan[i + 2] >> 4) & 0xF;
                        int sri = (scan[i + 2] >> 2) & 3;
                        if (ver == 3 && layer == 1 && bri > 0 && bri < 15 && sri < 3)
                        {
                            t.SampleRate = srTable[sri];
                            int kbps = brTable[bri];
                            long audioBytes = Math.Max(0, fs.Length - audioStart - i);
                            if (kbps > 0) t.DurationSec = (audioBytes * 8.0) / (kbps * 1000.0);
                            break;
                        }
                    }
                }
                if (String.IsNullOrEmpty(t.Artist) && String.IsNullOrEmpty(t.Album) && fs.Length >= 128)
                {
                    fs.Position = fs.Length - 128;
                    byte[] v1 = new byte[128];
                    if (fs.Read(v1, 0, 128) == 128 && v1[0] == 'T' && v1[1] == 'A' && v1[2] == 'G')
                    {
                        string title = DecodeSmartText(v1, 3, 30);
                        string artist = DecodeSmartText(v1, 33, 30);
                        string album = DecodeSmartText(v1, 63, 30);
                        if (title.Length > 0) t.Title = title;
                        if (artist.Length > 0) t.Artist = artist;
                        if (album.Length > 0) t.Album = album;
                        if (v1[125] == 0 && v1[126] > 0) t.TrackNumber = v1[126];
                    }
                }
            }
        }

        private static long ParseId3v2At(FileStream fs, long offset, PlayerTrack t)
        {
            fs.Position = offset;
            byte[] h = new byte[10];
            if (fs.Read(h, 0, 10) != 10 || h[0] != 'I' || h[1] != 'D' || h[2] != '3') return offset;
            int ver = h[3];
            byte flags = h[5];
            int tagSize = ((h[6] & 0x7F) << 21) | ((h[7] & 0x7F) << 14) | ((h[8] & 0x7F) << 7) | (h[9] & 0x7F);
            long tagEnd = Math.Min(fs.Length, offset + 10 + tagSize);
            if (ver < 2 || ver > 4 || tagSize <= 0 || tagSize > 32 * 1024 * 1024) return tagEnd;

            // Skip optional ID3v2.3/v2.4 extended header
            if (ver >= 3 && (flags & 0x40) != 0 && fs.Position + 4 <= tagEnd)
            {
                byte[] eh = new byte[4];
                if (fs.Read(eh, 0, 4) == 4)
                {
                    int extSz = (ver == 4)
                        ? (((eh[0] & 0x7F) << 21) | ((eh[1] & 0x7F) << 14) | ((eh[2] & 0x7F) << 7) | (eh[3] & 0x7F))
                        : (int)RdU32BE(eh, 0);
                    int skip = (ver == 4) ? Math.Max(0, extSz - 4) : extSz;
                    if (fs.Position + skip <= tagEnd) fs.Position += skip;
                }
            }

            int hdrLen = (ver == 2) ? 6 : 10;
            byte[] fhdr = new byte[10];
            while (fs.Position + hdrLen <= tagEnd)
            {
                if (fs.Read(fhdr, 0, hdrLen) != hdrLen) break;
                if (fhdr[0] == 0) break;
                string fid;
                int fsz;
                if (ver == 2)
                {
                    fid = Encoding.ASCII.GetString(fhdr, 0, 3);
                    fsz = (fhdr[3] << 16) | (fhdr[4] << 8) | fhdr[5];
                }
                else
                {
                    fid = Encoding.ASCII.GetString(fhdr, 0, 4);
                    fsz = (ver == 4)
                        ? (((fhdr[4] & 0x7F) << 21) | ((fhdr[5] & 0x7F) << 14) | ((fhdr[6] & 0x7F) << 7) | (fhdr[7] & 0x7F))
                        : (int)RdU32BE(fhdr, 4);
                }
                if (fsz <= 0 || fs.Position + fsz > tagEnd) break;
                long nextFrame = fs.Position + fsz;

                bool isTarget = (fid == "TIT2" || fid == "TPE1" || fid == "TPE2" || fid == "TALB" || fid == "TRCK" ||
                                 fid == "TT2"  || fid == "TP1"  || fid == "TP2"  || fid == "TAL"  || fid == "TRK");
                if (isTarget && fsz < 65536)
                {
                    byte[] payload = new byte[fsz];
                    if (fs.Read(payload, 0, fsz) == fsz)
                    {
                        string val = DecodeId3Text(payload, 0, fsz);
                        if ((fid == "TIT2" || fid == "TT2") && val.Length > 0) t.Title = val;
                        else if ((fid == "TPE1" || fid == "TP1") && val.Length > 0) t.Artist = val;
                        else if ((fid == "TPE2" || fid == "TP2") && String.IsNullOrEmpty(t.Artist) && val.Length > 0) t.Artist = val;
                        else if ((fid == "TALB" || fid == "TAL") && val.Length > 0) t.Album = val;
                        else if (fid == "TRCK" || fid == "TRK") t.TrackNumber = ParseTrackNum(val);
                    }
                }
                fs.Position = nextFrame;
            }
            return tagEnd;
        }

        private static byte[] ExtractId3v2Picture(string path, long offset)
        {
            using (var fs = File.OpenRead(path))
                return ExtractId3v2PictureFromStream(fs, offset);
        }

        private static byte[] ExtractId3v2PictureFromStream(FileStream fs, long offset)
        {
            fs.Position = offset;
            byte[] h = new byte[10];
            if (fs.Read(h, 0, 10) != 10 || h[0] != 'I' || h[1] != 'D' || h[2] != '3') return null;
            int ver = h[3];
            byte flags = h[5];
            int tagSize = ((h[6] & 0x7F) << 21) | ((h[7] & 0x7F) << 14) | ((h[8] & 0x7F) << 7) | (h[9] & 0x7F);
            long tagEnd = Math.Min(fs.Length, offset + 10 + tagSize);
            if (ver < 2 || ver > 4 || tagSize <= 0 || tagSize > 32 * 1024 * 1024) return null;

            if (ver >= 3 && (flags & 0x40) != 0 && fs.Position + 4 <= tagEnd)
            {
                byte[] eh = new byte[4];
                if (fs.Read(eh, 0, 4) == 4)
                {
                    int extSz = (ver == 4)
                        ? (((eh[0] & 0x7F) << 21) | ((eh[1] & 0x7F) << 14) | ((eh[2] & 0x7F) << 7) | (eh[3] & 0x7F))
                        : (int)RdU32BE(eh, 0);
                    int skip = (ver == 4) ? Math.Max(0, extSz - 4) : extSz;
                    if (fs.Position + skip <= tagEnd) fs.Position += skip;
                }
            }

            int hdrLen = (ver == 2) ? 6 : 10;
            byte[] fhdr = new byte[10];
            while (fs.Position + hdrLen <= tagEnd)
            {
                if (fs.Read(fhdr, 0, hdrLen) != hdrLen) break;
                if (fhdr[0] == 0) break;
                string fid = (ver == 2) ? Encoding.ASCII.GetString(fhdr, 0, 3) : Encoding.ASCII.GetString(fhdr, 0, 4);
                int fsz = (ver == 2)
                    ? ((fhdr[3] << 16) | (fhdr[4] << 8) | fhdr[5])
                    : (ver == 4
                        ? (((fhdr[4] & 0x7F) << 21) | ((fhdr[5] & 0x7F) << 14) | ((fhdr[6] & 0x7F) << 7) | (fhdr[7] & 0x7F))
                        : (int)RdU32BE(fhdr, 4));
                if (fsz <= 0 || fs.Position + fsz > tagEnd) break;
                long nextFrame = fs.Position + fsz;
                if ((fid == "APIC" || fid == "PIC") && fsz > 16 && fsz < 16 * 1024 * 1024)
                {
                    byte[] buf = new byte[fsz];
                    if (fs.Read(buf, 0, fsz) == fsz)
                    {
                        int enc = buf[0];
                        int q = 1;
                        if (fid == "PIC") q += 3; // 3-byte image format ("JPG"/"PNG")
                        else { while (q < fsz && buf[q] != 0) q++; q += 1; } // mime + null
                        q += 1; // pictureType
                        if (enc == 1 || enc == 2)
                        {
                            while (q + 1 < fsz && !(buf[q] == 0 && buf[q + 1] == 0)) q += 2;
                            q += 2;
                        }
                        else
                        {
                            while (q < fsz && buf[q] != 0) q++;
                            q += 1;
                        }
                        int imgLen = fsz - q;
                        if (imgLen > 32)
                        {
                            byte[] img = new byte[imgLen];
                            Array.Copy(buf, q, img, 0, imgLen);
                            return img;
                        }
                    }
                }
                fs.Position = nextFrame;
            }
            return null;
        }

        private static string DecodeId3Text(byte[] buf, int offset, int len)
        {
            if (len <= 1) return "";
            byte enc = buf[offset];
            int s = offset + 1;
            int n = len - 1;
            try
            {
                if (enc == 3) return DecodeSmartText(buf, s, n);
                if (enc == 1 && n >= 2)
                {
                    bool be = (buf[s] == 0xFE && buf[s + 1] == 0xFF);
                    bool le = (buf[s] == 0xFF && buf[s + 1] == 0xFE);
                    if (be || le) { s += 2; n -= 2; }
                    else if (n >= 2 && buf[s] == 0 && buf[s + 1] != 0) be = true;
                    return (be ? Encoding.BigEndianUnicode : Encoding.Unicode).GetString(buf, s, n).TrimEnd('\0').Trim();
                }
                if (enc == 2) return Encoding.BigEndianUnicode.GetString(buf, s, n).TrimEnd('\0').Trim();
                // enc == 0 (ISO-8859-1): Japanese taggers frequently write Shift-JIS or UTF-8 here
                return DecodeSmartText(buf, s, n);
            }
            catch (Exception) { return ""; }
        }

        // ---- M4A / MP4 ----
        private static void ParseMp4(string path, PlayerTrack t)
        {
            using (var fs = File.OpenRead(path))
            {
                ScanMp4Atoms(fs, 0, fs.Length, t, null);
            }
        }

        private static byte[] ExtractMp4Cover(string path)
        {
            byte[] found = null;
            using (var fs = File.OpenRead(path))
            {
                ScanMp4Atoms(fs, 0, fs.Length, null, bytes => { if (found == null) found = bytes; });
            }
            return found;
        }

        private static void ScanMp4Atoms(FileStream fs, long start, long end, PlayerTrack t, Action<byte[]> onCover)
        {
            long pos = start;
            byte[] hdr = new byte[8];
            while (pos + 8 <= end)
            {
                fs.Position = pos;
                if (fs.Read(hdr, 0, 8) != 8) break;
                long sz = RdU32BE(hdr, 0);
                string atom = Encoding.GetEncoding(1252).GetString(hdr, 4, 4);
                long dataStart = pos + 8;
                if (sz == 1)
                {
                    byte[] ext = new byte[8];
                    if (fs.Read(ext, 0, 8) != 8) break;
                    sz = (long)(((ulong)RdU32BE(ext, 0) << 32) | RdU32BE(ext, 4));
                    dataStart += 8;
                }
                else if (sz == 0) sz = end - pos;
                if (sz < 8 || pos + sz > end) break;
                long atomEnd = pos + sz;

                if (atom == "moov" || atom == "udta" || atom == "ilst")
                {
                    ScanMp4Atoms(fs, dataStart, atomEnd, t, onCover);
                }
                else if (atom == "meta" && dataStart + 4 < atomEnd)
                {
                    ScanMp4Atoms(fs, dataStart + 4, atomEnd, t, onCover);
                }
                else if (atom == "mvhd" && t != null && atomEnd - dataStart >= 24)
                {
                    byte[] b = new byte[28];
                    int got = fs.Read(b, 0, (int)Math.Min(28, atomEnd - dataStart));
                    if (got >= 20 && b[0] == 0)
                    {
                        uint ts = RdU32BE(b, 12);
                        uint dur = RdU32BE(b, 16);
                        if (ts > 0) t.DurationSec = (double)dur / ts;
                    }
                }
                else if (atom == "\u00A9nam" || atom == "\u00A9ART" || atom == "\u00A9alb" || atom == "trkn" || atom == "covr")
                {
                    // Locate inner "data" atom
                    long p = dataStart;
                    if (p + 16 <= atomEnd)
                    {
                        fs.Position = p;
                        byte[] dh = new byte[16];
                        if (fs.Read(dh, 0, 16) == 16 && Encoding.ASCII.GetString(dh, 4, 4) == "data")
                        {
                            int dsz = (int)RdU32BE(dh, 0) - 16;
                            if (dsz > 0 && p + 16 + dsz <= atomEnd)
                            {
                                if (atom == "covr" && onCover != null && dsz < 16 * 1024 * 1024)
                                {
                                    byte[] img = new byte[dsz];
                                    if (fs.Read(img, 0, dsz) == dsz) onCover(img);
                                }
                                else if (t != null && dsz < 65536)
                                {
                                    byte[] val = new byte[dsz];
                                    if (fs.Read(val, 0, dsz) == dsz)
                                    {
                                        if (atom == "trkn" && dsz >= 4) t.TrackNumber = RdU16BE(val, 2);
                                        else
                                        {
                                            string str = DecodeSmartText(val, 0, val.Length);
                                            if (atom == "\u00A9nam" && str.Length > 0) t.Title = str;
                                            else if (atom == "\u00A9ART" && str.Length > 0) t.Artist = str;
                                            else if (atom == "\u00A9alb" && str.Length > 0) t.Album = str;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                pos = atomEnd;
            }
        }
    }
}

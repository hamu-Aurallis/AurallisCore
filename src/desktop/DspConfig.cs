using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using System.Xml;
using System.Xml.Serialization;

namespace AurallisCore.Desktop
{
    public sealed class PeqBandConfig
    {
        public bool Enabled;
        public string Type = "PK"; // PK, LSC, HSC, LP, HP
        public double FreqHz = 1000.0;
        public double GainDb = 0.0;
        public double Q = 1.41;

        internal void Normalize(double defaultFreq)
        {
            if (Type != "PK" && Type != "LSC" && Type != "HSC" && Type != "LP" && Type != "HP")
                Type = "PK";
            if (Double.IsNaN(FreqHz) || Double.IsInfinity(FreqHz) || FreqHz < 10.0 || FreqHz > 24000.0)
                FreqHz = defaultFreq;
            if (Double.IsNaN(GainDb) || Double.IsInfinity(GainDb)) GainDb = 0.0;
            GainDb = Math.Round(Math.Max(-24.0, Math.Min(24.0, GainDb)) * 10.0) / 10.0;
            if (Double.IsNaN(Q) || Double.IsInfinity(Q)) Q = 1.41;
            Q = Math.Round(Math.Max(0.1, Math.Min(20.0, Q)) * 100.0) / 100.0;
        }

        internal PeqBandConfig Clone()
        {
            return new PeqBandConfig {
                Enabled = Enabled,
                Type = Type,
                FreqHz = FreqHz,
                GainDb = GainDb,
                Q = Q
            };
        }
    }

    public sealed class PeqPresetSlot
    {
        internal const int BandCount = 12;
        internal static readonly double[] DefaultFreqs = new[] {
            32.0, 64.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 12000.0, 16000.0, 20000.0
        };

        public string Name = "Preset 1";
        public double PreampDb = 0.0;
        public List<PeqBandConfig> Bands = new List<PeqBandConfig>();

        internal void Normalize(int slotIndex)
        {
            if (String.IsNullOrWhiteSpace(Name))
                Name = "Preset " + (slotIndex + 1).ToString(CultureInfo.InvariantCulture);
            if (Double.IsNaN(PreampDb) || Double.IsInfinity(PreampDb)) PreampDb = 0.0;
            PreampDb = Math.Round(Math.Max(-24.0, Math.Min(12.0, PreampDb)) * 10.0) / 10.0;
            if (Bands == null) Bands = new List<PeqBandConfig>();
            while (Bands.Count < BandCount)
            {
                int idx = Bands.Count;
                Bands.Add(new PeqBandConfig {
                    Enabled = false,
                    Type = idx == 0 ? "LSC" : (idx == BandCount - 1 ? "HSC" : "PK"),
                    FreqHz = DefaultFreqs[idx],
                    GainDb = 0.0,
                    Q = idx == 0 || idx == BandCount - 1 ? 0.71 : 1.41
                });
            }
            if (Bands.Count > BandCount)
                Bands.RemoveRange(BandCount, Bands.Count - BandCount);
            for (int i = 0; i < BandCount; i++)
            {
                if (Bands[i] == null) Bands[i] = new PeqBandConfig();
                Bands[i].Normalize(DefaultFreqs[i]);
            }
        }

        internal void ResetBands()
        {
            PreampDb = 0.0;
            Bands = new List<PeqBandConfig>();
            Normalize(0);
        }

        internal double ComputeRecommendedPreampDb()
        {
            const double fs = 96000.0;
            double maxGainDb = 0.0;
            for (int k = 0; k <= 240; k++)
            {
                double freq = 20.0 * Math.Pow(1000.0, k / 240.0); // 20 Hz .. 20 kHz
                double w = 2.0 * Math.PI * freq / fs;
                double totalDb = 0.0;
                for (int i = 0; i < Bands.Count; i++)
                {
                    var b = Bands[i];
                    if (!b.Enabled) continue;
                    totalDb += BandMagnitudeDb(b, w, fs);
                }
                if (totalDb > maxGainDb) maxGainDb = totalDb;
            }
            if (maxGainDb <= 0.05) return 0.0;
            double rec = -Math.Ceiling(maxGainDb * 10.0) / 10.0;
            return Math.Max(-24.0, Math.Min(0.0, rec));
        }

        internal void EvaluateResponseDb(double[] freqsHz, double[] totalDb, double[] selectedDb, int selectedIndex)
        {
            const double fs = 96000.0;
            for (int k = 0; k < freqsHz.Length; k++)
            {
                double w = 2.0 * Math.PI * freqsHz[k] / fs;
                double sum = 0.0;
                double sel = 0.0;
                for (int i = 0; i < Bands.Count; i++)
                {
                    var b = Bands[i];
                    if (!b.Enabled) continue;
                    double mag = BandMagnitudeDb(b, w, fs);
                    sum += mag;
                    if (i == selectedIndex) sel = mag;
                }
                totalDb[k] = sum;
                if (selectedDb != null) selectedDb[k] = sel;
            }
        }

        internal static double BandMagnitudeDb(PeqBandConfig band, double w, double fs)
        {
            double fc = Math.Max(10.0, Math.Min(0.48 * fs, band.FreqHz));
            double q = Math.Max(0.1, Math.Min(20.0, band.Q));
            double w0 = 2.0 * Math.PI * fc / fs;
            double cosW0 = Math.Cos(w0);
            double sinW0 = Math.Sin(w0);
            double alpha = sinW0 / (2.0 * q);
            double a = Math.Pow(10.0, band.GainDb / 40.0);

            double b0 = 1.0, b1 = 0.0, b2 = 0.0, a0 = 1.0, a1 = 0.0, a2 = 0.0;
            if (band.Type == "PK")
            {
                if (Math.Abs(band.GainDb) < 1e-6) return 0.0;
                b0 = 1.0 + alpha * a;
                b1 = -2.0 * cosW0;
                b2 = 1.0 - alpha * a;
                a0 = 1.0 + alpha / a;
                a1 = -2.0 * cosW0;
                a2 = 1.0 - alpha / a;
            }
            else if (band.Type == "LSC")
            {
                if (Math.Abs(band.GainDb) < 1e-6) return 0.0;
                double s = 2.0 * Math.Sqrt(a) * alpha;
                b0 = a * ((a + 1.0) - (a - 1.0) * cosW0 + s);
                b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cosW0);
                b2 = a * ((a + 1.0) - (a - 1.0) * cosW0 - s);
                a0 = (a + 1.0) + (a - 1.0) * cosW0 + s;
                a1 = -2.0 * ((a - 1.0) + (a + 1.0) * cosW0);
                a2 = (a + 1.0) + (a - 1.0) * cosW0 - s;
            }
            else if (band.Type == "HSC")
            {
                if (Math.Abs(band.GainDb) < 1e-6) return 0.0;
                double s = 2.0 * Math.Sqrt(a) * alpha;
                b0 = a * ((a + 1.0) + (a - 1.0) * cosW0 + s);
                b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cosW0);
                b2 = a * ((a + 1.0) + (a - 1.0) * cosW0 - s);
                a0 = (a + 1.0) - (a - 1.0) * cosW0 + s;
                a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cosW0);
                a2 = (a + 1.0) - (a - 1.0) * cosW0 - s;
            }
            else if (band.Type == "LP")
            {
                b0 = 0.5 * (1.0 - cosW0);
                b1 = 1.0 - cosW0;
                b2 = 0.5 * (1.0 - cosW0);
                a0 = 1.0 + alpha;
                a1 = -2.0 * cosW0;
                a2 = 1.0 - alpha;
            }
            else if (band.Type == "HP")
            {
                b0 = 0.5 * (1.0 + cosW0);
                b1 = -(1.0 + cosW0);
                b2 = 0.5 * (1.0 + cosW0);
                a0 = 1.0 + alpha;
                a1 = -2.0 * cosW0;
                a2 = 1.0 - alpha;
            }

            b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
            double c1 = Math.Cos(w), s1 = Math.Sin(w);
            double c2 = Math.Cos(2.0 * w), s2 = Math.Sin(2.0 * w);
            double numR = b0 + b1 * c1 + b2 * c2;
            double numI = -b1 * s1 - b2 * s2;
            double denR = 1.0 + a1 * c1 + a2 * c2;
            double denI = -a1 * s1 - a2 * s2;
            double mag2 = (numR * numR + numI * numI) / Math.Max(1e-24, denR * denR + denI * denI);
            return 10.0 * Math.Log10(Math.Max(1e-24, mag2));
        }

        internal PeqPresetSlot Clone()
        {
            var copy = new PeqPresetSlot {
                Name = Name,
                PreampDb = PreampDb,
                Bands = new List<PeqBandConfig>(Bands.Count)
            };
            for (int i = 0; i < Bands.Count; i++)
                copy.Bands.Add(Bands[i].Clone());
            return copy;
        }
    }

    public sealed class PreDspSettings
    {
        internal const int SlotCount = 10;

        public bool PeqEnabled;
        public int ActivePeqSlot;
        public List<PeqPresetSlot> PeqSlots = new List<PeqPresetSlot>();

        public bool ConvEnabled;
        public string ConvPath = "";
        public double ConvGainDb = 0.0;

        public string Crossfeed = ""; // legacy migration field
        public int CrossfeedLevel;    // 0 (OFF) .. 10 (Max), 5 = Standard
        public int CrossfeedMode;     // 0 = BS2B Standard, 1 = Advanced ITD
        public bool NosSincComp;      // NOS DAC linear-phase inverse-sinc roll-off compensation
        public double BalanceDb = 0.0;   // -6.0 .. +6.0
        public bool InvertPolarity;

        public bool LoudnessEnabled;
        public double LoudnessBassDb = 6.0;    // 0.0 .. 10.0
        public double LoudnessTrebleDb = 4.0;  // 0.0 .. 10.0
        public double LoudnessVolRefDb = -5.0; // -60.0 .. 0.0

        internal void Normalize()
        {
            if (PeqSlots == null) PeqSlots = new List<PeqPresetSlot>();
            while (PeqSlots.Count < SlotCount)
            {
                var slot = new PeqPresetSlot { Name = "Preset " + (PeqSlots.Count + 1).ToString(CultureInfo.InvariantCulture) };
                slot.Normalize(PeqSlots.Count);
                PeqSlots.Add(slot);
            }
            if (PeqSlots.Count > SlotCount)
                PeqSlots.RemoveRange(SlotCount, PeqSlots.Count - SlotCount);
            for (int i = 0; i < SlotCount; i++)
            {
                if (PeqSlots[i] == null) PeqSlots[i] = new PeqPresetSlot();
                PeqSlots[i].Normalize(i);
            }
            if (ActivePeqSlot < 0 || ActivePeqSlot >= SlotCount) ActivePeqSlot = 0;
            if (ConvPath == null) ConvPath = "";
            if (Double.IsNaN(ConvGainDb) || Double.IsInfinity(ConvGainDb)) ConvGainDb = 0.0;
            ConvGainDb = Math.Round(Math.Max(-24.0, Math.Min(12.0, ConvGainDb)) * 10.0) / 10.0;
            if (!String.IsNullOrEmpty(Crossfeed))
            {
                if (Crossfeed == "natural") CrossfeedLevel = 5;
                else if (Crossfeed == "gentle") CrossfeedLevel = 3;
                else if (Crossfeed == "warm") CrossfeedLevel = 1;
                else if (Crossfeed == "off") CrossfeedLevel = 0;
                Crossfeed = "";
            }
            if (CrossfeedLevel < 0) CrossfeedLevel = 0;
            if (CrossfeedLevel > 10) CrossfeedLevel = 10;
            CrossfeedMode = (CrossfeedMode == 1) ? 1 : 0;
            if (Double.IsNaN(BalanceDb) || Double.IsInfinity(BalanceDb)) BalanceDb = 0.0;
            BalanceDb = Math.Round(Math.Max(-6.0, Math.Min(6.0, BalanceDb)) * 10.0) / 10.0;
            if (Double.IsNaN(LoudnessBassDb) || Double.IsInfinity(LoudnessBassDb)) LoudnessBassDb = 6.0;
            LoudnessBassDb = Math.Round(Math.Max(0.0, Math.Min(10.0, LoudnessBassDb)) * 10.0) / 10.0;
            if (Double.IsNaN(LoudnessTrebleDb) || Double.IsInfinity(LoudnessTrebleDb)) LoudnessTrebleDb = 4.0;
            LoudnessTrebleDb = Math.Round(Math.Max(0.0, Math.Min(10.0, LoudnessTrebleDb)) * 10.0) / 10.0;
            if (Double.IsNaN(LoudnessVolRefDb) || Double.IsInfinity(LoudnessVolRefDb)) LoudnessVolRefDb = -5.0;
            LoudnessVolRefDb = Math.Round(Math.Max(-60.0, Math.Min(0.0, LoudnessVolRefDb)) * 10.0) / 10.0;
        }

        internal double ComputeLoudnessFactor(double volumeDb)
        {
            if (!LoudnessEnabled) return 0.0;
            double drop = LoudnessVolRefDb - volumeDb;
            if (drop <= 0.0) return 0.0;
            return Math.Max(0.0, Math.Min(1.0, drop / 20.0));
        }

        internal PeqPresetSlot ActiveSlot()
        {
            Normalize();
            return PeqSlots[ActivePeqSlot];
        }

        internal bool HasActivePeq()
        {
            if (!PeqEnabled) return false;
            var slot = ActiveSlot();
            if (Math.Abs(slot.PreampDb) > 1e-6) return true;
            for (int i = 0; i < slot.Bands.Count; i++)
            {
                var b = slot.Bands[i];
                if (!b.Enabled) continue;
                if (b.Type == "LP" || b.Type == "HP" || Math.Abs(b.GainDb) > 1e-6) return true;
            }
            return false;
        }

        internal string Summary()
        {
            var tags = new List<string>();
            if (HasActivePeq()) tags.Add("PEQ");
            if (ConvEnabled && !String.IsNullOrWhiteSpace(ConvPath)) tags.Add("Conv");
            if (LoudnessEnabled) tags.Add("Loud");
            if (CrossfeedLevel > 0)
                tags.Add((CrossfeedMode == 1 ? "XFeed-ITD " : "XFeed ") + CrossfeedLevel.ToString(CultureInfo.InvariantCulture));
            if (NosSincComp) tags.Add("NOS-Sinc");
            if (Math.Abs(BalanceDb) > 1e-6) tags.Add("Bal");
            if (InvertPolarity) tags.Add("Inv180");
            return String.Join(" · ", tags.ToArray());
        }

        internal PreDspSettings Clone()
        {
            Normalize();
            var copy = new PreDspSettings {
                PeqEnabled = PeqEnabled,
                ActivePeqSlot = ActivePeqSlot,
                PeqSlots = new List<PeqPresetSlot>(SlotCount),
                ConvEnabled = ConvEnabled,
                ConvPath = ConvPath,
                ConvGainDb = ConvGainDb,
                CrossfeedLevel = CrossfeedLevel,
                CrossfeedMode = CrossfeedMode,
                NosSincComp = NosSincComp,
                BalanceDb = BalanceDb,
                InvertPolarity = InvertPolarity,
                LoudnessEnabled = LoudnessEnabled,
                LoudnessBassDb = LoudnessBassDb,
                LoudnessTrebleDb = LoudnessTrebleDb,
                LoudnessVolRefDb = LoudnessVolRefDb
            };
            for (int i = 0; i < PeqSlots.Count; i++)
                copy.PeqSlots.Add(PeqSlots[i].Clone());
            return copy;
        }
    }

    internal static class DspPresetStore
    {
        internal static readonly string DefaultXmlPath = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "AurallisCore", "dsp_presets.xml");

        internal static readonly string EngineCfgPath = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "AurallisCore", "predsp.cfg");

        internal static PreDspSettings Read()
        {
            PreDspSettings loaded;
            try
            {
                if (!File.Exists(DefaultXmlPath)) loaded = new PreDspSettings();
                else
                {
                    using (var file = File.OpenRead(DefaultXmlPath))
                    using (var reader = XmlReader.Create(file, new XmlReaderSettings { DtdProcessing = DtdProcessing.Prohibit }))
                        loaded = (PreDspSettings)new XmlSerializer(typeof(PreDspSettings)).Deserialize(reader);
                }
            }
            catch
            {
                loaded = new PreDspSettings();
            }
            loaded.Normalize();
            return loaded;
        }

        internal static void Write(PreDspSettings settings)
        {
            settings.Normalize();
            Directory.CreateDirectory(Path.GetDirectoryName(DefaultXmlPath));
            string temp = DefaultXmlPath + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                using (var writer = File.Create(temp))
                    new XmlSerializer(typeof(PreDspSettings)).Serialize(writer, settings);
                if (File.Exists(DefaultXmlPath)) File.Replace(temp, DefaultXmlPath, null);
                else File.Move(temp, DefaultXmlPath);
            }
            finally
            {
                if (File.Exists(temp)) File.Delete(temp);
            }
        }

        internal static string WriteEngineConfig(PreDspSettings settings)
        {
            settings.Normalize();
            Directory.CreateDirectory(Path.GetDirectoryName(EngineCfgPath));
            var sb = new StringBuilder();
            var inv = CultureInfo.InvariantCulture;
            var slot = settings.ActiveSlot();
            sb.AppendLine("# Aurallis Core 64-bit Pre-DSP Configuration");
            sb.AppendLine("peq_enabled=" + (settings.PeqEnabled ? "1" : "0"));
            sb.AppendLine("peq_preamp_db=" + slot.PreampDb.ToString("0.0", inv));
            for (int i = 0; i < slot.Bands.Count; i++)
            {
                var b = slot.Bands[i];
                sb.AppendLine(String.Format(inv, "band={0},{1},{2:0.##},{3:0.0},{4:0.##}",
                    b.Enabled ? 1 : 0, b.Type, b.FreqHz, b.GainDb, b.Q));
            }
            sb.AppendLine("conv_enabled=" + (settings.ConvEnabled ? "1" : "0"));
            sb.AppendLine("conv_path=" + (settings.ConvPath ?? "").Replace("\r", "").Replace("\n", ""));
            sb.AppendLine("conv_gain_db=" + settings.ConvGainDb.ToString("0.0", inv));
            sb.AppendLine("crossfeed=" + settings.CrossfeedLevel.ToString(inv));
            sb.AppendLine("crossfeed_mode=" + (settings.CrossfeedMode == 1 ? "itd" : "bs2b"));
            sb.AppendLine("nos_sinc_comp=" + (settings.NosSincComp ? "1" : "0"));
            sb.AppendLine("balance_db=" + settings.BalanceDb.ToString("0.0", inv));
            sb.AppendLine("invert_polarity=" + (settings.InvertPolarity ? "1" : "0"));
            sb.AppendLine("loudness_enabled=" + (settings.LoudnessEnabled ? "1" : "0"));
            sb.AppendLine("loudness_bass_db=" + settings.LoudnessBassDb.ToString("0.0", inv));
            sb.AppendLine("loudness_treble_db=" + settings.LoudnessTrebleDb.ToString("0.0", inv));
            sb.AppendLine("loudness_vol_ref_db=" + settings.LoudnessVolRefDb.ToString("0.0", inv));

            string temp = EngineCfgPath + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                File.WriteAllText(temp, sb.ToString(), new UTF8Encoding(false));
                if (File.Exists(EngineCfgPath)) File.Replace(temp, EngineCfgPath, null);
                else File.Move(temp, EngineCfgPath);
            }
            finally
            {
                if (File.Exists(temp)) File.Delete(temp);
            }
            return EngineCfgPath;
        }

        internal static void ExportPreset(string path, PeqPresetSlot slot)
        {
            if (path.EndsWith(".xml", StringComparison.OrdinalIgnoreCase))
            {
                using (var fs = File.Create(path))
                    new XmlSerializer(typeof(PeqPresetSlot)).Serialize(fs, slot);
                return;
            }
            // Equalizer APO / AutoEQ compatible .txt export
            var inv = CultureInfo.InvariantCulture;
            var sb = new StringBuilder();
            sb.AppendLine("# Aurallis Core PEQ Preset: " + (slot.Name ?? "Preset"));
            sb.AppendLine("Preamp: " + slot.PreampDb.ToString("0.0", inv) + " dB");
            for (int i = 0; i < slot.Bands.Count; i++)
            {
                var b = slot.Bands[i];
                string state = b.Enabled ? "ON" : "OFF";
                if (b.Type == "LP" || b.Type == "HP")
                {
                    sb.AppendLine(String.Format(inv, "Filter {0}: {1} {2}Q Fc {3:0.##} Hz Q {4:0.##}",
                        i + 1, state, b.Type, b.FreqHz, b.Q));
                }
                else
                {
                    sb.AppendLine(String.Format(inv, "Filter {0}: {1} {2} Fc {3:0.##} Hz Gain {4:0.0} dB Q {5:0.##}",
                        i + 1, state, b.Type, b.FreqHz, b.GainDb, b.Q));
                }
            }
            File.WriteAllText(path, sb.ToString(), new UTF8Encoding(false));
        }

        internal static PeqPresetSlot ImportPreset(string path, int slotIndex)
        {
            if (path.EndsWith(".xml", StringComparison.OrdinalIgnoreCase))
            {
                using (var fs = File.OpenRead(path))
                using (var reader = XmlReader.Create(fs, new XmlReaderSettings { DtdProcessing = DtdProcessing.Prohibit }))
                {
                    var loaded = (PeqPresetSlot)new XmlSerializer(typeof(PeqPresetSlot)).Deserialize(reader);
                    loaded.Normalize(slotIndex);
                    return loaded;
                }
            }

            // Parse Equalizer APO / AutoEQ / REW .txt format
            var result = new PeqPresetSlot {
                Name = Path.GetFileNameWithoutExtension(path),
                PreampDb = 0.0,
                Bands = new List<PeqBandConfig>()
            };
            var lines = File.ReadAllLines(path, Encoding.UTF8);
            var preampRx = new Regex(@"^\s*Preamp\s*:\s*([+-]?\d+(?:\.\d+)?)\s*dB", RegexOptions.IgnoreCase);
            var filterRx = new Regex(@"^\s*Filter(?:\s+\d+)?\s*:\s*(ON|OFF)\s+([A-Za-z]+)\s+Fc\s+(\d+(?:\.\d+)?)\s*Hz(?:\s+Gain\s+([+-]?\d+(?:\.\d+)?)\s*dB)?(?:\s+Q\s+(\d+(?:\.\d+)?))?", RegexOptions.IgnoreCase);
            var inv = CultureInfo.InvariantCulture;

            for (int i = 0; i < lines.Length; i++)
            {
                string line = lines[i].Trim();
                if (line.StartsWith("# Aurallis Core PEQ Preset:", StringComparison.OrdinalIgnoreCase))
                {
                    string n = line.Substring("# Aurallis Core PEQ Preset:".Length).Trim();
                    if (!String.IsNullOrEmpty(n)) result.Name = n;
                    continue;
                }
                if (line.Length == 0 || line.StartsWith("#")) continue;

                var pm = preampRx.Match(line);
                if (pm.Success)
                {
                    double pv;
                    if (Double.TryParse(pm.Groups[1].Value, NumberStyles.Float, inv, out pv))
                        result.PreampDb = pv;
                    continue;
                }

                var fm = filterRx.Match(line);
                if (fm.Success && result.Bands.Count < PeqPresetSlot.BandCount)
                {
                    bool on = String.Equals(fm.Groups[1].Value, "ON", StringComparison.OrdinalIgnoreCase);
                    string rawType = fm.Groups[2].Value.ToUpperInvariant();
                    string mappedType = "PK";
                    if (rawType == "LSC" || rawType == "LS") mappedType = "LSC";
                    else if (rawType == "HSC" || rawType == "HS") mappedType = "HSC";
                    else if (rawType == "LP" || rawType == "LPQ") mappedType = "LP";
                    else if (rawType == "HP" || rawType == "HPQ") mappedType = "HP";
                    else if (rawType == "PK" || rawType == "PEQ") mappedType = "PK";
                    else continue;

                    double fc = 1000.0, gain = 0.0, q = 0.71;
                    Double.TryParse(fm.Groups[3].Value, NumberStyles.Float, inv, out fc);
                    if (fm.Groups[4].Success) Double.TryParse(fm.Groups[4].Value, NumberStyles.Float, inv, out gain);
                    if (fm.Groups[5].Success) Double.TryParse(fm.Groups[5].Value, NumberStyles.Float, inv, out q);
                    else if (mappedType == "PK") q = 1.41;

                    result.Bands.Add(new PeqBandConfig {
                        Enabled = on,
                        Type = mappedType,
                        FreqHz = fc,
                        GainDb = gain,
                        Q = q
                    });
                }
            }
            result.Normalize(slotIndex);
            return result;
        }
    }
}

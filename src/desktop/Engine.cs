using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Linq;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Xml;
using System.Xml.Serialization;
using Microsoft.Win32;

namespace AurallisCore.Desktop
{
    public sealed class Preferences
    {
        public string Dac = "generic";
        public string OutputMode = "dsd";
        public string Input = "asio";
        public string Output = "native";
        public string OutputFamily = "44";
        public int NativeRate = 256;
        public int DopRate = 256;
        public int PcmMaxRate = 768000;
        public bool PcmIntegerMultiple = true;
        public int PcmBits = 32;
        public string PcmShaper = "shaper-15";
        public string OutputDriver = "";
        public string OutputEndpoint = "";
        public string AsioDsdOrder = "auto";
        public string AsioBufferUnits = "bits";
        public string CaptureEndpoint = "default";
        public string CaptureApp = "";
        public bool CaptureProcess;
        public string One = "aura-apod-minimax-Linear";
        public string Nx = "aura-hires-clean-Inter";
        public string Modulator = "sdm7-balanced";
        public string Modulator512 = "sdm7-balanced-512";
        public double VolumeDb = -3.0;
        public int Buffer = 750;
        public bool Cuda;
        public string GpuDevice = "auto";
        public int TrellisSegmentThreads;
        public bool SafeHeadroom = true;
        public bool AutoStart;
        public bool AutoReconnect = true;
        public bool MinimizeToTray;
        public bool LaunchAtStartup;
        public bool PlayerUnlimitedTracks;
        public bool CheckUpdatesOnStartup = true;
        public string Language = "auto";
        public bool AmpEnabled;
        public string AmpMode = "aura-tube-warm";
        public int AmpDrive = 45;
        public int AmpIron = 40;
        public int AmpHarmonic = 50;
        public bool AmpVoicing = true;

        internal void Migrate()
        {
            if (Language != "auto" && Language != "ja" && Language != "en") Language = "auto";
            if (OutputMode != "dsd" && OutputMode != "pcm") OutputMode = "dsd";
            if (NativeRate <= 0) NativeRate = 256;
            if (DopRate <= 0) DopRate = 256;
            if (PcmMaxRate != 96000 && PcmMaxRate != 192000 && PcmMaxRate != 384000 && PcmMaxRate != 768000)
                PcmMaxRate = 768000;
            if (PcmBits != 24 && PcmBits != 32) PcmBits = 32;
            if (String.IsNullOrWhiteSpace(PcmShaper)) PcmShaper = "shaper-15";
            if (String.IsNullOrWhiteSpace(GpuDevice)) GpuDevice = "auto";
            if (TrellisSegmentThreads != 0 && TrellisSegmentThreads != 4 &&
                TrellisSegmentThreads != 6 && TrellisSegmentThreads != 8)
                TrellisSegmentThreads = 0;
            if (String.IsNullOrWhiteSpace(OutputFamily)) OutputFamily = "44";
            if (String.IsNullOrWhiteSpace(One)) One = "aura-apod-minimax-Linear";
            if (String.IsNullOrWhiteSpace(Nx)) Nx = "aura-hires-clean-Inter";
            if (String.IsNullOrWhiteSpace(Modulator)) Modulator = "sdm7-balanced";
            if (String.IsNullOrWhiteSpace(Modulator512)) Modulator512 = "sdm7-balanced-512";
            if (AsioDsdOrder != "auto" && AsioDsdOrder != "msb1" && AsioDsdOrder != "lsb1" &&
                AsioDsdOrder != "msb1-bswap32" && AsioDsdOrder != "lsb1-bswap32")
                AsioDsdOrder = "auto";
            if (AsioBufferUnits != "bits" && AsioBufferUnits != "bytes")
                AsioBufferUnits = "bits";
            if (AmpMode == "aura-tube-pure") AmpMode = "aura-classa-pure";
            if (AmpMode != "aura-tube-warm" && AmpMode != "aura-tube-rich" && AmpMode != "aura-classa-pure")
                AmpMode = "aura-tube-warm";
            if (AmpDrive < 0 || AmpDrive > 100) AmpDrive = 45;
            if (AmpIron < 0 || AmpIron > 100) AmpIron = 40;
            if (AmpHarmonic < 0 || AmpHarmonic > 100) AmpHarmonic = 50;
        }

        internal string AmpArguments
        {
            get
            {
                return String.Format(System.Globalization.CultureInfo.InvariantCulture,
                    "{0} {1} {2} {3} {4} {5}",
                    AmpEnabled ? 1 : 0,
                    AmpMode,
                    AmpDrive,
                    AmpIron,
                    AmpHarmonic,
                    AmpVoicing ? 1 : 0);
            }
        }

        internal bool IsPcm { get { return OutputMode == "pcm"; } }

        internal int Rate
        {
            get { return Output == "native" ? NativeRate : DopRate; }
            set
            {
                if (Output == "native") NativeRate = value;
                else DopRate = value;
            }
        }

        internal string Endpoint
        {
            get { return OutputEndpoint; }
            set { OutputEndpoint = value ?? ""; }
        }

        internal string Driver
        {
            get { return OutputDriver; }
            set { OutputDriver = value ?? ""; }
        }

        internal string Family
        {
            get { return String.IsNullOrWhiteSpace(OutputFamily) ? "44" : OutputFamily; }
            set { OutputFamily = value ?? "44"; }
        }
        internal string SelectedModulator
        {
            get { return Rate >= 512 ? Modulator512 : Modulator; }
            set { if (Rate >= 512) Modulator512 = value; else Modulator = value; }
        }

        internal string Arguments(string stop, int pid, bool muted, string predspPath, bool playerMode = false)
        {
            string engineOutput = IsPcm ? (Output == "native" ? "native" : "wasapi")
                                        : (Output == "native" ? "native" : "dop");
            string engineInput = playerMode ? "player" : Input;
            var parts = new List<string> {
                "--stop-event", stop, "--dac", "generic", "--mode", OutputMode,
                "--input", engineInput, "--output", engineOutput,
                "--family", Family, "--1x", One, "--nx", Nx,
                "--latency-ms", Buffer.ToString(System.Globalization.CultureInfo.InvariantCulture),
                "--volume-db", VolumeDb.ToString("0.0", System.Globalization.CultureInfo.InvariantCulture),
                "--live-control"
            };
            if (AutoReconnect) parts.Add("--auto-reconnect");
            if (muted) parts.Add("--muted");
            if (!String.IsNullOrWhiteSpace(predspPath))
                parts.AddRange(new[] { "--predsp-file", predspPath });
            if (IsPcm)
            {
                parts.AddRange(new[] {
                    "--pcm-max-rate", PcmMaxRate.ToString(System.Globalization.CultureInfo.InvariantCulture),
                    PcmIntegerMultiple ? "--pcm-integer-multiple" : "--no-pcm-integer-multiple",
                    "--pcm-bits", PcmBits.ToString(System.Globalization.CultureInfo.InvariantCulture),
                    "--pcm-shaper", PcmShaper
                });
            }
            else
            {
                parts.AddRange(new[] {
                    "--rate", Rate.ToString(System.Globalization.CultureInfo.InvariantCulture),
                    "--modulator", SelectedModulator
                });
                if (TrellisSegmentThreads >= 2)
                {
                    parts.AddRange(new[] {
                        "--trellis-segments", TrellisSegmentThreads.ToString(System.Globalization.CultureInfo.InvariantCulture)
                    });
                }
            }
            if (engineOutput == "native" && !String.IsNullOrWhiteSpace(Driver))
                parts.AddRange(new[] { "--asio-driver", Driver });
            if (!IsPcm && engineOutput == "native")
            {
                if (!String.IsNullOrWhiteSpace(AsioDsdOrder) && AsioDsdOrder != "auto")
                    parts.AddRange(new[] { "--asio-dsd-order", AsioDsdOrder });
                if (AsioBufferUnits == "bytes")
                    parts.AddRange(new[] { "--asio-units", "bytes" });
            }
            if ((engineOutput == "dop" || engineOutput == "wasapi") && !String.IsNullOrWhiteSpace(Endpoint))
                parts.AddRange(new[] { "--output-device", Endpoint });
            if (!playerMode && Input == "loopback")
            {
                if (CaptureProcess)
                    parts.AddRange(new[] { "--capture-pid", pid.ToString(System.Globalization.CultureInfo.InvariantCulture) });
                else
                    parts.AddRange(new[] { "--capture-device", CaptureEndpoint });
            }
            if (Cuda && (playerMode || Input == "asio"))
            {
                parts.Add("--cuda");
                if (!String.IsNullOrWhiteSpace(GpuDevice) && GpuDevice != "auto")
                    parts.AddRange(new[] { "--gpu-device", GpuDevice });
            }
            if (!SafeHeadroom) parts.Add("--headroom-off");
            if (AmpEnabled) parts.AddRange(new[] { "--amp", AmpArguments });
            return String.Join(" ", parts.Select(Engine.Quote));
        }
    }

    internal static class PreferenceFile
    {
        internal static readonly string DefaultLocation = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "AurallisCore", "settings.xml");

        internal static Preferences Read(string path)
        {
            Preferences loaded;
            if (!File.Exists(path)) loaded = new Preferences();
            else
            {
                using (var file = File.OpenRead(path))
                using (var reader = XmlReader.Create(file, new XmlReaderSettings { DtdProcessing = DtdProcessing.Prohibit }))
                    loaded = (Preferences)new XmlSerializer(typeof(Preferences)).Deserialize(reader);
            }
            loaded.Migrate();
            return loaded;
        }

        internal static void Write(string path, Preferences preferences)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(path));
            string temp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                using (var writer = File.Create(temp))
                    new XmlSerializer(typeof(Preferences)).Serialize(writer, preferences);
                if (File.Exists(path)) File.Replace(temp, path, null);
                else File.Move(temp, path);
            }
            finally
            {
                if (File.Exists(temp)) File.Delete(temp);
            }
        }
    }

    internal sealed class Choice
    {
        internal readonly string Value;
        internal readonly string Label;
        internal readonly int MinimumRate;
        internal readonly int MaximumRate;
        internal Choice(string value, string label, int minimumRate = 0, int maximumRate = 512)
        { Value = value; Label = label; MinimumRate = minimumRate; MaximumRate = maximumRate; }
        public override string ToString() { return Label; }
    }

    internal sealed class Devices
    {
        internal readonly List<Choice> Endpoints = new List<Choice>();
        internal readonly List<Choice> Drivers = new List<Choice>();
        internal readonly List<Choice> Filters = new List<Choice>();
        internal readonly List<Choice> Modulators = new List<Choice>();
        internal readonly List<Choice> PcmShapers = new List<Choice>();
        internal readonly List<Choice> Gpus = new List<Choice>();
    }

    internal sealed class Engine : IDisposable
    {
        internal readonly string PathToExe;
        internal string LastArguments = "";
        private Process child;
        private EventWaitHandle stop;
        private StreamWriter stdinWriter;
        private readonly object stdinLock = new object();
        internal event Action<string, bool> Line;
        internal event Action<int> Done;

        internal Engine(string directory)
        {
            PathToExe = Path.Combine(directory, "bin", "AurallisCoreEngine.exe");
        }

        private ProcessStartInfo StartInfo(string args, bool redirectInput = false)
        {
            return new ProcessStartInfo {
                FileName = PathToExe, Arguments = args, WorkingDirectory = Path.GetDirectoryName(PathToExe),
                UseShellExecute = false, CreateNoWindow = true, RedirectStandardInput = redirectInput,
                RedirectStandardOutput = true, RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8
            };
        }

        internal void Start(Preferences settings, int pid, bool muted, string predspPath, bool playerMode = false)
        {
            string name = @"Local\AurallisCore.Gui.Stop." + Guid.NewGuid().ToString("N");
            stop = new EventWaitHandle(false, EventResetMode.ManualReset, name);
            LastArguments = settings.Arguments(name, pid, muted, predspPath, playerMode);
            var process = new Process { StartInfo = StartInfo(LastArguments, true) };
            try
            {
                process.OutputDataReceived += (sender, e) => Emit(e.Data, false);
                process.ErrorDataReceived += (sender, e) => Emit(e.Data, true);
                if (!process.Start()) throw new InvalidOperationException("変換エンジンを起動できません。");
                try { process.PriorityClass = ProcessPriorityClass.High; }
                catch (Exception) { }
                child = process;
                lock (stdinLock)
                {
                    stdinWriter = new StreamWriter(process.StandardInput.BaseStream, new UTF8Encoding(false)) { AutoFlush = true };
                }
                process.BeginOutputReadLine();
                process.BeginErrorReadLine();
                var completed = Done;
                Task.Run(() => {
                    process.WaitForExit();
                    if (completed != null) completed(process.ExitCode);
                });
            }
            catch
            {
                CloseStdin();
                stop.Set();
                process.Dispose();
                child = null;
                stop.Dispose();
                stop = null;
                throw;
            }
        }

        internal void SendCommand(string command)
        {
            if (String.IsNullOrWhiteSpace(command)) return;
            lock (stdinLock)
            {
                if (stdinWriter == null) return;
                try
                {
                    stdinWriter.WriteLine(command);
                    stdinWriter.Flush();
                }
                catch (IOException) { }
                catch (ObjectDisposedException) { }
                catch (InvalidOperationException) { }
            }
        }

        private void CloseStdin()
        {
            lock (stdinLock)
            {
                if (stdinWriter != null)
                {
                    try { stdinWriter.Dispose(); }
                    catch (Exception) { }
                    stdinWriter = null;
                }
            }
        }

        internal void RequestStop()
        {
            CloseStdin();
            if (stop != null) stop.Set();
        }
        internal void ForceStop()
        {
            if (child == null) return;
            try { if (!child.HasExited) child.Kill(); }
            catch (InvalidOperationException) { }
        }

        internal Devices Scan()
        {
            using (var proc = Process.Start(StartInfo("--list-tsv")))
            {
                var output = proc.StandardOutput.ReadToEndAsync();
                var error = proc.StandardError.ReadToEndAsync();
                if (!proc.WaitForExit(5000))
                {
                    try { proc.Kill(); } catch (InvalidOperationException) { }
                    throw new InvalidOperationException("機器の検出がタイムアウトしました。");
                }
                if (proc.ExitCode != 0) throw new InvalidOperationException(error.Result.Trim());
                var devices = new Devices();
                foreach (string line in output.Result.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries))
                {
                    var fields = line.Split('\t');
                    if (fields.Length == 3 && fields[0] == "WASAPI")
                        devices.Endpoints.Add(new Choice(fields[1], fields[2]));
                    else if (fields.Length == 2 && fields[0] == "ASIO" && fields[1] != "Aurallis Core")
                        devices.Drivers.Add(new Choice(fields[1], fields[1]));
                    else if (fields.Length == 3 && fields[0] == "FILTER")
                        devices.Filters.Add(new Choice(fields[1], fields[1]));
                    else if ((fields.Length == 4 || fields.Length == 5) && fields[0] == "MOD")
                    {
                        int minimum, maximum = 512;
                        if (Int32.TryParse(fields[3], out minimum) &&
                            (fields.Length == 4 || Int32.TryParse(fields[4], out maximum)))
                            devices.Modulators.Add(new Choice(fields[1], fields[2], minimum, maximum));
                    }
                    else if (fields.Length == 4 && fields[0] == "PCMSHAPER")
                    {
                        int minimum;
                        if (Int32.TryParse(fields[3], out minimum))
                            devices.PcmShapers.Add(new Choice(fields[1], fields[2], minimum, 768000));
                    }
                    else if (fields.Length == 3 && fields[0] == "GPU")
                    {
                        devices.Gpus.Add(new Choice(fields[1], fields[2]));
                    }
                }
                devices.Endpoints.Sort((a, b) => StringComparer.CurrentCultureIgnoreCase.Compare(a.Label, b.Label));
                return devices;
            }
        }

        internal static bool AsioAlreadyInUse()
        {
            try
            {
                using (MemoryMappedFile.OpenExisting(@"Local\AurallisCore.Pcm.v1", MemoryMappedFileRights.Read))
                    return true;
            }
            catch (FileNotFoundException) { return false; }
            catch (UnauthorizedAccessException) { return true; }
            catch (IOException) { return false; }
        }

        internal string Diagnose(string asioDriver)
        {
            string args = "--diagnose";
            if (!String.IsNullOrWhiteSpace(asioDriver))
                args += " --asio-driver " + Quote(asioDriver);
            using (var proc = Process.Start(StartInfo(args)))
            {
                var output = proc.StandardOutput.ReadToEndAsync();
                var error = proc.StandardError.ReadToEndAsync();
                if (!proc.WaitForExit(12000))
                {
                    try { proc.Kill(); } catch (InvalidOperationException) { }
                    return "Engine --diagnose timed out after 12s.\r\n" + output.Result + "\r\n" + error.Result;
                }
                var sb = new StringBuilder();
                sb.AppendLine(output.Result.TrimEnd());
                if (!String.IsNullOrWhiteSpace(error.Result))
                {
                    sb.AppendLine("--- STDERR ---");
                    sb.AppendLine(error.Result.TrimEnd());
                }
                sb.AppendLine("ExitCode: " + proc.ExitCode);
                return sb.ToString();
            }
        }

        internal static string AsioRegistrySummary(string directory)
        {
            const string clsid = "{E38DA906-2501-4060-936C-2FE87A706EC1}";
            var expectedDll = Path.Combine(directory, "bin", "AurallisCoreDriver.dll");
            var sb = new StringBuilder();
            sb.AppendLine("Expected DLL  : " + expectedDll + " (exists=" + File.Exists(expectedDll) + ")");
            try
            {
                using (var root = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, RegistryView.Registry64))
                using (var driver = root.OpenSubKey(@"SOFTWARE\ASIO\Aurallis Core"))
                using (var cls = root.OpenSubKey(@"SOFTWARE\Classes\CLSID\" + clsid + @"\InprocServer32"))
                {
                    sb.AppendLine("Driver Key    : " + (driver != null ? ("CLSID=" + (driver.GetValue("CLSID") ?? "<null>")) : "<missing>"));
                    sb.AppendLine("CLSID DLL     : " + (cls != null ? (cls.GetValue("") ?? "<null>") : "<missing>"));
                    sb.AppendLine("Registered OK : " + AsioRegistered(directory));
                    sb.AppendLine("Driver In Use : " + AsioAlreadyInUse());
                }
            }
            catch (Exception ex)
            {
                sb.AppendLine("Registry Error: " + ex.Message);
            }
            return sb.ToString();
        }

        internal static bool AsioRegistered(string directory)
        {
            const string clsid = "{E38DA906-2501-4060-936C-2FE87A706EC1}";
            using (var root = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, RegistryView.Registry64))
            using (var driver = root.OpenSubKey(@"SOFTWARE\ASIO\Aurallis Core"))
            using (var cls = root.OpenSubKey(@"SOFTWARE\Classes\CLSID\" + clsid + @"\InprocServer32"))
                return driver != null && cls != null &&
                    String.Equals(driver.GetValue("CLSID") as string, clsid, StringComparison.OrdinalIgnoreCase) &&
                    String.Equals(cls.GetValue("") as string, Path.Combine(directory, "bin", "AurallisCoreDriver.dll"),
                        StringComparison.OrdinalIgnoreCase);
        }

        private void Emit(string line, bool error)
        {
            var signal = Line;
            if (line != null && signal != null) signal(line, error);
        }

        internal static string Quote(string arg)
        {
            if (arg.Length > 0 && !arg.Any(c => Char.IsWhiteSpace(c) || c == '"')) return arg;
            var result = new StringBuilder("\"");
            int slashes = 0;
            foreach (char character in arg)
            {
                if (character == '\\') { slashes++; continue; }
                result.Append('\\', character == '"' ? 2 * slashes + 1 : slashes);
                result.Append(character);
                slashes = 0;
            }
            result.Append('\\', 2 * slashes);
            return result.Append('"').ToString();
        }

        internal static void SyncStartupRegistration(bool enabled, bool minimized)
        {
            const string runKeyPath = @"Software\Microsoft\Windows\CurrentVersion\Run";
            const string valueName = "AurallisCore";
            try
            {
                using (var key = Registry.CurrentUser.OpenSubKey(runKeyPath, true))
                {
                    if (key == null) return;
                    if (enabled)
                    {
                        string exe = System.Windows.Forms.Application.ExecutablePath;
                        string cmd = minimized ? ("\"" + exe + "\" --minimized") : ("\"" + exe + "\"");
                        key.SetValue(valueName, cmd, RegistryValueKind.String);
                    }
                    else
                    {
                        if (key.GetValue(valueName) != null) key.DeleteValue(valueName, false);
                    }
                }
            }
            catch (Exception) { }
        }

        public void Dispose()
        {
            CloseStdin();
            if (child != null) { child.Dispose(); child = null; }
            if (stop != null) { stop.Dispose(); stop = null; }
        }
    }

    internal sealed class SessionLog
    {
        private const long MaxBytes = 2 * 1024 * 1024;
        private readonly object sync = new object();
        internal readonly string LogDirectory;
        internal readonly string LogPath;

        internal SessionLog(string appDirectory)
        {
            string preferred = Path.Combine(appDirectory, "logs");
            string fallback = Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "AurallisCore", "logs");
            LogDirectory = TryPrepare(preferred) ? preferred : (TryPrepare(fallback) ? fallback : appDirectory);
            LogPath = Path.Combine(LogDirectory, "AurallisCore.log");
        }

        private static bool TryPrepare(string dir)
        {
            try
            {
                Directory.CreateDirectory(dir);
                string probe = Path.Combine(dir, ".write_probe.tmp");
                File.WriteAllText(probe, "ok");
                File.Delete(probe);
                return true;
            }
            catch { return false; }
        }

        internal void Write(string tag, string message)
        {
            if (message == null) return;
            lock (sync)
            {
                try
                {
                    var fi = new FileInfo(LogPath);
                    if (fi.Exists && fi.Length > MaxBytes)
                    {
                        string prev = Path.Combine(LogDirectory, "AurallisCore.prev.log");
                        if (File.Exists(prev)) File.Delete(prev);
                        File.Move(LogPath, prev);
                    }
                    string line = String.Format("{0:yyyy-MM-dd HH:mm:ss.fff} [{1}] {2}{3}",
                        DateTime.Now, tag, message.Replace("\r", "").Replace("\n", " | "), Environment.NewLine);
                    File.AppendAllText(LogPath, line, new UTF8Encoding(false));
                }
                catch { }
            }
        }

        internal string ReadTail(int maxLines)
        {
            lock (sync)
            {
                try
                {
                    if (!File.Exists(LogPath)) return "<no log file yet>";
                    var all = File.ReadAllLines(LogPath, Encoding.UTF8);
                    int skip = Math.Max(0, all.Length - maxLines);
                    return String.Join(Environment.NewLine, all.Skip(skip));
                }
                catch (Exception ex) { return "<failed to read log: " + ex.Message + ">"; }
            }
        }

        internal string SaveDiagnosticReport(string content)
        {
            lock (sync)
            {
                Directory.CreateDirectory(LogDirectory);
                string name = String.Format("AurallisCore-diag-{0:yyyyMMdd-HHmmss}.txt", DateTime.Now);
                string path = Path.Combine(LogDirectory, name);
                File.WriteAllText(path, content, new UTF8Encoding(true));
                return path;
            }
        }
    }
}

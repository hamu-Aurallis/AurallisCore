using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;

namespace AurallisCore.Desktop
{
    internal sealed class UpdateInfo
    {
        internal string CurrentVersion = "";
        internal string LatestVersion = "";
        internal string TagName = "";
        internal string ReleaseUrl = "";
        internal string ReleaseNotes = "";
        internal string AssetName = "";
        internal string AssetUrl = "";
        internal long AssetSize;
        internal string ExpectedSha256 = "";
        internal bool UpdateAvailable;
    }

    internal static class GitHubUpdater
    {
        private const string LatestApiUrl = "https://api.github.com/repos/hamu-Aurallis/AurallisCore/releases/latest";
        private const string RepoReleasesUrl = "https://github.com/hamu-Aurallis/AurallisCore/releases";

        static GitHubUpdater()
        {
            try
            {
                ServicePointManager.SecurityProtocol |= (SecurityProtocolType)3072; // TLS 1.2
            }
            catch (Exception) { }
        }

        internal static Version ParseVersion(string text)
        {
            if (String.IsNullOrWhiteSpace(text)) return new Version(0, 0, 0);
            var m = Regex.Match(text.Trim(), @"(\d+)\.(\d+)(?:\.(\d+))?(?:\.(\d+))?");
            if (!m.Success) return new Version(0, 0, 0);
            int maj = Int32.Parse(m.Groups[1].Value, CultureInfo.InvariantCulture);
            int min = Int32.Parse(m.Groups[2].Value, CultureInfo.InvariantCulture);
            int pat = m.Groups[3].Success ? Int32.Parse(m.Groups[3].Value, CultureInfo.InvariantCulture) : 0;
            int rev = m.Groups[4].Success ? Int32.Parse(m.Groups[4].Value, CultureInfo.InvariantCulture) : 0;
            return new Version(maj, min, pat, rev);
        }

        internal static Task<UpdateInfo> CheckLatestAsync(string currentVersion)
        {
            return Task.Run(() => CheckLatest(currentVersion));
        }

        private static UpdateInfo CheckLatest(string currentVersion)
        {
            var req = (HttpWebRequest)WebRequest.Create(LatestApiUrl);
            req.Method = "GET";
            req.UserAgent = "AurallisCore/" + currentVersion;
            req.Accept = "application/vnd.github+json";
            req.Timeout = 10000;
            req.ReadWriteTimeout = 10000;

            string json;
            using (var resp = (HttpWebResponse)req.GetResponse())
            using (var stream = resp.GetResponseStream())
            using (var reader = new StreamReader(stream, Encoding.UTF8))
            {
                json = reader.ReadToEnd();
            }

            var info = new UpdateInfo {
                CurrentVersion = currentVersion,
                TagName = ExtractJsonString(json, "tag_name"),
                ReleaseUrl = ExtractJsonString(json, "html_url"),
                ReleaseNotes = ExtractJsonString(json, "body")
            };
            if (String.IsNullOrWhiteSpace(info.ReleaseUrl))
                info.ReleaseUrl = RepoReleasesUrl;

            Version curV = ParseVersion(currentVersion);
            Version latV = ParseVersion(info.TagName);
            info.LatestVersion = latV.Major + "." + latV.Minor + "." + latV.Build;
            info.UpdateAvailable = latV > curV;

            // Find win-x64 zip asset directly via browser_download_url (immune to nested "uploader":{...} JSON objects)
            var urlMatches = Regex.Matches(json, "\"browser_download_url\"\\s*:\\s*\"([^\"]+\\.zip)\"", RegexOptions.IgnoreCase);
            foreach (Match um in urlMatches)
            {
                string url = UnescapeJson(um.Groups[1].Value);
                string name = Path.GetFileName(url);
                if (name.IndexOf("win-x64", StringComparison.OrdinalIgnoreCase) >= 0 || String.IsNullOrEmpty(info.AssetUrl))
                {
                    info.AssetName = name;
                    info.AssetUrl = url;
                    // Check for GitHub API asset digest ("digest":"sha256:...") or nearby size
                    int ctxStart = Math.Max(0, um.Index - 600);
                    string ctx = json.Substring(ctxStart, Math.Min(json.Length - ctxStart, 800));
                    var szM = Regex.Match(ctx, "\"size\"\\s*:\\s*(\\d+)");
                    if (szM.Success) Int64.TryParse(szM.Groups[1].Value, NumberStyles.Integer, CultureInfo.InvariantCulture, out info.AssetSize);
                    var digM = Regex.Match(ctx, "\"digest\"\\s*:\\s*\"sha256:([0-9A-Fa-f]{64})\"", RegexOptions.IgnoreCase);
                    if (digM.Success) info.ExpectedSha256 = digM.Groups[1].Value.ToUpperInvariant();
                }
            }

            // Fallback: SHA-256 verification hash in release body (64 hex chars near SHA-256 / SHA256)
            if (String.IsNullOrEmpty(info.ExpectedSha256) && !String.IsNullOrEmpty(info.ReleaseNotes))
            {
                var shaM = Regex.Match(info.ReleaseNotes, @"SHA-?256[^\r\n0-9A-Fa-f]{0,24}([0-9A-Fa-f]{64})", RegexOptions.IgnoreCase);
                if (shaM.Success) info.ExpectedSha256 = shaM.Groups[1].Value.ToUpperInvariant();
            }

            return info;
        }

        internal static bool IsAllowedDownloadUrl(string url)
        {
            if (String.IsNullOrWhiteSpace(url)) return false;
            return url.StartsWith("https://github.com/hamu-Aurallis/AurallisCore/", StringComparison.OrdinalIgnoreCase) ||
                   url.StartsWith("https://objects.githubusercontent.com/", StringComparison.OrdinalIgnoreCase) ||
                   url.StartsWith("https://release-assets.githubusercontent.com/", StringComparison.OrdinalIgnoreCase);
        }

        internal static Task<string> DownloadAndVerifyAsync(UpdateInfo info, Action<int> onPercent)
        {
            return Task.Run(() => DownloadAndVerify(info, onPercent));
        }

        private static string DownloadAndVerify(UpdateInfo info, Action<int> onPercent)
        {
            if (info == null || !IsAllowedDownloadUrl(info.AssetUrl))
                throw new InvalidOperationException("Unsupported or missing GitHub release download URL.");

            string tempDir = Path.Combine(Path.GetTempPath(), "AurallisCore-Update");
            Directory.CreateDirectory(tempDir);
            string fileName = String.IsNullOrWhiteSpace(info.AssetName) ? "AurallisCore-update.zip" : Path.GetFileName(info.AssetName);
            string zipPath = Path.Combine(tempDir, fileName);
            if (File.Exists(zipPath)) File.Delete(zipPath);

            var req = (HttpWebRequest)WebRequest.Create(info.AssetUrl);
            req.Method = "GET";
            req.UserAgent = "AurallisCore/" + info.CurrentVersion;
            req.Timeout = 30000;
            req.ReadWriteTimeout = 30000;
            req.AllowAutoRedirect = true;

            using (var resp = (HttpWebResponse)req.GetResponse())
            {
                long total = resp.ContentLength > 0 ? resp.ContentLength : info.AssetSize;
                using (var src = resp.GetResponseStream())
                using (var dst = File.Create(zipPath))
                {
                    var buffer = new byte[65536];
                    long copied = 0;
                    int lastPct = -1;
                    int read;
                    while ((read = src.Read(buffer, 0, buffer.Length)) > 0)
                    {
                        dst.Write(buffer, 0, read);
                        copied += read;
                        if (total > 0 && onPercent != null)
                        {
                            int pct = (int)Math.Min(100, (copied * 100L) / total);
                            if (pct != lastPct) { lastPct = pct; onPercent(pct); }
                        }
                    }
                }
            }

            if (onPercent != null) onPercent(100);

            if (!String.IsNullOrEmpty(info.ExpectedSha256))
            {
                string actual = ComputeSha256(zipPath);
                if (!String.Equals(actual, info.ExpectedSha256, StringComparison.OrdinalIgnoreCase))
                {
                    try { File.Delete(zipPath); } catch { }
                    throw new InvalidOperationException("SHA-256 checksum mismatch. Expected " + info.ExpectedSha256 + ", got " + actual);
                }
            }

            return zipPath;
        }

        internal static string ComputeSha256(string path)
        {
            using (var sha = SHA256.Create())
            using (var fs = File.OpenRead(path))
            {
                var hash = sha.ComputeHash(fs);
                var sb = new StringBuilder(hash.Length * 2);
                for (int i = 0; i < hash.Length; i++) sb.Append(hash[i].ToString("X2", CultureInfo.InvariantCulture));
                return sb.ToString();
            }
        }

        internal static bool IsDriverDllLocked(string appDir)
        {
            string dll = Path.Combine(appDir, "bin", "AurallisCoreDriver.dll");
            if (!File.Exists(dll)) return false;
            try
            {
                using (File.Open(dll, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
                    return false;
            }
            catch (IOException) { return true; }
            catch (UnauthorizedAccessException) { return false; }
        }

        internal static void LaunchSelfUpdateScript(string zipPath, string appDir, int currentPid)
        {
            string tempDir = Path.Combine(Path.GetTempPath(), "AurallisCore-Update");
            Directory.CreateDirectory(tempDir);
            string scriptPath = Path.Combine(tempDir, "apply-update.ps1");

            var sb = new StringBuilder();
            sb.AppendLine("param([string]$ZipPath, [string]$AppDir, [int]$WaitPid)");
            sb.AppendLine("$ErrorActionPreference = 'Stop'");
            sb.AppendLine("for ($i = 0; $i -lt 80; $i++) {");
            sb.AppendLine("    if (-not (Get-Process -Id $WaitPid -ErrorAction SilentlyContinue)) { break }");
            sb.AppendLine("    Start-Sleep -Milliseconds 250");
            sb.AppendLine("}");
            sb.AppendLine("Start-Sleep -Milliseconds 350");
            sb.AppendLine("$stage = Join-Path (Split-Path $ZipPath -Parent) ('stage-' + [Guid]::NewGuid().ToString('N'))");
            sb.AppendLine("New-Item -ItemType Directory -Force -Path $stage | Out-Null");
            sb.AppendLine("Add-Type -AssemblyName System.IO.Compression.FileSystem");
            sb.AppendLine("[System.IO.Compression.ZipFile]::ExtractToDirectory($ZipPath, $stage)");
            sb.AppendLine("$srcRoot = $stage");
            sb.AppendLine("if (-not (Test-Path -LiteralPath (Join-Path $srcRoot 'AurallisCore.exe'))) {");
            sb.AppendLine("    $sub = Get-ChildItem -LiteralPath $stage -Directory | Select-Object -First 1");
            sb.AppendLine("    if ($sub -and (Test-Path -LiteralPath (Join-Path $sub.FullName 'AurallisCore.exe'))) { $srcRoot = $sub.FullName }");
            sb.AppendLine("}");
            sb.AppendLine("$srcPrefix = $srcRoot.TrimEnd('\\') + '\\'");
            sb.AppendLine("$files = Get-ChildItem -LiteralPath $srcRoot -Recurse -File");
            sb.AppendLine("foreach ($f in $files) {");
            sb.AppendLine("    $rel = $f.FullName.Substring($srcPrefix.Length)");
            sb.AppendLine("    $dst = Join-Path $AppDir $rel");
            sb.AppendLine("    $dstDir = Split-Path $dst -Parent");
            sb.AppendLine("    if (-not (Test-Path -LiteralPath $dstDir)) { New-Item -ItemType Directory -Force -Path $dstDir | Out-Null }");
            sb.AppendLine("    for ($try = 0; $try -lt 12; $try++) {");
            sb.AppendLine("        try {");
            sb.AppendLine("            Copy-Item -LiteralPath $f.FullName -Destination $dst -Force");
            sb.AppendLine("            Unblock-File -LiteralPath $dst -ErrorAction SilentlyContinue");
            sb.AppendLine("            break");
            sb.AppendLine("        } catch {");
            sb.AppendLine("            if ($try -eq 11) { throw }");
            sb.AppendLine("            Start-Sleep -Milliseconds 300");
            sb.AppendLine("        }");
            sb.AppendLine("    }");
            sb.AppendLine("}");
            sb.AppendLine("$exe = Join-Path $AppDir 'AurallisCore.exe'");
            sb.AppendLine("if (Test-Path -LiteralPath $exe) { Start-Process -FilePath $exe -WorkingDirectory $AppDir }");
            sb.AppendLine("Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue");
            sb.AppendLine("Remove-Item -LiteralPath $ZipPath -Force -ErrorAction SilentlyContinue");

            File.WriteAllText(scriptPath, sb.ToString(), new UTF8Encoding(true));

            string args = "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File " + Engine.Quote(scriptPath) +
                          " -ZipPath " + Engine.Quote(zipPath) +
                          " -AppDir " + Engine.Quote(appDir.TrimEnd('\\')) +
                          " -WaitPid " + currentPid.ToString(CultureInfo.InvariantCulture);

            var psi = new ProcessStartInfo("powershell.exe", args) {
                UseShellExecute = false,
                CreateNoWindow = true,
                WindowStyle = ProcessWindowStyle.Hidden,
                WorkingDirectory = tempDir
            };
            Process.Start(psi);
        }

        private static string ExtractJsonString(string json, string key)
        {
            var m = Regex.Match(json, "\"" + Regex.Escape(key) + "\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"", RegexOptions.Singleline);
            return m.Success ? UnescapeJson(m.Groups[1].Value) : "";
        }

        private static string UnescapeJson(string raw)
        {
            if (String.IsNullOrEmpty(raw)) return "";
            var sb = new StringBuilder(raw.Length);
            for (int i = 0; i < raw.Length; i++)
            {
                char c = raw[i];
                if (c != '\\' || i + 1 >= raw.Length) { sb.Append(c); continue; }
                char n = raw[++i];
                if (n == '"') sb.Append('"');
                else if (n == '\\') sb.Append('\\');
                else if (n == '/') sb.Append('/');
                else if (n == 'n') sb.Append('\n');
                else if (n == 'r') sb.Append('\r');
                else if (n == 't') sb.Append('\t');
                else if (n == 'u' && i + 4 < raw.Length)
                {
                    int code;
                    if (Int32.TryParse(raw.Substring(i + 1, 4), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out code))
                    {
                        sb.Append((char)code);
                        i += 4;
                    }
                }
                else sb.Append(n);
            }
            return sb.ToString();
        }
    }
}

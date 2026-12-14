using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("Aurallis Core")]
[assembly: AssemblyDescription("Aurallis Core real-time audio upsampling and modulation engine")]
[assembly: AssemblyVersion("1.3.0.0")]
[assembly: AssemblyFileVersion("1.3.0.0")]

namespace AurallisCore.Desktop
{
    internal static class Program
    {
        [STAThread]
        private static void Main(string[] args)
        {
            try
            {
                using (var curProc = Process.GetCurrentProcess())
                    curProc.PriorityClass = ProcessPriorityClass.AboveNormal;
                Thread.CurrentThread.Priority = ThreadPriority.Highest;
            }
            catch (Exception) { }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            L10n.SetLanguage("auto");
            bool startMinimized = args != null && args.Any(a => String.Equals(a, "--minimized", StringComparison.OrdinalIgnoreCase));
            var bootLog = new SessionLog(AppDomain.CurrentDomain.BaseDirectory);
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
            Application.ThreadException += (s, e) => {
                bootLog.Write("CRASH", "UI ThreadException: " + e.Exception);
                MessageBox.Show(L10n.T(
                    "予期しないエラーが発生しました。ログを保存しました:\n" + bootLog.LogPath + "\n\n" + e.Exception.Message,
                    "An unexpected error occurred. Log saved to:\n" + bootLog.LogPath + "\n\n" + e.Exception.Message),
                    "Aurallis Core", MessageBoxButtons.OK, MessageBoxIcon.Error);
            };
            AppDomain.CurrentDomain.UnhandledException += (s, e) => {
                bootLog.Write("CRASH", "AppDomain UnhandledException: " + e.ExceptionObject);
            };
            bool first;
            using (var showEvent = new EventWaitHandle(false, EventResetMode.AutoReset, @"Local\AurallisCore.ShowWindow.v1"))
            using (var instance = new Mutex(true, @"Local\AurallisCore.Settings.v1", out first))
            {
                if (first)
                {
                    Application.Run(new BridgeWindow(AppDomain.CurrentDomain.BaseDirectory, PreferenceFile.DefaultLocation, bootLog, showEvent, startMinimized));
                    instance.ReleaseMutex();
                }
                else
                {
                    try { showEvent.Set(); }
                    catch (Exception) { }
                }
            }
        }
    }

    internal sealed class BridgeWindow : Form
    {
        private readonly string directory, configPath;
        private readonly Preferences preferences;
        private readonly PreDspSettings dspSettings;
        private readonly Engine engine;
        private readonly SessionLog log;
        private readonly EventWaitHandle showWindowEvent;
        private readonly bool startMinimized;
        private string pendingUpdateZip;

        private Devices devices = new Devices();
        private List<Choice> apps = new List<Choice>();

        // Status / Display controls
        private readonly StatusBadgePill statusPill = new StatusBadgePill();
        private readonly StatusDisplayPanel statusDisplay = new StatusDisplayPanel();
        private readonly SpectrumAnalyzerPanel spectrumDisplay = new SpectrumAnalyzerPanel();
        private readonly float[] spectrumScratch = new float[32];

        // Main panel DSP shaping controls
        private Panel viewHost;
        private TableLayoutPanel homeView;
        private Panel playerActiveBanner;
        private readonly Label playerActiveBannerLabel = new Label();
        private readonly DarkButton stopPlayerBannerBtn = new DarkButton("HomeStopPlayer", "", false);
        private PeqDspPanel peqDspView;
        private SettingsPanel settingsView;
        private PlayerPanel playerView;
        private int activeMainView; // 0 = HOME, 1 = PEQ / DSP, 2 = Settings, 3 = PLAYER
        private DarkCard dspCard;
        private DarkCard volCard;
        private Action layoutFooterAction;
        private Action layoutVolumeAction;
        private readonly DarkComboBox mode = new DarkComboBox("OutputMode");
        private readonly DarkComboBox rate = new DarkComboBox("Rate");
        private readonly DarkComboBox one = new DarkComboBox("Filter1x");
        private readonly DarkComboBox nx = new DarkComboBox("FilterNx");
        private readonly DarkComboBox modulator = new DarkComboBox("Modulator");
        private readonly Label modeLabel = FieldLabel("出力フォーマット");
        private readonly Label rateLabel = FieldLabel("DSDレート");
        private readonly Label oneLabel = FieldLabel("1x フィルター（44.1/48kHz）");
        private readonly Label nxLabel = FieldLabel("Nx フィルター（88.2kHz～）");
        private readonly Label modulatorLabel = FieldLabel("DSDモジュレーター");
        private readonly TubeAmpDeckPanel tubeAmpDeck = new TubeAmpDeckPanel();

        // Precision Rotary Volume Dial & Mute
        private readonly RotaryVolumeDial volumeDial = new RotaryVolumeDial();
        private readonly Label volumeReadout = new Label();
        private readonly DarkButton muteBtn = new DarkButton("Mute", "ミュート", false);
        private readonly Label volumeHint = new Label();

        // System Tray
        private readonly NotifyIcon trayIcon = new NotifyIcon();
        private readonly ContextMenuStrip trayMenu = new ContextMenuStrip();
        private readonly ToolStripMenuItem trayShowItem = new ToolStripMenuItem();
        private readonly ToolStripMenuItem trayStartStopItem = new ToolStripMenuItem();
        private readonly ToolStripMenuItem trayMuteItem = new ToolStripMenuItem();
        private readonly ToolStripMenuItem trayExitItem = new ToolStripMenuItem();
        private bool trayTipShown;
        private bool hiddenInTray;
        private bool exitRequested;
        private bool wasActiveBeforeSleep;

        // Bottom Navigation Tab Bar & Transport buttons
        private readonly NavTabButton navSettingsBtn = new NavTabButton("NavSettings", "詳細設定", NavIconKind.Gear);
        private readonly NavTabButton navPeqBtn = new NavTabButton("NavPeqDsp", "PEQ / DSP", NavIconKind.Waveform);
        private readonly NavTabButton navHomeBtn = new NavTabButton("NavHome", "HOME", NavIconKind.Home);
        private readonly NavTabButton navPlayerBtn = new NavTabButton("NavPlayer", "PLAYER", NavIconKind.Player);
        private readonly DarkButton startBtn = new DarkButton("Start", "開始", true);
        private readonly DarkButton stopBtn = new DarkButton("Stop", "停止", false);
        private readonly DarkButton diagBtn = new DarkButton("Diagnose", "診断レポート", false);
        private readonly DarkButton registerBtn = new DarkButton("Register", "仮想ドライバを登録…", false);

        private readonly System.Windows.Forms.Timer saveTimer = new System.Windows.Forms.Timer { Interval = 350 };
        private readonly System.Windows.Forms.Timer healthTimer = new System.Windows.Forms.Timer { Interval = 500 };

        private bool populating, active, stopping, closePending, scanActive, diagActive, registered, busyAsio, muted;
        private bool activePlayerSession;
        private string pendingPlayerFile = "";
        private bool showIdle = true;
        private FormWindowState lastWindowState = FormWindowState.Normal;
        private DateTime requestedStop;

        // Live telemetry parsed from engine stdout
        private string currentStateKind = "idle";
        private string currentStatusLabel = "停止中";
        private string currentStatusDetail = "";
        private string liveInputText = "";
        private string liveOutputHeadline = "";
        private string liveOutputSubline = "";
        private string liveBackend = "";
        private string liveFirInfo = "";
        private string livePreDspInfo = "";
        private string lastErrorLine = "";
        private double liveSpeedX;

        private TableLayoutPanel mainLayout;
        private IMessageFilter mouseBackFilter;

        private sealed class MouseBackMessageFilter : IMessageFilter
        {
            private readonly Func<bool> onBack;
            internal MouseBackMessageFilter(Func<bool> onBack) { this.onBack = onBack; }
            public bool PreFilterMessage(ref Message m)
            {
                // WM_XBUTTONUP (0x020C) with XBUTTON1 (hiword == 1) or WM_APPCOMMAND (0x0319) BROWSER_BACKWARD (1)
                if (m.Msg == 0x020C)
                {
                    int xbtn = (int)(((long)m.WParam >> 16) & 0xFFFF);
                    if (xbtn == 1 && onBack != null && onBack()) return true;
                }
                else if (m.Msg == 0x0319)
                {
                    int cmd = (int)((((long)m.LParam >> 16) & 0x0FFF));
                    if (cmd == 1 && onBack != null && onBack()) return true;
                }
                return false;
            }
        }

        internal BridgeWindow(string directory, string configPath, SessionLog log, EventWaitHandle showWindowEvent, bool startMinimized)
        {
            this.directory = directory;
            this.configPath = configPath;
            this.log = log;
            this.showWindowEvent = showWindowEvent;
            this.startMinimized = startMinimized;
            engine = new Engine(directory);
            log.Write("APP", "Start Aurallis Core " + SettingsPanel.VersionString + " | OS=" + Environment.OSVersion + " | x64=" + Environment.Is64BitOperatingSystem + " | Dir=" + directory);

            string readError = null;
            try { preferences = PreferenceFile.Read(configPath); }
            catch (Exception e) { preferences = new Preferences(); preferences.Migrate(); readError = e.GetBaseException().Message; }
            dspSettings = DspPresetStore.Read();
            L10n.SetLanguage(preferences.Language);

            Text = "Aurallis Core";
            Name = "AurallisCoreWindow";
            SuspendLayout();
            StartPosition = FormStartPosition.CenterScreen;
            AutoScaleDimensions = new SizeF(96, 96);
            AutoScaleMode = AutoScaleMode.Dpi;
            ClientSize = new Size(1280, 850);
            MinimumSize = new Size(860, 620);
            Font = AurallisTheme.UiFont(9.5f);
            ForeColor = AurallisTheme.TextPrimary;
            BackColor = AurallisTheme.BgChassis;
            Icon = AurallisTheme.CreateAppIcon();
            DoubleBuffered = true;

            Compose();
            InitSystemTray();
            ResumeLayout(false);
            ApplyLanguage();
            Restore();
            Bind();

            SystemEvents.PowerModeChanged += OnPowerModeChanged;
            mouseBackFilter = new MouseBackMessageFilter(() => {
                if (IsDisposed || !Visible || activeMainView != 3 || playerView == null) return false;
                return playerView.NavigateBack();
            });
            Application.AddMessageFilter(mouseBackFilter);

            if (readError != null) { SetStatus(L10n.T("設定エラー", "Config Error"), readError, "error"); showIdle = false; }
            RefreshEnvironment();
            UpdateDisplay();

            Shown += async (sender, e) => {
                if (this.startMinimized && preferences.MinimizeToTray) HideToTray(false);
                await ScanDevices();
                if (preferences.AutoStart && !active && !IsDisposed) StartSession();
                if (preferences.CheckUpdatesOnStartup && !IsDisposed) CheckStartupUpdateAsync();
            };
            FormClosing += CloseWindow;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            AurallisTheme.EnableDarkTitleBar(Handle);
        }

        protected override void OnLoad(EventArgs e)
        {
            var area = Screen.FromControl(this).WorkingArea;
            var largest = new Size(Math.Max(1, area.Width - 36), Math.Max(1, area.Height - 36));
            MinimumSize = new Size(Math.Min(MinimumSize.Width, largest.Width), Math.Min(MinimumSize.Height, largest.Height));
            var fitted = new Size(Math.Min(Width, largest.Width), Math.Min(Height, largest.Height));
            if (fitted != Size)
            {
                Size = fitted;
                if (StartPosition == FormStartPosition.CenterScreen)
                    Location = new Point(area.X + (area.Width - Width) / 2, area.Y + (area.Height - Height) / 2);
            }
            base.OnLoad(e);
        }

        private static Label FieldLabel(string text)
        {
            return new Label {
                Text = text,
                ForeColor = Color.FromArgb(174, 188, 210),
                Font = AurallisTheme.UiFont(9.8f),
                AutoSize = true,
                Margin = new Padding(0, 0, 0, 6)
            };
        }

        private static void AddField(TableLayoutPanel grid, int col, int row, string caption, Control editor, Label existingLabel = null, int colSpan = 1)
        {
            var cell = new Panel {
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = new Padding(col == 0 ? 0 : 10, 0, (col == 0 && colSpan == 1) ? 10 : 0, 8)
            };
            var lbl = existingLabel ?? FieldLabel(caption);
            lbl.Text = caption;
            lbl.Location = new Point(0, 0);
            editor.AccessibleName = caption;
            editor.Dock = DockStyle.None;
            editor.Location = new Point(0, 26);
            editor.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
            editor.Width = cell.Width;
            cell.Controls.Add(lbl);
            cell.Controls.Add(editor);
            Action syncCell = () => {
                int ly = Math.Max(22, lbl.PreferredHeight + 6);
                editor.Location = new Point(0, ly);
                editor.Width = Math.Max(40, cell.ClientSize.Width);
            };
            cell.Resize += (s, e) => syncCell();
            cell.Layout += (s, e) => syncCell();
            grid.Controls.Add(cell, col, row);
            if (colSpan > 1) grid.SetColumnSpan(cell, colSpan);
        }

        private void Compose()
        {
            mainLayout = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 3,
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgChassis,
                Margin = Padding.Empty
            };
            mainLayout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            mainLayout.RowStyles.Add(new RowStyle(SizeType.Absolute, 60f));   // Header
            mainLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));   // Active View (HOME or PEQ/DSP)
            mainLayout.RowStyles.Add(new RowStyle(SizeType.Absolute, 64f));   // Bottom Tab & Transport Bar
            Controls.Add(mainLayout);

            // 1. Luxury Top Header Bar
            var header = new Panel { Dock = DockStyle.Fill, BackColor = AurallisTheme.BgHeader, Margin = Padding.Empty };
            header.Paint += (s, e) => {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
                float sc = AurallisTheme.DpiScale(g);

                // Subtle bottom hairline + gold accent glow
                using (var border = new Pen(AurallisTheme.BorderSubtle, 1f))
                    g.DrawLine(border, 0, header.Height - 1, header.Width, header.Height - 1);
                float accentW = 220f * sc;
                float accentX = 20f * sc;
                using (var goldLine = new LinearGradientBrush(new RectangleF(accentX, header.Height - 2f, accentW, 2f),
                    AurallisTheme.Gold, Color.FromArgb(0, AurallisTheme.Gold), LinearGradientMode.Horizontal))
                using (var gp = new Pen(goldLine, Math.Max(1.5f, 1.5f * sc)))
                    g.DrawLine(gp, accentX + 2f, header.Height - 1.5f, accentX + accentW, header.Height - 1.5f);

                // Brand wordmark: A U R A L L I S | C O R E [1.3.0] (fully DPI-aware)
                using (var brandGold = AurallisTheme.DisplayFont(15.0f, FontStyle.Bold))
                using (var brandWhite = AurallisTheme.DisplayFont(15.0f, FontStyle.Regular))
                using (var verFont = AurallisTheme.MonoFont(8.0f))
                {
                    const string leftWord = "A U R A L L I S";
                    const string rightWord = "C O R E";
                    string verText = SettingsPanel.VersionString;

                    var sz1 = TextRenderer.MeasureText(g, leftWord, brandGold, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);
                    var sz2 = TextRenderer.MeasureText(g, rightWord, brandWhite, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);
                    var szV = TextRenderer.MeasureText(g, verText, verFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);

                    int x = AurallisTheme.S(22f, sc);
                    int wy = (header.Height - sz1.Height) / 2;
                    TextRenderer.DrawText(g, leftWord, brandGold, new Rectangle(x, wy, sz1.Width + 4, sz1.Height + 2),
                        AurallisTheme.GoldBright, TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);

                    int divX = x + sz1.Width + AurallisTheme.S(10f, sc);
                    int divH = Math.Max(AurallisTheme.S(18f, sc), sz1.Height - AurallisTheme.S(8f, sc));
                    int divY = (header.Height - divH) / 2;
                    using (var vpen = new Pen(Color.FromArgb(72, AurallisTheme.Gold), Math.Max(1.2f, 1.2f * sc)))
                        g.DrawLine(vpen, divX, divY, divX, divY + divH);

                    int rx = divX + AurallisTheme.S(11f, sc);
                    TextRenderer.DrawText(g, rightWord, brandWhite, new Rectangle(rx, wy, sz2.Width + 4, sz2.Height + 2),
                        AurallisTheme.TextPrimary, TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);

                    int px = rx + sz2.Width + AurallisTheme.S(12f, sc);
                    int pillW = szV.Width + AurallisTheme.S(14f, sc);
                    int pillH = szV.Height + AurallisTheme.S(5f, sc);
                    int pillY = (header.Height - pillH) / 2;
                    var pill = new RectangleF(px, pillY, pillW, pillH);
                    using (var pPath = AurallisTheme.RoundedRect(pill, 4f * sc))
                    using (var pFill = new SolidBrush(Color.FromArgb(24, 31, 44)))
                    using (var pPen = new Pen(AurallisTheme.BorderSubtle, 1f))
                    {
                        g.FillPath(pFill, pPath);
                        g.DrawPath(pPen, pPath);
                    }
                    TextRenderer.DrawText(g, verText, verFont, new Rectangle(px, pillY, pillW, pillH), AurallisTheme.TextMuted,
                        TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                }
            };

            statusPill.Anchor = AnchorStyles.Top | AnchorStyles.Right;
            statusPill.Size = new Size(148, 30);
            statusPill.Location = new Point(header.Width - statusPill.Width - 22, 15);
            header.Resize += (s, e) => {
                statusPill.Left = header.ClientSize.Width - statusPill.Width - 22;
                statusPill.Top = Math.Max(6, (header.ClientSize.Height - statusPill.Height) / 2);
                header.Invalidate();
            };
            header.Controls.Add(statusPill);
            mainLayout.Controls.Add(header, 0, 0);

            // 2. View Host (switches full screen between HOME and PEQ / DSP)
            viewHost = new Panel { Dock = DockStyle.Fill, BackColor = AurallisTheme.BgChassis, Margin = Padding.Empty };

            homeView = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 3,
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgChassis,
                Margin = Padding.Empty
            };
            homeView.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            homeView.RowStyles.Add(new RowStyle(SizeType.Absolute, 0f));   // Optional Aurallis Core Player active notice banner
            homeView.RowStyles.Add(new RowStyle(SizeType.Percent, 40f));   // Responsive OLED Status + Spectrum Analyzer
            homeView.RowStyles.Add(new RowStyle(SizeType.Percent, 60f));   // Sound Shaping + Volume Dial

            playerActiveBanner = new Panel {
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgChassis,
                Margin = new Padding(20, 10, 20, 0),
                Visible = false
            };
            playerActiveBanner.Paint += (s, e) => {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                float sc = AurallisTheme.DpiScale(g);
                var rect = new RectangleF(0.5f, 0.5f, playerActiveBanner.Width - 1.5f, playerActiveBanner.Height - 1.5f);
                using (var path = AurallisTheme.RoundedRect(rect, 8f * sc))
                using (var bg = new SolidBrush(AurallisTheme.AmberBg))
                using (var pen = new Pen(AurallisTheme.AmberBorder, 1.1f))
                {
                    g.FillPath(bg, path);
                    g.DrawPath(pen, path);
                }
                float dot = 7f * sc;
                using (var db = new SolidBrush(AurallisTheme.Amber))
                    g.FillEllipse(db, 12f * sc, (playerActiveBanner.Height - dot) / 2f, dot, dot);
            };
            playerActiveBannerLabel.ForeColor = AurallisTheme.Amber;
            playerActiveBannerLabel.Font = AurallisTheme.UiBoldFont(8.8f);
            playerActiveBannerLabel.BackColor = Color.Transparent;
            playerActiveBannerLabel.TextAlign = ContentAlignment.MiddleLeft;
            playerActiveBannerLabel.AutoEllipsis = true;
            stopPlayerBannerBtn.Font = AurallisTheme.UiBoldFont(8.2f);
            stopPlayerBannerBtn.IsAlert = true;
            playerActiveBanner.Controls.Add(playerActiveBannerLabel);
            playerActiveBanner.Controls.Add(stopPlayerBannerBtn);
            Action layoutHomeBanner = () => {
                if (playerActiveBanner.ClientSize.Width <= 0) return;
                using (var g = playerActiveBanner.CreateGraphics())
                {
                    float sc = AurallisTheme.DpiScale(g);
                    int h = playerActiveBanner.ClientSize.Height;
                    int bw = Math.Max(AurallisTheme.S(126f, sc),
                        TextRenderer.MeasureText(g, stopPlayerBannerBtn.Text ?? "", stopPlayerBannerBtn.Font, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(24f, sc));
                    int bh = Math.Min(h - AurallisTheme.S(8f, sc), AurallisTheme.S(26f, sc));
                    int bx = playerActiveBanner.ClientSize.Width - bw - AurallisTheme.S(10f, sc);
                    stopPlayerBannerBtn.SetBounds(bx, Math.Max(2, (h - bh) / 2), bw, bh);
                    int lx = AurallisTheme.S(26f, sc);
                    playerActiveBannerLabel.SetBounds(lx, 0, Math.Max(40, bx - lx - AurallisTheme.S(10f, sc)), h);
                }
            };
            playerActiveBanner.Resize += (s, e) => layoutHomeBanner();
            playerActiveBanner.Layout += (s, e) => layoutHomeBanner();
            homeView.Controls.Add(playerActiveBanner, 0, 0);

            // Hero Front-Panel OLED Twin Row (Left: Signal Path / Right: Real-Time Spectrum Analyzer)
            var oledRow = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 1,
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgChassis,
                Padding = new Padding(20, 12, 20, 0),
                Margin = Padding.Empty
            };
            oledRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 57f));
            oledRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 43f));
            oledRow.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            statusDisplay.Dock = DockStyle.Fill;
            statusDisplay.Margin = new Padding(0, 0, 12, 0);
            spectrumDisplay.Dock = DockStyle.Fill;
            spectrumDisplay.Margin = Padding.Empty;

            oledRow.Controls.Add(statusDisplay, 0, 0);
            oledRow.Controls.Add(spectrumDisplay, 1, 0);
            homeView.Controls.Add(oledRow, 0, 1);

            // 3. Center Control Deck (Left: Sound Shaping / Right: Precision Volume Dial)
            var deck = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 1,
                Dock = DockStyle.Fill,
                Padding = new Padding(20, 14, 20, 12),
                BackColor = AurallisTheme.BgChassis
            };
            deck.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 66f));
            deck.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 34f));
            deck.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            // Left Card: Quick Filter & Modulator Controls
            dspCard = new DarkCard("サウンドコントロール", "FILTER & MODULATOR");
            dspCard.Dock = DockStyle.Fill;
            dspCard.Padding = new Padding(20, 48, 20, 14);
            dspCard.Margin = new Padding(0, 0, 12, 0);

            foreach (var box in new[] { mode, rate, one, nx, modulator })
            {
                box.Font = AurallisTheme.UiFont(10.6f);
                box.ItemHeight = 30;
            }

            var dspGrid = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 4,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            dspGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 46f));
            dspGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 54f));
            for (int r = 0; r < 4; r++) dspGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 25f));

            AddField(dspGrid, 0, 0, "出力フォーマット", mode, modeLabel);
            AddField(dspGrid, 1, 0, "DSDレート", rate, rateLabel);
            AddField(dspGrid, 0, 1, "1x フィルター（44.1/48kHz）", one, oneLabel, 1);
            AddField(dspGrid, 0, 2, "Nx フィルター（88.2kHz～）", nx, nxLabel, 1);
            AddField(dspGrid, 0, 3, "DSDモジュレーター", modulator, modulatorLabel, 1);

            tubeAmpDeck.Dock = DockStyle.Fill;
            tubeAmpDeck.Margin = new Padding(10, 4, 0, 8);
            dspGrid.Controls.Add(tubeAmpDeck, 1, 1);
            dspGrid.SetRowSpan(tubeAmpDeck, 3);

            var dspHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            dspGrid.Dock = DockStyle.None;
            dspHost.Controls.Add(dspGrid);
            Action layoutDspGrid = () => {
                if (WindowState == FormWindowState.Minimized || dspHost.ClientSize.Width <= 0 || dspHost.ClientSize.Height <= 0) return;
                float sc = 1f;
                using (var g = dspHost.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int maxH = AurallisTheme.S(360f, sc);
                int gh = Math.Min(dspHost.ClientSize.Height, maxH);
                int gy = Math.Max(0, (dspHost.ClientSize.Height - gh) / 2);
                dspGrid.SetBounds(0, gy, dspHost.ClientSize.Width, gh);
            };
            dspHost.Resize += (s, e) => layoutDspGrid();
            dspHost.Layout += (s, e) => layoutDspGrid();
            dspCard.Body.Controls.Add(dspHost);
            deck.Controls.Add(dspCard, 0, 0);

            // Right Card: Precision Rotary Volume Dial
            volCard = new DarkCard("FP64高精度デジタルボリューム", "dB");
            volCard.Dock = DockStyle.Fill;
            volCard.Margin = new Padding(0);

            var volPanel = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent };
            volumeDial.AccessibleName = "FP64高精度デジタルボリューム";

            volumeReadout.Font = AurallisTheme.MonoFont(16.5f, FontStyle.Bold);
            volumeReadout.ForeColor = AurallisTheme.GoldBright;
            volumeReadout.BackColor = Color.Transparent;
            volumeReadout.TextAlign = ContentAlignment.MiddleCenter;
            volumeReadout.Height = 28;
            volumeReadout.Text = "-3.0 dB";

            muteBtn.Font = AurallisTheme.UiBoldFont(8.8f);
            muteBtn.Size = new Size(116, 28);

            volumeHint.Font = AurallisTheme.UiFont(7.6f);
            volumeHint.ForeColor = AurallisTheme.TextMuted;
            volumeHint.BackColor = Color.Transparent;
            volumeHint.TextAlign = ContentAlignment.MiddleCenter;
            volumeHint.Height = 18;
            volumeHint.Text = "ホイール / 上下ドラッグで 0.1 dB 調整";

            volPanel.Controls.Add(volumeDial);
            volPanel.Controls.Add(volumeReadout);
            volPanel.Controls.Add(muteBtn);
            volPanel.Controls.Add(volumeHint);
            Action layoutVolume = () => {
                if (WindowState == FormWindowState.Minimized || volPanel.ClientSize.Width <= 0 || volPanel.ClientSize.Height <= 0) return;
                int w = volPanel.ClientSize.Width;
                int h = volPanel.ClientSize.Height;
                float sc = 1f;
                using (var g = volPanel.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int readH = Math.Max(AurallisTheme.S(28f, sc), volumeReadout.PreferredHeight + AurallisTheme.S(4f, sc));
                int btnW = Math.Min(w - AurallisTheme.S(16f, sc), AurallisTheme.S(120f, sc));
                int btnH = AurallisTheme.S(27f, sc);
                int hintH = Math.Max(AurallisTheme.S(17f, sc), volumeHint.PreferredHeight + AurallisTheme.S(2f, sc));
                int gap1 = AurallisTheme.S(4f, sc);
                int gap2 = AurallisTheme.S(5f, sc);
                int textBlockH = readH + gap1 + btnH + gap2 + hintH;
                int maxDial = AurallisTheme.S(224f, sc);
                int dialSide = Math.Max(AurallisTheme.S(96f, sc), Math.Min(maxDial, Math.Min(w - AurallisTheme.S(8f, sc), h - textBlockH - AurallisTheme.S(2f, sc))));
                volumeDial.Size = new Size(dialSide, dialSide);
                int totalH = dialSide + textBlockH;
                int topY = Math.Max(0, (h - totalH) / 2);
                volumeDial.Location = new Point((w - dialSide) / 2, topY);
                int yRead = topY + dialSide - AurallisTheme.S(2f, sc);
                volumeReadout.SetBounds(0, yRead, w, readH);
                int yMute = yRead + readH + gap1;
                muteBtn.SetBounds((w - btnW) / 2, yMute, btnW, btnH);
                volumeHint.SetBounds(0, yMute + btnH + gap2, w, hintH);
            };
            layoutVolumeAction = layoutVolume;
            volPanel.Resize += (s, e) => layoutVolume();
            volPanel.Layout += (s, e) => layoutVolume();
            volCard.Body.Controls.Add(volPanel);
            deck.Controls.Add(volCard, 1, 0);

            homeView.Controls.Add(deck, 0, 2);

            // Full-Screen PEQ / DSP Workspace (ADI-2 Remote Style)
            peqDspView = new PeqDspPanel(dspSettings, () => preferences.VolumeDb, () => OnDspSettingsChanged());
            peqDspView.Visible = false;

            // Integrated Settings & About View (replaces popup dialog)
            settingsView = new SettingsPanel(
                preferences,
                directory,
                () => devices,
                () => apps,
                () => active,
                () => ScanDevices(),
                langChanged => {
                    if (langChanged)
                    {
                        L10n.SetLanguage(preferences.Language);
                        ApplyLanguage();
                    }
                    else
                    {
                        populating = true;
                        try { UpdateDependent(); }
                        finally { populating = false; }
                        if (playerView != null) playerView.RefreshTrackLimit();
                    }
                    Changed();
                },
                zipPath => TriggerSelfUpdate(zipPath));
            settingsView.Visible = false;

            // Built-in Direct Audiophile Player View (Folders / Playlists + Albums / Tracks / Artists + Now Playing)
            playerView = new PlayerPanel(
                () => preferences.VolumeDb,
                () => muted,
                () => preferences.PlayerUnlimitedTracks,
                db => {
                    preferences.VolumeDb = db;
                    populating = true;
                    try { volumeDial.ValueDb = db; }
                    finally { populating = false; }
                    UpdateVolumeReadout();
                    if (peqDspView != null) peqDspView.RefreshLoudnessStatus();
                    if (active && !stopping)
                        engine.SendCommand("vol " + preferences.VolumeDb.ToString("0.0", CultureInfo.InvariantCulture));
                    Changed();
                },
                () => ToggleMute(),
                filePath => OnPlayerPlayFile(filePath),
                () => { if (active && activePlayerSession && !stopping) engine.SendCommand("pause"); },
                () => { if (active && activePlayerSession && !stopping) engine.SendCommand("resume_play"); },
                sec => { if (active && activePlayerSession && !stopping) engine.SendCommand("seek " + sec.ToString("0.00", CultureInfo.InvariantCulture)); },
                () => { if (active && activePlayerSession && !stopping) StopSession(); },
                () => { if (active && !activePlayerSession && !stopping) StopSession(); });
            playerView.Visible = false;

            viewHost.Controls.Add(homeView);
            viewHost.Controls.Add(peqDspView);
            viewHost.Controls.Add(settingsView);
            viewHost.Controls.Add(playerView);
            mainLayout.Controls.Add(viewHost, 0, 1);

            // 3. Bottom Smartphone-Style Navigation Tab Bar & Transport Controls
            var footer = new Panel {
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgHeader,
                Padding = new Padding(18, 10, 18, 10)
            };
            footer.Paint += (s, e) => {
                using (var sep = new Pen(AurallisTheme.BorderSubtle, 1f))
                    e.Graphics.DrawLine(sep, 0, 0, footer.Width, 0);
            };

            navSettingsBtn.Size = new Size(116, 42);
            navPeqBtn.Size = new Size(126, 42);
            navHomeBtn.Size = new Size(102, 42);
            navPlayerBtn.Size = new Size(112, 42);
            registerBtn.Size = new Size(146, 38);
            diagBtn.Size = new Size(124, 38);
            stopBtn.Size = new Size(94, 38);
            startBtn.Size = new Size(116, 38);

            footer.Controls.Add(navSettingsBtn);
            footer.Controls.Add(navPeqBtn);
            footer.Controls.Add(navHomeBtn);
            footer.Controls.Add(navPlayerBtn);
            footer.Controls.Add(registerBtn);
            footer.Controls.Add(diagBtn);
            footer.Controls.Add(stopBtn);
            footer.Controls.Add(startBtn);

            Action layoutFooter = () => {
                if (WindowState == FormWindowState.Minimized || footer.ClientSize.Width <= 0) return;
                float sc = 1f;
                using (var g = footer.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int h = footer.ClientSize.Height;
                int navH = Math.Min(h - AurallisTheme.S(12f, sc), AurallisTheme.S(42f, sc));
                int navY = Math.Max(4, (h - navH) / 2);
                int btnH = Math.Min(h - AurallisTheme.S(14f, sc), AurallisTheme.S(38f, sc));
                int btnY = Math.Max(4, (h - btnH) / 2);
                int pad = Math.Max(14, footer.Padding.Left);
                int gap = AurallisTheme.S(7f, sc);

                // Left: [Gear Settings] [Waveform PEQ/DSP] [Home HOME] [Play PLAYER]
                int lx = pad;
                navSettingsBtn.SetBounds(lx, navY, navSettingsBtn.Width, navH);
                lx += navSettingsBtn.Width + gap;
                navPeqBtn.SetBounds(lx, navY, navPeqBtn.Width, navH);
                lx += navPeqBtn.Width + gap;
                navHomeBtn.SetBounds(lx, navY, navHomeBtn.Width, navH);
                lx += navHomeBtn.Width + gap;
                navPlayerBtn.SetBounds(lx, navY, navPlayerBtn.Width, navH);

                // Right: [Register?] [Diagnostics] [Stop] [Start]
                int rx = footer.ClientSize.Width - pad;
                startBtn.SetBounds(rx - startBtn.Width, btnY, startBtn.Width, btnH);
                rx -= startBtn.Width + gap;
                stopBtn.SetBounds(rx - stopBtn.Width, btnY, stopBtn.Width, btnH);
                rx -= stopBtn.Width + gap;
                diagBtn.SetBounds(rx - diagBtn.Width, btnY, diagBtn.Width, btnH);
                rx -= diagBtn.Width + gap;
                if (registerBtn.Visible)
                {
                    registerBtn.SetBounds(rx - registerBtn.Width, btnY, registerBtn.Width, btnH);
                }
            };
            layoutFooterAction = layoutFooter;
            footer.Resize += (s, e) => layoutFooter();
            registerBtn.VisibleChanged += (s, e) => layoutFooter();
            mainLayout.Controls.Add(footer, 0, 2);

            SwitchMainView(0);

            // Preserve minimize -> restore stability & optional Minimize to System Tray
            Resize += (sender, e) => {
                var previous = lastWindowState;
                lastWindowState = WindowState;
                if (WindowState == FormWindowState.Minimized && preferences.MinimizeToTray && !exitRequested && Visible)
                {
                    HideToTray(true);
                    return;
                }
                if (previous == FormWindowState.Minimized && WindowState != FormWindowState.Minimized)
                {
                    mainLayout.PerformLayout();
                    layoutVolume();
                    layoutFooter();
                    if (settingsView != null && activeMainView == 2) settingsView.Relayout();
                    PerformLayout();
                    Invalidate(true);
                }
            };
        }

        private void InitSystemTray()
        {
            trayMenu.Items.Add(trayShowItem);
            trayMenu.Items.Add(new ToolStripSeparator());
            trayMenu.Items.Add(trayStartStopItem);
            trayMenu.Items.Add(trayMuteItem);
            trayMenu.Items.Add(new ToolStripSeparator());
            trayMenu.Items.Add(trayExitItem);

            trayShowItem.Click += (s, e) => {
                if (hiddenInTray || !Visible || WindowState == FormWindowState.Minimized) RestoreFromTray();
                else HideToTray(false);
            };
            trayStartStopItem.Click += (s, e) => {
                if (active) StopSession();
                else StartSession();
            };
            trayMuteItem.Click += (s, e) => ToggleMute();
            trayExitItem.Click += (s, e) => {
                exitRequested = true;
                Close();
            };

            trayIcon.Icon = AurallisTheme.CreateAppIcon();
            trayIcon.Text = "Aurallis Core";
            trayIcon.ContextMenuStrip = trayMenu;
            trayIcon.Visible = true;
            trayIcon.DoubleClick += (s, e) => RestoreFromTray();
            trayIcon.MouseClick += (s, e) => {
                if (e.Button == MouseButtons.Left && (hiddenInTray || !Visible || WindowState == FormWindowState.Minimized))
                    RestoreFromTray();
            };
        }

        private void HideToTray(bool showBalloon)
        {
            if (IsDisposed) return;
            hiddenInTray = true;
            ShowInTaskbar = false;
            Hide();
            UpdateTrayMenu();
            if (showBalloon && !trayTipShown)
            {
                trayTipShown = true;
                try
                {
                    trayIcon.ShowBalloonTip(2500, "Aurallis Core",
                        L10n.T("タスクトレイに格納しました。アイコンをダブルクリックすると再表示できます。",
                               "Minimized to system tray. Double-click the tray icon to restore."),
                        ToolTipIcon.Info);
                }
                catch (Exception) { }
            }
        }

        private void RestoreFromTray()
        {
            if (IsDisposed) return;
            hiddenInTray = false;
            ShowInTaskbar = true;
            if (!Visible) Show();
            if (WindowState == FormWindowState.Minimized) WindowState = FormWindowState.Normal;
            Activate();
            BringToFront();
            mainLayout.PerformLayout();
            if (layoutVolumeAction != null) layoutVolumeAction();
            if (layoutFooterAction != null) layoutFooterAction();
            if (settingsView != null && activeMainView == 2) settingsView.Relayout();
            PerformLayout();
            Invalidate(true);
            UpdateTrayMenu();
        }

        private void UpdateTrayMenu()
        {
            trayShowItem.Text = (hiddenInTray || !Visible || WindowState == FormWindowState.Minimized)
                ? L10n.T("ウィンドウを表示", "Show Window")
                : L10n.T("タスクトレイに格納", "Hide to System Tray");
            trayStartStopItem.Text = active
                ? L10n.T("停止", "Stop")
                : L10n.T("開始", "Start");
            trayStartStopItem.Enabled = active ? !stopping : (!busyAsio || preferences.Input != "asio");
            trayMuteItem.Text = L10n.T("ミュート", "Mute");
            trayMuteItem.Checked = muted;
            trayMuteItem.Enabled = !stopping;
            trayExitItem.Text = L10n.T("終了", "Exit");

            string tip = "Aurallis Core — " + currentStatusLabel;
            if (muted) tip += L10n.T(" (ミュート)", " (Muted)");
            if (tip.Length > 63) tip = tip.Substring(0, 63);
            try { trayIcon.Text = tip; }
            catch (Exception) { }
        }

        private void ToggleMute()
        {
            if (stopping) return;
            muted = !muted;
            volumeDial.Muted = muted;
            muteBtn.IsAlert = muted;
            UpdateVolumeReadout();
            UpdateMuteButtonText();
            if (playerView != null) playerView.SyncVolumeFromHost();
            if (active && !stopping)
            {
                engine.SendCommand(muted ? "mute 1" : "mute 0");
                log.Write("LIVE", "Mute -> " + (muted ? "ON" : "OFF"));
            }
            UpdateTrayMenu();
        }

        private void UpdateMuteButtonText()
        {
            muteBtn.Text = muted
                ? L10n.T("ミュート中", "Muted")
                : L10n.T("ミュート", "Mute");
        }

        private void OnPowerModeChanged(object sender, PowerModeChangedEventArgs e)
        {
            if (e.Mode == PowerModes.Suspend)
            {
                Post(() => {
                    log.Write("POWER", "System suspending (active=" + active + ", autoReconnect=" + preferences.AutoReconnect + ")");
                    wasActiveBeforeSleep = active && !stopping;
                    if (active && !stopping && preferences.AutoReconnect)
                    {
                        engine.SendCommand("suspend");
                    }
                });
            }
            else if (e.Mode == PowerModes.Resume)
            {
                Post(() => {
                    log.Write("POWER", "System resumed (active=" + active + ", wasActive=" + wasActiveBeforeSleep + ")");
                    if (!preferences.AutoReconnect) return;
                    Task.Delay(2500).ContinueWith(_ => Post(() => {
                        if (IsDisposed || closePending) return;
                        if (active && !stopping)
                        {
                            engine.SendCommand("resume");
                            log.Write("POWER", "Sent resume reconnect command to engine");
                        }
                        else if (wasActiveBeforeSleep && !active)
                        {
                            wasActiveBeforeSleep = false;
                            log.Write("POWER", "Restarting session after system resume");
                            StartSession();
                        }
                    }));
                });
            }
        }

        internal void SwitchMainView(int index)
        {
            activeMainView = (index >= 0 && index <= 3) ? index : 0;
            homeView.Visible = (activeMainView == 0);
            peqDspView.Visible = (activeMainView == 1);
            if (settingsView != null) settingsView.Visible = (activeMainView == 2);
            if (playerView != null) playerView.Visible = (activeMainView == 3);
            navHomeBtn.Active = (activeMainView == 0);
            navPeqBtn.Active = (activeMainView == 1);
            navSettingsBtn.Active = (activeMainView == 2);
            navPlayerBtn.Active = (activeMainView == 3);
            if (activeMainView == 1)
            {
                peqDspView.SyncFromSettings();
                peqDspView.PerformLayout();
            }
            else if (activeMainView == 2 && settingsView != null)
            {
                settingsView.SyncFromPreferences();
                settingsView.Relayout();
            }
            else if (activeMainView == 3 && playerView != null)
            {
                playerView.SyncVolumeFromHost();
                playerView.PerformLayout();
            }
            else
            {
                homeView.PerformLayout();
                if (layoutVolumeAction != null) layoutVolumeAction();
            }
        }

        internal void SwitchSettingsSubTab(int subTab)
        {
            if (settingsView != null) settingsView.SelectTab(subTab);
        }

        private static Choice Item(string value, string text) { return new Choice(value, text); }
        private static string Selected(ComboBox box)
        {
            var chosen = box.SelectedItem as Choice;
            return chosen == null ? "" : chosen.Value;
        }

        private void ApplyLanguage()
        {
            dspCard.SetHeader(L10n.T("サウンドコントロール", "Sound Control"), "FILTER & MODULATOR");
            volCard.SetHeader(L10n.T("FP64高精度デジタルボリューム", "FP64 Precision Digital Volume"), "dB");

            modeLabel.Text = L10n.T("出力フォーマット", "Output Format");
            oneLabel.Text = L10n.T("1x フィルター（44.1/48kHz）", "1x Filter (44.1 / 48 kHz)");
            nxLabel.Text = L10n.T("Nx フィルター（88.2kHz～）", "Nx Filter (88.2 kHz+)");
            mode.AccessibleName = modeLabel.Text;
            one.AccessibleName = oneLabel.Text;
            nx.AccessibleName = nxLabel.Text;
            volumeDial.AccessibleName = L10n.T("FP64高精度デジタルボリューム", "FP64 Precision Digital Volume");
            volumeHint.Text = L10n.T("ホイール 0.5 dB / Shift 0.1 dB 調整", "Scroll 0.5 dB · Shift 0.1 dB");
            playerActiveBannerLabel.Text = L10n.T(
                "Aurallis Core Player が再生中です — 外部入力を使うには Aurallis Core Player の再生を停止して下さい",
                "Aurallis Core Player is active — Stop Aurallis Core Player before starting external input.");
            stopPlayerBannerBtn.Text = L10n.T("Player を停止", "Stop Player");
            UpdateMuteButtonText();
            UpdateVolumeReadout();
            UpdateTrayMenu();

            navSettingsBtn.Text = L10n.T("詳細設定", "Settings");
            navPeqBtn.Text = "PEQ / DSP";
            navHomeBtn.Text = "HOME";
            navPlayerBtn.Text = "PLAYER";
            registerBtn.Text = L10n.T("仮想ドライバ登録", "Register Driver");
            diagBtn.Text = L10n.T("診断レポート", "Diagnostics");
            startBtn.Text = L10n.T("開始", "Start");
            stopBtn.Text = stopping ? L10n.T("強制終了…", "Force Stop…") : L10n.T("停止", "Stop");

            using (var g = CreateGraphics())
            {
                float sc = AurallisTheme.DpiScale(g);
                Func<Control, int, int, int> fitW = (ctrl, extraPx, minPx) => {
                    int tw = TextRenderer.MeasureText(g, ctrl.Text ?? "", ctrl.Font, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix).Width;
                    return Math.Max(AurallisTheme.S(minPx, sc), tw + AurallisTheme.S(extraPx, sc));
                };
                navSettingsBtn.Width = fitW(navSettingsBtn, 40, 108);
                navPeqBtn.Width = fitW(navPeqBtn, 40, 118);
                navHomeBtn.Width = fitW(navHomeBtn, 40, 96);
                navPlayerBtn.Width = fitW(navPlayerBtn, 40, 106);
                registerBtn.Width = fitW(registerBtn, 22, 126);
                diagBtn.Width = fitW(diagBtn, 22, 108);
                stopBtn.Width = fitW(stopBtn, 24, 78);
                startBtn.Width = fitW(startBtn, 26, 98);
            }
            if (peqDspView != null) peqDspView.ApplyLanguage();
            if (settingsView != null) settingsView.ApplyLanguage();
            if (playerView != null) playerView.ApplyLanguage();
            tubeAmpDeck.ApplyLanguage();
            tubeAmpDeck.SyncFromPreferences(preferences);
            if (layoutFooterAction != null) layoutFooterAction();

            populating = true;
            try
            {
                Choices(mode, new[] {
                    Item("dsd", L10n.T("DSD（1ビット変換）", "DSD (1-Bit Modulation)")),
                    Item("pcm", L10n.T("PCM（アップサンプリング）", "PCM (High-Precision Upsampling)"))
                }, preferences.OutputMode);
                UpdateDependent();
            }
            finally { populating = false; }

            if (!active) RefreshEnvironment();
            UpdateDisplay();
        }

        private static void Choices(ComboBox box, IEnumerable<Choice> values, string selected, bool keepMissing = false)
        {
            var list = values.ToList();
            int index = list.FindIndex(x => String.Equals(x.Value, selected, StringComparison.OrdinalIgnoreCase));
            if (index < 0 && keepMissing && !String.IsNullOrWhiteSpace(selected))
            {
                index = list.Count;
                list.Add(Item(selected, selected + L10n.T("（未検出）", " (Not Found)")));
            }
            box.BeginUpdate();
            try
            {
                box.Items.Clear();
                box.Items.AddRange(list.Cast<object>().ToArray());
                box.SelectedIndex = index < 0 && list.Count > 0 ? 0 : index;
            }
            finally { box.EndUpdate(); }
        }

        private void Restore()
        {
            populating = true;
            try
            {
                Choices(mode, new[] {
                    Item("dsd", L10n.T("DSD（1ビット変換）", "DSD (1-Bit Modulation)")),
                    Item("pcm", L10n.T("PCM（アップサンプリング）", "PCM (High-Precision Upsampling)"))
                }, preferences.OutputMode);
                preferences.One = String.IsNullOrWhiteSpace(preferences.One) ? "aura-apod-minimax-Linear" : preferences.One;
                preferences.Nx = String.IsNullOrWhiteSpace(preferences.Nx) ? "aura-hires-clean-Inter" : preferences.Nx;
                RefreshFilters();
                double vol = preferences.VolumeDb >= -99.0 && preferences.VolumeDb <= 0.0 ? preferences.VolumeDb : -3.0;
                volumeDial.SetValueSilent(vol);
                UpdateVolumeReadout();
                UpdateDependent();
                tubeAmpDeck.SyncFromPreferences(preferences);
            }
            finally { populating = false; }
            UpdateEnabled();
        }

        private void UpdateVolumeReadout()
        {
            string dbStr = volumeDial.ValueDb.ToString("0.0", CultureInfo.InvariantCulture) + " dB";
            volumeReadout.Text = muted ? ("MUTE (" + dbStr + ")") : dbStr;
            volumeReadout.ForeColor = muted ? AurallisTheme.Amber : (stopping ? AurallisTheme.TextDisabled : AurallisTheme.GoldBright);
        }

        private void RefreshFilters()
        {
            var filters = devices.Filters.Count != 0 ? devices.Filters : new List<Choice> {
                Item("aura-apod-minimax-Linear", "aura-apod-minimax-Linear"),
                Item("aura-hires-clean-Inter", "aura-hires-clean-Inter"),
                Item("aura-analog-adaptive-transient", "aura-analog-adaptive-transient"),
                Item("casc-sinc-long-Linear", "casc-sinc-long-Linear")
            };
            Choices(one, filters, preferences.One, true);
            Choices(nx, filters, preferences.Nx, true);
        }

        private void RefreshModulators()
        {
            if (preferences.IsPcm)
            {
                modulatorLabel.Text = L10n.T("マルチビット・ノイズシェーパー", "Multi-Bit Noise Shaper");
                var shapers = devices.PcmShapers.Count != 0 ? devices.PcmShapers : new List<Choice> {
                    Item("shaper-15", "15th-Order Ultra Shaper (352.8k+)"),
                    Item("shaper-9", "9th-Order High Shaper (176.4k+)"),
                    Item("shaper-5", "5th-Order Audio-Band Shaper"),
                    Item("shaped-tpdf", "Shaped TPDF (High-Pass)"),
                    Item("tpdf", "TPDF Dither (Flat)"),
                    Item("none", "None (Rounding)")
                };
                Choices(modulator, shapers, preferences.PcmShaper, false);
                preferences.PcmShaper = Selected(modulator);
            }
            else
            {
                modulatorLabel.Text = L10n.T("DSDモジュレーター", "DSD Modulator");
                bool segParallel = preferences.TrellisSegmentThreads >= 2;
                var choices = devices.Modulators.Where(x => x.MinimumRate <= preferences.Rate &&
                    (preferences.Rate <= x.MaximumRate ||
                     (segParallel && x.MaximumRate == 0 && x.MinimumRate == 512 && preferences.Rate == 512 &&
                      x.Value.StartsWith("aurallis7-", StringComparison.OrdinalIgnoreCase)))).ToList();
                if (choices.Count == 0) choices.Add(Item("sdm7-classic", "SDM7 Classic (Low Load)"));
                Choices(modulator, choices, preferences.SelectedModulator, devices.Modulators.Count == 0);
                if (devices.Modulators.Count != 0) preferences.SelectedModulator = Selected(modulator);
            }
            modulator.AccessibleName = modulatorLabel.Text;
        }

        private void UpdateDependent()
        {
            if (preferences.IsPcm)
            {
                if (preferences.Output != "native" && preferences.Output != "wasapi") preferences.Output = "native";
                rateLabel.Text = L10n.T("PCM上限レート", "Max PCM Rate");
                var pcmRates = new[] {
                    Item("768000", "768 kHz (705.6 / 768)"),
                    Item("384000", "384 kHz (352.8 / 384)"),
                    Item("192000", "192 kHz (176.4 / 192)"),
                    Item("96000", "96 kHz (88.2 / 96)")
                };
                Choices(rate, pcmRates, preferences.PcmMaxRate.ToString());
                int parsedRate;
                if (Int32.TryParse(Selected(rate), out parsedRate)) preferences.PcmMaxRate = parsedRate;
            }
            else
            {
                if (preferences.Output != "native" && preferences.Output != "dop") preferences.Output = "native";
                rateLabel.Text = L10n.T("DSDレート", "DSD Rate");
                var rates = new[] { 64, 128, 256, 512 };
                var allowed = rates.Where(x => x <= (preferences.Output == "native" ? 512 : 256)).ToArray();
                if (!allowed.Contains(preferences.Rate)) preferences.Rate = allowed.Last();
                Choices(rate, allowed.Select(x => Item(x.ToString(), "DSD" + x)), preferences.Rate.ToString());
            }
            rate.AccessibleName = rateLabel.Text;
            RefreshModulators();
            tubeAmpDeck.SyncFromPreferences(preferences);

            // Auto-select first hardware driver/endpoint if empty
            if (preferences.Output == "native" && String.IsNullOrWhiteSpace(preferences.Driver) && devices.Drivers.Count > 0)
                preferences.Driver = devices.Drivers[0].Value;
            if (preferences.Output != "native" && String.IsNullOrWhiteSpace(preferences.Endpoint) && devices.Endpoints.Count > 0)
                preferences.Endpoint = devices.Endpoints[0].Value;
        }

        private void UpdateEnabled()
        {
            bool edit = !active;
            bool liveEdit = !stopping;
            mode.Enabled = edit;
            rate.Enabled = edit;
            one.Enabled = liveEdit;
            nx.Enabled = liveEdit;
            modulator.Enabled = liveEdit;
            tubeAmpDeck.Enabled = liveEdit;
            volumeDial.Enabled = liveEdit;
            muteBtn.Enabled = liveEdit;
            UpdateVolumeReadout();
            startBtn.Enabled = edit && (!busyAsio || preferences.Input != "asio");
            stopBtn.Enabled = active && (!stopping || DateTime.UtcNow - requestedStop > TimeSpan.FromSeconds(7));
            stopBtn.Text = stopping ? L10n.T("強制終了…", "Force Stop…") : L10n.T("停止", "Stop");
            registerBtn.Visible = !registered && preferences.Input == "asio";
            registerBtn.Enabled = edit && !busyAsio;
            if (settingsView != null) settingsView.UpdateEnabled();
            UpdateTrayMenu();
        }

        private void Bind()
        {
            mode.SelectedIndexChanged += (s, e) => {
                if (populating) return;
                preferences.OutputMode = Selected(mode);
                populating = true;
                try { UpdateDependent(); }
                finally { populating = false; }
                Changed();
            };
            rate.SelectedIndexChanged += (s, e) => {
                int value;
                if (!populating && Int32.TryParse(Selected(rate), out value))
                {
                    if (preferences.IsPcm) preferences.PcmMaxRate = value;
                    else preferences.Rate = value;
                    populating = true;
                    try { UpdateDependent(); }
                    finally { populating = false; }
                    Changed();
                }
            };
            one.SelectedIndexChanged += (s, e) => {
                if (populating) return;
                preferences.One = Selected(one);
                if (active && !stopping && !String.IsNullOrWhiteSpace(preferences.One))
                {
                    engine.SendCommand("1x " + preferences.One);
                    log.Write("LIVE", "1x Filter -> " + preferences.One);
                }
                Changed();
            };
            nx.SelectedIndexChanged += (s, e) => {
                if (populating) return;
                preferences.Nx = Selected(nx);
                if (active && !stopping && !String.IsNullOrWhiteSpace(preferences.Nx))
                {
                    engine.SendCommand("nx " + preferences.Nx);
                    log.Write("LIVE", "Nx Filter -> " + preferences.Nx);
                }
                Changed();
            };
            modulator.SelectedIndexChanged += (s, e) => {
                if (populating) return;
                if (preferences.IsPcm)
                {
                    preferences.PcmShaper = Selected(modulator);
                    if (active && !stopping && !String.IsNullOrWhiteSpace(preferences.PcmShaper))
                    {
                        engine.SendCommand("shaper " + preferences.PcmShaper);
                        log.Write("LIVE", "PCM Shaper -> " + preferences.PcmShaper);
                    }
                }
                else
                {
                    preferences.SelectedModulator = Selected(modulator);
                    if (active && !stopping && !String.IsNullOrWhiteSpace(preferences.SelectedModulator))
                    {
                        engine.SendCommand("mod " + preferences.SelectedModulator);
                        log.Write("LIVE", "DSD Modulator -> " + preferences.SelectedModulator);
                    }
                }
                Changed();
            };
            volumeDial.ValueChanged += (s, e) => {
                if (populating) return;
                preferences.VolumeDb = volumeDial.ValueDb;
                UpdateVolumeReadout();
                if (peqDspView != null) peqDspView.RefreshLoudnessStatus();
                if (playerView != null) playerView.SyncVolumeFromHost();
                if (active && !stopping)
                    engine.SendCommand("vol " + preferences.VolumeDb.ToString("0.0", CultureInfo.InvariantCulture));
                Changed();
            };
            volumeDial.MuteToggled += (s, e) => ToggleMute();
            muteBtn.Click += (s, e) => ToggleMute();
            tubeAmpDeck.SettingsChanged += (s, e) => OnTubeAmpChanged();

            startBtn.Click += (s, e) => StartSession();
            stopBtn.Click += (s, e) => StopSession();
            stopPlayerBannerBtn.Click += (s, e) => { if (active && activePlayerSession) StopSession(); };
            navSettingsBtn.Click += (s, e) => SwitchMainView(2);
            navPeqBtn.Click += (s, e) => SwitchMainView(1);
            navHomeBtn.Click += (s, e) => SwitchMainView(0);
            navPlayerBtn.Click += (s, e) => SwitchMainView(3);
            diagBtn.Click += async (s, e) => await ExportDiagnostics();
            registerBtn.Click += async (s, e) => await Register();

            engine.Line += (line, error) => Post(() => OnEngineLine(line, error));
            engine.Done += code => Post(() => OnEngineExit(code));

            saveTimer.Tick += (s, e) => { saveTimer.Stop(); Save(); };
            healthTimer.Tick += (s, e) => {
                if (showWindowEvent != null && showWindowEvent.WaitOne(0))
                    RestoreFromTray();
                RefreshEnvironment();
                UpdateEnabled();
            };
            healthTimer.Start();
        }

        private void OnTubeAmpChanged()
        {
            tubeAmpDeck.WriteToPreferences(preferences);
            if (active && !stopping)
            {
                engine.SendCommand("amp " + preferences.AmpArguments);
                log.Write("LIVE", "TubeAmp -> " + preferences.AmpArguments);
            }
            UpdateDisplay();
            Changed();
        }

        private void OnDspSettingsChanged()
        {
            try
            {
                DspPresetStore.Write(dspSettings);
                string cfgPath = DspPresetStore.WriteEngineConfig(dspSettings);
                if (active && !stopping)
                {
                    engine.SendCommand("predsp " + cfgPath);
                    log.Write("LIVE", "Pre-DSP updated: " + (String.IsNullOrEmpty(dspSettings.Summary()) ? "Bypass" : dspSettings.Summary()));
                }
            }
            catch (Exception ex)
            {
                log.Write("DSP_ERR", ex.GetBaseException().Message);
            }
            UpdateDisplay();
        }

        private void TriggerSelfUpdate(string zipPath)
        {
            pendingUpdateZip = zipPath;
            exitRequested = true;
            log.Write("UPDATE", "Self-update staged: " + zipPath);
            Close();
        }

        private async void CheckStartupUpdateAsync()
        {
            try
            {
                await Task.Delay(3000);
                if (IsDisposed) return;
                var info = await GitHubUpdater.CheckLatestAsync(SettingsPanel.VersionString);
                if (IsDisposed || info == null) return;
                if (settingsView != null) settingsView.SetCachedUpdate(info);
                if (info.UpdateAvailable)
                {
                    log.Write("UPDATE", "New release available: v" + info.LatestVersion);
                    try
                    {
                        trayIcon.ShowBalloonTip(4000, "Aurallis Core",
                            L10n.T(
                                "新しいバージョン v" + info.LatestVersion + " が公開されています。「詳細設定 → About」から自動アップデートできます。",
                                "Aurallis Core v" + info.LatestVersion + " is available. Open Settings -> About to update automatically."),
                            ToolTipIcon.Info);
                    }
                    catch (Exception) { }
                }
            }
            catch (Exception)
            {
                // Offline or GitHub rate-limit: stay completely silent on startup check.
            }
        }

        private void Changed()
        {
            showIdle = true;
            RefreshEnvironment();
            UpdateEnabled();
            UpdateDisplay();
            saveTimer.Stop();
            saveTimer.Start();
        }

        private void Save()
        {
            try { PreferenceFile.Write(configPath, preferences); }
            catch (Exception e) { SetStatus(L10n.T("保存失敗", "Save Failed"), e.GetBaseException().Message, "error"); showIdle = false; }
        }

        private string FriendlyEndpointName()
        {
            if (preferences.Output == "native")
                return String.IsNullOrWhiteSpace(preferences.Driver) ? L10n.T("未選択（詳細設定で選択）", "Not selected (open Settings)") : preferences.Driver;
            var ep = devices.Endpoints.FirstOrDefault(x => String.Equals(x.Value, preferences.Endpoint, StringComparison.OrdinalIgnoreCase));
            if (ep != null) return ep.Label;
            return String.IsNullOrWhiteSpace(preferences.Endpoint) ? L10n.T("未選択（詳細設定で選択）", "Not selected (open Settings)") : preferences.Endpoint;
        }

        private string FormatTargetHeadline()
        {
            if (!String.IsNullOrEmpty(liveOutputHeadline) && active) return liveOutputHeadline;
            if (preferences.IsPcm)
                return "PCM " + (preferences.PcmMaxRate / 1000.0).ToString("0.#", CultureInfo.InvariantCulture) + " kHz";
            return "DSD" + preferences.Rate;
        }

        private string FormatTargetSubline()
        {
            if (!String.IsNullOrEmpty(liveOutputSubline) && active) return liveOutputSubline;
            if (preferences.IsPcm)
            {
                string modeStr = preferences.Output == "native" ? "Native ASIO" : L10n.T("WASAPI排他", "WASAPI Exclusive");
                string multStr = preferences.PcmIntegerMultiple
                    ? L10n.T("整数倍追従", "Integer Multiple")
                    : (preferences.Family == "44" ? L10n.T("44.1 kHz系固定", "44.1 kHz Locked") : L10n.T("48 kHz系固定", "48 kHz Locked"));
                return preferences.PcmBits + "-bit · " + multStr + " · " + modeStr;
            }
            string fam = preferences.Family == "44"
                ? L10n.T("44.1 kHz系固定", "44.1k Locked")
                : (preferences.Family == "48" ? L10n.T("48 kHz系固定", "48k Locked") : L10n.T("入力PCM追従", "Follow PCM"));
            double mhz = (preferences.Family == "48" ? 0.048 : 0.0441) * preferences.Rate;
            string outStr = preferences.Output == "native" ? "Native ASIO" : "WASAPI DoP";
            return fam + " · " + mhz.ToString("0.0000", CultureInfo.InvariantCulture) + " MHz · " + outStr;
        }

        private void UpdateDisplay()
        {
            bool playerRunning = active && activePlayerSession;
            bool extDriverRunning = active && !activePlayerSession;

            string pillLabel = currentStatusLabel;
            if (playerRunning)
            {
                if (currentStateKind == "playing") pillLabel = L10n.T("Player 再生中", "Player Playing");
                else if (currentStateKind == "buffering") pillLabel = L10n.T("Player 準備中", "Player Buffering");
                else if (currentStateKind == "waiting") pillLabel = L10n.T("Player 待機中", "Player Ready");
            }
            statusPill.SetState(pillLabel, currentStateKind);
            spectrumDisplay.StateKind = currentStateKind;
            spectrumDisplay.SyncDelayMs = Math.Min(preferences.Buffer + 120, 7000);

            if (playerActiveBanner != null)
            {
                playerActiveBanner.Visible = playerRunning;
                if (homeView != null)
                {
                    float sc = 1f;
                    try { using (var g = CreateGraphics()) sc = AurallisTheme.DpiScale(g); } catch { }
                    homeView.RowStyles[0] = new RowStyle(SizeType.Absolute, playerRunning ? AurallisTheme.S(46f, sc) : 0f);
                }
            }
            if (playerView != null)
            {
                playerView.SetExternalDriverRunning(extDriverRunning);
            }

            statusDisplay.StateKind = currentStateKind;
            statusDisplay.StatusTitle = pillLabel;
            statusDisplay.StatusDetail = playerRunning
                ? L10n.T("Aurallis Core Player の再生を停止して下さい（外部入力を使用する場合）", "Stop Aurallis Core Player before starting external input.")
                : currentStatusDetail;

            if (playerRunning)
            {
                string trk = playerView != null ? playerView.CurrentTrackHeadline() : "";
                statusDisplay.InputBadge = "AURALLIS CORE PLAYER";
                statusDisplay.InputDetail = String.IsNullOrEmpty(liveInputText)
                    ? (String.IsNullOrEmpty(trk) ? L10n.T("FP64 ダイレクト再生", "FP64 Direct Playback") : trk)
                    : (String.IsNullOrEmpty(trk) ? liveInputText : (liveInputText + " · " + trk));
            }
            else if (!String.IsNullOrEmpty(liveInputText) && active)
            {
                statusDisplay.InputBadge = liveInputText;
                statusDisplay.InputDetail = preferences.Input == "asio"
                    ? L10n.T("Aurallis Core 仮想ドライバ", "Aurallis Core Virtual Driver")
                    : L10n.T("WASAPI ループバック", "WASAPI Loopback");
            }
            else if (preferences.Input == "asio")
            {
                statusDisplay.InputBadge = "VIRTUAL DRIVER";
                statusDisplay.InputDetail = L10n.T("Aurallis Core（ビットパーフェクト）", "Aurallis Core (Bit-Perfect)");
            }
            else
            {
                statusDisplay.InputBadge = "WASAPI LOOPBACK";
                statusDisplay.InputDetail = preferences.CaptureProcess
                    ? (String.IsNullOrWhiteSpace(preferences.CaptureApp) ? L10n.T("アプリ未選択", "No app selected") : preferences.CaptureApp)
                    : (preferences.CaptureEndpoint == "default" ? L10n.T("Windows 既定の再生先", "Windows Default Playback") : L10n.T("指定デバイス", "Selected Device"));
            }

            statusDisplay.OutputHeadline = FormatTargetHeadline();
            statusDisplay.OutputSubline = FormatTargetSubline();
            statusDisplay.OutputDriver = FriendlyEndpointName();

            if (!String.IsNullOrEmpty(liveBackend) && active)
                statusDisplay.EngineBackend = liveBackend;
            else
                statusDisplay.EngineBackend = (preferences.Cuda && preferences.Input == "asio")
                    ? ("GPU (" + (String.IsNullOrWhiteSpace(preferences.GpuDevice) ? "auto" : preferences.GpuDevice) + ")")
                    : "CPU FP64 FIR";

            statusDisplay.FilterInfo = (!String.IsNullOrEmpty(liveFirInfo) && active)
                ? liveFirInfo
                : preferences.One;

            string hr = preferences.SafeHeadroom ? "SafeHeadroom ON" : "SafeHeadroom OFF";
            string preSum = (active && !String.IsNullOrEmpty(livePreDspInfo)) ? livePreDspInfo : dspSettings.Summary();
            bool tubeActive = preferences.AmpEnabled && !(preferences.IsPcm && preferences.PcmMaxRate < 176400);
            var protParts = new List<string> { hr };
            if (tubeActive) protParts.Add(preferences.AmpMode);
            if (!String.IsNullOrEmpty(preSum)) protParts.Add(preSum);
            else if (!tubeActive) protParts.Add(L10n.T("Pre-DSP バイパス", "Pre-DSP Bypass"));
            statusDisplay.ProtectionInfo = String.Join(" · ", protParts);
            statusDisplay.LiveSpeedX = (active && currentStateKind == "playing") ? liveSpeedX : 0.0;
            statusDisplay.LiveGrActive = false;

            if (playerView != null)
            {
                playerView.SpectrumDisplay.SyncDelayMs = Math.Min(preferences.Buffer + 120, 7000);
                playerView.UpdateOutputSummary(FormatTargetHeadline(), playerRunning ? currentStateKind : "idle", playerRunning ? liveSpeedX : 0.0);
            }

            statusDisplay.Invalidate();
            UpdateTrayMenu();
        }

        private void SetStatus(string label, string explanation, string kind)
        {
            currentStatusLabel = label;
            currentStatusDetail = explanation;
            currentStateKind = kind;
            UpdateDisplay();
        }

        private async Task ScanDevices()
        {
            if (scanActive || active) return;
            scanActive = true;
            UpdateEnabled();
            try
            {
                var result = await Task.Run(() => engine.Scan());
                if (IsDisposed || active) return;
                devices = result;
                apps = ListApps();
                log.Write("SCAN", "Found ASIO=" + result.Drivers.Count + ", WASAPI=" + result.Endpoints.Count + ", GPU=" + result.Gpus.Count);
                populating = true;
                try { RefreshFilters(); UpdateDependent(); }
                finally { populating = false; }
            }
            catch (Exception e)
            {
                log.Write("SCAN_ERR", e.GetBaseException().Message);
                if (!IsDisposed) { SetStatus(L10n.T("検出失敗", "Scan Failed"), e.GetBaseException().Message, "error"); showIdle = false; }
            }
            finally
            {
                scanActive = false;
                if (!IsDisposed)
                {
                    if (settingsView != null) settingsView.SyncFromPreferences();
                    RefreshEnvironment();
                    UpdateEnabled();
                    UpdateDisplay();
                }
            }
        }

        private async Task ExportDiagnostics()
        {
            if (diagActive) return;
            diagActive = true;
            diagBtn.Enabled = false;
            try
            {
                string driver = preferences.Output == "native" ? preferences.Driver : "";
                bool probeDriver = !active && !String.IsNullOrWhiteSpace(driver);
                log.Write("DIAG", "Exporting diagnostic report (probeDriver=" + probeDriver + ", driver=" + driver + ")");
                string engineDiag = await Task.Run(() => engine.Diagnose(probeDriver ? driver : ""));
                var sb = new System.Text.StringBuilder();
                sb.AppendLine("========================================================================");
                sb.AppendLine("Aurallis Core Diagnostic Report");
                sb.AppendLine("========================================================================");
                sb.AppendLine("Generated     : " + DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss zzz"));
                sb.AppendLine("App Version   : " + SettingsPanel.VersionString);
                sb.AppendLine("OS            : " + Environment.OSVersion + " (64-bit OS=" + Environment.Is64BitOperatingSystem + ")");
                sb.AppendLine("App Directory : " + directory);
                sb.AppendLine("Config Path   : " + configPath);
                sb.AppendLine("Log Path      : " + log.LogPath);
                sb.AppendLine("Active Stream : " + active);
                sb.AppendLine();
                sb.AppendLine("=== Current Settings ===");
                sb.AppendLine("OutputMode    : " + preferences.OutputMode);
                sb.AppendLine("Input         : " + preferences.Input + (preferences.Input == "loopback" ? (" (process=" + preferences.CaptureProcess + ", cap=" + preferences.CaptureEndpoint + ", app=" + preferences.CaptureApp + ")") : ""));
                sb.AppendLine("Output        : " + preferences.Output);
                sb.AppendLine("ASIO Driver   : " + preferences.Driver);
                sb.AppendLine("ASIO Compat   : DsdOrder=" + preferences.AsioDsdOrder + " / BufferUnits=" + preferences.AsioBufferUnits);
                sb.AppendLine("WASAPI Out    : " + preferences.Endpoint);
                sb.AppendLine("DSD Rate      : DSD" + preferences.Rate + " / Family=" + preferences.Family + " / Mod=" + preferences.SelectedModulator);
                sb.AppendLine("PCM Settings  : MaxRate=" + preferences.PcmMaxRate + " / IntMult=" + preferences.PcmIntegerMultiple + " / Bits=" + preferences.PcmBits + " / Shaper=" + preferences.PcmShaper);
                sb.AppendLine("Filters       : 1x=" + preferences.One + " / Nx=" + preferences.Nx);
                sb.AppendLine("Tube Amp      : Enabled=" + preferences.AmpEnabled + " / Mode=" + preferences.AmpMode + " / Drive=" + preferences.AmpDrive + "% / Iron=" + preferences.AmpIron + "% / Harmonic=" + preferences.AmpHarmonic + "% / Voicing=" + preferences.AmpVoicing);
                sb.AppendLine("DSP Options   : Volume=" + preferences.VolumeDb.ToString("0.0", CultureInfo.InvariantCulture) + " dB (Muted=" + muted + ") / Buffer=" + preferences.Buffer + " ms / GPU=" + preferences.Cuda + " (" + preferences.GpuDevice + ") / SafeHeadroom=" + preferences.SafeHeadroom + " / AutoReconnect=" + preferences.AutoReconnect + " / Tray=" + preferences.MinimizeToTray + " / Startup=" + preferences.LaunchAtStartup + " / PreDSP=" + (String.IsNullOrEmpty(dspSettings.Summary()) ? "Bypass" : dspSettings.Summary()));
                sb.AppendLine("Last Args     : " + engine.LastArguments);
                sb.AppendLine("Last Error    : " + lastErrorLine);
                sb.AppendLine();
                sb.AppendLine("=== Virtual Driver Registry ===");
                sb.AppendLine(Engine.AsioRegistrySummary(directory).TrimEnd());
                sb.AppendLine();
                sb.AppendLine("=== Engine Probe (--diagnose) ===");
                if (active && !String.IsNullOrWhiteSpace(driver))
                    sb.AppendLine("(Note: ASIO hardware probe skipped while streaming is active; stop playback and re-export to probe DAC rates.)");
                sb.AppendLine(engineDiag.TrimEnd());
                sb.AppendLine();
                sb.AppendLine("=== Recent Session Log (last 300 lines) ===");
                sb.AppendLine(log.ReadTail(300));
                string reportPath = log.SaveDiagnosticReport(sb.ToString());
                log.Write("DIAG", "Saved report: " + reportPath);
                try { Process.Start("explorer.exe", "/select,\"" + reportPath + "\""); }
                catch { }
                if (!IsDisposed)
                {
                    MessageBox.Show(this,
                        L10n.T(
                            "診断レポートを保存しました。\n\n" + reportPath + "\n\n不具合報告の際は、このファイルをそのままお送りください。",
                            "Diagnostic report saved:\n\n" + reportPath + "\n\nPlease attach this file when reporting an issue."),
                        L10n.T("Aurallis Core - 診断レポート", "Aurallis Core - Diagnostic Report"),
                        MessageBoxButtons.OK, MessageBoxIcon.Information);
                }
            }
            catch (Exception ex)
            {
                log.Write("DIAG_ERR", ex.ToString());
                if (!IsDisposed)
                    MessageBox.Show(this,
                        L10n.T("診断レポートの作成に失敗しました:\n", "Failed to create diagnostic report:\n") + ex.GetBaseException().Message,
                        "Aurallis Core", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }
            finally
            {
                diagActive = false;
                if (!IsDisposed) diagBtn.Enabled = true;
            }
        }

        private static List<Choice> ListApps()
        {
            var choices = new Dictionary<string, Choice>(StringComparer.OrdinalIgnoreCase);
            foreach (var process in Process.GetProcesses())
            using (process)
            {
                try
                {
                    if (!String.IsNullOrWhiteSpace(process.MainWindowTitle) && process.ProcessName != "AurallisCore")
                        choices[process.ProcessName] = Item(process.ProcessName, process.MainWindowTitle + " (" + process.ProcessName + ")");
                }
                catch (InvalidOperationException) { }
                catch (System.ComponentModel.Win32Exception) { }
            }
            return choices.Values.OrderBy(x => x.Label, StringComparer.CurrentCultureIgnoreCase).ToList();
        }

        private static int ResolveApp(string processName)
        {
            if (String.IsNullOrWhiteSpace(processName)) return 0;
            int id = 0;
            foreach (var proc in Process.GetProcessesByName(processName))
            using (proc)
            {
                if (id != 0) continue;
                try { if (proc.MainWindowHandle != IntPtr.Zero) id = proc.Id; }
                catch (InvalidOperationException) { }
            }
            return id;
        }

        private void RefreshEnvironment()
        {
            if (active) return;
            registered = Engine.AsioRegistered(directory);
            busyAsio = preferences.Input == "asio" && Engine.AsioAlreadyInUse();
            if (!showIdle) return;
            if (busyAsio)
                SetStatus(L10n.T("ドライバ使用中", "Driver Busy"),
                    L10n.T("プレーヤーの再生と既存の変換を停止してから開始してください。", "Stop playback in your audio player before starting."), "error");
            else if (preferences.Input == "asio" && !registered)
                SetStatus(L10n.T("登録が必要", "Setup Required"),
                    L10n.T("初回のみ左下の「仮想ドライバを登録…」を実行してください。", "Click \"Register Virtual Driver…\" below for first-time setup."), "error");
            else
                SetStatus(L10n.T("停止中", "Stopped"),
                    L10n.T("設定を確認し、右下の「開始」を押してください。変更は自動で保存されます。", "Review settings and click Start. Changes are saved automatically."), "idle");
        }

        private async Task Register()
        {
            registerBtn.Enabled = false;
            try
            {
                var script = Path.Combine(directory, "Register-Driver.ps1");
                var args = "-NoProfile -ExecutionPolicy Bypass -File " + Engine.Quote(script);
                var options = new ProcessStartInfo("powershell.exe", args) {
                    Verb = "runas", UseShellExecute = true, WindowStyle = ProcessWindowStyle.Hidden,
                    WorkingDirectory = directory
                };
                int result = await Task.Run(() => {
                    using (var proc = Process.Start(options)) { proc.WaitForExit(); return proc.ExitCode; }
                });
                if (result != 0) { SetStatus(L10n.T("登録失敗", "Register Failed"), L10n.T("終了コード ", "Exit code ") + result, "error"); showIdle = false; }
            }
            catch (System.ComponentModel.Win32Exception e)
            {
                if (e.NativeErrorCode == 1223) SetStatus(L10n.T("キャンセル", "Cancelled"), L10n.T("仮想ドライバの登録を取り消しました。", "Virtual driver registration was cancelled."), "error");
                else SetStatus(L10n.T("登録失敗", "Register Failed"), e.Message, "error");
                showIdle = false;
            }
            finally
            {
                if (!IsDisposed) { RefreshEnvironment(); UpdateEnabled(); }
            }
        }

        private void OnPlayerPlayFile(string filePath)
        {
            if (String.IsNullOrWhiteSpace(filePath) || closePending) return;
            // Strict separation: Aurallis Core Player can only run when external driver is stopped
            if (active && !activePlayerSession)
            {
                if (playerView != null) playerView.SetExternalDriverRunning(true);
                return;
            }
            if (active && activePlayerSession && !stopping)
            {
                engine.SendCommand("play " + filePath);
                return;
            }
            StartSession(true, filePath);
        }

        private void StartSession(bool playerMode = false, string initialPlayerFile = null)
        {
            if (active || closePending) return;
            showIdle = true;
            RefreshEnvironment();
            if (!playerMode && preferences.Input == "asio" && (busyAsio || !registered)) return;
            if (preferences.Output == "native" && String.IsNullOrWhiteSpace(preferences.Driver))
            {
                SetStatus(L10n.T("開始できません", "Cannot Start"),
                    L10n.T("「詳細設定」から ASIOドライバ出力 を選択してください。", "Open Settings and select an ASIO Driver Output."), "error");
                showIdle = false;
                return;
            }
            if (preferences.Output != "native" && String.IsNullOrWhiteSpace(preferences.Endpoint))
            {
                SetStatus(L10n.T("開始できません", "Cannot Start"),
                    L10n.T("「詳細設定」から出力先を選択してください。", "Open Settings and select an output device."), "error");
                showIdle = false;
                return;
            }
            int pid = 0;
            if (!playerMode && preferences.Input == "loopback" && preferences.CaptureProcess)
            {
                pid = ResolveApp(preferences.CaptureApp);
                if (pid == 0)
                {
                    SetStatus(L10n.T("開始できません", "Cannot Start"),
                        L10n.T("取り込むアプリを起動し、「詳細設定」→「機器を再検出」から選択してください。", "Launch the target app, then open Settings -> Rescan Devices."), "error");
                    showIdle = false;
                    return;
                }
            }
            saveTimer.Stop();
            Save();
            active = true;
            activePlayerSession = playerMode;
            stopping = false;
            liveInputText = "";
            liveOutputHeadline = "";
            liveOutputSubline = "";
            liveBackend = "";
            liveFirInfo = "";
            livePreDspInfo = dspSettings.Summary();
            lastErrorLine = "";
            liveSpeedX = 0.0;
            SetStatus(L10n.T("準備中", "Starting"),
                L10n.T("選択した設定で変換エンジンを起動しています…", "Starting real-time audio engine with current settings…"), "waiting");
            UpdateEnabled();
            try
            {
                string predspPath = DspPresetStore.WriteEngineConfig(dspSettings);
                engine.Start(preferences, pid, muted, predspPath, playerMode);
                log.Write("START", "Args: " + engine.LastArguments);
                if (playerMode && !String.IsNullOrWhiteSpace(initialPlayerFile))
                    engine.SendCommand("play " + initialPlayerFile);
            }
            catch (Exception e)
            {
                lastErrorLine = e.GetBaseException().Message;
                log.Write("START_ERR", lastErrorLine);
                SetStatus(L10n.T("開始失敗", "Start Failed"), lastErrorLine, "error");
                OnEngineExit(1);
            }
        }

        private void StopSession()
        {
            if (!active) return;
            if (stopping)
            {
                if (DateTime.UtcNow - requestedStop > TimeSpan.FromSeconds(7) &&
                    MessageBox.Show(this,
                        L10n.T("変換エンジンを強制終了しますか？", "Force-terminate the audio engine?"),
                        "Aurallis Core", MessageBoxButtons.YesNo, MessageBoxIcon.Warning) == DialogResult.Yes)
                    engine.ForceStop();
                return;
            }
            stopping = true;
            requestedStop = DateTime.UtcNow;
            SetStatus(L10n.T("停止中…", "Stopping…"),
                L10n.T("DAC の出力と変換エンジンを終了しています。", "Closing DAC output and shutting down engine."), "waiting");
            UpdateEnabled();
            engine.RequestStop();
        }

        private void CloseWindow(object sender, FormClosingEventArgs e)
        {
            if (preferences.MinimizeToTray && !exitRequested && e.CloseReason == CloseReason.UserClosing)
            {
                e.Cancel = true;
                HideToTray(true);
                return;
            }
            if (active)
            {
                e.Cancel = true;
                exitRequested = true;
                closePending = true;
                if (!stopping) StopSession();
                return;
            }
            SystemEvents.PowerModeChanged -= OnPowerModeChanged;
            if (mouseBackFilter != null) { Application.RemoveMessageFilter(mouseBackFilter); mouseBackFilter = null; }
            saveTimer.Stop();
            healthTimer.Stop();
            Save();
            try { DspPresetStore.Write(dspSettings); } catch { }
            trayIcon.Visible = false;
            trayIcon.Dispose();
            trayMenu.Dispose();
            engine.Dispose();
            saveTimer.Dispose();
            healthTimer.Dispose();
            if (!String.IsNullOrEmpty(pendingUpdateZip))
            {
                try { GitHubUpdater.LaunchSelfUpdateScript(pendingUpdateZip, directory, Process.GetCurrentProcess().Id); }
                catch (Exception ex) { log.Write("UPDATE_ERR", ex.ToString()); }
            }
        }

        private void ParseTelemetryLine(string line)
        {
            // Example DSD: "PCM 44100 Hz -> DSD256 / 44100 Hz family | CPU FP64 FIR"
            // Example PCM: "PCM 44100 Hz -> PCM 705600 Hz / 32-bit (shaper-15) | CPU FP64 FIR"
            if (line.StartsWith("PCM ", StringComparison.Ordinal))
            {
                var pipeParts = line.Split(new[] { " | " }, StringSplitOptions.None);
                string route = pipeParts[0];
                if (pipeParts.Length >= 2) liveBackend = pipeParts[1].Trim();
                var arrowParts = route.Split(new[] { " -> " }, StringSplitOptions.None);
                if (arrowParts.Length == 2)
                {
                    liveInputText = FormatHz(arrowParts[0].Trim());
                    string dst = arrowParts[1].Trim();
                    var slashParts = dst.Split(new[] { " / " }, StringSplitOptions.None);
                    liveOutputHeadline = FormatHz(slashParts[0].Trim());
                    liveOutputSubline = slashParts.Length >= 2
                        ? (L10n.IsJapanese ? slashParts[1].Trim().Replace(" Hz family", " Hz系") : slashParts[1].Trim())
                        : "";
                }
                UpdateDisplay();
                return;
            }
            if (line.StartsWith("FIR backend changed to ", StringComparison.Ordinal))
            {
                liveBackend = line.Substring(23).Trim();
                UpdateDisplay();
                return;
            }
            if (line.StartsWith("FIR ", StringComparison.Ordinal))
            {
                liveFirInfo = line.Substring(4).Replace(" | look-ahead ", " · ");
                UpdateDisplay();
                return;
            }
        }

        private static string FormatHz(string text)
        {
            if (text.StartsWith("PCM ", StringComparison.Ordinal) && text.EndsWith(" Hz", StringComparison.Ordinal))
            {
                string num = text.Substring(4, text.Length - 7).Trim();
                double hz;
                if (Double.TryParse(num, NumberStyles.Integer, CultureInfo.InvariantCulture, out hz) && hz >= 1000)
                    return "PCM " + (hz / 1000.0).ToString("0.#", CultureInfo.InvariantCulture) + " kHz";
            }
            return text;
        }

        private void OnEngineLine(string line, bool error)
        {
            if (line == null) return;
            if (error)
            {
                var trimmed = line.Trim();
                if (trimmed.Length == 0) return;
                log.Write("ERR", trimmed);
                lastErrorLine = trimmed;
                if (!stopping)
                {
                    showIdle = false;
                    SetStatus(L10n.T("確認が必要", "Attention"), Explain(trimmed), "error");
                }
                return;
            }
            if (!String.IsNullOrWhiteSpace(line) && line.StartsWith("@spec\t", StringComparison.Ordinal))
            {
                if (active && !stopping) ParseSpectrumLine(line);
                return;
            }
            if (!String.IsNullOrWhiteSpace(line) && line.StartsWith("@predsp\t", StringComparison.Ordinal))
            {
                livePreDspInfo = line.Substring(8).Trim();
                UpdateDisplay();
                return;
            }
            if (!String.IsNullOrWhiteSpace(line) && line.StartsWith("@speed\t", StringComparison.Ordinal))
            {
                double spd;
                if (active && !stopping && Double.TryParse(line.Substring(7).Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out spd) && spd > 0.0)
                {
                    liveSpeedX = spd;
                    if (currentStateKind == "playing")
                    {
                        statusDisplay.LiveSpeedX = liveSpeedX;
                        statusDisplay.Invalidate();
                        if (playerView != null) playerView.UpdateOutputSummary(FormatTargetHeadline(), currentStateKind, liveSpeedX);
                    }
                }
                return;
            }
            if (!String.IsNullOrWhiteSpace(line) && line.StartsWith("@track\t", StringComparison.Ordinal))
            {
                if (active && playerView != null)
                {
                    var parts = line.Substring(7).Trim().Split(',');
                    int sr = 0, ch = 0, bits = 0; double dur = 0.0;
                    if (parts.Length >= 5)
                    {
                        Int32.TryParse(parts[0], out sr);
                        Int32.TryParse(parts[1], out ch);
                        Int32.TryParse(parts[2], out bits);
                        Double.TryParse(parts[3], NumberStyles.Float, CultureInfo.InvariantCulture, out dur);
                        playerView.OnEngineTrackOpened(sr, ch, bits, dur, parts[4]);
                    }
                }
                return;
            }
            if (!String.IsNullOrWhiteSpace(line) && line.StartsWith("@pos\t", StringComparison.Ordinal))
            {
                if (active && playerView != null)
                {
                    var parts = line.Substring(5).Trim().Split(',');
                    double pos = 0.0, dur = 0.0; int playing = 0;
                    if (parts.Length >= 3 &&
                        Double.TryParse(parts[0], NumberStyles.Float, CultureInfo.InvariantCulture, out pos) &&
                        Double.TryParse(parts[1], NumberStyles.Float, CultureInfo.InvariantCulture, out dur) &&
                        Int32.TryParse(parts[2], out playing))
                    {
                        playerView.OnEnginePosition(pos, dur, playing != 0);
                    }
                }
                return;
            }
            if (!String.IsNullOrWhiteSpace(line) && line.StartsWith("@eof\t", StringComparison.Ordinal))
            {
                if (active && !stopping && playerView != null) playerView.OnEngineTrackEof();
                return;
            }
            if (!String.IsNullOrWhiteSpace(line) && line.StartsWith("@playerr\t", StringComparison.Ordinal))
            {
                string msg = line.Substring(9).Trim();
                log.Write("PLAY_ERR", msg);
                if (playerView != null) playerView.OnEnginePlayError(msg);
                return;
            }
            if (!String.IsNullOrWhiteSpace(line)) log.Write("OUT", line.TrimEnd());
            if (!active) return;
            if (line.StartsWith("@bridge\t", StringComparison.Ordinal))
            {
                if (stopping) return;
                switch (line.Substring(8))
                {
                    case "waiting":
                        liveInputText = "";
                        liveOutputHeadline = "";
                        liveOutputSubline = "";
                        liveSpeedX = 0.0;
                        spectrumDisplay.Reset();
                        if (playerView != null) playerView.SpectrumDisplay.Reset();
                        SetStatus(L10n.T("入力待機", "Standby"), activePlayerSession
                            ? L10n.T("PLAYER 画面から曲を選んで再生してください。", "Select a track in the PLAYER view to start playback.")
                            : (preferences.Input == "asio"
                                ? L10n.T("プレーヤーの出力先で「Aurallis Core」を選び、再生してください。", "Select \"Aurallis Core\" ASIO output in your music player and start playback.")
                                : L10n.T("選択した取り込み元で音声を再生してください。", "Start playing audio from the selected capture source.")), "waiting");
                        break;
                    case "buffering":
                        SetStatus(L10n.T("バッファ中", "Buffering"),
                            L10n.T("初期バッファを充填しています…", "Filling initial audio buffer…"), "buffering");
                        break;
                    case "playing":
                        SetStatus(L10n.T("出力中", "Playing"),
                            L10n.T("リアルタイム高精細変換が稼働しています。", "Real-time high-precision audio processing is active."), "playing");
                        break;
                    case "reconnecting":
                        liveInputText = "";
                        liveOutputHeadline = "";
                        liveOutputSubline = "";
                        liveSpeedX = 0.0;
                        spectrumDisplay.Reset();
                        if (playerView != null) playerView.SpectrumDisplay.Reset();
                        SetStatus(L10n.T("再接続待機", "Reconnecting"),
                            L10n.T("DAC の電源オンまたは USB 再接続を待機しています…（復帰すると自動で再開します）",
                                   "Waiting for DAC power-on or USB reconnection… (will resume automatically)"), "reconnecting");
                        break;
                }
                return;
            }
            ParseTelemetryLine(line);
        }

        private void ParseSpectrumLine(string line)
        {
            // Format: "@spec\tdelayMs,L,R,b0,b1,...,b31[,dbLx10,dbRx10,ovrMask]"
            var parts = line.Substring(6).Split(',');
            int offset = 0;
            int delayMs = -1;
            if (parts.Length >= 35)
            {
                if (Int32.TryParse(parts[0], out delayMs)) offset = 1;
                else return;
            }
            else if (parts.Length < 34) return;

            int lVal, rVal;
            if (!Int32.TryParse(parts[offset], out lVal) || !Int32.TryParse(parts[offset + 1], out rVal)) return;
            for (int i = 0; i < 32; i++)
            {
                int v;
                spectrumScratch[i] = Int32.TryParse(parts[offset + 2 + i], out v) ? (v / 99f) : 0f;
            }
            float dbL = -99.9f, dbR = -99.9f;
            int ovrMask = 0;
            int extIdx = offset + 34;
            if (parts.Length >= extIdx + 3)
            {
                int dl, dr, om;
                if (Int32.TryParse(parts[extIdx], out dl)) dbL = dl / 10f;
                if (Int32.TryParse(parts[extIdx + 1], out dr)) dbR = dr / 10f;
                if (Int32.TryParse(parts[extIdx + 2], out om)) ovrMask = om;
            }
            spectrumDisplay.PushFrame(lVal / 99f, rVal / 99f, spectrumScratch, delayMs, dbL, dbR, ovrMask);
            if (playerView != null && activePlayerSession)
                playerView.SpectrumDisplay.PushFrame(lVal / 99f, rVal / 99f, spectrumScratch, delayMs, dbL, dbR, ovrMask);
        }

        private static string Explain(string error)
        {
            var clean = (error ?? "").Trim();
            if (clean.StartsWith("Aurallis Core:", StringComparison.OrdinalIgnoreCase))
                clean = clean.Substring(14).Trim();
            if (clean.IndexOf("Check Native DSD rate", StringComparison.OrdinalIgnoreCase) >= 0 ||
                clean.IndexOf("Set Native DSD rate", StringComparison.OrdinalIgnoreCase) >= 0 ||
                clean.IndexOf("No ASIO clock at requested DSD rate", StringComparison.OrdinalIgnoreCase) >= 0 ||
                clean.IndexOf("different DSD rate", StringComparison.OrdinalIgnoreCase) >= 0)
                return L10n.T(
                    "DACがこのDSDレートまたは系統に非対応です（レートを下げるか「44.1 kHz系に固定」をお試しください）。[",
                    "DAC does not support this DSD rate/family (try lowering rate or locking to 44.1 kHz family). [") + clean + "]";
            if (clean.IndexOf("Set Native DSD mode", StringComparison.OrdinalIgnoreCase) >= 0 ||
                clean.IndexOf("rejected Native DSD", StringComparison.OrdinalIgnoreCase) >= 0 ||
                clean.IndexOf("remained outside Native DSD", StringComparison.OrdinalIgnoreCase) >= 0 ||
                clean.IndexOf("changed to non-DSD", StringComparison.OrdinalIgnoreCase) >= 0 ||
                clean.IndexOf("Unsupported ASIO Native DSD packing", StringComparison.OrdinalIgnoreCase) >= 0)
                return L10n.T(
                    "このASIOドライバでNative DSDを開始できませんでした（DoPまたはPCMモードをお試しください）。[",
                    "Could not start Native DSD on this ASIO driver (try DoP or PCM mode). [") + clean + "]";
            if (clean.IndexOf("ASIO init failed", StringComparison.OrdinalIgnoreCase) >= 0)
                return L10n.T(
                    "ASIOドライバの初期化に失敗しました（他アプリが使用中か、DACの接続・電源を確認してください）。[",
                    "ASIO driver initialization failed (check if another app holds the DAC or verify USB/power). [") + clean + "]";
            if (clean.IndexOf("No device is connected", StringComparison.OrdinalIgnoreCase) >= 0 ||
                clean.Contains("ASIO channels") || clean.Contains("No ASIO clock"))
                return L10n.T(
                    "DACのUSB接続と動作モードを確認してください。[",
                    "Check DAC USB connection and input mode. [") + clean + "]";
            if (clean.Contains("shared memory"))
                return L10n.T(
                    "以前のドライバをプレーヤーが使用中です。再生を止め、必要なら出力先を選び直してください。",
                    "A music player is still holding the virtual driver. Stop playback and reselect the output device.");
            if (clean.Contains("DoP carrier"))
                return L10n.T(
                    "DACがこのDoPレートを公開していません。レートを下げるか、Native ASIOを選択してください。",
                    "DAC does not expose this DoP rate. Lower the DSD rate or use Native ASIO.");
            return clean.Length > 0 ? clean : L10n.T(
                "変換エンジンからエラーが返りました（「診断レポートを保存」で詳細を確認できます）。",
                "Engine returned an error (use Save Diagnostic Report for details).");
        }

        private void OnEngineExit(int code)
        {
            log.Write("EXIT", "Engine exited with code " + code + (String.IsNullOrEmpty(lastErrorLine) ? "" : " | lastErr=" + lastErrorLine));
            engine.Dispose();
            bool wasPlayer = activePlayerSession;
            active = false;
            activePlayerSession = false;
            stopping = false;
            liveInputText = "";
            liveOutputHeadline = "";
            liveOutputSubline = "";
            liveBackend = "";
            liveFirInfo = "";
            liveSpeedX = 0.0;
            spectrumDisplay.Reset();
            if (playerView != null) playerView.OnEngineStopped();
            if (closePending) { Close(); return; }
            if (!String.IsNullOrEmpty(pendingPlayerFile))
            {
                string nextFile = pendingPlayerFile;
                pendingPlayerFile = "";
                StartSession(true, nextFile);
                return;
            }
            if (wasPlayer && code == 0) showIdle = true;
            showIdle = code == 0;
            if (code != 0)
            {
                if (!String.IsNullOrEmpty(lastErrorLine))
                    SetStatus(L10n.T("確認が必要", "Attention"), Explain(lastErrorLine), "error");
                else if (currentStateKind != "error")
                    SetStatus(L10n.T("確認が必要", "Attention"),
                        L10n.T("変換エンジンが終了しました（終了コード " + code + "）。", "Audio engine exited unexpectedly (exit code " + code + ")."), "error");
            }
            RefreshEnvironment();
            UpdateEnabled();
            UpdateDisplay();
        }

        private void Post(Action action)
        {
            if (IsDisposed || !IsHandleCreated) return;
            try { BeginInvoke(action); }
            catch (InvalidOperationException) { }
        }
    }
}

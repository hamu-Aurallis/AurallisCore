using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace AurallisCore.Desktop
{
    internal sealed class SettingsPanel : Panel
    {
        internal const string VersionString = "1.2.6";
        private const string GitHubUrl = "https://github.com/hamu-Aurallis/AurallisCore";
        private const string BoothUrl = "https://hamu-aurallis.booth.pm/";

        private sealed class DarkTabButton : Control
        {
            private bool activeTab;
            private bool hovered;

            internal DarkTabButton(string name)
            {
                Name = name;
                DoubleBuffered = true;
                Cursor = Cursors.Hand;
                Font = AurallisTheme.UiBoldFont(9.2f);
                TabStop = true;
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw |
                         ControlStyles.Selectable | ControlStyles.SupportsTransparentBackColor, true);
                BackColor = Color.Transparent;
            }

            internal bool Active
            {
                get { return activeTab; }
                set { if (activeTab != value) { activeTab = value; Invalidate(); } }
            }

            protected override void OnTextChanged(EventArgs e) { base.OnTextChanged(e); Invalidate(); }
            protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
            protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; Invalidate(); }

            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
                float s = AurallisTheme.DpiScale(g);

                Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgChassis;
                g.Clear(parentBg);

                var rect = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
                Color bg = activeTab ? Color.FromArgb(26, 33, 47) : (hovered ? Color.FromArgb(20, 26, 38) : Color.FromArgb(14, 18, 26));
                Color border = activeTab ? Color.FromArgb(90, AurallisTheme.Gold) : AurallisTheme.BorderSubtle;
                Color fg = activeTab ? AurallisTheme.GoldBright : (hovered ? AurallisTheme.TextPrimary : AurallisTheme.TextSecondary);

                using (var path = AurallisTheme.RoundedRect(rect, 7f * s))
                using (var fill = new SolidBrush(bg))
                using (var pen = new Pen(border, 1f))
                {
                    g.FillPath(fill, path);
                    g.DrawPath(pen, path);
                }

                if (activeTab)
                {
                    int barPad = AurallisTheme.S(14f, s);
                    float barH = Math.Max(2f, 2.2f * s);
                    using (var gp = new SolidBrush(AurallisTheme.Gold))
                        g.FillRectangle(gp, barPad, Height - barH - 1f, Math.Max(10, Width - barPad * 2), barH);
                }

                TextRenderer.DrawText(g, Text, Font, new Rectangle(8, 0, Math.Max(10, Width - 16), Height), fg,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
            }
        }

        private sealed class AboutBannerPanel : Control
        {
            internal string Subtitle = "";

            internal AboutBannerPanel()
            {
                DoubleBuffered = true;
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
                float s = AurallisTheme.DpiScale(g);

                Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgChassis;
                g.Clear(parentBg);

                var rect = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
                using (var path = AurallisTheme.RoundedRect(rect, 10f * s))
                using (var bg = new LinearGradientBrush(rect, Color.FromArgb(13, 18, 28), AurallisTheme.BgOled, LinearGradientMode.Vertical))
                using (var border = new Pen(AurallisTheme.BorderOled, 1.1f))
                {
                    g.FillPath(bg, path);
                    g.DrawPath(border, path);
                }

                int gpad = AurallisTheme.S(24f, s);
                using (var glow = new LinearGradientBrush(new RectangleF(gpad, 1f, Math.Max(40f, Width - gpad * 2f), 2f),
                    Color.FromArgb(0, AurallisTheme.Gold), Color.FromArgb(140, AurallisTheme.Gold), LinearGradientMode.Horizontal))
                {
                    var blend = new ColorBlend(3);
                    blend.Colors = new[] { Color.FromArgb(0, AurallisTheme.Gold), Color.FromArgb(160, AurallisTheme.Gold), Color.FromArgb(0, AurallisTheme.Gold) };
                    blend.Positions = new[] { 0f, 0.5f, 1f };
                    glow.InterpolationColors = blend;
                    using (var pen = new Pen(glow, Math.Max(1.5f, 1.5f * s)))
                        g.DrawLine(pen, gpad, 1.5f, Width - gpad, 1.5f);
                }

                float emSz = Math.Min(Height - 16f * s, 44f * s);
                float emX = 20f * s;
                float emY = (Height - emSz) / 2f;
                var emRect = new RectangleF(emX, emY, emSz, emSz);
                using (var ep = AurallisTheme.RoundedRect(emRect, 10f * s))
                using (var ebg = new LinearGradientBrush(emRect, Color.FromArgb(30, 38, 54), Color.FromArgb(10, 13, 20), 50f))
                using (var epen = new Pen(AurallisTheme.Gold, Math.Max(1.4f, 1.7f * s)))
                {
                    g.FillPath(ebg, ep);
                    g.DrawPath(epen, ep);
                }
                using (var ap = new Pen(AurallisTheme.GoldBright, Math.Max(2.0f, 2.5f * s)))
                {
                    ap.StartCap = LineCap.Round;
                    ap.EndCap = LineCap.Round;
                    ap.LineJoin = LineJoin.Round;
                    float cx = emX + emSz * 0.5f;
                    float topY = emY + emSz * 0.24f;
                    float botY = emY + emSz * 0.74f;
                    float lx = emX + emSz * 0.30f;
                    float rx = emX + emSz * 0.70f;
                    float by = emY + emSz * 0.58f;
                    g.DrawLine(ap, lx, botY, cx, topY);
                    g.DrawLine(ap, cx, topY, rx, botY);
                    g.DrawLine(ap, emX + emSz * 0.38f, by, emX + emSz * 0.62f, by);
                }

                int textX = (int)Math.Round(emX + emSz + 16f * s);
                int textW = Math.Max(120, Width - textX - AurallisTheme.S(20f, s));

                using (var brandGold = AurallisTheme.DisplayFont(14.5f, FontStyle.Bold))
                using (var brandWhite = AurallisTheme.DisplayFont(14.5f, FontStyle.Regular))
                using (var verFont = AurallisTheme.MonoFont(8.4f, FontStyle.Bold))
                using (var subFont = AurallisTheme.UiFont(8.8f))
                {
                    const string leftW = "A U R A L L I S";
                    const string rightW = "C O R E";
                    string verBadge = "v" + VersionString;

                    var sz1 = TextRenderer.MeasureText(g, leftW, brandGold, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);
                    var sz2 = TextRenderer.MeasureText(g, rightW, brandWhite, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);
                    var szV = TextRenderer.MeasureText(g, verBadge, verFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);
                    int subH = AurallisTheme.LineHeight(g, subFont);

                    int totalH = sz1.Height + AurallisTheme.S(4f, s) + subH;
                    int y0 = Math.Max(AurallisTheme.S(8f, s), (Height - totalH) / 2);

                    TextRenderer.DrawText(g, leftW, brandGold, new Rectangle(textX, y0, sz1.Width + 4, sz1.Height + 2),
                        AurallisTheme.GoldBright, TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);

                    int divX = textX + sz1.Width + AurallisTheme.S(10f, s);
                    int divH = Math.Max(AurallisTheme.S(14f, s), sz1.Height - AurallisTheme.S(8f, s));
                    using (var vpen = new Pen(Color.FromArgb(72, AurallisTheme.Gold), Math.Max(1.2f, 1.2f * s)))
                        g.DrawLine(vpen, divX, y0 + (sz1.Height - divH) / 2, divX, y0 + (sz1.Height + divH) / 2);

                    int rx = divX + AurallisTheme.S(11f, s);
                    TextRenderer.DrawText(g, rightW, brandWhite, new Rectangle(rx, y0, sz2.Width + 4, sz2.Height + 2),
                        AurallisTheme.TextPrimary, TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);

                    int px = rx + sz2.Width + AurallisTheme.S(14f, s);
                    int pillW = szV.Width + AurallisTheme.S(14f, s);
                    int pillH = szV.Height + AurallisTheme.S(5f, s);
                    int pillY = y0 + (sz1.Height - pillH) / 2;
                    var pill = new RectangleF(px, pillY, pillW, pillH);
                    using (var pPath = AurallisTheme.RoundedRect(pill, 5f * s))
                    using (var pFill = new SolidBrush(AurallisTheme.GoldDarkBg))
                    using (var pPen = new Pen(AurallisTheme.Gold, 1f))
                    {
                        g.FillPath(pFill, pPath);
                        g.DrawPath(pPen, pPath);
                    }
                    TextRenderer.DrawText(g, verBadge, verFont, new Rectangle(px, pillY, pillW, pillH), AurallisTheme.GoldBright,
                        TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);

                    int subY = y0 + sz1.Height + AurallisTheme.S(4f, s);
                    TextRenderer.DrawText(g, Subtitle, subFont, new Rectangle(textX, subY, textW, subH + 4),
                        AurallisTheme.TextSecondary, TextFormatFlags.Left | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
                }
            }
        }

        private readonly Preferences preferences;
        private readonly string appDirectory;
        private readonly Func<Devices> getDevices;
        private readonly Func<List<Choice>> getApps;
        private readonly Func<bool> isLocked;
        private readonly Func<Task> rescanAction;
        private readonly Action<bool> onChanged; // bool languageChanged
        private readonly Action<string> onTriggerSelfUpdate;

        // Top 2-tab bar (Settings | About & Updates) + Rescan button on Tab 0
        private Panel tabBar;
        private Action layoutTabBarAction;
        private readonly DarkTabButton settingsTabBtn = new DarkTabButton("TabSettings");
        private readonly DarkTabButton aboutTabBtn = new DarkTabButton("TabAbout");
        private readonly DarkButton rescanBtn = new DarkButton("Refresh", "", false);
        private TableLayoutPanel settingsPage;
        private TableLayoutPanel aboutPage;
        private int activeTabIndex;

        // Settings cards & controls
        private DarkCard ioCard;
        private DarkCard engCard;
        private readonly DarkComboBox input = new DarkComboBox("Input");
        private readonly DarkComboBox sourceMode = new DarkComboBox("SourceMode");
        private readonly DarkComboBox source = new DarkComboBox("Source");
        private readonly DarkComboBox output = new DarkComboBox("Output");
        private readonly DarkComboBox endpoint = new DarkComboBox("Endpoint");
        private readonly DarkComboBox family = new DarkComboBox("Family");
        private readonly DarkComboBox pcmBits = new DarkComboBox("PcmBits");
        private readonly DarkCheckBox pcmInteger = new DarkCheckBox("PcmIntegerMultiple", "");
        private readonly DarkComboBox asioDsdOrder = new DarkComboBox("AsioDsdOrder");
        private readonly DarkComboBox asioBufferUnits = new DarkComboBox("AsioBufferUnits");
        private readonly DarkStepper buffer = new DarkStepper("Buffer", 150, 2500, 50, " ms");
        private readonly DarkComboBox gpuDevice = new DarkComboBox("GpuDevice");
        private readonly DarkComboBox trellisSegments = new DarkComboBox("TrellisSegments");
        private readonly DarkComboBox language = new DarkComboBox("Language");
        private readonly DarkCheckBox gpuToggle = new DarkCheckBox("Cuda", "");
        private readonly DarkCheckBox headroom = new DarkCheckBox("SafeHeadroom", "");
        private readonly DarkCheckBox autoStart = new DarkCheckBox("AutoStart", "");
        private readonly DarkCheckBox autoReconnect = new DarkCheckBox("AutoReconnect", "");
        private readonly DarkCheckBox minimizeToTray = new DarkCheckBox("MinimizeToTray", "");
        private readonly DarkCheckBox launchAtStartup = new DarkCheckBox("LaunchAtStartup", "");
        private readonly DarkCheckBox playerUnlimitedTracks = new DarkCheckBox("PlayerUnlimitedTracks", "");

        private readonly Label inputLabel = FieldLabel("");
        private readonly Label outputLabel = FieldLabel("");
        private readonly Label sourceModeLabel = FieldLabel("");
        private readonly Label endpointLabel = FieldLabel("");
        private readonly Label sourceLabel = FieldLabel("");
        private readonly Label familyLabel = FieldLabel("");
        private readonly Label pcmBitsLabel = FieldLabel("");
        private readonly Label asioDsdOrderLabel = FieldLabel("");
        private readonly Label asioBufferUnitsLabel = FieldLabel("");
        private readonly Label bufferLabel = FieldLabel("");
        private readonly Label gpuDeviceLabel = FieldLabel("");
        private readonly Label trellisSegmentsLabel = FieldLabel("");
        private readonly Label languageLabel = FieldLabel("");
        private readonly Label lockBanner = new Label();

        // About, Updates & Support controls
        private readonly AboutBannerPanel aboutBanner = new AboutBannerPanel();
        private DarkCard updateCard;
        private readonly Label updateStatusLabel = new Label();
        private readonly DarkButton checkUpdateBtn = new DarkButton("CheckUpdate", "", false);
        private readonly DarkButton applyUpdateBtn = new DarkButton("ApplyUpdate", "", true);
        private readonly DarkCheckBox checkStartupToggle = new DarkCheckBox("CheckUpdatesOnStartup", "");
        private Action layoutUpdAction;
        private UpdateInfo latestUpdate;
        private bool updateBusy;

        private DarkCard supportCard;
        private DarkCard licenseCard;
        private readonly Label supportDesc = new Label();
        private readonly Label boothUrlLabel = new Label();
        private readonly DarkButton boothBtn = new DarkButton("OpenBooth", "", true);
        private readonly DarkButton githubBtn = new DarkButton("OpenGitHub", "", false);
        private readonly Label licenseDesc = new Label();

        private bool populating;
        private bool scanning;

        internal SettingsPanel(
            Preferences preferences,
            string appDirectory,
            Func<Devices> getDevices,
            Func<List<Choice>> getApps,
            Func<bool> isLocked,
            Func<Task> rescanAction,
            Action<bool> onChanged,
            Action<string> onTriggerSelfUpdate)
        {
            this.preferences = preferences;
            this.appDirectory = appDirectory;
            this.getDevices = getDevices;
            this.getApps = getApps;
            this.isLocked = isLocked;
            this.rescanAction = rescanAction;
            this.onChanged = onChanged;
            this.onTriggerSelfUpdate = onTriggerSelfUpdate;

            Name = "AurallisSettingsPanel";
            Dock = DockStyle.Fill;
            BackColor = AurallisTheme.BgChassis;
            ForeColor = AurallisTheme.TextPrimary;
            Font = AurallisTheme.UiFont(9.2f);
            DoubleBuffered = true;

            Compose();
            ApplyLanguage();
            SyncFromPreferences();
            RefreshUpdateStatus();
            SelectTab(0);
            Bind();
        }

        internal void SetCachedUpdate(UpdateInfo info)
        {
            latestUpdate = info;
            if (!IsDisposed) RefreshUpdateStatus();
        }

        internal void SelectTab(int index)
        {
            activeTabIndex = index == 1 ? 1 : 0;
            settingsTabBtn.Active = (activeTabIndex == 0);
            aboutTabBtn.Active = (activeTabIndex == 1);
            settingsPage.Visible = (activeTabIndex == 0);
            aboutPage.Visible = (activeTabIndex == 1);
            rescanBtn.Visible = (activeTabIndex == 0);
            lockBanner.Visible = (activeTabIndex == 0 && isLocked());
            if (layoutTabBarAction != null) layoutTabBarAction();
            if (activeTabIndex == 1 && layoutUpdAction != null) layoutUpdAction();
        }

        internal void Relayout()
        {
            if (layoutTabBarAction != null) layoutTabBarAction();
            if (layoutUpdAction != null) layoutUpdAction();
            PerformLayout();
        }

        private static Label FieldLabel(string text)
        {
            return new Label {
                Text = text,
                ForeColor = Color.FromArgb(164, 178, 200),
                Font = AurallisTheme.UiFont(8.7f),
                AutoSize = true,
                Margin = new Padding(0, 0, 0, 2)
            };
        }

        private static TableLayoutPanel MakeGrid(int cols)
        {
            var t = new TableLayoutPanel {
                ColumnCount = cols,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            for (int i = 0; i < cols; i++)
                t.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f / cols));
            return t;
        }

        private void AddField(TableLayoutPanel grid, int col, int row, Control editor, Label lbl)
        {
            var cell = new Panel {
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = new Padding(col == 0 ? 0 : 12, 0, col == 0 ? 12 : 0, 2)
            };
            lbl.Location = new Point(0, 0);
            editor.Dock = DockStyle.None;
            editor.Location = new Point(0, 20);
            editor.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
            editor.Width = cell.Width;
            cell.Controls.Add(lbl);
            cell.Controls.Add(editor);
            Action syncCell = () => {
                if (cell.ClientSize.Width <= 0) return;
                int ly = Math.Max(16, lbl.PreferredHeight + 2);
                editor.Location = new Point(0, ly);
                editor.Width = Math.Max(40, cell.ClientSize.Width);
                if (!(editor is ComboBox))
                {
                    int targetH = input.Height > 0 ? input.Height : Math.Max(26, cell.ClientSize.Height - ly - 2);
                    editor.Height = Math.Min(targetH, Math.Max(24, cell.ClientSize.Height - ly));
                }
            };
            cell.Resize += (s, e) => syncCell();
            cell.Layout += (s, e) => syncCell();
            grid.Controls.Add(cell, col, row);
        }

        private static void OpenExternalUrl(string url)
        {
            try { Process.Start(new ProcessStartInfo(url) { UseShellExecute = true }); }
            catch { }
        }

        private void Compose()
        {
            var root = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 3,
                Dock = DockStyle.Fill,
                Padding = new Padding(20, 10, 20, 8),
                BackColor = AurallisTheme.BgChassis,
                Margin = Padding.Empty
            };
            root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 42f));  // 2-tab bar (+ Rescan on Tab 0)
            root.RowStyles.Add(new RowStyle(SizeType.AutoSize));       // Lock banner
            root.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));  // Page host
            Controls.Add(root);

            tabBar = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = new Padding(0, 0, 0, 6) };
            rescanBtn.Font = AurallisTheme.UiBoldFont(8.7f);
            tabBar.Controls.Add(settingsTabBtn);
            tabBar.Controls.Add(aboutTabBtn);
            tabBar.Controls.Add(rescanBtn);
            Action layoutTabs = () => {
                if (tabBar.ClientSize.Width <= 0) return;
                float sc = 1f;
                using (var g = tabBar.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int w = tabBar.ClientSize.Width;
                int h = tabBar.ClientSize.Height;
                int gap = AurallisTheme.S(8f, sc);
                if (rescanBtn.Visible)
                {
                    int rw = AurallisTheme.S(L10n.IsJapanese ? 132f : 144f, sc);
                    int avail = Math.Max(120, w - rw - gap * 2);
                    int tw = avail / 2;
                    settingsTabBtn.SetBounds(0, 0, tw, h);
                    aboutTabBtn.SetBounds(tw + gap, 0, avail - tw, h);
                    rescanBtn.SetBounds(w - rw, 0, rw, h);
                }
                else
                {
                    int tw = Math.Max(60, (w - gap) / 2);
                    settingsTabBtn.SetBounds(0, 0, tw, h);
                    aboutTabBtn.SetBounds(tw + gap, 0, Math.Max(60, w - tw - gap), h);
                }
            };
            layoutTabBarAction = layoutTabs;
            tabBar.Resize += (s, e) => layoutTabs();
            tabBar.Layout += (s, e) => layoutTabs();
            root.Controls.Add(tabBar, 0, 0);

            lockBanner.ForeColor = AurallisTheme.Amber;
            lockBanner.BackColor = AurallisTheme.AmberBg;
            lockBanner.Font = AurallisTheme.UiFont(8.5f);
            lockBanner.AutoSize = false;
            lockBanner.Height = 26;
            lockBanner.Dock = DockStyle.Top;
            lockBanner.TextAlign = ContentAlignment.MiddleCenter;
            lockBanner.Margin = new Padding(0, 0, 0, 6);
            lockBanner.Visible = false;
            root.Controls.Add(lockBanner, 0, 1);

            var pageHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            ComposeSettingsPage();
            ComposeAboutPage();
            pageHost.Controls.Add(settingsPage);
            pageHost.Controls.Add(aboutPage);
            root.Controls.Add(pageHost, 0, 2);
        }

        private void ComposeSettingsPage()
        {
            settingsPage = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 2,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            settingsPage.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            settingsPage.RowStyles.Add(new RowStyle(SizeType.Percent, 50f));
            settingsPage.RowStyles.Add(new RowStyle(SizeType.Percent, 50f));

            foreach (var box in new[] { input, sourceMode, source, output, endpoint, family, pcmBits, asioDsdOrder, asioBufferUnits, gpuDevice, trellisSegments, language })
            {
                box.Font = AurallisTheme.UiFont(9.0f);
                box.ItemHeight = 22;
            }

            ioCard = new DarkCard("", "I/O & CLOCK");
            ioCard.Dock = DockStyle.Fill;
            ioCard.Padding = new Padding(16, 36, 16, 6);
            ioCard.Margin = new Padding(0, 0, 0, 8);
            var ioGrid = MakeGrid(2);
            ioGrid.RowCount = 5;
            for (int r = 0; r < 5; r++) ioGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 20f));
            AddField(ioGrid, 0, 0, input, inputLabel);
            AddField(ioGrid, 1, 0, output, outputLabel);
            AddField(ioGrid, 0, 1, sourceMode, sourceModeLabel);
            AddField(ioGrid, 1, 1, endpoint, endpointLabel);
            AddField(ioGrid, 0, 2, source, sourceLabel);
            AddField(ioGrid, 1, 2, family, familyLabel);
            AddField(ioGrid, 0, 3, pcmBits, pcmBitsLabel);

            var intHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = new Padding(12, 14, 0, 0) };
            pcmInteger.Dock = DockStyle.Fill;
            intHost.Controls.Add(pcmInteger);
            ioGrid.Controls.Add(intHost, 1, 3);

            AddField(ioGrid, 0, 4, asioDsdOrder, asioDsdOrderLabel);
            AddField(ioGrid, 1, 4, asioBufferUnits, asioBufferUnitsLabel);

            ioCard.Body.Controls.Add(ioGrid);
            settingsPage.Controls.Add(ioCard, 0, 0);

            engCard = new DarkCard("", "BUFFER, GPU, TRAY & LANGUAGE");
            engCard.Dock = DockStyle.Fill;
            engCard.Padding = new Padding(16, 36, 16, 6);
            engCard.Margin = Padding.Empty;
            var engGrid = MakeGrid(2);
            engGrid.RowCount = 6;
            engGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 23f));
            engGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 23f));
            engGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 13.5f));
            engGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 13.5f));
            engGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 13.5f));
            engGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 13.5f));
            AddField(engGrid, 0, 0, buffer, bufferLabel);
            AddField(engGrid, 1, 0, gpuDevice, gpuDeviceLabel);
            AddField(engGrid, 0, 1, trellisSegments, trellisSegmentsLabel);
            AddField(engGrid, 1, 1, language, languageLabel);

            gpuToggle.Dock = DockStyle.Fill;
            gpuToggle.Margin = new Padding(0, 1, 12, 0);
            headroom.Dock = DockStyle.Fill;
            headroom.Margin = new Padding(12, 1, 0, 0);

            autoStart.Dock = DockStyle.Fill;
            autoStart.Margin = new Padding(0, 1, 12, 0);
            autoReconnect.Dock = DockStyle.Fill;
            autoReconnect.Margin = new Padding(12, 1, 0, 0);

            minimizeToTray.Dock = DockStyle.Fill;
            minimizeToTray.Margin = new Padding(0, 1, 12, 0);
            launchAtStartup.Dock = DockStyle.Fill;
            launchAtStartup.Margin = new Padding(12, 1, 0, 0);

            playerUnlimitedTracks.Dock = DockStyle.Fill;
            playerUnlimitedTracks.Margin = new Padding(0, 1, 0, 0);

            engGrid.Controls.Add(gpuToggle, 0, 2);
            engGrid.Controls.Add(headroom, 1, 2);
            engGrid.Controls.Add(autoStart, 0, 3);
            engGrid.Controls.Add(autoReconnect, 1, 3);
            engGrid.Controls.Add(minimizeToTray, 0, 4);
            engGrid.Controls.Add(launchAtStartup, 1, 4);
            engGrid.Controls.Add(playerUnlimitedTracks, 0, 5);
            engGrid.SetColumnSpan(playerUnlimitedTracks, 2);

            engCard.Body.Controls.Add(engGrid);
            settingsPage.Controls.Add(engCard, 0, 1);
        }

        private void ComposeAboutPage()
        {
            aboutPage = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 4,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty,
                Visible = false
            };
            aboutPage.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            aboutPage.RowStyles.Add(new RowStyle(SizeType.Absolute, 80f));
            aboutPage.RowStyles.Add(new RowStyle(SizeType.Absolute, 118f));
            aboutPage.RowStyles.Add(new RowStyle(SizeType.Percent, 56f));
            aboutPage.RowStyles.Add(new RowStyle(SizeType.Percent, 44f));

            aboutBanner.Dock = DockStyle.Fill;
            aboutBanner.Margin = new Padding(0, 0, 0, 8);
            aboutPage.Controls.Add(aboutBanner, 0, 0);

            updateCard = new DarkCard("", "SERVERLESS · SHA-256");
            updateCard.Dock = DockStyle.Fill;
            updateCard.Padding = new Padding(16, 36, 16, 8);
            updateCard.Margin = new Padding(0, 0, 0, 8);

            var updLayout = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 2,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            updLayout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            updLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 44f));
            updLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 56f));

            updateStatusLabel.Dock = DockStyle.Fill;
            updateStatusLabel.UseMnemonic = false;
            updateStatusLabel.ForeColor = AurallisTheme.TextPrimary;
            updateStatusLabel.Font = AurallisTheme.UiFont(8.8f);
            updateStatusLabel.TextAlign = ContentAlignment.MiddleLeft;

            var updRow = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            checkUpdateBtn.Font = AurallisTheme.UiBoldFont(8.8f);
            applyUpdateBtn.Font = AurallisTheme.UiBoldFont(8.8f);
            applyUpdateBtn.Enabled = false;
            updRow.Controls.Add(checkUpdateBtn);
            updRow.Controls.Add(applyUpdateBtn);
            updRow.Controls.Add(checkStartupToggle);
            Action layoutUpd = () => {
                if (updRow.ClientSize.Width <= 0) return;
                float sc = 1f;
                using (var g = updRow.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int h = updRow.ClientSize.Height;
                int bh = Math.Min(h - 2, AurallisTheme.S(32f, sc));
                int by = Math.Max(0, (h - bh) / 2);
                int gap = AurallisTheme.S(10f, sc);
                int b1W = AurallisTheme.S(168f, sc);
                int b2W = AurallisTheme.S(168f, sc);
                checkUpdateBtn.SetBounds(0, by, b1W, bh);
                applyUpdateBtn.SetBounds(b1W + gap, by, b2W, bh);
                int tx = b1W + gap + b2W + AurallisTheme.S(16f, sc);
                checkStartupToggle.SetBounds(tx, by, Math.Max(160, updRow.ClientSize.Width - tx), bh);
            };
            layoutUpdAction = layoutUpd;
            updRow.Resize += (s, e) => layoutUpd();
            updRow.Layout += (s, e) => layoutUpd();

            updLayout.Controls.Add(updateStatusLabel, 0, 0);
            updLayout.Controls.Add(updRow, 0, 1);
            updateCard.Body.Controls.Add(updLayout);
            aboutPage.Controls.Add(updateCard, 0, 1);

            supportCard = new DarkCard("", "OPTIONAL DONATION");
            supportCard.Dock = DockStyle.Fill;
            supportCard.Padding = new Padding(16, 36, 16, 8);
            supportCard.Margin = new Padding(0, 0, 0, 8);

            var supportLayout = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 3,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            supportLayout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            supportLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            supportLayout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            supportLayout.RowStyles.Add(new RowStyle(SizeType.Absolute, 38f));

            supportDesc.Dock = DockStyle.Fill;
            supportDesc.UseMnemonic = false;
            supportDesc.ForeColor = AurallisTheme.TextPrimary;
            supportDesc.Font = AurallisTheme.UiFont(8.7f);
            supportDesc.Margin = new Padding(0, 0, 0, 2);

            boothUrlLabel.AutoSize = true;
            boothUrlLabel.UseMnemonic = false;
            boothUrlLabel.ForeColor = AurallisTheme.Gold;
            boothUrlLabel.Font = AurallisTheme.MonoFont(8.0f);
            boothUrlLabel.Text = "BOOTH  : " + BoothUrl + "\nGitHub : " + GitHubUrl;
            boothUrlLabel.Margin = new Padding(0, 0, 0, 4);

            var linkRow = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            boothBtn.Font = AurallisTheme.UiBoldFont(8.8f);
            githubBtn.Font = AurallisTheme.UiBoldFont(8.8f);
            linkRow.Controls.Add(boothBtn);
            linkRow.Controls.Add(githubBtn);
            Action layoutLinks = () => {
                if (linkRow.ClientSize.Width <= 0) return;
                float sc = 1f;
                using (var g = linkRow.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int bh = Math.Min(linkRow.ClientSize.Height - 2, AurallisTheme.S(32f, sc));
                int y = Math.Max(1, (linkRow.ClientSize.Height - bh) / 2);
                int gap = AurallisTheme.S(10f, sc);
                int bw = AurallisTheme.S(224f, sc);
                int gw = AurallisTheme.S(190f, sc);
                boothBtn.SetBounds(0, y, bw, bh);
                githubBtn.SetBounds(bw + gap, y, gw, bh);
            };
            linkRow.Resize += (s, e) => layoutLinks();
            linkRow.Layout += (s, e) => layoutLinks();

            supportLayout.Controls.Add(supportDesc, 0, 0);
            supportLayout.Controls.Add(boothUrlLabel, 0, 1);
            supportLayout.Controls.Add(linkRow, 0, 2);
            supportCard.Body.Controls.Add(supportLayout);
            aboutPage.Controls.Add(supportCard, 0, 2);

            licenseCard = new DarkCard("", "GNU GPLv3");
            licenseCard.Dock = DockStyle.Fill;
            licenseCard.Padding = new Padding(16, 36, 16, 8);
            licenseCard.Margin = Padding.Empty;

            licenseDesc.Dock = DockStyle.Fill;
            licenseDesc.UseMnemonic = false;
            licenseDesc.ForeColor = AurallisTheme.TextSecondary;
            licenseDesc.Font = AurallisTheme.UiFont(8.6f);
            licenseCard.Body.Controls.Add(licenseDesc);
            aboutPage.Controls.Add(licenseCard, 0, 3);
        }

        internal void ApplyLanguage()
        {
            settingsTabBtn.Text = L10n.T("設定（入出力・エンジン・言語）", "Settings (I/O, Engine & Language)");
            aboutTabBtn.Text = L10n.T("About（アップデート・開発者支援）", "About, Updates & Support (v" + VersionString + ")");

            lockBanner.Text = L10n.T(
                "現在出力中です。入出力設定を変更するには右下の「停止」を押してください（トレイ・自動起動・更新設定は変更可）。",
                "Playback is active. Click Stop below to change I/O settings (tray, startup & update options remain active).");

            ioCard.SetHeader(L10n.T("入出力・フォーマット詳細", "I/O & Format Details"), "I/O & CLOCK");
            engCard.SetHeader(L10n.T("エンジン・動作・システム設定", "Engine, System & Behavior"), "BUFFER, GPU, TRAY & LANGUAGE");

            inputLabel.Text = L10n.T("入力", "Input Source");
            outputLabel.Text = L10n.T("出力方式", "Output Mode");
            sourceModeLabel.Text = L10n.T("WASAPIの取り込み方式", "WASAPI Capture Mode");
            familyLabel.Text = L10n.T("44.1/48kHz系統の設定", "44.1 / 48 kHz Clock Family");
            pcmBitsLabel.Text = L10n.T("量子化ビット深度（PCM）", "PCM Quantization Bit Depth");
            pcmInteger.Text = L10n.T("Baseレートの整数倍を守る", "Keep Integer Multiple of Base Rate");
            asioDsdOrderLabel.Text = L10n.T("ASIO Native DSD ビット配列（互換設定）", "ASIO Native DSD Bit Order (Compat)");
            asioBufferUnitsLabel.Text = L10n.T("ASIO DSD バッファ単位（互換設定）", "ASIO DSD Buffer Units (Compat)");

            bufferLabel.Text = L10n.T("初期バッファ（ms）", "Initial Buffer (ms)");
            gpuDeviceLabel.Text = L10n.T("GPU演算デバイス（CUDA / OpenCL FP64）", "GPU Compute Device (CUDA / OpenCL FP64)");
            trellisSegmentsLabel.Text = L10n.T("Aurallis7 マルチコア高速化 (OFFで変換速度が足りない方及びDSD512向け)", "Aurallis7 Multi-Core Boost (For Low Speed or DSD512)");
            gpuToggle.Text = L10n.T("FIRにGPUを使う (CUDA / OpenCL)", "Use GPU for FIR (CUDA / OpenCL)");
            headroom.Text = L10n.T("ピーク保護（先読み）", "Look-Ahead Peak Protection");
            autoStart.Text = L10n.T("起動時に開始", "Auto-Start on Launch");
            autoReconnect.Text = L10n.T("DAC切断・スリープ時に自動再接続", "Auto-Reconnect DAC / Sleep");
            minimizeToTray.Text = L10n.T("最小化・閉じるでタスクトレイに格納", "Minimize / Close to System Tray");
            launchAtStartup.Text = L10n.T("Windows 起動時に自動起動", "Launch on Windows Startup");
            playerUnlimitedTracks.Text = L10n.T("プレーヤーのフォルダ別曲数上限（3000曲）を撤廃", "Remove Player Per-Folder Track Limit (3,000 Tracks)");
            languageLabel.Text = L10n.T("表示言語 / Language", "Language / 表示言語");

            aboutBanner.Subtitle = L10n.T(
                "全段 FP64 リアルタイム DSD / PCM オーディオ処理エンジン（Windows x64）",
                "End-to-End 64-Bit FP64 Real-Time DSD & PCM Audio Engine (Windows x64)");
            aboutBanner.Invalidate();

            updateCard.SetHeader(L10n.T("ソフトウェア更新（GitHub Releases 自動アップデート）", "Software Updates (GitHub Releases Self-Update)"), "SERVERLESS · SHA-256");
            checkUpdateBtn.Text = updateBusy ? L10n.T("確認中…", "Checking…") : L10n.T("アップデートを確認", "Check for Updates");
            applyUpdateBtn.Text = L10n.T("今すぐアップデート", "Download & Update");
            checkStartupToggle.Text = L10n.T("起動時に最新版を確認", "Check on Startup");
            RefreshUpdateStatus();

            supportCard.SetHeader(L10n.T("開発者支援（BOOTH）", "Support Development (BOOTH)"), "OPTIONAL DONATION");
            supportDesc.Text = L10n.T(
                "Aurallis Core は GNU GPLv3 の下で全機能を完全無料・オープンソースとして公開しています。\n" +
                "BOOTH からの任意のご支援は、今後の新フィルター研究や DAC 互換性検証の励みになります。",
                "Aurallis Core is 100% free and open-source software under the GNU GPLv3 license.\n" +
                "Optional donations on BOOTH directly support ongoing DSP research, DAC testing, and updates.");
            boothBtn.Text = L10n.T("BOOTH で開発を支援する ↗", "Support on BOOTH ↗");
            githubBtn.Text = L10n.T("GitHub ページを開く ↗", "GitHub Repository ↗");

            licenseCard.SetHeader(L10n.T("バージョン・ライセンス情報", "Version & License Information"), "GNU GPLv3");
            licenseDesc.Text = L10n.T(
                "バージョン : Aurallis Core v" + VersionString + " (Windows x64 / AVX2 + AVX-512 / CUDA & OpenCL FP64)\n" +
                "ライセンス : GNU General Public License v3.0 (GPLv3)\n" +
                "商標表記   : ASIO is a trademark and software of Steinberg Media Technologies GmbH.\n" +
                "             DSD is a registered trademark of Sony Group Corporation.",
                "Version    : Aurallis Core v" + VersionString + " (Windows x64 / AVX2 + AVX-512 / CUDA & OpenCL FP64)\n" +
                "License    : GNU General Public License v3.0 (GPLv3)\n" +
                "Trademarks : ASIO is a trademark and software of Steinberg Media Technologies GmbH.\n" +
                "             DSD is a registered trademark of Sony Group Corporation.");

            rescanBtn.Text = scanning ? L10n.T("検出中…", "Scanning…") : L10n.T("機器を再検出", "Rescan Devices");
            if (layoutTabBarAction != null) layoutTabBarAction();
        }

        private void RefreshUpdateStatus()
        {
            if (updateBusy) return;
            if (latestUpdate == null)
            {
                updateStatusLabel.ForeColor = AurallisTheme.TextPrimary;
                updateStatusLabel.Text = L10n.T(
                    "現在バージョン: v" + VersionString + " — 「アップデートを確認」で GitHub Releases の最新版をチェックできます。",
                    "Current version: v" + VersionString + " — Click \"Check for Updates\" to query GitHub Releases.");
                applyUpdateBtn.Enabled = false;
            }
            else if (latestUpdate.UpdateAvailable)
            {
                updateStatusLabel.ForeColor = AurallisTheme.Emerald;
                updateStatusLabel.Text = L10n.T(
                    "新しいバージョン v" + latestUpdate.LatestVersion + " が利用可能です！（現在: v" + VersionString + "）",
                    "New version v" + latestUpdate.LatestVersion + " is available! (Current: v" + VersionString + ")");
                applyUpdateBtn.Enabled = !String.IsNullOrEmpty(latestUpdate.AssetUrl);
            }
            else
            {
                updateStatusLabel.ForeColor = AurallisTheme.TextSecondary;
                updateStatusLabel.Text = L10n.T(
                    "お使いの Aurallis Core (v" + VersionString + ") は最新バージョンです。",
                    "Aurallis Core v" + VersionString + " is up to date.");
                applyUpdateBtn.Enabled = false;
            }
        }

        private static Choice Item(string value, string text) { return new Choice(value, text); }
        private static string Selected(ComboBox box)
        {
            var c = box.SelectedItem as Choice;
            return c == null ? "" : c.Value;
        }

        private static void PopulateChoices(ComboBox box, IEnumerable<Choice> values, string selected, bool keepMissing = false)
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

        internal void SyncFromPreferences()
        {
            populating = true;
            try
            {
                var devices = getDevices();
                var apps = getApps();
                bool isPcm = preferences.IsPcm;

                PopulateChoices(input, new[] {
                    Item("asio", L10n.T("Aurallis Core 仮想ドライバ", "Aurallis Core Virtual Driver")),
                    Item("loopback", L10n.T("WASAPIループバック", "WASAPI Loopback"))
                }, preferences.Input);

                PopulateChoices(sourceMode, new[] {
                    Item("endpoint", L10n.T("再生デバイス", "Playback Device")),
                    Item("process", L10n.T("アプリ", "Application"))
                }, preferences.CaptureProcess ? "process" : "endpoint");

                PopulateChoices(pcmBits, new[] { Item("32", "32 bit"), Item("24", "24 bit") }, preferences.PcmBits.ToString());
                pcmInteger.Checked = preferences.PcmIntegerMultiple;

                if (isPcm)
                {
                    string outChoice = preferences.Output == "native" ? "native" : "wasapi";
                    PopulateChoices(output, new[] {
                        Item("native", "Native ASIO (PCM)"),
                        Item("wasapi", L10n.T("WASAPI排他 (PCM)", "WASAPI Exclusive (PCM)"))
                    }, outChoice);
                    preferences.Output = Selected(output);

                    if (preferences.PcmIntegerMultiple)
                    {
                        PopulateChoices(family, new[] {
                            Item("auto", L10n.T("入力PCMの整数倍に追従", "Follow Input PCM Integer Multiple"))
                        }, "auto");
                    }
                    else
                    {
                        var fixedFamilies = new[] {
                            Item("48", L10n.T("48 kHz系に固定", "Lock to 48 kHz Family")),
                            Item("44", L10n.T("44.1 kHz系に固定", "Lock to 44.1 kHz Family"))
                        };
                        string want = preferences.Family == "44" ? "44" : "48";
                        PopulateChoices(family, fixedFamilies, want);
                        preferences.Family = Selected(family);
                    }
                }
                else
                {
                    string outChoice = preferences.Output == "native" ? "native" : "dop";
                    PopulateChoices(output, new[] {
                        Item("native", "Native ASIO"),
                        Item("dop", L10n.T("WASAPI排他 DoP", "WASAPI Exclusive DoP"))
                    }, outChoice);
                    preferences.Output = Selected(output);

                    var families = new[] {
                        Item("44", L10n.T("44.1 kHz系に固定", "Lock to 44.1 kHz Family")),
                        Item("auto", L10n.T("入力PCMに追従", "Follow Input PCM Family")),
                        Item("48", L10n.T("48 kHz系に固定", "Lock to 48 kHz Family"))
                    };
                    PopulateChoices(family, families, preferences.Family);
                    preferences.Family = Selected(family);
                }

                if (preferences.Input == "asio")
                    PopulateChoices(source, new[] { Item("", L10n.T("Aurallis Core 仮想ドライバ", "Aurallis Core Virtual Driver")) }, "");
                else if (preferences.CaptureProcess)
                    PopulateChoices(source, new[] { Item("", L10n.T("取り込むアプリを選択", "Select Application")) }.Concat(apps), preferences.CaptureApp, true);
                else
                    PopulateChoices(source, new[] { Item("default", L10n.T("Windowsの既定の再生先", "Windows Default Playback Device")) }.Concat(devices.Endpoints), preferences.CaptureEndpoint, true);

                sourceLabel.Text = preferences.Input == "loopback" && preferences.CaptureProcess
                    ? L10n.T("取り込むアプリ", "Target Application")
                    : L10n.T("取り込み元", "Capture Source");

                if (preferences.Output == "native")
                {
                    endpointLabel.Text = L10n.T("ASIOドライバ出力", "ASIO Driver Output");
                    if (devices.Drivers.Count == 0)
                        PopulateChoices(endpoint, new[] { Item("", L10n.T("ASIOドライバが見つかりません", "No ASIO drivers found")) }, "");
                    else
                    {
                        bool matchesEndpoint = !String.IsNullOrWhiteSpace(preferences.Driver) &&
                            !devices.Drivers.Any(d => String.Equals(d.Value, preferences.Driver, StringComparison.OrdinalIgnoreCase)) &&
                            devices.Endpoints.Any(ep => String.Equals(ep.Value, preferences.Driver, StringComparison.OrdinalIgnoreCase));
                        string wantDriver = matchesEndpoint ? "" : preferences.Driver;
                        PopulateChoices(endpoint, devices.Drivers, wantDriver, !String.IsNullOrWhiteSpace(wantDriver));
                        preferences.Driver = Selected(endpoint);
                    }
                }
                else
                {
                    endpointLabel.Text = isPcm
                        ? L10n.T("WASAPI出力先", "WASAPI Output Device")
                        : L10n.T("DoP出力先", "DoP Output Device");
                    if (devices.Endpoints.Count == 0)
                        PopulateChoices(endpoint, new[] { Item("", L10n.T("出力デバイスが見つかりません", "No output devices found")) }, "");
                    else
                    {
                        bool matchesDriver = !String.IsNullOrWhiteSpace(preferences.Endpoint) &&
                            !devices.Endpoints.Any(ep => String.Equals(ep.Value, preferences.Endpoint, StringComparison.OrdinalIgnoreCase)) &&
                            devices.Drivers.Any(d => String.Equals(d.Value, preferences.Endpoint, StringComparison.OrdinalIgnoreCase));
                        string wantEndpoint = matchesDriver ? "" : preferences.Endpoint;
                        PopulateChoices(endpoint, devices.Endpoints, wantEndpoint, !String.IsNullOrWhiteSpace(wantEndpoint));
                        preferences.Endpoint = Selected(endpoint);
                    }
                }

                string orderCode = String.IsNullOrWhiteSpace(preferences.AsioDsdOrder) ? "auto" : preferences.AsioDsdOrder;
                PopulateChoices(asioDsdOrder, new[] {
                    Item("auto", L10n.T("自動（ドライバ申告に従う・既定）", "Auto (Follow Driver · Default)")),
                    Item("msb1", L10n.T("MSB1 固定（ビット反転あり）", "Force MSB1 (Bit-Reversed)")),
                    Item("lsb1", L10n.T("LSB1 固定（ビット反転なし）", "Force LSB1 (Non-Reversed)")),
                    Item("msb1-bswap32", L10n.T("MSB1 + 32-bit バイト反転", "MSB1 + 32-bit Byte Swap")),
                    Item("lsb1-bswap32", L10n.T("LSB1 + 32-bit バイト反転", "LSB1 + 32-bit Byte Swap"))
                }, orderCode);

                string unitsCode = preferences.AsioBufferUnits == "bytes" ? "bytes" : "bits";
                PopulateChoices(asioBufferUnits, new[] {
                    Item("bits", L10n.T("標準（ビット単位・既定）", "Standard (Bit Units · Default)")),
                    Item("bytes", L10n.T("バイト単位（一部非標準ドライバ向け）", "Byte Units (Non-Standard Drivers)"))
                }, unitsCode);

                buffer.Value = preferences.Buffer;
                var gpus = new List<Choice> { Item("auto", L10n.T("自動選択（単体GPU優先）", "Auto (Prefer Discrete GPU)")) };
                gpus.AddRange(devices.Gpus);
                string wantGpu = String.IsNullOrWhiteSpace(preferences.GpuDevice) ? "auto" : preferences.GpuDevice;
                PopulateChoices(gpuDevice, gpus, wantGpu, wantGpu != "auto");
                preferences.GpuDevice = Selected(gpuDevice);
                if (String.IsNullOrWhiteSpace(preferences.GpuDevice)) preferences.GpuDevice = "auto";

                string segCode = preferences.TrellisSegmentThreads.ToString();
                PopulateChoices(trellisSegments, new[] {
                    Item("0", L10n.T("OFF（既定・逐次処理・最も原音忠実）", "OFF (Default · Sequential · Most Bit-Faithful)")),
                    Item("4", L10n.T("4 スレッド", "4 Threads")),
                    Item("6", L10n.T("6 スレッド", "6 Threads")),
                    Item("8", L10n.T("8 スレッド", "8 Threads"))
                }, segCode);

                string langCode = String.IsNullOrWhiteSpace(preferences.Language) ? "auto" : preferences.Language;
                PopulateChoices(language, new[] {
                    Item("auto", L10n.T("自動（OS設定に従う）", "Auto (System Language)")),
                    Item("ja", "日本語 (Japanese)"),
                    Item("en", "English")
                }, langCode);

                gpuToggle.Checked = preferences.Cuda;
                headroom.Checked = preferences.SafeHeadroom;
                autoStart.Checked = preferences.AutoStart;
                autoReconnect.Checked = preferences.AutoReconnect;
                minimizeToTray.Checked = preferences.MinimizeToTray;
                launchAtStartup.Checked = preferences.LaunchAtStartup;
                playerUnlimitedTracks.Checked = preferences.PlayerUnlimitedTracks;
                checkStartupToggle.Checked = preferences.CheckUpdatesOnStartup;
            }
            finally { populating = false; }

            UpdateEnabled();
        }

        internal void UpdateEnabled()
        {
            bool edit = !isLocked();
            bool isPcm = preferences.IsPcm;
            lockBanner.Visible = (activeTabIndex == 0 && !edit);
            input.Enabled = edit;
            output.Enabled = edit;
            endpoint.Enabled = edit;
            sourceMode.Enabled = edit && preferences.Input == "loopback";
            source.Enabled = sourceMode.Enabled;
            family.Enabled = edit && (!isPcm || !preferences.PcmIntegerMultiple);
            pcmBits.Enabled = edit && isPcm;
            pcmInteger.Enabled = edit && isPcm;
            bool nativeDsd = edit && !isPcm && preferences.Output == "native";
            asioDsdOrder.Enabled = nativeDsd;
            asioBufferUnits.Enabled = nativeDsd;
            buffer.Enabled = edit;
            gpuToggle.Enabled = edit && preferences.Input == "asio";
            gpuDevice.Enabled = edit && preferences.Input == "asio" && preferences.Cuda;
            trellisSegments.Enabled = edit;
            headroom.Enabled = edit;
            autoStart.Enabled = edit;
            autoReconnect.Enabled = edit;
            minimizeToTray.Enabled = true;
            launchAtStartup.Enabled = true;
            playerUnlimitedTracks.Enabled = true;
            checkStartupToggle.Enabled = true;
            language.Enabled = edit;
            rescanBtn.Enabled = edit && !scanning;
        }

        private void OnFieldChanged(bool rebuildDependent, bool languageChanged, bool startupRelated)
        {
            if (populating) return;
            if (!isLocked())
            {
                string prevOutput = preferences.Output;
                string prevInput = preferences.Input;
                bool prevCaptureProcess = preferences.CaptureProcess;
                preferences.Input = Selected(input);
                var outSel = Selected(output);
                if (!String.IsNullOrEmpty(outSel)) preferences.Output = outSel;
                bool outputModeChanged = !String.Equals(prevOutput, preferences.Output, StringComparison.OrdinalIgnoreCase);
                bool nextCaptureProcess = Selected(sourceMode) == "process";
                bool sourceListChanged = !String.Equals(prevInput, preferences.Input, StringComparison.OrdinalIgnoreCase) ||
                                         (prevCaptureProcess != nextCaptureProcess);
                preferences.CaptureProcess = nextCaptureProcess;
                int bits;
                if (Int32.TryParse(Selected(pcmBits), out bits)) preferences.PcmBits = bits;
                preferences.PcmIntegerMultiple = pcmInteger.Checked;
                if (!preferences.IsPcm || !preferences.PcmIntegerMultiple)
                    preferences.Family = Selected(family);
                if (!outputModeChanged)
                {
                    if (preferences.Output == "native") preferences.Driver = Selected(endpoint);
                    else preferences.Endpoint = Selected(endpoint);
                }
                var chosenDsdOrder = Selected(asioDsdOrder);
                if (!String.IsNullOrEmpty(chosenDsdOrder)) preferences.AsioDsdOrder = chosenDsdOrder;
                var chosenAsioUnits = Selected(asioBufferUnits);
                if (!String.IsNullOrEmpty(chosenAsioUnits)) preferences.AsioBufferUnits = chosenAsioUnits;
                if (preferences.Input == "loopback" && !sourceListChanged)
                {
                    if (preferences.CaptureProcess) preferences.CaptureApp = Selected(source);
                    else preferences.CaptureEndpoint = Selected(source);
                }
                preferences.Buffer = buffer.Value;
                preferences.Cuda = gpuToggle.Checked;
                var chosenGpu = Selected(gpuDevice);
                if (!String.IsNullOrEmpty(chosenGpu)) preferences.GpuDevice = chosenGpu;
                int segThr;
                if (Int32.TryParse(Selected(trellisSegments), out segThr)) preferences.TrellisSegmentThreads = segThr;
                preferences.SafeHeadroom = headroom.Checked;
                preferences.AutoStart = autoStart.Checked;
                preferences.AutoReconnect = autoReconnect.Checked;
                var chosenLang = Selected(language);
                if (!String.IsNullOrEmpty(chosenLang)) preferences.Language = chosenLang;
            }

            preferences.MinimizeToTray = minimizeToTray.Checked;
            preferences.LaunchAtStartup = launchAtStartup.Checked;
            preferences.PlayerUnlimitedTracks = playerUnlimitedTracks.Checked;
            preferences.CheckUpdatesOnStartup = checkStartupToggle.Checked;

            if (startupRelated)
                Engine.SyncStartupRegistration(preferences.LaunchAtStartup, preferences.MinimizeToTray);

            if (languageChanged)
            {
                L10n.SetLanguage(preferences.Language);
                ApplyLanguage();
                SyncFromPreferences();
            }
            else if (rebuildDependent)
            {
                SyncFromPreferences();
            }
            else
            {
                UpdateEnabled();
            }

            if (onChanged != null) onChanged(languageChanged);
        }

        private async Task CheckUpdatesAsync()
        {
            if (updateBusy) return;
            updateBusy = true;
            checkUpdateBtn.Enabled = false;
            applyUpdateBtn.Enabled = false;
            checkUpdateBtn.Text = L10n.T("確認中…", "Checking…");
            updateStatusLabel.ForeColor = AurallisTheme.IceBlue;
            updateStatusLabel.Text = L10n.T("GitHub Releases に接続しています…", "Connecting to GitHub Releases…");
            try
            {
                latestUpdate = await GitHubUpdater.CheckLatestAsync(VersionString);
            }
            catch (Exception ex)
            {
                if (!IsDisposed)
                {
                    updateStatusLabel.ForeColor = AurallisTheme.Amber;
                    updateStatusLabel.Text = L10n.T("確認に失敗しました: ", "Update check failed: ") + ex.GetBaseException().Message;
                }
                updateBusy = false;
                if (!IsDisposed)
                {
                    checkUpdateBtn.Enabled = true;
                    checkUpdateBtn.Text = L10n.T("アップデートを確認", "Check for Updates");
                }
                return;
            }
            updateBusy = false;
            if (!IsDisposed)
            {
                checkUpdateBtn.Enabled = true;
                checkUpdateBtn.Text = L10n.T("アップデートを確認", "Check for Updates");
                RefreshUpdateStatus();
            }
        }

        private async Task DownloadAndApplyUpdateAsync()
        {
            if (updateBusy || latestUpdate == null || !latestUpdate.UpdateAvailable) return;
            var owner = FindForm();
            if (GitHubUpdater.IsDriverDllLocked(appDirectory))
            {
                MessageBox.Show(owner,
                    L10n.T(
                        "仮想 ASIO ドライバ（AurallisCoreDriver.dll）を他の音楽プレーヤーが使用中です。\n" +
                        "Qobuz / foobar2000 などのプレーヤーを終了してから、もう一度「今すぐアップデート」を押してください。",
                        "The virtual ASIO driver (AurallisCoreDriver.dll) is currently in use by a music player.\n" +
                        "Please close your audio player (Qobuz, foobar2000, etc.) and click Download & Update again."),
                    "Aurallis Core", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            if (MessageBox.Show(owner,
                    L10n.T(
                        "Aurallis Core v" + latestUpdate.LatestVersion + " をダウンロードし、自動で更新・再起動します。\n続行しますか？（設定やプリセットはそのまま保持されます）",
                        "Download Aurallis Core v" + latestUpdate.LatestVersion + ", apply the update, and restart automatically?\n(Your settings and PEQ presets will be preserved.)"),
                    L10n.T("アップデートの確認", "Confirm Update"),
                    MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
                return;

            updateBusy = true;
            checkUpdateBtn.Enabled = false;
            applyUpdateBtn.Enabled = false;
            updateStatusLabel.ForeColor = AurallisTheme.IceBlue;
            updateStatusLabel.Text = L10n.T("ダウンロード中… 0%", "Downloading… 0%");

            try
            {
                string zipPath = await GitHubUpdater.DownloadAndVerifyAsync(latestUpdate, pct => {
                    if (IsDisposed || !IsHandleCreated) return;
                    try
                    {
                        BeginInvoke((Action)(() => {
                            if (!IsDisposed)
                                updateStatusLabel.Text = L10n.T("ダウンロード中… ", "Downloading… ") + pct + "%";
                        }));
                    }
                    catch { }
                });
                if (!IsDisposed)
                {
                    updateStatusLabel.ForeColor = AurallisTheme.Emerald;
                    updateStatusLabel.Text = L10n.T("検証完了！更新を適用して再起動します…", "Verified! Applying update and restarting…");
                    if (onTriggerSelfUpdate != null) onTriggerSelfUpdate(zipPath);
                }
            }
            catch (Exception ex)
            {
                updateBusy = false;
                if (!IsDisposed)
                {
                    updateStatusLabel.ForeColor = AurallisTheme.Amber;
                    updateStatusLabel.Text = L10n.T("更新に失敗しました: ", "Update failed: ") + ex.GetBaseException().Message;
                    checkUpdateBtn.Enabled = true;
                    applyUpdateBtn.Enabled = true;
                }
            }
        }

        private void Bind()
        {
            settingsTabBtn.Click += (s, e) => SelectTab(0);
            aboutTabBtn.Click += (s, e) => SelectTab(1);
            boothBtn.Click += (s, e) => OpenExternalUrl(BoothUrl);
            githubBtn.Click += (s, e) => OpenExternalUrl(GitHubUrl);

            checkUpdateBtn.Click += async (s, e) => await CheckUpdatesAsync();
            applyUpdateBtn.Click += async (s, e) => await DownloadAndApplyUpdateAsync();

            input.SelectedIndexChanged += (s, e) => OnFieldChanged(true, false, false);
            output.SelectedIndexChanged += (s, e) => OnFieldChanged(true, false, false);
            sourceMode.SelectedIndexChanged += (s, e) => OnFieldChanged(true, false, false);
            pcmInteger.CheckedChanged += (s, e) => OnFieldChanged(true, false, false);

            source.SelectedIndexChanged += (s, e) => OnFieldChanged(false, false, false);
            endpoint.SelectedIndexChanged += (s, e) => OnFieldChanged(false, false, false);
            family.SelectedIndexChanged += (s, e) => OnFieldChanged(false, false, false);
            pcmBits.SelectedIndexChanged += (s, e) => OnFieldChanged(false, false, false);
            asioDsdOrder.SelectedIndexChanged += (s, e) => OnFieldChanged(false, false, false);
            asioBufferUnits.SelectedIndexChanged += (s, e) => OnFieldChanged(false, false, false);
            buffer.ValueChanged += (s, e) => OnFieldChanged(false, false, false);
            gpuToggle.CheckedChanged += (s, e) => OnFieldChanged(false, false, false);
            gpuDevice.SelectedIndexChanged += (s, e) => OnFieldChanged(false, false, false);
            trellisSegments.SelectedIndexChanged += (s, e) => OnFieldChanged(false, false, false);
            headroom.CheckedChanged += (s, e) => OnFieldChanged(false, false, false);
            autoStart.CheckedChanged += (s, e) => OnFieldChanged(false, false, false);
            autoReconnect.CheckedChanged += (s, e) => OnFieldChanged(false, false, false);
            minimizeToTray.CheckedChanged += (s, e) => OnFieldChanged(false, false, true);
            launchAtStartup.CheckedChanged += (s, e) => OnFieldChanged(false, false, true);
            playerUnlimitedTracks.CheckedChanged += (s, e) => OnFieldChanged(false, false, false);
            checkStartupToggle.CheckedChanged += (s, e) => OnFieldChanged(false, false, false);
            language.SelectedIndexChanged += (s, e) => OnFieldChanged(false, true, false);

            rescanBtn.Click += async (s, e) => {
                if (scanning || isLocked()) return;
                scanning = true;
                ApplyLanguage();
                UpdateEnabled();
                try { await rescanAction(); }
                finally
                {
                    scanning = false;
                    if (!IsDisposed) { ApplyLanguage(); SyncFromPreferences(); }
                }
            };
        }
    }
}

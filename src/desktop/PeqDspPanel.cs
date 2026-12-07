using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Windows.Forms;

namespace AurallisCore.Desktop
{
    // Compact clickable pill button for band ON/OFF, filter type (PK/LSC/HSC/LP/HP), bank switch, and polarity
    internal sealed class MiniPillButton : Control
    {
        private bool activeState;
        private bool hovered;
        private Color activeColor = AurallisTheme.Gold;

        internal MiniPillButton(string name, string text)
        {
            Name = name;
            Text = text;
            DoubleBuffered = true;
            Cursor = Cursors.Hand;
            Font = AurallisTheme.MonoFont(8.0f, FontStyle.Bold);
            TabStop = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw |
                     ControlStyles.Selectable | ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
        }

        internal bool Active
        {
            get { return activeState; }
            set { if (activeState != value) { activeState = value; Invalidate(); } }
        }

        internal Color ActiveColor
        {
            get { return activeColor; }
            set { if (activeColor != value) { activeColor = value; Invalidate(); } }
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

            Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgCard;
            g.Clear(parentBg);

            Color bg = activeState ? Color.FromArgb(40, activeColor)
                     : hovered ? AurallisTheme.BgControlHov : AurallisTheme.BgControl;
            Color border = activeState ? activeColor
                         : hovered ? Color.FromArgb(88, 104, 130) : AurallisTheme.BorderControl;
            Color fg = activeState ? activeColor
                     : hovered ? AurallisTheme.TextPrimary : AurallisTheme.TextSecondary;

            var rect = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
            using (var path = AurallisTheme.RoundedRect(rect, 5f * s))
            using (var fill = new SolidBrush(bg))
            using (var pen = new Pen(border, 1f))
            {
                g.FillPath(fill, path);
                g.DrawPath(pen, path);
            }

            TextRenderer.DrawText(g, Text, Font, new Rectangle(2, 0, Math.Max(4, Width - 4), Height), fg,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
        }
    }

    internal sealed class PeqDspPanel : Panel
    {
        private sealed class BandColumnUi
        {
            internal MiniPillButton EnablePill;
            internal MiniPillButton TypePill;
            internal MiniRotaryDial GainDial;
            internal MiniRotaryDial FreqDial;
            internal MiniRotaryDial QDial;
        }

        private readonly PreDspSettings settings;
        private readonly Action onChangedLive;
        private readonly System.Windows.Forms.Timer applyDebounce = new System.Windows.Forms.Timer { Interval = 80 };

        private bool populating;
        private int currentBank; // 0 = Bands 1..6, 1 = Bands 7..12
        private int selectedBand;

        // Top PEQ container
        private Panel peqBox;
        private readonly DarkCheckBox peqEnable = new DarkCheckBox("PeqEnable", "");
        private readonly Label peqTitle = new Label();
        private readonly DarkComboBox slotCombo = new DarkComboBox("PeqSlot");
        private readonly DarkButton renameBtn = new DarkButton("PeqRename", "", false);
        private readonly DarkButton importBtn = new DarkButton("PeqImport", "", false);
        private readonly DarkButton exportBtn = new DarkButton("PeqExport", "", false);
        private readonly DarkButton resetBtn = new DarkButton("PeqReset", "", false);
        private readonly EqGraphPanel eqGraph = new EqGraphPanel();

        // Dial matrix controls
        private readonly Label preampHeader = new Label();
        private readonly MiniRotaryDial preampDial;
        private readonly MiniPillButton autoPreampBtn = new MiniPillButton("AutoPreamp", "Auto");
        private readonly MiniPillButton bank1Btn = new MiniPillButton("Bank1", "1-6");
        private readonly MiniPillButton bank2Btn = new MiniPillButton("Bank2", "7-12");
        private readonly Label gainRowLabel = new Label();
        private readonly Label freqRowLabel = new Label();
        private readonly Label qRowLabel = new Label();
        private readonly List<BandColumnUi> bandCols = new List<BandColumnUi>();
        private readonly ContextMenuStrip typeMenu = new ContextMenuStrip();
        private int typeMenuTargetSlotIndex;

        // Bottom Left: Stage & Crossfeed (0..10)
        private DarkCard stageCard;
        private readonly Label crossfeedTitle = new Label();
        private readonly MiniRotaryDial crossfeedDial;
        private readonly Label crossfeedSub = new Label();
        private readonly Label balanceTitle = new Label();
        private readonly MiniRotaryDial balanceDial;
        private readonly Label polarityTitle = new Label();
        private readonly MiniPillButton polarityPill = new MiniPillButton("PolarityPill", "Normal");

        // Bottom Right: 64-bit Convolution (.wav)
        private DarkCard convCard;
        private readonly DarkCheckBox convEnable = new DarkCheckBox("ConvEnable", "");
        private readonly Label convFileLabel = new Label();
        private readonly DarkButton convBrowseBtn = new DarkButton("ConvBrowse", "", false);
        private readonly DarkButton convClearBtn = new DarkButton("ConvClear", "", false);
        private readonly Label convGainTitle = new Label();
        private readonly MiniRotaryDial convGainDial;

        internal PeqDspPanel(PreDspSettings dspSettings, Action onChangedLive)
        {
            this.settings = dspSettings;
            this.onChangedLive = onChangedLive;

            Dock = DockStyle.Fill;
            BackColor = AurallisTheme.BgChassis;
            DoubleBuffered = true;

            preampDial = new MiniRotaryDial("PreampDial", -24.0, 12.0, 0.0, 0.1, true, false, false, FormatSignedDb);
            preampDial.ActiveAccent = true;

            crossfeedDial = new MiniRotaryDial("CrossfeedDial", 0.0, 10.0, 0.0, 1.0, false, false, true, FormatCrossfeed);
            crossfeedDial.AccentColor = AurallisTheme.Emerald;

            balanceDial = new MiniRotaryDial("BalanceDial", -6.0, 6.0, 0.0, 0.1, true, false, false, FormatBalance);
            balanceDial.AccentColor = AurallisTheme.IceBlue;

            convGainDial = new MiniRotaryDial("ConvGainDial", -24.0, 12.0, 0.0, 0.1, true, false, false, FormatSignedDb);
            convGainDial.ActiveAccent = true;

            BuildTypeMenu();
            Compose();
            ApplyLanguage();
            SyncFromSettings();
            Bind();

            applyDebounce.Tick += (s, e) => {
                applyDebounce.Stop();
                if (this.onChangedLive != null) this.onChangedLive();
            };
        }

        private static string FormatSignedDb(double v)
        {
            if (Math.Abs(v) < 0.05) return "0.0";
            return (v > 0 ? "+" : "") + v.ToString("0.0", CultureInfo.InvariantCulture);
        }

        private static string FormatFreq(double hz)
        {
            if (hz >= 1000.0) return (hz / 1000.0).ToString(hz >= 10000.0 ? "0.0" : "0.##", CultureInfo.InvariantCulture) + "k";
            if (hz < 100.0 && Math.Abs(hz - Math.Round(hz)) >= 0.05) return hz.ToString("0.0", CultureInfo.InvariantCulture);
            return Math.Round(hz).ToString("0", CultureInfo.InvariantCulture);
        }

        private static string FormatQ(double q)
        {
            return q.ToString(q >= 10.0 ? "0.0" : "0.00", CultureInfo.InvariantCulture);
        }

        private static string FormatCrossfeed(double v)
        {
            int lvl = (int)Math.Round(v);
            return lvl <= 0 ? "0" : lvl.ToString(CultureInfo.InvariantCulture);
        }

        private static string FormatBalance(double v)
        {
            if (Math.Abs(v) < 0.05) return "C";
            return (v < 0 ? "L" : "R") + Math.Abs(v).ToString("0.0", CultureInfo.InvariantCulture);
        }

        private static string CrossfeedCaption(int level)
        {
            switch (level)
            {
                case 1:  return L10n.T("1 · 極微", "1 · Subtle");
                case 2:  return L10n.T("2 · 弱", "2 · Gentle");
                case 3:  return L10n.T("3 · やや弱", "3 · Light");
                case 4:  return L10n.T("4 · 自然", "4 · Natural");
                case 5:  return L10n.T("5 · BS2B標準", "5 · BS2B Std");
                case 6:  return L10n.T("6 · やや強", "6 · Medium+");
                case 7:  return L10n.T("7 · 強", "7 · Strong");
                case 8:  return L10n.T("8 · 強+", "8 · Deep");
                case 9:  return L10n.T("9 · 濃厚", "9 · Studio");
                case 10: return L10n.T("10 · 最大", "10 · Max");
                default: return L10n.T("0 · OFF", "0 · OFF");
            }
        }

        private void BuildTypeMenu()
        {
            typeMenu.BackColor = AurallisTheme.BgCard;
            typeMenu.ForeColor = AurallisTheme.TextPrimary;
            AddTypeMenuItem("PK", "PK  — Peaking / Bell");
            AddTypeMenuItem("LSC", "LSC — Low Shelf");
            AddTypeMenuItem("HSC", "HSC — High Shelf");
            AddTypeMenuItem("LP", "LP  — Low Pass");
            AddTypeMenuItem("HP", "HP  — High Pass");
        }

        private void AddTypeMenuItem(string code, string label)
        {
            var item = new ToolStripMenuItem(label) { Tag = code };
            item.Click += (s, e) => {
                var slot = settings.ActiveSlot();
                if (typeMenuTargetSlotIndex >= 0 && typeMenuTargetSlotIndex < slot.Bands.Count)
                {
                    slot.Bands[typeMenuTargetSlotIndex].Type = code;
                    selectedBand = typeMenuTargetSlotIndex;
                    SyncFromSettings();
                    ScheduleLiveApply();
                }
            };
            typeMenu.Items.Add(item);
        }

        private Panel CreateRoundedCardPanel()
        {
            var p = new Panel {
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgCard,
                Padding = new Padding(14, 8, 14, 8),
                Margin = Padding.Empty
            };
            p.Paint += (s, e) => {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                float sc = AurallisTheme.DpiScale(g);
                var rect = new RectangleF(0.5f, 0.5f, p.Width - 1.5f, p.Height - 1.5f);
                using (var path = AurallisTheme.RoundedRect(rect, 10f * sc))
                using (var bg = new SolidBrush(AurallisTheme.BgCard))
                using (var border = new Pen(AurallisTheme.BorderSubtle, 1f))
                {
                    g.FillPath(bg, path);
                    g.DrawPath(border, path);
                }
            };
            return p;
        }

        private void Compose()
        {
            var root = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 2,
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgChassis,
                Padding = new Padding(18, 10, 18, 10),
                Margin = Padding.Empty
            };
            root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            root.RowStyles.Add(new RowStyle(SizeType.Percent, 77f)); // Parametric EQ hero card
            root.RowStyles.Add(new RowStyle(SizeType.Percent, 23f)); // Stage/Crossfeed + Convolution

            // === 1. Top Hero Card: PARAMETRIC EQ (ADI-2 Remote Layout) ===
            peqBox = CreateRoundedCardPanel();
            peqBox.Margin = new Padding(0, 0, 0, 8);

            var peqGrid = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 3,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            peqGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            peqGrid.RowStyles.Add(new RowStyle(SizeType.Absolute, 32f));  // Top bar
            peqGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 44f));   // Taller OLED EQ Graph (±10 dB)
            peqGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 56f));   // Rotary Dial Matrix

            // Top Header Row
            var topBar = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = new Padding(0, 0, 0, 4) };
            peqEnable.Size = new Size(44, 26);
            peqTitle.ForeColor = AurallisTheme.TextPrimary;
            peqTitle.Font = AurallisTheme.DisplayFont(11.0f, FontStyle.Bold);
            peqTitle.AutoSize = true;
            slotCombo.Dock = DockStyle.None;
            slotCombo.Font = AurallisTheme.UiFont(9.0f);
            slotCombo.ItemHeight = 24;
            renameBtn.Font = AurallisTheme.UiBoldFont(8.4f);
            importBtn.Font = AurallisTheme.UiBoldFont(8.4f);
            exportBtn.Font = AurallisTheme.UiBoldFont(8.4f);
            resetBtn.Font = AurallisTheme.UiBoldFont(8.4f);

            topBar.Controls.Add(peqEnable);
            topBar.Controls.Add(peqTitle);
            topBar.Controls.Add(slotCombo);
            topBar.Controls.Add(renameBtn);
            topBar.Controls.Add(importBtn);
            topBar.Controls.Add(exportBtn);
            topBar.Controls.Add(resetBtn);
            Action layoutTopBar = () => {
                if (topBar.ClientSize.Width <= 0) return;
                float sc = 1f;
                using (var g = topBar.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int h = topBar.ClientSize.Height;
                int bh = Math.Min(h - 2, AurallisTheme.S(27f, sc));
                int by = Math.Max(0, (h - bh) / 2);
                int gap = AurallisTheme.S(6f, sc);

                int swW = AurallisTheme.S(42f, sc);
                peqEnable.SetBounds(0, by, swW, bh);
                peqTitle.Location = new Point(swW + AurallisTheme.S(4f, sc), Math.Max(0, (h - peqTitle.PreferredHeight) / 2));

                int rW = AurallisTheme.S(72f, sc);
                int iW = AurallisTheme.S(78f, sc);
                int eW = AurallisTheme.S(84f, sc);
                int cW = AurallisTheme.S(58f, sc);
                int rx = topBar.ClientSize.Width;
                resetBtn.SetBounds(rx - cW, by, cW, bh); rx -= cW + gap;
                exportBtn.SetBounds(rx - eW, by, eW, bh); rx -= eW + gap;
                importBtn.SetBounds(rx - iW, by, iW, bh); rx -= iW + gap;
                renameBtn.SetBounds(rx - rW, by, rW, bh); rx -= rW + gap;

                int leftLimit = peqTitle.Right + AurallisTheme.S(14f, sc);
                int cbW = Math.Max(AurallisTheme.S(120f, sc), Math.Min(AurallisTheme.S(210f, sc), rx - leftLimit));
                int cbX = rx - cbW;
                slotCombo.SetBounds(cbX, Math.Max(0, (h - slotCombo.Height) / 2), cbW, slotCombo.Height);
            };
            topBar.Resize += (s, e) => layoutTopBar();
            topBar.Layout += (s, e) => layoutTopBar();
            peqGrid.Controls.Add(topBar, 0, 0);

            // Row 1: OLED EQ Frequency Response Graph
            eqGraph.Dock = DockStyle.Fill;
            eqGraph.Margin = new Padding(0, 2, 0, 6);
            peqGrid.Controls.Add(eqGraph, 0, 1);

            // Row 2: Rotary Dial Matrix (Preamp | Row Labels | 6 Band Columns)
            var matrix = new TableLayoutPanel {
                ColumnCount = 8,
                RowCount = 4,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            matrix.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 13.0f)); // Col 0: Preamp + Bank
            matrix.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 6.0f));  // Col 1: Gain / Freq / Q labels
            for (int c = 0; c < 6; c++)
                matrix.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 13.5f)); // Cols 2..7: 6 Band columns

            matrix.RowStyles.Add(new RowStyle(SizeType.Absolute, 25f)); // Band ON/OFF + Filter Type pill
            matrix.RowStyles.Add(new RowStyle(SizeType.Percent, 33.4f)); // Gain
            matrix.RowStyles.Add(new RowStyle(SizeType.Percent, 33.3f)); // Freq
            matrix.RowStyles.Add(new RowStyle(SizeType.Percent, 33.3f)); // Q

            // Col 0: Preamp header + Preamp dial + Auto + Bank 1-6 / 7-12
            preampHeader.ForeColor = AurallisTheme.Gold;
            preampHeader.Font = AurallisTheme.UiBoldFont(8.4f);
            preampHeader.Dock = DockStyle.Fill;
            preampHeader.TextAlign = ContentAlignment.MiddleCenter;
            matrix.Controls.Add(preampHeader, 0, 0);

            preampDial.Dock = DockStyle.Fill;
            preampDial.Margin = new Padding(4, 1, 8, 1);
            matrix.Controls.Add(preampDial, 0, 1);

            var autoHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = new Padding(6, 6, 10, 6) };
            autoPreampBtn.Dock = DockStyle.Fill;
            autoPreampBtn.ActiveColor = AurallisTheme.Gold;
            autoHost.Controls.Add(autoPreampBtn);
            matrix.Controls.Add(autoHost, 0, 2);

            var bankHost = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 1,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = new Padding(4, 8, 8, 8)
            };
            bankHost.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50f));
            bankHost.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50f));
            bankHost.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            bank1Btn.Dock = DockStyle.Fill;
            bank1Btn.Margin = new Padding(0, 0, 2, 0);
            bank2Btn.Dock = DockStyle.Fill;
            bank2Btn.Margin = new Padding(2, 0, 0, 0);
            bankHost.Controls.Add(bank1Btn, 0, 0);
            bankHost.Controls.Add(bank2Btn, 1, 0);
            matrix.Controls.Add(bankHost, 0, 3);

            // Col 1: Gain / Freq / Q row labels
            ConfigureRowLabel(gainRowLabel, "Gain");
            ConfigureRowLabel(freqRowLabel, "Freq");
            ConfigureRowLabel(qRowLabel, "Q");
            matrix.Controls.Add(gainRowLabel, 1, 1);
            matrix.Controls.Add(freqRowLabel, 1, 2);
            matrix.Controls.Add(qRowLabel, 1, 3);

            // Cols 2..7: 6 Band Columns
            bandCols.Clear();
            for (int c = 0; c < 6; c++)
            {
                var hdrRow = new TableLayoutPanel {
                    ColumnCount = 2,
                    RowCount = 1,
                    Dock = DockStyle.Fill,
                    BackColor = Color.Transparent,
                    Margin = new Padding(3, 0, 3, 2)
                };
                hdrRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 42f));
                hdrRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 58f));
                hdrRow.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

                var enPill = new MiniPillButton("BandEn" + c, (c + 1).ToString()) {
                    Dock = DockStyle.Fill,
                    Margin = new Padding(0, 0, 2, 0),
                    ActiveColor = AurallisTheme.Emerald
                };
                var tyPill = new MiniPillButton("BandTy" + c, "PK") {
                    Dock = DockStyle.Fill,
                    Margin = new Padding(2, 0, 0, 0),
                    ActiveColor = AurallisTheme.Gold
                };
                hdrRow.Controls.Add(enPill, 0, 0);
                hdrRow.Controls.Add(tyPill, 1, 0);
                matrix.Controls.Add(hdrRow, 2 + c, 0);

                var gDial = new MiniRotaryDial("BandGain" + c, -24.0, 24.0, 0.0, 0.1, true, false, false, FormatSignedDb) {
                    Dock = DockStyle.Fill, Margin = new Padding(2, 1, 2, 1)
                };
                var fDial = new MiniRotaryDial("BandFreq" + c, 10.0, 24000.0, 1000.0, 1.0, false, true, false, FormatFreq) {
                    Dock = DockStyle.Fill, Margin = new Padding(2, 1, 2, 1)
                };
                var qDial = new MiniRotaryDial("BandQ" + c, 0.10, 20.0, 1.41, 0.05, false, true, false, FormatQ) {
                    Dock = DockStyle.Fill, Margin = new Padding(2, 1, 2, 1)
                };
                matrix.Controls.Add(gDial, 2 + c, 1);
                matrix.Controls.Add(fDial, 2 + c, 2);
                matrix.Controls.Add(qDial, 2 + c, 3);

                bandCols.Add(new BandColumnUi {
                    EnablePill = enPill,
                    TypePill = tyPill,
                    GainDial = gDial,
                    FreqDial = fDial,
                    QDial = qDial
                });
            }

            peqGrid.Controls.Add(matrix, 0, 2);
            peqBox.Controls.Add(peqGrid);
            root.Controls.Add(peqBox, 0, 0);

            // === 2. Bottom Row: Stage & Crossfeed (Left) + 64-bit WAV Convolution (Right) ===
            var bottomRow = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 1,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            bottomRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50f));
            bottomRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50f));
            bottomRow.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            // Bottom Left: Stage & Crossfeed (0..10)
            stageCard = new DarkCard("", "CROSSFEED 0–10 · BALANCE · PHASE");
            stageCard.Dock = DockStyle.Fill;
            stageCard.Padding = new Padding(14, 36, 14, 8);
            stageCard.Margin = new Padding(0, 0, 6, 0);

            var stageGrid = new TableLayoutPanel {
                ColumnCount = 3,
                RowCount = 1,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            stageGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 38f));
            stageGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 31f));
            stageGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 31f));
            stageGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            // Col 0: Crossfeed 0-5 dial + caption
            var xfCell = new TableLayoutPanel { ColumnCount = 2, RowCount = 1, Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            xfCell.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 54f));
            xfCell.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 46f));
            xfCell.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            var xfLeft = new TableLayoutPanel { ColumnCount = 1, RowCount = 2, Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            xfLeft.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            xfLeft.RowStyles.Add(new RowStyle(SizeType.Absolute, 16f));
            xfLeft.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            ConfigureSmallHeader(crossfeedTitle);
            crossfeedDial.Dock = DockStyle.Fill;
            xfLeft.Controls.Add(crossfeedTitle, 0, 0);
            xfLeft.Controls.Add(crossfeedDial, 0, 1);
            crossfeedSub.Dock = DockStyle.Fill;
            crossfeedSub.ForeColor = AurallisTheme.TextSecondary;
            crossfeedSub.Font = AurallisTheme.UiFont(8.2f);
            crossfeedSub.TextAlign = ContentAlignment.MiddleLeft;
            xfCell.Controls.Add(xfLeft, 0, 0);
            xfCell.Controls.Add(crossfeedSub, 1, 0);
            stageGrid.Controls.Add(xfCell, 0, 0);

            // Col 1: Balance dial
            var balCell = new TableLayoutPanel { ColumnCount = 1, RowCount = 2, Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            balCell.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            balCell.RowStyles.Add(new RowStyle(SizeType.Absolute, 16f));
            balCell.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            ConfigureSmallHeader(balanceTitle);
            balanceDial.Dock = DockStyle.Fill;
            balCell.Controls.Add(balanceTitle, 0, 0);
            balCell.Controls.Add(balanceDial, 0, 1);
            stageGrid.Controls.Add(balCell, 1, 0);

            // Col 2: Polarity pill
            var polCell = new TableLayoutPanel { ColumnCount = 1, RowCount = 2, Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = new Padding(4, 0, 0, 0) };
            polCell.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            polCell.RowStyles.Add(new RowStyle(SizeType.Absolute, 16f));
            polCell.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            ConfigureSmallHeader(polarityTitle);
            var polBtnHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Padding = new Padding(4, 14, 4, 14) };
            polarityPill.Dock = DockStyle.Fill;
            polarityPill.ActiveColor = AurallisTheme.Amber;
            polBtnHost.Controls.Add(polarityPill);
            polCell.Controls.Add(polarityTitle, 0, 0);
            polCell.Controls.Add(polBtnHost, 0, 1);
            stageGrid.Controls.Add(polCell, 2, 0);

            stageCard.Body.Controls.Add(stageGrid);
            bottomRow.Controls.Add(stageCard, 0, 0);

            // Bottom Right: 64-bit Convolution (.wav)
            convCard = new DarkCard("", "FP64 PARTITIONED FFT");
            convCard.Dock = DockStyle.Fill;
            convCard.Padding = new Padding(14, 36, 14, 8);
            convCard.Margin = new Padding(6, 0, 0, 0);

            var convGrid = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 1,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            convGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 74f));
            convGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 26f));
            convGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            var convLeft = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 2,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = new Padding(0, 0, 6, 0)
            };
            convLeft.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            convLeft.RowStyles.Add(new RowStyle(SizeType.Percent, 48f));
            convLeft.RowStyles.Add(new RowStyle(SizeType.Percent, 52f));

            var convTopRow = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            convEnable.Size = new Size(92, 24);
            convFileLabel.ForeColor = AurallisTheme.TextSecondary;
            convFileLabel.Font = AurallisTheme.MonoFont(8.2f);
            convFileLabel.TextAlign = ContentAlignment.MiddleLeft;
            convFileLabel.AutoEllipsis = true;
            convTopRow.Controls.Add(convEnable);
            convTopRow.Controls.Add(convFileLabel);
            Action layoutConvTop = () => {
                if (convTopRow.ClientSize.Width <= 0) return;
                float sc = 1f;
                using (var g = convTopRow.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int h = convTopRow.ClientSize.Height;
                int ew = AurallisTheme.S(82f, sc);
                convEnable.SetBounds(0, 0, ew, h);
                convFileLabel.SetBounds(ew + AurallisTheme.S(4f, sc), 0, Math.Max(40, convTopRow.ClientSize.Width - ew - AurallisTheme.S(6f, sc)), h);
            };
            convTopRow.Resize += (s, e) => layoutConvTop();
            convTopRow.Layout += (s, e) => layoutConvTop();

            var convBtnRow = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            convBrowseBtn.Font = AurallisTheme.UiBoldFont(8.4f);
            convClearBtn.Font = AurallisTheme.UiBoldFont(8.4f);
            convBtnRow.Controls.Add(convBrowseBtn);
            convBtnRow.Controls.Add(convClearBtn);
            Action layoutConvBtns = () => {
                if (convBtnRow.ClientSize.Width <= 0) return;
                float sc = 1f;
                using (var g = convBtnRow.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int h = convBtnRow.ClientSize.Height;
                int bh = Math.Min(h - 2, AurallisTheme.S(27f, sc));
                int by = Math.Max(0, (h - bh) / 2);
                int bw = AurallisTheme.S(112f, sc);
                int cw = AurallisTheme.S(70f, sc);
                convBrowseBtn.SetBounds(0, by, bw, bh);
                convClearBtn.SetBounds(bw + AurallisTheme.S(8f, sc), by, cw, bh);
            };
            convBtnRow.Resize += (s, e) => layoutConvBtns();
            convBtnRow.Layout += (s, e) => layoutConvBtns();

            convLeft.Controls.Add(convTopRow, 0, 0);
            convLeft.Controls.Add(convBtnRow, 0, 1);
            convGrid.Controls.Add(convLeft, 0, 0);

            var convGainCell = new TableLayoutPanel { ColumnCount = 1, RowCount = 2, Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            convGainCell.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            convGainCell.RowStyles.Add(new RowStyle(SizeType.Absolute, 16f));
            convGainCell.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            ConfigureSmallHeader(convGainTitle);
            convGainDial.Dock = DockStyle.Fill;
            convGainCell.Controls.Add(convGainTitle, 0, 0);
            convGainCell.Controls.Add(convGainDial, 0, 1);
            convGrid.Controls.Add(convGainCell, 1, 0);

            convCard.Body.Controls.Add(convGrid);
            bottomRow.Controls.Add(convCard, 1, 0);

            root.Controls.Add(bottomRow, 0, 1);
            Controls.Add(root);
        }

        private static void ConfigureRowLabel(Label lbl, string text)
        {
            lbl.Text = text;
            lbl.ForeColor = AurallisTheme.TextMuted;
            lbl.Font = AurallisTheme.MonoFont(8.2f, FontStyle.Bold);
            lbl.Dock = DockStyle.Fill;
            lbl.TextAlign = ContentAlignment.MiddleRight;
            lbl.Padding = new Padding(0, 0, 4, 0);
        }

        private static void ConfigureSmallHeader(Label lbl)
        {
            lbl.ForeColor = AurallisTheme.TextMuted;
            lbl.Font = AurallisTheme.UiBoldFont(8.0f);
            lbl.Dock = DockStyle.Fill;
            lbl.TextAlign = ContentAlignment.MiddleCenter;
        }

        internal void ApplyLanguage()
        {
            peqTitle.Text = "PARAMETRIC EQ";
            renameBtn.Text = L10n.T("名称変更", "Rename");
            importBtn.Text = L10n.T("読込", "Import");
            exportBtn.Text = L10n.T("書出", "Export");
            resetBtn.Text = L10n.T("初期化", "Reset");
            preampHeader.Text = L10n.T("Preamp", "Preamp");
            autoPreampBtn.Text = L10n.T("自動補正", "Auto");
            gainRowLabel.Text = "Gain";
            freqRowLabel.Text = "Freq";
            qRowLabel.Text = "Q";

            stageCard.SetHeader(L10n.T("音場・クロスフィード", "Stage & Crossfeed"), "CROSSFEED 0–10 · BALANCE · PHASE");
            crossfeedTitle.Text = L10n.T("クロスフィード", "Crossfeed");
            balanceTitle.Text = L10n.T("バランス", "Balance");
            polarityTitle.Text = L10n.T("極性", "Polarity");

            convCard.SetHeader(L10n.T("コンボリューション (.wav)", "Convolution (.wav)"), "FP64 PARTITIONED FFT");
            convEnable.Text = L10n.T("有効", "On");
            convBrowseBtn.Text = L10n.T("WAV を選択…", "Select WAV…");
            convClearBtn.Text = L10n.T("解除", "Clear");
            convGainTitle.Text = "Gain";

            SyncFromSettings();
        }

        internal void SyncFromSettings()
        {
            populating = true;
            try
            {
                settings.Normalize();
                peqEnable.Checked = settings.PeqEnabled;

                var slotChoices = new List<Choice>();
                for (int i = 0; i < PreDspSettings.SlotCount; i++)
                {
                    slotChoices.Add(new Choice(i.ToString(CultureInfo.InvariantCulture),
                        "[" + (i + 1).ToString(CultureInfo.InvariantCulture) + "] " + settings.PeqSlots[i].Name));
                }
                slotCombo.BeginUpdate();
                try
                {
                    slotCombo.Items.Clear();
                    slotCombo.Items.AddRange(slotChoices.Cast<object>().ToArray());
                    slotCombo.SelectedIndex = Math.Max(0, Math.Min(slotChoices.Count - 1, settings.ActivePeqSlot));
                }
                finally { slotCombo.EndUpdate(); }

                var slot = settings.ActiveSlot();
                preampDial.SetValueSilent(slot.PreampDb);

                bool bank2HasActive = false;
                for (int i = 6; i < slot.Bands.Count; i++) if (slot.Bands[i].Enabled) bank2HasActive = true;
                bank1Btn.Active = (currentBank == 0);
                bank2Btn.Active = (currentBank == 1);
                bank1Btn.ActiveColor = AurallisTheme.Gold;
                bank2Btn.ActiveColor = bank2HasActive ? AurallisTheme.Emerald : AurallisTheme.Gold;
                bank1Btn.Text = "1–6";
                bank2Btn.Text = bank2HasActive ? "7–12•" : "7–12";

                int baseIdx = currentBank * 6;
                for (int c = 0; c < 6; c++)
                {
                    int bIdx = baseIdx + c;
                    var col = bandCols[c];
                    var b = slot.Bands[bIdx];
                    bool activeBand = settings.PeqEnabled && b.Enabled;
                    col.EnablePill.Text = (bIdx + 1).ToString(CultureInfo.InvariantCulture);
                    col.EnablePill.Active = b.Enabled;
                    col.TypePill.Text = b.Type;
                    col.TypePill.Active = (bIdx == selectedBand);

                    col.GainDial.SetValueSilent(b.GainDb);
                    col.GainDial.Enabled = (b.Type != "LP" && b.Type != "HP");
                    col.GainDial.ActiveAccent = activeBand;

                    col.FreqDial.SetValueSilent(b.FreqHz);
                    col.FreqDial.ActiveAccent = activeBand;

                    col.QDial.SetValueSilent(b.Q);
                    col.QDial.ActiveAccent = activeBand;
                }

                crossfeedDial.SetValueSilent(settings.CrossfeedLevel);
                crossfeedDial.ActiveAccent = (settings.CrossfeedLevel > 0);
                crossfeedSub.Text = CrossfeedCaption(settings.CrossfeedLevel);
                crossfeedSub.ForeColor = settings.CrossfeedLevel > 0 ? AurallisTheme.Emerald : AurallisTheme.TextMuted;

                balanceDial.SetValueSilent(settings.BalanceDb);
                balanceDial.ActiveAccent = (Math.Abs(settings.BalanceDb) > 0.05);

                polarityPill.Active = settings.InvertPolarity;
                polarityPill.Text = settings.InvertPolarity
                    ? L10n.T("180° 反転", "180° Inv")
                    : L10n.T("正相", "Normal");

                convEnable.Checked = settings.ConvEnabled;
                if (String.IsNullOrWhiteSpace(settings.ConvPath))
                {
                    convFileLabel.Text = L10n.T("未選択（REW / AutoEQ .wav）", "None (REW / AutoEQ .wav)");
                    convFileLabel.ForeColor = AurallisTheme.TextMuted;
                }
                else
                {
                    convFileLabel.Text = Path.GetFileName(settings.ConvPath);
                    convFileLabel.ForeColor = settings.ConvEnabled ? AurallisTheme.GoldBright : AurallisTheme.TextSecondary;
                }
                convGainDial.SetValueSilent(settings.ConvGainDb);
                convGainDial.ActiveAccent = settings.ConvEnabled && !String.IsNullOrWhiteSpace(settings.ConvPath);

                eqGraph.BindSettings(settings, selectedBand);
            }
            finally { populating = false; }
        }

        private void ScheduleLiveApply()
        {
            eqGraph.BindSettings(settings, selectedBand);
            applyDebounce.Stop();
            applyDebounce.Start();
        }

        private void Bind()
        {
            peqEnable.CheckedChanged += (s, e) => {
                if (populating) return;
                settings.PeqEnabled = peqEnable.Checked;
                SyncFromSettings();
                ScheduleLiveApply();
            };

            slotCombo.SelectedIndexChanged += (s, e) => {
                if (populating) return;
                var ch = slotCombo.SelectedItem as Choice;
                int idx;
                if (ch != null && Int32.TryParse(ch.Value, out idx) && idx >= 0 && idx < PreDspSettings.SlotCount)
                {
                    settings.ActivePeqSlot = idx;
                    SyncFromSettings();
                    ScheduleLiveApply();
                }
            };

            renameBtn.Click += (s, e) => {
                var slot = settings.ActiveSlot();
                string renamed = PromptRename(slot.Name);
                if (!String.IsNullOrWhiteSpace(renamed))
                {
                    slot.Name = renamed;
                    SyncFromSettings();
                    ScheduleLiveApply();
                }
            };

            importBtn.Click += (s, e) => {
                using (var ofd = new OpenFileDialog())
                {
                    ofd.Title = L10n.T("PEQ プリセットをインポート", "Import PEQ Preset");
                    ofd.Filter = "Equalizer APO / AutoEQ (*.txt)|*.txt|Aurallis PEQ XML (*.xml)|*.xml|All Files (*.*)|*.*";
                    if (ofd.ShowDialog(FindForm()) == DialogResult.OK)
                    {
                        try
                        {
                            var imported = DspPresetStore.ImportPreset(ofd.FileName, settings.ActivePeqSlot);
                            settings.PeqSlots[settings.ActivePeqSlot] = imported;
                            settings.PeqEnabled = true;
                            SyncFromSettings();
                            ScheduleLiveApply();
                        }
                        catch (Exception ex)
                        {
                            MessageBox.Show(FindForm(),
                                L10n.T("インポートに失敗しました:\n", "Failed to import preset:\n") + ex.GetBaseException().Message,
                                "Aurallis Core", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                        }
                    }
                }
            };

            exportBtn.Click += (s, e) => {
                var slot = settings.ActiveSlot();
                using (var sfd = new SaveFileDialog())
                {
                    sfd.Title = L10n.T("PEQ プリセットをエクスポート", "Export PEQ Preset");
                    sfd.Filter = "Equalizer APO / AutoEQ (*.txt)|*.txt|Aurallis PEQ XML (*.xml)|*.xml";
                    string safeName = (slot.Name ?? "Preset").Replace("\\", "_").Replace("/", "_").Replace(":", "_");
                    sfd.FileName = safeName + ".txt";
                    if (sfd.ShowDialog(FindForm()) == DialogResult.OK)
                    {
                        try { DspPresetStore.ExportPreset(sfd.FileName, slot); }
                        catch (Exception ex)
                        {
                            MessageBox.Show(FindForm(),
                                L10n.T("エクスポートに失敗しました:\n", "Failed to export preset:\n") + ex.GetBaseException().Message,
                                "Aurallis Core", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                        }
                    }
                }
            };

            resetBtn.Click += (s, e) => {
                var slot = settings.ActiveSlot();
                string keep = slot.Name;
                slot.ResetBands();
                slot.Name = keep;
                SyncFromSettings();
                ScheduleLiveApply();
            };

            preampDial.ValueChanged += (s, e) => {
                if (populating) return;
                settings.ActiveSlot().PreampDb = preampDial.Value;
                ScheduleLiveApply();
            };

            autoPreampBtn.Click += (s, e) => {
                var slot = settings.ActiveSlot();
                slot.PreampDb = slot.ComputeRecommendedPreampDb();
                SyncFromSettings();
                ScheduleLiveApply();
            };

            bank1Btn.Click += (s, e) => { currentBank = 0; SyncFromSettings(); };
            bank2Btn.Click += (s, e) => { currentBank = 1; SyncFromSettings(); };

            for (int c = 0; c < 6; c++)
            {
                int colIndex = c;
                var col = bandCols[c];
                col.EnablePill.Click += (s, e) => {
                    int bIdx = currentBank * 6 + colIndex;
                    var b = settings.ActiveSlot().Bands[bIdx];
                    b.Enabled = !b.Enabled;
                    selectedBand = bIdx;
                    SyncFromSettings();
                    ScheduleLiveApply();
                };
                col.TypePill.Click += (s, e) => {
                    int bIdx = currentBank * 6 + colIndex;
                    typeMenuTargetSlotIndex = bIdx;
                    selectedBand = bIdx;
                    eqGraph.SelectedBand = selectedBand;
                    typeMenu.Show(col.TypePill, new Point(0, col.TypePill.Height));
                };
                col.GainDial.Interacted += (s, e) => SelectBand(currentBank * 6 + colIndex);
                col.FreqDial.Interacted += (s, e) => SelectBand(currentBank * 6 + colIndex);
                col.QDial.Interacted += (s, e) => SelectBand(currentBank * 6 + colIndex);

                col.GainDial.ValueChanged += (s, e) => {
                    if (populating) return;
                    int bIdx = currentBank * 6 + colIndex;
                    var b = settings.ActiveSlot().Bands[bIdx];
                    b.GainDb = col.GainDial.Value;
                    if (!b.Enabled && Math.Abs(b.GainDb) >= 0.1)
                    {
                        b.Enabled = true;
                        col.EnablePill.Active = true;
                        col.GainDial.ActiveAccent = settings.PeqEnabled;
                        col.FreqDial.ActiveAccent = settings.PeqEnabled;
                        col.QDial.ActiveAccent = settings.PeqEnabled;
                    }
                    selectedBand = bIdx;
                    ScheduleLiveApply();
                };
                col.FreqDial.ValueChanged += (s, e) => {
                    if (populating) return;
                    int bIdx = currentBank * 6 + colIndex;
                    settings.ActiveSlot().Bands[bIdx].FreqHz = col.FreqDial.Value;
                    selectedBand = bIdx;
                    ScheduleLiveApply();
                };
                col.QDial.ValueChanged += (s, e) => {
                    if (populating) return;
                    int bIdx = currentBank * 6 + colIndex;
                    settings.ActiveSlot().Bands[bIdx].Q = col.QDial.Value;
                    selectedBand = bIdx;
                    ScheduleLiveApply();
                };
            }

            crossfeedDial.ValueChanged += (s, e) => {
                if (populating) return;
                settings.CrossfeedLevel = (int)Math.Round(crossfeedDial.Value);
                crossfeedDial.ActiveAccent = (settings.CrossfeedLevel > 0);
                crossfeedSub.Text = CrossfeedCaption(settings.CrossfeedLevel);
                crossfeedSub.ForeColor = settings.CrossfeedLevel > 0 ? AurallisTheme.Emerald : AurallisTheme.TextMuted;
                ScheduleLiveApply();
            };

            balanceDial.ValueChanged += (s, e) => {
                if (populating) return;
                settings.BalanceDb = balanceDial.Value;
                balanceDial.ActiveAccent = (Math.Abs(settings.BalanceDb) > 0.05);
                ScheduleLiveApply();
            };

            polarityPill.Click += (s, e) => {
                settings.InvertPolarity = !settings.InvertPolarity;
                SyncFromSettings();
                ScheduleLiveApply();
            };

            convEnable.CheckedChanged += (s, e) => {
                if (populating) return;
                settings.ConvEnabled = convEnable.Checked;
                SyncFromSettings();
                ScheduleLiveApply();
            };

            convBrowseBtn.Click += (s, e) => {
                using (var ofd = new OpenFileDialog())
                {
                    ofd.Title = L10n.T("インパルス応答 (.wav) を選択", "Select Impulse Response (.wav)");
                    ofd.Filter = "WAV Impulse Response (*.wav)|*.wav|All Files (*.*)|*.*";
                    if (ofd.ShowDialog(FindForm()) == DialogResult.OK)
                    {
                        settings.ConvPath = ofd.FileName;
                        settings.ConvEnabled = true;
                        SyncFromSettings();
                        ScheduleLiveApply();
                    }
                }
            };

            convClearBtn.Click += (s, e) => {
                settings.ConvPath = "";
                settings.ConvEnabled = false;
                SyncFromSettings();
                ScheduleLiveApply();
            };

            convGainDial.ValueChanged += (s, e) => {
                if (populating) return;
                settings.ConvGainDb = convGainDial.Value;
                ScheduleLiveApply();
            };
        }

        private void SelectBand(int bIdx)
        {
            if (selectedBand == bIdx) return;
            selectedBand = bIdx;
            int baseIdx = currentBank * 6;
            for (int c = 0; c < 6; c++)
                bandCols[c].TypePill.Active = (baseIdx + c == selectedBand);
            eqGraph.SelectedBand = selectedBand;
        }

        private string PromptRename(string currentName)
        {
            using (var dlg = new Form())
            {
                dlg.Text = L10n.T("プリセット名の変更", "Rename PEQ Preset");
                dlg.FormBorderStyle = FormBorderStyle.FixedDialog;
                dlg.MaximizeBox = false;
                dlg.MinimizeBox = false;
                dlg.ShowInTaskbar = false;
                dlg.StartPosition = FormStartPosition.CenterParent;
                dlg.BackColor = AurallisTheme.BgChassis;
                dlg.ForeColor = AurallisTheme.TextPrimary;
                dlg.Font = AurallisTheme.UiFont(9.5f);
                dlg.ClientSize = new Size(360, 128);
                dlg.HandleCreated += (s, e) => AurallisTheme.EnableDarkTitleBar(dlg.Handle);

                var lbl = new Label {
                    Text = L10n.T("新しいプリセット名を入力してください:", "Enter a new preset name:"),
                    ForeColor = AurallisTheme.TextSecondary,
                    Location = new Point(16, 14),
                    AutoSize = true
                };
                var tb = new TextBox {
                    Text = currentName ?? "",
                    BackColor = AurallisTheme.BgControl,
                    ForeColor = AurallisTheme.TextPrimary,
                    BorderStyle = BorderStyle.FixedSingle,
                    Location = new Point(16, 40),
                    Width = 328
                };
                var ok = new DarkButton("RenameOk", L10n.T("決定", "OK"), true) { Location = new Point(254, 80), Size = new Size(90, 32) };
                var cancel = new DarkButton("RenameCancel", L10n.T("キャンセル", "Cancel"), false) { Location = new Point(156, 80), Size = new Size(90, 32) };
                ok.Click += (s, e) => { dlg.DialogResult = DialogResult.OK; dlg.Close(); };
                cancel.Click += (s, e) => { dlg.DialogResult = DialogResult.Cancel; dlg.Close(); };
                tb.KeyDown += (s, e) => {
                    if (e.KeyCode == Keys.Enter) { dlg.DialogResult = DialogResult.OK; dlg.Close(); e.Handled = true; }
                    else if (e.KeyCode == Keys.Escape) { dlg.DialogResult = DialogResult.Cancel; dlg.Close(); e.Handled = true; }
                };
                dlg.Controls.Add(lbl);
                dlg.Controls.Add(tb);
                dlg.Controls.Add(cancel);
                dlg.Controls.Add(ok);
                if (dlg.ShowDialog(FindForm()) == DialogResult.OK && !String.IsNullOrWhiteSpace(tb.Text))
                    return tb.Text.Trim();
            }
            return null;
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                applyDebounce.Stop();
                applyDebounce.Dispose();
                typeMenu.Dispose();
            }
            base.Dispose(disposing);
        }
    }
}

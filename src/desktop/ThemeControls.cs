using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace AurallisCore.Desktop
{
    internal static class AurallisTheme
    {
        // High-end audio chassis dark palette (Obsidian + Anodized Graphite + Champagne Gold)
        internal static readonly Color BgChassis     = Color.FromArgb(11, 14, 19);
        internal static readonly Color BgHeader      = Color.FromArgb(15, 19, 27);
        internal static readonly Color BgCard        = Color.FromArgb(19, 24, 34);
        internal static readonly Color BgOled        = Color.FromArgb(8, 11, 16);
        internal static readonly Color BgControl     = Color.FromArgb(25, 32, 46);
        internal static readonly Color BgControlHov  = Color.FromArgb(33, 42, 60);
        internal static readonly Color BgControlDis  = Color.FromArgb(17, 21, 30);

        internal static readonly Color BorderSubtle  = Color.FromArgb(36, 45, 62);
        internal static readonly Color BorderControl = Color.FromArgb(48, 60, 82);
        internal static readonly Color BorderOled    = Color.FromArgb(30, 40, 56);

        internal static readonly Color TextPrimary   = Color.FromArgb(238, 242, 247);
        internal static readonly Color TextSecondary = Color.FromArgb(148, 162, 184);
        internal static readonly Color TextMuted     = Color.FromArgb(95, 110, 134);
        internal static readonly Color TextDisabled  = Color.FromArgb(84, 96, 116);

        internal static readonly Color Gold          = Color.FromArgb(212, 176, 108);
        internal static readonly Color GoldBright    = Color.FromArgb(234, 204, 144);
        internal static readonly Color GoldDim       = Color.FromArgb(108, 90, 56);
        internal static readonly Color GoldDarkBg    = Color.FromArgb(44, 36, 22);

        internal static readonly Color Emerald       = Color.FromArgb(52, 211, 153);
        internal static readonly Color EmeraldBg     = Color.FromArgb(16, 48, 39);
        internal static readonly Color EmeraldBorder = Color.FromArgb(38, 112, 88);

        internal static readonly Color Amber         = Color.FromArgb(238, 162, 74);
        internal static readonly Color AmberBg       = Color.FromArgb(54, 34, 16);
        internal static readonly Color AmberBorder   = Color.FromArgb(124, 78, 34);

        internal static readonly Color IceBlue       = Color.FromArgb(122, 178, 245);
        internal static readonly Color IceBlueBg     = Color.FromArgb(20, 34, 54);
        internal static readonly Color IceBlueBorder = Color.FromArgb(48, 78, 118);

        private static readonly string UiFamily;
        private static readonly string UiSemiFamily;
        private static readonly string DisplayFamily;
        private static readonly string MonoFamily;

        static AurallisTheme()
        {
            UiFamily      = PickFamily(new[] { "Yu Gothic UI", "BIZ UDPGothic", "Meiryo UI", "Segoe UI" });
            UiSemiFamily  = PickFamily(new[] { "Yu Gothic UI Semibold", "Yu Gothic UI", "BIZ UDPGothic", "Segoe UI Semibold" });
            DisplayFamily = PickFamily(new[] { "Bahnschrift SemiLight", "Bahnschrift", "Segoe UI Variable Display", "Segoe UI" });
            MonoFamily    = PickFamily(new[] { "Cascadia Mono SemiLight", "Cascadia Mono", "Consolas", "Courier New" });
        }

        private static string PickFamily(string[] candidates)
        {
            try
            {
                using (var fc = new InstalledFontCollection())
                {
                    foreach (var name in candidates)
                    {
                        foreach (var fam in fc.Families)
                        {
                            if (String.Equals(fam.Name, name, StringComparison.OrdinalIgnoreCase))
                                return fam.Name;
                        }
                    }
                }
            }
            catch { }
            return SystemFonts.MessageBoxFont.FontFamily.Name;
        }

        internal static Font UiFont(float size, FontStyle style = FontStyle.Regular)
        {
            return new Font(UiFamily, size, style, GraphicsUnit.Point);
        }

        internal static Font UiBoldFont(float size)
        {
            return new Font(UiSemiFamily, size, FontStyle.Regular, GraphicsUnit.Point);
        }

        internal static Font DisplayFont(float size, FontStyle style = FontStyle.Regular)
        {
            return new Font(DisplayFamily, size, style, GraphicsUnit.Point);
        }

        internal static Font MonoFont(float size, FontStyle style = FontStyle.Regular)
        {
            return new Font(MonoFamily, size, style, GraphicsUnit.Point);
        }

        internal static float DpiScale(Graphics g)
        {
            return (g != null && g.DpiY > 1f) ? (g.DpiY / 96f) : 1f;
        }

        internal static int S(float px, float scale)
        {
            return (int)Math.Round(px * scale);
        }

        internal static int LineHeight(Graphics g, Font font)
        {
            return TextRenderer.MeasureText(g, "Ag", font, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Height;
        }

        [DllImport("dwmapi.dll")]
        private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

        internal static void EnableDarkTitleBar(IntPtr hwnd)
        {
            if (hwnd == IntPtr.Zero) return;
            try
            {
                int dark = 1;
                // DWMWA_USE_IMMERSIVE_DARK_MODE: 20 on Win11 / Win10 20H1+, 19 on older Win10 1903
                if (DwmSetWindowAttribute(hwnd, 20, ref dark, sizeof(int)) != 0)
                    DwmSetWindowAttribute(hwnd, 19, ref dark, sizeof(int));
            }
            catch { }
        }

        internal static Icon CreateAppIcon()
        {
            try
            {
                string exePath = typeof(AurallisTheme).Assembly.Location;
                if (String.IsNullOrEmpty(exePath)) exePath = Application.ExecutablePath;
                if (!String.IsNullOrEmpty(exePath) && System.IO.File.Exists(exePath))
                {
                    var extracted = Icon.ExtractAssociatedIcon(exePath);
                    if (extracted != null) return extracted;
                }
            }
            catch { }
            using (var bmp = new Bitmap(32, 32))
            using (var g = Graphics.FromImage(bmp))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.Clear(Color.Transparent);
                var rect = new RectangleF(1f, 1f, 29f, 29f);
                using (var path = RoundedRect(rect, 7f))
                using (var bg = new LinearGradientBrush(rect, Color.FromArgb(26, 33, 46), BgOled, 45f))
                using (var pen = new Pen(Gold, 1.6f))
                {
                    g.FillPath(bg, path);
                    g.DrawPath(pen, path);
                }
                // Bespoke geometric 'A' monogram + golden arc
                using (var p = new Pen(GoldBright, 2.2f))
                {
                    p.StartCap = LineCap.Round;
                    p.EndCap = LineCap.Round;
                    p.LineJoin = LineJoin.Round;
                    g.DrawLine(p, 9.5f, 23.5f, 16f, 8.5f);
                    g.DrawLine(p, 16f, 8.5f, 22.5f, 23.5f);
                    g.DrawLine(p, 12f, 18.5f, 20f, 18.5f);
                }
                IntPtr hIcon = bmp.GetHicon();
                return Icon.FromHandle(hIcon);
            }
        }

        internal static GraphicsPath RoundedRect(RectangleF bounds, float radius)
        {
            var path = new GraphicsPath();
            float d = Math.Min(radius * 2f, Math.Min(bounds.Width, bounds.Height));
            if (d <= 0.5f)
            {
                path.AddRectangle(bounds);
                return path;
            }
            path.AddArc(bounds.X, bounds.Y, d, d, 180, 90);
            path.AddArc(bounds.Right - d, bounds.Y, d, d, 270, 90);
            path.AddArc(bounds.Right - d, bounds.Bottom - d, d, d, 0, 90);
            path.AddArc(bounds.X, bounds.Bottom - d, d, d, 90, 90);
            path.CloseFigure();
            return path;
        }
    }

    internal sealed class DarkCard : Panel
    {
        private string cardTitle;
        private string cardSubTitle;
        private readonly Panel contentHost;

        internal DarkCard(string title, string subTitle = "")
        {
            cardTitle = title ?? "";
            cardSubTitle = subTitle ?? "";
            DoubleBuffered = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            BackColor = AurallisTheme.BgCard;
            ForeColor = AurallisTheme.TextPrimary;
            Padding = new Padding(18, 44, 18, 16);

            contentHost = new Panel {
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            Controls.Add(contentHost);
        }

        internal Panel Body { get { return contentHost; } }

        internal void SetHeader(string title, string subTitle)
        {
            cardTitle = title ?? "";
            cardSubTitle = subTitle ?? "";
            Invalidate();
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
            using (var bg = new SolidBrush(AurallisTheme.BgCard))
            using (var border = new Pen(AurallisTheme.BorderSubtle, 1f))
            {
                g.FillPath(bg, path);
                g.DrawPath(border, path);
            }

            int padX = AurallisTheme.S(18f, s);
            int headerH = Math.Max(AurallisTheme.S(36f, s), Padding.Top - AurallisTheme.S(6f, s));

            using (var titleFont = AurallisTheme.UiBoldFont(10.0f))
            using (var subFont = AurallisTheme.DisplayFont(8.4f))
            {
                int titleH = AurallisTheme.LineHeight(g, titleFont);
                int barH = Math.Max(AurallisTheme.S(13f, s), titleH - AurallisTheme.S(4f, s));
                int barY = (headerH - barH) / 2 + AurallisTheme.S(1f, s);

                using (var goldBrush = new SolidBrush(AurallisTheme.Gold))
                    g.FillRectangle(goldBrush, padX, barY, Math.Max(2.5f, 3f * s), barH);

                int subW = 0;
                if (!String.IsNullOrEmpty(cardSubTitle))
                {
                    subW = TextRenderer.MeasureText(g, cardSubTitle, subFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPrefix).Width + AurallisTheme.S(8f, s);
                    var subRect = new Rectangle(Width - padX - subW, 0, subW, headerH);
                    TextRenderer.DrawText(g, cardSubTitle, subFont, subRect, AurallisTheme.TextMuted,
                        TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                }

                int titleX = padX + AurallisTheme.S(10f, s);
                int titleW = Math.Max(40, Width - titleX - padX - subW);
                TextRenderer.DrawText(g, cardTitle, titleFont, new Rectangle(titleX, 0, titleW, headerH), AurallisTheme.TextPrimary,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
            }

            // Subtle header divider
            using (var sep = new Pen(Color.FromArgb(28, 36, 50), 1f))
                g.DrawLine(sep, AurallisTheme.S(16f, s), headerH, Width - AurallisTheme.S(16f, s), headerH);
        }
    }

    internal sealed class DarkButton : Control
    {
        private bool primary;
        private bool hovered;
        private bool pressed;

        internal DarkButton(string name, string text, bool isPrimary = false)
        {
            Name = name;
            Text = text;
            primary = isPrimary;
            DoubleBuffered = true;
            Cursor = Cursors.Hand;
            Font = AurallisTheme.UiBoldFont(9.5f);
            Size = new Size(isPrimary ? 116 : 112, 36);
            TabStop = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw |
                     ControlStyles.Selectable | ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
        }

        internal bool IsPrimary
        {
            get { return primary; }
            set { primary = value; Invalidate(); }
        }

        protected override void OnTextChanged(EventArgs e)
        {
            base.OnTextChanged(e);
            Invalidate();
        }

        protected override void OnEnabledChanged(EventArgs e)
        {
            base.OnEnabledChanged(e);
            Cursor = Enabled ? Cursors.Hand : Cursors.Default;
            hovered = false;
            pressed = false;
            Invalidate();
        }

        protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; pressed = false; Invalidate(); }
        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (e.Button == MouseButtons.Left && Enabled) { Focus(); pressed = true; Invalidate(); }
        }
        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            if (pressed)
            {
                pressed = false;
                Invalidate();
            }
        }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (Enabled && (e.KeyCode == Keys.Space || e.KeyCode == Keys.Enter))
            {
                OnClick(EventArgs.Empty);
                e.Handled = true;
            }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;

            Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgHeader;
            g.Clear(parentBg);

            Color bgTop, bgBot, borderCol, fg;
            if (!Enabled)
            {
                bgTop = bgBot = AurallisTheme.BgControlDis;
                borderCol = Color.FromArgb(30, 38, 52);
                fg = AurallisTheme.TextDisabled;
            }
            else if (primary)
            {
                bgTop = pressed ? Color.FromArgb(182, 148, 86) : (hovered ? Color.FromArgb(236, 206, 144) : Color.FromArgb(220, 186, 118));
                bgBot = pressed ? Color.FromArgb(156, 124, 68) : (hovered ? Color.FromArgb(208, 174, 108) : Color.FromArgb(188, 152, 86));
                borderCol = hovered ? AurallisTheme.GoldBright : AurallisTheme.Gold;
                fg = Color.FromArgb(14, 17, 22);
            }
            else
            {
                bgTop = pressed ? Color.FromArgb(20, 26, 38) : (hovered ? Color.FromArgb(36, 46, 66) : Color.FromArgb(28, 36, 52));
                bgBot = pressed ? Color.FromArgb(18, 22, 32) : (hovered ? Color.FromArgb(29, 38, 55) : Color.FromArgb(22, 28, 41));
                borderCol = hovered ? AurallisTheme.Gold : AurallisTheme.BorderControl;
                fg = AurallisTheme.TextPrimary;
            }

            var rect = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
            using (var path = AurallisTheme.RoundedRect(rect, 7f))
            using (var grad = new LinearGradientBrush(rect, bgTop, bgBot, LinearGradientMode.Vertical))
            using (var pen = new Pen(borderCol, 1f))
            {
                g.FillPath(grad, path);
                g.DrawPath(pen, path);
            }

            TextRenderer.DrawText(g, Text, Font, new Rectangle(4, 0, Width - 8, Height), fg,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
        }
    }

    internal sealed class DarkComboBox : ComboBox
    {
        private bool hovered;

        internal DarkComboBox(string name)
        {
            Name = name;
            DropDownStyle = ComboBoxStyle.DropDownList;
            DrawMode = DrawMode.OwnerDrawFixed;
            FlatStyle = FlatStyle.Flat;
            IntegralHeight = false;
            DropDownHeight = 280;
            ItemHeight = 26;
            BackColor = AurallisTheme.BgControl;
            ForeColor = AurallisTheme.TextPrimary;
            Font = AurallisTheme.UiFont(9.5f);
            Dock = DockStyle.Fill;
        }

        protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; Invalidate(); }
        protected override void OnGotFocus(EventArgs e) { base.OnGotFocus(e); Invalidate(); }
        protected override void OnLostFocus(EventArgs e) { base.OnLostFocus(e); Invalidate(); }
        protected override void OnEnabledChanged(EventArgs e) { base.OnEnabledChanged(e); Invalidate(); }

        protected override void OnDrawItem(DrawItemEventArgs e)
        {
            if (e.Index < 0 || e.Index >= Items.Count) return;
            bool selected = (e.State & DrawItemState.Selected) != 0;
            bool editBox = (e.State & DrawItemState.ComboBoxEdit) != 0;

            Color bg = !Enabled ? AurallisTheme.BgControlDis
                     : (selected && !editBox) ? Color.FromArgb(44, 54, 74)
                     : AurallisTheme.BgControl;
            Color fg = !Enabled ? AurallisTheme.TextDisabled
                     : (selected && !editBox) ? AurallisTheme.GoldBright
                     : AurallisTheme.TextPrimary;

            using (var b = new SolidBrush(bg))
                e.Graphics.FillRectangle(b, e.Bounds);

            if (selected && !editBox)
            {
                using (var bar = new SolidBrush(AurallisTheme.Gold))
                    e.Graphics.FillRectangle(bar, e.Bounds.X, e.Bounds.Y + 3, 3, e.Bounds.Height - 6);
            }

            string text = GetItemText(Items[e.Index]);
            var textRect = new Rectangle(e.Bounds.X + 8, e.Bounds.Y, e.Bounds.Width - 14, e.Bounds.Height);
            TextRenderer.DrawText(e.Graphics, text, Font, textRect, fg,
                TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
        }

        protected override void WndProc(ref Message m)
        {
            base.WndProc(ref m);
            // WM_PAINT = 0x000F: paint custom luxury dark chrome over the native Win32 frame
            if (m.Msg == 0x000F)
            {
                using (var g = Graphics.FromHwnd(Handle))
                {
                    g.SmoothingMode = SmoothingMode.AntiAlias;
                    Color bg = !Enabled ? AurallisTheme.BgControlDis
                             : (hovered || Focused) ? AurallisTheme.BgControlHov
                             : AurallisTheme.BgControl;
                    Color border = !Enabled ? Color.FromArgb(30, 38, 52)
                                 : (Focused || DroppedDown) ? AurallisTheme.Gold
                                 : hovered ? Color.FromArgb(90, 108, 138)
                                 : AurallisTheme.BorderControl;
                    Color fg = Enabled ? AurallisTheme.TextPrimary : AurallisTheme.TextDisabled;

                    using (var fill = new SolidBrush(bg))
                        g.FillRectangle(fill, 0, 0, Width, Height);
                    using (var pen = new Pen(border, 1f))
                        g.DrawRectangle(pen, 0, 0, Width - 1, Height - 1);

                    string text = SelectedIndex >= 0 && SelectedIndex < Items.Count
                        ? GetItemText(Items[SelectedIndex]) : "";
                    var textRect = new Rectangle(10, 0, Math.Max(0, Width - 34), Height);
                    TextRenderer.DrawText(g, text, Font, textRect, fg,
                        TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);

                    // Crisp chevron arrow
                    float cx = Width - 16f;
                    float cy = Height / 2f;
                    Color arrowCol = !Enabled ? AurallisTheme.TextDisabled
                                   : (Focused || hovered) ? AurallisTheme.Gold
                                   : AurallisTheme.TextSecondary;
                    using (var pen = new Pen(arrowCol, 1.5f))
                    {
                        pen.StartCap = LineCap.Round;
                        pen.EndCap = LineCap.Round;
                        g.DrawLine(pen, cx - 4f, cy - 2f, cx, cy + 2.5f);
                        g.DrawLine(pen, cx, cy + 2.5f, cx + 4f, cy - 2f);
                    }
                }
            }
        }
    }

    internal sealed class DarkCheckBox : Control
    {
        private bool isChecked;
        private bool hovered;
        internal event EventHandler CheckedChanged;

        internal DarkCheckBox(string name, string text)
        {
            Name = name;
            Text = text;
            DoubleBuffered = true;
            Cursor = Cursors.Hand;
            Font = AurallisTheme.UiFont(9.5f);
            Height = 28;
            TabStop = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw |
                     ControlStyles.Selectable | ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
        }

        internal bool Checked
        {
            get { return isChecked; }
            set
            {
                if (isChecked == value) return;
                isChecked = value;
                Invalidate();
                var handler = CheckedChanged;
                if (handler != null) handler(this, EventArgs.Empty);
            }
        }

        protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; Invalidate(); }
        protected override void OnEnabledChanged(EventArgs e) { base.OnEnabledChanged(e); Cursor = Enabled ? Cursors.Hand : Cursors.Default; Invalidate(); }
        protected override void OnClick(EventArgs e)
        {
            base.OnClick(e);
            if (Enabled) { Focus(); Checked = !Checked; }
        }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (Enabled && (e.KeyCode == Keys.Space || e.KeyCode == Keys.Enter))
            {
                Checked = !Checked;
                e.Handled = true;
            }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;

            // Sleek toggle pill switch (hardware audio aesthetic, DPI-aware)
            float s = AurallisTheme.DpiScale(g);
            float swW = 34f * s, swH = 18f * s;
            float swY = (Height - swH) / 2f;
            var pill = new RectangleF(1f, swY, swW, swH);

            Color trackBg = !Enabled ? AurallisTheme.BgControlDis
                          : isChecked ? Color.FromArgb(62, 52, 30)
                          : AurallisTheme.BgControl;
            Color trackBorder = !Enabled ? Color.FromArgb(30, 38, 52)
                              : isChecked ? AurallisTheme.Gold
                              : hovered ? Color.FromArgb(90, 108, 138)
                              : AurallisTheme.BorderControl;
            Color thumbCol = !Enabled ? Color.FromArgb(72, 82, 98)
                           : isChecked ? AurallisTheme.GoldBright
                           : AurallisTheme.TextSecondary;

            using (var path = AurallisTheme.RoundedRect(pill, swH / 2f))
            using (var b = new SolidBrush(trackBg))
            using (var p = new Pen(trackBorder, 1f))
            {
                g.FillPath(b, path);
                g.DrawPath(p, path);
            }

            float knob = 12f * s;
            float pad = 3f * s;
            float kx = isChecked ? (pill.Right - knob - pad) : (pill.Left + pad);
            float ky = pill.Top + (swH - knob) / 2f;
            using (var kb = new SolidBrush(thumbCol))
                g.FillEllipse(kb, kx, ky, knob, knob);

            int textX = AurallisTheme.S(44f, s);
            Color fg = Enabled ? AurallisTheme.TextPrimary : AurallisTheme.TextDisabled;
            TextRenderer.DrawText(g, Text, Font, new Rectangle(textX, 0, Math.Max(0, Width - textX - 2), Height), fg,
                TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
        }
    }

    internal sealed class DarkStepper : Control
    {
        private int val = 750;
        private int min = 150;
        private int max = 2500;
        private int step = 50;
        private string suffix = " ms";
        private int hoverZone; // 0 none, 1 minus, 2 plus
        internal event EventHandler ValueChanged;

        internal DarkStepper(string name, int minVal, int maxVal, int increment, string unitSuffix)
        {
            Name = name;
            min = minVal;
            max = maxVal;
            step = increment;
            suffix = unitSuffix ?? "";
            val = Math.Max(min, Math.Min(max, val));
            DoubleBuffered = true;
            Height = 32;
            Font = AurallisTheme.MonoFont(10f);
            TabStop = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw |
                     ControlStyles.Selectable | ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
        }

        internal int Value
        {
            get { return val; }
            set
            {
                int clamped = Math.Max(min, Math.Min(max, value));
                if (val == clamped) return;
                val = clamped;
                Invalidate();
                var h = ValueChanged;
                if (h != null) h(this, EventArgs.Empty);
            }
        }

        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            int z = e.X < 34 ? 1 : (e.X > Width - 34 ? 2 : 0);
            if (z != hoverZone)
            {
                hoverZone = z;
                Cursor = (Enabled && z != 0) ? Cursors.Hand : Cursors.Default;
                Invalidate();
            }
        }
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hoverZone = 0; Cursor = Cursors.Default; Invalidate(); }
        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (!Enabled || e.Button != MouseButtons.Left) return;
            Focus();
            if (e.X < 34) Value = val - step;
            else if (e.X > Width - 34) Value = val + step;
        }
        protected override void OnMouseWheel(MouseEventArgs e)
        {
            base.OnMouseWheel(e);
            if (!Enabled) return;
            Value = val + (e.Delta > 0 ? step : -step);
        }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (!Enabled) return;
            if (e.KeyCode == Keys.Up || e.KeyCode == Keys.Right) { Value = val + step; e.Handled = true; }
            else if (e.KeyCode == Keys.Down || e.KeyCode == Keys.Left) { Value = val - step; e.Handled = true; }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;

            Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgCard;
            g.Clear(parentBg);

            Color bg = Enabled ? AurallisTheme.BgControl : AurallisTheme.BgControlDis;
            Color border = !Enabled ? Color.FromArgb(30, 38, 52) : (Focused ? AurallisTheme.Gold : AurallisTheme.BorderControl);
            Color fg = Enabled ? AurallisTheme.TextPrimary : AurallisTheme.TextDisabled;

            var rect = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
            using (var path = AurallisTheme.RoundedRect(rect, 6f))
            using (var b = new SolidBrush(bg))
            using (var p = new Pen(border, 1f))
            {
                g.FillPath(b, path);
                g.DrawPath(p, path);
            }

            if (Enabled && hoverZone == 1)
            {
                using (var hb = new SolidBrush(AurallisTheme.BgControlHov))
                    g.FillRectangle(hb, 1, 1, 33, Height - 2);
            }
            if (Enabled && hoverZone == 2)
            {
                using (var hb = new SolidBrush(AurallisTheme.BgControlHov))
                    g.FillRectangle(hb, Width - 34, 1, 33, Height - 2);
            }

            using (var sep = new Pen(AurallisTheme.BorderSubtle, 1f))
            {
                g.DrawLine(sep, 34, 4, 34, Height - 5);
                g.DrawLine(sep, Width - 34, 4, Width - 34, Height - 5);
            }

            Color btnCol = Enabled ? AurallisTheme.Gold : AurallisTheme.TextDisabled;
            TextRenderer.DrawText(g, "−", Font, new Rectangle(0, 0, 34, Height), hoverZone == 1 ? AurallisTheme.GoldBright : btnCol,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
            TextRenderer.DrawText(g, "+", Font, new Rectangle(Width - 34, 0, 34, Height), hoverZone == 2 ? AurallisTheme.GoldBright : btnCol,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
            TextRenderer.DrawText(g, val.ToString() + suffix, Font, new Rectangle(34, 0, Width - 68, Height), fg,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
        }
    }

    // Precision audiophile rotary volume dial:
    // - Range: -30.0 dB to 0.0 dB
    // - Mouse wheel: gentle 0.1 dB per notch (Shift + wheel: 0.5 dB)
    // - Vertical drag: gentle ~4.5 px per 0.1 dB for effortless fine control
    // - Double click: reset to -3.0 dB recommended headroom
    internal sealed class RotaryVolumeDial : Control
    {
        private const double MinDb = -30.0;
        private const double MaxDb = 0.0;
        private const double DefaultDb = -3.0;
        private const float StartAngleDeg = 135f;
        private const float SweepAngleDeg = 270f;
        private const double PixelsPerTenthDb = 4.5;

        private double valueDb = -3.0;
        private bool hovered;
        private bool dragging;
        private int dragStartY;
        private double dragStartValue;

        internal event EventHandler ValueChanged;

        internal RotaryVolumeDial()
        {
            Name = "VolumeDial";
            DoubleBuffered = true;
            Cursor = Cursors.Hand;
            Size = new Size(192, 192);
            TabStop = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw |
                     ControlStyles.Selectable | ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
        }

        internal double ValueDb
        {
            get { return valueDb; }
            set
            {
                double clamped = Math.Round(Math.Max(MinDb, Math.Min(MaxDb, value)) * 10.0) / 10.0;
                if (Math.Abs(clamped) < 0.05) clamped = 0.0;
                if (Math.Abs(valueDb - clamped) < 1e-6) return;
                valueDb = clamped;
                Invalidate();
                var handler = ValueChanged;
                if (handler != null) handler(this, EventArgs.Empty);
            }
        }

        internal void SetValueSilent(double value)
        {
            double clamped = Math.Round(Math.Max(MinDb, Math.Min(MaxDb, value)) * 10.0) / 10.0;
            if (Math.Abs(clamped) < 0.05) clamped = 0.0;
            valueDb = clamped;
            Invalidate();
        }

        protected override void OnEnabledChanged(EventArgs e)
        {
            base.OnEnabledChanged(e);
            if (!Enabled) dragging = false;
            Cursor = Enabled ? Cursors.Hand : Cursors.Default;
            Invalidate();
        }

        protected override void OnMouseEnter(EventArgs e)
        {
            base.OnMouseEnter(e);
            hovered = true;
            Invalidate();
        }

        protected override void OnMouseLeave(EventArgs e)
        {
            base.OnMouseLeave(e);
            hovered = false;
            Invalidate();
        }

        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (!Enabled || e.Button != MouseButtons.Left) return;
            Focus();
            dragging = true;
            dragStartY = e.Y;
            dragStartValue = valueDb;
            Capture = true;
            Cursor = Cursors.SizeNS;
            Invalidate();
        }

        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            if (!dragging || !Enabled) return;
            int dy = dragStartY - e.Y; // moving up increases volume
            double tenths = Math.Round(dy / PixelsPerTenthDb);
            ValueDb = dragStartValue + tenths * 0.1;
        }

        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            if (dragging)
            {
                dragging = false;
                Capture = false;
                Cursor = Enabled ? Cursors.Hand : Cursors.Default;
                Invalidate();
            }
        }

        protected override void OnDoubleClick(EventArgs e)
        {
            base.OnDoubleClick(e);
            if (Enabled) ValueDb = DefaultDb;
        }

        protected override void OnMouseWheel(MouseEventArgs e)
        {
            base.OnMouseWheel(e);
            if (!Enabled || e.Delta == 0) return;
            int notches = e.Delta / 120;
            if (notches == 0) notches = e.Delta > 0 ? 1 : -1;
            double stepDb = (ModifierKeys & Keys.Shift) != 0 ? 0.5 : 0.1;
            ValueDb = valueDb + notches * stepDb;
        }

        protected override bool IsInputKey(Keys keyData)
        {
            if (keyData == Keys.Up || keyData == Keys.Down || keyData == Keys.Left || keyData == Keys.Right ||
                keyData == Keys.PageUp || keyData == Keys.PageDown)
                return true;
            return base.IsInputKey(keyData);
        }

        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (!Enabled) return;
            if (e.KeyCode == Keys.Up || e.KeyCode == Keys.Right) { ValueDb = valueDb + 0.1; e.Handled = true; }
            else if (e.KeyCode == Keys.Down || e.KeyCode == Keys.Left) { ValueDb = valueDb - 0.1; e.Handled = true; }
            else if (e.KeyCode == Keys.PageUp) { ValueDb = valueDb + 1.0; e.Handled = true; }
            else if (e.KeyCode == Keys.PageDown) { ValueDb = valueDb - 1.0; e.Handled = true; }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;

            float side = Math.Min(Width, Height);
            float cx = Width / 2f;
            float cy = Height / 2f - 2f;
            float outerR = side * 0.405f;
            float arcR = outerR - 8f;
            float knobR = outerR - 21f;

            double fraction = (valueDb - MinDb) / (MaxDb - MinDb);
            if (fraction < 0.0) fraction = 0.0;
            if (fraction > 1.0) fraction = 1.0;
            float currentAngleDeg = StartAngleDeg + (float)(fraction * SweepAngleDeg);

            // 1. Subtle radial precision tick marks (every 1 dB, major every 5 dB)
            for (int db = -30; db <= 0; db += 1)
            {
                double f = (db - MinDb) / (MaxDb - MinDb);
                double rad = (StartAngleDeg + f * SweepAngleDeg) * Math.PI / 180.0;
                bool major = (db % 5 == 0);
                bool activeTick = (db <= valueDb + 0.05);
                float r0 = outerR - (major ? 4.5f : 2.5f);
                float r1 = outerR + (major ? 3.5f : 0.8f);
                Color tc = !Enabled ? Color.FromArgb(44, 52, 66)
                         : activeTick ? (major ? AurallisTheme.GoldBright : AurallisTheme.Gold)
                         : (major ? Color.FromArgb(88, 102, 126) : Color.FromArgb(46, 56, 74));
                using (var pen = new Pen(tc, major ? 1.5f : 1f))
                {
                    g.DrawLine(pen,
                        cx + (float)(Math.Cos(rad) * r0), cy + (float)(Math.Sin(rad) * r0),
                        cx + (float)(Math.Cos(rad) * r1), cy + (float)(Math.Sin(rad) * r1));
                }
            }

            // 2. Recessed arc track
            var arcRect = new RectangleF(cx - arcR, cy - arcR, arcR * 2f, arcR * 2f);
            using (var trackPen = new Pen(Color.FromArgb(24, 31, 44), 5.5f))
            {
                trackPen.StartCap = LineCap.Round;
                trackPen.EndCap = LineCap.Round;
                g.DrawArc(trackPen, arcRect, StartAngleDeg, SweepAngleDeg);
            }

            // 3. Illuminated champagne-gold active arc
            float activeSweep = (float)(fraction * SweepAngleDeg);
            if (activeSweep > 0.5f)
            {
                if (Enabled)
                {
                    using (var glowPen = new Pen(Color.FromArgb(hovered || dragging ? 70 : 42, AurallisTheme.Gold), 10f))
                    {
                        glowPen.StartCap = LineCap.Round;
                        glowPen.EndCap = LineCap.Round;
                        g.DrawArc(glowPen, arcRect, StartAngleDeg, activeSweep);
                    }
                }
                Color arcCol = !Enabled ? AurallisTheme.GoldDim
                             : (dragging || hovered) ? AurallisTheme.GoldBright
                             : AurallisTheme.Gold;
                using (var activePen = new Pen(arcCol, 4.5f))
                {
                    activePen.StartCap = LineCap.Round;
                    activePen.EndCap = LineCap.Round;
                    g.DrawArc(activePen, arcRect, StartAngleDeg, activeSweep);
                }
            }

            // 4. Outer metallic chamfer ring + soft drop shadow
            var shadowRect = new RectangleF(cx - knobR - 3f, cy - knobR + 2f, (knobR + 3f) * 2f, (knobR + 3f) * 2f);
            using (var shadow = new SolidBrush(Color.FromArgb(130, 0, 0, 0)))
                g.FillEllipse(shadow, shadowRect);

            var bezelRect = new RectangleF(cx - knobR, cy - knobR, knobR * 2f, knobR * 2f);
            using (var bezelGrad = new LinearGradientBrush(bezelRect,
                Color.FromArgb(62, 74, 96), Color.FromArgb(18, 22, 31), 55f))
                g.FillEllipse(bezelGrad, bezelRect);

            // 5. Machined anodized knob face
            float faceR = knobR - 3.2f;
            var faceRect = new RectangleF(cx - faceR, cy - faceR, faceR * 2f, faceR * 2f);
            using (var faceGrad = new LinearGradientBrush(faceRect,
                dragging ? Color.FromArgb(40, 48, 64) : (hovered ? Color.FromArgb(35, 43, 58) : Color.FromArgb(29, 36, 49)),
                Color.FromArgb(13, 17, 25), 60f))
                g.FillEllipse(faceGrad, faceRect);

            // Subtle concentric machined ring
            float innerRingR = faceR * 0.78f;
            using (var ringPen = new Pen(Color.FromArgb(40, 255, 255, 255), 0.9f))
                g.DrawEllipse(ringPen, cx - innerRingR, cy - innerRingR, innerRingR * 2f, innerRingR * 2f);

            // Fine gold hairline rim when hovered/focused/dragging
            if (Enabled && (hovered || dragging || Focused))
            {
                using (var rim = new Pen(Color.FromArgb(dragging ? 210 : 120, AurallisTheme.Gold), 1.3f))
                    g.DrawEllipse(rim, bezelRect);
            }

            // 6. Rotating gold pointer line + tip glow on the machined cap
            double ptrRad = currentAngleDeg * Math.PI / 180.0;
            float p0 = faceR * 0.36f;
            float p1 = faceR * 0.84f;
            Color ptrColor = !Enabled ? AurallisTheme.GoldDim
                           : (dragging || hovered) ? AurallisTheme.GoldBright
                           : AurallisTheme.Gold;
            using (var ptrPen = new Pen(ptrColor, 3.0f))
            {
                ptrPen.StartCap = LineCap.Round;
                ptrPen.EndCap = LineCap.Round;
                g.DrawLine(ptrPen,
                    cx + (float)(Math.Cos(ptrRad) * p0), cy + (float)(Math.Sin(ptrRad) * p0),
                    cx + (float)(Math.Cos(ptrRad) * p1), cy + (float)(Math.Sin(ptrRad) * p1));
            }

            // 7. Scale labels (-30 / 0 dB) cleanly positioned below arc endpoints (DPI-safe)
            using (var scaleFont = AurallisTheme.MonoFont(7.6f))
            {
                float s = AurallisTheme.DpiScale(g);
                var szL = TextRenderer.MeasureText(g, "-30", scaleFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);
                var szR = TextRenderer.MeasureText(g, "0 dB", scaleFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);
                int labelY = Math.Min(Height - szL.Height - 1, (int)Math.Round(cy + outerR * 0.78f));
                int lx = Math.Max(2, (int)Math.Round(cx - outerR * 0.72f - szL.Width / 2f));
                int rx = Math.Min(Width - szR.Width - 2, (int)Math.Round(cx + outerR * 0.74f - szR.Width / 2f));
                TextRenderer.DrawText(g, "-30", scaleFont, new Rectangle(lx, labelY, szL.Width + 2, szL.Height + 2),
                    AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
                TextRenderer.DrawText(g, "0 dB", scaleFont, new Rectangle(rx, labelY, szR.Width + 2, szR.Height + 2),
                    AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
            }
        }
    }

    // Hardware DAC front-panel OLED status display (fully DPI-aware dynamic metrics)
    internal sealed class StatusDisplayPanel : Control
    {
        internal string StateKind = "idle"; // idle, waiting, buffering, playing, error
        internal string StatusTitle = "停止中";
        internal string StatusDetail = "";
        internal string InputBadge = "VIRTUAL DRIVER";
        internal string InputDetail = "Aurallis Core";
        internal string OutputHeadline = "DSD256";
        internal string OutputSubline = "44.1 kHz系 · 11.2896 MHz";
        internal string OutputDriver = "未選択";
        internal string EngineBackend = "CPU FP64 FIR";
        internal string FilterInfo = "aura-apod-minimax-Linear";
        internal string ProtectionInfo = "SafeHeadroom ON";

        internal StatusDisplayPanel()
        {
            DoubleBuffered = true;
            Height = 200;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        }

        private Color AccentForState()
        {
            if (StateKind == "playing") return AurallisTheme.Emerald;
            if (StateKind == "error") return AurallisTheme.Amber;
            if (StateKind == "waiting" || StateKind == "buffering") return AurallisTheme.IceBlue;
            return AurallisTheme.Gold;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            float s = AurallisTheme.DpiScale(g);

            Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgChassis;
            g.Clear(parentBg);

            var outer = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
            using (var path = AurallisTheme.RoundedRect(outer, 12f * s))
            using (var bg = new LinearGradientBrush(outer, Color.FromArgb(11, 15, 22), AurallisTheme.BgOled, LinearGradientMode.Vertical))
            using (var border = new Pen(AurallisTheme.BorderOled, 1.2f))
            {
                g.FillPath(bg, path);
                g.DrawPath(border, path);
            }

            Color stateColor = AccentForState();

            // Subtle ambient top edge accent glow line
            int glowPad = AurallisTheme.S(18f, s);
            using (var glow = new LinearGradientBrush(new RectangleF(glowPad, 1f, Math.Max(40f, Width - glowPad * 2f), 2f),
                Color.FromArgb(0, stateColor), Color.FromArgb(140, stateColor), LinearGradientMode.Horizontal))
            {
                var blend = new ColorBlend(3);
                blend.Colors = new[] { Color.FromArgb(0, stateColor), Color.FromArgb(160, stateColor), Color.FromArgb(0, stateColor) };
                blend.Positions = new[] { 0f, 0.5f, 1f };
                glow.InterpolationColors = blend;
                using (var pen = new Pen(glow, Math.Max(1.5f, 1.5f * s)))
                    g.DrawLine(pen, glowPad, 1.5f, Width - glowPad, 1.5f);
            }

            int padX = AurallisTheme.S(18f, s);
            int padTop = AurallisTheme.S(10f, s);
            int innerW = Math.Max(160, Width - padX * 2);

            using (var micro = AurallisTheme.DisplayFont(7.8f, FontStyle.Bold))
            using (var detailFont = AurallisTheme.UiFont(8.4f))
            using (var capFont = AurallisTheme.DisplayFont(7.6f))
            using (var inTitleFont = AurallisTheme.DisplayFont(13.8f, FontStyle.Bold))
            using (var outTitleFont = AurallisTheme.DisplayFont(17.5f, FontStyle.Bold))
            using (var subFont = AurallisTheme.UiFont(8.6f))
            using (var lblFont = AurallisTheme.DisplayFont(7.2f))
            using (var valFont = AurallisTheme.MonoFont(8.4f))
            {
                int microH = AurallisTheme.LineHeight(g, micro);
                int detailH = AurallisTheme.LineHeight(g, detailFont);
                int row1H = Math.Max(microH, detailH);
                int microW = TextRenderer.MeasureText(g, "SIGNAL PATH", micro, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(10f, s);

                // Row 1: Signal path caption + status detail
                TextRenderer.DrawText(g, "SIGNAL PATH", micro, new Rectangle(padX, padTop, microW, row1H),
                    AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);

                Color detailColor = StateKind == "error" ? AurallisTheme.Amber : AurallisTheme.TextSecondary;
                int detX = padX + microW;
                int detW = Math.Max(40, Width - padX - detX);
                TextRenderer.DrawText(g, StatusDetail, detailFont, new Rectangle(detX, padTop, detW, row1H), detailColor,
                    TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);

                // Compute bottom telemetry 2x2 grid height dynamically first so hero area centers cleanly
                int lblH = AurallisTheme.LineHeight(g, lblFont);
                int valH = AurallisTheme.LineHeight(g, valFont);
                int teleItemH = lblH + valH + AurallisTheme.S(2f, s);
                int teleRowGap = AurallisTheme.S(5f, s);
                int telePadTop = AurallisTheme.S(8f, s);
                int telePadBot = AurallisTheme.S(10f, s);
                int teleTotalH = telePadTop + teleItemH * 2 + teleRowGap + telePadBot;
                int stripY = Math.Max(padTop + row1H + AurallisTheme.S(56f, s), Height - teleTotalH);

                // Row 2: Hero signal path (Input -> Arrow -> Output) centered in available middle space
                int capH = AurallisTheme.LineHeight(g, capFont);
                int inH = AurallisTheme.LineHeight(g, inTitleFont);
                int outH = AurallisTheme.LineHeight(g, outTitleFont);
                int heroTitleH = Math.Max(inH, outH);
                int subH = AurallisTheme.LineHeight(g, subFont);
                int heroBlockH = capH + heroTitleH + subH + AurallisTheme.S(2f, s);

                int availTop = padTop + row1H + AurallisTheme.S(4f, s);
                int availH = Math.Max(heroBlockH, stripY - availTop - AurallisTheme.S(4f, s));
                int heroY = availTop + Math.Max(0, (availH - heroBlockH) / 2);

                int arrowW = AurallisTheme.S(34f, s);
                int arrowGap = AurallisTheme.S(10f, s);
                int leftW = Math.Max(AurallisTheme.S(120f, s), (int)((innerW - arrowW - arrowGap * 2) * 0.44f));
                int arrowX = padX + leftW + arrowGap;
                int rightX = arrowX + arrowW + arrowGap;
                int rightW = Math.Max(AurallisTheme.S(120f, s), Width - padX - rightX);

                int titleY = heroY + capH;
                int subY = titleY + heroTitleH;

                TextRenderer.DrawText(g, "INPUT SOURCE", capFont, new Rectangle(padX, heroY, leftW, capH),
                    AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
                TextRenderer.DrawText(g, InputBadge, inTitleFont, new Rectangle(padX, titleY, leftW, heroTitleH),
                    AurallisTheme.TextPrimary, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
                TextRenderer.DrawText(g, InputDetail, subFont, new Rectangle(padX, subY, leftW, subH + 2),
                    AurallisTheme.TextSecondary, TextFormatFlags.Left | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);

                // Vector arrow aligned with headline center
                float ay = titleY + heroTitleH / 2f;
                Color arrowCol = StateKind == "playing" ? AurallisTheme.Emerald : AurallisTheme.Gold;
                float ah = Math.Max(4.5f, 5.5f * s);
                using (var ap = new Pen(arrowCol, Math.Max(1.8f, 2f * s)))
                {
                    ap.StartCap = LineCap.Round;
                    ap.EndCap = LineCap.Round;
                    g.DrawLine(ap, arrowX, ay, arrowX + arrowW - 4f * s, ay);
                    g.DrawLine(ap, arrowX + arrowW - 4f * s - ah, ay - ah, arrowX + arrowW - 3f * s, ay);
                    g.DrawLine(ap, arrowX + arrowW - 4f * s - ah, ay + ah, arrowX + arrowW - 3f * s, ay);
                }

                TextRenderer.DrawText(g, "MASTER OUTPUT", capFont, new Rectangle(rightX, heroY, rightW, capH),
                    AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
                Color outCol = StateKind == "playing" ? AurallisTheme.Emerald
                             : StateKind == "error" ? AurallisTheme.Amber
                             : AurallisTheme.GoldBright;
                TextRenderer.DrawText(g, OutputHeadline, outTitleFont, new Rectangle(rightX, titleY, rightW, heroTitleH),
                    outCol, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
                TextRenderer.DrawText(g, OutputSubline, subFont, new Rectangle(rightX, subY, rightW, subH + 2),
                    AurallisTheme.TextSecondary, TextFormatFlags.Left | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);

                // Row 3: Telemetry 2x2 Grid (wide columns so long filter/DAC names never crowd)
                using (var div = new Pen(Color.FromArgb(24, 32, 46), 1f))
                    g.DrawLine(div, AurallisTheme.S(14f, s), stripY, Width - AurallisTheme.S(14f, s), stripY);

                string[] labels = new[] { "OUTPUT DEVICE", "DSP ENGINE", "FILTER / FIR", "HEADROOM / PEAK" };
                string[] values = new[] { OutputDriver, EngineBackend, FilterInfo, ProtectionInfo };
                int colGap = AurallisTheme.S(16f, s);
                int colW = Math.Max(80, (innerW - colGap) / 2);
                int vdivX = padX + colW + colGap / 2;

                using (var vdiv = new Pen(Color.FromArgb(22, 29, 42), 1f))
                    g.DrawLine(vdiv, vdivX, stripY + telePadTop, vdivX, Height - telePadBot);

                for (int i = 0; i < 4; i++)
                {
                    int col = i % 2;
                    int row = i / 2;
                    int x = padX + col * (colW + colGap);
                    int y = stripY + telePadTop + row * (teleItemH + teleRowGap);
                    TextRenderer.DrawText(g, labels[i], lblFont, new Rectangle(x, y, colW, lblH),
                        AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
                    TextRenderer.DrawText(g, values[i] ?? "—", valFont, new Rectangle(x, y + lblH + 1, colW, valH + 2),
                        AurallisTheme.TextPrimary, TextFormatFlags.Left | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
                }
            }
        }
    }

    // Hardware-inspired real-time 32-band OLED FFT Spectrum Analyzer + stereo L/R peak bar
    internal sealed class SpectrumAnalyzerPanel : Control
    {
        private const int BandCount = 32;

        private struct QueuedFrame
        {
            internal long ReleaseMs;
            internal float PeakL;
            internal float PeakR;
            internal float[] Bands;
        }

        private readonly float[] targetBands = new float[BandCount];
        private readonly float[] displayBands = new float[BandCount];
        private readonly float[] peakCaps = new float[BandCount];
        private readonly int[] peakHold = new int[BandCount];

        private readonly System.Collections.Generic.Queue<QueuedFrame> delayQueue = new System.Collections.Generic.Queue<QueuedFrame>();
        private readonly System.Diagnostics.Stopwatch clock = System.Diagnostics.Stopwatch.StartNew();
        private readonly System.Windows.Forms.Timer animTimer = new System.Windows.Forms.Timer { Interval = 25 };

        private float targetL, targetR;
        private float displayL, displayR;
        private int syncDelayMs = 800;
        private long lastScheduledMs;
        private string stateKind = "idle";
        private bool hasSignal;

        internal SpectrumAnalyzerPanel()
        {
            DoubleBuffered = true;
            Height = 200;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            animTimer.Tick += OnAnimTick;
        }

        internal string StateKind
        {
            get { return stateKind; }
            set
            {
                if (stateKind == value) return;
                stateKind = value ?? "idle";
                Invalidate();
            }
        }

        internal int SyncDelayMs
        {
            get { return syncDelayMs; }
            set { syncDelayMs = Math.Max(0, Math.Min(7000, value)); }
        }

        internal void PushFrame(float peakL, float peakR, float[] bands, int overrideDelayMs = -1)
        {
            if (bands == null || bands.Length < BandCount) return;
            var copy = new float[BandCount];
            Array.Copy(bands, copy, BandCount);

            long now = clock.ElapsedMilliseconds;
            int delay = overrideDelayMs >= 0 ? Math.Max(0, Math.Min(7000, overrideDelayMs)) : syncDelayMs;
            if (stateKind != "playing" && stateKind != "buffering") delay = 0;

            long releaseAt = now + delay;
            // Keep release timestamps monotonic even if live buffer fill fluctuates slightly
            if (delayQueue.Count > 0 && releaseAt < lastScheduledMs)
                releaseAt = lastScheduledMs;
            lastScheduledMs = releaseAt;

            delayQueue.Enqueue(new QueuedFrame {
                ReleaseMs = releaseAt,
                PeakL = Clamp01(peakL),
                PeakR = Clamp01(peakR),
                Bands = copy
            });
            while (delayQueue.Count > 240) delayQueue.Dequeue();

            hasSignal = true;
            if (!animTimer.Enabled) animTimer.Start();
        }

        internal void Reset()
        {
            delayQueue.Clear();
            lastScheduledMs = 0;
            targetL = 0f;
            targetR = 0f;
            for (int i = 0; i < BandCount; i++) targetBands[i] = 0f;
            hasSignal = false;
            if (!animTimer.Enabled) animTimer.Start();
            Invalidate();
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                animTimer.Stop();
                animTimer.Dispose();
            }
            base.Dispose(disposing);
        }

        private static float Clamp01(float v) { return v < 0f ? 0f : (v > 1f ? 1f : v); }

        private void OnAnimTick(object sender, EventArgs e)
        {
            long now = clock.ElapsedMilliseconds;
            while (delayQueue.Count > 0 && delayQueue.Peek().ReleaseMs <= now)
            {
                var frame = delayQueue.Dequeue();
                targetL = frame.PeakL;
                targetR = frame.PeakR;
                for (int i = 0; i < BandCount; i++) targetBands[i] = Clamp01(frame.Bands[i]);
            }

            bool moving = delayQueue.Count > 0;

            // Smooth stereo peak ballistics
            displayL = StepMeter(displayL, targetL, 0.55f, 0.032f);
            displayR = StepMeter(displayR, targetR, 0.55f, 0.032f);
            if (displayL > 0.004f || displayR > 0.004f) moving = true;

            for (int i = 0; i < BandCount; i++)
            {
                float t = targetBands[i];
                float cur = displayBands[i];
                if (t > cur)
                    cur = cur + (t - cur) * 0.60f;
                else
                    cur = Math.Max(t, cur - 0.030f);
                if (cur < 0.003f) cur = 0f;
                displayBands[i] = cur;

                if (cur >= peakCaps[i])
                {
                    peakCaps[i] = cur;
                    peakHold[i] = 16; // ~400 ms hold
                }
                else if (peakHold[i] > 0)
                {
                    peakHold[i]--;
                }
                else
                {
                    peakCaps[i] = Math.Max(cur, peakCaps[i] - 0.016f);
                    if (peakCaps[i] < 0.003f) peakCaps[i] = 0f;
                }

                if (cur > 0f || peakCaps[i] > 0f) moving = true;
            }

            if (!hasSignal && !moving)
            {
                animTimer.Stop();
            }
            Invalidate();
        }

        private static float StepMeter(float cur, float target, float attack, float decay)
        {
            if (target > cur) return cur + (target - cur) * attack;
            float next = Math.Max(target, cur - decay);
            return next < 0.003f ? 0f : next;
        }

        private Color AccentForState()
        {
            if (stateKind == "playing") return AurallisTheme.Emerald;
            if (stateKind == "error") return AurallisTheme.Amber;
            if (stateKind == "waiting" || stateKind == "buffering") return AurallisTheme.IceBlue;
            return AurallisTheme.Gold;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            float s = AurallisTheme.DpiScale(g);

            Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgChassis;
            g.Clear(parentBg);

            var outer = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
            using (var path = AurallisTheme.RoundedRect(outer, 12f * s))
            using (var bg = new LinearGradientBrush(outer, Color.FromArgb(11, 15, 22), AurallisTheme.BgOled, LinearGradientMode.Vertical))
            using (var border = new Pen(AurallisTheme.BorderOled, 1.2f))
            {
                g.FillPath(bg, path);
                g.DrawPath(border, path);
            }

            Color stateColor = AccentForState();
            int glowPad = AurallisTheme.S(16f, s);
            using (var glow = new LinearGradientBrush(new RectangleF(glowPad, 1f, Math.Max(40f, Width - glowPad * 2f), 2f),
                Color.FromArgb(0, stateColor), Color.FromArgb(130, stateColor), LinearGradientMode.Horizontal))
            {
                var blend = new ColorBlend(3);
                blend.Colors = new[] { Color.FromArgb(0, stateColor), Color.FromArgb(145, stateColor), Color.FromArgb(0, stateColor) };
                blend.Positions = new[] { 0f, 0.5f, 1f };
                glow.InterpolationColors = blend;
                using (var pen = new Pen(glow, Math.Max(1.5f, 1.5f * s)))
                    g.DrawLine(pen, glowPad, 1.5f, Width - glowPad, 1.5f);
            }

            int padX = AurallisTheme.S(16f, s);
            int padTop = AurallisTheme.S(10f, s);
            int padBot = AurallisTheme.S(8f, s);

            using (var micro = AurallisTheme.DisplayFont(7.8f, FontStyle.Bold))
            using (var axisFont = AurallisTheme.MonoFont(6.8f))
            using (var statusFont = AurallisTheme.DisplayFont(7.2f))
            {
                int microH = AurallisTheme.LineHeight(g, micro);
                int axisH = AurallisTheme.LineHeight(g, axisFont);

                // Header: SPECTRUM ANALYZER (left) + live L/R mini peak bars (right)
                int titleW = TextRenderer.MeasureText(g, "SPECTRUM ANALYZER", micro, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(6f, s);
                TextRenderer.DrawText(g, "SPECTRUM ANALYZER", micro, new Rectangle(padX, padTop, titleW, microH),
                    AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);

                // Stereo L/R micro peak meter on header right (DPI-safe non-overlapping L/R labels)
                int meterW = Math.Min(AurallisTheme.S(98f, s), Math.Max(AurallisTheme.S(52f, s), Width - padX * 2 - titleW - AurallisTheme.S(18f, s)));
                int headerBottom = padTop + microH;
                if (meterW >= AurallisTheme.S(48f, s))
                {
                    using (var lrFont = AurallisTheme.MonoFont(5.8f))
                    {
                        int lrH = AurallisTheme.LineHeight(g, lrFont);
                        int barH = Math.Max(3, AurallisTheme.S(3.5f, s));
                        int rowPitch = Math.Max(barH + AurallisTheme.S(4f, s), lrH);
                        int mx = Width - padX - meterW;
                        int myL = padTop + AurallisTheme.S(1f, s);
                        int myR = myL + rowPitch;
                        int lblW = TextRenderer.MeasureText(g, "R", lrFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(5f, s);
                        int trackX = mx + lblW;
                        int trackW = Math.Max(20, meterW - lblW);

                        int barYL = myL + Math.Max(0, (lrH - barH) / 2);
                        int barYR = myR + Math.Max(0, (lrH - barH) / 2);
                        TextRenderer.DrawText(g, "L", lrFont, new Rectangle(mx, myL, lblW, lrH),
                            AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.NoPadding);
                        TextRenderer.DrawText(g, "R", lrFont, new Rectangle(mx, myR, lblW, lrH),
                            AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.NoPadding);

                        using (var trackBg = new SolidBrush(Color.FromArgb(20, 27, 39)))
                        {
                            g.FillRectangle(trackBg, trackX, barYL, trackW, barH);
                            g.FillRectangle(trackBg, trackX, barYR, trackW, barH);
                        }
                        DrawStereoFill(g, trackX, barYL, trackW, barH, displayL);
                        DrawStereoFill(g, trackX, barYR, trackW, barH, displayR);
                        headerBottom = Math.Max(headerBottom, myR + lrH);
                    }
                }

                // Plot area bounds
                int dbAxisW = TextRenderer.MeasureText(g, "-48", axisFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(5f, s);
                int plotLeft = padX + dbAxisW;
                int plotRight = Width - padX;
                int plotTop = headerBottom + AurallisTheme.S(6f, s);
                int plotBottom = Height - padBot - axisH - AurallisTheme.S(4f, s);
                int plotW = Math.Max(40, plotRight - plotLeft);
                int plotH = Math.Max(36, plotBottom - plotTop);

                // Subtle dB gridlines (-12, -24, -48, -72 dB across -78..0 range)
                int[] dbTicks = new[] { -12, -24, -48, -72 };
                using (var gridPen = new Pen(Color.FromArgb(20, 28, 42), 1f))
                using (var basePen = new Pen(Color.FromArgb(34, 45, 64), 1f))
                {
                    foreach (int db in dbTicks)
                    {
                        float norm = (db + 78f) / 78f;
                        int gy = plotBottom - (int)Math.Round(norm * plotH);
                        if (gy > plotTop && gy < plotBottom - 2)
                        {
                            g.DrawLine(gridPen, plotLeft, gy, plotRight, gy);
                            TextRenderer.DrawText(g, db.ToString(), axisFont,
                                new Rectangle(padX - 2, gy - axisH / 2, dbAxisW, axisH),
                                Color.FromArgb(72, 86, 108),
                                TextFormatFlags.Right | TextFormatFlags.NoPadding);
                        }
                    }
                    g.DrawLine(basePen, plotLeft, plotBottom, plotRight, plotBottom);
                }

                // 32 segmented OLED spectrum bars + floating peak-hold caps
                float slotW = (float)plotW / BandCount;
                float barGap = Math.Max(1.5f, Math.Min(3f * s, slotW * 0.24f));
                float barW = Math.Max(2f, slotW - barGap);
                float segPitch = Math.Max(3.2f, 4.2f * s);
                float segH = Math.Max(1.8f, segPitch - Math.Max(1.1f, 1.3f * s));
                int totalSegs = Math.Max(8, (int)Math.Floor(plotH / segPitch));

                bool anyActive = false;
                for (int i = 0; i < BandCount; i++)
                {
                    float bx = plotLeft + i * slotW + barGap * 0.5f;
                    float level = displayBands[i];
                    float cap = peakCaps[i];
                    if (level > 0.005f || cap > 0.005f) anyActive = true;

                    // Subtle baseline rest tick so all 32 channels read like a precision OLED instrument
                    using (var restBrush = new SolidBrush(Color.FromArgb(38, 48, 66)))
                        g.FillRectangle(restBrush, bx, plotBottom - Math.Max(1.5f, 1.8f * s), barW, Math.Max(1.5f, 1.8f * s));

                    int litSegs = (int)Math.Round(level * totalSegs);
                    for (int seg = 0; seg < litSegs; seg++)
                    {
                        float frac = (float)(seg + 1) / totalSegs;
                        float sy = plotBottom - (seg + 1) * segPitch;
                        if (sy < plotTop) break;
                        Color segCol = SegmentColor(frac);
                        using (var sb = new SolidBrush(segCol))
                            g.FillRectangle(sb, bx, sy, barW, segH);
                    }

                    // Floating peak-hold cap
                    if (cap > 0.02f)
                    {
                        float capY = plotBottom - cap * plotH;
                        if (capY < plotTop) capY = plotTop;
                        Color capCol = (cap > 0.85f) ? AurallisTheme.Emerald : AurallisTheme.GoldBright;
                        using (var cb = new SolidBrush(capCol))
                            g.FillRectangle(cb, bx, capY, barW, Math.Max(1.8f, 2f * s));
                    }
                }

                // Subtle standby indicator when no audio is flowing
                if (!anyActive)
                {
                    string idleMsg = (stateKind == "waiting" || stateKind == "buffering")
                        ? "AWAITING AUDIO SIGNAL"
                        : "REALTIME 32-BAND FFT  ·  STANDBY";
                    int msgH = AurallisTheme.LineHeight(g, statusFont);
                    TextRenderer.DrawText(g, idleMsg, statusFont,
                        new Rectangle(plotLeft, plotTop + (plotH - msgH) / 2, plotW, msgH),
                        Color.FromArgb(72, 86, 110),
                        TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                }

                // Logarithmic frequency axis labels (24 Hz .. 20 kHz)
                var freqMarks = new[] {
                    new { Hz = 32.0,   Text = "32" },
                    new { Hz = 63.0,   Text = "63" },
                    new { Hz = 125.0,  Text = "125" },
                    new { Hz = 250.0,  Text = "250" },
                    new { Hz = 500.0,  Text = "500" },
                    new { Hz = 1000.0, Text = "1k" },
                    new { Hz = 2000.0, Text = "2k" },
                    new { Hz = 4000.0, Text = "4k" },
                    new { Hz = 8000.0, Text = "8k" },
                    new { Hz = 16000.0,Text = "16k" }
                };
                double logMin = Math.Log(24.0);
                double logSpan = Math.Log(20000.0) - logMin;
                int axisY = plotBottom + AurallisTheme.S(3f, s);
                int lastRight = -1000;
                foreach (var fm in freqMarks)
                {
                    double frac = (Math.Log(fm.Hz) - logMin) / logSpan;
                    int cx = plotLeft + (int)Math.Round(frac * plotW);
                    int tw = TextRenderer.MeasureText(g, fm.Text, axisFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width;
                    int tx = cx - tw / 2;
                    if (tx < plotLeft) tx = plotLeft;
                    if (tx + tw > plotRight) tx = plotRight - tw;
                    if (tx <= lastRight + AurallisTheme.S(4f, s)) continue;
                    lastRight = tx + tw;
                    TextRenderer.DrawText(g, fm.Text, axisFont, new Rectangle(tx, axisY, tw + 2, axisH + 1),
                        Color.FromArgb(88, 102, 126), TextFormatFlags.Left | TextFormatFlags.NoPadding);
                }
            }
        }

        private void DrawStereoFill(Graphics g, int x, int y, int w, int h, float level)
        {
            int fw = (int)Math.Round(w * Clamp01(level));
            if (fw <= 0) return;
            using (var grad = new LinearGradientBrush(new Rectangle(x, y, Math.Max(2, w), Math.Max(2, h)),
                AurallisTheme.GoldDim, AurallisTheme.GoldBright, LinearGradientMode.Horizontal))
            {
                var blend = new ColorBlend(3);
                blend.Colors = new[] { Color.FromArgb(130, 104, 54), AurallisTheme.Gold, AurallisTheme.Emerald };
                blend.Positions = new[] { 0f, 0.78f, 1f };
                grad.InterpolationColors = blend;
                g.FillRectangle(grad, x, y, fw, h);
            }
        }

        private Color SegmentColor(float frac)
        {
            if (frac >= 0.86f) return stateKind == "playing" ? AurallisTheme.Emerald : AurallisTheme.GoldBright;
            if (frac >= 0.52f)
            {
                float t = (frac - 0.52f) / 0.34f;
                return LerpColor(AurallisTheme.Gold, AurallisTheme.GoldBright, t);
            }
            float b = frac / 0.52f;
            return LerpColor(Color.FromArgb(108, 84, 44), AurallisTheme.Gold, b);
        }

        private static Color LerpColor(Color a, Color b, float t)
        {
            if (t < 0f) t = 0f;
            if (t > 1f) t = 1f;
            return Color.FromArgb(
                (int)(a.R + (b.R - a.R) * t),
                (int)(a.G + (b.G - a.G) * t),
                (int)(a.B + (b.B - a.B) * t));
        }
    }

    internal sealed class StatusBadgePill : Control
    {
        private string stateKind = "idle";

        internal StatusBadgePill()
        {
            DoubleBuffered = true;
            Size = new Size(126, 30);
            Font = AurallisTheme.UiBoldFont(9.2f);
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        }

        internal void SetState(string label, string kind)
        {
            Text = label ?? "";
            stateKind = kind ?? "idle";
            Invalidate();
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            g.Clear(AurallisTheme.BgHeader);

            Color bg, border, dot, fg;
            if (stateKind == "playing")
            {
                bg = AurallisTheme.EmeraldBg; border = AurallisTheme.EmeraldBorder;
                dot = AurallisTheme.Emerald; fg = AurallisTheme.Emerald;
            }
            else if (stateKind == "error")
            {
                bg = AurallisTheme.AmberBg; border = AurallisTheme.AmberBorder;
                dot = AurallisTheme.Amber; fg = AurallisTheme.Amber;
            }
            else if (stateKind == "waiting" || stateKind == "buffering")
            {
                bg = AurallisTheme.IceBlueBg; border = AurallisTheme.IceBlueBorder;
                dot = AurallisTheme.IceBlue; fg = AurallisTheme.IceBlue;
            }
            else
            {
                bg = Color.FromArgb(24, 30, 42); border = AurallisTheme.BorderControl;
                dot = AurallisTheme.Gold; fg = AurallisTheme.TextSecondary;
            }

            var rect = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
            using (var path = AurallisTheme.RoundedRect(rect, Height / 2f))
            using (var b = new SolidBrush(bg))
            using (var p = new Pen(border, 1f))
            {
                g.FillPath(b, path);
                g.DrawPath(p, path);
            }

            // Glowing LED dot (DPI-aware)
            float s = AurallisTheme.DpiScale(g);
            float dotSz = 8f * s;
            float haloSz = 12f * s;
            float dy = (Height - dotSz) / 2f;
            float dx = 13f * s;
            using (var halo = new SolidBrush(Color.FromArgb(70, dot)))
                g.FillEllipse(halo, dx - 2f * s, dy - 2f * s, haloSz, haloSz);
            using (var core = new SolidBrush(dot))
                g.FillEllipse(core, dx, dy, dotSz, dotSz);

            int textX = AurallisTheme.S(24f, s);
            TextRenderer.DrawText(g, Text, Font, new Rectangle(textX, 0, Math.Max(10, Width - textX - AurallisTheme.S(6f, s)), Height), fg,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
        }
    }
}

using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Globalization;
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
        private bool alertActive;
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

        internal bool IsAlert
        {
            get { return alertActive; }
            set { if (alertActive != value) { alertActive = value; Invalidate(); } }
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
            else if (alertActive)
            {
                bgTop = pressed ? Color.FromArgb(88, 48, 22) : (hovered ? Color.FromArgb(116, 66, 30) : Color.FromArgb(96, 54, 24));
                bgBot = pressed ? Color.FromArgb(64, 34, 16) : (hovered ? Color.FromArgb(84, 46, 20) : Color.FromArgb(70, 38, 18));
                borderCol = AurallisTheme.Amber;
                fg = AurallisTheme.Amber;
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
    // - Range: -99.0 dB to 0.0 dB
    // - Mouse wheel: 0.5 dB per notch (Shift + wheel: 0.1 dB fine-tune)
    // - Vertical drag: smooth continuous sweep (Shift + drag: ultra-fine 0.1 dB)
    // - Double click: reset to -3.0 dB recommended headroom
    internal sealed class RotaryVolumeDial : Control
    {
        private const double MinDb = -99.0;
        private const double MaxDb = 0.0;
        private const double DefaultDb = -3.0;
        private const float StartAngleDeg = 135f;
        private const float SweepAngleDeg = 270f;
        private const double PixelsPerTenthDb = 2.0;

        private double valueDb = -3.0;
        private bool muted;
        private bool hovered;
        private bool dragging;
        private int dragStartY;
        private double dragStartValue;

        internal event EventHandler ValueChanged;
        internal event EventHandler MuteToggled;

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

        internal bool Muted
        {
            get { return muted; }
            set { if (muted != value) { muted = value; Invalidate(); } }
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
            if (!Enabled) return;
            if (e.Button == MouseButtons.Middle)
            {
                var mh = MuteToggled;
                if (mh != null) mh(this, EventArgs.Empty);
                return;
            }
            if (e.Button != MouseButtons.Left) return;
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
            double pxPerTenth = (ModifierKeys & Keys.Shift) != 0 ? 5.0 : PixelsPerTenthDb;
            double tenths = Math.Round(dy / pxPerTenth);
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
            double stepDb = (ModifierKeys & Keys.Shift) != 0 ? 0.1 : 0.5;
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
            else if (e.KeyCode == Keys.M)
            {
                var mh = MuteToggled;
                if (mh != null) mh(this, EventArgs.Empty);
                e.Handled = true;
            }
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

            // 1. Subtle radial precision tick marks (every 3 dB across -99..0, major every 15 dB)
            for (int db = -99; db <= 0; db += 3)
            {
                double f = (db - MinDb) / (MaxDb - MinDb);
                double rad = (StartAngleDeg + f * SweepAngleDeg) * Math.PI / 180.0;
                bool major = (db % 15 == 0 || db == -99);
                bool activeTick = (db <= valueDb + 0.05);
                float r0 = outerR - (major ? 4.5f : 2.5f);
                float r1 = outerR + (major ? 3.5f : 0.8f);
                Color tc = !Enabled ? Color.FromArgb(44, 52, 66)
                         : (muted && activeTick) ? Color.FromArgb(148, 102, 54)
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
                Color glowBase = muted ? AurallisTheme.Amber : AurallisTheme.Gold;
                if (Enabled)
                {
                    using (var glowPen = new Pen(Color.FromArgb(hovered || dragging ? 70 : (muted ? 34 : 42), glowBase), 10f))
                    {
                        glowPen.StartCap = LineCap.Round;
                        glowPen.EndCap = LineCap.Round;
                        g.DrawArc(glowPen, arcRect, StartAngleDeg, activeSweep);
                    }
                }
                Color arcCol = !Enabled ? AurallisTheme.GoldDim
                             : muted ? AurallisTheme.Amber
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
                           : muted ? AurallisTheme.Amber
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

            // 7. Scale labels (-99 / 0 dB) cleanly positioned below arc endpoints (DPI-safe)
            using (var scaleFont = AurallisTheme.MonoFont(7.6f))
            {
                float s = AurallisTheme.DpiScale(g);
                var szL = TextRenderer.MeasureText(g, "-99", scaleFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);
                var szR = TextRenderer.MeasureText(g, "0 dB", scaleFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);
                int labelY = Math.Min(Height - szL.Height - 1, (int)Math.Round(cy + outerR * 0.78f));
                int lx = Math.Max(2, (int)Math.Round(cx - outerR * 0.72f - szL.Width / 2f));
                int rx = Math.Min(Width - szR.Width - 2, (int)Math.Round(cx + outerR * 0.74f - szR.Width / 2f));
                TextRenderer.DrawText(g, "-99", scaleFont, new Rectangle(lx, labelY, szL.Width + 2, szL.Height + 2),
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
        internal double LiveSpeedX;
        internal bool LiveGrActive;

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
            if (StateKind == "error" || StateKind == "reconnecting") return AurallisTheme.Amber;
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

                // Row 1: Signal path caption + status detail (or real-time conversion speed pill while playing)
                TextRenderer.DrawText(g, "SIGNAL PATH", micro, new Rectangle(padX, padTop, microW, row1H),
                    AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);

                if (StateKind == "playing" && LiveSpeedX > 0.0)
                {
                    string numStr = LiveSpeedX >= 100.0
                        ? LiveSpeedX.ToString("0.0", CultureInfo.InvariantCulture) + "x"
                        : LiveSpeedX.ToString("0.00", CultureInfo.InvariantCulture) + "x";
                    string speedText = L10n.T("変換速度 ", "SPEED ") + numStr;
                    Color spdColor = LiveSpeedX >= 1.25
                        ? AurallisTheme.Emerald
                        : (LiveSpeedX >= 1.05 ? AurallisTheme.GoldBright : AurallisTheme.Amber);
                    Color spdBg = LiveSpeedX >= 1.25
                        ? AurallisTheme.EmeraldBg
                        : (LiveSpeedX >= 1.05 ? AurallisTheme.GoldDarkBg : AurallisTheme.AmberBg);
                    using (var spdFont = AurallisTheme.MonoFont(8.1f, FontStyle.Bold))
                    {
                        var spdSz = TextRenderer.MeasureText(g, speedText, spdFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding);
                        int dotSz = Math.Max(4, AurallisTheme.S(5f, s));
                        int padH = AurallisTheme.S(9f, s);
                        int pillW = padH + dotSz + AurallisTheme.S(6f, s) + spdSz.Width + padH;
                        int pillH = Math.Max(row1H + AurallisTheme.S(2f, s), spdSz.Height + AurallisTheme.S(4f, s));
                        int pillX = Width - padX - pillW;
                        int pillY = padTop + (row1H - pillH) / 2;
                        var pillRect = new RectangleF(pillX, pillY, pillW, pillH);
                        using (var pPath = AurallisTheme.RoundedRect(pillRect, pillH / 2f))
                        using (var pFill = new SolidBrush(spdBg))
                        using (var pPen = new Pen(Color.FromArgb(120, spdColor), 1f))
                        {
                            g.FillPath(pFill, pPath);
                            g.DrawPath(pPen, pPath);
                        }
                        using (var dBrush = new SolidBrush(spdColor))
                            g.FillEllipse(dBrush, pillX + padH, pillY + (pillH - dotSz) / 2f, dotSz, dotSz);
                        int tx = pillX + padH + dotSz + AurallisTheme.S(6f, s);
                        TextRenderer.DrawText(g, speedText, spdFont, new Rectangle(tx, pillY, spdSz.Width + 4, pillH),
                            spdColor, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
                    }
                }
                else
                {
                    Color detailColor = StateKind == "error" ? AurallisTheme.Amber : AurallisTheme.TextSecondary;
                    int detX = padX + microW;
                    int detW = Math.Max(40, Width - padX - detX);
                    TextRenderer.DrawText(g, StatusDetail, detailFont, new Rectangle(detX, padTop, detW, row1H), detailColor,
                        TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
                }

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

                string[] labels = new[] { "OUTPUT DEVICE", "DSP ENGINE", "FILTER / FIR", "PRE-DSP / SAFETY" };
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
            internal float DbL;
            internal float DbR;
            internal int OvrMask;
            internal float[] Bands;
        }

        private readonly float[] targetBands = new float[BandCount];
        private readonly float[] displayBands = new float[BandCount];
        private readonly float[] peakCaps = new float[BandCount];
        private readonly long[] peakHoldUntil = new long[BandCount];

        private readonly System.Collections.Generic.Queue<QueuedFrame> delayQueue = new System.Collections.Generic.Queue<QueuedFrame>();
        private readonly System.Collections.Generic.Queue<float[]> bandPool = new System.Collections.Generic.Queue<float[]>();
        private readonly System.Diagnostics.Stopwatch clock = System.Diagnostics.Stopwatch.StartNew();
        private readonly System.Windows.Forms.Timer animTimer = new System.Windows.Forms.Timer { Interval = 16 };

        private float targetL, targetR;
        private float displayL, displayR;
        private float peakCapL, peakCapR;
        private float targetDbL = -99.9f, targetDbR = -99.9f;
        private float displayDbL = -99.9f, displayDbR = -99.9f;
        private long dbHoldUntilL, dbHoldUntilR;
        private long ovrUntilL, ovrUntilR;
        private int syncDelayMs = 800;
        private long lastScheduledMs;
        private long lastTickMs;
        private string stateKind = "idle";
        private bool hasSignal;

        // Cached static OLED backdrop & GDI+ brushes/fonts (rebuilt only on resize, DPI, or state change)
        private Bitmap cachedBg;
        private int cachedW, cachedH, cachedParentArgb;
        private float cachedDpi;
        private string cachedStateKind;
        private Font cachedLrFont;
        private Font cachedOvrFont;
        private Font cachedStatusFont;
        private LinearGradientBrush cachedStereoNormal;
        private LinearGradientBrush cachedStereoOvr;
        private SolidBrush cachedCapEmerald;
        private SolidBrush cachedCapGold;
        private SolidBrush cachedCapOvr;
        private SolidBrush[] cachedSegBrushes;
        private float cScale, cBarW, cSegH;
        private bool cHasMeter;
        private int cTrackX, cTrackW, cBarYL, cBarYR, cBarH, cDbX, cDbW, cMyL, cMyR, cLrH;
        private int cPlotLeft, cPlotTop, cPlotW, cPlotH, cPlotBottom, cTotalSegs, cIdleMsgH;
        private readonly float[] cBarX = new float[BandCount];
        private float[] cSegY;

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
                string next = value ?? "idle";
                if (stateKind == next) return;
                stateKind = next;
                Invalidate();
            }
        }

        internal int SyncDelayMs
        {
            get { return syncDelayMs; }
            set { syncDelayMs = Math.Max(0, Math.Min(7000, value)); }
        }

        internal void PushFrame(float peakL, float peakR, float[] bands, int overrideDelayMs = -1,
            float dbL = -99.9f, float dbR = -99.9f, int ovrMask = 0)
        {
            if (bands == null || bands.Length < BandCount) return;
            float[] copy = bandPool.Count > 0 ? bandPool.Dequeue() : new float[BandCount];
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
                DbL = dbL,
                DbR = dbR,
                OvrMask = ovrMask,
                Bands = copy
            });
            while (delayQueue.Count > 240)
            {
                var dropped = delayQueue.Dequeue();
                if (dropped.Bands != null && bandPool.Count < 64) bandPool.Enqueue(dropped.Bands);
            }

            hasSignal = true;
            if (!animTimer.Enabled)
            {
                lastTickMs = now;
                animTimer.Start();
            }
        }

        internal void Reset()
        {
            while (delayQueue.Count > 0)
            {
                var dropped = delayQueue.Dequeue();
                if (dropped.Bands != null && bandPool.Count < 64) bandPool.Enqueue(dropped.Bands);
            }
            lastScheduledMs = 0;
            targetL = 0f;
            targetR = 0f;
            peakCapL = 0f;
            peakCapR = 0f;
            targetDbL = -99.9f;
            targetDbR = -99.9f;
            displayDbL = -99.9f;
            displayDbR = -99.9f;
            dbHoldUntilL = 0;
            dbHoldUntilR = 0;
            ovrUntilL = 0;
            ovrUntilR = 0;
            for (int i = 0; i < BandCount; i++)
            {
                targetBands[i] = 0f;
                peakHoldUntil[i] = 0;
            }
            hasSignal = false;
            if (!animTimer.Enabled)
            {
                lastTickMs = clock.ElapsedMilliseconds;
                animTimer.Start();
            }
            if (Visible) Invalidate();
        }

        protected override void OnVisibleChanged(EventArgs e)
        {
            base.OnVisibleChanged(e);
            if (Visible && Width > 0 && Height > 0) Invalidate();
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                animTimer.Stop();
                animTimer.Dispose();
                DisposeCache();
            }
            base.Dispose(disposing);
        }

        private void DisposeCache()
        {
            if (cachedBg != null) { cachedBg.Dispose(); cachedBg = null; }
            if (cachedLrFont != null) { cachedLrFont.Dispose(); cachedLrFont = null; }
            if (cachedOvrFont != null) { cachedOvrFont.Dispose(); cachedOvrFont = null; }
            if (cachedStatusFont != null) { cachedStatusFont.Dispose(); cachedStatusFont = null; }
            if (cachedStereoNormal != null) { cachedStereoNormal.Dispose(); cachedStereoNormal = null; }
            if (cachedStereoOvr != null) { cachedStereoOvr.Dispose(); cachedStereoOvr = null; }
            if (cachedCapEmerald != null) { cachedCapEmerald.Dispose(); cachedCapEmerald = null; }
            if (cachedCapGold != null) { cachedCapGold.Dispose(); cachedCapGold = null; }
            if (cachedCapOvr != null) { cachedCapOvr.Dispose(); cachedCapOvr = null; }
            if (cachedSegBrushes != null)
            {
                for (int i = 0; i < cachedSegBrushes.Length; i++)
                {
                    if (cachedSegBrushes[i] != null) cachedSegBrushes[i].Dispose();
                }
                cachedSegBrushes = null;
            }
            cachedW = 0;
            cachedH = 0;
        }

        private static float Clamp01(float v) { return v < 0f ? 0f : (v > 1f ? 1f : v); }

        private void OnAnimTick(object sender, EventArgs e)
        {
            long now = clock.ElapsedMilliseconds;
            long elapsedMs = lastTickMs > 0 ? (now - lastTickMs) : 16;
            lastTickMs = now;
            // Normalize ballistics to the original 25 ms step so 60 fps animation keeps identical feel
            float dtScale = Math.Max(0.25f, Math.Min(3.0f, elapsedMs / 25.0f));
            float stereoAttack = 1f - (float)Math.Pow(1.0 - 0.55, dtScale);
            float bandAttack = 1f - (float)Math.Pow(1.0 - 0.60, dtScale);

            while (delayQueue.Count > 0 && delayQueue.Peek().ReleaseMs <= now)
            {
                var frame = delayQueue.Dequeue();
                targetL = frame.PeakL;
                targetR = frame.PeakR;
                targetDbL = frame.DbL;
                targetDbR = frame.DbR;
                if (frame.PeakL > 0.005f && (frame.DbL >= displayDbL || frame.PeakL >= peakCapL))
                {
                    peakCapL = Math.Max(peakCapL, frame.PeakL);
                    displayDbL = Math.Max(displayDbL, frame.DbL);
                    dbHoldUntilL = now + 2000;
                }
                if (frame.PeakR > 0.005f && (frame.DbR >= displayDbR || frame.PeakR >= peakCapR))
                {
                    peakCapR = Math.Max(peakCapR, frame.PeakR);
                    displayDbR = Math.Max(displayDbR, frame.DbR);
                    dbHoldUntilR = now + 2000;
                }
                if ((frame.OvrMask & 1) != 0) ovrUntilL = now + 2000;
                if ((frame.OvrMask & 2) != 0) ovrUntilR = now + 2000;
                for (int i = 0; i < BandCount; i++) targetBands[i] = Clamp01(frame.Bands[i]);
                if (frame.Bands != null && bandPool.Count < 64) bandPool.Enqueue(frame.Bands);
            }

            // Smooth stereo live bar ballistics
            displayL = StepMeter(displayL, targetL, stereoAttack, 0.032f * dtScale);
            displayR = StepMeter(displayR, targetR, stereoAttack, 0.032f * dtScale);

            // 2-second peak-hold cap & numeric dB release (both jump instantly on new peak, hold 2s, then glide down)
            if (now >= dbHoldUntilL)
            {
                if (peakCapL > displayL)
                {
                    peakCapL = Math.Max(displayL, peakCapL - 0.018f * dtScale);
                    if (peakCapL < 0.004f) peakCapL = 0f;
                }
                else
                {
                    peakCapL = displayL;
                }
                if (displayDbL > targetDbL)
                {
                    displayDbL = Math.Max(targetDbL, displayDbL - 1.15f * dtScale);
                    if (displayDbL <= -95.0f && targetDbL <= -95.0f) displayDbL = -99.9f;
                }
                else if (targetDbL > -95.0f)
                {
                    displayDbL = targetDbL;
                    dbHoldUntilL = now + 2000;
                }
            }
            if (now >= dbHoldUntilR)
            {
                if (peakCapR > displayR)
                {
                    peakCapR = Math.Max(displayR, peakCapR - 0.018f * dtScale);
                    if (peakCapR < 0.004f) peakCapR = 0f;
                }
                else
                {
                    peakCapR = displayR;
                }
                if (displayDbR > targetDbR)
                {
                    displayDbR = Math.Max(targetDbR, displayDbR - 1.15f * dtScale);
                    if (displayDbR <= -95.0f && targetDbR <= -95.0f) displayDbR = -99.9f;
                }
                else if (targetDbR > -95.0f)
                {
                    displayDbR = targetDbR;
                    dbHoldUntilR = now + 2000;
                }
            }

            bool moving = delayQueue.Count > 0 || now < ovrUntilL || now < ovrUntilR ||
                          now < dbHoldUntilL || now < dbHoldUntilR ||
                          displayL > 0.004f || displayR > 0.004f || peakCapL > 0.004f || peakCapR > 0.004f;

            for (int i = 0; i < BandCount; i++)
            {
                float t = targetBands[i];
                float cur = displayBands[i];
                if (t > cur)
                    cur = cur + (t - cur) * bandAttack;
                else
                    cur = Math.Max(t, cur - 0.030f * dtScale);
                if (cur < 0.003f) cur = 0f;
                displayBands[i] = cur;

                if (cur >= peakCaps[i])
                {
                    peakCaps[i] = cur;
                    peakHoldUntil[i] = now + 400; // 400 ms hold (frame-rate independent)
                }
                else if (now >= peakHoldUntil[i])
                {
                    peakCaps[i] = Math.Max(cur, peakCaps[i] - 0.016f * dtScale);
                    if (peakCaps[i] < 0.003f) peakCaps[i] = 0f;
                }

                if (cur > 0f || peakCaps[i] > 0f) moving = true;
            }

            if (!hasSignal && !moving)
            {
                animTimer.Stop();
            }

            // Skip GDI+ repaint when panel is hidden (inactive tab) or window is minimized
            if (Visible && Width > 0 && Height > 0)
            {
                var form = FindForm();
                if (form == null || form.WindowState != FormWindowState.Minimized)
                    Invalidate();
            }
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

        private bool EnsureCache(Graphics screenG)
        {
            int w = Width;
            int h = Height;
            if (w <= 2 || h <= 2) return false;
            float s = AurallisTheme.DpiScale(screenG);
            Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgChassis;
            int parentArgb = parentBg.ToArgb();

            if (cachedBg != null && cachedW == w && cachedH == h &&
                Math.Abs(cachedDpi - s) < 0.01f && cachedStateKind == stateKind && cachedParentArgb == parentArgb)
            {
                return true;
            }

            DisposeCache();
            cachedW = w;
            cachedH = h;
            cachedDpi = s;
            cachedStateKind = stateKind;
            cachedParentArgb = parentArgb;
            cScale = s;

            cachedLrFont = AurallisTheme.MonoFont(6.4f);
            cachedOvrFont = AurallisTheme.MonoFont(6.4f, FontStyle.Bold);
            cachedStatusFont = AurallisTheme.DisplayFont(7.2f);
            cachedCapEmerald = new SolidBrush(AurallisTheme.Emerald);
            cachedCapGold = new SolidBrush(AurallisTheme.GoldBright);
            cachedCapOvr = new SolidBrush(Color.FromArgb(255, 76, 86));

            cachedBg = new Bitmap(w, h, System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
            cachedBg.SetResolution(screenG.DpiX, screenG.DpiY);

            using (var g = Graphics.FromImage(cachedBg))
            using (var micro = AurallisTheme.DisplayFont(7.8f, FontStyle.Bold))
            using (var axisFont = AurallisTheme.MonoFont(6.8f))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
                g.Clear(parentBg);

                var outer = new RectangleF(0.5f, 0.5f, w - 1.5f, h - 1.5f);
                using (var path = AurallisTheme.RoundedRect(outer, 12f * s))
                using (var bg = new LinearGradientBrush(outer, Color.FromArgb(11, 15, 22), AurallisTheme.BgOled, LinearGradientMode.Vertical))
                using (var border = new Pen(AurallisTheme.BorderOled, 1.2f))
                {
                    g.FillPath(bg, path);
                    g.DrawPath(border, path);
                }

                Color stateColor = AccentForState();
                int glowPad = AurallisTheme.S(16f, s);
                using (var glow = new LinearGradientBrush(new RectangleF(glowPad, 1f, Math.Max(40f, w - glowPad * 2f), 2f),
                    Color.FromArgb(0, stateColor), Color.FromArgb(130, stateColor), LinearGradientMode.Horizontal))
                {
                    var blend = new ColorBlend(3);
                    blend.Colors = new[] { Color.FromArgb(0, stateColor), Color.FromArgb(145, stateColor), Color.FromArgb(0, stateColor) };
                    blend.Positions = new[] { 0f, 0.5f, 1f };
                    glow.InterpolationColors = blend;
                    using (var pen = new Pen(glow, Math.Max(1.5f, 1.5f * s)))
                        g.DrawLine(pen, glowPad, 1.5f, w - glowPad, 1.5f);
                }

                int padX = AurallisTheme.S(16f, s);
                int padTop = AurallisTheme.S(10f, s);
                int padBot = AurallisTheme.S(8f, s);
                int microH = AurallisTheme.LineHeight(screenG, micro);
                int axisH = AurallisTheme.LineHeight(screenG, axisFont);
                cIdleMsgH = AurallisTheme.LineHeight(screenG, cachedStatusFont);

                // Header: SPECTRUM ANALYZER (left) + live L/R mini peak bars (right)
                int titleW = TextRenderer.MeasureText(screenG, "SPECTRUM ANALYZER", micro, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(6f, s);
                TextRenderer.DrawText(g, "SPECTRUM ANALYZER", micro, new Rectangle(padX, padTop, titleW, microH),
                    AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);

                int availMeterW = w - padX * 2 - titleW - AurallisTheme.S(12f, s);
                int meterW = Math.Min(AurallisTheme.S(148f, s), Math.Max(AurallisTheme.S(64f, s), availMeterW));
                int headerBottom = padTop + microH;
                cHasMeter = meterW >= AurallisTheme.S(64f, s);
                if (cHasMeter)
                {
                    cLrH = AurallisTheme.LineHeight(screenG, cachedLrFont);
                    cBarH = Math.Max(3, AurallisTheme.S(3.8f, s));
                    int rowPitch = Math.Max(cBarH + AurallisTheme.S(4f, s), cLrH);
                    int mx = w - padX - meterW;
                    cMyL = padTop + AurallisTheme.S(1f, s);
                    cMyR = cMyL + rowPitch;
                    int lblW = TextRenderer.MeasureText(screenG, "R", cachedLrFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(5f, s);
                    cDbW = TextRenderer.MeasureText(screenG, "-99.9", cachedOvrFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(4f, s);
                    int dbGap = AurallisTheme.S(5f, s);
                    cTrackX = mx + lblW;
                    cTrackW = Math.Max(AurallisTheme.S(24f, s), meterW - lblW - dbGap - cDbW);
                    cDbX = cTrackX + cTrackW + dbGap;
                    cBarYL = cMyL + Math.Max(0, (cLrH - cBarH) / 2);
                    cBarYR = cMyR + Math.Max(0, (cLrH - cBarH) / 2);

                    TextRenderer.DrawText(g, "L", cachedLrFont, new Rectangle(mx, cMyL, lblW, cLrH),
                        AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                    TextRenderer.DrawText(g, "R", cachedLrFont, new Rectangle(mx, cMyR, lblW, cLrH),
                        AurallisTheme.TextMuted, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);

                    using (var trackBg = new SolidBrush(Color.FromArgb(20, 27, 39)))
                    {
                        g.FillRectangle(trackBg, cTrackX, cBarYL, cTrackW, cBarH);
                        g.FillRectangle(trackBg, cTrackX, cBarYR, cTrackW, cBarH);
                    }

                    // Cache horizontal stereo gradient brushes once per layout
                    var gradRect = new Rectangle(cTrackX, cBarYL, Math.Max(2, cTrackW), Math.Max(2, cBarH));
                    cachedStereoNormal = new LinearGradientBrush(gradRect, AurallisTheme.GoldDim, AurallisTheme.GoldBright, LinearGradientMode.Horizontal);
                    var blendN = new ColorBlend(3);
                    blendN.Colors = new[] { Color.FromArgb(130, 104, 54), AurallisTheme.Gold, AurallisTheme.Emerald };
                    blendN.Positions = new[] { 0f, 0.78f, 1f };
                    cachedStereoNormal.InterpolationColors = blendN;

                    cachedStereoOvr = new LinearGradientBrush(gradRect, AurallisTheme.GoldDim, AurallisTheme.GoldBright, LinearGradientMode.Horizontal);
                    var blendO = new ColorBlend(3);
                    blendO.Colors = new[] { Color.FromArgb(148, 108, 48), AurallisTheme.Amber, Color.FromArgb(255, 76, 86) };
                    blendO.Positions = new[] { 0f, 0.78f, 1f };
                    cachedStereoOvr.InterpolationColors = blendO;

                    headerBottom = Math.Max(headerBottom, cMyR + cLrH);
                }

                // Plot area bounds
                int dbAxisW = TextRenderer.MeasureText(screenG, "-48", axisFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(5f, s);
                cPlotLeft = padX + dbAxisW;
                int plotRight = w - padX;
                cPlotTop = headerBottom + AurallisTheme.S(6f, s);
                cPlotBottom = h - padBot - axisH - AurallisTheme.S(4f, s);
                cPlotW = Math.Max(40, plotRight - cPlotLeft);
                cPlotH = Math.Max(36, cPlotBottom - cPlotTop);

                // Subtle dB gridlines (-12, -24, -48, -72 dB across -78..0 range)
                int[] dbTicks = new[] { -12, -24, -48, -72 };
                using (var gridPen = new Pen(Color.FromArgb(20, 28, 42), 1f))
                using (var basePen = new Pen(Color.FromArgb(34, 45, 64), 1f))
                {
                    foreach (int db in dbTicks)
                    {
                        float norm = (db + 78f) / 78f;
                        int gy = cPlotBottom - (int)Math.Round(norm * cPlotH);
                        if (gy > cPlotTop && gy < cPlotBottom - 2)
                        {
                            g.DrawLine(gridPen, cPlotLeft, gy, plotRight, gy);
                            TextRenderer.DrawText(g, db.ToString(), axisFont,
                                new Rectangle(padX - 2, gy - axisH / 2, dbAxisW, axisH),
                                Color.FromArgb(72, 86, 108),
                                TextFormatFlags.Right | TextFormatFlags.NoPadding);
                        }
                    }
                    g.DrawLine(basePen, cPlotLeft, cPlotBottom, plotRight, cPlotBottom);
                }

                // Precompute 32-band geometry, baseline ticks, and vertical segment brush table
                float slotW = (float)cPlotW / BandCount;
                float barGap = Math.Max(1.5f, Math.Min(3f * s, slotW * 0.24f));
                cBarW = Math.Max(2f, slotW - barGap);
                float segPitch = Math.Max(3.2f, 4.2f * s);
                cSegH = Math.Max(1.8f, segPitch - Math.Max(1.1f, 1.3f * s));
                cTotalSegs = Math.Max(8, (int)Math.Floor(cPlotH / segPitch));

                float restH = Math.Max(1.5f, 1.8f * s);
                using (var restBrush = new SolidBrush(Color.FromArgb(38, 48, 66)))
                {
                    g.SmoothingMode = SmoothingMode.None;
                    for (int i = 0; i < BandCount; i++)
                    {
                        float bx = cPlotLeft + i * slotW + barGap * 0.5f;
                        cBarX[i] = bx;
                        g.FillRectangle(restBrush, bx, cPlotBottom - restH, cBarW, restH);
                    }
                }

                cSegY = new float[cTotalSegs];
                cachedSegBrushes = new SolidBrush[cTotalSegs];
                for (int seg = 0; seg < cTotalSegs; seg++)
                {
                    cSegY[seg] = cPlotBottom - (seg + 1) * segPitch;
                    cachedSegBrushes[seg] = new SolidBrush(SegmentColor((float)(seg + 1) / cTotalSegs));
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
                int axisY = cPlotBottom + AurallisTheme.S(3f, s);
                int lastRight = -1000;
                foreach (var fm in freqMarks)
                {
                    double frac = (Math.Log(fm.Hz) - logMin) / logSpan;
                    int cx = cPlotLeft + (int)Math.Round(frac * cPlotW);
                    int tw = TextRenderer.MeasureText(screenG, fm.Text, axisFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width;
                    int tx = cx - tw / 2;
                    if (tx < cPlotLeft) tx = cPlotLeft;
                    if (tx + tw > plotRight) tx = plotRight - tw;
                    if (tx <= lastRight + AurallisTheme.S(4f, s)) continue;
                    lastRight = tx + tw;
                    TextRenderer.DrawText(g, fm.Text, axisFont, new Rectangle(tx, axisY, tw + 2, axisH + 1),
                        Color.FromArgb(88, 102, 126), TextFormatFlags.Left | TextFormatFlags.NoPadding);
                }
            }
            return true;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            if (!EnsureCache(g)) return;

            // 1. Instant blit of pre-rendered static OLED frame, gridlines, and axis labels
            g.DrawImageUnscaled(cachedBg, 0, 0);
            g.SmoothingMode = SmoothingMode.None;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;

            // 2. Stereo L/R live bar fills, peak caps, and numeric dB readouts (zero brush/font allocations)
            if (cHasMeter)
            {
                long nowMs = clock.ElapsedMilliseconds;
                bool ovrL = nowMs < ovrUntilL;
                bool ovrR = nowMs < ovrUntilR;

                DrawStereoFillCached(g, cTrackX, cBarYL, cTrackW, cBarH, ovrL ? 1f : displayL, ovrL);
                DrawStereoFillCached(g, cTrackX, cBarYR, cTrackW, cBarH, ovrR ? 1f : displayR, ovrR);
                DrawStereoPeakCapCached(g, cTrackX, cBarYL, cTrackW, cBarH, ovrL ? 1f : peakCapL, ovrL, cScale);
                DrawStereoPeakCapCached(g, cTrackX, cBarYR, cTrackW, cBarH, ovrR ? 1f : peakCapR, ovrR, cScale);

                DrawChannelReadout(g, cachedLrFont, cachedOvrFont, cDbX, cMyL, cDbW, cLrH, displayDbL, ovrL);
                DrawChannelReadout(g, cachedLrFont, cachedOvrFont, cDbX, cMyR, cDbW, cLrH, displayDbR, ovrR);
            }

            // 3. 32 segmented OLED spectrum bars + floating peak-hold caps (zero allocations)
            float capH = Math.Max(1.8f, 2f * cScale);
            bool anyActive = false;
            for (int i = 0; i < BandCount; i++)
            {
                float level = displayBands[i];
                float cap = peakCaps[i];
                if (level <= 0.005f && cap <= 0.005f) continue;
                anyActive = true;

                float bx = cBarX[i];
                int litSegs = (int)Math.Round(level * cTotalSegs);
                if (litSegs > cTotalSegs) litSegs = cTotalSegs;
                for (int seg = 0; seg < litSegs; seg++)
                {
                    float sy = cSegY[seg];
                    if (sy < cPlotTop) break;
                    g.FillRectangle(cachedSegBrushes[seg], bx, sy, cBarW, cSegH);
                }

                if (cap > 0.02f)
                {
                    float capY = cPlotBottom - cap * cPlotH;
                    if (capY < cPlotTop) capY = cPlotTop;
                    g.FillRectangle(cap > 0.85f ? cachedCapEmerald : cachedCapGold, bx, capY, cBarW, capH);
                }
            }

            // 4. Subtle standby indicator when no audio is flowing
            if (!anyActive)
            {
                string idleMsg = (stateKind == "waiting" || stateKind == "buffering")
                    ? "AWAITING AUDIO SIGNAL"
                    : "REALTIME 32-BAND FFT  ·  STANDBY";
                TextRenderer.DrawText(g, idleMsg, cachedStatusFont,
                    new Rectangle(cPlotLeft, cPlotTop + (cPlotH - cIdleMsgH) / 2, cPlotW, cIdleMsgH),
                    Color.FromArgb(72, 86, 110),
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
            }
        }

        private static void DrawChannelReadout(Graphics g, Font normalFont, Font boldFont, int x, int y, int w, int h, float db, bool ovr)
        {
            if (ovr)
            {
                TextRenderer.DrawText(g, "OVR", boldFont, new Rectangle(x, y, w, h),
                    Color.FromArgb(255, 76, 86), TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                return;
            }
            if (db <= -95.0f)
            {
                TextRenderer.DrawText(g, "-∞", normalFont, new Rectangle(x, y, w, h),
                    Color.FromArgb(84, 98, 122), TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                return;
            }
            string txt = db >= -0.05f && db < 0.05f ? "0.0" : db.ToString("0.0", System.Globalization.CultureInfo.InvariantCulture);
            Color fg = db >= -2.0f ? AurallisTheme.GoldBright : AurallisTheme.TextSecondary;
            TextRenderer.DrawText(g, txt, normalFont, new Rectangle(x, y, w, h),
                fg, TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
        }

        private void DrawStereoPeakCapCached(Graphics g, int x, int y, int w, int h, float capLevel, bool ovr, float s)
        {
            if (capLevel <= 0.015f) return;
            float capW = Math.Max(2f, 2.2f * s);
            float cx = x + (w - capW) * Clamp01(capLevel);
            SolidBrush cb = ovr ? cachedCapOvr : (capLevel > 0.85f ? cachedCapEmerald : cachedCapGold);
            g.FillRectangle(cb, cx, y - 1f, capW, h + 2f);
        }

        private void DrawStereoFillCached(Graphics g, int x, int y, int w, int h, float level, bool ovr)
        {
            int fw = (int)Math.Round(w * Clamp01(level));
            if (fw <= 0) return;
            LinearGradientBrush grad = ovr ? cachedStereoOvr : cachedStereoNormal;
            if (grad != null) g.FillRectangle(grad, x, y, fw, h);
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
            else if (stateKind == "error" || stateKind == "reconnecting")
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

    // ADI-2 Remote-inspired compact rotary dial with exact RotaryVolumeDial ergonomics:
    // - Smooth mouse wheel (Shift for coarse) + gentle vertical drag + double-click reset + right-click exact entry
    // - Supports linear, bipolar (centered at 0), logarithmic (Freq/Q), and discrete integer (Crossfeed 0..5)
    internal sealed class MiniRotaryDial : Control
    {
        private const float StartAngleDeg = 135f;
        private const float SweepAngleDeg = 270f;

        private double minVal;
        private double maxVal;
        private double defaultVal;
        private double stepVal;
        private double currentVal;
        private bool bipolar;
        private bool logScale;
        private bool integerSnap;
        private bool activeAccent;
        private Color accentColor = AurallisTheme.Gold;
        private Func<double, string> formatter;

        private bool hovered;
        private bool dragging;
        private int dragStartY;
        private double dragStartNorm;

        internal event EventHandler ValueChanged;
        internal event EventHandler Interacted;

        internal MiniRotaryDial(string name, double min, double max, double defVal, double step,
                                bool isBipolar = false, bool isLog = false, bool isInt = false,
                                Func<double, string> valueFormatter = null)
        {
            Name = name;
            minVal = min;
            maxVal = max;
            defaultVal = defVal;
            stepVal = step;
            currentVal = defVal;
            bipolar = isBipolar;
            logScale = isLog && min > 0 && max > min;
            integerSnap = isInt;
            formatter = valueFormatter;

            DoubleBuffered = true;
            Cursor = Cursors.Hand;
            TabStop = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw |
                     ControlStyles.Selectable | ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
        }

        internal double Value
        {
            get { return currentVal; }
            set
            {
                double v = ClampAndSnap(value);
                if (Math.Abs(currentVal - v) < 1e-9) return;
                currentVal = v;
                Invalidate();
                var h = ValueChanged;
                if (h != null) h(this, EventArgs.Empty);
            }
        }

        internal bool ActiveAccent
        {
            get { return activeAccent; }
            set { if (activeAccent != value) { activeAccent = value; Invalidate(); } }
        }

        internal Color AccentColor
        {
            get { return accentColor; }
            set { if (accentColor != value) { accentColor = value; Invalidate(); } }
        }

        internal double WheelStep { get; set; }
        internal double ShiftWheelStep { get; set; }

        internal void SetValueSilent(double value)
        {
            double v = ClampAndSnap(value);
            if (Math.Abs(currentVal - v) < 1e-9) return;
            currentVal = v;
            Invalidate();
        }

        private double ClampAndSnap(double v)
        {
            if (Double.IsNaN(v) || Double.IsInfinity(v)) v = defaultVal;
            if (v < minVal) v = minVal;
            if (v > maxVal) v = maxVal;
            if (integerSnap)
            {
                v = Math.Round(v);
            }
            else if (logScale)
            {
                if (maxVal >= 1000.0)
                {
                    // Frequency rounding: 0.1 Hz below 100, 1 Hz below 1000, 10 Hz above 1000
                    if (v < 100.0) v = Math.Round(v * 10.0) / 10.0;
                    else if (v < 1000.0) v = Math.Round(v);
                    else v = Math.Round(v / 10.0) * 10.0;
                }
                else
                {
                    v = Math.Round(v * 100.0) / 100.0;
                }
            }
            else if (stepVal > 0)
            {
                v = Math.Round(v / stepVal) * stepVal;
                v = Math.Round(v * 1000.0) / 1000.0;
            }
            if (Math.Abs(v) < 1e-6 && minVal <= 0 && maxVal >= 0) v = 0.0;
            if (v < minVal) v = minVal;
            if (v > maxVal) v = maxVal;
            return v;
        }

        private double ValueToNorm(double v)
        {
            if (maxVal <= minVal) return 0.0;
            double clamped = Math.Max(minVal, Math.Min(maxVal, v));
            if (logScale)
                return Math.Log(clamped / minVal) / Math.Log(maxVal / minVal);
            return (clamped - minVal) / (maxVal - minVal);
        }

        private double NormToValue(double n)
        {
            if (n < 0.0) n = 0.0;
            if (n > 1.0) n = 1.0;
            if (logScale)
                return minVal * Math.Pow(maxVal / minVal, n);
            return minVal + n * (maxVal - minVal);
        }

        private void NotifyInteracted()
        {
            var h = Interacted;
            if (h != null) h(this, EventArgs.Empty);
        }

        protected override void OnEnabledChanged(EventArgs e)
        {
            base.OnEnabledChanged(e);
            if (!Enabled) dragging = false;
            Cursor = Enabled ? Cursors.Hand : Cursors.Default;
            Invalidate();
        }

        protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; Invalidate(); }

        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (!Enabled) return;
            Focus();
            NotifyInteracted();
            if (e.Button == MouseButtons.Right)
            {
                PromptExactValue();
                return;
            }
            if (e.Button != MouseButtons.Left) return;
            dragging = true;
            dragStartY = e.Y;
            dragStartNorm = ValueToNorm(currentVal);
            Capture = true;
            Cursor = Cursors.SizeNS;
            Invalidate();
        }

        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            if (!dragging || !Enabled) return;
            int dy = dragStartY - e.Y;
            // Gentle vertical drag matching RotaryVolumeDial feel (~170 px full sweep, Shift = ultra-fine 450 px)
            double sweepPx = integerSnap ? 140.0 : ((ModifierKeys & Keys.Shift) != 0 ? 460.0 : 185.0);
            double norm = dragStartNorm + dy / sweepPx;
            Value = NormToValue(norm);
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
            if (!Enabled) return;
            NotifyInteracted();
            Value = defaultVal;
        }

        protected override void OnMouseWheel(MouseEventArgs e)
        {
            base.OnMouseWheel(e);
            if (!Enabled || e.Delta == 0) return;
            NotifyInteracted();
            int notches = e.Delta / 120;
            if (notches == 0) notches = e.Delta > 0 ? 1 : -1;
            bool coarse = (ModifierKeys & Keys.Shift) != 0;
            if (integerSnap)
            {
                Value = currentVal + notches;
            }
            else if (logScale)
            {
                double factor = coarse ? 1.05 : 1.015;
                Value = currentVal * Math.Pow(factor, notches);
            }
            else
            {
                double delta;
                if (WheelStep > 0.0 || ShiftWheelStep > 0.0)
                {
                    delta = coarse
                        ? (ShiftWheelStep > 0.0 ? ShiftWheelStep : stepVal)
                        : (WheelStep > 0.0 ? WheelStep : stepVal);
                }
                else
                {
                    delta = stepVal * (coarse ? 5.0 : 1.0);
                }
                Value = currentVal + notches * delta;
            }
        }

        protected override bool IsInputKey(Keys keyData)
        {
            if (keyData == Keys.Up || keyData == Keys.Down || keyData == Keys.Left || keyData == Keys.Right)
                return true;
            return base.IsInputKey(keyData);
        }

        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (!Enabled) return;
            int dir = (e.KeyCode == Keys.Up || e.KeyCode == Keys.Right) ? 1
                    : (e.KeyCode == Keys.Down || e.KeyCode == Keys.Left) ? -1 : 0;
            if (dir == 0) return;
            NotifyInteracted();
            if (integerSnap) Value = currentVal + dir;
            else if (logScale) Value = currentVal * Math.Pow(1.015, dir);
            else Value = currentVal + dir * stepVal;
            e.Handled = true;
        }

        private void PromptExactValue()
        {
            using (var dlg = new Form())
            {
                dlg.Text = L10n.T("数値を直接入力", "Enter Exact Value");
                dlg.FormBorderStyle = FormBorderStyle.FixedDialog;
                dlg.MaximizeBox = false;
                dlg.MinimizeBox = false;
                dlg.ShowInTaskbar = false;
                dlg.StartPosition = FormStartPosition.CenterParent;
                dlg.BackColor = AurallisTheme.BgChassis;
                dlg.ForeColor = AurallisTheme.TextPrimary;
                dlg.Font = AurallisTheme.UiFont(9.2f);
                dlg.ClientSize = new Size(240, 102);
                dlg.HandleCreated += (s, e) => AurallisTheme.EnableDarkTitleBar(dlg.Handle);

                var tb = new TextBox {
                    Text = currentVal.ToString("0.##", System.Globalization.CultureInfo.InvariantCulture),
                    BackColor = AurallisTheme.BgControl,
                    ForeColor = AurallisTheme.TextPrimary,
                    BorderStyle = BorderStyle.FixedSingle,
                    Location = new Point(14, 16),
                    Width = 212
                };
                var ok = new DarkButton("ExactOk", L10n.T("決定", "OK"), true) { Location = new Point(144, 54), Size = new Size(82, 32) };
                var cancel = new DarkButton("ExactCancel", L10n.T("キャンセル", "Cancel"), false) { Location = new Point(54, 54), Size = new Size(82, 32) };
                ok.Click += (s, e) => { dlg.DialogResult = DialogResult.OK; dlg.Close(); };
                cancel.Click += (s, e) => { dlg.DialogResult = DialogResult.Cancel; dlg.Close(); };
                tb.KeyDown += (s, e) => {
                    if (e.KeyCode == Keys.Enter) { dlg.DialogResult = DialogResult.OK; dlg.Close(); e.Handled = true; }
                    else if (e.KeyCode == Keys.Escape) { dlg.DialogResult = DialogResult.Cancel; dlg.Close(); e.Handled = true; }
                };
                dlg.Controls.Add(tb);
                dlg.Controls.Add(cancel);
                dlg.Controls.Add(ok);
                if (dlg.ShowDialog(FindForm()) == DialogResult.OK)
                {
                    double parsed;
                    if (Double.TryParse(tb.Text.Trim(), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out parsed))
                        Value = parsed;
                }
            }
        }

        private string FormatReadout()
        {
            if (formatter != null) return formatter(currentVal);
            if (integerSnap) return ((int)Math.Round(currentVal)).ToString(System.Globalization.CultureInfo.InvariantCulture);
            return currentVal.ToString("0.0", System.Globalization.CultureInfo.InvariantCulture);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            float s = AurallisTheme.DpiScale(g);

            Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgCard;
            g.Clear(parentBg);

            using (var valFont = AurallisTheme.MonoFont(8.4f, FontStyle.Regular))
            {
                string readout = FormatReadout();
                int textH = String.IsNullOrEmpty(readout) ? 0 : (AurallisTheme.LineHeight(g, valFont) + AurallisTheme.S(2f, s));
                int availH = Math.Max(22, Height - textH);
                float side = Math.Min(Width - 4f * s, availH - 2f * s);
                float cx = Width / 2f;
                float cy = (availH / 2f) + (textH > 0 ? 1f * s : 0f);
                float arcR = Math.Max(10f * s, side * 0.44f);
                float knobR = Math.Max(7f * s, arcR - 4.2f * s);
                float trackW = Math.Max(2.2f, 2.8f * s);

                double norm = ValueToNorm(currentVal);
                float curAngle = StartAngleDeg + (float)(norm * SweepAngleDeg);

                // Recessed arc track
                var arcRect = new RectangleF(cx - arcR, cy - arcR, arcR * 2f, arcR * 2f);
                using (var trackPen = new Pen(Color.FromArgb(30, 38, 52), trackW))
                {
                    trackPen.StartCap = LineCap.Round;
                    trackPen.EndCap = LineCap.Round;
                    g.DrawArc(trackPen, arcRect, StartAngleDeg, SweepAngleDeg);
                }

                // Active arc (bipolar centered at 0, or unipolar from min)
                Color activeCol = !Enabled ? Color.FromArgb(62, 72, 88)
                                : (dragging || hovered) ? AurallisTheme.GoldBright
                                : (activeAccent ? accentColor : Color.FromArgb(142, 156, 178));

                if (bipolar && minVal < 0 && maxVal > 0)
                {
                    float zeroAngle = StartAngleDeg + (float)(ValueToNorm(0.0) * SweepAngleDeg);
                    float sweep = curAngle - zeroAngle;
                    if (Math.Abs(sweep) > 0.6f)
                    {
                        using (var actPen = new Pen(activeCol, trackW))
                        {
                            actPen.StartCap = LineCap.Round;
                            actPen.EndCap = LineCap.Round;
                            g.DrawArc(actPen, arcRect, zeroAngle, sweep);
                        }
                    }
                }
                else
                {
                    float sweep = (float)(norm * SweepAngleDeg);
                    if (sweep > 0.6f)
                    {
                        using (var actPen = new Pen(activeCol, trackW))
                        {
                            actPen.StartCap = LineCap.Round;
                            actPen.EndCap = LineCap.Round;
                            g.DrawArc(actPen, arcRect, StartAngleDeg, sweep);
                        }
                    }
                }

                // Machined knob body
                var knobRect = new RectangleF(cx - knobR, cy - knobR, knobR * 2f, knobR * 2f);
                using (var bodyGrad = new LinearGradientBrush(knobRect,
                    dragging ? Color.FromArgb(44, 52, 70) : (hovered ? Color.FromArgb(38, 46, 62) : Color.FromArgb(28, 35, 48)),
                    Color.FromArgb(12, 16, 24), 55f))
                    g.FillEllipse(bodyGrad, knobRect);

                Color rimCol = !Enabled ? Color.FromArgb(36, 44, 58)
                             : (dragging || hovered || Focused) ? AurallisTheme.Gold
                             : Color.FromArgb(56, 68, 90);
                using (var rimPen = new Pen(rimCol, Math.Max(1f, 1.1f * s)))
                    g.DrawEllipse(rimPen, knobRect);

                // Crisp ADI-2 style indicator ring/dot near rim
                double rad = curAngle * Math.PI / 180.0;
                float dotDist = knobR * 0.60f;
                float dotR = Math.Max(2.2f, 2.5f * s);
                float dx = cx + (float)(Math.Cos(rad) * dotDist);
                float dy = cy + (float)(Math.Sin(rad) * dotDist);
                using (var dp = new Pen(activeCol, Math.Max(1.4f, 1.6f * s)))
                    g.DrawEllipse(dp, dx - dotR, dy - dotR, dotR * 2f, dotR * 2f);

                // Numeric readout below knob (when non-empty)
                if (!String.IsNullOrEmpty(readout))
                {
                    Color fg = !Enabled ? AurallisTheme.TextDisabled
                             : (dragging || hovered) ? AurallisTheme.GoldBright
                             : (activeAccent ? AurallisTheme.TextPrimary : AurallisTheme.TextSecondary);
                    TextRenderer.DrawText(g, readout, valFont,
                        new Rectangle(0, availH - 1, Width, textH + 1), fg,
                        TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                }
            }
        }
    }

    // OLED Logarithmic Parametric EQ Frequency Response Graph (20 Hz .. 20 kHz, -12 .. +12 dB with ±10 dB ticks)
    internal sealed class EqGraphPanel : Control
    {
        private const double MinFreq = 20.0;
        private const double MaxFreq = 20000.0;
        private const double MaxDb = 12.0;

        private PreDspSettings settings;
        private int selectedBand = 0;

        internal EqGraphPanel()
        {
            DoubleBuffered = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        }

        internal void BindSettings(PreDspSettings s, int selectedBandIndex)
        {
            settings = s;
            selectedBand = selectedBandIndex;
            Invalidate();
        }

        internal int SelectedBand
        {
            get { return selectedBand; }
            set { if (selectedBand != value) { selectedBand = value; Invalidate(); } }
        }

        private static float FreqToX(double hz, float left, float width)
        {
            double norm = Math.Log10(Math.Max(MinFreq, Math.Min(MaxFreq, hz)) / MinFreq) / Math.Log10(MaxFreq / MinFreq);
            return left + (float)(norm * width);
        }

        private static float DbToY(double db, float top, float height)
        {
            double clamped = Math.Max(-MaxDb, Math.Min(MaxDb, db));
            double norm = (MaxDb - clamped) / (2.0 * MaxDb);
            return top + (float)(norm * height);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            float s = AurallisTheme.DpiScale(g);

            Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgCard;
            g.Clear(parentBg);

            var outer = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
            using (var path = AurallisTheme.RoundedRect(outer, 8f * s))
            using (var bg = new LinearGradientBrush(outer, Color.FromArgb(8, 12, 18), AurallisTheme.BgOled, LinearGradientMode.Vertical))
            using (var border = new Pen(AurallisTheme.BorderOled, 1.1f))
            {
                g.FillPath(bg, path);
                g.DrawPath(border, path);
            }

            float padL = 34f * s;
            float padR = 14f * s;
            float padT = 10f * s;
            float padB = 20f * s;
            float plotW = Math.Max(40f, Width - padL - padR);
            float plotH = Math.Max(30f, Height - padT - padB);

            using (var gridFont = AurallisTheme.MonoFont(7.4f))
            using (var minorPen = new Pen(Color.FromArgb(20, 27, 40), 1f))
            using (var majorPen = new Pen(Color.FromArgb(36, 46, 66), 1f))
            using (var zeroPen = new Pen(Color.FromArgb(66, 82, 110), 1.1f))
            {
                // Logarithmic frequency grid lines (20 Hz .. 20 kHz)
                double[] decades = new[] { 10.0, 100.0, 1000.0, 10000.0 };
                for (int d = 0; d < decades.Length; d++)
                {
                    for (int m = 1; m <= 9; m++)
                    {
                        double f = decades[d] * m;
                        if (f < MinFreq || f > MaxFreq) continue;
                        float x = FreqToX(f, padL, plotW);
                        g.DrawLine((m == 1 || f == MinFreq) ? majorPen : minorPen, x, padT, x, padT + plotH);
                    }
                }
                float x20k = FreqToX(20000.0, padL, plotW);
                g.DrawLine(majorPen, x20k, padT, x20k, padT + plotH);

                // Horizontal dB lines (+10, +5, 0, -5, -10 dB)
                int[] dbTicks = new[] { 10, 5, 0, -5, -10 };
                for (int i = 0; i < dbTicks.Length; i++)
                {
                    float y = DbToY(dbTicks[i], padT, plotH);
                    g.DrawLine(dbTicks[i] == 0 ? zeroPen : minorPen, padL, y, padL + plotW, y);
                    string lbl = dbTicks[i] > 0 ? ("+" + dbTicks[i]) : dbTicks[i].ToString();
                    TextRenderer.DrawText(g, lbl, gridFont,
                        new Rectangle(2, (int)Math.Round(y - 7f * s), (int)Math.Round(padL - 5f * s), (int)Math.Round(14f * s)),
                        AurallisTheme.TextMuted, TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                }

                // Frequency axis labels (shifted left for generous midrange visibility)
                var freqLabels = new[] {
                    new KeyValuePair<double, string>(20.0, "20"),
                    new KeyValuePair<double, string>(50.0, "50"),
                    new KeyValuePair<double, string>(100.0, "100"),
                    new KeyValuePair<double, string>(200.0, "200"),
                    new KeyValuePair<double, string>(500.0, "500"),
                    new KeyValuePair<double, string>(1000.0, "1k"),
                    new KeyValuePair<double, string>(2000.0, "2k"),
                    new KeyValuePair<double, string>(5000.0, "5k"),
                    new KeyValuePair<double, string>(10000.0, "10k"),
                    new KeyValuePair<double, string>(20000.0, "20k")
                };
                int lblY = (int)Math.Round(padT + plotH + 2f * s);
                int lblH = Math.Max(12, Height - lblY - 1);
                for (int i = 0; i < freqLabels.Length; i++)
                {
                    float x = FreqToX(freqLabels[i].Key, padL, plotW);
                    int w = AurallisTheme.S(34f, s);
                    TextRenderer.DrawText(g, freqLabels[i].Value, gridFont,
                        new Rectangle((int)Math.Round(x - w / 2f), lblY, w, lblH),
                        AurallisTheme.TextMuted, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                }
            }

            if (settings == null) return;
            var slot = settings.ActiveSlot();
            bool enabled = settings.PeqEnabled;

            int samples = Math.Max(140, Math.Min(360, (int)plotW));
            var freqs = new double[samples];
            var totalDb = new double[samples];
            var selDb = new double[samples];
            for (int i = 0; i < samples; i++)
            {
                double t = (double)i / (samples - 1);
                freqs[i] = MinFreq * Math.Pow(MaxFreq / MinFreq, t);
            }
            slot.EvaluateResponseDb(freqs, totalDb, selDb, selectedBand);

            var clipState = g.Save();
            g.SetClip(new RectangleF(padL, padT, plotW, plotH));

            float zeroY = DbToY(0.0, padT, plotH);

            // Subtle selected-band highlight curve
            if (enabled && selectedBand >= 0 && selectedBand < slot.Bands.Count && slot.Bands[selectedBand].Enabled)
            {
                var selPts = new PointF[samples];
                for (int i = 0; i < samples; i++)
                    selPts[i] = new PointF(FreqToX(freqs[i], padL, plotW), DbToY(selDb[i], padT, plotH));
                using (var selPen = new Pen(Color.FromArgb(110, AurallisTheme.IceBlue), Math.Max(1.2f, 1.3f * s)))
                    g.DrawLines(selPen, selPts);
            }

            // Combined EQ response curve + soft champagne-gold translucent fill
            var pts = new PointF[samples];
            for (int i = 0; i < samples; i++)
                pts[i] = new PointF(FreqToX(freqs[i], padL, plotW), DbToY(totalDb[i], padT, plotH));

            Color curveCol = enabled ? AurallisTheme.GoldBright : Color.FromArgb(92, 104, 124);
            using (var fillPath = new GraphicsPath())
            {
                fillPath.AddLine(pts[0].X, zeroY, pts[0].X, pts[0].Y);
                fillPath.AddLines(pts);
                fillPath.AddLine(pts[samples - 1].X, pts[samples - 1].Y, pts[samples - 1].X, zeroY);
                fillPath.CloseFigure();
                using (var fillBrush = new SolidBrush(Color.FromArgb(enabled ? 36 : 16, curveCol)))
                    g.FillPath(fillBrush, fillPath);
            }
            if (enabled)
            {
                using (var glowPen = new Pen(Color.FromArgb(48, AurallisTheme.Gold), Math.Max(4.0f, 4.5f * s)))
                {
                    glowPen.LineJoin = LineJoin.Round;
                    g.DrawLines(glowPen, pts);
                }
            }
            using (var curvePen = new Pen(curveCol, Math.Max(1.8f, 2.0f * s)))
            {
                curvePen.LineJoin = LineJoin.Round;
                g.DrawLines(curvePen, pts);
            }

            // Numbered band nodes on the curve
            using (var nodeFont = AurallisTheme.MonoFont(7.0f, FontStyle.Bold))
            {
                for (int i = 0; i < slot.Bands.Count; i++)
                {
                    var b = slot.Bands[i];
                    if (!b.Enabled) continue;
                    float nx = FreqToX(b.FreqHz, padL, plotW);
                    double yDb = (b.Type == "LP" || b.Type == "HP") ? 0.0 : b.GainDb;
                    float ny = DbToY(yDb, padT, plotH);
                    bool isSel = (i == selectedBand);
                    float nr = (isSel ? 7.0f : 5.5f) * s;
                    Color nodeBg = !enabled ? Color.FromArgb(46, 54, 68)
                                 : isSel ? AurallisTheme.IceBlue : AurallisTheme.Gold;
                    using (var nb = new SolidBrush(Color.FromArgb(220, nodeBg)))
                        g.FillEllipse(nb, nx - nr, ny - nr, nr * 2f, nr * 2f);
                    using (var np = new Pen(AurallisTheme.BgOled, 1.2f))
                        g.DrawEllipse(np, nx - nr, ny - nr, nr * 2f, nr * 2f);
                    TextRenderer.DrawText(g, (i + 1).ToString(), nodeFont,
                        new Rectangle((int)Math.Round(nx - nr), (int)Math.Round(ny - nr), (int)Math.Round(nr * 2f), (int)Math.Round(nr * 2f)),
                        Color.FromArgb(10, 14, 20), TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                }
            }

            g.Restore(clipState);
        }
    }

    internal enum NavIconKind { Gear, Waveform, Home, Player }

    internal sealed class SegmentedTabButton : Control
    {
        private bool activeTab;
        private bool hovered;

        internal SegmentedTabButton(string name, string text = "")
        {
            Name = name;
            Text = text;
            DoubleBuffered = true;
            Cursor = Cursors.Hand;
            Font = AurallisTheme.UiBoldFont(8.8f);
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
                int barPad = AurallisTheme.S(10f, s);
                float barH = Math.Max(2f, 2.2f * s);
                using (var gp = new SolidBrush(AurallisTheme.Gold))
                    g.FillRectangle(gp, barPad, Height - barH - 1f, Math.Max(8, Width - barPad * 2), barH);
            }

            TextRenderer.DrawText(g, Text, Font, new Rectangle(6, 0, Math.Max(8, Width - 12), Height), fg,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
        }
    }

    // Smartphone-style bottom navigation tab button with crisp custom vector icons
    internal sealed class NavTabButton : Control
    {
        private readonly NavIconKind iconKind;
        private bool activeTab;
        private bool hovered;
        private bool pressed;

        internal NavTabButton(string name, string text, NavIconKind icon)
        {
            Name = name;
            Text = text;
            iconKind = icon;
            DoubleBuffered = true;
            Cursor = Cursors.Hand;
            Font = AurallisTheme.UiBoldFont(9.0f);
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
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; pressed = false; Invalidate(); }
        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (e.Button == MouseButtons.Left && Enabled) { Focus(); pressed = true; Invalidate(); }
        }
        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            if (pressed) { pressed = false; Invalidate(); }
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
            float s = AurallisTheme.DpiScale(g);

            Color parentBg = Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgHeader;
            g.Clear(parentBg);

            Color bg = activeTab ? Color.FromArgb(28, 35, 50)
                     : pressed ? Color.FromArgb(18, 24, 35)
                     : hovered ? Color.FromArgb(24, 30, 44)
                     : Color.FromArgb(17, 22, 32);
            Color border = activeTab ? Color.FromArgb(115, AurallisTheme.Gold)
                         : hovered ? Color.FromArgb(72, 88, 114)
                         : AurallisTheme.BorderSubtle;
            Color fg = activeTab ? AurallisTheme.GoldBright
                     : hovered ? AurallisTheme.TextPrimary
                     : AurallisTheme.TextSecondary;

            var rect = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
            using (var path = AurallisTheme.RoundedRect(rect, 8f * s))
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
                    g.FillRectangle(gp, barPad, 1f, Math.Max(10, Width - barPad * 2), barH);
            }

            float iconSz = 16f * s;
            var txtSz = TextRenderer.MeasureText(g, Text, Font, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
            float gap = 7f * s;
            float totalW = iconSz + gap + txtSz.Width;
            float startX = Math.Max(8f * s, (Width - totalW) / 2f);
            float iconCy = Height / 2f;
            float iconCx = startX + iconSz / 2f;

            DrawIcon(g, iconCx, iconCy, iconSz, fg, s);

            int textX = (int)Math.Round(startX + iconSz + gap);
            TextRenderer.DrawText(g, Text, Font,
                new Rectangle(textX, 0, Math.Max(10, Width - textX - AurallisTheme.S(6f, s)), Height),
                fg, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
        }

        private void DrawIcon(Graphics g, float cx, float cy, float sz, Color col, float s)
        {
            using (var pen = new Pen(col, Math.Max(1.4f, 1.6f * s)))
            {
                pen.StartCap = LineCap.Round;
                pen.EndCap = LineCap.Round;
                pen.LineJoin = LineJoin.Round;

                if (iconKind == NavIconKind.Gear)
                {
                    float rOut = sz * 0.44f;
                    float rIn = sz * 0.30f;
                    float rHole = sz * 0.16f;
                    for (int i = 0; i < 8; i++)
                    {
                        double a = i * Math.PI / 4.0;
                        g.DrawLine(pen,
                            cx + (float)(Math.Cos(a) * rIn), cy + (float)(Math.Sin(a) * rIn),
                            cx + (float)(Math.Cos(a) * rOut), cy + (float)(Math.Sin(a) * rOut));
                    }
                    g.DrawEllipse(pen, cx - rIn, cy - rIn, rIn * 2f, rIn * 2f);
                    g.DrawEllipse(pen, cx - rHole, cy - rHole, rHole * 2f, rHole * 2f);
                }
                else if (iconKind == NavIconKind.Waveform)
                {
                    float half = sz * 0.46f;
                    var pts = new[] {
                        new PointF(cx - half, cy + sz * 0.06f),
                        new PointF(cx - half * 0.62f, cy + sz * 0.06f),
                        new PointF(cx - half * 0.34f, cy - sz * 0.36f),
                        new PointF(cx + half * 0.02f, cy + sz * 0.36f),
                        new PointF(cx + half * 0.36f, cy - sz * 0.24f),
                        new PointF(cx + half * 0.64f, cy + sz * 0.06f),
                        new PointF(cx + half, cy + sz * 0.06f)
                    };
                    g.DrawLines(pen, pts);
                }
                else if (iconKind == NavIconKind.Player)
                {
                    float r = sz * 0.44f;
                    g.DrawEllipse(pen, cx - r, cy - r, r * 2f, r * 2f);
                    float tx = cx - r * 0.24f;
                    float ty = r * 0.38f;
                    var tri = new[] {
                        new PointF(tx, cy - ty),
                        new PointF(cx + r * 0.44f, cy),
                        new PointF(tx, cy + ty)
                    };
                    using (var tb = new SolidBrush(col))
                        g.FillPolygon(tb, tri);
                }
                else // Home
                {
                    float w = sz * 0.44f;
                    float h = sz * 0.40f;
                    // Roof
                    g.DrawLines(pen, new[] {
                        new PointF(cx - w, cy - h * 0.05f),
                        new PointF(cx, cy - h),
                        new PointF(cx + w, cy - h * 0.05f)
                    });
                    // Walls & floor
                    float bw = w * 0.72f;
                    g.DrawLines(pen, new[] {
                        new PointF(cx - bw, cy - h * 0.18f),
                        new PointF(cx - bw, cy + h),
                        new PointF(cx + bw, cy + h),
                        new PointF(cx + bw, cy - h * 0.18f)
                    });
                }
            }
        }
    }
}

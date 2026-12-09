using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace AurallisCore.Desktop
{
    internal sealed class PlayerPanel : Panel
    {
        // ---- Shared icon drawing helpers (⋮ kebab menu & ＝ drag-reorder grip) ----
        private static void DrawKebabDots(Graphics g, Rectangle rect, bool hovered, bool darkPill, float sc)
        {
            var prev = g.SmoothingMode;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            if (darkPill)
            {
                var rf = new RectangleF(rect.X + 0.5f, rect.Y + 0.5f, rect.Width - 1f, rect.Height - 1f);
                using (var path = AurallisTheme.RoundedRect(rf, 5f * sc))
                using (var bg = new SolidBrush(hovered ? Color.FromArgb(228, 22, 28, 42) : Color.FromArgb(168, 12, 16, 24)))
                using (var pen = new Pen(hovered ? AurallisTheme.Gold : Color.FromArgb(95, 160, 175, 200), 1f))
                {
                    g.FillPath(bg, path);
                    g.DrawPath(pen, path);
                }
            }
            else if (hovered)
            {
                var rf = new RectangleF(rect.X + 1f, rect.Y + 2f, rect.Width - 2f, rect.Height - 4f);
                using (var path = AurallisTheme.RoundedRect(rf, 4f * sc))
                using (var bg = new SolidBrush(Color.FromArgb(46, 58, 80)))
                    g.FillPath(bg, path);
            }

            float cx = rect.X + rect.Width / 2f;
            float cy = rect.Y + rect.Height / 2f;
            float r = Math.Max(1.35f, 1.45f * sc);
            float gap = Math.Max(4.2f, 4.5f * sc);
            Color dotCol = hovered ? AurallisTheme.GoldBright
                         : (darkPill ? Color.FromArgb(232, 238, 248) : Color.FromArgb(152, 168, 192));
            using (var br = new SolidBrush(dotCol))
            {
                g.FillEllipse(br, cx - r, cy - gap - r, r * 2f, r * 2f);
                g.FillEllipse(br, cx - r, cy - r, r * 2f, r * 2f);
                g.FillEllipse(br, cx - r, cy + gap - r, r * 2f, r * 2f);
            }
            g.SmoothingMode = prev;
        }

        private static void DrawReorderGrip(Graphics g, Rectangle rect, bool hovered, bool active, float sc)
        {
            var prev = g.SmoothingMode;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            if (hovered || active)
            {
                var rf = new RectangleF(rect.X + 1f, rect.Y + 3f, rect.Width - 2f, rect.Height - 6f);
                using (var path = AurallisTheme.RoundedRect(rf, 4f * sc))
                using (var bg = new SolidBrush(active ? Color.FromArgb(62, 50, 24) : Color.FromArgb(42, 54, 74)))
                    g.FillPath(bg, path);
            }
            float cx = rect.X + rect.Width / 2f;
            float cy = rect.Y + rect.Height / 2f;
            float halfW = Math.Max(5.5f, 6.2f * sc);
            float dy = Math.Max(2.5f, 2.7f * sc);
            float penW = Math.Max(1.6f, 1.8f * sc);
            Color col = (active || hovered) ? AurallisTheme.GoldBright : Color.FromArgb(132, 148, 174);
            using (var pen = new Pen(col, penW))
            {
                pen.StartCap = LineCap.Round;
                pen.EndCap = LineCap.Round;
                g.DrawLine(pen, cx - halfW, cy - dy, cx + halfW, cy - dy);
                g.DrawLine(pen, cx - halfW, cy + dy, cx + halfW, cy + dy);
            }
            g.SmoothingMode = prev;
        }

        private sealed class DarkMenuColorTable : ProfessionalColorTable
        {
            public override Color MenuBorder { get { return AurallisTheme.BorderControl; } }
            public override Color MenuItemBorder { get { return AurallisTheme.Gold; } }
            public override Color MenuItemSelected { get { return Color.FromArgb(38, 48, 68); } }
            public override Color MenuItemSelectedGradientBegin { get { return Color.FromArgb(38, 48, 68); } }
            public override Color MenuItemSelectedGradientEnd { get { return Color.FromArgb(38, 48, 68); } }
            public override Color MenuStripGradientBegin { get { return AurallisTheme.BgCard; } }
            public override Color MenuStripGradientEnd { get { return AurallisTheme.BgCard; } }
            public override Color ToolStripDropDownBackground { get { return Color.FromArgb(20, 26, 38); } }
            public override Color ImageMarginGradientBegin { get { return Color.FromArgb(20, 26, 38); } }
            public override Color ImageMarginGradientMiddle { get { return Color.FromArgb(20, 26, 38); } }
            public override Color ImageMarginGradientEnd { get { return Color.FromArgb(20, 26, 38); } }
            public override Color SeparatorDark { get { return AurallisTheme.BorderSubtle; } }
            public override Color SeparatorLight { get { return AurallisTheme.BorderSubtle; } }
        }

        private sealed class DarkMenuRenderer : ToolStripProfessionalRenderer
        {
            internal DarkMenuRenderer() : base(new DarkMenuColorTable()) { RoundedEdges = false; }

            protected override void OnRenderItemText(ToolStripItemTextRenderEventArgs e)
            {
                e.TextColor = !e.Item.Enabled ? AurallisTheme.TextDisabled
                            : (e.Item.Selected ? AurallisTheme.GoldBright : AurallisTheme.TextPrimary);
                base.OnRenderItemText(e);
            }

            protected override void OnRenderArrow(ToolStripArrowRenderEventArgs e)
            {
                e.ArrowColor = e.Item.Enabled ? (e.Item.Selected ? AurallisTheme.GoldBright : AurallisTheme.TextSecondary) : AurallisTheme.TextDisabled;
                base.OnRenderArrow(e);
            }
        }

        private sealed class KebabIconButton : Control
        {
            private bool hovered;
            internal KebabIconButton(string name)
            {
                Name = name;
                DoubleBuffered = true;
                Cursor = Cursors.Hand;
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
                BackColor = AurallisTheme.BgOled;
            }
            protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
            protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; Invalidate(); }
            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                float sc = AurallisTheme.DpiScale(g);
                g.Clear(Parent != null && Parent.BackColor != Color.Transparent ? Parent.BackColor : AurallisTheme.BgOled);
                var rf = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
                using (var path = AurallisTheme.RoundedRect(rf, 6f * sc))
                using (var bg = new SolidBrush(hovered ? AurallisTheme.BgControlHov : AurallisTheme.BgControl))
                using (var pen = new Pen(hovered ? AurallisTheme.Gold : AurallisTheme.BorderControl, 1f))
                {
                    g.FillPath(bg, path);
                    g.DrawPath(pen, path);
                }
                DrawKebabDots(g, ClientRectangle, hovered, false, sc);
            }
        }

        // ---- Custom sleek controls for Aurallis Core Player ----
        private sealed class JacketArtBox : Control
        {
            private Bitmap art;
            private readonly Color backdropColor;

            internal JacketArtBox(Color? backdrop = null)
            {
                backdropColor = backdrop ?? AurallisTheme.BgCard;
                DoubleBuffered = true;
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            }

            internal void SetArtwork(Bitmap bmp)
            {
                var old = art;
                art = bmp;
                Invalidate();
                if (old != null && old != bmp) old.Dispose();
            }

            protected override void Dispose(bool disposing)
            {
                if (disposing && art != null) { art.Dispose(); art = null; }
                base.Dispose(disposing);
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                float s = AurallisTheme.DpiScale(g);
                g.Clear(backdropColor);

                int side = Math.Max(20, Math.Min(Width, Height) - 2);
                int ox = (Width - side) / 2;
                int oy = (Height - side) / 2;
                var rect = new RectangleF(ox + 0.5f, oy + 0.5f, side - 1f, side - 1f);

                using (var path = AurallisTheme.RoundedRect(rect, 8f * s))
                {
                    var state = g.Save();
                    g.SetClip(path);
                    if (art != null)
                    {
                        float scale = Math.Max((float)side / art.Width, (float)side / art.Height);
                        float dw = art.Width * scale;
                        float dh = art.Height * scale;
                        g.DrawImage(art, ox + (side - dw) / 2f, oy + (side - dh) / 2f, dw, dh);
                    }
                    else
                    {
                        using (var bg = new LinearGradientBrush(rect, Color.FromArgb(24, 30, 44), Color.FromArgb(10, 14, 21), 45f))
                            g.FillRectangle(bg, rect);
                        float cx = ox + side / 2f;
                        float cy = oy + side / 2f;
                        float rOut = side * 0.36f;
                        float rMid = side * 0.22f;
                        float rIn = side * 0.10f;
                        using (var p1 = new Pen(Color.FromArgb(46, AurallisTheme.Gold), Math.Max(1.2f, 1.4f * s)))
                        using (var p2 = new Pen(Color.FromArgb(95, AurallisTheme.Gold), Math.Max(1.3f, 1.5f * s)))
                        using (var br = new SolidBrush(Color.FromArgb(140, AurallisTheme.Gold)))
                        {
                            g.DrawEllipse(p1, cx - rOut, cy - rOut, rOut * 2f, rOut * 2f);
                            g.DrawEllipse(p2, cx - rMid, cy - rMid, rMid * 2f, rMid * 2f);
                            g.FillEllipse(br, cx - rIn * 0.5f, cy - rIn * 0.5f, rIn, rIn);
                        }
                    }
                    g.Restore(state);

                    using (var pen = new Pen(AurallisTheme.BorderSubtle, 1f))
                        g.DrawPath(pen, path);
                }
            }
        }

        private sealed class DarkSeekBar : Control
        {
            private double durationSec;
            private double positionSec;
            private bool dragging;
            private bool hovered;

            internal event Action<double> SeekRequested;

            internal DarkSeekBar()
            {
                DoubleBuffered = true;
                Cursor = Cursors.Hand;
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            }

            internal void SetProgress(double pos, double dur)
            {
                durationSec = Math.Max(0.0, dur);
                if (!dragging)
                {
                    positionSec = Math.Max(0.0, Math.Min(durationSec > 0.0 ? durationSec : pos, pos));
                    Invalidate();
                }
            }

            protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
            protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; Invalidate(); }

            protected override void OnMouseDown(MouseEventArgs e)
            {
                base.OnMouseDown(e);
                if (e.Button != MouseButtons.Left || durationSec <= 0.0) return;
                dragging = true;
                Capture = true;
                UpdateFromX(e.X);
            }

            protected override void OnMouseMove(MouseEventArgs e)
            {
                base.OnMouseMove(e);
                if (dragging) UpdateFromX(e.X);
            }

            protected override void OnMouseUp(MouseEventArgs e)
            {
                base.OnMouseUp(e);
                if (!dragging) return;
                dragging = false;
                Capture = false;
                UpdateFromX(e.X);
                var h = SeekRequested;
                if (h != null) h(positionSec);
            }

            private void UpdateFromX(int x)
            {
                int pad = 8;
                int w = Math.Max(1, Width - pad * 2);
                double frac = Math.Max(0.0, Math.Min(1.0, (double)(x - pad) / w));
                positionSec = frac * durationSec;
                Invalidate();
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                float s = AurallisTheme.DpiScale(g);
                g.Clear(AurallisTheme.BgCard);

                int pad = AurallisTheme.S(8f, s);
                int trackH = Math.Max(4, AurallisTheme.S(4.5f, s));
                int trackY = (Height - trackH) / 2;
                int trackW = Math.Max(10, Width - pad * 2);

                using (var bg = AurallisTheme.RoundedRect(new RectangleF(pad, trackY, trackW, trackH), trackH / 2f))
                using (var b = new SolidBrush(Color.FromArgb(28, 36, 52)))
                    g.FillPath(b, bg);

                double frac = (durationSec > 0.01) ? Math.Max(0.0, Math.Min(1.0, positionSec / durationSec)) : 0.0;
                float fillW = (float)(trackW * frac);
                if (fillW > 1f)
                {
                    using (var fp = AurallisTheme.RoundedRect(new RectangleF(pad, trackY, fillW, trackH), trackH / 2f))
                    using (var fb = new LinearGradientBrush(new RectangleF(pad, trackY, Math.Max(2f, trackW), trackH),
                        AurallisTheme.Gold, AurallisTheme.GoldBright, LinearGradientMode.Horizontal))
                        g.FillPath(fb, fp);
                }

                if (durationSec > 0.01)
                {
                    float r = (hovered || dragging) ? 6.2f * s : 4.8f * s;
                    float cx = pad + fillW;
                    float cy = Height / 2f;
                    using (var kb = new SolidBrush(AurallisTheme.GoldBright))
                    using (var kp = new Pen(Color.FromArgb(14, 18, 28), 1.5f))
                    {
                        g.FillEllipse(kb, cx - r, cy - r, r * 2f, r * 2f);
                        g.DrawEllipse(kp, cx - r, cy - r, r * 2f, r * 2f);
                    }
                }
            }
        }

        private enum TransportIcon { Shuffle, Prev, PlayPause, Stop, Next, Repeat }

        private sealed class TransportBtn : Control
        {
            private readonly TransportIcon icon;
            private readonly bool primary;
            private bool hovered;
            private bool activeState;
            private bool isPlayingState;
            private int repeatState;

            internal TransportBtn(string name, TransportIcon iconKind, bool isPrimary = false)
            {
                Name = name;
                icon = iconKind;
                primary = isPrimary;
                DoubleBuffered = true;
                Cursor = Cursors.Hand;
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            }

            internal bool ActiveState
            {
                get { return activeState; }
                set { if (activeState != value) { activeState = value; Invalidate(); } }
            }

            internal bool IsPlayingState
            {
                get { return isPlayingState; }
                set { if (isPlayingState != value) { isPlayingState = value; Invalidate(); } }
            }

            internal int RepeatState
            {
                get { return repeatState; }
                set { if (repeatState != value) { repeatState = value; Invalidate(); } }
            }

            protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
            protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; Invalidate(); }
            protected override void OnEnabledChanged(EventArgs e) { base.OnEnabledChanged(e); Cursor = Enabled ? Cursors.Hand : Cursors.Default; Invalidate(); }

            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
                float s = AurallisTheme.DpiScale(g);
                g.Clear(AurallisTheme.BgCard);

                var rect = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
                Color bg, border, fg;
                if (!Enabled)
                {
                    bg = AurallisTheme.BgControlDis;
                    border = AurallisTheme.BorderSubtle;
                    fg = AurallisTheme.TextDisabled;
                }
                else if (primary)
                {
                    bg = hovered ? AurallisTheme.GoldBright : AurallisTheme.Gold;
                    border = AurallisTheme.GoldBright;
                    fg = Color.FromArgb(14, 18, 26);
                }
                else if (activeState || repeatState > 0)
                {
                    bg = Color.FromArgb(30, 38, 54);
                    border = Color.FromArgb(120, AurallisTheme.Gold);
                    fg = AurallisTheme.GoldBright;
                }
                else
                {
                    bg = hovered ? Color.FromArgb(28, 36, 50) : Color.FromArgb(18, 24, 34);
                    border = hovered ? Color.FromArgb(78, 96, 126) : AurallisTheme.BorderSubtle;
                    fg = hovered ? AurallisTheme.TextPrimary : AurallisTheme.TextSecondary;
                }

                using (var path = AurallisTheme.RoundedRect(rect, 7f * s))
                using (var fill = new SolidBrush(bg))
                using (var pen = new Pen(border, 1f))
                {
                    g.FillPath(fill, path);
                    g.DrawPath(pen, path);
                }

                float cx = Width / 2f;
                float cy = Height / 2f;
                float sz = Math.Min(Width, Height) * 0.42f;

                using (var br = new SolidBrush(fg))
                using (var pen = new Pen(fg, Math.Max(1.5f, 1.7f * s)))
                {
                    pen.StartCap = LineCap.Round;
                    pen.EndCap = LineCap.Round;
                    pen.LineJoin = LineJoin.Round;

                    if (icon == TransportIcon.PlayPause)
                    {
                        if (isPlayingState)
                        {
                            float bw = sz * 0.28f;
                            float bh = sz * 0.92f;
                            float gap = sz * 0.22f;
                            g.FillRectangle(br, cx - gap / 2f - bw, cy - bh / 2f, bw, bh);
                            g.FillRectangle(br, cx + gap / 2f, cy - bh / 2f, bw, bh);
                        }
                        else
                        {
                            var tri = new[] {
                                new PointF(cx - sz * 0.34f, cy - sz * 0.48f),
                                new PointF(cx + sz * 0.48f, cy),
                                new PointF(cx - sz * 0.34f, cy + sz * 0.48f)
                            };
                            g.FillPolygon(br, tri);
                        }
                    }
                    else if (icon == TransportIcon.Stop)
                    {
                        float b = sz * 0.78f;
                        g.FillRectangle(br, cx - b / 2f, cy - b / 2f, b, b);
                    }
                    else if (icon == TransportIcon.Prev)
                    {
                        float barW = Math.Max(2f, sz * 0.18f);
                        float h = sz * 0.86f;
                        g.FillRectangle(br, cx - sz * 0.45f, cy - h / 2f, barW, h);
                        var tri = new[] {
                            new PointF(cx + sz * 0.44f, cy - h / 2f),
                            new PointF(cx - sz * 0.24f, cy),
                            new PointF(cx + sz * 0.44f, cy + h / 2f)
                        };
                        g.FillPolygon(br, tri);
                    }
                    else if (icon == TransportIcon.Next)
                    {
                        float barW = Math.Max(2f, sz * 0.18f);
                        float h = sz * 0.86f;
                        g.FillRectangle(br, cx + sz * 0.45f - barW, cy - h / 2f, barW, h);
                        var tri = new[] {
                            new PointF(cx - sz * 0.44f, cy - h / 2f),
                            new PointF(cx + sz * 0.24f, cy),
                            new PointF(cx - sz * 0.44f, cy + h / 2f)
                        };
                        g.FillPolygon(br, tri);
                    }
                    else if (icon == TransportIcon.Shuffle)
                    {
                        float w = sz * 0.48f, h = sz * 0.34f;
                        g.DrawLine(pen, cx - w, cy - h, cx + w, cy + h);
                        g.DrawLine(pen, cx - w, cy + h, cx + w, cy - h);
                        g.DrawLine(pen, cx + w - sz * 0.22f, cy - h, cx + w, cy - h);
                        g.DrawLine(pen, cx + w, cy - h, cx + w, cy - h + sz * 0.22f);
                        g.DrawLine(pen, cx + w - sz * 0.22f, cy + h, cx + w, cy + h);
                        g.DrawLine(pen, cx + w, cy + h, cx + w, cy + h - sz * 0.22f);
                    }
                    else if (icon == TransportIcon.Repeat)
                    {
                        float w = sz * 0.46f, h = sz * 0.34f;
                        g.DrawArc(pen, cx - w, cy - h, w * 2f, h * 2f, 200f, 140f);
                        g.DrawArc(pen, cx - w, cy - h, w * 2f, h * 2f, 20f, 140f);
                        if (repeatState == 2)
                        {
                            using (var f1 = AurallisTheme.MonoFont(6.5f, FontStyle.Bold))
                                TextRenderer.DrawText(g, "1", f1, new Rectangle(0, 0, Width, Height), fg,
                                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                        }
                    }
                }
            }
        }

        // Virtualized high-DPI cover-art album tile grid (Qobuz / Roon style)
        private sealed class AlbumTileGrid : Control
        {
            private readonly VScrollBar vscroll = new VScrollBar();
            private List<AlbumGroup> albums = new List<AlbumGroup>();
            private int hoveredIdx = -1;
            private int hoveredMenuIdx = -1;
            private float dpiScale = 1f;
            private int scrollY;
            private int cols = 5;
            private int tileW = 156;
            private int tileH = 198;
            private int gap = 14;
            private int pad = 10;

            internal event Action<AlbumGroup> AlbumClicked;
            internal event Action<AlbumGroup> AlbumDoubleClicked;
            internal event Action<AlbumGroup, Point> AlbumMenuRequested;

            internal AlbumTileGrid()
            {
                DoubleBuffered = true;
                BackColor = AurallisTheme.BgOled;
                Cursor = Cursors.Default;
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
                vscroll.Dock = DockStyle.Right;
                vscroll.SmallChange = 40;
                vscroll.LargeChange = 200;
                vscroll.ValueChanged += (s, e) => { scrollY = vscroll.Value; Invalidate(); };
                Controls.Add(vscroll);
            }

            internal void SetAlbums(List<AlbumGroup> list, bool resetScroll)
            {
                albums = list ?? new List<AlbumGroup>();
                hoveredIdx = -1;
                hoveredMenuIdx = -1;
                if (resetScroll) scrollY = 0;
                RecalcLayout();
                Invalidate();
            }

            private void RecalcLayout()
            {
                if (ClientSize.Width <= 0 || ClientSize.Height <= 0) return;
                float sc = 1f;
                try { using (var g = CreateGraphics()) sc = AurallisTheme.DpiScale(g); } catch { }
                dpiScale = sc;
                pad = AurallisTheme.S(10f, sc);
                gap = AurallisTheme.S(12f, sc);
                int sbW = vscroll.Visible ? vscroll.Width : SystemInformation.VerticalScrollBarWidth;
                int availW = Math.Max(120, ClientSize.Width - sbW - pad * 2);
                int targetW = AurallisTheme.S(142f, sc);
                cols = Math.Max(2, Math.Min(8, (availW + gap) / (targetW + gap)));
                tileW = Math.Max(AurallisTheme.S(100f, sc), (availW - gap * (cols - 1)) / cols);
                int captionH = AurallisTheme.S(42f, sc);
                tileH = tileW + captionH;

                int rows = albums.Count > 0 ? ((albums.Count + cols - 1) / cols) : 0;
                int totalH = rows > 0 ? (pad * 2 + rows * tileH + (rows - 1) * gap) : 0;
                int maxScroll = Math.Max(0, totalH - ClientSize.Height);
                vscroll.Visible = maxScroll > 0;
                if (maxScroll > 0)
                {
                    vscroll.Minimum = 0;
                    vscroll.LargeChange = Math.Max(20, ClientSize.Height / 2);
                    vscroll.Maximum = maxScroll + vscroll.LargeChange - 1;
                    if (scrollY > maxScroll) scrollY = maxScroll;
                    if (vscroll.Value != scrollY) vscroll.Value = scrollY;
                }
                else
                {
                    scrollY = 0;
                }
            }

            private Rectangle MenuRectForIndex(int idx, float sc)
            {
                int r = idx / cols;
                int c = idx % cols;
                int x = pad + c * (tileW + gap);
                int y = pad + r * (tileH + gap) - scrollY;
                int mw = AurallisTheme.S(22f, sc);
                int mh = AurallisTheme.S(24f, sc);
                int ins = AurallisTheme.S(5f, sc);
                return new Rectangle(x + tileW - mw - ins, y + ins, mw, mh);
            }

            protected override void OnResize(EventArgs e)
            {
                base.OnResize(e);
                RecalcLayout();
            }

            protected override void OnMouseWheel(MouseEventArgs e)
            {
                base.OnMouseWheel(e);
                if (!vscroll.Visible) return;
                int maxVal = Math.Max(0, vscroll.Maximum - vscroll.LargeChange + 1);
                int next = Math.Max(0, Math.Min(maxVal, scrollY - (e.Delta / 120) * 72));
                scrollY = next;
                vscroll.Value = next;
                Invalidate();
            }

            private int HitTest(Point pt)
            {
                int x = pt.X - pad;
                int y = pt.Y + scrollY - pad;
                if (x < 0 || y < 0) return -1;
                int pitchX = tileW + gap;
                int pitchY = tileH + gap;
                int c = x / pitchX;
                int r = y / pitchY;
                if (c < 0 || c >= cols) return -1;
                if ((x % pitchX) > tileW || (y % pitchY) > tileH) return -1;
                int idx = r * cols + c;
                return (idx >= 0 && idx < albums.Count) ? idx : -1;
            }

            protected override void OnMouseMove(MouseEventArgs e)
            {
                base.OnMouseMove(e);
                int idx = HitTest(e.Location);
                int mIdx = (idx >= 0 && MenuRectForIndex(idx, dpiScale).Contains(e.Location)) ? idx : -1;
                if (idx != hoveredIdx || mIdx != hoveredMenuIdx)
                {
                    hoveredIdx = idx;
                    hoveredMenuIdx = mIdx;
                    Cursor = idx >= 0 ? Cursors.Hand : Cursors.Default;
                    Invalidate();
                }
            }

            protected override void OnMouseLeave(EventArgs e)
            {
                base.OnMouseLeave(e);
                if (hoveredIdx != -1 || hoveredMenuIdx != -1)
                {
                    hoveredIdx = -1;
                    hoveredMenuIdx = -1;
                    Cursor = Cursors.Default;
                    Invalidate();
                }
            }

            protected override void OnMouseClick(MouseEventArgs e)
            {
                base.OnMouseClick(e);
                Focus();
                int idx = HitTest(e.Location);
                if (idx < 0 || idx >= albums.Count) return;

                if (e.Button == MouseButtons.Right)
                {
                    var hm = AlbumMenuRequested;
                    if (hm != null) hm(albums[idx], PointToScreen(e.Location));
                    return;
                }
                if (e.Button != MouseButtons.Left) return;

                var mr = MenuRectForIndex(idx, dpiScale);
                if (mr.Contains(e.Location))
                {
                    var hm = AlbumMenuRequested;
                    if (hm != null) hm(albums[idx], PointToScreen(new Point(mr.Right, mr.Bottom + 2)));
                    return;
                }

                var h = AlbumClicked;
                if (h != null) h(albums[idx]);
            }

            protected override void OnMouseDoubleClick(MouseEventArgs e)
            {
                base.OnMouseDoubleClick(e);
                if (e.Button != MouseButtons.Left) return;
                int idx = HitTest(e.Location);
                if (idx >= 0 && idx < albums.Count)
                {
                    if (MenuRectForIndex(idx, dpiScale).Contains(e.Location)) return;
                    var h = AlbumDoubleClicked;
                    if (h != null) h(albums[idx]);
                }
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
                float sc = AurallisTheme.DpiScale(g);
                dpiScale = sc;
                g.Clear(AurallisTheme.BgOled);

                using (var border = new Pen(AurallisTheme.BorderSubtle, 1f))
                    g.DrawRectangle(border, 0, 0, Width - 1, Height - 1);

                if (albums.Count == 0)
                {
                    using (var f = AurallisTheme.UiFont(9.0f))
                        TextRenderer.DrawText(g, L10n.T("フォルダまたはプレイリストを選択して下さい", "Select a folder or playlist"),
                            f, ClientRectangle, AurallisTheme.TextMuted,
                            TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                    return;
                }

                int pitchX = tileW + gap;
                int pitchY = tileH + gap;
                int firstRow = Math.Max(0, (scrollY - pad) / Math.Max(1, pitchY));
                int lastRow = (scrollY + ClientSize.Height) / Math.Max(1, pitchY) + 1;
                int startIdx = firstRow * cols;
                int endIdx = Math.Min(albums.Count, (lastRow + 1) * cols);

                using (var titleFont = AurallisTheme.UiBoldFont(8.4f))
                using (var artistFont = AurallisTheme.UiFont(7.6f))
                using (var hiResFont = AurallisTheme.DisplayFont(6.2f, FontStyle.Bold))
                {
                    int titleH = AurallisTheme.LineHeight(g, titleFont);
                    int artistH = AurallisTheme.LineHeight(g, artistFont);
                    int badgeW = Math.Max(AurallisTheme.S(34f, sc),
                        TextRenderer.MeasureText(g, "Hi-Res", hiResFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(8f, sc));
                    int badgeH = AurallisTheme.S(19f, sc);

                    for (int i = startIdx; i < endIdx; i++)
                    {
                        var ag = albums[i];
                        int r = i / cols;
                        int c = i % cols;
                        int x = pad + c * pitchX;
                        int y = pad + r * pitchY - scrollY;
                        bool hov = (i == hoveredIdx);

                        // Square jacket art
                        var artRect = new RectangleF(x, y, tileW, tileW);
                        using (var path = AurallisTheme.RoundedRect(artRect, 7f * sc))
                        {
                            var st = g.Save();
                            g.SetClip(path);
                            if (ag.Thumb != null)
                            {
                                float scale = Math.Max((float)tileW / ag.Thumb.Width, (float)tileW / ag.Thumb.Height);
                                float dw = ag.Thumb.Width * scale;
                                float dh = ag.Thumb.Height * scale;
                                g.DrawImage(ag.Thumb, x + (tileW - dw) / 2f, y + (tileW - dh) / 2f, dw, dh);
                            }
                            else
                            {
                                using (var bg = new LinearGradientBrush(artRect, Color.FromArgb(24, 30, 44), Color.FromArgb(12, 16, 24), 45f))
                                    g.FillRectangle(bg, artRect);
                                float cx = x + tileW / 2f, cy = y + tileW / 2f;
                                float rad = tileW * 0.28f;
                                using (var dp = new Pen(Color.FromArgb(80, AurallisTheme.Gold), Math.Max(1.2f, 1.4f * sc)))
                                    g.DrawEllipse(dp, cx - rad, cy - rad, rad * 2f, rad * 2f);
                                using (var db = new SolidBrush(Color.FromArgb(120, AurallisTheme.Gold)))
                                    g.FillEllipse(db, cx - rad * 0.18f, cy - rad * 0.18f, rad * 0.36f, rad * 0.36f);
                            }
                            if (hov)
                            {
                                using (var ov = new SolidBrush(Color.FromArgb(26, 234, 204, 144)))
                                    g.FillRectangle(ov, artRect);
                            }
                            g.Restore(st);

                            using (var pen = new Pen(hov ? AurallisTheme.GoldBright : AurallisTheme.BorderSubtle, hov ? 1.6f : 1f))
                                g.DrawPath(pen, path);
                        }

                        // Compact ⋮ menu badge on top-right corner of jacket
                        DrawKebabDots(g, MenuRectForIndex(i, sc), i == hoveredMenuIdx, true, sc);

                        // Caption below jacket + optional Hi-Res gold badge (Qobuz-style)
                        int capY = y + tileW + AurallisTheme.S(5f, sc);
                        int textW = ag.IsHiRes ? Math.Max(30, tileW - badgeW - AurallisTheme.S(4f, sc)) : tileW;
                        TextRenderer.DrawText(g, ag.Album, titleFont, new Rectangle(x, capY, textW, titleH + 2),
                            hov ? AurallisTheme.GoldBright : AurallisTheme.TextPrimary,
                            TextFormatFlags.Left | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
                        TextRenderer.DrawText(g, ag.Artist, artistFont, new Rectangle(x, capY + titleH + AurallisTheme.S(2f, sc), textW, artistH + 2),
                            AurallisTheme.TextMuted,
                            TextFormatFlags.Left | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);

                        if (ag.IsHiRes)
                        {
                            int bx = x + tileW - badgeW;
                            int by = capY + AurallisTheme.S(2f, sc);
                            var br = new RectangleF(bx, by, badgeW, badgeH);
                            using (var bp = AurallisTheme.RoundedRect(br, 3f * sc))
                            using (var bfill = new SolidBrush(Color.FromArgb(46, 38, 16)))
                            using (var bpen = new Pen(AurallisTheme.Gold, 1f))
                            {
                                g.FillPath(bfill, bp);
                                g.DrawPath(bpen, bp);
                            }
                            TextRenderer.DrawText(g, "Hi-Res", hiResFont, new Rectangle(bx, by, badgeW, badgeH),
                                AurallisTheme.GoldBright, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                        }
                    }
                }
            }
        }

        // Qobuz-style playlist track list (with small left jacket thumbs); ＝ drag-to-reorder handle is ONLY enabled in EditMode
        private sealed class PlaylistTrackEditor : Control
        {
            private readonly VScrollBar vscroll = new VScrollBar();
            private readonly System.Windows.Forms.Timer autoScrollTimer = new System.Windows.Forms.Timer { Interval = 40 };
            private List<PlayerTrack> tracks = new List<PlayerTrack>();
            private Func<PlayerTrack> getCurrentTrack;
            private Func<PlayerTrack, Bitmap> getTrackThumb;
            private bool editMode;
            private int scrollY;
            private int headerH = 24;
            private int rowH = 48;
            private float dpiScale = 1f;

            private int selectedIdx = -1;
            private int hoveredIdx = -1;
            private int hoveredMenuIdx = -1;
            private int hoveredGripIdx = -1;

            private bool dragging;
            private int dragSourceIdx = -1;
            private int dragInsertIdx = -1;
            private int dragLastY;

            internal event Action<int> TrackDoubleClicked;
            internal event Action<int, Point> TrackMenuRequested;
            internal event Action<int, int> TrackReordered;

            internal PlaylistTrackEditor(Func<PlayerTrack> currentTrackGetter, Func<PlayerTrack, Bitmap> thumbGetter)
            {
                getCurrentTrack = currentTrackGetter;
                getTrackThumb = thumbGetter;
                DoubleBuffered = true;
                BackColor = AurallisTheme.BgOled;
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
                vscroll.Dock = DockStyle.Right;
                vscroll.SmallChange = 48;
                vscroll.LargeChange = 240;
                vscroll.ValueChanged += (s, e) => { scrollY = vscroll.Value; Invalidate(); };
                Controls.Add(vscroll);

                autoScrollTimer.Tick += (s, e) => {
                    if (!dragging || !vscroll.Visible) { autoScrollTimer.Stop(); return; }
                    int topEdge = headerH + AurallisTheme.S(24f, dpiScale);
                    int botEdge = ClientSize.Height - AurallisTheme.S(24f, dpiScale);
                    int delta = 0;
                    if (dragLastY < topEdge) delta = -AurallisTheme.S(14f, dpiScale);
                    else if (dragLastY > botEdge) delta = AurallisTheme.S(14f, dpiScale);
                    if (delta != 0)
                    {
                        int maxVal = Math.Max(0, vscroll.Maximum - vscroll.LargeChange + 1);
                        int next = Math.Max(0, Math.Min(maxVal, scrollY + delta));
                        if (next != scrollY)
                        {
                            scrollY = next;
                            vscroll.Value = next;
                            UpdateDragInsert(dragLastY);
                            Invalidate();
                        }
                    }
                };
            }

            internal bool EditMode
            {
                get { return editMode; }
                set
                {
                    if (editMode == value) return;
                    editMode = value;
                    if (!editMode && dragging)
                    {
                        dragging = false;
                        Capture = false;
                        autoScrollTimer.Stop();
                        dragSourceIdx = -1;
                        dragInsertIdx = -1;
                        Cursor = Cursors.Default;
                    }
                    hoveredGripIdx = -1;
                    Invalidate();
                }
            }

            protected override void Dispose(bool disposing)
            {
                if (disposing) autoScrollTimer.Dispose();
                base.Dispose(disposing);
            }

            internal void SetTracks(List<PlayerTrack> list, int selectIndex)
            {
                tracks = list ?? new List<PlayerTrack>();
                dragging = false;
                dragSourceIdx = -1;
                dragInsertIdx = -1;
                autoScrollTimer.Stop();
                selectedIdx = (selectIndex >= 0 && selectIndex < tracks.Count) ? selectIndex : (tracks.Count > 0 ? 0 : -1);
                hoveredIdx = -1;
                hoveredMenuIdx = -1;
                hoveredGripIdx = -1;
                RecalcScroll();
                Invalidate();
            }

            private int ContentWidth()
            {
                return Math.Max(80, ClientSize.Width - (vscroll.Visible ? vscroll.Width : 0));
            }

            private void RecalcScroll()
            {
                if (ClientSize.Width <= 0 || ClientSize.Height <= 0) return;
                float sc = 1f;
                try { using (var g = CreateGraphics()) sc = AurallisTheme.DpiScale(g); } catch { }
                dpiScale = sc;
                headerH = AurallisTheme.S(24f, sc);
                rowH = AurallisTheme.S(48f, sc);
                int viewH = Math.Max(rowH, ClientSize.Height - headerH);
                int totalH = tracks.Count * rowH;
                int maxScroll = Math.Max(0, totalH - viewH);
                vscroll.Visible = maxScroll > 0;
                if (maxScroll > 0)
                {
                    vscroll.Minimum = 0;
                    vscroll.SmallChange = rowH;
                    vscroll.LargeChange = Math.Max(rowH, viewH - rowH);
                    vscroll.Maximum = maxScroll + vscroll.LargeChange - 1;
                    if (scrollY > maxScroll) scrollY = maxScroll;
                    if (vscroll.Value != scrollY) vscroll.Value = scrollY;
                }
                else
                {
                    scrollY = 0;
                }
            }

            private Rectangle GripRectForRow(int idx)
            {
                if (!editMode) return Rectangle.Empty;
                int cw = ContentWidth();
                int gw = AurallisTheme.S(28f, dpiScale);
                int padR = AurallisTheme.S(6f, dpiScale);
                int y = headerH + idx * rowH - scrollY;
                return new Rectangle(cw - padR - gw, y + 3, gw, rowH - 6);
            }

            private Rectangle MenuRectForRow(int idx)
            {
                int cw = ContentWidth();
                int mw = AurallisTheme.S(24f, dpiScale);
                int padR = AurallisTheme.S(6f, dpiScale);
                int y = headerH + idx * rowH - scrollY;
                if (editMode)
                {
                    var gr = GripRectForRow(idx);
                    int gap = AurallisTheme.S(4f, dpiScale);
                    return new Rectangle(gr.Left - gap - mw, y + 3, mw, rowH - 6);
                }
                return new Rectangle(cw - padR - mw, y + 3, mw, rowH - 6);
            }

            private int HitRow(int y)
            {
                if (y < headerH || rowH <= 0) return -1;
                int idx = (y - headerH + scrollY) / rowH;
                return (idx >= 0 && idx < tracks.Count) ? idx : -1;
            }

            private void UpdateDragInsert(int y)
            {
                int ins = (int)Math.Floor(((y - headerH) + scrollY + rowH * 0.5) / Math.Max(1, rowH));
                if (ins < 0) ins = 0;
                if (ins > tracks.Count) ins = tracks.Count;
                dragInsertIdx = ins;
            }

            protected override void OnResize(EventArgs e)
            {
                base.OnResize(e);
                RecalcScroll();
            }

            protected override void OnMouseWheel(MouseEventArgs e)
            {
                base.OnMouseWheel(e);
                if (!vscroll.Visible) return;
                int maxVal = Math.Max(0, vscroll.Maximum - vscroll.LargeChange + 1);
                int next = Math.Max(0, Math.Min(maxVal, scrollY - (e.Delta / 120) * rowH * 2));
                scrollY = next;
                vscroll.Value = next;
                Invalidate();
            }

            protected override void OnMouseDown(MouseEventArgs e)
            {
                base.OnMouseDown(e);
                Focus();
                int idx = HitRow(e.Y);
                if (idx < 0 || idx >= tracks.Count) return;

                selectedIdx = idx;
                if (e.Button == MouseButtons.Right)
                {
                    Invalidate();
                    var hm = TrackMenuRequested;
                    if (hm != null) hm(idx, PointToScreen(e.Location));
                    return;
                }
                if (e.Button != MouseButtons.Left) return;

                if (editMode)
                {
                    var gr = GripRectForRow(idx);
                    if (gr.Contains(e.Location))
                    {
                        dragging = true;
                        dragSourceIdx = idx;
                        dragLastY = e.Y;
                        UpdateDragInsert(e.Y);
                        Capture = true;
                        Cursor = Cursors.SizeNS;
                        autoScrollTimer.Start();
                        Invalidate();
                        return;
                    }
                }

                var mr = MenuRectForRow(idx);
                if (mr.Contains(e.Location))
                {
                    Invalidate();
                    var hm = TrackMenuRequested;
                    if (hm != null) hm(idx, PointToScreen(new Point(mr.Right, mr.Bottom + 2)));
                    return;
                }

                Invalidate();
            }

            protected override void OnMouseMove(MouseEventArgs e)
            {
                base.OnMouseMove(e);
                if (dragging)
                {
                    dragLastY = e.Y;
                    int prev = dragInsertIdx;
                    UpdateDragInsert(e.Y);
                    if (dragInsertIdx != prev) Invalidate();
                    return;
                }

                int idx = HitRow(e.Y);
                int mIdx = (idx >= 0 && MenuRectForRow(idx).Contains(e.Location)) ? idx : -1;
                int gIdx = (editMode && idx >= 0 && GripRectForRow(idx).Contains(e.Location)) ? idx : -1;
                if (idx != hoveredIdx || mIdx != hoveredMenuIdx || gIdx != hoveredGripIdx)
                {
                    hoveredIdx = idx;
                    hoveredMenuIdx = mIdx;
                    hoveredGripIdx = gIdx;
                    Cursor = gIdx >= 0 ? Cursors.SizeNS : (mIdx >= 0 ? Cursors.Hand : Cursors.Default);
                    Invalidate();
                }
            }

            protected override void OnMouseUp(MouseEventArgs e)
            {
                base.OnMouseUp(e);
                if (!dragging) return;
                dragging = false;
                Capture = false;
                autoScrollTimer.Stop();
                Cursor = Cursors.Default;

                int src = dragSourceIdx;
                int ins = dragInsertIdx;
                dragSourceIdx = -1;
                dragInsertIdx = -1;

                int dst = (ins > src) ? (ins - 1) : ins;
                if (src >= 0 && src < tracks.Count && dst >= 0 && dst < tracks.Count && dst != src)
                {
                    var h = TrackReordered;
                    if (h != null) h(src, dst);
                }
                else
                {
                    Invalidate();
                }
            }

            protected override void OnMouseLeave(EventArgs e)
            {
                base.OnMouseLeave(e);
                if (!dragging && (hoveredIdx != -1 || hoveredMenuIdx != -1 || hoveredGripIdx != -1))
                {
                    hoveredIdx = -1;
                    hoveredMenuIdx = -1;
                    hoveredGripIdx = -1;
                    Cursor = Cursors.Default;
                    Invalidate();
                }
            }

            protected override void OnMouseDoubleClick(MouseEventArgs e)
            {
                base.OnMouseDoubleClick(e);
                if (e.Button != MouseButtons.Left) return;
                int idx = HitRow(e.Y);
                if (idx < 0 || idx >= tracks.Count) return;
                if ((editMode && GripRectForRow(idx).Contains(e.Location)) || MenuRectForRow(idx).Contains(e.Location)) return;
                var h = TrackDoubleClicked;
                if (h != null) h(idx);
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
                float sc = AurallisTheme.DpiScale(g);
                dpiScale = sc;
                g.Clear(AurallisTheme.BgOled);

                int cw = ContentWidth();
                using (var border = new Pen(AurallisTheme.BorderSubtle, 1f))
                    g.DrawRectangle(border, 0, 0, Width - 1, Height - 1);

                if (tracks.Count == 0)
                {
                    using (var f = AurallisTheme.UiFont(9.0f))
                        TextRenderer.DrawText(g,
                            L10n.T("プレイリストに曲がありません — フォルダ側のアルバムや曲の「⋮」から追加できます",
                                   "Playlist is empty — click \"⋮\" on any album or track in Folders to add songs"),
                            f, new Rectangle(16, 0, Math.Max(40, cw - 32), Height), AurallisTheme.TextMuted,
                            TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.WordBreak | TextFormatFlags.NoPrefix);
                    return;
                }

                // Compute Qobuz-style column coordinates once
                int padL = AurallisTheme.S(10f, sc);
                int artSz = Math.Max(26, rowH - AurallisTheme.S(12f, sc));
                int artX = padL;
                int titleX = artX + artSz + AurallisTheme.S(11f, sc);

                int rightPad = AurallisTheme.S(6f, sc);
                int gripW = editMode ? (AurallisTheme.S(28f, sc) + AurallisTheme.S(4f, sc)) : 0;
                int menuW = AurallisTheme.S(24f, sc);
                int controlsLeft = cw - rightPad - gripW - menuW;

                using (var hdrFont = AurallisTheme.UiFont(7.4f))
                using (var titleFont = AurallisTheme.UiFont(8.8f))
                using (var titleBold = AurallisTheme.UiBoldFont(8.8f))
                using (var subFont = AurallisTheme.UiFont(7.6f))
                using (var albumFont = AurallisTheme.UiFont(8.2f))
                using (var fmtFont = AurallisTheme.MonoFont(7.3f))
                using (var durFont = AurallisTheme.MonoFont(7.8f))
                {
                    int durW = Math.Max(AurallisTheme.S(46f, sc),
                        TextRenderer.MeasureText(g, "00:00", durFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(8f, sc));
                    int durX = controlsLeft - AurallisTheme.S(6f, sc) - durW;
                    int fmtW = (cw > AurallisTheme.S(520f, sc)) ? AurallisTheme.S(124f, sc) : 0;
                    int fmtX = durX - AurallisTheme.S(8f, sc) - fmtW;
                    int mainEnd = (fmtW > 0 ? fmtX : durX) - AurallisTheme.S(10f, sc);
                    int mainW = Math.Max(80, mainEnd - titleX);
                    bool showAlbumCol = (mainW > AurallisTheme.S(260f, sc));
                    int titleW = showAlbumCol ? (int)(mainW * 0.56f) : mainW;
                    int albumX = titleX + titleW + AurallisTheme.S(12f, sc);
                    int albumW = showAlbumCol ? Math.Max(40, mainEnd - albumX) : 0;

                    // Column header bar (Qobuz-style subtle table header)
                    var hdrRect = new Rectangle(1, 1, Math.Max(40, cw - 2), headerH - 1);
                    using (var hbg = new SolidBrush(Color.FromArgb(14, 19, 28)))
                        g.FillRectangle(hbg, hdrRect);
                    using (var hsep = new Pen(Color.FromArgb(32, 42, 60), 1f))
                        g.DrawLine(hsep, 1, headerH - 1, cw - 1, headerH - 1);
                    TextRenderer.DrawText(g, L10n.T("タイトル", "Title"), hdrFont,
                        new Rectangle(titleX, 1, titleW, headerH - 2), AurallisTheme.TextMuted,
                        TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                    if (showAlbumCol)
                    {
                        TextRenderer.DrawText(g, L10n.T("アルバム", "Album"), hdrFont,
                            new Rectangle(albumX, 1, albumW, headerH - 2), AurallisTheme.TextMuted,
                            TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                    }
                    if (fmtW > 0)
                    {
                        TextRenderer.DrawText(g, L10n.T("フォーマット", "Format"), hdrFont,
                            new Rectangle(fmtX, 1, fmtW, headerH - 2), AurallisTheme.TextMuted,
                            TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                    }
                    TextRenderer.DrawText(g, L10n.T("再生時間", "Time"), hdrFont,
                        new Rectangle(durX, 1, durW, headerH - 2), AurallisTheme.TextMuted,
                        TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);

                    // Clip rows cleanly below header bar
                    var clipState = g.Save();
                    g.SetClip(new Rectangle(1, headerH, Math.Max(40, cw - 2), Math.Max(1, ClientSize.Height - headerH - 1)));

                    var curTrack = getCurrentTrack != null ? getCurrentTrack() : null;
                    int viewH = Math.Max(rowH, ClientSize.Height - headerH);
                    int first = Math.Max(0, scrollY / Math.Max(1, rowH));
                    int last = Math.Min(tracks.Count - 1, (scrollY + viewH) / Math.Max(1, rowH) + 1);

                    for (int i = first; i <= last; i++)
                    {
                        var t = tracks[i];
                        int y = headerH + i * rowH - scrollY;
                        var bounds = new Rectangle(1, y, Math.Max(40, cw - 2), rowH);
                        bool cur = curTrack != null && String.Equals(curTrack.FilePath, t.FilePath, StringComparison.OrdinalIgnoreCase);
                        bool sel = (i == selectedIdx);
                        bool isDragSrc = (dragging && i == dragSourceIdx);

                        Color bgCol = isDragSrc ? Color.FromArgb(40, 34, 22)
                                    : cur ? Color.FromArgb(22, 36, 34)
                                    : sel ? Color.FromArgb(26, 34, 50)
                                    : (i == hoveredIdx ? Color.FromArgb(19, 25, 36) : AurallisTheme.BgOled);
                        using (var bg = new SolidBrush(bgCol))
                            g.FillRectangle(bg, bounds);
                        using (var sep = new Pen(Color.FromArgb(22, 29, 42)))
                            g.DrawLine(sep, bounds.Left + 8, bounds.Bottom - 1, bounds.Right - 8, bounds.Bottom - 1);

                        if (sel || cur)
                        {
                            using (var acc = new SolidBrush(cur ? AurallisTheme.Emerald : AurallisTheme.Gold))
                                g.FillRectangle(acc, bounds.Left, bounds.Top + 5, 3, bounds.Height - 10);
                        }

                        // Small rounded square cover art thumbnail on the left (Qobuz-style)
                        int ay = y + (rowH - artSz) / 2;
                        var artRectF = new RectangleF(artX, ay, artSz, artSz);
                        Bitmap thumb = getTrackThumb != null ? getTrackThumb(t) : null;
                        using (var path = AurallisTheme.RoundedRect(artRectF, 4f * sc))
                        {
                            var st = g.Save();
                            g.SetClip(path);
                            if (thumb != null)
                            {
                                float scale = Math.Max((float)artSz / thumb.Width, (float)artSz / thumb.Height);
                                float dw = thumb.Width * scale;
                                float dh = thumb.Height * scale;
                                g.DrawImage(thumb, artX + (artSz - dw) / 2f, ay + (artSz - dh) / 2f, dw, dh);
                            }
                            else
                            {
                                using (var abg = new LinearGradientBrush(artRectF, Color.FromArgb(26, 33, 48), Color.FromArgb(13, 17, 26), 45f))
                                    g.FillRectangle(abg, artRectF);
                                float cx = artX + artSz / 2f, cy = ay + artSz / 2f;
                                float rad = artSz * 0.28f;
                                using (var dp = new Pen(Color.FromArgb(85, AurallisTheme.Gold), Math.Max(1f, 1.1f * sc)))
                                    g.DrawEllipse(dp, cx - rad, cy - rad, rad * 2f, rad * 2f);
                            }
                            if (cur)
                            {
                                using (var ov = new SolidBrush(Color.FromArgb(130, 8, 16, 14)))
                                    g.FillRectangle(ov, artRectF);
                                TextRenderer.DrawText(g, "▶", titleBold, new Rectangle(artX, ay, artSz, artSz),
                                    AurallisTheme.Emerald, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                            }
                            g.Restore(st);
                            using (var apen = new Pen(cur ? AurallisTheme.Emerald : AurallisTheme.BorderSubtle, 1f))
                                g.DrawPath(apen, path);
                        }

                        // Title (top) & Artist (bottom)
                        int halfH = rowH / 2;
                        TextRenderer.DrawText(g, t.Title, (cur || sel) ? titleBold : titleFont,
                            new Rectangle(titleX, bounds.Top + AurallisTheme.S(4f, sc), titleW, halfH - AurallisTheme.S(2f, sc)),
                            cur ? AurallisTheme.Emerald : (sel ? AurallisTheme.GoldBright : AurallisTheme.TextPrimary),
                            TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
                        TextRenderer.DrawText(g, t.Artist, subFont,
                            new Rectangle(titleX, bounds.Top + halfH, titleW, rowH - halfH - AurallisTheme.S(4f, sc)),
                            AurallisTheme.TextMuted,
                            TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);

                        // Album column
                        if (showAlbumCol)
                        {
                            TextRenderer.DrawText(g, t.Album, albumFont,
                                new Rectangle(albumX, bounds.Top, albumW, bounds.Height),
                                AurallisTheme.TextSecondary,
                                TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
                        }

                        // Format column
                        if (fmtW > 0)
                        {
                            string fmtStr = t.Codec;
                            if (t.SampleRate > 0 && t.SampleRate < 1000000)
                                fmtStr += "  " + (t.SampleRate / 1000.0).ToString("0.#", CultureInfo.InvariantCulture) + "kHz";
                            if (t.BitDepth > 1)
                                fmtStr += "  " + t.BitDepth.ToString(CultureInfo.InvariantCulture) + "bit";
                            TextRenderer.DrawText(g, fmtStr, fmtFont,
                                new Rectangle(fmtX, bounds.Top, fmtW, bounds.Height),
                                Color.FromArgb(182, 146, 86),
                                TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
                        }

                        // Duration column
                        string durTxt = t.DurationSec > 0.0 ? PlayerTrack.FormatTime(t.DurationSec) : "—";
                        TextRenderer.DrawText(g, durTxt, durFont,
                            new Rectangle(durX, bounds.Top, durW, bounds.Height),
                            AurallisTheme.TextSecondary, TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);

                        // ⋮ menu button always visible; ＝ reorder grip ONLY visible in EditMode
                        var mr = MenuRectForRow(i);
                        DrawKebabDots(g, mr, !dragging && i == hoveredMenuIdx, false, sc);
                        if (editMode)
                        {
                            var gr = GripRectForRow(i);
                            DrawReorderGrip(g, gr, !dragging && i == hoveredGripIdx, isDragSrc, sc);
                        }

                        if (isDragSrc)
                        {
                            using (var dp = new Pen(AurallisTheme.Gold, 1f))
                            {
                                dp.DashStyle = DashStyle.Dot;
                                g.DrawRectangle(dp, bounds.Left + 1, bounds.Top + 1, bounds.Width - 3, bounds.Height - 3);
                            }
                        }
                    }

                    // Bright gold insertion bar while dragging a track with ＝
                    if (editMode && dragging && dragInsertIdx >= 0 && dragInsertIdx <= tracks.Count)
                    {
                        int iy = headerH + dragInsertIdx * rowH - scrollY;
                        if (iy < headerH + 2) iy = headerH + 2;
                        if (iy > ClientSize.Height - 3) iy = ClientSize.Height - 3;
                        using (var pen = new Pen(AurallisTheme.GoldBright, Math.Max(2f, 2.2f * sc)))
                            g.DrawLine(pen, 8, iy, cw - 8, iy);
                        float dotR = Math.Max(3.2f, 3.6f * sc);
                        using (var br = new SolidBrush(AurallisTheme.GoldBright))
                        {
                            g.FillEllipse(br, 6 - dotR * 0.5f, iy - dotR, dotR * 2f, dotR * 2f);
                            g.FillEllipse(br, cw - 6 - dotR * 1.5f, iy - dotR, dotR * 2f, dotR * 2f);
                        }
                    }

                    g.Restore(clipState);
                }
            }
        }

        private sealed class AlbumGroup
        {
            internal string Album = "";
            internal string Artist = "";
            internal bool IsHiRes;
            internal List<PlayerTrack> Tracks = new List<PlayerTrack>();
            internal Bitmap Thumb;
        }

        private sealed class ArtistGroup
        {
            internal string Artist = "";
            internal int AlbumCount;
            internal List<PlayerTrack> Tracks = new List<PlayerTrack>();
        }

        private sealed class GroupedRow
        {
            internal bool IsHeader;
            internal AlbumGroup Album;
            internal PlayerTrack Track;
            internal int TrackIndexInFlat;
        }

        // ---- Dependencies & Callbacks ----
        private readonly Func<double> getVolumeDb;
        private readonly Func<bool> getMuted;
        private readonly Func<bool> getUnlimitedTracks;
        private readonly Action<double> onVolumeChanged;
        private readonly Action onMuteToggled;
        private readonly Action<string> onPlayFile;
        private readonly Action onPause;
        private readonly Action onResume;
        private readonly Action<double> onSeek;
        private readonly Action onStopPlayback;
        private readonly Action onStopExternalDriver;

        // ---- Data state ----
        private readonly PlayerLibraryData library;
        private readonly List<PlayerTrack> sourceTracks = new List<PlayerTrack>();
        private readonly List<AlbumGroup> albumGroups = new List<AlbumGroup>();
        private readonly List<ArtistGroup> artistGroups = new List<ArtistGroup>();
        private readonly List<GroupedRow> groupedRows = new List<GroupedRow>();
        private readonly List<PlayerTrack> groupedFlatTracks = new List<PlayerTrack>();
        private readonly List<PlayerTrack> detailTracks = new List<PlayerTrack>();
        private readonly List<PlayerTrack> playQueue = new List<PlayerTrack>();
        private readonly Random rng = new Random();
        private CancellationTokenSource scanCts;
        private CancellationTokenSource thumbCts;
        private string lastScannedFolder = "";
        private bool lastScanTruncated;
        private bool lastAppliedUnlimited;

        private AlbumGroup selectedDetailAlbum;
        private int playQueueIndex = -1;
        private PlayerTrack currentTrack;
        private bool isPlaying;
        private bool isPaused;
        private bool externalDriverLocked;
        private bool syncingVol;
        private string liveOutputSummary = "";
        private string liveSpeedSummary = "";

        // ---- External-driver lock notice banner ----
        private TableLayoutPanel outerLayout;
        private Panel driverLockBanner;
        private readonly Label driverLockLabel = new Label();
        private readonly DarkButton stopDriverBannerBtn = new DarkButton("PlayerStopDriver", "", false);

        // ---- Left pane controls (30% width) ----
        private readonly SegmentedTabButton leftFolderTab = new SegmentedTabButton("PlayerFolderTab");
        private readonly SegmentedTabButton leftPlaylistTab = new SegmentedTabButton("PlayerPlaylistTab");
        private Panel leftFolderPane;
        private Panel leftPlaylistPane;
        private readonly DarkButton addFolderBtn = new DarkButton("PlayerAddFolder", "", false);
        private readonly DarkButton removeFolderBtn = new DarkButton("PlayerRemFolder", "", false);
        private readonly DarkButton refreshFolderBtn = new DarkButton("PlayerRefreshFolder", "", false);
        private readonly TreeView folderTree = new TreeView();

        private readonly DarkButton newPlaylistBtn = new DarkButton("PlayerNewPl", "", false);
        private readonly DarkButton loadM3uBtn = new DarkButton("PlayerLoadM3u", "", false);
        private readonly DarkButton saveM3uBtn = new DarkButton("PlayerSaveM3u", "", false);
        private readonly DarkButton delPlaylistBtn = new DarkButton("PlayerDelPl", "", false);
        private readonly ListBox playlistList = new ListBox();

        // ---- Right TOP Hardware Deck (Now Playing + Spectrum + FP64 Rotary Volume Knob) ----
        private DarkCard nowPlayingCard;
        private readonly JacketArtBox jacketBox = new JacketArtBox();
        private readonly Label npTitleLabel = new Label();
        private readonly Label npArtistAlbumLabel = new Label();
        private readonly Label npFormatLabel = new Label();
        private readonly Label npStatusLabel = new Label();
        private readonly Label timeElapsedLabel = new Label();
        private readonly Label timeTotalLabel = new Label();
        private readonly DarkSeekBar seekBar = new DarkSeekBar();
        private readonly TransportBtn shuffleBtn = new TransportBtn("PlayerShuffle", TransportIcon.Shuffle);
        private readonly TransportBtn prevBtn = new TransportBtn("PlayerPrev", TransportIcon.Prev);
        private readonly TransportBtn playPauseBtn = new TransportBtn("PlayerPlayPause", TransportIcon.PlayPause, true);
        private readonly TransportBtn stopBtn = new TransportBtn("PlayerStop", TransportIcon.Stop);
        private readonly TransportBtn nextBtn = new TransportBtn("PlayerNext", TransportIcon.Next);
        private readonly TransportBtn repeatBtn = new TransportBtn("PlayerRepeat", TransportIcon.Repeat);

        internal readonly SpectrumAnalyzerPanel SpectrumDisplay = new SpectrumAnalyzerPanel();
        private DarkCard volCard;
        private readonly MiniRotaryDial volKnob;
        private readonly Label volReadout = new Label();
        private readonly DarkButton volMuteBtn = new DarkButton("PlayerMute", "", false);

        // ---- Right BOTTOM Library Browser (Album Grid / Album Detail / TuneBrowser Grouped Tracks / Artists / Playlist Editor) ----
        private readonly SegmentedTabButton viewAlbumTab = new SegmentedTabButton("PlayerViewAlbum");
        private readonly SegmentedTabButton viewTrackTab = new SegmentedTabButton("PlayerViewTrack");
        private readonly SegmentedTabButton viewArtistTab = new SegmentedTabButton("PlayerViewArtist");
        private readonly Label playlistTitleLabel = new Label();
        private readonly SegmentedTabButton playlistModeBadge = new SegmentedTabButton("PlayerPlaylistMode");
        private readonly Label playlistHintLabel = new Label();
        private readonly DarkButton finishPlaylistEditBtn = new DarkButton("PlayerFinishEdit", "", true);
        private readonly DarkButton backToAlbumsBtn = new DarkButton("PlayerBackAlbums", "", false);
        private readonly Label sourceInfoLabel = new Label();
        private readonly DarkButton playAllBtn = new DarkButton("PlayerPlayAll", "", false);

        private Panel browseContentHost;
        // 1) Album cover tile grid
        private readonly AlbumTileGrid albumTileGrid = new AlbumTileGrid();
        // 2) Album detail panel (Large Jacket left + Track list right)
        private TableLayoutPanel albumDetailPanel;
        private readonly JacketArtBox detailJacketBox = new JacketArtBox(AurallisTheme.BgOled);
        private readonly Label detailAlbumTitle = new Label();
        private readonly Label detailAlbumArtist = new Label();
        private readonly Label detailAlbumMeta = new Label();
        private readonly DarkButton detailPlayAlbumBtn = new DarkButton("DetailPlayAlbum", "", true);
        private readonly KebabIconButton detailAlbumMenuBtn = new KebabIconButton("DetailAlbumMenu");
        private readonly ListBox detailTrackList = new ListBox();
        // 3) Grouped track / Artist split view (TuneBrowser-style)
        private TableLayoutPanel groupedViewSplit;
        private readonly ListBox artistList = new ListBox();
        private readonly ListBox groupedTrackList = new ListBox();
        // 4) Qobuz-style Playlist Track List (opt-in EditMode enables ＝ drag-to-reorder handle)
        private readonly PlaylistTrackEditor playlistEditor;
        private readonly List<PlayerTrack> playlistEditorTracks = new List<PlayerTrack>();
        private readonly Dictionary<string, Bitmap> playlistThumbCache = new Dictionary<string, Bitmap>(StringComparer.OrdinalIgnoreCase);
        private int playlistThumbGen;
        private PlayerPlaylist activePlaylist;
        private bool playlistEditMode;

        private readonly ContextMenuStrip popupMenu = new ContextMenuStrip();
        private readonly System.Windows.Forms.Timer toastTimer = new System.Windows.Forms.Timer { Interval = 2600 };
        private string lastSourceName = "";
        private string sourceInfoBaseText = "";
        private int playlistHoverMenuIdx = -1;
        private int detailHoverMenuIdx = -1;
        private int groupedHoverMenuIdx = -1;
        private bool suppressingPlaylistSelect;
        private Action layoutViewHeaderAction;

        internal PlayerPanel(
            Func<double> getVolumeDb,
            Func<bool> getMuted,
            Func<bool> getUnlimitedTracks,
            Action<double> onVolumeChanged,
            Action onMuteToggled,
            Action<string> onPlayFile,
            Action onPause,
            Action onResume,
            Action<double> onSeek,
            Action onStopPlayback,
            Action onStopExternalDriver)
        {
            this.getVolumeDb = getVolumeDb;
            this.getMuted = getMuted;
            this.getUnlimitedTracks = getUnlimitedTracks;
            this.lastAppliedUnlimited = IsUnlimitedTracks();
            this.onVolumeChanged = onVolumeChanged;
            this.onMuteToggled = onMuteToggled;
            this.onPlayFile = onPlayFile;
            this.onPause = onPause;
            this.onResume = onResume;
            this.onSeek = onSeek;
            this.onStopPlayback = onStopPlayback;
            this.onStopExternalDriver = onStopExternalDriver;

            library = PlayerLibraryStore.Read();

            volKnob = new MiniRotaryDial("PlayerVolKnob", -99.0, 0.0, -3.0, 0.1, false, false, false, v => "");
            volKnob.AccentColor = AurallisTheme.Gold;
            volKnob.ActiveAccent = true;
            volKnob.WheelStep = 0.5;
            volKnob.ShiftWheelStep = 0.1;

            playlistEditor = new PlaylistTrackEditor(() => currentTrack, GetPlaylistTrackThumb);
            popupMenu.Renderer = new DarkMenuRenderer();
            popupMenu.BackColor = Color.FromArgb(20, 26, 38);
            popupMenu.ForeColor = AurallisTheme.TextPrimary;
            popupMenu.Font = AurallisTheme.UiFont(8.8f);
            popupMenu.ShowImageMargin = false;
            toastTimer.Tick += (s, e) => {
                toastTimer.Stop();
                sourceInfoLabel.ForeColor = AurallisTheme.TextMuted;
                sourceInfoLabel.Text = sourceInfoBaseText;
            };

            Dock = DockStyle.Fill;
            BackColor = AurallisTheme.BgChassis;
            Padding = new Padding(18, 10, 18, 10);
            AllowDrop = true;

            Compose();
            ApplyLanguage();
            Bind();
            PopulateFolderTree();
            PopulatePlaylistList();
            SwitchLeftTab(library.LeftTab);
            SwitchViewMode(library.ViewMode);
            SyncVolumeFromHost();

            string initial = !String.IsNullOrWhiteSpace(library.LastFolder) && Directory.Exists(library.LastFolder)
                ? library.LastFolder
                : (library.RootFolders.Count > 0 && Directory.Exists(library.RootFolders[0]) ? library.RootFolders[0] : "");
            if (!String.IsNullOrEmpty(initial) && library.LeftTab == 0)
                ScanFolderAsync(initial);
            else if (library.LeftTab == 1 && library.Playlists.Count > 0)
            {
                playlistList.SelectedIndex = 0;
                LoadPlaylistTracks(library.Playlists[0]);
            }
        }

        private void Compose()
        {
            outerLayout = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 2,
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgChassis,
                Margin = Padding.Empty
            };
            outerLayout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            outerLayout.RowStyles.Add(new RowStyle(SizeType.Absolute, 0f)); // Optional external driver lock banner
            outerLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            driverLockBanner = new Panel {
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgChassis,
                Margin = new Padding(0, 0, 0, 8),
                Visible = false
            };
            driverLockBanner.Paint += (s, e) => {
                var g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                float sc = AurallisTheme.DpiScale(g);
                var rect = new RectangleF(0.5f, 0.5f, driverLockBanner.Width - 1.5f, driverLockBanner.Height - 1.5f);
                using (var path = AurallisTheme.RoundedRect(rect, 8f * sc))
                using (var bg = new SolidBrush(AurallisTheme.AmberBg))
                using (var pen = new Pen(AurallisTheme.AmberBorder, 1.1f))
                {
                    g.FillPath(bg, path);
                    g.DrawPath(pen, path);
                }
                float dot = 7f * sc;
                using (var db = new SolidBrush(AurallisTheme.Amber))
                    g.FillEllipse(db, 12f * sc, (driverLockBanner.Height - dot) / 2f, dot, dot);
            };
            driverLockLabel.ForeColor = AurallisTheme.Amber;
            driverLockLabel.Font = AurallisTheme.UiBoldFont(8.8f);
            driverLockLabel.BackColor = Color.Transparent;
            driverLockLabel.TextAlign = ContentAlignment.MiddleLeft;
            driverLockLabel.AutoEllipsis = true;
            stopDriverBannerBtn.Font = AurallisTheme.UiBoldFont(8.2f);
            stopDriverBannerBtn.IsAlert = true;
            driverLockBanner.Controls.Add(driverLockLabel);
            driverLockBanner.Controls.Add(stopDriverBannerBtn);
            Action layoutBanner = () => {
                if (driverLockBanner.ClientSize.Width <= 0) return;
                using (var g = driverLockBanner.CreateGraphics())
                {
                    float sc = AurallisTheme.DpiScale(g);
                    int h = driverLockBanner.ClientSize.Height;
                    int bw = Math.Max(AurallisTheme.S(116f, sc),
                        TextRenderer.MeasureText(g, stopDriverBannerBtn.Text ?? "", stopDriverBannerBtn.Font, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(24f, sc));
                    int bh = Math.Min(h - AurallisTheme.S(8f, sc), AurallisTheme.S(26f, sc));
                    int bx = driverLockBanner.ClientSize.Width - bw - AurallisTheme.S(10f, sc);
                    stopDriverBannerBtn.SetBounds(bx, Math.Max(2, (h - bh) / 2), bw, bh);
                    int lx = AurallisTheme.S(26f, sc);
                    driverLockLabel.SetBounds(lx, 0, Math.Max(40, bx - lx - AurallisTheme.S(10f, sc)), h);
                }
            };
            driverLockBanner.Resize += (s, e) => layoutBanner();
            driverLockBanner.Layout += (s, e) => layoutBanner();
            outerLayout.Controls.Add(driverLockBanner, 0, 0);

            var root = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 1,
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgChassis,
                Margin = Padding.Empty
            };
            root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 27f));
            root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 73f));
            root.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            // ===== LEFT PANE (Folder Hierarchy / Playlist Switcher) =====
            var leftCard = CreateRoundedHost(new Padding(10, 10, 10, 10));
            leftCard.Margin = new Padding(0, 0, 10, 0);

            var leftGrid = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 2,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            leftGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            leftGrid.RowStyles.Add(new RowStyle(SizeType.Absolute, 36f));
            leftGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            var leftTabRow = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 1,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = new Padding(0, 0, 0, 6)
            };
            leftTabRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50f));
            leftTabRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50f));
            leftTabRow.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            leftFolderTab.Dock = DockStyle.Fill;
            leftFolderTab.Margin = new Padding(0, 0, 3, 0);
            leftPlaylistTab.Dock = DockStyle.Fill;
            leftPlaylistTab.Margin = new Padding(3, 0, 0, 0);
            leftTabRow.Controls.Add(leftFolderTab, 0, 0);
            leftTabRow.Controls.Add(leftPlaylistTab, 1, 0);
            leftGrid.Controls.Add(leftTabRow, 0, 0);

            var leftBodyHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };

            leftFolderPane = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent };
            var fLayout = new TableLayoutPanel { ColumnCount = 1, RowCount = 2, Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            fLayout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            fLayout.RowStyles.Add(new RowStyle(SizeType.Absolute, 30f));
            fLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            var fBtnBar = new TableLayoutPanel { ColumnCount = 3, RowCount = 1, Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = new Padding(0, 0, 0, 4) };
            fBtnBar.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 52f));
            fBtnBar.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 24f));
            fBtnBar.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 24f));
            fBtnBar.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            foreach (var b in new[] { addFolderBtn, refreshFolderBtn, removeFolderBtn })
            {
                b.Dock = DockStyle.Fill;
                b.Font = AurallisTheme.UiBoldFont(7.8f);
                b.Margin = new Padding(0, 0, 3, 0);
            }
            removeFolderBtn.Margin = Padding.Empty;
            fBtnBar.Controls.Add(addFolderBtn, 0, 0);
            fBtnBar.Controls.Add(refreshFolderBtn, 1, 0);
            fBtnBar.Controls.Add(removeFolderBtn, 2, 0);
            fLayout.Controls.Add(fBtnBar, 0, 0);

            folderTree.Dock = DockStyle.Fill;
            folderTree.BackColor = AurallisTheme.BgOled;
            folderTree.ForeColor = AurallisTheme.TextPrimary;
            folderTree.LineColor = Color.FromArgb(46, 58, 78);
            folderTree.BorderStyle = BorderStyle.FixedSingle;
            folderTree.Font = AurallisTheme.UiFont(8.8f);
            folderTree.FullRowSelect = true;
            folderTree.HideSelection = false;
            folderTree.ShowLines = true;
            folderTree.ShowPlusMinus = true;
            folderTree.ShowRootLines = true;
            folderTree.ItemHeight = 24;
            fLayout.Controls.Add(folderTree, 0, 1);
            leftFolderPane.Controls.Add(fLayout);

            leftPlaylistPane = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Visible = false };
            var pLayout = new TableLayoutPanel { ColumnCount = 1, RowCount = 2, Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            pLayout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            pLayout.RowStyles.Add(new RowStyle(SizeType.Absolute, 30f));
            pLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            var pBtnBar = new TableLayoutPanel { ColumnCount = 4, RowCount = 1, Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = new Padding(0, 0, 0, 4) };
            for (int i = 0; i < 4; i++) pBtnBar.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 25f));
            pBtnBar.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            foreach (var b in new[] { newPlaylistBtn, loadM3uBtn, saveM3uBtn, delPlaylistBtn })
            {
                b.Dock = DockStyle.Fill;
                b.Font = AurallisTheme.UiBoldFont(7.6f);
                b.Margin = new Padding(0, 0, 3, 0);
            }
            delPlaylistBtn.Margin = Padding.Empty;
            pBtnBar.Controls.Add(newPlaylistBtn, 0, 0);
            pBtnBar.Controls.Add(loadM3uBtn, 1, 0);
            pBtnBar.Controls.Add(saveM3uBtn, 2, 0);
            pBtnBar.Controls.Add(delPlaylistBtn, 3, 0);
            pLayout.Controls.Add(pBtnBar, 0, 0);

            ConfigureDarkListBox(playlistList, 34, false);
            playlistList.DrawItem += DrawPlaylistItem;
            pLayout.Controls.Add(playlistList, 0, 1);
            leftPlaylistPane.Controls.Add(pLayout);

            leftBodyHost.Controls.Add(leftFolderPane);
            leftBodyHost.Controls.Add(leftPlaylistPane);
            leftGrid.Controls.Add(leftBodyHost, 0, 1);
            leftCard.Controls.Add(leftGrid);
            root.Controls.Add(leftCard, 0, 0);

            // ===== RIGHT PANE: TOP = Hardware Deck (Player + Spectrum + Knob Volume) | BOTTOM = Spacious Library =====
            var rightGrid = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 2,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            rightGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            rightGrid.RowStyles.Add(new RowStyle(SizeType.Absolute, 256f)); // Dynamically sized to ~1/3 height (floor 256 logical px) on Resize/Layout
            rightGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            // --- Right TOP: Now Playing (Left) + Spectrum & FP64 Rotary Volume Knob (Right) ---
            var topDeck = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 1,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = new Padding(0, 0, 0, 10)
            };
            topDeck.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 54f));
            topDeck.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 46f));
            topDeck.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            // Top Left: Aurallis Core Player Card (Jacket + Metadata + Seek + Transport)
            nowPlayingCard = new DarkCard("Aurallis Core Player", "FP64 DIRECT");
            nowPlayingCard.Dock = DockStyle.Fill;
            nowPlayingCard.Padding = new Padding(12, 42, 12, 10);
            nowPlayingCard.Margin = new Padding(0, 0, 10, 0);

            var npGrid = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 3,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            npGrid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            npGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            npGrid.RowStyles.Add(new RowStyle(SizeType.Absolute, 26f));
            npGrid.RowStyles.Add(new RowStyle(SizeType.Absolute, 46f));

            var npTop = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            npTitleLabel.ForeColor = AurallisTheme.TextPrimary;
            npTitleLabel.Font = AurallisTheme.UiBoldFont(10.5f);
            npTitleLabel.AutoEllipsis = true;
            npTitleLabel.TextAlign = ContentAlignment.MiddleLeft;

            npArtistAlbumLabel.ForeColor = AurallisTheme.TextSecondary;
            npArtistAlbumLabel.Font = AurallisTheme.UiFont(8.6f);
            npArtistAlbumLabel.AutoEllipsis = true;
            npArtistAlbumLabel.TextAlign = ContentAlignment.MiddleLeft;

            npFormatLabel.ForeColor = AurallisTheme.GoldBright;
            npFormatLabel.Font = AurallisTheme.MonoFont(7.8f, FontStyle.Bold);
            npFormatLabel.AutoEllipsis = true;
            npFormatLabel.TextAlign = ContentAlignment.MiddleLeft;

            npStatusLabel.ForeColor = AurallisTheme.Emerald;
            npStatusLabel.Font = AurallisTheme.MonoFont(7.4f);
            npStatusLabel.AutoEllipsis = true;
            npStatusLabel.TextAlign = ContentAlignment.MiddleLeft;

            npTop.Controls.Add(jacketBox);
            npTop.Controls.Add(npTitleLabel);
            npTop.Controls.Add(npArtistAlbumLabel);
            npTop.Controls.Add(npFormatLabel);
            npTop.Controls.Add(npStatusLabel);
            Action layoutNpTop = () => {
                if (npTop.ClientSize.Width <= 0 || npTop.ClientSize.Height <= 0) return;
                using (var g = npTop.CreateGraphics())
                {
                    float sc = AurallisTheme.DpiScale(g);
                    int h = npTop.ClientSize.Height;
                    int maxArtByW = Math.Max(AurallisTheme.S(54f, sc), npTop.ClientSize.Width / 3);
                    int maxArt = Math.Min(AurallisTheme.S(196f, sc), maxArtByW);
                    int artSz = Math.Max(AurallisTheme.S(54f, sc), Math.Min(h - AurallisTheme.S(8f, sc), maxArt));
                    if (artSz > h) artSz = h;
                    int ay = Math.Max(0, (h - artSz) / 2);
                    jacketBox.SetBounds(0, ay, artSz, artSz);

                    int tx = artSz + AurallisTheme.S(14f, sc);
                    int tw = Math.Max(40, npTop.ClientSize.Width - tx);
                    int lineGap = h >= AurallisTheme.S(150f, sc) ? AurallisTheme.S(6f, sc) : AurallisTheme.S(2f, sc);
                    int row1 = AurallisTheme.LineHeight(g, npTitleLabel.Font) + lineGap;
                    int row2 = AurallisTheme.LineHeight(g, npArtistAlbumLabel.Font) + lineGap;
                    int row3 = AurallisTheme.LineHeight(g, npFormatLabel.Font) + lineGap;
                    int row4 = AurallisTheme.LineHeight(g, npStatusLabel.Font) + AurallisTheme.S(2f, sc);
                    int totalH = row1 + row2 + row3 + row4;
                    int ty = Math.Max(0, (h - totalH) / 2);
                    npTitleLabel.SetBounds(tx, ty, tw, row1); ty += row1;
                    npArtistAlbumLabel.SetBounds(tx, ty, tw, row2); ty += row2;
                    npFormatLabel.SetBounds(tx, ty, tw, row3); ty += row3;
                    npStatusLabel.SetBounds(tx, ty, tw, row4);
                }
            };
            npTop.Resize += (s, e) => layoutNpTop();
            npTop.Layout += (s, e) => layoutNpTop();
            npGrid.Controls.Add(npTop, 0, 0);

            var seekRow = new TableLayoutPanel { ColumnCount = 3, RowCount = 1, Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            seekRow.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 48f));
            seekRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            seekRow.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 48f));
            seekRow.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));
            timeElapsedLabel.Dock = DockStyle.Fill;
            timeElapsedLabel.ForeColor = AurallisTheme.TextSecondary;
            timeElapsedLabel.Font = AurallisTheme.MonoFont(7.6f);
            timeElapsedLabel.TextAlign = ContentAlignment.MiddleLeft;
            timeElapsedLabel.Text = "00:00";
            seekBar.Dock = DockStyle.Fill;
            timeTotalLabel.Dock = DockStyle.Fill;
            timeTotalLabel.ForeColor = AurallisTheme.TextMuted;
            timeTotalLabel.Font = AurallisTheme.MonoFont(7.6f);
            timeTotalLabel.TextAlign = ContentAlignment.MiddleRight;
            timeTotalLabel.Text = "00:00";
            seekRow.Controls.Add(timeElapsedLabel, 0, 0);
            seekRow.Controls.Add(seekBar, 1, 0);
            seekRow.Controls.Add(timeTotalLabel, 2, 0);
            npGrid.Controls.Add(seekRow, 0, 1);

            var transHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            transHost.Controls.Add(shuffleBtn);
            transHost.Controls.Add(prevBtn);
            transHost.Controls.Add(playPauseBtn);
            transHost.Controls.Add(stopBtn);
            transHost.Controls.Add(nextBtn);
            transHost.Controls.Add(repeatBtn);
            Action layoutTrans = () => {
                if (transHost.ClientSize.Width <= 0 || transHost.ClientSize.Height <= 0) return;
                float sc = 1f;
                using (var g = transHost.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int h = transHost.ClientSize.Height;
                int bh = Math.Min(h - AurallisTheme.S(6f, sc), AurallisTheme.S(40f, sc));
                if (bh < AurallisTheme.S(24f, sc)) bh = Math.Max(18, h - 2);
                int by = Math.Max(0, (h - bh) / 2);
                int gap = Math.Max(AurallisTheme.S(6f, sc), Math.Min(AurallisTheme.S(10f, sc), bh / 5));
                int smallW = Math.Max(AurallisTheme.S(34f, sc), Math.Min(AurallisTheme.S(44f, sc), bh + AurallisTheme.S(4f, sc)));
                int mainW = Math.Max(AurallisTheme.S(54f, sc), Math.Min(AurallisTheme.S(70f, sc), (int)Math.Round(bh * 1.65f)));
                int totalW = smallW * 5 + mainW + gap * 5;
                if (totalW > transHost.ClientSize.Width - AurallisTheme.S(8f, sc))
                {
                    gap = AurallisTheme.S(5f, sc);
                    smallW = AurallisTheme.S(32f, sc);
                    mainW = AurallisTheme.S(50f, sc);
                    totalW = smallW * 5 + mainW + gap * 5;
                }
                int x = Math.Max(0, (transHost.ClientSize.Width - totalW) / 2);
                shuffleBtn.SetBounds(x, by, smallW, bh); x += smallW + gap;
                prevBtn.SetBounds(x, by, smallW, bh); x += smallW + gap;
                playPauseBtn.SetBounds(x, by, mainW, bh); x += mainW + gap;
                stopBtn.SetBounds(x, by, smallW, bh); x += smallW + gap;
                nextBtn.SetBounds(x, by, smallW, bh); x += smallW + gap;
                repeatBtn.SetBounds(x, by, smallW, bh);
            };
            transHost.Resize += (s, e) => layoutTrans();
            transHost.Layout += (s, e) => layoutTrans();
            npGrid.Controls.Add(transHost, 0, 2);

            nowPlayingCard.Body.Controls.Add(npGrid);
            topDeck.Controls.Add(nowPlayingCard, 0, 0);

            // Top Right: Spectrum Analyzer + Compact FP64 Rotary Volume Knob Card
            var topRightStack = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 2,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            topRightStack.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            topRightStack.RowStyles.Add(new RowStyle(SizeType.Percent, 62f));
            topRightStack.RowStyles.Add(new RowStyle(SizeType.Percent, 38f));

            SpectrumDisplay.Dock = DockStyle.Fill;
            SpectrumDisplay.Margin = new Padding(0, 0, 0, 8);
            topRightStack.Controls.Add(SpectrumDisplay, 0, 0);

            volCard = new DarkCard("FP64高精度デジタルボリューム", "dB");
            volCard.Dock = DockStyle.Fill;
            volCard.Padding = new Padding(12, 40, 12, 8);
            volCard.Margin = Padding.Empty;

            var volRow = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            volReadout.ForeColor = AurallisTheme.GoldBright;
            volReadout.Font = AurallisTheme.MonoFont(12.0f, FontStyle.Bold);
            volReadout.TextAlign = ContentAlignment.MiddleCenter;
            volMuteBtn.Font = AurallisTheme.UiBoldFont(8.2f);
            volRow.Controls.Add(volKnob);
            volRow.Controls.Add(volReadout);
            volRow.Controls.Add(volMuteBtn);
            Action layoutVol = () => {
                if (volRow.ClientSize.Width <= 0 || volRow.ClientSize.Height <= 0) return;
                using (var g = volRow.CreateGraphics())
                {
                    float sc = AurallisTheme.DpiScale(g);
                    int h = volRow.ClientSize.Height;
                    int desiredKnob = Math.Max(AurallisTheme.S(38f, sc), Math.Min(h - AurallisTheme.S(4f, sc), AurallisTheme.S(86f, sc)));
                    int knobSz = Math.Min(h, desiredKnob);
                    int mw = Math.Max(AurallisTheme.S(74f, sc),
                        TextRenderer.MeasureText(g, L10n.T("ミュート", "Unmute"), volMuteBtn.Font, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(22f, sc));
                    int rw = Math.Max(AurallisTheme.S(94f, sc),
                        TextRenderer.MeasureText(g, "-99.0 dB", volReadout.Font, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(10f, sc));
                    int gap = h >= AurallisTheme.S(80f, sc) ? AurallisTheme.S(18f, sc) : AurallisTheme.S(12f, sc);
                    int totalW = knobSz + gap + rw + gap + mw;
                    int x0 = Math.Max(AurallisTheme.S(6f, sc), (volRow.ClientSize.Width - totalW) / 2);
                    int ky = Math.Max(0, (h - knobSz) / 2);
                    int mh = Math.Min(h - AurallisTheme.S(6f, sc), AurallisTheme.S(34f, sc));
                    if (mh < AurallisTheme.S(22f, sc)) mh = Math.Max(18, h - 2);
                    int my = Math.Max(0, (h - mh) / 2);
                    volKnob.SetBounds(x0, ky, knobSz, knobSz);
                    volReadout.SetBounds(x0 + knobSz + gap, 0, rw, h);
                    volMuteBtn.SetBounds(x0 + knobSz + gap + rw + gap, my, mw, mh);
                }
            };
            volRow.Resize += (s, e) => layoutVol();
            volRow.Layout += (s, e) => layoutVol();
            volCard.Body.Controls.Add(volRow);
            topRightStack.Controls.Add(volCard, 0, 1);

            topDeck.Controls.Add(topRightStack, 1, 0);
            rightGrid.Controls.Add(topDeck, 0, 0);

            Action layoutRightGrid = () => {
                int h = rightGrid.ClientSize.Height;
                int w = rightGrid.ClientSize.Width;
                if (h <= 40 || w <= 40) return;
                float sc = 1f;
                using (var g = rightGrid.CreateGraphics()) sc = AurallisTheme.DpiScale(g);
                int minTopH = AurallisTheme.S(256f, sc);
                // Allocate ~1/3 (34%) of vertical height to the top hardware deck (Now Playing + Spectrum + Volume)
                // so 4K 150% / maximized screens have generous vertical room, while keeping a comfortable floor on compact windows.
                int targetH = Math.Max(minTopH, (int)Math.Round(h * 0.34f));
                int maxTopH = Math.Max(minTopH, (int)Math.Round(h * 0.44f));
                if (targetH > maxTopH) targetH = maxTopH;
                if (Math.Abs(rightGrid.RowStyles[0].Height - targetH) >= 2f)
                {
                    rightGrid.RowStyles[0].SizeType = SizeType.Absolute;
                    rightGrid.RowStyles[0].Height = targetH;
                }

                var npPad = new Padding(AurallisTheme.S(12f, sc), AurallisTheme.S(42f, sc), AurallisTheme.S(12f, sc), AurallisTheme.S(10f, sc));
                if (nowPlayingCard.Padding != npPad) nowPlayingCard.Padding = npPad;

                var volPad = new Padding(AurallisTheme.S(12f, sc), AurallisTheme.S(40f, sc), AurallisTheme.S(12f, sc), AurallisTheme.S(8f, sc));
                if (volCard.Padding != volPad) volCard.Padding = volPad;

                int seekH = AurallisTheme.S(26f, sc);
                int transH = targetH >= AurallisTheme.S(330f, sc) ? AurallisTheme.S(54f, sc) : AurallisTheme.S(46f, sc);
                if (Math.Abs(npGrid.RowStyles[1].Height - seekH) >= 2f) npGrid.RowStyles[1].Height = seekH;
                if (Math.Abs(npGrid.RowStyles[2].Height - transH) >= 2f) npGrid.RowStyles[2].Height = transH;
            };
            rightGrid.Resize += (s, e) => layoutRightGrid();
            rightGrid.Layout += (s, e) => layoutRightGrid();

            // --- Right BOTTOM: Spacious Library Browser Card ---
            var browseCard = CreateRoundedHost(new Padding(10, 8, 10, 8));
            browseCard.Margin = Padding.Empty;

            var browseLayout = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 2,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty
            };
            browseLayout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            browseLayout.RowStyles.Add(new RowStyle(SizeType.Absolute, 34f));
            browseLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            var viewHeader = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = new Padding(0, 0, 0, 4) };
            viewHeader.Controls.Add(viewAlbumTab);
            viewHeader.Controls.Add(viewTrackTab);
            viewHeader.Controls.Add(viewArtistTab);
            playlistTitleLabel.ForeColor = AurallisTheme.GoldBright;
            playlistTitleLabel.Font = AurallisTheme.UiBoldFont(10.0f);
            playlistTitleLabel.TextAlign = ContentAlignment.MiddleLeft;
            playlistTitleLabel.AutoEllipsis = true;
            playlistTitleLabel.Visible = false;
            viewHeader.Controls.Add(playlistTitleLabel);
            playlistModeBadge.Active = true;
            playlistModeBadge.Visible = false;
            viewHeader.Controls.Add(playlistModeBadge);
            playlistHintLabel.ForeColor = AurallisTheme.TextMuted;
            playlistHintLabel.Font = AurallisTheme.UiFont(7.8f);
            playlistHintLabel.TextAlign = ContentAlignment.MiddleLeft;
            playlistHintLabel.AutoEllipsis = true;
            playlistHintLabel.Visible = false;
            viewHeader.Controls.Add(playlistHintLabel);
            finishPlaylistEditBtn.Font = AurallisTheme.UiBoldFont(8.0f);
            finishPlaylistEditBtn.Visible = false;
            viewHeader.Controls.Add(finishPlaylistEditBtn);
            backToAlbumsBtn.Font = AurallisTheme.UiBoldFont(8.0f);
            backToAlbumsBtn.Visible = false;
            viewHeader.Controls.Add(backToAlbumsBtn);
            sourceInfoLabel.ForeColor = AurallisTheme.TextMuted;
            sourceInfoLabel.Font = AurallisTheme.UiFont(8.2f);
            sourceInfoLabel.TextAlign = ContentAlignment.MiddleRight;
            sourceInfoLabel.AutoEllipsis = true;
            viewHeader.Controls.Add(sourceInfoLabel);
            playAllBtn.Font = AurallisTheme.UiBoldFont(8.0f);
            viewHeader.Controls.Add(playAllBtn);

            Action layoutViewHeader = () => {
                if (viewHeader.ClientSize.Width <= 0) return;
                using (var g = viewHeader.CreateGraphics())
                {
                    float sc = AurallisTheme.DpiScale(g);
                    Func<Control, int, int, int> fitTab = (c, padPx, minPx) => {
                        int mw = TextRenderer.MeasureText(g, c.Text ?? "", c.Font, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix).Width;
                        return Math.Max(AurallisTheme.S(minPx, sc), mw + AurallisTheme.S(padPx, sc));
                    };
                    int h = viewHeader.ClientSize.Height;
                    int bh = Math.Min(h - 2, AurallisTheme.S(28f, sc));
                    int by = Math.Max(0, (h - bh) / 2);
                    int gap = AurallisTheme.S(5f, sc);
                    int x = 0;

                    int playW = fitTab(playAllBtn, 20, 76);
                    int playX = viewHeader.ClientSize.Width - playW;
                    playAllBtn.SetBounds(playX, by, playW, bh);
                    int rightEdge = playX;

                    if (library.LeftTab == 1)
                    {
                        if (playlistEditMode)
                        {
                            playlistTitleLabel.Visible = false;
                            int badgeW = fitTab(playlistModeBadge, 22, 108);
                            playlistModeBadge.SetBounds(x, by, badgeW, bh); x += badgeW + AurallisTheme.S(8f, sc);

                            int doneW = fitTab(finishPlaylistEditBtn, 22, 58);
                            int doneX = rightEdge - gap - doneW;
                            finishPlaylistEditBtn.Visible = true;
                            finishPlaylistEditBtn.SetBounds(doneX, by, doneW, bh);
                            rightEdge = doneX;

                            int avail = Math.Max(40, rightEdge - x - gap);
                            int infoMin = AurallisTheme.S(110f, sc);
                            int hintW = Math.Max(0, Math.Min(avail - infoMin, AurallisTheme.S(250f, sc)));
                            if (hintW > AurallisTheme.S(80f, sc))
                            {
                                playlistHintLabel.Visible = true;
                                playlistHintLabel.SetBounds(x, by, hintW, bh);
                                x += hintW + gap;
                            }
                            else
                            {
                                playlistHintLabel.Visible = false;
                            }
                        }
                        else
                        {
                            playlistHintLabel.Visible = false;
                            finishPlaylistEditBtn.Visible = false;
                            playlistTitleLabel.Visible = true;
                            int avail = Math.Max(60, rightEdge - AurallisTheme.S(140f, sc));
                            int titleW = Math.Max(AurallisTheme.S(100f, sc), Math.Min(avail, AurallisTheme.S(340f, sc)));
                            playlistTitleLabel.SetBounds(AurallisTheme.S(4f, sc), by, titleW, bh);
                            x = AurallisTheme.S(4f, sc) + titleW + gap;
                        }
                    }
                    else
                    {
                        playlistTitleLabel.Visible = false;
                        playlistHintLabel.Visible = false;
                        finishPlaylistEditBtn.Visible = false;
                        int w1 = fitTab(viewAlbumTab, 22, 68);
                        int w2 = fitTab(viewTrackTab, 22, 52);
                        int w3 = fitTab(viewArtistTab, 22, 76);
                        viewAlbumTab.SetBounds(x, by, w1, bh); x += w1 + gap;
                        viewTrackTab.SetBounds(x, by, w2, bh); x += w2 + gap;
                        viewArtistTab.SetBounds(x, by, w3, bh); x += w3 + gap;
                        if (backToAlbumsBtn.Visible)
                        {
                            int bw = fitTab(backToAlbumsBtn, 22, 56);
                            backToAlbumsBtn.SetBounds(x + AurallisTheme.S(4f, sc), by, bw, bh);
                            x += bw + gap + AurallisTheme.S(4f, sc);
                        }
                    }

                    int infoW = Math.Max(20, rightEdge - x - gap);
                    sourceInfoLabel.SetBounds(x, by, infoW, bh);
                }
            };
            layoutViewHeaderAction = layoutViewHeader;
            viewHeader.Resize += (s, e) => layoutViewHeader();
            viewHeader.Layout += (s, e) => layoutViewHeader();
            backToAlbumsBtn.VisibleChanged += (s, e) => layoutViewHeader();
            playlistModeBadge.VisibleChanged += (s, e) => layoutViewHeader();
            finishPlaylistEditBtn.VisibleChanged += (s, e) => layoutViewHeader();
            browseLayout.Controls.Add(viewHeader, 0, 0);

            browseContentHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };

            // Content 1: Album Cover Tile Grid (Qobuz / Roon style)
            albumTileGrid.Dock = DockStyle.Fill;

            // Content 2: Album Detail Panel (Large Jacket left + Track list right)
            albumDetailPanel = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 1,
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgOled,
                Margin = Padding.Empty,
                Padding = new Padding(10, 10, 8, 10),
                Visible = false
            };
            albumDetailPanel.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 34f));
            albumDetailPanel.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 66f));
            albumDetailPanel.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            var detailLeft = new Panel { Dock = DockStyle.Fill, BackColor = AurallisTheme.BgOled, Margin = new Padding(0, 0, 12, 0) };
            detailAlbumTitle.ForeColor = AurallisTheme.TextPrimary;
            detailAlbumTitle.Font = AurallisTheme.UiBoldFont(10.5f);
            detailAlbumTitle.TextAlign = ContentAlignment.MiddleCenter;
            detailAlbumTitle.AutoEllipsis = true;
            detailAlbumArtist.ForeColor = AurallisTheme.TextSecondary;
            detailAlbumArtist.Font = AurallisTheme.UiFont(8.8f);
            detailAlbumArtist.TextAlign = ContentAlignment.MiddleCenter;
            detailAlbumArtist.AutoEllipsis = true;
            detailAlbumMeta.ForeColor = AurallisTheme.GoldBright;
            detailAlbumMeta.Font = AurallisTheme.MonoFont(7.6f);
            detailAlbumMeta.TextAlign = ContentAlignment.MiddleCenter;
            detailAlbumMeta.AutoEllipsis = true;
            detailPlayAlbumBtn.Font = AurallisTheme.UiBoldFont(8.6f);
            detailLeft.Controls.Add(detailJacketBox);
            detailLeft.Controls.Add(detailAlbumTitle);
            detailLeft.Controls.Add(detailAlbumArtist);
            detailLeft.Controls.Add(detailAlbumMeta);
            detailLeft.Controls.Add(detailPlayAlbumBtn);
            detailLeft.Controls.Add(detailAlbumMenuBtn);
            Action layoutDetailLeft = () => {
                if (detailLeft.ClientSize.Width <= 0 || detailLeft.ClientSize.Height <= 0) return;
                using (var g = detailLeft.CreateGraphics())
                {
                    float sc = AurallisTheme.DpiScale(g);
                    int w = detailLeft.ClientSize.Width;
                    int h = detailLeft.ClientSize.Height;
                    int tH = AurallisTheme.LineHeight(g, detailAlbumTitle.Font) + AurallisTheme.S(4f, sc);
                    int aH = AurallisTheme.LineHeight(g, detailAlbumArtist.Font) + AurallisTheme.S(2f, sc);
                    int mH = AurallisTheme.LineHeight(g, detailAlbumMeta.Font) + AurallisTheme.S(4f, sc);
                    int btnH = AurallisTheme.S(30f, sc);
                    int textBlock = tH + aH + mH + btnH + AurallisTheme.S(22f, sc);
                    int artSz = Math.Max(AurallisTheme.S(96f, sc), Math.Min(w - AurallisTheme.S(12f, sc), Math.Min(h - textBlock, AurallisTheme.S(280f, sc))));
                    int totalH = artSz + textBlock;
                    int y = Math.Max(AurallisTheme.S(4f, sc), (h - totalH) / 2);
                    detailJacketBox.SetBounds((w - artSz) / 2, y, artSz, artSz); y += artSz + AurallisTheme.S(8f, sc);
                    detailAlbumTitle.SetBounds(4, y, w - 8, tH); y += tH + AurallisTheme.S(2f, sc);
                    detailAlbumArtist.SetBounds(4, y, w - 8, aH); y += aH + AurallisTheme.S(2f, sc);
                    detailAlbumMeta.SetBounds(4, y, w - 8, mH); y += mH + AurallisTheme.S(8f, sc);
                    int menuW = btnH;
                    int gapBtn = AurallisTheme.S(6f, sc);
                    int bw = Math.Min(w - AurallisTheme.S(16f, sc) - menuW - gapBtn, AurallisTheme.S(160f, sc));
                    int rowW = bw + gapBtn + menuW;
                    int bx = Math.Max(4, (w - rowW) / 2);
                    detailPlayAlbumBtn.SetBounds(bx, y, bw, btnH);
                    detailAlbumMenuBtn.SetBounds(bx + bw + gapBtn, y, menuW, btnH);
                }
            };
            detailLeft.Resize += (s, e) => layoutDetailLeft();
            detailLeft.Layout += (s, e) => layoutDetailLeft();

            ConfigureDarkListBox(detailTrackList, 30, false);
            detailTrackList.DrawItem += DrawDetailTrackItem;

            albumDetailPanel.Controls.Add(detailLeft, 0, 0);
            albumDetailPanel.Controls.Add(detailTrackList, 1, 0);

            // Content 3: TuneBrowser-style Album-Grouped Track View & Artist Split View
            groupedViewSplit = new TableLayoutPanel {
                ColumnCount = 2,
                RowCount = 1,
                Dock = DockStyle.Fill,
                BackColor = Color.Transparent,
                Margin = Padding.Empty,
                Visible = false
            };
            groupedViewSplit.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 0f));
            groupedViewSplit.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            groupedViewSplit.RowStyles.Add(new RowStyle(SizeType.Percent, 100f));

            ConfigureDarkListBox(artistList, 34, false);
            artistList.Margin = new Padding(0, 0, 6, 0);
            artistList.DrawItem += DrawArtistItem;

            ConfigureDarkListBox(groupedTrackList, 28, true);
            groupedTrackList.Margin = Padding.Empty;
            groupedTrackList.MeasureItem += MeasureGroupedRow;
            groupedTrackList.DrawItem += DrawGroupedRow;

            groupedViewSplit.Controls.Add(artistList, 0, 0);
            groupedViewSplit.Controls.Add(groupedTrackList, 1, 0);

            // Content 4: Ordered Playlist Editor (with ⋮ & ＝ drag reorder)
            playlistEditor.Dock = DockStyle.Fill;
            playlistEditor.Visible = false;

            browseContentHost.Controls.Add(albumTileGrid);
            browseContentHost.Controls.Add(albumDetailPanel);
            browseContentHost.Controls.Add(groupedViewSplit);
            browseContentHost.Controls.Add(playlistEditor);
            browseLayout.Controls.Add(browseContentHost, 0, 1);
            browseCard.Controls.Add(browseLayout);
            rightGrid.Controls.Add(browseCard, 0, 1);

            root.Controls.Add(rightGrid, 1, 0);
            outerLayout.Controls.Add(root, 0, 1);
            Controls.Add(outerLayout);
        }

        private static Panel CreateRoundedHost(Padding padding)
        {
            var p = new Panel {
                Dock = DockStyle.Fill,
                BackColor = AurallisTheme.BgCard,
                Padding = padding,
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

        private static void ConfigureDarkListBox(ListBox lb, int itemH, bool variableHeight)
        {
            lb.Dock = DockStyle.Fill;
            lb.DrawMode = variableHeight ? DrawMode.OwnerDrawVariable : DrawMode.OwnerDrawFixed;
            lb.ItemHeight = itemH;
            lb.BackColor = AurallisTheme.BgOled;
            lb.ForeColor = AurallisTheme.TextPrimary;
            lb.BorderStyle = BorderStyle.FixedSingle;
            lb.IntegralHeight = false;
            lb.Font = AurallisTheme.UiFont(8.8f);
        }

        internal void ApplyLanguage()
        {
            leftFolderTab.Text = L10n.T("フォルダ", "Folders");
            leftPlaylistTab.Text = L10n.T("プレイリスト", "Playlists");
            addFolderBtn.Text = L10n.T("+ フォルダ", "+ Folder");
            refreshFolderBtn.Text = L10n.T("更新", "Scan");
            removeFolderBtn.Text = L10n.T("削除", "Del");

            newPlaylistBtn.Text = L10n.T("+ 新規", "+ New");
            loadM3uBtn.Text = L10n.T("読込", "Load");
            saveM3uBtn.Text = L10n.T("保存", "Save");
            delPlaylistBtn.Text = L10n.T("削除", "Del");

            viewAlbumTab.Text = L10n.T("アルバム", "Albums");
            viewTrackTab.Text = L10n.T("曲", "Tracks");
            viewArtistTab.Text = L10n.T("アーティスト", "Artists");
            playlistModeBadge.Text = L10n.T("プレイリスト編集", "Playlist Editor");
            playlistHintLabel.Text = L10n.T("右端の ＝ をドラッグして曲順を変更", "Drag ＝ on the right to reorder");
            finishPlaylistEditBtn.Text = L10n.T("完了", "Done");
            backToAlbumsBtn.Text = L10n.T("戻る", "Back");
            playAllBtn.Text = L10n.T("▶ 全曲再生", "▶ Play All");
            detailPlayAlbumBtn.Text = L10n.T("▶ このアルバムを再生", "▶ Play Album");

            nowPlayingCard.SetHeader("Aurallis Core Player", "FP64 DIRECT");
            volCard.SetHeader(L10n.T("FP64高精度デジタルボリューム", "FP64 Precision Digital Volume"), "dB");
            driverLockLabel.Text = L10n.T(
                "外部ドライバが起動中です — ドライバを停止してから Aurallis Core Player での再生を開始して下さい",
                "External driver is active — Stop the driver before starting playback in Aurallis Core Player.");
            stopDriverBannerBtn.Text = L10n.T("ドライバを停止", "Stop Driver");
            if (library.LeftTab == 1 && activePlaylist != null)
            {
                playlistTitleLabel.Text = activePlaylist.Name;
                SetSourceInfoText(playlistEditorTracks.Count.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " tracks"));
            }
            else if (!String.IsNullOrEmpty(lastSourceName))
            {
                string ct = sourceTracks.Count.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " tracks");
                if (lastScanTruncated)
                    ct += L10n.T("（上限・詳細設定で撤廃可）", " (limit; removable in Settings)");
                SetSourceInfoText(lastSourceName + " · " + ct);
            }
            SyncVolumeFromHost();
            UpdateNowPlayingLabels();
            if (layoutViewHeaderAction != null) layoutViewHeaderAction();
        }

        private void Bind()
        {
            stopDriverBannerBtn.Click += (s, e) => {
                if (onStopExternalDriver != null) onStopExternalDriver();
            };

            leftFolderTab.Click += (s, e) => SwitchLeftTab(0);
            leftPlaylistTab.Click += (s, e) => SwitchLeftTab(1);

            viewAlbumTab.Click += (s, e) => {
                selectedDetailAlbum = null;
                SwitchViewMode(0);
            };
            viewTrackTab.Click += (s, e) => SwitchViewMode(1);
            viewArtistTab.Click += (s, e) => SwitchViewMode(2);
            backToAlbumsBtn.Click += (s, e) => NavigateBack();

            addFolderBtn.Click += (s, e) => AddRootFolder();
            removeFolderBtn.Click += (s, e) => RemoveSelectedRootFolder();
            refreshFolderBtn.Click += (s, e) => {
                string path = SelectedFolderPath();
                PopulateFolderTree();
                if (!String.IsNullOrEmpty(path) && Directory.Exists(path)) ScanFolderAsync(path);
            };

            folderTree.BeforeExpand += (s, e) => ExpandFolderNode(e.Node);
            folderTree.AfterSelect += (s, e) => {
                string path = e.Node != null ? (e.Node.Tag as string) : null;
                if (!String.IsNullOrEmpty(path) && Directory.Exists(path))
                {
                    library.LastFolder = path;
                    SaveLibraryQuiet();
                    ScanFolderAsync(path);
                }
            };

            newPlaylistBtn.Click += (s, e) => CreateNewPlaylist();
            loadM3uBtn.Click += (s, e) => ImportM3uPlaylist();
            saveM3uBtn.Click += (s, e) => ExportM3uPlaylist();
            delPlaylistBtn.Click += (s, e) => DeleteSelectedPlaylist();
            playlistList.SelectedIndexChanged += (s, e) => {
                if (suppressingPlaylistSelect || library.LeftTab != 1) return;
                SetPlaylistEditMode(false);
                int idx = playlistList.SelectedIndex;
                if (idx >= 0 && idx < library.Playlists.Count)
                    LoadPlaylistTracks(library.Playlists[idx]);
            };
            playlistList.MouseMove += (s, e) => {
                int idx = playlistList.IndexFromPoint(e.Location);
                int hov = (idx >= 0 && idx < library.Playlists.Count && IsPointInListKebab(playlistList, idx, e.Location)) ? idx : -1;
                if (hov != playlistHoverMenuIdx)
                {
                    int old = playlistHoverMenuIdx;
                    playlistHoverMenuIdx = hov;
                    playlistList.Cursor = hov >= 0 ? Cursors.Hand : Cursors.Default;
                    InvalidateListItem(playlistList, old);
                    InvalidateListItem(playlistList, hov);
                }
            };
            playlistList.MouseLeave += (s, e) => {
                if (playlistHoverMenuIdx != -1)
                {
                    int old = playlistHoverMenuIdx;
                    playlistHoverMenuIdx = -1;
                    playlistList.Cursor = Cursors.Default;
                    InvalidateListItem(playlistList, old);
                }
            };
            playlistList.MouseDown += (s, e) => {
                int idx = playlistList.IndexFromPoint(e.Location);
                if (idx < 0 || idx >= library.Playlists.Count) return;
                if (e.Button == MouseButtons.Right || (e.Button == MouseButtons.Left && IsPointInListKebab(playlistList, idx, e.Location)))
                {
                    playlistList.SelectedIndex = idx;
                    var pl = library.Playlists[idx];
                    Point pt = e.Button == MouseButtons.Right
                        ? playlistList.PointToScreen(e.Location)
                        : playlistList.PointToScreen(new Point(GetListKebabRect(playlistList, idx).Right, GetListKebabRect(playlistList, idx).Bottom + 2));
                    ShowPlaylistContextMenu(pl, idx, pt);
                }
            };

            albumTileGrid.AlbumClicked += ag => OpenAlbumDetail(ag, false);
            albumTileGrid.AlbumDoubleClicked += ag => OpenAlbumDetail(ag, true);
            albumTileGrid.AlbumMenuRequested += (ag, pt) => ShowAlbumContextMenu(ag, pt);
            detailPlayAlbumBtn.Click += (s, e) => {
                if (detailTracks.Count > 0) PlayFromList(detailTracks, 0);
            };
            detailAlbumMenuBtn.Click += (s, e) => {
                if (selectedDetailAlbum != null)
                    ShowAlbumContextMenu(selectedDetailAlbum, detailAlbumMenuBtn.PointToScreen(new Point(detailAlbumMenuBtn.Width, detailAlbumMenuBtn.Height + 2)));
            };
            detailTrackList.MouseMove += (s, e) => {
                int idx = detailTrackList.IndexFromPoint(e.Location);
                int hov = (idx >= 0 && idx < detailTracks.Count && IsPointInListKebab(detailTrackList, idx, e.Location)) ? idx : -1;
                if (hov != detailHoverMenuIdx)
                {
                    int old = detailHoverMenuIdx;
                    detailHoverMenuIdx = hov;
                    detailTrackList.Cursor = hov >= 0 ? Cursors.Hand : Cursors.Default;
                    InvalidateListItem(detailTrackList, old);
                    InvalidateListItem(detailTrackList, hov);
                }
            };
            detailTrackList.MouseLeave += (s, e) => {
                if (detailHoverMenuIdx != -1)
                {
                    int old = detailHoverMenuIdx;
                    detailHoverMenuIdx = -1;
                    detailTrackList.Cursor = Cursors.Default;
                    InvalidateListItem(detailTrackList, old);
                }
            };
            detailTrackList.DoubleClick += (s, e) => {
                Point local = detailTrackList.PointToClient(Cursor.Position);
                int idx = detailTrackList.IndexFromPoint(local);
                if (idx >= 0 && idx < detailTracks.Count && !IsPointInListKebab(detailTrackList, idx, local))
                    PlayFromList(detailTracks, idx);
            };
            detailTrackList.MouseDown += (s, e) => {
                int idx = detailTrackList.IndexFromPoint(e.Location);
                if (idx < 0 || idx >= detailTracks.Count) return;
                if (e.Button == MouseButtons.Right || (e.Button == MouseButtons.Left && IsPointInListKebab(detailTrackList, idx, e.Location)))
                {
                    detailTrackList.SelectedIndex = idx;
                    Point pt = e.Button == MouseButtons.Right
                        ? detailTrackList.PointToScreen(e.Location)
                        : detailTrackList.PointToScreen(new Point(GetListKebabRect(detailTrackList, idx).Right, GetListKebabRect(detailTrackList, idx).Bottom + 2));
                    ShowTrackContextMenu(detailTracks[idx], idx, true, pt);
                }
            };

            artistList.SelectedIndexChanged += (s, e) => RefreshGroupedTracks();
            artistList.DoubleClick += (s, e) => {
                RefreshGroupedTracks();
                if (groupedFlatTracks.Count > 0) PlayFromList(groupedFlatTracks, 0);
            };

            groupedTrackList.MouseMove += (s, e) => {
                int idx = groupedTrackList.IndexFromPoint(e.Location);
                int hov = (idx >= 0 && idx < groupedRows.Count && IsPointInListKebab(groupedTrackList, idx, e.Location)) ? idx : -1;
                if (hov != groupedHoverMenuIdx)
                {
                    int old = groupedHoverMenuIdx;
                    groupedHoverMenuIdx = hov;
                    groupedTrackList.Cursor = hov >= 0 ? Cursors.Hand : Cursors.Default;
                    InvalidateListItem(groupedTrackList, old);
                    InvalidateListItem(groupedTrackList, hov);
                }
            };
            groupedTrackList.MouseLeave += (s, e) => {
                if (groupedHoverMenuIdx != -1)
                {
                    int old = groupedHoverMenuIdx;
                    groupedHoverMenuIdx = -1;
                    groupedTrackList.Cursor = Cursors.Default;
                    InvalidateListItem(groupedTrackList, old);
                }
            };
            groupedTrackList.DoubleClick += (s, e) => {
                Point local = groupedTrackList.PointToClient(Cursor.Position);
                int idx = groupedTrackList.IndexFromPoint(local);
                if (idx < 0 || idx >= groupedRows.Count) return;
                if (IsPointInListKebab(groupedTrackList, idx, local)) return;
                var row = groupedRows[idx];
                if (row.IsHeader && row.Album != null && row.Album.Tracks.Count > 0)
                {
                    PlayFromList(row.Album.Tracks, 0);
                }
                else if (row.Track != null && row.TrackIndexInFlat >= 0)
                {
                    PlayFromList(groupedFlatTracks, row.TrackIndexInFlat);
                }
            };
            groupedTrackList.MouseDown += (s, e) => {
                int idx = groupedTrackList.IndexFromPoint(e.Location);
                if (idx < 0 || idx >= groupedRows.Count) return;
                if (e.Button == MouseButtons.Right || (e.Button == MouseButtons.Left && IsPointInListKebab(groupedTrackList, idx, e.Location)))
                {
                    groupedTrackList.SelectedIndex = idx;
                    var row = groupedRows[idx];
                    Point pt = e.Button == MouseButtons.Right
                        ? groupedTrackList.PointToScreen(e.Location)
                        : groupedTrackList.PointToScreen(new Point(GetListKebabRect(groupedTrackList, idx).Right, GetListKebabRect(groupedTrackList, idx).Bottom + 2));
                    if (row.IsHeader && row.Album != null)
                        ShowAlbumContextMenu(row.Album, pt);
                    else if (row.Track != null)
                        ShowTrackContextMenu(row.Track, row.TrackIndexInFlat, false, pt);
                }
            };

            finishPlaylistEditBtn.Click += (s, e) => SetPlaylistEditMode(false);
            playlistEditor.TrackDoubleClicked += idx => {
                if (idx >= 0 && idx < playlistEditorTracks.Count)
                    PlayFromList(playlistEditorTracks, idx);
            };
            playlistEditor.TrackMenuRequested += (idx, pt) => {
                if (idx >= 0 && idx < playlistEditorTracks.Count)
                    ShowPlaylistTrackContextMenu(playlistEditorTracks[idx], idx, pt);
            };
            playlistEditor.TrackReordered += (fromIdx, toIdx) => MovePlaylistTrack(fromIdx, toIdx);

            playAllBtn.Click += (s, e) => {
                if (library.LeftTab == 1 && playlistEditorTracks.Count > 0)
                    PlayFromList(playlistEditorTracks, 0);
                else if (library.ViewMode == 0 && selectedDetailAlbum != null && detailTracks.Count > 0)
                    PlayFromList(detailTracks, 0);
                else if ((library.ViewMode == 1 || library.ViewMode == 2) && groupedFlatTracks.Count > 0)
                    PlayFromList(groupedFlatTracks, 0);
                else if (sourceTracks.Count > 0)
                    PlayFromList(sourceTracks, 0);
            };

            playPauseBtn.Click += (s, e) => TogglePlayPause();
            stopBtn.Click += (s, e) => StopPlaybackInternal();
            prevBtn.Click += (s, e) => PlayPrevious();
            nextBtn.Click += (s, e) => PlayNext(true);
            shuffleBtn.Click += (s, e) => {
                library.Shuffle = !library.Shuffle;
                shuffleBtn.ActiveState = library.Shuffle;
                SaveLibraryQuiet();
            };
            repeatBtn.Click += (s, e) => {
                library.RepeatMode = (library.RepeatMode + 1) % 3;
                repeatBtn.RepeatState = library.RepeatMode;
                SaveLibraryQuiet();
            };
            seekBar.SeekRequested += sec => {
                if (onSeek != null && currentTrack != null) onSeek(sec);
            };

            volKnob.ValueChanged += (s, e) => {
                if (syncingVol) return;
                if (onVolumeChanged != null) onVolumeChanged(volKnob.Value);
                SyncVolumeFromHost();
            };
            volMuteBtn.Click += (s, e) => {
                if (onMuteToggled != null) onMuteToggled();
                SyncVolumeFromHost();
            };

            DragEnter += (s, e) => {
                if (e.Data != null && e.Data.GetDataPresent(DataFormats.FileDrop))
                    e.Effect = DragDropEffects.Copy;
            };
            DragDrop += (s, e) => {
                var paths = e.Data.GetData(DataFormats.FileDrop) as string[];
                if (paths != null && paths.Length > 0) HandleDroppedPaths(paths);
            };

            shuffleBtn.ActiveState = library.Shuffle;
            repeatBtn.RepeatState = library.RepeatMode;
        }

        // Handles both "戻る" button and Mouse Back button (XButton1)
        internal bool NavigateBack()
        {
            if (library.LeftTab == 0 && library.ViewMode == 0 && selectedDetailAlbum != null)
            {
                selectedDetailAlbum = null;
                UpdateBrowseVisibility();
                return true;
            }
            return false;
        }

        private void SetPlaylistEditMode(bool enabled)
        {
            if (playlistEditMode == enabled && playlistEditor.EditMode == enabled) return;
            playlistEditMode = enabled;
            playlistEditor.EditMode = enabled;
            UpdateBrowseVisibility();
        }

        private void SwitchLeftTab(int tab)
        {
            library.LeftTab = tab;
            playlistEditMode = false;
            playlistEditor.EditMode = false;
            leftFolderTab.Active = (tab == 0);
            leftPlaylistTab.Active = (tab == 1);
            leftFolderPane.Visible = (tab == 0);
            leftPlaylistPane.Visible = (tab == 1);
            UpdateBrowseVisibility();
            SaveLibraryQuiet();
            if (tab == 0)
            {
                string folder = SelectedFolderPath();
                if (String.IsNullOrEmpty(folder) || !Directory.Exists(folder))
                    folder = !String.IsNullOrEmpty(library.LastFolder) && Directory.Exists(library.LastFolder)
                        ? library.LastFolder
                        : (library.RootFolders.Count > 0 && Directory.Exists(library.RootFolders[0]) ? library.RootFolders[0] : "");
                if (!String.IsNullOrEmpty(folder)) ScanFolderAsync(folder);
            }
            else if (tab == 1)
            {
                int idx = playlistList.SelectedIndex;
                if (idx < 0 && library.Playlists.Count > 0) idx = 0;
                if (idx >= 0 && idx < library.Playlists.Count)
                {
                    SelectPlaylistAndLoad(idx);
                }
                else
                {
                    activePlaylist = null;
                    playlistTitleLabel.Text = "";
                    playlistEditorTracks.Clear();
                    ClearPlaylistThumbCache();
                    playlistEditor.SetTracks(playlistEditorTracks, -1);
                    SetSourceInfoText("");
                }
            }
        }

        private void SwitchViewMode(int mode)
        {
            library.ViewMode = mode;
            if (mode != 0) selectedDetailAlbum = null;
            viewAlbumTab.Active = (mode == 0);
            viewTrackTab.Active = (mode == 1);
            viewArtistTab.Active = (mode == 2);

            if (mode == 1)
            {
                groupedViewSplit.ColumnStyles[0] = new ColumnStyle(SizeType.Absolute, 0f);
                groupedViewSplit.ColumnStyles[1] = new ColumnStyle(SizeType.Percent, 100f);
                artistList.Visible = false;
            }
            else if (mode == 2)
            {
                groupedViewSplit.ColumnStyles[0] = new ColumnStyle(SizeType.Percent, 30f);
                groupedViewSplit.ColumnStyles[1] = new ColumnStyle(SizeType.Percent, 70f);
                artistList.Visible = true;
            }
            UpdateBrowseVisibility();
            RebuildBrowseLists();
            SaveLibraryQuiet();
        }

        private void UpdateBrowseVisibility()
        {
            bool inPlaylistMode = (library.LeftTab == 1);
            bool inAlbumDetail = (!inPlaylistMode && library.ViewMode == 0 && selectedDetailAlbum != null);

            viewAlbumTab.Visible = !inPlaylistMode;
            viewTrackTab.Visible = !inPlaylistMode;
            viewArtistTab.Visible = !inPlaylistMode;
            playlistTitleLabel.Visible = (inPlaylistMode && !playlistEditMode);
            playlistModeBadge.Visible = (inPlaylistMode && playlistEditMode);
            finishPlaylistEditBtn.Visible = (inPlaylistMode && playlistEditMode);
            backToAlbumsBtn.Visible = inAlbumDetail;

            albumTileGrid.Visible = (!inPlaylistMode && library.ViewMode == 0 && !inAlbumDetail);
            albumDetailPanel.Visible = inAlbumDetail;
            groupedViewSplit.Visible = (!inPlaylistMode && (library.ViewMode == 1 || library.ViewMode == 2));
            playlistEditor.Visible = inPlaylistMode;
            if (layoutViewHeaderAction != null) layoutViewHeaderAction();
        }

        private void OpenAlbumDetail(AlbumGroup ag, bool autoPlay)
        {
            if (ag == null) return;
            selectedDetailAlbum = ag;
            detailTracks.Clear();
            detailTracks.AddRange(ag.Tracks);

            detailAlbumTitle.Text = ag.Album;
            detailAlbumArtist.Text = ag.Artist;
            string fmt = ag.Tracks.Count > 0 ? ag.Tracks[0].FormatBadge() : "";
            detailAlbumMeta.Text = ag.Tracks.Count.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " tracks")
                + (String.IsNullOrEmpty(fmt) ? "" : (" · " + fmt));

            detailTrackList.BeginUpdate();
            try
            {
                detailTrackList.Items.Clear();
                foreach (var t in detailTracks) detailTrackList.Items.Add(t);
            }
            finally { detailTrackList.EndUpdate(); }

            UpdateBrowseVisibility();
            LoadDetailJacketAsync(ag);
            if (autoPlay && detailTracks.Count > 0) PlayFromList(detailTracks, 0);
        }

        private async void LoadDetailJacketAsync(AlbumGroup ag)
        {
            try
            {
                if (ag == null || ag.Tracks.Count == 0) { detailJacketBox.SetArtwork(null); return; }
                string firstPath = ag.Tracks[0].FilePath;
                var bmp = await Task.Run(() => AudioTagReader.LoadCoverArt(firstPath, 360));
                if (IsDisposed) { if (bmp != null) bmp.Dispose(); return; }
                if (selectedDetailAlbum != ag) { if (bmp != null) bmp.Dispose(); return; }
                detailJacketBox.SetArtwork(bmp);
            }
            catch (Exception) { }
        }

        // ---- Folder Tree ----
        private void PopulateFolderTree()
        {
            folderTree.BeginUpdate();
            try
            {
                folderTree.Nodes.Clear();
                foreach (string root in library.RootFolders)
                {
                    if (String.IsNullOrWhiteSpace(root) || !Directory.Exists(root)) continue;
                    string label = Path.GetFileName(root.TrimEnd('\\', '/'));
                    if (String.IsNullOrEmpty(label)) label = root;
                    var node = new TreeNode(label) { Tag = root };
                    if (HasSubDirs(root)) node.Nodes.Add(new TreeNode("…") { Tag = "__DUMMY__" });
                    folderTree.Nodes.Add(node);
                    node.Expand();
                }
            }
            finally { folderTree.EndUpdate(); }
        }

        private static bool HasSubDirs(string dir)
        {
            try
            {
                foreach (var sub in Directory.EnumerateDirectories(dir))
                {
                    var attr = File.GetAttributes(sub);
                    if ((attr & (FileAttributes.Hidden | FileAttributes.System)) == 0) return true;
                }
            }
            catch (Exception) { }
            return false;
        }

        private void ExpandFolderNode(TreeNode node)
        {
            if (node == null || node.Nodes.Count != 1 || (node.Nodes[0].Tag as string) != "__DUMMY__") return;
            node.Nodes.Clear();
            string path = node.Tag as string;
            if (String.IsNullOrEmpty(path)) return;
            try
            {
                var subs = Directory.GetDirectories(path).OrderBy(x => x, StringComparer.CurrentCultureIgnoreCase);
                foreach (string sub in subs)
                {
                    try
                    {
                        var attr = File.GetAttributes(sub);
                        if ((attr & (FileAttributes.Hidden | FileAttributes.System)) != 0) continue;
                        var child = new TreeNode(Path.GetFileName(sub)) { Tag = sub };
                        if (HasSubDirs(sub)) child.Nodes.Add(new TreeNode("…") { Tag = "__DUMMY__" });
                        node.Nodes.Add(child);
                    }
                    catch (Exception) { }
                }
            }
            catch (Exception) { }
        }

        private string SelectedFolderPath()
        {
            return folderTree.SelectedNode != null ? (folderTree.SelectedNode.Tag as string) : null;
        }

        private void AddRootFolder()
        {
            using (var dlg = new FolderBrowserDialog())
            {
                dlg.Description = L10n.T("音楽フォルダを選択してください", "Select a music folder to add");
                if (dlg.ShowDialog(FindForm()) == DialogResult.OK && !String.IsNullOrWhiteSpace(dlg.SelectedPath))
                {
                    if (!library.RootFolders.Any(x => String.Equals(x, dlg.SelectedPath, StringComparison.OrdinalIgnoreCase)))
                        library.RootFolders.Add(dlg.SelectedPath);
                    library.LastFolder = dlg.SelectedPath;
                    SaveLibraryQuiet();
                    PopulateFolderTree();
                    ScanFolderAsync(dlg.SelectedPath);
                }
            }
        }

        private void RemoveSelectedRootFolder()
        {
            var node = folderTree.SelectedNode;
            if (node == null) return;
            while (node.Parent != null) node = node.Parent;
            string rootPath = node.Tag as string;
            if (String.IsNullOrEmpty(rootPath)) return;
            library.RootFolders.RemoveAll(x => String.Equals(x, rootPath, StringComparison.OrdinalIgnoreCase));
            SaveLibraryQuiet();
            PopulateFolderTree();
        }

        private bool IsUnlimitedTracks()
        {
            return getUnlimitedTracks != null && getUnlimitedTracks();
        }

        internal void RefreshTrackLimit()
        {
            bool cur = IsUnlimitedTracks();
            if (cur == lastAppliedUnlimited) return;
            lastAppliedUnlimited = cur;
            if (library.LeftTab == 0 && !String.IsNullOrEmpty(lastScannedFolder) && Directory.Exists(lastScannedFolder))
                ScanFolderAsync(lastScannedFolder);
        }

        private async void ScanFolderAsync(string folderPath)
        {
            if (scanCts != null) { scanCts.Cancel(); scanCts.Dispose(); }
            scanCts = new CancellationTokenSource();
            var ct = scanCts.Token;
            lastScannedFolder = folderPath ?? "";
            bool unlimited = IsUnlimitedTracks();
            lastAppliedUnlimited = unlimited;
            int maxFiles = unlimited ? 0 : 3000;
            int maxDepth = unlimited ? 8 : 4;
            string folderName = Path.GetFileName(folderPath.TrimEnd('\\', '/'));
            if (String.IsNullOrEmpty(folderName)) folderName = folderPath;
            sourceInfoLabel.Text = folderName + " — " + L10n.T("読込中…", "Scanning…");

            try
            {
                bool truncated = false;
                var scanned = await Task.Run(() => {
                    var files = new List<string>();
                    CollectAudioFiles(folderPath, files, 0, maxDepth, maxFiles, ct, ref truncated);
                    int total = files.Count;
                    var tracks = new List<PlayerTrack>(total);
                    for (int i = 0; i < total; i++)
                    {
                        if (ct.IsCancellationRequested) break;
                        tracks.Add(AudioTagReader.ReadTrack(files[i]));
                        if (total > 600 && (i + 1) % 300 == 0 && !IsDisposed && IsHandleCreated)
                        {
                            int doneCount = i + 1;
                            try
                            {
                                BeginInvoke((Action)(() => {
                                    if (!IsDisposed && !ct.IsCancellationRequested)
                                        sourceInfoLabel.Text = folderName + " — " + L10n.T("読込中… ", "Scanning… ") +
                                            doneCount.ToString(CultureInfo.InvariantCulture) + " / " +
                                            total.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " tracks");
                                }));
                            }
                            catch (Exception) { }
                        }
                    }
                    return tracks;
                });
                if (ct.IsCancellationRequested || IsDisposed) return;

                lastScanTruncated = truncated;
                SetSourceTracks(scanned, folderName, truncated);
            }
            catch (OperationCanceledException) { }
            catch (Exception) { }
        }

        private static void CollectAudioFiles(string dir, List<string> dest, int depth, int maxDepth, int maxFiles, CancellationToken ct, ref bool truncated)
        {
            if (ct.IsCancellationRequested || depth > maxDepth) return;
            if (maxFiles > 0 && dest.Count >= maxFiles) { truncated = true; return; }
            try
            {
                var files = Directory.GetFiles(dir).OrderBy(x => x, StringComparer.CurrentCultureIgnoreCase);
                foreach (string f in files)
                {
                    if (ct.IsCancellationRequested) return;
                    if (!AudioTagReader.IsSupportedAudio(f)) continue;
                    if (maxFiles > 0 && dest.Count >= maxFiles) { truncated = true; return; }
                    dest.Add(f);
                }
                if (depth < maxDepth)
                {
                    var subs = Directory.GetDirectories(dir).OrderBy(x => x, StringComparer.CurrentCultureIgnoreCase);
                    foreach (string sub in subs)
                    {
                        if (ct.IsCancellationRequested) return;
                        CollectAudioFiles(sub, dest, depth + 1, maxDepth, maxFiles, ct, ref truncated);
                        if (maxFiles > 0 && dest.Count >= maxFiles) { truncated = true; return; }
                    }
                }
            }
            catch (Exception) { }
        }

        private void HandleDroppedPaths(string[] paths)
        {
            var files = new List<string>();
            var ct = CancellationToken.None;
            bool unlimited = IsUnlimitedTracks();
            int maxFiles = unlimited ? 0 : 3000;
            int maxDepth = unlimited ? 8 : 4;
            bool truncated = false;
            foreach (string p in paths)
            {
                if (Directory.Exists(p)) CollectAudioFiles(p, files, 0, maxDepth, maxFiles, ct, ref truncated);
                else if (File.Exists(p) && AudioTagReader.IsSupportedAudio(p)) files.Add(p);
            }
            if (files.Count == 0) return;
            if (library.LeftTab == 1 && activePlaylist != null)
            {
                AddTracksToPlaylist(activePlaylist, files);
                return;
            }
            var tracks = files.Select(f => AudioTagReader.ReadTrack(f)).ToList();
            lastScanTruncated = truncated;
            SetSourceTracks(tracks, L10n.T("ドロップされたファイル", "Dropped Files"), truncated);
            if (!externalDriverLocked) PlayFromList(tracks, 0);
        }

        // ---- Playlists & Kebab (⋮) Menus ----
        private void SetSourceInfoText(string text)
        {
            sourceInfoBaseText = text ?? "";
            if (!toastTimer.Enabled)
            {
                sourceInfoLabel.ForeColor = AurallisTheme.TextMuted;
                sourceInfoLabel.Text = sourceInfoBaseText;
            }
        }

        private void FlashStatusToast(string msg)
        {
            toastTimer.Stop();
            sourceInfoLabel.ForeColor = AurallisTheme.GoldBright;
            sourceInfoLabel.Text = msg;
            toastTimer.Start();
        }

        private static Rectangle GetListKebabRect(ListBox lb, int idx)
        {
            if (idx < 0 || idx >= lb.Items.Count) return Rectangle.Empty;
            Rectangle r = lb.GetItemRectangle(idx);
            float sc = 1f;
            try { using (var g = lb.CreateGraphics()) sc = AurallisTheme.DpiScale(g); } catch { }
            int mw = AurallisTheme.S(24f, sc);
            int padR = AurallisTheme.S(4f, sc);
            return new Rectangle(r.Right - padR - mw, r.Top + 1, mw, Math.Max(8, r.Height - 2));
        }

        private static bool IsPointInListKebab(ListBox lb, int idx, Point pt)
        {
            if (idx < 0 || idx >= lb.Items.Count) return false;
            return GetListKebabRect(lb, idx).Contains(pt);
        }

        private static void InvalidateListItem(ListBox lb, int idx)
        {
            if (idx >= 0 && idx < lb.Items.Count)
                lb.Invalidate(lb.GetItemRectangle(idx));
        }

        private void PopulatePlaylistList()
        {
            int prev = playlistList.SelectedIndex;
            suppressingPlaylistSelect = true;
            playlistList.BeginUpdate();
            try
            {
                playlistList.Items.Clear();
                foreach (var pl in library.Playlists) playlistList.Items.Add(pl);
                if (playlistList.Items.Count > 0)
                    playlistList.SelectedIndex = Math.Max(0, Math.Min(prev, playlistList.Items.Count - 1));
            }
            finally
            {
                playlistList.EndUpdate();
                suppressingPlaylistSelect = false;
            }
        }

        private void SelectPlaylistAndLoad(int idx, int selectTrackIndex = 0)
        {
            if (idx < 0 || idx >= library.Playlists.Count) return;
            suppressingPlaylistSelect = true;
            try
            {
                if (playlistList.SelectedIndex != idx) playlistList.SelectedIndex = idx;
            }
            finally { suppressingPlaylistSelect = false; }
            if (library.LeftTab == 1) LoadPlaylistTracks(library.Playlists[idx], selectTrackIndex);
        }

        private static string PlaylistThumbKey(PlayerTrack t)
        {
            if (t == null) return "";
            string dir = "";
            try { dir = Path.GetDirectoryName(t.FilePath) ?? ""; } catch { }
            return dir + "|" + (t.Album ?? "");
        }

        private Bitmap GetPlaylistTrackThumb(PlayerTrack t)
        {
            if (t == null) return null;
            Bitmap bmp;
            return playlistThumbCache.TryGetValue(PlaylistThumbKey(t), out bmp) ? bmp : null;
        }

        private void ClearPlaylistThumbCache()
        {
            playlistThumbGen++;
            foreach (var kv in playlistThumbCache)
            {
                if (kv.Value != null) kv.Value.Dispose();
            }
            playlistThumbCache.Clear();
        }

        private async void LoadPlaylistThumbsAsync(List<PlayerTrack> tracks, int gen)
        {
            try
            {
                var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                foreach (var t in tracks)
                {
                    if (IsDisposed || gen != playlistThumbGen) return;
                    string key = PlaylistThumbKey(t);
                    if (String.IsNullOrEmpty(key) || !seen.Add(key) || playlistThumbCache.ContainsKey(key)) continue;
                    string path = t.FilePath;
                    var bmp = await Task.Run(() => AudioTagReader.LoadCoverArt(path, 96));
                    if (IsDisposed || gen != playlistThumbGen)
                    {
                        if (bmp != null) bmp.Dispose();
                        return;
                    }
                    if (bmp != null)
                    {
                        playlistThumbCache[key] = bmp;
                        if (playlistEditor.Visible) playlistEditor.Invalidate();
                    }
                }
            }
            catch (Exception) { }
        }

        private async void LoadPlaylistTracks(PlayerPlaylist pl, int selectIndex = 0)
        {
            if (pl == null) return;
            activePlaylist = pl;
            playlistTitleLabel.Text = pl.Name;
            if (scanCts != null) { scanCts.Cancel(); scanCts.Dispose(); }
            scanCts = new CancellationTokenSource();
            var ct = scanCts.Token;
            var paths = pl.Tracks.ToList();
            try
            {
                var tracks = await Task.Run(() => {
                    var list = new List<PlayerTrack>();
                    foreach (string p in paths)
                    {
                        if (ct.IsCancellationRequested) break;
                        if (File.Exists(p)) list.Add(AudioTagReader.ReadTrack(p));
                    }
                    return list;
                });
                if (ct.IsCancellationRequested || IsDisposed) return;

                playlistEditorTracks.Clear();
                playlistEditorTracks.AddRange(tracks);
                ClearPlaylistThumbCache();
                int gen = playlistThumbGen;
                playlistEditor.SetTracks(playlistEditorTracks, selectIndex);
                playlistTitleLabel.Text = pl.Name;
                SetSourceInfoText(playlistEditorTracks.Count.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " tracks"));
                UpdateBrowseVisibility();
                LoadPlaylistThumbsAsync(playlistEditorTracks.ToList(), gen);
            }
            catch (OperationCanceledException) { }
            catch (Exception) { }
        }

        private void CreateNewPlaylist()
        {
            string name = PromptSimpleText(L10n.T("新しいプレイリスト名", "New Playlist Name"), "Playlist " + (library.Playlists.Count + 1));
            if (String.IsNullOrWhiteSpace(name)) return;
            var pl = new PlayerPlaylist { Name = name.Trim() };
            library.Playlists.Add(pl);
            SaveLibraryQuiet();
            PopulatePlaylistList();
            SelectPlaylistAndLoad(library.Playlists.Count - 1);
        }

        private void CreatePlaylistWithTracks(List<string> filePaths, string suggestedName)
        {
            string defName = String.IsNullOrWhiteSpace(suggestedName) ? ("Playlist " + (library.Playlists.Count + 1)) : suggestedName.Trim();
            string name = PromptSimpleText(L10n.T("新しいプレイリスト名", "New Playlist Name"), defName);
            if (String.IsNullOrWhiteSpace(name)) return;
            var pl = new PlayerPlaylist { Name = name.Trim() };
            if (filePaths != null) pl.Tracks.AddRange(filePaths);
            library.Playlists.Add(pl);
            SaveLibraryQuiet();
            PopulatePlaylistList();
            if (library.LeftTab == 1)
                SelectPlaylistAndLoad(library.Playlists.Count - 1);
            FlashStatusToast(L10n.T(
                "「" + pl.Name + "」を作成して " + pl.Tracks.Count.ToString(CultureInfo.InvariantCulture) + " 曲追加しました",
                "Created \"" + pl.Name + "\" (" + pl.Tracks.Count.ToString(CultureInfo.InvariantCulture) + " tracks)"));
        }

        private void AddTracksToPlaylist(PlayerPlaylist targetPl, List<string> filePaths)
        {
            if (targetPl == null || filePaths == null || filePaths.Count == 0) return;
            targetPl.Tracks.AddRange(filePaths);
            SaveLibraryQuiet();
            playlistList.Invalidate();
            if (library.LeftTab == 1 && activePlaylist == targetPl)
                LoadPlaylistTracks(targetPl, Math.Max(0, targetPl.Tracks.Count - 1));
            FlashStatusToast(L10n.T(
                "「" + targetPl.Name + "」に " + filePaths.Count.ToString(CultureInfo.InvariantCulture) + " 曲追加しました",
                "Added " + filePaths.Count.ToString(CultureInfo.InvariantCulture) + " track(s) to \"" + targetPl.Name + "\""));
        }

        private void RenamePlaylist(PlayerPlaylist pl)
        {
            if (pl == null) return;
            string name = PromptSimpleText(L10n.T("プレイリスト名を変更", "Rename Playlist"), pl.Name);
            if (String.IsNullOrWhiteSpace(name)) return;
            pl.Name = name.Trim();
            SaveLibraryQuiet();
            playlistList.Invalidate();
            if (library.LeftTab == 1 && activePlaylist == pl)
            {
                playlistTitleLabel.Text = pl.Name;
                SetSourceInfoText(playlistEditorTracks.Count.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " tracks"));
            }
        }

        private void MovePlaylistTrack(int fromIdx, int toIdx)
        {
            if (activePlaylist == null) return;
            if (fromIdx < 0 || fromIdx >= playlistEditorTracks.Count || toIdx < 0 || toIdx >= playlistEditorTracks.Count || fromIdx == toIdx)
                return;

            var trk = playlistEditorTracks[fromIdx];
            playlistEditorTracks.RemoveAt(fromIdx);
            playlistEditorTracks.Insert(toIdx, trk);

            // Rebuild underlying path list directly from exact ordered tracks so missing files never desync indices
            activePlaylist.Tracks.Clear();
            foreach (var t in playlistEditorTracks) activePlaylist.Tracks.Add(t.FilePath);
            SaveLibraryQuiet();
            playlistEditor.SetTracks(playlistEditorTracks, toIdx);
            playlistList.Invalidate();
            FlashStatusToast(L10n.T("曲順を更新しました", "Track order updated"));
        }

        private void RemovePlaylistTrackAt(int idx)
        {
            if (activePlaylist == null || idx < 0 || idx >= playlistEditorTracks.Count) return;
            playlistEditorTracks.RemoveAt(idx);
            activePlaylist.Tracks.Clear();
            foreach (var t in playlistEditorTracks) activePlaylist.Tracks.Add(t.FilePath);
            SaveLibraryQuiet();
            int nextSel = Math.Min(idx, playlistEditorTracks.Count - 1);
            playlistEditor.SetTracks(playlistEditorTracks, nextSel);
            playlistList.Invalidate();
            SetSourceInfoText(playlistEditorTracks.Count.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " tracks"));
        }

        private void ImportM3uPlaylist()
        {
            using (var dlg = new OpenFileDialog())
            {
                dlg.Filter = "M3U Playlists (*.m3u;*.m3u8)|*.m3u;*.m3u8|All Files (*.*)|*.*";
                if (dlg.ShowDialog(FindForm()) == DialogResult.OK)
                {
                    var tracks = PlayerLibraryStore.LoadM3u(dlg.FileName);
                    var pl = new PlayerPlaylist {
                        Name = Path.GetFileNameWithoutExtension(dlg.FileName),
                        Tracks = tracks
                    };
                    library.Playlists.Add(pl);
                    SaveLibraryQuiet();
                    PopulatePlaylistList();
                    SelectPlaylistAndLoad(library.Playlists.Count - 1);
                }
            }
        }

        private void ExportM3uPlaylist(PlayerPlaylist targetPl = null)
        {
            var pl = targetPl;
            if (pl == null)
            {
                int idx = playlistList.SelectedIndex;
                if (idx < 0 || idx >= library.Playlists.Count) return;
                pl = library.Playlists[idx];
            }
            using (var dlg = new SaveFileDialog())
            {
                dlg.Filter = "M3U8 Playlist (*.m3u8)|*.m3u8";
                dlg.FileName = pl.Name + ".m3u8";
                if (dlg.ShowDialog(FindForm()) == DialogResult.OK)
                    PlayerLibraryStore.SaveM3u(dlg.FileName, pl.Tracks);
            }
        }

        private void DeleteSelectedPlaylist(int explicitIdx = -1)
        {
            int idx = explicitIdx >= 0 ? explicitIdx : playlistList.SelectedIndex;
            if (idx < 0 || idx >= library.Playlists.Count) return;
            library.Playlists.RemoveAt(idx);
            library.EnsureDefaults();
            SaveLibraryQuiet();
            PopulatePlaylistList();
            if (library.LeftTab == 1 && playlistList.SelectedIndex >= 0 && playlistList.SelectedIndex < library.Playlists.Count)
                LoadPlaylistTracks(library.Playlists[playlistList.SelectedIndex]);
        }

        private ToolStripMenuItem BuildAddToPlaylistSubmenu(string label, List<string> filePaths, string suggestedNewName, PlayerPlaylist excludePlaylist = null)
        {
            var addMenu = new ToolStripMenuItem(label);
            int addedCount = 0;
            foreach (var pl in library.Playlists)
            {
                if (pl == excludePlaylist) continue;
                var targetPl = pl;
                var sub = new ToolStripMenuItem(targetPl.Name + " (" + targetPl.Tracks.Count.ToString(CultureInfo.InvariantCulture) + ")");
                sub.Click += (s, e) => AddTracksToPlaylist(targetPl, filePaths);
                addMenu.DropDownItems.Add(sub);
                addedCount++;
            }
            if (addedCount > 0) addMenu.DropDownItems.Add(new ToolStripSeparator());
            var createItem = new ToolStripMenuItem(L10n.T("+ 新しいプレイリストを作成して追加...", "+ New Playlist & Add..."));
            createItem.Click += (s, e) => CreatePlaylistWithTracks(filePaths, suggestedNewName);
            addMenu.DropDownItems.Add(createItem);
            return addMenu;
        }

        private void ShowAlbumContextMenu(AlbumGroup ag, Point screenPt)
        {
            if (ag == null || ag.Tracks.Count == 0) return;
            popupMenu.Items.Clear();

            var playItem = new ToolStripMenuItem(L10n.T("▶ アルバムを再生", "▶ Play Album"));
            playItem.Enabled = !externalDriverLocked;
            playItem.Click += (s, e) => PlayFromList(ag.Tracks, 0);
            popupMenu.Items.Add(playItem);

            var paths = ag.Tracks.Select(t => t.FilePath).ToList();
            popupMenu.Items.Add(BuildAddToPlaylistSubmenu(
                L10n.T("プレイリストに追加 (" + paths.Count.ToString(CultureInfo.InvariantCulture) + " 曲)", "Add Album to Playlist (" + paths.Count.ToString(CultureInfo.InvariantCulture) + ")"),
                paths, ag.Album));

            popupMenu.Show(screenPt);
        }

        private void ShowTrackContextMenu(PlayerTrack track, int idx, bool fromDetail, Point screenPt)
        {
            if (track == null) return;
            popupMenu.Items.Clear();

            var playItem = new ToolStripMenuItem(L10n.T("▶ 再生", "▶ Play"));
            playItem.Enabled = !externalDriverLocked;
            playItem.Click += (s, e) => {
                if (fromDetail && idx >= 0 && idx < detailTracks.Count) PlayFromList(detailTracks, idx);
                else if (!fromDetail && idx >= 0 && idx < groupedFlatTracks.Count) PlayFromList(groupedFlatTracks, idx);
            };
            popupMenu.Items.Add(playItem);

            popupMenu.Items.Add(BuildAddToPlaylistSubmenu(
                L10n.T("プレイリストに追加", "Add to Playlist"),
                new List<string> { track.FilePath }, track.Album));

            popupMenu.Show(screenPt);
        }

        private void ShowPlaylistContextMenu(PlayerPlaylist pl, int plIdx, Point screenPt)
        {
            if (pl == null) return;
            popupMenu.Items.Clear();

            var playItem = new ToolStripMenuItem(L10n.T("▶ プレイリストを再生", "▶ Play Playlist"));
            playItem.Enabled = !externalDriverLocked && pl.Tracks.Count > 0;
            playItem.Click += (s, e) => {
                if (library.LeftTab != 1) SwitchLeftTab(1);
                playlistList.SelectedIndex = plIdx;
                var list = pl.Tracks.Where(p => File.Exists(p)).Select(p => AudioTagReader.ReadTrack(p)).ToList();
                if (list.Count > 0) PlayFromList(list, 0);
            };
            popupMenu.Items.Add(playItem);

            var editItem = new ToolStripMenuItem(L10n.T("曲・順序を編集", "Edit Tracks & Order"));
            editItem.Click += (s, e) => {
                if (library.LeftTab != 1) SwitchLeftTab(1);
                SelectPlaylistAndLoad(plIdx);
                SetPlaylistEditMode(true);
                playlistEditor.Focus();
            };
            popupMenu.Items.Add(editItem);

            var renameItem = new ToolStripMenuItem(L10n.T("名前を変更...", "Rename..."));
            renameItem.Click += (s, e) => RenamePlaylist(pl);
            popupMenu.Items.Add(renameItem);

            var exportItem = new ToolStripMenuItem(L10n.T("M3U8として保存...", "Export M3U8..."));
            exportItem.Click += (s, e) => ExportM3uPlaylist(pl);
            popupMenu.Items.Add(exportItem);

            popupMenu.Items.Add(new ToolStripSeparator());

            var delItem = new ToolStripMenuItem(L10n.T("プレイリストを削除", "Delete Playlist"));
            delItem.Click += (s, e) => DeleteSelectedPlaylist(plIdx);
            popupMenu.Items.Add(delItem);

            popupMenu.Show(screenPt);
        }

        private void ShowPlaylistTrackContextMenu(PlayerTrack track, int idx, Point screenPt)
        {
            if (track == null || activePlaylist == null) return;
            popupMenu.Items.Clear();

            var playItem = new ToolStripMenuItem(L10n.T("▶ 再生", "▶ Play"));
            playItem.Enabled = !externalDriverLocked;
            playItem.Click += (s, e) => PlayFromList(playlistEditorTracks, idx);
            popupMenu.Items.Add(playItem);

            popupMenu.Items.Add(new ToolStripSeparator());

            if (playlistEditMode)
            {
                var upItem = new ToolStripMenuItem(L10n.T("ひとつ上へ移動", "Move Up"));
                upItem.Enabled = idx > 0;
                upItem.Click += (s, e) => MovePlaylistTrack(idx, idx - 1);
                popupMenu.Items.Add(upItem);

                var downItem = new ToolStripMenuItem(L10n.T("ひとつ下へ移動", "Move Down"));
                downItem.Enabled = idx >= 0 && idx < playlistEditorTracks.Count - 1;
                downItem.Click += (s, e) => MovePlaylistTrack(idx, idx + 1);
                popupMenu.Items.Add(downItem);
            }
            else
            {
                var editOrderItem = new ToolStripMenuItem(L10n.T("曲・順序を編集", "Edit Tracks & Order"));
                editOrderItem.Click += (s, e) => {
                    SetPlaylistEditMode(true);
                    playlistEditor.Focus();
                };
                popupMenu.Items.Add(editOrderItem);
            }

            popupMenu.Items.Add(BuildAddToPlaylistSubmenu(
                L10n.T("別のプレイリストに追加", "Add to Another Playlist"),
                new List<string> { track.FilePath }, track.Album, activePlaylist));

            popupMenu.Items.Add(new ToolStripSeparator());

            var remItem = new ToolStripMenuItem(L10n.T("プレイリストから削除", "Remove from Playlist"));
            remItem.Click += (s, e) => RemovePlaylistTrackAt(idx);
            popupMenu.Items.Add(remItem);

            popupMenu.Show(screenPt);
        }

        // ---- Library Grouping (Albums / Tracks / Artists) ----
        private void SetSourceTracks(List<PlayerTrack> tracks, string sourceName, bool truncated = false)
        {
            selectedDetailAlbum = null;
            if (thumbCts != null) { thumbCts.Cancel(); thumbCts.Dispose(); thumbCts = null; }
            foreach (var ag in albumGroups)
            {
                if (ag.Thumb != null) { ag.Thumb.Dispose(); ag.Thumb = null; }
            }
            sourceTracks.Clear();
            sourceTracks.AddRange(tracks);
            lastSourceName = sourceName ?? "";
            string countText = tracks.Count.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " tracks");
            if (truncated)
                countText += L10n.T("（上限・詳細設定で撤廃可）", " (limit; removable in Settings)");
            SetSourceInfoText(lastSourceName + " · " + countText);

            albumGroups.Clear();
            var byAlbum = new Dictionary<string, AlbumGroup>(StringComparer.CurrentCultureIgnoreCase);
            foreach (var t in sourceTracks)
            {
                string key = t.Album;
                AlbumGroup grp;
                if (!byAlbum.TryGetValue(key, out grp))
                {
                    grp = new AlbumGroup { Album = t.Album, Artist = t.Artist };
                    byAlbum[key] = grp;
                    albumGroups.Add(grp);
                }
                if (t.SampleRate >= 88200 || t.BitDepth >= 24 || t.Codec.StartsWith("DSD", StringComparison.OrdinalIgnoreCase))
                    grp.IsHiRes = true;
                grp.Tracks.Add(t);
            }
            foreach (var g in albumGroups)
                g.Tracks.Sort((a, b) => a.TrackNumber != b.TrackNumber ? a.TrackNumber.CompareTo(b.TrackNumber) : StringComparer.CurrentCultureIgnoreCase.Compare(a.FilePath, b.FilePath));
            albumGroups.Sort((a, b) => StringComparer.CurrentCultureIgnoreCase.Compare(a.Album, b.Album));

            artistGroups.Clear();
            var byArtist = new Dictionary<string, ArtistGroup>(StringComparer.CurrentCultureIgnoreCase);
            foreach (var t in sourceTracks)
            {
                ArtistGroup grp;
                if (!byArtist.TryGetValue(t.Artist, out grp))
                {
                    grp = new ArtistGroup { Artist = t.Artist };
                    byArtist[t.Artist] = grp;
                    artistGroups.Add(grp);
                }
                grp.Tracks.Add(t);
            }
            foreach (var ag in artistGroups)
                ag.AlbumCount = ag.Tracks.Select(x => x.Album).Distinct(StringComparer.CurrentCultureIgnoreCase).Count();
            artistGroups.Sort((a, b) => StringComparer.CurrentCultureIgnoreCase.Compare(a.Artist, b.Artist));

            UpdateBrowseVisibility();
            RebuildBrowseLists();
            LoadAlbumThumbnailsAsync(albumGroups.ToList());
        }

        private async void LoadAlbumThumbnailsAsync(List<AlbumGroup> groups)
        {
            if (thumbCts != null) { thumbCts.Cancel(); thumbCts.Dispose(); }
            thumbCts = new CancellationTokenSource();
            var ct = thumbCts.Token;
            int dirty = 0;
            try
            {
                foreach (var g in groups)
                {
                    if (IsDisposed || ct.IsCancellationRequested) return;
                    if (g.Tracks.Count == 0) continue;
                    var candPaths = new List<string>(3);
                    candPaths.Add(g.Tracks[0].FilePath);
                    if (g.Tracks.Count > 1) candPaths.Add(g.Tracks[g.Tracks.Count / 2].FilePath);
                    if (g.Tracks.Count > 2) candPaths.Add(g.Tracks[g.Tracks.Count - 1].FilePath);
                    Bitmap bmp = null;
                    try
                    {
                        bmp = await Task.Run(() => {
                            for (int i = 0; i < candPaths.Count; i++)
                            {
                                if (ct.IsCancellationRequested) return null;
                                var loaded = AudioTagReader.LoadCoverArt(candPaths[i], 220);
                                if (loaded != null) return loaded;
                            }
                            return null;
                        });
                    }
                    catch (Exception) { bmp = null; }
                    if (IsDisposed || ct.IsCancellationRequested)
                    {
                        if (bmp != null) bmp.Dispose();
                        return;
                    }
                    if (bmp != null)
                    {
                        if (!albumGroups.Contains(g)) { bmp.Dispose(); return; }
                        if (g.Thumb != null) g.Thumb.Dispose();
                        g.Thumb = bmp;
                        dirty++;
                        if (dirty >= 4)
                        {
                            dirty = 0;
                            if (albumTileGrid.Visible) albumTileGrid.Invalidate();
                            if (groupedTrackList.Visible) groupedTrackList.Invalidate();
                        }
                    }
                }
                if (dirty > 0 && !IsDisposed && !ct.IsCancellationRequested)
                {
                    if (albumTileGrid.Visible) albumTileGrid.Invalidate();
                    if (groupedTrackList.Visible) groupedTrackList.Invalidate();
                }
            }
            catch (Exception) { }
        }

        private void RebuildBrowseLists()
        {
            albumTileGrid.SetAlbums(albumGroups, true);

            artistList.BeginUpdate();
            try
            {
                artistList.Items.Clear();
                foreach (var ar in artistGroups) artistList.Items.Add(ar);
                if (artistList.Items.Count > 0) artistList.SelectedIndex = 0;
            }
            finally { artistList.EndUpdate(); }

            RefreshGroupedTracks();
        }

        private void RefreshGroupedTracks()
        {
            groupedRows.Clear();
            groupedFlatTracks.Clear();

            IEnumerable<AlbumGroup> targetAlbums = albumGroups;
            if (library.ViewMode == 2)
            {
                int idx = artistList.SelectedIndex;
                if (idx >= 0 && idx < artistGroups.Count)
                {
                    string artist = artistGroups[idx].Artist;
                    targetAlbums = albumGroups.Where(g => g.Tracks.Any(t => String.Equals(t.Artist, artist, StringComparison.CurrentCultureIgnoreCase)));
                }
                else
                {
                    targetAlbums = Enumerable.Empty<AlbumGroup>();
                }
            }

            foreach (var ag in targetAlbums)
            {
                groupedRows.Add(new GroupedRow { IsHeader = true, Album = ag, TrackIndexInFlat = -1 });
                foreach (var t in ag.Tracks)
                {
                    if (library.ViewMode == 2)
                    {
                        int idx = artistList.SelectedIndex;
                        if (idx >= 0 && idx < artistGroups.Count &&
                            !String.Equals(t.Artist, artistGroups[idx].Artist, StringComparison.CurrentCultureIgnoreCase))
                            continue;
                    }
                    int flatIdx = groupedFlatTracks.Count;
                    groupedFlatTracks.Add(t);
                    groupedRows.Add(new GroupedRow { IsHeader = false, Album = ag, Track = t, TrackIndexInFlat = flatIdx });
                }
            }

            groupedTrackList.BeginUpdate();
            try
            {
                groupedTrackList.Items.Clear();
                if (groupedRows.Count > 0)
                    groupedTrackList.Items.AddRange(groupedRows.Cast<object>().ToArray());
            }
            finally { groupedTrackList.EndUpdate(); }
        }

        // ---- Playback State Machine ----
        internal void SetExternalDriverRunning(bool running)
        {
            externalDriverLocked = running;
            if (driverLockBanner != null)
            {
                driverLockBanner.Visible = running;
                if (outerLayout != null)
                {
                    float sc = 1f;
                    try { using (var g = CreateGraphics()) sc = AurallisTheme.DpiScale(g); } catch { }
                    outerLayout.RowStyles[0] = new RowStyle(SizeType.Absolute, running ? AurallisTheme.S(42f, sc) : 0f);
                }
            }
            playAllBtn.Enabled = !running;
            detailPlayAlbumBtn.Enabled = !running;
            playPauseBtn.Enabled = !running;
            prevBtn.Enabled = !running;
            nextBtn.Enabled = !running;
            stopBtn.Enabled = !running;
            if (running)
            {
                SpectrumDisplay.StateKind = "idle";
                SpectrumDisplay.Reset();
            }
            UpdateNowPlayingLabels();
        }

        private void PlayFromList(List<PlayerTrack> list, int index)
        {
            if (externalDriverLocked || list == null || index < 0 || index >= list.Count) return;
            playQueue.Clear();
            playQueue.AddRange(list);
            playQueueIndex = index;
            StartTrack(playQueue[playQueueIndex]);
        }

        private void StartTrack(PlayerTrack track)
        {
            if (externalDriverLocked) return;
            if (track == null || !File.Exists(track.FilePath)) return;
            currentTrack = track;
            isPlaying = true;
            isPaused = false;
            playPauseBtn.IsPlayingState = true;
            seekBar.SetProgress(0.0, track.DurationSec);
            timeElapsedLabel.Text = "00:00";
            timeTotalLabel.Text = PlayerTrack.FormatTime(track.DurationSec);
            UpdateNowPlayingLabels();
            detailTrackList.Invalidate();
            groupedTrackList.Invalidate();
            playlistEditor.Invalidate();
            LoadNowPlayingCoverAsync(track.FilePath);
            if (onPlayFile != null) onPlayFile(track.FilePath);
        }

        private async void LoadNowPlayingCoverAsync(string path)
        {
            try
            {
                var bmp = await Task.Run(() => AudioTagReader.LoadCoverArt(path, 256));
                if (IsDisposed) { if (bmp != null) bmp.Dispose(); return; }
                if (currentTrack == null || !String.Equals(currentTrack.FilePath, path, StringComparison.OrdinalIgnoreCase))
                {
                    if (bmp != null) bmp.Dispose();
                    return;
                }
                jacketBox.SetArtwork(bmp);
            }
            catch (Exception) { }
        }

        private void TogglePlayPause()
        {
            if (externalDriverLocked) return;
            if (isPlaying)
            {
                isPlaying = false;
                isPaused = true;
                playPauseBtn.IsPlayingState = false;
                UpdateNowPlayingLabels();
                if (onPause != null) onPause();
            }
            else if (isPaused && currentTrack != null)
            {
                isPlaying = true;
                isPaused = false;
                playPauseBtn.IsPlayingState = true;
                UpdateNowPlayingLabels();
                if (onResume != null) onResume();
            }
            else if (library.LeftTab == 1 && playlistEditorTracks.Count > 0)
            {
                PlayFromList(playlistEditorTracks, 0);
            }
            else if (library.ViewMode == 0 && selectedDetailAlbum != null && detailTracks.Count > 0)
            {
                int idx = Math.Max(0, detailTrackList.SelectedIndex);
                PlayFromList(detailTracks, idx);
            }
            else if (groupedFlatTracks.Count > 0)
            {
                PlayFromList(groupedFlatTracks, 0);
            }
            else if (sourceTracks.Count > 0)
            {
                PlayFromList(sourceTracks, 0);
            }
        }

        private void StopPlaybackInternal()
        {
            isPlaying = false;
            isPaused = false;
            playPauseBtn.IsPlayingState = false;
            seekBar.SetProgress(0.0, currentTrack != null ? currentTrack.DurationSec : 0.0);
            timeElapsedLabel.Text = "00:00";
            UpdateNowPlayingLabels();
            if (onStopPlayback != null) onStopPlayback();
        }

        private void PlayPrevious()
        {
            if (playQueue.Count == 0) return;
            playQueueIndex = (playQueueIndex - 1 + playQueue.Count) % playQueue.Count;
            StartTrack(playQueue[playQueueIndex]);
        }

        private void PlayNext(bool manual)
        {
            if (playQueue.Count == 0) return;
            if (!manual && library.RepeatMode == 2 && currentTrack != null)
            {
                StartTrack(currentTrack);
                return;
            }
            if (library.Shuffle && playQueue.Count > 1)
            {
                int next = playQueueIndex;
                for (int tries = 0; tries < 6 && next == playQueueIndex; tries++)
                    next = rng.Next(playQueue.Count);
                playQueueIndex = next;
                StartTrack(playQueue[playQueueIndex]);
                return;
            }
            int nextIdx = playQueueIndex + 1;
            if (nextIdx >= playQueue.Count)
            {
                if (library.RepeatMode == 1 || manual) nextIdx = 0;
                else
                {
                    isPlaying = false;
                    isPaused = false;
                    playPauseBtn.IsPlayingState = false;
                    UpdateNowPlayingLabels();
                    return;
                }
            }
            playQueueIndex = nextIdx;
            StartTrack(playQueue[playQueueIndex]);
        }

        // ---- Host <-> Player Sync Hooks ----
        internal string CurrentTrackHeadline()
        {
            if (currentTrack == null) return "";
            return currentTrack.Title;
        }

        internal void OnEngineTrackOpened(int sr, int ch, int bits, double durSec, string codec)
        {
            if (currentTrack != null)
            {
                if (sr > 0) currentTrack.SampleRate = sr;
                if (bits > 0 && currentTrack.BitDepth == 0) currentTrack.BitDepth = bits;
                if (durSec > 0.0) currentTrack.DurationSec = durSec;
                if (!String.IsNullOrEmpty(codec) && String.IsNullOrEmpty(currentTrack.Codec)) currentTrack.Codec = codec;
            }
            seekBar.SetProgress(0.0, durSec);
            timeTotalLabel.Text = PlayerTrack.FormatTime(durSec);
            UpdateNowPlayingLabels();
        }

        internal void OnEnginePosition(double posSec, double durSec, bool playingFlag)
        {
            seekBar.SetProgress(posSec, durSec);
            timeElapsedLabel.Text = PlayerTrack.FormatTime(posSec);
            if (durSec > 0.0) timeTotalLabel.Text = PlayerTrack.FormatTime(durSec);
            if (playingFlag && !isPaused) isPlaying = true;
            playPauseBtn.IsPlayingState = isPlaying;
        }

        internal void OnEngineTrackEof()
        {
            PlayNext(false);
        }

        internal void OnEnginePlayError(string msg)
        {
            isPlaying = false;
            isPaused = false;
            playPauseBtn.IsPlayingState = false;
            npStatusLabel.ForeColor = AurallisTheme.Amber;
            npStatusLabel.Text = msg ?? L10n.T("再生エラー", "Playback error");
        }

        internal void OnEngineStopped()
        {
            isPlaying = false;
            isPaused = false;
            playPauseBtn.IsPlayingState = false;
            liveSpeedSummary = "";
            SpectrumDisplay.StateKind = "idle";
            SpectrumDisplay.Reset();
            UpdateNowPlayingLabels();
        }

        internal void UpdateOutputSummary(string outputText, string stateKind, double speedX)
        {
            liveOutputSummary = outputText ?? "";
            liveSpeedSummary = (stateKind == "playing" && speedX > 0.0)
                ? String.Format(CultureInfo.InvariantCulture, " · {0:0.00}x", speedX)
                : "";
            SpectrumDisplay.StateKind = stateKind ?? "idle";
            UpdateNowPlayingLabels();
        }

        internal void SyncVolumeFromHost()
        {
            double db = getVolumeDb != null ? getVolumeDb() : -3.0;
            bool m = getMuted != null && getMuted();
            syncingVol = true;
            try
            {
                volKnob.SetValueSilent(db);
                volKnob.AccentColor = m ? AurallisTheme.Amber : AurallisTheme.Gold;
            }
            finally { syncingVol = false; }
            volReadout.Text = m ? "MUTE" : (Math.Abs(db) < 0.05 ? "0.0 dB" : db.ToString("0.0", CultureInfo.InvariantCulture) + " dB");
            volReadout.ForeColor = m ? AurallisTheme.Amber : AurallisTheme.GoldBright;
            volMuteBtn.IsAlert = m;
            volMuteBtn.Text = m ? L10n.T("解除", "Unmute") : L10n.T("ミュート", "Mute");
        }

        private void UpdateNowPlayingLabels()
        {
            if (currentTrack == null)
            {
                npTitleLabel.Text = L10n.T("曲を選択して再生", "Select a track to play");
                npArtistAlbumLabel.Text = L10n.T("アルバムをクリック、またはファイルをドロップ", "Click an album below or drop audio files");
                npFormatLabel.Text = String.IsNullOrEmpty(liveOutputSummary) ? "FP64 DIRECT" : ("→ " + liveOutputSummary);
                npStatusLabel.ForeColor = AurallisTheme.TextMuted;
                npStatusLabel.Text = L10n.T("停止中", "Stopped");
                return;
            }
            npTitleLabel.Text = currentTrack.Title;
            npArtistAlbumLabel.Text = currentTrack.Artist + " — " + currentTrack.Album;
            string badge = currentTrack.FormatBadge();
            npFormatLabel.Text = String.IsNullOrEmpty(liveOutputSummary) ? badge : (badge + "  →  " + liveOutputSummary);
            if (isPlaying)
            {
                npStatusLabel.ForeColor = AurallisTheme.Emerald;
                npStatusLabel.Text = L10n.T("再生中", "Playing") + liveSpeedSummary;
            }
            else if (isPaused)
            {
                npStatusLabel.ForeColor = AurallisTheme.Amber;
                npStatusLabel.Text = L10n.T("一時停止", "Paused");
            }
            else
            {
                npStatusLabel.ForeColor = AurallisTheme.TextMuted;
                npStatusLabel.Text = L10n.T("停止中", "Stopped");
            }
        }

        // ---- Owner-Draw Lists ----
        private void DrawPlaylistItem(object sender, DrawItemEventArgs e)
        {
            if (e.Index < 0 || e.Index >= playlistList.Items.Count) return;
            var g = e.Graphics;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            float sc = AurallisTheme.DpiScale(g);
            var pl = playlistList.Items[e.Index] as PlayerPlaylist;
            if (pl == null) return;
            bool sel = (e.State & DrawItemState.Selected) != 0;

            using (var bg = new SolidBrush(sel ? Color.FromArgb(30, 40, 58) : AurallisTheme.BgOled))
                g.FillRectangle(bg, e.Bounds);
            if (sel)
            {
                using (var acc = new SolidBrush(AurallisTheme.Gold))
                    g.FillRectangle(acc, e.Bounds.Left, e.Bounds.Top + 4, 3, e.Bounds.Height - 8);
            }
            int menuW = AurallisTheme.S(24f, sc);
            int padR = AurallisTheme.S(4f, sc);
            var menuRect = new Rectangle(e.Bounds.Right - padR - menuW, e.Bounds.Top + 1, menuW, Math.Max(8, e.Bounds.Height - 2));
            int cntW = AurallisTheme.S(48f, sc);
            int cntX = menuRect.Left - AurallisTheme.S(4f, sc) - cntW;
            int textX = e.Bounds.Left + AurallisTheme.S(10f, sc);
            int textW = Math.Max(24, cntX - textX - AurallisTheme.S(4f, sc));

            string cnt = pl.Tracks.Count.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " trk");
            TextRenderer.DrawText(g, pl.Name, AurallisTheme.UiBoldFont(8.8f),
                new Rectangle(textX, e.Bounds.Top, textW, e.Bounds.Height),
                sel ? AurallisTheme.GoldBright : AurallisTheme.TextPrimary,
                TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
            TextRenderer.DrawText(g, cnt, AurallisTheme.UiFont(7.8f),
                new Rectangle(cntX, e.Bounds.Top, cntW, e.Bounds.Height),
                AurallisTheme.TextMuted, TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
            DrawKebabDots(g, menuRect, e.Index == playlistHoverMenuIdx, false, sc);
        }

        private void DrawArtistItem(object sender, DrawItemEventArgs e)
        {
            if (e.Index < 0 || e.Index >= artistList.Items.Count) return;
            var g = e.Graphics;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            var ar = artistList.Items[e.Index] as ArtistGroup;
            if (ar == null) return;
            bool sel = (e.State & DrawItemState.Selected) != 0;

            using (var bg = new SolidBrush(sel ? Color.FromArgb(28, 37, 54) : AurallisTheme.BgOled))
                g.FillRectangle(bg, e.Bounds);
            using (var sep = new Pen(Color.FromArgb(22, 29, 42)))
                g.DrawLine(sep, e.Bounds.Left + 6, e.Bounds.Bottom - 1, e.Bounds.Right - 6, e.Bounds.Bottom - 1);
            if (sel)
            {
                using (var acc = new SolidBrush(AurallisTheme.Gold))
                    g.FillRectangle(acc, e.Bounds.Left, e.Bounds.Top + 4, 3, e.Bounds.Height - 8);
            }
            float sc = AurallisTheme.DpiScale(g);
            int cntW = AurallisTheme.S(60f, sc);
            int tx = e.Bounds.Left + AurallisTheme.S(10f, sc);
            int tw = Math.Max(20, e.Bounds.Width - cntW - AurallisTheme.S(16f, sc));
            TextRenderer.DrawText(g, ar.Artist, AurallisTheme.UiBoldFont(8.8f),
                new Rectangle(tx, e.Bounds.Top, tw, e.Bounds.Height),
                sel ? AurallisTheme.GoldBright : AurallisTheme.TextPrimary,
                TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
            string cnt = ar.Tracks.Count.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " trk");
            TextRenderer.DrawText(g, cnt, AurallisTheme.MonoFont(7.6f),
                new Rectangle(e.Bounds.Right - cntW - AurallisTheme.S(6f, sc), e.Bounds.Top, cntW, e.Bounds.Height),
                AurallisTheme.TextMuted, TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
        }

        private void DrawDetailTrackItem(object sender, DrawItemEventArgs e)
        {
            if (e.Index < 0 || e.Index >= detailTrackList.Items.Count) return;
            var t = detailTrackList.Items[e.Index] as PlayerTrack;
            if (t == null) return;
            DrawSingleTrackRow(e.Graphics, e.Bounds, t, e.Index, (e.State & DrawItemState.Selected) != 0, 0, e.Index == detailHoverMenuIdx);
        }

        private void MeasureGroupedRow(object sender, MeasureItemEventArgs e)
        {
            if (e.Index < 0 || e.Index >= groupedRows.Count) return;
            float sc = AurallisTheme.DpiScale(e.Graphics);
            e.ItemHeight = groupedRows[e.Index].IsHeader ? AurallisTheme.S(46f, sc) : AurallisTheme.S(27f, sc);
        }

        private void DrawGroupedRow(object sender, DrawItemEventArgs e)
        {
            if (e.Index < 0 || e.Index >= groupedRows.Count) return;
            var row = groupedRows[e.Index];
            var g = e.Graphics;
            bool sel = (e.State & DrawItemState.Selected) != 0;

            if (row.IsHeader && row.Album != null)
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
                float sc = AurallisTheme.DpiScale(g);
                var ag = row.Album;

                using (var bg = new SolidBrush(sel ? Color.FromArgb(28, 36, 52) : Color.FromArgb(14, 19, 28)))
                    g.FillRectangle(bg, e.Bounds);
                using (var topLine = new Pen(Color.FromArgb(46, 58, 78), 1f))
                    g.DrawLine(topLine, e.Bounds.Left, e.Bounds.Top, e.Bounds.Right, e.Bounds.Top);

                int padY = AurallisTheme.S(5f, sc);
                int th = Math.Max(20, e.Bounds.Height - padY * 2);
                var tr = new Rectangle(e.Bounds.Left + AurallisTheme.S(8f, sc), e.Bounds.Top + padY, th, th);
                if (ag.Thumb != null)
                {
                    g.DrawImage(ag.Thumb, tr);
                }
                else
                {
                    using (var tb = new SolidBrush(Color.FromArgb(22, 28, 40)))
                    using (var tp = new Pen(AurallisTheme.BorderSubtle))
                    {
                        g.FillRectangle(tb, tr);
                        g.DrawRectangle(tp, tr);
                    }
                }
                int menuW = AurallisTheme.S(24f, sc);
                int padR = AurallisTheme.S(4f, sc);
                var menuRect = new Rectangle(e.Bounds.Right - padR - menuW, e.Bounds.Top + 2, menuW, Math.Max(8, e.Bounds.Height - 4));
                int cntW = AurallisTheme.S(64f, sc);
                int cntX = menuRect.Left - AurallisTheme.S(4f, sc) - cntW;
                int tx = tr.Right + AurallisTheme.S(10f, sc);
                int tw = Math.Max(40, cntX - tx - AurallisTheme.S(6f, sc));
                int halfH = e.Bounds.Height / 2;
                TextRenderer.DrawText(g, ag.Album, AurallisTheme.UiBoldFont(9.2f),
                    new Rectangle(tx, e.Bounds.Top + AurallisTheme.S(3f, sc), tw, halfH),
                    AurallisTheme.GoldBright,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
                TextRenderer.DrawText(g, ag.Artist, AurallisTheme.UiFont(7.8f),
                    new Rectangle(tx, e.Bounds.Top + halfH - 1, tw, e.Bounds.Height - halfH),
                    AurallisTheme.TextSecondary,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
                string meta = ag.Tracks.Count.ToString(CultureInfo.InvariantCulture) + L10n.T(" 曲", " trk");
                TextRenderer.DrawText(g, meta, AurallisTheme.MonoFont(7.6f),
                    new Rectangle(cntX, e.Bounds.Top, cntW, e.Bounds.Height),
                    AurallisTheme.TextMuted, TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                DrawKebabDots(g, menuRect, e.Index == groupedHoverMenuIdx, false, sc);
                return;
            }

            if (row.Track != null)
            {
                float sc = AurallisTheme.DpiScale(g);
                DrawSingleTrackRow(g, e.Bounds, row.Track, row.TrackIndexInFlat, sel, AurallisTheme.S(14f, sc), e.Index == groupedHoverMenuIdx);
            }
        }

        private void DrawSingleTrackRow(Graphics g, Rectangle bounds, PlayerTrack t, int fallbackIndex, bool sel, int indentPx, bool menuHovered)
        {
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            bool cur = currentTrack != null && String.Equals(currentTrack.FilePath, t.FilePath, StringComparison.OrdinalIgnoreCase);

            Color bgCol = cur ? Color.FromArgb(24, 38, 36) : (sel ? Color.FromArgb(28, 37, 54) : AurallisTheme.BgOled);
            using (var bg = new SolidBrush(bgCol))
                g.FillRectangle(bg, bounds);
            using (var sep = new Pen(Color.FromArgb(18, 24, 35)))
                g.DrawLine(sep, bounds.Left + indentPx + 4, bounds.Bottom - 1, bounds.Right - 6, bounds.Bottom - 1);

            float sc = AurallisTheme.DpiScale(g);
            int numW = AurallisTheme.S(28f, sc);
            string durTxt = t.DurationSec > 0.0 ? PlayerTrack.FormatTime(t.DurationSec) : "—";
            var durFont = AurallisTheme.MonoFont(7.8f);
            int durW = Math.Max(AurallisTheme.S(44f, sc),
                TextRenderer.MeasureText(g, "00:00", durFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(6f, sc));

            // TuneBrowser-inspired crisp format summary (e.g., "FLAC  96.0kHz  24bit")
            string fmtStr = t.Codec;
            if (t.SampleRate > 0 && t.SampleRate < 1000000)
                fmtStr += "  " + (t.SampleRate / 1000.0).ToString("0.#", CultureInfo.InvariantCulture) + "kHz";
            if (t.BitDepth > 1)
                fmtStr += "  " + t.BitDepth.ToString(CultureInfo.InvariantCulture) + "bit";
            var fmtFont = AurallisTheme.MonoFont(7.4f);
            int fmtW = (bounds.Width > AurallisTheme.S(360f, sc))
                ? Math.Max(AurallisTheme.S(110f, sc), TextRenderer.MeasureText(g, fmtStr, fmtFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPadding).Width + AurallisTheme.S(8f, sc))
                : 0;

            int menuW = AurallisTheme.S(24f, sc);
            int padR = AurallisTheme.S(4f, sc);
            var menuRect = new Rectangle(bounds.Right - padR - menuW, bounds.Top + 1, menuW, Math.Max(8, bounds.Height - 2));
            int durX = menuRect.Left - AurallisTheme.S(4f, sc) - durW;
            int fmtX = durX - AurallisTheme.S(8f, sc) - fmtW;
            int numX = bounds.Left + indentPx + AurallisTheme.S(4f, sc);
            int titleX = numX + numW + AurallisTheme.S(6f, sc);
            int titleW = Math.Max(40, (fmtW > 0 ? fmtX : durX) - titleX - AurallisTheme.S(8f, sc));

            string numTxt = cur ? "▶" : (t.TrackNumber > 0 ? t.TrackNumber.ToString("00", CultureInfo.InvariantCulture) : (fallbackIndex + 1).ToString("00", CultureInfo.InvariantCulture));
            TextRenderer.DrawText(g, numTxt, AurallisTheme.MonoFont(7.8f, cur ? FontStyle.Bold : FontStyle.Regular),
                new Rectangle(numX, bounds.Top, numW, bounds.Height),
                cur ? AurallisTheme.Emerald : AurallisTheme.TextMuted,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);

            TextRenderer.DrawText(g, t.Title, cur ? AurallisTheme.UiBoldFont(8.8f) : AurallisTheme.UiFont(8.8f),
                new Rectangle(titleX, bounds.Top, titleW, bounds.Height),
                cur ? AurallisTheme.Emerald : (sel ? AurallisTheme.GoldBright : AurallisTheme.TextPrimary),
                TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);

            if (fmtW > 0)
            {
                TextRenderer.DrawText(g, fmtStr, fmtFont,
                    new Rectangle(fmtX, bounds.Top, fmtW, bounds.Height),
                    Color.FromArgb(182, 146, 86), TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
            }

            TextRenderer.DrawText(g, durTxt, durFont,
                new Rectangle(durX, bounds.Top, durW, bounds.Height),
                AurallisTheme.TextSecondary, TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);

            DrawKebabDots(g, menuRect, menuHovered, false, sc);
        }

        private void SaveLibraryQuiet()
        {
            try { PlayerLibraryStore.Write(library); }
            catch (Exception) { }
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                ClearPlaylistThumbCache();
                toastTimer.Dispose();
                popupMenu.Dispose();
                if (scanCts != null) { scanCts.Cancel(); scanCts.Dispose(); scanCts = null; }
                if (thumbCts != null) { thumbCts.Cancel(); thumbCts.Dispose(); thumbCts = null; }
            }
            base.Dispose(disposing);
        }

        private string PromptSimpleText(string title, string initial)
        {
            using (var f = new Form())
            {
                f.Text = title;
                f.StartPosition = FormStartPosition.CenterParent;
                f.FormBorderStyle = FormBorderStyle.FixedDialog;
                f.MaximizeBox = false;
                f.MinimizeBox = false;
                f.ShowInTaskbar = false;
                f.ClientSize = new Size(340, 110);
                f.BackColor = AurallisTheme.BgChassis;
                f.ForeColor = AurallisTheme.TextPrimary;
                f.HandleCreated += (s, e) => AurallisTheme.EnableDarkTitleBar(f.Handle);
                var tb = new TextBox {
                    Text = initial ?? "",
                    Location = new Point(16, 18),
                    Width = 308,
                    BackColor = AurallisTheme.BgControl,
                    ForeColor = AurallisTheme.TextPrimary,
                    BorderStyle = BorderStyle.FixedSingle,
                    Font = AurallisTheme.UiFont(9.5f)
                };
                var ok = new DarkButton("Ok", "OK", true) { Location = new Point(156, 62), Size = new Size(80, 30) };
                var cancel = new DarkButton("Cancel", L10n.T("キャンセル", "Cancel"), false) { Location = new Point(244, 62), Size = new Size(80, 30) };
                ok.Click += (s, e) => { f.DialogResult = DialogResult.OK; f.Close(); };
                cancel.Click += (s, e) => { f.DialogResult = DialogResult.Cancel; f.Close(); };
                tb.KeyDown += (s, e) => {
                    if (e.KeyCode == Keys.Enter) { f.DialogResult = DialogResult.OK; f.Close(); e.Handled = true; }
                    else if (e.KeyCode == Keys.Escape) { f.DialogResult = DialogResult.Cancel; f.Close(); e.Handled = true; }
                };
                f.Controls.Add(tb);
                f.Controls.Add(ok);
                f.Controls.Add(cancel);
                return f.ShowDialog(FindForm()) == DialogResult.OK ? tb.Text : null;
            }
        }
    }
}

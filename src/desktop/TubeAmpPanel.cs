using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Globalization;
using System.Windows.Forms;

namespace AurallisCore.Desktop
{
    // Compact rounded pill toggle for Tube Power and Analog Voicing
    internal sealed class TubePillToggle : Control
    {
        private bool isOn;
        private bool isPrimaryAmber;
        private bool hovered;
        private bool pressed;

        internal event EventHandler Toggled;

        internal TubePillToggle(string name, string text, bool primaryAmber)
        {
            Name = name;
            Text = text;
            isPrimaryAmber = primaryAmber;
            DoubleBuffered = true;
            Cursor = Cursors.Hand;
            TabStop = true;
            Font = AurallisTheme.UiBoldFont(8.0f);
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw |
                     ControlStyles.Selectable | ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
        }

        internal bool Checked
        {
            get { return isOn; }
            set
            {
                if (isOn == value) return;
                isOn = value;
                Invalidate();
            }
        }

        protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; pressed = false; Invalidate(); }
        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (e.Button == MouseButtons.Left && Enabled) { pressed = true; Focus(); Invalidate(); }
        }
        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            bool fire = pressed && ClientRectangle.Contains(e.Location) && Enabled;
            pressed = false;
            Invalidate();
            if (fire)
            {
                isOn = !isOn;
                Invalidate();
                var h = Toggled;
                if (h != null) h(this, EventArgs.Empty);
            }
        }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if ((e.KeyCode == Keys.Space || e.KeyCode == Keys.Enter) && Enabled)
            {
                isOn = !isOn;
                Invalidate();
                var h = Toggled;
                if (h != null) h(this, EventArgs.Empty);
                e.Handled = true;
            }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            float sc = AurallisTheme.DpiScale(g);

            var rect = new RectangleF(0.6f, 0.6f, Width - 1.4f, Height - 1.4f);
            float radius = Math.Min(rect.Height * 0.48f, 12f * sc);

            Color fillCol;
            Color borderCol;
            Color textCol;
            Color dotCol;

            if (!Enabled)
            {
                fillCol = Color.FromArgb(18, 22, 30);
                borderCol = Color.FromArgb(34, 42, 56);
                textCol = AurallisTheme.TextDisabled;
                dotCol = Color.FromArgb(62, 70, 84);
            }
            else if (isOn)
            {
                if (isPrimaryAmber)
                {
                    fillCol = pressed ? Color.FromArgb(72, 46, 20) : (hovered ? Color.FromArgb(68, 44, 18) : Color.FromArgb(56, 36, 16));
                    borderCol = hovered ? AurallisTheme.GoldBright : AurallisTheme.Amber;
                    textCol = AurallisTheme.GoldBright;
                    dotCol = Color.FromArgb(255, 168, 66);
                }
                else
                {
                    fillCol = pressed ? Color.FromArgb(34, 42, 58) : (hovered ? Color.FromArgb(40, 48, 64) : Color.FromArgb(30, 38, 52));
                    borderCol = hovered ? AurallisTheme.GoldBright : AurallisTheme.Gold;
                    textCol = AurallisTheme.GoldBright;
                    dotCol = AurallisTheme.Gold;
                }
            }
            else
            {
                fillCol = pressed ? Color.FromArgb(16, 20, 28) : (hovered ? Color.FromArgb(28, 35, 48) : Color.FromArgb(20, 26, 36));
                borderCol = hovered ? AurallisTheme.BorderControl : AurallisTheme.BorderSubtle;
                textCol = hovered ? AurallisTheme.TextPrimary : AurallisTheme.TextSecondary;
                dotCol = Color.FromArgb(74, 86, 106);
            }

            using (var path = AurallisTheme.RoundedRect(rect, radius))
            using (var fill = new SolidBrush(fillCol))
            using (var pen = new Pen(borderCol, isOn ? 1.25f : 1.0f))
            {
                g.FillPath(fill, path);
                g.DrawPath(pen, path);
            }

            float dotD = Math.Max(5f, 5.5f * sc);
            float dotX = 8f * sc;
            float dotY = (Height - dotD) * 0.5f;
            if (Enabled && isOn)
            {
                using (var halo = new SolidBrush(Color.FromArgb(75, dotCol)))
                    g.FillEllipse(halo, dotX - 2.2f * sc, dotY - 2.2f * sc, dotD + 4.4f * sc, dotD + 4.4f * sc);
            }
            using (var db = new SolidBrush(dotCol))
                g.FillEllipse(db, dotX, dotY, dotD, dotD);

            int textX = (int)Math.Round(dotX + dotD + 5f * sc);
            var textRect = new Rectangle(textX, 0, Math.Max(10, Width - textX - AurallisTheme.S(6f, sc)), Height);
            TextRenderer.DrawText(g, Text ?? "", Font, textRect, textCol,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix | TextFormatFlags.EndEllipsis);
        }
    }

    // Iconic vector visual viewport: switches between 300B SET Tube, KT88 Power Tube, and Pure Class-A Solid-State
    internal sealed class VacuumTubeVisual : Control
    {
        private bool lit;
        private bool bypassed;
        private int visualKind; // 0 = aura-tube-warm (300B SET), 1 = aura-tube-rich (KT88 Power), 2 = aura-classa-pure (Class-A)
        private double glowLevel = 0.5; // 0..1
        private bool hovered;

        internal event EventHandler PowerToggleRequested;

        internal VacuumTubeVisual()
        {
            Name = "VacuumTubeVisual";
            DoubleBuffered = true;
            Cursor = Cursors.Hand;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw |
                     ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
        }

        internal void SetVisualState(bool isLit, bool isBypassed, int kind, double intensity)
        {
            double clamped = Math.Max(0.0, Math.Min(1.0, intensity));
            if (lit == isLit && bypassed == isBypassed && visualKind == kind && Math.Abs(glowLevel - clamped) < 0.005) return;
            lit = isLit;
            bypassed = isBypassed;
            visualKind = kind;
            glowLevel = clamped;
            Invalidate();
        }

        protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; Invalidate(); }
        protected override void OnClick(EventArgs e)
        {
            base.OnClick(e);
            if (!Enabled) return;
            var h = PowerToggleRequested;
            if (h != null) h(this, EventArgs.Empty);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            float sc = AurallisTheme.DpiScale(g);

            int w = Width;
            int h = Height;
            if (w < 24 || h < 48) return;

            bool activeGlow = lit && !bypassed;
            float gFactor = activeGlow ? (float)(0.42 + 0.58 * glowLevel) : 0f;

            // Subtle recessed circular/rounded showcase window behind the tube
            var frameRect = new RectangleF(1f, 1f, w - 2.2f, h - 2.2f);
            using (var framePath = AurallisTheme.RoundedRect(frameRect, 8f * sc))
            {
                using (var bg = new LinearGradientBrush(frameRect,
                    activeGlow ? Color.FromArgb(18, 16, 15) : Color.FromArgb(10, 14, 20),
                    Color.FromArgb(7, 10, 14), 90f))
                    g.FillPath(bg, framePath);

                // Warm ambient bloom behind the glass when ON
                if (activeGlow)
                {
                    float cxG = w * 0.5f;
                    float cyG = h * 0.45f;
                    float radW = w * 0.72f;
                    float radH = h * 0.54f;
                    using (var gp = new GraphicsPath())
                    {
                        gp.AddEllipse(cxG - radW, cyG - radH, radW * 2f, radH * 2f);
                        using (var pgb = new PathGradientBrush(gp))
                        {
                            pgb.CenterColor = Color.FromArgb((int)(85 * gFactor), 255, 148, 52);
                            pgb.SurroundColors = new[] { Color.FromArgb(0, 255, 130, 40) };
                            g.FillPath(pgb, gp);
                        }
                    }
                }

                Color bCol = activeGlow
                    ? Color.FromArgb(hovered ? 160 : 95, visualKind == 2 ? AurallisTheme.Gold : AurallisTheme.Amber)
                    : (hovered ? AurallisTheme.BorderControl : Color.FromArgb(28, 36, 50));
                using (var bPen = new Pen(bCol, 1f))
                    g.DrawPath(bPen, framePath);
            }

            if (visualKind == 2)
            {
                PaintClassASemiconductor(g, w, h, sc, activeGlow, gFactor);
                return;
            }
            if (visualKind == 1)
            {
                PaintPowerTubeRich(g, w, h, sc, activeGlow, gFactor);
                return;
            }

            // Compute classic ST-300B "coke-bottle" glass tube geometry (aura-tube-warm)
            float cx = w * 0.5f;
            float topY = h * 0.06f;
            float baseTopY = h * 0.68f;
            float baseBotY = h * 0.78f;
            float pinBotY = h * 0.82f;
            float bulbH = baseTopY - topY;
            float maxHalfW = Math.Min(w * 0.34f, bulbH * 0.33f);
            float domeHalfW = maxHalfW * 0.54f;
            float waistHalfW = maxHalfW * 0.82f;

            // ST glass silhouette path
            using (var glassPath = new GraphicsPath())
            {
                // Left side from base collar up to top dome
                glassPath.AddBezier(
                    cx - waistHalfW, baseTopY,
                    cx - maxHalfW * 1.08f, baseTopY - bulbH * 0.25f,
                    cx - maxHalfW * 1.05f, topY + bulbH * 0.38f,
                    cx - domeHalfW, topY + bulbH * 0.20f);
                // Top dome curve
                glassPath.AddBezier(
                    cx - domeHalfW, topY + bulbH * 0.20f,
                    cx - domeHalfW * 0.85f, topY,
                    cx + domeHalfW * 0.85f, topY,
                    cx + domeHalfW, topY + bulbH * 0.20f);
                // Right side down to base collar
                glassPath.AddBezier(
                    cx + domeHalfW, topY + bulbH * 0.20f,
                    cx + maxHalfW * 1.05f, topY + bulbH * 0.38f,
                    cx + maxHalfW * 1.08f, baseTopY - bulbH * 0.25f,
                    cx + waistHalfW, baseTopY);
                glassPath.CloseFigure();

                // Glass body subtle fill
                using (var glassFill = new LinearGradientBrush(
                    new RectangleF(cx - maxHalfW, topY, maxHalfW * 2f, bulbH),
                    activeGlow ? Color.FromArgb(46, 240, 175, 105) : Color.FromArgb(30, 120, 148, 188),
                    Color.FromArgb(14, 18, 26), 0f))
                    g.FillPath(glassFill, glassPath);

                // Internal anode plate cylinder (dark metallic graphite)
                float plateW = maxHalfW * 0.96f;
                float plateH = bulbH * 0.44f;
                float plateX = cx - plateW * 0.5f;
                float plateY = topY + bulbH * 0.32f;
                var plateRect = new RectangleF(plateX, plateY, plateW, plateH);
                using (var plateFill = new LinearGradientBrush(plateRect,
                    Color.FromArgb(48, 56, 70), Color.FromArgb(20, 24, 33), 0f))
                using (var platePen = new Pen(activeGlow ? Color.FromArgb(130, 185, 130, 78) : Color.FromArgb(72, 86, 108), 1f))
                {
                    g.FillRectangle(plateFill, plateRect);
                    g.DrawRectangle(platePen, plateRect.X, plateRect.Y, plateRect.Width, plateRect.Height);
                }

                // Mica top & bottom spacer discs
                using (var micaPen = new Pen(Color.FromArgb(90, 155, 170, 195), Math.Max(1f, 1.1f * sc)))
                {
                    g.DrawLine(micaPen, cx - maxHalfW * 0.66f, plateY - 2f * sc, cx + maxHalfW * 0.66f, plateY - 2f * sc);
                    g.DrawLine(micaPen, cx - maxHalfW * 0.66f, plateY + plateH + 2f * sc, cx + maxHalfW * 0.66f, plateY + plateH + 2f * sc);
                }

                // Support rods
                using (var rodPen = new Pen(Color.FromArgb(85, 130, 145, 168), Math.Max(1f, 1.0f * sc)))
                {
                    g.DrawLine(rodPen, cx - plateW * 0.28f, plateY + plateH, cx - plateW * 0.28f, baseTopY);
                    g.DrawLine(rodPen, cx + plateW * 0.28f, plateY + plateH, cx + plateW * 0.28f, baseTopY);
                }

                // Internal tungsten-amber glowing heater/filament core
                float coreY0 = plateY + plateH * 0.14f;
                float coreY1 = plateY + plateH * 0.86f;
                if (activeGlow)
                {
                    // Soft radial filament glow inside glass
                    float fgW = maxHalfW * 0.92f;
                    float fgH = plateH * 0.85f;
                    float fgCy = (coreY0 + coreY1) * 0.5f;
                    using (var fgPath = new GraphicsPath())
                    {
                        fgPath.AddEllipse(cx - fgW, fgCy - fgH, fgW * 2f, fgH * 2f);
                        using (var fgBrush = new PathGradientBrush(fgPath))
                        {
                            fgBrush.CenterColor = Color.FromArgb((int)(205 * gFactor), 255, 162, 62);
                            fgBrush.SurroundColors = new[] { Color.FromArgb(0, 255, 120, 30) };
                            g.FillPath(fgBrush, fgPath);
                        }
                    }

                    // Hot filament glowing V-wire + glowing top/bottom heater tips
                    using (var hotGlow = new Pen(Color.FromArgb((int)(140 * gFactor), 255, 175, 78), Math.Max(3.2f, 3.6f * sc)))
                    using (var hotCore = new Pen(Color.FromArgb((int)(245 * gFactor), 255, 226, 164), Math.Max(1.4f, 1.6f * sc)))
                    {
                        hotGlow.StartCap = LineCap.Round;
                        hotGlow.EndCap = LineCap.Round;
                        hotCore.StartCap = LineCap.Round;
                        hotCore.EndCap = LineCap.Round;
                        g.DrawLine(hotGlow, cx, coreY0, cx, coreY1);
                        g.DrawLine(hotCore, cx, coreY0, cx, coreY1);
                    }
                    float tipR = Math.Max(2.2f, 2.5f * sc);
                    using (var tipB = new SolidBrush(Color.FromArgb((int)(230 * gFactor), 255, 192, 92)))
                    {
                        g.FillEllipse(tipB, cx - tipR, plateY - tipR * 0.9f, tipR * 2f, tipR * 1.8f);
                        g.FillEllipse(tipB, cx - tipR * 0.85f, plateY + plateH - tipR * 0.5f, tipR * 1.7f, tipR * 1.6f);
                    }
                }
                else
                {
                    using (var coldFil = new Pen(Color.FromArgb(75, 100, 118, 142), Math.Max(1.1f, 1.2f * sc)))
                        g.DrawLine(coldFil, cx, coreY0, cx, coreY1);
                }

                // Specular glass highlight arc on the left wall
                using (var specPen = new Pen(Color.FromArgb(activeGlow ? 105 : 70, 235, 245, 255), Math.Max(1.2f, 1.4f * sc)))
                {
                    specPen.StartCap = LineCap.Round;
                    specPen.EndCap = LineCap.Round;
                    g.DrawBezier(specPen,
                        cx - maxHalfW * 0.78f, baseTopY - bulbH * 0.14f,
                        cx - maxHalfW * 0.88f, baseTopY - bulbH * 0.36f,
                        cx - maxHalfW * 0.84f, topY + bulbH * 0.36f,
                        cx - domeHalfW * 0.65f, topY + bulbH * 0.18f);
                }

                // Outer glass rim outline
                using (var rimPen = new Pen(
                    activeGlow ? Color.FromArgb(175, 235, 195, 138) : Color.FromArgb(110, 130, 156, 188),
                    Math.Max(1.15f, 1.2f * sc)))
                    g.DrawPath(rimPen, glassPath);
            }

            // Machined anodized base collar + gold ring trim
            float baseW = waistHalfW * 2.08f;
            var baseRect = new RectangleF(cx - baseW * 0.5f, baseTopY, baseW, baseBotY - baseTopY);
            using (var basePath = AurallisTheme.RoundedRect(baseRect, 2.5f * sc))
            using (var baseFill = new LinearGradientBrush(baseRect,
                Color.FromArgb(52, 60, 76), Color.FromArgb(18, 22, 30), 0f))
            using (var basePen = new Pen(Color.FromArgb(78, 92, 114), 1f))
            {
                g.FillPath(baseFill, basePath);
                g.DrawPath(basePen, basePath);
            }
            using (var goldBand = new Pen(activeGlow ? AurallisTheme.Gold : AurallisTheme.GoldDim, Math.Max(1.2f, 1.3f * sc)))
                g.DrawLine(goldBand, baseRect.X + 2f, baseTopY + 2.5f * sc, baseRect.Right - 2f, baseTopY + 2.5f * sc);

            // Tube pins at bottom
            using (var pinPen = new Pen(activeGlow ? AurallisTheme.GoldDim : Color.FromArgb(62, 72, 90), Math.Max(1.4f, 1.5f * sc)))
            {
                pinPen.StartCap = LineCap.Round;
                pinPen.EndCap = LineCap.Round;
                for (int p = -1; p <= 1; p++)
                {
                    float px = cx + p * (baseW * 0.25f);
                    g.DrawLine(pinPen, px, baseBotY, px, pinBotY);
                }
            }

            // Crisp "SET" engraved badge below tube
            using (var badgeFont = AurallisTheme.MonoFont(6.5f, FontStyle.Bold))
            {
                int by = (int)Math.Round(pinBotY + 3f * sc);
                int bh = Math.Max(10, h - by - AurallisTheme.S(2f, sc));
                TextRenderer.DrawText(g, "SET", badgeFont, new Rectangle(2, by, w - 4, bh),
                    activeGlow ? AurallisTheme.GoldBright : AurallisTheme.TextMuted,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
            }
        }

        // Muscular straight-walled KT88 / Power Pentode tube with silver getter crown & dual heater columns (aura-tube-rich)
        private static void PaintPowerTubeRich(Graphics g, int w, int h, float sc, bool activeGlow, float gFactor)
        {
            float cx = w * 0.5f;
            float topY = h * 0.06f;
            float baseTopY = h * 0.67f;
            float baseBotY = h * 0.79f;
            float pinBotY = h * 0.82f;
            float bulbH = baseTopY - topY;
            float halfW = Math.Min(w * 0.38f, bulbH * 0.36f);
            float shoulderR = halfW * 0.55f;

            // Straight-walled cylindrical power tube silhouette with rounded shoulder crown
            var bulbRect = new RectangleF(cx - halfW, topY, halfW * 2f, bulbH);
            using (var glassPath = new GraphicsPath())
            {
                glassPath.AddArc(bulbRect.X, bulbRect.Y, shoulderR * 2f, shoulderR * 2f, 180, 90);
                glassPath.AddArc(bulbRect.Right - shoulderR * 2f, bulbRect.Y, shoulderR * 2f, shoulderR * 2f, 270, 90);
                glassPath.AddLine(bulbRect.Right, bulbRect.Y + shoulderR, bulbRect.Right, baseTopY);
                glassPath.AddLine(bulbRect.Right, baseTopY, bulbRect.X, baseTopY);
                glassPath.CloseFigure();

                // Glass body tint (warmer copper-amber when ON)
                using (var glassFill = new LinearGradientBrush(bulbRect,
                    activeGlow ? Color.FromArgb(52, 245, 152, 82) : Color.FromArgb(30, 125, 148, 186),
                    Color.FromArgb(14, 18, 26), 0f))
                    g.FillPath(glassFill, glassPath);

                // Distinctive metallic silver getter flash dome at top crown
                var getterRect = new RectangleF(bulbRect.X + 1.2f, bulbRect.Y + 1.2f, bulbRect.Width - 2.4f, shoulderR * 1.15f);
                using (var gClip = new Region(glassPath))
                {
                    var prevClip = g.Clip;
                    g.SetClip(gClip, CombineMode.Intersect);
                    using (var getterFill = new LinearGradientBrush(getterRect,
                        Color.FromArgb(activeGlow ? 118 : 88, 188, 202, 220),
                        Color.FromArgb(0, 90, 100, 120), 90f))
                        g.FillRectangle(getterFill, getterRect);
                    g.Clip = prevClip;
                }

                // Twin heavy-duty ribbed anode boxes side by side
                float plateY = topY + bulbH * 0.25f;
                float plateH = bulbH * 0.50f;
                float boxW = halfW * 0.62f;
                float gap = halfW * 0.16f;
                var leftBox = new RectangleF(cx - gap * 0.5f - boxW, plateY, boxW, plateH);
                var rightBox = new RectangleF(cx + gap * 0.5f, plateY, boxW, plateH);

                using (var plateFill = new LinearGradientBrush(new RectangleF(leftBox.X, plateY, boxW * 2f + gap, plateH),
                    Color.FromArgb(52, 58, 72), Color.FromArgb(18, 22, 30), 0f))
                using (var platePen = new Pen(activeGlow ? Color.FromArgb(145, 210, 138, 76) : Color.FromArgb(74, 88, 110), 1f))
                {
                    g.FillRectangle(plateFill, leftBox);
                    g.DrawRectangle(platePen, leftBox.X, leftBox.Y, leftBox.Width, leftBox.Height);
                    g.FillRectangle(plateFill, rightBox);
                    g.DrawRectangle(platePen, rightBox.X, rightBox.Y, rightBox.Width, rightBox.Height);
                }

                // Horizontal cooling rib lines across twin plates
                using (var ribPen = new Pen(Color.FromArgb(55, 165, 180, 205), 0.85f))
                {
                    for (int r = 1; r <= 3; r++)
                    {
                        float ry = plateY + plateH * (r / 4.0f);
                        g.DrawLine(ribPen, leftBox.X + 1.5f, ry, leftBox.Right - 1.5f, ry);
                        g.DrawLine(ribPen, rightBox.X + 1.5f, ry, rightBox.Right - 1.5f, ry);
                    }
                }

                // Heavy mica top & bottom spacers
                using (var micaPen = new Pen(Color.FromArgb(100, 165, 180, 205), Math.Max(1.1f, 1.2f * sc)))
                {
                    g.DrawLine(micaPen, cx - halfW * 0.82f, plateY - 2f * sc, cx + halfW * 0.82f, plateY - 2f * sc);
                    g.DrawLine(micaPen, cx - halfW * 0.82f, plateY + plateH + 2f * sc, cx + halfW * 0.82f, plateY + plateH + 2f * sc);
                }

                // Dual glowing copper-amber heater columns inside twin plates
                float coreY0 = plateY + plateH * 0.12f;
                float coreY1 = plateY + plateH * 0.88f;
                float lx = leftBox.X + leftBox.Width * 0.5f;
                float rx = rightBox.X + rightBox.Width * 0.5f;
                if (activeGlow)
                {
                    float fgW = halfW * 0.96f;
                    float fgH = plateH * 0.82f;
                    float fgCy = (coreY0 + coreY1) * 0.5f;
                    using (var fgPath = new GraphicsPath())
                    {
                        fgPath.AddEllipse(cx - fgW, fgCy - fgH, fgW * 2f, fgH * 2f);
                        using (var fgBrush = new PathGradientBrush(fgPath))
                        {
                            fgBrush.CenterColor = Color.FromArgb((int)(210 * gFactor), 255, 134, 48);
                            fgBrush.SurroundColors = new[] { Color.FromArgb(0, 245, 102, 26) };
                            g.FillPath(fgBrush, fgPath);
                        }
                    }

                    using (var hotGlow = new Pen(Color.FromArgb((int)(145 * gFactor), 255, 148, 62), Math.Max(2.8f, 3.1f * sc)))
                    using (var hotCore = new Pen(Color.FromArgb((int)(245 * gFactor), 255, 214, 144), Math.Max(1.2f, 1.35f * sc)))
                    {
                        hotGlow.StartCap = LineCap.Round; hotGlow.EndCap = LineCap.Round;
                        hotCore.StartCap = LineCap.Round; hotCore.EndCap = LineCap.Round;
                        g.DrawLine(hotGlow, lx, coreY0, lx, coreY1);
                        g.DrawLine(hotGlow, rx, coreY0, rx, coreY1);
                        g.DrawLine(hotCore, lx, coreY0, lx, coreY1);
                        g.DrawLine(hotCore, rx, coreY0, rx, coreY1);
                    }
                    float tipR = Math.Max(1.9f, 2.1f * sc);
                    using (var tipB = new SolidBrush(Color.FromArgb((int)(225 * gFactor), 255, 178, 82)))
                    {
                        g.FillEllipse(tipB, lx - tipR, plateY - tipR * 0.8f, tipR * 2f, tipR * 1.6f);
                        g.FillEllipse(tipB, rx - tipR, plateY - tipR * 0.8f, tipR * 2f, tipR * 1.6f);
                    }
                }
                else
                {
                    using (var coldFil = new Pen(Color.FromArgb(72, 98, 118, 142), Math.Max(1.0f, 1.1f * sc)))
                    {
                        g.DrawLine(coldFil, lx, coreY0, lx, coreY1);
                        g.DrawLine(coldFil, rx, coreY0, rx, coreY1);
                    }
                }

                // Vertical glass specular highlight on left straight wall
                using (var specPen = new Pen(Color.FromArgb(activeGlow ? 105 : 70, 235, 245, 255), Math.Max(1.2f, 1.4f * sc)))
                {
                    specPen.StartCap = LineCap.Round;
                    specPen.EndCap = LineCap.Round;
                    g.DrawLine(specPen, cx - halfW * 0.78f, topY + shoulderR * 0.9f, cx - halfW * 0.78f, baseTopY - bulbH * 0.10f);
                }

                // Outer glass rim
                using (var rimPen = new Pen(
                    activeGlow ? Color.FromArgb(180, 240, 182, 126) : Color.FromArgb(110, 130, 156, 188),
                    Math.Max(1.15f, 1.2f * sc)))
                    g.DrawPath(rimPen, glassPath);
            }

            // Wide octal bakelite base collar + double gold trim bands
            float baseW = halfW * 2.12f;
            var baseRect = new RectangleF(cx - baseW * 0.5f, baseTopY, baseW, baseBotY - baseTopY);
            using (var basePath = AurallisTheme.RoundedRect(baseRect, 2.5f * sc))
            using (var baseFill = new LinearGradientBrush(baseRect,
                Color.FromArgb(46, 52, 66), Color.FromArgb(16, 20, 28), 0f))
            using (var basePen = new Pen(Color.FromArgb(80, 92, 114), 1f))
            {
                g.FillPath(baseFill, basePath);
                g.DrawPath(basePen, basePath);
            }
            using (var goldBand = new Pen(activeGlow ? AurallisTheme.Gold : AurallisTheme.GoldDim, Math.Max(1.2f, 1.3f * sc)))
            {
                g.DrawLine(goldBand, baseRect.X + 2f, baseTopY + 2.5f * sc, baseRect.Right - 2f, baseTopY + 2.5f * sc);
                g.DrawLine(goldBand, baseRect.X + 2f, baseBotY - 2.5f * sc, baseRect.Right - 2f, baseBotY - 2.5f * sc);
            }

            // Octal guide spigot + pins
            using (var pinPen = new Pen(activeGlow ? AurallisTheme.GoldDim : Color.FromArgb(62, 72, 90), Math.Max(1.3f, 1.4f * sc)))
            {
                pinPen.StartCap = LineCap.Round; pinPen.EndCap = LineCap.Round;
                for (int p = -2; p <= 2; p++)
                {
                    float px = cx + p * (baseW * 0.17f);
                    g.DrawLine(pinPen, px, baseBotY, px, pinBotY);
                }
            }

            // Crisp "POWER" engraved badge below tube
            using (var badgeFont = AurallisTheme.MonoFont(6.5f, FontStyle.Bold))
            {
                int by = (int)Math.Round(pinBotY + 3f * sc);
                int bh = Math.Max(10, h - by - AurallisTheme.S(2f, sc));
                TextRenderer.DrawText(g, "POWER", badgeFont, new Rectangle(2, by, w - 4, bh),
                    activeGlow ? AurallisTheme.GoldBright : AurallisTheme.TextMuted,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
            }
        }

        private static void PaintClassASemiconductor(Graphics g, int w, int h, float sc, bool activeGlow, float gFactor)
        {
            float cx = w * 0.5f;
            float padX = Math.Max(6f * sc, w * 0.13f);
            float topY = h * 0.10f;
            float botY = h * 0.80f;
            float bodyH = botY - topY;
            float bodyW = w - padX * 2f;

            // Machined dark-anodized heatsink chassis block
            var sinkRect = new RectangleF(padX, topY, bodyW, bodyH);
            using (var sinkPath = AurallisTheme.RoundedRect(sinkRect, 4.5f * sc))
            using (var sinkBg = new LinearGradientBrush(sinkRect,
                Color.FromArgb(36, 44, 58), Color.FromArgb(14, 18, 26), 90f))
            using (var sinkPen = new Pen(activeGlow ? Color.FromArgb(145, AurallisTheme.Gold) : Color.FromArgb(64, 78, 98), 1f))
            {
                g.FillPath(sinkBg, sinkPath);
                g.DrawPath(sinkPen, sinkPath);
            }

            // Left & right precision vertical heatsink fins
            float finMargin = 3.2f * sc;
            float finW = Math.Max(2.2f * sc, bodyW * 0.16f);
            int finCount = 6;
            float finStep = (bodyH - finMargin * 2f) / finCount;
            using (var finFill = new SolidBrush(Color.FromArgb(20, 26, 36)))
            using (var finHi = new Pen(activeGlow ? Color.FromArgb(95, AurallisTheme.Gold) : Color.FromArgb(72, 86, 108), 0.9f))
            {
                for (int i = 0; i < finCount; i++)
                {
                    float fy = topY + finMargin + i * finStep + 1.2f * sc;
                    float fh = Math.Max(2f, finStep - 3.0f * sc);
                    g.FillRectangle(finFill, padX + 2f * sc, fy, finW, fh);
                    g.DrawLine(finHi, padX + 2f * sc, fy, padX + 2f * sc + finW, fy);
                    float rx = padX + bodyW - 2f * sc - finW;
                    g.FillRectangle(finFill, rx, fy, finW, fh);
                    g.DrawLine(finHi, rx, fy, rx + finW, fy);
                }
            }

            // Gold discrete PCB bus traces running vertically into the central transistor die
            float dieSize = Math.Min(bodyW * 0.56f, bodyH * 0.38f);
            float dieX = cx - dieSize * 0.5f;
            float dieY = topY + (bodyH - dieSize) * 0.44f;
            Color traceCol = activeGlow ? Color.FromArgb((int)(195 * gFactor), AurallisTheme.GoldBright) : Color.FromArgb(64, 76, 94);
            using (var tracePen = new Pen(traceCol, Math.Max(1.2f, 1.35f * sc)))
            {
                tracePen.StartCap = LineCap.Round;
                tracePen.EndCap = LineCap.Round;
                for (int leg = -1; leg <= 1; leg++)
                {
                    float lx = cx + leg * (dieSize * 0.28f);
                    g.DrawLine(tracePen, lx, topY + 3f * sc, lx, dieY);
                    g.DrawLine(tracePen, lx, dieY + dieSize, lx, botY - 3f * sc);
                }
            }

            // Warm champagne-gold Class-A idle-bias halo around the discrete JFET/MOSFET die
            if (activeGlow)
            {
                float rHalo = dieSize * 1.15f;
                float hCy = dieY + dieSize * 0.5f;
                using (var hp = new GraphicsPath())
                {
                    hp.AddEllipse(cx - rHalo, hCy - rHalo, rHalo * 2f, rHalo * 2f);
                    using (var pgb = new PathGradientBrush(hp))
                    {
                        pgb.CenterColor = Color.FromArgb((int)(160 * gFactor), 245, 200, 110);
                        pgb.SurroundColors = new[] { Color.FromArgb(0, 220, 165, 72) };
                        g.FillPath(pgb, hp);
                    }
                }
            }

            // Central discrete Class-A transistor package (machined ceramic/silicon cap + chamfer)
            var dieRect = new RectangleF(dieX, dieY, dieSize, dieSize);
            using (var diePath = AurallisTheme.RoundedRect(dieRect, 3.5f * sc))
            using (var dieFill = new LinearGradientBrush(dieRect,
                activeGlow ? Color.FromArgb(56, 52, 46) : Color.FromArgb(30, 37, 49),
                Color.FromArgb(14, 18, 26), 45f))
            using (var diePen = new Pen(activeGlow ? AurallisTheme.GoldBright : Color.FromArgb(92, 108, 132), Math.Max(1.2f, 1.3f * sc)))
            {
                g.FillPath(dieFill, diePath);
                g.DrawPath(diePen, diePath);
            }

            // Glowing micro-bias LED jewel inside transistor cap
            float jewelR = Math.Max(2.6f, dieSize * 0.16f);
            float jx = cx;
            float jy = dieY + dieSize * 0.5f;
            if (activeGlow)
            {
                using (var jGlow = new SolidBrush(Color.FromArgb((int)(120 * gFactor), 255, 206, 112)))
                    g.FillEllipse(jGlow, jx - jewelR * 2.0f, jy - jewelR * 2.0f, jewelR * 4.0f, jewelR * 4.0f);
                using (var jCore = new SolidBrush(Color.FromArgb(255, 240, 192)))
                    g.FillEllipse(jCore, jx - jewelR, jy - jewelR, jewelR * 2.0f, jewelR * 2.0f);
            }
            else
            {
                using (var jOff = new SolidBrush(Color.FromArgb(58, 70, 88)))
                    g.FillEllipse(jOff, jx - jewelR, jy - jewelR, jewelR * 2.0f, jewelR * 2.0f);
            }

            // Crisp "CLASS A" engraved badge below heatsink
            using (var badgeFont = AurallisTheme.MonoFont(6.5f, FontStyle.Bold))
            {
                int by = (int)Math.Round(botY + 3f * sc);
                int bh = Math.Max(10, h - by - AurallisTheme.S(2f, sc));
                TextRenderer.DrawText(g, "CLASS A", badgeFont, new Rectangle(2, by, w - 4, bh),
                    activeGlow ? AurallisTheme.GoldBright : AurallisTheme.TextMuted,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
            }
        }
    }

    // Precision compact rotary knob with machined aluminum cap, gold arc, and sweet-spot indicator range
    internal sealed class TubeRotaryKnob : Control
    {
        private const float StartAngleDeg = 135f;
        private const float SweepAngleDeg = 270f;

        private int val;
        private int defaultVal;
        private int sweetMin;
        private int sweetMax;
        private string titleText;
        private string subText;
        private bool lit = true;
        private bool hovered;
        private bool dragging;
        private int dragStartY;
        private int dragStartValue;

        internal event EventHandler ValueChanged;

        internal TubeRotaryKnob(string name, string title, string sub, int defaultValue, int sweetRangeMin, int sweetRangeMax)
        {
            Name = name;
            titleText = title ?? "";
            subText = sub ?? "";
            defaultVal = defaultValue;
            val = defaultValue;
            sweetMin = sweetRangeMin;
            sweetMax = sweetRangeMax;
            DoubleBuffered = true;
            Cursor = Cursors.Hand;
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
                int clamped = Math.Max(0, Math.Min(100, value));
                if (val == clamped) return;
                val = clamped;
                Invalidate();
                var h = ValueChanged;
                if (h != null) h(this, EventArgs.Empty);
            }
        }

        internal void SetValueSilent(int value)
        {
            int clamped = Math.Max(0, Math.Min(100, value));
            if (val == clamped) return;
            val = clamped;
            Invalidate();
        }

        internal void SetLabels(string title, string sub)
        {
            titleText = title ?? "";
            subText = sub ?? "";
            AccessibleName = titleText + (String.IsNullOrEmpty(subText) ? "" : " " + subText);
            Invalidate();
        }

        internal void SetRangeProfile(int defaultValue, int sweetRangeMin, int sweetRangeMax)
        {
            defaultVal = Math.Max(0, Math.Min(100, defaultValue));
            sweetMin = Math.Max(0, Math.Min(100, sweetRangeMin));
            sweetMax = Math.Max(sweetMin, Math.Min(100, sweetRangeMax));
            Invalidate();
        }

        internal bool Lit
        {
            get { return lit; }
            set { if (lit != value) { lit = value; Invalidate(); } }
        }

        protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; Invalidate(); }

        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (!Enabled || e.Button != MouseButtons.Left) return;
            Focus();
            dragging = true;
            dragStartY = e.Y;
            dragStartValue = val;
            Capture = true;
            Cursor = Cursors.SizeNS;
            Invalidate();
        }

        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            if (!dragging || !Enabled) return;
            int dy = dragStartY - e.Y;
            double pxPerStep = (ModifierKeys & Keys.Shift) != 0 ? 4.5 : 2.0;
            int delta = (int)Math.Round(dy / pxPerStep);
            Value = dragStartValue + delta;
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
            if (Enabled) Value = defaultVal;
        }

        protected override void OnMouseWheel(MouseEventArgs e)
        {
            base.OnMouseWheel(e);
            if (!Enabled || e.Delta == 0) return;
            int notches = e.Delta / 120;
            if (notches == 0) notches = e.Delta > 0 ? 1 : -1;
            int step = (ModifierKeys & Keys.Shift) != 0 ? 1 : 2;
            Value = val + notches * step;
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
            int step = (e.Shift) ? 1 : 5;
            if (e.KeyCode == Keys.Up || e.KeyCode == Keys.Right) { Value = val + step; e.Handled = true; }
            else if (e.KeyCode == Keys.Down || e.KeyCode == Keys.Left) { Value = val - step; e.Handled = true; }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            float sc = AurallisTheme.DpiScale(g);

            using (var valFont = AurallisTheme.MonoFont(8.5f, FontStyle.Bold))
            using (var titleFont = AurallisTheme.UiBoldFont(8.2f))
            using (var subFont = AurallisTheme.UiFont(7.2f))
            {
                int valH = AurallisTheme.LineHeight(g, valFont);
                int titleH = AurallisTheme.LineHeight(g, titleFont);
                int subH = String.IsNullOrEmpty(subText) ? 0 : AurallisTheme.LineHeight(g, subFont);
                int footerH = valH + titleH + subH + AurallisTheme.S(2f, sc);

                int dialAvailH = Math.Max(AurallisTheme.S(34f, sc), Height - footerH);
                float side = Math.Min(Width - AurallisTheme.S(4f, sc), dialAvailH);
                float cx = Width * 0.5f;
                float cy = dialAvailH * 0.5f + AurallisTheme.S(2f, sc);
                float outerR = side * 0.44f;
                float arcR = outerR - 3.2f * sc;
                float knobR = Math.Max(8f * sc, arcR - 5.8f * sc);

                double frac = val / 100.0;
                float currentAngleDeg = StartAngleDeg + (float)(frac * SweepAngleDeg);

                // 1. Subtle sweet-spot guide arc along outer perimeter
                if (sweetMax > sweetMin)
                {
                    float sStart = StartAngleDeg + (sweetMin / 100f) * SweepAngleDeg;
                    float sSweep = ((sweetMax - sweetMin) / 100f) * SweepAngleDeg;
                    var sweetRect = new RectangleF(cx - outerR, cy - outerR, outerR * 2f, outerR * 2f);
                    Color sweetCol = lit ? Color.FromArgb(115, AurallisTheme.Emerald) : Color.FromArgb(46, 78, 70);
                    using (var sp = new Pen(sweetCol, Math.Max(1.6f, 1.8f * sc)))
                    {
                        sp.StartCap = LineCap.Round;
                        sp.EndCap = LineCap.Round;
                        g.DrawArc(sp, sweetRect, sStart, sSweep);
                    }
                }

                // Default optimal detent tick
                {
                    double dRad = (StartAngleDeg + (defaultVal / 100.0) * SweepAngleDeg) * Math.PI / 180.0;
                    float r0 = outerR - 1.5f * sc;
                    float r1 = outerR + 2.2f * sc;
                    using (var tp = new Pen(lit ? AurallisTheme.GoldBright : Color.FromArgb(68, 78, 96), Math.Max(1.2f, 1.3f * sc)))
                    {
                        g.DrawLine(tp,
                            cx + (float)(Math.Cos(dRad) * r0), cy + (float)(Math.Sin(dRad) * r0),
                            cx + (float)(Math.Cos(dRad) * r1), cy + (float)(Math.Sin(dRad) * r1));
                    }
                }

                // 2. Recessed arc track
                var arcRect = new RectangleF(cx - arcR, cy - arcR, arcR * 2f, arcR * 2f);
                using (var trackPen = new Pen(Color.FromArgb(24, 31, 44), Math.Max(3.2f, 3.6f * sc)))
                {
                    trackPen.StartCap = LineCap.Round;
                    trackPen.EndCap = LineCap.Round;
                    g.DrawArc(trackPen, arcRect, StartAngleDeg, SweepAngleDeg);
                }

                // 3. Illuminated active arc
                float activeSweep = (float)(frac * SweepAngleDeg);
                if (activeSweep > 0.5f)
                {
                    if (lit && Enabled)
                    {
                        using (var glowPen = new Pen(Color.FromArgb(hovered || dragging ? 72 : 44, AurallisTheme.Amber), Math.Max(6.5f, 7.2f * sc)))
                        {
                            glowPen.StartCap = LineCap.Round;
                            glowPen.EndCap = LineCap.Round;
                            g.DrawArc(glowPen, arcRect, StartAngleDeg, activeSweep);
                        }
                    }
                    Color arcCol = !lit
                        ? Color.FromArgb(64, 76, 96)
                        : ((dragging || hovered) ? AurallisTheme.GoldBright : AurallisTheme.Gold);
                    using (var activePen = new Pen(arcCol, Math.Max(3.0f, 3.3f * sc)))
                    {
                        activePen.StartCap = LineCap.Round;
                        activePen.EndCap = LineCap.Round;
                        g.DrawArc(activePen, arcRect, StartAngleDeg, activeSweep);
                    }
                }

                // 4. Machined aluminum bevel & anodized cap
                var shadowRect = new RectangleF(cx - knobR - 1.5f * sc, cy - knobR + 1.5f * sc, (knobR + 1.5f * sc) * 2f, (knobR + 1.5f * sc) * 2f);
                using (var sh = new SolidBrush(Color.FromArgb(125, 0, 0, 0)))
                    g.FillEllipse(sh, shadowRect);

                var bezelRect = new RectangleF(cx - knobR, cy - knobR, knobR * 2f, knobR * 2f);
                using (var bezelGrad = new LinearGradientBrush(bezelRect,
                    Color.FromArgb(64, 76, 98), Color.FromArgb(18, 22, 31), 55f))
                    g.FillEllipse(bezelGrad, bezelRect);

                float faceR = knobR - 2.1f * sc;
                var faceRect = new RectangleF(cx - faceR, cy - faceR, faceR * 2f, faceR * 2f);
                using (var faceGrad = new LinearGradientBrush(faceRect,
                    dragging ? Color.FromArgb(44, 52, 68) : (hovered ? Color.FromArgb(37, 45, 60) : Color.FromArgb(29, 36, 49)),
                    Color.FromArgb(13, 17, 25), 60f))
                    g.FillEllipse(faceGrad, faceRect);

                if (Enabled && (hovered || dragging || Focused))
                {
                    using (var rim = new Pen(Color.FromArgb(dragging ? 210 : 120, lit ? AurallisTheme.Gold : AurallisTheme.IceBlue), 1.15f))
                        g.DrawEllipse(rim, bezelRect);
                }

                // 5. Pointer line
                double ptrRad = currentAngleDeg * Math.PI / 180.0;
                float p0 = faceR * 0.30f;
                float p1 = faceR * 0.82f;
                Color ptrCol = !lit
                    ? Color.FromArgb(95, 108, 130)
                    : ((dragging || hovered) ? AurallisTheme.GoldBright : AurallisTheme.Gold);
                using (var ptrPen = new Pen(ptrCol, Math.Max(2.0f, 2.2f * sc)))
                {
                    ptrPen.StartCap = LineCap.Round;
                    ptrPen.EndCap = LineCap.Round;
                    g.DrawLine(ptrPen,
                        cx + (float)(Math.Cos(ptrRad) * p0), cy + (float)(Math.Sin(ptrRad) * p0),
                        cx + (float)(Math.Cos(ptrRad) * p1), cy + (float)(Math.Sin(ptrRad) * p1));
                }

                // 6. Value readout + Caption cleanly positioned below dial
                int y = (int)Math.Round(cy + outerR * 0.80f);
                int maxY = Height - (valH + titleH + subH);
                if (y > maxY) y = maxY;
                if (y < dialAvailH - valH) y = Math.Max(0, dialAvailH - AurallisTheme.S(2f, sc));

                string valStr = val.ToString(CultureInfo.InvariantCulture) + "%";
                Color valCol = !lit ? AurallisTheme.TextMuted : ((dragging || hovered) ? AurallisTheme.GoldBright : AurallisTheme.TextPrimary);
                TextRenderer.DrawText(g, valStr, valFont, new Rectangle(0, y, Width, valH), valCol,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
                y += valH;

                Color titleCol = lit ? AurallisTheme.Gold : AurallisTheme.TextSecondary;
                TextRenderer.DrawText(g, titleText, titleFont, new Rectangle(0, y, Width, titleH), titleCol,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix | TextFormatFlags.EndEllipsis);
                y += titleH;

                if (subH > 0)
                {
                    TextRenderer.DrawText(g, subText, subFont, new Rectangle(0, y, Width, subH), AurallisTheme.TextMuted,
                        TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix | TextFormatFlags.EndEllipsis);
                }
            }
        }
    }

    // Complete embedded Vacuum Tube Amplifier Stage module placed in HOME Sound Control
    internal sealed class TubeAmpDeckPanel : Panel
    {
        private readonly ToolTip tips = new ToolTip { AutoPopDelay = 9000, InitialDelay = 350, ReshowDelay = 150 };
        private readonly VacuumTubeVisual tubeVisual = new VacuumTubeVisual();
        private readonly DarkComboBox modeBox = new DarkComboBox("TubeMode");
        private readonly TubePillToggle voicingToggle = new TubePillToggle("TubeVoicing", "", false);
        private readonly TubePillToggle powerToggle = new TubePillToggle("TubePower", "", true);
        private readonly TubeRotaryKnob driveKnob = new TubeRotaryKnob("TubeDrive", "TUBE", "", 45, 30, 65);
        private readonly TubeRotaryKnob ironKnob = new TubeRotaryKnob("TubeIron", "IRON", "", 40, 25, 60);
        private readonly TubeRotaryKnob harmonicKnob = new TubeRotaryKnob("TubeHarmonic", "H2↔H3", "", 50, 40, 60);

        private bool populating;
        private bool ampEnabled;
        private bool savedVoicing = true;
        private bool lowRateBypass;
        private string activeMode = "aura-tube-warm";
        private string headerTitle = "Aurallis Organic Engine";
        private string bypassBadge = "";
        private string hintText = "";

        internal event EventHandler SettingsChanged;

        internal TubeAmpDeckPanel()
        {
            Name = "TubeAmpDeckPanel";
            DoubleBuffered = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                     ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            BackColor = AurallisTheme.BgCard;

            modeBox.Dock = DockStyle.None;
            modeBox.Font = AurallisTheme.UiFont(9.2f);
            modeBox.ItemHeight = 23;

            Controls.Add(tubeVisual);
            Controls.Add(modeBox);
            Controls.Add(voicingToggle);
            Controls.Add(powerToggle);
            Controls.Add(driveKnob);
            Controls.Add(ironKnob);
            Controls.Add(harmonicKnob);

            tubeVisual.PowerToggleRequested += (s, e) => {
                powerToggle.Checked = !powerToggle.Checked;
                OnPowerChanged();
            };
            powerToggle.Toggled += (s, e) => OnPowerChanged();
            voicingToggle.Toggled += (s, e) => {
                if (!powerToggle.Checked) return;
                savedVoicing = voicingToggle.Checked;
                OnUserChanged();
            };
            modeBox.SelectedIndexChanged += (s, e) => {
                if (populating) return;
                OnTopologyChanged();
            };
            driveKnob.ValueChanged += (s, e) => { if (!populating) OnUserChanged(); };
            ironKnob.ValueChanged += (s, e) => { if (!populating) OnUserChanged(); };
            harmonicKnob.ValueChanged += (s, e) => { if (!populating) OnUserChanged(); };

            Resize += (s, e) => PerformDeckLayout();
            Layout += (s, e) => PerformDeckLayout();
            ApplyLanguage();
        }

        protected override void OnEnabledChanged(EventArgs e)
        {
            base.OnEnabledChanged(e);
            voicingToggle.Enabled = Enabled && ampEnabled;
        }

        private void OnPowerChanged()
        {
            ampEnabled = powerToggle.Checked;
            if (ampEnabled)
            {
                voicingToggle.Checked = savedVoicing;
                voicingToggle.Enabled = Enabled;
            }
            else
            {
                voicingToggle.Checked = false;
                voicingToggle.Enabled = false;
            }
            OnUserChanged();
        }

        private static void GetTopologyDefaults(string mode, out int defDrive, out int defIron, out int defHarm,
                                                out int swDMin, out int swDMax, out int swIMin, out int swIMax, out int swHMin, out int swHMax)
        {
            if (String.Equals(mode, "aura-tube-rich", StringComparison.OrdinalIgnoreCase))
            {
                defDrive = 50; defIron = 55; defHarm = 55;
                swDMin = 35; swDMax = 70; swIMin = 35; swIMax = 75; swHMin = 45; swHMax = 65;
            }
            else if (String.Equals(mode, "aura-classa-pure", StringComparison.OrdinalIgnoreCase))
            {
                defDrive = 50; defIron = 35; defHarm = 45;
                swDMin = 35; swDMax = 70; swIMin = 20; swIMax = 55; swHMin = 35; swHMax = 55;
            }
            else
            {
                defDrive = 45; defIron = 40; defHarm = 45;
                swDMin = 30; swDMax = 65; swIMin = 25; swIMax = 60; swHMin = 35; swHMax = 55;
            }
        }

        private void OnTopologyChanged()
        {
            string prevMode = activeMode;
            string nextMode = SelectedMode;
            int pD, pI, pH, d1, d2, i1, i2, h1, h2;
            GetTopologyDefaults(prevMode, out pD, out pI, out pH, out d1, out d2, out i1, out i2, out h1, out h2);
            bool wasAtPrevDefault = (driveKnob.Value == pD && ironKnob.Value == pI && harmonicKnob.Value == pH) ||
                                    (driveKnob.Value == 45 && ironKnob.Value == 40 && harmonicKnob.Value == 50);

            activeMode = nextMode;
            UpdateTopologyPresentation();

            if (wasAtPrevDefault)
            {
                int nD, nI, nH;
                GetTopologyDefaults(nextMode, out nD, out nI, out nH, out d1, out d2, out i1, out i2, out h1, out h2);
                populating = true;
                try
                {
                    driveKnob.SetValueSilent(nD);
                    ironKnob.SetValueSilent(nI);
                    harmonicKnob.SetValueSilent(nH);
                }
                finally { populating = false; }
            }

            OnUserChanged();
        }

        private void UpdateTopologyPresentation()
        {
            bool isClassA = String.Equals(activeMode, "aura-classa-pure", StringComparison.OrdinalIgnoreCase);
            int defD, defI, defH, swD0, swD1, swI0, swI1, swH0, swH1;
            GetTopologyDefaults(activeMode, out defD, out defI, out defH, out swD0, out swD1, out swI0, out swI1, out swH0, out swH1);

            driveKnob.SetRangeProfile(defD, swD0, swD1);
            ironKnob.SetRangeProfile(defI, swI0, swI1);
            harmonicKnob.SetRangeProfile(defH, swH0, swH1);

            if (isClassA)
            {
                driveKnob.SetLabels("BIAS", L10n.T("A級バイアス", "Class-A Bias"));
                ironKnob.SetLabels("BODY", L10n.T("低域密度", "Low Density"));
                harmonicKnob.SetLabels("H2↔H3", L10n.T("倍音バランス", "Harmonics"));
                tips.SetToolTip(driveKnob, L10n.T(
                    "BIAS（純A級バイアス深度）\n緑の帯が推奨範囲（" + swD0 + "〜" + swD1 + "%） · ダブルクリックで最適値 " + defD + "% に戻ります",
                    "BIAS (Pure Class-A Bias Depth)\nGreen arc shows sweet spot (" + swD0 + "–" + swD1 + "%) · Double-click to reset to " + defD + "%"));
                tips.SetToolTip(ironKnob, L10n.T(
                    "BODY（出力段・低域密度）\n30〜400 Hz の中低域の厚みと実体感を付加（推奨 " + swI0 + "〜" + swI1 + "%） · ダブルクリックで最適値 " + defI + "% に戻ります",
                    "BODY (Output Stage Low-Mid Density)\nAdds organic 30–400 Hz body (sweet spot " + swI0 + "–" + swI1 + "%) · Double-click to reset to " + defI + "%"));
            }
            else
            {
                driveKnob.SetLabels("TUBE", L10n.T("艶・ドライブ", "Warmth"));
                ironKnob.SetLabels("IRON", L10n.T("太さ・鉄芯", "Iron Body"));
                harmonicKnob.SetLabels("H2↔H3", L10n.T("倍音バランス", "Harmonics"));
                tips.SetToolTip(driveKnob, L10n.T(
                    "TUBE（三極管ドライブ・艶）\n緑の帯が推奨範囲（" + swD0 + "〜" + swD1 + "%） · ダブルクリックで最適値 " + defD + "% に戻ります",
                    "TUBE (Class-A Triode Drive & Warmth)\nGreen arc shows sweet spot (" + swD0 + "–" + swD1 + "%) · Double-click to reset to " + defD + "%"));
                tips.SetToolTip(ironKnob, L10n.T(
                    "IRON（出力トランス・中低域の太さ）\n30〜400 Hz に鉄芯の厚みと押し出しを付加（推奨 " + swI0 + "〜" + swI1 + "%） · ダブルクリックで最適値 " + defI + "% に戻ります",
                    "IRON (Output Transformer Core Body)\nAdds organic 30–400 Hz magnetic weight (sweet spot " + swI0 + "–" + swI1 + "%) · Double-click to reset to " + defI + "%"));
            }
            tips.SetToolTip(harmonicKnob, L10n.T(
                "H2↔H3（倍音バランス）\n左寄り＝純粋な偶数倍音の艶 / 推奨 " + swH0 + "〜" + swH1 + "% / 右寄り＝3次倍音の立体感と輪郭 · ダブルクリックで最適値 " + defH + "%",
                "H2↔H3 (Harmonic Balance)\nLeft = liquid H2 · Sweet spot " + swH0 + "–" + swH1 + "% · Right = 3D H3 presence · Double-click for " + defH + "%"));
            tips.SetToolTip(tubeVisual, L10n.T(
                "クリックで Aurallis Organic Engine の電源 ON/OFF を切替",
                "Click to toggle Aurallis Organic Engine ON/OFF"));
        }

        internal void ApplyLanguage()
        {
            headerTitle = "Aurallis Organic Engine";
            bypassBadge = L10n.T("PCM<176.4k バイパス", "PCM<176.4k Bypass");
            hintText = L10n.T("ホイール/上下ドラッグ調整 · ダブルクリックで推奨値", "Scroll / Drag · Double-click for optimal");

            string curMode = SelectedMode;
            populating = true;
            try
            {
                modeBox.BeginUpdate();
                try
                {
                    modeBox.Items.Clear();
                    modeBox.Items.Add(new Choice("aura-tube-warm", L10n.T("aura-tube-warm（艶・温かみ）", "aura-tube-warm (Warm SET)")));
                    modeBox.Items.Add(new Choice("aura-tube-rich", L10n.T("aura-tube-rich（太さ・立体感）", "aura-tube-rich (Rich Iron)")));
                    modeBox.Items.Add(new Choice("aura-classa-pure", L10n.T("aura-classa-pure（純A級・高透明）", "aura-classa-pure (Pure Class-A)")));
                    SelectModeSilent(String.IsNullOrEmpty(curMode) ? "aura-tube-warm" : curMode);
                }
                finally { modeBox.EndUpdate(); }
            }
            finally { populating = false; }
            activeMode = SelectedMode;

            UpdateToggleLabels();
            UpdateTopologyPresentation();
            tips.SetToolTip(powerToggle, L10n.T(
                "Aurallis Organic Engine の一括 ON/OFF（OFF時は完全ビットバイパス・20ms クリックレス切替）",
                "Master Aurallis Organic Engine ON/OFF (bit-exact bypass when OFF, clickless 20 ms ramp)"));
            tips.SetToolTip(voicingToggle, L10n.T(
                "アナログ質感 ON/OFF\nON: 出力段トポロジー特有の極微細な中低域の厚み・高域の艶（±0.5 dB）\nOFF: 線形周波数特性 0.00 dB 完全フラット（倍音と磁気/出力段特性のみ）",
                "Analog Voicing ON/OFF\nON: Subtle output-stage warmth & air polish (±0.5 dB)\nOFF: Strict 0.00 dB flat linear frequency response (harmonics & stage dynamics only)"));
            tips.SetToolTip(modeBox, L10n.T(
                "出力段トポロジー切替（下3つのノブと推奨範囲が連動します）\n・aura-tube-warm: 直熱三極管 SET 真空管風（豊かな H2 艶と温かみ）\n・aura-tube-rich: A級パワー真空管＋大型鉄芯トランス風（太さと3D立体感）\n・aura-classa-pure: ディスクリート純A級半導体アンプ風（超高透明・繊細な空気感）",
                "Output Stage Topology (linked to the 3 knobs & sweet-spot guides)\n• aura-tube-warm: SET triode tube warmth (lush H2, silky vocals)\n• aura-tube-rich: Class-A power tube + heavy iron core (3D density & punch)\n• aura-classa-pure: Discrete pure Class-A solid-state (crystalline air & micro-gloss)"));

            UpdateVisualGlow();
            PerformDeckLayout();
            Invalidate();
        }

        internal void SyncFromPreferences(Preferences prefs)
        {
            if (prefs == null) return;
            populating = true;
            try
            {
                ampEnabled = prefs.AmpEnabled;
                savedVoicing = prefs.AmpVoicing;
                lowRateBypass = prefs.IsPcm && prefs.PcmMaxRate < 176400;
                powerToggle.Checked = prefs.AmpEnabled;
                voicingToggle.Checked = ampEnabled && savedVoicing;
                voicingToggle.Enabled = Enabled && ampEnabled;
                SelectModeSilent(prefs.AmpMode);
                activeMode = SelectedMode;
                driveKnob.SetValueSilent(prefs.AmpDrive);
                ironKnob.SetValueSilent(prefs.AmpIron);
                harmonicKnob.SetValueSilent(prefs.AmpHarmonic);
                UpdateToggleLabels();
                UpdateTopologyPresentation();
                UpdateVisualGlow();
            }
            finally { populating = false; }
            Invalidate();
        }

        internal void WriteToPreferences(Preferences prefs)
        {
            if (prefs == null) return;
            prefs.AmpEnabled = powerToggle.Checked;
            prefs.AmpMode = SelectedMode;
            prefs.AmpDrive = driveKnob.Value;
            prefs.AmpIron = ironKnob.Value;
            prefs.AmpHarmonic = harmonicKnob.Value;
            prefs.AmpVoicing = savedVoicing;
        }

        private string SelectedMode
        {
            get
            {
                var c = modeBox.SelectedItem as Choice;
                return c == null ? "aura-tube-warm" : c.Value;
            }
        }

        private void SelectModeSilent(string mode)
        {
            for (int i = 0; i < modeBox.Items.Count; i++)
            {
                var c = modeBox.Items[i] as Choice;
                if (c != null && String.Equals(c.Value, mode, StringComparison.OrdinalIgnoreCase))
                {
                    modeBox.SelectedIndex = i;
                    return;
                }
            }
            if (modeBox.Items.Count > 0) modeBox.SelectedIndex = 0;
        }

        private void OnUserChanged()
        {
            ampEnabled = powerToggle.Checked;
            UpdateToggleLabels();
            UpdateVisualGlow();
            Invalidate();
            var h = SettingsChanged;
            if (h != null) h(this, EventArgs.Empty);
        }

        private void UpdateToggleLabels()
        {
            powerToggle.Text = powerToggle.Checked ? "ON" : "OFF";
            voicingToggle.Text = (powerToggle.Checked && voicingToggle.Checked)
                ? L10n.T("質感 ON", "Voicing")
                : L10n.T("フラット", "Flat FR");
        }

        private void UpdateVisualGlow()
        {
            bool effectiveOn = ampEnabled && !lowRateBypass;
            int kind = String.Equals(activeMode, "aura-classa-pure", StringComparison.OrdinalIgnoreCase) ? 2
                     : (String.Equals(activeMode, "aura-tube-rich", StringComparison.OrdinalIgnoreCase) ? 1 : 0);
            double intensity = (driveKnob.Value + ironKnob.Value) / 200.0;
            tubeVisual.SetVisualState(ampEnabled, lowRateBypass, kind, intensity);
            driveKnob.Lit = effectiveOn;
            ironKnob.Lit = effectiveOn;
            harmonicKnob.Lit = effectiveOn;
        }

        private void PerformDeckLayout()
        {
            int w = ClientSize.Width;
            int h = ClientSize.Height;
            if (w <= 40 || h <= 60) return;

            float sc = 1f;
            using (var g = CreateGraphics()) sc = AurallisTheme.DpiScale(g);

            int padX = AurallisTheme.S(11f, sc);
            int padTop = AurallisTheme.S(7f, sc);
            int headerH = AurallisTheme.S(26f, sc);

            // Top-right toggle pills
            int pillH = AurallisTheme.S(22f, sc);
            int pwrW = AurallisTheme.S(54f, sc);
            int voiW = AurallisTheme.S(78f, sc);
            int pillGap = AurallisTheme.S(6f, sc);
            int pillY = padTop + (headerH - pillH) / 2;

            int pwrX = w - padX - pwrW;
            int voiX = pwrX - pillGap - voiW;
            powerToggle.SetBounds(pwrX, pillY, pwrW, pillH);
            voicingToggle.SetBounds(voiX, pillY, voiW, pillH);

            int bodyTop = padTop + headerH + AurallisTheme.S(9f, sc);
            int hintH = AurallisTheme.S(16f, sc);
            int padBot = AurallisTheme.S(6f, sc);
            int bodyH = Math.Max(AurallisTheme.S(80f, sc), h - bodyTop - padBot);

            // Left vacuum tube viewport
            int tubeW = Math.Max(AurallisTheme.S(46f, sc), Math.Min(AurallisTheme.S(68f, sc), (int)(w * 0.175f)));
            int tubeH = Math.Max(AurallisTheme.S(76f, sc), bodyH - AurallisTheme.S(2f, sc));
            tubeVisual.SetBounds(padX, bodyTop, tubeW, tubeH);

            // Right control area: Mode ComboBox + 3 Rotary Knobs + bottom hint
            int rightX = padX + tubeW + AurallisTheme.S(10f, sc);
            int rightW = Math.Max(AurallisTheme.S(140f, sc), w - rightX - padX);

            int comboH = Math.Max(AurallisTheme.S(27f, sc), modeBox.PreferredHeight);
            modeBox.SetBounds(rightX, bodyTop, rightW, comboH);

            int knobsTop = bodyTop + comboH + AurallisTheme.S(6f, sc);
            int knobsH = Math.Max(AurallisTheme.S(62f, sc), h - knobsTop - hintH - padBot);
            int gapK = AurallisTheme.S(4f, sc);
            int knobW = Math.Max(AurallisTheme.S(42f, sc), (rightW - gapK * 2) / 3);

            driveKnob.SetBounds(rightX, knobsTop, knobW, knobsH);
            ironKnob.SetBounds(rightX + knobW + gapK, knobsTop, knobW, knobsH);
            harmonicKnob.SetBounds(rightX + (knobW + gapK) * 2, knobsTop, Math.Max(knobW, rightW - (knobW + gapK) * 2), knobsH);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
            float sc = AurallisTheme.DpiScale(g);

            g.Clear(AurallisTheme.BgCard);

            bool effectiveOn = ampEnabled && !lowRateBypass;
            var rect = new RectangleF(0.6f, 0.6f, Width - 1.4f, Height - 1.4f);
            using (var path = AurallisTheme.RoundedRect(rect, 9f * sc))
            using (var bg = new SolidBrush(AurallisTheme.BgOled))
            using (var border = new Pen(effectiveOn ? Color.FromArgb(128, AurallisTheme.AmberBorder) : AurallisTheme.BorderOled, 1.1f))
            {
                g.FillPath(bg, path);
                g.DrawPath(border, path);
            }

            // Warm top amber-gold accent shimmer when Tube Stage is ON
            if (effectiveOn)
            {
                float gx = 12f * sc;
                float gw = Math.Max(20f, Width - 24f * sc);
                using (var shimmer = new LinearGradientBrush(new RectangleF(gx, 1f, gw, 2f),
                    Color.FromArgb(0, AurallisTheme.Amber), Color.FromArgb(165, AurallisTheme.Gold), LinearGradientMode.Horizontal))
                {
                    var cb = new ColorBlend(3);
                    cb.Colors = new[] { Color.FromArgb(0, AurallisTheme.Amber), Color.FromArgb(185, AurallisTheme.Amber), Color.FromArgb(0, AurallisTheme.Amber) };
                    cb.Positions = new[] { 0f, 0.35f, 1f };
                    shimmer.InterpolationColors = cb;
                    using (var gp = new Pen(shimmer, Math.Max(1.4f, 1.6f * sc)))
                        g.DrawLine(gp, gx, 1.6f, gx + gw, 1.6f);
                }
            }

            int padX = AurallisTheme.S(11f, sc);
            int padTop = AurallisTheme.S(7f, sc);
            int headerH = AurallisTheme.S(26f, sc);

            // Status LED + Title on header left
            float dotD = Math.Max(6f, 6.5f * sc);
            float dotX = padX + 1f;
            float dotY = padTop + (headerH - dotD) * 0.5f;
            Color ledCol = effectiveOn ? Color.FromArgb(255, 168, 66) : (ampEnabled ? AurallisTheme.Amber : Color.FromArgb(66, 78, 98));
            if (effectiveOn)
            {
                using (var halo = new SolidBrush(Color.FromArgb(72, ledCol)))
                    g.FillEllipse(halo, dotX - 2.5f * sc, dotY - 2.5f * sc, dotD + 5f * sc, dotD + 5f * sc);
            }
            using (var lb = new SolidBrush(ledCol))
                g.FillEllipse(lb, dotX, dotY, dotD, dotD);

            int titleX = (int)Math.Round(dotX + dotD + 7f * sc);
            int maxTitleRight = Math.Max(titleX + 20, voicingToggle.Left - AurallisTheme.S(6f, sc));
            using (var titleFont = AurallisTheme.UiBoldFont(9.3f))
            {
                var tsz = TextRenderer.MeasureText(g, headerTitle, titleFont, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.NoPrefix);
                int availW = Math.Max(10, maxTitleRight - titleX);
                int drawW = (ampEnabled && lowRateBypass) ? Math.Min(tsz.Width + AurallisTheme.S(4f, sc), availW) : availW;
                TextRenderer.DrawText(g, headerTitle, titleFont, new Rectangle(titleX, padTop, drawW, headerH),
                    effectiveOn ? AurallisTheme.GoldBright : AurallisTheme.TextPrimary,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix | TextFormatFlags.EndEllipsis);

                // Low-rate PCM bypass badge if applicable
                if (ampEnabled && lowRateBypass)
                {
                    int bx = titleX + drawW + AurallisTheme.S(4f, sc);
                    int bw = maxTitleRight - bx;
                    if (bw > AurallisTheme.S(48f, sc))
                    {
                        using (var bf = AurallisTheme.UiFont(7.2f))
                            TextRenderer.DrawText(g, bypassBadge, bf, new Rectangle(bx, padTop, bw, headerH),
                                AurallisTheme.Amber, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix | TextFormatFlags.EndEllipsis);
                    }
                }
            }

            // Subtle header divider
            int divY = padTop + headerH + AurallisTheme.S(4f, sc);
            using (var div = new Pen(Color.FromArgb(28, 36, 52), 1f))
                g.DrawLine(div, padX, divY, Width - padX, divY);

            // Bottom subtle hint aligned under the 3 knobs
            int hintH = AurallisTheme.S(16f, sc);
            int hintY = Height - hintH - AurallisTheme.S(4f, sc);
            int rightX = driveKnob.Left;
            int rightW = Math.Max(40, Width - rightX - padX);
            using (var hf = AurallisTheme.UiFont(7.0f))
            {
                TextRenderer.DrawText(g, hintText, hf, new Rectangle(rightX, hintY, rightW, hintH),
                    AurallisTheme.TextMuted, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix | TextFormatFlags.EndEllipsis);
            }
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing) tips.Dispose();
            base.Dispose(disposing);
        }
    }
}

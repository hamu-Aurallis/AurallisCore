using System;
using System.Collections.Generic;
using System.Drawing;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace AurallisCore.Desktop
{
    internal sealed class SettingsDialog : Form
    {
        private sealed class SettingsDraft
        {
            internal string Input;
            internal string Output;
            internal string Driver;
            internal string Endpoint;
            internal bool CaptureProcess;
            internal string CaptureEndpoint;
            internal string CaptureApp;
            internal string Family;
            internal int PcmBits;
            internal bool PcmIntegerMultiple;
            internal int Buffer;
            internal bool Cuda;
            internal string GpuDevice;
            internal bool SafeHeadroom;
            internal bool AutoStart;
            internal string Language;

            internal static SettingsDraft From(Preferences p)
            {
                return new SettingsDraft {
                    Input = p.Input,
                    Output = p.Output,
                    Driver = p.Driver,
                    Endpoint = p.Endpoint,
                    CaptureProcess = p.CaptureProcess,
                    CaptureEndpoint = p.CaptureEndpoint,
                    CaptureApp = p.CaptureApp,
                    Family = p.Family,
                    PcmBits = p.PcmBits,
                    PcmIntegerMultiple = p.PcmIntegerMultiple,
                    Buffer = p.Buffer,
                    Cuda = p.Cuda,
                    GpuDevice = p.GpuDevice,
                    SafeHeadroom = p.SafeHeadroom,
                    AutoStart = p.AutoStart,
                    Language = String.IsNullOrWhiteSpace(p.Language) ? "auto" : p.Language
                };
            }

            internal void CopyTo(Preferences p)
            {
                p.Input = Input;
                p.Output = Output;
                p.Driver = Driver;
                p.Endpoint = Endpoint;
                p.CaptureProcess = CaptureProcess;
                p.CaptureEndpoint = CaptureEndpoint;
                p.CaptureApp = CaptureApp;
                p.Family = Family;
                p.PcmBits = PcmBits;
                p.PcmIntegerMultiple = PcmIntegerMultiple;
                p.Buffer = Buffer;
                p.Cuda = Cuda;
                p.GpuDevice = GpuDevice;
                p.SafeHeadroom = SafeHeadroom;
                p.AutoStart = AutoStart;
                p.Language = String.IsNullOrWhiteSpace(Language) ? "auto" : Language;
            }
        }

        private readonly Preferences preferences;
        private readonly SettingsDraft draft;
        private readonly Func<Devices> getDevices;
        private readonly Func<List<Choice>> getApps;
        private readonly Func<bool> isLocked;
        private readonly Func<Task> rescanAction;
        private readonly Action onChanged;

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
        private readonly DarkStepper buffer = new DarkStepper("Buffer", 150, 2500, 50, " ms");
        private readonly DarkComboBox gpuDevice = new DarkComboBox("GpuDevice");
        private readonly DarkComboBox language = new DarkComboBox("Language");
        private readonly DarkCheckBox gpuToggle = new DarkCheckBox("Cuda", "");
        private readonly DarkCheckBox headroom = new DarkCheckBox("SafeHeadroom", "");
        private readonly DarkCheckBox autoStart = new DarkCheckBox("AutoStart", "");

        private readonly Label inputLabel = FieldLabel("");
        private readonly Label outputLabel = FieldLabel("");
        private readonly Label sourceModeLabel = FieldLabel("");
        private readonly Label endpointLabel = FieldLabel("");
        private readonly Label sourceLabel = FieldLabel("");
        private readonly Label familyLabel = FieldLabel("");
        private readonly Label pcmBitsLabel = FieldLabel("");
        private readonly Label bufferLabel = FieldLabel("");
        private readonly Label gpuDeviceLabel = FieldLabel("");
        private readonly Label languageLabel = FieldLabel("");
        private readonly Label lockBanner = new Label();

        private readonly DarkButton rescanBtn = new DarkButton("Refresh", "", false);
        private readonly DarkButton cancelBtn = new DarkButton("Cancel", "", false);
        private readonly DarkButton applyBtn = new DarkButton("Apply", "", false);
        private readonly DarkButton okBtn = new DarkButton("Ok", "", true);

        private bool populating;
        private bool scanning;
        private bool dirty;

        internal SettingsDialog(
            Preferences preferences,
            Func<Devices> getDevices,
            Func<List<Choice>> getApps,
            Func<bool> isLocked,
            Func<Task> rescanAction,
            Action onChanged)
        {
            this.preferences = preferences;
            this.draft = SettingsDraft.From(preferences);
            this.getDevices = getDevices;
            this.getApps = getApps;
            this.isLocked = isLocked;
            this.rescanAction = rescanAction;
            this.onChanged = onChanged;

            Name = "AurallisSettingsDialog";
            FormBorderStyle = FormBorderStyle.Sizable;
            MaximizeBox = false;
            MinimizeBox = false;
            ShowInTaskbar = false;
            StartPosition = FormStartPosition.CenterParent;
            KeyPreview = true;
            AutoScaleDimensions = new SizeF(96, 96);
            AutoScaleMode = AutoScaleMode.Dpi;
            ClientSize = new Size(880, 704);
            MinimumSize = new Size(780, 640);
            BackColor = AurallisTheme.BgChassis;
            ForeColor = AurallisTheme.TextPrimary;
            Font = AurallisTheme.UiFont(9.5f);
            Icon = AurallisTheme.CreateAppIcon();
            DoubleBuffered = true;

            Compose();
            ApplyLanguage();
            SyncFromDraft();
            Bind();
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
                Location = new Point(area.X + (area.Width - Width) / 2, area.Y + (area.Height - Height) / 2);
            }
            base.OnLoad(e);
        }

        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (e.KeyCode == Keys.Escape)
            {
                DialogResult = DialogResult.Cancel;
                Close();
                e.Handled = true;
            }
        }

        private static Label FieldLabel(string text)
        {
            return new Label {
                Text = text,
                ForeColor = Color.FromArgb(164, 178, 200),
                Font = AurallisTheme.UiFont(9.0f),
                AutoSize = true,
                Margin = new Padding(0, 0, 0, 5)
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
                Margin = new Padding(col == 0 ? 0 : 12, 0, col == 0 ? 12 : 0, 6)
            };
            lbl.Location = new Point(0, 0);
            editor.Dock = DockStyle.None;
            editor.Location = new Point(0, 24);
            editor.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
            editor.Width = cell.Width;
            cell.Controls.Add(lbl);
            cell.Controls.Add(editor);
            Action syncCell = () => {
                int ly = Math.Max(20, lbl.PreferredHeight + 5);
                editor.Location = new Point(0, ly);
                editor.Width = Math.Max(40, cell.ClientSize.Width);
                if (!(editor is ComboBox))
                {
                    int targetH = input.Height > 0 ? input.Height : Math.Max(30, cell.ClientSize.Height - ly - 2);
                    editor.Height = Math.Min(targetH, Math.Max(26, cell.ClientSize.Height - ly));
                }
            };
            cell.Resize += (s, e) => syncCell();
            cell.Layout += (s, e) => syncCell();
            grid.Controls.Add(cell, col, row);
        }

        private void Compose()
        {
            var root = new TableLayoutPanel {
                ColumnCount = 1,
                RowCount = 4,
                Dock = DockStyle.Fill,
                Padding = new Padding(22, 16, 22, 16),
                BackColor = AurallisTheme.BgChassis
            };
            root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            root.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            root.RowStyles.Add(new RowStyle(SizeType.Percent, 55f));
            root.RowStyles.Add(new RowStyle(SizeType.Percent, 45f));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 54f));
            Controls.Add(root);

            lockBanner.ForeColor = AurallisTheme.Amber;
            lockBanner.BackColor = AurallisTheme.AmberBg;
            lockBanner.Font = AurallisTheme.UiFont(9.0f);
            lockBanner.AutoSize = false;
            lockBanner.Height = 32;
            lockBanner.Dock = DockStyle.Top;
            lockBanner.TextAlign = ContentAlignment.MiddleCenter;
            lockBanner.Margin = new Padding(0, 0, 0, 10);
            lockBanner.Visible = false;
            root.Controls.Add(lockBanner, 0, 0);

            // Card 1: I/O & Format Details
            ioCard = new DarkCard("", "I/O & CLOCK");
            ioCard.Dock = DockStyle.Fill;
            ioCard.Margin = new Padding(0, 0, 0, 12);
            var ioGrid = MakeGrid(2);
            ioGrid.RowCount = 4;
            for (int r = 0; r < 4; r++) ioGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 25f));
            AddField(ioGrid, 0, 0, input, inputLabel);
            AddField(ioGrid, 1, 0, output, outputLabel);
            AddField(ioGrid, 0, 1, sourceMode, sourceModeLabel);
            AddField(ioGrid, 1, 1, endpoint, endpointLabel);
            AddField(ioGrid, 0, 2, source, sourceLabel);
            AddField(ioGrid, 1, 2, family, familyLabel);
            AddField(ioGrid, 0, 3, pcmBits, pcmBitsLabel);

            var intHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = new Padding(12, 22, 0, 0) };
            pcmInteger.Dock = DockStyle.Top;
            intHost.Controls.Add(pcmInteger);
            ioGrid.Controls.Add(intHost, 1, 3);

            ioCard.Body.Controls.Add(ioGrid);
            root.Controls.Add(ioCard, 0, 1);

            // Card 2: Engine, Hardware & Language
            engCard = new DarkCard("", "BUFFER, GPU & LANGUAGE");
            engCard.Dock = DockStyle.Fill;
            engCard.Margin = new Padding(0, 0, 0, 12);
            var engGrid = MakeGrid(2);
            engGrid.RowCount = 3;
            engGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 38f));
            engGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 24f));
            engGrid.RowStyles.Add(new RowStyle(SizeType.Percent, 38f));
            AddField(engGrid, 0, 0, buffer, bufferLabel);
            AddField(engGrid, 1, 0, gpuDevice, gpuDeviceLabel);

            gpuToggle.Dock = DockStyle.Fill;
            gpuToggle.Margin = new Padding(0, 4, 12, 0);
            headroom.Dock = DockStyle.Fill;
            headroom.Margin = new Padding(12, 4, 0, 0);

            var autoHost = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = new Padding(0, 22, 12, 0) };
            autoStart.Dock = DockStyle.Top;
            autoHost.Controls.Add(autoStart);

            engGrid.Controls.Add(gpuToggle, 0, 1);
            engGrid.Controls.Add(headroom, 1, 1);
            engGrid.Controls.Add(autoHost, 0, 2);
            AddField(engGrid, 1, 2, language, languageLabel);

            engCard.Body.Controls.Add(engGrid);
            root.Controls.Add(engCard, 0, 2);

            // Footer: Left [Rescan]  |  Right [Cancel] [Apply] [OK]
            var footer = new Panel { Dock = DockStyle.Fill, BackColor = Color.Transparent, Margin = Padding.Empty };
            rescanBtn.Size = new Size(168, 38);
            cancelBtn.Size = new Size(112, 38);
            applyBtn.Size = new Size(104, 38);
            okBtn.Size = new Size(118, 38);

            footer.Controls.Add(rescanBtn);
            footer.Controls.Add(cancelBtn);
            footer.Controls.Add(applyBtn);
            footer.Controls.Add(okBtn);

            Action layoutFooter = () => {
                if (footer.ClientSize.Width <= 0) return;
                int btnH = okBtn.Height;
                int y = Math.Max(4, (footer.ClientSize.Height - btnH) / 2);
                int gap = Math.Max(8, btnH / 4);

                rescanBtn.Location = new Point(0, y);

                int rx = footer.ClientSize.Width;
                okBtn.Location = new Point(rx - okBtn.Width, y);
                rx -= okBtn.Width + gap;
                applyBtn.Location = new Point(rx - applyBtn.Width, y);
                rx -= applyBtn.Width + gap;
                cancelBtn.Location = new Point(rx - cancelBtn.Width, y);
            };
            footer.Resize += (s, e) => layoutFooter();
            footer.Layout += (s, e) => layoutFooter();
            root.Controls.Add(footer, 0, 3);
        }

        private void ApplyLanguage()
        {
            Text = L10n.T("詳細設定 — Aurallis Core", "Settings — Aurallis Core");
            lockBanner.Text = L10n.T(
                "現在出力中です。設定を変更するにはメイン画面で「停止」を押してください。",
                "Playback is active. Click Stop on the main window before changing settings.");

            ioCard.SetHeader(L10n.T("入出力・フォーマット詳細", "I/O & Format Details"), "I/O & CLOCK");
            engCard.SetHeader(L10n.T("エンジン・ハードウェア詳細", "Engine & Hardware"), "BUFFER, GPU & LANGUAGE");

            inputLabel.Text = L10n.T("入力", "Input Source");
            outputLabel.Text = L10n.T("出力方式", "Output Mode");
            sourceModeLabel.Text = L10n.T("WASAPIの取り込み方式", "WASAPI Capture Mode");
            familyLabel.Text = L10n.T("44.1/48kHz系統の設定", "44.1 / 48 kHz Clock Family");
            pcmBitsLabel.Text = L10n.T("量子化ビット深度（PCM）", "PCM Quantization Bit Depth");
            pcmInteger.Text = L10n.T("Baseレートの整数倍を守る", "Keep Integer Multiple of Base Rate");

            bufferLabel.Text = L10n.T("初期バッファ（ms）", "Initial Buffer (ms)");
            gpuDeviceLabel.Text = L10n.T("GPU演算デバイス（CUDA / OpenCL FP64）", "GPU Compute Device (CUDA / OpenCL FP64)");
            gpuToggle.Text = L10n.T("FIRにGPUを使う (CUDA / OpenCL)", "Use GPU for FIR (CUDA / OpenCL)");
            headroom.Text = L10n.T("ピーク保護（先読み）", "Look-Ahead Peak Protection");
            autoStart.Text = L10n.T("起動時に開始", "Auto-Start on Launch");
            languageLabel.Text = L10n.T("表示言語 / Language", "Language / 表示言語");

            input.AccessibleName = inputLabel.Text;
            output.AccessibleName = outputLabel.Text;
            sourceMode.AccessibleName = sourceModeLabel.Text;
            family.AccessibleName = familyLabel.Text;
            pcmBits.AccessibleName = pcmBitsLabel.Text;
            buffer.AccessibleName = bufferLabel.Text;
            gpuDevice.AccessibleName = gpuDeviceLabel.Text;
            language.AccessibleName = languageLabel.Text;

            rescanBtn.Text = scanning ? L10n.T("検出中…", "Scanning…") : L10n.T("機器を再検出", "Rescan Devices");
            cancelBtn.Text = L10n.T("キャンセル", "Cancel");
            applyBtn.Text = L10n.T("適用", "Apply");
            okBtn.Text = L10n.T("決定", "OK");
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

        internal void SyncFromDraft()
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
                }, draft.Input);

                PopulateChoices(sourceMode, new[] {
                    Item("endpoint", L10n.T("再生デバイス", "Playback Device")),
                    Item("process", L10n.T("アプリ", "Application"))
                }, draft.CaptureProcess ? "process" : "endpoint");

                PopulateChoices(pcmBits, new[] { Item("32", "32 bit"), Item("24", "24 bit") }, draft.PcmBits.ToString());
                pcmInteger.Checked = draft.PcmIntegerMultiple;

                if (isPcm)
                {
                    string outChoice = draft.Output == "native" ? "native" : "wasapi";
                    PopulateChoices(output, new[] {
                        Item("native", "Native ASIO (PCM)"),
                        Item("wasapi", L10n.T("WASAPI排他 (PCM)", "WASAPI Exclusive (PCM)"))
                    }, outChoice);
                    draft.Output = Selected(output);

                    if (draft.PcmIntegerMultiple)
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
                        string want = draft.Family == "44" ? "44" : "48";
                        PopulateChoices(family, fixedFamilies, want);
                        draft.Family = Selected(family);
                    }
                }
                else
                {
                    string outChoice = draft.Output == "native" ? "native" : "dop";
                    PopulateChoices(output, new[] {
                        Item("native", "Native ASIO"),
                        Item("dop", L10n.T("WASAPI排他 DoP", "WASAPI Exclusive DoP"))
                    }, outChoice);
                    draft.Output = Selected(output);

                    var families = new[] {
                        Item("44", L10n.T("44.1 kHz系に固定", "Lock to 44.1 kHz Family")),
                        Item("auto", L10n.T("入力PCMに追従", "Follow Input PCM Family")),
                        Item("48", L10n.T("48 kHz系に固定", "Lock to 48 kHz Family"))
                    };
                    PopulateChoices(family, families, draft.Family);
                    draft.Family = Selected(family);
                }

                if (draft.Input == "asio")
                    PopulateChoices(source, new[] { Item("", L10n.T("Aurallis Core 仮想ドライバ", "Aurallis Core Virtual Driver")) }, "");
                else if (draft.CaptureProcess)
                    PopulateChoices(source, new[] { Item("", L10n.T("取り込むアプリを選択", "Select Application")) }.Concat(apps), draft.CaptureApp, true);
                else
                    PopulateChoices(source, new[] { Item("default", L10n.T("Windowsの既定の再生先", "Windows Default Playback Device")) }.Concat(devices.Endpoints), draft.CaptureEndpoint, true);

                sourceLabel.Text = draft.Input == "loopback" && draft.CaptureProcess
                    ? L10n.T("取り込むアプリ", "Target Application")
                    : L10n.T("取り込み元", "Capture Source");
                source.AccessibleName = sourceLabel.Text;

                if (draft.Output == "native")
                {
                    endpointLabel.Text = L10n.T("ASIOドライバ出力", "ASIO Driver Output");
                    if (devices.Drivers.Count == 0)
                        PopulateChoices(endpoint, new[] { Item("", L10n.T("ASIOドライバが見つかりません", "No ASIO drivers found")) }, "");
                    else
                    {
                        PopulateChoices(endpoint, devices.Drivers, draft.Driver, !String.IsNullOrWhiteSpace(draft.Driver));
                        draft.Driver = Selected(endpoint);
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
                        PopulateChoices(endpoint, devices.Endpoints, draft.Endpoint, !String.IsNullOrWhiteSpace(draft.Endpoint));
                        draft.Endpoint = Selected(endpoint);
                    }
                }
                endpoint.AccessibleName = endpointLabel.Text;

                buffer.Value = draft.Buffer;
                var gpus = new List<Choice> { Item("auto", L10n.T("自動選択（単体GPU優先）", "Auto (Prefer Discrete GPU)")) };
                gpus.AddRange(devices.Gpus);
                string wantGpu = String.IsNullOrWhiteSpace(draft.GpuDevice) ? "auto" : draft.GpuDevice;
                PopulateChoices(gpuDevice, gpus, wantGpu, wantGpu != "auto");
                draft.GpuDevice = Selected(gpuDevice);
                if (String.IsNullOrWhiteSpace(draft.GpuDevice)) draft.GpuDevice = "auto";

                PopulateChoices(language, new[] {
                    Item("auto", L10n.T("自動（OS設定に従う）", "Auto (System Language)")),
                    Item("ja", "日本語 (Japanese)"),
                    Item("en", "English")
                }, draft.Language);

                gpuToggle.Checked = draft.Cuda;
                headroom.Checked = draft.SafeHeadroom;
                autoStart.Checked = draft.AutoStart;
            }
            finally { populating = false; }

            UpdateEnabled();
        }

        private void UpdateEnabled()
        {
            bool edit = !isLocked();
            bool isPcm = preferences.IsPcm;
            lockBanner.Visible = !edit;
            input.Enabled = edit;
            output.Enabled = edit;
            endpoint.Enabled = edit;
            sourceMode.Enabled = edit && draft.Input == "loopback";
            source.Enabled = sourceMode.Enabled;
            family.Enabled = edit && (!isPcm || !draft.PcmIntegerMultiple);
            pcmBits.Enabled = edit && isPcm;
            pcmInteger.Enabled = edit && isPcm;
            buffer.Enabled = edit;
            gpuToggle.Enabled = edit && draft.Input == "asio";
            gpuDevice.Enabled = edit && draft.Input == "asio" && draft.Cuda;
            headroom.Enabled = edit;
            autoStart.Enabled = edit;
            language.Enabled = edit;
            rescanBtn.Enabled = edit && !scanning;
            applyBtn.Enabled = edit && dirty;
            okBtn.Enabled = true;
        }

        private void OnDraftEdited(bool rebuildDependent)
        {
            if (populating) return;
            draft.Input = Selected(input);
            var outSel = Selected(output);
            if (!String.IsNullOrEmpty(outSel)) draft.Output = outSel;
            draft.CaptureProcess = Selected(sourceMode) == "process";
            int bits;
            if (Int32.TryParse(Selected(pcmBits), out bits)) draft.PcmBits = bits;
            draft.PcmIntegerMultiple = pcmInteger.Checked;
            if (!preferences.IsPcm || !draft.PcmIntegerMultiple)
                draft.Family = Selected(family);
            if (draft.Output == "native") draft.Driver = Selected(endpoint);
            else draft.Endpoint = Selected(endpoint);
            if (draft.Input == "loopback")
            {
                if (draft.CaptureProcess) draft.CaptureApp = Selected(source);
                else draft.CaptureEndpoint = Selected(source);
            }
            draft.Buffer = buffer.Value;
            draft.Cuda = gpuToggle.Checked;
            var chosenGpu = Selected(gpuDevice);
            if (!String.IsNullOrEmpty(chosenGpu)) draft.GpuDevice = chosenGpu;
            draft.SafeHeadroom = headroom.Checked;
            draft.AutoStart = autoStart.Checked;
            var chosenLang = Selected(language);
            if (!String.IsNullOrEmpty(chosenLang)) draft.Language = chosenLang;

            dirty = true;
            if (rebuildDependent) SyncFromDraft();
            else UpdateEnabled();
        }

        private void CommitChanges()
        {
            if (isLocked()) return;
            draft.CopyTo(preferences);
            L10n.SetLanguage(preferences.Language);
            dirty = false;
            ApplyLanguage();
            SyncFromDraft();
            onChanged();
        }

        private void Bind()
        {
            input.SelectedIndexChanged += (s, e) => OnDraftEdited(true);
            output.SelectedIndexChanged += (s, e) => OnDraftEdited(true);
            sourceMode.SelectedIndexChanged += (s, e) => OnDraftEdited(true);
            pcmInteger.CheckedChanged += (s, e) => OnDraftEdited(true);

            source.SelectedIndexChanged += (s, e) => OnDraftEdited(false);
            endpoint.SelectedIndexChanged += (s, e) => OnDraftEdited(false);
            family.SelectedIndexChanged += (s, e) => OnDraftEdited(false);
            pcmBits.SelectedIndexChanged += (s, e) => OnDraftEdited(false);
            buffer.ValueChanged += (s, e) => OnDraftEdited(false);
            gpuToggle.CheckedChanged += (s, e) => OnDraftEdited(false);
            gpuDevice.SelectedIndexChanged += (s, e) => OnDraftEdited(false);
            headroom.CheckedChanged += (s, e) => OnDraftEdited(false);
            autoStart.CheckedChanged += (s, e) => OnDraftEdited(false);
            language.SelectedIndexChanged += (s, e) => OnDraftEdited(false);

            rescanBtn.Click += async (s, e) => {
                if (scanning || isLocked()) return;
                scanning = true;
                ApplyLanguage();
                UpdateEnabled();
                try { await rescanAction(); }
                finally
                {
                    scanning = false;
                    if (!IsDisposed) { ApplyLanguage(); SyncFromDraft(); }
                }
            };

            applyBtn.Click += (s, e) => CommitChanges();

            okBtn.Click += (s, e) => {
                if (dirty && !isLocked()) CommitChanges();
                DialogResult = DialogResult.OK;
                Close();
            };

            cancelBtn.Click += (s, e) => {
                DialogResult = DialogResult.Cancel;
                Close();
            };
        }
    }
}

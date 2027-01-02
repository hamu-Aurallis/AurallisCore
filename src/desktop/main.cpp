#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <imm.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "audio_tags.hpp"
#include "dsp_config.hpp"
#include "engine_bridge.hpp"
#include "frame_pacer.hpp"
#include "gpu_context.hpp"
#include "guide_content.hpp"
#include "input_dialog.hpp"
#include "layer_cache.hpp"
#include "lyrics.hpp"
#include "preferences.hpp"
#include "spectrum_state.hpp"
#include "theme.hpp"
#include "thumb_loader.hpp"
#include "updater.hpp"
#include "views_nowplaying.hpp"
#include "views_organic.hpp"
#include "views_peqdsp.hpp"
#include "widgets.hpp"

using namespace aurallis;

namespace {

constexpr UINT WM_SCAN_FOLDER_DONE      = WM_APP + 11;
constexpr UINT WM_DIAG_DONE             = WM_APP + 12;
constexpr UINT WM_SEARCH_INDEX_DONE     = WM_APP + 15;
constexpr UINT WM_UPDATE_CHECK_DONE     = WM_APP + 20;
constexpr UINT WM_UPDATE_PROGRESS       = WM_APP + 21;
constexpr UINT WM_UPDATE_DOWNLOAD_DONE  = WM_APP + 22;
constexpr UINT_PTR kAnimTimerId         = 1;
constexpr UINT_PTR kPeqDebTimerId       = 2;
constexpr UINT_PTR kSpDebTimerId        = 3;
constexpr UINT_PTR kToastTimerId        = 4;
constexpr UINT_PTR kEnvPollTimerId      = 5;

enum class MainTab { Settings = 0, PeqDsp = 1, Home = 2, Player = 3, NowPlaying = 4 };

enum ComboId {
    CMB_MODE = 1,
    CMB_RATE = 2,
    CMB_ONE = 3,
    CMB_NX = 4,
    CMB_MOD = 5,
    CMB_AMP_MODE = 6,
    CMB_SPATIAL_PRESET = 7,
    CMB_SPATIAL_HRTF = 8,
    CMB_PEQ_SLOT = 9,
    CMB_INPUT = 10,
    CMB_CAPTURE_DEVICE = 11,
    CMB_OUTPUT = 12,
    CMB_DEVICE = 13,
    CMB_FAMILY = 14,
    CMB_PCM_BITS = 15,
    CMB_ASIO_ORDER = 16,
    CMB_ASIO_UNITS = 17,
    CMB_BUFFER = 18,
    CMB_TRELLIS = 19,
    CMB_GPU_DEV = 20,
    CMB_DSP_PRECISION = 21,
    CMB_UI_FPS = 22,
    CMB_SPECTRUM_RANGE = 23,
    CMB_LYRICS_FONT_SIZE = 24,
    CMB_VU_DIAL_STYLE = 25,
    CMB_ALBUM_PLAYLIST_MENU = 100,
    CMB_TRACK_PLAYLIST_MENU = 101,
    CMB_PEQ_BAND_TYPE = 110
};

enum KnobId {
    KNOB_AMP_DRIVE = 1,
    KNOB_AMP_IRON = 2,
    KNOB_AMP_HARM = 3,
    KNOB_SP_ANGLE = 10,
    KNOB_SP_ROOM = 11,
    KNOB_SP_PINNA = 12,
    KNOB_SP_AMB = 13,
    KNOB_SP_DEPTH = 14,
    KNOB_SP_MIX = 15,
    KNOB_PEQ_PREAMP = 20,
    KNOB_PEQ_GAIN_BASE = 30, // 30..35 (visible 6 bands)
    KNOB_PEQ_FREQ_BASE = 40, // 40..45
    KNOB_PEQ_Q_BASE    = 50, // 50..55
    KNOB_STAGE_XFEED   = 60,
    KNOB_STAGE_BAL     = 61,
    KNOB_LOUD_BASS     = 62,
    KNOB_LOUD_TREBLE   = 63,
    KNOB_LOUD_REF      = 64,
    KNOB_CONV_GAIN     = 65
};

struct HitTarget {
    int id = 0;
    D2D1_RECT_F rect{};
    bool enabled = true;
};

struct KnobHit {
    int id = 0;
    D2D1_POINT_2F center{};
    float radius = 18.0f;
    double min_val = 0.0;
    double max_val = 100.0;
    double def_val = 50.0;
    double step = 1.0;
    bool log_scale = false;
    bool enabled = true;
};

struct FolderScanResult {
    uint64_t gen = 0;
    std::wstring folder_path;
    std::vector<TrackInfo> tracks;
    std::wstring folder_label;
    bool hit_limit = false;
    int playlist_idx = -1;
};

struct FolderTreeNode {
    std::wstring path;
    std::wstring label;
    int depth = 0;
    bool expanded = false;
    bool has_children = false;
    bool probed = false;
};

struct TrackListRow {
    bool is_header = false;
    std::wstring album_title;
    std::wstring artist_name;
    std::wstring cover_track_path;
    std::vector<std::wstring> cover_cands;
    int track_count = 0;
    bool is_hires = false;
    bool is_dsd = false;
    int track_idx = -1;
    int track_ord = 0;
    float y_top = 0.0f;
    float height = 34.0f;
};

double NowSec() {
    using clock = std::chrono::steady_clock;
    static const auto t0 = clock::now();
    return std::chrono::duration<double>(clock::now() - t0).count();
}

std::wstring GetExeDirectory() {
    wchar_t buf[MAX_PATH * 4]{};
    DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (n == 0) return L".";
    return std::filesystem::path(buf).parent_path().wstring();
}

std::wstring GetUserConfigDirectory(const std::wstring& app_dir) {
    wchar_t buf[MAX_PATH * 4]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, static_cast<DWORD>(std::size(buf)));
    if (n > 0 && n < std::size(buf)) {
        std::filesystem::path p = std::filesystem::path(buf) / L"AurallisCore";
        std::error_code ec;
        std::filesystem::create_directories(p, ec);
        if (!ec) return p.wstring();
    }
    return (std::filesystem::path(app_dir) / L"config").wstring();
}

std::wstring FormatSignedDb(double v) {
    if (std::fabs(v) < 0.05) return L"0.0";
    wchar_t b[24];
    std::swprintf(b, 24, L"%+.1f", v);
    return b;
}

std::wstring FormatFreqShort(double hz) {
    wchar_t b[24];
    if (hz >= 10000.0) std::swprintf(b, 24, L"%.1fk", hz / 1000.0);
    else if (hz >= 1000.0) std::swprintf(b, 24, L"%.2gk", hz / 1000.0);
    else std::swprintf(b, 24, L"%.0f", hz);
    return b;
}

std::wstring FormatQShort(double q) {
    wchar_t b[24];
    if (q >= 10.0) std::swprintf(b, 24, L"%.1f", q);
    else std::swprintf(b, 24, L"%.2f", q);
    return b;
}

} // namespace

class AurallisNextApp {
public:
    explicit AurallisNextApp(const std::wstring& app_dir)
        : app_dir_(app_dir),
          config_dir_(GetUserConfigDirectory(app_dir)),
          config_path_((std::filesystem::path(config_dir_) / L"settings.ini").wstring()),
          dsp_path_((std::filesystem::path(config_dir_) / L"predsp.ini").wstring()),
          dsp_engine_cfg_path_((std::filesystem::path(config_dir_) / L"predsp.cfg").wstring()),
          player_lib_path_((std::filesystem::path(config_dir_) / L"player.ini").wstring()),
          library_cache_path_((std::filesystem::path(config_dir_) / L"library_cache.bin").wstring()),
          library_cache_(std::make_shared<audio_tags::LibraryMetadataCache>()),
          scan_gen_(std::make_shared<std::atomic<uint64_t>>(0)),
          search_idx_gen_(std::make_shared<std::atomic<uint64_t>>(0)) {
        prefs_.LoadFromFile(config_path_);
        theme::ApplyTheme(prefs_.light_mode);
        dsp_.LoadFromFile(dsp_path_);
        lib_.Load(player_lib_path_);
        library_cache_->Load(library_cache_path_);
        RebuildFavoriteSet();
        saved_amp_voicing_ = prefs_.amp_voicing;
    }

    ~AurallisNextApp() {
        if (scan_gen_) scan_gen_->fetch_add(1);
        if (search_idx_gen_) search_idx_gen_->fetch_add(1);
        frame_pacer_.StopThread();
        thumb_loader_.Stop();
        if (engine_) {
            engine_->ForceStop();
            engine_.reset();
        }
        current_art_bmp_.Reset();
        current_art_blur_bmp_.Reset();
        thumb_cache_.clear();
        gpu_.Shutdown();
    }

    bool CreateAndShow(HINSTANCE hInst, MainTab initial_tab, int initial_settings_subtab = 0, int force_light_mode = -1,
                       int force_player_view = -1, const std::wstring& force_folder = L"", int force_album_idx = -1, bool force_loopback_ui = false,
                       int force_now_playing = -1, bool force_np_spec = false, bool force_np_detail = false,
                       bool force_ext_mode = false, bool force_search_expand = false, bool force_np_vu = false) {
        hinst_ = hInst;
        active_tab_ = initial_tab;
        settings_subtab_ = initial_settings_subtab;
        auto_open_album_idx_ = force_album_idx;
        if (force_ext_mode) {
            external_source_mode_ = true;
            if (active_tab_ == MainTab::NowPlaying || active_tab_ == MainTab::Player) active_tab_ = MainTab::Home;
        }
        if (force_search_expand) {
            search_expanded_ = true;
            search_focused_ = true;
        }
        if (force_now_playing == 0 || force_now_playing == 1) {
            active_tab_ = MainTab::NowPlaying;
            now_playing_open_ = true;
            np_right_tab_ = force_now_playing;
            np_show_spectrum_ = force_np_spec && !force_np_vu;
            np_show_vu_ = force_np_vu;
            np_show_detail_ = force_np_detail;
        } else {
            now_playing_open_ = (active_tab_ == MainTab::NowPlaying);
        }
        if (force_loopback_ui) {
            prefs_.input = "loopback";
            prefs_.auto_start = false;
        }
        if (force_player_view >= 0 && force_player_view <= 2) {
            lib_.view_mode = force_player_view;
        }
        if (force_light_mode == 0 || force_light_mode == 1) {
            theme::ApplyTheme(force_light_mode == 1);
        } else {
            theme::ApplyTheme(prefs_.light_mode);
        }

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = StaticWndProc;
        wc.hInstance = hInst;
        wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"AurallisCoreGpuWindow";
        if (!RegisterClassExW(&wc)) return false;

        float init_dpi = 96.0f;
        if (HDC hdc = GetDC(nullptr)) {
            init_dpi = static_cast<float>(GetDeviceCaps(hdc, LOGPIXELSX));
            ReleaseDC(nullptr, hdc);
        }
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        int want_w = static_cast<int>(std::round(1540.0f * init_dpi / 96.0f));
        int want_h = static_cast<int>(std::round(940.0f * init_dpi / 96.0f));
        int max_w = std::max(880, static_cast<int>(work.right - work.left) - 24);
        int max_h = std::max(620, static_cast<int>(work.bottom - work.top) - 24);
        int w = std::min(want_w, max_w);
        int h = std::min(want_h, max_h);
        int x = work.left + (work.right - work.left - w) / 2;
        int y = work.top + (work.bottom - work.top - h) / 2;

        hwnd_ = CreateWindowExW(
            0, wc.lpszClassName, L"Aurallis Core",
            WS_OVERLAPPEDWINDOW,
            x, y, w, h, nullptr, nullptr, hInst, this);
        if (!hwnd_) return false;

        ApplyWindowCaptionTheme();
        DragAcceptFiles(hwnd_, TRUE);

        dpi_ = GetWindowDpiSafe(hwnd_);
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        if (!gpu_.Init(hwnd_, static_cast<uint32_t>(std::max<LONG>(1, rc.right - rc.left)),
                       static_cast<uint32_t>(std::max<LONG>(1, rc.bottom - rc.top)), dpi_)) {
            MessageBoxW(hwnd_, L"Direct3D 11 / Direct2D 1.1 の初期化に失敗しました。", L"Aurallis Core", MB_ICONERROR);
            return false;
        }
        gpu_.SetLyricsFontScale(prefs_.LyricsFontScale());
        {
            char ibuf[220];
            std::snprintf(ibuf, sizeof(ibuf), "GPU Init OK: dcomp=%d warp=%d %ux%u@%.0fdpi mon_hz=%.2f fps_limit=%d",
                          gpu_.IsDirectComposition() ? 1 : 0, gpu_.IsWarpSoftware() ? 1 : 0,
                          gpu_.WidthPx(), gpu_.HeightPx(), gpu_.Dpi(),
                          FramePacer::QueryDwmRefreshHz(), prefs_.ui_fps_limit);
            RecordRenderLog(ibuf);
        }

        engine_ = std::make_unique<EngineBridge>(app_dir_, hwnd_);
        thumb_loader_.Start(hwnd_);
        lyrics_loader_.SetTarget(hwnd_, (std::filesystem::path(config_dir_) / L"lyrics_cache").wstring());
        frame_pacer_.StartThread(hwnd_);
        last_frame_sec_ = NowSec();
        UpdateEnvironmentStatus();
        ComputeLayout(true);
        RenderFrame(false);

        ShowWindow(hwnd_, SW_SHOW);
        UpdateWindow(hwnd_);

        engine_->ScanDevicesAsync();
        if (prefs_.check_updates_on_startup) {
            CheckUpdatesAsync(true);
        }

        // Restore last folder or first root folder in Player
        // (NEVER resurrect a deleted last_player_folder when lib_.root_folders is empty!)
        std::wstring boot_folder;
        if (!force_folder.empty()) {
            boot_folder = force_folder;
        } else if (!lib_.root_folders.empty()) {
            std::wstring cand = theme::Utf8ToWide(prefs_.last_player_folder);
            if (!cand.empty() && IsPathUnderAnyRootFolder(cand)) {
                boot_folder = cand;
            } else {
                boot_folder = lib_.root_folders[0];
            }
        } else if (!prefs_.last_player_folder.empty()) {
            prefs_.last_player_folder.clear();
            prefs_.SaveToFile(config_path_);
        }
        if (!boot_folder.empty()) {
            std::error_code ec;
            if (std::filesystem::exists(boot_folder, ec) && std::filesystem::is_directory(boot_folder, ec)) {
                if (!force_folder.empty() && lib_.root_folders.empty()) {
                    lib_.root_folders.push_back(boot_folder);
                    lib_.Save(player_lib_path_);
                }
                selected_folder_path_ = boot_folder;
                RebuildFolderTree();
                ExpandTreeToPath(boot_folder);
                ScanFolderAsync(boot_folder);
            } else {
                RebuildFolderTree();
            }
        } else {
            RebuildFolderTree();
        }
        return true;
    }

    int RunMessageLoop() {
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return static_cast<int>(msg.wParam);
    }

private:
    std::wstring T(const wchar_t* ja, const wchar_t* en) const {
        return prefs_.japanese ? std::wstring(ja) : std::wstring(en);
    }

    static float GetWindowDpiSafe(HWND hwnd) {
        if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
            using Fn = UINT(WINAPI*)(HWND);
            if (auto fn = reinterpret_cast<Fn>(GetProcAddress(u32, "GetDpiForWindow"))) {
                UINT d = fn(hwnd);
                if (d >= 72) return static_cast<float>(d);
            }
        }
        if (HDC hdc = GetDC(hwnd)) {
            int d = GetDeviceCaps(hdc, LOGPIXELSX);
            ReleaseDC(hwnd, hdc);
            if (d >= 72) return static_cast<float>(d);
        }
        return 96.0f;
    }

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        AurallisNextApp* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = static_cast<AurallisNextApp*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd_ = hwnd;
        } else {
            self = reinterpret_cast<AurallisNextApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (self) return self->WndProc(hwnd, msg, wp, lp);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_ERASEBKGND:
                return 1;

            case WM_GETMINMAXINFO: {
                auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
                float sc = dpi_ / 96.0f;
                mmi->ptMinTrackSize.x = static_cast<LONG>(std::round(920.0f * sc));
                mmi->ptMinTrackSize.y = static_cast<LONG>(std::round(640.0f * sc));
                return 0;
            }

            case WM_ENTERSIZEMOVE:
                in_size_move_ = true;
                UpdateAnimTimer();
                return 0;

            case WM_EXITSIZEMOVE:
                in_size_move_ = false;
                spec_pause_until_ = NowSec() + 0.12;
                dirty_.MarkFull();
                RenderFrame(true);
                UpdateAnimTimer();
                return 0;

            case WM_SIZE: {
                if (wp == SIZE_MINIMIZED) {
                    minimized_ = true;
                    UpdateAnimTimer();
                    UpdateEnvPollTimer();
                    return 0;
                }
                bool restored = minimized_;
                minimized_ = false;
                uint32_t nw = LOWORD(lp), nh = HIWORD(lp);
                if (nw > 0 && nh > 0 && gpu_.Ctx()) {
                    if (popup_.open) popup_.Close();
                    spec_pause_until_ = NowSec() + 0.22;
                    gpu_.Resize(nw, nh, dpi_);
                    ComputeLayout(restored);
                    dirty_.MarkFull();
                    RenderFrame(!in_size_move_);
                    UpdateAnimTimer();
                    UpdateEnvPollTimer();
                    if (restored) RefreshAsioBusyIfChanged();
                }
                return 0;
            }

            case WM_ACTIVATE:
                if (LOWORD(wp) != WA_INACTIVE) {
                    RefreshAsioBusyIfChanged();
                }
                break;

            case WM_DPICHANGED: {
                dpi_ = static_cast<float>(HIWORD(wp));
                auto* prc = reinterpret_cast<const RECT*>(lp);
                SetWindowPos(hwnd, nullptr, prc->left, prc->top,
                             prc->right - prc->left, prc->bottom - prc->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                InvalidateAllRegions();
                ComputeLayout(true);
                dirty_.MarkFull();
                RenderFrame(true);
                return 0;
            }

            case WM_PAINT: {
                PAINTSTRUCT ps{};
                BeginPaint(hwnd, &ps);
                EndPaint(hwnd, &ps);
                if (!minimized_ && gpu_.Ctx()) {
                    dirty_.MarkFull();
                    RenderFrame(true);
                }
                return 0;
            }

            case WM_TIMER:
                if (wp == kAnimTimerId && !minimized_) OnAnimTick();
                else if (wp == kPeqDebTimerId) { KillTimer(hwnd, kPeqDebTimerId); ApplyPreDspLiveNow(); }
                else if (wp == kSpDebTimerId)  { KillTimer(hwnd, kSpDebTimerId);  ApplyPreDspLiveNow(); }
                else if (wp == kEnvPollTimerId) { RefreshAsioBusyIfChanged(); }
                else if (wp == kToastTimerId) {
                    KillTimer(hwnd, kToastTimerId);
                    player_toast_text_.clear();
                    player_toast_is_error_ = false;
                    toast_undo_tracks_.clear();
                    player_list_reg_.MarkDirty();
                    if (active_tab_ == MainTab::Player) SchedulePartialRedraw(player_list_reg_.rect);
                }
                return 0;

            case WM_FRAME_TICK:
                // Defer rendering if ANY mouse button or keyboard input is currently queued (use LOWORD, not HIWORD!).
                // Acknowledge AFTER OnAnimTick() completes so FramePacer never queues back-to-back ticks during Present1().
                if (!minimized_) {
                    if (LOWORD(GetQueueStatus(QS_MOUSEBUTTON | QS_KEY)) == 0) {
                        OnAnimTick();
                    } else {
                        ++render_input_deferred_count_;
                    }
                }
                frame_pacer_.AcknowledgeTick();
                return 0;

            case WM_CAPTURECHANGED:
            case WM_CANCELMODE:
                CancelAllDrags();
                return 0;

            case WM_ENGINE_EVENT:
                ProcessEngineEvents();
                return 0;

            case WM_THUMB_READY:
                ProcessReadyThumbs();
                return 0;

            case WM_SCAN_FOLDER_DONE: {
                auto* res = reinterpret_cast<FolderScanResult*>(lp);
                if (res) {
                    const bool stale = !scan_gen_ || (res->gen != scan_gen_->load());
                    if (!stale) {
                        scanning_folder_ = false;
                        scanning_folder_path_.clear();
                        scan_has_cached_preview_ = false;

                        if (res->playlist_idx >= 0) {
                            if (viewing_playlist_idx_ == res->playlist_idx) {
                                const bool unchanged = audio_tags::TracksVisuallyEqual(source_tracks_, res->tracks);
                                folder_label_ = res->folder_label;
                                folder_hit_limit_ = false;
                                if (!unchanged) {
                                    source_tracks_ = std::move(res->tracks);
                                    ApplySearchFilter(false);
                                }
                            }
                        } else if (viewing_playlist_idx_ < 0) {
                            const bool same_folder = !loaded_folder_path_.empty() &&
                                (audio_tags::NormPathKey(loaded_folder_path_) == audio_tags::NormPathKey(res->folder_path));
                            const bool unchanged = same_folder &&
                                (folder_hit_limit_ == res->hit_limit) &&
                                audio_tags::TracksVisuallyEqual(source_tracks_, res->tracks);

                            loaded_folder_path_ = res->folder_path;
                            folder_label_ = res->folder_label;
                            folder_hit_limit_ = res->hit_limit;

                            if (!unchanged) {
                                source_tracks_ = std::move(res->tracks);
                                ApplySearchFilter(!same_folder);
                                if (active_album_detail_ >= static_cast<int>(albums_.size())) {
                                    active_album_detail_ = -1;
                                }
                            }
                            if (auto_open_album_idx_ >= 0 && auto_open_album_idx_ < static_cast<int>(albums_.size())) {
                                active_album_detail_ = auto_open_album_idx_;
                                auto_open_album_idx_ = -1;
                                RebuildInteractiveRects();
                            }
                            EnsureAllRootFoldersCachedAsync();
                        }
                        player_list_reg_.MarkDirty();
                        footer_reg_.MarkDirty();
                        if (now_playing_open_) {
                            dirty_.MarkFull();
                            RenderFrame(true);
                        } else {
                            SchedulePartialRedraw(player_list_reg_.rect);
                            SchedulePartialRedraw(footer_reg_.rect);
                        }
                    }
                    delete res;
                }
                return 0;
            }

            case WM_SEARCH_INDEX_DONE: {
                indexing_search_folders_ = false;
                if (search_active_ && search_all_folders_ && viewing_playlist_idx_ < 0) {
                    ApplySearchFilter(false);
                }
                player_list_reg_.MarkDirty();
                if (active_tab_ == MainTab::Player) SchedulePartialRedraw(player_list_reg_.rect);
                return 0;
            }

            case WM_LYRICS_READY: {
                LyricsResult res;
                if (lyrics_loader_.PopResult(res)) {
                    if (res.req_id == lyrics_req_id_) {
                        lyrics_loading_ = false;
                        has_current_lyrics_ = res.found;
                        current_lyrics_ = res.found ? std::move(res.lyrics) : TrackLyrics{};
                        np_lyrics_scroll_y_ = 0.0f;
                        np_lyrics_focus_idx_ = -1.0f;
                        np_lyrics_scroller_.Stop();
                        np_lyrics_manual_until_ = 0.0;
                        if (now_playing_open_) {
                            dirty_.MarkFull();
                            RenderFrame(true);
                        }
                    }
                }
                return 0;
            }

            case WM_DIAG_DONE: {
                auto* path = reinterpret_cast<std::wstring*>(lp);
                diag_busy_ = false;
                settings_bar_reg_.MarkDirty();
                if (active_tab_ == MainTab::Settings) SchedulePartialRedraw(settings_bar_reg_.rect);
                if (path) {
                    std::wstring msg_txt = T(L"診断レポートを保存しました:\n\n", L"Diagnostic report saved:\n\n") + *path;
                    std::wstring arg = L"/select,\"" + *path + L"\"";
                    ShellExecuteW(hwnd_, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
                    MessageBoxW(hwnd_, msg_txt.c_str(), L"Aurallis Core — Diagnostic Report", MB_ICONINFORMATION);
                    delete path;
                }
                return 0;
            }

            case WM_UPDATE_CHECK_DONE: {
                auto* info = reinterpret_cast<UpdateInfo*>(lp);
                update_checking_ = false;
                if (info) {
                    latest_update_ = *info;
                    has_update_result_ = true;
                    delete info;
                }
                about_reg_.MarkDirty();
                settings_bar_reg_.MarkDirty();
                footer_reg_.MarkDirty();
                dirty_.MarkFull();
                RenderFrame(true);
                return 0;
            }

            case WM_UPDATE_PROGRESS: {
                update_progress_pct_ = static_cast<int>(wp);
                about_reg_.MarkDirty();
                if (active_tab_ == MainTab::Settings && settings_subtab_ == 1) {
                    SchedulePartialRedraw(about_reg_.rect);
                }
                return 0;
            }

            case WM_UPDATE_DOWNLOAD_DONE: {
                auto* res = reinterpret_cast<UpdateDownloadResult*>(lp);
                update_downloading_ = false;
                about_reg_.MarkDirty();
                if (active_tab_ == MainTab::Settings && settings_subtab_ == 1) {
                    SchedulePartialRedraw(about_reg_.rect);
                }
                if (res) {
                    if (res->ok && !res->zip_path.empty()) {
                        std::wstring msg_txt = T(
                            L"最新バージョンのダウンロードと SHA-256 検証が完了しました。\nアプリを終了して自動アップデートを適用しますか？",
                            L"Update downloaded and verified (SHA-256).\nClose the app and apply the update now?");
                        if (MessageBoxW(hwnd_, msg_txt.c_str(), L"Aurallis Core — Update", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                            if (active_) StopSession();
                            if (updater::LaunchSelfUpdateScript(res->zip_path, app_dir_, GetCurrentProcessId())) {
                                SaveAllNow();
                                DestroyWindow(hwnd_);
                            }
                        }
                    } else {
                        std::wstring err_txt = T(L"アップデートのダウンロードに失敗しました:\n", L"Update download failed:\n") + res->error;
                        MessageBoxW(hwnd_, err_txt.c_str(), L"Aurallis Core — Update", MB_ICONERROR);
                    }
                    delete res;
                }
                return 0;
            }

            case WM_DROPFILES:
                OnDropFiles(reinterpret_cast<HDROP>(wp));
                return 0;

            case WM_XBUTTONUP: {
                if (GET_XBUTTON_WPARAM(wp) == XBUTTON1) {
                    if (now_playing_open_) { CloseNowPlayingOverlay(); return TRUE; }
                    if (NavigatePlayerBack()) return TRUE;
                }
                return 0;
            }

            case WM_APPCOMMAND: {
                if (GET_APPCOMMAND_LPARAM(lp) == APPCOMMAND_BROWSER_BACKWARD) {
                    if (now_playing_open_) { CloseNowPlayingOverlay(); return TRUE; }
                    if (NavigatePlayerBack()) return TRUE;
                }
                break;
            }

            case WM_MOUSEMOVE: {
                float mx = static_cast<float>(GET_X_LPARAM(lp)) / gpu_.Scale();
                float my = static_cast<float>(GET_Y_LPARAM(lp)) / gpu_.Scale();
                OnMouseMove(mx, my);
                return 0;
            }

            case WM_LBUTTONDOWN: {
                SetFocus(hwnd);
                float mx = static_cast<float>(GET_X_LPARAM(lp)) / gpu_.Scale();
                float my = static_cast<float>(GET_Y_LPARAM(lp)) / gpu_.Scale();
                OnLeftDown(mx, my, false);
                return 0;
            }

            case WM_LBUTTONDBLCLK: {
                float mx = static_cast<float>(GET_X_LPARAM(lp)) / gpu_.Scale();
                float my = static_cast<float>(GET_Y_LPARAM(lp)) / gpu_.Scale();
                OnLeftDown(mx, my, true);
                return 0;
            }

            case WM_LBUTTONUP: {
                float mx = static_cast<float>(GET_X_LPARAM(lp)) / gpu_.Scale();
                float my = static_cast<float>(GET_Y_LPARAM(lp)) / gpu_.Scale();
                OnLeftUp(mx, my);
                return 0;
            }

            case WM_MBUTTONDOWN: {
                float mx = static_cast<float>(GET_X_LPARAM(lp)) / gpu_.Scale();
                float my = static_cast<float>(GET_Y_LPARAM(lp)) / gpu_.Scale();
                if (IsOverActiveVolumeDial(mx, my)) ToggleMute();
                return 0;
            }

            case WM_MOUSEWHEEL: {
                POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                ScreenToClient(hwnd, &pt);
                float mx = static_cast<float>(pt.x) / gpu_.Scale();
                float my = static_cast<float>(pt.y) / gpu_.Scale();
                OnMouseWheel(mx, my, GET_WHEEL_DELTA_WPARAM(wp), (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT) != 0);
                return 0;
            }

            case WM_KEYDOWN:
                OnKeyDown(static_cast<UINT>(wp));
                return 0;

            case WM_CHAR:
                if (OnChar(static_cast<wchar_t>(wp))) return 0;
                break;

            case WM_IME_STARTCOMPOSITION:
                if (search_focused_ && active_tab_ == MainTab::Player) {
                    UpdateImePosition();
                }
                break;

            case WM_IME_COMPOSITION:
                if (search_focused_ && active_tab_ == MainTab::Player && OnImeComposition(lp)) {
                    return 0;
                }
                break;

            case WM_IME_ENDCOMPOSITION:
                if (!ime_comp_str_.empty()) {
                    ime_comp_str_.clear();
                    player_list_reg_.MarkDirty();
                    if (active_tab_ == MainTab::Player) SchedulePartialRedraw(player_list_reg_.rect);
                }
                break;

            case WM_CLOSE:
                SaveAllNow();
                if (engine_ && engine_->IsRunning()) {
                    close_pending_ = true;
                    StopSession();
                    return 0;
                }
                DestroyWindow(hwnd);
                return 0;

            case WM_DESTROY:
                frame_pacer_.StopThread();
                KillTimer(hwnd, kAnimTimerId);
                KillTimer(hwnd, kPeqDebTimerId);
                KillTimer(hwnd, kSpDebTimerId);
                KillTimer(hwnd, kToastTimerId);
                KillTimer(hwnd, kEnvPollTimerId);
                env_poll_timer_on_ = false;
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    // =========================================================================
    // Incremental Layout Engine (all 4 Aurallis Core views)
    // =========================================================================
    void ApplyWindowCaptionTheme() {
        if (!hwnd_) return;
        BOOL dark = theme::IsLightMode() ? FALSE : TRUE;
        DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark));
        COLORREF caption_col = theme::IsLightMode() ? RGB(241, 247, 255) : RGB(13, 13, 15);
        DwmSetWindowAttribute(hwnd_, 35, &caption_col, sizeof(caption_col));
    }

    void CancelAllDrags() {
        bool any = dragging_volume_ || dragging_transport_vol_ || dragging_seek_ || dragging_np_seek_ ||
                   dragging_norm_lufs_ || dragging_list_scrollbar_ || dragging_np_scrollbar_ ||
                   (dragging_peq_node_ >= 0) || (drag_knob_id_ != 0) || (dragging_np_queue_idx_ >= 0) ||
                   popup_.dragging_scrollbar || (pressed_id_ != 0);
        dragging_volume_ = false;
        dragging_transport_vol_ = false;
        dragging_seek_ = false;
        dragging_np_seek_ = false;
        dragging_norm_lufs_ = false;
        dragging_list_scrollbar_ = false;
        dragging_np_scrollbar_ = false;
        dragging_peq_node_ = -1;
        drag_knob_id_ = 0;
        dragging_np_queue_idx_ = -1;
        np_queue_drag_target_ = -1;
        popup_.dragging_scrollbar = false;
        pressed_id_ = 0;
        if (any) {
            ++render_capture_cancel_count_;
            RecordRenderLog("Capture/drag state reset via WM_CAPTURECHANGED/WM_CANCELMODE");
        }
    }

    void RecordRenderLog(const std::string& msg) {
        std::time_t now = std::time(nullptr);
        std::tm tm{}; localtime_s(&tm, &now);
        char ts[32];
        std::snprintf(ts, sizeof(ts), "[%02d:%02d:%02d] ", tm.tm_hour, tm.tm_min, tm.tm_sec);
        recent_render_logs_.push_back(std::string(ts) + msg);
        while (recent_render_logs_.size() > 60) recent_render_logs_.pop_front();
    }

    void SetLightMode(bool light) {
        if (prefs_.light_mode == light) return;
        prefs_.light_mode = light;
        theme::ApplyTheme(prefs_.light_mode);
        ApplyWindowCaptionTheme();
        SaveAllNow();
        InvalidateAllRegions();
        dirty_.MarkFull();
        RenderFrame(true);
    }

    void ToggleLightMode() {
        SetLightMode(!prefs_.light_mode);
    }

    void InvalidateAllRegions() {
        backdrop_reg_.MarkDirty();
        header_reg_.MarkDirty();
        footer_reg_.MarkDirty();
        home_signal_reg_.MarkDirty();
        home_controls_reg_.MarkDirty();
        home_volume_reg_.MarkDirty();
        dsp_spatial_reg_.MarkDirty();
        dsp_peq_reg_.MarkDirty();
        dsp_stage_reg_.MarkDirty();
        dsp_loud_reg_.MarkDirty();
        dsp_conv_reg_.MarkDirty();
        header_reg_.MarkDirty();
        footer_reg_.MarkDirty();
        player_list_reg_.MarkDirty();
        settings_bar_reg_.MarkDirty();
        settings_io_reg_.MarkDirty();
        settings_engine_reg_.MarkDirty();
        about_reg_.MarkDirty();
        dirty_.MarkFull();
    }

    void ComputeLayout(bool force_all = false) {
        float W = gpu_.WidthDip();
        float H = gpu_.HeightDip();
        float dpi = gpu_.Dpi();
        ui_sc_ = std::clamp(std::min(W / 1380.0f, H / 900.0f), 0.94f, 1.36f);
        constexpr float sidebar_w = 228.0f;
        constexpr float transport_h = 76.0f;
        constexpr float pad = 22.0f;
        constexpr float gap = 16.0f;

        backdrop_reg_.SetBounds(D2D1::RectF(0.0f, 0.0f, W, H), dpi, true);
        // header_reg_ hosts the persistent Left Sidebar; footer_reg_ hosts the Dedicated Bottom Transport Bar
        header_reg_.SetBounds(D2D1::RectF(0.0f, 0.0f, sidebar_w, std::max(100.0f, H - transport_h)), dpi, true);
        footer_reg_.SetBounds(D2D1::RectF(0.0f, std::max(100.0f, H - transport_h), W, H), dpi, true);

        canvas_rect_ = D2D1::RectF(sidebar_w, 0.0f, W, std::max(100.0f, H - transport_h));
        D2D1_RECT_F body = D2D1::RectF(canvas_rect_.left + pad, canvas_rect_.top + 20.0f,
                                       canvas_rect_.right - pad, canvas_rect_.bottom - 18.0f);
        float bw = std::max(300.0f, theme::RectW(body));

        auto tab_vis = [&](MainTab t) {
            return active_tab_ == t || (tab_anim_t_ < 1.0f && prev_tab_ == t);
        };

        // 1. HOME (Signal Path + Recessed OLED Spectrum top row; Sound Control/Organic + Volume bottom row; zero warning banner)
        bool show_home = tab_vis(MainTab::Home);
        home_banner_rect_ = D2D1::RectF(0, 0, 0, 0);
        float ht = body.top;
        float hh = std::max(240.0f, body.bottom - ht);
        float top_h = std::clamp(hh * 0.37f, 186.0f, 276.0f);
        float sig_w = std::clamp(bw * 0.57f, 380.0f, bw - 280.0f);
        home_signal_reg_.SetBounds(D2D1::RectF(body.left, ht, body.left + sig_w, ht + top_h), dpi, show_home);
        home_spec_rect_ = D2D1::RectF(body.left + sig_w + gap, ht, body.right, ht + top_h);

        float bot_t = ht + top_h + gap;
        float vol_w = std::clamp(bw * 0.28f, 286.0f, 360.0f);
        home_controls_reg_.SetBounds(D2D1::RectF(body.left, bot_t, body.right - vol_w - gap, body.bottom), dpi, show_home);
        home_volume_reg_.SetBounds(D2D1::RectF(body.right - vol_w, bot_t, body.right, body.bottom), dpi, show_home);

        // 2. PEQ / SPATIAL AUDIO (34% Spatial + 66% PEQ top, 3 DSP cards bottom)
        bool show_dsp = tab_vis(MainTab::PeqDsp);
        float dh = std::max(280.0f, theme::RectH(body));
        float dsp_bot_h = std::clamp(dh * 0.24f, 148.0f, 224.0f);
        float dsp_top_b = body.bottom - dsp_bot_h - gap;
        float sp_w = std::clamp(bw * 0.34f, 280.0f, 420.0f);
        dsp_spatial_reg_.SetBounds(D2D1::RectF(body.left, body.top, body.left + sp_w, dsp_top_b), dpi, show_dsp);
        dsp_peq_reg_.SetBounds(D2D1::RectF(body.left + sp_w + gap, body.top, body.right, dsp_top_b), dpi, show_dsp);

        float dsp_bot_t = dsp_top_b + gap;
        float c3_w = (bw - gap * 2.0f) / 3.0f;
        dsp_stage_reg_.SetBounds(D2D1::RectF(body.left, dsp_bot_t, body.left + c3_w, body.bottom), dpi, show_dsp);
        dsp_loud_reg_.SetBounds(D2D1::RectF(body.left + c3_w + gap, dsp_bot_t, body.left + 2.0f * c3_w + gap, body.bottom), dpi, show_dsp);
        dsp_conv_reg_.SetBounds(D2D1::RectF(body.left + 2.0f * (c3_w + gap), dsp_bot_t, body.right, body.bottom), dpi, show_dsp);

        // 3. LIBRARY (Full Main Canvas dedicated to borderless Albums / Tracks / Artists; folders & transport live in Sidebar + Bottom Bar)
        bool show_pl = tab_vis(MainTab::Player);
        player_banner_rect_ = D2D1::RectF(0, 0, 0, 0);
        player_side_reg_.SetBounds(D2D1::RectF(0, 0, 0, 0), dpi, false);
        player_deck_reg_.SetBounds(D2D1::RectF(0, 0, 0, 0), dpi, false);
        player_spec_rect_ = D2D1::RectF(0, 0, 0, 0);
        player_list_reg_.SetBounds(canvas_rect_, dpi, show_pl);

        // 4. SETTINGS & ABOUT (Material 3 List-Detail: Left Category Rail + Right Scrollable Fluent 2 Groups)
        bool show_set = tab_vis(MainTab::Settings);
        float sbar_h = 38.0f;
        settings_bar_reg_.SetBounds(D2D1::RectF(body.left, body.top, body.right, body.top + sbar_h), dpi, show_set);
        float sc_t = body.top + sbar_h + 16.0f;
        float cat_w = std::clamp(bw * 0.17f, 176.0f, 204.0f);
        float pane_l = body.left + cat_w + 20.0f;
        float pane_r = std::min(body.right, pane_l + 880.0f);
        settings_io_reg_.SetBounds(D2D1::RectF(body.left, sc_t, body.left + cat_w, body.bottom), dpi, show_set && settings_subtab_ == 0);
        settings_engine_reg_.SetBounds(D2D1::RectF(pane_l, sc_t, std::max(pane_l + 320.0f, pane_r), body.bottom), dpi, show_set && settings_subtab_ == 0);
        about_reg_.SetBounds(D2D1::RectF(body.left, sc_t, body.right, body.bottom), dpi, show_set && settings_subtab_ == 1);

        if (force_all) InvalidateAllRegions();
        RebuildInteractiveRects();
    }

    void RebuildInteractiveRects() {
        knobs_.clear();
        combos_.clear();

        // === ZONE 1: PERSISTENT LEFT SIDEBAR (header_reg_) ===
        // Unified Top Source & Engine Card: [Player | ASIO Input] + Theme Toggle + Status + Conditional Start/Stop
        const auto& sb_r = header_reg_.rect;
        float sx0 = sb_r.left + 12.0f;
        float sx1 = sb_r.right - 12.0f;
        float sw_in = std::max(120.0f, sx1 - sx0);
        const bool is_ext_mode = IsExternalMode();
        const bool show_action_btn = active_ || is_ext_mode; // Abolished Start Input button in Player stopped state!

        float card_t = sb_r.top + 14.0f;
        float card_pad = 10.0f;
        float src_y = card_t + card_pad;
        float src_h = 30.0f;
        float theme_btn_sz = 30.0f;
        float cx0 = sx0 + card_pad;
        float cx1 = sx1 - card_pad;
        header_theme_rect_ = D2D1::RectF(cx1 - theme_btn_sz, src_y, cx1, src_y + theme_btn_sz);
        src_seg_bg_rect_ = D2D1::RectF(cx0, src_y, header_theme_rect_.left - 6.0f, src_y + src_h);
        float src_hw = (theme::RectW(src_seg_bg_rect_) - 8.0f) * 0.5f;
        src_player_rect_ = D2D1::RectF(src_seg_bg_rect_.left + 3.0f, src_seg_bg_rect_.top + 3.0f,
                                       src_seg_bg_rect_.left + 3.0f + src_hw, src_seg_bg_rect_.bottom - 3.0f);
        src_asio_rect_   = D2D1::RectF(src_player_rect_.right + 2.0f, src_seg_bg_rect_.top + 3.0f,
                                       src_seg_bg_rect_.right - 3.0f, src_seg_bg_rect_.bottom - 3.0f);

        float card_h = show_action_btn ? 128.0f : 94.0f;
        sidebar_status_rect_ = D2D1::RectF(sx0, card_t, sx1, card_t + card_h);
        D2D1_RECT_F act_r = D2D1::RectF(cx0, sidebar_status_rect_.bottom - 36.0f, cx1, sidebar_status_rect_.bottom - 10.0f);
        if (active_) {
            stop_btn_rect_ = act_r;
            start_btn_rect_ = D2D1::RectF(0, 0, 0, 0);
        } else if (is_ext_mode) {
            start_btn_rect_ = act_r;
            stop_btn_rect_ = D2D1::RectF(0, 0, 0, 0);
        } else {
            start_btn_rect_ = D2D1::RectF(0, 0, 0, 0);
            stop_btn_rect_ = D2D1::RectF(0, 0, 0, 0);
        }
        diag_btn_rect_ = D2D1::RectF(0, 0, 0, 0);

        // Primary 5-Item Navigation Rail (4px Fluent 2 grid)
        float ny = sidebar_status_rect_.bottom + 14.0f;
        float nh = 36.0f;
        float ng = 4.0f;
        nav_nowplaying_rect_ = D2D1::RectF(sx0, ny, sx1, ny + nh); ny += nh + ng;
        nav_player_rect_     = D2D1::RectF(sx0, ny, sx1, ny + nh); ny += nh + ng;
        nav_home_rect_       = D2D1::RectF(sx0, ny, sx1, ny + nh); ny += nh + ng;
        nav_peq_rect_        = D2D1::RectF(sx0, ny, sx1, ny + nh); ny += nh + ng;
        nav_settings_rect_   = D2D1::RectF(sx0, ny, sx1, ny + nh); ny += nh + 14.0f;

        // Integrated Folders / Playlists Browser fills remaining Sidebar height cleanly
        float lib_top = ny + 8.0f;
        float lib_bot = sb_r.bottom - 14.0f;
        float tab_h = 26.0f;
        pl_side_seg_bg_rect_ = D2D1::RectF(sx0, lib_top, sx1, lib_top + tab_h);
        pl_tab_folders_rect_   = D2D1::RectF(pl_side_seg_bg_rect_.left + 2.5f, pl_side_seg_bg_rect_.top + 2.5f,
                                             pl_side_seg_bg_rect_.left + 2.5f + (sw_in - 7.0f) * 0.5f, pl_side_seg_bg_rect_.bottom - 2.5f);
        pl_tab_playlists_rect_ = D2D1::RectF(pl_tab_folders_rect_.right + 2.0f, pl_side_seg_bg_rect_.top + 2.5f,
                                             pl_side_seg_bg_rect_.right - 2.5f, pl_side_seg_bg_rect_.bottom - 2.5f);

        float sbh = 26.0f;
        if (lib_.left_tab == 0) {
            float half_w = (sw_in - 6.0f) * 0.5f;
            pl_side_add_rect_ = D2D1::RectF(sx0, lib_bot - sbh, sx0 + half_w, lib_bot);
            pl_side_del_rect_ = D2D1::RectF(pl_side_add_rect_.right + 6.0f, lib_bot - sbh, sx1, lib_bot);
            pl_pl_new_rect_ = pl_pl_ren_rect_ = pl_pl_del_rect_ = pl_pl_up_rect_ = pl_pl_dn_rect_ = D2D1::RectF(0, 0, 0, 0);
            pl_side_list_rect_ = D2D1::RectF(sx0, pl_side_seg_bg_rect_.bottom + 6.0f, sx1, pl_side_add_rect_.top - 6.0f);
        } else {
            float row2_t = lib_bot - sbh;
            float row1_t = row2_t - 4.0f - sbh;
            float w3 = (sw_in - 8.0f) / 3.0f;
            pl_pl_new_rect_ = D2D1::RectF(sx0, row1_t, sx0 + w3, row1_t + sbh);
            pl_pl_ren_rect_ = D2D1::RectF(sx0 + w3 + 4.0f, row1_t, sx0 + 2.0f * w3 + 4.0f, row1_t + sbh);
            pl_pl_del_rect_ = D2D1::RectF(sx0 + 2.0f * w3 + 8.0f, row1_t, sx1, row1_t + sbh);
            float ord_w = 28.0f;
            float m3u_w = (sw_in - ord_w * 2.0f - 12.0f) * 0.5f;
            pl_pl_up_rect_    = D2D1::RectF(sx0, row2_t, sx0 + ord_w, row2_t + sbh);
            pl_pl_dn_rect_    = D2D1::RectF(pl_pl_up_rect_.right + 4.0f, row2_t, pl_pl_up_rect_.right + 4.0f + ord_w, row2_t + sbh);
            pl_side_add_rect_ = D2D1::RectF(pl_pl_dn_rect_.right + 4.0f, row2_t, pl_pl_dn_rect_.right + 4.0f + m3u_w, row2_t + sbh);
            pl_side_del_rect_ = D2D1::RectF(pl_side_add_rect_.right + 4.0f, row2_t, sx1, row2_t + sbh);
            pl_side_list_rect_ = D2D1::RectF(sx0, pl_side_seg_bg_rect_.bottom + 6.0f, sx1, row1_t - 6.0f);
        }

        // === ZONE 3: DEDICATED FULL-WIDTH BOTTOM TRANSPORT BAR (footer_reg_) ===
        const auto& fr = footer_reg_.rect;
        float fw = theme::RectW(fr);
        float fcy = (fr.top + fr.bottom) * 0.5f;
        const bool is_np_tab = (active_tab_ == MainTab::NowPlaying);

        // Left: Clickable Current Track Area (Hidden on Now Playing to eliminate duplicated track/artist/format info!)
        float left_w_tr = std::clamp(fw * 0.24f, 220.0f, 300.0f);
        if (is_np_tab) {
            transport_track_rect_ = D2D1::RectF(0, 0, 0, 0);
        } else {
            transport_track_rect_ = D2D1::RectF(fr.left + 16.0f, fr.top + 12.0f, fr.left + 16.0f + left_w_tr, fr.bottom - 12.0f);
        }

        // Right: Speaker Mute + Horizontal Volume Slider + dB Readout
        float vol_lbl_w = 52.0f;
        float vol_sl_w = 104.0f;
        float mute_sz = 28.0f;
        float right_x1 = fr.right - 18.0f;
        transport_vol_rect_  = D2D1::RectF(right_x1 - vol_lbl_w - 8.0f - vol_sl_w, fcy - 12.0f, right_x1 - vol_lbl_w - 8.0f, fcy + 12.0f);
        transport_mute_rect_ = D2D1::RectF(transport_vol_rect_.left - 6.0f - mute_sz, fcy - mute_sz * 0.5f, transport_vol_rect_.left - 6.0f, fcy + mute_sz * 0.5f);

        // Center: Transport Buttons + Scrubbable Progress Bar
        float center_l = fr.left + 16.0f + left_w_tr + 20.0f;
        float center_r = transport_mute_rect_.left - 24.0f;
        float center_w = std::clamp(center_r - center_l, 240.0f, 560.0f);
        float center_cx = is_np_tab ? (fr.left + fw * 0.5f) : ((center_l + center_r) * 0.5f);
        float c_x0 = center_cx - center_w * 0.5f;
        float c_x1 = center_cx + center_w * 0.5f;

        float play_sz = 36.0f;
        float sm_sz = 30.0f;
        float btn_gap = 10.0f;
        float btn_cy = fr.top + 26.0f;
        // On Now Playing, omit duplicated heart button (heart sits beside track title on main stage)
        float tot_bw = is_np_tab ? (sm_sz * 4.0f + play_sz + btn_gap * 4.0f)
                                 : (sm_sz * 5.0f + play_sz + btn_gap * 5.0f);
        float bx = center_cx - tot_bw * 0.5f;
        player_shuffle_rect_  = D2D1::RectF(bx, btn_cy - sm_sz * 0.5f, bx + sm_sz, btn_cy + sm_sz * 0.5f); bx += sm_sz + btn_gap;
        player_prev_rect_     = D2D1::RectF(bx, btn_cy - sm_sz * 0.5f, bx + sm_sz, btn_cy + sm_sz * 0.5f); bx += sm_sz + btn_gap;
        player_play_rect_     = D2D1::RectF(bx, btn_cy - play_sz * 0.5f, bx + play_sz, btn_cy + play_sz * 0.5f); bx += play_sz + btn_gap;
        player_next_rect_     = D2D1::RectF(bx, btn_cy - sm_sz * 0.5f, bx + sm_sz, btn_cy + sm_sz * 0.5f); bx += sm_sz + btn_gap;
        player_repeat_rect_   = D2D1::RectF(bx, btn_cy - sm_sz * 0.5f, bx + sm_sz, btn_cy + sm_sz * 0.5f); bx += sm_sz + btn_gap;
        player_deck_fav_rect_ = is_np_tab ? D2D1::RectF(0, 0, 0, 0)
                                          : D2D1::RectF(bx, btn_cy - sm_sz * 0.5f, bx + sm_sz, btn_cy + sm_sz * 0.5f);
        player_stop_rect_ = D2D1::RectF(0, 0, 0, 0);
        player_mute_rect_ = D2D1::RectF(0, 0, 0, 0);
        player_art_rect_ = D2D1::RectF(0, 0, 0, 0);

        // Scrubbable progress bar centered below transport buttons
        float time_w = 42.0f;
        player_seek_rect_ = D2D1::RectF(c_x0 + time_w + 8.0f, fr.bottom - 24.0f, c_x1 - time_w - 8.0f, fr.bottom - 8.0f);
        mini_player_layout_.visible = false;

        // Embedded Now Playing Layout inside Main Content Canvas
        np_layout_ = nowplaying::ComputeFullscreenLayout(canvas_rect_, ui_sc_, np_show_spectrum_ || np_show_vu_, true);

        // HOME controls + embedded Aurallis Organic Engine Deck
        if (active_tab_ == MainTab::Home) {
            const auto& r = home_controls_reg_.rect;
            float x0 = r.left + 16.0f;
            float x1 = r.right - 16.0f;
            float inner_w = std::max(280.0f, x1 - x0);
            float left_w = inner_w * 0.41f;
            float right_x = x0 + left_w + 14.0f;
            float y0 = r.top + 48.0f;
            float avail_h = std::max(180.0f, r.bottom - y0 - 12.0f);
            float rh = std::min(56.0f, (avail_h - 24.0f) * 0.25f);
            float rg = std::max(6.0f, (avail_h - rh * 4.0f) / 3.0f);

            combos_.push_back({ CMB_MODE, D2D1::RectF(x0, y0, x0 + left_w, y0 + rh), !active_ });
            combos_.push_back({ CMB_RATE, D2D1::RectF(right_x, y0, x1, y0 + rh), !active_ });

            // Sound Control header: [i] + [かんたん | 高度] segmented toggle
            float sc_tog_w = 136.0f;
            float sc_tog_h = 22.0f;
            float sc_tog_y = r.top + 8.0f;
            sc_mode_easy_rect_ = D2D1::RectF(r.right - 14.0f - sc_tog_w, sc_tog_y, r.right - 14.0f - sc_tog_w * 0.5f, sc_tog_y + sc_tog_h);
            sc_mode_adv_rect_  = D2D1::RectF(sc_mode_easy_rect_.right, sc_tog_y, r.right - 14.0f, sc_tog_y + sc_tog_h);
            info_sc_rect_      = D2D1::RectF(sc_mode_easy_rect_.left - 26.0f, sc_tog_y + 1.0f, sc_mode_easy_rect_.left - 6.0f, sc_tog_y + 21.0f);

            info_one_rect_ = info_nx_rect_ = info_mod_rect_ = D2D1::RectF(0, 0, 0, 0);
            easy_reset_rect_ = D2D1::RectF(0, 0, 0, 0);
            for (int i = 0; i < 3; ++i) easy_load_rects_[i] = D2D1::RectF(0, 0, 0, 0);
            for (int i = 0; i < 4; ++i) easy_style_rects_[i] = D2D1::RectF(0, 0, 0, 0);

            if (prefs_.sound_control_mode == 0) {
                // Easy mode left column: Load (Low/Mid/High) + Sound Style (4 tiles) + Applied Summary & Info
                float ey1 = y0 + (rh + rg);
                float e_avail = std::max(140.0f, (r.bottom - 12.0f) - ey1);
                float load_top = ey1 + 19.0f;
                float load_h = std::clamp(e_avail * 0.17f, 26.0f, 34.0f);
                float lgap = 6.0f;
                float lw = (left_w - lgap * 2.0f) / 3.0f;
                for (int i = 0; i < 3; ++i) {
                    easy_load_rects_[i] = D2D1::RectF(x0 + i * (lw + lgap), load_top, x0 + i * (lw + lgap) + lw, load_top + load_h);
                }

                float style_lbl_y = load_top + load_h + 10.0f;
                float style_top = style_lbl_y + 19.0f;
                float sum_h = std::clamp(e_avail * 0.24f, 44.0f, 58.0f);
                float style_total_h = std::max(58.0f, (r.bottom - 12.0f) - sum_h - 10.0f - style_top);
                float sgap = 6.0f;
                float sw = (left_w - sgap) * 0.5f;
                float sh = std::clamp((style_total_h - sgap) * 0.5f, 26.0f, 42.0f);
                for (int i = 0; i < 4; ++i) {
                    int col = i % 2, row = i / 2;
                    float sx = x0 + col * (sw + sgap);
                    float sy = style_top + row * (sh + sgap);
                    easy_style_rects_[i] = D2D1::RectF(sx, sy, sx + sw, sy + sh);
                }

                float sum_top = std::max(style_top + sh * 2.0f + sgap + 8.0f, r.bottom - 12.0f - sum_h);
                easy_summary_rect_ = D2D1::RectF(x0, sum_top, x0 + left_w, r.bottom - 12.0f);
                float rbtn_w = 114.0f;
                easy_reset_rect_ = D2D1::RectF(easy_summary_rect_.right - rbtn_w - 8.0f, easy_summary_rect_.top + 8.0f,
                                               easy_summary_rect_.right - 8.0f, easy_summary_rect_.bottom - 8.0f);
                float smid_y = (easy_summary_rect_.top + easy_summary_rect_.bottom) * 0.5f;
                info_one_rect_   = D2D1::RectF(easy_reset_rect_.left - 24.0f, easy_summary_rect_.top + 4.0f,
                                               easy_reset_rect_.left - 6.0f, smid_y - 1.0f);
                info_mod_rect_   = D2D1::RectF(easy_reset_rect_.left - 24.0f, smid_y + 1.0f,
                                               easy_reset_rect_.left - 6.0f, easy_summary_rect_.bottom - 4.0f);
            } else {
                // Advanced mode left column: 1x Filter, Nx Filter, Modulator/Shaper + per-item [i] buttons
                D2D1_RECT_F r_one = D2D1::RectF(x0, y0 + (rh + rg), x0 + left_w, y0 + 2 * rh + rg);
                D2D1_RECT_F r_nx  = D2D1::RectF(x0, y0 + 2 * (rh + rg), x0 + left_w, y0 + 3 * rh + 2 * rg);
                D2D1_RECT_F r_mod = D2D1::RectF(x0, y0 + 3 * (rh + rg), x0 + left_w, y0 + 4 * rh + 3 * rg);
                combos_.push_back({ CMB_ONE, r_one, !stopping_ });
                combos_.push_back({ CMB_NX,  r_nx,  !stopping_ });
                combos_.push_back({ CMB_MOD, r_mod, !stopping_ });
                info_one_rect_ = D2D1::RectF(r_one.right - 20.0f, r_one.top, r_one.right, r_one.top + 20.0f);
                info_nx_rect_  = D2D1::RectF(r_nx.right - 20.0f,  r_nx.top,  r_nx.right,  r_nx.top + 20.0f);
                info_mod_rect_ = D2D1::RectF(r_mod.right - 20.0f, r_mod.top, r_mod.right, r_mod.top + 20.0f);
            }

            // Embedded Aurallis Organic Engine Deck (rows 1..3 right column)
            amp_deck_rect_ = D2D1::RectF(right_x, y0 + (rh + rg) + 4.0f, x1, r.bottom - 12.0f);
            float th_amp = std::clamp(24.0f * ui_sc_, 23.0f, 32.0f);
            float pw_amp = std::clamp(74.0f * ui_sc_, 70.0f, 98.0f);
            float vw_amp = std::clamp(88.0f * ui_sc_, 82.0f, 112.0f);
            amp_power_rect_ = D2D1::RectF(amp_deck_rect_.right - pw_amp - 10.0f, amp_deck_rect_.top + 8.0f,
                                          amp_deck_rect_.right - 10.0f, amp_deck_rect_.top + 8.0f + th_amp);
            if (prefs_.sound_control_mode == 0) {
                amp_voicing_rect_ = D2D1::RectF(0, 0, 0, 0);
                info_amp_rect_ = D2D1::RectF(amp_power_rect_.left - 26.0f, amp_deck_rect_.top + 9.0f,
                                             amp_power_rect_.left - 6.0f, amp_deck_rect_.top + 29.0f);
            } else {
                amp_voicing_rect_ = D2D1::RectF(amp_power_rect_.left - vw_amp - 6.0f, amp_deck_rect_.top + 8.0f,
                                                amp_power_rect_.left - 6.0f, amp_deck_rect_.top + 8.0f + th_amp);
                info_amp_rect_    = D2D1::RectF(amp_voicing_rect_.left - 26.0f, amp_deck_rect_.top + 9.0f,
                                                amp_voicing_rect_.left - 6.0f, amp_deck_rect_.top + 29.0f);
            }
            // Portrait aspect-locked visual box so fullscreen scales naturally without distortion
            float vis_top = amp_deck_rect_.top + 14.0f + th_amp;
            float vis_h = std::max(80.0f, (amp_deck_rect_.bottom - 10.0f) - vis_top);
            float vis_w = std::clamp(vis_h * 0.44f, 68.0f, 168.0f);
            amp_visual_rect_ = D2D1::RectF(amp_deck_rect_.left + 10.0f, vis_top,
                                           amp_deck_rect_.left + 10.0f + vis_w, amp_deck_rect_.bottom - 10.0f);
            float rx0 = amp_visual_rect_.right + 12.0f;
            float rx1 = amp_deck_rect_.right - 10.0f;
            float rw_all = std::max(160.0f, rx1 - rx0);

            if (prefs_.sound_control_mode == 0) {
                // Simplified Easy Organic Engine: Topology + Strength only (no rotary knobs / voicing button)
                float easy_top = vis_top + std::max(0.0f, (vis_h - 142.0f) * 0.35f);
                combos_.push_back({ CMB_AMP_MODE, D2D1::RectF(rx0, easy_top, rx1, easy_top + 54.0f), !stopping_ });
                float lbl_y = easy_top + 66.0f;
                amp_int_label_rect_ = D2D1::RectF(rx0, lbl_y, rx1, lbl_y + 18.0f);
                float seg_top = lbl_y + 20.0f;
                float seg_bot = seg_top + 34.0f;
                float seg_gap = 6.0f;
                float seg_w = (rx1 - rx0 - seg_gap * 2.0f) / 3.0f;
                for (int si = 0; si < 3; ++si) {
                    float sx = rx0 + si * (seg_w + seg_gap);
                    amp_int_rects_[si] = D2D1::RectF(sx, seg_top, sx + seg_w, seg_bot);
                }
            } else {
                float int_w = std::clamp(rw_all * 0.36f, 112.0f, 148.0f);
                float mode_w = std::max(120.0f, rw_all - int_w - 8.0f);
                combos_.push_back({ CMB_AMP_MODE, D2D1::RectF(rx0, vis_top - 2.0f, rx0 + mode_w, vis_top + 50.0f), !stopping_ });
                float ix0 = rx0 + mode_w + 8.0f;
                float seg_top = vis_top + 20.0f;
                float seg_bot = vis_top + 50.0f;
                float seg_gap = 2.0f;
                float seg_w = (rx1 - ix0 - seg_gap * 2.0f) / 3.0f;
                amp_int_label_rect_ = D2D1::RectF(ix0, vis_top - 2.0f, rx1, vis_top + 16.0f);
                for (int si = 0; si < 3; ++si) {
                    float sx = ix0 + si * (seg_w + seg_gap);
                    amp_int_rects_[si] = D2D1::RectF(sx, seg_top, sx + seg_w, seg_bot);
                }

                // 3 Organic rotary knobs below topology combo (Advanced mode only)
                auto prof = organic::GetProfile(prefs_.amp_mode);
                float avail_kh = std::max(72.0f, (amp_deck_rect_.bottom - 14.0f) - (vis_top + 54.0f));
                float kw = std::max(54.0f, (rx1 - rx0) / 3.0f);
                float kr = std::clamp(std::min(kw * 0.31f, (avail_kh - 44.0f) * 0.44f), 17.0f, 44.0f);
                float ky = vis_top + 54.0f + (avail_kh - 40.0f) * 0.5f;
                knobs_.push_back({ KNOB_AMP_DRIVE, D2D1::Point2F(rx0 + kw * 0.5f, ky), kr, 0, 100, (double)prof.def_drive, 2.0, false, !stopping_ });
                knobs_.push_back({ KNOB_AMP_IRON,  D2D1::Point2F(rx0 + kw * 1.5f, ky), kr, 0, 100, (double)prof.def_iron,  2.0, false, !stopping_ });
                knobs_.push_back({ KNOB_AMP_HARM,  D2D1::Point2F(rx0 + kw * 2.5f, ky), kr, 0, 100, (double)prof.def_harm,  2.0, false, !stopping_ });
            }

            // HOME Volume Dial + understated Loudness Normalization footer section
            const auto& vr = home_volume_reg_.rect;
            info_vol_rect_ = D2D1::RectF(vr.right - 34.0f, vr.top + 9.0f, vr.right - 14.0f, vr.top + 29.0f);
            float norm_h = std::clamp(theme::RectH(vr) * 0.27f, 118.0f, 144.0f);
            home_norm_box_rect_ = D2D1::RectF(vr.left + 16.0f, vr.bottom - 12.0f - norm_h, vr.right - 16.0f, vr.bottom - 12.0f);

            float v_top_area_b = home_norm_box_rect_.top - 12.0f;
            float v_av = std::max(140.0f, v_top_area_b - (vr.top + 42.0f));
            float mute_h = 30.0f;
            float dial_avail_h = std::max(90.0f, v_av - 56.0f - mute_h);
            home_dial_radius_ = std::clamp(std::min(theme::RectW(vr) * 0.24f, dial_avail_h * 0.44f), 42.0f, 92.0f);
            home_dial_center_ = D2D1::Point2F((vr.left + vr.right) * 0.5f, vr.top + 42.0f + dial_avail_h * 0.48f);
            float mute_w = std::clamp(theme::RectW(vr) * 0.54f, 136.0f, 210.0f);
            home_mute_rect_ = D2D1::RectF((vr.left + vr.right - mute_w) * 0.5f, v_top_area_b - mute_h,
                                          (vr.left + vr.right + mute_w) * 0.5f, v_top_area_b);

            // Understated Loudness Normalization interactive sub-rects (toggle + 2 modes + horizontal LUFS seekbar)
            float nx0 = home_norm_box_rect_.left;
            float nx1 = home_norm_box_rect_.right;
            float nw = std::max(180.0f, nx1 - nx0);
            float nt = home_norm_box_rect_.top + 8.0f;
            home_norm_toggle_rect_ = D2D1::RectF(nx1 - 58.0f, nt, nx1, nt + 22.0f);
            float m_y = nt + 29.0f;
            float m_h = 24.0f;
            float m_w = (nw - 6.0f) * 0.5f;
            home_norm_mode0_rect_ = D2D1::RectF(nx0, m_y, nx0 + m_w, m_y + m_h);
            home_norm_mode1_rect_ = D2D1::RectF(nx0 + m_w + 6.0f, m_y, nx1, m_y + m_h);
            float s_y = m_y + m_h + 22.0f;
            home_norm_slider_rect_ = D2D1::RectF(nx0 + 2.0f, s_y, nx1 - 2.0f, s_y + 18.0f);

            home_banner_stop_rect_ = D2D1::RectF(home_banner_rect_.right - 138.0f, home_banner_rect_.top + 4.0f,
                                                 home_banner_rect_.right - 10.0f, home_banner_rect_.bottom - 4.0f);
        }

        // PEQ / DSP interactive layout (larger, window-size responsive toggles!)
        if (active_tab_ == MainTab::PeqDsp) {
            float tg_h = std::clamp(28.0f * ui_sc_, 26.0f, 36.0f);
            float pw_w = std::clamp(78.0f * ui_sc_, 74.0f, 102.0f);
            float ord_w = std::clamp(100.0f * ui_sc_, 92.0f, 128.0f);

            // Left: Spatial Audio Card
            const auto& sr = dsp_spatial_reg_.rect;
            sp_power_rect_ = D2D1::RectF(sr.left + 12.0f, sr.top + 8.0f, sr.left + 12.0f + pw_w, sr.top + 8.0f + tg_h);
            sp_order_rect_ = D2D1::RectF(sr.right - 12.0f - ord_w, sr.top + 8.0f, sr.right - 12.0f, sr.top + 8.0f + tg_h);
            float sp_top_y = sr.top + 14.0f + tg_h;
            combos_.push_back({ CMB_SPATIAL_PRESET, D2D1::RectF(sr.left + 12.0f, sp_top_y, sr.right - 12.0f, sp_top_y + 52.0f), true });
            float stage_t = sp_top_y + 72.0f;
            float stage_h = std::clamp(theme::RectH(sr) * 0.27f, 92.0f, 168.0f);
            sp_stage_rect_ = D2D1::RectF(sr.left + 12.0f, stage_t, sr.right - 12.0f, stage_t + stage_h);

            float hrtf_t = sp_stage_rect_.bottom + 6.0f;
            sp_brir_clear_rect_  = D2D1::RectF(sr.right - 38.0f, hrtf_t + 22.0f, sr.right - 12.0f, hrtf_t + 50.0f);
            sp_brir_browse_rect_ = D2D1::RectF(sp_brir_clear_rect_.left - 74.0f, hrtf_t + 22.0f, sp_brir_clear_rect_.left - 6.0f, hrtf_t + 50.0f);
            combos_.push_back({ CMB_SPATIAL_HRTF, D2D1::RectF(sr.left + 12.0f, hrtf_t, sp_brir_browse_rect_.left - 6.0f, hrtf_t + 50.0f), true });

            // 2x3 Spatial Rotary Knobs (fill available cell height cleanly at 4K fullscreen!)
            float kt = hrtf_t + 58.0f;
            float kh = std::max(90.0f, sr.bottom - kt - 8.0f);
            float row_h = kh * 0.5f;
            float kw = (theme::RectW(sr) - 24.0f) / 3.0f;
            float kr = std::clamp(std::min(kw * 0.30f, (row_h - 34.0f) * 0.44f), 15.0f, 40.0f);
            bool has_ext = (dsp_.spatial_hrtf == "external" && !dsp_.spatial_brir_path.empty());
            float y_r0 = kt + (row_h - 28.0f) * 0.5f;
            float y_r1 = kt + row_h + (row_h - 28.0f) * 0.5f;
            knobs_.push_back({ KNOB_SP_ANGLE, D2D1::Point2F(sr.left + 12.0f + kw * 0.5f, y_r0), kr, 15, 55, 32, 1, false, !has_ext });
            knobs_.push_back({ KNOB_SP_ROOM,  D2D1::Point2F(sr.left + 12.0f + kw * 1.5f, y_r0), kr, 0, 100, 48, 2, false, !has_ext });
            knobs_.push_back({ KNOB_SP_PINNA, D2D1::Point2F(sr.left + 12.0f + kw * 2.5f, y_r0), kr, -50, 50, 0, 2, false, true });
            knobs_.push_back({ KNOB_SP_AMB,   D2D1::Point2F(sr.left + 12.0f + kw * 0.5f, y_r1), kr, 0, 100, 48, 2, false, true });
            knobs_.push_back({ KNOB_SP_DEPTH, D2D1::Point2F(sr.left + 12.0f + kw * 1.5f, y_r1), kr, 0, 100, 55, 2, false, !has_ext });
            knobs_.push_back({ KNOB_SP_MIX,   D2D1::Point2F(sr.left + 12.0f + kw * 2.5f, y_r1), kr, 0, 100, 100, 2, false, true });

            // Right: Parametric EQ Card
            const auto& pr = dsp_peq_reg_.rect;
            peq_power_rect_  = D2D1::RectF(pr.left + 12.0f, pr.top + 8.0f, pr.left + 12.0f + pw_w, pr.top + 8.0f + tg_h);
            float act_w = std::clamp(68.0f * ui_sc_, 62.0f, 88.0f);
            float ren_w = std::clamp(82.0f * ui_sc_, 74.0f, 104.0f);
            peq_reset_rect_  = D2D1::RectF(pr.right - 12.0f - act_w, pr.top + 8.0f, pr.right - 12.0f, pr.top + 8.0f + tg_h);
            peq_export_rect_ = D2D1::RectF(peq_reset_rect_.left - 6.0f - act_w, pr.top + 8.0f, peq_reset_rect_.left - 6.0f, pr.top + 8.0f + tg_h);
            peq_import_rect_ = D2D1::RectF(peq_export_rect_.left - 6.0f - act_w, pr.top + 8.0f, peq_export_rect_.left - 6.0f, pr.top + 8.0f + tg_h);
            peq_rename_rect_ = D2D1::RectF(peq_import_rect_.left - 6.0f - ren_w, pr.top + 8.0f, peq_import_rect_.left - 6.0f, pr.top + 8.0f + tg_h);
            float slot_w = std::clamp(138.0f * ui_sc_, 126.0f, 180.0f);
            combos_.push_back({ CMB_PEQ_SLOT, D2D1::RectF(peq_rename_rect_.left - slot_w - 6.0f, pr.top + 8.0f - 22.0f, peq_rename_rect_.left - 6.0f, pr.top + 8.0f + tg_h), true });

            float gh = std::clamp(theme::RectH(pr) * 0.35f, 132.0f, 260.0f);
            peq_graph_rect_ = D2D1::RectF(pr.left + 12.0f, pr.top + 16.0f + tg_h, pr.right - 12.0f, pr.top + 16.0f + tg_h + gh);

            // Dial matrix below PEQ graph: Left col (Preamp + Auto + Bank 1-6 / 7-12) + Row Labels + 6 Band Columns
            float mt = peq_graph_rect_.bottom + 10.0f;
            float mh = std::max(150.0f, pr.bottom - mt - 10.0f);
            float pre_w = std::clamp(94.0f * ui_sc_, 84.0f, 136.0f);
            float pre_cx = pr.left + 12.0f + pre_w * 0.5f;
            float pre_r = std::clamp(std::min(pre_w * 0.36f, mh * 0.15f), 17.0f, 36.0f);
            float auto_h = std::clamp(28.0f * ui_sc_, 26.0f, 36.0f);
            float bank_h = std::clamp(46.0f * ui_sc_, 40.0f, 62.0f); // Taller, easy-to-click 1-6 / 7-12 bank switch!
            knobs_.push_back({ KNOB_PEQ_PREAMP, D2D1::Point2F(pre_cx, mt + 24.0f + pre_r), pre_r, -24, 12, 0, 0.2, false, true });
            float auto_top = std::min(mt + 24.0f + pre_r * 2.0f + 22.0f, pr.bottom - 12.0f - bank_h - 10.0f - auto_h);
            peq_auto_preamp_rect_ = D2D1::RectF(pr.left + 14.0f, auto_top, pr.left + pre_w + 8.0f, auto_top + auto_h);
            peq_bank1_rect_ = D2D1::RectF(pr.left + 14.0f, pr.bottom - 12.0f - bank_h, pr.left + 14.0f + (pre_w - 8.0f) * 0.5f, pr.bottom - 12.0f);
            peq_bank2_rect_ = D2D1::RectF(peq_bank1_rect_.right + 4.0f, pr.bottom - 12.0f - bank_h, pr.left + pre_w + 8.0f, pr.bottom - 12.0f);

            float bx0 = pr.left + 12.0f + pre_w + 44.0f;
            float bw6 = std::max(58.0f, (pr.right - 12.0f - bx0) / 6.0f);
            float pill_h = std::clamp(24.0f * ui_sc_, 22.0f, 32.0f);
            float pill_gap = 4.0f;
            float pills_tot = pill_h * 2.0f + pill_gap + 6.0f;
            float row_step = std::max(44.0f, (mh - pills_tot) / 3.0f);
            // Scale PEQ band knobs proportionally to row_step (eliminating blank gaps at 4K fullscreen!)
            float bkr = std::clamp(std::min(bw6 * 0.28f, (row_step - 22.0f) * 0.44f), 12.5f, 38.0f);
            for (int c = 0; c < 6; ++c) {
                float cx = bx0 + bw6 * (c + 0.5f);
                float cl = bx0 + bw6 * c + 4.0f;
                float cr = bx0 + bw6 * (c + 1) - 4.0f;
                peq_band_en_rect_[c]   = D2D1::RectF(cl, mt, cr, mt + pill_h);
                peq_band_type_rect_[c] = D2D1::RectF(cl, mt + pill_h + pill_gap, cr, mt + pill_h * 2.0f + pill_gap);
                int bidx = peq_bank_ * 6 + c;
                const auto& bd = dsp_.ActiveSlot().bands[static_cast<size_t>(bidx)];
                bool has_gain = (bd.type != "LP" && bd.type != "HP");
                float ky0 = mt + pills_tot + (row_step - 16.0f) * 0.5f;
                float ky1 = mt + pills_tot + row_step + (row_step - 16.0f) * 0.5f;
                float ky2 = mt + pills_tot + row_step * 2.0f + (row_step - 16.0f) * 0.5f;
                knobs_.push_back({ KNOB_PEQ_GAIN_BASE + c, D2D1::Point2F(cx, ky0), bkr, -24.0, 24.0, 0.0, 0.2, false, has_gain });
                knobs_.push_back({ KNOB_PEQ_FREQ_BASE + c, D2D1::Point2F(cx, ky1), bkr, 20.0, 20000.0, PeqPresetSlot::kDefaultFreqs[static_cast<size_t>(bidx)], 1.0, true, true });
                knobs_.push_back({ KNOB_PEQ_Q_BASE + c,    D2D1::Point2F(cx, ky2), bkr, 0.1, 20.0, 1.41, 0.05, true, true });
            }

            // Bottom Left: Stage / Crossfeed / Balance / Polarity / NOS (scales with card height!)
            const auto& st = dsp_stage_reg_.rect;
            float bot_body_h = std::max(80.0f, theme::RectH(st) - 46.0f);
            float sw3 = (theme::RectW(st) - 24.0f) / 3.0f;
            float skr = std::clamp(std::min(sw3 * 0.27f, (bot_body_h - 54.0f) * 0.42f), 14.5f, 34.0f);
            float scy = st.top + 42.0f + (bot_body_h - 46.0f) * 0.44f;
            knobs_.push_back({ KNOB_STAGE_XFEED, D2D1::Point2F(st.left + 12.0f + sw3 * 0.5f, scy), skr, 0, 10, 0, 1, false, !dsp_.HasActiveSpatial() });
            knobs_.push_back({ KNOB_STAGE_BAL,   D2D1::Point2F(st.left + 12.0f + sw3 * 1.5f, scy), skr, -6, 6, 0, 0.1, false, true });
            float st_ph = std::clamp(26.0f * ui_sc_, 24.0f, 34.0f);
            stage_xfmode_rect_ = D2D1::RectF(st.left + 14.0f, st.bottom - 8.0f - st_ph, st.left + 12.0f + sw3 - 4.0f, st.bottom - 8.0f);
            float px0 = st.left + 12.0f + sw3 * 2.0f + 4.0f;
            float px1 = st.right - 12.0f;
            float st_btn_h = std::clamp(34.0f * ui_sc_, 28.0f, 44.0f);
            float st_mid = (st.top + 44.0f + st.bottom - 10.0f) * 0.5f;
            stage_polarity_rect_ = D2D1::RectF(px0, st_mid - st_btn_h - 5.0f, px1, st_mid - 5.0f);
            stage_nos_rect_      = D2D1::RectF(px0, st_mid + 5.0f, px1, st_mid + 5.0f + st_btn_h);

            // Bottom Middle: ISO 226 Loudness
            const auto& ld = dsp_loud_reg_.rect;
            loud_power_rect_ = D2D1::RectF(ld.right - 12.0f - pw_w, ld.top + 7.0f, ld.right - 12.0f, ld.top + 7.0f + tg_h);
            float lw3 = (theme::RectW(ld) - 24.0f) / 3.0f;
            knobs_.push_back({ KNOB_LOUD_BASS,   D2D1::Point2F(ld.left + 12.0f + lw3 * 0.5f, scy), skr, 0, 10, 6.0, 0.5, false, true });
            knobs_.push_back({ KNOB_LOUD_TREBLE, D2D1::Point2F(ld.left + 12.0f + lw3 * 1.5f, scy), skr, 0, 10, 4.0, 0.5, false, true });
            knobs_.push_back({ KNOB_LOUD_REF,    D2D1::Point2F(ld.left + 12.0f + lw3 * 2.5f, scy), skr, -60, 0, -5.0, 1.0, false, true });

            // Bottom Right: 64-bit Convolution (.wav)
            const auto& cv = dsp_conv_reg_.rect;
            conv_power_rect_  = D2D1::RectF(cv.right - 12.0f - pw_w, cv.top + 7.0f, cv.right - 12.0f, cv.top + 7.0f + tg_h);
            conv_browse_rect_ = D2D1::RectF(cv.left + 14.0f, cv.bottom - 14.0f - st_btn_h, cv.left + 14.0f + std::clamp(96.0f * ui_sc_, 86.0f, 124.0f), cv.bottom - 14.0f);
            conv_clear_rect_  = D2D1::RectF(conv_browse_rect_.right + 8.0f, cv.bottom - 14.0f - st_btn_h, conv_browse_rect_.right + 8.0f + std::clamp(70.0f * ui_sc_, 62.0f, 90.0f), cv.bottom - 14.0f);
            float conv_kx = cv.right - std::max(54.0f, skr + 24.0f);
            knobs_.push_back({ KNOB_CONV_GAIN, D2D1::Point2F(conv_kx, scy), skr, -24, 12, 0.0, 0.2, false, true });
        }

        // LIBRARY interactive rects (Full Canvas Apple Music Library!)
        if (active_tab_ == MainTab::Player) {
            const auto& lr = player_list_reg_.rect;
            float lx0 = lr.left + 26.0f;
            float lx1 = lr.right - 26.0f;
            float ty = lr.top + 26.0f;
            float seg_h = 32.0f;

            // Right-aligned controls: [+ Add Files] | [Smaller/Larger or Track Reorder] | [Albums | Tracks | Artists]
            player_add_files_rect_ = D2D1::RectF(lx1 - 122.0f, ty, lx1, ty + seg_h);
            float right_cursor = player_add_files_rect_.left - 10.0f;

            if (lib_.view_mode == 0 && active_album_detail_ < 0) {
                pl_zoom_in_rect_  = D2D1::RectF(right_cursor - 54.0f, ty, right_cursor, ty + seg_h);
                pl_zoom_out_rect_ = D2D1::RectF(pl_zoom_in_rect_.left - 6.0f - 54.0f, ty, pl_zoom_in_rect_.left - 6.0f, ty + seg_h);
                right_cursor = pl_zoom_out_rect_.left - 10.0f;
            } else {
                pl_zoom_in_rect_ = pl_zoom_out_rect_ = D2D1::RectF(0, 0, 0, 0);
            }

            if (viewing_playlist_idx_ >= 0) {
                pl_trk_rm_rect_ = D2D1::RectF(right_cursor - 72.0f, ty, right_cursor, ty + seg_h);
                pl_trk_dn_rect_ = D2D1::RectF(pl_trk_rm_rect_.left - 34.0f, ty, pl_trk_rm_rect_.left - 4.0f, ty + seg_h);
                pl_trk_up_rect_ = D2D1::RectF(pl_trk_dn_rect_.left - 34.0f, ty, pl_trk_dn_rect_.left - 4.0f, ty + seg_h);
                right_cursor = pl_trk_up_rect_.left - 10.0f;
            } else {
                pl_trk_up_rect_ = pl_trk_dn_rect_ = pl_trk_rm_rect_ = D2D1::RectF(0, 0, 0, 0);
            }

            // Apple HIG Segmented Switcher: [Albums | Tracks | Artists]
            float seg_w = 248.0f;
            pl_view_seg_bg_rect_ = D2D1::RectF(right_cursor - seg_w, ty, right_cursor, ty + seg_h);
            float bw3 = (seg_w - 10.0f) / 3.0f;
            pl_view_albums_rect_  = D2D1::RectF(pl_view_seg_bg_rect_.left + 3.0f, ty + 3.0f, pl_view_seg_bg_rect_.left + 3.0f + bw3, ty + seg_h - 3.0f);
            pl_view_tracks_rect_  = D2D1::RectF(pl_view_albums_rect_.right + 2.0f, ty + 3.0f, pl_view_albums_rect_.right + 2.0f + bw3, ty + seg_h - 3.0f);
            pl_view_artists_rect_ = D2D1::RectF(pl_view_tracks_rect_.right + 2.0f, ty + 3.0f, pl_view_seg_bg_rect_.right - 3.0f, ty + seg_h - 3.0f);

            // Back button ("戻る" / "Back" - Rule 1 exact label) right next to segmented switcher when in detail
            pl_back_rect_ = D2D1::RectF(pl_view_seg_bg_rect_.left - 78.0f, ty, pl_view_seg_bg_rect_.left - 10.0f, ty + seg_h);
            pl_undo_rect_ = D2D1::RectF(pl_view_seg_bg_rect_.left - 96.0f, ty + 3.0f, pl_view_seg_bg_rect_.left - 10.0f, ty + seg_h - 3.0f);
            pl_fav_add_rect_ = D2D1::RectF(0, 0, 0, 0);

            // Top Library Search Bar (expands downward cleanly on click; collapses on Enter)
            float sb_top = lr.top + 78.0f;
            float sb_h = search_expanded_ ? 82.0f : 36.0f;
            search_bar_rect_   = D2D1::RectF(lx0, sb_top, lx1, sb_top + sb_h);
            search_input_rect_ = D2D1::RectF(lx0, sb_top, lx1, sb_top + 36.0f);
            if (!search_query_.empty()) {
                search_clear_rect_ = D2D1::RectF(lx1 - 34.0f, sb_top + 4.0f, lx1 - 6.0f, sb_top + 32.0f);
            } else {
                search_clear_rect_ = D2D1::RectF(0, 0, 0, 0);
            }
            if (search_expanded_) {
                float row2_y = sb_top + 44.0f;
                float row2_h = 28.0f;
                float px = lx0 + 10.0f;
                static constexpr float kScopeWidths[5] = { 62.0f, 56.0f, 88.0f, 74.0f, 74.0f };
                for (int si = 0; si < 5; ++si) {
                    search_scope_rects_[si] = D2D1::RectF(px, row2_y, px + kScopeWidths[si], row2_y + row2_h);
                    px += kScopeWidths[si] + 6.0f;
                }
                search_go_rect_ = D2D1::RectF(lx1 - 10.0f - 78.0f, row2_y, lx1 - 10.0f, row2_y + row2_h);
                if (viewing_playlist_idx_ < 0 && px + 126.0f < search_go_rect_.left) {
                    search_all_folders_rect_ = D2D1::RectF(search_go_rect_.left - 126.0f - 8.0f, row2_y, search_go_rect_.left - 8.0f, row2_y + row2_h);
                } else {
                    search_all_folders_rect_ = D2D1::RectF(0, 0, 0, 0);
                }
            } else {
                for (int si = 0; si < 5; ++si) search_scope_rects_[si] = D2D1::RectF(0, 0, 0, 0);
                search_go_rect_ = search_all_folders_rect_ = D2D1::RectF(0, 0, 0, 0);
            }

            player_list_view_rect_ = D2D1::RectF(lx0, search_bar_rect_.bottom + 14.0f, lx1, lr.bottom - 14.0f);
        }

        // SETTINGS & ABOUT interactive rects
        if (active_tab_ == MainTab::Settings) {
            const auto& sb = settings_bar_reg_.rect;
            float sh_t = sb.top + 2.0f;
            float sh_b = sb.bottom - 2.0f;
            set_sub_seg_rect_ = D2D1::RectF(sb.left, sh_t, sb.left + 372.0f, sh_b);
            set_sub0_rect_    = D2D1::RectF(set_sub_seg_rect_.left + 3.0f, sh_t + 3.0f, set_sub_seg_rect_.left + 96.0f, sh_b - 3.0f);
            set_sub1_rect_    = D2D1::RectF(set_sub0_rect_.right + 2.0f, sh_t + 3.0f, set_sub0_rect_.right + 132.0f, sh_b - 3.0f);
            set_guide_rect_   = D2D1::RectF(set_sub1_rect_.right + 2.0f, sh_t + 3.0f, set_sub_seg_rect_.right - 3.0f, sh_b - 3.0f);

            set_rescan_rect_ = D2D1::RectF(sb.right - 134.0f, sh_t + 1.0f, sb.right, sh_b - 1.0f);
            set_diag_rect_   = D2D1::RectF(set_rescan_rect_.left - 132.0f, sh_t + 1.0f, set_rescan_rect_.left - 8.0f, sh_b - 1.0f);
            set_driver_rect_ = D2D1::RectF(set_diag_rect_.left - 156.0f, sh_t + 1.0f, set_diag_rect_.left - 8.0f, sh_b - 1.0f);

            if (settings_subtab_ == 0) {
                // Left Category Rail (4 sections)
                const auto& cr = settings_io_reg_.rect;
                for (int i = 0; i < 4; ++i) {
                    float cy0 = cr.top + i * 40.0f;
                    set_cat_rects_[i] = D2D1::RectF(cr.left, cy0, cr.right, cy0 + 36.0f);
                }
                LayoutSettingsScrollContent();
            } else {
                const auto& ab = about_reg_.rect;
                float up_btn_y = ab.top + 236.0f;
                about_upd_check_rect_   = D2D1::RectF(ab.left + 36.0f, up_btn_y, ab.left + 216.0f, up_btn_y + 36.0f);
                about_upd_apply_rect_   = D2D1::RectF(ab.left + 228.0f, up_btn_y, ab.left + 448.0f, up_btn_y + 36.0f);
                about_upd_startup_rect_ = D2D1::RectF(ab.right - 336.0f, up_btn_y - 2.0f, ab.right - 36.0f, up_btn_y + 38.0f);

                about_booth_rect_  = D2D1::RectF(ab.left + 36.0f, ab.top + 412.0f, ab.left + 272.0f, ab.top + 450.0f);
                about_github_rect_ = D2D1::RectF(ab.left + 284.0f, ab.top + 412.0f, ab.left + 502.0f, ab.top + 450.0f);
            }
        }
    }

    // Shared layout calculator for Fluent 2 scrollable grouped Settings rows
    struct SettingsSectionBox {
        std::wstring title;
        bool show_autosave = false;
        float header_y = 0.0f;
        D2D1_RECT_F card_rect{};
    };
    struct SettingsRowItem {
        enum Kind { Combo, Toggle, Disclosure, ThemeSeg, LangSeg } kind = Combo;
        int id = 0;
        std::wstring title;
        std::wstring desc;
        bool enabled = true;
        bool toggle_val = false;
        bool is_compat_child = false;
        D2D1_RECT_F row_rect{};   // local to settings_engine_reg_ (after scroll)
        D2D1_RECT_F ctrl_rect{};  // local to settings_engine_reg_ (after scroll)
        bool draw_divider = true;
    };

    void BuildSettingsLayoutData(std::vector<SettingsSectionBox>& secs, std::vector<SettingsRowItem>& rows, bool populate_world_hits) {
        secs.clear();
        rows.clear();
        const auto& pane = settings_engine_reg_.rect;
        float pw = std::max(320.0f, theme::RectW(pane) - 12.0f); // reserve right 12px for scrollbar
        float ph = std::max(120.0f, theme::RectH(pane));
        float row_h = 56.0f;
        float disc_h = 44.0f;
        float ctrl_w = std::clamp(pw * 0.36f, 224.0f, 286.0f);
        float ctrl_h = 34.0f;

        bool show_cap = (prefs_.input == "loopback");
        bool asio_dsd = (!prefs_.IsPcm() && prefs_.output == "native");

        // Pass 1: Measure content height and section offsets (unscrolled local Y)
        float y = 2.0f;
        auto begin_sec = [&](int cat_idx, const std::wstring& title, bool autosave) -> size_t {
            settings_sec_offsets_[cat_idx] = std::max(0.0f, y - 2.0f);
            SettingsSectionBox s;
            s.title = title;
            s.show_autosave = autosave;
            s.header_y = y;
            y += 26.0f;
            s.card_rect = D2D1::RectF(0.0f, y, pw, y);
            secs.push_back(s);
            return secs.size() - 1;
        };
        auto add_row = [&](size_t sidx, SettingsRowItem item, float h) {
            item.row_rect = D2D1::RectF(0.0f, y, pw, y + h);
            float cy = y + h * 0.5f;
            item.ctrl_rect = D2D1::RectF(pw - 18.0f - ctrl_w, cy - ctrl_h * 0.5f, pw - 18.0f, cy + ctrl_h * 0.5f);
            rows.push_back(std::move(item));
            y += h;
            secs[sidx].card_rect.bottom = y;
        };
        auto finish_sec = [&](size_t sidx) {
            (void)sidx;
            if (!rows.empty()) rows.back().draw_divider = false;
            y += 22.0f;
        };

        // Section 0: Audio I/O & Clock
        {
            size_t s = begin_sec(0, T(L"オーディオ入出力・クロック", L"Audio I/O & Clock"), true);
            add_row(s, { SettingsRowItem::Combo, CMB_INPUT, ComboCaption(CMB_INPUT),
                         T(L"外部アプリ（Roon 等）から音声を受ける入力経路", L"Input source for external audio apps"), !active_ }, row_h);
            if (show_cap) {
                add_row(s, { SettingsRowItem::Combo, CMB_CAPTURE_DEVICE, ComboCaption(CMB_CAPTURE_DEVICE),
                             T(L"WASAPI ループバックまたは物理録音デバイス", L"WASAPI loopback or physical capture device"), !active_ }, row_h);
            }
            add_row(s, { SettingsRowItem::Combo, CMB_OUTPUT, ComboCaption(CMB_OUTPUT),
                         T(L"DAC へのビット完全出力プロトコル", L"Bit-perfect output protocol to your DAC"), !active_ }, row_h);
            add_row(s, { SettingsRowItem::Combo, CMB_DEVICE, ComboCaption(CMB_DEVICE),
                         T(L"接続先のオーディオインターフェース / USB DAC", L"Target audio interface or USB DAC"), !active_ }, row_h);
            add_row(s, { SettingsRowItem::Combo, CMB_FAMILY, ComboCaption(CMB_FAMILY),
                         T(L"整数倍アップサンプリングの基準クロック系統", L"Base clock family for integer upsampling"), !active_ }, row_h);
            if (prefs_.IsPcm()) {
                add_row(s, { SettingsRowItem::Combo, CMB_PCM_BITS, ComboCaption(CMB_PCM_BITS),
                             T(L"PCM 出力時の量子化ビット深度", L"Output bit depth for PCM mode"), !active_ }, row_h);
                add_row(s, { SettingsRowItem::Toggle, 508,
                             T(L"PCM 整数倍アップサンプリング（44.1/48kHz 系統維持）", L"PCM Integer-Multiple Upsampling"),
                             T(L"44.1k / 48k 系統を崩さず最高レートへ変換", L"Keep native 44.1k/48k clock family"),
                             !active_, prefs_.pcm_integer_multiple }, row_h);
            }
            // Progressive Disclosure Accordion for rarely touched compatibility & multicore options
            int compat_cnt = prefs_.IsPcm() ? 1 : 3;
            std::wstring disc_lbl = prefs_.japanese
                ? (L"互換性・詳細オプション（" + std::to_wstring(compat_cnt) + L"項目）")
                : (L"Compatibility & Advanced Options (" + std::to_wstring(compat_cnt) + L")");
            add_row(s, { SettingsRowItem::Disclosure, 530, disc_lbl, L"", true, settings_compat_open_ }, disc_h);
            if (settings_compat_open_) {
                if (!prefs_.IsPcm()) {
                    add_row(s, { SettingsRowItem::Combo, CMB_ASIO_ORDER, ComboCaption(CMB_ASIO_ORDER),
                                 T(L"通常は「自動」のまま推奨", L"Keep Auto unless DAC requires override"), !active_ && asio_dsd, false, true }, row_h);
                    add_row(s, { SettingsRowItem::Combo, CMB_ASIO_UNITS, ComboCaption(CMB_ASIO_UNITS),
                                 T(L"一部非標準ドライバでノイズが出る場合のみ変更", L"Change only for non-standard ASIO drivers"), !active_ && asio_dsd, false, true }, row_h);
                }
                add_row(s, { SettingsRowItem::Combo, CMB_TRELLIS, ComboCaption(CMB_TRELLIS),
                             T(L"区間並列トレリスによる DSD512 変換の高速化", L"Segment-parallel trellis acceleration for DSD512"), !active_, false, true }, row_h);
            }
            finish_sec(s);
        }

        // Section 1: DSP & Engine
        {
            size_t s = begin_sec(1, T(L"DSP・パフォーマンスエンジン", L"DSP & Performance Engine"), false);
            add_row(s, { SettingsRowItem::Combo, CMB_DSP_PRECISION, ComboCaption(CMB_DSP_PRECISION),
                         T(L"再生中も 12ms クロスフェードで即時切替可能", L"Live-switchable during playback via 12ms crossfade"), true }, row_h);
            add_row(s, { SettingsRowItem::Combo, CMB_BUFFER, ComboCaption(CMB_BUFFER),
                         T(L"超長タップ FIR 使用時は 500〜750ms が安定", L"500–750 ms recommended for ultra-long FIR"), !active_ }, row_h);
            add_row(s, { SettingsRowItem::Combo, CMB_GPU_DEV, ComboCaption(CMB_GPU_DEV),
                         T(L"CUDA / OpenCL による長タップ畳み込みオフロード", L"GPU offload device for long-tap NUPOLS FIR"), !active_ }, row_h);
            add_row(s, { SettingsRowItem::Toggle, 502, L"SafeHeadroom",
                         T(L"アップサンプリング時のインターサンプルピーク保護", L"Protect against inter-sample peak clipping"),
                         !active_, prefs_.safe_headroom }, row_h);
            add_row(s, { SettingsRowItem::Toggle, 503, T(L"GPU FIR 高速化", L"GPU FIR Accel"),
                         T(L"NUPOLS 超長タップフィルターを GPU で並列演算", L"Accelerate long-tap NUPOLS FIR on GPU"),
                         !active_, prefs_.cuda }, row_h);
            add_row(s, { SettingsRowItem::Toggle, 505, T(L"DAC 自動再接続", L"Auto Reconnect"),
                         T(L"USB 抜き差しや電源復帰時に自動で出力を再開", L"Automatically resume output after DAC reconnect"),
                         !active_, prefs_.auto_reconnect }, row_h);
            finish_sec(s);
        }

        // Section 2: Playback & Library
        {
            size_t s = begin_sec(2, T(L"再生・ライブラリ", L"Playback & Library"), false);
            add_row(s, { SettingsRowItem::Toggle, 516,
                         T(L"ギャップレス再生（シームレス連続再生）", L"Gapless Playback (Seamless)"),
                         T(L"同一レート楽曲間を 0 サンプル無切断で連続再生", L"Zero-sample gapless transitions for matching rates"),
                         true, prefs_.gapless_playback }, row_h);
            add_row(s, { SettingsRowItem::Toggle, 507,
                         T(L"プレーヤーのフォルダ別曲数上限（3000曲）を撤廃", L"Remove Player 3000-track folder limit"),
                         T(L"大規模ローカルライブラリを一括読み込み", L"Load large local music folders without 3000-track cap"),
                         true, prefs_.player_unlimited_tracks }, row_h);
            add_row(s, { SettingsRowItem::Toggle, 506,
                         T(L"起動時に自動開始", L"Auto Start"),
                         T(L"アプリ起動直後に外部入力エンジンを自動待機", L"Start external input engine automatically on launch"),
                         true, prefs_.auto_start }, row_h);
            finish_sec(s);
        }

        // Section 3: Appearance & Language
        {
            size_t s = begin_sec(3, T(L"外観・言語", L"Appearance & Language"), false);
            add_row(s, { SettingsRowItem::ThemeSeg, 509, T(L"外観テーマ", L"Appearance Theme"),
                         T(L"ライトモードでは青みがかった空背景＋すりガラス調を維持", L"Airy sky-tinted frosted backdrop in Light Mode"),
                         true, theme::IsLightMode() }, row_h);
            add_row(s, { SettingsRowItem::Combo, CMB_UI_FPS, ComboCaption(CMB_UI_FPS),
                         T(L"DirectComposition VSync 描画フレームレート上限", L"DirectComposition VSync frame rate cap"), true }, row_h);
            add_row(s, { SettingsRowItem::Combo, CMB_SPECTRUM_RANGE, ComboCaption(CMB_SPECTRUM_RANGE),
                         T(L"ハイレゾ／DSD の超高域（〜50 kHz）表示に対応（再生中も即時切替）", L"Extend FFT spectrum up to 50 kHz for Hi-Res / DSD (live-switchable)"), true }, row_h);
            add_row(s, { SettingsRowItem::Combo, CMB_VU_DIAL_STYLE, ComboCaption(CMB_VU_DIAL_STYLE),
                         T(L"Now Playing 画面のアナログ VU メーター文字盤カラー", L"Dial face color for the Now Playing Twin Analog VU meter"), true }, row_h);
            add_row(s, { SettingsRowItem::Combo, CMB_LYRICS_FONT_SIZE, ComboCaption(CMB_LYRICS_FONT_SIZE),
                         T(L"Now Playing 画面に表示する同期歌詞・テキスト歌詞の文字サイズ", L"Font size for synced and plain lyrics in Now Playing"), true }, row_h);
            add_row(s, { SettingsRowItem::LangSeg, 504, T(L"表示言語", L"Display Language"),
                         T(L"インターフェースおよびガイドの表示言語", L"Interface and reference guide language"),
                         true, !prefs_.japanese }, row_h);
            finish_sec(s);
        }

        float total_h = std::max(0.0f, y - 10.0f);
        settings_max_scroll_ = std::max(0.0f, total_h - ph);
        settings_scroll_y_ = std::clamp(settings_scroll_y_, 0.0f, settings_max_scroll_);

        // Apply scroll offset to local rects
        for (auto& s : secs) {
            s.header_y -= settings_scroll_y_;
            s.card_rect.top -= settings_scroll_y_;
            s.card_rect.bottom -= settings_scroll_y_;
        }
        for (auto& r : rows) {
            r.row_rect.top -= settings_scroll_y_;
            r.row_rect.bottom -= settings_scroll_y_;
            r.ctrl_rect.top -= settings_scroll_y_;
            r.ctrl_rect.bottom -= settings_scroll_y_;
        }

        // Update active category highlight from scroll position ONLY when not explicitly pinned by clicking a category
        if (!settings_cat_manual_) {
            int active_cat = 0;
            for (int i = 0; i < 4; ++i) {
                if (settings_scroll_y_ + 48.0f >= settings_sec_offsets_[i]) active_cat = i;
            }
            if (settings_max_scroll_ > 1.0f && settings_scroll_y_ >= settings_max_scroll_ - 12.0f) active_cat = 3;
            settings_active_cat_ = active_cat;
        }

        if (!populate_world_hits) return;

        // Reset settings hit rects before repopulating visible controls
        set_headroom_rect_ = set_cuda_rect_ = set_reconn_rect_ = set_autostart_rect_ = D2D1::RectF(0, 0, 0, 0);
        set_gapless_rect_ = set_unlim_rect_ = set_light_rect_ = set_lang_rect_ = set_pcm_int_rect_ = D2D1::RectF(0, 0, 0, 0);
        set_compat_rect_ = set_theme_seg_rect_ = set_theme_dark_rect_ = set_theme_light_rect_ = D2D1::RectF(0, 0, 0, 0);
        set_lang_seg_rect_ = set_lang_ja_rect_ = set_lang_en_rect_ = D2D1::RectF(0, 0, 0, 0);

        auto to_world = [&](const D2D1_RECT_F& lr) {
            return D2D1::RectF(pane.left + lr.left, pane.top + lr.top, pane.left + lr.right, pane.top + lr.bottom);
        };
        auto clip_visible = [&](const D2D1_RECT_F& wr) -> D2D1_RECT_F {
            D2D1_RECT_F c = D2D1::RectF(wr.left, std::max(wr.top, pane.top), wr.right, std::min(wr.bottom, pane.bottom));
            if (c.bottom <= c.top + 4.0f) return D2D1::RectF(0, 0, 0, 0);
            return c;
        };

        for (const auto& item : rows) {
            D2D1_RECT_F wr = clip_visible(to_world(item.row_rect));
            if (theme::RectH(wr) <= 0.0f) continue;
            if (item.kind == SettingsRowItem::Combo) {
                D2D1_RECT_F cw = clip_visible(to_world(item.ctrl_rect));
                if (theme::RectH(cw) > 8.0f) combos_.push_back({ item.id, cw, item.enabled });
            } else if (item.kind == SettingsRowItem::Disclosure) {
                set_compat_rect_ = wr;
            } else if (item.kind == SettingsRowItem::Toggle) {
                if (item.id == 502) set_headroom_rect_  = wr;
                else if (item.id == 503) set_cuda_rect_ = wr;
                else if (item.id == 505) set_reconn_rect_ = wr;
                else if (item.id == 506) set_autostart_rect_ = wr;
                else if (item.id == 507) set_unlim_rect_ = wr;
                else if (item.id == 508) set_pcm_int_rect_ = wr;
                else if (item.id == 516) set_gapless_rect_ = wr;
            } else if (item.kind == SettingsRowItem::ThemeSeg) {
                D2D1_RECT_F sg = clip_visible(to_world(item.ctrl_rect));
                if (theme::RectH(sg) > 8.0f) {
                    set_theme_seg_rect_ = sg;
                    float hw = (theme::RectW(sg) - 8.0f) * 0.5f;
                    set_theme_dark_rect_  = D2D1::RectF(sg.left + 3.0f, sg.top + 3.0f, sg.left + 3.0f + hw, sg.bottom - 3.0f);
                    set_theme_light_rect_ = D2D1::RectF(set_theme_dark_rect_.right + 2.0f, sg.top + 3.0f, sg.right - 3.0f, sg.bottom - 3.0f);
                }
            } else if (item.kind == SettingsRowItem::LangSeg) {
                D2D1_RECT_F sg = clip_visible(to_world(item.ctrl_rect));
                if (theme::RectH(sg) > 8.0f) {
                    set_lang_seg_rect_ = sg;
                    float hw = (theme::RectW(sg) - 8.0f) * 0.5f;
                    set_lang_ja_rect_ = D2D1::RectF(sg.left + 3.0f, sg.top + 3.0f, sg.left + 3.0f + hw, sg.bottom - 3.0f);
                    set_lang_en_rect_ = D2D1::RectF(set_lang_ja_rect_.right + 2.0f, sg.top + 3.0f, sg.right - 3.0f, sg.bottom - 3.0f);
                }
            }
        }
    }

    void LayoutSettingsScrollContent() {
        std::vector<SettingsSectionBox> secs;
        std::vector<SettingsRowItem> rows;
        BuildSettingsLayoutData(secs, rows, true);
    }

    // =========================================================================
    // GPU Render & Selective Partial Redraw Loop
    // =========================================================================
    void SchedulePartialRedraw(const D2D1_RECT_F& rect) {
        if (minimized_ || !gpu_.Ctx()) return;
        dirty_.AddRectDip(rect, gpu_.Scale(), gpu_.WidthPx(), gpu_.HeightPx());
        RenderFrame(true);
    }

    void RenderFrame(bool vsync) {
        if (minimized_ || !gpu_.Ctx()) return;
        auto t0 = std::chrono::steady_clock::now();

        int rendered = 0, total = 0;
        auto ensure = [&](CachedRegion& reg, auto&& fn) {
            if (!reg.visible) return;
            ++total;
            bool db = reg.visual_dirty || reg.moved_or_resized;
            if (reg.EnsureRendered(gpu_, fn)) {
                ++rendered;
                dirty_.AddRectDip(reg.rect, gpu_.Scale(), gpu_.WidthPx(), gpu_.HeightPx());
            } else if (db) {
                dirty_.AddRectDip(reg.rect, gpu_.Scale(), gpu_.WidthPx(), gpu_.HeightPx());
            }
            reg.moved_or_resized = false;
        };

        ensure(backdrop_reg_, [this](ID2D1DeviceContext* c, float w, float h) { widgets::DrawWindowBackdrop(gpu_, c, w, h); });
        ensure(header_reg_, [this](ID2D1DeviceContext* c, float w, float h) { DrawHeader(c, w, h); });
        ensure(footer_reg_, [this](ID2D1DeviceContext* c, float w, float h) { DrawFooter(c, w, h); });

        if (home_signal_reg_.visible) {
            ensure(home_signal_reg_,   [this](ID2D1DeviceContext* c, float w, float h) { DrawHomeSignalCard(c, w, h); });
            ensure(home_controls_reg_, [this](ID2D1DeviceContext* c, float w, float h) { DrawHomeControlsCard(c, w, h); });
            ensure(home_volume_reg_,   [this](ID2D1DeviceContext* c, float w, float h) { DrawHomeVolumeCard(c, w, h); });
        }
        if (dsp_spatial_reg_.visible) {
            ensure(dsp_spatial_reg_, [this](ID2D1DeviceContext* c, float w, float h) { DrawDspSpatialCard(c, w, h); });
            ensure(dsp_peq_reg_,     [this](ID2D1DeviceContext* c, float w, float h) { DrawDspPeqCard(c, w, h); });
            ensure(dsp_stage_reg_,   [this](ID2D1DeviceContext* c, float w, float h) { DrawDspStageCard(c, w, h); });
            ensure(dsp_loud_reg_,    [this](ID2D1DeviceContext* c, float w, float h) { DrawDspLoudnessCard(c, w, h); });
            ensure(dsp_conv_reg_,    [this](ID2D1DeviceContext* c, float w, float h) { DrawDspConvCard(c, w, h); });
        }
        if (player_list_reg_.visible) {
            ensure(player_list_reg_, [this](ID2D1DeviceContext* c, float w, float h) { DrawPlayerListCard(c, w, h); });
        }
        if (settings_bar_reg_.visible) {
            ensure(settings_bar_reg_, [this](ID2D1DeviceContext* c, float w, float h) { DrawSettingsSubBar(c, w, h); });
            if (settings_subtab_ == 0) {
                ensure(settings_io_reg_,     [this](ID2D1DeviceContext* c, float w, float h) { DrawSettingsIoCard(c, w, h); });
                ensure(settings_engine_reg_, [this](ID2D1DeviceContext* c, float w, float h) { DrawSettingsEngineCard(c, w, h); });
            } else {
                ensure(about_reg_, [this](ID2D1DeviceContext* c, float w, float h) { DrawAboutView(c, w, h); });
            }
        }

        if (popup_.open || info_modal_open_ || guide_modal_open_ || tab_anim_t_ < 1.0f || now_playing_open_) dirty_.MarkFull();

        auto paint_rects = dirty_.BuildPaintRects();
        bool full = dirty_.IsFull() || paint_rects.empty();

        gpu_.BeginDraw();
        ID2D1DeviceContext* ctx = gpu_.Ctx();

        auto composite_all = [&]() {
            backdrop_reg_.BlitTo(ctx);

            auto draw_now_playing = [&]() {
                nowplaying::FullscreenDrawState nps{};
                nps.art_bmp = current_art_bmp_.Get();
                nps.art_blur_bmp = current_art_blur_bmp_.Get();
                nps.has_track = has_now_playing_;
                nps.track = now_playing_track_;
                nps.is_playing = player_is_playing_;
                nps.pos_sec = EffectivePlayerPosSec();
                nps.dur_sec = player_dur_sec_;
                nps.shuffle = shuffle_;
                nps.repeat_mode = repeat_mode_;
                nps.is_favorite = has_now_playing_ && IsPathFavorited(now_playing_track_.TrackId());
                nps.show_spectrum = np_show_spectrum_;
                nps.show_vu = np_show_vu_;
                nps.vu_warm_dial = (prefs_.vu_dial_style == "auto") ? theme::IsLightMode() : (prefs_.vu_dial_style == "warm");
                nps.show_detail = np_show_detail_;
                nps.spectrum = &spectrum_;
                nps.state_kind = active_player_session_ ? state_kind_ : "idle";
                PopulateNowPlayingTelemetry(nps);
                nps.right_tab = np_right_tab_;
                nps.lyrics_loading = lyrics_loading_;
                nps.has_lyrics = has_current_lyrics_;
                nps.lyrics = current_lyrics_;
                nps.lyrics_scroll_y = np_lyrics_scroll_y_;
                nps.lyrics_focus_idx = np_lyrics_focus_idx_;
                nps.lyrics_font_scale = prefs_.LyricsFontScale();
                nps.queue_scroll_y = np_queue_scroll_y_;
                nps.queue = &play_queue_;
                nps.queue_playing_idx = play_queue_idx_;
                nps.hover_id = hover_id_;
                nps.pressed_id = pressed_id_;
                nps.hover_scrollbar = hover_np_scrollbar_;
                nps.dragging_scrollbar = dragging_np_scrollbar_;
                nps.hover_lyric_idx = hover_np_lyric_idx_;
                nps.hover_queue_idx = hover_np_queue_idx_;
                nps.hover_queue_sub = hover_np_queue_sub_;
                nps.drag_queue_idx = dragging_np_queue_idx_;
                nps.drag_queue_target = np_queue_drag_target_;
                nps.get_track_thumb = [this](const TrackInfo& tr) -> ID2D1Bitmap* {
                    return GetCachedThumbByKey(tr.file_path, { tr.file_path });
                };
                nps.ja = prefs_.japanese;
                nowplaying::DrawFullscreenNowPlaying(gpu_, ctx, np_layout_, nps);
            };

            auto draw_tab = [&](MainTab tab, float alpha, float sx) {
                if (alpha <= 0.005f) return;
                if (tab == MainTab::NowPlaying) {
                    draw_now_playing();
                } else if (tab == MainTab::Home) {
                    home_signal_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                    home_controls_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                    home_volume_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                    D2D1_RECT_F sr = D2D1::RectF(home_spec_rect_.left + sx, home_spec_rect_.top, home_spec_rect_.right + sx, home_spec_rect_.bottom);
                    widgets::DrawSpectrumOled(gpu_, ctx, sr, spectrum_, state_kind_, false, prefs_.spectrum_max_khz);
                } else if (tab == MainTab::PeqDsp) {
                    dsp_spatial_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                    dsp_peq_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                    dsp_stage_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                    dsp_loud_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                    dsp_conv_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                } else if (tab == MainTab::Player) {
                    player_list_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                } else {
                    settings_bar_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                    if (settings_subtab_ == 0) {
                        settings_io_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                        settings_engine_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                    } else {
                        about_reg_.BlitTo(ctx, alpha, sx, 0.0f);
                    }
                }
            };

            // Clip main content strictly to Main Content Canvas so transitions never bleed into Sidebar or Transport Bar
            ctx->PushAxisAlignedClip(canvas_rect_, D2D1_ANTIALIAS_MODE_ALIASED);
            if (tab_anim_t_ < 1.0f && active_tab_ != MainTab::NowPlaying && prev_tab_ != MainTab::NowPlaying) {
                float e = 1.0f - std::pow(1.0f - tab_anim_t_, 3.0f);
                float dir = (static_cast<int>(active_tab_) > static_cast<int>(prev_tab_)) ? 1.0f : -1.0f;
                draw_tab(prev_tab_, 1.0f - e, -dir * 12.0f * e);
                draw_tab(active_tab_, e, dir * 12.0f * (1.0f - e));
            } else {
                draw_tab(active_tab_, 1.0f, 0.0f);
            }
            ctx->PopAxisAlignedClip();

            // Persistent Left Sidebar & Dedicated Bottom Transport Bar
            header_reg_.BlitTo(ctx);
            footer_reg_.BlitTo(ctx);

            if (popup_.open) widgets::DrawDropdownPopup(gpu_, ctx, popup_);
            if (info_modal_open_) {
                modal_layout_ = widgets::ComputeModalOverlayLayout(gpu_.WidthDip(), gpu_.HeightDip(), false);
                widgets::DrawInfoModal(gpu_, ctx, gpu_.WidthDip(), gpu_.HeightDip(), modal_layout_,
                                       info_modal_title_, info_modal_body_, modal_scroll_y_, modal_max_scroll_,
                                       modal_hover_close_, prefs_.japanese);
            } else if (guide_modal_open_) {
                modal_layout_ = widgets::ComputeModalOverlayLayout(gpu_.WidthDip(), gpu_.HeightDip(), true);
                auto gitems = guide::GetGuideTabItems(guide_tab_, prefs_.japanese);
                std::vector<std::pair<std::wstring, std::wstring>> pairs;
                pairs.reserve(gitems.size());
                for (auto& g : gitems) pairs.emplace_back(std::move(g.heading), std::move(g.body));
                widgets::DrawGuideModal(gpu_, ctx, gpu_.WidthDip(), gpu_.HeightDip(), modal_layout_,
                                        guide_tab_, modal_hover_tab_, pairs, modal_scroll_y_, modal_max_scroll_,
                                        modal_hover_close_, prefs_.japanese);
            }
        };

        if (full) {
            composite_all();
        } else {
            float inv = 1.0f / gpu_.Scale();
            for (const auto& pr : paint_rects) {
                D2D1_RECT_F dip = D2D1::RectF(pr.left * inv, pr.top * inv, pr.right * inv, pr.bottom * inv);
                ctx->PushAxisAlignedClip(dip, D2D1_ANTIALIAS_MODE_ALIASED);
                composite_all();
                ctx->PopAxisAlignedClip();
            }
        }

        std::vector<RECT> empty;
        gpu_.EndDrawAndPresent(full ? empty : dirty_.PresentRects(), vsync);
        dirty_.AdvanceFrame();
        if (full && hwnd_ && GetUpdateRect(hwnd_, nullptr, FALSE)) {
            ValidateRect(hwnd_, nullptr);
        }

        auto t1 = std::chrono::steady_clock::now();
        last_frame_ms_ = std::chrono::duration<double, std::milli>(t1 - t0).count();
        if (last_frame_ms_ > max_frame_ms_) max_frame_ms_ = last_frame_ms_;
        frame_ms_sum_ += last_frame_ms_;
        if (last_frame_ms_ >= 35.0) {
            ++render_stall_count_;
            if (render_stall_count_ <= 12 || (render_stall_count_ % 20 == 0)) {
                char buf[160];
                std::snprintf(buf, sizeof(buf), "Slow frame #%llu: total=%.1fms present=%.1fms vsync=%d full=%d tab=%d",
                              static_cast<unsigned long long>(frame_counter_), last_frame_ms_, gpu_.LastPresentMs(),
                              vsync ? 1 : 0, full ? 1 : 0, static_cast<int>(active_tab_));
                RecordRenderLog(buf);
            }
        }
        last_regions_rendered_ = rendered;
        last_regions_total_ = total;
        ++frame_counter_;
    }

    // =========================================================================
    // Zone 1: Left Navigation Sidebar (Apple Music / Roon Standard)
    // =========================================================================
    void DrawHeader(ID2D1DeviceContext* ctx, float w, float h) {
        ctx->FillRectangle(D2D1::RectF(0, 0, w, h), gpu_.Solid(theme::BgSidebar));
        ctx->DrawLine(D2D1::Point2F(w - 0.5f, 0), D2D1::Point2F(w - 0.5f, h), gpu_.Solid(theme::BorderHairline), 1.0f);

        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - header_reg_.rect.left, wr.top - header_reg_.rect.top,
                               wr.right - header_reg_.rect.left, wr.bottom - header_reg_.rect.top);
        };

        // 1. Unified Top Source & Engine Control Card (DESIGN.md Surface 1 card + hairline)
        const bool is_ext_mode = IsExternalMode();
        const bool can_switch_src = !active_;
        D2D1_RECT_F st = loc(sidebar_status_rect_);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(st, 12.0f, 12.0f), gpu_.Solid(theme::BgCard));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(st, 12.0f, 12.0f), gpu_.Solid(theme::BorderHairline), 0.9f);

        // Row 1 inside card: [Player | ASIO 入力] (greyed out while active) + Theme Toggle
        widgets::DrawSegmentedContainer(gpu_, ctx, loc(src_seg_bg_rect_), 8.0f);
        widgets::DrawSegmentedItem(gpu_, ctx, loc(src_player_rect_), L"Player",
                                   !is_ext_mode, can_switch_src && hover_id_ == 108, can_switch_src, false);
        widgets::DrawSegmentedItem(gpu_, ctx, loc(src_asio_rect_),
                                   prefs_.input == "loopback" ? T(L"WASAPI", L"WASAPI") : T(L"ASIO 入力", L"ASIO In"),
                                   is_ext_mode, can_switch_src && hover_id_ == 109, can_switch_src, false);

        {
            D2D1_RECT_F tr = loc(header_theme_rect_);
            bool hov = (hover_id_ == 107);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(tr, 8.0f, 8.0f),
                                      gpu_.Solid(hov ? theme::BgControlHov : theme::BgSubCard));
            if (hov) {
                ctx->DrawRoundedRectangle(D2D1::RoundedRect(tr, 8.0f, 8.0f), gpu_.Solid(theme::BorderFocus), 0.9f);
            }
            widgets::DrawThemeGlyph(gpu_, ctx, (tr.left + tr.right) * 0.5f, (tr.top + tr.bottom) * 0.5f,
                                    7.2f, theme::IsLightMode(), hov ? theme::GoldBright : theme::TextSecondary);
        }

        // Hairline divider inside top card
        float card_div_y = loc(src_seg_bg_rect_).bottom + 9.0f;
        ctx->DrawLine(D2D1::Point2F(st.left + 10.0f, card_div_y), D2D1::Point2F(st.right - 10.0f, card_div_y),
                      gpu_.Solid(theme::BorderHairline), 1.0f);

        // Status dot + live state / rate + speed
        D2D1_COLOR_F dot_c = theme::TextMuted;
        if (state_kind_ == "playing") dot_c = theme::Emerald;
        else if (state_kind_ == "waiting" || state_kind_ == "buffering" || state_kind_ == "reconnecting") dot_c = theme::Amber;
        else if (state_kind_ == "error") dot_c = theme::CoralRed;

        float sy = card_div_y + 13.0f;
        if (state_kind_ == "playing") {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(st.left + 15.0f, sy), 5.5f, 5.5f),
                             gpu_.Solid(D2D1::ColorF(dot_c.r, dot_c.g, dot_c.b, 0.25f)));
        }
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(st.left + 15.0f, sy), 3.3f, 3.3f), gpu_.Solid(dot_c));

        std::wstring eng_lbl;
        if (active_) {
            if (state_kind_ == "reconnecting" || state_kind_ == "error") eng_lbl = status_label_;
            else eng_lbl = FormatTargetHeadline() + (active_player_session_ ? L" Direct" : L" Bridge");
        } else {
            eng_lbl = (busy_asio_ && prefs_.input == "asio" && is_ext_mode) ? T(L"ASIO 使用中", L"ASIO Busy") : status_label_;
        }
        gpu_.DrawTextEllipsis(eng_lbl, gpu_.Fonts().ui_xs.Get(),
                              D2D1::RectF(st.left + 24.0f, card_div_y + 5.0f, st.right - 52.0f, card_div_y + 21.0f),
                              theme::TextPrimary);

        if (active_ && state_kind_ == "playing" && live_speed_x_ > 0.01) {
            wchar_t spb[24];
            std::swprintf(spb, 24, L"%.2f×", live_speed_x_);
            gpu_.DrawTextEllipsis(spb, gpu_.Fonts().mono_small.Get(),
                                  D2D1::RectF(st.right - 52.0f, card_div_y + 5.0f, st.right - 10.0f, card_div_y + 21.0f),
                                  theme::GoldBright, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }

        std::wstring sub_dev = FriendlyOutputName();
        if (prefs_.cuda) sub_dev += L" · GPU";
        gpu_.DrawTextEllipsis(sub_dev, gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(st.left + 11.0f, card_div_y + 22.0f, st.right - 10.0f, card_div_y + 38.0f),
                              theme::TextMuted);

        // Conditional Action Button: Stop when active; "外部入力を開始" ONLY in External stopped mode; NONE in Player stopped mode
        if (active_) {
            widgets::DrawButton(gpu_, ctx, loc(stop_btn_rect_),
                                stopping_ ? T(L"停止中…", L"Stopping…") : T(L"停止", L"Stop"),
                                false, hover_id_ == 105, pressed_id_ == 105, true);
        } else if (is_ext_mode) {
            widgets::DrawButton(gpu_, ctx, loc(start_btn_rect_),
                                T(L"外部入力を開始", L"Start External Input"),
                                true, hover_id_ == 104, pressed_id_ == 104, (!busy_asio_ || prefs_.input != "asio"));
        }

        // 2. Primary Navigation Rail (5 Views; Now Playing & Library greyed out in External Input mode)
        const bool player_nav_en = !is_ext_mode;
        widgets::DrawSidebarNavItem(gpu_, ctx, loc(nav_nowplaying_rect_), L"Now Playing",
                                    widgets::NavIcon::NowPlaying, active_tab_ == MainTab::NowPlaying,
                                    player_nav_en && hover_id_ == 111, player_nav_en);
        widgets::DrawSidebarNavItem(gpu_, ctx, loc(nav_player_rect_), T(L"ライブラリ", L"Library"),
                                    widgets::NavIcon::Player, active_tab_ == MainTab::Player,
                                    player_nav_en && hover_id_ == 103, player_nav_en);
        widgets::DrawSidebarNavItem(gpu_, ctx, loc(nav_home_rect_), T(L"サウンド / HOME", L"Sound / HOME"),
                                    widgets::NavIcon::Home, active_tab_ == MainTab::Home, hover_id_ == 102, true);
        widgets::DrawSidebarNavItem(gpu_, ctx, loc(nav_peq_rect_), T(L"PEQ / DSP", L"PEQ / DSP"),
                                    widgets::NavIcon::Waveform, active_tab_ == MainTab::PeqDsp, hover_id_ == 101, true);
        widgets::DrawSidebarNavItem(gpu_, ctx, loc(nav_settings_rect_), T(L"詳細設定", L"Settings"),
                                    widgets::NavIcon::Settings, active_tab_ == MainTab::Settings, hover_id_ == 100, true);
        if (has_update_result_ && latest_update_.ok && latest_update_.update_available) {
            D2D1_RECT_F sr = loc(nav_settings_rect_);
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sr.right - 12.0f, (sr.top + sr.bottom) * 0.5f), 3.6f, 3.6f),
                             gpu_.Solid(theme::GoldBright));
        }

        // Hairline divider between Primary Navigation and Integrated Library Browser
        float div_y = loc(pl_side_seg_bg_rect_).top - 9.0f;
        ctx->DrawLine(D2D1::Point2F(16.0f, div_y), D2D1::Point2F(w - 16.0f, div_y), gpu_.Solid(theme::BorderHairline), 1.0f);

        // 3. Integrated Folders & Playlists Browser (greyed out when in External Input mode)
        widgets::DrawSegmentedContainer(gpu_, ctx, loc(pl_side_seg_bg_rect_), 8.0f);
        widgets::DrawSegmentedItem(gpu_, ctx, loc(pl_tab_folders_rect_), T(L"フォルダ", L"Folders"),
                                   lib_.left_tab == 0, player_nav_en && hover_id_ == 430, player_nav_en, false);
        widgets::DrawSegmentedItem(gpu_, ctx, loc(pl_tab_playlists_rect_), T(L"プレイリスト", L"Playlists"),
                                   lib_.left_tab == 1, player_nav_en && hover_id_ == 431, player_nav_en, false);

        D2D1_RECT_F list = loc(pl_side_list_rect_);
        ctx->PushAxisAlignedClip(list, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (lib_.left_tab == 0) {
            if (folder_tree_.empty()) {
                gpu_.DrawTextWrapped(T(L"「+ フォルダ」から\n音楽フォルダを登録", L"Click '+ Folder' to\nadd a music folder"),
                                     gpu_.Fonts().ui_xs.Get(), theme::PadRect(list, 6.0f), theme::TextMuted,
                                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            } else {
                constexpr float row_h = 28.0f;
                float view_h = std::max(1.0f, theme::RectH(list) - 4.0f);
                float max_s = std::max(0.0f, static_cast<float>(folder_tree_.size()) * row_h - view_h);
                folder_tree_scroll_y_ = std::clamp(folder_tree_scroll_y_, 0.0f, max_s);
                int first = std::max(0, static_cast<int>(std::floor(folder_tree_scroll_y_ / row_h)));
                int last = std::min(static_cast<int>(folder_tree_.size()) - 1,
                                    static_cast<int>(std::ceil((folder_tree_scroll_y_ + view_h) / row_h)));
                float right_e = list.right - (max_s > 1.0f ? 8.0f : 2.0f);

                for (int i = first; i <= last; ++i) {
                    const auto& nd = folder_tree_[static_cast<size_t>(i)];
                    float y = list.top + 2.0f + i * row_h - folder_tree_scroll_y_;
                    D2D1_RECT_F rr = D2D1::RectF(list.left, y + 1.0f, right_e, y + row_h - 1.0f);
                    bool sel = (!selected_folder_path_.empty() && nd.path == selected_folder_path_);
                    if (sel) {
                        ctx->FillRoundedRectangle(D2D1::RoundedRect(rr, 7.0f, 7.0f), gpu_.Solid(theme::GoldDarkBg));
                    } else if (hover_side_idx_ == i) {
                        ctx->FillRoundedRectangle(D2D1::RoundedRect(rr, 7.0f, 7.0f), gpu_.Solid(theme::BgSubCard));
                    }

                    float indent = 6.0f + std::min(nd.depth, 5) * 12.0f;
                    float chev_x = rr.left + indent;
                    float cy = (rr.top + rr.bottom) * 0.5f;
                    if (nd.has_children) {
                        auto* cb = gpu_.Solid(sel ? theme::GoldBright : theme::TextMuted);
                        if (nd.expanded) {
                            ctx->DrawLine(D2D1::Point2F(chev_x + 1.0f, cy - 2.0f), D2D1::Point2F(chev_x + 4.5f, cy + 2.0f), cb, 1.3f);
                            ctx->DrawLine(D2D1::Point2F(chev_x + 4.5f, cy + 2.0f), D2D1::Point2F(chev_x + 8.0f, cy - 2.0f), cb, 1.3f);
                        } else {
                            ctx->DrawLine(D2D1::Point2F(chev_x + 2.5f, cy - 3.5f), D2D1::Point2F(chev_x + 6.5f, cy), cb, 1.3f);
                            ctx->DrawLine(D2D1::Point2F(chev_x + 6.5f, cy), D2D1::Point2F(chev_x + 2.5f, cy + 3.5f), cb, 1.3f);
                        }
                    }

                    float fx = chev_x + 12.0f;
                    D2D1_COLOR_F fcol = sel ? theme::GoldBright : theme::TextMuted;
                    widgets::DrawMsIcon(gpu_, ctx, fx + 6.0f, cy, 14.5f, widgets::MsIcon::Folder, fcol, false);

                    gpu_.DrawTextEllipsis(nd.label, sel ? gpu_.Fonts().ui_bold.Get() : gpu_.Fonts().ui_small.Get(),
                                          D2D1::RectF(fx + 16.0f, rr.top, rr.right - 4.0f, rr.bottom),
                                          sel ? (theme::IsLightMode() ? theme::GoldBright : theme::GoldBright) : theme::TextSecondary);
                }

                if (max_s > 1.0f) {
                    float bar_h = std::max(24.0f, view_h * (view_h / std::max(1.0f, static_cast<float>(folder_tree_.size()) * row_h)));
                    float bar_y = list.top + 2.0f + (folder_tree_scroll_y_ / max_s) * (view_h - bar_h);
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(list.right - 5.0f, bar_y, list.right - 1.0f, bar_y + bar_h), 2.0f, 2.0f),
                                              gpu_.Solid(Rgba(140, 140, 150, 0.28f)));
                }
            }
        } else {
            constexpr float row_h = 32.0f;
            float view_h = std::max(1.0f, theme::RectH(list) - 4.0f);
            float max_s = std::max(0.0f, static_cast<float>(lib_.playlists.size()) * row_h - view_h);
            playlist_scroll_y_ = std::clamp(playlist_scroll_y_, 0.0f, max_s);
            for (size_t i = 0; i < lib_.playlists.size(); ++i) {
                float y = list.top + 2.0f + static_cast<float>(i) * row_h - playlist_scroll_y_;
                if (y + row_h < list.top || y > list.bottom) continue;
                D2D1_RECT_F rr = D2D1::RectF(list.left, y + 1.0f, list.right - 2.0f, y + row_h - 1.0f);
                bool sel = (static_cast<int>(i) == selected_playlist_idx_);
                bool is_fav = (i == 0 || lib_.playlists[i].is_favorites);
                if (sel) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(rr, 7.0f, 7.0f), gpu_.Solid(theme::GoldDarkBg));
                } else if (hover_side_idx_ == static_cast<int>(i)) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(rr, 7.0f, 7.0f), gpu_.Solid(theme::BgSubCard));
                }
                float cy = (rr.top + rr.bottom) * 0.5f;
                if (is_fav) {
                    widgets::DrawHeartIcon(gpu_, ctx, D2D1::Point2F(rr.left + 13.0f, cy), 5.0f, true, false, false);
                } else {
                    widgets::DrawMsIcon(gpu_, ctx, rr.left + 13.0f, cy, 14.5f, widgets::MsIcon::QueueMusic,
                                        sel ? theme::GoldBright : theme::TextMuted, false);
                }
                std::wstring disp = is_fav ? T(L"お気に入り", L"Favorites") : lib_.playlists[i].name;
                gpu_.DrawTextEllipsis(disp, sel ? gpu_.Fonts().ui_bold.Get() : gpu_.Fonts().ui_small.Get(),
                                      D2D1::RectF(rr.left + 24.0f, rr.top, rr.right - 28.0f, rr.bottom),
                                      sel ? (theme::IsLightMode() ? theme::Gold : theme::GoldBright) : theme::TextSecondary);
                gpu_.DrawTextEllipsis(std::to_wstring(lib_.playlists[i].tracks.size()), gpu_.Fonts().mono_small.Get(),
                                      D2D1::RectF(rr.right - 28.0f, rr.top, rr.right - 6.0f, rr.bottom),
                                      theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
        }
        ctx->PopAxisAlignedClip();

        // Compact Folder / Playlist Action Buttons
        if (lib_.left_tab == 0) {
            widgets::DrawButton(gpu_, ctx, loc(pl_side_add_rect_), T(L"+ フォルダ", L"+ Folder"),
                                false, player_nav_en && hover_id_ == 432, player_nav_en && pressed_id_ == 432, player_nav_en);
            widgets::DrawButton(gpu_, ctx, loc(pl_side_del_rect_), T(L"削除", L"Remove"),
                                false, player_nav_en && hover_id_ == 433, player_nav_en && pressed_id_ == 433, player_nav_en && IsSelectedRootFolder());
        } else {
            bool is_custom = player_nav_en && (selected_playlist_idx_ >= 1 && selected_playlist_idx_ < static_cast<int>(lib_.playlists.size()));
            bool can_up = is_custom && (selected_playlist_idx_ > 1);
            bool can_dn = is_custom && (selected_playlist_idx_ + 1 < static_cast<int>(lib_.playlists.size()));
            widgets::DrawButton(gpu_, ctx, loc(pl_pl_new_rect_), T(L"+ 新規", L"+ New"), false, player_nav_en && hover_id_ == 450, player_nav_en && pressed_id_ == 450, player_nav_en);
            widgets::DrawButton(gpu_, ctx, loc(pl_pl_ren_rect_), T(L"改名", L"Ren"),    false, player_nav_en && hover_id_ == 451, player_nav_en && pressed_id_ == 451, is_custom);
            widgets::DrawButton(gpu_, ctx, loc(pl_pl_del_rect_), T(L"削除", L"Del"),    false, player_nav_en && hover_id_ == 452, player_nav_en && pressed_id_ == 452, is_custom);
            widgets::DrawButton(gpu_, ctx, loc(pl_pl_up_rect_),  L"▲",                  false, player_nav_en && hover_id_ == 453, player_nav_en && pressed_id_ == 453, can_up);
            widgets::DrawButton(gpu_, ctx, loc(pl_pl_dn_rect_),  L"▼",                  false, player_nav_en && hover_id_ == 454, player_nav_en && pressed_id_ == 454, can_dn);
            widgets::DrawButton(gpu_, ctx, loc(pl_side_add_rect_), T(L"M3U読", L"Load"), false, player_nav_en && hover_id_ == 432, player_nav_en && pressed_id_ == 432, player_nav_en);
            widgets::DrawButton(gpu_, ctx, loc(pl_side_del_rect_), T(L"M3U書", L"Save"), false, player_nav_en && hover_id_ == 433, player_nav_en && pressed_id_ == 433, player_nav_en && selected_playlist_idx_ >= 0);
        }

        // Subtle dim scrim over Folders/Playlists region when in External Input mode
        if (is_ext_mode) {
            D2D1_COLOR_F scrim = theme::BgSidebar;
            scrim.a = theme::IsLightMode() ? 0.56f : 0.62f;
            ctx->FillRectangle(D2D1::RectF(0.0f, div_y + 1.0f, w - 1.0f, h), gpu_.Solid(scrim));
        }
    }

    // =========================================================================
    // Zone 3: Dedicated Full-Width Bottom Transport Bar (Apple Music / Roon Standard)
    // =========================================================================
    void DrawFooter(ID2D1DeviceContext* ctx, float w, float h) {
        ctx->FillRectangle(D2D1::RectF(0, 0, w, h), gpu_.Solid(theme::BgHeader));
        ctx->DrawLine(D2D1::Point2F(0, 0.5f), D2D1::Point2F(w, 0.5f), gpu_.Solid(theme::BorderHairline), 1.0f);

        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - footer_reg_.rect.left, wr.top - footer_reg_.rect.top,
                               wr.right - footer_reg_.rect.left, wr.bottom - footer_reg_.rect.top);
        };
        const bool is_np_tab = (active_tab_ == MainTab::NowPlaying);
        const bool is_ext_mode = IsExternalMode();

        // 1. Left: Clickable Current Track Area — hidden on Now Playing so title/artist/format never duplicate!
        if (!is_np_tab && theme::RectW(transport_track_rect_) > 10.0f) {
            D2D1_RECT_F tr = loc(transport_track_rect_);
            bool hov = !is_ext_mode && (hover_id_ == 700);
            if (hov) {
                ctx->FillRoundedRectangle(D2D1::RoundedRect(tr, 9.0f, 9.0f), gpu_.Solid(theme::BgSubCard));
            }
            float art_s = 46.0f;
            float ay = (tr.top + tr.bottom - art_s) * 0.5f;
            D2D1_RECT_F ar = D2D1::RectF(tr.left + 4.0f, ay, tr.left + 4.0f + art_s, ay + art_s);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(ar, 7.0f, 7.0f), gpu_.Solid(theme::BgOled));
            if (current_art_bmp_ && has_now_playing_ && !is_ext_mode) {
                ComPtr<ID2D1Factory> fac;
                ctx->GetFactory(fac.GetAddressOf());
                ComPtr<ID2D1RoundedRectangleGeometry> rgeo;
                if (fac && SUCCEEDED(fac->CreateRoundedRectangleGeometry(D2D1::RoundedRect(ar, 7.0f, 7.0f), rgeo.GetAddressOf()))) {
                    ctx->PushLayer(D2D1::LayerParameters(ar, rgeo.Get()), nullptr);
                    ctx->DrawBitmap(current_art_bmp_.Get(), ar, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    ctx->PopLayer();
                } else {
                    ctx->DrawBitmap(current_art_bmp_.Get(), ar, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                }
            } else {
                D2D1_POINT_2F ac{ (ar.left + ar.right) * 0.5f, (ar.top + ar.bottom) * 0.5f };
                ctx->DrawEllipse(D2D1::Ellipse(ac, 13.0f, 13.0f), gpu_.Solid(Rgba(255, 255, 255, 0.14f)), 1.2f);
                ctx->FillEllipse(D2D1::Ellipse(ac, 4.0f, 4.0f), gpu_.Solid(is_ext_mode ? theme::TextDisabled : theme::GoldOnOled));
            }

            float tx0 = ar.right + 12.0f;
            float mid_y = (tr.top + tr.bottom) * 0.5f;
            if (is_ext_mode) {
                std::wstring t_line = (active_ && !live_input_text_.empty())
                    ? live_input_text_
                    : T(L"外部入力モード（Player 停止中）", L"External Input Mode (Player Disabled)");
                std::wstring s_line = prefs_.input == "loopback"
                    ? T(L"WASAPI 入力 / ループバック", L"WASAPI Input / Loopback")
                    : T(L"仮想ASIO入力", L"Virtual ASIO Input");
                gpu_.DrawTextEllipsis(t_line, gpu_.Fonts().ui_bold.Get(),
                                      D2D1::RectF(tx0, tr.top + 6.0f, tr.right - 6.0f, mid_y + 2.0f),
                                      theme::TextDisabled);
                gpu_.DrawTextEllipsis(s_line, gpu_.Fonts().ui_small.Get(),
                                      D2D1::RectF(tx0, mid_y + 1.0f, tr.right - 6.0f, tr.bottom - 5.0f),
                                      theme::TextDisabled);
            } else if (has_now_playing_) {
                const std::wstring& t_line = now_playing_track_.title;
                const std::wstring& al_line = now_playing_track_.album;
                const std::wstring& ar_line = now_playing_track_.artist;
                if (!al_line.empty() && !ar_line.empty()) {
                    // 3 crisp stacked lines: Title / Album / Artist (no output format)
                    gpu_.DrawTextEllipsis(t_line, gpu_.Fonts().ui_bold.Get(),
                                          D2D1::RectF(tx0, tr.top + 1.0f, tr.right - 6.0f, tr.top + 19.0f),
                                          theme::TextPrimary);
                    gpu_.DrawTextEllipsis(al_line, gpu_.Fonts().ui_xs.Get(),
                                          D2D1::RectF(tx0, tr.top + 19.0f, tr.right - 6.0f, tr.top + 34.0f),
                                          theme::TextSecondary);
                    gpu_.DrawTextEllipsis(ar_line, gpu_.Fonts().ui_xs.Get(),
                                          D2D1::RectF(tx0, tr.top + 34.0f, tr.right - 6.0f, tr.bottom - 1.0f),
                                          theme::TextMuted);
                } else {
                    std::wstring sub = !ar_line.empty() ? ar_line : al_line;
                    gpu_.DrawTextEllipsis(t_line, gpu_.Fonts().ui_bold.Get(),
                                          D2D1::RectF(tx0, tr.top + 6.0f, tr.right - 6.0f, mid_y + 2.0f),
                                          theme::TextPrimary);
                    gpu_.DrawTextEllipsis(sub, gpu_.Fonts().ui_small.Get(),
                                          D2D1::RectF(tx0, mid_y + 1.0f, tr.right - 6.0f, tr.bottom - 5.0f),
                                          theme::TextSecondary);
                }
            } else {
                gpu_.DrawTextEllipsis(T(L"Aurallis Core Player", L"Aurallis Core Player"), gpu_.Fonts().ui_bold.Get(),
                                      D2D1::RectF(tx0, tr.top + 6.0f, tr.right - 6.0f, mid_y + 2.0f),
                                      theme::TextSecondary);
                gpu_.DrawTextEllipsis(T(L"クリックで Now Playing を開く", L"Click to open Now Playing"), gpu_.Fonts().ui_small.Get(),
                                      D2D1::RectF(tx0, mid_y + 1.0f, tr.right - 6.0f, tr.bottom - 5.0f),
                                      theme::TextMuted);
            }
        }

        // 2. Center: Transport Controls + Scrubbable Seekbar with Tabular Timestamps
        bool can_play = (!tracks_.empty() || has_now_playing_) && !is_ext_mode;
        widgets::DrawTransportButton(gpu_, ctx, loc(player_shuffle_rect_), widgets::TransportIcon::Shuffle,
                                     false, !is_ext_mode && hover_id_ == 405, !is_ext_mode && pressed_id_ == 405, !is_ext_mode, !is_ext_mode && shuffle_);
        widgets::DrawTransportButton(gpu_, ctx, loc(player_prev_rect_), widgets::TransportIcon::Prev,
                                     false, can_play && hover_id_ == 401, can_play && pressed_id_ == 401, can_play);
        widgets::DrawTransportButton(gpu_, ctx, loc(player_play_rect_),
                                     (!is_ext_mode && active_player_session_ && player_is_playing_) ? widgets::TransportIcon::Pause : widgets::TransportIcon::Play,
                                     true, can_play && hover_id_ == 402, can_play && pressed_id_ == 402, can_play);
        widgets::DrawTransportButton(gpu_, ctx, loc(player_next_rect_), widgets::TransportIcon::Next,
                                     false, can_play && hover_id_ == 404, can_play && pressed_id_ == 404, can_play);
        widgets::DrawTransportButton(gpu_, ctx, loc(player_repeat_rect_),
                                     repeat_mode_ == 2 ? widgets::TransportIcon::RepeatOne : widgets::TransportIcon::Repeat,
                                     false, !is_ext_mode && hover_id_ == 406, !is_ext_mode && pressed_id_ == 406, !is_ext_mode, !is_ext_mode && repeat_mode_ != 0);
        if (!is_np_tab && theme::RectW(player_deck_fav_rect_) > 4.0f) {
            D2D1_RECT_F fr = loc(player_deck_fav_rect_);
            bool fav = !is_ext_mode && has_now_playing_ && IsPathFavorited(now_playing_track_.TrackId());
            bool hov = !is_ext_mode && (hover_id_ == 407);
            if (hov) ctx->FillRoundedRectangle(D2D1::RoundedRect(fr, 8.0f, 8.0f), gpu_.Solid(theme::BgControl));
            widgets::DrawHeartIcon(gpu_, ctx, D2D1::Point2F((fr.left + fr.right) * 0.5f, (fr.top + fr.bottom) * 0.5f),
                                   6.2f, fav, hov && has_now_playing_, false);
        }

        D2D1_RECT_F sk = loc(player_seek_rect_);
        double dur = is_ext_mode ? 0.0 : (player_dur_sec_ > 0.1 ? player_dur_sec_ : (has_now_playing_ ? now_playing_track_.duration_sec : 0.0));
        double pos = is_ext_mode ? 0.0 : EffectivePlayerPosSec();
        widgets::DrawSeekBar(gpu_, ctx, sk, pos, dur, !is_ext_mode && hover_id_ == 410, !is_ext_mode && dragging_seek_);
        D2D1_COLOR_F ts_col = is_ext_mode ? theme::TextDisabled : theme::TextMuted;
        gpu_.DrawTextEllipsis(TrackInfo::FormatTime(pos), gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(sk.left - 48.0f, sk.top - 1.0f, sk.left - 6.0f, sk.bottom + 1.0f),
                              ts_col, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        gpu_.DrawTextEllipsis(TrackInfo::FormatTime(dur), gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(sk.right + 6.0f, sk.top - 1.0f, sk.right + 48.0f, sk.bottom + 1.0f),
                              ts_col, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        // Grey-out scrim over Left track info & Center transport section when in External Input mode
        if (is_ext_mode) {
            D2D1_COLOR_F scrim = theme::BgHeader;
            scrim.a = theme::IsLightMode() ? 0.52f : 0.56f;
            float scrim_r = std::max(0.0f, loc(transport_mute_rect_).left - 14.0f);
            ctx->FillRectangle(D2D1::RectF(0.0f, 1.0f, scrim_r, h), gpu_.Solid(scrim));
        }

        // 3. Right: Speaker Mute Icon + Horizontal Volume Slider + Monospace dB Readout
        {
            D2D1_RECT_F mr = loc(transport_mute_rect_);
            bool m_hov = (hover_id_ == 301);
            if (m_hov) ctx->FillRoundedRectangle(D2D1::RoundedRect(mr, 7.0f, 7.0f), gpu_.Solid(theme::BgControl));
            widgets::DrawSpeakerIcon(gpu_, ctx, (mr.left + mr.right) * 0.5f, (mr.top + mr.bottom) * 0.5f,
                                     7.2f, muted_, muted_ ? theme::Amber : (m_hov ? theme::TextPrimary : theme::TextSecondary));

            D2D1_RECT_F vr = loc(transport_vol_rect_);
            float cy = (vr.top + vr.bottom) * 0.5f;
            bool v_hov = (hover_id_ == 302 || dragging_transport_vol_);
            float th = v_hov ? 5.0f : 4.0f;
            D2D1_RECT_F track = D2D1::RectF(vr.left, cy - th * 0.5f, vr.right, cy + th * 0.5f);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(track, th * 0.5f, th * 0.5f), gpu_.Solid(theme::KnobTrack));

            float vnorm = static_cast<float>(std::clamp((prefs_.volume_db + 60.0) / 60.0, 0.0, 1.0));
            float fx = vr.left + vnorm * theme::RectW(vr);
            if (fx > vr.left + 1.0f) {
                ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vr.left, track.top, fx, track.bottom), th * 0.5f, th * 0.5f),
                                          gpu_.Solid(muted_ ? theme::Amber : (v_hov ? theme::GoldBright : theme::TextPrimary)));
            }
            float r_th = v_hov ? 6.0f : 4.8f;
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fx, cy), r_th, r_th),
                             gpu_.Solid(v_hov ? theme::GoldBright : theme::TextPrimary));

            wchar_t vb[24];
            if (muted_) std::swprintf(vb, 24, L"MUTE");
            else std::swprintf(vb, 24, L"%.1f dB", prefs_.volume_db);
            gpu_.DrawTextEllipsis(vb, gpu_.Fonts().mono_small.Get(),
                                  D2D1::RectF(vr.right + 6.0f, cy - 10.0f, w - 14.0f, cy + 10.0f),
                                  muted_ ? theme::Amber : theme::TextSecondary,
                                  DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }

    void DrawExclusionBanner(ID2D1DeviceContext*, const D2D1_RECT_F&, const D2D1_RECT_F&, bool) {
        // Eliminated in v2.0.2: replaced by Sidebar Source Switcher [Player | ASIO Input]
    }

    // =========================================================================
    // View 1: HOME (Surface 1 Signal Path + Recessed OLED Spectrum + Borderless Controls + Volume)
    // =========================================================================
    void DrawHomeSignalCard(ID2D1DeviceContext* ctx, float w, float h) {
        widgets::DrawCardFrame(gpu_, ctx, w, h, L"");

        float pad_x = 20.0f;
        float pad_t = 14.0f;
        float inner_w = std::max(180.0f, w - pad_x * 2.0f);

        const bool pre_106 = (dsp_.dsp_precision >= 106);
        const bool fir_106 = (prefs_.one_filter.find("-106bit") != std::string::npos);
        const bool any_106 = pre_106 || fir_106;
        gpu_.DrawTextEllipsis(L"SIGNAL PATH", gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(pad_x, pad_t, pad_x + 90.0f, pad_t + 20.0f), theme::TextMuted);
        {
            const std::wstring prec_lbl = (pre_106 && fir_106) ? L"106-bit FULL"
                                        : (pre_106 ? L"106-bit Pre-DSP"
                                        : (fir_106 ? L"106-bit FIR" : L"64-bit FP64"));
            const float bw = (pre_106 && !fir_106) ? 108.0f : (any_106 ? 94.0f : 84.0f);
            D2D1_RECT_F bp = D2D1::RectF(pad_x + 92.0f, pad_t, pad_x + 92.0f + bw, pad_t + 20.0f);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(bp, 6.0f, 6.0f),
                                      gpu_.Solid(any_106 ? theme::GoldDarkBg : theme::BgSubCard));
            gpu_.DrawTextEllipsis(prec_lbl, gpu_.Fonts().mono_small.Get(), bp,
                                  any_106 ? theme::GoldBright : theme::TextSecondary, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        if (active_ && state_kind_ == "playing" && live_speed_x_ > 0.01) {
            wchar_t sb[48];
            std::swprintf(sb, 48, L"● %.2f× Realtime", live_speed_x_);
            D2D1_COLOR_F sc = (live_speed_x_ >= 1.25) ? theme::Emerald : (live_speed_x_ >= 1.05 ? theme::GoldBright : theme::Amber);
            gpu_.DrawTextEllipsis(sb, gpu_.Fonts().mono_small.Get(),
                                  D2D1::RectF(w - pad_x - 148.0f, pad_t, w - pad_x, pad_t + 20.0f),
                                  sc, DWRITE_TEXT_ALIGNMENT_TRAILING);
        } else {
            gpu_.DrawTextEllipsis(status_detail_, gpu_.Fonts().ui_small.Get(),
                                  D2D1::RectF(pad_x + 206.0f, pad_t, w - pad_x, pad_t + 20.0f),
                                  state_kind_ == "error" ? theme::Amber : theme::TextMuted,
                                  DWRITE_TEXT_ALIGNMENT_TRAILING);
        }

        float tele_h = 84.0f;
        float strip_y = std::max(pad_t + 96.0f, h - tele_h);

        std::wstring in_badge = L"Virtual ASIO";
        std::wstring in_detail = T(L"Aurallis Core（ビットパーフェクト）", L"Aurallis Core (Bit-Perfect)");
        if (active_ && active_player_session_) {
            in_badge = L"Aurallis Player";
            in_detail = live_input_text_.empty()
                ? (pre_106 ? T(L"106-bit ダイレクト再生", L"106-bit Direct Playback")
                           : T(L"FP64 ダイレクト再生", L"FP64 Direct Playback"))
                : live_input_text_;
        } else if (active_ && !live_input_text_.empty()) {
            in_badge = live_input_text_;
            in_detail = prefs_.input == "asio" ? T(L"Aurallis Core 仮想ドライバ", L"Aurallis Core Virtual Driver")
                                               : T(L"WASAPI ループバック", L"WASAPI Loopback");
        } else if (prefs_.input == "loopback") {
            in_badge = L"WASAPI Loopback";
            in_detail = T(L"Windows 既定の再生先", L"Windows Default Playback");
        }

        float avail_top = pad_t + 26.0f;
        float hero_h = 70.0f;
        float hero_y = avail_top + std::max(0.0f, (strip_y - avail_top - hero_h) * 0.48f);

        float arrow_w = 34.0f;
        float arrow_gap = 12.0f;
        float left_w = std::max(130.0f, (inner_w - arrow_w - arrow_gap * 2.0f) * 0.44f);
        float arrow_x = pad_x + left_w + arrow_gap;
        float right_x = arrow_x + arrow_w + arrow_gap;
        float right_w = std::max(130.0f, w - pad_x - right_x);

        gpu_.DrawTextEllipsis(L"INPUT", gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(pad_x, hero_y, pad_x + left_w, hero_y + 15.0f), theme::TextMuted);
        gpu_.DrawTextEllipsis(in_badge, gpu_.Fonts().display_big.Get(),
                              D2D1::RectF(pad_x, hero_y + 16.0f, pad_x + left_w, hero_y + 48.0f), theme::TextPrimary);
        gpu_.DrawTextEllipsis(in_detail, gpu_.Fonts().ui_small.Get(),
                              D2D1::RectF(pad_x, hero_y + 50.0f, pad_x + left_w, hero_y + 67.0f), theme::TextSecondary);

        float ay = hero_y + 32.0f;
        auto* ab = gpu_.Solid(theme::Gold);
        ctx->DrawLine(D2D1::Point2F(arrow_x, ay), D2D1::Point2F(arrow_x + arrow_w - 3.0f, ay), ab, 1.8f);
        ctx->DrawLine(D2D1::Point2F(arrow_x + arrow_w - 9.0f, ay - 5.5f), D2D1::Point2F(arrow_x + arrow_w - 2.0f, ay), ab, 1.8f);
        ctx->DrawLine(D2D1::Point2F(arrow_x + arrow_w - 9.0f, ay + 5.5f), D2D1::Point2F(arrow_x + arrow_w - 2.0f, ay), ab, 1.8f);

        gpu_.DrawTextEllipsis(L"MASTER OUTPUT", gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(right_x, hero_y, right_x + right_w, hero_y + 15.0f), theme::TextMuted);
        D2D1_COLOR_F out_c = (state_kind_ == "error") ? theme::Amber : theme::GoldBright;
        gpu_.DrawTextEllipsis(FormatTargetHeadline(), gpu_.Fonts().display_hero.Get(),
                              D2D1::RectF(right_x, hero_y + 12.0f, right_x + right_w, hero_y + 49.0f), out_c);
        gpu_.DrawTextEllipsis(FormatTargetSubline(), gpu_.Fonts().ui_small.Get(),
                              D2D1::RectF(right_x, hero_y + 50.0f, right_x + right_w, hero_y + 67.0f), theme::TextSecondary);

        ctx->DrawLine(D2D1::Point2F(pad_x, strip_y), D2D1::Point2F(w - pad_x, strip_y), gpu_.Solid(theme::BorderHairline), 1.0f);

        float col_gap = 20.0f;
        float col_w = std::max(80.0f, (inner_w - col_gap) * 0.5f);

        const std::wstring fir_prec_w = fir_106 ? L"106-bit" : L"FP64";
        std::wstring backend = (!live_backend_.empty() && active_)
            ? live_backend_
            : (prefs_.cuda ? (L"GPU " + fir_prec_w + L" (" + theme::Utf8ToWide(prefs_.gpu_device) + L")")
                           : (L"CPU " + fir_prec_w + L" FIR"));
        std::wstring prot = pre_106 ? L"106-bit · " : L"";
        prot += prefs_.safe_headroom ? L"SafeHeadroom ON" : L"SafeHeadroom OFF";
        if (prefs_.IsAmpActive()) prot += L" · " + theme::Utf8ToWide(prefs_.amp_mode);
        std::string pre_sum = (!live_predsp_info_.empty() && active_) ? live_predsp_info_ : dsp_.Summary();
        if (!pre_sum.empty()) prot += L" · " + theme::Utf8ToWide(pre_sum);
        else if (!prefs_.IsAmpActive()) prot += T(L" · Pre-DSP バイパス", L" · Pre-DSP Bypass");

        const wchar_t* labels[4] = { L"OUTPUT DEVICE", L"DSP ENGINE", L"FILTER / FIR", L"PRE-DSP / SAFETY" };
        std::wstring vals[4] = { FriendlyOutputName(), backend, theme::Utf8ToWide(prefs_.one_filter), prot };
        float row_h = (h - strip_y - 14.0f) * 0.5f;
        for (int i = 0; i < 4; ++i) {
            int col = i % 2;
            int row = i / 2;
            float tx = pad_x + col * (col_w + col_gap);
            float ty = strip_y + 8.0f + row * row_h;
            gpu_.DrawTextEllipsis(labels[i], gpu_.Fonts().mono_small.Get(),
                                  D2D1::RectF(tx, ty, tx + col_w, ty + 14.0f), theme::TextMuted);
            gpu_.DrawTextEllipsis(vals[i], gpu_.Fonts().ui_small.Get(),
                                  D2D1::RectF(tx, ty + 14.0f, tx + col_w, ty + 32.0f),
                                  (i == 0 || i == 1) ? theme::TextPrimary : theme::TextSecondary);
        }
    }

    void DrawHomeControlsCard(ID2D1DeviceContext* ctx, float w, float h) {
        widgets::DrawCardFrame(gpu_, ctx, w, h, T(L"サウンドコントロール", L"Sound Control"), L"");

        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - home_controls_reg_.rect.left, wr.top - home_controls_reg_.rect.top,
                               wr.right - home_controls_reg_.rect.left, wr.bottom - home_controls_reg_.rect.top);
        };

        widgets::DrawInfoButton(gpu_, ctx, loc(info_sc_rect_), hover_id_ == 810, pressed_id_ == 810);
        {
            D2D1_RECT_F e_r = loc(sc_mode_easy_rect_);
            D2D1_RECT_F a_r = loc(sc_mode_adv_rect_);
            widgets::DrawSegmentedContainer(gpu_, ctx, D2D1::RectF(e_r.left - 2.5f, e_r.top - 2.5f, a_r.right + 2.5f, a_r.bottom + 2.5f), 8.0f);
            widgets::DrawSegmentedItem(gpu_, ctx, e_r, T(L"かんたん", L"Easy"), prefs_.sound_control_mode == 0, hover_id_ == 800, true, false);
            widgets::DrawSegmentedItem(gpu_, ctx, a_r, T(L"高度", L"Adv"),      prefs_.sound_control_mode == 1, hover_id_ == 801, true, false);
        }

        for (const auto& t : combos_) {
            if (t.id >= CMB_MODE && t.id <= CMB_MOD) {
                widgets::DrawComboBox(gpu_, ctx, loc(t.rect), ComboCaption(t.id), ComboCurrentLabel(t.id),
                                      hover_id_ == 200 + t.id, popup_.open && popup_.target_id == t.id, t.enabled);
            }
        }

        if (prefs_.sound_control_mode == 0) {
            D2D1_RECT_F l0 = loc(easy_load_rects_[0]);
            D2D1_RECT_F l2 = loc(easy_load_rects_[2]);
            gpu_.DrawTextEllipsis(T(L"システム負荷（処理精度）", L"System Load (Precision)"),
                                  gpu_.Fonts().ui_small.Get(),
                                  D2D1::RectF(l0.left, l0.top - 19.0f, l2.right, l0.top - 1.0f),
                                  theme::TextSecondary);
            widgets::DrawSegmentedContainer(gpu_, ctx, D2D1::RectF(l0.left - 2.5f, l0.top - 2.5f, l2.right + 2.5f, l0.bottom + 2.5f), 9.0f);
            const std::wstring load_labels[3] = {
                T(L"低（軽快）", L"Low (Light)"),
                T(L"中（おすすめ）", L"Mid (Rec.)"),
                T(L"高（高精度）", L"High (Ultra)")
            };
            for (int i = 0; i < 3; ++i) {
                widgets::DrawSegmentedItem(gpu_, ctx, loc(easy_load_rects_[i]), load_labels[i],
                                           prefs_.easy_load_level == i, hover_id_ == 802 + i, true, false);
            }

            D2D1_RECT_F s0 = loc(easy_style_rects_[0]);
            D2D1_RECT_F s1 = loc(easy_style_rects_[1]);
            gpu_.DrawTextEllipsis(T(L"音の傾向プリセット", L"Sound Style Preset"),
                                  gpu_.Fonts().ui_small.Get(),
                                  D2D1::RectF(s0.left, s0.top - 19.0f, s1.right, s0.top - 1.0f),
                                  theme::TextSecondary);
            const std::wstring style_titles[4] = {
                T(L"バランス・標準", L"Balanced"),
                T(L"高精細・リファレンス", L"Reference"),
                T(L"自然・アナログ志向", L"Natural Analog"),
                T(L"ハイレゾ・クリーン", L"Hi-Res Clean")
            };
            const std::wstring style_subs[4] = {
                T(L"迷ったらこれ（万能）", L"Recommended all-rounder"),
                T(L"輪郭明瞭・解像度重視", L"Maximum detail & clarity"),
                T(L"聴き疲れ少・生楽器向け", L"Fatigue-free, natural attack"),
                T(L"澄んだ高域・開放感", L"Airy & transparent")
            };
            for (int i = 0; i < 4; ++i) {
                bool sel = (prefs_.easy_sound_preset == i);
                bool hov = (hover_id_ == 805 + i);
                D2D1_RECT_F sr = loc(easy_style_rects_[i]);
                D2D1_COLOR_F bg = sel ? theme::GoldDarkBg : (hov ? theme::BgControl : theme::BgSubCard);
                ctx->FillRoundedRectangle(D2D1::RoundedRect(sr, 10.0f, 10.0f), gpu_.Solid(bg));
                if (sel) {
                    ctx->DrawRoundedRectangle(D2D1::RoundedRect(sr, 10.0f, 10.0f), gpu_.Solid(theme::BorderFocus), 1.0f);
                }
                float mid_y = (sr.top + sr.bottom) * 0.5f;
                gpu_.DrawTextEllipsis(style_titles[i], sel ? gpu_.Fonts().ui_bold.Get() : gpu_.Fonts().ui_small.Get(),
                                      D2D1::RectF(sr.left + 10.0f, sr.top + 3.0f, sr.right - 8.0f, mid_y + 1.0f),
                                      sel ? theme::GoldBright : theme::TextPrimary);
                gpu_.DrawTextEllipsis(style_subs[i], gpu_.Fonts().ui_xs.Get(),
                                      D2D1::RectF(sr.left + 10.0f, mid_y, sr.right - 8.0f, sr.bottom - 3.0f),
                                      theme::TextSecondary);
            }

            D2D1_RECT_F sumr = loc(easy_summary_rect_);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(sumr, 10.0f, 10.0f), gpu_.Solid(theme::BgSubCard));
            float tx_r = loc(info_one_rect_).left - 6.0f;
            float smid = (sumr.top + sumr.bottom) * 0.5f;
            gpu_.DrawTextEllipsis(T(L"フィルター: ", L"Filter: ") + theme::Utf8ToWide(prefs_.one_filter),
                                  gpu_.Fonts().ui_xs.Get(),
                                  D2D1::RectF(sumr.left + 10.0f, sumr.top + 4.0f, std::max(sumr.left + 60.0f, tx_r), smid),
                                  theme::TextSecondary);
            std::string active_mod = prefs_.IsPcm() ? prefs_.pcm_shaper : prefs_.SelectedModulator();
            gpu_.DrawTextEllipsis((prefs_.IsPcm() ? T(L"シェーパー: ", L"Shaper: ") : T(L"モジュレーター: ", L"Mod: ")) + theme::Utf8ToWide(active_mod),
                                  gpu_.Fonts().ui_xs.Get(),
                                  D2D1::RectF(sumr.left + 10.0f, smid, std::max(sumr.left + 60.0f, tx_r), sumr.bottom - 4.0f),
                                  theme::TextMuted);
            widgets::DrawInfoButton(gpu_, ctx, loc(info_one_rect_), hover_id_ == 813, pressed_id_ == 813);
            widgets::DrawInfoButton(gpu_, ctx, loc(info_mod_rect_), hover_id_ == 815, pressed_id_ == 815);
            widgets::DrawButton(gpu_, ctx, loc(easy_reset_rect_), T(L"おすすめに戻す", L"Recommended"),
                                false, hover_id_ == 809, pressed_id_ == 809, !stopping_);
        } else {
            widgets::DrawInfoButton(gpu_, ctx, loc(info_one_rect_), hover_id_ == 813, pressed_id_ == 813);
            widgets::DrawInfoButton(gpu_, ctx, loc(info_nx_rect_),  hover_id_ == 814, pressed_id_ == 814);
            widgets::DrawInfoButton(gpu_, ctx, loc(info_mod_rect_), hover_id_ == 815, pressed_id_ == 815);
        }

        // Embedded Aurallis Organic Engine Sub-Surface (Surface 2 — ZERO nested outline box!)
        D2D1_RECT_F dr = loc(amp_deck_rect_);
        bool amp_lit = prefs_.IsAmpActive();
        ctx->FillRoundedRectangle(D2D1::RoundedRect(dr, 12.0f, 12.0f), gpu_.Solid(theme::BgSubCard));

        gpu_.DrawTextEllipsis(L"Aurallis Organic Engine", gpu_.Fonts().ui_bold.Get(),
                              D2D1::RectF(dr.left + 14.0f, dr.top + 8.0f, loc(info_amp_rect_).left - 6.0f, dr.top + 30.0f),
                              theme::TextPrimary);
        widgets::DrawInfoButton(gpu_, ctx, loc(info_amp_rect_), hover_id_ == 811, pressed_id_ == 811);

        if (prefs_.sound_control_mode != 0) {
            widgets::DrawPillToggle(gpu_, ctx, loc(amp_voicing_rect_),
                                    (prefs_.amp_enabled && prefs_.amp_voicing) ? T(L"質感 ON", L"Voicing") : T(L"フラット", L"Flat"),
                                    prefs_.amp_enabled && prefs_.amp_voicing, hover_id_ == 121, !stopping_ && prefs_.amp_enabled, theme::Gold);
        }
        widgets::DrawPillToggle(gpu_, ctx, loc(amp_power_rect_),
                                prefs_.amp_enabled ? L"ON" : L"OFF",
                                prefs_.amp_enabled, hover_id_ == 120, !stopping_, theme::Gold);

        auto prof = organic::GetProfile(prefs_.amp_mode);
        float int_boost = std::clamp(0.75f + 0.15f * (prefs_.amp_intensity / 100.0f), 0.75f, 1.25f);
        float glow_int = std::clamp(((prefs_.amp_drive * 0.65f + prefs_.amp_iron * 0.35f) / 100.0f) * int_boost, 0.0f, 1.0f);
        organic::DrawOrganicVisual(gpu_, ctx, loc(amp_visual_rect_), prof.visual_kind, amp_lit, glow_int, hover_id_ == 122);

        for (const auto& t : combos_) {
            if (t.id == CMB_AMP_MODE) {
                widgets::DrawComboBox(gpu_, ctx, loc(t.rect),
                                      prefs_.sound_control_mode == 0 ? T(L"アンプタイプ", L"Amp Style") : T(L"出力段トポロジー", L"Output Topology"),
                                      ComboCurrentLabel(CMB_AMP_MODE),
                                      hover_id_ == 200 + CMB_AMP_MODE, popup_.open && popup_.target_id == CMB_AMP_MODE, t.enabled);
            }
        }
        gpu_.DrawTextEllipsis(T(L"強度", L"Strength"), gpu_.Fonts().ui_small.Get(),
                              loc(amp_int_label_rect_), theme::TextSecondary);
        {
            D2D1_RECT_F s0 = loc(amp_int_rects_[0]);
            D2D1_RECT_F s2 = loc(amp_int_rects_[2]);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(s0.left - 2.0f, s0.top - 2.0f, s2.right + 2.0f, s0.bottom + 2.0f), 8.0f, 8.0f),
                                      gpu_.Solid(theme::BgCard));
            const std::wstring int_labels[3] = { T(L"標準", L"1x"), T(L"強", L"2x"), T(L"超強", L"3x") };
            for (int si = 0; si < 3; ++si) {
                bool sel = (si == 0 && prefs_.amp_intensity < 150) ||
                           (si == 1 && prefs_.amp_intensity >= 150 && prefs_.amp_intensity < 250) ||
                           (si == 2 && prefs_.amp_intensity >= 250);
                widgets::DrawSegmentedItem(gpu_, ctx, loc(amp_int_rects_[si]), int_labels[si],
                                           sel, hover_id_ == 123 + si, !stopping_, sel && prefs_.amp_enabled);
            }
        }

        if (prefs_.sound_control_mode == 0) {
            std::wstring desc = (prefs_.amp_mode == "aura-classa-pure")
                ? T(L"端正で瑞々しい透明感（純A級半導体アンプ風）", L"Refined, airy transparency (Pure Class-A)")
                : ((prefs_.amp_mode == "aura-tube-rich")
                    ? T(L"厚みと力強い立体感（KT88 パワー管風）", L"Rich weight and dynamic punch (KT88 Power Tube)")
                    : T(L"温かく艶やかな音色（300B 直熱三極管風）", L"Warm, lush sheen (300B SET Tube)"));
            D2D1_RECT_F s0 = loc(amp_int_rects_[0]);
            D2D1_RECT_F s2 = loc(amp_int_rects_[2]);
            gpu_.DrawTextWrapped(desc, gpu_.Fonts().ui_xs.Get(),
                                 D2D1::RectF(s0.left, s0.bottom + 10.0f, s2.right, dr.bottom - 10.0f),
                                 amp_lit ? theme::TextSecondary : theme::TextMuted);
        }

        bool is_classa = (prefs_.amp_mode == "aura-classa-pure");
        for (const auto& kb : knobs_) {
            if (kb.id < KNOB_AMP_DRIVE || kb.id > KNOB_AMP_HARM) continue;
            widgets::MiniKnobSpec sp;
            sp.center = D2D1::Point2F(kb.center.x - home_controls_reg_.rect.left, kb.center.y - home_controls_reg_.rect.top);
            sp.radius = kb.radius;
            sp.active = amp_lit;
            sp.enabled = kb.enabled;
            sp.hovered = (hover_knob_id_ == kb.id);
            sp.dragging = (drag_knob_id_ == kb.id);
            sp.highlight_accent = false;
            int val = (kb.id == KNOB_AMP_DRIVE) ? prefs_.amp_drive : (kb.id == KNOB_AMP_IRON ? prefs_.amp_iron : prefs_.amp_harmonic);
            sp.norm = val / 100.0;
            sp.default_norm = kb.def_val / 100.0;
            sp.value_text = std::to_wstring(val) + L"%";
            if (kb.id == KNOB_AMP_DRIVE) {
                sp.sweet_min = prof.sw_d0 / 100.0; sp.sweet_max = prof.sw_d1 / 100.0;
                sp.title_text = is_classa ? L"BIAS" : L"TUBE";
                sp.sub_text = is_classa ? T(L"A級バイアス", L"Class-A") : T(L"艶・ドライブ", L"Warmth");
            } else if (kb.id == KNOB_AMP_IRON) {
                sp.sweet_min = prof.sw_i0 / 100.0; sp.sweet_max = prof.sw_i1 / 100.0;
                sp.title_text = is_classa ? L"BODY" : L"IRON";
                sp.sub_text = is_classa ? T(L"低域密度", L"Density") : T(L"太さ・鉄芯", L"Iron");
            } else {
                sp.sweet_min = prof.sw_h0 / 100.0; sp.sweet_max = prof.sw_h1 / 100.0;
                sp.title_text = L"H2↔H3";
                sp.sub_text = T(L"倍音バランス", L"Harmonics");
            }
            widgets::DrawMiniRotaryKnob(gpu_, ctx, sp);
        }
    }

    std::wstring VolumeTitle() const {
        return (dsp_.dsp_precision >= 106)
            ? T(L"106-bit高精度デジタルボリューム", L"106-bit Precision Digital Volume")
            : T(L"FP64高精度デジタルボリューム", L"FP64 Precision Digital Volume");
    }

    void DrawHomeVolumeCard(ID2D1DeviceContext* ctx, float w, float h) {
        widgets::DrawCardFrame(gpu_, ctx, w, h, VolumeTitle(), L"");
        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - home_volume_reg_.rect.left, wr.top - home_volume_reg_.rect.top,
                               wr.right - home_volume_reg_.rect.left, wr.bottom - home_volume_reg_.rect.top);
        };
        widgets::DrawInfoButton(gpu_, ctx, loc(info_vol_rect_), hover_id_ == 812, pressed_id_ == 812);

        D2D1_POINT_2F lc{ home_dial_center_.x - home_volume_reg_.rect.left, home_dial_center_.y - home_volume_reg_.rect.top };
        widgets::DrawRotaryVolumeDial(gpu_, ctx, lc, home_dial_radius_, prefs_.volume_db, muted_, hover_id_ == 300, dragging_volume_);

        wchar_t vb[48];
        if (muted_) std::swprintf(vb, 48, L"MUTE (%.1f dB)", prefs_.volume_db);
        else std::swprintf(vb, 48, L"%.1f dB", prefs_.volume_db);
        float ry = lc.y + home_dial_radius_ + 10.0f;
        gpu_.DrawTextEllipsis(vb, gpu_.Fonts().mono_big.Get(), D2D1::RectF(10.0f, ry, w - 10.0f, ry + 24.0f),
                              muted_ ? theme::Amber : theme::GoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);
        gpu_.DrawTextEllipsis(T(L"ホイール 0.5dB / Shift 0.1dB / ダブルクリック -3dB", L"Wheel 0.5dB · Shift 0.1dB · DblClick -3dB"),
                              gpu_.Fonts().ui_xs.Get(), D2D1::RectF(8.0f, ry + 24.0f, w - 8.0f, ry + 39.0f),
                              theme::TextMuted, DWRITE_TEXT_ALIGNMENT_CENTER);

        widgets::DrawButton(gpu_, ctx, loc(home_mute_rect_), muted_ ? T(L"ミュート解除", L"Unmute") : T(L"ミュート", L"Mute"),
                            false, hover_id_ == 301, pressed_id_ == 301, !stopping_, muted_);

        // Subtle, understated Loudness Normalization footer section (separated by a thin hairline)
        D2D1_RECT_F nb = loc(home_norm_box_rect_);
        bool norm_on = dsp_.loudness_norm_enabled;
        ctx->DrawLine(D2D1::Point2F(nb.left, nb.top), D2D1::Point2F(nb.right, nb.top),
                      gpu_.Solid(theme::BorderSubtle), 0.9f);

        D2D1_RECT_F tg = loc(home_norm_toggle_rect_);
        gpu_.DrawTextEllipsis(T(L"ラウドネス・ノーマライゼーション", L"Loudness Normalization"),
                              gpu_.Fonts().ui_small.Get(),
                              D2D1::RectF(nb.left, tg.top, tg.left - 6.0f, tg.bottom),
                              norm_on ? theme::TextPrimary : theme::TextMuted);
        widgets::DrawPillToggle(gpu_, ctx, tg, norm_on ? L"ON" : L"OFF", norm_on, hover_id_ == 310, true, theme::Gold);

        // Apple HIG 2-mode segmented pills: Per-Track (Player only) vs Always (Real-Time)
        {
            D2D1_RECT_F m0 = loc(home_norm_mode0_rect_);
            D2D1_RECT_F m1 = loc(home_norm_mode1_rect_);
            widgets::DrawSegmentedContainer(gpu_, ctx, D2D1::RectF(m0.left - 2.5f, m0.top - 2.5f, m1.right + 2.5f, m1.bottom + 2.5f), 8.0f);
            widgets::DrawSegmentedItem(gpu_, ctx, m0, T(L"曲ごと (Playerのみ)", L"Per-Track (Player)"),
                                       norm_on && dsp_.loudness_norm_mode == 0, hover_id_ == 311, true, norm_on && dsp_.loudness_norm_mode == 0);
            widgets::DrawSegmentedItem(gpu_, ctx, m1, T(L"常に調整", L"Always"),
                                       norm_on && dsp_.loudness_norm_mode == 1, hover_id_ == 312, true, norm_on && dsp_.loudness_norm_mode == 1);
        }

        // Minimalist Horizontal LUFS Seekbar (-23 .. -10 LUFS, default -16 LUFS)
        D2D1_RECT_F sr = loc(home_norm_slider_rect_);
        wchar_t lbuf[32];
        std::swprintf(lbuf, 32, L"%.0f LUFS", dsp_.loudness_norm_target_lufs);
        gpu_.DrawTextEllipsis(lbuf, gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(nb.left, sr.top - 17.0f, nb.left + 84.0f, sr.top - 1.0f),
                              norm_on ? theme::TextPrimary : theme::TextMuted);

        std::wstring st_txt;
        D2D1_COLOR_F st_col = theme::TextMuted;
        if (!norm_on) {
            st_txt = T(L"バイパス", L"Bypass");
        } else if (dsp_.loudness_norm_mode == 0 && active_ && !active_player_session_) {
            st_txt = T(L"Player再生時のみ", L"Player Only");
            st_col = theme::TextSecondary;
        } else if (active_ && live_norm_active_) {
            wchar_t gb[48];
            std::swprintf(gb, 48, L"%ls %+.1f dB",
                          (dsp_.loudness_norm_mode == 1 ? T(L"常時", L"Dyn") : T(L"曲ごと", L"Track")).c_str(),
                          live_norm_gain_db_);
            st_txt = gb;
            st_col = theme::TextSecondary;
        } else {
            st_txt = (dsp_.loudness_norm_mode == 0) ? T(L"待機中", L"Standby") : T(L"待機中 (常時)", L"Standby");
        }
        gpu_.DrawTextEllipsis(st_txt, gpu_.Fonts().ui_xs.Get(),
                              D2D1::RectF(nb.left + 86.0f, sr.top - 17.0f, nb.right, sr.top - 1.0f),
                              st_col, DWRITE_TEXT_ALIGNMENT_TRAILING);

        // Draw quiet horizontal rail + soft fill + circular thumb
        float scy = (sr.top + sr.bottom) * 0.5f;
        float rail_h = 3.5f;
        float frac = static_cast<float>(std::clamp((dsp_.loudness_norm_target_lufs - (-23.0)) / 13.0, 0.0, 1.0));
        float fill_x = sr.left + frac * theme::RectW(sr);
        D2D1_RECT_F rail = D2D1::RectF(sr.left, scy - rail_h * 0.5f, sr.right, scy + rail_h * 0.5f);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(rail, 2.0f, 2.0f),
                                  gpu_.Solid(theme::IsLightMode() ? Rgba(196, 210, 228, 0.72f) : Rgba(42, 50, 66)));
        if (fill_x > sr.left + 1.0f) {
            D2D1_COLOR_F fc = norm_on
                ? D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, 0.80f)
                : theme::BorderControl;
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sr.left, rail.top, fill_x, rail.bottom), 2.0f, 2.0f),
                                      gpu_.Solid(fc));
        }
        bool sh = (hover_id_ == 313 || dragging_norm_lufs_);
        float tr = sh ? 6.2f : 5.0f;
        D2D1_COLOR_F th_fill = norm_on
            ? (sh ? theme::GoldBright : theme::Gold)
            : theme::BorderControl;
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fill_x, scy), tr, tr), gpu_.Solid(th_fill));
        ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(fill_x, scy), tr, tr),
                         gpu_.Solid(theme::IsLightMode() ? Rgba(255, 255, 255, 0.90f) : Rgba(15, 20, 30)), 1.2f);

        // Subtle -23 / -16 / -10 tick labels right below the slider
        float tick_y = sr.bottom + 1.0f;
        gpu_.DrawTextEllipsis(L"-23", gpu_.Fonts().ui_xs.Get(),
                              D2D1::RectF(sr.left, tick_y, sr.left + 32.0f, tick_y + 13.0f), theme::TextMuted);
        float x16 = sr.left + static_cast<float>(((-16.0) - (-23.0)) / 13.0) * theme::RectW(sr);
        gpu_.DrawTextEllipsis(L"-16", gpu_.Fonts().ui_xs.Get(),
                              D2D1::RectF(x16 - 16.0f, tick_y, x16 + 16.0f, tick_y + 13.0f),
                              theme::TextMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        gpu_.DrawTextEllipsis(L"-10", gpu_.Fonts().ui_xs.Get(),
                              D2D1::RectF(sr.right - 32.0f, tick_y, sr.right, tick_y + 13.0f),
                              theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    // =========================================================================
    // View 2: PEQ / DSP (Strict Single-Accent Pro Console: Neutral Monochrome + Gold Active)
    // =========================================================================
    void DrawDspSpatialCard(ID2D1DeviceContext* ctx, float w, float h) {
        bool sp_on = dsp_.HasActiveSpatial();
        widgets::DrawCardFrame(gpu_, ctx, w, h, L"");

        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - dsp_spatial_reg_.rect.left, wr.top - dsp_spatial_reg_.rect.top,
                               wr.right - dsp_spatial_reg_.rect.left, wr.bottom - dsp_spatial_reg_.rect.top);
        };

        D2D1_RECT_F sp_pw = loc(sp_power_rect_);
        D2D1_RECT_F sp_or = loc(sp_order_rect_);
        widgets::DrawPillToggle(gpu_, ctx, sp_pw, sp_on ? L"ON" : L"OFF", sp_on, hover_id_ == 600, true, theme::Gold);
        gpu_.DrawTextEllipsis(L"Spatial Audio", gpu_.Fonts().card_title.Get(),
                              D2D1::RectF(sp_pw.right + 10.0f, sp_pw.top, sp_or.left - 6.0f, sp_pw.bottom), theme::TextPrimary);
        widgets::DrawButton(gpu_, ctx, sp_or,
                            dsp_.spatial_before_peq ? T(L"空間→PEQ", L"Sp→PEQ") : T(L"PEQ→空間", L"PEQ→Sp"),
                            false, hover_id_ == 601, pressed_id_ == 601, true, false);

        for (const auto& t : combos_) {
            if (t.id == CMB_SPATIAL_PRESET || t.id == CMB_SPATIAL_HRTF) {
                widgets::DrawComboBox(gpu_, ctx, loc(t.rect), ComboCaption(t.id), ComboCurrentLabel(t.id),
                                      hover_id_ == 200 + t.id, popup_.open && popup_.target_id == t.id, t.enabled);
            }
        }

        float desc_y = loc(sp_stage_rect_).top - 18.0f;
        gpu_.DrawTextEllipsis(SpatialPresetDesc(), gpu_.Fonts().ui_xs.Get(),
                              D2D1::RectF(14.0f, desc_y, w - 14.0f, desc_y + 16.0f),
                              sp_on ? theme::TextSecondary : theme::TextMuted);

        peqdsp::DrawSpatialStageOled(gpu_, ctx, loc(sp_stage_rect_), dsp_, hover_id_ == 602, prefs_.japanese);

        widgets::DrawButton(gpu_, ctx, loc(sp_brir_browse_rect_), L"BRIR…", false, hover_id_ == 603, pressed_id_ == 603, true);
        widgets::DrawButton(gpu_, ctx, loc(sp_brir_clear_rect_), L"×", false, hover_id_ == 604, pressed_id_ == 604, !dsp_.spatial_brir_path.empty());

        bool has_ext = (dsp_.spatial_hrtf == "external" && !dsp_.spatial_brir_path.empty());
        for (const auto& kb : knobs_) {
            if (kb.id < KNOB_SP_ANGLE || kb.id > KNOB_SP_MIX) continue;
            widgets::MiniKnobSpec sp;
            sp.center = D2D1::Point2F(kb.center.x - dsp_spatial_reg_.rect.left, kb.center.y - dsp_spatial_reg_.rect.top);
            sp.radius = kb.radius;
            sp.enabled = kb.enabled;
            sp.hovered = (hover_knob_id_ == kb.id);
            sp.dragging = (drag_knob_id_ == kb.id);
            sp.highlight_accent = false;
            double v = GetKnobValue(kb.id);
            sp.norm = (v - kb.min_val) / std::max(1e-6, kb.max_val - kb.min_val);
            sp.active = sp_on && kb.enabled;
            wchar_t vb[24];
            if (kb.id == KNOB_SP_ANGLE) {
                std::swprintf(vb, 24, L"±%.0f°", v); sp.title_text = T(L"スピーカー角", L"Angle");
            } else if (kb.id == KNOB_SP_ROOM) {
                std::swprintf(vb, 24, L"%.0f%%", v); sp.title_text = T(L"部屋の響き", L"Room"); sp.active = sp_on && !has_ext && v > 0.5;
            } else if (kb.id == KNOB_SP_PINNA) {
                int iv = static_cast<int>(std::round(v));
                std::swprintf(vb, 24, iv == 0 ? L"0" : L"%+d", iv); sp.bipolar = true; sp.title_text = T(L"耳介フィット", L"Pinna");
            } else if (kb.id == KNOB_SP_AMB) {
                std::swprintf(vb, 24, L"%.0f%%", v); sp.title_text = T(L"360° 空間", L"360° Amb");
            } else if (kb.id == KNOB_SP_DEPTH) {
                std::swprintf(vb, 24, L"%.0f%%", v); sp.title_text = T(L"奥行・距離", L"Depth");
            } else {
                std::swprintf(vb, 24, L"%.0f%%", v); sp.title_text = T(L"空間ミックス", L"Mix");
            }
            sp.value_text = vb;
            widgets::DrawMiniRotaryKnob(gpu_, ctx, sp);
        }
    }

    void DrawDspPeqCard(ID2D1DeviceContext* ctx, float w, float h) {
        widgets::DrawCardFrame(gpu_, ctx, w, h, L"");

        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - dsp_peq_reg_.rect.left, wr.top - dsp_peq_reg_.rect.top,
                               wr.right - dsp_peq_reg_.rect.left, wr.bottom - dsp_peq_reg_.rect.top);
        };

        D2D1_RECT_F pq_pw = loc(peq_power_rect_);
        widgets::DrawPillToggle(gpu_, ctx, pq_pw, dsp_.peq_enabled ? L"ON" : L"OFF",
                                dsp_.peq_enabled, hover_id_ == 610, true, theme::Gold);
        gpu_.DrawTextEllipsis(L"Parametric EQ", gpu_.Fonts().card_title.Get(),
                              D2D1::RectF(pq_pw.right + 10.0f, pq_pw.top, 260.0f, pq_pw.bottom), theme::TextPrimary);

        for (const auto& t : combos_) {
            if (t.id == CMB_PEQ_SLOT) {
                D2D1_RECT_F cr = loc(t.rect);
                D2D1_RECT_F box = D2D1::RectF(cr.left, pq_pw.top, cr.right, pq_pw.bottom);
                widgets::DrawButton(gpu_, ctx, box, ComboCurrentLabel(CMB_PEQ_SLOT) + L"  ▾",
                                    false, hover_id_ == 200 + CMB_PEQ_SLOT, popup_.open && popup_.target_id == CMB_PEQ_SLOT, true);
            }
        }

        widgets::DrawButton(gpu_, ctx, loc(peq_rename_rect_), T(L"名称変更", L"Rename"), false, hover_id_ == 617, pressed_id_ == 617, true);
        widgets::DrawButton(gpu_, ctx, loc(peq_import_rect_), T(L"読込", L"Import"), false, hover_id_ == 611, pressed_id_ == 611, true);
        widgets::DrawButton(gpu_, ctx, loc(peq_export_rect_), T(L"保存", L"Export"), false, hover_id_ == 612, pressed_id_ == 612, true);
        widgets::DrawButton(gpu_, ctx, loc(peq_reset_rect_),  T(L"初期化", L"Reset"), false, hover_id_ == 613, pressed_id_ == 613, true);

        peqdsp::DrawPeqGraphOled(gpu_, ctx, loc(peq_graph_rect_), dsp_, selected_peq_band_, hover_peq_node_, dragging_peq_node_);

        float mt = loc(peq_graph_rect_).bottom + 10.0f;
        gpu_.DrawTextEllipsis(L"PREAMP", gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(12.0f, mt, 100.0f, mt + 18.0f), theme::TextMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        widgets::DrawButton(gpu_, ctx, loc(peq_auto_preamp_rect_), L"Auto", false, hover_id_ == 614, pressed_id_ == 614, true);
        {
            D2D1_RECT_F b1 = loc(peq_bank1_rect_);
            D2D1_RECT_F b2 = loc(peq_bank2_rect_);
            widgets::DrawSegmentedContainer(gpu_, ctx, D2D1::RectF(b1.left - 2.5f, b1.top - 2.5f, b2.right + 2.5f, b2.bottom + 2.5f), 9.0f);
            widgets::DrawSegmentedItem(gpu_, ctx, b1, L"1-6",  peq_bank_ == 0, hover_id_ == 615, true, false);
            widgets::DrawSegmentedItem(gpu_, ctx, b2, L"7-12", peq_bank_ == 1, hover_id_ == 616, true, false);
            ctx->DrawLine(D2D1::Point2F(b2.right + 10.0f, mt + 2.0f), D2D1::Point2F(b2.right + 10.0f, h - 12.0f),
                          gpu_.Solid(theme::BorderHairline), 1.0f);
        }

        float rlbl_r = loc(peq_band_en_rect_[0]).left - 6.0f;
        for (const auto& kb : knobs_) {
            if (kb.id == KNOB_PEQ_GAIN_BASE || kb.id == KNOB_PEQ_FREQ_BASE || kb.id == KNOB_PEQ_Q_BASE) {
                float ly = kb.center.y - dsp_peq_reg_.rect.top;
                const wchar_t* rlbl = (kb.id == KNOB_PEQ_GAIN_BASE) ? L"GAIN" : (kb.id == KNOB_PEQ_FREQ_BASE ? L"FREQ" : L"Q");
                gpu_.DrawTextEllipsis(rlbl, gpu_.Fonts().mono_small.Get(),
                                      D2D1::RectF(rlbl_r - 36.0f, ly - 8.0f, rlbl_r, ly + 8.0f),
                                      theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
        }

        const auto& slot = dsp_.ActiveSlot();
        for (int c = 0; c < 6; ++c) {
            int bidx = peq_bank_ * 6 + c;
            const auto& bd = slot.bands[static_cast<size_t>(bidx)];
            widgets::DrawPillToggle(gpu_, ctx, loc(peq_band_en_rect_[c]), L"B" + std::to_wstring(bidx + 1),
                                    bd.enabled, hover_id_ == 620 + c, true, theme::Gold, true);
            D2D1_RECT_F tr = loc(peq_band_type_rect_[c]);
            bool t_hov = (hover_id_ == 630 + c);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(tr, 6.0f, 6.0f),
                                      gpu_.Solid(t_hov ? theme::BgControl : theme::BgSubCard));
            gpu_.DrawTextEllipsis(theme::Utf8ToWide(bd.type) + L" ▾", gpu_.Fonts().ui_xs.Get(), tr,
                                  bd.enabled ? theme::TextSecondary : theme::TextDisabled,
                                  DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }

        for (const auto& kb : knobs_) {
            if (kb.id != KNOB_PEQ_PREAMP && (kb.id < KNOB_PEQ_GAIN_BASE || kb.id >= KNOB_STAGE_XFEED)) continue;
            widgets::MiniKnobSpec sp;
            sp.center = D2D1::Point2F(kb.center.x - dsp_peq_reg_.rect.left, kb.center.y - dsp_peq_reg_.rect.top);
            sp.radius = kb.radius;
            sp.enabled = kb.enabled;
            sp.hovered = (hover_knob_id_ == kb.id);
            sp.dragging = (drag_knob_id_ == kb.id);
            double v = GetKnobValue(kb.id);
            if (kb.log_scale) {
                sp.norm = std::log(std::clamp(v, kb.min_val, kb.max_val) / kb.min_val) / std::log(kb.max_val / kb.min_val);
            } else {
                sp.norm = (v - kb.min_val) / std::max(1e-6, kb.max_val - kb.min_val);
            }

            if (kb.id == KNOB_PEQ_PREAMP) {
                sp.bipolar = true; sp.active = dsp_.peq_enabled;
                sp.highlight_accent = (std::fabs(v) > 0.05);
                sp.value_text = FormatSignedDb(v) + L" dB";
            } else if (kb.id >= KNOB_PEQ_GAIN_BASE && kb.id < KNOB_PEQ_GAIN_BASE + 6) {
                int bidx = peq_bank_ * 6 + (kb.id - KNOB_PEQ_GAIN_BASE);
                bool band_on = slot.bands[static_cast<size_t>(bidx)].enabled;
                sp.bipolar = true;
                sp.active = dsp_.peq_enabled && band_on && kb.enabled;
                sp.highlight_accent = (sp.active && (std::fabs(v) > 0.05 || bidx == selected_peq_band_));
                sp.value_text = kb.enabled ? FormatSignedDb(v) : L"--";
            } else if (kb.id >= KNOB_PEQ_FREQ_BASE && kb.id < KNOB_PEQ_FREQ_BASE + 6) {
                int bidx = peq_bank_ * 6 + (kb.id - KNOB_PEQ_FREQ_BASE);
                sp.active = dsp_.peq_enabled && slot.bands[static_cast<size_t>(bidx)].enabled;
                sp.highlight_accent = false;
                sp.value_text = FormatFreqShort(v);
            } else {
                int bidx = peq_bank_ * 6 + (kb.id - KNOB_PEQ_Q_BASE);
                sp.active = dsp_.peq_enabled && slot.bands[static_cast<size_t>(bidx)].enabled;
                sp.highlight_accent = false;
                sp.value_text = L"Q" + FormatQShort(v);
            }
            if (hover_peq_val_id_ == kb.id && kb.enabled) {
                D2D1_RECT_F vr = loc(PeqKnobValueRect(kb));
                ctx->FillRoundedRectangle(D2D1::RoundedRect(vr, 4.0f, 4.0f), gpu_.Solid(theme::GoldDarkBg));
                sp.hovered = true;
            }
            widgets::DrawMiniRotaryKnob(gpu_, ctx, sp);
        }
    }

    void DrawDspStageCard(ID2D1DeviceContext* ctx, float w, float h) {
        widgets::DrawCardFrame(gpu_, ctx, w, h, T(L"ステージ ＆ 位相", L"Stage & Polarity"), L"XFEED · BAL · NOS");
        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - dsp_stage_reg_.rect.left, wr.top - dsp_stage_reg_.rect.top,
                               wr.right - dsp_stage_reg_.rect.left, wr.bottom - dsp_stage_reg_.rect.top);
        };
        for (const auto& kb : knobs_) {
            if (kb.id != KNOB_STAGE_XFEED && kb.id != KNOB_STAGE_BAL) continue;
            widgets::MiniKnobSpec sp;
            sp.center = D2D1::Point2F(kb.center.x - dsp_stage_reg_.rect.left, kb.center.y - dsp_stage_reg_.rect.top);
            sp.radius = kb.radius;
            sp.enabled = kb.enabled;
            sp.hovered = (hover_knob_id_ == kb.id);
            sp.dragging = (drag_knob_id_ == kb.id);
            sp.highlight_accent = false;
            double v = GetKnobValue(kb.id);
            sp.norm = (v - kb.min_val) / (kb.max_val - kb.min_val);
            if (kb.id == KNOB_STAGE_XFEED) {
                sp.active = kb.enabled && dsp_.crossfeed_level > 0;
                sp.value_text = dsp_.HasActiveSpatial() ? L"SP ON" : (dsp_.crossfeed_level == 0 ? L"OFF" : std::to_wstring(dsp_.crossfeed_level));
                sp.title_text = T(L"クロスフィード", L"Crossfeed");
            } else {
                sp.bipolar = true;
                sp.active = std::fabs(v) > 0.05;
                if (std::fabs(v) < 0.05) sp.value_text = L"Center";
                else {
                    wchar_t b[24]; std::swprintf(b, 24, L"%ls%.1f", v < 0 ? L"L" : L"R", std::fabs(v));
                    sp.value_text = b;
                }
                sp.title_text = T(L"L/R バランス", L"L/R Balance");
            }
            widgets::DrawMiniRotaryKnob(gpu_, ctx, sp);
        }

        widgets::DrawPillToggle(gpu_, ctx, loc(stage_xfmode_rect_),
                                dsp_.crossfeed_mode == 1 ? T(L"ITD付き高度", L"ITD Adv") : T(L"BS2B標準", L"BS2B Std"),
                                dsp_.crossfeed_mode == 1, hover_id_ == 640, !dsp_.HasActiveSpatial(), theme::Gold, false);
        widgets::DrawPillToggle(gpu_, ctx, loc(stage_polarity_rect_),
                                dsp_.invert_polarity ? T(L"極性反転 180°", L"Invert 180°") : T(L"正相 (Normal)", L"Normal Phase"),
                                dsp_.invert_polarity, hover_id_ == 641, true, theme::Gold);
        widgets::DrawPillToggle(gpu_, ctx, loc(stage_nos_rect_),
                                T(L"NOS補償", L"NOS Sinc"),
                                dsp_.nos_sinc_comp, hover_id_ == 642, true, theme::Gold);
    }

    void DrawDspLoudnessCard(ID2D1DeviceContext* ctx, float w, float h) {
        double fac = dsp_.ComputeLoudnessFactor(prefs_.volume_db);
        wchar_t sub[48];
        if (!dsp_.loudness_enabled) std::swprintf(sub, 48, L"ISO 226");
        else if (fac <= 0.001) std::swprintf(sub, 48, L"Bypass (Vol ≥ Ref)");
        else std::swprintf(sub, 48, L"+%.1f / +%.1f dB", dsp_.loudness_bass_db * fac, dsp_.loudness_treble_db * fac);
        widgets::DrawCardFrame(gpu_, ctx, w, h, T(L"ISO 226 ラウドネス", L"ISO 226 Loudness"), L"");

        D2D1_RECT_F pr = D2D1::RectF(loud_power_rect_.left - dsp_loud_reg_.rect.left, loud_power_rect_.top - dsp_loud_reg_.rect.top,
                                     loud_power_rect_.right - dsp_loud_reg_.rect.left, loud_power_rect_.bottom - dsp_loud_reg_.rect.top);
        gpu_.DrawTextEllipsis(sub, gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(14.0f, 10.0f, pr.left - 10.0f, 36.0f),
                              (dsp_.loudness_enabled && fac > 0.01) ? theme::GoldBright : theme::TextMuted,
                              DWRITE_TEXT_ALIGNMENT_TRAILING);
        widgets::DrawPillToggle(gpu_, ctx, pr, dsp_.loudness_enabled ? L"ON" : L"OFF", dsp_.loudness_enabled, hover_id_ == 643, true, theme::Gold);

        for (const auto& kb : knobs_) {
            if (kb.id < KNOB_LOUD_BASS || kb.id > KNOB_LOUD_REF) continue;
            widgets::MiniKnobSpec sp;
            sp.center = D2D1::Point2F(kb.center.x - dsp_loud_reg_.rect.left, kb.center.y - dsp_loud_reg_.rect.top);
            sp.radius = kb.radius;
            sp.enabled = true;
            sp.active = dsp_.loudness_enabled;
            sp.hovered = (hover_knob_id_ == kb.id);
            sp.dragging = (drag_knob_id_ == kb.id);
            sp.highlight_accent = false;
            double v = GetKnobValue(kb.id);
            sp.norm = (v - kb.min_val) / (kb.max_val - kb.min_val);
            wchar_t vb[24];
            if (kb.id == KNOB_LOUD_BASS) {
                std::swprintf(vb, 24, L"+%.1f", v); sp.title_text = T(L"低域 (95Hz)", L"Bass");
            } else if (kb.id == KNOB_LOUD_TREBLE) {
                std::swprintf(vb, 24, L"+%.1f", v); sp.title_text = T(L"高域 (9.5k)", L"Treble");
            } else {
                std::swprintf(vb, 24, L"%.0f dB", v); sp.title_text = L"Vol-Ref";
            }
            sp.value_text = vb;
            widgets::DrawMiniRotaryKnob(gpu_, ctx, sp);
        }
    }

    void DrawDspConvCard(ID2D1DeviceContext* ctx, float w, float h) {
        widgets::DrawCardFrame(gpu_, ctx, w, h, T(L"64-bit コンボリューション", L"64-bit Convolution"), L"");
        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - dsp_conv_reg_.rect.left, wr.top - dsp_conv_reg_.rect.top,
                               wr.right - dsp_conv_reg_.rect.left, wr.bottom - dsp_conv_reg_.rect.top);
        };
        widgets::DrawPillToggle(gpu_, ctx, loc(conv_power_rect_), dsp_.conv_enabled ? L"ON" : L"OFF",
                                dsp_.conv_enabled, hover_id_ == 644, true, theme::Gold);

        std::wstring fname = dsp_.conv_path.empty()
            ? T(L"インパルス応答 (.wav) 未選択", L"No impulse response (.wav)")
            : std::filesystem::path(theme::Utf8ToWide(dsp_.conv_path)).filename().wstring();
        float conv_k_left = w - 110.0f;
        for (const auto& kb : knobs_) {
            if (kb.id == KNOB_CONV_GAIN) { conv_k_left = (kb.center.x - dsp_conv_reg_.rect.left) - kb.radius - 16.0f; break; }
        }
        D2D1_RECT_F fb = D2D1::RectF(16.0f, 52.0f, std::max(120.0f, conv_k_left), 86.0f);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(fb, 8.0f, 8.0f), gpu_.Solid(theme::BgSubCard));
        gpu_.DrawTextEllipsis(fname, gpu_.Fonts().ui_small.Get(), theme::PadRect(fb, 10.0f, 0, 10.0f, 0),
                              dsp_.conv_path.empty() ? theme::TextMuted : theme::TextPrimary);

        widgets::DrawButton(gpu_, ctx, loc(conv_browse_rect_), T(L"WAV選択…", L"Browse…"), false, hover_id_ == 645, pressed_id_ == 645, true);
        widgets::DrawButton(gpu_, ctx, loc(conv_clear_rect_),  T(L"解除", L"Clear"), false, hover_id_ == 646, pressed_id_ == 646, !dsp_.conv_path.empty());

        for (const auto& kb : knobs_) {
            if (kb.id != KNOB_CONV_GAIN) continue;
            widgets::MiniKnobSpec sp;
            sp.center = D2D1::Point2F(kb.center.x - dsp_conv_reg_.rect.left, kb.center.y - dsp_conv_reg_.rect.top);
            sp.radius = kb.radius;
            sp.bipolar = true; sp.enabled = true; sp.active = dsp_.conv_enabled && !dsp_.conv_path.empty();
            sp.hovered = (hover_knob_id_ == kb.id); sp.dragging = (drag_knob_id_ == kb.id);
            sp.highlight_accent = false;
            sp.norm = (dsp_.conv_gain_db - kb.min_val) / (kb.max_val - kb.min_val);
            sp.value_text = FormatSignedDb(dsp_.conv_gain_db) + L" dB";
            sp.title_text = T(L"ゲイン", L"Gain");
            widgets::DrawMiniRotaryKnob(gpu_, ctx, sp);
        }
    }

    // =========================================================================
    // View 3: PLAYER (Folders/Playlists Left Sidebar + Deck + Albums/Tracks/Artists)
    // =========================================================================
    void DrawPlayerSideCard(ID2D1DeviceContext* ctx, float w, float h) {
        widgets::DrawCardFrame(gpu_, ctx, w, h, L"");
        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - player_side_reg_.rect.left, wr.top - player_side_reg_.rect.top,
                               wr.right - player_side_reg_.rect.left, wr.bottom - player_side_reg_.rect.top);
        };

        widgets::DrawButton(gpu_, ctx, loc(pl_tab_folders_rect_), T(L"フォルダ", L"Folders"),
                            false, hover_id_ == 430, pressed_id_ == 430, true, lib_.left_tab == 0);
        widgets::DrawButton(gpu_, ctx, loc(pl_tab_playlists_rect_), T(L"プレイリスト", L"Playlists"),
                            false, hover_id_ == 431, pressed_id_ == 431, true, lib_.left_tab == 1);

        D2D1_RECT_F list = loc(pl_side_list_rect_);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(list, 7.0f, 7.0f), gpu_.Solid(theme::BgList));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(list, 7.0f, 7.0f), gpu_.Solid(theme::BorderList), 1.0f);

        ctx->PushAxisAlignedClip(theme::PadRect(list, 4.0f), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (lib_.left_tab == 0) {
            if (folder_tree_.empty()) {
                gpu_.DrawTextWrapped(T(L"下の「+ フォルダ」から音楽フォルダを登録してください", L"Click '+ Folder' to add a music folder"),
                                     gpu_.Fonts().ui_small.Get(), theme::PadRect(list, 10.0f), theme::TextMuted,
                                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            } else {
                constexpr float row_h = 28.0f;
                float view_h = std::max(1.0f, theme::RectH(list) - 10.0f);
                float max_s = std::max(0.0f, static_cast<float>(folder_tree_.size()) * row_h - view_h);
                folder_tree_scroll_y_ = std::clamp(folder_tree_scroll_y_, 0.0f, max_s);
                int first = std::max(0, static_cast<int>(std::floor(folder_tree_scroll_y_ / row_h)));
                int last = std::min(static_cast<int>(folder_tree_.size()) - 1,
                                    static_cast<int>(std::ceil((folder_tree_scroll_y_ + view_h) / row_h)));
                float right_e = list.right - (max_s > 1.0f ? 12.0f : 6.0f);

                for (int i = first; i <= last; ++i) {
                    const auto& nd = folder_tree_[static_cast<size_t>(i)];
                    float y = list.top + 5.0f + i * row_h - folder_tree_scroll_y_;
                    D2D1_RECT_F rr = D2D1::RectF(list.left + 5.0f, y + 1.0f, right_e, y + row_h - 1.0f);
                    bool sel = (!selected_folder_path_.empty() && nd.path == selected_folder_path_);
                    if (sel) {
                        ctx->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), gpu_.Solid(theme::GoldDarkBg));
                        ctx->FillRectangle(D2D1::RectF(rr.left + 1.5f, rr.top + 4.0f, rr.left + 4.0f, rr.bottom - 4.0f), gpu_.Solid(theme::Gold));
                    } else if (hover_side_idx_ == i) {
                        ctx->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), gpu_.Solid(theme::BgControl));
                    }

                    float indent = 8.0f + std::min(nd.depth, 6) * 14.0f;
                    // Subtle vertical tree hierarchy guide
                    if (nd.depth > 0) {
                        float gx = rr.left + indent - 8.0f;
                        ctx->DrawLine(D2D1::Point2F(gx, y), D2D1::Point2F(gx, y + row_h), gpu_.Solid(Rgba(52, 66, 90, 0.55f)), 1.0f);
                        ctx->DrawLine(D2D1::Point2F(gx, y + row_h * 0.5f), D2D1::Point2F(gx + 6.0f, y + row_h * 0.5f), gpu_.Solid(Rgba(52, 66, 90, 0.55f)), 1.0f);
                    }

                    // Disclosure chevron (▸ / ▾) if folder has subdirectories
                    float chev_x = rr.left + indent;
                    float cy = (rr.top + rr.bottom) * 0.5f;
                    if (nd.has_children) {
                        auto* cb = gpu_.Solid(sel ? theme::GoldBright : theme::TextSecondary);
                        if (nd.expanded) {
                            ctx->DrawLine(D2D1::Point2F(chev_x + 1.0f, cy - 2.0f), D2D1::Point2F(chev_x + 5.0f, cy + 2.5f), cb, 1.5f);
                            ctx->DrawLine(D2D1::Point2F(chev_x + 5.0f, cy + 2.5f), D2D1::Point2F(chev_x + 9.0f, cy - 2.0f), cb, 1.5f);
                        } else {
                            ctx->DrawLine(D2D1::Point2F(chev_x + 3.0f, cy - 4.0f), D2D1::Point2F(chev_x + 7.5f, cy), cb, 1.5f);
                            ctx->DrawLine(D2D1::Point2F(chev_x + 7.5f, cy), D2D1::Point2F(chev_x + 3.0f, cy + 4.0f), cb, 1.5f);
                        }
                    }

                    // Mini folder icon
                    float fx = chev_x + 14.0f;
                    D2D1_COLOR_F fcol = sel ? theme::Gold : theme::TextMuted;
                    ctx->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(fx, cy - 4.5f, fx + 11.0f, cy + 4.5f), 1.5f, 1.5f), gpu_.Solid(fcol), 1.1f);
                    ctx->DrawLine(D2D1::Point2F(fx + 1.0f, cy - 5.5f), D2D1::Point2F(fx + 5.5f, cy - 5.5f), gpu_.Solid(fcol), 1.2f);

                    gpu_.DrawTextEllipsis(nd.label, sel ? gpu_.Fonts().ui_bold.Get() : gpu_.Fonts().ui_small.Get(),
                                          D2D1::RectF(fx + 15.0f, rr.top, rr.right - 4.0f, rr.bottom),
                                          sel ? theme::GoldBright : theme::TextPrimary);
                }

                if (max_s > 1.0f) {
                    float bar_h = std::max(24.0f, view_h * (view_h / std::max(1.0f, static_cast<float>(folder_tree_.size()) * row_h)));
                    float bar_y = list.top + 5.0f + (folder_tree_scroll_y_ / max_s) * (view_h - bar_h);
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(list.right - 8.0f, bar_y, list.right - 3.0f, bar_y + bar_h), 2.5f, 2.5f),
                                              gpu_.Solid(theme::BorderControl));
                }
            }
        } else {
            // Playlists sidebar (index 0 = permanent Favorites with heart icon, followed by custom playlists)
            constexpr float row_h = 34.0f;
            float view_h = std::max(1.0f, theme::RectH(list) - 10.0f);
            float max_s = std::max(0.0f, static_cast<float>(lib_.playlists.size()) * row_h - view_h);
            playlist_scroll_y_ = std::clamp(playlist_scroll_y_, 0.0f, max_s);
            for (size_t i = 0; i < lib_.playlists.size(); ++i) {
                float y = list.top + 6.0f + static_cast<float>(i) * row_h - playlist_scroll_y_;
                if (y + row_h < list.top || y > list.bottom) continue;
                D2D1_RECT_F rr = D2D1::RectF(list.left + 6.0f, y, list.right - 6.0f, y + 30.0f);
                bool sel = (static_cast<int>(i) == selected_playlist_idx_);
                bool is_fav = (i == 0 || lib_.playlists[i].is_favorites);
                if (sel) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), gpu_.Solid(theme::GoldDarkBg));
                    ctx->FillRectangle(D2D1::RectF(rr.left + 1.5f, rr.top + 4.0f, rr.left + 4.0f, rr.bottom - 4.0f), gpu_.Solid(theme::Gold));
                } else if (hover_side_idx_ == static_cast<int>(i)) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), gpu_.Solid(theme::BgControl));
                }
                float cy = (rr.top + rr.bottom) * 0.5f;
                if (is_fav) {
                    widgets::DrawHeartIcon(gpu_, ctx, D2D1::Point2F(rr.left + 15.0f, cy), 5.5f, true, false, false);
                } else {
                    auto* br = gpu_.Solid(sel ? theme::Gold : theme::TextMuted);
                    ctx->DrawLine(D2D1::Point2F(rr.left + 10.0f, cy - 3.5f), D2D1::Point2F(rr.left + 20.0f, cy - 3.5f), br, 1.3f);
                    ctx->DrawLine(D2D1::Point2F(rr.left + 10.0f, cy),        D2D1::Point2F(rr.left + 20.0f, cy),        br, 1.3f);
                    ctx->DrawLine(D2D1::Point2F(rr.left + 10.0f, cy + 3.5f), D2D1::Point2F(rr.left + 17.0f, cy + 3.5f), br, 1.3f);
                }
                std::wstring disp = is_fav ? T(L"お気に入り", L"Favorites") : lib_.playlists[i].name;
                std::wstring lbl = disp + L" (" + std::to_wstring(lib_.playlists[i].tracks.size()) + L")";
                gpu_.DrawTextEllipsis(lbl, sel ? gpu_.Fonts().ui_bold.Get() : gpu_.Fonts().ui_small.Get(),
                                      D2D1::RectF(rr.left + 26.0f, rr.top, rr.right - 6.0f, rr.bottom),
                                      sel ? theme::GoldBright : theme::TextPrimary);
            }
        }
        ctx->PopAxisAlignedClip();

        if (lib_.left_tab == 0) {
            widgets::DrawButton(gpu_, ctx, loc(pl_side_add_rect_), T(L"+ フォルダ", L"+ Folder"),
                                false, hover_id_ == 432, pressed_id_ == 432, true);
            widgets::DrawButton(gpu_, ctx, loc(pl_side_del_rect_), T(L"削除", L"Remove"),
                                false, hover_id_ == 433, pressed_id_ == 433, !selected_folder_path_.empty());
        } else {
            bool is_custom = (selected_playlist_idx_ >= 1 && selected_playlist_idx_ < static_cast<int>(lib_.playlists.size()));
            bool can_up = is_custom && (selected_playlist_idx_ > 1);
            bool can_dn = is_custom && (selected_playlist_idx_ + 1 < static_cast<int>(lib_.playlists.size()));
            widgets::DrawButton(gpu_, ctx, loc(pl_pl_new_rect_), T(L"+ 新規", L"+ New"),
                                false, hover_id_ == 450, pressed_id_ == 450, true);
            widgets::DrawButton(gpu_, ctx, loc(pl_pl_ren_rect_), T(L"名前変更", L"Rename"),
                                false, hover_id_ == 451, pressed_id_ == 451, is_custom);
            widgets::DrawButton(gpu_, ctx, loc(pl_pl_del_rect_), T(L"削除", L"Delete"),
                                false, hover_id_ == 452, pressed_id_ == 452, is_custom);
            widgets::DrawButton(gpu_, ctx, loc(pl_pl_up_rect_), L"▲",
                                false, hover_id_ == 453, pressed_id_ == 453, can_up);
            widgets::DrawButton(gpu_, ctx, loc(pl_pl_dn_rect_), L"▼",
                                false, hover_id_ == 454, pressed_id_ == 454, can_dn);
            widgets::DrawButton(gpu_, ctx, loc(pl_side_add_rect_), T(L"M3U読込", L"Load M3U"),
                                false, hover_id_ == 432, pressed_id_ == 432, true);
            widgets::DrawButton(gpu_, ctx, loc(pl_side_del_rect_), T(L"M3U保存", L"Save M3U"),
                                false, hover_id_ == 433, pressed_id_ == 433, selected_playlist_idx_ >= 0);
        }
    }

    void DrawPlayerDeckCard(ID2D1DeviceContext* ctx, float w, float h) {
        widgets::DrawCardFrame(gpu_, ctx, w, h, L"");
        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - player_deck_reg_.rect.left, wr.top - player_deck_reg_.rect.top,
                               wr.right - player_deck_reg_.rect.left, wr.bottom - player_deck_reg_.rect.top);
        };

        bool has_playing = has_now_playing_;
        bool playing_dsd = has_playing && now_playing_track_.IsDsd();
        bool playing_hires = has_playing && now_playing_track_.IsHiRes();
        bool playing_fav = has_playing && IsPathFavorited(now_playing_track_.TrackId());

        D2D1_RECT_F art = loc(player_art_rect_);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(art, 8.0f, 8.0f), gpu_.Solid(theme::BgOled));
        if (current_art_bmp_) {
            ctx->PushAxisAlignedClip(art, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            ctx->DrawBitmap(current_art_bmp_.Get(), art, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            ctx->PopAxisAlignedClip();
        } else {
            D2D1_POINT_2F ac{ (art.left + art.right) * 0.5f, (art.top + art.bottom) * 0.5f };
            float r0 = theme::RectW(art) * 0.32f;
            ctx->DrawEllipse(D2D1::Ellipse(ac, r0, r0), gpu_.Solid(theme::IsLightMode() ? Rgba(184, 198, 220) : Rgba(62, 76, 102)), 1.4f);
            ctx->DrawEllipse(D2D1::Ellipse(ac, r0 * 0.6f, r0 * 0.6f), gpu_.Solid(theme::IsLightMode() ? Rgba(208, 218, 234) : Rgba(44, 55, 76)), 1.0f);
            ctx->FillEllipse(D2D1::Ellipse(ac, r0 * 0.16f, r0 * 0.16f), gpu_.Solid(theme::GoldOnOled));
        }
        if (playing_hires) {
            widgets::DrawQualityBadge(gpu_, ctx, D2D1::RectF(art.left + 7.0f, art.bottom - 24.0f, art.left + 55.0f, art.bottom - 6.0f), playing_dsd);
        }
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(art, 8.0f, 8.0f), gpu_.Solid(theme::BorderControl), 1.0f);

        float cx0 = art.right + 22.0f;
        float cx1 = std::max(cx0 + 180.0f, loc(player_spec_rect_).left - 18.0f);
        std::wstring title = T(L"トラック未選択", L"No Track Selected");
        std::wstring sub = T(L"左のフォルダから曲を選択するか、音声ファイルをドロップしてください",
                             L"Select a folder on the left or drop audio files here");
        std::wstring badge = FormatTargetHeadline();
        if (has_playing) {
            const auto& tr = now_playing_track_;
            title = tr.title;
            sub = tr.artist.empty() ? tr.album : (tr.album.empty() ? tr.artist : (tr.artist + L" — " + tr.album));
            if (sub.empty()) sub = std::filesystem::path(tr.file_path).parent_path().filename().wstring();
            std::wstring fb = tr.FormatBadge(true); // Includes bitrate (~kbps) in Player Now Playing deck!
            if (!fb.empty()) badge = fb + L"  →  " + FormatTargetHeadline();
        }

        // Vertically center the track metadata block cleanly between art.top and seek bar
        D2D1_RECT_F sk = loc(player_seek_rect_);
        float meta_top = art.top + 2.0f;
        float meta_bot = std::max(meta_top + 88.0f, sk.top - 10.0f);
        float meta_block_h = 94.0f;
        float my0 = meta_top + std::max(0.0f, (meta_bot - meta_top - meta_block_h) * 0.46f);

        gpu_.DrawTextEllipsis((dsp_.dsp_precision >= 106) ? L"Aurallis Core Player · 106-bit Direct"
                                                          : L"Aurallis Core Player · FP64 Direct",
                              gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(cx0, my0, cx1, my0 + 17.0f), theme::Gold);
        gpu_.DrawTextEllipsis(title, gpu_.Fonts().display_big.Get(),
                              D2D1::RectF(cx0, my0 + 19.0f, cx1, my0 + 50.0f), theme::TextPrimary);
        gpu_.DrawTextEllipsis(sub, gpu_.Fonts().ui_med.Get(),
                              D2D1::RectF(cx0, my0 + 51.0f, cx1, my0 + 73.0f), theme::TextSecondary);
        float badge_x = cx0;
        if (playing_hires) {
            widgets::DrawQualityBadge(gpu_, ctx, D2D1::RectF(cx0, my0 + 75.0f, cx0 + 46.0f, my0 + 92.0f), playing_dsd);
            badge_x = cx0 + 54.0f;
        }
        gpu_.DrawTextEllipsis(badge, gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(badge_x, my0 + 75.0f, cx1, my0 + 93.0f), theme::IceBlue);

        widgets::DrawSeekBar(gpu_, ctx, sk, player_pos_sec_, player_dur_sec_, hover_id_ == 410, dragging_seek_);
        gpu_.DrawTextEllipsis(TrackInfo::FormatTime(player_pos_sec_), gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(sk.left, sk.bottom + 1.0f, sk.left + 76.0f, sk.bottom + 17.0f), theme::TextSecondary);
        gpu_.DrawTextEllipsis(TrackInfo::FormatTime(player_dur_sec_), gpu_.Fonts().mono_small.Get(),
                              D2D1::RectF(sk.right - 76.0f, sk.bottom + 1.0f, sk.right, sk.bottom + 17.0f),
                              theme::TextSecondary, DWRITE_TEXT_ALIGNMENT_TRAILING);

        bool ext_blk = active_ && !active_player_session_;
        widgets::DrawTransportButton(gpu_, ctx, loc(player_prev_rect_), widgets::TransportIcon::Prev, false, hover_id_ == 401, pressed_id_ == 401, !tracks_.empty() && !ext_blk);
        widgets::DrawTransportButton(gpu_, ctx, loc(player_play_rect_),
                                     (active_player_session_ && player_is_playing_) ? widgets::TransportIcon::Pause : widgets::TransportIcon::Play,
                                     true, hover_id_ == 402, pressed_id_ == 402, !tracks_.empty() && !ext_blk);
        widgets::DrawTransportButton(gpu_, ctx, loc(player_stop_rect_), widgets::TransportIcon::Stop, false, hover_id_ == 403, pressed_id_ == 403, active_player_session_);
        widgets::DrawTransportButton(gpu_, ctx, loc(player_next_rect_), widgets::TransportIcon::Next, false, hover_id_ == 404, pressed_id_ == 404, !tracks_.empty() && !ext_blk);
        widgets::DrawTransportButton(gpu_, ctx, loc(player_shuffle_rect_), widgets::TransportIcon::Shuffle, false, hover_id_ == 405, pressed_id_ == 405, true, shuffle_);
        widgets::DrawTransportButton(gpu_, ctx, loc(player_repeat_rect_),
                                     repeat_mode_ == 2 ? widgets::TransportIcon::RepeatOne : widgets::TransportIcon::Repeat,
                                     false, hover_id_ == 406, pressed_id_ == 406, true, repeat_mode_ != 0);
        // Heart favorite toggle button for currently playing track
        {
            D2D1_RECT_F fr = loc(player_deck_fav_rect_);
            widgets::DrawButton(gpu_, ctx, fr, L"", false, hover_id_ == 407, pressed_id_ == 407, has_playing, playing_fav);
            D2D1_POINT_2F fc{ (fr.left + fr.right) * 0.5f, (fr.top + fr.bottom) * 0.5f };
            widgets::DrawHeartIcon(gpu_, ctx, fc, std::clamp(theme::RectH(fr) * 0.22f, 6.0f, 8.5f),
                                   playing_fav, hover_id_ == 407 && has_playing, false);
        }

        D2D1_POINT_2F dc{ player_dial_center_.x - player_deck_reg_.rect.left, player_dial_center_.y - player_deck_reg_.rect.top };
        float vol_left = loc(player_spec_rect_).right + 10.0f;
        gpu_.DrawTextEllipsis(VolumeTitle(),
                              gpu_.Fonts().ui_xs.Get(), D2D1::RectF(vol_left, 10.0f, w - 10.0f, 26.0f),
                              theme::TextSecondary, DWRITE_TEXT_ALIGNMENT_CENTER);
        widgets::DrawRotaryVolumeDial(gpu_, ctx, dc, player_dial_radius_, prefs_.volume_db, muted_, hover_id_ == 300, dragging_volume_);
        wchar_t vb[32];
        if (muted_) std::swprintf(vb, 32, L"MUTE");
        else std::swprintf(vb, 32, L"%.1f dB", prefs_.volume_db);
        gpu_.DrawTextEllipsis(vb, gpu_.Fonts().mono_reg.Get(),
                              D2D1::RectF(vol_left, dc.y + player_dial_radius_ + 8.0f, w - 10.0f, dc.y + player_dial_radius_ + 28.0f),
                              muted_ ? theme::Amber : theme::GoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);
        widgets::DrawButton(gpu_, ctx, loc(player_mute_rect_), muted_ ? T(L"解除", L"Unmute") : T(L"ミュート", L"Mute"),
                            false, hover_id_ == 301, pressed_id_ == 301, !stopping_, muted_);
    }

    void DrawPlayerListCard(ID2D1DeviceContext* ctx, float w, float h) {
        // In Light Mode, leave canvas transparent so Airy Sky-Mist AurallisBackdrop shines cleanly through!
        if (!theme::IsLightMode()) {
            ctx->FillRectangle(D2D1::RectF(0, 0, w, h), gpu_.Solid(theme::BgChassis));
        }

        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - player_list_reg_.rect.left, wr.top - player_list_reg_.rect.top,
                               wr.right - player_list_reg_.rect.left, wr.bottom - player_list_reg_.rect.top);
        };

        std::wstring count_s = std::to_wstring(albums_.size()) + T(L" アルバム · ", L" albums · ") +
                               std::to_wstring(tracks_.size()) + T(L" 曲", L" tracks");
        if (folder_hit_limit_ && !search_active_) count_s += T(L"（上限・詳細設定で撤廃可）", L" (limit · unlock in Settings)");
        std::wstring base_sub;
        if (search_active_) {
            base_sub = T(L"検索結果: \"", L"Search: \"") + search_query_ + L"\" · " + count_s;
            if (search_all_folders_ && viewing_playlist_idx_ < 0 && lib_.root_folders.size() > 1) {
                base_sub += T(L"（全フォルダ）", L" (All Folders)");
            }
        } else {
            base_sub = folder_label_.empty() ? count_s : (folder_label_ + L" · " + count_s);
        }
        std::wstring sub = scanning_folder_
            ? ((scan_has_cached_preview_ && !tracks_.empty())
                   ? (base_sub + T(L" · 変更を確認中…", L" · Checking for changes…"))
                   : T(L"フォルダをスキャン中…", L"Scanning folder…"))
            : (indexing_search_folders_ && search_active_
                   ? (base_sub + T(L" · 他フォルダをインデックス中…", L" · Indexing other folders…"))
                   : base_sub);
        bool show_toast = !player_toast_text_.empty();
        bool in_detail = (lib_.view_mode == 0 && active_album_detail_ >= 0) || (lib_.view_mode == 2 && !active_artist_detail_.empty());

        float hdr_r = (in_detail ? loc(pl_back_rect_).left : (show_toast && !toast_undo_tracks_.empty() ? loc(pl_undo_rect_).left : loc(pl_view_seg_bg_rect_).left)) - 14.0f;
        gpu_.DrawTextEllipsis(T(L"ライブラリ", L"Library"), gpu_.Fonts().display_hero.Get(),
                              D2D1::RectF(26.0f, 16.0f, std::max(160.0f, hdr_r), 50.0f), theme::TextPrimary);
        gpu_.DrawTextEllipsis(show_toast ? player_toast_text_ : sub, gpu_.Fonts().ui_small.Get(),
                              D2D1::RectF(26.0f, 52.0f, std::max(180.0f, hdr_r), 72.0f),
                              show_toast ? (player_toast_is_error_ ? theme::CoralRed : theme::GoldBright) : theme::TextSecondary);

        if (show_toast && !toast_undo_tracks_.empty() && !in_detail) {
            widgets::DrawButton(gpu_, ctx, loc(pl_undo_rect_), T(L"元に戻す", L"Undo"),
                                false, hover_id_ == 458, pressed_id_ == 458, true, true);
        }
        if (in_detail) {
            // Exact Rule 1 label: "戻る" / "Back" (no arrow!)
            widgets::DrawButton(gpu_, ctx, loc(pl_back_rect_), T(L"戻る", L"Back"), false, hover_id_ == 443, pressed_id_ == 443, true, true);
        }

        widgets::DrawSegmentedContainer(gpu_, ctx, loc(pl_view_seg_bg_rect_), 9.0f);
        widgets::DrawSegmentedItem(gpu_, ctx, loc(pl_view_albums_rect_),  T(L"アルバム", L"Albums"),      lib_.view_mode == 0, hover_id_ == 440, true, false);
        widgets::DrawSegmentedItem(gpu_, ctx, loc(pl_view_tracks_rect_),  T(L"曲", L"Tracks"),            lib_.view_mode == 1, hover_id_ == 441, true, false);
        widgets::DrawSegmentedItem(gpu_, ctx, loc(pl_view_artists_rect_), T(L"アーティスト", L"Artists"), lib_.view_mode == 2, hover_id_ == 442, true, false);

        if (viewing_playlist_idx_ >= 0 && viewing_playlist_idx_ < static_cast<int>(lib_.playlists.size())) {
            bool has_sel = (selected_track_idx_ >= 0 && selected_track_idx_ < static_cast<int>(tracks_.size()));
            bool can_up = has_sel && selected_track_idx_ > 0;
            bool can_dn = has_sel && selected_track_idx_ + 1 < static_cast<int>(tracks_.size());
            widgets::DrawButton(gpu_, ctx, loc(pl_trk_up_rect_), L"▲", false, hover_id_ == 455, pressed_id_ == 455, can_up);
            widgets::DrawButton(gpu_, ctx, loc(pl_trk_dn_rect_), L"▼", false, hover_id_ == 456, pressed_id_ == 456, can_dn);
            widgets::DrawButton(gpu_, ctx, loc(pl_trk_rm_rect_), T(L"曲削除", L"Remove"), false, hover_id_ == 457, pressed_id_ == 457, has_sel);
        }
        if (lib_.view_mode == 0 && active_album_detail_ < 0) {
            widgets::DrawButton(gpu_, ctx, loc(pl_zoom_out_rect_), T(L"縮小", L"Small"),
                                false, hover_id_ == 460, pressed_id_ == 460, lib_.album_tile_px > 104);
            widgets::DrawButton(gpu_, ctx, loc(pl_zoom_in_rect_),  T(L"拡大", L"Large"),
                                false, hover_id_ == 461, pressed_id_ == 461, lib_.album_tile_px < 260);
        }
        widgets::DrawButton(gpu_, ctx, loc(player_add_files_rect_), T(L"+ ファイル追加", L"+ Add Files"), false, hover_id_ == 421, pressed_id_ == 421, !scanning_folder_);

        // Top Expandable Library Search Bar (DESIGN.md Surface 2/1 + Material Symbols Search)
        {
            D2D1_RECT_F sbr = loc(search_bar_rect_);
            D2D1_RECT_F sir = loc(search_input_rect_);
            const bool active_br = search_focused_ || search_expanded_ || hover_id_ == 478;
            const float rad = search_expanded_ ? 12.0f : 10.0f;
            ctx->FillRoundedRectangle(D2D1::RoundedRect(sbr, rad, rad),
                                      gpu_.Solid(search_expanded_ ? theme::BgCard : theme::BgControl));
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(sbr, rad, rad),
                                      gpu_.Solid((search_focused_ || search_expanded_) ? theme::BorderFocus
                                                 : (active_br ? theme::BorderControl : theme::BorderHairline)),
                                      (search_focused_ || search_expanded_) ? 1.25f : 0.9f);

            float icy = (sir.top + sir.bottom) * 0.5f;
            widgets::DrawMsIcon(gpu_, ctx, sir.left + 18.0f, icy, 16.5f, widgets::MsIcon::Search,
                                (search_focused_ || search_active_) ? theme::GoldBright : theme::TextMuted, false);

            float text_x0 = sir.left + 34.0f;
            float text_x1 = !search_query_.empty() ? (loc(search_clear_rect_).left - 8.0f) : (sir.right - 14.0f);
            std::wstring disp_text = search_query_ + ime_comp_str_;
            if (disp_text.empty()) {
                gpu_.DrawTextEllipsis(
                    T(L"曲名・アーティスト・アルバム・フォルダ名で検索… (Ctrl+F)", L"Search tracks, artists, albums, folders… (Ctrl+F)"),
                    gpu_.Fonts().ui_small.Get(),
                    D2D1::RectF(text_x0, sir.top, text_x1, sir.bottom),
                    theme::TextMuted, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            } else {
                if (search_select_all_ && search_focused_ && ime_comp_str_.empty()) {
                    float sw = std::min(text_x1 - text_x0, gpu_.MeasureTextWidth(search_query_, gpu_.Fonts().ui_reg.Get()));
                    ctx->FillRoundedRectangle(
                        D2D1::RoundedRect(D2D1::RectF(text_x0 - 2.0f, sir.top + 6.0f, text_x0 + sw + 2.0f, sir.bottom - 6.0f), 4.0f, 4.0f),
                        gpu_.Solid(theme::GoldDarkBg));
                }
                gpu_.DrawTextEllipsis(disp_text, gpu_.Fonts().ui_reg.Get(),
                                      D2D1::RectF(text_x0, sir.top, text_x1, sir.bottom),
                                      theme::TextPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                // Underline live IME composition string
                if (!ime_comp_str_.empty()) {
                    float q_w = gpu_.MeasureTextWidth(search_query_, gpu_.Fonts().ui_reg.Get());
                    float c_w = gpu_.MeasureTextWidth(ime_comp_str_, gpu_.Fonts().ui_reg.Get());
                    float ux0 = std::min(text_x1, text_x0 + q_w);
                    float ux1 = std::min(text_x1, ux0 + c_w);
                    if (ux1 > ux0 + 1.0f) {
                        ctx->DrawLine(D2D1::Point2F(ux0, sir.bottom - 7.0f), D2D1::Point2F(ux1, sir.bottom - 7.0f),
                                      gpu_.Solid(theme::GoldBright), 1.4f);
                    }
                }
            }
            // Crisp vertical caret when search bar is focused
            if (search_focused_) {
                float cw = gpu_.MeasureTextWidth(disp_text, gpu_.Fonts().ui_reg.Get());
                float cx = std::min(text_x1 - 1.0f, text_x0 + cw + 1.0f);
                ctx->DrawLine(D2D1::Point2F(cx, sir.top + 8.0f), D2D1::Point2F(cx, sir.bottom - 8.0f),
                              gpu_.Solid(theme::GoldBright), 1.6f);
            }
            if (!search_query_.empty()) {
                D2D1_RECT_F cr = loc(search_clear_rect_);
                bool chov = (hover_id_ == 475);
                if (chov) ctx->FillRoundedRectangle(D2D1::RoundedRect(cr, 7.0f, 7.0f), gpu_.Solid(theme::BgSubCard));
                widgets::DrawMsIcon(gpu_, ctx, (cr.left + cr.right) * 0.5f, (cr.top + cr.bottom) * 0.5f, 14.5f,
                                    widgets::MsIcon::Close, chov ? theme::TextPrimary : theme::TextMuted, false);
            }

            if (search_expanded_) {
                ctx->DrawLine(D2D1::Point2F(sbr.left + 10.0f, sir.bottom + 0.5f),
                              D2D1::Point2F(sbr.right - 10.0f, sir.bottom + 0.5f),
                              gpu_.Solid(theme::BorderHairline), 1.0f);
                const wchar_t* scope_ja[5] = { L"すべて", L"曲名", L"アーティスト", L"アルバム", L"フォルダ" };
                const wchar_t* scope_en[5] = { L"All", L"Title", L"Artist", L"Album", L"Folder" };
                for (int si = 0; si < 5; ++si) {
                    widgets::DrawButton(gpu_, ctx, loc(search_scope_rects_[si]),
                                        prefs_.japanese ? scope_ja[si] : scope_en[si],
                                        false, hover_id_ == (470 + si), pressed_id_ == (470 + si),
                                        true, search_scope_ == si);
                }
                if (theme::RectW(search_all_folders_rect_) > 10.0f) {
                    widgets::DrawButton(gpu_, ctx, loc(search_all_folders_rect_),
                                        T(L"全フォルダ対象", L"All Folders"),
                                        false, hover_id_ == 477, pressed_id_ == 477,
                                        true, search_all_folders_);
                }
                widgets::DrawButton(gpu_, ctx, loc(search_go_rect_),
                                    T(L"検索", L"Search"),
                                    true, hover_id_ == 476, pressed_id_ == 476, true);
            }
        }

        D2D1_RECT_F lv = loc(player_list_view_rect_);
        if (tracks_.empty()) {
            std::wstring empty_msg = scanning_folder_
                ? T(L"フォルダをスキャン中…", L"Scanning folder…")
                : (search_active_
                       ? T(L"検索条件に一致する曲が見つかりませんでした", L"No tracks matched your search")
                       : T(L"左のサイドバー「+ フォルダ」から音楽フォルダを登録するか、音声ファイルをドロップしてください",
                           L"Add a music folder from the left sidebar or drag & drop audio files here"));
            gpu_.DrawTextEllipsis(empty_msg,
                                  gpu_.Fonts().ui_med.Get(), lv, theme::TextMuted,
                                  DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            return;
        }

        D2D1_RECT_F clip = lv;
        ctx->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        if (lib_.view_mode == 0 && active_album_detail_ < 0) {
            DrawAlbumGrid(ctx, clip);
        } else if (lib_.view_mode == 0 && active_album_detail_ >= 0 && active_album_detail_ < static_cast<int>(albums_.size())) {
            const auto& ag = albums_[static_cast<size_t>(active_album_detail_)];
            float left_w = std::clamp(theme::RectW(clip) * 0.25f, 200.0f, 270.0f);
            D2D1_RECT_F det_l = D2D1::RectF(clip.left, clip.top, clip.left + left_w, clip.bottom);
            D2D1_RECT_F det_r = D2D1::RectF(det_l.right + 20.0f, clip.top, clip.right, clip.bottom);

            float art_s = std::min(left_w - 8.0f, std::max(100.0f, theme::RectH(det_l) - 124.0f));
            D2D1_RECT_F ar = D2D1::RectF(det_l.left + 4.0f, det_l.top + 4.0f, det_l.left + 4.0f + art_s, det_l.top + 4.0f + art_s);
            D2D1_RECT_F ash = D2D1::RectF(ar.left + 1.0f, ar.top + 8.0f, ar.right + 1.0f, ar.bottom + 12.0f);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(ash, 12.0f, 12.0f),
                                      gpu_.Solid(theme::IsLightMode() ? Rgba(0, 0, 0, 0.14f) : Rgba(0, 0, 0, 0.45f)));
            ctx->FillRoundedRectangle(D2D1::RoundedRect(ar, 12.0f, 12.0f), gpu_.Solid(theme::BgOled));
            auto* abmp = GetCachedAlbumThumb(ag);
            if (abmp) {
                ComPtr<ID2D1Factory> fac;
                ctx->GetFactory(fac.GetAddressOf());
                ComPtr<ID2D1RoundedRectangleGeometry> rgeo;
                if (fac && SUCCEEDED(fac->CreateRoundedRectangleGeometry(D2D1::RoundedRect(ar, 12.0f, 12.0f), rgeo.GetAddressOf()))) {
                    ctx->PushLayer(D2D1::LayerParameters(ar, rgeo.Get()), nullptr);
                    ctx->DrawBitmap(abmp, ar, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    ctx->PopLayer();
                } else {
                    ctx->DrawBitmap(abmp, ar, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                }
            } else {
                D2D1_POINT_2F ac{ (ar.left + ar.right) * 0.5f, (ar.top + ar.bottom) * 0.5f };
                ctx->DrawEllipse(D2D1::Ellipse(ac, art_s * 0.28f, art_s * 0.28f), gpu_.Solid(Rgba(255, 255, 255, 0.12f)), 1.3f);
                ctx->FillEllipse(D2D1::Ellipse(ac, art_s * 0.08f, art_s * 0.08f), gpu_.Solid(theme::GoldOnOled));
            }
            if (ag.is_hires) {
                widgets::DrawQualityBadge(gpu_, ctx, D2D1::RectF(ar.left + 8.0f, ar.bottom - 26.0f, ar.left + 54.0f, ar.bottom - 8.0f), ag.is_dsd);
            }

            float ty0 = ar.bottom + 14.0f;
            float title_w = std::max(80.0f, (det_l.right - 4.0f) - (det_l.left + 4.0f));
            float title_h = 22.0f;
            ComPtr<IDWriteTextLayout> ttl;
            if (SUCCEEDED(gpu_.DWrite()->CreateTextLayout(ag.album_name.c_str(), static_cast<UINT32>(ag.album_name.size()),
                                                          gpu_.Fonts().card_title.Get(), title_w, 54.0f, ttl.GetAddressOf()))) {
                DWRITE_TEXT_METRICS tm{};
                ttl->GetMetrics(&tm);
                title_h = std::clamp(tm.height, 20.0f, 52.0f);
                ctx->DrawTextLayout(D2D1::Point2F(det_l.left + 4.0f, ty0), ttl.Get(), gpu_.Solid(theme::TextPrimary));
            } else {
                gpu_.DrawTextWrapped(ag.album_name, gpu_.Fonts().card_title.Get(),
                                     D2D1::RectF(det_l.left + 4.0f, ty0, det_l.right - 4.0f, std::min(det_l.bottom - 38.0f, ty0 + 48.0f)),
                                     theme::TextPrimary);
            }
            float ay0 = std::min(det_l.bottom - 38.0f, ty0 + title_h + 6.0f);
            gpu_.DrawTextEllipsis(ag.artist_name, gpu_.Fonts().ui_small.Get(),
                                  D2D1::RectF(det_l.left + 4.0f, ay0, det_l.right - 4.0f, ay0 + 18.0f),
                                  theme::TextSecondary);
            gpu_.DrawTextEllipsis(std::to_wstring(ag.track_indices.size()) + T(L" 曲", L" tracks"),
                                  gpu_.Fonts().mono_small.Get(),
                                  D2D1::RectF(det_l.left + 4.0f, ay0 + 20.0f, det_l.right - 4.0f, ay0 + 38.0f),
                                  theme::TextMuted);

            ctx->PushAxisAlignedClip(det_r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            std::vector<TrackListRow> rows = BuildCurrentTrackRows();
            DrawTrackRows(ctx, det_r, rows);
            ctx->PopAxisAlignedClip();
        } else if (lib_.view_mode == 2 && active_artist_detail_.empty()) {
            DrawArtistList(ctx, clip);
        } else {
            std::vector<TrackListRow> rows = BuildCurrentTrackRows();
            DrawTrackRows(ctx, clip, rows);
        }

        ctx->PopAxisAlignedClip();
    }

    // Pure Borderless Apple Music Album Grid (DESIGN.md Section 5.2: Zero outer boxes, hover-only controls!)
    void DrawAlbumGrid(ID2D1DeviceContext* ctx, const D2D1_RECT_F& clip) {
        float cw = theme::RectW(clip) - 10.0f;
        float target_tile = static_cast<float>(std::clamp(lib_.album_tile_px, 104, 260));
        int cols = std::max(2, static_cast<int>(std::floor(cw / target_tile)));
        float gap_x = 20.0f;
        float gap_y = 24.0f;
        float tile_w = (cw - gap_x * static_cast<float>(cols - 1)) / static_cast<float>(cols);
        float tile_h = tile_w + 46.0f;
        float row_pitch = tile_h + gap_y;
        int rows = (static_cast<int>(albums_.size()) + cols - 1) / cols;
        float max_s = std::max(0.0f, rows * row_pitch - gap_y - theme::RectH(clip));
        album_scroll_y_ = std::clamp(album_scroll_y_, 0.0f, max_s);

        int first_row = std::max(0, static_cast<int>(std::floor(album_scroll_y_ / row_pitch)));
        int last_row = std::min(rows - 1, static_cast<int>(std::ceil((album_scroll_y_ + theme::RectH(clip)) / row_pitch)));
        bool lm = theme::IsLightMode();

        ComPtr<ID2D1Factory> fac;
        ctx->GetFactory(fac.GetAddressOf());

        for (int r = first_row; r <= last_row; ++r) {
            for (int c = 0; c < cols; ++c) {
                int idx = r * cols + c;
                if (idx >= static_cast<int>(albums_.size())) break;
                const auto& ag = albums_[static_cast<size_t>(idx)];
                float tx = clip.left + c * (tile_w + gap_x);
                float ty = clip.top + r * row_pitch - album_scroll_y_;
                bool hov = (idx == hover_album_idx_);
                float lift = hov ? -3.0f : 0.0f;

                D2D1_RECT_F ar = D2D1::RectF(tx, ty + lift, tx + tile_w, ty + lift + tile_w);
                D2D1_RECT_F sh = D2D1::RectF(ar.left + 1.0f, ar.top + 8.0f, ar.right + 1.0f, ar.bottom + 11.0f);
                ctx->FillRoundedRectangle(D2D1::RoundedRect(sh, 10.0f, 10.0f),
                                          gpu_.Solid(lm ? Rgba(0, 0, 0, hov ? 0.16f : 0.11f) : Rgba(0, 0, 0, hov ? 0.44f : 0.32f)));
                ctx->FillRoundedRectangle(D2D1::RoundedRect(ar, 10.0f, 10.0f), gpu_.Solid(theme::BgOled));

                auto* bmp = GetCachedAlbumThumb(ag);
                if (bmp) {
                    ComPtr<ID2D1RoundedRectangleGeometry> rgeo;
                    if (fac && SUCCEEDED(fac->CreateRoundedRectangleGeometry(D2D1::RoundedRect(ar, 10.0f, 10.0f), rgeo.GetAddressOf()))) {
                        ctx->PushLayer(D2D1::LayerParameters(ar, rgeo.Get()), nullptr);
                        ctx->DrawBitmap(bmp, ar, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                        ctx->PopLayer();
                    } else {
                        ctx->DrawBitmap(bmp, ar, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    }
                } else {
                    D2D1_POINT_2F ac{ (ar.left + ar.right) * 0.5f, (ar.top + ar.bottom) * 0.5f };
                    ctx->DrawEllipse(D2D1::Ellipse(ac, tile_w * 0.28f, tile_w * 0.28f), gpu_.Solid(Rgba(255, 255, 255, 0.12f)), 1.2f);
                    ctx->FillEllipse(D2D1::Ellipse(ac, tile_w * 0.08f, tile_w * 0.08f), gpu_.Solid(theme::GoldOnOled));
                }

                bool alb_fav = IsAlbumFavorited(ag);
                if (hov) {
                    bool hov_menu = (hover_album_sub_ == 1);
                    widgets::DrawVerticalDotsIcon(gpu_, ctx, D2D1::Point2F(ar.left + 16.0f, ar.top + 16.0f), 11.5f, hov_menu, true);

                    bool hov_fav = (hover_album_sub_ == 2);
                    widgets::DrawHeartIcon(gpu_, ctx, D2D1::Point2F(ar.right - 16.0f, ar.top + 16.0f), 6.0f, alb_fav, hov_fav, true);

                    D2D1_POINT_2F pc{ ar.right - 22.0f, ar.bottom - 22.0f };
                    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(pc.x, pc.y + 2.0f), 16.5f, 16.5f), gpu_.Solid(Rgba(0, 0, 0, 0.34f)));
                    ctx->FillEllipse(D2D1::Ellipse(pc, 16.0f, 16.0f), gpu_.Solid(Rgba(245, 245, 247, 0.95f)));
                    widgets::DrawTransportGlyph(gpu_, ctx, pc.x + 1.0f, pc.y, 6.2f, widgets::TransportIcon::Play, Rgba(13, 13, 15));
                } else if (alb_fav) {
                    widgets::DrawHeartIcon(gpu_, ctx, D2D1::Point2F(ar.right - 15.0f, ar.top + 15.0f), 5.5f, true, false, true);
                }

                float text_y = ty + tile_w + 8.0f;
                gpu_.DrawTextEllipsis(ag.album_name, gpu_.Fonts().ui_bold.Get(),
                                      D2D1::RectF(tx, text_y, tx + tile_w, text_y + 19.0f),
                                      hov ? theme::GoldBright : theme::TextPrimary);
                float tag_w = ag.is_hires ? 28.0f : 0.0f;
                gpu_.DrawTextEllipsis(ag.artist_name, gpu_.Fonts().ui_small.Get(),
                                      D2D1::RectF(tx, text_y + 20.0f, tx + tile_w - tag_w, text_y + 38.0f),
                                      theme::TextSecondary);
                if (ag.is_hires) {
                    gpu_.DrawTextEllipsis(ag.is_dsd ? L"DSD" : L"HR", gpu_.Fonts().mono_small.Get(),
                                          D2D1::RectF(tx + tile_w - tag_w, text_y + 20.0f, tx + tile_w, text_y + 38.0f),
                                          ag.is_dsd ? theme::Emerald : theme::Gold,
                                          DWRITE_TEXT_ALIGNMENT_TRAILING);
                }
            }
        }

        if (max_s > 1.0f) {
            float view_h = theme::RectH(clip);
            float total_h = rows * row_pitch - gap_y;
            D2D1_RECT_F tr = D2D1::RectF(clip.right - 9.0f, clip.top + 2.0f, clip.right - 1.0f, clip.bottom - 2.0f);
            float bar_h = std::max(30.0f, theme::RectH(tr) * (view_h / std::max(1.0f, total_h)));
            float bar_y = tr.top + (album_scroll_y_ / max_s) * (theme::RectH(tr) - bar_h);
            D2D1_COLOR_F tc = dragging_list_scrollbar_ ? theme::GoldBright
                            : (hover_list_scrollbar_ ? theme::Gold : Rgba(140, 140, 150, 0.28f));
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left + 1.5f, bar_y, tr.right - 1.5f, bar_y + bar_h), 3.0f, 3.0f),
                                      gpu_.Solid(tc));
        }
    }

    void DrawArtistList(ID2D1DeviceContext* ctx, const D2D1_RECT_F& clip) {
        constexpr float row_h = 34.0f;
        float view_h = theme::RectH(clip);
        float max_s = std::max(0.0f, static_cast<float>(artists_.size()) * row_h - view_h);
        track_scroll_y_ = std::clamp(track_scroll_y_, 0.0f, max_s);
        int first = std::max(0, static_cast<int>(std::floor(track_scroll_y_ / row_h)));
        int last = std::min(static_cast<int>(artists_.size()) - 1, static_cast<int>(std::ceil((track_scroll_y_ + view_h) / row_h)));
        float right_e = clip.right - (max_s > 1.0f ? 14.0f : 4.0f);
        for (int i = first; i <= last; ++i) {
            float y = clip.top + i * row_h - track_scroll_y_;
            D2D1_RECT_F row = D2D1::RectF(clip.left, y + 1.0f, right_e, y + row_h - 1.0f);
            bool hov = (i == hover_track_idx_);
            if (hov) ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 5.0f, 5.0f), gpu_.Solid(theme::BgControl));
            gpu_.DrawTextEllipsis(artists_[static_cast<size_t>(i)].first, gpu_.Fonts().ui_med.Get(),
                                  D2D1::RectF(row.left + 12.0f, row.top, row.right - 90.0f, row.bottom),
                                  hov ? theme::GoldBright : theme::TextPrimary);
            gpu_.DrawTextEllipsis(std::to_wstring(artists_[static_cast<size_t>(i)].second) + T(L" 曲", L" tracks"),
                                  gpu_.Fonts().mono_small.Get(),
                                  D2D1::RectF(row.right - 88.0f, row.top, row.right - 10.0f, row.bottom),
                                  theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        if (max_s > 1.0f) {
            D2D1_RECT_F tr = D2D1::RectF(clip.right - 11.0f, clip.top + 2.0f, clip.right - 1.0f, clip.bottom - 2.0f);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(tr, 4.0f, 4.0f),
                                      gpu_.Solid(theme::IsLightMode() ? Rgba(190, 204, 224, 0.35f) : Rgba(14, 18, 28, 0.65f)));
            float total_h = static_cast<float>(artists_.size()) * row_h;
            float bar_h = std::max(30.0f, theme::RectH(tr) * (view_h / std::max(1.0f, total_h)));
            float bar_y = tr.top + (track_scroll_y_ / max_s) * (theme::RectH(tr) - bar_h);
            D2D1_COLOR_F tc = dragging_list_scrollbar_ ? theme::GoldBright
                            : (hover_list_scrollbar_ ? theme::Gold : theme::BorderControl);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left + 1.5f, bar_y, tr.right - 1.5f, bar_y + bar_h), 3.5f, 3.5f),
                                      gpu_.Solid(tc));
        }
    }

    void DrawTrackRows(ID2D1DeviceContext* ctx, const D2D1_RECT_F& clip, const std::vector<TrackListRow>& rows) {
        float view_h = theme::RectH(clip);
        float total_h = rows.empty() ? 0.0f : (rows.back().y_top + rows.back().height);
        float max_s = std::max(0.0f, total_h - view_h);
        track_scroll_y_ = std::clamp(track_scroll_y_, 0.0f, max_s);
        float right_e = clip.right - (max_s > 1.0f ? 14.0f : 2.0f);

        for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
            const auto& item = rows[static_cast<size_t>(r)];
            if (item.y_top + item.height < track_scroll_y_) continue;
            if (item.y_top > track_scroll_y_ + view_h) break;
            float y = clip.top + item.y_top - track_scroll_y_;
            D2D1_RECT_F row = D2D1::RectF(clip.left, y + 1.0f, right_e, y + item.height - 1.0f);

            if (item.is_header) {
                D2D1_RECT_F hdr = D2D1::RectF(row.left, row.top + 3.0f, row.right, row.bottom - 2.0f);
                ctx->FillRoundedRectangle(D2D1::RoundedRect(hdr, 10.0f, 10.0f), gpu_.Solid(theme::BgCard));
                ctx->DrawLine(D2D1::Point2F(hdr.left + 12.0f, hdr.bottom - 0.5f), D2D1::Point2F(hdr.right - 12.0f, hdr.bottom - 0.5f),
                              gpu_.Solid(theme::BorderHairline), 1.0f);

                // Large 64x64 rounded album cover thumbnail on the left of the album subheader
                float cy = (hdr.top + hdr.bottom) * 0.5f;
                float jsz = 62.0f;
                D2D1_RECT_F jr = D2D1::RectF(hdr.left + 12.0f, cy - jsz * 0.5f, hdr.left + 12.0f + jsz, cy + jsz * 0.5f);
                ctx->FillRoundedRectangle(D2D1::RoundedRect(jr, 5.0f, 5.0f), gpu_.Solid(theme::BgOled));
                auto* jbmp = GetCachedThumbByKey(item.cover_track_path, item.cover_cands);
                if (jbmp) {
                    ctx->PushAxisAlignedClip(jr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    ctx->DrawBitmap(jbmp, jr, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    ctx->PopAxisAlignedClip();
                } else {
                    D2D1_POINT_2F jc{ (jr.left + jr.right) * 0.5f, (jr.top + jr.bottom) * 0.5f };
                    ctx->DrawEllipse(D2D1::Ellipse(jc, 17.0f, 17.0f), gpu_.Solid(theme::BorderControl), 1.2f);
                    ctx->FillEllipse(D2D1::Ellipse(jc, 5.0f, 5.0f), gpu_.Solid(theme::GoldOnOled));
                }
                ctx->DrawRoundedRectangle(D2D1::RoundedRect(jr, 5.0f, 5.0f), gpu_.Solid(theme::BorderControl), 0.9f);

                float tx0 = jr.right + 14.0f;
                float count_w = 72.0f;
                float badge_w = item.is_hires ? 52.0f : 0.0f;
                float title_r = hdr.right - count_w - badge_w - 14.0f;
                gpu_.DrawTextEllipsis(item.album_title, gpu_.Fonts().card_title.Get(),
                                      D2D1::RectF(tx0, hdr.top + 10.0f, std::max(tx0 + 100.0f, title_r), cy + 2.0f),
                                      theme::GoldBright);
                gpu_.DrawTextEllipsis(item.artist_name, gpu_.Fonts().ui_med.Get(),
                                      D2D1::RectF(tx0, cy + 4.0f, std::max(tx0 + 80.0f, title_r), hdr.bottom - 8.0f),
                                      theme::TextSecondary);
                if (item.is_hires) {
                    float bx = hdr.right - count_w - 56.0f;
                    widgets::DrawQualityBadge(gpu_, ctx, D2D1::RectF(bx, cy - 8.5f, bx + 46.0f, cy + 8.5f), item.is_dsd);
                }
                gpu_.DrawTextEllipsis(std::to_wstring(item.track_count) + T(L" 曲", L" tracks"),
                                      gpu_.Fonts().mono_small.Get(),
                                      D2D1::RectF(hdr.right - count_w, hdr.top, hdr.right - 12.0f, hdr.bottom),
                                      theme::TextSecondary, DWRITE_TEXT_ALIGNMENT_TRAILING);
                continue;
            }

            int i = item.track_idx;
            const auto& tr = tracks_[static_cast<size_t>(i)];
            bool is_play = (i == playing_track_idx_);
            bool is_sel = (i == selected_track_idx_);
            bool is_hov = (r == hover_track_idx_);

            if (is_play) {
                ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 5.0f, 5.0f), gpu_.Solid(theme::GoldDarkBg));
                ctx->FillRectangle(D2D1::RectF(row.left + 2.0f, row.top + 6.0f, row.left + 5.0f, row.bottom - 6.0f), gpu_.Solid(theme::GoldBright));
            } else if (is_sel) {
                ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 5.0f, 5.0f), gpu_.Solid(theme::BgControlAct));
            } else if (is_hov) {
                ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 5.0f, 5.0f), gpu_.Solid(theme::BgControl));
            } else if (r % 2 == 1) {
                ctx->FillRectangle(row, gpu_.Solid(theme::IsLightMode() ? Rgba(40, 72, 118, 0.032f) : Rgba(255, 255, 255, 0.018f)));
            }

            gpu_.DrawTextEllipsis(is_play ? L"▶" : std::to_wstring(item.track_ord), gpu_.Fonts().mono_small.Get(),
                                  D2D1::RectF(row.left + 6.0f, row.top, row.left + 38.0f, row.bottom),
                                  is_play ? theme::GoldBright : theme::TextMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
            float cy = (row.top + row.bottom) * 0.5f;
            float text_left = row.left + 42.0f;

            // Strict fixed tabular columns (identical X alignment across Hi-Res and non-Hi-Res rows!)
            float rw = theme::RectW(row);
            float act_w = 56.0f; // Right-side ♡ favorite + ⋮ playlist menu buttons
            float dur_w = 52.0f;
            float hr_w  = (rw > 480.0f) ? 48.0f : 0.0f; // Always reserved uniformly so Artist column NEVER shifts!
            float fmt_w = (rw > 560.0f) ? std::clamp(rw * 0.20f, 134.0f, 186.0f) : 0.0f;
            float right_meta_x = row.right - act_w - dur_w - hr_w - fmt_w - 10.0f;

            float avail_main = std::max(80.0f, right_meta_x - text_left);
            float art_w = (avail_main > 220.0f) ? std::clamp(avail_main * 0.34f, 110.0f, 210.0f) : 0.0f;
            float tr_r = right_meta_x - art_w - 10.0f;
            gpu_.DrawTextEllipsis(tr.title, is_play ? gpu_.Fonts().ui_bold.Get() : gpu_.Fonts().ui_reg.Get(),
                                  D2D1::RectF(text_left, row.top, std::max(text_left + 80.0f, tr_r), row.bottom),
                                  is_play ? theme::GoldBright : theme::TextPrimary);
            if (art_w > 1.0f) {
                gpu_.DrawTextEllipsis(tr.artist, gpu_.Fonts().ui_small.Get(),
                                      D2D1::RectF(tr_r + 10.0f, row.top, right_meta_x - 6.0f, row.bottom), theme::TextSecondary);
            }
            std::wstring fmt_txt = tr.FormatBadge();
            if (fmt_w > 1.0f && !fmt_txt.empty()) {
                gpu_.DrawTextEllipsis(fmt_txt, gpu_.Fonts().mono_small.Get(),
                                      D2D1::RectF(row.right - act_w - dur_w - hr_w - fmt_w - 6.0f, row.top,
                                                  row.right - act_w - dur_w - hr_w - 6.0f, row.bottom),
                                      theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
            if (hr_w > 1.0f && tr.IsHiRes()) {
                float hx = row.right - act_w - dur_w - hr_w;
                widgets::DrawQualityBadge(gpu_, ctx, D2D1::RectF(hx + 2.0f, cy - 8.5f, hx + 44.0f, cy + 8.5f), tr.IsDsd());
            }
            gpu_.DrawTextEllipsis(tr.duration_sec > 0.1 ? TrackInfo::FormatTime(tr.duration_sec) : L"--:--",
                                  gpu_.Fonts().mono_small.Get(),
                                  D2D1::RectF(row.right - act_w - dur_w, row.top, row.right - act_w - 4.0f, row.bottom),
                                  theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);

            // Track right-side ♡ favorite button & ⋮ playlist menu button
            bool is_fav = IsPathFavorited(tr.TrackId());
            bool hov_fav = (is_hov && hover_track_sub_ == 1);
            bool hov_menu = (is_hov && hover_track_sub_ == 2);
            widgets::DrawHeartIcon(gpu_, ctx, D2D1::Point2F(row.right - 40.0f, cy), 6.0f, is_fav, hov_fav, false);
            widgets::DrawVerticalDotsIcon(gpu_, ctx, D2D1::Point2F(row.right - 14.0f, cy), 9.5f, hov_menu, hov_menu);
        }

        if (max_s > 1.0f) {
            D2D1_RECT_F tr = D2D1::RectF(clip.right - 11.0f, clip.top + 2.0f, clip.right - 1.0f, clip.bottom - 2.0f);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(tr, 4.0f, 4.0f),
                                      gpu_.Solid(theme::IsLightMode() ? Rgba(190, 204, 224, 0.35f) : Rgba(14, 18, 28, 0.65f)));
            float bar_h = std::max(30.0f, theme::RectH(tr) * (view_h / std::max(1.0f, total_h)));
            float bar_y = tr.top + (track_scroll_y_ / max_s) * (theme::RectH(tr) - bar_h);
            D2D1_COLOR_F tc = dragging_list_scrollbar_ ? theme::GoldBright
                            : (hover_list_scrollbar_ ? theme::Gold : theme::BorderControl);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left + 1.5f, bar_y, tr.right - 1.5f, bar_y + bar_h), 3.5f, 3.5f),
                                      gpu_.Solid(tc));
        }
    }

    // =========================================================================
    // View 4: 詳細設定 (Fluent 2 + Apple HIG + Material 3 List-Detail)
    // =========================================================================
    void DrawSettingsSubBar(ID2D1DeviceContext* ctx, float w, float h) {
        (void)w; (void)h;
        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - settings_bar_reg_.rect.left, wr.top - settings_bar_reg_.rect.top,
                               wr.right - settings_bar_reg_.rect.left, wr.bottom - settings_bar_reg_.rect.top);
        };

        // Left: Segmented Control (設定 | About | 使い方ガイド) — NO アイコン仕様 tab
        widgets::DrawSegmentedContainer(gpu_, ctx, loc(set_sub_seg_rect_), 9.0f);
        widgets::DrawSegmentedItem(gpu_, ctx, loc(set_sub0_rect_), T(L"設定", L"Settings"),
                                   settings_subtab_ == 0, hover_id_ == 510, true, false);
        widgets::DrawSegmentedItem(gpu_, ctx, loc(set_sub1_rect_), T(L"About", L"About"),
                                   settings_subtab_ == 1, hover_id_ == 511, true, false);
        widgets::DrawSegmentedItem(gpu_, ctx, loc(set_guide_rect_), T(L"使い方ガイド", L"Usage Guide"),
                                   false, hover_id_ == 820, true, false);
        if (has_update_result_ && latest_update_.ok && latest_update_.update_available) {
            D2D1_RECT_F ab = loc(set_sub1_rect_);
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(ab.right - 10.0f, ab.top + 8.0f), 3.5f, 3.5f), gpu_.Solid(theme::GoldBright));
        }

        // Right: Driver Status Pill + Diagnostics + Rescan Devices (with Material Symbols)
        {
            D2D1_RECT_F dr = loc(set_driver_rect_);
            if (registered_) {
                bool hov = (hover_id_ == 515) && !active_;
                D2D1_ROUNDED_RECT drr = D2D1::RoundedRect(dr, 8.0f, 8.0f);
                ctx->FillRoundedRectangle(drr, gpu_.Solid(hov ? theme::EmeraldBg : theme::EmeraldBg));
                ctx->DrawRoundedRectangle(drr, gpu_.Solid(theme::EmeraldBorder), 0.9f);
                float cy = (dr.top + dr.bottom) * 0.5f;
                widgets::DrawMsIcon(gpu_, ctx, dr.left + 16.0f, cy, 15.0f, widgets::MsIcon::CheckCircle, theme::Emerald, false);
                gpu_.DrawTextEllipsis(T(L"仮想ドライバ登録済", L"Driver Registered"), gpu_.Fonts().ui_small.Get(),
                                      D2D1::RectF(dr.left + 28.0f, dr.top, dr.right - 8.0f, dr.bottom),
                                      theme::Emerald, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            } else {
                widgets::DrawButton(gpu_, ctx, dr, T(L"仮想ドライバ登録", L"Register Driver"),
                                    true, hover_id_ == 515, pressed_id_ == 515, !active_);
            }
        }
        auto draw_icon_btn = [&](const D2D1_RECT_F& r, widgets::MsIcon ic, const std::wstring& lbl, int hid, bool en) {
            bool hov = (hover_id_ == hid) && en;
            bool prs = (pressed_id_ == hid) && en;
            D2D1_COLOR_F bg = !en ? theme::BgControlDis : (prs ? theme::BgControlAct : (hov ? theme::BgControlHov : theme::BgControl));
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 8.0f, 8.0f);
            ctx->FillRoundedRectangle(rr, gpu_.Solid(bg));
            ctx->DrawRoundedRectangle(rr, gpu_.Solid(hov ? theme::BorderFocus : theme::BorderControl), 0.9f);
            D2D1_COLOR_F fg = !en ? theme::TextDisabled : theme::TextPrimary;
            float cy = (r.top + r.bottom) * 0.5f;
            widgets::DrawMsIcon(gpu_, ctx, r.left + 16.0f, cy, 15.0f, ic, !en ? theme::TextDisabled : theme::TextSecondary, false);
            gpu_.DrawTextEllipsis(lbl, gpu_.Fonts().ui_small.Get(),
                                  D2D1::RectF(r.left + 28.0f, r.top, r.right - 8.0f, r.bottom),
                                  fg, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        };
        draw_icon_btn(loc(set_diag_rect_), widgets::MsIcon::Description,
                      diag_busy_ ? T(L"診断中…", L"Working…") : T(L"診断レポート", L"Diagnostics"), 106, !diag_busy_);
        draw_icon_btn(loc(set_rescan_rect_), widgets::MsIcon::Refresh,
                      T(L"機器を再検出", L"Rescan Devices"), 501, !active_);
    }

    // Left Category Rail (settings_io_reg_)
    void DrawSettingsIoCard(ID2D1DeviceContext* ctx, float w, float h) {
        (void)w; (void)h;
        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - settings_io_reg_.rect.left, wr.top - settings_io_reg_.rect.top,
                               wr.right - settings_io_reg_.rect.left, wr.bottom - settings_io_reg_.rect.top);
        };
        const std::wstring labels[4] = {
            T(L"オーディオ入出力", L"Audio I/O"),
            T(L"DSP・エンジン", L"DSP & Engine"),
            T(L"再生・ライブラリ", L"Playback & Library"),
            T(L"外観・言語", L"Appearance & Language")
        };
        const widgets::MsIcon icons[4] = {
            widgets::MsIcon::Cable,
            widgets::MsIcon::Memory,
            widgets::MsIcon::LibraryMusic,
            widgets::MsIcon::Palette
        };
        for (int i = 0; i < 4; ++i) {
            widgets::DrawSettingsCatItem(gpu_, ctx, loc(set_cat_rects_[i]), labels[i], icons[i],
                                         settings_active_cat_ == i, hover_id_ == 540 + i);
        }
    }

    // Right Scrollable Grouped Settings Pane (settings_engine_reg_)
    void DrawSettingsEngineCard(ID2D1DeviceContext* ctx, float w, float h) {
        std::vector<SettingsSectionBox> secs;
        std::vector<SettingsRowItem> rows;
        BuildSettingsLayoutData(secs, rows, false);

        D2D1_RECT_F clip = D2D1::RectF(0.0f, 0.0f, w, h);
        ctx->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        // 1. Section headers + unified Fluent 2 grouped surface containers
        for (const auto& s : secs) {
            if (s.card_rect.bottom < -20.0f || s.header_y > h + 20.0f) continue;
            gpu_.DrawTextEllipsis(s.title, gpu_.Fonts().ui_bold.Get(),
                                  D2D1::RectF(4.0f, s.header_y, s.card_rect.right - 140.0f, s.header_y + 20.0f),
                                  theme::TextSecondary);
            if (s.show_autosave) {
                std::wstring as = active_ ? T(L"変換中はロック中", L"Locked while active") : T(L"変更は自動保存", L"Auto-saved");
                gpu_.DrawTextEllipsis(as, gpu_.Fonts().ui_xs.Get(),
                                      D2D1::RectF(s.card_rect.right - 144.0f, s.header_y, s.card_rect.right - 4.0f, s.header_y + 20.0f),
                                      theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
            }

            constexpr float kRad = 12.0f;
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(
                D2D1::RectF(s.card_rect.left + 0.5f, s.card_rect.top + 0.5f, s.card_rect.right - 0.5f, s.card_rect.bottom - 0.5f),
                kRad, kRad);
            ctx->FillRoundedRectangle(rr, gpu_.Solid(theme::BgCard));
            ctx->DrawRoundedRectangle(rr, gpu_.Solid(theme::BorderHairline), 0.9f);
            ctx->DrawLine(D2D1::Point2F(s.card_rect.left + kRad, s.card_rect.top + 1.0f),
                          D2D1::Point2F(s.card_rect.right - kRad, s.card_rect.top + 1.0f),
                          gpu_.Solid(theme::BorderHairlineTop), 1.0f);
        }

        // 2. Horizontal Setting Rows inside each grouped container
        for (const auto& item : rows) {
            if (item.row_rect.bottom < -10.0f || item.row_rect.top > h + 10.0f) continue;

            if (item.is_compat_child) {
                ctx->FillRectangle(item.row_rect,
                                   gpu_.Solid(theme::IsLightMode() ? Rgba(128, 156, 200, 0.06f) : Rgba(255, 255, 255, 0.022f)));
            }

            if (item.kind == SettingsRowItem::Combo) {
                widgets::DrawSettingComboRow(gpu_, ctx, item.row_rect, item.ctrl_rect,
                                             item.title, item.desc, ComboCurrentLabel(item.id),
                                             hover_id_ == 200 + item.id, popup_.open && popup_.target_id == item.id,
                                             item.enabled, item.draw_divider);
            } else if (item.kind == SettingsRowItem::Toggle) {
                widgets::DrawSettingToggleRow(gpu_, ctx, item.row_rect, item.title, item.desc,
                                              item.toggle_val, hover_id_ == item.id, item.enabled,
                                              item.draw_divider, theme::Gold);
            } else if (item.kind == SettingsRowItem::Disclosure) {
                bool hov = (hover_id_ == 530);
                if (hov) {
                    ctx->FillRectangle(item.row_rect,
                                       gpu_.Solid(theme::IsLightMode() ? Rgba(52, 114, 206, 0.055f) : Rgba(255, 255, 255, 0.035f)));
                }
                float cy = (item.row_rect.top + item.row_rect.bottom) * 0.5f;
                widgets::DrawMsIcon(gpu_, ctx, item.row_rect.left + 26.0f, cy, 15.5f, widgets::MsIcon::Tune,
                                    hov ? theme::GoldBright : theme::TextSecondary, false);
                gpu_.DrawTextEllipsis(item.title, gpu_.Fonts().ui_bold.Get(),
                                      D2D1::RectF(item.row_rect.left + 42.0f, item.row_rect.top, item.row_rect.right - 40.0f, item.row_rect.bottom),
                                      hov ? theme::TextPrimary : theme::TextSecondary,
                                      DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                // Chevron down / up
                float chx = item.row_rect.right - 24.0f;
                float dir = settings_compat_open_ ? -1.0f : 1.0f;
                auto* cb = gpu_.Solid(hov ? theme::GoldBright : theme::TextSecondary);
                ctx->DrawLine(D2D1::Point2F(chx - 4.5f, cy - 2.0f * dir), D2D1::Point2F(chx, cy + 2.5f * dir), cb, 1.5f);
                ctx->DrawLine(D2D1::Point2F(chx, cy + 2.5f * dir), D2D1::Point2F(chx + 4.5f, cy - 2.0f * dir), cb, 1.5f);
                if (item.draw_divider) {
                    ctx->DrawLine(D2D1::Point2F(item.row_rect.left, item.row_rect.bottom - 0.5f),
                                  D2D1::Point2F(item.row_rect.right, item.row_rect.bottom - 0.5f),
                                  gpu_.Solid(theme::BorderHairline), 0.9f);
                }
            } else if (item.kind == SettingsRowItem::ThemeSeg) {
                float hw = (theme::RectW(item.ctrl_rect) - 8.0f) * 0.5f;
                D2D1_RECT_F s0 = D2D1::RectF(item.ctrl_rect.left + 3.0f, item.ctrl_rect.top + 3.0f, item.ctrl_rect.left + 3.0f + hw, item.ctrl_rect.bottom - 3.0f);
                D2D1_RECT_F s1 = D2D1::RectF(s0.right + 2.0f, item.ctrl_rect.top + 3.0f, item.ctrl_rect.right - 3.0f, item.ctrl_rect.bottom - 3.0f);
                widgets::DrawSettingSegmentedRow(gpu_, ctx, item.row_rect, item.ctrl_rect, s0, s1,
                                                 item.title, item.desc,
                                                 T(L"ダーク", L"Dark"), T(L"エアリーライト", L"Airy Light"),
                                                 theme::IsLightMode(), hover_id_ == 531, hover_id_ == 532, item.draw_divider);
            } else if (item.kind == SettingsRowItem::LangSeg) {
                float hw = (theme::RectW(item.ctrl_rect) - 8.0f) * 0.5f;
                D2D1_RECT_F s0 = D2D1::RectF(item.ctrl_rect.left + 3.0f, item.ctrl_rect.top + 3.0f, item.ctrl_rect.left + 3.0f + hw, item.ctrl_rect.bottom - 3.0f);
                D2D1_RECT_F s1 = D2D1::RectF(s0.right + 2.0f, item.ctrl_rect.top + 3.0f, item.ctrl_rect.right - 3.0f, item.ctrl_rect.bottom - 3.0f);
                widgets::DrawSettingSegmentedRow(gpu_, ctx, item.row_rect, item.ctrl_rect, s0, s1,
                                                 item.title, item.desc,
                                                 L"日本語", L"English",
                                                 !prefs_.japanese, hover_id_ == 533, hover_id_ == 534, item.draw_divider);
            }
        }

        ctx->PopAxisAlignedClip();

        // Subtle thin scrollbar when Settings pane overflows
        if (settings_max_scroll_ > 1.0f) {
            float total_h = h + settings_max_scroll_;
            float bar_h = std::clamp(h * (h / std::max(1.0f, total_h)), 32.0f, h - 8.0f);
            float bar_y = 2.0f + (settings_scroll_y_ / settings_max_scroll_) * (h - 4.0f - bar_h);
            ctx->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(w - 6.0f, bar_y, w - 1.5f, bar_y + bar_h), 2.5f, 2.5f),
                gpu_.Solid(theme::IsLightMode() ? Rgba(120, 145, 180, 0.36f) : Rgba(150, 155, 170, 0.28f)));
        }
    }

    void DrawAboutView(ID2D1DeviceContext* ctx, float w, float h) {
        widgets::DrawCardFrame(gpu_, ctx, w, h, L"");
        auto loc = [&](const D2D1_RECT_F& wr) {
            return D2D1::RectF(wr.left - about_reg_.rect.left, wr.top - about_reg_.rect.top,
                               wr.right - about_reg_.rect.left, wr.bottom - about_reg_.rect.top);
        };

        // Top brand & version hero banner (theme-aware: luminous frosted porcelain in Light Mode, obsidian in Dark Mode)
        const bool lm = theme::IsLightMode();
        D2D1_RECT_F ban = D2D1::RectF(20.0f, 18.0f, w - 20.0f, 112.0f);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(ban, 10.0f, 10.0f),
                                  gpu_.Solid(lm ? Rgba(255, 255, 255, 0.88f) : theme::BgOled));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(ban, 10.0f, 10.0f),
                                  gpu_.Solid(lm ? theme::BorderSubtle : theme::BorderOled), 1.0f);
        ctx->DrawLine(D2D1::Point2F(ban.left + 28.0f, ban.top + 1.5f), D2D1::Point2F(ban.right - 28.0f, ban.top + 1.5f),
                      gpu_.Solid(theme::Gold), 1.6f);

        gpu_.DrawTextEllipsis(L"Aurallis Core   v2.1.1", gpu_.Fonts().display_big.Get(),
                              D2D1::RectF(ban.left + 24.0f, ban.top + 16.0f, ban.right - 24.0f, ban.top + 52.0f),
                              lm ? theme::GoldBright : theme::GoldOnOled);
        gpu_.DrawTextEllipsis(T(L"64-bit FP64 / 106-bit Double-Double リアルタイム DSD512 / 768kHz PCM アップサンプラー ＆ 空間・アナログ出力段エンジン",
                                L"64-bit FP64 / 106-bit Double-Double Real-Time DSD512 / 768 kHz PCM Upsampler, Spatial & Organic Analog Engine"),
                              gpu_.Fonts().ui_med.Get(),
                              D2D1::RectF(ban.left + 24.0f, ban.top + 56.0f, ban.right - 24.0f, ban.top + 86.0f),
                              lm ? theme::TextSecondary : theme::TextOnOledSecondary);

        // Software Update Card (in-app GitHub Releases updater)
        D2D1_RECT_F upd = D2D1::RectF(20.0f, 126.0f, w - 20.0f, 292.0f);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(upd, 10.0f, 10.0f), gpu_.Solid(theme::BgSubCard));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(upd, 10.0f, 10.0f),
                                  gpu_.Solid((has_update_result_ && latest_update_.ok && latest_update_.update_available) ? theme::Gold : theme::BorderSubtle), 1.0f);
        gpu_.DrawTextEllipsis(T(L"ソフトウェアアップデート（GitHub Releases）", L"Software Updates (GitHub Releases)"),
                              gpu_.Fonts().card_title.Get(), D2D1::RectF(upd.left + 16.0f, upd.top + 12.0f, upd.right - 16.0f, upd.top + 38.0f), theme::TextPrimary);

        std::wstring upd_status;
        D2D1_COLOR_F upd_col = theme::TextSecondary;
        if (update_downloading_) {
            upd_status = T(L"アップデートをダウンロード・検証中… ", L"Downloading & verifying update… ") + std::to_wstring(update_progress_pct_) + L"%";
            upd_col = theme::GoldBright;
        } else if (update_checking_) {
            upd_status = T(L"最新リリースを確認しています…", L"Checking GitHub Releases…");
            upd_col = theme::IceBlue;
        } else if (!has_update_result_) {
            upd_status = T(L"現在のバージョン: v2.1.1（「アップデートを確認」で最新リリースを確認できます）",
                           L"Current version: v2.1.1 (Click 'Check for Updates' to query GitHub Releases)");
        } else if (!latest_update_.ok) {
            upd_status = T(L"確認に失敗しました: ", L"Update check failed: ") + latest_update_.error;
            upd_col = theme::Amber;
        } else if (latest_update_.update_available) {
            upd_status = T(L"新しいバージョン v", L"New version v") + theme::Utf8ToWide(latest_update_.latest_version) +
                         T(L" が利用可能です！（現在: v2.1.1）", L" is available! (Current: v2.1.1)");
            upd_col = theme::GoldBright;
        } else {
            upd_status = T(L"最新バージョン（v2.1.1）をお使いです。（公開中最新: ", L"You are up to date (v2.1.1). Latest public: ") +
                         theme::Utf8ToWide(latest_update_.tag_name.empty() ? latest_update_.latest_version : latest_update_.tag_name) + L")";
            upd_col = theme::Emerald;
        }
        gpu_.DrawTextEllipsis(upd_status, gpu_.Fonts().ui_med.Get(),
                              D2D1::RectF(upd.left + 16.0f, upd.top + 44.0f, upd.right - 16.0f, upd.top + 70.0f), upd_col);

        // Progress bar when downloading, or concise release note preview
        if (update_downloading_) {
            D2D1_RECT_F pb = D2D1::RectF(upd.left + 16.0f, upd.top + 76.0f, upd.right - 16.0f, upd.top + 88.0f);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(pb, 6.0f, 6.0f), gpu_.Solid(theme::BgOled));
            float fw = theme::RectW(pb) * std::clamp(update_progress_pct_ / 100.0f, 0.0f, 1.0f);
            if (fw > 2.0f) {
                ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pb.left, pb.top, pb.left + fw, pb.bottom), 6.0f, 6.0f), gpu_.Solid(theme::GoldBright));
            }
        } else {
            std::wstring sub_hint = T(L"公式 GitHub リリースから SHA-256 検証付きで安全にダウンロード・適用します。",
                                      L"Downloads official GitHub Release ZIP with SHA-256 checksum verification.");
            gpu_.DrawTextEllipsis(sub_hint, gpu_.Fonts().ui_small.Get(),
                                  D2D1::RectF(upd.left + 16.0f, upd.top + 72.0f, upd.right - 16.0f, upd.top + 96.0f), theme::TextMuted);
        }

        bool busy_upd = update_checking_ || update_downloading_;
        widgets::DrawButton(gpu_, ctx, loc(about_upd_check_rect_),
                            update_checking_ ? T(L"確認中…", L"Checking…") : T(L"アップデートを確認", L"Check for Updates"),
                            false, hover_id_ == 522, pressed_id_ == 522, !busy_upd);
        bool can_apply = (has_update_result_ && latest_update_.ok && latest_update_.update_available && !latest_update_.asset_url.empty());
        widgets::DrawButton(gpu_, ctx, loc(about_upd_apply_rect_),
                            can_apply ? T(L"今すぐ更新 (SHA-256検証)", L"Update Now (SHA-256)")
                                      : T(L"リリースページを開く ↗", L"Open Releases Page ↗"),
                            can_apply, hover_id_ == 523, pressed_id_ == 523, !busy_upd);
        widgets::DrawIosToggleRow(gpu_, ctx, loc(about_upd_startup_rect_),
                                  T(L"起動時に自動確認", L"Check on Startup"),
                                  prefs_.check_updates_on_startup, hover_id_ == 524, true, theme::Gold);

        // Developer support & Open Source section
        D2D1_RECT_F sup = D2D1::RectF(20.0f, 306.0f, w - 20.0f, 466.0f);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(sup, 10.0f, 10.0f), gpu_.Solid(theme::BgSubCard));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(sup, 10.0f, 10.0f), gpu_.Solid(theme::BorderSubtle), 1.0f);
        gpu_.DrawTextEllipsis(T(L"開発者支援・オープンソース（GNU GPLv3）", L"Developer Support & Open Source (GNU GPLv3)"),
                              gpu_.Fonts().card_title.Get(), D2D1::RectF(sup.left + 16.0f, sup.top + 12.0f, sup.right - 16.0f, sup.top + 38.0f), theme::TextPrimary);
        gpu_.DrawTextWrapped(T(L"Aurallis Core は GNU GPLv3 の下で無料公開されているオープンソースプロジェクトです。開発を応援いただける場合は BOOTH でのご支援や GitHub Star をよろしくお願いいたします。",
                               L"Aurallis Core is free, open-source software under GNU GPLv3. Support ongoing development via BOOTH or star the project on GitHub."),
                             gpu_.Fonts().ui_reg.Get(), D2D1::RectF(sup.left + 16.0f, sup.top + 44.0f, sup.right - 16.0f, sup.top + 96.0f), theme::TextSecondary);
        widgets::DrawButton(gpu_, ctx, loc(about_booth_rect_), T(L"BOOTH で開発者を支援 ↗", L"Support on BOOTH ↗"), true, hover_id_ == 520, pressed_id_ == 520, true);
        widgets::DrawButton(gpu_, ctx, loc(about_github_rect_), L"GitHub Repository ↗", false, hover_id_ == 521, pressed_id_ == 521, true);
    }

    // =========================================================================
    // ComboBox Options & Values
    // =========================================================================
    std::wstring SpatialPresetDesc() const {
        if (!dsp_.HasActiveSpatial()) return T(L"ビット完全バイパス（OFF時はクロスフィードを使用）", L"Bit-perfect bypass (legacy crossfeed active when OFF)");
        if (dsp_.spatial_hrtf == "external" && !dsp_.spatial_brir_path.empty())
            return T(L"外部 BRIR: ", L"External BRIR: ") + std::filesystem::path(theme::Utf8ToWide(dsp_.spatial_brir_path)).filename().wstring();
        if (dsp_.spatial_preset == "studio") return T(L"原音重視・無着色モニター（迷ったらコレ）", L"Neutral uncolored nearfield monitor");
        if (dsp_.spatial_preset == "room") return T(L"目の前にハイエンドスピーカーが立つ自然な頭外定位", L"Natural out-of-head stereo listening room");
        if (dsp_.spatial_preset == "vocal") return T(L"ボーカルの芯と実在感を最優先した近接音場", L"Focused intimate vocal presence");
        if (dsp_.spatial_preset == "hall") return T(L"クラシック・ジャズ向けの豊かな初期反射と奥行き", L"Rich concert hall reflections & depth");
        if (dsp_.spatial_preset == "immersive") return T(L"広大な360°音場展開", L"Expansive 360° spatial soundstage");
        return T(L"カスタム調整（全段 FP64 リアルタイム合成）", L"Custom full FP64 synthesis");
    }

    std::wstring ComboCaption(int id) const {
        switch (id) {
            case CMB_MODE:           return T(L"出力フォーマット", L"Output Format");
            case CMB_RATE:           return prefs_.IsPcm() ? T(L"PCM上限レート", L"Max PCM Rate") : T(L"DSDレート", L"DSD Rate");
            case CMB_ONE:            return T(L"1x フィルター（44.1/48kHz）", L"1x Filter (44.1/48 kHz)");
            case CMB_NX:             return T(L"Nx フィルター（88.2kHz～）", L"Nx Filter (88.2 kHz+)");
            case CMB_MOD:            return prefs_.IsPcm() ? T(L"マルチビット・ノイズシェーパー", L"Multi-Bit Noise Shaper") : T(L"DSDモジュレーター", L"DSD Modulator");
            case CMB_AMP_MODE:       return T(L"出力段トポロジー", L"Output Topology");
            case CMB_SPATIAL_PRESET: return T(L"空間オーディオ プリセット", L"Spatial Preset");
            case CMB_SPATIAL_HRTF:   return T(L"HRTF / BRIR プロファイル", L"HRTF / BRIR Profile");
            case CMB_PEQ_SLOT:       return L"PEQ Preset";
            case CMB_INPUT:          return T(L"入力", L"Input");
            case CMB_CAPTURE_DEVICE: return T(L"WASAPI 入力デバイス", L"WASAPI Input Device");
            case CMB_OUTPUT:         return T(L"出力方式", L"Output Mode");
            case CMB_DEVICE:         return prefs_.output == "native" ? T(L"ASIOドライバ出力", L"ASIO Driver Output") : T(L"WASAPI出力先", L"WASAPI Output Device");
            case CMB_FAMILY:         return T(L"44.1/48kHz系統の設定", L"44.1 / 48 kHz Family");
            case CMB_PCM_BITS:       return T(L"PCM ビット深度", L"PCM Bit Depth");
            case CMB_ASIO_ORDER:     return T(L"ASIO Native DSD ビット配列（互換設定）", L"ASIO Native DSD Bit Order (Compat)");
            case CMB_ASIO_UNITS:     return T(L"ASIO DSD バッファ単位（互換設定）", L"ASIO DSD Buffer Units (Compat)");
            case CMB_BUFFER:         return T(L"出力バッファ（レイテンシ）", L"Output Buffer (Latency)");
            case CMB_TRELLIS:        return T(L"Aurallis7 マルチコア高速化 (OFFで変換速度が足りない方及びDSD512向け)", L"Aurallis7 Multi-Core Acceleration");
            case CMB_GPU_DEV:        return T(L"GPU デバイス", L"GPU Device");
            case CMB_DSP_PRECISION:  return T(L"DSP 演算精度（PEQ / クロスフィード / 音量）", L"DSP Math Precision (PEQ / Crossfeed / Volume)");
            case CMB_UI_FPS:         return T(L"UI フレームレート", L"UI Frame Rate");
            case CMB_SPECTRUM_RANGE: return T(L"スペアナ表示帯域", L"Spectrum Range");
            case CMB_VU_DIAL_STYLE:  return T(L"VU メーターの文字盤", L"VU Meter Dial Face");
            case CMB_LYRICS_FONT_SIZE: return T(L"歌詞の文字サイズ", L"Lyrics Font Size");
            default:                 return L"";
        }
    }

    std::vector<Choice> BuildComboChoices(int id) const {
        std::vector<Choice> out;
        switch (id) {
            case CMB_MODE:
                out.push_back({ "dsd", T(L"DSD（1ビット変換）", L"DSD (1-Bit Modulation)") });
                out.push_back({ "pcm", T(L"PCM（アップサンプリング）", L"PCM (Upsampling)") });
                break;
            case CMB_RATE:
                if (prefs_.IsPcm()) {
                    out.push_back({ "768000", L"768 kHz (705.6 / 768)" });
                    out.push_back({ "384000", L"384 kHz (352.8 / 384)" });
                    out.push_back({ "192000", L"192 kHz (176.4 / 192)" });
                    out.push_back({ "96000",  L"96 kHz (88.2 / 96)" });
                } else {
                    out.push_back({ "64",  L"DSD64 (2.8 / 3.1 MHz)" });
                    out.push_back({ "128", L"DSD128 (5.6 / 6.1 MHz)" });
                    out.push_back({ "256", L"DSD256 (11.3 / 12.3 MHz)" });
                    if (prefs_.output == "native") out.push_back({ "512", L"DSD512 (22.6 / 24.6 MHz)" });
                }
                break;
            case CMB_ONE:
            case CMB_NX:
                if (!catalog_.filters.empty()) {
                    out = catalog_.filters;
                } else {
                    out.push_back({ "aura-apod-minimax-Linear", L"aura-apod-minimax-Linear" });
                    out.push_back({ "aura-hires-clean-Inter", L"aura-hires-clean-Inter" });
                }
                for (auto& c : out) c.hint = guide::FilterHint(c.value, prefs_.japanese);
                break;
            case CMB_MOD:
                if (prefs_.IsPcm()) {
                    if (!catalog_.pcm_shapers.empty()) {
                        out = catalog_.pcm_shapers;
                    } else {
                        out.push_back({ "shaper-15", L"15th-Order Ultra Shaper" });
                        out.push_back({ "tpdf", L"TPDF Dither" });
                    }
                } else {
                    bool seg = prefs_.trellis_segment_threads >= 2;
                    for (const auto& m : catalog_.modulators) {
                        bool ok = (m.min_rate <= prefs_.Rate()) &&
                                  (prefs_.Rate() <= m.max_rate ||
                                   (seg && m.max_rate == 0 && m.min_rate == 512 && prefs_.Rate() == 512 &&
                                    m.value.rfind("aurallis7-", 0) == 0));
                        if (ok) out.push_back(m);
                    }
                    if (out.empty()) out.push_back({ "sdm7-balanced", L"SDM7 Balanced" });
                }
                for (auto& c : out) c.hint = guide::ModulatorHint(c.value, prefs_.japanese);
                break;
            case CMB_AMP_MODE:
                if (prefs_.sound_control_mode == 0) {
                    out.push_back({ "aura-tube-warm",   T(L"300B 真空管アンプ風", L"300B Tube Amp"), 0, 512, T(L"温かく艶やかな音色", L"Warm & lush sheen") });
                    out.push_back({ "aura-tube-rich",   T(L"KT88 パワー真空管アンプ風", L"KT88 Power Tube Amp"), 0, 512, T(L"厚みと力強い立体感", L"Rich weight & punch") });
                    out.push_back({ "aura-classa-pure", T(L"純A級半導体アンプ風", L"Pure Class-A Solid-State Amp"), 0, 512, T(L"端正で瑞々しい透明感", L"Clean, airy transparency") });
                } else {
                    out.push_back({ "aura-tube-warm",   L"aura-tube-warm", 0, 512, T(L"300B 真空管風・温かく艶やか", L"300B SET warmth") });
                    out.push_back({ "aura-tube-rich",   L"aura-tube-rich", 0, 512, T(L"KT88 パワー管風・厚みと立体感", L"KT88 power-tube weight") });
                    out.push_back({ "aura-classa-pure", L"aura-classa-pure", 0, 512, T(L"純A級半導体風・端正で透明", L"Pure Class-A transparency") });
                }
                break;
            case CMB_SPATIAL_PRESET:
                out.push_back({ "off",       T(L"OFF（バイパス）", L"OFF (Bypass)") });
                out.push_back({ "room",      T(L"リスニングルーム（標準）", L"Listening Room (Ref)") });
                out.push_back({ "immersive", T(L"360° イマーシブ", L"360° Immersive") });
                out.push_back({ "studio",    T(L"ニアフィールド・スタジオ", L"Nearfield Studio") });
                out.push_back({ "vocal",     T(L"ボーカル・インティメイト", L"Intimate Vocal") });
                out.push_back({ "hall",      T(L"コンサートホール", L"Concert Hall") });
                out.push_back({ "custom",    T(L"カスタム / 外部BRIR", L"Custom / External BRIR") });
                break;
            case CMB_SPATIAL_HRTF:
                out.push_back({ "ku100",    T(L"HRTF: KU100 スタジオ基準", L"HRTF: KU100 Studio") });
                out.push_back({ "kemar",    T(L"HRTF: KEMAR 標準頭外定位", L"HRTF: KEMAR Diffuse") });
                out.push_back({ "warm",     T(L"HRTF: Warm 聴き疲れ防止", L"HRTF: Warm Pinna") });
                out.push_back({ "external", T(L"外部 BRIR (.wav)", L"External BRIR (.wav)") });
                break;
            case CMB_PEQ_SLOT:
                for (int i = 0; i < PreDspSettings::kSlotCount; ++i) {
                    out.push_back({ std::to_string(i), theme::Utf8ToWide(dsp_.peq_slots[static_cast<size_t>(i)].name) });
                }
                break;
            case CMB_INPUT:
                out.push_back({ "asio",     T(L"仮想ASIOドライバ (Aurallis Core)", L"Virtual ASIO Driver (Aurallis Core)") });
                out.push_back({ "loopback", T(L"WASAPI 入力 / ループバック", L"WASAPI Input / Loopback") });
                break;
            case CMB_CAPTURE_DEVICE:
                out.push_back({ "default", T(L"Windows 既定の再生デバイス（ループバック）", L"Windows Default Playback (Loopback)") });
                for (const auto& ep : catalog_.endpoints) {
                    out.push_back({ ep.value, T(L"[ループバック] ", L"[Loopback] ") + ep.label });
                }
                for (const auto& cp : catalog_.capture_endpoints) {
                    out.push_back({ cp.value, T(L"[入力] ", L"[Capture] ") + cp.label });
                }
                break;
            case CMB_OUTPUT:
                out.push_back({ "native", L"Native ASIO" });
                if (prefs_.IsPcm()) out.push_back({ "wasapi", T(L"WASAPI 排他モード", L"WASAPI Exclusive") });
                else out.push_back({ "dop", L"WASAPI DoP (DSD over PCM)" });
                break;
            case CMB_DEVICE:
                return prefs_.output == "native" ? catalog_.drivers : catalog_.endpoints;
            case CMB_FAMILY:
                out.push_back({ "44",   T(L"44.1 kHz系に固定", L"Lock to 44.1 kHz Family") });
                out.push_back({ "48",   T(L"48 kHz系に固定", L"Lock to 48 kHz Family") });
                out.push_back({ "auto", T(L"入力PCMに追従（44.1/48自動）", L"Follow Input PCM") });
                break;
            case CMB_PCM_BITS:
                out.push_back({ "32", L"32-bit" });
                out.push_back({ "24", L"24-bit" });
                break;
            case CMB_ASIO_ORDER:
                out.push_back({ "auto",         T(L"自動（ドライバ既定）", L"Auto (Driver Default)") });
                out.push_back({ "msb1",         L"MSB1 固定" });
                out.push_back({ "lsb1",         L"LSB1 固定" });
                out.push_back({ "msb1-bswap32", L"MSB1 + 32-bit バイト反転" });
                out.push_back({ "lsb1-bswap32", L"LSB1 + 32-bit バイト反転" });
                break;
            case CMB_ASIO_UNITS:
                out.push_back({ "bits",  T(L"標準（ビット単位・既定）", L"Standard (Bits · Default)") });
                out.push_back({ "bytes", T(L"バイト単位（一部非標準ドライバ用）", L"Bytes (Compat)") });
                break;
            case CMB_BUFFER:
                for (int ms : { 200, 350, 500, 750, 1000, 1500, 2000 }) {
                    out.push_back({ std::to_string(ms), std::to_wstring(ms) + L" ms" });
                }
                break;
            case CMB_TRELLIS:
                out.push_back({ "0", T(L"OFF（既定・逐次処理・最も原音忠実）", L"OFF (Default · Sequential)") });
                out.push_back({ "4", T(L"4 スレッド（区間並列）", L"4 Threads") });
                out.push_back({ "6", T(L"6 スレッド（区間並列・推奨）", L"6 Threads (Rec)") });
                out.push_back({ "8", T(L"8 スレッド（区間並列）", L"8 Threads") });
                break;
            case CMB_GPU_DEV:
                out.push_back({ "auto", T(L"自動選択", L"Auto Select") });
                for (const auto& g : catalog_.gpus) out.push_back(g);
                break;
            case CMB_DSP_PRECISION:
                out.push_back({ "64",  T(L"64-bit FP64（標準）", L"64-bit FP64 (Standard)") });
                out.push_back({ "106", T(L"106-bit Double-Double（超高精度）", L"106-bit Double-Double (Ultra)") });
                break;
            case CMB_UI_FPS:
                out.push_back({ "60",  L"60 fps" });
                out.push_back({ "75",  L"75 fps" });
                out.push_back({ "90",  L"90 fps" });
                out.push_back({ "120", L"120 fps" });
                out.push_back({ "144", L"144 fps" });
                break;
            case CMB_SPECTRUM_RANGE:
                out.push_back({ "20", T(L"標準（〜20 kHz）", L"Standard (up to 20 kHz)") });
                out.push_back({ "50", T(L"広帯域（〜50 kHz · Hi-Res）", L"Extended (up to 50 kHz · Hi-Res)") });
                break;
            case CMB_VU_DIAL_STYLE:
                out.push_back({ "auto",     T(L"テーマに連動（標準）", L"Follow App Theme (Default)") });
                out.push_back({ "obsidian", T(L"オブシディアン黒", L"Obsidian Dark") });
                out.push_back({ "warm",     T(L"温白色クラシック", L"Warm Ivory Classic") });
                break;
            case CMB_LYRICS_FONT_SIZE:
                out.push_back({ "small",  T(L"小（コンパクト）", L"Small (Compact)") });
                out.push_back({ "medium", T(L"標準", L"Standard") });
                out.push_back({ "large",  T(L"大", L"Large") });
                out.push_back({ "xlarge", T(L"特大", L"Extra Large") });
                break;
            case CMB_PEQ_BAND_TYPE:
                out.push_back({ "PK",  T(L"PK（ピーキング）", L"PK (Peaking)") });
                out.push_back({ "LSC", T(L"LSC（ローシェルフ）", L"LSC (Low Shelf)") });
                out.push_back({ "HSC", T(L"HSC（ハイシェルフ）", L"HSC (High Shelf)") });
                out.push_back({ "LP",  T(L"LP（ローパス）", L"LP (Low Pass)") });
                out.push_back({ "HP",  T(L"HP（ハイパス）", L"HP (High Pass)") });
                break;
        }
        return out;
    }

    std::string ComboCurrentValue(int id) const {
        switch (id) {
            case CMB_MODE:           return prefs_.output_mode;
            case CMB_RATE:           return prefs_.IsPcm() ? std::to_string(prefs_.pcm_max_rate) : std::to_string(prefs_.Rate());
            case CMB_ONE:            return prefs_.one_filter;
            case CMB_NX:             return prefs_.nx_filter;
            case CMB_MOD:            return prefs_.IsPcm() ? prefs_.pcm_shaper : prefs_.SelectedModulator();
            case CMB_AMP_MODE:       return prefs_.amp_mode;
            case CMB_SPATIAL_PRESET: return (dsp_.spatial_enabled && dsp_.spatial_preset != "off") ? dsp_.spatial_preset : "off";
            case CMB_SPATIAL_HRTF:   return dsp_.spatial_hrtf;
            case CMB_PEQ_SLOT:       return std::to_string(dsp_.active_peq_slot);
            case CMB_INPUT:          return prefs_.input;
            case CMB_CAPTURE_DEVICE: return prefs_.capture_device.empty() ? "default" : prefs_.capture_device;
            case CMB_OUTPUT:         return prefs_.output;
            case CMB_DEVICE:         return prefs_.output == "native" ? prefs_.output_driver : prefs_.output_endpoint;
            case CMB_FAMILY:         return prefs_.output_family;
            case CMB_PCM_BITS:       return std::to_string(prefs_.pcm_bits);
            case CMB_ASIO_ORDER:     return prefs_.asio_dsd_order;
            case CMB_ASIO_UNITS:     return prefs_.asio_buffer_units;
            case CMB_BUFFER:         return std::to_string(prefs_.buffer_ms);
            case CMB_TRELLIS:        return std::to_string(prefs_.trellis_segment_threads);
            case CMB_GPU_DEV:        return prefs_.gpu_device;
            case CMB_DSP_PRECISION:  return std::to_string(dsp_.dsp_precision >= 106 ? 106 : 64);
            case CMB_UI_FPS:         return std::to_string(prefs_.ui_fps_limit);
            case CMB_SPECTRUM_RANGE: return std::to_string(prefs_.spectrum_max_khz);
            case CMB_VU_DIAL_STYLE:  return prefs_.vu_dial_style;
            case CMB_LYRICS_FONT_SIZE: return prefs_.lyrics_font_size;
            default:                 return "";
        }
    }

    std::wstring ComboCurrentLabel(int id) const {
        std::string cur = ComboCurrentValue(id);
        for (const auto& it : BuildComboChoices(id)) if (it.value == cur) return it.label;
        return cur.empty() ? T(L"未選択", L"Not Selected") : theme::Utf8ToWide(cur);
    }

    void ApplyComboSelection(int id, const std::string& val) {
        switch (id) {
            case CMB_MODE:
                prefs_.output_mode = val; prefs_.Validate();
                if (prefs_.sound_control_mode == 0) guide::ApplyEasyPresetToPrefs(prefs_, dsp_, catalog_);
                EnsureValidModulator(); ApplyPreDspLiveNow(); ComputeLayout(false); break;
            case CMB_RATE:
                if (prefs_.IsPcm()) prefs_.pcm_max_rate = std::stoi(val);
                else prefs_.SetRate(std::stoi(val));
                if (prefs_.sound_control_mode == 0) guide::ApplyEasyPresetToPrefs(prefs_, dsp_, catalog_);
                EnsureValidModulator(); ApplyPreDspLiveNow();
                break;
            case CMB_ONE:
                prefs_.one_filter = val;
                if (active_ && !stopping_) engine_->SendCommand("1x " + val);
                break;
            case CMB_NX:
                prefs_.nx_filter = val;
                if (active_ && !stopping_) engine_->SendCommand("nx " + val);
                break;
            case CMB_MOD:
                if (prefs_.IsPcm()) { prefs_.pcm_shaper = val; if (active_ && !stopping_) engine_->SendCommand("shaper " + val); }
                else { prefs_.SetSelectedModulator(val); if (active_ && !stopping_) engine_->SendCommand("mod " + val); }
                break;
            case CMB_AMP_MODE: {
                auto prev = organic::GetProfile(prefs_.amp_mode);
                bool at_def = (prefs_.amp_drive == prev.def_drive && prefs_.amp_iron == prev.def_iron && prefs_.amp_harmonic == prev.def_harm);
                prefs_.amp_mode = val;
                if (at_def) {
                    auto np = organic::GetProfile(val);
                    prefs_.amp_drive = np.def_drive; prefs_.amp_iron = np.def_iron; prefs_.amp_harmonic = np.def_harm;
                }
                SendAmpLive();
                break;
            }
            case CMB_SPATIAL_PRESET:
                dsp_.ApplySpatialPreset(val);
                ApplyPreDspLiveNow();
                break;
            case CMB_SPATIAL_HRTF:
                dsp_.spatial_hrtf = val;
                if (val == "external" && dsp_.spatial_brir_path.empty()) { BrowseBrirWav(); return; }
                if (dsp_.HasActiveSpatial()) dsp_.spatial_preset = "custom";
                ApplyPreDspLiveNow();
                break;
            case CMB_PEQ_SLOT:
                dsp_.active_peq_slot = std::clamp(std::stoi(val), 0, PreDspSettings::kSlotCount - 1);
                ApplyPreDspLiveNow();
                break;
            case CMB_INPUT:          prefs_.input = val; ComputeLayout(false); break;
            case CMB_CAPTURE_DEVICE: prefs_.capture_device = val; break;
            case CMB_OUTPUT:     prefs_.output = val; prefs_.Validate(); AutoSelectDeviceIfEmpty(); ComputeLayout(false); break;
            case CMB_DEVICE:     if (prefs_.output == "native") prefs_.output_driver = val; else prefs_.output_endpoint = val; break;
            case CMB_FAMILY:     prefs_.output_family = val; break;
            case CMB_PCM_BITS:   prefs_.pcm_bits = std::stoi(val); break;
            case CMB_ASIO_ORDER: prefs_.asio_dsd_order = val; break;
            case CMB_ASIO_UNITS: prefs_.asio_buffer_units = val; break;
            case CMB_BUFFER:     prefs_.buffer_ms = std::stoi(val); spectrum_.SetSyncDelayMs(prefs_.buffer_ms + 120); break;
            case CMB_TRELLIS:    prefs_.trellis_segment_threads = std::stoi(val); EnsureValidModulator(); break;
            case CMB_GPU_DEV:    prefs_.gpu_device = val; break;
            case CMB_DSP_PRECISION:
                dsp_.dsp_precision = (std::stoi(val) >= 106 ? 106 : 64);
                ApplyPreDspLiveNow();
                break;
            case CMB_UI_FPS:     prefs_.ui_fps_limit = std::stoi(val); prefs_.Validate(); UpdateAnimTimer(); break;
            case CMB_SPECTRUM_RANGE:
                prefs_.spectrum_max_khz = (std::stoi(val) >= 50 ? 50 : 20);
                prefs_.Validate();
                if (active_ && !stopping_) engine_->SendCommand("spec_range " + std::to_string(prefs_.spectrum_max_khz));
                break;
            case CMB_VU_DIAL_STYLE:
                prefs_.vu_dial_style = val;
                prefs_.Validate();
                break;
            case CMB_LYRICS_FONT_SIZE:
                prefs_.lyrics_font_size = val;
                prefs_.Validate();
                gpu_.SetLyricsFontScale(prefs_.LyricsFontScale());
                break;
            case CMB_ALBUM_PLAYLIST_MENU:
            case CMB_TRACK_PLAYLIST_MENU:
                HandlePlaylistMenuSelection(val);
                return;
            case CMB_PEQ_BAND_TYPE:
                if (pending_peq_type_band_ >= 0 && pending_peq_type_band_ < PeqPresetSlot::kBandCount) {
                    dsp_.ActiveSlot().bands[static_cast<size_t>(pending_peq_type_band_)].type = val;
                    selected_peq_band_ = pending_peq_type_band_;
                    ApplyPreDspLiveNow();
                    RebuildInteractiveRects();
                    dsp_peq_reg_.MarkDirty();
                    SchedulePartialRedraw(dsp_peq_reg_.rect);
                }
                return;
        }
        SaveAllNow();
        UpdateEnvironmentStatus();
        RebuildInteractiveRects();
        InvalidateAllRegions();
        RenderFrame(true);
    }

    // =========================================================================
    // Unified Precision Knob Value Get/Set & Live Apply
    // =========================================================================
    double GetKnobValue(int kid) const {
        if (kid == KNOB_AMP_DRIVE) return prefs_.amp_drive;
        if (kid == KNOB_AMP_IRON)  return prefs_.amp_iron;
        if (kid == KNOB_AMP_HARM)  return prefs_.amp_harmonic;
        if (kid == KNOB_SP_ANGLE)  return dsp_.spatial_angle_deg;
        if (kid == KNOB_SP_ROOM)   return dsp_.spatial_room;
        if (kid == KNOB_SP_PINNA)  return dsp_.spatial_pinna_fit;
        if (kid == KNOB_SP_AMB)    return dsp_.spatial_ambience;
        if (kid == KNOB_SP_DEPTH)  return dsp_.spatial_depth;
        if (kid == KNOB_SP_MIX)    return dsp_.spatial_mix;
        if (kid == KNOB_PEQ_PREAMP) return dsp_.ActiveSlot().preamp_db;
        if (kid >= KNOB_PEQ_GAIN_BASE && kid < KNOB_PEQ_GAIN_BASE + 6)
            return dsp_.ActiveSlot().bands[static_cast<size_t>(peq_bank_ * 6 + (kid - KNOB_PEQ_GAIN_BASE))].gain_db;
        if (kid >= KNOB_PEQ_FREQ_BASE && kid < KNOB_PEQ_FREQ_BASE + 6)
            return dsp_.ActiveSlot().bands[static_cast<size_t>(peq_bank_ * 6 + (kid - KNOB_PEQ_FREQ_BASE))].freq_hz;
        if (kid >= KNOB_PEQ_Q_BASE && kid < KNOB_PEQ_Q_BASE + 6)
            return dsp_.ActiveSlot().bands[static_cast<size_t>(peq_bank_ * 6 + (kid - KNOB_PEQ_Q_BASE))].q;
        if (kid == KNOB_STAGE_XFEED) return dsp_.crossfeed_level;
        if (kid == KNOB_STAGE_BAL)   return dsp_.balance_db;
        if (kid == KNOB_LOUD_BASS)   return dsp_.loudness_bass_db;
        if (kid == KNOB_LOUD_TREBLE) return dsp_.loudness_treble_db;
        if (kid == KNOB_LOUD_REF)    return dsp_.loudness_vol_ref_db;
        if (kid == KNOB_CONV_GAIN)   return dsp_.conv_gain_db;
        return 0.0;
    }

    void SetKnobValue(int kid, double v) {
        if (kid >= KNOB_AMP_DRIVE && kid <= KNOB_AMP_HARM) {
            int iv = std::clamp(static_cast<int>(std::round(v)), 0, 100);
            if (kid == KNOB_AMP_DRIVE) prefs_.amp_drive = iv;
            else if (kid == KNOB_AMP_IRON) prefs_.amp_iron = iv;
            else prefs_.amp_harmonic = iv;
            SendAmpLive();
            home_controls_reg_.MarkDirty();
            SchedulePartialRedraw(home_controls_reg_.rect);
            return;
        }
        if (kid >= KNOB_SP_ANGLE && kid <= KNOB_SP_MIX) {
            if (kid == KNOB_SP_ANGLE) dsp_.spatial_angle_deg = std::round(std::clamp(v, 15.0, 55.0));
            else if (kid == KNOB_SP_ROOM) dsp_.spatial_room = std::round(std::clamp(v, 0.0, 100.0));
            else if (kid == KNOB_SP_PINNA) dsp_.spatial_pinna_fit = std::round(std::clamp(v, -50.0, 50.0));
            else if (kid == KNOB_SP_AMB) dsp_.spatial_ambience = std::round(std::clamp(v, 0.0, 100.0));
            else if (kid == KNOB_SP_DEPTH) dsp_.spatial_depth = std::round(std::clamp(v, 0.0, 100.0));
            else dsp_.spatial_mix = std::round(std::clamp(v, 0.0, 100.0));
            dsp_.spatial_enabled = true;
            dsp_.spatial_preset = "custom";
            dsp_.Normalize();
            ScheduleSpatialDebounce();
            dsp_spatial_reg_.MarkDirty();
            dsp_stage_reg_.MarkDirty();
            SchedulePartialRedraw(dsp_spatial_reg_.rect);
            return;
        }
        if (kid == KNOB_PEQ_PREAMP) {
            dsp_.ActiveSlot().preamp_db = std::round(std::clamp(v, -24.0, 12.0) * 10.0) / 10.0;
            SchedulePeqDebounce();
            dsp_peq_reg_.MarkDirty();
            SchedulePartialRedraw(dsp_peq_reg_.rect);
            return;
        }
        if (kid >= KNOB_PEQ_GAIN_BASE && kid < KNOB_PEQ_Q_BASE + 6) {
            int col = (kid >= KNOB_PEQ_Q_BASE) ? (kid - KNOB_PEQ_Q_BASE)
                    : ((kid >= KNOB_PEQ_FREQ_BASE) ? (kid - KNOB_PEQ_FREQ_BASE) : (kid - KNOB_PEQ_GAIN_BASE));
            int bidx = peq_bank_ * 6 + col;
            selected_peq_band_ = bidx;
            auto& bd = dsp_.ActiveSlot().bands[static_cast<size_t>(bidx)];
            if (kid >= KNOB_PEQ_Q_BASE) bd.q = std::round(std::clamp(v, 0.1, 20.0) * 100.0) / 100.0;
            else if (kid >= KNOB_PEQ_FREQ_BASE) bd.freq_hz = std::round(std::clamp(v, 20.0, 20000.0) * 10.0) / 10.0;
            else bd.gain_db = std::round(std::clamp(v, -24.0, 24.0) * 10.0) / 10.0;
            SchedulePeqDebounce();
            dsp_peq_reg_.MarkDirty();
            SchedulePartialRedraw(dsp_peq_reg_.rect);
            return;
        }
        if (kid == KNOB_STAGE_XFEED) {
            dsp_.crossfeed_level = std::clamp(static_cast<int>(std::round(v)), 0, 10);
            SchedulePeqDebounce();
            dsp_stage_reg_.MarkDirty();
            SchedulePartialRedraw(dsp_stage_reg_.rect);
        } else if (kid == KNOB_STAGE_BAL) {
            dsp_.balance_db = std::round(std::clamp(v, -6.0, 6.0) * 10.0) / 10.0;
            SchedulePeqDebounce();
            dsp_stage_reg_.MarkDirty();
            SchedulePartialRedraw(dsp_stage_reg_.rect);
        } else if (kid >= KNOB_LOUD_BASS && kid <= KNOB_LOUD_REF) {
            if (kid == KNOB_LOUD_BASS) dsp_.loudness_bass_db = std::round(std::clamp(v, 0.0, 10.0) * 2.0) / 2.0;
            else if (kid == KNOB_LOUD_TREBLE) dsp_.loudness_treble_db = std::round(std::clamp(v, 0.0, 10.0) * 2.0) / 2.0;
            else dsp_.loudness_vol_ref_db = std::round(std::clamp(v, -60.0, 0.0));
            SchedulePeqDebounce();
            dsp_loud_reg_.MarkDirty();
            SchedulePartialRedraw(dsp_loud_reg_.rect);
        } else if (kid == KNOB_CONV_GAIN) {
            dsp_.conv_gain_db = std::round(std::clamp(v, -24.0, 12.0) * 10.0) / 10.0;
            SchedulePeqDebounce();
            dsp_conv_reg_.MarkDirty();
            SchedulePartialRedraw(dsp_conv_reg_.rect);
        }
    }

    void SendAmpLive() {
        if (active_ && !stopping_) engine_->SendCommand("amp " + prefs_.AmpArguments());
        home_signal_reg_.MarkDirty();
        SaveAllNow();
    }

    void SchedulePeqDebounce() {
        KillTimer(hwnd_, kPeqDebTimerId);
        SetTimer(hwnd_, kPeqDebTimerId, 80, nullptr);
    }

    void ScheduleSpatialDebounce() {
        KillTimer(hwnd_, kSpDebTimerId);
        SetTimer(hwnd_, kSpDebTimerId, 280, nullptr);
    }

    void ApplyPreDspLiveNow() {
        dsp_.Normalize();
        dsp_.SaveToFile(dsp_path_);
        dsp_.WriteEngineConfig(dsp_engine_cfg_path_);
        if (active_ && !stopping_) {
            engine_->SendCommand("predsp " + theme::WideToUtf8(dsp_engine_cfg_path_));
        }
        home_signal_reg_.MarkDirty();
    }

    // =========================================================================
    // Hit Testing & Mouse / Keyboard / Drag Interaction
    // =========================================================================
    bool IsOverActiveVolumeDial(float mx, float my) const {
        if (active_tab_ != MainTab::Home) return false;
        D2D1_POINT_2F c = home_dial_center_;
        float r = home_dial_radius_ + 14.0f;
        return (mx - c.x) * (mx - c.x) + (my - c.y) * (my - c.y) <= r * r;
    }

    static bool IsPeqNumericKnob(int kid) {
        return kid == KNOB_PEQ_PREAMP || (kid >= KNOB_PEQ_GAIN_BASE && kid < KNOB_PEQ_Q_BASE + 6);
    }

    static D2D1_RECT_F PeqKnobValueRect(const KnobHit& kb) {
        bool big = (kb.radius >= 25.0f);
        float line_h = big ? 17.5f : 14.5f;
        float y = kb.center.y + kb.radius * 0.82f + 1.0f;
        float tw = std::max(58.0f, kb.radius * 2.6f);
        return D2D1::RectF(kb.center.x - tw * 0.5f, y, kb.center.x + tw * 0.5f, y + line_h + 2.0f);
    }

    const KnobHit* HitTestPeqValueKnob(float mx, float my) const {
        if (active_tab_ != MainTab::PeqDsp) return nullptr;
        for (const auto& kb : knobs_) {
            if (!kb.enabled || !IsPeqNumericKnob(kb.id)) continue;
            if (theme::PtInRectF(mx, my, PeqKnobValueRect(kb))) return &kb;
        }
        return nullptr;
    }

    static bool ParseFlexiblePeqNumber(const std::wstring& raw, bool allow_k_suffix, double& out_val) {
        std::wstring s;
        s.reserve(raw.size());
        for (wchar_t c : raw) {
            // Normalize full-width digits/symbols to ASCII
            if (c >= L'０' && c <= L'９') c = static_cast<wchar_t>(L'0' + (c - L'０'));
            else if (c == L'－' || c == L'ー' || c == L'−') c = L'-';
            else if (c == L'＋') c = L'+';
            else if (c == L'．' || c == L'。') c = L'.';
            else if (c == L'ｋ' || c == L'Ｋ') c = L'k';
            else if (c == L'ｑ' || c == L'Ｑ') c = L'q';
            if (!iswspace(c)) s.push_back(c);
        }
        if (s.empty()) return false;
        // Strip leading 'Q' / 'q'
        if ((s.front() == L'q' || s.front() == L'Q') && s.size() > 1) s.erase(s.begin());
        // Strip trailing units ("hz", "db")
        auto strip_ci = [&](const wchar_t* suf) {
            size_t n = std::wcslen(suf);
            if (s.size() > n && _wcsicmp(s.c_str() + s.size() - n, suf) == 0) s.resize(s.size() - n);
        };
        strip_ci(L"hz");
        strip_ci(L"db");
        double mul = 1.0;
        if (allow_k_suffix && !s.empty() && (s.back() == L'k' || s.back() == L'K')) {
            mul = 1000.0;
            s.pop_back();
        }
        if (s.empty()) return false;
        try {
            size_t idx = 0;
            double v = std::stod(s, &idx);
            if (idx == 0 || !std::isfinite(v)) return false;
            out_val = v * mul;
            return true;
        } catch (...) {
            return false;
        }
    }

    void PromptEditPeqKnob(int kid) {
        if (!IsPeqNumericKnob(kid)) return;
        double cur = GetKnobValue(kid);
        std::wstring title, prompt, init;
        bool is_freq = false;
        double min_v = -24.0, max_v = 24.0;
        wchar_t buf[48]{};

        if (kid == KNOB_PEQ_PREAMP) {
            title = T(L"PEQ プリゲイン入力", L"PEQ Preamp Input");
            prompt = T(L"プリゲイン (dB) を入力してください (-24.0 ～ +12.0):", L"Enter Preamp in dB (-24.0 to +12.0):");
            std::swprintf(buf, 48, L"%.1f", cur);
            min_v = -24.0; max_v = 12.0;
        } else if (kid >= KNOB_PEQ_GAIN_BASE && kid < KNOB_PEQ_GAIN_BASE + 6) {
            int bidx = peq_bank_ * 6 + (kid - KNOB_PEQ_GAIN_BASE);
            selected_peq_band_ = bidx;
            title = L"Band " + std::to_wstring(bidx + 1) + T(L" ゲイン入力", L" Gain Input");
            prompt = T(L"ゲイン (dB) を入力してください (-24.0 ～ +24.0):", L"Enter Gain in dB (-24.0 to +24.0):");
            std::swprintf(buf, 48, L"%.1f", cur);
            min_v = -24.0; max_v = 24.0;
        } else if (kid >= KNOB_PEQ_FREQ_BASE && kid < KNOB_PEQ_FREQ_BASE + 6) {
            int bidx = peq_bank_ * 6 + (kid - KNOB_PEQ_FREQ_BASE);
            selected_peq_band_ = bidx;
            is_freq = true;
            title = L"Band " + std::to_wstring(bidx + 1) + T(L" 周波数入力", L" Frequency Input");
            prompt = T(L"周波数 (Hz) を入力してください (20 ～ 20000、例: 1200 / 1.2k):", L"Enter Frequency in Hz (20 to 20000, e.g. 1200 or 1.2k):");
            if (std::fabs(cur - std::round(cur)) < 0.05) std::swprintf(buf, 48, L"%.0f", cur);
            else std::swprintf(buf, 48, L"%.1f", cur);
            min_v = 20.0; max_v = 20000.0;
        } else {
            int bidx = peq_bank_ * 6 + (kid - KNOB_PEQ_Q_BASE);
            selected_peq_band_ = bidx;
            title = L"Band " + std::to_wstring(bidx + 1) + T(L" Q値入力", L" Q Factor Input");
            prompt = T(L"Q値を入力してください (0.10 ～ 20.00):", L"Enter Q factor (0.10 to 20.00):");
            std::swprintf(buf, 48, L"%.2f", cur);
            min_v = 0.1; max_v = 20.0;
        }
        init = buf;

        std::wstring entered;
        if (!PromptTextInput(hwnd_, title, prompt, init, entered)) return;
        double parsed = 0.0;
        if (!ParseFlexiblePeqNumber(entered, is_freq, parsed)) return;
        parsed = std::clamp(parsed, min_v, max_v);
        SetKnobValue(kid, parsed);
        ApplyPreDspLiveNow();
        SaveAllNow();
        dsp_peq_reg_.MarkDirty();
        dirty_.MarkFull();
        RenderFrame(true);
    }

    const KnobHit* HitTestKnob(float mx, float my) const {
        for (const auto& kb : knobs_) {
            float r = kb.radius + 7.0f;
            float dx = mx - kb.center.x, dy = my - kb.center.y;
            if (dx * dx + dy * dy <= r * r) return &kb;
        }
        return nullptr;
    }

    int HitTestPeqGraphNode(float mx, float my) const {
        if (active_tab_ != MainTab::PeqDsp || !theme::PtInRectF(mx, my, peq_graph_rect_)) return -1;
        D2D1_RECT_F plot = peqdsp::PeqPlotInnerRect(peq_graph_rect_);
        const auto& sl = dsp_.ActiveSlot();
        int best = -1; float best_d2 = 169.0f; // 13px hit radius
        for (int i = 0; i < PeqPresetSlot::kBandCount; ++i) {
            const auto& b = sl.bands[static_cast<size_t>(i)];
            float nx = peqdsp::FreqToGraphX(b.freq_hz, plot);
            float ny = peqdsp::DbToGraphY((b.type == "LP" || b.type == "HP") ? 0.0 : b.gain_db, plot);
            float d2 = (mx - nx) * (mx - nx) + (my - ny) * (my - ny);
            if (d2 < best_d2) { best_d2 = d2; best = i; }
        }
        return best;
    }

    nowplaying::ListScrollbar GetActiveNpScrollbar() const {
        float view_h = theme::RectH(np_layout_.list_clip);
        if (np_right_tab_ == 0) {
            float total_h = nowplaying::ComputeLyricsTotalHeight(current_lyrics_, has_current_lyrics_, view_h, prefs_.LyricsFontScale());
            return nowplaying::ComputeListScrollbar(np_layout_.list_clip, np_lyrics_scroll_y_, total_h);
        }
        const auto& q = play_queue_;
        float total_h = static_cast<float>(q.size()) * nowplaying::kQueueRowH;
        return nowplaying::ComputeListScrollbar(np_layout_.list_clip, np_queue_scroll_y_, total_h);
    }

    void UpdateNpScrollFromThumbTop(float thumb_top) {
        auto sb = GetActiveNpScrollbar();
        if (!sb.visible || sb.max_scroll <= 0.0f) return;
        float range = std::max(1.0f, theme::RectH(sb.track) - theme::RectH(sb.thumb));
        float frac = std::clamp((thumb_top - sb.track.top) / range, 0.0f, 1.0f);
        if (np_right_tab_ == 0) {
            np_lyrics_scroller_.Stop();
            np_lyrics_scroll_y_ = frac * sb.max_scroll;
            np_lyrics_manual_until_ = NowSec() + 5.0;
        } else {
            np_queue_scroller_.Stop();
            np_queue_scroll_y_ = frac * sb.max_scroll;
        }
    }

    int HitTestNowPlayingLyric(float mx, float my) const {
        if (!now_playing_open_ || np_right_tab_ != 0 || !has_current_lyrics_ || !current_lyrics_.is_synced) return -1;
        if (!theme::PtInRectF(mx, my, np_layout_.list_clip)) return -1;
        auto sb = GetActiveNpScrollbar();
        if (sb.visible && mx >= sb.track.left - 3.0f) return -1;
        float row_h = nowplaying::ComputeLyricRowH(prefs_.LyricsFontScale());
        float pad_top = nowplaying::ComputeLyricsPadTop(np_layout_, row_h);
        float rel_y = (my - np_layout_.list_clip.top) + np_lyrics_scroll_y_ - pad_top;
        int idx = static_cast<int>(std::floor(rel_y / row_h));
        if (idx < 0 || idx >= static_cast<int>(current_lyrics_.synced_lines.size())) return -1;
        return idx;
    }

    int HitTestNowPlayingQueue(float mx, float my, int* out_sub = nullptr) const {
        if (out_sub) *out_sub = 0;
        if (!now_playing_open_ || np_right_tab_ != 1) return -1;
        const auto& q = play_queue_;
        if (q.empty() || !theme::PtInRectF(mx, my, np_layout_.list_clip)) return -1;
        auto sb = GetActiveNpScrollbar();
        if (sb.visible && mx >= sb.track.left - 3.0f) return -1;
        float qsc = std::clamp(np_queue_scroll_y_, 0.0f, sb.max_scroll);
        float rel_y = (my - np_layout_.list_clip.top) + qsc;
        int idx = static_cast<int>(std::floor(rel_y / nowplaying::kQueueRowH));
        if (idx < 0 || idx >= static_cast<int>(q.size())) return -1;
        if (out_sub) {
            float right_e = np_layout_.list_clip.right - (sb.visible ? 16.0f : 4.0f);
            float y = np_layout_.list_clip.top + idx * nowplaying::kQueueRowH - qsc;
            float cy = y + nowplaying::kQueueRowH * 0.5f;
            float btn_w = 28.0f, btn_h = 28.0f;
            D2D1_RECT_F rm_r   = D2D1::RectF(right_e - 6.0f - btn_w, cy - btn_h * 0.5f, right_e - 6.0f, cy + btn_h * 0.5f);
            D2D1_RECT_F drag_r = D2D1::RectF(rm_r.left - 4.0f - btn_w, cy - btn_h * 0.5f, rm_r.left - 4.0f, cy + btn_h * 0.5f);
            if (theme::PtInRectF(mx, my, rm_r)) *out_sub = 2;
            else if (theme::PtInRectF(mx, my, drag_r)) *out_sub = 1;
        }
        return idx;
    }

    bool IsExternalMode() const {
        return active_ ? !active_player_session_ : external_source_mode_;
    }

    int HitTestId(float mx, float my) const {
        const bool is_ext = IsExternalMode();
        // 1. Always hit-test Persistent Left Sidebar & Dedicated Bottom Transport Bar FIRST (available on EVERY view!)
        if (theme::PtInRectF(mx, my, header_theme_rect_))      return 107;
        if (!active_) {
            if (theme::PtInRectF(mx, my, src_player_rect_))    return 108;
            if (theme::PtInRectF(mx, my, src_asio_rect_))      return 109;
        }
        if (!is_ext) {
            if (theme::PtInRectF(mx, my, nav_nowplaying_rect_)) return 111;
            if (theme::PtInRectF(mx, my, nav_player_rect_))     return 103;
        }
        if (theme::PtInRectF(mx, my, nav_home_rect_))          return 102;
        if (theme::PtInRectF(mx, my, nav_peq_rect_))           return 101;
        if (theme::PtInRectF(mx, my, nav_settings_rect_))      return 100;
        if (theme::PtInRectF(mx, my, start_btn_rect_))         return 104;
        if (theme::PtInRectF(mx, my, stop_btn_rect_))          return 105;
        if (!is_ext) {
            if (theme::PtInRectF(mx, my, pl_tab_folders_rect_))    return 430;
            if (theme::PtInRectF(mx, my, pl_tab_playlists_rect_))  return 431;
            if (theme::PtInRectF(mx, my, pl_side_add_rect_))       return 432;
            if (theme::PtInRectF(mx, my, pl_side_del_rect_))       return 433;
            if (lib_.left_tab == 1) {
                if (theme::PtInRectF(mx, my, pl_pl_new_rect_)) return 450;
                if (theme::PtInRectF(mx, my, pl_pl_ren_rect_)) return 451;
                if (theme::PtInRectF(mx, my, pl_pl_del_rect_)) return 452;
                if (theme::PtInRectF(mx, my, pl_pl_up_rect_))  return 453;
                if (theme::PtInRectF(mx, my, pl_pl_dn_rect_))  return 454;
            }
            // Bottom Transport Bar (Playback info & transport active in Player mode only)
            if (theme::PtInRectF(mx, my, transport_track_rect_))   return 700;
            if (theme::PtInRectF(mx, my, player_shuffle_rect_))    return 405;
            if (theme::PtInRectF(mx, my, player_prev_rect_))       return 401;
            if (theme::PtInRectF(mx, my, player_play_rect_))       return 402;
            if (theme::PtInRectF(mx, my, player_next_rect_))       return 404;
            if (theme::PtInRectF(mx, my, player_repeat_rect_))     return 406;
            if (theme::PtInRectF(mx, my, player_deck_fav_rect_))   return 407;
            if (theme::PtInRectF(mx, my, player_seek_rect_))       return 410;
        }
        if (theme::PtInRectF(mx, my, transport_mute_rect_))    return 301;
        if (theme::PtInRectF(mx, my, transport_vol_rect_))     return 302;

        // 2. Main Canvas: Now Playing View
        if (now_playing_open_) {
            if (theme::PtInRectF(mx, my, np_layout_.fav_btn))      return 717;
            if (theme::PtInRectF(mx, my, np_layout_.waveform_btn)) return 718;
            if (theme::PtInRectF(mx, my, np_layout_.vu_btn))       return 723;
            if (theme::PtInRectF(mx, my, np_show_detail_ ? np_layout_.detail_rect : np_layout_.art_rect)) return 719;
            if (theme::PtInRectF(mx, my, np_layout_.tab_lyrics))   return 720;
            if (theme::PtInRectF(mx, my, np_layout_.tab_queue))    return 721;
            if (np_right_tab_ == 0 && theme::PtInRectF(mx, my, np_layout_.refresh_btn)) return 722;
            return 0;
        }

        // Check HOME info (ⓘ) buttons BEFORE combos_ so caption-row ⓘ icons are never swallowed by combo hit-rects!
        if (active_tab_ == MainTab::Home) {
            if (theme::PtInRectF(mx, my, info_sc_rect_))  return 810;
            if (theme::PtInRectF(mx, my, info_amp_rect_)) return 811;
            if (theme::PtInRectF(mx, my, info_vol_rect_)) return 812;
            if (theme::PtInRectF(mx, my, info_one_rect_)) return 813;
            if (theme::PtInRectF(mx, my, info_nx_rect_))  return 814;
            if (theme::PtInRectF(mx, my, info_mod_rect_)) return 815;
        }

        for (const auto& t : combos_) {
            if (theme::PtInRectF(mx, my, t.rect)) return 200 + t.id;
        }

        if (active_tab_ == MainTab::Home) {
            if (active_ && active_player_session_ && theme::PtInRectF(mx, my, home_banner_stop_rect_)) return 110;
            if (theme::PtInRectF(mx, my, sc_mode_easy_rect_)) return 800;
            if (theme::PtInRectF(mx, my, sc_mode_adv_rect_))  return 801;
            if (prefs_.sound_control_mode == 0) {
                for (int i = 0; i < 3; ++i) if (theme::PtInRectF(mx, my, easy_load_rects_[i])) return 802 + i;
                for (int i = 0; i < 4; ++i) if (theme::PtInRectF(mx, my, easy_style_rects_[i])) return 805 + i;
                if (theme::PtInRectF(mx, my, easy_reset_rect_)) return 809;
            }
            if (theme::PtInRectF(mx, my, amp_power_rect_))   return 120;
            if (prefs_.sound_control_mode != 0 && theme::PtInRectF(mx, my, amp_voicing_rect_)) return 121;
            if (theme::PtInRectF(mx, my, amp_visual_rect_))  return 122;
            for (int si = 0; si < 3; ++si) {
                if (theme::PtInRectF(mx, my, amp_int_rects_[si])) return 123 + si;
            }
            if (IsOverActiveVolumeDial(mx, my)) return 300;
            if (theme::PtInRectF(mx, my, home_mute_rect_)) return 301;
            if (theme::PtInRectF(mx, my, home_norm_toggle_rect_)) return 310;
            if (theme::PtInRectF(mx, my, home_norm_mode0_rect_))  return 311;
            if (theme::PtInRectF(mx, my, home_norm_mode1_rect_))  return 312;
            if (theme::PtInRectF(mx, my, home_norm_slider_rect_)) return 313;
        } else if (active_tab_ == MainTab::PeqDsp) {
            if (theme::PtInRectF(mx, my, sp_power_rect_))       return 600;
            if (theme::PtInRectF(mx, my, sp_order_rect_))       return 601;
            if (theme::PtInRectF(mx, my, sp_stage_rect_))       return 602;
            if (theme::PtInRectF(mx, my, sp_brir_browse_rect_)) return 603;
            if (theme::PtInRectF(mx, my, sp_brir_clear_rect_))  return 604;
            if (theme::PtInRectF(mx, my, peq_power_rect_))      return 610;
            if (theme::PtInRectF(mx, my, peq_rename_rect_))     return 617;
            if (theme::PtInRectF(mx, my, peq_import_rect_))     return 611;
            if (theme::PtInRectF(mx, my, peq_export_rect_))     return 612;
            if (theme::PtInRectF(mx, my, peq_reset_rect_))      return 613;
            if (theme::PtInRectF(mx, my, peq_auto_preamp_rect_))return 614;
            if (theme::PtInRectF(mx, my, peq_bank1_rect_))      return 615;
            if (theme::PtInRectF(mx, my, peq_bank2_rect_))      return 616;
            for (int c = 0; c < 6; ++c) {
                if (theme::PtInRectF(mx, my, peq_band_en_rect_[c]))   return 620 + c;
                if (theme::PtInRectF(mx, my, peq_band_type_rect_[c])) return 630 + c;
            }
            if (theme::PtInRectF(mx, my, stage_xfmode_rect_))   return 640;
            if (theme::PtInRectF(mx, my, stage_polarity_rect_)) return 641;
            if (theme::PtInRectF(mx, my, stage_nos_rect_))      return 642;
            if (theme::PtInRectF(mx, my, loud_power_rect_))     return 643;
            if (theme::PtInRectF(mx, my, conv_power_rect_))     return 644;
            if (theme::PtInRectF(mx, my, conv_browse_rect_))    return 645;
            if (theme::PtInRectF(mx, my, conv_clear_rect_))     return 646;
        } else if (active_tab_ == MainTab::Player) {
            if (theme::PtInRectF(mx, my, search_clear_rect_))       return 475;
            if (search_expanded_) {
                for (int si = 0; si < 5; ++si) {
                    if (theme::PtInRectF(mx, my, search_scope_rects_[si])) return 470 + si;
                }
                if (theme::PtInRectF(mx, my, search_all_folders_rect_)) return 477;
                if (theme::PtInRectF(mx, my, search_go_rect_))          return 476;
            }
            if (theme::PtInRectF(mx, my, search_bar_rect_))         return 478;
            if (active_ && !active_player_session_ && theme::PtInRectF(mx, my, player_banner_stop_rect_)) return 110;
            if (IsOverActiveVolumeDial(mx, my)) return 300;
            if (theme::PtInRectF(mx, my, player_mute_rect_))      return 301;
            if (theme::PtInRectF(mx, my, player_prev_rect_))      return 401;
            if (theme::PtInRectF(mx, my, player_play_rect_))      return 402;
            if (theme::PtInRectF(mx, my, player_stop_rect_))      return 403;
            if (theme::PtInRectF(mx, my, player_next_rect_))      return 404;
            if (theme::PtInRectF(mx, my, player_shuffle_rect_))   return 405;
            if (theme::PtInRectF(mx, my, player_repeat_rect_))    return 406;
            if (theme::PtInRectF(mx, my, player_deck_fav_rect_))  return 407;
            if (theme::PtInRectF(mx, my, player_seek_rect_))      return 410;
            if (theme::PtInRectF(mx, my, player_add_files_rect_)) return 421;
            if (theme::PtInRectF(mx, my, pl_tab_folders_rect_))   return 430;
            if (theme::PtInRectF(mx, my, pl_tab_playlists_rect_)) return 431;
            if (theme::PtInRectF(mx, my, pl_side_add_rect_))      return 432;
            if (theme::PtInRectF(mx, my, pl_side_del_rect_))      return 433;
            if (lib_.left_tab == 1) {
                if (theme::PtInRectF(mx, my, pl_pl_new_rect_)) return 450;
                if (theme::PtInRectF(mx, my, pl_pl_ren_rect_)) return 451;
                if (theme::PtInRectF(mx, my, pl_pl_del_rect_)) return 452;
                if (theme::PtInRectF(mx, my, pl_pl_up_rect_))  return 453;
                if (theme::PtInRectF(mx, my, pl_pl_dn_rect_))  return 454;
            }
            if (theme::PtInRectF(mx, my, pl_view_albums_rect_))   return 440;
            if (theme::PtInRectF(mx, my, pl_view_tracks_rect_))   return 441;
            if (theme::PtInRectF(mx, my, pl_view_artists_rect_))  return 442;
            bool in_det = (lib_.view_mode == 0 && active_album_detail_ >= 0) || (lib_.view_mode == 2 && !active_artist_detail_.empty());
            if (in_det && theme::PtInRectF(mx, my, pl_back_rect_)) return 443;
            if (lib_.view_mode == 0 && active_album_detail_ < 0) {
                if (theme::PtInRectF(mx, my, pl_zoom_out_rect_)) return 460;
                if (theme::PtInRectF(mx, my, pl_zoom_in_rect_))  return 461;
            }
            if (viewing_playlist_idx_ >= 0) {
                if (theme::PtInRectF(mx, my, pl_trk_up_rect_)) return 455;
                if (theme::PtInRectF(mx, my, pl_trk_dn_rect_)) return 456;
                if (theme::PtInRectF(mx, my, pl_trk_rm_rect_)) return 457;
            }
            if (!toast_undo_tracks_.empty() && theme::PtInRectF(mx, my, pl_undo_rect_)) return 458;
        } else {
            if (theme::PtInRectF(mx, my, set_sub0_rect_))   return 510;
            if (theme::PtInRectF(mx, my, set_sub1_rect_))   return 511;
            if (theme::PtInRectF(mx, my, set_guide_rect_))  return 820;
            if (theme::PtInRectF(mx, my, set_driver_rect_)) return 515;
            if (theme::PtInRectF(mx, my, set_diag_rect_))   return 106;
            if (theme::PtInRectF(mx, my, set_rescan_rect_)) return 501;
            if (settings_subtab_ == 0) {
                for (int i = 0; i < 4; ++i) {
                    if (theme::PtInRectF(mx, my, set_cat_rects_[i])) return 540 + i;
                }
                if (theme::PtInRectF(mx, my, set_compat_rect_))      return 530;
                if (theme::PtInRectF(mx, my, set_theme_dark_rect_))  return 531;
                if (theme::PtInRectF(mx, my, set_theme_light_rect_)) return 532;
                if (theme::PtInRectF(mx, my, set_lang_ja_rect_))     return 533;
                if (theme::PtInRectF(mx, my, set_lang_en_rect_))     return 534;
                if (theme::PtInRectF(mx, my, set_headroom_rect_))    return 502;
                if (theme::PtInRectF(mx, my, set_cuda_rect_))        return 503;
                if (theme::PtInRectF(mx, my, set_reconn_rect_))      return 505;
                if (theme::PtInRectF(mx, my, set_autostart_rect_))   return 506;
                if (theme::PtInRectF(mx, my, set_gapless_rect_))     return 516;
                if (theme::PtInRectF(mx, my, set_unlim_rect_))       return 507;
                if (prefs_.IsPcm() && theme::PtInRectF(mx, my, set_pcm_int_rect_)) return 508;
            } else {
                if (theme::PtInRectF(mx, my, about_booth_rect_))       return 520;
                if (theme::PtInRectF(mx, my, about_github_rect_))      return 521;
                if (theme::PtInRectF(mx, my, about_upd_check_rect_))   return 522;
                if (theme::PtInRectF(mx, my, about_upd_apply_rect_))   return 523;
                if (theme::PtInRectF(mx, my, about_upd_startup_rect_)) return 524;
            }
        }
        return 0;
    }

    void MarkRegionForRedrawByActiveTab() {
        if (active_tab_ == MainTab::Home) { home_controls_reg_.MarkDirty(); home_volume_reg_.MarkDirty(); }
        else if (active_tab_ == MainTab::PeqDsp) { dsp_spatial_reg_.MarkDirty(); dsp_peq_reg_.MarkDirty(); dsp_stage_reg_.MarkDirty(); dsp_loud_reg_.MarkDirty(); dsp_conv_reg_.MarkDirty(); }
        else if (active_tab_ == MainTab::Player) { player_list_reg_.MarkDirty(); }
        else if (active_tab_ == MainTab::Settings) { settings_bar_reg_.MarkDirty(); settings_io_reg_.MarkDirty(); settings_engine_reg_.MarkDirty(); about_reg_.MarkDirty(); }
        header_reg_.MarkDirty();
        footer_reg_.MarkDirty();
        dirty_.MarkFull();
        RenderFrame(true);
    }

    void OnMouseMove(float mx, float my) {
        if (dragging_volume_) {
            double step = (GetKeyState(VK_SHIFT) & 0x8000) ? 0.1 : 0.25;
            SetVolumeDb(drag_start_vol_ + (drag_start_y_ - my) * step);
            return;
        }
        if (dragging_transport_vol_) {
            double frac = std::clamp(static_cast<double>((mx - transport_vol_rect_.left) / std::max(1.0f, theme::RectW(transport_vol_rect_))), 0.0, 1.0);
            SetVolumeDb(std::round((-60.0 + frac * 60.0) * 2.0) / 2.0);
            return;
        }
        if (drag_knob_id_ != 0) {
            float dy = drag_start_y_ - my;
            float sens = (GetKeyState(VK_SHIFT) & 0x8000) ? 380.0f : 140.0f;
            double next_n = std::clamp(drag_knob_start_norm_ + dy / sens, 0.0, 1.0);
            double nv = drag_knob_log_
                ? (drag_knob_min_ * std::pow(drag_knob_max_ / drag_knob_min_, next_n))
                : (drag_knob_min_ + next_n * (drag_knob_max_ - drag_knob_min_));
            SetKnobValue(drag_knob_id_, nv);
            return;
        }
        if (dragging_peq_node_ >= 0) {
            D2D1_RECT_F plot = peqdsp::PeqPlotInnerRect(peq_graph_rect_);
            auto& bd = dsp_.ActiveSlot().bands[static_cast<size_t>(dragging_peq_node_)];
            bd.enabled = true;
            bd.freq_hz = std::round(peqdsp::GraphXToFreq(mx, plot) * 10.0) / 10.0;
            if (bd.type != "LP" && bd.type != "HP") {
                bd.gain_db = std::round(peqdsp::GraphYToDb(my, plot) * 10.0) / 10.0;
            }
            SchedulePeqDebounce();
            dsp_peq_reg_.MarkDirty();
            SchedulePartialRedraw(dsp_peq_reg_.rect);
            return;
        }
        if (dragging_list_scrollbar_) {
            UpdateListScrollFromThumbTop(my - list_sb_drag_offset_y_);
            return;
        }
        if (dragging_norm_lufs_) { UpdateNormLufsFromMouse(mx, false); return; }
        if (dragging_seek_) { UpdateSeekFromMouse(mx, false); return; }
        if (dragging_np_seek_) { UpdateNpSeekFromMouse(mx, false); return; }
        if (dragging_np_scrollbar_) {
            UpdateNpScrollFromThumbTop(my - np_sb_drag_offset_y_);
            dirty_.MarkFull();
            RenderFrame(true);
            return;
        }
        if (dragging_np_queue_idx_ >= 0) {
            const auto& q = play_queue_;
            auto sb = GetActiveNpScrollbar();
            if (my < np_layout_.list_clip.top + 24.0f) np_queue_scroll_y_ = std::max(0.0f, np_queue_scroll_y_ - 10.0f);
            else if (my > np_layout_.list_clip.bottom - 24.0f) np_queue_scroll_y_ = std::min(sb.max_scroll, np_queue_scroll_y_ + 10.0f);
            float rel_y = (my - np_layout_.list_clip.top) + np_queue_scroll_y_;
            int tgt = static_cast<int>(std::floor(rel_y / nowplaying::kQueueRowH + 0.5f));
            np_queue_drag_target_ = std::clamp(tgt, 0, static_cast<int>(q.size()));
            dirty_.MarkFull();
            RenderFrame(true);
            return;
        }
        if (info_modal_open_ || guide_modal_open_) {
            bool hc = theme::PtInRectF(mx, my, modal_layout_.close_btn);
            int ht = -1;
            if (guide_modal_open_) {
                for (int i = 0; i < 4; ++i) if (theme::PtInRectF(mx, my, modal_layout_.tab_rects[i])) ht = i;
            }
            if (hc != modal_hover_close_ || ht != modal_hover_tab_) {
                modal_hover_close_ = hc;
                modal_hover_tab_ = ht;
                dirty_.MarkFull();
                RenderFrame(true);
            }
            return;
        }
        if (popup_.open) {
            if (popup_.dragging_scrollbar) {
                popup_.SetScrollFromThumbTop(my - popup_.sb_drag_offset_y);
                RenderFrame(true);
                return;
            }
            bool hsb = popup_.HasScrollbar() && theme::PtInRectF(mx, my, popup_.ScrollbarTrackRect());
            int r = hsb ? -1 : popup_.HitTestRow(mx, my);
            if (r != popup_.hover_index || hsb != popup_.hover_scrollbar) {
                popup_.hover_index = r;
                popup_.hover_scrollbar = hsb;
                RenderFrame(true);
            }
            return;
        }

        // Always track Sidebar Folders/Playlists hover on ANY tab!
        int ns = HitTestSideRow(mx, my);
        if (ns != hover_side_idx_) {
            hover_side_idx_ = ns;
            header_reg_.MarkDirty();
            SchedulePartialRedraw(header_reg_.rect);
        }

        if (now_playing_open_) {
            auto sb = GetActiveNpScrollbar();
            bool hsb = sb.visible && theme::PtInRectF(mx, my, D2D1::RectF(sb.track.left - 3.0f, sb.track.top, sb.track.right + 3.0f, sb.track.bottom));
            int nh = hsb ? 0 : HitTestId(mx, my);
            int nl = (!hsb && nh == 0) ? HitTestNowPlayingLyric(mx, my) : -1;
            int nq = -1, nqs = 0;
            if (!hsb && nh == 0 && np_right_tab_ == 1) nq = HitTestNowPlayingQueue(mx, my, &nqs);
            if (hsb != hover_np_scrollbar_ || nh != hover_id_ || nl != hover_np_lyric_idx_ || nq != hover_np_queue_idx_ || nqs != hover_np_queue_sub_) {
                hover_np_scrollbar_ = hsb;
                hover_id_ = nh;
                hover_np_lyric_idx_ = nl;
                hover_np_queue_idx_ = nq;
                hover_np_queue_sub_ = nqs;
                header_reg_.MarkDirty();
                footer_reg_.MarkDirty();
                dirty_.MarkFull();
                RenderFrame(true);
            }
            return;
        }

        const KnobHit* pvk = HitTestPeqValueKnob(mx, my);
        int npv = pvk ? pvk->id : 0;
        const KnobHit* kh = HitTestKnob(mx, my);
        int nk = kh ? kh->id : 0;
        int npn = HitTestPeqGraphNode(mx, my);
        int nh = (nk == 0 && npn < 0 && npv == 0) ? HitTestId(mx, my) : 0;
        if (nk != hover_knob_id_ || npn != hover_peq_node_ || nh != hover_id_ || npv != hover_peq_val_id_) {
            hover_knob_id_ = nk;
            hover_peq_node_ = npn;
            hover_id_ = nh;
            hover_peq_val_id_ = npv;
            MarkRegionForRedrawByActiveTab();
            return;
        }

        if (active_tab_ == MainTab::Player) {
            bool hsb = IsPointOverListScrollbar(mx, my);
            if (hsb != hover_list_scrollbar_) {
                hover_list_scrollbar_ = hsb;
                player_list_reg_.MarkDirty();
                SchedulePartialRedraw(player_list_reg_.rect);
            }
            int na = -1, nasub = 0;
            int nt = -1, ntsub = 0;
            if (!hsb) {
                if (lib_.view_mode == 0 && active_album_detail_ < 0) {
                    na = HitTestAlbumTile(mx, my, &nasub);
                } else {
                    nt = HitTestTrackRow(mx, my, (lib_.view_mode == 2 && active_artist_detail_.empty()) ? nullptr : &ntsub);
                }
            }
            if (na != hover_album_idx_ || nasub != hover_album_sub_ || nt != hover_track_idx_ || ntsub != hover_track_sub_) {
                hover_album_idx_ = na; hover_album_sub_ = nasub;
                hover_track_idx_ = nt; hover_track_sub_ = ntsub;
                player_list_reg_.MarkDirty();
                SchedulePartialRedraw(player_list_reg_.rect);
            }
        }
    }

    void OnLeftDown(float mx, float my, bool dbl) {
        if (info_modal_open_ || guide_modal_open_) {
            if (theme::PtInRectF(mx, my, modal_layout_.close_btn) || !theme::PtInRectF(mx, my, modal_layout_.card)) {
                info_modal_open_ = false;
                guide_modal_open_ = false;
                modal_hover_close_ = false;
                modal_hover_tab_ = -1;
                dirty_.MarkFull();
                RenderFrame(true);
                return;
            }
            if (guide_modal_open_) {
                for (int i = 0; i < 4; ++i) {
                    if (theme::PtInRectF(mx, my, modal_layout_.tab_rects[i])) {
                        guide_tab_ = i;
                        modal_scroll_y_ = 0.0f;
                        dirty_.MarkFull();
                        RenderFrame(true);
                        return;
                    }
                }
            }
            return;
        }
        if (popup_.open) {
            if (popup_.HasScrollbar() && theme::PtInRectF(mx, my, popup_.ScrollbarTrackRect())) {
                D2D1_RECT_F th = popup_.ScrollbarThumbRect();
                if (theme::PtInRectF(mx, my, th)) {
                    popup_.sb_drag_offset_y = my - th.top;
                } else {
                    popup_.sb_drag_offset_y = theme::RectH(th) * 0.5f;
                    popup_.SetScrollFromThumbTop(my - popup_.sb_drag_offset_y);
                }
                popup_.dragging_scrollbar = true;
                SetCapture(hwnd_);
                RenderFrame(true);
                return;
            }
            int row = popup_.HitTestRow(mx, my);
            if (row >= 0 && row < static_cast<int>(popup_.items.size())) {
                int tid = popup_.target_id;
                std::string val = popup_.items[static_cast<size_t>(row)].value;
                popup_.Close();
                ApplyComboSelection(tid, val);
                return;
            }
            popup_.Close(); dirty_.MarkFull(); RenderFrame(true);
            return;
        }

        // Handle Library Search Bar focus / expand / collapse
        if (active_tab_ == MainTab::Player && !IsExternalMode()) {
            if (theme::PtInRectF(mx, my, search_bar_rect_)) {
                int sid = HitTestId(mx, my);
                if (sid >= 470 && sid <= 477) {
                    pressed_id_ = sid;
                    player_list_reg_.MarkDirty();
                    SchedulePartialRedraw(player_list_reg_.rect);
                    return;
                }
                search_focused_ = true;
                if (!search_expanded_) {
                    search_expanded_ = true;
                    RebuildInteractiveRects();
                }
                search_select_all_ = false;
                if (search_all_folders_) EnsureAllRootFoldersCachedAsync();
                UpdateImePosition();
                player_list_reg_.MarkDirty();
                dirty_.MarkFull();
                RenderFrame(true);
                return;
            }
            if (search_focused_ || search_expanded_) {
                search_focused_ = false;
                search_select_all_ = false;
                ime_comp_str_.clear();
                if (search_expanded_) {
                    const bool in_list = theme::PtInRectF(mx, my, player_list_view_rect_);
                    search_expanded_ = false;
                    RebuildInteractiveRects();
                    player_list_reg_.MarkDirty();
                    dirty_.MarkFull();
                    RenderFrame(true);
                    if (in_list) return;
                } else {
                    player_list_reg_.MarkDirty();
                    SchedulePartialRedraw(player_list_reg_.rect);
                }
            }
        }

        // Sidebar folder/playlist clicks work globally from ANY view in Player mode (disabled in External Input mode)
        if (!IsExternalMode()) {
            if (int srow = HitTestSideRow(mx, my); srow >= 0) {
                OnSideRowClicked(srow, mx, dbl);
                return;
            }
        }

        // Dedicated Bottom Transport Bar seekbar & volume slider work globally from ANY view!
        if (!IsExternalMode() && theme::PtInRectF(mx, my, player_seek_rect_)) {
            if (active_player_session_ && player_dur_sec_ > 0.1) {
                dragging_seek_ = true; SetCapture(hwnd_); UpdateSeekFromMouse(mx, false);
            }
            return;
        }
        if (theme::PtInRectF(mx, my, transport_vol_rect_)) {
            if (dbl) { SetVolumeDb(-3.0); SaveAllNow(); return; }
            if (!stopping_) {
                dragging_transport_vol_ = true;
                SetCapture(hwnd_);
                double frac = std::clamp(static_cast<double>((mx - transport_vol_rect_.left) / std::max(1.0f, theme::RectW(transport_vol_rect_))), 0.0, 1.0);
                SetVolumeDb(std::round((-60.0 + frac * 60.0) * 2.0) / 2.0);
            }
            return;
        }

        // Handle Embedded Now Playing Canvas
        if (now_playing_open_) {
            int npid = HitTestId(mx, my);
            if (npid != 0) {
                pressed_id_ = npid;
                header_reg_.MarkDirty();
                footer_reg_.MarkDirty();
                dirty_.MarkFull();
                RenderFrame(true);
                return;
            }
            auto sb = GetActiveNpScrollbar();
            if (sb.visible && theme::PtInRectF(mx, my, D2D1::RectF(sb.track.left - 3.0f, sb.track.top, sb.track.right + 3.0f, sb.track.bottom))) {
                if (theme::PtInRectF(mx, my, sb.thumb)) {
                    np_sb_drag_offset_y_ = my - sb.thumb.top;
                } else {
                    np_sb_drag_offset_y_ = theme::RectH(sb.thumb) * 0.5f;
                    UpdateNpScrollFromThumbTop(my - np_sb_drag_offset_y_);
                }
                dragging_np_scrollbar_ = true;
                SetCapture(hwnd_);
                dirty_.MarkFull();
                RenderFrame(true);
                return;
            }
            if (np_right_tab_ == 0) {
                int lidx = HitTestNowPlayingLyric(mx, my);
                if (lidx >= 0 && lidx < static_cast<int>(current_lyrics_.synced_lines.size())) {
                    double target = current_lyrics_.synced_lines[static_cast<size_t>(lidx)].time_sec;
                    SeekToSeconds(target);
                    np_lyrics_manual_until_ = 0.0;
                    UpdateAnimTimer();
                    dirty_.MarkFull();
                    RenderFrame(true);
                }
                return;
            }
            if (np_right_tab_ == 1) {
                int qsub = 0;
                int qidx = HitTestNowPlayingQueue(mx, my, &qsub);
                if (qidx >= 0) {
                    if (qsub == 1) {
                        dragging_np_queue_idx_ = qidx;
                        np_queue_drag_target_ = qidx;
                        SetCapture(hwnd_);
                    } else if (qsub == 2) {
                        RemoveQueueItem(qidx);
                    } else {
                        PlayQueueItemAt(qidx);
                    }
                    dirty_.MarkFull();
                    RenderFrame(true);
                }
                return;
            }
            return;
        }

        // Double-click PEQ numeric value label -> direct numeric input modal
        if (dbl) {
            if (const KnobHit* pvk = HitTestPeqValueKnob(mx, my)) {
                PromptEditPeqKnob(pvk->id);
                return;
            }
        }

        // Check rotary knobs first
        if (const KnobHit* kh = HitTestKnob(mx, my)) {
            if (!kh->enabled) return;
            if (dbl) {
                if (IsPeqNumericKnob(kh->id)) { PromptEditPeqKnob(kh->id); return; }
                SetKnobValue(kh->id, kh->def_val);
                return;
            }
            drag_knob_id_ = kh->id;
            drag_start_y_ = my;
            drag_knob_min_ = kh->min_val;
            drag_knob_max_ = kh->max_val;
            drag_knob_log_ = kh->log_scale;
            double v = GetKnobValue(kh->id);
            drag_knob_start_norm_ = kh->log_scale
                ? std::log(std::clamp(v, kh->min_val, kh->max_val) / kh->min_val) / std::log(kh->max_val / kh->min_val)
                : (v - kh->min_val) / std::max(1e-6, kh->max_val - kh->min_val);
            SetCapture(hwnd_);
            return;
        }

        // Check PEQ graph draggable nodes
        int node = HitTestPeqGraphNode(mx, my);
        if (node >= 0) {
            selected_peq_band_ = node;
            peq_bank_ = (node >= 6) ? 1 : 0;
            if (dbl) {
                auto& bd = dsp_.ActiveSlot().bands[static_cast<size_t>(node)];
                bd.gain_db = 0.0;
                SchedulePeqDebounce();
            } else {
                dragging_peq_node_ = node;
                SetCapture(hwnd_);
            }
            RebuildInteractiveRects();
            dsp_peq_reg_.MarkDirty();
            SchedulePartialRedraw(dsp_peq_reg_.rect);
            return;
        }

        int id = HitTestId(mx, my);
        if (id == 300) {
            if (dbl) { SetVolumeDb(-3.0); return; }
            if (!stopping_) { dragging_volume_ = true; drag_start_y_ = my; drag_start_vol_ = prefs_.volume_db; SetCapture(hwnd_); }
            return;
        }
        if (id == 313) {
            if (dbl) {
                dsp_.loudness_norm_enabled = true;
                dsp_.loudness_norm_target_lufs = -16.0;
                ApplyPreDspLiveNow();
                home_volume_reg_.MarkDirty(); home_signal_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            }
            dragging_norm_lufs_ = true;
            SetCapture(hwnd_);
            UpdateNormLufsFromMouse(mx, false);
            return;
        }
        if (id == 410 && active_player_session_ && player_dur_sec_ > 0.1) {
            dragging_seek_ = true; SetCapture(hwnd_); UpdateSeekFromMouse(mx, false); return;
        }
        if (id >= 200 && id < 250) {
            int cid = id - 200;
            for (const auto& t : combos_) {
                if (t.id == cid && t.enabled) { OpenComboPopup(cid, t.rect); break; }
            }
            return;
        }

        if (id == 0 && active_tab_ == MainTab::Player) {
            // Check draggable list scrollbar first (Albums / Tracks / Artists)
            if (IsPointOverListScrollbar(mx, my)) {
                D2D1_RECT_F th = GetListScrollbarThumbRect();
                if (theme::PtInRectF(mx, my, th)) {
                    list_sb_drag_offset_y_ = my - th.top;
                } else {
                    list_sb_drag_offset_y_ = theme::RectH(th) * 0.5f;
                    UpdateListScrollFromThumbTop(my - list_sb_drag_offset_y_);
                }
                dragging_list_scrollbar_ = true;
                SetCapture(hwnd_);
                player_list_reg_.MarkDirty();
                SchedulePartialRedraw(player_list_reg_.rect);
                return;
            }
            if (lib_.view_mode == 0 && active_album_detail_ < 0) {
                int asub = 0;
                D2D1_RECT_F anchor{};
                int ai = HitTestAlbumTile(mx, my, &asub, &anchor);
                if (ai >= 0) {
                    if (asub == 1) {
                        OpenAlbumPlaylistMenu(ai, anchor);
                    } else if (asub == 2) {
                        ToggleAlbumFavorite(ai);
                    } else if (asub == 3 && !albums_[static_cast<size_t>(ai)].track_indices.empty()) {
                        PlayTrackAt(albums_[static_cast<size_t>(ai)].track_indices[0]);
                    } else {
                        active_album_detail_ = ai; track_scroll_y_ = 0.0f;
                        RebuildInteractiveRects();
                        player_list_reg_.MarkDirty(); SchedulePartialRedraw(player_list_reg_.rect);
                    }
                }
                return;
            }
            if (lib_.view_mode == 2 && active_artist_detail_.empty()) {
                int ri = HitTestTrackRow(mx, my);
                if (ri >= 0 && ri < static_cast<int>(artists_.size())) {
                    active_artist_detail_ = artists_[static_cast<size_t>(ri)].first; track_scroll_y_ = 0.0f;
                    RebuildInteractiveRects();
                    player_list_reg_.MarkDirty(); SchedulePartialRedraw(player_list_reg_.rect);
                }
                return;
            }
            int tsub = 0;
            D2D1_RECT_F tanchor{};
            int ri = HitTestTrackRow(mx, my, &tsub, &tanchor);
            auto rows = BuildCurrentTrackRows();
            if (ri >= 0 && ri < static_cast<int>(rows.size()) && !rows[static_cast<size_t>(ri)].is_header) {
                int ti = rows[static_cast<size_t>(ri)].track_idx;
                selected_track_idx_ = ti;
                if (tsub == 1) {
                    ToggleTrackFavorite(ti);
                    return;
                }
                if (tsub == 2) {
                    OpenTrackPlaylistMenu(ti, tanchor);
                    return;
                }
                player_list_reg_.MarkDirty(); SchedulePartialRedraw(player_list_reg_.rect);
                if (dbl) PlayTrackAt(selected_track_idx_);
            }
            return;
        }

        pressed_id_ = id;
        MarkRegionForRedrawByActiveTab();
    }

    void OnLeftUp(float mx, float my) {
        if (popup_.open && popup_.dragging_scrollbar) {
            popup_.dragging_scrollbar = false;
            ReleaseCapture();
            RenderFrame(true);
            return;
        }
        if (dragging_list_scrollbar_) {
            dragging_list_scrollbar_ = false;
            ReleaseCapture();
            player_list_reg_.MarkDirty();
            SchedulePartialRedraw(player_list_reg_.rect);
            return;
        }
        if (dragging_volume_) { dragging_volume_ = false; ReleaseCapture(); SaveAllNow(); MarkRegionForRedrawByActiveTab(); return; }
        if (dragging_transport_vol_) { dragging_transport_vol_ = false; ReleaseCapture(); SaveAllNow(); footer_reg_.MarkDirty(); MarkRegionForRedrawByActiveTab(); return; }
        if (drag_knob_id_ != 0) { drag_knob_id_ = 0; ReleaseCapture(); SaveAllNow(); MarkRegionForRedrawByActiveTab(); return; }
        if (dragging_peq_node_ >= 0) { dragging_peq_node_ = -1; ReleaseCapture(); SaveAllNow(); dsp_peq_reg_.MarkDirty(); SchedulePartialRedraw(dsp_peq_reg_.rect); return; }
        if (dragging_norm_lufs_) { UpdateNormLufsFromMouse(mx, true); dragging_norm_lufs_ = false; ReleaseCapture(); return; }
        if (dragging_seek_) { UpdateSeekFromMouse(mx, true); dragging_seek_ = false; ReleaseCapture(); return; }
        if (dragging_np_seek_) { UpdateNpSeekFromMouse(mx, true); dragging_np_seek_ = false; ReleaseCapture(); return; }
        if (dragging_np_scrollbar_) {
            dragging_np_scrollbar_ = false;
            ReleaseCapture();
            dirty_.MarkFull();
            RenderFrame(true);
            return;
        }
        if (dragging_np_queue_idx_ >= 0) {
            int from = dragging_np_queue_idx_;
            int to = np_queue_drag_target_;
            dragging_np_queue_idx_ = -1;
            np_queue_drag_target_ = -1;
            ReleaseCapture();
            if (to >= 0) ReorderQueueItem(from, to);
            dirty_.MarkFull();
            RenderFrame(true);
            return;
        }
        if (pressed_id_ == 0) return;
        int clicked = pressed_id_;
        pressed_id_ = 0;
        if (HitTestId(mx, my) == clicked) ExecuteButtonAction(clicked);
        else { if (now_playing_open_) { dirty_.MarkFull(); RenderFrame(true); } else MarkRegionForRedrawByActiveTab(); }
    }

    void OnMouseWheel(float mx, float my, int delta, bool shift) {
        if (info_modal_open_ || guide_modal_open_) {
            modal_scroller_.AddWheelImpulse(delta, 780.0f);
            UpdateAnimTimer();
            return;
        }
        if (popup_.open && theme::PtInRectF(mx, my, popup_.popup_rect)) {
            popup_scroller_.AddWheelImpulse(delta, 720.0f);
            UpdateAnimTimer();
            return;
        }
        if (!IsExternalMode() && theme::PtInRectF(mx, my, pl_side_list_rect_)) {
            if (lib_.left_tab == 0) {
                folder_scroller_.AddWheelImpulse(delta, 740.0f);
            } else {
                playlist_scroller_.AddWheelImpulse(delta, 680.0f);
            }
            UpdateAnimTimer();
            return;
        }
        if ((theme::PtInRectF(mx, my, transport_vol_rect_) || theme::PtInRectF(mx, my, transport_mute_rect_)) && !stopping_) {
            double step = shift ? 0.1 : 0.5;
            SetVolumeDb(std::round((prefs_.volume_db + (delta > 0 ? step : -step)) * 10.0) / 10.0);
            SaveAllNow();
            return;
        }
        if (now_playing_open_) {
            if (theme::PtInRectF(mx, my, np_layout_.list_clip)) {
                if (np_right_tab_ == 0 && has_current_lyrics_) {
                    np_lyrics_scroller_.AddWheelImpulse(delta, 840.0f);
                    np_lyrics_manual_until_ = NowSec() + 4.5;
                    UpdateAnimTimer();
                } else if (np_right_tab_ == 1) {
                    np_queue_scroller_.AddWheelImpulse(delta, 880.0f);
                    UpdateAnimTimer();
                }
            }
            return;
        }
        if (active_tab_ == MainTab::Home && theme::PtInRectF(mx, my, home_norm_slider_rect_)) {
            dsp_.loudness_norm_enabled = true;
            dsp_.loudness_norm_target_lufs = std::clamp(dsp_.loudness_norm_target_lufs + (delta > 0 ? 1.0 : -1.0), -23.0, -10.0);
            ApplyPreDspLiveNow();
            home_volume_reg_.MarkDirty(); home_signal_reg_.MarkDirty();
            dirty_.MarkFull(); RenderFrame(true);
            return;
        }
        if (IsOverActiveVolumeDial(mx, my) && !stopping_) {
            double step = shift ? 0.1 : 0.5;
            SetVolumeDb(std::round((prefs_.volume_db + (delta > 0 ? step : -step)) * 10.0) / 10.0);
            SaveAllNow();
            return;
        }
        if (const KnobHit* kh = HitTestKnob(mx, my)) {
            if (!kh->enabled) return;
            double dir = (delta > 0) ? 1.0 : -1.0;
            double v = GetKnobValue(kh->id);
            double nv = kh->log_scale ? (v * std::pow(shift ? 1.02 : 1.08, dir)) : (v + dir * (shift ? kh->step * 0.5 : kh->step));
            SetKnobValue(kh->id, nv);
            SaveAllNow();
            return;
        }
        int node = HitTestPeqGraphNode(mx, my);
        if (node >= 0) {
            auto& bd = dsp_.ActiveSlot().bands[static_cast<size_t>(node)];
            bd.q = std::round(std::clamp(bd.q * (delta > 0 ? 1.12 : 0.89), 0.1, 20.0) * 100.0) / 100.0;
            SchedulePeqDebounce();
            dsp_peq_reg_.MarkDirty(); SchedulePartialRedraw(dsp_peq_reg_.rect);
            return;
        }
        if (active_tab_ == MainTab::Settings && settings_subtab_ == 0 && theme::PtInRectF(mx, my, settings_engine_reg_.rect)) {
            if (settings_max_scroll_ > 1.0f) {
                settings_cat_manual_ = false;
                settings_scroller_.AddWheelImpulse(delta, 780.0f);
                UpdateAnimTimer();
            }
            return;
        }
        if (active_tab_ == MainTab::Player && theme::PtInRectF(mx, my, player_list_view_rect_)) {
            if (lib_.view_mode == 0 && active_album_detail_ < 0) {
                album_scroller_.AddWheelImpulse(delta, 940.0f);
            } else {
                track_scroller_.AddWheelImpulse(delta, 920.0f);
            }
            UpdateAnimTimer();
        }
    }

    void OnKeyDown(UINT vk) {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (active_tab_ == MainTab::Player && !IsExternalMode() && ctrl && vk == 'F') {
            search_focused_ = true;
            search_expanded_ = true;
            search_select_all_ = !search_query_.empty();
            if (search_all_folders_) EnsureAllRootFoldersCachedAsync();
            UpdateImePosition();
            RebuildInteractiveRects();
            player_list_reg_.MarkDirty();
            dirty_.MarkFull();
            RenderFrame(true);
            return;
        }
        if (search_focused_ && active_tab_ == MainTab::Player) {
            if (vk == VK_RETURN) {
                if (!ime_comp_str_.empty()) {
                    for (wchar_t c : ime_comp_str_) {
                        if (c >= 0x20 && search_query_.size() < 120) search_query_.push_back(c);
                    }
                    ime_comp_str_.clear();
                }
                search_focused_ = false;
                search_expanded_ = false;
                search_select_all_ = false;
                ApplySearchFilter(true);
                RebuildInteractiveRects();
                player_list_reg_.MarkDirty();
                dirty_.MarkFull();
                RenderFrame(true);
                return;
            }
            if (vk == VK_ESCAPE) {
                bool had_q = !search_query_.empty();
                search_query_.clear();
                ime_comp_str_.clear();
                search_focused_ = false;
                search_expanded_ = false;
                search_select_all_ = false;
                if (had_q) ApplySearchFilter(true);
                RebuildInteractiveRects();
                player_list_reg_.MarkDirty();
                dirty_.MarkFull();
                RenderFrame(true);
                return;
            }
            if (vk == VK_BACK) {
                if (search_select_all_ || ctrl) {
                    search_query_.clear();
                    search_select_all_ = false;
                } else if (!search_query_.empty()) {
                    search_query_.pop_back();
                }
                ApplySearchFilter(true);
                RebuildInteractiveRects();
                player_list_reg_.MarkDirty();
                dirty_.MarkFull();
                RenderFrame(true);
                return;
            }
            if (ctrl && vk == 'A') {
                search_select_all_ = !search_query_.empty();
                player_list_reg_.MarkDirty();
                SchedulePartialRedraw(player_list_reg_.rect);
                return;
            }
            if (ctrl && vk == 'V') {
                if (OpenClipboard(hwnd_)) {
                    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
                        if (const wchar_t* txt = static_cast<const wchar_t*>(GlobalLock(h))) {
                            if (search_select_all_) { search_query_.clear(); search_select_all_ = false; }
                            for (const wchar_t* p = txt; *p && search_query_.size() < 120; ++p) {
                                if (*p >= 0x20) search_query_.push_back(*p);
                            }
                            GlobalUnlock(h);
                            ApplySearchFilter(true);
                            RebuildInteractiveRects();
                            player_list_reg_.MarkDirty();
                            dirty_.MarkFull();
                            RenderFrame(true);
                        }
                    }
                    CloseClipboard();
                }
                return;
            }
            return;
        }
        if (vk == VK_ESCAPE && (info_modal_open_ || guide_modal_open_)) {
            info_modal_open_ = false; guide_modal_open_ = false;
            dirty_.MarkFull(); RenderFrame(true); return;
        }
        if (vk == VK_ESCAPE && popup_.open) { popup_.Close(); dirty_.MarkFull(); RenderFrame(true); return; }
        if (vk == VK_ESCAPE && now_playing_open_) {
            if (np_show_detail_) { np_show_detail_ = false; dirty_.MarkFull(); RenderFrame(true); return; }
            CloseNowPlayingOverlay();
            return;
        }
        if (now_playing_open_) {
            if (vk == VK_SPACE && !IsExternalMode()) { TogglePlayPause(); dirty_.MarkFull(); RenderFrame(true); return; }
            if (vk == 'M') { ToggleMute(); return; }
            return;
        }
        if (vk == 'M') { ToggleMute(); return; }
        if (active_tab_ == MainTab::Player && !IsExternalMode()) {
            if (vk == VK_SPACE && !tracks_.empty()) TogglePlayPause();
            else if (vk == VK_RETURN && selected_track_idx_ >= 0) PlayTrackAt(selected_track_idx_);
            else if (vk == VK_BACK) NavigatePlayerBack();
            else if (vk == VK_F5 && !selected_folder_path_.empty() && viewing_playlist_idx_ < 0) ScanFolderAsync(selected_folder_path_, true);
        }
    }

    bool OnChar(wchar_t ch) {
        if (!search_focused_ || active_tab_ != MainTab::Player || IsExternalMode()) return false;
        if (ch < 0x20 || ch == 0x7F) return true;
        if (search_select_all_) {
            search_query_.clear();
            search_select_all_ = false;
        }
        if (search_query_.size() < 120) {
            search_query_.push_back(ch);
            ApplySearchFilter(true);
            UpdateImePosition();
            RebuildInteractiveRects();
            player_list_reg_.MarkDirty();
            dirty_.MarkFull();
            RenderFrame(true);
        }
        return true;
    }

    bool OnImeComposition(LPARAM lp) {
        HIMC himc = ImmGetContext(hwnd_);
        if (!himc) return false;
        bool handled = false;
        if (lp & GCS_COMPSTR) {
            LONG bytes = ImmGetCompositionStringW(himc, GCS_COMPSTR, nullptr, 0);
            if (bytes > 0) {
                std::wstring tmp(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');
                ImmGetCompositionStringW(himc, GCS_COMPSTR, tmp.data(), static_cast<DWORD>(bytes));
                ime_comp_str_ = std::move(tmp);
            } else {
                ime_comp_str_.clear();
            }
            handled = true;
        }
        if (lp & GCS_RESULTSTR) {
            LONG bytes = ImmGetCompositionStringW(himc, GCS_RESULTSTR, nullptr, 0);
            if (bytes > 0) {
                std::wstring res(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');
                ImmGetCompositionStringW(himc, GCS_RESULTSTR, res.data(), static_cast<DWORD>(bytes));
                if (search_select_all_) { search_query_.clear(); search_select_all_ = false; }
                for (wchar_t c : res) {
                    if (c >= 0x20 && search_query_.size() < 120) search_query_.push_back(c);
                }
            }
            ime_comp_str_.clear();
            ApplySearchFilter(true);
            RebuildInteractiveRects();
            handled = true;
        }
        ImmReleaseContext(hwnd_, himc);
        if (handled) {
            UpdateImePosition();
            player_list_reg_.MarkDirty();
            dirty_.MarkFull();
            RenderFrame(true);
        }
        return handled;
    }

    void UpdateImePosition() {
        if (!hwnd_ || !search_focused_) return;
        HIMC himc = ImmGetContext(hwnd_);
        if (!himc) return;
        float sc = gpu_.Scale();
        std::wstring disp = search_query_ + ime_comp_str_;
        float cw = gpu_.MeasureTextWidth(disp, gpu_.Fonts().ui_reg.Get());
        float x_dip = std::min(search_input_rect_.right - 40.0f, search_input_rect_.left + 34.0f + cw);
        float y_dip = search_input_rect_.bottom + 2.0f;
        COMPOSITIONFORM cf{};
        cf.dwStyle = CFS_POINT;
        cf.ptCurrentPos.x = static_cast<LONG>(std::round(x_dip * sc));
        cf.ptCurrentPos.y = static_cast<LONG>(std::round(y_dip * sc));
        ImmSetCompositionWindow(himc, &cf);
        ImmReleaseContext(hwnd_, himc);
    }

    static std::wstring LowerWide(const std::wstring& s) {
        std::wstring out;
        out.reserve(s.size());
        for (wchar_t c : s) out.push_back(static_cast<wchar_t>(towlower(c)));
        return out;
    }

    void EnsureAllRootFoldersCachedAsync() {
        if (!library_cache_ || indexing_search_folders_ || lib_.root_folders.size() <= 1) return;
        std::vector<std::wstring> missing;
        for (const auto& rf : lib_.root_folders) {
            if (!rf.empty() && !library_cache_->HasFolderSnapshot(rf)) {
                missing.push_back(rf);
            }
        }
        if (missing.empty()) return;
        indexing_search_folders_ = true;
        const uint64_t my_gen = search_idx_gen_->fetch_add(1) + 1;
        auto gen_ptr = search_idx_gen_;
        auto cache = library_cache_;
        std::wstring cache_path = library_cache_path_;
        bool unlim = prefs_.player_unlimited_tracks;
        HWND target = hwnd_;
        std::thread([missing = std::move(missing), cache, cache_path, unlim, gen_ptr, my_gen, target]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            bool any_dirty = false;
            for (const auto& folder : missing) {
                if (gen_ptr->load() != my_gen) return;
                std::vector<TrackInfo> tmp;
                bool hit_lim = false, dirty = false;
                int parsed = 0;
                if (cache->ScanFolderIncremental(folder, unlim, gen_ptr.get(), my_gen, tmp, hit_lim, dirty, parsed)) {
                    if (dirty) any_dirty = true;
                }
            }
            if (gen_ptr->load() != my_gen) return;
            if (any_dirty) cache->Save(cache_path);
            if (target && IsWindow(target)) {
                PostMessageW(target, WM_SEARCH_INDEX_DONE, 0, 0);
            }
        }).detach();
    }

    void ApplySearchFilter(bool reset_scroll) {
        std::vector<std::wstring> tokens;
        {
            std::wstring cur;
            for (wchar_t c : search_query_) {
                if (c == L' ' || c == L'\t' || c == L'\u3000') {
                    if (!cur.empty()) { tokens.push_back(LowerWide(cur)); cur.clear(); }
                } else {
                    cur.push_back(c);
                }
            }
            if (!cur.empty()) tokens.push_back(LowerWide(cur));
        }

        if (tokens.empty()) {
            search_active_ = false;
            tracks_ = source_tracks_;
        } else {
            search_active_ = true;
            std::vector<TrackInfo> pool;
            if (search_all_folders_ && viewing_playlist_idx_ < 0 && library_cache_) {
                std::unordered_set<std::wstring> seen;
                seen.reserve(source_tracks_.size() + 256);
                pool.reserve(source_tracks_.size() + 256);
                for (const auto& t : source_tracks_) {
                    if (seen.insert(audio_tags::NormPathKey(t.TrackId())).second) pool.push_back(t);
                }
                bool any_uncached = false;
                for (const auto& rf : lib_.root_folders) {
                    std::vector<TrackInfo> cached;
                    bool dummy_lim = false;
                    if (library_cache_->TryBuildFolderFromCache(rf, cached, dummy_lim)) {
                        for (auto& ct : cached) {
                            if (seen.insert(audio_tags::NormPathKey(ct.TrackId())).second) pool.push_back(std::move(ct));
                        }
                    } else {
                        any_uncached = true;
                    }
                }
                if (any_uncached) EnsureAllRootFoldersCachedAsync();
            } else {
                pool = source_tracks_;
            }

            tracks_.clear();
            tracks_.reserve(std::min<size_t>(pool.size(), 512));
            for (const auto& tr : pool) {
                std::wstring t_lo = LowerWide(tr.title);
                std::wstring ar_lo = LowerWide(tr.artist);
                std::wstring al_lo = LowerWide(tr.album);
                std::wstring dir_lo;
                if (search_scope_ == 0 || search_scope_ == 4) {
                    auto sl = tr.file_path.find_last_of(L"\\/");
                    dir_lo = (sl != std::wstring::npos) ? LowerWide(tr.file_path.substr(0, sl)) : LowerWide(tr.file_path);
                }
                bool match = true;
                for (const auto& tok : tokens) {
                    bool ok = false;
                    if (search_scope_ == 0) {
                        ok = (t_lo.find(tok) != std::wstring::npos) ||
                             (ar_lo.find(tok) != std::wstring::npos) ||
                             (al_lo.find(tok) != std::wstring::npos) ||
                             (dir_lo.find(tok) != std::wstring::npos);
                    } else if (search_scope_ == 1) {
                        ok = (t_lo.find(tok) != std::wstring::npos);
                    } else if (search_scope_ == 2) {
                        ok = (ar_lo.find(tok) != std::wstring::npos);
                    } else if (search_scope_ == 3) {
                        ok = (al_lo.find(tok) != std::wstring::npos);
                    } else if (search_scope_ == 4) {
                        ok = (dir_lo.find(tok) != std::wstring::npos);
                    }
                    if (!ok) { match = false; break; }
                }
                if (match) tracks_.push_back(tr);
            }
            audio_tags::LibraryMetadataCache::SortTracks(tracks_);
        }

        if (reset_scroll) {
            track_scroll_y_ = 0.0f;
            album_scroll_y_ = 0.0f;
            album_scroller_.Stop();
            track_scroller_.Stop();
            active_album_detail_ = -1;
            active_artist_detail_.clear();
            selected_track_idx_ = tracks_.empty() ? -1 : 0;
        } else if (selected_track_idx_ >= static_cast<int>(tracks_.size())) {
            selected_track_idx_ = tracks_.empty() ? -1 : static_cast<int>(tracks_.size()) - 1;
        } else if (selected_track_idx_ < 0 && !tracks_.empty()) {
            selected_track_idx_ = 0;
        }
        SyncPlayingTrackIndexFromNowPlaying();
        RebuildAlbumGroups();
    }

    void OpenComboPopup(int cid, const D2D1_RECT_F& field_rect) {
        auto items = BuildComboChoices(cid);
        if (items.empty()) return;
        popup_.open = true;
        popup_.target_id = cid;
        // Horizontal settings rows pass the exact dropdown box rect directly; stacked fields offset past 22px caption
        const bool is_settings_row = (active_tab_ == MainTab::Settings && cid >= CMB_INPUT && cid <= CMB_VU_DIAL_STYLE);
        popup_.anchor_rect = is_settings_row
            ? field_rect
            : D2D1::RectF(field_rect.left, field_rect.top + 22.0f, field_rect.right, field_rect.bottom);
        popup_.items = std::move(items);
        std::string cur = ComboCurrentValue(cid);
        popup_.selected_index = -1;
        for (size_t i = 0; i < popup_.items.size(); ++i) if (popup_.items[i].value == cur) { popup_.selected_index = static_cast<int>(i); break; }
        popup_.hover_index = popup_.selected_index;
        popup_.ComputeRect(gpu_.WidthDip(), gpu_.HeightDip());
        RenderFrame(true);
    }

    void SwitchTab(MainTab next) {
        if (IsExternalMode() && (next == MainTab::NowPlaying || next == MainTab::Player)) return;
        if (next == active_tab_) return;
        if (popup_.open) popup_.Close();
        prev_tab_ = active_tab_;
        active_tab_ = next;
        now_playing_open_ = (active_tab_ == MainTab::NowPlaying);
        if (now_playing_open_ && has_now_playing_ && lyrics_track_id_ != now_playing_track_.TrackId()) {
            RequestLyricsForCurrentTrack(false);
        }
        tab_anim_t_ = now_playing_open_ ? 1.0f : 0.0f;
        spec_pause_until_ = NowSec() + 0.20;
        ComputeLayout(false);
        header_reg_.MarkDirty();
        footer_reg_.MarkDirty();
        dirty_.MarkFull();
        UpdateAnimTimer();
        RenderFrame(true);
    }

    void ExecuteButtonAction(int id) {
        switch (id) {
            case 100: SwitchTab(MainTab::Settings); return;
            case 101: SwitchTab(MainTab::PeqDsp); return;
            case 102: SwitchTab(MainTab::Home); return;
            case 103:
                if (active_tab_ == MainTab::Player) {
                    NavigatePlayerBack();
                    return;
                }
                SwitchTab(MainTab::Player);
                return;
            case 111: SwitchTab(MainTab::NowPlaying); return;
            case 104:
                if (!active_ && IsExternalMode()) StartSession(false, "");
                return;
            case 105: StopSession(); return;
            case 106: ExportDiagnosticReportAsync(); return;
            case 107: ToggleLightMode(); return;
            case 108:
                if (active_) return; // Locked while running
                external_source_mode_ = false;
                UpdateEnvironmentStatus();
                RebuildInteractiveRects();
                header_reg_.MarkDirty(); footer_reg_.MarkDirty(); home_signal_reg_.MarkDirty(); dirty_.MarkFull(); RenderFrame(true);
                return;
            case 109:
                if (active_) return; // Locked while running
                external_source_mode_ = true;
                UpdateEnvironmentStatus();
                if (active_tab_ == MainTab::NowPlaying || active_tab_ == MainTab::Player) {
                    SwitchTab(MainTab::Home);
                } else {
                    RebuildInteractiveRects();
                    header_reg_.MarkDirty(); footer_reg_.MarkDirty(); home_signal_reg_.MarkDirty(); dirty_.MarkFull(); RenderFrame(true);
                }
                return;
            case 110: StopSession(); return;

            case 700:
            case 704:
                if (IsExternalMode()) return;
                if (active_tab_ == MainTab::NowPlaying) SwitchTab(MainTab::Player);
                else SwitchTab(MainTab::NowPlaying);
                return;
            case 701:
            case 713:
                PlayPrevNext(-1);
                if (now_playing_open_) { dirty_.MarkFull(); RenderFrame(true); }
                return;
            case 702:
            case 714:
                TogglePlayPause();
                footer_reg_.MarkDirty();
                dirty_.MarkFull();
                RenderFrame(true);
                return;
            case 703:
            case 715:
                PlayPrevNext(+1);
                if (now_playing_open_) { dirty_.MarkFull(); RenderFrame(true); }
                return;
            case 710:
                CloseNowPlayingOverlay();
                return;
            case 712:
                shuffle_ = !shuffle_;
                pending_shuffle_next_idx_ = -1;
                SyncGaplessNextToEngine();
                footer_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 716:
                repeat_mode_ = (repeat_mode_ + 1) % 3;
                pending_shuffle_next_idx_ = -1;
                SyncGaplessNextToEngine();
                footer_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 717:
                if (has_now_playing_) {
                    TogglePathFavorite(now_playing_track_.TrackId(), now_playing_track_.title);
                    dirty_.MarkFull(); RenderFrame(true);
                }
                return;
            case 718:
                np_show_spectrum_ = !np_show_spectrum_;
                if (np_show_spectrum_) np_show_vu_ = false;
                np_layout_ = nowplaying::ComputeFullscreenLayout(canvas_rect_, ui_sc_, np_show_spectrum_ || np_show_vu_, true);
                UpdateAnimTimer();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 723:
                np_show_vu_ = !np_show_vu_;
                if (np_show_vu_) np_show_spectrum_ = false;
                np_layout_ = nowplaying::ComputeFullscreenLayout(canvas_rect_, ui_sc_, np_show_spectrum_ || np_show_vu_, true);
                UpdateAnimTimer();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 719:
                np_show_detail_ = !np_show_detail_;
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 720:
                np_right_tab_ = 0;
                if (has_now_playing_ && lyrics_track_id_ != now_playing_track_.TrackId()) RequestLyricsForCurrentTrack(false);
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 721:
                np_right_tab_ = 1;
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 722:
                if (has_now_playing_) {
                    RequestLyricsForCurrentTrack(true);
                    dirty_.MarkFull(); RenderFrame(true);
                }
                return;

            // Sound Control Easy/Advanced toggle, Easy Presets, Info popups & Usage Guide
            case 800:
            case 801:
                prefs_.sound_control_mode = (id == 800 ? 0 : 1);
                SaveAllNow();
                RebuildInteractiveRects();
                home_controls_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 802:
            case 803:
            case 804:
            case 805:
            case 806:
            case 807:
            case 808:
            case 809:
                if (!stopping_) {
                    if (id >= 802 && id <= 804) prefs_.easy_load_level = id - 802;
                    else if (id >= 805 && id <= 808) prefs_.easy_sound_preset = id - 805;
                    else { prefs_.easy_load_level = 1; prefs_.easy_sound_preset = 0; }
                    guide::ApplyEasyPresetToPrefs(prefs_, dsp_, catalog_);
                    EnsureValidModulator();
                    if (active_ && !stopping_) {
                        engine_->SendCommand("1x " + prefs_.one_filter);
                        engine_->SendCommand("nx " + prefs_.nx_filter);
                        if (prefs_.IsPcm()) engine_->SendCommand("shaper " + prefs_.pcm_shaper);
                        else engine_->SendCommand("mod " + prefs_.SelectedModulator());
                    }
                    ApplyPreDspLiveNow();
                    SaveAllNow();
                    UpdateEnvironmentStatus();
                    InvalidateAllRegions();
                    RenderFrame(true);
                }
                return;
            case 810:
            case 811:
            case 812:
            case 813:
            case 814:
            case 815: {
                guide::InfoContent ic;
                if (id == 810) ic = guide::HomeSectionInfo(0, prefs_.japanese);
                else if (id == 811) ic = guide::HomeSectionInfo(1, prefs_.japanese);
                else if (id == 812) ic = guide::HomeSectionInfo(2, prefs_.japanese);
                else if (id == 813) ic = guide::FilterDetailInfo(prefs_.one_filter, prefs_.japanese);
                else if (id == 814) ic = guide::FilterDetailInfo(prefs_.nx_filter, prefs_.japanese);
                else ic = guide::ModulatorDetailInfo(prefs_.IsPcm() ? prefs_.pcm_shaper : prefs_.SelectedModulator(), prefs_.IsPcm(), prefs_.japanese);
                info_modal_title_ = std::move(ic.title);
                info_modal_body_ = std::move(ic.body);
                modal_scroll_y_ = 0.0f;
                modal_max_scroll_ = 0.0f;
                guide_modal_open_ = false;
                info_modal_open_ = true;
                dirty_.MarkFull(); RenderFrame(true);
                return;
            }
            case 820:
                info_modal_open_ = false;
                guide_modal_open_ = true;
                modal_scroll_y_ = 0.0f;
                modal_max_scroll_ = 0.0f;
                dirty_.MarkFull(); RenderFrame(true);
                return;

            // Organic Engine toggles
            case 120:
            case 122:
                if (!stopping_) {
                    prefs_.amp_enabled = !prefs_.amp_enabled;
                    prefs_.amp_voicing = prefs_.amp_enabled ? saved_amp_voicing_ : false;
                    SendAmpLive();
                    home_controls_reg_.MarkDirty();
                    home_signal_reg_.MarkDirty();
                    dirty_.MarkFull(); RenderFrame(true);
                }
                return;
            case 121:
                if (!stopping_ && prefs_.amp_enabled) {
                    prefs_.amp_voicing = !prefs_.amp_voicing;
                    saved_amp_voicing_ = prefs_.amp_voicing;
                    SendAmpLive();
                    home_controls_reg_.MarkDirty(); SchedulePartialRedraw(home_controls_reg_.rect);
                }
                return;
            case 123:
            case 124:
            case 125:
                if (!stopping_) {
                    static constexpr int kIntVals[3] = { 100, 200, 300 };
                    prefs_.amp_intensity = kIntVals[id - 123];
                    SendAmpLive();
                    home_controls_reg_.MarkDirty(); SchedulePartialRedraw(home_controls_reg_.rect);
                }
                return;

            case 301: ToggleMute(); return;
            case 310:
                dsp_.loudness_norm_enabled = !dsp_.loudness_norm_enabled;
                ApplyPreDspLiveNow();
                home_volume_reg_.MarkDirty(); home_signal_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 311:
                dsp_.loudness_norm_enabled = true;
                dsp_.loudness_norm_mode = 0;
                ApplyPreDspLiveNow();
                home_volume_reg_.MarkDirty(); home_signal_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 312:
                dsp_.loudness_norm_enabled = true;
                dsp_.loudness_norm_mode = 1;
                ApplyPreDspLiveNow();
                home_volume_reg_.MarkDirty(); home_signal_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;

            // Player actions
            case 401: PlayPrevNext(-1); return;
            case 402: TogglePlayPause(); return;
            case 403: if (active_player_session_) StopSession(); return;
            case 404: PlayPrevNext(+1); return;
            case 405: shuffle_ = !shuffle_; pending_shuffle_next_idx_ = -1; SyncGaplessNextToEngine(); footer_reg_.MarkDirty(); SchedulePartialRedraw(footer_reg_.rect); return;
            case 406: repeat_mode_ = (repeat_mode_ + 1) % 3; pending_shuffle_next_idx_ = -1; SyncGaplessNextToEngine(); footer_reg_.MarkDirty(); SchedulePartialRedraw(footer_reg_.rect); return;
            case 407: if (has_now_playing_) { TogglePathFavorite(now_playing_track_.TrackId(), now_playing_track_.title); footer_reg_.MarkDirty(); dirty_.MarkFull(); RenderFrame(true); } return;
            case 421: BrowseFiles(); return;
            case 430: lib_.left_tab = 0; lib_.Save(player_lib_path_); RebuildInteractiveRects(); header_reg_.MarkDirty(); SchedulePartialRedraw(header_reg_.rect); return;
            case 431: lib_.left_tab = 1; lib_.Save(player_lib_path_); RebuildInteractiveRects(); header_reg_.MarkDirty(); SchedulePartialRedraw(header_reg_.rect); return;
            case 432: if (lib_.left_tab == 0) BrowseFolder(); else ImportPlaylistM3u(); return;
            case 433: if (lib_.left_tab == 0) RemoveSelectedFolder(); else ExportPlaylistM3u(); return;
            case 440: lib_.view_mode = 0; active_album_detail_ = -1; lib_.Save(player_lib_path_); RebuildInteractiveRects(); player_list_reg_.MarkDirty(); SchedulePartialRedraw(player_list_reg_.rect); return;
            case 441: lib_.view_mode = 1; lib_.Save(player_lib_path_); RebuildInteractiveRects(); player_list_reg_.MarkDirty(); SchedulePartialRedraw(player_list_reg_.rect); return;
            case 442: lib_.view_mode = 2; active_artist_detail_.clear(); lib_.Save(player_lib_path_); RebuildInteractiveRects(); player_list_reg_.MarkDirty(); SchedulePartialRedraw(player_list_reg_.rect); return;
            case 443: NavigatePlayerBack(); return;
            case 450: CreateNewPlaylist(); return;
            case 451: RenameSelectedPlaylist(); return;
            case 452: DeleteSelectedPlaylist(); return;
            case 453: MoveSelectedPlaylist(-1); return;
            case 454: MoveSelectedPlaylist(+1); return;
            case 455: MoveSelectedTrackInPlaylist(-1); return;
            case 456: MoveSelectedTrackInPlaylist(+1); return;
            case 457: RemoveSelectedTrackFromPlaylist(); return;
            case 458: UndoLastFavoriteRemoval(); return;
            case 460:
                lib_.album_tile_px = std::clamp(lib_.album_tile_px - 24, 104, 260);
                lib_.Save(player_lib_path_);
                player_list_reg_.MarkDirty(); SchedulePartialRedraw(player_list_reg_.rect);
                return;
            case 461:
                lib_.album_tile_px = std::clamp(lib_.album_tile_px + 24, 104, 260);
                lib_.Save(player_lib_path_);
                player_list_reg_.MarkDirty(); SchedulePartialRedraw(player_list_reg_.rect);
                return;
            case 470: case 471: case 472: case 473: case 474:
                search_scope_ = id - 470;
                ApplySearchFilter(true);
                player_list_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 475:
                search_query_.clear();
                ime_comp_str_.clear();
                search_select_all_ = false;
                ApplySearchFilter(true);
                RebuildInteractiveRects();
                player_list_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 476:
                if (!ime_comp_str_.empty()) {
                    for (wchar_t c : ime_comp_str_) {
                        if (c >= 0x20 && search_query_.size() < 120) search_query_.push_back(c);
                    }
                    ime_comp_str_.clear();
                }
                search_focused_ = false;
                search_expanded_ = false;
                search_select_all_ = false;
                ApplySearchFilter(true);
                RebuildInteractiveRects();
                player_list_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            case 477:
                search_all_folders_ = !search_all_folders_;
                if (search_all_folders_) EnsureAllRootFoldersCachedAsync();
                ApplySearchFilter(true);
                player_list_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;

            // Settings & About actions
            case 501: if (!active_ && engine_) engine_->ScanDevicesAsync(); return;
            case 515: if (!active_) RegisterVirtualDriverElevated(); return;
            case 502: if (!active_) { prefs_.safe_headroom = !prefs_.safe_headroom; SaveAllNow(); InvalidateAllRegions(); RenderFrame(true); } return;
            case 503: if (!active_) { prefs_.cuda = !prefs_.cuda; SaveAllNow(); InvalidateAllRegions(); RenderFrame(true); } return;
            case 504: prefs_.japanese = !prefs_.japanese; SaveAllNow(); UpdateEnvironmentStatus(); InvalidateAllRegions(); RenderFrame(true); return;
            case 505: if (!active_) { prefs_.auto_reconnect = !prefs_.auto_reconnect; SaveAllNow(); settings_engine_reg_.MarkDirty(); SchedulePartialRedraw(settings_engine_reg_.rect); } return;
            case 506: prefs_.auto_start = !prefs_.auto_start; SaveAllNow(); settings_engine_reg_.MarkDirty(); SchedulePartialRedraw(settings_engine_reg_.rect); return;
            case 516: prefs_.gapless_playback = !prefs_.gapless_playback; SaveAllNow(); SyncGaplessNextToEngine(); settings_engine_reg_.MarkDirty(); SchedulePartialRedraw(settings_engine_reg_.rect); return;
            case 507:
                prefs_.player_unlimited_tracks = !prefs_.player_unlimited_tracks;
                SaveAllNow();
                if (!selected_folder_path_.empty() && viewing_playlist_idx_ < 0) {
                    ScanFolderAsync(selected_folder_path_, true);
                }
                settings_engine_reg_.MarkDirty();
                SchedulePartialRedraw(settings_engine_reg_.rect);
                return;
            case 508: if (!active_) { prefs_.pcm_integer_multiple = !prefs_.pcm_integer_multiple; SaveAllNow(); settings_engine_reg_.MarkDirty(); SchedulePartialRedraw(settings_engine_reg_.rect); } return;
            case 509: ToggleLightMode(); return;
            case 530:
                settings_compat_open_ = !settings_compat_open_;
                RebuildInteractiveRects();
                settings_io_reg_.MarkDirty();
                settings_engine_reg_.MarkDirty();
                dirty_.MarkFull();
                RenderFrame(true);
                return;
            case 531: SetLightMode(false); return;
            case 532: SetLightMode(true); return;
            case 533: if (!prefs_.japanese) { prefs_.japanese = true; SaveAllNow(); UpdateEnvironmentStatus(); RebuildInteractiveRects(); InvalidateAllRegions(); RenderFrame(true); } return;
            case 534: if (prefs_.japanese) { prefs_.japanese = false; SaveAllNow(); UpdateEnvironmentStatus(); RebuildInteractiveRects(); InvalidateAllRegions(); RenderFrame(true); } return;
            case 540: case 541: case 542: case 543: {
                int cidx = id - 540;
                settings_active_cat_ = cidx;
                settings_cat_manual_ = true;
                settings_scroller_.Stop();
                settings_scroll_y_ = std::clamp(settings_sec_offsets_[cidx], 0.0f, settings_max_scroll_);
                RebuildInteractiveRects();
                settings_io_reg_.MarkDirty();
                settings_engine_reg_.MarkDirty();
                dirty_.MarkFull();
                RenderFrame(true);
                return;
            }
            case 510: settings_subtab_ = 0; ComputeLayout(false); InvalidateAllRegions(); RenderFrame(true); return;
            case 511: settings_subtab_ = 1; ComputeLayout(false); InvalidateAllRegions(); RenderFrame(true); return;
            case 520: ShellExecuteW(hwnd_, L"open", L"https://hamu-aurallis.booth.pm/", nullptr, nullptr, SW_SHOWNORMAL); return;
            case 521: ShellExecuteW(hwnd_, L"open", L"https://github.com/hamu-Aurallis/AurallisCore", nullptr, nullptr, SW_SHOWNORMAL); return;
            case 522: CheckUpdatesAsync(false); return;
            case 523: TriggerUpdateApplyOrOpenReleases(); return;
            case 524: prefs_.check_updates_on_startup = !prefs_.check_updates_on_startup; SaveAllNow(); about_reg_.MarkDirty(); SchedulePartialRedraw(about_reg_.rect); return;

            // PEQ / DSP actions
            case 600:
            case 602: {
                bool on = !dsp_.HasActiveSpatial();
                if (on) {
                    if (dsp_.spatial_preset == "off" || dsp_.spatial_preset.empty()) dsp_.ApplySpatialPreset("room");
                    else { dsp_.spatial_enabled = true; if (dsp_.spatial_mix < 1.0) dsp_.spatial_mix = 100.0; }
                } else {
                    dsp_.spatial_enabled = false;
                }
                ApplyPreDspLiveNow();
                RebuildInteractiveRects();
                dsp_spatial_reg_.MarkDirty(); dsp_stage_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
                return;
            }
            case 601: dsp_.spatial_before_peq = !dsp_.spatial_before_peq; ApplyPreDspLiveNow(); dsp_spatial_reg_.MarkDirty(); SchedulePartialRedraw(dsp_spatial_reg_.rect); return;
            case 603: BrowseBrirWav(); return;
            case 604: dsp_.spatial_brir_path.clear(); if (dsp_.spatial_hrtf == "external") dsp_.spatial_hrtf = "kemar"; ApplyPreDspLiveNow(); RebuildInteractiveRects(); dsp_spatial_reg_.MarkDirty(); SchedulePartialRedraw(dsp_spatial_reg_.rect); return;
            case 610: dsp_.peq_enabled = !dsp_.peq_enabled; ApplyPreDspLiveNow(); dsp_peq_reg_.MarkDirty(); SchedulePartialRedraw(dsp_peq_reg_.rect); return;
            case 617: RenameActivePeqSlot(); return;
            case 611: ImportPeqTxt(); return;
            case 612: ExportPeqTxt(); return;
            case 613: dsp_.ActiveSlot().Reset(dsp_.active_peq_slot); ApplyPreDspLiveNow(); dsp_peq_reg_.MarkDirty(); SchedulePartialRedraw(dsp_peq_reg_.rect); return;
            case 614: dsp_.ActiveSlot().preamp_db = dsp_.ActiveSlot().ComputeRecommendedPreampDb(); ApplyPreDspLiveNow(); dsp_peq_reg_.MarkDirty(); SchedulePartialRedraw(dsp_peq_reg_.rect); return;
            case 615: peq_bank_ = 0; RebuildInteractiveRects(); dsp_peq_reg_.MarkDirty(); SchedulePartialRedraw(dsp_peq_reg_.rect); return;
            case 616: peq_bank_ = 1; RebuildInteractiveRects(); dsp_peq_reg_.MarkDirty(); SchedulePartialRedraw(dsp_peq_reg_.rect); return;
            case 640: dsp_.crossfeed_mode = (dsp_.crossfeed_mode == 1) ? 0 : 1; ApplyPreDspLiveNow(); dsp_stage_reg_.MarkDirty(); SchedulePartialRedraw(dsp_stage_reg_.rect); return;
            case 641: dsp_.invert_polarity = !dsp_.invert_polarity; ApplyPreDspLiveNow(); dsp_stage_reg_.MarkDirty(); SchedulePartialRedraw(dsp_stage_reg_.rect); return;
            case 642: dsp_.nos_sinc_comp = !dsp_.nos_sinc_comp; ApplyPreDspLiveNow(); dsp_stage_reg_.MarkDirty(); SchedulePartialRedraw(dsp_stage_reg_.rect); return;
            case 643: dsp_.loudness_enabled = !dsp_.loudness_enabled; ApplyPreDspLiveNow(); dsp_loud_reg_.MarkDirty(); SchedulePartialRedraw(dsp_loud_reg_.rect); return;
            case 644: dsp_.conv_enabled = !dsp_.conv_enabled; ApplyPreDspLiveNow(); dsp_conv_reg_.MarkDirty(); SchedulePartialRedraw(dsp_conv_reg_.rect); return;
            case 645: BrowseConvWav(); return;
            case 646: dsp_.conv_path.clear(); dsp_.conv_enabled = false; ApplyPreDspLiveNow(); dsp_conv_reg_.MarkDirty(); SchedulePartialRedraw(dsp_conv_reg_.rect); return;
        }
        if (id >= 620 && id < 626) {
            int bidx = peq_bank_ * 6 + (id - 620);
            selected_peq_band_ = bidx;
            dsp_.ActiveSlot().bands[static_cast<size_t>(bidx)].enabled = !dsp_.ActiveSlot().bands[static_cast<size_t>(bidx)].enabled;
            ApplyPreDspLiveNow();
            dsp_peq_reg_.MarkDirty(); SchedulePartialRedraw(dsp_peq_reg_.rect);
        } else if (id >= 630 && id < 636) {
            int col = id - 630;
            int bidx = peq_bank_ * 6 + col;
            selected_peq_band_ = bidx;
            pending_peq_type_band_ = bidx;
            auto items = BuildComboChoices(CMB_PEQ_BAND_TYPE);
            popup_.open = true;
            popup_.target_id = CMB_PEQ_BAND_TYPE;
            popup_.anchor_rect = peq_band_type_rect_[static_cast<size_t>(col)];
            popup_.items = std::move(items);
            const std::string& cur = dsp_.ActiveSlot().bands[static_cast<size_t>(bidx)].type;
            popup_.selected_index = 0;
            for (size_t i = 0; i < popup_.items.size(); ++i) {
                if (popup_.items[i].value == cur) { popup_.selected_index = static_cast<int>(i); break; }
            }
            popup_.hover_index = popup_.selected_index;
            popup_.ComputeRect(gpu_.WidthDip(), gpu_.HeightDip());
            dsp_peq_reg_.MarkDirty();
            RenderFrame(true);
        }
    }

    // =========================================================================
    // Player Library, Albums, Artists, Playlists & File Dialogs
    // =========================================================================
    bool NavigatePlayerBack() {
        if (active_tab_ != MainTab::Player) return false;
        if (lib_.view_mode == 0 && active_album_detail_ >= 0) {
            active_album_detail_ = -1;
            track_scroller_.Stop();
            RebuildInteractiveRects();
            player_list_reg_.MarkDirty(); SchedulePartialRedraw(player_list_reg_.rect);
            return true;
        }
        if (lib_.view_mode == 2 && !active_artist_detail_.empty()) {
            active_artist_detail_.clear();
            track_scroller_.Stop();
            RebuildInteractiveRects();
            player_list_reg_.MarkDirty(); SchedulePartialRedraw(player_list_reg_.rect);
            return true;
        }
        return false;
    }

    void RebuildAlbumGroups() {
        thumb_loader_.ClearQueue();
        albums_.clear();
        artists_.clear();
        std::map<std::wstring, size_t> amap;
        std::map<std::wstring, int> artmap;
        for (int i = 0; i < static_cast<int>(tracks_.size()); ++i) {
            const auto& t = tracks_[static_cast<size_t>(i)];
            std::wstring alb = t.album;
            if (alb.empty()) {
                std::wstring inf_a, inf_art;
                audio_tags::InferAlbumAndArtistFromPath(t.file_path, L"", inf_a, inf_art);
                alb = inf_a.empty() ? std::filesystem::path(t.file_path).parent_path().filename().wstring() : inf_a;
            }
            if (alb.empty()) alb = L"Unknown Album";
            std::wstring art = t.artist.empty() ? L"Unknown Artist" : t.artist;
            bool hr = t.IsHiRes();
            bool dsd = t.IsDsd();
            auto it = amap.find(alb);
            if (it == amap.end()) {
                amap[alb] = albums_.size();
                albums_.push_back({ alb, art, t.file_path, { i }, hr, dsd });
            } else {
                albums_[it->second].track_indices.push_back(i);
                if (hr) albums_[it->second].is_hires = true;
                if (dsd) albums_[it->second].is_dsd = true;
            }
            artmap[art]++;
        }
        for (auto& kv : artmap) artists_.push_back(kv);
    }

    ID2D1Bitmap* GetCachedThumbByKey(const std::wstring& key, const std::vector<std::wstring>& cands) {
        if (key.empty()) return nullptr;
        if (thumb_cache_epoch_ != gpu_.DeviceEpoch()) {
            thumb_cache_.clear();
            thumb_cache_order_.clear();
            thumb_cache_epoch_ = gpu_.DeviceEpoch();
        }
        auto it = thumb_cache_.find(key);
        if (it != thumb_cache_.end()) return it->second.Get();
        std::vector<std::wstring> req = cands;
        if (req.empty()) req.push_back(key);
        thumb_loader_.Request(key, std::move(req));
        return nullptr;
    }

    // 100% NON-BLOCKING O(1) GPU cache lookup (ZERO disk I/O or WIC decode on the UI scroll thread!)
    ID2D1Bitmap* GetCachedAlbumThumb(const audio_tags::AlbumGroup& ag) {
        std::vector<std::wstring> cands;
        cands.reserve(3);
        for (size_t k = 0; k < ag.track_indices.size() && cands.size() < 3; ++k) {
            int ti = ag.track_indices[k];
            if (ti >= 0 && ti < static_cast<int>(tracks_.size())) {
                cands.push_back(tracks_[static_cast<size_t>(ti)].file_path);
            }
        }
        if (cands.empty() && !ag.cover_track_path.empty()) cands.push_back(ag.cover_track_path);
        return GetCachedThumbByKey(ag.cover_track_path, cands);
    }

    void ProcessReadyThumbs() {
        std::vector<DecodedThumb> ready;
        thumb_loader_.PopReady(ready);
        if (ready.empty()) return;
        if (thumb_cache_epoch_ != gpu_.DeviceEpoch()) {
            thumb_cache_.clear();
            thumb_cache_order_.clear();
            thumb_cache_epoch_ = gpu_.DeviceEpoch();
        }
        for (auto& dt : ready) {
            ComPtr<ID2D1Bitmap> bmp;
            if (!dt.pixels.empty() && dt.width > 0 && dt.height > 0) {
                bmp = gpu_.CreateBitmapFromPbgra(dt.pixels.data(), dt.width, dt.height);
            }
            if (thumb_cache_.find(dt.key) == thumb_cache_.end()) {
                thumb_cache_order_.push_back(dt.key);
                // Generous 600-album FIFO/LRU eviction (never nukes the whole cache!)
                while (thumb_cache_order_.size() > 600) {
                    thumb_cache_.erase(thumb_cache_order_.front());
                    thumb_cache_order_.pop_front();
                }
            }
            thumb_cache_[dt.key] = bmp; // Stores nullptr sentinel for artless albums so they are never re-read!
        }
        // Refresh player list (and Fullscreen Now Playing queue thumbnails!)
        if (now_playing_open_ && np_right_tab_ == 1) {
            dirty_.MarkFull();
            RenderFrame(true);
        } else if (active_tab_ == MainTab::Player) {
            player_list_reg_.MarkDirty();
            SchedulePartialRedraw(player_list_reg_.rect);
        }
    }

    std::vector<int> CurrentVisibleTrackIndices() const {
        std::vector<int> out;
        if (lib_.view_mode == 0 && active_album_detail_ >= 0 && active_album_detail_ < static_cast<int>(albums_.size())) {
            return albums_[static_cast<size_t>(active_album_detail_)].track_indices;
        }
        if (lib_.view_mode == 2 && !active_artist_detail_.empty()) {
            for (int i = 0; i < static_cast<int>(tracks_.size()); ++i) {
                std::wstring art = tracks_[static_cast<size_t>(i)].artist.empty() ? L"Unknown Artist" : tracks_[static_cast<size_t>(i)].artist;
                if (art == active_artist_detail_) out.push_back(i);
            }
            return out;
        }
        out.resize(tracks_.size());
        for (size_t i = 0; i < tracks_.size(); ++i) out[i] = static_cast<int>(i);
        return out;
    }

    std::vector<TrackListRow> BuildCurrentTrackRows() const {
        std::vector<int> vis = CurrentVisibleTrackIndices();
        std::vector<TrackListRow> out;
        out.reserve(vis.size() + 32);
        // Show album section subheaders in Tracks view and Artist detail view (like legacy PlayerPanel)
        bool group_by_album = (viewing_playlist_idx_ < 0) && !(lib_.view_mode == 0 && active_album_detail_ >= 0);
        if (!group_by_album) {
            int ord = 1;
            float cy = 0.0f;
            for (int ti : vis) {
                TrackListRow r;
                r.is_header = false;
                r.track_idx = ti;
                r.track_ord = ord++;
                r.y_top = cy;
                r.height = 34.0f;
                cy += r.height;
                out.push_back(std::move(r));
            }
            return out;
        }
        std::wstring cur_album;
        size_t hdr_pos = std::wstring::npos;
        int ord_in_album = 1;
        float cy = 0.0f;
        for (int ti : vis) {
            const auto& t = tracks_[static_cast<size_t>(ti)];
            std::wstring alb = t.album;
            if (alb.empty()) {
                std::wstring inf_a, inf_art;
                audio_tags::InferAlbumAndArtistFromPath(t.file_path, L"", inf_a, inf_art);
                alb = inf_a.empty() ? std::filesystem::path(t.file_path).parent_path().filename().wstring() : inf_a;
            }
            if (alb.empty()) alb = L"Unknown Album";
            if (hdr_pos == std::wstring::npos || alb != cur_album) {
                cur_album = alb;
                ord_in_album = 1;
                TrackListRow hdr;
                hdr.is_header = true;
                hdr.album_title = alb;
                hdr.artist_name = t.artist;
                hdr.cover_track_path = t.file_path;
                hdr.cover_cands.push_back(t.file_path);
                hdr.track_count = 0;
                hdr.is_hires = t.IsHiRes();
                hdr.is_dsd = t.IsDsd();
                hdr.y_top = cy;
                hdr.height = 76.0f; // Spacious 76 DIP header to hold 62x62 album jacket cleanly!
                cy += hdr.height;
                hdr_pos = out.size();
                out.push_back(std::move(hdr));
            } else if (out[hdr_pos].cover_cands.size() < 3) {
                out[hdr_pos].cover_cands.push_back(t.file_path);
            }
            out[hdr_pos].track_count++;
            if (t.IsHiRes()) out[hdr_pos].is_hires = true;
            if (t.IsDsd()) out[hdr_pos].is_dsd = true;
            TrackListRow r;
            r.is_header = false;
            r.track_idx = ti;
            r.track_ord = (t.track_number > 0) ? t.track_number : ord_in_album;
            r.y_top = cy;
            r.height = 34.0f;
            cy += r.height;
            ++ord_in_album;
            out.push_back(std::move(r));
        }
        return out;
    }

    static bool HasImmediateSubDirs(const std::wstring& dir_path) {
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(dir_path, std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (ec) { ec.clear(); continue; }
            if (entry.is_directory(ec)) {
                DWORD attr = GetFileAttributesW(entry.path().c_str());
                if (attr != INVALID_FILE_ATTRIBUTES && (attr & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
                return true;
            }
        }
        return false;
    }

    void RebuildFolderTree() {
        folder_tree_.clear();
        for (const auto& rf : lib_.root_folders) {
            std::wstring lbl = std::filesystem::path(rf).filename().wstring();
            if (lbl.empty()) lbl = rf;
            FolderTreeNode nd;
            nd.path = rf;
            nd.label = lbl;
            nd.depth = 0;
            nd.expanded = false;
            nd.has_children = HasImmediateSubDirs(rf);
            nd.probed = true;
            folder_tree_.push_back(std::move(nd));
        }
        folder_tree_scroll_y_ = 0.0f;
        header_reg_.MarkDirty();
    }

    // Expand parent folder nodes cleanly down to `target_path` without ever adding child folders as root!
    void ExpandTreeToPath(const std::wstring& target_path) {
        if (target_path.empty()) return;
        std::wstring norm_target = audio_tags::PlayerLibraryData::NormPathKey(target_path);
        while (!norm_target.empty() && norm_target.back() == L'\\') norm_target.pop_back();
        for (int pass = 0; pass < 8; ++pass) {
            bool expanded_any = false;
            for (int i = 0; i < static_cast<int>(folder_tree_.size()); ++i) {
                std::wstring np = audio_tags::PlayerLibraryData::NormPathKey(folder_tree_[static_cast<size_t>(i)].path);
                while (!np.empty() && np.back() == L'\\') np.pop_back();
                if (np == norm_target) return;
                if (norm_target.size() > np.size() && norm_target.compare(0, np.size(), np) == 0 && norm_target[np.size()] == L'\\') {
                    if (folder_tree_[static_cast<size_t>(i)].has_children && !folder_tree_[static_cast<size_t>(i)].expanded) {
                        ToggleFolderTreeNode(i);
                        expanded_any = true;
                        break;
                    }
                }
            }
            if (!expanded_any) break;
        }
    }

    D2D1_RECT_F EffectiveTrackListClip() const {
        D2D1_RECT_F clip = player_list_view_rect_;
        if (lib_.view_mode == 0 && active_album_detail_ >= 0 && active_album_detail_ < static_cast<int>(albums_.size())) {
            float left_w = std::clamp(theme::RectW(clip) * 0.25f, 200.0f, 270.0f);
            return D2D1::RectF(clip.left + left_w + 20.0f, clip.top, clip.right, clip.bottom);
        }
        return clip;
    }

    // Draggable Scrollbar helpers for Player Library (Albums / Tracks / Artists)
    bool GetListScrollbarMetrics(D2D1_RECT_F& track_rect, float& view_h, float& total_h, float& scroll_y, float& max_s) const {
        D2D1_RECT_F clip = EffectiveTrackListClip();
        view_h = std::max(1.0f, theme::RectH(clip));
        track_rect = D2D1::RectF(clip.right - 13.0f, clip.top + 2.0f, clip.right, clip.bottom - 2.0f);
        if (lib_.view_mode == 0 && active_album_detail_ < 0) {
            float cw = theme::RectW(clip) - 10.0f;
            float target_tile = static_cast<float>(std::clamp(lib_.album_tile_px, 104, 260));
            int cols = std::max(2, static_cast<int>(std::floor(cw / target_tile)));
            float gap_x = 20.0f, gap_y = 24.0f;
            float tile_w = (cw - gap_x * static_cast<float>(cols - 1)) / static_cast<float>(cols);
            float row_pitch = (tile_w + 46.0f) + gap_y;
            int rows = (static_cast<int>(albums_.size()) + cols - 1) / cols;
            total_h = std::max(0.0f, rows * row_pitch - gap_y);
            max_s = std::max(0.0f, total_h - view_h);
            scroll_y = std::clamp(album_scroll_y_, 0.0f, max_s);
        } else if (lib_.view_mode == 2 && active_artist_detail_.empty()) {
            total_h = static_cast<float>(artists_.size()) * 34.0f;
            max_s = std::max(0.0f, total_h - view_h);
            scroll_y = std::clamp(track_scroll_y_, 0.0f, max_s);
        } else {
            auto rows = BuildCurrentTrackRows();
            total_h = rows.empty() ? 0.0f : (rows.back().y_top + rows.back().height);
            max_s = std::max(0.0f, total_h - view_h);
            scroll_y = std::clamp(track_scroll_y_, 0.0f, max_s);
        }
        return max_s > 1.0f;
    }

    bool IsPointOverListScrollbar(float mx, float my) const {
        D2D1_RECT_F tr{}; float vh = 0, th = 0, sy = 0, ms = 0;
        if (!GetListScrollbarMetrics(tr, vh, th, sy, ms)) return false;
        return theme::PtInRectF(mx, my, tr);
    }

    D2D1_RECT_F GetListScrollbarThumbRect() const {
        D2D1_RECT_F tr{}; float vh = 0, th = 0, sy = 0, ms = 0;
        if (!GetListScrollbarMetrics(tr, vh, th, sy, ms)) return D2D1::RectF(0, 0, 0, 0);
        float tr_h = std::max(1.0f, theme::RectH(tr));
        float bar_h = std::max(30.0f, tr_h * (vh / std::max(1.0f, th)));
        float bar_y = tr.top + (sy / ms) * (tr_h - bar_h);
        return D2D1::RectF(tr.left, bar_y, tr.right, bar_y + bar_h);
    }

    void UpdateListScrollFromThumbTop(float thumb_top_y) {
        D2D1_RECT_F tr{}; float vh = 0, th = 0, sy = 0, ms = 0;
        if (!GetListScrollbarMetrics(tr, vh, th, sy, ms)) return;
        float tr_h = std::max(1.0f, theme::RectH(tr));
        float bar_h = std::max(30.0f, tr_h * (vh / std::max(1.0f, th)));
        float avail = std::max(1.0f, tr_h - bar_h);
        float ratio = std::clamp((thumb_top_y - tr.top) / avail, 0.0f, 1.0f);
        if (lib_.view_mode == 0 && active_album_detail_ < 0) {
            album_scroller_.Stop();
            album_scroll_y_ = ratio * ms;
        } else {
            track_scroller_.Stop();
            track_scroll_y_ = ratio * ms;
        }
        player_list_reg_.MarkDirty();
        SchedulePartialRedraw(player_list_reg_.rect);
    }

    void ToggleFolderTreeNode(int idx) {
        if (idx < 0 || idx >= static_cast<int>(folder_tree_.size())) return;
        auto& node = folder_tree_[static_cast<size_t>(idx)];
        if (!node.has_children) return;
        if (node.expanded) {
            node.expanded = false;
            int my_depth = node.depth;
            size_t erase_from = static_cast<size_t>(idx + 1);
            size_t erase_to = erase_from;
            while (erase_to < folder_tree_.size() && folder_tree_[erase_to].depth > my_depth) ++erase_to;
            if (erase_to > erase_from) {
                folder_tree_.erase(folder_tree_.begin() + static_cast<std::ptrdiff_t>(erase_from),
                                   folder_tree_.begin() + static_cast<std::ptrdiff_t>(erase_to));
            }
        } else {
            node.expanded = true;
            int child_depth = node.depth + 1;
            std::wstring parent_path = node.path;
            std::vector<FolderTreeNode> children;
            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator(parent_path, std::filesystem::directory_options::skip_permission_denied, ec)) {
                if (ec) { ec.clear(); continue; }
                if (!entry.is_directory(ec)) continue;
                DWORD attr = GetFileAttributesW(entry.path().c_str());
                if (attr != INVALID_FILE_ATTRIBUTES && (attr & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
                FolderTreeNode ch;
                ch.path = entry.path().wstring();
                ch.label = entry.path().filename().wstring();
                ch.depth = child_depth;
                ch.expanded = false;
                ch.has_children = HasImmediateSubDirs(ch.path);
                ch.probed = true;
                children.push_back(std::move(ch));
            }
            std::sort(children.begin(), children.end(), [](const FolderTreeNode& a, const FolderTreeNode& b) {
                return _wcsicmp(a.label.c_str(), b.label.c_str()) < 0;
            });
            if (!children.empty()) {
                folder_tree_.insert(folder_tree_.begin() + static_cast<std::ptrdiff_t>(idx + 1),
                                    std::make_move_iterator(children.begin()),
                                    std::make_move_iterator(children.end()));
            }
        }
        header_reg_.MarkDirty();
        SchedulePartialRedraw(header_reg_.rect);
    }

    int HitTestSideRow(float mx, float my) const {
        if (IsExternalMode()) return -1;
        if (!theme::PtInRectF(mx, my, pl_side_list_rect_)) return -1;
        if (lib_.left_tab == 0) {
            int idx = static_cast<int>(std::floor((my - (pl_side_list_rect_.top + 2.0f) + folder_tree_scroll_y_) / 28.0f));
            return (idx >= 0 && idx < static_cast<int>(folder_tree_.size())) ? idx : -1;
        }
        int idx = static_cast<int>(std::floor((my - (pl_side_list_rect_.top + 2.0f) + playlist_scroll_y_) / 32.0f));
        return (idx >= 0 && idx < static_cast<int>(lib_.playlists.size())) ? idx : -1;
    }

    // sub_out: 0=tile body, 1=top-left ⋮ menu, 2=top-right ♡ favorite, 3=bottom-right Play FAB
    int HitTestAlbumTile(float mx, float my, int* sub_out = nullptr, D2D1_RECT_F* anchor_out = nullptr) const {
        if (sub_out) *sub_out = 0;
        D2D1_RECT_F clip = player_list_view_rect_;
        if (!theme::PtInRectF(mx, my, clip)) return -1;
        float cw = theme::RectW(clip) - 10.0f;
        float target_tile = static_cast<float>(std::clamp(lib_.album_tile_px, 104, 260));
        int cols = std::max(2, static_cast<int>(std::floor(cw / target_tile)));
        float gap_x = 20.0f, gap_y = 24.0f;
        float tile_w = (cw - gap_x * static_cast<float>(cols - 1)) / static_cast<float>(cols);
        float tile_h = tile_w + 46.0f;
        float row_pitch = tile_h + gap_y;
        int c = static_cast<int>(std::floor((mx - clip.left) / (tile_w + gap_x)));
        int r = static_cast<int>(std::floor((my - clip.top + album_scroll_y_) / row_pitch));
        if (c < 0 || c >= cols || r < 0) return -1;
        float tx = clip.left + c * (tile_w + gap_x);
        float ty = clip.top + r * row_pitch - album_scroll_y_;
        if (mx > tx + tile_w || my > ty + tile_h) return -1;
        int idx = r * cols + c;
        if (idx < 0 || idx >= static_cast<int>(albums_.size())) return -1;

        D2D1_RECT_F ar = D2D1::RectF(tx, ty, tx + tile_w, ty + tile_w);
        D2D1_RECT_F menu_r = D2D1::RectF(ar.left + 2.0f, ar.top + 2.0f, ar.left + 32.0f, ar.top + 32.0f);
        D2D1_RECT_F fav_r  = D2D1::RectF(ar.right - 32.0f, ar.top + 2.0f, ar.right - 2.0f, ar.top + 32.0f);
        D2D1_RECT_F play_r = D2D1::RectF(ar.right - 40.0f, ar.bottom - 40.0f, ar.right - 4.0f, ar.bottom - 4.0f);
        if (sub_out) {
            if (theme::PtInRectF(mx, my, menu_r)) {
                *sub_out = 1;
                if (anchor_out) *anchor_out = menu_r;
            } else if (theme::PtInRectF(mx, my, fav_r)) {
                *sub_out = 2;
                if (anchor_out) *anchor_out = fav_r;
            } else if (theme::PtInRectF(mx, my, play_r)) {
                *sub_out = 3;
                if (anchor_out) *anchor_out = play_r;
            }
        }
        return idx;
    }

    // sub_out: 0=row body, 1=♡ favorite, 2=⋮ playlist menu
    int HitTestTrackRow(float mx, float my, int* sub_out = nullptr, D2D1_RECT_F* anchor_out = nullptr) const {
        if (sub_out) *sub_out = 0;
        D2D1_RECT_F clip = EffectiveTrackListClip();
        if (!theme::PtInRectF(mx, my, clip)) return -1;
        if (!sub_out) {
            // Artist list (uniform 34 DIP rows)
            int r = static_cast<int>(std::floor((my - clip.top + track_scroll_y_) / 34.0f));
            return r >= 0 ? r : -1;
        }
        auto rows = BuildCurrentTrackRows();
        float content_y = (my - clip.top) + track_scroll_y_;
        int hit = -1;
        for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
            if (content_y >= rows[static_cast<size_t>(r)].y_top &&
                content_y < rows[static_cast<size_t>(r)].y_top + rows[static_cast<size_t>(r)].height) {
                hit = r;
                break;
            }
        }
        if (hit < 0 || rows[static_cast<size_t>(hit)].is_header) return -1;
        float view_h = theme::RectH(clip);
        float total_h = rows.empty() ? 0.0f : (rows.back().y_top + rows.back().height);
        float max_s = std::max(0.0f, total_h - view_h);
        float right_e = clip.right - (max_s > 1.0f ? 14.0f : 2.0f);
        float ry = clip.top + rows[static_cast<size_t>(hit)].y_top - track_scroll_y_;
        float rh = rows[static_cast<size_t>(hit)].height;
        D2D1_RECT_F fav_r  = D2D1::RectF(right_e - 54.0f, ry + 1.0f, right_e - 26.0f, ry + rh - 1.0f);
        D2D1_RECT_F menu_r = D2D1::RectF(right_e - 26.0f, ry + 1.0f, right_e, ry + rh - 1.0f);
        if (theme::PtInRectF(mx, my, fav_r)) {
            *sub_out = 1;
            if (anchor_out) *anchor_out = fav_r;
        } else if (theme::PtInRectF(mx, my, menu_r)) {
            *sub_out = 2;
            if (anchor_out) *anchor_out = menu_r;
        }
        return hit;
    }

    void OnSideRowClicked(int idx, float mx = -1.0f, bool dbl = false) {
        if (lib_.left_tab == 0 && idx >= 0 && idx < static_cast<int>(folder_tree_.size())) {
            const auto& nd = folder_tree_[static_cast<size_t>(idx)];
            float indent = 6.0f + std::min(nd.depth, 5) * 12.0f;
            float chev_left = pl_side_list_rect_.left + indent - 4.0f;
            float chev_right = chev_left + 16.0f;
            if (nd.has_children && (dbl || (mx >= chev_left && mx <= chev_right))) {
                ToggleFolderTreeNode(idx);
                return;
            }
            // Double-click on a folder row already ran single-click selection on the first click;
            // never trigger a redundant second folder scan!
            if (dbl) return;
            if (idx >= static_cast<int>(folder_tree_.size())) return;
            std::wstring path = folder_tree_[static_cast<size_t>(idx)].path;
            const bool already_loaded = (viewing_playlist_idx_ < 0) &&
                                        !loaded_folder_path_.empty() &&
                                        (audio_tags::NormPathKey(loaded_folder_path_) == audio_tags::NormPathKey(path));
            selected_folder_path_ = path;
            selected_folder_idx_ = idx;
            viewing_playlist_idx_ = -1;
            prefs_.last_player_folder = theme::WideToUtf8(path);
            SaveAllNow();
            if (active_tab_ != MainTab::Player) SwitchTab(MainTab::Player);
            else { RebuildInteractiveRects(); header_reg_.MarkDirty(); }
            if (!already_loaded) {
                search_query_.clear();
                search_active_ = false;
                search_expanded_ = false;
                search_focused_ = false;
                ime_comp_str_.clear();
                ScanFolderAsync(path);
            }
        } else if (lib_.left_tab == 1 && idx >= 0 && idx < static_cast<int>(lib_.playlists.size())) {
            if (dbl) return;
            search_query_.clear();
            search_active_ = false;
            search_expanded_ = false;
            search_focused_ = false;
            ime_comp_str_.clear();
            selected_playlist_idx_ = idx;
            viewing_playlist_idx_ = idx;
            LoadPlaylistIntoTracks(idx);
            lib_.view_mode = 1;
            if (active_tab_ != MainTab::Player) SwitchTab(MainTab::Player);
            RebuildInteractiveRects();
            player_list_reg_.MarkDirty(); header_reg_.MarkDirty();
            dirty_.MarkFull(); RenderFrame(true);
        }
    }

    void LoadPlaylistIntoTracks(int pl_idx) {
        if (pl_idx < 0 || pl_idx >= static_cast<int>(lib_.playlists.size())) return;
        const uint64_t my_gen = scan_gen_->fetch_add(1) + 1;
        loaded_folder_path_.clear();
        scanning_folder_path_.clear();

        const auto& pl = lib_.playlists[static_cast<size_t>(pl_idx)];
        const std::wstring label = (pl_idx == 0 || pl.is_favorites) ? T(L"お気に入り", L"Favorites") : pl.name;
        const std::vector<std::wstring> track_ids = pl.tracks;

        // Instant pass from in-memory metadata cache (0 disk I/O -> instant display!)
        source_tracks_.clear();
        source_tracks_.reserve(track_ids.size());
        size_t missing_cnt = 0;
        for (const auto& id : track_ids) {
            TrackInfo tr;
            if (library_cache_->TryLookupTrackIdInMemory(id, tr)) {
                source_tracks_.push_back(std::move(tr));
            } else {
                ++missing_cnt;
            }
        }
        folder_label_ = label;
        folder_hit_limit_ = false;
        active_album_detail_ = -1;
        active_artist_detail_.clear();
        ApplySearchFilter(false);

        // Validate file stats & parse any uncached/modified entries asynchronously without blocking UI
        if (track_ids.empty()) {
            scanning_folder_ = false;
            scan_has_cached_preview_ = false;
            return;
        }
        scanning_folder_ = true;
        scan_has_cached_preview_ = !tracks_.empty();
        HWND target = hwnd_;
        auto cache = library_cache_;
        auto gen_ptr = scan_gen_;
        std::wstring cache_path = library_cache_path_;
        std::thread([pl_idx, label, track_ids, my_gen, target, cache, gen_ptr, cache_path]() {
            auto* res = new FolderScanResult();
            res->gen = my_gen;
            res->folder_label = label;
            res->playlist_idx = pl_idx;
            res->tracks.reserve(track_ids.size());
            bool cache_dirty = false;
            for (const auto& id : track_ids) {
                if (gen_ptr->load(std::memory_order_relaxed) != my_gen) {
                    delete res;
                    return;
                }
                TrackInfo tr;
                if (cache->ResolveTrackIdCached(id, tr, cache_dirty)) {
                    res->tracks.push_back(std::move(tr));
                }
            }
            if (gen_ptr->load(std::memory_order_relaxed) != my_gen) {
                delete res;
                return;
            }
            if (cache_dirty) cache->Save(cache_path);
            PostMessageW(target, WM_SCAN_FOLDER_DONE, 0, reinterpret_cast<LPARAM>(res));
        }).detach();
        (void)missing_cnt;
    }

    void SyncPlayingTrackIndexFromNowPlaying() {
        playing_track_idx_ = -1;
        if (!has_now_playing_ || now_playing_track_.file_path.empty()) return;
        std::wstring key = audio_tags::PlayerLibraryData::NormPathKey(now_playing_track_.TrackId());
        for (int i = 0; i < static_cast<int>(tracks_.size()); ++i) {
            if (audio_tags::PlayerLibraryData::NormPathKey(tracks_[static_cast<size_t>(i)].TrackId()) == key) {
                playing_track_idx_ = i;
                break;
            }
        }
    }

    void RebuildFavoriteSet() {
        favorite_set_.clear();
        lib_.EnsureDefaults();
        for (const auto& p : lib_.playlists[0].tracks) {
            favorite_set_.insert(audio_tags::PlayerLibraryData::NormPathKey(p));
        }
    }

    bool IsPathFavorited(const std::wstring& path) const {
        return favorite_set_.find(audio_tags::PlayerLibraryData::NormPathKey(path)) != favorite_set_.end();
    }

    bool IsAlbumFavorited(const audio_tags::AlbumGroup& ag) const {
        if (ag.track_indices.empty()) return false;
        for (int ti : ag.track_indices) {
            if (ti < 0 || ti >= static_cast<int>(tracks_.size())) continue;
            if (!IsPathFavorited(tracks_[static_cast<size_t>(ti)].TrackId())) return false;
        }
        return true;
    }

    void ShowPlayerToast(const std::wstring& msg, std::vector<std::wstring> undo_favs = {}, bool is_error = false) {
        player_toast_text_ = msg;
        player_toast_is_error_ = is_error;
        toast_undo_tracks_ = std::move(undo_favs);
        KillTimer(hwnd_, kToastTimerId);
        SetTimer(hwnd_, kToastTimerId, is_error ? 10000 : 4500, nullptr);
        player_list_reg_.MarkDirty();
        if (active_tab_ == MainTab::Player) SchedulePartialRedraw(player_list_reg_.rect);
    }

    std::wstring FormatOutputErrorHint(const std::string& raw) const {
        std::string lo = raw;
        for (auto& c : lo) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        std::wstring w = theme::Utf8ToWide(raw);
        if (w.rfind(L"Aurallis Core: ", 0) == 0) w = w.substr(15);
        const bool is_io_err = (lo.find("asio") != std::string::npos) ||
                               (lo.find("wasapi") != std::string::npos) ||
                               (lo.find("dop") != std::string::npos) ||
                               (lo.find("dac") != std::string::npos) ||
                               (lo.find("endpoint") != std::string::npos) ||
                               (lo.find("no stereo") != std::string::npos);
        if (is_io_err) {
            return T(L"出力エラー: ", L"Output error: ") + w +
                   T(L"（詳細設定 → オーディオ入出力 で DAC を確認してください）",
                     L" — Check DAC output in Settings → Audio I/O");
        }
        return T(L"エラー: ", L"Error: ") + w;
    }

    void TogglePathFavorite(const std::wstring& path, const std::wstring& title) {
        if (path.empty()) return;
        bool added = lib_.ToggleFavoriteTrack(path);
        RebuildFavoriteSet();
        lib_.Save(player_lib_path_);
        if (viewing_playlist_idx_ == 0) LoadPlaylistIntoTracks(0);
        if (added) {
            ShowPlayerToast(T(L"お気に入りに追加: ", L"Added to Favorites: ") + title);
        } else {
            ShowPlayerToast(T(L"お気に入りから解除: ", L"Removed from Favorites: ") + title, { path });
        }
        header_reg_.MarkDirty();
        footer_reg_.MarkDirty();
        player_list_reg_.MarkDirty();
        dirty_.MarkFull(); RenderFrame(true);
    }

    void ToggleTrackFavorite(int track_idx) {
        if (track_idx < 0 || track_idx >= static_cast<int>(tracks_.size())) return;
        TogglePathFavorite(tracks_[static_cast<size_t>(track_idx)].TrackId(),
                           tracks_[static_cast<size_t>(track_idx)].title);
    }

    void ToggleAlbumFavorite(int album_idx) {
        if (album_idx < 0 || album_idx >= static_cast<int>(albums_.size())) return;
        const auto& ag = albums_[static_cast<size_t>(album_idx)];
        bool all_fav = IsAlbumFavorited(ag);
        std::vector<std::wstring> paths;
        for (int ti : ag.track_indices) {
            if (ti >= 0 && ti < static_cast<int>(tracks_.size())) paths.push_back(tracks_[static_cast<size_t>(ti)].TrackId());
        }
        if (paths.empty()) return;
        if (all_fav) {
            auto& fav = lib_.playlists[0].tracks;
            for (const auto& p : paths) {
                std::wstring key = audio_tags::PlayerLibraryData::NormPathKey(p);
                fav.erase(std::remove_if(fav.begin(), fav.end(), [&](const std::wstring& s) {
                    return audio_tags::PlayerLibraryData::NormPathKey(s) == key;
                }), fav.end());
            }
            RebuildFavoriteSet();
            lib_.Save(player_lib_path_);
            if (viewing_playlist_idx_ == 0) LoadPlaylistIntoTracks(0);
            ShowPlayerToast(T(L"アルバムをお気に入りから解除: ", L"Removed album from Favorites: ") + ag.album_name, paths);
        } else {
            lib_.AddTracksToPlaylist(0, paths, true);
            RebuildFavoriteSet();
            lib_.Save(player_lib_path_);
            ShowPlayerToast(T(L"アルバムをお気に入りに追加: ", L"Added album to Favorites: ") + ag.album_name);
        }
        header_reg_.MarkDirty();
        footer_reg_.MarkDirty();
        player_list_reg_.MarkDirty();
        dirty_.MarkFull(); RenderFrame(true);
    }

    void UndoLastFavoriteRemoval() {
        if (toast_undo_tracks_.empty()) return;
        lib_.AddTracksToPlaylist(0, toast_undo_tracks_, true);
        RebuildFavoriteSet();
        lib_.Save(player_lib_path_);
        toast_undo_tracks_.clear();
        player_toast_text_.clear();
        KillTimer(hwnd_, kToastTimerId);
        if (viewing_playlist_idx_ == 0) LoadPlaylistIntoTracks(0);
        header_reg_.MarkDirty();
        footer_reg_.MarkDirty();
        player_list_reg_.MarkDirty();
        dirty_.MarkFull(); RenderFrame(true);
    }

    void OpenAlbumPlaylistMenu(int album_idx, const D2D1_RECT_F& anchor) {
        if (album_idx < 0 || album_idx >= static_cast<int>(albums_.size())) return;
        pending_pl_paths_.clear();
        for (int ti : albums_[static_cast<size_t>(album_idx)].track_indices) {
            if (ti >= 0 && ti < static_cast<int>(tracks_.size())) pending_pl_paths_.push_back(tracks_[static_cast<size_t>(ti)].TrackId());
        }
        pending_pl_label_ = albums_[static_cast<size_t>(album_idx)].album_name;
        OpenPlaylistPickerPopup(CMB_ALBUM_PLAYLIST_MENU, anchor);
    }

    void OpenTrackPlaylistMenu(int track_idx, const D2D1_RECT_F& anchor) {
        if (track_idx < 0 || track_idx >= static_cast<int>(tracks_.size())) return;
        pending_pl_paths_ = { tracks_[static_cast<size_t>(track_idx)].TrackId() };
        pending_pl_label_ = tracks_[static_cast<size_t>(track_idx)].title;
        OpenPlaylistPickerPopup(CMB_TRACK_PLAYLIST_MENU, anchor);
    }

    void OpenPlaylistPickerPopup(int menu_id, const D2D1_RECT_F& anchor) {
        lib_.EnsureDefaults();
        std::vector<Choice> items;
        items.push_back({ "new", T(L"+ 新規プレイリストを作成して追加…", L"+ Create New Playlist & Add…") });
        for (size_t i = 0; i < lib_.playlists.size(); ++i) {
            std::wstring name = (i == 0 || lib_.playlists[i].is_favorites) ? T(L"お気に入り", L"Favorites") : lib_.playlists[i].name;
            items.push_back({ std::to_string(i), name + L" (" + std::to_wstring(lib_.playlists[i].tracks.size()) + L")" });
        }
        popup_.open = true;
        popup_.target_id = menu_id;
        popup_.anchor_rect = anchor;
        popup_.items = std::move(items);
        popup_.selected_index = -1;
        popup_.hover_index = 0;
        popup_.ComputeRect(gpu_.WidthDip(), gpu_.HeightDip());
        RenderFrame(true);
    }

    void HandlePlaylistMenuSelection(const std::string& val) {
        if (pending_pl_paths_.empty()) return;
        if (val == "new") {
            std::wstring name;
            if (PromptTextInput(hwnd_, T(L"新規プレイリスト作成", L"New Playlist"),
                                T(L"新しいプレイリスト名を入力してください:", L"Enter new playlist name:"),
                                pending_pl_label_, name)) {
                lib_.playlists.push_back({ name, {}, false });
                size_t idx = lib_.playlists.size() - 1;
                int added = lib_.AddTracksToPlaylist(idx, pending_pl_paths_, false);
                lib_.Save(player_lib_path_);
                ShowPlayerToast(name + T(L" を作成して ", L" created (+") + std::to_wstring(added) + T(L" 曲追加しました", L" tracks)"));
                header_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
            }
            return;
        }
        try {
            size_t pl_idx = static_cast<size_t>(std::stoul(val));
            if (pl_idx < lib_.playlists.size()) {
                int added = lib_.AddTracksToPlaylist(pl_idx, pending_pl_paths_, pl_idx == 0);
                if (pl_idx == 0) RebuildFavoriteSet();
                lib_.Save(player_lib_path_);
                if (viewing_playlist_idx_ == static_cast<int>(pl_idx)) LoadPlaylistIntoTracks(viewing_playlist_idx_);
                std::wstring nm = (pl_idx == 0) ? T(L"お気に入り", L"Favorites") : lib_.playlists[pl_idx].name;
                ShowPlayerToast(nm + T(L" に ", L": +") + std::to_wstring(added) + T(L" 曲追加しました", L" tracks added"));
                header_reg_.MarkDirty();
                footer_reg_.MarkDirty();
                player_list_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
            }
        } catch (...) {}
    }

    void CreateNewPlaylist() {
        std::wstring name;
        if (!PromptTextInput(hwnd_, T(L"新規プレイリスト", L"New Playlist"),
                             T(L"プレイリスト名を入力してください:", L"Enter playlist name:"), L"", name)) return;
        lib_.EnsureDefaults();
        lib_.playlists.push_back({ name, {}, false });
        selected_playlist_idx_ = static_cast<int>(lib_.playlists.size()) - 1;
        lib_.Save(player_lib_path_);
        OnSideRowClicked(selected_playlist_idx_);
    }

    void RenameSelectedPlaylist() {
        if (selected_playlist_idx_ < 1 || selected_playlist_idx_ >= static_cast<int>(lib_.playlists.size())) return;
        auto& pl = lib_.playlists[static_cast<size_t>(selected_playlist_idx_)];
        std::wstring name;
        if (!PromptTextInput(hwnd_, T(L"プレイリスト名の変更", L"Rename Playlist"),
                             T(L"新しいプレイリスト名を入力してください:", L"Enter new playlist name:"), pl.name, name)) return;
        pl.name = name;
        if (viewing_playlist_idx_ == selected_playlist_idx_) folder_label_ = name;
        lib_.Save(player_lib_path_);
        header_reg_.MarkDirty();
        player_list_reg_.MarkDirty();
        dirty_.MarkFull(); RenderFrame(true);
    }

    void DeleteSelectedPlaylist() {
        if (selected_playlist_idx_ < 1 || selected_playlist_idx_ >= static_cast<int>(lib_.playlists.size())) return;
        const std::wstring nm = lib_.playlists[static_cast<size_t>(selected_playlist_idx_)].name;
        std::wstring msg = T(L"プレイリスト「", L"Delete playlist '") + nm + T(L"」を削除しますか？", L"'?");
        if (MessageBoxW(hwnd_, msg.c_str(), L"Aurallis Core", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
        lib_.playlists.erase(lib_.playlists.begin() + selected_playlist_idx_);
        if (selected_playlist_idx_ >= static_cast<int>(lib_.playlists.size())) {
            selected_playlist_idx_ = static_cast<int>(lib_.playlists.size()) - 1;
        }
        lib_.Save(player_lib_path_);
        if (viewing_playlist_idx_ >= 0) {
            viewing_playlist_idx_ = selected_playlist_idx_;
            LoadPlaylistIntoTracks(viewing_playlist_idx_);
        }
        RebuildInteractiveRects();
        header_reg_.MarkDirty();
        player_list_reg_.MarkDirty();
        dirty_.MarkFull(); RenderFrame(true);
    }

    void MoveSelectedPlaylist(int delta) {
        if (selected_playlist_idx_ < 1 || selected_playlist_idx_ >= static_cast<int>(lib_.playlists.size())) return;
        int next = selected_playlist_idx_ + delta;
        if (next < 1 || next >= static_cast<int>(lib_.playlists.size())) return;
        std::swap(lib_.playlists[static_cast<size_t>(selected_playlist_idx_)], lib_.playlists[static_cast<size_t>(next)]);
        if (viewing_playlist_idx_ == selected_playlist_idx_) viewing_playlist_idx_ = next;
        else if (viewing_playlist_idx_ == next) viewing_playlist_idx_ = selected_playlist_idx_;
        selected_playlist_idx_ = next;
        lib_.Save(player_lib_path_);
        header_reg_.MarkDirty();
        SchedulePartialRedraw(header_reg_.rect);
    }

    void MoveSelectedTrackInPlaylist(int delta) {
        if (search_active_) return;
        if (viewing_playlist_idx_ < 0 || viewing_playlist_idx_ >= static_cast<int>(lib_.playlists.size())) return;
        auto& pl_tracks = lib_.playlists[static_cast<size_t>(viewing_playlist_idx_)].tracks;
        if (selected_track_idx_ < 0 || selected_track_idx_ >= static_cast<int>(tracks_.size())) return;
        int next = selected_track_idx_ + delta;
        if (next < 0 || next >= static_cast<int>(tracks_.size())) return;
        std::swap(tracks_[static_cast<size_t>(selected_track_idx_)], tracks_[static_cast<size_t>(next)]);
        source_tracks_ = tracks_;
        if (playing_track_idx_ == selected_track_idx_) playing_track_idx_ = next;
        else if (playing_track_idx_ == next) playing_track_idx_ = selected_track_idx_;
        selected_track_idx_ = next;
        pl_tracks.clear();
        for (const auto& t : source_tracks_) pl_tracks.push_back(t.TrackId());
        lib_.Save(player_lib_path_);
        RebuildAlbumGroups();
        player_list_reg_.MarkDirty();
        SchedulePartialRedraw(player_list_reg_.rect);
    }

    void RemoveSelectedTrackFromPlaylist() {
        if (viewing_playlist_idx_ < 0 || viewing_playlist_idx_ >= static_cast<int>(lib_.playlists.size())) return;
        if (selected_track_idx_ < 0 || selected_track_idx_ >= static_cast<int>(tracks_.size())) return;
        std::wstring removed_path = tracks_[static_cast<size_t>(selected_track_idx_)].TrackId();
        std::wstring removed_title = tracks_[static_cast<size_t>(selected_track_idx_)].title;
        tracks_.erase(tracks_.begin() + selected_track_idx_);
        for (auto it = source_tracks_.begin(); it != source_tracks_.end(); ++it) {
            if (it->TrackId() == removed_path) { source_tracks_.erase(it); break; }
        }
        if (playing_track_idx_ == selected_track_idx_) playing_track_idx_ = -1;
        else if (playing_track_idx_ > selected_track_idx_) --playing_track_idx_;
        if (selected_track_idx_ >= static_cast<int>(tracks_.size())) {
            selected_track_idx_ = tracks_.empty() ? -1 : static_cast<int>(tracks_.size()) - 1;
        }
        auto& pl_tracks = lib_.playlists[static_cast<size_t>(viewing_playlist_idx_)].tracks;
        pl_tracks.clear();
        for (const auto& t : source_tracks_) pl_tracks.push_back(t.TrackId());
        if (viewing_playlist_idx_ == 0) {
            RebuildFavoriteSet();
            ShowPlayerToast(T(L"お気に入りから解除: ", L"Removed from Favorites: ") + removed_title, { removed_path });
        }
        lib_.Save(player_lib_path_);
        RebuildAlbumGroups();
        header_reg_.MarkDirty();
        player_list_reg_.MarkDirty();
        dirty_.MarkFull(); RenderFrame(true);
    }

    void RenameActivePeqSlot() {
        auto& slot = dsp_.ActiveSlot();
        std::wstring cur = theme::Utf8ToWide(slot.name);
        std::wstring next;
        if (PromptTextInput(hwnd_, T(L"プリセット名の変更", L"Rename PEQ Preset"),
                            T(L"新しい PEQ プリセット名を入力してください:", L"Enter new PEQ preset name:"), cur, next)) {
            slot.name = theme::WideToUtf8(next);
            SaveAllNow();
            dsp_peq_reg_.MarkDirty();
            SchedulePartialRedraw(dsp_peq_reg_.rect);
        }
    }

    void CheckUpdatesAsync(bool silent) {
        if (update_checking_ || update_downloading_) return;
        update_checking_ = true;
        if (!silent) {
            about_reg_.MarkDirty();
            if (active_tab_ == MainTab::Settings && settings_subtab_ == 1) SchedulePartialRedraw(about_reg_.rect);
        }
        HWND target = hwnd_;
        std::thread([target]() {
            auto* res = new UpdateInfo(updater::CheckLatestSync(updater::kCurrentVersion));
            PostMessageW(target, WM_UPDATE_CHECK_DONE, 0, reinterpret_cast<LPARAM>(res));
        }).detach();
    }

    void TriggerUpdateApplyOrOpenReleases() {
        if (update_checking_ || update_downloading_) return;
        bool can_apply = (has_update_result_ && latest_update_.ok && latest_update_.update_available && !latest_update_.asset_url.empty());
        if (!can_apply) {
            std::wstring url = theme::Utf8ToWide(latest_update_.release_url.empty() ? updater::kRepoReleasesUrl : latest_update_.release_url);
            ShellExecuteW(hwnd_, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }
        update_downloading_ = true;
        update_progress_pct_ = 0;
        about_reg_.MarkDirty();
        if (active_tab_ == MainTab::Settings && settings_subtab_ == 1) SchedulePartialRedraw(about_reg_.rect);
        UpdateInfo info = latest_update_;
        HWND target = hwnd_;
        std::thread([info, target]() {
            auto* res = new UpdateDownloadResult(updater::DownloadAndVerifySync(info, target, WM_UPDATE_PROGRESS));
            PostMessageW(target, WM_UPDATE_DOWNLOAD_DONE, 0, reinterpret_cast<LPARAM>(res));
        }).detach();
    }

    bool IsPathUnderAnyRootFolder(const std::wstring& path) const {
        if (path.empty()) return false;
        std::wstring pk = audio_tags::NormPathKey(path);
        while (pk.size() > 3 && pk.back() == L'\\') pk.pop_back();
        for (const auto& rf : lib_.root_folders) {
            std::wstring rk = audio_tags::NormPathKey(rf);
            while (rk.size() > 3 && rk.back() == L'\\') rk.pop_back();
            if (pk == rk || (pk.size() > rk.size() && pk.rfind(rk + L"\\", 0) == 0)) return true;
        }
        return false;
    }

    int FindRootFolderIndex(const std::wstring& path) const {
        if (path.empty()) return -1;
        std::wstring pk = audio_tags::NormPathKey(path);
        while (pk.size() > 3 && pk.back() == L'\\') pk.pop_back();
        for (size_t i = 0; i < lib_.root_folders.size(); ++i) {
            std::wstring rk = audio_tags::NormPathKey(lib_.root_folders[i]);
            while (rk.size() > 3 && rk.back() == L'\\') rk.pop_back();
            if (pk == rk) return static_cast<int>(i);
        }
        return -1;
    }

    bool IsSelectedRootFolder() const {
        return FindRootFolderIndex(selected_folder_path_) >= 0;
    }

    void RemoveSelectedFolder() {
        int ridx = FindRootFolderIndex(selected_folder_path_);
        if (ridx < 0 || ridx >= static_cast<int>(lib_.root_folders.size())) return;
        std::wstring removed_path = lib_.root_folders[static_cast<size_t>(ridx)];
        lib_.root_folders.erase(lib_.root_folders.begin() + ridx);
        lib_.Save(player_lib_path_);

        if (library_cache_ && library_cache_->RemoveFolderSnapshot(removed_path)) {
            auto cache = library_cache_;
            std::wstring cpath = library_cache_path_;
            std::thread([cache, cpath]() { cache->Save(cpath); }).detach();
        }

        // Cancel any in-flight scan for the deleted folder
        if (scan_gen_) scan_gen_->fetch_add(1);
        scanning_folder_ = false;
        scanning_folder_path_.clear();
        scan_has_cached_preview_ = false;

        selected_folder_path_.clear();
        selected_folder_idx_ = -1;
        loaded_folder_path_.clear();
        folder_label_.clear();
        folder_hit_limit_ = false;
        active_album_detail_ = -1;
        active_artist_detail_.clear();
        selected_track_idx_ = -1;
        playing_track_idx_ = -1;

        if (viewing_playlist_idx_ < 0) {
            source_tracks_.clear();
            tracks_.clear();
            albums_.clear();
            artists_.clear();
            track_scroll_y_ = 0.0f;
            album_scroll_y_ = 0.0f;
        }

        if (!lib_.root_folders.empty()) {
            selected_folder_path_ = lib_.root_folders[0];
            prefs_.last_player_folder = theme::WideToUtf8(selected_folder_path_);
            SaveAllNow();
            RebuildFolderTree();
            if (viewing_playlist_idx_ < 0) ScanFolderAsync(selected_folder_path_);
        } else {
            prefs_.last_player_folder.clear();
            SaveAllNow();
            RebuildFolderTree();
        }
        RebuildInteractiveRects();
        header_reg_.MarkDirty();
        player_list_reg_.MarkDirty();
        footer_reg_.MarkDirty();
        dirty_.MarkFull();
        RenderFrame(true);
    }

    std::wstring OpenSingleFileDialog(const wchar_t* title, const wchar_t* filter_name, const wchar_t* filter_spec) {
        ComPtr<IFileOpenDialog> dlg;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IFileOpenDialog), reinterpret_cast<void**>(dlg.GetAddressOf())))) return L"";
        dlg->SetTitle(title);
        COMDLG_FILTERSPEC spec[] = { { filter_name, filter_spec }, { L"All Files (*.*)", L"*.*" } };
        dlg->SetFileTypes(2, spec);
        if (SUCCEEDED(dlg->Show(hwnd_))) {
            ComPtr<IShellItem> it;
            if (SUCCEEDED(dlg->GetResult(it.GetAddressOf()))) {
                PWSTR psz = nullptr;
                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                    std::wstring res = psz; CoTaskMemFree(psz); return res;
                }
            }
        }
        return L"";
    }

    std::wstring SaveSingleFileDialog(const wchar_t* title, const wchar_t* def_ext, const wchar_t* filter_name, const wchar_t* filter_spec) {
        ComPtr<IFileSaveDialog> dlg;
        if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IFileSaveDialog), reinterpret_cast<void**>(dlg.GetAddressOf())))) return L"";
        dlg->SetTitle(title);
        dlg->SetDefaultExtension(def_ext);
        COMDLG_FILTERSPEC spec[] = { { filter_name, filter_spec } };
        dlg->SetFileTypes(1, spec);
        if (SUCCEEDED(dlg->Show(hwnd_))) {
            ComPtr<IShellItem> it;
            if (SUCCEEDED(dlg->GetResult(it.GetAddressOf()))) {
                PWSTR psz = nullptr;
                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                    std::wstring res = psz; CoTaskMemFree(psz); return res;
                }
            }
        }
        return L"";
    }

    void BrowseBrirWav() {
        auto p = OpenSingleFileDialog(L"Select Spatial BRIR (.wav)", L"WAV BRIR (*.wav)", L"*.wav");
        if (!p.empty()) {
            dsp_.spatial_brir_path = theme::WideToUtf8(p);
            dsp_.spatial_hrtf = "external";
            dsp_.spatial_enabled = true;
            dsp_.spatial_preset = "custom";
            if (dsp_.spatial_mix < 1.0) dsp_.spatial_mix = 100.0;
            ApplyPreDspLiveNow();
            RebuildInteractiveRects();
            dsp_spatial_reg_.MarkDirty(); dsp_stage_reg_.MarkDirty();
            dirty_.MarkFull(); RenderFrame(true);
        }
    }

    void BrowseConvWav() {
        auto p = OpenSingleFileDialog(L"Select Convolution IR (.wav)", L"WAV Impulse Response (*.wav)", L"*.wav");
        if (!p.empty()) {
            dsp_.conv_path = theme::WideToUtf8(p);
            dsp_.conv_enabled = true;
            ApplyPreDspLiveNow();
            dsp_conv_reg_.MarkDirty(); SchedulePartialRedraw(dsp_conv_reg_.rect);
        }
    }

    void ImportPeqTxt() {
        auto p = OpenSingleFileDialog(L"Import Equalizer APO / AutoEQ (.txt)", L"PEQ Preset (*.txt)", L"*.txt");
        if (!p.empty() && PreDspSettings::ImportApoTxt(p, dsp_.ActiveSlot(), dsp_.active_peq_slot)) {
            dsp_.peq_enabled = true;
            ApplyPreDspLiveNow();
            dsp_peq_reg_.MarkDirty(); SchedulePartialRedraw(dsp_peq_reg_.rect);
        }
    }

    void ExportPeqTxt() {
        auto p = SaveSingleFileDialog(L"Export PEQ Preset (.txt)", L"txt", L"Equalizer APO (*.txt)", L"*.txt");
        if (!p.empty()) PreDspSettings::ExportApoTxt(p, dsp_.ActiveSlot());
    }

    void ImportPlaylistM3u() {
        auto p = OpenSingleFileDialog(L"Import Playlist (.m3u / .m3u8)", L"M3U Playlist (*.m3u;*.m3u8)", L"*.m3u;*.m3u8");
        if (!p.empty()) {
            auto list = audio_tags::PlayerLibraryData::LoadM3u(p);
            if (!list.empty()) {
                lib_.playlists.push_back({ std::filesystem::path(p).stem().wstring(), std::move(list) });
                selected_playlist_idx_ = static_cast<int>(lib_.playlists.size()) - 1;
                lib_.Save(player_lib_path_);
                OnSideRowClicked(selected_playlist_idx_);
            }
        }
    }

    void ExportPlaylistM3u() {
        if (selected_playlist_idx_ < 0 || selected_playlist_idx_ >= static_cast<int>(lib_.playlists.size())) return;
        auto p = SaveSingleFileDialog(L"Save Playlist (.m3u8)", L"m3u8", L"M3U8 Playlist (*.m3u8)", L"*.m3u8");
        if (!p.empty()) audio_tags::PlayerLibraryData::SaveM3u(p, lib_.playlists[static_cast<size_t>(selected_playlist_idx_)].tracks);
    }

    void BrowseFolder() {
        ComPtr<IFileOpenDialog> dlg;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IFileOpenDialog), reinterpret_cast<void**>(dlg.GetAddressOf())))) return;
        DWORD opts = 0; dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        if (SUCCEEDED(dlg->Show(hwnd_))) {
            ComPtr<IShellItem> it;
            if (SUCCEEDED(dlg->GetResult(it.GetAddressOf()))) {
                PWSTR psz = nullptr;
                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                    std::wstring folder = psz; CoTaskMemFree(psz);
                    if (std::find(lib_.root_folders.begin(), lib_.root_folders.end(), folder) == lib_.root_folders.end()) {
                        lib_.root_folders.push_back(folder);
                        lib_.Save(player_lib_path_);
                    }
                    selected_folder_path_ = folder;
                    RebuildFolderTree();
                    prefs_.last_player_folder = theme::WideToUtf8(folder);
                    SaveAllNow();
                    header_reg_.MarkDirty();
                    ScanFolderAsync(folder);
                }
            }
        }
    }

    void BrowseFiles() {
        ComPtr<IFileOpenDialog> dlg;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IFileOpenDialog), reinterpret_cast<void**>(dlg.GetAddressOf())))) return;
        DWORD opts = 0; dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM);
        COMDLG_FILTERSPEC spec[] = {
            { L"Audio & CUE Files (*.flac;*.wav;*.dsf;*.dff;*.aiff;*.mp3;*.m4a;*.ogg;*.cue)", L"*.flac;*.wav;*.wave;*.dsf;*.dff;*.aif;*.aiff;*.mp3;*.m4a;*.ogg;*.opus;*.cue" }
        };
        dlg->SetFileTypes(1, spec);
        if (SUCCEEDED(dlg->Show(hwnd_))) {
            ComPtr<IShellItemArray> arr;
            if (SUCCEEDED(dlg->GetResults(arr.GetAddressOf()))) {
                DWORD count = 0; arr->GetCount(&count);
                for (DWORD i = 0; i < count; ++i) {
                    ComPtr<IShellItem> it;
                    if (SUCCEEDED(arr->GetItemAt(i, it.GetAddressOf()))) {
                        PWSTR psz = nullptr;
                        if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                            std::filesystem::path p(psz); CoTaskMemFree(psz);
                            if (audio_tags::IsCueFile(p)) {
                                auto cts = audio_tags::ParseCueFile(p);
                                for (auto& ct : cts) source_tracks_.push_back(std::move(ct));
                            } else if (audio_tags::IsSupportedAudio(p)) {
                                auto ats = audio_tags::ReadTracksForAudioFile(p);
                                for (auto& at : ats) source_tracks_.push_back(std::move(at));
                            }
                        }
                    }
                }
                if (folder_label_.empty()) folder_label_ = T(L"追加ファイル", L"Added Files");
                ApplySearchFilter(false);
                player_list_reg_.MarkDirty(); footer_reg_.MarkDirty();
                dirty_.MarkFull(); RenderFrame(true);
            }
        }
    }

    void OnDropFiles(HDROP hdrop) {
        if (IsExternalMode() && active_) {
            DragFinish(hdrop);
            return;
        }
        UINT n = DragQueryFileW(hdrop, 0xFFFFFFFF, nullptr, 0);
        std::wstring first_dir;
        bool added = false;
        for (UINT i = 0; i < n; ++i) {
            wchar_t buf[MAX_PATH * 4]{};
            if (DragQueryFileW(hdrop, i, buf, static_cast<UINT>(std::size(buf))) > 0) {
                std::filesystem::path p(buf); std::error_code ec;
                if (std::filesystem::is_directory(p, ec)) first_dir = p.wstring();
                else if (audio_tags::IsCueFile(p)) {
                    auto cts = audio_tags::ParseCueFile(p);
                    if (!cts.empty()) {
                        for (auto& ct : cts) source_tracks_.push_back(std::move(ct));
                        added = true;
                    }
                } else if (audio_tags::IsSupportedAudio(p)) {
                    auto ats = audio_tags::ReadTracksForAudioFile(p);
                    for (auto& at : ats) source_tracks_.push_back(std::move(at));
                    added = true;
                }
            }
        }
        DragFinish(hdrop);
        if (!first_dir.empty() || added) {
            if (IsExternalMode()) external_source_mode_ = false;
        }
        if (!first_dir.empty()) {
            SwitchTab(MainTab::Player);
            if (std::find(lib_.root_folders.begin(), lib_.root_folders.end(), first_dir) == lib_.root_folders.end()) {
                lib_.root_folders.push_back(first_dir);
                lib_.Save(player_lib_path_);
            }
            selected_folder_path_ = first_dir;
            RebuildFolderTree();
            prefs_.last_player_folder = theme::WideToUtf8(first_dir);
            SaveAllNow();
            ScanFolderAsync(first_dir);
        } else if (added) {
            SwitchTab(MainTab::Player);
            ApplySearchFilter(false);
            player_list_reg_.MarkDirty(); dirty_.MarkFull(); RenderFrame(true);
        }
    }

    void ScanFolderAsync(const std::wstring& folder, bool force_rescan = false) {
        if (folder.empty()) return;
        const std::wstring norm = audio_tags::NormPathKey(folder);
        if (!force_rescan && scanning_folder_ &&
            !scanning_folder_path_.empty() &&
            audio_tags::NormPathKey(scanning_folder_path_) == norm) {
            return;
        }
        const uint64_t my_gen = scan_gen_->fetch_add(1) + 1;
        scanning_folder_ = true;
        scanning_folder_path_ = folder;

        std::wstring label = std::filesystem::path(folder).filename().wstring();
        if (label.empty()) label = folder;

        // Instant hydration from persistent metadata cache so albums/tracks appear immediately on startup/switch
        const bool already_showing = (viewing_playlist_idx_ < 0) &&
                                     !loaded_folder_path_.empty() &&
                                     (audio_tags::NormPathKey(loaded_folder_path_) == norm) &&
                                     !source_tracks_.empty();
        if (!already_showing) {
            std::vector<TrackInfo> cached_tracks;
            bool cached_hit_limit = false;
            if (library_cache_->TryBuildFolderFromCache(folder, cached_tracks, cached_hit_limit)) {
                source_tracks_ = std::move(cached_tracks);
                loaded_folder_path_ = folder;
                folder_label_ = label;
                folder_hit_limit_ = cached_hit_limit;
                ApplySearchFilter(true);
                scan_has_cached_preview_ = !source_tracks_.empty();
            } else {
                source_tracks_.clear();
                tracks_.clear();
                albums_.clear();
                artists_.clear();
                loaded_folder_path_.clear();
                folder_label_ = label;
                folder_hit_limit_ = false;
                selected_track_idx_ = -1;
                active_album_detail_ = -1;
                active_artist_detail_.clear();
                scan_has_cached_preview_ = false;
            }
        } else {
            scan_has_cached_preview_ = true;
        }

        player_list_reg_.MarkDirty();
        SchedulePartialRedraw(player_list_reg_.rect);

        bool unlim = prefs_.player_unlimited_tracks;
        HWND target = hwnd_;
        auto cache = library_cache_;
        auto gen_ptr = scan_gen_;
        std::wstring cache_path = library_cache_path_;

        std::thread([folder, label, unlim, my_gen, target, cache, gen_ptr, cache_path]() {
            auto* res = new FolderScanResult();
            res->gen = my_gen;
            res->folder_path = folder;
            res->folder_label = label;
            bool cache_dirty = false;
            int parsed_cnt = 0;
            bool ok = cache->ScanFolderIncremental(
                folder, unlim, gen_ptr.get(), my_gen,
                res->tracks, res->hit_limit, cache_dirty, parsed_cnt);
            if (!ok || gen_ptr->load(std::memory_order_relaxed) != my_gen) {
                delete res;
                return;
            }
            if (cache_dirty) {
                cache->Save(cache_path);
            }
            PostMessageW(target, WM_SCAN_FOLDER_DONE, 0, reinterpret_cast<LPARAM>(res));
        }).detach();
    }

    void RegisterVirtualDriverElevated() {
        std::filesystem::path script = std::filesystem::path(app_dir_) / L"Register-Driver.ps1";
        std::error_code ec;
        if (!std::filesystem::exists(script, ec)) {
            MessageBoxW(hwnd_, T(L"Register-Driver.ps1 が見つかりません。", L"Register-Driver.ps1 was not found.").c_str(),
                        L"Aurallis Core", MB_OK | MB_ICONWARNING);
            return;
        }
        std::wstring args = L"-NoProfile -ExecutionPolicy Bypass -File \"" + script.wstring() + L"\"";
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.hwnd = hwnd_;
        sei.lpVerb = L"runas";
        sei.lpFile = L"powershell.exe";
        sei.lpParameters = args.c_str();
        sei.lpDirectory = app_dir_.c_str();
        sei.nShow = SW_HIDE;
        if (ShellExecuteExW(&sei) && sei.hProcess) {
            WaitForSingleObject(sei.hProcess, 15000);
            CloseHandle(sei.hProcess);
            UpdateEnvironmentStatus();
            settings_bar_reg_.MarkDirty();
            if (active_tab_ == MainTab::Settings) SchedulePartialRedraw(settings_bar_reg_.rect);
        }
    }

    void ExportDiagnosticReportAsync() {
        if (diag_busy_ || !engine_) return;
        diag_busy_ = true;
        settings_bar_reg_.MarkDirty();
        if (active_tab_ == MainTab::Settings) SchedulePartialRedraw(settings_bar_reg_.rect);
        std::string drv = (!active_ && prefs_.output == "native") ? prefs_.output_driver : "";
        std::wstring log_dir = (std::filesystem::path(config_dir_) / L"logs").wstring();
        std::wstring adapter = gpu_.AdapterName();
        std::string sum = dsp_.Summary();
        std::string amp = prefs_.AmpArguments();
        std::vector<std::string> recent_logs(recent_engine_logs_.begin(), recent_engine_logs_.end());
        std::vector<std::string> render_logs(recent_render_logs_.begin(), recent_render_logs_.end());

        // Snapshot UI / Rendering / FramePacer diagnostics on the UI thread
        FramePacerStats fp = frame_pacer_.SnapshotStats();
        double mon_hz = (fp.monitor_hz > 1.0) ? fp.monitor_hz : FramePacer::QueryDwmRefreshHz();
        std::ostringstream render_ss;
        render_ss << "Renderer Backend   : D3D11 + D2D1.1 + "
                  << (gpu_.IsDirectComposition() ? "DirectComposition (Flip-Sequential)" : "HWND SwapChain (Flip-Sequential)")
                  << (gpu_.IsWarpSoftware() ? " [WARP SOFTWARE]" : " [Hardware]") << "\n"
                  << "GPU Adapter        : " << theme::WideToUtf8(adapter) << "\n"
                  << "Display / Window   : " << gpu_.WidthPx() << "x" << gpu_.HeightPx() << " px"
                  << " (" << static_cast<int>(std::round(gpu_.WidthDip())) << "x" << static_cast<int>(std::round(gpu_.HeightDip()))
                  << " DIP @ " << static_cast<int>(std::round(gpu_.Dpi())) << " DPI, "
                  << static_cast<int>(std::round(gpu_.Scale() * 100.0f)) << "%)\n"
                  << "Monitor DWM Hz     : " << (mon_hz > 1.0 ? std::to_string(mon_hz) : "unavailable")
                  << " | ui_fps_limit=" << prefs_.ui_fps_limit
                  << " | theme=" << (theme::IsLightMode() ? "AiryLight" : "Dark") << "\n"
                  << "FramePacer State   : active=" << (fp.active ? "1" : "0")
                  << " dwm_paced=" << (fp.dwm_paced ? "1" : "0")
                  << " dwm_divisor=" << fp.dwm_divisor
                  << " mode=" << fp.fallback_reason << "\n"
                  << "FramePacer Ticks   : posted=" << fp.ticks_posted
                  << " acked=" << fp.ticks_acked
                  << " timeout=" << fp.ticks_timeout
                  << " input_deferred=" << render_input_deferred_count_
                  << " dwm_fast_ret=" << fp.dwm_fast_returns
                  << " dwm_fail=" << fp.dwm_failures << "\n";
        {
            char fb[512];
            double avg_f = frame_counter_ > 0 ? (frame_ms_sum_ / static_cast<double>(frame_counter_)) : 0.0;
            std::snprintf(fb, sizeof(fb),
                          "Frame Timings      : frames=%llu last=%.2fms avg=%.2fms max=%.2fms stalls(>=35ms)=%llu\n"
                          "Present1 Timings   : total=%llu vsync=%llu nosync=%llu avg=%.2fms max=%.2fms stalls=%llu\n"
                          "Device / Capture   : recreates=%llu capture_cancels=%llu last_EndDraw=0x%08lX last_Present1=0x%08lX\n",
                          static_cast<unsigned long long>(frame_counter_), last_frame_ms_, avg_f, max_frame_ms_,
                          static_cast<unsigned long long>(render_stall_count_),
                          static_cast<unsigned long long>(gpu_.PresentCount()),
                          static_cast<unsigned long long>(gpu_.PresentVsyncCount()),
                          static_cast<unsigned long long>(gpu_.PresentNoSyncCount()),
                          gpu_.AvgPresentMs(), gpu_.MaxPresentMs(),
                          static_cast<unsigned long long>(gpu_.PresentStallCount()),
                          static_cast<unsigned long long>(gpu_.RecreateCount()),
                          static_cast<unsigned long long>(render_capture_cancel_count_),
                          static_cast<unsigned long>(gpu_.LastEndDrawHr()),
                          static_cast<unsigned long>(gpu_.LastPresentHr()));
            render_ss << fb;
        }
        std::string render_diag = render_ss.str();

        HWND target = hwnd_;
        EngineBridge* eng = engine_.get();
        std::thread([drv, log_dir, adapter, sum, amp, render_diag, render_logs, recent_logs, target, eng]() {
            std::string diag = eng->RunDiagnoseSync(drv);
            std::error_code ec;
            std::filesystem::create_directories(log_dir, ec);
            std::time_t now = std::time(nullptr);
            std::tm tm{}; localtime_s(&tm, &now);
            wchar_t fn[96];
            std::swprintf(fn, 96, L"AurallisCore-diag-%04d%02d%02d-%02d%02d%02d.txt",
                          tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
            auto out_p = std::filesystem::path(log_dir) / fn;
            std::ofstream f(out_p, std::ios::binary | std::ios::trunc);
            if (f) {
                f << "=====================================================================\n"
                  << "Aurallis Core v2.1.1 Diagnostic Report\n"
                  << "=====================================================================\n"
                  << "GPU Adapter : " << theme::WideToUtf8(adapter) << "\n"
                  << "Organic Amp : " << amp << "\n"
                  << "Pre-DSP     : " << (sum.empty() ? "Bypass" : sum) << "\n\n"
                  << "=== UI / Rendering / FramePacer Diagnostics ===\n" << render_diag;
                if (!render_logs.empty()) {
                    f << "\n--- Recent UI / Render Events ---\n";
                    for (const auto& l : render_logs) f << l << "\n";
                }
                f << "\n=== Engine Probe (--diagnose) ===\n" << diag << "\n";
                if (!recent_logs.empty()) {
                    f << "\n=== Recent Engine Runtime Log (Current Session) ===\n";
                    for (const auto& l : recent_logs) f << l << "\n";
                } else {
                    auto last_p = std::filesystem::path(log_dir) / L"engine-last.log";
                    std::ifstream lf(last_p, std::ios::binary);
                    if (lf) {
                        std::string prev((std::istreambuf_iterator<char>(lf)), std::istreambuf_iterator<char>());
                        if (!prev.empty()) f << "\n=== Last Engine Stop/Error Log ===\n" << prev << "\n";
                    }
                }
            }
            PostMessageW(target, WM_DIAG_DONE, 0, reinterpret_cast<LPARAM>(new std::wstring(out_p.wstring())));
        }).detach();
    }

    // =========================================================================
    // Volume, Seek, Player Transport & Engine Lifecycle
    // =========================================================================
    void SetVolumeDb(double db) {
        double c = std::clamp(std::round(db * 10.0) / 10.0, -99.0, 0.0);
        if (std::fabs(c - prefs_.volume_db) < 0.01) return;
        prefs_.volume_db = c;
        if (active_ && !stopping_) {
            char b[32]; std::snprintf(b, sizeof(b), "vol %.1f", prefs_.volume_db);
            engine_->SendCommand(b);
        }
        home_volume_reg_.MarkDirty();
        footer_reg_.MarkDirty();
        dsp_loud_reg_.MarkDirty();
        if (active_tab_ == MainTab::Home) SchedulePartialRedraw(home_volume_reg_.rect);
        else if (active_tab_ == MainTab::PeqDsp) SchedulePartialRedraw(dsp_loud_reg_.rect);
        SchedulePartialRedraw(footer_reg_.rect);
    }

    void ToggleMute() {
        if (stopping_) return;
        muted_ = !muted_;
        if (active_) engine_->SendCommand(muted_ ? "mute 1" : "mute 0");
        home_volume_reg_.MarkDirty(); footer_reg_.MarkDirty();
        if (active_tab_ == MainTab::Home) SchedulePartialRedraw(home_volume_reg_.rect);
        SchedulePartialRedraw(footer_reg_.rect);
    }

    void UpdateNormLufsFromMouse(float mx, bool commit) {
        double frac = std::clamp(static_cast<double>((mx - home_norm_slider_rect_.left) / std::max(1.0f, theme::RectW(home_norm_slider_rect_))), 0.0, 1.0);
        double next = std::round(-23.0 + frac * 13.0);
        next = std::clamp(next, -23.0, -10.0);
        bool changed = !dsp_.loudness_norm_enabled || (std::fabs(next - dsp_.loudness_norm_target_lufs) > 0.01);
        dsp_.loudness_norm_enabled = true;
        dsp_.loudness_norm_target_lufs = next;
        if (commit) {
            ApplyPreDspLiveNow();
            home_volume_reg_.MarkDirty(); home_signal_reg_.MarkDirty();
            dirty_.MarkFull(); RenderFrame(true);
        } else if (changed) {
            SchedulePeqDebounce();
            home_volume_reg_.MarkDirty();
            SchedulePartialRedraw(home_volume_reg_.rect);
        }
    }

    double EffectivePlayerPosSec() const {
        double dur = player_dur_sec_ > 0.1 ? player_dur_sec_ : (has_now_playing_ ? now_playing_track_.duration_sec : 0.0);
        if (!player_is_playing_ || dragging_seek_ || dragging_np_seek_ || last_pos_recv_sec_ <= 0.0 ||
            state_kind_ == "reconnecting" || state_kind_ == "error" || state_kind_ == "waiting" || state_kind_ == "buffering") {
            return player_pos_sec_;
        }
        double elapsed = std::clamp(NowSec() - last_pos_recv_sec_, 0.0, 0.50);
        double est = last_pos_base_sec_ + elapsed;
        if (dur > 0.1) est = std::clamp(est, 0.0, dur);
        return est;
    }

    void PopulateNowPlayingTelemetry(nowplaying::FullscreenDrawState& nps) const {
        nps.spectrum_max_khz = prefs_.spectrum_max_khz;
        const bool pre_106 = (dsp_.dsp_precision >= 106);
        const bool fir_106 = (prefs_.one_filter.find("-106bit") != std::string::npos) ||
                             (prefs_.nx_filter.find("-106bit") != std::string::npos);
        if (pre_106 && fir_106) nps.precision_badge = L"106-bit FULL";
        else if (pre_106) nps.precision_badge = L"106-bit DSP";
        else if (fir_106) nps.precision_badge = L"106-bit FIR";
        else nps.precision_badge = L"64-bit FP64";

        // Input description
        std::wstring in_str;
        if (has_now_playing_) {
            in_str = now_playing_track_.FormatBadge(false);
        } else if (!live_input_text_.empty() && active_) {
            in_str = live_input_text_;
        } else {
            in_str = T(L"内蔵プレーヤー", L"Internal Player");
        }

        // Output description
        std::wstring out_str = FormatTargetHeadline() + L" (" + FormatTargetSubline() + L")";
        nps.route_line1 = in_str + L"  →  " + out_str;

        // Active Filter & Modulator / Shaper
        const std::string& active_fir = (has_now_playing_ && now_playing_track_.sample_rate > 48000)
            ? prefs_.nx_filter : prefs_.one_filter;
        std::wstring fir_w = theme::Utf8ToWide(active_fir);
        std::wstring mod_label = prefs_.IsPcm() ? L"SHAPER" : L"MOD";
        std::wstring mod_val = prefs_.IsPcm() ? theme::Utf8ToWide(prefs_.pcm_shaper)
                                              : theme::Utf8ToWide(prefs_.SelectedModulator());

        // Pre-DSP / PEQ / Spatial / Organic summary
        std::vector<std::wstring> dsp_parts;
        if (dsp_.peq_enabled) {
            int act_b = 0;
            const auto& sl = dsp_.ActiveSlot();
            for (const auto& b : sl.bands) if (b.enabled && (b.type == "LP" || b.type == "HP" || std::fabs(b.gain_db) > 0.01)) ++act_b;
            std::wstring peq_s = L"PEQ";
            if (!sl.name.empty()) peq_s += L" (" + theme::Utf8ToWide(sl.name) + L", " + std::to_wstring(act_b) + L"B)";
            else peq_s += L" (" + std::to_wstring(act_b) + L"B)";
            dsp_parts.push_back(peq_s);
        }
        if (dsp_.HasActiveSpatial()) dsp_parts.push_back(T(L"空間オーディオ", L"Spatial"));
        else if (dsp_.crossfeed_level > 0) dsp_parts.push_back(L"Crossfeed Lv." + std::to_wstring(dsp_.crossfeed_level));
        if (dsp_.loudness_enabled) dsp_parts.push_back(L"ISO226");
        if (dsp_.loudness_norm_enabled) dsp_parts.push_back(L"Norm " + std::to_wstring(static_cast<int>(std::llround(dsp_.loudness_norm_target_lufs))) + L"LUFS");
        if (dsp_.nos_sinc_comp) dsp_parts.push_back(L"NOS");
        if (dsp_.invert_polarity) dsp_parts.push_back(T(L"極性反転", L"InvPhase"));
        if (dsp_.conv_enabled && !dsp_.conv_path.empty()) dsp_parts.push_back(L"Conv");
        if (prefs_.amp_enabled) {
            std::wstring intr = (prefs_.amp_intensity >= 250) ? T(L"超強", L"Max")
                              : ((prefs_.amp_intensity >= 150) ? T(L"強", L"High") : T(L"標準", L"Std"));
            dsp_parts.push_back(L"Organic:" + theme::Utf8ToWide(prefs_.amp_mode) + L"(" + intr + L")");
        }
        std::wstring dsp_sum;
        for (size_t i = 0; i < dsp_parts.size(); ++i) {
            if (i > 0) dsp_sum += L" · ";
            dsp_sum += dsp_parts[i];
        }
        if (dsp_sum.empty()) dsp_sum = L"Bypass";

        nps.route_line2 = L"FIR: " + fir_w + L"   |   " + mod_label + L": " + mod_val + L"   |   DSP: " + dsp_sum;

        // Detailed rows for jacket-click Detail Overlay (matching Android PlayerScreens.kt)
        nps.detail_rows.clear();
        if (has_now_playing_) {
            nps.detail_rows.push_back({ L"INPUT", now_playing_track_.FormatBadge(true) });
            if (!now_playing_track_.file_path.empty()) {
                std::filesystem::path fp(now_playing_track_.file_path);
                nps.detail_rows.push_back({ L"FILE", fp.filename().wstring() });
            }
        } else {
            nps.detail_rows.push_back({ L"INPUT", in_str });
        }
        nps.detail_rows.push_back({ L"OUTPUT", out_str });
        nps.detail_rows.push_back({ L"DAC", FriendlyOutputName() });
        nps.detail_rows.push_back({ L"FILTER", fir_w });
        nps.detail_rows.push_back({ mod_label, mod_val });
        if (prefs_.amp_enabled) {
            wchar_t ob[128];
            std::swprintf(ob, 128, L"%ls (D:%d I:%d H:%d · %d%%)",
                          theme::Utf8ToWide(prefs_.amp_mode).c_str(),
                          prefs_.amp_drive, prefs_.amp_iron, prefs_.amp_harmonic, prefs_.amp_intensity);
            nps.detail_rows.push_back({ L"ORGANIC", ob });
        } else {
            nps.detail_rows.push_back({ L"ORGANIC", L"Bypass" });
        }
        nps.detail_rows.push_back({ L"PRE-DSP", (pre_106 ? L"106-bit · " : L"64-bit · ") + dsp_sum });
        {
            wchar_t vb[64];
            if (muted_) std::swprintf(vb, 64, L"MUTED (%.1f dB)", prefs_.volume_db);
            else std::swprintf(vb, 64, L"%.1f dB", prefs_.volume_db);
            nps.detail_rows.push_back({ L"VOLUME", vb });
        }
        {
            std::wstring hr = prefs_.safe_headroom ? L"SafeHeadroom ON" : L"SafeHeadroom OFF";
            if (!live_backend_.empty()) hr += L" · " + live_backend_;
            if (live_speed_x_ > 0.01) {
                wchar_t sb[32]; std::swprintf(sb, 32, L" · %.2fx RT", live_speed_x_);
                hr += sb;
            }
            nps.detail_rows.push_back({ L"ENGINE", hr });
        }
    }

    void SeekToSeconds(double sec) {
        double dur = player_dur_sec_ > 0.1 ? player_dur_sec_ : (has_now_playing_ ? now_playing_track_.duration_sec : 0.0);
        if (dur > 0.1) sec = std::clamp(sec, 0.0, dur);
        else sec = std::max(0.0, sec);
        player_pos_sec_ = sec;
        last_pos_base_sec_ = sec;
        last_pos_recv_sec_ = NowSec();
        if (active_ && active_player_session_ && !stopping_) {
            char b[48]; std::snprintf(b, sizeof(b), "seek %.2f", player_pos_sec_);
            engine_->SendCommand(b);
        }
        footer_reg_.MarkDirty();
        footer_reg_.MarkDirty();
    }

    void UpdateSeekFromMouse(float mx, bool commit) {
        double frac = std::clamp(static_cast<double>((mx - player_seek_rect_.left) / std::max(1.0f, theme::RectW(player_seek_rect_))), 0.0, 1.0);
        player_pos_sec_ = frac * player_dur_sec_;
        if (commit && active_ && active_player_session_ && !stopping_) {
            char b[48]; std::snprintf(b, sizeof(b), "seek %.2f", player_pos_sec_);
            engine_->SendCommand(b);
        }
        footer_reg_.MarkDirty(); footer_reg_.MarkDirty();
        SchedulePartialRedraw(footer_reg_.rect);
        SchedulePartialRedraw(footer_reg_.rect);
    }

    void UpdateNpSeekFromMouse(float mx, bool commit) {
        double dur = player_dur_sec_ > 0.1 ? player_dur_sec_ : (has_now_playing_ ? now_playing_track_.duration_sec : 0.0);
        if (dur <= 0.1) return;
        double frac = std::clamp(static_cast<double>((mx - np_layout_.seek_rect.left) / std::max(1.0f, theme::RectW(np_layout_.seek_rect))), 0.0, 1.0);
        player_pos_sec_ = frac * dur;
        last_pos_base_sec_ = player_pos_sec_;
        last_pos_recv_sec_ = NowSec();
        if (commit && active_ && active_player_session_ && !stopping_) {
            char b[48]; std::snprintf(b, sizeof(b), "seek %.2f", player_pos_sec_);
            engine_->SendCommand(b);
        }
        footer_reg_.MarkDirty();
        footer_reg_.MarkDirty();
        dirty_.MarkFull();
        RenderFrame(true);
    }

    void OpenNowPlayingOverlay() {
        SwitchTab(MainTab::NowPlaying);
    }

    void CloseNowPlayingOverlay() {
        if (active_tab_ != MainTab::NowPlaying) return;
        np_show_detail_ = false;
        dragging_np_seek_ = false;
        dragging_np_scrollbar_ = false;
        dragging_np_queue_idx_ = -1;
        np_queue_drag_target_ = -1;
        SwitchTab(MainTab::Player);
    }

    void RequestLyricsForCurrentTrack(bool force_refresh) {
        if (!has_now_playing_) {
            lyrics_loading_ = false;
            has_current_lyrics_ = false;
            current_lyrics_ = {};
            lyrics_track_id_.clear();
            return;
        }
        lyrics_track_id_ = now_playing_track_.TrackId();
        lyrics_loading_ = true;
        np_lyrics_focus_idx_ = -1.0f;
        np_lyrics_scroller_.Stop();
        if (force_refresh) {
            has_current_lyrics_ = false;
            current_lyrics_ = {};
        }
        double dur = player_dur_sec_ > 1.0 ? player_dur_sec_ : now_playing_track_.duration_sec;
        lyrics_req_id_ = lyrics_loader_.Request(now_playing_track_, dur, force_refresh);
    }

    void PlayQueueItemAt(int idx) {
        if (idx < 0 || idx >= static_cast<int>(play_queue_.size())) return;
        play_queue_idx_ = idx;
        PlayTrackInfo(play_queue_[static_cast<size_t>(idx)]);
    }

    void ReorderQueueItem(int from, int insert_slot) {
        int n = static_cast<int>(play_queue_.size());
        if (from < 0 || from >= n) return;
        int to = std::clamp(insert_slot, 0, n);
        if (to > from) --to;
        to = std::clamp(to, 0, n - 1);
        if (to == from) return;
        TrackInfo moved = std::move(play_queue_[static_cast<size_t>(from)]);
        play_queue_.erase(play_queue_.begin() + from);
        play_queue_.insert(play_queue_.begin() + to, std::move(moved));
        if (play_queue_idx_ == from) {
            play_queue_idx_ = to;
        } else if (from < play_queue_idx_ && to >= play_queue_idx_) {
            --play_queue_idx_;
        } else if (from > play_queue_idx_ && to <= play_queue_idx_) {
            ++play_queue_idx_;
        }
        pending_shuffle_next_idx_ = -1;
        SyncGaplessNextToEngine();
    }

    void MoveQueueItem(int idx, int delta) {
        int dst = idx + delta;
        if (idx < 0 || dst < 0 || idx >= static_cast<int>(play_queue_.size()) || dst >= static_cast<int>(play_queue_.size())) return;
        std::swap(play_queue_[static_cast<size_t>(idx)], play_queue_[static_cast<size_t>(dst)]);
        if (play_queue_idx_ == idx) play_queue_idx_ = dst;
        else if (play_queue_idx_ == dst) play_queue_idx_ = idx;
        pending_shuffle_next_idx_ = -1;
        SyncGaplessNextToEngine();
    }

    void RemoveQueueItem(int idx) {
        if (idx < 0 || idx >= static_cast<int>(play_queue_.size())) return;
        play_queue_.erase(play_queue_.begin() + idx);
        if (play_queue_.empty()) {
            play_queue_idx_ = -1;
        } else if (idx < play_queue_idx_) {
            --play_queue_idx_;
        } else if (idx == play_queue_idx_) {
            play_queue_idx_ = std::min(play_queue_idx_, static_cast<int>(play_queue_.size()) - 1);
        }
        pending_shuffle_next_idx_ = -1;
        SyncGaplessNextToEngine();
    }

    void RecordEngineLog(const char* tag, const std::string& line) {
        if (line.empty()) return;
        std::time_t now = std::time(nullptr);
        std::tm tm{}; localtime_s(&tm, &now);
        char ts[24];
        std::snprintf(ts, sizeof(ts), "[%02d:%02d:%02d] ", tm.tm_hour, tm.tm_min, tm.tm_sec);
        recent_engine_logs_.push_back(std::string(ts) + tag + line);
        while (recent_engine_logs_.size() > 120) recent_engine_logs_.pop_front();
    }

    void PersistEngineLastLog() {
        if (recent_engine_logs_.empty()) return;
        std::error_code ec;
        auto log_dir = std::filesystem::path(config_dir_) / L"logs";
        std::filesystem::create_directories(log_dir, ec);
        std::ofstream f(log_dir / L"engine-last.log", std::ios::binary | std::ios::trunc);
        if (!f) return;
        for (const auto& l : recent_engine_logs_) f << l << "\n";
    }

    void TogglePlayPause() {
        if (active_ && !active_player_session_) return;
        if (active_ && active_player_session_) {
            if (player_is_playing_) {
                engine_->SendCommand("pause");
                player_is_playing_ = false;
                spectrum_.SoftSilence();
                UpdateAnimTimer();
            }
            else if (has_now_playing_) { engine_->SendCommand("resume_play"); player_is_playing_ = true; UpdateAnimTimer(); }
            else if (!tracks_.empty()) PlayTrackAt(selected_track_idx_ >= 0 ? selected_track_idx_ : 0);
            footer_reg_.MarkDirty(); SchedulePartialRedraw(footer_reg_.rect);
            return;
        }
        if (!tracks_.empty()) PlayTrackAt(selected_track_idx_ >= 0 ? selected_track_idx_ : 0);
        else if (has_now_playing_) PlayTrackInfo(now_playing_track_);
    }

    static std::string BuildPlayCommand(const TrackInfo& tr) {
        if (tr.is_cue_track) {
            char rb[96];
            std::snprintf(rb, sizeof(rb), "play_range %.4f %.4f ", tr.cue_start_sec, tr.cue_end_sec);
            return std::string(rb) + theme::WideToUtf8(tr.file_path);
        }
        return "play " + theme::WideToUtf8(tr.file_path);
    }

    static std::string BuildQueueNextCommand(uint64_t token, const TrackInfo& tr) {
        if (tr.is_cue_track) {
            char rb[128];
            std::snprintf(rb, sizeof(rb), "queue_next_range %llu %.4f %.4f ",
                          static_cast<unsigned long long>(token), tr.cue_start_sec, tr.cue_end_sec);
            return std::string(rb) + theme::WideToUtf8(tr.file_path);
        }
        char tb[48];
        std::snprintf(tb, sizeof(tb), "queue_next %llu ", static_cast<unsigned long long>(token));
        return std::string(tb) + theme::WideToUtf8(tr.file_path);
    }

    void LoadArtForTrack(const TrackInfo& tr) {
        current_art_bmp_.Reset();
        current_art_blur_bmp_.Reset();
        std::vector<uint8_t> emb;
        audio_tags::ReadTrack(tr.file_path, &emb);
        if (!emb.empty()) {
            current_art_bmp_ = gpu_.DecodeImageFromMemory(emb.data(), emb.size(), 512);
            current_art_blur_bmp_ = gpu_.DecodeBlurredImageFromMemory(emb.data(), emb.size(), 96, 7);
        }
        if (!current_art_bmp_) {
            auto cv = audio_tags::FindFolderCover(tr.file_path);
            if (!cv.empty()) {
                current_art_bmp_ = gpu_.DecodeImageFromFile(cv, 512);
                current_art_blur_bmp_ = gpu_.DecodeBlurredImageFromFile(cv, 96, 7);
            }
        }
    }

    int PickNextQueueIndex(bool auto_advance) {
        const auto& q = play_queue_;
        int n = static_cast<int>(q.size());
        if (n <= 0) return -1;
        int cur = play_queue_idx_;
        if (cur < 0 || cur >= n) cur = 0;
        if (auto_advance && repeat_mode_ == 2) return cur;
        if (shuffle_ && n > 1) {
            if (pending_shuffle_next_idx_ >= 0 && pending_shuffle_next_idx_ < n && pending_shuffle_next_idx_ != cur) {
                return pending_shuffle_next_idx_;
            }
            static std::mt19937 rng{ std::random_device{}() };
            std::uniform_int_distribution<int> d(0, n - 1);
            int next = cur;
            for (int k = 0; k < 8 && next == cur; ++k) next = d(rng);
            pending_shuffle_next_idx_ = next;
            return next;
        }
        if (cur + 1 < n) return cur + 1;
        if (!auto_advance || repeat_mode_ == 1) return 0;
        return -1;
    }

    void SyncGaplessNextToEngine() {
        if (!engine_ || !active_ || !active_player_session_ || stopping_) {
            queued_next_token_ = 0;
            queued_next_idx_ = -1;
            return;
        }
        if (!prefs_.gapless_playback) {
            queued_next_token_ = 0;
            queued_next_idx_ = -1;
            engine_->SendCommand("clear_next");
            return;
        }
        if (play_queue_.empty()) {
            queued_next_token_ = 0;
            queued_next_idx_ = -1;
            engine_->SendCommand("clear_next");
            return;
        }
        int next_idx = PickNextQueueIndex(true);
        if (next_idx < 0 || next_idx >= static_cast<int>(play_queue_.size())) {
            queued_next_token_ = 0;
            queued_next_idx_ = -1;
            engine_->SendCommand("clear_next");
            return;
        }
        queued_next_token_ = ++gapless_token_seq_;
        queued_next_idx_ = next_idx;
        queued_next_track_ = play_queue_[static_cast<size_t>(next_idx)];
        engine_->SendCommand(BuildQueueNextCommand(queued_next_token_, queued_next_track_));
    }

    void PlayTrackInfo(const TrackInfo& tr) {
        if (active_ && !active_player_session_) return;
        now_playing_track_ = tr;
        has_now_playing_ = true;
        pending_shuffle_next_idx_ = -1;
        queued_next_token_ = 0;
        queued_next_idx_ = -1;
        SyncPlayingTrackIndexFromNowPlaying();
        player_pos_sec_ = 0.0;
        player_dur_sec_ = tr.duration_sec;
        LoadArtForTrack(tr);
        RequestLyricsForCurrentTrack(false);
        std::string play_cmd = BuildPlayCommand(tr);
        if (active_ && active_player_session_ && !stopping_) {
            engine_->SendCommand(play_cmd);
            player_is_playing_ = true;
            SyncGaplessNextToEngine();
        } else {
            StartSession(true, play_cmd);
        }
        footer_reg_.MarkDirty(); player_list_reg_.MarkDirty(); footer_reg_.MarkDirty();
        dirty_.MarkFull(); RenderFrame(true);
    }

    // Build playback queue scoped to the selected album (or current playlist when viewing a playlist)
    void BuildQueueForTrack(int idx) {
        play_queue_.clear();
        play_queue_idx_ = -1;
        if (idx < 0 || idx >= static_cast<int>(tracks_.size())) return;

        // When playing inside an explicit Playlist, enqueue that playlist's tracks
        if (viewing_playlist_idx_ >= 0) {
            play_queue_ = tracks_;
            play_queue_idx_ = idx;
            return;
        }

        // Otherwise, enqueue ONLY the tracks belonging to the selected/matching album
        int album_idx = -1;
        if (active_album_detail_ >= 0 && active_album_detail_ < static_cast<int>(albums_.size())) {
            const auto& ag = albums_[static_cast<size_t>(active_album_detail_)];
            if (std::find(ag.track_indices.begin(), ag.track_indices.end(), idx) != ag.track_indices.end()) {
                album_idx = active_album_detail_;
            }
        }
        if (album_idx < 0) {
            for (size_t ai = 0; ai < albums_.size(); ++ai) {
                const auto& ti = albums_[ai].track_indices;
                if (std::find(ti.begin(), ti.end(), idx) != ti.end()) {
                    album_idx = static_cast<int>(ai);
                    break;
                }
            }
        }

        if (album_idx >= 0) {
            const auto& ag = albums_[static_cast<size_t>(album_idx)];
            play_queue_.reserve(ag.track_indices.size());
            for (int ti : ag.track_indices) {
                if (ti >= 0 && ti < static_cast<int>(tracks_.size())) {
                    if (ti == idx) play_queue_idx_ = static_cast<int>(play_queue_.size());
                    play_queue_.push_back(tracks_[static_cast<size_t>(ti)]);
                }
            }
        }
        if (play_queue_.empty()) {
            play_queue_.push_back(tracks_[static_cast<size_t>(idx)]);
            play_queue_idx_ = 0;
        } else if (play_queue_idx_ < 0) {
            play_queue_idx_ = 0;
        }
    }

    void PlayTrackAt(int idx) {
        if (idx < 0 || idx >= static_cast<int>(tracks_.size())) return;
        if (active_ && !active_player_session_) return;
        selected_track_idx_ = idx;
        BuildQueueForTrack(idx);
        PlayTrackInfo(tracks_[static_cast<size_t>(idx)]);
    }

    void PlayPrevNext(int delta) {
        if (!play_queue_.empty()) {
            int n = static_cast<int>(play_queue_.size());
            int cur = (play_queue_idx_ >= 0 && play_queue_idx_ < n) ? play_queue_idx_ : 0;
            int next = cur;
            if (shuffle_ && n > 1) {
                static std::mt19937 rng{ std::random_device{}() };
                std::uniform_int_distribution<int> d(0, n - 1);
                for (int k = 0; k < 6 && next == cur; ++k) next = d(rng);
            } else {
                next = (cur + delta + n) % n;
            }
            play_queue_idx_ = next;
            PlayTrackInfo(play_queue_[static_cast<size_t>(next)]);
            return;
        }
        if (tracks_.empty()) return;
        int n = static_cast<int>(tracks_.size());
        int cur = playing_track_idx_ >= 0 ? playing_track_idx_ : 0;
        int next = (cur + delta + n) % n;
        PlayTrackAt(next);
    }

    void StartSession(bool player_mode, const std::string& initial_play_cmd) {
        if (active_ || close_pending_ || !engine_) return;
        if (prefs_.output == "native" && prefs_.output_driver.empty()) {
            SetStatus(T(L"開始できません", L"Cannot Start"), T(L"「詳細設定」から ASIOドライバ出力 を選択してください。", L"Select ASIO Driver Output in Settings."), "error");
            if (player_mode) ShowPlayerToast(T(L"詳細設定 → オーディオ入出力 から ASIOドライバ出力 を選択してください。", L"Select ASIO Driver Output in Settings → Audio I/O."), {}, true);
            dirty_.MarkFull(); RenderFrame(true); return;
        }
        if (prefs_.output != "native" && prefs_.output_endpoint.empty()) {
            SetStatus(T(L"開始できません", L"Cannot Start"), T(L"「詳細設定」から WASAPI出力先 を選択してください。", L"Select WASAPI Output Device in Settings."), "error");
            if (player_mode) ShowPlayerToast(T(L"詳細設定 → オーディオ入出力 から WASAPI出力先 を選択してください。", L"Select WASAPI Output Device in Settings → Audio I/O."), {}, true);
            dirty_.MarkFull(); RenderFrame(true); return;
        }
        if (player_toast_is_error_) {
            player_toast_text_.clear();
            player_toast_is_error_ = false;
            KillTimer(hwnd_, kToastTimerId);
        }
        SaveAllNow();
        dsp_.WriteEngineConfig(dsp_engine_cfg_path_);
        active_ = true;
        active_player_session_ = player_mode;
        stopping_ = false;
        player_is_playing_ = player_mode && !initial_play_cmd.empty();
        live_input_text_.clear(); live_output_headline_.clear(); live_output_subline_.clear();
        live_backend_.clear(); live_predsp_info_.clear(); live_speed_x_ = 0.0;
        spectrum_.Reset(); spectrum_.SetSyncDelayMs(prefs_.buffer_ms + 120);

        std::string err;
        if (!engine_->Start(prefs_, muted_, dsp_engine_cfg_path_, player_mode, err)) {
            active_ = false; active_player_session_ = false; player_is_playing_ = false;
            SetStatus(T(L"開始失敗", L"Start Failed"), theme::Utf8ToWide(err), "error");
            dirty_.MarkFull(); RenderFrame(true); return;
        }
        if (player_mode && !initial_play_cmd.empty()) {
            engine_->SendCommand(initial_play_cmd);
            SyncGaplessNextToEngine();
        }
        SetStatus(T(L"準備中", L"Starting"), T(L"変換エンジンを起動しています…", L"Starting real-time audio engine…"), "waiting");
        ComputeLayout(false);
        InvalidateAllRegions();
        UpdateAnimTimer();
        UpdateEnvPollTimer();
        RenderFrame(true);
    }

    void StopSession() {
        if (!active_ || !engine_) return;
        if (stopping_) { engine_->ForceStop(); return; }
        stopping_ = true; player_is_playing_ = false;
        SetStatus(T(L"停止中…", L"Stopping…"), T(L"DAC出力と変換エンジンを終了しています…", L"Closing DAC output…"), "waiting");
        engine_->RequestStop();
        RebuildInteractiveRects();
        InvalidateAllRegions();
        RenderFrame(true);
    }

    void ProcessEngineEvents() {
        if (!engine_) return;
        std::vector<EngineEvent> evs;
        engine_->PopEvents(evs);
        bool spec_upd = false, ui_dirty = false;
        for (auto& ev : evs) {
            if (ev.kind == EngineEvent::Kind::ScanDone) {
                catalog_ = std::move(ev.catalog);
                AutoSelectDeviceIfEmpty();
                EnsureValidModulator();
                InvalidateAllRegions();
                ui_dirty = true;
                if (prefs_.auto_start && !active_ && !auto_start_done_) {
                    auto_start_done_ = true;
                    external_source_mode_ = true;
                    if (active_tab_ == MainTab::NowPlaying || active_tab_ == MainTab::Player) active_tab_ = MainTab::Home;
                    StartSession(false, "");
                }
            } else if (ev.kind == EngineEvent::Kind::Exited) {
                RecordEngineLog("EXIT ", "code=" + std::to_string(ev.exit_code));
                if (ev.exit_code != 0) PersistEngineLastLog();
                active_ = false; active_player_session_ = false; stopping_ = false; player_is_playing_ = false;
                live_speed_x_ = 0.0; live_norm_gain_db_ = 0.0; live_norm_active_ = false;
                live_input_text_.clear(); live_output_headline_.clear(); live_output_subline_.clear();
                spectrum_.SoftSilence();
                if (close_pending_) { DestroyWindow(hwnd_); return; }
                if (ev.exit_code != 0 && state_kind_ != "error") {
                    SetStatus(T(L"確認が必要", L"Attention"), T(L"エンジン終了 (code=", L"Engine exited (code=") + std::to_wstring(ev.exit_code) + L")", "error");
                } else if (ev.exit_code == 0) {
                    UpdateEnvironmentStatus();
                }
                ComputeLayout(false);
                InvalidateAllRegions();
                UpdateAnimTimer();
                ui_dirty = true;
            } else if (ev.kind == EngineEvent::Kind::StderrLine) {
                if (!ev.text.empty()) {
                    RecordEngineLog("ERR  ", ev.text);
                    PersistEngineLastLog();
                    if (!stopping_) {
                        std::wstring detail = FormatOutputErrorHint(ev.text);
                        SetStatus(T(L"確認が必要", L"Attention"), detail, "error");
                        if (active_player_session_ || active_tab_ == MainTab::Player) {
                            ShowPlayerToast(detail, {}, true);
                        }
                        ui_dirty = true;
                    }
                }
            } else if (ev.kind == EngineEvent::Kind::StdoutLine) {
                if (!ev.text.empty() && ev.text.rfind("@spec\t", 0) != 0 && ev.text.rfind("@pos\t", 0) != 0 &&
                    ev.text.rfind("@speed\t", 0) != 0 && ev.text.rfind("@norm\t", 0) != 0) {
                    RecordEngineLog("OUT  ", ev.text);
                }
                if (HandleStdoutLine(ev.text, spec_upd)) ui_dirty = true;
            }
        }
        if (ui_dirty) { dirty_.MarkFull(); RenderFrame(true); }
        else if (spec_upd) UpdateAnimTimer();
    }

    bool HandleStdoutLine(const std::string& line, bool& spec_upd) {
        if (line.rfind("@spec\t", 0) == 0) {
            if (active_ && !stopping_) { ParseSpecLine(line); spec_upd = true; }
            return false;
        }
        if (line.rfind("@predsp\t", 0) == 0) {
            live_predsp_info_ = line.substr(8);
            home_signal_reg_.MarkDirty(); return true;
        }
        if (line.rfind("@speed\t", 0) == 0) {
            try {
                double s = std::stod(line.substr(7));
                if (s > 0.0) {
                    live_speed_x_ = s;
                    home_signal_reg_.MarkDirty();
                    header_reg_.MarkDirty();
                    // Avoid blocking synchronous Present1 inside WM_ENGINE_EVENT while FramePacer is running
                    if (!anim_timer_on_ && active_tab_ == MainTab::Home) SchedulePartialRedraw(home_signal_reg_.rect);
                }
            } catch (...) {}
            return false;
        }
        if (line.rfind("@pos\t", 0) == 0) {
            double p = 0, d = 0; int pl = 0;
            if (std::sscanf(line.c_str() + 5, "%lf,%lf,%d", &p, &d, &pl) == 3) {
                if (!dragging_seek_ && !dragging_np_seek_) {
                    player_pos_sec_ = p;
                    last_pos_base_sec_ = p;
                    last_pos_recv_sec_ = NowSec();
                }
                if (d > 0.0) player_dur_sec_ = d;
                player_is_playing_ = (pl != 0);
                footer_reg_.MarkDirty();
                if (now_playing_open_ || anim_timer_on_) {
                    UpdateAnimTimer();
                } else {
                    SchedulePartialRedraw(footer_reg_.rect);
                }
            }
            return false;
        }
        if (line.rfind("@norm\t", 0) == 0) {
            double gdb = 0.0; int act = 0, md = 0;
            if (std::sscanf(line.c_str() + 6, "%lf,%d,%d", &gdb, &act, &md) >= 2) {
                bool changed = (std::fabs(gdb - live_norm_gain_db_) > 0.04) || ((act != 0) != live_norm_active_);
                live_norm_gain_db_ = gdb;
                live_norm_active_ = (act != 0);
                if (changed) {
                    home_volume_reg_.MarkDirty();
                    if (!anim_timer_on_ && active_tab_ == MainTab::Home) SchedulePartialRedraw(home_volume_reg_.rect);
                }
            }
            return false;
        }
        if (line.rfind("@gapless_advance\t", 0) == 0) {
            unsigned long long tok = 0;
            unsigned sr = 0, ch = 0, bits = 0, kbps = 0; double dur = 0; char codec_b[64]{};
            int matched = std::sscanf(line.c_str() + 17, "%llu,%u,%u,%u,%lf,%63[^,],%u", &tok, &sr, &ch, &bits, &dur, codec_b, &kbps);
            if (matched >= 5 && tok != 0 && tok == queued_next_token_) {
                play_queue_idx_ = queued_next_idx_;
                now_playing_track_ = queued_next_track_;
                has_now_playing_ = true;
                pending_shuffle_next_idx_ = -1;
                queued_next_token_ = 0;
                queued_next_idx_ = -1;
                SyncPlayingTrackIndexFromNowPlaying();
                player_pos_sec_ = 0.0;
                if (dur > 0.0) {
                    player_dur_sec_ = dur;
                    now_playing_track_.duration_sec = dur;
                } else {
                    player_dur_sec_ = now_playing_track_.duration_sec;
                }
                const bool is_dsd = now_playing_track_.IsDsd() || std::strncmp(codec_b, "DSD", 3) == 0;
                if (sr > 0 && !(is_dsd && now_playing_track_.sample_rate >= 1000000)) {
                    now_playing_track_.sample_rate = static_cast<int>(sr);
                }
                if (bits > 0) now_playing_track_.bit_depth = static_cast<int>(bits);
                if (matched >= 7 && kbps > 0) now_playing_track_.bitrate_kbps = static_cast<int>(kbps);
                if (playing_track_idx_ >= 0 && playing_track_idx_ < static_cast<int>(tracks_.size())) {
                    auto& tr = tracks_[static_cast<size_t>(playing_track_idx_)];
                    if (sr > 0 && !(tr.IsDsd() && tr.sample_rate >= 1000000)) tr.sample_rate = static_cast<int>(sr);
                    if (bits > 0) tr.bit_depth = static_cast<int>(bits);
                    if (dur > 0.0) tr.duration_sec = dur;
                    if (matched >= 7 && kbps > 0) tr.bitrate_kbps = static_cast<int>(kbps);
                }
                LoadArtForTrack(now_playing_track_);
                RequestLyricsForCurrentTrack(false);
                player_is_playing_ = true;
                SyncGaplessNextToEngine();
                footer_reg_.MarkDirty();
                player_list_reg_.MarkDirty();
                footer_reg_.MarkDirty();
                return true;
            }
            return false;
        }
        if (line.rfind("@track\t", 0) == 0) {
            unsigned sr = 0, ch = 0, bits = 0, kbps = 0; double dur = 0; char codec_b[64]{};
            int matched = std::sscanf(line.c_str() + 7, "%u,%u,%u,%lf,%63[^,],%u", &sr, &ch, &bits, &dur, codec_b, &kbps);
            if (matched >= 4) {
                if (dur > 0.0) player_dur_sec_ = dur;
                const bool is_dsd_codec = std::strncmp(codec_b, "DSD", 3) == 0;
                if (has_now_playing_) {
                    if (sr > 0 && !((now_playing_track_.IsDsd() || is_dsd_codec) && now_playing_track_.sample_rate >= 1000000))
                        now_playing_track_.sample_rate = static_cast<int>(sr);
                    if (bits > 0) now_playing_track_.bit_depth = static_cast<int>(bits);
                    if (dur > 0.0) now_playing_track_.duration_sec = dur;
                    if (matched >= 6 && kbps > 0) now_playing_track_.bitrate_kbps = static_cast<int>(kbps);
                }
                if (playing_track_idx_ >= 0 && playing_track_idx_ < static_cast<int>(tracks_.size())) {
                    auto& tr = tracks_[static_cast<size_t>(playing_track_idx_)];
                    if (sr > 0 && !((tr.IsDsd() || is_dsd_codec) && tr.sample_rate >= 1000000))
                        tr.sample_rate = static_cast<int>(sr);
                    if (bits > 0) tr.bit_depth = static_cast<int>(bits);
                    if (dur > 0.0) tr.duration_sec = dur;
                    if (matched >= 6 && kbps > 0) tr.bitrate_kbps = static_cast<int>(kbps);
                }
                footer_reg_.MarkDirty(); return true;
            }
            return false;
        }
        if (line.rfind("@eof\t", 0) == 0) {
            if (active_ && active_player_session_ && !stopping_ && (!play_queue_.empty() || !tracks_.empty())) {
                int qn = static_cast<int>(play_queue_.size());
                if (repeat_mode_ == 2 && has_now_playing_) PlayTrackInfo(now_playing_track_);
                else if (repeat_mode_ == 1 || shuffle_ || (qn > 0 && play_queue_idx_ + 1 < qn) || (qn == 0 && playing_track_idx_ + 1 < static_cast<int>(tracks_.size()))) PlayPrevNext(+1);
                else { player_is_playing_ = false; footer_reg_.MarkDirty(); return true; }
            }
            return false;
        }
        if (line.rfind("@playerr\t", 0) == 0) {
            std::wstring detail = FormatOutputErrorHint(line.substr(9));
            SetStatus(T(L"再生エラー", L"Playback Error"), detail, "error");
            ShowPlayerToast(detail, {}, true);
            return true;
        }
        if (line.rfind("@reconnect\t", 0) == 0) {
            std::wstring reason = theme::Utf8ToWide(line.substr(11));
            std::wstring detail = T(L"DAC 再接続待機中: ", L"Waiting for DAC reconnection: ") + reason;
            SetStatus(T(L"再接続待機", L"Reconnecting"), detail, "reconnecting");
            if (active_player_session_) ShowPlayerToast(detail, {}, true);
            return true;
        }
        if (line.rfind("@bridge\t", 0) == 0) {
            std::string st = line.substr(8);
            if (st == "waiting") {
                live_speed_x_ = 0.0; spectrum_.SoftSilence(); UpdateAnimTimer();
                SetStatus(T(L"入力待機", L"Standby"),
                          active_player_session_ ? T(L"PLAYER 画面から曲を選んで再生してください。", L"Select a track in PLAYER.")
                                                 : T(L"プレーヤー出力で「Aurallis Core」を選び再生してください。", L"Waiting for audio stream…"), "waiting");
                return true;
            } else if (st == "buffering") {
                SetStatus(T(L"バッファ中", L"Buffering"), T(L"初期バッファを充填しています…", L"Filling initial buffer…"), "buffering");
                return true;
            } else if (st == "playing") {
                SetStatus(T(L"出力中", L"Playing"), T(L"リアルタイム高精細変換が稼働しています。", L"Real-time high-precision audio active."), "playing");
                return true;
            } else if (st == "reconnecting") {
                spectrum_.SoftSilence(); UpdateAnimTimer();
                SetStatus(T(L"再接続待機", L"Reconnecting"), T(L"DAC 再接続を待機しています…", L"Waiting for DAC reconnection…"), "reconnecting");
                return true;
            }
        }
        if (line.rfind("PCM ", 0) == 0) {
            auto pipe = line.find(" | ");
            std::string route = pipe != std::string::npos ? line.substr(0, pipe) : line;
            if (pipe != std::string::npos) live_backend_ = theme::Utf8ToWide(line.substr(pipe + 3));
            auto arrow = route.find(" -> ");
            if (arrow != std::string::npos) {
                live_input_text_ = theme::Utf8ToWide(route.substr(0, arrow));
                std::string dst = route.substr(arrow + 4);
                auto sl = dst.find(" / ");
                live_output_headline_ = theme::Utf8ToWide(sl != std::string::npos ? dst.substr(0, sl) : dst);
                live_output_subline_ = sl != std::string::npos ? theme::Utf8ToWide(dst.substr(sl + 3)) : L"";
            }
            home_signal_reg_.MarkDirty(); return true;
        }
        return false;
    }

    void ParseSpecLine(const std::string& line) {
        std::vector<int> vals; vals.reserve(40);
        const char* p = line.c_str() + 6;
        while (*p) {
            char* end = nullptr;
            long v = std::strtol(p, &end, 10);
            if (end == p) break;
            vals.push_back(static_cast<int>(v));
            p = (*end == ',') ? (end + 1) : end;
        }
        int offset = 0, delay_ms = -1;
        if (vals.size() >= 35) { delay_ms = vals[0]; offset = 1; }
        else if (vals.size() < 34) return;
        float l = vals[static_cast<size_t>(offset)] / 99.0f;
        float r = vals[static_cast<size_t>(offset + 1)] / 99.0f;
        std::array<float, 32> b{};
        for (int i = 0; i < 32; ++i) b[static_cast<size_t>(i)] = vals[static_cast<size_t>(offset + 2 + i)] / 99.0f;
        float dbl = -99.9f, dbr = -99.9f; int ovr = 0;
        size_t ext = static_cast<size_t>(offset + 34);
        if (vals.size() >= ext + 3) { dbl = vals[ext] / 10.0f; dbr = vals[ext + 1] / 10.0f; ovr = vals[ext + 2]; }
        spectrum_.PushFrame(NowSec(), l, r, b, delay_ms, dbl, dbr, ovr);
    }

    bool AnyScrollerActive() const {
        return album_scroller_.active || track_scroller_.active ||
               folder_scroller_.active || playlist_scroller_.active ||
               np_lyrics_scroller_.active || np_queue_scroller_.active ||
               popup_scroller_.active || modal_scroller_.active ||
               settings_scroller_.active;
    }

    void UpdateAnimTimer() {
        // Pause pacer completely during live window resize/move so 240fps never competes with WM_SIZE!
        if (minimized_ || in_size_move_) {
            anim_timer_on_ = false;
            frame_pacer_.Configure(false, prefs_.ui_fps_limit);
            return;
        }
        bool transitioning = (tab_anim_t_ < 1.0f);
        bool scrolling = AnyScrollerActive();
        bool need_spec = active_ || spectrum_.HasEnergy();
        bool need_np = now_playing_open_ && (player_is_playing_ || np_lyrics_animating_ || ((np_show_spectrum_ || np_show_vu_) && need_spec));
        bool need = transitioning || scrolling || need_spec || need_np;
        if (need && !anim_timer_on_) {
            anim_timer_on_ = true;
            last_frame_sec_ = NowSec();
        } else if (!need && anim_timer_on_) {
            anim_timer_on_ = false;
        }
        // Cap tab transitions to smooth 60fps; run full configured FPS (60..240) during playback, lyrics & smooth inertial scroll!
        int eff_fps = (transitioning && !scrolling) ? std::min(60, prefs_.ui_fps_limit) : prefs_.ui_fps_limit;
        frame_pacer_.Configure(need, eff_fps);
    }

    void OnAnimTick() {
        if (in_size_move_) return;
        double now = NowSec();
        float dt = static_cast<float>(std::clamp(now - last_frame_sec_, 0.0005, 0.1));
        last_frame_sec_ = now;
        bool changed = false;
        bool transitioning = (tab_anim_t_ < 1.0f);
        if (transitioning) {
            tab_anim_t_ = std::min(1.0f, tab_anim_t_ + dt / 0.14f);
            if (tab_anim_t_ >= 1.0f) {
                ComputeLayout(false);
                UpdateAnimTimer();
            }
            dirty_.MarkFull(); changed = true;
        }

        // Smooth inertial wheel scrolling (frame-rate independent exponential friction)
        if (modal_scroller_.active) {
            if (!info_modal_open_ && !guide_modal_open_) modal_scroller_.Stop();
            else if (modal_scroller_.Step(dt, modal_scroll_y_, modal_max_scroll_)) { dirty_.MarkFull(); changed = true; }
        }
        if (settings_scroller_.active) {
            if (active_tab_ != MainTab::Settings || settings_subtab_ != 0) settings_scroller_.Stop();
            else if (settings_scroller_.Step(dt, settings_scroll_y_, settings_max_scroll_)) {
                RebuildInteractiveRects();
                settings_io_reg_.MarkDirty();
                settings_engine_reg_.MarkDirty();
                dirty_.MarkFull();
                changed = true;
            }
        }
        if (popup_scroller_.active) {
            if (!popup_.open) popup_scroller_.Stop();
            else if (popup_scroller_.Step(dt, popup_.scroll_y, popup_.MaxScroll())) { dirty_.MarkFull(); changed = true; }
        }
        if (folder_scroller_.active) {
            float view_h = std::max(1.0f, theme::RectH(pl_side_list_rect_) - 4.0f);
            float max_s = std::max(0.0f, static_cast<float>(folder_tree_.size()) * 28.0f - view_h);
            if (folder_scroller_.Step(dt, folder_tree_scroll_y_, max_s)) {
                header_reg_.MarkDirty();
                dirty_.AddRectDip(header_reg_.rect, gpu_.Scale(), gpu_.WidthPx(), gpu_.HeightPx());
                changed = true;
            }
        }
        if (playlist_scroller_.active) {
            float view_h = std::max(1.0f, theme::RectH(pl_side_list_rect_) - 4.0f);
            float max_s = std::max(0.0f, static_cast<float>(lib_.playlists.size()) * 32.0f - view_h);
            if (playlist_scroller_.Step(dt, playlist_scroll_y_, max_s)) {
                header_reg_.MarkDirty();
                dirty_.AddRectDip(header_reg_.rect, gpu_.Scale(), gpu_.WidthPx(), gpu_.HeightPx());
                changed = true;
            }
        }
        if (album_scroller_.active) {
            if (active_tab_ != MainTab::Player || lib_.view_mode != 0 || active_album_detail_ >= 0) {
                album_scroller_.Stop();
            } else {
                D2D1_RECT_F tr{}; float vh = 0, th = 0, sy = 0, ms = 0;
                GetListScrollbarMetrics(tr, vh, th, sy, ms);
                if (album_scroller_.Step(dt, album_scroll_y_, ms)) {
                    player_list_reg_.MarkDirty();
                    dirty_.AddRectDip(player_list_reg_.rect, gpu_.Scale(), gpu_.WidthPx(), gpu_.HeightPx());
                    changed = true;
                }
            }
        }
        if (track_scroller_.active) {
            if (active_tab_ != MainTab::Player || (lib_.view_mode == 0 && active_album_detail_ < 0)) {
                track_scroller_.Stop();
            } else {
                D2D1_RECT_F tr{}; float vh = 0, th = 0, sy = 0, ms = 0;
                GetListScrollbarMetrics(tr, vh, th, sy, ms);
                if (track_scroller_.Step(dt, track_scroll_y_, ms)) {
                    player_list_reg_.MarkDirty();
                    dirty_.AddRectDip(player_list_reg_.rect, gpu_.Scale(), gpu_.WidthPx(), gpu_.HeightPx());
                    changed = true;
                }
            }
        }

        // Smooth 60-240fps synced lyrics auto-scroll, continuous focus-index easing & Now Playing live spectrum
        if (now_playing_open_) {
            bool np_dirty = false;
            np_lyrics_animating_ = false;
            if (np_lyrics_scroller_.active) {
                auto sb = GetActiveNpScrollbar();
                if (np_right_tab_ != 0 || !has_current_lyrics_) np_lyrics_scroller_.Stop();
                else if (np_lyrics_scroller_.Step(dt, np_lyrics_scroll_y_, sb.max_scroll)) {
                    np_lyrics_manual_until_ = std::max(np_lyrics_manual_until_, now + 2.5);
                    np_dirty = true;
                }
            }
            if (np_queue_scroller_.active) {
                auto sb = GetActiveNpScrollbar();
                if (np_right_tab_ != 1) np_queue_scroller_.Stop();
                else if (np_queue_scroller_.Step(dt, np_queue_scroll_y_, sb.max_scroll)) {
                    np_dirty = true;
                }
            }
            if (np_right_tab_ == 0 && has_current_lyrics_ && current_lyrics_.is_synced) {
                double eff_pos = EffectivePlayerPosSec();
                int act = nowplaying::FindActiveLyricIndex(current_lyrics_, eff_pos);
                if (act >= 0) {
                    // Continuously ease floating-point active lyric index so font scale & alpha never snap/glitch!
                    float target_focus = static_cast<float>(act);
                    if (np_lyrics_focus_idx_ < 0.0f || std::fabs(target_focus - np_lyrics_focus_idx_) > 4.0f) {
                        np_lyrics_focus_idx_ = target_focus;
                        np_dirty = true;
                    } else {
                        float fdiff = target_focus - np_lyrics_focus_idx_;
                        if (std::fabs(fdiff) > 0.004f) {
                            np_lyrics_focus_idx_ += fdiff * (1.0f - std::exp(-dt * 11.0f));
                            np_lyrics_animating_ = true;
                            np_dirty = true;
                        } else if (fdiff != 0.0f) {
                            np_lyrics_focus_idx_ = target_focus;
                            np_dirty = true;
                        }
                    }

                    if (!dragging_np_scrollbar_ && !np_lyrics_scroller_.active && now >= np_lyrics_manual_until_) {
                        auto sb = GetActiveNpScrollbar();
                        float row_h = nowplaying::ComputeLyricRowH(prefs_.LyricsFontScale());
                        float target_y = std::clamp(act * row_h, 0.0f, sb.max_scroll);
                        float diff = target_y - np_lyrics_scroll_y_;
                        if (std::fabs(diff) > 0.12f) {
                            float ease = 1.0f - std::exp(-dt * 9.5f);
                            np_lyrics_scroll_y_ += diff * ease;
                            np_lyrics_animating_ = true;
                            np_dirty = true;
                        } else if (diff != 0.0f) {
                            np_lyrics_scroll_y_ = target_y;
                            np_dirty = true;
                        }
                    }
                }
            }
            bool spec_step = spectrum_.Step(now, dt);
            if (((np_show_spectrum_ || np_show_vu_) && (spec_step || active_)) || player_is_playing_ || active_) {
                np_dirty = true;
            }
            if (np_dirty) {
                dirty_.MarkFull();
                changed = true;
            }
        }
        // Temporarily pause main-tab spectrum updates during tab transitions & resize settle window!
        bool pause_spec = transitioning || (now < spec_pause_until_) || now_playing_open_;
        if (!pause_spec) {
            bool spec_step = spectrum_.Step(now, dt);
            if (active_tab_ == MainTab::Home && (spec_step || active_)) {
                dirty_.AddRectDip(home_spec_rect_, gpu_.Scale(), gpu_.WidthPx(), gpu_.HeightPx());
                changed = true;
            } else if (active_ && !changed) {
                // Steady-cadence 2x2px OLED VRR keepalive present across Library / PEQ / Settings during playback
                // prevents DXGI submission rate from dropping to 4Hz (POS ticks) and triggering OLED VRR flicker!
                dirty_.AddRectDip(D2D1::RectF(0.0f, 0.0f, 2.0f, 2.0f), gpu_.Scale(), gpu_.WidthPx(), gpu_.HeightPx());
                changed = true;
            }
        }
        // Coalesce telemetry-driven dirty regions (footer seekbar, sidebar speed, HOME cards) into the paced frame
        if (footer_reg_.visual_dirty || header_reg_.visual_dirty ||
            (active_tab_ == MainTab::Home && (home_signal_reg_.visual_dirty || home_volume_reg_.visual_dirty))) {
            changed = true;
        }
        // When DwmFlush() paces VSync in FramePacer, present immediately (syncInterval=0) right after VSync edge
        // so we never double-wait VSync (eliminating 120Hz <-> 60Hz missed flips & keeping Win32 input 100% responsive).
        if (changed) RenderFrame(!frame_pacer_.IsDwmPaced());
        else if (!pause_spec && !now_playing_open_) UpdateAnimTimer();
    }

    void EnsureValidModulator() {
        if (prefs_.IsPcm()) return;
        auto choices = BuildComboChoices(CMB_MOD);
        if (choices.empty()) return;
        std::string cur = prefs_.SelectedModulator();
        for (const auto& c : choices) if (c.value == cur) return;
        prefs_.SetSelectedModulator(choices[0].value);
    }

    void AutoSelectDeviceIfEmpty() {
        if (prefs_.output == "native" && prefs_.output_driver.empty() && !catalog_.drivers.empty()) {
            // Prefer dedicated hardware DAC ASIO drivers over onboard/generic wrappers when available
            auto is_generic_asio = [](const std::string& name) -> bool {
                std::string lo = name;
                for (auto& c : lo) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return lo.find("realtek") != std::string::npos ||
                       lo.find("asio4all") != std::string::npos ||
                       lo.find("fl studio") != std::string::npos ||
                       lo.find("voicemeeter") != std::string::npos ||
                       lo.find("steinberg built-in") != std::string::npos ||
                       lo.find("generic low latency") != std::string::npos;
            };
            std::string picked = catalog_.drivers[0].value;
            for (const auto& d : catalog_.drivers) {
                if (!is_generic_asio(d.value)) { picked = d.value; break; }
            }
            prefs_.output_driver = std::move(picked);
        }
        if (prefs_.output != "native" && prefs_.output_endpoint.empty() && !catalog_.endpoints.empty()) {
            prefs_.output_endpoint = catalog_.endpoints[0].value;
        }
    }

    void UpdateEnvPollTimer() {
        if (!hwnd_) return;
        bool want = !active_ && !minimized_ && (prefs_.input == "asio" || busy_asio_);
        if (want && !env_poll_timer_on_) {
            SetTimer(hwnd_, kEnvPollTimerId, 600, nullptr);
            env_poll_timer_on_ = true;
        } else if (!want && env_poll_timer_on_) {
            KillTimer(hwnd_, kEnvPollTimerId);
            env_poll_timer_on_ = false;
        }
    }

    void RefreshAsioBusyIfChanged() {
        if (active_) return;
        bool now_busy = (prefs_.input == "asio") && EngineBridge::IsAsioInUse();
        if (now_busy != busy_asio_) {
            UpdateEnvironmentStatus();
            RebuildInteractiveRects();
            dirty_.MarkFull();
            RenderFrame(true);
        } else {
            UpdateEnvPollTimer();
        }
    }

    void UpdateEnvironmentStatus() {
        if (active_) return;
        registered_ = EngineBridge::IsAsioDriverRegistered();
        busy_asio_ = (prefs_.input == "asio") && EngineBridge::IsAsioInUse();
        if (busy_asio_) {
            SetStatus(T(L"ドライバ使用中", L"Driver Busy"), T(L"既存プレーヤーを停止してから開始してください。", L"Stop existing player first."), "error");
        } else if (IsExternalMode()) {
            SetStatus(T(L"停止中", L"Stopped"), T(L"設定は自動保存 · 左上の「外部入力を開始」から開始", L"Auto-saved · Click 'Start External Input' at top-left"), "idle");
        } else {
            SetStatus(T(L"停止中", L"Stopped"), T(L"設定は自動保存 · ライブラリから曲を選んで再生開始", L"Auto-saved · Select a track in Library to play"), "idle");
        }
        UpdateEnvPollTimer();
    }

    void SetStatus(const std::wstring& l, const std::wstring& d, const std::string& k) {
        status_label_ = l; status_detail_ = d; state_kind_ = k;
        header_reg_.MarkDirty(); footer_reg_.MarkDirty(); home_signal_reg_.MarkDirty();
    }

    std::wstring FriendlyOutputName() const {
        if (prefs_.output == "native") return prefs_.output_driver.empty() ? T(L"未選択（詳細設定で選択）", L"Not Selected") : theme::Utf8ToWide(prefs_.output_driver);
        for (const auto& ep : catalog_.endpoints) if (ep.value == prefs_.output_endpoint) return ep.label;
        return prefs_.output_endpoint.empty() ? T(L"未選択（詳細設定で選択）", L"Not Selected") : theme::Utf8ToWide(prefs_.output_endpoint);
    }

    std::wstring FormatTargetHeadline() const {
        if (!live_output_headline_.empty() && active_) return live_output_headline_;
        if (prefs_.IsPcm()) { wchar_t b[32]; std::swprintf(b, 32, L"PCM %.0f kHz", prefs_.pcm_max_rate / 1000.0); return b; }
        return L"DSD" + std::to_wstring(prefs_.Rate());
    }

    std::wstring FormatTargetSubline() const {
        if (!live_output_subline_.empty() && active_) return live_output_subline_;
        if (prefs_.IsPcm()) {
            std::wstring mode = prefs_.output == "native" ? L"Native ASIO" : T(L"WASAPI排他", L"WASAPI Exclusive");
            return std::to_wstring(prefs_.pcm_bits) + L"-bit · " + theme::Utf8ToWide(prefs_.pcm_shaper) + L" · " + mode;
        }
        std::wstring fam = prefs_.output_family == "44" ? T(L"44.1 kHz系固定", L"44.1k Locked")
                         : (prefs_.output_family == "48" ? T(L"48 kHz系固定", L"48k Locked") : T(L"入力PCM追従", L"Follow PCM"));
        double mhz = (prefs_.output_family == "48" ? 0.048 : 0.0441) * prefs_.Rate();
        wchar_t b[96]; std::swprintf(b, 96, L"%ls · %.4f MHz · %ls", fam.c_str(), mhz, prefs_.output == "native" ? L"Native ASIO" : L"WASAPI DoP");
        return b;
    }

    void SaveAllNow() {
        prefs_.SaveToFile(config_path_);
        dsp_.SaveToFile(dsp_path_);
    }

    // Paths & Configs (stored in %LOCALAPPDATA%\AurallisCore\*.ini)
    std::wstring app_dir_, config_dir_, config_path_, dsp_path_, dsp_engine_cfg_path_, player_lib_path_, library_cache_path_;
    std::shared_ptr<audio_tags::LibraryMetadataCache> library_cache_;
    std::shared_ptr<std::atomic<uint64_t>> scan_gen_;
    std::shared_ptr<std::atomic<uint64_t>> search_idx_gen_;
    bool indexing_search_folders_ = false;
    Preferences prefs_;
    PreDspSettings dsp_;
    audio_tags::PlayerLibraryData lib_;
    DeviceCatalog catalog_;
    HWND hwnd_ = nullptr;
    float dpi_ = 96.0f;
    GpuContext gpu_;
    DirtyTracker dirty_;
    std::unique_ptr<EngineBridge> engine_;
    SpectrumState spectrum_;

    // GPU Cached Regions
    CachedRegion backdrop_reg_, header_reg_, footer_reg_;
    CachedRegion home_signal_reg_, home_controls_reg_, home_volume_reg_;
    CachedRegion dsp_spatial_reg_, dsp_peq_reg_, dsp_stage_reg_, dsp_loud_reg_, dsp_conv_reg_;
    CachedRegion player_side_reg_, player_deck_reg_, player_list_reg_;
    CachedRegion settings_bar_reg_, settings_io_reg_, settings_engine_reg_, about_reg_;

    // Dynamic & Interactive Rects
    D2D1_RECT_F canvas_rect_{};
    D2D1_RECT_F header_theme_rect_{};
    D2D1_RECT_F src_seg_bg_rect_{}, src_player_rect_{}, src_asio_rect_{};
    D2D1_RECT_F nav_nowplaying_rect_{}, sidebar_status_rect_{}, pl_side_seg_bg_rect_{}, pl_view_seg_bg_rect_{};
    D2D1_RECT_F transport_track_rect_{}, transport_mute_rect_{}, transport_vol_rect_{};
    D2D1_RECT_F home_spec_rect_{}, player_spec_rect_{};
    D2D1_RECT_F home_banner_rect_{}, home_banner_stop_rect_{};
    D2D1_RECT_F player_banner_rect_{}, player_banner_stop_rect_{};
    D2D1_RECT_F nav_settings_rect_{}, nav_peq_rect_{}, nav_home_rect_{}, nav_player_rect_{};
    D2D1_RECT_F start_btn_rect_{}, stop_btn_rect_{}, diag_btn_rect_{};
    D2D1_RECT_F amp_deck_rect_{}, amp_power_rect_{}, amp_voicing_rect_{}, amp_visual_rect_{};
    D2D1_RECT_F amp_int_label_rect_{};
    std::array<D2D1_RECT_F, 3> amp_int_rects_{};
    D2D1_POINT_2F home_dial_center_{}, player_dial_center_{};
    float home_dial_radius_ = 56.0f, player_dial_radius_ = 36.0f;
    D2D1_RECT_F home_mute_rect_{}, player_mute_rect_{};
    D2D1_RECT_F home_norm_box_rect_{}, home_norm_toggle_rect_{}, home_norm_mode0_rect_{}, home_norm_mode1_rect_{}, home_norm_slider_rect_{};
    D2D1_RECT_F sp_power_rect_{}, sp_order_rect_{}, sp_stage_rect_{}, sp_brir_browse_rect_{}, sp_brir_clear_rect_{};
    D2D1_RECT_F peq_power_rect_{}, peq_rename_rect_{}, peq_import_rect_{}, peq_export_rect_{}, peq_reset_rect_{}, peq_graph_rect_{};
    D2D1_RECT_F peq_auto_preamp_rect_{}, peq_bank1_rect_{}, peq_bank2_rect_{};
    std::array<D2D1_RECT_F, 6> peq_band_en_rect_{}, peq_band_type_rect_{};
    D2D1_RECT_F stage_xfmode_rect_{}, stage_polarity_rect_{}, stage_nos_rect_{};
    D2D1_RECT_F loud_power_rect_{}, conv_power_rect_{}, conv_browse_rect_{}, conv_clear_rect_{};
    D2D1_RECT_F pl_tab_folders_rect_{}, pl_tab_playlists_rect_{}, pl_side_add_rect_{}, pl_side_del_rect_{}, pl_side_list_rect_{};
    D2D1_RECT_F pl_pl_new_rect_{}, pl_pl_ren_rect_{}, pl_pl_del_rect_{}, pl_pl_up_rect_{}, pl_pl_dn_rect_{};
    D2D1_RECT_F player_art_rect_{}, player_seek_rect_{};
    D2D1_RECT_F player_prev_rect_{}, player_play_rect_{}, player_stop_rect_{}, player_next_rect_{}, player_shuffle_rect_{}, player_repeat_rect_{}, player_deck_fav_rect_{};
    D2D1_RECT_F pl_view_albums_rect_{}, pl_view_tracks_rect_{}, pl_view_artists_rect_{}, pl_back_rect_{}, player_add_files_rect_{}, pl_fav_add_rect_{}, player_list_view_rect_{};
    D2D1_RECT_F search_bar_rect_{}, search_input_rect_{}, search_clear_rect_{}, search_go_rect_{}, search_all_folders_rect_{};
    D2D1_RECT_F search_scope_rects_[5]{};
    D2D1_RECT_F pl_trk_up_rect_{}, pl_trk_dn_rect_{}, pl_trk_rm_rect_{}, pl_undo_rect_{};
    D2D1_RECT_F pl_zoom_out_rect_{}, pl_zoom_in_rect_{};
    D2D1_RECT_F set_sub_seg_rect_{}, set_sub0_rect_{}, set_sub1_rect_{}, set_guide_rect_{}, set_driver_rect_{}, set_diag_rect_{}, set_rescan_rect_{};
    std::array<D2D1_RECT_F, 4> set_cat_rects_{};
    D2D1_RECT_F set_compat_rect_{}, set_theme_seg_rect_{}, set_theme_dark_rect_{}, set_theme_light_rect_{};
    D2D1_RECT_F set_lang_seg_rect_{}, set_lang_ja_rect_{}, set_lang_en_rect_{};
    bool settings_compat_open_ = false;
    bool settings_cat_manual_ = false;
    int settings_active_cat_ = 0;
    float settings_scroll_y_ = 0.0f, settings_max_scroll_ = 0.0f;
    std::array<float, 4> settings_sec_offsets_{};
    D2D1_RECT_F sc_mode_easy_rect_{}, sc_mode_adv_rect_{}, easy_summary_rect_{}, easy_reset_rect_{};
    std::array<D2D1_RECT_F, 3> easy_load_rects_{};
    std::array<D2D1_RECT_F, 4> easy_style_rects_{};
    D2D1_RECT_F info_sc_rect_{}, info_amp_rect_{}, info_vol_rect_{}, info_one_rect_{}, info_nx_rect_{}, info_mod_rect_{};
    widgets::ModalOverlayLayout modal_layout_{};
    bool info_modal_open_ = false, guide_modal_open_ = false, modal_hover_close_ = false;
    int guide_tab_ = 0, modal_hover_tab_ = -1;
    float modal_scroll_y_ = 0.0f, modal_max_scroll_ = 0.0f;
    std::wstring info_modal_title_, info_modal_body_;
    D2D1_RECT_F set_headroom_rect_{}, set_cuda_rect_{}, set_reconn_rect_{}, set_autostart_rect_{}, set_gapless_rect_{}, set_unlim_rect_{}, set_light_rect_{}, set_lang_rect_{}, set_pcm_int_rect_{};
    D2D1_RECT_F about_booth_rect_{}, about_github_rect_{};
    D2D1_RECT_F about_upd_check_rect_{}, about_upd_apply_rect_{}, about_upd_startup_rect_{};

    std::vector<HitTarget> combos_;
    std::vector<KnobHit> knobs_;
    widgets::DropdownPopup popup_;

    // UI State
    MainTab active_tab_ = MainTab::Home, prev_tab_ = MainTab::Home;
    int settings_subtab_ = 0; // 0 = Settings, 1 = About
    int peq_bank_ = 0;        // 0 = Bands 1-6, 1 = Bands 7-12
    int selected_peq_band_ = 0;
    int pending_peq_type_band_ = -1;
    bool saved_amp_voicing_ = true;
    float ui_sc_ = 1.0f;
    float tab_anim_t_ = 1.0f;
    bool anim_timer_on_ = false, minimized_ = false, in_size_move_ = false, auto_start_done_ = false;
    double last_frame_sec_ = 0.0, last_frame_ms_ = 0.0, max_frame_ms_ = 0.0, frame_ms_sum_ = 0.0, spec_pause_until_ = 0.0;
    uint64_t render_stall_count_ = 0, render_input_deferred_count_ = 0, render_capture_cancel_count_ = 0;
    std::deque<std::string> recent_render_logs_;
    int last_regions_rendered_ = 0, last_regions_total_ = 0;
    uint64_t frame_counter_ = 0;

    // Hover & Drag State
    int hover_id_ = 0, pressed_id_ = 0, hover_knob_id_ = 0, drag_knob_id_ = 0, hover_peq_val_id_ = 0;
    int hover_peq_node_ = -1, dragging_peq_node_ = -1;
    int hover_track_idx_ = -1, hover_track_sub_ = 0, hover_album_idx_ = -1, hover_album_sub_ = 0, hover_side_idx_ = -1;
    bool dragging_volume_ = false, dragging_transport_vol_ = false, external_source_mode_ = false;
    bool dragging_seek_ = false, dragging_np_seek_ = false, dragging_norm_lufs_ = false, drag_knob_log_ = false;
    bool dragging_list_scrollbar_ = false, hover_list_scrollbar_ = false;
    float drag_start_y_ = 0.0f, list_sb_drag_offset_y_ = 0.0f;
    double drag_start_vol_ = -3.0, drag_knob_start_norm_ = 0.0, drag_knob_min_ = 0.0, drag_knob_max_ = 100.0;

    // Mini-Player, Fullscreen Now Playing & Synced Lyrics State
    nowplaying::MiniPlayerLayout mini_player_layout_{};
    nowplaying::FullscreenLayout np_layout_{};
    bool now_playing_open_ = false;
    bool np_show_spectrum_ = false;
    bool np_show_vu_ = false;
    bool np_show_detail_ = false;
    bool np_lyrics_animating_ = false;
    bool hover_np_scrollbar_ = false, dragging_np_scrollbar_ = false;
    float np_sb_drag_offset_y_ = 0.0f;
    int dragging_np_queue_idx_ = -1, np_queue_drag_target_ = -1;
    int np_right_tab_ = 0; // 0 = Lyrics, 1 = Queue
    int hover_np_lyric_idx_ = -1, hover_np_queue_idx_ = -1, hover_np_queue_sub_ = 0;
    // Smooth frame-rate independent inertial wheel scroller
    struct SmoothScroller {
        float velocity = 0.0f;
        bool active = false;

        void AddWheelImpulse(int delta, float impulse_per_notch = 860.0f, float max_vel = 4400.0f) {
            float notches = static_cast<float>(delta) / 120.0f;
            float imp = -notches * impulse_per_notch;
            if ((imp > 0.0f && velocity < 0.0f) || (imp < 0.0f && velocity > 0.0f)) {
                velocity = imp;
            } else {
                velocity = std::clamp(velocity * 0.65f + imp, -max_vel, max_vel);
            }
            active = true;
        }

        void Stop() { velocity = 0.0f; active = false; }

        bool Step(float dt, float& pos, float max_scroll) {
            if (!active) return false;
            if (max_scroll <= 0.5f) {
                pos = 0.0f;
                Stop();
                return false;
            }
            constexpr float kFriction = 7.8f;
            float decay = std::exp(-kFriction * dt);
            float disp = velocity * (1.0f - decay) / kFriction;
            velocity *= decay;

            float prev = pos;
            pos = std::clamp(pos + disp, 0.0f, max_scroll);
            if (std::fabs(velocity) < 6.0f || (pos <= 0.0f && velocity < 0.0f) || (pos >= max_scroll && velocity > 0.0f)) {
                Stop();
            }
            return std::fabs(pos - prev) > 0.01f;
        }
    };

    HINSTANCE hinst_ = nullptr;

    float np_lyrics_scroll_y_ = 0.0f, np_queue_scroll_y_ = 0.0f;
    float np_lyrics_focus_idx_ = -1.0f;
    SmoothScroller album_scroller_, track_scroller_, folder_scroller_, playlist_scroller_;
    SmoothScroller np_lyrics_scroller_, np_queue_scroller_, popup_scroller_, modal_scroller_, settings_scroller_;
    double np_lyrics_manual_until_ = 0.0;
    double last_pos_recv_sec_ = 0.0, last_pos_base_sec_ = 0.0;
    AsyncLyricsLoader lyrics_loader_;
    uint64_t lyrics_req_id_ = 0;
    std::wstring lyrics_track_id_;
    bool lyrics_loading_ = false, has_current_lyrics_ = false;
    TrackLyrics current_lyrics_;
    ComPtr<ID2D1Bitmap> current_art_blur_bmp_;
    std::deque<std::string> recent_engine_logs_;

    // Engine & Telemetry
    bool active_ = false, active_player_session_ = false, stopping_ = false, close_pending_ = false;
    bool muted_ = false, registered_ = false, busy_asio_ = false, diag_busy_ = false, env_poll_timer_on_ = false;
    bool update_checking_ = false, update_downloading_ = false, has_update_result_ = false;
    int update_progress_pct_ = 0;
    UpdateInfo latest_update_;
    std::string state_kind_ = "idle", live_predsp_info_;
    std::wstring status_label_ = L"停止中", status_detail_;
    std::wstring live_input_text_, live_output_headline_, live_output_subline_, live_backend_;
    double live_speed_x_ = 0.0;
    double live_norm_gain_db_ = 0.0;
    bool live_norm_active_ = false;

    // Player Library State
    std::vector<TrackInfo> source_tracks_;
    std::vector<TrackInfo> tracks_;
    std::vector<TrackInfo> play_queue_;
    int play_queue_idx_ = -1;
    uint64_t gapless_token_seq_ = 0;
    uint64_t queued_next_token_ = 0;
    int queued_next_idx_ = -1;
    int pending_shuffle_next_idx_ = -1;
    TrackInfo queued_next_track_;
    bool has_now_playing_ = false;
    TrackInfo now_playing_track_;
    std::vector<FolderTreeNode> folder_tree_;
    std::wstring selected_folder_path_;
    float folder_tree_scroll_y_ = 0.0f, playlist_scroll_y_ = 0.0f;
    std::vector<audio_tags::AlbumGroup> albums_;
    std::vector<std::pair<std::wstring, int>> artists_;
    std::unordered_set<std::wstring> favorite_set_;
    std::vector<std::wstring> pending_pl_paths_;
    std::wstring pending_pl_label_;
    std::wstring player_toast_text_;
    bool player_toast_is_error_ = false;
    std::vector<std::wstring> toast_undo_tracks_;
    std::unordered_map<std::wstring, ComPtr<ID2D1Bitmap>> thumb_cache_;
    std::deque<std::wstring> thumb_cache_order_;
    uint64_t thumb_cache_epoch_ = 0;
    AsyncThumbLoader thumb_loader_;
    FramePacer frame_pacer_;
    std::wstring folder_label_, active_artist_detail_, loaded_folder_path_, scanning_folder_path_;
    std::wstring search_query_, ime_comp_str_;
    int search_scope_ = 0; // 0=All, 1=Title, 2=Artist, 3=Album, 4=Folder
    bool search_focused_ = false, search_expanded_ = false, search_active_ = false, search_select_all_ = false, search_all_folders_ = true;
    bool scanning_folder_ = false, scan_has_cached_preview_ = false, folder_hit_limit_ = false, player_is_playing_ = false, shuffle_ = false;
    int selected_track_idx_ = -1, playing_track_idx_ = -1, active_album_detail_ = -1, auto_open_album_idx_ = -1;
    int selected_folder_idx_ = -1, selected_playlist_idx_ = 0, viewing_playlist_idx_ = -1, repeat_mode_ = 0;
    double player_pos_sec_ = 0.0, player_dur_sec_ = 0.0;
    float track_scroll_y_ = 0.0f, album_scroll_y_ = 0.0f;
    ComPtr<ID2D1Bitmap> current_art_bmp_;
};

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR cmdLine, int) {
    if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
        using SetDpiFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
        if (auto fn = reinterpret_cast<SetDpiFn>(GetProcAddress(u32, "SetProcessDpiAwarenessContext"))) {
            fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
    }
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\AurallisCore.Desktop.v14");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowW(L"AurallisCoreGpuWindow", nullptr)) {
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        CloseHandle(mutex);
        CoUninitialize();
        return 0;
    }

    MainTab initial_tab = MainTab::Home;
    int initial_subtab = 0;
    int force_light = -1;
    int force_view = -1;
    int force_album = -1;
    int force_now_playing = -1;
    bool force_np_spec = false;
    bool force_np_vu = false;
    bool force_np_detail = false;
    bool force_lb = false;
    bool force_ext_mode = false;
    bool force_search_expand = false;
    std::wstring force_folder;
    if (cmdLine && cmdLine[0]) {
        std::wstring cl(cmdLine);
        if (cl.find(L"--tab peq") != std::wstring::npos) initial_tab = MainTab::PeqDsp;
        else if (cl.find(L"--tab player") != std::wstring::npos) initial_tab = MainTab::Player;
        else if (cl.find(L"--tab settings") != std::wstring::npos) initial_tab = MainTab::Settings;
        else if (cl.find(L"--tab about") != std::wstring::npos) { initial_tab = MainTab::Settings; initial_subtab = 1; }
        if (cl.find(L"--nowplaying-queue") != std::wstring::npos) force_now_playing = 1;
        else if (cl.find(L"--nowplaying") != std::wstring::npos) force_now_playing = 0;
        if (cl.find(L"--nowplaying-spec") != std::wstring::npos) force_np_spec = true;
        if (cl.find(L"--nowplaying-vu") != std::wstring::npos) force_np_vu = true;
        if (cl.find(L"--nowplaying-detail") != std::wstring::npos) force_np_detail = true;
        if (cl.find(L"--light") != std::wstring::npos) force_light = 1;
        else if (cl.find(L"--dark") != std::wstring::npos) force_light = 0;
        if (cl.find(L"--view albums") != std::wstring::npos) force_view = 0;
        else if (cl.find(L"--view tracks") != std::wstring::npos) force_view = 1;
        else if (cl.find(L"--view artists") != std::wstring::npos) force_view = 2;
        if (cl.find(L"--loopback-ui") != std::wstring::npos) force_lb = true;
        if (cl.find(L"--ext-mode") != std::wstring::npos) force_ext_mode = true;
        if (cl.find(L"--search-expand") != std::wstring::npos) force_search_expand = true;
        if (auto p = cl.find(L"--album "); p != std::wstring::npos) {
            try { force_album = std::stoi(cl.substr(p + 8)); } catch (...) {}
        }
        if (auto p = cl.find(L"--folder \""); p != std::wstring::npos) {
            size_t s = p + 10;
            size_t e = cl.find(L'"', s);
            if (e != std::wstring::npos) force_folder = cl.substr(s, e - s);
        }
    }

    int code = 0;
    {
        AurallisNextApp app(GetExeDirectory());
        if (app.CreateAndShow(hInst, initial_tab, initial_subtab, force_light, force_view, force_folder, force_album, force_lb, force_now_playing, force_np_spec, force_np_detail, force_ext_mode, force_search_expand, force_np_vu)) code = app.RunMessageLoop();
        else code = 1;
    }

    if (mutex) { ReleaseMutex(mutex); CloseHandle(mutex); }
    CoUninitialize();
    return code;
}

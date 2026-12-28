#pragma once

#include "bridge.hpp"
#include "dr_flac.h"
#include "dsd_decimator.hpp"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace dsd {

namespace detail {

// Zero-copy virtual IMFByteStream for FLAC files with huge metadata headers (e.g. >8-10 MB PADDING/PICTURE)
// or leading ID3v2 tags that cause Windows Media Foundation's mfflac.dll to fail with MF_E_UNSUPPORTED_BYTESTREAM_TYPE.
// Presents [ "fLaC" + STREAMINFO (+ optional SEEKTABLE) ] followed directly by the real file's audio frames.
// FLAC SEEKTABLE byte offsets are relative to the first audio frame, so they stay 100% valid.
class CompactFlacByteStream final : public IMFByteStream, public IMFAttributes {
public:
    static bool Create(const std::filesystem::path& path, CompactFlacByteStream** out_stream, uint64_t* out_audio_offset = nullptr) {
        if (!out_stream) return false;
        *out_stream = nullptr;

        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;

        LARGE_INTEGER fsz{};
        if (!GetFileSizeEx(h, &fsz) || fsz.QuadPart < 42) {
            CloseHandle(h);
            return false;
        }
        const uint64_t file_size = static_cast<uint64_t>(fsz.QuadPart);

        auto read_at = [&](uint64_t off, void* dst, DWORD len) -> bool {
            if (off + len > file_size) return false;
            LARGE_INTEGER li{};
            li.QuadPart = static_cast<LONGLONG>(off);
            if (!SetFilePointerEx(h, li, nullptr, FILE_BEGIN)) return false;
            DWORD got = 0;
            return ReadFile(h, dst, len, &got, nullptr) && got == len;
        };

        uint64_t pos = 0;
        uint8_t magic[4]{};
        if (!read_at(0, magic, 4)) { CloseHandle(h); return false; }

        // Skip leading ID3v2 tag if present
        if (std::memcmp(magic, "ID3", 3) == 0) {
            uint8_t id3[10]{};
            if (!read_at(0, id3, 10)) { CloseHandle(h); return false; }
            uint32_t sz = ((uint32_t(id3[6]) & 0x7Fu) << 21) | ((uint32_t(id3[7]) & 0x7Fu) << 14) |
                          ((uint32_t(id3[8]) & 0x7Fu) << 7) | (uint32_t(id3[9]) & 0x7Fu);
            pos = 10ull + sz + ((id3[5] & 0x10u) ? 10ull : 0ull);
            // Tolerate small stray NUL padding between ID3v2 and fLaC
            bool found = false;
            const uint64_t scan_limit = std::min<uint64_t>(file_size, pos + 4096);
            while (pos + 4 <= scan_limit) {
                if (!read_at(pos, magic, 4)) break;
                if (std::memcmp(magic, "fLaC", 4) == 0) { found = true; break; }
                ++pos;
            }
            if (!found) { CloseHandle(h); return false; }
        } else if (std::memcmp(magic, "fLaC", 4) != 0) {
            CloseHandle(h);
            return false;
        }

        pos += 4;
        std::vector<uint8_t> streaminfo;
        std::vector<uint8_t> seektable;
        bool got_streaminfo = false;
        bool ok_blocks = false;

        for (int blk = 0; blk < 128 && pos + 4 <= file_size; ++blk) {
            uint8_t bh[4]{};
            if (!read_at(pos, bh, 4)) break;
            const bool is_last = (bh[0] & 0x80u) != 0;
            const uint8_t btype = bh[0] & 0x7Fu;
            const uint32_t blen = (uint32_t(bh[1]) << 16) | (uint32_t(bh[2]) << 8) | uint32_t(bh[3]);
            pos += 4;
            if (pos + blen > file_size) break;

            if (btype == 0 && blen == 34 && !got_streaminfo) {
                streaminfo.resize(blen);
                if (!read_at(pos, streaminfo.data(), blen)) break;
                got_streaminfo = true;
            } else if (btype == 3 && seektable.empty() && blen > 0 && blen <= 262144) {
                seektable.resize(blen);
                if (!read_at(pos, seektable.data(), blen)) seektable.clear();
            }
            pos += blen;
            if (is_last) { ok_blocks = true; break; }
        }

        if (!got_streaminfo || !ok_blocks || pos >= file_size) {
            CloseHandle(h);
            return false;
        }

        std::vector<uint8_t> header;
        header.reserve(4 + 4 + streaminfo.size() + (seektable.empty() ? 0 : (4 + seektable.size())));
        header.insert(header.end(), {'f', 'L', 'a', 'C'});
        const bool has_seek = !seektable.empty();
        // STREAMINFO block header (type 0)
        header.push_back(has_seek ? 0x00u : 0x80u);
        header.push_back(0);
        header.push_back(0);
        header.push_back(34);
        header.insert(header.end(), streaminfo.begin(), streaminfo.end());
        if (has_seek) {
            const uint32_t slen = static_cast<uint32_t>(seektable.size());
            header.push_back(0x83u); // last=1, type=3 (SEEKTABLE)
            header.push_back(static_cast<uint8_t>((slen >> 16) & 0xFFu));
            header.push_back(static_cast<uint8_t>((slen >> 8) & 0xFFu));
            header.push_back(static_cast<uint8_t>(slen & 0xFFu));
            header.insert(header.end(), seektable.begin(), seektable.end());
        }

        IMFAttributes* attrs = nullptr;
        if (FAILED(MFCreateAttributes(&attrs, 2)) || !attrs) {
            CloseHandle(h);
            return false;
        }
        attrs->SetString(MF_BYTESTREAM_CONTENT_TYPE, L"audio/flac");
        std::wstring fname = path.filename().wstring();
        if (fname.empty()) fname = L"track.flac";
        attrs->SetString(MF_BYTESTREAM_ORIGIN_NAME, fname.c_str());

        if (out_audio_offset) *out_audio_offset = pos;
        *out_stream = new CompactFlacByteStream(h, std::move(header), pos, file_size - pos, attrs);
        return true;
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFByteStream)) {
            *ppv = static_cast<IMFByteStream*>(this);
            AddRef();
            return S_OK;
        }
        if (riid == __uuidof(IMFAttributes)) {
            *ppv = static_cast<IMFAttributes*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(ref_.fetch_add(1, std::memory_order_relaxed) + 1);
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG c = static_cast<ULONG>(ref_.fetch_sub(1, std::memory_order_acq_rel) - 1);
        if (c == 0) delete this;
        return c;
    }

    // IMFByteStream
    HRESULT STDMETHODCALLTYPE GetCapabilities(DWORD* pdwCapabilities) override {
        if (!pdwCapabilities) return E_POINTER;
        *pdwCapabilities = MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_SEEKABLE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetLength(QWORD* pqwLength) override {
        if (!pqwLength) return E_POINTER;
        *pqwLength = virtual_len_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetLength(QWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCurrentPosition(QWORD* pqwPosition) override {
        if (!pqwPosition) return E_POINTER;
        std::lock_guard<std::mutex> lk(mu_);
        *pqwPosition = vpos_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetCurrentPosition(QWORD qwPosition) override {
        std::lock_guard<std::mutex> lk(mu_);
        vpos_ = std::min<uint64_t>(qwPosition, virtual_len_);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE IsEndOfStream(BOOL* pfEndOfStream) override {
        if (!pfEndOfStream) return E_POINTER;
        std::lock_guard<std::mutex> lk(mu_);
        *pfEndOfStream = (vpos_ >= virtual_len_) ? TRUE : FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Read(BYTE* pb, ULONG cb, ULONG* pcbRead) override {
        if (!pb || !pcbRead) return E_POINTER;
        std::lock_guard<std::mutex> lk(mu_);
        return read_locked(pb, cb, pcbRead);
    }
    HRESULT STDMETHODCALLTYPE BeginRead(BYTE* pb, ULONG cb, IMFAsyncCallback* pCallback, IUnknown* punkState) override {
        if (!pb || !pCallback) return E_POINTER;
        ULONG got = 0;
        HRESULT rhr = S_OK;
        {
            std::lock_guard<std::mutex> lk(mu_);
            rhr = read_locked(pb, cb, &got);
        }
        auto* token = new ReadCountObj(got);
        IMFAsyncResult* result = nullptr;
        HRESULT hr = MFCreateAsyncResult(token, pCallback, punkState, &result);
        token->Release();
        if (FAILED(hr) || !result) return hr;
        result->SetStatus(rhr);
        HRESULT ihr = MFInvokeCallback(result);
        if (FAILED(ihr)) {
            pCallback->Invoke(result);
        }
        result->Release();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EndRead(IMFAsyncResult* pResult, ULONG* pcbRead) override {
        if (!pResult || !pcbRead) return E_POINTER;
        *pcbRead = 0;
        IUnknown* unk = nullptr;
        if (SUCCEEDED(pResult->GetObject(&unk)) && unk) {
            auto* token = static_cast<ReadCountObj*>(unk);
            *pcbRead = token->count;
            unk->Release();
        }
        return pResult->GetStatus();
    }
    HRESULT STDMETHODCALLTYPE Write(const BYTE*, ULONG, ULONG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE BeginWrite(const BYTE*, ULONG, IMFAsyncCallback*, IUnknown*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EndWrite(IMFAsyncResult*, ULONG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Seek(MFBYTESTREAM_SEEK_ORIGIN SeekOrigin, LONGLONG llSeekOffset, DWORD, QWORD* pqwCurrentPosition) override {
        std::lock_guard<std::mutex> lk(mu_);
        int64_t base = (SeekOrigin == msoCurrent) ? static_cast<int64_t>(vpos_) : 0;
        int64_t next = base + llSeekOffset;
        if (next < 0) next = 0;
        vpos_ = std::min<uint64_t>(static_cast<uint64_t>(next), virtual_len_);
        if (pqwCurrentPosition) *pqwCurrentPosition = vpos_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Flush() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Close() override {
        std::lock_guard<std::mutex> lk(mu_);
        if (file_ != INVALID_HANDLE_VALUE) {
            CloseHandle(file_);
            file_ = INVALID_HANDLE_VALUE;
        }
        return S_OK;
    }

    // IMFAttributes (delegated)
    HRESULT STDMETHODCALLTYPE GetItem(REFGUID k, PROPVARIANT* v) override { return attrs_->GetItem(k, v); }
    HRESULT STDMETHODCALLTYPE GetItemType(REFGUID k, MF_ATTRIBUTE_TYPE* t) override { return attrs_->GetItemType(k, t); }
    HRESULT STDMETHODCALLTYPE CompareItem(REFGUID k, REFPROPVARIANT v, BOOL* r) override { return attrs_->CompareItem(k, v, r); }
    HRESULT STDMETHODCALLTYPE Compare(IMFAttributes* a, MF_ATTRIBUTES_MATCH_TYPE m, BOOL* r) override { return attrs_->Compare(a, m, r); }
    HRESULT STDMETHODCALLTYPE GetUINT32(REFGUID k, UINT32* v) override { return attrs_->GetUINT32(k, v); }
    HRESULT STDMETHODCALLTYPE GetUINT64(REFGUID k, UINT64* v) override { return attrs_->GetUINT64(k, v); }
    HRESULT STDMETHODCALLTYPE GetDouble(REFGUID k, double* v) override { return attrs_->GetDouble(k, v); }
    HRESULT STDMETHODCALLTYPE GetGUID(REFGUID k, GUID* v) override { return attrs_->GetGUID(k, v); }
    HRESULT STDMETHODCALLTYPE GetStringLength(REFGUID k, UINT32* l) override { return attrs_->GetStringLength(k, l); }
    HRESULT STDMETHODCALLTYPE GetString(REFGUID k, LPWSTR s, UINT32 c, UINT32* l) override { return attrs_->GetString(k, s, c, l); }
    HRESULT STDMETHODCALLTYPE GetAllocatedString(REFGUID k, LPWSTR* s, UINT32* l) override { return attrs_->GetAllocatedString(k, s, l); }
    HRESULT STDMETHODCALLTYPE GetBlobSize(REFGUID k, UINT32* l) override { return attrs_->GetBlobSize(k, l); }
    HRESULT STDMETHODCALLTYPE GetBlob(REFGUID k, UINT8* b, UINT32 c, UINT32* l) override { return attrs_->GetBlob(k, b, c, l); }
    HRESULT STDMETHODCALLTYPE GetAllocatedBlob(REFGUID k, UINT8** b, UINT32* l) override { return attrs_->GetAllocatedBlob(k, b, l); }
    HRESULT STDMETHODCALLTYPE GetUnknown(REFGUID k, REFIID r, LPVOID* p) override { return attrs_->GetUnknown(k, r, p); }
    HRESULT STDMETHODCALLTYPE SetItem(REFGUID k, REFPROPVARIANT v) override { return attrs_->SetItem(k, v); }
    HRESULT STDMETHODCALLTYPE DeleteItem(REFGUID k) override { return attrs_->DeleteItem(k); }
    HRESULT STDMETHODCALLTYPE DeleteAllItems() override { return attrs_->DeleteAllItems(); }
    HRESULT STDMETHODCALLTYPE SetUINT32(REFGUID k, UINT32 v) override { return attrs_->SetUINT32(k, v); }
    HRESULT STDMETHODCALLTYPE SetUINT64(REFGUID k, UINT64 v) override { return attrs_->SetUINT64(k, v); }
    HRESULT STDMETHODCALLTYPE SetDouble(REFGUID k, double v) override { return attrs_->SetDouble(k, v); }
    HRESULT STDMETHODCALLTYPE SetGUID(REFGUID k, REFGUID v) override { return attrs_->SetGUID(k, v); }
    HRESULT STDMETHODCALLTYPE SetString(REFGUID k, LPCWSTR s) override { return attrs_->SetString(k, s); }
    HRESULT STDMETHODCALLTYPE SetBlob(REFGUID k, const UINT8* b, UINT32 c) override { return attrs_->SetBlob(k, b, c); }
    HRESULT STDMETHODCALLTYPE SetUnknown(REFGUID k, IUnknown* u) override { return attrs_->SetUnknown(k, u); }
    HRESULT STDMETHODCALLTYPE LockStore() override { return attrs_->LockStore(); }
    HRESULT STDMETHODCALLTYPE UnlockStore() override { return attrs_->UnlockStore(); }
    HRESULT STDMETHODCALLTYPE GetCount(UINT32* c) override { return attrs_->GetCount(c); }
    HRESULT STDMETHODCALLTYPE GetItemByIndex(UINT32 i, GUID* k, PROPVARIANT* v) override { return attrs_->GetItemByIndex(i, k, v); }
    HRESULT STDMETHODCALLTYPE CopyAllItems(IMFAttributes* d) override { return attrs_->CopyAllItems(d); }

private:
    class ReadCountObj final : public IUnknown {
    public:
        explicit ReadCountObj(ULONG c) : count(c) {}
        ULONG count = 0;
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
            if (!ppv) return E_POINTER;
            if (riid == __uuidof(IUnknown)) { *ppv = static_cast<IUnknown*>(this); AddRef(); return S_OK; }
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(ref_.fetch_add(1) + 1); }
        ULONG STDMETHODCALLTYPE Release() override {
            const ULONG c = static_cast<ULONG>(ref_.fetch_sub(1) - 1);
            if (c == 0) delete this;
            return c;
        }
    private:
        std::atomic<long> ref_{1};
    };

    CompactFlacByteStream(HANDLE h, std::vector<uint8_t> hdr, uint64_t audio_off, uint64_t audio_len, IMFAttributes* attrs)
        : file_(h), header_(std::move(hdr)), audio_off_(audio_off),
          virtual_len_(header_.size() + audio_len), attrs_(attrs) {}

    ~CompactFlacByteStream() {
        Close();
        if (attrs_) { attrs_->Release(); attrs_ = nullptr; }
    }

    HRESULT read_locked(BYTE* pb, ULONG cb, ULONG* pcbRead) {
        *pcbRead = 0;
        if (cb == 0 || vpos_ >= virtual_len_) return S_OK;
        ULONG total = 0;
        const uint64_t hdr_sz = header_.size();
        if (vpos_ < hdr_sz) {
            const ULONG take = static_cast<ULONG>(std::min<uint64_t>(cb, hdr_sz - vpos_));
            std::memcpy(pb, header_.data() + vpos_, take);
            vpos_ += take;
            pb += take;
            cb -= take;
            total += take;
        }
        if (cb > 0 && vpos_ < virtual_len_ && file_ != INVALID_HANDLE_VALUE) {
            const uint64_t rem = virtual_len_ - vpos_;
            const DWORD want = static_cast<DWORD>(std::min<uint64_t>(cb, rem));
            LARGE_INTEGER li{};
            li.QuadPart = static_cast<LONGLONG>(audio_off_ + (vpos_ - hdr_sz));
            if (!SetFilePointerEx(file_, li, nullptr, FILE_BEGIN)) {
                *pcbRead = total;
                return total > 0 ? S_OK : HRESULT_FROM_WIN32(GetLastError());
            }
            DWORD got = 0;
            if (!ReadFile(file_, pb, want, &got, nullptr)) {
                *pcbRead = total;
                return total > 0 ? S_OK : HRESULT_FROM_WIN32(GetLastError());
            }
            vpos_ += got;
            total += got;
        }
        *pcbRead = total;
        return S_OK;
    }

    std::atomic<long> ref_{1};
    std::mutex mu_;
    HANDLE file_ = INVALID_HANDLE_VALUE;
    std::vector<uint8_t> header_;
    uint64_t audio_off_ = 0;
    uint64_t virtual_len_ = 0;
    uint64_t vpos_ = 0;
    IMFAttributes* attrs_ = nullptr;
};

} // namespace detail

struct AudioTrackInfo {
    unsigned sample_rate = 0;
    unsigned channels = 0;
    unsigned bits_per_sample = 0;
    double duration_sec = 0.0;
    std::string codec;
    unsigned bitrate_kbps = 0;
};

// Direct high-precision audio file reader for Aurallis Core's built-in Player:
// - Native bit-perfect FP64 readers for WAV (PCM 8/16/24/32 + IEEE Float 32/64), AIFF/AIFC, and DSF/DFF (1-bit DSD).
// - Windows Media Foundation (IMFSourceReader -> MFAudioFormat_Float at native rate) for FLAC, MP3, M4A/ALAC/AAC, WMA, OGG.
class AudioFileReader {
public:
    AudioFileReader() = default;
    ~AudioFileReader() { close(); }
    AudioFileReader(const AudioFileReader&) = delete;
    AudioFileReader& operator=(const AudioFileReader&) = delete;

    void open(const std::filesystem::path& path) {
        close();
        if (!std::filesystem::exists(path))
            throw std::runtime_error("Audio file not found.");

        std::string ext = path.extension().string();
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        if (ext == ".flac") {
            if (try_open_flac(path)) return;
        } else if (ext == ".wav" || ext == ".wave") {
            if (try_open_wav(path)) return;
        } else if (ext == ".aif" || ext == ".aiff" || ext == ".aifc") {
            if (try_open_aiff(path)) return;
        } else if (ext == ".dsf") {
            if (try_open_dsf(path)) return;
        } else if (ext == ".dff") {
            if (try_open_dff(path)) return;
            throw std::runtime_error("Unsupported or DST-compressed DFF (DSDIFF) file.");
        }

        open_media_foundation(path, ext);
    }

    void close() {
        if (flac_) {
            drflac_close(flac_);
            flac_ = nullptr;
        }
        flac_pcm_buf_.clear();
        if (mf_reader_) {
            mf_reader_->Release();
            mf_reader_ = nullptr;
        }
        if (mf_byte_stream_) {
            mf_byte_stream_->Close();
            mf_byte_stream_->Release();
            mf_byte_stream_ = nullptr;
        }
        if (mf_started_) {
            MFShutdown();
            mf_started_ = false;
        }
        if (file_.is_open()) file_.close();
        backend_ = Backend::none;
        info_ = {};
        pos_frames_ = 0;
        total_frames_ = 0;
        range_start_frames_ = 0;
        range_end_frames_ = 0;
        has_range_ = false;
        mf_leftover_.clear();
        mf_leftover_pos_ = 0;
        mf_verify_zero_seek_ = false;
        dsf_buf_.clear();
        dsf_byte_pos_ = 0;
        dff_buf_.clear();
        dff_buf_pos_ = 0;
        dff_buf_len_ = 0;
        dff_data_bytes_ = 0;
        dff_bytes_left_ = 0;
        dsd_decim_.reset();
    }

    // Restrict playback, duration, position, and seek to [start_sec, end_sec] (for CUE sheets).
    // If end_sec <= start_sec, plays through EOF of the backing file.
    void set_range(double start_sec, double end_sec) {
        if (!is_open() || !info_.sample_rate) return;
        const double s = std::max(0.0, start_sec);
        uint64_t sf = static_cast<uint64_t>(std::llround(s * double(info_.sample_rate)));
        if (sf > total_frames_) sf = total_frames_;
        uint64_t ef = total_frames_;
        if (end_sec > s) {
            const uint64_t req = static_cast<uint64_t>(std::llround(end_sec * double(info_.sample_rate)));
            if (req > sf && req < total_frames_) ef = req;
        }
        range_start_frames_ = sf;
        range_end_frames_ = ef;
        has_range_ = (sf > 0 || ef < total_frames_);
        if (sf > 0) {
            seek_absolute(double(sf) / double(info_.sample_rate));
        }
    }

    // Seamlessly advance CUE range in place (zero seek, zero sample discontinuity) for contiguous CUE tracks.
    void advance_range_in_place(double start_sec, double end_sec) {
        if (!is_open() || !info_.sample_rate) return;
        const double s = std::max(0.0, start_sec);
        uint64_t sf = static_cast<uint64_t>(std::llround(s * double(info_.sample_rate)));
        if (sf > total_frames_) sf = total_frames_;
        uint64_t ef = total_frames_;
        if (end_sec > s) {
            const uint64_t req = static_cast<uint64_t>(std::llround(end_sec * double(info_.sample_rate)));
            if (req > sf && req < total_frames_) ef = req;
        }
        range_start_frames_ = sf;
        range_end_frames_ = ef;
        has_range_ = (sf > 0 || ef < total_frames_);
    }

    bool is_open() const { return backend_ != Backend::none; }
    const AudioTrackInfo& info() const { return info_; }
    double duration_seconds() const {
        if (!info_.sample_rate) return info_.duration_sec;
        if (has_range_) {
            const uint64_t span = (range_end_frames_ > range_start_frames_) ? (range_end_frames_ - range_start_frames_) : 0;
            return double(span) / double(info_.sample_rate);
        }
        return info_.duration_sec;
    }
    double position_seconds() const {
        if (!info_.sample_rate) return 0.0;
        if (has_range_) {
            const uint64_t rel = (pos_frames_ > range_start_frames_) ? (pos_frames_ - range_start_frames_) : 0;
            return double(rel) / double(info_.sample_rate);
        }
        return double(pos_frames_) / double(info_.sample_rate);
    }

    // Reads up to max_frames stereo FP64 frames into `out` (appends nothing, replaces `out`).
    // Returns number of frames read (0 on EOF).
    size_t read(std::vector<Frame>& out, size_t max_frames) {
        out.clear();
        if (!is_open() || !max_frames) return 0;
        if (has_range_) {
            if (pos_frames_ >= range_end_frames_) return 0;
            max_frames = static_cast<size_t>(std::min<uint64_t>(max_frames, range_end_frames_ - pos_frames_));
            if (!max_frames) return 0;
        }
        switch (backend_) {
            case Backend::flac: return read_flac(out, max_frames);
            case Backend::wav:  return read_wav(out, max_frames);
            case Backend::aiff: return read_aiff(out, max_frames);
            case Backend::dsf:  return read_dsf(out, max_frames);
            case Backend::dff:  return read_dff(out, max_frames);
            case Backend::mf:   return read_mf(out, max_frames);
            default: return 0;
        }
    }

    void seek(double seconds) {
        if (!is_open()) return;
        const double dur = duration_seconds();
        const double clamped_rel = std::clamp(seconds, 0.0, std::max(0.0, dur));
        const double base_sec = (has_range_ && info_.sample_rate)
            ? (double(range_start_frames_) / double(info_.sample_rate))
            : 0.0;
        seek_absolute(base_sec + clamped_rel);
    }

private:
    void seek_absolute(double seconds) {
        if (!is_open()) return;
        const double clamped = std::clamp(seconds, 0.0, std::max(0.0, info_.duration_sec));
        switch (backend_) {
            case Backend::flac: {
                if (flac_) {
                    const uint64_t target = std::min<uint64_t>(total_frames_, static_cast<uint64_t>(std::llround(clamped * info_.sample_rate)));
                    drflac_seek_to_pcm_frame(flac_, target);
                    pos_frames_ = target;
                }
                break;
            }
            case Backend::wav: {
                const uint64_t target = std::min<uint64_t>(total_frames_, static_cast<uint64_t>(std::llround(clamped * info_.sample_rate)));
                file_.clear();
                file_.seekg(static_cast<std::streamoff>(data_offset_ + target * block_align_), std::ios::beg);
                pos_frames_ = target;
                break;
            }
            case Backend::aiff: {
                const uint64_t target = std::min<uint64_t>(total_frames_, static_cast<uint64_t>(std::llround(clamped * info_.sample_rate)));
                file_.clear();
                file_.seekg(static_cast<std::streamoff>(data_offset_ + target * block_align_), std::ios::beg);
                pos_frames_ = target;
                break;
            }
            case Backend::dsf: {
                const uint64_t target_pcm = std::min<uint64_t>(total_frames_, static_cast<uint64_t>(std::llround(clamped * info_.sample_rate)));
                const uint64_t target_dsd_bytes = target_pcm * uint64_t(dsd_decim_.bytes_per_pcm_frame());
                const uint64_t blk_idx = dsf_block_bytes_ ? (target_dsd_bytes / uint64_t(dsf_block_bytes_)) : 0;
                const uint64_t byte_off = blk_idx * uint64_t(dsf_block_bytes_) * uint64_t(dsf_channels_);
                file_.clear();
                file_.seekg(static_cast<std::streamoff>(data_offset_ + byte_off), std::ios::beg);
                dsf_cur_block_ = blk_idx;
                dsf_byte_pos_ = dsf_block_bytes_ ? static_cast<size_t>(target_dsd_bytes % uint64_t(dsf_block_bytes_)) : 0;
                dsf_block_loaded_ = false;
                dsd_decim_.reset();
                pos_frames_ = target_pcm;
                break;
            }
            case Backend::dff: {
                const uint64_t target_pcm = std::min<uint64_t>(total_frames_, static_cast<uint64_t>(std::llround(clamped * info_.sample_rate)));
                const uint64_t byte_off = target_pcm * uint64_t(dsd_decim_.bytes_per_pcm_frame()) * uint64_t(dsf_channels_);
                const uint64_t clamped_off = std::min<uint64_t>(byte_off, dff_data_bytes_);
                file_.clear();
                file_.seekg(static_cast<std::streamoff>(data_offset_ + clamped_off), std::ios::beg);
                dff_bytes_left_ = dff_data_bytes_ - clamped_off;
                dff_buf_pos_ = 0;
                dff_buf_len_ = 0;
                dsd_decim_.reset();
                pos_frames_ = target_pcm;
                break;
            }
            case Backend::mf: {
                mf_reader_->Flush(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
                PROPVARIANT var;
                PropVariantInit(&var);
                var.vt = VT_I8;
                var.hVal.QuadPart = static_cast<LONGLONG>(clamped * 10000000.0);
                mf_reader_->SetCurrentPosition(GUID_NULL, var);
                PropVariantClear(&var);
                mf_leftover_.clear();
                mf_leftover_pos_ = 0;
                mf_verify_zero_seek_ = (clamped < 0.05);
                pos_frames_ = static_cast<uint64_t>(std::llround(clamped * info_.sample_rate));
                break;
            }
            default: break;
        }
    }

    enum class Backend { none, flac, wav, aiff, dsf, dff, mf };

    static uint16_t rd_u16_le(const uint8_t* p) {
        return static_cast<uint16_t>(p[0] | (uint16_t(p[1]) << 8));
    }
    static uint32_t rd_u32_le(const uint8_t* p) {
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    }
    static uint64_t rd_u64_le(const uint8_t* p) {
        return uint64_t(rd_u32_le(p)) | (uint64_t(rd_u32_le(p + 4)) << 32);
    }
    static uint16_t rd_u16_be(const uint8_t* p) {
        return static_cast<uint16_t>((uint16_t(p[0]) << 8) | p[1]);
    }
    static uint32_t rd_u32_be(const uint8_t* p) {
        return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
    }
    static uint64_t rd_u64_be(const uint8_t* p) {
        return (uint64_t(rd_u32_be(p)) << 32) | uint64_t(rd_u32_be(p + 4));
    }
    static double rd_ext80_be(const uint8_t* p) {
        int sign = (p[0] & 0x80) ? -1 : 1;
        int expon = ((p[0] & 0x7F) << 8) | p[1];
        uint64_t hi = rd_u32_be(p + 2);
        uint64_t lo = rd_u32_be(p + 6);
        if (expon == 0 && hi == 0 && lo == 0) return 0.0;
        if (expon == 0x7FFF) return 0.0;
        double f = std::ldexp(double(hi), expon - 16383 - 31) + std::ldexp(double(lo), expon - 16383 - 63);
        return sign * f;
    }

    static double bessel_i0(double x) {
        double sum = 1.0, term = 1.0;
        const double x2 = 0.25 * x * x;
        for (int k = 1; k <= 30; ++k) {
            term *= x2 / (double(k) * double(k));
            sum += term;
            if (term < 1e-16 * sum) break;
        }
        return sum;
    }

    // ---- Native WAV ----
    bool try_open_wav(const std::filesystem::path& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        uint8_t riff[12]{};
        if (!f.read(reinterpret_cast<char*>(riff), 12)) return false;
        if (std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0) return false;

        uint16_t fmt_tag = 0, ch = 0, bits = 0, align = 0;
        uint32_t rate = 0;
        uint64_t data_off = 0, data_sz = 0;
        bool has_fmt = false, has_data = false;

        while (f && !(has_fmt && has_data)) {
            uint8_t hdr[8]{};
            if (!f.read(reinterpret_cast<char*>(hdr), 8)) break;
            const uint32_t sz = rd_u32_le(hdr + 4);
            const auto pos = static_cast<uint64_t>(f.tellg());
            if (std::memcmp(hdr, "fmt ", 4) == 0 && sz >= 16) {
                std::vector<uint8_t> buf(std::min<uint32_t>(sz, 64));
                f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
                fmt_tag = rd_u16_le(buf.data());
                ch = rd_u16_le(buf.data() + 2);
                rate = rd_u32_le(buf.data() + 4);
                align = rd_u16_le(buf.data() + 12);
                bits = rd_u16_le(buf.data() + 14);
                if (fmt_tag == 0xFFFE && buf.size() >= 40) {
                    const uint16_t sub_tag = rd_u16_le(buf.data() + 24);
                    fmt_tag = sub_tag;
                }
                has_fmt = true;
            } else if (std::memcmp(hdr, "data", 4) == 0) {
                data_off = pos;
                data_sz = sz;
                has_data = true;
            }
            const uint64_t next = pos + sz + (sz & 1u);
            f.seekg(static_cast<std::streamoff>(next), std::ios::beg);
        }

        if (!has_fmt || !has_data || !ch || !align || !supported_pcm(rate)) return false;
        const bool is_pcm = (fmt_tag == 1) && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
        const bool is_flt = (fmt_tag == 3) && (bits == 32 || bits == 64);
        if (!is_pcm && !is_flt) return false;

        file_ = std::move(f);
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(data_off), std::ios::beg);
        backend_ = Backend::wav;
        data_offset_ = data_off;
        block_align_ = align;
        wav_is_float_ = is_flt;
        wav_bits_ = bits;
        wav_channels_ = ch;
        total_frames_ = data_sz / align;
        pos_frames_ = 0;
        const unsigned kbps = static_cast<unsigned>(std::llround(double(rate) * double(ch) * double(bits) / 1000.0));
        info_ = {rate, ch, bits, double(total_frames_) / double(rate), is_flt ? "WAV Float" : "WAV PCM", kbps};
        return true;
    }

    size_t read_wav(std::vector<Frame>& out, size_t max_frames) {
        if (pos_frames_ >= total_frames_) return 0;
        const size_t n = static_cast<size_t>(std::min<uint64_t>(max_frames, total_frames_ - pos_frames_));
        raw_buf_.resize(n * block_align_);
        file_.read(reinterpret_cast<char*>(raw_buf_.data()), static_cast<std::streamsize>(raw_buf_.size()));
        const size_t got = static_cast<size_t>(file_.gcount()) / block_align_;
        if (!got) return 0;
        out.resize(got);
        const size_t bps = wav_bits_ / 8;
        const auto decode_sample = [&](const uint8_t* p) -> double {
            if (wav_is_float_) {
                if (wav_bits_ == 32) {
                    float v; std::memcpy(&v, p, 4); return double(v);
                }
                double v; std::memcpy(&v, p, 8); return v;
            }
            if (wav_bits_ == 8) return (double(p[0]) - 128.0) / 128.0;
            if (wav_bits_ == 16) {
                const int16_t v = static_cast<int16_t>(rd_u16_le(p));
                return double(v) / 32768.0;
            }
            if (wav_bits_ == 24) {
                int32_t v = int32_t(p[0]) | (int32_t(p[1]) << 8) | (int32_t(p[2]) << 16);
                if (v & 0x800000) v |= ~0xFFFFFF;
                return double(v) / 8388608.0;
            }
            const int32_t v = static_cast<int32_t>(rd_u32_le(p));
            return double(v) / 2147483648.0;
        };
        for (size_t i = 0; i < got; ++i) {
            const uint8_t* row = raw_buf_.data() + i * block_align_;
            const double l = decode_sample(row);
            const double r = (wav_channels_ >= 2) ? decode_sample(row + bps) : l;
            out[i] = {l, r};
        }
        pos_frames_ += got;
        return got;
    }

    // ---- Native AIFF / AIFC ----
    bool try_open_aiff(const std::filesystem::path& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        uint8_t form[12]{};
        if (!f.read(reinterpret_cast<char*>(form), 12)) return false;
        if (std::memcmp(form, "FORM", 4) != 0) return false;
        const bool is_aifc = (std::memcmp(form + 8, "AIFC", 4) == 0);
        if (!is_aifc && std::memcmp(form + 8, "AIFF", 4) != 0) return false;

        uint16_t ch = 0, bits = 0;
        uint32_t frames = 0, rate = 0;
        bool little_endian = false, is_float = false;
        uint64_t data_off = 0;
        bool has_comm = false, has_ssnd = false;

        while (f && !(has_comm && has_ssnd)) {
            uint8_t hdr[8]{};
            if (!f.read(reinterpret_cast<char*>(hdr), 8)) break;
            const uint32_t sz = rd_u32_be(hdr + 4);
            const auto pos = static_cast<uint64_t>(f.tellg());
            if (std::memcmp(hdr, "COMM", 4) == 0 && sz >= 18) {
                std::vector<uint8_t> buf(std::min<uint32_t>(sz, 32));
                f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
                ch = rd_u16_be(buf.data());
                frames = rd_u32_be(buf.data() + 2);
                bits = rd_u16_be(buf.data() + 6);
                rate = static_cast<uint32_t>(std::llround(rd_ext80_be(buf.data() + 8)));
                if (is_aifc && buf.size() >= 22) {
                    if (std::memcmp(buf.data() + 18, "sowt", 4) == 0) little_endian = true;
                    else if (std::memcmp(buf.data() + 18, "fl32", 4) == 0 || std::memcmp(buf.data() + 18, "FL32", 4) == 0) is_float = true;
                    else if (std::memcmp(buf.data() + 18, "NONE", 4) != 0) return false;
                }
                has_comm = true;
            } else if (std::memcmp(hdr, "SSND", 4) == 0 && sz >= 8) {
                uint8_t ss[8]{};
                f.read(reinterpret_cast<char*>(ss), 8);
                const uint32_t off = rd_u32_be(ss);
                data_off = pos + 8 + off;
                has_ssnd = true;
            }
            const uint64_t next = pos + sz + (sz & 1u);
            f.seekg(static_cast<std::streamoff>(next), std::ios::beg);
        }

        if (!has_comm || !has_ssnd || !ch || !supported_pcm(rate)) return false;
        if (!is_float && bits != 16 && bits != 24 && bits != 32) return false;
        if (is_float && bits != 32) return false;

        file_ = std::move(f);
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(data_off), std::ios::beg);
        backend_ = Backend::aiff;
        data_offset_ = data_off;
        wav_bits_ = bits;
        wav_channels_ = ch;
        wav_is_float_ = is_float;
        aiff_le_ = little_endian;
        block_align_ = static_cast<uint32_t>(ch * (bits / 8));
        total_frames_ = frames;
        pos_frames_ = 0;
        const unsigned kbps = static_cast<unsigned>(std::llround(double(rate) * double(ch) * double(bits) / 1000.0));
        info_ = {rate, ch, bits, double(total_frames_) / double(rate), "AIFF", kbps};
        return true;
    }

    size_t read_aiff(std::vector<Frame>& out, size_t max_frames) {
        if (pos_frames_ >= total_frames_) return 0;
        const size_t n = static_cast<size_t>(std::min<uint64_t>(max_frames, total_frames_ - pos_frames_));
        raw_buf_.resize(n * block_align_);
        file_.read(reinterpret_cast<char*>(raw_buf_.data()), static_cast<std::streamsize>(raw_buf_.size()));
        const size_t got = static_cast<size_t>(file_.gcount()) / block_align_;
        if (!got) return 0;
        out.resize(got);
        const size_t bps = wav_bits_ / 8;
        const auto decode_sample = [&](const uint8_t* p) -> double {
            if (wav_is_float_) {
                uint32_t u = aiff_le_ ? rd_u32_le(p) : rd_u32_be(p);
                float v; std::memcpy(&v, &u, 4); return double(v);
            }
            if (wav_bits_ == 16) {
                const int16_t v = static_cast<int16_t>(aiff_le_ ? rd_u16_le(p) : rd_u16_be(p));
                return double(v) / 32768.0;
            }
            if (wav_bits_ == 24) {
                int32_t v = aiff_le_
                    ? (int32_t(p[0]) | (int32_t(p[1]) << 8) | (int32_t(p[2]) << 16))
                    : ((int32_t(p[0]) << 16) | (int32_t(p[1]) << 8) | int32_t(p[2]));
                if (v & 0x800000) v |= ~0xFFFFFF;
                return double(v) / 8388608.0;
            }
            const int32_t v = static_cast<int32_t>(aiff_le_ ? rd_u32_le(p) : rd_u32_be(p));
            return double(v) / 2147483648.0;
        };
        for (size_t i = 0; i < got; ++i) {
            const uint8_t* row = raw_buf_.data() + i * block_align_;
            const double l = decode_sample(row);
            const double r = (wav_channels_ >= 2) ? decode_sample(row + bps) : l;
            out[i] = {l, r};
        }
        pos_frames_ += got;
        return got;
    }

    // ---- Native Bit-Exact FP64 FLAC (dr_flac: 16/24/32-bit int32 -> IEEE 754 FP64, zero float24 rounding) ----
    bool try_open_flac(const std::filesystem::path& path) {
        drflac* f = drflac_open_file_w(path.c_str(), nullptr);
        if (!f) return false;
        if (!f->channels || !supported_pcm(f->sampleRate)) {
            drflac_close(f);
            return false;
        }
        flac_ = f;
        backend_ = Backend::flac;
        total_frames_ = f->totalPCMFrameCount;
        pos_frames_ = 0;
        const double dur = (f->sampleRate > 0) ? (double(total_frames_) / double(f->sampleRate)) : 0.0;
        unsigned kbps = 0;
        if (dur > 0.2) {
            std::error_code ec;
            const auto fsz = std::filesystem::file_size(path, ec);
            if (!ec && fsz > 0) {
                const uint64_t audio_off = f->firstFLACFramePosInBytes;
                const uint64_t payload = (audio_off > 0 && audio_off < fsz) ? (fsz - audio_off) : fsz;
                kbps = static_cast<unsigned>(std::llround((double(payload) * 8.0) / (dur * 1000.0)));
            }
        }
        info_ = {f->sampleRate, f->channels, f->bitsPerSample, dur, "FLAC", kbps};
        return true;
    }

    size_t read_flac(std::vector<Frame>& out, size_t max_frames) {
        if (!flac_) return 0;
        if (total_frames_ > 0 && pos_frames_ >= total_frames_) return 0;
        const size_t want = (total_frames_ > 0)
            ? static_cast<size_t>(std::min<uint64_t>(max_frames, total_frames_ - pos_frames_))
            : max_frames;
        if (!want) return 0;
        const unsigned ch = flac_->channels;
        flac_pcm_buf_.resize(want * ch);
        const drflac_uint64 got = drflac_read_pcm_frames_s32(flac_, want, flac_pcm_buf_.data());
        if (!got) return 0;
        out.resize(static_cast<size_t>(got));
        constexpr double inv = 1.0 / 2147483648.0;
        for (size_t i = 0; i < static_cast<size_t>(got); ++i) {
            const double l = static_cast<double>(flac_pcm_buf_[i * ch]) * inv;
            const double r = (ch >= 2) ? (static_cast<double>(flac_pcm_buf_[i * ch + 1]) * inv) : l;
            out[i] = {l, r};
        }
        pos_frames_ += got;
        return static_cast<size_t>(got);
    }

    // ---- Native DSF (1-bit DSD -> High-Purity -220 dB Byte-LUT Polyphase FP64 PCM Decimator) ----
    bool try_open_dsf(const std::filesystem::path& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        uint8_t dsd_hdr[28]{};
        if (!f.read(reinterpret_cast<char*>(dsd_hdr), 28)) return false;
        if (std::memcmp(dsd_hdr, "DSD ", 4) != 0) return false;

        uint8_t fmt[52]{};
        if (!f.read(reinterpret_cast<char*>(fmt), 52)) return false;
        if (std::memcmp(fmt, "fmt ", 4) != 0) return false;
        const uint32_t fmt_ver = rd_u32_le(fmt + 12);
        const uint32_t fmt_id = rd_u32_le(fmt + 16);
        const uint32_t ch = rd_u32_le(fmt + 24);
        const uint32_t dsd_rate = rd_u32_le(fmt + 28);
        const uint32_t bits_per_sample = rd_u32_le(fmt + 32);
        const uint64_t sample_count = rd_u64_le(fmt + 36);
        const uint32_t blk_bytes = rd_u32_le(fmt + 44);
        if (fmt_ver != 1 || fmt_id != 0 || ch < 1 || ch > 2 || !blk_bytes || blk_bytes > 65536) return false;
        if (bits_per_sample != 1 && bits_per_sample != 8) return false;

        uint8_t data_hdr[12]{};
        if (!f.read(reinterpret_cast<char*>(data_hdr), 12)) return false;
        if (std::memcmp(data_hdr, "data", 4) != 0) return false;

        const bool lsb_first = (bits_per_sample == 1);
        const unsigned out_rate = dsd_decim_.init(dsd_rate, ch, lsb_first);
        if (!out_rate) return false;

        dsf_channels_ = ch;
        dsf_block_bytes_ = blk_bytes;
        dsf_cur_block_ = 0;
        dsf_byte_pos_ = 0;
        dsf_block_loaded_ = false;
        data_offset_ = static_cast<uint64_t>(f.tellg());
        dsf_buf_.assign(size_t(blk_bytes) * ch, 0x69u);

        file_ = std::move(f);
        backend_ = Backend::dsf;
        total_frames_ = sample_count / uint64_t(dsd_decim_.total_decimation());
        pos_frames_ = 0;
        const unsigned ratio = (dsd_rate % 44100 == 0) ? (dsd_rate / 44100) : (dsd_rate / 48000);
        const unsigned kbps = static_cast<unsigned>(std::llround(double(dsd_rate) * double(ch) / 1000.0));
        info_ = {out_rate, ch, 1, double(total_frames_) / double(out_rate), "DSD" + std::to_string(ratio) + " (DSF)", kbps};
        return true;
    }

    size_t read_dsf(std::vector<Frame>& out, size_t max_frames) {
        if (pos_frames_ >= total_frames_) return 0;
        const size_t want = static_cast<size_t>(std::min<uint64_t>(max_frames, total_frames_ - pos_frames_));
        out.reserve(want);
        size_t bytes_needed = want * size_t(dsd_decim_.bytes_per_pcm_frame());

        while (bytes_needed > 0) {
            if (!dsf_block_loaded_) {
                const uint64_t off = data_offset_ + dsf_cur_block_ * uint64_t(dsf_block_bytes_) * uint64_t(dsf_channels_);
                file_.clear();
                file_.seekg(static_cast<std::streamoff>(off), std::ios::beg);
                file_.read(reinterpret_cast<char*>(dsf_buf_.data()), static_cast<std::streamsize>(dsf_buf_.size()));
                const size_t got = static_cast<size_t>(file_.gcount());
                if (got == 0) break;
                if (got < dsf_buf_.size()) {
                    std::fill(dsf_buf_.begin() + static_cast<std::ptrdiff_t>(got), dsf_buf_.end(), uint8_t(0x69u));
                }
                dsf_block_loaded_ = true;
            }
            const size_t avail = size_t(dsf_block_bytes_) - dsf_byte_pos_;
            const size_t take = std::min(bytes_needed, avail);
            const uint8_t* l_ptr = dsf_buf_.data() + dsf_byte_pos_;
            const uint8_t* r_ptr = (dsf_channels_ >= 2) ? (dsf_buf_.data() + dsf_block_bytes_ + dsf_byte_pos_) : l_ptr;
            dsd_decim_.process_planar(l_ptr, r_ptr, take, out);
            dsf_byte_pos_ += take;
            bytes_needed -= take;
            if (dsf_byte_pos_ >= size_t(dsf_block_bytes_)) {
                dsf_byte_pos_ = 0;
                ++dsf_cur_block_;
                dsf_block_loaded_ = false;
            }
        }
        pos_frames_ += out.size();
        return out.size();
    }

    // ---- Native DFF / DSDIFF (1-bit Byte-Interleaved MSB-First DSD -> -220 dB Byte-LUT FP64 PCM Decimator) ----
    bool try_open_dff(const std::filesystem::path& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        f.seekg(0, std::ios::end);
        const auto fsz_pos = f.tellg();
        if (fsz_pos < 16) return false;
        const uint64_t file_size = static_cast<uint64_t>(fsz_pos);
        f.seekg(0, std::ios::beg);

        uint8_t frm[16]{};
        if (!f.read(reinterpret_cast<char*>(frm), 16)) return false;
        if (std::memcmp(frm, "FRM8", 4) != 0 || std::memcmp(frm + 12, "DSD ", 4) != 0) return false;
        const uint64_t form_sz = rd_u64_be(frm + 4);
        const uint64_t form_end = std::min<uint64_t>(file_size, (form_sz > 4) ? (12ull + form_sz) : file_size);

        uint32_t dsd_rate = 0;
        uint16_t ch = 0;
        bool is_dst_compressed = false;
        uint64_t data_off = 0;
        uint64_t data_sz = 0;
        bool has_dsd = false;

        uint64_t pos = 16;
        int guard = 0;
        while (pos + 12ull <= form_end && guard++ < 64) {
            f.clear();
            f.seekg(static_cast<std::streamoff>(pos), std::ios::beg);
            uint8_t chdr[12]{};
            if (!f.read(reinterpret_cast<char*>(chdr), 12)) break;
            const uint64_t csz = rd_u64_be(chdr + 4);
            const uint64_t cpos = pos + 12ull;
            if (cpos > form_end) break;

            if (std::memcmp(chdr, "PROP", 4) == 0 && csz >= 4) {
                uint8_t ptype[4]{};
                if (f.read(reinterpret_cast<char*>(ptype), 4) && std::memcmp(ptype, "SND ", 4) == 0) {
                    const uint64_t prop_end = std::min<uint64_t>(form_end, cpos + csz);
                    uint64_t sp = cpos + 4ull;
                    int sguard = 0;
                    while (sp + 12ull <= prop_end && sguard++ < 32) {
                        f.clear();
                        f.seekg(static_cast<std::streamoff>(sp), std::ios::beg);
                        uint8_t shdr[12]{};
                        if (!f.read(reinterpret_cast<char*>(shdr), 12)) break;
                        const uint64_t ssz = rd_u64_be(shdr + 4);
                        const uint64_t spos = sp + 12ull;
                        if (std::memcmp(shdr, "FS  ", 4) == 0 && ssz >= 4) {
                            uint8_t b[4]{};
                            if (f.read(reinterpret_cast<char*>(b), 4)) dsd_rate = rd_u32_be(b);
                        } else if (std::memcmp(shdr, "CHNL", 4) == 0 && ssz >= 2) {
                            uint8_t b[2]{};
                            if (f.read(reinterpret_cast<char*>(b), 2)) ch = rd_u16_be(b);
                        } else if (std::memcmp(shdr, "CMPR", 4) == 0 && ssz >= 4) {
                            uint8_t b[4]{};
                            if (f.read(reinterpret_cast<char*>(b), 4) && std::memcmp(b, "DSD ", 4) != 0) {
                                is_dst_compressed = true;
                            }
                        }
                        const uint64_t next_sub = spos + ssz + (ssz & 1ull);
                        if (next_sub <= sp) break;
                        sp = next_sub;
                    }
                }
            } else if (std::memcmp(chdr, "DSD ", 4) == 0 && csz > 0) {
                data_off = cpos;
                data_sz = std::min<uint64_t>(csz, form_end - cpos);
                has_dsd = true;
            }
            if (has_dsd && dsd_rate > 0 && ch > 0) break;
            const uint64_t next_chunk = cpos + csz + (csz & 1ull);
            if (next_chunk <= pos) break;
            pos = next_chunk;
        }

        if (!has_dsd || is_dst_compressed || ch < 1 || ch > 2 || !dsd_rate) return false;
        const unsigned out_rate = dsd_decim_.init(dsd_rate, ch, /*lsb_first=*/false);
        if (!out_rate) return false;

        f.clear();
        f.seekg(static_cast<std::streamoff>(data_off), std::ios::beg);
        if (!f) return false;

        dsf_channels_ = ch;
        data_offset_ = data_off;
        dff_data_bytes_ = data_sz - (data_sz % ch);
        dff_bytes_left_ = dff_data_bytes_;
        dff_buf_.assign(size_t(16384) * ch, 0);
        dff_buf_pos_ = 0;
        dff_buf_len_ = 0;

        total_frames_ = (dff_data_bytes_ / ch) / uint64_t(dsd_decim_.bytes_per_pcm_frame());
        pos_frames_ = 0;
        file_ = std::move(f);
        backend_ = Backend::dff;
        const unsigned ratio = (dsd_rate % 44100 == 0) ? (dsd_rate / 44100) : (dsd_rate / 48000);
        const unsigned kbps = static_cast<unsigned>(std::llround(double(dsd_rate) * double(ch) / 1000.0));
        info_ = {out_rate, ch, 1, double(total_frames_) / double(out_rate), "DSD" + std::to_string(ratio) + " (DFF)", kbps};
        return true;
    }

    size_t read_dff(std::vector<Frame>& out, size_t max_frames) {
        if (pos_frames_ >= total_frames_) return 0;
        const size_t want = static_cast<size_t>(std::min<uint64_t>(max_frames, total_frames_ - pos_frames_));
        out.reserve(want);
        const size_t ch = dsf_channels_;
        size_t byte_frames_needed = want * size_t(dsd_decim_.bytes_per_pcm_frame());

        while (byte_frames_needed > 0) {
            if (dff_buf_pos_ + ch > dff_buf_len_) {
                if (dff_bytes_left_ < ch) break;
                const size_t to_read = static_cast<size_t>(std::min<uint64_t>(dff_buf_.size(), dff_bytes_left_));
                const size_t aligned_req = to_read - (to_read % ch);
                if (aligned_req < ch) break;
                file_.read(reinterpret_cast<char*>(dff_buf_.data()), static_cast<std::streamsize>(aligned_req));
                const size_t got = static_cast<size_t>(file_.gcount());
                const size_t aligned_got = got - (got % ch);
                if (aligned_got < ch) break;
                dff_bytes_left_ -= aligned_got;
                dff_buf_pos_ = 0;
                dff_buf_len_ = aligned_got;
            }
            const size_t avail_frames = (dff_buf_len_ - dff_buf_pos_) / ch;
            const size_t take_frames = std::min(byte_frames_needed, avail_frames);
            dsd_decim_.process_interleaved(dff_buf_.data() + dff_buf_pos_, take_frames, out);
            dff_buf_pos_ += take_frames * ch;
            byte_frames_needed -= take_frames;
        }
        pos_frames_ += out.size();
        return out.size();
    }

    // ---- Windows Media Foundation (FLAC, MP3, M4A/ALAC/AAC, WMA, OGG) ----
    void open_media_foundation(const std::filesystem::path& path, const std::string& ext) {
        HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
        if (FAILED(hr)) throw std::runtime_error("Media Foundation startup failed.");
        mf_started_ = true;

        uint64_t flac_audio_offset = 0;
        hr = MFCreateSourceReaderFromURL(path.c_str(), nullptr, &mf_reader_);
        if ((FAILED(hr) || !mf_reader_) && ext == ".flac") {
            // Fallback for FLAC files with huge metadata headers (e.g. >8-10 MB PADDING/PICTURE)
            // or non-standard leading ID3v2 headers rejected by Windows mfflac.dll.
            detail::CompactFlacByteStream* bs = nullptr;
            if (detail::CompactFlacByteStream::Create(path, &bs, &flac_audio_offset) && bs) {
                mf_byte_stream_ = bs;
                hr = MFCreateSourceReaderFromByteStream(bs, nullptr, &mf_reader_);
            }
        }
        if (FAILED(hr) || !mf_reader_) {
            close();
            throw std::runtime_error("Unsupported or unreadable audio file format.");
        }

        mf_reader_->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
        mf_reader_->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);

        // Inspect native audio format
        unsigned native_rate = 44100, native_ch = 2, native_bits = 16;
        IMFMediaType* native_type = nullptr;
        if (SUCCEEDED(mf_reader_->GetNativeMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &native_type)) && native_type) {
            UINT32 v = 0;
            if (SUCCEEDED(native_type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &v)) && v) native_rate = v;
            if (SUCCEEDED(native_type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &v)) && v) native_ch = v;
            if (SUCCEEDED(native_type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &v)) && v) native_bits = v;
            native_type->Release();
        }

        const unsigned out_rate = supported_pcm(native_rate)
            ? native_rate
            : ((native_rate % 11025 == 0) ? 44100u : 48000u);
        const unsigned out_ch = (native_ch == 1) ? 1u : 2u;

        // Request 32-bit IEEE float PCM at native sample rate (preserves full 24-bit integer precision bit-for-bit)
        IMFMediaType* req_type = nullptr;
        hr = MFCreateMediaType(&req_type);
        if (FAILED(hr) || !req_type) { close(); throw std::runtime_error("MFCreateMediaType failed."); }
        req_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        req_type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        req_type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, out_ch);
        req_type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, out_rate);
        req_type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
        req_type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, out_ch * 4);
        req_type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, out_rate * out_ch * 4);
        hr = mf_reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, req_type);
        req_type->Release();
        if (FAILED(hr)) {
            close();
            throw std::runtime_error("Media Foundation could not configure float PCM output.");
        }

        // Read back actual negotiated output format
        IMFMediaType* cur_type = nullptr;
        unsigned actual_rate = out_rate, actual_ch = out_ch;
        if (SUCCEEDED(mf_reader_->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur_type)) && cur_type) {
            UINT32 v = 0;
            if (SUCCEEDED(cur_type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &v)) && v) actual_rate = v;
            if (SUCCEEDED(cur_type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &v)) && v) actual_ch = v;
            cur_type->Release();
        }
        if (!supported_pcm(actual_rate)) {
            close();
            throw std::runtime_error("Unsupported audio sample rate: " + std::to_string(actual_rate) + " Hz");
        }

        double dur = 0.0;
        PROPVARIANT var;
        PropVariantInit(&var);
        if (SUCCEEDED(mf_reader_->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &var))) {
            if (var.vt == VT_UI8) dur = double(var.uhVal.QuadPart) * 1e-7;
            else if (var.vt == VT_I8) dur = double(var.hVal.QuadPart) * 1e-7;
        }
        PropVariantClear(&var);

        std::string codec = "AUDIO";
        if (ext == ".flac") codec = "FLAC";
        else if (ext == ".mp3") codec = "MP3";
        else if (ext == ".m4a" || ext == ".mp4") codec = "M4A / ALAC";
        else if (ext == ".aac") codec = "AAC";
        else if (ext == ".wma") codec = "WMA";
        else if (ext == ".ogg" || ext == ".opus") codec = "OGG";
        else if (ext == ".wav") codec = "WAV";

        backend_ = Backend::mf;
        mf_channels_ = actual_ch;
        pos_frames_ = 0;
        total_frames_ = static_cast<uint64_t>(std::llround(dur * actual_rate));
        unsigned kbps = 0;
        if (dur > 0.2) {
            std::error_code ec;
            auto fsz = std::filesystem::file_size(path, ec);
            if (!ec && fsz > 0) {
                const uint64_t payload = (flac_audio_offset > 0 && flac_audio_offset < fsz) ? (fsz - flac_audio_offset) : fsz;
                kbps = static_cast<unsigned>(std::llround((double(payload) * 8.0) / (dur * 1000.0)));
            }
        }
        info_ = {actual_rate, actual_ch, native_bits, dur, codec, kbps};
    }

    size_t read_mf(std::vector<Frame>& out, size_t max_frames) {
        out.reserve(max_frames);
        while (out.size() < max_frames) {
            if (mf_leftover_pos_ < mf_leftover_.size()) {
                const size_t take = std::min(max_frames - out.size(), mf_leftover_.size() - mf_leftover_pos_);
                out.insert(out.end(), mf_leftover_.begin() + mf_leftover_pos_, mf_leftover_.begin() + mf_leftover_pos_ + take);
                mf_leftover_pos_ += take;
                if (mf_leftover_pos_ >= mf_leftover_.size()) {
                    mf_leftover_.clear();
                    mf_leftover_pos_ = 0;
                }
                continue;
            }
            DWORD flags = 0;
            LONGLONG ts = 0;
            IMFSample* sample = nullptr;
            const HRESULT hr = mf_reader_->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, &ts, &sample);
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
                if (sample) sample->Release();
                break;
            }
            if (!sample) continue;
            if (mf_verify_zero_seek_) {
                if (ts > 5000000ll) {
                    sample->Release();
                    continue;
                }
                mf_verify_zero_seek_ = false;
            }

            IMFMediaBuffer* buf = nullptr;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
                BYTE* data = nullptr;
                DWORD len = 0;
                if (SUCCEEDED(buf->Lock(&data, nullptr, &len)) && data && len >= sizeof(float) * mf_channels_) {
                    const size_t nframes = len / (sizeof(float) * mf_channels_);
                    const float* fptr = reinterpret_cast<const float*>(data);
                    mf_leftover_.resize(nframes);
                    if (mf_channels_ == 1) {
                        for (size_t i = 0; i < nframes; ++i) {
                            const double v = double(fptr[i]);
                            mf_leftover_[i] = {v, v};
                        }
                    } else {
                        for (size_t i = 0; i < nframes; ++i) {
                            mf_leftover_[i] = {double(fptr[i * mf_channels_]), double(fptr[i * mf_channels_ + 1])};
                        }
                    }
                    mf_leftover_pos_ = 0;
                    buf->Unlock();
                }
                buf->Release();
            }
            sample->Release();
        }
        pos_frames_ += out.size();
        return out.size();
    }

    Backend backend_ = Backend::none;
    AudioTrackInfo info_{};
    std::ifstream file_;
    uint64_t data_offset_ = 0;
    uint32_t block_align_ = 0;
    uint64_t total_frames_ = 0;
    uint64_t pos_frames_ = 0;
    uint64_t range_start_frames_ = 0;
    uint64_t range_end_frames_ = 0;
    bool has_range_ = false;
    bool wav_is_float_ = false;
    bool aiff_le_ = false;
    uint16_t wav_bits_ = 16;
    uint16_t wav_channels_ = 2;
    std::vector<uint8_t> raw_buf_;

    // Native FLAC (dr_flac) state
    drflac* flac_ = nullptr;
    std::vector<int32_t> flac_pcm_buf_;

    // DSF / DFF -220 dB Byte-LUT x Multi-Stage Polyphase FP64 Decimator state
    DsdDecimator64 dsd_decim_;
    unsigned dsf_channels_ = 2;
    uint32_t dsf_block_bytes_ = 4096;
    uint64_t dsf_cur_block_ = 0;
    size_t dsf_byte_pos_ = 0;
    bool dsf_block_loaded_ = false;
    std::vector<uint8_t> dsf_buf_;
    // DFF (DSDIFF) streaming buffer state
    std::vector<uint8_t> dff_buf_;
    size_t dff_buf_pos_ = 0;
    size_t dff_buf_len_ = 0;
    uint64_t dff_data_bytes_ = 0;
    uint64_t dff_bytes_left_ = 0;

    // Media Foundation state
    bool mf_started_ = false;
    IMFSourceReader* mf_reader_ = nullptr;
    IMFByteStream* mf_byte_stream_ = nullptr;
    unsigned mf_channels_ = 2;
    std::vector<Frame> mf_leftover_;
    size_t mf_leftover_pos_ = 0;
    bool mf_verify_zero_seek_ = false;
};

} // namespace dsd

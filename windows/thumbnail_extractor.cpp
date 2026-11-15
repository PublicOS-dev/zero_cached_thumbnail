// Media Foundation + WIC video-frame thumbnail extractor.
//
// Pipeline: IMFSourceReader (open + decode-to-BGRA + seek-to-time)
//        -> IWICBitmap         (wrap decoded frame)
//        -> IWICBitmapFlipRotator (apply MF_MT_VIDEO_ROTATION if non-zero, so
//                                   iPhone portrait clips don't render sideways)
//        -> IWICBitmapScaler   (fit inside maxWidth x maxHeight, preserve AR)
//        -> IWICBitmapEncoder  (JPEG with caller's quality, written to destPath)
//
// All COM lifetimes via Microsoft::WRL::ComPtr. The MFStartup / CoInitialize
// pair lives in an RAII guard so any early return still tears down cleanly.

#include "thumbnail_extractor.h"

// Keep <windows.h>'s min/max macros from clobbering std::min / std::max /
// std::clamp downstream.
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace zero_cached_thumbnail {

namespace {

// ---- helpers ---------------------------------------------------------------

std::wstring Utf8ToWide(const std::string& utf8) {
  if (utf8.empty()) return L"";
  const int needed = ::MultiByteToWideChar(
      CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
  std::wstring out(static_cast<size_t>(needed), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                        static_cast<int>(utf8.size()), out.data(), needed);
  return out;
}

// Map a Media Foundation / WIC HRESULT to a stable Dart-visible error code.
// Anything codec-shaped (decoder missing, container unrecognised, transform
// failed to negotiate) collapses to CODEC_UNSUPPORTED so the caller's
// errorBuilder can show its "install HEVC extension" hint or just a placeholder.
const char* ClassifyHResult(HRESULT hr) {
  switch (hr) {
    case HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND):
    case HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND):
      return "FILE_NOT_FOUND";
    case MF_E_UNSUPPORTED_BYTESTREAM_TYPE:
    case MF_E_UNSUPPORTED_FORMAT:
    case MF_E_TOPO_CODEC_NOT_FOUND:
    case MF_E_INVALIDMEDIATYPE:
    case MF_E_TRANSFORM_TYPE_NOT_SET:
    case MF_E_NO_MORE_TYPES:
      return "CODEC_UNSUPPORTED";
    default:
      return "DECODE_FAILED";
  }
}

ExtractOutcome MakeError(HRESULT hr, const char* stage) {
  ExtractOutcome out;
  out.ok = false;
  out.error_code = ClassifyHResult(hr);
  char buf[256];
  _snprintf_s(buf, sizeof(buf), _TRUNCATE,
              "%s failed (hr=0x%08lX)", stage, static_cast<unsigned long>(hr));
  out.error_message = buf;
  return out;
}

// RAII guard for CoInitialize + MFStartup. MF wants multi-threaded apartment
// when called from a worker thread.
class MediaRuntime {
 public:
  MediaRuntime() {
    com_hr_ = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(com_hr_) || com_hr_ == RPC_E_CHANGED_MODE) {
      mf_hr_ = ::MFStartup(MF_VERSION);
    }
  }
  ~MediaRuntime() {
    if (SUCCEEDED(mf_hr_)) ::MFShutdown();
    if (SUCCEEDED(com_hr_)) ::CoUninitialize();
  }
  HRESULT mf() const { return mf_hr_; }

 private:
  HRESULT com_hr_ = E_FAIL;
  HRESULT mf_hr_ = E_FAIL;
};

// ---- pipeline stages -------------------------------------------------------

// Configure the source reader so the first video stream is selected and its
// output is uncompressed BGRA (RGB32 in MF terms). MF inserts whatever codec
// transforms it needs; failure here is almost always a missing decoder
// (HEVC without the Store extension, AV1 without its extension, etc).
HRESULT ConfigureReader(IMFSourceReader* reader) {
  HRESULT hr = reader->SetStreamSelection(
      static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
  if (FAILED(hr)) return hr;
  hr = reader->SetStreamSelection(
      static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE);
  if (FAILED(hr)) return hr;

  ComPtr<IMFMediaType> output_type;
  hr = ::MFCreateMediaType(&output_type);
  if (FAILED(hr)) return hr;
  hr = output_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  if (FAILED(hr)) return hr;
  hr = output_type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
  if (FAILED(hr)) return hr;
  return reader->SetCurrentMediaType(
      static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM),
      nullptr, output_type.Get());
}

// Read MF_MT_VIDEO_ROTATION off the *native* media type — the output type
// has the rotation stripped because we asked for RGB32. Mirrors the macOS
// implementation's reliance on AVAssetTrack.preferredTransform.
MFVideoRotationFormat ReadSourceRotation(IMFSourceReader* reader) {
  ComPtr<IMFMediaType> native_type;
  if (FAILED(reader->GetNativeMediaType(
          static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0,
          &native_type))) {
    return MFVideoRotationFormat_0;
  }
  UINT32 rotation = MFVideoRotationFormat_0;
  native_type->GetUINT32(MF_MT_VIDEO_ROTATION, &rotation);
  return static_cast<MFVideoRotationFormat>(rotation);
}

// Seek to `time_ms` if the source supports it. Best-effort: a non-seekable
// source still gives us frame zero, which matches what timeMs=0 callers want.
void SeekTo(IMFSourceReader* reader, int64_t time_ms) {
  if (time_ms <= 0) return;
  const LONGLONG hns = static_cast<LONGLONG>(time_ms) * 10'000LL;
  PROPVARIANT pos;
  ::PropVariantInit(&pos);
  pos.vt = VT_I8;
  pos.hVal.QuadPart = hns;
  reader->SetCurrentPosition(GUID_NULL, pos);
  ::PropVariantClear(&pos);
}

// Drain reader until a real video sample lands, or end-of-stream. Stream
// ticks and format-change notifications are skipped (and the format change is
// honored — the negotiated frame size can change mid-stream).
HRESULT ReadOneSample(IMFSourceReader* reader, ComPtr<IMFSample>* out_sample) {
  for (;;) {
    DWORD stream_index = 0;
    DWORD flags = 0;
    LONGLONG timestamp = 0;
    ComPtr<IMFSample> sample;
    HRESULT hr = reader->ReadSample(
        static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0,
        &stream_index, &flags, &timestamp, &sample);
    if (FAILED(hr)) return hr;
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
      return MF_E_END_OF_STREAM;
    }
    if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
      // Negotiated type changed; caller will re-query frame size after this.
    }
    if (sample) {
      *out_sample = sample;
      return S_OK;
    }
    // Null sample with no EOS flag → stream tick, keep reading.
  }
}

// Wrap MF's decoded BGRA bytes in a top-down WIC bitmap.
//
// MF's stride-sign convention is the inverse of typical image-processing: a
// POSITIVE MF_MT_DEFAULT_STRIDE means the buffer is bottom-up (matches the
// Windows DIB convention), a NEGATIVE stride means top-down. WIC's
// CreateBitmapFromMemory expects top-down data, so we flip when MF says
// bottom-up.
HRESULT SampleToBitmap(IWICImagingFactory* wic,
                       IMFSample* sample,
                       UINT32 width,
                       UINT32 height,
                       LONG src_stride,
                       ComPtr<IWICBitmap>* out_bitmap) {
  ComPtr<IMFMediaBuffer> buffer;
  HRESULT hr = sample->ConvertToContiguousBuffer(&buffer);
  if (FAILED(hr)) return hr;

  BYTE* data = nullptr;
  DWORD max_len = 0, cur_len = 0;
  hr = buffer->Lock(&data, &max_len, &cur_len);
  if (FAILED(hr)) return hr;

  const UINT32 dst_stride = width * 4;
  std::vector<BYTE> packed(static_cast<size_t>(dst_stride) * height);

  if (src_stride < 0) {
    // MF negative stride = top-down. Copy rows in order.
    const LONG abs_stride = -src_stride;
    for (UINT32 y = 0; y < height; ++y) {
      std::memcpy(packed.data() + y * dst_stride,
                  data + static_cast<size_t>(y) * abs_stride, dst_stride);
    }
  } else {
    // MF positive stride = bottom-up. Walk the source from the last row
    // upward to land top-down rows in `packed`.
    const LONG abs_stride = src_stride;
    BYTE* last_row = data + static_cast<size_t>(height - 1) * abs_stride;
    for (UINT32 y = 0; y < height; ++y) {
      std::memcpy(packed.data() + y * dst_stride,
                  last_row - static_cast<size_t>(y) * abs_stride, dst_stride);
    }
  }

  buffer->Unlock();

  ComPtr<IWICBitmap> bitmap;
  hr = wic->CreateBitmapFromMemory(width, height,
                                   GUID_WICPixelFormat32bppBGRA,
                                   dst_stride,
                                   static_cast<UINT>(packed.size()),
                                   packed.data(),
                                   &bitmap);
  if (FAILED(hr)) return hr;
  *out_bitmap = bitmap;
  return S_OK;
}

// Apply an MFVideoRotationFormat as a WIC bitmap rotation. Returns the source
// unchanged if rotation is zero (or an unrecognised value).
HRESULT ApplyRotation(IWICImagingFactory* wic,
                      ComPtr<IWICBitmapSource> source,
                      MFVideoRotationFormat rotation,
                      ComPtr<IWICBitmapSource>* out) {
  WICBitmapTransformOptions transform = WICBitmapTransformRotate0;
  switch (rotation) {
    case MFVideoRotationFormat_90:  transform = WICBitmapTransformRotate90;  break;
    case MFVideoRotationFormat_180: transform = WICBitmapTransformRotate180; break;
    case MFVideoRotationFormat_270: transform = WICBitmapTransformRotate270; break;
    default: *out = source; return S_OK;
  }
  ComPtr<IWICBitmapFlipRotator> rotator;
  HRESULT hr = wic->CreateBitmapFlipRotator(&rotator);
  if (FAILED(hr)) return hr;
  hr = rotator->Initialize(source.Get(), transform);
  if (FAILED(hr)) return hr;
  *out = rotator;
  return S_OK;
}

// Fit (w, h) inside (max_w, max_h) preserving aspect ratio. Never upscale.
void FitInside(UINT32 w, UINT32 h, UINT32 max_w, UINT32 max_h,
               UINT32* out_w, UINT32* out_h) {
  if (w == 0 || h == 0) {
    *out_w = max_w;
    *out_h = max_h;
    return;
  }
  const double sx = static_cast<double>(max_w) / w;
  const double sy = static_cast<double>(max_h) / h;
  const double s = std::min({sx, sy, 1.0});
  *out_w = std::max<UINT32>(1, static_cast<UINT32>(w * s));
  *out_h = std::max<UINT32>(1, static_cast<UINT32>(h * s));
}

// JPEG-encode `source` to `dest_path` at the given quality (0–100).
HRESULT EncodeJpeg(IWICImagingFactory* wic,
                   IWICBitmapSource* source,
                   const std::wstring& dest_path,
                   int quality) {
  ComPtr<IWICStream> stream;
  HRESULT hr = wic->CreateStream(&stream);
  if (FAILED(hr)) return hr;
  hr = stream->InitializeFromFilename(dest_path.c_str(), GENERIC_WRITE);
  if (FAILED(hr)) return hr;

  ComPtr<IWICBitmapEncoder> encoder;
  hr = wic->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder);
  if (FAILED(hr)) return hr;
  hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
  if (FAILED(hr)) return hr;

  ComPtr<IWICBitmapFrameEncode> frame;
  ComPtr<IPropertyBag2> props;
  hr = encoder->CreateNewFrame(&frame, &props);
  if (FAILED(hr)) return hr;

  if (props) {
    PROPBAG2 option = {};
    option.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
    VARIANT v;
    ::VariantInit(&v);
    v.vt = VT_R4;
    v.fltVal = std::clamp(quality, 1, 100) / 100.0f;
    props->Write(1, &option, &v);
    ::VariantClear(&v);
  }

  hr = frame->Initialize(props.Get());
  if (FAILED(hr)) return hr;

  UINT32 src_w = 0, src_h = 0;
  hr = source->GetSize(&src_w, &src_h);
  if (FAILED(hr)) return hr;
  hr = frame->SetSize(src_w, src_h);
  if (FAILED(hr)) return hr;

  // JPEG can't hold alpha; let WIC negotiate the closest pixel format.
  WICPixelFormatGUID pixel_format = GUID_WICPixelFormat24bppBGR;
  hr = frame->SetPixelFormat(&pixel_format);
  if (FAILED(hr)) return hr;

  hr = frame->WriteSource(source, nullptr);
  if (FAILED(hr)) return hr;
  hr = frame->Commit();
  if (FAILED(hr)) return hr;
  hr = encoder->Commit();
  if (FAILED(hr)) return hr;
  return S_OK;
}

}  // namespace

// ---- entry point -----------------------------------------------------------

ExtractOutcome ExtractThumbnail(const ExtractRequest& request) {
  MediaRuntime runtime;
  if (FAILED(runtime.mf())) {
    return MakeError(runtime.mf(), "MFStartup");
  }

  const std::wstring wide_video = Utf8ToWide(request.video_path);
  const std::wstring wide_dest = Utf8ToWide(request.dest_path);

  // Reader configuration attributes — async-off, advanced video processing on
  // (lets MF auto-rotate / colour-convert when it can).
  ComPtr<IMFAttributes> reader_attrs;
  HRESULT hr = ::MFCreateAttributes(&reader_attrs, 2);
  if (FAILED(hr)) return MakeError(hr, "MFCreateAttributes");
  reader_attrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING,
                          TRUE);

  ComPtr<IMFSourceReader> reader;
  hr = ::MFCreateSourceReaderFromURL(wide_video.c_str(), reader_attrs.Get(),
                                     &reader);
  if (FAILED(hr)) return MakeError(hr, "MFCreateSourceReaderFromURL");

  hr = ConfigureReader(reader.Get());
  if (FAILED(hr)) return MakeError(hr, "ConfigureReader");

  const MFVideoRotationFormat rotation = ReadSourceRotation(reader.Get());
  SeekTo(reader.Get(), request.time_ms);

  ComPtr<IMFSample> sample;
  hr = ReadOneSample(reader.Get(), &sample);
  // If we ran past the end (e.g. caller clamped to duration), retry from t=0.
  if (hr == MF_E_END_OF_STREAM && request.time_ms > 0) {
    SeekTo(reader.Get(), 0);
    hr = ReadOneSample(reader.Get(), &sample);
  }
  if (FAILED(hr)) return MakeError(hr, "ReadSample");

  // Frame size + stride come from the *current* output type, which may have
  // changed during the read (CURRENTMEDIATYPECHANGED).
  ComPtr<IMFMediaType> output_type;
  hr = reader->GetCurrentMediaType(
      static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &output_type);
  if (FAILED(hr)) return MakeError(hr, "GetCurrentMediaType");

  UINT32 width = 0, height = 0;
  hr = ::MFGetAttributeSize(output_type.Get(), MF_MT_FRAME_SIZE, &width,
                            &height);
  if (FAILED(hr)) return MakeError(hr, "MFGetAttributeSize");

  LONG default_stride = 0;
  // MF_MT_DEFAULT_STRIDE is a UINT32 but encodes a signed value (negative for
  // top-down frames per MF convention; positive for bottom-up).
  UINT32 raw_stride = 0;
  if (FAILED(output_type->GetUINT32(MF_MT_DEFAULT_STRIDE, &raw_stride))) {
    LONG computed = 0;
    if (FAILED(::MFGetStrideForBitmapInfoHeader(MFVideoFormat_RGB32.Data1,
                                                width, &computed))) {
      computed = static_cast<LONG>(width * 4);
    }
    default_stride = computed;
  } else {
    default_stride = static_cast<LONG>(static_cast<int32_t>(raw_stride));
  }

  ComPtr<IWICImagingFactory> wic;
  hr = ::CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                          CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
  if (FAILED(hr)) return MakeError(hr, "CoCreateInstance(WICImagingFactory)");

  ComPtr<IWICBitmap> bitmap;
  hr = SampleToBitmap(wic.Get(), sample.Get(), width, height, default_stride,
                      &bitmap);
  if (FAILED(hr)) return MakeError(hr, "SampleToBitmap");

  ComPtr<IWICBitmapSource> oriented;
  hr = ApplyRotation(wic.Get(), bitmap, rotation, &oriented);
  if (FAILED(hr)) return MakeError(hr, "ApplyRotation");

  UINT32 oriented_w = 0, oriented_h = 0;
  oriented->GetSize(&oriented_w, &oriented_h);

  UINT32 target_w = 0, target_h = 0;
  FitInside(oriented_w, oriented_h,
            static_cast<UINT32>(std::max(1, request.max_width)),
            static_cast<UINT32>(std::max(1, request.max_height)),
            &target_w, &target_h);

  ComPtr<IWICBitmapSource> final_source = oriented;
  if (target_w != oriented_w || target_h != oriented_h) {
    ComPtr<IWICBitmapScaler> scaler;
    hr = wic->CreateBitmapScaler(&scaler);
    if (FAILED(hr)) return MakeError(hr, "CreateBitmapScaler");
    hr = scaler->Initialize(oriented.Get(), target_w, target_h,
                            WICBitmapInterpolationModeFant);
    if (FAILED(hr)) return MakeError(hr, "Scaler::Initialize");
    final_source = scaler;
  }

  hr = EncodeJpeg(wic.Get(), final_source.Get(), wide_dest, request.quality);
  if (FAILED(hr)) {
    ExtractOutcome out = MakeError(hr, "EncodeJpeg");
    out.error_code = "WRITE_FAILED";
    return out;
  }

  ExtractOutcome out;
  out.ok = true;
  return out;
}

}  // namespace zero_cached_thumbnail

#include "image_decoder.hpp"

#include "thumbnail_data.hpp"

#include <Windows.h>
#include <objbase.h>
#include <wincodec.h>

#include <wrl/client.h>

#include <algorithm>
#include <cstdint>

#include "src/webp/decode.h"

namespace fallout76::modBrowser {
namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT kMaxSourceSize = 8192;

// Largest decoded source, in pixels. A lossless WebP or PNG of a few KB can
// declare 8192x8192, which would need 256 MB; 25,000,000 pixels is 100 MB.
constexpr std::uint64_t kMaxSourcePixels = 25'000'000;

bool isSourceSizeAllowed(std::uint64_t width, std::uint64_t height) noexcept
{
    return width != 0 && height != 0 && width <= kMaxSourceSize && height <= kMaxSourceSize &&
        width * height <= kMaxSourcePixels;
}

// COM and the WIC factory of one thread. They are created by the first
// decode on the thread and kept until releaseDecoderThread() or the end of the
// thread, so a worker does not initialize COM and create a factory per image.
// RPC_E_CHANGED_MODE means the thread already runs in another apartment mode,
// which WIC accepts.
class WicThreadState final {
public:
    ~WicThreadState() { release(); }

    HRESULT getFactory(IWICImagingFactory*& factory)
    {
        if (factory_ == nullptr) {
            if (!comInitialized_)
                comInitialized_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            const HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&factory_));
            if (FAILED(hr))
                return hr;
        }
        factory = factory_.Get();
        return S_OK;
    }

    void release()
    {
        factory_.Reset();
        if (comInitialized_)
            CoUninitialize();
        comInitialized_ = false;
    }

private:
    ComPtr<IWICImagingFactory> factory_;
    bool comInitialized_{};
};

thread_local WicThreadState wicThreadState;

}

namespace {

// libwebp crops first and scales the cropped area, which is the cover crop.
// Crop offsets are rounded down to even numbers.
DecodedThumbnail decodeWebp(std::string_view fileBytes, int targetWidth, int targetHeight)
{
    DecodedThumbnail decoded;
    decoded.decoder = "libwebp";
    const auto* data = reinterpret_cast<const std::uint8_t*>(fileBytes.data());

    WebPDecoderConfig config;
    if (!WebPInitDecoderConfig(&config)) {
        decoded.result = VP8_STATUS_INVALID_PARAM;
        return decoded;
    }
    VP8StatusCode status = WebPGetFeatures(data, fileBytes.size(), &config.input);
    if (status != VP8_STATUS_OK) {
        decoded.result = status;
        return decoded;
    }
    decoded.sourceWidth = config.input.width;
    decoded.sourceHeight = config.input.height;
    if (config.input.has_animation) {
        decoded.result = VP8_STATUS_UNSUPPORTED_FEATURE;
        return decoded;
    }
    if (config.input.width <= 0 || config.input.height <= 0 ||
        !isSourceSizeAllowed(static_cast<std::uint64_t>(config.input.width),
            static_cast<std::uint64_t>(config.input.height))) {
        decoded.result = VP8_STATUS_INVALID_PARAM;
        return decoded;
    }

    const CropRect crop = coverCropRect(config.input.width, config.input.height,
        targetWidth, targetHeight);
    config.options.use_cropping = 1;
    config.options.crop_left = crop.x;
    config.options.crop_top = crop.y;
    config.options.crop_width = crop.width;
    config.options.crop_height = crop.height;
    config.options.use_scaling = 1;
    config.options.scaled_width = targetWidth;
    config.options.scaled_height = targetHeight;
    // The fancy chroma upsampling of a lossy image is wasted when the crop is
    // scaled down by more than half.
    if (crop.width > 2 * targetWidth || crop.height > 2 * targetHeight)
        config.options.no_fancy_upsampling = 1;

    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(targetWidth) * targetHeight * 4);
    config.output.colorspace = MODE_bgrA;
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = pixels.data();
    config.output.u.RGBA.stride = targetWidth * 4;
    config.output.u.RGBA.size = pixels.size();
    status = WebPDecode(data, fileBytes.size(), &config);
    if (status != VP8_STATUS_OK) {
        decoded.result = status;
        return decoded;
    }
    decoded.bgra = std::move(pixels);
    return decoded;
}

}

DecodedThumbnail decodeThumbnail(std::string_view fileBytes)
{
    return decodeImage(fileBytes, kThumbnailWidth, kThumbnailHeight);
}

DecodedThumbnail decodeImage(std::string_view fileBytes, int targetWidth, int targetHeight)
{
    if (sniffImageFormat(fileBytes) == ImageFormat::WebP)
        return decodeWebp(fileBytes, targetWidth, targetHeight);

    DecodedThumbnail decoded;
    IWICImagingFactory* factory = nullptr;
    HRESULT hr = wicThreadState.getFactory(factory);
    if (FAILED(hr)) {
        decoded.result = hr;
        return decoded;
    }

    // IWICStream::InitializeFromMemory does not copy, so fileBytes must stay valid.
    ComPtr<IWICStream> stream;
    hr = factory->CreateStream(&stream);
    if (SUCCEEDED(hr))
        hr = stream->InitializeFromMemory(
            reinterpret_cast<BYTE*>(const_cast<char*>(fileBytes.data())),
            static_cast<DWORD>(fileBytes.size()));
    ComPtr<IWICBitmapDecoder> decoder;
    if (SUCCEEDED(hr))
        hr = factory->CreateDecoderFromStream(
            stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
    ComPtr<IWICBitmapFrameDecode> frame;
    if (SUCCEEDED(hr))
        hr = decoder->GetFrame(0, &frame);
    UINT width = 0;
    UINT height = 0;
    if (SUCCEEDED(hr))
        hr = frame->GetSize(&width, &height);
    if (FAILED(hr)) {
        decoded.result = hr;
        return decoded;
    }
    decoded.sourceWidth = static_cast<int>(width);
    decoded.sourceHeight = static_cast<int>(height);
    if (!isSourceSizeAllowed(width, height)) {
        decoded.result = WINCODEC_ERR_IMAGESIZEOUTOFRANGE;
        return decoded;
    }

    // Premultiplied, so a transparent area becomes black instead of showing
    // the color values stored under it.
    ComPtr<IWICFormatConverter> converter;
    hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr))
        hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) {
        decoded.result = hr;
        return decoded;
    }

    // The cover crop is taken from the scaled image instead of cropping first:
    // IWICBitmapClipper is not implemented by Wine, and copying the crop out of
    // the full-size image needs a buffer of up to 100 MB. The image is scaled
    // until its short side (relative to the target aspect ratio) equals the
    // target, so the centered crop of the scaled image is exactly the target size.
    const std::int64_t sourceW = decoded.sourceWidth;
    const std::int64_t sourceH = decoded.sourceHeight;
    std::int64_t scaledWidth = targetWidth;
    std::int64_t scaledHeight = targetHeight;
    if (sourceW * targetHeight >= sourceH * targetWidth)
        scaledWidth = std::max<std::int64_t>(targetWidth, (sourceW * targetHeight + sourceH / 2) / sourceH);
    else
        scaledHeight = std::max<std::int64_t>(targetHeight, (sourceH * targetWidth + sourceW / 2) / sourceW);
    const CropRect crop = coverCropRect(static_cast<int>(scaledWidth), static_cast<int>(scaledHeight),
        targetWidth, targetHeight);
    const WICRect cropRect{crop.x, crop.y, crop.width, crop.height};

    ComPtr<IWICBitmapScaler> scaler;
    IWICBitmapSource* source = converter.Get();
    if (scaledWidth != sourceW || scaledHeight != sourceH) {
        hr = factory->CreateBitmapScaler(&scaler);
        if (SUCCEEDED(hr))
            hr = scaler->Initialize(converter.Get(), static_cast<UINT>(scaledWidth),
                static_cast<UINT>(scaledHeight), WICBitmapInterpolationModeFant);
        if (FAILED(hr)) {
            decoded.result = hr;
            return decoded;
        }
        source = scaler.Get();
    }

    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(targetWidth) * targetHeight * 4);
    hr = source->CopyPixels(&cropRect, static_cast<UINT>(targetWidth) * 4, static_cast<UINT>(pixels.size()),
        pixels.data());
    if (FAILED(hr)) {
        decoded.result = hr;
        return decoded;
    }
    decoded.bgra = std::move(pixels);
    return decoded;
}

void releaseDecoderThread()
{
    wicThreadState.release();
}

}

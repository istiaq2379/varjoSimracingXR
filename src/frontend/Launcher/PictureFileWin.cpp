// PictureFileWin: choosing and reading a picture file with the Windows Imaging Component (M7b).
#include "PictureFileWin.h"

#include "WinUtil.h"  // errorText

#include <windows.h>

#include <commdlg.h>
#include <propidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace srxr::frontend::picture {

namespace {

using Microsoft::WRL::ComPtr;

// COM for this thread while it reads; a thread that has COM in another mode keeps that.
struct ComScope {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComScope() = default;
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
    ~ComScope()
    {
        if (SUCCEEDED(hr)) {
            CoUninitialize();
        }
    }
};

// How the picture must be turned: the camera writes it into the file (EXIF orientation).
WICBitmapTransformOptions turnOf(IWICBitmapFrameDecode* frame)
{
    ComPtr<IWICMetadataQueryReader> reader;
    if (FAILED(frame->GetMetadataQueryReader(&reader))) {
        return WICBitmapTransformRotate0;
    }
    USHORT orientation = 1;
    for (const wchar_t* name : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"}) {
        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(reader->GetMetadataByName(name, &value)) && value.vt == VT_UI2) {
            orientation = value.uiVal;
        }
        PropVariantClear(&value);
    }
    const auto both = [](WICBitmapTransformOptions a, WICBitmapTransformOptions b) { return static_cast<WICBitmapTransformOptions>(a | b); };
    switch (orientation) {
    case 2: return WICBitmapTransformFlipHorizontal;
    case 3: return WICBitmapTransformRotate180;
    case 4: return WICBitmapTransformFlipVertical;
    case 5: return both(WICBitmapTransformRotate270, WICBitmapTransformFlipHorizontal);
    case 6: return WICBitmapTransformRotate90;
    case 7: return both(WICBitmapTransformRotate90, WICBitmapTransformFlipHorizontal);
    case 8: return WICBitmapTransformRotate270;
    default: return WICBitmapTransformRotate0;
    }
}

}  // namespace

std::optional<std::filesystem::path> choosePicture(void* hwnd, std::string& error)
{
    error.clear();
    std::array<wchar_t, 32768> name{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = static_cast<HWND>(hwnd);
    dialog.lpstrFilter = L"Pictures\0*.jpg;*.jpeg;*.png;*.bmp;*.tif;*.tiff;*.heic;*.webp\0All files\0*.*\0";
    dialog.lpstrFile = name.data();
    dialog.nMaxFile = static_cast<DWORD>(name.size());
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&dialog)) {
        if (const DWORD code = CommDlgExtendedError()) {
            error = "Windows can't show its file window (code " + std::to_string(code) + ").";
        }
        return std::nullopt;
    }
    return std::filesystem::path(name.data());
}

std::optional<detection::ColourPicture> readPicture(const std::filesystem::path& file, int maxPixels, std::string& error)
{
    error.clear();
    const ComScope com;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) {
        hr = factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
    }
    if (SUCCEEDED(hr)) {
        hr = decoder->GetFrame(0, &frame);
    }
    UINT width = 0, height = 0;
    if (SUCCEEDED(hr)) {
        hr = frame->GetSize(&width, &height);
    }
    if (FAILED(hr) || width == 0 || height == 0) {
        error = "Windows can't read this picture (" + win::errorText(static_cast<unsigned long>(hr)) + "). Save it as JPEG or PNG and try again.";
        return std::nullopt;
    }
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> converter;
    ComPtr<IWICBitmap> whole;  // in memory: turning a file's picture line by line is very slow
    ComPtr<IWICBitmapFlipRotator> turned;
    const double shrink = std::min(1.0, static_cast<double>(maxPixels) / static_cast<double>(std::max(width, height)));
    const UINT toWidth = std::max(1u, static_cast<UINT>(width * shrink)), toHeight = std::max(1u, static_cast<UINT>(height * shrink));
    hr = factory->CreateBitmapScaler(&scaler);
    if (SUCCEEDED(hr)) {
        hr = scaler->Initialize(frame.Get(), toWidth, toHeight, WICBitmapInterpolationModeFant);
    }
    if (SUCCEEDED(hr)) {
        hr = factory->CreateFormatConverter(&converter);
    }
    if (SUCCEEDED(hr)) {
        hr = converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    }
    if (SUCCEEDED(hr)) {
        hr = factory->CreateBitmapFromSource(converter.Get(), WICBitmapCacheOnLoad, &whole);
    }
    if (SUCCEEDED(hr)) {
        hr = factory->CreateBitmapFlipRotator(&turned);
    }
    if (SUCCEEDED(hr)) {
        hr = turned->Initialize(whole.Get(), turnOf(frame.Get()));
    }
    if (SUCCEEDED(hr)) {
        hr = turned->GetSize(&width, &height);
    }
    detection::ColourPicture picture;
    if (SUCCEEDED(hr)) {
        picture.width = static_cast<int>(width);
        picture.height = static_cast<int>(height);
        picture.rgba.resize(4 * static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
        hr = turned->CopyPixels(nullptr, 4 * width, static_cast<UINT>(picture.rgba.size()), picture.rgba.data());
    }
    if (FAILED(hr)) {
        error = "Windows can't read this picture (" + win::errorText(static_cast<unsigned long>(hr)) + "). Save it as JPEG or PNG and try again.";
        return std::nullopt;
    }
    return picture;
}

}  // namespace srxr::frontend::picture

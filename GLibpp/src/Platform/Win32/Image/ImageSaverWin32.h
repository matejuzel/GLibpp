#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace GLibpp::Platform
{

    // Zapis PNG pres WIC (soucast Windows). GDI+, kterym se obrazky ctou,
    // neumi zapsat 16 bitu sede.
    //
    // Radky shora dolu, bez mezer. Existujici soubor se prepise. Selhani:
    // std::runtime_error s kodem chyby. Libovolne vlakno; COM si zapne samo.
    struct ImageSaverWin32
    {

        // 0xAARRGGBB; alfa se zahodi (v obrazu okna nic neznamena)
        static void Save(const std::filesystem::path& file, uint32_t width, uint32_t height, const uint32_t* argb)
        {
            const size_t rowBytes = size_t(width) * 3;
            std::vector<uint8_t> row(rowBytes);
            write(file, width, height, GUID_WICPixelFormat24bppBGR, rowBytes, [&](uint32_t y)
            {
                for (size_t x = 0; x < width; ++x)
                {
                    const uint32_t pixel = argb[size_t(y) * width + x];
                    row[x * 3 + 0] = uint8_t(pixel);
                    row[x * 3 + 1] = uint8_t(pixel >> 8);
                    row[x * 3 + 2] = uint8_t(pixel >> 16);
                }
                return row.data();
            });
        }

        // 16 bitu sede, 65535 = bila
        static void Save(const std::filesystem::path& file, uint32_t width, uint32_t height, const uint16_t* gray)
        {
            write(file, width, height, GUID_WICPixelFormat16bppGray, size_t(width) * 2, [&](uint32_t y)
            {
                // WIC bere bajty jen ke cteni, ale parametr nema const
                return reinterpret_cast<uint8_t*>(const_cast<uint16_t*>(gray + size_t(y) * width));
            });
        }

    private:

        template <typename T>
        using ComPtr = Microsoft::WRL::ComPtr<T>;

        static void verify(HRESULT result, const char* what)
        {
            if (FAILED(result))
            {
                char text[96];
                std::snprintf(text, sizeof(text), "PNG: %s selhalo (0x%08lX)",
                    what, static_cast<unsigned long>(result));
                throw std::runtime_error(text);
            }
        }

        struct ComSession
        {
            // vlakno, ktere uz ma COM v jinem rezimu, ho pouzije tak
            const HRESULT started = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

            ComSession() = default;

            ~ComSession()
            {
                if (SUCCEEDED(started))
                {
                    CoUninitialize();
                }
            }

            ComSession(const ComSession&) = delete;
            ComSession& operator=(const ComSession&) = delete;
        };

        template <typename Row>
        static void write(const std::filesystem::path& file, uint32_t width, uint32_t height,
            const GUID& format, size_t rowBytes, const Row& row)
        {
            const ComSession com;
            ComPtr<IWICImagingFactory> factory;
            const HRESULT created = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&factory));
            verify(created, "spusteni WIC");
            ComPtr<IWICStream> stream;
            verify(factory->CreateStream(&stream), "CreateStream");
            verify(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE), "zalozeni souboru");
            ComPtr<IWICBitmapEncoder> encoder;
            verify(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "CreateEncoder");
            verify(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "priprava souboru");
            ComPtr<IWICBitmapFrameEncode> frame;
            verify(encoder->CreateNewFrame(&frame, nullptr), "CreateNewFrame");
            verify(frame->Initialize(nullptr), "priprava obrazku");
            verify(frame->SetSize(width, height), "SetSize");
            WICPixelFormatGUID accepted = format;
            verify(frame->SetPixelFormat(&accepted), "SetPixelFormat");
            if (accepted != format)
            {
                throw std::runtime_error("PNG: format pixelu system neumi zapsat");
            }
            for (uint32_t y = 0; y < height; ++y)
            {
                verify(frame->WritePixels(1, UINT(rowBytes), UINT(rowBytes), row(y)), "zapis radku");
            }
            verify(frame->Commit(), "dokonceni obrazku");
            verify(encoder->Commit(), "dokonceni souboru");
        }
    };

}

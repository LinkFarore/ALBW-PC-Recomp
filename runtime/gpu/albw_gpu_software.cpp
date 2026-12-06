// Software GPU backend: Azahar's RasterizerSoftware.  Bit-exact with the
// reference harness (also Azahar's software renderer); used for regression
// tests and as a fallback.  Screens are read straight from guest memory, as
// Azahar's RendererSoftware::LoadFBToScreenInfo does.
#include "albw_gpu_pica.h"

#include "common/color.h"

#include <cstdio>
#include "video_core/renderer_software/sw_rasterizer.h"

namespace albw_gpu {
namespace {

// Draws nothing.  PICA still processes every command; vertex batches are
// claimed as "accelerated" so no vertex shaders run.
class NullRasterizer final : public VideoCore::RasterizerInterface {
public:
    void AddTriangle(const Pica::OutputVertex&, const Pica::OutputVertex&, const Pica::OutputVertex&) override {}
    void DrawTriangles() override {}
    void FlushAll() override {}
    void FlushRegion(PAddr, u32) override {}
    void InvalidateRegion(PAddr, u32) override {}
    void FlushAndInvalidateRegion(PAddr, u32) override {}
    void ClearAll(bool) override {}
    bool AccelerateDrawBatch(bool) override { return true; }
};

// RasterizerSoftware that can log what it's given (TraceTriangles).
class TracingRasterizer final : public SwRenderer::RasterizerSoftware {
public:
    TracingRasterizer(Memory::MemorySystem& memory, Pica::PicaCore& pica)
        : SwRenderer::RasterizerSoftware(memory, pica), mPica(pica) {}
    ~TracingRasterizer() override { Trace({}); }
    bool Trace(const std::string& path) {
        if (mFile) std::fclose(mFile), mFile = nullptr;
        if (!path.empty()) mFile = std::fopen(path.c_str(), "wb");
        return path.empty() || mFile;
    }
    void AddTriangle(const Pica::OutputVertex& v0, const Pica::OutputVertex& v1,
                     const Pica::OutputVertex& v2) override {
        if (mFile) {
            uint64_t h = 1469598103934665603ULL;  // FNV-1a over the register file
            const auto* r = reinterpret_cast<const uint8_t*>(&mPica.regs.internal);
            for (size_t i = 0; i < sizeof(mPica.regs.internal); ++i) h = (h ^ r[i]) * 1099511628211ULL;
            std::fwrite(&h, sizeof h, 1, mFile);
            for (const auto* v : {&v0, &v1, &v2}) std::fwrite(v, sizeof(Pica::OutputVertex), 1, mFile);
        }
        SwRenderer::RasterizerSoftware::AddTriangle(v0, v1, v2);
    }

private:
    Pica::PicaCore& mPica;
    FILE* mFile = nullptr;
};

class SoftwareGpu final : public PicaGpu {
public:
    SoftwareGpu(Oot3dNativeGame::NativeA32Memory& memory, const GpuConfig& config)
        : PicaGpu(memory, config) {
        mRasterizer = std::make_unique<TracingRasterizer>(MemorySystem(), Pica());
        BindRasterizer(mRasterizer.get());
    }

    bool TraceTriangles(const std::string& path) override { return mRasterizer->Trace(path); }

    void SetRendering(bool enabled) override {
        if (enabled) BindRasterizer(mRasterizer.get());
        else BindRasterizer(&mNull);
    }

    bool ReadScreen(int screen, Screen* out) override {
        const auto& regs = Pica().regs;
        const auto& framebuffer = regs.framebuffer_config[screen == 0 ? 0 : 1];
        const auto& fill = screen == 0 ? Pica().regs_lcd.color_fill_top : Pica().regs_lcd.color_fill_bottom;
        const PAddr addr = framebuffer.active_fb == 0 ? framebuffer.address_left1 : framebuffer.address_left2;
        const int bpp = Pica::BytesPerPixel(framebuffer.color_format);
        const uint8_t* data = Physical().Pointer(addr);
        if (data == nullptr || bpp == 0 || framebuffer.stride == 0) return false;
        const int pixelStride = static_cast<int>(framebuffer.stride) / bpp;  // 240
        const int height = static_cast<int>(framebuffer.height);             // 400 or 320
        out->Width = height;
        out->Height = pixelStride;
        out->Rgba.assign(static_cast<size_t>(out->Width) * out->Height, 0);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < pixelStride; ++x) {
                const uint8_t* pixel = data + (y * pixelStride + pixelStride - x) * bpp;
                Common::Vec4<u8> c;
                if (fill.is_enabled || ForceBlack()) {
                    c = ForceBlack() ? Common::Vec4<u8>(0, 0, 0, 255)
                                     : Common::Vec4<u8>(fill.color_r, fill.color_g, fill.color_b, 255);
                } else {
                    switch (framebuffer.color_format) {
                    case Pica::PixelFormat::RGBA8: c = Common::Color::DecodeRGBA8(pixel); break;
                    case Pica::PixelFormat::RGB8: c = Common::Color::DecodeRGB8(pixel); break;
                    case Pica::PixelFormat::RGB565: c = Common::Color::DecodeRGB565(pixel); break;
                    case Pica::PixelFormat::RGB5A1: c = Common::Color::DecodeRGB5A1(pixel); break;
                    case Pica::PixelFormat::RGBA4: c = Common::Color::DecodeRGBA4(pixel); break;
                    default: c = Common::Vec4<u8>(255, 0, 255, 255); break;
                    }
                }
                // The 3DS LCDs are portrait: column x of the stored image is row x.
                out->Rgba[static_cast<size_t>(x) * out->Width + y] =
                    c.r() | (c.g() << 8) | (c.b() << 16) | 0xFF000000U;
            }
        }
        return true;
    }

private:
    std::unique_ptr<TracingRasterizer> mRasterizer;
    NullRasterizer mNull;
};

}  // namespace

std::unique_ptr<Gpu> CreateSoftwareGpu(Oot3dNativeGame::NativeA32Memory& memory, const GpuConfig& config) {
    return std::make_unique<SoftwareGpu>(memory, config);
}

}  // namespace albw_gpu

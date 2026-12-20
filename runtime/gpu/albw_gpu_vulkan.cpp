// Vulkan GPU backend: Azahar's RasterizerVulkan behind the shared PICA front
// half, with our own presenter.
//
// The presenter is adapted from Azahar's RendererVulkan
// (src/video_core/renderer_vulkan/renderer_vulkan.cpp, GPL-2.0-or-later,
// Citra Emulator Project / Azahar Emulator Project).  It keeps the screen
// texture preparation and the present pipeline, and drops what the port
// doesn't use (stereo modes, cursor, secondary windows, Qt screenshots); the
// window layout is ours, because the single-screen presentation decides it.
#include "albw_gpu_pica.h"

#include "common/file_util.h"
#include "common/hash.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/frontend/emu_window.h"
#include "video_core/custom_textures/custom_tex_manager.h"
#include "video_core/renderer_base.h"
// renderer_vulkan.h brings in vk_present_window.h and
// vk_descriptor_update_queue.h, which have no include guards.
#include "video_core/renderer_vulkan/renderer_vulkan.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_rasterizer.h"
#include "video_core/renderer_vulkan/vk_render_manager.h"
#include "video_core/renderer_vulkan/vk_resource_pool.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"
#include "video_core/renderer_vulkan/vk_stream_buffer.h"


#include <vk_mem_alloc.h>

#include <imgui.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

Core::System& AlbwFakeSystem();  // azahar_core_shim.cpp

namespace albw_gpu {
namespace {

using namespace Vulkan;

struct ScreenRectVertex {
    float X, Y, U, V;
};

constexpr u32 kVertexBufferSize = sizeof(ScreenRectVertex) * 8192;

// The port's compositor: each quad is a 3DS screen (or a crop of it) or a
// solid colour, optionally shaped by a soft-edged ellipse or rounded
// rectangle mask.
struct ComposeConstants {
    float Viewport[4];  // w, h, 1/w, 1/h
    float Quad[4];      // x, y, w, h in window pixels (mask frame)
    float Color[4];     // solid colour (premultiplied by nothing)
    float Params[4];    // opacity, radius, softness, enhance
    int32_t IParams[4]; // screen (-1 solid), mask, colour filter, flags (1 FXAA, 2 adjusted, 4 filter only)
    float Adjust[4];    // brightness, contrast, saturation, gamma
    float UvRect[4];    // FXAA: the screen's part of its texture (u0, v0, u1, v1), samples kept inside
};
static_assert(sizeof(ComposeConstants) == 112);

constexpr std::string_view kComposeVert = R"(#version 450 core
layout(location = 0) in vec2 in_pos;
layout(location = 1) in vec2 in_uv;
layout(location = 0) out vec2 v_uv;
layout(push_constant, std140) uniform Compose {
    vec4 viewport; vec4 quad; vec4 color; vec4 params; ivec4 iparams; vec4 adjust; vec4 uvrect;
} pc;
void main() {
    v_uv = in_uv;
    gl_Position = vec4(in_pos * pc.viewport.zw * 2.0 - 1.0, 0.0, 1.0);
}
)";

constexpr std::string_view kComposeFrag = R"(#version 450 core
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 out_color;
layout(set = 0, binding = 0) uniform sampler2D screens[4];  // top, top right, bottom, UI atlas
layout(push_constant, std140) uniform Compose {
    vec4 viewport; vec4 quad; vec4 color; vec4 params; ivec4 iparams; vec4 adjust; vec4 uvrect;
} pc;
// FXAA (the simple form of Timothy Lottes' algorithm), in the screen
// texture's own texels.
vec3 fxaa(sampler2D s, vec2 uv) {
    vec2 px = 1.0 / vec2(textureSize(s, 0));
    // Only where a window pixel covers about a texel or more: on a picture
    // enlarged several times its texel steps turn into streaks.
    vec2 texelsPerPixel = fwidth(uv) / px;
    if (max(texelsPerPixel.x, texelsPerPixel.y) < 0.7) return textureLod(s, uv, 0.0).rgb;
    // Samples stay inside the screen's part of the texture.
    vec2 lo = pc.uvrect.xy + 0.5 * px, hi = pc.uvrect.zw - 0.5 * px;
    #define TAP(o) textureLod(s, clamp(uv + (o), lo, hi), 0.0).rgb
    vec3 nw = TAP(vec2(-1.0, -1.0) * px), ne = TAP(vec2(1.0, -1.0) * px);
    vec3 sw = TAP(vec2(-1.0, 1.0) * px), se = TAP(vec2(1.0, 1.0) * px);
    vec3 m = TAP(vec2(0.0));
    const vec3 k = vec3(0.299, 0.587, 0.114);
    float lnw = dot(nw, k), lne = dot(ne, k), lsw = dot(sw, k), lse = dot(se, k), lm = dot(m, k);
    float lmin = min(lm, min(min(lnw, lne), min(lsw, lse))), lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));
    vec2 dir = vec2(-((lnw + lne) - (lsw + lse)), (lnw + lsw) - (lne + lse));
    float reduce = max((lnw + lne + lsw + lse) * 0.25 * (1.0 / 8.0), 1.0 / 128.0);
    float rcp = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);
    dir = clamp(dir * rcp, vec2(-8.0), vec2(8.0)) * px;
    vec3 a = 0.5 * (TAP(dir * (1.0 / 3.0 - 0.5)) + TAP(dir * (2.0 / 3.0 - 0.5)));
    vec3 b = a * 0.5 + 0.25 * (TAP(dir * -0.5) + TAP(dir * 0.5));
    #undef TAP
    float lb = dot(b, k);
    return (lb < lmin || lb > lmax) ? a : b;
}
// Colour-vision filters: the colours a weak cone type confuses (simulated in
// LMS space) have the lost difference moved into channels that eye sees.
vec3 daltonize(vec3 rgb, int kind) {
    mat3 toLms = mat3(17.8824, 3.45565, 0.0299566, 43.5161, 27.1554, 0.184309, 4.11935, 3.86714, 1.46709);
    mat3 toRgb = mat3(0.0809444479, -0.0102485335, -0.000365296938, -0.130504409, 0.0540193266, -0.00412161469,
                      0.116721066, -0.113614708, 0.693511405);
    vec3 lms = toLms * rgb;
    if (kind == 1) lms.x = 2.02344 * lms.y - 2.52581 * lms.z;
    else if (kind == 2) lms.y = 0.494207 * lms.x + 1.24827 * lms.z;
    else lms.z = -0.395913 * lms.x + 0.801109 * lms.y;
    vec3 err = rgb - toRgb * lms;
    // Red-green: the lost red difference into green and blue; blue-yellow:
    // the lost blue difference into red and green.
    vec3 shift = kind == 3 ? vec3(err.r + 0.7 * err.b, err.g + 0.7 * err.b, 0.0)
                           : vec3(0.0, 0.7 * err.r + err.g, 0.7 * err.r + err.b);
    return clamp(rgb + shift, 0.0, 1.0);
}
vec3 adjust(vec3 rgb) {
    rgb = pow(max(rgb, 0.0), vec3(1.0 / pc.adjust.w));
    rgb = (rgb - 0.5) * pc.adjust.y + 0.5 + pc.adjust.x;
    rgb = mix(vec3(dot(rgb, vec3(0.299, 0.587, 0.114))), rgb, pc.adjust.z);
    rgb = clamp(rgb, 0.0, 1.0);
    if (pc.iparams.z > 0) rgb = daltonize(rgb, pc.iparams.z);
    return rgb;
}
float shape() {
    vec2 halfSize = pc.quad.zw * 0.5;
    vec2 c = gl_FragCoord.xy - pc.quad.xy - halfSize;
    float soft = max(pc.params.z, 0.001);
    if (pc.iparams.y == 1) {
        // ellipse: distance in pixels along the smaller axis
        float r = min(halfSize.x, halfSize.y);
        float d = (length(c / halfSize) - 1.0) * r;
        return 1.0 - smoothstep(-soft, 0.0, d);
    }
    if (pc.iparams.y == 2) {
        float r = min(pc.params.y, min(halfSize.x, halfSize.y));
        vec2 q = abs(c) - (halfSize - vec2(r));
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
        return 1.0 - smoothstep(-soft, 0.0, d);
    }
    return 1.0;
}
void main() {
    vec4 c;
    if (pc.iparams.x < 0) {
        c = pc.color;
    } else if (pc.iparams.x == 3) {
        // The atlas is premultiplied (clean edges when filtered); the blend
        // takes straight alpha.
        vec4 t = texture(screens[3], v_uv);
        c = vec4(t.a > 0.0 ? t.rgb / t.a : vec3(0.0), t.a) * pc.color;
        // The port's HUD art: the colour-vision filter only (brightness and
        // the like would leave it unlike the frames and shadows around it).
        if ((pc.iparams.w & 4) != 0 && pc.iparams.z > 0) c.rgb = daltonize(c.rgb, pc.iparams.z);
    } else {
        vec3 rgb;
        bool smooth_ = (pc.iparams.w & 1) != 0;
        if (pc.iparams.x == 0) rgb = smooth_ ? fxaa(screens[0], v_uv) : texture(screens[0], v_uv).rgb;
        else if (pc.iparams.x == 1) rgb = smooth_ ? fxaa(screens[1], v_uv) : texture(screens[1], v_uv).rgb;
        else rgb = smooth_ ? fxaa(screens[2], v_uv) : texture(screens[2], v_uv).rgb;
        float k = pc.params.w;
        if (k > 0.0) {
            rgb = mix(rgb, rgb * rgb * (3.0 - 2.0 * rgb), 0.45 * k);           // contrast (S-curve)
            float luma = dot(rgb, vec3(0.299, 0.587, 0.114));
            rgb = max(mix(vec3(luma), rgb, 1.0 + 0.3 * k), 0.0);              // colour
            vec2 p = (gl_FragCoord.xy - pc.quad.xy) / pc.quad.zw - 0.5;
            rgb *= 1.0 - 0.45 * k * smoothstep(0.15, 0.75, dot(p, p) * 2.0);  // vignette
        }
        if ((pc.iparams.w & 2) != 0) rgb = adjust(rgb);
        c = vec4(rgb, 1.0);
    }
    out_color = vec4(c.rgb, c.a * shape() * pc.params.x);
}
)";


constexpr std::array<vk::DescriptorSetLayoutBinding, 1> kPresentBindings = {{
    {0, vk::DescriptorType::eCombinedImageSampler, 4, vk::ShaderStageFlagBits::eFragment},
}};

Core::System& FakeSystem() { return AlbwFakeSystem(); }

Frontend::WindowSystemType ToWindowSystem(WindowHandle::Kind kind) {
    switch (kind) {
    case WindowHandle::Kind::X11: return Frontend::WindowSystemType::X11;
    case WindowHandle::Kind::Wayland: return Frontend::WindowSystemType::Wayland;
    case WindowHandle::Kind::Win32: return Frontend::WindowSystemType::Windows;
    case WindowHandle::Kind::Cocoa: return Frontend::WindowSystemType::MacOS;
    }
    return Frontend::WindowSystemType::Headless;
}

// The window as Azahar's Vulkan code sees it.
class Window final : public Frontend::EmuWindow {
public:
    explicit Window(const WindowHandle& handle) {
        window_info.type = ToWindowSystem(handle.kind);
        window_info.display_connection = handle.display;
        window_info.render_surface = handle.surface;
        Resize(handle.width, handle.height);
    }
    void Resize(u32 width, u32 height) {
        Layout::FramebufferLayout layout{};
        layout.width = width;
        layout.height = height;
        NotifyFramebufferLayoutChanged(layout);
    }
    void PollEvents() override {}
};

// RasterizerVulkan needs a RendererBase for the resolution scale only.
class RendererStub final : public VideoCore::RendererBase {
public:
    RendererStub(Frontend::EmuWindow& window) : RendererBase(FakeSystem(), window, nullptr) {}
    VideoCore::RasterizerInterface* Rasterizer() override { return mRasterizer; }
    void SwapBuffers() override {}
    void TryPresent(int, bool) override {}
    VideoCore::RasterizerInterface* mRasterizer = nullptr;
};

void ApplySettings(const VulkanOptions& options) {
    auto& v = Settings::values;
    v.graphics_api.SetValue(Settings::GraphicsAPI::Vulkan);
    v.resolution_factor.SetValue(options.ResolutionScale);
    v.use_vsync.SetValue(options.Vsync);
    // "Unthrottled" makes Azahar's swapchain prefer mailbox when vsync is on:
    // tear-free, and presenting never waits for the display.
    v.frame_limit.SetValue(0);
    v.async_presentation.SetValue(false);
    // Synchronous: with async compilation, draws whose pipeline is still
    // compiling are skipped, and the render target's previous contents (the
    // touch screen, rendered first into the same buffer) show through.
    v.async_shader_compilation.SetValue(options.AsyncShaders);
    // Shaders and pipelines are kept in shaders/ next to the program, so an
    // effect compiles once, the first time it's ever seen (Azahar's disk
    // shader cache plus the driver's pipeline cache).
    v.use_disk_shader_cache.SetValue(!options.UserDir.empty());
    // Texture packs (Azahar's custom textures), decoded on worker threads.
    if (!options.UserDir.empty()) FileUtil::SetUserPath(options.UserDir);
    v.custom_textures.SetValue(options.CustomTextures && !options.UserDir.empty());
    v.dump_textures.SetValue(options.DumpTextures && !options.UserDir.empty());
    v.async_custom_loading.SetValue(true);
    v.preload_textures.SetValue(false);
    v.physical_device.SetValue(options.PhysicalDevice);
    v.renderer_debug.SetValue(options.Validation);
    v.use_hw_shader.SetValue(!std::getenv("ALBW_NO_HW_SHADER"));  // env: debugging
    v.shaders_accurate_mul.SetValue(true);
    v.texture_filter.SetValue(static_cast<Settings::TextureFilter>(std::clamp(options.TextureFilter, 0, 5)));
}

constexpr u64 kTitleId = 0x00040000000EC300ULL;

class VulkanGpu final : public PicaGpu {
public:
    VulkanGpu(Oot3dNativeGame::NativeA32Memory& memory, const GpuConfig& config, const WindowHandle& handle,
              const VulkanOptions& options)
        : PicaGpu(memory, config),
          mOptions(options),
          mWindow((ApplySettings(options), handle)),
          mRenderer(mWindow),
          mInstance(mWindow, options.PhysicalDevice),
          mScheduler(mInstance),
          mRenderManager(mInstance, mScheduler),
          mPresentWindow(mWindow, mInstance, mScheduler, false),
          mVertexBuffer(mInstance, mScheduler, vk::BufferUsageFlagBits::eVertexBuffer, kVertexBufferSize),
          mUpdateQueue(mInstance),
          mCustomTextures(FakeSystem()),
          mRasterizer(MemorySystem(), Pica(), mCustomTextures, mRenderer, mWindow, mInstance, mScheduler,
                      mRenderManager, mUpdateQueue, mPresentWindow.ImageCount()),
          mPresentHeap(mInstance, mScheduler.GetMasterSemaphore(), kPresentBindings, 32) {
        mRenderer.mRasterizer = &mRasterizer;
        // Selects the shader cache for this title (no disk cache yet).
        mRasterizer.SwitchDiskResources(kTitleId);
        // Texture packs: the manager has no kernel process to ask for the title.
        mCustomTextures.SetProgramId(kTitleId);
        if (Settings::values.dump_textures.GetValue()) mCustomTextures.PrepareDumping(kTitleId);
        if (Settings::values.custom_textures.GetValue()) mCustomTextures.FindCustomTextures();
        BindRasterizer(&mRasterizer);
        CompileShaders();
        BuildPipelines();
        std::fprintf(stderr, "[gpu] Vulkan: %s (driver %s), %ux internal resolution\n",
                     std::string(mInstance.GetModelName()).c_str(), mInstance.GetDriverVersionName().c_str(),
                     options.ResolutionScale);
    }

    ~VulkanGpu() override {
        const vk::Device device = mInstance.GetDevice();
        mScheduler.Finish();
        mPresentWindow.WaitPresent();
        device.waitIdle();
        if (mOverlay) ImGui_ImplVulkan_Shutdown();
        device.destroyShaderModule(mVertexShader);
        device.destroyShaderModule(mFragmentShader);
        device.destroyPipeline(mPipeline);
        for (auto& sampler : mSamplers) device.destroySampler(sampler);
        for (auto& t : mThumbs) {
            if (t.buffer) vmaDestroyBuffer(mInstance.GetAllocator(), t.buffer, t.bufferAllocation);
            if (t.frame.image) {
                vmaDestroyImage(mInstance.GetAllocator(), t.frame.image, t.frame.allocation);
                device.destroyFramebuffer(t.frame.framebuffer);
                device.destroyImageView(t.frame.image_view);
            }
        }
        DestroyUiAtlas();
        for (auto& info : mScreens) {
            if (info.texture.image_view) device.destroyImageView(info.texture.image_view);
            if (info.texture.image) vmaDestroyImage(mInstance.GetAllocator(), info.texture.image, info.texture.allocation);
        }
    }

    void SetLayout(const ScreenLayout& layout) override { mLayout = layout; }

    void AddReplacementTexture(const std::vector<uint8_t>& guestBytes, uint32_t guestWidth, uint32_t guestHeight,
                               uint32_t width, uint32_t height, std::vector<uint8_t> rgba) override {
        const u64 hash = Common::ComputeHash64<Common::HashAlgo64::CityHash>(guestBytes.data(), guestBytes.size());
        mCustomTextures.AddMemoryTexture(hash, guestWidth, guestHeight, width, height, std::move(rgba));
    }

    void SetLiveOptions(const LiveOptions& o) override {
        auto& v = Settings::values;
        // The rasterizer cache notices these at the end of the next frame and
        // rebuilds its textures (RasterizerCache::TickFrame); the swapchain
        // follows vsync on the next present.
        v.resolution_factor.SetValue(std::clamp<u32>(o.ResolutionScale, 1, 10));
        v.texture_filter.SetValue(static_cast<Settings::TextureFilter>(std::clamp(o.TextureFilter, 0, 5)));
        v.custom_textures.SetValue(o.CustomTextures && !mOptions.UserDir.empty());
        v.use_vsync.SetValue(o.Vsync);
        mOptions.LinearFilter = o.LinearFilter;
    }

    bool InitOverlay() override {
        if (mOverlay) return true;
        if (!ImGui::GetCurrentContext()) return false;
        // Vulkan entry points through the dispatcher Azahar loaded.
        const bool loaded = ImGui_ImplVulkan_LoadFunctions(
            [](const char* name, void* instance) -> PFN_vkVoidFunction {
                return VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr(static_cast<VkInstance>(instance), name);
            },
            static_cast<VkInstance>(mInstance.GetInstance()));
        if (!loaded) return false;
        ImGui_ImplVulkan_InitInfo info{};
        info.Instance = mInstance.GetInstance();
        info.PhysicalDevice = mInstance.GetPhysicalDevice();
        info.Device = mInstance.GetDevice();
        info.QueueFamily = mInstance.GetGraphicsQueueFamilyIndex();
        info.Queue = mInstance.GetGraphicsQueue();
        info.RenderPass = mPresentWindow.Renderpass();
        info.MinImageCount = std::max<u32>(2, mPresentWindow.ImageCount());
        info.ImageCount = info.MinImageCount + 1;  // the frame buffers ImGui keeps in flight
        info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
        info.DescriptorPoolSize = 8;  // the font texture
        // Vertex buffers big enough that they're never reallocated while a
        // frame in flight still reads them.
        info.MinAllocationSize = 1024 * 1024;
        if (!ImGui_ImplVulkan_Init(&info)) return false;
        // The font texture is uploaded with a submit of its own: do it now,
        // with the scheduler idle, rather than on the first frame.
        mScheduler.Finish();
        {
            std::scoped_lock lock{mScheduler.submit_mutex};
            ImGui_ImplVulkan_CreateFontsTexture();
        }
        mOverlay = true;
        return true;
    }

    void Redraw() override { Present(); }

    bool SetUiAtlas(uint32_t width, uint32_t height, const std::vector<uint32_t>& rgba) override {
        if (width == 0 || height == 0 || rgba.size() != size_t(width) * height) return false;
        const vk::Device device = mInstance.GetDevice();
        mScheduler.Finish();  // the old atlas may still be drawn by a frame in flight
        DestroyUiAtlas();
        const vk::ImageCreateInfo imageInfo = {
            .imageType = vk::ImageType::e2D,
            .format = vk::Format::eR8G8B8A8Unorm,
            .extent = {width, height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = vk::SampleCountFlagBits::e1,
            .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst,
        };
        const VmaAllocationCreateInfo imageAlloc = {.flags = VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT,
                                                    .usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
        VkImage image{};
        VkImageCreateInfo rawImage = static_cast<VkImageCreateInfo>(imageInfo);
        if (vmaCreateImage(mInstance.GetAllocator(), &rawImage, &imageAlloc, &image, &mUiAtlas.allocation, nullptr) !=
            VK_SUCCESS) {
            std::fprintf(stderr, "[gpu] no memory for the UI atlas (%ux%u)\n", width, height);
            return false;
        }
        mUiAtlas.image = vk::Image{image};
        mUiAtlas.view = device.createImageView({
            .image = mUiAtlas.image,
            .viewType = vk::ImageViewType::e2D,
            .format = vk::Format::eR8G8B8A8Unorm,
            .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
        });
        // Through a staging buffer, premultiplied.
        const vk::BufferCreateInfo bufferInfo = {.size = vk::DeviceSize(rgba.size()) * 4,
                                                 .usage = vk::BufferUsageFlagBits::eTransferSrc};
        const VmaAllocationCreateInfo bufferAlloc = {
            .flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
            .usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
        };
        VkBuffer rawBuffer{};
        VmaAllocation bufferAllocation{};
        VmaAllocationInfo bufferMapped{};
        VkBufferCreateInfo rawBufferInfo = static_cast<VkBufferCreateInfo>(bufferInfo);
        if (vmaCreateBuffer(mInstance.GetAllocator(), &rawBufferInfo, &bufferAlloc, &rawBuffer, &bufferAllocation,
                            &bufferMapped) != VK_SUCCESS) {
            DestroyUiAtlas();
            return false;
        }
        auto* out = static_cast<uint32_t*>(bufferMapped.pMappedData);
        for (size_t i = 0; i < rgba.size(); ++i) {
            const uint32_t c = rgba[i], a = c >> 24;
            auto mul = [a](uint32_t v) { return (v * a + 127) / 255; };
            out[i] = mul(c & 0xFF) | mul((c >> 8) & 0xFF) << 8 | mul((c >> 16) & 0xFF) << 16 | a << 24;
        }
        vmaFlushAllocation(mInstance.GetAllocator(), bufferAllocation, 0, VK_WHOLE_SIZE);
        mRenderManager.EndRendering();
        mScheduler.Record([image = mUiAtlas.image, buffer = vk::Buffer{rawBuffer}, width, height](vk::CommandBuffer cmdbuf) {
            const vk::ImageSubresourceRange range = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};
            const vk::ImageMemoryBarrier toCopy = {
                .srcAccessMask = {},
                .dstAccessMask = vk::AccessFlagBits::eTransferWrite,
                .oldLayout = vk::ImageLayout::eUndefined,
                .newLayout = vk::ImageLayout::eTransferDstOptimal,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = range,
            };
            cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eTopOfPipe, vk::PipelineStageFlagBits::eTransfer, {}, {},
                                   {}, toCopy);
            const vk::BufferImageCopy copy = {
                .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                .imageExtent = {width, height, 1},
            };
            cmdbuf.copyBufferToImage(buffer, image, vk::ImageLayout::eTransferDstOptimal, copy);
            const vk::ImageMemoryBarrier toRead = {
                .srcAccessMask = vk::AccessFlagBits::eTransferWrite,
                .dstAccessMask = vk::AccessFlagBits::eShaderRead,
                .oldLayout = vk::ImageLayout::eTransferDstOptimal,
                .newLayout = vk::ImageLayout::eGeneral,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = range,
            };
            cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eFragmentShader, {},
                                   {}, {}, toRead);
        });
        mScheduler.Finish();
        vmaDestroyBuffer(mInstance.GetAllocator(), rawBuffer, bufferAllocation);
        return true;
    }

    void Resize(uint32_t width, uint32_t height) override {
        mWindow.Resize(width, height);
        mPresentWindow.NotifySurfaceChanged();
    }

    bool ReadScreen(int screen, Screen* out) override {
        PrepareScreens();
        const u32 width = screen == 0 ? 400 : 320, height = 240;
        Frame frame{};
        mPresentWindow.RecreateFrame(&frame, width, height);
        ScreenLayout layout{};
        layout.Width = width;
        layout.Height = height;
        (screen == 0 ? layout.Top : layout.Bottom) = {0, 0, float(width), float(height), 1.f};
        Draw(&frame, layout, /*linear=*/false);  // 1:1 readback, comparable with the software renderer
        const bool ok = Download(frame, out);
        const vk::Device device = mInstance.GetDevice();
        vmaDestroyImage(mInstance.GetAllocator(), frame.image, frame.allocation);
        device.destroyFramebuffer(frame.framebuffer);
        device.destroyImageView(frame.image_view);
        return ok;
    }

    bool ReadBottomThumbnail(Screen* out) override {
        if (mThumb.Rgba.empty()) return false;
        *out = mThumb;
        return true;
    }

    bool ReadWindow(Screen* out) override {
        PrepareScreens();
        const auto& fl = mWindow.GetFramebufferLayout();
        Frame frame{};
        mPresentWindow.RecreateFrame(&frame, fl.width, fl.height);
        ScreenLayout layout = mLayout;
        layout.Width = fl.width;
        layout.Height = fl.height;
        Draw(&frame, layout, mOptions.LinearFilter, /*overlay=*/true);
        const bool ok = Download(frame, out);
        const vk::Device device = mInstance.GetDevice();
        vmaDestroyImage(mInstance.GetAllocator(), frame.image, frame.allocation);
        device.destroyFramebuffer(frame.framebuffer);
        device.destroyImageView(frame.image_view);
        return ok;
    }

protected:
    void Present() override {
        PrepareScreens();
        Frame* frame = mPresentWindow.GetRenderFrame();
        const auto& fl = mWindow.GetFramebufferLayout();
        if (fl.width != frame->width || fl.height != frame->height) {
            mPresentWindow.WaitPresent();
            mScheduler.Finish();
            mPresentWindow.RecreateFrame(frame, fl.width, fl.height);
        }
        CaptureThumbnail();
        ScreenLayout layout = mLayout;
        layout.Width = fl.width;
        layout.Height = fl.height;
        Draw(frame, layout, mOptions.LinearFilter, /*overlay=*/true);
        mScheduler.Flush(frame->render_ready);
        // The overlay's draw data is read on the scheduler's worker thread;
        // the frontend starts the next ImGui frame once Present returns.
        if (mOverlayDrawn) mScheduler.WaitWorker();
        mPresentWindow.Present(frame);
        mRasterizer.TickFrame();
    }

private:
    void DestroyUiAtlas() {
        if (mUiAtlas.view) mInstance.GetDevice().destroyImageView(mUiAtlas.view);
        if (mUiAtlas.image) vmaDestroyImage(mInstance.GetAllocator(), mUiAtlas.image, mUiAtlas.allocation);
        mUiAtlas = {};
    }

    // ---- Screen textures (RendererVulkan::PrepareRendertarget) ----
    void PrepareScreens() {
        const auto& framebuffers = Pica().regs.framebuffer_config;
        const auto& lcd = Pica().regs_lcd;
        for (u32 i = 0; i < 3; i++) {
            const u32 fbId = i == 2 ? 1 : 0;
            const auto& framebuffer = framebuffers[fbId];
            auto& texture = mScreens[i].texture;
            if (texture.width != framebuffer.width || texture.height != framebuffer.height ||
                texture.format != framebuffer.color_format) {
                ConfigureTexture(texture, framebuffer);
            }
            const auto fill = fbId == 0 ? lcd.color_fill_top : lcd.color_fill_bottom;
            if (fill.is_enabled || ForceBlack()) {
                mScreens[i].image_view = texture.image_view;
                mScreens[i].texcoords = {0.f, 0.f, 1.f, 1.f};
                FillScreen(ForceBlack() ? Common::Vec3<u8>{0, 0, 0} : fill.AsVector(), texture);
                continue;
            }
            const bool right = i == 1 && framebuffer.address_right1 != 0 && framebuffer.address_right2 != 0;
            const PAddr address = framebuffer.active_fb == 0
                                      ? (right ? framebuffer.address_right1 : framebuffer.address_left1)
                                      : (right ? framebuffer.address_right2 : framebuffer.address_left2);
            const u32 bpp = Pica::BytesPerPixel(framebuffer.color_format);
            if (bpp == 0 || address == 0 ||
                !mRasterizer.AccelerateDisplay(framebuffer, address, framebuffer.stride / bpp, mScreens[i])) {
                mScreens[i].image_view = texture.image_view;
                mScreens[i].texcoords = {0.f, 0.f, 1.f, 1.f};
            }
        }
    }

    void ConfigureTexture(TextureInfo& texture, const Pica::FramebufferConfig& framebuffer) {
        const vk::Device device = mInstance.GetDevice();
        if (texture.image_view) device.destroyImageView(texture.image_view);
        if (texture.image) vmaDestroyImage(mInstance.GetAllocator(), texture.image, texture.allocation);
        const auto pixelFormat = VideoCore::PixelFormatFromGPUPixelFormat(framebuffer.color_format);
        const vk::Format format = mInstance.GetTraits(pixelFormat).native;
        const vk::ImageCreateInfo imageInfo = {
            .imageType = vk::ImageType::e2D,
            .format = format,
            .extent = {std::max<u32>(framebuffer.width, 1), std::max<u32>(framebuffer.height, 1), 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = vk::SampleCountFlagBits::e1,
            .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst,
        };
        const VmaAllocationCreateInfo allocInfo = {
            .flags = VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT,
            .usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
        };
        VkImage image{};
        VkImageCreateInfo rawInfo = static_cast<VkImageCreateInfo>(imageInfo);
        if (vmaCreateImage(mInstance.GetAllocator(), &rawInfo, &allocInfo, &image, &texture.allocation, nullptr) !=
            VK_SUCCESS) {
            std::fprintf(stderr, "[gpu] failed to allocate a screen texture\n");
            std::abort();
        }
        texture.image = vk::Image{image};
        texture.image_view = device.createImageView({
            .image = texture.image,
            .viewType = vk::ImageViewType::e2D,
            .format = format,
            .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
        });
        texture.width = framebuffer.width;
        texture.height = framebuffer.height;
        texture.format = framebuffer.color_format;
        // Start in the layout the present pass samples from.
        mRenderManager.EndRendering();
        mScheduler.Record([image = texture.image](vk::CommandBuffer cmdbuf) {
            const vk::ImageMemoryBarrier barrier = {
                .srcAccessMask = {},
                .dstAccessMask = vk::AccessFlagBits::eShaderRead,
                .oldLayout = vk::ImageLayout::eUndefined,
                .newLayout = vk::ImageLayout::eGeneral,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
            };
            cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eTopOfPipe, vk::PipelineStageFlagBits::eFragmentShader,
                                   {}, {}, {}, barrier);
        });
    }

    void FillScreen(Common::Vec3<u8> color, const TextureInfo& texture) {
        if (!texture.image) return;
        const vk::ClearColorValue clear = {.float32 = std::array{color.r() / 255.0f, color.g() / 255.0f,
                                                                   color.b() / 255.0f, 1.0f}};
        mRenderManager.EndRendering();
        mScheduler.Record([image = texture.image, clear](vk::CommandBuffer cmdbuf) {
            const vk::ImageSubresourceRange range = {vk::ImageAspectFlagBits::eColor, 0, VK_REMAINING_MIP_LEVELS, 0,
                                                     VK_REMAINING_ARRAY_LAYERS};
            const vk::ImageMemoryBarrier pre = {
                .srcAccessMask = vk::AccessFlagBits::eShaderRead | vk::AccessFlagBits::eTransferRead,
                .dstAccessMask = vk::AccessFlagBits::eTransferWrite,
                .oldLayout = vk::ImageLayout::eGeneral,
                .newLayout = vk::ImageLayout::eTransferDstOptimal,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = range,
            };
            const vk::ImageMemoryBarrier post = {
                .srcAccessMask = vk::AccessFlagBits::eTransferWrite,
                .dstAccessMask = vk::AccessFlagBits::eShaderRead | vk::AccessFlagBits::eTransferRead,
                .oldLayout = vk::ImageLayout::eTransferDstOptimal,
                .newLayout = vk::ImageLayout::eGeneral,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = range,
            };
            cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eFragmentShader, vk::PipelineStageFlagBits::eTransfer,
                                   vk::DependencyFlagBits::eByRegion, {}, {}, pre);
            cmdbuf.clearColorImage(image, vk::ImageLayout::eTransferDstOptimal, clear, range);
            cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eFragmentShader,
                                   vk::DependencyFlagBits::eByRegion, {}, {}, post);
        });
    }

    // ---- Present pipeline (RendererVulkan::CompileShaders/BuildPipelines) ----
    void CompileShaders() {
        const vk::Device device = mInstance.GetDevice();
        mVertexShader = Compile(kComposeVert, vk::ShaderStageFlagBits::eVertex, device);
        mFragmentShader = Compile(kComposeFrag, vk::ShaderStageFlagBits::eFragment, device);
        if (!mVertexShader || !mFragmentShader) {
            std::fprintf(stderr, "[gpu] compositor shaders failed to compile\n");
            std::abort();
        }
        for (size_t i = 0; i < mSamplers.size(); i++) {
            const vk::Filter filter = i == 0 ? vk::Filter::eLinear : vk::Filter::eNearest;
            mSamplers[i] = device.createSampler({
                .magFilter = filter,
                .minFilter = filter,
                .mipmapMode = i == 0 ? vk::SamplerMipmapMode::eLinear : vk::SamplerMipmapMode::eNearest,
                .addressModeU = vk::SamplerAddressMode::eClampToEdge,
                .addressModeV = vk::SamplerAddressMode::eClampToEdge,
                .maxAnisotropy = 1.0f,
                .compareOp = vk::CompareOp::eAlways,
                .borderColor = vk::BorderColor::eIntOpaqueBlack,
            });
        }
    }

    void BuildPipelines() {
        const vk::PushConstantRange pushRange = {
            .stageFlags = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
            .offset = 0,
            .size = sizeof(ComposeConstants),
        };
        const auto setLayout = mPresentHeap.Layout();
        mPipelineLayout = mInstance.GetDevice().createPipelineLayoutUnique({
            .setLayoutCount = 1,
            .pSetLayouts = &setLayout,
            .pushConstantRangeCount = 1,
            .pPushConstantRanges = &pushRange,
        });
        const vk::VertexInputBindingDescription binding = {0, sizeof(ScreenRectVertex), vk::VertexInputRate::eVertex};
        const std::array attributes = {
            vk::VertexInputAttributeDescription{0, 0, vk::Format::eR32G32Sfloat, offsetof(ScreenRectVertex, X)},
            vk::VertexInputAttributeDescription{1, 0, vk::Format::eR32G32Sfloat, offsetof(ScreenRectVertex, U)},
        };
        const vk::PipelineVertexInputStateCreateInfo vertexInput = {
            .vertexBindingDescriptionCount = 1,
            .pVertexBindingDescriptions = &binding,
            .vertexAttributeDescriptionCount = static_cast<u32>(attributes.size()),
            .pVertexAttributeDescriptions = attributes.data(),
        };
        const vk::PipelineInputAssemblyStateCreateInfo inputAssembly = {.topology =
                                                                             vk::PrimitiveTopology::eTriangleStrip};
        const vk::PipelineRasterizationStateCreateInfo raster = {
            .cullMode = vk::CullModeFlagBits::eNone, .frontFace = vk::FrontFace::eClockwise, .lineWidth = 1.0f};
        const vk::PipelineMultisampleStateCreateInfo multisample = {.rasterizationSamples =
                                                                        vk::SampleCountFlagBits::e1};
        const vk::PipelineColorBlendAttachmentState blend = {
            .blendEnable = true,
            .srcColorBlendFactor = vk::BlendFactor::eSrcAlpha,
            .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .colorBlendOp = vk::BlendOp::eAdd,
            .srcAlphaBlendFactor = vk::BlendFactor::eOne,
            .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .alphaBlendOp = vk::BlendOp::eAdd,
            .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                              vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
        };
        const vk::PipelineColorBlendStateCreateInfo colorBlend = {.attachmentCount = 1, .pAttachments = &blend};
        const vk::Viewport viewport{0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f};
        const vk::Rect2D scissor{{0, 0}, {1, 1}};
        const vk::PipelineViewportStateCreateInfo viewportState = {
            .viewportCount = 1, .pViewports = &viewport, .scissorCount = 1, .pScissors = &scissor};
        const std::array dynamicStates = {vk::DynamicState::eViewport, vk::DynamicState::eScissor};
        const vk::PipelineDynamicStateCreateInfo dynamic = {
            .dynamicStateCount = static_cast<u32>(dynamicStates.size()), .pDynamicStates = dynamicStates.data()};
        const vk::PipelineDepthStencilStateCreateInfo depth = {.depthCompareOp = vk::CompareOp::eAlways};
        const std::array stages = {
            vk::PipelineShaderStageCreateInfo{
                .stage = vk::ShaderStageFlagBits::eVertex, .module = mVertexShader, .pName = "main"},
            vk::PipelineShaderStageCreateInfo{
                .stage = vk::ShaderStageFlagBits::eFragment, .module = mFragmentShader, .pName = "main"},
        };
        const vk::GraphicsPipelineCreateInfo info = {
            .stageCount = static_cast<u32>(stages.size()),
            .pStages = stages.data(),
            .pVertexInputState = &vertexInput,
            .pInputAssemblyState = &inputAssembly,
            .pViewportState = &viewportState,
            .pRasterizationState = &raster,
            .pMultisampleState = &multisample,
            .pDepthStencilState = &depth,
            .pColorBlendState = &colorBlend,
            .pDynamicState = &dynamic,
            .layout = *mPipelineLayout,
            .renderPass = mPresentWindow.Renderpass(),
        };
        const auto [result, pipeline] = mInstance.GetDevice().createGraphicsPipeline({}, info);
        if (result != vk::Result::eSuccess) {
            std::fprintf(stderr, "[gpu] unable to build the present pipeline\n");
            std::abort();
        }
        mPipeline = pipeline;
    }

    // ---- Drawing ----
    void Draw(Frame* frame, const ScreenLayout& layout, bool linear, bool overlay = false) {
        const auto sampler = mSamplers[linear ? 0 : 1];
        const auto set = mPresentHeap.Commit();
        for (u32 i = 0; i < mScreens.size(); i++) mUpdateQueue.AddImageSampler(set, 0, i, mScreens[i].image_view, sampler);
        // The UI atlas, always filtered (its art is scaled); until there is
        // one, any valid image fills the slot.
        mUpdateQueue.AddImageSampler(set, 0, 3, mUiAtlas.view ? mUiAtlas.view : mScreens[0].image_view, mSamplers[0]);
        mRenderManager.EndRendering();
        const vk::ClearColorValue clear{.float32 = std::array{0.0f, 0.0f, 0.0f, 1.0f}};
        mScheduler.Record([this, frame, set, clear, w = layout.Width, h = layout.Height,
                           renderpass = mPresentWindow.Renderpass()](vk::CommandBuffer cmdbuf) {
            cmdbuf.setViewport(0, vk::Viewport{0.0f, 0.0f, float(w), float(h), 0.0f, 1.0f});
            cmdbuf.setScissor(0, vk::Rect2D{{0, 0}, {w, h}});
            const vk::ClearValue clearValue{.color = clear};
            cmdbuf.beginRenderPass(
                {
                    .renderPass = renderpass,
                    .framebuffer = frame->framebuffer,
                    .renderArea = vk::Rect2D{{0, 0}, {frame->width, frame->height}},
                    .clearValueCount = 1,
                    .pClearValues = &clearValue,
                },
                vk::SubpassContents::eInline);
            cmdbuf.bindPipeline(vk::PipelineBindPoint::eGraphics, mPipeline);
            cmdbuf.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *mPipelineLayout, 0, set, {});
        });
        mViewport = {float(layout.Width), float(layout.Height), 1.0f / layout.Width, 1.0f / layout.Height};
        mPicture = layout.Picture;
        if (layout.Top.W > 0) DrawQuad(0, layout.Top, 0, layout.Enhance, /*fxaa=*/true);
        if (layout.Bottom.W > 0) DrawQuad(2, layout.Bottom, 0);
        for (const auto& quad : layout.Extra)
            if (quad.Rect.W > 0) {
                if (quad.Screen == kUiAtlas && !mUiAtlas.view) continue;
                DrawQuad(quad.Screen < 0 ? -1 : quad.Screen == 0 ? 0 : quad.Screen == kUiAtlas ? 3 : 2, quad.Rect,
                         quad.Color);
            }
        // The menu, over everything (same render pass and framebuffer size).
        mOverlayDrawn = false;
        if (overlay && mOverlay) {
            ImDrawData* data = ImGui::GetDrawData();
            // Only a frame built for this framebuffer size (not one from
            // before a resize).
            if (data && data->Valid && data->CmdListsCount > 0 &&
                std::lround(data->DisplaySize.x * data->FramebufferScale.x) == long(layout.Width) &&
                std::lround(data->DisplaySize.y * data->FramebufferScale.y) == long(layout.Height)) {
                mOverlayDrawn = true;
                mScheduler.Record([data](vk::CommandBuffer cmdbuf) { ImGui_ImplVulkan_RenderDrawData(data, cmdbuf); });
            }
        }
        mScheduler.Record([](vk::CommandBuffer cmdbuf) { cmdbuf.endRenderPass(); });
    }

    // One quad: screen texture `id` (0 top, 2 bottom) in landscape
    // orientation, a solid colour (id -1), or a piece of the UI atlas (id 3).
    void DrawQuad(int id, const ScreenRect& r, uint32_t color, float enhance = 0, bool fxaa = false) {
        float u0 = 0, u1 = 0, v0 = 0, v1 = 0;
        if (id == 3) {
            // The atlas is landscape already: x along u, y along v.
            const std::array<ScreenRectVertex, 4> quad = {{
                {r.X, r.Y, r.SrcX0, r.SrcY0},
                {r.X + r.W, r.Y, r.SrcX1, r.SrcY0},
                {r.X, r.Y + r.H, r.SrcX0, r.SrcY1},
                {r.X + r.W, r.Y + r.H, r.SrcX1, r.SrcY1},
            }};
            DrawVertices(id, r, color, enhance, quad, false);
            return;
        }
        if (id >= 0) {
            const auto& t = mScreens[id].texcoords;
            // Landscape x runs along the texture's v (left..right), landscape y
            // along its u (bottom..top): the LCDs are portrait.
            v0 = t.left + (t.right - t.left) * r.SrcX0, v1 = t.left + (t.right - t.left) * r.SrcX1;
            u0 = t.bottom + (t.top - t.bottom) * r.SrcY0, u1 = t.bottom + (t.top - t.bottom) * r.SrcY1;
        }
        const std::array<ScreenRectVertex, 4> vertices = {{
            {r.X, r.Y, u0, v0},
            {r.X + r.W, r.Y, u0, v1},
            {r.X, r.Y + r.H, u1, v0},
            {r.X + r.W, r.Y + r.H, u1, v1},
        }};
        DrawVertices(id, r, color, enhance, vertices, fxaa);
    }

    void DrawVertices(int id, const ScreenRect& r, uint32_t color, float enhance,
                      const std::array<ScreenRectVertex, 4>& vertices, bool fxaa) {
        const u64 size = sizeof(vertices);
        auto [data, offset, invalidate] = mVertexBuffer.Map(size, 16);
        std::memcpy(data, vertices.data(), size);
        mVertexBuffer.Commit(size);
        ComposeConstants pc{};
        std::memcpy(pc.Viewport, mViewport.data(), sizeof pc.Viewport);
        pc.Quad[0] = r.X, pc.Quad[1] = r.Y, pc.Quad[2] = r.W, pc.Quad[3] = r.H;
        pc.Color[0] = (color & 0xFF) / 255.0f, pc.Color[1] = ((color >> 8) & 0xFF) / 255.0f;
        pc.Color[2] = ((color >> 16) & 0xFF) / 255.0f, pc.Color[3] = ((color >> 24) & 0xFF) / 255.0f;
        pc.Params[0] = r.Opacity, pc.Params[1] = r.Radius, pc.Params[2] = r.Softness, pc.Params[3] = enhance;
        pc.IParams[0] = id < 0 ? -1 : id;
        pc.IParams[1] = static_cast<int32_t>(r.Shape);
        if (id >= 0) {
            const bool adjusted = !mPicture.Neutral();
            pc.IParams[2] = std::clamp(mPicture.ColorFilter, 0, 3);
            if (id == 3) {
                pc.IParams[3] = pc.IParams[2] > 0 ? 4 : 0;
            } else {
                pc.IParams[3] = (mPicture.Fxaa && fxaa ? 1 : 0) | (adjusted ? 2 : 0);
                const auto& t = mScreens[id].texcoords;
                pc.UvRect[0] = std::min(t.bottom, t.top), pc.UvRect[1] = std::min(t.left, t.right);
                pc.UvRect[2] = std::max(t.bottom, t.top), pc.UvRect[3] = std::max(t.left, t.right);
            }
            pc.Adjust[0] = std::clamp(mPicture.Brightness, -0.5f, 0.5f);
            pc.Adjust[1] = std::clamp(mPicture.Contrast, 0.5f, 1.5f);
            pc.Adjust[2] = std::clamp(mPicture.Saturation, 0.0f, 2.0f);
            pc.Adjust[3] = std::clamp(mPicture.Gamma, 0.5f, 2.0f);
        }
        mScheduler.Record([this, offset = offset, pc](vk::CommandBuffer cmdbuf) {
            cmdbuf.pushConstants(*mPipelineLayout,
                                 vk::ShaderStageFlagBits::eFragment | vk::ShaderStageFlagBits::eVertex, 0,
                                 sizeof(pc), &pc);
            cmdbuf.bindVertexBuffers(0, mVertexBuffer.Handle(), {0});
            cmdbuf.draw(4, 1, static_cast<u32>(offset) / sizeof(ScreenRectVertex), 0);
        });
    }

    // ---- Bottom-screen thumbnail (ReadBottomThumbnail) ----
    // Each presented frame also draws the bottom screen small and copies it to
    // a host-visible buffer; a few frames later, once the GPU is done with it,
    // it becomes mThumb.  Three in flight, so it never waits.
    static constexpr u32 kThumbW = 160, kThumbH = 120;
    struct Thumb {
        Frame frame{};
        VkBuffer buffer{};
        VmaAllocation bufferAllocation{};
        const uint8_t* mapped = nullptr;
        u64 tick = 0;
        bool pending = false;
    };

    void CaptureThumbnail() {
        const bool bgra = mPresentWindow.GetSurfaceFormat() != vk::Format::eR8G8B8A8Unorm;
        for (auto& t : mThumbs) {
            if (!t.pending || !mScheduler.IsFree(t.tick)) continue;
            t.pending = false;
            if (t.tick <= mThumbTick) continue;
            mThumbTick = t.tick;
            mThumb.Width = kThumbW;
            mThumb.Height = kThumbH;
            mThumb.Rgba.resize(size_t(kThumbW) * kThumbH);
            for (size_t i = 0; i < mThumb.Rgba.size(); ++i) {
                const uint8_t* p = t.mapped + i * 4;
                const uint8_t r = bgra ? p[2] : p[0], b = bgra ? p[0] : p[2];
                mThumb.Rgba[i] = r | (p[1] << 8) | (b << 16) | 0xFF000000U;
            }
        }
        auto& t = mThumbs[mThumbNext];
        if (t.pending) return;  // the GPU is three frames behind; skip one
        if (!t.frame.image) {
            mPresentWindow.RecreateFrame(&t.frame, kThumbW, kThumbH);
            const VkBufferCreateInfo bufferInfo = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                                   .size = kThumbW * kThumbH * 4,
                                                   .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
            const VmaAllocationCreateInfo allocCreate = {
                .flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT,
                .usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
            };
            VmaAllocationInfo allocInfo{};
            if (vmaCreateBuffer(mInstance.GetAllocator(), &bufferInfo, &allocCreate, &t.buffer, &t.bufferAllocation,
                                &allocInfo) != VK_SUCCESS) {
                t.buffer = VK_NULL_HANDLE;
                return;
            }
            t.mapped = static_cast<const uint8_t*>(allocInfo.pMappedData);
        }
        if (!t.buffer) return;
        ScreenLayout layout{};
        layout.Width = kThumbW;
        layout.Height = kThumbH;
        layout.Bottom = {0, 0, float(kThumbW), float(kThumbH), 1.f};
        Draw(&t.frame, layout, /*linear=*/true);
        mScheduler.Record([image = t.frame.image, buffer = vk::Buffer{t.buffer}](vk::CommandBuffer cmdbuf) {
            const vk::ImageMemoryBarrier barrier = {
                .srcAccessMask = vk::AccessFlagBits::eColorAttachmentWrite,
                .dstAccessMask = vk::AccessFlagBits::eTransferRead,
                .oldLayout = vk::ImageLayout::eTransferSrcOptimal,
                .newLayout = vk::ImageLayout::eTransferSrcOptimal,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
            };
            cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eColorAttachmentOutput,
                                   vk::PipelineStageFlagBits::eTransfer, vk::DependencyFlagBits::eByRegion, {}, {},
                                   barrier);
            const vk::BufferImageCopy copy = {
                .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                .imageExtent = {kThumbW, kThumbH, 1},
            };
            cmdbuf.copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, buffer, copy);
            const vk::BufferMemoryBarrier toHost = {
                .srcAccessMask = vk::AccessFlagBits::eTransferWrite,
                .dstAccessMask = vk::AccessFlagBits::eHostRead,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .buffer = buffer,
                .offset = 0,
                .size = VK_WHOLE_SIZE,
            };
            cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eHost, {}, {},
                                   toHost, {});
        });
        t.tick = mScheduler.CurrentTick();
        t.pending = true;
        mThumbNext = (mThumbNext + 1) % mThumbs.size();
    }

    // Copies a rendered frame to `out` (RendererVulkan::RenderScreenshotWithStagingCopy).
    bool Download(const Frame& frame, Screen* out) {
        const u32 width = frame.width, height = frame.height;
        const vk::BufferCreateInfo bufferInfo = {.size = width * height * 4,
                                                 .usage = vk::BufferUsageFlagBits::eTransferDst};
        const VmaAllocationCreateInfo allocCreate = {
            .flags = VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT |
                     VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT,
            .usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
        };
        VkBuffer rawBuffer{};
        VmaAllocation allocation{};
        VmaAllocationInfo allocInfo{};
        VkBufferCreateInfo rawInfo = static_cast<VkBufferCreateInfo>(bufferInfo);
        if (vmaCreateBuffer(mInstance.GetAllocator(), &rawInfo, &allocCreate, &rawBuffer, &allocation, &allocInfo) !=
            VK_SUCCESS)
            return false;
        const vk::Buffer buffer{rawBuffer};
        mScheduler.Record([width, height, image = frame.image, buffer](vk::CommandBuffer cmdbuf) {
            const vk::ImageMemoryBarrier barrier = {
                .srcAccessMask = vk::AccessFlagBits::eMemoryWrite,
                .dstAccessMask = vk::AccessFlagBits::eTransferRead,
                .oldLayout = vk::ImageLayout::eTransferSrcOptimal,
                .newLayout = vk::ImageLayout::eTransferSrcOptimal,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
            };
            cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eAllCommands, vk::PipelineStageFlagBits::eTransfer,
                                   vk::DependencyFlagBits::eByRegion, {}, {}, barrier);
            const vk::BufferImageCopy copy = {
                .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                .imageExtent = {width, height, 1},
            };
            cmdbuf.copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, buffer, copy);
        });
        mScheduler.Finish();
        const bool bgra = mPresentWindow.GetSurfaceFormat() != vk::Format::eR8G8B8A8Unorm;
        const auto* pixels = static_cast<const uint8_t*>(allocInfo.pMappedData);
        out->Width = static_cast<int>(width);
        out->Height = static_cast<int>(height);
        out->Rgba.resize(size_t(width) * height);
        for (size_t i = 0; i < out->Rgba.size(); ++i) {
            const uint8_t* p = pixels + i * 4;
            const uint8_t r = bgra ? p[2] : p[0], b = bgra ? p[0] : p[2];
            out->Rgba[i] = r | (p[1] << 8) | (b << 16) | 0xFF000000U;
        }
        vmaDestroyBuffer(mInstance.GetAllocator(), buffer, allocation);
        return true;
    }

    VulkanOptions mOptions;
    Window mWindow;
    RendererStub mRenderer;
    Instance mInstance;
    Scheduler mScheduler;
    RenderManager mRenderManager;
    PresentWindow mPresentWindow;
    StreamBuffer mVertexBuffer;
    DescriptorUpdateQueue mUpdateQueue;
    VideoCore::CustomTexManager mCustomTextures;
    RasterizerVulkan mRasterizer;
    DescriptorHeap mPresentHeap;
    vk::UniquePipelineLayout mPipelineLayout;
    vk::Pipeline mPipeline;
    vk::ShaderModule mVertexShader, mFragmentShader;
    std::array<vk::Sampler, 2> mSamplers{};
    std::array<ScreenInfo, 3> mScreens{};
    struct {
        vk::Image image{};
        vk::ImageView view{};
        VmaAllocation allocation{};
    } mUiAtlas;
    std::array<float, 4> mViewport{};
    PictureSettings mPicture;  // this frame's picture settings
    ScreenLayout mLayout{};
    std::array<Thumb, 3> mThumbs{};
    size_t mThumbNext = 0;
    u64 mThumbTick = 0;
    Screen mThumb;
    bool mOverlay = false, mOverlayDrawn = false;
};

}  // namespace

std::vector<VulkanDevice> ListVulkanDevices() {
    std::vector<VulkanDevice> out;
    try {
        Vulkan::Instance probe;  // headless: only lists the devices
        for (const auto& device : probe.GetPhysicalDevices()) {
            const auto props = device.getProperties();
            out.push_back({std::string(props.deviceName.data()),
                           props.deviceType == vk::PhysicalDeviceType::eDiscreteGpu});
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[gpu] couldn't list the Vulkan devices: %s\n", e.what());
    }
    return out;
}

uint32_t PickVulkanDevice(const std::vector<VulkanDevice>& devices, const std::string& preferred) {
    if (!preferred.empty())
        for (size_t i = 0; i < devices.size(); ++i)
            if (devices[i].Name == preferred) return uint32_t(i);
#ifdef _WIN32
    // Windows lists the built-in card first on many laptops: the dedicated one.
    for (size_t i = 0; i < devices.size(); ++i)
        if (devices[i].Discrete) return uint32_t(i);
#endif
    // Linux: Mesa's device-select already puts the one the system chose
    // (DRI_PRIME and the like) first, and a dedicated card that can't show a
    // picture (some PRIME setups) mustn't be forced.
    return 0;
}

std::unique_ptr<Gpu> CreateVulkanGpu(Oot3dNativeGame::NativeA32Memory& memory, const GpuConfig& config,
                                     const WindowHandle& window, const VulkanOptions& options) {
    return std::make_unique<VulkanGpu>(memory, config, window, options);
}

}  // namespace albw_gpu

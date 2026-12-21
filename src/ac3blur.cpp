// Motion blur for Assassin's Creed III Remastered, as a ReShade add-on.
//
// The game has a motion vector texture (R16G16_FLOAT, the motion in UV units)
// and its own motion blur pass, a full-screen draw with a pixel shader that
// names "MotionBlurConsts_NG". This add-on takes that draw over:
//   1. It finds the pass by the shader's names, and on that draw reads what the
//      game's pass reads: the colour (t0), the motion vectors (t1), the depth
//      (t2) and the game's depth parameters (constant buffer b0, offset 320).
//   2. A compute shader does the blur, built like the one in the Odyssey and
//      Origins add-ons: a shutter, a length limit, near things kept sharp. The
//      result is copied into the render target the game's pass would have
//      written.
//   3. The game's draw is skipped. If anything is missing, it is not: the game's
//      own blur runs as if this add-on were not there.
// The game's own Motion Blur option has to stay on, as that is what makes the
// game draw the pass.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#define ImTextureID ImU64
#include <imgui.h>
#include <reshade.hpp>

#include <d3d11_1.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <motionblur.h> // generated from shaders/motionblur.hlsl: motionblur_cs

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_set>

using Microsoft::WRL::ComPtr;
using namespace reshade::api;

extern "C" __declspec(dllexport) const char *NAME = "Motion Blur (AC III Remastered)";
extern "C" __declspec(dllexport) const char *DESCRIPTION =
    "Takes over the game's motion blur pass, with a strength, a length limit and near things kept sharp.";

static const char *SECTION = "MotionBlur";

//----------------------------------------------------------------------------
// Settings

static const int SAMPLES = 32; // taps along each blur
// The shutter at 100% on both sliders, as a part of a frame's motion. The game
// runs at 60 frames a second, so a frame is short, and the blur needs a longer
// shutter than in Odyssey and Origins to look as long.
static const float TOP_SHUTTER = 0.8f;

struct settings
{
    std::atomic<bool> enabled{true};
    std::atomic<float> strength{1.0f}; // 0..1, share of the top setting
    std::atomic<float> scale{1.0f};    // 0..1, share of the top setting; multiplies the strength
    std::atomic<int> limit{2};         // longest blur: 1, 2 or 3 % of the screen height
    std::atomic<float> near_start{5.0f}; // things nearer than this are kept sharp
    std::atomic<bool> debug{false};    // show the motion instead of the image
};
static settings g_settings;

static void load_settings()
{
    int enabled = 1, strength = 100, scale = 100, limit = 2, near_start = 5, debug = 0;
    reshade::get_config_value(nullptr, SECTION, "Enabled", enabled);
    reshade::get_config_value(nullptr, SECTION, "BlurAmount", strength);
    reshade::get_config_value(nullptr, SECTION, "BlurScale", scale);
    reshade::get_config_value(nullptr, SECTION, "BlurLength", limit);
    reshade::get_config_value(nullptr, SECTION, "KeepNearSharp", near_start);
    reshade::get_config_value(nullptr, SECTION, "Debug", debug);
    g_settings.enabled = enabled != 0;
    g_settings.strength = float(std::clamp(strength, 0, 100)) / 100.0f;
    g_settings.scale = float(std::clamp(scale, 10, 100)) / 100.0f;
    g_settings.limit = std::clamp(limit, 1, 3);
    g_settings.near_start = float(std::clamp(near_start, 0, 20));
    g_settings.debug = debug != 0;
}

//----------------------------------------------------------------------------
// Log, next to the add-on. Small on purpose.

static FILE *g_log = nullptr;
static std::mutex g_log_mutex;
static int g_log_lines = 0;

static void mb_log(const char *fmt, ...)
{
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (!g_log || g_log_lines >= 300)
        return;
    ++g_log_lines;
    char text[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    fprintf(g_log, "%s\n", text);
    fflush(g_log);
}

static void open_log(HMODULE module)
{
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return;
    std::wstring p(path, n);
    const size_t dot = p.find_last_of(L'.');
    if (dot != std::wstring::npos)
        p.resize(dot);
    p += L".log";
    g_log = _wfopen(p.c_str(), L"w");
}

//----------------------------------------------------------------------------
// The game's motion blur pixel shaders, found when the game creates them.

static std::unordered_set<void *> g_blur_ps;
static std::shared_mutex g_blur_mutex;
static unsigned g_blur_found = 0;

static bool is_blur_ps(void *ps)
{
    std::shared_lock<std::shared_mutex> lock(g_blur_mutex);
    return g_blur_ps.count(ps) != 0;
}

static bool contains(const void *data, size_t size, const char *needle)
{
    const size_t n = strlen(needle);
    if (size < n)
        return false;
    const char *p = static_cast<const char *>(data);
    return std::search(p, p + size, needle, needle + n) != p + size;
}

static void on_init_pipeline(device *dev, pipeline_layout, uint32_t count, const pipeline_subobject *subobjects,
                             pipeline pipe)
{
    if (dev->get_api() != device_api::d3d11 || pipe.handle == 0)
        return;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (subobjects[i].type != pipeline_subobject_type::pixel_shader || subobjects[i].count == 0)
            continue;
        const shader_desc *desc = static_cast<const shader_desc *>(subobjects[i].data);
        if (!desc || !desc->code || desc->code_size == 0 ||
            !contains(desc->code, desc->code_size, "MotionBlurConsts_NG") ||
            !contains(desc->code, desc->code_size, "MotionVector"))
            continue;
        {
            std::unique_lock<std::shared_mutex> lock(g_blur_mutex);
            g_blur_ps.insert(reinterpret_cast<void *>(pipe.handle));
            ++g_blur_found;
        }
        mb_log("motion blur pixel shader %p, %zu bytes", reinterpret_cast<void *>(pipe.handle), desc->code_size);
    }
}

static void on_destroy_pipeline(device *, pipeline pipe)
{
    std::unique_lock<std::shared_mutex> lock(g_blur_mutex);
    g_blur_ps.erase(reinterpret_cast<void *>(pipe.handle));
}

//----------------------------------------------------------------------------
// Direct3D 11 objects

static std::mutex g_state_mutex; // the add-on's own state

static ComPtr<ID3D11Device> g_dev;
static ComPtr<ID3D11ComputeShader> g_cs;
static ComPtr<ID3D11Buffer> g_cb;
static ComPtr<ID3D11SamplerState> g_sampler;
static ComPtr<ID3D11Buffer> g_depth_copy; // 16 bytes, a copy of the game's depth parameters
static ComPtr<ID3D11Texture2D> g_dst;
static ComPtr<ID3D11UnorderedAccessView> g_dst_uav;
static UINT g_width = 0, g_height = 0;
static DXGI_FORMAT g_tex_format = DXGI_FORMAT_UNKNOWN, g_view_format = DXGI_FORMAT_UNKNOWN;
static bool g_unsupported = false;

struct statistics
{
    unsigned blur_draws = 0, replaced = 0, left_to_game = 0;
};
static statistics g_stats;
static unsigned g_frame = 0;
static unsigned g_reasons_logged = 0;

static DXGI_FORMAT strip_srgb(DXGI_FORMAT f)
{
    switch (f)
    {
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8X8_UNORM;
    default: return f;
    }
}

// A typed format for a view of a texture the game may have made typeless.
static DXGI_FORMAT typed_format(DXGI_FORMAT f)
{
    switch (f)
    {
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    default: return f;
    }
}

static void release_resources()
{
    g_dst_uav.Reset();
    g_dst.Reset();
    g_cs.Reset();
    g_cb.Reset();
    g_sampler.Reset();
    g_depth_copy.Reset();
    g_dev.Reset();
    g_width = g_height = 0;
    g_tex_format = g_view_format = DXGI_FORMAT_UNKNOWN;
    g_unsupported = false;
}

static bool ensure_resources(ID3D11Device *dev, const D3D11_TEXTURE2D_DESC &desc, DXGI_FORMAT view_format)
{
    if (g_unsupported)
        return false;
    // Only a change of device drops what was made; the first call notes the device.
    if (g_dev.Get() != dev)
    {
        if (g_dev)
            release_resources();
        g_dev = dev;
    }

    if (!g_cs)
    {
        if (FAILED(dev->CreateComputeShader(motionblur_cs, sizeof(motionblur_cs), nullptr, g_cs.GetAddressOf())))
        {
            mb_log("could not create the compute shader");
            g_unsupported = true;
            return false;
        }
        D3D11_BUFFER_DESC bd = {};
        bd.ByteWidth = 32;
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        D3D11_BUFFER_DESC cd = {};
        cd.ByteWidth = 16;
        cd.Usage = D3D11_USAGE_DEFAULT;
        cd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(dev->CreateBuffer(&bd, nullptr, g_cb.GetAddressOf())) ||
            FAILED(dev->CreateBuffer(&cd, nullptr, g_depth_copy.GetAddressOf())) ||
            FAILED(dev->CreateSamplerState(&sd, g_sampler.GetAddressOf())))
        {
            mb_log("could not create the constant buffers or sampler");
            g_unsupported = true;
            return false;
        }
    }

    if (g_dst && g_width == desc.Width && g_height == desc.Height && g_tex_format == desc.Format &&
        g_view_format == view_format)
        return true;

    g_dst_uav.Reset();
    g_dst.Reset();

    if (desc.ArraySize != 1 || desc.MipLevels != 1 || desc.SampleDesc.Count != 1)
    {
        mb_log("the frame texture is an array, has mips or is multisampled (%u/%u/%u), not supported", desc.ArraySize,
               desc.MipLevels, desc.SampleDesc.Count);
        g_unsupported = true;
        return false;
    }

    D3D11_FEATURE_DATA_FORMAT_SUPPORT2 fs2 = {};
    fs2.InFormat = view_format;
    if (FAILED(dev->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &fs2, sizeof(fs2))) ||
        !(fs2.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_UAV_TYPED_STORE))
    {
        mb_log("format %u cannot be written by a compute shader on this GPU", unsigned(view_format));
        g_unsupported = true;
        return false;
    }

    D3D11_TEXTURE2D_DESC ud = desc;
    ud.Usage = D3D11_USAGE_DEFAULT;
    ud.CPUAccessFlags = 0;
    ud.MiscFlags = 0;
    ud.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
    uav.Format = view_format;
    uav.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
    if (FAILED(dev->CreateTexture2D(&ud, nullptr, g_dst.GetAddressOf())) ||
        FAILED(dev->CreateUnorderedAccessView(g_dst.Get(), &uav, g_dst_uav.GetAddressOf())))
    {
        mb_log("could not create the working texture (%ux%u, format %u)", desc.Width, desc.Height,
               unsigned(desc.Format));
        g_dst_uav.Reset();
        g_dst.Reset();
        g_unsupported = true;
        return false;
    }

    g_width = desc.Width;
    g_height = desc.Height;
    g_tex_format = desc.Format;
    g_view_format = view_format;
    mb_log("working texture ready: %ux%u, texture format %u, view format %u", g_width, g_height,
           unsigned(g_tex_format), unsigned(g_view_format));
    return true;
}

//----------------------------------------------------------------------------
// The game's blur draw, taken over

// Says why the game's own blur was left to run, the first few times.
static bool give_back(const char *reason)
{
    ++g_stats.left_to_game;
    if (g_reasons_logged < 6)
    {
        ++g_reasons_logged;
        mb_log("the game's own blur runs: %s", reason);
    }
    return false;
}

// Copies 16 bytes of a constant buffer bound to the pixel stage, at a byte
// offset, into dst. The copy is recorded in the command stream at this draw.
static bool copy_constants(ID3D11DeviceContext *ctx, ID3D11DeviceContext1 *ctx1, UINT slot, UINT offset,
                           ID3D11Buffer *dst)
{
    ComPtr<ID3D11Buffer> buf;
    UINT first = 0, num = 0;
    ctx1->PSGetConstantBuffers1(slot, 1, buf.GetAddressOf(), &first, &num);
    if (!buf)
        return false;
    D3D11_BUFFER_DESC bd = {};
    buf->GetDesc(&bd);
    const UINT start = first * 16 + offset;
    if (start + 16 > bd.ByteWidth)
        return false;
    D3D11_BOX box = {start, 0, 0, start + 16, 1, 1};
    ctx->CopySubresourceRegion(dst, 0, 0, 0, 0, buf.Get(), 0, &box);
    return true;
}

// Returns true when the game's draw should be skipped.
static bool replace_blur(ID3D11DeviceContext *ctx)
{
    ++g_stats.blur_draws;

    ComPtr<ID3D11RenderTargetView> rtv;
    ctx->OMGetRenderTargets(1, rtv.GetAddressOf(), nullptr);
    if (!rtv)
        return give_back("no render target");
    ComPtr<ID3D11Resource> res;
    rtv->GetResource(res.GetAddressOf());
    ComPtr<ID3D11Texture2D> tex;
    if (!res || FAILED(res.As(&tex)))
        return give_back("the render target is not a 2D texture");
    D3D11_RENDER_TARGET_VIEW_DESC rd = {};
    rtv->GetDesc(&rd);
    D3D11_TEXTURE2D_DESC td = {};
    tex->GetDesc(&td);
    const DXGI_FORMAT view_format = typed_format(rd.Format != DXGI_FORMAT_UNKNOWN ? rd.Format : td.Format);
    // An sRGB target would have to be encoded by hand.
    if (view_format != strip_srgb(view_format))
        return give_back("the render target is sRGB");

    ID3D11ShaderResourceView *raw[3] = {};
    ctx->PSGetShaderResources(0, 3, raw);
    ComPtr<ID3D11ShaderResourceView> color, motion, depth;
    color.Attach(raw[0]);
    motion.Attach(raw[1]);
    depth.Attach(raw[2]);
    if (!color || !motion || !depth)
        return give_back("the colour, motion or depth texture is not bound where expected");

    ComPtr<ID3D11Device> dev;
    ctx->GetDevice(dev.GetAddressOf());
    if (!ensure_resources(dev.Get(), td, view_format) || !g_cs)
        return give_back("the working resources could not be made");

    ComPtr<ID3D11DeviceContext1> ctx1;
    if (FAILED(ctx->QueryInterface(IID_PPV_ARGS(ctx1.GetAddressOf()))))
        return give_back("no ID3D11DeviceContext1");
    if (!copy_constants(ctx, ctx1.Get(), 0, 320, g_depth_copy.Get()))
        return give_back("the depth parameters (constant buffer 0) are not where expected");

    const int limit = g_settings.limit;
    const float shutter = g_settings.strength * g_settings.scale * TOP_SHUTTER;
    const float constants[8] = {shutter,
                                float(limit) / 100.0f,
                                float(SAMPLES),
                                float(g_frame % 64),
                                g_settings.near_start,
                                g_settings.debug ? 1.0f : 0.0f,
                                0.0f,
                                0.0f};
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(ctx->Map(g_cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        return give_back("could not update the constant buffer");
    memcpy(mapped.pData, constants, sizeof(constants));
    ctx->Unmap(g_cb.Get(), 0);

    // Save what the compute stage has bound; the game's own state must come back
    // untouched.
    ComPtr<ID3D11ComputeShader> old_cs;
    ctx->CSGetShader(old_cs.GetAddressOf(), nullptr, nullptr);
    ID3D11ShaderResourceView *old_srv[3] = {};
    ctx->CSGetShaderResources(0, 3, old_srv);
    ID3D11UnorderedAccessView *old_uav = nullptr;
    ctx->CSGetUnorderedAccessViews(0, 1, &old_uav);
    ID3D11Buffer *old_cb[2] = {};
    ctx->CSGetConstantBuffers(0, 2, old_cb);
    ID3D11SamplerState *old_smp = nullptr;
    ctx->CSGetSamplers(0, 1, &old_smp);

    ID3D11ShaderResourceView *srvs[3] = {color.Get(), motion.Get(), depth.Get()};
    ID3D11UnorderedAccessView *uav = g_dst_uav.Get();
    ID3D11Buffer *cbs[2] = {g_cb.Get(), g_depth_copy.Get()};
    ID3D11SamplerState *smp = g_sampler.Get();
    const UINT keep = 0xFFFFFFFF;
    ctx->CSSetShader(g_cs.Get(), nullptr, 0);
    ctx->CSSetShaderResources(0, 3, srvs);
    ctx->CSSetUnorderedAccessViews(0, 1, &uav, &keep);
    ctx->CSSetConstantBuffers(0, 2, cbs);
    ctx->CSSetSamplers(0, 1, &smp);
    ctx->Dispatch((td.Width + 7) / 8, (td.Height + 7) / 8, 1);

    ctx->CSSetShader(old_cs.Get(), nullptr, 0);
    ctx->CSSetShaderResources(0, 3, old_srv);
    ctx->CSSetUnorderedAccessViews(0, 1, &old_uav, &keep);
    ctx->CSSetConstantBuffers(0, 2, old_cb);
    ctx->CSSetSamplers(0, 1, &old_smp);
    for (ID3D11ShaderResourceView *s : old_srv)
        if (s)
            s->Release();
    if (old_uav)
        old_uav->Release();
    for (ID3D11Buffer *b : old_cb)
        if (b)
            b->Release();
    if (old_smp)
        old_smp->Release();

    // The result goes where the game's pass would have written it.
    ctx->CopyResource(tex.Get(), g_dst.Get());

    if (++g_stats.replaced == 1)
        mb_log("first blur ran: %ux%u, format %u, shutter %d%%", td.Width, td.Height, unsigned(view_format),
               int(std::lround(shutter * 100.0f)));
    return true;
}

//----------------------------------------------------------------------------
// Events

static bool process(command_list *cmd)
{
    if (!g_settings.enabled || cmd->get_device()->get_api() != device_api::d3d11)
        return false;
    ID3D11DeviceContext *ctx = reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native());
    if (!ctx)
        return false;

    ComPtr<ID3D11PixelShader> ps;
    ctx->PSGetShader(ps.GetAddressOf(), nullptr, nullptr);
    if (!ps || !is_blur_ps(ps.Get()))
        return false;

    std::lock_guard<std::mutex> lock(g_state_mutex);
    return replace_blur(ctx);
}

static bool on_draw(command_list *cmd, uint32_t, uint32_t, uint32_t, uint32_t)
{
    return process(cmd);
}

static bool on_draw_indexed(command_list *cmd, uint32_t, uint32_t, uint32_t, int32_t, uint32_t)
{
    return process(cmd);
}

static void on_init_device(device *dev)
{
    if (dev->get_api() == device_api::d3d11)
        mb_log("Direct3D 11 device %p created", reinterpret_cast<void *>(dev->get_native()));
}

static void on_destroy_device(device *dev)
{
    // Other Direct3D 11 devices may come and go. Only our own resources, made on
    // one device, go with it.
    std::lock_guard<std::mutex> lock(g_state_mutex);
    if (dev->get_api() == device_api::d3d11 && g_dev && reinterpret_cast<void *>(dev->get_native()) == g_dev.Get())
    {
        mb_log("the device our resources were made on was destroyed");
        release_resources();
    }
}

static void on_init_effect_runtime(effect_runtime *)
{
    load_settings();
    mb_log("settings: %s, motion blur %d%%, scale %d%%, longest blur %d%%, keep sharp nearer than %d, debug %d",
           g_settings.enabled ? "on" : "off", int(std::lround(g_settings.strength * 100.0f)),
           int(std::lround(g_settings.scale * 100.0f)), g_settings.limit.load(),
           int(std::lround(g_settings.near_start)), g_settings.debug ? 1 : 0);
}

static void on_present(effect_runtime *)
{
    std::lock_guard<std::mutex> lock(g_state_mutex);
    ++g_frame;
    if (g_frame == 300 || g_frame == 1800 || g_frame % 7200 == 0)
        mb_log("frame %u: %u motion blur shaders known; the game's blur drawn %u times, taken over %u, left to the "
               "game %u",
               g_frame, g_blur_found, g_stats.blur_draws, g_stats.replaced, g_stats.left_to_game);
}

//----------------------------------------------------------------------------
// The overlay window

static void draw_window(effect_runtime *)
{
    bool enabled = g_settings.enabled;
    if (ImGui::Checkbox("Enabled", &enabled))
    {
        g_settings.enabled = enabled;
        reshade::set_config_value(nullptr, SECTION, "Enabled", enabled ? 1 : 0);
    }

    int blur = int(std::lround(g_settings.strength * 100.0f));
    if (ImGui::SliderInt("Motion blur intensity", &blur, 0, 100, "%d%%"))
    {
        g_settings.strength = float(blur) / 100.0f;
        reshade::set_config_value(nullptr, SECTION, "BlurAmount", blur);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Blurs along the game's motion vectors, camera and objects. 0 switches it off. "
                          "The game's own Motion Blur option has to stay on, as that is what makes it draw the pass.");

    int scale = int(std::lround(g_settings.scale * 100.0f));
    if (ImGui::SliderInt("Overall scale", &scale, 10, 100, "%d%%"))
    {
        g_settings.scale = float(scale) / 100.0f;
        reshade::set_config_value(nullptr, SECTION, "BlurScale", scale);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Multiplies the Motion blur slider.");

    int limit = std::clamp(g_settings.limit.load(), 1, 3);
    if (ImGui::SliderInt("Maximum blur length", &limit, 1, 3, "%d%%"))
    {
        g_settings.limit = limit;
        reshade::set_config_value(nullptr, SECTION, "BlurLength", limit);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The longest streak a fast camera turn can make, as a share of the screen height. "
                          "Higher settings smear more.");

    int near_start = int(std::lround(g_settings.near_start));
    if (ImGui::SliderInt("Keep near things sharp", &near_start, 0, 20))
    {
        g_settings.near_start = float(near_start);
        reshade::set_config_value(nullptr, SECTION, "KeepNearSharp", near_start);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Things nearer than this stay sharp, and do not lend their colour to the blur of others. "
                          "The game uses 5, which keeps your character sharp. 0 blurs everything.");

    bool debug = g_settings.debug;
    if (ImGui::Checkbox("Show motion vectors (debug)", &debug))
    {
        g_settings.debug = debug;
        reshade::set_config_value(nullptr, SECTION, "Debug", debug ? 1 : 0);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Replaces the image with the game's motion vectors: red where things move sideways, "
                          "green where they move up or down.");

    ImGui::TextDisabled("game's blur drawn %u times, taken over %u", g_stats.blur_draws, g_stats.replaced);
}

//----------------------------------------------------------------------------

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    switch (reason)
    {
    case DLL_PROCESS_ATTACH:
        if (!reshade::register_addon(module))
            return FALSE;
        open_log(module);
        mb_log("Motion Blur (AC III Remastered) v2 loaded");
        reshade::register_event<reshade::addon_event::init_device>(on_init_device);
        reshade::register_event<reshade::addon_event::destroy_device>(on_destroy_device);
        reshade::register_event<reshade::addon_event::init_pipeline>(on_init_pipeline);
        reshade::register_event<reshade::addon_event::destroy_pipeline>(on_destroy_pipeline);
        reshade::register_event<reshade::addon_event::draw>(on_draw);
        reshade::register_event<reshade::addon_event::draw_indexed>(on_draw_indexed);
        reshade::register_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
        reshade::register_event<reshade::addon_event::reshade_present>(on_present);
        reshade::register_overlay("Vector Motion Blur", draw_window);
        break;
    case DLL_PROCESS_DETACH:
        reshade::unregister_addon(module);
        if (g_log)
            fclose(g_log);
        break;
    }
    return TRUE;
}

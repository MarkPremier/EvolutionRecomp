#include <cassert>
#include <cmath>
#include <DirectXPackedVector.h>
#include "../../../xboxrecomp_fork/src/kernel/nv2a_gpu_d3d11.cpp"
extern "C" {
void (*g_xbox_path_hook)(const char *) = nullptr;
int nv2a_pb_exec_batch_spans(float) { assert(false);return 0; }
void xbox_Nv2aAcknowledgeHandshakes(void) { assert(false); }
void xbox_CloakMarker(const char *) { assert(false); }
void xbox_FramebufferSize(uint32_t *,uint32_t *) { assert(false); }
}
static gfx::Ref<gfx::Texture> texture(UINT width, UINT height, gfx::Format format, uint32_t usage, UINT samples = 1,
                                      const gfx::SubresourceData *data = nullptr)
{
    gfx::TextureDesc d; d.width = width; d.height = height; d.format = format; d.usage = usage; d.samples = samples;
    auto t = gpu->create_texture(d, data); assert(t); return t;
}
int main()
{
    D3D_FEATURE_LEVEL level;
    assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
                                     D3D11_SDK_VERSION,&device,&level,&context)));
    gpu = gfx::d3d11::wrap(device.Get(), context.Get());
    gctx = &gpu->context();
    const gfx::Format formats[] = {gfx::Format::BGRA8, gfx::Format::R32F, gfx::Format::RG16F, gfx::Format::RGBA16F};
    gfx::Ref<gfx::Texture> valid[4], resized[4];
    gfx::Texture *resources[4];
    for (unsigned i = 0; i < 4; i++) {
        uint32_t usage = i == 3 ? gfx::Storage : gfx::Sampled;
        valid[i] = texture(64, 48, formats[i], usage);
        resized[i] = texture(86, 48, formats[i], usage);
        resources[i] = valid[i].get();
    }
    assert(dlss_inputs_match(resources[0],resources[1],resources[2],resources[3],64,48));
    for(int slot=0;slot<4;slot++) {
        auto no_bind = texture(64, 48, formats[slot], gfx::RenderTarget);
        auto tall = texture(64, 64, formats[slot], gfx::Sampled);
        auto msaa = texture(64, 48, formats[slot], gfx::RenderTarget | gfx::Sampled, 2);
        auto staged = texture(64, 48, formats[slot], gfx::Staging);
        for(gfx::Texture *bad : {resized[slot].get(), tall.get(), msaa.get(), no_bind.get(), staged.get(),
                                 valid[(slot + 1) % 4].get(), (gfx::Texture *)nullptr}) {
            resources[slot]=bad;
            assert(!dlss_inputs_match(resources[0],resources[1],resources[2],resources[3],64,48));
        }
        resources[slot]=valid[slot].get();
    }
    assert(dlss_inputs_match(resized[0].get(),resized[1].get(),resized[2].get(),resized[3].get(),86,48));
    assert(taa_pipeline());
    std::puts("PASS: DLAA rejects incompatible dimensions, sample counts, formats and resource bindings before NGX");

    /* Issue #43: DLSS's motion never reaches from outside the image. */
    using DirectX::PackedVector::XMConvertFloatToHalf;
    using DirectX::PackedVector::XMConvertHalfToFloat;
    std::vector<uint16_t> texels(64 * 48 * 2, 0);
    auto put = [&](int x, int y, float u, float v) {
        texels[(y * 64 + x) * 2] = XMConvertFloatToHalf(u); texels[(y * 64 + x) * 2 + 1] = XMConvertFloatToHalf(v);
    };
    put(10, 10, 0.01f, 0.02f);     /* inside: kept */
    put(10, 20, 0.5f, 0.0f);       /* from half a screen to the left: to the edge */
    put(60, 40, -0.25f, -0.25f);   /* from past the bottom right: to the edge */
    put(30, 30, 3.0f, 0.0f);       /* over the limit: none */
    texels[(5 * 64 + 5) * 2] = 0x7E00;   /* NaN: none */
    gfx::SubresourceData initial = {texels.data(), 64 * 4, 0};
    taa.motion = texture(64, 48, gfx::Format::RG16F, gfx::Sampled, 1, &initial);
    gfx::Texture *clean = dlss_motion(64, 48);
    assert(clean && dlss_inputs_match(valid[0].get(), valid[1].get(), clean, valid[3].get(), 64, 48));
    auto staging = texture(64, 48, gfx::Format::RG16F, gfx::Staging);
    gctx->copy(staging.get(), clean);
    gfx::Mapped mapped;
    assert(gctx->map(staging.get(), gfx::MapMode::Read, mapped));
    auto get = [&](int x, int y, int c) {
        return XMConvertHalfToFloat(((const uint16_t *)((const uint8_t *)mapped.data + y * mapped.row_pitch))[x * 2 + c]);
    };
    auto close_to = [](float a, float b) { return std::fabs(a - b) < 2e-3f; };
    assert(close_to(get(10, 10, 0), 0.01f) && close_to(get(10, 10, 1), 0.02f));
    assert(close_to(get(10, 20, 0), 10.0f / 64) && close_to(get(10, 20, 1), 0.0f));          /* then = the first pixel */
    assert(close_to(get(60, 40, 0), 60.5f / 64 - 63.5f / 64) && close_to(get(60, 40, 1), 40.5f / 48 - 47.5f / 48));
    assert(get(30, 30, 0) == 0 && get(30, 30, 1) == 0);
    assert(get(5, 5, 0) == 0 && get(5, 5, 1) == 0);
    assert(get(0, 0, 0) == 0 && get(63, 47, 1) == 0);
    gctx->unmap(staging.get());
    std::puts("PASS: DLSS motion is kept inside the image, and over-long or non-finite motion is dropped");
}

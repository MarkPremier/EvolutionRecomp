/* DLSS through the bridge's Direct3D 12 path on the real GPU (issue #43):
 * a hardware Direct3D 11 device, the renderer's four textures, and
 * dlss_bridge.dll loaded as the renderer loads it. Not part of the stability
 * suite (it needs an NVIDIA RTX GPU and NVIDIA's runtime): build it and run
 * it from a folder holding dlss_bridge.dll and nvngx_dlss.dll.
 *
 *   dlss_d3d12_live [frames] [width height]
 *
 * Feeds a moving pattern for `frames` frames (300), checks every call and that
 * the output follows the input, and reports the time per call. */
#include <windows.h>
#include <d3d11.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

typedef int (*DlssInit)(ID3D11Device *, const wchar_t *);
typedef int (*DlssEvaluate)(ID3D11DeviceContext *, ID3D11Resource *, ID3D11Resource *, ID3D11Resource *,
                            ID3D11Resource *, unsigned, unsigned, float, float, float, float, int, float);
typedef void (*DlssShutdown)(void);

static ID3D11Texture2D *texture(ID3D11Device *device, unsigned width, unsigned height, DXGI_FORMAT format, UINT bind,
                                const void *data, UINT pitch)
{
    D3D11_TEXTURE2D_DESC d = {};
    D3D11_SUBRESOURCE_DATA initial = {data, pitch, 0};
    ID3D11Texture2D *t = nullptr;
    d.Width = width; d.Height = height; d.MipLevels = d.ArraySize = 1; d.Format = format;
    d.SampleDesc.Count = 1; d.BindFlags = bind;
    if (FAILED(device->CreateTexture2D(&d, data ? &initial : nullptr, &t))) { fprintf(stderr, "texture failed\n"); exit(1); }
    return t;
}

int main(int argc, char **argv)
{
    int frames = argc > 1 ? atoi(argv[1]) : 300;
    unsigned width = argc > 3 ? (unsigned)atoi(argv[2]) : 1920, height = argc > 3 ? (unsigned)atoi(argv[3]) : 1080;
    ID3D11Device *device = nullptr;
    ID3D11DeviceContext *context = nullptr;
    D3D_FEATURE_LEVEL level;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                                 &level, &context))) { fprintf(stderr, "no D3D11 device\n"); return 1; }
    HMODULE bridge = LoadLibraryA("dlss_bridge.dll");
    if (!bridge) { fprintf(stderr, "dlss_bridge.dll not found\n"); return 1; }
    DlssInit init = (DlssInit)(void *)GetProcAddress(bridge, "dlss_bridge_init");
    DlssEvaluate evaluate = (DlssEvaluate)(void *)GetProcAddress(bridge, "dlss_bridge_evaluate");
    DlssShutdown shutdown = (DlssShutdown)(void *)GetProcAddress(bridge, "dlss_bridge_shutdown");
    if (!init || !evaluate || !shutdown || !init(device, L".")) { fprintf(stderr, "bridge init failed\n"); return 1; }

    std::vector<uint32_t> pixels((size_t)width * height);
    std::vector<float> depths((size_t)width * height, 0.5f);
    std::vector<uint32_t> motions((size_t)width * height, 0);   /* R16G16_FLOAT zero */
    ID3D11Texture2D *color = texture(device, width, height, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, nullptr, 0);
    ID3D11Texture2D *depth = texture(device, width, height, DXGI_FORMAT_R32_FLOAT,
                                     D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, depths.data(), width * 4);
    ID3D11Texture2D *motion = texture(device, width, height, DXGI_FORMAT_R16G16_FLOAT,
                                      D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, motions.data(), width * 4);
    ID3D11Texture2D *output = texture(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT,
                                      D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS,
                                      nullptr, 0);
    D3D11_TEXTURE2D_DESC sd = {};
    output->GetDesc(&sd);
    sd.BindFlags = 0; sd.Usage = D3D11_USAGE_STAGING; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D *staging = nullptr;
    device->CreateTexture2D(&sd, nullptr, &staging);

    LARGE_INTEGER frequency, start, end;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    for (int f = 0; f < frames; f++) {
        /* A bright square moving across a dark field. */
        unsigned x0 = (unsigned)(f * 7) % (width - 200), y0 = height / 3;
        for (unsigned y = 0; y < height; y++)
            for (unsigned x = 0; x < width; x++)
                pixels[(size_t)y * width + x] = (x >= x0 && x < x0 + 200 && y >= y0 && y < y0 + 200) ? 0xFFF0F0F0u : 0xFF202020u;
        context->UpdateSubresource(color, 0, nullptr, pixels.data(), width * 4, 0);
        float jitter = ((f % 8) - 3.5f) / 8.0f;
        if (!evaluate(context, color, depth, motion, output, width, height, jitter, -jitter, -(float)width,
                      -(float)height, f == 0, 16.7f)) { fprintf(stderr, "evaluate failed at frame %d\n", f); return 1; }
        HRESULT removed = device->GetDeviceRemovedReason();
        if (removed != S_OK) { fprintf(stderr, "device removed at frame %d: 0x%08X\n", f, (unsigned)removed); return 1; }
    }
    context->CopyResource(staging, output);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) { fprintf(stderr, "map failed\n"); return 1; }
    QueryPerformanceCounter(&end);
    /* The square's last place is bright in the output, a far corner dark. */
    unsigned last = (unsigned)((frames - 1) * 7) % (width - 200);
    const uint16_t *inside = (const uint16_t *)((const uint8_t *)mapped.pData + (size_t)(height / 3 + 100) * mapped.RowPitch) +
                             (size_t)(last + 100) * 4;
    const uint16_t *corner = (const uint16_t *)((const uint8_t *)mapped.pData + (size_t)(height - 10) * mapped.RowPitch) + 40;
    printf("output inside 0x%04X, corner 0x%04X (half floats)\n", inside[0], corner[0]);
    int ok = inside[0] > 0x3800 && corner[0] < 0x3400;   /* > 0.5 and < 0.25 */
    context->Unmap(staging, 0);
    printf("%d frames at %ux%u: %.2f ms a frame (with the upload), output %s\n", frames, width, height,
           (end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart / frames, ok ? "follows the input" : "WRONG");
    shutdown();
    return ok ? 0 : 1;
}

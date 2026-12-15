/* dlss_bridge.dll: NVIDIA DLSS (as DLAA, at native resolution) for the
 * Temporal AA setting's "dlaa" value.
 *
 * Kept out of turok_evolution.exe: the renderer (the toolkit's
 * nv2a_gpu_d3d11.cpp) loads this DLL only when DLSS is chosen, and carries
 * on with its own TAA when it is missing or the GPU cannot run DLSS. It
 * links NVIDIA's NGX SDK (nvsdk_ngx_d.lib) and needs NVIDIA's runtime,
 * nvngx_dlss.dll, beside the program. Neither is part of this repository:
 * the build takes them from DLSS_SDK_DIR (see CMakeLists.txt), and the DLSS
 * SDK is NVIDIA's, under NVIDIA's license.
 *
 * Inputs, all at the scene's own size (DLAA: input and output the same):
 * the scene's colour before the HUD, its depth as R32_FLOAT, motion vectors
 * (R16G16_FLOAT, scaled to pixels by the caller's MV scale), the frame's
 * sub-pixel jitter, and an output texture with unordered access.
 *
 * DLSS runs through Direct3D 12 (issue #43): DLSS's Direct3D 11 path faulted
 * the GPU at random (an MMU fault in NVIDIA's own kernels), even with the GPU
 * idle before each call. The renderer stays on Direct3D 11; this DLL makes a
 * small Direct3D 12 device on the same adapter, with four textures both
 * devices share (colour, depth, motion in; the result out) and a fence both
 * share. Each frame the renderer's inputs are copied in on its context, which
 * signals the fence; the Direct3D 12 queue waits for that, runs DLSS's
 * Direct3D 12 path and signals; the context waits for that and copies the
 * result out. RECOMP_DLSS_D3D11=1 runs DLSS on Direct3D 11 as before, and
 * so does any failure to set Direct3D 12 up.
 *
 * On the toolkit's Direct3D 12 renderer (RECOMP_RENDERER=d3d12) the renderer
 * calls dlss_bridge_init_layer instead, with its Direct3D 12 device, and
 * DLSS is recorded on the renderer's own command list: no second device, no
 * shared textures, no copies. On its Vulkan renderer (RECOMP_RENDERER=vulkan),
 * dlss_bridge_init_vulkan, and NVIDIA's Vulkan path in the renderer's own
 * command buffer the same way (DLSS_BRIDGE_VULKAN: built in when the SDK's
 * Vulkan headers and Khronos's are there). */
#include <windows.h>
#include <d3d11.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef DLSS_BRIDGE_NO_D3D12
#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#endif

#include "nvsdk_ngx_helpers_d3d.h"
#ifdef DLSS_BRIDGE_VULKAN
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "nvsdk_ngx_helpers_vk.h"
#endif

/* This application's NGX project id (a random GUID; no NVIDIA application id). */
static const char k_project_id[] = "ff9d3085-451b-4037-bc7e-69b1a7866748";

static ID3D11Device *s_device;
static NVSDK_NGX_Parameter *s_parameters;
static int s_ready;
/* 0 DLSS on Direct3D 11; 1 on this DLL's Direct3D 12 device; 2 on the
 * renderer's own Direct3D 12 device and list (s_layer). */
static int s_d3d12;

#ifndef DLSS_BRIDGE_NO_D3D12
/* The toolkit's Nv2aD3D12Access (src/kernel/d3d12/nv2a_d3d12.h): the
 * Direct3D 12 renderer's device, its list recording now, a texture's
 * resource put in a state on that list, and its bindings set again after
 * another's recording. Keep the two alike. */
typedef struct Nv2aD3D12Access {
    ID3D12Device *device;
    ID3D12CommandQueue *queue;
    void *self;
    ID3D12GraphicsCommandList *(*list)(void *self);
    ID3D12Resource *(*resource)(void *self, ID3D11Resource *resource, unsigned state);
    void (*restore)(void *self);
    void (*idle)(void *self);
} Nv2aD3D12Access;
static const Nv2aD3D12Access *s_layer;
#endif

#ifdef DLSS_BRIDGE_VULKAN
/* The toolkit's Nv2aVulkanAccess (src/kernel/vulkan/nv2a_vulkan.h), which
 * says what each does. Keep the two alike. */
typedef struct Nv2aVulkanImage {
    void *view, *image;
    int format;
    unsigned width, height;
} Nv2aVulkanImage;
typedef struct Nv2aVulkanAccess {
    void *instance, *physical, *device;
    void *get_instance_proc, *get_device_proc;
    const char *const *instance_extensions, *const *device_extensions;
    unsigned instance_extension_count, device_extension_count;
    void *self;
    int (*begin)(void *self, ID3D11Resource *const textures[4], Nv2aVulkanImage images[4]);
    void *(*list)(void *self);
    void (*end)(void *self);
    void (*idle)(void *self);
} Nv2aVulkanAccess;
static const Nv2aVulkanAccess *s_vulkan;   /* DLSS on the Vulkan renderer */
#endif

/* One DLAA feature per scene size, kept: the game switches between its 4:3
 * menus and cutscenes and its widescreen play, and making a feature takes
 * seconds -- each switch used to throw one away and make another. */
#define DLSS_FEATURES 4
static struct { NVSDK_NGX_Handle *handle; unsigned width, height; unsigned long long used; } s_features[DLSS_FEATURES];
static unsigned long long s_calls;
static int s_trace = -1;   /* RECOMP_DLSS_TRACE: each feature made, and the first calls after */

static void report(const char *what, NVSDK_NGX_Result result)
{
    fprintf(stderr, "[DLSS] %s: 0x%08X\n", what, (unsigned)result);
    fflush(stderr);
}

/* RECOMP_DLSS_NGX_LOG=1 (or 2, verbose): NVIDIA's own NGX log lines, on stderr. */
static void NVSDK_CONV ngx_log(const char *message, NVSDK_NGX_Logging_Level level, NVSDK_NGX_Feature component)
{
    (void)level;
    fprintf(stderr, "[NGX %d] %s%s", (int)component, message ? message : "",
            message && *message && message[strlen(message) - 1] == '\n' ? "" : "\n");
    fflush(stderr);
}

#ifndef DLSS_BRIDGE_NO_D3D12
/* ── Direct3D 12 ──────────────────────────────────────────────────── */

enum { SHARED_COLOR, SHARED_DEPTH, SHARED_MOTION, SHARED_OUTPUT, SHARED_COUNT };
#define D3D12_FRAMES 3
static struct {
    ID3D12Device *device;
    ID3D12CommandQueue *queue;
    ID3D12CommandAllocator *allocators[D3D12_FRAMES];
    UINT64 allocator_done[D3D12_FRAMES];   /* the fence value its last list signalled */
    unsigned next;
    ID3D12GraphicsCommandList *list;
    ID3D12Fence *fence;                    /* shared: the D3D11 side opens it */
    HANDLE event;
    UINT64 value;                          /* the fence's last value, either side's */
    ID3D11Device5 *device11;
    ID3D11Fence *fence11;
    ID3D11DeviceContext4 *context11;
    /* The shared textures, at one size and the renderer's formats. */
    unsigned width, height;
    DXGI_FORMAT formats[SHARED_COUNT];
    ID3D12Resource *textures[SHARED_COUNT];
    ID3D11Texture2D *textures11[SHARED_COUNT];
} d12;

template <typename T> static void release(T *&object)
{
    if (object) object->Release();
    object = nullptr;
}

/* Every list submitted has run. */
static void d12_wait_idle(void)
{
    if (!d12.queue || !d12.fence) return;
    if (FAILED(d12.queue->Signal(d12.fence, ++d12.value))) return;
    if (d12.fence->GetCompletedValue() < d12.value && SUCCEEDED(d12.fence->SetEventOnCompletion(d12.value, d12.event)))
        WaitForSingleObject(d12.event, 5000);
}

static void d12_release_textures(void)
{
    for (int i = 0; i < SHARED_COUNT; i++) {
        release(d12.textures11[i]);
        release(d12.textures[i]);
    }
    d12.width = d12.height = 0;
}

static void d12_destroy(void)
{
    d12_wait_idle();
    d12_release_textures();
    release(d12.context11);
    release(d12.fence11);
    release(d12.device11);
    release(d12.list);
    for (int i = 0; i < D3D12_FRAMES; i++) release(d12.allocators[i]);
    release(d12.fence);
    release(d12.queue);
    release(d12.device);
    if (d12.event) CloseHandle(d12.event);
    memset(&d12, 0, sizeof d12);
}

/* A Direct3D 12 device on the adapter of `device11`, its queue, lists and
 * the fence both devices share. */
static int d12_create(ID3D11Device *device11)
{
    IDXGIDevice *dxgi_device = nullptr;
    IDXGIAdapter *adapter = nullptr;
    IDXGIFactory4 *factory = nullptr;
    IDXGIAdapter1 *adapter12 = nullptr;
    DXGI_ADAPTER_DESC description = {};
    HANDLE shared = nullptr;
    int ok = 0;
    if (FAILED(device11->QueryInterface(IID_PPV_ARGS(&d12.device11)))) {
        fprintf(stderr, "[DLSS] Direct3D 11.4 fences unavailable (Windows 10 1703 or later)\n");
        return 0;
    }
    if (SUCCEEDED(device11->QueryInterface(IID_PPV_ARGS(&dxgi_device))) && SUCCEEDED(dxgi_device->GetAdapter(&adapter)) &&
            SUCCEEDED(adapter->GetDesc(&description)) && SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(factory->EnumAdapterByLuid(description.AdapterLuid, IID_PPV_ARGS(&adapter12))) &&
            SUCCEEDED(D3D12CreateDevice(adapter12, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d12.device)))) {
        D3D12_COMMAND_QUEUE_DESC queue = {};
        queue.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        ok = SUCCEEDED(d12.device->CreateCommandQueue(&queue, IID_PPV_ARGS(&d12.queue)));
        for (int i = 0; ok && i < D3D12_FRAMES; i++)
            ok = SUCCEEDED(d12.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&d12.allocators[i])));
        ok = ok && SUCCEEDED(d12.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, d12.allocators[0], nullptr,
                                                           IID_PPV_ARGS(&d12.list))) &&
             SUCCEEDED(d12.list->Close()) &&
             SUCCEEDED(d12.device->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&d12.fence))) &&
             SUCCEEDED(d12.device->CreateSharedHandle(d12.fence, nullptr, GENERIC_ALL, nullptr, &shared)) &&
             SUCCEEDED(d12.device11->OpenSharedFence(shared, IID_PPV_ARGS(&d12.fence11))) &&
             (d12.event = CreateEventA(nullptr, FALSE, FALSE, nullptr)) != nullptr;
    }
    if (shared) CloseHandle(shared);
    release(adapter12);
    release(factory);
    release(adapter);
    release(dxgi_device);
    if (!ok) {
        fprintf(stderr, "[DLSS] a Direct3D 12 device on the renderer's adapter could not be made\n");
        d12_destroy();
    }
    return ok;
}

/* The shared textures, at `width` x `height` in the formats of the
 * renderer's `resources` (colour, depth, motion, output). */
static int d12_textures(ID3D11Resource *const resources[SHARED_COUNT], unsigned width, unsigned height)
{
    DXGI_FORMAT formats[SHARED_COUNT];
    int i, same = d12.width == width && d12.height == height;
    for (i = 0; i < SHARED_COUNT; i++) {
        ID3D11Texture2D *texture = nullptr;
        D3D11_TEXTURE2D_DESC description = {};
        if (FAILED(resources[i]->QueryInterface(IID_PPV_ARGS(&texture)))) return 0;
        texture->GetDesc(&description);
        texture->Release();
        formats[i] = description.Format;
        same = same && d12.textures11[i] && d12.formats[i] == formats[i];
    }
    if (same) return 1;
    d12_wait_idle();
    d12_release_textures();
    for (i = 0; i < SHARED_COUNT; i++) {
        D3D12_HEAP_PROPERTIES heap = {};
        D3D12_RESOURCE_DESC description = {};
        HANDLE shared = nullptr;
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        description.Width = width;
        description.Height = height;
        description.DepthOrArraySize = 1;
        description.MipLevels = 1;
        description.Format = formats[i];
        description.SampleDesc.Count = 1;
        /* Direct3D 11 opens a Direct3D 12 texture only with render target
         * and simultaneous access too (E_INVALIDARG otherwise, any format). */
        description.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS |
                            (i == SHARED_OUTPUT ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE);
        HRESULT made = d12.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &description,
                                                           D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&d12.textures[i]));
        HRESULT handle = SUCCEEDED(made) ? d12.device->CreateSharedHandle(d12.textures[i], nullptr, GENERIC_ALL, nullptr,
                                                                          &shared) : E_FAIL;
        HRESULT opened = SUCCEEDED(handle) ? d12.device11->OpenSharedResource1(shared, IID_PPV_ARGS(&d12.textures11[i]))
                                           : E_FAIL;
        if (shared) CloseHandle(shared);
        if (FAILED(opened)) {
            fprintf(stderr, "[DLSS] shared texture %d (%ux%u, format %d) could not be made: 0x%08X 0x%08X 0x%08X\n", i,
                    width, height, (int)formats[i], (unsigned)made, (unsigned)handle, (unsigned)opened);
            d12_release_textures();
            return 0;
        }
        d12.formats[i] = formats[i];
    }
    d12.width = width;
    d12.height = height;
    return 1;
}

/* The next allocator, once the list it last recorded has run, and the list reset on it. */
static int d12_begin(void)
{
    unsigned at = d12.next;
    d12.next = (d12.next + 1) % D3D12_FRAMES;
    if (d12.fence->GetCompletedValue() < d12.allocator_done[at] &&
            SUCCEEDED(d12.fence->SetEventOnCompletion(d12.allocator_done[at], d12.event)))
        WaitForSingleObject(d12.event, 5000);
    d12.allocator_done[at] = 0;
    if (FAILED(d12.allocators[at]->Reset()) || FAILED(d12.list->Reset(d12.allocators[at], nullptr))) return -1;
    return (int)at;
}

static void d12_submit(int at)
{
    ID3D12CommandList *lists[] = {d12.list};
    d12.list->Close();
    d12.queue->ExecuteCommandLists(1, lists);
    d12.queue->Signal(d12.fence, ++d12.value);
    d12.allocator_done[at] = d12.value;
}

/* Each shared texture from COMMON, where the other device leaves it, to its
 * state for DLSS (`to_dlss`), or back. */
static void d12_barriers(int to_dlss)
{
    D3D12_RESOURCE_BARRIER barriers[SHARED_COUNT] = {};
    for (int i = 0; i < SHARED_COUNT; i++) {
        D3D12_RESOURCE_STATES state = i == SHARED_OUTPUT ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS :
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        barriers[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[i].Transition.pResource = d12.textures[i];
        barriers[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barriers[i].Transition.StateBefore = to_dlss ? D3D12_RESOURCE_STATE_COMMON : state;
        barriers[i].Transition.StateAfter = to_dlss ? state : D3D12_RESOURCE_STATE_COMMON;
    }
    d12.list->ResourceBarrier(SHARED_COUNT, barriers);
}
#endif

#ifndef DLSS_BRIDGE_NO_D3D12
/* The Direct3D 12 device DLSS runs on: the renderer's, or this DLL's. */
static ID3D12Device *ngx12_device(void)
{
    return s_d3d12 == 2 ? s_layer->device : d12.device;
}
#endif

#ifdef DLSS_BRIDGE_VULKAN
/* Whether every extension in `needed` is one of `have`; says which is not. */
static int vulkan_has(const char *what, const VkExtensionProperties *needed, uint32_t needed_count,
                      const char *const *have, unsigned have_count)
{
    int all = 1;
    for (uint32_t i = 0; i < needed_count; i++) {
        int found = 0;
        for (unsigned j = 0; j < have_count && !found; j++) found = !strcmp(needed[i].extensionName, have[j]);
        if (!found) {
            fprintf(stderr, "[DLSS] the renderer's Vulkan %s lacks %s\n", what, needed[i].extensionName);
            all = 0;
        } else if (getenv("RECOMP_DLSS_TRACE")) {
            fprintf(stderr, "[DLSS] Vulkan %s extension needed, there: %s\n", what, needed[i].extensionName);
        }
    }
    return all;
}

/* NVIDIA's own list of what DLSS needs, against what the renderer's Vulkan
 * was made with: without one of them NGX could call a function that is not
 * there. */
static int vulkan_extensions(const wchar_t *log_dir, const NVSDK_NGX_FeatureCommonInfo *info)
{
    NVSDK_NGX_FeatureDiscoveryInfo discovery = {};
    VkExtensionProperties *needed = nullptr;
    uint32_t count = 0;
    int all = 1;
    discovery.SDKVersion = NVSDK_NGX_Version_API;
    discovery.FeatureID = NVSDK_NGX_Feature_SuperSampling;
    discovery.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
    discovery.Identifier.v.ProjectDesc.ProjectId = k_project_id;
    discovery.Identifier.v.ProjectDesc.EngineType = NVSDK_NGX_ENGINE_TYPE_CUSTOM;
    discovery.Identifier.v.ProjectDesc.EngineVersion = "1.0";
    discovery.ApplicationDataPath = log_dir;
    discovery.FeatureInfo = info;
    NVSDK_NGX_Result result = NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&discovery, &count, &needed);
    if (NVSDK_NGX_FAILED(result)) report("asking for the Vulkan instance extensions failed", result);
    else all = vulkan_has("instance", needed, count, s_vulkan->instance_extensions, s_vulkan->instance_extension_count);
    count = 0;
    needed = nullptr;
    result = NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements((VkInstance)s_vulkan->instance,
                                                                    (VkPhysicalDevice)s_vulkan->physical, &discovery,
                                                                    &count, &needed);
    if (NVSDK_NGX_FAILED(result)) report("asking for the Vulkan device extensions failed", result);
    else all = vulkan_has("device", needed, count, s_vulkan->device_extensions, s_vulkan->device_extension_count) && all;
    return all;
}
#endif

static NVSDK_NGX_Result ngx_init(ID3D11Device *device, const wchar_t *log_dir, const NVSDK_NGX_FeatureCommonInfo *info)
{
#ifdef DLSS_BRIDGE_VULKAN
    if (s_vulkan)
        return NVSDK_NGX_VULKAN_Init_with_ProjectID(k_project_id, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", log_dir,
                                                    (VkInstance)s_vulkan->instance, (VkPhysicalDevice)s_vulkan->physical,
                                                    (VkDevice)s_vulkan->device,
                                                    (PFN_vkGetInstanceProcAddr)s_vulkan->get_instance_proc,
                                                    (PFN_vkGetDeviceProcAddr)s_vulkan->get_device_proc, info);
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
    if (s_d3d12)
        return NVSDK_NGX_D3D12_Init_with_ProjectID(k_project_id, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", log_dir,
                                                   ngx12_device(), info);
#endif
    return NVSDK_NGX_D3D11_Init_with_ProjectID(k_project_id, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", log_dir, device, info);
}

static NVSDK_NGX_Result ngx_capabilities(NVSDK_NGX_Parameter **parameters)
{
#ifdef DLSS_BRIDGE_VULKAN
    if (s_vulkan) return NVSDK_NGX_VULKAN_GetCapabilityParameters(parameters);
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
    if (s_d3d12) return NVSDK_NGX_D3D12_GetCapabilityParameters(parameters);
#endif
    return NVSDK_NGX_D3D11_GetCapabilityParameters(parameters);
}

static void ngx_destroy_parameters(void)
{
    if (!s_parameters) return;
#ifdef DLSS_BRIDGE_VULKAN
    if (s_vulkan) NVSDK_NGX_VULKAN_DestroyParameters(s_parameters); else
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
    if (s_d3d12) NVSDK_NGX_D3D12_DestroyParameters(s_parameters); else
#endif
    NVSDK_NGX_D3D11_DestroyParameters(s_parameters);
    s_parameters = nullptr;
}

static void ngx_shutdown(ID3D11Device *device)
{
#ifdef DLSS_BRIDGE_VULKAN
    if (s_vulkan) { NVSDK_NGX_VULKAN_Shutdown1((VkDevice)s_vulkan->device); return; }
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
    if (s_d3d12) { NVSDK_NGX_D3D12_Shutdown1(ngx12_device()); return; }
#endif
    NVSDK_NGX_D3D11_Shutdown1(device);
}

static void ngx_release_feature(NVSDK_NGX_Handle *handle)
{
#ifdef DLSS_BRIDGE_VULKAN
    if (s_vulkan) {   /* once the GPU is done with it */
        s_vulkan->idle(s_vulkan->self);
        NVSDK_NGX_VULKAN_ReleaseFeature(handle);
        return;
    }
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
    if (s_d3d12) {   /* once the GPU is done with it */
        if (s_d3d12 == 2) s_layer->idle(s_layer->self); else d12_wait_idle();
        NVSDK_NGX_D3D12_ReleaseFeature(handle);
        return;
    }
#endif
    NVSDK_NGX_D3D11_ReleaseFeature(handle);
}

/* 1 when DLSS can run on this device. log_dir: where NGX may write its logs. */
extern "C" __declspec(dllexport) int dlss_bridge_init(ID3D11Device *device, const wchar_t *log_dir)
{
    NVSDK_NGX_Result result;
    int available = 0, needs_driver = 0;
    NVSDK_NGX_FeatureCommonInfo info = {};
    const char *ngx_level = getenv("RECOMP_DLSS_NGX_LOG");
    if (s_ready) return 1;
    if (!device) return 0;
    if (ngx_level && atoi(ngx_level) > 0) {
        info.LoggingInfo.LoggingCallback = ngx_log;
        info.LoggingInfo.MinimumLoggingLevel = atoi(ngx_level) >= 2 ? NVSDK_NGX_LOGGING_LEVEL_VERBOSE : NVSDK_NGX_LOGGING_LEVEL_ON;
    }
#ifdef DLSS_BRIDGE_VULKAN
    if (s_vulkan && !vulkan_extensions(log_dir, &info)) {
        s_vulkan = nullptr;
        return 0;
    }
    if (!s_vulkan)
#endif
    {
#ifndef DLSS_BRIDGE_NO_D3D12
        if (s_layer) s_d3d12 = 2;
        else {
            const char *d3d11 = getenv("RECOMP_DLSS_D3D11");
            s_d3d12 = !(d3d11 && atoi(d3d11) > 0) && d12_create(device);
        }
#endif
    }
    for (;;) {
        result = ngx_init(device, log_dir, &info);
        if (NVSDK_NGX_FAILED(result)) {
            report(s_d3d12 ? "NGX initialisation on Direct3D 12 failed" :
                             "NGX initialisation failed (no NVIDIA RTX GPU or driver?)", result);
            goto failed;
        }
        result = ngx_capabilities(&s_parameters);
        if (NVSDK_NGX_FAILED(result) || !s_parameters) {
            report("NGX capability query failed", result);
            ngx_shutdown(device);
            goto failed;
        }
        NVSDK_NGX_Parameter_GetI(s_parameters, NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needs_driver);
        NVSDK_NGX_Parameter_GetI(s_parameters, NVSDK_NGX_Parameter_SuperSampling_Available, &available);
        if (!available) {
            fprintf(stderr, "[DLSS] DLSS is not available on this GPU%s\n", needs_driver ? " (it needs a newer driver)" : "");
            ngx_destroy_parameters();
            ngx_shutdown(device);
            goto failed;
        }
        s_device = device;
        s_ready = 1;
#ifdef DLSS_BRIDGE_VULKAN
        if (s_vulkan) {
            fprintf(stderr, "[DLSS] ready (DLAA, Vulkan, the renderer's own device)\n");
            return 1;
        }
#endif
        fprintf(stderr, "[DLSS] ready (DLAA, Direct3D %d%s)\n", s_d3d12 ? 12 : 11,
                s_d3d12 == 2 ? ", the renderer's own device" : "");
        return 1;
    failed:
#ifdef DLSS_BRIDGE_VULKAN
        if (s_vulkan) {   /* the renderer's own TAA instead */
            s_vulkan = nullptr;
            return 0;
        }
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
        if (s_d3d12 == 2) {   /* the renderer's own TAA instead */
            s_d3d12 = 0;
            s_layer = nullptr;
            return 0;
        }
        if (s_d3d12) {   /* Direct3D 11's DLSS instead */
            d12_destroy();
            s_d3d12 = 0;
            fprintf(stderr, "[DLSS] falling back to DLSS on Direct3D 11\n");
            continue;
        }
#endif
        return 0;
    }
}

#ifndef DLSS_BRIDGE_NO_D3D12
/* On the toolkit's Direct3D 12 renderer: DLSS on its device and list. */
extern "C" __declspec(dllexport) int dlss_bridge_init_layer(ID3D11Device *device, const wchar_t *log_dir,
                                                            const Nv2aD3D12Access *access)
{
    if (s_ready) return 1;
    if (!access || !access->device || !access->list || !access->resource || !access->restore || !access->idle)
        return 0;
    s_layer = access;
    return dlss_bridge_init(device, log_dir);
}
#endif

#ifdef DLSS_BRIDGE_VULKAN
/* On the toolkit's Vulkan renderer: DLSS on its device, in its command buffer. */
extern "C" __declspec(dllexport) int dlss_bridge_init_vulkan(ID3D11Device *device, const wchar_t *log_dir,
                                                             const Nv2aVulkanAccess *access)
{
    if (s_ready) return 1;
    if (!access || !access->device || !access->begin || !access->list || !access->end || !access->idle) return 0;
    s_vulkan = access;
    return dlss_bridge_init(device, log_dir);
}

/* One of the scene's textures as NGX takes it. */
static NVSDK_NGX_Resource_VK vulkan_resource(const Nv2aVulkanImage &image, int write)
{
    VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    return NVSDK_NGX_Create_ImageView_Resource_VK((VkImageView)image.view, (VkImage)image.image, all,
                                                  (VkFormat)image.format, image.width, image.height, write != 0);
}
#endif

/* One frame. Returns 1 when `output` holds the result. */
extern "C" __declspec(dllexport) int dlss_bridge_evaluate(ID3D11DeviceContext *context, ID3D11Resource *color,
                                                          ID3D11Resource *depth, ID3D11Resource *motion,
                                                          ID3D11Resource *output, unsigned width, unsigned height,
                                                          float jitter_x, float jitter_y, float motion_scale_x,
                                                          float motion_scale_y, int reset, float frame_ms)
{
    NVSDK_NGX_Result result;
    NVSDK_NGX_Handle *feature = nullptr;
    int slot = -1, i;
#ifndef DLSS_BRIDGE_NO_D3D12
    int list = -1;
    ID3D12GraphicsCommandList *list12 = nullptr;
    ID3D12Resource *in12[SHARED_COUNT] = {};   /* colour, depth, motion, output */
#endif
#ifdef DLSS_BRIDGE_VULKAN
    Nv2aVulkanImage images[4] = {};            /* the same */
#endif
    if (!s_ready || !context || !color || !depth || !motion || !output || !width || !height) return 0;
    if (s_trace < 0) {
        const char *trace = getenv("RECOMP_DLSS_TRACE");
        s_trace = trace ? atoi(trace) : 0;
    }
#ifdef DLSS_BRIDGE_VULKAN
    if (s_vulkan) {
        ID3D11Resource *const resources[4] = {color, depth, motion, output};
        if (!s_vulkan->begin(s_vulkan->self, resources, images)) return 0;
    }
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
    if (s_d3d12 == 2) {
        /* The renderer's textures, in DLSS's states on its list. */
        ID3D11Resource *const resources[SHARED_COUNT] = {color, depth, motion, output};
        for (i = 0; i < SHARED_COUNT; i++) {
            unsigned state = i == SHARED_OUTPUT ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS :
                D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            in12[i] = s_layer->resource(s_layer->self, resources[i], state);
            if (!in12[i]) return 0;
        }
        list12 = s_layer->list(s_layer->self);
        if (!list12) return 0;
    } else if (s_d3d12) {
        ID3D11Resource *const resources[SHARED_COUNT] = {color, depth, motion, output};
        if (!d12.context11 && FAILED(context->QueryInterface(IID_PPV_ARGS(&d12.context11)))) return 0;
        if (!d12_textures(resources, width, height)) return 0;
        /* The inputs over, and the queue told when they are. */
        context->CopyResource(d12.textures11[SHARED_COLOR], color);
        context->CopyResource(d12.textures11[SHARED_DEPTH], depth);
        context->CopyResource(d12.textures11[SHARED_MOTION], motion);
        d12.context11->Signal(d12.fence11, ++d12.value);
        context->Flush();
        d12.queue->Wait(d12.fence, d12.value);
        list = d12_begin();
        if (list < 0) return 0;
        d12_barriers(1);
        list12 = d12.list;
        for (i = 0; i < SHARED_COUNT; i++) in12[i] = d12.textures[i];
    }
#endif
    s_calls++;
    for (i = 0; i < DLSS_FEATURES; i++)
        if (s_features[i].handle && s_features[i].width == width && s_features[i].height == height) slot = i;
    if (slot >= 0) {
        feature = s_features[slot].handle;
        if (s_features[slot].used + 1 != s_calls) reset = 1;   /* back to this size: its history is old */
    } else {
        NVSDK_NGX_DLSS_Create_Params create = {};
        /* A free slot, or the one used longest ago. */
        for (i = 0, slot = 0; i < DLSS_FEATURES; i++) {
            if (!s_features[i].handle) { slot = i; break; }
            if (s_features[i].used < s_features[slot].used) slot = i;
        }
        if (s_features[slot].handle) ngx_release_feature(s_features[slot].handle);
        s_features[slot].handle = nullptr;
        create.Feature.InWidth = width;
        create.Feature.InHeight = height;
        create.Feature.InTargetWidth = width;
        create.Feature.InTargetHeight = height;
        create.Feature.InPerfQualityValue = NVSDK_NGX_PerfQuality_Value_DLAA;
        /* The title's colour is already tone-mapped (LDR). */
        create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
        /* RECOMP_DLSS_PRESET=<letter>: NVIDIA's model for DLAA (default K,
         * the transformer; M a lighter one; E or F the older CNN). */
        {
            const char *preset = getenv("RECOMP_DLSS_PRESET");
            if (preset && *preset >= 'A' && *preset <= 'Z') {
                unsigned value = (unsigned)(*preset - 'A') + 1u;
                NVSDK_NGX_Parameter_SetUI(s_parameters, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, value);
                fprintf(stderr, "[DLSS] preset %c asked for\n", *preset);
            }
        }
#ifdef DLSS_BRIDGE_VULKAN
        if (s_vulkan)
            result = NGX_VULKAN_CREATE_DLSS_EXT1((VkDevice)s_vulkan->device, (VkCommandBuffer)s_vulkan->list(s_vulkan->self),
                                                 1, 1, &feature, s_parameters, &create);
        else
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
        if (s_d3d12) result = NGX_D3D12_CREATE_DLSS_EXT(list12, 1, 1, &feature, s_parameters, &create); else
#endif
        result = NGX_D3D11_CREATE_DLSS_EXT(context, &feature, s_parameters, &create);
        if (NVSDK_NGX_FAILED(result) || !feature) {
            report("creating the DLSS feature failed", result);
#ifdef DLSS_BRIDGE_VULKAN
            if (s_vulkan) s_vulkan->end(s_vulkan->self);
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
            if (s_d3d12 == 2) s_layer->restore(s_layer->self);
            else if (s_d3d12) { d12_barriers(0); d12_submit(list); d12.context11->Wait(d12.fence11, d12.value); }
#endif
            return 0;
        }
        fprintf(stderr, "[DLSS] DLAA at %ux%u\n", width, height);
        fflush(stderr);
        s_features[slot].handle = feature;
        s_features[slot].width = width;
        s_features[slot].height = height;
        reset = 1;
    }
    s_features[slot].used = s_calls;
    if (s_trace > 0) {
        static unsigned shown;
        if (reset && shown > 20) shown = 0;   /* again after each change */
        if (s_trace >= 2 || shown++ < 20) {
            fprintf(stderr, "[DLSS] call %llu: %ux%u reset %d jitter %.3f %.3f\n", s_calls, width, height, reset,
                    jitter_x, jitter_y);
            fflush(stderr);
        }
    }
#ifdef DLSS_BRIDGE_VULKAN
    if (s_vulkan) {
        NVSDK_NGX_Resource_VK in_color = vulkan_resource(images[0], 0), in_depth = vulkan_resource(images[1], 0);
        NVSDK_NGX_Resource_VK in_motion = vulkan_resource(images[2], 0), out = vulkan_resource(images[3], 1);
        NVSDK_NGX_VK_DLSS_Eval_Params evaluate = {};
        evaluate.Feature.pInColor = &in_color;
        evaluate.Feature.pInOutput = &out;
        evaluate.pInDepth = &in_depth;
        evaluate.pInMotionVectors = &in_motion;
        evaluate.InJitterOffsetX = jitter_x;
        evaluate.InJitterOffsetY = jitter_y;
        evaluate.InRenderSubrectDimensions.Width = width;
        evaluate.InRenderSubrectDimensions.Height = height;
        evaluate.InReset = reset;
        evaluate.InMVScaleX = motion_scale_x;
        evaluate.InMVScaleY = motion_scale_y;
        evaluate.InFrameTimeDeltaInMsec = frame_ms;
        result = NGX_VULKAN_EVALUATE_DLSS_EXT((VkCommandBuffer)s_vulkan->list(s_vulkan->self), feature, s_parameters,
                                              &evaluate);
        /* Recorded in the renderer's command buffer, which goes on from here. */
        s_vulkan->end(s_vulkan->self);
    } else
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
    if (s_d3d12) {
        NVSDK_NGX_D3D12_DLSS_Eval_Params evaluate = {};
        evaluate.Feature.pInColor = in12[SHARED_COLOR];
        evaluate.Feature.pInOutput = in12[SHARED_OUTPUT];
        evaluate.pInDepth = in12[SHARED_DEPTH];
        evaluate.pInMotionVectors = in12[SHARED_MOTION];
        evaluate.InJitterOffsetX = jitter_x;
        evaluate.InJitterOffsetY = jitter_y;
        evaluate.InRenderSubrectDimensions.Width = width;
        evaluate.InRenderSubrectDimensions.Height = height;
        evaluate.InReset = reset;
        evaluate.InMVScaleX = motion_scale_x;
        evaluate.InMVScaleY = motion_scale_y;
        evaluate.InFrameTimeDeltaInMsec = frame_ms;
        result = NGX_D3D12_EVALUATE_DLSS_EXT(list12, feature, s_parameters, &evaluate);
        if (s_d3d12 == 2) {
            /* Recorded on the renderer's list, which goes on from here. */
            s_layer->restore(s_layer->self);
        } else {
            /* The result back, once the queue has run DLSS. */
            d12_barriers(0);
            d12_submit(list);
            d12.context11->Wait(d12.fence11, d12.value);
            if (NVSDK_NGX_SUCCEED(result)) context->CopyResource(output, d12.textures11[SHARED_OUTPUT]);
        }
    } else
#endif
    {
        NVSDK_NGX_D3D11_DLSS_Eval_Params evaluate = {};
        evaluate.Feature.pInColor = color;
        evaluate.Feature.pInOutput = output;
        evaluate.pInDepth = depth;
        evaluate.pInMotionVectors = motion;
        evaluate.InJitterOffsetX = jitter_x;
        evaluate.InJitterOffsetY = jitter_y;
        evaluate.InRenderSubrectDimensions.Width = width;
        evaluate.InRenderSubrectDimensions.Height = height;
        evaluate.InReset = reset;
        evaluate.InMVScaleX = motion_scale_x;
        evaluate.InMVScaleY = motion_scale_y;
        evaluate.InFrameTimeDeltaInMsec = frame_ms;
        result = NGX_D3D11_EVALUATE_DLSS_EXT(context, feature, s_parameters, &evaluate);
    }
    if (s_trace >= 2) {
        fprintf(stderr, "[DLSS] call %llu returned 0x%08X\n", s_calls, (unsigned)result);
        fflush(stderr);
    }
    if (NVSDK_NGX_FAILED(result)) {
        static int reported;
        if (reported++ < 5) report("DLSS evaluation failed", result);
        return 0;
    }
    return 1;
}

extern "C" __declspec(dllexport) void dlss_bridge_shutdown(void)
{
    for (int i = 0; i < DLSS_FEATURES; i++) {
        if (s_features[i].handle) ngx_release_feature(s_features[i].handle);
        s_features[i].handle = nullptr;
    }
    ngx_destroy_parameters();
    if (s_device) ngx_shutdown(s_device);
    s_device = nullptr;
    s_ready = 0;
#ifdef DLSS_BRIDGE_VULKAN
    s_vulkan = nullptr;
#endif
#ifndef DLSS_BRIDGE_NO_D3D12
    if (s_d3d12 == 1) d12_destroy();
    s_d3d12 = 0;
    s_layer = nullptr;
#endif
}

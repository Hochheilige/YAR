#include "../render.h"
#include "../window.h"
#include "../render_internal.h"

#define NOMINMAX
#include <Windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>

#include <iterator>
#include <cassert>
#include <cstdlib>

// Read by the system d3d12.dll from the exe to load D3D12Core.dll from the Agility SDK.
extern "C" __declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_SDK_VERSION;
extern "C" __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";

struct yar_d3d12_device
{
    IDXGIFactory7* factory;
    IDXGIAdapter3* adapter;
    ID3D12Device16* device;
    ID3D12DebugDevice2* debug_device;
};

struct yar_d3d12_cmd_queue
{
    yar_cmd_queue base;
    ID3D12CommandQueue* cmd_queue;
    D3D12_COMMAND_LIST_TYPE type;
};

struct yar_d3d12_cmd_allocator
{
    yar_cmd_allocator base;
    ID3D12CommandAllocator* cmd_allocator;
};

struct yar_d3d12_fence
{
    yar_fence base;
    ID3D12Fence1* fence;
};

static D3D12_COMMAND_LIST_TYPE util_get_d3d12_command_list_type(const yar_cmd_queue_type type)
{
    switch (type)
    {
    case yar_cmd_queue_type_graphics:
        return D3D12_COMMAND_LIST_TYPE_DIRECT;
    case yar_cmd_queue_type_compute:
        return D3D12_COMMAND_LIST_TYPE_COMPUTE;
    case yar_cmd_queue_type_copy:
        return D3D12_COMMAND_LIST_TYPE_COPY;
    default:
        assert(false);
        return D3D12_COMMAND_LIST_TYPE_NONE;
    }
}

static yar_d3d12_device d3d12 = {};

static constexpr bool d3d12_gpu_based_validation = false;

static void util_set_d3d12_name(ID3D12Object* object, const char* name)
{
    if (object == nullptr || name == nullptr)
        return;

    wchar_t wide_name[256];
    if (MultiByteToWideChar(CP_UTF8, 0, name, -1, wide_name, static_cast<int>(std::size(wide_name))) == 0)
        return;

    object->SetName(wide_name);
}

void d3d12_addQueue(yar_cmd_queue_desc* desc, yar_cmd_queue** queue)
{
    yar_d3d12_cmd_queue* new_cmd_queue = static_cast<yar_d3d12_cmd_queue*>(
        std::calloc(1, sizeof(yar_d3d12_cmd_queue))
        );

    D3D12_COMMAND_QUEUE_DESC cmd_queue_desc = {};
    cmd_queue_desc.Type = util_get_d3d12_command_list_type(desc->type);
    cmd_queue_desc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;

    HRESULT hr = d3d12.device->CreateCommandQueue(&cmd_queue_desc, IID_PPV_ARGS(&new_cmd_queue->cmd_queue));
    if (FAILED(hr))
    {
        std::free(new_cmd_queue);
        *queue = nullptr;
        return;
    }

    util_set_d3d12_name(new_cmd_queue->cmd_queue, desc->name);
    new_cmd_queue->type = cmd_queue_desc.Type;

    *queue = &new_cmd_queue->base;
}

void d3d12_addCmdAllocator(yar_cmd_allocator_desc* desc, yar_cmd_allocator** allocator)
{
    yar_d3d12_cmd_allocator* new_cmd_allocator = static_cast<yar_d3d12_cmd_allocator*>(
        std::calloc(1, sizeof(yar_d3d12_cmd_allocator))
        );
    
    auto* d3d12_queue = reinterpret_cast<yar_d3d12_cmd_queue*>(desc->queue);
    HRESULT hr = d3d12.device->CreateCommandAllocator(d3d12_queue->type, IID_PPV_ARGS(&new_cmd_allocator->cmd_allocator));
    if (FAILED(hr))
    {
        std::free(new_cmd_allocator);
        *allocator = nullptr;
        return;
    }

    util_set_d3d12_name(new_cmd_allocator->cmd_allocator, desc->name);
    *allocator = &new_cmd_allocator->base;
}

void d3d12_addFence(yar_fence_desc* desc, yar_fence** fence)
{
    yar_d3d12_fence* new_fence = static_cast<yar_d3d12_fence*>(
        std::calloc(1, sizeof(yar_d3d12_fence))
        );

    HRESULT hr = d3d12.device->CreateFence(0ull, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&new_fence->fence));
    if (FAILED(hr))
    {
        std::free(new_fence);
        *fence = nullptr;
        return;
    }

    util_set_d3d12_name(new_fence->fence, desc->name);
    *fence = &new_fence->base;
}

bool d3d12_init_render(yar_device* device)
{
    HRESULT hr = S_OK;

    UINT dxgi_factory_flags = 0u;

#if (_DEBUG)
    ID3D12Debug* debug = nullptr;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
    {
        debug->EnableDebugLayer();

        ID3D12Debug1* debug1 = nullptr;
        if constexpr (d3d12_gpu_based_validation)
        {
            if (SUCCEEDED(debug->QueryInterface(IID_PPV_ARGS(&debug1))))
            {
                debug1->SetEnableGPUBasedValidation(TRUE);
                debug1->Release();
            }
        }

        debug->Release();
        dxgi_factory_flags |= DXGI_CREATE_FACTORY_DEBUG;
    }
#endif

    hr = CreateDXGIFactory2(dxgi_factory_flags, IID_PPV_ARGS(&d3d12.factory));
    if (FAILED(hr) && dxgi_factory_flags != 0u)
        hr = CreateDXGIFactory2(0u, IID_PPV_ARGS(&d3d12.factory));

    if (FAILED(hr))
        return false;

    for (uint32_t i = 0; 
        d3d12.factory->EnumAdapterByGpuPreference(i, 
            DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&d3d12.adapter)) != DXGI_ERROR_NOT_FOUND; ++i)
    {
        DXGI_ADAPTER_DESC1 desc = {};
        d3d12.adapter->GetDesc1(&desc);

        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
        {
            d3d12.adapter->Release();
            d3d12.adapter = nullptr;
            continue;
        }

        if (SUCCEEDED(D3D12CreateDevice(d3d12.adapter, D3D_FEATURE_LEVEL_12_0, __uuidof(ID3D12Device), nullptr)))
            break;

        d3d12.adapter->Release();
        d3d12.adapter = nullptr;
    }

    if (d3d12.adapter == nullptr)
        return false;

    hr = D3D12CreateDevice(d3d12.adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&d3d12.device));
    if (FAILED(hr))
        return false;

#if (_DEBUG)
    d3d12.device->QueryInterface(IID_PPV_ARGS(&d3d12.debug_device));
#endif

    device->add_queue = d3d12_addQueue;
    device->add_cmd_allocator = d3d12_addCmdAllocator;
    device->add_fence = d3d12_addFence;

    return true;
}

void d3d12_terminate_render()
{
    if (d3d12.device)
        d3d12.device->Release();
    if (d3d12.adapter)
        d3d12.adapter->Release();
    if (d3d12.factory)
        d3d12.factory->Release();

    if (d3d12.debug_device)
    {
        d3d12.debug_device->ReportLiveDeviceObjects(D3D12_RLDO_DETAIL | D3D12_RLDO_IGNORE_INTERNAL);
        d3d12.debug_device->Release();
    }

    d3d12 = {};
}

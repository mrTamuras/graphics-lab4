// Lesson01.cpp : Defines the entry point for the application.
//

#pragma region Includes

#define WIN32_LEAN_AND_MEAN
#include <Windows.h> // For HRESULT
#include "InputDevice.h"
#include "Game.h"
#include <shellapi.h> // For CommandLineToArgvW

#include <iostream>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <stdexcept>

gfw::InputDevice inputDevice;

// The min/max macros conflict with like-named member functions.
// Only use std::min and std::max defined in <algorithm>.
#if defined(min)
#undef min
#endif

#if defined(max)
#undef max
#endif

// In order to define a function called CreateWindow, the Windows macro needs to
// be undefined.
#if defined(CreateWindow)
#undef CreateWindow
#endif

inline void ThrowIfFailed(HRESULT hr)
{
    if (FAILED(hr))
    {
        throw std::exception();
    }
}

// Windows Runtime Library. Needed for Microsoft::WRL::ComPtr<> template class.
#include <wrl.h>

template <typename T>
using ComPtr = Microsoft::WRL::ComPtr<T>;


// DirectX 12 specific headers.
#include "directx/d3d12.h"
#include <dxgi1_6.h>
#include <d3dcompiler.h>

// D3D12 extension library.
#include "directx/d3dx12.h"

#include "SimpleMath/SimpleMath.h"
#include "Window.h"
#pragma endregion

using namespace DirectX::SimpleMath;


#pragma region Parameters
// Use WARP adapter
bool g_UseWarp = false;

uint32_t g_ClientWidth = 1280;
uint32_t g_ClientHeight = 720;

constexpr uint32_t NUM_FRAMES = 3;

// Set to true once the DX12 objects have been initialized.
bool g_IsInitialized = false;
#pragma endregion


#pragma region DXObjects
// Window handle.
HWND g_hWnd;
// Window rectangle (used to toggle fullscreen state).
RECT g_WindowRect;

// DirectX 12 Objects
ComPtr<ID3D12Device2> g_Device;
ComPtr<ID3D12CommandQueue> g_CommandQueue;
ComPtr<IDXGISwapChain4> g_SwapChain;
ComPtr<ID3D12Resource> g_BackBuffers[NUM_FRAMES];
ComPtr<ID3D12GraphicsCommandList> g_CommandList;
ComPtr<ID3D12CommandAllocator> g_CommandAllocators[NUM_FRAMES];
ComPtr<ID3D12DescriptorHeap> g_RTVDescriptorHeap;
ComPtr<ID3D12DescriptorHeap> g_DSVDescriptorHeap;
ComPtr<ID3D12Resource> g_DepthBuffer;

ComPtr<ID3D12RootSignature> g_RootSignature;
ComPtr<ID3D12PipelineState> g_PipelineState;

ComPtr<ID3D12Resource> g_VertexBuffer;
ComPtr<ID3D12Resource> g_IndecesBuffer;

D3D12_VERTEX_BUFFER_VIEW g_VertexBufferView;
D3D12_INDEX_BUFFER_VIEW g_IndecesBufferView;

UINT g_RTVDescriptorSize;
UINT g_CurrentBackBufferIndex;

D3D12_VIEWPORT g_Viewport;
CD3DX12_RECT g_ScissorRect;

HANDLE waitableObject;
#pragma endregion


#pragma region GPU Sync Objects
// Synchronization objects
ComPtr<ID3D12Fence> g_Fence;
uint64_t g_FenceValue = 0;
uint64_t g_FrameFenceValues[NUM_FRAMES] = {};
HANDLE g_FenceEvent;
#pragma endregion

#pragma region SwapChain Control Parameters
// By default, enable V-Sync.
// Can be toggled with the V key.
bool g_VSync = true;
bool g_TearingSupported = false;
// By default, use windowed mode.
// Can be toggled with the Alt+Enter or F11
bool g_Fullscreen = false;
#pragma endregion

struct ConstBuffer
{
    static UINT CalcConstantBufferByteSize(UINT byteSize)
    {
        return (byteSize + 255) & ~255;
    }

    ConstBuffer(ID3D12Device* device, UINT elementCount, UINT elementSize) : m_ElementsCount(elementCount)
    {
        m_ElementByteSize = elementSize;
        m_ElementByteSizeInConstBuf = CalcConstantBufferByteSize(m_ElementByteSize);

        CD3DX12_HEAP_PROPERTIES heapProps = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
        CD3DX12_RESOURCE_DESC bufDesc = CD3DX12_RESOURCE_DESC::Buffer(m_ElementByteSizeInConstBuf * elementCount);
        ThrowIfFailed(device->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &bufDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(&m_UploadBuffer)));

        ThrowIfFailed(m_UploadBuffer->Map(0, nullptr, reinterpret_cast<void**>(&m_MappedData)));
    }

    ConstBuffer(const ConstBuffer& rhs) = delete;
    ConstBuffer& operator=(const ConstBuffer& rhs) = delete;

    ~ConstBuffer()
    {
        if (m_UploadBuffer != nullptr)
            m_UploadBuffer->Unmap(0, nullptr);

        m_MappedData = nullptr;
    }
    ID3D12Resource* Resource()const
    {
        return m_UploadBuffer.Get();
    }

    void CopyData(int elementIndex, const void* data)
    {
        memcpy(&m_MappedData[elementIndex * m_ElementByteSizeInConstBuf], data, m_ElementByteSize);
    }

    D3D12_GPU_VIRTUAL_ADDRESS GetElementGPUAddress(UINT elementIndex) const
    {
        assert(elementIndex < m_ElementsCount);

        D3D12_GPU_VIRTUAL_ADDRESS address = m_UploadBuffer->GetGPUVirtualAddress();
        address = address + m_ElementByteSizeInConstBuf * elementIndex;

        return address;
    }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> m_UploadBuffer;
    BYTE* m_MappedData = nullptr;

    UINT m_ElementByteSizeInConstBuf = 0;
    UINT m_ElementByteSize = 0;
    UINT m_ElementsCount = 0;
};

std::shared_ptr<ConstBuffer> g_ConstBuffer = nullptr;



void EnableDebugLayer()
{
    //#if defined(_DEBUG)
        // Always enable the debug layer before doing anything DX12 related
        // so all possible errors generated while creating DX12 objects
        // are caught by the debug layer.
    ComPtr<ID3D12Debug> debugController;
    ComPtr<ID3D12Debug1> spDebugController1;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController))))
    {
        debugController->EnableDebugLayer();
        debugController->QueryInterface(IID_PPV_ARGS(&spDebugController1));
        spDebugController1->SetEnableGPUBasedValidation(true);
    }
    //#endif
}


ComPtr<IDXGIAdapter4> GetAdapter(bool useWarp)
{
    ComPtr<IDXGIFactory4> dxgiFactory;
    UINT createFactoryFlags = 0;
#if defined(_DEBUG)
    createFactoryFlags = DXGI_CREATE_FACTORY_DEBUG;
#endif

    ThrowIfFailed(CreateDXGIFactory2(createFactoryFlags, IID_PPV_ARGS(&dxgiFactory)));


    ComPtr<IDXGIAdapter1> dxgiAdapter1;
    ComPtr<IDXGIAdapter4> dxgiAdapter4;

    if (useWarp)
    {
        ThrowIfFailed(dxgiFactory->EnumWarpAdapter(IID_PPV_ARGS(&dxgiAdapter1)));
        ThrowIfFailed(dxgiAdapter1.As(&dxgiAdapter4));
    }
    else
    {
        SIZE_T maxDedicatedVideoMemory = 0;
        for (UINT i = 0; dxgiFactory->EnumAdapters1(i, &dxgiAdapter1) != DXGI_ERROR_NOT_FOUND; ++i)
        {
            DXGI_ADAPTER_DESC1 dxgiAdapterDesc1;
            dxgiAdapter1->GetDesc1(&dxgiAdapterDesc1);

            // Check to see if the adapter can create a D3D12 device without actually 
            // creating it. The adapter with the largest dedicated video memory
            // is favored.
            if ((dxgiAdapterDesc1.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0 &&
                SUCCEEDED(D3D12CreateDevice(dxgiAdapter1.Get(),
                    D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr)) &&
                dxgiAdapterDesc1.DedicatedVideoMemory > maxDedicatedVideoMemory)
            {
                maxDedicatedVideoMemory = dxgiAdapterDesc1.DedicatedVideoMemory;
                ThrowIfFailed(dxgiAdapter1.As(&dxgiAdapter4));
            }
        }

        DXGI_ADAPTER_DESC desc = {};
        dxgiAdapter4->GetDesc(&desc);

        std::wcout << desc.Description << "\n";
    }

    return dxgiAdapter4;
}


ComPtr<ID3D12Device2> CreateDevice(ComPtr<IDXGIAdapter4> adapter)
{
    ComPtr<ID3D12Device2> d3d12Device2;
    ThrowIfFailed(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&d3d12Device2)));

    return d3d12Device2;
}


ComPtr<ID3D12CommandQueue> CreateCommandQueue(ComPtr<ID3D12Device2> device, D3D12_COMMAND_LIST_TYPE type)
{
    ComPtr<ID3D12CommandQueue> d3d12CommandQueue;

    D3D12_COMMAND_QUEUE_DESC desc = {};
    desc.Type = type;
    desc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
    desc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    desc.NodeMask = 0;

    ThrowIfFailed(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&d3d12CommandQueue)));

    return d3d12CommandQueue;
}


bool CheckTearingSupport()
{
    bool allowTearing = false;

    // Rather than create the DXGI 1.5 factory interface directly, we create the
    // DXGI 1.4 interface and query for the 1.5 interface. This is to enable the 
    // graphics debugging tools which will not support the 1.5 factory interface 
    // until a future update.
    ComPtr<IDXGIFactory4> factory4;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory4))))
    {
        ComPtr<IDXGIFactory5> factory5;
        if (SUCCEEDED(factory4.As(&factory5)))
        {
            if (FAILED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing))))
            {
                allowTearing = false;
            }
        }
    }

    return allowTearing;
}



void WaitSwapChain()
{
    DWORD result = WaitForSingleObjectEx(
        waitableObject,
        1000, true
    );
}


ComPtr<IDXGISwapChain4> CreateSwapChain(HWND hWnd, ComPtr<ID3D12CommandQueue> commandQueue, uint32_t width, uint32_t height)
{
    ComPtr<IDXGISwapChain4> dxgiSwapChain4;
    ComPtr<IDXGIFactory4> dxgiFactory4;
    UINT createFactoryFlags = 0;
#if defined(_DEBUG)
    createFactoryFlags = DXGI_CREATE_FACTORY_DEBUG;
#endif

    ThrowIfFailed(CreateDXGIFactory2(createFactoryFlags, IID_PPV_ARGS(&dxgiFactory4)));

    DXGI_SWAP_CHAIN_DESC1 swapChainDesc = {};
    swapChainDesc.Width = width;
    swapChainDesc.Height = height;
    swapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapChainDesc.Stereo = FALSE;
    swapChainDesc.SampleDesc = { 1, 0 };
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.BufferCount = NUM_FRAMES;
    swapChainDesc.Scaling = DXGI_SCALING_STRETCH;
    swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    swapChainDesc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
    // It is recommended to always allow tearing if tearing support is available.
    swapChainDesc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT | (CheckTearingSupport() ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0);

    ComPtr<IDXGISwapChain1> swapChain1;
    ThrowIfFailed(dxgiFactory4->CreateSwapChainForHwnd(
        commandQueue.Get(),
        hWnd,
        &swapChainDesc,
        nullptr,
        nullptr,
        &swapChain1));

    // Disable the Alt+Enter fullscreen toggle feature. Switching to fullscreen
    // will be handled manually.
    ThrowIfFailed(dxgiFactory4->MakeWindowAssociation(hWnd, DXGI_MWA_NO_ALT_ENTER));

    ThrowIfFailed(swapChain1.As(&dxgiSwapChain4));

    dxgiSwapChain4->SetMaximumFrameLatency(NUM_FRAMES);

    g_CurrentBackBufferIndex = dxgiSwapChain4->GetCurrentBackBufferIndex();

    waitableObject = dxgiSwapChain4->GetFrameLatencyWaitableObject();

    WaitSwapChain();

    return dxgiSwapChain4;
}


ComPtr<ID3D12DescriptorHeap> CreateDescriptorHeap(ComPtr<ID3D12Device2> device,
    D3D12_DESCRIPTOR_HEAP_TYPE type, uint32_t numDescriptors)
{
    ComPtr<ID3D12DescriptorHeap> descriptorHeap;

    D3D12_DESCRIPTOR_HEAP_DESC desc = {};
    desc.NumDescriptors = numDescriptors;
    desc.Type = type;

    ThrowIfFailed(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&descriptorHeap)));

    return descriptorHeap;
}

void CreateDepthBuffer()
{
    g_DepthBuffer.Reset();

    auto heapProps =
        CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);

    auto depthDesc = CD3DX12_RESOURCE_DESC::Tex2D(
        DXGI_FORMAT_D32_FLOAT,
        g_ClientWidth,
        g_ClientHeight,
        1,
        1
    );

    depthDesc.Flags =
        D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_CLEAR_VALUE clearValue = {};
    clearValue.Format = DXGI_FORMAT_D32_FLOAT;
    clearValue.DepthStencil.Depth = 1.0f;
    clearValue.DepthStencil.Stencil = 0;

    ThrowIfFailed(g_Device->CreateCommittedResource(
        &heapProps,
        D3D12_HEAP_FLAG_NONE,
        &depthDesc,
        D3D12_RESOURCE_STATE_DEPTH_WRITE,
        &clearValue,
        IID_PPV_ARGS(&g_DepthBuffer)
    ));

    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
    dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
    dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;

    g_Device->CreateDepthStencilView(
        g_DepthBuffer.Get(),
        &dsvDesc,
        g_DSVDescriptorHeap->GetCPUDescriptorHandleForHeapStart()
    );
}

void UpdateRenderTargetViews(ComPtr<ID3D12Device2> device,
    ComPtr<IDXGISwapChain4> swapChain, ComPtr<ID3D12DescriptorHeap> descriptorHeap)
{
    auto rtvDescriptorSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    CD3DX12_CPU_DESCRIPTOR_HANDLE rtvHandle(descriptorHeap->GetCPUDescriptorHandleForHeapStart());

    for (int i = 0; i < NUM_FRAMES; ++i)
    {
        ComPtr<ID3D12Resource> backBuffer;
        ThrowIfFailed(swapChain->GetBuffer(i, IID_PPV_ARGS(&backBuffer)));

        device->CreateRenderTargetView(backBuffer.Get(), nullptr, rtvHandle);

        g_BackBuffers[i] = backBuffer;

        rtvHandle.Offset(rtvDescriptorSize);
    }
}


ComPtr<ID3D12CommandAllocator> CreateCommandAllocator(ComPtr<ID3D12Device2> device, D3D12_COMMAND_LIST_TYPE type)
{
    ComPtr<ID3D12CommandAllocator> commandAllocator;
    ThrowIfFailed(device->CreateCommandAllocator(type, IID_PPV_ARGS(&commandAllocator)));

    return commandAllocator;
}


ComPtr<ID3D12GraphicsCommandList> CreateCommandList(ComPtr<ID3D12Device2> device,
    ComPtr<ID3D12CommandAllocator> commandAllocator, D3D12_COMMAND_LIST_TYPE type)
{
    ComPtr<ID3D12GraphicsCommandList> commandList;
    ThrowIfFailed(device->CreateCommandList(0, type, commandAllocator.Get(), nullptr, IID_PPV_ARGS(&commandList)));

    ThrowIfFailed(commandList->Close());

    return commandList;
}


ComPtr<ID3D12Fence> CreateFence(ComPtr<ID3D12Device2> device)
{
    ComPtr<ID3D12Fence> fence;

    ThrowIfFailed(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));

    return fence;
}


HANDLE CreateEventHandle()
{
    HANDLE fenceEvent;

    fenceEvent = ::CreateEvent(NULL, FALSE, FALSE, NULL);
    assert(fenceEvent && "Failed to create fence event.");

    return fenceEvent;
}


uint64_t Signal(ComPtr<ID3D12CommandQueue> commandQueue, ComPtr<ID3D12Fence> fence, uint64_t& fenceValue)
{
    uint64_t fenceValueForSignal = ++fenceValue;
    ThrowIfFailed(commandQueue->Signal(fence.Get(), fenceValueForSignal));

    return fenceValueForSignal;
}


void WaitForFenceValue(ComPtr<ID3D12Fence> fence, uint64_t fenceValue, HANDLE fenceEvent, std::chrono::milliseconds duration = std::chrono::milliseconds::max())
{
    if (fence->GetCompletedValue() < fenceValue)
    {
        ThrowIfFailed(fence->SetEventOnCompletion(fenceValue, fenceEvent));
        ::WaitForSingleObject(fenceEvent, static_cast<DWORD>(duration.count()));
    }
}


void Flush(ComPtr<ID3D12CommandQueue> commandQueue, ComPtr<ID3D12Fence> fence, uint64_t& fenceValue, HANDLE fenceEvent)
{
    uint64_t fenceValueForSignal = Signal(commandQueue, fence, fenceValue);
    WaitForFenceValue(fence, fenceValueForSignal, fenceEvent);
}


ComPtr<ID3DBlob> CompileShader(LPCWSTR fileName, LPCSTR entryPoint, LPCSTR target, const std::vector<D3D_SHADER_MACRO>& defines, bool useDebug)
{
    ComPtr<ID3DBlob> errorVertexCode = nullptr;
    ComPtr<ID3DBlob> shaderBlob = nullptr;

    UINT flags = D3DCOMPILE_PACK_MATRIX_ROW_MAJOR;

    if (useDebug) flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;

    auto res = D3DCompileFromFile(fileName,
        defines.data(),
        nullptr,
        entryPoint,
        target,
        flags,
        0,
        &shaderBlob,
        &errorVertexCode
    );

    if (FAILED(res)) {
        if (errorVertexCode) {
            char* compileErrors = (char*)(errorVertexCode->GetBufferPointer());
            std::cout << compileErrors << std::endl;

            MessageBoxA(
                nullptr,
                compileErrors,
                "HLSL compilation error",
                MB_OK | MB_ICONERROR
            );
        }
        else {
            std::wcout << L"Missing Shader File: " << fileName << std::endl;;
        }
        return nullptr;
    }
    return shaderBlob;
}

static void UpdateBufferResource(
    ComPtr<ID3D12Device> device,
    ComPtr<ID3D12GraphicsCommandList> commandList,
    ID3D12Resource** pDestinationResource,
    ID3D12Resource** pIntermediateResource,
    size_t numElements, size_t elementSize, const void* bufferData,
    D3D12_RESOURCE_FLAGS flags)
{
    size_t bufferSize = numElements * elementSize;
    // Create a committed resource for the GPU resource in a default heap.

    auto heapProps = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
    auto resDesc = CD3DX12_RESOURCE_DESC::Buffer(bufferSize, flags);
    ThrowIfFailed(device->CreateCommittedResource(
        &heapProps,
        D3D12_HEAP_FLAG_NONE,
        &resDesc,
        D3D12_RESOURCE_STATE_COMMON,
        nullptr,
        IID_PPV_ARGS(pDestinationResource)));

    // Create an committed resource for the upload.
    if (bufferData)
    {
        auto heapProps = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
        auto resDesc = CD3DX12_RESOURCE_DESC::Buffer(bufferSize);
        ThrowIfFailed(device->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &resDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(pIntermediateResource)));


        D3D12_SUBRESOURCE_DATA subresourceData = {};
        subresourceData.pData = bufferData;
        subresourceData.RowPitch = bufferSize;
        subresourceData.SlicePitch = subresourceData.RowPitch;

        UpdateSubresources(commandList.Get(),
            *pDestinationResource, *pIntermediateResource,
            0, 0, 1, &subresourceData);
    }
}


struct TransformData
{
    Matrix WVP;
    Matrix World;
};

struct VertexPosColor
{
    Vector3 Position;
    Vector4 Color;
    Vector3 Normal;
};

static VertexPosColor g_Vertices[24] =
{
    // Передняя грань
    { Vector3(-0.3f,-0.3f,0.2f), Vector4(1,0,0,1), Vector3(0,0,-1) },
    { Vector3(-0.3f, 0.3f,0.2f), Vector4(1,0,0,1), Vector3(0,0,-1) },
    { Vector3(0.3f,-0.3f,0.2f), Vector4(1,0,0,1), Vector3(0,0,-1) },
    { Vector3(0.3f, 0.3f,0.2f), Vector4(1,0,0,1), Vector3(0,0,-1) },

    // Задняя грань
    { Vector3(-0.3f,-0.3f,0.8f), Vector4(0,1,0,1), Vector3(0,0,1) },
    { Vector3(-0.3f, 0.3f,0.8f), Vector4(0,1,0,1), Vector3(0,0,1) },
    { Vector3(0.3f,-0.3f,0.8f), Vector4(0,1,0,1), Vector3(0,0,1) },
    { Vector3(0.3f, 0.3f,0.8f), Vector4(0,1,0,1), Vector3(0,0,1) },

    // Левая грань
    { Vector3(-0.3f,-0.3f,0.2f), Vector4(0,0,1,1), Vector3(-1,0,0) },
    { Vector3(-0.3f, 0.3f,0.2f), Vector4(0,0,1,1), Vector3(-1,0,0) },
    { Vector3(-0.3f,-0.3f,0.8f), Vector4(0,0,1,1), Vector3(-1,0,0) },
    { Vector3(-0.3f, 0.3f,0.8f), Vector4(0,0,1,1), Vector3(-1,0,0) },

    // Правая грань
    { Vector3(0.3f,-0.3f,0.2f), Vector4(1,1,0,1), Vector3(1,0,0) },
    { Vector3(0.3f, 0.3f,0.2f), Vector4(1,1,0,1), Vector3(1,0,0) },
    { Vector3(0.3f,-0.3f,0.8f), Vector4(1,1,0,1), Vector3(1,0,0) },
    { Vector3(0.3f, 0.3f,0.8f), Vector4(1,1,0,1), Vector3(1,0,0) },

    // Верхняя грань
    { Vector3(-0.3f,0.3f,0.2f), Vector4(0,1,1,1), Vector3(0,1,0) },
    { Vector3(-0.3f,0.3f,0.8f), Vector4(0,1,1,1), Vector3(0,1,0) },
    { Vector3(0.3f,0.3f,0.2f), Vector4(0,1,1,1), Vector3(0,1,0) },
    { Vector3(0.3f,0.3f,0.8f), Vector4(0,1,1,1), Vector3(0,1,0) },

    // Нижняя грань
    { Vector3(-0.3f,-0.3f,0.2f), Vector4(1,0,1,1), Vector3(0,-1,0) },
    { Vector3(-0.3f,-0.3f,0.8f), Vector4(1,0,1,1), Vector3(0,-1,0) },
    { Vector3(0.3f,-0.3f,0.2f), Vector4(1,0,1,1), Vector3(0,-1,0) },
    { Vector3(0.3f,-0.3f,0.8f), Vector4(1,0,1,1), Vector3(0,-1,0) }
};

static uint16_t g_Indicies[36] =
{
    0, 1, 2,
    1, 3, 2,

    4, 6, 5,
    5, 6, 7,

    8, 10, 9,
    9, 10, 11,

    12, 13, 14,
    13, 15, 14,

    16, 17, 18,
    18, 17, 19,

    20, 22, 21,
    22, 23, 21
};

void CreateResources()
{
    auto commandAllocator = g_CommandAllocators[g_CurrentBackBufferIndex];
    commandAllocator->Reset();
    g_CommandList->Reset(commandAllocator.Get(), nullptr);

    // Upload vertex buffer data.
    ComPtr<ID3D12Resource> intermediateVertexBuffer;
    UpdateBufferResource(g_Device, g_CommandList,
        &g_VertexBuffer, &intermediateVertexBuffer,
        _countof(g_Vertices), sizeof(VertexPosColor), g_Vertices, D3D12_RESOURCE_FLAG_NONE);

    // Upload index buffer data.
    ComPtr<ID3D12Resource> intermediateIndexBuffer;
    UpdateBufferResource(g_Device, g_CommandList,
        &g_IndecesBuffer, &intermediateIndexBuffer,
        _countof(g_Indicies), sizeof(uint16_t), g_Indicies, D3D12_RESOURCE_FLAG_NONE);

    g_CommandList->Close();
    ID3D12CommandList* const commandLists[] = { g_CommandList.Get() };
    g_CommandQueue->ExecuteCommandLists(_countof(commandLists), commandLists);
    Flush(g_CommandQueue, g_Fence, g_FenceValue, g_FenceEvent);


    // Create the vertex buffer view.
    g_VertexBufferView.BufferLocation = g_VertexBuffer->GetGPUVirtualAddress();
    g_VertexBufferView.SizeInBytes = sizeof(g_Vertices);
    g_VertexBufferView.StrideInBytes = sizeof(VertexPosColor);

    // Create index buffer view.
    g_IndecesBufferView.BufferLocation = g_IndecesBuffer->GetGPUVirtualAddress();
    g_IndecesBufferView.Format = DXGI_FORMAT_R16_UINT;
    g_IndecesBufferView.SizeInBytes = sizeof(g_Indicies);


    // Create the vertex input layout
    D3D12_INPUT_ELEMENT_DESC inputLayout[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,
          0, D3D12_APPEND_ALIGNED_ELEMENT,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },

        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT,
          0, D3D12_APPEND_ALIGNED_ELEMENT,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },

        { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT,
          0, D3D12_APPEND_ALIGNED_ELEMENT,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
    };


    ComPtr<ID3DBlob> vertexBlob = CompileShader(L"MyVeryFirstShader.hlsl", "VSMain", "vs_5_1", {}, true);
    ComPtr<ID3DBlob> pixelBlob = CompileShader(L"MyVeryFirstShader.hlsl", "PSMain", "ps_5_1", {}, true);

    if (!vertexBlob || !pixelBlob)
    {
        MessageBoxW(
            nullptr,
            L"Shader compilation failed",
            L"Shader error",
            MB_OK | MB_ICONERROR
        );

        throw std::runtime_error("Shader compilation failed");
    }

    // Create a root signature.
    D3D12_FEATURE_DATA_ROOT_SIGNATURE featureData = {};
    featureData.HighestVersion = D3D_ROOT_SIGNATURE_VERSION_1_2;
    if (FAILED(g_Device->CheckFeatureSupport(D3D12_FEATURE_ROOT_SIGNATURE, &featureData, sizeof(featureData))))
    {
        featureData.HighestVersion = D3D_ROOT_SIGNATURE_VERSION_1_1;
    }

    D3D12_ROOT_SIGNATURE_FLAGS rootSignatureFlags =
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
        D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
        D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
        D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

    CD3DX12_ROOT_PARAMETER1 rootParameters[1];
    rootParameters[0].InitAsConstantBufferView(0, 0);

    CD3DX12_VERSIONED_ROOT_SIGNATURE_DESC rootSignatureDescription;
    CD3DX12_VERSIONED_ROOT_SIGNATURE_DESC::Init_1_2(rootSignatureDescription, _countof(rootParameters), rootParameters, 0, nullptr, rootSignatureFlags);

    // Serialize the root signature.
    ComPtr<ID3DBlob> rootSignatureBlob;
    ComPtr<ID3DBlob> errorBlob;
    ThrowIfFailed(D3DX12SerializeVersionedRootSignature(&rootSignatureDescription,
        featureData.HighestVersion, &rootSignatureBlob, &errorBlob));
    // Create the root signature.
    ThrowIfFailed(g_Device->CreateRootSignature(0, rootSignatureBlob->GetBufferPointer(),
        rootSignatureBlob->GetBufferSize(), IID_PPV_ARGS(&g_RootSignature)));


    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    psoDesc.pRootSignature = g_RootSignature.Get();
    psoDesc.VS = CD3DX12_SHADER_BYTECODE(vertexBlob->GetBufferPointer(), vertexBlob->GetBufferSize());
    psoDesc.PS = CD3DX12_SHADER_BYTECODE(pixelBlob->GetBufferPointer(), pixelBlob->GetBufferSize());
    psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
    psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
    psoDesc.DepthStencilState.DepthEnable = TRUE;
    psoDesc.DepthStencilState.StencilEnable = FALSE;
    psoDesc.SampleDesc.Count = 1;
    psoDesc.SampleDesc.Quality = 0;
    psoDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psoDesc.InputLayout = { inputLayout , _countof(inputLayout) };

    (&psoDesc.RasterizerState)->CullMode = D3D12_CULL_MODE_NONE;

    ThrowIfFailed(g_Device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&g_PipelineState)));

    g_ConstBuffer = std::make_shared<ConstBuffer>(
        g_Device.Get(), NUM_FRAMES, sizeof(TransformData));
}


void Update()
{
    static uint64_t frameCounter = 0;
    static double elapsedSeconds = 0.0;
    static auto t0 = std::chrono::steady_clock::now();

    frameCounter++;

    auto t1 = std::chrono::steady_clock::now();

    double deltaSeconds =
        std::chrono::duration<double>(t1 - t0).count();

    t0 = t1;

    elapsedSeconds += deltaSeconds;

    if (elapsedSeconds > 1.0)
    {
        wchar_t buffer[500];

        auto fps = frameCounter / elapsedSeconds;

        swprintf_s(buffer, 500, L"Game FPS: %f\n", fps);

        SetWindowText(g_hWnd, buffer);

        frameCounter = 0;
        elapsedSeconds = 0.0;
    }
}

class CubeComponent : public GameComponent
{
private:
    float totalTime = 0.0f;

public:
    void Initialize() override
    {
        CreateResources();
    }

    void Update(float deltaTime) override
    {
        totalTime += deltaTime;

        Matrix world =
            Matrix::CreateTranslation(0.0f, 0.0f, -0.5f) *
            Matrix::CreateRotationX(totalTime * 0.5f) *
            Matrix::CreateRotationY(totalTime);

        Matrix view = Matrix::CreateLookAt(
            Vector3(0.0f, 0.0f, 2.5f),
            Vector3(0.0f, 0.0f, 0.0f),
            Vector3(0.0f, 1.0f, 0.0f)
        );

        float aspectRatio =
            (float)g_ClientWidth / (float)g_ClientHeight;

        Matrix projection =
            Matrix::CreatePerspectiveFieldOfView(
                DirectX::XM_PIDIV4,
                aspectRatio,
                0.1f,
                100.0f
            );

        TransformData data;

        data.WVP = world * view * projection;
        data.World = world;

        g_ConstBuffer->CopyData(
            g_CurrentBackBufferIndex, &data);
    }

    void Draw() override
    {
        g_CommandList->SetGraphicsRootSignature(
            g_RootSignature.Get());

        g_CommandList->SetPipelineState(
            g_PipelineState.Get());

        g_CommandList->IASetPrimitiveTopology(
            D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        g_CommandList->IASetVertexBuffers(
            0, 1, &g_VertexBufferView);

        g_CommandList->IASetIndexBuffer(
            &g_IndecesBufferView);

        g_CommandList->SetGraphicsRootConstantBufferView(
            0, g_ConstBuffer->GetElementGPUAddress(
                g_CurrentBackBufferIndex));

        g_CommandList->DrawIndexedInstanced(
            _countof(g_Indicies), 1, 0, 0, 0);
    }

    void DestroyResources() override
    {
        g_ConstBuffer.reset();
        g_VertexBuffer.Reset();
        g_IndecesBuffer.Reset();
        g_PipelineState.Reset();
        g_RootSignature.Reset();
    }
};

void Render(const std::vector<GameComponent*>& components)
{
    WaitSwapChain();

    auto commandAllocator = g_CommandAllocators[g_CurrentBackBufferIndex];
    auto backBuffer = g_BackBuffers[g_CurrentBackBufferIndex];

    commandAllocator->Reset();
    g_CommandList->Reset(commandAllocator.Get(), nullptr);


    // Clear the render target
    CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(
        backBuffer.Get(),
        D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);

    g_CommandList->ResourceBarrier(1, &barrier);
    FLOAT clearColor[] = { 0.4f, 0.6f, 0.9f, 1.0f };
    CD3DX12_CPU_DESCRIPTOR_HANDLE rtv(g_RTVDescriptorHeap->GetCPUDescriptorHandleForHeapStart(),
        g_CurrentBackBufferIndex, g_RTVDescriptorSize);

    g_CommandList->ClearRenderTargetView(rtv, clearColor, 0, nullptr);

    auto dsv =
        g_DSVDescriptorHeap->GetCPUDescriptorHandleForHeapStart();

    g_CommandList->ClearDepthStencilView(
        dsv,
        D3D12_CLEAR_FLAG_DEPTH,
        1.0f,
        0,
        0,
        nullptr
    );

    g_CommandList->OMSetRenderTargets(
        1, &rtv, FALSE, &dsv);

    g_CommandList->RSSetViewports(1, &g_Viewport);
    g_CommandList->RSSetScissorRects(1, &g_ScissorRect);

    //ID3D12DescriptorHeap* heaps[] = {  };
    //g_CommandList->SetDescriptorHeaps(1, heaps);

    for (int i = 0; i < components.size(); i++)
    {
        components[i]->Draw();
    }


    // Present
    {
        CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(
            backBuffer.Get(),
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        g_CommandList->ResourceBarrier(1, &barrier);
        ThrowIfFailed(g_CommandList->Close());

        ID3D12CommandList* const commandLists[] = {
            g_CommandList.Get()
        };
        g_CommandQueue->ExecuteCommandLists(_countof(commandLists), commandLists);

        UINT syncInterval = g_VSync ? 1 : 0;
        UINT presentFlags = g_TearingSupported && !g_VSync ? DXGI_PRESENT_ALLOW_TEARING : 0;
        ThrowIfFailed(g_SwapChain->Present(syncInterval, presentFlags));

        g_FrameFenceValues[g_CurrentBackBufferIndex] = Signal(g_CommandQueue, g_Fence, g_FenceValue);
        g_CurrentBackBufferIndex = g_SwapChain->GetCurrentBackBufferIndex();
    }
}


void Resize(uint32_t width, uint32_t height)
{
    if (g_ClientWidth != width || g_ClientHeight != height)
    {
        // Don't allow 0 size swap chain back buffers.
        g_ClientWidth = std::max(1u, width);
        g_ClientHeight = std::max(1u, height);

        // Flush the GPU queue to make sure the swap chain's back buffers
        // are not being referenced by an in-flight command list.
        Flush(g_CommandQueue, g_Fence, g_FenceValue, g_FenceEvent);

        for (int i = 0; i < NUM_FRAMES; ++i)
        {
            // Any references to the back buffers must be released
            // before the swap chain can be resized.
            g_BackBuffers[i].Reset();
            g_FrameFenceValues[i] = g_FrameFenceValues[g_CurrentBackBufferIndex];
        }

        DXGI_SWAP_CHAIN_DESC swapChainDesc = {};
        ThrowIfFailed(g_SwapChain->GetDesc(&swapChainDesc));
        ThrowIfFailed(g_SwapChain->ResizeBuffers(NUM_FRAMES, g_ClientWidth, g_ClientHeight,
            swapChainDesc.BufferDesc.Format, swapChainDesc.Flags));

        g_CurrentBackBufferIndex = g_SwapChain->GetCurrentBackBufferIndex();

        UpdateRenderTargetViews(g_Device, g_SwapChain, g_RTVDescriptorHeap);

        CreateDepthBuffer();

        g_Viewport.Width = (float)g_ClientWidth;
        g_Viewport.Height = (float)g_ClientHeight;
    }
}


void SetFullscreen(bool fullscreen)
{
    if (g_Fullscreen != fullscreen)
    {
        g_Fullscreen = fullscreen;

        if (g_Fullscreen) // Switching to fullscreen.
        {
            // Store the current window dimensions so they can be restored 
            // when switching out of fullscreen state.
            ::GetWindowRect(g_hWnd, &g_WindowRect);
            // Set the window style to a borderless window so the client area fills
            // the entire screen.
            UINT windowStyle = WS_OVERLAPPEDWINDOW & ~(WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);

            ::SetWindowLongW(g_hWnd, GWL_STYLE, windowStyle);
            // Query the name of the nearest display device for the window.
            // This is required to set the fullscreen dimensions of the window
            // when using a multi-monitor setup.
            HMONITOR hMonitor = ::MonitorFromWindow(g_hWnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFOEX monitorInfo = {};
            monitorInfo.cbSize = sizeof(MONITORINFOEX);
            ::GetMonitorInfo(hMonitor, &monitorInfo);
            ::SetWindowPos(g_hWnd, HWND_TOP,
                monitorInfo.rcMonitor.left,
                monitorInfo.rcMonitor.top,
                monitorInfo.rcMonitor.right - monitorInfo.rcMonitor.left,
                monitorInfo.rcMonitor.bottom - monitorInfo.rcMonitor.top,
                SWP_FRAMECHANGED | SWP_NOACTIVATE);

            ::ShowWindow(g_hWnd, SW_MAXIMIZE);
        }
        else
        {
            // Restore all the window decorators.
            ::SetWindowLong(g_hWnd, GWL_STYLE, WS_OVERLAPPEDWINDOW);

            ::SetWindowPos(g_hWnd, HWND_NOTOPMOST,
                g_WindowRect.left,
                g_WindowRect.top,
                g_WindowRect.right - g_WindowRect.left,
                g_WindowRect.bottom - g_WindowRect.top,
                SWP_FRAMECHANGED | SWP_NOACTIVATE);

            ::ShowWindow(g_hWnd, SW_NORMAL);
        }
    }
}


LRESULT CALLBACK WndProc(HWND hwnd, UINT umessage, WPARAM wparam, LPARAM lparam)
{
    if (!g_IsInitialized)
    {
        return DefWindowProc(hwnd, umessage, wparam, lparam);
    }

    //auto id = std::this_thread::get_id();
    //std::cout << "WndProc id: " << id << "\n";

    switch (umessage)
    {
        // Check if the window is being destroyed.
    case WM_DESTROY:
    case WM_CLOSE:
    {
        PostQuitMessage(0);
        return 0;
    }

    case WM_SIZE:
    {
        std::cout << "Width " << LOWORD(lparam) << " Height " << HIWORD(lparam) << std::endl;
        RECT clientRect = {};
        ::GetClientRect(g_hWnd, &clientRect);

        int width = clientRect.right - clientRect.left;
        int height = clientRect.bottom - clientRect.top;

        Resize(width, height);

        break;
    }

    case WM_INPUT:
    {
        inputDevice.ProcessRawInput(lparam);
        return DefWindowProc(hwnd, umessage, wparam, lparam);
    }

    // Check if a key has been pressed on the keyboard.
    case WM_KEYDOWN:
    {
        // If a key is pressed send it to the input object so it can record that state.
        std::cout << "Key: " << static_cast<unsigned int>(wparam) << std::endl;

        if (static_cast<unsigned int>(wparam) == 27) PostQuitMessage(0);
        return 0;
    }

    // Check if a key has been released on the keyboard.
    case WM_KEYUP:
    {
        // If a key is released then send it to the input object so it can unset the state for that key.
        return 0;
    }

    // All other messages pass to the message handler in the system class.
    default:
    {
        return DefWindowProc(hwnd, umessage, wparam, lparam);
    }
    }

    return 0;
}



bool Game::Initialize()
{
    // Windows 10 Creators update adds Per Monitor V2 DPI awareness context.
    // Using this awareness context allows the client area of the window 
    // to achieve 100% scaling while still allowing non-client window content to 
    // be rendered in a DPI sensitive fashion.
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    if (!window.Create(g_ClientWidth, g_ClientHeight, WndProc))
    {
        return false;
    }

    g_hWnd = window.GetHandle();

    if (!inputDevice.Initialize(g_hWnd))
    {
        return false;
    }

    GetWindowRect(g_hWnd, &g_WindowRect);


    EnableDebugLayer();
    g_TearingSupported = CheckTearingSupport();

    ComPtr<IDXGIAdapter4> dxgiAdapter4 = GetAdapter(g_UseWarp);

    g_Device = CreateDevice(dxgiAdapter4);

    g_CommandQueue = CreateCommandQueue(g_Device, D3D12_COMMAND_LIST_TYPE_DIRECT);

    g_SwapChain = CreateSwapChain(g_hWnd, g_CommandQueue, g_ClientWidth, g_ClientHeight);

    g_CurrentBackBufferIndex = g_SwapChain->GetCurrentBackBufferIndex();

    g_RTVDescriptorHeap = CreateDescriptorHeap(g_Device, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, NUM_FRAMES);
    g_RTVDescriptorSize = g_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    UpdateRenderTargetViews(g_Device, g_SwapChain, g_RTVDescriptorHeap);

    g_DSVDescriptorHeap = CreateDescriptorHeap(
        g_Device,
        D3D12_DESCRIPTOR_HEAP_TYPE_DSV,
        1
    );

    CreateDepthBuffer();

    for (int i = 0; i < NUM_FRAMES; ++i)
    {
        g_CommandAllocators[i] = CreateCommandAllocator(g_Device, D3D12_COMMAND_LIST_TYPE_DIRECT);
    }
    g_CommandList = CreateCommandList(g_Device, g_CommandAllocators[g_CurrentBackBufferIndex], D3D12_COMMAND_LIST_TYPE_DIRECT);

    g_Fence = CreateFence(g_Device);
    g_FenceEvent = CreateEventHandle();

    g_Viewport = D3D12_VIEWPORT{ 0,0, (float)g_ClientWidth, (float)g_ClientHeight, 0.0f, 1.0f };
    g_ScissorRect = CD3DX12_RECT(0, 0, LONG_MAX, LONG_MAX);

    g_IsInitialized = true;

    window.Show();
    SetForegroundWindow(g_hWnd);
    SetFocus(g_hWnd);
    ShowCursor(true);

    for (int i = 0; i < components.size(); i++)
    {
        components[i]->Initialize();
    }

    return true;
}

void Game::MainLoop()
{
    auto previousTime = std::chrono::steady_clock::now();

    while (window.ProcessMessages())
    {
        auto currentTime = std::chrono::steady_clock::now();

        float deltaTime =
            std::chrono::duration<float>(
                currentTime - previousTime).count();

        previousTime = currentTime;

        WaitForFenceValue(
            g_Fence,
            g_FrameFenceValues[g_CurrentBackBufferIndex],
            g_FenceEvent
        );

        Update();

        for (int i = 0; i < components.size(); i++)
        {
            components[i]->Update(deltaTime);
        }

        Render(components);
    }
}

void Game::Shutdown()
{
    Flush(g_CommandQueue, g_Fence, g_FenceValue, g_FenceEvent);

    for (int i = 0; i < components.size(); i++)
    {
        components[i]->DestroyResources();
    }

    ::CloseHandle(g_FenceEvent);
}

int Game::Run()
{
    CubeComponent cube;

    AddComponent(&cube);

    if (!Initialize())
    {
        return -1;
    }

    MainLoop();

    Shutdown();

    return 0;
}

void Game::AddComponent(GameComponent* component)
{
    components.push_back(component);
}
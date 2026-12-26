#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <DirectXMath.h>
#include <wrl/client.h>

#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <cstring>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

using namespace DirectX;
using Microsoft::WRL::ComPtr;

struct Vertex
{
    XMFLOAT3 position;
    XMFLOAT3 normal;
    XMFLOAT4 color;
};

struct Camera
{
    XMFLOAT3 position = { 0.0f, 6.0f, -32.0f };
    float yaw = 0.0f;
    float pitch = -0.06f;
    float speed = 18.0f;
};

struct SceneConstants
{
    XMMATRIX mvp;
    XMMATRIX world;
    XMFLOAT4 lightDirection;
    XMFLOAT4 ambientColor;
};

struct Mesh
{
    ComPtr<ID3D11Buffer> vertexBuffer;
    UINT vertexCount = 0;
};

static HWND g_window = nullptr;

static UINT g_width = 1280;
static UINT g_height = 720;

static bool g_running = true;
static bool g_keys[256] = {};
static bool g_directXReady = false;

static Camera g_camera;
static Mesh g_cityMesh;

static ComPtr<ID3D11Device> g_device;
static ComPtr<ID3D11DeviceContext> g_context;
static ComPtr<IDXGISwapChain> g_swapChain;

static ComPtr<ID3D11RenderTargetView> g_renderTarget;
static ComPtr<ID3D11Texture2D> g_depthTexture;
static ComPtr<ID3D11DepthStencilView> g_depthView;

static ComPtr<ID3D11VertexShader> g_vertexShader;
static ComPtr<ID3D11PixelShader> g_pixelShader;
static ComPtr<ID3D11InputLayout> g_inputLayout;
static ComPtr<ID3D11Buffer> g_constantBuffer;
static ComPtr<ID3D11RasterizerState> g_rasterizerState;
static ComPtr<ID3D11DepthStencilState> g_depthState;

static LARGE_INTEGER g_frequency = {};
static LARGE_INTEGER g_previousTime = {};

static const char* g_shaderCode = R"(
cbuffer SceneData : register(b0)
{
    matrix MVP;
    matrix World;
    float4 LightDirection;
    float4 AmbientColor;
};

struct VSInput
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float4 color : COLOR;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float3 normal : NORMAL;
    float4 color : COLOR;
};

PSInput VSMain(VSInput input)
{
    PSInput output;

    output.position = mul(MVP, float4(input.position, 1.0f));
    output.normal = normalize(mul((float3x3)World, input.normal));
    output.color = input.color;

    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float3 normal = normalize(input.normal);
    float3 light = normalize(-LightDirection.xyz);

    float diffuse = saturate(dot(normal, light));
    float lighting = 0.35f + diffuse * 0.65f;

    float3 finalColor = input.color.rgb * lighting * AmbientColor.rgb;

    return float4(finalColor, input.color.a);
}
)";

static void ShowError(const std::wstring& message)
{
    MessageBoxW(
        g_window,
        message.c_str(),
        L"Grand Engine 0.4",
        MB_OK | MB_ICONERROR
    );
}

static bool CompileShader(
    const char* entry,
    const char* target,
    ComPtr<ID3DBlob>& result)
{
    ComPtr<ID3DBlob> errors;

    HRESULT hr = D3DCompile(
        g_shaderCode,
        strlen(g_shaderCode),
        nullptr,
        nullptr,
        nullptr,
        entry,
        target,
        D3DCOMPILE_ENABLE_STRICTNESS,
        0,
        &result,
        &errors
    );

    if (FAILED(hr))
    {
        if (errors)
        {
            std::string message(
                static_cast<const char*>(errors->GetBufferPointer()),
                errors->GetBufferSize()
            );

            MessageBoxA(
                g_window,
                message.c_str(),
                "Shader compilation error",
                MB_OK | MB_ICONERROR
            );
        }

        return false;
    }

    return true;
}

static bool CreateShaders()
{
    ComPtr<ID3DBlob> vs;
    ComPtr<ID3DBlob> ps;

    if (!CompileShader("VSMain", "vs_5_0", vs))
        return false;

    if (!CompileShader("PSMain", "ps_5_0", ps))
        return false;

    if (FAILED(g_device->CreateVertexShader(
        vs->GetBufferPointer(),
        vs->GetBufferSize(),
        nullptr,
        &g_vertexShader)))
    {
        return false;
    }

    if (FAILED(g_device->CreatePixelShader(
        ps->GetBufferPointer(),
        ps->GetBufferSize(),
        nullptr,
        &g_pixelShader)))
    {
        return false;
    }

    D3D11_INPUT_ELEMENT_DESC layout[] =
    {
        {
            "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,
            0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0
        },
        {
            "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT,
            0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0
        },
        {
            "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT,
            0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0
        }
    };

    if (FAILED(g_device->CreateInputLayout(
        layout,
        3,
        vs->GetBufferPointer(),
        vs->GetBufferSize(),
        &g_inputLayout)))
    {
        return false;
    }

    D3D11_BUFFER_DESC bufferDesc = {};
    bufferDesc.ByteWidth = sizeof(SceneConstants);
    bufferDesc.Usage = D3D11_USAGE_DEFAULT;
    bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;

    if (FAILED(g_device->CreateBuffer(
        &bufferDesc,
        nullptr,
        &g_constantBuffer)))
    {
        return false;
    }

    D3D11_RASTERIZER_DESC rasterDesc = {};
    rasterDesc.FillMode = D3D11_FILL_SOLID;
    rasterDesc.CullMode = D3D11_CULL_NONE;
    rasterDesc.DepthClipEnable = TRUE;
    rasterDesc.MultisampleEnable = FALSE;

    if (FAILED(g_device->CreateRasterizerState(
        &rasterDesc,
        &g_rasterizerState)))
    {
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC depthDesc = {};
    depthDesc.DepthEnable = TRUE;
    depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depthDesc.DepthFunc = D3D11_COMPARISON_LESS;

    if (FAILED(g_device->CreateDepthStencilState(
        &depthDesc,
        &g_depthState)))
    {
        return false;
    }

    return true;
}

static void ReleaseRenderTargets()
{
    g_context->OMSetRenderTargets(0, nullptr, nullptr);

    g_renderTarget.Reset();
    g_depthView.Reset();
    g_depthTexture.Reset();
}

static bool CreateRenderTargets()
{
    ComPtr<ID3D11Texture2D> backBuffer;

    if (FAILED(g_swapChain->GetBuffer(
        0,
        IID_PPV_ARGS(&backBuffer))))
    {
        return false;
    }

    if (FAILED(g_device->CreateRenderTargetView(
        backBuffer.Get(),
        nullptr,
        &g_renderTarget)))
    {
        return false;
    }

    D3D11_TEXTURE2D_DESC depthDesc = {};
    depthDesc.Width = g_width;
    depthDesc.Height = g_height;
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;
    depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.Usage = D3D11_USAGE_DEFAULT;
    depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;

    if (FAILED(g_device->CreateTexture2D(
        &depthDesc,
        nullptr,
        &g_depthTexture)))
    {
        return false;
    }

    if (FAILED(g_device->CreateDepthStencilView(
        g_depthTexture.Get(),
        nullptr,
        &g_depthView)))
    {
        return false;
    }

    g_context->OMSetRenderTargets(
        1,
        g_renderTarget.GetAddressOf(),
        g_depthView.Get()
    );

    D3D11_VIEWPORT viewport = {};
    viewport.TopLeftX = 0.0f;
    viewport.TopLeftY = 0.0f;
    viewport.Width = static_cast<float>(g_width);
    viewport.Height = static_cast<float>(g_height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;

    g_context->RSSetViewports(1, &viewport);
    g_context->RSSetState(g_rasterizerState.Get());
    g_context->OMSetDepthStencilState(g_depthState.Get(), 0);

    return true;
}

static bool ResizeRenderTargets(UINT width, UINT height)
{
    if (!g_swapChain || width == 0 || height == 0)
        return false;

    g_width = width;
    g_height = height;

    ReleaseRenderTargets();

    HRESULT hr = g_swapChain->ResizeBuffers(
        0,
        g_width,
        g_height,
        DXGI_FORMAT_UNKNOWN,
        0
    );

    if (FAILED(hr))
        return false;

    return CreateRenderTargets();
}

static bool InitializeDirectX(HWND window)
{
    RECT clientRect = {};
    GetClientRect(window, &clientRect);

    g_width = static_cast<UINT>(clientRect.right - clientRect.left);
    g_height = static_cast<UINT>(clientRect.bottom - clientRect.top);

    if (g_width == 0 || g_height == 0)
        return false;

    DXGI_SWAP_CHAIN_DESC swapDesc = {};
    swapDesc.BufferCount = 2;
    swapDesc.BufferDesc.Width = g_width;
    swapDesc.BufferDesc.Height = g_height;
    swapDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapDesc.OutputWindow = window;
    swapDesc.SampleDesc.Count = 1;
    swapDesc.Windowed = TRUE;
    swapDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL levels[] =
    {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1
    };

    D3D_FEATURE_LEVEL selectedLevel = {};

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        0,
        levels,
        2,
        D3D11_SDK_VERSION,
        &swapDesc,
        &g_swapChain,
        &g_device,
        &selectedLevel,
        &g_context
    );

    if (FAILED(hr))
    {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            0,
            levels,
            2,
            D3D11_SDK_VERSION,
            &swapDesc,
            &g_swapChain,
            &g_device,
            &selectedLevel,
            &g_context
        );
    }

    if (FAILED(hr))
        return false;

    if (!CreateShaders())
        return false;

    if (!CreateRenderTargets())
        return false;

    g_directXReady = true;
    return true;
}

static XMFLOAT3 CalculateNormal(
    const XMFLOAT3& a,
    const XMFLOAT3& b,
    const XMFLOAT3& c)
{
    XMVECTOR va = XMLoadFloat3(&a);
    XMVECTOR vb = XMLoadFloat3(&b);
    XMVECTOR vc = XMLoadFloat3(&c);

    XMVECTOR normal = XMVector3Normalize(
        XMVector3Cross(vb - va, vc - va)
    );

    XMFLOAT3 result;
    XMStoreFloat3(&result, normal);

    return result;
}

static int ParseIndex(const std::string& token)
{
    size_t slash = token.find('/');
    std::string number = token.substr(0, slash);

    return std::stoi(number);
}

static std::unordered_map<std::string, XMFLOAT4>
LoadMaterials(const std::string& path)
{
    std::unordered_map<std::string, XMFLOAT4> materials;

    std::ifstream file(path);

    if (!file.is_open())
        return materials;

    std::string line;
    std::string currentMaterial;

    while (std::getline(file, line))
    {
        std::istringstream stream(line);
        std::string command;
        stream >> command;

        if (command == "newmtl")
        {
            stream >> currentMaterial;
        }
        else if (command == "Kd")
        {
            float r, g, b;

            if (stream >> r >> g >> b)
            {
                materials[currentMaterial] =
                    XMFLOAT4(r, g, b, 1.0f);
            }
        }
    }

    return materials;
}

static bool LoadOBJ(
    const std::string& objPath,
    const std::string& mtlPath,
    Mesh& mesh)
{
    std::ifstream file(objPath);

    if (!file.is_open())
    {
        ShowError(
            L"Не удалось открыть модель:\n" +
            std::wstring(objPath.begin(), objPath.end())
        );

        return false;
    }

    auto materials = LoadMaterials(mtlPath);

    std::vector<XMFLOAT3> positions;
    std::vector<Vertex> vertices;

    XMFLOAT4 currentColor(0.75f, 0.75f, 0.75f, 1.0f);

    std::string line;

    while (std::getline(file, line))
    {
        std::istringstream stream(line);
        std::string command;
        stream >> command;

        if (command.empty() || command[0] == '#')
            continue;

        if (command == "v")
        {
            XMFLOAT3 p;

            if (stream >> p.x >> p.y >> p.z)
                positions.push_back(p);
        }
        else if (command == "usemtl")
        {
            std::string materialName;
            stream >> materialName;

            auto it = materials.find(materialName);

            if (it != materials.end())
                currentColor = it->second;
        }
        else if (command == "f")
        {
            std::vector<int> face;
            std::string token;

            while (stream >> token)
            {
                int index = ParseIndex(token);

                if (index < 0)
                    index = static_cast<int>(positions.size()) + index + 1;

                face.push_back(index - 1);
            }

            if (face.size() < 3)
                continue;

            for (size_t i = 1; i + 1 < face.size(); ++i)
            {
                int indices[3] =
                {
                    face[0],
                    face[i],
                    face[i + 1]
                };

                if (indices[0] < 0 || indices[1] < 0 ||
                    indices[2] < 0 ||
                    indices[0] >= static_cast<int>(positions.size()) ||
                    indices[1] >= static_cast<int>(positions.size()) ||
                    indices[2] >= static_cast<int>(positions.size()))
                {
                    continue;
                }

                XMFLOAT3 a = positions[indices[0]];
                XMFLOAT3 b = positions[indices[1]];
                XMFLOAT3 c = positions[indices[2]];

                XMFLOAT3 normal = CalculateNormal(a, b, c);

                vertices.push_back({ a, normal, currentColor });
                vertices.push_back({ b, normal, currentColor });
                vertices.push_back({ c, normal, currentColor });
            }
        }
    }

    if (vertices.empty())
    {
        ShowError(L"В OBJ-файле нет корректных треугольников.");
        return false;
    }

    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = static_cast<UINT>(
        vertices.size() * sizeof(Vertex)
        );
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;

    D3D11_SUBRESOURCE_DATA data = {};
    data.pSysMem = vertices.data();

    if (FAILED(g_device->CreateBuffer(
        &desc,
        &data,
        &mesh.vertexBuffer)))
    {
        ShowError(L"Не удалось создать буфер 3D-модели.");
        return false;
    }

    mesh.vertexCount = static_cast<UINT>(vertices.size());

    return true;
}

static void UpdateCamera(float deltaTime)
{
    float movement = g_camera.speed * deltaTime;

    XMVECTOR forward = XMVectorSet(
        sinf(g_camera.yaw),
        0.0f,
        cosf(g_camera.yaw),
        0.0f
    );

    XMVECTOR right = XMVectorSet(
        cosf(g_camera.yaw),
        0.0f,
        -sinf(g_camera.yaw),
        0.0f
    );

    XMVECTOR position = XMLoadFloat3(&g_camera.position);

    if (g_keys['W'])
        position += forward * movement;

    if (g_keys['S'])
        position -= forward * movement;

    if (g_keys['D'])
        position += right * movement;

    if (g_keys['A'])
        position -= right * movement;

    if (g_keys[VK_SPACE])
        position += XMVectorSet(0, movement, 0, 0);

    if (g_keys[VK_CONTROL])
        position -= XMVectorSet(0, movement, 0, 0);

    if (g_keys[VK_LEFT])
        g_camera.yaw -= deltaTime;

    if (g_keys[VK_RIGHT])
        g_camera.yaw += deltaTime;

    if (g_keys[VK_UP])
        g_camera.pitch = std::min(1.2f, g_camera.pitch + deltaTime);

    if (g_keys[VK_DOWN])
        g_camera.pitch = std::max(-1.2f, g_camera.pitch - deltaTime);

    XMStoreFloat3(&g_camera.position, position);
}

static void Render()
{
    if (!g_directXReady || !g_context || !g_renderTarget)
        return;

    const float clearColor[] =
    {
        0.40f, 0.70f, 0.91f, 1.0f
    };

    g_context->OMSetRenderTargets(
        1,
        g_renderTarget.GetAddressOf(),
        g_depthView.Get()
    );

    g_context->ClearRenderTargetView(
        g_renderTarget.Get(),
        clearColor
    );

    g_context->ClearDepthStencilView(
        g_depthView.Get(),
        D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL,
        1.0f,
        0
    );

    g_context->RSSetState(g_rasterizerState.Get());
    g_context->OMSetDepthStencilState(g_depthState.Get(), 0);

    D3D11_VIEWPORT viewport = {};
    viewport.Width = static_cast<float>(g_width);
    viewport.Height = static_cast<float>(g_height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;

    g_context->RSSetViewports(1, &viewport);

    g_context->IASetInputLayout(g_inputLayout.Get());
    g_context->IASetPrimitiveTopology(
        D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST
    );

    UINT stride = sizeof(Vertex);
    UINT offset = 0;

    ID3D11Buffer* buffer = g_cityMesh.vertexBuffer.Get();

    g_context->IASetVertexBuffers(
        0,
        1,
        &buffer,
        &stride,
        &offset
    );

    g_context->VSSetShader(g_vertexShader.Get(), nullptr, 0);
    g_context->PSSetShader(g_pixelShader.Get(), nullptr, 0);

    XMVECTOR cameraPosition = XMLoadFloat3(&g_camera.position);

    XMVECTOR direction = XMVectorSet(
        sinf(g_camera.yaw) * cosf(g_camera.pitch),
        sinf(g_camera.pitch),
        cosf(g_camera.yaw) * cosf(g_camera.pitch),
        0.0f
    );

    XMMATRIX view = XMMatrixLookToLH(
        cameraPosition,
        direction,
        XMVectorSet(0, 1, 0, 0)
    );

    XMMATRIX projection = XMMatrixPerspectiveFovLH(
        XMConvertToRadians(65.0f),
        static_cast<float>(g_width) / static_cast<float>(g_height),
        0.1f,
        1500.0f
    );

    XMMATRIX world = XMMatrixIdentity();
    XMMATRIX mvp = world * view * projection;

    SceneConstants constants = {};
    constants.mvp = XMMatrixTranspose(mvp);
    constants.world = XMMatrixTranspose(world);
    constants.lightDirection = XMFLOAT4(-0.4f, -1.0f, 0.3f, 0.0f);
    constants.ambientColor = XMFLOAT4(1.0f, 0.98f, 0.94f, 1.0f);

    g_context->UpdateSubresource(
        g_constantBuffer.Get(),
        0,
        nullptr,
        &constants,
        0,
        0
    );

    ID3D11Buffer* constantBuffer = g_constantBuffer.Get();

    g_context->VSSetConstantBuffers(
        0,
        1,
        &constantBuffer
    );

    g_context->PSSetConstantBuffers(
        0,
        1,
        &constantBuffer
    );

    g_context->Draw(g_cityMesh.vertexCount, 0);

    g_swapChain->Present(1, 0);
}

static LRESULT CALLBACK WindowProcedure(
    HWND window,
    UINT message,
    WPARAM wParam,
    LPARAM lParam)
{
    switch (message)
    {
    case WM_KEYDOWN:
        if (wParam < 256)
            g_keys[wParam] = true;

        if (wParam == VK_ESCAPE)
            PostQuitMessage(0);

        return 0;

    case WM_KEYUP:
        if (wParam < 256)
            g_keys[wParam] = false;

        return 0;

    case WM_SIZE:
        if (g_directXReady && wParam != SIZE_MINIMIZED)
        {
            UINT width = LOWORD(lParam);
            UINT height = HIWORD(lParam);

            if (width > 0 && height > 0)
                ResizeRenderTargets(width, height);
        }

        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(window, message, wParam, lParam);
}

static bool CreateGameWindow(HINSTANCE instance)
{
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WindowProcedure;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"GrandEngineWindow";

    if (!RegisterClassExW(&wc))
        return false;

    RECT rect = { 0, 0, 1280, 720 };

    AdjustWindowRect(
        &rect,
        WS_OVERLAPPEDWINDOW,
        FALSE
    );

    g_window = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"Grand Engine 0.4 - Grand City",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        rect.right - rect.left,
        rect.bottom - rect.top,
        nullptr,
        nullptr,
        instance,
        nullptr
    );

    if (!g_window)
        return false;

    ShowWindow(g_window, SW_SHOW);
    UpdateWindow(g_window);

    return true;
}

int WINAPI wWinMain(
    HINSTANCE instance,
    HINSTANCE,
    PWSTR,
    int)
{
    if (!CreateGameWindow(instance))
    {
        ShowError(L"Не удалось создать игровое окно.");
        return 1;
    }

    if (!InitializeDirectX(g_window))
    {
        ShowError(L"Не удалось инициализировать DirectX 11.");
        return 1;
    }

    if (!LoadOBJ(
        "Assets/Models/ViceCityBlock.obj",
        "Assets/Models/ViceCityBlock.mtl",
        g_cityMesh))
    {
        return 1;
    }

    QueryPerformanceFrequency(&g_frequency);
    QueryPerformanceCounter(&g_previousTime);

    MSG message = {};

    while (g_running)
    {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
                g_running = false;

            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        if (!g_running)
            break;

        LARGE_INTEGER currentTime;
        QueryPerformanceCounter(&currentTime);

        float deltaTime =
            static_cast<float>(
                currentTime.QuadPart - g_previousTime.QuadPart
                ) /
            static_cast<float>(g_frequency.QuadPart);

        g_previousTime = currentTime;
        deltaTime = std::min(deltaTime, 0.05f);

        UpdateCamera(deltaTime);
        Render();
    }

    if (g_context)
        g_context->ClearState();

    return 0;
}
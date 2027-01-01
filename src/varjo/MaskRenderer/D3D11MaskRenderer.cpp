#include "D3D11MaskRenderer.h"

#if !defined(_WIN32)

namespace srxr
{
std::unique_ptr<MaskRenderer> makeD3D11MaskRenderer() { return nullptr; }
}  // namespace srxr

#else

#include "GpuTimes.h"
#include "MaskFormats.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <vector>

namespace srxr
{
namespace
{
using Microsoft::WRL::ComPtr;

// Compiled once at session start (vs_4_0 / ps_4_0: any D3D10-class device or newer).
// clipFromMesh is row-major for column vectors, the layout MaskMath.h builds.
constexpr char kShaderSource[] = R"hlsl(
cbuffer MaskConstants : register(b0)
{
    row_major float4x4 clipFromMesh;
    row_major float4x4 clipFromTurned;
    float4 lineColor;
    float4 veil;
    uint firstTurning;
    uint3 unused;
};

struct MeshVertex
{
    float4 position : SV_Position;
    float alpha : MASKALPHA;
};

// Each vertex carries its shell's alpha (LayerMasks.h: 1 - real_world at the core,
// rising towards 1 across the soft rings). From firstTurning on they turn with the wheel;
// SV_VertexID of an indexed draw is the index.
MeshVertex VsMesh(float3 position : POSITION, float alpha : MASKALPHA, uint id : SV_VertexID)
{
    MeshVertex output;
    if (id >= firstTurning)
        output.position = mul(clipFromTurned, float4(position, 1.0));
    else
        output.position = mul(clipFromMesh, float4(position, 1.0));
    output.alpha = alpha;
    return output;
}

// One triangle that covers the whole viewport: (-1, 1), (3, 1), (-1, -3).
float4 VsFull(uint id : SV_VertexID) : SV_Position
{
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

// Only alpha reaches the target (colour write mask alpha); colour stays the game's.
// The mesh's alpha goes through blend op MIN, so the smallest alpha at a pixel wins.
float4 PsMask(MeshVertex input) : SV_Target { return float4(0.0, 0.0, 0.0, saturate(input.alpha)); }
float4 PsAlphaOne() : SV_Target { return float4(0.0, 0.0, 0.0, 1.0); }

// The outline view's line shells: opaque, colour written too.
float4 PsLine(MeshVertex input) : SV_Target { return float4(lineColor.rgb, 1.0); }

// The game's light: blended so that colour = colour * alpha + veil * (1 - alpha) and
// alpha = alpha + veil alpha * (1 - alpha), the veil being over the camera picture only.
float4 PsLight() : SV_Target { return veil; }
)hlsl";

// Queries in flight; a slot still busy skips that frame's sample. BOOTSTRAP: a fixed
// count until ConfigLoader (M4) brings diagnostics.json and its schema.
constexpr uint32_t kTimingSlots = 4;
constexpr size_t kSwapchainReserve = 16;

// The game's light is measured from kLightTiles x kLightTiles small squares spread over the
// area, copied to a texture the CPU reads once the copy is done: few enough pixels to cost
// next to nothing, and no game image needs to be readable by a shader.
constexpr uint32_t kLightTiles = 8;
constexpr uint32_t kLightTilePx = 2;
constexpr uint32_t kLightFrames = 4;  // at most one measurement in this many frames

struct SwapchainEntry {
    uint64_t key = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t arraySize = 1;
    uint32_t imageCount = 0;
    std::vector<ComPtr<ID3D11RenderTargetView>> views;  // imageCount * arraySize, image-major
    int64_t format = 0;                  // of the views
    uint32_t mipLevels = 1;
    ComPtr<ID3D11Texture2D> lightCopy;   // the squares; none: this swapchain's light isn't measured
    bool lightPending = false;           // a copy is on its way into it
};

// The constant buffer, as the shader lays it out.
struct MaskConstants {
    float clipFromMesh[16];
    float clipFromTurned[16];
    float lineColor[4];
    float veil[4];
    uint32_t firstTurning;
    uint32_t unused[3];
};
static_assert(sizeof(MaskConstants) % 16 == 0, "constant buffers come in 16-byte pieces");

struct TimingSlot {
    ComPtr<ID3D11Query> disjoint;
    ComPtr<ID3D11Query> begin;
    ComPtr<ID3D11Query> end;
    bool pending = false;
    bool upload = false;  // timed a mesh upload step, not a draw
};

// One copy of the mesh on the GPU. Two of them: the draws use one while a new mesh is
// uploaded into the other in steps; finishMeshUpload swaps them.
struct MeshSet {
    ComPtr<ID3D11Buffer> vertices;  // slot 0: three floats per vertex
    ComPtr<ID3D11Buffer> alphas;    // slot 1: one float per vertex
    ComPtr<ID3D11Buffer> indices;
    uint32_t indexCount = 0;        // 0: nothing to cut
    uint32_t coreIndexCount = 0;    // indices before this are core shells (both faces); then soft rings (front faces)
    uint32_t lineIndexCount = 0;    // the last indices: line shells (front faces, coloured, drawn first)
    float lineColor[3] = {};
    uint32_t firstTurning = 0;      // vertices from this one on turn with the steering wheel
};

// What the draws need to know of a mesh besides its buffers.
void useCounts(MeshSet& set, const MaskMeshData& mesh)
{
    set.indexCount = mesh.indexCount;
    set.coreIndexCount = coreIndicesOf(mesh);
    set.lineIndexCount = mesh.lineIndexCount;
    std::memcpy(set.lineColor, mesh.lineColor, sizeof(set.lineColor));
    set.firstTurning = mesh.vertexCount - mesh.turningVertexCount;
}

class D3D11MaskRenderer final : public MaskRenderer
{
public:
    ~D3D11MaskRenderer() override { endSession(); }

    bool startSession(const MaskSessionDesc& desc, MaskRendererError& error) override;
    bool addSwapchain(uint64_t key, const MaskSwapchainDesc& desc, void* const* textures, uint32_t textureCount, MaskRendererError& error) override;
    void removeSwapchain(uint64_t key) override;
    bool draw(uint64_t key, uint32_t imageIndex, const MaskEyeDraw* eyes, uint32_t eyeCount, MaskRendererError& error) override;
    bool updateMesh(const MaskMeshData& mesh, MaskRendererError& error) override;
    bool beginMeshUpload(const MaskMeshData& mesh, MaskRendererError& error) override;
    MaskUploadStep stepMeshUpload(uint32_t byteBudget, MaskRendererError& error) override;
    bool finishMeshUpload(MaskRendererError& error) override;
    bool startHands(const uint32_t* indices, uint32_t indexCount, uint32_t vertexCapacity, MaskRendererError& error) override;
    bool updateHands(const MaskMeshData& mesh, MaskRendererError& error) override;
    bool canLight() const override { return m_started; }
    void setLight(const MaskLight& light) override;
    bool takeLight(float rgb[3]) override;
    void takeTiming(MaskTiming& timing) override;
    uint64_t allocatedBytes() const override { return m_bufferBytes; }
    void endSession() override;

private:
    bool compile(pD3DCompile compileFn, const char* entry, const char* target, ComPtr<ID3DBlob>& code, MaskRendererError& error);
    void collectTiming();
    TimingSlot* takeSlot();
    void copyLight(SwapchainEntry& entry, uint32_t imageIndex, const MaskEyeDraw& eye);
    void readLight(SwapchainEntry& entry);
    // A DEFAULT-usage buffer of capacityBytes holding usedBytes of data (nullptr: zeros)
    // and zeros after them. Session start only (it may allocate the padding).
    bool makeMeshBuffer(UINT bindFlags, const void* data, size_t usedBytes, size_t capacityBytes, ComPtr<ID3D11Buffer>& buffer, const char* what,
        MaskRendererError& error);

    ComPtr<ID3D11Device> m_device;
    ComPtr<ID3D11Device1> m_device1;
    ComPtr<ID3D11DeviceContext1> m_context;
    ComPtr<ID3DDeviceContextState> m_state;
    HMODULE m_compiler = nullptr;

    ComPtr<ID3D11VertexShader> m_vsMesh;
    ComPtr<ID3D11VertexShader> m_vsFull;
    ComPtr<ID3D11PixelShader> m_psMask;
    ComPtr<ID3D11PixelShader> m_psOne;
    ComPtr<ID3D11PixelShader> m_psLine;
    ComPtr<ID3D11PixelShader> m_psLight;
    ComPtr<ID3D11InputLayout> m_layout;
    MeshSet m_sets[2];
    uint32_t m_active = 0;  // the set the draws use
    MeshSet m_hands;  // vertices and alphas are rewritten every frame; indexCount 0: none
    uint32_t m_handVertexCapacity = 0;
    uint32_t m_handIndexCapacity = 0;
    ComPtr<ID3D11Buffer> m_constants;
    ComPtr<ID3D11BlendState> m_blendReplace;  // force-alpha-one pass: alpha written as is
    ComPtr<ID3D11BlendState> m_blendLine;     // line shells: colour and alpha written as they are
    ComPtr<ID3D11BlendState> m_blendMin;      // mask mesh: alpha = min(mask, image)
    ComPtr<ID3D11BlendState> m_blendLight;    // the veil under the game's picture
    ComPtr<ID3D11RasterizerState> m_rasterizer;       // core shells and the full-rectangle pass: no culling
    ComPtr<ID3D11RasterizerState> m_rasterizerRings;  // soft rings: back faces culled
    ComPtr<ID3D11DepthStencilState> m_depth;
    uint32_t m_vertexCapacity = 0;  // what each set's buffers hold room for
    uint32_t m_indexCapacity = 0;
    bool m_forceAlphaOne = true;

    MaskLight m_light;
    uint32_t m_lightWait = 0;      // frames until the next measurement
    bool m_lightFrame = false;     // the next draw is its frame's first
    bool m_lightMeasured = false;  // m_lightRgb is new
    float m_lightRgb[3] = {};

    // The upload in progress into m_sets[1 - m_active] (beginMeshUpload). The arrays are
    // the caller's; it keeps them valid while it steps (MaskRenderer.h).
    bool m_uploading = false;
    bool m_uploadReady = false;
    MaskMeshData m_upload;
    uint32_t m_uploadStream = 0;  // 0 positions, 1 alphas, 2 indices, 3 done
    size_t m_uploadOffset = 0;    // bytes of that stream already copied
    bool m_started = false;

    std::vector<SwapchainEntry> m_swapchains;

    TimingSlot m_slots[kTimingSlots];
    uint32_t m_nextSlot = 0;
    bool m_timingAvailable = false;
    GpuTimes m_gpuTimes;
    uint64_t m_bufferBytes = 0;  // of every buffer made in this session
    uint32_t m_uploadGpuSamples = 0;
    double m_uploadGpuSumMs = 0.0;
    double m_uploadGpuMaxMs = 0.0;
};

bool D3D11MaskRenderer::compile(pD3DCompile compileFn, const char* entry, const char* target, ComPtr<ID3DBlob>& code, MaskRendererError& error)
{
    ComPtr<ID3DBlob> messages;
    const HRESULT hr = compileFn(kShaderSource, sizeof(kShaderSource) - 1, "SimRacingXR_Mask.hlsl", nullptr, nullptr, entry, target,
        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.ReleaseAndGetAddressOf(), messages.GetAddressOf());
    if (FAILED(hr)) {
        error.set("D3DCompile %s (%s) failed, hr 0x%08lX: %.100s", entry, target, static_cast<unsigned long>(hr),
            messages ? static_cast<const char*>(messages->GetBufferPointer()) : "");
        return false;
    }
    return true;
}

bool D3D11MaskRenderer::makeMeshBuffer(UINT bindFlags, const void* data, size_t usedBytes, size_t capacityBytes, ComPtr<ID3D11Buffer>& buffer,
    const char* what, MaskRendererError& error)
{
    std::vector<unsigned char> padded;  // session start only
    const void* initial = data;
    if (data == nullptr || usedBytes < capacityBytes) {
        padded.assign(capacityBytes, 0);
        if (data != nullptr && usedBytes > 0) {
            std::memcpy(padded.data(), data, usedBytes);
        }
        initial = padded.data();
    }
    D3D11_BUFFER_DESC desc = {};
    desc.Usage = D3D11_USAGE_DEFAULT;  // updateMesh rewrites it with UpdateSubresource
    desc.ByteWidth = static_cast<UINT>(capacityBytes);
    desc.BindFlags = bindFlags;
    const D3D11_SUBRESOURCE_DATA init = {initial, 0, 0};
    const HRESULT hr = m_device->CreateBuffer(&desc, &init, buffer.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        error.set("creating the mask %s buffer (%zu bytes) failed, hr 0x%08lX", what, capacityBytes, static_cast<unsigned long>(hr));
        return false;
    }
    m_bufferBytes += capacityBytes;
    return true;
}

bool D3D11MaskRenderer::startSession(const MaskSessionDesc& desc, MaskRendererError& error)
{
    endSession();
    auto fail = [this]() {
        endSession();
        return false;
    };

    if (desc.nativeDevice == nullptr) {
        error.set("no D3D11 device in the session's graphics binding");
        return false;
    }
    // The buffers hold the larger of the capacity and the initial mesh. An empty initial
    // mesh needs a capacity (a later mesh fills it).
    const uint32_t vertexCapacity = desc.vertexCapacity > desc.vertexCount ? desc.vertexCapacity : desc.vertexCount;
    const uint32_t indexCapacity = desc.indexCapacity > desc.indexCount ? desc.indexCapacity : desc.indexCount;
    const bool emptyMesh = desc.vertexCount == 0 && desc.indexCount == 0;
    const bool malformed = (desc.vertexCount == 0) != (desc.indexCount == 0) || desc.indexCount % 3 != 0 ||
        (desc.vertexCount > 0 && desc.positions == nullptr) || (desc.indexCount > 0 && desc.indices == nullptr);
    // A capacity is a room size, not a mesh: it need not be a multiple of 3 (only counts must).
    if (malformed || vertexCapacity == 0 || indexCapacity == 0 || (emptyMesh && (desc.vertexCapacity == 0 || desc.indexCapacity == 0))) {
        error.set("empty or malformed mask mesh (%u vertices, %u indices, capacity %u and %u)", desc.vertexCount, desc.indexCount, desc.vertexCapacity,
            desc.indexCapacity);
        return false;
    }
    // Byte sizes must fit a UINT ByteWidth (D3D11 caps buffers far lower anyway).
    if (static_cast<uint64_t>(vertexCapacity) * 3u * sizeof(float) > 0xFFFFFFFFull || static_cast<uint64_t>(indexCapacity) * sizeof(uint32_t) > 0xFFFFFFFFull) {
        error.set("mask mesh capacity too large (%u vertices, %u indices)", vertexCapacity, indexCapacity);
        return false;
    }
    {
        // The whole check (alphas, every index in range), once, at session start.
        std::vector<float> zeroAlphas;  // session start only: no alphas means all 0
        MaskMeshData initial;
        initial.positions = desc.positions;
        initial.vertexCount = desc.vertexCount;
        initial.indices = desc.indices;
        initial.indexCount = desc.indexCount;
        initial.alphas = desc.alphas;
        initial.coreIndexCount = desc.coreIndexCount;
        initial.lineIndexCount = desc.lineIndexCount;
        std::memcpy(initial.lineColor, desc.lineColor, sizeof(initial.lineColor));
        initial.turningVertexCount = desc.turningVertexCount;
        if (initial.alphas == nullptr && initial.vertexCount > 0) {
            zeroAlphas.assign(initial.vertexCount, 0.0f);
            initial.alphas = zeroAlphas.data();
        }
        if (!checkMaskMesh(initial, error)) {
            return false;
        }
        useCounts(m_sets[0], initial);
    }
    m_device = static_cast<ID3D11Device*>(desc.nativeDevice);  // ComPtr assignment adds a reference
    HRESULT hr = m_device.As(&m_device1);
    if (FAILED(hr)) {
        error.set("the game's device has no ID3D11Device1 (D3D11.1 needed), hr 0x%08lX", static_cast<unsigned long>(hr));
        return fail();
    }
    m_device1->GetImmediateContext1(m_context.GetAddressOf());
    if (!m_context) {
        error.set("no ID3D11DeviceContext1 immediate context");
        return fail();
    }
    const D3D_FEATURE_LEVEL level = m_device->GetFeatureLevel();
    if (level < D3D_FEATURE_LEVEL_10_0) {
        error.set("feature level 0x%X is below 10_0", static_cast<unsigned>(level));
        return fail();
    }

    // The renderer's own context state, so the game's bindings are never touched.
    const UINT stateFlags = (m_device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0 ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0;
    hr = m_device1->CreateDeviceContextState(stateFlags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, m_state.GetAddressOf());
    if (FAILED(hr)) {
        error.set("CreateDeviceContextState failed, hr 0x%08lX", static_cast<unsigned long>(hr));
        return fail();
    }

    // Shaders: d3dcompiler_47.dll ships with Windows 10 and 11.
    m_compiler = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (m_compiler == nullptr) {
        error.set("can't load d3dcompiler_47.dll from System32 (error %lu)", GetLastError());
        return fail();
    }
    const auto compileFn = reinterpret_cast<pD3DCompile>(GetProcAddress(m_compiler, "D3DCompile"));
    if (compileFn == nullptr) {
        error.set("d3dcompiler_47.dll has no D3DCompile");
        return fail();
    }
    ComPtr<ID3DBlob> vsMesh, vsFull, psMask, psOne, psLine, psLight;
    if (!compile(compileFn, "VsMesh", "vs_4_0", vsMesh, error) || !compile(compileFn, "VsFull", "vs_4_0", vsFull, error) ||
        !compile(compileFn, "PsMask", "ps_4_0", psMask, error) || !compile(compileFn, "PsAlphaOne", "ps_4_0", psOne, error) ||
        !compile(compileFn, "PsLine", "ps_4_0", psLine, error) || !compile(compileFn, "PsLight", "ps_4_0", psLight, error)) {
        return fail();
    }
    if (FAILED(hr = m_device->CreateVertexShader(vsMesh->GetBufferPointer(), vsMesh->GetBufferSize(), nullptr, m_vsMesh.GetAddressOf())) ||
        FAILED(hr = m_device->CreateVertexShader(vsFull->GetBufferPointer(), vsFull->GetBufferSize(), nullptr, m_vsFull.GetAddressOf())) ||
        FAILED(hr = m_device->CreatePixelShader(psMask->GetBufferPointer(), psMask->GetBufferSize(), nullptr, m_psMask.GetAddressOf())) ||
        FAILED(hr = m_device->CreatePixelShader(psOne->GetBufferPointer(), psOne->GetBufferSize(), nullptr, m_psOne.GetAddressOf())) ||
        FAILED(hr = m_device->CreatePixelShader(psLine->GetBufferPointer(), psLine->GetBufferSize(), nullptr, m_psLine.GetAddressOf())) ||
        FAILED(hr = m_device->CreatePixelShader(psLight->GetBufferPointer(), psLight->GetBufferSize(), nullptr, m_psLight.GetAddressOf()))) {
        error.set("creating the mask shaders failed, hr 0x%08lX", static_cast<unsigned long>(hr));
        return fail();
    }
    const D3D11_INPUT_ELEMENT_DESC elements[2] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"MASKALPHA", 0, DXGI_FORMAT_R32_FLOAT, 1, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(hr = m_device->CreateInputLayout(elements, 2, vsMesh->GetBufferPointer(), vsMesh->GetBufferSize(), m_layout.GetAddressOf()))) {
        error.set("CreateInputLayout failed, hr 0x%08lX", static_cast<unsigned long>(hr));
        return fail();
    }

    // The mesh, uploaded with the buffers' creation (a device call, safe off the render
    // thread). The masks don't move: their anchor goes into the matrix. Two sets, each
    // at capacity: set 0 holds the initial mesh, set 1 takes the next one in steps
    // (beginMeshUpload) while the draws keep using set 0, so a new mesh never needs a
    // resource created or more than a byte budget copied in one frame. The alphas are a
    // second vertex stream; all 0 (the M3 hole) when the desc has none.
    for (uint32_t k = 0; k < 2; ++k) {
        const bool initial = k == 0;
        MeshSet& set = m_sets[k];
        if (!makeMeshBuffer(D3D11_BIND_VERTEX_BUFFER, initial ? desc.positions : nullptr,
                initial ? static_cast<size_t>(desc.vertexCount) * 3 * sizeof(float) : 0, static_cast<size_t>(vertexCapacity) * 3 * sizeof(float),
                set.vertices, "vertex", error) ||
            !makeMeshBuffer(D3D11_BIND_VERTEX_BUFFER, initial ? desc.alphas : nullptr, initial ? static_cast<size_t>(desc.vertexCount) * sizeof(float) : 0,
                static_cast<size_t>(vertexCapacity) * sizeof(float), set.alphas, "alpha", error) ||
            !makeMeshBuffer(D3D11_BIND_INDEX_BUFFER, initial ? desc.indices : nullptr,
                initial ? static_cast<size_t>(desc.indexCount) * sizeof(uint32_t) : 0, static_cast<size_t>(indexCapacity) * sizeof(uint32_t), set.indices,
                "index", error)) {
            return fail();
        }
    }
    m_active = 0;
    D3D11_BUFFER_DESC buffer = {};
    buffer.Usage = D3D11_USAGE_DEFAULT;
    buffer.ByteWidth = sizeof(MaskConstants);
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(hr = m_device->CreateBuffer(&buffer, nullptr, m_constants.GetAddressOf()))) {
        error.set("creating the mask constant buffer failed, hr 0x%08lX", static_cast<unsigned long>(hr));
        return fail();
    }
    m_bufferBytes += sizeof(MaskConstants);

    D3D11_BLEND_DESC blendReplace = {};
    blendReplace.RenderTarget[0].BlendEnable = FALSE;
    blendReplace.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA;
    D3D11_BLEND_DESC blendLine = {};
    blendLine.RenderTarget[0].BlendEnable = FALSE;
    blendLine.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    // MIN on alpha (the factors are ignored for MIN, but must be valid): overlapping
    // shells and masks keep the smallest alpha whatever the draw order, and the mask
    // never raises the image's alpha. Colour is not written (write mask alpha only).
    D3D11_BLEND_DESC blendMin = {};
    blendMin.RenderTarget[0].BlendEnable = TRUE;
    blendMin.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    blendMin.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
    blendMin.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blendMin.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blendMin.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    blendMin.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MIN;
    blendMin.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA;
    D3D11_BLEND_DESC blendLight = {};
    blendLight.RenderTarget[0].BlendEnable = TRUE;
    blendLight.RenderTarget[0].SrcBlend = D3D11_BLEND_INV_DEST_ALPHA;
    blendLight.RenderTarget[0].DestBlend = D3D11_BLEND_DEST_ALPHA;
    blendLight.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blendLight.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_INV_DEST_ALPHA;
    blendLight.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    blendLight.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blendLight.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_RASTERIZER_DESC raster = {};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;  // the eye may be inside a mask's core; both faces carry the same alpha
    raster.DepthClipEnable = FALSE;     // no near or far plane cuts a hole into the mask
    raster.ScissorEnable = TRUE;        // never outside the eye's rectangle
    // Soft rings: back faces culled. MaskGeometry winds every triangle counter-clockwise
    // seen from outside, and clipFromMesh doesn't mirror, so an outside face is
    // counter-clockwise on the render target. From outside a closed shell its front faces
    // cover exactly its silhouette (every ray into it enters through one), so culling
    // changes nothing there; from inside a ring the faces around the eye are back faces
    // and drop out, so the ring no longer tints the whole view. (Had the winding been
    // the other way round, the back faces also cover the silhouette from outside: only
    // the inside case would be lost.) Core shells keep both faces: inside the core the
    // view must still be cut.
    D3D11_RASTERIZER_DESC rasterRings = raster;
    rasterRings.CullMode = D3D11_CULL_BACK;
    rasterRings.FrontCounterClockwise = TRUE;
    D3D11_DEPTH_STENCIL_DESC depth = {};
    depth.DepthEnable = FALSE;
    depth.StencilEnable = FALSE;
    if (FAILED(hr = m_device->CreateBlendState(&blendReplace, m_blendReplace.GetAddressOf())) ||
        FAILED(hr = m_device->CreateBlendState(&blendLine, m_blendLine.GetAddressOf())) ||
        FAILED(hr = m_device->CreateBlendState(&blendMin, m_blendMin.GetAddressOf())) ||
        FAILED(hr = m_device->CreateBlendState(&blendLight, m_blendLight.GetAddressOf())) ||
        FAILED(hr = m_device->CreateRasterizerState(&raster, m_rasterizer.GetAddressOf())) ||
        FAILED(hr = m_device->CreateRasterizerState(&rasterRings, m_rasterizerRings.GetAddressOf())) ||
        FAILED(hr = m_device->CreateDepthStencilState(&depth, m_depth.GetAddressOf()))) {
        error.set("creating the mask pipeline states failed, hr 0x%08lX", static_cast<unsigned long>(hr));
        return fail();
    }

    // GPU timing is optional: without queries the mask still draws.
    m_timingAvailable = true;
    for (TimingSlot& slot : m_slots) {
        D3D11_QUERY_DESC query = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        if (FAILED(m_device->CreateQuery(&query, slot.disjoint.GetAddressOf()))) {
            m_timingAvailable = false;
        }
        query.Query = D3D11_QUERY_TIMESTAMP;
        if (FAILED(m_device->CreateQuery(&query, slot.begin.GetAddressOf())) || FAILED(m_device->CreateQuery(&query, slot.end.GetAddressOf()))) {
            m_timingAvailable = false;
        }
    }

    m_vertexCapacity = vertexCapacity;
    m_indexCapacity = indexCapacity;
    m_forceAlphaOne = desc.forceAlphaOne;
    m_swapchains.reserve(kSwapchainReserve);
    m_started = true;
    return true;
}

bool D3D11MaskRenderer::addSwapchain(uint64_t key, const MaskSwapchainDesc& desc, void* const* textures, uint32_t textureCount, MaskRendererError& error)
{
    if (!m_started) {
        error.set("renderer not started");
        return false;
    }
    if (textures == nullptr || textureCount == 0) {
        error.set("swapchain has no images");
        return false;
    }
    if (desc.sampleCount > 1) {
        error.set("multisampled swapchain (%u samples) is not supported", desc.sampleCount);
        return false;
    }
    removeSwapchain(key);

    SwapchainEntry entry;
    entry.key = key;
    entry.imageCount = textureCount;
    for (uint32_t i = 0; i < textureCount; ++i) {
        auto* texture = static_cast<ID3D11Texture2D*>(textures[i]);
        if (texture == nullptr) {
            error.set("swapchain image %u is null", i);
            return false;
        }
        D3D11_TEXTURE2D_DESC td = {};
        texture->GetDesc(&td);
        if ((td.BindFlags & D3D11_BIND_RENDER_TARGET) == 0) {
            error.set("swapchain image %u has no render target binding", i);
            return false;
        }
        if (td.SampleDesc.Count > 1) {
            error.set("swapchain image %u is multisampled", i);
            return false;
        }
        const int64_t format = mask::renderTargetFormatFor(desc.format, static_cast<int64_t>(td.Format));
        if (format == 0) {
            error.set("swapchain format %lld (texture format %d) has no alpha channel the mask can write", static_cast<long long>(desc.format),
                static_cast<int>(td.Format));
            return false;
        }
        UINT support = 0;
        if (FAILED(m_device->CheckFormatSupport(static_cast<DXGI_FORMAT>(format), &support)) || (support & D3D11_FORMAT_SUPPORT_BLENDABLE) == 0) {
            error.set("swapchain view format %lld can't be blended on this device (the mask needs blend op MIN)", static_cast<long long>(format));
            return false;
        }
        if (i == 0) {
            entry.width = td.Width;
            entry.height = td.Height;
            entry.arraySize = td.ArraySize > 0 ? td.ArraySize : 1;
            entry.format = format;
            entry.mipLevels = td.MipLevels > 0 ? td.MipLevels : 1;
            D3D11_TEXTURE2D_DESC copy = {};
            copy.Width = copy.Height = kLightTiles * kLightTilePx;
            copy.MipLevels = copy.ArraySize = 1;
            copy.Format = td.Format;
            copy.SampleDesc.Count = 1;
            copy.Usage = D3D11_USAGE_STAGING;
            copy.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(m_device->CreateTexture2D(&copy, nullptr, entry.lightCopy.GetAddressOf()))) {
                entry.lightCopy.Reset();  // the masks work without it, unshaded
            }
            entry.views.resize(static_cast<size_t>(textureCount) * entry.arraySize);
        } else if (td.Width != entry.width || td.Height != entry.height || td.ArraySize != entry.arraySize) {
            error.set("swapchain image %u differs in size from image 0", i);
            return false;
        }
        for (uint32_t slice = 0; slice < entry.arraySize; ++slice) {
            D3D11_RENDER_TARGET_VIEW_DESC rtv = {};
            rtv.Format = static_cast<DXGI_FORMAT>(format);
            if (td.ArraySize > 1) {
                rtv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
                rtv.Texture2DArray.MipSlice = 0;
                rtv.Texture2DArray.FirstArraySlice = slice;
                rtv.Texture2DArray.ArraySize = 1;
            } else {
                rtv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                rtv.Texture2D.MipSlice = 0;
            }
            const HRESULT hr = m_device->CreateRenderTargetView(texture, &rtv, entry.views[static_cast<size_t>(i) * entry.arraySize + slice].GetAddressOf());
            if (FAILED(hr)) {
                error.set("CreateRenderTargetView for image %u slice %u (format %lld) failed, hr 0x%08lX", i, slice, static_cast<long long>(format),
                    static_cast<unsigned long>(hr));
                return false;
            }
        }
    }
    m_swapchains.push_back(std::move(entry));
    return true;
}

void D3D11MaskRenderer::removeSwapchain(uint64_t key)
{
    for (auto it = m_swapchains.begin(); it != m_swapchains.end(); ++it) {
        if (it->key == key) {
            m_swapchains.erase(it);
            return;
        }
    }
}

void D3D11MaskRenderer::collectTiming()
{
    for (TimingSlot& slot : m_slots) {
        if (!slot.pending) {
            continue;
        }
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
        UINT64 begin = 0;
        UINT64 end = 0;
        if (m_context->GetData(slot.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            m_context->GetData(slot.begin.Get(), &begin, sizeof(begin), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            m_context->GetData(slot.end.Get(), &end, sizeof(end), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
            continue;  // not ready yet
        }
        slot.pending = false;
        if (disjoint.Disjoint || disjoint.Frequency == 0 || end < begin) {
            continue;
        }
        const double ms = static_cast<double>(end - begin) * 1000.0 / static_cast<double>(disjoint.Frequency);
        if (slot.upload) {
            ++m_uploadGpuSamples;
            m_uploadGpuSumMs += ms;
            m_uploadGpuMaxMs = ms > m_uploadGpuMaxMs ? ms : m_uploadGpuMaxMs;
        } else {
            m_gpuTimes.add(ms);
        }
    }
}

TimingSlot* D3D11MaskRenderer::takeSlot()
{
    collectTiming();
    if (!m_timingAvailable || m_slots[m_nextSlot].pending) {
        return nullptr;  // a slot still in flight: this sample is skipped
    }
    TimingSlot* slot = &m_slots[m_nextSlot];
    m_nextSlot = (m_nextSlot + 1) % kTimingSlots;
    return slot;
}

bool D3D11MaskRenderer::draw(uint64_t key, uint32_t imageIndex, const MaskEyeDraw* eyes, uint32_t eyeCount, MaskRendererError& error)
{
    if (!m_started) {
        error.set("renderer not started");
        return false;
    }
    const HRESULT removed = m_device->GetDeviceRemovedReason();
    if (removed != S_OK) {
        error.set("the D3D11 device was removed, reason 0x%08lX", static_cast<unsigned long>(removed));
        return false;
    }
    SwapchainEntry* entry = nullptr;
    for (SwapchainEntry& candidate : m_swapchains) {
        if (candidate.key == key) {
            entry = &candidate;
            break;
        }
    }
    if (entry == nullptr) {
        error.set("swapchain not registered with the mask renderer");
        return false;
    }
    if (imageIndex >= entry->imageCount) {
        error.set("image index %u out of range (%u images)", imageIndex, entry->imageCount);
        return false;
    }
    if (eyes == nullptr || eyeCount == 0) {
        return true;
    }
    for (uint32_t e = 0; e < eyeCount; ++e) {
        const MaskEyeDraw& eye = eyes[e];
        if (eye.arraySlice >= entry->arraySize) {
            error.set("array slice %u out of range (%u slices)", eye.arraySlice, entry->arraySize);
            return false;
        }
        if (eye.x < 0 || eye.y < 0 || eye.width <= 0 || eye.height <= 0 || static_cast<uint32_t>(eye.x) + static_cast<uint32_t>(eye.width) > entry->width ||
            static_cast<uint32_t>(eye.y) + static_cast<uint32_t>(eye.height) > entry->height) {
            error.set("eye rectangle %d,%d %dx%d outside the %ux%u image", eye.x, eye.y, eye.width, eye.height, entry->width, entry->height);
            return false;
        }
    }

    TimingSlot* slot = takeSlot();
    if (slot != nullptr) {
        slot->upload = false;
    }
    const MeshSet& mesh = m_sets[m_active];

    // Gives the game its state back however this function is left, a fault in it included.
    struct GameState {
        explicit GameState(ID3D11DeviceContext1* c) : context(c) {}
        ~GameState()
        {
            if (!state) {
                return;  // never taken
            }
            try {
                context->OMSetRenderTargets(0, nullptr, nullptr);  // the renderer's state doesn't keep the game's image
                context->SwapDeviceContextState(state.Get(), nullptr);
            } catch (...) {
                // A second fault, in the driver: nothing more can be given back.
            }
        }
        GameState(const GameState&) = delete;
        GameState& operator=(const GameState&) = delete;
        ID3D11DeviceContext1* context;
        ComPtr<ID3DDeviceContextState> state;
    };
    GameState game(m_context.Get());
    m_context->SwapDeviceContextState(m_state.Get(), game.state.GetAddressOf());
    if (slot != nullptr) {
        m_context->Begin(slot->disjoint.Get());
        m_context->End(slot->begin.Get());
    }

    if (m_light.on) {  // before anything is drawn into the game's picture
        readLight(*entry);
        if (m_lightFrame) {
            m_lightFrame = false;
            m_lightWait -= m_lightWait > 0 ? 1u : 0u;
            if (m_lightWait == 0 && entry->lightCopy && !entry->lightPending) {
                copyLight(*entry, imageIndex, eyes[0]);
            }
        }
    }

    const UINT strides[2] = {static_cast<UINT>(3 * sizeof(float)), static_cast<UINT>(sizeof(float))};
    const UINT offsets[2] = {0, 0};
    ID3D11Buffer* vertexBuffers[2] = {mesh.vertices.Get(), mesh.alphas.Get()};
    ID3D11Buffer* constants = m_constants.Get();
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->IASetIndexBuffer(mesh.indices.Get(), DXGI_FORMAT_R32_UINT, 0);
    m_context->VSSetConstantBuffers(0, 1, &constants);
    m_context->PSSetConstantBuffers(0, 1, &constants);
    m_context->RSSetState(m_rasterizer.Get());
    const float blendFactor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    m_context->OMSetDepthStencilState(m_depth.Get(), 0);

    for (uint32_t e = 0; e < eyeCount; ++e) {
        const MaskEyeDraw& eye = eyes[e];
        ID3D11RenderTargetView* target = entry->views[static_cast<size_t>(imageIndex) * entry->arraySize + eye.arraySlice].Get();
        m_context->OMSetRenderTargets(1, &target, nullptr);
        const D3D11_VIEWPORT viewport = {static_cast<float>(eye.x), static_cast<float>(eye.y), static_cast<float>(eye.width),
            static_cast<float>(eye.height), 0.0f, 1.0f};
        const D3D11_RECT scissor = {eye.x, eye.y, eye.x + eye.width, eye.y + eye.height};
        m_context->RSSetViewports(1, &viewport);
        m_context->RSSetScissorRects(1, &scissor);
        m_context->RSSetState(m_rasterizer.Get());  // no culling (the previous eye may have left the rings' state)

        if (m_forceAlphaOne) {
            m_context->OMSetBlendState(m_blendReplace.Get(), blendFactor, 0xFFFFFFFFu);
            m_context->IASetInputLayout(nullptr);
            m_context->VSSetShader(m_vsFull.Get(), nullptr, 0);
            m_context->PSSetShader(m_psOne.Get(), nullptr, 0);
            m_context->Draw(3, 0);
        }
        MaskConstants values = {};
        std::memcpy(values.clipFromMesh, eye.clipFromMesh, sizeof(values.clipFromMesh));
        std::memcpy(values.clipFromTurned, eye.clipFromTurned, sizeof(values.clipFromTurned));
        values.firstTurning = mesh.firstTurning;
        std::memcpy(values.lineColor, mesh.lineColor, sizeof(mesh.lineColor));
        std::memcpy(values.veil, m_light.veil, sizeof(values.veil));
        m_context->UpdateSubresource(m_constants.Get(), 0, nullptr, &values, 0, 0);
        if (mesh.indexCount > 0) {  // an empty mesh cuts nothing
            m_context->IASetInputLayout(m_layout.Get());
            m_context->IASetVertexBuffers(0, 2, vertexBuffers, strides, offsets);
            m_context->VSSetShader(m_vsMesh.Get(), nullptr, 0);
            if (mesh.lineIndexCount > 0) {  // the outline view: lines first, then the cores cut their insides out
                m_context->RSSetState(m_rasterizerRings.Get());
                m_context->OMSetBlendState(m_blendLine.Get(), blendFactor, 0xFFFFFFFFu);
                m_context->PSSetShader(m_psLine.Get(), nullptr, 0);
                m_context->DrawIndexed(mesh.lineIndexCount, mesh.indexCount - mesh.lineIndexCount, 0);
                m_context->RSSetState(m_rasterizer.Get());
            }
            m_context->OMSetBlendState(m_blendMin.Get(), blendFactor, 0xFFFFFFFFu);
            m_context->PSSetShader(m_psMask.Get(), nullptr, 0);
            m_context->DrawIndexed(mesh.coreIndexCount, 0, 0);  // core shells, both faces
            const uint32_t ringIndexCount = mesh.indexCount - mesh.lineIndexCount - mesh.coreIndexCount;
            if (ringIndexCount > 0) {
                m_context->RSSetState(m_rasterizerRings.Get());
                m_context->DrawIndexed(ringIndexCount, mesh.coreIndexCount, 0);  // soft rings, front faces
            }
        }
        if (m_hands.indexCount > 0) {
            std::memcpy(values.clipFromMesh, eye.clipFromHands, sizeof(values.clipFromMesh));
            values.firstTurning = UINT32_MAX;
            m_context->UpdateSubresource(m_constants.Get(), 0, nullptr, &values, 0, 0);
            ID3D11Buffer* handBuffers[2] = {m_hands.vertices.Get(), m_hands.alphas.Get()};
            m_context->IASetInputLayout(m_layout.Get());
            m_context->IASetVertexBuffers(0, 2, handBuffers, strides, offsets);
            m_context->IASetIndexBuffer(m_hands.indices.Get(), DXGI_FORMAT_R32_UINT, 0);
            m_context->VSSetShader(m_vsMesh.Get(), nullptr, 0);
            m_context->PSSetShader(m_psMask.Get(), nullptr, 0);
            m_context->OMSetBlendState(m_blendMin.Get(), blendFactor, 0xFFFFFFFFu);
            m_context->RSSetState(m_rasterizer.Get());
            m_context->DrawIndexed(m_hands.coreIndexCount, 0, 0);
            if (m_hands.indexCount > m_hands.coreIndexCount) {
                m_context->RSSetState(m_rasterizerRings.Get());
                m_context->DrawIndexed(m_hands.indexCount - m_hands.coreIndexCount, m_hands.coreIndexCount, 0);
            }
            m_context->IASetIndexBuffer(mesh.indices.Get(), DXGI_FORMAT_R32_UINT, 0);  // the next eye's first mesh
        }
        if (m_light.on) {  // without a shade too: the image is submitted as premultiplied
            m_context->RSSetState(m_rasterizer.Get());
            m_context->OMSetBlendState(m_blendLight.Get(), blendFactor, 0xFFFFFFFFu);
            m_context->IASetInputLayout(nullptr);
            m_context->VSSetShader(m_vsFull.Get(), nullptr, 0);
            m_context->PSSetShader(m_psLight.Get(), nullptr, 0);
            m_context->Draw(3, 0);
        }
    }

    // Unbind the game's image from the renderer's state before handing the game its state back.
    m_context->OMSetRenderTargets(0, nullptr, nullptr);
    if (slot != nullptr) {
        m_context->End(slot->end.Get());
        m_context->End(slot->disjoint.Get());
        slot->pending = true;
    }
    return true;  // game gives the state back
}

void D3D11MaskRenderer::setLight(const MaskLight& light)
{
    m_light = light;
    m_lightFrame = true;
}

bool D3D11MaskRenderer::takeLight(float rgb[3])
{
    if (!m_lightMeasured) {
        return false;
    }
    m_lightMeasured = false;
    std::memcpy(rgb, m_lightRgb, sizeof(m_lightRgb));
    return true;
}

void D3D11MaskRenderer::copyLight(SwapchainEntry& entry, uint32_t imageIndex, const MaskEyeDraw& eye)
{
    ComPtr<ID3D11Resource> image;
    entry.views[static_cast<size_t>(imageIndex) * entry.arraySize + eye.arraySlice]->GetResource(image.GetAddressOf());
    const float left = m_light.area[0] * static_cast<float>(eye.width), top = m_light.area[1] * static_cast<float>(eye.height);
    const float stepX = (m_light.area[2] - m_light.area[0]) * static_cast<float>(eye.width) / kLightTiles;
    const float stepY = (m_light.area[3] - m_light.area[1]) * static_cast<float>(eye.height) / kLightTiles;
    if (eye.width < static_cast<int32_t>(kLightTilePx) || eye.height < static_cast<int32_t>(kLightTilePx)) {
        return;
    }
    const auto at = [](float from, float step, uint32_t i, int32_t size) {  // the middle of step i, inside the eye
        const int32_t px = static_cast<int32_t>(from + step * (static_cast<float>(i) + 0.5f));
        const int32_t last = size - static_cast<int32_t>(kLightTilePx);
        return static_cast<UINT>(px < 0 ? 0 : px > last ? last : px);
    };
    const UINT source = D3D11CalcSubresource(0, eye.arraySlice, entry.mipLevels);
    for (uint32_t y = 0; y < kLightTiles; ++y) {
        for (uint32_t x = 0; x < kLightTiles; ++x) {
            const UINT px = static_cast<UINT>(eye.x) + at(left, stepX, x, eye.width), py = static_cast<UINT>(eye.y) + at(top, stepY, y, eye.height);
            const D3D11_BOX box = {px, py, 0, px + kLightTilePx, py + kLightTilePx, 1};
            m_context->CopySubresourceRegion(entry.lightCopy.Get(), 0, x * kLightTilePx, y * kLightTilePx, 0, image.Get(), source, &box);
        }
    }
    entry.lightPending = true;
    m_lightWait = kLightFrames;
}

void D3D11MaskRenderer::readLight(SwapchainEntry& entry)
{
    if (!entry.lightPending) {
        return;
    }
    D3D11_MAPPED_SUBRESOURCE from = {};
    const HRESULT hr = m_context->Map(entry.lightCopy.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &from);
    if (hr == DXGI_ERROR_WAS_STILL_DRAWING) {
        return;
    }
    entry.lightPending = false;
    if (FAILED(hr)) {
        return;
    }
    const uint32_t bytes = mask::texelBytes(entry.format);
    float sum[3] = {};
    uint32_t count = 0;
    for (uint32_t y = 0; y < kLightTiles * kLightTilePx; ++y) {
        const auto* row = static_cast<const unsigned char*>(from.pData) + static_cast<size_t>(y) * from.RowPitch;
        for (uint32_t x = 0; x < kLightTiles * kLightTilePx; ++x) {
            float rgb[3];
            if (mask::linearColour(entry.format, row + static_cast<size_t>(x) * bytes, rgb)) {
                sum[0] += rgb[0];
                sum[1] += rgb[1];
                sum[2] += rgb[2];
                ++count;
            }
        }
    }
    m_context->Unmap(entry.lightCopy.Get(), 0);
    if (count > 0) {
        for (int c = 0; c < 3; ++c) {
            m_lightRgb[c] = sum[c] / static_cast<float>(count);
        }
        m_lightMeasured = true;
    }
}

bool D3D11MaskRenderer::updateMesh(const MaskMeshData& mesh, MaskRendererError& error)
{
    // All at once: the full check, then the chunked path with no budget.
    if (!m_started) {
        error.set("renderer not started");
        return false;
    }
    if (!checkMaskMesh(mesh, error) || !beginMeshUpload(mesh, error)) {
        return false;
    }
    if (stepMeshUpload(0, error) != MaskUploadStep::Ready) {
        m_uploading = false;
        return false;
    }
    return finishMeshUpload(error);
}

bool D3D11MaskRenderer::beginMeshUpload(const MaskMeshData& mesh, MaskRendererError& error)
{
    m_uploading = false;  // any upload in progress is dropped
    m_uploadReady = false;
    if (!m_started) {
        error.set("renderer not started");
        return false;
    }
    if (mesh.vertexCount > m_vertexCapacity || mesh.indexCount > m_indexCapacity) {
        error.set("mask mesh of %u vertices and %u indices exceeds the capacity of %u and %u", mesh.vertexCount, mesh.indexCount, m_vertexCapacity,
            m_indexCapacity);
        return false;
    }
    // Counts and arrays only: the contents were checked where the mesh was built.
    if (!checkMaskMeshCounts(mesh, error)) {
        return false;
    }
    m_upload = mesh;
    m_uploadStream = 0;
    m_uploadOffset = 0;
    m_uploading = true;
    return true;
}

MaskUploadStep D3D11MaskRenderer::stepMeshUpload(uint32_t byteBudget, MaskRendererError& error)
{
    if (!m_started || !m_uploading) {
        error.set("no mask mesh upload in progress");
        return MaskUploadStep::Failed;
    }
    if (m_uploadReady) {
        return MaskUploadStep::Ready;
    }
    // Whole 16-byte pieces while bytes are left over (only the end of a stream is shorter).
    constexpr size_t kPiece = 16;
    size_t budget = byteBudget == 0 ? SIZE_MAX : (byteBudget < kPiece ? kPiece : byteBudget - byteBudget % kPiece);
    TimingSlot* slot = takeSlot();
    if (slot != nullptr) {
        slot->upload = true;
        m_context->Begin(slot->disjoint.Get());
        m_context->End(slot->begin.Get());
    }
    MeshSet& target = m_sets[1 - m_active];
    while (budget > 0 && m_uploadStream < 3) {
        const void* source = nullptr;
        size_t total = 0;
        ID3D11Buffer* buffer = nullptr;
        if (m_uploadStream == 0) {
            source = m_upload.positions;
            total = static_cast<size_t>(m_upload.vertexCount) * 3 * sizeof(float);
            buffer = target.vertices.Get();
        } else if (m_uploadStream == 1) {
            source = m_upload.alphas;
            total = static_cast<size_t>(m_upload.vertexCount) * sizeof(float);
            buffer = target.alphas.Get();
        } else {
            source = m_upload.indices;
            total = static_cast<size_t>(m_upload.indexCount) * sizeof(uint32_t);
            buffer = target.indices.Get();
        }
        const size_t left = total - m_uploadOffset;
        if (left == 0) {
            ++m_uploadStream;
            m_uploadOffset = 0;
            continue;
        }
        const size_t bytes = left < budget ? left : budget;
        // D3D11_BOX: left, top, front, right, bottom, back (bytes along x for a buffer).
        // Immediate context, render thread: the copy is ordered before the next draw.
        const D3D11_BOX box = {static_cast<UINT>(m_uploadOffset), 0, 0, static_cast<UINT>(m_uploadOffset + bytes), 1, 1};
        m_context->UpdateSubresource(buffer, 0, &box, static_cast<const unsigned char*>(source) + m_uploadOffset, 0, 0);
        m_uploadOffset += bytes;
        budget -= bytes;
    }
    if (slot != nullptr) {
        m_context->End(slot->end.Get());
        m_context->End(slot->disjoint.Get());
        slot->pending = true;
    }
    if (m_uploadStream < 3) {
        return MaskUploadStep::InProgress;
    }
    m_uploadReady = true;
    return MaskUploadStep::Ready;
}

bool D3D11MaskRenderer::finishMeshUpload(MaskRendererError& error)
{
    if (!m_started || !m_uploading || !m_uploadReady) {
        error.set("the mask mesh upload is not complete");
        return false;
    }
    m_active = 1 - m_active;
    useCounts(m_sets[m_active], m_upload);
    m_uploading = false;
    m_uploadReady = false;
    m_upload = MaskMeshData{};
    return true;
}

bool D3D11MaskRenderer::startHands(const uint32_t* indices, uint32_t indexCount, uint32_t vertexCapacity, MaskRendererError& error)
{
    m_hands = MeshSet{};
    if (!m_started || indices == nullptr || indexCount == 0 || indexCount % 3 != 0 || vertexCapacity == 0) {
        error.set(m_started ? "malformed hand mesh" : "renderer not started");
        return false;
    }
    for (uint32_t i = 0; i < indexCount; ++i) {
        if (indices[i] >= vertexCapacity) {
            error.set("hand index %u is %u, not below the %u vertices", i, indices[i], vertexCapacity);
            return false;
        }
    }
    const size_t indexBytes = static_cast<size_t>(indexCount) * sizeof(uint32_t);
    if (!makeMeshBuffer(D3D11_BIND_INDEX_BUFFER, indices, indexBytes, indexBytes, m_hands.indices, "hand index", error)) {
        return false;
    }
    D3D11_BUFFER_DESC desc = {};
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.ByteWidth = static_cast<UINT>(vertexCapacity * 3 * sizeof(float));
    HRESULT hr = m_device->CreateBuffer(&desc, nullptr, m_hands.vertices.GetAddressOf());
    if (SUCCEEDED(hr)) {
        desc.ByteWidth = static_cast<UINT>(vertexCapacity * sizeof(float));
        hr = m_device->CreateBuffer(&desc, nullptr, m_hands.alphas.GetAddressOf());
    }
    if (FAILED(hr)) {
        error.set("creating the hand vertex buffers failed, hr 0x%08lX", static_cast<unsigned long>(hr));
        m_hands = MeshSet{};
        return false;
    }
    m_bufferBytes += static_cast<uint64_t>(vertexCapacity) * 4 * sizeof(float);
    m_handVertexCapacity = vertexCapacity;
    m_handIndexCapacity = indexCount;
    return true;
}

bool D3D11MaskRenderer::updateHands(const MaskMeshData& mesh, MaskRendererError& error)
{
    m_hands.indexCount = 0;
    if (mesh.vertexCount == 0) {
        return true;
    }
    if (!m_started || !m_hands.indices || mesh.positions == nullptr || mesh.alphas == nullptr || mesh.vertexCount > m_handVertexCapacity ||
        mesh.indexCount > m_handIndexCapacity || mesh.indexCount % 3 != 0 || mesh.coreIndexCount % 3 != 0 || mesh.coreIndexCount > mesh.indexCount) {
        error.set("malformed hand mesh (%u vertices, %u indices)", mesh.vertexCount, mesh.indexCount);
        return false;
    }
    // DISCARD: a fresh piece of memory each frame, so neither side waits for the other.
    const auto write = [&](ID3D11Buffer* buffer, const float* data, size_t bytes) {
        D3D11_MAPPED_SUBRESOURCE to = {};
        const HRESULT hr = m_context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &to);
        if (FAILED(hr)) {
            error.set("writing the hand mesh failed, hr 0x%08lX", static_cast<unsigned long>(hr));
            return false;
        }
        std::memcpy(to.pData, data, bytes);
        m_context->Unmap(buffer, 0);
        return true;
    };
    if (!write(m_hands.vertices.Get(), mesh.positions, static_cast<size_t>(mesh.vertexCount) * 3 * sizeof(float)) ||
        !write(m_hands.alphas.Get(), mesh.alphas, static_cast<size_t>(mesh.vertexCount) * sizeof(float))) {
        return false;
    }
    m_hands.indexCount = mesh.indexCount;
    m_hands.coreIndexCount = mesh.coreIndexCount;
    return true;
}

void D3D11MaskRenderer::takeTiming(MaskTiming& timing)
{
    // Accumulators only: GetData on the immediate context happens in draw(), on the
    // game's render thread. This runs on the xrEndFrame thread (MaskRenderer.h).
    m_gpuTimes.take(timing.gpuSamples, timing.gpuMeanMs, timing.gpuP99Ms, timing.gpuMaxMs);
    timing.uploadGpuSamples = m_uploadGpuSamples;
    timing.uploadGpuMeanMs = m_uploadGpuSamples > 0 ? m_uploadGpuSumMs / m_uploadGpuSamples : 0.0;
    timing.uploadGpuMaxMs = m_uploadGpuMaxMs;
    m_uploadGpuSamples = 0;
    m_uploadGpuSumMs = 0.0;
    m_uploadGpuMaxMs = 0.0;
}

void D3D11MaskRenderer::endSession()
{
    m_started = false;
    m_bufferBytes = 0;
    m_vertexCapacity = 0;
    m_indexCapacity = 0;
    m_uploading = false;
    m_uploadReady = false;
    m_upload = MaskMeshData{};
    m_uploadStream = 0;
    m_uploadOffset = 0;
    m_light = MaskLight{};
    m_lightWait = 0;
    m_lightFrame = false;
    m_lightMeasured = false;
    m_swapchains.clear();
    for (TimingSlot& slot : m_slots) {
        slot = TimingSlot{};
    }
    m_nextSlot = 0;
    m_timingAvailable = false;
    m_vsMesh.Reset();
    m_vsFull.Reset();
    m_psMask.Reset();
    m_psOne.Reset();
    m_psLine.Reset();
    m_psLight.Reset();
    m_layout.Reset();
    for (MeshSet& set : m_sets) {
        set = MeshSet{};
    }
    m_hands = MeshSet{};
    m_handVertexCapacity = 0;
    m_handIndexCapacity = 0;
    m_active = 0;
    m_constants.Reset();
    m_blendReplace.Reset();
    m_blendLine.Reset();
    m_blendMin.Reset();
    m_blendLight.Reset();
    m_rasterizer.Reset();
    m_rasterizerRings.Reset();
    m_depth.Reset();
    m_state.Reset();
    m_context.Reset();
    m_device1.Reset();
    m_device.Reset();
    if (m_compiler != nullptr) {
        FreeLibrary(m_compiler);
        m_compiler = nullptr;
    }
}
}  // namespace

std::unique_ptr<MaskRenderer> makeD3D11MaskRenderer() { return std::make_unique<D3D11MaskRenderer>(); }
}  // namespace srxr

#endif

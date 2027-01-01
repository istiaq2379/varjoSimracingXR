#include "D3D12MaskRenderer.h"

#if !defined(_WIN32)

namespace srxr
{
std::unique_ptr<MaskRenderer> makeD3D12MaskRenderer() { return nullptr; }
}  // namespace srxr

#else

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "D3D11MaskRenderer.h"
#include "D3D12Bridge.h"

#include <utility>
#include <vector>

namespace srxr
{
namespace
{
using Microsoft::WRL::ComPtr;

class D3D12MaskRenderer final : public MaskRenderer
{
public:
    ~D3D12MaskRenderer() override { endSession(); }

    bool startSession(const MaskSessionDesc& desc, MaskRendererError& error) override
    {
        endSession();
        const HRESULT hr = m_bridge.start(desc.nativeDevice, desc.nativeQueue);
        if (FAILED(hr)) {
            error.set("D3D11On12 did not start on the game's D3D12 device, hr 0x%08lX", static_cast<unsigned long>(hr));
            return false;
        }
        MaskSessionDesc inner = desc;
        inner.nativeDevice = m_bridge.device();
        inner.nativeQueue = nullptr;
        if (!m_inner->startSession(inner, error)) {
            endSession();
            return false;
        }
        return true;
    }

    bool addSwapchain(uint64_t key, const MaskSwapchainDesc& desc, void* const* textures, uint32_t textureCount, MaskRendererError& error) override
    {
        removeSwapchain(key);
        if (m_bridge.device() == nullptr || textures == nullptr || textureCount == 0) {
            error.set("renderer not started, or a swapchain without images");
            return false;
        }
        Swapchain swapchain;
        swapchain.key = key;
        swapchain.images.resize(textureCount);
        std::vector<void*> wrapped(textureCount);
        for (uint32_t i = 0; i < textureCount; ++i) {
            const HRESULT hr = m_bridge.wrap(textures[i], swapchain.images[i]);
            if (FAILED(hr)) {
                error.set("swapchain image %u can't be drawn into through D3D11On12, hr 0x%08lX", i, static_cast<unsigned long>(hr));
                return false;
            }
            wrapped[i] = swapchain.images[i].Get();
        }
        if (!m_inner->addSwapchain(key, desc, wrapped.data(), textureCount, error)) {
            return false;
        }
        m_swapchains.push_back(std::move(swapchain));
        return true;
    }

    void removeSwapchain(uint64_t key) override
    {
        m_inner->removeSwapchain(key);
        for (auto it = m_swapchains.begin(); it != m_swapchains.end(); ++it) {
            if (it->key == key) {
                m_swapchains.erase(it);
                m_bridge.flush();
                return;
            }
        }
    }

    bool draw(uint64_t key, uint32_t imageIndex, const MaskEyeDraw* eyes, uint32_t eyeCount, MaskRendererError& error) override
    {
        for (const Swapchain& swapchain : m_swapchains) {
            if (swapchain.key == key && imageIndex < swapchain.images.size()) {
                ID3D11Texture2D* const image = swapchain.images[imageIndex].Get();
                // The image goes back to the game's queue however the draw ends.
                struct Borrowed {
                    D3D12Bridge& bridge;
                    ID3D11Texture2D* image;
                    Borrowed(D3D12Bridge& b, ID3D11Texture2D* i) : bridge(b), image(i) { bridge.begin(image); }
                    ~Borrowed()
                    {
                        try {
                            bridge.end(image);
                        } catch (...) {
                            // A second fault, in the driver.
                        }
                    }
                    Borrowed(const Borrowed&) = delete;
                    Borrowed& operator=(const Borrowed&) = delete;
                };
                const Borrowed borrowed(m_bridge, image);
                return m_inner->draw(key, imageIndex, eyes, eyeCount, error);
            }
        }
        error.set("image %u of a swapchain that is not registered with the mask renderer", imageIndex);
        return false;
    }

    // The rest only touches the bridge's own device; the next draw's end hands it to the queue.
    bool updateMesh(const MaskMeshData& mesh, MaskRendererError& error) override { return m_inner->updateMesh(mesh, error); }
    bool beginMeshUpload(const MaskMeshData& mesh, MaskRendererError& error) override { return m_inner->beginMeshUpload(mesh, error); }
    MaskUploadStep stepMeshUpload(uint32_t byteBudget, MaskRendererError& error) override { return m_inner->stepMeshUpload(byteBudget, error); }
    bool finishMeshUpload(MaskRendererError& error) override { return m_inner->finishMeshUpload(error); }
    bool startHands(const uint32_t* indices, uint32_t indexCount, uint32_t vertexCapacity, MaskRendererError& error) override
    {
        return m_inner->startHands(indices, indexCount, vertexCapacity, error);
    }
    bool updateHands(const MaskMeshData& mesh, MaskRendererError& error) override { return m_inner->updateHands(mesh, error); }
    bool canLight() const override { return m_inner->canLight(); }
    void setLight(const MaskLight& light) override { m_inner->setLight(light); }
    bool takeLight(float rgb[3]) override { return m_inner->takeLight(rgb); }
    void takeTiming(MaskTiming& timing) override { m_inner->takeTiming(timing); }
    uint64_t allocatedBytes() const override { return m_inner->allocatedBytes(); }

    void endSession() override
    {
        m_inner->endSession();
        m_swapchains.clear();
        m_bridge.reset();
    }

private:
    struct Swapchain {
        uint64_t key = 0;
        std::vector<ComPtr<ID3D11Texture2D>> images;
    };

    D3D12Bridge m_bridge;
    std::unique_ptr<MaskRenderer> m_inner = makeD3D11MaskRenderer();
    std::vector<Swapchain> m_swapchains;
};
}  // namespace

std::unique_ptr<MaskRenderer> makeD3D12MaskRenderer() { return std::make_unique<D3D12MaskRenderer>(); }
}  // namespace srxr

#endif

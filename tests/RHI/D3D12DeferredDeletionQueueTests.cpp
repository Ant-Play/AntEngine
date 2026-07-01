#include "D3D12DeferredDeletionQueue.h"

#include <catch_amalgamated.hpp>

#include <Unknwn.h>
#include <wrl/client.h>

namespace
{
    class TestUnknown final : public IUnknown
    {
    public:
        explicit TestUnknown(bool& destroyed)
            : m_Destroyed(destroyed)
        {
            m_Destroyed = false;
        }

        ~TestUnknown()
        {
            m_Destroyed = true;
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** outObject) override
        {
            if (outObject == nullptr)
            {
                return E_POINTER;
            }

            if (riid == __uuidof(IUnknown))
            {
                *outObject = static_cast<IUnknown*>(this);
                AddRef();
                return S_OK;
            }

            *outObject = nullptr;
            return E_NOINTERFACE;
        }

        ULONG STDMETHODCALLTYPE AddRef() override
        {
            return ++m_RefCount;
        }

        ULONG STDMETHODCALLTYPE Release() override
        {
            const ULONG refCount = --m_RefCount;
            if (refCount == 0)
            {
                delete this;
            }
            return refCount;
        }

    private:
        bool& m_Destroyed;
        ULONG m_RefCount = 1;
    };

    Microsoft::WRL::ComPtr<IUnknown> MakeTrackedUnknown(bool& destroyed)
    {
        Microsoft::WRL::ComPtr<IUnknown> object;
        object.Attach(new TestUnknown(destroyed));
        return object;
    }
}

TEST_CASE("D3D12 deferred deletion keeps resources alive until the fence completes", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12DeferredDeletionQueue deletionQueue;
    bool destroyed = false;

    {
        Microsoft::WRL::ComPtr<IUnknown> object = MakeTrackedUnknown(destroyed);
        deletionQueue.Enqueue(object, 7);
    }

    CHECK_FALSE(destroyed);
    CHECK(deletionQueue.GetPendingObjectCount() == 1u);

    deletionQueue.Retire(6);

    CHECK_FALSE(destroyed);
    CHECK(deletionQueue.GetPendingObjectCount() == 1u);

    deletionQueue.Retire(7);

    CHECK(destroyed);
    CHECK(deletionQueue.GetPendingObjectCount() == 0u);
}

TEST_CASE("D3D12 deferred deletion releases resources immediately when no fence protects them", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12DeferredDeletionQueue deletionQueue;
    bool destroyed = false;

    {
        Microsoft::WRL::ComPtr<IUnknown> object = MakeTrackedUnknown(destroyed);
        deletionQueue.Enqueue(object, 0);
    }

    CHECK(destroyed);
    CHECK(deletionQueue.GetPendingObjectCount() == 0u);
}

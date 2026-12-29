#pragma once
#include <Includes/Includes.hpp>
#include <mutex>
#include <vector>

namespace Core::Features
{
    struct Camera { float pitch = 0, yaw = 0, roll = 0, x = 0, y = 0, z = 0; };
    inline Camera g_CameraData{};

    class cCameraBypass
    {
    public:
        void HookCamera(const D3DXVECTOR3& targetPos, const D3DXVECTOR3& playerPos);
        void UnhookCamera();
        void ToggleCamera(bool enable, const D3DXVECTOR3& t, const D3DXVECTOR3& p);
    private:
        std::mutex mtx;
        bool m_Hooked = false;
        uintptr_t m_HookAddr = 0, m_CaveAddr = 0;
        std::vector<uint8_t> m_Original;
        size_t m_Stolen = 0;
    };
}
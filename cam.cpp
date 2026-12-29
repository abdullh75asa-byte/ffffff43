#include "cam.h"
#include <Core/SDK/Memory.hpp>
#include <Core/Offsets.hpp>
#include <Windows.h>
#include <cmath>

namespace Core::Features
{
    static constexpr float kDeg2Rad = 0.017453293f;

    // طول تعليمة: يكفي برولوجات MSVC الشائعة، ويرفض ما لا يفهمه
    static size_t InsnLen(const uint8_t* p, size_t max)
    {
        size_t i = 0;
        while (i < max && (p[i] == 0x66 || p[i] == 0x67 || p[i] == 0xF2 || p[i] == 0xF3 ||
            p[i] == 0xF0 || (p[i] >= 0x40 && p[i] <= 0x4F))) i++;
        if (i >= max) return 0;
        const uint8_t op = p[i++];
        if (op >= 0x50 && op <= 0x5F) return i;
        if (op == 0x90 || op == 0xC3 || op == 0xCC) return i;
        if (op >= 0xB8 && op <= 0xBF) return i + 8;
        if (i >= max) return 0;
        const uint8_t modrm = p[i++];
        const uint8_t mod = modrm >> 6, rm = modrm & 7;
        if (mod != 3)
        {
            if (rm == 4) { if (i >= max) return 0; const uint8_t sib = p[i++]; if ((sib & 7) == 5 && mod == 0) i += 4; }
            else if (mod == 0 && rm == 5) i += 4;
            if (mod == 1) i += 1; else if (mod == 2) i += 4;
        }
        if (op == 0x83 || op == 0x6B) i += 1;
        else if (op == 0x81 || op == 0x69 || op == 0xC7) i += 4;
        return (i <= max) ? i : 0;
    }

    static bool WriteE9(uintptr_t from, uintptr_t to, size_t stolen)
    {
        std::vector<uint8_t> patch(stolen, 0x90);
        const int64_t d = (int64_t)to - (int64_t)(from + 5);
        if (d > INT32_MAX || d < INT32_MIN) return false;
        patch[0] = 0xE9;
        memcpy(&patch[1], &d, 4);
        return Mem.WriteBytes(from, patch);
    }

    void cCameraBypass::HookCamera(const D3DXVECTOR3& target, const D3DXVECTOR3& player)
    {
        std::lock_guard<std::mutex> lk(mtx);

        const D3DXVECTOR3 dir = target - player;
        const float len = D3DXVec3Length(&dir);
        if (len > 0.001f)
        {
            g_CameraData.pitch = std::clamp(std::asin(-dir.z / len) * 57.295779513f, -89.0f, 89.0f);
            g_CameraData.yaw = std::atan2(dir.y, dir.x) * 57.295779513f;
        }
        g_CameraData.x = player.x; g_CameraData.y = player.y; g_CameraData.z = player.z;

        if (m_Hooked || !g_Offsets.m_GetFinalRenderedCamRot) return;

        const uintptr_t addr = g_Offsets.m_GetFinalRenderedCamRot;
        m_Original = Mem.ReadBytes(addr, 16);
        if (m_Original.size() < 5) return;

        size_t stolen = 0;
        while (stolen < 5 && stolen < m_Original.size())
        {
            const size_t l = InsnLen(&m_Original[stolen], m_Original.size() - stolen);
            if (!l) return;
            stolen += l;
        }
        if (stolen < 5 || stolen > 14) return;

        m_CaveAddr = Mem.CreateCodeCaveNearby(addr, 0x100);
        if (!m_CaveAddr) return;

        std::vector<uint8_t> sc;
        sc.push_back(0x9C);
        sc.insert(sc.end(), { 0x50,0x51,0x52,0x56,0x57 });
        sc.insert(sc.end(), { 0x48,0xB8 });
        const uintptr_t camPtr = (uintptr_t)&g_CameraData;
        sc.insert(sc.end(), (uint8_t*)&camPtr, (uint8_t*)&camPtr + 8);
        sc.insert(sc.end(), { 0xF3,0x0F,0x10,0x00 });
        sc.insert(sc.end(), { 0xF3,0x0F,0x10,0x48,0x04 });
        sc.insert(sc.end(), m_Original.begin(), m_Original.begin() + stolen);
        sc.push_back(0x5F); sc.push_back(0x5E); sc.push_back(0x5A);
        sc.push_back(0x59); sc.push_back(0x58);
        sc.push_back(0x9D);
        sc.push_back(0xE9);
        const int64_t back = (int64_t)(addr + stolen) - (int64_t)(m_CaveAddr + sc.size() + 4);
        const int32_t back32 = (int32_t)back;
        sc.insert(sc.end(), (uint8_t*)&back32, (uint8_t*)&back32 + 4);

        DWORD old = 0;
        VirtualProtectEx(Mem.ProcHandle, (LPVOID)m_CaveAddr, sc.size(), PAGE_EXECUTE_READWRITE, &old);
        if (!Mem.WriteBytes(m_CaveAddr, sc)) { Mem.FreeCave(m_CaveAddr); m_CaveAddr = 0; return; }
        VirtualProtectEx(Mem.ProcHandle, (LPVOID)m_CaveAddr, sc.size(), old, &old);

        if (!WriteE9(addr, m_CaveAddr, stolen)) { Mem.FreeCave(m_CaveAddr); m_CaveAddr = 0; return; }
        m_HookAddr = addr; m_Stolen = stolen; m_Hooked = true;
        FlushInstructionCache(GetCurrentProcess(), (LPCVOID)addr, stolen);
    }

    void cCameraBypass::UnhookCamera()
    {
        std::lock_guard<std::mutex> lk(mtx);
        if (!m_Hooked) return;
        Mem.WriteBytes(m_HookAddr, std::vector<uint8_t>(m_Original.begin(), m_Original.begin() + m_Stolen));
        FlushInstructionCache(GetCurrentProcess(), (LPCVOID)m_HookAddr, m_Stolen);
        if (m_CaveAddr) Mem.FreeCave(m_CaveAddr);
        m_Hooked = false; m_HookAddr = m_CaveAddr = 0; m_Stolen = 0; m_Original.clear();
        g_CameraData = Camera{};
    }

    void cCameraBypass::ToggleCamera(bool en, const D3DXVECTOR3& t, const D3DXVECTOR3& p)
    {
        if (en) HookCamera(t, p); else UnhookCamera();
    }
}
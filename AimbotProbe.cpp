#include "AimbotProbe.h"
#include <Core/Lifecycle.hpp>

namespace Core::Features::AimbotProbe
{
    static constexpr uintptr_t kActiveCamOff = 0x2C0;
    static constexpr uintptr_t kCamPosOff = 0x60;
    static constexpr uintptr_t kMetadataOff = 0x10;
    static constexpr uintptr_t kFirstPersonRot = 0x40;
    static constexpr uintptr_t kThirdPersonRot = 0x3D0;
    static constexpr float     kDeg2Rad = 0.017453293f;

    bool IsReadable(uintptr_t a, size_t n)
    {
        if (a < 0x10000 || a > 0x7FFFFFFFFFFFULL) return false;
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQueryEx(Mem.ProcHandle, (LPCVOID)a, &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
        if (mbi.State != MEM_COMMIT) return false;
        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
        return (uintptr_t)mbi.BaseAddress + mbi.RegionSize >= a + n;
    }

    template <class T>
    bool ReadSafe(uintptr_t a, T& out)
    {
        if (!IsReadable(a, sizeof(T))) return false;
        SIZE_T got = 0;
        if (ZwReadVirtualMemory(Mem.ProcHandle, (LPCVOID)a, &out, sizeof(T), &got) < 0) return false;
        return got == sizeof(T);
    }

    template bool ReadSafe<D3DXVECTOR3>(uintptr_t, D3DXVECTOR3&);
    template bool ReadSafe<uintptr_t>(uintptr_t, uintptr_t&);
    template bool ReadSafe<float>(uintptr_t, float&);

    bool IsSaneVec(const D3DXVECTOR3& v)
    {
        if (!(v.x == v.x && v.y == v.y && v.z == v.z)) return false;
        const float l = v.x * v.x + v.y * v.y + v.z * v.z;
        return l > 1.0f && l < 4.0e8f;
    }

    float NormYaw(float d)
    {
        d = std::fmod(d + 180.0f, 360.0f);
        if (d < 0.0f) d += 360.0f;
        return d - 180.0f;
    }

    bool AnglesToDir(float pitch, float yaw, D3DXVECTOR3& out)
    {
        const float p = pitch * kDeg2Rad, y = yaw * kDeg2Rad;
        out = D3DXVECTOR3(std::sin(y) * std::cos(p), std::cos(y) * std::cos(p), std::sin(p));
        return out.x == out.x;
    }

    LRESULT CALLBACK ProbeProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
    {
        if (msg == WM_INPUT)
        {
            UINT size = sizeof(RAWINPUT); RAWINPUT ri{};
            if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER)) == size)
                if (ri.header.dwType == RIM_TYPEMOUSE && !(ri.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
                {
                    g_Dx += ri.data.mouse.lLastX; g_Dy += ri.data.mouse.lLastY;
                }
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }

    bool InitRaw()
    {
        if (g_RawOk) return true;
        if (!g_Wnd)
        {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = ProbeProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = L"VeniceAimProbe";
            RegisterClassExW(&wc);
            g_Wnd = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0,
                HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
            if (!g_Wnd) return false;
        }
        RAWINPUTDEVICE rid{};
        rid.usUsagePage = 0x01; rid.usUsage = 0x02;
        rid.dwFlags = RIDEV_INPUTSINK; rid.hwndTarget = g_Wnd;
        if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) return false;
        g_RawOk = true;
        return true;
    }

    void Pump()
    {
        if (!g_Wnd) return;
        MSG m;
        while (PeekMessageW(&m, g_Wnd, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }

    int TakeMouse() { const int d = abs(g_Dx) + abs(g_Dy); g_Dx = g_Dy = 0; return d; }
    void SetWriteEnabled(bool on) { g_WriteEnabled = on; }

    // قراءة بحتة من ستراكت الكاميرا: لا نداء ترامبولين (الكهف في فضاء اللعبة)
    bool ReadCamState(CamState& s)
    {
        uintptr_t director = Core::SDK::Pointers::pCamGamePlayDirector;
        if (!IsReadable(director))
        {
            uintptr_t g = 0;
            if (!ReadSafe(g_Offsets.m_CamGameplayDirector, g) || !IsReadable(g)) return false;
            director = g;
        }

        uintptr_t cam = 0;
        if (!ReadSafe(director + kActiveCamOff, cam) || !IsReadable(cam)) return false;

        D3DXVECTOR3 pos{};
        if (!ReadSafe(cam + kCamPosOff, pos) || !IsSaneVec(pos)) return false;

        bool firstPerson = false;
        uintptr_t meta = 0;
        if (ReadSafe(cam + kMetadataOff, meta) && IsReadable(meta))
        {
            float fov = 0.0f;
            if (ReadSafe(meta + 0x30, fov)) firstPerson = (fov > 0.05f && fov < 45.0f);
        }

        const uintptr_t primary = cam + (firstPerson ? kFirstPersonRot : kThirdPersonRot);
        const uintptr_t secondary = cam + (firstPerson ? kThirdPersonRot : kFirstPersonRot);

        D3DXVECTOR3 rot{};
        bool ok = false;
        if (ReadSafe(primary, rot) && std::fabs(rot.x) <= 89.5f && std::fabs(rot.z) <= 1.0e5f) ok = true;

        if (ok)
        {
            D3DXVECTOR3 fwd{}, va{};
            if (AnglesToDir(rot.x, NormYaw(rot.z), fwd) && Core::SDK::Game::GetViewAngles(va))
            {
                D3DXVECTOR3 vf{};
                AnglesToDir(va.x, va.z, vf);
                if (D3DXVec3Dot(&fwd, &vf) < 0.80f) ok = false;   // ستراكت خاطئ
            }
        }

        if (!ok)
        {
            D3DXVECTOR3 alt{};
            if (ReadSafe(secondary, alt) && std::fabs(alt.x) <= 89.5f && std::fabs(alt.z) <= 1.0e5f)
            {
                rot = alt; ok = true;
            }
        }

        if (!ok)
        {
            D3DXVECTOR3 va{};
            if (!Core::SDK::Game::GetViewAngles(va)) return false;
            rot = va; s.fromView = true;
        }
        else s.fromView = false;

        s.pos = pos; s.pitch = rot.x; s.yaw = rot.z; s.firstPerson = firstPerson;
        g_RotSrc = s.fromView ? 2 : 1;
        return true;
    }

    bool EnsureHook()
    {
        if (g_HookTried) return g_HookOk;
        g_HookTried = true;

        Core::Features::cSilentAim::SpoofCamera(true);
        g_Spoofed = true;

        g_HookOk = Core::Features::cSilentAim::SetFinalCamRot(0, 0, 0) &&
            Core::Features::cSilentAim::SetGameplayCamRot(0, 0, 0);

        if (g_HookOk)
        {
            CamState s{};
            if (ReadCamState(s))
            {
                Core::Features::cSilentAim::SetFinalCamRot(s.pitch, NormYaw(s.yaw), 0);
                Core::Features::cSilentAim::SetGameplayCamRot(s.pitch, NormYaw(s.yaw), 0);
            }
        }
        if (!g_HookOk) { Core::Features::cSilentAim::SpoofCamera(false); g_Spoofed = false; g_HookTried = false; }
        return g_HookOk;
    }

    void Spoof(bool on)
    {
        if (!g_HookOk || g_Spoofed == on) return;
        Core::Features::cSilentAim::SpoofCamera(on);
        g_Spoofed = on;
    }

    void WriteRot(float pitch, float yaw)
    {
        if (!g_HookOk || !g_WriteEnabled) return;
        const float p = std::clamp(pitch, -89.0f, 89.0f);
        const float y = NormYaw(yaw);
        Core::Features::cSilentAim::SetFinalCamRot(p, y, 0);
        Core::Features::cSilentAim::SetGameplayCamRot(p, y, 0);
    }
}
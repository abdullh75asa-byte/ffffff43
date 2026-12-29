#pragma once
#include <Includes/Includes.hpp>
#include <Windows.h>
#include <cmath>
#include <mutex>
#include "SilentAim.hpp"

namespace Core::Features::AimbotProbe
{
    struct CamState
    {
        D3DXVECTOR3 pos{};
        float pitch = 0.0f;
        float yaw = 0.0f;
        bool  firstPerson = false;
        bool  fromView = false;
    };

    inline HWND g_Wnd = nullptr;
    inline bool g_RawOk = false;
    inline int  g_Dx = 0, g_Dy = 0;
    inline bool g_HookTried = false, g_HookOk = false, g_Spoofed = false;
    inline bool g_WriteEnabled = true;
    inline int  g_RotSrc = 2;

    bool  IsReadable(uintptr_t a, size_t n = 8);
    template <class T> bool ReadSafe(uintptr_t a, T& out);
    bool  IsSaneVec(const D3DXVECTOR3& v);
    float NormYaw(float d);
    bool  AnglesToDir(float pitch, float yaw, D3DXVECTOR3& out);

    bool  InitRaw();
    void  Pump();
    int   TakeMouse();
    void  SetWriteEnabled(bool on);

    bool  ReadCamState(CamState& s);
    bool  EnsureHook();
    void  Spoof(bool on);
    void  WriteRot(float pitch, float yaw);
}
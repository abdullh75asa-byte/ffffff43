#pragma once
#include <Includes/Includes.hpp>
#include <mutex>
#include <vector>

namespace Core::Features
{
    class cSilentAim
    {
    public:
        void Start(uint64_t worker_epoch);
        void Shutdown();

        // --- هوكا الكاميرا ---
        bool  BuildTramp(uintptr_t func, const std::vector<uint8_t>& orig, uintptr_t& outTramp);
        bool  PatchE9(uintptr_t func, uintptr_t target, size_t stolen);
        bool  InitalizeGetFinalRenderedCamRotHook();
        bool  InitalizeGetGameplayCamRotHook();
        void  UnhookGetFinalRenderedCamRot();
        void  UnhookGetGameplayCamRot();
        void  SpoofCamera(bool enable);

        // --- الكتابة على بافر السبوف (تطبّع yaw) ---
        bool  SetFinalCamRot(float x, float y, float z);
        bool  SetGameplayCamRot(float x, float y, float z);
        bool  SetFinalCamRotV(float x, float roll, float y, float w);
        bool  SetGameplayCamRotV(float x, float roll, float y, float w);

        uintptr_t GameplayCamRotTramp() const;
        uintptr_t FinalCamRotTramp() const;

        bool  InstallSilent();
        void  UninstallSilent();
        bool  HandleBulletInstalled() const;

        bool  HookedCamera = false;
    };

    inline cSilentAim g_SilentAim;
    inline int g_SpoofRefs = 0;
}
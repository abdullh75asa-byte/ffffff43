#pragma once
#include <Includes/Includes.hpp>
#include <Core/SDK/SDK.hpp>

namespace Core::Features
{
    class cAimbot
    {
    public:
        bool SetViewAngles(CPed* Ped, const D3DXVECTOR3& BonePos, uint16_t BoneId);
        void Start(uint64_t worker_epoch);
    };
    inline cAimbot g_Aimbot;
}
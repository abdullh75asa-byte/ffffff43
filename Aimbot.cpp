#include "Aimbot.h"
#include "AimbotLog.hpp"
#include "AimbotProbe.h"
#include <Core/FovSync.h>
#include <Core/Lifecycle.hpp>
#include <Core/SDK/visible.hpp>
#include <algorithm>
#include <cmath>
#ifdef max
#undef max
#endif
#ifdef min
#undef min
#endif

#define SKEL_Head   0x796e
#define SKEL_Neck_1 0x9995
#define SKEL_Spine3 0x60f2

namespace
{
    namespace Probe = Core::Features::AimbotProbe;
    using Core::Features::AimbotLog::LineT;
    using Core::Features::AimbotLog::Bump;
    using Core::Features::AimbotLog::Stat;
    using Core::Features::AimbotLog::Ev;
    using Core::Features::AimbotLog::Fail;

    constexpr float kSnapDeg = 0.06f;
    constexpr float kMaxStep = 14.0f;
    constexpr int   kMousePx = 45;
    constexpr int   kReleaseMs = 90;
    constexpr int   kVisMissMax = 3;

    CPed* g_Sticky = nullptr;
    CPed* g_Engaged = nullptr;
    uint16_t g_LockBone = 0;
    CPed* g_LockPed = nullptr;
    int g_LockMiss = 0;
    int g_VisMiss = 0;
    int g_NoProgress = 0;
    float g_PrevAbsDy = 1.0e9f;
    int g_MouseDelta = 0;
    std::chrono::steady_clock::time_point g_ReleaseUntil{};
    std::chrono::steady_clock::time_point g_LastTick{};

    float NormYaw(float d)
    {
        d = std::fmod(d + 180.0f, 360.0f);
        if (d < 0.0f) d += 360.0f;
        return d - 180.0f;
    }

    void AnglesFromTo(const D3DXVECTOR3& src, const D3DXVECTOR3& dst, float& pitch, float& yaw)
    {
        const D3DXVECTOR3 d = dst - src;
        const float flat = std::max(std::sqrt(d.x * d.x + d.y * d.y), 0.001f);
        pitch = std::clamp(std::atan2(d.z, flat) * 57.295779513f, -89.0f, 89.0f);
        yaw = NormYaw(-std::atan2(d.x, d.y) * 57.295779513f);
    }

    void ResetRuntime()
    {
        g_Sticky = g_Engaged = g_LockPed = nullptr;
        g_LockBone = 0; g_LockMiss = g_VisMiss = g_NoProgress = 0;
        g_PrevAbsDy = 1.0e9f; g_ReleaseUntil = {}; g_MouseDelta = 0;
    }
}

bool Core::Features::cAimbot::SetViewAngles(CPed* Ped, const D3DXVECTOR3& BonePos, uint16_t BoneId)
{
    if (!Ped) { Bump(Stat::WriteFail); return false; }

    const auto now = std::chrono::steady_clock::now();

    if (g_MouseDelta > kMousePx && now >= g_ReleaseUntil)
    {
        g_ReleaseUntil = now + std::chrono::milliseconds(kReleaseMs);
        Bump(Stat::Releases);
        LineT("RELEASE", 150, "px=%d", g_MouseDelta);
    }
    const bool releasing = now < g_ReleaseUntil;

    Probe::CamState cam{};
    if (!Probe::ReadCamState(cam))
    {
        Bump(Stat::CamFail);
        LineT("NO_CAM", 600, "cam unreadable");
        if (++g_VisMiss > 20) { Probe::Spoof(false); g_VisMiss = 0; }
        return false;
    }
    g_VisMiss = 0;

    if (!Probe::EnsureHook()) { Bump(Stat::WriteFail); return false; }
    Probe::Spoof(true);

    float goalP, goalY;
    AnglesFromTo(cam.pos, BonePos, goalP, goalY);

    auto* cfg = g_Config.Aimbot;
    const float speed = std::clamp((float)cfg->AimbotSpeed, 1.0f, 20.0f);

    const float dt = std::clamp(std::chrono::duration<float>(now - g_LastTick).count(), 0.003f, 0.05f);
    g_LastTick = now;

    float t = 1.0f - std::exp(-speed * 1.8f * dt);
    if (cfg->LegitMode) t *= 0.55f;
    if (releasing)      t *= 0.35f;
    t = std::clamp(t, 0.0f, 1.0f);

    const float dPitch = goalP - cam.pitch;
    const float dYaw = NormYaw(goalY - cam.yaw);
    const float mag = std::sqrt(dPitch * dPitch + dYaw * dYaw);

    float outP, outY;
    if (mag < kSnapDeg) { outP = goalP; outY = goalY; }
    else
    {
        outP = std::clamp(cam.pitch + std::clamp(dPitch * t, -kMaxStep, kMaxStep), -89.0f, 89.0f);
        outY = NormYaw(cam.yaw + std::clamp(dYaw * t, -kMaxStep, kMaxStep));
    }

    Probe::WriteRot(outP, outY);
    Bump(Stat::Writes);

    LineT("WRITE", 250, "p %.2f->%.2f g %.2f | y %.2f->%.2f g %.2f t=%.3f rel=%d",
        cam.pitch, outP, goalP, cam.yaw, outY, goalY, t, (int)releasing);
    return true;
}

static void Defaults()
{
    static bool once = false; if (once) return; once = true;
    auto* c = g_Config.Aimbot;
    if (c->FOVY <= 0) c->FOVY = 45;
    if (c->MaxDistance <= 0) c->MaxDistance = 250;
    if (c->AimbotSpeed <= 0) c->AimbotSpeed = 8;
    if (c->KeyBind == 0) { c->KeyBind = VK_RBUTTON; c->KeyBindMode = 0; }
    if (!c->BoneGroup_Head && !c->BoneGroup_Neck && !c->BoneGroup_Chest) c->BoneGroup_Head = true;
}

void Core::Features::cAimbot::Start(uint64_t epoch)
{
    namespace P = Core::Features::AimbotProbe;
    using namespace Core::Features::AimbotLog;
    constexpr int IDLE = 24, ACTIVE = 10;

    Init(); Defaults();

    if (!P::InitRaw()) Fail("RAWINPUT_FAIL", "no raw mouse");
    if (P::EnsureHook()) Ev("HOOK_OK", "cam hooks"); else Fail("HOOK_FAIL", "cam hooks");

    while (Core::ShouldGameThreadRun(epoch))
    {
        Bump(Stat::Ticks);
        P::Pump();
        g_MouseDelta = P::TakeMouse();

        auto* cfg = g_Config.Aimbot;
        const bool active = cfg->Enabled && !g_MenuInfo.IsOpen && Core::IsGameWindowForeground() &&
            ((cfg->KeyBindMode == 1) ? (GetAsyncKeyState(cfg->KeyBind) & 0x8000)
                : cfg->KeyBindToggled);

        if (!active)
        {
            P::SetWriteEnabled(false); P::Spoof(false);
            Core::Features::TargetHighlight::Clear(Core::Features::TargetHighlight::Source::Aimbot);
            ResetRuntime();
            std::this_thread::sleep_for(std::chrono::milliseconds(IDLE));
            continue;
        }
        P::SetWriteEnabled(true);

        CPed* local = Core::SDK::Pointers::pLocalPlayer;
        if (!local) { Bump(Stat::NoLocal); std::this_thread::sleep_for(std::chrono::milliseconds(IDLE)); continue; }

        const float acqPx = Core::FovSync::RadiusPx((float)cfg->FOVY);
        const float acqSq = acqPx * acqPx;
        const float keepSq = acqSq * 2.0f;

        CPed* target = nullptr;
        if (cfg->StickyAim && g_Sticky && Core::SDK::Game::IsValidPed(g_Sticky) &&
            Core::SDK::Game::GetDistanceToPed(g_Sticky) <= cfg->MaxDistance) target = g_Sticky;
        else g_Sticky = nullptr;

        if (!target)
        {
            target = Core::SDK::Game::GetClosestPed(cfg->MaxDistance, cfg->IgnoreNPCs, cfg->IgnoreDead,
                cfg->OnlyVisible, true, cfg->ExcludeGod, (int)(acqPx * 3.0f));
            if (target && cfg->StickyAim) g_Sticky = target;
        }

        if (!target)
        {
            Bump(Stat::NoTarget);
            LineT("NO_TARGET", 700, "acqPx=%.0f", acqPx);
            g_Engaged = nullptr; P::Spoof(false);
            std::this_thread::sleep_for(std::chrono::milliseconds(IDLE));
            continue;
        }

        auto skel = Core::SDK::Game::GetPedSkeleton(target);
        if (!skel.m_pSkeleton || !skel.crSkeletonData.m_BoneIdTable_Slots)
        {
            Bump(Stat::NoSkeleton); std::this_thread::sleep_for(std::chrono::milliseconds(ACTIVE)); continue;
        }

        if (g_LockPed != target) { g_LockBone = 0; g_LockPed = target; g_LockMiss = 0; }

        const bool engaged = (g_Engaged == target);
        const float limitSq = engaged ? keepSq : acqSq;

        std::vector<uint16_t> bones;
        if (cfg->BoneGroup_Head) bones.push_back(SKEL_Head);
        if (cfg->BoneGroup_Neck) bones.push_back(SKEL_Neck_1);
        if (cfg->BoneGroup_Chest) bones.push_back(SKEL_Spine3);
        if (bones.empty()) bones.push_back(SKEL_Head);

        float bestSq = FLT_MAX; D3DXVECTOR3 bestPos{}; uint16_t bestBone = 0; float bestDy = 0.0f;
        bool found = false;

        auto tryBone = [&](uint16_t id) -> bool
            {
                D3DXVECTOR3 pos = Core::SDK::Game::GetBonePosComplex(target, id, skel);
                if (!P::IsSaneVec(pos)) { Bump(Stat::BadBone); return false; }

                D3DXVECTOR2 sc{};
                if (!Core::SDK::Game::WorldToScreen(pos, sc)) { Bump(Stat::Offscreen); return false; }

                const float dx = sc.x - g_Variables.g_vGameWindowCenter.x;
                const float dy = sc.y - g_Variables.g_vGameWindowCenter.y;
                const float sq = dx * dx + dy * dy;
                if (!(sq == sq) || sq > limitSq) return false;

                if (sq < bestSq) { bestSq = sq; bestPos = pos; bestBone = id; bestDy = dy; found = true; return true; }
                return false;
            };

        if (g_LockBone && std::find(bones.begin(), bones.end(), g_LockBone) != bones.end())
        {
            if (tryBone(g_LockBone)) g_LockMiss = 0;
            else if (++g_LockMiss > 3) { g_LockBone = 0; g_LockMiss = 0; }
        }
        if (!found)
            for (uint16_t id : bones) if (id != g_LockBone) tryBone(id);
        if (found && !g_LockBone) g_LockBone = bestBone;

        if (!found)
        {
            Bump(Stat::OutOfFov);
            LineT("OUT_OF_FOV", 400, "limitPx=%.0f engaged=%d", std::sqrt(limitSq), (int)engaged);
            g_Engaged = nullptr; g_PrevAbsDy = 1.0e9f; g_NoProgress = 0; P::Spoof(false);
            std::this_thread::sleep_for(std::chrono::milliseconds(ACTIVE));
            continue;
        }

        const float dist = Core::SDK::Game::GetDistanceToPed(target);
        const bool vis = Core::Features::g_VisibilityChecker.IsBoneVisible(
            (uintptr_t)target, bestBone, bestPos, dist);
        if (!vis && ++g_VisMiss < kVisMissMax)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(ACTIVE)); continue;
        }
        if (vis) g_VisMiss = 0;

        g_Engaged = target;

        const float absDy = std::fabs(bestDy);
        if (g_PrevAbsDy < 1.0e8f && absDy > g_PrevAbsDy - 0.5f && ++g_NoProgress == 10)
            Fail("NOT_CONVERGING", "dy=%.1f prev=%.1f", absDy, g_PrevAbsDy);
        else if (absDy <= g_PrevAbsDy - 0.5f) g_NoProgress = 0;
        g_PrevAbsDy = absDy;

        Ev("LOCK", "dist=%.1f dy=%.1f bone=0x%X vis=%d", dist, bestDy, bestBone, (int)vis);

        if (SetViewAngles(target, bestPos, bestBone))
            Core::Features::TargetHighlight::Mark(Core::Features::TargetHighlight::Source::Aimbot, target);
        else
            Core::Features::TargetHighlight::Clear(Core::Features::TargetHighlight::Source::Aimbot);

        std::this_thread::sleep_for(std::chrono::milliseconds(ACTIVE));
    }

    Core::Features::TargetHighlight::Clear(Core::Features::TargetHighlight::Source::Aimbot);
    P::SetWriteEnabled(false); P::Spoof(false);
    ResetRuntime();
    Shutdown();
}
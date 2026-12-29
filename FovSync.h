#pragma once
#include <Includes/Includes.hpp>
#include <algorithm>
#include <cmath>

// مصدر واحد للفوف: dynamicfov يكتب، الأيم و ESP يقرأون.
// بلا هذا، تغيير معامل الإسقاط أثناء القفل يغيّر مقياس البكسل ويجعل التنعيم يتجاوز.
namespace Core::FovSync
{
    inline float g_AppliedFovY = 90.0f;                  // آخر FOV رأسي طُبّق فعلياً
    inline constexpr float kDeg2Rad = 0.017453293f;

    inline void SetApplied(float fovY) { g_AppliedFovY = std::clamp(fovY, 40.0f, 120.0f); }

    inline float RadiusPx(float fovDeg)
    {
        const float h = g_Variables.g_vGameWindowSize.y * 0.5f;
        if (h <= 1.0f) return 1.0f;                      // الشاشة لم تُقرأ بعد
        const float fd = std::clamp(fovDeg, 0.5f, 179.0f);
        const float bd = std::clamp(g_AppliedFovY, 40.0f, 120.0f);
        return h * std::tan(fd * 0.5f * kDeg2Rad) / std::tan(bd * 0.5f * kDeg2Rad);
    }

    inline float RadiusSq(float fovDeg) { const float r = RadiusPx(fovDeg); return r * r; }
}
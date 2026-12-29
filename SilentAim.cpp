// ===== استبدل BuildTramp بالكامل =====
bool Core::Features::cSilentAim::BuildTramp(uintptr_t func, const std::vector<uint8_t>& orig, uintptr_t& outTramp)
{
    if (!func || orig.size() < 8 || outTramp) return false;

    size_t stolen = 0;
    while (stolen < 5 && stolen < orig.size())
    {
        const size_t l = Core::Features::InsnLen(&orig[stolen], orig.size() - stolen);
        if (!l) return false;
        stolen += l;
    }
    if (stolen < 5 || stolen + 5 > orig.size()) return false;

    const uintptr_t cave = Mem.CreateCodeCaveNearby(func, 64);
    if (!cave) return false;

    std::vector<uint8_t> code(orig.begin(), orig.begin() + stolen);
    const int64_t d = (int64_t)(func + stolen) - (int64_t)(cave + stolen + 5);
    if (d > INT32_MAX || d < INT32_MIN) { Mem.FreeCave(cave); return false; }
    code.push_back(0xE9);
    const int32_t d32 = (int32_t)d;
    code.insert(code.end(), (uint8_t*)&d32, (uint8_t*)&d32 + 4);

    if (!Mem.WriteBytes(cave, code)) { Mem.FreeCave(cave); return false; }
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)cave, code.size());
    outTramp = cave;
    return true;
}

// ===== جديد: هوم 5 بايت بدل Mem.HookJMP ذي الـ14 بايت =====
bool Core::Features::cSilentAim::PatchE9(uintptr_t func, uintptr_t target, size_t stolen)
{
    std::vector<uint8_t> patch(stolen, 0x90);
    const int64_t d = (int64_t)target - (int64_t)(func + 5);
    if (d > INT32_MAX || d < INT32_MIN) return false;
    patch[0] = 0xE9;
    const int32_t d32 = (int32_t)d;
    memcpy(&patch[1], &d32, 4);
    if (!Mem.WriteBytes(func, patch)) return false;
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)func, stolen);
    return true;
}

// ===== في كل من InitalizeGetFinalRenderedCamRotHook / InitalizeGetGameplayCamRotHook =====
// استبدل السطر:
//     Mem.HookJMP(funcAddr, shellcodeAddr);
// بهذا (stolen يُحسب بـ InsnLen من البايتات الأصلية قبل أي كتابة):
size_t stolen = 0;
while (stolen < 5 && stolen < orig.size())
{
    const size_t l = Core::Features::InsnLen(&orig[stolen], orig.size() - stolen);
    if (!l) return false;
    stolen += l;
}
if (stolen < 5) return false;
if (!PatchE9(funcAddr, shellcodeAddr, stolen)) return false;

// ===== الكتابة على البافر: تطبيع yaw في كل بوابة =====
static inline float NormYawW(float y)
{
    y = std::fmod(y + 180.0f, 360.0f);
    if (y < 0.0f) y += 360.0f;
    return y - 180.0f;
}

bool Core::Features::cSilentAim::SetFinalCamRot(float x, float y, float z)
{
    if (!g_FinalCamRotShellcodeAddr) return false;
    const float p = std::clamp(x, -89.0f, 89.0f);
    const float w = NormYawW(y);
    return Mem.Write<float>(g_FinalCamRotShellcodeAddr + 256 + 0, p) &&
        Mem.Write<float>(g_FinalCamRotShellcodeAddr + 256 + 8, w) &&
        Mem.Write<float>(g_FinalCamRotShellcodeAddr + 256 + 16, z);
}

bool Core::Features::cSilentAim::SetGameplayCamRot(float x, float y, float z)
{
    if (!g_GameplayCamRotShellcodeAddr) return false;
    const float p = std::clamp(x, -89.0f, 89.0f);
    const float w = NormYawW(y);
    return Mem.Write<float>(g_GameplayCamRotShellcodeAddr + 256 + 0, p) &&
        Mem.Write<float>(g_GameplayCamRotShellcodeAddr + 256 + 8, w) &&
        Mem.Write<float>(g_GameplayCamRotShellcodeAddr + 256 + 16, z);
}

bool Core::Features::cSilentAim::SetFinalCamRotV(float x, float roll, float y, float w)
{
    if (!g_FinalCamRotShellcodeAddr) return false;
    return Mem.Write<float>(g_FinalCamRotShellcodeAddr + 256 + 0, x) &&
        Mem.Write<float>(g_FinalCamRotShellcodeAddr + 256 + 4, roll) &&
        Mem.Write<float>(g_FinalCamRotShellcodeAddr + 256 + 8, NormYawW(y)) &&
        Mem.Write<float>(g_FinalCamRotShellcodeAddr + 256 + 12, w);
}

bool Core::Features::cSilentAim::SetGameplayCamRotV(float x, float roll, float y, float w)
{
    if (!g_GameplayCamRotShellcodeAddr) return false;
    return Mem.Write<float>(g_GameplayCamRotShellcodeAddr + 256 + 0, x) &&
        Mem.Write<float>(g_GameplayCamRotShellcodeAddr + 256 + 4, roll) &&
        Mem.Write<float>(g_GameplayCamRotShellcodeAddr + 256 + 8, NormYawW(y)) &&
        Mem.Write<float>(g_GameplayCamRotShellcodeAddr + 256 + 12, w);
}
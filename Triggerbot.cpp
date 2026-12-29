#include "Triggerbot.hpp"
#include "dynamicfov.hpp"
#include "TargetHighlight.hpp"
#include <Core/Lifecycle.hpp>
#include <Includes/CustomWidgets/Notify.hpp>

#define SKEL_Head 0x796e

static bool IsTriggerBotActive()
{
	auto* cfg = g_Config.TriggerBot;
	const bool in_game_context = !g_MenuInfo.IsOpen && Core::IsGameWindowForeground();

	// keep KeyBindToggled across alt-tab: only the edge detector is reset
	if (!in_game_context || !cfg->Enabled)
	{
		cfg->KeyBindLast = false;
		return false;
	}

	// KeyBind == 0 means "always on while enabled"
	if (cfg->KeyBind == 0)
		return true;

	if (cfg->KeyBindMode == 1) // Hold
	{
		const bool down = (GetAsyncKeyState(cfg->KeyBind) & 0x8000) != 0;
		cfg->KeyBindToggled = down;
		cfg->KeyBindLast = down;
		return down;
	}

	const bool down = (GetAsyncKeyState(cfg->KeyBind) & 0x8000) != 0;

	if (down && !cfg->KeyBindLast)
	{
		cfg->KeyBindToggled = !cfg->KeyBindToggled;

		if (cfg->KeyBindToggled)
			NotifyManager::Send("Triggerbot Enabled", 200.0f);
		else
			NotifyManager::Send("Triggerbot Disabled", 200.0f);
	}

	cfg->KeyBindLast = down;
	return cfg->KeyBindToggled;
}

static inline float my_clampf(float value, float minVal, float maxVal)
{
	if (value < minVal) return minVal;
	if (value > maxVal) return maxVal;
	return value;
}

static void ApplyTriggerbotDefaults()
{
	static bool done = false;
	if (done) return;
	done = true;

	auto* cfg = g_Config.TriggerBot;
	if (cfg->FOVX <= 0) cfg->FOVX = 20;
	if (cfg->FOVY <= 0) cfg->FOVY = 20;
	if (cfg->MaxDistance <= 0) cfg->MaxDistance = 150;
	if (cfg->DynamicFovMaxDistance <= cfg->DynamicFovMinDistance)
		cfg->DynamicFovMaxDistance = cfg->DynamicFovMinDistance + 45;
}

// m_AimCPedPatternResult points at a lea/mov pair; only use it when both the
// pattern and the resolved pointer look sane, otherwise fall back to the FOV
// path instead of silently doing nothing.
static CPed* GetAimingAtPed()
{
	const uintptr_t pattern = g_Offsets.m_AimCPedPatternResult;
	if (pattern < 0x10000)
		return nullptr;

	const int32_t rel = Mem.Read<int32_t>(pattern + 3);
	const uintptr_t target = pattern + 7 + rel;
	if (target < 0x10000)
		return nullptr;

	CPed* ped = Mem.Read<CPed*>(target);
	if ((uintptr_t)ped < 0x10000 || (uintptr_t)ped > 0x7FFFFFFFFFFFULL)
		return nullptr;

	// the raw global can hold the local player, a corpse or something far away
	if (ped == Core::SDK::Pointers::pLocalPlayer)
		return nullptr;
	if (!Core::SDK::Game::IsValidPed(ped))
		return nullptr;
	if (Core::SDK::Game::GetDistanceToPed(ped) > (float)g_Config.TriggerBot->MaxDistance)
		return nullptr;

	return ped;
}

// GetBonePosDefault ignores the bone index on builds >= 2802 (operator
// precedence) and uses the ped matrix, so the triggerbot takes the skeleton
// path instead, with a plain position fallback.
static bool GetPedHeadPos(CPed* ped, D3DXVECTOR3& out)
{
	if (!ped) return false;

	const uintptr_t frag = Mem.Read<uintptr_t>((uintptr_t)ped + g_Offsets.m_FragInst);
	const uintptr_t v9 = frag ? Mem.Read<uintptr_t>(frag + 0x68) : 0;
	const uintptr_t skeleton = v9 ? Mem.Read<uintptr_t>(v9 + 0x178) : 0;
	if (!skeleton) return false;

	Core::SDK::Game::cSkeleton_t skel{};
	skel.m_pSkeleton = skeleton;
	skel.crSkeletonData.Ptr = Mem.Read<uintptr_t>(skel.m_pSkeleton);
	if (!skel.crSkeletonData.Ptr) return false;

	skel.crSkeletonData.m_Used = Mem.Read<unsigned int>(skel.crSkeletonData.Ptr + 0x1A);
	skel.crSkeletonData.m_NumBones = Mem.Read<unsigned int>(skel.crSkeletonData.Ptr + 0x5E);
	skel.crSkeletonData.m_BoneIdTable_Slots = Mem.Read<unsigned short>(skel.crSkeletonData.Ptr + 0x18);
	if (!skel.crSkeletonData.m_BoneIdTable_Slots) return false;

	skel.crSkeletonData.m_BoneIdTable = Mem.Read<uintptr_t>(skel.crSkeletonData.Ptr + 0x10);
	skel.Arg1 = Mem.Read<D3DXMATRIX>(Mem.Read<uintptr_t>(skel.m_pSkeleton + 0x8));
	skel.Arg2 = Mem.Read<uintptr_t>(skel.m_pSkeleton + 0x18);

	out = Core::SDK::Game::GetBonePosComplex(ped, SKEL_Head, skel);
	return out.x != 0.0f || out.y != 0.0f || out.z != 0.0f;
}

void Core::Features::cTriggerbot::Shoot(int delay)
{
	if (delay > 0)
		std::this_thread::sleep_for(std::chrono::milliseconds(delay));

	// 1 ms was too short for the game to register the input every time
	mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
	std::this_thread::sleep_for(std::chrono::milliseconds(15));
	mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
}

void Core::Features::cTriggerbot::Start(uint64_t worker_epoch)
{
	CPed* lastFlagTarget = nullptr;

	ApplyTriggerbotDefaults();

	while (Core::ShouldGameThreadRun(worker_epoch))
	{
		if (!IsTriggerBotActive())
		{
			Core::Features::TargetHighlight::Clear(Core::Features::TargetHighlight::Source::Triggerbot);
			lastFlagTarget = nullptr;
			std::this_thread::sleep_for(std::chrono::milliseconds(24));
			continue;
		}

		CPed* ped = nullptr;

		if (g_Config.TriggerBot->SmartTrigger)
			ped = GetAimingAtPed();

		if (ped)
		{
			Core::Features::TargetHighlight::Mark(Core::Features::TargetHighlight::Source::Triggerbot, ped);

			if (lastFlagTarget != ped)
			{
				lastFlagTarget = ped;
				if (ped->HasFlag(ePedConfigFlag::DisablePlayerLockon))
					ped->SetConfigFlag(ePedConfigFlag::DisablePlayerLockon, false);
				if (ped->HasFlag(ePedConfigFlag::AllowPlayerLockOnIfFriendly))
					ped->SetConfigFlag(ePedConfigFlag::AllowPlayerLockOnIfFriendly, false);
				if (ped->HasFlag(ePedConfigFlag::TreatAsFriendlyForTargetingAndDamage))
					ped->SetConfigFlag(ePedConfigFlag::TreatAsFriendlyForTargetingAndDamage, false);
			}

			Shoot(g_Config.TriggerBot->Delay);
			std::this_thread::sleep_for(std::chrono::milliseconds(12));
			continue;
		}

		// Smart path unavailable (pattern miss) or disabled: use the FOV check.
		ped = Core::SDK::Game::GetClosestPed(
			g_Config.TriggerBot->MaxDistance,
			g_Config.TriggerBot->IgnoreNPCs,
			g_Config.TriggerBot->IgnoreDead,
			g_Config.TriggerBot->OnlyVisible,
			true,
			g_Config.TriggerBot->ExcludeGod
		);

		if (!ped)
		{
			Core::Features::TargetHighlight::Clear(Core::Features::TargetHighlight::Source::Triggerbot);
			lastFlagTarget = nullptr;
			std::this_thread::sleep_for(std::chrono::milliseconds(16));
			continue;
		}

		D3DXVECTOR3 HeadPos{};
		if (!GetPedHeadPos(ped, HeadPos))
			HeadPos = ped->GetPos() + D3DXVECTOR3(0.0f, 0.0f, 0.7f);

		D3DXVECTOR2 ScreenPos = Core::SDK::Game::WorldToScreen(HeadPos);

		if (!Core::SDK::Game::IsOnScreen(ScreenPos))
		{
			Core::Features::TargetHighlight::Clear(Core::Features::TargetHighlight::Source::Triggerbot);
			std::this_thread::sleep_for(std::chrono::milliseconds(16));
			continue;
		}

		ImVec2 fovAxes(
			static_cast<float>(g_Config.TriggerBot->FOVX),
			static_cast<float>(g_Config.TriggerBot->FOVY));

		if (g_Config.TriggerBot->ShowDynamicFov)
		{
			float distance = GetTriggerbotTargetDistance();
			const float minDist = static_cast<float>(g_Config.TriggerBot->DynamicFovMinDistance);
			const float maxDist = static_cast<float>(g_Config.TriggerBot->DynamicFovMaxDistance);
			const float minFov = static_cast<float>(g_Config.TriggerBot->DynamicFovMinValue);
			const float maxFov = static_cast<float>(g_Config.TriggerBot->DynamicFovMaxValue);

			distance = my_clampf(distance, minDist, maxDist);
			const float currentFov =
				maxFov - (distance - minDist) / (maxDist - minDist) * (maxFov - minFov);

			fovAxes = Core::FovUtils::ScaleAxesFromLegacyValue(currentFov, fovAxes.x, fovAxes.y);
		}

		const float dx = ScreenPos.x - g_Variables.g_vGameWindowCenter.x;
		const float dy = ScreenPos.y - g_Variables.g_vGameWindowCenter.y;

		if (Core::FovUtils::IsInsideEllipse(dx, dy, fovAxes.x, fovAxes.y))
		{
			Core::Features::TargetHighlight::Mark(Core::Features::TargetHighlight::Source::Triggerbot, ped);

			if (lastFlagTarget != ped)
			{
				lastFlagTarget = ped;
				if (ped->HasFlag(ePedConfigFlag::DisablePlayerLockon))
					ped->SetConfigFlag(ePedConfigFlag::DisablePlayerLockon, false);
				if (ped->HasFlag(ePedConfigFlag::AllowPlayerLockOnIfFriendly))
					ped->SetConfigFlag(ePedConfigFlag::AllowPlayerLockOnIfFriendly, false);
				if (ped->HasFlag(ePedConfigFlag::TreatAsFriendlyForTargetingAndDamage))
					ped->SetConfigFlag(ePedConfigFlag::TreatAsFriendlyForTargetingAndDamage, false);
			}

			Shoot(g_Config.TriggerBot->Delay);
		}
		else
		{
			Core::Features::TargetHighlight::Clear(Core::Features::TargetHighlight::Source::Triggerbot);
		}

		std::this_thread::sleep_for(std::chrono::milliseconds(12));
	}

	Core::Features::TargetHighlight::Clear(Core::Features::TargetHighlight::Source::Triggerbot);
}
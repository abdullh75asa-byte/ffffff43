#pragma once
#include <Includes/Includes.hpp>
#include <fstream>
#include <mutex>
#include <string>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <atomic>
#include <Windows.h>

// مسجّل تشخيصي للأيم بوت. يكتب كل مرحلة وكل فشل بالاسم والقيم.
namespace Core::Features::AimbotLog
{
	inline constexpr const char* kPrimaryPath =
		"C:\\Users\\abdul\\Desktop\\HACK EXE\\fc4\\x64\\Release_repaired\\aimbot test.txt";

	enum class Stat
	{
		Ticks, Writes, WriteFail, Releases, NoTarget, NoLocal, CamFail, BadAngles,
		BadBone, Offscreen, OutOfFov, NoFrag, NoSkeleton, Flips, NotConverging, Count
	};

	inline std::mutex g_Mtx;
	inline std::ofstream g_File;
	inline bool g_Open = false;
	inline bool g_Quiet = false;
	inline std::atomic<uint64_t> g_Stats[(int)Stat::Count]{};
	inline std::chrono::steady_clock::time_point g_Start{};
	inline std::chrono::steady_clock::time_point g_LastFlush{};
	inline std::map<std::string, std::chrono::steady_clock::time_point> g_Throttle;

	inline uint64_t ElapsedMs()
	{
		return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now() - g_Start).count();
	}

	// لازم يُستدعى والميوتكس ماسك
	inline void Raw(const char* prefix, const char* tag, const char* msg)
	{
		if (!g_Open) return;
		g_File << '[' << ElapsedMs() << "ms] " << prefix << ' ' << tag << " : " << msg << '\n';
		const auto now = std::chrono::steady_clock::now();
		if (now - g_LastFlush > std::chrono::milliseconds(400))
		{
			g_File.flush();
			g_LastFlush = now;
		}
	}

	inline void V(const char* prefix, const char* tag, const char* fmt, va_list ap)
	{
		char buf[1024];
		vsnprintf(buf, sizeof(buf), fmt, ap);
		std::lock_guard<std::mutex> lk(g_Mtx);
		Raw(prefix, tag, buf);
	}

	inline void Line(const char* tag, const char* fmt, ...)
	{
		if (!g_Open || g_Quiet) return;
		va_list ap; va_start(ap, fmt);
		V("   ", tag, fmt, ap);
		va_end(ap);
	}

	inline void Ev(const char* tag, const char* fmt, ...)
	{
		if (!g_Open) return;
		va_list ap; va_start(ap, fmt);
		V(" * ", tag, fmt, ap);
		va_end(ap);
	}

	inline void Fail(const char* tag, const char* fmt, ...)
	{
		if (!g_Open) return;
		va_list ap; va_start(ap, fmt);
		V("!! ", tag, fmt, ap);
		va_end(ap);
	}

	// سطر محدود التكرار (كل tag بحدته)
	inline void LineT(const char* tag, int ms, const char* fmt, ...)
	{
		if (!g_Open || g_Quiet) return;
		{
			std::lock_guard<std::mutex> lk(g_Mtx);
			const auto now = std::chrono::steady_clock::now();
			auto it = g_Throttle.find(tag);
			if (it != g_Throttle.end() && now - it->second < std::chrono::milliseconds(ms))
				return;
			g_Throttle[tag] = now;
		}
		va_list ap; va_start(ap, fmt);
		V("   ", tag, fmt, ap);
		va_end(ap);
	}

	inline void Bump(Stat s) { g_Stats[(int)s]++; }
	inline uint64_t Get(Stat s) { return g_Stats[(int)s].load(); }

	inline void Init()
	{
		std::lock_guard<std::mutex> lk(g_Mtx);
		if (g_Open) return;
		g_Start = std::chrono::steady_clock::now();

		g_File.open(kPrimaryPath, std::ios::out | std::ios::trunc);
		if (g_File)
		{
			g_Open = true;
			Raw("   ", "INIT", kPrimaryPath);
			return;
		}

		char buf[MAX_PATH]{};
		if (GetModuleFileNameA(nullptr, buf, MAX_PATH))
		{
			std::string p(buf);
			const auto pos = p.find_last_of("\\/");
			p = (pos == std::string::npos) ? std::string("aimbot test.txt") : p.substr(0, pos + 1) + "aimbot test.txt";
			g_File.open(p, std::ios::out | std::ios::trunc);
			if (g_File)
			{
				g_Open = true;
				Raw("!! ", "INIT", ("primary path failed, fallback=" + p).c_str());
			}
		}
	}

	inline void Summary()
	{
		if (!g_Open) return;
		char buf[1024];
		snprintf(buf, sizeof(buf),
			"ticks=%llu writes=%llu writefail=%llu releases=%llu notconv=%llu flips=%llu notarget=%llu "
			"nolocal=%llu camfail=%llu badangles=%llu badbone=%llu offscreen=%llu outfov=%llu nofrag=%llu noskel=%llu",
			(unsigned long long)Get(Stat::Ticks), (unsigned long long)Get(Stat::Writes),
			(unsigned long long)Get(Stat::WriteFail), (unsigned long long)Get(Stat::Releases),
			(unsigned long long)Get(Stat::NotConverging), (unsigned long long)Get(Stat::Flips),
			(unsigned long long)Get(Stat::NoTarget), (unsigned long long)Get(Stat::NoLocal),
			(unsigned long long)Get(Stat::CamFail), (unsigned long long)Get(Stat::BadAngles),
			(unsigned long long)Get(Stat::BadBone), (unsigned long long)Get(Stat::Offscreen),
			(unsigned long long)Get(Stat::OutOfFov), (unsigned long long)Get(Stat::NoFrag),
			(unsigned long long)Get(Stat::NoSkeleton));
		std::lock_guard<std::mutex> lk(g_Mtx);
		Raw("== ", "SUMMARY", buf);
	}

	inline void Shutdown()
	{
		Summary();
		std::lock_guard<std::mutex> lk(g_Mtx);
		if (g_Open)
		{
			g_File.flush();
			g_File.close();
			g_Open = false;
		}
	}
}
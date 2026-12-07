#pragma once
#include "config/CemuConfig.h"
#include "config/NetworkSettings.h"

// global active settings for fast access (reflects settings from command line and game profile)
class ActiveSettings
{
private:
	template <typename ...TArgs>
	static fs::path GetPath(const fs::path& path, std::string_view format, TArgs&&... args)
	{
		cemu_assert_debug(format.empty() || (format[0] != '/' && format[0] != '\\'));
		std::string tmpPathStr = fmt::format(fmt::runtime(format), std::forward<TArgs>(args)...);
		return path / _utf8ToPath(tmpPathStr);
	}

	template <typename ...TArgs>
	static fs::path GetPath(const fs::path& path, std::wstring_view format, TArgs&&... args)
	{
		cemu_assert_debug(format.empty() || (format[0] != L'/' && format[0] != L'\\'));
		return path / fmt::format(fmt::runtime(format), std::forward<TArgs>(args)...);
	}
	static fs::path GetPath(const fs::path& path, std::string_view p) 
	{
		std::basic_string_view<char8_t> s((const char8_t*)p.data(), p.size());
		return path / fs::path(s);
	}
	static fs::path GetPath(const fs::path& path)
	{
		return path;
	}

public:
	// Set directories and return all directories that failed write access test
	static void
	SetPaths(bool isPortableMode,
		   const fs::path& executablePath,
		   const fs::path& userDataPath,
		   const fs::path& configPath,
		   const fs::path& cachePath,
		   const fs::path& dataPath,
		   std::set<fs::path>& failedWriteAccess);

	static void Init();

	[[nodiscard]] static fs::path GetExecutablePath() { return s_executable_path; }
	[[nodiscard]] static fs::path GetExecutableFilename() { return s_executable_filename; }
	template <typename ...TArgs>
	[[nodiscard]] static fs::path GetUserDataPath(TArgs&&... args){ return GetPath(s_user_data_path, std::forward<TArgs>(args)...); };
	template <typename ...TArgs>
	[[nodiscard]] static fs::path GetConfigPath(TArgs&&... args){ return GetPath(s_config_path, std::forward<TArgs>(args)...); };
	template <typename ...TArgs>
	[[nodiscard]] static fs::path GetCachePath(TArgs&&... args){ return GetPath(s_cache_path, std::forward<TArgs>(args)...); };
	template <typename ...TArgs>
	[[nodiscard]] static fs::path GetDataPath(TArgs&&... args){ return GetPath(s_data_path, std::forward<TArgs>(args)...); };

	[[nodiscard]] static fs::path GetMlcPath();

	template <typename ...TArgs>
	[[nodiscard]] static fs::path GetMlcPath(TArgs&&... args){ return GetPath(GetMlcPath(), std::forward<TArgs>(args)...); };
	static bool IsCustomMlcPath();
	static bool IsCommandLineMlcPath();

	// get mlc path to default cemu root dir/mlc01
	[[nodiscard]] static fs::path GetDefaultMLCPath();

	// android: path to the app's native library directory (where libCemu.so etc. live)
	static void SetNativeLibPath(const fs::path& path) { s_native_lib_path = path; }
	[[nodiscard]] static fs::path GetNativeLibPath() { return s_native_lib_path; }

	// android: path to the app's internal (private) storage directory
	static void SetInternalDir(const fs::path& path) { s_internal_dir = path; }
	[[nodiscard]] static fs::path GetInternalDir() { return s_internal_dir; }

private:
	inline static bool s_isPortableMode{false};
	inline static fs::path s_executable_path;
	inline static fs::path s_user_data_path;
	inline static fs::path s_config_path;
	inline static fs::path s_cache_path;
	inline static fs::path s_data_path;
	inline static fs::path s_executable_filename; // cemu.exe
	inline static fs::path s_mlc_path;
	inline static fs::path s_native_lib_path;
	inline static fs::path s_internal_dir;

public:
	// can be called before Init
	[[nodiscard]] static bool IsPortableMode();

	// general
	[[nodiscard]] static bool LoadSharedLibrariesEnabled();
	[[nodiscard]] static bool DisplayDRCEnabled();

	// cpu
	[[nodiscard]] static CPUMode GetCPUMode();
	[[nodiscard]] static uint8 GetTimerShiftFactor();

	static void SetTimerShiftFactor(uint8 shiftFactor);

	// "Emulation speed" (100 = normal, e.g. 150 = 1.5x). Applied multiplicatively on top of
	// the timer shift above, in the console's CPU timer (see PPCTimer_getFromRDTSC) — a
	// genuine change to how fast the emulated console's own clock advances, not a display
	// trick. Kept separate from TimerShiftFactor since it needs finer-grained percentage
	// steps than a power-of-two shift can represent.
	[[nodiscard]] static uint32 GetGameSpeedPercent();
	static void SetGameSpeedPercent(uint32 speedPercent);

	// gpu
	[[nodiscard]] static PrecompiledShaderOption GetPrecompiledShadersOption();
	[[nodiscard]] static bool RenderUpsideDownEnabled();
	[[nodiscard]] static bool WaitForGX2DrawDoneEnabled();
	[[nodiscard]] static GraphicAPI GetGraphicsAPI();

	// gamma
	[[nodiscard]] static float GetTVGamma();
	[[nodiscard]] static float GetDRCGamma();

	// audio
	[[nodiscard]] static bool AudioOutputOnlyAux();
	static void EnableAudioOnlyAux(bool state);

	// account
	[[nodiscard]] static uint32 GetPersistentId();
	[[nodiscard]] static bool IsOnlineEnabled();
	[[nodiscard]] static bool HasRequiredOnlineFiles();
	[[nodiscard]] static NetworkService GetNetworkService();
	// dump options
	[[nodiscard]] static bool DumpShadersEnabled();
	[[nodiscard]] static bool DumpTexturesEnabled();
	[[nodiscard]] static bool DumpRecompilerFunctionsEnabled();
	[[nodiscard]] static bool DumpLibcurlRequestsEnabled();
	static void EnableDumpShaders(bool state);
	static void EnableDumpTextures(bool state);
	static void EnableDumpRecompilerFunctions(bool state);
	static void EnableDumpLibcurlRequests(bool state);

	// hacks
	[[nodiscard]] static bool VPADDelayEnabled();
	[[nodiscard]] static bool ShaderPreventInfiniteLoopsEnabled();
	[[nodiscard]] static bool FlushGPUCacheOnSwap();
	[[nodiscard]] static bool ForceSamplerRoundToPrecision();

private:
	inline static bool s_setPathsCalled = false;
	// dump options
	inline static bool s_dump_shaders = false;
	inline static bool s_dump_textures = false;
	inline static bool s_dump_recompiler_functions = false;
	inline static bool s_dump_libcurl_requests = false;

	// timer speed
	inline static uint8 s_timer_shift = 3; // right shift factor, 0 -> 8x, 3 -> 1x, 4 -> 0.5x
	inline static uint32 s_game_speed_percent = 100; // 100 = normal speed, e.g. 150 = 1.5x

	// debug
	inline static bool s_audio_aux_only = false;

	inline static bool s_has_required_online_files = false;
};


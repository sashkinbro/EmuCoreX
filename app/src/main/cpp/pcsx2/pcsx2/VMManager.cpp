// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "common/AndroidLatencyTrace.h"
#include "Achievements.h"
#include "BuildVersion.h"
#include "CDVD/CDVD.h"
#include "CDVD/IsoReader.h"
#include "Counters.h"
#include "DEV9/ACATA.h"
#include "DEV9/ACATAPI.h"
#include "DEV9/ACCORE.h"
#include "DEV9/ACJV.h"
#include "DEV9/ACRAM.h"
#include "DEV9/ACSRAM.h"
#include "DEV9/DEV9.h"
#include "DebugTools/DebugInterface.h"
#include "DebugTools/SymbolImporter.h"
#include "Elfheader.h"
#include "FW.h"
#include "GS.h"
#include "GS/Renderers/Common/GSBackThreadPolicy.h"
#include "GS/Renderers/HW/GSTextureReplacements.h"
#include "GSDumpReplayer.h"
#include "GameDatabase.h"
#include "GameList.h"
#include "Host.h"
#include "INISettingsInterface.h"
#include "ImGui/FullscreenUI.h"
#include "ImGui/ImGuiOverlays.h"
#include "Input/InputManager.h"
#include "IopBios.h"
#include "IopThread/IopPlacement.h"
#include "IopThread/IopThreadVm.h"
#include "MTGS.h"
#include "MTVU.h"
#include "PINE.h"
#include "Patch.h"
#include "PerformanceMetrics.h"
#include "R3000A.h"
#include "R5900.h"
#include "Recording/InputRecording.h"
#include "Recording/InputRecordingControls.h"
#include "SIO/Memcard/MemoryCardFile.h"
#include "SIO/Pad/Pad.h"
#include "SIO/Sio.h"
#include "SIO/Sio0.h"
#include "SIO/Sio2.h"
#include "SPU2/spu2.h"
#include "SupportURLs.h"
#include "USB/USB.h"
#include "Vif_Dynarec.h"
#include "VMManager.h"
#include "ps2/BiosTools.h"
#include "common/ARCADE.h"
#if defined(EMUCOREX_ANDROID_JIT)
#include "arm64/vu/microVU_ProgCache-arm64.h"
#include "arm64/vuaot/VuAotLive.h"
#endif
#if defined(__ANDROID__)
#include "emucorex/android_adpf.h"
#include <array>
#include <bit>
#endif
#if defined(__ANDROID__) && defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
#include <sys/system_properties.h>
#endif

#include "common/Console.h"
#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/FPControl.h"
#include "common/ScopedGuard.h"
#include "common/SettingsWrapper.h"
#include "common/SmallString.h"
#include "common/StringUtil.h"
#include "common/Threading.h"
#include "common/Timer.h"
#include "common/emitter/x86emitter.h"

#include "IconsFontAwesome.h"
#include "IconsPromptFont.h"
#include "cpuinfo.h"
#include "discord_rpc.h"
#include "fmt/format.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <sstream>
#include <common/RedtapeWilCom.h>

#ifdef __ANDROID__
std::string ResolveArcadeAssetUriJNI(const char* manifest_uri, const char* relative_path);
#endif

#ifdef _WIN32
#include "common/RedtapeWindows.h"
#include <objbase.h>
#include <timeapi.h>
#include <powrprof.h>
#include <wil/com.h>
#include <dxgi.h>
#endif

#ifdef __APPLE__
#include "common/Darwin/DarwinMisc.h"
#endif

namespace VMManager
{
	static void SetDefaultLoggingSettings(SettingsInterface& si);
	static void UpdateLoggingSettings(SettingsInterface& si);

	static void LogCPUCapabilities();
	static void InitializeCPUProviders();
	static void ShutdownCPUProviders();
	static void UpdateCPUImplementations();

	static void ApplyGameFixes();
	static bool UpdateGameSettingsLayer();
	static void CheckForConfigChanges(const Pcsx2Config& old_config);
	static void CheckForCPUConfigChanges(const Pcsx2Config& old_config);
	static void CheckForGSConfigChanges(const Pcsx2Config& old_config);
	static void CheckForEmulationSpeedConfigChanges(const Pcsx2Config& old_config);
	static void CheckForPatchConfigChanges(const Pcsx2Config& old_config);
	static void CheckForDEV9ConfigChanges(const Pcsx2Config& old_config);
	static void CheckForMemoryCardConfigChanges(const Pcsx2Config& old_config);
	static void CheckForMiscConfigChanges(const Pcsx2Config& old_config);
	static void EnforceAchievementsChallengeModeSettings();
	static void LogUnsafeSettingsToConsole(const std::string& messages);
	static void WarnAboutUnsafeSettings();

	static bool AutoDetectSource(const std::string& filename, Error* error = nullptr);
	static void UpdateDiscDetails(bool booting);
	static void ClearDiscDetails();
	static void HandleELFChange(bool verbose_patches_if_changed);
	static void UpdateELFInfo(std::string elf_path);
	static void ClearELFInfo();
	static void ReportGameChangeToHost();
	static bool HasBootedELF();
	static bool HasValidOrInitializingVM();
	static void PrecacheCDVDFile();

	static std::string GetCurrentSaveStateFileName(s32 slot, bool backup = false);
	static bool DoLoadState(const char* filename, Error* error = nullptr);
	static void DoSaveState(const char* filename, s32 slot_for_message, bool zip_on_thread, bool backup_old_state, std::function<void(const std::string&)> error_callback, std::function<void(bool)> completion_callback = {});
	static void ZipSaveState(std::unique_ptr<ArchiveEntryList> elist,
		std::unique_ptr<SaveStateScreenshotData> screenshot, const char* filename,
		s32 slot_for_message, std::function<void(const std::string&)> error_callback, std::function<void(bool)> completion_callback);
	static void ZipSaveStateOnThread(std::unique_ptr<ArchiveEntryList> elist,
		std::unique_ptr<SaveStateScreenshotData> screenshot, std::string filename,
		s32 slot_for_message, std::function<void(const std::string&)> error_callback, std::function<void(bool)> completion_callback);

	static void LoadSettings();
	static void LoadCoreSettings(SettingsInterface& si);
	static void ApplyCoreSettings();
	static void LoadInputBindings(SettingsInterface& si, std::unique_lock<std::mutex>& lock);
	static bool HasAnyBindingsForPad(const SettingsInterface& si, u32 port);
	static void WarnAboutUnconfiguredController();
	static void UpdateInhibitScreensaver(bool allow);
	static void AccumulateSessionPlaytime();
	static void ResetResumeTimestamp();
	static void SaveSessionTime(const std::string& prev_serial);
	static void ReloadPINE();

	static float GetTargetSpeedForLimiterMode(LimiterModeType mode);
	static void ResetFrameLimiter();

	static void SetTimerResolutionIncreased(bool enabled);
	static void SetHardwareDependentDefaultSettings(SettingsInterface& si);
	static void EnsureCPUInfoInitialized();
	static void SetEmuThreadAffinities();

	static void InitializeDiscordPresence();
	static void ShutdownDiscordPresence();
	static void PollDiscordPresence();
} // namespace VMManager

static constexpr u32 SETTINGS_VERSION = 1;

static void ApplyManualCpuModeOverrides(Pcsx2Config& config, SettingsInterface& si);

static std::unique_ptr<INISettingsInterface> s_game_settings_interface;
static std::unique_ptr<INISettingsInterface> s_input_settings_interface;

static bool s_log_block_system_console = false;
static bool s_log_force_file_log = false;

static std::atomic<VMState> s_state{VMState::Shutdown};
static bool s_cpu_implementation_changed = false;
static Threading::ThreadHandle s_vm_thread_handle;

static std::deque<std::thread> s_save_state_threads;
static std::mutex s_save_state_threads_mutex;

static std::recursive_mutex s_info_mutex;
static std::string s_arcade_gameid;
static std::string s_disc_serial;
static std::string s_disc_elf;
static std::string s_disc_version;
static std::string s_title;
static std::string s_title_en_search;
static std::string s_title_en_replace;
static u32 s_disc_crc;
static u32 s_current_crc;
static u32 s_elf_entry_point = 0xFFFFFFFFu;
static std::string s_elf_path;
static std::pair<u32, u32> s_elf_text_range;
static bool s_elf_executed = false;
static std::string s_elf_override;
static std::string s_acgame;
static std::string s_acgame_serial;
std::string ArcadeiLinkID;
static std::string s_input_profile_name;
static u32 s_frame_advance_count = 0;
static bool s_fast_boot_requested = false;
static bool s_gs_open_on_initialize = false;
static bool s_thread_affinities_set = false;
static bool s_acgame_sys246 = false;
static bool s_acgame_sys256 = false;
static std::string s_arcade_boot_program;
static std::string s_arcade_card1;
static std::string s_arcade_card2;
static std::string s_arcade_usb1;
static std::string s_arcade_usb2;

static void ResetArcadeState()
{
	if (!s_acgame.empty())
		ACATA::TH::IO_CloseImage();
	ACATA::Reset();
	ACATAPI::Reset();
	ACCORE::Reset();
	ACRAM::Reset();
	ACJV::SetGameId({});
	ACJV::SetMode(JVS_MODE::DEFAULT);
	s_acgame = {};
	s_acgame_serial = {};
	s_arcade_gameid = {};
	ArcadeiLinkID = {};
	s_acgame_sys246 = false;
	s_acgame_sys256 = false;
	s_arcade_boot_program = {};
	s_arcade_card1 = {};
	s_arcade_card2 = {};
	s_arcade_usb1 = {};
	s_arcade_usb2 = {};
	ACSRAM::filepath = {};
	PS2CLK = PS2CLK_DEFAULT;
	PSXCLK = 36864000;
}

static LimiterModeType s_limiter_mode = LimiterModeType::Nominal;
static s64 s_limiter_ticks_per_frame = 0;
static u64 s_limiter_frame_start = 0;
#if defined(__ANDROID__)
static u64 s_adpf_work_start_ticks = 0;
static void SyncAndroidAdpfState(bool mtvu);
#endif
static float s_target_speed = 0.0f;
static bool s_target_speed_can_sync_to_host = false;
static bool s_target_speed_synced_to_host = false;
static bool s_use_vsync_for_timing = false;

// Used to track play time. We use a monotonic timer here, in case of clock changes.
static u64 s_session_resume_timestamp = 0;
static u64 s_session_accumulated_playtime = 0;

static bool s_screensaver_inhibited = false;

static bool s_discord_presence_active = false;
static time_t s_discord_presence_time_epoch;
static const char* s_discord_presence_app_id = "1458595419499139094";
static const char* s_discord_presence_large_image_key = "4k-pcsx2";
static const char* s_discord_presence_large_image_text = "PCSX2 PS2 Emulator";

// Making GSDumpReplayer.h dependent on R5900.h is a no-no, since the GS uses it.
extern R5900cpu GSDumpReplayerCpu;

bool VMManager::PerformEarlyHardwareChecks(const char** error)
{
#define COMMON_DOWNLOAD_MESSAGE "PCSX2 builds can be downloaded from https://pcsx2.net/downloads/"

#if defined(ARCH_X86)
	// On Windows, this gets called as a global object constructor, before any of our objects are constructed.
	// So, we have to put it on the stack instead.
	cpuinfo_initialize();

	if (!cpuinfo_has_x86_sse4_1())
	{
		*error =
			"PCSX2 requires the Streaming SIMD 4.1 Extensions instruction set, which your CPU does not support.\n\n"
			"SSE4.1 is now a minimum requirement for PCSX2. You should either upgrade your CPU, or use an older build "
			"such as 1.6.0.\n\n" COMMON_DOWNLOAD_MESSAGE;
		return false;
	}

#if _M_SSE >= 0x0501
	if (!cpuinfo_has_x86_avx2())
	{
		*error = "This build of PCSX2 requires the Advanced Vector Extensions 2 instruction set, which your CPU does "
				 "not support.\n\n"
				 "You should download and run the SSE4.1 build of PCSX2 instead, or upgrade to a CPU that supports "
				 "AVX2 to use this build.\n\n" COMMON_DOWNLOAD_MESSAGE;
		return false;
	}
#endif
#elif defined(ARCH_ARM64)
	// Check page size. If it doesn't match, it is a fatal error.
	const size_t runtime_host_page_size = HostSys::GetRuntimePageSize();
	if (__pagesize != runtime_host_page_size)
	{
		*error = "Page size mismatch. This build cannot run on your system.\n\n" COMMON_DOWNLOAD_MESSAGE;
		return false;
	}
#endif

#undef COMMON_DOWNLOAD_MESSAGE
	return true;
}

VMState VMManager::GetState()
{
	return s_state.load(std::memory_order_acquire);
}

void VMManager::AccumulateSessionPlaytime()
{
	s_session_accumulated_playtime += static_cast<u64>(Common::Timer::GetCurrentValue()) - s_session_resume_timestamp;
}

void VMManager::ResetResumeTimestamp()
{
	s_session_resume_timestamp = static_cast<u64>(Common::Timer::GetCurrentValue());
}

void VMManager::SetState(VMState state)
{
	// Some state transitions aren't valid.
	const VMState old_state = s_state.load(std::memory_order_acquire);
	pxAssert(state != VMState::Initializing && state != VMState::Shutdown);
	SetTimerResolutionIncreased(state == VMState::Running);
	s_state.store(state, std::memory_order_release);

	if (state != VMState::Stopping && (state == VMState::Paused || old_state == VMState::Paused))
	{
		const bool paused = (state == VMState::Paused);
		if (paused)
		{
			const EmuCoreXLatency::Span span("pause.iop");
			IopThread::OnVmPaused(true);
		}
		if (paused)
		{
			// Stop consuming audio before the CPU waits for VU/GS to drain. Otherwise
			// the producer gap can underrun the output and disturb the stretcher on resume.
			{
				const EmuCoreXLatency::Span span("pause.audio");
				SPU2::SetOutputPaused(true);
			}
			if (THREAD_VU1)
			{
				const EmuCoreXLatency::Span span("pause.vu.wait");
				vu1Thread.WaitVU();
			}
			{
				const EmuCoreXLatency::Span span("pause.gs.wait");
				MTGS::WaitGS(false);
			}
			InputManager::PauseVibration();
		}
		else
		{
			const EmuCoreXLatency::Span span("resume.audio");
			SPU2::SetOutputPaused(false);
		}

		if (!paused) IopThread::OnVmPaused(false);
		Achievements::OnVMPaused(paused);

		UpdateInhibitScreensaver(!paused && EmuConfig.InhibitScreensaver);

		if (paused)
		{
			Host::OnVMPaused();
			AccumulateSessionPlaytime();
		}
		else
		{
			FullscreenUI::OnVMResumed();
			Host::OnVMResumed();
			ResetResumeTimestamp();
			// AAudio may wait for an asynchronous pause or a device recovery. Count frame
			// time only once that wait and the rest of the resume transition have finished.
			PerformanceMetrics::Reset();
			ResetFrameLimiter();
		}
	}
	else if (state == VMState::Stopping && old_state == VMState::Running)
	{
		// If stopping, break execution as soon as possible.
		Cpu->ExitExecution();
	}
}

bool VMManager::HasValidVM()
{
	const VMState state = s_state.load(std::memory_order_acquire);
	return (state >= VMState::Running && state <= VMState::Resetting);
}

bool VMManager::HasValidOrInitializingVM()
{
	const VMState state = s_state.load(std::memory_order_acquire);
	return (state >= VMState::Initializing && state <= VMState::Resetting);
}

std::string VMManager::GetDiscPath()
{
	std::unique_lock lock(s_info_mutex);
	return CDVDsys_GetFile(CDVDsys_GetSourceType());
}

std::string VMManager::GetDiscSerial()
{
	std::unique_lock lock(s_info_mutex);
	return s_disc_serial;
}

bool VMManager::IsArcadeActive() { return !s_acgame.empty(); }

bool VMManager::IsArcadeSystem246()
{
	return s_acgame_sys246;
}

const std::string& VMManager::GetArcadeBootProgram()
{
	return s_arcade_boot_program;
}

std::string VMManager::GetDiscELF()
{
	std::unique_lock lock(s_info_mutex);
	return s_disc_elf;
}

std::string VMManager::GetTitle(bool prefer_en)
{
	std::unique_lock lock(s_info_mutex);
	std::string out = s_title;
	if (prefer_en && !s_title_en_search.empty())
	{
		size_t pos = out.find(s_title_en_search);
		if (pos != out.npos)
			out.replace(pos, s_title_en_search.size(), s_title_en_replace);
	}
	return out;
}

u32 VMManager::GetDiscCRC()
{
	std::unique_lock lock(s_info_mutex);
	return s_disc_crc;
}

std::string VMManager::GetDiscVersion()
{
	std::unique_lock lock(s_info_mutex);
	return s_disc_version;
}

u32 VMManager::GetCurrentCRC()
{
	return s_current_crc;
}

const std::string& VMManager::GetCurrentELF()
{
	return s_elf_path;
}

bool VMManager::Internal::CPUThreadInitialize()
{
	Threading::SetNameOfCurrentThread("CPU Thread");
	PerformanceMetrics::SetCPUThread(Threading::ThreadHandle::GetForCallingThread());

	// On Win32, we have a bunch of things which use COM (e.g. SDL, XAudio2, etc).
	// We need to initialize COM first, before anything else does, because otherwise they might
	// initialize it in single-threaded/apartment mode, which can't be changed to multithreaded.
#ifdef _WIN32
	HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	if (FAILED(hr))
	{
		Host::ReportErrorAsync("Error", fmt::format("CoInitializeEx() failed: {:08X}", hr));
		return false;
	}
#endif

	// Use the default rounding mode, just in case it differs on some platform.
	FPControlRegister::SetCurrent(FPControlRegister::GetDefault());

	if (!cpuinfo_initialize())
		Console.Error("cpuinfo_initialize() failed.");

#ifdef _M_X86
	x86Emitter::use_avx = g_cpu.vectorISA >= ProcessorFeatures::VectorISA::AVX;
#endif

	LogCPUCapabilities();

	if (!SysMemory::Allocate())
	{
		Host::ReportErrorAsync("Error", "Failed to allocate VM memory.");
		return false;
	}

	InitializeCPUProviders();

	USBinit();

	// We want settings loaded so we choose the correct renderer for big picture mode.
	// This also sorts out input sources.
	LoadSettings();

	if (EmuConfig.Achievements.Enabled)
		Achievements::Initialize();

	ReloadPINE();

	if (EmuConfig.EnableDiscordPresence)
		InitializeDiscordPresence();

	// Check for advanced settings status and warn the user if its enabled
	if (Host::GetBaseBoolSettingValue("UI", "ShowAdvancedSettings", false))
		Console.Warning("Settings: Advanced Settings are enabled; only proceed if you know what you're doing! No support will be provided if you have the option enabled.");

	return true;
}

void VMManager::Internal::CPUThreadShutdown()
{
	ShutdownDiscordPresence();

	PINEServer::Deinitialize();

	Achievements::Shutdown(false);

	InputManager::CloseSources();
	WaitForSaveStateFlush();

	PerformanceMetrics::SetCPUThread(Threading::ThreadHandle());

	USBshutdown();

	MTGS::ShutdownThread();
	GSJoinSnapshotThreads();

	ShutdownCPUProviders();

	SysMemory::Release();

#ifdef _WIN32
	CoUninitialize();
#endif

	// Ensure emulog gets flushed.
	Log::SetFileOutputLevel(LOGLEVEL_NONE, std::string());

	R5900SymbolImporter.ShutdownWorkerThread();
}

void VMManager::Internal::SetFileLogPath(std::string path)
{
	s_log_force_file_log = Log::SetFileOutputLevel(LOGLEVEL_DEBUG, std::move(path));
}

void VMManager::Internal::SetBlockSystemConsole(bool block)
{
	s_log_block_system_console = block;
}

void VMManager::UpdateLoggingSettings(SettingsInterface& si)
{
#ifdef _DEBUG
	constexpr LOGLEVEL level = LOGLEVEL_DEBUG;
#else
	const LOGLEVEL level = (IsDevBuild || si.GetBoolValue("Logging", "EnableVerbose", false)) ? LOGLEVEL_DEV : LOGLEVEL_INFO;
#endif

	const bool system_console_enabled = !s_log_block_system_console && si.GetBoolValue("Logging", "EnableSystemConsole", false);
	const bool log_window_enabled = !s_log_block_system_console && si.GetBoolValue("Logging", "EnableLogWindow", false);
	const bool file_logging_enabled = s_log_force_file_log || si.GetBoolValue("Logging", "EnableFileLogging", true);

	if (system_console_enabled != Log::IsConsoleOutputEnabled())
		Log::SetConsoleOutputLevel(system_console_enabled ? level : LOGLEVEL_NONE);

		// Debug console only exists on Windows.
#ifdef _WIN32
	const bool debug_console_enabled = IsDebuggerPresent() && si.GetBoolValue("Logging", "EnableDebugConsole", false);
	Log::SetDebugOutputLevel(debug_console_enabled ? level : LOGLEVEL_NONE);
#else
	constexpr bool debug_console_enabled = false;
#endif

	const bool timestamps_enabled = si.GetBoolValue("Logging", "EnableTimestamps", true);
	Log::SetTimestampsEnabled(timestamps_enabled);

	const bool any_logging_sinks = system_console_enabled || log_window_enabled || file_logging_enabled || debug_console_enabled;

	const bool ee_console_enabled = any_logging_sinks && si.GetBoolValue("Logging", "EnableEEConsole", false);
	ConsoleLogging.eeConsole.Enabled = ee_console_enabled;

	ConsoleLogging.iopConsole.Enabled = any_logging_sinks && si.GetBoolValue("Logging", "EnableIOPConsole", false);
	TraceLogging.IOP.R3000A.Enabled = true;
	TraceLogging.IOP.COP2.Enabled = true;
	TraceLogging.IOP.Memory.Enabled = true;
	TraceLogging.SIF.Enabled = true;

	// Input Recording Logs
	ConsoleLogging.recordingConsole.Enabled = any_logging_sinks && si.GetBoolValue("Logging", "EnableInputRecordingLogs", true);
	ConsoleLogging.controlInfo.Enabled = any_logging_sinks && si.GetBoolValue("Logging", "EnableControllerLogs", false);

	// Sync the trace settings with the config.
	EmuConfig.Trace.SyncToConfig();
	// Set the output level if file logging or trace logs have changed.
	if (file_logging_enabled != Log::IsFileOutputEnabled() || (EmuConfig.Trace.Enabled && Log::GetMaxLevel() < LOGLEVEL_TRACE))
	{
		std::string path = Path::Combine(EmuFolders::Logs, "emulog.txt");
		Log::SetFileOutputLevel(file_logging_enabled ? EmuConfig.Trace.Enabled ? LOGLEVEL_TRACE : level : LOGLEVEL_NONE, std::move(path));
	}
}

void VMManager::SetDefaultLoggingSettings(SettingsInterface& si)
{
	si.SetBoolValue("Logging", "EnableSystemConsole", false);
	si.SetBoolValue("Logging", "EnableFileLogging", true);
	si.SetBoolValue("Logging", "EnableTimestamps", true);
	si.SetBoolValue("Logging", "EnableEESIOInput", false);
	si.SetBoolValue("Logging", "EnableVerbose", false);
	si.SetBoolValue("Logging", "EnableEEConsole", false);
	si.SetBoolValue("Logging", "EnableIOPConsole", false);
	si.SetBoolValue("Logging", "EnableInputRecordingLogs", true);
	si.SetBoolValue("Logging", "EnableControllerLogs", false);
	si.SetBoolValue("Arcade", "ATAVerboseReads", false);
	si.SetBoolValue("Arcade", "SRAMVerboseReads", false);
	si.SetBoolValue("Arcade", "RAMVerboseReads", false);
	si.SetBoolValue("Arcade", "UARTVerbose", false);

	EmuConfig.Trace.Enabled = false;
	EmuConfig.Trace.EE.bitset = 0;
	EmuConfig.Trace.IOP.bitset = 0;
	EmuConfig.Trace.MISC.bitset = 0;
}

bool VMManager::Internal::CheckSettingsVersion()
{
	SettingsInterface* bsi = Host::Internal::GetBaseSettingsLayer();

	uint settings_version;
	return (bsi->GetUIntValue("UI", "SettingsVersion", &settings_version) && settings_version == SETTINGS_VERSION);
}

void VMManager::Internal::LoadStartupSettings()
{
	SettingsInterface* bsi = Host::Internal::GetBaseSettingsLayer();
	EmuFolders::LoadConfig(*bsi);
	EmuFolders::EnsureFoldersExist();

	// We need to create the console window early, otherwise it appears behind the main window.
	UpdateLoggingSettings(*bsi);

#ifdef ENABLE_RAINTEGRATION
	// RAIntegration switch must happen before the UI is created.
	if (Host::GetBaseBoolSettingValue("Achievements", "UseRAIntegration", false))
		Achievements::SwitchToRAIntegration();
#endif
}

void VMManager::SetDefaultSettings(
	SettingsInterface& si, bool folders, bool core, bool controllers, bool hotkeys, bool ui)
{
	FPControlRegisterBackup fpcr_backup(FPControlRegister::GetDefault());

	if (si.GetUIntValue("UI", "SettingsVersion", 0u) != SETTINGS_VERSION)
		si.SetUIntValue("UI", "SettingsVersion", SETTINGS_VERSION);

	if (folders)
		EmuFolders::SetDefaults(si);
	if (core)
	{
		Pcsx2Config temp_config;
		SettingsSaveWrapper ssw(si);
		temp_config.LoadSave(ssw);

		// Settings not part of the Pcsx2Config struct.
		si.SetBoolValue("EmuCore", "EnableFastBoot", true);

		SetHardwareDependentDefaultSettings(si);
		SetDefaultLoggingSettings(si);
	}
	if (controllers)
	{
		Pad::SetDefaultControllerConfig(si);
		USB::SetDefaultConfiguration(&si);
		ACJV::SetDefaultConfiguration(si);
	}
	if (hotkeys)
		Pad::SetDefaultHotkeyConfig(si);
	if (ui)
		Host::SetDefaultUISettings(si);
}

void VMManager::LoadSettings()
{
	// Switch the rounding mode back to the system default for loading settings.
	// We might have a different mode, because this can be called during setting updates while a VM is active,
	// and the rounding mode has an impact on the conversion of floating-point values to/from strings.
	FPControlRegisterBackup fpcr_backup(FPControlRegister::GetDefault());

	std::unique_lock<std::mutex> lock = Host::GetSettingsLock();
	SettingsInterface* si = Host::GetSettingsInterface();
	LoadCoreSettings(*si);
	Pad::LoadConfig(*si);
	ACJV::LoadConfig(*si);
	Host::LoadSettings(*si, lock);
	InputManager::ReloadSources(*si, lock);
	LoadInputBindings(*si, lock);
	UpdateLoggingSettings(*si);

	if (HasValidOrInitializingVM())
	{
		WarnAboutUnsafeSettings();
		ApplyGameFixes();
	}
}

void VMManager::ReloadInputSources()
{
	FPControlRegisterBackup fpcr_backup(FPControlRegister::GetDefault());
	std::unique_lock<std::mutex> lock = Host::GetSettingsLock();
	SettingsInterface* si = Host::GetSettingsInterface();
	InputManager::ReloadSources(*si, lock);

	// skip loading bindings if we're not running, since it'll get done on startup anyway
	if (HasValidVM())
		LoadInputBindings(*si, lock);
}

void VMManager::ReloadInputBindings(bool force)
{
	// skip loading bindings if we're not running, since it'll get done on startup anyway
	if (!force && !HasValidVM())
		return;

	FPControlRegisterBackup fpcr_backup(FPControlRegister::GetDefault());
	std::unique_lock<std::mutex> lock = Host::GetSettingsLock();
	SettingsInterface* si = Host::GetSettingsInterface();
	LoadInputBindings(*si, lock);
}

void VMManager::LoadCoreSettings(SettingsInterface& si)
{
	SettingsLoadWrapper slw(si);
	EmuConfig.LoadSave(slw);
	Patch::ApplyPatchSettingOverrides();

	// Achievements hardcore mode disallows setting some configuration options.
	EnforceAchievementsChallengeModeSettings();
	ApplyManualCpuModeOverrides(EmuConfig, si);

	// Remove any user-specified hacks in the config (we don't want stale/conflicting values when it's globally disabled).
	EmuConfig.GS.MaskUserHacks();
	EmuConfig.GS.MaskUpscalingHacks();

	// Force MTVU off when playing back GS dumps, it doesn't get used.
	if (GSDumpReplayer::IsReplayingDump())
		EmuConfig.Speedhacks.vuThread = false;
}

void VMManager::LoadInputBindings(SettingsInterface& si, std::unique_lock<std::mutex>& lock)
{
	// Hotkeys use the base configuration, except if the custom hotkeys option is enabled.
	if (SettingsInterface* isi = Host::Internal::GetInputSettingsLayer())
	{
		const bool use_profile_hotkeys = isi->GetBoolValue("Pad", "UseProfileHotkeyBindings", false);
		if (use_profile_hotkeys)
		{
			InputManager::ReloadBindings(si, *isi, *isi, true, true);
		}
		else
		{
			// Temporarily disable the input profile layer, so it doesn't take precedence.
			Host::Internal::SetInputSettingsLayer(nullptr, lock);
			InputManager::ReloadBindings(si, *isi, si, true, false);
			Host::Internal::SetInputSettingsLayer(s_input_settings_interface.get(), lock);
		}
	}
	else
	{
		InputManager::ReloadBindings(si, si, si, false, false);
	}
}

bool VMManager::HasAnyBindingsForPad(const SettingsInterface& si, u32 port)
{
	if (port >= Pad::NUM_CONTROLLER_PORTS)
		return false;

	const std::string section = Pad::GetConfigSection(port);
	const Pad::ControllerInfo* info = Pad::GetConfigControllerType(si, section.c_str(), port);
	if (!info || info->type == Pad::ControllerType::NotConnected)
		return false;

	for (const InputBindingInfo& binding : info->bindings)
	{
		if (!si.GetStringList(section.c_str(), binding.name).empty())
			return true;
	}

	return false;
}

void VMManager::WarnAboutUnconfiguredController()
{
	if (!s_acgame.empty())
		return;

	std::unique_lock<std::mutex> lock = Host::GetSettingsLock();
	SettingsInterface* si = Host::GetSettingsInterface();
	if (!si || HasAnyBindingsForPad(*si, 0))
		return;

	Host::AddIconOSDMessage("ControllerNotConfigured", ICON_FA_GAMEPAD,
		TRANSLATE_STR("VMManager", "Controller 1 has no input bindings configured."), Host::OSD_WARNING_DURATION);
}

static bool ShouldDisableVU0RecompilerForGame(const std::string& serial)
{
	return serial == "SLUS-20870" || serial == "SLUS-21285" ||
	       serial == "SLES-53390" || serial == "SLES-53391" || serial == "SLES-53672" ||
	       serial == "SLPM-66404" || serial == "TCPS-10158";
}

static int GetClampedCpuModeSetting(SettingsInterface& si, const char* section, const char* key, int fallback)
{
	return std::clamp(si.GetIntValue(section, key, fallback), 0, 3);
}

static void ApplyManualCpuModeOverrides(Pcsx2Config& config, SettingsInterface& si)
{
	const int ee_round_mode = GetClampedCpuModeSetting(si, "EmuCore/CPU", "FPU.Roundmode", 3);
	const int vu0_round_mode = GetClampedCpuModeSetting(si, "EmuCore/CPU", "VU0.Roundmode", 3);
	const int vu1_round_mode = GetClampedCpuModeSetting(si, "EmuCore/CPU", "VU1.Roundmode", 3);
	config.Cpu.FPUFPCR.SetRoundMode(static_cast<FPRoundMode>(ee_round_mode));
	config.Cpu.VU0FPCR.SetRoundMode(static_cast<FPRoundMode>(vu0_round_mode));
	config.Cpu.VU1FPCR.SetRoundMode(static_cast<FPRoundMode>(vu1_round_mode));

	const int ee_clamp_mode = GetClampedCpuModeSetting(si, "EmuCoreX/CPU", "EEClampMode", 1);
	const int vu0_clamp_mode = GetClampedCpuModeSetting(si, "EmuCoreX/CPU", "VU0ClampMode", 1);
	const int vu1_clamp_mode = GetClampedCpuModeSetting(si, "EmuCoreX/CPU", "VU1ClampMode", 1);
	config.Cpu.Recompiler.SetEEClampMode(static_cast<u32>(ee_clamp_mode));
	config.Cpu.Recompiler.vu0Overflow = (vu0_clamp_mode >= 1);
	config.Cpu.Recompiler.vu0ExtraOverflow = (vu0_clamp_mode >= 2);
	config.Cpu.Recompiler.vu0SignOverflow = (vu0_clamp_mode >= 3);
	config.Cpu.Recompiler.vu1Overflow = (vu1_clamp_mode >= 1);
	config.Cpu.Recompiler.vu1ExtraOverflow = (vu1_clamp_mode >= 2);
	config.Cpu.Recompiler.vu1SignOverflow = (vu1_clamp_mode >= 3);

	Console.WriteLn("EmuCoreX: CPU float modes round={ee:%d vu0:%d vu1:%d} clamp={ee:%d vu0:%d vu1:%d}",
		ee_round_mode, vu0_round_mode, vu1_round_mode, ee_clamp_mode, vu0_clamp_mode, vu1_clamp_mode);
}

void VMManager::ApplyGameFixes()
{
	// Pick up fixes the user turned on or off in the GameDB browser without restarting the app.
	GameDatabase::applyUserOverridesIfChanged();

	if (!s_acgame.empty())
	{
		if (const auto* game = GameDatabase::findGame(ACJV::GetGameId()))
		{
			game->applyGameFixes(EmuConfig, EmuConfig.EnableGameFixes);
			game->applyGSHardwareFixes(EmuConfig.GS);
		}
	}

	if (!HasBootedELF() && !GSDumpReplayer::IsReplayingDump())
	{
		// Instant DMA needs to be on for this BIOS (font rendering is broken without it, possible cache issues).
		EmuConfig.Gamefixes.InstantDMAHack = true;

		// Disable user's manual hardware fixes, it might be problematic.
		EmuConfig.GS.ManualUserHacks = false;
		return;
	}

	const GameDatabaseSchema::GameEntry* game = GameDatabase::findGame(s_disc_serial);
	if (!game)
		return;

	game->applyGameFixes(EmuConfig, EmuConfig.EnableGameFixes);
	game->applyGSHardwareFixes(EmuConfig.GS);

	if (ShouldDisableVU0RecompilerForGame(s_disc_serial))
	{
		EmuConfig.Cpu.Recompiler.EnableVU0 = false;
		Console.WriteLn("GameDB: Disabled VU0 recompiler for Ultimate Spider-Man.");
	}

	// Re-remove upscaling fixes, make sure they don't apply at native res.
	// We do this in LoadCoreSettings(), but game fixes get applied afterwards because of the unsafe warning.
	EmuConfig.GS.MaskUpscalingHacks();
}

void VMManager::ApplySettings()
{
	IopThread::VmHold iop_hold;
	Console.WriteLn("Applying settings...");

	// If we're running, ensure the threads are synced.
	if (GetState() == VMState::Running)
	{
		if (THREAD_VU1)
			vu1Thread.WaitVU();
		MTGS::WaitGS(false);
	}

	// Reset to a clean Pcsx2Config. Otherwise things which are optional (e.g. gamefixes)
	// do not use the correct default values when loading.
	Pcsx2Config old_config(std::move(EmuConfig));
	EmuConfig = Pcsx2Config();
	EmuConfig.CopyRuntimeConfig(old_config);
	LoadSettings();
	CheckForConfigChanges(old_config);
}

void VMManager::ApplyCoreSettings()
{
	// Lightweight version of above, called when ELF changes. This should not get called without an active VM.
	pxAssertRel(HasValidOrInitializingVM(), "Reloading core settings requires a valid VM.");
	Console.WriteLn("Applying core settings...");

	IopThread::VmHold iop_hold;

	// If we're running, ensure the threads are synced.
	if (GetState() == VMState::Running)
	{
		if (THREAD_VU1)
			vu1Thread.WaitVU();
		MTGS::WaitGS(false);
	}

	// Reset to a clean Pcsx2Config. Otherwise things which are optional (e.g. gamefixes)
	// do not use the correct default values when loading.
	Pcsx2Config old_config(std::move(EmuConfig));
	EmuConfig = Pcsx2Config();
	EmuConfig.CopyRuntimeConfig(old_config);

	{
		FPControlRegisterBackup fpcr_backup(FPControlRegister::GetDefault());
		std::unique_lock<std::mutex> lock = Host::GetSettingsLock();
		LoadCoreSettings(*Host::GetSettingsInterface());
		WarnAboutUnsafeSettings();
		ApplyGameFixes();
	}

	CheckForConfigChanges(old_config);
}

bool VMManager::ReloadGameSettings()
{
	if (!UpdateGameSettingsLayer())
		return false;

	// Patches must come first, because they can affect aspect ratio/interlacing.
	Patch::UpdateActivePatches(true, false, true, HasValidVM());
	ApplySettings();
	return true;
}

std::string VMManager::GetGameSettingsPath(const std::string_view game_serial, u32 game_crc)
{
	std::string sanitized_serial(Path::SanitizeFileName(game_serial));

	return game_serial.empty() ?
	           Path::Combine(EmuFolders::GameSettings, fmt::format("{:08X}.ini", game_crc)) :
	           Path::Combine(EmuFolders::GameSettings, fmt::format("{}_{:08X}.ini", sanitized_serial, game_crc));
}

std::string VMManager::GetDiscOverrideFromGameSettings(const std::string& elf_path)
{
	std::string iso_path;
	ElfObject elfo;
	if (!elfo.OpenFile(elf_path, false, nullptr))
		return iso_path;

	const u32 crc = elfo.GetCRC();
	if (crc != 0)
	{
		INISettingsInterface si(GetGameSettingsPath(std::string_view(), crc));
		if (si.Load())
		{
			iso_path = si.GetStringValue("EmuCore", "DiscPath");
			if (!iso_path.empty())
				Console.WriteLn(fmt::format("Disc override for ELF at '{}' is '{}'", elf_path, iso_path));
		}
	}

	return iso_path;
}

std::string VMManager::GetInputProfilePath(const std::string_view name)
{
	return Path::Combine(EmuFolders::InputProfiles, fmt::format("{}.ini", name));
}

std::string VMManager::GetDebuggerSettingsFilePath(const std::string_view game_serial, u32 game_crc)
{
	std::string path;
	if (!game_serial.empty() && game_crc != 0)
	{
		auto lock = Host::GetSettingsLock();
		return Path::Combine(EmuFolders::DebuggerSettings, fmt::format("{}_{:08X}.json", game_serial, game_crc));
	}
	return path;
}

std::string VMManager::GetDebuggerSettingsFilePathForCurrentGame()
{
	return GetDebuggerSettingsFilePath(s_disc_serial, s_current_crc);
}

static u32 GetCRCForPatches()
{
	return s_acgame.empty() ? s_current_crc : 0;
}

void VMManager::Internal::UpdateEmuFolders()
{
	const std::string old_cheats_directory(EmuFolders::Cheats);
	const std::string old_patches_directory(EmuFolders::Patches);
	const std::string old_memcards_directory(EmuFolders::MemoryCards);
	const std::string old_textures_directory(EmuFolders::Textures);
	const std::string old_videos_directory(EmuFolders::Videos);

	auto lock = Host::GetSettingsLock();
	EmuFolders::LoadConfig(*Host::Internal::GetBaseSettingsLayer());
	EmuFolders::EnsureFoldersExist();

	if (VMManager::HasValidVM())
	{
		if (EmuFolders::Cheats != old_cheats_directory || EmuFolders::Patches != old_patches_directory)
			Patch::ReloadPatches(s_disc_serial, GetCRCForPatches(), true, false, true, true);

		if (EmuFolders::MemoryCards != old_memcards_directory)
		{
			std::string memcardFilters = "";
			if (const GameDatabaseSchema::GameEntry* game = GameDatabase::findGame(s_disc_serial))
			{
				memcardFilters = game->memcardFiltersAsString();
			}

			AutoEject::SetAll();

			if (!GSDumpReplayer::IsReplayingDump())
				FileMcd_Reopen(memcardFilters.empty() ? s_disc_serial : memcardFilters);
		}

		if (EmuFolders::Textures != old_textures_directory)
		{
			MTGS::RunOnGSThread([]() {
				if (VMManager::HasValidVM())
					GSTextureReplacements::ReloadReplacementMap();
			});
		}

		if (EmuFolders::Videos != old_videos_directory)
		{
			if (VMManager::HasValidVM())
				MTGS::RunOnGSThread(&GSEndCapture);
		}
	}
}

void VMManager::RequestDisplaySize(float scale /*= 0.0f*/)
{
	int iwidth, iheight;
	GSgetInternalResolution(&iwidth, &iheight);
	if (iwidth <= 0 || iheight <= 0)
		return;

	// scale x not y for aspect ratio
	float x_scale;
	switch (GSConfig.AspectRatio)
	{
		case AspectRatioType::RAuto4_3_3_2:
			if (EmuConfig.CurrentCustomAspectRatio > 0.f)
				x_scale = EmuConfig.CurrentCustomAspectRatio / (static_cast<float>(iwidth) / static_cast<float>(iheight));
			else if (GSgetDisplayMode() == GSVideoMode::SDTV_480P)
				x_scale = (3.0f / 2.0f) / (static_cast<float>(iwidth) / static_cast<float>(iheight));
			else
				x_scale = (4.0f / 3.0f) / (static_cast<float>(iwidth) / static_cast<float>(iheight));
			break;
		case AspectRatioType::R4_3:
			x_scale = (4.0f / 3.0f) / (static_cast<float>(iwidth) / static_cast<float>(iheight));
			break;
		case AspectRatioType::R16_9:
			x_scale = (16.0f / 9.0f) / (static_cast<float>(iwidth) / static_cast<float>(iheight));
			break;
		case AspectRatioType::R10_7:
			x_scale = (10.0f / 7.0f) / (static_cast<float>(iwidth) / static_cast<float>(iheight));
			break;
		case AspectRatioType::Stretch:
		default:
			x_scale = 1.0f;
			break;
	}

	float width = static_cast<float>(iwidth) * x_scale;
	float height = static_cast<float>(iheight);

	if (scale != 0.0f)
	{
		// unapply the upscaling, then apply the scale
		scale = (1.0f / GSConfig.UpscaleMultiplier) * scale;
		width *= scale;
		height *= scale;
	}

	iwidth = std::max(static_cast<int>(std::lroundf(width)), 1);
	iheight = std::max(static_cast<int>(std::lroundf(height)), 1);

	Host::RequestResizeHostDisplay(iwidth, iheight);
}

std::string VMManager::GetSerialForGameSettings()
{
	std::unique_lock lock(s_info_mutex);
	if (!s_acgame_serial.empty())
		return s_acgame_serial;

	// Loose ELF overrides do not inherit disc-specific settings.
	return s_elf_override.empty() ? std::string(s_disc_serial) : std::string();
}

bool VMManager::UpdateGameSettingsLayer()
{
	std::unique_ptr<INISettingsInterface> new_interface;
	if (s_disc_crc != 0 || !s_acgame.empty())
	{
		const std::string game_serial = GetSerialForGameSettings();
		std::string filename(GetGameSettingsPath(game_serial, s_disc_crc));
		if (!FileSystem::FileExists(filename.c_str()) && s_acgame.empty())
		{
			if (!game_serial.empty())
				filename = GetGameSettingsPath(game_serial, 0);
			if (!FileSystem::FileExists(filename.c_str()))
				filename = GetGameSettingsPath({}, s_disc_crc);
		}

		if (FileSystem::FileExists(filename.c_str()))
		{
			Console.WriteLn("Loading game settings from '%s'...", filename.c_str());
			new_interface = std::make_unique<INISettingsInterface>(std::move(filename));
			if (!new_interface->Load())
			{
				Console.Error("Failed to parse game settings ini '%s'", new_interface->GetFileName().c_str());
				new_interface.reset();
			}
		}
		else
		{
			DevCon.WriteLn("No game settings found (tried '%s')", filename.c_str());
		}
	}

	if (!s_acgame.empty())
	{
		if (!new_interface)
			new_interface = std::make_unique<INISettingsInterface>(
				GetGameSettingsPath(GetSerialForGameSettings(), 0));
		if (!s_arcade_card1.empty())
			new_interface->SetStringValue("MemoryCards", "Slot1_Filename", s_arcade_card1.c_str());
		if (!s_arcade_card2.empty())
			new_interface->SetStringValue("MemoryCards", "Slot2_Filename", s_arcade_card2.c_str());
		new_interface->SetStringValue("USB1", "Type", s_arcade_usb1.c_str());
		new_interface->SetStringValue("USB2", "Type", s_arcade_usb2.c_str());
	}

	std::string input_profile_name;
	if (new_interface)
		new_interface->GetStringValue("EmuCore", "InputProfileName", &input_profile_name);

	if (!s_game_settings_interface && !new_interface && s_input_profile_name == input_profile_name)
		return false;

	auto lock = Host::GetSettingsLock();
	Host::Internal::SetGameSettingsLayer(new_interface.get(), lock);
	s_game_settings_interface = std::move(new_interface);

	std::unique_ptr<INISettingsInterface> input_interface;
	if (!input_profile_name.empty())
	{
		const std::string filename(GetInputProfilePath(input_profile_name));
		if (FileSystem::FileExists(filename.c_str()))
		{
			Console.WriteLn("Loading input profile from '%s'...", filename.c_str());
			input_interface = std::make_unique<INISettingsInterface>(std::move(filename));
			if (!input_interface->Load())
			{
				Console.Error("Failed to parse input profile ini '%s'", input_interface->GetFileName().c_str());
				input_interface.reset();
				input_profile_name = {};
			}
		}
		else
		{
			DevCon.WriteLn("No game settings found (tried '%s')", filename.c_str());
			input_profile_name = {};
		}
	}

	Host::Internal::SetInputSettingsLayer(input_interface.get(), lock);
	s_input_settings_interface = std::move(input_interface);
	s_input_profile_name = std::move(input_profile_name);
	return true;
}

void VMManager::UpdateDiscDetails(bool booting)
{
	std::string memcardFilters;
	{
		// Only need to protect writes with the mutex.
		std::unique_lock lock(s_info_mutex);
		const std::string old_serial = std::move(s_disc_serial);
		const u32 old_crc = s_disc_crc;
		bool serial_is_valid = false;
		std::string title;

		if (GSDumpReplayer::IsReplayingDump())
		{
			s_disc_serial = GSDumpReplayer::GetDumpSerial();
			s_disc_crc = GSDumpReplayer::GetDumpCRC();
			s_disc_elf = {};
			s_disc_version = {};
			serial_is_valid = !s_disc_serial.empty();
		}
		else if (CDVDsys_GetSourceType() != CDVD_SourceType::NoDisc)
		{
			cdvdGetDiscInfo(&s_disc_serial, &s_disc_elf, &s_disc_version, &s_disc_crc, nullptr);
			// A CD-backed arcade title is identified by the manifest's NM game ID,
			// not by any retail-style serial which happens to be present in its image.
			if (!s_acgame_serial.empty())
				s_disc_serial = s_acgame_serial;
			serial_is_valid = !s_disc_serial.empty();
		}
		else if (!s_acgame.empty())
		{
			s_disc_serial = s_arcade_gameid;
			title = s_title;
			s_disc_version = {};
			s_disc_crc = 0;
			serial_is_valid = !s_disc_serial.empty();
		}
		else if (!s_elf_override.empty())
		{
			s_disc_serial = Path::GetFileTitle(s_elf_override);
			s_disc_version = {};
			s_disc_crc = 0; // set below
		}
		else
		{
			s_disc_serial = BiosSerial;
			s_disc_version = {};
			s_disc_crc = 0;
			title = fmt::format(TRANSLATE_FS("VMManager", "PS2 BIOS ({})"), BiosZone);
		}

		// If we're booting an ELF, use its CRC, not the disc (if any).
		if (!s_elf_override.empty())
			s_disc_crc = cdvdGetElfCRC(s_elf_override);
		if (!s_acgame.empty())
			s_disc_crc = 0;

		if (!booting && s_disc_serial == old_serial && s_disc_crc == old_crc)
		{
			Console.WriteLn("Skipping disc details update, no change.");
			return;
		}

		SaveSessionTime(old_serial);

		s_title_en_search.clear();
		s_title_en_replace.clear();
		std::string custom_title = GameList::GetCustomTitleForPath(CDVDsys_GetFile(CDVDsys_GetSourceType()));
		if (serial_is_valid)
		{
			if (const GameDatabaseSchema::GameEntry* game = GameDatabase::findGame(s_disc_serial))
			{
				if (!game->name_en.empty())
				{
					s_title_en_search = game->name;
					s_title_en_replace = game->name_en;
				}

				std::string game_title = custom_title.empty() ? game->name : std::move(custom_title);

				// Append the ELF override if we're using it with a disc.
				if (!s_elf_override.empty())
				{
					title = fmt::format(
						"{} [{}]", game_title, Path::GetFileTitle(s_elf_override));
				}
				else
				{
					title = std::move(game_title);
				}

				memcardFilters = game->memcardFiltersAsString();
			}
			else
			{
				Console.Warning(fmt::format("Serial '{}' not found in GameDB.", s_disc_serial));
			}
		}

		if (title.empty())
		{
			title = std::move(custom_title);
		}

		if (title.empty())
		{
			if (!s_disc_serial.empty())
				title = fmt::format("{} [?]", s_disc_serial);
			else if (!s_disc_elf.empty())
				title = fmt::format("{} [?]", Path::GetFileName(IsoReader::RemoveVersionIdentifierFromPath(s_disc_elf)));
			else
				title = TRANSLATE_STR("VMManager", "Unknown Game");
		}

		s_title = std::move(title);
	}

	Console.WriteLn(Color_StrongGreen,
		fmt::format("Disc changed to {}.", Path::GetFileName(CDVDsys_GetFile(CDVDsys_GetSourceType()))));
	Console.WriteLn(Color_StrongGreen, fmt::format("  Name: {}", s_title));
	Console.WriteLn(Color_StrongGreen, fmt::format("  Serial: {}", s_disc_serial));
	Console.WriteLn(Color_StrongGreen, fmt::format("  Version: {}", s_disc_version));
	Console.WriteLn(Color_StrongGreen, fmt::format("  CRC: {:08X}", s_disc_crc));

#if defined(EMUCOREX_ANDROID_JIT)
	// The old live programs must be saved to their old pack before the VU
	// resets open packs for this disc identity.
	if (!booting && (EmuConfig.Cpu.Recompiler.EnableVUProgramCache || EmuConfig.Cpu.Recompiler.EnableVUAot))
	{
		IopThread::VmHold iop_hold;
		if (THREAD_VU1)
			vu1Thread.WaitVU();
		mVUProgCache::SetTitle(s_disc_serial, s_disc_crc);
		vuaot::live::SetTitle(s_disc_serial, s_disc_crc);
		Internal::ClearCPUExecutionCaches();
	}
	else
	{
		mVUProgCache::SetTitle(s_disc_serial, s_disc_crc);
		vuaot::live::SetTitle(s_disc_serial, s_disc_crc);
	}
#endif
	UpdateGameSettingsLayer();
	ApplySettings();

	// Patches are game-dependent, thus should get applied after game settings ia loaded.
	Patch::ReloadPatches(s_disc_serial, HasBootedELF() ? GetCRCForPatches() : 0, true, true, false, false);

	ReportGameChangeToHost();
	if (MTGS::IsOpen())
		MTGS::GameChanged();

	if (!GSDumpReplayer::IsReplayingDump())
	{
		Achievements::GameChanged(s_disc_crc, s_current_crc);
		ReloadPINE();
		UpdateDiscordPresence(s_state.load(std::memory_order_relaxed) == VMState::Initializing);
		FileMcd_Reopen(memcardFilters.empty() ? s_disc_serial : memcardFilters);
	}
}

void VMManager::ClearDiscDetails()
{
	{
		std::unique_lock lock(s_info_mutex);
		s_disc_crc = 0;
		s_title = {};
		s_disc_version = {};
		s_disc_elf = {};
		s_disc_serial = {};
	}
#if defined(EMUCOREX_ANDROID_JIT)
	mVUProgCache::SetTitle({}, 0);
	vuaot::live::SetTitle({}, 0);
#endif
}

void VMManager::HandleELFChange(bool verbose_patches_if_changed)
{
	// Classic chicken and egg problem here. We don't want to update the running game
	// until the game entry point actually runs, because that can update settings, which
	// can flush the JIT, etc. But we need to apply patches for games where the entry
	// point is in the patch (e.g. WRC 4). So. Gross, but the only way to handle it really.
	const u32 crc_to_report = HasBootedELF() ? s_current_crc : 0;

	ReportGameChangeToHost();
	Achievements::GameChanged(s_disc_crc, crc_to_report);

	Console.WriteLn(Color_StrongOrange, fmt::format("ELF changed, active CRC {:08X} ({})", crc_to_report, s_elf_path));
	Patch::ReloadPatches(s_disc_serial, HasBootedELF() ? GetCRCForPatches() : 0, false, false, false, verbose_patches_if_changed);
	ApplyCoreSettings();
}

void VMManager::UpdateELFInfo(std::string elf_path)
{
	Error error;
	ElfObject elfo;
	if (elf_path.empty() || !cdvdLoadElf(&elfo, elf_path, false, &error))
	{
		if (!elf_path.empty())
			Console.Error(fmt::format("Failed to read ELF being loaded: {}: {}", elf_path, error.GetDescription()));

		s_elf_path = {};
		s_elf_text_range = {};
		s_elf_entry_point = 0xFFFFFFFFu;
		s_current_crc = 0;
		return;
	}

	elfo.LoadHeaders();
	s_current_crc = elfo.GetCRC();
	s_elf_entry_point = elfo.GetEntryPoint();
	s_elf_text_range = elfo.GetTextRange();
	s_elf_path = std::move(elf_path);

	R5900SymbolImporter.OnElfChanged(elfo.ReleaseData(), s_elf_path);
}

void VMManager::ClearELFInfo()
{
	s_current_crc = 0;
	s_elf_executed = false;
	s_elf_text_range = {};
	s_elf_path = {};
	s_elf_entry_point = 0xFFFFFFFFu;
}

void VMManager::ReportGameChangeToHost()
{
	const std::string& disc_path = CDVDsys_GetFile(CDVDsys_GetSourceType());
	const u32 crc_to_report = HasBootedELF() ? s_current_crc : 0;
	const bool prefer_english = Host::GetBaseBoolSettingValue("UI", "PreferEnglishGameList", false);
	const std::string game_title = GetTitle(prefer_english);
	FullscreenUI::GameChanged(disc_path, s_disc_serial, game_title, s_disc_crc, crc_to_report);
	Host::OnGameChanged(game_title, s_elf_override, disc_path, s_disc_serial, s_disc_crc, crc_to_report);
}

bool VMManager::HasBootedELF()
{
	return s_current_crc != 0 && s_elf_executed;
}

static bool IsAndroidContentUri(std::string_view path)
{
	return StringUtil::StartsWithNoCase(path, "content://");
}

static std::string ResolveArcadeAsset(const std::string& manifest, const std::string& relative_path)
{
	if (relative_path.empty())
		return {};

#ifdef __ANDROID__
	if (IsAndroidContentUri(manifest))
		return ResolveArcadeAssetUriJNI(manifest.c_str(), relative_path.c_str());
#endif

	if (Path::IsAbsolute(relative_path))
		return Path::ToNativePath(relative_path);
	return Path::Combine(Path::GetDirectory(manifest), relative_path);
}

static bool ArcadeAssetExists(const std::string& path)
{
	if (path.empty())
		return false;
	if (!IsAndroidContentUri(path))
		return FileSystem::FileExists(path.c_str());
	return static_cast<bool>(FileSystem::OpenManagedCFile(path.c_str(), "rb"));
}

static s64 GetArcadeAssetSize(const std::string& path)
{
	auto file = FileSystem::OpenManagedCFile(path.c_str(), "rb");
	return file ? FileSystem::FSize64(file.get()) : -1;
}

static std::string FindArcadeAsset(const std::string& manifest, const std::string& subdir,
	const std::string& filename)
{
	const std::string candidates[] = {
		Path::Combine(subdir, filename),
		filename,
		Path::Combine("memcards", filename),
		Path::Combine("../memcards", filename),
		Path::Combine("../../memcards", filename),
	};
	for (const std::string& candidate : candidates)
	{
		std::string resolved = ResolveArcadeAsset(manifest, candidate);
		if (ArcadeAssetExists(resolved))
			return resolved;
	}
	return {};
}

static bool CopyArcadeAsset(const std::string& source, const std::string& destination, bool overwrite)
{
	if (source.empty() || (!overwrite && FileSystem::FileExists(destination.c_str())))
		return false;

	auto input = FileSystem::OpenManagedCFile(source.c_str(), "rb");
	if (!input)
		return false;
	auto output = FileSystem::OpenManagedCFile(destination.c_str(), "wb");
	if (!output)
		return false;

	std::array<u8, 64 * 1024> buffer;
	while (const size_t count = std::fread(buffer.data(), 1, buffer.size(), input.get()))
	{
		if (std::fwrite(buffer.data(), 1, count, output.get()) != count)
			return false;
	}
	return std::ferror(input.get()) == 0;
}

static bool IsArcadeAssetAllZero(const std::string& path)
{
	auto input = FileSystem::OpenManagedCFile(path.c_str(), "rb");
	if (!input)
		return false;

	std::array<u8, 4096> buffer;
	bool read_any = false;
	while (const size_t count = std::fread(buffer.data(), 1, buffer.size(), input.get()))
	{
		read_any = true;
		if (std::any_of(buffer.begin(), buffer.begin() + count, [](u8 value) { return value != 0; }))
			return false;
	}
	return read_any && std::ferror(input.get()) == 0;
}

bool VMManager::AutoDetectSource(const std::string& filename, Error* error)
{
	if (!filename.empty())
	{
		if (!FileSystem::FileExists(filename.c_str()))
		{
			Error::SetStringFmt(error, TRANSLATE_FS("VMManager", "Requested filename '{}' does not exist."), filename);
			return false;
		}

		if (IsGSDumpFileName(filename))
		{
			CDVDsys_ChangeSource(CDVD_SourceType::NoDisc);
			return GSDumpReplayer::Initialize(filename.c_str(), error);
		}
		else if (IsElfFileName(filename))
		{
			// alternative way of booting an elf, change the elf override, and (optionally) use the disc
			// specified in the game settings.
			std::string disc_path = GetDiscOverrideFromGameSettings(filename);
			if (!disc_path.empty())
			{
				CDVDsys_SetFile(CDVD_SourceType::Iso, std::move(disc_path));
				CDVDsys_ChangeSource(CDVD_SourceType::Iso);
			}
			else
			{
				CDVDsys_ChangeSource(CDVD_SourceType::NoDisc);
			}

			s_elf_override = filename;
			return true;
		}
		else if (isArcadeManifest(filename))
		{
			s_acgame = filename;
			CDVDsys_ChangeSource(CDVD_SourceType::NoDisc);

			INISettingsInterface ini(filename);
			if (!ini.Load())
			{
				Error::SetStringFmt(error, "Cannot read arcade game manifest '{}'.", filename);
				return false;
			}

			const std::string subdir = ini.GetStringValue("data", "subdir", "");
			const std::string game_id = ini.GetStringValue("game", "gameid", "");
			bool valid_id = game_id.length() == 7 && game_id[0] == 'N' && game_id[1] == 'M';
			for (size_t i = 2; valid_id && i < game_id.length(); i++)
				valid_id = std::isdigit(static_cast<unsigned char>(game_id[i])) != 0;
			if (!valid_id)
			{
				Error::SetStringFmt(error, "Invalid arcade GameID '{}'; expected NM followed by five digits.", game_id);
				return false;
			}

			s_arcade_gameid = s_disc_serial = s_acgame_serial = game_id;
			s_title = ini.GetStringValue("game", "name", game_id.c_str());
			ACJV::SetGameId(game_id);
			if (const GameDatabaseSchema::GameEntry* db_entry = GameDatabase::findGame(game_id))
				s_arcade_boot_program = db_entry->arcadeBootProgram;
			s_arcade_boot_program = ini.GetStringValue(
				"data", "bootprog", s_arcade_boot_program.c_str());

			std::string platform = ini.GetStringValue("game", "platform", "246");
			// Clone manifests in the established Namco set format put the parent set
			// short name in "platform" (for example tekken4a -> tekken4). Resolve the
			// actual board generation from the parent manifest before validating it.
			if (platform != "246" && platform != "256" && platform != "super256")
			{
				const std::string parent_dir = Path::Combine(Path::GetDirectory(filename), "..");
				const std::string parent_manifest = Path::Combine(
					Path::Combine(parent_dir, platform), fmt::format("{}.acgame", platform));
				INISettingsInterface parent_ini(parent_manifest);
				if (parent_ini.Load())
					platform = parent_ini.GetStringValue("game", "platform", platform.c_str());

				// SAF manifests cannot be opened directly through INISettingsInterface.
				// These are the clone families used by the established System 246 set;
				// their assets are still resolved relative to the selected document tree.
				if (platform == "tekken4" || platform == "rrvac" || platform == "timecrs3")
					platform = "246";
			}
			if (platform != "246" && platform != "256" && platform != "super256")
			{
				Error::SetStringFmt(error, "Unsupported arcade platform '{}'.", platform);
				return false;
			}
			s_acgame_sys246 = true;
			s_acgame_sys256 = (platform == "256" || platform == "super256");
			PS2CLK = (platform == "super256") ? PS2CLK_SS256 :
				(s_acgame_sys256 ? PS2CLK_S256 : PS2CLK_DEFAULT);

			// A single user-selected BIOS directory can contain both COH-H ROMs.
			// Select the board-correct image for this launch; regular PS2 launches
			// continue to use the user's configured console BIOS.
			const char* arcade_bios = s_acgame_sys256 ? "r27v1602f.8g" : "r27v1602f.7d";
			if (FileSystem::FileExists(Path::Combine(EmuFolders::Bios, arcade_bios).c_str()))
				EmuConfig.BaseFilenames.Bios = arcade_bios;
			else
				Console.Warning("Preferred System %s BIOS '%s' was not found in '%s'.",
					s_acgame_sys256 ? "256" : "246", arcade_bios, EmuFolders::Bios.c_str());

			ArcadeiLinkID = ini.GetStringValue("data", "256Region", "");
			if (!ArcadeiLinkID.empty() && ArcadeiLinkID != "ASIA4" &&
				ArcadeiLinkID != "ASIA5" && ArcadeiLinkID != "JAPAN")
			{
				Error::SetStringFmt(error, "Invalid System 256 regional signature '{}'.", ArcadeiLinkID);
				return false;
			}

			std::string card = ini.GetStringValue("data", "dongle", "");
			if (!card.empty())
			{
				const std::string source = FindArcadeAsset(filename, subdir, card);
				const std::string card_name(Path::GetFileName(card));
				if (source.empty())
				{
					Error::SetStringFmt(error, "Cannot prepare arcade dongle '{}'.", card);
					return false;
				}

				// System 246/256 dongles are PS2 memory cards containing mc0:/boot.bin.
				// Small board ROMs are commonly mislabeled as the dongle in arcade sets.
				static constexpr s64 MIN_DONGLE_SIZE = 8 * 1024 * 1024;
				const s64 card_size = GetArcadeAssetSize(source);
				if (card_size >= 0 && card_size < MIN_DONGLE_SIZE)
				{
					Error::SetStringFmt(error,
						"Arcade dongle '{}' is only {} bytes. Expected an 8 MB PS2 memory-card dump containing mc0:/boot.bin, not a board ROM.",
						card, card_size);
					return false;
				}

				if (!CopyArcadeAsset(source, Path::Combine(EmuFolders::MemoryCards, card_name), true))
				{
					Error::SetStringFmt(error, "Cannot prepare arcade dongle '{}'.", card);
					return false;
				}
				s_arcade_card1 = card_name;
			}

			card = ini.GetStringValue("data", "card", "");
			if (!card.empty())
			{
				const std::string source = FindArcadeAsset(filename, subdir, card);
				const std::string card_name(Path::GetFileName(card));
				const std::string destination = Path::Combine(EmuFolders::MemoryCards, card_name);
				if (source.empty() || (!FileSystem::FileExists(destination.c_str()) &&
					!CopyArcadeAsset(source, destination, false)))
				{
					Error::SetStringFmt(error, "Cannot prepare arcade memory card '{}'.", card);
					return false;
				}
				s_arcade_card2 = card_name;
			}

			const std::string elf_name = ini.GetStringValue("data", "elf", "");
			// Arcade sets place the boot ELF either next to the manifest or inside its
			// declared subdir. Search the same candidate list as dongle/SRAM assets so
			// flat dumps and clone manifests with a parent-set subdir both launch.
			s_elf_override = FindArcadeAsset(filename, subdir, elf_name);
			if (!ArcadeAssetExists(s_elf_override))
			{
				Error::SetStringFmt(error, "Cannot open arcade boot ELF '{}'.", elf_name);
				return false;
			}
			// A SAF document URI cannot survive the EELOAD "host:" boot: ioman's host_path()
			// canonicalizes away the "//", and the URI is far longer than the rom0:OSDSYS
			// string slot it gets strcpy'd over. Stage the ELF at a short real path instead.
			if (IsAndroidContentUri(s_elf_override))
			{
				const std::string arcade_dir = Path::Combine(EmuFolders::DataRoot, "arcade");
				FileSystem::CreateDirectoryPath(arcade_dir.c_str(), false);
				std::string local_elf = Path::Combine(arcade_dir, game_id + ".elf");
				if (!CopyArcadeAsset(s_elf_override, local_elf, true))
				{
					Error::SetStringFmt(error, "Cannot stage arcade boot ELF '{}'.", elf_name);
					return false;
				}
				s_elf_override = std::move(local_elf);
			}
			EmuConfig.CurrentGameArgs = ini.GetStringValue("data", "args", "");

			const std::string sram_dir = Path::Combine(EmuFolders::DataRoot, "sram");
			FileSystem::CreateDirectoryPath(sram_dir.c_str(), false);
			ACSRAM::filepath = Path::Combine(sram_dir, game_id + ".bin");
			const std::string sram_name = ini.GetStringValue("data", "sram", "sram.bin");
			const std::string sram_source = FindArcadeAsset(filename, subdir, sram_name);
			if (!sram_source.empty() &&
				(!FileSystem::FileExists(ACSRAM::filepath.c_str()) || IsArcadeAssetAllZero(ACSRAM::filepath)) &&
				!CopyArcadeAsset(sram_source, ACSRAM::filepath, true))
			{
				Error::SetStringFmt(error, "Cannot prepare arcade SRAM '{}'.", sram_name);
				return false;
			}

			const std::string jvs_name = ini.GetStringValue("data", "jvsmode", "");
			JVS_MODE mode = ACJV::ResolveModeFromGameId(game_id);
			if (jvs_name == "lightgun") mode = JVS_MODE::LIGHTGUN;
			else if (jvs_name == "fighting") mode = JVS_MODE::FIGHTING;
			else if (jvs_name == "drum") mode = JVS_MODE::DRUM;
			else if (jvs_name == "racing") mode = JVS_MODE::DRIVE;
			else if (jvs_name == "standard") mode = JVS_MODE::STANDARD;
			else if (jvs_name == "twinstick") mode = JVS_MODE::TWINSTICK;
			else if (!jvs_name.empty()) mode = JVS_MODE::DEFAULT;
			ACJV::SetMode(mode);

			const bool lightgun = (mode == JVS_MODE::LIGHTGUN);
			const bool two_gun = lightgun && ACJV::GetGunMapping().p2_start != 0;
			s_arcade_usb1 = lightgun ? "guncon2" : "None";
			s_arcade_usb2 = two_gun ? "guncon2" : "None";

			const std::string media_name = ini.GetStringValue("data", "mediasrc", "");
			const std::string media_type = ini.GetStringValue("data", "media", "");
			// Media follows the same layout rules as the ELF: next to the manifest,
			// inside the declared subdir, or in a shared memcards folder.
			const std::string media_path = FindArcadeAsset(filename, subdir, media_name);
			if (!ArcadeAssetExists(media_path))
			{
				Error::SetStringFmt(error, "Cannot open arcade media '{}'.", media_name);
				return false;
			}
			ACATA::SetEnv({}, media_path, media_type);
			if (ACATA::TH::IO_OpenImage() != 0)
			{
				Error::SetString(error, "Cannot open arcade media image.");
				return false;
			}
			if (media_type == "CD")
			{
				CDVDsys_SetFile(CDVD_SourceType::Iso, ACATA::imgpath);
				CDVDsys_ChangeSource(CDVD_SourceType::Iso);
			}

			Console.WriteLnFmt(Color_Green, "Arcade {} ({}) configured from '{}'.", game_id, platform, filename);
			return true;
		}
		else
		{
			// TODO: Maybe we should check if it's a valid iso here...
			CDVDsys_SetFile(CDVD_SourceType::Iso, filename);
			CDVDsys_ChangeSource(CDVD_SourceType::Iso);
			return true;
		}
	}
	else
	{
		// make sure we're not fast booting when we have no filename
		CDVDsys_ChangeSource(CDVD_SourceType::NoDisc);
		return true;
	}
}

void VMManager::PrecacheCDVDFile()
{
	Error error;
	std::unique_ptr<ProgressCallback> progress = Host::CreateHostProgressCallback();
	if (!DoCDVDprecache(progress.get(), &error))
	{
		if (progress->IsCancelled())
		{
			Host::AddIconOSDMessage("PrecacheCDVDFile", ICON_FA_COMPACT_DISC,
				TRANSLATE_STR("VMManager", "CDVD precaching was cancelled."),
				Host::OSD_WARNING_DURATION);
		}
		else
		{
			Host::AddIconOSDMessage("PrecacheCDVDFile", ICON_FA_TRIANGLE_EXCLAMATION,
				fmt::format(TRANSLATE_FS("VMManager", "CDVD precaching failed: {}"), error.GetDescription()),
				Host::OSD_ERROR_DURATION);
		}
	}
}

void VMManager::InitializeAsync(
	const VMBootParameters& boot_params,
	VMBootHardcoreDisableCallback hardcore_disable_callback,
	VMBootDoneCallback done_callback)
{
	Error error;
	VMBootResult result = VMManager::Initialize(boot_params, &error);

	if (result == VMBootResult::PromptDisableHardcoreMode)
	{
		std::string reason;
		if (DebugInterface::getPauseOnEntry())
			reason = TRANSLATE_STR("VMManager", "Boot and Debug");
		else
			reason = TRANSLATE_STR("VMManager", "Resuming state");

		hardcore_disable_callback(reason,
			[boot_params, done_callback = std::move(done_callback)]() {
				VMBootParameters new_boot_params = std::move(boot_params);
				new_boot_params.disable_achievements_hardcore_mode = true;

				Error error;
				VMBootResult result = VMManager::Initialize(new_boot_params, &error);
				done_callback(result, error);
			});

		return;
	}

	done_callback(result, error);
}

VMBootResult VMManager::Initialize(const VMBootParameters& boot_params, Error* error)
{
	const Common::Timer init_timer;
	if (s_state.load(std::memory_order_acquire) != VMState::Shutdown)
	{
		Error::SetString(error, TRANSLATE_STR("VMManager", "The virtual machine is already running."));
		return VMBootResult::StartupFailure;
	}

	// cancel any game list scanning, we need to use CDVD!
	// TODO: we can get rid of this once, we make CDVD not use globals...
	// (or make it thread-local, but that seems silly.)
	Host::CancelGameListRefresh();

	s_state.store(VMState::Initializing, std::memory_order_release);
	s_vm_thread_handle = Threading::ThreadHandle::GetForCallingThread();
	Host::OnVMStarting();
	VMManager::Internal::ResetVMHotkeyState();

	ScopedGuard close_state = [] {
		if (GSDumpReplayer::IsReplayingDump())
			GSDumpReplayer::Shutdown();

		s_elf_override = {};
		ResetArcadeState();
		ClearELFInfo();
		ClearDiscDetails();

		Achievements::GameChanged(0, 0);
		FullscreenUI::GameChanged(s_title, std::string(), s_disc_serial, 0, 0);
		UpdateDiscordPresence(true);
		Host::OnGameChanged(s_title, std::string(), std::string(), s_disc_serial, 0, 0);

		UpdateGameSettingsLayer();
		s_state.store(VMState::Shutdown, std::memory_order_release);
		IopThread::StopThread();
		Host::OnVMDestroyed();
		ApplySettings();
	};

	std::string state_to_load;

	s_elf_override = boot_params.elf_override;
	EmuConfig.CurrentIRX = boot_params.irx_override;
	if (!boot_params.save_state.empty())
		state_to_load = boot_params.save_state;

	// if we're loading an indexed save state, we need to get the serial/crc from the disc.
	if (boot_params.state_index.has_value())
	{
		if (boot_params.filename.empty())
		{
			Error::SetString(error,
				TRANSLATE_STR("VMManager", "Cannot load an indexed save state without a boot filename."));
			return VMBootResult::StartupFailure;
		}

		state_to_load = GetSaveStateFileName(boot_params.filename.c_str(), boot_params.state_index.value());
		if (state_to_load.empty())
		{
			Error::SetString(error,
				TRANSLATE_STR("VMManager", "Could not resolve path for indexed save state load."));
			return VMBootResult::StartupFailure;
		}
	}

	if (!cdvdLock(error))
		return VMBootResult::StartupFailure;

	ScopedGuard unlock_cdvd = &cdvdUnlock;

	// resolve source type
	if (boot_params.source_type.has_value())
	{
		if (boot_params.source_type.value() == CDVD_SourceType::Iso &&
			!FileSystem::FileExists(boot_params.filename.c_str()))
		{
			Error::SetStringFmt(error,
				TRANSLATE_FS("VMManager", "Requested filename '{}' does not exist."), boot_params.filename);
			return VMBootResult::StartupFailure;
		}

		// Use specified source type.
		CDVDsys_SetFile(boot_params.source_type.value(), boot_params.filename);
		CDVDsys_ChangeSource(boot_params.source_type.value());
	}
	else
	{
		// Automatic type detection of boot parameter based on filename.
		if (!AutoDetectSource(boot_params.filename, error))
			return VMBootResult::StartupFailure;
	}

	ScopedGuard close_cdvd_files(&CDVDsys_ClearFiles);

	// Playing GS dumps don't need a BIOS.
	if (!GSDumpReplayer::IsReplayingDump())
	{
		Console.WriteLn("Loading BIOS...");
		if (!LoadBIOS())
		{
			Error::SetStringFmt(error,
				TRANSLATE_FS("VMManager",
					"PCSX2 requires a PlayStation 2 BIOS in order to run.\n\n"
					"For legal reasons, you will need to obtain this BIOS from a PlayStation 2 unit which you own.\n\n"
					"For step-by-step help with this process, please consult the setup guide at {}.\n\n"
					"PCSX2 will be able to run once you've placed your BIOS image inside the folder named \"bios\" within the data directory "
					"(Tools Menu -> Open Data Directory)."),
				PCSX2_DOCUMENTATION_BIOS_URL_SHORTENED);
			return VMBootResult::StartupFailure;
		}

		// Must happen after BIOS load, depends on BIOS version.
		cdvdLoadNVRAM();
	}
	if (!s_acgame.empty())
		ACSRAM::ReadFile();

	Error cdvd_error;
	Console.WriteLn("Opening CDVD...");
	if (!DoCDVDopen(&cdvd_error))
	{
		Error::SetStringFmt(error, TRANSLATE_FS("VMManager", "Failed to open CDVD '{}': {}."),
			Path::GetFileName(CDVDsys_GetFile(CDVDsys_GetSourceType())),
			cdvd_error.GetDescription());
		return VMBootResult::StartupFailure;
	}
	ScopedGuard close_cdvd(&DoCDVDclose);

	// Figure out which game we're running! This also loads game settings.
	UpdateDiscDetails(true);

	ScopedGuard close_memcards(&FileMcd_EmuClose);

	// Read fast boot setting late so it can be overridden per-game.
	// ELFs must be fast booted, and GS dumps are never fast booted.
	s_fast_boot_requested =
		(boot_params.fast_boot.value_or(static_cast<bool>(EmuConfig.EnableFastBoot)) || !s_elf_override.empty()) &&
		(CDVDsys_GetSourceType() != CDVD_SourceType::NoDisc || !s_elf_override.empty()) &&
		!GSDumpReplayer::IsReplayingDump();

	if (!s_elf_override.empty())
	{
		if (!ArcadeAssetExists(s_elf_override))
		{
			Error::SetStringFmt(error,
				TRANSLATE_FS("VMManager", "Requested boot ELF '{}' does not exist."), s_elf_override);
			return VMBootResult::StartupFailure;
		}

		Hle_SetHostRoot(s_elf_override.c_str());
	}
	else if (CDVDsys_GetSourceType() == CDVD_SourceType::Iso)
	{
		Hle_SetHostRoot(CDVDsys_GetFile(CDVDsys_GetSourceType()).c_str());
	}
	else
	{
		Hle_ClearHostRoot();
	}

	// Check for resuming and 'Boot and Debug' with hardcore mode.
	// Why do we need the boot param? Because we need some way of telling BootSystem() that
	// the user allowed HC mode to be disabled, because otherwise we'll ResetHardcoreMode()
	// and send ourselves into an infinite loop.
	if (boot_params.disable_achievements_hardcore_mode || GSDumpReplayer::IsReplayingDump())
		Achievements::DisableHardcoreMode();
	else
		Achievements::ResetHardcoreMode(true);

	if (Achievements::IsHardcoreModeActive() && (!state_to_load.empty() || DebugInterface::getPauseOnEntry()))
		return VMBootResult::PromptDisableHardcoreMode;

	if (boot_params.start_unlimited.value_or(false))
		s_limiter_mode = LimiterModeType::Unlimited;
	else if (boot_params.start_turbo.value_or(false))
		s_limiter_mode = LimiterModeType::Turbo;
	else
		s_limiter_mode = LimiterModeType::Nominal;

	s_target_speed = GetTargetSpeedForLimiterMode(s_limiter_mode);
	s_use_vsync_for_timing = false;

	if (s_acgame_sys246)
		EmuConfig.Cpu.ExtraMemory = true;

	s_cpu_implementation_changed = false;
	IopThread::ChooseMode();
	UpdateCPUImplementations();
	mmap_ResetBlockTracking();
	memSetExtraMemMode(EmuConfig.Cpu.ExtraMemory);
	g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
#if defined(EMUCOREX_ANDROID_JIT)
	vuaot::live::ResetStickyTripwire();
#endif
	Internal::ClearCPUExecutionCaches();
	FPControlRegister::SetCurrent(EmuConfig.Cpu.FPUFPCR);
	memBindConditionalHandlers();
	SysMemory::Reset();
	cpuReset();

	Console.WriteLn("Opening GS...");
	s_gs_open_on_initialize = MTGS::IsOpen();
	if (!s_gs_open_on_initialize && !MTGS::WaitForOpen())
	{
		// we assume GS is going to report its own error
		Error::SetString(error, TRANSLATE_STR("VMManager", "Failed to initialize GS."));
		return VMBootResult::StartupFailure;
	}

	ScopedGuard close_gs = []() {
		if (!s_gs_open_on_initialize)
			MTGS::WaitForClose();
	};

	Console.WriteLn("Opening SPU2...");
	if (!SPU2::Open())
	{
		Error::SetString(error, TRANSLATE_STR("VMManager", "Failed to initialize SPU2."));
		return VMBootResult::StartupFailure;
	}
	ScopedGuard close_spu2(&SPU2::Close);


	Console.WriteLn("Initializing Pad...");
	if (!Pad::Initialize())
	{
		Error::SetString(error, TRANSLATE_STR("VMManager", "Failed to initialize PAD."));
		return VMBootResult::StartupFailure;
	}
	WarnAboutUnconfiguredController();
	ScopedGuard close_pad = &Pad::Shutdown;

	Console.WriteLn("Initializing SIO2...");
	if (!g_Sio2.Initialize())
	{
		Error::SetString(error, TRANSLATE_STR("VMManager", "Failed to initialize SIO2."));
		return VMBootResult::StartupFailure;
	}
	ScopedGuard close_sio2 = []() {
		g_Sio2.Shutdown();
	};

	Console.WriteLn("Initializing SIO0...");
	if (!g_Sio0.Initialize())
	{
		Error::SetString(error, TRANSLATE_STR("VMManager", "Failed to initialize SIO0."));
		return VMBootResult::StartupFailure;
	}
	ScopedGuard close_sio0 = []() {
		g_Sio0.Shutdown();
	};

	Console.WriteLn("Opening DEV9...");
	if (DEV9init() != 0 || DEV9open() != 0)
	{
		Error::SetString(error, TRANSLATE_STR("VMManager", "Failed to initialize DEV9."));
		return VMBootResult::StartupFailure;
	}
	ScopedGuard close_dev9 = []() {
		DEV9close();
		DEV9shutdown();
	};

	Console.WriteLn("Opening USB...");
	if (!USBopen())
	{
		Error::SetString(error, TRANSLATE_STR("VMManager", "Failed to initialize USB."));
		return VMBootResult::StartupFailure;
	}
	ScopedGuard close_usb = []() { USBclose(); };

	Console.WriteLn("Opening FW...");
	if (FWopen() != 0)
	{
		Error::SetString(error, TRANSLATE_STR("VMManager", "Failed to initialize FW."));
		return VMBootResult::StartupFailure;
	}
	ScopedGuard close_fw = []() { FWclose(); };

	// Don't close when we return
	close_fw.Cancel();
	close_usb.Cancel();
	close_dev9.Cancel();
	close_pad.Cancel();
	close_sio2.Cancel();
	close_sio0.Cancel();
	close_spu2.Cancel();
	close_gs.Cancel();
	close_memcards.Cancel();
	close_cdvd.Cancel();
	close_cdvd_files.Cancel();
	unlock_cdvd.Cancel();
	close_state.Cancel();

	if (EmuConfig.CdvdPrecache)
		PrecacheCDVDFile();

	// The devices are open and the CPU state is reset: the IOP thread, if the mode has one, takes its
	// clocks from it.
	IopThread::SyncThread();

	hwReset();

	Console.WriteLn("VM subsystems initialized in %.2f ms", init_timer.GetTimeMilliseconds());
	s_state.store(VMState::Paused, std::memory_order_release);
	// A paused VM holds the IOP for as long as it stays paused (SetState does the same when it enters Paused). This
	// store bypasses SetState, and the first resume goes through SetState: it calls SPU2::SetOutputPaused(false),
	// which touches the audio stream the IOP thread started above writes. Found at step 10 by that assert, in the
	// first BIOS boot of armsx2-sdl in Lockstep (IOP thread design 7.1, row C25).
	IopThread::OnVmPaused(true);
	Host::OnVMStarted();
	FullscreenUI::OnVMStarted();
	UpdateInhibitScreensaver(EmuConfig.InhibitScreensaver);

	SetEmuThreadAffinities();

	// do we want to load state?
	if (!GSDumpReplayer::IsReplayingDump() && !state_to_load.empty())
	{
		if (!DoLoadState(state_to_load.c_str(), error))
		{
			Shutdown(false);
			return VMBootResult::StartupFailure;
		}
	}

	PerformanceMetrics::Clear();
	return VMBootResult::StartupSuccess;
}

void VMManager::Shutdown(bool save_resume_state)
{
	// we'll probably already be stopping (this is how Qt calls shutdown),
	// but just in case, so any of the stuff we call here knows we don't have a valid VM.
	s_state.store(VMState::Stopping, std::memory_order_release);

	SetTimerResolutionIncreased(false);

	// Everything below touches the devices the IOP owns; the thread is gone before any of them close.
	IopThread::VmHold iop_hold;

	// sync everything
	if (THREAD_VU1)
		vu1Thread.WaitVU();
	MTGS::WaitGS();

	if (!GSDumpReplayer::IsReplayingDump() && save_resume_state)
	{
		std::string resume_file_name(GetCurrentSaveStateFileName(-1));
		if (!resume_file_name.empty())
		{
			DoSaveState(resume_file_name.c_str(), -1, true, false, [](const std::string& error) {
				Host::AddIconOSDMessage("SaveResumeState", ICON_FA_TRIANGLE_EXCLAMATION,
					fmt::format(TRANSLATE_FS("VMManager", "Failed to save resume state: {}"), error), Host::OSD_QUICK_DURATION);
			});
		}
	}

	// end input recording before clearing state
	if (g_InputRecording.isActive())
		g_InputRecording.stop();

	const bool was_arcade = !s_acgame.empty();
	SaveSessionTime(s_disc_serial);
	s_elf_override = {};
	ClearELFInfo();
	CDVDsys_ClearFiles();

	{
		std::unique_lock lock(s_info_mutex);
		ClearDiscDetails();
	}

	Achievements::GameChanged(0, 0);
	FullscreenUI::GameChanged(s_title, std::string(), s_disc_serial, 0, 0);
	UpdateDiscordPresence(true);
	Host::OnGameChanged(s_title, std::string(), std::string(), s_disc_serial, 0, 0);

	s_fast_boot_requested = false;

	UpdateGameSettingsLayer();

	FPControlRegister::SetCurrent(FPControlRegister::GetDefault());

	IopThread::StopThread();
	Patch::UnloadPatches();
	R3000A::ioman::reset();
	vtlb_Shutdown();
	USBclose();
	SPU2::Close();
	Pad::Shutdown();
	g_Sio2.Shutdown();
	g_Sio0.Shutdown();
	MemcardBusy::ClearBusy();
	DEV9close();
	DoCDVDclose();
	FWclose();
	FileMcd_EmuClose();
	if (was_arcade)
		ACSRAM::WriteFile();
	ResetArcadeState();

	// If the fullscreen UI is running, do a hardware reset on the GS
	// so that the texture cache and targets are all cleared.
	if (s_gs_open_on_initialize)
	{
		MTGS::WaitGS(false, false, false);
		MTGS::ResetGS(true);
		MTGS::GameChanged();
	}
	else
	{
		MTGS::WaitForClose();
	}

	DEV9shutdown();

	if (GSDumpReplayer::IsReplayingDump())
		GSDumpReplayer::Shutdown();
	else
		cdvdSaveNVRAM();

	cdvdUnlock();

	s_state.store(VMState::Shutdown, std::memory_order_release);
	FullscreenUI::OnVMDestroyed();
	SaveStateSelectorUI::Clear();
	UpdateInhibitScreensaver(false);
	SetEmuThreadAffinities();
	Host::OnVMDestroyed();

	// clear out any potentially-incorrect settings from the last game
	LoadSettings();
}

bool VMManager::RequestReset()
{
	if (MemcardBusy::IsBusy())
	{
		Host::AddIconOSDMessage("RequestReset", ICON_FA_TRIANGLE_EXCLAMATION,
			TRANSLATE_STR("VMManager",
				"The memory card is busy, so the reset operation has been cancelled to prevent data loss."),
			Host::OSD_WARNING_DURATION);
		return false;
	}

	VMManager::Reset();

	return true;
}

void VMManager::Reset()
{
	pxAssert(HasValidVM());

	// If we're running, we're probably going to be executing this at event test time,
	// at vsync, which happens in the middle of event handling. Resetting everything
	// immediately here is a bad idea (tm), in fact, it breaks some games (e.g. TC:NYC).
	// So, instead, we tell the rec to exit execution, _then_ reset. Paused is fine here,
	// since the rec won't be running, so it's safe to immediately reset there.
	if (s_state.load(std::memory_order_acquire) == VMState::Running)
	{
		s_state.store(VMState::Resetting, std::memory_order_release);
		return;
	}

	if (!Achievements::ConfirmSystemReset())
		return;

	// Re-enforce hardcode mode constraints if we're now enabling it.
	if (!GSDumpReplayer::IsReplayingDump() && Achievements::ResetHardcoreMode(false))
		ApplySettings();

	IopThread::VmHold iop_hold;

	vu1Thread.WaitVU();
	vu1Thread.Reset();
	MTGS::WaitGS();

	const bool elf_was_changed = (s_current_crc != 0);
	ClearELFInfo();
	if (elf_was_changed)
		HandleELFChange(false);

	Achievements::ResetClient();

	mmap_ResetBlockTracking();
	memSetExtraMemMode(EmuConfig.Cpu.ExtraMemory);
	IopThread::ChooseModeForReset();
#if defined(EMUCOREX_ANDROID_JIT)
	vuaot::live::ResetStickyTripwire();
#endif
	Internal::ClearCPUExecutionCaches();
	memBindConditionalHandlers();
	SysMemory::Reset();
	cpuReset();
	IopThread::SyncThread();
	IopThread::ResyncClocks();
	SetEmuThreadAffinities();
	hwReset();

	if (g_InputRecording.isActive())
	{
		g_InputRecording.handleReset();
		MTGS::PresentCurrentFrame();
	}

	ResetFrameLimiter();

	// If we were paused, state won't be resetting, so don't flip back to running.
	if (s_state.load(std::memory_order_acquire) == VMState::Resetting)
		s_state.store(VMState::Running, std::memory_order_release);
}

bool SaveStateBase::vmFreeze()
{
	const u32 prev_crc = s_current_crc;
	const std::string prev_elf = s_elf_path;
	const bool prev_elf_executed = s_elf_executed;
	Freeze(s_current_crc);
	FreezeString(s_elf_path);
	Freeze(s_elf_executed);

	// We have to test all the variables here, because we could be loading a state created during ELF load, after the ELF has loaded.
	if (IsLoading())
	{
		// Might need new ELF info.
		if (s_elf_path != prev_elf)
		{
			if (s_elf_path.empty())
			{
				// Shouldn't have executed a non-existant ELF.. unless you load state created from a deleted ELF override I guess.
				if (s_elf_executed)
					Console.Error("Somehow executed a non-existant ELF");
				VMManager::ClearELFInfo();
			}
			else
			{
				VMManager::UpdateELFInfo(std::move(s_elf_path));
			}
		}

		if (s_current_crc != prev_crc || s_elf_path != prev_elf || s_elf_executed != prev_elf_executed)
			VMManager::HandleELFChange(true);
	}

	return IsOkay();
}

std::string VMManager::GetSaveStateFileName(const char* game_serial, u32 game_crc, s32 slot, bool backup)
{
	std::string filename;
	if (std::strlen(game_serial) > 0)
	{
		if (slot < 0)
			filename = fmt::format("{} ({:08X}).resume.p2s", game_serial, game_crc);
		else if (backup)
			filename = fmt::format("{} ({:08X}).{:02d}.p2s.backup", game_serial, game_crc, slot);
		else
			filename = fmt::format("{} ({:08X}).{:02d}.p2s", game_serial, game_crc, slot);

		filename = Path::Combine(EmuFolders::Savestates, filename);
	}

	return filename;
}

std::string VMManager::GetSaveStateFileName(const char* filename, s32 slot, bool backup)
{
	pxAssertRel(!HasValidVM(), "Should not have a VM when calling the non-gamelist GetSaveStateFileName()");

	std::string ret;
	std::string serial;
	u32 crc;
	if (GameList::GetSerialAndCRCForFilename(filename, &serial, &crc))
		ret = GetSaveStateFileName(serial.c_str(), crc, slot, backup);

	return ret;
}

bool VMManager::HasSaveStateInSlot(const char* game_serial, u32 game_crc, s32 slot)
{
	std::string filename(GetSaveStateFileName(game_serial, game_crc, slot));
	return (!filename.empty() && FileSystem::FileExists(filename.c_str()));
}

std::string VMManager::GetCurrentSaveStateFileName(s32 slot, bool backup)
{
	std::unique_lock lock(s_info_mutex);
	return GetSaveStateFileName(s_disc_serial.c_str(), s_disc_crc, slot, backup);
}

bool VMManager::DoLoadState(const char* filename, Error* error)
{
	if (GSDumpReplayer::IsReplayingDump())
	{
		Error::SetString(error, TRANSLATE_STR("VMManager", "Cannot load state while replaying a GS dump."));
		return false;
	}

	Host::OnSaveStateLoading(filename);

	if (!SaveState_UnzipFromDisk(filename, error))
		return false;

	Host::OnSaveStateLoaded(filename, true);
	if (g_InputRecording.isActive())
	{
		g_InputRecording.handleLoadingSavestate();
		MTGS::PresentCurrentFrame();
	}

	MemcardBusy::CheckSaveStateDependency();
	return true;
}

void VMManager::DoSaveState(const char* filename, s32 slot_for_message, bool zip_on_thread, bool backup_old_state, std::function<void(const std::string&)> error_callback, std::function<void(bool)> completion_callback)
{
	if (GSDumpReplayer::IsReplayingDump())
	{
		error_callback(TRANSLATE_STR("VMManager", "Cannot save state while replaying a GS dump."));
		if (completion_callback)
			completion_callback(false);
		return;
	}

	// The state reads the IOP's registers, RAM and devices.
	IopThread::VmHold iop_hold;

	Error error;
	EmuCoreXLatency::Span snapshot_span("save.snapshot");
	std::unique_ptr<ArchiveEntryList> elist = SaveState_DownloadState(&error);
	snapshot_span.Finish();
	if (!elist)
	{
		error_callback(error.GetDescription());
		if (completion_callback)
			completion_callback(false);
		return;
	}

	EmuCoreXLatency::Span screenshot_span("save.screenshot");
	std::unique_ptr<SaveStateScreenshotData> screenshot = SaveState_SaveScreenshot();
	screenshot_span.Finish();

	if (FileSystem::FileExists(filename) && backup_old_state)
	{
		const std::string backup_filename(fmt::format("{}.backup", filename));
		Console.WriteLn(fmt::format("Creating save state backup {}...", backup_filename));
		if (!FileSystem::RenamePath(filename, backup_filename.c_str()))
		{
			error_callback(fmt::format(
				TRANSLATE_FS("VMManager", "Cannot back up old save state '{}'."),
				Path::GetFileName(filename)));
			if (completion_callback)
				completion_callback(false);
			return;
		}
	}

	if (zip_on_thread)
	{
		// lock order here is important; the thread could exit before we resume here.
		std::unique_lock lock(s_save_state_threads_mutex);
		s_save_state_threads.emplace_back(EmuCoreXLatency::Carry(&VMManager::ZipSaveStateOnThread), std::move(elist), std::move(screenshot),
			std::string(filename), slot_for_message, std::move(error_callback), std::move(completion_callback));
	}
	else
	{
		ZipSaveState(
			std::move(elist), std::move(screenshot), filename, slot_for_message, std::move(error_callback), std::move(completion_callback));
	}

	Host::OnSaveStateSaved(filename);
	MemcardBusy::CheckSaveStateDependency();
	return;
}

void VMManager::ZipSaveState(std::unique_ptr<ArchiveEntryList> elist,
	std::unique_ptr<SaveStateScreenshotData> screenshot, const char* filename,
	s32 slot_for_message, std::function<void(const std::string&)> error_callback, std::function<void(bool)> completion_callback)
{
	const EmuCoreXLatency::Span zip_span("save.zip.worker");
	Common::Timer timer;

	Error error;
	if (!SaveState_ZipToDisk(std::move(elist), std::move(screenshot), filename, &error))
	{
		error_callback(error.GetDescription());
		if (completion_callback)
			completion_callback(false);
		return;
	}

	if (slot_for_message >= 0 && VMManager::HasValidVM())
	{
		Host::AddIconOSDMessage(fmt::format("SaveStateSlot{}", slot_for_message), ICON_FA_FLOPPY_DISK,
			fmt::format(TRANSLATE_FS("VMManager", "Saved state to slot {}."), slot_for_message),
			Host::OSD_QUICK_DURATION);
	}

	DevCon.WriteLn("Zipping save state to '%s' took %.2f ms", filename, timer.GetTimeMilliseconds());
	if (completion_callback)
		completion_callback(true);
}

void VMManager::ZipSaveStateOnThread(std::unique_ptr<ArchiveEntryList> elist,
	std::unique_ptr<SaveStateScreenshotData> screenshot, std::string filename,
	s32 slot_for_message, std::function<void(const std::string&)> error_callback, std::function<void(bool)> completion_callback)
{
	ZipSaveState(
		std::move(elist), std::move(screenshot), filename.c_str(), slot_for_message, std::move(error_callback), std::move(completion_callback));

	// remove ourselves from the thread list. if we're joining, we might not be in there.
	const auto this_id = std::this_thread::get_id();
	std::unique_lock lock(s_save_state_threads_mutex);
	for (auto it = s_save_state_threads.begin(); it != s_save_state_threads.end(); ++it)
	{
		if (it->get_id() == this_id)
		{
			it->detach();
			s_save_state_threads.erase(it);
			break;
		}
	}
}

void VMManager::WaitForSaveStateFlush()
{
	std::unique_lock lock(s_save_state_threads_mutex);
	while (!s_save_state_threads.empty())
	{
		// take a thread from the list and join with it. it won't self detatch then, but that's okay,
		// since we're joining with it here.
		std::thread save_thread(std::move(s_save_state_threads.front()));
		s_save_state_threads.pop_front();
		lock.unlock();
		save_thread.join();
		lock.lock();
	}
}

u32 VMManager::DeleteSaveStates(const char* game_serial, u32 game_crc, bool also_backups /* = true */)
{
	WaitForSaveStateFlush();

	u32 deleted = 0;
	for (s32 i = -1; i <= NUM_SAVE_STATE_SLOTS; i++)
	{
		std::string filename(GetSaveStateFileName(game_serial, game_crc, i));
		if (FileSystem::FileExists(filename.c_str()) && FileSystem::DeleteFilePath(filename.c_str()))
			deleted++;

		if (also_backups)
		{
			filename += ".backup";
			if (FileSystem::FileExists(filename.c_str()) && FileSystem::DeleteFilePath(filename.c_str()))
				deleted++;
		}
	}

	return deleted;
}

bool VMManager::LoadState(const char* filename, Error* error)
{
	if (Achievements::IsHardcoreModeActive())
	{
		Error::SetString(error,
			TRANSLATE_STR("VMManager", "Cannot load state while RetroAchievements Hardcore Mode is active."));
		return false;
	}

	if (MemcardBusy::IsBusy())
	{
		Error::SetString(error,
			TRANSLATE_STR("VMManager", "The memory card is busy, so the state load operation has been cancelled to prevent data loss."));
		return false;
	}

	// TODO: Save the current state so we don't need to reset.
	if (!DoLoadState(filename, error))
	{
		Reset();
		return false;
	}

	return true;
}

bool VMManager::LoadStateFromSlot(s32 slot, bool backup, Error* error)
{
	const std::string filename = GetCurrentSaveStateFileName(slot, backup);
	if (filename.empty() || !FileSystem::FileExists(filename.c_str()))
	{
		Error::SetString(error, TRANSLATE_STR("VMManager", "The save slot is empty."));
		return false;
	}

	if (Achievements::IsHardcoreModeActive())
	{
		Error::SetString(error,
			TRANSLATE_STR("VMManager", "Cannot load state while RetroAchievements Hardcore Mode is active."));
		return false;
	}

	if (MemcardBusy::IsBusy())
	{
		Error::SetString(error,
			TRANSLATE_STR("VMManager",
				"The memory card is busy, so the state load operation has been cancelled to prevent data loss."));
		return false;
	}

	if (!DoLoadState(filename.c_str(), error))
		return false;

	if (backup)
	{
		Host::AddIconOSDMessage("LoadStateFromSlot", ICON_FA_FOLDER_OPEN,
			fmt::format(TRANSLATE_FS("VMManager", "Loaded state from backup slot {}."), slot),
			Host::OSD_QUICK_DURATION);
	}
	else
	{
		Host::AddIconOSDMessage("LoadStateFromSlot", ICON_FA_FOLDER_OPEN,
			fmt::format(TRANSLATE_FS("VMManager", "Loaded state from slot {}."), slot),
			Host::OSD_QUICK_DURATION);
	}

	return true;
}

void VMManager::SaveState(
	const char* filename, bool zip_on_thread, bool backup_old_state, std::function<void(const std::string&)> error_callback)
{
	if (MemcardBusy::IsBusy())
	{
		error_callback(TRANSLATE_STR("VMManager",
			"The memory card is busy, so the state save operation has been cancelled to prevent data loss."));
		return;
	}

	DoSaveState(filename, -1, zip_on_thread, backup_old_state, std::move(error_callback));
}

void VMManager::SaveStateToSlot(s32 slot, bool zip_on_thread, std::function<void(const std::string&)> error_callback, std::function<void(bool)> completion_callback)
{
	const std::string filename(GetCurrentSaveStateFileName(slot));
	if (filename.empty())
	{
		error_callback(TRANSLATE_STR("VMManager", "Cannot generate filename for save state."));
		if (completion_callback)
			completion_callback(false);
		return;
	}

	if (MemcardBusy::IsBusy())
	{
		error_callback(TRANSLATE_STR("VMManager",
			"The memory card is busy, so the state save operation has been cancelled to prevent data loss."));
		if (completion_callback)
			completion_callback(false);
		return;
	}

	// if it takes more than a minute.. well.. wtf.
	Host::AddIconOSDMessage(fmt::format("SaveStateSlot{}", slot), ICON_FA_FLOPPY_DISK,
		fmt::format(TRANSLATE_FS("VMManager", "Saving state to slot {}..."), slot), 60.0f);

	auto callback = [error_callback = std::move(error_callback), slot](const std::string& error) {
		Host::RemoveKeyedOSDMessage(fmt::format("SaveStateSlot{}", slot));
		error_callback(error);
	};

	return DoSaveState(
		filename.c_str(), slot, zip_on_thread, EmuConfig.BackupSavestate, std::move(callback), std::move(completion_callback));
}

LimiterModeType VMManager::GetLimiterMode()
{
	return s_limiter_mode;
}

void VMManager::SetLimiterMode(LimiterModeType type)
{
	if (Achievements::IsHardcoreModeActive() &&
		(type == LimiterModeType::Turbo || type == LimiterModeType::Unlimited || type == LimiterModeType::Slomo))
	{
		type = LimiterModeType::Nominal;
	}

	if (s_limiter_mode == type)
		return;

	s_limiter_mode = type;
	UpdateTargetSpeed();
}

float VMManager::GetTargetSpeed()
{
	return s_target_speed;
}

float VMManager::GetTargetSpeedForLimiterMode(LimiterModeType mode)
{
	if (EmuConfig.EnableFastBootFastForward && VMManager::Internal::IsFastBootInProgress())
		return 0.0f;

	switch (s_limiter_mode)
	{
		case LimiterModeType::Nominal:
			return EmuConfig.EmulationSpeed.NominalScalar;

		case LimiterModeType::Slomo:
			return EmuConfig.EmulationSpeed.SlomoScalar;

		case LimiterModeType::Turbo:
			return EmuConfig.EmulationSpeed.TurboScalar;

		case LimiterModeType::Unlimited:
			return 0.0f;

		default:
			ASSUME(false);
	}
}

void VMManager::UpdateTargetSpeed()
{
	const float frame_rate = GetFrameRate();
	float target_speed = GetTargetSpeedForLimiterMode(s_limiter_mode);

	s_target_speed_can_sync_to_host = false;
	s_target_speed_synced_to_host = false;
	s_use_vsync_for_timing = false;

	if (EmuConfig.EmulationSpeed.SyncToHostRefreshRate)
	{
		// TODO: This is accessing GS thread state.. I _think_ it should be okay, but I still hate it.
		// We can at least avoid the query in the first place if we're not using sync to host.
		if (const std::optional<float> host_refresh_rate = GSGetHostRefreshRate(); host_refresh_rate.has_value())
		{
			const float host_to_guest_ratio = host_refresh_rate.value() / frame_rate;

			s_target_speed_can_sync_to_host = (host_to_guest_ratio >= 0.95f && host_to_guest_ratio <= 1.05f);
			s_target_speed_synced_to_host = (s_target_speed_can_sync_to_host && target_speed == 1.0f);
			target_speed = s_target_speed_synced_to_host ? host_to_guest_ratio : target_speed;
			s_use_vsync_for_timing = (s_target_speed_synced_to_host && !EmuConfig.GS.SkipDuplicateFrames && EmuConfig.GS.VsyncEnable &&
									  EmuConfig.EmulationSpeed.UseVSyncForTiming);

			Console.WriteLn("Refresh rate: Host=%fhz Guest=%fhz Ratio=%f - %s %s",
				host_refresh_rate.value(), frame_rate, host_to_guest_ratio,
				s_target_speed_can_sync_to_host ? "can sync" : "can't sync",
				s_use_vsync_for_timing ? "and using vsync for pacing" : "and using sleep for pacing");
		}
		else
		{
			ERROR_LOG("Failed to query host refresh rate.");
		}
	}

	const float target_frame_rate = frame_rate * target_speed;

	s_limiter_ticks_per_frame =
		static_cast<s64>(static_cast<double>(GetTickFrequency()) / static_cast<double>(std::max(frame_rate * target_speed, 1.0f)));

	DevCon.WriteLn(fmt::format("Frame rate: {}, target speed: {}, target frame rate: {}, ticks per frame: {}", frame_rate, target_speed,
		target_frame_rate, s_limiter_ticks_per_frame));

	if (s_target_speed != target_speed)
	{
		s_target_speed = target_speed;

		MTGS::UpdateVSyncMode();
		{
			// Empties the audio buffer and changes its rate and volume from the producer's side, which is the
			// IOP thread's (IOP thread design 8.10). Reached from the event test (a frame rate change), so a
			// hold that never sleeps.
			IopThread::VmHold iop_hold(IopThread::HoldKind::Emulation);
			SPU2::OnTargetSpeedChanged();
		}
		ResetFrameLimiter();
	}
#if defined(__ANDROID__)
	SyncAndroidAdpfState(EmuConfig.Speedhacks.vuThread);
#endif
}

bool VMManager::IsTargetSpeedAdjustedToHost()
{
	return s_target_speed_synced_to_host;
}

float VMManager::GetFrameRate()
{
	return GetVerticalFrequency();
}

void VMManager::ResetFrameLimiter()
{
	s_limiter_frame_start = GetCPUTicks();
#if defined(__ANDROID__)
	s_adpf_work_start_ticks = 0;
#endif
}

void VMManager::Internal::Throttle()
{
	if (s_target_speed == 0.0f || s_use_vsync_for_timing)
	{
#if defined(__ANDROID__)
		s_adpf_work_start_ticks = 0;
#endif
		return;
	}

	const u64 uExpectedEnd =
		s_limiter_frame_start +
		s_limiter_ticks_per_frame; // Compute when we would expect this frame to end, assuming everything goes perfectly perfect.
	const u64 iEnd = GetCPUTicks(); // The current tick we actually stopped on.
	const s64 sDeltaTime = iEnd - uExpectedEnd; // The diff between when we stopped and when we expected to.

#if defined(__ANDROID__)
	if (s_adpf_work_start_ticks != 0 && iEnd > s_adpf_work_start_ticks &&
		s_limiter_mode == LimiterModeType::Nominal && s_target_speed > 0.0f && s_target_speed <= 1.05f)
	{
		const u64 freq = GetTickFrequency();
		if (freq > 0)
		{
			const int64_t busy_ns = static_cast<int64_t>((iEnd - s_adpf_work_start_ticks) * 1'000'000'000ULL / freq);
			const int64_t frame_period_ns = static_cast<int64_t>(s_limiter_ticks_per_frame * 1'000'000'000ULL / freq);
			if (AndroidAdpf::ShouldReportBusyDurationNs(busy_ns, frame_period_ns))
				AndroidAdpf::ReportActualDuration(busy_ns);
		}
	}
#endif

	// If frame ran too long...
	if (sDeltaTime >= s_limiter_ticks_per_frame)
	{
		// ... Fudge the next frame start over a bit. Prevents fast forward zoomies.
		s_limiter_frame_start += (sDeltaTime / s_limiter_ticks_per_frame) * s_limiter_ticks_per_frame;
#if defined(__ANDROID__)
		s_adpf_work_start_ticks = GetCPUTicks();
#endif
		return;
	}

	// Sleep against the absolute deadline, retaining only a short tail for precise pacing.
	// The old millisecond conversion intentionally left up to almost 2 ms to busy-spin,
	// repeatedly querying the host clock.  That is a substantial amount of wasted CPU on
	// high-resolution monotonic clocks, particularly on mobile devices.
	constexpr u64 SPIN_TAIL_NS = 100'000;
	const u64 spin_tail_ticks = std::max<u64>(1, GetTickFrequency() / (1'000'000'000ULL / SPIN_TAIL_NS));

	if (uExpectedEnd > iEnd + spin_tail_ticks)
	{
		// Threading::SleepUntil is signal-safe (it retries EINTR), but keep a
		// progress check anyway: a stuck timer must never fall through into a
		// full-frame spin below.
		const u64 sleep_deadline = uExpectedEnd - spin_tail_ticks;
		u64 last_tick = iEnd;
		for (u32 attempt = 0; attempt < 4; ++attempt)
		{
			Threading::SleepUntil(sleep_deadline);
			const u64 now = GetCPUTicks();
			if (now + spin_tail_ticks >= uExpectedEnd || now <= last_tick)
				break;
			last_tick = now;
		}
	}

	// Finish the final fraction of the frame without relying on scheduler wake-up
	// precision. The spin is bounded so a broken sleep path cannot turn this into a
	// full-frame clock_gettime busy loop.
	const u64 spin_start = GetCPUTicks();
	const u64 spin_limit = spin_start + spin_tail_ticks * 8;
	while (GetCPUTicks() < uExpectedEnd)
	{
		if (GetCPUTicks() > spin_limit)
		{
			// Sleep returned far too early and the tail cannot cover it: fall
			// back to a coarse sleep instead of burning the CPU.
			Threading::Sleep(1);
			break;
		}
	}

	// Finally, set our next frame start to when this one ends
	s_limiter_frame_start = uExpectedEnd;
#if defined(__ANDROID__)
	s_adpf_work_start_ticks = GetCPUTicks();
#endif
}

void VMManager::Internal::FrameRateChanged()
{
	UpdateTargetSpeed();
}

void VMManager::FrameAdvance(u32 num_frames /*= 1*/)
{
	if (!HasValidVM())
		return;

	if (Achievements::IsHardcoreModeActive())
	{
		Host::AddIconOSDMessage("FrameAdvanceHardcoreBlocked", ICON_FA_TRIANGLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "Cannot frame advance while RetroAchievements Hardcore Mode is active."),
			Host::OSD_WARNING_DURATION);
		return;
	}

	s_frame_advance_count = num_frames;
	SetState(VMState::Running);
}

bool VMManager::ChangeDisc(CDVD_SourceType source, std::string path)
{
	// Reopens the disc backend and writes the CDVD tray state, which the IOP's CDVD code reads
	// (IOP thread design 8.3).
	IopThread::VmHold iop_hold;

	const CDVD_SourceType old_type = CDVDsys_GetSourceType();
	const std::string old_path(CDVDsys_GetFile(old_type));

	CDVDsys_ChangeSource(source);
	if (!path.empty())
		CDVDsys_SetFile(source, path);

	Error error;
	const bool result = DoCDVDopen(&error);
	if (result)
	{
		if (source == CDVD_SourceType::NoDisc)
		{
			if (old_path.empty())
				Host::AddIconOSDMessage("ChangeDisc", ICON_FA_COMPACT_DISC, TRANSLATE_SV("VMManager", "No disc to remove."),
					Host::OSD_INFO_DURATION);
			else
			{
				Host::AddIconOSDMessage("ChangeDisc", ICON_FA_COMPACT_DISC, TRANSLATE_SV("VMManager", "Disc removed."),
					Host::OSD_INFO_DURATION);
				Console.WriteLnFmt("Removed disc: '{}'", old_path);
			}
		}
		else
		{
			Host::AddIconOSDMessage("ChangeDisc", ICON_FA_COMPACT_DISC,
				fmt::format(TRANSLATE_FS("VMManager", "Disc changed to '{}'."),
					Path::GetFileName(CDVDsys_GetFile(CDVDsys_GetSourceType()))),
				Host::OSD_INFO_DURATION);
		}
	}
	else
	{
		Host::AddIconOSDMessage("ChangeDisc", ICON_FA_COMPACT_DISC,
			fmt::format(
				TRANSLATE_FS("VMManager", "Failed to open new disc image '{}'. Reverting to old image.\nError was: {}"),
				Path::GetFileName(path), error.GetDescription()),
			Host::OSD_ERROR_DURATION);
		CDVDsys_ChangeSource(old_type);
		if (!old_path.empty())
			CDVDsys_SetFile(old_type, std::move(old_path));
		if (!DoCDVDopen(&error))
		{
			Host::AddIconOSDMessage("ChangeDisc", ICON_FA_COMPACT_DISC,
				fmt::format(TRANSLATE_FS("VMManager", "Failed to switch back to old disc image. Removing disc.\nError was: {}"),
					error.GetDescription()),
				Host::OSD_CRITICAL_ERROR_DURATION);
			CDVDsys_ChangeSource(CDVD_SourceType::NoDisc);
			DoCDVDopen(nullptr);
		}
	}
	// Notify the controller before the VM can resume: delaying ejection by a
	// second leaves old read/DMA events running against the replacement backend.
	cdvdNewDiskCB();
	UpdateDiscDetails(false);
	return result;
}

bool VMManager::SetELFOverride(std::string path)
{
	if (!HasValidVM() || (!path.empty() && !FileSystem::FileExists(path.c_str())))
		return false;

	s_elf_override = std::move(path);
	UpdateDiscDetails(false);

	s_fast_boot_requested = !s_elf_override.empty() || EmuConfig.EnableFastBoot;
	if (s_elf_override.empty())
		Hle_ClearHostRoot();
	else
		Hle_SetHostRoot(s_elf_override.c_str());

	Reset();
	return true;
}

bool VMManager::ChangeGSDump(const std::string& path)
{
	if (!HasValidVM() || !GSDumpReplayer::IsReplayingDump() || !IsGSDumpFileName(path))
		return false;

	if (!GSDumpReplayer::ChangeDump(path.c_str()))
		return false;

	UpdateDiscDetails(false);
	return true;
}

bool VMManager::IsElfFileName(const std::string_view path)
{
	return StringUtil::EndsWithNoCase(path, ".elf");
}

bool VMManager::isArcadeManifest(const std::string_view path)
{
	return StringUtil::EndsWithNoCase(path, ".acgame");
}

bool VMManager::IsBlockDumpFileName(const std::string_view path)
{
	return StringUtil::EndsWithNoCase(path, ".dump");
}

bool VMManager::IsGSDumpFileName(const std::string_view path)
{
#ifdef EMUCOREX_DISABLE_GS_DIAGNOSTICS
	(void)path;
	return false;
#else
	return (StringUtil::EndsWithNoCase(path, ".gs") || StringUtil::EndsWithNoCase(path, ".gs.xz") ||
			StringUtil::EndsWithNoCase(path, ".gs.zst"));
#endif
}

bool VMManager::IsSaveStateFileName(const std::string_view path)
{
	return StringUtil::EndsWithNoCase(path, ".p2s");
}

bool VMManager::IsDiscFileName(const std::string_view path)
{
	static const char* extensions[] = {".iso", ".bin", ".img", ".mdf", ".gz", ".cso", ".zso", ".chd"};

	for (const char* test_extension : extensions)
	{
		if (StringUtil::EndsWithNoCase(path, test_extension))
			return true;
	}

	return false;
}

bool VMManager::IsLoadableFileName(const std::string_view path)
{
	return IsDiscFileName(path) || IsElfFileName(path) || IsGSDumpFileName(path) ||
		IsBlockDumpFileName(path) || isArcadeManifest(path);
}

#ifdef _WIN32
inline void LogUserPowerPlan()
{
	wil::unique_any<GUID*, decltype(&::LocalFree), ::LocalFree> pPwrGUID;
	DWORD ret = PowerGetActiveScheme(NULL, pPwrGUID.put());
	if (ret != ERROR_SUCCESS)
		return;

	UCHAR aBuffer[2048];
	DWORD aBufferSize = sizeof(aBuffer);
	ret = PowerReadFriendlyName(NULL, pPwrGUID.get(), &NO_SUBGROUP_GUID, NULL, aBuffer, &aBufferSize);
	std::string friendlyName(StringUtil::WideStringToUTF8String((wchar_t*)aBuffer));
	if (ret != ERROR_SUCCESS)
		return;

	DWORD acMax = 0, acMin = 0, dcMax = 0, dcMin = 0;

	if (PowerReadACValueIndex(NULL, pPwrGUID.get(), &GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_THROTTLE_MAXIMUM, &acMax) ||
		PowerReadACValueIndex(NULL, pPwrGUID.get(), &GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_THROTTLE_MINIMUM, &acMin) ||
		PowerReadDCValueIndex(NULL, pPwrGUID.get(), &GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_THROTTLE_MAXIMUM, &dcMax) ||
		PowerReadDCValueIndex(NULL, pPwrGUID.get(), &GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_THROTTLE_MINIMUM, &dcMin))
		return;

	Console.WriteLnFmt(
		"  Power Profile    = '{}'\n"
		"  Power States (min/max)\n"
		"    AC             = {}% / {}%\n"
		"    Battery        = {}% / {}%\n",
		friendlyName.c_str(), acMin, acMax, dcMin, dcMax);
}
#endif

#if defined(_WIN32)
void LogGPUCapabilities()
{
	Console.WriteLn(Color_StrongBlack, "Graphics Adapters Detected:");
#if defined(_WIN32)
	wil::com_ptr_nothrow<IDXGIFactory1> pFactory;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(pFactory.put()))))
		return;

	UINT i = 0;
	wil::com_ptr_nothrow<IDXGIAdapter> pAdapter;
	while (pFactory->EnumAdapters(i, pAdapter.put()) != DXGI_ERROR_NOT_FOUND)
	{
		DXGI_ADAPTER_DESC desc;
		LARGE_INTEGER umdver;
		if (SUCCEEDED(pAdapter->GetDesc(&desc)) && SUCCEEDED(pAdapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umdver)))
		{
			Console.WriteLnFmt(
				"  GPU              = {}\n"
				"  Driver Version   = {}.{}.{}.{}\n",
				StringUtil::WideStringToUTF8String(desc.Description),
				umdver.QuadPart >> 48,
				(umdver.QuadPart >> 32) & 0xFFFF,
				(umdver.QuadPart >> 16) & 0xFFFF,
				umdver.QuadPart & 0xFFFF);

			i++;
		}
		else
		{
			break;
		}
	}
#else
	// Credits to neofetch for the following (modified) script
	std::string gpu_script = R"gpu_script(
	lspci -mm |
	awk -F '\"|\" \"|\\(' \
	'/"Display|"3D|"VGA/ {
		a[$0] = $1 "" $3 " " ($(NF-1) ~ /^$|^Device [[:xdigit:]]+$/ ? $4 : $(NF-1))
	}
	END { for (i in a) {
	if (!seen[a[i]]++) {
		sub("^[^ ]+ ", "", a[i]);
		print a[i]
	}
	}}'
	)gpu_script";

	FILE* f = popen(gpu_script.c_str(), "r");
	if (f)
	{
		char buffer[1024];
		while (fgets(buffer, sizeof(buffer), f))
		{
			std::string card(buffer);
			std::string version = "Unknown\n";
			if (card.find("NVIDIA") != std::string::npos)
			{
				// Assumes that all NVIDIA cards use the same driver
				FILE* fnsmi = popen("nvidia-smi --query-gpu=driver_version --format=csv,noheader", "r");
				if (fnsmi)
				{
					if (fgets(buffer, sizeof(buffer), fnsmi))
					{
						version = std::string(buffer);
					}
					pclose(fnsmi);
				}
			}
			else
			{
				// Assuming non-NVIDIA cards are using the mesa driver
				FILE* fglxinfo = popen("glxinfo | sed -n 's/OpenGL version string:/OGL/p'", "r");
				if (fglxinfo)
				{
					if (fgets(buffer, sizeof(buffer), fglxinfo))
					{
						version = std::string(buffer);

						// This path is taken if the card was Intel or AMD
						// If glxinfo is reporting NVIDIA, then it's likely that this is a multi-gpu system
						// and that this version doesn't apply to this AMD / Intel device
						// Alternatively we could use vulkaninfo, which allows us to select the device
						// But I was unable to get that to work on my system
						// So for now, we cannot get the iGPU version on NVIDIA dGPU systems
						if (version.find("NVIDIA") != std::string::npos)
						{
							version = "Unknown (OpenGL default is NVIDIA)\n";
						}
					}
					pclose(fglxinfo);
				}
			}
			Console.WriteLnFmt(
				"  GPU              = {}"
				"  Driver  Version  = {}",
				card, version);
		}
		pclose(f);
	}
#endif
}
#endif

void VMManager::LogCPUCapabilities()
{
	Console.WriteLn(Color_StrongGreen, "PCSX2 %s", BuildVersion::GitRev);
	Console.WriteLnFmt("Savestate version: 0x{:x}\n", g_SaveVersion);
	Console.WriteLn();

	Console.WriteLn(Color_StrongBlack, "Host Machine Init:");

	Console.WriteLnFmt(
		"  Operating System = {}\n"
		"  Available RAM    = {} MB ({:.2f} GB)\n"
		"  Physical RAM     = {} MB ({:.2f} GB)\n",
		GetOSVersionString(),
		GetAvailablePhysicalMemory() / _1mb,
		static_cast<double>(GetAvailablePhysicalMemory()) / static_cast<double>(_1gb),
		GetPhysicalMemory() / _1mb,
		static_cast<double>(GetPhysicalMemory()) / static_cast<double>(_1gb));

	const CPUInfo& cpuinfo = GetCPUInfo();
	Console.WriteLnFmt("  Processor        = {}", cpuinfo.name);
	Console.WriteLnFmt("  Core Count       = {} cores", cpuinfo.num_big_cores + cpuinfo.num_small_cores);
	Console.WriteLnFmt("  Thread Count     = {} threads", cpuinfo.num_threads);
	Console.WriteLnFmt("  Cluster Count    = {} clusters", cpuinfo.num_clusters);
#ifdef _WIN32
	LogUserPowerPlan();
#endif

#ifdef ARCH_X86
	std::string extensions;
	if (g_cpu.vectorISA >= ProcessorFeatures::VectorISA::AVX)
		extensions += "AVX ";
	if (g_cpu.vectorISA >= ProcessorFeatures::VectorISA::AVX2)
		extensions += "AVX2 ";
	if (g_cpu.vectorISA >= ProcessorFeatures::VectorISA::AVX512F)
		extensions += "AVX512F ";
#ifdef ARCH_ARM64
	if (cpuinfo_has_arm_neon())
		extensions += "NEON ";
#endif

	StringUtil::StripWhitespace(&extensions);

	Console.WriteLn(Color_StrongBlack, "CPU Extensions Detected:");
	Console.WriteLnFmt("  {}", extensions);
	Console.WriteLn();
#endif

#ifdef ARCH_ARM64
	const size_t runtime_cache_line_size = HostSys::GetRuntimeCacheLineSize();
	if (__cachelinesize != runtime_cache_line_size)
	{
		// Not fatal, but does have performance implications.
		WARNING_LOG(
			"Cache line size mismatch. This build was compiled with {} byte lines, but the system has {} byte lines.",
			__cachelinesize, runtime_cache_line_size);
	}
#endif

#if defined(_WIN32)
	LogGPUCapabilities();
#endif
}


void VMManager::InitializeCPUProviders()
{
#if defined(_M_X86) || defined(EMUCOREX_ANDROID_JIT)
	recCpu.Reserve();
	psxRec.Reserve();

	CpuMicroVU0.Reserve();
	CpuMicroVU1.Reserve();
#else
	// Despite not having any VU recompilers on ARM64, therefore no MTVU,
	// we still need the thread alive. Otherwise the read and write positions
	// of the ring buffer wont match, and various systems in the emulator end up deadlocked.
	vu1Thread.Open();
#endif

	VifUnpackSSE_Init();
}

void VMManager::ShutdownCPUProviders()
{
	if (newVifDynaRec)
	{
		dVifRelease(1);
		dVifRelease(0);
	}

#if defined(_M_X86) || defined(EMUCOREX_ANDROID_JIT)
	CpuMicroVU1.Shutdown();
	CpuMicroVU0.Shutdown();

	psxRec.Shutdown();
	recCpu.Shutdown();
#else
	// See the comment in the InitializeCPUProviders for an explaination why we
	// still need to manage the MTVU thread.
	if (vu1Thread.IsOpen())
		vu1Thread.WaitVU();
#endif
}

void VMManager::UpdateCPUImplementations()
{
	if (GSDumpReplayer::IsReplayingDump())
	{
		Cpu = &GSDumpReplayerCpu;
		psxCpu = &psxInt;
		CpuVU0 = &CpuIntVU0;
	CpuVU1 = &CpuIntVU1;
	return;
}

#if defined(_M_X86) || defined(EMUCOREX_ANDROID_JIT)
	Cpu = CHECK_EEREC ? &recCpu : &intCpu;
	psxCpu = CHECK_IOPREC ? &psxRec : &psxInt;

	CpuVU0 = EmuConfig.Cpu.Recompiler.EnableVU0 ? static_cast<BaseVUmicroCPU*>(&CpuMicroVU0) : static_cast<BaseVUmicroCPU*>(&CpuIntVU0);
	CpuVU1 = EmuConfig.Cpu.Recompiler.EnableVU1 ? static_cast<BaseVUmicroCPU*>(&CpuMicroVU1) : static_cast<BaseVUmicroCPU*>(&CpuIntVU1);
#else
	Cpu = &intCpu;
	psxCpu = &psxInt;

	CpuVU0 = &CpuIntVU0;
	CpuVU1 = &CpuIntVU1;
#endif
}

void VMManager::Internal::ClearCPUExecutionCaches()
{
	// Resets the IOP's code cache with the rest, so the IOP must be held or not running.
	IopThread::AssertHeldOrStopped();

	Cpu->Reset();
	psxCpu->Reset();

#if defined(_M_X86) || defined(EMUCOREX_ANDROID_JIT)
	// mVU's VU0 needs to be properly initialized for macro mode even if it's not used for micro mode!
	if (CHECK_EEREC && !EmuConfig.Cpu.Recompiler.EnableVU0)
		CpuMicroVU0.Reset();
#endif

	CpuVU0->Reset();
	CpuVU1->Reset();

	if constexpr (newVifDynaRec)
	{
		dVifReset(0);
		dVifReset(1);
	}
}

void VMManager::Execute()
{
	// Check for CPU implementation switches.
	if (std::exchange(s_cpu_implementation_changed, false))
	{
		// We need to switch the cpus out, and reset the new ones if so.
		IopThread::VmHold iop_hold;
		UpdateCPUImplementations();
		Internal::ClearCPUExecutionCaches();
		vtlb_ResetFastmem();
	}

	// Execute until we're asked to stop.
	Cpu->Execute();
}

void VMManager::IdlePollUpdate()
{
	Achievements::IdleUpdate();

	PollDiscordPresence();

	InputManager::PollSources();
}

void VMManager::SetPaused(bool paused)
{
	if (!HasValidVM())
		return;

	Console.WriteLn(paused ? "(VMManager) Pausing..." : "(VMManager) Resuming...");
	SetState(paused ? VMState::Paused : VMState::Running);
}

GSVSyncMode VMManager::GetEffectiveVSyncMode()
{
	// Vsync off => always disabled.
	if (!EmuConfig.GS.VsyncEnable)
		return GSVSyncMode::Disabled;

	// If there's no VM, or we're using vsync for timing, then we always use double-buffered (blocking).
	// Try to keep the same present mode whether we're running or not, since it'll avoid flicker.
	const VMState state = GetState();
	const bool valid_vm = (state != VMState::Shutdown && state != VMState::Stopping);
	if (s_target_speed_can_sync_to_host || (!valid_vm && EmuConfig.EmulationSpeed.SyncToHostRefreshRate) ||
		EmuConfig.GS.DisableMailboxPresentation)
	{
		return GSVSyncMode::FIFO;
	}

	// For PAL games, we always want to triple buffer, because otherwise we'll be tearing.
	// Or for when we aren't using sync-to-host-refresh, to avoid dropping frames.
	// Allow present skipping when running outside of normal speed, if mailbox isn't supported.
	return GSVSyncMode::Mailbox;
}

bool VMManager::ShouldAllowPresentThrottle()
{
	const VMState state = GetState();
	const bool valid_vm = (state != VMState::Shutdown && state != VMState::Stopping);
	return (!valid_vm || (!s_target_speed_synced_to_host && s_target_speed != 1.0f));
}

bool VMManager::Internal::WasFastBooted()
{
	return s_fast_boot_requested;
}

bool VMManager::Internal::IsFastBootInProgress()
{
	return s_fast_boot_requested && !HasBootedELF();
}

void VMManager::Internal::DisableFastBoot()
{
	if (!s_fast_boot_requested)
		return;

	s_fast_boot_requested = false;

	// Stop fast forwarding boot if enabled.
	if (EmuConfig.EnableFastBootFastForward && !s_elf_executed)
		UpdateTargetSpeed();
}

bool VMManager::Internal::HasBootedELF()
{
	return VMManager::HasBootedELF();
}

u32 VMManager::Internal::GetCurrentELFEntryPoint()
{
	return s_elf_entry_point;
}

const std::string& VMManager::Internal::GetELFOverride()
{
	return s_elf_override;
}

VMState VMManager::Internal::GetStateForEventTest()
{
	// Relaxed: the caller adds the acquire as a fence where it relies on the value (_cpuEventTest_Shared).
	return s_state.load(std::memory_order_relaxed);
}

bool VMManager::Internal::IsExecutionInterrupted()
{
	return s_state.load(std::memory_order_relaxed) != VMState::Running || s_cpu_implementation_changed;
}

void VMManager::Internal::ELFLoadingOnCPUThread(std::string elf_path)
{
	const bool was_running_bios = (s_current_crc == 0);

	UpdateELFInfo(std::move(elf_path));
	Console.WriteLn(Color_StrongBlue, fmt::format("ELF Loading: {}, Game CRC = {:08X}, EntryPoint = 0x{:08X}",
										  s_elf_path, s_current_crc, s_elf_entry_point));
	s_elf_executed = false;

	// Remove patches, if we're changing games, we don't want to be applying the patch for the old game while it's loading.
	if (!was_running_bios)
	{
		Patch::ReloadPatches(s_disc_serial, 0, false, false, false, true);
		ApplyCoreSettings();
	}
}

void VMManager::Internal::EntryPointCompilingOnCPUThread()
{
	if (s_elf_executed)
		return;

	// Runs inside the EE JIT's compile of the entry point block, with the IOP thread alive. It applies the
	// game's settings, writes the boot patches (IOP patch lines write IOP RAM) and resets the recompilers,
	// the IOP's included, so the IOP is held for all of it (IOP thread design section 7, row C19).
	IopThread::VmHold iop_hold;

	const bool reset_speed_limiter = (EmuConfig.EnableFastBootFastForward && IsFastBootInProgress());

	Console.WriteLn(
		Color_StrongGreen, fmt::format("ELF {} with entry point at 0x{:08X} is executing.", s_elf_path, s_elf_entry_point));
	s_elf_executed = true;

	if (reset_speed_limiter)
	{
		UpdateTargetSpeed();
		PerformanceMetrics::Reset();
	}

	HandleELFChange(true);

	Patch::ApplyBootPatches();

	// If the config changes at this point, it's a reset, so the game doesn't currently know about the memcard
	// so there's no need to leave the eject running.
	FileMcd_CancelEject();

	// Toss all the recs, we're going to be executing new code.
	mmap_ResetBlockTracking();
	ClearCPUExecutionCaches();

	R5900SymbolImporter.OnElfLoadedInMemory();
}

void VMManager::Internal::VSyncOnCPUThread()
{
	Pad::UpdateMacroButtons();

	Patch::ApplyVsyncPatches();

	// Frame advance must be done *before* pumping messages, because otherwise
	// we'll immediately reduce the counter we just set.
	if (s_frame_advance_count > 0)
	{
		s_frame_advance_count--;
		if (s_frame_advance_count == 0)
		{
			// auto pause at the end of frame advance
			SetState(VMState::Paused);
		}
	}

	Achievements::FrameUpdate();

	PollDiscordPresence();
}

void VMManager::Internal::PollInputOnCPUThread()
{
	Host::PumpMessagesOnCPUThread();
	InputManager::PollSources();

	if (EmuConfig.EnableRecordingTools)
	{
		// This code is called _before_ Counter's vsync end, and _after_ vsync start
		if (g_InputRecording.isActive())
		{
			// Process any outstanding recording actions (ie. toggle mode, stop the recording, etc)
			g_InputRecording.processRecordQueue();
			g_InputRecording.getControls().processControlQueue();
			// Increment our internal frame counter, used to keep track of when we hit the end, etc.
			g_InputRecording.incFrameCounter();
			g_InputRecording.handleExceededFrameCounter();
		}
		// At this point, the PAD data has been read from the user for the current frame
		// so we can either read from it, or overwrite it!
		g_InputRecording.handleControllerDataUpdate();
	}
}

void VMManager::CheckForCPUConfigChanges(const Pcsx2Config& old_config)
{
	if (EmuConfig.Cpu == old_config.Cpu && EmuConfig.Gamefixes == old_config.Gamefixes &&
		EmuConfig.Speedhacks == old_config.Speedhacks && EmuConfig.Profiler == old_config.Profiler)
	{
		return;
	}

	Console.WriteLn("Updating CPU configuration...");
	IopThread::OnCpuConfigChanged();
	SetEmuThreadAffinities();
	g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
	FPControlRegister::SetCurrent(EmuConfig.Cpu.FPUFPCR);
	Internal::ClearCPUExecutionCaches();
	memBindConditionalHandlers();

	if (EmuConfig.Cpu.Recompiler.EnableFastmem != old_config.Cpu.Recompiler.EnableFastmem)
		vtlb_ResetFastmem();

	// did we toggle recompilers?
	if (EmuConfig.Cpu.CpusChanged(old_config.Cpu))
	{
		// This has to be done asynchronously, since we're still executing the
		// cpu when this function is called. Break the execution as soon as
		// possible and reset next time we're called.
		s_cpu_implementation_changed = true;
	}
}

void VMManager::CheckForGSConfigChanges(const Pcsx2Config& old_config)
{
	if (EmuConfig.GS == old_config.GS)
		return;

	Console.WriteLn("Updating GS configuration...");

	// We could just check whichever NTSC or PAL is appropriate for our current mode,
	// but people _really_ shouldn't be screwing with framerate, so whatever.
	if (EmuConfig.GS.FramerateNTSC != old_config.GS.FramerateNTSC ||
		EmuConfig.GS.FrameratePAL != old_config.GS.FrameratePAL)
	{
		UpdateVSyncRate(false);
		UpdateTargetSpeed();
	}
	else if (EmuConfig.GS.VsyncEnable != old_config.GS.VsyncEnable ||
			 EmuConfig.GS.DisableMailboxPresentation != old_config.GS.DisableMailboxPresentation)
	{
		// Still need to update target speed, because of sync-to-host-refresh.
		UpdateTargetSpeed();
		MTGS::UpdateVSyncMode();
	}

	// Software workers inherit the GS thread's mask when they start. Release
	// the hardware-only tier before reopening that renderer, not afterward.
#if defined(__ANDROID__)
	if (EmuConfig.GS.Renderer != old_config.GS.Renderer)
		SetEmuThreadAffinities();
#endif
	MTGS::ApplySettings();
}

void VMManager::CheckForEmulationSpeedConfigChanges(const Pcsx2Config& old_config)
{
	if (EmuConfig.EmulationSpeed == old_config.EmulationSpeed)
		return;

	Console.WriteLn("Updating emulation speed configuration");
	UpdateTargetSpeed();
}

void VMManager::CheckForPatchConfigChanges(const Pcsx2Config& old_config)
{
	if (EmuConfig.EnableCheats == old_config.EnableCheats &&
		EmuConfig.EnableWideScreenPatches == old_config.EnableWideScreenPatches &&
		EmuConfig.EnableNoInterlacingPatches == old_config.EnableNoInterlacingPatches &&
		EmuConfig.EnablePatches == old_config.EnablePatches)
	{
		return;
	}

	Patch::UpdateActivePatches(true, false, true, HasValidVM());

	// This is a bit messy, because the patch config update happens after the settings are loaded,
	// if we disable widescreen patches, we have to reload the original settings again.
	if (Patch::ReloadPatchAffectingOptions())
		MTGS::ApplySettings();
}

void VMManager::CheckForDEV9ConfigChanges(const Pcsx2Config& old_config)
{
	if (EmuConfig.DEV9 == old_config.DEV9)
		return;

	DEV9CheckChanges(old_config);
}

void VMManager::CheckForMemoryCardConfigChanges(const Pcsx2Config& old_config)
{
	bool changed = false;

	for (size_t i = 0; i < std::size(EmuConfig.Mcd); i++)
	{
		if (EmuConfig.Mcd[i].Enabled != old_config.Mcd[i].Enabled ||
			EmuConfig.Mcd[i].Filename != old_config.Mcd[i].Filename)
		{
			changed = true;
			break;
		}
	}

	if (!changed)
		return;

	Console.WriteLn("Updating memory card configuration");

	// force card eject when files change
	for (u32 port = 0; port < 2; port++)
	{
		for (u32 slot = 0; slot < 4; slot++)
		{
			const uint index = FileMcd_ConvertToSlot(port, slot);
			if (EmuConfig.Mcd[index].Enabled != old_config.Mcd[index].Enabled ||
				EmuConfig.Mcd[index].Filename != old_config.Mcd[index].Filename)
			{
				Console.WriteLn("Ejecting memory card %u (port %u slot %u) due to source change", index, port, slot);
				AutoEject::Set(port, slot);
			}
		}
	}
	// force reindexing, mc folder code is janky
	std::string sioSerial;
	{
		std::unique_lock lock(s_info_mutex);
		if (const GameDatabaseSchema::GameEntry* game = GameDatabase::findGame(s_disc_serial))
			sioSerial = game->memcardFiltersAsString();
		if (sioSerial.empty())
			sioSerial = s_disc_serial;
	}

	if (!GSDumpReplayer::IsReplayingDump())
		FileMcd_Reopen(sioSerial);
}

void VMManager::CheckForMiscConfigChanges(const Pcsx2Config& old_config)
{
	if (EmuConfig.EnableFastBootFastForward && !old_config.EnableFastBootFastForward &&
		VMManager::Internal::IsFastBootInProgress())
	{
		UpdateTargetSpeed();
	}

	if (EmuConfig.InhibitScreensaver != old_config.InhibitScreensaver)
		UpdateInhibitScreensaver(EmuConfig.InhibitScreensaver && VMManager::GetState() == VMState::Running);

	if (EmuConfig.EnableDiscordPresence != old_config.EnableDiscordPresence)
	{
		if (EmuConfig.EnableDiscordPresence)
			InitializeDiscordPresence();
		else
			ShutdownDiscordPresence();
	}

	if (HasValidVM() && (EmuConfig.EnableThreadPinning != old_config.EnableThreadPinning ||
							(s_thread_affinities_set && EmuConfig.Speedhacks.vuThread != old_config.Speedhacks.vuThread)))
	{
		SetEmuThreadAffinities();
	}
}

void VMManager::CheckForConfigChanges(const Pcsx2Config& old_config)
{
	if (HasValidVM())
	{
		CheckForCPUConfigChanges(old_config);
		CheckForEmulationSpeedConfigChanges(old_config);
		CheckForPatchConfigChanges(old_config);
		SPU2::CheckForConfigChanges(old_config);
		CheckForDEV9ConfigChanges(old_config);
		CheckForMemoryCardConfigChanges(old_config);
		USB::CheckForConfigChanges(old_config);
	}

	// For the big picture UI, we still need to update GS settings, since it's running,
	// and we don't update its config when we start the VM.
	if (HasValidVM() || MTGS::IsOpen())
		CheckForGSConfigChanges(old_config);

	if (EmuConfig.Achievements != old_config.Achievements)
		Achievements::UpdateSettings(old_config.Achievements);

	FullscreenUI::CheckForConfigChanges(old_config);

	CheckForMiscConfigChanges(old_config);

	Host::CheckForSettingsChanges(old_config);
}

void VMManager::ReloadPatches(bool reload_files, bool reload_enabled_list, bool verbose, bool verbose_if_changed)
{
	if (!HasValidVM())
		return;

	Patch::ReloadPatches(s_disc_serial, HasBootedELF() ? GetCRCForPatches() : 0, reload_files, reload_enabled_list, verbose, verbose_if_changed);

	// Might change widescreen mode.
	if (Patch::ReloadPatchAffectingOptions())
		ApplyCoreSettings();
}

void VMManager::EnforceAchievementsChallengeModeSettings()
{
	if (!Achievements::IsHardcoreModeActive())
	{
		return;
	}

	static constexpr auto ClampSpeed = [](float& rate) {
		if (rate > 0.0f && rate < 1.0f)
			rate = 1.0f;
	};

	// Can't use slow motion.
	ClampSpeed(EmuConfig.EmulationSpeed.NominalScalar);
	ClampSpeed(EmuConfig.EmulationSpeed.TurboScalar);
	ClampSpeed(EmuConfig.EmulationSpeed.SlomoScalar);

	// Can't use cheats.
	if (EmuConfig.EnableCheats)
	{
		Host::AddIconOSDMessage("ChallengeDisableCheats", ICON_FA_TRIANGLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "Cheats have been disabled due to RetroAchievements Hardcore Mode."),
			Host::OSD_WARNING_DURATION);
		EmuConfig.EnableCheats = false;
	}

	// Input recording/playback is probably an issue.
	EmuConfig.EnableRecordingTools = false;
	EmuConfig.EnablePINE = false;

	// Framerates should be at default.
	EmuConfig.GS.FramerateNTSC = Pcsx2Config::GSOptions::DEFAULT_FRAME_RATE_NTSC;
	EmuConfig.GS.FrameratePAL = Pcsx2Config::GSOptions::DEFAULT_FRAME_RATE_PAL;

	// You can overclock, but not underclock (since that might slow down the game and make it easier).
	EmuConfig.Speedhacks.EECycleRate =
		std::max<decltype(EmuConfig.Speedhacks.EECycleRate)>(EmuConfig.Speedhacks.EECycleRate, 0);
	EmuConfig.Speedhacks.EECycleSkip = 0;
}

void VMManager::LogUnsafeSettingsToConsole(const std::string& messages)
{
	// a not-great way of getting rid of the icons for the console message
	std::string console_messages(messages);
	for (;;)
	{
		const std::string::size_type pos = console_messages.find("\xef");
		if (pos != std::string::npos)
		{
			console_messages.erase(pos, pos + 3);
			console_messages.insert(pos, "[Unsafe Settings]");
		}
		else
		{
			break;
		}
	}
	Console.Warning(console_messages);
}

void VMManager::WarnAboutUnsafeSettings()
{
	if (!EmuConfig.WarnAboutUnsafeSettings)
		return;

	std::string messages;
	auto append = [&messages](const char* icon, const std::string_view msg) {
		messages += icon;
		messages += ' ';
		messages += msg;
		messages += '\n';
	};

	if (EmuConfig.Speedhacks.fastCDVD)
		append(ICON_FA_COMPACT_DISC, TRANSLATE_SV("VMManager", "Fast CDVD is enabled, this may break games."));
	if (EmuConfig.Speedhacks.EECycleRate != 0 || EmuConfig.Speedhacks.EECycleSkip != 0)
	{
		append(ICON_FA_GAUGE_SIMPLE_HIGH,
			TRANSLATE_SV("VMManager", "Cycle rate/skip is not at default, this may crash or make games run too slow."));
	}

	const bool is_sw_renderer = EmuConfig.GS.Renderer == GSRendererType::SW;
	if (!is_sw_renderer)
	{
		// HW renderer settings.
		if (EmuConfig.GS.UpscaleMultiplier < 1.0f)
		{
			append(ICON_FA_TV,
				TRANSLATE_SV("VMManager", "Upscale multiplier is below native, this will break rendering."));
		}
		if (EmuConfig.GS.TriFilter != TriFiltering::Automatic)
		{
			append(ICON_FA_PAGER,
				TRANSLATE_SV("VMManager", "Trilinear filtering is not set to automatic. This may break rendering in some games."));
		}
		if (EmuConfig.GS.AccurateBlendingUnit <= AccBlendLevel::Minimum)
		{
			append(ICON_FA_PAINTBRUSH,
				TRANSLATE_SV("VMManager", "Blending Accuracy is below Basic, this may break effects in some games."));
		}
		if (EmuConfig.GS.HWDownloadMode > GSHardwareDownloadMode::EnabledForceFull)
		{
			append(ICON_FA_DOWNLOAD,
				TRANSLATE_SV("VMManager", "Hardware Download Mode is not set to Accurate, this may break rendering in some games."));
		}
		if (EmuConfig.GS.GPUPaletteConversion)
		{
			append(ICON_FA_CIRCLE_EXCLAMATION,
				TRANSLATE_SV("VMManager", "GPU Palette Conversion is enabled, this may reduce performance."));
		}
		if (EmuConfig.GS.TexturePreloading != TexturePreloadingLevel::Full)
		{
			append(ICON_FA_CIRCLE_EXCLAMATION,
				TRANSLATE_SV("VMManager", "Texture Preloading is not Full, this may reduce performance."));
		}
		if (EmuConfig.GS.UserHacks_EstimateTextureRegion)
		{
			append(ICON_FA_CIRCLE_EXCLAMATION,
				TRANSLATE_SV("VMManager", "Estimate texture region is enabled, this may reduce performance."));
		}
		if (EmuConfig.GS.UserHacks_DrawBuffering)
		{
			append(ICON_FA_CIRCLE_EXCLAMATION,
				TRANSLATE_SV("VMManager", "Draw Buffering is enabled, this may result in graphical errors."));
		}
		if (EmuConfig.GS.DumpReplaceableTextures)
		{
			append(ICON_FA_CIRCLE_EXCLAMATION,
				TRANSLATE_SV("VMManager", "Texture dumping is enabled, this will continually dump textures to disk."));
		}
		if (!EmuConfig.GS.HWMipmap)
		{
			append(ICON_FA_IMAGES,
				TRANSLATE_SV("VMManager", "Mipmapping is disabled. This may break rendering in some games."));
		}
		if (EmuConfig.GS.HWAccurateAlphaTest)
		{
			append(ICON_FA_IMAGES,
				TRANSLATE_SV("VMManager", "Accurate Alpha Test is enabled, this may reduce performance."));
		}
		if (EmuConfig.GS.HWAA1)
		{
			append(ICON_FA_CIRCLE_EXCLAMATION,
				TRANSLATE_SV("VMManager", "AA1 is enabled, this may severely degrade performance."));
		}
		if (EmuConfig.GS.DepthFeedbackMode != GSDepthFeedbackMode::Auto)
		{
			append(ICON_FA_IMAGES,
				TRANSLATE_SV("VMManager", "Overriding default depth feedback mode, this may break rendering in some games."));
		}
		if (EmuConfig.GS.UseDebugDevice)
		{
			append(ICON_FA_BUG,
				TRANSLATE_SV("VMManager", "Debug device is enabled. This will massively reduce performance."));
		}
		if (EmuConfig.GS.Dithering == 3)
		{
			append(ICON_FA_TV,
				TRANSLATE_SV("VMManager", "Dithering is set to Force 32 bit. This will break rendering in some games."));
		}
		if (EmuConfig.GS.Dithering == 0)
		{
			append(ICON_FA_TV,
				TRANSLATE_SV("VMManager", "Dithering is disabled. This will cause color banding in some games."));
		}
		if (EmuConfig.GS.IntegerScaling)
		{
			append(ICON_FA_TV,
				TRANSLATE_SV("VMManager", "Integer scaling is enabled. This may shrink the image."));
		}
		static bool render_change_warn = false;
		if (EmuConfig.GS.Renderer != GSRendererType::Auto && EmuConfig.GS.Renderer != GSRendererType::SW && !render_change_warn)
		{
			// show messagesbox
			render_change_warn = true;

			append(ICON_FA_CIRCLE_EXCLAMATION,
				TRANSLATE_SV("VMManager", "Graphics API is not set to Automatic. This may cause performance problems and graphical issues."));
		}
	}
	if (EmuConfig.GS.DumpGSData)
	{
		const std::string& dir = is_sw_renderer ? EmuConfig.GS.SWDumpDirectory : EmuConfig.GS.HWDumpDirectory;
		append(ICON_FA_LAYER_GROUP, fmt::format(TRANSLATE_FS("VMManager", "Dumping draw data to {}."), dir));
	}
	if (EmuConfig.GS.TextureFiltering != BiFiltering::PS2)
	{
		append(ICON_FA_FILTER,
			TRANSLATE_SV("VMManager",
				"Texture filtering is not set to Bilinear (PS2). This will break rendering in some games."));
	}
	if (EmuConfig.Cpu.FPUFPCR.GetRoundMode() != FPRoundMode::ChopZero)
	{
		append(ICON_PF_MICROCHIP,
			TRANSLATE_SV("VMManager", "EE FPU Round Mode is not set to default, this may break some games."));
	}
	if (!EmuConfig.Cpu.Recompiler.fpuOverflow || EmuConfig.Cpu.Recompiler.fpuExtraOverflow ||
		EmuConfig.Cpu.Recompiler.fpuFullMode)
	{
		append(ICON_PF_MICROCHIP,
			TRANSLATE_SV("VMManager", "EE FPU Clamp Mode is not set to default, this may break some games."));
	}
	if (EmuConfig.Cpu.VU0FPCR.GetRoundMode() != FPRoundMode::ChopZero)
	{
		append(ICON_PF_MICROCHIP,
			TRANSLATE_SV("VMManager", "VU0 Round Mode is not set to default, this may break some games."));
	}
	if (EmuConfig.Cpu.VU1FPCR.GetRoundMode() != FPRoundMode::ChopZero)
	{
		append(ICON_PF_MICROCHIP,
			TRANSLATE_SV("VMManager", "VU1 Round Mode is not set to default, this may break some games."));
	}
	if (!EmuConfig.Cpu.Recompiler.vu0Overflow || EmuConfig.Cpu.Recompiler.vu0ExtraOverflow ||
		EmuConfig.Cpu.Recompiler.vu0SignOverflow || !EmuConfig.Cpu.Recompiler.vu1Overflow ||
		EmuConfig.Cpu.Recompiler.vu1ExtraOverflow || EmuConfig.Cpu.Recompiler.vu1SignOverflow)
	{
		append(ICON_PF_MICROCHIP,
			TRANSLATE_SV("VMManager", "VU Clamp Mode is not set to default, this may break some games."));
	}
	if (EmuConfig.Cpu.ExtraMemory)
	{
		append(ICON_PF_MICROCHIP,
			TRANSLATE_SV("VMManager", "Extended RAM is enabled. Compatibility with some games may be affected."));
	}
	if (!EmuConfig.EnableGameFixes)
	{
		append(ICON_FA_GAMEPAD,
			TRANSLATE_SV("VMManager", "Game Fixes are not enabled. Compatibility with some games may be affected."));
	}
	if (!EmuConfig.EnablePatches)
	{
		append(ICON_FA_GAMEPAD,
			TRANSLATE_SV(
				"VMManager", "Compatibility Patches are not enabled. Compatibility with some games may be affected."));
	}
	if (EmuConfig.GS.FramerateNTSC != Pcsx2Config::GSOptions::DEFAULT_FRAME_RATE_NTSC)
		append(ICON_FA_TV, TRANSLATE_SV("VMManager", "Frame rate for NTSC is not default. This may break some games."));
	if (EmuConfig.GS.FrameratePAL != Pcsx2Config::GSOptions::DEFAULT_FRAME_RATE_PAL)
		append(ICON_FA_TV, TRANSLATE_SV("VMManager", "Frame rate for PAL is not default. This may break some games."));

	if (!messages.empty())
	{
		if (messages.back() == '\n')
			messages.pop_back();

		LogUnsafeSettingsToConsole(messages);
		Host::AddKeyedOSDMessage("unsafe_settings_warning", std::move(messages), Host::OSD_WARNING_DURATION);
	}
	else
	{
		Host::RemoveKeyedOSDMessage("unsafe_settings_warning");
	}

	messages.clear();
	if (!EmuConfig.Cpu.Recompiler.EnableEE)
	{
		append(ICON_FA_CIRCLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "EE Recompiler is not enabled, this will significantly reduce performance."));
	}
	if (!EmuConfig.Cpu.Recompiler.EnableVU0)
	{
		append(ICON_FA_CIRCLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "VU0 Recompiler is not enabled, this will significantly reduce performance."));
	}
	if (!EmuConfig.Cpu.Recompiler.EnableVU1)
	{
		append(ICON_FA_CIRCLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "VU1 Recompiler is not enabled, this will significantly reduce performance."));
	}
	if (!EmuConfig.Cpu.Recompiler.EnableIOP)
	{
		append(ICON_FA_CIRCLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "IOP Recompiler is not enabled, this will significantly reduce performance."));
	}
	if (EmuConfig.Cpu.Recompiler.EnableEECache)
	{
		append(ICON_FA_CIRCLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "EE Cache is enabled, this will significantly reduce performance."));
	}
	if (!EmuConfig.Speedhacks.WaitLoop)
	{
		append(ICON_FA_CIRCLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "EE Wait Loop Detection is not enabled, this may reduce performance."));
	}
	if (!EmuConfig.Speedhacks.IntcStat)
	{
		append(ICON_FA_CIRCLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "INTC Spin Detection is not enabled, this may reduce performance."));
	}
	if (!EmuConfig.Cpu.Recompiler.EnableFastmem)
		append(ICON_FA_CIRCLE_EXCLAMATION, TRANSLATE_SV("VMManager", "Fastmem is not enabled, this will reduce performance."));
	if (!EmuConfig.Speedhacks.vu1Instant)
	{
		append(ICON_FA_CIRCLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "Instant VU1 is disabled, this may reduce performance."));
	}
	if (!EmuConfig.Speedhacks.vuFlagHack)
	{
		append(ICON_FA_CIRCLE_EXCLAMATION,
			TRANSLATE_SV("VMManager", "mVU Flag Hack is not enabled, this may reduce performance."));
	}

	if (!messages.empty())
	{
		if (messages.back() == '\n')
			messages.pop_back();

		LogUnsafeSettingsToConsole(messages);
		Host::AddKeyedOSDMessage("performance_settings_warning", std::move(messages), Host::OSD_WARNING_DURATION);
	}
	else
	{
		Host::RemoveKeyedOSDMessage("performance_settings_warning");
	}
}

void VMManager::UpdateInhibitScreensaver(bool inhibit)
{
	if (s_screensaver_inhibited == inhibit)
		return;

	if (Common::InhibitScreensaver(inhibit))
		s_screensaver_inhibited = inhibit;
	else if (inhibit)
		Console.Warning("Failed to inhibit screen saver.");
}

void VMManager::SaveSessionTime(const std::string& prev_serial)
{
	// Don't save time when running dumps, just messes up your list.
	if (GSDumpReplayer::IsReplayingDump())
		return;

	if (!prev_serial.empty())
	{
		// round up to seconds
		const std::time_t etime =
			static_cast<std::time_t>(std::round(Common::Timer::ConvertValueToSeconds(std::exchange(s_session_accumulated_playtime, 0))));
		const std::time_t wtime = std::time(nullptr);
		GameList::AddPlayedTimeForSerial(prev_serial, wtime, etime);
	}
}

u64 VMManager::GetSessionPlayedTime()
{
	return static_cast<u64>(std::round(Common::Timer::ConvertValueToSeconds(s_session_accumulated_playtime)));
}

#ifdef _WIN32

#include "common/RedtapeWindows.h"

static bool s_timer_resolution_increased = false;

void VMManager::SetTimerResolutionIncreased(bool enabled)
{
	if (s_timer_resolution_increased == enabled)
		return;

	if (enabled)
	{
		s_timer_resolution_increased = (timeBeginPeriod(1) == TIMERR_NOERROR);
	}
	else if (s_timer_resolution_increased)
	{
		timeEndPeriod(1);
		s_timer_resolution_increased = false;
	}
}

#else

void VMManager::SetTimerResolutionIncreased(bool enabled)
{
}

#endif

static std::vector<u32> s_processor_list;
static std::vector<u32> s_software_renderer_processor_list;
static std::once_flag s_processor_list_initialized;

#if defined(__linux__) || defined(_WIN32)

static u32 GetProcessorIdForProcessor(const cpuinfo_processor* proc)
{
#if defined(__linux__)
	return static_cast<u32>(proc->linux_id);
#elif defined(_WIN32)
	return static_cast<u32>(proc->windows_processor_id);
#else
	return 0;
#endif
}

#if defined(__ANDROID__)
static u64 GetAndroidProcessorCapacity(const cpuinfo_processor* proc)
{
	const u32 processor_id = GetProcessorIdForProcessor(proc);
	const std::string path = fmt::format("/sys/devices/system/cpu/cpu{}/cpu_capacity", processor_id);
	const std::optional<std::string> value = FileSystem::ReadFileToString(path.c_str());
	return value.has_value() ? StringUtil::FromChars<u64>(*value).value_or(0) : 0;
}
#endif

static void InitializeProcessorList()
{
	if (!cpuinfo_initialize())
	{
		ERROR_LOG("cpuinfo_initialize() failed");
		return;
	}

	INFO_LOG("Processor count: {} cores, {} processors, {} clusters",
		cpuinfo_get_cores_count(), cpuinfo_get_processors_count(), cpuinfo_get_clusters_count());

	const u32 processor_count = cpuinfo_get_processors_count();
	std::vector<const cpuinfo_processor*> processors;
	for (u32 i = 0; i < processor_count; i++)
	{
		// Ignore hyperthreads/SMT. They're not helpful for pinning.
		const cpuinfo_processor* proc = cpuinfo_get_processor(i);
		if (!proc || proc->smt_id != 0)
			continue;

		processors.push_back(proc);
	}

	// Prioritize faster cores in heterogeneous CPUs. Android's scheduler capacity is a better
	// performance signal than frequency alone because it also accounts for different core designs.
#if defined(__ANDROID__)
	std::vector<u64> capacities;
	capacities.reserve(processors.size());
	for (const cpuinfo_processor* proc : processors)
		capacities.push_back(GetAndroidProcessorCapacity(proc));
	const bool have_complete_capacity_data =
		!capacities.empty() && std::all_of(capacities.begin(), capacities.end(), [](u64 value) { return value > 0; });
#endif
	std::sort(processors.begin(), processors.end(),
		[
#if defined(__ANDROID__)
			have_complete_capacity_data
#endif
		](const cpuinfo_processor* lhs, const cpuinfo_processor* rhs) {
#if defined(__ANDROID__)
			if (have_complete_capacity_data)
			{
				const u64 lhs_capacity = GetAndroidProcessorCapacity(lhs);
				const u64 rhs_capacity = GetAndroidProcessorCapacity(rhs);
				if (lhs_capacity != rhs_capacity)
					return lhs_capacity > rhs_capacity;
			}
#endif
			if (lhs->core->frequency != rhs->core->frequency)
				return lhs->core->frequency > rhs->core->frequency;
#if defined(__ANDROID__)
			// Android devices conventionally enumerate efficiency cores first. This only acts as a
			// deterministic fallback when both capacity and frequency are identical or unavailable.
			return GetProcessorIdForProcessor(lhs) > GetProcessorIdForProcessor(rhs);
#else
			return GetProcessorIdForProcessor(lhs) < GetProcessorIdForProcessor(rhs);
#endif
		});

	SmallString str;
	str.assign("Ordered processor list: ");
	s_processor_list.reserve(processors.size());
	for (const cpuinfo_processor* proc : processors)
	{
		const u32 proc_id = GetProcessorIdForProcessor(proc);
		str.append_format("{}{}", (proc == processors.front()) ? "" : ", ", proc_id);
		s_processor_list.push_back(proc_id);
	}
	Console.WriteLn(str.view());
}

void VMManager::SetHardwareDependentDefaultSettings(SettingsInterface& si)
{
	VMManager::EnsureCPUInfoInitialized();

	const u32 core_count = cpuinfo_get_cores_count();
	if (core_count == 0)
	{
		Console.Error("Invalid CPU count returned");
		return;
	}

	Console.WriteLn(fmt::format("CPU cores count: {}", core_count));

	if (core_count >= 3)
	{
		Console.WriteLn("  Enabling MTVU.");
		si.SetBoolValue("EmuCore/Speedhacks", "vuThread", true);
	}
	else
	{
		Console.WriteLn("  Disabling MTVU.");
		si.SetBoolValue("EmuCore/Speedhacks", "vuThread", false);
	}

	const int extra_threads = (core_count > 3) ? 3 : 2;
	Console.WriteLn(fmt::format("  Setting Extra Software Rendering Threads to {}.", extra_threads));
	si.SetIntValue("EmuCore/GS", "extrathreads", extra_threads);
}

#elif defined(__APPLE__)

static u32 s_big_cores;
static u32 s_small_cores;

static void InitializeProcessorList()
{
	s_big_cores = 0;
	s_small_cores = 0;
	std::vector<DarwinMisc::CPUClass> classes = DarwinMisc::GetCPUClasses();
	for (size_t i = 0; i < classes.size(); i++)
	{
		const DarwinMisc::CPUClass& cls = classes[i];
		const bool is_big = i == 0 || i < classes.size() - 1; // Assume only one group is small
		DevCon.WriteLn("(VMManager) Found %u physical cores and %u logical cores in perf level %u (%s), assuming %s",
			cls.num_physical, cls.num_logical, i, cls.name.c_str(), is_big ? "big" : "small");
		(is_big ? s_big_cores : s_small_cores) += cls.num_physical;
	}
}

void VMManager::SetHardwareDependentDefaultSettings(SettingsInterface& si)
{
	VMManager::EnsureCPUInfoInitialized();

	Console.WriteLn("Detected %u big cores", s_big_cores);

	if (s_big_cores >= 3)
	{
		Console.WriteLn("  So enabling MTVU.");
		si.SetBoolValue("EmuCore/Speedhacks", "vuThread", true);
	}
	else
	{
		Console.WriteLn("  So disabling MTVU.");
		si.SetBoolValue("EmuCore/Speedhacks", "vuThread", false);
	}
}

#else

static void InitializeProcessorList()
{
	DevCon.WriteLn("(VMManager) InitializeCPUInfo() not implemented.");
}

void VMManager::SetHardwareDependentDefaultSettings(SettingsInterface& si)
{
	si.SetBoolValue("EmuCore/Speedhacks", "vuThread", true);
}

#endif

void VMManager::EnsureCPUInfoInitialized()
{
	std::call_once(s_processor_list_initialized, InitializeProcessorList);
}

static std::mutex s_gs_back_thread_mutex;
static Threading::ThreadHandle s_gs_back_thread_handle;
static u64 s_gs_back_thread_affinity=0;
static void SetGSBackThreadAffinityLocked(u64 mask)
{
	std::lock_guard lock(s_gs_back_thread_mutex);
	s_gs_back_thread_affinity=mask;
	if(s_gs_back_thread_handle)s_gs_back_thread_handle.SetAffinity(mask);
}
u64 VMManager::Internal::RegisterGSBackThread(const Threading::ThreadHandle* handle)
{
	u64 affinity = 0;
	{
		std::lock_guard lock(s_gs_back_thread_mutex);
		s_gs_back_thread_handle = handle ? *handle : Threading::ThreadHandle();
		if (s_gs_back_thread_handle)
			s_gs_back_thread_handle.SetAffinity(s_gs_back_thread_affinity);
		affinity = s_gs_back_thread_affinity;
	}
#if defined(__ANDROID__)
	SyncAndroidAdpfState(EmuConfig.Speedhacks.vuThread);
#endif
	return affinity;
}
static u64 ChooseGSBackThreadAffinity(u64 gs_mask,u64 occupied)
{
#if defined(__linux__) || defined(_WIN32)
	if(!gs_mask)return 0;
	u64 cluster=0,others=0;
	const cpuinfo_cluster* gs_cluster=nullptr;
	for(u32 i=0;i<cpuinfo_get_processors_count();i++)
	{
		const auto* p=cpuinfo_get_processor(i);if(!p)continue;
		const u32 id=GetProcessorIdForProcessor(p);if(id>=64)continue;
		if(gs_mask&(u64{1}<<id)){gs_cluster=p->cluster;break;}
	}
	for(u32 i=0;i<cpuinfo_get_processors_count();i++)
	{
		const auto* p=cpuinfo_get_processor(i);if(!p)continue;
		const u32 id=GetProcessorIdForProcessor(p);if(id>=64)continue;
		const u64 bit=u64{1}<<id;others|=bit;if(p->cluster==gs_cluster)cluster|=bit;
	}
	const u64 tier=IopThread::PerformanceCoreMask();
	return GSPlaceBackThread((tier?cluster&tier:cluster)&~gs_mask,tier&~gs_mask,others&~gs_mask,occupied).mask;
#else
	return 0;
#endif
}

#if defined(__ANDROID__)
static void SyncAndroidAdpfState(bool mtvu)
{
	if (VMManager::GetState() == VMState::Shutdown || s_limiter_mode != LimiterModeType::Nominal ||
		s_target_speed <= 0.0f || s_target_speed > 1.05f)
	{
		AndroidAdpf::Shutdown();
		return;
	}

	std::array<int32_t, 5> adpf_tids{};
	size_t adpf_count = 0;
	if (const u32 tid = s_vm_thread_handle.GetNativeId(); tid != 0)
		adpf_tids[adpf_count++] = static_cast<int32_t>(tid);
	if (const u32 tid = MTGS::GetThreadHandle().GetNativeId(); tid != 0)
		adpf_tids[adpf_count++] = static_cast<int32_t>(tid);
	if (mtvu)
	{
		if (const u32 tid = vu1Thread.GetThreadHandle().GetNativeId(); tid != 0)
			adpf_tids[adpf_count++] = static_cast<int32_t>(tid);
	}
	if (IopThread::g_thread.IsRunning())
	{
		if (const u32 tid = IopThread::g_thread.GetThreadHandle().GetNativeId(); tid != 0)
			adpf_tids[adpf_count++] = static_cast<int32_t>(tid);
	}
	u32 gs_back_tid = 0;
	{
		std::lock_guard lock(s_gs_back_thread_mutex);
		gs_back_tid = s_gs_back_thread_handle.GetNativeId();
	}
	if (gs_back_tid != 0)
		adpf_tids[adpf_count++] = static_cast<int32_t>(gs_back_tid);

	AndroidAdpf::UpdateSessionThreads(adpf_tids.data(), adpf_count,
		AndroidAdpf::ComputeTargetDurationNs(VMManager::GetFrameRate(), s_target_speed));
}

static u64 ResolveAndroidIopAffinityOverride(u64 default_mask)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
	if (default_mask != 0)
	{
		char value[PROP_VALUE_MAX] = {};
		const int length = __system_property_get("debug.emucorex.iop_affinity_mask", value);
		if (length > 0)
		{
			std::string_view digits(value, static_cast<size_t>(length));
			if (digits.starts_with("0x") || digits.starts_with("0X"))
				digits.remove_prefix(2);

			u64 known_processor_mask = 0;
			for (const u32 processor_id : s_processor_list)
			{
				if (processor_id < 64)
					known_processor_mask |= u64{1} << processor_id;
			}

			std::string_view remaining;
			const std::optional<u64> parsed = (digits.empty() || digits.size() > 16) ? std::nullopt :
				StringUtil::FromChars<u64>(digits, 16, &remaining);
			if (parsed.has_value() && remaining.empty() && *parsed != 0 && known_processor_mask != 0 &&
				(*parsed & ~known_processor_mask) == 0)
			{
				static bool logged = false;
				if (!logged)
				{
					INFO_LOG("Debug IOP affinity mask override selected: 0x{:x} (known processor mask 0x{:x})",
						*parsed, known_processor_mask);
					logged = true;
				}
				return *parsed;
			}
		}
	}
#endif
	return default_mask;
}

// For A/B measurements only: "setprop debug.emucorex.ee_pin_prime 1" before the VM starts keeps the
// EE thread on the fastest core, while the other threads stay on the whole performance tier.
static u64 ResolveAndroidEeAffinityOverride(u64 default_mask)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	char value[PROP_VALUE_MAX] = {};
	if (__system_property_get("debug.emucorex.ee_pin_prime", value) == 1 && value[0] == '1' &&
		s_processor_list.front() < 64)
	{
		const u64 prime_mask = u64{1} << s_processor_list.front();
		if (default_mask & prime_mask)
		{
			INFO_LOG("Debug EE affinity override selected: processor {}", s_processor_list.front());
			return prime_mask;
		}
	}
#endif
	return default_mask;
}
#endif

void VMManager::SetEmuThreadAffinities()
{
	const bool new_pin_enable = (GetState() != VMState::Shutdown && EmuConfig.EnableThreadPinning);
#if defined(__ANDROID__)
	// Leave placement within the performance tier to EAS. Explicit ordered
	// pinning retains its existing setting; the software renderer's additional
	// workers need a separate placement plan and stay on the unrestricted path.
	const bool new_tier_enable = GetState() != VMState::Shutdown && !EmuConfig.EnableThreadPinning &&
		EmuConfig.GS.Renderer != GSRendererType::SW;
#else
	const bool new_tier_enable = false;
#endif
	static u32 placed_iop = 0;
	static bool placed_mtvu = false;
	static bool placed_tier = false;
	const u32 current_iop = IopThread::PlacementToken();
	const bool mtvu = EmuConfig.Speedhacks.vuThread;
	if (s_thread_affinities_set == new_pin_enable && placed_iop == current_iop && placed_mtvu == mtvu &&
		placed_tier == new_tier_enable)
		return;
	placed_iop = current_iop;
	placed_mtvu = mtvu;
	placed_tier = new_tier_enable;
	if (IopThread::g_thread.IsRunning())
		IopThread::g_thread.GetThreadHandle().SetAffinity(0);

#if defined(__ANDROID__)
	if (GetState() != VMState::Shutdown)
	{
		s_vm_thread_handle.SetNicePriority(-4);
		MTGS::GetThreadHandle().SetNicePriority(-4);
		if (mtvu)
			vu1Thread.GetThreadHandle().SetNicePriority(-4);
	}
	SyncAndroidAdpfState(mtvu);
#endif

	s_thread_affinities_set = new_pin_enable;
	s_software_renderer_processor_list.clear();

	EnsureCPUInfoInitialized();

	if (s_processor_list.empty())
	{
		SetGSBackThreadAffinityLocked(0);
		// not supported on this platform
		return;
	}

	const bool iop_thread = IopThread::PlacesThread();
#if defined(__ANDROID__)
	if (new_tier_enable)
	{
		const u64 performance_mask = IopThread::PerformanceCoreMask();
		const IopThread::TierPlan tier = IopThread::PlanTier(performance_mask, mtvu, iop_thread);
		// An unknown topology or fewer cores than concurrent emulation threads
		// must release every mask, rather than make them share too small a tier.
		const u64 mask = tier.tier_fits ? performance_mask : 0;
		s_vm_thread_handle.SetAffinity(ResolveAndroidEeAffinityOverride(mask));
		MTGS::GetThreadHandle().SetAffinity(mask);
		vu1Thread.GetThreadHandle().SetAffinity(mtvu ? mask : 0);
		if (IopThread::g_thread.IsRunning())
		{
			const u64 iop_mask = ResolveAndroidIopAffinityOverride(mask);
			IopThread::g_thread.GetThreadHandle().SetAffinity(iop_mask);
		}
		const u32 needed=2+(mtvu?1:0)+(iop_thread?1:0)+1;
		SetGSBackThreadAffinityLocked(std::popcount(mask)>=needed?mask:0);
		return;
	}
#endif
	const size_t occupied_count = (mtvu ? 3 : 2) + (iop_thread ? 1 : 0);
	if (!new_pin_enable || s_processor_list.size() < occupied_count)
	{
		if (new_pin_enable)
			ERROR_LOG("Insufficient processors for thread pinning.");

		MTGS::GetThreadHandle().SetAffinity(0);
		vu1Thread.GetThreadHandle().SetAffinity(0);
		s_vm_thread_handle.SetAffinity(0);
		s_software_renderer_processor_list = {};
		SetGSBackThreadAffinityLocked(0);
		return;
	}

	// steal vu's thread if mtvu is off
	const u32 ee_index = s_processor_list[0];
	const u32 vu_index = s_processor_list[1];
	const u32 gs_index = s_processor_list[mtvu ? 2 : 1];
	INFO_LOG("Processor order assignment: EE={}, VU={}, GS={}", ee_index, vu_index, gs_index);

	const u64 ee_affinity = static_cast<u64>(1) << ee_index;
	INFO_LOG("  EE thread is on processor {} (0x{:x})", ee_index, ee_affinity);
	s_vm_thread_handle.SetAffinity(ee_affinity);

	if (EmuConfig.Speedhacks.vuThread)
	{
		const u64 vu_affinity = static_cast<u64>(1) << vu_index;
		INFO_LOG("  VU thread is on processor {} (0x{:x})", vu_index, vu_affinity);
		vu1Thread.GetThreadHandle().SetAffinity(vu_affinity);
	}
	else
	{
		vu1Thread.GetThreadHandle().SetAffinity(0);
	}

	const u64 gs_affinity = static_cast<u64>(1) << gs_index;
	INFO_LOG("  GS thread is on processor {} (0x{:x})", gs_index, gs_affinity);
	MTGS::GetThreadHandle().SetAffinity(gs_affinity);

	if (iop_thread)
	{
		const u64 iop_mask = u64{1} << s_processor_list[mtvu ? 3 : 2];
		if (iop_mask & IopThread::PerformanceCoreMask())
			IopThread::g_thread.GetThreadHandle().SetAffinity(iop_mask);
		INFO_LOG("IOP thread processor mask 0x{:x}", iop_mask);
	}

	u64 occupied=ee_affinity|gs_affinity;
	if(mtvu)occupied|=u64{1}<<vu_index;
	if(iop_thread)occupied|=u64{1}<<s_processor_list[mtvu?3:2];
	SetGSBackThreadAffinityLocked(ChooseGSBackThreadAffinity(gs_affinity,occupied));
	// Try to find some threads for the software renderer.
	// They should be in the same cluster as the main GS thread. If they're not, for example,
	// we had 4 P cores and 6 E cores, let the OS schedule them instead.
	s_software_renderer_processor_list.reserve(s_processor_list.size() - occupied_count);
	const u32 gs_cluster_id = cpuinfo_get_processor(gs_index)->cluster->cluster_id;
	for (size_t i = occupied_count; i < s_processor_list.size(); i++)
	{
		const u32 proc_index = s_processor_list[i];
		const u32 proc_cluster_id = cpuinfo_get_processor(proc_index)->cluster->cluster_id;
		if (proc_cluster_id != gs_cluster_id)
		{
			WARNING_LOG("  Only using {} SW threads, processor {} is in cluster {}, but the GS thread is in cluster {}",
				s_software_renderer_processor_list.size(), proc_index, proc_cluster_id, gs_cluster_id);
			break;
		}

		s_software_renderer_processor_list.push_back(proc_index);
	}
}

const std::vector<u32>& VMManager::Internal::GetSoftwareRendererProcessorList()
{
	EnsureCPUInfoInitialized();
	return s_software_renderer_processor_list;
}

void VMManager::ReloadPINE()
{
	const bool needs_reinit = (EmuConfig.EnablePINE != PINEServer::IsInitialized() ||
							   PINEServer::GetSlot() != EmuConfig.PINESlot);
	if (!needs_reinit)
		return;

	PINEServer::Deinitialize();

	if (EmuConfig.EnablePINE)
		PINEServer::Initialize(EmuConfig.PINESlot);
}

void VMManager::InitializeDiscordPresence()
{
	if (s_discord_presence_active)
		return;

	DiscordEventHandlers handlers = {};
	Discord_Initialize(s_discord_presence_app_id, &handlers, 0, nullptr);
	s_discord_presence_active = true;

	UpdateDiscordPresence(true);
}

void VMManager::ShutdownDiscordPresence()
{
	if (!s_discord_presence_active)
		return;

	Discord_ClearPresence();
	Discord_RunCallbacks();
	Discord_Shutdown();
	s_discord_presence_active = false;
}

void VMManager::UpdateDiscordPresence(bool update_session_time)
{
	if (!s_discord_presence_active)
		return;

	if (update_session_time)
		s_discord_presence_time_epoch = std::time(nullptr);

	std::string rp_title;
	const bool prefer_english = Host::GetBaseBoolSettingValue("UI", "PreferEnglishGameList", false);
	if (!s_title.empty())
		rp_title = GetTitle(prefer_english);

	// https://discord.com/developers/docs/rich-presence/how-to#updating-presence-update-presence-payload-fields
	DiscordRichPresence rp = {};
	rp.largeImageKey = s_discord_presence_large_image_key;
	rp.largeImageText = s_discord_presence_large_image_text;
	rp.startTimestamp = s_discord_presence_time_epoch;

	if (rp_title.empty())
		rp.details = TRANSLATE("VMManager", "No Game Running");
	else
		rp.details = rp_title.c_str();

	std::string state_string;

	auto lock = Achievements::GetLock();

	if (Achievements::HasActiveGame() && Achievements::HasAchievementsOrLeaderboards())
	{
		if (const std::string& icon_url = Achievements::GetGameIconURL(); !icon_url.empty())
		{
			rp.largeImageKey = icon_url.c_str();
			rp.largeImageText = s_title.c_str();
		}

		if (Achievements::HasRichPresence())
			rp.state = (state_string = StringUtil::Ellipsise(Achievements::GetRichPresenceString(), 128)).c_str();
	}

	Discord_UpdatePresence(&rp);
	Discord_RunCallbacks();
}

void VMManager::PollDiscordPresence()
{
	if (!s_discord_presence_active)
		return;

	Discord_RunCallbacks();
}

bool VMManager::WriteBytesToEESIORXFIFO(const std::span<const u8> data)
{
	if(ee_sio_rx_fifo.size() + data.size() > 1024)
	{
		Console.Warning("EE RX FIFO is full, not appending more bytes.");
		return false;
	}

	ee_sio_rx_fifo.insert(ee_sio_rx_fifo.end(), data.begin(), data.end());
	return true;
}

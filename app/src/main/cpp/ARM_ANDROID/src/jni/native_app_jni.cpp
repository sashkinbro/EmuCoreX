#include "common/AndroidLatencyTrace.h"
#include "common/AndroidLogging.h"
#include "emucorex/android_runtime.h"
#include "emucorex/android_crash_diagnostics.h"
#include "emucorex/upstream_vm_bridge.h"

#include "GS/GS.h"
#include "GS/Renderers/Common/GSRenderer.h"
#include "GS/Renderers/Vulkan/GSLsfg.h"
#include "MTGS.h"
#include "common/FileSystem.h"
#include "common/HostSys.h"
#include "common/HTTPDownloaderCurl.h"
#include "common/StringUtil.h"
#include "arm64/OaknutHelpers-arm64.h"
#include "emucorex/retro_achievements_android.h"
#include "ecx/Achievements.h"
#include "ecx/BuildVersion.h"
#include "ecx/HangTrace.h"
#include "ecx/Host.h"
#include "ecx/JitProfiler.h"
#include "ecx/VMManager.h"
#include "ecx/DEV9/ACJV.h"
#include "ecx/DEV9/InternetLinkAdapter.h"
#include "ecx/ps2/BiosTools.h"

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
#include "common/FPControl.h"
#include "ecx/Common.h"
#include "ecx/Config.h"
#include "ecx/R5900OpcodeTables.h"
#endif

#include "libchdr/chd.h"

#include <android/log.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <zip.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <thread>
#include <unistd.h>
#include <vector>

using emucorex::android::AndroidRuntime;
using emucorex::android::JStringToString;
using emucorex::android::StringToJString;

#if defined(__ANDROID__) && !defined(NDEBUG)
extern "C" JNIEXPORT jlong JNICALL
Java_com_sbro_emucorex_core_NativeApp_latencyTrace(JNIEnv*, jclass, jint event, jlong token)
{
    using namespace EmuCoreXLatency;
    if (event >= static_cast<int>(Operation::Pause) && event <= static_cast<int>(Operation::Load))
    {
        const Token started = Begin(static_cast<Operation>(event));
        Event(started, "bridge.enqueue");
        return static_cast<jlong>(started);
    }
    if (event == 10)
    {
        SetCurrent(static_cast<Token>(token));
        Event(Current(), "bridge.serial.start");
    }
    else if (event == 11)
    {
        Event(static_cast<Token>(token), "bridge.native.return");
        SetCurrent(0);
    }
    else if (event == 12)
    {
        SetCurrent(static_cast<Token>(token));
        Event(Current(), "bridge.save.await.start");
    }
    else if (event == 13)
    {
        Event(static_cast<Token>(token), "bridge.save.await.return");
        SetCurrent(0);
    }
    else if (event == 14)
    {
        Event(static_cast<Token>(token), "bridge.save.snapshot.enqueue");
    }
    return 0;
}
#endif


extern "C" JNIEXPORT jfloat JNICALL
Java_com_sbro_emucorex_core_NativeApp_getNominalFrameRate(JNIEnv*, jclass)
{
	return VMManager::HasValidVM() ? static_cast<jfloat>(VMManager::GetFrameRate()) : 0.0f;
}

extern "C" JNIEXPORT void JNICALL
Java_com_sbro_emucorex_core_NativeApp_setDisplayRefreshRate(JNIEnv*, jclass, jfloat refresh_rate)
{
	GSLsfg::SetHostRefreshRate(refresh_rate);
}

namespace
{
constexpr const char* LOG_TAG = "EmuCoreX";

#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
const char* TFXPreparationStateToken(emucorex::android::TFXPreparationState state)
{
	using State = emucorex::android::TFXPreparationState;
	switch (state)
	{
	case State::Idle: return "idle";
	case State::WaitingForLifecycle: return "waiting_for_lifecycle";
	case State::Starting: return "starting";
	case State::Running: return "running";
	case State::Cancelling: return "cancelling";
	case State::Completed: return "completed";
	case State::Cancelled: return "cancelled";
	case State::Failed: return "failed";
	case State::Unsupported: return "unsupported";
	}
	return "unknown";
}
#endif

#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
const char* TFXPreparationErrorToken(emucorex::android::TFXPreparationError error)
{
	using Error = emucorex::android::TFXPreparationError;
	switch (error)
	{
	case Error::None: return "none";
	case Error::LifecycleBusy: return "lifecycle_busy";
	case Error::UnsupportedRenderer: return "unsupported_renderer";
	case Error::CacheDisabled: return "cache_disabled";
	case Error::MissingSource: return "missing_source";
	case Error::DeviceCreationFailed: return "device_creation_failed";
	case Error::PipelineFailures: return "pipeline_failures";
	case Error::CheckpointFailed: return "checkpoint_failed";
	case Error::InternalError: return "internal_error";
	}
	return "unknown";
}
#endif

#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
std::string EscapeShaderPreparationJsonString(const std::string& value)
{
	static constexpr char HEX[] = "0123456789abcdef";
	std::string escaped;
	escaped.reserve(value.size() * 2);
	const auto append_unicode_escape = [&](u16 code_unit) {
		escaped += "\\u";
		escaped += HEX[(code_unit >> 12) & 0x0f];
		escaped += HEX[(code_unit >> 8) & 0x0f];
		escaped += HEX[(code_unit >> 4) & 0x0f];
		escaped += HEX[code_unit & 0x0f];
	};

	for (size_t offset = 0; offset < value.size();)
	{
		char32_t codepoint = 0;
		const size_t remaining = value.size() - offset;
		size_t consumed = StringUtil::DecodeUTF8(value.data() + offset, remaining, &codepoint);
		bool valid = consumed > 0 && consumed <= remaining && codepoint <= 0x10ffff &&
			!(codepoint >= 0xd800 && codepoint <= 0xdfff);
		if (valid)
		{
			const auto* const bytes = reinterpret_cast<const u8*>(value.data() + offset);
			for (size_t i = 1; i < consumed; i++)
			{
				if ((bytes[i] & 0xc0) != 0x80)
				{
					valid = false;
					break;
				}
			}
			if ((consumed == 2 && codepoint < 0x80) || (consumed == 3 && codepoint < 0x800) ||
				(consumed == 4 && codepoint < 0x10000))
			{
				valid = false;
			}
		}
		if (!valid)
		{
			codepoint = 0xfffd;
			consumed = 1;
		}
		offset += consumed;

		switch (codepoint)
		{
		case '"': escaped += "\\\""; break;
		case '\\': escaped += "\\\\"; break;
		case '\b': escaped += "\\b"; break;
		case '\f': escaped += "\\f"; break;
		case '\n': escaped += "\\n"; break;
		case '\r': escaped += "\\r"; break;
		case '\t': escaped += "\\t"; break;
		default:
			if (codepoint < 0x20)
			{
				escaped += "\\u00";
				escaped += HEX[(codepoint >> 4) & 0x0f];
				escaped += HEX[codepoint & 0x0f];
			}
			else if (codepoint <= 0x7f)
			{
				escaped += static_cast<char>(codepoint);
			}
			else if (codepoint <= 0xffff)
			{
				append_unicode_escape(static_cast<u16>(codepoint));
			}
			else
			{
				const u32 supplementary = static_cast<u32>(codepoint) - 0x10000;
				append_unicode_escape(static_cast<u16>(0xd800 + (supplementary >> 10)));
				append_unicode_escape(static_cast<u16>(0xdc00 + (supplementary & 0x3ff)));
			}
			break;
		}
	}
	return escaped;
}
#endif

#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
std::string ShaderPreparationStatusJson(const emucorex::android::TFXPreparationStatus& status)
{
	std::string json;
	json.reserve(status.adapter_name.size() + 320);
	json += "{\"schemaVersion\":1,\"jobId\":\"";
	json += std::to_string(status.job_id);
	json += "\",\"attempt\":" + std::to_string(status.attempt);
	json += ",\"state\":\"";
	json += TFXPreparationStateToken(status.state);
	json += "\",\"error\":\"";
	json += TFXPreparationErrorToken(status.error);
	json += "\",\"total\":" + std::to_string(status.total);
	json += ",\"completed\":" + std::to_string(status.completed);
	json += ",\"alreadyAvailable\":" + std::to_string(status.already_available);
	json += ",\"failed\":" + std::to_string(status.failed);
	json += ",\"cancelled\":" + std::to_string(status.cancelled);
	json += ",\"inFlight\":" + std::to_string(status.in_flight);
	json += ",\"finished\":";
	json += status.finished ? "true" : "false";
	json += ",\"checkpointSaved\":";
	json += status.checkpoint_saved ? "true" : "false";
	json += ",\"cancelRequested\":";
	json += status.cancel_requested ? "true" : "false";
	json += ",\"adapterName\":\"";
	json += EscapeShaderPreparationJsonString(status.adapter_name);
	json += "\"}";
	return json;
}
#endif

std::mutex s_callback_mutex;
JavaVM* s_java_vm = nullptr;
jclass s_native_app_class = nullptr;
jmethodID s_pad_vibration_method = nullptr;

struct PadVibrationDispatchState
{
	float large_motor = 0.0f;
	float small_motor = 0.0f;
	std::chrono::steady_clock::time_point last_dispatch{};
	bool dispatched = false;
};

std::array<PadVibrationDispatchState, 2> s_pad_vibration_dispatch_states{};

struct PadVibrationWorkerState
{
	std::mutex mutex;
	std::condition_variable cv;
	bool pending[2] = {false, false};
	float large[2] = {0.0f, 0.0f};
	float small[2] = {0.0f, 0.0f};
	bool stop_requested = false;
	std::thread thread;
};

PadVibrationWorkerState s_pad_vibration_worker;

constexpr auto PAD_VIBRATION_REFRESH_INTERVAL = std::chrono::milliseconds(40);
constexpr float PAD_VIBRATION_CHANGE_EPSILON = 0.002f;

void PadVibrationWorkerLoop()
{
	prctl(PR_SET_NAME, "PadRumble", 0, 0, 0);
	JavaVM* java_vm = nullptr;
	{
		std::lock_guard lock(s_callback_mutex);
		java_vm = s_java_vm;
	}
	if (!java_vm)
		return;

	JNIEnv* env = nullptr;
	bool did_attach = false;
	if (java_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
	{
		if (java_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env)
			return;
		did_attach = true;
	}

	for (;;)
	{
		bool pending_local[2] = {false, false};
		float large_local[2] = {0.0f, 0.0f};
		float small_local[2] = {0.0f, 0.0f};
		{
			std::unique_lock lock(s_pad_vibration_worker.mutex);
			s_pad_vibration_worker.cv.wait(lock, []() {
				return s_pad_vibration_worker.stop_requested ||
					s_pad_vibration_worker.pending[0] ||
					s_pad_vibration_worker.pending[1];
			});
			for (int i = 0; i < 2; i++)
			{
				if (s_pad_vibration_worker.pending[i])
				{
					pending_local[i] = true;
					large_local[i] = s_pad_vibration_worker.large[i];
					small_local[i] = s_pad_vibration_worker.small[i];
					s_pad_vibration_worker.pending[i] = false;
				}
			}
			if (s_pad_vibration_worker.stop_requested && !pending_local[0] && !pending_local[1])
				break;
		}

		jclass native_app_class = nullptr;
		jmethodID pad_vibration_method = nullptr;
		{
			std::lock_guard lock(s_callback_mutex);
			if (s_native_app_class && s_pad_vibration_method)
			{
				native_app_class = static_cast<jclass>(env->NewLocalRef(s_native_app_class));
				pad_vibration_method = s_pad_vibration_method;
			}
		}

		if (native_app_class && pad_vibration_method)
		{
			for (int i = 0; i < 2; i++)
			{
				if (!pending_local[i])
					continue;
				env->CallStaticVoidMethod(native_app_class, pad_vibration_method, static_cast<jint>(i),
					static_cast<jfloat>(large_local[i]), static_cast<jfloat>(small_local[i]));
				if (env->ExceptionCheck())
					env->ExceptionClear();
			}
			env->DeleteLocalRef(native_app_class);
		}
	}

	if (did_attach)
		java_vm->DetachCurrentThread();
}

void LogUnsupported(const char* feature)
{
	__android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Unsupported native feature requested in Phase 1: %s", feature);
}

jbyteArray ReadSaveStateScreenshot(JNIEnv* env, const std::string& path)
{
	if (path.empty())
		return nullptr;

	int error = 0;
	zip_t* zip = zip_open(path.c_str(), ZIP_RDONLY, &error);
	if (!zip)
	{
		__android_log_print(ANDROID_LOG_WARN, LOG_TAG, "failed to open savestate zip for screenshot: %s", path.c_str());
		return nullptr;
	}

	constexpr const char* SCREENSHOT_ENTRY = "Screenshot.png";
	zip_stat_t stat = {};
	if (zip_stat(zip, SCREENSHOT_ENTRY, 0, &stat) != 0 || stat.size == 0 ||
		stat.size > static_cast<zip_uint64_t>(32 * 1024 * 1024))
	{
		zip_close(zip);
		return nullptr;
	}

	zip_file_t* file = zip_fopen(zip, SCREENSHOT_ENTRY, 0);
	if (!file)
	{
		zip_close(zip);
		return nullptr;
	}

	std::vector<jbyte> bytes(static_cast<size_t>(stat.size));
	zip_uint64_t offset = 0;
	while (offset < stat.size)
	{
		const zip_int64_t read = zip_fread(file, bytes.data() + offset, stat.size - offset);
		if (read <= 0)
		{
			zip_fclose(file);
			zip_close(zip);
			return nullptr;
		}
		offset += static_cast<zip_uint64_t>(read);
	}

	zip_fclose(file);
	zip_close(zip);

	jbyteArray result = env->NewByteArray(static_cast<jsize>(bytes.size()));
	if (!result)
		return nullptr;
	env->SetByteArrayRegion(result, 0, static_cast<jsize>(bytes.size()), bytes.data());
	return result;
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
bool RunExecutableMemorySmokeTest()
{
	const long page_size_long = sysconf(_SC_PAGESIZE);
	const size_t page_size = page_size_long > 0 ? static_cast<size_t>(page_size_long) : static_cast<size_t>(4096);
	void* code = mmap(nullptr, page_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (code == MAP_FAILED)
		return false;

	const uint32_t instructions[] = {0x52800540u, 0xd65f03c0u};
	std::memcpy(code, instructions, sizeof(instructions));
	HostSys::FlushInstructionCache(code, sizeof(instructions));

	if (mprotect(code, page_size, PROT_READ | PROT_EXEC) != 0)
	{
		munmap(code, page_size);
		return false;
	}

	using SmokeFn = int (*)();
	const int result = reinterpret_cast<SmokeFn>(code)();
	const bool ok = result == 42;
	mprotect(code, page_size, PROT_NONE);
	munmap(code, page_size);
	if (!ok)
		return false;

	void* oak_code = mmap(nullptr, page_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (oak_code == MAP_FAILED)
		return false;

	oakSetAsmPtr(oak_code, page_size);
	void* oak_start = oakStartBlock();
	oakEmitSmokeReturn42();
	oakEndBlock();

	if (mprotect(oak_code, page_size, PROT_READ | PROT_EXEC) != 0)
	{
		munmap(oak_code, page_size);
		return false;
	}

	const int oak_result = reinterpret_cast<SmokeFn>(oak_start)();
	const bool oak_ok = oak_result == 42;
	mprotect(oak_code, page_size, PROT_NONE);
	munmap(oak_code, page_size);
	return oak_ok;
}
#endif
}

namespace emucorex::android
{
void ConfigureNativeAppCallbacks(JNIEnv* env, jclass native_app_class)
{
	std::lock_guard lock(s_callback_mutex);
	env->GetJavaVM(&s_java_vm);

	if (s_native_app_class)
		env->DeleteGlobalRef(s_native_app_class);
	s_native_app_class = static_cast<jclass>(env->NewGlobalRef(native_app_class));
	s_pad_vibration_method = s_native_app_class ?
		env->GetStaticMethodID(s_native_app_class, "onPadVibration", "(IFF)V") : nullptr;
	s_pad_vibration_dispatch_states = {};
	if (env->ExceptionCheck())
		env->ExceptionClear();
}

JavaVM* GetJavaVM()
{
	std::lock_guard lock(s_callback_mutex);
	return s_java_vm;
}

void ShutdownPadVibrationWorker()
{
	std::thread worker_to_join;
	{
		std::lock_guard lock(s_pad_vibration_worker.mutex);
		if (!s_pad_vibration_worker.thread.joinable())
			return;
		s_pad_vibration_worker.stop_requested = true;
		s_pad_vibration_worker.cv.notify_all();
		worker_to_join = std::move(s_pad_vibration_worker.thread);
	}
	if (worker_to_join.joinable())
		worker_to_join.join();
}

void DispatchPadVibration(int pad_index, float large_motor, float small_motor)
{
	if (pad_index < 0 || pad_index >= static_cast<int>(s_pad_vibration_dispatch_states.size()))
		return;

	large_motor = std::clamp(large_motor, 0.0f, 1.0f);
	small_motor = std::clamp(small_motor, 0.0f, 1.0f);
	{
		std::lock_guard lock(s_callback_mutex);
		if (!s_java_vm || !s_native_app_class || !s_pad_vibration_method)
			return;
	}

	const auto now = std::chrono::steady_clock::now();
	std::lock_guard lock(s_pad_vibration_worker.mutex);
	PadVibrationDispatchState& state = s_pad_vibration_dispatch_states[pad_index];
	const bool stopped = large_motor == 0.0f && small_motor == 0.0f;
	const bool transitioned_to_stop = stopped &&
		(state.large_motor != 0.0f || state.small_motor != 0.0f);
	const bool changed = !state.dispatched || transitioned_to_stop ||
		std::abs(state.large_motor - large_motor) > PAD_VIBRATION_CHANGE_EPSILON ||
		std::abs(state.small_motor - small_motor) > PAD_VIBRATION_CHANGE_EPSILON;
	if (!changed && (stopped || (now - state.last_dispatch) < PAD_VIBRATION_REFRESH_INTERVAL))
		return;

	state.large_motor = large_motor;
	state.small_motor = small_motor;
	state.last_dispatch = now;
	state.dispatched = true;

	s_pad_vibration_worker.large[pad_index] = large_motor;
	s_pad_vibration_worker.small[pad_index] = small_motor;
	s_pad_vibration_worker.pending[pad_index] = true;
	if (!s_pad_vibration_worker.thread.joinable())
	{
		s_pad_vibration_worker.stop_requested = false;
		s_pad_vibration_worker.thread = std::thread(PadVibrationWorkerLoop);
	}
	s_pad_vibration_worker.cv.notify_one();
}

void DispatchRetroAchievementsNotification(const char* kind, const char* title, const char* message, const char* image_path)
{
	JavaVM* java_vm = nullptr;
	jclass native_app_class = nullptr;
	{
		std::lock_guard lock(s_callback_mutex);
		java_vm = s_java_vm;
		native_app_class = s_native_app_class;
	}

	if (!java_vm || !native_app_class)
		return;

	JNIEnv* env = nullptr;
	bool did_attach = false;
	if (java_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
	{
		if (java_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env)
			return;
		did_attach = true;
	}

	jmethodID method = env->GetStaticMethodID(native_app_class, "onRetroAchievementsNotification",
		"(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
	if (method)
	{
		jstring j_kind = env->NewStringUTF(kind ? kind : "");
		jstring j_title = env->NewStringUTF(title ? title : "");
		jstring j_message = env->NewStringUTF(message ? message : "");
		jstring j_image_path = env->NewStringUTF(image_path ? image_path : "");
		if (j_kind && j_title && j_message && j_image_path)
			env->CallStaticVoidMethod(native_app_class, method, j_kind, j_title, j_message, j_image_path);

		if (j_kind)
			env->DeleteLocalRef(j_kind);
		if (j_title)
			env->DeleteLocalRef(j_title);
		if (j_message)
			env->DeleteLocalRef(j_message);
		if (j_image_path)
			env->DeleteLocalRef(j_image_path);
	}

	if (env->ExceptionCheck())
		env->ExceptionClear();

	if (did_attach)
		java_vm->DetachCurrentThread();
}

bool DispatchRetroAchievementsNotificationV2(int kind, const char* title, const char* description, int points,
	const char* extra, const char* image_path, int duration_ms)
{
	JavaVM* java_vm = nullptr;
	jclass native_app_class = nullptr;
	{
		std::lock_guard lock(s_callback_mutex);
		java_vm = s_java_vm;
		native_app_class = s_native_app_class;
	}

	if (!java_vm || !native_app_class)
		return false;

	JNIEnv* env = nullptr;
	bool did_attach = false;
	if (java_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
	{
		if (java_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env)
			return false;
		did_attach = true;
	}

	bool delivered = false;
	// A missing Kotlin implementation yields NoSuchMethodError here: clear it and let the caller fall back
	// to the legacy pre-formatted callback.
	jmethodID method = env->GetStaticMethodID(native_app_class, "onRetroAchievementsNotificationV2",
		"(ILjava/lang/String;Ljava/lang/String;ILjava/lang/String;Ljava/lang/String;I)V");
	if (!method && env->ExceptionCheck())
		env->ExceptionClear();
	if (method)
	{
		jstring j_title = env->NewStringUTF(title ? title : "");
		jstring j_description = env->NewStringUTF(description ? description : "");
		jstring j_extra = env->NewStringUTF(extra ? extra : "");
		jstring j_image_path = env->NewStringUTF(image_path ? image_path : "");
		if (j_title && j_description && j_extra && j_image_path)
		{
			env->CallStaticVoidMethod(native_app_class, method, static_cast<jint>(kind), j_title, j_description,
				static_cast<jint>(points), j_extra, j_image_path, static_cast<jint>(duration_ms));
			delivered = !env->ExceptionCheck();
		}

		if (j_title)
			env->DeleteLocalRef(j_title);
		if (j_description)
			env->DeleteLocalRef(j_description);
		if (j_extra)
			env->DeleteLocalRef(j_extra);
		if (j_image_path)
			env->DeleteLocalRef(j_image_path);
	}

	if (env->ExceptionCheck())
		env->ExceptionClear();

	if (did_attach)
		java_vm->DetachCurrentThread();
	return delivered;
}

void DispatchRetroAchievementsIndicator(int kind, int id, bool active, const char* title, const char* text, const char* badge_path)
{
	JavaVM* java_vm = nullptr;
	jclass native_app_class = nullptr;
	{
		std::lock_guard lock(s_callback_mutex);
		java_vm = s_java_vm;
		native_app_class = s_native_app_class;
	}

	if (!java_vm || !native_app_class)
		return;

	JNIEnv* env = nullptr;
	bool did_attach = false;
	if (java_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
	{
		if (java_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env)
			return;
		did_attach = true;
	}

	jmethodID method = env->GetStaticMethodID(native_app_class, "onRetroAchievementsIndicator",
		"(IIZLjava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
	if (!method && env->ExceptionCheck())
		env->ExceptionClear();
	if (method)
	{
		jstring j_title = env->NewStringUTF(title ? title : "");
		jstring j_text = env->NewStringUTF(text ? text : "");
		jstring j_badge_path = env->NewStringUTF(badge_path ? badge_path : "");
		if (j_title && j_text && j_badge_path)
			env->CallStaticVoidMethod(native_app_class, method, static_cast<jint>(kind), static_cast<jint>(id),
				static_cast<jboolean>(active ? JNI_TRUE : JNI_FALSE), j_title, j_text, j_badge_path);

		if (j_title)
			env->DeleteLocalRef(j_title);
		if (j_text)
			env->DeleteLocalRef(j_text);
		if (j_badge_path)
			env->DeleteLocalRef(j_badge_path);
	}

	if (env->ExceptionCheck())
		env->ExceptionClear();

	if (did_attach)
		java_vm->DetachCurrentThread();
}

bool DispatchRetroAchievementsSound(const char* path)
{
	JavaVM* java_vm = nullptr;
	jclass native_app_class = nullptr;
	{
		std::lock_guard lock(s_callback_mutex);
		java_vm = s_java_vm;
		native_app_class = s_native_app_class;
	}

	if (!java_vm || !native_app_class || !path || !*path)
		return false;

	JNIEnv* env = nullptr;
	bool did_attach = false;
	if (java_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
	{
		if (java_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env)
			return false;
		did_attach = true;
	}

	bool dispatched = false;
	jmethodID method = env->GetStaticMethodID(native_app_class, "onRetroAchievementsSound", "(Ljava/lang/String;)V");
	if (method)
	{
		jstring j_path = env->NewStringUTF(path);
		if (j_path)
		{
			env->CallStaticVoidMethod(native_app_class, method, j_path);
			dispatched = !env->ExceptionCheck();
			env->DeleteLocalRef(j_path);
		}
	}

	if (env->ExceptionCheck())
		env->ExceptionClear();

	if (did_attach)
		java_vm->DetachCurrentThread();
	return dispatched;
}

}

std::string ResolveArcadeAssetUriJNI(const char* manifest_uri, const char* relative_path)
{
	if (!manifest_uri || !relative_path)
		return {};

	JavaVM* java_vm = nullptr;
	jclass native_app_class = nullptr;
	{
		std::lock_guard lock(s_callback_mutex);
		java_vm = s_java_vm;
		native_app_class = s_native_app_class;
	}
	if (!java_vm || !native_app_class)
		return {};

	JNIEnv* env = nullptr;
	bool did_attach = false;
	if (java_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
	{
		if (java_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env)
			return {};
		did_attach = true;
	}

	std::string result;
	const jmethodID method = env->GetStaticMethodID(native_app_class, "resolveArcadeAssetUri",
		"(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
	if (method)
	{
		jstring j_manifest = env->NewStringUTF(manifest_uri);
		jstring j_relative = env->NewStringUTF(relative_path);
		if (j_manifest && j_relative)
		{
			jstring j_result = static_cast<jstring>(
				env->CallStaticObjectMethod(native_app_class, method, j_manifest, j_relative));
			if (j_result)
			{
				const char* chars = env->GetStringUTFChars(j_result, nullptr);
				if (chars)
				{
					result.assign(chars);
					env->ReleaseStringUTFChars(j_result, chars);
				}
				env->DeleteLocalRef(j_result);
			}
		}
		if (j_manifest)
			env->DeleteLocalRef(j_manifest);
		if (j_relative)
			env->DeleteLocalRef(j_relative);
	}
	if (env->ExceptionCheck())
	{
		env->ExceptionClear();
		result.clear();
	}
	if (did_attach)
		java_vm->DetachCurrentThread();
	return result;
}

int FileSystem::OpenFDFileContent(const char* filename)
{
	if (!filename)
		return -1;

	JavaVM* java_vm = nullptr;
	jclass native_app_class = nullptr;
	{
		std::lock_guard lock(s_callback_mutex);
		java_vm = s_java_vm;
		native_app_class = s_native_app_class;
	}

	if (!java_vm || !native_app_class)
		return -1;

	JNIEnv* env = nullptr;
	bool did_attach = false;
	if (java_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
	{
		if (java_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env)
			return -1;
		did_attach = true;
	}

	jint fd = -1;
	jmethodID method = env->GetStaticMethodID(native_app_class, "openContentUri", "(Ljava/lang/String;)I");
	if (method)
	{
		jstring j_filename = env->NewStringUTF(filename);
		if (j_filename)
		{
			fd = env->CallStaticIntMethod(native_app_class, method, j_filename);
			env->DeleteLocalRef(j_filename);
		}
	}

	if (env->ExceptionCheck())
	{
		env->ExceptionClear();
		fd = -1;
	}

	if (did_attach)
		java_vm->DetachCurrentThread();

	return fd;
}

extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_initialize(JNIEnv* env, jclass clazz, jstring path, jint api_ver) { emucorex::android::ConfigureNativeAppCallbacks(env, clazz); AndroidRuntime::Instance().Initialize(JStringToString(env, path), api_ver); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_reloadDataRoot(JNIEnv* env, jclass, jstring path) { AndroidRuntime::Instance().ReloadDataRoot(JStringToString(env, path)); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setSystemCaBundlePath(JNIEnv* env, jclass, jstring path) { HTTPDownloaderCurl::SetCABundlePath(JStringToString(env, path)); }
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getGameTitle(JNIEnv* env, jclass, jstring path) { return StringToJString(env, AndroidRuntime::Instance().GetGameTitle(JStringToString(env, path))); }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_isBiosPath(JNIEnv* env, jclass, jstring path)
{
	u32 version = 0;
	u32 region = 0;
	std::string description;
	std::string zone;
	return IsBIOS(JStringToString(env, path).c_str(), version, description, region, zone) ? JNI_TRUE : JNI_FALSE;
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_isBiosFd(JNIEnv*, jclass, jint fd)
{
	if (fd < 0)
		return JNI_FALSE;

	char path[64];
	std::snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
	u32 version = 0;
	u32 region = 0;
	std::string description;
	std::string zone;
	const bool valid = IsBIOS(path, version, description, region, zone);
	close(fd);
	return valid ? JNI_TRUE : JNI_FALSE;
}
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setPerformanceMetricsEnabled(JNIEnv*, jclass, jboolean visible, jboolean detailed, jboolean gpu_timing)
{
	emucorex::android::SetPerformanceMetricsCallbackEnabled(
		visible == JNI_TRUE, detailed == JNI_TRUE, gpu_timing == JNI_TRUE);
}
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getPerformanceMetricsSnapshot(JNIEnv* env, jclass)
{
	return StringToJString(env, emucorex::android::GetPerformanceMetricsSnapshot());
}

extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_GameplayProfilingDeviceTest_readMetricsSample(JNIEnv* env, jobject)
{
	return StringToJString(env, emucorex::android::GetGameplayProfilingSample());
}

extern "C" JNIEXPORT jfloatArray JNICALL Java_com_sbro_emucorex_core_NativeApp_getDisplayDrawRect(JNIEnv* env, jclass)
{
	if (!AndroidRuntime::Instance().HasValidVm())
		return nullptr;
	const GSVector4 rect = GSRenderer::GetLastDrawRect();
	const jfloat values[4] = {rect.x, rect.y, rect.z, rect.w};
	jfloatArray result = env->NewFloatArray(4);
	if (result)
		env->SetFloatArrayRegion(result, 0, 4, values);
	return result;
}
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getCoreVersion(JNIEnv* env, jclass)
{
	return StringToJString(env, BuildVersion::GitRev ? BuildVersion::GitRev : "Unknown");
}
#ifndef EMUCOREX_DISABLE_GS_DIAGNOSTICS
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_queueGsDumpNative(JNIEnv*, jclass, jint frames)
{
	const u32 dump_frames = frames > 0 ? static_cast<u32>(frames) : 0;
	Host::RunOnGSThread([dump_frames]() {
		GSConfig.GSDumpCompression = GSDumpCompressionMethod::Uncompressed;
		GSQueueSnapshot(std::string(), dump_frames);
	});
}
#endif

extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setPadButton(JNIEnv*, jclass, jint pad_index, jint index, jint range, jboolean pressed) { AndroidRuntime::Instance().SetPadButton(pad_index, index, range, pressed == JNI_TRUE); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_resetPadStateFromSource(JNIEnv*, jclass, jint pad_index, jint source) { AndroidRuntime::Instance().ResetPadStateFromSource(pad_index, source); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setPadButtonFromSource(JNIEnv*, jclass, jint pad_index, jint index, jint range, jboolean pressed, jint source) { AndroidRuntime::Instance().SetPadButtonFromSource(pad_index, index, range, pressed == JNI_TRUE, source); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setInternetLinkTransportReady(JNIEnv*, jclass, jboolean ready) { InternetLinkBridge::SetTransportReady(ready == JNI_TRUE); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_resetInternetLinkTransport(JNIEnv*, jclass) { InternetLinkBridge::Reset(); }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_pushInternetLinkFrame(JNIEnv* env, jclass, jbyteArray frame)
{
	if (frame == nullptr)
		return JNI_FALSE;
	const jsize size = env->GetArrayLength(frame);
	if (size <= 0 || size > 1514)
		return JNI_FALSE;
	std::array<std::uint8_t, 1514> data{};
	env->GetByteArrayRegion(frame, 0, size, reinterpret_cast<jbyte*>(data.data()));
	return InternetLinkBridge::PushInbound(data.data(), static_cast<std::size_t>(size)) ? JNI_TRUE : JNI_FALSE;
}
extern "C" JNIEXPORT jbyteArray JNICALL Java_com_sbro_emucorex_core_NativeApp_pollInternetLinkFrame(JNIEnv* env, jclass)
{
	std::array<std::uint8_t, 1514> data{};
	std::size_t size = 0;
	if (!InternetLinkBridge::PopOutbound(data.data(), data.size(), &size))
		return nullptr;
	jbyteArray result = env->NewByteArray(static_cast<jsize>(size));
	if (result != nullptr)
		env->SetByteArrayRegion(result, 0, static_cast<jsize>(size), reinterpret_cast<const jbyte*>(data.data()));
	return result;
}
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setPadPressureModifierAmount(JNIEnv*, jclass, jint amount_percent) { AndroidRuntime::Instance().SetPadPressureModifierAmount(amount_percent); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_onHostKeyEvent(JNIEnv*, jclass, jint key_code, jboolean pressed) { AndroidRuntime::Instance().OnHostKeyEvent(key_code, pressed == JNI_TRUE); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_onHostMousePosition(JNIEnv*, jclass, jfloat x, jfloat y) { AndroidRuntime::Instance().OnHostMousePosition(x, y); }
extern "C" JNIEXPORT jint JNICALL Java_com_sbro_emucorex_core_NativeApp_getArcadeInputMode(JNIEnv*, jclass)
{
	if (!VMManager::HasValidVM())
		return -1;
	if (ACJV::GetGameId().empty())
		return 0;
	return ACJV::GetMode() == JVS_MODE::LIGHTGUN ? 2 : 1;
}
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_onHostMouseButton(JNIEnv*, jclass, jint button, jboolean pressed) { AndroidRuntime::Instance().OnHostMouseButton(button, pressed == JNI_TRUE); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_onHostMouseWheel(JNIEnv*, jclass, jfloat horizontal, jfloat vertical) { AndroidRuntime::Instance().OnHostMouseWheel(horizontal, vertical); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_resetKeyStatus(JNIEnv*, jclass) { AndroidRuntime::Instance().ResetKeyStatus(); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_resetPadState(JNIEnv*, jclass, jint pad_index) { AndroidRuntime::Instance().ResetPadState(pad_index); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setAspectRatio(JNIEnv*, jclass, jint type)
{
	const int normalized=(type>=0&&type<static_cast<int>(AspectRatioType::MaxCount))?type:1;
	const char* value=EcxConfig::GSOptions::AspectRatioNames[normalized];
	AndroidRuntime::Instance().SetSetting("EmuCore/GS", "AspectRatio", "string", value);
}
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_renderUpscalemultiplier(JNIEnv*, jclass, jfloat value) { AndroidRuntime::Instance().SetSetting("EmuCore/GS", "upscale_multiplier", "float", std::to_string(value)); }
extern "C" JNIEXPORT jint JNICALL Java_com_sbro_emucorex_core_NativeApp_getMaxUpscaleMultiplier(JNIEnv*, jclass, jint renderer)
{
	return static_cast<jint>(emucorex::android::QueryMaxUpscaleMultiplier(renderer));
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_validateLosslessDll(
	JNIEnv* env, jclass, jstring path)
{
	return GSLsfg::LooksLikeLosslessDll(JStringToString(env, path)) ? JNI_TRUE : JNI_FALSE;
}
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_renderGpu(JNIEnv*, jclass, jint value) { AndroidRuntime::Instance().SetSetting("EmuCore/GS", "Renderer", "int", std::to_string(value)); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setCustomDriverPath(JNIEnv* env, jclass, jstring path) { AndroidRuntime::Instance().SetSetting("EmuCoreX", "CustomDriverPath", "string", JStringToString(env, path)); }
extern "C" JNIEXPORT jint JNICALL Java_com_sbro_emucorex_core_NativeApp_reloadGpuDriver(JNIEnv* env, jclass, jstring path) { return static_cast<jint>(emucorex::android::ReloadGpuDriver(path ? JStringToString(env, path) : std::string())); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setNativeLibraryDir(JNIEnv* env, jclass, jstring path) { AndroidRuntime::Instance().SetNativeLibraryDir(JStringToString(env, path)); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_beginSettingsBatch(JNIEnv*, jclass) { AndroidRuntime::Instance().BeginSettingsBatch(); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_endSettingsBatch(JNIEnv*, jclass) { AndroidRuntime::Instance().EndSettingsBatch(); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setSetting(JNIEnv* env, jclass, jstring section, jstring key, jstring type, jstring value) { AndroidRuntime::Instance().SetSetting(JStringToString(env, section), JStringToString(env, key), JStringToString(env, type), JStringToString(env, value)); }
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getSetting(JNIEnv* env, jclass, jstring section, jstring key, jstring) { return StringToJString(env, AndroidRuntime::Instance().GetSetting(JStringToString(env, section), JStringToString(env, key))); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setFrameSkip(JNIEnv*, jclass, jint frames) { GSSetManualFrameSkip(static_cast<u32>(std::clamp<jint>(frames, 0, 4))); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setFrameLimitEnabled(JNIEnv*, jclass, jboolean enabled) { AndroidRuntime::Instance().SetFrameLimitEnabled(enabled == JNI_TRUE); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setTurboModeEnabled(JNIEnv*, jclass, jboolean enabled) { AndroidRuntime::Instance().SetTurboModeEnabled(enabled == JNI_TRUE); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_reloadPatches(JNIEnv*, jclass) { AndroidRuntime::Instance().ReloadPatches(); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_onNativeSurfaceCreated(JNIEnv*, jclass) {
	EMUCOREX_DIAGNOSTIC_LOG_WRITE(ANDROID_LOG_DEBUG, "EmuCoreX", "onNativeSurfaceCreated: JNI callback (no-op)");
}
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_onNativeSurfaceChanged(
	JNIEnv* env, jclass, jobject surface, jint width, jint height, jfloat refresh_rate, jlong generation)
{
	EMUCOREX_DIAGNOSTIC_LOG_PRINT(ANDROID_LOG_DEBUG, "EmuCoreX", "onNativeSurfaceChanged: surface=%p width=%d height=%d rate=%.2f",
		reinterpret_cast<void*>(surface), width, height, static_cast<double>(refresh_rate));
	ANativeWindow* window = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
	EMUCOREX_DIAGNOSTIC_LOG_PRINT(ANDROID_LOG_DEBUG, "EmuCoreX", "onNativeSurfaceChanged: ANativeWindow=%p",
		reinterpret_cast<void*>(window));
	AndroidRuntime::Instance().SetNativeSurface(window, width, height, refresh_rate, static_cast<uint64_t>(generation));
}
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_onNativeSurfaceDestroyed(JNIEnv*, jclass, jlong generation) {
	EMUCOREX_DIAGNOSTIC_LOG_WRITE(ANDROID_LOG_DEBUG, "EmuCoreX", "onNativeSurfaceDestroyed: JNI callback");
	AndroidRuntime::Instance().ClearSurface(static_cast<uint64_t>(generation));
}
#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_checkShaderPreparationReadiness(JNIEnv*, jclass)
{
	try { return AndroidRuntime::Instance().CheckTFXPreparationReadiness() ? JNI_TRUE : JNI_FALSE; }
	catch (...) { return JNI_FALSE; }
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_startShaderPreparation(JNIEnv*, jclass)
{
	try
	{
		return AndroidRuntime::Instance().StartTFXPreparation() ? JNI_TRUE : JNI_FALSE;
	}
	catch (...)
	{
		__android_log_write(ANDROID_LOG_ERROR, LOG_TAG, "Unable to start shader preparation job");
		return JNI_FALSE;
	}
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_cancelShaderPreparation(JNIEnv*, jclass, jlong job_id)
{
	if (job_id <= 0)
		return JNI_FALSE;
	try
	{
		return AndroidRuntime::Instance().CancelTFXPreparation(static_cast<uint64_t>(job_id)) ? JNI_TRUE : JNI_FALSE;
	}
	catch (...)
	{
		__android_log_write(ANDROID_LOG_ERROR, LOG_TAG, "Unable to cancel shader preparation job");
		return JNI_FALSE;
	}
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_resumeShaderPreparation(JNIEnv*, jclass, jlong job_id)
{
	if (job_id <= 0)
		return JNI_FALSE;
	try
	{
		return AndroidRuntime::Instance().ResumeTFXPreparation(static_cast<uint64_t>(job_id)) ? JNI_TRUE : JNI_FALSE;
	}
	catch (...)
	{
		__android_log_write(ANDROID_LOG_ERROR, LOG_TAG, "Unable to resume shader preparation job");
		return JNI_FALSE;
	}
}
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getShaderPreparationStatusSnapshot(JNIEnv* env, jclass)
{
	try
	{
		return StringToJString(env, ShaderPreparationStatusJson(AndroidRuntime::Instance().GetTFXPreparationStatus()));
	}
	catch (...)
	{
		__android_log_write(ANDROID_LOG_ERROR, LOG_TAG, "Unable to read shader preparation status");
		return nullptr;
	}
}
#else
// ABI-compatible responses contain no preparation runtime or Vulkan worker entry.
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_checkShaderPreparationReadiness(JNIEnv*, jclass) { return JNI_FALSE; }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_startShaderPreparation(JNIEnv*, jclass) { return JNI_FALSE; }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_cancelShaderPreparation(JNIEnv*, jclass, jlong) { return JNI_FALSE; }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_resumeShaderPreparation(JNIEnv*, jclass, jlong) { return JNI_FALSE; }
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getShaderPreparationStatusSnapshot(JNIEnv* env, jclass)
{
    // No job can be admitted in this build, so report the canonical idle snapshot.
    return StringToJString(env, R"({"schemaVersion":1,"jobId":"0","attempt":0,"state":"idle","error":"none","total":0,"completed":0,"alreadyAvailable":0,"failed":0,"cancelled":0,"inFlight":0,"finished":false,"checkpointSaved":false,"cancelRequested":false,"adapterName":""})");
}
#endif

extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_runVMThread(JNIEnv* env, jclass, jstring path) { return AndroidRuntime::Instance().StartVm(JStringToString(env, path), false, 0) ? JNI_TRUE : JNI_FALSE; }
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getLastBootError(JNIEnv* env, jclass)
{
	const std::string message = emucorex::android::GetLastBootError();
	if (message.empty())
		return nullptr;

	return StringToJString(env, message);
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_changeDisc(JNIEnv* env, jclass, jstring path) { return AndroidRuntime::Instance().ChangeDisc(JStringToString(env, path)) ? JNI_TRUE : JNI_FALSE; }
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern "C" JNIEXPORT jint JNICALL Java_com_sbro_emucorex_core_NativeApp_runBootSmokeProbeNative(JNIEnv* env, jclass, jstring path, jint steps) { return AndroidRuntime::Instance().StartVm(JStringToString(env, path), false, steps) ? 1 : 0; }
#endif
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_runJitExecutableMemorySmokeTest(JNIEnv*, jclass) { return RunExecutableMemorySmokeTest() ? JNI_TRUE : JNI_FALSE; }
#endif
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_runEeFpuDivRoundingSelfTest(JNIEnv* env, jclass)
{
	struct TestCase
	{
		s32 input;
		u32 expected;
	};
	static constexpr std::array<TestCase, 10> CASES = {{{1, 0x3b808081u}, {2, 0x3c008081u},
		{3, 0x3c40c0c1u}, {64, 0x3e808081u}, {92, 0x3eb8b8b9u}, {127, 0x3efefeffu},
		{128, 0x3f008081u}, {160, 0x3f20a0a1u}, {182, 0x3f36b6b7u}, {254, 0x3f7efeffu}}};

	const cpuRegisters saved_cpu = cpuRegs;
	const fpuRegisters saved_fpu = fpuRegs;
	const FPControlRegister saved_fpu_fpcr = EmuConfig.Cpu.FPUFPCR;
	const FPControlRegister saved_div_fpcr = EmuConfig.Cpu.FPUDivFPCR;
	const FPControlRegister saved_host_fpcr = FPControlRegister::GetCurrent();
	auto restore = [&]() {
		cpuRegs = saved_cpu;
		fpuRegs = saved_fpu;
		EmuConfig.Cpu.FPUFPCR = saved_fpu_fpcr;
		EmuConfig.Cpu.FPUDivFPCR = saved_div_fpcr;
		FPControlRegister::SetCurrent(saved_host_fpcr);
	};

	FPControlRegister ee_fpcr = FPControlRegister::GetDefault();
	ee_fpcr.DisableExceptions();
	ee_fpcr = ee_fpcr.SetDenormalsAreZero(true);
	ee_fpcr = ee_fpcr.SetFlushToZero(true);
	ee_fpcr.SetRoundMode(FPRoundMode::ChopZero);
	EmuConfig.Cpu.FPUFPCR = ee_fpcr;
	EmuConfig.Cpu.FPUDivFPCR = FPControlRegister(ee_fpcr).SetRoundMode(FPRoundMode::Nearest);
	FPControlRegister::SetCurrent(ee_fpcr);

	constexpr u32 FS = 1;
	constexpr u32 FT = 2;
	constexpr u32 FD = 3;
	cpuRegs.code = (FT << 16) | (FS << 11) | (FD << 6) | 0x03u;
	fpuRegs.fpr[FT].UL = 0x437f0000u;
	for (const TestCase& test : CASES)
	{
		fpuRegs.fpr[FS].SL = test.input;
		R5900::Interpreter::OpcodeImpl::COP1::CVT_S();
		fpuRegs.fpr[FS].UL = fpuRegs.fpr[FD].UL;
		R5900::Interpreter::OpcodeImpl::COP1::DIV_S();
		const u32 actual = fpuRegs.fpr[FD].UL;
		if (actual != test.expected)
		{
			char message[96];
			std::snprintf(message, sizeof(message), "input=%d expected=%08x actual=%08x",
				test.input, test.expected, actual);
			restore();
			return StringToJString(env, message);
		}
		if (FPControlRegister::GetCurrent() != ee_fpcr)
		{
			restore();
			return StringToJString(env, "DIV.S did not restore the EE FPCR");
		}
	}
	restore();
	return StringToJString(env, "ok");
}
#endif
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_bootElf(JNIEnv* env, jclass, jstring path) { return AndroidRuntime::Instance().StartVm(JStringToString(env, path), true, 0) ? JNI_TRUE : JNI_FALSE; }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_bootIrx(JNIEnv* env, jclass, jstring path) { return AndroidRuntime::Instance().StartVm(JStringToString(env, path), false, 0, true) ? JNI_TRUE : JNI_FALSE; }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_pause(JNIEnv*, jclass) { AndroidRuntime::Instance().Pause(); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_resume(JNIEnv*, jclass) { AndroidRuntime::Instance().Resume(); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_shutdown(JNIEnv*, jclass) { AndroidRuntime::Instance().Shutdown(); emucorex::android::ShutdownPadVibrationWorker(); }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_refreshBIOS(JNIEnv*, jclass) { AndroidRuntime::Instance().SetSetting("EmuCoreX", "RefreshBIOS", "bool", "true"); }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_hasValidVm(JNIEnv*, jclass) { return AndroidRuntime::Instance().HasValidVm() ? JNI_TRUE : JNI_FALSE; }
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getGameSerial(JNIEnv* env, jclass) { return StringToJString(env, AndroidRuntime::Instance().GetGameSerial()); }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_saveStateToSlot(JNIEnv*, jclass, jint slot) { return AndroidRuntime::Instance().SaveStateToSlot(slot) ? JNI_TRUE : JNI_FALSE; }
extern "C" JNIEXPORT jlong JNICALL Java_com_sbro_emucorex_core_NativeApp_beginSaveStateToSlot(JNIEnv*, jclass, jint slot) { return static_cast<jlong>(AndroidRuntime::Instance().BeginSaveStateToSlot(slot)); }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_awaitSaveStateSave(JNIEnv*, jclass, jlong ticket) { return AndroidRuntime::Instance().AwaitSaveStateSave(static_cast<uint64_t>(ticket)) ? JNI_TRUE : JNI_FALSE; }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_loadStateFromSlot(JNIEnv*, jclass, jint slot) { return AndroidRuntime::Instance().LoadStateFromSlot(slot) ? JNI_TRUE : JNI_FALSE; }
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_waitForSaveStateFlush(JNIEnv*, jclass) { AndroidRuntime::Instance().WaitForSaveStateFlush(); }
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getSaveStatePathForFile(JNIEnv* env, jclass, jstring path, jint slot) { return StringToJString(env, AndroidRuntime::Instance().GetSaveStatePathForFile(JStringToString(env, path), slot)); }
extern "C" JNIEXPORT jbyteArray JNICALL Java_com_sbro_emucorex_core_NativeApp_getSaveStateScreenshot(JNIEnv* env, jclass, jstring path)
{
	return ReadSaveStateScreenshot(env, JStringToString(env, path));
}
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getRetroAchievementGameData(JNIEnv* env, jclass, jstring)
{
	const std::string json = Achievements::GetActiveGameDataJSON();
	return json.empty() ? nullptr : StringToJString(env, json);
}
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_getRetroAchievementsAccountData(JNIEnv* env, jclass)
{
	const std::string json = Achievements::GetAccountProgressJSON();
	return json.empty() ? nullptr : StringToJString(env, json);
}
extern "C" JNIEXPORT jstring JNICALL Java_com_sbro_emucorex_core_NativeApp_listMemoryCards(JNIEnv* env, jclass) { return StringToJString(env, AndroidRuntime::Instance().ListMemoryCards()); }
extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_createMemoryCard(JNIEnv* env, jclass, jstring name, jint type, jint file_type) { return AndroidRuntime::Instance().CreateMemoryCard(JStringToString(env, name), type, file_type) ? JNI_TRUE : JNI_FALSE; }
extern "C" JNIEXPORT jint JNICALL Java_com_sbro_emucorex_core_NativeApp_convertIsoToChd(JNIEnv*, jclass, jstring)
{
	LogUnsupported("native ISO to CHD conversion");
	return -1;
}

// Writes the plain ISO image stored in a CHD file. libchdr decompresses every codec the
// emulator itself supports, so this covers zlib/lzma/huffman/flac CD and DVD images.
// The callback (if present) receives periodic byte progress and may return true to abort.
extern "C" JNIEXPORT jint JNICALL Java_com_sbro_emucorex_core_NativeApp_convertChdToIso(
	JNIEnv* env, jclass, jstring source_path, jstring target_path, jobject progress_callback)
{
	if (source_path == nullptr || target_path == nullptr)
		return -1;

	const std::string source = JStringToString(env, source_path);
	const std::string target = JStringToString(env, target_path);
	if (source.empty() || target.empty())
		return -1;

	chd_file* chd = nullptr;
	const chd_error open_error = chd_open(source.c_str(), CHD_OPEN_READ, nullptr, &chd);
	if (open_error != CHDERR_NONE || chd == nullptr)
	{
		__android_log_print(ANDROID_LOG_WARN, LOG_TAG, "convertChdToIso: chd_open failed (%s)",
			chd_error_string(open_error));
		return open_error == CHDERR_REQUIRES_PARENT ? -10 : -2;
	}

	const chd_header* header = chd_get_header(chd);
	if (header == nullptr || header->hunkbytes == 0)
	{
		chd_close(chd);
		return -3;
	}

	const uint32_t hunk_bytes = header->hunkbytes;
	const uint64_t logical_bytes = header->logicalbytes;
	const uint64_t hunk_count = (logical_bytes + hunk_bytes - 1) / hunk_bytes;
	if (logical_bytes == 0 || hunk_count > 0xffffffffull)
	{
		chd_close(chd);
		return -4;
	}

	std::FILE* output = std::fopen(target.c_str(), "wb");
	if (output == nullptr)
	{
		chd_close(chd);
		return -5;
	}

	jmethodID progress_method = nullptr;
	if (progress_callback != nullptr)
	{
		jclass callback_class = env->GetObjectClass(progress_callback);
		if (callback_class != nullptr)
		{
			progress_method = env->GetMethodID(callback_class, "onProgress", "(JJ)Z");
			env->DeleteLocalRef(callback_class);
		}
	}

	std::vector<uint8_t> hunk(hunk_bytes);
	int result = 0;
	uint64_t written = 0;
	for (uint64_t index = 0; index < hunk_count; ++index)
	{
		if (chd_read(chd, static_cast<uint32_t>(index), hunk.data()) != CHDERR_NONE)
		{
			result = -6;
			break;
		}

		const uint64_t offset = index * hunk_bytes;
		const size_t to_write = static_cast<size_t>(std::min<uint64_t>(hunk_bytes, logical_bytes - offset));
		if (std::fwrite(hunk.data(), 1, to_write, output) != to_write)
		{
			result = -7;
			break;
		}
		written += to_write;

		if (progress_method != nullptr && progress_callback != nullptr && (index % 64) == 0)
		{
			const jboolean cancelled = env->CallBooleanMethod(
				progress_callback, progress_method, static_cast<jlong>(written), static_cast<jlong>(logical_bytes));
			if (env->ExceptionCheck())
			{
				env->ExceptionClear();
				result = -8;
				break;
			}
			if (cancelled == JNI_TRUE)
			{
				result = -9;
				break;
			}
		}
	}

	if (result == 0 && progress_method != nullptr && progress_callback != nullptr)
	{
		env->CallBooleanMethod(progress_callback, progress_method,
			static_cast<jlong>(logical_bytes), static_cast<jlong>(logical_bytes));
		if (env->ExceptionCheck())
			env->ExceptionClear();
	}

	// The last buffered bytes are written here, and the storage can be full.
	if (std::fclose(output) != 0 && result == 0)
		result = -7;
	chd_close(chd);
	if (result != 0)
		std::remove(target.c_str());
	return result;
}

// Debug tooling entry points. JitProfiler and HangTrace only exist in debug
// builds; the release build has no JNI surface for them at all.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_startJitProfiler(JNIEnv*, jclass)
{
	JitProfiler::Start();
}

extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_stopJitProfiler(JNIEnv*, jclass)
{
	JitProfiler::Stop();
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_isJitProfilerActive(JNIEnv*, jclass)
{
	return JitProfiler::IsActive() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_startHangTrace(JNIEnv*, jclass)
{
	HangTrace::Start();
}

extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_stopHangTrace(JNIEnv*, jclass)
{
	HangTrace::Stop();
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_isHangTraceActive(JNIEnv*, jclass)
{
	return HangTrace::IsActive() ? JNI_TRUE : JNI_FALSE;
}
#endif

extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_setNativeCrashLogFilePath(JNIEnv* env, jclass, jstring path)
{
	emucorex::android::SetNativeCrashLogFilePath(JStringToString(env, path).c_str());
	emucorex::android::InstallNativeCrashSignalHandler();
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
extern "C" __attribute__((visibility("default"))) int EmuCoreXRunTFXPreparationSnapshotTests(const char*)
{
	using State = emucorex::android::TFXPreparationState;
	using Error = emucorex::android::TFXPreparationError;
	using Status = emucorex::android::TFXPreparationStatus;
	unsigned checks = 0;
	unsigned failures = 0;
	const auto check = [&](bool condition, const char* label) {
		++checks;
		if (!condition)
			++failures;
		std::printf("%s %s\n", condition ? "PASS" : "FAIL", label);
	};

	check(std::string(TFXPreparationStateToken(State::Idle)) == "idle", "snapshot maps idle state token");
	check(std::string(TFXPreparationStateToken(State::WaitingForLifecycle)) == "waiting_for_lifecycle", "snapshot maps waiting state token");
	check(std::string(TFXPreparationStateToken(State::Starting)) == "starting", "snapshot maps starting state token");
	check(std::string(TFXPreparationStateToken(State::Running)) == "running", "snapshot maps running state token");
	check(std::string(TFXPreparationStateToken(State::Cancelling)) == "cancelling", "snapshot maps cancelling state token");
	check(std::string(TFXPreparationStateToken(State::Completed)) == "completed", "snapshot maps completed state token");
	check(std::string(TFXPreparationStateToken(State::Cancelled)) == "cancelled", "snapshot maps cancelled state token");
	check(std::string(TFXPreparationStateToken(State::Failed)) == "failed", "snapshot maps failed state token");
	check(std::string(TFXPreparationStateToken(State::Unsupported)) == "unsupported", "snapshot maps unsupported state token");
	check(std::string(TFXPreparationErrorToken(Error::None)) == "none", "snapshot maps no-error token");
	check(std::string(TFXPreparationErrorToken(Error::LifecycleBusy)) == "lifecycle_busy", "snapshot maps lifecycle error token");
	check(std::string(TFXPreparationErrorToken(Error::UnsupportedRenderer)) == "unsupported_renderer", "snapshot maps renderer error token");
	check(std::string(TFXPreparationErrorToken(Error::CacheDisabled)) == "cache_disabled", "snapshot maps cache error token");
	check(std::string(TFXPreparationErrorToken(Error::MissingSource)) == "missing_source", "snapshot maps source error token");
	check(std::string(TFXPreparationErrorToken(Error::DeviceCreationFailed)) == "device_creation_failed", "snapshot maps device error token");
	check(std::string(TFXPreparationErrorToken(Error::PipelineFailures)) == "pipeline_failures", "snapshot maps pipeline error token");
	check(std::string(TFXPreparationErrorToken(Error::CheckpointFailed)) == "checkpoint_failed", "snapshot maps checkpoint error token");
	check(std::string(TFXPreparationErrorToken(Error::InternalError)) == "internal_error", "snapshot maps internal error token");
	check(EscapeShaderPreparationJsonString("ASCII \"quoted\" \\ slash\nline\t\x01") ==
		R"(ASCII \"quoted\" \\ slash\nline\t\u0001)",
		"snapshot preserves established ASCII JSON escaping");
	const std::string unicode_adapter = std::string("GPU ") + "\xc3\xa9" + "\xd0\x96" + "\xf0\x9f\x96\xa5";
	check(EscapeShaderPreparationJsonString(unicode_adapter) == R"(GPU \u00e9\u0416\ud83d\udda5)",
		"snapshot converts BMP and supplementary UTF-8 to ASCII JSON escapes");
	std::string invalid_utf8_adapter = "GPU ";
	invalid_utf8_adapter.push_back(static_cast<char>(0xff));
	check(EscapeShaderPreparationJsonString(invalid_utf8_adapter) == R"(GPU \ufffd)",
		"snapshot replaces invalid UTF-8 bytes with deterministic replacement escape");

	const std::string idle_json = ShaderPreparationStatusJson(Status{});
	check(idle_json == "{\"schemaVersion\":1,\"jobId\":\"0\",\"attempt\":0,\"state\":\"idle\",\"error\":\"none\",\"total\":0,\"completed\":0,\"alreadyAvailable\":0,\"failed\":0,\"cancelled\":0,\"inFlight\":0,\"finished\":false,\"checkpointSaved\":false,\"cancelRequested\":false,\"adapterName\":\"\"}",
		"snapshot serializes complete idle schema");

	Status status;
	status.job_id = 0x7fffffffffffffffULL;
	status.attempt = 7;
	status.state = State::Running;
	status.error = Error::None;
	status.total = 3;
	status.completed = 1;
	status.in_flight = 2;
	status.adapter_name = "GPU \"name\" \\ path\nline\t";
	status.adapter_name.push_back(static_cast<char>(0x01));
	const std::string snapshot = ShaderPreparationStatusJson(status);
	const std::string expected_snapshot = R"({"schemaVersion":1,"jobId":"9223372036854775807","attempt":7,"state":"running","error":"none","total":3,"completed":1,"alreadyAvailable":0,"failed":0,"cancelled":0,"inFlight":2,"finished":false,"checkpointSaved":false,"cancelRequested":false,"adapterName":"GPU \"name\" \\ path\nline\t\u0001"})";
	check(snapshot == expected_snapshot, "snapshot serializes identity, counters, and adapter escapes exactly");
	std::printf("SNAPSHOT %s\n", snapshot.c_str());
	std::printf("RESULT checks=%u failures=%u\n", checks, failures);
	return failures ? 1 : 0;
}
#endif
#endif

extern "C" JNIEXPORT void JNICALL Java_com_sbro_emucorex_core_NativeApp_invalidateLosslessDll(JNIEnv*,jclass){GSLsfg::InvalidateDllVerdict();}

extern "C" JNIEXPORT jboolean JNICALL Java_com_sbro_emucorex_core_NativeApp_supportsFrameGenerationRenderer(JNIEnv*,jclass){return GSLsfg::HasSupportedRenderer()?JNI_TRUE:JNI_FALSE;}

extern "C" JNIEXPORT void JNICALL JNI_OnUnload(JavaVM*, void*)
{
	emucorex::android::ShutdownPadVibrationWorker();
}

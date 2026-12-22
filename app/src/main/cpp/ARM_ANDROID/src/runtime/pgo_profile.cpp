#include "emucorex/pgo_profile.h"

#include "common/FileSystem.h"
#include "common/Path.h"

#include <android/log.h>

extern "C" {
void __llvm_profile_set_filename(const char* name);
int __llvm_profile_write_file(void);
}

void emucorex::android::SetPgoProfileDirectory(const std::string& data_root)
{
	const std::string directory = Path::Combine(data_root, "pgo");
	if (!FileSystem::DirectoryExists(directory.c_str()) && !FileSystem::CreateDirectoryPath(directory.c_str(), true))
	{
		__android_log_print(ANDROID_LOG_ERROR, "EmuPgo", "cannot create %s", directory.c_str());
		return;
	}
	// The profile runtime keeps this pointer.
	static std::string name;
	name = Path::Combine(directory, "emucore-%p.profraw");
	__llvm_profile_set_filename(name.c_str());
}

void emucorex::android::WritePgoProfile()
{
	// Android kills apps without running exit handlers, so nothing is written unless it is written here.
	const int result = __llvm_profile_write_file();
	__android_log_print(result == 0 ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "EmuPgo", "profile written result=%d", result);
}

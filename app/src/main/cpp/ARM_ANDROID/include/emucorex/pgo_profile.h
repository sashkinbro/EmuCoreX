#pragma once

#include <string>

// Only in cores built with EMUCOREX_PGO=generate; see EMUCOREX_PGO in ARM_ANDROID/CMakeLists.txt.
namespace emucorex::android
{
/// Points the profile at <data_root>/pgo/emucore-<pid>.profraw.
void SetPgoProfileDirectory(const std::string& data_root);

/// Writes the counters collected since the process started, over the file written before.
void WritePgoProfile();
}

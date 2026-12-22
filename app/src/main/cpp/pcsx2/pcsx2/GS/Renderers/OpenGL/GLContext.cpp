// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "GS/Renderers/OpenGL/GLContext.h"

#if defined(__ANDROID__)
#include "GS/Renderers/OpenGL/GLContextEGLAndroid.h"
#endif

#include "common/Console.h"
#include "common/Error.h"

#include "glad/gl.h"

#include <cstdlib>
#include <cstring>

static bool ShouldPreferESContext()
{
	const char* value = std::getenv("PREFER_GLES_CONTEXT");
	return (value && std::strcmp(value, "1") == 0);
}

GLContext::GLContext(const WindowInfo& wi)
	: m_wi(wi)
{
}

GLContext::~GLContext() = default;

std::unique_ptr<GLContext> GLContext::Create(const WindowInfo& wi, Error* error)
{
	return Create(wi, std::span<const Version>(GetAllVersionsList().data(), GetAllVersionsList().size()), error);
}

std::unique_ptr<GLContext> GLContext::Create(const WindowInfo& wi, std::span<const Version> versions_to_try, Error* error)
{
	std::array<Version, 16> reordered_versions = {};
	if (wi.type == WindowInfo::Type::Android || ShouldPreferESContext()
#ifdef __ANDROID__
		|| wi.type == WindowInfo::Type::Surfaceless
#endif
	)
	{
		size_t count = 0;
		for (const Version& version : versions_to_try)
		{
			if (version.profile == Profile::ES)
				reordered_versions[count++] = version;
		}
		for (const Version& version : versions_to_try)
		{
			if (version.profile != Profile::ES)
				reordered_versions[count++] = version;
		}

		versions_to_try = std::span<const Version>(reordered_versions.data(), versions_to_try.size());
	}

	std::unique_ptr<GLContext> context;
#if defined(__ANDROID__)
	// The Android host can open GS before its SurfaceView is attached. EGL
	// already supports surfaceless contexts (and pbuffer fallback); select the
	// Android display implementation for that initial state as well.
	if (wi.type == WindowInfo::Type::Android || wi.type == WindowInfo::Type::Surfaceless)
		context = GLContextEGLAndroid::Create(wi, versions_to_try, error);
#endif

	if (!context)
		return nullptr;

	// Bind the resolver to this invocation. A shared context pointer can be replaced
	// or cleared by an adapter probe while a renderer is still loading its functions.
	// GLAD's function tables are global, so callers must still serialize GL loading.
	const auto load_proc = [](void* userdata, const char* name) {
		return reinterpret_cast<GLADapiproc>(static_cast<GLContext*>(userdata)->GetProcAddress(name));
	};
	if (!context->IsGLES())
	{
		if (!gladLoadGLUserPtr(load_proc, context.get()))
		{
			Error::SetStringView(error, "Failed to load GL functions for GLAD");
			return nullptr;
		}
	}
	else
	{
		if (!gladLoadGLES2UserPtr(load_proc, context.get()))
		{
			Error::SetStringView(error, "Failed to load GLES functions for GLAD");
			return nullptr;
		}
	}

	return context;
}

const std::array<GLContext::Version, 16>& GLContext::GetAllVersionsList()
{
	static constexpr std::array<Version, 16> vlist = {{{Profile::Core, 4, 6},
		{Profile::Core, 4, 5},
		{Profile::Core, 4, 4},
		{Profile::Core, 4, 3},
		{Profile::Core, 4, 2},
		{Profile::Core, 4, 1},
		{Profile::Core, 4, 0},
		{Profile::Core, 3, 3},
		{Profile::Core, 3, 2},
		{Profile::Core, 3, 1},
		{Profile::Core, 3, 0},
		{Profile::ES, 3, 2},
		{Profile::ES, 3, 1},
		{Profile::ES, 3, 0},
		{Profile::ES, 2, 0},
		{Profile::NoProfile, 0, 0}}};
	return vlist;
}

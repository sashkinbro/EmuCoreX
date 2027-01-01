// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

//#version 420 // Keep it for editor detection

#ifdef FRAGMENT_SHADER

uniform vec4 params;

in vec4 PSin_p;
in vec2 PSin_t;
in vec4 PSin_c;

layout(binding = 0) uniform sampler2D TextureSampler;

layout(location = 0) out vec4 SV_Target0;

// Brightness and contrast, saturation, contrast's own shift, gamma (GSDevice::ColourConstants()).
vec4 picture_colours(vec4 c, vec4 k)
{
	vec3 grey = vec3(dot(c.rgb, vec3(0.2125, 0.7154, 0.0721)));
	return vec4(pow(clamp(mix(grey, c.rgb, k.y) * k.x + k.z, 0.0, 1.0), vec3(k.w)), c.a);
}

void ps_main()
{
	vec4 c = texture(TextureSampler, PSin_t);
	SV_Target0 = picture_colours(c, params);
}


#endif

// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

//#version 420 // Keep it for editor detection

#ifdef VERTEX_SHADER

layout(location = 0) in vec4 a_pos;
layout(location = 1) in vec2 a_tex;

layout(location = 0) out vec2 v_tex;

void main()
{
	gl_Position = vec4(a_pos.x, -a_pos.y, a_pos.z, a_pos.w);
	v_tex = a_tex;
}

#endif

#ifdef FRAGMENT_SHADER

layout(push_constant) uniform cb0
{
	vec4 params;
};

layout(set = 0, binding = 0) uniform sampler2D samp0;
layout(location = 0) in vec2 v_tex;
layout(location = 0) out vec4 o_col0;

// Brightness and contrast, saturation, contrast's own shift, gamma (GSDevice::ColourConstants()).
vec4 picture_colours(vec4 c, vec4 k)
{
	vec3 grey = vec3(dot(c.rgb, vec3(0.2125, 0.7154, 0.0721)));
	return vec4(pow(clamp(mix(grey, c.rgb, k.y) * k.x + k.z, 0.0, 1.0), vec3(k.w)), c.a);
}

void main()
{
    vec4 c = texture(samp0, v_tex);
    o_col0 = picture_colours(c, params);
}


#endif

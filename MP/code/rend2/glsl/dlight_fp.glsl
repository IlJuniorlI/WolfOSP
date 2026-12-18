uniform sampler2D u_DiffuseMap;

uniform int       u_AlphaTest;

varying vec2      var_Tex1;
varying vec4      var_Color;

#if defined(USE_DLIGHT_SHADOW)
varying vec3      var_LightDir;
varying vec3      var_Normal;
#endif

#if defined(USE_DLIGHT_SHADOW)
uniform sampler2DShadow u_ShadowMap;
uniform vec4      u_DlightShadow;

// WolfOSP: how much of a dynamic light isn't in shadow on a surface with the
// normal N and the light in the direction L (not normalized)
float DlightShadow(vec3 L, vec3 N)
{
	// off the surface by what the lookups reach, so it doesn't shadow itself
	vec3 a = abs(L);
	vec3 dir = N * (3.0 * u_DlightShadow.z * max(a.x, max(a.y, a.z)) + 0.25) - L;

	// the side of the light's cube, in the order R_RenderDlightShadow draws them
	float side = 0.0;
	a = abs(dir);

	if (a.y > a.x && a.y > a.z)
	{
		dir = dir.yzx;
		side = 2.0;
	}
	else if (a.z > a.x)
	{
		dir = dir.zxy;
		side = 4.0;
	}

	if (dir.x < 0.0)
		side += 1.0;
	else
		dir.y = -dir.y;

	float z = abs(dir.x);
	vec2 st = dir.yz / z;
	float depth = u_DlightShadow.x + u_DlightShadow.y / z;

	// four lookups, turned a bit against the texels, for soft edges, and none
	// past the last texel, where the next side begins
	vec2 edge = vec2(1.0 - 0.5 * u_DlightShadow.z);
	vec4 ofs = vec4(0.5, 1.5, -0.5, -1.5) * u_DlightShadow.z;
	vec2 scale = vec2(0.5 / MAX_DLIGHT_SHADOWS, 0.5 / 6.0);
	vec2 base = vec2((u_DlightShadow.w + 0.5) / MAX_DLIGHT_SHADOWS, (side + 0.5) / 6.0);

	return 0.25 * (shadow2D(u_ShadowMap, vec3(clamp(st + ofs.xy, -edge, edge) * scale + base, depth))
	             + shadow2D(u_ShadowMap, vec3(clamp(st + ofs.yz, -edge, edge) * scale + base, depth))
	             + shadow2D(u_ShadowMap, vec3(clamp(st + ofs.zw, -edge, edge) * scale + base, depth))
	             + shadow2D(u_ShadowMap, vec3(clamp(st + ofs.wx, -edge, edge) * scale + base, depth)));
}
#endif


void main()
{
	vec4 color = texture2D(u_DiffuseMap, var_Tex1);

	float alpha = color.a * var_Color.a;
	if (u_AlphaTest == 1)
	{
		if (alpha == 0.0)
			discard;
	}
	else if (u_AlphaTest == 2)
	{
		if (alpha >= 0.5)
			discard;
	}
	else if (u_AlphaTest == 3)
	{
		if (alpha < 0.5)
			discard;
	}
	
	gl_FragColor.rgb = color.rgb * var_Color.rgb;

#if defined(USE_DLIGHT_SHADOW)
	if (u_DlightShadow.z > 0.0)
		gl_FragColor.rgb *= DlightShadow(var_LightDir, normalize(var_Normal));
#endif

	gl_FragColor.a = alpha;
}

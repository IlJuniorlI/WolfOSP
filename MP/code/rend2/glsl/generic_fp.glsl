uniform sampler2D u_DiffuseMap;

uniform int       u_AlphaTest;

#if defined(USE_HDR_LIGHT)
uniform int       u_CutLight;
#endif

varying vec2      var_DiffuseTex;

varying vec4      var_Color;


void main()
{
	vec4 color  = texture2D(u_DiffuseMap, var_DiffuseTex);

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

#if defined(USE_HDR_LIGHT)
	if (u_CutLight == 1)
		gl_FragColor.rgb /= max(max(gl_FragColor.r, gl_FragColor.g), max(gl_FragColor.b, 1.0));
#endif

	gl_FragColor.a = alpha;
}

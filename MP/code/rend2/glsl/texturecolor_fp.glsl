uniform sampler2D u_DiffuseMap;
uniform vec4      u_Color;

varying vec2      var_Tex1;


void main()
{
#if defined(USE_GAMMA)
	// (u_Color is 1 / r_gamma, and 1 for alpha)
	gl_FragColor = pow(clamp(texture2D(u_DiffuseMap, var_Tex1), 0.0, 1.0), u_Color);

	// the dither of tonemap_fp.glsl, which would be much too strong before pow
	gl_FragColor.rgb += vec3(1.0/510.0 * mod(gl_FragCoord.x + gl_FragCoord.y, 2.0) - 1.0/1020.0);
#else
	gl_FragColor = texture2D(u_DiffuseMap, var_Tex1) * u_Color;
#endif
}

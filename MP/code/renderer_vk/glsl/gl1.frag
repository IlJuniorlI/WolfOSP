// gl1.frag -- OpenGL 1.x's fixed-function fragment work, as the opengl1
// renderer uses it: two texture units with GL_MODULATE, GL_REPLACE, GL_DECAL
// or GL_ADD, the alpha test and fog (GL_LINEAR, GL_EXP, GL_EXP2).
// Compile with compile.sh; the SPIR-V goes into ../vk_spirv.c.

#version 450

layout( set = 0, binding = 0 ) uniform Uniforms {
	mat4	mvp;
	mat4	modelView;
	vec4	clipPlane;
	vec4	fogColor;
	vec4	fogParams;		// density, start, end, 1 / ( end - start )
} u;

layout( set = 1, binding = 0 ) uniform sampler2D tex0;
layout( set = 2, binding = 0 ) uniform sampler2D tex1;

layout( push_constant ) uniform Push {
	vec4	color;
	uint	flags;
	float	alphaRef;
} p;

layout( location = 0 ) in vec4 vColor;
layout( location = 1 ) in vec2 vTc0;
layout( location = 2 ) in vec2 vTc1;
layout( location = 3 ) in float vFogDist;

layout( location = 0 ) out vec4 outColor;

// hasAlpha: the texture's internal format has alpha; GL_REPLACE keeps the
// fragment's alpha otherwise (the others get 1 from the image view)
vec4 TexEnv( uint env, vec4 prev, vec4 t, bool hasAlpha )
{
	vec4 c;

	if ( env == 0u ) {			// GL_MODULATE
		c = prev * t;
	} else if ( env == 1u ) {	// GL_REPLACE
		c = vec4( t.rgb, hasAlpha ? t.a : prev.a );
	} else if ( env == 2u ) {	// GL_DECAL
		c = vec4( mix( prev.rgb, t.rgb, t.a ), prev.a );
	} else {					// GL_ADD
		c = vec4( prev.rgb + t.rgb, prev.a * t.a );
	}
	return clamp( c, 0.0, 1.0 );
}

void main()
{
	vec4 c = vColor;

	if ( ( p.flags & 0x0002u ) != 0u ) {
		c = TexEnv( ( p.flags >> 4 ) & 3u, c, texture( tex0, vTc0 ), ( p.flags & 0x10000u ) == 0u );
	}
	if ( ( p.flags & 0x0004u ) != 0u ) {
		c = TexEnv( ( p.flags >> 6 ) & 3u, c, texture( tex1, vTc1 ), ( p.flags & 0x20000u ) == 0u );
	}

	// GL_NEVER + n - 1; 0 is off
	uint alphaFunc = ( p.flags >> 8 ) & 7u;
	if ( alphaFunc != 0u ) {
		bool pass;

		switch ( alphaFunc ) {
		case 1u:	pass = false; break;
		case 2u:	pass = c.a < p.alphaRef; break;
		case 3u:	pass = c.a == p.alphaRef; break;
		case 4u:	pass = c.a <= p.alphaRef; break;
		case 5u:	pass = c.a > p.alphaRef; break;
		case 6u:	pass = c.a != p.alphaRef; break;
		default:	pass = c.a >= p.alphaRef; break;
		}
		if ( !pass ) {
			discard;
		}
	}

	if ( ( p.flags & 0x1000u ) != 0u ) {
		uint mode = ( p.flags >> 13 ) & 3u;
		float f;

		if ( mode == 0u ) {
			f = ( u.fogParams.z - vFogDist ) * u.fogParams.w;
		} else if ( mode == 1u ) {
			f = exp( -u.fogParams.x * vFogDist );
		} else {
			float d = u.fogParams.x * vFogDist;
			f = exp( -d * d );
		}
		c.rgb = mix( u.fogColor.rgb, c.rgb, clamp( f, 0.0, 1.0 ) );
	}

	outColor = c;
}

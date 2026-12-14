// gl1.vert -- OpenGL 1.x's fixed-function vertex work, as the opengl1
// renderer uses it: transform, user clip plane 0, colour or colour array,
// two texture coordinates, and the eye distance for fog.
// Compile with compile.sh; the SPIR-V goes into ../vk_spirv.c.

#version 450

layout( location = 0 ) in vec3 inPos;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec2 inTc0;
layout( location = 3 ) in vec2 inTc1;

layout( set = 0, binding = 0 ) uniform Uniforms {
	mat4	mvp;
	mat4	modelView;
	vec4	clipPlane;		// eye space
	vec4	fogColor;
	vec4	fogParams;		// density, start, end, 1 / ( end - start )
} u;

layout( push_constant ) uniform Push {
	vec4	color;
	uint	flags;
	float	alphaRef;
} p;

layout( location = 0 ) out vec4 vColor;
layout( location = 1 ) out vec2 vTc0;
layout( location = 2 ) out vec2 vTc1;
layout( location = 3 ) out float vFogDist;

out gl_PerVertex {
	vec4	gl_Position;
	float	gl_PointSize;
	float	gl_ClipDistance[1];
};

// passes with GL_EQUAL depth draw the same triangles again
invariant gl_Position;

void main()
{
	vec4 pos = vec4( inPos, 1.0 );
	vec4 eye = u.modelView * pos;

	gl_Position = u.mvp * pos;
	// OpenGL's depth runs from -w to w, Vulkan's from 0 to w
	gl_Position.z = ( gl_Position.z + gl_Position.w ) * 0.5;
	gl_PointSize = 1.0;
	gl_ClipDistance[0] = ( p.flags & 0x0800u ) != 0u ? dot( eye, u.clipPlane ) : 1.0;

	vColor = ( p.flags & 0x0001u ) != 0u ? inColor : p.color;
	vTc0 = inTc0;
	vTc1 = inTc1;
	// GL_EYE_PLANE_ABSOLUTE_NV, OpenGL's usual fog distance
	vFogDist = abs( eye.z );
}

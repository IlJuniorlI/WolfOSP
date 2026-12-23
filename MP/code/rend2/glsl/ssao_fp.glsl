// WolfOSP: corner shading (r_ssao), rewritten. Four programs come from this file:
//
// - the shading itself (no define), at a lower resolution (a texel for each
//   SSAO_SCALE x SSAO_SCALE pixels): AO in r, the depth in g (znear / linear
//   depth), and how that changes from one texel of this image to the next on
//   the pixel's own surface in b (x) and a (y).
// - USE_SSAO_BLUR: one direction of a blur that keeps to the surface;
// - USE_SSAO_KEEP: the shading brought to full resolution by depth and mixed with
//   that of the last frames, followed to where it was then: how much is taken
//   away (1 - AO, as half floats are finest near 0) in r, the depth in g;
// - USE_SSAO_APPLY: multiplies it into the picture.
//
// The way of shading is Scalable Ambient Obscurance (Morgan McGuire, Michael
// Mara, David Luebke, HPG 2012): points around the pixel within a set distance
// in the world, on a spiral, each occluding as far as it rises above the
// pixel's surface. The surface's direction comes from the depth of its neighbours,
// on each axis from the side that continues the pixel's own surface (Yuwen Wu,
// Accurate Normal Reconstruction from Depth Buffer, 2021). The spiral turns from
// pixel to pixel in a 4x4 pattern, which the blur takes out again. Keeping the
// shading of the last frames, found again by the camera's movement and checked by
// depth, is High-Quality Screen-Space Ambient Occlusion using Temporal Coherence
// (Oliver Mattausch, Daniel Scherzer, Michael Wimmer, 2010). The code is
// WolfOSP's own.

#if defined(USE_SSAO_BLUR)

uniform sampler2D u_ScreenImageMap;

uniform vec2   u_InvTexRes;   // the size of a texel of the shading
uniform vec4   u_SsaoRect;    // the view in this image: first and last texel
uniform vec4   u_SsaoParams;  // direction (x, y) in texels, depth tolerance

// a blur over 5 texels whose weights add up to the same for each place in the
// 4x4 pattern: 0.5 + 0.5 at both ends, 1 for the three between
float Weight(float k)
{
	return abs(k) < 1.5 ? 1.0 : 0.5;
}

void main()
{
	vec2 p = floor(gl_FragCoord.xy);
	vec4 center = texture2D(u_ScreenImageMap, (p + 0.5) * u_InvTexRes);
	vec2 dir = u_SsaoParams.xy;
	float slope = dot(center.ba, dir);
	float tolerance = u_SsaoParams.z * center.g;
	float sum = center.r;
	float total = 1.0;
	float k;

	for (k = -2.0; k < 2.5; k += 1.0)
	{
		vec2 q;
		vec4 tap;
		float w;

		if (k == 0.0)
			continue;

		q = clamp(p + dir * k, u_SsaoRect.xy, u_SsaoRect.zw);
		tap = texture2D(u_ScreenImageMap, (q + 0.5) * u_InvTexRes);

		// on the same surface: where the centre's surface goes on
		w = Weight(k) * max(0.0, 1.0 - abs(tap.g - (center.g + slope * dot(q - p, dir))) / tolerance);
		sum += tap.r * w;
		total += w;
	}

	gl_FragColor = vec4(sum / total, center.gba);
}

#elif defined(USE_SSAO_KEEP)

uniform sampler2D u_ScreenImageMap;  // the shading, at the lower resolution
uniform sampler2D u_ScreenDepthMap;  // the depth, at full resolution
uniform sampler2D u_SsaoKeptMap;     // this program's picture of the last frame

uniform vec4   u_ViewInfo;    // znear / zfar, share of the new shading (1: nothing was kept)
uniform vec2   u_InvTexRes;   // the size of a texel of the shading
uniform vec4   u_SsaoView;    // view x / z and y / z at window position p: p * xy + zw
uniform vec4   u_SsaoRect;    // the view in the shading: first and last texel
uniform vec4   u_SsaoParams;  // depth tolerance, SSAO_SCALE, the size of a pixel
uniform vec4   u_SsaoKeptView;  // u_SsaoView of the last frame
uniform vec4   u_SsaoKeptRect;  // the view: first and last pixel
uniform mat4   u_SsaoKeptMatrix;  // from this view to the last frame's

float Depth(vec2 p)
{
#if __VERSION__ >= 130
	return texelFetch(u_ScreenDepthMap, ivec2(p), 0).r;
#else
	return texture2D(u_ScreenDepthMap, (p + 0.5) * u_SsaoParams.zw).r;
#endif
}

// the shading of the last frame and its depth at a pixel
vec2 Kept(vec2 p)
{
#if __VERSION__ >= 130
	return texelFetch(u_SsaoKeptMap, ivec2(p), 0).rg;
#else
	return texture2D(u_SsaoKeptMap, (p + 0.5) * u_SsaoParams.zw).rg;
#endif
}

void main()
{
	vec2 p = floor(gl_FragCoord.xy);
	float d = Depth(p);
	float iz = mix(1.0, u_ViewInfo.x, d);

	// the sky
	if (d >= 1.0)
	{
		gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);
		return;
	}

	// where this pixel is in the shading: texel q was worked out for pixel q * SSAO_SCALE
	vec2 h = p / u_SsaoParams.y;
	vec2 base = floor(h);
	vec2 f = h - base;
	float sum = 0.0, total = 0.0, best = 1e9, nearest = 1.0;
	int i;

	for (i = 0; i < 4; i++)
	{
		vec2 o = vec2(float(i - 2 * (i / 2)), float(i / 2));
		vec2 q = clamp(base + o, u_SsaoRect.xy, u_SsaoRect.zw);
		vec4 tap = texture2D(u_ScreenImageMap, (q + 0.5) * u_InvTexRes);
		// how far this pixel is from the tap's surface
		float e = abs(iz - (tap.g + dot(tap.ba, h - q))) / iz;
		vec2 b = mix(vec2(1.0) - f, f, o);
		float w = b.x * b.y * max(0.0, 1.0 - e / u_SsaoParams.x);

		if (e < best)
		{
			best = e;
			nearest = tap.r;
		}

		sum += tap.r * w;
		total += w;
	}

	// none on this pixel's surface (something thin, or an edge): the nearest
	float shade = 1.0 - (total > 0.001 ? sum / total : nearest);

	// where this place was in the last frame. The shading there, if the same
	// surface was seen, changes over to the new one bit by bit
	if (u_ViewInfo.y < 1.0)
	{
		vec4 was = u_SsaoKeptMatrix * vec4((p + 0.5) * u_SsaoView.xy + u_SsaoView.zw, 1.0, iz);

		if (was.z > 0.0)
		{
			vec2 k = (was.xy / was.z - u_SsaoKeptView.zw) / u_SsaoKeptView.xy - 0.5;
			float wasIz = iz / was.z;
			// the card's own mix of the four pixels around it
			vec2 mixed = texture2D(u_SsaoKeptMap, (k + 0.5) * u_SsaoParams.zw).rg;

			sum = mixed.r;
			total = 1.0;

			// at an edge, by depth or of the view: only those on the same surface
			if (abs(mixed.g - wasIz) > 0.25 * wasIz * u_SsaoParams.x || k != clamp(k, u_SsaoKeptRect.xy, u_SsaoKeptRect.zw))
			{
				base = floor(k);
				f = k - base;
				sum = 0.0;
				total = 0.0;

				for (i = 0; i < 4; i++)
				{
					vec2 o = vec2(float(i - 2 * (i / 2)), float(i / 2));
					vec2 q = base + o;
					vec2 b = mix(vec2(1.0) - f, f, o);
					vec2 tap;
					float w;

					// not on the screen then
					if (q != clamp(q, u_SsaoKeptRect.xy, u_SsaoKeptRect.zw))
						continue;

					tap = Kept(q);
					w = b.x * b.y * max(0.0, 1.0 - abs(tap.g - wasIz) / (wasIz * u_SsaoParams.x));
					sum += tap.r * w;
					total += w;
				}
			}

			if (total > 0.01)
				shade = mix(sum / total, shade, u_ViewInfo.y);
		}
	}

	gl_FragColor = vec4(shade, iz, 0.0, 1.0);
}

#elif defined(USE_SSAO_APPLY)

uniform sampler2D u_ScreenImageMap;  // the shading at full resolution
uniform vec2      u_InvTexRes;       // the size of its pixels

void main()
{
	float shade = texture2D(u_ScreenImageMap, gl_FragCoord.xy * u_InvTexRes).r;

	// most of the picture isn't shaded: no need to write it again
	if (shade < 0.004)
		discard;

	gl_FragColor = vec4(vec3(1.0 - shade), 1.0);
}

#else

uniform sampler2D u_ScreenDepthMap;

uniform vec4   u_ViewInfo;    // zfar / znear, zfar, znear / zfar, SSAO_SCALE
uniform vec2   u_InvTexRes;   // the size of a pixel of the depth map
uniform vec4   u_SsaoView;    // view x / z and y / z at window position p: p * xy + zw
uniform vec4   u_SsaoRect;    // the view in the depth map: first and last pixel
uniform vec4   u_SsaoParams;  // radius in the world, strength, largest radius in pixels, rise taken as flat
uniform vec4   u_FogDepth;    // the world's fog: start, end, density, 1 linear / 2 exponential / 0 none

#define NUM_SAMPLES 8

float Depth(vec2 p)
{
	p = clamp(p, u_SsaoRect.xy, u_SsaoRect.zw);
#if __VERSION__ >= 130
	return texelFetch(u_ScreenDepthMap, ivec2(p), 0).r;
#else
	return texture2D(u_ScreenDepthMap, (p + 0.5) * u_InvTexRes).r;
#endif
}

float LinearDepth(float d)
{
	return u_ViewInfo.y / mix(u_ViewInfo.x, 1.0, d);
}

vec3 ViewPos(vec2 p, float d)
{
	return vec3((p + 0.5) * u_SsaoView.xy + u_SsaoView.zw, 1.0) * LinearDepth(d);
}

// 0, 2, 3, 1 for (0, 0), (1, 0), (0, 1), (1, 1)
float Bayer2(vec2 a)
{
	return 2.0 * a.x + 3.0 * a.y - 4.0 * a.x * a.y;
}

// of the two neighbours on an axis, the one on the centre's surface: its
// depth is where the next one out points (depth is linear on a flat surface).
// At the edge of the view the neighbours on the outer side aren't there
float Side(float c, float a1, float a2, float b1, float b2, float pos, float first, float last)
{
	if (pos - 2.0 < first)
		return 1.0;
	if (pos + 2.0 > last)
		return -1.0;
	return abs(2.0 * a1 - a2 - c) <= abs(2.0 * b1 - b2 - c) ? -1.0 : 1.0;
}

void main()
{
	vec2 q = floor(gl_FragCoord.xy);
	// the first texel of a view that doesn't start at a multiple of SSAO_SCALE
	// takes the view's first pixel
	vec2 p = max(q * u_ViewInfo.w, u_SsaoRect.xy);
	float d = Depth(p);
	float iz0 = mix(1.0, u_ViewInfo.z, d);

	if (d >= 1.0)
	{
		gl_FragColor = vec4(1.0, iz0, 0.0, 0.0);
		return;
	}

	float l1 = Depth(p - vec2(1.0, 0.0)), l2 = Depth(p - vec2(2.0, 0.0));
	float r1 = Depth(p + vec2(1.0, 0.0)), r2 = Depth(p + vec2(2.0, 0.0));
	float b1 = Depth(p - vec2(0.0, 1.0)), b2 = Depth(p - vec2(0.0, 2.0));
	float t1 = Depth(p + vec2(0.0, 1.0)), t2 = Depth(p + vec2(0.0, 2.0));
	float sx = Side(d, l1, l2, r1, r2, p.x, u_SsaoRect.x, u_SsaoRect.z);
	float sy = Side(d, b1, b2, t1, t2, p.y, u_SsaoRect.y, u_SsaoRect.w);
	float nx = sx < 0.0 ? l1 : r1;
	float ny = sy < 0.0 ? b1 : t1;
	// the depth's change per pixel to the right and up
	float dx = sx * (nx - d);
	float dy = sy * (ny - d);

	vec3 pos = ViewPos(p, d);
	// towards the viewer, whichever sides were taken
	vec3 n = normalize(cross(ViewPos(p + vec2(0.0, sy), ny) - pos, ViewPos(p + vec2(sx, 0.0), nx) - pos) * (sx * sy));
	// the change of depth per texel of this image, in znear / linear depth
	vec2 slope = vec2(dx, dy) * (u_ViewInfo.w * (u_ViewInfo.z - 1.0));
	// the depth at pixel q * SSAO_SCALE, where the blur and the keeping take this
	// texel to be (p is further on in the first texel of a view that doesn't
	// start at a multiple of SSAO_SCALE). At the edge the slope can come from
	// another surface beside this one: no less than half, for the blur, whose
	// tolerance goes with the depth
	float iz = max(iz0 - dot(slope, (p - q * u_ViewInfo.w) / u_ViewInfo.w), 0.5 * iz0);

	float radius = u_SsaoParams.x;
	float pixels = radius / (pos.z * u_SsaoView.x);
	// too small for this image far away: fades out, rather than flicker
	float fade = smoothstep(2.0, 4.0, pixels / u_ViewInfo.w);

	// the world's fog covers the shading as it covers the walls
	if (u_FogDepth.w == 1.0)
		fade *= clamp((u_FogDepth.y - pos.z) / max(u_FogDepth.y - u_FogDepth.x, 1.0), 0.0, 1.0);
	else if (u_FogDepth.w == 2.0)
		fade *= exp(-u_FogDepth.z * pos.z);

	if (fade <= 0.0)
	{
		gl_FragColor = vec4(1.0, iz, slope);
		return;
	}

	pixels = min(pixels, u_SsaoParams.z);

	vec2 cell = mod(q, 4.0);
	vec2 lo = mod(cell, 2.0), hi = floor(cell * 0.5);
	float turn = (4.0 * Bayer2(lo) + Bayer2(hi) + 0.5) * (2.0 * M_PI / 16.0);
	float jitter = (4.0 * Bayer2(hi) + Bayer2(lo) + 0.5) / 16.0;
	float invR2 = 1.0 / (radius * radius);
	float occlusion = 0.0, seen = 0.0;
	vec2 dir = vec2(cos(turn), sin(turn));
	// each point turned on from the one before by the golden angle (137.5 degrees)
	const mat2 golden = mat2(-0.73736888, 0.67549029, -0.67549029, -0.73736888);
	int i;

	for (i = 0; i < NUM_SAMPLES; i++, dir = golden * dir)
	{
		float t = (float(i) + jitter) / float(NUM_SAMPLES);
		vec2 s = floor(p + dir * (pixels * t) + 0.5);
		float ds;
		vec3 v;
		float vv;

		// off the view nothing is known: the points on it decide
		if (s != clamp(s, u_SsaoRect.xy, u_SsaoRect.zw))
			continue;

		ds = Depth(s);
		seen += 1.0;

		// the sky is open
		if (ds >= 1.0)
			continue;

		v = ViewPos(s, ds) - pos;
		vv = dot(v, v);
		occlusion += max(0.0, dot(v, n) * inversesqrt(vv + 0.01) - u_SsaoParams.w) * max(0.0, 1.0 - vv * invR2);
	}

	occlusion *= u_SsaoParams.y / (max(seen, 1.0) * (1.0 - u_SsaoParams.w));

	gl_FragColor = vec4(1.0 - clamp(occlusion, 0.0, 1.0) * fade, iz, slope);
}

#endif

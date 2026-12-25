/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.
Copyright (C) 2005 Stuart Dalton (badcdev@gmail.com)

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#include "snd_local.h"
#include "snd_codec.h"
#include "client.h"

#ifdef USE_OPENAL

#include "qal.h"

// Console variables specific to OpenAL
cvar_t *s_alPrecache;
cvar_t *s_alGain;
cvar_t *s_alSources;
cvar_t *s_alDopplerFactor;
cvar_t *s_alDopplerSpeed;
cvar_t *s_alDriver;
cvar_t *s_alDevice;
cvar_t *s_alInputDevice;
cvar_t *s_alAvailableDevices;
cvar_t *s_alAvailableInputDevices;
static cvar_t *s_alHrtf;
static cvar_t *s_alStereo;

static ALint alResampler = -1;	// what S_AL_SrcInit gives the sound effects' sources
static ALCint alOutputModeAsked;	// 0 if the device can't be asked (no ALC_SOFT_output_mode)

static qboolean enumeration_ext = qfalse;
static qboolean enumeration_all_ext = qfalse;
#ifdef USE_VOIP
static qboolean capture_ext = qfalse;
#endif

/*
=================
S_AL_Format
=================
*/
static
ALuint S_AL_Format(int width, int channels)
{
	ALuint format = AL_FORMAT_MONO16;

	// Work out format
	if(width == 1)
	{
		if(channels == 1)
			format = AL_FORMAT_MONO8;
		else if(channels == 2)
			format = AL_FORMAT_STEREO8;
	}
	else if(width == 2)
	{
		if(channels == 1)
			format = AL_FORMAT_MONO16;
		else if(channels == 2)
			format = AL_FORMAT_STEREO16;
	}

	return format;
}

/*
=================
S_AL_ErrorMsg
=================
*/
static const char *S_AL_ErrorMsg(ALenum error)
{
	switch(error)
	{
		case AL_NO_ERROR:
			return "No error";
		case AL_INVALID_NAME:
			return "Invalid name";
		case AL_INVALID_ENUM:
			return "Invalid enumerator";
		case AL_INVALID_VALUE:
			return "Invalid value";
		case AL_INVALID_OPERATION:
			return "Invalid operation";
		case AL_OUT_OF_MEMORY:
			return "Out of memory";
		default:
			return "Unknown error";
	}
}

/*
=================
S_AL_ClearError
=================
*/
static void S_AL_ClearError( qboolean quiet )
{
	int error = qalGetError();

	if( quiet )
		return;
	if(error != AL_NO_ERROR)
	{
		Com_DPrintf(S_COLOR_YELLOW "WARNING: unhandled AL error: %s\n",
			S_AL_ErrorMsg(error));
	}
}


//===========================================================================


typedef struct alSfx_s
{
	char			filename[MAX_QPATH];
	ALuint		buffer;					// OpenAL buffer
	snd_info_t	info;					// information for this sound like rate, sample count..

	qboolean	isDefault;				// Couldn't be loaded - use default FX
	qboolean	isDefaultChecked;		// Sound has been check if it isDefault
	qboolean	inMemory;				// Sound is stored in memory
	qboolean	isLocked;				// Sound is locked (can not be unloaded)
	int				lastUsedTime;		// Time last used
	int				pak;				// WolfOSP: the pk3 it was loaded from (S_CodecPak)
} alSfx_t;

static qboolean alBuffersInitialised = qfalse;

// Sound effect storage, data structures
#define MAX_SFX 4096
static alSfx_t knownSfx[MAX_SFX];
static sfxHandle_t numSfx = 0;

static sfxHandle_t default_sfx;

/*
=================
S_AL_BufferFindFree

Find a free handle
WolfOSP: -1 when all are taken, which a demo's or server's made-up names can do
=================
*/
static sfxHandle_t S_AL_BufferFindFree( void )
{
	int i;

	for(i = 0; i < MAX_SFX; i++)
	{
		// Got one
		if(knownSfx[i].filename[0] == '\0')
		{
			if(i >= numSfx)
				numSfx = i + 1;
			return i;
		}
	}

	return -1;
}

/*
=================
S_AL_BufferFind

Find a sound effect if loaded, set up a handle otherwise
=================
*/
static sfxHandle_t S_AL_BufferFind(const char *filename)
{
	// Look it up in the table
	sfxHandle_t sfx = -1;
	int i;

	if ( !filename ) {
		//Com_Error( ERR_FATAL, "Sound name is NULL" );
		filename = "*default*";
	}

	if ( !filename[0] ) {
		//Com_Printf( S_COLOR_YELLOW "WARNING: Sound name is empty\n" );
		filename = "*default*";
	}

	if ( strlen( filename ) >= MAX_QPATH ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: Sound name is too long: %s\n", filename );
		return 0;
	}

	for(i = 0; i < numSfx; i++)
	{
		if(!Q_stricmp(knownSfx[i].filename, filename))
		{
			sfx = i;
			break;
		}
	}

	// Not found in table?
	if(sfx == -1)
	{
		alSfx_t *ptr;

		sfx = S_AL_BufferFindFree();
		if(sfx == -1)
		{
			S_SayNoPlace(filename);
			return default_sfx;
		}

		// Clear and copy the filename over
		ptr = &knownSfx[sfx];
		memset(ptr, 0, sizeof(*ptr));
		strcpy(ptr->filename, filename);
	}

	// Return the handle
	return sfx;
}

/*
=================
S_AL_BufferUseDefault
=================
*/
static void S_AL_BufferUseDefault(sfxHandle_t sfx)
{
	if(sfx == default_sfx)
		Com_Error(ERR_FATAL, "Can't load default sound effect %s", knownSfx[sfx].filename);

//	Com_Printf( S_COLOR_YELLOW "WARNING: Using default sound for %s\n", knownSfx[sfx].filename);
	knownSfx[sfx].isDefault = qtrue;
	knownSfx[sfx].buffer = knownSfx[default_sfx].buffer;
}

/*
=================
S_AL_BufferUnload
=================
*/
static void S_AL_BufferUnload(sfxHandle_t sfx)
{
	if(knownSfx[sfx].filename[0] == '\0')
		return;

	if(!knownSfx[sfx].inMemory)
		return;

	// Delete it 
	S_AL_ClearError( qfalse );
	qalDeleteBuffers(1, &knownSfx[sfx].buffer);
	if(qalGetError() != AL_NO_ERROR)
		Com_Printf( S_COLOR_YELLOW "ERROR: Can't delete sound buffer for %s\n",
				knownSfx[sfx].filename);

	knownSfx[sfx].inMemory = qfalse;
}

static qboolean S_AL_SrcUsesSfx(sfxHandle_t sfx);

/*
=================
S_AL_BufferEvict
=================
*/
static qboolean S_AL_BufferEvict( void )
{
	int	i, oldestBuffer = -1;
	int	oldestTime = Sys_Milliseconds( );

	for( i = 0; i < numSfx; i++ )
	{
		if( !knownSfx[ i ].filename[ 0 ] )
			continue;

		if( !knownSfx[ i ].inMemory )
			continue;

		// WolfOSP: OpenAL doesn't delete the buffer of a sound that plays
		if( knownSfx[ i ].lastUsedTime < oldestTime && !S_AL_SrcUsesSfx( i ) )
		{
			oldestTime = knownSfx[ i ].lastUsedTime;
			oldestBuffer = i;
		}
	}

	if( oldestBuffer >= 0 )
	{
		S_AL_BufferUnload( oldestBuffer );
		return qtrue;
	}
	else
		return qfalse;
}

/*
=================
S_AL_GenBuffers
=================
*/
static qboolean S_AL_GenBuffers(ALsizei numBuffers, ALuint *buffers, const char *name)
{
	ALenum error;

	S_AL_ClearError( qfalse );
	qalGenBuffers( numBuffers, buffers );
	error = qalGetError();

	// If we ran out of buffers, start evicting the least recently used sounds
	while( error == AL_INVALID_VALUE )
	{
		if( !S_AL_BufferEvict( ) )
		{
			Com_Printf( S_COLOR_YELLOW "ERROR: Out of audio buffers\n");
			return qfalse;
		}

		// Try again
		S_AL_ClearError( qfalse );
		qalGenBuffers( numBuffers, buffers );
		error = qalGetError();
	}

	if( error != AL_NO_ERROR )
	{
		Com_Printf( S_COLOR_YELLOW "ERROR: Can't create a sound buffer for %s - %s\n",
				    name, S_AL_ErrorMsg(error));
		return qfalse;
	}

	return qtrue;
}

/*
=================
S_AL_BufferData

WolfOSP: Fill a sound's buffer, gives OpenAL's error. When memory runs out
OpenAL Soft 1.24 leaves the buffer empty and reports nothing.
=================
*/
static ALenum S_AL_BufferData(ALuint buffer, ALuint format, const void *data, int size, int rate)
{
	ALenum error;
	ALint stored = 0;

	qalBufferData(buffer, format, data, size, rate);
	error = qalGetError();

	if(error == AL_NO_ERROR && size > 0)
	{
		qalGetBufferi(buffer, AL_SIZE, &stored);
		if(!stored)
			error = AL_OUT_OF_MEMORY;
	}

	return error;
}

/*
=================
S_AL_BufferLoad
=================
*/
static void S_AL_BufferLoad(sfxHandle_t sfx, qboolean cache)
{
	ALenum error;
	ALuint format;

	void *data;
	snd_info_t info;
	alSfx_t *curSfx = &knownSfx[sfx];

	// Nothing?
	if(curSfx->filename[0] == '\0')
		return;

	// Player SFX
	if(curSfx->filename[0] == '*')
		return;

	// Already done?
	if((curSfx->inMemory) || (curSfx->isDefault) || (!cache && curSfx->isDefaultChecked))
		return;

	curSfx->pak = S_CodecPak(curSfx->filename);

	// Try to load
	data = S_CodecLoad(curSfx->filename, &info);
	if(!data)
	{
		S_AL_BufferUseDefault(sfx);
		return;
	}

	curSfx->isDefaultChecked = qtrue;

	if (!cache)
	{
		// Don't create AL cache
		Hunk_FreeTempMemory(data);
		return;
	}

	format = S_AL_Format(info.width, info.channels);

	// Create a buffer
	if (!S_AL_GenBuffers(1, &curSfx->buffer, curSfx->filename))
	{
		S_AL_BufferUseDefault(sfx);
		Hunk_FreeTempMemory(data);
		return;
	}

	// Fill the buffer
	if( info.size == 0 )
	{
		// We have no data to buffer, so buffer silence
		byte dummyData[ 2 ] = { 0 };

		error = S_AL_BufferData(curSfx->buffer, AL_FORMAT_MONO16, (void *)dummyData, 2, 22050);
	}
	else
		error = S_AL_BufferData(curSfx->buffer, format, data, info.size, info.rate);

	// If we ran out of memory, start evicting the least recently used sounds
	while(error == AL_OUT_OF_MEMORY)
	{
		if( !S_AL_BufferEvict( ) )
		{
			qalDeleteBuffers(1, &curSfx->buffer);
			S_AL_BufferUseDefault(sfx);
			Hunk_FreeTempMemory(data);
			Com_Printf( S_COLOR_YELLOW "ERROR: Out of memory loading %s\n", curSfx->filename);
			return;
		}

		// Try load it again
		error = S_AL_BufferData(curSfx->buffer, format, data, info.size, info.rate);
	}

	// Some other error condition
	if(error != AL_NO_ERROR)
	{
		qalDeleteBuffers(1, &curSfx->buffer);
		S_AL_BufferUseDefault(sfx);
		Hunk_FreeTempMemory(data);
		Com_Printf( S_COLOR_YELLOW "ERROR: Can't fill sound buffer for %s - %s\n",
				curSfx->filename, S_AL_ErrorMsg(error));
		return;
	}

	curSfx->info = info;
	
	// Free the memory
	Hunk_FreeTempMemory(data);

	// Woo!
	curSfx->inMemory = qtrue;
}

/*
=================
S_AL_BufferUse
=================
*/
static
void S_AL_BufferUse(sfxHandle_t sfx)
{
	if(knownSfx[sfx].filename[0] == '\0')
		return;

	if((!knownSfx[sfx].inMemory) && (!knownSfx[sfx].isDefault))
		S_AL_BufferLoad(sfx, qtrue);
	knownSfx[sfx].lastUsedTime = Sys_Milliseconds();
}

/*
=================
S_AL_BufferInit
=================
*/
static
qboolean S_AL_BufferInit( void )
{
	if(alBuffersInitialised)
		return qtrue;

	// Clear the hash table, and SFX table
	memset(knownSfx, 0, sizeof(knownSfx));
	numSfx = 0;

	// Load the default sound, and lock it
	default_sfx = S_AL_BufferFind( "***DEFAULT***" );
	S_AL_BufferUse(default_sfx);
	knownSfx[default_sfx].isLocked = qtrue;

	// All done
	alBuffersInitialised = qtrue;
	return qtrue;
}

/*
=================
S_AL_BufferShutdown
=================
*/
static
void S_AL_BufferShutdown( void )
{
	int i;

	if(!alBuffersInitialised)
		return;

	// Unlock the default sound effect
	knownSfx[default_sfx].isLocked = qfalse;

	// Free all used effects
	for(i = 0; i < numSfx; i++)
		S_AL_BufferUnload(i);

	// Clear the tables
	numSfx = 0;

	// All undone
	alBuffersInitialised = qfalse;
}

/*
=================
S_AL_RegisterSound
=================
*/
static
sfxHandle_t S_AL_RegisterSound( const char *sample, qboolean compressed )
{
	sfxHandle_t sfx = S_AL_BufferFind(sample);

	if((!knownSfx[sfx].inMemory) && (!knownSfx[sfx].isDefault))
		S_AL_BufferLoad(sfx, s_alPrecache->integer);
	knownSfx[sfx].lastUsedTime = Com_Milliseconds();

	if (knownSfx[sfx].isDefault) {
		return 0;
	}

	return sfx;
}

/*
=================
S_AL_BufferGet

Return's a sfx's buffer
=================
*/
static
ALuint S_AL_BufferGet(sfxHandle_t sfx)
{
	return knownSfx[sfx].buffer;
}


//===========================================================================


typedef struct src_s
{
	ALuint		alSource;		// OpenAL source object
	sfxHandle_t	sfx;			// Sound effect in use

	int		lastUsedTime;		// Last time used
	int		rowTime;		// WolfOSP: start of the first of a row of equal sounds that cut each other off
	alSrcPriority_t	priority;		// Priority
	int		entity;			// Owning entity (-1 if none)
	int		channel;		// Associated channel (-1 if none)

	qboolean	isActive;		// Is this source currently in use?
	qboolean	isPlaying;		// Is this source currently playing, or stopped?
	qboolean	isLocked;		// This is locked (un-allocatable)
	qboolean	isLooping;		// Is this a looping effect (attached to an entity)
	qboolean	isTracking;		// Is this object tracking its owner
	qboolean	isStream;		// Is this source a stream

	float		mixGain;		// WolfOSP: its share of s_alGain * s_volume: the kind of sound, a loop's or a voice's volume
	int		range;			// WolfOSP: how far it is heard (S_AL_SrcRange)
	float		scaleGain;		// Last gain value for this source. 0 if out of range.
	
	vec3_t		origin;			// Where it is
	
	qboolean	local;			// Is this local (relative to the cam)

	int			flags;			// flags from StartSoundEx

	// WolfOSP: a loop, what the game asked for in this frame (S_AL_SrcLoop)
	qboolean	loopAddedThisFrame;
	qboolean	startLoopingSound;
	alSrcPriority_t	loopPriority;
	sfxHandle_t	loopSfx;
	qboolean	loopOwn;		// one's own, heard at the ears
	int			loopRange;
	vec3_t		loopVelocity;
	int			loopCount;		// how often: a flame asks for the crackle of each of its pieces
	qboolean	loopRepeats;	// the game goes through them again (a multiview window)
	vec3_t		loopFirst;		// the first one's place
	int			loopFirstVolume;	// and its volume
	vec3_t		loopOrigin;		// the last one's place, or the sum of all by how loud each is
	float		loopGain;		// the sum of their gains
	float		loopLoudness;	// and of how loud they are at the ears
} src_t;

#ifdef __APPLE__
	#define MAX_SRC 128
#else
	#define MAX_SRC 256
#endif

// WolfOSP: the loudness of the old sound system (snd_dma.c), which mixes a
// sound effect at 127/256 and a loop at 90/256, and plays one's own sounds to
// both ears in full. OpenAL plays those from the front, as it does music, films
// and voices in mono, and OpenAL Soft's stereo gives each ear 0.596 of a sound
// from there.
#define GAIN_FRONT		0.596f
#define GAIN_ONESHOT	( 127 / 256.0f )
#define GAIN_LOOP		( 90 / 256.0f )
#define GAIN_LOCAL		( GAIN_ONESHOT / GAIN_FRONT )
// Streams can need a gain above 1 (in mono, with voip gain or s_alGain), where
// OpenAL stops if not told otherwise
#define GAIN_STREAM_MAX	16.0f

static src_t srcList[MAX_SRC];
static int srcCount = 0;
static qboolean alSourcesInitialised = qfalse;
static int lastListenerNumber = -1;
static vec3_t lastListenerOrigin = { 0.0f, 0.0f, 0.0f };
static qboolean lastListenerInside = qfalse;	// WolfOSP: the listener looks through their entity's eyes

typedef struct sentity_s
{
	vec3_t					origin;
	int						loopSrc;	// WolfOSP: where to look first for a loop of this entity
} sentity_t;

static sentity_t entityList[MAX_GENTITIES];

/*
=================
S_AL_SrcUsesSfx

WolfOSP: Whether a source has the buffer of this sound
=================
*/
static qboolean S_AL_SrcUsesSfx(sfxHandle_t sfx)
{
	int i;

	for(i = 0; i < srcCount; i++)
	{
		if(srcList[i].isActive && srcList[i].sfx == sfx)
			return qtrue;
	}

	return qfalse;
}

/*
=================
S_AL_SanitiseVector
=================
*/
#define S_AL_SanitiseVector(v) _S_AL_SanitiseVector(v,__LINE__)
static void _S_AL_SanitiseVector( vec3_t v, int line )
{
	if( Q_isnan( v[ 0 ] ) || Q_isnan( v[ 1 ] ) || Q_isnan( v[ 2 ] ) )
	{
		Com_DPrintf( S_COLOR_YELLOW "WARNING: vector with one or more NaN components "
				"being passed to OpenAL at %s:%d -- zeroing\n", __FILE__, line );
		VectorClear( v );
	}
}

/*
=================
S_AL_Gain
Set gain to 0 if muted, otherwise set it to given value.
=================
*/

static void S_AL_Gain(ALuint source, float gainval)
{
	if(s_muted->integer)
		qalSourcef(source, AL_GAIN, 0.0f);
	else
		qalSourcef(source, AL_GAIN, gainval);
}

/*
=================
S_AL_StreamGain

WolfOSP: Set the gain of a stream for both ears: music, a film, a voice to all.
Stereo plays in full, and mono comes from the front.
=================
*/
static void S_AL_StreamGain(ALuint source, int channels, float volume)
{
	if(channels == 1)
		volume /= GAIN_FRONT;

	S_AL_Gain(source, volume * s_volume->value * s_alGain->value);
}

/*
=================
S_AL_SrcGain

WolfOSP: Set the gain of a source, 0 when it is out of its range. Within it
OpenAL fades the sound.
=================
*/

static void S_AL_SrcGain(src_t *src)
{
	// volatile: in a register it has more digits than in scaleGain and never equals it
	volatile float gain = src->mixGain * s_alGain->value * s_volume->value;

	if(!src->local && Distance(src->origin, lastListenerOrigin) >= src->range * (1.0f + SOUND_RANGE_FULLVOL))
		gain = 0.0f;

	if(src->scaleGain != gain)
	{
		src->scaleGain = gain;
		S_AL_Gain(src->alSource, gain);
	}
}

/*
=================
S_AL_SrcRange

WolfOSP: How far a source is heard, as in S_SpatializeOrigin: at full volume
near it, then fading evenly, over the length of its range, to nothing
=================
*/
static void S_AL_SrcRange(src_t *src, int range)
{
	if(range <= 0)
		range = SOUND_RANGE_DEFAULT;
	if(src->range == range)
		return;

	src->range = range;
	qalSourcef(src->alSource, AL_REFERENCE_DISTANCE, range * SOUND_RANGE_FULLVOL);
	qalSourcef(src->alSource, AL_MAX_DISTANCE, range * (1.0f + SOUND_RANGE_FULLVOL));
}

/*
=================
S_AL_SrcPlace

WolfOSP: Put a source at a place in the world or, without one, where the
listener is: one's own sounds
=================
*/
static void S_AL_SrcPlace(src_t *src, const vec3_t origin, const vec3_t velocity)
{
	src->local = !origin;
	VectorCopy(origin ? origin : vec3_origin, src->origin);

	qalSourcefv(src->alSource, AL_POSITION, src->origin);
	qalSourcefv(src->alSource, AL_VELOCITY, origin ? velocity : vec3_origin);
	qalSourcei(src->alSource, AL_SOURCE_RELATIVE, origin ? AL_FALSE : AL_TRUE);
	qalSourcef(src->alSource, AL_ROLLOFF_FACTOR, origin ? 1.0f : 0.0f);
}

/*
=================
S_AL_HearingThroughEntity

Also see S_Base_HearingThroughEntity
=================
*/
static qboolean S_AL_HearingThroughEntity( int entityNum, const vec3_t origin )
{
	float	distanceSq;

	if( lastListenerNumber == entityNum )
	{
		// This is an outrageous hack to detect
		// whether or not the player is rendering in third person or not. We can't
		// ask the renderer because the renderer has no notion of entities and we
		// can't ask cgame since that would involve changing the API and hence mod
		// compatibility. I don't think there is any way around this, but I'll leave
		// the FIXME just in case anyone has a bright idea.
		distanceSq = DistanceSquared(
				origin,
				lastListenerOrigin );

		if( distanceSq > THIRD_PERSON_THRESHOLD_SQ )
			return qfalse; //we're the player, but third person
		else
			return qtrue;  //we're the player
	}
	else
		return qfalse; //not the player
}

/*
=================
S_AL_SrcInit
=================
*/
static
qboolean S_AL_SrcInit( void )
{
	int i;
	int limit;
	int resampler = -1;

	// WolfOSP: unless told otherwise, OpenAL Soft brings a sound to the
	// device's rate with a simple resampler (a straight line between samples
	// up to 1.22, a 4-point cubic since), which dulls RtCW's 22 kHz sounds.
	// It lists its resamplers from the simplest to the best.
	if( qalIsExtensionPresent( "AL_SOFT_source_resampler" ) )
		resampler = qalGetInteger( AL_NUM_RESAMPLERS_SOFT ) - 1;
	alResampler = resampler;

	// Clear the sources data structure
	memset(srcList, 0, sizeof(srcList));
	srcCount = 0;

	// Cap s_alSources to MAX_SRC
	limit = s_alSources->integer;
	if(limit > MAX_SRC)
		limit = MAX_SRC;
	else if(limit < 16)
		limit = 16;
 
	S_AL_ClearError( qfalse );
	// Allocate as many sources as possible
	for(i = 0; i < limit; i++)
	{
		qalGenSources(1, &srcList[i].alSource);
		if(qalGetError() != AL_NO_ERROR)
			break;
		if(resampler >= 0)
		{
			qalSourcei(srcList[i].alSource, AL_SOURCE_RESAMPLER_SOFT, resampler);
			S_AL_ClearError( qfalse );
		}
		srcCount++;
	}

	alSourcesInitialised = qtrue;

	return qtrue;
}

/*
=================
S_AL_SrcShutdown
=================
*/
static
void S_AL_SrcShutdown( void )
{
	int i;
	src_t *curSource;

	if(!alSourcesInitialised)
		return;

	// Destroy all the sources
	for(i = 0; i < srcCount; i++)
	{
		curSource = &srcList[i];

		if(curSource->isLocked)
		{
			srcList[i].isLocked = qfalse;
			Com_DPrintf( S_COLOR_YELLOW "WARNING: Source %d was locked\n", i);
		}

		qalSourceStop(srcList[i].alSource);
		qalDeleteSources(1, &srcList[i].alSource);
	}

	memset(srcList, 0, sizeof(srcList));

	alSourcesInitialised = qfalse;
}

/*
=================
S_AL_SrcSetup
=================
*/
static void S_AL_SrcSetup(srcHandle_t src, sfxHandle_t sfx, alSrcPriority_t priority,
		int entity, int channel, int flags, float mixGain)
{
	src_t *curSource;

	// Set up src struct
	curSource = &srcList[src];
	
	curSource->lastUsedTime = Sys_Milliseconds();
	curSource->sfx = sfx;
	curSource->priority = priority;
	curSource->entity = entity;
	curSource->channel = channel;
	curSource->isPlaying = qfalse;
	curSource->isLocked = qfalse;
	curSource->isLooping = qfalse;
	curSource->isTracking = qfalse;
	curSource->isStream = qfalse;
	curSource->mixGain = mixGain;
	curSource->scaleGain = mixGain * s_alGain->value * s_volume->value;
	curSource->flags = flags;

	// Set up OpenAL source
	if(sfx >= 0)
	{
        	// Mark the SFX as used, and grab the raw AL buffer
        	S_AL_BufferUse(sfx);
        	qalSourcei(curSource->alSource, AL_BUFFER, S_AL_BufferGet(sfx));
	}

	qalSourcef(curSource->alSource, AL_PITCH, 1.0f);
	S_AL_Gain(curSource->alSource, curSource->scaleGain);
	qalSourcef(curSource->alSource, AL_MAX_GAIN, 1.0f);	// WolfOSP: a stream may have had more
	qalSourcei(curSource->alSource, AL_LOOPING, AL_FALSE);
	S_AL_SrcRange(curSource, SOUND_RANGE_DEFAULT);
}

/*
=================
S_AL_PlayLoop

WolfOSP: Start a loop in step with the other loops of the same sound, as in
the old sound system: two speakers with one sound must not sound like an echo.
It takes the place of one that plays, or else one by the clock, so that it
goes on as if it had never stopped.
=================
*/
static void S_AL_PlayLoop(src_t *src)
{
	const snd_info_t *info = &knownSfx[src->sfx].info;
	src_t *other = NULL;
	ALfloat offset = 0.0f, mine = 0.0f, later = 0.0f;	// in samples, with their fraction
	int i;

	for(i = 0; i < srcCount && !other; i++)
	{
		if(srcList[i].isLooping && srcList[i].isPlaying && srcList[i].sfx == src->sfx)
			other = &srcList[i];
	}

	if(other)
		qalGetSourcef(other->alSource, AL_SAMPLE_OFFSET, &offset);
	else if(info->samples > 0)
		offset = (int64_t)Sys_Milliseconds() * info->rate / 1000 % info->samples;

	qalSourcei(src->alSource, AL_LOOPING, AL_TRUE);
	qalSourcef(src->alSource, AL_SAMPLE_OFFSET, offset);
	qalSourcePlay(src->alSource);
	src->isPlaying = qtrue;

	// OpenAL mixes in a thread of its own and may have gone on in between, so
	// look until both are seen at the same place
	for(i = 0; i < 8 && other; i++)
	{
		qalGetSourcef(other->alSource, AL_SAMPLE_OFFSET, &offset);
		qalGetSourcef(src->alSource, AL_SAMPLE_OFFSET, &mine);
		qalGetSourcef(other->alSource, AL_SAMPLE_OFFSET, &later);
		if(later != offset)
			continue;
		if(mine == offset)
			break;
		qalSourcef(src->alSource, AL_SAMPLE_OFFSET, offset);
	}
}

static void S_AL_SrcStreamDie(srcHandle_t src);

/*
=================
S_AL_SrcKill
=================
*/
static void S_AL_SrcKill(srcHandle_t src)
{
	src_t *curSource = &srcList[src];
	
	// I'm not touching it. Unlock it first.
	if(curSource->isLocked)
		return;

	// WolfOSP: a voice ends with its source. Its stream would go on with one
	// that another sound has by then.
	if(curSource->isStream)
		S_AL_SrcStreamDie(src);

	curSource->isLooping = qfalse;
	curSource->loopAddedThisFrame = qfalse;
	curSource->startLoopingSound = qfalse;

	// Stop it if it's playing
	if(curSource->isPlaying)
	{
		qalSourceStop(curSource->alSource);
		curSource->isPlaying = qfalse;
	}

	// Detach any buffers
	qalSourcei(curSource->alSource, AL_BUFFER, 0);

	curSource->sfx = 0;
	curSource->lastUsedTime = 0;
	curSource->priority = 0;
	curSource->entity = -1;
	curSource->channel = -1;
	curSource->isActive = qfalse;
	curSource->isLocked = qfalse;
	curSource->isTracking = qfalse;
	curSource->isStream = qfalse;
	curSource->local = qfalse;
}

/*
=================
S_AL_SrcAlloc
=================
*/
static
srcHandle_t S_AL_SrcAlloc( sfxHandle_t sfx, alSrcPriority_t priority, int entnum, int channel, int flags, const vec3_t origin )
{
	int i;
	int elsewhere = 0;		// WolfOSP: how many play the same sound at other places,
	int ends = -1;			// and which of them ends for a new one: one that isn't heard, or the oldest
	int empty = -1;
	int weakest = -1;
	int weakest_time = Sys_Milliseconds();
	int weakest_pri = 999;
	float weakest_gain = 1000.0;
	qboolean weakest_isplaying = qtrue;
	src_t *curSource;
	qboolean cutDuplicateSound = qfalse;
	int rowTime = Sys_Milliseconds();

	for(i = 0; i < srcCount; i++)
	{
		curSource = &srcList[i];
		
		// If it's locked, we aren't even going to look at it
		if(curSource->isLocked)
			continue;

		// Is it empty or not?
		if(!curSource->isActive)
		{
			// WolfOSP: an older sound on this channel may come after it
			if (empty == -1)
				empty = i;
			continue;
		}

		if(curSource->isPlaying)
		{
			if(weakest_isplaying && curSource->priority < priority &&
			   (curSource->priority < weakest_pri ||
			   (!curSource->isLooping && (curSource->scaleGain < weakest_gain || curSource->lastUsedTime < weakest_time))))
			{
				// If it has lower priority, is fainter or older, flag it as weak
				// the last two values are only compared if it's not a looping sound, because we want to prevent two
				// loops (loops are added EVERY frame) fighting for a slot
				weakest_pri = curSource->priority;
				weakest_time = curSource->lastUsedTime;
				weakest_gain = curSource->scaleGain;
				weakest = i;
			}
		}
		else
		{
			if(weakest_isplaying ||
			   curSource->priority < weakest_pri ||
			   curSource->lastUsedTime < weakest_time)
			{
				// Sources currently not playing of course have lowest priority
				weakest_isplaying = qfalse;
				weakest_pri = curSource->priority;
				weakest_time = curSource->lastUsedTime;
				weakest = i;
			}
		}

		// shut off other sounds on this channel if necessary
		if((curSource->entity == entnum) && curSource->sfx > 0 && (curSource->channel == channel))
		{
			// currently apply only to non-looping sounds
			if ( curSource->isLooping ) {
				continue;
			}

			// cutoff all on channel
			if ( flags & SND_CUTOFF_ALL ) {
				S_AL_SrcKill(i);
				if (empty == -1)
					empty = i;
				continue;
			}

			if ( curSource->flags & SND_NOCUT ) {
				continue;
			}

			// cutoff sounds that expect to be overwritten
			if ( curSource->flags & SND_OKTOCUT ) {
				S_AL_SrcKill(i);
				if (empty == -1)
					empty = i;
				continue;
			}

			// cutoff 'weak' sounds on channel
			if ( flags & SND_CUTOFF ) {
				if ( curSource->flags & SND_REQUESTCUT ) {
					S_AL_SrcKill(i);
					if (empty == -1)
						empty = i;
					continue;
				}
			}

			// WolfOSP: a hit or an explosion somewhere else goes on (S_ElsewhereSound)
			if ( curSource->channel != -1 && curSource->sfx == sfx && origin && !curSource->isTracking &&
				 !curSource->local && S_ElsewhereSound( origin, curSource->origin ) ) {
				elsewhere++;
				if ( ends == -1 || ( !curSource->scaleGain && srcList[ends].scaleGain ) ||
					 ( !curSource->scaleGain == !srcList[ends].scaleGain && curSource->lastUsedTime < srcList[ends].lastUsedTime ) ) {
					ends = i;
				}
				continue;
			}

			// re-use channel if applicable
			if ( curSource->channel != -1 && curSource->sfx == sfx && !cutDuplicateSound ) {
				cutDuplicateSound = qtrue;
				rowTime = curSource->rowTime;
				S_AL_SrcKill(i);
				if (empty == -1)
					empty = i;
				continue;
			}
		}
	}

	if(elsewhere >= MAX_SOUND_PLACES && !cutDuplicateSound)
	{
		// one that isn't heard ends none that is
		if(srcList[ends].scaleGain && Distance(origin, lastListenerOrigin) >= SOUND_RANGE_DEFAULT * (1.0f + SOUND_RANGE_FULLVOL))
			return -1;
		S_AL_SrcKill(ends);
		if(empty == -1)
			empty = ends;
	}

	if(empty == -1)
		empty = weakest;
	
	if(empty >= 0)
	{
		S_AL_SrcKill(empty);
		srcList[empty].isActive = qtrue;
		srcList[empty].rowTime = rowTime;
	}

	return empty;
}

/*
=================
S_AL_SrcFind

Finds an active source with matching entity and channel numbers
Returns -1 if there isn't one
=================
*/
#if 0
static
srcHandle_t S_AL_SrcFind(int entnum, int channel)
{
	int i;
	for(i = 0; i < srcCount; i++)
	{
		if(!srcList[i].isActive)
			continue;
		if((srcList[i].entity == entnum) && (srcList[i].channel == channel))
			return i;
	}
	return -1;
}
#endif

/*
=================
S_AL_SrcLock

Locked sources will not be automatically reallocated or managed
=================
*/
static
void S_AL_SrcLock(srcHandle_t src)
{
	srcList[src].isLocked = qtrue;
}

/*
=================
S_AL_SrcUnlock

Once unlocked, the source may be reallocated again
=================
*/
static
void S_AL_SrcUnlock(srcHandle_t src)
{
	srcList[src].isLocked = qfalse;
}

/*
=================
S_AL_UpdateEntityPosition
=================
*/
static
void S_AL_UpdateEntityPosition( int entityNum, const vec3_t origin )
{
	vec3_t sanOrigin;

	VectorCopy( origin, sanOrigin );
	S_AL_SanitiseVector( sanOrigin );
	if ( entityNum < 0 || entityNum >= MAX_GENTITIES )
		Com_Error( ERR_DROP, "S_UpdateEntityPosition: bad entitynum %i", entityNum );
	VectorCopy( sanOrigin, entityList[entityNum].origin );
}

/*
=================
S_AL_CheckInput
Check whether input values from mods are out of range.
Necessary for i.g. Western Quake3 mod which is buggy.
=================
*/
static qboolean S_AL_CheckInput(int entityNum, sfxHandle_t sfx)
{
	if (entityNum < 0 || entityNum >= MAX_GENTITIES)
		Com_Error(ERR_DROP, "ERROR: S_AL_CheckInput: bad entitynum %i", entityNum);

	if (sfx < 0 || sfx >= numSfx)
	{
		Com_Printf(S_COLOR_YELLOW "ERROR: S_AL_CheckInput: handle %i out of range\n", sfx);
		return qtrue;
	}

	return qfalse;
}

/*
=================
S_AL_RepeatsSound

WolfOSP: As in the old sound system, a player's or thing's sound isn't started
again within 50 ms, nor when it plays five times already (one's own: nine).
The 50 ms count from the first of a row: the Venom fires every 45 ms, and each
of its shots cuts off the last. At another place it is another sound.
=================
*/
static qboolean S_AL_RepeatsSound(int entnum, sfxHandle_t sfx, const vec3_t origin)
{
	int i, inplay = 0, time = Sys_Milliseconds();

	for(i = 0; i < srcCount; i++)
	{
		if(!srcList[i].isActive || srcList[i].isLooping ||
		   srcList[i].entity != entnum || srcList[i].sfx != sfx)
			continue;
		if(time - srcList[i].rowTime < 50 && !(origin && !srcList[i].isTracking &&
		   !srcList[i].local && S_ElsewhereSound(origin, srcList[i].origin)))
			return qtrue;
		inplay++;
	}

	return inplay > (entnum == -1 || entnum == lastListenerNumber ? 8 : 4);
}

/*
=================
S_AL_MainStartLocalSound

Play a local (non-spatialized) sound effect
=================
*/
static
void S_AL_MainStartLocalSound(sfxHandle_t sfx, int channel, int flags)
{
	srcHandle_t src;
	
	if(S_AL_CheckInput(0, sfx) || S_AL_RepeatsSound(-1, sfx, NULL))
		return;

	// Try to grab a source
	src = S_AL_SrcAlloc(sfx, SRCPRI_LOCAL, -1, channel, flags, NULL);
	
	if(src == -1)
		return;

	// Set up the effect
	S_AL_SrcSetup(src, sfx, SRCPRI_LOCAL, -1, channel, flags, GAIN_LOCAL);
	S_AL_SrcPlace(&srcList[src], NULL, vec3_origin);

	// Start it playing
	srcList[src].isPlaying = qtrue;
	qalSourcePlay(srcList[src].alSource);
}

/*
=================
S_AL_StartLocalSound
=================
*/
static
void S_AL_StartLocalSound(sfxHandle_t sfx, int channel)
{
	S_AL_MainStartLocalSound(sfx, channel, 0);
}

/*
=================
S_AL_MainStartSound

Play a one-shot sound effect
=================
*/
static void S_AL_MainStartSound( vec3_t origin, int entnum, int entchannel, sfxHandle_t sfx, int flags )
{
	vec3_t sorigin;
	srcHandle_t src;
	src_t *curSource;

	if(S_AL_CheckInput(origin ? 0 : entnum, sfx))
		return;

	VectorCopy(origin ? origin : entityList[entnum].origin, sorigin);
	S_AL_SanitiseVector(sorigin);

	if(S_AL_HearingThroughEntity(entnum, sorigin))
	{
		S_AL_MainStartLocalSound(sfx, entchannel, flags);
		return;
	}

	if(S_AL_RepeatsSound(entnum, sfx, origin ? sorigin : NULL))
		return;

	// Try to grab a source
	src = S_AL_SrcAlloc(sfx, SRCPRI_ONESHOT, entnum, entchannel, flags, origin ? sorigin : NULL);
	if(src == -1)
		return;

	S_AL_SrcSetup(src, sfx, SRCPRI_ONESHOT, entnum, entchannel, flags, GAIN_ONESHOT);
	
	curSource = &srcList[src];

	if(!origin)
		curSource->isTracking = qtrue;
		
	S_AL_SrcPlace(curSource, sorigin, vec3_origin);
	S_AL_SrcGain(curSource);

	// Start it playing
	curSource->isPlaying = qtrue;
	qalSourcePlay(curSource->alSource);
}

/*
=================
S_AL_StartSound
=================
*/
static void S_AL_StartSound( vec3_t origin, int entnum, int entchannel, sfxHandle_t sfx )
{
	S_AL_MainStartSound( origin, entnum, entchannel, sfx, 0 );
}

/*
=================
S_AL_StartSoundEx
=================
*/
static void S_AL_StartSoundEx( vec3_t origin, int entnum, int entchannel, sfxHandle_t sfx, int flags )
{
	// RF, we have lots of NULL sounds using up valuable channels, so just ignore them
	if ( !sfx && entchannel != CHAN_WEAPON ) {  // let null weapon sounds try to play.  they kill any weapon sounds playing when a guy dies
		return;
	}

	// RF, make the call now, or else we could override following streaming sounds in the same frame, due to the delay
	S_AL_MainStartSound( origin, entnum, entchannel, sfx, flags );
}

/*
=================
S_AL_ClearLoopingSounds
=================
*/
static
void S_AL_ClearLoopingSounds( qboolean killall )
{
	int i;
	for(i = 0; i < srcCount; i++)
		srcList[i].loopAddedThisFrame = qfalse;
}

/*
=================
S_AL_Falloff

WolfOSP: How much of a sound is left at a distance, as OpenAL fades it (S_AL_SrcRange)
=================
*/
static float S_AL_Falloff(float distance, int range)
{
	if(range <= 0)
		range = SOUND_RANGE_DEFAULT;

	return Com_Clamp(0.0f, 1.0f, 1.0f + SOUND_RANGE_FULLVOL - distance / range);
}

/*
=================
S_AL_FindLoop

WolfOSP: The source of an entity's loop, -1 for none
=================
*/
static int S_AL_FindLoop(int entityNum, sfxHandle_t sfx, qboolean own)
{
	int i = entityList[entityNum].loopSrc, n;

	if(i >= srcCount)
		i = 0;

	for(n = 0; n < srcCount; n++)
	{
		if(srcList[i].isLooping && srcList[i].entity == entityNum && srcList[i].loopSfx == sfx && srcList[i].loopOwn == own)
			return i;
		if(++i == srcCount)
			i = 0;
	}

	return -1;
}

/*
=================
S_AL_SrcLoop

WolfOSP: An entity had one loop, the last that the game asked for in a frame. A
flamethrower asks for its hiss, for its blowing and for the crackle of each piece
of the flame: only that of the farthest piece was heard, and hardly. id's sound
system played them all. Each sound has a source of its own now, and the same sound
from several places plays once, in the middle of them by how loud each is, and as
loud as they are together (S_AL_LoopPlace).
=================
*/
static void S_AL_SrcLoop( alSrcPriority_t priority, sfxHandle_t sfx,
		const vec3_t origin, const vec3_t velocity, int entityNum, int range, int volume )
{
	int			src;
	src_t		*curSource;
	vec3_t		place;
	qboolean	own;
	float		gain, loudness;

	// burning parts of a body have no number
	if( entityNum == -1 )
		entityNum = ENTITYNUM_NONE;

	if( entityNum < 0 || entityNum >= MAX_GENTITIES )
		return;

	if(S_AL_CheckInput(entityNum, sfx))
		return;

	VectorCopy(origin ? origin : entityList[entityNum].origin, place);
	S_AL_SanitiseVector(place);

	// Whose it is goes by the place, too: the game has other loops on one's own number
	// (burning debris on number 0). One's own fire is where the server's last message
	// has the player, behind the eyes by the ping
	own = lastListenerInside && entityNum == lastListenerNumber &&
			DistanceSquared(place, lastListenerOrigin) < OWN_LOOP_DISTANCE_SQ;

	// Do we need to allocate a new source for this loop
	src = S_AL_FindLoop(entityNum, sfx, own);
	if( src == -1 )
	{
		// Try to get a channel
		src = S_AL_SrcAlloc( sfx, priority, entityNum, -1, 0, NULL );
		if( src == -1 )
		{
			Com_DPrintf( S_COLOR_YELLOW "WARNING: Failed to allocate source "
					"for loop sfx %d on entity %d\n", sfx, entityNum );
			return;
		}

		curSource = &srcList[src];

		// WolfOSP: S_AL_SrcSetup comes later, and until then it mustn't be the first
		// to give up its source to the next loop
		curSource->priority = priority;
		curSource->lastUsedTime = Sys_Milliseconds();

		// UGH
		// These lines should be called via S_AL_SrcSetup, but we
		// can't call that yet, it starts what plays in S_AL_SrcUpdate
		curSource->entity = entityNum;
		curSource->isLooping = qtrue;

		curSource->startLoopingSound = qtrue;
		curSource->loopSfx = sfx;
		curSource->loopOwn = own;
		curSource->loopCount = 0;
	}

	curSource = &srcList[src];
	entityList[entityNum].loopSrc = src;

	// If this is not set then the looping sound is stopped.
	if(!curSource->loopAddedThisFrame)
	{
		curSource->loopAddedThisFrame = qtrue;
		curSource->loopCount = 0;
	}

	curSource->loopPriority = priority;
	curSource->loopRange = range;
	VectorCopy(velocity ? velocity : vec3_origin, curSource->loopVelocity);
	S_AL_SanitiseVector(curSource->loopVelocity);

	volume = volume > 255 ? 255 : volume < 0 ? 0 : volume;
	gain = GAIN_LOOP * volume / 256.0f;
	loudness = gain * S_AL_Falloff(Distance(place, lastListenerOrigin), range);

	if(!curSource->loopCount)
	{
		curSource->loopRepeats = qfalse;
		VectorCopy(place, curSource->loopFirst);
		curSource->loopFirstVolume = volume;
		VectorCopy(place, curSource->loopOrigin);
		curSource->loopGain = gain;
		curSource->loopLoudness = loudness;
		curSource->loopCount = 1;
		return;
	}

	// Each window of the multiview asks for all of them again. (A player who burns has the
	// same sound twice at their place, each with its own volume)
	if(volume == curSource->loopFirstVolume && VectorCompare(place, curSource->loopFirst))
		curSource->loopRepeats = qtrue;
	if(curSource->loopRepeats)
		return;

	if(curSource->loopCount++ == 1)
		VectorScale(curSource->loopOrigin, curSource->loopLoudness, curSource->loopOrigin);
	VectorMA(curSource->loopOrigin, loudness, place, curSource->loopOrigin);
	curSource->loopGain += gain;
	curSource->loopLoudness += loudness;
}

/*
=================
S_AL_OwnLoop

WolfOSP: Whether it is at the ears. Not in the frame in which the listener has
become another one: whose it is was asked before that
=================
*/
static qboolean S_AL_OwnLoop(const src_t *src)
{
	return src->loopOwn && lastListenerInside && src->entity == lastListenerNumber;
}

/*
=================
S_AL_LoopPlace

WolfOSP: Where a loop is to be heard, and its gain there. Of several the middle, by
how loud each is, and as loud as all of them, but no louder than 1, as in the old
sound system
=================
*/
static float S_AL_LoopPlace(const src_t *src, vec3_t origin)
{
	float falloff;

	VectorCopy(src->loopCount > 1 ? src->loopFirst : src->loopOrigin, origin);
	if(src->loopCount <= 1 || src->loopLoudness <= 0.0f)
		return min(src->loopGain, 1.0f);

	VectorScale(src->loopOrigin, 1.0f / src->loopLoudness, origin);
	if(S_AL_OwnLoop(src))
		return min(src->loopGain, 1.0f);

	falloff = S_AL_Falloff(Distance(origin, lastListenerOrigin), src->loopRange);
	return falloff > 0.0f ? min(min(src->loopLoudness, 1.0f) / falloff, src->loopGain) : 0.0f;
}

/*
=================
S_AL_AddLoopingSound
=================
*/
static void S_AL_AddLoopingSound(int entityNum, const vec3_t origin, const vec3_t velocity, const int range, sfxHandle_t sfx, int volume)
{
	// WolfOSP: as in the old sound system, one that isn't heard isn't there
	if(!volume)
		return;

	S_AL_SrcLoop(SRCPRI_ENTITY, sfx, origin, velocity, entityNum, range, volume);
}

/*
=================
S_AL_AddRealLoopingSound
=================
*/
static void S_AL_AddRealLoopingSound(int entityNum, const vec3_t origin, const vec3_t velocity, const int range, sfxHandle_t sfx)
{
	S_AL_SrcLoop(SRCPRI_AMBIENT, sfx, origin, velocity, entityNum, range, 255);
}

/*
=================
S_AL_StopLoopingSound
=================
*/
static
void S_AL_StopLoopingSound(int entityNum )
{
	int i;

	for(i = 0; i < srcCount; i++)
	{
		if(srcList[i].isLooping && srcList[i].entity == entityNum)
			S_AL_SrcKill(i);
	}
}

/*
=================
S_AL_SrcUpdate

Update state (move things around, manage sources, and so on)
=================
*/
static
void S_AL_SrcUpdate( void )
{
	int i;
	int entityNum;
	ALint state;
	src_t *curSource;
	
	for(i = 0; i < srcCount; i++)
	{
		entityNum = srcList[i].entity;
		curSource = &srcList[i];

		if(curSource->isLocked)
			continue;

		if(!curSource->isActive)
			continue;

		if(curSource->isLooping)
		{
			// If a looping effect hasn't been touched this frame, pause or kill it
			if(curSource->loopAddedThisFrame)
			{
				vec3_t origin;
				float gain = S_AL_LoopPlace(curSource, origin);

				// The sound hasn't been started yet
				if(curSource->startLoopingSound)
				{
					S_AL_SrcSetup(i, curSource->loopSfx, curSource->loopPriority,
							entityNum, -1, 0, gain);
					curSource->isLooping = qtrue;
					curSource->startLoopingSound = qfalse;
				}

				S_AL_SrcPlace(curSource, S_AL_OwnLoop(curSource) ? NULL : origin, curSource->loopVelocity);

				curSource->mixGain = gain;
				S_AL_SrcRange(curSource, curSource->loopRange);
				S_AL_SrcGain(curSource);
				if(!curSource->scaleGain)
				{
					if(curSource->isPlaying)
					{
						// Sound is mute, stop playback until we are in range again
						qalSourceStop(curSource->alSource);
						curSource->isPlaying = qfalse;
					}

					continue;
				}

				if(!curSource->isPlaying)
					S_AL_PlayLoop(curSource);
			}
			else if(curSource->priority == SRCPRI_AMBIENT)
			{
				if(curSource->isPlaying)
				{
					qalSourceStop(curSource->alSource);
					curSource->isPlaying = qfalse;
				}
			}
			else
				S_AL_SrcKill(i);

			continue;
		}

		if(!curSource->isStream)
		{
        		// Check if it's done, and flag it
	        	qalGetSourcei(curSource->alSource, AL_SOURCE_STATE, &state);
	        	if(state == AL_STOPPED)
        		{
	        		curSource->isPlaying = qfalse;
		        	S_AL_SrcKill(i);
		        	continue;
        		}
                }

		// See if it needs to be moved
		if(curSource->isTracking)
		{
			VectorCopy(entityList[entityNum].origin, curSource->origin);
			qalSourcefv(curSource->alSource, AL_POSITION, curSource->origin);
		}

		S_AL_SrcGain(curSource);
	}
}

/*
=================
S_AL_SrcShutup
=================
*/
static
void S_AL_SrcShutup( void )
{
	int i;
	for(i = 0; i < srcCount; i++)
		S_AL_SrcKill(i);
}

/*
=================
S_AL_SrcGet
=================
*/
static
ALuint S_AL_SrcGet(srcHandle_t src)
{
	return srcList[src].alSource;
}


//===========================================================================

// Q3A cinematics use up to 12 buffers at once
#define MAX_STREAM_BUFFERS 20

static srcHandle_t streamSourceHandles[MAX_RAW_STREAMS];
static qboolean streamPlaying[MAX_RAW_STREAMS];
static ALuint streamSources[MAX_RAW_STREAMS];
static ALuint streamBuffers[MAX_RAW_STREAMS][MAX_STREAM_BUFFERS];
static int streamNumBuffers[MAX_RAW_STREAMS];
static int streamBufIndex[MAX_RAW_STREAMS];

/*
=================
S_AL_AllocateStreamChannel
=================
*/
static void S_AL_AllocateStreamChannel(int stream, int entityNum)
{
        srcHandle_t cursrc;
        ALuint alsrc;
        
	if ((stream < 0) || (stream >= MAX_RAW_STREAMS))
		return;

        if(entityNum >= 0)
        {
                // This is a stream that tracks an entity
        	// WolfOSP: Allocate a streamSource at the priority of a shot. When all sources
        	// are in use a loop gives way to a voice, and not a voice to the next shot.
        	cursrc = S_AL_SrcAlloc(-1, SRCPRI_ONESHOT, entityNum, 0, 0, NULL);
        	if(cursrc < 0)
	        	return;

        	S_AL_SrcSetup(cursrc, -1, SRCPRI_ONESHOT, entityNum, 0, 0, 1.0f);
        	S_AL_SrcPlace(&srcList[cursrc], entityList[entityNum].origin, vec3_origin);
        	alsrc = S_AL_SrcGet(cursrc);
        	srcList[cursrc].isTracking = qtrue;
        	srcList[cursrc].isStream = qtrue;
        }
        else
        {
                // Unspatialized stream source

        	// Allocate a streamSource at high priority
        	cursrc = S_AL_SrcAlloc(-1, SRCPRI_STREAM, -2, 0, 0, NULL);
        	if(cursrc < 0)
	        	return;

        	alsrc = S_AL_SrcGet(cursrc);

        	// Lock the streamSource so nobody else can use it, and get the raw streamSource
        	S_AL_SrcLock(cursrc);
        
        	// make sure that after unmuting the S_AL_Gain in S_Update() does not turn
        	// volume up prematurely for this source
        	srcList[cursrc].scaleGain = 0.0f;

        	// Set some streamSource parameters
        	qalSourcei (alsrc, AL_BUFFER,          0            );
        	qalSourcei (alsrc, AL_LOOPING,         AL_FALSE     );
        	qalSource3f(alsrc, AL_POSITION,        0.0, 0.0, 0.0);
        	qalSource3f(alsrc, AL_VELOCITY,        0.0, 0.0, 0.0);
        	qalSource3f(alsrc, AL_DIRECTION,       0.0, 0.0, 0.0);
        	qalSourcef (alsrc, AL_ROLLOFF_FACTOR,  0.0          );
        	qalSourcei (alsrc, AL_SOURCE_RELATIVE, AL_TRUE      );
        }

        qalSourcef(alsrc, AL_MAX_GAIN, GAIN_STREAM_MAX);

        streamSourceHandles[stream] = cursrc;
       	streamSources[stream] = alsrc;

	streamNumBuffers[stream] = 0;
	streamBufIndex[stream] = 0;
}

/*
=================
S_AL_FreeStreamChannel
=================
*/
static void S_AL_FreeStreamChannel( int stream )
{
	srcHandle_t src;

	if ((stream < 0) || (stream >= MAX_RAW_STREAMS))
		return;

	// Detach any buffers
	qalSourcei(streamSources[stream], AL_BUFFER, 0);

	// Delete the buffers
	if (streamNumBuffers[stream] > 0) {
		qalDeleteBuffers(streamNumBuffers[stream], streamBuffers[stream]);
		streamNumBuffers[stream] = 0;
	}

	// Release the output streamSource
	src = streamSourceHandles[stream];
	streamSources[stream] = 0;
	streamSourceHandles[stream] = -1;
	S_AL_SrcUnlock(src);
	S_AL_SrcKill(src);
}

/*
=================
S_AL_RawSamples
=================
*/
static
void S_AL_RawSamples(int stream, int samples, int rate, int width, int channels, const byte *data, float volume, int entityNum)
{
	int numBuffers;
	ALuint buffer;
	ALuint format;

	if ((stream < 0) || (stream >= MAX_RAW_STREAMS))
		return;

	format = S_AL_Format( width, channels );

	// Create the streamSource if necessary
	if(streamSourceHandles[stream] == -1)
	{
		S_AL_AllocateStreamChannel(stream, entityNum);
	
		// Failed?
		if(streamSourceHandles[stream] == -1)
		{
			Com_Printf( S_COLOR_YELLOW "ERROR: Can't allocate streaming streamSource\n");
			return;
		}
	}

	qalGetSourcei(streamSources[stream], AL_BUFFERS_QUEUED, &numBuffers);

	if (numBuffers == MAX_STREAM_BUFFERS)
	{
		Com_DPrintf(S_COLOR_YELLOW"WARNING: Steam dropping raw samples, reached MAX_STREAM_BUFFERS\n");
		return;
	}

	// Allocate a new AL buffer if needed
	if (numBuffers == streamNumBuffers[stream])
	{
		ALuint oldBuffers[MAX_STREAM_BUFFERS];
		int	i;

		if (!S_AL_GenBuffers(1, &buffer, "stream"))
			return;

		Com_Memcpy(oldBuffers, &streamBuffers[stream], sizeof (oldBuffers));

		// Reorder buffer array in order of oldest to newest
		for ( i = 0; i < streamNumBuffers[stream]; ++i )
			streamBuffers[stream][i] = oldBuffers[(streamBufIndex[stream] + i) % streamNumBuffers[stream]];

		// Add the new buffer to end
		streamBuffers[stream][streamNumBuffers[stream]] = buffer;
		streamBufIndex[stream] = streamNumBuffers[stream];
		streamNumBuffers[stream]++;
	}

	// Select next buffer in loop
	buffer = streamBuffers[stream][ streamBufIndex[stream] ];
	streamBufIndex[stream] = (streamBufIndex[stream] + 1) % streamNumBuffers[stream];

	// Fill buffer
	qalBufferData(buffer, format, (ALvoid *)data, (samples * width * channels), rate);

	// Shove the data onto the streamSource
	qalSourceQueueBuffers(streamSources[stream], 1, &buffer);

	if(entityNum < 0)
	{
        	// Volume
        	S_AL_StreamGain(streamSources[stream], channels, volume);
        }
        else
        {
        	// WolfOSP: a voice from its place is as loud as the player wants it
        	srcList[streamSourceHandles[stream]].mixGain = volume;
        	S_AL_SrcGain(&srcList[streamSourceHandles[stream]]);
        }

	// Start stream
	if(!streamPlaying[stream])
	{
		qalSourcePlay( streamSources[stream] );
		streamPlaying[stream] = qtrue;
		srcList[streamSourceHandles[stream]].isPlaying = qtrue;
	}
}

/*
=================
S_AL_StreamUpdate
=================
*/
static
void S_AL_StreamUpdate( int stream )
{
	int		numBuffers;
	ALint	state;

	if ((stream < 0) || (stream >= MAX_RAW_STREAMS))
		return;

	if(streamSourceHandles[stream] == -1)
		return;

	// Un-queue any buffers
	qalGetSourcei( streamSources[stream], AL_BUFFERS_PROCESSED, &numBuffers );
	while( numBuffers-- )
	{
		ALuint buffer;
		qalSourceUnqueueBuffers(streamSources[stream], 1, &buffer);
	}

	// Start the streamSource playing if necessary
	qalGetSourcei( streamSources[stream], AL_BUFFERS_QUEUED, &numBuffers );

	qalGetSourcei(streamSources[stream], AL_SOURCE_STATE, &state);
	if(state == AL_STOPPED)
	{
		streamPlaying[stream] = qfalse;

		// If there are no buffers queued up, release the streamSource
		if( !numBuffers )
			S_AL_FreeStreamChannel( stream );
	}

	if( !streamPlaying[stream] && numBuffers )
	{
		qalSourcePlay( streamSources[stream] );
		streamPlaying[stream] = qtrue;
	}
}

/*
=================
S_AL_StreamDie
=================
*/
static
void S_AL_StreamDie( int stream )
{
	if ((stream < 0) || (stream >= MAX_RAW_STREAMS))
		return;

	if(streamSourceHandles[stream] == -1)
		return;

	streamPlaying[stream] = qfalse;
	qalSourceStop(streamSources[stream]);

	S_AL_FreeStreamChannel(stream);
}

/*
=================
S_AL_SrcStreamDie

WolfOSP: End the stream that plays through a source
=================
*/
static void S_AL_SrcStreamDie(srcHandle_t src)
{
	int i;

	for(i = 0; i < MAX_RAW_STREAMS; i++)
	{
		if(streamSourceHandles[i] == src)
			S_AL_StreamDie(i);
	}
}


//===========================================================================


#define NUM_MUSIC_BUFFERS	4
#define	MUSIC_BUFFER_SIZE 4096

static qboolean musicPlaying = qfalse;
static int musicChannels;
static srcHandle_t musicSourceHandle = -1;
static ALuint musicSource;
static ALuint musicBuffers[NUM_MUSIC_BUFFERS];

static snd_stream_t *mus_stream;
static snd_stream_t *intro_stream;
static char s_backgroundLoop[MAX_QPATH];
static qboolean musicDrains;	// the intro is over, and the loop waits until it has been heard

static byte decode_buffer[MUSIC_BUFFER_SIZE];

/*
=================
S_AL_MusicSourceGet
=================
*/
static void S_AL_MusicSourceGet( void )
{
	// Allocate a musicSource at high priority
	musicSourceHandle = S_AL_SrcAlloc(-1, SRCPRI_STREAM, -2, 0, 0, NULL);
	if(musicSourceHandle == -1)
		return;

	// Lock the musicSource so nobody else can use it, and get the raw musicSource
	S_AL_SrcLock(musicSourceHandle);
	musicSource = S_AL_SrcGet(musicSourceHandle);

	// make sure that after unmuting the S_AL_Gain in S_Update() does not turn
	// volume up prematurely for this source
	srcList[musicSourceHandle].scaleGain = 0.0f;

	// Set some musicSource parameters
	qalSourcef (musicSource, AL_MAX_GAIN,        GAIN_STREAM_MAX );
	qalSourcei (musicSource, AL_LOOPING,         AL_FALSE     );	// WolfOSP: a loop may have had it
	qalSource3f(musicSource, AL_POSITION,        0.0, 0.0, 0.0);
	qalSource3f(musicSource, AL_VELOCITY,        0.0, 0.0, 0.0);
	qalSource3f(musicSource, AL_DIRECTION,       0.0, 0.0, 0.0);
	qalSourcef (musicSource, AL_ROLLOFF_FACTOR,  0.0          );
	qalSourcei (musicSource, AL_SOURCE_RELATIVE, AL_TRUE      );
}

/*
=================
S_AL_MusicSourceFree
=================
*/
static void S_AL_MusicSourceFree( void )
{
	// Release the output musicSource
	S_AL_SrcUnlock(musicSourceHandle);
	S_AL_SrcKill(musicSourceHandle);
	musicSource = 0;
	musicSourceHandle = -1;
}

/*
=================
S_AL_CloseMusicFiles
=================
*/
static void S_AL_CloseMusicFiles(void)
{
	if(intro_stream)
	{
		S_CodecCloseStream(intro_stream);
		intro_stream = NULL;
	}
	
	if(mus_stream)
	{
		S_CodecCloseStream(mus_stream);
		mus_stream = NULL;
	}
}

/*
=================
S_AL_StopBackgroundTrack
=================
*/
static
void S_AL_StopBackgroundTrack( void )
{
	if(!musicPlaying)
		return;

	// Stop playing
	qalSourceStop(musicSource);

	// Detach any buffers
	qalSourcei(musicSource, AL_BUFFER, 0);

	// Delete the buffers
	qalDeleteBuffers(NUM_MUSIC_BUFFERS, musicBuffers);

	// Free the musicSource
	S_AL_MusicSourceFree();

	// Unload the stream
	S_AL_CloseMusicFiles();

	musicPlaying = qfalse;
}

/*
=================
S_AL_MusicProcess

Puts the next piece of the music into a buffer. qfalse: there is none now
=================
*/
static
qboolean S_AL_MusicProcess(ALuint b)
{
	ALenum error;
	int l;
	ALuint format;
	snd_stream_t *curstream;
	snd_info_t last;

	if(musicDrains)
		return qfalse;

	S_AL_ClearError( qfalse );

	if(intro_stream)
		curstream = intro_stream;
	else
		curstream = mus_stream;

	if(!curstream)
		return qfalse;

	l = S_CodecReadStream(curstream, MUSIC_BUFFER_SIZE, decode_buffer);

	// Run out data to read, start at the beginning again
	if(l == 0)
	{
		last = curstream->info;
		S_CodecCloseStream(curstream);

		// the intro stream just finished playing so we don't need to reopen
		// the music stream.
		if(intro_stream)
			intro_stream = NULL;
		else
			mus_stream = S_CodecOpenStream(s_backgroundLoop);
		
		curstream = mus_stream;

		if(!curstream)
		{
			S_AL_StopBackgroundTrack();
			return qfalse;
		}

		// WolfOSP: OpenAL takes no buffer of another format behind those of
		// the intro (S_AL_MusicUpdate goes on)
		if(curstream->info.width != last.width || curstream->info.channels != last.channels || curstream->info.rate != last.rate)
		{
			musicDrains = qtrue;
			return qfalse;
		}

		l = S_CodecReadStream(curstream, MUSIC_BUFFER_SIZE, decode_buffer);
	}

	format = S_AL_Format(curstream->info.width, curstream->info.channels);
	musicChannels = curstream->info.channels;

	if( l == 0 )
	{
		// We have no data to buffer, so buffer silence: a sample of it
		l = curstream->info.width * curstream->info.channels;
		Com_Memset( decode_buffer, curstream->info.width == 1 ? 128 : 0, l );
	}
	qalBufferData(b, format, decode_buffer, l, curstream->info.rate);

	if( ( error = qalGetError( ) ) != AL_NO_ERROR )
	{
		S_AL_StopBackgroundTrack( );
		Com_Printf( S_COLOR_YELLOW "ERROR: while buffering data for music stream - %s\n",
				S_AL_ErrorMsg( error ) );
		return qfalse;
	}
	return qtrue;
}

/*
=================
S_AL_MusicPlay

WolfOSP: fills the buffers, none of which is queued, and plays them
=================
*/
static
void S_AL_MusicPlay( void )
{
	int i;

	musicDrains = qfalse;
	for(i = 0; i < NUM_MUSIC_BUFFERS && S_AL_MusicProcess(musicBuffers[i]); i++)
		;
	if(!musicPlaying)
		return;
	qalSourceQueueBuffers(musicSource, i, musicBuffers);

	// Set the initial gain property
	S_AL_StreamGain(musicSource, musicChannels, s_musicVolume->value);

	// Start playing
	qalSourcePlay(musicSource);
}

/*
=================
S_AL_StartBackgroundTrack
=================
*/
static
void S_AL_StartBackgroundTrack( const char *intro, const char *loop )
{
	qboolean issame;

	Com_DPrintf( "S_AL_StartBackgroundTrack( %s, %s )\n", intro, loop );

	// Stop any existing music that might be playing
	S_AL_StopBackgroundTrack();

	if((!intro || !*intro) && (!loop || !*loop))
		return;

	// Allocate a musicSource
	S_AL_MusicSourceGet();
	if(musicSourceHandle == -1)
		return;

	if (!loop || !*loop)
	{
		loop = intro;
		issame = qtrue;
	}
	else if(intro && *intro && !strcmp(intro, loop))
		issame = qtrue;
	else
		issame = qfalse;

	// Copy the loop over
	Q_strncpyz( s_backgroundLoop, loop, sizeof( s_backgroundLoop ) );

	if(!issame)
	{
		// Open the intro and don't mind whether it succeeds.
		// The important part is the loop.
		intro_stream = S_CodecOpenStream(intro);
	}
	else
		intro_stream = NULL;

	mus_stream = S_CodecOpenStream(s_backgroundLoop);
	if(!mus_stream)
	{
		S_AL_CloseMusicFiles();
		S_AL_MusicSourceFree();
		return;
	}

	// Generate the musicBuffers
	if (!S_AL_GenBuffers(NUM_MUSIC_BUFFERS, musicBuffers, "music"))
	{
		S_AL_CloseMusicFiles();
		S_AL_MusicSourceFree();
		return;
	}

	musicPlaying = qtrue;
	S_AL_MusicPlay();
}

/*
=================
S_AL_MusicUpdate
=================
*/
static
void S_AL_MusicUpdate( void )
{
	int		numBuffers;
	ALint	state;

	if(!musicPlaying)
		return;

	qalGetSourcei( musicSource, AL_BUFFERS_PROCESSED, &numBuffers );
	while( numBuffers-- )
	{
		ALuint b;
		qalSourceUnqueueBuffers(musicSource, 1, &b);
		if(S_AL_MusicProcess(b))
			qalSourceQueueBuffers(musicSource, 1, &b);
		else if(!musicPlaying)
			return;
	}

	// Hitches can cause OpenAL to be starved of buffers when streaming.
	// If this happens, it will stop playback. This restarts the source if
	// it is no longer playing, and if there are buffers available
	qalGetSourcei( musicSource, AL_SOURCE_STATE, &state );
	qalGetSourcei( musicSource, AL_BUFFERS_QUEUED, &numBuffers );
	if( musicDrains && !numBuffers )
	{
		qalSourceStop(musicSource);
		qalSourcei(musicSource, AL_BUFFER, 0);
		S_AL_MusicPlay();
		return;
	}
	if( state == AL_STOPPED && numBuffers )
	{
		Com_DPrintf( S_COLOR_YELLOW "Restarted OpenAL music\n" );
		qalSourcePlay(musicSource);
	}

	// Set the gain property
	// WolfOSP: it follows s_volume too, as in the old sound system
	S_AL_StreamGain(musicSource, musicChannels, s_musicVolume->value);
}

/*
======================
S_StartStreamingSound
======================
*/
void S_AL_StartStreamingSound( const char *intro, const char *loop, int entnum, int channel, int attenuation ) {
	// FIXME: Stub
}

/*
======================
S_GetVoiceAmplitude
======================
*/
int S_AL_GetVoiceAmplitude( int entityNum ) {
	// FIXME: Stub
	return 0;
}

//===========================================================================


// Local state variables
static ALCdevice *alDevice;
static ALCcontext *alContext;

#ifdef USE_VOIP
static ALCdevice *alCaptureDevice;
static cvar_t *s_alCapture;
#endif

#if defined( _WIN32 ) && defined( _WIN64 )
#define ALDRIVER_DEFAULT "OpenAL64.dll"
#elif defined( _WIN32 )
#define ALDRIVER_DEFAULT "OpenAL32.dll"
#elif defined(__APPLE__)
#define ALDRIVER_DEFAULT "libopenal.dylib"
#elif defined(__OpenBSD__)
#define ALDRIVER_DEFAULT "libopenal.so"
#else
#define ALDRIVER_DEFAULT "libopenal.so.1"
#endif

/*
=================
S_AL_ClearSoundBuffer

WolfOSP: What has its source locked goes on: music, as in the old sound
system, films and voices to all. Their sources mustn't be deleted under them.
=================
*/
static
void S_AL_ClearSoundBuffer( void )
{
	S_AL_SrcShutup( );
}

/*
=================
S_AL_StopAllSounds
=================
*/
static
void S_AL_StopAllSounds( void )
{
	int i;
	S_AL_SrcShutup();
	S_AL_StopBackgroundTrack();
	for (i = 0; i < MAX_RAW_STREAMS; i++)
		S_AL_StreamDie(i);
	S_AL_SrcShutdown();
	S_AL_SrcInit();
}

/*
=================
S_AL_Respatialize
=================
*/
static
void S_AL_Respatialize( int entityNum, const vec3_t origin, vec3_t axis[3], int inwater )
{
	float		orientation[6];
	vec3_t	sorigin;

	VectorCopy( origin, sorigin );
	S_AL_SanitiseVector( sorigin );

	S_AL_SanitiseVector( axis[ 0 ] );
	S_AL_SanitiseVector( axis[ 1 ] );
	S_AL_SanitiseVector( axis[ 2 ] );

	orientation[0] = axis[0][0]; orientation[1] = axis[0][1]; orientation[2] = axis[0][2];
	orientation[3] = axis[2][0]; orientation[4] = axis[2][1]; orientation[5] = axis[2][2];

	lastListenerNumber = entityNum;
	VectorCopy( sorigin, lastListenerOrigin );
	lastListenerInside = entityNum >= 0 && entityNum < MAX_GENTITIES &&
			S_AL_HearingThroughEntity( entityNum, entityList[entityNum].origin );

	// Set OpenAL listener paramaters
	qalListenerfv(AL_POSITION, (ALfloat *)sorigin);
	qalListenerfv(AL_VELOCITY, vec3_origin);
	qalListenerfv(AL_ORIENTATION, orientation);
}

/*
=================
S_AL_Update
=================
*/
static
void S_AL_Update( void )
{
	int i;

	if(s_muted->modified)
	{
		// muted state changed. Let S_AL_Gain turn up all sources again.
		for(i = 0; i < srcCount; i++)
		{
			if(srcList[i].isActive)
				S_AL_Gain(srcList[i].alSource, srcList[i].scaleGain);
		}
		
		s_muted->modified = qfalse;
	}

	// Update SFX channels
	S_AL_SrcUpdate();

	// Update streams
	for (i = 0; i < MAX_RAW_STREAMS; i++)
		S_AL_StreamUpdate(i);
	S_AL_MusicUpdate();

	// Doppler
	if(s_doppler->modified)
	{
		s_alDopplerFactor->modified = qtrue;
		s_doppler->modified = qfalse;
	}

	// Doppler parameters
	if(s_alDopplerFactor->modified)
	{
		if(s_doppler->integer)
			qalDopplerFactor(s_alDopplerFactor->value);
		else
			qalDopplerFactor(0.0f);
		s_alDopplerFactor->modified = qfalse;
	}
	if(s_alDopplerSpeed->modified)
	{
		qalSpeedOfSound(s_alDopplerSpeed->value);
		s_alDopplerSpeed->modified = qfalse;
	}
}

/*
=================
S_AL_DisableSounds
=================
*/
static
void S_AL_DisableSounds( void )
{
	S_AL_StopAllSounds();
}

/*
=================
S_AL_DropChanged

WolfOSP: S_Base_DropChanged for OpenAL
=================
*/
static
void S_AL_DropChanged( void )
{
	int			i;
	alSfx_t		*curSfx;
	qboolean	stopped = qfalse;

	for(i = 0; i < numSfx; i++)
	{
		curSfx = &knownSfx[i];

		// player specific sounds are never directly loaded, and those that
		// couldn't be loaded share the default sound's buffer
		if(i == default_sfx || curSfx->filename[0] == '*' ||
			!(curSfx->inMemory || curSfx->isDefault || curSfx->isDefaultChecked) ||
			S_CodecPak(curSfx->filename) == curSfx->pak)
			continue;

		// a buffer can't be deleted while a source has it
		if(!stopped)
		{
			S_AL_StopAllSounds();
			stopped = qtrue;
		}

		Com_DPrintf("Sound %s now comes from another pk3\n", curSfx->filename);
		S_AL_BufferUnload(i);
		curSfx->isDefault = qfalse;
		curSfx->isDefaultChecked = qfalse;
	}
}

/*
=================
S_AL_BeginRegistration
=================
*/
static
void S_AL_BeginRegistration( void )
{
	if(!numSfx)
		S_AL_BufferInit();
	else
		S_AL_DropChanged();
}

/*
=================
S_AL_SoundList
=================
*/
static
void S_AL_SoundList( void )
{
}

#ifdef USE_VOIP
static
void S_AL_StartCapture( void )
{
	if (alCaptureDevice != NULL)
		qalcCaptureStart(alCaptureDevice);
}

static
int S_AL_AvailableCaptureSamples( void )
{
	int retval = 0;
	if (alCaptureDevice != NULL)
	{
		ALint samples = 0;
		qalcGetIntegerv(alCaptureDevice, ALC_CAPTURE_SAMPLES, sizeof (samples), &samples);
		retval = (int) samples;
	}
	return retval;
}

static
void S_AL_Capture( int samples, byte *data )
{
	if (alCaptureDevice != NULL)
		qalcCaptureSamples(alCaptureDevice, data, samples);
}

void S_AL_StopCapture( void )
{
	if (alCaptureDevice != NULL)
		qalcCaptureStop(alCaptureDevice);
}

void S_AL_MasterGain( float gain )
{
	qalListenerf(AL_GAIN, gain);
}
#endif


/*
=================
S_AL_OutputMode

WolfOSP: the speaker layout OpenAL plays to (ALC_SOFT_output_mode). One
other than the layout asked for is a problem: yellow
=================
*/
static void S_AL_OutputMode( char *buf, int size )
{
	ALCint mode = 0;
	const char *name;

	if( !qalcIsExtensionPresent( alDevice, "ALC_SOFT_output_mode" ) )
	{
		Q_strncpyz( buf, "speakers not reported (no ALC_SOFT_output_mode)", size );
		return;
	}

	qalcGetIntegerv( alDevice, ALC_OUTPUT_MODE_SOFT, 1, &mode );
	switch( mode )
	{
		case ALC_MONO_SOFT:         name = "mono"; break;
		case ALC_STEREO_BASIC_SOFT: name = "stereo"; break;
		case ALC_STEREO_UHJ_SOFT:   name = "stereo (UHJ)"; break;
		case ALC_STEREO_HRTF_SOFT:  name = "stereo (HRTF)"; break;
		case ALC_QUAD_SOFT:         name = "quad"; break;
		case ALC_SURROUND_5_1_SOFT: name = "5.1 surround"; break;
		case ALC_SURROUND_6_1_SOFT: name = "6.1 surround"; break;
		case ALC_SURROUND_7_1_SOFT: name = "7.1 surround"; break;
		default:                    name = "another layout (3D7.1, 7.1.4 or ambisonic)"; break;
	}

	if( alOutputModeAsked && mode != alOutputModeAsked )
		Com_sprintf( buf, size, S_COLOR_YELLOW "%s" S_COLOR_WHITE " (asked for %s)", name,
			alOutputModeAsked == ALC_STEREO_HRTF_SOFT ? "stereo with HRTF" : "stereo" );
	else
		Q_strncpyz( buf, name, size );
}

/*
=================
S_AL_HrtfState

WolfOSP: whether OpenAL filters the sound through HRTF (ALC_SOFT_HRTF)
=================
*/
static void S_AL_HrtfState( char *buf, int size )
{
	ALCint status = ALC_HRTF_DISABLED_SOFT;
	const char *state;

	if( !qalcIsExtensionPresent( alDevice, "ALC_SOFT_HRTF" ) )
	{
		Q_strncpyz( buf, "not reported (no ALC_SOFT_HRTF)", size );
		return;
	}

	qalcGetIntegerv( alDevice, ALC_HRTF_STATUS_SOFT, 1, &status );
	switch( status )
	{
		case ALC_HRTF_ENABLED_SOFT:             state = "on"; break;
		case ALC_HRTF_REQUIRED_SOFT:            state = "on (OpenAL's configuration)"; break;
		case ALC_HRTF_HEADPHONES_DETECTED_SOFT: state = "on (headphones)"; break;
		case ALC_HRTF_DENIED_SOFT:              state = "off (OpenAL's configuration)"; break;
		case ALC_HRTF_UNSUPPORTED_FORMAT_SOFT:  state = "off (the output is not stereo, or no HRTF data)"; break;
		default:                                state = "off"; break;
	}

	if( status == ALC_HRTF_ENABLED_SOFT || status == ALC_HRTF_REQUIRED_SOFT ||
		status == ALC_HRTF_HEADPHONES_DETECTED_SOFT )
		Com_sprintf( buf, size, "%s, %s", state, qalcGetString( alDevice, ALC_HRTF_SPECIFIER_SOFT ) );
	else
		Q_strncpyz( buf, state, size );
}

/*
=================
S_AL_PrintOutput

WolfOSP: what OpenAL plays through: its rate, speaker layout and HRTF
=================
*/
static void S_AL_PrintOutput( qboolean full )
{
	ALCint rate = 0;
	char mode[128], hrtf[128];

	qalcGetIntegerv( alDevice, ALC_FREQUENCY, 1, &rate );
	S_AL_OutputMode( mode, sizeof( mode ) );
	S_AL_HrtfState( hrtf, sizeof( hrtf ) );

	if( !full )
	{
		Com_Printf( "OpenAL output: %d Hz, %s; HRTF %s (s_alStereo %d, s_alHrtf %d)\n",
			rate, mode, hrtf, s_alStereo->integer, s_alHrtf->integer );
		return;
	}

	Com_Printf( "  Output:         %d Hz, %s (s_alStereo %d)\n", rate, mode, s_alStereo->integer );

	if( qalIsExtensionPresent( "AL_SOFT_source_resampler" ) )
	{
		const ALchar *(AL_APIENTRY *getStringi)( ALenum pname, ALsizei index );
		ALint defaultResampler = qalGetInteger( AL_DEFAULT_RESAMPLER_SOFT );

		getStringi = qalGetProcAddress( "alGetStringiSOFT" );
		if( getStringi && alResampler >= 0 && alResampler != defaultResampler )
			Com_Printf( "  Resampler:      %s (OpenAL's default: %s)\n",
				getStringi( AL_RESAMPLER_NAME_SOFT, alResampler ),
				getStringi( AL_RESAMPLER_NAME_SOFT, defaultResampler ) );
		else if( getStringi )
			Com_Printf( "  Resampler:      %s\n", getStringi( AL_RESAMPLER_NAME_SOFT, defaultResampler ) );
	}
	else
		Com_Printf( "  Resampler:      not reported (no AL_SOFT_source_resampler)\n" );

	Com_Printf( "  HRTF:           %s (s_alHrtf %d)\n", hrtf, s_alHrtf->integer );
}

/*
=================
S_AL_SoundInfo
=================
*/
static void S_AL_SoundInfo(void)
{
	Com_Printf( "OpenAL info:\n" );
	Com_Printf( "  Vendor:         %s\n", qalGetString( AL_VENDOR ) );
	Com_Printf( "  Version:        %s\n", qalGetString( AL_VERSION ) );
	Com_Printf( "  Renderer:       %s\n", qalGetString( AL_RENDERER ) );
	Com_Printf( "  AL Extensions:  %s\n", qalGetString( AL_EXTENSIONS ) );
	Com_Printf( "  ALC Extensions: %s\n", qalcGetString( alDevice, ALC_EXTENSIONS ) );
	S_AL_PrintOutput( qtrue );

	if(enumeration_all_ext)
		Com_Printf("  Device:         %s\n", qalcGetString(alDevice, ALC_ALL_DEVICES_SPECIFIER));
	else if(enumeration_ext)
		Com_Printf("  Device:         %s\n", qalcGetString(alDevice, ALC_DEVICE_SPECIFIER));

	if(enumeration_all_ext || enumeration_ext)
		Com_Printf("  Available Devices:\n%s", s_alAvailableDevices->string);

#ifdef USE_VOIP
	if(capture_ext)
	{
#ifdef __APPLE__
		Com_Printf("  Input Device:   %s\n", qalcGetString(alCaptureDevice, ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER));
#else
		Com_Printf("  Input Device:   %s\n", qalcGetString(alCaptureDevice, ALC_CAPTURE_DEVICE_SPECIFIER));
#endif
		Com_Printf("  Available Input Devices:\n%s", s_alAvailableInputDevices->string);
	}
#endif
}



/*
=================
S_AL_Shutdown
=================
*/
static
void S_AL_Shutdown( void )
{
	// Shut down everything
	int i;
	for (i = 0; i < MAX_RAW_STREAMS; i++)
		S_AL_StreamDie(i);
	S_AL_StopBackgroundTrack( );
	S_AL_SrcShutdown( );
	S_AL_BufferShutdown( );

	qalcDestroyContext(alContext);
	qalcCloseDevice(alDevice);

#ifdef USE_VOIP
	if (alCaptureDevice != NULL) {
		qalcCaptureStop(alCaptureDevice);
		qalcCaptureCloseDevice(alCaptureDevice);
		alCaptureDevice = NULL;
		Com_Printf( "OpenAL capture device closed.\n" );
	}
#endif

	for (i = 0; i < MAX_RAW_STREAMS; i++) {
		streamSourceHandles[i] = -1;
		streamPlaying[i] = qfalse;
		streamSources[i] = 0;
	}

	QAL_Shutdown();
}

#endif

/*
=================
S_AL_Init
=================
*/
qboolean S_AL_Init( soundInterface_t *si )
{
#ifdef USE_OPENAL
	const char* device = NULL;
	const char* inputdevice = NULL;
	int i;

	if( !si ) {
		return qfalse;
	}

	for (i = 0; i < MAX_RAW_STREAMS; i++) {
		streamSourceHandles[i] = -1;
		streamPlaying[i] = qfalse;
		streamSources[i] = 0;
		streamNumBuffers[i] = 0;
		streamBufIndex[i] = 0;
	}

	// New console variables
	s_alPrecache = Cvar_Get( "s_alPrecache", "1", CVAR_ARCHIVE );
	s_alGain = Cvar_Get( "s_alGain", "1.0", CVAR_ARCHIVE );
	s_alSources = Cvar_Get( "s_alSources", "128", CVAR_ARCHIVE );
	s_alDopplerFactor = Cvar_Get( "s_alDopplerFactor", "1.0", CVAR_ARCHIVE );
	s_alDopplerSpeed = Cvar_Get( "s_alDopplerSpeed", "9000", CVAR_ARCHIVE );

	s_alDriver = Cvar_Get( "s_alDriver", ALDRIVER_DEFAULT, CVAR_LATCH | CVAR_PROTECTED );

	s_alInputDevice = Cvar_Get( "s_alInputDevice", "", CVAR_ARCHIVE | CVAR_LATCH );
	s_alDevice = Cvar_Get("s_alDevice", "", CVAR_ARCHIVE | CVAR_LATCH);
	s_alHrtf = Cvar_Get("s_alHrtf", "0", CVAR_ARCHIVE | CVAR_LATCH);
	s_alStereo = Cvar_Get("s_alStereo", "1", CVAR_ARCHIVE | CVAR_LATCH);

	// WolfOSP: a file in the system's or the game's folders only, as cl_renderer:
	// a menu from a server's pk3 can set it with a console command
	if ( strpbrk( s_alDriver->string, "/\\:" ) ) {
		Com_Printf( S_COLOR_YELLOW "s_alDriver has a path in its name: using \"%s\"\n", ALDRIVER_DEFAULT );
		Cvar_Set( "s_alDriver", ALDRIVER_DEFAULT );
	}

	// Load QAL
	if( !QAL_Init( s_alDriver->string ) )
 	{
#if defined( _WIN32 )
		if( !QAL_Init( Q_stricmp( s_alDriver->string, ALDRIVER_DEFAULT ) ? ALDRIVER_DEFAULT : "OpenAL64.dll" ) ) {
#elif defined ( __APPLE__ )
		if( !QAL_Init( Q_stricmp( s_alDriver->string, ALDRIVER_DEFAULT ) ? ALDRIVER_DEFAULT : "/System/Library/Frameworks/OpenAL.framework/OpenAL" ) ) {
#else
		if( !Q_stricmp( s_alDriver->string, ALDRIVER_DEFAULT ) || !QAL_Init( ALDRIVER_DEFAULT ) ) {
#endif
			return qfalse;
		}
 	}

	device = s_alDevice->string;
	if(device && !*device)
		device = NULL;

	inputdevice = s_alInputDevice->string;
	if(inputdevice && !*inputdevice)
		inputdevice = NULL;


	// Device enumeration support
	enumeration_all_ext = qalcIsExtensionPresent(NULL, "ALC_ENUMERATE_ALL_EXT");
	enumeration_ext = qalcIsExtensionPresent(NULL, "ALC_ENUMERATION_EXT");

	if(enumeration_ext || enumeration_all_ext)
	{
		char devicenames[16384] = "";
		const char *devicelist;
#ifdef _WIN32
		const char *defaultdevice;
#endif
		int curlen;

		// get all available devices + the default device name.
		if(enumeration_all_ext)
		{
			devicelist = qalcGetString(NULL, ALC_ALL_DEVICES_SPECIFIER);
#ifdef _WIN32
			defaultdevice = qalcGetString(NULL, ALC_DEFAULT_ALL_DEVICES_SPECIFIER);
#endif
		}
		else
		{
			// We don't have ALC_ENUMERATE_ALL_EXT but normal enumeration.
			devicelist = qalcGetString(NULL, ALC_DEVICE_SPECIFIER);
#ifdef _WIN32
			defaultdevice = qalcGetString(NULL, ALC_DEFAULT_DEVICE_SPECIFIER);
#endif
			enumeration_ext = qtrue;
		}

#ifdef _WIN32
		// check whether the default device is generic hardware. If it is, change to
		// Generic Software as that one works more reliably with various sound systems.
		// If it's not, use OpenAL's default selection as we don't want to ignore
		// native hardware acceleration.
		if(!device && defaultdevice && !strcmp(defaultdevice, "Generic Hardware"))
			device = "Generic Software";
#endif

		// dump a list of available devices to a cvar for the user to see.

		if(devicelist)
		{
			while((curlen = strlen(devicelist)))
			{
				Q_strcat(devicenames, sizeof(devicenames), devicelist);
				Q_strcat(devicenames, sizeof(devicenames), "\n");

				devicelist += curlen + 1;
			}
		}

		s_alAvailableDevices = Cvar_Get("s_alAvailableDevices", devicenames, CVAR_ROM | CVAR_NORESTART);
	}

	alDevice = qalcOpenDevice(device);
	if( !alDevice && device )
	{
		Com_Printf( "Failed to open OpenAL device '%s', trying default.\n", device );
		alDevice = qalcOpenDevice(NULL);
	}

	if( !alDevice )
	{
		QAL_Shutdown( );
		Com_Printf( "Failed to open OpenAL device.\n" );
		return qfalse;
	}

	// Create OpenAL context
	// WolfOSP: OpenAL Soft filters every sound through a model of a head
	// (HRTF) when the system says the player has headphones: only when asked.
	// And it plays to the speaker layout the system reports: 5.1 or 7.1 also
	// for headsets whose drivers make stereo of that again (the likely cause
	// of players hearing worse sound than through SDL). Plain stereo, as SDL
	// plays, unless s_alStereo 0 (5.1 or 7.1 speakers). OpenAL Soft up to
	// 1.22 lets a player's alsoft.ini (hrtf, channels, stereo-encoding)
	// decide over this request; newer ones follow the request.
	{
		ALCint attributes[5];
		int numAttributes = 0;

		alOutputModeAsked = 0;
		if( qalcIsExtensionPresent( alDevice, "ALC_SOFT_HRTF" ) )
		{
			attributes[numAttributes++] = ALC_HRTF_SOFT;
			attributes[numAttributes++] = s_alHrtf->integer ? ALC_TRUE : ALC_FALSE;
		}
		if( qalcIsExtensionPresent( alDevice, "ALC_SOFT_output_mode" ) &&
			( s_alStereo->integer || s_alHrtf->integer ) )
		{
			alOutputModeAsked = s_alHrtf->integer ? ALC_STEREO_HRTF_SOFT : ALC_STEREO_BASIC_SOFT;
			attributes[numAttributes++] = ALC_OUTPUT_MODE_SOFT;
			attributes[numAttributes++] = alOutputModeAsked;
		}
		attributes[numAttributes] = 0;

		alContext = qalcCreateContext( alDevice, numAttributes ? attributes : NULL );
	}
	if( !alContext )
	{
		qalcCloseDevice( alDevice );
		QAL_Shutdown( );
		Com_Printf( "Failed to create OpenAL context.\n" );
		return qfalse;
	}
	qalcMakeContextCurrent( alContext );
	S_AL_PrintOutput( qfalse );

	// Initialize sources, buffers, music
	S_AL_BufferInit( );
	S_AL_SrcInit( );

	// Print this for informational purposes
	Com_Printf( "Allocated %d sources.\n", srcCount);

	// Set up OpenAL parameters (doppler, etc)
	qalDistanceModel(AL_LINEAR_DISTANCE_CLAMPED);	// WolfOSP: as the old sound system fades, see S_AL_SrcRange
	qalDopplerFactor( s_doppler->integer ? s_alDopplerFactor->value : 0.0f );
	qalSpeedOfSound( s_alDopplerSpeed->value );

#ifdef USE_VOIP
	// !!! FIXME: some of these alcCaptureOpenDevice() values should be cvars.
	// !!! FIXME: add support for capture device enumeration.
	// !!! FIXME: add some better error reporting.
	s_alCapture = Cvar_Get( "s_alCapture", "1", CVAR_ARCHIVE | CVAR_LATCH );
	if (!s_alCapture->integer)
	{
		Com_Printf("OpenAL capture support disabled by user ('+set s_alCapture 1' to enable)\n");
	}
#if USE_MUMBLE
	else if (cl_useMumble->integer)
	{
		Com_Printf("OpenAL capture support disabled for Mumble support\n");
	}
#endif
	else
	{
#ifdef __APPLE__
		// !!! FIXME: Apple has a 1.1-compliant OpenAL, which includes
		// !!! FIXME:  capture support, but they don't list it in the
		// !!! FIXME:  extension string. We need to check the version string,
		// !!! FIXME:  then the extension string, but that's too much trouble,
		// !!! FIXME:  so we'll just check the function pointer for now.
		if (qalcCaptureOpenDevice == NULL)
#else
		if (!qalcIsExtensionPresent(NULL, "ALC_EXT_capture"))
#endif
		{
			Com_Printf("No ALC_EXT_capture support, can't record audio.\n");
		}
		else
		{
			char inputdevicenames[16384] = "";
			const char *inputdevicelist;
			const char *defaultinputdevice;
			int curlen;

			capture_ext = qtrue;

			// get all available input devices + the default input device name.
			inputdevicelist = qalcGetString(NULL, ALC_CAPTURE_DEVICE_SPECIFIER);
			defaultinputdevice = qalcGetString(NULL, ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER);

			// dump a list of available devices to a cvar for the user to see.
			if (inputdevicelist)
			{
				while((curlen = strlen(inputdevicelist)))
				{
					Q_strcat(inputdevicenames, sizeof(inputdevicenames), inputdevicelist);
					Q_strcat(inputdevicenames, sizeof(inputdevicenames), "\n");
					inputdevicelist += curlen + 1;
				}
			}

			s_alAvailableInputDevices = Cvar_Get("s_alAvailableInputDevices", inputdevicenames, CVAR_ROM | CVAR_NORESTART);

			Com_Printf("OpenAL default capture device is '%s'\n", defaultinputdevice ? defaultinputdevice : "none");
			alCaptureDevice = qalcCaptureOpenDevice(inputdevice, 48000, AL_FORMAT_MONO16, VOIP_MAX_PACKET_SAMPLES*4);
			if( !alCaptureDevice && inputdevice )
			{
				Com_Printf( "Failed to open OpenAL Input device '%s', trying default.\n", inputdevice );
				alCaptureDevice = qalcCaptureOpenDevice(NULL, 48000, AL_FORMAT_MONO16, VOIP_MAX_PACKET_SAMPLES*4);
			}
			Com_Printf( "OpenAL capture device %s.\n",
				    (alCaptureDevice == NULL) ? "failed to open" : "opened");
		}
	}
#endif

	si->Shutdown = S_AL_Shutdown;
	si->StartSound = S_AL_StartSound;
	si->StartSoundEx = S_AL_StartSoundEx;
	si->StartLocalSound = S_AL_StartLocalSound;
	si->StartBackgroundTrack = S_AL_StartBackgroundTrack;
	si->StopBackgroundTrack = S_AL_StopBackgroundTrack;
	si->StartStreamingSound = S_AL_StartStreamingSound;
	si->GetVoiceAmplitude = S_AL_GetVoiceAmplitude;
	si->RawSamples = S_AL_RawSamples;
	si->StopAllSounds = S_AL_StopAllSounds;
	si->ClearLoopingSounds = S_AL_ClearLoopingSounds;
	si->AddLoopingSound = S_AL_AddLoopingSound;
	si->AddRealLoopingSound = S_AL_AddRealLoopingSound;
	si->StopLoopingSound = S_AL_StopLoopingSound;
	si->Respatialize = S_AL_Respatialize;
	si->UpdateEntityPosition = S_AL_UpdateEntityPosition;
	si->Update = S_AL_Update;
	si->DisableSounds = S_AL_DisableSounds;
	si->BeginRegistration = S_AL_BeginRegistration;
	si->RegisterSound = S_AL_RegisterSound;
	si->ClearSoundBuffer = S_AL_ClearSoundBuffer;
	si->SoundInfo = S_AL_SoundInfo;
	si->SoundList = S_AL_SoundList;

#ifdef USE_VOIP
	si->StartCapture = S_AL_StartCapture;
	si->AvailableCaptureSamples = S_AL_AvailableCaptureSamples;
	si->Capture = S_AL_Capture;
	si->StopCapture = S_AL_StopCapture;
	si->MasterGain = S_AL_MasterGain;
#endif

	return qtrue;
#else
	return qfalse;
#endif
}


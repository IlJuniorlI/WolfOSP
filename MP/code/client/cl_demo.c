/*
===========================================================================
WolfOSP: pause, jumps and a timeline for demos

A demo can only be read forwards: each snapshot is the difference to one
before it. A cgame made for it (OSP's) asks for the demo player as it loads
(CG_DEMO, cg_public.h). The whole demo is then read once, with the same
functions that read it to play it, and every few seconds of it a restart
point is kept: the place in the file, and what the messages after it build
on. The kills, documents and round starts and ends found on the way are the
marks of the timeline.

A jump puts the last point before the wanted time back and reads on from
there. The messages, the clock and everything else are those of the normal
player, so what comes after a jump is what always came, and video, timedemo
and slow motion work as ever.

The cgame can't go back in time either: it has effects, sounds, statistics
and windows of the moment before the jump. So the engine keeps the cgame's
memory as it was after loading, puts it back at a jump, and then hands the
cgame the config strings and scores of the new moment (CG_DEMO_SYNC), as if
a demo had started there.

Without such a cgame, or with cl_demoPlayer 0, nothing of this runs. Nor does
it in a live game: every way in here asks first whether a demo plays.

The idea is from CNQ3's new demo player, by Gian 'myT' Schellenbaum, which
WolfPro, by snappas (https://github.com/snappas/WolfPro), brought to RtCW:
to read the whole demo ahead, keep its states to jump to, end at an error in
it without ending the game, tell the cgame what changed with a jump, and
give it the kills to jump to.
===========================================================================
*/

#include "client.h"

static cvar_t *cl_demoPlayer;

#define DEMO_POINT_TIME     4000        // ms between restart points, at first
#define DEMO_POINT_MEMORY   ( 24 << 20 ) // when they take more, every other one goes
#define DEMO_MAX_SEGMENTS   64
#define DEMO_MAX_MARKS      16384
#define DEMO_MAX_LENGTH     0x70000000
#define DEMO_END            1000        // no jump goes closer to the end than this
#define DEMO_PAGE           4096

// a part of the demo with one gamestate: a map
typedef struct {
	int offset;             // of the gamestate's message in the file
	int time;               // when it starts, in ms of the demo
	int firstTime;          // the server times of its first and last snapshot
	int lastTime;
	int commandNum;         // the gamestate's server command number
	gameState_t *gameState; // the config strings, as the gamestate has them
} demoSegment_t;

// a place to read on from
typedef struct {
	int segment;
	int serverTime;
	int offset;             // of the next message in the file
	int size;
	byte *data;             // see DemoWritePoint
} demoPoint_t;

static struct {
	// what is known of the demo, from the first DemoScan until it is closed
	demoSegment_t segments[DEMO_MAX_SEGMENTS];
	int numSegments;
	int length;
	demoPoint_t *points;
	int numPoints, maxPoints;
	int pointTime;          // ms between them
	int pointMemory;
	demoMark_t *marks;
	int numMarks, maxMarks;

	// reading ahead
	qboolean reading;       // a scan or a jump, not playing
	qboolean scanning;
	int offset;             // of the message being looked at; after a scan, where it ended
	qboolean bigString;     // "bcs0" came, and "bcs2" not yet: CL_GetServerCommand has a part of a config string
	int roundState;
	int seenKill[MAX_GENTITIES];    // the scanned snapshot that last had this kill's entity
	int numSnapshots;

	// writing and reading a point
	byte *buffer;
	int bufferSize, bufferMax;
	const byte *in;

	// the last server command of these names: they don't come in the config strings
	char keptNames[DEMO_MAX_KEPT][16];
	char kept[DEMO_MAX_KEPT][MAX_STRING_CHARS];
	int numKept;
	entityState_t players[MAX_CLIENTS];     // where they were last. Zeros: not on this map yet

	// the cgame
	qboolean open;          // it can be sent through the demo
	int segment;            // the one it plays
	demoRange_t ranges[DEMO_MAX_RANGES];
	int numRanges;
	byte **pages;           // its memory after loading: NULL for a page of zeros
	int numPages;
	gameState_t gameState;  // the config strings it loaded with

	qboolean paused;
	qboolean seek;          // jump to seekTime in the next frame
	int seekTime;
	qboolean hold;          // show the time of the last frame again
	qboolean jumped;        // the cgame hasn't heard of the last jump yet
	qboolean restored;      // it has, in this frame
	gameState_t oldGameState;   // the config strings from before it
	int messageNum;         // the snapshot to go on with at the new time
	int commandNum;         // and the last command by then
	int jumpTime;           // that time, as the server's
	int syncIndex;
} demo;

static const byte demoZeros[DEMO_PAGE];

/*
====================
CL_DemoReading

Whether a demo is only looked through: a gamestate loads no map then, and
voice chat isn't played
====================
*/
qboolean CL_DemoReading( void ) {
	return demo.reading;
}

/*
====================
DemoAlloc

The hunk is the map's, and what is kept of a demo stays for all its maps
====================
*/
static void *DemoAlloc( void *old, int size ) {
	void *p = realloc( old, size );

	if ( !p ) {
		Com_Error( ERR_DROP, "No memory for the demo player" );
	}
	return p;
}

/*
====================
DemoString
====================
*/
static const char *DemoString( const gameState_t *gs, int index ) {
	return gs->stringData + gs->stringOffsets[index];
}

/*
====================
DemoRoundState
====================
*/
static int DemoRoundState( void ) {
	return atoi( Info_ValueForKey( DemoString( &cl.gameState, CS_WOLFINFO ), "gamestate" ) );
}

/*
=============================================================================

RESTART POINTS

A point is written as bytes: the numbers of the last message and commands,
the kept commands, the config strings that differ from the gamestate's, the
snapshots that the next messages may be a difference to, and the players as
they were last. Of those only what differs from the one before is written.

=============================================================================
*/

/*
====================
DemoWrite
====================
*/
static void DemoWrite( const void *data, int size ) {
	if ( demo.bufferSize + size > demo.bufferMax ) {
		int max = ( demo.bufferSize + size ) * 2 + 65536;

		demo.buffer = DemoAlloc( demo.buffer, max );
		demo.bufferMax = max;
	}
	memcpy( demo.buffer + demo.bufferSize, data, size );
	demo.bufferSize += size;
}

static void DemoWriteInt( int value ) {
	DemoWrite( &value, sizeof( value ) );
}

static void DemoWriteString( const char *s ) {
	DemoWrite( s, strlen( s ) + 1 );
}

/*
====================
DemoRead
====================
*/
static void DemoRead( void *data, int size ) {
	memcpy( data, demo.in, size );
	demo.in += size;
}

static int DemoReadInt( void ) {
	int value;

	DemoRead( &value, sizeof( value ) );
	return value;
}

static const char *DemoReadString( void ) {
	const char *s = (const char *)demo.in;

	demo.in += strlen( s ) + 1;
	return s;
}

/*
====================
DemoWriteDelta

The words of to that differ from from's: a byte with the number of equal
words, one with the number of others after them, and those; 0 0 ends it.
from is then the same as to
====================
*/
static void DemoWriteDelta( void *from, const void *to, int size ) {
	int *old = from;
	const int *new = to;
	int i = 0, words = size / sizeof( int );
	byte run[2];

	while ( 1 ) {
		int start = i;

		while ( i < words && i - start < 255 && old[i] == new[i] ) {
			i++;
		}
		if ( i == words ) {
			break;
		}
		run[0] = i - start;
		for ( start = i ; i < words && i - start < 255 && old[i] != new[i] ; i++ ) {
			old[i] = new[i];
		}
		run[1] = i - start;
		DemoWrite( run, 2 );
		DemoWrite( new + start, run[1] * sizeof( int ) );
	}
	run[0] = run[1] = 0;
	DemoWrite( run, 2 );
}

/*
====================
DemoReadDelta
====================
*/
static void DemoReadDelta( void *state ) {
	int *out = state;
	byte run[2];

	while ( 1 ) {
		DemoRead( run, 2 );
		if ( !run[0] && !run[1] ) {
			return;
		}
		out += run[0];
		DemoRead( out, run[1] * sizeof( int ) );
		out += run[1];
	}
}

/*
====================
DemoSnapshotKept

Whether a snapshot of the last ones can be used, by the cgame or by the
next message (CL_ParseSnapshot)
====================
*/
static qboolean DemoSnapshotKept( const clSnapshot_t *snap ) {
	return snap->valid && cl.snap.messageNum - snap->messageNum < PACKET_BACKUP
		   && cl.parseEntitiesNum - snap->parseEntitiesNum <= MAX_PARSE_ENTITIES - MAX_SNAPSHOT_ENTITIES;
}

// the entities as the snapshot before had them, while a point is written or
// read: at first those the gamestate has
static entityState_t demoEntities[MAX_GENTITIES];

/*
====================
DemoWritePoint
====================
*/
static void DemoWritePoint( const demoSegment_t *seg ) {
	static clSnapshot_t old;
	int i, j;

	demo.bufferSize = 0;
	DemoWriteInt( clc.serverMessageSequence );
	DemoWriteInt( clc.serverCommandSequence );
	DemoWriteInt( cl.parseEntitiesNum );

	for ( i = 0 ; i < demo.numKept ; i++ ) {
		DemoWriteString( demo.kept[i] );
	}

	for ( i = 0 ; i < MAX_CONFIGSTRINGS ; i++ ) {
		const char *s = DemoString( &cl.gameState, i );

		if ( strcmp( s, DemoString( seg->gameState, i ) ) ) {
			DemoWriteInt( i );
			DemoWriteString( s );
		}
	}
	DemoWriteInt( -1 );

	memset( &old, 0, sizeof( old ) );
	memcpy( demoEntities, cl.entityBaselines, sizeof( demoEntities ) );

	for ( i = PACKET_BACKUP - 1 ; i >= 0 ; i-- ) {
		const clSnapshot_t *snap = &cl.snapshots[( cl.snap.messageNum - i ) & PACKET_MASK];

		if ( snap->messageNum != cl.snap.messageNum - i || !DemoSnapshotKept( snap ) ) {
			continue;
		}
		DemoWriteInt( snap->messageNum );
		DemoWriteDelta( &old, snap, sizeof( old ) );
		for ( j = 0 ; j < snap->numEntities ; j++ ) {
			const entityState_t *es = &cl.parseEntities[( snap->parseEntitiesNum + j ) & ( MAX_PARSE_ENTITIES - 1 )];
			entityState_t *from = &demoEntities[es->number];
			unsigned short number = es->number;

			if ( memcmp( from, es, sizeof( *es ) ) ) {
				number |= 0x8000;
			}
			DemoWrite( &number, sizeof( number ) );
			if ( number & 0x8000 ) {
				DemoWriteDelta( from, es, sizeof( *es ) );
			}
		}
	}
	DemoWriteInt( -1 );

	for ( i = 0 ; i < MAX_CLIENTS ; i++ ) {
		DemoWriteDelta( &demoEntities[i], &demo.players[i], sizeof( demo.players[i] ) );
	}
}

/*
====================
DemoReadPoint

Puts cl and clc back to where the point was written
====================
*/
static void DemoReadPoint( const demoPoint_t *point ) {
	static clSnapshot_t old;
	const demoSegment_t *seg = &demo.segments[point->segment];
	const char *changed[MAX_CONFIGSTRINGS];
	const char *s;
	int i, len;

	demo.in = point->data;
	clc.serverMessageSequence = DemoReadInt();
	clc.serverCommandSequence = clc.lastExecutedServerCommand = DemoReadInt();
	cl.parseEntitiesNum = DemoReadInt();
	clc.gamestateCommandSequence = seg->commandNum;
	memset( clc.serverCommands, 0, sizeof( clc.serverCommands ) );

	for ( i = 0 ; i < demo.numKept ; i++ ) {
		Q_strncpyz( demo.kept[i], DemoReadString(), sizeof( demo.kept[i] ) );
	}

	// the config strings, one after the other as CL_ConfigstringModified has them
	memset( changed, 0, sizeof( changed ) );
	while ( ( i = DemoReadInt() ) >= 0 ) {
		changed[i] = DemoReadString();
	}
	memset( &cl.gameState, 0, sizeof( cl.gameState ) );
	cl.gameState.dataCount = 1;
	for ( i = 0 ; i < MAX_CONFIGSTRINGS ; i++ ) {
		s = changed[i] ? changed[i] : DemoString( seg->gameState, i );
		if ( !*s ) {
			continue;
		}
		len = strlen( s ) + 1;
		if ( cl.gameState.dataCount + len > MAX_GAMESTATE_CHARS ) {
			Com_Error( ERR_DROP, "MAX_GAMESTATE_CHARS exceeded" );
		}
		cl.gameState.stringOffsets[i] = cl.gameState.dataCount;
		memcpy( cl.gameState.stringData + cl.gameState.dataCount, s, len );
		cl.gameState.dataCount += len;
	}

	for ( i = 0 ; i < PACKET_BACKUP ; i++ ) {
		cl.snapshots[i].valid = qfalse;
	}
	memset( &old, 0, sizeof( old ) );
	memcpy( demoEntities, cl.entityBaselines, sizeof( demoEntities ) );

	while ( ( i = DemoReadInt() ) >= 0 ) {
		DemoReadDelta( &old );
		cl.snapshots[i & PACKET_MASK] = old;
		for ( i = 0 ; i < old.numEntities ; i++ ) {
			unsigned short number;

			DemoRead( &number, sizeof( number ) );
			if ( number & 0x8000 ) {
				number &= ~0x8000;
				DemoReadDelta( &demoEntities[number] );
			}
			cl.parseEntities[( old.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )] = demoEntities[number];
		}
	}
	cl.snap = old;      // the last one is the point's own

	for ( i = 0 ; i < MAX_CLIENTS ; i++ ) {
		DemoReadDelta( &demoEntities[i] );
		demo.players[i] = demoEntities[i];
	}
}

/*
====================
DemoThinPoints

Too much memory: every other point goes, but none that is the first of its
segment
====================
*/
static void DemoThinPoints( void ) {
	int i, n = 0;

	for ( i = 0 ; i < demo.numPoints ; i++ ) {
		demoPoint_t *point = &demo.points[i];

		if ( ( i & 1 ) && point->segment == demo.points[i - 1].segment ) {
			demo.pointMemory -= point->size;
			free( point->data );
		} else {
			demo.points[n++] = *point;
		}
	}
	demo.numPoints = n;
	if ( demo.pointTime < DEMO_MAX_LENGTH / 2 ) {
		demo.pointTime *= 2;
	}
}

/*
====================
DemoAddPoint

After a snapshot's message
====================
*/
static void DemoAddPoint( void ) {
	demoPoint_t *point;
	byte *data;

	if ( !DemoSnapshotKept( &cl.snap ) ) {
		return;     // a made-up one
	}
	if ( demo.numPoints == demo.maxPoints ) {
		demo.points = DemoAlloc( demo.points, ( demo.maxPoints + 256 ) * sizeof( *point ) );
		demo.maxPoints += 256;
	}

	DemoWritePoint( &demo.segments[demo.numSegments - 1] );
	data = DemoAlloc( NULL, demo.bufferSize );
	memcpy( data, demo.buffer, demo.bufferSize );

	point = &demo.points[demo.numPoints++];
	point->segment = demo.numSegments - 1;
	point->serverTime = cl.snap.serverTime;
	point->offset = demo.offset;
	point->size = demo.bufferSize;
	point->data = data;

	demo.pointMemory += point->size;
	if ( demo.pointMemory > DEMO_POINT_MEMORY ) {
		DemoThinPoints();
	}
}

/*
=============================================================================

LOOKING THROUGH THE DEMO

=============================================================================
*/

/*
====================
DemoAddMark
====================
*/
static void DemoAddMark( int type, int team, int client, int victim ) {
	const demoSegment_t *seg = &demo.segments[demo.numSegments - 1];
	demoMark_t *mark;

	if ( demo.numMarks == demo.maxMarks ) {
		int max = demo.maxMarks + 1024;
		demoMark_t *marks;

		if ( max > DEMO_MAX_MARKS || !( marks = realloc( demo.marks, max * sizeof( *marks ) ) ) ) {
			return;
		}
		demo.marks = marks;
		demo.maxMarks = max;
	}
	mark = &demo.marks[demo.numMarks++];
	mark->time = seg->time + cl.snap.serverTime - seg->firstTime;
	mark->type = type;
	mark->team = team;
	mark->client = client;
	mark->victim = victim;
}

/*
====================
DemoTeam
====================
*/
static int DemoTeam( int clientNum ) {
	return atoi( Info_ValueForKey( DemoString( &cl.gameState, CS_PLAYERS + clientNum ), "t" ) );
}

/*
====================
DemoFindKills

The kills that are new in this snapshot. A kill is an entity of its own that
stays for some snapshots
====================
*/
static void DemoFindKills( void ) {
	int i, count = MIN( cl.snap.numEntities, MAX_ENTITIES_IN_SNAPSHOT );

	demo.numSnapshots++;
	for ( i = 0 ; i < count ; i++ ) {
		const entityState_t *es = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];
		int victim, attacker, seen;

		if ( es->eType != ET_EVENTS + EV_OBITUARY ) {
			continue;
		}
		seen = demo.seenKill[es->number];
		demo.seenKill[es->number] = demo.numSnapshots;
		victim = es->otherEntityNum;
		attacker = es->otherEntityNum2;
		if ( ( seen && seen >= demo.numSnapshots - 1 ) || (unsigned)victim >= MAX_CLIENTS ) {
			continue;
		}
		if ( (unsigned)attacker >= MAX_CLIENTS || attacker == victim ) {
			DemoAddMark( DEMO_MARK_DEATH, DemoTeam( victim ), -1, victim );
		} else {
			DemoAddMark( DemoTeam( attacker ) == DemoTeam( victim ) ? DEMO_MARK_TEAMKILL : DEMO_MARK_KILL,
						 DemoTeam( attacker ), attacker, victim );
		}
	}
}

/*
====================
DemoFindRound

A round starts or ends with the state in CS_WOLFINFO
====================
*/
static void DemoFindRound( void ) {
	int state = DemoRoundState();

	if ( state == demo.roundState ) {
		return;
	}
	if ( state == GS_PLAYING ) {
		DemoAddMark( DEMO_MARK_ROUND_START, 0, -1, -1 );
	} else if ( demo.roundState == GS_PLAYING ) {
		DemoAddMark( DEMO_MARK_ROUND_END, 0, -1, -1 );
	}
	demo.roundState = state;
}

/*
====================
DemoFindDocuments

What RtCW's and OSP's game tell everyone (g_team.c)
====================
*/
static void DemoFindDocuments( const char *text ) {
	int team;

	if ( !Q_strncmp( text, "Axis have ", 10 ) ) {
		team = TEAM_RED;
		text += 10;
	} else if ( !Q_strncmp( text, "Allies have ", 12 ) ) {
		team = TEAM_BLUE;
		text += 12;
	} else {
		return;
	}
	if ( !Q_strncmp( text, "stolen ", 7 ) ) {
		DemoAddMark( DEMO_MARK_DOCS_TAKEN, team, -1, -1 );
	} else if ( !Q_strncmp( text, "returned ", 9 ) ) {
		DemoAddMark( DEMO_MARK_DOCS_RETURNED, team, -1, -1 );
	}
}

/*
====================
DemoFindPlayers

Where the players in the last snapshot are. One who waits for the next
reinforcements isn't in any, and the cgame shows the last place it knows
====================
*/
static void DemoFindPlayers( void ) {
	int i, count = MIN( cl.snap.numEntities, MAX_ENTITIES_IN_SNAPSHOT );

	for ( i = 0 ; i < count ; i++ ) {
		const entityState_t *es = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];

		if ( es->number >= MAX_CLIENTS ) {
			break;      // they come in the order of their numbers
		}
		demo.players[es->number] = *es;
	}
}

/*
====================
DemoRunCommands

The server commands up to the last snapshot, as the cgame has them as it
plays it (CL_GetServerCommand): the config strings change, and the commands
to be kept are noted
====================
*/
static void DemoRunCommands( void ) {
	int i, num;

	num = MAX( clc.lastExecutedServerCommand, clc.serverCommandSequence - MAX_RELIABLE_COMMANDS );
	for ( num++ ; num <= cl.snap.serverCommandNum ; num++ ) {
		const char *name;

		if ( !CL_GetServerCommand( num ) ) {
			if ( !Q_strncmp( clc.serverCommands[num & ( MAX_RELIABLE_COMMANDS - 1 )], "bcs", 3 ) ) {
				demo.bigString = qtrue;
			}
			continue;
		}
		demo.bigString = qfalse;
		name = Cmd_Argv( 0 );
		for ( i = 0 ; i < demo.numKept ; i++ ) {
			if ( !strcmp( name, demo.keptNames[i] ) ) {
				Q_strncpyz( demo.kept[i], clc.serverCommands[num & ( MAX_RELIABLE_COMMANDS - 1 )],
							sizeof( demo.kept[i] ) );
			}
		}
		if ( demo.scanning ) {
			if ( !strcmp( name, "cp" ) ) {
				DemoFindDocuments( Cmd_Argv( 1 ) );
			} else if ( !strcmp( name, "cs" ) && atoi( Cmd_Argv( 1 ) ) == CS_WOLFINFO ) {
				DemoFindRound();
			}
		}
	}
	clc.lastExecutedServerCommand = cl.snap.serverCommandNum;
}

/*
====================
DemoReadMessage

Whether there was one more
====================
*/
static qboolean DemoReadMessage( void ) {
	msg_t buf;
	byte bufData[MAX_MSGLEN];

	if ( !CL_ReadDemoData( &buf, bufData, sizeof( bufData ) ) ) {
		return qfalse;
	}
	CL_ParseServerMessage( &buf );
	if ( demo.scanning ) {
		demo.offset += 8 + buf.cursize;
	}
	return qtrue;
}

/*
====================
CL_DemoGamestate

A gamestate was read while looking through the demo: a new segment
====================
*/
void CL_DemoGamestate( void ) {
	demoSegment_t *seg;

	if ( !demo.scanning ) {
		Com_Error( ERR_DROP, "A gamestate where there was none" );
	}
	if ( demo.numSegments == DEMO_MAX_SEGMENTS ) {
		Com_Error( ERR_DROP, "Too many maps in the demo" );
	}
	seg = &demo.segments[demo.numSegments];
	seg->gameState = DemoAlloc( NULL, sizeof( *seg->gameState ) );
	demo.numSegments++;

	*seg->gameState = cl.gameState;
	seg->offset = demo.offset;
	seg->commandNum = clc.serverCommandSequence;
	seg->time = demo.length;
	seg->firstTime = seg->lastTime = -1;    // no snapshot yet

	clc.lastExecutedServerCommand = clc.serverCommandSequence;
	memset( demo.kept, 0, sizeof( demo.kept ) );
	memset( demo.players, 0, sizeof( demo.players ) );
	memset( demo.seenKill, 0, sizeof( demo.seenKill ) );
	demo.bigString = qfalse;
	demo.roundState = DemoRoundState();
}

/*
====================
DemoScanAll

Runs in Com_Try: an error in the demo ends it, and the demo is known up to
there. Played, it ends with the error there
====================
*/
static void DemoScanAll( void ) {
	while ( 1 ) {
		demoSegment_t *seg;

		cl.newSnapshots = qfalse;
		if ( !DemoReadMessage() ) {
			return;
		}
		if ( !demo.numSegments || !cl.newSnapshots ) {
			continue;
		}

		seg = &demo.segments[demo.numSegments - 1];
		if ( seg->firstTime < 0 ) {
			if ( cl.snap.snapFlags & SNAPFLAG_NOT_ACTIVE ) {
				continue;       // as CL_FirstSnapshot
			}
			seg->firstTime = seg->lastTime = cl.snap.serverTime;
		}
		if ( cl.snap.serverTime < seg->lastTime
			 || cl.snap.serverTime - seg->firstTime > DEMO_MAX_LENGTH - seg->time ) {
			return;             // it can't be played, or not as one demo
		}
		DemoRunCommands();
		DemoFindPlayers();
		seg->lastTime = cl.snap.serverTime;
		demo.length = seg->time + seg->lastTime - seg->firstTime;
		DemoFindKills();

		if ( !demo.bigString
			 && ( !demo.numPoints || demo.points[demo.numPoints - 1].segment != demo.numSegments - 1
				  || cl.snap.serverTime - demo.points[demo.numPoints - 1].serverTime >= demo.pointTime ) ) {
			DemoAddPoint();
		}
	}
}

/*
====================
DemoStartReading

What the parser prints of a demo it prints as it is played, not here too
====================
*/
static void DemoNoPrint( char *text ) {
}

static void DemoStartReading( void ) {
	static char demoPrints[MAX_STRING_CHARS];

	demo.reading = qtrue;
	Com_BeginRedirect( demoPrints, sizeof( demoPrints ), DemoNoPrint );
}

static void DemoStopReading( void ) {
	Com_EndRedirect();
	demo.reading = qfalse;
}

/*
====================
DemoFreeScan
====================
*/
static void DemoFreeScan( void ) {
	int i;

	for ( i = 0 ; i < demo.numSegments ; i++ ) {
		free( demo.segments[i].gameState );
	}
	for ( i = 0 ; i < demo.numPoints ; i++ ) {
		free( demo.points[i].data );
	}
	free( demo.points );
	free( demo.marks );
	free( demo.buffer );
	demo.points = NULL;
	demo.marks = NULL;
	demo.buffer = NULL;
	demo.numSegments = demo.numPoints = demo.maxPoints = demo.numMarks = demo.maxMarks = 0;
	demo.bufferMax = demo.pointMemory = demo.length = 0;
}

static void DemoFreeImage( void ) {
	int i;

	for ( i = 0 ; i < demo.numPages ; i++ ) {
		free( demo.pages[i] );
	}
	free( demo.pages );
	demo.pages = NULL;
	demo.numPages = 0;
}

/*
====================
DemoScan

Looks through the whole demo. What is playing is put aside for it
====================
*/
static qboolean DemoScan( void ) {
	clientActive_t *oldCl = malloc( sizeof( cl ) );
	clientConnection_t *oldClc = malloc( sizeof( clc ) );
	int start = Sys_Milliseconds();
	int position = FS_FTell( clc.demofile );
	qboolean whole;

	if ( !oldCl || !oldClc || FS_Seek( clc.demofile, 0, FS_SEEK_SET ) < 0 ) {
		free( oldCl );
		free( oldClc );
		return qfalse;
	}
	*oldCl = cl;
	*oldClc = clc;

	CL_ClearState();
	clc.serverMessageSequence = clc.serverCommandSequence = clc.lastExecutedServerCommand = 0;
	clc.gamestateCommandSequence = 0;
	memset( clc.serverCommands, 0, sizeof( clc.serverCommands ) );

	demo.pointTime = DEMO_POINT_TIME;
	demo.offset = 0;
	demo.numSnapshots = 0;
	demo.scanning = qtrue;
	DemoStartReading();
	whole = Com_Try( DemoScanAll );
	DemoStopReading();
	demo.scanning = qfalse;

	cl = *oldCl;
	clc = *oldClc;
	free( oldCl );
	free( oldClc );
	FS_Seek( clc.demofile, position, FS_SEEK_SET );

	Com_DPrintf( "Demo: %i s%s, %i maps, %i points, %i KB, %i marks, looked through in %i ms\n",
				 demo.length / 1000, whole ? "" : " up to an error", demo.numSegments, demo.numPoints,
				 demo.pointMemory >> 10, demo.numMarks, Sys_Milliseconds() - start );
	if ( !demo.numPoints ) {
		DemoFreeScan();
		return qfalse;
	}
	return qtrue;
}

/*
=============================================================================

THE CGAME

=============================================================================
*/

/*
====================
DemoSaveImage
====================
*/
static qboolean DemoSaveImage( void ) {
	int i, j, n = 0;

	for ( i = 0 ; i < demo.numRanges ; i++ ) {
		n += ( demo.ranges[i].size + DEMO_PAGE - 1 ) / DEMO_PAGE;
	}
	demo.pages = calloc( n, sizeof( *demo.pages ) );
	if ( !demo.pages ) {
		return qfalse;
	}
	demo.numPages = n;

	for ( i = n = 0 ; i < demo.numRanges ; i++ ) {
		const byte *start = demo.ranges[i].start;

		for ( j = 0 ; j < demo.ranges[i].size ; j += DEMO_PAGE, n++ ) {
			int size = MIN( demo.ranges[i].size - j, DEMO_PAGE );

			if ( !memcmp( start + j, demoZeros, size ) ) {
				continue;
			}
			demo.pages[n] = malloc( size );
			if ( !demo.pages[n] ) {
				DemoFreeImage();
				return qfalse;
			}
			memcpy( demo.pages[n], start + j, size );
		}
	}
	demo.gameState = cl.gameState;
	return qtrue;
}

/*
====================
DemoRestoreImage

Only pages that aren't zeros any more are written: most of them never are
====================
*/
static void DemoRestoreImage( void ) {
	int i, j, n = 0;

	for ( i = 0 ; i < demo.numRanges ; i++ ) {
		byte *start = demo.ranges[i].start;

		for ( j = 0 ; j < demo.ranges[i].size ; j += DEMO_PAGE, n++ ) {
			int size = MIN( demo.ranges[i].size - j, DEMO_PAGE );

			if ( demo.pages[n] ) {
				memcpy( start + j, demo.pages[n], size );
			} else if ( memcmp( start + j, demoZeros, size ) ) {
				memset( start + j, 0, size );
			}
		}
	}
}

/*
====================
DemoOpen

The cgame has loaded and can be sent through the demo
====================
*/
static qboolean DemoOpen( const demoOpen_t *cgame ) {
	int i, position;

	if ( !clc.demofile || demo.open || !cl_demoPlayer->integer || !VM_IsNative( cgvm )
		 || cgame->numRanges < 1 || cgame->numRanges > DEMO_MAX_RANGES
		 || cgame->numCommands < 0 || cgame->numCommands > DEMO_MAX_KEPT ) {
		return qfalse;
	}
	memcpy( demo.ranges, cgame->ranges, sizeof( demo.ranges ) );
	demo.numRanges = cgame->numRanges;

	if ( !demo.numPoints ) {
		demo.numKept = cgame->numCommands;
		for ( i = 0 ; i < demo.numKept ; i++ ) {
			Q_strncpyz( demo.keptNames[i], cgame->commands[i], sizeof( demo.keptNames[i] ) );
		}
		if ( !DemoScan() ) {
			return qfalse;
		}
	}

	// the segment it plays: the last whose gamestate has been read
	position = FS_FTell( clc.demofile );
	if ( position > demo.offset ) {
		return qfalse;      // a map after the place where the scan ended
	}
	demo.segment = 0;
	for ( i = 1 ; i < demo.numSegments && demo.segments[i].offset < position ; i++ ) {
		demo.segment = i;
	}

	if ( !DemoSaveImage() ) {
		return qfalse;
	}
	demo.jumped = qfalse;
	demo.open = qtrue;
	return qtrue;
}

/*
====================
CL_DemoLoaded

The cgame has loaded a map of a demo. If it plays the old way without the
user's wish, the console says so
====================
*/
void CL_DemoLoaded( void ) {
	if ( !demo.open && cl_demoPlayer->integer ) {
		Com_Printf( S_COLOR_YELLOW "This demo plays without pause and jumps: the mod's client file "
			"doesn't have them, or the demo can't be looked through\n" );
	}
}

/*
====================
CL_DemoCGameGone

The cgame is unloaded (a new map, vid_restart, the end)
====================
*/
void CL_DemoCGameGone( void ) {
	if ( !demo.open ) {
		return;
	}
	DemoFreeImage();
	demo.open = demo.jumped = demo.restored = qfalse;
}

/*
====================
CL_DemoClose

The end of a demo, or of a game: then there is nothing to do
====================
*/
void CL_DemoClose( void ) {
	if ( !demo.numPoints ) {
		return;
	}
	CL_DemoCGameGone();
	DemoFreeScan();
	demo.paused = demo.seek = demo.hold = qfalse;
}

/*
====================
DemoTime
====================
*/
static int DemoTime( void ) {
	const demoSegment_t *seg = &demo.segments[demo.segment];

	// (no snapshot yet: the server's time isn't known)
	return clc.state == CA_ACTIVE ? seg->time + cl.serverTime - seg->firstTime : seg->time;
}

/*
====================
DemoSetSeek
====================
*/
static void DemoSetSeek( int time ) {
	int last = MAX( demo.length - DEMO_END, 0 );

	if ( time > last ) {
		if ( DemoTime() >= last ) {
			return;     // not back from the last second
		}
		time = last;
	}
	demo.seekTime = MAX( time, 0 );
	demo.seek = qtrue;
}

/*
====================
CL_DemoLoading

Whether a jump loads another map. Its cgame has no keys yet, and a key would
end the demo
====================
*/
qboolean CL_DemoLoading( void ) {
	return demo.seek && clc.state != CA_ACTIVE;
}

/*
====================
DemoResetRemaps

The renderer keeps the shaders that were replaced. The cgame replaces those
of the new time again
====================
*/
static void DemoResetRemaps( const char *s ) {
	char name[MAX_QPATH];
	int len;

	// old=new:time@old=new:time@
	while ( *s ) {
		len = strcspn( s, "=" );
		if ( !s[len] ) {
			return;
		}
		Q_strncpyz( name, s, MIN( len + 1, (int)sizeof( name ) ) );
		re.RemapShader( name, name, NULL );
		s += strcspn( s, "@" );
		if ( *s ) {
			s++;
		}
	}
}

/*
====================
DemoReadOn

From a point to the last snapshot that isn't after the time of a jump, and
one more, as there always is one ahead of the time shown. Runs in Com_Try
====================
*/
static void DemoReadOn( void ) {
	do {
		DemoRunCommands();
		DemoFindPlayers();
		demo.messageNum = cl.snap.messageNum;
		demo.commandNum = cl.snap.serverCommandNum;
		cl.newSnapshots = qfalse;
		while ( !cl.newSnapshots ) {
			if ( !DemoReadMessage() ) {
				Com_Error( ERR_DROP, "The demo file ended" );
			}
		}
	} while ( cl.snap.serverTime <= demo.jumpTime );
}

/*
====================
DemoSnapshotBefore

The cgame starts with the snapshot before the one it is to show, if there is
one: some of its work, such as OSP's multiview, it does as it goes from one to
the next
====================
*/
static int DemoSnapshotBefore( int messageNum ) {
	int i;

	for ( i = messageNum - 1 ; cl.snap.messageNum - i < PACKET_BACKUP ; i-- ) {
		const clSnapshot_t *snap = &cl.snapshots[i & PACKET_MASK];

		if ( snap->messageNum == i && DemoSnapshotKept( snap ) ) {
			return i;
		}
	}
	return messageNum;
}

/*
====================
DemoJump

To seekTime, in the segment that is loaded
====================
*/
static void DemoJump( void ) {
	const demoSegment_t *seg = &demo.segments[demo.segment];
	const demoPoint_t *point = NULL;
	const char *remaps;
	qboolean done;
	int i, time;

	// there is always a snapshot after it, so that it isn't the end
	time = seg->firstTime + MIN( MAX( demo.seekTime - seg->time, 0 ), seg->lastTime - 1 - seg->firstTime );

	for ( i = 0 ; i < demo.numPoints ; i++ ) {
		if ( demo.points[i].segment == demo.segment && ( !point || demo.points[i].serverTime <= time ) ) {
			point = &demo.points[i];
		}
	}
	if ( !point ) {
		return;     // a made-up demo
	}

	if ( !demo.jumped ) {
		demo.oldGameState = cl.gameState;
	}

	demo.jumpTime = time;
	DemoReadPoint( point );
	FS_Seek( clc.demofile, point->offset, FS_SEEK_SET );
	DemoStartReading();
	done = Com_Try( DemoReadOn );
	DemoStopReading();
	if ( !done ) {
		// it was all read once
		Com_Error( ERR_DROP, "The demo file changed while it was playing" );
	}

	demo.messageNum = DemoSnapshotBefore( demo.messageNum );

	cl.newSnapshots = qfalse;
	cl.extrapolatedSnapshot = qfalse;
	cl.oldFrameServerTime = cl.snap.serverTime;
	cl.serverTime = cl.oldServerTime = time;
	cl.serverTimeDelta = time + MAX( -30, MIN( cl_timeNudge->integer, 0 ) ) - cls.realtime;
	clc.timeDemoBaseTime = time - ( clc.timeDemoFrames + 1 ) * 50;
	clc.lastPacketTime = cls.realtime;

	S_ClearSoundBuffer();   // not the music
	Con_ClearNotify();
	remaps = DemoString( &demo.oldGameState, CS_SHADERSTATE );
	if ( strcmp( remaps, DemoString( &cl.gameState, CS_SHADERSTATE ) ) ) {
		DemoResetRemaps( remaps );
	}

	// the next frame would run ahead by the time this took, but not where every
	// frame has its fixed time
	demo.hold = !cl_timedemo->integer && !cl_avidemo->integer && !CL_VideoRecording();
	demo.jumped = qtrue;
}

/*
====================
DemoSegmentAt
====================
*/
static int DemoSegmentAt( int time ) {
	int i, found = -1;

	for ( i = 0 ; i < demo.numSegments ; i++ ) {
		// not one that shows nothing
		if ( demo.segments[i].firstTime < demo.segments[i].lastTime
			 && ( found < 0 || demo.segments[i].time <= time ) ) {
			found = i;
		}
	}
	return found;
}

/*
====================
CL_DemoFrame

Before the time of a frame is worked out. The demo may be loading a map
after it
====================
*/
void CL_DemoFrame( void ) {
	if ( !demo.open ) {
		return;
	}
	demo.restored = qfalse;

	if ( demo.seek ) {
		int segment = DemoSegmentAt( demo.seekTime );

		if ( segment < 0 ) {
			demo.seek = qfalse;
		} else if ( segment == demo.segment ) {
			demo.seek = qfalse;
			DemoJump();
		} else {
			// its map: read its gamestate as ever. The jump comes once the
			// cgame has loaded
			clc.lastExecutedServerCommand = demo.segments[segment].commandNum;
			memset( clc.serverCommands, 0, sizeof( clc.serverCommands ) );
			FS_Seek( clc.demofile, demo.segments[segment].offset, FS_SEEK_SET );
			S_ClearSoundBuffer();
			CL_ReadDemoMessage();
		}
		return;
	}

	// stay at the time of the last frame
	if ( demo.paused || demo.hold ) {
		cl.serverTimeDelta -= cls.frametime;
		clc.timeDemoBaseTime -= 50;
		clc.lastPacketTime = cls.realtime;      // no timeout: nothing is read
		demo.hold = qfalse;
	}
}

/*
====================
CL_DemoPaused
====================
*/
qboolean CL_DemoPaused( void ) {
	return demo.open && demo.paused;
}

/*
====================
DemoResetFog

target_fog's stays in the renderer. The cgame sets that of the new time again,
also when it is the same as before the jump: there can have been others between
the two, and the renderer has the time of its last change
====================
*/
static void DemoResetFog( void ) {
	const char *s = DemoString( &cl.gameState, CS_FOGVARS );
	int i;

	if ( *s || strcmp( DemoString( &demo.oldGameState, CS_FOGVARS ), s ) ) {
		// (a cleared fog still says whether the sky is drawn)
		re.SetFog( FOG_CURRENT, 1, 1, 0, 0, 0, 0 );
		for ( i = FOG_SERVER ; i <= FOG_TARGET ; i++ ) {
			re.SetFog( i, 0, 0, 0, 0, 0, 0 );
		}
	}
}

/*
====================
CL_DemoFogFade

How long a change of the fog takes. The renderer counts it from the time of
the last frame, which after a jump back is still to come: there it is over
====================
*/
int CL_DemoFogFade( int msec ) {
	return demo.restored ? -0x40000000 : msec;
}

/*
====================
DemoSync

After a jump and DemoRestoreImage: the next command that brings the cgame
from its state after loading to the new time, as CL_GetServerCommand does it.
The config strings that differ from those it loaded with, and those that
differ from before the jump, whose effects may be in the renderer or the
sound system; then as many of the kept commands as are asked for
====================
*/
static qboolean DemoSync( int numCommands ) {
	while ( demo.syncIndex < MAX_CONFIGSTRINGS ) {
		int i = demo.syncIndex++;
		const char *s = DemoString( &cl.gameState, i );

		if ( strcmp( s, DemoString( &demo.gameState, i ) ) || strcmp( s, DemoString( &demo.oldGameState, i ) )
			 || ( i == CS_FOGVARS && *s ) ) {	// (DemoResetFog)
			Cmd_TokenizeString( va( "cs %i", i ) );
			return qtrue;
		}
	}
	while ( demo.syncIndex < MAX_CONFIGSTRINGS + MIN( numCommands, demo.numKept ) ) {
		const char *s = demo.kept[demo.syncIndex++ - MAX_CONFIGSTRINGS];

		if ( *s ) {
			Cmd_TokenizeString( s );
			return qtrue;
		}
	}
	// what they started belongs to a moment before
	S_ClearSoundBuffer();
	Con_ClearNotify();
	return qfalse;
}

/*
====================
CL_DemoCall

CG_DEMO: what the cgame asks (demoOp_t)
====================
*/
int CL_DemoCall( int op, void *data, int a, int b ) {
	if ( !clc.demoplaying ) {
		return 0;
	}
	if ( op == CG_DEMO_OPEN ) {
		if ( !DemoOpen( data ) ) {
			demo.paused = demo.seek = qfalse;
			return 0;
		}
		return 1;
	}
	if ( !demo.open ) {
		return 0;
	}

	switch ( op ) {
	case CG_DEMO_INFO:
	{
		demoInfo_t *info = data;
		const demoSegment_t *seg = &demo.segments[demo.segment];

		info->time = DemoTime();
		info->length = demo.length;
		info->mapStart = seg->time;
		info->mapEnd = seg->time + seg->lastTime - seg->firstTime;
		info->paused = demo.paused;
		info->jumped = demo.jumped;
		info->messageNum = demo.messageNum;
		info->commandNum = demo.commandNum;
		return 1;
	}

	case CG_DEMO_MARKS:
	{
		int count;

		if ( a < 0 || a >= demo.numMarks || b <= 0 ) {
			return 0;
		}
		count = MIN( demo.numMarks - a, b );
		memcpy( data, demo.marks + a, count * sizeof( demoMark_t ) );
		return count;
	}

	case CG_DEMO_SEEK:
		DemoSetSeek( a );
		return 1;

	case CG_DEMO_PAUSE:
		demo.paused = a != 0;
		return 1;

	case CG_DEMO_RESTORE:
		if ( !demo.jumped ) {
			return 0;
		}
		DemoRestoreImage();
		DemoResetFog();
		demo.jumped = qfalse;
		demo.restored = qtrue;
		demo.syncIndex = 0;
		return 1;

	case CG_DEMO_SYNC:
		return DemoSync( a );

	case CG_DEMO_PLAYER:
		// (a player's entity is never ET_GENERAL)
		if ( a < 0 || a >= MAX_CLIENTS || !demo.players[a].eType ) {
			return 0;
		}
		*(entityState_t *)data = demo.players[a];
		CL_BoundEntity( data );
		return 1;
	}
	return 0;
}

/*
====================
CL_DemoSeek_f
====================
*/
static void CL_DemoSeek_f( void ) {
	const char *s = Cmd_Argv( 1 );
	const char *colon;
	char sign = 0;
	double seconds;
	int time, now;

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "demo_seek <time>: jump to a time of the demo, in seconds or as 12:30; "
					"+10 and -10 are from the time shown\n" );
		return;
	}
	if ( !clc.demoplaying || !demo.open ) {
		Com_Printf( "No demo is playing that can be jumped in\n" );
		return;
	}
	if ( *s == '+' || *s == '-' ) {
		sign = *s++;
	}
	colon = strchr( s, ':' );
	seconds = colon ? atoi( s ) * 60.0 + atof( colon + 1 ) : atof( s );
	time = seconds > 0 && seconds < 100000 ? (int)( seconds * 1000 + 0.5 ) : 0;
	now = demo.seek ? demo.seekTime : DemoTime();
	DemoSetSeek( sign == '+' ? now + time : sign == '-' ? now - time : time );
}

/*
====================
CL_DemoPause_f
====================
*/
static void CL_DemoPause_f( void ) {
	if ( !clc.demoplaying || !demo.open ) {
		Com_Printf( "No demo is playing that can be paused\n" );
		return;
	}
	demo.paused = !demo.paused;
}

/*
====================
CL_DemoInit
====================
*/
void CL_DemoInit( void ) {
	cl_demoPlayer = Cvar_Get( "cl_demoPlayer", "1", CVAR_ARCHIVE );
	// what a cgame looks at before it uses CG_DEMO, which engines without it
	// answer with an error. Not cl_demoPlayer: it is in the player's config,
	// and that may be an older engine's too
	Cvar_Get( "cl_demoPlayerVersion", DEMO_PLAYER_VERSION, CVAR_ROM );
	Cmd_AddCommand( "demo_seek", CL_DemoSeek_f );
	Cmd_AddCommand( "demo_pause", CL_DemoPause_f );
}

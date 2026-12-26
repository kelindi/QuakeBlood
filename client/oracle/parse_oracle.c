// Reads a demo with the unmodified cl_parse.c and prints what each message left behind.
//   parse_oracle DEMO
#include "cl_parse.c"

clientActive_t cl; clientConnection_t clc; clientStatic_t cls; vm_t *cgvm;
static cvar_t zero;
cvar_t *cl_shownet = &zero, *cl_paused = &zero, *cl_autoRecordDemo = &zero, *cl_voip = &zero, *cl_voipProtocol = &zero, *cl_useOpus = &zero;
int cl_connectedToPureServer, cl_connectedToCheatServer;

void QDECL Com_Printf( const char *f, ... ) { va_list a; va_start( a, f ); vfprintf( stderr, f, a ); va_end( a ); }
void QDECL Com_DPrintf( const char *f, ... ) {}
void QDECL Com_Error( int code, const char *f, ... ) { va_list a; va_start( a, f ); printf( "error " ); vprintf( f, a ); printf( "\n" ); exit( 0 ); }

// What the rest of the engine would do; none of it changes how messages are read.
char cl_oldGame[MAX_QPATH]; qboolean cl_oldGameSet;
void CL_AddReliableCommand( const char *cmd, qboolean isDisconnectCmd ) {}
void CL_ClearState( void ) { memset( &cl, 0, sizeof( cl ) ); }
void CL_InitDownloads( void ) {}
void CL_NextDownload( void ) {}
void CL_StopRecord_f( void ) {}
void CL_WritePacket( void ) {}
void Con_Close( void ) {}
int Cvar_Flags( const char *n ) { return CVAR_NONEXISTENT; }
cvar_t *Cvar_Get( const char *n, const char *v, int f ) { return &zero; }
void Cvar_Set( const char *n, const char *v ) {}
void Cvar_SetCheatState( void ) {}
void Cvar_SetSafe( const char *n, const char *v ) {}
void Cvar_SetValue( const char *n, float v ) {}
char *Cvar_VariableString( const char *n ) { return ""; }
void Cvar_VariableStringBuffer( const char *n, char *b, int s ) { *b = 0; }
float Cvar_VariableValue( const char *n ) { return 0; }
fileHandle_t FS_BaseDir_FOpenFileWrite_HomeData( const char *n ) { return 0; }
void FS_BaseDir_Rename_HomeData( const char *a, const char *b, qboolean s ) {}
qboolean FS_ConditionalRestart( int c, qboolean d ) { return qfalse; }
void FS_FCloseFile( fileHandle_t f ) {}
qboolean FS_InvalidGameDir( const char *d ) { return qfalse; }
void FS_PureServerSetLoadedPaks( const char *s, const char *n ) {}
void FS_PureServerSetReferencedPaks( const char *s, const char *n ) {}
int FS_Write( const void *b, int l, fileHandle_t f ) { return 0; }

static unsigned hash( unsigned h, const void *d, int n ) { const byte *p = d; while ( n-- ) h = ( h ^ *p++ ) * 16777619u; return h; }
#define START 2166136261u

int main( int argc, char **argv ) {
	static byte data[MAX_MSGLEN];
	msg_t msg;
	int head[2], i, started = 0, commands = 0;
	FILE *f = fopen( argv[1], "rb" );
	if ( !f ) return 1;
	while ( fread( head, 4, 2, f ) == 2 && head[1] >= 0 ) {
		MSG_Init( &msg, data, sizeof( data ) );
		if ( fread( data, 1, head[1], f ) != head[1] ) break;
		msg.cursize = head[1];
		clc.serverMessageSequence = head[0];
		clc.state = CA_PRIMED;
		CL_ParseServerMessage( &msg );
		if ( !started ) {
			unsigned h = START, b = START;
			for ( i = 0; i < MAX_CONFIGSTRINGS; i++ ) {
				const char *s = cl.gameState.stringData + cl.gameState.stringOffsets[i];
				h = hash( h, s, strlen( s ) + 1 );
			}
			b = hash( b, cl.entityBaselines, sizeof( cl.entityBaselines ) );
			printf( "game %x %x %d %d\n", h, b, clc.clientNum, clc.checksumFeed );
			started = 1;
		}
		{
			unsigned c = START, e = START;
			clSnapshot_t *s = &cl.snap;
			for ( ; commands < clc.serverCommandSequence; ) {
				char *t = clc.serverCommands[++commands & ( MAX_RELIABLE_COMMANDS - 1 )];
				c = hash( c, t, strlen( t ) + 1 );
			}
			for ( i = 0; i < s->numEntities; i++ ) e = hash( e, &cl.parseEntities[( s->parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )], sizeof( entityState_t ) );
			char line[256];
			static unsigned all = START; static int count;
			sprintf( line, "%d %d %d %x %d %d %d %d %d %d %x %x %d %d %x", head[0], clc.reliableAcknowledge, clc.serverCommandSequence, c,
				s->valid, s->snapFlags, s->serverTime, s->messageNum, s->deltaNum, s->serverCommandNum, hash( START, s->areamask, sizeof( s->areamask ) ),
				hash( START, &s->ps, sizeof( s->ps ) ), s->parseEntitiesNum, s->numEntities, e );
			// Every message is in the running hash; every 32nd is shown.
			all = hash( all, line, strlen( line ) );
			if ( ++count % 32 == 0 ) printf( "%s %x\n", line, all );
		}
	}
	return 0;
}

// Runs a script of keys, characters, mouse moves and console lines through the unmodified cl_input.c,
// cl_keys.c and cl_console.c, linked with cmd.c and cvar.c.
//   keys_oracle SCRIPT
// Script lines: c LINE run now; k KEY DOWN TIME; h CHARACTER; m DX DY; j AXIS VALUE; w WEAPON SENSITIVITY;
// o STATE CATCHER; r WIDTH screen; p TEXT print; f NOW make a frame; d show the console and the line.
#include "cl_console.c"

clientActive_t cl; clientConnection_t clc; clientStatic_t cls; refexport_t re; vm_t *cgvm, *uivm;
int com_frameTime; qboolean com_errorEntered;
cvar_t *cl_conXOffset, *cl_debugMove, *cl_freelook, *cl_lanForcePackets, *cl_maxpackets, *cl_mouseAccel, *cl_mouseAccelOffset,
	*cl_mouseAccelStyle, *cl_nodelta, *cl_noprint, *cl_packetdup, *cl_paused, *cl_sensitivity, *cl_showMouseRate, *cl_showSend,
	*com_cl_running, *com_sv_running, *con_autochat, *j_forward, *j_forward_axis, *j_pitch, *j_pitch_axis, *j_side, *j_side_axis,
	*j_up, *j_up_axis, *j_yaw, *j_yaw_axis, *m_filter, *m_forward, *m_pitch, *m_side, *m_yaw, *sv_paused;
extern int chat_playerNum; extern qboolean chat_team;
void Con_Init( void ); void CL_InitInput( void ); void CL_CreateNewCommands( void );

static char files[3][65536]; static int length[3], at[3];
static int slot( const char *n ) { return strstr( n, ".txt" ) ? 2 : 1; }

void QDECL Com_Printf( const char *f, ... ) { char b[8192]; va_list a; va_start( a, f ); vsnprintf( b, sizeof( b ), f, a ); va_end( a ); CL_ConsolePrint( b ); }
void QDECL Com_DPrintf( const char *f, ... ) {}
void QDECL Com_Error( int code, const char *f, ... ) { va_list a; va_start( a, f ); printf( "error " ); vprintf( f, a ); printf( "\n" ); exit( 0 ); }
void CL_AddReliableCommand( const char *cmd, qboolean d ) { printf( "server %s\n", cmd ); }
void CL_ForwardCommandToServer( const char *string ) {
	char *cmd = Cmd_Argv( 0 );
	if ( cmd[0] == '-' ) return;
	if ( clc.demoplaying || clc.state < CA_CONNECTED || cmd[0] == '+' ) { Com_Printf( "Unknown command \"%s" S_COLOR_WHITE "\"\n", cmd ); return; }
	CL_AddReliableCommand( Cmd_Argc() > 1 ? string : cmd, qfalse );
}
static void forward_f( void ) { CL_AddReliableCommand( Cmd_Args(), qfalse ); }
void CL_Disconnect_f( void ) {}
qboolean CL_GameCommand( void ) { return qfalse; }
qboolean UI_GameCommand( void ) { return qfalse; }
qboolean SV_GameCommand( void ) { return qfalse; }
void CL_Netchan_Transmit( netchan_t *c, msg_t *m ) {}
int Com_Filter( char *f, char *n, int c ) { return 1; }
char *CopyString( const char *s ) { return strdup( s ); }
void FS_FCloseFile( fileHandle_t f ) {}
long FS_FOpenFileRead( const char *n, fileHandle_t *f, qboolean u ) { *f = length[slot( n )] ? slot( n ) : 0; at[slot( n )] = 0; return length[slot( n )]; }
fileHandle_t FS_FOpenFileWrite_HomeData( const char *n ) { length[slot( n )] = 0; return slot( n ); }
fileHandle_t FS_FOpenFileWrite_HomeState( const char *n ) { length[slot( n )] = 0; return slot( n ); }
void FS_FreeFile( void *b ) {}
void QDECL FS_Printf( fileHandle_t f, const char *s, ... ) {}
int FS_Read( void *b, int l, fileHandle_t f ) { memcpy( b, files[f], l ); return l; }
long FS_ReadFile( const char *n, void **b ) { return -1; }
int FS_Write( const void *b, int l, fileHandle_t f ) { memcpy( files[f] + length[f], b, l ); length[f] += l; return l; }
void Field_AutoComplete( field_t *f ) {}
void Field_Clear( field_t *e ) { memset( e->buffer, 0, MAX_EDIT_LINE ); e->cursor = 0; e->scroll = 0; }
void Field_CompleteCommand( char *c, qboolean a, qboolean b ) {}
void Field_CompleteFilename( const char *dir, const char *ext, char *filter, qboolean stripExt, qboolean allowNonPureFilesOnDisk ) {}
void Field_CompleteKeyname( void ) {}
void *Hunk_AllocateTempMemory( int n ) { return malloc( n ); }
void Hunk_FreeTempMemory( void *p ) { free( p ); }
void MSG_Bitstream( msg_t *m ) {} int MSG_HashKey( const char *s, int n ) { return 0; }
void MSG_Init( msg_t *m, byte *d, int n ) {} void MSG_WriteByte( msg_t *m, int c ) {} void MSG_WriteLong( msg_t *m, int c ) {}
void MSG_WriteString( msg_t *m, const char *s ) {}
void MSG_WriteDeltaUsercmdKey( msg_t *m, int k, usercmd_t *a, usercmd_t *b ) {}
void SCR_AdjustFrom640( float *x, float *y, float *w, float *h ) {} void SCR_DebugGraph( float v ) {}
void SCR_DrawBigString( int x, int y, const char *s, float a, qboolean n ) {} void SCR_DrawPic( float x, float y, float w, float h, qhandle_t s ) {}
void SCR_DrawSmallChar( int x, int y, int c ) {} void SCR_FillRect( float x, float y, float w, float h, const float *c ) {}
void SCR_DrawSmallStringExt( int x, int y, const char *s, float *c, qboolean f, qboolean n ) {} void SCR_UpdateScreen( void ) {}
void *S_MallocDebug( int n, char *l, char *f, int i ) { return calloc( n, 1 ); }
void Z_Free( void *p ) { free( p ); }
void S_StopAllSounds( void ) {} int Sys_Milliseconds( void ) { return com_frameTime; }
char *Sys_GetClipboardData( void ) { char *s = calloc( 64, 1 ); strcpy( s, "pasted text\nnever" ); return s; }
qboolean Sys_IsLANAddress( netadr_t a ) { return qfalse; }
// no player in sight
intptr_t QDECL VM_Call( vm_t *vm, int n, ... ) { return -1; }

static unsigned bits( float f ) { floatint_t v; v.f = f; return v.ui; }

static void show( void ) {
	int i, x; unsigned h = 2166136261u;
	for ( i = 0; i < con.totallines; i++ ) for ( x = 0; x < con.linewidth; x++ ) {
		int v = (unsigned short)con.text[( con.current + con.totallines - i ) % con.totallines * con.linewidth + x];
		h = ( h ^ ( v & 255 ) ) * 16777619u; h = ( h ^ ( v >> 8 ) ) * 16777619u;
	}
	printf( "console %08x %d %d %d %d times", h, con.current, con.x, con.display, con.linewidth );
	for ( i = 0; i < NUM_CON_TIMES; i++ ) printf( " %d", con.times[i] );
	printf( "\n" );
	for ( i = 5; i >= 0; i-- ) {
		int e = con.linewidth;
		short *t = con.text + ( con.current + con.totallines - i ) % con.totallines * con.linewidth;
		while ( e > 0 && ( t[e - 1] & 255 ) == ' ' ) e--;
		printf( "|" ); for ( x = 0; x < e; x++ ) putchar( t[x] & 255 ); printf( "\n" );
	}
	printf( "line %d %d [%s] chat %d %d [%s] to %d %d over %d catcher %d any %d\n", g_consoleField.cursor, g_consoleField.scroll, g_consoleField.buffer,
		chatField.cursor, chatField.scroll, chatField.buffer, chat_playerNum, chat_team, key_overstrikeMode, Key_GetCatcher(), anykeydown );
	printf( "history [%.*s]\ndump [%.*s]\n", length[1], files[1], length[2], files[2] );
}

#define V( v, n, d ) v = Cvar_Get( n, d, 0 )
int main( int argc, char **argv ) {
	char s[1024]; FILE *f = fopen( argv[1], "r" );
	cls.glconfig.vidWidth = 640;
	cl.cgameSensitivity = 1;
	Cvar_Init(); Cbuf_Init(); Cmd_Init();
	V( cl_conXOffset, "cl_conXOffset", "0" ); V( cl_freelook, "cl_freelook", "1" ); V( cl_lanForcePackets, "cl_lanForcePackets", "1" );
	V( cl_maxpackets, "cl_maxpackets", "30" ); V( cl_mouseAccel, "cl_mouseAccel", "0" ); V( cl_mouseAccelOffset, "cl_mouseAccelOffset", "5" );
	V( cl_mouseAccelStyle, "cl_mouseAccelStyle", "0" ); V( cl_noprint, "cl_noprint", "0" ); V( cl_packetdup, "cl_packetdup", "1" );
	V( cl_paused, "cl_paused", "0" ); V( cl_sensitivity, "sensitivity", "5" ); V( cl_showMouseRate, "cl_showmouserate", "0" );
	V( cl_showSend, "cl_showSend", "0" ); V( com_cl_running, "cl_running", "1" ); V( com_sv_running, "sv_running", "0" ); V( sv_paused, "sv_paused", "0" );
	V( con_autochat, "con_autochat", "1" ); V( m_filter, "m_filter", "0" ); V( m_forward, "m_forward", "0.25" ); V( m_pitch, "m_pitch", "0.022" );
	V( m_side, "m_side", "0.25" ); V( m_yaw, "m_yaw", "0.022" );
	V( j_pitch, "j_pitch", "0.022" ); V( j_yaw, "j_yaw", "-0.022" ); V( j_forward, "j_forward", "-0.25" ); V( j_side, "j_side", "0.25" ); V( j_up, "j_up", "0" );
	V( j_pitch_axis, "j_pitch_axis", "3" ); V( j_yaw_axis, "j_yaw_axis", "2" ); V( j_forward_axis, "j_forward_axis", "1" ); V( j_side_axis, "j_side_axis", "0" );
	V( j_up_axis, "j_up_axis", "4" );
	cl_yawspeed = Cvar_Get( "cl_yawspeed", "140", 0 ); cl_pitchspeed = Cvar_Get( "cl_pitchspeed", "140", 0 );
	cl_anglespeedkey = Cvar_Get( "cl_anglespeedkey", "1.5", 0 ); cl_run = Cvar_Get( "cl_run", "1", 0 );
	Con_Init(); CL_InitKeyCommands(); CL_InitInput(); Cmd_AddCommand( "cmd", forward_f );
	while ( fgets( s, sizeof( s ), f ) ) {
		int a = 0, b = 0, c = 0; float g = 0;
		s[strcspn( s, "\n" )] = 0;
		sscanf( s + 1, "%d %d %d", &a, &b, &c );
		switch ( s[0] ) {
		case 'c': Cbuf_AddText( s + 2 ); Cbuf_AddText( "\n" ); Cbuf_Execute(); break;
		case 'k': CL_KeyEvent( a, b, c ); break;
		case 'h': CL_CharEvent( a ); break;
		case 'm': CL_MouseEvent( a, b, 0 ); break;
		case 'j': CL_JoystickEvent( a, b, 0 ); break;
		case 'w': sscanf( s + 1, "%d %f", &a, &g ); cl.cgameUserCmdValue = a; cl.cgameSensitivity = g; break;
		case 'o': clc.state = a; Key_SetCatcher( b ); break;
		case 'r': cls.glconfig.vidWidth = a; Con_CheckResize(); break;
		case 'p': Com_Printf( "%s\n", s + 2 ); break;
		case 'd': show(); break;
		case 'f': {
			usercmd_t *u;
			cls.frametime = cls.realFrametime = a - com_frameTime; cls.realtime += cls.frametime; com_frameTime = a; cl.serverTime = a;
			Cbuf_Execute(); CL_CreateNewCommands();
			u = &cl.cmds[cl.cmdNumber & CMD_MASK];
			printf( "%d: %d %d %d %d %08x %d %d %d %d %08x %08x\n", cl.cmdNumber, u->serverTime, u->angles[0], u->angles[1], u->angles[2], u->buttons,
				u->weapon, u->forwardmove, u->rightmove, u->upmove, bits( cl.viewangles[0] ), bits( cl.viewangles[1] ) );
		} }
	}
	return 0;
}

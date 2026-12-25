// Commands, cvars, info strings and the engine services they need, replaced by printing ones.
#include "oracle.h"

int ora_now = 1000;
void Cbuf_InsertText( const char *text );
static cvar_t *developer;
cvar_t *com_cl_running, *com_sv_running, *com_timescale, *cl_packetdelay, *sv_packetdelay, *cl_shownet;
qboolean com_errorEntered;

void QDECL Com_Printf( const char *fmt, ... ) {
	va_list ap;
	va_start( ap, fmt );
	vprintf( fmt, ap );
	va_end( ap );
}

void QDECL Com_DPrintf( const char *fmt, ... ) {
	va_list ap;
	if ( !developer || !developer->integer ) return;
	va_start( ap, fmt );
	vprintf( fmt, ap );
	va_end( ap );
}

void QDECL Com_Error( int code, const char *fmt, ... ) {
	va_list ap;
	printf( "ERROR %d ", code );
	va_start( ap, fmt );
	vprintf( fmt, ap );
	va_end( ap );
	printf( "\n" );
	longjmp( ora_jmp, 1 );
}

#undef Z_Free
#undef S_Malloc
void Z_Free( void *p ) { free( p ); }
void *S_Malloc( int n ) { return calloc( 1, n ); }
void *S_MallocDebug( int n, char *label, char *file, int line ) { return calloc( 1, n ); }
char *CopyString( const char *s ) { return strdup( s ); }
int Sys_Milliseconds( void ) { return ora_now; }
void Sys_SendPacket( int length, const void *data, netadr_t to ) {}
qboolean Sys_StringToAdr( const char *s, netadr_t *a, netadrtype_t family ) { return qfalse; }
const char *NET_AdrToString( netadr_t a ) { return a.type == NA_LOOPBACK ? "loopback" : "?"; }
qboolean CL_GameCommand( void ) { return qfalse; }
qboolean SV_GameCommand( void ) { return qfalse; }
qboolean UI_GameCommand( void ) { return qfalse; }
void CL_ForwardCommandToServer( const char *s ) { printf( "FORWARD %s\n", s ); }
void Field_CompleteFilename( const char *a, const char *b, char *c, qboolean d, qboolean e ) {}
void Field_CompleteCommand( char *a, qboolean b, qboolean c ) {}
int FS_Write( const void *b, int len, fileHandle_t f ) { fwrite( b, 1, len, stdout ); return len; }
void FS_FreeFile( void *p ) {}

long FS_ReadFile( const char *name, void **out ) {
	*out = NULL;
	if ( !strcmp( name, "auto.cfg" ) ) *out = "seta from_file 1\nset x \"a b\"; echo nested $x\nwait\necho after wait\n";
	return *out ? 1 : -1;
}

static void tok_f( void ) {
	int i;
	printf( "argc %d", Cmd_Argc() );
	for ( i = 0; i < Cmd_Argc(); i++ ) printf( " [%s]", Cmd_Argv( i ) );
	printf( " args [%s] from2 [%s] cmd [%s]\n", Cmd_Args(), Cmd_ArgsFrom( 2 ), Cmd_Cmd() );
}

static void sanitize_f( void ) {
	Cmd_Args_Sanitize();
	tok_f();
}

static void update( vmCvar_t *v ) {
	TRY {
		Cvar_Update( v );
		printf( "vm %d %d %g %d [%s]\n", v->handle, v->modificationCount, v->value, v->integer, v->string );
	}
}

static void info( void ) {
	static char s[BIG_INFO_STRING];
	static char big[BIG_INFO_STRING + 10];
	const char *head;
	char key[BIG_INFO_STRING], value[BIG_INFO_STRING];
	int i;
	strcpy( s, "\\a\\1\\B\\two\\empty\\\\c\\3" );
	// one at a time: the results share buffers
	printf( "[%s]", Info_ValueForKey( s, "A" ) );
	printf( " [%s]", Info_ValueForKey( s, "b" ) );
	printf( " [%s]", Info_ValueForKey( s, "empty" ) );
	printf( " [%s]", Info_ValueForKey( s, "c" ) );
	printf( " [%s]\n", Info_ValueForKey( s, "no" ) );
	printf( "[%s]\n", Info_ValueForKey( "x\\y\\z", "x" ) );
	for ( head = s; *head; ) { Info_NextPair( &head, key, value ); printf( "%s=%s\n", key, value ); }
	Info_SetValueForKey( s, "b", "2" ); printf( "%s\n", s );
	Info_SetValueForKey( s, "new", "n" ); printf( "%s\n", s );
	Info_SetValueForKey( s, "a", "" ); printf( "%s\n", s );
	Info_SetValueForKey( s, "a;", "x" ); printf( "%s\n", s );
	Info_SetValueForKey( s, "a", "x\"y" ); printf( "%s\n", s );
	Info_SetValueForKey( s, "a", "x\\y" ); printf( "%s\n", s );
	Info_SetValueForKey_Big( s, "big", "" ); printf( "%s\n", s );
	Info_SetValueForKey_Big( s, "C", "three" ); printf( "%s\n", s );
	Info_RemoveKey( s, "EMPTY" ); printf( "%s\n", s );
	printf( "%d %d %d\n", Info_Validate( "abc" ), Info_Validate( "a;b" ), Info_Validate( "a\nb" ) );
	for ( i = 0; i < 1010; i++ ) big[i] = 'v';
	big[1010] = 0;
	Info_SetValueForKey( s, "long", big ); printf( "%s\n", s );
	for ( ; i < BIG_INFO_STRING; i++ ) big[i] = 'v';
	TRY Info_ValueForKey( big, "x" );
	TRY Info_SetValueForKey( big, "x", "y" );
}

static const char *strs[] = { "", "a", "A", "b", "abc", "ABD", "models/players/x.md3", "models.x/readme", ".cfg", "maps/q3dm1.BSP", "^1red^7white^", "^^1x", "^x", "z\x80\xff" };

static void strings( void ) {
	static const char *nums[] = { "1", "-1.5", "  12abc", "1e3", ".5", "5.", "0x1F", "+7", "", "abc", "1e", "-", "3.14159265358979", "16777217", "0.1", "1e-3x", "-0", "123456.789", "inf", "nan", "1.0 " };
	static const float outs[] = { 0.5f, 0.1f, 1.0f / 128.0f, 3.0f / 128.0f, 123456.789f, -2.25f, 1e10f, 3e38f, 1e-7f, 5e-7f, 0.9999999f, -0.0000001f };
	char out[64];
	int i, j;
	for ( i = 0; i < ARRAY_LEN( strs ); i++ ) {
		for ( j = 0; j < ARRAY_LEN( strs ); j++ )
			printf( "%d %d %d %d ", Q_stricmp( strs[i], strs[j] ), Q_stricmpn( strs[i], strs[j], 1 ), Q_strncmp( strs[i], strs[j], 2 ), COM_CompareExtension( strs[i], strs[j] ) );
		printf( "%d [%s] [%s]", Q_PrintStrlen( strs[i] ), COM_SkipPath( (char *)strs[i] ), COM_GetExtension( strs[i] ) );
		COM_StripExtension( strs[i], out, sizeof( out ) );
		printf( " [%s]", out );
		strcpy( out, strs[i] );
		COM_DefaultExtension( out, sizeof( out ), ".cfg" );
		printf( " [%s]", out );
		strcpy( out, strs[i] );
		printf( " [%s]\n", Q_CleanStr( out ) );
	}
	for ( i = 0; i < ARRAY_LEN( nums ); i++ ) {
		float f = atof( nums[i] );
		int n = Q_isanumber( nums[i] );
		if ( f != f ) f = 0;
		ora_words( "atof", &f, 1 );
		printf( "%d %d\n", atoi( nums[i] ), n );
	}
	for ( i = 0; i < ARRAY_LEN( outs ); i++ ) printf( "%f\n", outs[i] );
	for ( i = 0; i < 300; i++ ) {
		floatint_t f;
		f.i = ora_next() & 0x7fffffff;
		if ( i & 1 ) f.f = ora_float( 1.0f / ( 1 << ( i % 24 ) ) );
		if ( ( f.i >> 23 & 255 ) == 255 ) continue;
		printf( "%f\n", f.f );
	}
	{
		static const char *pats[] = { "*", "a*", "*b*c", "?b", "[a-c]b", "[[x", "ab[!", "CG_*", "*fov" };
		static const char *names[] = { "abc", "cg_fov", "bb", "", "[x", "ab" };
		for ( i = 0; i < ARRAY_LEN( pats ); i++ )
			for ( j = 0; j < ARRAY_LEN( names ); j++ )
				printf( "%d%d ", Com_Filter( (char *)pats[i], (char *)names[j], 0 ), names[j][0] ? Com_Filter( (char *)pats[i], (char *)names[j], 1 ) : 0 );
		printf( "\n%d %d %d\n", Com_HexStrToInt( "0x1fE" ), Com_HexStrToInt( "12" ), Com_HexStrToInt( "0xg" ) );
	}
	{
		char prog[] = "  // gone\n a   b /* x\n y */ \"q  // r\"\r\n\r\nc /**/ d ";
		i = COM_Compress( prog );
		printf( "%d [%s]\n", i, prog );
	}
}

void ora_console( void ) {
	static char line[4096];
	static vmCvar_t vc[4];
	FILE *f;
	fileHandle_t h = 0;
	int i;

	strings();
	info();
	Cbuf_Init();
	Cmd_Init();
	Cvar_Init();
	Cmd_AddCommand( "tok", tok_f );
	Cmd_AddCommand( "tok", tok_f );
	Cmd_AddCommand( "sanitize", sanitize_f );
	Cmd_AddCommand( "vmcmd", NULL );
	Cmd_AddCommand( "vmcmd", NULL );
	developer = Cvar_Get( "developer", "0", CVAR_TEMP );
	Cvar_Get( "r_mode", "3", CVAR_ARCHIVE | CVAR_LATCH );
	Cvar_Get( "g_cheat", "7", CVAR_CHEAT );
	Cvar_Get( "g_init", "i", CVAR_INIT );
	Cvar_Get( "hostname", "noname", CVAR_SERVERINFO | CVAR_ARCHIVE );
	Cvar_Get( "gravity", "800", CVAR_SERVERINFO );
	Cvar_Get( "secret", "s", CVAR_PROTECTED );
	Cvar_Get( "keep", "k", CVAR_NORESTART );
	Cvar_SetDescription( Cvar_Get( "described", "1.5", CVAR_USERINFO ), "about it" );
	Cvar_CheckRange( Cvar_Get( "ranged", "50", 0 ), 0, 100, qtrue );
	Cvar_CheckRange( Cvar_Get( "ranged2", "5", 0 ), 0.5f, 1.25f, qfalse );
	TRY Cvar_Register( &vc[0], "vm_a", "1", CVAR_ARCHIVE | CVAR_ROM );
	TRY Cvar_Register( &vc[1], "gravity", "900", CVAR_USER_CREATED | CVAR_PROTECTED );
	TRY Cvar_Register( &vc[2], "secret", "x", 0 );
	for ( i = 0; i < 3; i++ ) update( &vc[i] );
	TRY Cvar_SetSafe( "secret", "y" );
	TRY Cvar_SetSafe( "vm_a", "y" );
	TRY Cmd_RemoveCommandSafe( "tok" );
	TRY Cmd_RemoveCommandSafe( "vmcmd" );
	Cmd_AddCommand( "vmcmd", NULL );

	f = fopen( "script.txt", "r" );
	while ( fgets( line, sizeof( line ), f ) ) {
		// "@" lines are fed without their newline and not run yet; "!" lines go to the front
		if ( line[0] == '@' ) { line[strlen( line ) - 1] = 0; Cbuf_AddText( line + 1 ); continue; }
		if ( line[0] == '!' ) { line[strlen( line ) - 1] = 0; Cbuf_InsertText( line + 1 ); continue; }
		printf( "> %s", line );
		Cbuf_AddText( line );
		TRY Cbuf_Execute();
		for ( i = 0; i < 3; i++ ) if ( vc[i].string[0] ) update( &vc[i] );
		printf( "flags %x\n", cvar_modifiedFlags );
		cvar_modifiedFlags = 0;
	}
	Cvar_WriteVariables( h );
	printf( "%s\n", Cvar_InfoString( CVAR_SERVERINFO ) );
	printf( "%s\n", Cvar_InfoString_Big( CVAR_SYSTEMINFO ) );
	printf( "%s\n", Cvar_InfoString( CVAR_USERINFO ) );
	Cvar_SetValue( "gravity", 12.5f );
	Cvar_SetValue( "gravity", -3 );
	Cvar_Get( "r_mode", "3", CVAR_LATCH );
	printf( "%s %x %x\n", Cvar_VariableString( "R_MODE" ), Cvar_Flags( "r_mode" ), Cvar_Flags( "nothing" ) );
	Cvar_Set( "sv_cheats", "0" );
	Cvar_SetCheatState();
	Cvar_Restart( qtrue );
	Cbuf_AddText( "cvarlist\n" );
	Cbuf_Execute();
	for ( i = 0; i < 3; i++ ) update( &vc[i] );
	Cvar_ForceReset( "gravity" );
	printf( "%s\n", Cvar_VariableString( "gravity" ) );
}

// Tokens, MD5, JSON, more string helpers and tab completion.
#include "oracle.h"
#define JSON_IMPLEMENTATION
#include "json.h"

cvar_t *con_autochat;

static const byte *file_data;
static int file_size, file_at;
long FS_BaseDir_FOpenFileRead( const char *name, fileHandle_t *f ) { *f = 1; file_at = 0; return file_size; }
int FS_Read2( void *out, int len, fileHandle_t f ) { return 0; }
int FS_Read( void *out, int len, fileHandle_t f ) {
	if ( len > file_size - file_at ) len = file_size - file_at;
	memcpy( out, file_data + file_at, len );
	file_at += len;
	return len;
}
void FS_FCloseFile( fileHandle_t f ) {}

static const char *scripts[] = {
	"one two\n\nthree // gone\nfour /* a\nb */ five \"quoted text\nmore\" \"\" six{ } {",
	"a\n b // x\n\n c\n\"unclosed\n",
	"/* never closed\n",
	"x /",
	"tail // comment",
	"z\x80y \xff q\r\n\"\x81\x82\"",
	"\n\n\nfar",
	"{ a { b } \"}\" c } after\nrest of it\nlast",
	"( 1 2.5 -3 ) ( ( 1 2 ) ( 3 4 ) ) ( ( ( 1 2 ) ) ( ( 5 6e1 ) ) ) [ 1",
	"",
};

static void tokens( const char *s, int mode ) {
	char *p = (char *)s;
	int i;
	COM_BeginParseSession( "name" );
	for ( i = 0; i < 24; i++ ) {
		char *t = COM_ParseExt( &p, mode == 0 || ( mode == 2 && i % 3 == 0 ) );
		// an unclosed string leaves the pointer behind the end of the text
		if ( p && p > s + strlen( s ) ) p = (char *)s + strlen( s );
		printf( "token %d %d %d %d [%s]\n", p ? (int)( p - s ) : -1, COM_GetCurrentParseLine(), p == NULL, (int)strlen( t ), t );
		if ( !p ) break;
	}
}

static const char *docs[] = {
	"{\"a\": 1, \"b\" : [1, 2.5, -3e2, \"four\", true, false, null], \"c\": {\"d\": {\"e\": \"deep\"}, \"a\": 9}, \"s\": \"q\\\"uote\" , \"last\": 12}  ",
	"[[1,[2,3]],{\"x\":[]},[],{}, 7 ] ",
	"\"plain\"",
	"{\"cut\": [1, 2",
	"{\"cut\": \"str",
	"{a:1 b:2,\"c\":3]",
	"[tail, 0x10, 1.9, -1.9, \"77\", \"8.5\", nope] ",
	"",
	"   {\"x\":1}",
	"[1,2,3]x",
};

static void json( const char *s ) {
	const char *end = s + strlen( s ), *v, *list[32];
	static const char *names[] = { "a", "b", "c", "s", "last", "cut", "x" };
	char out[64];
	int i, n = 0;
	for ( v = JSON_ArrayGetFirstValue( s, end ); v && n < 32; v = JSON_ArrayGetNextValue( v, end ) ) {
		unsigned len = JSON_ValueGetString( v, end, out, sizeof( out ) );
		float f = JSON_ValueGetFloat( v, end );
		printf( "value %d %d %u [%s] %d ", (int)( v - s ), JSON_ValueGetType( v, end ), len, out, JSON_ValueGetInt( v, end ) );
		ora_words( "f", &f, 1 );
		n++;
	}
	printf( "count %d %d %d\n", n, JSON_ArrayGetIndex( s, end, list, 32 ), JSON_ValueGetType( s, end ) );
	for ( i = 0; i < 4; i++ ) { v = JSON_ArrayGetValue( s, end, i ); printf( "%d ", v ? (int)( v - s ) : -1 ); }
	for ( i = 0; i < ARRAY_LEN( names ); i++ ) { v = JSON_ObjectGetNamedValue( s, end, names[i] ); printf( "%d ", v ? (int)( v - s ) : -1 ); }
	printf( "\n" );
}

static void matrix( void ) {
	char *p = (char *)scripts[8], *s = p;
	float m[8];
	TRY {
		Parse1DMatrix( &p, 3, m );
		ora_words( "m1", m, 3 );
		Parse2DMatrix( &p, 2, 2, m );
		ora_words( "m2", m, 4 );
		Parse3DMatrix( &p, 2, 1, 2, m );
		ora_words( "m3", m, 4 );
		printf( "at %d\n", (int)( p - s ) );
		Parse1DMatrix( &p, 3, m );
	}
}

void ora_text( void ) {
	static char big[3000];
	static const char *words[] = { "", "a", "Hello There", "one;two; three", "  lead", "x\xe9y" };
	char out[64];
	int i, j;
	for ( i = 0; i < ARRAY_LEN( scripts ); i++ )
		for ( j = 0; j < 3; j++ ) tokens( scripts[i], j );
	for ( i = 0; i < 2999; i++ ) big[i] = i % 1500 == 1499 ? ' ' : 'a' + i % 26;
	tokens( big, 0 );
	big[0] = '"';
	big[1499] = '"';
	tokens( big, 0 );
	for ( i = 0; i < 2; i++ ) {
		char *p = (char *)scripts[7] + i;
		COM_BeginParseSession( "name" );
		j = SkipBracedSection( &p, i );
		printf( "braces %d %d %d\n", j, (int)( p - scripts[7] ), COM_GetCurrentParseLine() );
		SkipRestOfLine( &p );
		printf( "line %d %d\n", (int)( p - scripts[7] ), COM_GetCurrentParseLine() );
	}
	matrix();
	COM_BeginParseSession( "name" );
	COM_ParseError( "bad %d", 5 );
	COM_ParseWarning( "odd" );
	for ( i = 0; i < ARRAY_LEN( words ); i++ ) {
		const char *found = Q_stristr( words[i], "TH" );
		char copy[64];
		strcpy( copy, words[i] );
		printf( "words [%s] %d %d %d %d %d\n", Q_strupr( copy ), found ? (int)( found - words[i] ) : -1, Q_CountChar( words[i], 'e' ),
			(int)( Com_SkipCharset( (char *)words[i], " H" ) - words[i] ), (int)( Com_SkipTokens( (char *)words[i], 1, " ;" ) - words[i] ),
			(int)( Com_SkipTokens( (char *)words[i], 2, " ;" ) - words[i] ) );
	}
	for ( i = 60; i < 70; i++ ) {
		static char line[80];
		for ( j = 0; j < i; j++ ) line[j] = 'A' + j % 50;
		line[i] = 0;
		Com_TruncateLongString( out, line );
		printf( "%s\n", out );
	}
	for ( i = 0; i < 300; i++ ) {
		static byte data[2000];
		int size = i < 200 ? i : 200 + i * 6;
		for ( j = 0; j < size; j++ ) data[j] = ora_next();
		file_data = data;
		file_size = size;
		printf( "md5 %s ", Com_MD5File( "f", i % 3 ? 0 : size / 2, i % 5 ? NULL : "salt", i % 5 ? 0 : 4 ) );
		printf( "%s\n", Com_MD5File( "f", size + 5, NULL, 0 ) );
	}
	for ( i = 0; i < ARRAY_LEN( docs ); i++ ) json( docs[i] );
}

static const char *keys[] = { "TAB", "ENTER", "SPACE", "MOUSE1", "MOUSE2", "MWHEELUP" };
void Key_KeynameCompletion( void ( *callback )( const char *s ) ) {
	int i;
	for ( i = 0; i < ARRAY_LEN( keys ); i++ ) callback( keys[i] );
}
qboolean Key_GetOverstrikeMode( void ) { return qfalse; }

static char **FS_ListFilteredFiles( const char *path, const char *ext, char *filter, int *count, qboolean sort, qboolean any ) {
	static char files[8][32];
	static char *list[8];
	const char *maps[] = { "q3dm17.bsp", "Q3dm1.bsp", "pro\\b.bsp", "pro/a.bsp", "q3ctf1.bsp", "zed.bsp" };
	const char *cfgs[] = { "autoexec.cfg", "q3config.cfg" };
	int i;
	printf( "list [%s] [%s] [%s] %d\n", path, ext, filter ? filter : "", any );
	*count = !strcmp( ext, "bsp" ) ? 6 : 2;
	for ( i = 0; i < *count; i++ ) list[i] = strcpy( files[i], *count == 6 ? maps[i] : cfgs[i] );
	return list;
}
void FS_FreeFileList( char **list ) {}
#undef Z_Malloc
#define Z_Malloc( n ) calloc( 1, n )
#undef Z_Free
#define Z_Free free
#include "part_complete.h"

static const char *players[] = { "Anna", "annabel", "Bob the 3rd", "x\xe9" };
static int player_count;
static void say_complete( char *args, int argNum ) {
	if ( argNum == 2 ) Field_CompletePlayerName( players, player_count );
}

static const char *lines[] = {
	"", " ", "\\", "a", "al", "ALI", "\\ali", "/ali", "alias1", "zzz", "sv_", "sv_f", "\\sv_floodprotect", "x;ali", "tok 1;ali", "tok 1; sv_f",
	"tok ", "tok x", "set ", "set sv_", "set sv_f", "set sv_f 1", "vstr ali", "exec ", "exec a", "exec q3", "map q", "map pro/", "map z", "map Q3DM1", "map none",
	"bind ", "bind M", "bind mw", "bind TAB al", "bind TAB sv_f", "bind TAB echo sv_", "unbind MOUSE", "unbind MOUSE1 x", "rcon map", "rcon sv_f", "rcon x y",
	"sayto ", "sayto a", "sayto anna", "sayto Annabel", "sayto bob", "sayto q", "sayto x", "\"ali", "\"ali\"", " \"set sv_f", "reset long", "long",
	"/set sv_", "unknown sv_", "map q;", "map q;;ali",
};

static void print_field( const field_t *f ) { printf( "[%s] %d\n", f->buffer, f->cursor ); }

void ora_complete( void ) {
	static field_t f;
	char name[64], raw[64];
	int i, j, full;
	Cbuf_Init();
	Cmd_Init();
	Cvar_Init();
	con_autochat = Cvar_Get( "con_autochat", "1", 0 );
	Cvar_Get( "sv_floodProtect", "1", 0 );
	Cvar_Get( "sv_fps", "20", 0 );
	Cvar_Get( "alive", "very", 0 );
	Cvar_Get( "longvalue", "0123456789012345678901234567890123456789012345678901234567890123456789012345", 0 );
	for ( i = 0; i < 3; i++ ) Cmd_AddCommand( va( "alias%d", i ), NULL );
	Cmd_AddCommand( "tok", NULL );
	Cmd_AddCommand( "map", NULL );
	Cmd_SetCommandCompletionFunc( "map", SV_CompleteMapName );
	Cmd_AddCommand( "bind", NULL );
	Cmd_SetCommandCompletionFunc( "bind", Key_CompleteBind );
	Cmd_AddCommand( "unbind", NULL );
	Cmd_SetCommandCompletionFunc( "unbind", Key_CompleteUnbind );
	Cmd_AddCommand( "rcon", NULL );
	Cmd_SetCommandCompletionFunc( "rcon", CL_CompleteRcon );
	Cmd_AddCommand( "sayto", NULL );
	Cmd_SetCommandCompletionFunc( "sayto", say_complete );
	for ( j = 0; j < 2; j++ ) {
		Cvar_Set( "con_autochat", j ? "0" : "1" );
		for ( player_count = 0; player_count < 5; player_count += j ? 9 : player_count ? 3 : 1 )
			for ( i = 0; i < ARRAY_LEN( lines ); i++ ) {
				Field_Clear( &f );
				strcpy( f.buffer, lines[i] );
				f.cursor = strlen( f.buffer );
				Field_AutoComplete( &f );
				print_field( &f );
				if ( i % 4 == 0 ) { Field_AutoComplete( &f ); print_field( &f ); }
			}
	}
	Cvar_Set( "con_autochat", "1" );
	for ( full = 240; full < 256; full++ ) {
		Field_Clear( &f );
		for ( i = 0; i < full; i++ ) f.buffer[i] = 'x';
		memcpy( f.buffer, "tok ;", 5 );
		memcpy( f.buffer + full - 7, ";sv_flo", 7 );
		f.cursor = full;
		Field_AutoComplete( &f );
		print_field( &f );
	}
	for ( i = 0; i < 40; i++ ) {
		int len = ora_next() % 14;
		for ( j = 0; j < len; j++ ) raw[j] = ora_next() % 3 ? 33 + ora_next() % 90 : 1 + ora_next() % 255;
		raw[len] = 0;
		Com_PlayerNameToFieldString( name, 1 + i, raw );
		printf( "%s\n", name );
		Com_FieldStringToPlayerName( raw, 1 + i % 20, name );
		ora_hex( raw, strlen( raw ) );
	}
}

// Records made-up pictures and sound with the unmodified cl_avi.c.
//   avi_oracle OUT MOTION_JPEG SOUND
#include "cl_avi.c"

clientStatic_t cls; refexport_t re; dma_t dma;
static cvar_t rate, jpeg; cvar_t *cl_aviFrameRate = &rate, *cl_aviMotionJpeg = &jpeg;
static int sound;
static byte files[3][1 << 20]; static int at[3], length[3];

void QDECL Com_Printf( const char *f, ... ) { va_list a; va_start( a, f ); vprintf( f, a ); va_end( a ); }
void QDECL Com_Error( int code, const char *f, ... ) { exit( 1 ); }
int Cvar_VariableIntegerValue( const char *n ) { return sound; }
char *Cvar_VariableString( const char *n ) { return "base"; }
static int slot( const char *n ) { return strstr( n, INDEX_FILE_EXTENSION ) ? 2 : 1; }
fileHandle_t FS_FOpenFileWrite_HomeData( const char *n ) { int f = slot( n ); at[f] = length[f] = 0; return f; }
long FS_FOpenFileRead( const char *n, fileHandle_t *f, qboolean u ) { *f = slot( n ); at[*f] = 0; return length[*f]; }
int FS_Write( const void *b, int l, fileHandle_t f ) { memcpy( files[f] + at[f], b, l ); at[f] += l; if ( at[f] > length[f] ) length[f] = at[f]; return l; }
int FS_Read( void *b, int l, fileHandle_t f ) { memcpy( b, files[f] + at[f], l ); at[f] += l; return l; }
int FS_Seek( fileHandle_t f, long o, int w ) { at[f] = o; return 0; }
void FS_FCloseFile( fileHandle_t f ) {}
void FS_Remove_HomeData( const char *n ) {}
void *Z_MallocDebug( int n, char *label, char *file, int line ) { return calloc( n, 1 ); }
void Z_Free( void *p ) { free( p ); }

int main( int argc, char **argv ) {
	static byte picture[4096]; static short pcm[2000];
	int n, i; FILE *f;
	rate.integer = 25; jpeg.integer = atoi( argv[2] ); sound = atoi( argv[3] );
	cls.glconfig.vidWidth = 50; cls.glconfig.vidHeight = 34;
	dma.speed = 8000; dma.channels = 2; dma.samplebits = 16;
	CL_OpenAVIForWriting( "videos/sample.avi" );
	for ( n = 0; n < 12; n++ ) {
		int frames = 130 + n * 17, size = 700 + n * 31;
		for ( i = 0; i < frames * 2; i++ ) pcm[i] = (short)( n * 1000 + i * 37 );
		CL_WriteAVIAudioFrame( (byte *)pcm, frames * 4 );
		for ( i = 0; i < size; i++ ) picture[i] = (byte)( n + i * 3 );
		CL_WriteAVIVideoFrame( picture, size );
	}
	CL_CloseAVI();
	f = fopen( argv[1], "wb" ); fwrite( files[1], 1, length[1], f ); fclose( f );
	return 0;
}

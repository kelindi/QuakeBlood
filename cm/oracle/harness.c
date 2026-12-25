// Runs the original C collision code on generated cases and prints what it answered.
// The Blood side (cm/cases_tests.blood) generates the same cases and must agree bit for bit.
//
//   oracle hash   MAP.bsp BLOCKS SAMPLES NAME  fixture text for one map
//   oracle dump   MAP.bsp FROM TO          one line per case, to find a mismatch
//   oracle bench  MAP.bsp CASES ROUNDS     traces per second
//   oracle made COUNT                      made-up maps 0 .. COUNT, with every cvar combination
//   oracle patches SEED COUNT              patch generation alone, up to C's limits
//   oracle faults                          what C says about damaged maps and bad arguments
//   oracle windings COUNT                  hash of the polygon code
//   oracle angles COUNT                    hash of AngleVectors over many angles
#include "cm_local.h"
#include "cm_patch.h"
#include <time.h>
#include <setjmp.h>

int CM_PointLeafnum_r( const vec3_t p, int num );

// ---- the few engine services cm_*.c needs ----
static struct { char name[32]; cvar_t v; } cvars[16];
cvar_t *Cvar_Get( const char *name, const char *value, int flags ) {
	int i; for ( i = 0; cvars[i].name[0]; i++ ) if ( !strcmp( cvars[i].name, name ) ) return &cvars[i].v;
	strcpy( cvars[i].name, name ); cvars[i].v.value = atof( value ); cvars[i].v.integer = atoi( value );
	if ( !strcmp( name, "r_debugSurface" ) ) cvars[i].v.integer = 1;
	return &cvars[i].v;
}
static void set_cvar( const char *name, int value ) { cvar_t *v = Cvar_Get( name, "0", 0 ); v->integer = value; v->value = value; }
static jmp_buf caught; static int catching; static char error_text[1024];
void QDECL Com_Error( int code, const char *fmt, ... ) {
	va_list a; va_start( a, fmt ); vsnprintf( error_text, sizeof( error_text ), fmt, a ); va_end( a );
	if ( strstr( error_text, "bad parameters" ) ) strcpy( strrchr( error_text, ',' ), ")" );	// it ends in a pointer
	if ( catching ) longjmp( caught, 1 );
	fprintf( stderr, "%s\n", error_text ); exit( 3 );
}
// everything printed, hashed: 1 for developer lines, then the text
static uint64_t said; static int chops;
static void said_start( void ) { said = 0xcbf29ce484222325ull; }
static void say( int developer, const char *fmt, va_list a ) {
	char text[1024], *c; vsnprintf( text, sizeof( text ), fmt, a );
	if ( !strncmp( text, "winding chopped", 15 ) ) { chops++; return; }
	said = ( said ^ developer ) * 0x100000001b3ull; for ( c = text; *c; c++ ) said = ( said ^ (byte)*c ) * 0x100000001b3ull;
}
void QDECL Com_Printf( const char *fmt, ... ) { va_list a; va_start( a, fmt ); say( 0, fmt, a ); va_end( a ); }
void QDECL Com_DPrintf( const char *fmt, ... ) { va_list a; va_start( a, fmt ); say( 1, fmt, a ); va_end( a ); }
// One block, like the real hunk: submodels store their index lists as offsets from cm.leafbrushes.
static byte hunk[256 << 20] __attribute__(( aligned( 32 ) )); static size_t hunk_used;
void *Hunk_Alloc( int size, ha_pref p ) {
	void *at = hunk + hunk_used; hunk_used += ( (size_t)size + 31 ) & ~(size_t)31;
	if ( hunk_used > sizeof( hunk ) ) exit( 5 );
	return at;
}
void *Z_Malloc( int size ) { return calloc( 1, size ); }
void Z_Free( void *p ) { free( p ); }
void BotDrawDebugPolygons( void (*d)(int, int, float *), int v ) {}
static byte *file_data; static int file_len, keep_made;
static void make_map( uint32_t seed ); static long made_result( void **buf );
long FS_ReadFile( const char *path, void **buf ) {
	FILE *f;
	if ( !strncmp( path, "made:", 5 ) ) { if ( !keep_made ) make_map( atoi( path + 5 ) ); return made_result( buf ); }
	f = fopen( path, "rb" ); if ( !f ) { *buf = NULL; return -1; }
	fseek( f, 0, SEEK_END ); file_len = ftell( f ); rewind( f );
	file_data = malloc( file_len ); if ( fread( file_data, 1, file_len, f ) != file_len ) exit( 4 );
	fclose( f ); *buf = file_data; return file_len;
}
void FS_FreeFile( void *b ) {}

// ---- hashing: FNV-1a over 32-bit words ----
static uint64_t h;
static void mix( uint32_t v ) { h = ( h ^ v ) * 0x100000001b3ull; }
static uint32_t bits( float f ) { uint32_t u; memcpy( &u, &f, 4 ); return u; }
static void mixf( float f ) { mix( bits( f ) ); }
static void hash_start( void ) { h = 0xcbf29ce484222325ull; }

// ---- case generator, mirrored in Blood ----
static uint32_t rs;
static uint32_t rnd( void ) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static uint32_t below( uint32_t n ) { return rnd() % n; }
static float unit( void ) { return (float)( rnd() >> 8 ) * ( 1.0f / 16777216.0f ); }
static float span( float lo, float hi ) { float u = unit(); return lo + u * ( hi - lo ); }
static float eighth( int r ) { return (float)( (int)below( 2 * r + 1 ) - r ) * 0.125f; }

static dsurface_t *surfs; static drawVert_t *verts; static int *patches, npatches;

static void anchor( vec3_t o ) {
	uint32_t k = below( 8 ); int i;
	if ( k < 2 ) {
		for ( i = 0; i < 3; i++ ) o[i] = span( cm.cmodels[0].mins[i], cm.cmodels[0].maxs[i] );
	} else if ( k < 5 && npatches ) {
		dsurface_t *s = &surfs[ patches[ below( npatches ) ] ];
		drawVert_t *v = &verts[ s->firstVert + below( s->patchWidth * s->patchHeight ) ];
		for ( i = 0; i < 3; i++ ) o[i] = v->xyz[i] + eighth( 512 );
	} else {
		cbrush_t *b = &cm.brushes[ below( cm.numBrushes ) ]; uint32_t c;
		for ( i = 0; i < 3; i++ ) {
			c = below( 3 );
			o[i] = c == 0 ? b->bounds[0][i] : c == 1 ? b->bounds[1][i] : span( b->bounds[0][i], b->bounds[1][i] );
		}
		c = below( 4 );
		if ( c == 1 ) o[2] += 24.125f;
		else if ( c > 1 ) for ( i = 0; i < 3; i++ ) o[i] += eighth( c == 2 ? 8 : 256 );
	}
}

typedef struct {
	vec3_t start, end, mins, maxs, origin, angles, bmins, bmaxs;
	int model, capsule, mask, transformed;	// model -1: temp box, -2: temp capsule
} case_t;
static const int masks[6] = { -1, 0x2010001, 0x6000001, 1, 0x10000, 0x2000039 };

static void make_case( case_t *c ) {
	int i; uint32_t k;
	memset( c, 0, sizeof( *c ) );
	k = below( 8 );
	if ( k == 2 || k == 3 || k == 4 ) {
		VectorSet( c->mins, -15, -15, -24 ); VectorSet( c->maxs, 15, 15, k == 4 ? 16 : 32 );
	} else if ( k == 5 ) {
		VectorSet( c->mins, -4, -4, -4 ); VectorSet( c->maxs, 4, 4, 4 );
	} else if ( k == 6 ) {
		for ( i = 0; i < 3; i++ ) { c->mins[i] = -(float)below( 64 ); c->maxs[i] = (float)below( 64 ) * 0.5f; }
	} else if ( k == 7 ) {
		c->mins[0] = -(float)below( 100 ); c->mins[1] = -(float)below( 4 );
		c->maxs[0] = (float)below( 100 ); c->maxs[1] = (float)below( 4 ); c->maxs[2] = (float)below( 3 );
	}
	c->capsule = below( 4 ) == 0;
	c->mask = masks[ below( 6 ) ];
	k = below( 16 );
	if ( k >= 9 && k <= 11 && cm.numSubModels > 1 ) c->model = 1 + below( cm.numSubModels - 1 );
	else if ( k == 12 || k == 13 ) c->model = -1;
	else if ( k == 14 ) c->model = -2;
	c->transformed = c->model ? below( 4 ) != 0 : k == 15;
	if ( c->model < 0 ) {
		VectorSet( c->bmins, -16, -16, -24 ); VectorSet( c->bmaxs, 16, 16, (float)below( 40 ) );
	} else if ( c->model ) {
		VectorCopy( cm.cmodels[c->model].mins, c->bmins ); VectorCopy( cm.cmodels[c->model].maxs, c->bmaxs );
	}
	if ( c->transformed ) {
		if ( below( 2 ) ) for ( i = 0; i < 3; i++ ) c->origin[i] = eighth( 4096 );
		k = below( 4 );
		if ( k == 1 ) c->angles[1] = (float)( below( 4 ) * 90 );
		else if ( k == 2 ) for ( i = 0; i < 3; i++ ) c->angles[i] = span( -360, 360 );
		else if ( k == 3 ) { i = below( 3 ); c->angles[i] = eighth( 64 ); }
	}
	if ( c->model ) {
		for ( i = 0; i < 3; i++ ) { c->start[i] = span( c->bmins[i], c->bmaxs[i] ); c->start[i] += eighth( 256 ); c->start[i] += c->origin[i]; }
	} else anchor( c->start );
	VectorCopy( c->start, c->end );
	k = below( 8 );
	if ( k == 1 ) anchor( c->end );
	else if ( k == 2 ) c->end[2] -= span( 0, 1024 );
	else if ( k == 3 ) { i = below( 3 ); c->end[i] += eighth( 4096 ); }
	else if ( k == 4 ) for ( i = 0; i < 3; i++ ) c->end[i] += eighth( 64 );
	else if ( k == 5 ) for ( i = 0; i < 3; i++ ) c->end[i] += eighth( 16 ) * 0.01f;
	else if ( k > 5 ) for ( i = 0; i < 3; i++ ) c->end[i] += span( -1024, 1024 );
}

static int case_model( case_t *c ) {
	return c->model < 0 ? CM_TempBoxModel( c->bmins, c->bmaxs, c->model == -2 ) : c->model;
}
static void run_trace( case_t *c, trace_t *t ) {
	int m = case_model( c );
	if ( c->transformed ) CM_TransformedBoxTrace( t, c->start, c->end, c->mins, c->maxs, m, c->mask, c->origin, c->angles, c->capsule );
	else CM_BoxTrace( t, c->start, c->end, c->mins, c->maxs, m, c->mask, c->capsule );
}

typedef char trace_is_56_bytes[ sizeof( trace_t ) == 56 ? 1 : -1 ];
enum { WORDS = 17 };
static void run_case( int n, uint32_t *w ) {
	case_t c; trace_t t; int i, m, list[256], last, count, size; vec3_t lo, hi; cbrush_t *bl[256];
	make_case( &c );
	run_trace( &c, &t );
	memcpy( w, &t, 56 );	// trace_t, byte for byte as a game module gets it
	w[14] = CM_PointContents( c.end, 0 );
	m = case_model( &c );
	w[15] = CM_TransformedPointContents( c.start, m, c.origin, c.angles );
	w[16] = CM_PointLeafnum( c.start );
	for ( i = 0; i < WORDS; i++ ) mix( w[i] );
	if ( n % 16 == 0 ) {
		VectorAdd( c.start, c.mins, lo ); VectorAdd( c.start, c.maxs, hi );
		size = below( 3 ) == 0 ? 4 : 256;
		count = CM_BoxLeafnums( lo, hi, list, size, &last );
		mix( count ); mix( last ); for ( i = 0; i < count; i++ ) mix( list[i] );
		count = CM_BoxBrushes( lo, hi, bl, size );
		mix( count ); for ( i = 0; i < count; i++ ) mix( bl[i] - cm.brushes );
	}
}

static void mix_patch( const patchCollide_t *p ) {
	int j, k; facet_t *f;
	mix( p->numPlanes ); mix( p->numFacets );
	for ( j = 0; j < 3; j++ ) { mixf( p->bounds[0][j] ); mixf( p->bounds[1][j] ); }
	for ( j = 0; j < p->numPlanes; j++ ) { for ( k = 0; k < 4; k++ ) mixf( p->planes[j].plane[k] ); mix( p->planes[j].signbits ); }
	for ( j = 0; j < p->numFacets; j++ ) {
		f = &p->facets[j]; mix( f->surfacePlane ); mix( f->numBorders );
		for ( k = 0; k < f->numBorders; k++ ) { mix( f->borderPlanes[k] ); mix( f->borderInward[k] ); mix( f->borderNoAdjust[k] ); }
	}
}
static uint64_t hash_structures( void ) {
	int i, j; byte *b;
	hash_start();
	for ( i = 0; i < cm.numSurfaces; i++ ) {
		if ( !cm.surfaces[i] ) { mix( 0 ); continue; }
		mix( cm.surfaces[i]->contents ); mix( cm.surfaces[i]->surfaceFlags ); mix_patch( cm.surfaces[i]->pc );
	}
	for ( i = 0; i < cm.numSubModels; i++ ) { vec3_t a, z; CM_ModelBounds( i, a, z ); for ( j = 0; j < 3; j++ ) { mixf( a[j] ); mixf( z[j] ); } }
	mix( cm.numEntityChars ); for ( i = 0; i < cm.numEntityChars; i++ ) mix( (byte)cm.entityString[i] );
	mix( CM_NumClusters() ); mix( cm.clusterBytes ); mix( cm.numAreas ); mix( CM_NumInlineModels() );
	for ( i = -1; i <= cm.numClusters; i++ ) { b = CM_ClusterPVS( i ); for ( j = 0; j < cm.clusterBytes; j++ ) mix( b[j] ); }
	for ( i = 0; i < cm.numLeafs; i++ ) { mix( CM_LeafCluster( i ) ); mix( CM_LeafArea( i ) ); }
	return h;
}

static void mix_areas( void ) {
	int i, j, n; byte buf[32];
	for ( i = 0; i < cm.numAreas; i++ ) {
		for ( j = 0; j < cm.numAreas; j++ ) mix( CM_AreasConnected( i, j ) );
		memset( buf, 0, 32 ); n = CM_WriteAreaBits( buf, i ); mix( n ); for ( j = 0; j < n; j++ ) mix( buf[j] );
	}
	memset( buf, 0, 32 ); n = CM_WriteAreaBits( buf, -1 ); for ( j = 0; j < n; j++ ) mix( buf[j] );
	mix( CM_AreasConnected( -1, 0 ) );
}
// open portals between random area pairs, then close them again in the same order
static uint64_t hash_areas( int pairs ) {
	int i, a[40], b[40];
	hash_start(); mix_areas();
	for ( i = 0; i < pairs; i++ ) { a[i] = below( cm.numAreas ); b[i] = below( cm.numAreas ); CM_AdjustAreaPortalState( a[i], b[i], qtrue ); mix_areas(); }
	for ( i = 0; i < pairs; i++ ) { CM_AdjustAreaPortalState( a[i], b[i], qfalse ); mix_areas(); }
	return h;
}

static void mix_winding( winding_t *w ) {
	int i, j; mix( w ? w->numpoints : 0 );
	if ( w ) for ( i = 0; i < w->numpoints; i++ ) for ( j = 0; j < 3; j++ ) mixf( w->p[i][j] );
}
static int complaints[8];
static void mix_check( winding_t *w ) {
	static const char *texts[7] = { " points", " area", "BUGUS", "off plane", "degenerate", "non-convex", "" }; char *c; int i;
	catching = 1; if ( setjmp( caught ) == 0 ) { CheckWinding( w ); catching = 0; mix( 0 ); return; }
	catching = 0; for ( c = error_text; *c; c++ ) mix( (byte)*c );
	for ( i = 0; !strstr( error_text, texts[i] ); i++ ) {} complaints[i]++;
}
static float random_plane( vec3_t n ) {
	int i; for ( i = 0; i < 3; i++ ) n[i] = eighth( 8 );
	if ( VectorNormalize( n ) == 0 ) n[2] = 1;
	return eighth( 4096 );
}
// a polygon on the plane, cut by a few random planes; mixes both halves of every cut
static winding_t *random_winding( vec3_t n, float d ) {
	winding_t *w = BaseWindingForPlane( n, d ), *f, *b; int cuts = below( 8 ); vec3_t c; float cd;
	while ( cuts-- ) {
		cd = random_plane( c );
		ClipWindingEpsilon( w, c, cd, 0.1f, &f, &b ); mix_winding( f ); mix_winding( b );
		w = f ? f : b;
	}
	return w;
}
static uint64_t hash_windings( int n ) {
	vec3_t normal, a, z; float d; winding_t *w, *hull; int i, j;
	hash_start(); rs = 777;
	for ( i = 0; i < n; i++ ) {
		d = random_plane( normal ); w = random_winding( normal, d ); hull = random_winding( normal, d );
		mixf( WindingArea( w ) ); WindingCenter( w, a ); for ( j = 0; j < 3; j++ ) mixf( a[j] );
		WindingBounds( w, a, z ); for ( j = 0; j < 3; j++ ) { mixf( a[j] ); mixf( z[j] ); }
		if ( w->numpoints > 2 ) { WindingPlane( w, a, &d ); for ( j = 0; j < 3; j++ ) mixf( a[j] ); mixf( d ); }
		d = random_plane( a ); mix( WindingOnPlaneSide( w, a, d ) );
		mix_check( w );
		if ( w->numpoints ) {
			winding_t *bad = CopyWinding( w ); int axis; float by; j = below( bad->numpoints );
			switch ( below( 5 ) ) {
			case 0: axis = below( 3 ); by = eighth( 16 ); bad->p[j][axis] += by; break;
			case 1: axis = below( 3 ); by = eighth( 1 << 21 ); bad->p[j][axis] = by; break;
			case 4: bad->numpoints = 2; break;
			case 2: VectorCopy( bad->p[( j + 1 ) % bad->numpoints], bad->p[j] ); break;
			default: VectorAdd( bad->p[( j + 1 ) % bad->numpoints], bad->p[( j + 2 ) % bad->numpoints], bad->p[j] ); VectorScale( bad->p[j], 0.5f, bad->p[j] );
			}
			mix_check( bad );
		}
		mix_winding( ReverseWinding( w ) );
		AddWindingToConvexHull( w, &hull, normal ); mix_winding( hull );
		RemoveColinearPoints( hull ); mix_winding( hull );
		d = random_plane( a ); ChopWindingInPlace( &w, a, d, 0.1f ); mix_winding( w );
	}
	return h;
}

static int polys;
static void mix_poly( int color, int n, float *p ) {
	int i; polys++; mix( color ); mix( n ); for ( i = 0; i < n * 3; i++ ) mixf( p[i] );
}

static void open_map( const char *path, int *sum ) {
	dheader_t *hd; int i, n;
	extern qboolean debugBlock; extern vec3_t debugBlockPoints[4];
	debugBlock = qfalse; memset( debugBlockPoints, 0, sizeof( debugBlockPoints ) );	// C only does this at startup
	hunk_used = 0; memset( hunk, 0, sizeof( hunk ) ); npatches = 0; c_traces = c_brush_traces = c_patch_traces = c_pointcontents = 0;
	CM_LoadMap( path, qfalse, sum );
	hd = (dheader_t *)file_data;
	surfs = (dsurface_t *)( file_data + hd->lumps[LUMP_SURFACES].fileofs ); verts = (drawVert_t *)( file_data + hd->lumps[LUMP_DRAWVERTS].fileofs );
	n = hd->lumps[LUMP_SURFACES].filelen / sizeof( dsurface_t ); patches = calloc( n + 1, 4 );
	for ( i = 0; i < n; i++ ) if ( surfs[i].surfaceType == MST_PATCH ) patches[npatches++] = i;
	rs = 0x9E3779B9u ^ (uint32_t)file_len;
}

#include "made.c"
static long made_result( void **buf ) { file_data = made_file; file_len = made_len; *buf = made_file; return made_len; }

int main( int argc, char **argv ) {
	int sum, i, j, k; uint32_t w[WORDS], first[16][WORDS];
	if ( !strcmp( argv[1], "angles" ) ) {
		vec3_t a, f, r, u; int n = atoi( argv[2] );
		hash_start(); rs = 12345;
		for ( i = 0; i < n; i++ ) {
			for ( j = 0; j < 3; j++ ) a[j] = i % 4 == 0 ? (float)( (int)below( 1441 ) - 720 ) : i % 4 == 1 ? span( -100000, 100000 ) : span( -360, 360 );
			AngleVectors( a, f, r, u ); for ( j = 0; j < 3; j++ ) { mixf( f[j] ); mixf( r[j] ); mixf( u[j] ); }
		}
		printf( "angles %d %016llx\n", n, (unsigned long long)h ); return 0;
	}
	if ( !strcmp( argv[1], "windings" ) ) { printf( "windings %s %016llx\n", argv[2], (unsigned long long)hash_windings( atoi( argv[2] ) ) ); for ( i = 0; i < 7; i++ ) fprintf( stderr, "complaint %d %d\n", i, complaints[i] ); return 0; }
	if ( !strcmp( argv[1], "made" ) ) { for ( i = 0; i < atoi( argv[2] ); i++ ) run_made( i ); fprintf( stderr, "debug polygons %d\n", polys ); return 0; }
	if ( !strcmp( argv[1], "patches" ) ) { run_patches( atoi( argv[2] ), atoi( argv[3] ) ); return 0; }
	if ( !strcmp( argv[1], "faults" ) ) { run_faults(); run_errors(); return 0; }
	open_map( argv[2], &sum );
	if ( !strcmp( argv[1], "hash" ) ) {
		int blocks = atoi( argv[3] ), samples = atoi( argv[4] ), hits = 0, solid = 0, patch = 0; char *name = argv[5];
		printf( "map %s %08x %016llx", name, sum, (unsigned long long)hash_structures() ); hash_areas( 12 ); print_hash();
		for ( i = 0; i < blocks; i++ ) {
			hash_start();
			for ( j = 0; j < 4096; j++ ) {
				k = c_patch_traces;
				run_case( i * 4096 + j, w );
				hits += w[2] != 0x3f800000 && w[2]; solid += w[1] != 0; patch += c_patch_traces != k;
				if ( i == 0 && j < samples ) { memcpy( first[j], w, sizeof( w ) ); }
			}
			mix( c_traces ); mix( c_brush_traces ); mix( c_patch_traces ); mix( c_pointcontents ); mix( cm.checkcount );
			print_hash();
		}
		printf( "\n" );
		for ( j = 0; j < samples; j++ ) { printf( "case" ); for ( k = 0; k < WORDS; k++ ) printf( " %x", first[j][k] ); printf( "\n" ); }
		fprintf( stderr, "%s cases %d hits %d startsolid %d touched-patch %d brush-tests %d patch-tests %d areas %d submodels %d patches %d vis %d\n",
			name, blocks * 4096, hits, solid, patch, c_brush_traces, c_patch_traces, cm.numAreas, cm.numSubModels, npatches, cm.vised );
	} else if ( !strcmp( argv[1], "dump" ) ) {
		int from = atoi( argv[3] ), to = atoi( argv[4] );
		for ( i = 0; i < to; i++ ) { run_case( i, w ); if ( i >= from ) { printf( "%d", i ); for ( k = 0; k < WORDS; k++ ) printf( " %x", w[k] ); printf( "\n" ); } }
	} else if ( !strcmp( argv[1], "bench" ) ) {
		int n = atoi( argv[3] ), rounds = atoi( argv[4] ); case_t *c = malloc( n * sizeof( case_t ) ); trace_t t;
		struct timespec a, b; double best = 1e9, s;
		for ( i = 0; i < n; i++ ) make_case( &c[i] );
		for ( j = 0; j < rounds; j++ ) {
			hash_start(); clock_gettime( CLOCK_MONOTONIC, &a );
			for ( i = 0; i < n; i++ ) { run_trace( &c[i], &t ); mix( bits( t.fraction ) ); }
			clock_gettime( CLOCK_MONOTONIC, &b );
			s = ( b.tv_sec - a.tv_sec ) + ( b.tv_nsec - a.tv_nsec ) * 1e-9; if ( s < best ) best = s;
		}
		printf( "%s %.0f %016llx\n", strrchr( argv[2], '/' ) + 1, n / best, (unsigned long long)h );
	}
	return 0;
}

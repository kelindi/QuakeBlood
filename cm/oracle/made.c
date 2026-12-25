// Made-up maps and patches: whatever real maps leave out. Included by harness.c.
// cm/made_tests.blood builds the same bytes from the same seeds.
static uint32_t store[17][60000]; static int used[17];
static void put( int l, uint32_t v ) { store[l][used[l]++] = v; }
static void putf( int l, float f ) { put( l, bits( f ) ); }
static int add_plane( float x, float y, float z, float d ) { putf( 2, x ); putf( 2, y ); putf( 2, z ); putf( 2, d ); return used[2] / 4 - 1; }
static void add_side( int plane, int shaders ) { put( 9, plane ); put( 9, below( shaders ) ); }

static int grid, made_brushes, made_surfs, made_areas, made_clusters; static vec3_t blo[64], bhi[64];
static float coord( void ) { return grid ? (float)( (int)below( 17 ) - 8 ) * 64 : span( -512, 512 ); }

static int make_node( int depth, int root, vec3_t lo, vec3_t hi ) {
	int i, at, axis, plane, child; float d; vec3_t n, l2, h2;
	if ( !root && ( depth == 0 || below( 8 ) == 0 ) ) {
		at = used[4] / 12;
		put( 4, below( 10 ) == 0 ? -1 : (int)below( made_clusters ) );
		put( 4, at == 0 ? made_areas - 1 : below( 10 ) == 0 ? -1 : (int)below( made_areas ) );
		for ( i = 0; i < 6; i++ ) put( 4, 0 );
		put( 4, used[5] ); for ( i = 0; i < made_surfs; i++ ) if ( below( 3 ) ) put( 5, i );
		put( 4, used[5] - store[4][used[4] - 1] );
		put( 4, used[6] );
		for ( i = 0; i < made_brushes; i++ ) if ( lo[0] <= bhi[i][0] && lo[1] <= bhi[i][1] && lo[2] <= bhi[i][2] && hi[0] >= blo[i][0] && hi[1] >= blo[i][1] && hi[2] >= blo[i][2] ) put( 6, i );
		put( 4, used[6] - store[4][used[4] - 1] );
		return -1 - at;
	}
	at = used[3]; for ( i = 0; i < 9; i++ ) put( 3, 0 );
	VectorCopy( lo, l2 ); VectorCopy( hi, h2 );
	if ( !grid && below( 4 ) == 0 ) {
		for ( i = 0; i < 3; i++ ) n[i] = eighth( 8 );
		if ( VectorNormalize( n ) == 0 ) n[2] = 1;
		d = span( -256, 256 );
	} else {
		axis = below( 3 ); VectorClear( n ); n[axis] = 1; d = coord();
		if ( d > l2[axis] ) l2[axis] = d;
		if ( d < h2[axis] ) h2[axis] = d;
	}
	plane = add_plane( n[0], n[1], n[2], d ); store[3][at] = plane;
	child = make_node( depth - 1, 0, l2, hi ); store[3][at + 1] = child;
	child = make_node( depth - 1, 0, lo, h2 ); store[3][at + 2] = child;
	return at / 9;
}

static const uint32_t kinds[8] = { 1, 0x10000, 0x2000000, 0x20, 8, 0x10001, 0x20000, 0 };
static byte *made_file; static int made_len;
static void make_map( uint32_t seed ) {
	int i, j, k, a, first, extra, shaders, models, w, hgt, kind, type, n, c, at; float cc, hh, s; vec3_t v, mid, base, lo, hi;
	memset( used, 0, sizeof( used ) ); rs = seed * 2654435761u + 1; grid = seed & 1;
	put( 0, 0x0a7d0a7b ); put( 0, 0 );
	shaders = 1 + below( 6 );
	for ( i = 0; i < shaders; i++ ) { for ( j = 0; j < 16; j++ ) put( 1, 0 ); put( 1, 1u << below( 20 ) ); put( 1, kinds[ below( 8 ) ] ); }
	made_brushes = 8 + below( 56 );
	for ( i = 0; i < made_brushes; i++ ) {
		for ( a = 0; a < 3; a++ ) { cc = coord(); hh = grid ? (float)( 16 + below( 8 ) * 16 ) : span( 1, 128 ); blo[i][a] = cc - hh; bhi[i][a] = cc + hh; }
		first = used[9] / 2;
		for ( a = 0; a < 3; a++ ) {
			VectorClear( v ); v[a] = -1; add_side( add_plane( v[0], v[1], v[2], -blo[i][a] ), shaders );
			VectorClear( v ); v[a] = 1; add_side( add_plane( v[0], v[1], v[2], bhi[i][a] ), shaders );
		}
		extra = below( 5 );
		for ( a = 0; a < 3; a++ ) mid[a] = ( blo[i][a] + bhi[i][a] ) * 0.5f;
		for ( k = 0; k < extra; k++ ) {
			for ( a = 0; a < 3; a++ ) v[a] = eighth( 8 );
			if ( VectorNormalize( v ) == 0 ) v[2] = 1;
			s = span( 0, 64 ); add_side( add_plane( v[0], v[1], v[2], DotProduct( mid, v ) + s ), shaders );
		}
		put( 8, first ); put( 8, below( 32 ) == 0 ? 0 : 6 + extra ); put( 8, below( shaders ) );
	}
	made_surfs = 4 + below( 6 );
	for ( i = 0; i < made_surfs; i++ ) {
		type = below( 2 ) ? 2 : 1 + 2 * below( 2 ); w = hgt = 0; first = used[10] / 11;
		if ( type == 2 ) {
			for ( a = 0; a < 3; a++ ) base[a] = coord();
			kind = below( 4 ); w = 3 + 2 * below( 4 ); hgt = 3 + 2 * below( 3 ); a = below( 3 );
			for ( j = 0; j < hgt; j++ ) for ( k = 0; k < w; k++ ) {
				VectorCopy( base, v ); v[a] += (float)( k * 24 ); v[( a + 1 ) % 3] += (float)( j * 24 );
				if ( kind != 3 ) for ( c = 0; c < 3; c++ ) v[c] += eighth( 256 ); else if ( k == 1 ) v[( a + 2 ) % 3] += 40;
				for ( c = 0; c < 3; c++ ) putf( 10, v[c] );
				for ( c = 0; c < 8; c++ ) put( 10, 0 );
			}
			// closed into a tube, or with one row squeezed to a point
			if ( kind == 1 ) for ( j = 0; j < hgt; j++ ) for ( c = 0; c < 3; c++ ) store[10][( first + j * w + w - 1 ) * 11 + c] = store[10][( first + j * w ) * 11 + c];
			if ( kind == 2 ) for ( k = 1; k < w; k++ ) for ( c = 0; c < 3; c++ ) store[10][( first + k ) * 11 + c] = store[10][first * 11 + c];
		}
		put( 13, below( shaders ) ); put( 13, -1 ); put( 13, type ); put( 13, first ); put( 13, w * hgt );
		for ( j = 0; j < 19; j++ ) put( 13, 0 );
		put( 13, w ); put( 13, hgt );
	}
	models = seed % 5 == 4 ? 256 : 1 + below( 5 );
	for ( i = 0; i < 3; i++ ) putf( 7, -512 );
	for ( i = 0; i < 3; i++ ) putf( 7, 512 );
	for ( i = 0; i < 4; i++ ) put( 7, 0 );
	for ( i = 1; i < models; i++ ) {
		first = below( made_brushes ); n = 1 + below( 3 ); if ( n > made_brushes - first ) n = made_brushes - first;
		for ( j = 0; j < 3; j++ ) putf( 7, blo[first][j] );
		for ( j = 0; j < 3; j++ ) putf( 7, bhi[first][j] );
		k = below( made_surfs ); c = below( 3 ); if ( c > made_surfs - k ) c = made_surfs - k;
		put( 7, k ); put( 7, c ); put( 7, first ); put( 7, n );
	}
	made_areas = seed % 8 == 3 ? 256 : 1 + below( 6 ); made_clusters = 1 + below( 20 );
	VectorSet( lo, -512, -512, -512 ); VectorSet( hi, 512, 512, 512 );
	make_node( 2 + below( 5 ), 1, lo, hi );
	if ( seed % 3 ) { put( 16, made_clusters ); put( 16, 8 ); for ( i = 0; i < made_clusters * 2; i++ ) put( 16, rnd() ); }
	// header, lumps, then room for faults that claim more than there is
	made_len = 144; for ( i = 0; i < 17; i++ ) made_len += used[i] * 4;
	made_len += 32768; made_file = calloc( made_len, 1 );
	( (uint32_t *)made_file )[0] = 0x50534249; ( (uint32_t *)made_file )[1] = 46;
	for ( i = 0, at = 144; i < 17; i++ ) {
		( (uint32_t *)made_file )[2 + i * 2] = at; ( (uint32_t *)made_file )[3 + i * 2] = used[i] * 4;
		memcpy( made_file + at, store[i], used[i] * 4 ); at += used[i] * 4;
	}
}

static void mix_trace( trace_t *t ) { uint32_t w[14]; int i; memcpy( w, t, 56 ); for ( i = 0; i < 14; i++ ) mix( w[i] ); }
// capsules and boxes against a temporary capsule, from every side and from inside
static void capsule_case( void ) {
	case_t c; trace_t t; int i, k; float r; memset( &c, 0, sizeof( c ) );
	r = (float)( 1 + below( 32 ) ); VectorSet( c.bmins, -r, -r, 0 ); VectorSet( c.bmaxs, r, r, 0 ); c.bmins[2] = -(float)below( 60 ); c.bmaxs[2] = (float)below( 60 );
	r = (float)below( 24 ); VectorSet( c.mins, -r, -r, 0 ); VectorSet( c.maxs, r, r, 0 ); c.mins[2] = -(float)below( 40 ); c.maxs[2] = (float)below( 40 );
	c.model = -2; c.capsule = below( 4 ) != 0; c.mask = -1; c.transformed = below( 2 );
	if ( c.transformed ) {
		for ( i = 0; i < 3; i++ ) c.origin[i] = eighth( 4096 );
		k = below( 3 ); if ( k == 1 ) c.angles[1] = eighth( 2880 ); else if ( k == 2 ) for ( i = 0; i < 3; i++ ) c.angles[i] = span( -360, 360 );
	}
	for ( i = 0; i < 3; i++ ) c.start[i] = c.origin[i] + eighth( 640 );
	VectorCopy( c.start, c.end ); k = below( 5 );
	if ( k == 1 ) { VectorCopy( c.origin, c.end ); } else if ( k == 2 ) { c.end[2] += eighth( 1600 ); }
	else if ( k > 2 ) for ( i = 0; i < 3; i++ ) c.end[i] = c.origin[i] + eighth( 640 );
	run_trace( &c, &t ); mix_trace( &t );
}
// two balls that end just as far apart as still counts as a touch
static void kiss_case( void ) {
	case_t c; trace_t t; float a, b, sum; int i; memset( &c, 0, sizeof( c ) );
	a = span( 1, 40 ); b = span( 1, 40 ); sum = a + b;
	VectorSet( c.bmins, -a, -a, -a ); VectorSet( c.bmaxs, a, a, a ); VectorSet( c.mins, -b, -b, -b ); VectorSet( c.maxs, b, b, b );
	c.model = -2; c.capsule = 1; c.mask = -1; i = below( 3 );
	c.end[i] = sum + 0.125f; c.start[i] = c.end[i] + (float)( 1 + below( 100 ) );
	if ( below( 2 ) ) { c.end[i] = -c.end[i]; c.start[i] = -c.start[i]; }
	run_trace( &c, &t ); mix_trace( &t );
}
// millions of units out, floats are so coarse that where C works in double shows
static void far_case( void ) {
	case_t c; trace_t t; int i; memset( &c, 0, sizeof( c ) );
	if ( below( 2 ) ) { VectorSet( c.mins, -15, -15, -24 ); VectorSet( c.maxs, 15, 15, 32 ); }
	c.mask = -1; c.capsule = below( 4 ) == 0; anchor( c.end ); VectorCopy( c.end, c.start );
	i = below( 3 ); c.start[i] += eighth( 1 << 26 );
	if ( below( 2 ) ) { i = below( 3 ); c.start[i] += eighth( 1 << 26 ); }
	if ( below( 4 ) == 0 ) { vec3_t swap; VectorCopy( c.end, swap ); VectorCopy( c.start, c.end ); VectorCopy( swap, c.start ); }
	run_trace( &c, &t ); mix_trace( &t );
}

static void print_hash( void ) { printf( " %016llx", (unsigned long long)h ); }
static void run_made( uint32_t seed ) {
	char name[32]; int sum, v, i; uint32_t w[WORDS];
	snprintf( name, sizeof( name ), "made:%u", seed );
	said_start(); open_map( name, &sum );
	printf( "made %u %08x %016llx", seed, sum, (unsigned long long)said ); hash_structures(); print_hash();
	for ( v = 0; v < 5; v++ ) {
		set_cvar( "cm_noCurves", v == 1 || v == 3 ); set_cvar( "cm_playerCurveClip", v != 2 && v != 3 );
		set_cvar( "r_debugSurfaceUpdate", v != 4 ); set_cvar( "cm_debugSize", v == 1 ? 0 : 2 );
		hash_start(); for ( i = 0; i < ( v ? 512 : 1024 ); i++ ) run_case( i, w );
		mix( c_traces ); mix( c_brush_traces ); mix( c_patch_traces ); mix( c_pointcontents ); mix( cm.checkcount );
		chops = 0; CM_DrawDebugSurface( mix_poly ); mix( chops ); print_hash();
	}
	hash_start(); for ( i = 0; i < 1024; i++ ) { capsule_case(); kiss_case(); } print_hash();
	hash_start(); for ( i = 0; i < 1024; i++ ) far_case(); mix( c_brush_traces ); mix( c_patch_traces ); print_hash();
	hash_areas( 6 ); print_hash();
	set_cvar( "cm_noAreas", 1 ); hash_start(); mix_areas(); print_hash(); set_cvar( "cm_noAreas", 0 );
	printf( "\n" );
}

// one patch at a time, of all sizes and roughnesses, up to where C gives up
static uint64_t said_before;
static int try_patch( int w, int hgt, vec3_t *p ) {
	catching = 1; hunk_used = 0; memset( hunk, 0, 4 << 20 );
	said_before = said;
	if ( setjmp( caught ) ) { catching = 0; said = said_before; return 0; }	// the port keeps no lines from a failed load
	{ patchCollide_t *pc = CM_GeneratePatchCollide( w, hgt, p ); mix( 0 ); mix_patch( pc ); }
	catching = 0; return 1;
}
static void run_patches( uint32_t seed, int count ) {
	static vec3_t p[1024]; static char *seen[16]; static int times[16]; int n, i, j, k, w, hgt, odd; float step, bulge; int rough; vec3_t lean, thin;
	rs = seed; hash_start(); said_start();
	for ( n = 0; n < count; n++ ) {
		w = 3 + 2 * below( 16 ); hgt = 3 + 2 * below( 16 ); if ( w * hgt > 1024 ) hgt = 3;
		odd = below( 24 ); if ( odd == 0 ) { w = 131; hgt = 3; } else if ( odd == 1 ) w = 4; else if ( odd == 2 ) w = hgt = 2;
		step = (float)( 8 << below( 6 ) ); bulge = (float)( below( 4 ) * below( 400 ) ); rough = below( 3 ) == 0 ? 0 : 1 << below( 13 );
		if ( odd == 5 ) for ( k = 0; k < 3; k++ ) { lean[k] = eighth( 256 ); thin[k] = eighth( 8 ) * 0.05f; }
		for ( j = 0; j < hgt; j++ ) for ( i = 0; i < w; i++ ) {
			float *o = p[ j * w + i ]; o[0] = (float)i * step; o[1] = (float)j * step; o[2] = i & 1 ? bulge : 0;
			if ( rough ) for ( k = 0; k < 3; k++ ) o[k] += eighth( rough );
			if ( odd == 3 ) { o[1] = 0; o[2] = 0; }	// all on one line
			if ( odd == 4 && j < 3 && i > 0 && i < 3 ) VectorCopy( p[ j * w ], o );	// one corner squeezed
			if ( odd == 5 ) for ( k = 0; k < 3; k++ ) o[k] = (float)i * lean[k] + (float)j * ( lean[k] * 0.5f + thin[k] );	// slivers
		}
		if ( try_patch( w, hgt, p ) ) continue;
		for ( i = 0; seen[i] && strcmp( seen[i], error_text ); i++ ) {}
		if ( !seen[i] ) seen[i] = strdup( error_text );
		times[i]++; mix( 1 );
	}
	printf( "patches %u %d %016llx %016llx\n", seed, count, (unsigned long long)h, (unsigned long long)said );
	for ( i = 0; seen[i]; i++ ) printf( "patch-error %u %d %s\n", seed, times[i], seen[i] );
}

// one damaged word per line: "fault LUMP OFFSET VALUE|message". Lump -1 is the header.
// "fault -2 WIDTH HEIGHT|message" resizes the first patch.
static int patch_h;
static void try_fault( int lump, int offset, int value ) {
	int sum, at, i; uint32_t *hd; make_map( 6 ); hd = (uint32_t *)made_file;
	at = lump >= 0 ? hd[2 + lump * 2] : 0;
	if ( lump == -2 ) { at = hd[2 + 13 * 2]; while ( *(int *)( made_file + at + 8 ) != 2 ) at += 104; }
	*(int *)( made_file + at + offset ) = value; if ( lump == -2 ) *(int *)( made_file + at + 100 ) = patch_h;
	keep_made = 1; hunk_used = 0; memset( hunk, 0, 4 << 20 );
	if ( lump == -2 ) printf( "fault -2 %d %d|", value, patch_h ); else printf( "fault %d %d %d|", lump, offset, value );
	catching = 1;
	if ( setjmp( caught ) ) printf( "%s\n", error_text ); else { CM_LoadMap( "made:6", qfalse, &sum ); printf( "ok\n" ); }
	catching = 0; keep_made = 0;
}
static void run_faults( void ) {
	static const int lumps[11] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 13 }, empty[5] = { 1, 2, 3, 4, 7 };
	static const int sizes[12][2] = { { 0, 3 }, { 2, 3 }, { 3, 2 }, { 4, 3 }, { 3, 4 }, { 131, 3 }, { 3, 131 }, { 33, 33 }, { 1025, 1 }, { -1, 3 }, { -5, -5 }, { 65536, 65536 } };
	int i;
	try_fault( -1, 4, 47 ); try_fault( -1, 4, 46 );
	for ( i = 0; i < 11; i++ ) { make_map( 6 ); try_fault( -1, 12 + lumps[i] * 8, ( (int *)made_file )[3 + lumps[i] * 2] - 1 ); }
	for ( i = 0; i < 5; i++ ) try_fault( -1, 12 + empty[i] * 8, 0 );
	try_fault( -1, 12 + 7 * 8, 257 * 40 );
	try_fault( 8, 8, -1 ); try_fault( 8, 8, 1000 ); try_fault( 9, 4, -1 ); try_fault( 9, 4, 1000 );
	for ( i = 0; i < 12; i++ ) { patch_h = sizes[i][1]; try_fault( -2, 96, sizes[i][0] ); }
}

static int which_error( const char *what, int a, int b ) {
	if ( !strcmp( what, "handle" ) ) CM_ClipHandleToModel( a );
	else if ( !strcmp( what, "inline" ) ) CM_InlineModel( a );
	else if ( !strcmp( what, "cluster" ) ) CM_LeafCluster( a );
	else if ( !strcmp( what, "area" ) ) CM_LeafArea( a );
	else if ( !strcmp( what, "open" ) ) CM_AdjustAreaPortalState( a, b, qtrue );
	else if ( !strcmp( what, "close" ) ) CM_AdjustAreaPortalState( a, b, qfalse );
	else CM_AreasConnected( a, b );
	return 0;
}
static void try_error( const char *what, int a, int b ) {
	printf( "error %s %d %d|", what, a, b ); catching = 1;
	if ( setjmp( caught ) ) printf( "%s\n", error_text ); else { which_error( what, a, b ); printf( "ok\n" ); }
	catching = 0;
}
static void run_errors( void ) {
	int sum, i; static const int handles[9] = { -1, 0, 1, 100, 253, 255, 256, 1000, 0x7fffffff };
	open_map( "made:6", &sum );
	for ( i = 0; i < 9; i++ ) try_error( "handle", handles[i], 0 );
	try_error( "inline", -1, 0 ); try_error( "inline", 0, 0 ); try_error( "inline", cm.numSubModels, 0 );
	try_error( "cluster", -1, 0 ); try_error( "cluster", 0, 0 ); try_error( "cluster", cm.numLeafs, 0 );
	try_error( "area", -1, 0 ); try_error( "area", 0, 0 ); try_error( "area", cm.numLeafs, 0 );
	try_error( "connected", -1, cm.numAreas ); try_error( "connected", 0, cm.numAreas ); try_error( "connected", cm.numAreas, 0 ); try_error( "connected", 0, 0 );
	try_error( "open", 0, cm.numAreas ); try_error( "open", cm.numAreas, 0 ); try_error( "open", -1, cm.numAreas ); try_error( "open", 0, 0 );
	try_error( "close", 0, 0 ); try_error( "close", 0, 0 );
}

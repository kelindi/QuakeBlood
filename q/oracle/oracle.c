// Runs the C engine's shared code on fixed inputs and prints the results.
#include "oracle.h"

jmp_buf ora_jmp;
int ora_seed = 1;

unsigned ora_next( void ) {
	unsigned a = Q_rand( &ora_seed );
	unsigned b = Q_rand( &ora_seed );
	return ( a & 0xffff0000u ) | ( b >> 16 );
}

float ora_float( float scale ) {
	return (float)( (int)ora_next() >> 8 ) * scale;
}

void ora_hex( const void *data, int len ) {
	int i;
	for ( i = 0; i < len; i++ ) printf( "%02x", ( (const byte *)data )[i] );
	printf( "\n" );
}

void ora_words( const char *label, const void *data, int count ) {
	int i;
	printf( "%s", label );
	for ( i = 0; i < count; i++ ) printf( " %08x", ( (const unsigned *)data )[i] );
	printf( "\n" );
}

unsigned ora_fnv( const byte *data, int len ) {
	unsigned h = 2166136261u;
	int i;
	for ( i = 0; i < len; i++ ) h = ( h ^ data[i] ) * 16777619u;
	return h;
}

#define F( label, expr ) do { float f_ = (expr); ora_words( label, &f_, 1 ); } while ( 0 )
#define I( label, expr ) do { int i_ = (expr); ora_words( label, &i_, 1 ); } while ( 0 )

static float special[] = { 0.0f, -0.0f, 1.0f, -1.0f, 45.0f, 90.0f, -90.0f, 180.0f, -180.0f, 270.0f, 360.0f, 0.5f, 1e-20f, 720.5f, 100000.0f, -32768.0f };

static void one_math( vec3_t a, vec3_t b, vec3_t c, float s ) {
	vec3_t o[3], n;
	vec4_t plane;
	cplane_t pl;
	int seed;

	AngleVectors( a, o[0], o[1], o[2] );
	ora_words( "angle_vectors", o, 9 );
	AnglesToAxis( a, o );
	ora_words( "angles_to_axis", o, 9 );
	vectoangles( a, n );
	ora_words( "vectoangles", n, 3 );
	VectorCopy( a, n );
	F( "normalize_len", VectorNormalize( n ) );
	ora_words( "normalize", n, 3 );
	F( "normalize2_len", VectorNormalize2( b, n ) );
	ora_words( "normalize2", n, 3 );
	VectorCopy( b, n );
	VectorNormalizeFast( n );
	ora_words( "normalize_fast", n, 3 );
	F( "length", VectorLength( a ) );
	F( "length_squared", VectorLengthSquared( a ) );
	F( "distance", Distance( a, b ) );
	F( "distance_squared", DistanceSquared( a, b ) );
	F( "dot", DotProduct( a, b ) );
	CrossProduct( a, b, n );
	ora_words( "cross", n, 3 );
	F( "rsqrt", Q_rsqrt( fabs( s ) ) );
	F( "fabs", Q_fabs( s ) );
	F( "lerp_angle", LerpAngle( a[0], b[0], c[0] / 100.0f ) );
	if ( fabs( a[0] - b[0] ) < 1e6 ) F( "angle_subtract", AngleSubtract( a[0], b[0] ) );
	F( "angle_mod", AngleMod( s ) );
	F( "normalize360", AngleNormalize360( s ) );
	F( "normalize180", AngleNormalize180( s ) );
	F( "angle_delta", AngleDelta( a[1], b[1] ) );
	F( "radius", RadiusFromBounds( a, b ) );
	F( "acos", Q_acos( c[0] / 128.0f ) );
	F( "clamp", Com_Clamp( -10, 10, s ) );
	VectorNormalize2( b, n );
	if ( VectorLength( n ) > 0.5f ) {
		vec3_t r, u;
		MakeNormalVectors( n, r, u );
		ora_words( "normal_right", r, 3 );
		ora_words( "normal_up", u, 3 );
		PerpendicularVector( r, n );
		ora_words( "perpendicular", r, 3 );
		ProjectPointOnPlane( r, a, n );
		ora_words( "project", r, 3 );
		RotatePointAroundVector( r, n, a, s );
		ora_words( "rotate_point", r, 3 );
		VectorCopy( n, o[0] );
		RotateAroundDirection( o, s );
		ora_words( "rotate_around", o, 9 );
		I( "dir_to_byte", DirToByte( n ) );
		VectorCopy( n, pl.normal );
	} else {
		VectorSet( pl.normal, 0, 0, 1 );
	}
	I( "plane_ok", PlaneFromPoints( plane, a, b, c ) );
	ora_words( "plane", plane, 3 );
	pl.dist = s;
	pl.type = PlaneTypeForNormal( pl.normal );
	SetPlaneSignbits( &pl );
	I( "plane_type", pl.type | pl.signbits << 8 );
	{
		vec3_t lo, hi;
		ClearBounds( lo, hi );
		AddPointToBounds( a, lo, hi );
		AddPointToBounds( b, lo, hi );
		ora_words( "bounds_lo", lo, 3 );
		ora_words( "bounds_hi", hi, 3 );
		I( "box_side", BoxOnPlaneSide( lo, hi, &pl ) );
		pl.type = 1;
		I( "box_side_axial", BoxOnPlaneSide( lo, hi, &pl ) );
		I( "bounds_sphere", BoundsIntersectSphere( lo, hi, c, fabs( s ) ) );
		I( "bounds_point", BoundsIntersectPoint( lo, hi, c ) );
		VectorCopy( c, o[0] );
		VectorMA( c, 0.5f, b, o[1] );
		I( "bounds_bounds", BoundsIntersect( lo, hi, o[0], o[1] ) );
	}
	F( "color_max", NormalizeColor( a, n ) );
	ora_words( "color", n, 3 );
	I( "color_bytes", ColorBytes4( fabs( c[0] ) / 128.0f, fabs( c[1] ) / 128.0f, fabs( c[2] ) / 128.0f, 1.0f ) );
	I( "log2", Q_log2( (int)fabs( s ) ) );
	I( "clamp_char", ClampChar( (int)a[0] ) );
	I( "clamp_short", ClampShort( (int)( a[0] * 1000.0f ) ) );
	I( "angle2short", ANGLE2SHORT( s ) );
	F( "short2angle", SHORT2ANGLE( (short)ANGLE2SHORT( s ) ) );
	VectorCopy( a, n );
	Q_SnapVector( n );
	ora_words( "snap_round", n, 3 );
	VectorCopy( a, n );
	SnapVector( n );
	ora_words( "snap_trunc", n, 3 );
	I( "isnan", Q_isnan( s ) );
	seed = (int)a[0];
	I( "rand", Q_rand( &seed ) );
	F( "random", Q_random( &seed ) );
	F( "crandom", Q_crandom( &seed ) );
}

static void math( void ) {
	int i, j;
	vec3_t a, b, c, m1[3], m2[3], m3[3];

	for ( i = 0; i < 16; i++ ) {
		VectorSet( a, special[i], special[( i * 3 + 1 ) & 15], special[( i * 5 + 2 ) & 15] );
		VectorSet( b, special[( i * 7 + 3 ) & 15], special[( i + 4 ) & 15], special[( i * 3 + 5 ) & 15] );
		VectorSet( c, special[( i + 1 ) & 15] / 1024.0f, 0.25f, 0.75f );
		one_math( a, b, c, special[i] );
	}
	for ( i = 0; i < 150; i++ ) {
		float scale = i % 3 == 0 ? 1.0f / 65536.0f : i % 3 == 1 ? 1.0f / 16384.0f : 1.0f / 1024.0f;
		for ( j = 0; j < 3; j++ ) a[j] = ora_float( scale );
		for ( j = 0; j < 3; j++ ) b[j] = ora_float( scale );
		for ( j = 0; j < 3; j++ ) c[j] = ora_float( 1.0f / 65536.0f );
		one_math( a, b, c, ora_float( scale ) );
		for ( j = 0; j < 3; j++ ) { VectorCopy( a, m1[j] ); VectorSet( m2[j], b[j], c[j], a[j] ); }
		m1[1][0] = c[0];
		m1[2][1] = b[1];
		MatrixMultiply( m1, m2, m3 );
		ora_words( "matrix", m3, 9 );
		VectorRotate( b, m1, a );
		ora_words( "vector_rotate", a, 3 );
	}
	for ( i = -1; i < 163; i++ ) {
		ByteToDir( i, a );
		ora_words( "byte_dir", a, 3 );
	}
	// many single-value trigonometry checks
	for ( i = 0; i < 1500; i++ ) {
		vec3_t f, r, u;
		VectorSet( a, ora_float( 1.0f / 16384.0f ), ora_float( 1.0f / 16384.0f ), ora_float( 1.0f / 16384.0f ) );
		AngleVectors( a, f, r, u );
		vectoangles( a, b );
		ora_words( "f", f, 3 );
		ora_words( "r", r, 3 );
		ora_words( "v", b, 3 );
	}
}

int main( int argc, char **argv ) {
	const char *s = argc > 1 ? argv[1] : "";
	if ( !strcmp( s, "math" ) ) math();
	else if ( !strcmp( s, "tables" ) ) ora_tables();
	else if ( !strcmp( s, "layout" ) ) ora_layout();
	else if ( !strcmp( s, "msg" ) ) ora_msg();
	else if ( !strcmp( s, "huff" ) ) ora_huff();
	else if ( !strcmp( s, "net" ) ) ora_net();
	else if ( !strcmp( s, "console" ) ) ora_console();
	else if ( !strcmp( s, "text" ) ) ora_text();
	else if ( !strcmp( s, "complete" ) ) ora_complete();
	else if ( !strcmp( s, "adr" ) ) ora_adr();
	else if ( !strcmp( s, "legacy" ) ) ora_legacy();
	else return 1;
	return 0;
}

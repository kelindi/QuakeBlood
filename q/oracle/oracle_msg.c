// Message encoding, Huffman coding, struct layouts and the network channel.
#include "oracle.h"
#include "msg.c" // for its static Huffman tree and field tables

void ora_tables( void ) {
	int i, j;
	node_t *n;
	if ( !msgInit ) MSG_initHuffman();
	// symbol, code length, code with its first bit lowest
	for ( i = 0; i <= 256; i++ ) {
		unsigned code = 0;
		int len = 0;
		for ( n = msgHuff.decompressor.loc[i]; n->parent; n = n->parent ) {
			code = code << 1 | ( n->parent->right == n );
			len++;
		}
		printf( "%d %d %u\n", i, len, code );
	}
	for ( i = 0; i < ARRAY_LEN( entityStateFields ); i++ )
		printf( "entity %d %d\n", entityStateFields[i].offset / 4, entityStateFields[i].bits );
	for ( i = 0; i < ARRAY_LEN( playerStateFields ); i++ )
		printf( "player %d %d\n", playerStateFields[i].offset / 4, playerStateFields[i].bits );
}

#define E( f ) printf( "e." #f " %d\n", (int)offsetof( entityState_t, f ) )
#define P( f ) printf( "p." #f " %d\n", (int)offsetof( playerState_t, f ) )
#define U( f ) printf( "u." #f " %d\n", (int)offsetof( usercmd_t, f ) )
#define T( f ) printf( "t." #f " %d\n", (int)offsetof( trace_t, f ) )
#define V( f ) printf( "v." #f " %d\n", (int)offsetof( vmCvar_t, f ) )

void ora_layout( void ) {
	printf( "sizes %d %d %d %d %d\n", (int)sizeof( entityState_t ), (int)sizeof( playerState_t ),
		(int)sizeof( usercmd_t ), (int)sizeof( trace_t ), (int)sizeof( vmCvar_t ) );
	E( number ); E( eType ); E( eFlags );
	E( pos.trType ); E( pos.trTime ); E( pos.trDuration ); E( pos.trBase ); E( pos.trDelta );
	E( apos.trType ); E( apos.trTime ); E( apos.trDuration ); E( apos.trBase ); E( apos.trDelta );
	E( time ); E( time2 ); E( origin ); E( origin2 ); E( angles ); E( angles2 );
	E( otherEntityNum ); E( otherEntityNum2 ); E( groundEntityNum ); E( constantLight ); E( loopSound );
	E( modelindex ); E( modelindex2 ); E( clientNum ); E( frame ); E( solid ); E( event ); E( eventParm );
	E( powerups ); E( weapon ); E( legsAnim ); E( torsoAnim ); E( generic1 );
	P( commandTime ); P( pm_type ); P( bobCycle ); P( pm_flags ); P( pm_time ); P( origin ); P( velocity );
	P( weaponTime ); P( gravity ); P( speed ); P( delta_angles ); P( groundEntityNum ); P( legsTimer );
	P( legsAnim ); P( torsoTimer ); P( torsoAnim ); P( movementDir ); P( grapplePoint ); P( eFlags );
	P( eventSequence ); P( events ); P( eventParms ); P( externalEvent ); P( externalEventParm );
	P( externalEventTime ); P( clientNum ); P( weapon ); P( weaponstate ); P( viewangles ); P( viewheight );
	P( damageEvent ); P( damageYaw ); P( damagePitch ); P( damageCount ); P( stats ); P( persistant );
	P( powerups ); P( ammo ); P( generic1 ); P( loopSound ); P( jumppad_ent ); P( ping );
	P( pmove_framecount ); P( jumppad_frame ); P( entityEventSequence );
	U( serverTime ); U( angles ); U( buttons ); U( weapon ); U( forwardmove ); U( rightmove ); U( upmove );
	T( allsolid ); T( startsolid ); T( fraction ); T( endpos ); T( plane.normal ); T( plane.dist );
	T( plane.type ); T( plane.signbits ); T( surfaceFlags ); T( contents ); T( entityNum );
	V( handle ); V( modificationCount ); V( value ); V( integer ); V( string );
}

static byte buf[MAX_MSGLEN + 64];
static cvar_t shownet;
static const int shownets[] = { 0, 2, -1, -2, 4, 1 };

static void dump( const char *label, msg_t *m ) {
	printf( "%s %d %d %d %d ", label, m->cursize, m->bit, m->readcount, m->overflowed );
	ora_hex( m->data, m->cursize > m->maxsize ? m->maxsize : m->cursize );
}

// A value a real field might hold: small whole floats, fractions, small and large integers.
static int field_value( int bits ) {
	floatint_t f;
	unsigned kind = ora_next() % 6;
	if ( kind == 0 ) return 0;
	if ( bits == 0 ) {
		if ( kind < 3 ) f.f = (float)( (int)( ora_next() % 10000 ) - 5000 );
		else if ( kind == 3 ) f.f = -0.0f;
		else if ( kind == 4 ) f.i = ora_next();
		else f.f = ora_float( 1.0f / 1024.0f );
		return f.i;
	}
	if ( kind == 1 ) return ora_next();
	return ora_next() & ( bits == 32 ? -1 : ( 1 << abs( bits ) ) - 1 );
}

static void random_fields( int *w, netField_t *fields, int count, int odds ) {
	int i;
	for ( i = 0; i < count; i++ )
		if ( ora_next() % 100 < odds ) w[fields[i].offset / 4] = field_value( fields[i].bits );
}

static void random_cmd( usercmd_t *c, int odds ) {
	c->serverTime += (int)( ora_next() % 400 ) - 50;
	if ( ora_next() % 100 < odds ) c->angles[0] = ora_next() & 65535;
	if ( ora_next() % 100 < odds ) c->angles[1] = ora_next() & 65535;
	if ( ora_next() % 100 < odds ) c->angles[2] = ora_next() & 65535;
	if ( ora_next() % 100 < odds ) c->forwardmove = ora_next();
	if ( ora_next() % 100 < odds ) c->rightmove = ora_next();
	if ( ora_next() % 100 < odds ) c->upmove = ora_next();
	if ( ora_next() % 100 < odds ) c->buttons = ora_next() & 65535;
	if ( ora_next() % 100 < odds ) c->weapon = ora_next();
}

static void bits_case( int maxsize, int count ) {
	msg_t m;
	int i, start = ora_seed;
	Com_Memset( buf, 0, sizeof( buf ) );
	MSG_Init( &m, buf, maxsize );
	for ( i = 0; i < count; i++ ) {
		int bits = 1 + ora_next() % 32;
		if ( bits < 32 && ora_next() & 1 ) bits = -bits;
		MSG_WriteBits( &m, ora_next(), bits );
	}
	dump( "bits", &m );
	ora_seed = start;
	MSG_BeginReading( &m );
	for ( i = 0; i < count; i++ ) {
		int bits = 1 + ora_next() % 32;
		if ( bits < 32 && ora_next() & 1 ) bits = -bits;
		ora_next();
		printf( "%x ", MSG_ReadBits( &m, bits ) );
	}
	printf( "| %d %d\n", m.bit, m.readcount );
}

static void garbage_case( int size ) {
	msg_t m;
	int i;
	entityState_t ea, eb;
	playerState_t pa, pb;
	usercmd_t ua, ub;
	for ( i = 0; i < size; i++ ) buf[i] = ora_next();
	MSG_Init( &m, buf, size );
	m.cursize = size;
	MSG_BeginReading( &m );
	Com_Memset( &ea, 0, sizeof( ea ) );
	Com_Memset( &eb, 0, sizeof( eb ) );
	Com_Memset( &pa, 0, sizeof( pa ) );
	Com_Memset( &pb, 0, sizeof( pb ) );
	Com_Memset( &ua, 0, sizeof( ua ) );
	Com_Memset( &ub, 0, sizeof( ub ) );
	for ( i = 0; i < 4; i++ ) {
		eb.number = i * 341;
		TRY {
			MSG_ReadDeltaEntity( &m, &ea, &eb, i * 341 );
			ora_words( "ge", &eb, sizeof( eb ) / 4 );
		}
		TRY {
			MSG_ReadDeltaPlayerstate( &m, &pa, &pb );
			ora_words( "gp", &pb, sizeof( pb ) / 4 );
		}
		MSG_ReadDeltaUsercmdKey( &m, i * 77777, &ua, &ub );
		ora_words( "gu", &ub, sizeof( ub ) / 4 );
	}
	printf( "at %d %d\n", m.bit, m.readcount );
}

void ora_msg( void ) {
	msg_t m;
	int i, j;
	static char text[9000];
	entityState_t ea, eb, ec;
	playerState_t pa, pb, pc;
	usercmd_t ua, ub, uc;

	for ( i = 0; i < 40; i++ ) bits_case( 2000, 1 + i * 3 );
	for ( i = 1; i < 40; i++ ) bits_case( i, 30 );

	// plain values, compressed and out of band
	for ( i = 0; i < 40; i++ ) {
		Com_Memset( buf, 0, sizeof( buf ) );
		if ( i & 1 ) MSG_InitOOB( &m, buf, 600 ); else MSG_Init( &m, buf, 600 );
		for ( j = 0; j < 40; j++ ) {
			MSG_WriteChar( &m, ora_next() );
			MSG_WriteByte( &m, ora_next() );
			MSG_WriteShort( &m, ora_next() );
			MSG_WriteLong( &m, ora_next() );
			MSG_WriteFloat( &m, ora_float( 0.001f ) );
			MSG_WriteAngle( &m, ora_float( 1.0f / 16384.0f ) );
			MSG_WriteAngle16( &m, ora_float( 1.0f / 16384.0f ) );
		}
		dump( "values", &m );
		if ( i & 1 ) MSG_BeginReadingOOB( &m ); else MSG_BeginReading( &m );
		for ( j = 0; j < 42; j++ ) {
			floatint_t f, g;
			int c = MSG_ReadChar( &m ), b = MSG_LookaheadByte( &m ), b2 = MSG_ReadByte( &m ), s = MSG_ReadShort( &m ), l = MSG_ReadLong( &m );
			f.f = MSG_ReadFloat( &m );
			b2 += MSG_ReadByte( &m );
			g.f = MSG_ReadAngle16( &m );
			printf( "%x %x %x %x %x %x %x\n", c, b, b2, s, l, f.i, g.i );
		}
	}

	for ( i = 0; i < 30; i++ ) {
		int len = i < 25 ? i * 7 : i == 25 ? 1022 : i == 26 ? 1023 : i == 27 ? 1024 : i == 28 ? 8191 : 8192;
		for ( j = 0; j < len; j++ ) text[j] = 1 + ora_next() % 255;
		text[len] = 0;
		Com_Memset( buf, 0, sizeof( buf ) );
		MSG_Init( &m, buf, MAX_MSGLEN );
		MSG_WriteString( &m, text );
		MSG_WriteBigString( &m, text );
		MSG_WriteString( &m, text );
		printf( "string %d %d %x %x\n", m.cursize, m.bit, ora_fnv( buf, m.cursize ), MSG_HashKey( text, 1024 ) );
		MSG_BeginReading( &m );
		printf( "%s\n", MSG_ReadString( &m ) );
		printf( "%x %d\n", ora_fnv( text, strlen( strcpy( text, MSG_ReadBigString( &m ) ) ) ), m.bit );
		printf( "%s\n", MSG_ReadStringLine( &m ) );
	}

	for ( i = 0; i < 160; i++ ) {
		int odds = i % 4 == 0 ? 3 : i % 4 == 1 ? 20 : i % 4 == 2 ? 100 : 0;
		Com_Memset( buf, 0, sizeof( buf ) );
		MSG_Init( &m, buf, i % 10 == 9 ? 40 : 1400 );
		Com_Memset( &ea, 0, sizeof( ea ) );
		Com_Memset( &pa, 0, sizeof( pa ) );
		Com_Memset( &ua, 0, sizeof( ua ) );
		random_fields( (int *)&ea, entityStateFields, ARRAY_LEN( entityStateFields ), 40 );
		random_fields( (int *)&pa, playerStateFields, ARRAY_LEN( playerStateFields ), 40 );
		random_cmd( &ua, 60 );
		ea.number = ora_next() & 1023;
		pa.ping = 77;
		eb = ea;
		pb = pa;
		ub = ua;
		random_fields( (int *)&eb, entityStateFields, ARRAY_LEN( entityStateFields ), odds );
		random_fields( (int *)&pb, playerStateFields, ARRAY_LEN( playerStateFields ), odds );
		random_cmd( &ub, odds );
		for ( j = 0; j < 16; j++ ) {
			if ( ora_next() % 100 < odds ) pb.stats[j] = ora_next() & 0x7fff;
			if ( ora_next() % 100 < odds ) pb.persistant[j] = ora_next();
			if ( ora_next() % 100 < odds ) pb.powerups[j] = ora_next();
		}
		for ( j = 0; j < MAX_WEAPONS; j++ ) if ( ora_next() % 100 < odds ) pb.ammo[j] = (int)( ora_next() % 1000 ) - 1;
		MSG_WriteDeltaEntity( &m, &ea, &eb, i & 1 );
		dump( "entity", &m );
		MSG_WriteDeltaEntity( &m, &ea, NULL, qtrue );
		MSG_WriteDeltaPlayerstate( &m, i % 5 ? &pa : NULL, &pb );
		dump( "player", &m );
		MSG_WriteDeltaUsercmdKey( &m, i * 1234567, &ua, &ub );
		dump( "all", &m );
		MSG_BeginReading( &m );
		Com_Memset( &ec, 0, sizeof( ec ) );
		Com_Memset( &uc, 0, sizeof( uc ) );
		shownet.integer = shownets[i % 6];
		cl_shownet = &shownet;
		TRY {
			if ( ( i & 1 ) || memcmp( &ea, &eb, sizeof( ea ) ) ) {
				j = MSG_ReadBits( &m, GENTITYNUM_BITS );
				ec.number = j;
				MSG_ReadDeltaEntity( &m, &ea, &ec, j );
				ora_words( "re", &ec, sizeof( ec ) / 4 );
			}
			j = MSG_ReadBits( &m, GENTITYNUM_BITS );
			ec.number = j;
			MSG_ReadDeltaEntity( &m, &ea, &ec, j );
			ora_words( "removed", &ec, sizeof( ec ) / 4 );
			MSG_ReadDeltaPlayerstate( &m, i % 5 ? &pa : NULL, &pc );
			ora_words( "rp", &pc, sizeof( pc ) / 4 );
			MSG_ReadDeltaUsercmdKey( &m, i * 1234567, &ua, &uc );
			ora_words( "ru", &uc, sizeof( uc ) / 4 );
		}
	}
	for ( i = 0; i < 60; i++ ) {
		shownet.integer = shownets[i % 6];
		garbage_case( 5 + i * 9 );
	}
}

void ora_huff( void ) {
	static byte data[70000];
	static const char words[] = "\\name\\UnnamedPlayer\\rate\\25000\\snaps\\40\\model\\sarge\\cg_predictItems\\1 ";
	msg_t m;
	int i, j;
	for ( i = 0; i < 80; i++ ) {
		int len = i < 40 ? i : i * i / 2;
		Com_Memset( data, 0, sizeof( data ) );
		for ( j = 0; j < len; j++ )
			data[j] = i % 3 == 0 ? ora_next() : i % 3 == 1 ? words[j % ( sizeof( words ) - 1 )] : 'a' + ora_next() % 5;
		Com_Memset( &m, 0, sizeof( m ) );
		m.data = data;
		m.maxsize = MAX_MSGLEN;
		m.cursize = len;
		Huff_Compress( &m, i % 2 * 12 );
		printf( "pack %d ", m.cursize );
		ora_hex( data, m.cursize );
		Huff_Decompress( &m, i % 2 * 12 );
		printf( "unpack %d %x\n", m.cursize, ora_fnv( data, m.cursize ) );
	}
}

extern int ora_now, ora_quiet;

static void pump( netchan_t *to, netsrc_t sock, int drop ) {
	netadr_t from;
	msg_t m;
	int n = 0;
	MSG_Init( &m, buf, MAX_MSGLEN );
	while ( NET_GetLoopPacket( sock, &from, &m ) ) {
		int ok;
		printf( "packet %d %x ", m.cursize, ora_fnv( m.data, m.cursize ) );
		ora_hex( m.data, m.cursize < 24 ? m.cursize : 24 );
		if ( drop && n++ % drop == drop - 1 ) { printf( "lost\n" ); continue; }
		ok = Netchan_Process( to, &m );
		printf( "process %d in=%d dropped=%d frag=%d size=%d read=%d bit=%d %x\n", ok, to->incomingSequence, to->dropped,
			to->fragmentLength, m.cursize, m.readcount, m.bit, ok ? ora_fnv( m.data, m.cursize ) : 0 );
	}
}

void ora_net( void ) {
	static const int sizes[] = { 0, 1, 4, 100, 1299, 1300, 1301, 2599, 2600, 2601, 5000, 16000, 16380 };
	static byte data[MAX_MSGLEN];
	static netchan_t ends[2];
	netadr_t adr;
	int i, j, side, round;

	Cvar_Init();
	Netchan_Init( 0x1a2b3 );
	Cvar_Set( "showpackets", "1" );
	Cvar_Set( "showdrop", "1" );
	Com_Memset( &adr, 0, sizeof( adr ) );
	adr.type = NA_LOOPBACK;
	Netchan_Setup( NS_CLIENT, &ends[0], adr, 0xa2b3, 0x12345678, qfalse );
	Netchan_Setup( NS_SERVER, &ends[1], adr, 0xa2b3, 0x12345678, qfalse );
	for ( round = 0; round < 3; round++ ) {
		for ( i = 0; i < ARRAY_LEN( sizes ); i++ ) {
			for ( j = 0; j < sizes[i]; j++ ) data[j] = ora_next();
			side = ( i + round ) & 1;
			ora_now += 50;
			Netchan_Transmit( &ends[side], sizes[i], data );
			while ( ends[side].unsentFragments ) Netchan_TransmitNextFragment( &ends[side] );
			printf( "sent out=%d time=%d size=%d\n", ends[side].outgoingSequence, ends[side].lastSentTime, ends[side].lastSentSize );
			pump( &ends[side ^ 1], side ^ 1, round * 3 );
		}
	}
	// more than sixteen waiting packets lose the oldest
	for ( i = 0; i < 20; i++ ) Netchan_Transmit( &ends[0], i, data );
	pump( &ends[1], NS_SERVER, 0 );
	// a wrong challenge is refused
	ends[1].challenge++;
	Netchan_Transmit( &ends[0], 10, data );
	pump( &ends[1], NS_SERVER, 0 );
	NET_OutOfBandPrint( NS_CLIENT, adr, "getinfo %s", "xxx" );
	NET_OutOfBandData( NS_CLIENT, adr, (byte *)"connect \"\\name\\Player\\rate\\25000\\protocol\\71\"", 45 );
	{
		msg_t m;
		netadr_t from;
		MSG_Init( &m, buf, MAX_MSGLEN );
		while ( NET_GetLoopPacket( NS_SERVER, &from, &m ) ) ora_hex( m.data, m.cursize );
	}
}

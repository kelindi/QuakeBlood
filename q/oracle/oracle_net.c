// Addresses, delayed packets, the legacy protocol and what client and server add to a channel.
#include "oracle.h"
#include <sys/socket.h>
#include <netdb.h>
#include "../client/client.h"
#include "../server/server.h"

clientConnection_t clc;
extern cvar_t *cl_packetdelay, *sv_packetdelay, *com_timescale, *developer;

// Names are never looked up: only numbers count as addresses.
int ora_getaddrinfo( const char *host, const char *port, const struct addrinfo *hints, struct addrinfo **out ) {
	struct addrinfo h;
	if ( hints ) h = *hints; else memset( &h, 0, sizeof( h ) );
	h.ai_flags |= AI_NUMERICHOST;
#undef getaddrinfo
	return getaddrinfo( host, port, &h, out );
}

void Sys_SendPacket( int length, const void *data, netadr_t to ) {
	printf( "out %d %s ", length, NET_AdrToStringwPort( to ) );
	ora_hex( data, length );
}
void CL_PacketEvent( netadr_t from, msg_t *msg ) {}
void Com_RunAndTimeServerPacket( netadr_t *from, msg_t *msg ) {}
int SV_RateMsec( client_t *client ) { return 5; }
#undef Z_Malloc
#undef Z_MallocDebug
void *Z_Malloc( int n ) { return calloc( 1, n ); }
void *Z_MallocDebug( int n, char *label, char *file, int line ) { return calloc( 1, n ); }

#include "part_cidr.h"

// Left out: numbers with a leading zero or over 32 bits, which C libraries read differently.
static const char *texts[] = {
	"localhost", "1.2.3.4", "1.2.3.4:27961", "1.2.3.4:", "1.2.3.4:70000", "1.2.3.4:-1", "10.0.0.1", "172.16.5.5", "172.32.0.1", "192.168.1.1",
	"127.0.0.1", "0x7f.1", "1.2", "4294967295", "1.2.3.256", "1.2.3.4.5", "1.2.3.", "", ":", ":5",
	"::", "::1", "[::1]", "[::1]:5", "[::1]x:5", "::1:5", "fe80::1", "fc00::5", "fd12:3456::1", "2001:db8:0:0:1:0:0:1", "2001:db8::1:0:0:1",
	"1:2:3:4:5:6:7:8", "1:2:3:4:5:6:7", "1::2::3", "1:2:3:4:5:6:7:8:9", "::ffff:1.2.3.4", "::1.2.3.4", "1::1.2.3.4", "::1.2.3", "12345::1",
	"[1.2.3.4]:8", "[1.2.3.4", "1:0:0:2:0:0:0:3", "0:0:1::", "1::", "::ffff:0:0", "FFFF::ABCD", "1.2.3.4]:9", "1.2.3.5", "1.2.3.4x", "[]:5", "::1]:9",
};

void ora_adr( void ) {
	static const int kinds[] = { NA_UNSPEC, NA_IP, NA_IP6 };
	static const int masks[] = { -1, 0, 1, 7, 8, 9, 24, 31, 32, 33, 47, 64, 127, 128, 129 };
	static const char *nets[] = { "1.2.3.4/24", "1.2.3.4", "1.2.3.4/0", "1.2.3.4/33", "::1/64", "::1/128", "::1/0", "::1", "1.2.3.4/", "localhost/8", "9.9.9.9:5/3" };
	static netadr_t all[80];
	netadr_t a;
	int i, j, k, n = 0, bits;
	Cvar_Init();
	Cmd_Init();
	ora_quiet = 1;
	for ( k = 0; k < 8; k++ ) {
		Cvar_Get( "net_enabled", "3", CVAR_LATCH | CVAR_ARCHIVE );
		Cvar_Set2( "net_enabled", va( "%d", k ), qtrue );
		NET_Config( qfalse );
		for ( j = 0; j < 3; j++ ) for ( i = 0; i < ARRAY_LEN( texts ); i++ ) {
			int ret;
			memset( &a, 0, sizeof( a ) );
			ret = NET_StringToAdr( texts[i], &a, kinds[j] );
			if ( !ret ) { printf( "none\n" ); continue; }
			printf( "%d %d %s ", ret, a.type == NA_LOOPBACK ? 0 : BigShort( a.port ) & 65535, NET_AdrToString( a ) );
			printf( "%s %d\n", NET_AdrToStringwPort( a ), Sys_IsLANAddress( a ) );
			if ( k == 3 && j == 0 ) all[n++] = a;
		}
	}
	Cvar_Set2( "net_enabled", "3", qtrue );
	NET_Config( qfalse );
	all[n].type = NA_BAD; n++;
	all[n].type = NA_BOT; n++;
	for ( i = 0; i < n; i++ ) {
		for ( j = 0; j < n; j++ ) {
			printf( "%d%d", NET_CompareAdr( all[i], all[j] ), NET_CompareBaseAdr( all[i], all[j] ) );
			for ( k = 0; k < ARRAY_LEN( masks ); k++ ) printf( "%d", NET_CompareBaseAdrMask( all[i], all[j], masks[k] ) );
			printf( " " );
		}
		printf( "\n" );
	}
	for ( i = 0; i < ARRAY_LEN( nets ); i++ ) {
		static char copy[64];
		strcpy( copy, nets[i] );
		if ( SV_ParseCIDRNotation( &a, &bits, copy ) ) printf( "refused\n" );
		else printf( "%s %d\n", NET_AdrToString( a ), bits );
	}
}

static byte buf[MAX_MSGLEN + 64], got[MAX_MSGLEN + 64];
static client_t peer;

static void fill( msg_t *m, int longs, int count ) {
	int i;
	memset( buf, 0, sizeof( buf ) );
	MSG_Init( m, buf, MAX_MSGLEN );
	MSG_Bitstream( m );
	for ( i = 0; i < longs; i++ ) MSG_WriteLong( m, ora_next() );
	for ( i = 0; i < count; i++ ) MSG_WriteByte( m, ora_next() );
}

static void show( const char *label, int ok, msg_t *m ) {
	printf( "%s %d %d %d %d %x\n", label, ok, m->cursize, m->readcount, m->bit, ora_fnv( m->data, m->cursize ) );
}

static void take( netsrc_t side ) {
	netadr_t from;
	msg_t m;
	MSG_Init( &m, got, MAX_MSGLEN );
	while ( NET_GetLoopPacket( side, &from, &m ) ) {
		printf( "wire %d %x\n", m.cursize, ora_fnv( m.data, m.cursize ) );
		if ( side == NS_SERVER ) show( "server", SV_Netchan_Process( &peer, &m ), &m );
		else show( "client", CL_Netchan_Process( &clc.netchan, &m ), &m );
	}
}

static void command( char *out ) {
	int i, len = ora_next() % 30;
	for ( i = 0; i < len; i++ ) out[i] = ora_next() % 6 ? 32 + ora_next() % 95 : 128 + ora_next() % 128;
	out[len] = 0;
}

void ora_legacy( void ) {
	static const int sizes[] = { 0, 1, 2, 8, 50, 900, 1290, 1300, 3000, 6000 };
	static byte packet[8] = { 255, 255, 255, 255, 5, 6, 7, 8 };
	netadr_t a;
	msg_t m;
	int i, j, compat;
	Cvar_Init();
	Cmd_Init();
	developer = Cvar_Get( "developer", "1", 0 );
	Netchan_Init( 77 );
	com_timescale = Cvar_Get( "timescale", "1", 0 );
	cl_packetdelay = Cvar_Get( "cl_packetdelay", "0", 0 );
	sv_packetdelay = Cvar_Get( "sv_packetdelay", "0", 0 );
	memset( &a, 0, sizeof( a ) );
	a.type = NA_LOOPBACK;
	for ( compat = 0; compat < 2; compat++ ) {
		clc.challenge = peer.challenge = 0x13572468 + compat;
		peer.compat = compat;
		peer.netchan_end_queue = &peer.netchan_start_queue;
		Netchan_Setup( NS_CLIENT, &clc.netchan, a, 77, clc.challenge, compat );
		Netchan_Setup( NS_SERVER, &peer.netchan, a, 77, clc.challenge, compat );
		for ( i = 0; i < MAX_RELIABLE_COMMANDS; i++ ) {
			memset( clc.serverCommands[i], 0, 64 );
			memset( clc.reliableCommands[i], 0, 64 );
			command( clc.serverCommands[i] );
			command( clc.reliableCommands[i] );
			memcpy( peer.reliableCommands[i], clc.serverCommands[i], 64 );
		}
		memset( peer.lastClientCommandString, 0, 64 );
		for ( i = 0; i < 30; i++ ) {
			fill( &m, i % 5 == 4 ? 0 : 3, sizes[i % 10] );
			CL_Netchan_Transmit( &clc.netchan, &m );
			take( NS_SERVER );
			memcpy( peer.lastClientCommandString, clc.reliableCommands[i], 64 );
			for ( j = 0; j < i % 4; j++ ) {
				fill( &m, 0, 0 );
				MSG_WriteLong( &m, i );
				{ int k; for ( k = 0; k < sizes[( i + j * 3 ) % 10]; k++ ) MSG_WriteByte( &m, ora_next() ); }
				SV_Netchan_Transmit( &peer, &m );
			}
			while ( ( j = SV_Netchan_TransmitNextFragment( &peer ) ) >= 0 ) printf( "next %d\n", peer.netchan_start_queue != NULL );
			take( NS_CLIENT );
		}
		fill( &m, 1, 3000 );
		SV_Netchan_Transmit( &peer, &m );
		SV_Netchan_Transmit( &peer, &m );
		SV_Netchan_FreeQueue( &peer );
		printf( "freed %d\n", peer.netchan_start_queue == NULL );
		take( NS_CLIENT );
	}
	// delayed packets
	ora_quiet = 1;
	NET_StringToAdr( "1.2.3.4:5", &a, NA_IP );
	ora_quiet = 0;
	for ( i = 0; i < 60; i++ ) {
		static const char *delays[] = { "0", "10", "50", "5000", "0", "20" };
		static const char *scales[] = { "1", "2", "0.5", "1", "3" };
		Cvar_Set( "cl_packetdelay", delays[i % 6] );
		Cvar_Set( "sv_packetdelay", delays[i / 6 % 6] );
		Cvar_Set( "timescale", scales[i / 12] );
		packet[4] = i;
		ora_now += 7 * ( i % 5 );
		NET_SendPacket( i & 1 ? NS_SERVER : NS_CLIENT, 4 + i % 5, packet, a );
		printf( "now %d\n", ora_now );
		NET_FlushPacketQueue();
	}
	ora_now += 3000;
	NET_FlushPacketQueue();
}

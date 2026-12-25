// Shared by the oracle files: deterministic inputs that q/oracle_tests*.blood repeats.
#include <setjmp.h>
#include "q_shared.h"
#include "qcommon.h"

extern jmp_buf ora_jmp;
extern int ora_seed;
unsigned ora_next( void );
float ora_float( float scale );
void ora_hex( const void *data, int len );
void ora_words( const char *label, const void *data, int count );
unsigned ora_fnv( const byte *data, int len );
#define TRY if ( !setjmp( ora_jmp ) )

void ora_tables( void );
void ora_layout( void );
void ora_msg( void );
void ora_huff( void );
void ora_net( void );
void ora_console( void );
void ora_text( void );
void ora_complete( void );
void ora_adr( void );
void ora_legacy( void );
extern int ora_now, ora_quiet;

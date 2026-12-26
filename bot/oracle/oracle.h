#include "../qcommon/q_shared.h"
#include "l_memory.h"
#include "l_libvar.h"
#include "l_script.h"
#include "l_precomp.h"
#include "l_struct.h"
#include "l_log.h"
#include "aasfile.h"
#include "botlib.h"
#include "be_aas.h"
#include "be_aas_funcs.h"
#include "be_interface.h"
#include "be_ea.h"
#include "be_ai_weight.h"
#include "be_ai_goal.h"
#include "be_ai_move.h"
#include "be_ai_weap.h"
#include "be_ai_chat.h"
#include "be_ai_char.h"
#include "be_ai_gen.h"

/* Bits of a float, so that fixtures compare exactly. */
unsigned bits(float f);
/* Adds to the transcript. */
void out(const char *fmt, ...);
/* Text with everything outside printable ASCII, and backslashes, as \xx. */
void put_text(const char *s);
void put_vec(const float *v);
/* In digest mode the transcript is replaced by the number of lines and a hash of them, printed
   at each mark. Set FULL=1 in the environment to see the lines. */
void digest(int on);
void mark(const char *name);
/* Adds the messages, commands and log text that the library produced since the last call. */
void drain(void);

void isolated(void (*f)(char *), char *arg);

/* Random numbers for the test programs, apart from the library's and the navigation's. */
void pick_seed(unsigned s);
unsigned pick(unsigned n);
float pickf(float lo, float hi);

/* The sample files' names, sorted, and the hand-written files of cases.txt in order. */
extern int numfiles, numcases;
extern char *files[], *cases[];
extern char *casetext[];
/* Functions of the library that its headers do not declare. */
int AAS_StartFrame(float time);
void BotResetChatAI(void);
void ScaleFuzzyBalanceRange(weightconfig_t *config, float scale);
void EA_Tell(int client, int clientto, char *str);
void EA_UseItem(int client, char *it);
void EA_DropItem(int client, char *it);
void EA_UseInv(int client, char *inv);
void EA_DropInv(int client, char *inv);

int ends_with(const char *s, const char *end);

void nav_reset(unsigned seed, char *entities);
unsigned long long nav_digest(void);

void run_scripts(void);
void run_edge(void);
void run_basics(void);
void run_characters(void);
void run_weights(void);
void run_weapons(void);
void run_chat(void);
void run_cases(void);
void run_library(void);
void run_maps(void);
/* Added to be_ai_chat.c and be_ai_weap.c by build.sh. */
void oracle_dump_chat(int state);
void oracle_write_weapons(FILE *fp);

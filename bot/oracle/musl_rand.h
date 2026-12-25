/* What the engine gets from Emscripten's C library: its rand(), and a ctime() that can be freed. */
#ifndef MUSL_RAND_H
#define MUSL_RAND_H
#include <stdlib.h>
#include <time.h>
int oracle_rand(void);
void oracle_srand(unsigned s);
char *oracle_ctime(const time_t *t);
#define rand oracle_rand
#define srand oracle_srand
#define ctime oracle_ctime
#endif

#ifndef VIEWS_H
#define VIEWS_H
#include "data.h"
extern Data *D;                         /* nykyinen data, ei koskaan NULL */
extern char v_status[160];              /* päivityksen tila otsikkorivillä */
enum { V_QUIT, V_OK, V_REFRESH };
void v_draw(void);
int  v_key(int k);

/* YK:n siviiliuhriluvut eivät ole koneluettavassa syötteessä: päivitä käsin. */
#define UN_KILLED  17994
#define UN_INJURED 57854
#define UN_DATE    "17.11.2026"
#define UN_URL     "https://ukraine.ohchr.org/"
#endif

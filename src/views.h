#ifndef VIEWS_H
#define VIEWS_H
#include "data.h"
extern Data *D;                         /* current data, never NULL */
extern char v_status[160];              /* update status in the title bar */
enum { V_QUIT, V_OK, V_REFRESH };
void v_draw(void);
void v_data(Data *n);                   /* switch to new data, keeping the place in lists */
int  v_key(int k);
bool v_new_theme(void);                 /* another dc program has saved a theme for all */
void v_theme(const char *name);          /* loads the settings; name may be NULL */

/* The UN civilian casualty figures have no machine-readable feed: update by hand. */
#define UN_KILLED  17994
#define UN_INJURED 57854
#define UN_DATE    "2026-11-17"
#define UN_URL     "https://ukraine.ohchr.org/"
#endif

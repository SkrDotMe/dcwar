/* Data model: losses, air raids, front line, confirmed losses, news, air alerts,
 * front line weather and the Russian economy. */
#ifndef DATA_H
#define DATA_H
#include "util.h"
#include <time.h>

enum { C_PERS, C_TANK, C_APC, C_ART, C_DRONE, C_VEH, C_MRL, C_AA, C_CRUISE,
       C_PLANE, C_HELI, C_SPEC, C_UGV, C_SHIP, C_SUB, NC };
extern const char *CAT[NC], *CATS[NC];          /* long and short name */
#define WAR_START 19047                         /* 24 Feb 2022 */

typedef struct { int date; int tot[NC], inc[NC]; char *dir; } Day;
typedef struct { int date; int launched, destroyed; } Raid;
typedef struct { int date; char *model; int launched, destroyed; } RaidModel;
typedef struct { int date; long long id; double after, before, unknown, freed, pct; } Area;
typedef struct { int date; time_t t; char *text; } Event;
typedef struct { int date; time_t t; long long id; } Snap;  /* one version of the front line map */
typedef struct { int d[4], total; } OryxRow;    /* destroyed, damaged, abandoned, captured */
typedef struct { char *name; OryxRow ru, ua; bool has_ru, has_ua; } Oryx;
typedef struct { time_t t; const char *src; char *title, *body, *link; } News;

enum { NREGION = 26, NPLACE = 6 };
typedef struct { const char *name, *city; bool on; time_t since; } Alert;       /* since is set only when on */
typedef struct { const char *place, *sky, *sky2; time_t t; double temp, wind, rain, tmin, tmax, wind2, rain2; } Weather;  /* now; tomorrow */
enum { E_BRENT, E_RUB, E_RATE, NE };
extern const char *ECON[NE], *ECONS[NE];        /* long and short name */
#define ECON_START 18993                        /* 1 Jan 2022 */

typedef struct {
    Day *day; int nday;
    Raid *raid; int nraid;
    RaidModel *model; int nmodel;
    Area *area; int narea;
    Event *event; int nevent;
    Oryx *oryx; int noryx; int oryx_date;
    News *news; int nnews;
    Snap *snap; int nsnap;
    int *mend; int nmend;       /* indexes of the last snapshot of each month */
    Alert alert[NREGION]; int nalert; time_t alert_t;
    Weather wx[NPLACE]; int nwx;
    double *econ[NE]; int necon;    /* one value per day from ECON_START, NAN if none */
} Data;

Data *data_load(void);
void  data_free(Data *d);

typedef enum { U_DAY, U_WEEK, U_MONTH, U_QUART, U_YEAR, NU } Unit;
extern const char *UNIT[NU];
typedef struct {
    int start, end;             /* first and last day that has a report */
    int ndays; bool partial;    /* period still running */
    int sum[NC], known[NC], tot[NC];
    int rl, rd, rdays;          /* air raids: launched, intercepted, days in the data */
    double ec[NE];              /* average, NAN if none */
} Period;
int  build_periods(const Data *d, Unit u, Period **out);
int  period_start(int day, Unit u);
const char *period_name(const Period *p, Unit u, bool lng);

int    day_index(const Data *d, int date);      /* nearest <= date, -1 if none */
double avg(const Data *d, int cat, int idx, int n);   /* n-day average, or NAN */
long   sum_last(const Data *d, int cat, int idx, int n);
int    rank_of(const Data *d, int cat, int idx);

/* The next round number and when it is reached at the pace of the last 30 days. */
typedef struct { int cat, total, next, left, eta, passed, passed_date; double rate; } Milestone;
bool   milestone(const Data *d, int cat, Milestone *m);
int    snap_before(const Data *d, int date);    /* last snapshot before the date, or -1 */
bool   area_read(long long id, int date, Area *a);  /* only from the cache */

/* Search in news and front line events, newest first. All words must match. */
typedef struct { time_t t; bool news; int i; } Hit;
int    search(const Data *d, const char *q, Hit **out);
const char *hit_text(const Data *d, const Hit *h, const char *q);   /* starts near the first match */
const Raid *raid_at(const Data *d, int date);
int    first_model(const Data *d, int date);    /* index or nmodel */

bool   alerts_fresh(const Data *d);             /* recent enough to act on */
/* Regions under alert, newest first. Alerts older than a month (occupied Luhansk
 * and Sevastopol) come last and are counted in *lasting. */
int    alert_list(const Data *d, const Alert *out[NREGION], int *lasting);
const char *alert_text(const Data *d);          /* one line, for example "2 regions: Kyiv, Sumy" */
double econ_last(const Data *d, int k, int date, int *when);    /* newest value up to the date, or NAN */
#endif

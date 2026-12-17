/* Datamalli: tappiot, ilmaiskut, rintama, vahvistetut tappiot ja uutiset. */
#ifndef DATA_H
#define DATA_H
#include "util.h"
#include <time.h>

enum { C_PERS, C_TANK, C_APC, C_ART, C_DRONE, C_VEH, C_MRL, C_AA, C_CRUISE,
       C_PLANE, C_HELI, C_SPEC, C_UGV, C_SHIP, C_SUB, NC };
extern const char *CAT[NC], *CATS[NC];          /* pitkä ja lyhyt nimi */
#define WAR_START 19047                         /* 24.2.2022 */

typedef struct { int date; int tot[NC], inc[NC]; char *dir; } Day;
typedef struct { int date; int launched, destroyed; } Raid;
typedef struct { int date; char *model; int launched, destroyed; } RaidModel;
typedef struct { int date; long long id; double after, before, unknown, freed, pct; } Area;
typedef struct { int date; time_t t; char *text; } Event;
typedef struct { int d[4], total; } OryxRow;    /* tuhottu, vaurioitunut, hylätty, kaapattu */
typedef struct { char *name; OryxRow ru, ua; bool has_ru, has_ua; } Oryx;
typedef struct { time_t t; const char *src; char *title, *body, *link; } News;
enum { P_OCC = 1, P_OLD, P_UNK, P_FREE };
typedef struct { int cls, nring, *len; double (**ring)[2]; } Poly;

typedef struct {
    Day *day; int nday;
    Raid *raid; int nraid;
    RaidModel *model; int nmodel;
    Area *area; int narea;
    Event *event; int nevent;
    Oryx *oryx; int noryx; int oryx_date;
    News *news; int nnews;
    Poly *poly; int npoly;
} Data;

Data *data_load(void);
void  data_free(Data *d);

typedef enum { U_DAY, U_WEEK, U_MONTH, U_QUART, U_YEAR, NU } Unit;
extern const char *UNIT[NU];
typedef struct {
    int start, end;             /* ensimmäinen ja viimeinen päivä, jolta on raportti */
    int ndays; bool partial;    /* jakso kesken */
    int sum[NC], known[NC], tot[NC];
    int rl, rd, rdays;          /* ilmaiskut: laukaistu, torjuttu, päiviä datassa */
} Period;
int  build_periods(const Data *d, Unit u, Period **out);
int  period_start(int day, Unit u);
const char *period_name(const Period *p, Unit u, bool lng);

int    day_index(const Data *d, int date);      /* lähin <= date, -1 jos ei ole */
double avg(const Data *d, int cat, int idx, int n);   /* n päivän keskiarvo, NAN */
long   sum_last(const Data *d, int cat, int idx, int n);
int    rank_of(const Data *d, int cat, int idx);
const Raid *raid_at(const Data *d, int date);
int    first_model(const Data *d, int date);    /* indeksi tai nmodel */
#endif

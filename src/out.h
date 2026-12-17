/* Output without the interactive view: text, CSV and JSON. Returns the exit code. */
#ifndef OUT_H
#define OUT_H
#include "data.h"
extern const char *const TOPICS;                /* topics of out_json */
int out_unit(const char *s);                    /* "week" -> U_WEEK, -1 if unknown */
int out_summary(void);
int out_csv(Unit u);
int out_line(void);
int out_milestones(bool json);
int out_search(const char *q, bool json);
int out_report(Unit u, bool net, bool json);    /* net: may fetch area figures */
bool out_topic(const char *topic);             /* is it valid for out_json */
int out_json(const char *topic);
#endif

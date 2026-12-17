/* Front line map with time travel: one snapshot per month, changes highlighted. */
#ifndef MAP_H
#define MAP_H
#include <stdbool.h>
extern long long map_want[2];           /* snapshots the last drawing lacked, or 0 */
extern bool map_offline;
void map_draw(int y0, int y1);          /* first and last row to use */
bool map_key(int k);
void map_show(int date);                /* go to the month of the date */
void map_failed(long long id);          /* 0 forgets earlier failures */
#endif

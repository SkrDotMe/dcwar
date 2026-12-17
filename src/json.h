/* Pieni JSON-jäsennin. Puu elää yhdessä muistialueessa ja vapautetaan kerralla. */
#ifndef JSON_H
#define JSON_H
#include <stddef.h>
typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;
typedef struct JNode {
    JType t; double n; const char *s, *key;
    struct JNode *child, *next;
} JNode;
typedef struct { JNode *root; void *blocks; char *buf; } JDoc;
JDoc   j_load(const char *path);                 /* root = NULL, jos virhe */
void   j_free(JDoc *d);
JNode *j_get(const JNode *o, const char *key);
const char *j_str(const JNode *o, const char *key);   /* "" jos puuttuu */
#endif

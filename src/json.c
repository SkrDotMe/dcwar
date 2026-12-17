#include "json.h"
#include "util.h"
#include <stdlib.h>
#include <string.h>

enum { BLK = 2048, MAXDEPTH = 64 };
typedef struct Block { struct Block *next; int used; JNode n[BLK]; } Block;
typedef struct { char *p; Block *b; } P;

static JNode *node(P *p, JType t) {
    if (!p->b || p->b->used == BLK) { Block *b = xcalloc(1, sizeof *b); b->next = p->b; p->b = b; }
    JNode *n = &p->b->n[p->b->used++]; n->t = t; return n;
}
static void ws(P *p) { while (*p->p == ' ' || *p->p == '\n' || *p->p == '\r' || *p->p == '\t') p->p++; }
static int hex4(const char *s) {
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i]; int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if ((c | 32) >= 'a' && (c | 32) <= 'f') d = (c | 32) - 'a' + 10;
        else return -1;
        v = v * 16 + d;
    }
    return v;
}
/* Decodes a string in place: the result is never longer than the source. */
static char *string(P *p) {
    if (*p->p != '"') return NULL;
    char *r = ++p->p, *o = r, *s = r;
    while (*s && *s != '"') {
        if (*s != '\\') { *o++ = *s++; continue; }
        s++;
        switch (*s) {
        case 'n': *o++ = '\n'; s++; break;
        case 't': *o++ = '\t'; s++; break;
        case 'r': case 'b': case 'f': *o++ = ' '; s++; break;
        case 'u': {
            int c = hex4(s + 1); if (c < 0) return NULL;
            s += 5;
            if (c >= 0xD800 && c < 0xDC00 && s[0] == '\\' && s[1] == 'u') {
                int l = hex4(s + 2);
                if (l >= 0xDC00 && l < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (l - 0xDC00); s += 6; }
            }
            if (c == 0 || (c >= 0xD800 && c < 0xE000)) c = 0xFFFD;
            o += u_put((uint32_t)c, o); break; }
        case 0: return NULL;
        default: *o++ = *s++;
        }
    }
    if (*s != '"') return NULL;
    p->p = s + 1; *o = 0;
    return r;
}
static JNode *value(P *p, int depth) {
    ws(p);
    char c = *p->p;
    if (depth > MAXDEPTH) return NULL;
    if (c == '{' || c == '[') {
        char end = c == '{' ? '}' : ']';
        JNode *n = node(p, c == '{' ? J_OBJ : J_ARR), **tail = &n->child;
        p->p++; ws(p);
        if (*p->p == end) { p->p++; return n; }
        for (;;) {
            const char *key = NULL;
            ws(p);
            if (c == '{') { key = string(p); ws(p); if (!key || *p->p++ != ':') return NULL; }
            JNode *v = value(p, depth + 1); if (!v) return NULL;
            v->key = key; *tail = v; tail = &v->next;
            ws(p);
            if (*p->p == ',') { p->p++; continue; }
            if (*p->p == end) { p->p++; return n; }
            return NULL;
        }
    }
    if (c == '"') { JNode *n = node(p, J_STR); n->s = string(p); return n->s ? n : NULL; }
    if (!strncmp(p->p, "true", 4))  { p->p += 4; JNode *n = node(p, J_BOOL); n->n = 1; return n; }
    if (!strncmp(p->p, "false", 5)) { p->p += 5; return node(p, J_BOOL); }
    if (!strncmp(p->p, "null", 4))  { p->p += 4; return node(p, J_NULL); }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char *e; double d = strtod(p->p, &e);
        if (e == p->p) return NULL;
        p->p = e; JNode *n = node(p, J_NUM); n->n = d; return n;
    }
    return NULL;
}
JDoc j_load(const char *path) {
    JDoc d = {0};
    d.buf = read_file(path, NULL); if (!d.buf) return d;
    P p = { d.buf, NULL };
    d.root = value(&p, 0); d.blocks = p.b;
    if (!d.root) j_free(&d);
    return d;
}
void j_free(JDoc *d) {
    for (Block *b = d->blocks; b;) { Block *n = b->next; free(b); b = n; }
    free(d->buf); memset(d, 0, sizeof *d);
}
JNode *j_get(const JNode *o, const char *k) {
    if (!o || o->t != J_OBJ) return NULL;
    for (JNode *c = o->child; c; c = c->next) if (!strcmp(c->key, k)) return c;
    return NULL;
}
const char *j_str(const JNode *o, const char *k) {
    JNode *n = j_get(o, k); return n && n->t == J_STR ? n->s : "";
}

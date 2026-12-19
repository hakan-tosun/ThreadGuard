#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

/* Sayı taşmasını, işaretleri ve sonda kalan karakterleri reddet. */
static unsigned number(const char *s, unsigned max) {
    if (!isdigit((unsigned char)*s)) return 0;
    char *end;
    errno = 0;
    unsigned long n = strtoul(s, &end, 10);
    return errno || *end || n > max ? 0 : (unsigned)n;
}

static int buffer_id(const char *s) {
    return !strcmp(s,"A") ? A : !strcmp(s,"B") ? B : NONE;
}

/* Zaman ve bağlantı satırları herhangi bir sırada gelebilir. */
static Worker *lookup(Config *c, const char *id) {
    if ((*id != 'P' && *id != 'C') || id[1]=='0' ||
        !number(id+1,999999999)) return NULL;
    for (size_t i=0; i<c->count; ++i)
        if (!strcmp(id,c->workers[i].id)) return &c->workers[i];
    if (c->count == LIMIT) return NULL;
    Worker *w = &c->workers[c->count++];
    strcpy(w->id,id);
    w->input = w->output = NONE;
    return w;
}

static bool parse(Config *c, char *s) {
    char *p;
    if ((p=strchr(s,'['))) {
        char *end = strchr(p,']');
        if (!end || end[1]) return false;
        *p = *end = 0;
        int b = buffer_id(s);
        if (b == NONE || c->capacity[b]) return false;
        c->capacity[b] = number(p+1,1000000);
        return c->capacity[b] != 0;
    }
    if ((p=strchr(s,':'))) {
        *p++ = 0;
        if (!strcmp(s,"t")) {
            if (c->seconds) return false;
            c->seconds = number(p,86400);
            return c->seconds != 0;
        }
        Worker *w = lookup(c,s);
        if (!w || w->ms) return false;
        w->ms = number(p,86400000);
        return w->ms != 0;
    }
    p = strchr(s,'>');
    if (!p) return false;
    *p++ = 0;
    int in = NONE, out = NONE;
    const char *id = s;
    if (*s == 'P') {
        out = buffer_id(p);
        if (out == NONE) return false;
    } else {
        in = buffer_id(s);
        if (in == NONE || *p != 'C') return false;
        id = p;
        char *q = strchr(p,'>');
        if (q) {
            *q++ = 0;
            out = buffer_id(q);
            if (out == NONE || out == in) return false;
        }
    }
    Worker *w = lookup(c,id);
    if (!w || w->input != NONE || w->output != NONE) return false;
    w->input = in;
    w->output = out;
    return true;
}

bool load_config(const char *path, Config *c) {
    FILE *fp = fopen(path,"r");
    if (!fp) { perror(path); return false; }
    *c = (Config){0};
    char line[1024];
    unsigned row = 0;
    while (fgets(line,sizeof line,fp)) {
        ++row;
        if (!strchr(line,'\n') && !feof(fp)) goto invalid;
        char *comment = strstr(line,"//");
        if (comment) *comment = 0;
        char *s = line;
        if (row==1 && !strncmp(s,"\xef\xbb\xbf",3)) s+=3;
        char *dst = line;
        for (; *s; ++s) {
            if (!isspace((unsigned char)*s)) *dst++ = *s;
            else if (dst>line && isalnum((unsigned char)dst[-1]) &&
                     isalnum((unsigned char)s[1])) goto invalid;
        }
        *dst = 0;
        if (*line && !parse(c,line)) goto invalid;
    }
    bool ok = !ferror(fp);
    fclose(fp);
    if (!ok || !c->seconds || c->count<3) {
        fprintf(stderr,"%s: okuma hatası, eksik süre veya üçten az iş parçacığı\n",path);
        return false;
    }
    bool prod=false, cons=false;
    for (size_t i=0;i<c->count;++i) {
        Worker *w = &c->workers[i];
        if (!w->ms || (w->input==NONE && w->output==NONE) ||
            (w->input!=NONE && !c->capacity[w->input]) ||
            (w->output!=NONE && !c->capacity[w->output])) {
            fprintf(stderr,"%s: %s için süre, bağlantı veya tampon eksik\n",path,w->id);
            return false;
        }
        if (w->input==NONE) prod=true;
        else cons=true;
    }
    if (!prod || !cons) fprintf(stderr,"%s: üretici ve tüketici gerekli\n",path);
    return prod && cons;
invalid:
    fprintf(stderr,"%s:%u: geçersiz veya tekrarlanan tanım\n",path,row);
    fclose(fp);
    return false;
}

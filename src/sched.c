#include "sched.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DAY 86400.0
#define LEARN_AGAIN 60.0    /* 1 minute  */
#define LEARN_GOOD  600.0   /* 10 minutes */

static char *xstrdup(const char *s) { char *r = malloc(strlen(s) + 1); strcpy(r, s); return r; }

void sched_init(Sched *s, const Deck *d, const char *progress_path) {
    s->n = d->n_cards;
    s->st = calloc(s->n, sizeof(CardState));
    s->path = xstrdup(progress_path);
    for (int i = 0; i < s->n; i++) {
        s->st[i].id = d->cards[i].id;
        s->st[i].ease = 2.5;
        s->st[i].interval = 0.0;
        s->st[i].due = 0;          /* new cards are due immediately */
        s->st[i].reps = 0;
        s->st[i].lapses = 0;
        s->st[i].seen = 0;
    }

    FILE *f = fopen(progress_path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        long long id, due; double ease, ivl; int reps, lapses, seen;
        if (sscanf(line, "%lld %lf %lf %lld %d %d %d",
                   &id, &ease, &ivl, &due, &reps, &lapses, &seen) == 7) {
            for (int i = 0; i < s->n; i++)
                if (s->st[i].id == id) {
                    s->st[i].ease = ease; s->st[i].interval = ivl;
                    s->st[i].due = due; s->st[i].reps = reps;
                    s->st[i].lapses = lapses; s->st[i].seen = seen;
                    break;
                }
        }
    }
    fclose(f);
}

/* Compute the next interval (days) and due offset (seconds) for a grade,
 * without mutating state. Returns due delay in seconds; writes interval. */
static double project(const CardState *c, int grade, double *new_ivl,
                      double *new_ease) {
    double ease = c->ease, ivl = c->interval;
    double delay;
    switch (grade) {
        case GRADE_AGAIN:
            ease -= 0.20; if (ease < 1.3) ease = 1.3;
            ivl = 0.0;
            delay = LEARN_AGAIN;
            break;
        case GRADE_HARD:
            ease -= 0.15; if (ease < 1.3) ease = 1.3;
            ivl = (ivl < 1.0) ? 1.0 : ivl * 1.2;
            delay = ivl * DAY;
            break;
        case GRADE_GOOD:
            if (ivl < 1.0) {
                if (c->seen) { ivl = 1.0; delay = ivl * DAY; }
                else         { ivl = 0.0; delay = LEARN_GOOD; }
            } else {
                ivl = ivl * ease;
                delay = ivl * DAY;
            }
            break;
        case GRADE_EASY:
        default:
            ease += 0.15;
            ivl = (ivl < 1.0) ? 4.0 : ivl * ease * 1.3;
            delay = ivl * DAY;
            break;
    }
    if (new_ivl) *new_ivl = ivl;
    if (new_ease) *new_ease = ease;
    return delay;
}

void sched_grade(Sched *s, int idx, int grade, long long now) {
    if (idx < 0 || idx >= s->n) return;
    CardState *c = &s->st[idx];
    double ivl, ease;
    double delay = project(c, grade, &ivl, &ease);
    c->ease = ease;
    c->interval = ivl;
    c->due = now + (long long)(delay + 0.5);
    c->reps++;
    if (grade == GRADE_AGAIN && c->seen) c->lapses++;
    c->seen = 1;
}

int sched_is_due(const Sched *s, int idx, long long now) {
    if (idx < 0 || idx >= s->n) return 0;
    const CardState *c = &s->st[idx];
    if (!c->seen) return 1;            /* new card */
    return c->due <= now;
}

int sched_next(const Sched *s, const Deck *d, long long now, int after) {
    (void)d;
    /* Prefer due learning/review cards (earliest due first), then new cards. */
    int best = -1; long long best_due = 0;
    for (int k = 0; k < s->n; k++) {
        int i = (after + 1 + k) % s->n;
        const CardState *c = &s->st[i];
        if (c->seen && c->due <= now) {
            if (best < 0 || c->due < best_due) { best = i; best_due = c->due; }
        }
    }
    if (best >= 0) return best;
    /* no due review cards: serve the next new card in order */
    for (int k = 0; k < s->n; k++) {
        int i = (after + 1 + k) % s->n;
        if (!s->st[i].seen) return i;
    }
    return -1;
}

void sched_counts(const Sched *s, long long now, int *due, int *newc, int *learning) {
    int d = 0, nw = 0, ln = 0;
    for (int i = 0; i < s->n; i++) {
        const CardState *c = &s->st[i];
        if (!c->seen) { nw++; }
        else if (c->due <= now) {
            if (c->interval < 1.0) ln++; else d++;
        }
    }
    if (due) *due = d;
    if (newc) *newc = nw;
    if (learning) *learning = ln;
}

void sched_preview(const Sched *s, int idx, int grade, long long now,
                   char *buf, int len) {
    (void)now;
    if (idx < 0 || idx >= s->n) { snprintf(buf, len, "?"); return; }
    double ivl;
    double delay = project(&s->st[idx], grade, &ivl, NULL);
    if (delay < 3600.0)        snprintf(buf, len, "%dm", (int)(delay / 60.0 + 0.5));
    else if (delay < DAY)      snprintf(buf, len, "%dh", (int)(delay / 3600.0 + 0.5));
    else if (delay < 30 * DAY) snprintf(buf, len, "%dd", (int)(delay / DAY + 0.5));
    else if (delay < 365 * DAY)snprintf(buf, len, "%.1fmo", delay / (30 * DAY));
    else                       snprintf(buf, len, "%.1fy", delay / (365 * DAY));
}

int sched_save(const Sched *s) {
    FILE *f = fopen(s->path, "w");
    if (!f) return -1;
    for (int i = 0; i < s->n; i++) {
        const CardState *c = &s->st[i];
        fprintf(f, "%lld %.4f %.4f %lld %d %d %d\n",
                c->id, c->ease, c->interval, c->due, c->reps, c->lapses, c->seen);
    }
    fclose(f);
    return 0;
}

void sched_free(Sched *s) {
    free(s->st);
    free(s->path);
    s->st = NULL; s->path = NULL; s->n = 0;
}

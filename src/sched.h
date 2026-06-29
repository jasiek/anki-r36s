#ifndef SCHED_H
#define SCHED_H

#include "apkg.h"

/* Grades, matching Anki's four answer buttons. */
enum { GRADE_AGAIN = 1, GRADE_HARD = 2, GRADE_GOOD = 3, GRADE_EASY = 4 };

typedef struct {
    long long id;       /* card id this state belongs to */
    double ease;        /* ease factor (SM-2), default 2.5 */
    double interval;    /* current interval in days (<1 == learning) */
    long long due;      /* unix time the card is next due */
    int reps;
    int lapses;
    int seen;           /* 0 == brand new (never graded) */
} CardState;

typedef struct {
    CardState *st;      /* parallel to Deck.cards */
    int n;
    char *path;         /* progress file path */
} Sched;

/* Initialise scheduler state for a deck and load any saved progress. */
void sched_init(Sched *s, const Deck *d, const char *progress_path);

/* Apply a grade to the card at deck index `idx` at unix time `now`. */
void sched_grade(Sched *s, int idx, int grade, long long now);

/* Is the card at `idx` due (or new) at time `now`? */
int  sched_is_due(const Sched *s, int idx, long long now);

/* Pick the next card index to study, or -1 if none due. `after` lets the
 * caller bias selection to start scanning after the current card. */
int  sched_next(const Sched *s, const Deck *d, long long now, int after);

/* Counts for the status bar. */
void sched_counts(const Sched *s, long long now, int *due, int *newc, int *learning);

/* Human-readable interval preview for a prospective grade (e.g. "10m", "1d"). */
void sched_preview(const Sched *s, int idx, int grade, long long now,
                   char *buf, int len);

int  sched_save(const Sched *s);
void sched_free(Sched *s);

#endif /* SCHED_H */

/* Standalone sanity test for the apkg loader + scheduler + persistence.
 * Build:  make test   (see Makefile target). Exits non-zero on failure. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/apkg.h"
#include "../src/sched.h"
#include "../src/ankiweb.h"
#include <stdlib.h>

#define CHECK(cond, msg) do { if (!(cond)) { \
    fprintf(stderr, "FAIL: %s\n", msg); fails++; } else { \
    printf("ok: %s\n", msg); } } while (0)

int main(void) {
    int fails = 0;
    Deck d; char err[256] = {0};
    if (deck_load_apkg("Japanese_Hiragana.apkg", "/tmp/anki-test", &d, err, sizeof err)) {
        fprintf(stderr, "load failed: %s\n", err); return 2;
    }
    CHECK(d.n_cards == 104, "loaded 104 cards");
    CHECK(strcmp(d.cards[0].front, "\xe3\x81\x82") == 0, "card 0 front is あ");
    CHECK(d.cards[0].snd_a && strcmp(d.cards[0].snd_a, "1_a.mp3") == 0, "card 0 audio is 1_a.mp3");

    const char *prog = "/tmp/anki-test/progress.txt";
    remove(prog);
    Sched s; sched_init(&s, &d, prog);

    long long now = 1000000;
    int due, nw, ln;
    sched_counts(&s, now, &due, &nw, &ln);
    CHECK(nw == 104 && due == 0 && ln == 0, "all cards start new");

    /* first card is new -> Good should schedule ~10 min (learning) */
    char iv[16];
    sched_preview(&s, 0, GRADE_GOOD, now, iv, sizeof iv);
    CHECK(strcmp(iv, "10m") == 0, "new card Good preview = 10m");
    sched_preview(&s, 0, GRADE_EASY, now, iv, sizeof iv);
    CHECK(strcmp(iv, "4d") == 0, "new card Easy preview = 4d");

    /* grade a few */
    sched_grade(&s, 0, GRADE_GOOD, now);   /* learning, due +10m */
    sched_grade(&s, 1, GRADE_EASY, now);   /* graduates, due +4d */
    sched_grade(&s, 2, GRADE_AGAIN, now);  /* learning, due +1m  */
    CHECK(s.st[0].seen && s.st[1].seen && s.st[2].seen, "graded cards marked seen");
    CHECK(s.st[1].interval >= 4.0, "Easy card interval >= 4 days");
    CHECK(s.st[0].due == now + 600, "Good (new) due in 10 min");
    CHECK(s.st[2].due == now + 60, "Again due in 1 min");

    sched_counts(&s, now, &due, &nw, &ln);
    CHECK(nw == 101, "three cards left new pool");

    /* next-card selection skips not-yet-due learning cards, serves new ones */
    int nxt = sched_next(&s, &d, now, 2);
    CHECK(nxt == 3, "next after #2 is the next new card (#3)");

    /* persist + reload */
    sched_save(&s);
    Sched s2; sched_init(&s2, &d, prog);
    CHECK(s2.st[1].interval == s.st[1].interval, "interval survives reload");
    CHECK(s2.st[2].due == s.st[2].due, "due time survives reload");
    CHECK(s2.st[0].seen == 1, "seen flag survives reload");

    sched_free(&s); sched_free(&s2); deck_free(&d);

    /* AnkiWeb search protobuf parsing (offline fixture, no network) */
    setenv("ANKI_SEARCH_FILE", "tests/fixtures/search.pb", 1);
    AwResults aw; char awerr[256] = {0};
    int rc = ankiweb_search("hiragana", 50, &aw, awerr, sizeof awerr);
    CHECK(rc == 0, "ankiweb_search parses fixture");
    CHECK(aw.n == 3, "fixture has 3 decks");
    CHECK(aw.items[0].id == 2183294427LL, "deck 0 id parsed");
    CHECK(strcmp(aw.items[0].title, "Japanese Basic Hiragana") == 0, "deck 0 title parsed");
    CHECK(aw.items[0].notes == 418, "deck 0 note count parsed");
    CHECK(aw.items[2].id == 722065315LL, "deck 2 id parsed");
    awresults_free(&aw);

    printf("\n%s (%d failures)\n", fails ? "TESTS FAILED" : "ALL TESTS PASSED", fails);
    return fails ? 1 : 0;
}

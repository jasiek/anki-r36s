#ifndef APKG_H
#define APKG_H

/*
 * apkg.h - Load an Anki .apkg package into an in-memory deck of renderable
 * cards. Supports the legacy package format (collection.anki2 / .anki21 with a
 * JSON media map), which covers the vast majority of shared decks.
 */

typedef struct {
    long long id;     /* card id (cards.id)                     */
    long long nid;    /* note id (notes.id)                     */
    int       ord;    /* template ordinal within the note type  */
    char     *deck;   /* deck name (borrowed, do not free)      */
    char     *front;  /* rendered question, plain UTF-8 text    */
    char     *back;   /* rendered answer, plain UTF-8 text      */
    char     *snd_q;  /* media filename for the question (or NULL) */
    char     *snd_a;  /* media filename for the answer   (or NULL) */
} Card;

typedef struct {
    char *name;        /* package display name                  */
    char *media_dir;   /* absolute path to extracted media dir  */
    Card *cards;
    int   n_cards;
    /* internal: deck-name strings referenced by Card.deck */
    char **deck_names;
    int    n_deck_names;
} Deck;

/*
 * Load an .apkg from `path`. `workdir` is a writable scratch directory where
 * the collection database and media files are extracted. Returns 0 on success.
 * On failure returns non-zero and writes a message to `errbuf` (if non-NULL).
 */
int  deck_load_apkg(const char *path, const char *workdir, Deck *out,
                    char *errbuf, int errlen);
void deck_free(Deck *d);

#endif /* APKG_H */

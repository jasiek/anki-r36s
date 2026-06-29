#include "apkg.h"
#include "template.h"
#include "../third_party/miniz.h"
#include "../third_party/cJSON.h"
#include "../third_party/sqlite3.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void fail(char *errbuf, int errlen, const char *msg) {
    if (errbuf && errlen > 0) { snprintf(errbuf, errlen, "%s", msg); }
}

static int write_blob(const char *path, const void *data, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t w = fwrite(data, 1, n, f);
    fclose(f);
    return (w == n) ? 0 : -1;
}

static const char *basename_of(const char *p) {
    const char *b = strrchr(p, '/');
    return b ? b + 1 : p;
}

/* ---- media extraction ---------------------------------------------------- */
/* The "media" zip entry is a JSON object mapping "<index>" -> "<filename>".
 * Each numeric zip entry holds that file's bytes. Extract them all. */
static void extract_media(mz_zip_archive *zip, const char *media_dir) {
    size_t jn = 0;
    char *json = mz_zip_reader_extract_file_to_heap(zip, "media", &jn, 0);
    if (!json) return;
    cJSON *root = cJSON_ParseWithLength(json, jn);
    mz_free(json);
    if (!root) return;

    for (cJSON *e = root->child; e; e = e->next) {
        const char *idx = e->string;            /* zip entry name */
        const char *name = cJSON_GetStringValue(e);
        if (!idx || !name) continue;
        size_t dn = 0;
        void *data = mz_zip_reader_extract_file_to_heap(zip, idx, &dn, 0);
        if (!data) continue;
        char out[2048];
        snprintf(out, sizeof(out), "%s/%s", media_dir, basename_of(name));
        write_blob(out, data, dn);
        mz_free(data);
    }
    cJSON_Delete(root);
}

/* ---- card building ------------------------------------------------------- */
static char *xstrdup(const char *s) {
    char *r = malloc(strlen(s) + 1);
    strcpy(r, s);
    return r;
}

/* Split note.flds (separated by 0x1f) into a freshly-allocated array. */
static char **split_fields(const char *flds, int *count_out) {
    int n = 1;
    for (const char *p = flds; *p; p++) if (*p == 0x1f) n++;
    char **out = calloc(n, sizeof(char *));
    int i = 0;
    const char *start = flds;
    for (const char *p = flds;; p++) {
        if (*p == 0x1f || *p == 0) {
            int len = (int)(p - start);
            out[i] = malloc(len + 1);
            memcpy(out[i], start, len);
            out[i][len] = 0;
            i++;
            start = p + 1;
            if (*p == 0) break;
        }
    }
    *count_out = n;
    return out;
}

int deck_load_apkg(const char *path, const char *workdir, Deck *out,
                   char *errbuf, int errlen) {
    memset(out, 0, sizeof(*out));

    /* prepare working/media dirs */
    char media_dir[2048];
    snprintf(media_dir, sizeof(media_dir), "%s/media", workdir);
    mkdir(workdir, 0755);
    mkdir(media_dir, 0755);
    out->media_dir = xstrdup(media_dir);

    /* deck display name from package filename */
    {
        const char *b = basename_of(path);
        char nm[512];
        snprintf(nm, sizeof(nm), "%s", b);
        char *dot = strrchr(nm, '.');
        if (dot) *dot = 0;
        out->name = xstrdup(nm);
    }

    /* open zip */
    mz_zip_archive zip;
    memset(&zip, 0, sizeof(zip));
    if (!mz_zip_reader_init_file(&zip, path, 0)) {
        fail(errbuf, errlen, "cannot open .apkg (not a zip archive)");
        return 1;
    }

    /* extract collection database */
    const char *db_names[] = { "collection.anki21", "collection.anki2" };
    size_t dbn = 0; void *dbdata = NULL;
    for (int i = 0; i < 2 && !dbdata; i++)
        dbdata = mz_zip_reader_extract_file_to_heap(&zip, db_names[i], &dbn, 0);
    if (!dbdata) {
        mz_zip_reader_end(&zip);
        fail(errbuf, errlen, "no collection database inside package "
                             "(unsupported newer .apkg format?)");
        return 1;
    }
    char db_path[2048];
    snprintf(db_path, sizeof(db_path), "%s/collection.db", workdir);
    int wr = write_blob(db_path, dbdata, dbn);
    mz_free(dbdata);
    if (wr != 0) {
        mz_zip_reader_end(&zip);
        fail(errbuf, errlen, "cannot write collection database to workdir");
        return 1;
    }

    extract_media(&zip, media_dir);
    mz_zip_reader_end(&zip);

    /* open sqlite */
    sqlite3 *db = NULL;
    if (sqlite3_open(db_path, &db) != SQLITE_OK) {
        fail(errbuf, errlen, "cannot open collection database");
        if (db) sqlite3_close(db);
        return 1;
    }

    /* read models + decks JSON from the col row */
    cJSON *models = NULL, *decks = NULL;
    {
        sqlite3_stmt *st = NULL;
        if (sqlite3_prepare_v2(db, "SELECT models, decks FROM col LIMIT 1",
                               -1, &st, NULL) == SQLITE_OK &&
            sqlite3_step(st) == SQLITE_ROW) {
            models = cJSON_Parse((const char *)sqlite3_column_text(st, 0));
            decks  = cJSON_Parse((const char *)sqlite3_column_text(st, 1));
        }
        sqlite3_finalize(st);
    }
    if (!models) {
        fail(errbuf, errlen, "could not parse note types from collection");
        if (decks) cJSON_Delete(decks);
        sqlite3_close(db);
        return 1;
    }

    /* count cards for allocation */
    int total = 0;
    {
        sqlite3_stmt *st = NULL;
        if (sqlite3_prepare_v2(db, "SELECT count(*) FROM cards", -1, &st, NULL)
                == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW)
            total = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    out->cards = calloc(total > 0 ? total : 1, sizeof(Card));

    /* deck-name string pool (one per distinct did encountered) */
    out->deck_names = calloc(total > 0 ? total : 1, sizeof(char *));

    const char *q =
        "SELECT c.id, c.nid, c.did, c.ord, n.mid, n.flds "
        "FROM cards c JOIN notes n ON c.nid = n.id "
        "ORDER BY c.id";
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db, q, -1, &st, NULL) != SQLITE_OK) {
        fail(errbuf, errlen, "failed to query cards");
        cJSON_Delete(models);
        if (decks) cJSON_Delete(decks);
        sqlite3_close(db);
        return 1;
    }

    int n = 0;
    while (sqlite3_step(st) == SQLITE_ROW && n < total) {
        long long cid = sqlite3_column_int64(st, 0);
        long long nid = sqlite3_column_int64(st, 1);
        long long did = sqlite3_column_int64(st, 2);
        int ord       = sqlite3_column_int(st, 3);
        long long mid = sqlite3_column_int64(st, 4);
        const char *flds = (const char *)sqlite3_column_text(st, 5);
        if (!flds) continue;

        char midkey[32]; snprintf(midkey, sizeof(midkey), "%lld", mid);
        cJSON *model = cJSON_GetObjectItem(models, midkey);
        if (!model) continue;
        cJSON *jflds = cJSON_GetObjectItem(model, "flds");
        cJSON *tmpls = cJSON_GetObjectItem(model, "tmpls");
        if (!jflds || !tmpls) continue;

        /* template for this card's ord */
        cJSON *tmpl = cJSON_GetArrayItem(tmpls, ord);
        if (!tmpl) tmpl = cJSON_GetArrayItem(tmpls, 0);
        const char *qfmt = cJSON_GetStringValue(cJSON_GetObjectItem(tmpl, "qfmt"));
        const char *afmt = cJSON_GetStringValue(cJSON_GetObjectItem(tmpl, "afmt"));
        if (!qfmt) qfmt = "";
        if (!afmt) afmt = "";

        /* build field set */
        int nfld = cJSON_GetArraySize(jflds);
        int nval = 0;
        char **vals = split_fields(flds, &nval);
        FieldSet fs;
        fs.n = nfld < nval ? nfld : nval;
        fs.names = calloc(fs.n, sizeof(char *));
        fs.values = calloc(fs.n, sizeof(char *));
        for (int i = 0; i < fs.n; i++) {
            cJSON *fd = cJSON_GetArrayItem(jflds, i);
            fs.names[i] = (char *)cJSON_GetStringValue(cJSON_GetObjectItem(fd, "name"));
            fs.values[i] = vals[i];
        }

        Card *card = &out->cards[n];
        card->id = cid; card->nid = nid; card->ord = ord;
        card->front = template_render(qfmt, &fs, 0, NULL, &card->snd_q);
        char *frontside = template_render(qfmt, &fs, 1, NULL, NULL);
        card->back  = template_render(afmt, &fs, 1, frontside, &card->snd_a);
        free(frontside);

        /* deck name */
        char didkey[32]; snprintf(didkey, sizeof(didkey), "%lld", did);
        cJSON *dk = decks ? cJSON_GetObjectItem(decks, didkey) : NULL;
        const char *dname = dk ? cJSON_GetStringValue(cJSON_GetObjectItem(dk, "name")) : NULL;
        if (!dname) dname = "Default";
        /* intern the deck name */
        char *interned = NULL;
        for (int i = 0; i < out->n_deck_names; i++)
            if (strcmp(out->deck_names[i], dname) == 0) { interned = out->deck_names[i]; break; }
        if (!interned) {
            interned = xstrdup(dname);
            out->deck_names[out->n_deck_names++] = interned;
        }
        card->deck = interned;

        free(fs.names);
        free(fs.values);
        for (int i = 0; i < nval; i++) free(vals[i]);
        free(vals);
        n++;
    }
    sqlite3_finalize(st);
    out->n_cards = n;

    cJSON_Delete(models);
    if (decks) cJSON_Delete(decks);
    sqlite3_close(db);

    if (n == 0) {
        fail(errbuf, errlen, "package contains no cards");
        return 1;
    }
    return 0;
}

void deck_free(Deck *d) {
    if (!d) return;
    for (int i = 0; i < d->n_cards; i++) {
        free(d->cards[i].front);
        free(d->cards[i].back);
        free(d->cards[i].snd_q);
        free(d->cards[i].snd_a);
    }
    free(d->cards);
    for (int i = 0; i < d->n_deck_names; i++) free(d->deck_names[i]);
    free(d->deck_names);
    free(d->name);
    free(d->media_dir);
    memset(d, 0, sizeof(*d));
}

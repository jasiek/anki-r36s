/*
 * anki-r36s - a minimal Anki flashcard reviewer built on SDL3.
 *
 * Renders cards from a standard .apkg package, plays card audio, schedules
 * reviews with an SM-2 style algorithm, and is driven entirely by a gamepad
 * (or keyboard) so it runs on handhelds like the R36S under PortMaster.
 */
#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <SDL3_mixer/SDL_mixer.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <dirent.h>

#include "apkg.h"
#include "sched.h"
#include "net.h"
#include "ankiweb.h"

/* ---- configuration ------------------------------------------------------- */
static int SCREEN_W = 640;
static int SCREEN_H = 480;
#define FONT_DEFAULT "fonts/SawarabiGothic-Regular.ttf"

/* palette */
static const SDL_Color C_BG     = {  30,  30,  46, 255 };
static const SDL_Color C_BAR    = {  24,  24,  37, 255 };
static const SDL_Color C_TEXT   = { 220, 220, 230, 255 };
static const SDL_Color C_DIM    = { 140, 140, 160, 255 };
static const SDL_Color C_KANA   = { 229, 103,  39, 255 };
static const SDL_Color C_AGAIN  = { 210,  70,  70, 255 };
static const SDL_Color C_HARD   = { 200, 150,  50, 255 };
static const SDL_Color C_GOOD   = {  80, 170,  90, 255 };
static const SDL_Color C_EASY   = {  70, 130, 200, 255 };

typedef struct {
    SDL_Renderer *ren;
    TTF_Font *f_small;   /* status / hints   */
    TTF_Font *f_med;     /* button labels    */
    TTF_Font *f_big;     /* answer text      */
    TTF_Font *f_kana;    /* large prompt char */
    MIX_Mixer *mixer;    /* NULL when audio is unavailable (doubles as flag) */
    MIX_Audio *audio;    /* currently-loaded clip, freed before the next one  */
} App;

/* ---- text helpers -------------------------------------------------------- */
static void draw_text(App *a, TTF_Font *font, const char *text, SDL_Color col,
                      int x, int y) {
    if (!text || !*text) return;
    SDL_Surface *s = TTF_RenderText_Blended(font, text, 0, col);
    if (!s) return;
    SDL_Texture *t = SDL_CreateTextureFromSurface(a->ren, s);
    SDL_FRect r = { x, y, s->w, s->h };
    SDL_RenderTexture(a->ren, t, NULL, &r);
    SDL_DestroyTexture(t);
    SDL_DestroySurface(s);
}

static void draw_text_centered(App *a, TTF_Font *font, const char *text,
                               SDL_Color col, int cx, int y) {
    if (!text || !*text) return;
    int w = 0, h = 0;
    TTF_GetStringSize(font, text, 0, &w, &h);
    draw_text(a, font, text, col, cx - w / 2, y);
}

/* Wrapped, centred multi-line text. Returns total height drawn. */
static int draw_wrapped_centered(App *a, TTF_Font *font, const char *text,
                                 SDL_Color col, int cx, int y, int wrap_w) {
    if (!text || !*text) return 0;
    SDL_Surface *s = TTF_RenderText_Blended_Wrapped(font, text, 0, col, wrap_w);
    if (!s) return 0;
    SDL_Texture *t = SDL_CreateTextureFromSurface(a->ren, s);
    SDL_FRect r = { cx - s->w / 2, y, s->w, s->h };
    SDL_RenderTexture(a->ren, t, NULL, &r);
    int h = s->h;
    SDL_DestroyTexture(t);
    SDL_DestroySurface(s);
    return h;
}

static void fill_rect(App *a, int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(a->ren, c.r, c.g, c.b, c.a);
    SDL_FRect r = { x, y, w, h };
    SDL_RenderFillRect(a->ren, &r);
}

static SDL_Color lighten(SDL_Color c, int d) {
    int r = c.r + d, g = c.g + d, b = c.b + d;
    SDL_Color o = { r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b, 255 };
    return o;
}

/* Geometry of the four grade buttons. Shared by drawing and mouse hit-testing
 * so a click always lands on exactly what's drawn. */
static void button_rects(SDL_Rect r[4]) {
    int margin = 12, gap = 8;
    int bw = (SCREEN_W - 2 * margin - 3 * gap) / 4;
    int bh = 62;
    int by = SCREEN_H - bh - 12;
    for (int i = 0; i < 4; i++) {
        r[i].x = margin + i * (bw + gap);
        r[i].y = by; r[i].w = bw; r[i].h = bh;
    }
}

/* Which button (0-3) contains point (mx,my), or -1. */
static int button_at(int mx, int my) {
    SDL_Rect r[4];
    button_rects(r);
    for (int i = 0; i < 4; i++)
        if (mx >= r[i].x && mx < r[i].x + r[i].w &&
            my >= r[i].y && my < r[i].y + r[i].h)
            return i;
    return -1;
}

/* count UTF-8 codepoints (to choose a font size for the prompt) */
static int utf8_len(const char *s) {
    int n = 0;
    for (; *s; s++) if ((*s & 0xC0) != 0x80) n++;
    return n;
}

/* ---- audio --------------------------------------------------------------- */
static void play_sound(App *a, const Deck *d, const char *file) {
    if (!a->mixer || !file || !*file) return;
    char path[2400];
    snprintf(path, sizeof(path), "%s/%s", d->media_dir, file);
    if (a->audio) { MIX_DestroyAudio(a->audio); a->audio = NULL; }
    a->audio = MIX_LoadAudio(a->mixer, path, false);
    if (a->audio) MIX_PlayAudio(a->mixer, a->audio);
}

/* ---- UI screens ---------------------------------------------------------- */
static void draw_status_bar(App *a, const Deck *d, Sched *s, long long now,
                            int idx) {
    fill_rect(a, 0, 0, SCREEN_W, 30, C_BAR);
    draw_text(a, a->f_small, d->name, C_TEXT, 10, 6);
    int due, nw, ln;
    sched_counts(s, now, &due, &nw, &ln);
    char buf[128];
    snprintf(buf, sizeof(buf), "new %d  learn %d  due %d   #%d/%d",
             nw, ln, due, idx + 1, d->n_cards);
    int w = 0, h = 0;
    TTF_GetStringSize(a->f_small, buf, 0, &w, &h);
    draw_text(a, a->f_small, buf, C_DIM, SCREEN_W - w - 10, 6);
}

/* Draw the prompt text with its top edge at `top_y`. Short text (kana) uses
 * the large font; longer text wraps in the medium-large font. */
static void draw_prompt(App *a, const char *text, int top_y) {
    int cx = SCREEN_W / 2;
    int n = utf8_len(text);
    if (n <= 3)
        draw_text_centered(a, a->f_kana, text, C_KANA, cx, top_y);
    else
        draw_wrapped_centered(a, a->f_big, text, C_KANA, cx, top_y, SCREEN_W - 60);
}

typedef struct { const char *label; SDL_Color col; int grade;
                 const char *key; const char *pad; } Btn;

static const Btn BTNS[4] = {
    { "Again", C_AGAIN, GRADE_AGAIN, "1", "B" },
    { "Hard",  C_HARD,  GRADE_HARD,  "2", "X" },
    { "Good",  C_GOOD,  GRADE_GOOD,  "3", "A" },
    { "Easy",  C_EASY,  GRADE_EASY,  "4", "Y" },
};

static void draw_answer_buttons(App *a, Sched *s, int idx, long long now,
                                int hovered) {
    SDL_Rect r[4];
    button_rects(r);
    SDL_Color corner = { 255, 255, 255, 110 };
    for (int i = 0; i < 4; i++) {
        SDL_Color col = (i == hovered) ? lighten(BTNS[i].col, 45) : BTNS[i].col;
        fill_rect(a, r[i].x, r[i].y, r[i].w, r[i].h, col);
        if (i == hovered) {   /* highlight border on hover */
            SDL_SetRenderDrawColor(a->ren, 255, 255, 255, 255);
            SDL_FRect fr = { r[i].x, r[i].y, r[i].w, r[i].h };
            SDL_RenderRect(a->ren, &fr);
        }
        int cx = r[i].x + r[i].w / 2;
        char iv[16];
        sched_preview(s, idx, BTNS[i].grade, now, iv, sizeof(iv));
        draw_text_centered(a, a->f_med, BTNS[i].label, C_TEXT, cx, r[i].y + 6);
        draw_text_centered(a, a->f_small, iv, C_TEXT, cx, r[i].y + 36);
        /* unobtrusive hints in the corners: keyboard key + gamepad button */
        draw_text(a, a->f_small, BTNS[i].key, corner, r[i].x + 5, r[i].y + 3);
        int pw = 0, ph = 0;
        TTF_GetStringSize(a->f_small, BTNS[i].pad, 0, &pw, &ph);
        draw_text(a, a->f_small, BTNS[i].pad, corner,
                  r[i].x + r[i].w - pw - 5, r[i].y + 3);
    }
}

static void draw_front(App *a, const Deck *d, Sched *s, int idx, long long now) {
    SDL_SetRenderDrawColor(a->ren, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(a->ren);
    draw_status_bar(a, d, s, now, idx);
    draw_prompt(a, d->cards[idx].front, SCREEN_H / 2 - 120);
    draw_text_centered(a, a->f_small,
                       "A / click: show answer    B: decks    Start: quit",
                       C_DIM, SCREEN_W / 2, SCREEN_H - 30);
}

static void draw_back(App *a, const Deck *d, Sched *s, int idx, long long now,
                      int hovered) {
    SDL_SetRenderDrawColor(a->ren, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(a->ren);
    draw_status_bar(a, d, s, now, idx);
    /* prompt sits near the top so the answer has room below the divider */
    draw_prompt(a, d->cards[idx].front, 42);

    /* divider */
    int div_y = 210;
    fill_rect(a, 60, div_y, SCREEN_W - 120, 2, C_DIM);

    /* answer body: the part of the back that differs from the front */
    const char *back = d->cards[idx].back;
    const char *front = d->cards[idx].front;
    const char *body = back;
    size_t fl = strlen(front);
    if (strncmp(back, front, fl) == 0) {        /* skip duplicated front */
        body = back + fl;
        while (*body == '\n' || *body == ' ') body++;
    }
    if (*body)
        draw_wrapped_centered(a, a->f_big, body, C_TEXT, SCREEN_W / 2,
                              div_y + 24, SCREEN_W - 60);

    /* replay hint sits on its own centred line above the buttons */
    SDL_Rect r[4];
    button_rects(r);
    if (d->cards[idx].snd_a)
        draw_text_centered(a, a->f_small, "R / L+R: replay audio", C_DIM,
                           SCREEN_W / 2, r[0].y - 24);

    draw_answer_buttons(a, s, idx, now, hovered);
}

static void draw_done(App *a, const Deck *d, Sched *s, long long now) {
    SDL_SetRenderDrawColor(a->ren, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(a->ren);
    draw_status_bar(a, d, s, now, d->n_cards - 1);
    draw_text_centered(a, a->f_big, "All caught up!", C_GOOD,
                       SCREEN_W / 2, SCREEN_H / 2 - 60);
    draw_text_centered(a, a->f_med, "No cards due right now.", C_TEXT,
                       SCREEN_W / 2, SCREEN_H / 2);
    draw_text_centered(a, a->f_small, "A / B: back to decks      Start: quit",
                       C_DIM, SCREEN_W / 2, SCREEN_H / 2 + 50);
}

/* Save the current renderer contents to a BMP (works without OS screen
 * capture permission, since it reads our own framebuffer). */
static void save_shot(App *a, const char *path) {
    SDL_Surface *s = SDL_RenderReadPixels(a->ren, NULL);
    if (!s) return;
    SDL_SaveBMP(s, path);
    SDL_DestroySurface(s);
}

/* Print every card as plain text and return; verifies the data pipeline. */
static int dump_deck(const Deck *d) {
    printf("Deck: %s   (%d cards)\n", d->name, d->n_cards);
    for (int i = 0; i < d->n_cards; i++) {
        const Card *c = &d->cards[i];
        printf("\n#%d [%s]\n  front: %s\n  back : %s\n", i + 1, c->deck,
               c->front, c->back);
        if (c->snd_q) printf("  snd_q: %s\n", c->snd_q);
        if (c->snd_a) printf("  snd_a: %s\n", c->snd_a);
    }
    return 0;
}

/* ---- font loading -------------------------------------------------------- */
static TTF_Font *load_font(const char *path, int size) {
    TTF_Font *f = TTF_OpenFont(path, size);
    if (!f) fprintf(stderr, "TTF_OpenFont(%s, %d): %s\n", path, size, SDL_GetError());
    return f;
}

/* ---- deck discovery ------------------------------------------------------ */
typedef struct { char *path; char *title; } DeckEntry;
typedef struct { DeckEntry *items; int n; } DeckList;

static int has_apkg_ext(const char *name) {
    size_t l = strlen(name);
    return l > 5 && strcasecmp(name + l - 5, ".apkg") == 0;
}

/* Turn "Japanese_Hiragana.apkg" into a display title "Japanese Hiragana". */
static char *prettify(const char *filename) {
    const char *b = strrchr(filename, '/');
    b = b ? b + 1 : filename;
    char *t = malloc(strlen(b) + 1);
    strcpy(t, b);
    size_t l = strlen(t);
    if (l > 5 && strcasecmp(t + l - 5, ".apkg") == 0) t[l - 5] = 0;
    for (char *p = t; *p; p++) if (*p == '_') *p = ' ';
    return t;
}

static int cmp_entry(const void *a, const void *b) {
    return strcasecmp(((const DeckEntry *)a)->title, ((const DeckEntry *)b)->title);
}

static void decklist_scan(DeckList *out, const char *dir) {
    out->items = NULL; out->n = 0;
    DIR *d = opendir(dir);
    if (!d) return;
    int cap = 0;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (!has_apkg_ext(de->d_name)) continue;
        if (out->n == cap) { cap = cap ? cap * 2 : 8;
            out->items = realloc(out->items, cap * sizeof(DeckEntry)); }
        char path[2048];
        snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
        out->items[out->n].path = strdup(path);
        out->items[out->n].title = prettify(de->d_name);
        out->n++;
    }
    closedir(d);
    if (out->n > 1) qsort(out->items, out->n, sizeof(DeckEntry), cmp_entry);
}

static void decklist_free(DeckList *l) {
    for (int i = 0; i < l->n; i++) { free(l->items[i].path); free(l->items[i].title); }
    free(l->items);
    l->items = NULL; l->n = 0;
}

/* Per-deck progress file: <progdir>/<deck-basename>.progress */
static void progress_path_for(const char *progdir, const char *deckpath,
                              char *out, int n) {
    const char *b = strrchr(deckpath, '/');
    b = b ? b + 1 : deckpath;
    char base[512];
    snprintf(base, sizeof(base), "%s", b);
    size_t l = strlen(base);
    if (l > 5 && strcasecmp(base + l - 5, ".apkg") == 0) base[l - 5] = 0;
    snprintf(out, n, "%s/%s.progress", progdir, base);
}

/* Load the deck at list index `sel` and (re)init its scheduler. Frees any
 * previously-loaded deck first. Returns 0 on success. */
static int open_deck(const DeckList *decks, int sel, const char *workdir,
                     const char *progdir, Deck *deck, Sched *sched, int *loaded,
                     char *errbuf, int errlen) {
    if (*loaded) { sched_save(sched); sched_free(sched); deck_free(deck); *loaded = 0; }
    char pp[2048];
    progress_path_for(progdir, decks->items[sel].path, pp, sizeof pp);
    if (deck_load_apkg(decks->items[sel].path, workdir, deck, errbuf, errlen) != 0)
        return -1;
    sched_init(sched, deck, pp);
    *loaded = 1;
    fprintf(stderr, "Opened '%s': %d cards (progress %s)\n",
            deck->name, deck->n_cards, pp);
    return 0;
}

static void close_deck(Deck *deck, Sched *sched, int *loaded) {
    if (*loaded) { sched_save(sched); sched_free(sched); deck_free(deck); *loaded = 0; }
}

/* ---- deck-selection menu ------------------------------------------------- */
#define MENU_TOP 84
#define MENU_ROW 34

static int menu_visible_rows(void) {
    int v = (SCREEN_H - 30 - MENU_TOP) / MENU_ROW;
    return v < 1 ? 1 : v;
}

/* Index of the list row at screen-y `my`, or -1. */
static int menu_item_at(int my, int scroll, int n) {
    if (my < MENU_TOP) return -1;
    int row = (my - MENU_TOP) / MENU_ROW;
    if (row < 0 || row >= menu_visible_rows()) return -1;
    int idx = scroll + row;
    return (idx >= 0 && idx < n) ? idx : -1;
}

static void draw_menu(App *a, const DeckList *list, int sel, int scroll,
                      const char *errmsg) {
    SDL_SetRenderDrawColor(a->ren, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(a->ren);

    fill_rect(a, 0, 0, SCREEN_W, 30, C_BAR);
    draw_text(a, a->f_small, "Anki", C_TEXT, 10, 6);
    char cnt[64];
    snprintf(cnt, sizeof(cnt), "%d deck%s", list->n, list->n == 1 ? "" : "s");
    int w = 0, h = 0; TTF_GetStringSize(a->f_small, cnt, 0, &w, &h);
    draw_text(a, a->f_small, cnt, C_DIM, SCREEN_W - w - 10, 6);

    draw_text_centered(a, a->f_med, "Select a deck", C_TEXT, SCREEN_W / 2, 44);

    if (list->n == 0) {
        draw_text_centered(a, a->f_small, "No .apkg decks found.", C_DIM,
                           SCREEN_W / 2, SCREEN_H / 2 - 10);
        draw_text_centered(a, a->f_small, "Add deck files and relaunch.", C_DIM,
                           SCREEN_W / 2, SCREEN_H / 2 + 14);
    } else {
        int vis = menu_visible_rows();
        for (int r = 0; r < vis; r++) {
            int i = scroll + r;
            if (i >= list->n) break;
            int y = MENU_TOP + r * MENU_ROW;
            if (i == sel) {
                SDL_Color hl = { 60, 70, 100, 255 };
                fill_rect(a, 12, y, SCREEN_W - 24, MENU_ROW - 4, hl);
                fill_rect(a, 12, y, 4, MENU_ROW - 4, C_KANA);  /* accent bar */
            }
            SDL_Color tc = (i == sel) ? C_TEXT : C_DIM;
            draw_text(a, a->f_med, list->items[i].title, tc, 26, y + 1);
        }
        /* scroll indicators */
        if (scroll > 0)
            draw_text_centered(a, a->f_small, "\xe2\x96\xb2", C_DIM, SCREEN_W / 2, MENU_TOP - 18);
        if (scroll + vis < list->n)
            draw_text_centered(a, a->f_small, "\xe2\x96\xbc", C_DIM, SCREEN_W / 2,
                               MENU_TOP + vis * MENU_ROW);
    }

    if (errmsg && *errmsg)
        draw_text_centered(a, a->f_small, errmsg, C_AGAIN, SCREEN_W / 2, SCREEN_H - 52);
    draw_text_centered(a, a->f_small,
                       "Up/Down: choose    A: open    Y/S: search AnkiWeb    Start: quit",
                       C_DIM, SCREEN_W / 2, SCREEN_H - 26);
}

/* ---- on-screen keyboard + AnkiWeb search/results ------------------------- */
typedef enum { K_CHAR, K_SPACE, K_DEL, K_CLEAR, K_GO } KKind;
typedef struct { char label[8]; KKind kind; char ch; } Key;
typedef struct { SDL_Rect r; Key k; int row; } PlacedKey;

#define OSK_TOP 150
#define OSK_MAXKEYS 64

/* Build the keyboard geometry for the current screen size. Returns key count. */
static int osk_build(PlacedKey *out) {
    static const char *rows[4] = { "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm" };
    int kw = 54, kh = 44, gap = 6, n = 0;
    for (int r = 0; r < 4; r++) {
        int count = (int)strlen(rows[r]);
        int roww = count * (kw + gap) - gap;
        int startx = (SCREEN_W - roww) / 2;
        int y = OSK_TOP + r * (kh + gap);
        for (int c = 0; c < count; c++) {
            PlacedKey *p = &out[n++];
            p->r = (SDL_Rect){ startx + c * (kw + gap), y, kw, kh };
            p->k.kind = K_CHAR; p->k.ch = rows[r][c];
            p->k.label[0] = rows[r][c]; p->k.label[1] = 0;
            p->row = r;
        }
    }
    /* action row */
    struct { const char *l; KKind k; } acts[4] = {
        { "Space", K_SPACE }, { "Del", K_DEL }, { "Clear", K_CLEAR }, { "Search", K_GO } };
    int margin = 14, agap = 8;
    int aw = (SCREEN_W - 2 * margin - 3 * agap) / 4;
    int ay = OSK_TOP + 4 * (kh + gap) + 6;
    for (int c = 0; c < 4; c++) {
        PlacedKey *p = &out[n++];
        p->r = (SDL_Rect){ margin + c * (aw + agap), ay, aw, kh };
        p->k.kind = acts[c].k; p->k.ch = 0;
        snprintf(p->k.label, sizeof p->k.label, "%s", acts[c].l);
        p->row = 4;
    }
    return n;
}

static int osk_hit(const PlacedKey *keys, int n, int mx, int my) {
    for (int i = 0; i < n; i++)
        if (mx >= keys[i].r.x && mx < keys[i].r.x + keys[i].r.w &&
            my >= keys[i].r.y && my < keys[i].r.y + keys[i].r.h)
            return i;
    return -1;
}

/* Move the selection in a direction across the variable-width grid. */
static int osk_move(const PlacedKey *keys, int n, int cur, int dx, int dy) {
    if (dx) {
        int row = keys[cur].row, i = cur;
        while (1) { i += (dx > 0 ? 1 : -1);
            if (i < 0 || i >= n || keys[i].row != row) break;
            return i; }
        return cur;
    }
    /* vertical: nearest key by x-centre in the target row */
    int trow = keys[cur].row + (dy > 0 ? 1 : -1);
    if (trow < 0 || trow > 4) return cur;
    int cx = keys[cur].r.x + keys[cur].r.w / 2;
    int best = -1, bestd = 1 << 30;
    for (int i = 0; i < n; i++) if (keys[i].row == trow) {
        int kc = keys[i].r.x + keys[i].r.w / 2, d = abs(kc - cx);
        if (d < bestd) { bestd = d; best = i; }
    }
    return best >= 0 ? best : cur;
}

static void draw_search(App *a, const char *query, const PlacedKey *keys,
                        int nkeys, int sel) {
    SDL_SetRenderDrawColor(a->ren, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(a->ren);
    fill_rect(a, 0, 0, SCREEN_W, 30, C_BAR);
    draw_text(a, a->f_small, "Search AnkiWeb", C_TEXT, 10, 6);

    /* search box */
    int bx = 24, bw = SCREEN_W - 48, by = 54, bh = 44;
    SDL_Color box = { 45, 45, 66, 255 };
    fill_rect(a, bx, by, bw, bh, box);
    char shown[160];
    snprintf(shown, sizeof shown, "%s_", query && *query ? query : "");
    draw_text(a, a->f_med, (*query) ? shown : "type a search term_",
              (*query) ? C_TEXT : C_DIM, bx + 10, by + 6);

    for (int i = 0; i < nkeys; i++) {
        SDL_Color base = (keys[i].k.kind == K_GO) ? C_GOOD
                       : (keys[i].row == 4)        ? (SDL_Color){ 70, 70, 96, 255 }
                                                   : (SDL_Color){ 55, 55, 78, 255 };
        if (i == sel) base = lighten(base, 50);
        fill_rect(a, keys[i].r.x, keys[i].r.y, keys[i].r.w, keys[i].r.h, base);
        if (i == sel) { SDL_SetRenderDrawColor(a->ren, 255, 255, 255, 255);
                        SDL_FRect fr = { keys[i].r.x, keys[i].r.y, keys[i].r.w, keys[i].r.h };
                        SDL_RenderRect(a->ren, &fr); }
        draw_text_centered(a, a->f_med, keys[i].k.label, C_TEXT,
                           keys[i].r.x + keys[i].r.w / 2, keys[i].r.y + 8);
    }
    draw_text_centered(a, a->f_small,
                       "D-pad + A: type    Search: run    B: back    (or use a keyboard)",
                       C_DIM, SCREEN_W / 2, SCREEN_H - 24);
}

static void draw_results(App *a, const char *query, const AwResults *res,
                         int sel, int scroll, const char *msg, int busy) {
    SDL_SetRenderDrawColor(a->ren, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(a->ren);
    fill_rect(a, 0, 0, SCREEN_W, 30, C_BAR);
    char hdr[160];
    snprintf(hdr, sizeof hdr, "AnkiWeb: \"%s\"", query);
    draw_text(a, a->f_small, hdr, C_TEXT, 10, 6);
    char cnt[48];
    snprintf(cnt, sizeof cnt, "%d result%s%s", res->n, res->n == 1 ? "" : "s",
             res->truncated ? "+" : "");
    int w = 0, h = 0; TTF_GetStringSize(a->f_small, cnt, 0, &w, &h);
    draw_text(a, a->f_small, cnt, C_DIM, SCREEN_W - w - 10, 6);

    if (res->n == 0) {
        draw_text_centered(a, a->f_med, "No decks found.", C_DIM,
                           SCREEN_W / 2, SCREEN_H / 2 - 10);
    } else {
        int vis = menu_visible_rows();
        for (int r = 0; r < vis; r++) {
            int i = scroll + r;
            if (i >= res->n) break;
            int y = MENU_TOP + r * MENU_ROW;
            if (i == sel) {
                SDL_Color hl = { 60, 70, 100, 255 };
                fill_rect(a, 12, y, SCREEN_W - 24, MENU_ROW - 4, hl);
                fill_rect(a, 12, y, 4, MENU_ROW - 4, C_KANA);
            }
            SDL_Color tc = (i == sel) ? C_TEXT : C_DIM;
            char nn[24]; snprintf(nn, sizeof nn, "%d", res->items[i].notes);
            int nw = 0; TTF_GetStringSize(a->f_small, nn, 0, &nw, &h);
            /* clip the title so it can't run under the note-count column */
            SDL_Rect clip = { 26, y, SCREEN_W - nw - 48, MENU_ROW };
            SDL_SetRenderClipRect(a->ren, &clip);
            draw_text(a, a->f_med, res->items[i].title, tc, 26, y + 1);
            SDL_SetRenderClipRect(a->ren, NULL);
            draw_text(a, a->f_small, nn, C_DIM, SCREEN_W - nw - 16, y + 6);
        }
        if (scroll > 0)
            draw_text_centered(a, a->f_small, "\xe2\x96\xb2", C_DIM, SCREEN_W/2, MENU_TOP - 18);
        if (scroll + vis < res->n)
            draw_text_centered(a, a->f_small, "\xe2\x96\xbc", C_DIM, SCREEN_W/2,
                               MENU_TOP + vis * MENU_ROW);
    }

    if (busy)
        draw_text_centered(a, a->f_med, "Loading\xe2\x80\xa6", C_KANA,
                           SCREEN_W / 2, SCREEN_H - 54);
    else if (msg && *msg)
        draw_text_centered(a, a->f_small, msg, C_TEXT, SCREEN_W / 2, SCREEN_H - 50);
    draw_text_centered(a, a->f_small,
                       "Up/Down: choose    A: details    B: edit search    Start: quit",
                       C_DIM, SCREEN_W / 2, SCREEN_H - 24);
}

/* Deck detail screen: AnkiWeb doesn't allow anonymous programmatic download
 * (the deck's download key lives behind its browser-only data layer), so we
 * show the deck's info and the URL to open on a computer. */
static void draw_detail(App *a, const AwDeck *d) {
    SDL_SetRenderDrawColor(a->ren, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(a->ren);
    fill_rect(a, 0, 0, SCREEN_W, 30, C_BAR);
    draw_text(a, a->f_small, "Deck details", C_TEXT, 10, 6);

    draw_wrapped_centered(a, a->f_med, d->title, C_KANA, SCREEN_W / 2, 50,
                          SCREEN_W - 60);

    char meta[160];
    if (d->updated > 0) {
        time_t t = (time_t)d->updated; struct tm tmv; char ds[32];
        gmtime_r(&t, &tmv); strftime(ds, sizeof ds, "%Y-%m-%d", &tmv);
        snprintf(meta, sizeof meta, "%d notes    %d ratings    updated %s",
                 d->notes, d->rating, ds);
    } else {
        snprintf(meta, sizeof meta, "%d notes    %d ratings", d->notes, d->rating);
    }
    draw_text_centered(a, a->f_small, meta, C_DIM, SCREEN_W / 2, 150);

    draw_text_centered(a, a->f_small, "Open on a computer to download:",
                       C_TEXT, SCREEN_W / 2, 210);
    char url[96];
    snprintf(url, sizeof url, "ankiweb.net/shared/info/%lld", d->id);
    SDL_Color box = { 45, 45, 66, 255 };
    int bw = SCREEN_W - 80, bx = 40, by = 238, bh = 40;
    fill_rect(a, bx, by, bw, bh, box);
    draw_text_centered(a, a->f_med, url, C_GOOD, SCREEN_W / 2, by + 6);

    draw_text_centered(a, a->f_small,
                       "then copy the .apkg into your decks folder.",
                       C_DIM, SCREEN_W / 2, 296);
    draw_text_centered(a, a->f_small, "B: back to results      Start: quit",
                       C_DIM, SCREEN_W / 2, SCREEN_H - 26);
}

/* Apply an on-screen key to the query buffer; sets *run for the Search key. */
static void kb_apply(const Key *k, char *query, size_t qsz, int *run) {
    size_t l = strlen(query);
    switch (k->kind) {
        case K_CHAR:  if (l < qsz - 1) { query[l] = k->ch; query[l + 1] = 0; } break;
        case K_SPACE: if (l < qsz - 1) { query[l] = ' ';   query[l + 1] = 0; } break;
        case K_DEL:   if (l) query[l - 1] = 0; break;
        case K_CLEAR: query[0] = 0; break;
        case K_GO:    *run = 1; break;
    }
}

int main(int argc, char **argv) {
    const char *arg_deck = NULL;    /* optional explicit deck path on argv */
    int do_dump = 0;
    const char *do_search = NULL;   /* --search <query>: headless test */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dump") == 0) do_dump = 1;
        else if (strcmp(argv[i], "--search") == 0 && i + 1 < argc) do_search = argv[++i];
        else arg_deck = argv[i];
    }

    if (do_search) {
        net_init();
        AwResults res; char err[256] = {0};
        if (ankiweb_search(do_search, 50, &res, err, sizeof err) != 0) {
            fprintf(stderr, "search failed: %s\n", err); return 1;
        }
        printf("%d results for \"%s\"%s:\n", res.n, do_search,
               res.truncated ? " (truncated)" : "");
        for (int i = 0; i < res.n; i++)
            printf("  %12lld  notes=%-6d  %s\n", res.items[i].id,
                   res.items[i].notes, res.items[i].title);
        awresults_free(&res); net_cleanup();
        return 0;
    }
    const char *font_path = getenv("ANKI_FONT");
    if (!font_path) font_path = FONT_DEFAULT;
    const char *workdir = getenv("ANKI_WORKDIR");
    if (!workdir) workdir = "/tmp/anki-r36s";
    const char *progdir = getenv("ANKI_PROGRESS_DIR");
    if (!progdir) progdir = ".";

    /* allow window size override, e.g. ANKI_W=640 ANKI_H=480 */
    if (getenv("ANKI_W")) SCREEN_W = atoi(getenv("ANKI_W"));
    if (getenv("ANKI_H")) SCREEN_H = atoi(getenv("ANKI_H"));

    /* Decks live in $ANKI_DECKS, else the folder of an explicit deck argument,
     * else the current directory. */
    char decks_dir[2048];
    if (getenv("ANKI_DECKS")) {
        snprintf(decks_dir, sizeof decks_dir, "%s", getenv("ANKI_DECKS"));
    } else if (arg_deck) {
        const char *slash = strrchr(arg_deck, '/');
        if (slash) snprintf(decks_dir, sizeof decks_dir, "%.*s",
                            (int)(slash - arg_deck), arg_deck);
        else snprintf(decks_dir, sizeof decks_dir, ".");
    } else {
        snprintf(decks_dir, sizeof decks_dir, ".");
    }

    net_init();   /* libcurl global init; for AnkiWeb search/download */

    DeckList decks;
    decklist_scan(&decks, decks_dir);
    fprintf(stderr, "Found %d deck(s) in %s\n", decks.n, decks_dir);

    /* --dump: load the explicit deck (or the first found) and print it. */
    if (do_dump) {
        const char *p = arg_deck ? arg_deck : (decks.n ? decks.items[0].path : NULL);
        if (!p) { fprintf(stderr, "no deck to dump\n"); return 1; }
        Deck d; char err[256] = {0};
        if (deck_load_apkg(p, workdir, &d, err, sizeof err)) {
            fprintf(stderr, "Failed to load %s: %s\n", p, err); return 1;
        }
        dump_deck(&d); deck_free(&d); decklist_free(&decks); return 0;
    }

    /* ---- SDL init ---- */
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (!TTF_Init()) {
        fprintf(stderr, "TTF_Init: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window *win = SDL_CreateWindow("Anki", SCREEN_W, SCREEN_H, 0);
    if (!win) { fprintf(stderr, "CreateWindow: %s\n", SDL_GetError()); return 1; }
    App app = {0};
    app.ren = SDL_CreateRenderer(win, NULL);
    if (!app.ren) app.ren = SDL_CreateRenderer(win, SDL_SOFTWARE_RENDERER);
    if (app.ren) SDL_SetRenderVSync(app.ren, 1);

    /* scale fonts with screen height (designed against 480px) */
    double k = SCREEN_H / 480.0;
    app.f_small = load_font(font_path, (int)(16 * k));
    app.f_med   = load_font(font_path, (int)(24 * k));
    app.f_big   = load_font(font_path, (int)(40 * k));
    app.f_kana  = load_font(font_path, (int)(150 * k));
    if (!app.f_small || !app.f_med || !app.f_big || !app.f_kana) {
        fprintf(stderr, "Could not load font '%s'. Set ANKI_FONT.\n", font_path);
        return 1;
    }

    /* audio (best-effort): SDL3_mixer's MIX_* API. app.mixer stays NULL — and
     * play_sound() becomes a no-op — if the device has no working audio. */
    if (MIX_Init()) {
        app.mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);
        if (!app.mixer) {
            fprintf(stderr, "Audio disabled: %s\n", SDL_GetError());
            MIX_Quit();
        }
    } else {
        fprintf(stderr, "Audio disabled: %s\n", SDL_GetError());
    }

    /* open first available gamepad */
    int npads = 0;
    SDL_JoystickID *pads = SDL_GetGamepads(&npads);
    if (pads) {
        if (npads > 0) SDL_OpenGamepad(pads[0]);
        SDL_free(pads);
    }

    /* ---- state ---- */
    enum { S_MENU, S_FRONT, S_BACK, S_DONE, S_KB, S_RESULTS, S_DETAIL } state = S_MENU;
    Deck deck; Sched sched;
    int loaded = 0;           /* is a deck currently open?       */
    int idx = -1;             /* current card index (when loaded) */
    int sel = 0, scroll = 0;  /* menu selection / scroll offset   */
    char menu_err[256] = "";
    long long now = (long long)time(NULL);

    /* AnkiWeb search/results */
    char query[128] = "";
    PlacedKey keys[OSK_MAXKEYS];
    int nkeys = osk_build(keys);
    int kbsel = 0;
    AwResults results = {0};
    int rsel = 0, rscroll = 0;
    char netmsg[256] = "";

    /* offscreen screenshot mode: menu + first deck's front/back */
    const char *shot = getenv("ANKI_SHOT");
    if (shot) {
        char p[1024];
        draw_menu(&app, &decks, 0, 0, "");
        snprintf(p, sizeof p, "%s_menu.bmp", shot); save_shot(&app, p);
        if (decks.n) {
            char err[256] = {0};
            if (open_deck(&decks, 0, workdir, progdir, &deck, &sched,
                          &loaded, err, sizeof err) == 0) {
                idx = sched_next(&sched, &deck, now, -1);
                if (idx >= 0) {
                    draw_front(&app, &deck, &sched, idx, now);
                    snprintf(p, sizeof p, "%s_front.bmp", shot); save_shot(&app, p);
                    draw_back(&app, &deck, &sched, idx, now, -1);
                    snprintf(p, sizeof p, "%s_back.bmp", shot); save_shot(&app, p);
                }
                close_deck(&deck, &sched, &loaded);
                idx = -1;
            }
        }
        /* on-screen keyboard with a sample query */
        snprintf(query, sizeof query, "hiragana");
        draw_search(&app, query, keys, nkeys, 12);
        snprintf(p, sizeof p, "%s_kb.bmp", shot); save_shot(&app, p);
        /* live results screen */
        if (ankiweb_search(query, 60, &results, netmsg, sizeof netmsg) == 0) {
            draw_results(&app, query, &results, 1, 0, "", 0);
            snprintf(p, sizeof p, "%s_results.bmp", shot); save_shot(&app, p);
            if (results.n) {
                draw_detail(&app, &results.items[0]);
                snprintf(p, sizeof p, "%s_detail.bmp", shot); save_shot(&app, p);
            }
            awresults_free(&results);
        }
        query[0] = 0; netmsg[0] = 0;
        fprintf(stderr, "wrote %s_{menu,front,back,kb,results}.bmp\n", shot);
    }

    int running = 1;
    int dirty = 1;
    int hovered = -1;   /* grade button under the mouse, or -1 */
    while (running) {
        SDL_Event e;
        int grade = 0, reveal = 0, replay = 0, quit = 0, open = 0, back = 0;
        int open_search = 0, run_search = 0, detail = 0;

        if (SDL_WaitEvent(&e)) {
            do {
                switch (e.type) {
                case SDL_EVENT_QUIT: quit = 1; break;
                case SDL_EVENT_TEXT_INPUT:
                    if (state == S_KB) {
                        size_t l = strlen(query);
                        for (const char *t = e.text.text; *t; t++)
                            if ((unsigned char)*t >= 32 && (unsigned char)*t < 127 &&
                                l < sizeof(query) - 1) { query[l++] = *t; query[l] = 0; }
                        dirty = 1;
                    }
                    break;
                case SDL_EVENT_MOUSE_MOTION:
                    if (state == S_MENU) {
                        int it = menu_item_at((int)e.motion.y, scroll, decks.n);
                        if (it >= 0 && it != sel) { sel = it; dirty = 1; }
                    } else if (state == S_RESULTS) {
                        int it = menu_item_at((int)e.motion.y, rscroll, results.n);
                        if (it >= 0 && it != rsel) { rsel = it; dirty = 1; }
                    } else if (state == S_KB) {
                        int h = osk_hit(keys, nkeys, (int)e.motion.x, (int)e.motion.y);
                        if (h >= 0 && h != kbsel) { kbsel = h; dirty = 1; }
                    } else if (state == S_BACK) {
                        int h = button_at((int)e.motion.x, (int)e.motion.y);
                        if (h != hovered) { hovered = h; dirty = 1; }
                    }
                    break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    if (e.button.button == SDL_BUTTON_LEFT) {
                        if (state == S_MENU) {
                            int it = menu_item_at((int)e.button.y, scroll, decks.n);
                            if (it >= 0) { sel = it; open = 1; }
                        } else if (state == S_RESULTS) {
                            int it = menu_item_at((int)e.button.y, rscroll, results.n);
                            if (it >= 0) { rsel = it; detail = 1; }
                        } else if (state == S_KB) {
                            int h = osk_hit(keys, nkeys, (int)e.button.x, (int)e.button.y);
                            if (h >= 0) { kbsel = h;
                                kb_apply(&keys[h].k, query, sizeof query, &run_search);
                                dirty = 1; }
                        } else if (state == S_FRONT) {
                            reveal = 1;          /* click the card to reveal */
                        } else if (state == S_BACK) {
                            int i = button_at((int)e.button.x, (int)e.button.y);
                            if (i >= 0) grade = BTNS[i].grade;
                        }
                    }
                    break;
                case SDL_EVENT_KEY_DOWN:
                    switch (e.key.key) {
                    case SDLK_ESCAPE:
                        if (state == S_MENU) quit = 1; else back = 1; break;
                    case SDLK_BACKSPACE:
                        if (state == S_KB) {
                            size_t l = strlen(query); if (l) query[l - 1] = 0; dirty = 1;
                        } else if (state != S_MENU) back = 1;
                        break;
                    case SDLK_UP:
                        if (state == S_MENU && decks.n) {
                            sel = (sel - 1 + decks.n) % decks.n; dirty = 1; }
                        else if (state == S_RESULTS && results.n) {
                            rsel = (rsel - 1 + results.n) % results.n; dirty = 1; }
                        else if (state == S_KB) { kbsel = osk_move(keys, nkeys, kbsel, 0, -1); dirty = 1; }
                        break;
                    case SDLK_DOWN:
                        if (state == S_MENU && decks.n) {
                            sel = (sel + 1) % decks.n; dirty = 1; }
                        else if (state == S_RESULTS && results.n) {
                            rsel = (rsel + 1) % results.n; dirty = 1; }
                        else if (state == S_KB) { kbsel = osk_move(keys, nkeys, kbsel, 0, 1); dirty = 1; }
                        break;
                    case SDLK_LEFT:
                        if (state == S_KB) { kbsel = osk_move(keys, nkeys, kbsel, -1, 0); dirty = 1; } break;
                    case SDLK_RIGHT:
                        if (state == S_KB) { kbsel = osk_move(keys, nkeys, kbsel, 1, 0); dirty = 1; } break;
                    case SDLK_RETURN:
                        if (state == S_MENU) open = 1;
                        else if (state == S_FRONT) reveal = 1;
                        else if (state == S_BACK) grade = GRADE_GOOD;
                        else if (state == S_KB) run_search = 1;
                        else if (state == S_RESULTS) detail = 1;
                        else back = 1;                 /* S_DONE */
                        break;
                    case SDLK_SPACE:
                        if (state == S_FRONT) reveal = 1;
                        else if (state == S_BACK) grade = GRADE_GOOD;
                        else if (state == S_DONE) back = 1;
                        /* S_KB/S_MENU: handled via text input */
                        break;
                    case SDLK_1: if (state == S_BACK) grade = GRADE_AGAIN; break;
                    case SDLK_2: if (state == S_BACK) grade = GRADE_HARD;  break;
                    case SDLK_3: if (state == S_BACK) grade = GRADE_GOOD;  break;
                    case SDLK_4: if (state == S_BACK) grade = GRADE_EASY;  break;
                    case SDLK_R: if (state == S_FRONT || state == S_BACK) replay = 1; break;
                    case SDLK_S: if (state == S_MENU) open_search = 1; break;
                    default: break;
                    }
                    break;
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                    switch (e.gbutton.button) {
                    case SDL_GAMEPAD_BUTTON_START: quit = 1; break;
                    case SDL_GAMEPAD_BUTTON_BACK:
                        if (state != S_MENU) back = 1; break;
                    case SDL_GAMEPAD_BUTTON_DPAD_UP:
                        if (state == S_MENU && decks.n) sel = (sel - 1 + decks.n) % decks.n;
                        else if (state == S_RESULTS && results.n) rsel = (rsel - 1 + results.n) % results.n;
                        else if (state == S_KB) kbsel = osk_move(keys, nkeys, kbsel, 0, -1);
                        dirty = 1; break;
                    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
                        if (state == S_MENU && decks.n) sel = (sel + 1) % decks.n;
                        else if (state == S_RESULTS && results.n) rsel = (rsel + 1) % results.n;
                        else if (state == S_KB) kbsel = osk_move(keys, nkeys, kbsel, 0, 1);
                        dirty = 1; break;
                    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
                        if (state == S_KB) { kbsel = osk_move(keys, nkeys, kbsel, -1, 0); dirty = 1; } break;
                    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
                        if (state == S_KB) { kbsel = osk_move(keys, nkeys, kbsel, 1, 0); dirty = 1; } break;
                    case SDL_GAMEPAD_BUTTON_SOUTH:           /* "A" position */
                        if (state == S_MENU) open = 1;
                        else if (state == S_RESULTS) detail = 1;
                        else if (state == S_KB) {
                            kb_apply(&keys[kbsel].k, query, sizeof query, &run_search); dirty = 1; }
                        else if (state == S_FRONT) reveal = 1;
                        else if (state == S_BACK) grade = GRADE_GOOD;
                        else back = 1;                 /* S_DONE */
                        break;
                    case SDL_GAMEPAD_BUTTON_EAST:            /* "B" position */
                        if (state == S_BACK) grade = GRADE_AGAIN;
                        else if (state != S_MENU) back = 1;
                        break;
                    case SDL_GAMEPAD_BUTTON_WEST:            /* "X" position */
                        if (state == S_BACK) grade = GRADE_HARD;
                        else if (state == S_KB) {        /* X = delete a char */
                            size_t l = strlen(query); if (l) query[l - 1] = 0; dirty = 1; }
                        break;
                    case SDL_GAMEPAD_BUTTON_NORTH:           /* "Y" position */
                        if (state == S_BACK) grade = GRADE_EASY;
                        else if (state == S_MENU) open_search = 1;
                        break;
                    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
                    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
                        if (state == S_FRONT || state == S_BACK) replay = 1; break;
                    default: break;
                    }
                    break;
                case SDL_EVENT_WINDOW_EXPOSED:
                    dirty = 1;
                    break;
                }
            } while (SDL_PollEvent(&e));
        }

        if (quit) { running = 0; break; }

        now = (long long)time(NULL);

        if (back) {
            if (state == S_DETAIL) { state = S_RESULTS; }
            else if (state == S_RESULTS) { state = S_KB; SDL_StartTextInput(win); }
            else if (state == S_KB) { SDL_StopTextInput(win); state = S_MENU; }
            else { close_deck(&deck, &sched, &loaded);
                   idx = -1; hovered = -1; menu_err[0] = 0; state = S_MENU; }
            dirty = 1;
        } else if (open_search) {
            kbsel = 0; netmsg[0] = 0; SDL_StartTextInput(win);
            state = S_KB; dirty = 1;
        } else if (run_search && query[0]) {
            /* blocking: show a spinner frame first */
            SDL_SetRenderDrawColor(app.ren, C_BG.r, C_BG.g, C_BG.b, 255);
            SDL_RenderClear(app.ren);
            draw_text_centered(&app, app.f_med, "Searching AnkiWeb\xe2\x80\xa6",
                               C_TEXT, SCREEN_W / 2, SCREEN_H / 2 - 12);
            SDL_RenderPresent(app.ren);
            SDL_StopTextInput(win);
            awresults_free(&results);
            char err[256] = {0};
            if (ankiweb_search(query, 60, &results, err, sizeof err) == 0) {
                netmsg[0] = 0;
                if (results.n == 0)
                    snprintf(netmsg, sizeof netmsg, "No decks found.");
            } else {
                snprintf(netmsg, sizeof netmsg, "%s", err);
            }
            rsel = 0; rscroll = 0; state = S_RESULTS; dirty = 1;
        } else if (detail && state == S_RESULTS && results.n > 0) {
            state = S_DETAIL; dirty = 1;
        } else if (open && state == S_MENU && decks.n) {
            if (open_deck(&decks, sel, workdir, progdir, &deck, &sched,
                          &loaded, menu_err, sizeof menu_err) == 0) {
                idx = sched_next(&sched, &deck, now, -1);
                state = (idx < 0) ? S_DONE : S_FRONT;
                hovered = -1;
            } else {
                state = S_MENU;          /* show menu_err, stay */
            }
            dirty = 1;
        } else if (state == S_FRONT && reveal) {
            state = S_BACK;
            float fmx, fmy; SDL_GetMouseState(&fmx, &fmy);  /* mouse may be on a button */
            hovered = button_at((int)fmx, (int)fmy);
            if (deck.cards[idx].snd_a) play_sound(&app, &deck, deck.cards[idx].snd_a);
            dirty = 1;
        } else if (state == S_BACK && grade) {
            sched_grade(&sched, idx, grade, now);
            sched_save(&sched);
            int next = sched_next(&sched, &deck, now, idx);
            if (next < 0) { state = S_DONE; }
            else { idx = next; state = S_FRONT; }
            hovered = -1;
            dirty = 1;
        } else if (replay && loaded) {
            const char *snd = (state == S_BACK) ? deck.cards[idx].snd_a
                                                : deck.cards[idx].snd_q;
            if (snd) play_sound(&app, &deck, snd);
        }

        if (dirty || grade || reveal || open || back || open_search ||
            run_search || detail) {
            if (state == S_MENU) {
                int vis = menu_visible_rows();   /* keep selection in view */
                if (sel < scroll) scroll = sel;
                if (sel >= scroll + vis) scroll = sel - vis + 1;
                if (scroll < 0) scroll = 0;
                draw_menu(&app, &decks, sel, scroll, menu_err);
            } else if (state == S_KB) {
                draw_search(&app, query, keys, nkeys, kbsel);
            } else if (state == S_RESULTS) {
                int vis = menu_visible_rows();
                if (rsel < rscroll) rscroll = rsel;
                if (rsel >= rscroll + vis) rscroll = rsel - vis + 1;
                if (rscroll < 0) rscroll = 0;
                draw_results(&app, query, &results, rsel, rscroll, netmsg, 0);
            } else if (state == S_DETAIL) {
                draw_detail(&app, &results.items[rsel]);
            } else if (state == S_FRONT) draw_front(&app, &deck, &sched, idx, now);
            else if (state == S_BACK)    draw_back(&app, &deck, &sched, idx, now, hovered);
            else                         draw_done(&app, &deck, &sched, now);
            SDL_RenderPresent(app.ren);
            dirty = 0;
        }
    }

    close_deck(&deck, &sched, &loaded);

    /* ---- cleanup ---- */
    if (app.audio) MIX_DestroyAudio(app.audio);
    if (app.mixer) { MIX_DestroyMixer(app.mixer); MIX_Quit(); }
    TTF_CloseFont(app.f_small); TTF_CloseFont(app.f_med);
    TTF_CloseFont(app.f_big);   TTF_CloseFont(app.f_kana);
    TTF_Quit();
    SDL_DestroyRenderer(app.ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    awresults_free(&results);
    decklist_free(&decks);
    net_cleanup();
    return 0;
}

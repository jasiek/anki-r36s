/*
 * anki-r36s - a minimal Anki flashcard reviewer built on SDL2.
 *
 * Renders cards from a standard .apkg package, plays card audio, schedules
 * reviews with an SM-2 style algorithm, and is driven entirely by a gamepad
 * (or keyboard) so it runs on handhelds like the R36S under PortMaster.
 */
#include <SDL.h>
#include <SDL_ttf.h>
#include <SDL_mixer.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "apkg.h"
#include "sched.h"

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
    Mix_Music *music;
    int have_audio;
} App;

/* ---- text helpers -------------------------------------------------------- */
static void draw_text(App *a, TTF_Font *font, const char *text, SDL_Color col,
                      int x, int y) {
    if (!text || !*text) return;
    SDL_Surface *s = TTF_RenderUTF8_Blended(font, text, col);
    if (!s) return;
    SDL_Texture *t = SDL_CreateTextureFromSurface(a->ren, s);
    SDL_Rect r = { x, y, s->w, s->h };
    SDL_RenderCopy(a->ren, t, NULL, &r);
    SDL_DestroyTexture(t);
    SDL_FreeSurface(s);
}

static void draw_text_centered(App *a, TTF_Font *font, const char *text,
                               SDL_Color col, int cx, int y) {
    if (!text || !*text) return;
    int w = 0, h = 0;
    TTF_SizeUTF8(font, text, &w, &h);
    draw_text(a, font, text, col, cx - w / 2, y);
}

/* Wrapped, centred multi-line text. Returns total height drawn. */
static int draw_wrapped_centered(App *a, TTF_Font *font, const char *text,
                                 SDL_Color col, int cx, int y, int wrap_w) {
    if (!text || !*text) return 0;
    SDL_Surface *s = TTF_RenderUTF8_Blended_Wrapped(font, text, col, wrap_w);
    if (!s) return 0;
    SDL_Texture *t = SDL_CreateTextureFromSurface(a->ren, s);
    SDL_Rect r = { cx - s->w / 2, y, s->w, s->h };
    SDL_RenderCopy(a->ren, t, NULL, &r);
    int h = s->h;
    SDL_DestroyTexture(t);
    SDL_FreeSurface(s);
    return h;
}

static void fill_rect(App *a, int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(a->ren, c.r, c.g, c.b, c.a);
    SDL_Rect r = { x, y, w, h };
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
    if (!a->have_audio || !file || !*file) return;
    char path[2400];
    snprintf(path, sizeof(path), "%s/%s", d->media_dir, file);
    if (a->music) { Mix_FreeMusic(a->music); a->music = NULL; }
    a->music = Mix_LoadMUS(path);
    if (a->music) Mix_PlayMusic(a->music, 1);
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
    TTF_SizeUTF8(a->f_small, buf, &w, &h);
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
            SDL_RenderDrawRect(a->ren, &r[i]);
        }
        int cx = r[i].x + r[i].w / 2;
        char iv[16];
        sched_preview(s, idx, BTNS[i].grade, now, iv, sizeof(iv));
        draw_text_centered(a, a->f_med, BTNS[i].label, C_TEXT, cx, r[i].y + 6);
        draw_text_centered(a, a->f_small, iv, C_TEXT, cx, r[i].y + 36);
        /* unobtrusive hints in the corners: keyboard key + gamepad button */
        draw_text(a, a->f_small, BTNS[i].key, corner, r[i].x + 5, r[i].y + 3);
        int pw = 0, ph = 0;
        TTF_SizeUTF8(a->f_small, BTNS[i].pad, &pw, &ph);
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
                       "A / Space / click: show answer      Start: quit",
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
    draw_text_centered(a, a->f_small, "Start: quit", C_DIM,
                       SCREEN_W / 2, SCREEN_H / 2 + 50);
}

/* Save the current renderer contents to a BMP (works without OS screen
 * capture permission, since it reads our own framebuffer). */
static void save_shot(App *a, const char *path) {
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(a->ren, &w, &h);
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return;
    SDL_RenderReadPixels(a->ren, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
    SDL_SaveBMP(s, path);
    SDL_FreeSurface(s);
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
    if (!f) fprintf(stderr, "TTF_OpenFont(%s, %d): %s\n", path, size, TTF_GetError());
    return f;
}

int main(int argc, char **argv) {
    const char *deck_path = "Japanese_Hiragana.apkg";
    int do_dump = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dump") == 0) do_dump = 1;
        else deck_path = argv[i];
    }
    const char *font_path = getenv("ANKI_FONT");
    if (!font_path) font_path = FONT_DEFAULT;
    const char *workdir = getenv("ANKI_WORKDIR");
    if (!workdir) workdir = "/tmp/anki-r36s";
    const char *progress = getenv("ANKI_PROGRESS");
    if (!progress) progress = "anki_progress.txt";

    /* allow window size override, e.g. ANKI_W=640 ANKI_H=480 */
    if (getenv("ANKI_W")) SCREEN_W = atoi(getenv("ANKI_W"));
    if (getenv("ANKI_H")) SCREEN_H = atoi(getenv("ANKI_H"));

    /* ---- load deck ---- */
    Deck deck;
    char err[256] = {0};
    if (deck_load_apkg(deck_path, workdir, &deck, err, sizeof(err)) != 0) {
        fprintf(stderr, "Failed to load %s: %s\n", deck_path, err);
        return 1;
    }
    fprintf(stderr, "Loaded '%s': %d cards, media in %s\n",
            deck.name, deck.n_cards, deck.media_dir);

    if (do_dump) { dump_deck(&deck); deck_free(&deck); return 0; }

    Sched sched;
    sched_init(&sched, &deck, progress);

    /* ---- SDL init ---- */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (TTF_Init() != 0) {
        fprintf(stderr, "TTF_Init: %s\n", TTF_GetError());
        return 1;
    }

    SDL_Window *win = SDL_CreateWindow("Anki", SDL_WINDOWPOS_CENTERED,
                                       SDL_WINDOWPOS_CENTERED, SCREEN_W, SCREEN_H,
                                       SDL_WINDOW_SHOWN);
    if (!win) { fprintf(stderr, "CreateWindow: %s\n", SDL_GetError()); return 1; }
    App app = {0};
    app.ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!app.ren) app.ren = SDL_CreateRenderer(win, -1, 0);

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

    /* audio (best-effort) */
    app.have_audio = 0;
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) == 0) {
        Mix_Init(MIX_INIT_MP3 | MIX_INIT_OGG);
        app.have_audio = 1;
    } else {
        fprintf(stderr, "Audio disabled: %s\n", Mix_GetError());
    }

    /* open first available game controller */
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) { SDL_GameControllerOpen(i); break; }

    /* ---- main loop ---- */
    enum { S_FRONT, S_BACK, S_DONE } state;
    long long now = (long long)time(NULL);
    int idx = sched_next(&sched, &deck, now, -1);
    state = (idx < 0) ? S_DONE : S_FRONT;

    /* offscreen screenshot mode: render front + back of the first card */
    const char *shot = getenv("ANKI_SHOT");
    if (shot && idx >= 0) {
        char p[1024];
        draw_front(&app, &deck, &sched, idx, now);
        snprintf(p, sizeof(p), "%s_front.bmp", shot); save_shot(&app, p);
        draw_back(&app, &deck, &sched, idx, now, -1);
        snprintf(p, sizeof(p), "%s_back.bmp", shot); save_shot(&app, p);
        fprintf(stderr, "wrote %s_front.bmp / _back.bmp\n", shot);
    }

    int running = 1;
    int dirty = 1;
    int hovered = -1;   /* grade button under the mouse, or -1 */
    while (running) {
        SDL_Event e;
        int grade = 0, reveal = 0, replay = 0, quit = 0;

        if (SDL_WaitEvent(&e)) {
            do {
                switch (e.type) {
                case SDL_QUIT: quit = 1; break;
                case SDL_MOUSEMOTION: {
                    int h = (state == S_BACK)
                                ? button_at(e.motion.x, e.motion.y) : -1;
                    if (h != hovered) { hovered = h; dirty = 1; }
                    break;
                }
                case SDL_MOUSEBUTTONDOWN:
                    if (e.button.button == SDL_BUTTON_LEFT) {
                        if (state == S_FRONT) {
                            reveal = 1;          /* click the card to reveal */
                        } else if (state == S_BACK) {
                            int i = button_at(e.button.x, e.button.y);
                            if (i >= 0) grade = BTNS[i].grade;
                        }
                    }
                    break;
                case SDL_KEYDOWN:
                    switch (e.key.keysym.sym) {
                    case SDLK_ESCAPE: quit = 1; break;
                    case SDLK_SPACE: case SDLK_RETURN:
                        if (state == S_FRONT) reveal = 1;
                        else if (state == S_BACK) grade = GRADE_GOOD;
                        break;
                    case SDLK_1: if (state == S_BACK) grade = GRADE_AGAIN; break;
                    case SDLK_2: if (state == S_BACK) grade = GRADE_HARD;  break;
                    case SDLK_3: if (state == S_BACK) grade = GRADE_GOOD;  break;
                    case SDLK_4: if (state == S_BACK) grade = GRADE_EASY;  break;
                    case SDLK_r: replay = 1; break;
                    default: break;
                    }
                    break;
                case SDL_CONTROLLERBUTTONDOWN:
                    switch (e.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_START: quit = 1; break;
                    case SDL_CONTROLLER_BUTTON_A:
                        if (state == S_FRONT) reveal = 1;
                        else if (state == S_BACK) grade = GRADE_GOOD;
                        break;
                    case SDL_CONTROLLER_BUTTON_B:
                        if (state == S_BACK) grade = GRADE_AGAIN; break;
                    case SDL_CONTROLLER_BUTTON_X:
                        if (state == S_BACK) grade = GRADE_HARD; break;
                    case SDL_CONTROLLER_BUTTON_Y:
                        if (state == S_BACK) grade = GRADE_EASY; break;
                    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
                    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
                        replay = 1; break;
                    default: break;
                    }
                    break;
                case SDL_WINDOWEVENT:
                    if (e.window.event == SDL_WINDOWEVENT_EXPOSED) dirty = 1;
                    break;
                }
            } while (SDL_PollEvent(&e));
        }

        if (quit) { running = 0; break; }

        now = (long long)time(NULL);

        if (state == S_FRONT && reveal) {
            state = S_BACK;
            /* the mouse may already be over a button */
            int mx, my; SDL_GetMouseState(&mx, &my);
            hovered = button_at(mx, my);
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
        } else if (replay) {
            const char *snd = (state == S_BACK) ? deck.cards[idx].snd_a
                                                : deck.cards[idx].snd_q;
            if (snd) play_sound(&app, &deck, snd);
        }

        if (dirty || grade || reveal) {
            if (state == S_FRONT)      draw_front(&app, &deck, &sched, idx, now);
            else if (state == S_BACK)  draw_back(&app, &deck, &sched, idx, now, hovered);
            else                       draw_done(&app, &deck, &sched, now);
            SDL_RenderPresent(app.ren);
            dirty = 0;
        }
    }

    sched_save(&sched);

    /* ---- cleanup ---- */
    if (app.music) Mix_FreeMusic(app.music);
    if (app.have_audio) Mix_CloseAudio();
    Mix_Quit();
    TTF_CloseFont(app.f_small); TTF_CloseFont(app.f_med);
    TTF_CloseFont(app.f_big);   TTF_CloseFont(app.f_kana);
    TTF_Quit();
    SDL_DestroyRenderer(app.ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    sched_free(&sched);
    deck_free(&deck);
    return 0;
}

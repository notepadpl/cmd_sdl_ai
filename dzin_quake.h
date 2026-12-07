#ifndef DZIN_QUAKE_H
#define DZIN_QUAKE_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#define MAX_LOGS        128
#define LINE_CAP        256
#define INPUT_CAP       256
#define EDITOR_MAX_ROWS 128
#define EDITOR_MAX_LINE 256

typedef enum {
    MODE_CMD = 0,
    MODE_EDIT = 1
} ConsoleMode;

typedef struct {
    int is_open;
    int tilde_armed;
    float open_progress;
    float anim_speed;

    ConsoleMode mode;

    char input_buf[INPUT_CAP];
    size_t input_len;

    char logs[MAX_LOGS][LINE_CAP];
    int log_count;
    int scroll_offset;

    char editor_path[128];
    char editor_lines[EDITOR_MAX_ROWS][EDITOR_MAX_LINE];
    int editor_line_count;
    int editor_cursor_row;

    /* Prostokaty przyciskow dotykowych */
    SDL_Rect btn_open_rect;
    SDL_Rect btn_close_rect;
    SDL_Rect btn_mode_rect;
    SDL_Rect btn_save_rect;
} QuakeConsole;

static void qc_log(QuakeConsole *c, const char *msg) {
    if (!c || !msg || msg[0] == '\0') return;
    if (c->log_count < MAX_LOGS) {
        snprintf(c->logs[c->log_count++], LINE_CAP, "%s", msg);
    } else {
        memmove(c->logs[0], c->logs[1], (MAX_LOGS - 1) * LINE_CAP);
        snprintf(c->logs[MAX_LOGS - 1], LINE_CAP, "%s", msg);
    }
    c->scroll_offset = 0;
}

static int qc_editor_load(QuakeConsole *c, const char *path) {
    snprintf(c->editor_path, sizeof(c->editor_path), "%s", path);
    c->editor_line_count = 0;
    c->editor_cursor_row = 0;

    FILE *fp = fopen(path, "r");
    if (!fp) {
        c->editor_lines[0][0] = '\0';
        c->editor_line_count = 1;
        return 0;
    }

    char buf[EDITOR_MAX_LINE];
    while (fgets(buf, sizeof(buf), fp) && c->editor_line_count < EDITOR_MAX_ROWS) {
        buf[strcspn(buf, "\r\n")] = '\0';
        snprintf(c->editor_lines[c->editor_line_count++], EDITOR_MAX_LINE, "%s", buf);
    }
    fclose(fp);

    if (c->editor_line_count == 0) {
        c->editor_lines[0][0] = '\0';
        c->editor_line_count = 1;
    }
    return 0;
}

static int qc_editor_save(QuakeConsole *c) {
    FILE *fp = fopen(c->editor_path, "w");
    if (!fp) return -1;
    for (int i = 0; i < c->editor_line_count; i++) {
        fprintf(fp, "%s\n", c->editor_lines[i]);
    }
    fclose(fp);
    return 0;
}

static void qc_init(QuakeConsole *c) {
    memset(c, 0, sizeof(*c));
    c->anim_speed = 6.0f;
    c->mode = MODE_CMD;
    snprintf(c->editor_path, sizeof(c->editor_path), "test_note.txt");
    c->editor_line_count = 1;

    qc_log(c, "[CHOCHLIK] Konsola Quake SDL2 gotowa.");
    qc_log(c, "Komendy: help, edit <plik>, clear, close");
    qc_log(c, "Skrót: '~' + Enter albo przycisk na ekranie.");
}

static void qc_exec_cmd(QuakeConsole *c, const char *raw) {
    while (*raw == ' ' || *raw == '\t') raw++;
    if (*raw == '\0') return;

    char echo[LINE_CAP];
    snprintf(echo, sizeof(echo), "$ %s", raw);
    qc_log(c, echo);

    if (strcmp(raw, "help") == 0) {
        qc_log(c, "Dostepne: help, edit [plik], clear, close");
        return;
    }
    if (strcmp(raw, "clear") == 0) {
        c->log_count = 0;
        return;
    }
    if (strcmp(raw, "close") == 0 || strcmp(raw, "exit") == 0) {
        c->is_open = 0;
        c->tilde_armed = 0;
        return;
    }
    if (strcmp(raw, "edit") == 0 || strncmp(raw, "edit ", 5) == 0) {
        const char *target = (strncmp(raw, "edit ", 5) == 0) ? (raw + 5) : c->editor_path;
        while (*target == ' ' || *target == '\t') target++;
        if (*target == '\0') target = "test_note.txt";

        qc_editor_load(c, target);
        c->mode = MODE_EDIT;
        snprintf(c->input_buf, sizeof(c->input_buf), "%s", c->editor_lines[c->editor_cursor_row]);
        c->input_len = strlen(c->input_buf);

        char info[LINE_CAP];
        snprintf(info, sizeof(info), "[EDIT] Plik: %s (:w zapis, :q wyjscie)", c->editor_path);
        qc_log(c, info);
        return;
    }

    char out[LINE_CAP];
    snprintf(out, sizeof(out), "[TERM] Wykonano: %s", raw);
    qc_log(c, out);
}

static void qc_draw_text(SDL_Renderer *renderer, TTF_Font *font, const char *text, SDL_Color color, int x, int y) {
    if (!renderer || !font || !text || text[0] == '\0') return;
    SDL_Surface *surf = TTF_RenderUTF8_Solid(font, text, color);
    if (!surf) surf = TTF_RenderText_Solid(font, text, color);
    if (!surf) return;

    SDL_Texture *tex = SDL_CreateTextureFromSurface(renderer, surf);
    if (tex) {
        SDL_Rect dst = { x, y, surf->w, surf->h };
        SDL_RenderCopy(renderer, tex, NULL, &dst);
        SDL_DestroyTexture(tex);
    }
    SDL_FreeSurface(surf);
}

static int qc_handle_event(QuakeConsole *c, const SDL_Event *e, int win_w, int win_h) {
    int px = -1, py = -1;
    if (e->type == SDL_MOUSEBUTTONDOWN) {
        px = e->button.x;
        py = e->button.y;
    } else if (e->type == SDL_FINGERDOWN) {
        px = (int)(e->tfinger.x * (float)win_w);
        py = (int)(e->tfinger.y * (float)win_h);
    }

    if (px >= 0 && py >= 0) {
        SDL_Point pt = { px, py };
        SDL_StartTextInput();

        if (!c->is_open && c->open_progress <= 0.01f) {
            if (SDL_PointInRect(&pt, &c->btn_open_rect)) {
                c->is_open = 1;
                c->tilde_armed = 0;
                return 1;
            }
            return 0;
        }

        if (SDL_PointInRect(&pt, &c->btn_close_rect)) {
            c->is_open = 0;
            c->tilde_armed = 0;
            return 1;
        }

        if (SDL_PointInRect(&pt, &c->btn_mode_rect)) {
            if (c->mode == MODE_CMD) {
                qc_editor_load(c, c->editor_path);
                c->mode = MODE_EDIT;
                snprintf(c->input_buf, sizeof(c->input_buf), "%s", c->editor_lines[c->editor_cursor_row]);
                c->input_len = strlen(c->input_buf);
            } else {
                snprintf(c->editor_lines[c->editor_cursor_row], EDITOR_MAX_LINE, "%s", c->input_buf);
                c->mode = MODE_CMD;
                c->input_buf[0] = '\0';
                c->input_len = 0;
            }
            return 1;
        }

        if (c->mode == MODE_EDIT && SDL_PointInRect(&pt, &c->btn_save_rect)) {
            snprintf(c->editor_lines[c->editor_cursor_row], EDITOR_MAX_LINE, "%s", c->input_buf);
            if (qc_editor_save(c) == 0) qc_log(c, "[EDIT] Zapisano plik.");
            else qc_log(c, "[EDIT] Blad zapisu.");
            return 1;
        }
    }

    /* Sekwencja '~' + Enter gdy zamknieta */
    if (!c->is_open && c->open_progress <= 0.01f) {
        if (e->type == SDL_TEXTINPUT) {
            if (strcmp(e->text.text, "~") == 0) {
                c->tilde_armed = 1;
                return 1;
            }
            c->tilde_armed = 0;
        } else if (e->type == SDL_KEYDOWN) {
            SDL_Keycode sym = e->key.keysym.sym;
            if ((sym == SDLK_RETURN || sym == SDLK_KP_ENTER) && c->tilde_armed) {
                c->is_open = 1;
                c->tilde_armed = 0;
                SDL_StartTextInput();
                return 1;
            }
            if (sym != SDLK_LSHIFT && sym != SDLK_RSHIFT && e->key.keysym.scancode != SDL_SCANCODE_GRAVE) {
                c->tilde_armed = 0;
            }
        }
        return 0;
    }

    /* Obsluga otwartej konsoli */
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode sym = e->key.keysym.sym;

        if (sym == SDLK_ESCAPE) {
            c->is_open = 0;
            c->tilde_armed = 0;
            return 1;
        }

        if (sym == SDLK_BACKSPACE && c->input_len > 0) {
            c->tilde_armed = 0;
            c->input_buf[--c->input_len] = '\0';
            if (c->mode == MODE_EDIT) {
                snprintf(c->editor_lines[c->editor_cursor_row], EDITOR_MAX_LINE, "%s", c->input_buf);
            }
            return 1;
        }

        if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) {
            if (c->tilde_armed && c->input_len == 0) {
                c->is_open = 0;
                c->tilde_armed = 0;
                return 1;
            }
            c->tilde_armed = 0;

            if (c->mode == MODE_EDIT) {
                if (strcmp(c->input_buf, ":w") == 0) {
                    c->editor_lines[c->editor_cursor_row][0] = '\0';
                    if (qc_editor_save(c) == 0) qc_log(c, "[EDIT] Zapisano.");
                    c->input_buf[0] = '\0';
                    c->input_len = 0;
                    return 1;
                }
                if (strcmp(c->input_buf, ":q") == 0) {
                    c->mode = MODE_CMD;
                    c->input_buf[0] = '\0';
                    c->input_len = 0;
                    return 1;
                }

                snprintf(c->editor_lines[c->editor_cursor_row], EDITOR_MAX_LINE, "%s", c->input_buf);
                if (c->editor_line_count < EDITOR_MAX_ROWS) {
                    int ins = c->editor_cursor_row + 1;
                    if (ins < c->editor_line_count) {
                        memmove(c->editor_lines[ins + 1], c->editor_lines[ins],
                                (size_t)(c->editor_line_count - ins) * EDITOR_MAX_LINE);
                    }
                    c->editor_lines[ins][0] = '\0';
                    c->editor_line_count++;
                    c->editor_cursor_row = ins;
                }
                c->input_buf[0] = '\0';
                c->input_len = 0;
                return 1;
            }

            c->input_buf[c->input_len] = '\0';
            qc_exec_cmd(c, c->input_buf);
            c->input_buf[0] = '\0';
            c->input_len = 0;
            return 1;
        }

        if (sym == SDLK_UP && c->mode == MODE_EDIT && c->editor_cursor_row > 0) {
            snprintf(c->editor_lines[c->editor_cursor_row], EDITOR_MAX_LINE, "%s", c->input_buf);
            c->editor_cursor_row--;
            snprintf(c->input_buf, sizeof(c->input_buf), "%s", c->editor_lines[c->editor_cursor_row]);
            c->input_len = strlen(c->input_buf);
            return 1;
        }

        if (sym == SDLK_DOWN && c->mode == MODE_EDIT && c->editor_cursor_row + 1 < c->editor_line_count) {
            snprintf(c->editor_lines[c->editor_cursor_row], EDITOR_MAX_LINE, "%s", c->input_buf);
            c->editor_cursor_row++;
            snprintf(c->input_buf, sizeof(c->input_buf), "%s", c->editor_lines[c->editor_cursor_row]);
            c->input_len = strlen(c->input_buf);
            return 1;
        }

        return 1;
    }

    if (e->type == SDL_TEXTINPUT) {
        c->tilde_armed = (strcmp(e->text.text, "~") == 0) ? 1 : 0;
        size_t add = strlen(e->text.text);
        if (add > 0 && c->input_len + add < INPUT_CAP - 1) {
            memcpy(c->input_buf + c->input_len, e->text.text, add);
            c->input_len += add;
            c->input_buf[c->input_len] = '\0';
            if (c->mode == MODE_EDIT) {
                snprintf(c->editor_lines[c->editor_cursor_row], EDITOR_MAX_LINE, "%s", c->input_buf);
            }
        }
        return 1;
    }

    return 0;
}

static void qc_update(QuakeConsole *c, float dt) {
    float target = c->is_open ? 1.0f : 0.0f;
    if (c->open_progress < target) {
        c->open_progress += c->anim_speed * dt;
        if (c->open_progress > target) c->open_progress = target;
    } else if (c->open_progress > target) {
        c->open_progress -= c->anim_speed * dt;
        if (c->open_progress < target) c->open_progress = target;
    }
}

static void qc_render(QuakeConsole *c, SDL_Renderer *renderer, TTF_Font *font, int win_w, int win_h) {
    SDL_Color red_bright = { 255, 85, 85, 255 };
    SDL_Color red_text   = { 255, 55, 55, 255 };
    SDL_Color red_active = { 255, 165, 145, 255 };

    /* Gdy konsola zamknieta: maly czerwony przycisk u gory do otwarcia dotykiem */
    if (!c->is_open && c->open_progress <= 0.001f) {
        c->btn_open_rect = (SDL_Rect){ win_w - 170, 10, 158, 34 };
        SDL_SetRenderDrawColor(renderer, 90, 10, 14, 255);
        SDL_RenderFillRect(renderer, &c->btn_open_rect);
        SDL_SetRenderDrawColor(renderer, 255, 50, 50, 255);
        SDL_RenderDrawRect(renderer, &c->btn_open_rect);
        qc_draw_text(renderer, font, "[~ QUAKE TERM]", red_bright, c->btn_open_rect.x + 10, c->btn_open_rect.y + 7);
        return;
    }

    int max_h = (int)(win_h * 0.60f);
    if (max_h < 240) max_h = 240;
    int cur_y = (int)(-max_h * (1.0f - c->open_progress));

    /* Tlo nakladki na tym samym SDL_Renderer */
    SDL_Rect overlay = { 0, cur_y, win_w, max_h };
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 20, 4, 6, 255);
    SDL_RenderFillRect(renderer, &overlay);

    /* Pulsujaca czerwona ramka SDL_Rect */
    float t = (float)SDL_GetTicks() * 0.006f;
    float pulse = 0.5f + 0.5f * sinf(t);
    SDL_Rect frame = { 6, cur_y + 6, win_w - 12, max_h - 12 };
    SDL_SetRenderDrawColor(renderer, 255, (Uint8)(20 + pulse * 55), (Uint8)(20 + pulse * 55), 255);
    SDL_RenderDrawRect(renderer, &frame);

    /* Wewnetrzny animowany SDL_Rect */
    int pad = 10 + (int)((1.0f - c->open_progress) * 24.0f) + (int)(sinf(t * 1.5f) * 3.0f);
    if (pad < 6) pad = 6;
    SDL_Rect anim_rect = { frame.x + pad, frame.y + pad, frame.w - pad * 2, frame.h - pad * 2 };
    if (anim_rect.w > 20 && anim_rect.h > 20) {
        SDL_SetRenderDrawColor(renderer, 220, 25, 25, 255);
        SDL_RenderDrawRect(renderer, &anim_rect);
    }

    /* Pasek naglowka i przyciski dotykowe */
    int bar_h = 36;
    SDL_Rect top_bar = { frame.x + 2, frame.y + 2, frame.w - 4, bar_h };
    SDL_SetRenderDrawColor(renderer, 95, 10, 14, 255);
    SDL_RenderFillRect(renderer, &top_bar);

    c->btn_close_rect = (SDL_Rect){ frame.x + frame.w - 110, frame.y + 6, 102, 28 };
    c->btn_mode_rect  = (SDL_Rect){ c->btn_close_rect.x - 108, frame.y + 6, 100, 28 };
    c->btn_save_rect  = (SDL_Rect){ c->btn_mode_rect.x - 98, frame.y + 6, 90, 28 };

    SDL_SetRenderDrawColor(renderer, 165, 15, 20, 255);
    SDL_RenderFillRect(renderer, &c->btn_close_rect);
    SDL_SetRenderDrawColor(renderer, 255, 80, 80, 255);
    SDL_RenderDrawRect(renderer, &c->btn_close_rect);
    qc_draw_text(renderer, font, "[X ZAMKNIJ]", red_active, c->btn_close_rect.x + 6, c->btn_close_rect.y + 5);

    SDL_SetRenderDrawColor(renderer, 120, 15, 20, 255);
    SDL_RenderFillRect(renderer, &c->btn_mode_rect);
    SDL_SetRenderDrawColor(renderer, 255, 70, 70, 255);
    SDL_RenderDrawRect(renderer, &c->btn_mode_rect);
    qc_draw_text(renderer, font, (c->mode == MODE_EDIT) ? "[TRYB CMD]" : "[EDYTOR]", red_bright, c->btn_mode_rect.x + 8, c->btn_mode_rect.y + 5);

    if (c->mode == MODE_EDIT) {
        SDL_SetRenderDrawColor(renderer, 120, 15, 20, 255);
        SDL_RenderFillRect(renderer, &c->btn_save_rect);
        SDL_SetRenderDrawColor(renderer, 255, 70, 70, 255);
        SDL_RenderDrawRect(renderer, &c->btn_save_rect);
        qc_draw_text(renderer, font, "[ZAPISZ]", red_bright, c->btn_save_rect.x + 8, c->btn_save_rect.y + 5);
    }

    char header[LINE_CAP];
    if (c->mode == MODE_EDIT) {
        snprintf(header, sizeof(header), "EDIT: %s (%d/%d)", c->editor_path, c->editor_cursor_row + 1, c->editor_line_count);
    } else {
        snprintf(header, sizeof(header), "CHOCHLIK QUAKE TERM");
    }
    qc_draw_text(renderer, font, header, red_bright, frame.x + 10, frame.y + 10);

    int line_h = font ? TTF_FontLineSkip(font) : 20;
    if (line_h <= 0) line_h = 20;
    int y = frame.y + bar_h + 10;
    int bottom_limit = frame.y + frame.h - line_h - 18;

    if (c->mode == MODE_EDIT) {
        int max_rows = (bottom_limit - y) / line_h;
        if (max_rows < 1) max_rows = 1;
        int start = c->editor_cursor_row - max_rows + 1;
        if (start < 0) start = 0;

        for (int r = start; r < c->editor_line_count && y <= bottom_limit; r++) {
            char row[LINE_CAP];
            const char *src = (r == c->editor_cursor_row) ? c->input_buf : c->editor_lines[r];
            snprintf(row, sizeof(row), "%2d %c %s", r + 1, (r == c->editor_cursor_row) ? '>' : '|', src);
            qc_draw_text(renderer, font, row, (r == c->editor_cursor_row) ? red_active : red_text, frame.x + 12, y);
            y += line_h;
        }
    } else {
        int max_vis = (bottom_limit - y) / line_h;
        if (max_vis < 1) max_vis = 1;
        int start = c->log_count - max_vis;
        if (start < 0) start = 0;

        for (int i = start; i < c->log_count && y <= bottom_limit; i++) {
            qc_draw_text(renderer, font, c->logs[i], red_text, frame.x + 12, y);
            y += line_h;
        }
    }

    int input_y = frame.y + frame.h - line_h - 10;
    SDL_SetRenderDrawColor(renderer, 220, 30, 30, 255);
    SDL_RenderDrawLine(renderer, frame.x + 8, input_y - 4, frame.x + frame.w - 8, input_y - 4);

    char prompt[INPUT_CAP + 32];
    int blink = ((SDL_GetTicks() / 450) % 2) == 0;
    snprintf(prompt, sizeof(prompt), "%s%s%s", (c->mode == MODE_EDIT) ? "EDIT> " : "TERM> ", c->input_buf, blink ? "_" : " ");
    qc_draw_text(renderer, font, prompt, red_active, frame.x + 12, input_y);
}

int qmain(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        fprintf(stderr, "SDL_Init error: %s\n", SDL_GetError());
        return 1;
    }
    if (TTF_Init() < 0) {
        fprintf(stderr, "TTF_Init error: %s\n", TTF_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Window *window = SDL_CreateWindow(
        "Quake Console Standalone Test",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        800, 600,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow error: %s\n", SDL_GetError());
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if (!renderer) {
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    }

    TTF_Font *font = TTF_OpenFont("lazy.ttf", 18);
    if (!font) {
        fprintf(stderr, "Nie udalo sie otworzyc lazy.ttf: %s\n", TTF_GetError());
    }

    QuakeConsole console;
    qc_init(&console);
    if (!font) {
        qc_log(&console, "[UWAGA] Brak lazy.ttf w katalogu roboczym!");
    } else {
        qc_log(&console, "[OK] Zaladowano font lazy.ttf.");
    }

    SDL_StartTextInput();
    int quit = 0;
    Uint32 frame_count = 0;

    while (!quit) {
        int win_w = 800, win_h = 600;
        SDL_GetRendererOutputSize(renderer, &win_w, &win_h);

        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) {
                quit = 1;
                break;
            }
            if (qc_handle_event(&console, &e, win_w, win_h)) {
                continue;
            }
        }

        /* 1. Tlo glownego okna (symulacja Twojej aplikacji w tle) */
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);

        SDL_SetRenderDrawColor(renderer, 0, 90, 0, 255);
        for (int gx = 0; gx < win_w; gx += 40) {
            SDL_RenderDrawLine(renderer, gx, 0, gx, win_h);
        }
        for (int gy = 0; gy < win_h; gy += 40) {
            SDL_RenderDrawLine(renderer, 0, gy, win_w, gy);
        }

        SDL_Color green = { 0, 255, 0, 255 };
        char status_line[128];
        snprintf(status_line, sizeof(status_line),
                 "GLOWNE OKNO | font=%s | open=%d | progress=%.2f | klatka=%u",
                 font ? "lazy.ttf OK" : "BRAK",
                 console.is_open, console.open_progress, frame_count++);
        qc_draw_text(renderer, font, status_line, green, 16, win_h - 40);

        /* 2. Nakladka Quake Console na tym samym rendererze */
        qc_update(&console, 0.016f);
        qc_render(&console, renderer, font, win_w, win_h);

        SDL_RenderPresent(renderer);
        SDL_Delay(16);
    }

    SDL_StopTextInput();
    if (font) TTF_CloseFont(font);
    if (renderer) SDL_DestroyRenderer(renderer);
}
#endif
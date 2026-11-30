#ifndef DZIN_QUAKE_CONSOLE_H
#define DZIN_QUAKE_CONSOLE_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "dzin_io.h"
#include "dzin_term.h"

#ifndef LINE_LEN
#define LINE_LEN 256
#endif

#define DQC_MAX_LOG_LINES   256
#define DQC_INPUT_CAP       256
#define DQC_EDITOR_MAX_LINE 256
#define DQC_EDITOR_MAX_ROWS 256
/* W strukturze DzinQuakeConsole dodaj: */
static void dqc_draw_line_utf8(SDL_Renderer *renderer, TTF_Font *font, const char *src, SDL_Color color, int x, int y)
 {
    if (!renderer || !font || !src || src[0] == '\0') return;

    char safe[LINE_LEN];
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < sizeof(safe); i++) {
        unsigned char ch = (unsigned char)src[i];
        if (ch == '\t') {
            safe[j++] = ' ';
            if (j + 1 < sizeof(safe)) safe[j++] = ' ';
        } else if (ch >= 32 || ch >= 128) {
            safe[j++] = src[i];
        }
    }
    safe[j] = '\0';
    if (safe[0] == '\0') return;

    SDL_Surface *surf = TTF_RenderUTF8_Solid(font, safe, color);
    if (!surf) {
        surf = TTF_RenderText_Solid(font, safe, color);
    }
    if (!surf) return;

    SDL_Texture *tex = SDL_CreateTextureFromSurface(renderer, surf);
    if (tex) {
        SDL_Rect dst = { x, y, surf->w, surf->h };
        SDL_RenderCopy(renderer, tex, NULL, &dst);
        SDL_DestroyTexture(tex);
    }
    SDL_FreeSurface(surf);
}
typedef enum {
    DQC_MODE_CMD = 0,
    DQC_MODE_EDIT = 1
} DzinQuakeMode;

typedef struct {
    int is_open;
    int tilde_armed;
    float open_progress;   /* 0.0f = schowana, 1.0f = wysunieta */
    float anim_speed;

    DzinQuakeMode mode;
    int term_connected;

    char input_buf[DQC_INPUT_CAP];
    size_t input_len;

    char history[64][DQC_INPUT_CAP];
    int history_count;
    int history_pos;

    char logs[DQC_MAX_LOG_LINES][LINE_LEN];
    int log_count;
    int scroll_offset;
SDL_Rect close_rect;
    /* Prosty edytor tekstu w konsoli */
    char editor_path[256];
    char editor_lines[DQC_EDITOR_MAX_ROWS][DQC_EDITOR_MAX_LINE];
    int editor_line_count;
    int editor_cursor_row;
    int editor_scroll_row;
} DzinQuakeConsole;

static void dqc_push_log(DzinQuakeConsole *c, const char *msg) {
    if (!c || !msg || msg[0] == '\0') return;

    char clean[LINE_LEN];
    snprintf(clean, sizeof(clean), "%s", msg);
    size_t len = strlen(clean);
    while (len > 0 && (clean[len - 1] == '\n' || clean[len - 1] == '\r')) {
        clean[--len] = '\0';
    }
    if (len == 0) return;

    if (c->log_count < DQC_MAX_LOG_LINES) {
        snprintf(c->logs[c->log_count++], LINE_LEN, "%s", clean);
    } else {
        memmove(c->logs[0], c->logs[1], (size_t)(DQC_MAX_LOG_LINES - 1) * LINE_LEN);
        snprintf(c->logs[DQC_MAX_LOG_LINES - 1], LINE_LEN, "%s", clean);
    }
    c->scroll_offset = 0;
    push_to_global_output(clean);
}

static void dqc_print_term_prompt(DzinQuakeConsole *c) {
    char cwd[128];
    if (!getcwd(cwd, sizeof(cwd))) {
        snprintf(cwd, sizeof(cwd), "?");
    }
    char prompt[LINE_LEN];
    snprintf(prompt, sizeof(prompt), "[TERM %u:%s]> ", (unsigned)geteuid(), cwd);
    dqc_push_log(c, prompt);
}

static int dqc_editor_load(DzinQuakeConsole *c, const char *path) {
    if (!c || !path || path[0] == '\0') return -1;

    snprintf(c->editor_path, sizeof(c->editor_path), "%s", path);
    c->editor_line_count = 0;
    c->editor_cursor_row = 0;
    c->editor_scroll_row = 0;

    FILE *fp = fopen(path, "r");
    if (!fp) {
        c->editor_lines[0][0] = '\0';
        c->editor_line_count = 1;
        return 0;
    }

    char buf[DQC_EDITOR_MAX_LINE];
    while (fgets(buf, sizeof(buf), fp) != NULL && c->editor_line_count < DQC_EDITOR_MAX_ROWS) {
        buf[strcspn(buf, "\r\n")] = '\0';
        snprintf(c->editor_lines[c->editor_line_count++], DQC_EDITOR_MAX_LINE, "%s", buf);
    }
    fclose(fp);

    if (c->editor_line_count == 0) {
        c->editor_lines[0][0] = '\0';
        c->editor_line_count = 1;
    }
    return 0;
}

static int dqc_editor_save(DzinQuakeConsole *c) {
    if (!c || c->editor_path[0] == '\0') return -1;

    FILE *fp = fopen(c->editor_path, "w");
    if (!fp) return -1;

    for (int i = 0; i < c->editor_line_count; i++) {
        fprintf(fp, "%s\n", c->editor_lines[i]);
    }
    fclose(fp);
    return 0;
}

static void dqc_connect_term(DzinQuakeConsole *c) {
    if (!c) return;
    dzin_ensure_android_path();
    c->term_connected = 1;
    dqc_push_log(c, "[QUAKE] Polaczono z dzin_term (wpisz 'help', 'edit <plik>' lub '~' + Enter aby zamknac).");
    dqc_print_term_prompt(c);
}

static void dqc_toggle_open(DzinQuakeConsole *c) {
    if (!c) return;
    c->tilde_armed = 0;
    c->is_open = !c->is_open;
    if (c->is_open) {
        SDL_StartTextInput();
        if (!c->term_connected) {
            dqc_connect_term(c);
        }
    }
}

static void dqc_exec_cmd(DzinQuakeConsole *c, const char *cmd_raw) {
    if (!c || !cmd_raw) return;

    while (*cmd_raw == ' ' || *cmd_raw == '\t') cmd_raw++;
    if (*cmd_raw == '\0') {
        dqc_print_term_prompt(c);
        return;
    }

    if (c->history_count < 64) {
        snprintf(c->history[c->history_count++], DQC_INPUT_CAP, "%s", cmd_raw);
    } else {
        memmove(c->history[0], c->history[1], 63 * DQC_INPUT_CAP);
        snprintf(c->history[63], DQC_INPUT_CAP, "%s", cmd_raw);
    }
    c->history_pos = c->history_count;

    char echo_line[LINE_LEN];
    snprintf(echo_line, sizeof(echo_line), "$ %s", cmd_raw);
    dqc_push_log(c, echo_line);
/* W dqc_exec_cmd dodaj przed dzin_split_argv: */
if (strcmp(cmd_raw, "close") == 0) {
    c->is_open = 0;
    c->tilde_armed = 0;
    dqc_push_log(c, "[QUAKE] Zamknieto konsole.");
    return;
}
    /* Komendy edytora w konsoli */
    if (strcmp(cmd_raw, "edit") == 0 || strncmp(cmd_raw, "edit ", 5) == 0) {
        const char *target = (strncmp(cmd_raw, "edit ", 5) == 0) ? (cmd_raw + 5) : c->editor_path;
        while (*target == ' ' || *target == '\t') target++;
        if (*target == '\0') target = "note.txt";

        if (dqc_editor_load(c, target) == 0) {
            c->mode = DQC_MODE_EDIT;
            c->input_buf[0] = '\0';
            c->input_len = 0;
            snprintf(c->input_buf, sizeof(c->input_buf), "%s", c->editor_lines[c->editor_cursor_row]);
            c->input_len = strlen(c->input_buf);
            char msg[LINE_LEN];
            snprintf(msg, sizeof(msg), "[EDIT] Otwarto '%s' (%d linii). Enter=nowa linia, F2/q=wyjscie, :w=zapisz.",
                     c->editor_path, c->editor_line_count);
            dqc_push_log(c, msg);
        } else {
            dqc_push_log(c, "[EDIT] Blad otwarcia pliku.");
        }
        return;
    }

    if (strcmp(cmd_raw, "clear") == 0) {
        c->log_count = 0;
        dqc_print_term_prompt(c);
        return;
    }

    if (strcmp(cmd_raw, "exit") == 0) {
        c->is_open = 0;
        c->term_connected = 0;
        dqc_push_log(c, "[TERM] Rozlaczono z konsola Quake.");
        return;
    }

    /* Integracja z dzin_term.h */
    char line_copy[DZIN_TERM_LINE_CAP];
    snprintf(line_copy, sizeof(line_copy), "%s", cmd_raw);

    char *argv_term[DZIN_TERM_ARGV_CAP];
    int argc_term = dzin_split_argv(line_copy, argv_term, DZIN_TERM_ARGV_CAP);

    if (argc_term > 0) {
        dzin_ensure_android_path();
        int builtin_rc = dzin_exec_builtin(argc_term, argv_term);
        if (builtin_rc == 0) {
            if (strcmp(argv_term[0], "server") == 0 ||
                strcmp(argv_term[0], "press") == 0 ||
                strcmp(argv_term[0], "sip") == 0 ||
                strcmp(argv_term[0], "netstat") == 0 ||
                strcmp(argv_term[0], "fetch") == 0) {
                parse_and_learn_command(cmd_raw, "QUAKE-TERM", 1);
            } else {
                dzin_exec_external(argv_term);
            }
        }
    }

    dqc_print_term_prompt(c);
}

static void dqc_init(DzinQuakeConsole *c) {
    if (!c) return;
    memset(c, 0, sizeof(*c));
    c->anim_speed = 8.0f;
    c->mode = DQC_MODE_CMD;
    snprintf(c->editor_path, sizeof(c->editor_path), "note.txt");
    c->editor_line_count = 1;
}

static void dqc_update(DzinQuakeConsole *c, float dt) {
    if (!c) return;
    if (dt <= 0.0f || dt > 0.25f) dt = 0.016f;

    float target = c->is_open ? 1.0f : 0.0f;
    if (c->open_progress < target) {
        c->open_progress += c->anim_speed * dt;
        if (c->open_progress > target) c->open_progress = target;
    } else if (c->open_progress > target) {
        c->open_progress -= c->anim_speed * dt;
        if (c->open_progress < target) c->open_progress = target;
    }
}

/* Zwraca 1, jesli zdarzenie zostalo obsluzone przez konsole (i nie powinno isc dalej do gry) */
static int dqc_handle_event(DzinQuakeConsole *c, const SDL_Event *e) {
    if (!c || !e) return 0;
/* W dqc_handle_event (zaraz na poczatku, gdy konsola jest otwarta lub wysuwa sie): */
if (c->is_open || c->open_progress > 0.01f) {
        int win_w = 0, win_h = 0;
        SDL_Window *win = SDL_GetKeyboardFocus();
        if (!win) win = SDL_GL_GetCurrentWindow();
        if (win) SDL_GetWindowSize(win, &win_w, &win_h);
#ifdef OKNO_SZEROKOSC
        if (win_w <= 0) win_w = OKNO_SZEROKOSC;
#else
        if (win_w <= 0) win_w = 800;
#endif
#ifdef OKNO_WYSOKOSC
        if (win_h <= 0) win_h = OKNO_WYSOKOSC;
#else
        if (win_h <= 0) win_h = 600;
#endif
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
        if (SDL_PointInRect(&pt, &c->close_rect)) {
            c->is_open = 0;
            c->tilde_armed = 0;
            return 1;
        }
    }
}
    /* Gdy konsola jest zamknieta: wylapujemy sekwencje '~' + Enter */
    if (!c->is_open && c->open_progress <= 0.001f) {
        if (e->type == SDL_TEXTINPUT) {
            if (strcmp(e->text.text, "~") == 0) {
                c->tilde_armed = 1;
                return 1;
            }
            if (c->tilde_armed) {
                c->tilde_armed = 0;
            }
        } else if (e->type == SDL_KEYDOWN) {
            SDL_Keycode sym = e->key.keysym.sym;
            if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) {
                if (c->tilde_armed) {
                    dqc_toggle_open(c);
                    return 1;
                }
            } else if (sym != SDLK_LSHIFT && sym != SDLK_RSHIFT &&
                       sym != SDLK_LCTRL && sym != SDLK_RCTRL &&
                       sym != SDLK_LALT && sym != SDLK_RALT) {
                /* jesli nie jest to sam klawisz tyldy, rozbrajamy oczekiwanie na Enter */
                if (e->key.keysym.scancode != SDL_SCANCODE_GRAVE) {
                    c->tilde_armed = 0;
                }
            }
        }
        return 0;
    }

    /* Gdy konsola jest otwarta: przechwytujemy wejscie */
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode sym = e->key.keysym.sym;

        if (sym == SDLK_ESCAPE) {
            c->is_open = 0;
            c->tilde_armed = 0;
            return 1;
        }

        if (sym == SDLK_F2) {
            if (c->mode == DQC_MODE_CMD) {
                dqc_editor_load(c, c->editor_path);
                c->mode = DQC_MODE_EDIT;
                snprintf(c->input_buf, sizeof(c->input_buf), "%s", c->editor_lines[c->editor_cursor_row]);
                c->input_len = strlen(c->input_buf);
                dqc_push_log(c, "[EDIT] Tryb edytora aktywny (:w zapis, :q wyjscie).");
            } else {
                snprintf(c->editor_lines[c->editor_cursor_row], DQC_EDITOR_MAX_LINE, "%s", c->input_buf);
                c->mode = DQC_MODE_CMD;
                c->input_buf[0] = '\0';
                c->input_len = 0;
                dqc_push_log(c, "[CMD] Powrot do konsoli TERM.");
                dqc_print_term_prompt(c);
            }
            return 1;
        }

        if (sym == SDLK_BACKSPACE) {
            c->tilde_armed = 0;
            if (c->input_len > 0) {
                c->input_buf[--c->input_len] = '\0';
                if (c->mode == DQC_MODE_EDIT) {
                    snprintf(c->editor_lines[c->editor_cursor_row], DQC_EDITOR_MAX_LINE, "%s", c->input_buf);
                }
            }
            return 1;
        }

        if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) {
            /* Sekwencja '~' + Enter zamyka konsole */
            if (c->tilde_armed && c->input_len == 0) {
                dqc_toggle_open(c);
                return 1;
            }
            c->tilde_armed = 0;

            if (c->mode == DQC_MODE_EDIT) {
                /* Szybkie komendy zapisu/wyjscia w edytorze: :w, :q, :wq */
                if (strcmp(c->input_buf, ":w") == 0) {
                    snprintf(c->editor_lines[c->editor_cursor_row], DQC_EDITOR_MAX_LINE, "%s", "");
                    if (dqc_editor_save(c) == 0) {
                        dqc_push_log(c, "[EDIT] Zapisano plik.");
                    } else {
                        dqc_push_log(c, "[EDIT] Blad zapisu pliku.");
                    }
                    c->input_buf[0] = '\0';
                    c->input_len = 0;
                    return 1;
                }
                if (strcmp(c->input_buf, ":q") == 0) {
                    c->mode = DQC_MODE_CMD;
                    c->input_buf[0] = '\0';
                    c->input_len = 0;
                    dqc_push_log(c, "[EDIT] Zamknieto edytor.");
                    dqc_print_term_prompt(c);
                    return 1;
                }
                if (strcmp(c->input_buf, ":wq") == 0) {
                    snprintf(c->editor_lines[c->editor_cursor_row], DQC_EDITOR_MAX_LINE, "%s", "");
                    if (dqc_editor_save(c) == 0) {
                        dqc_push_log(c, "[EDIT] Zapisano i zamknieto edytor.");
                    }
                    c->mode = DQC_MODE_CMD;
                    c->input_buf[0] = '\0';
                    c->input_len = 0;
                    dqc_print_term_prompt(c);
                    return 1;
                }

                /* Zwykly Enter w edytorze: zatwierdza linie i wstawia nowa */
                snprintf(c->editor_lines[c->editor_cursor_row], DQC_EDITOR_MAX_LINE, "%s", c->input_buf);
                if (c->editor_line_count < DQC_EDITOR_MAX_ROWS) {
                    int insert_at = c->editor_cursor_row + 1;
                    if (insert_at < c->editor_line_count) {
                        memmove(c->editor_lines[insert_at + 1],
                                c->editor_lines[insert_at],
                                (size_t)(c->editor_line_count - insert_at) * DQC_EDITOR_MAX_LINE);
                    }
                    c->editor_lines[insert_at][0] = '\0';
                    c->editor_line_count++;
                    c->editor_cursor_row = insert_at;
                }
                c->input_buf[0] = '\0';
                c->input_len = 0;
                return 1;
            }

            /* Tryb CMD */
            c->input_buf[c->input_len] = '\0';
            dqc_exec_cmd(c, c->input_buf);
            c->input_buf[0] = '\0';
            c->input_len = 0;
            return 1;
        }

        if (sym == SDLK_UP) {
            c->tilde_armed = 0;
            if (c->mode == DQC_MODE_EDIT) {
                snprintf(c->editor_lines[c->editor_cursor_row], DQC_EDITOR_MAX_LINE, "%s", c->input_buf);
                if (c->editor_cursor_row > 0) {
                    c->editor_cursor_row--;
                    snprintf(c->input_buf, sizeof(c->input_buf), "%s", c->editor_lines[c->editor_cursor_row]);
                    c->input_len = strlen(c->input_buf);
                }
            } else if (c->history_count > 0 && c->history_pos > 0) {
                c->history_pos--;
                snprintf(c->input_buf, sizeof(c->input_buf), "%s", c->history[c->history_pos]);
                c->input_len = strlen(c->input_buf);
            }
            return 1;
        }

        if (sym == SDLK_DOWN) {
            c->tilde_armed = 0;
            if (c->mode == DQC_MODE_EDIT) {
                snprintf(c->editor_lines[c->editor_cursor_row], DQC_EDITOR_MAX_LINE, "%s", c->input_buf);
                if (c->editor_cursor_row + 1 < c->editor_line_count) {
                    c->editor_cursor_row++;
                    snprintf(c->input_buf, sizeof(c->input_buf), "%s", c->editor_lines[c->editor_cursor_row]);
                    c->input_len = strlen(c->input_buf);
                }
            } else if (c->history_pos < c->history_count) {
                c->history_pos++;
                if (c->history_pos == c->history_count) {
                    c->input_buf[0] = '\0';
                    c->input_len = 0;
                } else {
                    snprintf(c->input_buf, sizeof(c->input_buf), "%s", c->history[c->history_pos]);
                    c->input_len = strlen(c->input_buf);
                }
            }
            return 1;
        }

        if (sym == SDLK_PAGEUP) {
            c->scroll_offset += 5;
            return 1;
        }

        if (sym == SDLK_PAGEDOWN) {
            c->scroll_offset -= 5;
            if (c->scroll_offset < 0) c->scroll_offset = 0;
            return 1;
        }

        return 1;
    }

    if (e->type == SDL_TEXTINPUT) {
        if (strcmp(e->text.text, "~") == 0) {
            c->tilde_armed = 1;
        } else {
            c->tilde_armed = 0;
        }

        size_t add_len = strlen(e->text.text);
        if (add_len > 0 && c->input_len + add_len < DQC_INPUT_CAP - 1) {
            memcpy(c->input_buf + c->input_len, e->text.text, add_len);
            c->input_len += add_len;
            c->input_buf[c->input_len] = '\0';
            if (c->mode == DQC_MODE_EDIT) {
                snprintf(c->editor_lines[c->editor_cursor_row], DQC_EDITOR_MAX_LINE, "%s", c->input_buf);
            }
        }
        return 1;
    }

    return 0;
}

static void dqc_draw_red_text(SDL_Renderer *renderer, TTF_Font *font, const char *src, SDL_Color color, int x, int y) {
    if (!renderer || !font || !src || src[0] == '\0') return;

    char safe[LINE_LEN];
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < sizeof(safe); i++) {
        unsigned char ch = (unsigned char)src[i];
        if (ch == '\t') {
            safe[j++] = ' ';
            if (j + 1 < sizeof(safe)) safe[j++] = ' ';
        } else if (ch >= 32 || ch >= 128) {
            safe[j++] = src[i];
        }
    }
    safe[j] = '\0';
    if (safe[0] == '\0') return;

    SDL_Surface *surf = TTF_RenderUTF8_Solid(font, safe, color);
    if (!surf) {
        surf = TTF_RenderText_Solid(font, safe, color);
    }
    if (!surf) return;

    SDL_Texture *tex = SDL_CreateTextureFromSurface(renderer, surf);
    if (tex) {
        SDL_Rect dst = { x, y, surf->w, surf->h };
        SDL_RenderCopy(renderer, tex, NULL, &dst);
        SDL_DestroyTexture(tex);
    }
    SDL_FreeSurface(surf);
}
/*
static void dqc_render(DzinQuakeConsole *c, SDL_Renderer *renderer, TTF_Font *font, int win_w, int win_h) {
    if (!c || !renderer || c->open_progress <= 0.001f) return;
   if (!font) font = TTF_OpenFont("lazy.ttf", 18);
    int out_w = 0, out_h = 0;
    if (SDL_GetRendererOutputSize(renderer, &out_w, &out_h) == 0 && out_w > 0 && out_h > 0) {
        win_w = out_w;
        win_h = out_h;
    }

    int max_h = (int)(win_h * 0.58f);
    if (max_h < 220) max_h = 220;
    int cur_y = (int)(-max_h * (1.0f - c->open_progress));

    SDL_Rect overlay_rect = { 0, cur_y, win_w, max_h };
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 20, 4, 6, 255);
    SDL_RenderFillRect(renderer, &overlay_rect);

    float t_sec = (float)SDL_GetTicks() * 0.006f;
    float pulse = 0.5f + 0.5f * sinf(t_sec);
    Uint8 pulse_green = (Uint8)(20.0f + pulse * 45.0f);

    int inset = 6;
    SDL_Rect frame_rect = {
        inset,
        cur_y + inset,
        win_w - inset * 2,
        max_h - inset * 2
    };
    SDL_SetRenderDrawColor(renderer, 255, pulse_green, pulse_green, 255);
    SDL_RenderDrawRect(renderer, &frame_rect);

    int slide_offset = (int)((1.0f - c->open_progress) * 28.0f);
    int anim_wave = (int)(sinf(t_sec * 1.5f) * 4.0f);
    int pad = 10 + slide_offset + anim_wave;
    if (pad < 6) pad = 6;

    SDL_Rect anim_rect = {
        frame_rect.x + pad,
        frame_rect.y + pad,
        frame_rect.w - pad * 2,
        frame_rect.h - pad * 2
    };
    if (anim_rect.w > 20 && anim_rect.h > 20) {
        SDL_SetRenderDrawColor(renderer, 255, 35, 35, 255);
        SDL_RenderDrawRect(renderer, &anim_rect);
    }

    int top_bar_h = 34;
    SDL_Rect top_bar = {
        frame_rect.x + 2,
        frame_rect.y + 2,
        frame_rect.w - 4,
        top_bar_h
    };
    SDL_SetRenderDrawColor(renderer, 95, 10, 14, 255);
    SDL_RenderFillRect(renderer, &top_bar);
    SDL_SetRenderDrawColor(renderer, 255, 45, 45, 255);
    SDL_RenderDrawLine(renderer, top_bar.x, top_bar.y + top_bar.h, top_bar.x + top_bar.w, top_bar.y + top_bar.h);

    c->close_rect.w = 132;
    c->close_rect.h = 26;
    c->close_rect.x = frame_rect.x + frame_rect.w - c->close_rect.w - 6;
    c->close_rect.y = frame_rect.y + 6;

    SDL_SetRenderDrawColor(renderer, 165, 15, 20, 255);
    SDL_RenderFillRect(renderer, &c->close_rect);
    SDL_SetRenderDrawColor(renderer, 255, 80, 80, 255);
    SDL_RenderDrawRect(renderer, &c->close_rect);

    SDL_SetRenderDrawColor(renderer, 255, 30, 30, 255);
    SDL_Rect bottom_bar = { 0, cur_y + max_h - 3, win_w, 3 };
    SDL_RenderFillRect(renderer, &bottom_bar);

    if (!font) return;

    SDL_Rect clip = { frame_rect.x + 2, frame_rect.y + 2, frame_rect.w - 4, frame_rect.h - 4 };
    SDL_RenderSetClipRect(renderer, &clip);

    SDL_Color col_header = { 255, 90, 90, 255 };
    SDL_Color col_log    = { 255, 65, 65, 255 };
    SDL_Color col_edit   = { 255, 115, 95, 255 };
    SDL_Color col_active = { 255, 150, 130, 255 };
    SDL_Color col_close  = { 255, 210, 210, 255 };

    char title_buf[LINE_LEN];
    if (c->mode == DQC_MODE_EDIT) {
        snprintf(title_buf, sizeof(title_buf), "[CHOCHLIK EDIT: %s | %d/%d]",
                 c->editor_path, c->editor_cursor_row + 1, c->editor_line_count);
    } else {
        snprintf(title_buf, sizeof(title_buf), "[CHOCHLIK TERM | ~+Enter lub X]");
    }
    dqc_draw_red_text(renderer, font, title_buf, col_header, frame_rect.x + 12, frame_rect.y + 9);
    dqc_draw_red_text(renderer, font, "[X ZAMKNIJ]", col_close, c->close_rect.x + 10, c->close_rect.y + 4);

    int line_h = TTF_FontLineSkip(font);
    if (line_h <= 0) line_h = 20;

    int y = frame_rect.y + top_bar_h + 10;
    int bottom_limit = frame_rect.y + frame_rect.h - line_h - 18;

    if (c->mode == DQC_MODE_EDIT) {
        int max_rows = (bottom_limit - y) / line_h;
        if (max_rows < 1) max_rows = 1;

        int start_row = c->editor_cursor_row - max_rows + 1;
        if (start_row < 0) start_row = 0;

        for (int r = start_row; r < c->editor_line_count && y <= bottom_limit; r++) {
            char row_buf[LINE_LEN];
            const char *src = (r == c->editor_cursor_row) ? c->input_buf : c->editor_lines[r];
            snprintf(row_buf, sizeof(row_buf), "%3d %c %s",
                     r + 1,
                     (r == c->editor_cursor_row) ? '>' : '|',
                     src);
            SDL_Color row_col = (r == c->editor_cursor_row) ? col_active : col_edit;
            dqc_draw_red_text(renderer, font, row_buf, row_col, frame_rect.x + 12, y);
            y += line_h;
        }
    } else {
        int max_vis = (bottom_limit - y) / line_h;
        if (max_vis < 1) max_vis = 1;

        int end_idx = c->log_count - c->scroll_offset;
        if (end_idx > c->log_count) end_idx = c->log_count;
        if (end_idx < 0) end_idx = 0;

        int start_idx = end_idx - max_vis;
        if (start_idx < 0) start_idx = 0;

        for (int i = start_idx; i < end_idx && y <= bottom_limit; i++) {
            if (c->logs[i][0] == '\0') continue;
            dqc_draw_red_text(renderer, font, c->logs[i], col_log, frame_rect.x + 12, y);
            y += line_h;
        }
    }

    int input_y = frame_rect.y + frame_rect.h - line_h - 10;
    SDL_SetRenderDrawColor(renderer, 220, 30, 30, 255);
    SDL_RenderDrawLine(renderer, frame_rect.x + 8, input_y - 4, frame_rect.x + frame_rect.w - 8, input_y - 4);

    int blink_on = ((SDL_GetTicks() / 450) % 2) == 0;
    const char *prefix = (c->mode == DQC_MODE_EDIT) ? "EDIT> " : "TERM> ";
    char prompt_line[DQC_INPUT_CAP + 32];
    snprintf(prompt_line, sizeof(prompt_line), "%s%s%s", prefix, c->input_buf, blink_on ? "_" : " ");
    dqc_draw_red_text(renderer, font, prompt_line, col_active, frame_rect.x + 12, input_y);

    SDL_RenderSetClipRect(renderer, NULL);
    
  //  SDL_RenderPresent(stat->renderer);
}
*/
static void dqc_render(DzinQuakeConsole *c, SDL_Renderer *renderer, TTF_Font *font, int win_w, int win_h) {
    if (!c || !renderer || c->open_progress <= 0.001f) return;

    int max_h = (int)(win_h * 0.58f);
    if (max_h < 220) max_h = 220;
    int cur_y = (int)(-max_h * (1.0f - c->open_progress));
   if (!font) font = TTF_OpenFont("lazy.ttf", 18);
 
    SDL_Rect outer_panel = { 0, cur_y, win_w, max_h };
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 22, 4, 6, 240);
    SDL_RenderFillRect(renderer, &outer_panel);

    float t_sec = (float)SDL_GetTicks() * 0.006f;
    float pulse = 0.5f + 0.5f * sinf(t_sec);
    Uint8 pulse_alpha = (Uint8)(140.0f + pulse * 115.0f);
    Uint8 pulse_green = (Uint8)(20.0f + pulse * 45.0f);

    int inset = 6;
    SDL_Rect frame_rect = {
        inset,
        cur_y + inset,
        win_w - inset * 2,
        max_h - inset * 2
    };
    SDL_SetRenderDrawColor(renderer, 255, pulse_green, pulse_green, pulse_alpha);
    SDL_RenderDrawRect(renderer, &frame_rect);

    if (frame_rect.w > 12 && frame_rect.h > 12) {
        SDL_Rect outer_red = {
            frame_rect.x - 2,
            frame_rect.y - 2,
            frame_rect.w + 4,
            frame_rect.h + 4
        };
        SDL_SetRenderDrawColor(renderer, 210, 15, 15, (Uint8)(110.0f + pulse * 90.0f));
        SDL_RenderDrawRect(renderer, &outer_red);
    }


    int slide_offset = (int)((1.0f - c->open_progress) * 28.0f);
    int anim_wave = (int)(sinf(t_sec * 1.5f) * 4.0f);
    int pad = 10 + slide_offset + anim_wave;
    if (pad < 6) pad = 6;

    SDL_Rect anim_rect = {
        frame_rect.x + pad,
        frame_rect.y + pad,
        frame_rect.w - pad * 2,
        frame_rect.h - pad * 2
    };
    if (anim_rect.w > 20 && anim_rect.h > 20) {
        SDL_SetRenderDrawColor(renderer, 255, 35, 35, 95);
        SDL_RenderDrawRect(renderer, &anim_rect);
    }


    int top_bar_h = 34;
    SDL_Rect top_bar = {
        frame_rect.x + 2,
        frame_rect.y + 2,
        frame_rect.w - 4,
        top_bar_h
    };
    SDL_SetRenderDrawColor(renderer, 95, 10, 14, 220);
    SDL_RenderFillRect(renderer, &top_bar);
    SDL_SetRenderDrawColor(renderer, 255, 45, 45, 220);
    SDL_RenderDrawLine(renderer, top_bar.x, top_bar.y + top_bar.h, top_bar.x + top_bar.w, top_bar.y + top_bar.h);

    c->close_rect.w = 132;
    c->close_rect.h = 26;
    c->close_rect.x = frame_rect.x + frame_rect.w - c->close_rect.w - 6;
    c->close_rect.y = frame_rect.y + 6;

    SDL_SetRenderDrawColor(renderer, 165, 15, 20, 245);
    SDL_RenderFillRect(renderer, &c->close_rect);
    SDL_SetRenderDrawColor(renderer, 255, 80, 80, 255);
    SDL_RenderDrawRect(renderer, &c->close_rect);

    SDL_SetRenderDrawColor(renderer, 255, 30, 30, 255);
    SDL_Rect bottom_bar = { 0, cur_y + max_h - 3, win_w, 3 };
    SDL_RenderFillRect(renderer, &bottom_bar);

    if (!font) return;

    SDL_Rect clip = { frame_rect.x + 2, frame_rect.y + 2, frame_rect.w - 4, frame_rect.h - 4 };
    SDL_RenderSetClipRect(renderer, &clip);

    SDL_Color col_header = { 255, 90, 90, 255 };
    SDL_Color col_log    = { 255, 65, 65, 255 };
    SDL_Color col_edit   = { 255, 115, 95, 255 };
    SDL_Color col_active = { 255, 150, 130, 255 };
    SDL_Color col_close  = { 255, 210, 210, 255 };

    char title_buf[LINE_LEN];
    if (c->mode == DQC_MODE_EDIT) {
        snprintf(title_buf, sizeof(title_buf), "[CHOCHLIK EDIT: %s | %d/%d]",
                 c->editor_path, c->editor_cursor_row + 1, c->editor_line_count);
    } else {
        snprintf(title_buf, sizeof(title_buf), "[CHOCHLIK TERM | ~+Enter lub X]");
    }
    dqc_draw_red_text(renderer, font, title_buf, col_header, frame_rect.x + 12, frame_rect.y + 9);
    dqc_draw_red_text(renderer, font, "[X ZAMKNIJ]", col_close, c->close_rect.x + 10, c->close_rect.y + 4);

    int line_h = TTF_FontLineSkip(font);
    if (line_h <= 0) line_h = 20;

    int y = frame_rect.y + top_bar_h + 10;
    int bottom_limit = frame_rect.y + frame_rect.h - line_h - 18;

    if (c->mode == DQC_MODE_EDIT) {
        int max_rows = (bottom_limit - y) / line_h;
        if (max_rows < 1) max_rows = 1;

        int start_row = c->editor_cursor_row - max_rows + 1;
        if (start_row < 0) start_row = 0;

        for (int r = start_row; r < c->editor_line_count && y <= bottom_limit; r++) {
            char row_buf[LINE_LEN];
            const char *src = (r == c->editor_cursor_row) ? c->input_buf : c->editor_lines[r];
            snprintf(row_buf, sizeof(row_buf), "%3d %c %s",
                     r + 1,
                     (r == c->editor_cursor_row) ? '>' : '|',
                     src);
            SDL_Color row_col = (r == c->editor_cursor_row) ? col_active : col_edit;
            dqc_draw_red_text(renderer, font, row_buf, row_col, frame_rect.x + 12, y);
            y += line_h;
        }
    } else {
        int max_vis = (bottom_limit - y) / line_h;
        if (max_vis < 1) max_vis = 1;

        int end_idx = c->log_count - c->scroll_offset;
        if (end_idx > c->log_count) end_idx = c->log_count;
        if (end_idx < 0) end_idx = 0;

        int start_idx = end_idx - max_vis;
        if (start_idx < 0) start_idx = 0;

        for (int i = start_idx; i < end_idx && y <= bottom_limit; i++) {
            if (c->logs[i][0] == '\0') continue;
            dqc_draw_red_text(renderer, font, c->logs[i], col_log, frame_rect.x + 12, y);
            y += line_h;
        }
    }

    int input_y = frame_rect.y + frame_rect.h - line_h - 10;
    SDL_SetRenderDrawColor(renderer, 220, 30, 30, 220);
    SDL_RenderDrawLine(renderer, frame_rect.x + 8, input_y - 4, frame_rect.x + frame_rect.w - 8, input_y - 4);

    int blink_on = ((SDL_GetTicks() / 450) % 2) == 0;
    const char *prefix = (c->mode == DQC_MODE_EDIT) ? "EDIT> " : "TERM> ";
    char prompt_line[DQC_INPUT_CAP + 32];
    snprintf(prompt_line, sizeof(prompt_line), "%s%s%s", prefix, c->input_buf, blink_on ? "_" : " ");
    dqc_draw_red_text(renderer, font, prompt_line, col_active, frame_rect.x + 12, input_y);
    SDL_RenderSetClipRect(renderer, NULL);
    
     SDL_RenderPresent(renderer);
}

#endif /* DZIN_QUAKE_CONSOLE_H */
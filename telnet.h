#ifndef TELNET_H
#define TELNET_H
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netdb.h>
#include <stdint.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#define TS_MAX_LOGS  160
#define TS_LINE_CAP  256
#define TS_INPUT_CAP 256

typedef struct {
    int is_open;
    int tilde_armed;
    float open_progress;
    float anim_speed;

    char input_buf[TS_INPUT_CAP];
    size_t input_len;

    char logs[TS_MAX_LOGS][TS_LINE_CAP];
    int log_count;

    int sock_fd;
    int connected;
    int running;
    char host[128];
    char port_str[16];

    pthread_t recv_thread;
    pthread_mutex_t lock;

    SDL_Rect btn_close_rect;
    SDL_Rect btn_disc_rect;
} TelnetSdlConsole;

static void ts_log(TelnetSdlConsole *c, const char *msg) {
    if (!c || !msg || msg[0] == '\0') return;
    pthread_mutex_lock(&c->lock);
    if (c->log_count < TS_MAX_LOGS) {
        snprintf(c->logs[c->log_count++], TS_LINE_CAP, "%s", msg);
    } else {
        memmove(c->logs[0], c->logs[1], (size_t)(TS_MAX_LOGS - 1) * TS_LINE_CAP);
        snprintf(c->logs[TS_MAX_LOGS - 1], TS_LINE_CAP, "%s", msg);
    }
    pthread_mutex_unlock(&c->lock);
}

static void ts_disconnect(TelnetSdlConsole *c) {
    if (!c) return;
    pthread_mutex_lock(&c->lock);
    int was_connected = c->connected;
    int fd = c->sock_fd;
    c->connected = 0;
    c->running = 0;
    c->sock_fd = -1;
    pthread_mutex_unlock(&c->lock);

    if (fd >= 0) {
        shutdown(fd, SHUT_RDWR);
        close(fd);
    }
    if (was_connected) {
        pthread_join(c->recv_thread, NULL);
        ts_log(c, "[TELNET] Rozlaczono.");
    }
}

static void ts_handle_iac(int sock_fd, unsigned char cmd, unsigned char opt) {
    unsigned char reply[3];
    reply[0] = 0xFF;
    if (cmd == 0xFD) {
        reply[1] = 0xFC;
        reply[2] = opt;
        send(sock_fd, reply, 3, 0);
    } else if (cmd == 0xFB) {
        reply[1] = 0xFE;
        reply[2] = opt;
        send(sock_fd, reply, 3, 0);
    }
}

static void *ts_recv_thread(void *arg) {
    TelnetSdlConsole *c = (TelnetSdlConsole *)arg;
    unsigned char buf[512];
    char line[TS_LINE_CAP];
    size_t len = 0;

    while (1) {
        pthread_mutex_lock(&c->lock);
        int active = c->connected && c->running;
        int fd = c->sock_fd;
        pthread_mutex_unlock(&c->lock);

        if (!active || fd < 0) break;

        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;

        for (ssize_t i = 0; i < n; i++) {
            unsigned char b = buf[i];
            if (b == 0xFF && i + 2 < n) {
                ts_handle_iac(fd, buf[i + 1], buf[i + 2]);
                i += 2;
                continue;
            }
            if (b == '\r') continue;
            if (b == '\n' || len >= TS_LINE_CAP - 1) {
                line[len] = '\0';
                if (len > 0) {
                    char tagged[TS_LINE_CAP];
                    snprintf(tagged, sizeof(tagged), "<< %s", line);
                    ts_log(c, tagged);
                }
                len = 0;
            } else if (b >= 32 || b == '\t') {
                line[len++] = (char)b;
            }
        }
    }

    if (len > 0) {
        line[len] = '\0';
        ts_log(c, line);
    }

    pthread_mutex_lock(&c->lock);
    if (c->sock_fd >= 0) {
        close(c->sock_fd);
        c->sock_fd = -1;
    }
    c->connected = 0;
    c->running = 0;
    pthread_mutex_unlock(&c->lock);

    ts_log(c, "[TELNET] Sesja zakonczona.");
    return NULL;
}

static int ts_connect(TelnetSdlConsole *c, const char *host, const char *port_str) {
    ts_disconnect(c);

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res) {
        ts_log(c, "[TELNET] Blad rozwiazywania hosta.");
        return -1;
    }

    int sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock < 0 || connect(sock, res->ai_addr, res->ai_addrlen) < 0) {
        if (sock >= 0) close(sock);
        freeaddrinfo(res);
        ts_log(c, "[TELNET] Blad polaczenia TCP.");
        return -1;
    }
    freeaddrinfo(res);

    pthread_mutex_lock(&c->lock);
    snprintf(c->host, sizeof(c->host), "%s", host);
    snprintf(c->port_str, sizeof(c->port_str), "%s", port_str);
    c->sock_fd = sock;
    c->connected = 1;
    c->running = 1;
    pthread_mutex_unlock(&c->lock);

    char msg[TS_LINE_CAP];
    snprintf(msg, sizeof(msg), "[TELNET] Polaczono z %s:%s", host, port_str);
    ts_log(c, msg);

    if (pthread_create(&c->recv_thread, NULL, ts_recv_thread, c) != 0) {
        ts_disconnect(c);
        ts_log(c, "[TELNET] Blad tworzenia watku odbioru.");
        return -1;
    }
    return 0;
}

static void ts_send_line(TelnetSdlConsole *c, const char *line) {
    if (!c || !line) return;
    pthread_mutex_lock(&c->lock);
    int ok = c->connected && (c->sock_fd >= 0);
    int fd = c->sock_fd;
    pthread_mutex_unlock(&c->lock);

    if (!ok) {
        ts_log(c, "[TELNET] Brak polaczenia. Wpisz: connect <host> [port]");
        return;
    }

    char out[TS_LINE_CAP];
    snprintf(out, sizeof(out), ">> %s", line);
    ts_log(c, out);

    send(fd, line, strlen(line), 0);
    send(fd, "\r\n", 2, 0);
}

static void ts_init(TelnetSdlConsole *c) {
    memset(c, 0, sizeof(*c));
    c->is_open = 0;
    c->open_progress = 0.0f;
    c->anim_speed = 6.0f;
    c->sock_fd = -1;
    snprintf(c->port_str, sizeof(c->port_str), "23");
    pthread_mutex_init(&c->lock, NULL);

    ts_log(c, "[TELNET SDL2] Gotowy.");
    ts_log(c, "Komendy: connect <host> [port], disc, clear, close");
}

static void ts_destroy(TelnetSdlConsole *c) {
    if (!c) return;
    ts_disconnect(c);
    pthread_mutex_destroy(&c->lock);
}

static void ts_exec_cmd(TelnetSdlConsole *c, const char *raw) {
    if (!c || !raw) return;
    const char *p = raw;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0') return;

    if (strcmp(p, "clear") == 0) {
        pthread_mutex_lock(&c->lock);
        c->log_count = 0;
        pthread_mutex_unlock(&c->lock);
        return;
    }
    if (strcmp(p, "close") == 0 || strcmp(p, "exit") == 0) {
        c->is_open = 0;
        c->tilde_armed = 0;
        return;
    }
    if (strcmp(p, "disc") == 0 || strcmp(p, "disconnect") == 0) {
        ts_disconnect(c);
        return;
    }
    if (strncmp(p, "connect ", 8) == 0 || strncmp(p, "telnet ", 7) == 0) {
        char host[128] = {0};
        char port_s[16] = "23";
        const char *args = (strncmp(p, "connect ", 8) == 0) ? (p + 8) : (p + 7);
        if (sscanf(args, "%127s %15s", host, port_s) >= 1 && host[0] != '\0') {
            ts_connect(c, host, port_s);
        } else {
            ts_log(c, "Uzycie: connect <host> [port]");
        }
        return;
    }

    ts_send_line(c, p);
}

static void ts_draw_text(SDL_Renderer *renderer, TTF_Font *font, const char *text, SDL_Color color, int x, int y) {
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

static int ts_handle_event(TelnetSdlConsole *c, const SDL_Event *e, int win_w, int win_h) {
    if (!c || !e) return 0;

    int px = -1, py = -1;
    if (e->type == SDL_MOUSEBUTTONDOWN) {
        px = e->button.x;
        py = e->button.y;
    } else if (e->type == SDL_FINGERDOWN) {
        px = (int)(e->tfinger.x * (float)win_w);
        py = (int)(e->tfinger.y * (float)win_h);
    }

    int console_visible = (c->is_open || c->open_progress > 0.01f);

    if (px >= 0 && py >= 0 && console_visible) {
        SDL_Point pt = { px, py };
        SDL_StartTextInput();

        if (SDL_PointInRect(&pt, &c->btn_close_rect)) {
            c->is_open = 0;
            c->tilde_armed = 0;
            return 1;
        }

        if (SDL_PointInRect(&pt, &c->btn_disc_rect)) {
            ts_disconnect(c);
            return 1;
        }
    }

    if (!c->is_open && c->open_progress <= 0.01f) {
        if (e->type == SDL_TEXTINPUT) {
            if (strcmp(e->text.text, "∆") == 0) {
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
            return 1;
        }

        if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) {
            if (c->tilde_armed && c->input_len == 0) {
                c->is_open = 0;
                c->tilde_armed = 0;
                return 1;
            }
            c->tilde_armed = 0;
            c->input_buf[c->input_len] = '\0';
            ts_exec_cmd(c, c->input_buf);
            c->input_buf[0] = '\0';
            c->input_len = 0;
            return 1;
        }

        return 1;
    }

    if (e->type == SDL_TEXTINPUT) {
        c->tilde_armed = (strcmp(e->text.text, "~") == 0) ? 1 : 0;
        size_t add = strlen(e->text.text);
        if (add > 0 && c->input_len + add < TS_INPUT_CAP - 1) {
            memcpy(c->input_buf + c->input_len, e->text.text, add);
            c->input_len += add;
            c->input_buf[c->input_len] = '\0';
        }
        return 1;
    }

    return 0;
}

static void ts_update(TelnetSdlConsole *c, float dt) {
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

static void ts_render(TelnetSdlConsole *c, SDL_Renderer *renderer, TTF_Font *font, int win_w, int win_h) {
    if (!c || !renderer || (!c->is_open && c->open_progress <= 0.001f)) return;

    SDL_Color white_text = { 255, 255, 255, 255 };

    int max_h = (int)(win_h * 0.60f);
    if (max_h < 240) max_h = 240;
    int cur_y = (int)(-max_h * (1.0f - c->open_progress));

    SDL_Rect overlay = { 0, cur_y, win_w, max_h };
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 20, 4, 6, 255);
    SDL_RenderFillRect(renderer, &overlay);

    SDL_Rect frame = { 6, cur_y + 6, win_w - 12, max_h - 12 };
    SDL_SetRenderDrawColor(renderer, 255, 45, 45, 255);
    SDL_RenderDrawRect(renderer, &frame);

    int pad = 10;
    SDL_Rect anim_rect = { frame.x + pad, frame.y + pad, frame.w - pad * 2, frame.h - pad * 2 };
    if (anim_rect.w > 20 && anim_rect.h > 20) {
        SDL_SetRenderDrawColor(renderer, 220, 25, 25, 255);
        SDL_RenderDrawRect(renderer, &anim_rect);
    }

    int bar_h = 36;
    SDL_Rect top_bar = { frame.x + 2, frame.y + 2, frame.w - 4, bar_h };
    SDL_SetRenderDrawColor(renderer, 95, 10, 14, 255);
    SDL_RenderFillRect(renderer, &top_bar);

    c->btn_close_rect = (SDL_Rect){ frame.x + frame.w - 110, frame.y + 6, 102, 28 };
    c->btn_disc_rect  = (SDL_Rect){ c->btn_close_rect.x - 106, frame.y + 6, 98, 28 };

    SDL_SetRenderDrawColor(renderer, 165, 15, 20, 255);
    SDL_RenderFillRect(renderer, &c->btn_close_rect);
    SDL_SetRenderDrawColor(renderer, 255, 80, 80, 255);
    SDL_RenderDrawRect(renderer, &c->btn_close_rect);
    ts_draw_text(renderer, font, "[X ZAMKNIJ]", white_text, c->btn_close_rect.x + 6, c->btn_close_rect.y + 5);

    SDL_SetRenderDrawColor(renderer, 120, 15, 20, 255);
    SDL_RenderFillRect(renderer, &c->btn_disc_rect);
    SDL_SetRenderDrawColor(renderer, 255, 70, 70, 255);
    SDL_RenderDrawRect(renderer, &c->btn_disc_rect);
    ts_draw_text(renderer, font, "[ROZLACZ]", white_text, c->btn_disc_rect.x + 8, c->btn_disc_rect.y + 5);

    pthread_mutex_lock(&c->lock);
    int is_conn = c->connected;
    char hdr_host[128];
    char hdr_port[16];
    snprintf(hdr_host, sizeof(hdr_host), "%s", c->host);
    snprintf(hdr_port, sizeof(hdr_port), "%s", c->port_str);
    int count = c->log_count;
    pthread_mutex_unlock(&c->lock);

    char header[TS_LINE_CAP];
    if (is_conn) {
        snprintf(header, sizeof(header), "TELNET [%s:%s]", hdr_host, hdr_port);
    } else {
        snprintf(header, sizeof(header), "TELNET [OFFLINE]");
    }
    ts_draw_text(renderer, font, header, white_text, frame.x + 10, frame.y + 10);

    int line_h = font ? TTF_FontLineSkip(font) : 20;
    if (line_h <= 0) line_h = 20;
    int y = frame.y + bar_h + 10;
    int bottom_limit = frame.y + frame.h - line_h - 18;
    int max_vis = (bottom_limit - y) / line_h;
    if (max_vis < 1) max_vis = 1;

    int start = count - max_vis;
    if (start < 0) start = 0;

    pthread_mutex_lock(&c->lock);
    for (int i = start; i < c->log_count && y <= bottom_limit; i++) {
        ts_draw_text(renderer, font, c->logs[i], white_text, frame.x + 12, y);
        y += line_h;
    }
    pthread_mutex_unlock(&c->lock);

    int input_y = frame.y + frame.h - line_h - 10;
    SDL_SetRenderDrawColor(renderer, 220, 30, 30, 255);
    SDL_RenderDrawLine(renderer, frame.x + 8, input_y - 4, frame.x + frame.w - 8, input_y - 4);

    char prompt[TS_INPUT_CAP + 32];
    int blink = ((SDL_GetTicks() / 450) % 2) == 0;
    snprintf(prompt, sizeof(prompt), "TELNET> %s%s", c->input_buf, blink ? "_" : " ");
    ts_draw_text(renderer, font, prompt, white_text, frame.x + 12, input_y);
}
#endif
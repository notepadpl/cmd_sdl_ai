#ifndef TELNET_SRV_SDL_H
#define TELNET_SRV_SDL_H
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#ifndef TS_MAX_LOGS
#define TS_MAX_LOGS  160
#endif
#ifndef TS_LINE_CAP
#define TS_LINE_CAP  256
#endif
#ifndef TS_INPUT_CAP
#define TS_INPUT_CAP 256
#endif

#define SRV_DEFAULT_IP   "127.0.0.1"
#define SRV_DEFAULT_PORT 2323

#define SRV_TELNET_IAC   255
#define SRV_TELNET_DONT  254
#define SRV_TELNET_DO    253
#define SRV_TELNET_WONT  252
#define SRV_TELNET_WILL  251
#define SRV_TELNET_SB    250
#define SRV_TELNET_SE    240

typedef struct {
    int is_open;
    float open_progress;
    float anim_speed;

    char input_buf[TS_INPUT_CAP];
    size_t input_len;

    char logs[TS_MAX_LOGS][TS_LINE_CAP];
    int log_count;

    int srv_fd;
    int listening;
    int thread_active;
    char bind_ip[64];
    int bind_port;

    pthread_t srv_thread;
    pthread_mutex_t lock;

    SDL_Rect btn_close_rect;
    SDL_Rect btn_toggle_rect;
} TelnetSrvSdlConsole;

static void srv_sdl_log(TelnetSrvSdlConsole *s, const char *msg) {
    if (!s || !msg || msg[0] == '\0') return;
    pthread_mutex_lock(&s->lock);
    if (s->log_count < TS_MAX_LOGS) {
        snprintf(s->logs[s->log_count++], TS_LINE_CAP, "%s", msg);
    } else {
        memmove(s->logs[0], s->logs[1], (size_t)(TS_MAX_LOGS - 1) * TS_LINE_CAP);
        snprintf(s->logs[TS_MAX_LOGS - 1], TS_LINE_CAP, "%s", msg);
    }
    pthread_mutex_unlock(&s->lock);
}

static int srv_sdl_try_handle_spell_sh(TelnetSrvSdlConsole *s, int sock_fd, const char *raw_line) {
    if (sock_fd < 0 || !raw_line) return 0;

    while (*raw_line == ' ' || *raw_line == '\t') raw_line++;
    if (strncmp(raw_line, "%sh ", 4) != 0) return 0;

    const char *cmd = raw_line + 4;
    while (*cmd == ' ' || *cmd == '\t') cmd++;
    if (*cmd == '\0') {
        const char *empty_msg = "[%sh] pusta komenda\r\n";
        send(sock_fd, empty_msg, strlen(empty_msg), 0);
        return 1;
    }

    int pfd[2];
    if (pipe(pfd) != 0) {
        const char *err_msg = "[%sh] blad pipe\r\n";
        send(sock_fd, err_msg, strlen(err_msg), 0);
        return 1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        const char *err_msg = "[%sh] blad fork\r\n";
        send(sock_fd, err_msg, strlen(err_msg), 0);
        return 1;
    }

    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[1]);
        execl("/system/bin/sh", "sh", "-c", cmd, (char *)NULL);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }

    close(pfd[1]);
    char buf[512];
    ssize_t n;
    while ((n = read(pfd[0], buf, sizeof(buf) - 1)) > 0) {
        buf[n] = '\0';
        size_t sent = 0;
        while (sent < (size_t)n) {
            ssize_t w = send(sock_fd, buf + sent, (size_t)n - sent, 0);
            if (w <= 0) break;
            sent += (size_t)w;
        }
        if (s) {
            char line_out[TS_LINE_CAP];
            snprintf(line_out, sizeof(line_out), "[SH OUT] %s", buf);
            char *nl = strpbrk(line_out, "\r\n");
            if (nl) *nl = '\0';
            srv_sdl_log(s, line_out);
        }
    }
    close(pfd[0]);

    int status = 0;
    waitpid(pid, &status, 0);

    const char *end_msg = "\r\n";
    send(sock_fd, end_msg, strlen(end_msg), 0);
    return 1;
}

static int srv_sdl_read_line(int fd, char *out, size_t cap) {
    size_t pos = 0;
    out[0] = '\0';

    while (pos + 1 < cap) {
        unsigned char ch = 0;
        ssize_t n = recv(fd, &ch, 1, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return (pos > 0) ? 1 : 0;
        }

        if (ch == SRV_TELNET_IAC) {
            unsigned char cmd = 0;
            if (recv(fd, &cmd, 1, 0) <= 0) return 0;
            if (cmd == SRV_TELNET_WILL || cmd == SRV_TELNET_WONT ||
                cmd == SRV_TELNET_DO   || cmd == SRV_TELNET_DONT) {
                unsigned char opt = 0;
                if (recv(fd, &opt, 1, 0) <= 0) return 0;
                unsigned char resp[3];
                resp[0] = SRV_TELNET_IAC;
                resp[1] = (cmd == SRV_TELNET_DO || cmd == SRV_TELNET_DONT)
                            ? SRV_TELNET_WONT : SRV_TELNET_DONT;
                resp[2] = opt;
                send(fd, resp, 3, 0);
            } else if (cmd == SRV_TELNET_SB) {
                unsigned char b = 0, prev = 0;
                while (recv(fd, &b, 1, 0) > 0) {
                    if (prev == SRV_TELNET_IAC && b == SRV_TELNET_SE) break;
                    prev = b;
                }
            }
            continue;
        }

        if (ch == '\n') break;
        if (ch == '\r') continue;
        if (ch == 0x08 || ch == 0x7f) {
            if (pos > 0) pos--;
            continue;
        }
        if (ch >= 32 && ch < 127) {
            out[pos++] = (char)ch;
        }
    }

    out[pos] = '\0';
    return 1;
}

static void *srv_sdl_accept_thread(void *arg) {
    TelnetSrvSdlConsole *s = (TelnetSrvSdlConsole *)arg;
    signal(SIGPIPE, SIG_IGN);

    while (1) {
        pthread_mutex_lock(&s->lock);
        int active = s->listening;
        int srv_fd = s->srv_fd;
        pthread_mutex_unlock(&s->lock);

        if (!active || srv_fd < 0) break;

        int cli_fd = accept(srv_fd, NULL, NULL);
        if (cli_fd < 0) {
            if (errno == EINTR) continue;
            break;
        }

        srv_sdl_log(s, "[SRV] Polaczono klienta");

        char line[TS_LINE_CAP];
        while (srv_sdl_read_line(cli_fd, line, sizeof(line)) > 0) {
            pthread_mutex_lock(&s->lock);
            int still_on = s->listening;
            pthread_mutex_unlock(&s->lock);
            if (!still_on) break;

            char rx_msg[TS_LINE_CAP];
            snprintf(rx_msg, sizeof(rx_msg), "[SRV RX] %s", line);
            srv_sdl_log(s, rx_msg);

            if (strcmp(line, "quit") == 0) {
                break;
            }
            if (!srv_sdl_try_handle_spell_sh(s, cli_fd, line)) {
                const char *msg = "[server_sh] uzyj: %sh <komenda>\r\n";
                send(cli_fd, msg, strlen(msg), 0);
            }
        }

        close(cli_fd);
        srv_sdl_log(s, "[SRV] Zamknieto sesje klienta");
    }

    pthread_mutex_lock(&s->lock);
    if (s->srv_fd >= 0) {
        close(s->srv_fd);
        s->srv_fd = -1;
    }
    s->listening = 0;
    pthread_mutex_unlock(&s->lock);

    srv_sdl_log(s, "[SRV] Nasluch zatrzymany.");
    return NULL;
}

static int srv_sdl_stop(TelnetSrvSdlConsole *s) {
    if (!s) return 0;
    pthread_mutex_lock(&s->lock);
    int was_active = s->thread_active;
    int fd = s->srv_fd;
    s->listening = 0;
    s->srv_fd = -1;
    pthread_mutex_unlock(&s->lock);

    if (fd >= 0) {
        shutdown(fd, SHUT_RDWR);
        close(fd);
    }
    if (was_active) {
        pthread_join(s->srv_thread, NULL);
        pthread_mutex_lock(&s->lock);
        s->thread_active = 0;
        pthread_mutex_unlock(&s->lock);
    }
    return 0;
}

static int srv_sdl_start(TelnetSrvSdlConsole *s, const char *ip, int port) {
    if (!s) return -1;
    srv_sdl_stop(s);

    const char *use_ip = (ip && ip[0] != '\0') ? ip : SRV_DEFAULT_IP;
    int use_port = (port > 0 && port <= 65535) ? port : SRV_DEFAULT_PORT;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        srv_sdl_log(s, "[SRV] Blad socket().");
        return -1;
    }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)use_port);
    if (inet_pton(AF_INET, use_ip, &addr.sin_addr) != 1) {
        close(fd);
        srv_sdl_log(s, "[SRV] Bledny adres IP.");
        return -1;
    }

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(fd, 8) < 0) {
        close(fd);
        srv_sdl_log(s, "[SRV] Blad bind/listen (port zajety?).");
        return -1;
    }

    pthread_mutex_lock(&s->lock);
    snprintf(s->bind_ip, sizeof(s->bind_ip), "%s", use_ip);
    s->bind_port = use_port;
    s->srv_fd = fd;
    s->listening = 1;
    s->thread_active = 0;
    pthread_mutex_unlock(&s->lock);

    if (pthread_create(&s->srv_thread, NULL, srv_sdl_accept_thread, s) != 0) {
        pthread_mutex_lock(&s->lock);
        s->listening = 0;
        s->srv_fd = -1;
        pthread_mutex_unlock(&s->lock);
        close(fd);
        srv_sdl_log(s, "[SRV] Blad pthread_create.");
        return -1;
    }

    pthread_mutex_lock(&s->lock);
    s->thread_active = 1;
    pthread_mutex_unlock(&s->lock);

    char msg[TS_LINE_CAP];
    snprintf(msg, sizeof(msg), "[SRV] Nasluch na %s:%d", use_ip, use_port);
    srv_sdl_log(s, msg);
    return 0;
}

static void srv_sdl_init(TelnetSrvSdlConsole *s) {
    memset(s, 0, sizeof(*s));
    s->is_open = 0;
    s->open_progress = 0.0f;
    s->anim_speed = 6.0f;
    s->srv_fd = -1;
    snprintf(s->bind_ip, sizeof(s->bind_ip), "%s", SRV_DEFAULT_IP);
    s->bind_port = SRV_DEFAULT_PORT;
    pthread_mutex_init(&s->lock, NULL);

    srv_sdl_log(s, "[SRV SDL2] Gotowy.");
    srv_sdl_log(s, "Komendy: start [port], stop, clear, close");
}

static void srv_sdl_destroy(TelnetSrvSdlConsole *s) {
    if (!s) return;
    srv_sdl_stop(s);
    pthread_mutex_destroy(&s->lock);
}

static void srv_sdl_exec_cmd(TelnetSrvSdlConsole *s, const char *raw) {
    if (!s || !raw) return;
    const char *p = raw;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0') return;

    if (strcmp(p, "clear") == 0) {
        pthread_mutex_lock(&s->lock);
        s->log_count = 0;
        pthread_mutex_unlock(&s->lock);
        return;
    }
    if (strcmp(p, "close") == 0 || strcmp(p, "exit") == 0) {
        s->is_open = 0;
        return;
    }
    if (strcmp(p, "stop") == 0) {
        srv_sdl_stop(s);
        return;
    }
    if (strncmp(p, "start", 5) == 0 || strncmp(p, "run", 3) == 0) {
        const char *args = (strncmp(p, "start", 5) == 0) ? (p + 5) : (p + 3);
        int prt = SRV_DEFAULT_PORT;
        if (sscanf(args, "%d", &prt) == 1 && prt > 0 && prt <= 65535) {
            srv_sdl_start(s, s->bind_ip, prt);
        } else {
            srv_sdl_start(s, s->bind_ip, s->bind_port);
        }
        return;
    }

    srv_sdl_log(s, "[SRV] Komendy: run [port], start [port], stop, clear, close");
}
static void srv_sdl_draw_text(SDL_Renderer *renderer, TTF_Font *font, const char *text, SDL_Color color, int x, int y) {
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
static int srv_sdl_handle_event(TelnetSrvSdlConsole *s, const SDL_Event *e, int win_w, int win_h) {
    if (!s || !e) return 0;

    int px = -1, py = -1;
    if (e->type == SDL_MOUSEBUTTONDOWN) {
        px = e->button.x;
        py = e->button.y;
    } else if (e->type == SDL_FINGERDOWN) {
        px = (int)(e->tfinger.x * (float)win_w);
        py = (int)(e->tfinger.y * (float)win_h);
    }

    int visible = (s->is_open || s->open_progress > 0.01f);
    if (px >= 0 && py >= 0 && visible) {
        SDL_Point pt = { px, py };
        SDL_StartTextInput();

        if (SDL_PointInRect(&pt, &s->btn_close_rect)) {
            s->is_open = 0;
            return 1;
        }
        if (SDL_PointInRect(&pt, &s->btn_toggle_rect)) {
            pthread_mutex_lock(&s->lock);
            int is_on = s->listening;
            pthread_mutex_unlock(&s->lock);
            if (is_on) {
                srv_sdl_stop(s);
            } else {
                srv_sdl_start(s, s->bind_ip, s->bind_port);
            }
            return 1;
        }
    }

    /* 1. Otwieranie zamknietej konsoli: wpisz '%' i nacisnij Enter */
    if (!visible) {
        static int pct_armed = 0;
        if (e->type == SDL_TEXTINPUT) {
            if (strcmp(e->text.text, "%") == 0) {
                pct_armed = 1;
                return 1;
            }
            pct_armed = 0;
        } else if (e->type == SDL_KEYDOWN) {
            SDL_Keycode sym = e->key.keysym.sym;
            if ((sym == SDLK_RETURN || sym == SDLK_KP_ENTER) && pct_armed) {
                s->is_open = 1;
                pct_armed = 0;
                SDL_StartTextInput();
                return 1;
            }
            if (sym != SDLK_LSHIFT && sym != SDLK_RSHIFT) {
                pct_armed = 0;
            }
        }
        return 0;
    }

    /* 2. Obsluga klawiszy i wpisywania tekstu gdy konsola jest otwarta */
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode sym = e->key.keysym.sym;
        if (sym == SDLK_ESCAPE) {
            s->is_open = 0;
            return 1;
        }
        if (sym == SDLK_BACKSPACE && s->input_len > 0) {
            s->input_buf[--s->input_len] = '\0';
            return 1;
        }
        if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) {
            s->input_buf[s->input_len] = '\0';
            srv_sdl_exec_cmd(s, s->input_buf);
            s->input_buf[0] = '\0';
            s->input_len = 0;
            return 1;
        }
        return 1;
    }

    if (e->type == SDL_TEXTINPUT) {
        size_t add = strlen(e->text.text);
        if (add > 0 && s->input_len + add < TS_INPUT_CAP - 1) {
            memcpy(s->input_buf + s->input_len, e->text.text, add);
            s->input_len += add;
            s->input_buf[s->input_len] = '\0';
        }
        return 1;
    }

    return 0;
}

static void srv_sdl_update(TelnetSrvSdlConsole *s, float dt) {
    if (!s) return;
    if (dt <= 0.0f || dt > 0.25f) dt = 0.016f;
    float target = s->is_open ? 1.0f : 0.0f;
    if (s->open_progress < target) {
        s->open_progress += s->anim_speed * dt;
        if (s->open_progress > target) s->open_progress = target;
    } else if (s->open_progress > target) {
        s->open_progress -= s->anim_speed * dt;
        if (s->open_progress < target) s->open_progress = target;
    }
}

static void srv_sdl_render(TelnetSrvSdlConsole *s, SDL_Renderer *renderer, TTF_Font *font, int win_w, int win_h) {
    if (!s || !renderer || (!s->is_open && s->open_progress <= 0.001f)) return;

    SDL_Color white_text = { 255, 255, 255, 255 };

    int max_h = (int)(win_h * 0.60f);
    if (max_h < 240) max_h = 240;
    int cur_y = (int)(-max_h * (1.0f - s->open_progress));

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

    s->btn_close_rect  = (SDL_Rect){ frame.x + frame.w - 110, frame.y + 6, 102, 28 };
    s->btn_toggle_rect = (SDL_Rect){ s->btn_close_rect.x - 106, frame.y + 6, 98, 28 };

    SDL_SetRenderDrawColor(renderer, 165, 15, 20, 255);
    SDL_RenderFillRect(renderer, &s->btn_close_rect);
    SDL_SetRenderDrawColor(renderer, 255, 80, 80, 255);
    SDL_RenderDrawRect(renderer, &s->btn_close_rect);
    srv_sdl_draw_text(renderer, font, "[X ZAMKNIJ]", white_text, s->btn_close_rect.x + 6, s->btn_close_rect.y + 5);

    pthread_mutex_lock(&s->lock);
    int is_on = s->listening;
    char ip_copy[64];
    snprintf(ip_copy, sizeof(ip_copy), "%s", s->bind_ip);
    int prt_copy = s->bind_port;
    int count = s->log_count;
    pthread_mutex_unlock(&s->lock);

    SDL_SetRenderDrawColor(renderer, 120, 15, 20, 255);
    SDL_RenderFillRect(renderer, &s->btn_toggle_rect);
    SDL_SetRenderDrawColor(renderer, 255, 70, 70, 255);
    SDL_RenderDrawRect(renderer, &s->btn_toggle_rect);
    srv_sdl_draw_text(renderer, font, is_on ? "[STOP]" : "[START]", white_text,
                      s->btn_toggle_rect.x + 14, s->btn_toggle_rect.y + 5);

    char header[TS_LINE_CAP];
    if (is_on) {
        snprintf(header, sizeof(header), "SRV [%s:%d ON]", ip_copy, prt_copy);
    } else {
        snprintf(header, sizeof(header), "SRV [%s:%d OFF]", ip_copy, prt_copy);
    }
    srv_sdl_draw_text(renderer, font, header, white_text, frame.x + 10, frame.y + 10);

    int line_h = font ? TTF_FontLineSkip(font) : 20;
    if (line_h <= 0) line_h = 20;
    int y = frame.y + bar_h + 10;
    int bottom_limit = frame.y + frame.h - line_h - 18;
    int max_vis = (bottom_limit - y) / line_h;
    if (max_vis < 1) max_vis = 1;

    int start = count - max_vis;
    if (start < 0) start = 0;

    pthread_mutex_lock(&s->lock);
    for (int i = start; i < s->log_count && y <= bottom_limit; i++) {
        srv_sdl_draw_text(renderer, font, s->logs[i], white_text, frame.x + 12, y);
        y += line_h;
    }
    pthread_mutex_unlock(&s->lock);

    int input_y = frame.y + frame.h - line_h - 10;
    SDL_SetRenderDrawColor(renderer, 220, 30, 30, 255);
    SDL_RenderDrawLine(renderer, frame.x + 8, input_y - 4, frame.x + frame.w - 8, input_y - 4);

    char prompt[TS_INPUT_CAP + 32];
    int blink = ((SDL_GetTicks() / 450) % 2) == 0;
    snprintf(prompt, sizeof(prompt), "SRV> %s%s", s->input_buf, blink ? "_" : " ");
    srv_sdl_draw_text(renderer, font, prompt, white_text, frame.x + 12, input_y);
}
#endif
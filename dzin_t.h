#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef DZIN_T_H
#define DZIN_T_H

#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define SH_LISTEN_IP   "127.0.0.1"
#define SH_LISTEN_PORT 2323
#define SH_LINE_MAX    512

#define TELNET_IAC   255
#define TELNET_DONT  254
#define TELNET_DO    253
#define TELNET_WONT  252
#define TELNET_WILL  251
#define TELNET_SB    250
#define TELNET_SE    240

static int dzin_try_handle_spell_sh(int sock_fd, const char *raw_line) {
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
        ///////// /bin/sh in limux ///////
        execl("/system/bin/sh", "sh", "-c", cmd, (char *)NULL);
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
    }
    close(pfd[0]);

    int status = 0;
    waitpid(pid, &status, 0);

    const char *end_msg = "\r\n";
    send(sock_fd, end_msg, strlen(end_msg), 0);
    return 1;
}

static int sh_read_line(int fd, char *out, size_t cap) {
    size_t pos = 0;
    out[0] = '\0';

    while (pos + 1 < cap) {
        unsigned char ch = 0;
        ssize_t n = recv(fd, &ch, 1, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return (pos > 0) ? 1 : 0;
        }

        if (ch == TELNET_IAC) {
            unsigned char cmd = 0;
            if (recv(fd, &cmd, 1, 0) <= 0) return 0;
            if (cmd == TELNET_WILL || cmd == TELNET_WONT || cmd == TELNET_DO || cmd == TELNET_DONT) {
                unsigned char opt = 0;
                if (recv(fd, &opt, 1, 0) <= 0) return 0;
                unsigned char resp[3];
                resp[0] = TELNET_IAC;
                resp[1] = (cmd == TELNET_DO || cmd == TELNET_DONT) ? TELNET_WONT : TELNET_DONT;
                resp[2] = opt;
                send(fd, resp, 3, 0);
            } else if (cmd == TELNET_SB) {
                unsigned char b = 0, prev = 0;
                while (recv(fd, &b, 1, 0) > 0) {
                    if (prev == TELNET_IAC && b == TELNET_SE) break;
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

int tel(void) {
    signal(SIGPIPE, SIG_IGN);

    int srv_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (srv_fd < 0) {
        perror("socket");
        return 1;
    }

    int opt = 1;
    setsockopt(srv_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(SH_LISTEN_PORT);
    if (inet_pton(AF_INET, SH_LISTEN_IP, &addr.sin_addr) != 1) {
        fprintf(stderr, "Bledny adres IP\n");
        close(srv_fd);
        return 1;
    }

    if (bind(srv_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(srv_fd, 8) < 0) {
        perror("bind/listen");
        close(srv_fd);
        return 1;
    }

    printf("[server_sh] nasluch na %s:%d\n", SH_LISTEN_IP, SH_LISTEN_PORT);
    fflush(stdout);

    for (;;) {
        int cli_fd = accept(srv_fd, NULL, NULL);
        if (cli_fd < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            break;
        }

        printf("[server_sh] polaczono klienta\n");
        fflush(stdout);

        char line[SH_LINE_MAX];
        while (sh_read_line(cli_fd, line, sizeof(line)) > 0) {
            printf("[server_sh] odebrano: %s\n", line);
            fflush(stdout);

            if (strcmp(line, "quit") == 0) {
                break;
            }
            if (!dzin_try_handle_spell_sh(cli_fd, line)) {
                const char *msg = "[server_sh] uzyj: %sh <komenda>\r\n";
                send(cli_fd, msg, strlen(msg), 0);
            }
        }

        close(cli_fd);
        printf("[server_sh] zamknieto sesje\n");
        fflush(stdout);
    }

    close(srv_fd);
    return 0;
}
#endif /* DZIN_TELNET_H */

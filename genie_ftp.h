#ifndef F_GENIE_FTP_H
#define F_GENIE_FTP_H

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/select.h>

#define f_BUFLEN 512

// Deklaracja z dzin_term.h (jeśli genie_ftp.h jest dołączany przed lub po)
static void dzin_term_emit(const char *line);

static inline void f_print(const char *fmt, ...) {
    char raw[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(raw, sizeof(raw), fmt, ap);
    va_end(ap);

    // 1. Wypisz na standardowe wyjście terminala
    ssize_t len = (ssize_t)strlen(raw);
    ssize_t off = 0;
    while (off < len) {
        ssize_t w = write(STDOUT_FILENO, raw + off, (size_t)(len - off));
        if (w <= 0) break;
        off += w;
    }

    // 2. Podziel na linie i wyślij do konsoli SDL / dzin_term_emit
    char line[256];
    size_t pos = 0;
    for (size_t i = 0; raw[i] != '\0'; i++) {
        char c = raw[i];
        if (c == '\n') {
            line[pos] = '\0';
            if (pos > 0) dzin_term_emit(line);
            pos = 0;
        } else if (c != '\r') {
            if (pos + 1 < sizeof(line)) {
                line[pos++] = c;
            }
        }
    }
    if (pos > 0) {
        line[pos] = '\0';
        dzin_term_emit(line);
    }
}

typedef struct {
    unsigned char* matrix_buffer;
    size_t matrix_size;
} f_GenieEngine;

#define f_ACTION_UNKNOWN      0
#define f_ACTION_FTP_BANNER   1 // 220
#define f_ACTION_FTP_PASS     2 // 331
#define f_ACTION_FTP_LOGGED   3 // 230
#define f_ACTION_FTP_PASV     4 // 227
#define f_ACTION_FTP_ERROR    5 // 530

static inline int f_init_genie_matrix(f_GenieEngine* genie, const char* filename) {
    FILE* f = fopen(filename, "rb");
    if (!f) {
        f_print("[Dzin]: Brak pliku matrycy '%s'. Tryb standardowy.\n", filename);
        genie->matrix_buffer = NULL;
        genie->matrix_size = 0;
        return -1;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    genie->matrix_buffer = (unsigned char*)malloc(size);
    if (!genie->matrix_buffer) {
        fclose(f);
        return -1;
    }

    fread(genie->matrix_buffer, 1, size, f);
    fclose(f);

    genie->matrix_size = (size_t)size;
    f_print("[Dzin]: Wczytano matrycę '%s' (%ld bajtów)\n", filename, size);
    return 0;
}

static inline int f_ask_genie(const char* response) {
    if (strstr(response, "220 ") != NULL || strstr(response, "220-") != NULL) return f_ACTION_FTP_BANNER;
    if (strstr(response, "331 ") != NULL) return f_ACTION_FTP_PASS;
    if (strstr(response, "230 ") != NULL) return f_ACTION_FTP_LOGGED;
    if (strstr(response, "227 ") != NULL) return f_ACTION_FTP_PASV;
    if (strstr(response, "530 ") != NULL) return f_ACTION_FTP_ERROR;
    return f_ACTION_UNKNOWN;
}

static inline int f_parse_pasv_response(const char* response, char* ip_out, size_t ip_len, int* port_out) {
    int h1, h2, h3, h4, p1, p2;
    char* ptr = (char*)strchr(response, '(');
    if (!ptr) return -1;

    if (sscanf(ptr, "(%d,%d,%d,%d,%d,%d)", &h1, &h2, &h3, &h4, &p1, &p2) == 6) {
        snprintf(ip_out, ip_len, "%d.%d.%d.%d", h1, h2, h3, h4);
        *port_out = (p1 * 256) + p2;
        return 0;
    }
    return -1;
}

static inline void f_fetch_ftp_list(int control_sock, const char* data_ip, int data_port) {
    int data_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (data_sock < 0) return;

    struct sockaddr_in data_server;
    memset(&data_server, 0, sizeof(data_server));
    data_server.sin_family = AF_INET;
    data_server.sin_addr.s_addr = inet_addr(data_ip);
    data_server.sin_port = htons(data_port);

    if (connect(data_sock, (struct sockaddr*)&data_server, sizeof(data_server)) < 0) {
        f_print("[Dzin]: Błąd połączenia z kanałem danych %s:%d\n", data_ip, data_port);
        close(data_sock);
        return;
    }

    const char* cmd = "LIST\r\n";
    send(control_sock, cmd, strlen(cmd), 0);

    unsigned char data_buf[f_BUFLEN];
    int rv;
    f_print("--- LISTA PLIKÓW ---\n");
    while ((rv = recv(data_sock, data_buf, f_BUFLEN - 1, 0)) > 0) {
        data_buf[rv] = '\0';
        f_print("%s", (char*)data_buf);
    }
    f_print("--- KONIEC LISTY ---\n");
    close(data_sock);
}

static inline void f_fetch_ftp_file(int control_sock, const char* data_ip, int data_port, const char* filename) {
    FILE* local_file = fopen(filename, "wb");
    if (!local_file) {
        f_print("[Błąd]: Nie można utworzyć pliku '%s'\n", filename);
        return;
    }

    int data_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (data_sock < 0) {
        fclose(local_file);
        return;
    }

    struct sockaddr_in data_server;
    memset(&data_server, 0, sizeof(data_server));
    data_server.sin_family = AF_INET;
    data_server.sin_addr.s_addr = inet_addr(data_ip);
    data_server.sin_port = htons(data_port);

    if (connect(data_sock, (struct sockaddr*)&data_server, sizeof(data_server)) < 0) {
        f_print("[Błąd]: Brak połączenia danych dla '%s'\n", filename);
        close(data_sock);
        fclose(local_file);
        return;
    }

    char cmd[512];
    snprintf(cmd, sizeof(cmd), "RETR %s\r\n", filename);
    send(control_sock, cmd, strlen(cmd), 0);

    unsigned char data_buf[f_BUFLEN];
    int rv;
    long total_bytes = 0;
    while ((rv = recv(data_sock, data_buf, f_BUFLEN, 0)) > 0) {
        fwrite(data_buf, 1, rv, local_file);
        total_bytes += rv;
    }
    f_print("[Sukces]: Pobrano '%s' (%ld bajtów)\n", filename, total_bytes);

    fclose(local_file);
    close(data_sock);
}

static inline void f_send_ftp_file(int control_sock, const char* data_ip, int data_port, const char* filename) {
    FILE* local_file = fopen(filename, "rb");
    if (!local_file) {
        f_print("[Błąd]: Brak lokalnego pliku '%s'\n", filename);
        return;
    }

    int data_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (data_sock < 0) {
        fclose(local_file);
        return;
    }

    struct sockaddr_in data_server;
    memset(&data_server, 0, sizeof(data_server));
    data_server.sin_family = AF_INET;
    data_server.sin_addr.s_addr = inet_addr(data_ip);
    data_server.sin_port = htons(data_port);

    if (connect(data_sock, (struct sockaddr*)&data_server, sizeof(data_server)) < 0) {
        close(data_sock);
        fclose(local_file);
        return;
    }

    char cmd[512];
    snprintf(cmd, sizeof(cmd), "STOR %s\r\n", filename);
    send(control_sock, cmd, strlen(cmd), 0);

    unsigned char data_buf[f_BUFLEN];
    size_t bytes_read = 0;
    long total_sent = 0;
    while ((bytes_read = fread(data_buf, 1, f_BUFLEN, local_file)) > 0) {
        int sent = send(data_sock, data_buf, bytes_read, 0);
        if (sent < 0) break;
        total_sent += sent;
    }
    f_print("[Sukces]: Wysłano '%s' (%ld bajtów)\n", filename, total_sent);

    fclose(local_file);
    close(data_sock);
}
static inline char* f_resolve_hostname(const char* hostname) {
    static char resolved_ip[64];
    char cleaned[256];

    if (!hostname || hostname[0] == '\0') {
        return NULL;
    }

    size_t j = 0;
    for (size_t i = 0; hostname[i] != '\0' && j + 1 < sizeof(cleaned); i++) {
        unsigned char c = (unsigned char)hostname[i];
        if (c > ' ' && c < 127) {
            cleaned[j++] = (char)c;
        }
    }
    cleaned[j] = '\0';

    if (cleaned[0] == '\0') {
        return NULL;
    }

    struct in_addr addr;
    if (inet_pton(AF_INET, cleaned, &addr) == 1) {
        snprintf(resolved_ip, sizeof(resolved_ip), "%s", cleaned);
        return resolved_ip;
    }

    struct hostent* he = gethostbyname(cleaned);
    if (!he || !he->h_addr_list || !he->h_addr_list[0]) {
        return NULL;
    }

    snprintf(resolved_ip, sizeof(resolved_ip), "%s", inet_ntoa(*(struct in_addr*)he->h_addr_list[0]));
    return resolved_ip;
}

static inline int fmain(int argc, char* argv[]) {
    if (argc < 3) {
        f_print("Użycie: fmain <adres_serwera> <port>\n");
        return 1;
    }

    char* hostname = argv[1];
    int port = atoi(argv[2]);

    f_GenieEngine genie;
    f_init_genie_matrix(&genie, "network_anomaly.onnx");

    char* ip_address = f_resolve_hostname(hostname);
    if (!ip_address) {
        if (genie.matrix_buffer) free(genie.matrix_buffer);
        return 1;
    }

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == -1) {
        f_print("[Błąd]: Nie można utworzyć socketu\n");
        if (genie.matrix_buffer) free(genie.matrix_buffer);
        return 1;
    }

    struct sockaddr_in server;
    memset(&server, 0, sizeof(server));
    server.sin_family = AF_INET;
    server.sin_addr.s_addr = inet_addr(ip_address);
    server.sin_port = htons(port);

    f_print("[FTP] Łączenie z %s (%s):%d...\n", hostname, ip_address, port);
    if (connect(sock, (struct sockaddr*)&server, sizeof(server)) < 0) {
        f_print("[Błąd]: Nie udało się połączyć z %s:%d\n", ip_address, port);
        close(sock);
        if (genie.matrix_buffer) free(genie.matrix_buffer);
        return 1;
    }

    f_print("[FTP] Połączono! Komendy: USER anonymous, PASS a@b.c, list, get <plik>, quit\n");

    char active_pasv_ip[64] = {0};
    int active_pasv_port = 0;
    int pending_action = 0;
    char pending_filename[256] = {0};

    unsigned char buf[f_BUFLEN];
    char line_in[256] = {0};
    size_t line_in_len = 0;

    while (1) {
        struct timeval ts;
        ts.tv_sec = 1;
        ts.tv_usec = 0;

        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(sock, &fds);
        FD_SET(STDIN_FILENO, &fds);

        int maxfd = (sock > STDIN_FILENO) ? sock : STDIN_FILENO;
        int nready = select(maxfd + 1, &fds, NULL, NULL, &ts);
        if (nready < 0) break;
        if (nready == 0) continue;

        // 1. Odbiór z serwera FTP
        if (FD_ISSET(sock, &fds)) {
            int rv = recv(sock, buf, f_BUFLEN - 1, 0);
            if (rv <= 0) {
                f_print("[FTP] Rozłączono z serwerem.\n");
                break;
            }
            buf[rv] = '\0';
            f_print("%s", (char*)buf);

            int action = f_ask_genie((char*)buf);
            switch (action) {
                case f_ACTION_FTP_BANNER:
                    f_print("[Dżin]: Powitanie serwera (220).\n");
                    break;
                case f_ACTION_FTP_PASS:
                    f_print("[Dżin]: Podaj hasło (np. PASS anonymous@).\n");
                    break;
                case f_ACTION_FTP_LOGGED:
                    f_print("[Dżin]: Zalogowano pomyślnie (230)!\n");
                    break;
                case f_ACTION_FTP_PASV:
                    if (f_parse_pasv_response((char*)buf, active_pasv_ip, sizeof(active_pasv_ip), &active_pasv_port) == 0) {
                        f_print("[Dżin - PASV]: Kanał danych %s:%d\n", active_pasv_ip, active_pasv_port);
                        if (pending_action == 1) {
                            f_fetch_ftp_list(sock, active_pasv_ip, active_pasv_port);
                            pending_action = 0;
                        } else if (pending_action == 2) {
                            f_fetch_ftp_file(sock, active_pasv_ip, active_pasv_port, pending_filename);
                            pending_action = 0;
                        } else if (pending_action == 3) {
                            f_send_ftp_file(sock, active_pasv_ip, active_pasv_port, pending_filename);
                            pending_action = 0;
                        }
                    }
                    break;
                case f_ACTION_FTP_ERROR:
                    f_print("[Dżin]: Błąd autoryzacji (530).\n");
                    break;
                default:
                    break;
            }
        }

        // 2. Wejście z klawiatury
        if (FD_ISSET(STDIN_FILENO, &fds)) {
            char ch = 0;
            ssize_t rn = read(STDIN_FILENO, &ch, 1);
            if (rn <= 0) break;

            if (ch == '\r' || ch == '\n') {
                line_in[line_in_len] = '\0';
                write(STDOUT_FILENO, "\r\n", 2);

                if (strcasecmp(line_in, "quit") == 0 || strcasecmp(line_in, "exit") == 0) {
                    const char* quit_cmd = "QUIT\r\n";
                    send(sock, quit_cmd, strlen(quit_cmd), 0);
                    break;
                } else if (strcasecmp(line_in, "list") == 0) {
                    pending_action = 1;
                    send(sock, "PASV\r\n", 6, 0);
                } else if (strncasecmp(line_in, "get ", 4) == 0) {
                    pending_action = 2;
                    snprintf(pending_filename, sizeof(pending_filename), "%s", line_in + 4);
                    send(sock, "PASV\r\n", 6, 0);
                } else if (strncasecmp(line_in, "put ", 4) == 0) {
                    pending_action = 3;
                    snprintf(pending_filename, sizeof(pending_filename), "%s", line_in + 4);
                    send(sock, "PASV\r\n", 6, 0);
                } else if (strncasecmp(line_in, "mkdir ", 6) == 0) {
                    char mkd_cmd[512];
                    snprintf(mkd_cmd, sizeof(mkd_cmd), "MKD %s\r\n", line_in + 6);
                    send(sock, mkd_cmd, strlen(mkd_cmd), 0);
                } else if (line_in_len > 0) {
                    char out_cmd[300];
                    snprintf(out_cmd, sizeof(out_cmd), "%s\r\n", line_in);
                    send(sock, out_cmd, strlen(out_cmd), 0);
                }

                line_in_len = 0;
                line_in[0] = '\0';
            } else if ((ch == 127 || ch == 8) && line_in_len > 0) {
                line_in_len--;
                line_in[line_in_len] = '\0';
                write(STDOUT_FILENO, "\b \b", 3);
            } else if ((unsigned char)ch >= 32 && line_in_len + 1 < sizeof(line_in)) {
                line_in[line_in_len++] = ch;
                line_in[line_in_len] = '\0';
                write(STDOUT_FILENO, &ch, 1);
            }
        }
    }

    close(sock);
    if (genie.matrix_buffer) {
        free(genie.matrix_buffer);
    }
    return 0;
}

#endif // F_GENIE_FTP_H
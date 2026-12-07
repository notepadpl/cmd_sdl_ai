#ifndef DZIN_SIP_H
#define DZIN_SIP_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <string.h>
#include <netdb.h>
#include <sys/select.h>
#include <pthread.h>
#include <math.h>
#include <time.h>

#define BUFLEN 4096
#define START_PORT 1
#define END_PORT 1024
#define TIMEOUT_SEC 0
#define TIMEOUT_USEC 200000  /* 200ms */

extern void push_to_global_output(const char *line);
extern void load_onnx_matrix(const char *filename);
extern float relu(float x);
extern float sigmoid(float x);
extern int check_water_molecule_resonance(float score_main, float score_reverse, float *out_angle);

extern unsigned char *onnx_model_buffer;
extern size_t onnx_model_size;
extern pthread_mutex_t ocean_mutex;
extern pthread_mutex_t evo_mutex;
extern unsigned int global_binary_ocean_seed;
extern size_t ocean_index;

static pthread_mutex_t g_scan_mutex = PTHREAD_MUTEX_INITIALIZER;
static char g_scan_ip[INET_ADDRSTRLEN] = "127.0.0.1";

static void dzin_ensure_android_path2(void) {
    const char *cur = getenv("PATH");
    const char *base = "/system/bin:/system/xbin:/busybox-virtual:"
                       "/data/user/0/com.n0n3m4.droidc/files:"
                       "/data/user/0/com.n0n3m4.droidc/files/gcc/bin";
    if (!cur || !*cur) {
        setenv("PATH", base, 1);
        return;
    }
    if (!strstr(cur, "/system/bin")) {
        char combined[1024];
        snprintf(combined, sizeof(combined), "%s:%s", base, cur);
        setenv("PATH", combined, 1);
    }
}

static int dzin_decide_action(unsigned char ocean_byte, int threshold) {
    return ((int)(ocean_byte % 100) < threshold) ? 1 : 0;
}

static void handle_telnet_session(int sock, FILE *fp) {
    char buffer[2048];
    fd_set readfds;

    push_to_global_output("[SIP TELNET] Polaczono z surowym gniazdem.");

    while (1) {
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);
        FD_SET(sock, &readfds);

        int max_fd = (sock > STDIN_FILENO) ? sock : STDIN_FILENO;
        struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };

        int activity = select(max_fd + 1, &readfds, NULL, NULL, &tv);
        if (activity < 0) break;

        if (FD_ISSET(sock, &readfds)) {
            ssize_t bytes = recv(sock, buffer, sizeof(buffer) - 1, 0);
            if (bytes <= 0) {
                push_to_global_output("[SIP TELNET] Polaczenie zamkniete przez serwer.");
                break;
            }
            buffer[bytes] = '\0';
            push_to_global_output(buffer);
            if (fp) {
                fputs(buffer, fp);
                fflush(fp);
            }
        }

        if (FD_ISSET(STDIN_FILENO, &readfds)) {
            if (!fgets(buffer, sizeof(buffer), stdin)) break;
            send(sock, buffer, strlen(buffer), 0);
        }
    }
}

static void *scan_port_worker(void *arg) {
    int port = *(int *)arg;
    free(arg);

    char ip_copy[INET_ADDRSTRLEN];
    pthread_mutex_lock(&g_scan_mutex);
    snprintf(ip_copy, sizeof(ip_copy), "%s", g_scan_ip);
    pthread_mutex_unlock(&g_scan_mutex);

    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) return NULL;

    struct timeval timeout = { .tv_sec = TIMEOUT_SEC, .tv_usec = TIMEOUT_USEC };
    setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(sockfd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    struct sockaddr_in target;
    memset(&target, 0, sizeof(target));
    target.sin_family = AF_INET;
    target.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, ip_copy, &target.sin_addr) == 1) {
        if (connect(sockfd, (struct sockaddr *)&target, sizeof(target)) == 0) {
            char msg[64];
            snprintf(msg, sizeof(msg), "port otwarty => %d", port);
            push_to_global_output(msg);
        }
    }

    close(sockfd);
    return NULL;
}

static int scan_ports_range(const char *ip) {
    if (!ip || ip[0] == '\0') return 1;

    pthread_mutex_lock(&g_scan_mutex);
    snprintf(g_scan_ip, sizeof(g_scan_ip), "%s", ip);
    pthread_mutex_unlock(&g_scan_mutex);

    char start_msg[128];
    snprintf(start_msg, sizeof(start_msg), "[SIP] Skanowanie %s (%d-%d)...", ip, START_PORT, END_PORT);
    push_to_global_output(start_msg);

    const int batch_size = 32;
    for (int p = START_PORT; p <= END_PORT; p += batch_size) {
        pthread_t batch_threads[32];
        int active = 0;

        for (int k = 0; k < batch_size && (p + k) <= END_PORT; k++) {
            int *arg = (int *)malloc(sizeof(int));
            if (!arg) continue;
            *arg = p + k;
            if (pthread_create(&batch_threads[active], NULL, scan_port_worker, arg) == 0) {
                active++;
            } else {
                free(arg);
            }
        }

        for (int i = 0; i < active; i++) {
            pthread_join(batch_threads[i], NULL);
        }
    }
    return 0;
}

static int hostname_to_ip(const char *hostname, char *ip, size_t ip_sz) {
    if (!hostname || !ip || ip_sz == 0) return 1;

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(hostname, NULL, &hints, &res) != 0 || !res) {
        return 1;
    }

    struct sockaddr_in *addr_in = (struct sockaddr_in *)res->ai_addr;
    const char *ok = inet_ntop(AF_INET, &addr_in->sin_addr, ip, ip_sz);
    freeaddrinfo(res);
    return ok ? 0 : 1;
}

static void parse_url(const char *url, char *hostname, size_t host_sz,
                      char *path, size_t path_sz, int *port) {
    if (!url || !hostname || host_sz == 0 || !path || path_sz == 0 || !port) return;

    const char *p = url;
    *port = 80;
    if (strncmp(p, "https://", 8) == 0) {
        *port = 443;
        p += 8;
    } else if (strncmp(p, "http://", 7) == 0) {
        *port = 80;
        p += 7;
    }

    const char *host_end = strchr(p, '/');
    const char *port_ptr = strchr(p, ':');

    size_t hlen = 0;
    if (port_ptr && (!host_end || port_ptr < host_end)) {
        *port = atoi(port_ptr + 1);
        hlen = (size_t)(port_ptr - p);
    } else if (host_end) {
        hlen = (size_t)(host_end - p);
    } else {
        hlen = strlen(p);
    }

    if (hlen >= host_sz) hlen = host_sz - 1;
    memcpy(hostname, p, hlen);
    hostname[hlen] = '\0';

    if (host_end && *host_end) {
        snprintf(path, path_sz, "%s", host_end);
    } else {
        snprintf(path, path_sz, "/");
    }
}

static void usage_sip(void) {
    push_to_global_output("Opcje SIP: -p (POST), -P (PUT), -d (DELETE), -o (OPTIONS), -t [port], -s (scan), -c [url], -h");
}

static int sip_main_2(int argc, char *argv[]) {
    srand((unsigned int)time(NULL));
    int curl_mode = 0;
    dzin_ensure_android_path2();
    load_onnx_matrix("network_anomaly.onnx");

    if (argc < 2) {
        usage_sip();
        return 1;
    }

    const char *target_arg = NULL;
    int custom_port = -1;
    int telnet_mode = 0;
    char method[16] = "GET";
    char ua_param[256] = "id";
    int scan_mode = 0;
    char curl_domain[256] = { 0 };

    for (int i = 1; i < argc; i++) {
        if (!argv[i]) continue;
        if (strcmp(argv[i], "-p") == 0) snprintf(method, sizeof(method), "POST");
        else if (strcmp(argv[i], "-d") == 0) snprintf(method, sizeof(method), "DELETE");
        else if (strcmp(argv[i], "-P") == 0) snprintf(method, sizeof(method), "PUT");
        else if (strcmp(argv[i], "-o") == 0) snprintf(method, sizeof(method), "OPTIONS");
        else if (strcmp(argv[i], "-t") == 0) {
            telnet_mode = 1;
            custom_port = 80;
            if (i + 1 < argc && argv[i + 1] && argv[i + 1][0] != '-') {
                custom_port = atoi(argv[i + 1]);
                i++;
            }
        } else if (strcmp(argv[i], "-s") == 0) {
            scan_mode = 1;
        } else if (strcmp(argv[i], "-c") == 0) {
            curl_mode = 1;
            if (i + 1 < argc && argv[i + 1] && argv[i + 1][0] != '-') {
                snprintf(curl_domain, sizeof(curl_domain), "%s", argv[i + 1]);
                i++;
            }
        } else if (strcmp(argv[i], "-u") == 0) {
            if (i + 1 < argc && argv[i + 1]) {
                snprintf(ua_param, sizeof(ua_param), "%s", argv[i + 1]);
                i++;
            }
        } else if (strcmp(argv[i], "-h") == 0) {
            usage_sip();
            return 0;
        } else if (!target_arg) {
            target_arg = argv[i];
        }
    }

    FILE *fp = fopen("sip.html", "w");
    if (fp) {
        fprintf(fp, "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Dzin H2O Log</title></head><body>\n");
        fflush(fp);
    }

    if (curl_mode) {
        const char *target_url = (curl_domain[0] != '\0') ? curl_domain : target_arg;
        if (!target_url || target_url[0] == '\0') {
            push_to_global_output("[SIP] Brak URL lub domeny dla -c.");
            if (fp) fclose(fp);
            return 1;
        }

        unsigned char decision_byte = 0x00;
        pthread_mutex_lock(&ocean_mutex);
        global_binary_ocean_seed = (global_binary_ocean_seed >> 3) ^ (global_binary_ocean_seed << 5);
        if (onnx_model_buffer && onnx_model_size > 0) {
            decision_byte = onnx_model_buffer[ocean_index % onnx_model_size];
            global_binary_ocean_seed ^= decision_byte;
            ocean_index += 7;
        }
        pthread_mutex_unlock(&ocean_mutex);

        char adaptive_flags[64] = "-s";
        if (decision_byte % 2 == 0) strncat(adaptive_flags, " -L", sizeof(adaptive_flags) - strlen(adaptive_flags) - 1);
        if (decision_byte % 3 == 0) strncat(adaptive_flags, " -k", sizeof(adaptive_flags) - strlen(adaptive_flags) - 1);

        char command[512];
        if (strncmp(target_url, "http://", 7) == 0 || strncmp(target_url, "https://", 8) == 0) {
            snprintf(command, sizeof(command), "curl %s \"%s\"", adaptive_flags, target_url);
        } else {
            snprintf(command, sizeof(command), "curl %s \"https://%s\"", adaptive_flags, target_url);
        }

        FILE *fp_curl = popen(command, "r");
        if (!fp_curl) {
            push_to_global_output("[SIP] Blad uruchomienia curl.");
            if (fp) fclose(fp);
            return 1;
        }

        char buffer[2048];
        while (fgets(buffer, sizeof(buffer), fp_curl) != NULL) {
            push_to_global_output(buffer);
            if (fp) fputs(buffer, fp);
        }
        pclose(fp_curl);
        if (fp) {
            fprintf(fp, "</body></html>");
            fclose(fp);
        }
        push_to_global_output("[SIP] Zapytanie cURL zakonczone.");
        return 0;
    }

    if (!target_arg || target_arg[0] == '\0') {
        push_to_global_output("[SIP] Brak celu.");
        usage_sip();
        if (fp) fclose(fp);
        return 1;
    }

    char hostname[256] = { 0 };
    char path[BUFLEN] = { 0 };
    int port = 80;
    parse_url(target_arg, hostname, sizeof(hostname), path, sizeof(path), &port);
    if (custom_port != -1) port = custom_port;

    char ip_str[INET_ADDRSTRLEN] = { 0 };
    if (hostname_to_ip(hostname, ip_str, sizeof(ip_str)) != 0) {
        push_to_global_output("[SIP] Nie mozna rozwiazac hosta.");
        if (fp) fclose(fp);
        return 1;
    }

    if (scan_mode) {
        int rc = scan_ports_range(ip_str);
        if (fp) fclose(fp);
        return rc;
    }

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        if (fp) fclose(fp);
        return 1;
    }

    struct sockaddr_in server;
    memset(&server, 0, sizeof(server));
    server.sin_family = AF_INET;
    server.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, ip_str, &server.sin_addr) != 1 ||
        connect(sock, (struct sockaddr *)&server, sizeof(server)) < 0) {
        close(sock);
        if (fp) fclose(fp);
        push_to_global_output("[SIP] Blad polaczenia z celem.");
        return 1;
    }

    unsigned char djin_decision_byte = 0xAF;
    pthread_mutex_lock(&ocean_mutex);
    if (onnx_model_buffer && onnx_model_size > 0) {
        djin_decision_byte = onnx_model_buffer[ocean_index % onnx_model_size];
        ocean_index++;
    }
    pthread_mutex_unlock(&ocean_mutex);

    if (telnet_mode) {
        handle_telnet_session(sock, fp);
    } else {
        char final_ua[512];
        snprintf(final_ua, sizeof(final_ua), "Mozilla/5.0 (%s)", ua_param);

        const char *body = "probe=active_anomaly";
        char http_request[4096];
        snprintf(http_request, sizeof(http_request),
            "%s %s HTTP/1.1\r\n"
            "Host: %s\r\n"
            "User-Agent: %s\r\n"
            "Content-Length: %ld\r\n"
            "Connection: close\r\n\r\n"
            "%s",
            method, path, hostname, final_ua, (long)strlen(body), body);

        if (dzin_decide_action(djin_decision_byte, 50)) {
            push_to_global_output("[SIP] Decyzja ONNX aktywna.");
        }

        if (fp) {
            fprintf(fp, "<h3>[ZADANIE: %s:%d%s]</h3><pre>%s</pre><hr>", hostname, port, path, http_request);
            fflush(fp);
        }

        send(sock, http_request, strlen(http_request), 0);

        char recv_buf[4096];
        ssize_t bytes = recv(sock, recv_buf, sizeof(recv_buf) - 1, 0);
        if (bytes > 0) {
            recv_buf[bytes] = '\0';
            push_to_global_output(recv_buf);
            if (fp) {
                fprintf(fp, "<h3>[ODPOWIEDZ]</h3><pre>%s</pre><hr>", recv_buf);
                fflush(fp);
            }
        }
    }

    if (fp) {
        fprintf(fp, "</body></html>");
        fclose(fp);
    }
    close(sock);
    push_to_global_output("[SIP] Zakonczono.");
    return 0;
}

#endif /* DZIN_SIP_H */


#ifndef DZIN_BABBLE_H
#define DZIN_BABBLE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "dzin_io.h"

/* Zaklada, ze przed dzin_babble.h wlaczone sa:
 * - dzin_core.h (ocean_mutex, onnx_model_buffer, onnx_model_size,
 *                 ocean_index, trained_model, dzin_atomic_molecular_mutation)
 * - dzin_client.h (dzin_client_send)
 * - dzin_dual_models.h (g_dzin_model_a, g_dzin_model_b)
 * - funkcje w main.c / io: push_to_global_output, check_and_reward_genie_thought */

typedef enum {
    DZIN_ROLE_SERVER = 0, /* Model A */
    DZIN_ROLE_CLIENT = 1  /* Model B */
} DzinDialogRole;

static pthread_mutex_t g_babble_dialog_mutex = PTHREAD_MUTEX_INITIALIZER;
static char g_babble_last_heard[LINE_LEN] = "init_dialog";
static char g_babble_server_reply[LINE_LEN] = "server_ready";
static int g_babble_turn_counter = 0;

static uint32_t dzin_babble_mix32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

static uint32_t dzin_babble_hash32(const char *s) {
    uint32_t h = 2166136261u;
    if (!s || s[0] == '\0') return h;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        h ^= (uint32_t)(*p);
        h *= 16777619u;
    }
    return h;
}

/* Wywoluj, gdy przyjdzie nowa wiadomosc po stronie serwera lub klienta */
static void dzin_babble_on_incoming(const char *msg) {
    if (!msg || msg[0] == '\0') return;
    pthread_mutex_lock(&g_babble_dialog_mutex);
    snprintf(g_babble_last_heard, sizeof(g_babble_last_heard), "%s", msg);
    pthread_mutex_unlock(&g_babble_dialog_mutex);
}

/* Zwraca aktualna odpowiedz przygotowana dla dzin_server_update(..., reply_to_send) */
static void dzin_babble_get_server_reply(char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    pthread_mutex_lock(&g_babble_dialog_mutex);
    snprintf(out, out_sz, "%s", g_babble_server_reply);
    pthread_mutex_unlock(&g_babble_dialog_mutex);
}

/* Wybiera bufor modelu: rola 0 -> model A (serwer), rola 1 -> model B (klient) */
static const uint8_t *dzin_babble_select_model_bytes(DzinDialogRole role, size_t *out_sz) {
    *out_sz = 0;

    if (role == DZIN_ROLE_SERVER) {
        if (g_dzin_model_a.bytes && g_dzin_model_a.byte_count > 0) {
            *out_sz = g_dzin_model_a.byte_count;
            return g_dzin_model_a.bytes;
        }
        if (g_dzin_model_b.bytes && g_dzin_model_b.byte_count > 0) {
            *out_sz = g_dzin_model_b.byte_count;
            return g_dzin_model_b.bytes;
        }
    } else {
        if (g_dzin_model_b.bytes && g_dzin_model_b.byte_count > 0) {
            *out_sz = g_dzin_model_b.byte_count;
            return g_dzin_model_b.bytes;
        }
        if (g_dzin_model_a.bytes && g_dzin_model_a.byte_count > 0) {
            *out_sz = g_dzin_model_a.byte_count;
            return g_dzin_model_a.bytes;
        }
    }

    if (onnx_model_buffer && onnx_model_size > 0) {
        *out_sz = (size_t)onnx_model_size;
        return onnx_model_buffer;
    }
    return NULL;
}

static void dzin_babble_generate_for_role(char *out,
                                          size_t out_sz,
                                          DzinDialogRole role,
                                          int gen,
                                          long step,
                                          uint32_t peer_hash) {
    static const char *alfabet = "abcdefghijklmnopqrstuvwxyz~|.1234567890 \"\"\n*()+#@?<>{}%";
    size_t alpha_len = strlen(alfabet);
    if (!out || out_sz == 0 || alpha_len == 0) return;
    if (gen < 1) gen = 1;

    size_t m_sz = 0;
    const uint8_t *m_buf = dzin_babble_select_model_bytes(role, &m_sz);

    uint32_t role_tag = (role == DZIN_ROLE_SERVER) ? 0xA11CE001u : 0xB0B00002u;
    long idx = step + (long)(peer_hash & 0x3FFFFFu) + ((role == DZIN_ROLE_SERVER) ? 101L : 4099L);

    uint8_t sample = (uint8_t)(gen * 37 + ((int)role * 97) + (int)(idx & 0xFF));
    if (m_buf && m_sz > 0) {
        long pos = idx % (long)m_sz;
        if (pos < 0) pos += (long)m_sz;
        sample = m_buf[pos];
    }

    uint32_t state = dzin_babble_mix32((uint32_t)gen * 0x9e3779b9U ^
                                      (uint32_t)idx ^
                                      ((uint32_t)sample * 2654435761U) ^
                                      peer_hash ^
                                      role_tag);

    size_t max_chars = out_sz - 1;
    if (max_chars > 127) max_chars = 127;
    if (max_chars == 0) {
        out[0] = '\0';
        return;
    }

    size_t target_chars = (size_t)(6 + (gen % 22));
    if (target_chars > max_chars) {
        target_chars = max_chars;
    }

    char stream[128];
    size_t pos_out = 0;

    for (size_t i = 0; i < target_chars && pos_out + 1 < sizeof(stream); i++) {
        uint8_t net_byte = sample;
        if (m_buf && m_sz > 0) {
            long p = (idx + (long)i * (1 + (gen % 7)) + (long)(peer_hash & 0x7F)) % (long)m_sz;
            if (p < 0) p += (long)m_sz;
            net_byte ^= m_buf[p];
        }

        state = dzin_babble_mix32(state + (uint32_t)net_byte * 131U + (uint32_t)i * 17U);

        if (gen >= 3 && i > 0 && pos_out + 2 < sizeof(stream) &&
            (state % 5U) == 0U && stream[pos_out - 1] != ' ') {
            stream[pos_out++] = ' ';
        }

        size_t a_idx = (size_t)(state % (uint32_t)alpha_len);
        stream[pos_out++] = alfabet[a_idx];
    }
    stream[pos_out] = '\0';

    snprintf(out, out_sz, "%s", stream);
}

/* Jeden krok dialogu (wywolywany co 5 s z main_loop bez limitu iteracji) */
static void dzin_babble_tick(char *last_thought_out, size_t last_thought_sz, int *scroll_offset_ptr) {
    static int s_gen = 1;
    static long s_step = 0;

    s_step++;
    if (s_step % 4 == 0) {
        s_gen++;
    }

    pthread_mutex_lock(&ocean_mutex);
    if (onnx_model_size > 0) {
        ocean_index = (ocean_index + 1) % onnx_model_size;
        if (ocean_index < 0) ocean_index += onnx_model_size;
    } else {
        ocean_index++;
    }
    pthread_mutex_unlock(&ocean_mutex);

    pthread_mutex_lock(&g_babble_dialog_mutex);
    uint32_t peer_h = dzin_babble_hash32(g_babble_last_heard);
    g_babble_turn_counter++;
    int turn_no = g_babble_turn_counter;
    pthread_mutex_unlock(&g_babble_dialog_mutex);

    char client_line[LINE_LEN];
    char server_line[LINE_LEN];

    dzin_babble_generate_for_role(client_line, sizeof(client_line), DZIN_ROLE_CLIENT, s_gen, s_step, peer_h);
    dzin_babble_generate_for_role(server_line, sizeof(server_line), DZIN_ROLE_SERVER, s_gen, s_step + 17L, peer_h);

    pthread_mutex_lock(&g_babble_dialog_mutex);
    snprintf(g_babble_server_reply, sizeof(g_babble_server_reply), "%s", server_line);
    pthread_mutex_unlock(&g_babble_dialog_mutex);

    if (last_thought_out && last_thought_sz > 0 && client_line[0] != '\0') {
        snprintf(last_thought_out, last_thought_sz, "%s", client_line);
    }

    char ui_line[LINE_LEN];
    snprintf(ui_line, sizeof(ui_line), "[DIALOG #%d g%d] B->A: %s | A->B: %s",
             turn_no, s_gen, client_line, server_line);
    push_to_global_output(ui_line);

    (void)dzin_client_send(client_line);
    check_and_reward_genie_thought(client_line);

    if (scroll_offset_ptr) {
        *scroll_offset_ptr = 0;
    }

    dzin_atomic_molecular_mutation(&trained_model, 0.3f);
}

#endif /* DZIN_BABBLE_H */
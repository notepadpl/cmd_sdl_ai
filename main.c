
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <pthread.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <SDL2/SDL_net.h>
#include "dzin_quake_4.h"
#include"telnet.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include "dzin_core.h"
#include "dzin_io.h"
#include "dzin_server.h"
#include "dzin_client.h"
#include "model_loader.h"
#include "dzin_dual_models.h"
#include "dzin_babble.h"
#include "dzin_html.h"
#include "telnet_srv_sdl.h"
//#include "sip_mod.h"
/* Ostatnia myśl Dżina */
 
static char g_last_genie_thought[LINE_LEN] = "a4a4";

static void set_genie_thought(const char* thought) {
    if (!thought || thought[0] == '\0') return;
    snprintf(g_last_genie_thought, sizeof(g_last_genie_thought), "%s", thought);
}

static void append_prefixed_to_user_console(const char* prefix, const char* msg) {
    if (!msg || msg[0] == '\0') return;
    char buf[LINE_LEN];
    snprintf(buf, sizeof(buf), "%s%s", prefix ? prefix : "", msg);
    push_to_global_output(buf);
}

/* Obok g_last_genie_thought w main.c */
//static DzinQuakeConsole quake_console;
static DzinQuakeConsole console;
static TelnetSdlConsole tconsole;
static TelnetSrvSdlConsole stconsole;
void main_loop(void* arg) {
    struct AppState* state = (struct AppState*)arg;
    SDL_Event e;
    while (SDL_PollEvent(&e) != 0) {
        if (e.type == SDL_QUIT) {
            state->quit = 1;
#ifdef __EMSCRIPTEN__
            emscripten_cancel_main_loop();
#endif
            continue;
        }
if (srv_sdl_handle_event(&stconsole, &e, OKNO_SZEROKOSC, OKNO_WYSOKOSC)) {
    continue;
}
if (ts_handle_event(&tconsole, &e, OKNO_SZEROKOSC, OKNO_WYSOKOSC)){
	 continue;
	 }
              if (dqc_handle_event(&console, &e, OKNO_SZEROKOSC, OKNO_WYSOKOSC)) {
            continue;
        }

        if (e.type == SDL_MOUSEBUTTONDOWN) {
            SDL_StartTextInput();
        } else if (e.type == SDL_TEXTINPUT) {
            size_t len = strlen(state->userInput);
            if (len + strlen(e.text.text) < 280) {
                strcat(state->userInput, e.text.text);
            }
        } else if (e.type == SDL_KEYDOWN) {
            size_t len = strlen(state->userInput);
            if (e.key.keysym.sym == SDLK_BACKSPACE && len > 0) {
                state->userInput[len - 1] = '\0';
            } else if (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_KP_ENTER) {
                if (len > 0) {
                    dzin_client_send(state->userInput);
                    parse_and_learn_command(state->userInput, "USER", 1);
                    state->userInput[0] = '\0';
                    state->scroll_offset = 0;
                }
            } else if (e.key.keysym.sym == SDLK_DOWN) {
                if (state->scroll_offset >= 2) state->scroll_offset -= 2;
                else state->scroll_offset = 0;
            } else if (e.key.keysym.sym == SDLK_UP) {
                state->scroll_offset += 2;
            }
        }
    }

/* --- SERWER <-> KLIENT --- */
  char srv_in[LINE_LEN];
char cli_in[LINE_LEN];
char srv_reply_now[LINE_LEN];

dzin_babble_get_server_reply(srv_reply_now, sizeof(srv_reply_now));

#ifndef __EMSCRIPTEN__
if (dzin_server_update(srv_in, LINE_LEN, srv_reply_now)) {
    push_to_stm(srv_in);
    dzin_babble_on_incoming(srv_in);
    check_and_reward_genie_thought(srv_in);
    emit_dzin_reply("[SERWER] ", srv_in);
    state->scroll_offset = 0;
    dzin_atomic_molecular_mutation(&trained_model, 0.25f);
}
#endif

if (dzin_client_update(cli_in, LINE_LEN)) {
    push_to_stm(cli_in);
    dzin_babble_on_incoming(cli_in);
    check_and_reward_genie_thought(cli_in);
    append_prefixed_to_user_console("[KLIENT] ", cli_in);
    state->scroll_offset = 0;
}
static Uint32 last_babble_ms = 0;
    Uint32 now_ms = SDL_GetTicks();
    if (last_babble_ms == 0) {
        last_babble_ms = now_ms;
    }
    if ((Uint32)(now_ms - last_babble_ms) >= 5000U) {
        last_babble_ms = now_ms;
        dzin_babble_tick(g_last_genie_thought, sizeof(g_last_genie_thought), &state->scroll_offset);
    } 
    /* 1. Czyszczenie klatki */
    SDL_SetRenderDrawColor(state->renderer, 0, 0, 0, 255);
    SDL_RenderClear(state->renderer);
    

    /* 2. Siatka 3D */
    state->rotacja += 0.01f;
    float c = cosf(state->rotacja);
    float s = sinf(state->rotacja);

    int sx[300], sy[300];
    for (int i = 0; i < state->liczba_wezlow; i++) {
        float x1 = state->siec[i].x * c - state->siec[i].z * s;
        float z1 = state->siec[i].x * s + state->siec[i].z * c;
        float y1 = state->siec[i].y;

        float z_kamery = z1 + 400.0f;
        float skala = 300.0f / z_kamery;

        sx[i] = (int)(OKNO_SZEROKOSC / 2 + x1 * skala);
        sy[i] = (int)((OKNO_WYSOKOSC - 130) + y1 * skala);
    }

    SDL_SetRenderDrawColor(state->renderer, 0, 100, 0, 160);
    for (int i = 0; i < state->liczba_wezlow; i++) {
        int n1 = (i + 1) % state->liczba_wezlow;
        int n2 = (i + 15) % state->liczba_wezlow;
        SDL_RenderDrawLine(state->renderer, sx[i], sy[i], sx[n1], sy[n1]);
        if (i % 2 == 0) {
            SDL_RenderDrawLine(state->renderer, sx[i], sy[i], sx[n2], sy[n2]);
        }
    }

    for (int i = 0; i < state->liczba_wezlow; i++) {
        uint8_t b = state->siec[i].b;
        if (b >= 32 && b <= 126) {
            SDL_SetRenderDrawColor(state->renderer, 0, 255, 0, 255);
        } else {
            SDL_SetRenderDrawColor(state->renderer, 50, 205, 50, 255);
        }
        SDL_Rect kropka = {sx[i] - 2, sy[i] - 2, 5, 5};
        SDL_RenderFillRect(state->renderer, &kropka);
    }
       /* 3. Napisy glowne */
    if (state->font) {
        SDL_Color userTextColor = { 0, 255, 0, 255 };
        SDL_Color inputTextColor = { 150, 255, 150, 255 };
        int line_h = TTF_FontLineSkip(state->font);
        if (line_h <= 0) line_h = 22;
        int y = 15;

        pthread_mutex_lock(&ui_mutex);
        int visible_lines = 22;
        int end_idx = global_output_count - state->scroll_offset;
        if (end_idx > global_output_count) end_idx = global_output_count;
        if (end_idx < 0) end_idx = 0;

        int start_idx = end_idx - visible_lines;
        if (start_idx < 0) start_idx = 0;

        for (int i = start_idx; i < end_idx; i++) {
            if (globalOutputLines[i][0] == '\0') continue;
            if (y < OKNO_WYSOKOSC - 100) {
                dqc_draw_red_text(state->renderer, state->font, globalOutputLines[i], userTextColor, 15, y);
            }
            y += line_h + 2;
        }
        pthread_mutex_unlock(&ui_mutex);

        y = OKNO_WYSOKOSC - 70;
        SDL_SetRenderDrawColor(state->renderer, 0, 140, 0, 255);
        SDL_RenderDrawLine(state->renderer, 15, y, OKNO_SZEROKOSC - 15, y);
        y += 10;

        int cursorVisible = ((state->frame_counter / 30) % 2) == 0;
        char promptLine[300];
        snprintf(promptLine, sizeof(promptLine), "> %s%s", state->userInput, cursorVisible ? "_" : " ");
        dqc_draw_red_text(state->renderer, state->font, promptLine, inputTextColor, 15, y);
    
        srv_sdl_draw_text(state->renderer, state->font, promptLine, inputTextColor, 15, y);
        ts_draw_text(state->renderer, state->font, promptLine, inputTextColor, 15, y);
    }
  ts_update(&tconsole, 0.016f);
        ts_render(&tconsole, state->renderer, state->font, OKNO_SZEROKOSC, OKNO_WYSOKOSC);
    /* 4. Wysuwana konsola Quake na wierzchu */
    /*consola serv telnet*/
    srv_sdl_update(&stconsole, 0.016f);
    srv_sdl_render(&stconsole, state->renderer, state->font, OKNO_SZEROKOSC, OKNO_WYSOKOSC);
    dqc_update(&console, 0.016f);
    dqc_render(&console, state->renderer, state->font, OKNO_SZEROKOSC, OKNO_WYSOKOSC);

    SDL_RenderPresent(state->renderer);
}

int main(int argc, char* args[]) {
	/*
dzin_models_load_pair((argc >= 2 && args[1]) ? args[1] : "chars_compact.bin",
                          (argc >= 3 && args[2]) ? args[2] : "network_anomaly.bin");*/
const char *model1 = (argc >= 4 && args[3] && args[3][0] != '\0')
                             ? args[3]
                             : "chars_compact.bin";
    const char *model2 = (argc >= 5 && args[4] && args[4][0] != '\0')
                             ? args[4]
                             : "network_anomaly.bin";

    dzin_models_load_pair(model1, model2);
    if (!onnx_model_buffer || onnx_model_size <= 0) {
        onnx_model_size = 256;
        onnx_model_buffer = (uint8_t*)malloc((size_t)onnx_model_size);
        if (onnx_model_buffer) {
            for (int i = 0; i < onnx_model_size; i++) {
                onnx_model_buffer[i] = (uint8_t)i;
            }
        }
    }

    pthread_t term_thread;
    if (pthread_create(&term_thread, NULL, background_terminal_thread, NULL) == 0) {
        pthread_detach(term_thread);
    }

    if (SDL_Init(SDL_INIT_VIDEO) < 0) return -1;
    if (TTF_Init() == -1) return -1;
    if (SDLNet_Init() < 0) return -1;

    SDL_Window* window = SDL_CreateWindow(
        "Matrix AI Pure C Observer",
        SDL_WINDOWPOS_UNDEFINED,
        SDL_WINDOWPOS_UNDEFINED,
        OKNO_SZEROKOSC,
        OKNO_WYSOKOSC,
        SDL_WINDOW_SHOWN
    );
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);

    TTF_Font* font = TTF_OpenFont("rubik-black.font", 18);
    if (!font) font = TTF_OpenFont("font.ttf", 18);
    if (!font) font = TTF_OpenFont("assets/lazy.ttf", 24);
  /* 4. W main() — inicjalizacja &tconsole i opcjonalne połączenie z argumentów */
ts_init(&tconsole);
dqc_init(&console);
srv_sdl_init(&stconsole);
if (argc >= 3 && args[1] && args[2]) {
    ts_connect(&tconsole, args[1], args[2]);
}
    #ifndef __EMSCRIPTEN__
    dzin_server_init(4444);
#endif
dzin_client_init("127.0.0.1", 4444);
DzinQuakeConsole quake_console;
dqc_init(&quake_console);
    pthread_mutex_lock(&ui_mutex);
    global_output_count = 0;
    snprintf(globalOutputLines[global_output_count++], LINE_LEN, "wpisz -h Serwer odpowiada na konsoli uzytkownika. wpisz -h ");
    pthread_mutex_unlock(&ui_mutex);

    int liczba_wezlow = 300;
    Wezel *siec = (Wezel*)malloc((size_t)liczba_wezlow * sizeof(Wezel));

    if (siec && onnx_model_buffer && onnx_model_size > 0) {
        for (int i = 0; i < liczba_wezlow; i++) {
            long idx = (i * onnx_model_size) / liczba_wezlow;
            float kat_siatki = (float)i * 0.2f;
            siec[i].x = cosf(kat_siatki) * 120.0f + ((i % 5) - 2) * 20.0f;
            siec[i].y = (float)((i / 15) - 5) * 20.0f;
            siec[i].z = sinf(kat_siatki) * 120.0f + ((i / 5) % 5) * 20.0f;
            siec[i].b = onnx_model_buffer[idx % onnx_model_size];
        }
    }

    SDL_StartTextInput();
    struct AppState state = {
        .renderer = renderer,
        .font = font,
        .siec = siec,
        .liczba_wezlow = liczba_wezlow,
        .userInput = {0},
        .rotacja = 0.0f,
        .frame_counter = 0,
        .scroll_offset = 0,
        .quit = 0
    };

#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop_arg(main_loop, &state, 0, 1);
#else
    while (!state.quit) {
        main_loop(&state);
        SDL_Delay(16);
    }

    SDL_StopTextInput();

    if (onnx_model_buffer) free(onnx_model_buffer);
    if (siec) free(siec);
    if (font) TTF_CloseFont(font);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
  dzin_client_close();
 dzin_server_close();
 srv_sdl_destroy(&stconsole);
       ts_destroy(&tconsole);
       dzin_models_free_pair();
    SDLNet_Quit();
    TTF_Quit();
    SDL_Quit();
#endif

    return 0;
}
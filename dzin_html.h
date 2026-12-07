#ifndef DZIN_HTML_H
#define DZIN_HTML_H

#include <stdio.h>
#include <string.h>

#ifndef LINE_LEN
#define LINE_LEN 512
#endif

extern void push_to_global_output(const char *line);
extern void parse_and_learn_command(const char *raw_input, const char *source_name, int force_display);

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

EM_JS(void, js_on_dzin_reply, (const char *msg), {
    if (!msg) return;
    const text = UTF8ToString(msg);
    if (typeof window.onDzinReply === 'function') {
        window.onDzinReply(text);
    }
});
#endif

static inline void emit_dzin_reply(const char *prefix, const char *msg) {
    if (!msg || msg[0] == '\0') return;
    char full_msg[LINE_LEN];
    snprintf(full_msg, sizeof(full_msg), "%s%s", prefix ? prefix : "", msg);
    push_to_global_output(full_msg);
#ifdef __EMSCRIPTEN__
    js_on_dzin_reply(full_msg);
#endif
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
void zewnetrzny_input_ai(const char *user_text) {
    if (!user_text || user_text[0] == '\0') return;
    parse_and_learn_command(user_text, "USER-WEB", 1);
}

#endif /* DZIN_HTML_H */

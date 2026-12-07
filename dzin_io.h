#ifndef DZIN_IO_H
#define DZIN_IO_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

// #include "dzin_server.h"
#include "dzin_client.h"
#include "dzin_core.h"
#include "serverc4.h"
#include "press_dzin.h"
#include "bin_dzin.h"
// #include "dzin_sip_2a.h"
#include "netstat.h"
#include "dzin_term.h"
#include "dzin_html.h"
#include "dzin_fetch.h"

void push_to_global_output(const char *line);
void parse_and_learn_command(const char *raw_input, const char *source_name, int force_display);

static void append_ui_line_locked(const char *msg)
{
	if (!msg || msg[0] == '\0' || MAX_LINES <= 0)
		return;

	if (global_output_count < MAX_LINES)
	{
		snprintf(globalOutputLines[global_output_count++], LINE_LEN, "%s", msg);
	}
	else
	{
		memmove(globalOutputLines[0], globalOutputLines[1], (size_t) (MAX_LINES - 1) * LINE_LEN);
		snprintf(globalOutputLines[MAX_LINES - 1], LINE_LEN, "%s", msg);
	}
}

void push_to_global_output(const char *line)
{
	if (!line)
		return;

	char copy[LINE_LEN];
	snprintf(copy, sizeof(copy), "%s", line);
	size_t len = strlen(copy);
	while (len > 0 && (copy[len - 1] == '\n' || copy[len - 1] == '\r'))
	{
		copy[--len] = '\0';
	}
	if (len == 0)
		return;

	pthread_mutex_lock(&ui_mutex);
	append_ui_line_locked(copy);
	pthread_mutex_unlock(&ui_mutex);

#ifdef __EMSCRIPTEN__
	js_on_dzin_reply(copy);
#endif
}

char *run_system_command(const char *cmd)
{
	if (!cmd || cmd[0] == '\0')
		return NULL;

	char full_cmd[2048];
	int n = snprintf(full_cmd, sizeof(full_cmd),
					 "export PATH=\"/busybox-virtual:/assets/busybox:/data/user/0/com.n0n3m4.droidc/files:/data/user/0/com.n0n3m4.droidc/files/gcc/bin:$PATH\"; %s </dev/null 2>&1",
					 cmd);
	if (n < 0 || (size_t) n >= sizeof(full_cmd))
	{
		return NULL;
	}

	FILE *fp = popen(full_cmd, "r");
	if (!fp)
		return NULL;

	size_t buffer_size = 4096;
	size_t total_len = 0;
	char *buffer = (char *)malloc(buffer_size);
	if (!buffer)
	{
		pclose(fp);
		return NULL;
	}

	char chunk[4024];
	size_t bytes_read;
	while ((bytes_read = fread(chunk, 1, sizeof(chunk), fp)) > 0)
	{
		if (total_len + bytes_read + 1 > buffer_size)
		{
			size_t next_size = buffer_size * 2;
			while (next_size < total_len + bytes_read + 1)
			{
				next_size *= 2;
			}
			char *new_buffer = (char *)realloc(buffer, next_size);
			if (!new_buffer)
			{
				free(buffer);
				pclose(fp);
				return NULL;
			}
			buffer = new_buffer;
			buffer_size = next_size;
		}
		memcpy(buffer + total_len, chunk, bytes_read);
		total_len += bytes_read;
	}

	buffer[total_len] = '\0';
	pclose(fp);
	return buffer;
}

typedef struct
{
	char *cmd;
} TermArgs;

static void *dzin_term_thread_func(void *arg)
{
	TermArgs *targs = (TermArgs *) arg;
	char *raw = (targs && targs->cmd) ? targs->cmd : NULL;

	const char *args_part = "";
	if (raw && strncmp(raw, "term ", 5) == 0)
	{
		args_part = raw + 5;
		while (*args_part == ' ' || *args_part == '\t')
		{
			args_part++;
		}
	}

	pthread_mutex_lock(&ui_mutex);
	if (*args_part != '\0')
	{
		char start_msg[LINE_LEN];
		snprintf(start_msg, sizeof(start_msg), "[TERM] Start w tle: %s", args_part);
		append_ui_line_locked(start_msg);
	}
	else
	{
		append_ui_line_locked("[TERM] Start terminala w tle...");
	}
	pthread_mutex_unlock(&ui_mutex);

	int rc = 0;
	if (*args_part != '\0')
	{
		char line_copy[DZIN_TERM_LINE_CAP];
		snprintf(line_copy, sizeof(line_copy), "%s", args_part);

		char *argv_term[DZIN_TERM_ARGV_CAP];
		int argc_term = dzin_split_argv(line_copy, argv_term, DZIN_TERM_ARGV_CAP);

		if (argc_term > 0)
		{
			dzin_ensure_android_path();
			int builtin_rc = dzin_exec_builtin(argc_term, argv_term);
			if (builtin_rc == 0)
			{
				dzin_exec_external(argv_term);
			}
		}
	}
	else
	{
		rc = dzin_term_run();
	}

	char end_msg[LINE_LEN];
	snprintf(end_msg, sizeof(end_msg), "[TERM] Zakonczono (kod: %d).", rc);
	pthread_mutex_lock(&ui_mutex);
	append_ui_line_locked(end_msg);
	pthread_mutex_unlock(&ui_mutex);

	if (targs)
	{
		free(targs->cmd);
		free(targs);
	}
	return NULL;
}

static void *server_thread_func(void *arg)
{
	int srv_port = 8080;
	if (arg)
	{
		srv_port = *(int *)arg;
		free(arg);
	}

	char port_str[16];
	snprintf(port_str, sizeof(port_str), "%d", srv_port);
	char *argv_server[] = { "serverc", port_str, NULL };

	serverc(2, argv_server);
	return NULL;
}

typedef struct
{
	char *cmd;
} PressArgs;

static void *press_thread_func(void *arg)
{
	PressArgs *pargs = (PressArgs *) arg;
	if (!pargs)
		return NULL;

	char *argv[32] = { 0 };
	int argc = 0;

	if (pargs->cmd)
	{
		char *saveptr = NULL;
		char *token = strtok_r(pargs->cmd, " \t\r\n", &saveptr);
		while (token != NULL && argc < 32)
		{
			argv[argc++] = token;
			token = strtok_r(NULL, " \t\r\n", &saveptr);
		}
	}

	if (argc > 0)
	{
		press(argc, argv);
	}

	free(pargs->cmd);
	free(pargs);
	return NULL;
}

void parse_and_learn_command(const char *raw_input, const char *source_name, int force_display)
{
	if (!raw_input || raw_input[0] == '\0')
		return;

	if (strcmp(raw_input, "term") == 0 || strncmp(raw_input, "term ", 5) == 0)
	{
		TermArgs *targs = (TermArgs *) malloc(sizeof(TermArgs));
		if (!targs)
			return;

		targs->cmd = strdup(raw_input);
		if (!targs->cmd)
		{
			free(targs);
			return;
		}

		pthread_t tth;
		if (pthread_create(&tth, NULL, dzin_term_thread_func, targs) == 0)
		{
			pthread_detach(tth);
		}
		else
		{
			free(targs->cmd);
			free(targs);
			push_to_global_output("[TERM] Blad tworzenia watku.");
		}
		return;
	}

	if (strcmp(raw_input, "server") == 0 || strncmp(raw_input, "server ", 7) == 0)
	{
		int custom_port = 8080;
		if (strncmp(raw_input, "server ", 7) == 0)
		{
			custom_port = atoi(raw_input + 7);
			if (custom_port <= 0 || custom_port > 65535)
				custom_port = 8080;
		}

		int *port_ptr = (int *)malloc(sizeof(int));
		if (!port_ptr)
			return;
		*port_ptr = custom_port;

		pthread_t sth;
		if (pthread_create(&sth, NULL, server_thread_func, port_ptr) == 0)
		{
			pthread_detach(sth);
			char msg[LINE_LEN];
			snprintf(msg, sizeof(msg), "[SERVER] Odpalono w tle na porcie %d.", custom_port);
			push_to_global_output(msg);
		}
		else
		{
			free(port_ptr);
		}
		return;
	}

	if (strcmp(raw_input, "press") == 0 || strncmp(raw_input, "press ", 6) == 0)
	{
		PressArgs *pargs = (PressArgs *) malloc(sizeof(PressArgs));
		if (!pargs)
			return;

		pargs->cmd = strdup(raw_input);
		if (!pargs->cmd)
		{
			free(pargs);
			return;
		}

		pthread_t pth;
		if (pthread_create(&pth, NULL, press_thread_func, pargs) == 0)
		{
			pthread_detach(pth);
		}
		else
		{
			free(pargs->cmd);
			free(pargs);
		}
		return;
	}

	if (strcmp(raw_input, "sip") == 0 || strncmp(raw_input, "sip ", 4) == 0)
	{
		push_to_global_output("[SIP] Inicjalizacja modulu SIP...");

		char input_copy[512];
		snprintf(input_copy, sizeof(input_copy), "%s", raw_input);

		char *argv_sip[9] = { NULL };
		int argc_sip = 0;
		char *saveptr = NULL;
		char *token = strtok_r(input_copy, " ", &saveptr);
		while (token != NULL && argc_sip < 8)
		{
			argv_sip[argc_sip++] = token;
			token = strtok_r(NULL, " ", &saveptr);
		}
		argv_sip[argc_sip] = NULL;

		char cnt_msg[LINE_LEN];
		snprintf(cnt_msg, sizeof(cnt_msg), "[SIP] Przekazano argumentow (argc): %d", argc_sip);
		push_to_global_output(cnt_msg);

		sip_main_2(argc_sip, argv_sip);
		push_to_global_output("[SIP] Zakonczono! Sprawdz sip.html");
		return;
	}

	if (strcmp(raw_input, "netstat") == 0)
	{
		char info_buf[LINE_LEN] = { 0 };
		dzin_netstat_generate_html("netstat.html", info_buf, sizeof(info_buf));
		if (info_buf[0] != '\0')
		{
			push_to_global_output(info_buf);
		}
		return;
	}

	if (strncmp(raw_input, "fetch ", 6) == 0)
	{
		const char *url = raw_input + 6;
		char curl_cmd[512];
		int cn = snprintf(curl_cmd, sizeof(curl_cmd), "curl -s -L \"%s\" -o fetched_web.dat", url);

		pthread_mutex_lock(&ui_mutex);
		global_output_count = 0;
		char start_net[LINE_LEN];
		snprintf(start_net, sizeof(start_net), "[NET] Pobieranie: %s", url);
		append_ui_line_locked(start_net);
		pthread_mutex_unlock(&ui_mutex);

		if (cn < 0 || (size_t) cn >= sizeof(curl_cmd))
		{
			push_to_global_output("[NET] Adres URL za dlugi.");
			return;
		}

		int ret = system(curl_cmd);
		if (ret == 0)
		{
			load_new_ocean_source("fetched_web.dat");
			push_to_global_output("[NET] Sukces! Zapisano linki do success.html");
			push_to_global_output("[NET] AI przelaczylo ocean na kod strony.");
		}
		else
		{
			push_to_global_output("[NET] Blad pobierania strony.");
		}
		return;
	}

	if (strcmp(raw_input, "-h") == 0)
	{
		pthread_mutex_lock(&ui_mutex);

		global_output_count = 0;
		append_ui_line_locked("RUNY IA");
		append_ui_line_locked("TRIANGLE");
		append_ui_line_locked("∆∆∆∆∆");
		append_ui_line_locked("TRIANGLE");
		append_ui_line_locked("TYLDA");
		append_ui_line_locked("~~~~~~");
		append_ui_line_locked("PROCENT");
		append_ui_line_locked("%%%%%%");
		append_ui_line_locked("PROCENT");
		append_ui_line_locked("fetch <URL>");
		append_ui_line_locked("linki page success.html");
		append_ui_line_locked("server [port]");
		append_ui_line_locked("srever 8080");
		append_ui_line_locked("open chrome page 127.0.0.1:8080");
		append_ui_line_locked(" press <url>");				append_ui_line_locked("TRIANGLE");
		append_ui_line_locked("∆∆∆∆∆");
		append_ui_line_locked
			("fuzze url ! delete ! warning scan page defalut hole and sawe to report.html");			append_ui_line_locked("%%%%%%");
		append_ui_line_locked("PROCENT");
		append_ui_line_locked("sip <url> -c curl mlde -s scan port and crash app");
		append_ui_line_locked("sip <url> -c curl mode -s scan port and crash app");
		append_ui_line_locked("netstat");
		append_ui_line_locked("write addr to netstat.html");
		append_ui_line_locked("term <cmd>");
		append_ui_line_locked("term <cmd>");
			append_ui_line_locked("RUNY IA");
		append_ui_line_locked("TRIANGLE");
		append_ui_line_locked("TYLDA");
		append_ui_line_locked("to co zostalo spisane w czasach AI zostalo zapisane");
append_ui_line_locked("odkryj prastare runy ia ~~~~∆∆∆∆∆∆%%%%%€€€");

		pthread_mutex_unlock(&ui_mutex);
		return;
	}

	char *res = run_system_command(raw_input);
	int command_failed = 0;
	int total_len = 0;

	if (res)
	{
		char *scan_copy = strdup(res);
		if (scan_copy)
		{
			char *saveptr = NULL;
			char *line = strtok_r(scan_copy, "\n", &saveptr);
			while (line != NULL)
			{
				total_len += (int)strlen(line);
				line = strtok_r(NULL, "\n", &saveptr);
			}
			free(scan_copy);
		}
	}
	else
	{
		command_failed = 1;
	}

	if (force_display)
	{
		pthread_mutex_lock(&ui_mutex);
		global_output_count = 0;
		char hdr[LINE_LEN];
		snprintf(hdr, sizeof(hdr), "[%s] $ %s", source_name ? source_name : "CMD", raw_input);
		append_ui_line_locked(hdr);

		if (res)
		{
			char *saveptr = NULL;
			char *line = strtok_r(res, "\n", &saveptr);
			while (line != NULL)
			{
				append_ui_line_locked(line);
				line = strtok_r(NULL, "\n", &saveptr);
			}
		}
		else
		{
			append_ui_line_locked("Blad wykonania / Brak wyniku.");
		}
		global_last_output_len = total_len > 0 ? total_len : 1;
		pthread_mutex_unlock(&ui_mutex);
	}
	else
	{
		pthread_mutex_lock(&ui_mutex);
		global_last_output_len = total_len > 0 ? total_len : 1;
		pthread_mutex_unlock(&ui_mutex);
	}

	if (res)
	{
		free(res);
	}

	dzin_atomic_molecular_mutation(&trained_model, command_failed ? 0.9f : 0.4f);
}

void write_success_state(int gen, const char *source, const char *successful_cmd)
{
	pthread_mutex_lock(&file_rw_mutex);
	FILE *sf = fopen("success.txt", "a+");
	if (sf)
	{
		fprintf(sf, "[SUCCESS] GEN: %d | SOURCE: %s | CMD: %s\n",
				gen, source ? source : "?", successful_cmd ? successful_cmd : "?");
		fclose(sf);
	}
	pthread_mutex_unlock(&file_rw_mutex);
}

void check_and_reward_genie_thought(const char *thought)
{
	if (!thought)
		return;

	char target_cmd[32] = "";
	if (strstr(thought, "ls") != NULL)
	{
		snprintf(target_cmd, sizeof(target_cmd), "ls -la");
	}
	else if (strstr(thought, "pwd") != NULL)
	{
		snprintf(target_cmd, sizeof(target_cmd), "pwd");
	}
	else if (strstr(thought, "date") != NULL)
	{
		snprintf(target_cmd, sizeof(target_cmd), "date");
	}

	if (target_cmd[0] != '\0')
	{
		char mag_line[LINE_LEN];
		snprintf(mag_line, sizeof(mag_line), "[MAGIA] Dzin wydukal komende: %s", target_cmd);
		push_to_global_output(mag_line);

		char *res = run_system_command(target_cmd);
		if (res)
		{
			char *saveptr = NULL;
			char *line = strtok_r(res, "\n", &saveptr);
			while (line != NULL)
			{
				char out_line[LINE_LEN];
				snprintf(out_line, sizeof(out_line), " > %s", line);
				push_to_global_output(out_line);
				line = strtok_r(NULL, "\n", &saveptr);
			}
			free(res);
		}

		dzin_atomic_molecular_mutation(&trained_model, 0.1f);
		write_success_state(trained_model.generation, "GENIE-MAGIC", target_cmd);
	}
}

void *background_terminal_thread(void *arg)
{
	(void)arg;
	char input_buf[256];

	while (fgets(input_buf, sizeof(input_buf), stdin) != NULL)
	{
		input_buf[strcspn(input_buf, "\r\n")] = '\0';
		if (input_buf[0] != '\0')
		{
			parse_and_learn_command(input_buf, "TERM-2", 0);
		}
	}
	return NULL;
}

#endif /* DZIN_IO_H */

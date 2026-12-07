#include <stdio.h>
#include "dzin_tele.h"

int main(int argc, char **argv) {
    const char *ip   = (argc > 1) ? argv[1] : "127.0.0.1";
    const char *port = (argc > 2) ? argv[2] : "2323";
    const char *cmd  = (argc > 3) ? argv[3] : "uname -a";
    fflush(stdout);
    return dt_serve_client(ip, port, cmd);
}
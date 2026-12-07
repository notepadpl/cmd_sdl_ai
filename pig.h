#ifndef PIG_H
#define PIG_H
int pig(int argv, const char*argc) {
__asm__("\t.arch armv8-a\n");
__asm__("\t.section\t.rodata\n");
__asm__("\t.align\t3\n");
__asm__(".LC_conn:\n");
__asm__("\t.string\t\"Connected...\\n\"\n");
__asm__(".LC_closed:\n");
__asm__("\t.string\t\"\\nConnection closed.\\n\"\n");
__asm__(".LC_pig:\n");
__asm__("\t.string\t\"   _._ _..._ .-,\\n  { / `-.   ,-'  }\\n { ( o   ) (   o  ) }\\n  \\\\ `-.  -.-  ,-' /\\n   `-. `-...-' ,-'\\n      `-.   ,-'\\n         `-'\\n\"\n");
__asm__(".LC_ehlo:\n");
__asm__("\t.string\t\"EHLO client.local\\r\\n\"\n");
__asm__("\t.text\n");
__asm__("\t.align\t2\n");
/*__asm__("\t.global\tmain\n");
__asm__("\t.type\tmain, %function\n");
__asm__("main:\n");*/
__asm__("\tsub\tsp, sp, #2240\n");
__asm__("\tstp\tx29, x30, [sp]\n");
__asm__("\tmov\tx29, sp\n");
__asm__("\tstr\tw0, [sp, #16]\n");
__asm__("\tstr\tx1, [sp, #24]\n");

/* Wyzeruj flage odpowiedzi serwera @ [x29, #-2136] */
__asm__("\tsub\tx12, x29, #2136\n");
__asm__("\tstr\twzr, [x12]\n");

/* Domyslny port 23 -> big-endian 0x0017 */
__asm__("\tmov\tw10, #0x1700\n");

/* Opcjonalny port z argv[2] */
__asm__("\tldr\tw0, [sp, #16]\n");
__asm__("\tcmp\tw0, #3\n");
__asm__("\tblt\t.Lparse_ip\n");
__asm__("\tldr\tx1, [sp, #24]\n");
__asm__("\tldr\tx2, [x1, #16]\n");
__asm__("\tcbz\tx2, .Lparse_ip\n");
__asm__("\tmov\tw3, #0\n");
__asm__(".Lport_loop:\n");
__asm__("\tldrb\tw4, [x2], #1\n");
__asm__("\tcbz\tw4, .Lport_done\n");
__asm__("\tsub\tw4, w4, #48\n");
__asm__("\tcmp\tw4, #9\n");
__asm__("\tbhi\t.Lparse_ip\n");
__asm__("\tmov\tw5, #10\n");
__asm__("\tmul\tw3, w3, w5\n");
__asm__("\tadd\tw3, w3, w4\n");
__asm__("\tb\t.Lport_loop\n");
__asm__(".Lport_done:\n");
__asm__("\tand\tw3, w3, #0xffff\n");
__asm__("\trev16\tw10, w3\n");

/* Parsowanie IPv4 z argv[1] do [x29, #-28] */
__asm__(".Lparse_ip:\n");
__asm__("\tldr\tw0, [sp, #16]\n");
__asm__("\tcmp\tw0, #2\n");
__asm__("\tblt\t.Lerr_exit\n");
__asm__("\tldr\tx1, [sp, #24]\n");
__asm__("\tldr\tx2, [x1, #8]\n");
__asm__("\tcbz\tx2, .Lerr_exit\n");
__asm__("\tmov\tw6, #0\n");
__asm__("\tmov\tw7, #0\n");
__asm__("\tsub\tx11, x29, #28\n");
__asm__(".Lip_loop:\n");
__asm__("\tldrb\tw4, [x2], #1\n");
__asm__("\tcbz\tw4, .Lip_end_octet\n");
__asm__("\tcmp\tw4, #46\n");
__asm__("\tbeq\t.Lip_next_octet\n");
__asm__("\tsub\tw4, w4, #48\n");
__asm__("\tcmp\tw4, #9\n");
__asm__("\tbhi\t.Lerr_exit\n");
__asm__("\tmov\tw5, #10\n");
__asm__("\tmul\tw7, w7, w5\n");
__asm__("\tadd\tw7, w7, w4\n");
__asm__("\tcmp\tw7, #255\n");
__asm__("\tbhi\t.Lerr_exit\n");
__asm__("\tb\t.Lip_loop\n");
__asm__(".Lip_next_octet:\n");
__asm__("\tcmp\tw6, #3\n");
__asm__("\tbge\t.Lerr_exit\n");
__asm__("\tstrb\tw7, [x11, x6]\n");
__asm__("\tadd\tw6, w6, #1\n");
__asm__("\tmov\tw7, #0\n");
__asm__("\tb\t.Lip_loop\n");
__asm__(".Lip_end_octet:\n");
__asm__("\tcmp\tw6, #3\n");
__asm__("\tbne\t.Lerr_exit\n");
__asm__("\tstrb\tw7, [x11, x6]\n");

/* socket(AF_INET=2, SOCK_STREAM=1, 0) -> x8 = 198 */
__asm__("\tmov\tx0, #2\n");
__asm__("\tmov\tx1, #1\n");
__asm__("\tmov\tx2, #0\n");
__asm__("\tmov\tx8, #198\n");
__asm__("\tsvc\t#0\n");
__asm__("\tcmp\tx0, #0\n");
__asm__("\tblt\t.Lerr_exit\n");
__asm__("\tstur\tw0, [x29, #-4]\n");

/* sockaddr_in na [x29, #-32] (sin_family @ -32, sin_port @ -30, sin_addr @ -28) */
__asm__("\tmov\tw1, #2\n");
__asm__("\tsturh\tw1, [x29, #-32]\n");
__asm__("\tsturh\tw10, [x29, #-30]\n");

/* connect(sock, &addr, 16) -> x8 = 203 */
__asm__("\tldur\tw0, [x29, #-4]\n");
__asm__("\tsub\tx1, x29, #32\n");
__asm__("\tmov\tx2, #16\n");
__asm__("\tmov\tx8, #203\n");
__asm__("\tsvc\t#0\n");
__asm__("\tcmp\tx0, #0\n");
__asm__("\tblt\t.Lclose_err\n");

/* write(1, "Connected...\n", 13) -> x8 = 64 */
__asm__("\tadrp\tx1, .LC_conn\n");
__asm__("\tadd\tx1, x1, :lo12:.LC_conn\n");
__asm__("\tmov\tx2, #13\n");
__asm__("\tmov\tx0, #1\n");
__asm__("\tmov\tx8, #64\n");
__asm__("\tsvc\t#0\n");

/* Prosiak powitalny po udanym polaczeniu -> write(1, .LC_pig, 132), x8 = 64 */
__asm__("\tadrp\tx1, .LC_pig\n");
__asm__("\tadd\tx1, x1, :lo12:.LC_pig\n");
__asm__("\tmov\tx2, #132\n");
__asm__("\tmov\tx0, #1\n");
__asm__("\tmov\tx8, #64\n");
__asm__("\tsvc\t#0\n");

/* Wyslij "EHLO client.local\r\n" (19 bajtow) przez sendto -> x8 = 206 */
__asm__("\tldur\tw0, [x29, #-4]\n");
__asm__("\tadrp\tx1, .LC_ehlo\n");
__asm__("\tadd\tx1, x1, :lo12:.LC_ehlo\n");
__asm__("\tmov\tx2, #19\n");
__asm__("\tmov\tx3, #0\n");
__asm__("\tmov\tx4, #0\n");
__asm__("\tmov\tx5, #0\n");
__asm__("\tmov\tx8, #206\n");
__asm__("\tsvc\t#0\n");
__asm__("\tcmp\tx0, #0\n");
__asm__("\tblt\t.Lclose_err\n");

/* Petla glowna z ppoll -> x8 = 73 i timeoutem 2s */
__asm__(".Lpoll_loop:\n");
/* pollfd[0] = sockfd: fd @ -48, events @ -44, revents @ -42 */
__asm__("\tldur\tw0, [x29, #-4]\n");
__asm__("\tstur\tw0, [x29, #-48]\n");
__asm__("\tmov\tw1, #1\n");
__asm__("\tsturh\tw1, [x29, #-44]\n");
__asm__("\tsturh\twzr, [x29, #-42]\n");

/* pollfd[1] = stdin (0): fd @ -40, events @ -36, revents @ -34 */
__asm__("\tstur\twzr, [x29, #-40]\n");
__asm__("\tsturh\tw1, [x29, #-36]\n");
__asm__("\tsturh\twzr, [x29, #-34]\n");

/* struct __kernel_timespec (2s) @ [x29, #-2128] */
__asm__("\tmov\tx11, #2\n");
__asm__("\tsub\tx12, x29, #2128\n");
__asm__("\tstr\tx11, [x12]\n");
__asm__("\tstr\txzr, [x12, #8]\n");

__asm__("\tsub\tx0, x29, #48\n");
__asm__("\tmov\tx1, #2\n");
__asm__("\tmov\tx2, x12\n");
__asm__("\tmov\tx3, #0\n");
__asm__("\tmov\tx4, #8\n");
__asm__("\tmov\tx8, #73\n");
__asm__("\tsvc\t#0\n");
__asm__("\tcmp\tx0, #0\n");
__asm__("\tblt\t.Lclose_err\n");
__asm__("\tbne\t.Lpoll_have_events\n");

/* Timeout (x0 == 0): wypisz prosiaka tylko dopoki serwer nie odpowiedzial (lub wlaczono 'pig') */
__asm__("\tsub\tx12, x29, #2136\n");
__asm__("\tldr\tw11, [x12]\n");
__asm__("\tcbnz\tw11, .Lpoll_loop\n");

__asm__("\tadrp\tx1, .LC_pig\n");
__asm__("\tadd\tx1, x1, :lo12:.LC_pig\n");
__asm__("\tmov\tx2, #132\n");
__asm__("\tmov\tx0, #1\n");
__asm__("\tmov\tx8, #64\n");
__asm__("\tsvc\t#0\n");
__asm__("\tb\t.Lpoll_loop\n");

__asm__(".Lpoll_have_events:\n");
/* 1. Odbior z gniazda: revents @ -42 */
__asm__("\tldurh\tw0, [x29, #-42]\n");
__asm__("\tcbz\tw0, .Lcheck_stdin\n");
__asm__("\ttst\tw0, #1\n");
__asm__("\tbeq\t.Lclose_ok\n");

__asm__("\tldur\tw0, [x29, #-4]\n");
__asm__("\tsub\tx1, x29, #560\n");
__asm__("\tmov\tx2, #512\n");
__asm__("\tmov\tx8, #63\n");
__asm__("\tsvc\t#0\n");
__asm__("\tcmp\tx0, #0\n");
__asm__("\tble\t.Lclose_ok\n");

/* Jesli odebrano dokladnie 3 bajty i pierwszy to 255 (0xff) -> negocjacja IAC */
__asm__("\tcmp\tx0, #3\n");
__asm__("\tbne\t.Lwrite_rx\n");
__asm__("\tsub\tx11, x29, #560\n");
__asm__("\tldrb\tw12, [x11]\n");
__asm__("\tcmp\tw12, #255\n");
__asm__("\tbne\t.Lwrite_rx\n");

__asm__("\tldrb\tw13, [x11, #1]\n");
__asm__("\tldrb\tw14, [x11, #2]\n");
__asm__("\tmov\tw15, #255\n");
__asm__("\tstrb\tw15, [x11]\n");
__asm__("\tcmp\tw13, #253\n");
__asm__("\tbeq\t.Liac_wont\n");
__asm__("\tcmp\tw13, #251\n");
__asm__("\tbeq\t.Liac_dont\n");
__asm__("\tb\t.Lwrite_rx\n");

__asm__(".Liac_wont:\n");
__asm__("\tmov\tw16, #252\n");
__asm__("\tb\t.Liac_send\n");

__asm__(".Liac_dont:\n");
__asm__("\tmov\tw16, #254\n");

__asm__(".Liac_send:\n");
__asm__("\tstrb\tw16, [x11, #1]\n");
__asm__("\tstrb\tw14, [x11, #2]\n");
__asm__("\tldur\tw0, [x29, #-4]\n");
__asm__("\tmov\tx1, x11\n");
__asm__("\tmov\tx2, #3\n");
__asm__("\tmov\tx3, #0\n");
__asm__("\tmov\tx4, #0\n");
__asm__("\tmov\tx5, #0\n");
__asm__("\tmov\tx8, #206\n");
__asm__("\tsvc\t#0\n");
__asm__("\tb\t.Lcheck_stdin\n");

__asm__(".Lwrite_rx:\n");
__asm__("\tmov\tx2, x0\n");
__asm__("\tsub\tx1, x29, #560\n");
__asm__("\tmov\tx0, #1\n");
__asm__("\tmov\tx8, #64\n");
__asm__("\tsvc\t#0\n");

/* Flaga: serwer odpowiedzial -> wylacz prosiaka w petli */
__asm__("\tmov\tw11, #1\n");
__asm__("\tsub\tx12, x29, #2136\n");
__asm__("\tstr\tw11, [x12]\n");

/* 2. Wysylanie z fd=0: revents @ -34 */
__asm__(".Lcheck_stdin:\n");
__asm__("\tldurh\tw0, [x29, #-34]\n");
__asm__("\tcbz\tw0, .Lpoll_loop\n");
__asm__("\ttst\tw0, #1\n");
__asm__("\tbeq\t.Lpoll_loop\n");

__asm__("\tmov\tx0, #0\n");
__asm__("\tsub\tx1, x29, #1072\n");
__asm__("\tmov\tx2, #512\n");
__asm__("\tmov\tx8, #63\n");
__asm__("\tsvc\t#0\n");
__asm__("\tcmp\tx0, #0\n");
__asm__("\tble\t.Lclose_ok\n");

/* Sprawdz czy wpisano "quit\n" lub "quit\r\n" */
__asm__("\tsub\tx11, x29, #1072\n");
__asm__("\tcmp\tx0, #5\n");
__asm__("\tblt\t.Lcheck_pig_cmd\n");
__asm__("\tldrb\tw12, [x11]\n");
__asm__("\tcmp\tw12, #'q'\n");
__asm__("\tbne\t.Lcheck_pig_cmd\n");
__asm__("\tldrb\tw12, [x11, #1]\n");
__asm__("\tcmp\tw12, #'u'\n");
__asm__("\tbne\t.Lcheck_pig_cmd\n");
__asm__("\tldrb\tw12, [x11, #2]\n");
__asm__("\tcmp\tw12, #'i'\n");
__asm__("\tbne\t.Lcheck_pig_cmd\n");
__asm__("\tldrb\tw12, [x11, #3]\n");
__asm__("\tcmp\tw12, #'t'\n");
__asm__("\tbeq\t.Lclose_ok\n");

/* Sprawdz czy wpisano "pig\n" lub "pig\r\n" -> wlacz prosiaka i nie wysylaj do sieci */
__asm__(".Lcheck_pig_cmd:\n");
__asm__("\tcmp\tx0, #4\n");
__asm__("\tblt\t.Lprep_tx\n");
__asm__("\tldrb\tw12, [x11]\n");
__asm__("\tcmp\tw12, #'p'\n");
__asm__("\tbne\t.Lprep_tx\n");
__asm__("\tldrb\tw12, [x11, #1]\n");
__asm__("\tcmp\tw12, #'i'\n");
__asm__("\tbne\t.Lprep_tx\n");
__asm__("\tldrb\tw12, [x11, #2]\n");
__asm__("\tcmp\tw12, #'g'\n");
__asm__("\tbne\t.Lprep_tx\n");

__asm__("\tsub\tx12, x29, #2136\n");
__asm__("\tstr\twzr, [x12]\n");
__asm__("\tb\t.Lpoll_loop\n");

/* Kopiuj z [x29, #-1072] (dlugosc x0) do [x29, #-2096], zamieniajac '\n' (10) na '\r\n' (13, 10) */
__asm__(".Lprep_tx:\n");
__asm__("\tmov\tx13, #0\n");
__asm__("\tmov\tx14, #0\n");
__asm__("\tsub\tx15, x29, #2096\n");
__asm__(".Ltx_loop:\n");
__asm__("\tcmp\tx13, x0\n");
__asm__("\tbge\t.Ltx_send\n");
__asm__("\tldrb\tw12, [x11, x13]\n");
__asm__("\tcmp\tw12, #10\n");
__asm__("\tbne\t.Ltx_plain\n");
__asm__("\tmov\tw16, #13\n");
__asm__("\tstrb\tw16, [x15, x14]\n");
__asm__("\tadd\tx14, x14, #1\n");
__asm__(".Ltx_plain:\n");
__asm__("\tstrb\tw12, [x15, x14]\n");
__asm__("\tadd\tx14, x14, #1\n");
__asm__("\tadd\tx13, x13, #1\n");
__asm__("\tb\t.Ltx_loop\n");

__asm__(".Ltx_send:\n");
__asm__("\tmov\tx2, x14\n");
__asm__("\tldur\tw0, [x29, #-4]\n");
__asm__("\tmov\tx1, x15\n");
__asm__("\tmov\tx3, #0\n");
__asm__("\tmov\tx4, #0\n");
__asm__("\tmov\tx5, #0\n");
__asm__("\tmov\tx8, #206\n");
__asm__("\tsvc\t#0\n");
__asm__("\tcmp\tx0, #0\n");
__asm__("\tblt\t.Lclose_err\n");
__asm__("\tb\t.Lpoll_loop\n");

__asm__(".Lclose_ok:\n");
__asm__("\tadrp\tx1, .LC_closed\n");
__asm__("\tadd\tx1, x1, :lo12:.LC_closed\n");
__asm__("\tmov\tx2, #20\n");
__asm__("\tmov\tx0, #1\n");
__asm__("\tmov\tx8, #64\n");
__asm__("\tsvc\t#0\n");

__asm__("\tldur\tw0, [x29, #-4]\n");
__asm__("\tmov\tx8, #57\n");
__asm__("\tsvc\t#0\n");
__asm__("\tldp\tx29, x30, [sp]\n");
__asm__("\tadd\tsp, sp, #2240\n");
__asm__("\tmov\tx0, #0\n");
__asm__("\tmov\tx8, #93\n");
__asm__("\tsvc\t#0\n");

__asm__(".Lclose_err:\n");
__asm__("\tldur\tw0, [x29, #-4]\n");
__asm__("\tmov\tx8, #57\n");
__asm__("\tsvc\t#0\n");
__asm__(".Lerr_exit:\n");
__asm__("\tldp\tx29, x30, [sp]\n");
__asm__("\tadd\tsp, sp, #2240\n");
__asm__("\tmov\tx0, #1\n");
}
#endif
/*__asm__("\tmov\tx8, #93\n");
__asm__("\tsvc\t#0\n");
__asm__("\t.size\tmain, .-main\n");*/

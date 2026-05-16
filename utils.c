#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sys/ioctl.h>
#include <sys/socket.h>

#include "prob4-utils.h"
#include <pthread.h>
#include <readline/readline.h>
#include <unistd.h>

#define FRAME_CHAR_SIZE 3

// Each string is of 3 bytes
BoxChars frame = { "─", "│", "╭", "╮", "╰", "╯" };

int print_input_bar(int last_row, int columns) {
    int len = columns - 2;
    char* buf = malloc(len * FRAME_CHAR_SIZE + 1);
    if (buf == NULL) {
        perror("malloc failed");
        return -1;
    }

    for (int i = 0; i < len; i++) memcpy(buf + i * FRAME_CHAR_SIZE, frame.horz, FRAME_CHAR_SIZE);

    buf[len * FRAME_CHAR_SIZE] = '\0';

    printf("\033[%d;1H", last_row - 2); // Frame consists of 3 lines

    printf("%s%s%s\n", frame.topLeft, buf, frame.topRight);

    // +2 b/z the icon is of 3 bytes but visually takes 1 column and * counts bytes
    printf("%s%-*s%s\n", frame.vert, len + 2, " ", frame.vert);

    printf("%s%s%s", frame.bottomLeft, buf, frame.bottomRight);

    free(buf);
    return 0;
}

// Builds a horizontal border string of size `n`
static char* make_horz_border(int n) {
    char* buf = malloc(n * FRAME_CHAR_SIZE + 1);
    if (buf == NULL) {
        perror("malloc failed");
        return NULL;
    }

    for (int i = 0; i < n; i++) memcpy(buf + i * FRAME_CHAR_SIZE, frame.horz, FRAME_CHAR_SIZE);
    buf[n * FRAME_CHAR_SIZE] = '\0';

    return buf;
}

pthread_mutex_t termLock = PTHREAD_MUTEX_INITIALIZER;

void thread_safe_message_print(int term_height, int term_width, const char* text, int align) {
    pthread_mutex_lock(&termLock);

    int len = strlen(text);
    int maxTextWidth = (int)(term_width * 0.75) - 2; // inner text width per line

    // box width = min(len, max_text_width) + 2 borders
    int inner = (len <= maxTextWidth) ? len : maxTextWidth;
    int horzBorderSize = inner + 2;

    char* horzBorder = make_horz_border(horzBorderSize);
    if (horzBorder == NULL) {
        printf("border making failed\n");
        return;
    }

    // left-padding for right-aligned (sent) messages
    int pad = 1;
    if (align == ALIGN_RIGHT) pad += term_width - horzBorderSize;

    printf("\033[u");

    // top border
    printf("%*s%s%s\n", pad, frame.topLeft, horzBorder, frame.topRight);

    // text rows
    int i = 0;
    while (i < len) {
        int chunk = (len - i < maxTextWidth) ? len - i : maxTextWidth;
        printf("%*s %-*.*s %s\n", pad, frame.vert, inner, chunk, text + i, frame.vert);
        i += chunk;
    }

    // bottom border
    printf("%*s%s%s\n", pad, frame.bottomLeft, horzBorder, frame.bottomRight);

    free(horzBorder);

    printf("\033[s"); // Save the cursor position

    if (print_input_bar(term_height, term_width) == -1) { exit(EXIT_FAILURE); }

    printf("\033[%d;%dH", term_height - 1, 5); // Move the cursor to take the next input

    fflush(stdout);

    pthread_mutex_unlock(&termLock);
}

void* send_msg(void* arg) {
    ConnCtx* ctx = (ConnCtx*)arg;
    char* msg = NULL;
    uint32_t len;

    while (1) {
        msg = readline(NULL);
        if (msg == NULL) break;

        len = strlen(msg);

        uint32_t msgLen = htonl(len + 1);
        send(ctx->clientFd, (void*)&msgLen, sizeof(msgLen), MSG_WAITALL);
        send(ctx->clientFd, msg, len + 1, MSG_WAITALL);

        thread_safe_message_print(ctx->ws.row, ctx->ws.col, msg, ALIGN_RIGHT);

        if (strcmp(msg, "Bye") == 0) {
            free(msg);
            break;
        }

        free(msg);
    }

    pthread_cancel(ctx->recvTid);
    return 0;
}

void* recv_msg(void* arg) {
    ConnCtx* ctx = (ConnCtx*)arg;

    while (1) {
        uint32_t msgLen;
        ssize_t n = recv(ctx->clientFd, (void*)&msgLen, sizeof(msgLen), MSG_WAITALL);
        if (n <= 0) break;

        uint32_t len = ntohl(msgLen);
        char* msg = malloc(len);

        ssize_t total = 0;

        while (total < (ssize_t)len) {
            n = recv(ctx->clientFd, msg + total, len - total, 0);
            if (n <= 0) {
                free(msg);
                goto cleanup;
            }
            total += n;
        }

        thread_safe_message_print(ctx->ws.row, ctx->ws.col, msg, ALIGN_LEFT);

        if (strcmp(msg, "Bye") == 0) {
            free(msg);
            break;
        }

        free(msg);
    }

cleanup:
    pthread_cancel(ctx->sendTid);
    return 0;
}

struct sockaddr_in* prepare_ipv4_address(char* ip, char* port) {
    struct sockaddr_in* serverAddr = malloc(sizeof(struct sockaddr_in));
    if (serverAddr == NULL) {
        perror("malloc failed");
        return NULL;
    }

    serverAddr->sin_family = AF_INET;
    serverAddr->sin_port = htons(atoi(port));

    if (strlen(ip) == 0) {
        serverAddr->sin_addr.s_addr = INADDR_ANY;
        return serverAddr;
    }

    int status = inet_pton(AF_INET, ip, &serverAddr->sin_addr.s_addr);
    if (status == -1) {
        perror("invalid address family");
        free(serverAddr);
        return NULL;
    }
    else if (status == 0) {
        fprintf(stderr, "invalid IP address: '%s'\n", ip);
        free(serverAddr);
        return NULL;
    }
    return serverAddr;
}

int get_terminal_size(ConnCtx* ctx) {
    struct winsize w;
    if (ioctl(0, TIOCGWINSZ, &w) == -1) {
        perror("ioctl TIOCGWINSZ");
        return -1;
    }
    ctx->ws.row = w.ws_row;
    ctx->ws.col = w.ws_col;
    return 0;
}

void prepare_terminal(int term_height, int term_width) {
    printf("\033[2J");                         // Clear screen
    printf("\033[H");                          // Go the starting of the screen
    printf("\033[s");                          // Save cursor position
    printf("\033[%d;%dr", 1, term_height - 3); // set scroll region: all rows except bottom 3

    if (print_input_bar(term_height, term_width) == -1) { exit(EXIT_FAILURE); }

    printf("\033[%d;%dH", term_height - 1, 5);
}

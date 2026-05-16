#ifndef UTILS_H
#define UTILS_H

#include <bits/pthreadtypes.h>

#define ALIGN_LEFT  0 // for received messages
#define ALIGN_RIGHT 1 // for sent messages

typedef struct {
    int row;
    int col;
} Cursor;

typedef struct {
    int clientFd;
    int histFd;
    pthread_t sendTid;
    pthread_t recvTid;
    Cursor ws;
} ConnCtx;

typedef struct {
    const char* horz;
    const char* vert;
    const char* topLeft;
    const char* topRight;
    const char* bottomLeft;
    const char* bottomRight;
} BoxChars;

/**
 * print input bar
 */
int print_input_bar(int term_height, int term_width);
void* send_msg(void* arg);
void* recv_msg(void* arg);
struct sockaddr_in* prepare_ipv4_address(char* ip, char* port);
int get_terminal_size(ConnCtx* ctx);
void prepare_terminal(int term_height, int term_width);

#endif

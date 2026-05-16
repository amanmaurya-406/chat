#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "utils.h"
#include <pthread.h>
#include <readline/readline.h>

int main(int argc, char** argv) {
    if (argc != 2) {
        printf("Usage: %s <PORT>\n", argv[0]);
        exit(1);
    }

    int serverFd = socket(AF_INET, SOCK_STREAM, 0);
    if (serverFd == -1) {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }

    int opt = 1;
    if (setsockopt(serverFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
        perror("setsockopt failed");
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in* serverAddr = prepare_ipv4_address("", argv[1]);
    if (serverAddr == NULL) { exit(EXIT_FAILURE); }

    int status = bind(serverFd, (struct sockaddr*)serverAddr, sizeof(*serverAddr));
    if (status == -1) {
        perror("bind failed");
        free(serverAddr);
        exit(EXIT_FAILURE);
    }

    printf("Listening for connection request...\n");

    status = listen(serverFd, 10);
    if (status == -1) {
        perror("listening failed");
        free(serverAddr);
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in clientAddress;
    socklen_t clientAddressSize = sizeof(clientAddress);
    int clientFd = accept(serverFd, (struct sockaddr*)&clientAddress, &clientAddressSize);
    if (clientFd == -1) {
        perror("accept failed");
        free(serverAddr);
        exit(EXIT_FAILURE);
    }

    printf("Connection established successfully\n");
    // sleep(2);

    ConnCtx* ctx = malloc(sizeof(ConnCtx));
    if (ctx == NULL) {
        perror("malloc failed");
        free(serverAddr);
        exit(EXIT_FAILURE);
    }

    ctx->clientFd = clientFd;

    if (get_terminal_size(ctx) == -1) {
        free(serverAddr);
        exit(EXIT_FAILURE);
    }

    prepare_terminal(ctx->ws.row, ctx->ws.col);

    pthread_create(&ctx->sendTid, NULL, &send_msg, (void*)ctx);
    pthread_create(&ctx->recvTid, NULL, &recv_msg, (void*)ctx);

    pthread_join(ctx->sendTid, NULL);
    pthread_join(ctx->recvTid, NULL);

    free(ctx);
    free(serverAddr);
    shutdown(serverFd, SHUT_RDWR);
    close(serverFd);

    printf("\033[u"); // Restore cursor position
    printf("Connection closed\n");

    return 0;
}

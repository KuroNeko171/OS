#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

/* Флаги, которые обработчики только взводят, а основной цикл читает и сбрасывает */
static volatile sig_atomic_t was_sighup = 0;
static volatile sig_atomic_t was_terminate = 0;

static void signal_handler(int signal_number)
{
    int saved_errno = errno;
    if (signal_number == SIGHUP)
        was_sighup = 1;
    else
        was_terminate = 1;
    errno = saved_errno;
}

static int install_handler(int signal_number)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = signal_handler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;               /* без SA_RESTART: прерывание должно быть заметно */
    return sigaction(signal_number, &action, NULL);
}

int main(int argc, char *argv[])
{
    unsigned short port = 5000;
    if (argc > 1) {
        long p = strtol(argv[1], NULL, 10);
        if (p < 1 || p > 65535) {
            fprintf(stderr, "Использование: %s [порт]\n", argv[0]);
            return EXIT_FAILURE;
        }
        port = (unsigned short)p;
    }

    /* 1. Создание сокета */
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }

    /* 2. Повторное использование адреса */
    int yes = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == -1) {
        perror("setsockopt");
        close(server_fd);
        return EXIT_FAILURE;
    }

    /* Неблокирующий accept: клиент мог оборвать соединение между pselect() и accept(),
       и тогда блокирующий accept() завис бы, а сигналы не обрабатывались бы */
    int flags = fcntl(server_fd, F_GETFL, 0);
    if (flags == -1 || fcntl(server_fd, F_SETFL, flags | O_NONBLOCK) == -1) {
        perror("fcntl");
        close(server_fd);
        return EXIT_FAILURE;
    }

    /* 3. Привязка к адресу и порту */
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) == -1) {
        perror("bind");
        close(server_fd);
        return EXIT_FAILURE;
    }

    /* 4. Прослушивание */
    if (listen(server_fd, 16) == -1) {
        perror("listen");
        close(server_fd);
        return EXIT_FAILURE;
    }

    /* 5. Обработчики сигналов */
    if (install_handler(SIGHUP) == -1 ||
        install_handler(SIGINT) == -1 ||
        install_handler(SIGTERM) == -1) {
        perror("sigaction");
        close(server_fd);
        return EXIT_FAILURE;
    }

    /* 6. Блокировка сигналов на всё время работы, кроме самого pselect() */
    sigset_t blocked_mask, original_mask;
    sigemptyset(&blocked_mask);
    sigaddset(&blocked_mask, SIGHUP);
    sigaddset(&blocked_mask, SIGINT);
    sigaddset(&blocked_mask, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &blocked_mask, &original_mask) == -1) {
        perror("sigprocmask");
        close(server_fd);
        return EXIT_FAILURE;
    }

    printf("Сервер слушает порт %hu, PID %ld\n", port, (long)getpid());
    fflush(stdout);

    int client_fd = -1;

    /* 7. Основной цикл */
    for (;;) {
        /* Сигналы заблокированы, поэтому флаг нельзя потерять между проверкой и ожиданием:
           если сигнал уже ждёт доставки, pselect() вернётся сразу с EINTR */
        if (was_terminate)
            break;

        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(server_fd, &read_fds);
        int max_fd = server_fd;
        if (client_fd != -1) {
            FD_SET(client_fd, &read_fds);
            if (client_fd > max_fd)
                max_fd = client_fd;
        }

        /* Единственное место, где сигналы разблокированы: маска меняется атомарно с ожиданием */
        int ready = pselect(max_fd + 1, &read_fds, NULL, NULL, NULL, &original_mask);
        if (ready == -1 && errno != EINTR) {
            perror("pselect");
            break;
        }

        /* Здесь сигналы снова заблокированы. Флаги проверяются независимо
           от результата pselect(): сигнал мог прийти одновременно с данными */
        if (was_sighup) {
            was_sighup = 0;
            printf("Получен SIGHUP\n");
            fflush(stdout);
        }
        if (was_terminate) {
            printf("Получен сигнал завершения\n");
            fflush(stdout);
            break;
        }

        /* При ready == -1 содержимое наборов не определено, использовать его нельзя */
        if (ready <= 0)
            continue;

        /* Новое подключение */
        if (FD_ISSET(server_fd, &read_fds)) {
            int new_fd = accept(server_fd, NULL, NULL);
            if (new_fd == -1) {
                if (errno != EAGAIN && errno != EWOULDBLOCK &&
                    errno != EINTR && errno != ECONNABORTED)
                    perror("accept");
            } else {
                printf("Новое подключение (дескриптор %d)\n", new_fd);
                fflush(stdout);
                if (client_fd != -1)
                    close(new_fd);          /* уже есть открытое соединение */
                else
                    client_fd = new_fd;
            }
        }

        /* Данные от клиента */
        if (client_fd != -1 && FD_ISSET(client_fd, &read_fds)) {
            char buffer[4096];
            ssize_t received = recv(client_fd, buffer, sizeof(buffer), 0);
            if (received > 0) {
                printf("Получено байтов: %zd\n", received);
                fflush(stdout);
            } else if (received == 0) {
                printf("Клиент закрыл соединение\n");
                fflush(stdout);
                close(client_fd);
                client_fd = -1;
            } else if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
                perror("recv");
                close(client_fd);
                client_fd = -1;
            }
        }
    }

    /* 8. Завершение: порядок обратный созданию */
    if (client_fd != -1)
        close(client_fd);
    close(server_fd);
    sigprocmask(SIG_SETMASK, &original_mask, NULL);
    return EXIT_SUCCESS;
}
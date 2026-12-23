/* qs_transport.c — Wi-Fi TCP + UART1 Direct + Demo transport for UV Studio (.wup) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <poll.h>
#include "wup.h"
#include "qs_transport.h"

void qst_init(qst_t *t) {
    memset(t, 0, sizeof(*t));
    t->mode = QST_WIFI;
    t->sock_fd = -1;
    t->baud = QST_DEFAULT_BAUD;
    t->port = QST_DEFAULT_PORT;
    strcpy(t->host, "192.168.1.50");
}

const char *qst_mode_label(int mode) {
    switch (mode) {
    case QST_WIFI: return "Wi-Fi (Pont)";
    case QST_UART: return "UART1 Direct";
    case QST_DEMO: return "Mode Demo";
    default:       return "?";
    }
}

static int tcp_connect_timeout(const char *ip, int port, int timeout_ms, char *err, int err_cap) {
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    if (inet_aton(ip, &sa.sin_addr) == 0) {
        snprintf(err, (size_t)err_cap, "Adresse IP invalide: %s", ip);
        return -1;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        snprintf(err, (size_t)err_cap, "Erreur socket TCP");
        return -1;
    }

    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

    int r = connect(fd, (struct sockaddr *)&sa, sizeof(sa));
    if (r < 0 && errno != EINPROGRESS && errno != EWOULDBLOCK) {
        snprintf(err, (size_t)err_cap, "Connexion refusee (%s:%d)", ip, port);
        close(fd);
        return -1;
    }

    if (r < 0) {
        struct pollfd pfd = { .fd = fd, .events = POLLOUT };
        int pr = poll(&pfd, 1, timeout_ms);
        if (pr <= 0) {
            snprintf(err, (size_t)err_cap, "Delai depasse (%s:%d)", ip, port);
            close(fd);
            return -1;
        }
        int so_err = 0;
        socklen_t sl = sizeof(so_err);
        getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &sl);
        if (so_err != 0) {
            snprintf(err, (size_t)err_cap, "Pont inaccessible (%s:%d)", ip, port);
            close(fd);
            return -1;
        }
    }
    return fd;
}

int qst_open(qst_t *t, int mode, const char *host, int port, uint32_t baud) {
    qst_close(t);
    t->mode = mode;
    t->baud = baud ? baud : QST_DEFAULT_BAUD;
    if (host && host[0]) {
        strncpy(t->host, host, sizeof(t->host) - 1);
        t->host[sizeof(t->host) - 1] = 0;
    }
    if (port > 0 && port <= 65535) t->port = port;
    t->last_err[0] = 0;
    t->tx_bytes = 0;
    t->rx_bytes = 0;

    if (mode == QST_DEMO) {
        t->open = 1;
        return 0;
    }

    if (mode == QST_UART) {
        int r = wup_uart_open(t->baud);
        if (r < 0) {
            snprintf(t->last_err, sizeof(t->last_err),
                     "UART1 indisponible (kernel v10 requis)");
            return -1;
        }
        t->open = 1;
        return 0;
    }

    if (mode == QST_WIFI) {
        if (!t->net_ready) {
            if (wup_net_init() == 0) t->net_ready = 1;
        }
        if (!t->net_ready) {
            snprintf(t->last_err, sizeof(t->last_err),
                     "Wi-Fi hors ligne (connectez le GamePad dans le Menu)");
            return -1;
        }
        int fd = tcp_connect_timeout(t->host, t->port, 2500, t->last_err, (int)sizeof(t->last_err));
        if (fd < 0) return -1;
        t->sock_fd = fd;
        t->open = 1;
        return 0;
    }

    snprintf(t->last_err, sizeof(t->last_err), "Mode inconnu");
    return -1;
}

void qst_close(qst_t *t) {
    if (!t->open) return;
    if (t->mode == QST_WIFI && t->sock_fd >= 0) {
        close(t->sock_fd);
        t->sock_fd = -1;
    } else if (t->mode == QST_UART) {
        wup_uart_close();
    }
    t->open = 0;
}

int qst_write(qst_t *t, const uint8_t *buf, int len) {
    if (!t->open || !buf || len <= 0) return -1;
    if (t->mode == QST_DEMO) {
        t->tx_bytes += (uint32_t)len;
        return len;
    }
    if (t->mode == QST_UART) {
        int n = wup_uart_write(buf, len);
        if (n > 0) t->tx_bytes += (uint32_t)n;
        return n;
    }
    if (t->mode == QST_WIFI && t->sock_fd >= 0) {
        int sent = 0;
        uint32_t t0 = wup_us();
        while (sent < len) {
            int r = send(t->sock_fd, buf + sent, (size_t)(len - sent), 0);
            if (r > 0) {
                sent += r;
                t->tx_bytes += (uint32_t)r;
            } else if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                if ((wup_us() - t0) > 1500000u) return -1;
                wup_sleep(1);
            } else {
                snprintf(t->last_err, sizeof(t->last_err), "Connexion Wi-Fi perdue");
                qst_close(t);
                return -1;
            }
        }
        return sent;
    }
    return -1;
}

int qst_read(qst_t *t, uint8_t *buf, int max, int timeout_ms) {
    if (!t->open || !buf || max <= 0) return -1;
    if (t->mode == QST_DEMO) return 0;

    if (t->mode == QST_UART) {
        int n = wup_uart_read(buf, max, timeout_ms);
        if (n > 0) t->rx_bytes += (uint32_t)n;
        return n;
    }

    if (t->mode == QST_WIFI && t->sock_fd >= 0) {
        struct pollfd pfd = { .fd = t->sock_fd, .events = POLLIN };
        int pr = poll(&pfd, 1, timeout_ms);
        if (pr <= 0) return 0;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            snprintf(t->last_err, sizeof(t->last_err), "Pont deconnecte");
            qst_close(t);
            return -1;
        }
        int r = recv(t->sock_fd, buf, (size_t)max, 0);
        if (r == 0) {
            snprintf(t->last_err, sizeof(t->last_err), "Pont ferme par l'hote");
            qst_close(t);
            return -1;
        }
        if (r < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
            snprintf(t->last_err, sizeof(t->last_err), "Erreur reception TCP");
            qst_close(t);
            return -1;
        }
        t->rx_bytes += (uint32_t)r;
        return r;
    }
    return -1;
}

void qst_flush_rx(qst_t *t) {
    uint8_t tmp[256];
    for (int i = 0; i < 32; i++) {
        int n = qst_read(t, tmp, sizeof(tmp), 0);
        if (n <= 0) break;
    }
}

int qst_discover_bridge(char *out_ip, int ip_cap, int *out_port, char *out_label, int lbl_cap, int timeout_ms) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return 0;

    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_in bcast;
    memset(&bcast, 0, sizeof(bcast));
    bcast.sin_family = AF_INET;
    bcast.sin_port = htons(QST_DISCOVERY_PORT);
    bcast.sin_addr.s_addr = INADDR_BROADCAST;

    const char *probe = "UVSTUDIO_DISCOVER";
    sendto(fd, probe, strlen(probe), 0, (struct sockaddr *)&bcast, sizeof(bcast));

    int found = 0;
    struct pollfd pfd = { .fd = fd, .events = POLLIN };
    if (poll(&pfd, 1, timeout_ms) > 0) {
        char buf[128];
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        int n = recvfrom(fd, buf, sizeof(buf) - 1, 0, (struct sockaddr *)&from, &fl);
        if (n > 9) {
            buf[n] = 0;
            if (strncmp(buf, "UVBRIDGE:", 9) == 0) {
                int port = QST_DEFAULT_PORT;
                char lbl[48] = "Pont UV Studio";
                char *p1 = buf + 9;
                char *p2 = strchr(p1, ':');
                if (p2) {
                    *p2 = 0;
                    port = atoi(p1);
                    strncpy(lbl, p2 + 1, sizeof(lbl) - 1);
                    lbl[sizeof(lbl) - 1] = 0;
                } else {
                    port = atoi(p1);
                }
                if (port <= 0 || port > 65535) port = QST_DEFAULT_PORT;
                const char *ip = inet_ntoa(from.sin_addr);
                if (ip && out_ip) {
                    strncpy(out_ip, ip, (size_t)(ip_cap - 1));
                    out_ip[ip_cap - 1] = 0;
                }
                if (out_port) *out_port = port;
                if (out_label) {
                    strncpy(out_label, lbl, (size_t)(lbl_cap - 1));
                    out_label[lbl_cap - 1] = 0;
                }
                found = 1;
            }
        }
    }
    close(fd);
    return found;
}

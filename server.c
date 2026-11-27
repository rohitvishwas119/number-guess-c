#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
    #include <winsock2.h>
    #pragma comment(lib, "ws2_32.lib")
    typedef int socklen_t;
#else
    #include <unistd.h>
    #include <arpa/inet.h>
    #include <sys/socket.h>
    #define SOCKET int
    #define INVALID_SOCKET -1
    #define closesocket close
#endif

#define PORT 8080
#define LEADERBOARD_FILE "leaderboard.txt"

struct GameState {
    int secret;
    int min_range;
    int max_range;
    int curr_min;
    int curr_max;
    int attempts;
    int max_attempts;
    int score_penalty;
    int active;
    int hint_evenodd_used;
    int hint_cut_used;
    int hint_digit_used;
    char mode[20];
    char player[32];
};

struct ScoreEntry {
    char name[32];
    int score;
    char mode[20];
};

struct GameState game;

void send_response(SOCKET client, const char *content_type, const char *body) {
    char header[512];
    int len = (int)strlen(body);
    snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %d\r\n"
        "Connection: close\r\n\r\n",
        content_type, len);
    send(client, header, (int)strlen(header), 0);
    send(client, body, len, 0);
}

void serve_file(SOCKET client, const char *filename, const char *content_type) {
    FILE *fp = fopen(filename, "rb");
    if (!fp) {
        const char *not_found = "HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\nNot Found";
        send(client, not_found, (int)strlen(not_found), 0);
        return;
    }
    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    rewind(fp);

    char *buffer = (char *)malloc(fsize + 1);
    if (!buffer) {
        fclose(fp);
        return;
    }
    fread(buffer, 1, fsize, fp);
    buffer[fsize] = '\0';
    fclose(fp);

    char header[512];
    snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %ld\r\n"
        "Connection: close\r\n\r\n",
        content_type, fsize);
    send(client, header, (int)strlen(header), 0);
    send(client, buffer, (int)fsize, 0);
    free(buffer);
}

void get_query_param(const char *req, const char *key, char *out, int max_len) {
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "%s=", key);
    const char *start = strstr(req, pattern);
    if (!start) {
        out[0] = '\0';
        return;
    }
    start += strlen(pattern);
    int i = 0;
    while (start[i] && start[i] != '&' && start[i] != ' ' && start[i] != '\r' && i < max_len - 1) {
        if (start[i] == '%' && start[i + 1] == '2' && start[i + 2] == '0') {
            out[i] = '_';
            start += 2;
        } else {
            out[i] = start[i];
        }
        i++;
    }
    out[i] = '\0';
}

void save_score(const char *name, int score, const char *mode) {
    struct ScoreEntry list[100];
    int count = 0;

    FILE *fp = fopen(LEADERBOARD_FILE, "r");
    if (fp) {
        while (count < 99 && fscanf(fp, "%31s %d %19s", list[count].name, &list[count].score, list[count].mode) == 3) {
            count++;
        }
        fclose(fp);
    }

    strncpy(list[count].name, name[0] ? name : "Player", 31);
    list[count].name[31] = '\0';
    list[count].score = score;
    strncpy(list[count].mode, mode, 19);
    list[count].mode[19] = '\0';
    count++;

    for (int i = 0; i < count - 1; i++) {
        for (int j = 0; j < count - i - 1; j++) {
            if (list[j].score < list[j + 1].score) {
                struct ScoreEntry temp = list[j];
                list[j] = list[j + 1];
                list[j + 1] = temp;
            }
        }
    }

    fp = fopen(LEADERBOARD_FILE, "w");
    if (fp) {
        int limit = count < 10 ? count : 10;
        for (int i = 0; i < limit; i++) {
            fprintf(fp, "%s %d %s\n", list[i].name, list[i].score, list[i].mode);
        }
        fclose(fp);
    }
}

void send_leaderboard(SOCKET client) {
    char json[4096];
    strcpy(json, "[");
    FILE *fp = fopen(LEADERBOARD_FILE, "r");
    if (fp) {
        char name[32], mode[20];
        int score, first = 1;
        while (fscanf(fp, "%31s %d %19s", name, &score, mode) == 3) {
            char entry[160];
            snprintf(entry, sizeof(entry), "%s{\"name\":\"%s\",\"score\":%d,\"mode\":\"%s\"}",
                     first ? "" : ",", name, score, mode);
            strcat(json, entry);
            first = 0;
        }
        fclose(fp);
    }
    strcat(json, "]");
    send_response(client, "application/json", json);
}

void handle_start(SOCKET client, const char *req) {
    char mode[20], name[32];
    get_query_param(req, "mode", mode, sizeof(mode));
    get_query_param(req, "name", name, sizeof(name));

    if (!mode[0]) strcpy(mode, "medium");
    if (!name[0]) strcpy(name, "Player");

    strcpy(game.mode, mode);
    strcpy(game.player, name);
    game.min_range = 1;
    game.attempts = 0;
    game.score_penalty = 0;
    game.hint_evenodd_used = 0;
    game.hint_cut_used = 0;
    game.hint_digit_used = 0;
    game.active = 1;

    if (strcmp(mode, "easy") == 0) {
        game.max_range = 50;
        game.max_attempts = 8;
    } else if (strcmp(mode, "hard") == 0) {
        game.max_range = 500;
        game.max_attempts = 9;
    } else if (strcmp(mode, "time") == 0) {
        game.max_range = 100;
        game.max_attempts = 99;
    } else {
        game.max_range = 100;
        game.max_attempts = 7;
    }

    game.curr_min = game.min_range;
    game.curr_max = game.max_range;
    game.secret = (rand() % (game.max_range - game.min_range + 1)) + game.min_range;

    char json[256];
    snprintf(json, sizeof(json),
        "{\"status\":\"started\",\"min\":%d,\"max\":%d,\"max_attempts\":%d,\"mode\":\"%s\"}",
        game.min_range, game.max_range, game.max_attempts, game.mode);
    send_response(client, "application/json", json);
}

void handle_guess(SOCKET client, const char *req) {
    if (!game.active) {
        send_response(client, "application/json", "{\"error\":\"No active game\"}");
        return;
    }

    char val_str[16], time_str[16];
    get_query_param(req, "val", val_str, sizeof(val_str));
    get_query_param(req, "time", time_str, sizeof(time_str));

    int guess = atoi(val_str);
    int time_left = atoi(time_str);
    game.attempts++;

    int dist = abs(game.secret - guess);
    int total_range = game.max_range - game.min_range;
    int heat = 100 - (dist * 100) / (total_range > 0 ? total_range : 1);
    if (heat < 5) heat = 5;
    if (dist == 0) heat = 100;

    const char *temp = "FREEZING";
    if (dist == 0) temp = "EXACT";
    else if (dist <= 3) temp = "BOILING";
    else if (dist <= total_range / 10) temp = "HOT";
    else if (dist <= total_range / 4) temp = "WARM";
    else if (dist <= total_range / 2) temp = "COLD";

    const char *direction = "correct";
    if (guess < game.secret) {
        direction = "low";
        if (guess + 1 > game.curr_min) game.curr_min = guess + 1;
    } else if (guess > game.secret) {
        direction = "high";
        if (guess - 1 < game.curr_max) game.curr_max = guess - 1;
    }

    int won = (guess == game.secret);
    int lost = (!won && game.attempts >= game.max_attempts);
    int score = 0;

    if (won) {
        game.active = 0;
        int base = 500;
        if (strcmp(game.mode, "hard") == 0) base = 1000;
        else if (strcmp(game.mode, "medium") == 0) base = 700;
        else if (strcmp(game.mode, "time") == 0) base = 600;

        int bonus = (strcmp(game.mode, "time") == 0)
            ? (time_left * 25)
            : ((game.max_attempts - game.attempts) * 120);

        score = base + bonus - game.score_penalty;
        if (score < 100) score = 100;
        save_score(game.player, score, game.mode);
    } else if (lost) {
        game.active = 0;
    }

    char json[512];
    snprintf(json, sizeof(json),
        "{\"direction\":\"%s\",\"heat\":%d,\"temp\":\"%s\",\"attempts\":%d,\"left\":%d,"
        "\"curr_min\":%d,\"curr_max\":%d,\"won\":%s,\"lost\":%s,\"score\":%d,\"secret\":%d}",
        direction, heat, temp, game.attempts, game.max_attempts - game.attempts,
        game.curr_min, game.curr_max, won ? "true" : "false", lost ? "true" : "false",
        score, (won || lost) ? game.secret : -1);
    send_response(client, "application/json", json);
}

void handle_hint(SOCKET client, const char *req) {
    if (!game.active) {
        send_response(client, "application/json", "{\"error\":\"No active game\"}");
        return;
    }

    char type_str[8];
    get_query_param(req, "type", type_str, sizeof(type_str));
    int type = atoi(type_str);
    char msg[128] = "Hint already used";

    if (type == 1 && !game.hint_evenodd_used) {
        game.hint_evenodd_used = 1;
        game.score_penalty += 50;
        snprintf(msg, sizeof(msg), "Number is %s (-50 pts)", (game.secret % 2 == 0) ? "EVEN" : "ODD");
    } else if (type == 2 && !game.hint_cut_used) {
        game.hint_cut_used = 1;
        game.score_penalty += 100;
        int span = game.curr_max - game.curr_min;
        if (span > 4) {
            int new_span = span / 2;
            int offset = rand() % (new_span + 1);
            int nmin = game.secret - offset;
            int nmax = nmin + new_span;
            if (nmin < game.curr_min) { nmax += (game.curr_min - nmin); nmin = game.curr_min; }
            if (nmax > game.curr_max) { nmin -= (nmax - game.curr_max); nmax = game.curr_max; }
            if (nmin < game.curr_min) nmin = game.curr_min;
            if (nmax > game.curr_max) nmax = game.curr_max;
            game.curr_min = nmin;
            game.curr_max = nmax;
        }
        snprintf(msg, sizeof(msg), "Range cut to %d - %d (-100 pts)", game.curr_min, game.curr_max);
    } else if (type == 3 && !game.hint_digit_used) {
        game.hint_digit_used = 1;
        game.score_penalty += 150;
        snprintf(msg, sizeof(msg), "Last digit is %d (-150 pts)", game.secret % 10);
    }

    char json[256];
    snprintf(json, sizeof(json),
        "{\"msg\":\"%s\",\"curr_min\":%d,\"curr_max\":%d}",
        msg, game.curr_min, game.curr_max);
    send_response(client, "application/json", json);
}

void handle_timeout(SOCKET client) {
    game.active = 0;
    char json[128];
    snprintf(json, sizeof(json), "{\"secret\":%d}", game.secret);
    send_response(client, "application/json", json);
}

int main() {
    srand((unsigned int)time(NULL));

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        printf("Winsock init failed.\n");
        return 1;
    }
#endif

    SOCKET server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == INVALID_SOCKET) {
        printf("Socket creation failed.\n");
        return 1;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    char *env_port = getenv("PORT");
    int port = env_port ? atoi(env_port) : PORT;
    addr.sin_port = htons(port);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        printf("Bind failed on port %d.\n", PORT);
        return 1;
    }

    listen(server_fd, 10);
    printf("===========================================\n");
    printf("  NUMBER GUESS PRO (C Backend Running)\n");
    printf("  Open browser: http://localhost:%d\n", PORT);
    printf("===========================================\n");

    while (1) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        SOCKET client = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);
        if (client == INVALID_SOCKET) continue;

        char req[4096] = {0};
        recv(client, req, sizeof(req) - 1, 0);

        if (strncmp(req, "GET /api/start", 14) == 0) {
            handle_start(client, req);
        } else if (strncmp(req, "GET /api/guess", 14) == 0) {
            handle_guess(client, req);
        } else if (strncmp(req, "GET /api/hint", 13) == 0) {
            handle_hint(client, req);
        } else if (strncmp(req, "GET /api/timeout", 16) == 0) {
            handle_timeout(client);
        } else if (strncmp(req, "GET /api/leaderboard", 20) == 0) {
            send_leaderboard(client);
        } else if (strncmp(req, "GET /style.css", 14) == 0) {
            serve_file(client, "style.css", "text/css");
        } else if (strncmp(req, "GET /script.js", 14) == 0) {
            serve_file(client, "script.js", "application/javascript");
        } else {
            serve_file(client, "index.html", "text/html");
        }

        closesocket(client);
    }

    closesocket(server_fd);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
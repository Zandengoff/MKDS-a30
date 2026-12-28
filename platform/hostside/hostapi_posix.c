// POSIX host services for the single-image builds (x86 dev host and the Miyoo A30).
// Implements include/hostapi.h with pthreads, POSIX clocks, stdio and BSD sockets.
// The DS network (wm7.c / WFC) is stubbed off in v1: hapi_net_open() returns false.
#include "port.h"
#include "hostapi.h"

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

void host_start_guest_thread(void (*fn)(void *), void *arg);

// glibc 2.27 versioned some float math functions (powf, ...); the A30 has glibc 2.23.
// Keep the binary free of those symbol versions by routing through the double versions.
float __wrap_powf(float x, float y) { return (float) pow((double) x, (double) y); }

// ------------------------------------------------------------------------------------------------ log
void hapi_log(const char *line) {
    fprintf(stderr, "%s\n", line);
    fflush(stderr);
}
void hapi_log_flush(void) { fflush(stderr); }
void hapi_abort(void) {
    fflush(stderr);
    abort();
}

// ------------------------------------------------------------------------------------------------ time
uint64_t hapi_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000000000ull + (uint64_t) ts.tv_nsec;
}

void hapi_sleep_ns(uint64_t ns) {
    struct timespec ts = {(time_t) (ns / 1000000000ull), (long) (ns % 1000000000ull)};
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

void hapi_local_time(HostTime *out) {
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    out->year = tm.tm_year + 1900;
    out->month = tm.tm_mon + 1;
    out->day = tm.tm_mday;
    out->weekday = tm.tm_wday;
    out->hour = tm.tm_hour;
    out->minute = tm.tm_min;
    out->second = tm.tm_sec;
}

// ------------------------------------------------------------------------------------------------ sync
void *hapi_mutex_new(void) {
    pthread_mutex_t *m = calloc(1, sizeof(*m));
    if (!m) hapi_abort();
    pthread_mutex_init(m, NULL);
    return m;
}
void hapi_mutex_lock(void *m) { pthread_mutex_lock((pthread_mutex_t *) m); }
void hapi_mutex_unlock(void *m) { pthread_mutex_unlock((pthread_mutex_t *) m); }

void *hapi_sem_new(void) {
    sem_t *s = calloc(1, sizeof(*s));
    if (!s) hapi_abort();
    sem_init(s, 0, 0);
    return s;
}
void hapi_sem_free(void *s) { sem_destroy((sem_t *) s); free(s); }
void hapi_sem_post(void *s) { sem_post((sem_t *) s); }
void hapi_sem_wait(void *s) {
    while (sem_wait((sem_t *) s) != 0 && errno == EINTR) {
    }
}

// ------------------------------------------------------------------------------------------------ threads
void hapi_thread_start(void (*fn)(void *), void *arg) { host_start_guest_thread(fn, arg); }
void hapi_thread_exit(void) { pthread_exit(NULL); }

static pthread_key_t s_tls;
static pthread_once_t s_tls_once = PTHREAD_ONCE_INIT;
static void tls_init(void) { pthread_key_create(&s_tls, NULL); }
void *hapi_tls_get(void) {
    pthread_once(&s_tls_once, tls_init);
    return pthread_getspecific(s_tls);
}
void hapi_tls_set(void *value) {
    pthread_once(&s_tls_once, tls_init);
    pthread_setspecific(s_tls, value);
}

// ------------------------------------------------------------------------------------------------ memory
extern uint8_t *g_vram_banks;
uint8_t *hapi_vram_banks(void) { return g_vram_banks; }
void hapi_vram_remap(int bank) { port_vram_remap(bank); }

// ------------------------------------------------------------------------------------------------ ROM / save
static const uint8_t *s_rom;
static uint32_t s_rom_size;
static char s_save_path[512];

bool port_rom_open(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        port_log("rom: cannot open %s", path);
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long size = ftell(f);
    if (size < 0x4000) {
        fclose(f);
        port_log("rom: %s is too small", path);
        return false;
    }
    rewind(f);
    uint8_t *p = malloc((size_t) size);
    if (!p) {
        fclose(f);
        port_log("rom: out of memory (%ld bytes)", size);
        return false;
    }
    if (fread(p, 1, (size_t) size, f) != (size_t) size) {
        free(p);
        fclose(f);
        port_log("rom: cannot read %s", path);
        return false;
    }
    fclose(f);
    s_rom = p;
    s_rom_size = (uint32_t) size;
    if (memcmp(s_rom + 0x0c, "AMCP", 4) != 0) {
        port_log("rom: game code %.4s, expected AMCP (Mario Kart DS, Europe)", (const char *) s_rom + 0x0c);
        return false;
    }
    return true;
}

const uint8_t *hapi_rom(uint32_t *size) {
    *size = s_rom_size;
    return s_rom;
}

void port_save_set_path(const char *path) { snprintf(s_save_path, sizeof(s_save_path), "%s", path); }

uint32_t hapi_save_read(void *data, uint32_t size) {
    FILE *f = fopen(s_save_path, "rb");
    if (!f) return 0;
    size_t n = fread(data, 1, size, f);
    fclose(f);
    port_log("save: loaded %zu bytes from %s", n, s_save_path);
    return (uint32_t) n;
}

bool hapi_save_write(const void *data, uint32_t size) {
    if (!s_save_path[0]) return false;
    char tmp[600];
    snprintf(tmp, sizeof(tmp), "%s.tmp", s_save_path);
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        port_log("save: cannot write %s", tmp);
        return false;
    }
    size_t n = fwrite(data, 1, size, f);
    fflush(f);
    fsync(fileno(f));
    fclose(f);
    if (n != size) {
        port_log("save: short write to %s", tmp);
        return false;
    }
    return rename(tmp, s_save_path) == 0;
}

// ------------------------------------------------------------------------------------------------ file
uint32_t hapi_file_read(const char *name, void *data, uint32_t size) {
    FILE *f = fopen(name, "rb");
    if (!f) return 0;
    size_t n = fread(data, 1, size, f);
    fclose(f);
    return (uint32_t) n;
}

bool hapi_file_write(const char *name, const void *data, uint32_t size) {
    FILE *f = fopen(name, "wb");
    if (!f) return false;
    size_t n = fwrite(data, 1, size, f);
    fclose(f);
    return n == size;
}

// ------------------------------------------------------------------------------------------------ network
// v1: no DS local wireless / WFC. The game sees an absent adapter.
bool hapi_net_open(void) { return false; }
void hapi_net_close(void) {}
void hapi_net_mac(uint8_t *mac) { memset(mac, 0, 6); }
void hapi_net_send(const HostNetAddr *to, const void *data, uint32_t size) {
    (void) to, (void) data, (void) size;
}
int32_t hapi_net_recv(void *data, uint32_t capacity, HostNetAddr *from) {
    (void) data, (void) capacity, (void) from;
    return -1;
}

int hapi_inet_state(void) { return 0; }
uint32_t hapi_inet_ip(void) { return 0; }
uint32_t hapi_resolve(const char *name) {
    (void) name;
    return 0;
}
int32_t hapi_sock_open(bool tcp) {
    (void) tcp;
    return HAPI_SOCK_FAILED;
}
int32_t hapi_sock_bind(int32_t s, uint16_t port) {
    (void) s, (void) port;
    return HAPI_SOCK_FAILED;
}
uint16_t hapi_sock_port(int32_t s) {
    (void) s;
    return 0;
}
int32_t hapi_sock_connect(int32_t s, uint32_t ip, uint16_t port) {
    (void) s, (void) ip, (void) port;
    return HAPI_SOCK_FAILED;
}
int32_t hapi_sock_listen(int32_t s) {
    (void) s;
    return HAPI_SOCK_FAILED;
}
int32_t hapi_sock_accept(int32_t s, uint32_t *ip, uint16_t *port) {
    (void) s, (void) ip, (void) port;
    return HAPI_SOCK_FAILED;
}
int32_t hapi_sock_send(int32_t s, const void *data, uint32_t size, uint32_t ip, uint16_t port) {
    (void) s, (void) data, (void) size, (void) ip, (void) port;
    return HAPI_SOCK_FAILED;
}
int32_t hapi_sock_recv(int32_t s, void *data, uint32_t capacity, uint32_t *ip, uint16_t *port) {
    (void) s, (void) data, (void) capacity, (void) ip, (void) port;
    return HAPI_SOCK_FAILED;
}
int hapi_sock_poll(int32_t s) {
    (void) s;
    return 0;
}
void hapi_sock_shutdown(int32_t s) { (void) s; }
void hapi_sock_close(int32_t s) { (void) s; }

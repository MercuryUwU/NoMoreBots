/*
 * No More Bots - Dead by Daylight region selector for Windows.
 *
 * Pick the server regions you want, press "Apply & close". No More Bots blocks
 * every other region's AWS GameLift endpoints in the Windows hosts file,
 * flushes the DNS cache, shows a short confirmation and then fully exits.
 * Nothing stays running: no taskbar button, no tray icon, 0 MB while you play.
 * Run it again and press "Revert" to restore normal matchmaking.
 *
 * "Lag fix" is optional: it turns off Wi-Fi power saving and limits Windows'
 * background downloads. The old values are kept in the registry for "Revert".
 *
 * "Change icon" lets you pick your own picture as the app icon. It is saved in
 * %APPDATA%\NoMoreBots\icon.ico and written into NoMoreBots.exe itself.
 *
 * Plain Win32 + GDI, no runtime needed. Build: see build.sh / README.md.
 */
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windns.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <powrprof.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commdlg.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define APP_NAME   L"No More Bots"
#define MARK_BEGIN "# >>> No More Bots BEGIN (managed by No More Bots, use Revert to remove)"
#define MARK_END   "# <<< No More Bots END"
#define KOFI_URL   L"https://ko-fi.com/mercuryuwu"
#define WM_PINGDONE (WM_APP + 1)
#define CLOSE_SECONDS 3
#define GOAL_MS 110   /* "Lower my ping" selects the regions up to this ping */

typedef struct { const wchar_t *name; const char *code; } Region;
static const Region REGIONS[] = {
    {L"N. Virginia",   "us-east-1"},      {L"Ohio",        "us-east-2"},
    {L"N. California", "us-west-1"},      {L"Oregon",      "us-west-2"},
    {L"Canada",        "ca-central-1"},   {L"São Paulo", "sa-east-1"},
    {L"Frankfurt",     "eu-central-1"},   {L"Ireland",     "eu-west-1"},
    {L"London",        "eu-west-2"},      {L"Mumbai",      "ap-south-1"},
    {L"Tokyo",         "ap-northeast-1"}, {L"Seoul",       "ap-northeast-2"},
    {L"Singapore",     "ap-southeast-1"}, {L"Sydney",      "ap-southeast-2"},
    {L"Hong Kong",     "ap-east-1"},
};
#define NREG ((int)(sizeof(REGIONS) / sizeof(REGIONS[0])))

enum { PING_WAIT = -1, PING_FAIL = -2, PING_BLOCKED = -3 };

/* Colors (match the HUD concept) */
#define C_BG      RGB(0x0E, 0x0F, 0x12)
#define C_BAR     RGB(0x15, 0x17, 0x1B)
#define C_PANEL   RGB(0x17, 0x19, 0x1E)
#define C_PANEL_H RGB(0x1E, 0x21, 0x27)
#define C_BORDER  RGB(0x26, 0x2A, 0x31)
#define C_BORDER2 RGB(0x2E, 0x33, 0x3B)
#define C_TEXT    RGB(0xE8, 0xE9, 0xEC)
#define C_MUTED   RGB(0x9B, 0xA1, 0xAB)
#define C_ACCENT  RGB(0x2D, 0xD4, 0xBF)
#define C_ACCENT_H RGB(0x5E, 0xE3, 0xD1)
#define C_SEL_BG  RGB(0x0F, 0x2B, 0x29)
#define C_GOOD    RGB(0x5B, 0xD4, 0x7F)
#define C_OK      RGB(0xE5, 0xB5, 0x3B)
#define C_BAD     RGB(0xF0, 0x7A, 0x6A)

#define C_KOFI    RGB(0x29, 0xAB, 0xE0)
#define C_KOFI_H  RGB(0x4B, 0xBD, 0xEA)

/* ---------------------------------------------------------------- state -- */
static HWND g_hwnd;
static int  g_dpi = 96;
static volatile LONG g_ping[NREG];
static volatile LONG g_spike[NREG];  /* how far the ping jumps above normal, ms */
static volatile LONG g_loss[NREG];   /* lost packets, % */
static volatile LONG g_final[NREG];  /* 1 when all samples are in */
static volatile LONG g_homePing = PING_WAIT, g_homeSpike, g_homeLoss;
static BOOL g_lagOn, g_lagSel;       /* lag fix: active now / wanted */
static volatile LONG g_pingGen;
static BOOL g_sel[NREG];
static BOOL g_blocked[NREG];     /* what the hosts file currently blocks */
static BOOL g_locked;            /* our section exists in hosts */
static int  g_hover = -1;        /* hit id under mouse */
static int  g_pressed = -1;
static BOOL g_done;              /* showing the confirmation screen */
static int  g_countdown;
static wchar_t g_doneTitle[64], g_doneText[512];
static HFONT f_title, f_tag, f_body, f_bodyB, f_small, f_label, f_big, f_btn;

/* hit ids */
enum { H_NONE = -1, H_MIN = 100, H_CLOSE, H_REPING, H_BEST, H_LAG, H_REVERT, H_APPLY, H_ICON, H_KOFI };

static int S(int v) { return MulDiv(v, g_dpi, 96); }

/* ---------------------------------------------------------- hosts file -- */
static void hosts_path(wchar_t *out, size_t n) {
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    _snwprintf(out, n, L"%s\\drivers\\etc\\hosts", sys);
    out[n - 1] = 0;
}

static char *read_file(const wchar_t *path, DWORD *len) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { *len = 0; char *e = malloc(1); e[0] = 0; return e; }
    DWORD sz = GetFileSize(h, NULL), rd = 0;
    char *buf = malloc(sz + 1);
    ReadFile(h, buf, sz, &rd, NULL);
    CloseHandle(h);
    buf[rd] = 0; *len = rd;
    return buf;
}

/* Returns hosts content with our managed section removed (malloc'd). */
static char *strip_section(const char *src) {
    size_t n = strlen(src);
    char *out = malloc(n + 3), *o = out;
    const char *p = src;
    BOOL inside = FALSE;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t ll = eol ? (size_t)(eol - p + 1) : strlen(p);
        if (!inside && (strncmp(p, "# >>> No More Bots BEGIN", 24) == 0 || strncmp(p, "# >>> Region" "Hop BEGIN", 21) == 0)) inside = TRUE;
        else if (inside && (strncmp(p, MARK_END, strlen(MARK_END)) == 0 || strncmp(p, "# <<< Region" "Hop END", 19) == 0)) inside = FALSE;
        else if (!inside) { memcpy(o, p, ll); o += ll; }
        p += ll;
    }
    /* trim trailing blank lines, then end with one newline */
    while (o > out && (o[-1] == '\n' || o[-1] == '\r' || o[-1] == ' ')) o--;
    if (o > out) { *o++ = '\r'; *o++ = '\n'; }
    *o = 0;
    return out;
}

static void load_state(void) {
    wchar_t path[MAX_PATH]; DWORD len;
    hosts_path(path, MAX_PATH);
    char *s = read_file(path, &len);
    memset(g_blocked, 0, sizeof g_blocked);
    g_locked = FALSE;
    const char *b = strstr(s, "# >>> No More Bots BEGIN");
    if (!b) b = strstr(s, "# >>> Region" "Hop BEGIN");  /* older builds */
    if (b) {
        const char *e = strstr(b, MARK_END);
        if (!e) e = strstr(b, "# <<< Region" "Hop END");
        if (!e) e = b + strlen(b);
        g_locked = TRUE;
        for (int i = 0; i < NREG; i++) {
            char key[64];
            snprintf(key, sizeof key, "gamelift.%s.", REGIONS[i].code);
            const char *f = strstr(b, key);
            if (f && f < e) g_blocked[i] = TRUE;
        }
    }
    for (int i = 0; i < NREG; i++) g_sel[i] = g_locked && !g_blocked[i];
    free(s);
}

static void flush_dns(void) {
    HMODULE m = LoadLibraryW(L"dnsapi.dll");
    if (m) {
        typedef BOOL (WINAPI *Fn)(void);
        Fn f = (Fn)(void *)GetProcAddress(m, "DnsFlushResolverCache");
        if (f) f();
        FreeLibrary(m);
    }
}

/* Writes hosts. block==NULL means revert (remove our section). */
static BOOL write_hosts(const BOOL *block, wchar_t *err, size_t errn) {
    wchar_t path[MAX_PATH], bak[MAX_PATH + 32]; DWORD len;
    hosts_path(path, MAX_PATH);
    _snwprintf(bak, MAX_PATH + 32, L"%s.nomorebots.bak", path);
    if (GetFileAttributesW(bak) == INVALID_FILE_ATTRIBUTES) CopyFileW(path, bak, TRUE);

    char *orig = read_file(path, &len);
    char *base = strip_section(orig);
    free(orig);

    size_t cap = strlen(base) + 4096;
    char *out = malloc(cap);
    strcpy(out, base);
    free(base);
    if (block) {
        strcat(out, "\r\n" MARK_BEGIN "\r\n");
        for (int i = 0; i < NREG; i++) {
            if (!block[i]) continue;
            char line[256];
            snprintf(line, sizeof line,
                     "0.0.0.0 gamelift.%s.amazonaws.com\r\n"
                     "0.0.0.0 gamelift.%s.api.aws\r\n"
                     "0.0.0.0 gamelift-ping.%s.api.aws\r\n",
                     REGIONS[i].code, REGIONS[i].code, REGIONS[i].code);
            strcat(out, line);
        }
        strcat(out, MARK_END "\r\n");
    }

    DWORD attr = GetFileAttributesW(path);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(path, attr & ~FILE_ATTRIBUTE_READONLY);

    HANDLE h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        _snwprintf(err, errn, L"Could not write the hosts file (error %lu).\n\n"
                   L"Run No More Bots as administrator, and if your antivirus protects the "
                   L"hosts file, allow No More Bots.", e);
        free(out);
        return FALSE;
    }
    DWORD wr = 0, n = (DWORD)strlen(out);
    BOOL ok = WriteFile(h, out, n, &wr, NULL) && wr == n;
    CloseHandle(h);
    free(out);
    if (!ok) { _snwprintf(err, errn, L"Writing the hosts file failed."); return FALSE; }
    flush_dns();
    return TRUE;
}

/* ------------------------------------------------------------- lag fix -- */
/* Two Windows settings that can cause lag spikes in game:
 *  - Wi-Fi power saving of the active power plan -> maximum performance
 *  - Delivery Optimization (Windows Update, Store) background downloads -> 10%
 * The old values are saved under SAVE_KEY; the key exists while the fix is on. */
#define SAVE_KEY L"SOFTWARE\\NoMoreBots\\LagFix"
#define DO_KEY   L"SOFTWARE\\Policies\\Microsoft\\Windows\\DeliveryOptimization"
#define DO_VALUE L"DOPercentageMaxBackgroundBandwidth"
static const GUID WIFI_SUB = {0x19cbb8fa, 0x5279, 0x450e, {0x9f, 0xac, 0x8a, 0x3d, 0x5f, 0xed, 0xd0, 0xc1}};
static const GUID WIFI_SET = {0x12bbebe6, 0x58d6, 0x4636, {0x95, 0xbb, 0x32, 0x17, 0xef, 0x86, 0x7c, 0x1a}};

static BOOL reg_get(const wchar_t *key, const wchar_t *name, DWORD type, void *out, DWORD size) {
    return RegGetValueW(HKEY_LOCAL_MACHINE, key, name, type, NULL, out, &size) == ERROR_SUCCESS;
}
static BOOL reg_set(const wchar_t *key, const wchar_t *name, DWORD type, const void *v, DWORD size) {
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, key, name, type, v, size) == ERROR_SUCCESS;
}

static BOOL lagfix_active(void) {
    DWORD on;
    return reg_get(SAVE_KEY, L"On", RRF_RT_REG_DWORD, &on, sizeof on);
}

static BOOL lagfix_on(void) {
    if (lagfix_active()) return TRUE;
    DWORD one = 1, ten = 10, zero = 0, v, ac, dc;
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, SAVE_KEY);

    /* save everything first, so a failure half way can still be undone */
    GUID *plan = NULL;
    BOOL wifi = PowerGetActiveScheme(NULL, &plan) == ERROR_SUCCESS &&
                PowerReadACValueIndex(NULL, plan, &WIFI_SUB, &WIFI_SET, &ac) == ERROR_SUCCESS &&
                PowerReadDCValueIndex(NULL, plan, &WIFI_SUB, &WIFI_SET, &dc) == ERROR_SUCCESS;
    BOOL ok = TRUE;
    if (wifi) ok = reg_set(SAVE_KEY, L"WifiAC", REG_DWORD, &ac, sizeof ac) &&
                   reg_set(SAVE_KEY, L"WifiDC", REG_DWORD, &dc, sizeof dc) &&
                   reg_set(SAVE_KEY, L"Plan", REG_BINARY, plan, sizeof *plan);
    if (reg_get(DO_KEY, DO_VALUE, RRF_RT_REG_DWORD, &v, sizeof v))
        ok = ok && reg_set(SAVE_KEY, L"Downloads", REG_DWORD, &v, sizeof v);
    ok = ok && reg_set(SAVE_KEY, L"On", REG_DWORD, &one, sizeof one);

    if (ok && wifi) {
        PowerWriteACValueIndex(NULL, plan, &WIFI_SUB, &WIFI_SET, zero);
        PowerWriteDCValueIndex(NULL, plan, &WIFI_SUB, &WIFI_SET, zero);
        PowerSetActiveScheme(NULL, plan);   /* makes the new values take effect */
    }
    if (plan) LocalFree(plan);
    if (ok) ok = reg_set(DO_KEY, DO_VALUE, REG_DWORD, &ten, sizeof ten);
    return ok;
}

static BOOL lagfix_off(void) {
    if (!lagfix_active()) return TRUE;
    DWORD v, ac, dc;
    GUID plan, *cur = NULL;
    BOOL ok = TRUE;
    if (reg_get(SAVE_KEY, L"Plan", RRF_RT_REG_BINARY, &plan, sizeof plan) &&
        reg_get(SAVE_KEY, L"WifiAC", RRF_RT_REG_DWORD, &ac, sizeof ac) &&
        reg_get(SAVE_KEY, L"WifiDC", RRF_RT_REG_DWORD, &dc, sizeof dc)) {
        /* a plan deleted since then has nothing left to restore, so errors are ignored */
        PowerWriteACValueIndex(NULL, &plan, &WIFI_SUB, &WIFI_SET, ac);
        PowerWriteDCValueIndex(NULL, &plan, &WIFI_SUB, &WIFI_SET, dc);
        if (PowerGetActiveScheme(NULL, &cur) == ERROR_SUCCESS) {
            if (memcmp(cur, &plan, sizeof plan) == 0) PowerSetActiveScheme(NULL, cur);
            LocalFree(cur);
        }
    }
    if (reg_get(SAVE_KEY, L"Downloads", RRF_RT_REG_DWORD, &v, sizeof v))
        ok = reg_set(DO_KEY, DO_VALUE, REG_DWORD, &v, sizeof v);
    else {
        LSTATUS e = RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, DO_KEY, DO_VALUE);
        ok = e == ERROR_SUCCESS || e == ERROR_FILE_NOT_FOUND;
    }
    if (ok) RegDeleteTreeW(HKEY_LOCAL_MACHINE, SAVE_KEY);
    return ok;
}

/* ---------------------------------------------------------------- ping -- */
#define SAMPLES 12
#define SAMPLE_GAP 350   /* the ping servers allow about 3 packets a second */
#define LOST (-1)
typedef struct { int idx; LONG gen; } PingArg;

/* Looks up a region's real address. The hosts file is skipped, so regions we
 * block still show their ping. Falls back to the normal lookup if that fails.
 * Returns 0, PING_FAIL or PING_BLOCKED. */
static int resolve_region(const char *host, struct sockaddr_in *out) {
    memset(out, 0, sizeof *out);
    out->sin_family = AF_INET;
    out->sin_port = htons(443);

    PDNS_RECORDA rec = NULL;
    if (DnsQuery_A(host, DNS_TYPE_A, DNS_QUERY_BYPASS_CACHE | DNS_QUERY_NO_HOSTS_FILE,
                   NULL, (void *)&rec, NULL) == 0) {
        for (PDNS_RECORDA r = rec; r; r = r->pNext)
            if (r->wType == DNS_TYPE_A) { out->sin_addr.s_addr = r->Data.A.IpAddress; break; }
        DnsFree(rec, DnsFreeRecordList);
        if (out->sin_addr.s_addr) return 0;
    }

    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, "443", &hints, &res) != 0 || !res) return PING_FAIL;
    out->sin_addr = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
    freeaddrinfo(res);
    if (out->sin_addr.s_addr == 0 || out->sin_addr.s_addr == htonl(0x7F000001)) return PING_BLOCKED;
    return 0;
}

static int tcp_ping_once(const struct sockaddr_in *sa) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return PING_FAIL;
    u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
    connect(s, (const struct sockaddr *)sa, sizeof *sa);
    fd_set w, x; FD_ZERO(&w); FD_ZERO(&x); FD_SET(s, &w); FD_SET(s, &x);
    struct timeval tv = {2, 0};
    int r = select(0, NULL, &w, &x, &tv);
    QueryPerformanceCounter(&t1);
    int ms = PING_FAIL;
    if (r > 0 && FD_ISSET(s, &w)) ms = (int)((t1.QuadPart - t0.QuadPart) * 1000 / f.QuadPart);
    closesocket(s);
    return ms;
}

/* One UDP packet to a GameLift ping server: the same kind of traffic as the game. */
static int udp_ping_once(const struct sockaddr_in *sa) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return LOST;
    int ms = LOST;
    LARGE_INTEGER f, t0, t1;
    if (connect(s, (const struct sockaddr *)sa, sizeof *sa) == 0) {
        QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
        send(s, "ping", 4, 0);
        fd_set r; FD_ZERO(&r); FD_SET(s, &r);
        struct timeval tv = {1, 0};
        char buf[512];
        if (select(0, &r, NULL, NULL, &tv) > 0 && recv(s, buf, sizeof buf, 0) >= 0) {
            QueryPerformanceCounter(&t1);
            ms = (int)((t1.QuadPart - t0.QuadPart) * 1000 / f.QuadPart);
        }
    }
    closesocket(s);
    return ms;
}

/* Normal ping (median), spikes and loss from a list of samples (ms or LOST).
 * One odd sample is ignored: a spike has to happen at least twice. */
static void summarize(const int *in, int n, LONG *ping, LONG *spike, LONG *loss) {
    int v[64], k = 0;
    for (int i = 0; i < n; i++) if (in[i] >= 0) {
        int j = k++;
        while (j > 0 && v[j - 1] > in[i]) { v[j] = v[j - 1]; j--; }
        v[j] = in[i];
    }
    *loss = (n - k) * 100 / n;
    *ping = k ? v[k / 2] : PING_FAIL;
    *spike = k > 2 ? v[k - 2] - v[k / 2] : 0;
}

static DWORD WINAPI ping_thread(LPVOID p) {
    PingArg a = *(PingArg *)p; free(p);
    const char *code = REGIONS[a.idx].code;
    char host[128];
    struct sockaddr_in sa;
    int v[SAMPLES], n = 0, got = 0;
    LONG ping, spike = 0, loss = 0;

    snprintf(host, sizeof host, "gamelift-ping.%s.api.aws", code);
    ping = resolve_region(host, &sa);
    if (ping == 0) {
        sa.sin_port = htons(7770);
        for (n = 0; n < SAMPLES && a.gen == g_pingGen; n++) {
            if (n == 3 && !got) break;   /* UDP seems blocked on this network */
            v[n] = udp_ping_once(&sa);
            if (v[n] >= 0) got++;
            if (n == 2 && got) {         /* show a first number early */
                summarize(v, 3, &ping, &spike, &loss);
                InterlockedExchange(&g_ping[a.idx], ping);
                PostMessageW(g_hwnd, WM_PINGDONE, 0, 0);
            }
            Sleep(SAMPLE_GAP);
        }
    }
    if (got) summarize(v, n, &ping, &spike, &loss);
    else {
        /* fall back to timing a TCP connection: no spike or loss numbers */
        snprintf(host, sizeof host, "gamelift.%s.amazonaws.com", code);
        ping = resolve_region(host, &sa);
        if (ping != 0) {   /* Hong Kong has no public GameLift address: use EC2 in the same region */
            snprintf(host, sizeof host, "ec2.%s.amazonaws.com", code);
            ping = resolve_region(host, &sa);
        }
        BOOL found = ping == 0;
        if (found) ping = PING_FAIL;
        for (int k = 0; found && k < 3; k++) {
            int ms = tcp_ping_once(&sa);
            if (ms >= 0 && (ping < 0 || ms < ping)) ping = ms;
        }
        spike = loss = 0;
    }
    if (a.gen == g_pingGen) {
        InterlockedExchange(&g_spike[a.idx], spike);
        InterlockedExchange(&g_loss[a.idx], loss);
        InterlockedExchange(&g_ping[a.idx], ping);
        InterlockedExchange(&g_final[a.idx], 1);
        PostMessageW(g_hwnd, WM_PINGDONE, 0, 0);
    }
    return 0;
}

/* Pings the router, to tell lag at home from lag on the internet. */
static DWORD WINAPI home_thread(LPVOID p) {
    LONG gen = (LONG)(LONG_PTR)p, ping = PING_FAIL, spike = 0, loss = 0;
    MIB_IPFORWARDROW row;
    HANDLE h = IcmpCreateFile();
    if (h != INVALID_HANDLE_VALUE) {
        if (GetBestRoute(inet_addr("8.8.8.8"), 0, &row) == NO_ERROR && row.dwForwardNextHop) {
            int v[SAMPLES * 2], n;
            for (n = 0; n < SAMPLES * 2 && gen == g_pingGen; n++) {
                BYTE buf[sizeof(ICMP_ECHO_REPLY) + 64];
                char data[] = "ping";
                DWORD got = IcmpSendEcho(h, row.dwForwardNextHop, data, 4, NULL, buf, sizeof buf, 1000);
                ICMP_ECHO_REPLY *e = (ICMP_ECHO_REPLY *)buf;
                v[n] = got && e->Status == IP_SUCCESS ? (int)e->RoundTripTime : LOST;
                if (n == 3 && v[0] < 0 && v[1] < 0 && v[2] < 0 && v[3] < 0) { n++; break; }
                Sleep(SAMPLE_GAP / 2);
            }
            if (n) summarize(v, n, &ping, &spike, &loss);
        }
        IcmpCloseHandle(h);
    }
    if (gen == g_pingGen) {
        InterlockedExchange(&g_homeSpike, spike);
        InterlockedExchange(&g_homeLoss, loss);
        InterlockedExchange(&g_homePing, ping);
        PostMessageW(g_hwnd, WM_PINGDONE, 0, 0);
    }
    return 0;
}

static void start_pings(void) {
    LONG gen = InterlockedIncrement(&g_pingGen);
    for (int i = 0; i < NREG; i++) {
        g_ping[i] = PING_WAIT;
        g_spike[i] = g_loss[i] = g_final[i] = 0;
        PingArg *a = malloc(sizeof *a); a->idx = i; a->gen = gen;
        HANDLE t = CreateThread(NULL, 64 * 1024, ping_thread, a, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (t) CloseHandle(t); else free(a);
    }
    g_homePing = PING_WAIT;
    HANDLE t = CreateThread(NULL, 64 * 1024, home_thread, (LPVOID)(LONG_PTR)gen,
                            STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (t) CloseHandle(t);
}

/* The region with the lowest and steadiest ping, or -1 while pings are running
 * or if all failed. Each 1% of lost packets counts like 5 ms of ping. */
static int best_region(void) {
    int best = -1; LONG low = 0;
    for (int i = 0; i < NREG; i++) {
        if (!g_final[i]) return -1;
        LONG score = g_ping[i] + g_spike[i] + g_loss[i] * 5;
        if (g_ping[i] >= 0 && (best < 0 || score < low)) { best = i; low = score; }
    }
    return best;
}

/* Selects every region at or under GOAL_MS, so matchmaking still works when the
 * game has one of them turned off. If none is that close, selects the best one. */
static void select_low_ping(void) {
    int best = best_region();
    if (best < 0) return;
    for (int i = 0; i < NREG; i++)
        g_sel[i] = i == best || (g_ping[i] >= 0 && g_ping[i] <= GOAL_MS && g_loss[i] < 5);
}

/* -------------------------------------------------------------- layout -- */
#define WIN_W 480
#define WIN_H 720
static RECT R(int l, int t, int r, int b) { RECT rc = {S(l), S(t), S(r), S(b)}; return rc; }
static RECT rc_icon(void)   { return R(296, 12, 388, 36); }
static RECT rc_min(void)    { return R(396, 8, 432, 40); }
static RECT rc_close(void)  { return R(436, 8, 472, 40); }
static RECT rc_status(void) { return R(18, 64, 462, 104); }
static RECT rc_reping(void) { return R(386, 68, 458, 100); }
static RECT rc_best(void) { return R(206, 111, 334, 137); }
static RECT rc_cell(int i)  {
    int col = i % 2, row = i / 2;
    int x = 18 + col * (218 + 8), y = 142 + row * (46 + 7);
    return R(x, y, x + 218, y + 46);
}
static RECT rc_lag(void)    { return rc_cell(NREG); }   /* the free cell after the regions */
static RECT rc_revert(void) { return R(18, 606, 138, 652); }
static RECT rc_apply(void)  { return R(146, 606, 462, 652); }

static RECT rc_kofi(void)   { return R(318, 672, 462, 704); }

static int hit_test(int x, int y) {
    POINT pt = {x, y}; RECT rc;
    rc = rc_min();   if (PtInRect(&rc, pt)) return H_MIN;
    rc = rc_close(); if (PtInRect(&rc, pt)) return H_CLOSE;
    if (g_done) return H_NONE;
    rc = rc_icon();  if (PtInRect(&rc, pt)) return H_ICON;
    rc = rc_reping(); if (PtInRect(&rc, pt)) return H_REPING;
    rc = rc_best(); if (PtInRect(&rc, pt) && best_region() >= 0) return H_BEST;
    for (int i = 0; i < NREG; i++) { rc = rc_cell(i); if (PtInRect(&rc, pt)) return i; }
    rc = rc_lag(); if (PtInRect(&rc, pt)) return H_LAG;
    rc = rc_revert(); if (PtInRect(&rc, pt)) return H_REVERT;
    rc = rc_apply();  if (PtInRect(&rc, pt)) return H_APPLY;
    rc = rc_kofi();   if (PtInRect(&rc, pt)) return H_KOFI;
    return H_NONE;
}

/* ------------------------------------------------------------- drawing -- */
static void fill_round(HDC dc, RECT rc, int rad, COLORREF fill, COLORREF border) {
    HBRUSH b = CreateSolidBrush(fill);
    HPEN p = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, S(rad), S(rad));
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(b); DeleteObject(p);
}

static void text(HDC dc, const wchar_t *s, RECT rc, HFONT f, COLORREF c, UINT fmt) {
    SelectObject(dc, f); SetTextColor(dc, c);
    DrawTextW(dc, s, -1, &rc, fmt | DT_NOPREFIX);
}

static void line(HDC dc, int x1, int y1, int x2, int y2, COLORREF c, int w) {
    HPEN p = CreatePen(PS_SOLID, w, c);
    HGDIOBJ op = SelectObject(dc, p);
    MoveToEx(dc, x1, y1, NULL); LineTo(dc, x2, y2);
    SelectObject(dc, op); DeleteObject(p);
}

static void draw_globe(HDC dc, int cx, int cy, int r) {
    HPEN p = CreatePen(PS_SOLID, S(2), C_ACCENT);
    HGDIOBJ op = SelectObject(dc, p), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
    Ellipse(dc, cx - r / 2, cy - r, cx + r / 2, cy + r);
    MoveToEx(dc, cx - r, cy, NULL); LineTo(dc, cx + r, cy);
    SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(p);
}

static void make_fonts(void) {
    HFONT *all[] = {&f_title, &f_tag, &f_body, &f_bodyB, &f_small, &f_label, &f_big, &f_btn};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) if (*all[i]) DeleteObject(*all[i]);
#define MK(sz, w) CreateFontW(-S(sz), 0, 0, 0, w, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI")
    f_title = MK(16, FW_BOLD);  f_tag = MK(11, FW_NORMAL); f_body = MK(13, FW_NORMAL);
    f_bodyB = MK(13, FW_SEMIBOLD); f_small = MK(11, FW_NORMAL); f_label = MK(12, FW_SEMIBOLD);
    f_big = MK(26, FW_BOLD); f_btn = MK(14, FW_BOLD);
#undef MK
}

static void paint(HDC dc, int W, int H) {
    RECT all = {0, 0, W, H};
    HBRUSH bg = CreateSolidBrush(C_BG); FillRect(dc, &all, bg); DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);

    /* title bar */
    RECT bar = {0, 0, W, S(48)};
    HBRUSH bb = CreateSolidBrush(C_BAR); FillRect(dc, &bar, bb); DeleteObject(bb);
    line(dc, 0, S(48), W, S(48), C_BORDER, 1);
    draw_globe(dc, S(28), S(24), S(9));
    text(dc, APP_NAME, R(46, 0, 170, 48), f_title, C_TEXT, DT_SINGLELINE | DT_VCENTER);
    fill_round(dc, R(162, 15, 216, 33), 6, C_BAR, C_BORDER2);
    text(dc, L"for DBD", R(162, 15, 216, 33), f_tag, C_MUTED, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    if (!g_done) {
        RECT ic = rc_icon();
        fill_round(dc, ic, 6, g_hover == H_ICON ? C_PANEL_H : C_BAR, C_BORDER2);
        text(dc, L"Change icon", ic, f_small, g_hover == H_ICON ? C_TEXT : C_MUTED,
             DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    {
        RECT m = rc_min(), c = rc_close();
        if (g_hover == H_MIN) fill_round(dc, m, 6, C_PANEL_H, C_PANEL_H);
        if (g_hover == H_CLOSE) fill_round(dc, c, 6, RGB(0xC4, 0x2B, 0x1C), RGB(0xC4, 0x2B, 0x1C));
        int cx = (m.left + m.right) / 2, cy = (m.top + m.bottom) / 2;
        line(dc, cx - S(6), cy, cx + S(6), cy, C_MUTED, S(2) > 1 ? S(2) - 1 : 1);
        cx = (c.left + c.right) / 2; cy = (c.top + c.bottom) / 2;
        COLORREF xc = g_hover == H_CLOSE ? C_TEXT : C_MUTED;
        line(dc, cx - S(5), cy - S(5), cx + S(5), cy + S(5), xc, S(2) > 1 ? S(2) - 1 : 1);
        line(dc, cx + S(5), cy - S(5), cx - S(5), cy + S(5), xc, S(2) > 1 ? S(2) - 1 : 1);
    }

    if (g_done) {
        int cx = W / 2;
        HBRUSH gb = CreateSolidBrush(RGB(0x1B, 0x2A, 0x1F));
        HGDIOBJ ob = SelectObject(dc, gb), op = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, cx - S(36), S(180), cx + S(36), S(252));
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(gb);
        line(dc, cx - S(14), S(217), cx - S(4), S(227), C_GOOD, S(4));
        line(dc, cx - S(4), S(227), cx + S(16), S(205), C_GOOD, S(4));
        text(dc, g_doneTitle, R(20, 272, 460, 310), f_big, C_TEXT, DT_SINGLELINE | DT_CENTER);
        text(dc, g_doneText, R(60, 318, 420, 390), f_body, RGB(0xC9, 0xCD, 0xD4), DT_CENTER | DT_WORDBREAK);
        RECT box = R(56, 400, 424, 480);
        fill_round(dc, box, 8, C_PANEL, C_BORDER);
        wchar_t msg[256];
        _snwprintf(msg, 256, L"Closing in %ds. Nothing stays in your taskbar or tray, so the game "
                   L"gets all of your RAM. Open No More Bots again to change or revert.", g_countdown);
        RECT tb = R(72, 412, 408, 470);
        text(dc, msg, tb, f_body, C_MUTED, DT_CENTER | DT_WORDBREAK);
        text(dc, L"If you enjoy the app, please donate on Ko-fi", R(20, 520, 460, 540), f_small, C_MUTED,
             DT_SINGLELINE | DT_CENTER);
        return;
    }

    /* status strip */
    fill_round(dc, rc_status(), 8, C_PANEL, C_BORDER);
    {
        HBRUSH d = CreateSolidBrush(g_locked ? C_GOOD : C_MUTED);
        HGDIOBJ ob = SelectObject(dc, d), op = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, S(30), S(80), S(38), S(88));
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(d);
        text(dc, L"Current:", R(46, 64, 110, 104), f_body, C_MUTED, DT_SINGLELINE | DT_VCENTER);
        wchar_t cur[512] = L"All regions (game default)";
        if (g_locked) {
            cur[0] = 0; int n = 0;
            for (int i = 0; i < NREG; i++) if (!g_blocked[i]) {
                if (n++) wcscat(cur, L", ");
                wcscat(cur, REGIONS[i].name);
            }
            if (!n) wcscpy(cur, L"Everything blocked");
        }
        text(dc, cur, R(106, 64, 382, 104), f_bodyB, C_TEXT, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        RECT rp = rc_reping();
        if (g_hover == H_REPING) fill_round(dc, rp, 6, C_PANEL_H, C_PANEL_H);
        text(dc, L"↻  Re-ping", rp, f_small, g_hover == H_REPING ? C_TEXT : C_MUTED,
             DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }

    /* label row */
    text(dc, L"PICK YOUR SERVERS", R(18, 114, 200, 134), f_label, C_MUTED, DT_SINGLELINE | DT_VCENTER);
    if (best_region() >= 0) {
        RECT lo = rc_best();
        fill_round(dc, lo, 6, g_hover == H_BEST ? C_PANEL_H : C_BG, C_BORDER2);
        text(dc, L"Lower my ping", lo, f_small, g_hover == H_BEST ? C_TEXT : C_MUTED,
             DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    {
        int n = 0; for (int i = 0; i < NREG; i++) n += g_sel[i];
        wchar_t s[32]; _snwprintf(s, 32, L"%d selected", n);
        text(dc, s, R(340, 114, 462, 134), f_small, C_MUTED, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    }

    /* region grid */
    for (int i = 0; i < NREG; i++) {
        RECT c = rc_cell(i);
        COLORREF fill = g_sel[i] ? C_SEL_BG : (g_hover == i ? C_PANEL_H : C_PANEL);
        COLORREF brd = g_sel[i] ? C_ACCENT : (g_hover == i ? C_BORDER2 : C_BORDER);
        fill_round(dc, c, 8, fill, brd);
        RECT nm = {c.left + S(12), c.top + S(6), c.right - S(70), c.top + S(25)};
        text(dc, REGIONS[i].name, nm, f_bodyB, C_TEXT, DT_SINGLELINE | DT_END_ELLIPSIS);
        wchar_t code[32]; _snwprintf(code, 32, L"%hs", REGIONS[i].code);
        RECT cd = {c.left + S(12), c.top + S(25), c.right - S(70), c.bottom - S(4)};
        text(dc, code, cd, f_small, RGB(0x8C, 0x93, 0xA0), DT_SINGLELINE);
        LONG p = g_ping[i];
        wchar_t ps[24]; COLORREF pc = C_MUTED;
        if (p == PING_WAIT) wcscpy(ps, L"…");
        else if (p == PING_BLOCKED) wcscpy(ps, L"blocked");
        else if (p == PING_FAIL) wcscpy(ps, L"n/a");
        else { _snwprintf(ps, 24, L"%ld ms", p); pc = p < 60 ? C_GOOD : p < 150 ? C_OK : C_BAD; }
        BOOL stats = g_final[i] && p >= 0 && (g_loss[i] > 0 || g_spike[i] >= 15);
        RECT pr = {c.right - S(80), stats ? c.top + S(6) : c.top, c.right - S(12), stats ? c.top + S(25) : c.bottom};
        if (stats) {   /* second line only when the connection is not steady */
            wchar_t st[32];
            if (g_loss[i] > 0) _snwprintf(st, 32, L"%ld%% lost", g_loss[i]);
            else _snwprintf(st, 32, L"+%ld ms spikes", g_spike[i]);
            RECT sr = {c.right - S(100), c.top + S(25), c.right - S(12), c.bottom - S(4)};
            text(dc, st, sr, f_small, C_BAD, DT_SINGLELINE | DT_RIGHT);
        }
        text(dc, ps, pr, f_bodyB, pc, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    }

    /* lag fix switch */
    {
        RECT c = rc_lag();
        fill_round(dc, c, 8, g_lagSel ? C_SEL_BG : (g_hover == H_LAG ? C_PANEL_H : C_PANEL),
                   g_lagSel ? C_ACCENT : C_BORDER2);
        RECT nm = {c.left + S(12), c.top + S(6), c.right - S(50), c.top + S(25)};
        text(dc, L"Lag fix", nm, f_bodyB, C_TEXT, DT_SINGLELINE);
        RECT ds = {c.left + S(12), c.top + S(25), c.right - S(50), c.bottom - S(4)};
        text(dc, L"Wi-Fi + Windows downloads", ds, f_small, RGB(0x8C, 0x93, 0xA0), DT_SINGLELINE);
        RECT on = {c.right - S(50), c.top, c.right - S(12), c.bottom};
        text(dc, g_lagSel ? L"On" : L"Off", on, f_bodyB, g_lagSel ? C_ACCENT : C_MUTED,
             DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    }

    /* home network line */
    {
        wchar_t s[160]; COLORREF hc = C_MUTED;
        LONG hp = g_homePing;
        if (hp == PING_WAIT) wcscpy(s, L"Checking your home network…");
        else if (hp < 0) wcscpy(s, L"Home network: your router doesn't answer pings, so it can't be checked.");
        else if (g_homeLoss >= 5 || g_homeSpike >= 20) {
            hc = C_BAD;
            if (g_homeLoss >= 5) _snwprintf(s, 160, L"Home network: losing %ld%% of packets. Use a cable or move closer to the router.", g_homeLoss);
            else _snwprintf(s, 160, L"Home network: spikes of +%ld ms. Use a cable or move closer to the router.", g_homeSpike);
        } else {
            hc = C_GOOD;
            wcscpy(s, L"Home network: steady. Any lag comes from outside your home.");
        }
        text(dc, s, R(18, 566, 462, 600), f_small, hc, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }

    /* buttons */
    fill_round(dc, rc_revert(), 8, g_hover == H_REVERT ? C_PANEL_H : C_PANEL, C_BORDER2);
    text(dc, L"Revert", rc_revert(), f_bodyB, C_TEXT, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    COLORREF ac = g_hover == H_APPLY ? C_ACCENT_H : C_ACCENT;
    fill_round(dc, rc_apply(), 8, ac, ac);
    text(dc, L"Apply & close", rc_apply(), f_btn, RGB(0x04, 0x20, 0x1C), DT_SINGLELINE | DT_VCENTER | DT_CENTER);

    /* donate footer */
    line(dc, S(18), S(664), S(462), S(664), RGB(0x22, 0x26, 0x2C), 1);
    text(dc, L"If you enjoy the app, please donate on Ko-fi", R(18, 672, 316, 704), f_small, C_MUTED,
         DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    COLORREF kc = g_hover == H_KOFI ? C_KOFI_H : C_KOFI;
    fill_round(dc, rc_kofi(), 32, kc, kc);
    text(dc, L"♥  Support on Ko-fi", rc_kofi(), f_label, RGB(0x06, 0x13, 0x1A),
         DT_SINGLELINE | DT_VCENTER | DT_CENTER);
}

/* ------------------------------------------------------------- actions -- */
static void finish(const wchar_t *title, const wchar_t *body) {
    wcsncpy(g_doneTitle, title, 63); g_doneTitle[63] = 0;
    wcsncpy(g_doneText, body, 511); g_doneText[511] = 0;
    g_done = TRUE; g_countdown = CLOSE_SECONDS; g_hover = -1;
    SetTimer(g_hwnd, 1, 1000, NULL);
    InvalidateRect(g_hwnd, NULL, FALSE);
}

static void do_apply(void) {
    int n = 0; for (int i = 0; i < NREG; i++) n += g_sel[i];
    BOOL lagChanged = g_lagSel != g_lagOn;
    if (lagChanged && !(g_lagSel ? lagfix_on() : lagfix_off())) {
        if (g_lagSel) lagfix_off();
        MessageBoxW(g_hwnd, L"Could not change the lag fix settings. Run No More Bots as administrator.",
                    APP_NAME, MB_ICONERROR);
        return;
    }
    g_lagOn = g_lagSel;
    if (!n && lagChanged && !g_locked) {   /* only the lag fix, no region lock */
        finish(g_lagOn ? L"Lag fix is on" : L"Lag fix is off", L"All regions are still allowed.");
        return;
    }
    if (!n) {
        MessageBoxW(g_hwnd, L"Pick at least one region first, or press Revert to allow all regions.",
                    APP_NAME, MB_ICONINFORMATION);
        return;
    }
    BOOL block[NREG]; for (int i = 0; i < NREG; i++) block[i] = !g_sel[i];
    wchar_t err[512];
    if (!write_hosts(block, err, 512)) { MessageBoxW(g_hwnd, err, APP_NAME, MB_ICONERROR); return; }
    wchar_t body[512] = L"You will only match on: ";
    int k = 0;
    for (int i = 0; i < NREG; i++) if (g_sel[i]) { if (k++) wcscat(body, L", "); wcscat(body, REGIONS[i].name); }
    wcscat(body, L".\nRestart Dead by Daylight if it is already open.");
    finish(L"Region locked", body);
}

static void do_revert(void) {
    wchar_t err[512];
    if (!lagfix_off()) {
        MessageBoxW(g_hwnd, L"Could not undo the lag fix. Run No More Bots as administrator.", APP_NAME, MB_ICONERROR);
        return;
    }
    g_lagOn = g_lagSel = FALSE;
    if (!write_hosts(NULL, err, 512)) { MessageBoxW(g_hwnd, err, APP_NAME, MB_ICONERROR); return; }
    finish(L"Back to default", L"All regions are allowed again.\nRestart Dead by Daylight if it is already open.");
}

/* ---------------------------------------------------------------- icon -- */
/* A set of icon images. Each image is stored the way .ico files and exe
 * resources store it: a PNG, or a 32-bit DIB with an AND mask. */
#define ICON_MAX 8
#define RES_LANG MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)
typedef struct { int w, h, bpp; BYTE *data; DWORD size; } IconImg;
typedef struct { int n; IconImg img[ICON_MAX]; } IconSet;

static HICON g_icBig, g_icSmall;

static WORD rd16(const BYTE *p) { return (WORD)(p[0] | p[1] << 8); }
static DWORD rd32(const BYTE *p) { return (DWORD)p[0] | (DWORD)p[1] << 8 | (DWORD)p[2] << 16 | (DWORD)p[3] << 24; }
static void wr16(BYTE *p, WORD v) { p[0] = (BYTE)v; p[1] = (BYTE)(v >> 8); }
static void wr32(BYTE *p, DWORD v) { wr16(p, (WORD)v); wr16(p + 2, (WORD)(v >> 16)); }

static void iconset_free(IconSet *s) {
    for (int i = 0; i < s->n; i++) free(s->img[i].data);
    s->n = 0;
}

/* Parses the bytes of an .ico file. */
static BOOL iconset_from_ico(const BYTE *b, DWORD len, IconSet *s) {
    s->n = 0;
    if (len < 6 || rd16(b) != 0 || rd16(b + 2) != 1) return FALSE;
    int cnt = rd16(b + 4);
    if (cnt < 1 || 6 + 16 * (DWORD)cnt > len) return FALSE;
    for (int i = 0; i < cnt && s->n < ICON_MAX; i++) {
        const BYTE *e = b + 6 + 16 * i;
        DWORD size = rd32(e + 8), off = rd32(e + 12);
        if (off > len || size > len - off || size < 8) continue;
        IconImg *im = &s->img[s->n];
        im->w = e[0] ? e[0] : 256;
        im->h = e[1] ? e[1] : 256;
        im->bpp = rd16(e + 6) ? rd16(e + 6) : 32;
        im->data = malloc(size);
        memcpy(im->data, b + off, size);
        im->size = size;
        s->n++;
    }
    return s->n > 0;
}

/* Turns top-down BGRA pixels into an icon image (32-bit DIB + empty AND mask). */
static void add_dib(IconSet *s, int sz, const BYTE *px) {
    DWORD mask_row = ((sz + 31) / 32) * 4;
    DWORD size = 40 + (DWORD)sz * sz * 4 + mask_row * sz;
    BYTE *d = calloc(1, size);
    wr32(d, 40); wr32(d + 4, sz); wr32(d + 8, sz * 2); wr16(d + 12, 1); wr16(d + 14, 32);
    wr32(d + 20, (DWORD)sz * sz * 4);
    for (int y = 0; y < sz; y++)  /* DIB rows go bottom-up */
        memcpy(d + 40 + (DWORD)(sz - 1 - y) * sz * 4, px + (DWORD)y * sz * 4, (size_t)sz * 4);
    IconImg *im = &s->img[s->n++];
    im->w = im->h = sz; im->bpp = 32; im->data = d; im->size = size;
}

/* Loads any picture GDI+ can read (.png, .jpg, .bmp, .gif, .ico) and renders
 * it into square icon sizes, keeping its shape and transparency. */
typedef struct { UINT32 version; void *cb; BOOL noThread, noCodecs; } GdipInput;
typedef int (WINAPI *GdipStartupFn)(ULONG_PTR *, const GdipInput *, void *);
typedef void (WINAPI *GdipShutdownFn)(ULONG_PTR);
typedef int (WINAPI *GdipFromFileFn)(const WCHAR *, void **);
typedef int (WINAPI *GdipSizeFn)(void *, UINT *);
typedef int (WINAPI *GdipFromScan0Fn)(INT, INT, INT, INT, BYTE *, void **);
typedef int (WINAPI *GdipContextFn)(void *, void **);
typedef int (WINAPI *GdipModeFn)(void *, int);
typedef int (WINAPI *GdipDrawFn)(void *, void *, INT, INT, INT, INT);
typedef int (WINAPI *GdipFreeFn)(void *);

static BOOL iconset_from_picture(const wchar_t *path, IconSet *s) {
    s->n = 0;
    HMODULE g = LoadLibraryW(L"gdiplus.dll");
    if (!g) return FALSE;
#define GP(T, n) T n = (T)(void *)GetProcAddress(g, #n)
    GP(GdipStartupFn, GdiplusStartup);           GP(GdipShutdownFn, GdiplusShutdown);
    GP(GdipFromFileFn, GdipCreateBitmapFromFile); GP(GdipSizeFn, GdipGetImageWidth);
    GP(GdipSizeFn, GdipGetImageHeight);          GP(GdipFromScan0Fn, GdipCreateBitmapFromScan0);
    GP(GdipContextFn, GdipGetImageGraphicsContext);
    GP(GdipModeFn, GdipSetInterpolationMode);    GP(GdipModeFn, GdipSetPixelOffsetMode);
    GP(GdipDrawFn, GdipDrawImageRectI);          GP(GdipFreeFn, GdipDeleteGraphics);
    GP(GdipFreeFn, GdipDisposeImage);
#undef GP
    if (!GdiplusStartup || !GdiplusShutdown || !GdipCreateBitmapFromFile || !GdipGetImageWidth ||
        !GdipGetImageHeight || !GdipCreateBitmapFromScan0 || !GdipGetImageGraphicsContext ||
        !GdipSetInterpolationMode || !GdipSetPixelOffsetMode || !GdipDrawImageRectI ||
        !GdipDeleteGraphics || !GdipDisposeImage) { FreeLibrary(g); return FALSE; }

    ULONG_PTR tok = 0; GdipInput in = {1, NULL, FALSE, FALSE};
    if (GdiplusStartup(&tok, &in, NULL) != 0) { FreeLibrary(g); return FALSE; }
    void *img = NULL;
    BOOL ok = FALSE;
    if (GdipCreateBitmapFromFile(path, &img) == 0 && img) {
        UINT iw = 0, ih = 0;
        GdipGetImageWidth(img, &iw); GdipGetImageHeight(img, &ih);
        if (iw && ih) {
            static const int SIZES[] = {256, 64, 48, 32, 24, 16};
            ok = TRUE;
            for (int k = 0; k < 6 && ok; k++) {
                int sz = SIZES[k], dw = sz, dh = sz;
                if (iw >= ih) dh = (int)((double)ih * sz / iw + 0.5); else dw = (int)((double)iw * sz / ih + 0.5);
                if (dw < 1) dw = 1;
                if (dh < 1) dh = 1;
                BYTE *px = calloc((size_t)sz * sz, 4);
                void *bmp = NULL, *gr = NULL;
                /* 0x26200A = PixelFormat32bppARGB; GDI+ draws straight into px */
                if (GdipCreateBitmapFromScan0(sz, sz, sz * 4, 0x26200A, px, &bmp) == 0 && bmp &&
                    GdipGetImageGraphicsContext(bmp, &gr) == 0 && gr) {
                    GdipSetInterpolationMode(gr, 7);   /* high quality bicubic */
                    GdipSetPixelOffsetMode(gr, 2);     /* high quality */
                    ok = GdipDrawImageRectI(gr, img, (sz - dw) / 2, (sz - dh) / 2, dw, dh) == 0;
                } else ok = FALSE;
                if (gr) GdipDeleteGraphics(gr);
                if (bmp) GdipDisposeImage(bmp);
                if (ok) add_dib(s, sz, px);
                free(px);
            }
        }
        GdipDisposeImage(img);
    }
    GdiplusShutdown(tok);
    FreeLibrary(g);
    if (!ok) iconset_free(s);
    return ok;
}

/* The built-in icon, kept as a copy of app.ico (RCDATA 2) so Reset still works
 * after the exe's own icon has been replaced. */
static BOOL iconset_default(IconSet *s) {
    HRSRC r = FindResourceW(NULL, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    HGLOBAL h = r ? LoadResource(NULL, r) : NULL;
    const BYTE *b = h ? LockResource(h) : NULL;
    return b && iconset_from_ico(b, SizeofResource(NULL, r), s);
}

static BOOL iconset_save(const IconSet *s, const wchar_t *path) {
    DWORD total = 6 + 16 * (DWORD)s->n;
    for (int i = 0; i < s->n; i++) total += s->img[i].size;
    BYTE *b = calloc(1, total);
    wr16(b + 2, 1); wr16(b + 4, (WORD)s->n);
    DWORD off = 6 + 16 * (DWORD)s->n;
    for (int i = 0; i < s->n; i++) {
        BYTE *e = b + 6 + 16 * i;
        e[0] = (BYTE)(s->img[i].w >= 256 ? 0 : s->img[i].w);
        e[1] = (BYTE)(s->img[i].h >= 256 ? 0 : s->img[i].h);
        wr16(e + 4, 1); wr16(e + 6, (WORD)s->img[i].bpp);
        wr32(e + 8, s->img[i].size); wr32(e + 12, off);
        memcpy(b + off, s->img[i].data, s->img[i].size);
        off += s->img[i].size;
    }
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD wr = 0;
    BOOL ok = h != INVALID_HANDLE_VALUE && WriteFile(h, b, total, &wr, NULL) && wr == total;
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    free(b);
    return ok;
}

static HICON icon_for_size(const IconSet *s, int want) {
    int best = -1;
    for (int i = 0; i < s->n; i++) {   /* smallest image at least `want` wide, else the largest */
        if (best < 0) { best = i; continue; }
        int w = s->img[i].w, bw = s->img[best].w;
        if ((w >= want && (bw < want || w < bw)) || (bw < want && w > bw)) best = i;
    }
    if (best < 0) return NULL;
    return CreateIconFromResourceEx(s->img[best].data, s->img[best].size, TRUE, 0x00030000,
                                    want, want, LR_DEFAULTCOLOR);
}

static BOOL set_window_icon(const IconSet *s) {
    HICON big = icon_for_size(s, GetSystemMetrics(SM_CXICON));
    HICON small = icon_for_size(s, GetSystemMetrics(SM_CXSMICON));
    if (!big || !small) {
        if (big) DestroyIcon(big);
        if (small) DestroyIcon(small);
        return FALSE;
    }
    SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, (LPARAM)big);
    SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)small);
    if (g_icBig) DestroyIcon(g_icBig);
    if (g_icSmall) DestroyIcon(g_icSmall);
    g_icBig = big; g_icSmall = small;
    return TRUE;
}

/* %APPDATA%\NoMoreBots\icon.ico */
static BOOL icon_store_path(wchar_t *out, size_t n) {
    wchar_t base[MAX_PATH];
    if (SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, base) != S_OK) return FALSE;
    _snwprintf(out, n, L"%s\\NoMoreBots", base);
    out[n - 1] = 0;
    CreateDirectoryW(out, NULL);
    wcsncat(out, L"\\icon.ico", n - wcslen(out) - 1);
    return TRUE;
}

static void load_saved_icon(void) {
    wchar_t path[MAX_PATH]; DWORD len;
    if (!icon_store_path(path, MAX_PATH) || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return;
    char *b = read_file(path, &len);
    IconSet s = {0};
    if (iconset_from_ico((const BYTE *)b, len, &s)) set_window_icon(&s);
    iconset_free(&s);
    free(b);
}

static BOOL CALLBACK del_lang(HMODULE m, LPCWSTR type, LPCWSTR name, WORD lang, LONG_PTR upd) {
    (void)m;
    UpdateResourceW((HANDLE)upd, type, name, lang, NULL, 0);
    return TRUE;
}
static BOOL CALLBACK del_name(HMODULE m, LPCWSTR type, LPWSTR name, LONG_PTR upd) {
    EnumResourceLanguagesW(m, type, name, del_lang, upd);
    return TRUE;
}

static void self_path(wchar_t *self, wchar_t *ext_new, wchar_t *ext_old) {
    GetModuleFileNameW(NULL, self, MAX_PATH);
    if (ext_new) _snwprintf(ext_new, MAX_PATH + 8, L"%s.new", self);
    if (ext_old) _snwprintf(ext_old, MAX_PATH + 8, L"%s.old", self);
}

/* Left over from an icon change while the app was running. */
static void cleanup_old_exe(void) {
    wchar_t self[MAX_PATH], old[MAX_PATH + 8];
    self_path(self, NULL, old);
    DeleteFileW(old);
}

/* Writes the icon into NoMoreBots.exe: patch a copy, then swap it in.
 * A running exe can be renamed but not rewritten, hence the copy. */
static BOOL set_exe_icon(const IconSet *s) {
    wchar_t self[MAX_PATH], tmp[MAX_PATH + 8], old[MAX_PATH + 8];
    self_path(self, tmp, old);
    DeleteFileW(tmp);
    if (!CopyFileW(self, tmp, FALSE)) return FALSE;

    HANDLE upd = BeginUpdateResourceW(tmp, FALSE);
    if (!upd) { DeleteFileW(tmp); return FALSE; }
    HMODULE m = LoadLibraryExW(tmp, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (m) {
        EnumResourceNamesW(m, RT_GROUP_ICON, del_name, (LONG_PTR)upd);
        EnumResourceNamesW(m, RT_ICON, del_name, (LONG_PTR)upd);
        FreeLibrary(m);
    }
    DWORD glen = 6 + 14 * (DWORD)s->n;
    BYTE *grp = calloc(1, glen);
    wr16(grp + 2, 1); wr16(grp + 4, (WORD)s->n);
    BOOL ok = TRUE;
    for (int i = 0; i < s->n; i++) {
        BYTE *e = grp + 6 + 14 * i;
        e[0] = (BYTE)(s->img[i].w >= 256 ? 0 : s->img[i].w);
        e[1] = (BYTE)(s->img[i].h >= 256 ? 0 : s->img[i].h);
        wr16(e + 4, 1); wr16(e + 6, (WORD)s->img[i].bpp);
        wr32(e + 8, s->img[i].size); wr16(e + 12, (WORD)(i + 1));
        ok = ok && UpdateResourceW(upd, RT_ICON, MAKEINTRESOURCEW(i + 1), RES_LANG,
                                   s->img[i].data, s->img[i].size);
    }
    ok = ok && UpdateResourceW(upd, RT_GROUP_ICON, MAKEINTRESOURCEW(1), RES_LANG, grp, glen);
    free(grp);
    if (!EndUpdateResourceW(upd, !ok) || !ok) { DeleteFileW(tmp); return FALSE; }

    DeleteFileW(old);
    if (!MoveFileExW(self, old, MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(tmp); return FALSE; }
    if (!MoveFileExW(tmp, self, 0)) { MoveFileExW(old, self, 0); DeleteFileW(tmp); return FALSE; }
    MoveFileExW(old, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, self, NULL);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    return TRUE;
}

static void do_choose_icon(void) {
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW of = {0};
    of.lStructSize = sizeof of;
    of.hwndOwner = g_hwnd;
    of.lpstrFilter = L"Pictures (*.ico, *.png, *.jpg, *.bmp, *.gif)\0*.ico;*.png;*.jpg;*.jpeg;*.bmp;*.gif\0"
                     L"All files\0*.*\0";
    of.lpstrFile = file;
    of.nMaxFile = MAX_PATH;
    of.lpstrTitle = L"Choose your icon for No More Bots";
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&of)) return;

    IconSet s = {0};
    BOOL ok = FALSE;
    size_t fl = wcslen(file);
    if (fl > 4 && _wcsicmp(file + fl - 4, L".ico") == 0) {
        DWORD len; char *b = read_file(file, &len);
        ok = iconset_from_ico((const BYTE *)b, len, &s);
        free(b);
    }
    if (!ok) ok = iconset_from_picture(file, &s);
    if (!ok) {
        MessageBoxW(g_hwnd, L"That file could not be read as a picture.\n\nTry a .png, .jpg or .ico file.",
                    APP_NAME, MB_ICONWARNING);
        return;
    }
    if (!set_window_icon(&s)) {
        MessageBoxW(g_hwnd, L"Windows could not use that picture as an icon. Try another file.",
                    APP_NAME, MB_ICONWARNING);
        iconset_free(&s);
        return;
    }
    wchar_t store[MAX_PATH];
    if (!icon_store_path(store, MAX_PATH) || !iconset_save(&s, store))
        MessageBoxW(g_hwnd, L"Could not save your icon.", APP_NAME, MB_ICONWARNING);
    else if (set_exe_icon(&s))
        MessageBoxW(g_hwnd, L"Your icon is set for the window, the taskbar and NoMoreBots.exe.",
                    APP_NAME, MB_ICONINFORMATION);
    else
        MessageBoxW(g_hwnd, L"Your icon is set for the window and taskbar.\n\nThe .exe file icon could "
                    L"not be changed in this folder. Move NoMoreBots.exe to a normal folder (like "
                    L"Documents) and try again.", APP_NAME, MB_ICONINFORMATION);
    iconset_free(&s);
}

static void do_reset_icon(void) {
    wchar_t store[MAX_PATH];
    if (icon_store_path(store, MAX_PATH)) DeleteFileW(store);
    IconSet s = {0};
    if (!iconset_default(&s)) return;
    set_window_icon(&s);
    if (set_exe_icon(&s))
        MessageBoxW(g_hwnd, L"No More Bots is back to its default icon.", APP_NAME, MB_ICONINFORMATION);
    else
        MessageBoxW(g_hwnd, L"The window is back to the default icon, but the .exe file icon could not "
                    L"be changed in this folder.", APP_NAME, MB_ICONINFORMATION);
    iconset_free(&s);
}

static void icon_menu(void) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"Choose my own icon...  (.png, .jpg, .ico)");
    AppendMenuW(m, MF_STRING, 2, L"Reset to default icon");
    RECT rc = rc_icon();
    POINT pt = {rc.left, rc.bottom + S(4)};
    ClientToScreen(g_hwnd, &pt);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, g_hwnd, NULL);
    DestroyMenu(m);
    g_hover = -1;
    if (cmd == 1) do_choose_icon();
    else if (cmd == 2) do_reset_icon();
}

/* ------------------------------------------------------------- window -- */
static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCCALCSIZE:
        if (wp) return 0;
        break;
    case WM_NCHITTEST: {
        POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(h, &pt);
        if (pt.y < S(48) && hit_test(pt.x, pt.y) == H_NONE) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_DPICHANGED: {
        g_dpi = HIWORD(wp); make_fonts();
        RECT *r = (RECT *)lp;
        SetWindowPos(h, NULL, r->left, r->top, S(WIN_W), S(WIN_H), SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        paint(mem, rc.right, rc.bottom);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        int ht = hit_test(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (ht != g_hover) {
            g_hover = ht;
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t);
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE: g_hover = -1; InvalidateRect(h, NULL, FALSE); return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && g_hover != H_NONE) { SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE; }
        break;
    case WM_LBUTTONDOWN: g_pressed = hit_test(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); SetCapture(h); return 0;
    case WM_LBUTTONUP: {
        ReleaseCapture();
        int ht = hit_test(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (ht != g_pressed) return 0;
        if (ht >= 0 && ht < NREG) g_sel[ht] = !g_sel[ht];
        else if (ht == H_MIN) ShowWindow(h, SW_MINIMIZE);
        else if (ht == H_CLOSE) DestroyWindow(h);
        else if (ht == H_REPING) start_pings();
        else if (ht == H_BEST) select_low_ping();
        else if (ht == H_LAG) g_lagSel = !g_lagSel;
        else if (ht == H_REVERT) do_revert();
        else if (ht == H_APPLY) do_apply();
        else if (ht == H_ICON) icon_menu();
        else if (ht == H_KOFI) ShellExecuteW(NULL, L"open", KOFI_URL, NULL, NULL, SW_SHOWNORMAL);
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) DestroyWindow(h);
        return 0;
    case WM_TIMER:
        if (--g_countdown <= 0) { KillTimer(h, 1); DestroyWindow(h); }
        else InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_PINGDONE: if (!g_done) InvalidateRect(h, NULL, FALSE); return 0;
    case WM_DESTROY:
        if (g_icBig) DestroyIcon(g_icBig);
        if (g_icSmall) DestroyIcon(g_icSmall);
        PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
    (void)prev; (void)cmd;
    /* one copy at a time */
    HANDLE mx = CreateMutexW(NULL, TRUE, L"NoMoreBots.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(L"NoMoreBotsWnd", NULL);
        if (other) { ShowWindow(other, SW_RESTORE); SetForegroundWindow(other); }
        return 0;
    }

    cleanup_old_exe();
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);  /* for the file picker */

    WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa);
    load_state();
    g_lagOn = g_lagSel = lagfix_active();

    HDC sdc = GetDC(NULL); g_dpi = GetDeviceCaps(sdc, LOGPIXELSX); ReleaseDC(NULL, sdc);
    make_fonts();

    WNDCLASSEXW wc = {sizeof wc};
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = wc.hIcon;
    wc.lpszClassName = L"NoMoreBotsWnd";
    RegisterClassExW(&wc);

    int w = S(WIN_W), hgt = S(WIN_H);
    int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2, y = (GetSystemMetrics(SM_CYSCREEN) - hgt) / 2;
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, APP_NAME, WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU,
                             x, y, w, hgt, NULL, NULL, inst, NULL);
    /* rounded corners on Windows 11 (DWMWA_WINDOW_CORNER_PREFERENCE = 33, ROUND = 2) */
    {
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        if (dwm) {
            typedef HRESULT (WINAPI *SetAttr)(HWND, DWORD, LPCVOID, DWORD);
            SetAttr f = (SetAttr)(void *)GetProcAddress(dwm, "DwmSetWindowAttribute");
            if (f) {
                int pref = 2; f(g_hwnd, 33, &pref, sizeof pref);
                BOOL dark = TRUE; f(g_hwnd, 20, &dark, sizeof dark);
            }
        }
    }
    {
        int dpi = 96;
        HMODULE u = GetModuleHandleW(L"user32.dll");
        typedef UINT (WINAPI *GetDpi)(HWND);
        GetDpi gd = (GetDpi)(void *)GetProcAddress(u, "GetDpiForWindow");
        if (gd) dpi = (int)gd(g_hwnd);
        if (dpi != g_dpi && dpi > 0) {
            g_dpi = dpi; make_fonts();
            SetWindowPos(g_hwnd, NULL, 0, 0, S(WIN_W), S(WIN_H), SWP_NOMOVE | SWP_NOZORDER);
        }
    }
    load_saved_icon();
    ShowWindow(g_hwnd, show);
    UpdateWindow(g_hwnd);
    start_pings();

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }

    /* Hard exit: kills any ping threads still waiting so nothing lingers. */
    ReleaseMutex(mx);
    ExitProcess(0);
}

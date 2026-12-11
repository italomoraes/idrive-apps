// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Robert Nisipeanu
/* libwocpatch.so: applies waze-on-cluster's carplay or aapd edits to the
 * running process's memory, before the program's own code runs. The file on
 * disk is never written (PATCH.md "In memory").
 *
 * carplay.service and aapd.service load it with LD_PRELOAD only when their
 * boot step armed this start: it wrote /run/woc-preload/<name>.env, which
 * the tool's drop-in names with EnvironmentFile=-, so without that file the
 * service starts as it ships. The env names the plan (WOC_PATCH_PLAN) and
 * the result file (WOC_PATCH_RESULT).
 *
 * The plan is made by the patcher's `plan` (carplay_patch.js,
 * aapd_patch.js), as root, from the binary on disk with the patcher's own
 * locator and checks: the build-id, and one line per edit region with its
 * address, the bytes the build ships there and the bytes to write. This
 * library finds nothing by itself. It applies every edit or none:
 *
 *   - the main program's GNU build-id must be the plan's: any other program
 *     (one the service starts, inheriting LD_PRELOAD) is left alone and
 *     writes no result;
 *   - the plan must be whole (a known version, every line well formed, its
 *     closing line with the edit count) and hold only kinds this library
 *     knows;
 *   - every region must lie in one PT_LOAD of the main program, inside its
 *     file-backed part and outside PT_GNU_RELRO, and read exactly its stock
 *     bytes.
 *
 * A plan may also name files the program reads in place of others
 * (`redirect <from> <to>`: aapd reads the copy of aapd.conf with the
 * cluster geometry in place of /etc/aapd.conf). Once every edit is applied,
 * and only then, each open of `from` for reading, by its exact path, opens
 * `to`: open, open64, openat, openat64, their _FORTIFY_SOURCE forms, fopen,
 * fopen64, freopen and freopen64, which the library exports for that,
 * while `to` exists (an open of `from` goes through as it is otherwise).
 * Every other call, and every call in a process the plan was not applied
 * to, goes to the C library unchanged. The C library's own functions are
 * looked up (dlsym) as the library starts, before the program's code runs;
 * a call another library's constructor makes before that looks its
 * function up then. One the C library lacks ends the process (abort).
 *
 * A plan that cannot be read or parsed names no program: it is reported on
 * stderr only, and the result file is left as it is.
 * Then each page is made writable, the bytes written, the page given its
 * segment's protection back, and every region read back. A code page stays
 * executable while it is written (read, write and execute for that
 * moment): libraries' constructors start threads before this one runs
 * (libdlt's dlt_receiver and dlt_segmented in carplay), and a page they
 * might run must never lose execute. None of them runs the program's own
 * code yet: its constructors and main have not run, and the edits are in
 * that code and its read-only data. A failure before
 * any write changes nothing; one after (an mprotect refused) makes every
 * page writable again, writes the stock bytes back and restores the
 * protections. Only a page that cannot get its protection back ends the
 * process (abort), which boot recovery counts as a crash of an armed
 * start. The result, applied or not and why, goes to WOC_PATCH_RESULT (a
 * file the boot step created for the service's user; never created here) and
 * to stderr, the journal.
 *
 * The view areas test (a test of this fork's, off unless patchd turned it
 * on this boot; PATCH.md "The view areas test"): once every edit is
 * applied, and only then, a file next to the result file, its name with
 * .viewareas for .result, may ask carplay for more than one view area on
 * the cluster (below, "the view areas test"). For it the library exports
 * CinemoCreateCarPlay too, which, without that file or in a process the
 * plan was not applied to, goes to the program's own unchanged.
 *
 * Built with the unit's toolchain (gcc 7.5, glibc 2.27). Exports the open
 * functions above and CinemoCreateCarPlay, and nothing else.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define PLAN_MAX (32 * 1024)
#define EDITS_MAX 32
#define BYTES_MAX 128
#define NAME_MAX_ 32
#define ID_MAX 64
#define PAGES_MAX (EDITS_MAX * 2)
#define REDIRECTS_MAX 4
#define PATH_MAX_ 128
#define VA_EXTRA_MAX 3
#define UUID_MAX_ 48

struct redirect {
    char from[PATH_MAX_];
    char to[PATH_MAX_];
};

struct edit {
    char name[NAME_MAX_];
    uintptr_t vaddr;
    size_t len;
    unsigned char stock[BYTES_MAX];
    unsigned char patched[BYTES_MAX];
    unsigned char *at;
    int prot;               /* the segment's protection */
};

struct plan {
    unsigned char build_id[ID_MAX];
    size_t build_id_len;
    struct edit edits[EDITS_MAX];
    int n;
    struct redirect redirects[REDIRECTS_MAX];
    int nr;
};

/* The redirects in force: set once, by the constructor, after every edit
 * is applied; read by the open functions of every thread. */
static struct redirect active[REDIRECTS_MAX];
static int nactive;

struct image {
    uintptr_t base;
    const ElfW(Phdr) *phdr;
    int phnum;
    int found;
};

struct page { uintptr_t at; int prot; };

/* One-time constructor workspace, mapped anonymously and unmapped on return
 * so none of it stays resident in the target process's .bss. */
struct scratch {
    char text[PLAN_MAX];
    struct plan plan;
    char why[256];
    struct page pages[PAGES_MAX];
    char status_buf[4096];
    char out[2048];
    char line[512];
};

static void __attribute__((format(printf, 2, 3))) because(struct scratch *s, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s->why, sizeof s->why, fmt, ap);
    va_end(ap);
}

static size_t __attribute__((format(printf, 4, 5))) appendf(char *buf, size_t cap, size_t len, const char *fmt, ...) {
    if (len >= cap - 1) return cap - 1;
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf + len, cap - len, fmt, ap);
    va_end(ap);
    if (r < 0) return len;
    if ((size_t)r >= cap - len) return cap - 1;
    return len + (size_t)r;
}

/* The main program is the first object dl_iterate_phdr reports. */
static int first_object(struct dl_phdr_info *info, size_t size, void *data) {
    struct image *img = data;
    (void)size;
    img->base = info->dlpi_addr;
    img->phdr = info->dlpi_phdr;
    img->phnum = info->dlpi_phnum;
    img->found = 1;
    return 1;
}

/* The main program's GNU build-id, from its PT_NOTE segments in memory. */
static int build_id(const struct image *img, const unsigned char **id, size_t *len) {
    for (int i = 0; i < img->phnum; i++) {
        const ElfW(Phdr) *p = &img->phdr[i];
        if (p->p_type != PT_NOTE) continue;
        const unsigned char *at = (const unsigned char *)(img->base + p->p_vaddr), *end = at + p->p_memsz;
        while (at + sizeof(ElfW(Nhdr)) <= end) {
            const ElfW(Nhdr) *nh = (const ElfW(Nhdr) *)at;
            size_t name = (nh->n_namesz + 3) & ~(size_t)3, desc = (nh->n_descsz + 3) & ~(size_t)3;
            const unsigned char *n = at + sizeof *nh, *d = n + name;
            if (d + desc > end) break;
            if (nh->n_type == NT_GNU_BUILD_ID && nh->n_namesz == 4 && memcmp(n, "GNU", 4) == 0) {
                *id = d;
                *len = nh->n_descsz;
                return 0;
            }
            at = d + desc;
        }
    }
    return -1;
}

static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* Lowercase hex of exactly 2*max bytes or fewer; returns the byte count, -1 when malformed. */
static long unhex(const char *s, size_t slen, unsigned char *out, size_t max) {
    if (slen == 0 || slen % 2 || slen / 2 > max) return -1;
    for (size_t i = 0; i < slen; i += 2) {
        int hi = hexval((unsigned char)s[i]), lo = hexval((unsigned char)s[i + 1]);
        if (hi < 0 || lo < 0) return -1;
        out[i / 2] = (unsigned char)(hi << 4 | lo);
    }
    return (long)(slen / 2);
}

/* The next space-separated field of a line, or NULL. */
static const char *field(const char **at, const char *end, size_t *len) {
    const char *s = *at;
    while (s < end && *s == ' ') s++;
    if (s >= end) return NULL;
    const char *e = s;
    while (e < end && *e != ' ') e++;
    *len = (size_t)(e - s);
    *at = e;
    return s;
}

static int is(const char *s, size_t len, const char *word) { return len == strlen(word) && memcmp(s, word, len) == 0; }

/* The plan (the patcher's plan, "wocplan 1"):
 *   wocplan 1
 *   build-id <hex>
 *   edit <name> <vaddr hex> <stock hex> <patched hex>     (one per region)
 *   redirect <from> <to>                                  (any number up to
 *                                                          REDIRECTS_MAX;
 *                                                          absolute paths)
 *   end <edit count>
 * Any other line, kind or version refuses the plan. */
static int parse_plan(struct scratch *s, const char *text, size_t size) {
    struct plan *pl = &s->plan;
    const char *at = text, *end = text + size;
    int lines = 0, ended = 0;
    memset(pl, 0, sizeof *pl);
    while (at < end) {
        const char *nl = memchr(at, '\n', (size_t)(end - at));
        if (!nl) { because(s, "plan: last line not ended"); return -1; }
        const char *p = at;
        size_t l1 = 0, l2 = 0, l3 = 0, l4 = 0, l5 = 0;
        const char *k = field(&p, nl, &l1);
        at = nl + 1;
        if (ended) { because(s, "plan: lines after its end"); return -1; }
        if (!k) { because(s, "plan: empty line"); return -1; }
        if (lines++ == 0) {
            const char *v = field(&p, nl, &l2);
            if (!is(k, l1, "wocplan") || !v || !is(v, l2, "1") || field(&p, nl, &l3)) { because(s, "plan: not a version 1 plan"); return -1; }
        } else if (is(k, l1, "build-id")) {
            const char *v = field(&p, nl, &l2);
            long n = v ? unhex(v, l2, pl->build_id, ID_MAX) : -1;
            if (n <= 0 || field(&p, nl, &l3)) { because(s, "plan: bad build-id"); return -1; }
            pl->build_id_len = (size_t)n;
        } else if (is(k, l1, "edit")) {
            if (pl->n >= EDITS_MAX) { because(s, "plan: more than %d edits", EDITS_MAX); return -1; }
            struct edit *e = &pl->edits[pl->n];
            const char *nm = field(&p, nl, &l2), *va = field(&p, nl, &l3), *st = field(&p, nl, &l4), *pa = field(&p, nl, &l5);
            size_t l6 = 0;
            if (!nm || !va || !st || !pa || field(&p, nl, &l6) || l2 >= NAME_MAX_) { because(s, "plan: bad edit line %d", lines); return -1; }
            memcpy(e->name, nm, l2);
            uintptr_t v = 0;
            for (size_t i = 0; i < l3; i++) {
                int h = hexval((unsigned char)va[i]);
                if (h < 0 || i >= 2 * sizeof v) { because(s, "plan: bad address on line %d", lines); return -1; }
                v = v << 4 | (uintptr_t)h;
            }
            long ns = unhex(st, l4, e->stock, BYTES_MAX), np = unhex(pa, l5, e->patched, BYTES_MAX);
            if (ns <= 0 || ns != np) { because(s, "plan: bad bytes on line %d", lines); return -1; }
            e->vaddr = v;
            e->len = (size_t)ns;
            pl->n++;
        } else if (is(k, l1, "redirect")) {
            if (pl->nr >= REDIRECTS_MAX) { because(s, "plan: more than %d redirects", REDIRECTS_MAX); return -1; }
            struct redirect *r = &pl->redirects[pl->nr];
            const char *from = field(&p, nl, &l2), *to = field(&p, nl, &l3);
            if (!from || !to || field(&p, nl, &l4) || l2 >= PATH_MAX_ || l3 >= PATH_MAX_ || from[0] != '/' || to[0] != '/' ||
                memchr(from, 0, l2) || memchr(to, 0, l3)) {
                because(s, "plan: bad redirect line %d", lines);
                return -1;
            }
            memcpy(r->from, from, l2);
            memcpy(r->to, to, l3);
            pl->nr++;
        } else if (is(k, l1, "end")) {
            const char *v = field(&p, nl, &l2);
            char num[16];
            if (!v || l2 >= sizeof num || field(&p, nl, &l3)) { because(s, "plan: bad end line"); return -1; }
            memcpy(num, v, l2);
            num[l2] = 0;
            if (strtol(num, NULL, 10) != pl->n) { because(s, "plan: %d edits, its end says %s", pl->n, num); return -1; }
            ended = 1;
        } else {
            because(s, "plan: unknown line kind on line %d", lines);
            return -1;
        }
    }
    if (!ended) { because(s, "plan: no end line (cut short)"); return -1; }
    if (!pl->build_id_len) { because(s, "plan: no build-id"); return -1; }
    if (!pl->n) { because(s, "plan: no edits"); return -1; }
    return 0;
}

static int read_file(const char *path, char *buf, size_t max, size_t *size) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t got = 0;
    for (;;) {
        ssize_t r = read(fd, buf + got, max - got);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { close(fd); return -1; }
        if (r == 0) break;
        got += (size_t)r;
        if (got == max) { close(fd); errno = EFBIG; return -1; }
    }
    close(fd);
    *size = got;
    return 0;
}

static int threads(struct scratch *s) {
    size_t n;
    if (read_file("/proc/self/status", s->status_buf, sizeof s->status_buf - 1, &n) < 0) return -1;
    s->status_buf[n] = 0;
    char *t = strstr(s->status_buf, "\nThreads:");
    return t ? atoi(t + 9) : -1;
}

/* The other threads' names (/proc/self/task/<tid>/comm), for the log. */
static void thread_names(char *out, size_t max) {
    out[0] = 0;
    DIR *d = opendir("/proc/self/task");
    if (!d) return;
    struct dirent *e;
    size_t len = 0;
    while ((e = readdir(d)) && len + 24 < max) {
        if (e->d_name[0] == '.' || atol(e->d_name) == (long)getpid()) continue;
        char path[300], comm[32];
        size_t got = 0;
        snprintf(path, sizeof path, "/proc/self/task/%s/comm", e->d_name);
        if (read_file(path, comm, sizeof comm - 1, &got) < 0) continue;
        while (got && (comm[got - 1] == '\n')) got--;
        comm[got] = 0;
        for (char *c = comm; *c; c++)
            if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-')) *c = '_';
        len = appendf(out, max, len, "%s%s", len ? "," : "", comm);
    }
    closedir(d);
}

/* Every region inside one file-backed PT_LOAD part, no two overlapping. */
static int place(struct scratch *s, const struct image *img) {
    struct plan *pl = &s->plan;
    for (int i = 0; i < pl->n; i++) {
        struct edit *e = &pl->edits[i];
        if (e->len > UINTPTR_MAX - e->vaddr) { because(s, "%s: address overflow", e->name); return -1; }
        const uintptr_t e_end = e->vaddr + e->len;
        const ElfW(Phdr) *seg = NULL;
        for (int j = 0; j < img->phnum; j++) {
            const ElfW(Phdr) *p = &img->phdr[j];
            if (p->p_type == PT_LOAD && e->vaddr >= p->p_vaddr && e->vaddr - p->p_vaddr <= p->p_filesz &&
                e->len <= p->p_filesz - (e->vaddr - p->p_vaddr)) { seg = p; break; }
        }
        if (!seg) { because(s, "%s: 0x%lx is not in a loaded part of the program", e->name, (unsigned long)e->vaddr); return -1; }
        for (int j = 0; j < img->phnum; j++) {
            const ElfW(Phdr) *p = &img->phdr[j];
            if (p->p_type == PT_GNU_RELRO) {
                const uintptr_t p_end = p->p_memsz <= UINTPTR_MAX - p->p_vaddr ? p->p_vaddr + p->p_memsz : UINTPTR_MAX;
                if (e->vaddr < p_end && p->p_vaddr < e_end) {
                    because(s, "%s: 0x%lx is in the relocated read-only data", e->name, (unsigned long)e->vaddr);
                    return -1;
                }
            }
        }
        e->at = (unsigned char *)(img->base + e->vaddr);
        e->prot = (seg->p_flags & PF_R ? PROT_READ : 0) | (seg->p_flags & PF_W ? PROT_WRITE : 0) | (seg->p_flags & PF_X ? PROT_EXEC : 0);
        for (int k = 0; k < i; k++) {
            const struct edit *o = &pl->edits[k];
            if (e->vaddr < o->vaddr + o->len && o->vaddr < e_end) { because(s, "%s overlaps %s", e->name, o->name); return -1; }
        }
    }
    return 0;
}

static int pages_of(const struct plan *pl, struct page *pages, long psz) {
    int n = 0;
    for (int i = 0; i < pl->n; i++) {
        const struct edit *e = &pl->edits[i];
        uintptr_t first = (uintptr_t)e->at & ~(uintptr_t)(psz - 1), last = ((uintptr_t)e->at + e->len - 1) & ~(uintptr_t)(psz - 1);
        for (uintptr_t pg = first; pg <= last; pg += (uintptr_t)psz) {
            int seen = 0;
            for (int k = 0; k < n; k++) if (pages[k].at == pg) { seen = 1; if (pages[k].prot != e->prot) return -1; }
            if (seen) continue;
            if (n >= PAGES_MAX) return -1;
            pages[n].at = pg;
            pages[n].prot = e->prot;
            n++;
        }
    }
    return n;
}

static void put_stock(const struct plan *pl, int upto) {
    for (int i = 0; i < upto; i++) memcpy(pl->edits[i].at, pl->edits[i].stock, pl->edits[i].len);
}

/* All or nothing. 0 when applied. */
static int apply(struct scratch *s) {
    struct plan *pl = &s->plan;
    struct page *pages = s->pages;
    long psz = sysconf(_SC_PAGESIZE);
    if (psz <= 0) { because(s, "no page size"); return -1; }
    for (int i = 0; i < pl->n; i++) {
        const struct edit *e = &pl->edits[i];
        if (memcmp(e->at, e->stock, e->len) != 0) {
            because(s, "%s at 0x%lx does not read as the plan's stock bytes%s", e->name, (unsigned long)e->vaddr,
                    memcmp(e->at, e->patched, e->len) == 0 ? " (it reads patched: a patched file on disk?)" : "");
            return -1;
        }
    }
    int n = pages_of(pl, pages, psz);
    if (n < 0) { because(s, "edit pages: too many, or one in two segments"); return -1; }
    int opened = 0;
    for (; opened < n; opened++) {
        if (mprotect((void *)pages[opened].at, (size_t)psz, PROT_READ | PROT_WRITE | (pages[opened].prot & PROT_EXEC)) != 0) break;
    }
    if (opened < n) {
        int err = errno;
        for (int k = 0; k < opened; k++)
            if (mprotect((void *)pages[k].at, (size_t)psz, pages[k].prot) != 0) {
                static const char msg[] = "wocpatch: a page could not get its protection back; aborting\n";
                (void)!write(2, msg, sizeof msg - 1);
                abort();
            }
        because(s, "mprotect writable: %s", strerror(err));
        return -1;
    }
    for (int i = 0; i < pl->n; i++) memcpy(pl->edits[i].at, pl->edits[i].patched, pl->edits[i].len);
    const char *bad = NULL;
    for (int i = 0; i < pl->n; i++) if (memcmp(pl->edits[i].at, pl->edits[i].patched, pl->edits[i].len) != 0) { bad = "the written bytes did not read back"; break; }
    if (bad) put_stock(pl, pl->n);
    int failed = 0;
    for (int k = 0; k < n; k++) if (mprotect((void *)pages[k].at, (size_t)psz, pages[k].prot) != 0) failed++;
    if (failed) {
        /* A page kept its writable protection: every page writable again
         * (each was, a moment ago), the stock bytes back, then each page its
         * segment's protection. The program cannot run with a page that does
         * not get it back. */
        static const char msg[] = "wocpatch: a page could not get its protection back; aborting\n";
        for (int k = 0; k < n; k++)
            if (mprotect((void *)pages[k].at, (size_t)psz, PROT_READ | PROT_WRITE | (pages[k].prot & PROT_EXEC)) != 0) {
                (void)!write(2, msg, sizeof msg - 1);
                abort();
            }
        put_stock(pl, pl->n);
        for (int k = 0; k < n; k++)
            if (mprotect((void *)pages[k].at, (size_t)psz, pages[k].prot) != 0) {
                (void)!write(2, msg, sizeof msg - 1);
                abort();
            }
        bad = "mprotect: a page did not take its protection back; the stock bytes are back";
    }
    if (bad) { because(s, "%s", bad); return -1; }
    return 0;
}

static void report(struct scratch *s, int applied) {
    char names[160];
    thread_names(names, sizeof names);
    size_t len = 0;
    len = appendf(s->out, sizeof s->out, len, "{\"v\":1,\"pid\":%ld,\"applied\":%s,\"threads\":%d,\"others\":\"%s\",\"edits\":[",
                  (long)getpid(), applied ? "true" : "false", threads(s), names);
    for (int i = 0; applied && i < s->plan.n && len < sizeof s->out - 64; i++)
        len = appendf(s->out, sizeof s->out, len, "%s\"%s\"", i ? "," : "", s->plan.edits[i].name);
    len = appendf(s->out, sizeof s->out, len, "],\"why\":\"");
    for (const char *c = applied ? "" : s->why; *c && len + 5 < sizeof s->out; c++) {
        if (*c == '"' || *c == '\\') s->out[len++] = '\\';
        s->out[len++] = (unsigned char)*c < 0x20 ? ' ' : *c;
    }
    len = appendf(s->out, sizeof s->out, len, "\"}\n");
    const char *path = getenv("WOC_PATCH_RESULT");
    if (path) {
        int fd = open(path, O_WRONLY | O_TRUNC | O_CLOEXEC | O_NOFOLLOW);
        if (fd >= 0) { (void)!write(fd, s->out, len); close(fd); }
    }
    int l = applied ? snprintf(s->line, sizeof s->line, "wocpatch: applied %d edits in memory\n", s->plan.n)
                    : snprintf(s->line, sizeof s->line, "wocpatch: not applied, the program runs as it ships: %s\n", s->why);
    if (l > 0) (void)!write(2, s->line, (size_t)(l < (int)sizeof s->line ? l : (int)sizeof s->line - 1));
}

/* ---- the redirects ------------------------------------------------------ */

/* The file to open in place of `path` for a read: its redirect's target
 * while that exists, else `path` itself. */
static const char *redirected(const char *path, int reading) {
    int n = __atomic_load_n(&nactive, __ATOMIC_ACQUIRE);
    if (!reading || !path) return path;
    for (int i = 0; i < n; i++) {
        if (strcmp(path, active[i].from) != 0) continue;
        int saved = errno, there = access(active[i].to, F_OK) == 0;
        errno = saved;
        return there ? active[i].to : path;
    }
    return path;
}

static int reads(int flags) { return (flags & O_ACCMODE) == O_RDONLY && !(flags & (O_CREAT | O_TRUNC)); }
static int reads_mode(const char *mode) { return mode && mode[0] == 'r' && !strchr(mode, '+'); }
/* open's mode argument: given with O_CREAT or O_TMPFILE only. */
static int wants_mode(int flags) { return (flags & O_CREAT) || (flags & O_TMPFILE) == O_TMPFILE; }

/* The C library's function `name`, looked up once. */
static void *next(void **slot, const char *name) {
    void *f = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if (!f) {
        f = dlsym(RTLD_NEXT, name);
        if (!f) { static const char msg[] = "wocpatch: no next open function; aborting\n"; (void)!write(2, msg, sizeof msg - 1); abort(); }
        __atomic_store_n(slot, f, __ATOMIC_RELEASE);
    }
    return f;
}

/* Each function is defined under its own name with an asm label, which
 * keeps it clear of the C library's _FORTIFY_SOURCE inline of open. */
#define EXPORT __attribute__((visibility("default")))
#define OPEN_LIKE(fn, sym)                                                                     \
    static void *real_##fn;                                                                  \
    EXPORT int fn(const char *path, int flags, ...) __asm__(sym);                              \
    int fn(const char *path, int flags, ...) {                                                 \
        mode_t mode = 0;                                                                       \
        if (wants_mode(flags)) { va_list ap; va_start(ap, flags); mode = va_arg(ap, mode_t); va_end(ap); } \
        return ((int (*)(const char *, int, ...))next(&real_##fn, sym))(redirected(path, reads(flags)), flags, mode); \
    }
#define OPENAT_LIKE(fn, sym)                                                                   \
    static void *real_##fn;                                                                  \
    EXPORT int fn(int dir, const char *path, int flags, ...) __asm__(sym);                     \
    int fn(int dir, const char *path, int flags, ...) {                                        \
        mode_t mode = 0;                                                                       \
        if (wants_mode(flags)) { va_list ap; va_start(ap, flags); mode = va_arg(ap, mode_t); va_end(ap); } \
        return ((int (*)(int, const char *, int, ...))next(&real_##fn, sym))(dir, redirected(path, reads(flags)), flags, mode); \
    }
#define OPEN2_LIKE(fn, sym)                                                                    \
    static void *real_##fn;                                                                  \
    EXPORT int fn(const char *path, int flags) __asm__(sym);                                   \
    int fn(const char *path, int flags) {                                                      \
        return ((int (*)(const char *, int))next(&real_##fn, sym))(redirected(path, reads(flags)), flags); \
    }
#define OPENAT2_LIKE(fn, sym)                                                                  \
    static void *real_##fn;                                                                  \
    EXPORT int fn(int dir, const char *path, int flags) __asm__(sym);                          \
    int fn(int dir, const char *path, int flags) {                                             \
        return ((int (*)(int, const char *, int))next(&real_##fn, sym))(dir, redirected(path, reads(flags)), flags); \
    }
#define FOPEN_LIKE(fn, sym)                                                                    \
    static void *real_##fn;                                                                  \
    EXPORT FILE *fn(const char *path, const char *mode) __asm__(sym);                          \
    FILE *fn(const char *path, const char *mode) {                                             \
        return ((FILE *(*)(const char *, const char *))next(&real_##fn, sym))(redirected(path, reads_mode(mode)), mode); \
    }
#define FREOPEN_LIKE(fn, sym)                                                                  \
    static void *real_##fn;                                                                  \
    EXPORT FILE *fn(const char *path, const char *mode, FILE *f) __asm__(sym);                 \
    FILE *fn(const char *path, const char *mode, FILE *f) {                                    \
        return ((FILE *(*)(const char *, const char *, FILE *))next(&real_##fn, sym))(redirected(path, reads_mode(mode)), mode, f); \
    }

#define INTERPOSERS(X)                                                                         \
    X(OPEN_LIKE, woc_open, "open") X(OPEN_LIKE, woc_open64, "open64")                          \
    X(OPENAT_LIKE, woc_openat, "openat") X(OPENAT_LIKE, woc_openat64, "openat64")              \
    X(OPEN2_LIKE, woc_open_2, "__open_2") X(OPEN2_LIKE, woc_open64_2, "__open64_2")            \
    X(OPENAT2_LIKE, woc_openat_2, "__openat_2") X(OPENAT2_LIKE, woc_openat64_2, "__openat64_2") \
    X(FOPEN_LIKE, woc_fopen, "fopen") X(FOPEN_LIKE, woc_fopen64, "fopen64")                    \
    X(FREOPEN_LIKE, woc_freopen, "freopen") X(FREOPEN_LIKE, woc_freopen64, "freopen64")
#define DEFINE(kind, fn, sym) kind(fn, sym)
INTERPOSERS(DEFINE)

/* Every one of them looked up now, so no call after this one looks one up
 * (dlsym is not safe in a signal handler or a child of fork). */
#define RESOLVE(kind, fn, sym) next(&real_##fn, sym);
static void resolve_all(void) { INTERPOSERS(RESOLVE) }

/* ---- the view areas test ------------------------------------------------ */

/* A test of this fork's (PATCH.md "The view areas test"), off unless patchd
 * turned it on this boot. With the file <result>.viewareas there when
 * carplay starts, and every edit of its plan applied, holding one line
 *
 *   viewareas <uuid> <file> <WxH+X+Y> ...      (1 to VA_EXTRA_MAX safe areas)
 *
 * CarPlay advertises more than one view area on the display <uuid> (the
 * cluster), each with its own safe area, and switches between them while it
 * runs, as the file <file> asks (one line, the area's index; 0 is the area
 * CarPlay itself advertises, the plan's). A file that is not whole leaves
 * the test off, said on stderr; the plan is applied as ever. Only in
 * carplay: the program's CinemoCreateCarPlay (Cinemo's SDK) is taken here,
 * and the object it makes gets a copy of its table of methods with one of
 * them ours:
 *
 *   - SetInitialInfoResponse(info) (slot VT_SET_INFO): the info CarPlay hands
 *     Cinemo, which copies it before it returns. Its display <uuid> gets the
 *     view areas [its own, then one per safe area of the file], each the
 *     same frame as its own and the flags of its own; then Cinemo's own,
 *     and the display's areas put back as they were.
 *   - UpdateViewArea(uuid, duration ms, index, adjacent indexes, their
 *     count) (slot VT_UPDATE_VIEW_AREA) is Cinemo's own, called by a
 *     thread that reads <file> every 300 ms and asks for the area again
 *     each time the file is written after carplay started (a file left from
 *     an earlier start is not asked for), with every other area advertised
 *     as adjacent. The phone ended the session on an empty list. The slot
 *     (0x1c180 in NmeCarPlay r15) takes the list before its count and hands
 *     them to the updateViewArea message (0x93080) the other way round; the
 *     message reads that many indexes from that list (0x93158). With only
 *     the first four passed, whatever the registers held made carplay crash
 *     or hang; with the count before the list, the message got a list at
 *     address 2 and a stack address for a count, and carplay crashed.
 *
 * The layout of the info (CarPlay 22.28.3 with NmeCarPlay r15): displays at
 * +0x38 (count +0x40), 0x70 bytes each; in a display the uuid at +0x28, the
 * view areas at +0x40 (count +0x48), 32 bytes each: width, height, x, y,
 * the safe area (NULL: the view area itself), a byte. */
#define VT_FORCE_KEYFRAME (0x38 / 8)
#define VT_SHOW_UI (0x58 / 8)
#define VT_SET_INFO (0xb0 / 8)
#define VT_UPDATE_VIEW_AREA (0xf8 / 8)
#define VT_COPY 96                      /* slots copied; ICinemoCarPlay has fewer */
#define VA_URL_MAX 160

/* A safe area as CarPlay's info carries it to Cinemo (NmeCarPlay r15):
 * width, height, x, y, then a flag the library copies as it is. */
struct va_safe { uint32_t w, h, x, y, flag; };
struct va_area { uint32_t w, h, x, y; struct va_safe *safe; unsigned char flags; unsigned char pad[7]; };

static char va_uuid[UUID_MAX_];
static char va_ctl[PATH_MAX_];
static struct va_safe va_safes[VA_EXTRA_MAX];
static struct timespec va_seen0;        /* <file>'s stamp when carplay started */
static int va_on;                       /* the number of extra areas, set once */

static void *va_table[2 + VT_COPY];     /* offset-to-top, type info, slots */
static int (*va_real_set_info)(void *, void *);
static int (*va_real_update)(void *, const char *, uint32_t, uint32_t, const uint32_t *, uint32_t);
static int (*va_real_show_ui)(void *, const char *, const char *);
static int (*va_real_keyframe)(void *, const char *);
static void *va_obj;
static int va_thread_started;
static struct va_area va_areas[1 + VA_EXTRA_MAX];
static struct va_safe va_own_safes[VA_EXTRA_MAX];

static void __attribute__((format(printf, 1, 2))) say(const char *fmt, ...) {
    char b[320];
    va_list ap;
    va_start(ap, fmt);
    int l = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (l > 0) (void)!write(2, b, (size_t)(l < (int)sizeof b ? l : (int)sizeof b - 1));
}

/* The test's file: one line, `viewareas <uuid> <file> <WxH+X+Y> ...`;
 * anything else refuses it. The number of safe areas, or -1. */
static int va_parse(struct scratch *s, const char *text, size_t size) {
    const char *nl = memchr(text, '\n', size);
    if (!nl || nl + 1 != text + size) { because(s, "not one line"); return -1; }
    const char *p = text;
    size_t l1 = 0, l2 = 0, l3 = 0, l4 = 0;
    const char *k = field(&p, nl, &l1), *u = field(&p, nl, &l2), *f = field(&p, nl, &l3);
    if (!k || !is(k, l1, "viewareas") || !u || !f || l2 >= UUID_MAX_ || l3 >= PATH_MAX_ || f[0] != '/' ||
        memchr(u, 0, l2) || memchr(f, 0, l3)) {
        because(s, "not a viewareas line");
        return -1;
    }
    struct va_safe safes[VA_EXTRA_MAX];
    int n = 0;
    const char *a;
    while ((a = field(&p, nl, &l4))) {
        char area[32];
        unsigned w, h, x, y;
        char tail;
        if (n >= VA_EXTRA_MAX) { because(s, "more than %d safe areas", VA_EXTRA_MAX); return -1; }
        if (l4 >= sizeof area) { because(s, "bad safe area"); return -1; }
        memcpy(area, a, l4);
        area[l4] = 0;
        if (sscanf(area, "%ux%u+%u+%u%c", &w, &h, &x, &y, &tail) != 4 || !w || !h || w > 8192 || h > 8192 || x > 8192 || y > 8192) {
            because(s, "bad safe area %s", area);
            return -1;
        }
        safes[n++] = (struct va_safe){ w, h, x, y, 0 };
    }
    if (!n) { because(s, "no safe area"); return -1; }
    memcpy(va_uuid, u, l2);
    va_uuid[l2] = 0;
    memcpy(va_ctl, f, l3);
    va_ctl[l3] = 0;
    memcpy(va_safes, safes, (size_t)n * sizeof safes[0]);
    return n;
}

/* At the start, once every edit is applied: the test's file (the result
 * file's name with .viewareas for .result) read, and the test on when it
 * is whole. No file: off, and nothing said. The stamp <file> has now is
 * kept, so that what an earlier carplay was asked is not asked again. */
static void va_read(struct scratch *s) {
    static const char res_end[] = ".result", conf_end[] = ".viewareas";
    const char *res = getenv("WOC_PATCH_RESULT");
    size_t rl = res ? strlen(res) : 0;
    if (rl < sizeof res_end - 1 || strcmp(res + rl - (sizeof res_end - 1), res_end) != 0) return;
    size_t stem = rl - (sizeof res_end - 1);
    char conf[PATH_MAX_ + sizeof conf_end];
    if (stem + sizeof conf_end > sizeof conf) return;
    memcpy(conf, res, stem);
    memcpy(conf + stem, conf_end, sizeof conf_end);
    size_t size;
    if (read_file(conf, s->text, sizeof s->text, &size) < 0) {
        if (errno != ENOENT) say("wocpatch: view areas test off: %s: %s\n", conf, strerror(errno));
        return;
    }
    int n = va_parse(s, s->text, size);
    if (n < 0) { say("wocpatch: view areas test off: %s: %s\n", conf, s->why); return; }
    struct stat st;
    if (stat(va_ctl, &st) == 0) va_seen0 = st.st_mtim;
    __atomic_store_n(&va_on, n, __ATOMIC_RELEASE);
    say("wocpatch: view areas test on: %d more on %s, asked for by %s\n", n, va_uuid, va_ctl);
}

static int va_set_info(void *self, void *info) {
    unsigned char *in = info;
    unsigned char *disp = in ? *(unsigned char **)(in + 0x38) : NULL;
    size_t nd = in ? *(size_t *)(in + 0x40) : 0;
    for (size_t i = 0; disp && i < nd && i < 16; i++) {
        unsigned char *d = disp + i * 0x70;
        const char *u = *(const char **)(d + 0x28);
        if (!u || strcmp(u, va_uuid) != 0) continue;
        struct va_area **areas = (struct va_area **)(d + 0x40);
        size_t *count = (size_t *)(d + 0x48);
        if (!*areas || *count < 1) { say("wocpatch: view areas: display %s has none\n", u); break; }
        struct va_area own = (*areas)[0];
        if (own.safe) say("wocpatch: view areas: own %ux%u+%u+%u, safe %ux%u+%u+%u flag %u\n", own.w, own.h, own.x, own.y,
                          own.safe->w, own.safe->h, own.safe->x, own.safe->y, own.safe->flag);
        else say("wocpatch: view areas: own %ux%u+%u+%u, no safe area\n", own.w, own.h, own.x, own.y);
        va_areas[0] = own;
        for (int k = 0; k < va_on; k++) {
            va_own_safes[k] = va_safes[k];
            va_own_safes[k].flag = own.safe ? own.safe->flag : 0;
            va_areas[1 + k] = own;
            va_areas[1 + k].safe = &va_own_safes[k];
        }
        struct va_area *was = *areas;
        size_t was_n = *count;
        *areas = va_areas;
        *count = (size_t)(1 + va_on);
        int r = va_real_set_info(self, info);
        *areas = was;
        *count = was_n;
        say("wocpatch: view areas: %d advertised on %s, SetInitialInfoResponse %d\n", 1 + va_on, u, r);
        return r;
    }
    say("wocpatch: view areas: no display %s in the info\n", va_uuid);
    return va_real_set_info(self, info);
}

/* The address test: <file> may hold, after the area, a URL (maps:...),
 * which the thread sends the phone with ShowUI on <uuid>, then
 * ForceKeyframe, as CarPlay's requestStream does, once the area is asked
 * for. CarPlay's own ShowUI is not taken over: an earlier try did, and
 * CarPlay hung on a lock of Cinemo's at the first session. Each call to
 * Cinemo is logged before it is made, so a call that never returns shows
 * in the log. */
static void *va_loop(void *arg) {
    (void)arg;
    struct timespec seen = va_seen0;
    int pending = -1, logged = -2, url_logged = -2;
    char url[VA_URL_MAX] = "";
    for (;;) {
        usleep(300000);
        struct stat st;
        if (stat(va_ctl, &st) == 0 && (st.st_mtim.tv_sec != seen.tv_sec || st.st_mtim.tv_nsec != seen.tv_nsec)) {
            seen = st.st_mtim;
            char b[16 + VA_URL_MAX];
            size_t n = 0;
            if (read_file(va_ctl, b, sizeof b - 1, &n) == 0) {
                b[n] = 0;
                char *end;
                long v = strtol(b, &end, 10);
                char u[VA_URL_MAX] = "";
                int ok = end != b && v >= 0 && v <= va_on;
                if (ok) {
                    while (*end == ' ') end++;
                    size_t ul = strcspn(end, " \n");
                    if (ul >= sizeof u || (ul && strncmp(end, "maps:", 5) != 0) || end[ul + strspn(end + ul, " \n")]) ok = 0;
                    else { memcpy(u, end, ul); u[ul] = 0; }
                }
                if (ok) { pending = (int)v; memcpy(url, u, sizeof url); logged = -2; url_logged = -2; }
                else say("wocpatch: view areas: %s holds no area 0 to %d (and maps: URL)\n", va_ctl, va_on);
            }
        }
        void *obj = __atomic_load_n(&va_obj, __ATOMIC_ACQUIRE);
        if (pending < 0 || !obj) continue;
        if (pending < 100) {
            uint32_t adj[1 + VA_EXTRA_MAX];
            uint32_t na = 0;
            for (int k = 0; k <= va_on; k++) if (k != pending) adj[na++] = (uint32_t)k;
            if (logged == -2) say("wocpatch: view areas: calling UpdateViewArea(%s, 0, %d), adjacent %u of them\n", va_uuid, pending, na);
            int r = va_real_update(obj, va_uuid, 0, (uint32_t)pending, adj, na);
            if (r == 0 || r != logged) say("wocpatch: view areas: UpdateViewArea(%s, 0, %d) %d\n", va_uuid, pending, r);
            logged = r;
            if (r != 0) continue;       /* again in 300 ms: no session yet */
            if (!url[0]) { pending = -1; continue; }
            pending += 100;             /* the area is done; the URL next */
        }
        const char *d = va_uuid;
        if (url_logged == -2) say("wocpatch: view areas: calling ShowUI(%s, %s)\n", url, d);
        int r = va_real_show_ui(obj, url, d);
        if (r == 0 || r != url_logged) say("wocpatch: view areas: ShowUI(%s, %s) %d\n", url, d, r);
        url_logged = r;
        if (r != 0) continue;
        say("wocpatch: view areas: calling ForceKeyframe(%s)\n", d);
        say("wocpatch: view areas: ForceKeyframe(%s) %d\n", d, va_real_keyframe(obj, d));
        pending = -1;
    }
    return NULL;
}

static void va_wrap(void *obj) {
    void **vt = *(void ***)obj;
    if (vt == va_table + 2) { __atomic_store_n(&va_obj, obj, __ATOMIC_RELEASE); return; }
    memcpy(va_table, vt - 2, sizeof va_table);
    va_real_set_info = (int (*)(void *, void *))vt[VT_SET_INFO];
    va_real_update = (int (*)(void *, const char *, uint32_t, uint32_t, const uint32_t *, uint32_t))vt[VT_UPDATE_VIEW_AREA];
    va_real_show_ui = (int (*)(void *, const char *, const char *))vt[VT_SHOW_UI];
    va_real_keyframe = (int (*)(void *, const char *))vt[VT_FORCE_KEYFRAME];
    va_table[2 + VT_SET_INFO] = (void *)va_set_info;
    *(void ***)obj = va_table + 2;
    __atomic_store_n(&va_obj, obj, __ATOMIC_RELEASE);
    say("wocpatch: view areas: CarPlay object %p wrapped\n", obj);
    if (!va_thread_started) {
        pthread_t t;
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        va_thread_started = pthread_create(&t, &at, va_loop, NULL) == 0;
        pthread_attr_destroy(&at);
        if (!va_thread_started) say("wocpatch: view areas: no thread, no switching\n");
    }
}

static void *real_create_carplay;
EXPORT int CinemoCreateCarPlay(void **pp);
int CinemoCreateCarPlay(void **pp) {
    int (*f)(void **) = __atomic_load_n(&real_create_carplay, __ATOMIC_ACQUIRE);
    if (!f) {
        f = (int (*)(void **))dlsym(RTLD_NEXT, "CinemoCreateCarPlay");
        if (!f) { say("wocpatch: no CinemoCreateCarPlay to call\n"); return -1; }
        __atomic_store_n(&real_create_carplay, (void *)f, __ATOMIC_RELEASE);
    }
    int r = f(pp);
    if (__atomic_load_n(&va_on, __ATOMIC_ACQUIRE) && pp && *pp) va_wrap(*pp);
    return r;
}

__attribute__((constructor)) static void wocpatch_init(void) {
    resolve_all();
    const char *path = getenv("WOC_PATCH_PLAN");
    if (!path) return;
    struct image img = { 0 };
    dl_iterate_phdr(first_object, &img);
    if (!img.found) return;
    struct scratch *s = mmap(NULL, sizeof *s, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (s == MAP_FAILED) {
        static const char msg[] = "wocpatch: not applied: cannot map scratch buffer\n";
        (void)!write(2, msg, sizeof msg - 1);
        return;
    }
    const unsigned char *id;
    size_t idlen;
    size_t size;
    int applied = 0;
    /* A plan that cannot be read names no program: the line goes to
     * stderr, and the result file, which may be another process's, stays
     * as it is. Not the plan's program: nothing, not even a result. */
    if (read_file(path, s->text, sizeof s->text, &size) < 0) {
        int l = snprintf(s->line, sizeof s->line, "wocpatch: not applied: plan %s: %s\n", path, strerror(errno));
        if (l > 0) (void)!write(2, s->line, (size_t)(l < (int)sizeof s->line ? l : (int)sizeof s->line - 1));
    } else if (parse_plan(s, s->text, size) < 0) {
        int l = snprintf(s->line, sizeof s->line, "wocpatch: not applied: %s\n", s->why);
        if (l > 0) (void)!write(2, s->line, (size_t)(l < (int)sizeof s->line ? l : (int)sizeof s->line - 1));
    } else if (build_id(&img, &id, &idlen) == 0 && idlen == s->plan.build_id_len &&
               memcmp(id, s->plan.build_id, idlen) == 0) {
        if (place(s, &img) < 0 || apply(s) < 0) {
            report(s, 0);
        } else {
            memcpy(active, s->plan.redirects, sizeof active);
            __atomic_store_n(&nactive, s->plan.nr, __ATOMIC_RELEASE);
            report(s, 1);
            applied = 1;
            va_read(s);
        }
    }
    munmap(s, sizeof *s);
#ifdef WOC_TEST_CRASH
    /* Test builds only (make test-preload): an armed start that crashes. */
    if (applied) abort();
#else
    (void)applied;
#endif
}

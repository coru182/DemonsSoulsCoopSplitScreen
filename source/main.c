/* Demon's Souls (PS5 remake, 1.007) - second player and split screen test. Changes only the running game's memory, never its files.
 * Installs blob.c in the game and then follows it, writing /data/des-coop/log.txt. */
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <machine/reg.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <time.h>
#include <ps5/kernel.h>
#include <ps5/mdbg.h>
#include "state.h"
#include "blob_bin.h"
#define VERSION "test 12"

typedef struct { char unused[45]; char message[3075]; } notify_req;
int sceKernelSendNotificationRequest(int, notify_req *, size_t, int);
int sceKernelGetAppInfo(pid_t pid, void *info);
static FILE *g_log; static long g_t0; static pid_t g_gone;
static long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }
#define LOG(...) do { fprintf(g_log, "[%8.2f] ", (ms() - g_t0) / 1000.0); fprintf(g_log, __VA_ARGS__); fputc('\n', g_log); fflush(g_log); fsync(fileno(g_log)); } while (0)
static void notify(const char *m) { notify_req r; memset(&r, 0, sizeof r); snprintf(r.message, sizeof r.message, "%s", m); sceKernelSendNotificationRequest(0, &r, sizeof r, 0); LOG("shown: %s", m); }

/* never touch the memory of a process that is exiting, and never more than one 4 KB page per call (the SDK's page-table
 * copy, used on 11.60, writes past the end when a copy crosses a page) */
static int alive(pid_t pid) {
  if (pid <= 0 || pid == g_gone) return 0;
  union { struct kinfo_proc ki; char raw[4096]; } r; size_t n = sizeof r; int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, pid};
  if (sysctl(mib, 4, &r, &n, NULL, 0) || n < sizeof(struct kinfo_proc) / 2 || r.ki.ki_pid != pid) return 0;
  if ((r.ki.ki_flag & 0x2000) || r.ki.ki_stat == 5) { g_gone = pid; return 0; }
  return 1;
}
static int rd(pid_t pid, uintptr_t a, void *d, size_t len) {
  if (!alive(pid)) return -1;
  for (uint8_t *p = d; len;) { size_t n = 0x1000 - (a & 0xfff); if (n > len) n = len; if (kernel_proc_copyout(pid, a, p, n)) return -1; p += n; a += n; len -= n; }
  return 0;
}
/* Following the game: only the debugger copy, when this firmware has it. The SDK's other way walks the page tables of the
 * process by hand, and if the game is going away at that moment that reads freed kernel memory, which can take the console down */
static int g_dbg;
static int rd_follow(pid_t pid, uintptr_t a, void *d, size_t len) {
  if (!g_dbg) return rd(pid, a, d, len);
  return !alive(pid) || mdbg_copyout(pid, a, d, len) ? -1 : 0;
}
static int wr_raw(pid_t pid, uintptr_t a, const void *s, size_t len) {
  if (!alive(pid)) return -1;
  for (const uint8_t *p = s; len;) { size_t n = 0x1000 - (a & 0xfff); if (n > len) n = len; if (kernel_proc_copyin(pid, p, a, n)) return -1; p += n; a += n; len -= n; }
  return 0;
}
static int wr_code(pid_t pid, uintptr_t a, const void *s, size_t len) {     /* write, check, and put the protection back */
  uint8_t back[sizeof BLOB + 16];
  if (len > sizeof back) return -1;
  if (wr_raw(pid, a, s, len) || rd(pid, a, back, len) || memcmp(back, s, len)) {
    uintptr_t pg = a & ~0x3fffUL; size_t n = ((a + len + 0x3fff) & ~0x3fffUL) - pg;
    int old = kernel_get_vmem_protection(pid, pg, n);
    if (old < 0 || kernel_mprotect(pid, pg, n, PROT_READ | PROT_WRITE | PROT_EXEC)) return -1;
    int rc = wr_raw(pid, a, s, len);
    if (kernel_mprotect(pid, pg, n, old)) LOG("warning: protection of %#lx not restored", pg);
    if (rc) return -1;
  }
  return rd(pid, a, back, len) || memcmp(back, s, len) ? -1 : 0;
}
static pid_t find_game(void) {
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}; size_t sz = 0; pid_t found = -1;
  if (sysctl(mib, 4, NULL, &sz, NULL, 0)) return -1;
  sz += 16384; char *buf = malloc(sz); if (!buf) return -1;
  if (sysctl(mib, 4, buf, &sz, NULL, 0)) { free(buf); return -1; }
  for (char *p = buf; p < buf + sz && found < 0;) {
    struct kinfo_proc *ki = (struct kinfo_proc *)p; if (ki->ki_structsize <= 0) break; p += ki->ki_structsize;
    if (strcmp(ki->ki_comm, "eboot.bin")) continue;
    char ai[256]; memset(ai, 0, sizeof ai); if (sceKernelGetAppInfo(ki->ki_pid, ai)) continue;
    for (size_t i = 0; i + 9 <= sizeof ai; i++) if (!memcmp(ai + i, "PPSA01341", 9) || !memcmp(ai + i, "PPSA01342", 9)) { found = ki->ki_pid; break; }
  }
  free(buf); return found;
}
struct patch { uint32_t rva; uint8_t n, orig[9], now[9]; const char *what; };
static struct patch P[] = {
  {0x34e900, 6, {0x41,0xb8,0x02,0,0,0}, {0x41,0xb8,0x01,0,0,0}, "co-op character driven by a pad"},
  {0x3a9306, 5, {0xe8,0x75,0x16,0x2f,0x00}, {0}, "pad of a character, buttons"},
  {0x3ac551, 5, {0xe8,0x2a,0xe4,0x2e,0x00}, {0}, "pad of a character, movement"},
  {0xb0ed36, 5, {0xe8,0x85,0xef,0x0e,0x00}, {0}, "views of a picture"},
  {0x9ee933, 5, {0xe8,0xd8,0x5b,0xf2,0xff}, {0}, "view onto the screen"},
  {0xa0de25, 5, {0xe8,0xc6,0x68,0x0a,0x00}, {0}, "detail of the objects"},
  {0xa0de3e, 5, {0xe9,0x9d,0xe0,0x09,0x00}, {0}, "bodies to skin"},
  {0xab4914, 8, {0xc5,0xf8,0x28,0xb5,0x50,0xff,0xff,0xff}, {0}, "distance for the detail"},
  {0xab4a03, 5, {0xc4,0xe2,0x71,0xb9,0xd9}, {0}, "distance for the fading"},
  {0x9e8700, 5, {0xe8,0xab,0xa7,0x06,0x00}, {0}, "upscaler of each view"},
  {0xa53700, 7, {0x48,0x8d,0x05,0x81,0x72,0x4b,0x02}, {0}, "upscaler or not"},
  {0x9e49a6, 5, {0xe9,0x85,0xed,0x06,0x00}, {0}, "sharpness for the upscaler"},
  {0x191e22, 5, {0xe8,0x09,0xf3,0xff,0xff}, {0}, "walls for player 2's camera"},
  {0xa1760f, 5, {0xe8,0xbc,0xd8,0xfe,0xff}, {0}, "ground with relief, first cut"},
  {0xa0f24a, 5, {0xe8,0x61,0xc8,0x01,0x00}, {0}, "ground with relief, player 2's cut"},
  {0xa0e3f5, 5, {0xe8,0x96,0x02,0x00,0x00}, {0}, "collisions with the scene, once per picture"},
  {0xa15e61, 8, {0x48,0x83,0xb8,0xc8,0x00,0x00,0x00,0x00}, {0}, "their results, once per picture"},
  {0x3780c0, 6, {0x8b,0x87,0x24,0x08,0x00,0x00}, {0}, "player 2 belongs to this console"},
  {0x378d73, 5, {0xe9,0x68,0x37,0xfb,0xff}, {0}, "blows on player 2"},
  {0x378dc9, 7, {0x41,0xff,0x90,0x90,0x03,0x00,0x00}, {0}, "blows on player 1"},
  {0x32c5a5, 5, {0xe8,0x76,0x4a,0x02,0x00}, {0}, "blows by player 2"},
  {0x7a5c62, 5, {0xe8,0x09,0xde,0xe9,0xff}, {0}, "once per frame"},          /* last: turns the rest on */
};
#define NP (sizeof P / sizeof P[0])
static void call_to(struct patch *p, uint32_t to) { int32_t d = (int32_t)(to - (p->rva + 5)); p->now[0] = p->orig[0] == 0xe9 || (p->orig[0] == 0x48 && p->n == 7) || p->orig[0] == 0x8b ? 0xe9 : 0xe8;   /* 0x48 in 7 bytes, 0x8b: the first instruction of a function */ memcpy(p->now + 1, &d, 4); memset(p->now + 5, 0x90, p->n - 5); }
/* -1 = every page is there with the right bytes; 0..NP+1 = that page is not there yet; 100+ = other bytes */
static int probe(pid_t pid, uintptr_t base) {
  uint8_t b[9];
  for (size_t i = 0; i < NP; i++) {
    if (rd(pid, base + P[i].rva, b, P[i].n)) return (int)i;
    if (memcmp(b, P[i].orig, P[i].n) && memcmp(b, P[i].now, P[i].n)) return 100 + (int)i;
  }
  if (rd(pid, base + CAVE_RVA, b, 4)) return (int)NP;
  if (rd(pid, base + ST_RVA, b, 4)) return (int)NP + 1;
  return -1;
}
/* 1 = installed, 2 = it was already there, 0 = game not ready yet, <0 = stop */
static int install(pid_t pid, uintptr_t base) {
  uint8_t b[9]; size_t orig = 0, ours = 0;
  for (size_t i = 0; i < NP; i++) {
    if (rd(pid, base + P[i].rva, b, P[i].n)) return 0;
    if (!memcmp(b, P[i].orig, P[i].n)) orig++; else if (!memcmp(b, P[i].now, P[i].n)) ours++;
  }
  if (ours == NP) return 2;
  if (orig != NP) { static int said; if (!said++) LOG("code bytes: %zu of %zu as in 1.007 (base %#lx)", orig, NP, base); return 0; }
  static uint8_t c[sizeof BLOB]; struct state s;
  if (rd(pid, base + CAVE_RVA, c, sizeof c) || rd(pid, base + ST_RVA, &s, sizeof s)) return 0;
  for (size_t i = 0; i < sizeof c; i++) if (c[i]) { LOG("code space in use at +%#zx", i); return -2; }
  for (size_t i = 0; i < sizeof s; i++) if (((uint8_t *)&s)[i]) { LOG("data space in use at +%#zx", i); return -2; }
  uintptr_t pg = (base + ST_RVA) & ~0x3fffUL;
  LOG("protection: data page %d, code page %d", kernel_get_vmem_protection(pid, pg, 0x4000), kernel_get_vmem_protection(pid, (base + CAVE_RVA) & ~0x3fffUL, 0x4000));
  /* the SDK's kernel_mprotect changes the kernel's record, not the page tables (test 2 crashed on its first write in a
   * page that was read-only), so the data must sit in a page that the game itself can write */
  int prot = kernel_get_vmem_protection(pid, pg, 0x4000);
  if (prot < 0 || (prot & 3) != 3) { LOG("data page: not writable by the game (%d)", prot); return -3; }
  memset(&s, 0, sizeof s); s.magic = ST_MAGIC; s.slot = -1; s.dt = 1.0f / 60.0f; s.one = 1.0f; s.split_on = 1; s.cam_hit = s.cam_frac = s.cam_least = 1.0f; s.k_still = 0.0001f;
  { static const float k[16] = {[K_ONE] = 1, [K_PI] = 3.14159265f, [K_TWOPI] = 6.2831853f, [K_YAWSPD] = 2.8f, [K_PITSPD] = 1.8f, [K_PITMIN] = -0.7f, [K_PITMAX] = 1.2f,
      [K_HEIGHT] = 1.5f, [K_FLOOR] = 0.3f, [K_TWO] = 2, [K_HALF] = 0.5f, [K_PIT0] = 0.22f, [K_DIST0] = 4, [K_EASE] = 0.12f, [K_NEAR] = 0.35f};
    memcpy(s.k, k, sizeof k); }
  LOG("installing: data"); if (wr_raw(pid, base + ST_RVA, &s, sizeof s)) return -4;
  LOG("installing: routine");
  if (wr_code(pid, base + CAVE_RVA, BLOB, sizeof BLOB)) { LOG("routine: write failed"); return -5; }
  LOG("installing: %zu changes", NP);
  for (size_t i = 0; i < NP; i++) if (wr_code(pid, base + P[i].rva, P[i].now, P[i].n)) {
    LOG("patch failed: %s", P[i].what);
    for (size_t k = i + 1; k--;) wr_code(pid, base + P[k].rva, P[k].orig, P[k].n);
    return -6;
  }
  LOG("installing: done, letting the game go on");
  return 1;
}
/* When the game stops for good: where is each of its threads? Same way as the SDK's own sample (samples/test_privileges) */
static int sys_ptrace(int rq, pid_t pid, void *addr, int data) {
  uint8_t all[16], caps[16]; memset(all, 0xff, sizeof all); pid_t me = getpid(); uint64_t id = kernel_get_ucred_authid(me);
  if (!id || kernel_get_ucred_caps(me, caps) || kernel_set_ucred_authid(me, 0x4800000000010003l) || kernel_set_ucred_caps(me, all)) return -1;
  int r = (int)__syscall(SYS_ptrace, rq, pid, addr, data), e = errno;
  kernel_set_ucred_authid(me, id); kernel_set_ucred_caps(me, caps); errno = e; return r;
}
static void where_is_it(pid_t pid, uintptr_t base) {
  static struct { int id; char name[24]; uint64_t rip, rsp; } T[256]; static int ids[256]; static uint64_t stack[768];
  if (!g_dbg || !alive(pid)) return;
  if (sys_ptrace(PT_ATTACH, pid, 0, 0)) { LOG("threads: cannot look (%d)", errno); return; }
  int st, n = 0, k = 0; for (int i = 0; i < 200 && waitpid(pid, &st, WNOHANG) == 0; i++) usleep(10000);
  n = sys_ptrace(PT_GETLWPLIST, pid, ids, 256);
  for (int i = 0; i < n && k < 256; i++) { struct reg r; struct ptrace_lwpinfo li; memset(&li, 0, sizeof li); memset(&r, 0, sizeof r);
    if (sys_ptrace(PT_GETREGS, ids[i], &r, 0)) continue;
    sys_ptrace(PT_LWPINFO, ids[i], &li, sizeof li);
    T[k].id = ids[i]; snprintf(T[k].name, sizeof T[k].name, "%.19s", li.pl_tdname); T[k].rip = r.r_rip; T[k].rsp = r.r_rsp; k++; }
  int e = sys_ptrace(PT_DETACH, pid, (void *)1, 0);               /* let it go on before anything slow */
  LOG("threads: %d of %d%s", k, n, e ? ", detach failed" : "");
  for (int i = 0; i < k; i++) { char b[1024]; int m = 0, c = 0; uint64_t o = T[i].rip - base;
    b[0] = 0; memset(stack, 0, sizeof stack);
    for (int pg = 0; pg < 3; pg++) if (mdbg_copyout(pid, T[i].rsp + pg * 2048, (char *)stack + pg * 2048, 2048)) break;
    for (size_t q = 0; q < 768 && c < 24; q++) { uint64_t a = stack[q] - base; if (a > 0x40000 && a < 0x1e7c000) { m += snprintf(b + m, sizeof b - m, " %llx", (unsigned long long)a); c++; } }
    fprintf(g_log, "  %d %s: %s%llx <-%s\n", T[i].id, T[i].name, o < 0x1e7c000 ? "" : "outside ", (unsigned long long)(o < 0x1e7c000 ? o : T[i].rip), b); }
  fflush(g_log); fsync(fileno(g_log));
}
static const char *stage_name(uint32_t s) {
  switch (s) { case S_PAD_ALLOC: case S_PAD_CTOR: case S_PAD_BIND: return "making the second game pad"; case S_PAD_DONE: return "second game pad ready";
    case S_SLOT: return "taking a co-op slot"; case S_DATA: return "copying the character"; case S_EQUIP: return "copying the equipment"; case S_NAME_STR: return "model name";
    case S_CREATE: return "creating the character"; case S_PLACE_STEP: return "placing it (game step)"; case S_PLACE_POS: return "placing it beside player 1"; case S_SPAWNED: return "player 2 is in";
    case S_WARP: return "bringing player 2 back"; case S_WARP_DONE: return "brought back"; case S_REMOVE: return "removing player 2"; case S_REMOVE_DONE: return "removed";
    case S_GONE: return "the game removed player 2 (area change)"; case S_OPEN_PAD: return "opening controller 2"; case S_OPEN_PAD_DONE: return "controller 2 open"; default: return "-"; }
}
static void status(const struct state *s) {
  LOG("frames %u  p1 hp %d (%.1f %.1f %.1f)  p2 hp %d/%d (%.1f %.1f %.1f) age %u  buttons %06x  axes %.2f %.2f %.2f %.2f  pad reads %u", s->frames, s->p1_hp, s->p1_pos[0], s->p1_pos[1], s->p1_pos[2],
      s->p2 ? s->p2_hp : 0, s->p2 ? s->p2_maxhp : 0, s->p2_pos[0], s->p2_pos[1], s->p2_pos[2], s->age, s->buttons, s->sticks[0], s->sticks[1], s->sticks[2], s->sticks[3], s->pad_calls);
}
static const char *view_name(uint32_t v) {
  switch (v) { case V_BASE: return "making player 2's view"; case V_RTS: return "its list of pictures"; case V_HISTORY: return "its history pictures"; case V_LINK: return "linking the pictures";
    case V_READY: return "player 2's view ready"; case V_ADD: return "adding the view"; case V_CAM: return "placing the camera"; case V_POST: return "its picture settings"; case V_DONE: return "two views"; default: return "-"; }
}
static void view_info(const struct state *s) {
  LOG("picture sizes: flags %08x draw %ux%u full %ux%u out %ux%u upscale %u", s->cfg[0], s->cfg[1], s->cfg[2], s->cfg[3], s->cfg[4], s->cfg[5], s->cfg[6], s->cfg[11] & 0xff);
  LOG("history memory: %llu MB, free %llu MB, needed %llu MB -> %s", (unsigned long long)s->ar_size >> 20, (unsigned long long)s->ar_free >> 20, (unsigned long long)s->ar_need >> 20,
      s->own_history ? "own history" : "shared, history off");
}
static void view_status(const struct state *s) {
  LOG("blows: taken by player 2 %u, given %u, between players %u (no damage); pad first read at age %u, pushed without moving %u pictures (most %u), character state %u flags %08x/%02x; scene collisions %u, left out %u", s->hits_taken, s->hits_given, s->hits_friend,
      s->first_read, s->still, s->still_most, s->p2_step, s->p2_flags, s->p2_ctrl, s->scene_first, s->scene_skip);
  LOG("walls: %u tests, %u hits, free part %.2f (smallest %.2f), in use %.2f, ball %.3f, filter %#x, age %u", s->casts, s->cast_hits, s->cam_hit, s->cam_least, s->cam_frac, s->cam_radius, s->cast_filter, s->cast_age);
  LOG("relief: %u surfaces for player 1, %u for player 2, cut %u times, again %u times, step %u of %u, async %u%s", s->relief_n[0], s->relief_n[1], s->relief_first, s->relief_again, s->relief_step, R_DONE, s->relief_async, s->relief_off ? ", OFF" : "");
  static long t0; static uint32_t f0; long t = ms();                 /* pictures per second since the last line */
  if (t0 && t > t0) LOG("%.1f pictures per second (%s)", (s->frames - f0) * 1000.0 / (t - t0), s->split_on && s->p2 ? "split" : "one picture");
  t0 = t; f0 = s->frames;
  LOG("views %u (step %u %s) halves %u/%u split %u %s  cam yaw %.2f pitch %.2f at (%.1f %.1f %.1f)  p1 cam (%.1f %.1f %.1f) p1 yaw %.2f pitch %.2f match %.3f det %.2f  detail %u/%u  upscaled %u/%u", s->vframes, s->vstage, view_name(s->vstage), s->blits[0], s->blits[1],
      s->split_on, s->was_half ? "half-wide" : "full-wide", s->cam_yaw, s->cam_pitch, s->cam_pos[0], s->cam_pos[1], s->cam_pos[2], s->p1_cam[0], s->p1_cam[1], s->p1_cam[2], s->p1_yaw, s->p1_pitch, s->match, s->det, s->lod_both, s->lod_skip, s->sr_uses[0], s->sr_uses[1]);
}
int main(void) {
  g_t0 = ms(); mkdir("/data/des-coop", 0777);
  rename("/data/des-coop/log.txt", "/data/des-coop/log-before.txt");
  g_log = fopen("/data/des-coop/log.txt", "w"); if (!g_log) return 1;
  LOG("Demon's Souls player 2 " VERSION ", firmware %#x", kernel_get_fw_version());
  for (size_t i = 1; i < 3; i++) call_to(&P[i], BLOB_GETPAD);
  call_to(&P[3], BLOB_VIEW); call_to(&P[4], BLOB_BLIT); call_to(&P[5], BLOB_LOD); call_to(&P[6], BLOB_SKIN); call_to(&P[7], BLOB_NEAR1); call_to(&P[8], BLOB_NEAR2); call_to(&P[9], BLOB_SR); call_to(&P[10], BLOB_USESR); call_to(&P[11], BLOB_BIAS); call_to(&P[12], BLOB_CAMERA); call_to(&P[13], BLOB_RJOB); call_to(&P[14], BLOB_RELIEF); call_to(&P[15], BLOB_SCENE); call_to(&P[16], BLOB_RESULTS); call_to(&P[17], BLOB_OURS); call_to(&P[18], BLOB_HIT); call_to(&P[19], BLOB_HIT1); call_to(&P[20], BLOB_DECIDE); call_to(&P[21], BLOB_STEP);
  pid_t pid = find_game(); char msg[256];
  snprintf(msg, sizeof msg, "Demon's Souls player 2 (" VERSION ") started, firmware %x.%02x. %s", kernel_get_fw_version() >> 24, (kernel_get_fw_version() >> 16) & 0xff,
           pid > 0 ? "Load your character" : "Open the game and load your character");
  notify(msg);
  for (long t = ms(); pid <= 0; pid = find_game()) { if (ms() - t > 1800000) { LOG("game not opened in 30 minutes"); return 1; } usleep(300000); }
  LOG("game pid %d", pid);
  /* On firmware where the debugger copy is refused, a code page can only be read once the game has used it. So wait for
   * as long as needed while a page is missing, and give up only when the bytes are there and are not 1.007's. */
  uintptr_t base = 0; int r = 0, last_miss = -2; long wrong = 0;
  while (!r && alive(pid)) {
    uintptr_t tries[2] = {(uintptr_t)kernel_dynlib_mapbase_addr(pid, 0), 0x400000}; int bad = 0;
    for (int i = 0; i < 2 && !r; i++) { int m;
      if (!tries[i] || (i && tries[1] == tries[0])) continue;
      m = probe(pid, tries[i]);
      if (m != last_miss && !i) { last_miss = m; LOG("base %#lx: %s %d", tries[i], m < 0 ? "ready" : m >= 100 ? "other bytes at" : "waiting for page", m); }
      if (m >= 100) { bad = 1; continue; }
      if (m >= 0) continue;
      base = tries[i]; bad = 0;
      LOG("pausing the game"); if (kill(pid, SIGSTOP)) { LOG("cannot pause the game"); notify("Demon's Souls player 2: cannot pause the game"); return 1; }
      usleep(20000); r = install(pid, base); kill(pid, SIGCONT);
    }
    if (!bad) wrong = 0; else if (!wrong) wrong = ms(); else if (ms() - wrong > 30000) r = -1;
    if (!r) usleep(500000);
  }
  if (!r) { LOG("game closed before the test was installed"); return 1; }
  if (r < 0) { LOG("not installed (%d), base %#lx", r, base);
    notify(r == -1 ? "Demon's Souls player 2: this is not update 1.007, nothing changed" : "Demon's Souls player 2: could not install. See /data/des-coop/log.txt"); return 1; }
  LOG("%s, base %#lx", r == 1 ? "installed" : "was already installed", base);
  notify("Demon's Souls player 2 ready. Press the touchpad on controller 2");
  struct state s, o; memset(&o, 0, sizeof o);
  g_dbg = !mdbg_copyout(pid, base + ST_RVA, &s, sizeof s) && s.magic == ST_MAGIC; LOG("following the game by %s", g_dbg ? "debugger copy" : "page tables"); long last = 0, p1_since = 0; int asked = 0, fails = 0;
  while (alive(pid)) {
    if (rd_follow(pid, base + ST_RVA, &s, sizeof s)) { if (++fails > 10) break; usleep(100000); continue; }
    fails = 0;
    if (s.stage != o.stage) LOG("step %u: %s", s.stage, stage_name(s.stage));
    if (s.error != o.error && s.error) LOG("error %u", s.error);
    if (s.engine_pad2 != o.engine_pad2) { LOG("controller 2: %s", s.engine_pad2 ? "found" : "missing"); if (s.engine_pad2) notify("Controller 2 found. Press its touchpad to join"); }
    if (memcmp(s.users, o.users, sizeof s.users)) LOG("signed-in users: %08x %08x %08x %08x", s.users[0], s.users[1], s.users[2], s.users[3]);
    if (!!s.p1 != !!o.p1) { LOG("player 1 %s", s.p1 ? "in the world" : "not in the world"); p1_since = ms(); status(&s); }
    if (s.p2 && s.p2 != o.p2) notify("Player 2 is in. Touchpad: come back. L1 + touchpad: leave. L2 + touchpad: split on/off. R2 + touchpad: fast / sharp");
    if (s.ctx2 && !o.ctx2) view_info(&s);
    if (s.sr_step != o.sr_step || s.sr_error != o.sr_error) LOG("upscaler for player 2: step %u of %u, error %u, %llu MB (game's %s)", s.sr_step, SR_DONE, s.sr_error, (unsigned long long)s.sr_need >> 20, s.sr1 ? "found" : "missing");
    if (s.verror != o.verror && s.verror) { view_info(&s); view_status(&s); LOG("split screen off, reason %u", s.verror);
      notify(s.verror == VE_MODE ? "Split screen off: the graphics mode was changed. Restart the game to use it" : "Split screen could not start. See /data/des-coop/log.txt"); }
    if (s.split_on != o.split_on && o.magic) LOG("split %s", s.split_on ? "on" : "off");
    if (s.relief_off != o.relief_off) LOG("ground for player 2: %s", s.relief_off ? "as before the fix" : "fixed");
    if (s.full_width != o.full_width) LOG("wanted: %s pictures", s.full_width ? "full-wide" : "half-wide");
    if (s.half_step != o.half_step || s.half_error != o.half_error) LOG("half-wide pictures: step %u of %u, error %u, upscaler error %u, history %llu MB each, free before %llu MB%s", s.half_step, H_DONE, s.half_error, s.half_sr_error,
      (unsigned long long)s.half_need >> 20, (unsigned long long)s.ar_free >> 20, s.half_taa ? ", without PSSR" : "");
    if (s.runs != o.runs) LOG("memory: largest free piece %llu KB; history memory in %u pieces, longest %llu MB at %#llx, type %u, protection %#x", (unsigned long long)s.dm_free >> 10, s.runs, (unsigned long long)s.run_best >> 20, (unsigned long long)s.run_at, s.run_type, s.run_prot);
    if (s.vframes && !o.vframes) { view_status(&s); LOG("projection %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f", s.proj[0], s.proj[1], s.proj[2], s.proj[3], s.proj[4], s.proj[5], s.proj[6], s.proj[7],
      s.proj[8], s.proj[9], s.proj[10], s.proj[11], s.proj[12], s.proj[13], s.proj[14], s.proj[15]); }
    if (s.p1 && !s.engine_pad2 && !asked && ms() - p1_since > 8000) { asked = 1; notify("No second controller: turn it on and sign in with another user or a guest"); }
    if (s.p2 ? ms() - last > 2000 : ms() - last > 30000) { last = ms(); status(&s); if (s.vframes) view_status(&s); }
    { static uint32_t f; static long since; static int looks;           /* stopped with player 2 in: twice, to see what moves */
      if (s.frames != f || !s.p2 || !s.vframes) { f = s.frames; since = ms(); looks = looks >= 2 ? 2 : 0; }
      else if (looks < 2 && ms() - since > (looks ? 14000 : 10000)) { looks++; LOG("the game has not moved for %ld s", (ms() - since) / 1000); view_status(&s); where_is_it(pid, base); } }
    o = s; usleep(g_dbg ? 100000 : 250000);
  }
  LOG("game closed; last step %u: %s, error %u", o.stage, stage_name(o.stage), o.error); status(&o); view_info(&o); view_status(&o);
  fclose(g_log); return 0;
}

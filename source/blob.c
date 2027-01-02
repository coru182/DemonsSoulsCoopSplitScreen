/* Demon's Souls (PPSA01341 1.007) second-player test: runs inside the game, once per frame, where the game itself
 * adds an online co-op player. Addresses are module offsets. */
#include "state.h"
typedef uint64_t u64; typedef uint32_t u32; typedef uint8_t u8; typedef uint16_t u16;
#pragma GCC visibility push(hidden)
extern struct state ST;
extern u64 g_ChrMan, g_GameData, g_PadMan, g_Heap, g_EnginePads;
typedef struct { u64 a, b; } v128;
u64  game_alloc(u64 size, u64 heap);
u64  engine_alloc(u64 size);
void pad_ctor(u64 pad, int type);
void pad_set_map(u64 pad, int i, u64 map);
void pad_update(u64 pad, float dt);
u32  paddev_acquire(u64 dev);
void engine_pad_ctor(u64 obj, int user);
int  user_initial(int *id);
int  user_list(int *ids);
int  slot_free(void);
void slot_mark(int i);
void slot_release(int i);
u64  slot_data(int i);
u64  data_by_no(int no);
u32  equip_pack(u64 src, void *buf);
u32  equip_unpack(u64 dst, void *buf);
void chrtype_apply(u64 inv, int sex, int type);
void wstr_make(void *s, const u16 *t);
u64  chr_create_net(u64 man, void *model, int no, int type, void *session);
void chr_remove(u64 man, u64 chr);
void chr_place(u64 chr, float *pos, float *rot);
v128 ctrl_pos(u64 ctrl);
u64  world_arg(void);
u32  session_active(u64 s);
u64  pad_stick(u64 pad, int x, int y);
float m_sinf(float), m_cosf(float), m_atan2f(float, float);
/* renderer */
extern u64 g_Display, g_RtMgr; extern u8 main_ctx_vt[], str_MainCamera[]; extern u8 g_ToEngine[];
void post_apply(u64 post, u64 view, int a, int b);
u64  add_view(u64 frame, u64 scene, u64 ctx, u64 *name);
void name_free(u64 *name);
void viewctx_ctor(u64 ctx);
void rtset_ctor(u64 set);
void link_shared(u64 set, u64 src); void link_history(u64 set, u64 src); void link_display(u64 set, u64 src); void link_back(u64 set, u64 src);
void display_cfg(u64 display, u32 *cfg);
u64  history_create(u64 mgr, u32 *cfg);
u64  shared_create(u64 mgr, u32 *cfg);
void set_viewport(u64 g, int left, int top, int right, int bottom);
void chr_world(float *m, u64 chr);
void cam_finish(u64 cam);
/* a ball moved through the world: 1 = it hit something after *part of the way */
u8   ball_cast(u64 world, u32 filter, const float *from, const float *way, float *at, float *normal, float radius, float *part, int one);
extern u8 g_Break;
/* surfaces with relief */
extern u64 g_Jobs;
void relief_view(u64 tess, u64 rc, u64 view);
void relief_constants(u64 rc);
void relief_cut(u64 tess, u64 rc, u64 gpu, u64 list, int one);
void relief_ready(u64 tess, u64 rc);
void job_wait(u64 jobs, u64 job, u64 a, u64 b, int c);
void upscaler_context(u64 sr, u32 w, u32 h);
void buffer_ctor(u64 b);
void buffer_make(u64 b, int format, u32 size, u32 count, u32 flags, u64 init, u64 x);
int dmem_alloc(u64 len, u64 align, int type, u64 *phys);
int dmem_release(u64 phys, u64 len);
int dmem_available(u64 from, u64 to, u64 align, u64 *phys, u64 *len);
u64 dmem_size(void);
int vm_query(u64 at, int flags, void *info, u64 size);
#pragma GCC visibility pop
#define Q(a) (*(volatile u64 *)(a))
#define D(a) (*(volatile u32 *)(a))
#define B(a) (*(volatile u8 *)(a))
#define VT(o,off) (*(u64 *)(*(u64 *)(o) + (off)))
#define S ST
#define STR_(x) #x
#define STR(x) STR_(x)
#define GIVEN_ 768
#define FRIEND_ 772
#define GIVEN STR(GIVEN_)
#define FRIEND STR(FRIEND_)

/* entry from the patched call in the game step: rdi = session manager, rbx = the step object */
__attribute__((naked, section(".text.entry"))) void hook_step(void) {
  __asm__("push %rdi\n mov %rbx,%rdi\n call frame\n pop %rdi\n jmp session_active\n");
}
/* the two places where a pad-driven character asks for pad 0: rbx = its manipulator */
__attribute__((naked, section(".text.entry2"))) void hook_getpad(void) {
  __asm__("cmp %rbx, ST+32(%rip)\n jne 1f\n mov ST+40(%rip),%rax\n test %rax,%rax\n je 1f\n"
          " lock incl ST+84(%rip)\n cmpl $0, ST+240(%rip)\n je 2f\n"
          " mov ST+324(%rip),%ecx\n mov %ecx,0x60(%rbx)\n mov ST+320(%rip),%ecx\n mov %ecx,0x64(%rbx)\n2: ret\n1: jmp game_getpad\n");
}
/* after the main view was added to the picture: rbx = world, r14 = view */
__attribute__((naked, section(".text.entry3"))) void hook_view(void) {
  __asm__("sub $8,%rsp\n mov %rbx,%rdi\n mov %r14,%rsi\n call split_view\n add $8,%rsp\n ret\n");
}
/* the draw that puts a finished view on the screen: rbx = command context, r15 = what is being drawn */
__attribute__((naked, section(".text.entry4"))) void hook_blit(void) {
  __asm__("push %rdi\n push %rsi\n push %rdx\n mov %rbx,%rdi\n mov 0x20(%r15),%rsi\n call half_viewport\n pop %rdx\n pop %rsi\n pop %rdi\n jmp game_draw\n");
}
/* The level of detail of every object, its fading and the list of bodies to skin are kept in the object, once per picture, and
 * were meant for one view per scene. A second pass for player 2's view emptied the list (torn bodies in test 5), so it is left
 * out, and the first pass measures the distance to the nearer of the two cameras. rsi = render context */
__attribute__((naked, section(".text.entry5"))) void hook_lod(void) {
  __asm__("push %rdi\n push %rsi\n push %rdx\n mov %rsi,%rdi\n call lod_view\n pop %rdx\n pop %rsi\n pop %rdi\n test %eax,%eax\n jne 1f\n jmp game_lod\n1: ret\n");
}
__attribute__((naked, section(".text.entry6"))) void hook_skin(void) {
  __asm__("push %rdi\n push %rsi\n push %rdx\n mov %rsi,%rdi\n call second_view\n pop %rdx\n pop %rsi\n pop %rdi\n test %eax,%eax\n jne 1f\n jmp game_skin\n1: ret\n");
}
/* r14 = object (centre at +0x138). Keeps every register but the ones the replaced instructions set, and xmm10, xmm11 (not used there) */
/* each replaces ONE instruction, so a thread paused anywhere in that code goes on correctly */
#define NEARER(x) " push %rax\n mov ST+" LODCAM "(%rip),%rax\n test %rax,%rax\n je 1f\n" \
  " movss 0xb8(%rax),%xmm10\n subss 0x138(%r14),%xmm10\n mulss %xmm10,%xmm10\n" \
  " movss 0xbc(%rax),%xmm11\n subss 0x13c(%r14),%xmm11\n mulss %xmm11,%xmm11\n addss %xmm11,%xmm10\n" \
  " movss 0xc0(%rax),%xmm11\n subss 0x140(%r14),%xmm11\n mulss %xmm11,%xmm11\n addss %xmm11,%xmm10\n" \
  " minss %xmm10," x "\n1: pop %rax\n"
#define LODCAM "512"
__attribute__((naked, section(".text.entry7"))) void hook_near1(void) { __asm__(NEARER("%xmm5") " movaps -0xb0(%rbp),%xmm6\n ret\n"); }
__attribute__((naked, section(".text.entry8"))) void hook_near2(void) { __asm__(" pushfq\n movss %xmm1,%xmm10\n mulss %xmm10,%xmm10\n addss %xmm10,%xmm3\n" NEARER("%xmm3") " popfq\n ret\n"); }   /* the flags are in use there */
/* The console's upscaler mixes each picture with the one it made before. The game has one, for one view: both halves went through
 * it, so each showed a ghost of the other (test 7). Player 2's view gets its own. rdi = upscaler, rsi = render context */
__attribute__((naked, section(".text.entry9"))) void hook_upscale(void) {
  __asm__("push %rdi\n push %rsi\n push %rdx\n call pick_upscaler\n pop %rdx\n pop %rsi\n pop %rdi\n mov %rax,%rdi\n jmp game_upscale\n");
}
/* "does this view use the console's upscaler?": no for the half-wide views when it refused their size. rsi = render context */
__attribute__((naked, section(".text.entry10"))) void hook_use_upscaler(void) {
  __asm__("push %rsi\n mov %rsi,%rdi\n call taa_view\n pop %rsi\n test %eax,%eax\n je 1f\n xor %eax,%eax\n ret\n1: lea g_Display(%rip),%rax\n jmp upscaler_rest\n");
}
/* how much sharper textures must be for the upscaler: rdi = upscaler, esi, edx = size of the picture */
__attribute__((naked, section(".text.entry11"))) void hook_bias(void) {
  __asm__("push %rdi\n push %rsi\n push %rdx\n call bias_upscaler\n pop %rdx\n pop %rsi\n pop %rdi\n mov %rax,%rdi\n jmp game_bias\n");
}
/* at the end of the game's own camera step: rdi = its work data. Same thread and moment as the game's own test for walls */
__attribute__((naked, section(".text.entry12"))) void hook_camera(void) {
  __asm__("push %rdi\n call cam_finish\n pop %rdi\n jmp camera_walls\n");
}
/* The ground, rocks and walls with real relief are cut into small triangles on the graphics chip, once per picture, and whatever
 * player 1's camera does not see is thrown away there: player 2 had holes in the ground until player 1 turned. So it is done again
 * with player 2's camera, just before player 2's view needs it. First hook: where the game orders the first cut (rdx = where the
 * job's number is put). Second: where each view starts to use the result; rdi = the relief object, rsi = render context */
__attribute__((naked, section(".text.entry13"))) void hook_relief_job(void) {
  __asm__("push %rdx\n call job_queue\n pop %rdi\n jmp relief_queued\n");
}
__attribute__((naked, section(".text.entry14"))) void hook_relief(void) {
  __asm__("push %rdi\n push %rsi\n sub $8,%rsp\n call relief_again\n add $8,%rsp\n pop %rsi\n pop %rdi\n jmp relief_ready\n");
}
/* The collisions of particles with the scene (GpuCollision) are worked out on the graphics chip once per view, but the lists and the
 * "ready" mark belong to the scene. Player 2's view cleared the mark while a job of player 1's view could still be waiting for it, and
 * the work that sets it again waits for that same job: the game stopped for good (test 11, first place with enemies). So it is
 * done once, for player 1's view. First hook: the order to the graphics chip, rsi = render context. Second: the job that reads
 * the results; it replaces "cmpq $0, 0xc8(%rax)", rbx = render context, and keeps every register */
__attribute__((naked, section(".text.entry15"))) void hook_scene(void) {
  __asm__("push %rdi\n push %rsi\n push %rdx\n mov %rsi,%rdi\n call scene_view\n pop %rdx\n pop %rsi\n pop %rdi\n test %eax,%eax\n jne 1f\n jmp scene_collide\n1: ret\n");
}
__attribute__((naked, section(".text.entry16"))) void hook_results(void) {
  __asm__("push %rax\n push %rcx\n push %rdx\n push %rsi\n push %rdi\n push %r8\n push %r9\n push %r10\n push %r11\n push %rbp\n mov %rsp,%rbp\n and $-16,%rsp\n"
          " mov %rbx,%rdi\n call second_view\n mov %rbp,%rsp\n mov %eax,%edi\n mov 72(%rsp),%rax\n cmpq $0,0xc8(%rax)\n je 1f\n xor $1,%edi\n1:"
          " pop %rbp\n pop %r11\n pop %r10\n pop %r9\n pop %r8\n pop %rdi\n pop %rsi\n pop %rdx\n pop %rcx\n pop %rax\n ret\n");
}
/* Player 2 was made as an online player, and the game leaves the health and the blows of those to the other console.
 * vt+0x128, "a character of this console with a player's body?", is asked by vt+0x118 ("online player?") and in the
 * damage code: yes for player 2 in those places only, everything else as before. rdi = character */
__attribute__((naked, section(".text.entry17"))) void hook_ours(void) {
  __asm__("mov ST+24(%rip),%rax\n test %rax,%rax\n je 1f\n cmp %rax,%rdi\n jne 1f\n lea game_base(%rip),%rax\n sub (%rsp),%rax\n neg %rax\n"
          " cmp $0x32ad92,%rax\n je 2f\n cmp $0x378cf8,%rax\n je 2f\n cmp $0x378d44,%rax\n je 2f\n xor %eax,%eax\n ret\n2: mov $1,%eax\n ret\n"
          "1: mov 0x824(%rdi),%eax\n jmp ours_rest\n");
}
/* a blow on a character of this console: rdi = who is hit, rsi = by whom (or 0), rdx = the blow */
__attribute__((naked, section(".text.entry18"))) void hook_hit(void) {
  __asm__("push %rdi\n push %rsi\n push %rdx\n call hit_player2\n pop %rdx\n pop %rsi\n pop %rdi\n test %eax,%eax\n js 1f\n mov %eax,%ecx\n mov (%rdi),%rax\n jmp *0x390(%rax)\n1: jmp game_hit\n");
}
/* the same for player 1, r8 = its table, ecx = 1 for a blow without damage: player 2's do none */
__attribute__((naked, section(".text.entry19"))) void hook_hit1(void) {
  __asm__("test %rsi,%rsi\n je 1f\n cmp ST+24(%rip),%rsi\n jne 1f\n mov $1,%ecx\n lock incl ST+" FRIEND "(%rip)\n1: jmp *0x390(%r8)\n");
}
/* "does this console decide about that enemy?", r15 = who hits it: yes for player 2 */
__attribute__((naked, section(".text.entry20"))) void hook_decide(void) {
  __asm__("test %r15,%r15\n je 1f\n cmp ST+24(%rip),%r15\n jne 1f\n lock incl ST+" GIVEN "(%rip)\n mov $1,%eax\n ret\n1: jmp game_decide\n");
}
_Static_assert(__builtin_offsetof(struct state, p2) == 24 && __builtin_offsetof(struct state, hits_given) == GIVEN_ && __builtin_offsetof(struct state, hits_friend) == GIVEN_ + 4, "offsets used by the hooks above");
_Static_assert(__builtin_offsetof(struct state, lod_cam) == 512, "offset used by NEARER");
_Static_assert(__builtin_offsetof(struct state, manip) == 32 && __builtin_offsetof(struct state, pad) == 40 &&
               __builtin_offsetof(struct state, pad_calls) == 84, "offsets used by hook_getpad");
_Static_assert(__builtin_offsetof(struct state, cam_ready) == 240 && __builtin_offsetof(struct state, man_yaw) == 320 &&
               __builtin_offsetof(struct state, man_pitch) == 324, "offsets used by hook_getpad");

#define F(a) (*(volatile float *)(a))
#define K(i) (((volatile float *)S.k)[i])   /* volatile: the compiler must not build constants of its own */
/* the game's axes -> the renderer's (at run time x is mirrored), then the origin. Only 4-byte aligned: one float at a time, or the
 * compiler loads four at once with an instruction that needs 16 (that was the crash of test 4) */
#define G(i) F((u64)g_ToEngine + 4 * (i))
#define VERR(e) do { S.verror = (e); return 0; } while (0)
/* lowest address of a set's pictures inside the arena: the sets are made one after the other, which gives a set's size */
static u64 set_low(u64 set, u64 lo, u64 hi) {
  u64 m = ~0ull;
  for (u64 p = set + 0x270; set && p < set + 0x3a0; p += 8) { u64 t = Q(p); if (!t) continue;
    u64 a = ((u64)D(t + 0xbc) | (u64)(D(t + 0xc0) & 0xff) << 32) << 8; if (a >= lo && a < hi && a < m) m = a; }
  return m;
}
/* player 2's view context, made as the game makes its own (0xbd0eb0), with the game's working pictures: the views are
 * drawn one after the other, as the menus' view already is */
static u64 new_ctx(u64 shared, u64 history) {
  u64 d = g_Display, c = engine_alloc(0x258), r = engine_alloc(0x2288); if (!c || !r) return 0;
  for (u32 i = 0; i < 0x258; i += 4) D(c + i) = 0;
  viewctx_ctor(c); Q(c) = (u64)main_ctx_vt; rtset_ctor(r);
  link_shared(r, shared); link_history(r, history); link_display(r, Q(d + 0xc8)); link_back(r, Q(d + 0xd0));
  Q(c + 0x238) = r; Q(c + 8) = r; S.ctx_version = D(c + 0xcc) = D(d + 0xa8);
  return c;
}
static int make_ctx(u64 main) {
  u64 d = g_Display, mgr = g_RtMgr; if (!d || !mgr) VERR(VE_NODISPLAY);
  for (int i = 0; i < 12; i++) S.cfg[i] = 0;
  display_cfg(d, S.cfg);
  u64 a = Q(mgr + 0xa8), lo = Q(a + 0x88), hi = lo + Q(a + 0x90), need, x, y;
  S.ar_size = hi - lo; S.ar_free = Q(a + 0xb0) - Q(a + 0xa8); need = S.ar_size - S.ar_free;
  x = set_low(Q(d + 0xc0), lo, hi); y = set_low(Q(main + 0x248), lo, hi);
  if (x != ~0ull && y != ~0ull && y > x && y - x < need) need = y - x;
  need += need / 16; S.ar_need = need;
  S.vstage = V_HISTORY; u64 h = 0;
  if (S.ar_free >= need) { u32 cfg[12]; for (int i = 0; i < 12; i++) cfg[i] = S.cfg[i]; h = history_create(mgr, cfg); }
  S.own_history = h != 0;
  S.vstage = V_LINK; u64 c = new_ctx(Q(d + 0xb8), h ? h : Q(d + 0xc0)); if (!c) VERR(VE_ALLOC);
  S.ctx2 = c; S.vstage = V_READY;
  return 1;
}
/* made as the game makes its own (0xa521a0); the first three fields are the part that all upscalers share */
static void look_for_memory(void) {                             /* only looks: where could the memory for a second upscaler come from */
  u64 p = 0, n = 0, a = Q(g_RtMgr + 0xa8), at = Q(a + 0x88) + Q(a + 0xa8), end = Q(a + 0x88) + Q(a + 0xb0), run = 0, next = ~0ull;
  if (dmem_available(0, dmem_size(), 0x10000, &p, &n) >= 0) S.dm_free = n;
  for (int i = 0; at < end && i < 20000; i++) {
    u64 q[16]; for (int k = 0; k < 16; k++) ((volatile u64 *)q)[k] = 0;
    if (vm_query(at, 0, q, 0x48) < 0 || q[1] <= at) break;
    u64 off = q[2] + (at - q[0]), len = (q[1] < end ? q[1] : end) - at;
    if (off == next) run += len; else { run = len; S.runs++; }
    next = off + len; at += len;
    if (run > S.run_best) { S.run_best = run; S.run_at = at - run; S.run_prot = (u32)q[3]; S.run_type = (u32)(q[3] >> 32); }
  }
}
static u64 make_upscaler(u32 width) {
  u64 a = S.sr1, phys = 0, n = Q(a + 0x28); S.sr_need = n;
  if (!Q(a) || !Q(a + 0x18) || !n || n >> 31) { S.sr_error = SE_SIZE; return 0; }
  S.sr_step = SR_TRY;                                            /* the game stops itself when this memory is missing: try it first */
  if (dmem_alloc((n + 0x1fffff) & ~0x1fffffull, 0x200000, 0xc, &phys) < 0) { S.sr_error = SE_MEMORY; if (!S.runs) look_for_memory(); return 0; }
  dmem_release(phys, (n + 0x1fffff) & ~0x1fffffull);
  S.sr_step = SR_OBJECT; u64 o = engine_alloc(0x88); if (!o) { S.sr_error = SE_ALLOC; return 0; }
  for (u32 i = 0; i < 0x88; i += 4) D(o + i) = i < 0x18 || (i >= 0x30 && i < 0x50) ? D(a + i) : 0;
  S.sr_step = SR_BUFFER; buffer_ctor(o + 0x60); buffer_make(o + 0x60, 0x1e, 0x80, 1, 2, 0, 0);
  S.sr_step = SR_CONTEXT; u8 b = B(&g_Break); B(&g_Break) = 0;   /* no stop on an error: it is looked at here */
  upscaler_context(o, width, 0x870); B(&g_Break) = b;
  if (!Q(o + 0x18)) { S.sr_error = SE_CONTEXT; return 0; }
  S.sr_from = a; S.sr_step = SR_DONE;
  return o;
}
/* Each half in pictures half as wide as the game's, which is what a half of the screen needs: both views together then cost about
 * as much as one. The engine draws views of other sizes already (the archstone menu). 1 = ready, 0 = not yet, -1 = not possible */
static int make_half(void) {
  u64 d = g_Display, mgr = g_RtMgr; if (!d || !mgr) return 0;
  u32 cfg[12], c[12]; for (int i = 0; i < 12; i++) cfg[i] = 0;
  display_cfg(d, cfg); for (int i = 0; i < 12; i++) S.cfg[i] = cfg[i];
  cfg[1] = cfg[1] / 2; cfg[3] = cfg[3] / 2;
  u64 a = Q(mgr + 0xa8), h1, h2, sh, x = Q(a + 0xa8), end = Q(a + 0xb0);
  S.ar_size = Q(a + 0x90); S.ar_free = end - x;
  if (B((u64)cfg + 0x2c)) {                                      /* this graphics mode goes through the console's upscaler */
    if (!S.sr1) { if (++S.half_waits < 120) return 0; S.half_error = HE_NOPSSR; return -1; }
    S.half_step = H_PSSR; u64 s1 = make_upscaler(cfg[3]), s2 = s1 ? make_upscaler(cfg[3]) : 0;
    if (s1 && s2) { S.hsr[0] = s1; S.hsr[1] = s2; }
    else { S.half_taa = 1; B((u64)cfg + 0x2c) = 0; S.half_sr_error = S.sr_error; S.sr_error = 0; }
  }
  if (S.ar_free < 256ull << 20) { S.half_error = HE_MEMORY; return -1; }      /* a full-wide set takes 219 MB */
  #define CFG() for (int i = 0; i < 12; i++) c[i] = cfg[i]
  S.half_step = H_SHARED;   CFG(); sh = shared_create(mgr, c);
  S.half_step = H_HISTORY1; CFG(); h1 = history_create(mgr, c); S.half_need = Q(a + 0xa8) - x;
  if (Q(a + 0xb0) - Q(a + 0xa8) < S.half_need + S.half_need / 16) { S.half_error = HE_MEMORY; return -1; }
  S.half_step = H_HISTORY2; CFG(); h2 = history_create(mgr, c);
  if (!sh || !h1 || !h2) { S.half_error = HE_SETS; return -1; }
  S.half_step = H_CTX; u64 c1 = new_ctx(sh, h1), c2 = new_ctx(sh, h2); if (!c1 || !c2) { S.half_error = HE_ALLOC; return -1; }
  S.half_w = cfg[1]; S.hctx[1] = c2; S.hctx[0] = c1; S.half_step = H_DONE;
  return 1;
}
static void to_engine(float *o, const float *v) { for (int i = 0; i < 3; i++) o[i] = v[0] * G(3 * i) + v[1] * G(3 * i + 1) + v[2] * G(3 * i + 2); }
static void cross(float *o, const float *a, const float *b) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void getv(float *o, u64 p) { for (int i = 0; i < 3; i++) o[i] = F(p + 4 * i); }
static void putv(u64 p, const float *v) { for (int i = 0; i < 3; i++) F(p + 4 * i) = v[i]; }
static void forward_of(float *f, float yaw, float pitch) { float c = m_cosf(pitch); f[1] = K(K_ZERO) - m_sinf(pitch); f[0] = m_sinf(yaw) * c; f[2] = m_cosf(yaw) * c; }

/* the character code counts both angles from the opposite direction: forward is -z there */
static void steer(void) {
  float y = S.cam_yaw + K(K_PI); if (y > K(K_PI)) y = y - K(K_TWOPI);
  S.man_yaw = y; S.man_pitch = K(K_ZERO) - S.cam_pitch;
}
/* from player 2's head (t) to where the camera would like to be (way), walls not counted */
static void camera_way(float *t, float *way, const float *f) {
  float m[12]; chr_world(m, S.p2); t[0] = m[3]; t[1] = m[7] + K(K_HEIGHT); t[2] = m[11];
  for (int i = 0; i < 3; i++) way[i] = K(K_ZERO) - f[i] * S.cam_dist;
  if (way[1] < K(K_FLOOR) - K(K_HEIGHT)) way[1] = K(K_FLOOR) - K(K_HEIGHT);
}
__attribute__((used)) void camera_walls(u64 c) {
  if (S.magic != ST_MAGIC || !S.p2 || !S.cam_ready) return;
  u64 w = Q(c + 0x10); if (!w || !Q(w + 8)) return;
  float f[3], t[4], way[4], at[4], n[4], part = K(K_ONE);
  forward_of(f, S.cam_yaw, S.cam_pitch); camera_way(t, way, f); t[3] = K(K_ONE); way[3] = K(K_ZERO);
  S.cam_radius = F(c + 0x70); S.cast_filter = D(c + 0x78); S.casts++; S.cast_age = 0;
  if (!(ball_cast(w, S.cast_filter, t, way, at, n, S.cam_radius, &part, 1) & 1)) { S.cam_hit = K(K_ONE); return; }
  if (!(part > K(K_ZERO))) part = K(K_ZERO);
  if (part > K(K_ONE)) part = K(K_ONE);
  S.cam_hit = part; S.cast_hits++; if (part < S.cam_least) S.cam_least = part;
}
/* an orbit camera behind player 2; v1 = player 1's view (already placed), v2 = a copy of it to be moved */
static void place_camera(u64 v1, u64 v2) {
  float r1[3], u1[3], b1[3], x[3], g[3], f[3], e[3], way[3], up[3], t[3], pos[3];
  getv(r1, v1 + 0x48); getv(u1, v1 + 0x54); getv(b1, v1 + 0x60);
  cross(x, u1, b1); S.det = dot(x, r1);
  for (int i = 0; i < 3; i++) g[i] = K(K_ZERO) - (b1[0] * G(i) + b1[1] * G(3 + i) + b1[2] * G(6 + i));   /* player 1's direction, game axes */
  u64 m1 = S.p1 ? Q(S.p1 + 0x40) : 0;
  if (m1) { S.p1_yaw = F(m1 + 0x64); S.p1_pitch = F(m1 + 0x60); forward_of(f, S.p1_yaw, K(K_ZERO)); S.match = K(K_ZERO) - (f[0] * g[0] + f[2] * g[2]); }
  if (!S.cam_ready) { S.cam_yaw = m_atan2f(g[0], g[2]); S.cam_pitch = K(K_PIT0); S.cam_dist = K(K_DIST0); S.cam_hit = S.cam_frac = K(K_ONE); steer(); S.cam_ready = 1; }
  forward_of(f, S.cam_yaw, S.cam_pitch);
  camera_way(t, way, f);
  float hit = S.cam_hit, least = K(K_NEAR) / S.cam_dist, part = S.cam_frac;   /* in at once, back out slowly */
  if (hit < least) hit = least;
  S.cam_frac = part = hit < part ? hit : part + (hit - part) * K(K_EASE);
  for (int i = 0; i < 3; i++) pos[i] = t[i] + way[i] * part;
  for (int i = 0; i < 3; i++) { S.cam_pos[i] = pos[i]; S.p1_cam[i] = F(v1 + 0x6c + 4 * i); x[i] = pos[i] - G(9 + i); }
  to_engine(e, x); putv(v2 + 0x6c, e);
  to_engine(e, f); for (int i = 0; i < 3; i++) b1[i] = K(K_ZERO) - e[i];
  putv(v2 + 0x60, b1);
  { float s = m_sinf(S.cam_pitch), c = m_cosf(S.cam_pitch); g[0] = m_sinf(S.cam_yaw) * s; g[1] = c; g[2] = m_cosf(S.cam_yaw) * s; }
  to_engine(up, g); putv(v2 + 0x54, up);
  cross(x, up, b1); if (S.det < K(K_ZERO)) for (int i = 0; i < 3; i++) x[i] = K(K_ZERO) - x[i];
  putv(v2 + 0x48, x);
}
/* half as wide a view */
static void half_projection(u64 v) { F(v + 0x78) = F(v + 0x78) * K(K_TWO); }
__attribute__((used)) void split_view(u64 world, u64 v1) {
  u64 post = Q(world + 0xa15608), fr = Q(world + 0xa19120), sc = Q(world + 0xa19128), c1 = Q(world + 0xa190f0);
  post_apply(post, v1, 0, 6);
  if (S.magic != ST_MAGIC || !S.split_on || !S.p1 || !S.p2 || S.verror || !fr || !sc || !c1 || B(c1 + 0x250)) { S.cam_ready = 0; return; }
  int half = !S.full_width && !S.half_error;
  if (half && !S.hctx[0]) { int r = make_half(); if (!r) return; half = r > 0; }
  if (!half && !S.ctx2 && !make_ctx(c1)) return;
  if (D(g_Display + 0xa8) != S.ctx_version) { S.verror = VE_MODE; S.cam_ready = 0; return; }   /* the picture size was changed */
  S.ctx1 = c1;
  if (!half && S.sr1 && !S.sr2 && !S.sr_error) S.sr2 = make_upscaler(0xf00);
  int fresh = !S.cam_ready || S.vframes == 0 || S.was_half != half, own = half || S.own_history;
  u64 a1 = half ? S.hctx[0] : c1, a2 = half ? S.hctx[1] : S.ctx2; S.was_half = half;
  if (half) {                                                    /* player 1's view moves to its own half-wide pictures too */
    Q(v1 + 0x30) = a1; Q(v1 + 0x38) = Q(a1 + 0xe8); S.half_frames++;
    B(c1 + 0xc0) = B(c1 + 0xc0) & ~1; B(Q(c1 + 0xf0) + 0x54) = B(Q(a1 + 0xf0) + 0x54);
    if (fresh) B(a1 + 0xc0) = B(a1 + 0xc0) & ~1;
  } else S.full_frames++;
  if (fresh && own) B(a2 + 0xc0) = B(a2 + 0xc0) & ~1;   /* its last picture is old */
  u64 name[4]; name[0] = (u64)str_MainCamera; name[1] = 10; name[2] = 0; name[3] = 0;
  S.vstage = V_ADD; u64 v2 = add_view(fr, sc, a2, name); name_free(name);
  for (u32 i = 0x40; i < 0xcc; i += 4) D(v2 + i) = D(v1 + i);
  B(v2 + 0xcc) = B(v1 + 0xcc);
  S.vstage = V_CAM; place_camera(v1, v2);
  for (int i = 0; i < 16; i++) S.proj[i] = F(v1 + 0x78 + 4 * i);
  half_projection(v1); half_projection(v2);
  D(v1 + 0xd0) = D(v1 + 0xd0) | 4; D(v2 + 0xd0) = 4;             /* a flag that only means "not straight to the screen" */
  S.vstage = V_POST; post_apply(post, v2, 0, 6);
  if (fresh || !own) { B(v1 + 0x3c2) = 1; B(v2 + 0x3c2) = 1; } else B(v2 + 0x3c2) = B(v1 + 0x3c2);
  S.vframes++; S.vstage = V_DONE;
}
static int is_left(u64 c) { return c && (c == S.ctx1 || c == S.hctx[0]); }
static int is_right(u64 c) { return c && (c == S.ctx2 || c == S.hctx[1]); }
__attribute__((used)) void half_viewport(u64 g, u64 v) {
  if (S.magic != ST_MAGIC || !v || !(D(v + 0xd0) & 4)) return;
  u64 c = Q(v + 0x30); int right = is_right(c); if (!right && !is_left(c)) return;
  int w = D(g + 0xb0), h = D(g + 0xb4); S.blits[right]++;
  set_viewport(g, right ? w / 2 : 0, 0, right ? w : w / 2, h);     /* edges, not a size (test 5 gave the right half no width) */
}
__attribute__((used)) int second_view(u64 rc) {
  u64 v = Q(rc + 0x20); return S.magic == ST_MAGIC && v && is_right(Q(v + 0x30));
}
__attribute__((used)) int scene_view(u64 rc) { int two = second_view(rc); if (two) S.scene_skip++; else S.scene_first++; return two; }
/* -1 = as in the game, 0 = with damage, 1 = without */
__attribute__((used)) int hit_player2(u64 who, u64 by, u64 blow) {
  if (S.magic != ST_MAGIC || who != S.p2 || B(blow + 0x158)) return -1;
  if (by && by == S.p1) { S.hits_friend++; return 1; }
  S.hits_taken++; return 0;
}
__attribute__((used)) u64 pick_upscaler(u64 sr, u64 rc) {
  if (S.magic != ST_MAGIC) return sr;
  u64 v = Q(rc + 0x20), c = v ? Q(v + 0x30) : 0; int two = is_right(c); S.sr_uses[two]++;
  if (!two) S.sr1 = sr;
  u64 own = !c ? 0 : c == S.hctx[0] ? S.hsr[0] : c == S.hctx[1] ? S.hsr[1] : two ? S.sr2 : 0;
  return own && S.sr_from == sr ? own : sr;
}
__attribute__((used)) int taa_view(u64 rc) {
  u64 v = Q(rc + 0x20), c = v ? Q(v + 0x30) : 0;
  return S.magic == ST_MAGIC && S.half_taa && c && (c == S.hctx[0] || c == S.hctx[1]);
}
__attribute__((used)) u64 bias_upscaler(u64 sr, u32 w) {
  return S.magic == ST_MAGIC && S.hsr[0] && w == S.half_w && S.sr_from == sr ? S.hsr[0] : sr;
}
__attribute__((used)) int lod_view(u64 rc) {
  S.lod_cam = 0;
  if (second_view(rc)) { S.lod_skip++; return 1; }
  u64 v = Q(rc + 0x20), f = Q(rc + 0x10);
  if (S.magic != ST_MAGIC || !v || !f || !(D(v + 0xd0) & 4) || !is_left(Q(v + 0x30))) return 0;
  for (u64 p = Q(f + 0x28), e = Q(f + 0x30); p < e; p += 8) { u64 w = Q(p); if (!w || !is_right(Q(w + 0x30)) || Q(w + 0x28) != Q(v + 0x28)) continue;
    u64 d = Q(w + 0xe8); if (d && Q(d + 0xdc8)) { S.lod_cam = Q(d + 0xdc8); S.lod_both++; } break; }
  return 0;
}
__attribute__((used)) void relief_queued(u64 slot) { if (S.magic == ST_MAGIC) { S.relief_job = Q(slot); S.relief_first++; } }
__attribute__((used)) void relief_again(u64 tess, u64 rc) {
  if (S.magic != ST_MAGIC || S.relief_off || !tess || !(D(Q(rc + 0x20) + 0xd0) & 4)) return;
  u64 v = Q(rc + 0x20), lists = Q(rc + 0x80); if (!lists || B(Q(rc + 0x68) + 0x968) != 1) return;
  u64 list = lists + 0x768; u32 n = (u32)((Q(list + 8) - Q(list)) >> 4);
  if (!second_view(rc)) { S.relief_n[0] = n; S.relief_async = B(Q(rc + 0x68) + 0x969); return; }
  S.relief_n[1] = n; if (!n) return;
  S.relief_step = R_WAIT;                                        /* the first cut is written down by another thread, with the same object */
  u64 j = S.relief_job; S.relief_job = 0; if (j) job_wait(g_Jobs, j, 0, 0, 1);
  u64 old[5], keep[4]; for (int i = 0; i < 3; i++) old[i] = Q(tess + 8 * i);
  old[3] = Q(tess + 0x90); old[4] = Q(tess + 0x98); u32 pass = D(rc + 0x138);
  keep[0] = Q(rc + 0xb0); keep[1] = Q(rc + 0xc8); keep[2] = Q(rc + 0xd0); keep[3] = Q(rc + 0xf8);
  S.relief_step = R_VIEW;      relief_view(tess, rc, v);
  S.relief_step = R_CONSTANTS; relief_constants(rc);             /* waits for player 1's half to be drawn, then replaces the camera */
  S.relief_step = R_CUT;       relief_cut(tess, rc, Q(rc), list, 1);
  for (int i = 0; i < 2; i++) Q(tess + 8 * i) = old[i];
  Q(tess + 0x10) = old[2]; Q(tess + 0x90) = old[3]; Q(tess + 0x98) = old[4]; D(rc + 0x138) = pass;
  Q(rc + 0xb0) = keep[0]; Q(rc + 0xc8) = keep[1]; Q(rc + 0xd0) = keep[2]; Q(rc + 0xf8) = keep[3];
  S.relief_again++; S.relief_step = R_DONE;
}
static void turn_camera(void) {
  union { u64 q; float f[2]; } s; s.q = pad_stick(S.pad, 0x12, 0x13);
  float y = S.cam_yaw + s.f[0] * K(K_YAWSPD) * S.dt, p = S.cam_pitch - s.f[1] * K(K_PITSPD) * S.dt;
  if (y > K(K_PI)) y = y - K(K_TWOPI);
  if (y < K(K_ZERO) - K(K_PI)) y = y + K(K_TWOPI);
  if (p < K(K_PITMIN)) p = K(K_PITMIN);
  if (p > K(K_PITMAX)) p = K(K_PITMAX);
  S.cam_yaw = y; S.cam_pitch = p; steer();
}
static void copy(u64 d, u64 s, u32 n) { for (u32 i = 0; i < n; i += 4) D(d + i) = D(s + i); }

static void open_second_pad(void) {
  u64 m = g_EnginePads; if (!m) return;
  S.engine_pad2 = Q(m + 0x1b0);
  if (S.engine_pad2 || S.frames % 120) return;     /* looked at every 2 s: player 2 may sign in later */
  int first = -1, ids[4] = {-1, -1, -1, -1};
  if (user_initial(&first) || user_list(ids)) return;
  for (int i = 0; i < 4; i++) S.users[i] = ids[i];
  for (int i = 0; i < 4; i++) if (ids[i] >= 0 && ids[i] != first) {
    S.stage = S_OPEN_PAD;
    u64 o = engine_alloc(0xd00); if (!o) return;
    engine_pad_ctor(o, ids[i]);
    Q(m + 0x1b0) = o; S.engine_pad2 = o; S.stage = S_OPEN_PAD_DONE;
    return;
  }
}
static int make_pad(void) {
  u64 pm = g_PadMan;
  if (S.pad) return 1;
  if (!pm || !S.engine_pad2) return 0;
  S.stage = S_PAD_ALLOC; u64 p = game_alloc(0x20, g_Heap); if (!p) return 0;
  S.stage = S_PAD_CTOR; pad_ctor(p, 1);
  u64 dev = Q(p + 8); if (!dev) return 0;
  S.stage = S_PAD_BIND; B(dev + 0x310) = 1; paddev_acquire(dev);
  for (int i = 0; i < 4; i++) pad_set_map(p, i, Q(pm + 0x18 + 8 * i));
  S.pad = p; S.stage = S_PAD_DONE;
  return 1;
}
static int p2_listed(u64 man) {
  for (u64 p = Q(man + 0x220), e = Q(man + 0x228); p < e; p += 8) if (Q(p) == S.p2) return 1;
  return 0;
}
static void forget(void) { S.manip = 0; S.p2 = 0; if (S.slot >= 0) slot_release(S.slot); S.slot = -1; }
static void p1_position(u64 p1, float *v) {
  union { v128 q; float f[4]; } u; u.q = ctrl_pos(Q(p1 + 0x38));
  for (int i = 0; i < 3; i++) v[i] = u.f[i];
  v[3] = S.one;
}
static void stats(u64 from, u64 to) { copy(to + 0x710, from + 0x710, 0x1c); }   /* health, magic, stamina and maxima */

static void spawn(u64 man, u64 p1, u64 step) {
  volatile u16 model[6]; model[0] = 'c'; for (int i = 1; i < 5; i++) model[i] = '0'; model[5] = 0;
  u64 gm = g_GameData, map = Q(step + 0x70), src = gm ? Q(gm + 0x10) : 0;
  u32 equip[0xb4 / 4 + 3]; u64 str[8] = {0}; float pos[4], rot[4] = {0, 0, 0, 0};
  if (!map || !src) { S.error = E_NO_P1; return; }
  S.stage = S_SLOT; int i = slot_free(); if (i < 0) { S.error = E_NO_SLOT; return; }
  slot_mark(i); S.slot = i;
  u64 gd = slot_data(i); if (!gd) { S.error = E_NO_DATA; slot_release(i); S.slot = -1; return; }
  int no = 2; while (data_by_no(no) && no < 64) no++;
  S.player_no = no; S.stage = S_DATA;
  copy(gd + 0x10, src + 0x10, 0x120);              /* level, stats, name: the block the save file also copies */
  copy(gd + 0x520, src + 0x520, 0xa0);             /* face and body */
  D(gd + 0x10) = no; D(gd + 0x94) = 1;             /* 1 = white (co-op) phantom */
  S.stage = S_EQUIP; equip_pack(src, equip); equip[0] = no; equip_unpack(gd, equip);
  chrtype_apply(gd + 0x130, B(gd + 0xba), 1);
  S.stage = S_NAME_STR; wstr_make(str, (const u16 *)model);
  S.stage = S_CREATE; u64 c = chr_create_net(man, str, no, 1, 0);
  if (!c) { S.error = E_CREATE_NULL; slot_release(i); S.slot = -1; return; }
  S.manip = Q(c + 0x40); S.p2 = c;
  S.stage = S_PLACE_STEP;
  ((void (*)(u64, u64, u64, u64))VT(c, 0x68))(c, world_arg(), Q(map + 0xe8), Q(map + 0xf0));
  p1_position(p1, pos); stats(p1, c);
  S.stage = S_PLACE_POS; chr_place(c, pos, rot);
  S.fix_left = 300; S.age = 0; S.first_read = S.still = S.still_most = 0; S.pad_before = S.pad_calls; S.spawns++; S.error = 0; S.stage = S_SPAWNED;
}

__attribute__((used)) void frame(u64 step) {
  if (S.magic != ST_MAGIC) return;
  S.frames++;
  u64 man = g_ChrMan; if (!man) return;
  u64 p1 = Q(man + 0x258); S.p1 = p1;
  if (S.p2 && !p2_listed(man)) { forget(); S.lost++; S.stage = S_GONE; }   /* the game deleted it (area change) */
  open_second_pad();
  if (!S.engine_pad2) return;
  if (!make_pad()) { S.error = E_NO_PAD; return; }
  pad_update(S.pad, S.dt);
  { u64 dev = Q(S.pad + 8); for (int i = 0; i < 4; i++) ((volatile u32 *)S.sticks)[i] = D(dev + 0x328 + 4 * i); }
  if (S.cam_ready) turn_camera();
  if (S.cast_age++ > 30) S.cam_hit = K(K_ONE);                             /* the game's camera step is not running */
  u32 b = D(S.engine_pad2 + 8), hit = b & ~S.prev_buttons; S.prev_buttons = S.buttons = b;
  if (p1) { S.p1_hp = D(p1 + 0x710); p1_position(p1, S.p1_pos); }
  if (S.p2) {
    S.age++; S.p2_hp = D(S.p2 + 0x710); S.p2_maxhp = D(S.p2 + 0x718); p1_position(S.p2, S.p2_pos);
    if (S.pad_calls != S.pad_before && !S.first_read) S.first_read = S.age;
    S.p2_step = D(S.p2 + 0xc); S.p2_flags = D(S.p2 + 0x57e); S.p2_ctrl = B(Q(S.p2 + 0x38) + 0xf0);
    { float x = S.p2_pos[0] - S.last_pos[0], z = S.p2_pos[2] - S.last_pos[2], a = S.sticks[2], c = S.sticks[3];      /* pushed and not moving */
      if (a * a + c * c > K(K_HALF) * K(K_HALF) && x * x + z * z < *(volatile float *)&S.k_still) { if (++S.still > S.still_most) S.still_most = S.still; } else S.still = 0;
      for (int i = 0; i < 3; i++) S.last_pos[i] = S.p2_pos[i]; }
    if (S.fix_left > 0) { S.fix_left--; if (S.p2_hp <= 0 && p1 && S.p1_hp > 0) stats(p1, S.p2); }
  }
  if (!(hit & 0x100000) || !p1 || S.p1_hp <= 0) return;                    /* touchpad press on controller 2 */
  if (S.p2 && (b & 0x300) == 0x300) { S.relief_off = !S.relief_off; return; }   /* L2 + R2 + touchpad: as before this fix, to compare */
  if (S.p2 && (b & 0x100)) { S.split_on = !S.split_on; return; }           /* L2 + touchpad: one picture or two */
  if (S.p2 && (b & 0x200)) { S.full_width = !S.full_width; return; }       /* R2 + touchpad: half-wide pictures (fast) or full-wide ones */
  if (!S.p2) { spawn(man, p1, step); return; }
  if ((b & 0x400) || S.p2_hp <= 0) {                                       /* L1 + touchpad: leave (as an online player) */
    u64 c = S.p2; S.manip = 0; S.stage = S_REMOVE; chr_remove(man, c); forget(); S.removes++; S.stage = S_REMOVE_DONE;
    return;
  }
  float pos[4], rot[4] = {0, 0, 0, 0}; p1_position(p1, pos);
  S.stage = S_WARP; chr_place(S.p2, pos, rot); S.stage = S_WARP_DONE;
}

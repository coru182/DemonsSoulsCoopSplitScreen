/* Shared by the in-game routine and the payload. Lives in the unused end of the last writable page (variables end at 0x33717c1). */
#pragma once
#include <stdint.h>
#define ST_RVA    0x3371800u
#define ST_MAGIC  0x32504f43u          /* "COP2" */
#define CAVE_RVA  0x1e78500u
#define CAVE_MAX  (0x1e7c000u - CAVE_RVA)
enum { S_IDLE=0, S_PAD_ALLOC=10, S_PAD_CTOR, S_PAD_BIND, S_PAD_DONE,
       S_SLOT=20, S_DATA, S_EQUIP, S_NAME_STR, S_CREATE, S_PLACE_STEP, S_PLACE_POS, S_SPAWNED,
       S_WARP=40, S_WARP_DONE, S_REMOVE, S_REMOVE_DONE, S_GONE, S_OPEN_PAD=50, S_OPEN_PAD_DONE };
enum { E_NONE=0, E_NO_P1, E_NO_SLOT, E_NO_DATA, E_CREATE_NULL, E_NO_PAD };
struct state {
  uint32_t magic, frames;              /* frames: hook runs; proves that the hook is alive */
  volatile uint32_t stage, error;      /* last step started (before calling into the game) */
  uint64_t p1, p2, manip, pad;         /* pad: our second game pad */
  uint64_t engine_pad2;                /* engine pad of the second signed-in user, 0 = none */
  int32_t  slot, player_no;
  uint32_t prev_buttons, buttons;      /* ScePad bits of controller 2 */
  uint32_t spawns, removes, lost, pad_calls;
  int32_t  p1_hp, p2_hp, p2_maxhp, fix_left;
  float    p1_pos[4], p2_pos[4];
  uint32_t users[4];
  uint32_t age, present;
  float    dt, one;                    /* constants: the code pages are execute-only, so they live here */
  float    sticks[4];                  /* what the game's second pad object reads */
  /* split screen */
  uint32_t split_on, full_width;       /* wanted by the players: 1 = split; 1 = each half drawn as wide as the screen and squeezed (slow, sharper) */
  uint32_t vstage, verror, vframes;    /* last step of the view code, why it is off, pictures drawn in two halves */
  uint32_t blits[2];                   /* halves put on the screen: left, right */
  uint32_t own_history;                /* 1 = player 2 has its own history pictures, 0 = shares player 1's (history off) */
  uint64_t ctx1, ctx2;                 /* view contexts of the two players */
  uint32_t ctx_version, last_vframe, cam_ready; float p1_pitch;
  uint64_t ar_size, ar_free, ar_need;  /* the game's memory for history pictures */
  uint32_t cfg[12];                    /* the game's picture sizes */
  float    man_yaw, man_pitch;         /* what the character code gets, read by hook_getpad */
  float    cam_dist, match, p1_yaw, det, cam_yaw, cam_pitch;
  float    cam_pos[4], p1_cam[4], proj[16];
  float    k[16];
  uint64_t lod_cam;                    /* player 2's camera while the detail of player 1's view is chosen, else 0; read by hook_near */
  uint32_t lod_both, lod_skip;         /* pictures where both cameras counted, where the second pass was left out */
  uint64_t sr1, sr2, sr_need, sr_from;/* the game's upscaler, player 2's own, the memory one takes */
  uint32_t sr_step, sr_error;          /* last step of making it, why there is none */
  uint32_t sr_uses[2];                 /* pictures upscaled by each */
  /* each half drawn in pictures half as wide */
  uint64_t hctx[2], hsr[2];            /* view context and upscaler of each player */
  uint32_t half_step, half_error, half_waits, half_taa;   /* half_taa: the console's upscaler refused this size, the game's own smoothing is used */
  uint32_t half_w, was_half, half_frames, full_frames;
  uint64_t half_need; uint32_t half_sr_error, runs;
  uint64_t dm_free, run_best, run_at; uint32_t run_type, run_prot;   /* largest free piece of memory; longest piece in a row behind the history memory */
  /* walls: player 2's camera is kept in front of them, with the game's own test, where the game does it for player 1's camera */
  float    cam_hit, cam_frac, cam_radius, cam_least;   /* free part of the way from player 2's head to the camera (1 = all), the part in use, the size of the ball sent along it, the smallest part so far */
  uint32_t casts, cast_hits, cast_age, cast_filter;
  /* surfaces with relief (ground, rocks): cut again for player 2's camera */
  uint64_t relief_job;                 /* the game's job for the first cut of this picture */
  uint32_t relief_off, relief_step, relief_first, relief_again;   /* pictures with the first cut, with the second */
  uint32_t relief_n[2], relief_async;               /* surfaces in each player's view */
  /* places with enemies */
  uint32_t scene_first, scene_skip;    /* collisions of particles with the scene: ordered for player 1's view, left out for player 2's */
  uint32_t hits_taken, hits_given, hits_friend, hits_blocked;   /* blows by enemies on player 2, by player 2 on enemies, between the players (no damage), on enemies with none because the game said so */
  uint32_t first_read, still, still_most, p2_step, p2_flags, p2_ctrl;   /* age at which the game first asked for player 2's pad; pictures with the stick pushed and no movement; the game's own state of the character */
  uint32_t pad_before; float last_pos[4], k_still;
};
enum { K_ZERO, K_ONE, K_PI, K_TWOPI, K_YAWSPD, K_PITSPD, K_PITMIN, K_PITMAX, K_HEIGHT, K_FLOOR, K_TWO, K_HALF, K_PIT0, K_DIST0, K_EASE, K_NEAR };
enum { R_WAIT=1, R_VIEW, R_CONSTANTS, R_CUT, R_DONE };
enum { V_IDLE=0, V_BASE=60, V_RTS, V_HISTORY, V_LINK, V_READY, V_ADD, V_CAM, V_POST, V_DONE };
enum { SR_TRY=1, SR_OBJECT, SR_BUFFER, SR_CONTEXT, SR_DONE };
enum { H_PSSR=1, H_SHARED, H_HISTORY1, H_HISTORY2, H_CTX, H_DONE };
enum { HE_NONE=0, HE_MEMORY, HE_SETS, HE_ALLOC, HE_NOPSSR };
enum { SE_NONE=0, SE_SIZE, SE_MEMORY, SE_ALLOC, SE_CONTEXT };
enum { VE_NONE=0, VE_MODE=1, VE_NODISPLAY, VE_ALLOC };

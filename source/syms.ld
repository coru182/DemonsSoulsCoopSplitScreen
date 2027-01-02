ST = 0x3371800; g_ChrMan = 0x27cf378; g_GameData = 0x27e6948; g_PadMan = 0x28311a8; g_Heap = 0x2e96290; g_EnginePads = 0x2f6fb28;
game_alloc = 0x111b0f0; engine_alloc = 0x80a330; pad_ctor = 0x6994d0; pad_set_map = 0x699ab0; pad_update = 0x699980;
paddev_acquire = 0x122e1a0; engine_pad_ctor = 0xb92cb0; user_initial = 0x1e73dc0; user_list = 0x1e75e90;
slot_free = 0x445a40; slot_mark = 0x445a90; slot_release = 0x445ac0; slot_data = 0x4458b0; data_by_no = 0x4458d0;
equip_pack = 0x455890; equip_unpack = 0x455ac0; chrtype_apply = 0x431830; wstr_make = 0x2913d0;
chr_create_net = 0x34e7f0; chr_remove = 0x34d260; chr_place = 0x329b90; ctrl_pos = 0x384260; world_arg = 0x747210;
session_active = 0x643a70; game_getpad = 0x69a980; memcpy = 0x1e73d00; memset = 0x1e73ce0;
pad_stick = 0x699b10; m_sinf = 0x1e74aa0; m_cosf = 0x1e75bd0; m_atan2f = 0x1e73cb0;
g_Display = 0x2f0a988; g_RtMgr = 0x2f0acf8; main_ctx_vt = 0x25ba060; str_MainCamera = 0x23d0766; g_ToEngine = 0x2727fcc;
post_apply = 0xbfdcc0; add_view = 0xa4f230; name_free = 0x7f4b90; viewctx_ctor = 0xa4f840; rtset_ctor = 0x91abd0;
link_shared = 0x91b930; link_history = 0x91b680; link_display = 0x91b640; link_back = 0x91b630; display_cfg = 0x90ab90;
history_create = 0x91d090; shared_create = 0x91d370; upscaler_rest = 0xa53707; game_bias = 0xa53730; set_viewport = 0x911e70; chr_world = 0x32a0e0; game_draw = 0x914510; game_lod = 0xab46f0; game_skin = 0xaabee0;
game_upscale = 0xa52eb0; upscaler_context = 0xa528c0; buffer_ctor = 0x9093a0; buffer_make = 0x909460; g_Break = 0x2727d10; cam_finish = 0x191130; ball_cast = 0xdf050;
g_Jobs = 0x2ee6550; relief_view = 0xa2b050; relief_constants = 0xa00a70; relief_cut = 0xa2b620; relief_ready = 0xa2bab0; job_wait = 0x8351b0; job_queue = 0xa04ed0;
dmem_alloc = 0x1e75e10; dmem_release = 0x1e75e20; dmem_available = 0x1e744d0; dmem_size = 0x1e744c0; vm_query = 0x1e74540;
game_base = 0; scene_collide = 0xa0e690; ours_rest = 0x3780c6; game_hit = 0x32c4e0; game_decide = 0x351020;
SECTIONS { . = 0x1e78500; .text : { *(.text.entry) *(.text.entry2) *(.text.entry3) *(.text.entry4) *(.text.entry5) *(.text.entry6) *(.text.entry7) *(.text.entry8) *(.text.entry9) *(.text.entry10) *(.text.entry11) *(.text.entry12) *(.text.entry13) *(.text.entry14) *(.text.entry15) *(.text.entry16) *(.text.entry17) *(.text.entry18) *(.text.entry19) *(.text.entry20) *(.text .text.*) } .rodata : { *(.rodata .rodata.*) }
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.llvm_addrsig) } }

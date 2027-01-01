/*
 * free_camera - always-free orbit camera + camera-relative movement for CV64_Recomp.exe
 *
 * How it works (all on the emulation thread, once per controller poll):
 *   - We inject a small MIPS stub into the game (the same one newer CV64 Recomp
 *     sources use; the 1.1 release exe does not install it): the JAL to guLookAtF
 *     inside figure_updateMatrices is redirected to the stub at 0x80600000, which
 *     replaces the eye position with the values at 0x80600500 when the flag at
 *     0x8060050C is set. The core's code cache is invalidated through the exe's
 *     own invalidate_r4300_cached_code().
 *   - We switch the exe's own camera patch off and drive the eye ourselves,
 *     orbiting the game's look-at point with yaw/pitch from the right stick, the
 *     mouse (F4 capture, as before) and D-pad left/right. The flag is cleared
 *     outside gameplay, in first person and while R-lock is held.
 *   - The game still moves the player relative to ITS camera, so we rotate the
 *     left stick by the angle between our camera and the game's camera.
 *
 * Symbol addresses (RVAs) are for CV64_Recomp.exe timestamp 6991EA52 and were
 * read from its PDB with modding/tools/pdbsyms.py.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <GL/gl.h>
#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "user32.lib")
#include "../../host/cv64_mod_api.h"
#include <vector>

/* --- exe internals (RVAs) --- */
static const uintptr_t RVA_CAMPATCH_CONFIG = 0x706D70;  /* CV64_CameraPatchConfig s_config  (+0 bool enabled) */
static const uintptr_t RVA_CAMPATCH_STATE  = 0x706DB0;  /* CV64_CameraState s_state */
static const uintptr_t RVA_CONTROLLERS     = 0x706F40;  /* CV64_Controller s_controllers[4] (cv64_controller.cpp) */
static const uintptr_t RVA_CAM_YAW_OFFSET  = 0x7284F4;  /* std::atomic<s32> s_camera_yaw_offset */
static const uintptr_t RVA_IN_GAMEPLAY     = 0x63043A;  /* std::atomic<bool> s_is_in_gameplay (false on title/menus/loading) */
static const uintptr_t RVA_GAME_STATE      = 0x7284FC;  /* std::atomic<CV64_GameState> s_game_state (3 = gameplay) */
static const uintptr_t RVA_G_DEV           = 0x7EEFC0;  /* struct device g_dev (r4300 core is its first member) */
static const uintptr_t RVA_INVALIDATE_CODE = 0x057440;  /* void invalidate_r4300_cached_code(r4300_core*, u32 addr, size_t size) */
static const int GAME_STATE_GAMEPLAY = 3;

/* CV64_CameraState field offsets */
static const size_t ST_POSITION = 0x2C;   /* Vec3f position (copied to the RDRAM stub each frame) */
static const size_t ST_IS_LOCKED = 0x5F;  /* bool is_locked */

/* CV64_Controller field offsets */
static const size_t CT_DPAD_RAW = 0x18;   /* u16 */
static const size_t CT_RIGHT_X = 0x0E;    /* s16, about -128..128 after deadzone */
static const size_t CT_RIGHT_Y = 0x10;
static const size_t CT_MOUSE_DX = 0x1C;   /* s32, already scaled by the exe's mouse sensitivity */
static const size_t CT_MOUSE_DY = 0x20;
static const size_t CT_MOUSE_CAPTURED = 0x28;

/* --- game RAM --- */
static const uint32_t ADDR_CAMERA_MGR = 0x80342230;   /* Module; +0x34 -> cameraMgr_data */
static const uint32_t CAMDATA_EYE = 0x18;             /* Vec3f camera_position */
static const uint32_t CAMDATA_AT = 0x24;              /* Vec3f camera look-at point */
static ULONGLONG s_camKick;   /* when a heavy hit landed (secret boss) */
static const uint32_t ADDR_HOOK_EYE = 0x80600500;     /* stub data: eye x,y,z */
static const uint32_t ADDR_HOOK_FLAG = 0x8060050C;    /* stub data: 1 = use our eye */
static const uint32_t ADDR_HOOK_STUB = 0x80600000;
static const uint32_t ADDR_CALL_SITE = 0x8000CE1C;    /* JAL guLookAtF (ROM 0xDA1C; the recomp source has 0x8000CA1C, missing the +0x400 load offset) */
static const uint32_t ADDR_SYS_CUTSCENE_FLAGS = 0x80389F00; /* sys.cutscene_flags, bit 0 = cutscene playing */
static const uint32_t ADDR_SYS_CURRENT_MENU = 0x80389EEE;   /* s16 sys.current_opened_menu, 0 = none */
static const uint32_t ADDR_PTR_PLAYER_DATA = 0x800D7AF8;    /* ptr_PlayerData, NULL outside gameplay */
static const uint32_t JAL_ORIGINAL = 0x0C0229B8;      /* JAL 0x8008A6E0 */
static const uint32_t JAL_TO_STUB = 0x0C180000;       /* JAL 0x80600000 */
static const uint32_t ADDR_IN_FIRST_PERSON = 0x8009B4B8;
static const uint32_t ADDR_R_LOCK_VIEW = 0x8009B4CC;

/* Eye and look-at override. guLookAtF(mf, xEye, yEye, zEye, xAt, yAt, zAt, ...):
 * a0 = mf, a1..a3 = eye, look-at in the caller's outgoing argument slots 0x10..0x18(sp). */
static const uint32_t STUB[] = {
    0x3C088060, /* LUI  t0, 0x8060                       */
    /* --- pose: write absolute bone angles from the list at 0xA00 (count, then
     *     { u32 address, s16 value, pad } entries), after the animation set them --- */
    0x8D090A00, /* LW   t1, 0xA00(t0)    ; count         */
    0x11200007, /* BEQ  t1, zero, done   */
    0x250A0A04, /* ADDIU t2, t0, 0xA04   ; entries       */
    0x8D4B0000, /* loop: LW t3, 0(t2)    ; address       */
    0x854C0004, /* LH   t4, 4(t2)        ; value         */
    0xA56C0000, /* SH   t4, 0(t3)        */
    0x2529FFFF, /* ADDIU t1, t1, -1      */
    0x1520FFFB, /* BNE  t1, zero, loop   */
    0x254A0008, /* ADDIU t2, t2, 8       */
    /* --- pin the player's height during the dodge (before the matrices) --- */
    0x8D090590, /* LW   t1, 0x590(t0)    ; root (0 = off) */
    0x11200003, /* BEQ  t1, zero, +3     */
    0x00000000,
    0x8D0A0594, /* LW   t2, 0x594(t0)    ; y (float bits) */
    0xAD2A0044, /* SW   t2, 0x44(t1)     ; root.pos.y */
    /* --- keep the body facing the aim (the game turns it toward the movement) --- */
    0x8D09059C, /* LW   t1, 0x59C(t0)    ; root (0 = off) */
    0x11200003, /* BEQ  t1, zero, +3     */
    0x00000000,
    0x850A0598, /* LH   t2, 0x598(t0)    ; yaw */
    0xA52A004E, /* SH   t2, 0x4E(t1)     ; root.angle.yaw */
    /* --- the drawn yaw the game copies into the root before building its matrix --- */
    0x8D0905A0, /* LW   t1, 0x5A0(t0)    ; &playerData drawn yaw (0 = off) */
    0x11200003, /* BEQ  t1, zero, +3     */
    0x00000000,
    0x00000000,
    0xA5200000, /* SH   zero, 0(t1)      ; cancel the backward twist */
    /* --- hip yaw: while the game faces the movement (walking back or sideways while
     * aiming), turn the hip bone so the drawn body faces the aim --- */
    0x8D0A05C0, /* LW   t2, 0x5C0(t0)    ; &hip.angle.axis (0 = off) */
    0x1140000B, /* BEQ  t2, zero, +11    */
    0x00000000,
    0x854C0000, /* LH   t4, 0(t2)        ; current value  */
    0x850D05C6, /* LH   t5, 0x5C6(t0)    ; last written   */
    0x158D0002, /* BNE  t4, t5, fresh    */
    0x00000000,
    0x850C05C8, /* LH   t4, 0x5C8(t0)    ; stale: saved base */
    0xA50C05C8, /* fresh: SH t4, 0x5C8(t0) */
    0x850B05C4, /* LH   t3, 0x5C4(t0)    ; delta          */
    0x018B6021, /* ADDU t4, t4, t3       */
    0xA54C0000, /* SH   t4, 0(t2)        */
    0xA50C05C6, /* SH   t4, 0x5C6(t0)    ; last written   */
    /* --- torso tilt: add a delta to one bone angle after the animation set it --- */
    0x8D0A0540, /* LW   t2, 0x540(t0)    ; &bone.angle.axis (0 = off) */
    0x1140000B, /* BEQ  t2, zero, cam                    */
    0x00000000,
    0x854C0000, /* LH   t4, 0(t2)        ; current value  */
    0x850D0546, /* LH   t5, 0x546(t0)    ; last written   */
    0x158D0002, /* BNE  t4, t5, fresh    ; animation refreshed it */
    0x00000000,
    0x850C0548, /* LH   t4, 0x548(t0)    ; stale: use saved base */
    0xA50C0548, /* fresh: SH t4, 0x548(t0) ; save base   */
    0x850B0544, /* LH   t3, 0x544(t0)    ; delta          */
    0x018B6021, /* ADDU t4, t4, t3                       */
    0xA54C0000, /* SH   t4, 0(t2)                        */
    0xA50C0546, /* SH   t4, 0x546(t0)    ; last written   */
    /* --- whip hit follows the aim pitch: the whip code writes the hit position
     *     itself (flag 0x20, the game's position update is skipped); raise or
     *     lower it along the reticle slope before the hit test of this frame --- */
    0x8D090560, /* LW   t1, 0x560(t0)    ; on             */
    0x1120001A, /* BEQ  t1, zero, skip                   */
    0x00000000,
    0x8D0A0564, /* LW   t2, 0x564(t0)    ; whip collider  */
    0xC5400040, /* LWC1 f0, 0x40(t2)     ; x              */
    0xC5420048, /* LWC1 f2, 0x48(t2)     ; z              */
    0xC5040568, /* LWC1 f4, 0x568(t0)    ; Cx             */
    0xC506056C, /* LWC1 f6, 0x56C(t0)    ; Cz             */
    0x46040001, /* SUB.S f0, f0, f4                      */
    0x46061081, /* SUB.S f2, f2, f6                      */
    0xC5040570, /* LWC1 f4, 0x570(t0)    ; Fx             */
    0xC5060574, /* LWC1 f6, 0x574(t0)    ; Fz             */
    0x46040002, /* MUL.S f0, f0, f4                      */
    0x46061082, /* MUL.S f2, f2, f6                      */
    0x46020000, /* ADD.S f0, f0, f2      ; distance ahead */
    0xC5040578, /* LWC1 f4, 0x578(t0)    ; slope          */
    0x46040002, /* MUL.S f0, f0, f4      ; height offset  */
    0xC5420044, /* LWC1 f2, 0x44(t2)     ; current y      */
    0xC504057C, /* LWC1 f4, 0x57C(t0)    ; last written   */
    0x46041032, /* C.EQ.S f2, f4                         */
    0x00000000,
    0x45000002, /* BC1F fresh            ; whip code rewrote it */
    0x00000000,
    0xC5020580, /* LWC1 f2, 0x580(t0)    ; stale: saved base */
    0xE5020580, /* fresh: SWC1 f2, 0x580(t0) ; base      */
    0x46001080, /* ADD.S f2, f2, f0                      */
    0xE5420044, /* SWC1 f2, 0x44(t2)                     */
    0xE502057C, /* SWC1 f2, 0x57C(t0)    ; last written   */
    /* --- camera collision: segment test with the game's own map collision
     *     (0x8001E0BC(start, vector, out, type list)) from the camera pivot to the
     *     eye; the mod reads the hit and pulls the camera in --- */
    0x8D0905D0, /* LW   t1, 0x5D0(t0)    ; on             */
    0x1120001C, /* BEQ  t1, zero, +27                    */
    0x00000000,
    0x27BDFFC0, /* ADDIU sp, sp, -0x40                   */
    0xAFBF0030, /* SW   ra, 0x30(sp)                     */
    0xAFA40020, /* SW   a0, 0x20(sp)                     */
    0xAFA50024, /* SW   a1, 0x24(sp)                     */
    0xAFA60028, /* SW   a2, 0x28(sp)                     */
    0xAFA7002C, /* SW   a3, 0x2C(sp)                     */
    0xAD0005F0, /* SW   zero, 0x5F0(t0)  ; out.flags     */
    0xAD0005F4, /* SW   zero, 0x5F4(t0)  ; out.triangle  */
    0x250405D4, /* ADDIU a0, t0, 0x5D4   ; start         */
    0x250505E0, /* ADDIU a1, t0, 0x5E0   ; vector        */
    0x250605F0, /* ADDIU a2, t0, 0x5F0   ; out           */
    0x3C070302, /* LUI  a3, 0x0302                       */
    0x34E70100, /* ORI  a3, a3, 0x0100   ; types 0,1,2,3 */
    0x3C198002, /* LUI  t9, 0x8002                       */
    0x2739E0BC, /* ADDIU t9, t9, 0xE0BC  ; 0x8001E0BC    */
    0x0320F809, /* JALR t9                               */
    0x00000000,
    0x3C088060, /* LUI  t0, 0x8060                       */
    0x8D090608, /* LW   t1, 0x608(t0)                    */
    0x25290001, /* ADDIU t1, t1, 1                       */
    0xAD090608, /* SW   t1, 0x608(t0)    ; result count  */
    0x8FBF0030, /* LW   ra, 0x30(sp)                     */
    0x8FA40020, /* LW   a0, 0x20(sp)                     */
    0x8FA50024, /* LW   a1, 0x24(sp)                     */
    0x8FA60028, /* LW   a2, 0x28(sp)                     */
    0x8FA7002C, /* LW   a3, 0x2C(sp)                     */
    0x27BD0040, /* ADDIU sp, sp, 0x40                    */
    /* skip: --- special effects: create one game effect when asked (0x620 = 1):
     *     createEffectObjectUnderEffectMgr(0x62C id, NULL, 0x624 flags) -> 0x628 --- */
    0x8D090620, /* LW   t1, 0x620(t0)    ; request       */
    0x11200018, /* BEQ  t1, zero, +24                    */
    0x00000000,
    0x27BDFFC0, /* ADDIU sp, sp, -0x40                   */
    0xAFBF0030, /* SW   ra, 0x30(sp)                     */
    0xAFA40020, /* SW   a0, 0x20(sp)                     */
    0xAFA50024, /* SW   a1, 0x24(sp)                     */
    0xAFA60028, /* SW   a2, 0x28(sp)                     */
    0xAFA7002C, /* SW   a3, 0x2C(sp)                     */
    0xAD000620, /* SW   zero, 0x620(t0)  ; consume       */
    0x8D04062C, /* LW   a0, 0x62C(t0)    ; effect id     */
    0x3C05800A, /* LUI  a1, 0x800A                       */
    0x8CA5B43C, /* LW   a1, -0x4BC4(a1)  ; common_camera_effects */
    0x8D060624, /* LW   a2, 0x624(t0)    ; flags         */
    0x3C198006, /* LUI  t9, 0x8006                       */
    0x2739AFA0, /* ADDIU t9, t9, 0xAFA0  ; 0x8005AFA0    */
    0x0320F809, /* JALR t9                               */
    0x00000000,
    0x3C088060, /* LUI  t0, 0x8060                       */
    0xAD020628, /* SW   v0, 0x628(t0)    ; result        */
    0x8FBF0030, /* LW   ra, 0x30(sp)                     */
    0x8FA40020, /* LW   a0, 0x20(sp)                     */
    0x8FA50024, /* LW   a1, 0x24(sp)                     */
    0x8FA60028, /* LW   a2, 0x28(sp)                     */
    0x8FA7002C, /* LW   a3, 0x2C(sp)                     */
    0x27BD0040, /* ADDIU sp, sp, 0x40                    */
    /* --- secret boss: create one enemy when asked (0x630 = 1): object_createAndSetChild(enemies, 0x20A8) -> 0x638, its placement = 0x634 --- */
    0x8D090630, 0x1120001B, 0x00000000, 0x27BDFFC0, 0xAFBF0030, 0xAFA40020, 0xAFA50024, 0xAFA60028,
    0xAFA7002C, 0xAD000630, 0x3C04800D, 0x8C845F10, 0x240520A8, 0x3C198000, 0x27391980, 0x0320F809,
    0x00000000, 0x3C088060, 0x10400004, 0xAD020638, 0x8D090634, 0xAC40006C, 0xAC490070, 0x8FBF0030,
    0x8FA40020, 0x8FA50024, 0x8FA60028, 0x8FA7002C, 0x27BD0040,
    /* --- camera override --- */
    0x8D09050C, /* LW   t1, 0x050C(t0)   ; enabled flag  */
    0x1120000A, /* BEQ  t1, $zero, +10   ; keep original */
    0x00000000, /* NOP                                    */
    0x8D050500, /* LW   a1, 0x0500(t0)   ; eyeX          */
    0x8D060504, /* LW   a2, 0x0504(t0)   ; eyeY          */
    0x8D070508, /* LW   a3, 0x0508(t0)   ; eyeZ          */
    0x8D0A0510, /* LW   t2, 0x0510(t0)   ; atX           */
    0xAFAA0010, /* SW   t2, 0x0010(sp)                   */
    0x8D0A0514, /* LW   t2, 0x0514(t0)   ; atY           */
    0xAFAA0014, /* SW   t2, 0x0014(sp)                   */
    0x8D0A0518, /* LW   t2, 0x0518(t0)   ; atZ           */
    0xAFAA0018, /* SW   t2, 0x0018(sp)                   */
    0x080229B8, /* J    0x8008A6E0       ; real guLookAtF */
    0x00000000, /* NOP                                    */
};
static const uint32_t ADDR_HOOK_AT = 0x80600510;      /* stub data: look-at x,y,z */
static const uint32_t ADDR_RAY_ON    = 0x806005D0;     /* 1 = run the collision ray */
static const uint32_t ADDR_RAY_START = 0x806005D4;     /* Vec3f */
static const uint32_t ADDR_RAY_VEC   = 0x806005E0;     /* Vec3f (end - start) */
static const uint32_t ADDR_RAY_OUT   = 0x806005F0;     /* +0 flags (0x80000000 = off the map grid), +4 triangle, +0xC hit xyz */
static const uint32_t ADDR_RAY_COUNT = 0x80600608;     /* bumped by the stub after each ray */
static const uint32_t ADDR_TILT_PTR   = 0x80600540;    /* stub data: bone angle address */
static const uint32_t ADDR_TILT_DELTA = 0x80600544;    /* s16 delta; 0x546 last written; 0x548 base */

/* player facing (decomp: playerControllerData @ 0x800D79B0, Model.angle) */
static const uint32_t ADDR_PLAYER_ANGLE = 0x800D79CE;   /* s16 player_ang = world move dir - 90 deg */
static const uint32_t ADDR_PLAYER_ANGLE_X = 0x800D79D8; /* f32 cos(player_ang) */
static const uint32_t ADDR_PLAYER_ANGLE_Z = 0x800D79DC; /* f32 -sin(player_ang) */
static const uint32_t ADDR_SAVE_CHARACTER = 0x80389C3C;   /* save.character: 0 Reinhardt, 1 Carrie */
static int s_char;
static const uint32_t PD_MODEL = 0x0C;                  /* playerData.visualData.model */
static const uint32_t MODEL_YAW = 0x4E;                 /* Model.angle.yaw (s16) */

static const float PI = 3.14159265358979f;
static const float DEG = PI / 180.0f;

static const CV64ModAPI* api;

struct LocoAnim { uint32_t rot, seen, tpl[5]; int n; uint8_t is[32]; };

static struct {
    float stick_speed;        /* deg/s at full right-stick deflection */
    float mouse_speed;        /* deg per exe mouse unit */
    float dpad_speed;         /* deg/s for D-pad left/right */
    int invert_x, invert_y, mouse_invert_y;
    float pitch_min, pitch_max;
    float default_pitch_offset;
    int dpad_rotates;
    int strip_c_from_stick;
    int run_key, walk_key; float run_speed, run_lean; int camera_relative; int keep_fixed; float fixed_return;
    int debug_movement;
    float start_pitch_min;
    float full_speed_at;      /* stick magnitude (0..1) that already counts as full speed */
    float stick_deadzone;     /* below this the character does not move */
    /* aim mode */
    int aim_enabled;
    int aim_button;           /* virtual key, default VK_RBUTTON */
    float aim_distance;       /* fraction of the normal distance */
    int follow_player;        /* orbit the player (not the game's look-at, which lags and reframes in combat) */
    float follow_distance, follow_height, follow_height_smooth;
    float aim_shoulder;       /* sideways offset (world units, negative = left shoulder) */
    float aim_height;
    float aim_pitch_min, aim_pitch_max;
    float aim_blend_speed;    /* 1/seconds */
    int aim_freeze_movement;
    float whip_reach;         /* measured: whip tip collider ~43 units ahead (hit radius 45) */
    float whip_lock_ms;       /* stand still this long after B while aiming */
    float whip_length;        /* whip length multiplier (1 = original) */
    int carrie_orb_aim;       /* Carrie's orb flies to the reticle while aiming */
    int orb_follow, orb_buffer, orb_recall; float orb_speed, orb_anim;   /* orb.h */
    float carrie_orb_range;   /* orb target distance when the reticle hits nothing */
    float carrie_size;
    /* Carrie's special: hand on the heart, a glow at the chest, then a beam from one hand */
    int carrie_beam, carrie_beam_n; float carrie_beam_len, carrie_beam_start, carrie_beam_height, carrie_beam_scale, carrie_beam_thick, carrie_beam_grow,
        carrie_beam_side, carrie_cam_side, carrie_cam_dist, carrie_look_shift, carrie_pull_s, carrie_fov, carrie_glow_scale, carrie_glow_height, carrie_glow_forward; int carrie_beam_roll;
    uint32_t carrie_core, carrie_edge;
    float carrie_orb_height;  /* orb start height above the feet (for its direction) */
    float carrie_orb_ysign;
    float carrie_shot_lock_ms; /* stand still this long after her shot while aiming (0 = keep moving) */   /* the ball's vertical velocity sign (game convention) */
    int aim_lock_wheel, aim_lock_key; float aim_lock_range, aim_lock_speed, aim_lock_height;
    int sub_aim, sub_buffer, sub_buffer_ms, aim_knife, aim_axe, aim_cross, aim_holy, block_holy_aim, sub_keys, sub_all, axe_arc, col_floor_lift; bool sub_lose = true; float col_low, col_tall; float sub_range, holy_range, sub_arc_range, holy_base, holy_speed, holy_min_frames, holy_max_frames, holy_min_rise, holy_min_dist, holy_hand_height, holy_hand_side, holy_hand_fwd, holy_scale, holy_straight_speed, holy_windup; int holy_hand_start, holy_straight_down, holy_skip_kf, holy_hold_ms; int holy_keep_visible;
    int cam_collision, col_ignore_small; float col_near, col_margin, col_min, col_return, col_small_width;
    int fade_enabled, fade_flags; float fade_start, fade_end, fade_alpha;
    int aim_dodge, dodge_force;            /* while aiming: A + side/back = the game's lock-on hop; no jump */
    float dodge_ms, dodge_speed; int dodge_ground;
    float aim_move_speed;     /* stick scale while aiming */
    int torso_tilt;           /* lean the chest with the aim pitch */
    int whip_follow_pitch;    /* raise/lower the whip hit with the aim */
    int torso_bone_up;        /* chest = this many parents above the whip attach node */
    int torso_axis;           /* 0 = angle.pitch, 1 = yaw, 2 = roll of that bone */
    float torso_scale;        /* degrees of lean per degree of aim pitch (sign = direction) */
    float torso_max;
    int whip_tilt;            /* tilt the whip figure with the aim */
    float whip_tilt_scale;    /* degrees of whip pitch per degree of aim pitch (sign = direction) */
    float whip_tilt_max;
    float torso_neutral;      /* aim pitch with no lean */
    float reticle_size;       /* arm length in pixels at 1080p */
    float reticle_r, reticle_g, reticle_b;
    int reticle_style;
    int hide_view_text;       /* hide the camera mode text ("Normal View"): the free camera replaces those modes */
    int aim_no_turn;          /* moving back/sideways in the aim: no turn-around */
    int special_enabled, special_key, special_freeze;
    float look_smooth, stick_curve, follow_smooth, col_pull, col_hold; int swap_key;   /* modern camera feel */
    int hudbar_enabled; char hudbar_png[MAX_PATH]; float hudbar_x, hudbar_y, hudbar_scale, hudbar_life[4], hudbar_spec[4];
    int bar_enabled, bar_required, bar_infinite, special_still, special_land_anim; float special_land_speed; char special_land_list[64]; float bar_x, bar_y, bar_w, bar_h, bar_fill_s; char special_scream[MAX_PATH]; char special_sound[MAX_PATH]; char carrie_sound[MAX_PATH]; float carrie_aspect; float special_sound_burst;
    int special_damage, special_boss_hp, special_boss_min; float special_radius, special_boss_pct;
    float special_orbit_s, special_hold_s, special_out_s, special_pose_in_s, special_charge_s, special_burst_s;
    float special_cam_dist, special_cam_height, special_look_height, special_lift, special_strain;
    float special_map_hide_at, special_clip_half; int special_cross_single, special_cross_piece_roll; float special_cross_piece_w, special_cross_piece_len, special_cross_beam_wide, special_cross_beam_tall, special_cross_beam_low;
    int special_cross; float special_cross_back, special_cross_bottom, special_cross_top, special_cross_arm, special_cross_arm_height, special_cross_step, special_cross_scale, special_cross_cam_dist, special_cross_look_height, special_cross_pull_delay, special_cross_pull_s, special_cross_fog_near, special_cross_fog_far, special_cross_fov;
    int special_hide_map_dl; uint32_t special_flame_fog; int special_flame_yaw_ofs; float special_final_yaw;
    int special_cross_energy, special_cross_roll; float special_cross_center, special_cross_tip, special_cross_point, special_cross_rise, special_cross_arm_size; uint32_t special_cross_core, special_cross_edge;
    int special_light, special_acting; int special_flames; float special_flame_back, special_flame_side, special_flame_radius, special_flame_low, special_flame_high, special_flame_scale, special_flame_spin;
    int special_dark, special_hide_hud; float special_dark_near, special_dark_far;
    char special_pose[2][2048];  /* per character: "node:axis:deg;..." deltas on the animation */
    int aim_reverse_walk;     /* walking back in the aim plays the forward walk backwards */
    float aim_back_speed;     /* backpedal stick limit (fraction of full tilt) */
    float aim_back_anim;      /* playback rate of the reversed walk */
    int aim_back_reverse;     /* 1 = walk played backwards, 0 = played forwards */        /* 1 = gothic cross, 0 = classic crosshair */
} cfg;

static struct {
    bool active;              /* we are driving the camera this frame */
    float yaw, pitch;         /* our orbit angles, degrees; yaw = angle of (eye - at) around Y */
    LARGE_INTEGER last;
    LARGE_INTEGER freq;
    uint32_t frames;
    float prev_ax, prev_az;
    uint32_t debug_count;
    float aim;                /* 0..1 blend into the over-the-shoulder view */
    volatile int test_aim;    /* set by FreeCamera_SetTestAim (automated tests) */
    volatile bool reticle;    /* draw the reticle this frame (read on the render thread) */
    uint32_t rayCount; int rayIdx; bool colHit, colInit, colNarrow; float colDist, colCur, rayPx, rayPy, rayPz, eyeFullY;
    float rayDist[3] = { 1e9f, 1e9f, 1e9f };
    volatile int16_t aimFace16;
    volatile uint32_t aimModel;
    uint32_t prevButtons;
    LONGLONG whipUntil;
    int test_tilt = 0x7FFF;   /* FreeCamera_SetTestTilt */
    int test_pitch = 0x7FFF;  /* FreeCamera_SetTestPitch */
    bool aimMoving, aimFlip; int16_t flipFace16;
    LocoAnim loco[4]; int locoNext;
    bool revOn, walkLogged; LONGLONG revT0;
    bool prevRawA;
    LONGLONG dodgeStart;      /* 0 = no dodge */
    LONGLONG dodgeFire;       /* hop mode: when direction + A were sent */
    uint32_t lockObj;         /* lock-on target (Object*), 0 = none */
    bool lockKeep, wasAim; uint16_t lockId; ULONGLONG lockSeen, lockIdle, faceUntil, recenterAt; float lockOffY, lockOffP, lockSide, recenterYaw;   /* free lock: view offset the player asked for, side of the view */
    bool dodgeHopped; LONGLONG lockCycleAt; unsigned dodgePulse;
    float anchorY, anchorX, anchorZ, lookYaw, lookPitch, side; LONGLONG colClear; bool anchorValid; LONGLONG dodgeCamHold;
    int dodgeX, dodgeY; float dodgeY0; bool dashBoosted, animSaved; int dodgeStopFrames; uint32_t animSave[11]; uint32_t dashPar; float dashJog, dashRun, sprint; LONGLONG textHideUntil; uint32_t textHidden;
} st;

/* controller and pointer, from the host (input_auto.h) */
static FARPROC HostFn(const char* n) { return GetProcAddress(GetModuleHandleA("zlib.dll"), n); }
static int PointerMode() { static int (*f)() = (int (*)())HostFn("CV64ModHost_PointerMode"); return f ? f() : 0; }
static int InputStyle() { static int (*f)() = (int (*)())HostFn("CV64ModHost_InputStyle"); return f ? f() : 4; }      /* 1 PlayStation, 2 Xbox, 3 Switch, 4 keyboard and mouse */
static int MenuState() { static int (*f)() = (int (*)())HostFn("CV64ModHost_MenuState"); return f ? f() : 0; }
struct PadNow { DWORD n; WORD btn; BYTE lt, rt; short lx, ly, rx, ry; };
static bool PadState(PadNow* p) { static DWORD (*f)(DWORD, void*) = (DWORD (*)(DWORD, void*))HostFn("CV64ModHost_Pad"); *p = PadNow(); if (f && !f(0, p)) return true; *p = PadNow(); return false; }
/* what the controller asks for (the player's layout, mods\\host.ini [Pad]) beyond the buttons PadState shows */
enum { PADA_WALK = 1 << 6, PADA_PREV = 1 << 7, PADA_NEXT = 1 << 8, PADA_MAP = 1 << 13, PADA_SHOULDER = 1 << 15, PADA_TPREV = 1 << 16, PADA_TNEXT = 1 << 17 };
static DWORD PadActs() { static DWORD (*f)() = (DWORD (*)())HostFn("CV64ModHost_PadActs"); return f ? f() : 0; }
static bool PadAim() { PadNow p; return PadState(&p) && p.lt > 110; }
static bool AimButtonDown() { return PadAim() || ((GetAsyncKeyState(cfg.aim_button) & 0x8000) != 0 && !PointerMode()); }

static bool GameHasFocus() {
    static int test = -1; if (test < 0) { char e[4]; test = GetEnvironmentVariableA("CV64_PADTEST", e, sizeof e) ? 1 : 0; } if (test) return true;   /* tests run without the focus */
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

static volatile LONG s_lockCycle, s_lockClear, s_lockKey, s_styleReq, s_styleSet; static bool LockFree(); static int StyleKey();   /* from the window thread to the input thread */
extern "C" __declspec(dllexport) void FreeCamera_SetTestAim(int on) { st.test_aim = on; }
extern "C" __declspec(dllexport) void FreeCamera_TestLockCycle(int dir) { InterlockedExchange(&s_lockCycle, dir); }
extern "C" __declspec(dllexport) void FreeCamera_SetTestTilt(int deg) { st.test_tilt = deg; }
extern "C" __declspec(dllexport) void FreeCamera_SetTestPitch(int deg) { st.test_pitch = deg; }

/* The exe releases its mouse capture on WM_RBUTTONDOWN and captures on WM_LBUTTONDOWN.
 * With the aim on the right button, a right click must capture (or keep) the mouse instead. */
static HWND s_game_wnd;
static WNDPROC s_orig_wndproc;
static bool s_wnd_unicode;

static volatile bool s_lockedDraw;
static volatile LONG s_selectSub;   /* subweapon picked with F1-F4, applied on the next poll */
static volatile LONG s_subLost;    /* subweapon just lost (no red jewels left), told on the screen */
static volatile LONG s_specialReq;  /* special key pressed, started on the next poll */

static LRESULT CALLBACK AimWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    /* keys 5 knife, 6 axe, 7 cross, 8 holy water (or 1-4 on the numpad); 1-4 are the camera styles */
    if (cfg.special_enabled && msg == WM_KEYDOWN && (int)wp == cfg.special_key && !(lp & 0x40000000))
        InterlockedExchange(&s_specialReq, 1);
    if (cfg.sub_keys && (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)) {
        int k = -1;
        if (wp >= '5' && wp <= '8') k = (int)(wp - '5');
        else if (wp >= VK_NUMPAD1 && wp <= VK_NUMPAD4) k = (int)(wp - VK_NUMPAD1);
        if (wp == VK_TAB && msg == WM_KEYDOWN && !(lp & 0x40000000) && !PointerMode()) InterlockedExchange(&s_selectSub, -1);   /* the next one */
        if (k >= 0) {
            static const LONG SUB[4] = { 1, 4, 3, 2 };
            InterlockedExchange(&s_selectSub, SUB[k]);
            static int kl; if (kl++ < 20) api->Log("free_camera", "subweapon key %d", k + 1);
        }
    }
    if (PointerMode()) return s_wnd_unicode ? CallWindowProcW(s_orig_wndproc, h, msg, wp, lp) : CallWindowProcA(s_orig_wndproc, h, msg, wp, lp);   /* a menu: the mouse is the host's pointer */
    if (msg == WM_KEYDOWN && !(lp & 0x40000000)) {
        if (wp >= '1' && wp <= '4') InterlockedExchange(&s_styleSet, (LONG)(wp - '0'));   /* 1 3D, 2 Normal, 3 Action, 4 Battle */
        if (StyleKey() && (int)wp == StyleKey()) InterlockedExchange(&s_styleReq, 1);
        if ((int)wp == cfg.aim_lock_key && (LockFree() || (cfg.aim_enabled && (AimButtonDown() || st.test_aim)))) InterlockedExchange(&s_lockKey, 1);   /* locks, again lets go */
    }
    if (cfg.aim_enabled && cfg.aim_lock_wheel && (AimButtonDown() || st.test_aim || st.lockObj)) {
        if (msg == WM_MOUSEWHEEL) {
            static int acc;
            acc += GET_WHEEL_DELTA_WPARAM(wp);
            if (acc >= WHEEL_DELTA)  { InterlockedExchange(&s_lockCycle, 1);  acc = 0; }
            if (acc <= -WHEEL_DELTA) { InterlockedExchange(&s_lockCycle, -1); acc = 0; }
            return 0;
        }
        if (msg == WM_MBUTTONDOWN) { if (cfg.swap_key != VK_MBUTTON) InterlockedExchange(&s_lockClear, 1); return 0; }
    }
    if (msg == WM_RBUTTONDOWN && cfg.aim_enabled && cfg.aim_button == VK_RBUTTON) {
        const uint8_t* ctrl = (const uint8_t*)(api->exe_base + RVA_CONTROLLERS);
        bool captured = *(const bool*)(ctrl + CT_MOUSE_CAPTURED);
        if (!captured)   /* same as a left click: the exe captures the mouse */
            return s_wnd_unicode ? CallWindowProcW(s_orig_wndproc, h, WM_LBUTTONDOWN, wp, lp)
                                 : CallWindowProcA(s_orig_wndproc, h, WM_LBUTTONDOWN, wp, lp);
        return 0;        /* already captured: do not let the exe release it */
    }
    return s_wnd_unicode ? CallWindowProcW(s_orig_wndproc, h, msg, wp, lp) : CallWindowProcA(s_orig_wndproc, h, msg, wp, lp);
}

static BOOL CALLBACK FindGameWindow(HWND h, LPARAM lp) {
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    RECT r; GetClientRect(h, &r);
    HWND* best = (HWND*)lp;
    RECT br{}; if (*best) GetClientRect(*best, &br);
    if (!*best || (r.right * r.bottom > br.right * br.bottom)) *best = h;
    return TRUE;
}

static void EnsureWindowHook() {
    if (s_orig_wndproc || !((cfg.aim_enabled && cfg.aim_button == VK_RBUTTON) || cfg.sub_keys || cfg.special_enabled)) return;
    static DWORD lastTry;
    DWORD now = GetTickCount();
    if (now - lastTry < 2000) return;
    lastTry = now;
    HWND best = NULL;
    EnumWindows(FindGameWindow, (LPARAM)&best);
    if (!best) return;
    s_wnd_unicode = IsWindowUnicode(best) != 0;
    LONG_PTR prev = s_wnd_unicode ? SetWindowLongPtrW(best, GWLP_WNDPROC, (LONG_PTR)AimWndProc)
                                  : SetWindowLongPtrA(best, GWLP_WNDPROC, (LONG_PTR)AimWndProc);
    if (prev) {
        s_orig_wndproc = (WNDPROC)prev; s_game_wnd = best;
        api->Log("free_camera", "aim: right click now captures the mouse (window %p)", (void*)best);
    }
}

/* ---- reticle: drawn with scissored clears, which work in any GL profile ---- */
typedef void (APIENTRY *PFN_BindFB)(unsigned target, unsigned fb);
#ifndef GL_DRAW_FRAMEBUFFER
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#ifndef GL_BGR_EXT
#define GL_BGR_EXT 0x80E0
#endif
#endif

static void FillRect(int x, int y, int w, int h) {
    glScissor(x, y, w, h);
    glClear(GL_COLOR_BUFFER_BIT);
}

/* gothic cross reticle: a mask built on the CPU (shape of a botonnee/trefoil cross,
 * hollow center with a dot on the aim point), drawn as row spans with scissored clears.
 * classes: 0 none, 1 outline, 2 silver edge, 3 silver face, 4 center dot */
static int s_crossUnit = -1, s_crossW = 0, s_crossH = 0, s_crossCX = 0, s_crossCY = 0;
static unsigned char* s_cross = nullptr;

static bool CrossArm(float a, float p, float L) {    /* a along the arm, p across; arm reach L */
    const float E = 0.70f, CC = 0.90f, CR = 0.115f, SA = 0.76f, SP = 0.16f, SR = 0.085f;
    float off = L - 1.0f;
    if (a >= 0.0f && a <= E + off && fabsf(p) <= 0.075f + 0.05f * (a / L)) return true;
    auto lb = [](float u, float v, float cu, float cv, float r) { float du = u - cu, dv = v - cv; return du * du + dv * dv <= r * r; };
    if (lb(a, p, CC + off, 0.0f, CR)) return true;
    if (lb(a, p, SA + off, SP, SR) || lb(a, p, SA + off, -SP, SR)) return true;
    if (a >= E + off - 0.02f && a <= CC + off && fabsf(p) <= 0.05f) return true;
    return false;
}

static bool CrossInside(float x, float y) {        /* units: arm reach 1, bottom 1.45, y up */
    float r2 = x * x + y * y;
    if (r2 < 0.15f * 0.15f) return false;                       /* hollow center */
    if (r2 <= 0.21f * 0.21f) return true;                        /* ring */
    return CrossArm(fabsf(x), y, 1.0f) || (y >= 0.0f && CrossArm(y, x, 1.0f)) || (y <= 0.0f && CrossArm(-y, x, 1.45f));
}

static void BuildCross(int unit) {
    delete[] s_cross; s_cross = nullptr;
    int pad = 3;
    s_crossW = (int)(2.0f * 1.0f * unit) + 2 * pad + 1;
    s_crossH = (int)((1.0f + 1.47f) * unit) + 2 * pad + 1;
    s_crossCX = pad + unit; s_crossCY = pad + (int)(1.47f * unit);   /* row 0 = bottom */
    int W = s_crossW, H = s_crossH;
    unsigned char* in = new unsigned char[W * H];
    for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i)
        in[j * W + i] = CrossInside((i - s_crossCX) / (float)unit, (j - s_crossCY) / (float)unit) ? 1 : 0;
    auto at = [&](int i, int j) { return (i >= 0 && j >= 0 && i < W && j < H) ? in[j * W + i] : 0; };
    int ol = unit >= 40 ? 2 : 1;
    s_cross = new unsigned char[W * H];
    for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i) {
        unsigned char c = 0;
        if (in[j * W + i]) {
            bool edge = false;
            for (int dj = -1; dj <= 1 && !edge; ++dj) for (int di = -1; di <= 1; ++di) if (!at(i + di, j + dj)) { edge = true; break; }
            c = edge ? 2 : 3;
        } else {
            for (int dj = -ol; dj <= ol && !c; ++dj) for (int di = -ol; di <= ol; ++di) if (at(i + di, j + dj)) { c = 1; break; }
        }
        float dx = (float)(i - s_crossCX), dy = (float)(j - s_crossCY);
        float dr = unit * 0.045f; if (dr < 1.0f) dr = 1.0f;
        if (dx * dx + dy * dy <= dr * dr) c = 4;
        s_cross[j * W + i] = c;
    }
    delete[] in;
    s_crossUnit = unit;
}

/* special bar: drawn under the game's life bar while the HUD shows; fills over time and
 * the special only starts when it is full (it empties again when used) */
static volatile bool s_holyBlocked;    /* holy water selected while aiming: cannot be thrown */
static volatile float s_meter;          /* 0..1 */
static volatile int s_freeOk;           /* the free camera may work here (no scene, menu, text or fixed camera) */
static volatile int s_meterShow;        /* set by the game-side update when the HUD is on screen */
static void DrawMeter(int width, int height) {
    if (!cfg.bar_enabled || !s_meterShow || width <= 0 || height <= 0) return;
    static PFN_BindFB bindFB = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer");
    GLint prevFB = 0, prevScissor[4]; GLfloat prevClear[4]; GLboolean prevMask[4];
    GLboolean scissorOn = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_SCISSOR_BOX, prevScissor); glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear); glGetBooleanv(GL_COLOR_WRITEMASK, prevMask);
    if (bindFB) { glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevFB); bindFB(GL_DRAW_FRAMEBUFFER, 0); }
    glEnable(GL_SCISSOR_TEST); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    int x = (int)(cfg.bar_x * width), w = (int)(cfg.bar_w * width);
    int h = (int)(cfg.bar_h * height + 0.5f); if (h < 3) h = 3;
    int y = height - (int)(cfg.bar_y * height) - h;             /* GL origin is bottom-left */
    int b = height >= 900 ? 2 : 1;                                /* border */
    float m = s_meter; if (m < 0) m = 0; if (m > 1) m = 1;
    double tt = GetTickCount64() / 1000.0;
    bool full = m >= 0.999f;
    float pulse = full ? 0.75f + 0.25f * (float)sin(tt * 6.0) : 1.0f;
    /* frame in the HUD's style: pointed gothic ends, bevelled aged-metal rim (light top,
     * dark bottom), dark inset. Full bar: the rim warms to gold and pulses */
    float gl_ = full ? 0.5f + 0.5f * (float)sin(tt * 6.0) : 0.0f;
    float rl[3] = { 0.66f + 0.30f * gl_, 0.64f + 0.16f * gl_, 0.52f - 0.25f * gl_ };   /* light rim */
    float rd[3] = { 0.24f + 0.25f * gl_, 0.25f + 0.10f * gl_, 0.19f - 0.10f * gl_ };   /* dark rim  */
    int tip = h + 2 * b;                                           /* length of each pointed end */
    for (int side = 0; side < 2; ++side) {                         /* gothic points: stacked, narrowing */
        int steps = (h + 2 * b + 2) / 2;
        for (int k = 0; k < steps; ++k) {
            int len = tip * (steps - k) / steps; int yy = y - b - 1 + k, hh = (h + 2 * b + 2) - 2 * k; if (hh <= 0) break;
            int xx = side == 0 ? x - b - 1 - len : x + w + b + 1;
            glClearColor(0.02f, 0.02f, 0.02f, 1); FillRect(xx, yy, len, hh);
            if (hh > 2 && len > 1) { glClearColor(rd[0], rd[1], rd[2], 1); FillRect(side == 0 ? xx + 1 : xx, yy + 1, len - 1, hh - 2); }
            if (hh > 2 && len > 1) { glClearColor(rl[0], rl[1], rl[2], 1); FillRect(side == 0 ? xx + 1 : xx, yy + hh - 2, len - 1, 1); }
        }
    }
    glClearColor(0.02f, 0.02f, 0.02f, 1); FillRect(x - b - 1, y - b - 1, w + 2 * b + 2, h + 2 * b + 2);   /* outline */
    glClearColor(rd[0], rd[1], rd[2], 1);  FillRect(x - b, y - b, w + 2 * b, h + 2 * b);                   /* rim, dark */
    glClearColor(rl[0], rl[1], rl[2], 1);  FillRect(x - b, y + h, w + 2 * b, b);                            /* rim, lit top */
    glClearColor(0.05f, 0.05f, 0.04f, 1); FillRect(x, y, w, h);                                             /* inset */
    glClearColor(0.11f, 0.10f, 0.08f, 1); FillRect(x, y, w, h - 1);                                         /* inner shade */
    /* fire fill: deep red -> orange -> yellow toward the tip, flickering in small columns */
    int fw = (int)(w * m + 0.5f), col = height >= 900 ? 3 : 2;
    for (int i = 0; i < fw; i += col) {
        float u = fw > 1 ? (float)i / (fw - 1) : 1.0f;
        float fl = 0.85f + 0.15f * (float)sin(tt * 9.0 + i * 0.37) * (float)sin(tt * 5.3 + i * 0.11);
        float r = 0.70f + 0.30f * u, g = 0.10f + 0.55f * u * u, bl = 0.02f + 0.10f * u * u * u;
        r *= fl * pulse; g *= fl * pulse; bl *= fl * pulse; if (r > 1) r = 1;
        int cw = (i + col > fw) ? fw - i : col;
        glClearColor(r, g, bl, 1); FillRect(x + i, y, cw, h);
        glClearColor(r < 0.8f ? r + 0.2f : 1.0f, g + 0.25f > 1 ? 1.0f : g + 0.25f, bl + 0.15f, 1); FillRect(x + i, y + h - (h + 2) / 3, cw, (h + 2) / 3);   /* hot top edge */
    }
    if (fw > 0 && fw < w) { glClearColor(1.0f, 0.95f, 0.6f, 1); FillRect(x + fw - 1, y, 1 + (height >= 900), h); }   /* bright tip */
    if (bindFB) bindFB(GL_DRAW_FRAMEBUFFER, (unsigned)prevFB);
    glColorMask(prevMask[0], prevMask[1], prevMask[2], prevMask[3]);
    glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
    glScissor(prevScissor[0], prevScissor[1], prevScissor[2], prevScissor[3]);
    if (!scissorOn) glDisable(GL_SCISSOR_TEST);
}

/* ---- new HUD bar (barra_hud.png): the user's frame drawn over the game's life bar, with the
 * life and the special filling inside it. The game's own bar frame and fills are hidden; its
 * clock (hands, day/night orb) stays. Drawn with a tiny shader, its GL state saved and restored. */
#include <wincodec.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
static volatile int s_lifeNow = 100;     /* written by the game-side update */
static volatile int s_hudBarOk;          /* 1 once the picture is on the GPU, -1 if it failed */
static bool LoadPngRGBA(const char* path, int* w, int* h, unsigned char** out) {
    wchar_t wp[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, path, -1, wp, MAX_PATH);
    HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* f = nullptr; IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* cv = nullptr;
    bool ok = false; UINT W = 0, H = 0;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f)) &&
        SUCCEEDED(f->CreateDecoderFromFilename(wp, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) &&
        SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&cv)) &&
        SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(cv->GetSize(&W, &H)) && W && H && W < 8192 && H < 8192) {
        *out = new unsigned char[W * H * 4];
        ok = SUCCEEDED(cv->CopyPixels(nullptr, W * 4, W * H * 4, *out));
        if (!ok) { delete[] *out; *out = nullptr; }
    }
    if (cv) cv->Release(); if (fr) fr->Release(); if (d) d->Release(); if (f) f->Release();
    if (SUCCEEDED(co)) CoUninitialize();
    *w = (int)W; *h = (int)H; return ok;
}
typedef char GLchar_;
#define GLP(ret, name, args) typedef ret (APIENTRY *PFN_##name) args; static PFN_##name p##name;
GLP(unsigned, glCreateShader, (unsigned)) GLP(void, glShaderSource, (unsigned, int, const GLchar_* const*, const int*))
GLP(void, glCompileShader, (unsigned)) GLP(unsigned, glCreateProgram, (void)) GLP(void, glAttachShader, (unsigned, unsigned))
GLP(void, glLinkProgram, (unsigned)) GLP(void, glUseProgram, (unsigned)) GLP(int, glGetUniformLocation, (unsigned, const GLchar_*))
GLP(void, glUniform1i, (int, int)) GLP(void, glBindAttribLocation, (unsigned, unsigned, const GLchar_*))
GLP(void, glGenVertexArrays, (int, unsigned*)) GLP(void, glBindVertexArray, (unsigned))
GLP(void, glGenBuffers, (int, unsigned*)) GLP(void, glBindBuffer, (unsigned, unsigned))
GLP(void, glBufferData, (unsigned, ptrdiff_t, const void*, unsigned))
GLP(void, glVertexAttribPointer, (unsigned, int, unsigned, unsigned char, int, const void*))
GLP(void, glEnableVertexAttribArray, (unsigned)) GLP(void, glActiveTexture, (unsigned)) GLP(void, glBindSampler, (unsigned, unsigned))
GLP(void, glBlendFuncSeparate, (unsigned, unsigned, unsigned, unsigned)) GLP(void, glBlendEquation, (unsigned))
GLP(void, glGetShaderiv, (unsigned, unsigned, int*)) GLP(void, glGetProgramiv, (unsigned, unsigned, int*))
static unsigned s_hbProg, s_hbVao, s_hbVbo, s_hbTex; static int s_hbW, s_hbH;
static bool HudBarInit() {
    if (s_hudBarOk) return s_hudBarOk > 0;
    s_hudBarOk = -1;
#define LOADGL(n) p##n = (PFN_##n)wglGetProcAddress(#n); if (!p##n) { api->Log("free_camera", "hud bar: no %s", #n); return false; }
    LOADGL(glCreateShader) LOADGL(glShaderSource) LOADGL(glCompileShader) LOADGL(glCreateProgram) LOADGL(glAttachShader)
    LOADGL(glLinkProgram) LOADGL(glUseProgram) LOADGL(glGetUniformLocation) LOADGL(glUniform1i) LOADGL(glBindAttribLocation)
    LOADGL(glGenVertexArrays) LOADGL(glBindVertexArray) LOADGL(glGenBuffers) LOADGL(glBindBuffer) LOADGL(glBufferData)
    LOADGL(glVertexAttribPointer) LOADGL(glEnableVertexAttribArray) LOADGL(glActiveTexture) LOADGL(glBlendFuncSeparate)
    LOADGL(glBlendEquation) LOADGL(glGetShaderiv) LOADGL(glGetProgramiv)
    pglBindSampler = (PFN_glBindSampler)wglGetProcAddress("glBindSampler");
    unsigned char* px = nullptr;
    if (!LoadPngRGBA(cfg.hudbar_png, &s_hbW, &s_hbH, &px)) { api->Log("free_camera", "hud bar: cannot read %s", cfg.hudbar_png); return false; }
    const char* glsl = (const char*)glGetString(0x8B8C /*GL_SHADING_LANGUAGE_VERSION*/);
    int maj = 1, mnr = 10; if (glsl) sscanf(glsl, "%d.%d", &maj, &mnr);
    bool modern = maj * 100 + mnr >= 140;
    const char* vs = modern ?
        "#version 140\nin vec2 aPos; in vec2 aUV; out vec2 vUV; void main(){ vUV = aUV; gl_Position = vec4(aPos, 0.0, 1.0); }\n" :
        "#version 110\nattribute vec2 aPos; attribute vec2 aUV; varying vec2 vUV; void main(){ vUV = aUV; gl_Position = vec4(aPos, 0.0, 1.0); }\n";
    const char* fs = modern ?
        "#version 140\nin vec2 vUV; out vec4 oCol; uniform sampler2D uTex; void main(){ oCol = texture(uTex, vUV); }\n" :
        "#version 110\nvarying vec2 vUV; uniform sampler2D uTex; void main(){ gl_FragColor = texture2D(uTex, vUV); }\n";
    unsigned v = pglCreateShader(0x8B31), fsh = pglCreateShader(0x8B30); int okc = 0;
    pglShaderSource(v, 1, &vs, nullptr); pglCompileShader(v); pglGetShaderiv(v, 0x8B81, &okc); if (!okc) { api->Log("free_camera", "hud bar: vertex shader failed (%s)", glsl ? glsl : "?"); delete[] px; return false; }
    pglShaderSource(fsh, 1, &fs, nullptr); pglCompileShader(fsh); pglGetShaderiv(fsh, 0x8B81, &okc); if (!okc) { api->Log("free_camera", "hud bar: fragment shader failed"); delete[] px; return false; }
    s_hbProg = pglCreateProgram(); pglAttachShader(s_hbProg, v); pglAttachShader(s_hbProg, fsh);
    pglBindAttribLocation(s_hbProg, 0, "aPos"); pglBindAttribLocation(s_hbProg, 1, "aUV");
    pglLinkProgram(s_hbProg); pglGetProgramiv(s_hbProg, 0x8B82, &okc); if (!okc) { api->Log("free_camera", "hud bar: link failed"); delete[] px; return false; }
    GLint prevVao = 0, prevBuf = 0, prevTex = 0, prevAct = 0, prevUnpack = 4, prevProg = 0;
    glGetIntegerv(0x85B5, &prevVao); glGetIntegerv(0x8894, &prevBuf); glGetIntegerv(0x84E0, &prevAct); glGetIntegerv(GL_UNPACK_ALIGNMENT, &prevUnpack); glGetIntegerv(0x8B8D, &prevProg);
    pglGenVertexArrays(1, &s_hbVao); pglGenBuffers(1, &s_hbVbo);
    pglBindVertexArray(s_hbVao); pglBindBuffer(0x8892, s_hbVbo);
    pglBufferData(0x8892, 16 * sizeof(float), nullptr, 0x88E8 /*DYNAMIC_DRAW*/);
    pglEnableVertexAttribArray(0); pglVertexAttribPointer(0, 2, GL_FLOAT, 0, 16, (void*)0);
    pglEnableVertexAttribArray(1); pglVertexAttribPointer(1, 2, GL_FLOAT, 0, 16, (void*)8);
    pglBindVertexArray((unsigned)prevVao); pglBindBuffer(0x8892, (unsigned)prevBuf);
    pglActiveTexture(0x84C0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
    glGenTextures(1, &s_hbTex); glBindTexture(GL_TEXTURE_2D, s_hbTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s_hbW, s_hbH, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    glPixelStorei(GL_UNPACK_ALIGNMENT, prevUnpack); glBindTexture(GL_TEXTURE_2D, (unsigned)prevTex); pglActiveTexture((unsigned)prevAct);
    delete[] px;
    api->Log("free_camera", "hud bar: %s %dx%d loaded (GLSL %s)", cfg.hudbar_png, s_hbW, s_hbH, glsl ? glsl : "?");
    s_hudBarOk = 1; return true;
}
/* picture pixel (u,v from its top-left) -> window pixel, GL bottom-left origin */
/* the HUD's size, shared with the host (1 = as big as the game draws it) */
static float HudWide() { typedef float (*Fn)(void); static Fn f = (Fn)GetProcAddress(GetModuleHandleA("zlib.dll"), "CV64ModHost_HudWide"); return f ? f() : 1.0f; }   /* 1 = stretched 4:3, 0.75 = true 16:9 */
static float HudK() { typedef float (*Fn)(void); static Fn f = (Fn)GetProcAddress(GetModuleHandleA("zlib.dll"), "CV64ModHost_HudScale"); return f ? f() : 1.0f; }
static void HbMap(int width, int height, float u, float v, float* x, float* y) {
    float k = HudK(), s = cfg.hudbar_scale * height / 720.0f * k;
    *x = cfg.hudbar_x * width * k * HudWide() + u * s; *y = height - (cfg.hudbar_y * height * k + v * s);
}
static bool DrawHudBar(int width, int height) {
    if (!cfg.hudbar_enabled || !s_meterShow || width <= 0 || height <= 0) return false;
    if (!HudBarInit()) return false;
    static PFN_BindFB bindFB = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer");
    /* save what we touch */
    GLint prevFB = 0, prevProg = 0, prevVao = 0, prevTex = 0, prevAct = 0, prevSamp = 0, vp[4], sc[4];
    GLint bSrc = 0, bDst = 0, bSrcA = 0, bDstA = 0, bEq = 0; GLfloat prevClear[4]; GLboolean prevMask[4];
    GLboolean blendOn = glIsEnabled(GL_BLEND), depthOn = glIsEnabled(GL_DEPTH_TEST), cullOn = glIsEnabled(GL_CULL_FACE),
              stencilOn = glIsEnabled(GL_STENCIL_TEST), scissorOn = glIsEnabled(GL_SCISSOR_TEST);
    if (bindFB) { glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevFB); bindFB(GL_DRAW_FRAMEBUFFER, 0); }
    glGetIntegerv(0x8B8D, &prevProg); glGetIntegerv(0x85B5, &prevVao); glGetIntegerv(0x84E0, &prevAct);
    glGetIntegerv(GL_VIEWPORT, vp); glGetIntegerv(GL_SCISSOR_BOX, sc);
    glGetIntegerv(0x80C9, &bSrc); glGetIntegerv(0x80C8, &bDst); glGetIntegerv(0x80CB, &bSrcA); glGetIntegerv(0x80CA, &bDstA); glGetIntegerv(0x8009, &bEq);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear); glGetBooleanv(GL_COLOR_WRITEMASK, prevMask);
    pglActiveTexture(0x84C0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
    if (pglBindSampler) { glGetIntegerv(0x8919, &prevSamp); pglBindSampler(0, 0); }
    glViewport(0, 0, width, height); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_STENCIL_TEST); glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    /* 1) the channels' fills, drawn first so the frame's rims sit over their edges */
    glEnable(GL_SCISSOR_TEST);
    double tt = GetTickCount64() / 1000.0;
    for (int bar = 0; bar < 2; ++bar) {
        const float* r = bar == 0 ? cfg.hudbar_life : cfg.hudbar_spec;
        float x0, y0, x1, y1; HbMap(width, height, r[0], r[1], &x0, &y0); HbMap(width, height, r[2], r[3], &x1, &y1);
        int X = (int)lroundf(x0), W = (int)lroundf(x1) - X, Y = (int)lroundf(y1), H = (int)lroundf(y0) - Y;
        if (W <= 0 || H <= 0) continue;
        float m;
        if (bar == 0) { static float shown = -1; float want = s_lifeNow / 100.0f; if (want < 0) want = 0; if (want > 1) want = 1;
                        if (shown < 0) shown = want; shown += (want - shown) * 0.15f; m = shown; }
        else { m = s_meter; if (m < 0) m = 0; if (m > 1) m = 1; }
        int fw = (int)(W * m + 0.5f);
        bool full = bar == 1 && m >= 0.999f; float pulse = full ? 0.8f + 0.2f * (float)sin(tt * 6.0) : 1.0f;
        for (int j = 0; j < H; ++j) {                          /* rows: rounded tube shading, bright just above the middle */
            float v = H > 1 ? (float)j / (H - 1) : 0.5f;     /* 0 bottom .. 1 top */
            float lit = 1.0f - fabsf(v - 0.62f) * 1.9f; if (lit < 0) lit = 0; lit = lit * lit;
            glClearColor(0.05f + 0.20f * lit, 0.05f + 0.19f * lit, 0.04f + 0.16f * lit, 1);   /* empty tube */
            glScissor(X, Y + j, W, 1); glClear(GL_COLOR_BUFFER_BIT);
            if (bar == 0) {
                glClearColor(0.03f + 0.55f * lit, 0.30f + 0.62f * lit + 0.12f * v, 0.02f + 0.40f * lit, 1);
                glScissor(X, Y + j, fw, 1); if (fw > 0) glClear(GL_COLOR_BUFFER_BIT);
            } else {
                int col = height >= 900 ? 3 : 2;
                for (int i = 0; i < fw; i += col) {
                    float u = fw > 1 ? (float)i / (fw - 1) : 1.0f;
                    float fl = 0.85f + 0.15f * (float)sin(tt * 9.0 + i * 0.37) * (float)sin(tt * 5.3 + i * 0.11);
                    float rr = (0.62f + 0.30f * u + 0.25f * lit) * fl * pulse, gg = (0.08f + 0.50f * u * u + 0.45f * lit) * fl * pulse, bb = (0.02f + 0.08f * u * u * u + 0.25f * lit * lit) * fl * pulse;
                    glClearColor(rr > 1 ? 1 : rr, gg > 1 ? 1 : gg, bb > 1 ? 1 : bb, 1);
                    glScissor(X + i, Y + j, (i + col > fw) ? fw - i : col, 1); glClear(GL_COLOR_BUFFER_BIT);
                }
            }
        }
    }
    glDisable(GL_SCISSOR_TEST);
    /* 2) the frame picture, alpha blended */
    float x0, y0, x1, y1; HbMap(width, height, 0, 0, &x0, &y0); HbMap(width, height, (float)s_hbW, (float)s_hbH, &x1, &y1);
    float nx0 = x0 / width * 2 - 1, nx1 = x1 / width * 2 - 1, ny0 = y0 / height * 2 - 1, ny1 = y1 / height * 2 - 1;
    float q[16] = { nx0, ny0, 0, 0,  nx1, ny0, 1, 0,  nx0, ny1, 0, 1,  nx1, ny1, 1, 1 };
    glEnable(GL_BLEND); pglBlendEquation(0x8006); pglBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    pglUseProgram(s_hbProg); { static int loc = -2; if (loc == -2) loc = pglGetUniformLocation(s_hbProg, "uTex"); if (loc >= 0) pglUniform1i(loc, 0); }
    GLint prevBuf = 0; glGetIntegerv(0x8894, &prevBuf);
    pglBindVertexArray(s_hbVao); pglBindBuffer(0x8892, s_hbVbo); pglBufferData(0x8892, sizeof(q), q, 0x88E8);
    glBindTexture(GL_TEXTURE_2D, s_hbTex);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    /* restore */
    pglBindBuffer(0x8892, (unsigned)prevBuf); pglBindVertexArray((unsigned)prevVao); pglUseProgram((unsigned)prevProg);
    glBindTexture(GL_TEXTURE_2D, (unsigned)prevTex); if (pglBindSampler) pglBindSampler(0, (unsigned)prevSamp); pglActiveTexture((unsigned)prevAct);
    pglBlendFuncSeparate((unsigned)bSrc, (unsigned)bDst, (unsigned)bSrcA, (unsigned)bDstA); pglBlendEquation((unsigned)bEq);
    if (!blendOn) glDisable(GL_BLEND); if (depthOn) glEnable(GL_DEPTH_TEST); if (cullOn) glEnable(GL_CULL_FACE); if (stencilOn) glEnable(GL_STENCIL_TEST);
    if (scissorOn) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    glScissor(sc[0], sc[1], sc[2], sc[3]); glViewport(vp[0], vp[1], vp[2], vp[3]);
    glColorMask(prevMask[0], prevMask[1], prevMask[2], prevMask[3]); glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
    if (bindFB) bindFB(GL_DRAW_FRAMEBUFFER, (unsigned)prevFB);
    return true;
}
static volatile float s_spT = -1.0f;    /* seconds into the special, -1 when none (for test grabs) */
static bool s_camMgrPaused;
static char s_animGrab[300];   /* test: window grab requested by the animation cycle */             /* camera manager paused by the special (fixed-camera zones) */
static void SaveWindowBmp(const char* path, int W, int H) {
    static PFN_BindFB bfb = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer"); GLint pf = 0;
    if (bfb) { glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &pf); bfb(GL_READ_FRAMEBUFFER, 0); }
    int row = (W * 3 + 3) & ~3; unsigned char* px = new unsigned char[row * H];
    glPixelStorei(GL_PACK_ALIGNMENT, 4); glReadBuffer(GL_BACK); glReadPixels(0, 0, W, H, GL_BGR_EXT, GL_UNSIGNED_BYTE, px);
    if (bfb) bfb(GL_READ_FRAMEBUFFER, (unsigned)pf);
    FILE* fp = fopen(path, "wb");
    if (fp) { BITMAPFILEHEADER fh = {}; BITMAPINFOHEADER ih = {}; ih.biSize = sizeof(ih); ih.biWidth = W; ih.biHeight = H; ih.biPlanes = 1; ih.biBitCount = 24;
        fh.bfType = 0x4D42; fh.bfOffBits = sizeof(fh) + sizeof(ih); fh.bfSize = fh.bfOffBits + row * H;
        fwrite(&fh, sizeof(fh), 1, fp); fwrite(&ih, sizeof(ih), 1, fp); fwrite(px, row * H, 1, fp); fclose(fp); }
    delete[] px;
}
#include "carrie_special.h"
#include "minimap.h"
static volatile bool s_running;
#include "tutorial.h"
#include "lockmark.h"
#include "shot.h"
static int StyleKey() { return cs.key; }
static bool s_timingDirty = true;   /* mod.ini was read: the special timing must be taken again */
static void ShotFrame(int W, int H);
static void DrawDescendHint(int W, int H);
static void DrawReticle(int width, int height, void*) {
    struct Last { int w, h; ~Last() { ShotFrame(w, h); } } last{ width, height };   /* after everything else */
    DrawCarrieFx(width, height);
    if (!DrawHudBar(width, height)) DrawMeter(width, height);
    DrawMinimap(width, height); DrawBlockedX(width, height); DrawTarget(width, height); DrawTutorial(width, height); DrawDescendHint(width, height); DrawToast(width, height); DrawTitleQuit(width, height); DrawButtonPage(width, height); DrawMenuKeys(width, height);
    {   /* test: CV64_THREADS=1 logs every game thread's saved pc/ra twice a second (finds hangs) */
        static int th = -1; static ULONGLONG last; static int count;
        if (th < 0) { char e[8]; th = GetEnvironmentVariableA("CV64_THREADS", e, sizeof(e)) ? 1 : 0; }
        uint8_t* ram = th ? api->GetRDRAM() : nullptr;
        static ULONGLONG t0th; if (ram && !t0th) t0th = GetTickCount64();
        if (ram && GetTickCount64() - t0th > 40000 && GetTickCount64() - last > 500 && count < 4000) { last = GetTickCount64();
            char b[900]; int o = snprintf(b, sizeof(b), "THREADS run %08X |", cv64_rd32(ram, 0x800A0FB0u));
            uint32_t t = cv64_rd32(ram, 0x800A0FACu);
            for (int k = 0; k < 12 && cv64_addr_ok(t, 0x120) && o < 850; ++k, t = cv64_rd32(ram, t + 0x0C)) { ++count;
                o += snprintf(b + o, sizeof(b) - o, " id%d st%d pc %08X ra %08X sp %08X |", (int)cv64_rd32(ram, t + 0x14), cv64_rd16(ram, t + 0x10),
                              cv64_rd32(ram, t + 0x11C), cv64_rd32(ram, t + 0x104), cv64_rd32(ram, t + 0xF4)); }
            api->Log("free_camera", "%s", b); } }
    if (s_animGrab[0]) { SaveWindowBmp(s_animGrab, width, height); s_animGrab[0] = 0; }
    {   /* test: CV64_SPGRAB=dir|t1,t2,... saves the window at those seconds of each special */
        static char spec[300]; static int init; static float lastT = -1; static int shot;
        if (!init) { init = 1; if (!GetEnvironmentVariableA("CV64_SPGRAB", spec, sizeof(spec))) spec[0] = 0; }
        float t = s_spT;
        if (spec[0] && t >= 0) { char* bar = strchr(spec, '|');
            if (bar) for (const char* c = bar + 1; c && *c; ) { float g = (float)atof(c);
                if (lastT < g && t >= g) { char path[MAX_PATH]; snprintf(path, sizeof(path), "%.*s\\sp%03d.bmp", (int)(bar - spec), spec, shot++); SaveWindowBmp(path, width, height); }
                c = strchr(c, ','); if (c) ++c; } }
        lastT = t;
    }
    {   /* test: CV64_OVERLAY_SEQ=dir|f1,f2,... saves the window at those frames after the HUD shows */
        static char spec[300]; static int init, n; if (!init) { init = 1; if (!GetEnvironmentVariableA("CV64_OVERLAY_SEQ", spec, sizeof spec)) spec[0] = 0; }
        char* bar = spec[0] ? strchr(spec, '|') : nullptr;
        if (bar && s_meterShow) { ++n; for (const char* c = bar + 1; c && *c; ) { if (atoi(c) == n) { char path[MAX_PATH]; snprintf(path, sizeof path, "%.*s\\ov%05d.bmp", (int)(bar - spec), spec, n); SaveWindowBmp(path, width, height); } c = strchr(c, ','); if (c) ++c; } }
    }
    {   /* test: CV64_OVERLAY_GRAB=path saves the window (with what the mod draws) once the bar has shown for 3 s */
        static int n; static bool done; char path[260];
        if (!done && s_meterShow && ++n == 180 && GetEnvironmentVariableA("CV64_OVERLAY_GRAB", path, sizeof(path))) {
            done = true; static PFN_BindFB bfb = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer"); GLint pf = 0;
            if (bfb) { glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &pf); bfb(GL_READ_FRAMEBUFFER, 0); }
            int W = width, H = height, row = (W * 3 + 3) & ~3; unsigned char* px = new unsigned char[row * H];
            glPixelStorei(GL_PACK_ALIGNMENT, 4); glReadBuffer(GL_BACK); glReadPixels(0, 0, W, H, GL_BGR_EXT, GL_UNSIGNED_BYTE, px);
            if (bfb) bfb(GL_READ_FRAMEBUFFER, (unsigned)pf);
            FILE* fp = fopen(path, "wb");
            if (fp) { BITMAPFILEHEADER fh = {}; BITMAPINFOHEADER ih = {}; ih.biSize = sizeof(ih); ih.biWidth = W; ih.biHeight = H; ih.biPlanes = 1; ih.biBitCount = 24;
                fh.bfType = 0x4D42; fh.bfOffBits = sizeof(fh) + sizeof(ih); fh.bfSize = fh.bfOffBits + row * H;
                fwrite(&fh, sizeof(fh), 1, fp); fwrite(&ih, sizeof(ih), 1, fp); fwrite(px, row * H, 1, fp); fclose(fp); }
            delete[] px; api->Log("free_camera", "overlay grab %dx%d saved", W, H);
        }
    }
    /* keep the body turned to the aim after the game's own turning step this frame */
    if (st.aimModel) {
        uint8_t* ram = api->GetRDRAM();
        if (ram) cv64_wr16(ram, st.aimModel + MODEL_YAW, (uint16_t)st.aimFace16);
    }
    if (!st.reticle || width <= 0 || height <= 0) return;
    static PFN_BindFB bindFB = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer");
    GLint prevFB = 0, prevScissor[4]; GLfloat prevClear[4]; GLboolean prevMask[4];
    GLboolean scissorOn = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_SCISSOR_BOX, prevScissor);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear);
    glGetBooleanv(GL_COLOR_WRITEMASK, prevMask);
    if (bindFB) { glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevFB); bindFB(GL_DRAW_FRAMEBUFFER, 0); }

    glEnable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    float k = height / 1080.0f;
    int arm = (int)(cfg.reticle_size * k + 0.5f); if (arm < 4) arm = 4;
    int th = (int)(2.0f * k + 0.5f); if (th < 2) th = 2;
    int gap = (int)(5.0f * k + 0.5f); if (gap < 3) gap = 3;
    int ol = 1 + (int)k;                                   /* outline */
    int cx = width / 2, cy = height / 2;
    if (cfg.reticle_style == 1) {
        int unit = (int)(cfg.reticle_size * 2.3f * k + 0.5f); if (unit < 10) unit = 10;
        if (unit != s_crossUnit) BuildCross(unit);
        const float col[5][3] = { {0,0,0}, {0.04f,0.04f,0.05f}, {0.42f,0.44f,0.48f},
                                  {s_lockedDraw ? 0.95f : cfg.reticle_r, s_lockedDraw ? 0.25f : cfg.reticle_g, s_lockedDraw ? 0.2f : cfg.reticle_b}, {0.95f,0.2f,0.15f} };
        int x0 = cx - s_crossCX, y0 = cy - s_crossCY;
        for (int j = 0; j < s_crossH; ++j) {
            const unsigned char* row = s_cross + j * s_crossW;
            int i = 0;
            while (i < s_crossW) {
                unsigned char c = row[i]; int i2 = i + 1;
                while (i2 < s_crossW && row[i2] == c) ++i2;
                if (c) { glClearColor(col[c][0], col[c][1], col[c][2], 1.0f); FillRect(x0 + i, y0 + j, i2 - i, 1); }
                i = i2;
            }
        }
    } else
    for (int pass = 0; pass < 2; ++pass) {
        int o = pass == 0 ? ol : 0;
        if (pass == 0) glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        else if (s_lockedDraw) glClearColor(0.95f, 0.25f, 0.2f, 1.0f);
        else glClearColor(cfg.reticle_r, cfg.reticle_g, cfg.reticle_b, 1.0f);
        FillRect(cx + gap - o, cy - th / 2 - o, arm + 2 * o, th + 2 * o);          /* right */
        FillRect(cx - gap - arm - o, cy - th / 2 - o, arm + 2 * o, th + 2 * o);    /* left  */
        FillRect(cx - th / 2 - o, cy + gap - o, th + 2 * o, arm + 2 * o);          /* up    */
        FillRect(cx - th / 2 - o, cy - gap - arm - o, th + 2 * o, arm + 2 * o);    /* down  */
        FillRect(cx - th / 2 - o, cy - th / 2 - o, th + 2 * o, th + 2 * o);        /* dot   */
    }

    if (bindFB) bindFB(GL_DRAW_FRAMEBUFFER, (unsigned)prevFB);
    glColorMask(prevMask[0], prevMask[1], prevMask[2], prevMask[3]);
    glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
    glScissor(prevScissor[0], prevScissor[1], prevScissor[2], prevScissor[3]);
    if (!scissorOn) glDisable(GL_SCISSOR_TEST);
}

static float IniF(const char* ini, const char* sec, const char* key, float def) {
    char buf[64], d[64];
    snprintf(d, sizeof(d), "%g", def);
    GetPrivateProfileStringA(sec, key, d, buf, sizeof(buf), ini);
    return (float)atof(buf);
}
static int IniI(const char* ini, const char* sec, const char* key, int def) {
    return GetPrivateProfileIntA(sec, key, def, ini);
}

static inline uint8_t* ExePtr(uintptr_t rva) { return (uint8_t*)(api->exe_base + rva); }

static float WrapDeg(float a) {
    while (a > 180.0f) a -= 360.0f;
    while (a < -180.0f) a += 360.0f;
    return a;
}

static bool ValidVec(float x, float y, float z) {
    return isfinite(x) && isfinite(y) && isfinite(z) && fabsf(x) < 1e6f && fabsf(y) < 1e6f && fabsf(z) < 1e6f;
}

/* Installs the eye-override stub if the game code does not have it yet
 * (first time in gameplay, and again after a reset reloads the code). */
static bool EnsureCameraHook(uint8_t* ram) {
    uint32_t jal = cv64_rd32(ram, ADDR_CALL_SITE);
    if (jal == JAL_TO_STUB) {
        bool same = true;
        for (size_t i = 0; i < sizeof(STUB) / sizeof(STUB[0]) && same; ++i)
            same = cv64_rd32(ram, ADDR_HOOK_STUB + (uint32_t)i * 4) == STUB[i];
        if (same) return true;
    }
    if (jal != JAL_ORIGINAL && jal != JAL_TO_STUB) {
        static bool logged;
        if (!logged) { api->Log("free_camera", "unexpected instruction %08X at %08X, camera hook not installed", jal, ADDR_CALL_SITE); logged = true; }
        return false;
    }
    for (size_t i = 0; i < sizeof(STUB) / sizeof(STUB[0]); ++i)
        cv64_wr32(ram, ADDR_HOOK_STUB + (uint32_t)i * 4, STUB[i]);
    for (uint32_t off = 0; off <= 0x18; off += 4)
        cv64_wr32(ram, ADDR_HOOK_EYE + off, 0);
    for (uint32_t off = 0x40; off <= 0x58; off += 4)
        cv64_wr32(ram, ADDR_HOOK_EYE + off, 0);
    for (uint32_t off = 0x60; off <= 0x80; off += 4)   /* whip pitch data */
        cv64_wr32(ram, ADDR_HOOK_EYE + off, 0);
    for (uint32_t off = 0x90; off <= 0xC8; off += 4)   /* dodge y pin, aim yaw pin, twist, hip yaw */
        cv64_wr32(ram, ADDR_HOOK_EYE + off, 0);
    cv64_wr32(ram, ADDR_CALL_SITE, JAL_TO_STUB);

    typedef void (*InvalidateFn)(void* r4300, uint32_t address, size_t size);
    InvalidateFn invalidate = (InvalidateFn)ExePtr(RVA_INVALIDATE_CODE);
    void* r4300 = ExePtr(RVA_G_DEV);
    invalidate(r4300, ADDR_CALL_SITE, 4);
    invalidate(r4300, ADDR_HOOK_STUB, sizeof(STUB));
    api->Log("free_camera", "camera hook installed (stub at %08X, JAL patched at %08X)", ADDR_HOOK_STUB, ADDR_CALL_SITE);
    return true;
}

/* --- whip hit follows the aim pitch ---------------------------------------
 * The whip's collider has flag 0x20 (the game's own position update is skipped:
 * the whip code writes the hit position itself). The camera stub runs after that
 * and before this frame's hit test, so it raises/lowers the hit sphere by
 * (distance ahead of the player) * (slope of the reticle ray), using the data
 * the input callback leaves at ADDR_WHIP. Only game data is changed.
 * (Redirecting the position function through its pointer table, or calling game
 * code from a stub with a direct J/JAL, hung the emulator's recompiler.) */
static const uint32_t ADDR_WHIP        = 0x80600560u;   /* on, entry, Cx, Cz, Fx, Fz, k; 0x57C last y, 0x580 base y */
static const uint32_t ADDR_ATARI_TABLE = 0x800D8248u;   /* 128 x 0x9C */

static uint32_t FindWhipCollider(uint8_t* ram, uint32_t playerRoot) {
    for (int i = 0; i < 128; ++i) {
        uint32_t e = ADDR_ATARI_TABLE + (uint32_t)i * 0x9C;
        uint16_t fl = cv64_rd16(ram, e);
        if ((fl & 0x1000) == 0 || (fl & 0x100) == 0) continue;   /* 0x60 toggles within a frame */
        if (cv64_rdf(ram, e + 0x24) != 45.0f) continue;
        uint32_t m = cv64_rd32(ram, e + 0x2C);
        for (int d = 0; d < 12 && cv64_addr_ok(m, 0x60); ++d) {
            if (m == playerRoot) return e;
            m = cv64_rd32(ram, m + 0x10);
        }
    }
    return 0;
}

/* --- torso tilt ---------------------------------------------------------
 * Reinhardt's arm chain: whip attach point (type 0x8060) -> hand -> forearm ->
 * upper arm -> chest -> pelvis -> root. The camera stub adds a delta to one angle
 * of the chest bone each frame, after the animation wrote it. */
static uint32_t FindNodeOfType(uint8_t* ram, uint32_t m, uint16_t type, int depth, int* budget) {
    while (cv64_addr_ok(m, 0x60) && (*budget)-- > 0) {
        if (cv64_rd16(ram, m) == type) return m;
        if (depth < 24) {
            uint32_t r = FindNodeOfType(ram, cv64_rd32(ram, m + 0x0C), type, depth + 1, budget);
            if (r) return r;
        }
        m = cv64_rd32(ram, m + 0x08);
    }
    return 0;
}

/* Player transparency: the game fades a figure through its primitive colour alpha
 * when the node type allows it (0x0400) and the flag applies it (0x0800). Every node
 * of the player's hierarchy gets that while the camera is close; the original type,
 * flags and colour come back after. */
/* The player is opening a door (flag 0x40 from the use button to the last step, or the camera's own door view): the game walks
 * him through along his body's direction. Nothing here may turn, pause or aim him meanwhile, or he misses the door. */
static bool DoorOpening(uint8_t* ram) {
    static ULONGLONG since; uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), cd = cv64_rd32(ram, ADDR_CAMERA_MGR + 0x34);
    bool on = cv64_addr_ok(pd, 0x80) && ((cv64_rd32(ram, pd + 4) & 0x40) || (cv64_addr_ok(cd, 8) && cv64_rd32(ram, cd) == 3));
    ULONGLONG n = GetTickCount64(); if (!on) { since = 0; return false; } if (!since) { since = n; static int lg; if (lg++ < 60) api->Log("free_camera", "door: opening, aim and lock wait"); }
    return n - since < 15000;      /* never longer: a flag left behind must not take the aim away */
}
/* A door standing between the free camera and the player (he has just walked through, the view follows from behind) is not
 * drawn until it is out of the way. The game sets a door's hide bit itself every frame, so its display list is pointed at
 * its own end instead: nothing is drawn, the door stays solid. */
struct DoorHid { uint32_t o, m, dl, end; };
static uint32_t DoorDlEnd(uint8_t* ram, uint32_t m) {
    uint32_t dl = cv64_rd32(ram, m + 0x34), fid = cv64_rd32(ram, m + 0x3C); if ((dl >> 24 & 0x0F) != 6 || fid == 0 || fid > 0x200) return 0;
    uint32_t base = cv64_rd32(ram, 0x80387DB8u + fid * 4); if (!cv64_addr_ok(base, 0x100)) return 0;
    for (uint32_t off = dl & 0x00FFFFFFu, k = 0; k < 800 && cv64_addr_ok(base + off, 8); ++k, off += 8) if (cv64_rd32(ram, base + off) == 0xDF000000u && cv64_rd32(ram, base + off + 4) == 0) return 0x06000000u | off;   /* without 0x40000000: that bit means "address of a list of lists" */
    return 0;
} static DoorHid s_doorHid[8]; static int s_doorHidN; static bool s_doorCalled;
static void DoorSee(uint8_t* ram, const float* eye, const float* pl) {
    DoorHid keep[8]; int kn = 0;
    if (eye && !DoorOpening(ram)) for (int i = 0; i < 384 && kn < 8; ++i) {
        uint32_t o = 0x80342060u + (uint32_t)i * 0x74u; if ((cv64_rd16(ram, o) & 0x7FF) != 0x18D) continue;
        uint32_t m = cv64_rd32(ram, o + 0x24), c = cv64_rd32(ram, o + 0x70); if (!cv64_addr_ok(m, 0x60) || !cv64_addr_ok(c, 0x10)) continue;
        float x = cv64_rdf(ram, m + 0x40), y = cv64_rdf(ram, m + 0x44), z = cv64_rdf(ram, m + 0x48), a = (int16_t)cv64_rd16(ram, c + 0x0C) * 3.14159265f / 32768.0f, nx = sinf(a), nz = cosf(a);
        float de = (eye[0] - x) * nx + (eye[2] - z) * nz, dp = (pl[0] - x) * nx + (pl[2] - z) * nz; if (de * dp >= 0 || fabsf(pl[1] - y) > 45) continue;
        DoorHid h = {}; for (int k = 0; k < s_doorHidN; ++k) if (s_doorHid[k].o == o && s_doorHid[k].m == m) h = s_doorHid[k];
        float t = de / (de - dp), hx = eye[0] + (pl[0] - eye[0]) * t - x, hz = eye[2] + (pl[2] - eye[2]) * t - z, lim = h.m ? 30.0f : 24.0f; if (hx * hx + hz * hz > lim * lim) continue;
        if (!h.m) { h = { o, m, cv64_rd32(ram, m + 0x34), DoorDlEnd(ram, m) }; static int lg; if (lg++ < 40) api->Log("free_camera", "door: in front of the view, not drawn (list %08X end %08X)", h.dl, h.end); if (!h.end) continue; cv64_wr32(ram, m + 0x34, h.end); }
        keep[kn++] = h;
    }
    for (int k = 0; k < s_doorHidN; ++k) { bool still = false; for (int j = 0; j < kn; ++j) if (keep[j].m == s_doorHid[k].m) still = true; const DoorHid& h = s_doorHid[k];
        if (!still && (cv64_rd16(ram, h.o) & 0x7FF) == 0x18D && cv64_rd32(ram, h.o + 0x24) == h.m && cv64_rd32(ram, h.m + 0x34) == h.end) cv64_wr32(ram, h.m + 0x34, h.dl); }
    for (int j = 0; j < kn; ++j) s_doorHid[j] = keep[j]; s_doorHidN = kn;
}
struct FadeNode { uint32_t m; uint16_t type, flags; uint32_t prim, env; };
static FadeNode s_fade[96];
static int s_fadeN, s_fadeAlpha = 255;
static bool s_fadeCalled;
static uint32_t s_fadeRoot;
static void FadeCollect(uint8_t* ram, uint32_t m, int depth, int* budget) {
    while (cv64_addr_ok(m, 0x60) && (*budget)-- > 0 && s_fadeN < 96) {
        s_fade[s_fadeN++] = { m, cv64_rd16(ram, m), cv64_rd16(ram, m + 2), cv64_rd32(ram, m + 0x14), cv64_rd32(ram, m + 0x18) };
        if (depth < 24) FadeCollect(ram, cv64_rd32(ram, m + 0x0C), depth + 1, budget);
        m = cv64_rd32(ram, m + 0x08);
    }
}
/* The player's own display lists set an opaque render mode (G_SETOTHERMODE_L) and a
 * combiner whose alpha is the texture alpha. While the fade is on, each render mode
 * becomes translucent (ZB_XLU_SURF2, cycle 1 kept) and the combiner's second-cycle
 * alpha becomes COMBINED * ENVIRONMENT, the colour the figure drawer sets from
 * Model+0x18 when flag 0x0400 is on. Originals are kept and put back afterwards. */
struct DlPatch { uint32_t addr, orig; };
static DlPatch s_dlp[256];
static int s_dlpN;
static uint32_t s_dlpRoot;
static void DlPatchApply(uint8_t* ram, uint32_t root) {
    if (s_dlpRoot == root && s_dlpN) return;
    s_dlpN = 0; s_dlpRoot = root;
    uint32_t fid = cv64_rd32(ram, root + 0x3C);
    if (fid == 0 || fid > 0x200) return;
    uint32_t base = cv64_rd32(ram, 0x80387DB8u + fid * 4);
    if (!cv64_addr_ok(base, 0x100)) return;
    for (int i = 0; i < s_fadeN && s_dlpN < 250; ++i) {
        uint32_t dl = cv64_rd32(ram, s_fade[i].m + 0x34);
        if ((dl & 0x40000000u) || ((dl >> 24) & 0x0F) != 6) continue;
        uint32_t a = base + (dl & 0x00FFFFFFu);
        for (int k = 0; k < 600 && cv64_addr_ok(a, 8) && s_dlpN < 250; ++k, a += 8) {
            uint32_t w0 = cv64_rd32(ram, a), w1 = cv64_rd32(ram, a + 4);
            uint8_t op = (uint8_t)(w0 >> 24);
            if (op == 0xDF) break;
            if (w0 == 0xE200001Cu) {
                bool dup = false; for (int j = 0; j < s_dlpN; ++j) if (s_dlp[j].addr == a + 4) dup = true;
                if (dup) continue;
                s_dlp[s_dlpN++] = { a + 4, w1 };
                cv64_wr32(ram, a + 4, (w1 & 0xCCCC0000u) | 0x00104DD8u);
            } else if (op == 0xFC) {
                bool dup = false; for (int j = 0; j < s_dlpN; ++j) if (s_dlp[j].addr == a + 4) dup = true;
                if (dup) continue;
                s_dlp[s_dlpN++] = { a + 4, w1 };
                uint32_t n = w1 & ~((7u << 21) | (7u << 18) | (7u << 3) | 7u);
                n |= (0u << 21) | (5u << 18) | (7u << 3) | 7u;   /* (COMBINED - 0) * ENV + 0 */
                cv64_wr32(ram, a + 4, n);
            }
        }
    }
    api->Log("free_camera", "player fade: %d display list commands made translucent (file %u)", s_dlpN, fid);
}
static void DlPatchRestore(uint8_t* ram) {
    for (int i = 0; i < s_dlpN; ++i) cv64_wr32(ram, s_dlp[i].addr, s_dlp[i].orig);
    s_dlpN = 0; s_dlpRoot = 0;
}

static void FadeRestore(uint8_t* ram) {
    DlPatchRestore(ram);
    for (int i = 0; i < s_fadeN; ++i) {
        uint32_t m = s_fade[i].m;
        if (!cv64_addr_ok(m, 0x60)) continue;
        cv64_wr16(ram, m, (uint16_t)((s_fade[i].type & 0x7FFF) | (cv64_rd16(ram, m) & 0x8000)));   /* hidden or not is the game's business: doors hide him and show him again while the fade is on */
        cv64_wr16(ram, m + 2, s_fade[i].flags);
        cv64_wr32(ram, m + 0x14, s_fade[i].prim);
        cv64_wr32(ram, m + 0x18, s_fade[i].env);
    }
    s_fadeN = 0; s_fadeRoot = 0; s_fadeAlpha = 255;
}
static void PlayerFade(uint8_t* ram, int alpha) {
    s_fadeCalled = true;
    uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
    uint32_t root = cv64_addr_ok(pd, 0x10) ? cv64_rd32(ram, pd + PD_MODEL) : 0;
    if (alpha >= 255 || !cv64_addr_ok(root, 0x60)) {
        if (s_fadeN && cv64_addr_ok(root, 0x60) && root == s_fadeRoot) FadeRestore(ram);
        else if (root != s_fadeRoot) { s_fadeN = 0; s_fadeRoot = 0; s_fadeAlpha = 255; s_dlpN = 0; s_dlpRoot = 0; }
        return;
    }
    if (root != s_fadeRoot) {
        s_fadeN = 0; s_fadeRoot = root;
        int budget = 200;
        FadeCollect(ram, root, 0, &budget);
        api->Log("free_camera", "player fade on (%d nodes)", s_fadeN);
    }
    DlPatchApply(ram, root);
    for (int i = 0; i < s_fadeN; ++i) {
        uint32_t m = s_fade[i].m;
        uint16_t t = cv64_rd16(ram, m);
        if (t & 0x8000) continue;                            /* hidden node */
        cv64_wr16(ram, m, (uint16_t)(t | 0x0400));
        cv64_wr16(ram, m + 2, (uint16_t)(cv64_rd16(ram, m + 2) | cfg.fade_flags));
        cv64_wr32(ram, m + 0x14, 0xFFFFFF00u | (uint32_t)alpha);
        cv64_wr32(ram, m + 0x18, 0xFFFFFF00u | (uint32_t)alpha);
    }
    s_fadeAlpha = alpha;
}

static uint32_t FindTorsoBone(uint8_t* ram, uint32_t root) {
    static uint32_t cachedRoot, cachedBone;
    if (root == cachedRoot && cachedBone && cv64_addr_ok(cachedBone, 0x60)) return cachedBone;
    int budget = 400;
    uint32_t n;
    if (s_char == 1) {   /* Carrie has no whip attach node: chest = first child of the pelvis */
        uint32_t pel = cv64_rd32(ram, root + 0x0C);
        n = cv64_addr_ok(pel, 0x60) ? cv64_rd32(ram, pel + 0x0C) : 0;
    } else {
        n = FindNodeOfType(ram, cv64_rd32(ram, root + 0x0C), 0x8060, 0, &budget);
        for (int i = 0; i < cfg.torso_bone_up && cv64_addr_ok(n, 0x60); ++i) n = cv64_rd32(ram, n + 0x10);
    }
    if (!cv64_addr_ok(n, 0x60)) n = 0;
    if (n != cachedBone) api->Log("free_camera", "torso bone %08X (root %08X)", n, root);
    cachedRoot = root; cachedBone = n;
    return n;
}

/* The whip is its own figure: a work object, then the figure root (type 0x2040,
 * flags 0xB000), a base node (0x1040) and a chain of segments (0x0040). The work
 * object sits in the model pool right before the root; at the start of each swing
 * the game stores the swing direction at work+0x54 (x, y, z) with y = 0, and the
 * root matrix is built from that vector every frame (0x80003A40). Giving the vector
 * a vertical part points the whole whip up or down. Data only, no code change. */
static uint32_t FindWhipWork(uint8_t* ram, float plx, float plz) {
    for (int i = 1; i < 0x200; ++i) {
        uint32_t m = 0x8034EAB8u + (uint32_t)i * 0xA8;
        if (cv64_rd16(ram, m) != 0x2040 || cv64_rd16(ram, m + 2) != 0xB000) continue;
        uint32_t c = cv64_rd32(ram, m + 0x0C);
        if (!cv64_addr_ok(c, 0xA8) || cv64_rd16(ram, c) != 0x1040) continue;
        int segs = 0;
        for (uint32_t c2 = cv64_rd32(ram, c + 0x0C); segs < 16 && cv64_addr_ok(c2, 0xA8) && cv64_rd16(ram, c2) == 0x0040; c2 = cv64_rd32(ram, c2 + 0x0C)) ++segs;
        if (segs < 6) continue;
        float dx = cv64_rdf(ram, m + 0x40) - plx, dz = cv64_rdf(ram, m + 0x48) - plz;
        if (dx * dx + dz * dz > 40.0f * 40.0f) continue;
        uint32_t w = m - 0xA8;
        if (cv64_rd32(ram, w + 0x0C) != m) continue;
        return w;
    }
    return 0;
}

/* Reinhardt's moving state asks 0x803D5EA4 every frame whether to turn around: when
 * the stick direction (0x800D79CE) and the body yaw differ by more than the floats at
 * 0x803DD740/0x803DD744 (-+20025, about 110 degrees) it starts the quick 180 turn.
 * While aiming those limits are pushed out of reach, so walking backwards keeps the
 * body toward the aim. Data only; the code is checked first so another character's
 * overlay (other addresses) is left alone. */
/* per character (index = save.character): Carrie's overlay has the same code
 * 0x6D4 bytes further on, her limits at 0x803DDD00/04 */
/* relThr: the stick-released test (stick magnitude < 0.09, a double) right after the
 * angle test also starts the turn-around, so switching sides through the centre turned
 * the body around; while aiming it is set below zero. relChk/relOp = its ldc1. */
struct TurnSites { uint32_t limLo, limHi, chk0, chk1, chk2, op1, op2; uint32_t yaw[3]; uint32_t relThr, relChk, relOp; };
static const TurnSites TURN_SITES[2] = {
    { 0x803DD740u, 0x803DD744u, 0x803D5EF0u, 0x803D5EF8u, 0x803D5F24u, 0xC426D740u, 0xC428D744u,
      { 0x803D66D0u, 0x803D68E8u, 0x803D6C68u }, 0x803DD748u, 0x803D5F6Cu, 0xD432D748u },
    { 0x803DDD00u, 0x803DDD04u, 0x803D65C4u, 0x803D65CCu, 0x803D65F8u, 0xC426DD00u, 0xC428DD04u,
      { 0x803D6DA4u, 0x803D6FBCu, 0x803D733Cu }, 0x803DDD08u, 0x803D6640u, 0xD432DD08u },
};
/* The start, walk and run sub-states also turn the body 25% toward the movement every
 * frame (sh ..., 0x4E(root)); the drawing is built right after, inside the game logic,
 * so that turn shows. While aiming those three stores become NOPs (the recompiled
 * code is invalidated) and the mod keeps the yaw on the aim; released, they come back. */
static const uint32_t YAW_OPS[3] = { 0xA52B004Eu /* sub-state 1 */, 0xA52D004Eu /* walk */, 0xA52D004Eu /* run */ };
static void YawWritesEnable(uint8_t* ram, bool enable) {
    const TurnSites& t = TURN_SITES[s_char];
    typedef void (*InvalidateFn)(void* r4300, uint32_t address, size_t size);
    InvalidateFn invalidate = (InvalidateFn)ExePtr(RVA_INVALIDATE_CODE);
    void* r4300 = ExePtr(RVA_G_DEV);
    for (int i = 0; i < 3; ++i) {
        uint32_t a = t.yaw[i], op = YAW_OPS[i];
        uint32_t cur = cv64_rd32(ram, a), want = enable ? op : 0u;
        if (cur == want || (cur != op && cur != 0u)) continue;
        cv64_wr32(ram, a, want);
        invalidate(r4300, a, 4);
    }
}

/* The game's lock-on: while a target is marked (enemyTargetData flag 0x2) the whip
 * attack turns Reinhardt toward it (0x803DBBD0) and the attack aims at it (0x803D93F0).
 * While aiming, those two tests read "no target" (andi ...,0x2 -> andi ...,0) so the
 * whip goes where the reticle points; the mod's own wheel lock replaces it. */
static const struct { uint32_t addr, op; } GAME_LOCK_TESTS[] = {
    { 0x803DBBD0u, 0x33090002u },
    { 0x803D93F0u, 0x31CF0002u },
};
static void GameLockEnable(uint8_t* ram, bool enable) {
    typedef void (*InvalidateFn)(void* r4300, uint32_t address, size_t size);
    InvalidateFn invalidate = (InvalidateFn)ExePtr(RVA_INVALIDATE_CODE);
    void* r4300 = ExePtr(RVA_G_DEV);
    for (const auto& y : GAME_LOCK_TESTS) {
        uint32_t off = y.op & 0xFFFF0000u;
        uint32_t cur = cv64_rd32(ram, y.addr), want = enable ? y.op : off;
        if (cur == want || (cur != y.op && cur != off)) continue;
        cv64_wr32(ram, y.addr, want);
        invalidate(r4300, y.addr, 4);
    }
}

/* the game's list of lock-on candidates: count at 0x800D7FC0, 8-byte entries
 * { u16 flags (1 = active), pad, Object* } from 0x800D7FC4 (enemyTargetGfx 0x8002594C) */
static bool EnemyPoint(uint8_t* ram, uint32_t o, float* x, float* y, float* z) {
    uint32_t d = cv64_rd32(ram, o + 0x28); if (!cv64_addr_ok(d, 0x0C)) return false;
    uint32_t a = cv64_rd32(ram, d + 8);   if (!cv64_addr_ok(a, 0x88)) return false;
    uint16_t fl = cv64_rd16(ram, a); if (!(fl & 0x3000)) return false;
    uint32_t p1, p2, sh;
    if (fl & 0x1000) { if (!(fl & 0x60)) return false; p1 = a + 0x70; p2 = a + 0x7C; sh = a; }
    else {
        uint32_t b = cv64_rd32(ram, a + 0x64); if (!cv64_addr_ok(b, 0x58)) return false;
        if (!(cv64_rd16(ram, b) & 0x60)) return false;
        p1 = b + 0x40; p2 = b + 0x4C; sh = b;
    }
    *x = cv64_rdf(ram, p1); *y = cv64_rdf(ram, p1 + 4); *z = cv64_rdf(ram, p1 + 8);
    if ((cv64_rd16(ram, sh) & 7) == 1) {
        *x += (cv64_rdf(ram, p2) - *x) * 0.5f; *y += (cv64_rdf(ram, p2 + 4) - *y) * 0.5f; *z += (cv64_rdf(ram, p2 + 8) - *z) * 0.5f;
    }
    return ValidVec(*x, *y, *z);
}
/* the exe's bindings (patches\\cv64_input.ini, Button_6..9 = C-up, C-down, C-left, C-right):
 * a keyboard virtual key and an XInput button mask each */
static int s_cKey[4], s_cPad[4]; static bool s_cLoaded;
static bool CButtonPhysicallyHeld(int i) {
    if (!s_cLoaded) {
        s_cLoaded = true;
        char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, MAX_PATH);
        char* sl = strrchr(exe, '\\'); if (sl) *sl = 0;
        char ini[MAX_PATH]; snprintf(ini, sizeof(ini), "%s\\patches\\cv64_input.ini", exe);
        static const int defKey[4] = { 'I', 'K', 'J', 'L' };
        for (int k = 0; k < 4; ++k) {
            char name[32], buf[32];
            snprintf(name, sizeof(name), "Button_%d_Keyboard", 6 + k);
            s_cKey[k] = GetPrivateProfileIntA("Default", name, defKey[k], ini);
            snprintf(name, sizeof(name), "Button_%d_Gamepad", 6 + k);
            GetPrivateProfileStringA("Default", name, "0", buf, sizeof(buf), ini);
            s_cPad[k] = (int)strtol(buf, nullptr, 0);
        }
    }
    if (s_cKey[i] > 0 && (GetAsyncKeyState(s_cKey[i]) & 0x8000)) return true;
    if (s_cPad[i]) {
        PadNow p; if (PadState(&p) && (p.btn & s_cPad[i])) return true;
    }
    return false;
}

static short s_padRX;
static WORD PadButtons() { PadNow p; bool on = PadState(&p); s_padRX = on ? p.rx : 0; return p.btn; }   /* the controller itself, for buttons the exe does not map */

/* aim ray: where the reticle line meets the map (walls, columns, ground) */
static float s_aimHit[3]; static bool s_aimHitValid; static LONGLONG s_aimHitTick;
static float s_lastHolyV[3];
static float s_camRight[2] = { 1.0f, 0.0f };
static float s_lastHolyT[3]; static bool s_lastHolyLob;
static float s_lockPos[3]; static bool s_lockPosValid;
static float s_playerPos[3]; static bool s_playerValid;
static char s_lastTri[200];
static float s_floorY; static ULONGLONG s_floorUntil; static float s_floorLiftCur;

/* --- subweapons toward the reticle. Knife (0x7B), axe (0x7C) and cross (0x7D) keep a
 * work block at obj+0x70: position (+0) and velocity per game frame (+0x18), filled by
 * their init; the first poll after the throw sees them unmoved (function timer at +8
 * still 0 or 1). obj+0x40 is the auto-aim target the projectile homes on.
 * Holy water is an effect thrown from the hand with a start velocity the attack code
 * builds at sp+0x5C (7.67 ahead per frame + playerData+0x74, 0x803DBD50..74); while
 * aiming those loads read the mod's velocity at 0x80600700 instead. --- */
static const uint32_t ADDR_HOLY_TARGET = 0x80600700u;
static const struct { uint32_t addr, op, patched; } HOLY_PATCH[] = {
    { 0x803DBD50u, 0xC4700074u, 0x3C0D8060u },   /* lwc1 f16,0x74(v1)  -> lui  t5,0x8060      */
    { 0x803DBD54u, 0x46103100u, 0xC5A40700u },   /* add.s f4,f6,f16    -> lwc1 f4,0x700(t5)   */
    { 0x803DBD5Cu, 0xC46A0078u, 0xC5A60704u },   /* lwc1 f10,0x78(v1)  -> lwc1 f6,0x704(t5)   */
    { 0x803DBD60u, 0x460A4180u, 0x00000000u },   /* add.s f6,f8,f10    -> nop                 */
    { 0x803DBD6Cu, 0xC470007Cu, 0xC5A40708u },   /* lwc1 f16,0x7C(v1)  -> lwc1 f4,0x708(t5)   */
    { 0x803DBD70u, 0x46109100u, 0x00000000u },   /* add.s f4,f18,f16   -> nop                 */
};
static void HolyTargetEnable(uint8_t* ram, bool on) {
    bool allOrig = true, allPatched = true;
    for (const auto& h : HOLY_PATCH) { uint32_t c = cv64_rd32(ram, h.addr); allOrig &= c == h.op; allPatched &= c == h.patched; }
    if ((on && !allOrig) || (!on && !allPatched)) return;   /* already there, or not Reinhardt's code */
    typedef void (*InvalidateFn)(void* r4300, uint32_t address, size_t size);
    InvalidateFn invalidate = (InvalidateFn)ExePtr(RVA_INVALIDATE_CODE);
    void* r4300 = ExePtr(RVA_G_DEV);
    for (const auto& h : HOLY_PATCH) { cv64_wr32(ram, h.addr, on ? h.patched : h.op); invalidate(r4300, h.addr, 4); }
    static int logs;
    if (logs++ < 20) api->Log("free_camera", "holy water landing point %s", on ? "follows the reticle" : "back to the game's");
}
/* projectiles already handled. The game reuses the same object slot and data block
 * for the next throw, so an entry is dropped once its object is gone, and a timer
 * that went back down means a new throw in the same slot. */
struct SubSeen { uint32_t obj, data; uint8_t timer; };
static SubSeen s_subSeen[24]; static int s_subSeenPos;
static void SubSeenPrune(uint8_t* ram) {
    for (auto& e : s_subSeen) {
        if (!e.obj) continue;
        int id = cv64_rd16(ram, e.obj) & 0x7FF;
        if (id < 0x7B || id > 0x7D || cv64_rd32(ram, e.obj + 0x70) != e.data) e.obj = 0;
    }
}
static bool SubWasSeen(uint8_t* ram, uint32_t o, uint32_t d) {
    uint8_t t = cv64_rd8(ram, o + 8);
    for (auto& e : s_subSeen) if (e.obj == o && e.data == d) {
        /* new throw in the same slot: flying again (function 1) with a timer that went
         * back down (a hit also restarts the timer, under another function) */
        if (t < e.timer && cv64_rd8(ram, o + 9) == 1) { e.obj = 0; break; }
        e.timer = t; return true;
    }
    s_subSeen[s_subSeenPos] = { o, d, t }; s_subSeenPos = (s_subSeenPos + 1) % 24;
    return false;
}
struct StraightKnife { uint32_t obj, data; float vy; };
static StraightKnife s_knives[8];
/* the thrown bottle: found in RAM by its start velocity (+0 vx, +4 vy, +8 vz,
 * +0x20 fall -0.169, +0x28 position). A bottle that hits a wall or column bounces
 * back in the game and never breaks; the mod drops it straight down there so it
 * breaks at the foot of what it hit. */
static struct { LONGLONG searchUntil; uint32_t block; float v[3]; LONGLONG start; uint32_t spin[4]; float t[3]; bool lob, moved, straight; float sv[3]; LONGLONG windUntil; uint8_t windWritten; bool skipped; LONGLONG holdUntil; float hp[3], relV[3]; } s_holy;
static void HolyImpact(uint8_t* ram, float groundY) {
    (void)groundY;
    /* the bottle leaves the hand ~0.3 s after the throw starts */
    /* the throw animation lets the bottle go at keyframe 6 (~0.33 s after the button:
     * arm back, then forward). While aiming it starts at a later keyframe, so the
     * bottle leaves the hand right after the button. animation_info is at
     * playerData+0x14: current keyframe +0x17, interpolation frame +0x18. */
    if (!s_holy.block && !s_holy.skipped && GetTickCount64() < s_holy.windUntil && cfg.holy_skip_kf > 0) {
        uint32_t pdW = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        if (cv64_addr_ok(pdW, 0x20) && (cv64_rd32(ram, pdW + 4) & 0x2000)) {
            uint8_t& kf = ram[((pdW + 0x17) & 0x7FFFFF) ^ 3];
            if (kf < (uint8_t)cfg.holy_skip_kf) {
                static int kl; if (kl++ < 10) api->Log("free_camera", "holy water wind-up skipped: keyframe %d -> %d", kf, cfg.holy_skip_kf);
                kf = (uint8_t)cfg.holy_skip_kf; ram[((pdW + 0x18) & 0x7FFFFF) ^ 3] = 0;
            }
            s_holy.skipped = true;
        }
    }
    if (!s_holy.block && GetTickCount64() < s_holy.searchUntil) {
        /* the fall constant at +0x20 and a position by the player's hand at +0x28 */
        for (uint32_t a = 0x80100000u; a < 0x80400000u - 0x40; a += 4) {
            if (fabsf(cv64_rdf(ram, a + 0x20) + 0.16897f) > 0.001f) continue;
            if (cv64_rdf(ram, a + 0x10) != 3.5f) continue;                  /* the bottle's radius */
            float qx = cv64_rdf(ram, a + 0x34) - s_playerPos[0], qz = cv64_rdf(ram, a + 0x3C) - s_playerPos[2];
            if (qx * qx + qz * qz > 60.0f * 60.0f) continue;                 /* previous position too */
            float bx = cv64_rdf(ram, a + 0x28), bz = cv64_rdf(ram, a + 0x30);
            float ddx = bx - s_playerPos[0], ddz = bz - s_playerPos[2];
            if (ddx * ddx + ddz * ddz > 60.0f * 60.0f) continue;
            /* flying the thrown way at about the thrown speed */
            float wx = cv64_rdf(ram, a), wz = cv64_rdf(ram, a + 8);
            float w = sqrtf(wx * wx + wz * wz), t0 = sqrtf(s_holy.v[0] * s_holy.v[0] + s_holy.v[2] * s_holy.v[2]);
            if (t0 < 0.05f || w < 0.6f * t0 || w > 1.05f * t0) continue;
            if ((wx * s_holy.v[0] + wz * s_holy.v[2]) < 0.97f * w * t0) continue;
            float wy = cv64_rdf(ram, a + 4);
            if (wy > s_holy.v[1] + 0.01f || wy < s_holy.v[1] - 3.0f) continue;
            s_holy.block = a; s_holy.start = GetTickCount64();
            for (int k = 0; k < 4; ++k) s_holy.spin[k] = cv64_rd32(ram, a - 0x38 + k * 4);
            static int fl; if (fl++ < 10) api->Log("free_camera", "holy water bottle found at %08X, age counter %.2f, %llu ms after the throw", a, cv64_rdf(ram, a - 0x38), GetTickCount64() - (s_holy.searchUntil - 1500));
            /* thrown down near the feet the game's start point (knee high, just ahead)
             * is behind the body from the shoulder camera: the bottle starts at the raised
             * throwing hand instead, on the camera's side, and flies from there */
            if (cfg.holy_hand_start && !s_holy.lob && !s_holy.moved) {
                float ux = s_holy.v[0], uz = s_holy.v[2], ul = sqrtf(ux * ux + uz * uz);
                if (ul > 1e-3f) { ux /= ul; uz /= ul; } else { ux = 0; uz = 1; }
                float px = s_playerPos[0] + ux * cfg.holy_hand_fwd + s_camRight[0] * cfg.holy_hand_side;
                float py = s_playerPos[1] + cfg.holy_hand_height;
                float pz = s_playerPos[2] + uz * cfg.holy_hand_fwd + s_camRight[1] * cfg.holy_hand_side;
                float dx = s_holy.t[0] - px, dy = s_holy.t[1] - py, dz = s_holy.t[2] - pz;
                float hd = sqrtf(dx * dx + dz * dz);
                const float g = 0.16897f, dr = 0.9756f;
                float n = hd / cfg.holy_speed; if (n < cfg.holy_min_frames) n = cfg.holy_min_frames;
                if (n > cfg.holy_max_frames) n = cfg.holy_max_frames;
                float sumH = dr * (1.0f - powf(dr, n)) / (1.0f - dr);
                float nvx = dx / sumH, nvz = dz / sumH, nvy = (dy + g * n * (n + 1.0f) * 0.5f) / n;
                /* thrown down at the reticle: a straight line from the hand, as a real
                 * throw downward would go (no grenade arc). The game's fall and drag are
                 * undone every frame so the bottle keeps one speed along the line. */
                if (cfg.holy_straight_down && dy < -2.0f) {
                    float d3 = sqrtf(dx * dx + dy * dy + dz * dz);
                    float m = d3 / cfg.holy_straight_speed;
                    if (m < cfg.holy_min_frames) m = cfg.holy_min_frames;
                    if (m > cfg.holy_max_frames) m = cfg.holy_max_frames;
                    s_holy.sv[0] = dx / m; s_holy.sv[1] = dy / m; s_holy.sv[2] = dz / m;
                    nvx = s_holy.sv[0] / dr; nvy = s_holy.sv[1] + g; nvz = s_holy.sv[2] / dr;
                    s_holy.straight = true;
                }
                /* the position lives in several places (this block's current, previous and
                 * draw copies, the effect's model, its matrix): every copy is moved */
                uint32_t bx = cv64_rd32(ram, a + 0x28), by = cv64_rd32(ram, a + 0x2C), bz = cv64_rd32(ram, a + 0x30);
                int copies = 0;
                for (uint32_t q = 0x80000400u; q < 0x80400000u - 8; q += 4) {
                    if (cv64_rd32(ram, q) != bx || cv64_rd32(ram, q + 4) != by || cv64_rd32(ram, q + 8) != bz) continue;
                    cv64_wrf(ram, q, px); cv64_wrf(ram, q + 4, py); cv64_wrf(ram, q + 8, pz); ++copies;
                    /* the bottle's model (Model.position at +0x40, Model.size at +0x58):
                     * the bottle is a few pixels on screen from the shoulder camera, so it
                     * is drawn bigger while aiming */
                    /* the bottle's size (0.05, tiny from the shoulder camera) sits right after
                     * a position copy: +0x18 in its Model (size after angle), +0x0C in the
                     * effect's own copy. Drawn bigger while aiming. */
                    if (cfg.holy_scale > 1.0f) for (int off = 0x0C; off <= 0x18; off += 0x0C) {
                        float s0 = cv64_rdf(ram, q + off), s1 = cv64_rdf(ram, q + off + 4), s2 = cv64_rdf(ram, q + off + 8);
                        if (s0 > 0.01f && s0 < 0.2f && fabsf(s1 - s0) < 1e-4f && fabsf(s2 - s0) < 1e-4f) {
                            for (int c = 0; c < 3; ++c) cv64_wrf(ram, q + off + c * 4, s0 * cfg.holy_scale);
                            static int sl; if (sl++ < 10) api->Log("free_camera", "holy water size at %08X: %.2f -> %.2f", q + off, s0, s0 * cfg.holy_scale);
                        }
                    }
                }
                cv64_wrf(ram, a, nvx); cv64_wrf(ram, a + 4, nvy); cv64_wrf(ram, a + 8, nvz);
                s_holy.v[0] = nvx; s_holy.v[1] = nvy; s_holy.v[2] = nvz;
                s_holy.moved = true;
                /* held in the hand for a moment, then let go along the computed path */
                s_holy.holdUntil = 0;
                if (cfg.holy_hold_ms > 0) {
                    s_holy.holdUntil = GetTickCount64() + (LONGLONG)cfg.holy_hold_ms;
                    s_holy.hp[0] = px; s_holy.hp[1] = py; s_holy.hp[2] = pz;
                    s_holy.relV[0] = nvx; s_holy.relV[1] = nvy; s_holy.relV[2] = nvz;
                    cv64_wrf(ram, a, 0.0f); cv64_wrf(ram, a + 4, 0.16897f); cv64_wrf(ram, a + 8, 0.0f);
                }
                static int ml; if (ml++ < 20) api->Log("free_camera", "holy water starts at the hand (%.0f, %.0f, %.0f), v (%.1f, %.1f, %.1f), %d copies", px, py, pz, nvx, nvy, nvz, copies);
            }
            break;
        }
    }
    if (!s_holy.block) return;
    uint32_t b = s_holy.block;
    if (fabsf(cv64_rdf(ram, b + 0x20) + 0.16897f) > 0.001f || GetTickCount64() - s_holy.start > 4000) { s_holy.block = 0; return; }
    if (s_holy.holdUntil) {
        if (GetTickCount64() < s_holy.holdUntil) {          /* in the hand: stays put (no fall) */
            for (int k = 0; k < 2; ++k) { cv64_wrf(ram, b + 0x28 + k * 0xC, s_holy.hp[0]); cv64_wrf(ram, b + 0x2C + k * 0xC, s_holy.hp[1]); cv64_wrf(ram, b + 0x30 + k * 0xC, s_holy.hp[2]); }
            cv64_wrf(ram, b, 0.0f); cv64_wrf(ram, b + 4, 0.16897f); cv64_wrf(ram, b + 8, 0.0f);
            return;
        }
        s_holy.holdUntil = 0;                                /* let go */
        for (int k = 0; k < 2; ++k) { cv64_wrf(ram, b + 0x28 + k * 0xC, s_holy.hp[0]); cv64_wrf(ram, b + 0x2C + k * 0xC, s_holy.hp[1]); cv64_wrf(ram, b + 0x30 + k * 0xC, s_holy.hp[2]); }
        cv64_wrf(ram, b, s_holy.relV[0]); cv64_wrf(ram, b + 4, s_holy.relV[1]); cv64_wrf(ram, b + 8, s_holy.relV[2]);
        return;
    }
    float vx = cv64_rdf(ram, b), vy = cv64_rdf(ram, b + 4), vz = cv64_rdf(ram, b + 8);
    if (vx == 0.0f && vy == 0.0f && vz == 0.0f) { s_holy.block = 0; return; }   /* landed */
    /* the bottle is drawn while its spin (-0x38, with its axis after it) runs down,
     * ~8 frames: as long as the game's own short throw. A longer aimed flight keeps
     * it spinning so the bottle stays on screen until it lands. */
    if (cfg.holy_keep_visible && cv64_rdf(ram, b - 0x38) < 1.5f) {
        cv64_wrf(ram, b - 0x38, 3.0f);
        for (int k = 1; k < 4; ++k) cv64_wr32(ram, b - 0x38 + k * 4, s_holy.spin[k]);
    }
    float dot = vx * s_holy.v[0] + vz * s_holy.v[2];
    float h0 = s_holy.v[0] * s_holy.v[0] + s_holy.v[2] * s_holy.v[2];
    bool bounced = h0 > 0.01f && dot < 0.25f * h0;
    if (s_holy.straight && !bounced) {           /* keep it on the straight line */
        /* at the reticle point (one step or less to go): put it there and let it drop
         * the last bit, so the game's own floor check lands it and lights the fire
         * (a fast bottle can step through the floor otherwise) */
        float px = cv64_rdf(ram, b + 0x28), py = cv64_rdf(ram, b + 0x2C), pz = cv64_rdf(ram, b + 0x30);
        float rx = s_holy.t[0] - px, ry = s_holy.t[1] - py, rz = s_holy.t[2] - pz;
        float along = rx * s_holy.sv[0] + ry * s_holy.sv[1] + rz * s_holy.sv[2];
        float step2 = s_holy.sv[0] * s_holy.sv[0] + s_holy.sv[1] * s_holy.sv[1] + s_holy.sv[2] * s_holy.sv[2];
        if (along <= step2 * 1.05f) {
            float hx = s_holy.t[0], hy = s_holy.t[1] + 3.0f, hz = s_holy.t[2];
            for (int k = 0; k < 2; ++k) { cv64_wrf(ram, b + 0x28 + k * 0xC, hx); cv64_wrf(ram, b + 0x2C + k * 0xC, hy); cv64_wrf(ram, b + 0x30 + k * 0xC, hz); }
            cv64_wrf(ram, b, 0.0f); cv64_wrf(ram, b + 4, -1.0f); cv64_wrf(ram, b + 8, 0.0f);
            s_holy.v[0] = 0; s_holy.v[2] = 0;
            s_holy.straight = false;
            return;
        }
        cv64_wrf(ram, b, s_holy.sv[0] / 0.9756f); cv64_wrf(ram, b + 4, s_holy.sv[1] + 0.16897f); cv64_wrf(ram, b + 8, s_holy.sv[2] / 0.9756f);
        return;
    }
    if (bounced) {        /* bounced off something */
        s_holy.straight = false;
        cv64_wrf(ram, b, 0.0f); cv64_wrf(ram, b + 8, 0.0f);
        if (vy > -3.0f || vy < -6.0f) cv64_wrf(ram, b + 4, -3.0f);
        static int il; if (il++ < 20) api->Log("free_camera", "holy water hit a wall at (%.0f, %.0f, %.0f): dropped there",
                                                cv64_rdf(ram, b + 0x28), cv64_rdf(ram, b + 0x2C), cv64_rdf(ram, b + 0x30));
        s_holy.v[0] = 0; s_holy.v[2] = 0;
    }
}

static void SubweaponAim(uint8_t* ram, bool aiming, float ex, float ey, float ez, float rx, float ry, float rz, float groundY);
struct EnemyCand { uint32_t obj; float x, y, z; };
static int StageCross(uint8_t* ram, const float* a, const float* b);
/* surfaces it takes to hide him: walls are seen from their front only (2); the cage of the Duel Tower from both sides (1) */
static int WallSides(uint8_t* ram) { return (int16_t)cv64_rd16(ram, 0x80389C90u) == 19 ? 1 : 2; }
/* something wide between him and the camera that would hide him: a wall of another room, the cage. A post or a low block does not count */
static bool WallHides(uint8_t* ram, float ox, float oy, float oz, float ex, float ey, float ez) {
    static ULONGLONG at; static bool hid; ULONGLONG t = GetTickCount64(); if (t - at < 80) return hid; at = t; const int k = WallSides(ram);
    float dx = ex - ox, dz = ez - oz, l = sqrtf(dx * dx + dz * dz); if (l < 1) return hid = false; float sx = -dz / l * 14, sz = dx / l * 14; bool h = true;
    for (int i = 0; i < 4 && h; ++i) { float a[3] = { ox, oy + (i == 1 ? 8.0f : 0.0f), oz }, b[3] = { ex + (i == 2 ? sx : i == 3 ? -sx : 0), ey, ez + (i == 2 ? sz : i == 3 ? -sz : 0) }; h = StageCross(ram, a, b) >= k; }
    static int logs; if (h != hid && logs++ < 40) api->Log("free_camera", "view %s", h ? "hidden by a wall: camera comes in" : "clear again"); return hid = h;
}
/* may the camera stand behind the wall at that part of the way? One surface is only seen from its front, so he stays in view */
static bool ViewClear(uint8_t* ram, float ox, float oy, float oz, float ex, float ey, float ez, float part) {
    static ULONGLONG at; static bool ok; static float lx, lz; ULONGLONG t = GetTickCount64(); if (part > 1) part = 1; float a[3] = { ox, oy, oz }, b[3] = { ox + (ex - ox) * part, oy + (ey - oy) * part, oz + (ez - oz) * part };
    if (t - at < 80 && fabsf(b[0] - lx) + fabsf(b[2] - lz) < 2) return ok; at = t; lx = b[0]; lz = b[2]; bool was = ok; ok = StageCross(ram, a, b) < WallSides(ram); static int logs; if (ok != was && logs++ < 40) api->Log("free_camera", "wall behind: %s", ok ? "thin, distance kept" : "thick, camera comes in"); return ok;
}
static int GatherEnemies(uint8_t* ram, EnemyCand* out, int max) {
    int32_t n = (int32_t)cv64_rd32(ram, 0x800D7FC0u);
    if (n <= 0 || n > 64) return 0;
    int k = 0;
    for (int i = 0; i < n && k < max; ++i) {
        uint32_t e = 0x800D7FC4u + (uint32_t)i * 8u;
        if (!(cv64_rd16(ram, e) & 1)) continue;
        uint32_t o = cv64_rd32(ram, e + 4); if (!cv64_addr_ok(o, 0x74)) continue;
        uint32_t d = cv64_rd32(ram, o + 0x28);
        if (cv64_addr_ok(d, 8) && (int32_t)cv64_rd32(ram, d + 4) < 0) continue;   /* dying */
        if (cv64_rd32(ram, o + 0x24) == 0) continue;
        EnemyCand c; c.obj = o;
        if (!EnemyPoint(ram, o, &c.x, &c.y, &c.z)) continue;
        out[k++] = c;
    }
    return k;
}

/* --- Carrie: the character in the save (0 Reinhardt, 1 Carrie) and her orb.
 * Carrie_attack_orb (0x803D41FC) gives the magic ball a velocity once, at the shot:
 * playerData+0x88 -> attackMgr (0x76) +0x28 -> +0x68 -> ball manager (0xE7) +0x54 ->
 * { +4 homing target, +8/+C/+10 velocity }. While aiming, the mod turns that
 * velocity to the reticle point (same speed) and drops the homing target, unless an
 * enemy is locked with the mouse wheel. --- */


/* The ball takes its velocity at the shot, before the mod could change it, so the
 * shot itself is redirected: Carrie_attack_orb (0x803D41FC, her overlay) already
 * aims at a locked target with the vector at enemyTargetData+0x58 (normalized, times
 * her orb speed) and homes on the object at +0x54. While she aims, that branch is
 * forced and reads the mod's vector (to the reticle point) and homing object (the
 * wheel-locked enemy or none) from 0x80600640 instead. */
static const uint32_t ADDR_ORB_DIR = 0x80600640u;   /* dx, dy, dz, homing object */
static const struct { uint32_t addr, orig, aim; } ORB_PATCH[] = {
    { 0x803D4224u, 0x00003025u, 0x24060001u },   /* or a2,zero,zero  -> addiu a2,zero,1 */
    { 0x803D424Cu, 0x30EA0001u, 0x240A0001u },   /* andi t2,a3,1     -> addiu t2,zero,1 */
    { 0x803D4258u, 0xC46E0058u, 0x3C018060u },   /* lwc1 f14,88(v1)  -> lui at,0x8060 */
    { 0x803D425Cu, 0xC470005Cu, 0xC42E0640u },   /* lwc1 f16,92(v1)  -> lwc1 f14,0x640(at) */
    { 0x803D4260u, 0xC4720060u, 0xC4300644u },   /* lwc1 f18,96(v1)  -> lwc1 f16,0x644(at) */
    { 0x803D4264u, 0x8C690054u, 0xC4320648u },   /* lw t1,84(v1)     -> lwc1 f18,0x648(at) */
    { 0x803D4268u, 0x24060001u, 0x8C29064Cu },   /* addiu a2,zero,1  -> lw t1,0x64C(at) */
};
static void OrbPatch(uint8_t* ram, bool on) {
    static int state = -1;   /* -1 unknown */
    /* only Carrie's overlay: every word must be either original or patched */
    for (const auto& w : ORB_PATCH) { uint32_t c = cv64_rd32(ram, w.addr); if (c != w.orig && c != w.aim) { state = -1; return; } }
    int want = on ? 1 : 0;
    if (state == want && cv64_rd32(ram, ORB_PATCH[0].addr) == (on ? ORB_PATCH[0].aim : ORB_PATCH[0].orig)) return;
    typedef void (*InvalidateFn)(void* r4300, uint32_t address, size_t size);
    InvalidateFn invalidate = (InvalidateFn)ExePtr(RVA_INVALIDATE_CODE);
    void* r4300 = ExePtr(RVA_G_DEV);
    for (const auto& w : ORB_PATCH) { cv64_wr32(ram, w.addr, on ? w.aim : w.orig); invalidate(r4300, w.addr, 4); }
    state = want;
    api->Log("free_camera", "Carrie orb aim %s", on ? "on" : "off");
}
static void CarrieOrbAim(uint8_t* ram, bool aiming, float ex, float ey, float ez, float rx, float ry, float rz) {
    bool on = s_char == 1 && cfg.carrie_orb_aim && aiming && s_playerValid;
    float rl = sqrtf(rx * rx + ry * ry + rz * rz);
    if (rl < 1e-3f) on = false;
    if (on) {
        rx /= rl; ry /= rl; rz /= rl;
        float tx, ty, tz;
        if (s_lockPosValid) { tx = s_lockPos[0]; ty = s_lockPos[1]; tz = s_lockPos[2]; }
        else {
            float dist = cfg.carrie_orb_range;
            if (s_aimHitValid && GetTickCount64() - s_aimHitTick < 300) {
                float hx = s_aimHit[0] - ex, hy = s_aimHit[1] - ey, hz = s_aimHit[2] - ez;
                float d = sqrtf(hx * hx + hy * hy + hz * hz); if (d < dist) dist = d;
            }
            tx = ex + rx * dist; ty = ey + ry * dist; tz = ez + rz * dist;
        }
        float dx = tx - s_playerPos[0], dy = ty - (s_playerPos[1] + cfg.carrie_orb_height), dz = tz - s_playerPos[2];
        if (dx * dx + dy * dy + dz * dz < 1e-4f) { dx = rx; dy = ry; dz = rz; }
        cv64_wrf(ram, ADDR_ORB_DIR + 0, dx);
        cv64_wrf(ram, ADDR_ORB_DIR + 4, dy * cfg.carrie_orb_ysign);
        cv64_wrf(ram, ADDR_ORB_DIR + 8, dz);
        cv64_wr32(ram, ADDR_ORB_DIR + 12, s_lockPosValid ? st.lockObj : 0u);
    }
    OrbPatch(ram, on);
}

static void SubweaponAim(uint8_t* ram, bool aiming, float ex, float ey, float ez, float rx, float ry, float rz, float groundY) {
    for (auto& k : s_knives) {
        if (!k.obj) continue;
        { uint16_t kid = cv64_rd16(ram, k.obj) & 0x7FF; if (kid != 0x7B && kid != 0x7C) { k.obj = 0; continue; } }
        if (cv64_rd32(ram, k.obj + 0x70) != k.data || cv64_rd8(ram, k.obj + 9) != 1) { k.obj = 0; continue; }
        cv64_wrf(ram, k.data + 0x1C, k.vy);
    }
    float rl = sqrtf(rx * rx + ry * ry + rz * rz);
    if (rl < 1e-3f) aiming = false; else { rx /= rl; ry /= rl; rz /= rl; }
    /* the aim ray's hit (walls, columns, ground), if it is fresh */
    float rayHitDist = 1e9f;
    if (aiming && s_aimHitValid && GetTickCount64() - s_aimHitTick < 300) {
        float hx = s_aimHit[0] - ex, hy = s_aimHit[1] - ey, hz = s_aimHit[2] - ez;
        rayHitDist = sqrtf(hx * hx + hy * hy + hz * hz);
    }
    bool holyOn = aiming && cfg.sub_aim && cfg.aim_holy && s_playerValid;
    if (holyOn) {
        /* holy water while aiming: a projectile like the axe. The game hands the
         * bottle a start velocity (its own throw: 7.67 ahead per frame, flat) and the
         * bottle falls 0.169 per frame; the mod gives it the arc that lands on the
         * reticle point (an enemy when locked, else where the reticle line meets the
         * map). The bottle leaves the hand ~16 ahead of the player, 11 up. */
        float tx, ty, tz;
        bool lob = false;     /* nothing in reach under the reticle: thrown along it */
        if (s_lockPosValid) { tx = s_lockPos[0]; ty = s_lockPos[1]; tz = s_lockPos[2]; }
        else {
            float dist = rayHitDist;
            if (ry < -0.02f) { float tg = (groundY - ey) / ry; if (tg > 0.0f && tg < dist) dist = tg; }
            if (dist > cfg.holy_range * 1.5f) { lob = true; dist = cfg.holy_range; }
            tx = ex + rx * dist; ty = ey + ry * dist; tz = ez + rz * dist;
        }
        float hx = tx - s_playerPos[0], hz = tz - s_playerPos[2], h = sqrtf(hx * hx + hz * hz);
        if (h < 1e-3f) { hx = rx; hz = rz; h = sqrtf(hx * hx + hz * hz); if (h < 1e-3f) { hx = 0; hz = 1; h = 1; } }
        float ux = hx / h, uz = hz / h;
        /* aiming at the feet: the bottle would drop at the hand, hidden by the body;
         * it lands at least holy_water_min_distance ahead */
        if (!s_lockPosValid && h < cfg.holy_min_dist) {
            tx = s_playerPos[0] + ux * cfg.holy_min_dist; tz = s_playerPos[2] + uz * cfg.holy_min_dist; ty = groundY;
        }
        float sx = s_playerPos[0] + ux * 16.0f, sy = s_playerPos[1] + 9.0f, sz = s_playerPos[2] + uz * 16.0f;
        float dx = tx - sx, dy = ty - sy, dz = tz - sz, hd = sqrtf(dx * dx + dz * dz);
        if (hd > cfg.holy_range) { float k = cfg.holy_range / hd; dx *= k; dz *= k; hd = cfg.holy_range;
                                   if (ty > groundY && ry >= -0.02f && rayHitDist > 1e8f) dy = groundY - sy; }
        if (hd < 4.0f) { dx = ux * 4.0f; dz = uz * 4.0f; hd = 4.0f; }
        const float g = 0.16897f;
        /* a short throw (aiming down, near the feet) still flies a visible lob:
         * at least holy_water_min_frames in the air, going up first */
        /* the game only draws the bottle for its first ~8 frames in the air (its own
         * throw lands by then): the aimed flight is kept that short */
        float n = hd / cfg.holy_speed; if (n < cfg.holy_min_frames) n = cfg.holy_min_frames;
        if (n > cfg.holy_max_frames) n = cfg.holy_max_frames;
        /* the game slows the bottle sideways to 97.56% each frame before moving it */
        const float dr = 0.9756f;
        float sumH = dr * (1.0f - powf(dr, n)) / (1.0f - dr);
        float vy = (dy + g * n * (n + 1.0f) * 0.5f) / n;
        if (cfg.holy_min_rise > 0.0f && vy < cfg.holy_min_rise && !lob) {
            /* too flat (a throw down at the feet hides behind the body): launch it up at
             * least this fast and take the flight time that brings it down on the point */
            vy = cfg.holy_min_rise;
            float b = vy - 0.5f * g, disc = b * b - 2.0f * g * dy;
            if (disc > 0.0f) { n = (b + sqrtf(disc)) / g; if (n > cfg.holy_max_frames) n = cfg.holy_max_frames; }
            sumH = dr * (1.0f - powf(dr, n)) / (1.0f - dr);
        }
        float vx = dx / sumH, vz = dz / sumH;
        if (lob) {
            /* a grenade throw: launched along the reticle line (up when aiming up),
             * gravity brings it down wherever it goes */
            float sp = cfg.holy_speed * 1.5f;
            float hl = sqrtf(rx * rx + rz * rz);
            float fx = hl > 1e-3f ? rx / hl : ux, fz = hl > 1e-3f ? rz / hl : uz;
            vx = fx * sp * hl; vz = fz * sp * hl; vy = ry * sp + 1.5f;
            if (hl < 0.25f) { vx = fx * sp * 0.25f; vz = fz * sp * 0.25f; }
            n = 0.0f;
        }
        if (vy > 12.0f) vy = 12.0f; if (vy < -8.0f) vy = -8.0f;
        cv64_wrf(ram, ADDR_HOLY_TARGET + 0, vx);
        cv64_wrf(ram, ADDR_HOLY_TARGET + 4, vy);
        cv64_wrf(ram, ADDR_HOLY_TARGET + 8, vz);
        static uint32_t lastSub; uint32_t pf = cv64_rd32(ram, 0x800D7AF8);
        uint32_t fl = cv64_addr_ok(pf, 8) ? cv64_rd32(ram, pf + 4) & 0x2000 : 0;
        if (fl && !lastSub && cv64_rd16(ram, 0x80389C42) == 2) {
            s_holy.searchUntil = GetTickCount64() + 1500; s_holy.block = 0; s_holy.moved = false; s_holy.straight = false;
            s_holy.windUntil = GetTickCount64() + 600; s_holy.windWritten = 0; s_holy.skipped = false;
            s_holy.t[0] = s_lastHolyT[0]; s_holy.t[1] = s_lastHolyT[1]; s_holy.t[2] = s_lastHolyT[2]; s_holy.lob = s_lastHolyLob;
            s_holy.v[0] = s_lastHolyV[0]; s_holy.v[1] = s_lastHolyV[1]; s_holy.v[2] = s_lastHolyV[2];
            if (lob) api->Log("free_camera", "holy water thrown along the reticle, v (%.1f, %.1f, %.1f)", vx, vy, vz);
            else api->Log("free_camera", "holy water thrown at (%.0f, %.0f, %.0f), %.0f away, %.0f frames", sx + dx, sy + dy, sz + dz, hd, n);
        }
        lastSub = fl;
        s_lastHolyV[0] = vx; s_lastHolyV[1] = vy; s_lastHolyV[2] = vz;
        s_lastHolyT[0] = sx + dx; s_lastHolyT[1] = sy + dy; s_lastHolyT[2] = sz + dz; s_lastHolyLob = lob;
    }
    HolyImpact(ram, groundY);
    SubSeenPrune(ram);
    HolyTargetEnable(ram, holyOn);
    for (int i = 0; i < 384; ++i) {
        uint32_t o = 0x80342060u + (uint32_t)i * 0x74u;
        int id = cv64_rd16(ram, o) & 0x7FF;
        if (id < 0x7B || id > 0x7D) continue;
        uint32_t d = cv64_rd32(ram, o + 0x70);
        if (!cv64_addr_ok(d, 0x5C)) continue;
        if (SubWasSeen(ram, o, d)) continue;                                  /* handled (or thrown before aiming) */
        if (!aiming || !cfg.sub_aim || cv64_rd8(ram, o + 8) > 1) continue;
        if ((id == 0x7B && !cfg.aim_knife) || (id == 0x7C && !cfg.aim_axe) || (id == 0x7D && !cfg.aim_cross)) continue;  /* thrown the game's way */
        float sx = cv64_rdf(ram, d + 0), sy = cv64_rdf(ram, d + 4), sz = cv64_rdf(ram, d + 8);
        float vx = cv64_rdf(ram, d + 0x18), vy = cv64_rdf(ram, d + 0x1C), vz = cv64_rdf(ram, d + 0x20);
        float h0 = sqrtf(vx * vx + vz * vz);
        if (h0 < 0.5f) continue;
        float tx, ty, tz;
        if (s_lockPosValid) { tx = s_lockPos[0]; ty = s_lockPos[1]; tz = s_lockPos[2]; }
        else {
            float dist = (id == 0x7C && cfg.axe_arc) ? cfg.sub_arc_range : cfg.sub_range;
            if (rayHitDist < dist) dist = rayHitDist;
            if (ry < -0.02f) { float tg = (groundY - ey) / ry; if (tg > 0.0f && tg < dist) dist = tg; }
            tx = ex + rx * dist; ty = ey + ry * dist; tz = ez + rz * dist;
            if (id == 0x7C && cfg.axe_arc && ty > groundY && ry >= -0.02f && rayHitDist > 1e8f) ty = groundY;   /* aimed at the sky: lands on the ground at full range */
        }
        float dx = tx - sx, dy = ty - sy, dz = tz - sz;
        float hd = sqrtf(dx * dx + dz * dz), L = sqrtf(dx * dx + dy * dy + dz * dz);
        if (hd < 1.0f || L < 1.0f) continue;
        float g = id == 0x7B ? 0.1126f : id == 0x7D ? 0.11f : 0.227f;      /* fall per game frame, measured */
        float nvx, nvy, nvz;
        if (id == 0x7C && cfg.axe_arc) {
            /* axe: grenade arc that lands on the reticle point (its own horizontal speed,
             * launch height chosen so gravity brings it down there) */
            if (hd > cfg.sub_arc_range) { float k = cfg.sub_arc_range / hd; dx *= k; dz *= k; dy *= k; hd = cfg.sub_arc_range; }
            float n = hd / h0; if (n < 6.0f) n = 6.0f;
            nvx = dx / hd * h0; nvz = dz / hd * h0;
            nvy = (dy + 0.5f * g * n * n) / n;
            if (nvy > 9.0f) nvy = 9.0f; if (nvy < -6.0f) nvy = -6.0f;
        } else {
            /* knife, cross: straight at the point */
            nvx = dx / L * h0; nvy = dy / L * h0; nvz = dz / L * h0;
            if (id == 0x7B || id == 0x7C) {   /* knife and axe fly straight: their fall is undone every frame */
                for (auto& k : s_knives) if (!k.obj || k.obj == o) { k = { o, d, nvy - g }; break; }   /* the game adds g before moving */
            } else {
                float n = L / h0; if (n > 40.0f) n = 40.0f;
                nvy += 0.5f * g * n;
            }
        }
        cv64_wrf(ram, d + 0x18, nvx); cv64_wrf(ram, d + 0x1C, nvy); cv64_wrf(ram, d + 0x20, nvz);
        if (!s_lockPosValid) cv64_wr32(ram, o + 0x40, 0);                 /* no homing on the game's own target */
        static int subLogs;
        if (subLogs++ < 40)
            api->Log("free_camera", "subweapon %02X aimed: v (%.2f,%.2f,%.2f) -> (%.2f,%.2f,%.2f) target %.0f away%s",
                     id, vx, vy, vz, nvx, nvy, nvz, L, s_lockPosValid ? " (locked enemy)" : "");
    }
}

/* enemyTargetGfx's candidate loop (0x8002594C: lhu t9,0(s1); andi t5,t9,1; beql t5,...)
 * calls a stub that also reports "inactive" for every candidate other than the mod's
 * lock, so the game's own marker sits on the locked enemy. 0 at ADDR_TGT_LOCK = no change. */
static const uint32_t ADDR_TGT_SITE = 0x8002594Cu, TGT_SITE_ORIG = 0x96390000u;
static const uint32_t ADDR_TGT_STUB = 0x80600800u, ADDR_TGT_LOCK = 0x806007F0u;
static const uint32_t TGT_JAL = 0x0C000000u | ((ADDR_TGT_STUB >> 2) & 0x03FFFFFFu);
static const uint32_t TGT_STUB[] = {
    0x96390000u,   /* lhu  t9, 0(s1)         */
    0x332D0001u,   /* andi t5, t9, 1         */
    0x3C0E8060u,   /* lui  t6, 0x8060        */
    0x8DCE07F0u,   /* lw   t6, 0x7F0(t6)     */
    0x11C00005u,   /* beq  t6, zero, done    */
    0x00000000u,
    0x8E2F0004u,   /* lw   t7, 4(s1)         */
    0x11EE0002u,   /* beq  t7, t6, done      */
    0x00000000u,
    0x00006825u,   /* or   t5, zero, zero    */
    0x03E00008u,   /* done: jr ra            */
    0x00000000u,
};
static void EnsureTargetHook(uint8_t* ram) {
    uint32_t site = cv64_rd32(ram, ADDR_TGT_SITE);
    if (site == TGT_JAL && cv64_rd32(ram, ADDR_TGT_STUB) == TGT_STUB[0]) return;
    if (site != TGT_SITE_ORIG && site != TGT_JAL) return;          /* unknown code: leave it */
    typedef void (*InvalidateFn)(void* r4300, uint32_t address, size_t size);
    InvalidateFn invalidate = (InvalidateFn)ExePtr(RVA_INVALIDATE_CODE);
    void* r4300 = ExePtr(RVA_G_DEV);
    cv64_wr32(ram, ADDR_TGT_LOCK, 0);
    for (size_t i = 0; i < sizeof(TGT_STUB) / 4; ++i) cv64_wr32(ram, ADDR_TGT_STUB + (uint32_t)i * 4, TGT_STUB[i]);
    invalidate(r4300, ADDR_TGT_STUB, sizeof(TGT_STUB));
    cv64_wr32(ram, ADDR_TGT_SITE, TGT_JAL);
    invalidate(r4300, ADDR_TGT_SITE, 4);
    api->Log("free_camera", "target hook installed");
}

static void TurnAroundLimit(uint8_t* ram, bool block) {
    static bool blocked; static float lo, hi; static int blockedChar; static uint32_t relHi, relLo;
    if (blocked && blockedChar != s_char) blocked = false;   /* other overlay now */
    const TurnSites& t = TURN_SITES[s_char];
    const uint32_t ADDR_TURN_LIMIT_LO = t.limLo, ADDR_TURN_LIMIT_HI = t.limHi;
    bool codeOk = cv64_rd32(ram, t.chk0) == 0x84A8004Eu && cv64_rd32(ram, t.chk1) == t.op1
               && cv64_rd32(ram, t.chk2) == t.op2;
    if (codeOk && (cfg.aim_no_turn != 0)) YawWritesEnable(ram, !block);
    if (block && codeOk) {
        if (!blocked) {
            float l = cv64_rdf(ram, ADDR_TURN_LIMIT_LO), h = cv64_rdf(ram, ADDR_TURN_LIMIT_HI);
            if (l > -30000.0f && l < 0.0f && h > 0.0f && h < 30000.0f) { lo = l; hi = h; }
            else { lo = -20024.889f; hi = 20024.889f; }
            blocked = true; blockedChar = s_char;
            relHi = cv64_rd32(ram, t.relThr); relLo = cv64_rd32(ram, t.relThr + 4);
            if (relHi != 0x3FB70A3Du) { relHi = 0x3FB70A3Du; relLo = 0x70A3D70Au; }   /* 0.09 */
        }
        if (cv64_rd32(ram, t.relChk) == t.relOp) {   /* -1.0: a stick in the centre never turns */
            cv64_wr32(ram, t.relThr, 0xBFF00000u); cv64_wr32(ram, t.relThr + 4, 0u);
        }
        cv64_wrf(ram, ADDR_TURN_LIMIT_LO, -40000.0f);
        cv64_wrf(ram, ADDR_TURN_LIMIT_HI, 40000.0f);
    } else if (blocked) {
        if (codeOk) { cv64_wrf(ram, ADDR_TURN_LIMIT_LO, lo); cv64_wrf(ram, ADDR_TURN_LIMIT_HI, hi); }
        if (cv64_rd32(ram, t.relChk) == t.relOp) { cv64_wr32(ram, t.relThr, relHi); cv64_wr32(ram, t.relThr + 4, relLo); }
        blocked = false;
    }
}

/* the game's own spinning marker stays hidden (its four "show" writes set the hide bit instead): DrawTarget takes its place */
static void HideGameMarker(uint8_t* ram) {
    static const struct { uint32_t addr, op, hide; } Y[] = { { 0x8002563Cu, 0x31AE7FFFu, 0x35AE8000u }, { 0x80025BA8u, 0x314B7FFFu, 0x354B8000u }, { 0x80025BE4u, 0x31AE7FFFu, 0x35AE8000u }, { 0x800260A0u, 0x33087FFFu, 0x37088000u } };
    for (const auto& y : Y) if (cv64_rd32(ram, y.addr) == y.op) { cv64_wr32(ram, y.addr, y.hide); ((void (*)(void*, uint32_t, size_t))ExePtr(RVA_INVALIDATE_CODE))(ExePtr(RVA_G_DEV), y.addr, 4); }
}

/* the game's plate with the camera's name ("Normal View"): the function that shows it hides it instead */
static void ViewText(uint8_t* ram, bool hide) {
    const uint32_t A = 0x8006B784u, op = 0x31CF7FFFu, no = 0x35CF8000u, want = hide ? no : op, cur = cv64_rd32(ram, A); if (cur == want || (cur != op && cur != no)) return;
    cv64_wr32(ram, A, want); ((void (*)(void*, uint32_t, size_t))ExePtr(RVA_INVALIDATE_CODE))(ExePtr(RVA_G_DEV), A, 4);
}

static void TorsoTiltOff(uint8_t* ram) {
    uint32_t ptr = cv64_rd32(ram, ADDR_TILT_PTR);
    if (!ptr) return;
    cv64_wr32(ram, ADDR_TILT_PTR, 0);
    if (cv64_addr_ok(ptr, 2) && cv64_rd16(ram, ptr) == cv64_rd16(ram, ADDR_TILT_DELTA + 2))
        cv64_wr16(ram, ptr, cv64_rd16(ram, ADDR_TILT_DELTA + 4));   /* put the untilted value back */
}

static void CamDbg(const char* why) {
    static int n; if (n < 40) { ++n; api->Log("free_camera", "camera released: %s", why); }
}

/* --- per character: Reinhardt and Carrie keep their own framing and torso lean
 * ([Aim]/[Camera] for Reinhardt, [Carrie] for her: she is ~0.76 of his height), and
 * the whip features are Reinhardt's only --- */
struct CharProfile {
    float follow_height, aim_height, aim_shoulder, aim_distance;
    float torso_scale, torso_max, torso_neutral; int torso_axis, torso_tilt;
    int whip_follow_pitch, whip_tilt; float whip_length;
};
static CharProfile s_prof[2];
static void ProfileFromCfg(CharProfile& p) {
    p = { cfg.follow_height, cfg.aim_height, cfg.aim_shoulder, cfg.aim_distance, cfg.torso_scale, cfg.torso_max,
          cfg.torso_neutral, cfg.torso_axis, cfg.torso_tilt, cfg.whip_follow_pitch, cfg.whip_tilt, cfg.whip_length };
}
static void ProfileToCfg(const CharProfile& p) {
    cfg.follow_height = p.follow_height; cfg.aim_height = p.aim_height; cfg.aim_shoulder = p.aim_shoulder;
    cfg.aim_distance = p.aim_distance; cfg.torso_scale = p.torso_scale; cfg.torso_max = p.torso_max;
    cfg.torso_neutral = p.torso_neutral; cfg.torso_axis = p.torso_axis; cfg.torso_tilt = p.torso_tilt;
    cfg.whip_follow_pitch = p.whip_follow_pitch; cfg.whip_tilt = p.whip_tilt; cfg.whip_length = p.whip_length;
}
static void UpdateCharacter(uint8_t* ram) {
    static int applied = -1;
    int16_t c = (int16_t)cv64_rd16(ram, ADDR_SAVE_CHARACTER);
    s_char = (c == 1) ? 1 : 0;
    if (s_char != applied) {
        applied = s_char; ProfileToCfg(s_prof[s_char]);
        api->Log("free_camera", "character: %s", s_char ? "Carrie" : "Reinhardt");
    }
}

/* --- special ("item crash") ---------------------------------------------------
 * A key starts it: the player stands still, the camera orbits around him and stops
 * in front, and the bones listed for the character turn into the pose (deltas on
 * the angles they had when it started, written by the camera stub's pose list at
 * 0x80600A00 after the animation each frame). The body rises a little. */
static const uint32_t ADDR_POSE = 0x80600A00u;   /* count, then { addr, s16 value, pad } */
struct SpNode { uint32_t m; int16_t ang[3]; uint32_t size[3]; };
static struct {
    bool on; LONGLONG t0; uint32_t root;
    float px, py, pz; int16_t yaw16;
    float camYaw0, camYawTotal, camDist0, camH0;
    SpNode nodes[96]; int n; bool baseTaken; uint32_t pobj;
    /* one entry per bone angle; stage 0 = charge pose, stage 1 = burst pose */
    struct { int node, axis; bool has[3], abs[3]; float deg[3]; } pose[48]; int poseN; bool hasPre;
    bool darkSaved; uint32_t bg0; uint16_t fogN0, fogF0;
} sp;
static bool SpecialOn() { return sp.on; }
static bool s_descOn;   /* climbing down an edge (descend.h) */
static void SpCollect(uint8_t* ram, uint32_t m, int depth, int* budget) {
    while (cv64_addr_ok(m, 0x60) && (*budget)-- > 0 && sp.n < 96) {
        SpNode& d = sp.nodes[sp.n++];
        d.m = m; for (int a = 0; a < 3; ++a) d.ang[a] = (int16_t)cv64_rd16(ram, m + 0x4C + a * 2);
        if (depth < 24) SpCollect(ram, cv64_rd32(ram, m + 0x0C), depth + 1, budget);
        m = cv64_rd32(ram, m + 0x08);
    }
}
/* "charge pose | burst pose" (one pose alone = the burst) */
static void SpParsePose(const char* str) {
    /* "pre > charge | burst": pre (optional) is a step on the way to the charge pose */
    sp.poseN = 0;
    const char* bar = strchr(str, '|');
    sp.hasPre = bar && strchr(str, '>') != nullptr;
    int stage = bar ? (sp.hasPre ? 0 : 1) : 2;
    const char* c = str;
    while (*c) {
        if (*c == '>') { stage = 1; ++c; continue; }
        if (*c == '|') { stage = 2; ++c; continue; }
        int node, axis; float deg; int used = 0; bool ab = false;
        if (sscanf(c, " %d : %d : =%f%n", &node, &axis, &deg, &used) == 3 && used > 0) ab = true;
        else { used = 0; if (sscanf(c, " %d : %d : %f%n", &node, &axis, &deg, &used) != 3) used = 0; }
        if (used > 0) {
            if (node >= 0 && axis >= 0 && axis < 6) {   /* 3..5: bone size x/y/z (1 = normal) */
                int i = 0; while (i < sp.poseN && !(sp.pose[i].node == node && sp.pose[i].axis == axis)) ++i;
                if (i == sp.poseN && sp.poseN < 48) { sp.pose[i] = {}; sp.pose[i].node = node; sp.pose[i].axis = axis; ++sp.poseN; }
                if (i < sp.poseN) { sp.pose[i].has[stage] = true; sp.pose[i].abs[stage] = ab; sp.pose[i].deg[stage] = deg; }
            }
            c += used;
        } else ++c;
        while (*c == ';' || *c == ',' || *c == ' ') ++c;
    }
}
/* enemies stand still during the special: the game skips the code of an object whose
 * header flag 0x4000 (OBJ_EXEC_FLAG_PAUSE) is set and still draws it. Every enemy in
 * enemy_list (0x800D7FC0: count, then { u16 flags, pad, Actor* }) and its child
 * objects (projectiles, attacks) get it; only the ones set here are cleared again. */
static uint32_t s_frozen[256]; static int s_frozenN;
static void FreezeObj(uint8_t* ram, uint32_t o, int depth) {
    for (int guard = 0; cv64_addr_ok(o, 0x20) && guard < 64 && s_frozenN < 256; ++guard) {
        int16_t id = (int16_t)cv64_rd16(ram, o);
        uint16_t f = cv64_rd16(ram, o + 2);
        if (id > 0 && !(f & 0x4000)) { cv64_wr16(ram, o + 2, (uint16_t)(f | 0x4000)); s_frozen[s_frozenN++] = o; }
        if (depth < 6) FreezeObj(ram, cv64_rd32(ram, o + 0x1C), depth + 1);
        if (depth == 0) break;              /* the enemy itself: not its siblings */
        o = cv64_rd32(ram, o + 0x18);
    }
}
static void FreezeEnemies(uint8_t* ram) {
    int n = (int)cv64_rd32(ram, 0x800D7FC0u); if (n < 0 || n > 32) n = 32;
    for (int i = 0; i < 32; ++i) {
        uint32_t e = 0x800D7FC4u + (uint32_t)i * 8;
        if (!(cv64_rd16(ram, e) & 1)) continue;          /* alive */
        FreezeObj(ram, cv64_rd32(ram, e + 4), 0);
    }
}
static void UnfreezeEnemies(uint8_t* ram) {
    for (int i = 0; i < s_frozenN; ++i) {
        uint32_t o = s_frozen[i];
        if (cv64_addr_ok(o, 0x20)) cv64_wr16(ram, o + 2, (uint16_t)(cv64_rd16(ram, o + 2) & ~0x4000));
    }
    if (s_frozenN) api->Log("free_camera", "special: %d enemy objects released", s_frozenN);
    s_frozenN = 0;
}
/* HUD: the game hides it in cutscenes with HUDParams.flags bit 6 (HUD_PARAMS_HIDE_HUD).
 * The HUD object (ID 0x129) lives in objects_array (0x80342060, 384 x 0x74) and keeps
 * its HUDParams* at +0x70. */
static uint32_t HudObj(uint8_t* ram) {
    for (int i = 0; i < 384; ++i) {
        uint32_t o = 0x80342060u + (uint32_t)i * 0x74u;
        if ((cv64_rd16(ram, o) & 0x7FF) == 0x129) return o;
    }
    return 0;
}
/* the HUD's own graphics: 15 Model* at +0x24..+0x5C; a figure whose type has bit 15 set
 * is not drawn. Only the ones hidden here are shown again. */
static uint32_t s_hudM[20]; static int s_hudN; static uint32_t s_hudObj; static uint32_t s_labM, s_labX;
/* on-screen texts (gold, jewels, camera mode label): every textbox object (ID 0x127) keeps its
 * MfdsState* at +0x70; flags bit 31 (MFDS_FLAG_HIDE_TEXTBOX) hides it */
static uint32_t s_txt[32]; static int s_txtN;
static void HudHide(uint8_t* ram, bool hide) {
    if (hide) {
        uint32_t o = HudObj(ram); if (!o) return;
        uint16_t of = cv64_rd16(ram, o + 2);
        if (!(of & 0x4000)) { cv64_wr16(ram, o + 2, (uint16_t)(of | 0x4000)); s_hudObj = o; }   /* HUD_update stops */
        for (int i = 0; i < 384; ++i) {
            uint32_t t = 0x80342060u + (uint32_t)i * 0x74u;
            if ((cv64_rd16(ram, t) & 0x7FF) != 0x127) continue;
            uint32_t st = cv64_rd32(ram, t + 0x70);
            if (!cv64_addr_ok(st, 4)) continue;
            uint32_t fl = cv64_rd32(ram, st);
            if (!(fl & 0x80000000u)) {
                cv64_wr32(ram, st, fl | 0x80000000u);
                bool known = false; for (int k = 0; k < s_txtN; ++k) if (s_txt[k] == st) known = true;
                if (!known && s_txtN < 32) s_txt[s_txtN++] = st;
            }
        }
        /* camera mode label ("Normal View"): the game shows it again every frame, so it is moved
         * off screen instead (its x at +0x40 is only set when it is created) */
        uint32_t cd = cv64_rd32(ram, ADDR_CAMERA_MGR + 0x34);
        uint32_t lab = cv64_addr_ok(cd, 0x18) ? cv64_rd32(ram, cd + 0x14) : 0;
        if (cv64_addr_ok(lab, 0x60) && !s_labM) { s_labM = lab; s_labX = cv64_rd32(ram, lab + 0x40); }
        if (s_labM) cv64_wrf(ram, s_labM + 0x40, -2000.0f);
        for (int k = 0; k < 15; ++k) {
            uint32_t m = cv64_rd32(ram, o + 0x24 + k * 4);                                /* HUD graphics */
            if (!cv64_addr_ok(m, 4)) continue;
            uint16_t t = cv64_rd16(ram, m);
            if (!(t & 0x8000)) {
                cv64_wr16(ram, m, (uint16_t)(t | 0x8000));
                bool known = false; for (int i = 0; i < s_hudN; ++i) if (s_hudM[i] == m) known = true;
                if (!known && s_hudN < 20) s_hudM[s_hudN++] = m;
            }
        }
    } else {
        for (int i = 0; i < s_hudN; ++i)
            if (cv64_addr_ok(s_hudM[i], 4)) cv64_wr16(ram, s_hudM[i], (uint16_t)(cv64_rd16(ram, s_hudM[i]) & 0x7FFF));
        s_hudN = 0;
        if (s_labM && cv64_addr_ok(s_labM, 0x60)) cv64_wr32(ram, s_labM + 0x40, s_labX);
        s_labM = 0;
        for (int k = 0; k < s_txtN; ++k)
            if (cv64_addr_ok(s_txt[k], 4)) cv64_wr32(ram, s_txt[k], cv64_rd32(ram, s_txt[k]) & 0x7FFFFFFFu);
        s_txtN = 0;
        if (s_hudObj && cv64_addr_ok(s_hudObj, 4)) cv64_wr16(ram, s_hudObj + 2, (uint16_t)(cv64_rd16(ram, s_hudObj + 2) & ~0x4000));
        s_hudObj = 0;
    }
}
/* the map disappears, and everything else but him: every figure (figures_array
 * 0x8034EAB8, 512 x 0xA8) that is not a camera, a light or the HUD and is not in his own
 * skeleton (parent chain at +0x10 up to his root) gets the hide bit (0x8000). Figures in
 * s_spKeep (the special's own effects) stay. Only the ones hidden here are shown again. */
static uint32_t s_mapHid[512]; static int s_mapN;
static uint32_t s_mapDl[512];   /* their display lists, swapped for an empty one while hidden */
static const uint32_t ADDR_EMPTY_DL = 0x80600680u;   /* gSPEndDisplayList (F3DEX2: DF000000 00000000) */
static uint32_t s_spKeep[400]; static int s_spKeepN;
static uint32_t s_fireDl; static int s_fireFixed;
static uint32_t s_fire[48], s_fireVi[48]; static int s_fireN, s_fireLost;
static uint32_t s_oldFire[48], s_oldFireVi[48]; static int s_oldFireN; static ULONGLONG s_oldFireAt;
static uint32_t s_ownPaused[384]; static int s_ownN;
/* the owners of hidden figures keep showing them again: pause them too (objects_array,
 * figures[0..3] at +0x24..+0x30), never the player, the camera manager or the HUD */
static void MapHide(uint8_t* ram, bool hide, uint32_t root) {
    if (hide) {
        for (int i = 0; i < 384; ++i) {
            uint32_t o = 0x80342060u + (uint32_t)i * 0x74u;
            int16_t id = (int16_t)cv64_rd16(ram, o); uint16_t of = cv64_rd16(ram, o + 2);
            if (id <= 0 || (of & 0x4000) || o == ADDR_CAMERA_MGR || o == sp.pobj) continue;
            { bool fl = false; for (int k = 0; k < s_fireN; ++k) if (s_fire[k] == o) fl = true; if (fl) continue; }
            if (((uint16_t)id & 0x7FF) == 0x00C1) continue;
            uint16_t kind = (uint16_t)id & 0x7FF; if (kind == 0x129 || kind == 0x127) continue;
            bool owns = false, his = false;
            for (int k = 0; k < 4; ++k) {
                uint32_t f = cv64_rd32(ram, o + 0x24 + k * 4);
                if (!(f >= 0x8034EAB8u && f < 0x8034EAB8u + 512u * 0xA8u)) continue;
                if (f == root) his = true;
                uint16_t t = cv64_rd16(ram, f); if (!(t & 0x0390)) owns = true;
            }
            if (!owns || his) continue;
            cv64_wr16(ram, o + 2, (uint16_t)(of | 0x4000));
            if (s_ownN < 384) s_ownPaused[s_ownN++] = o;
        }
        s_spKeepN = 0;
        for (int i = 0; i < s_fireN; ++i) {   /* our own flames first, so they never fall off the list */
            uint32_t o = s_fire[i]; uint32_t m = cv64_rd32(ram, o + 0x24); if (cv64_addr_ok(m, 4)) s_spKeep[s_spKeepN++] = m;
            uint32_t m2 = cv64_rd32(ram, s_fireVi[i] + 4); if (cv64_addr_ok(m2, 4)) s_spKeep[s_spKeepN++] = m2;
        }
        for (int i = 0; i < 384 && s_spKeepN < 398; ++i) {
            uint32_t o = 0x80342060u + (uint32_t)i * 0x74u;
            if ((cv64_rd16(ram, o) & 0x7FF) != 0x00C1) continue;
            uint32_t m = cv64_rd32(ram, o + 0x24); if (cv64_addr_ok(m, 4)) s_spKeep[s_spKeepN++] = m;
            uint32_t vi = cv64_rd32(ram, o + 0x6C);
            if (cv64_addr_ok(vi, 8) && s_spKeepN < 400) { uint32_t m2 = cv64_rd32(ram, vi + 4); if (cv64_addr_ok(m2, 4)) s_spKeep[s_spKeepN++] = m2; }
        }
        { static int dumped; char ev[8];
          if (!dumped && GetEnvironmentVariableA("CV64_FIGDUMP", ev, sizeof(ev))) { dumped = 1;
            for (int i = 0; i < 512; ++i) { uint32_t f = 0x8034EAB8u + (uint32_t)i * 0xA8u; uint16_t t = cv64_rd16(ram, f);
              if (t == 0) continue;
              uint32_t dl = cv64_rd32(ram, f + 0x34);
              if (!((t & 0x0390) || (dl >> 24) == 0x80)) continue;
              api->Log("free_camera", "FIG %08X t=%04X dl=%08X pos=%.0f,%.0f,%.0f sz=%.2f par=%08X", f, t, dl,
                       cv64_rdf(ram, f + 0x40), cv64_rdf(ram, f + 0x44), cv64_rdf(ram, f + 0x48), cv64_rdf(ram, f + 0x58), cv64_rd32(ram, f + 0x10)); } } }
        for (int i = 0; i < 512; ++i) {
            uint32_t f = 0x8034EAB8u + (uint32_t)i * 0xA8u;
            uint16_t t = cv64_rd16(ram, f);
            if (t == 0 || (t & 0x8000) || f == root) continue;
            /* skip special figures, except the map's cloud layer that floats above him (0x2000 type, segment-6 list) */
            if ((t & 0x0390) && !((t & 0x2000) && (cv64_rd32(ram, f + 0x34) >> 24) == 0x06)) continue;
            bool mine = false;
            for (int k = 0; k < s_spKeepN; ++k) if (f == s_spKeep[k]) mine = true;
            for (uint32_t q = cv64_rd32(ram, f + 0x10), n = 0; cv64_addr_ok(q, 0x14) && n < 40; q = cv64_rd32(ram, q + 0x10), ++n)
                { if (q == root) { mine = true; break; }
                  for (int k = 0; k < s_spKeepN; ++k) if (q == s_spKeep[k]) { mine = true; break; } if (mine) break; }
            for (int k = 0; k < s_spKeepN && !mine; ++k) if (s_spKeep[k] == f) mine = true;
            if (mine) continue;
            cv64_wr16(ram, f, (uint16_t)(t | 0x8000));
            bool known = false; for (int k = 0; k < s_mapN; ++k) if (s_mapHid[k] == f) { known = true; break; }
            if (!known && s_mapN < 512) {
                cv64_wr32(ram, ADDR_EMPTY_DL, 0xDF000000u); cv64_wr32(ram, ADDR_EMPTY_DL + 4, 0);
                uint32_t dl = cv64_rd32(ram, f + 0x34);
                s_mapDl[s_mapN] = dl;
                if (cfg.special_hide_map_dl && dl != 0 && (dl >> 24) != 0x80) cv64_wr32(ram, f + 0x34, ADDR_EMPTY_DL & 0x00FFFFFFu);
                s_mapHid[s_mapN++] = f;
            }
        }
    } else {
        for (int k = 0; k < s_mapN; ++k) {
            cv64_wr16(ram, s_mapHid[k], (uint16_t)(cv64_rd16(ram, s_mapHid[k]) & 0x7FFF));
            if (cv64_rd32(ram, s_mapHid[k] + 0x34) == (ADDR_EMPTY_DL & 0x00FFFFFFu)) cv64_wr32(ram, s_mapHid[k] + 0x34, s_mapDl[k]);
        }
        if (s_mapN) api->Log("free_camera", "special: %d scenery figures shown again", s_mapN);
        s_mapN = 0;
        for (int k = 0; k < s_ownN; ++k) cv64_wr16(ram, s_ownPaused[k] + 2, (uint16_t)(cv64_rd16(ram, s_ownPaused[k] + 2) & ~0x4000));
        if (s_ownN) api->Log("free_camera", "special: %d scenery objects released", s_ownN);
        s_ownN = 0;
    }
}
/* the scene disappears around him: the 3D view and effects cameras (0x8009B438/43C) only
 * draw a thin slice of depth around his distance (projection params at camera+0x34:
 * fovy, aspect, near, far), and the sky cameras (0x8009B430/434) are hidden */
static struct { uint32_t prm[2]; uint32_t nearf[2], farf[2], fovy[2]; uint32_t skyCam[2]; uint32_t skyPrm[2], skyNear[2], skyFar[2]; bool on; } s_clip;
static float s_clipFov;   /* >0: field of view during the special */
static void SpClip(uint8_t* ram, bool on, float dist, float half, float farHalf = -1.0f) {
    static const uint32_t CAMS[2] = { 0x8009B438u, 0x8009B43Cu }, SKY[2] = { 0x8009B430u, 0x8009B434u };
    if (on) {
        for (int i = 0; i < 2; ++i) {
            uint32_t cam = cv64_rd32(ram, CAMS[i]);
            uint32_t prm = cv64_addr_ok(cam, 0x40) ? cv64_rd32(ram, cam + 0x34) : 0;
            if (!cv64_addr_ok(prm, 0x14)) continue;
            if (!s_clip.on && !(i == 1 && prm == s_clip.prm[0])) { s_clip.prm[i] = prm; s_clip.nearf[i] = cv64_rd32(ram, prm + 8); s_clip.farf[i] = cv64_rd32(ram, prm + 12); s_clip.fovy[i] = cv64_rd32(ram, prm); }
            float n = dist - half; if (n < 1.0f) n = 1.0f;
            cv64_wrf(ram, prm + 8, n); cv64_wrf(ram, prm + 12, dist + (farHalf > half ? farHalf : half));
            if (s_clipFov > 1.0f) cv64_wrf(ram, prm, s_clipFov);
        }
        for (int i = 0; i < 2; ++i) {
            uint32_t cam = cv64_rd32(ram, SKY[i]);
            if (!cv64_addr_ok(cam, 4)) continue;
            uint16_t t = cv64_rd16(ram, cam);
            if (!(t & 0x8000)) { cv64_wr16(ram, cam, (uint16_t)(t | 0x8000)); s_clip.skyCam[i] = cam; }
            /* the hidden bit does not stop drawing: push the sky's clip planes out of reach */
            uint32_t prm = cv64_addr_ok(cam, 0x40) ? cv64_rd32(ram, cam + 0x34) : 0;
            if (!cv64_addr_ok(prm, 0x14) || prm == s_clip.prm[0] || prm == s_clip.prm[1]) continue;
            if (!s_clip.skyPrm[i] && !(i == 1 && prm == s_clip.skyPrm[0])) {
                s_clip.skyPrm[i] = prm; s_clip.skyNear[i] = cv64_rd32(ram, prm + 8); s_clip.skyFar[i] = cv64_rd32(ram, prm + 12); }
            cv64_wrf(ram, prm + 8, 60000.0f); cv64_wrf(ram, prm + 12, 65000.0f);
        }
        s_clip.on = true;
    } else if (s_clip.on) {
        for (int i = 0; i < 2; ++i) if (s_clip.prm[i] && cv64_addr_ok(s_clip.prm[i], 0x14)) {
            cv64_wr32(ram, s_clip.prm[i] + 8, s_clip.nearf[i]); cv64_wr32(ram, s_clip.prm[i] + 12, s_clip.farf[i]); cv64_wr32(ram, s_clip.prm[i], s_clip.fovy[i]); }
        s_clipFov = 0;
        for (int i = 0; i < 2; ++i) if (s_clip.skyPrm[i] && cv64_addr_ok(s_clip.skyPrm[i], 0x14)) {
            cv64_wr32(ram, s_clip.skyPrm[i] + 8, s_clip.skyNear[i]); cv64_wr32(ram, s_clip.skyPrm[i] + 12, s_clip.skyFar[i]); }
        for (int i = 0; i < 2; ++i) if (s_clip.skyCam[i]) cv64_wr16(ram, s_clip.skyCam[i], (uint16_t)(cv64_rd16(ram, s_clip.skyCam[i]) & 0x7FFF));
        memset(&s_clip, 0, sizeof(s_clip));
    }
}
/* flame aura: game fire effects (EFFECT_ID_FIRE), created by the camera stub on request
 * (0x620 = 1, id 0x62C, flags 0x624, result Effect* at 0x628) and moved every frame by
 * writing their EffectVisualInfo (Effect+0x6C): position +0x28, scale +0x34. At the end
 * they get EFF_VISUAL_FLAG_DESTROY (bit 3) in visual_info->flags. */
static const uint32_t ADDR_FX_REQ = 0x80600620u, ADDR_FX_FLAGS = 0x80600624u, ADDR_FX_RES = 0x80600628u, ADDR_FX_ID = 0x8060062Cu;
static int s_fireLogged;
static bool FxValid(uint8_t* ram, uint32_t e) {
    return e >= 0x80342060u && e < 0x80342060u + 384u * 0x74u && cv64_rd16(ram, e) != 0 && cv64_addr_ok(cv64_rd32(ram, e + 0x6C), 0x40);
}
/* the fire cross: points on a plane behind him facing the camera, ordered from the
 * crossing outward so it grows from the centre. (u = sideways, v = height above his feet) */
static int s_crossN; static float s_crossU[48], s_crossV[48];
static float s_beamFx, s_beamFz = 1.0f;   /* Carrie's facing (unit, world x/z) for the beam */
static bool SpBeam() { return s_char == 1 && cfg.carrie_beam; }
static void FlameColour(uint8_t* ram, uint32_t vi, uint32_t m, uint32_t core, uint32_t edge) {
    cv64_wr32(ram, vi + 0x48, core); cv64_wr32(ram, vi + 0x4C, edge);
    if (cv64_addr_ok(m, 0x1C)) { cv64_wr32(ram, m + 0x14, core); cv64_wr32(ram, m + 0x18, edge); }
}
static void SpCrossLayout() {
    if (s_crossN) return;
    if (cfg.special_cross_single) {   /* one long flame per part: up, down, right, left, all from the crossing */
        for (int k = 0; k < 2; ++k) { s_crossU[k] = 0; s_crossV[k] = cfg.special_cross_arm_height; }
        s_crossN = 2; return;
    }
    float step = cfg.special_cross_step > 1.0f ? cfg.special_cross_step : 1.0f;
    float u[96], v[96], d[96]; int n = 0;
    for (float y = cfg.special_cross_bottom; y <= cfg.special_cross_top + 0.01f && n < 96; y += step) { u[n] = 0; v[n] = y; ++n; }
    for (float x = step; x <= cfg.special_cross_arm + 0.01f && n < 94; x += step) {
        u[n] = x; v[n] = cfg.special_cross_arm_height; ++n; u[n] = -x; v[n] = cfg.special_cross_arm_height; ++n; }
    if (cfg.special_cross_point > 0.0f && n < 92) {   /* gothic points just past the four ends */
        float o = step * 0.75f, A = cfg.special_cross_arm_height;
        u[n] = 0; v[n] = cfg.special_cross_top + o; ++n;      u[n] = 0; v[n] = cfg.special_cross_bottom - o; ++n;
        u[n] = cfg.special_cross_arm + o; v[n] = A; ++n;     u[n] = -(cfg.special_cross_arm + o); v[n] = A; ++n; }
    for (int i = 0; i < n; ++i) { float dv = v[i] - cfg.special_cross_arm_height; d[i] = sqrtf(u[i] * u[i] + dv * dv); }
    for (int i = 1; i < n; ++i) for (int j = i; j > 0 && d[j] < d[j - 1]; --j) {
        float t; t = d[j]; d[j] = d[j - 1]; d[j - 1] = t; t = u[j]; u[j] = u[j - 1]; u[j - 1] = t; t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
    int max = 48 - (cfg.special_flames > 0 ? cfg.special_flames : 0);
    s_crossN = n < max ? n : max;
    for (int i = 0; i < s_crossN; ++i) { s_crossU[i] = u[i]; s_crossV[i] = v[i]; }
}
/* the game's flames are flat cards: turn each one to face the camera every frame */
static void FlameFaceCamera(uint8_t* ram, uint32_t vi, uint32_t m, float x, float z) {
    float ex = cv64_rdf(ram, ADDR_HOOK_EYE), ez = cv64_rdf(ram, ADDR_HOOK_EYE + 8);
    int16_t yaw = (int16_t)lroundf(atan2f(ex - x, ez - z) * (32768.0f / 3.14159265f)) ;
    yaw = (int16_t)(yaw + cfg.special_flame_yaw_ofs);
    cv64_wr16(ram, vi + 0x42, (uint16_t)yaw);
    if (cv64_addr_ok(m, 0x54)) cv64_wr16(ram, m + 0x4E, (uint16_t)yaw);
}
static void SpFireAura(uint8_t* ram, bool on, float t, float cx, float cy, float cz, float size, float w, float crossW = 0.0f, float feetY = 0.0f) {
    if (!on) {
        for (int i = 0; i < s_fireN; ++i)
            if (FxValid(ram, s_fire[i])) { uint32_t vi = cv64_rd32(ram, s_fire[i] + 0x6C); cv64_wr32(ram, vi, cv64_rd32(ram, vi) | 0x8u); }
        if (s_fireN) { s_oldFireN = s_fireN; for (int i = 0; i < s_fireN; ++i) { s_oldFire[i] = s_fire[i]; s_oldFireVi[i] = s_fireVi[i]; } s_oldFireAt = GetTickCount64(); }
        api->Log("free_camera", "special: %d flames put out, %d lost and remade, %d unhidden, req %08X", s_fireN, s_fireLost, s_fireFixed, cv64_rd32(ram, ADDR_FX_REQ));
        s_fireLost = 0; s_fireFixed = 0;
        s_fireN = 0; cv64_wr32(ram, ADDR_FX_REQ, 0); cv64_wr32(ram, ADDR_FX_RES, 0);
        return;
    }
    uint32_t res = cv64_rd32(ram, ADDR_FX_RES);
    if (res) {
        cv64_wr32(ram, ADDR_FX_RES, 0);
        if (FxValid(ram, res) && s_fireN < 48) { s_fireVi[s_fireN] = cv64_rd32(ram, res + 0x6C); s_fire[s_fireN++] = res;
            if (s_fireN == 1 || s_fireN == 2) { uint32_t vi = s_fireVi[s_fireN - 1], m = cv64_rd32(ram, vi + 4);
                api->Log("free_camera", "special: flame %d cam %08X parent %08X | cams %08X %08X %08X %08X fxmgr cam %08X", s_fireN, cv64_rd32(ram, vi + 8),
                         cv64_addr_ok(m, 0x14) ? cv64_rd32(ram, m + 0x10) : 0, cv64_rd32(ram, 0x8009B430u), cv64_rd32(ram, 0x8009B434u), cv64_rd32(ram, 0x8009B438u), cv64_rd32(ram, 0x8009B43Cu),
                         cv64_addr_ok(cv64_rd32(ram, 0x800DD0D0u), 0x28) ? cv64_rd32(ram, cv64_rd32(ram, 0x800DD0D0u) + 0x24) : 0); }
            if (s_fireLogged++ < 3) api->Log("free_camera", "special: flame %d = %08X id %04X vi %08X", s_fireN, res, cv64_rd16(ram, res), cv64_rd32(ram, res + 0x6C)); }
        else if (s_fireLogged++ < 3) api->Log("free_camera", "special: effect create returned %08X", res);
    }
    /* a flame can die on its own (the game destroys it when it cannot get a model) and its
     * slot may then hold another object: drop those so a new flame is made in its place */
    for (int i = 0; i < s_fireN; ) {
        uint32_t e = s_fire[i];
        int why = !FxValid(ram, e) ? 1 : (cv64_rd16(ram, e) & 0x7FF) != 0x00C1 ? 2 : cv64_rd32(ram, e + 0x6C) != s_fireVi[i] ? 3 : 0;
        if (!why) { ++i; continue; }
        if (s_fireLost < 4) api->Log("free_camera", "special: flame %08X lost (%d) id %04X vi %08X/%08X", e, why, cv64_rd16(ram, e), cv64_rd32(ram, e + 0x6C), s_fireVi[i]);
        ++s_fireLost;
        for (int k = i; k + 1 < s_fireN; ++k) { s_fire[k] = s_fire[k + 1]; s_fireVi[k] = s_fireVi[k + 1]; }
        --s_fireN;
    }
    int want = cfg.special_flames > 0 ? cfg.special_flames : 0;
    if (crossW > 0.0f) { if (SpBeam()) want += cfg.carrie_beam_n < 40 ? cfg.carrie_beam_n : 40; else { SpCrossLayout(); want += s_crossN; } }
    if (s_fireN < want && !cv64_rd32(ram, ADDR_FX_REQ)) {
        cv64_wr32(ram, ADDR_FX_ID, 0); cv64_wr32(ram, ADDR_FX_FLAGS, 0); cv64_wr32(ram, ADDR_FX_REQ, 1);
    }
    int nAura = cfg.special_flames > 0 ? cfg.special_flames : 0;
    for (int i = 0; i < s_fireN; ++i) {
        if (!FxValid(ram, s_fire[i])) continue;
        uint32_t vi = cv64_rd32(ram, s_fire[i] + 0x6C);
        /* make sure it is drawn: no hide bit, and its own fire display list (the scenery hiding may
         * have swapped it for the empty one before the flame was known) */
        for (int k = 0; k < 2; ++k) {
            uint32_t m = k ? cv64_rd32(ram, s_fire[i] + 0x24) : cv64_rd32(ram, vi + 4);
            if (!cv64_addr_ok(m, 0x38)) continue;
            cv64_wr16(ram, m, (uint16_t)(cv64_rd16(ram, m) & 0x7FFF));
            uint32_t dl = cv64_rd32(ram, m + 0x34);
            if (dl == (ADDR_EMPTY_DL & 0x00FFFFFFu)) { if (s_fireDl) { cv64_wr32(ram, m + 0x34, s_fireDl); ++s_fireFixed; } }
            else if (k == 0 && dl && !s_fireDl) s_fireDl = dl;
        }
        if (i >= nAura && SpBeam()) {   /* the beam: flames laid on their side along her facing, growing out of her hand */
            int c = i - nAura, nb = cfg.carrie_beam_n > 1 ? cfg.carrie_beam_n : 2; if (c >= nb) continue;
            float step = cfg.carrie_beam_len / (float)(nb - 1);
            float along = cfg.carrie_beam_start + step * (float)c;
            float reach = crossW * (cfg.carrie_beam_start + cfg.carrie_beam_len + step);
            float vis = (reach - along) / step; vis = vis < 0 ? 0 : vis > 1 ? 1 : vis;
            float rxs = s_beamFz, rzs = -s_beamFx;   /* her right */
            float qx = cx + (s_beamFx * along + rxs * cfg.carrie_beam_side) * size, qz = cz + (s_beamFz * along + rzs * cfg.carrie_beam_side) * size;
            float qy = cy + cfg.carrie_beam_height * size;
            float pulse = 1.0f + 0.12f * sinf(t * 6.2832f * 9.0f + c * 0.9f);
            float sc = cfg.carrie_beam_scale * size * vis * pulse * (c == 0 ? 1.3f : 1.0f);
            /* the flame is a card facing the camera: roll it so its tongue points along the beam on screen */
            float ex3 = cv64_rdf(ram, ADDR_HOOK_EYE), ez3 = cv64_rdf(ram, ADDR_HOOK_EYE + 8);
            float vx = cx - ex3, vz = cz - ez3;            /* camera -> her */
            float side = vx * s_beamFz - vz * s_beamFx;    /* beam to the screen's right or left */
            int16_t roll = (int16_t)(side > 0 ? cfg.carrie_beam_roll : -cfg.carrie_beam_roll);
            uint32_t m = cv64_rd32(ram, vi + 4);
            cv64_wrf(ram, vi + 0x28, qx); cv64_wrf(ram, vi + 0x2C, qy); cv64_wrf(ram, vi + 0x30, qz);
            float th = sc * cfg.carrie_beam_thick;   /* rolled on its side: x is the beam's thickness */
            cv64_wrf(ram, vi + 0x34, th); cv64_wrf(ram, vi + 0x38, sc * 1.6f); cv64_wrf(ram, vi + 0x3C, th);
            cv64_wr16(ram, vi + 0x44, (uint16_t)roll);
            FlameColour(ram, vi, m, cfg.carrie_core, cfg.carrie_edge);
            if (cv64_addr_ok(m, 0x20) && cfg.special_flame_fog) cv64_wr32(ram, m + 0x1C, cfg.special_flame_fog);
            FlameFaceCamera(ram, vi, m, qx, qz);
            if (cv64_addr_ok(m, 0x64)) {
                cv64_wr16(ram, m + 0x50, (uint16_t)roll);
                cv64_wrf(ram, m + 0x40, qx); cv64_wrf(ram, m + 0x44, qy); cv64_wrf(ram, m + 0x48, qz);
                cv64_wrf(ram, m + 0x58, th * 0.1f); cv64_wrf(ram, m + 0x5C, sc * 0.16f); cv64_wrf(ram, m + 0x60, th * 0.1f);
            }
            continue;
        }
        if (i < nAura && SpBeam()) {   /* the glow at her heart: small light flames gathered in front of her chest */
            float ang = (float)i * 2.39996f, rr = i == 0 ? 0.0f : 0.8f + 0.3f * (float)(i % 4);
            float rxs = s_beamFz, rzs = -s_beamFx;
            float off = rr * cosf(ang + t * 3.0f), up = rr * sinf(ang + t * 3.0f) * 0.8f;
            float qx = cx + (s_beamFx * cfg.carrie_glow_forward + rxs * off) * size, qz = cz + (s_beamFz * cfg.carrie_glow_forward + rzs * off) * size;
            float qy = cy + (cfg.carrie_glow_height + up) * size;
            float pulse = 1.0f + 0.2f * sinf(t * 6.2832f * 3.0f + i);
            float sc = cfg.carrie_glow_scale * size * w * pulse * (i == 0 ? 1.0f : 0.55f) * (1.0f + 0.6f * crossW);
            uint32_t m = cv64_rd32(ram, vi + 4);
            cv64_wrf(ram, vi + 0x28, qx); cv64_wrf(ram, vi + 0x2C, qy); cv64_wrf(ram, vi + 0x30, qz);
            cv64_wrf(ram, vi + 0x34, sc); cv64_wrf(ram, vi + 0x38, sc * 1.2f); cv64_wrf(ram, vi + 0x3C, sc);
            cv64_wr16(ram, vi + 0x44, 0);
            FlameColour(ram, vi, m, cfg.carrie_core, cfg.carrie_edge);
            if (cv64_addr_ok(m, 0x20) && cfg.special_flame_fog) cv64_wr32(ram, m + 0x1C, cfg.special_flame_fog);
            FlameFaceCamera(ram, vi, m, qx, qz);
            if (cv64_addr_ok(m, 0x64)) {
                cv64_wr16(ram, m + 0x50, 0);
                cv64_wrf(ram, m + 0x40, qx); cv64_wrf(ram, m + 0x44, qy); cv64_wrf(ram, m + 0x48, qz);
                cv64_wrf(ram, m + 0x58, sc * 0.1f); cv64_wrf(ram, m + 0x5C, sc * 0.12f); cv64_wrf(ram, m + 0x60, sc * 0.1f);
            }
            continue;
        }
        if (i >= nAura) {
            int c = i - nAura; if (c >= s_crossN) continue;
            if (cfg.special_cross_single) {
                float ex2 = cv64_rdf(ram, ADDR_HOOK_EYE), ez2 = cv64_rdf(ram, ADDR_HOOK_EYE + 8);
                float bx2 = cx - ex2, bz2 = cz - ez2, bl2 = sqrtf(bx2 * bx2 + bz2 * bz2);
                if (bl2 < 0.01f) { bx2 = 0; bz2 = 1; bl2 = 1; }
                bx2 /= bl2; bz2 /= bl2;
                /* 0: one tall flame for the whole upright, 1: one wide flame for the whole beam
                 * (the game's fire only looks right standing up, so both stand) */
                float back = cfg.special_cross_back + (c == 1 ? 1.5f : 0.0f);
                float qx = cx + bx2 * back * size, qz = cz + bz2 * back * size;
                float k = cfg.special_cross_piece_len;
                float qy, sx, sy;
                if (c == 0) { qy = feetY + cfg.special_cross_bottom * size;   /* the fire grows up from its point */
                              sx = cfg.special_cross_piece_w * size * crossW; sy = (cfg.special_cross_top - cfg.special_cross_bottom) * k * size * crossW; }
                else        { qy = feetY + (cfg.special_cross_arm_height - cfg.special_cross_beam_low) * size;
                              sx = 2.0f * cfg.special_cross_arm * k * cfg.special_cross_beam_wide * size * crossW;
                              sy = cfg.special_cross_beam_tall * k * size * crossW; }
                int16_t roll = 0;
                uint32_t m = cv64_rd32(ram, vi + 4);
                cv64_wrf(ram, vi + 0x28, qx); cv64_wrf(ram, vi + 0x2C, qy); cv64_wrf(ram, vi + 0x30, qz);
                cv64_wrf(ram, vi + 0x34, sx); cv64_wrf(ram, vi + 0x38, sy); cv64_wrf(ram, vi + 0x3C, sx);
                cv64_wr16(ram, vi + 0x44, (uint16_t)roll);
                if (cv64_addr_ok(m, 0x20) && cfg.special_flame_fog) cv64_wr32(ram, m + 0x1C, cfg.special_flame_fog);
                FlameFaceCamera(ram, vi, m, qx, qz);
                if (cv64_addr_ok(m, 0x64)) {
                    cv64_wr16(ram, m + 0x50, (uint16_t)roll);
                    cv64_wrf(ram, m + 0x40, qx); cv64_wrf(ram, m + 0x44, qy); cv64_wrf(ram, m + 0x48, qz);
                    cv64_wrf(ram, m + 0x58, sx * 0.1f); cv64_wrf(ram, m + 0x5C, sy * 0.1f); cv64_wrf(ram, m + 0x60, sx * 0.1f);
                }
                continue;
            }
            float ex2 = cv64_rdf(ram, ADDR_HOOK_EYE), ez2 = cv64_rdf(ram, ADDR_HOOK_EYE + 8);
            float bx2 = cx - ex2, bz2 = cz - ez2, bl2 = sqrtf(bx2 * bx2 + bz2 * bz2);
            if (bl2 < 0.01f) { bx2 = 0; bz2 = 1; bl2 = 1; }
            bx2 /= bl2; bz2 /= bl2;
            float rx = bz2, rz = -bx2;                       /* sideways on the cross plane */
            float back = cfg.special_cross_back + (s_crossU[c] != 0.0f ? 1.5f : 0.0f);   /* arms just behind the shaft: one shape */
            float qx = cx + bx2 * back * size + rx * s_crossU[c] * size;
            float qz = cz + bz2 * back * size + rz * s_crossU[c] * size;
            float qy = feetY + s_crossV[c] * size;
            /* gothic cross: thin at the crossing, flaring out toward the four ends */
            float nrm;
            if (s_crossU[c] == 0.0f) {
                float dv = s_crossV[c] - cfg.special_cross_arm_height;
                float up = cfg.special_cross_top - cfg.special_cross_arm_height, dn = cfg.special_cross_arm_height - cfg.special_cross_bottom;
                nrm = dv >= 0 ? (up > 1 ? dv / up : 1) : (dn > 1 ? -dv / dn : 1);
            } else nrm = cfg.special_cross_arm > 1 ? fabsf(s_crossU[c]) / cfg.special_cross_arm : 1;
            float flare;
            if (nrm > 1.001f) flare = cfg.special_cross_point;            /* the small point past the end */
            else flare = cfg.special_cross_center + (cfg.special_cross_tip - cfg.special_cross_center) * nrm * nrm;
            if (s_crossU[c] != 0.0f) flare *= cfg.special_cross_arm_size;   /* arm flames grow upward: keep them lower */
            float sc = cfg.special_cross_scale * size * crossW * flare;
            cv64_wrf(ram, vi + 0x28, qx); cv64_wrf(ram, vi + 0x2C, qy); cv64_wrf(ram, vi + 0x30, qz);
            cv64_wrf(ram, vi + 0x34, sc); cv64_wrf(ram, vi + 0x38, sc * 1.4f); cv64_wrf(ram, vi + 0x3C, sc);
            uint32_t m = cv64_rd32(ram, vi + 4);
            if (cfg.special_cross_energy) {   /* energy: the fire's two colours become light */
                cv64_wr32(ram, vi + 0x48, cfg.special_cross_core); cv64_wr32(ram, vi + 0x4C, cfg.special_cross_edge);
                if (cv64_addr_ok(m, 0x1C)) { cv64_wr32(ram, m + 0x14, cfg.special_cross_core); cv64_wr32(ram, m + 0x18, cfg.special_cross_edge); }
            }
            /* arm flames lie on their side, pointing outward, so the arms read as beams */
            if (cfg.special_cross_roll && s_crossU[c] != 0.0f) {
                int16_t roll = (int16_t)(s_crossU[c] > 0 ? -cfg.special_cross_roll : cfg.special_cross_roll);
                cv64_wr16(ram, vi + 0x44, (uint16_t)roll);
                if (cv64_addr_ok(m, 0x54)) cv64_wr16(ram, m + 0x50, (uint16_t)roll);
            }
            if (cv64_addr_ok(m, 0x20) && cfg.special_flame_fog) cv64_wr32(ram, m + 0x1C, cfg.special_flame_fog);   /* the dark fog must not bleach the fire */
            FlameFaceCamera(ram, vi, m, qx, qz);
            if (cv64_addr_ok(m, 0x64)) {
                cv64_wrf(ram, m + 0x40, qx); cv64_wrf(ram, m + 0x44, qy); cv64_wrf(ram, m + 0x48, qz);
                cv64_wrf(ram, m + 0x58, sc * 0.1f); cv64_wrf(ram, m + 0x5C, sc * 0.14f); cv64_wrf(ram, m + 0x60, sc * 0.1f);
            }
            continue;
        }
        /* one flame rising behind him (seen from the camera) and wrapping round his sides:
         * flame 0 is the big one right behind, the others are smaller ones at the edges,
         * fanned out around his back, all leaning a little toward the camera */
        float ex = cv64_rdf(ram, ADDR_HOOK_EYE), ez = cv64_rdf(ram, ADDR_HOOK_EYE + 8);
        float bx = cx - ex, bz = cz - ez, bl = sqrtf(bx * bx + bz * bz);
        if (bl < 0.01f) { bx = 0; bz = 1; bl = 1; }
        bx /= bl; bz /= bl;                                  /* camera -> him: "behind" */
        int nf = cfg.special_flames > 0 ? cfg.special_flames : 1;
        float fan = 0, grow, rr, sc0;
        if (i == 0) { fan = 0; rr = cfg.special_flame_back; sc0 = cfg.special_flame_scale; }
        else {
            int k = (i + 1) / 2; float side = (i & 1) ? 1.0f : -1.0f; int pairs = (nf) / 2;
            fan = side * (35.0f + 85.0f * (pairs > 1 ? (float)(k - 1) / (float)(pairs - 1) : 0.5f)) * DEG;
            rr = cfg.special_flame_radius; sc0 = cfg.special_flame_scale * cfg.special_flame_side;
        }
        float ca = cosf(fan), sa = sinf(fan);
        float dx = bx * ca - bz * sa, dz = bx * sa + bz * ca;
        float px_ = cx + dx * rr * size, pz_ = cz + dz * rr * size;
        float y = cy + (i == 0 ? cfg.special_flame_low : cfg.special_flame_low + cfg.special_flame_high * 0.25f * (float)((i + 1) / 2)) * size;
        grow = w;
        float sc = sc0 * size * grow;
        float r = 0, a = 0; (void)r; (void)a;
        cv64_wrf(ram, vi + 0x28, px_); cv64_wrf(ram, vi + 0x2C, y); cv64_wrf(ram, vi + 0x30, pz_);
        cv64_wrf(ram, vi + 0x34, sc); cv64_wrf(ram, vi + 0x38, sc * 1.4f); cv64_wrf(ram, vi + 0x3C, sc);
        { uint32_t m = cv64_rd32(ram, vi + 4);
          if (cv64_addr_ok(m, 0x20) && cfg.special_flame_fog) cv64_wr32(ram, m + 0x1C, cfg.special_flame_fog);
          FlameFaceCamera(ram, vi, m, px_, pz_);
          if (cv64_addr_ok(m, 0x64)) {
              cv64_wrf(ram, m + 0x40, px_); cv64_wrf(ram, m + 0x44, y); cv64_wrf(ram, m + 0x48, pz_);
              cv64_wrf(ram, m + 0x58, sc * 0.1f); cv64_wrf(ram, m + 0x5C, sc * 0.14f); cv64_wrf(ram, m + 0x60, sc * 0.1f);
          } }
    }
}
static float SpSmooth(float x) { if (x <= 0) return 0; if (x >= 1) return 1; return x * x * (3.0f - 2.0f * x); }
/* Reinhardt's acting in the special. The two approved poses (arms crossed / burst) stay; this gives the way between them weight:
 * he is lifted off the ground, toes trailing, pulls everything in, bursts open past the pose and settles, then keeps pushing while he floats. */
static float SpBump(float t, float a, float b) { float x = (t - a) / (b - a); if (x <= 0 || x >= 1) return 0; x = sinf(3.14159f * x); return x * x; }
static float ReinSurge(float a) { return SpBump(a, 0.9f, 1.9f) + 0.8f * SpBump(a, 2.2f, 3.2f) + 0.7f * SpBump(a, 3.3f, 4.2f); }   /* waves of effort after the burst */
static float ReinIn(int k, float t) {    /* how far each part is into the crossed-arms pose: body first, then the arms (upper and fore arm together) */
    if (k >= 3 && k <= 8) return SpSmooth((t - 1.05f) / 1.65f);
    if (k == 1 || k == 2) return SpSmooth((t - 0.55f - 0.12f * (k - 1)) / 1.7f);
    return SpSmooth((t - 1.0f) / 2.0f); }
static float ReinOut(int k, float a) {   /* the burst: chest leads, arms fly past the pose and swing back, head and legs trail */
    a -= k == 1 ? 0.0f : k >= 3 && k <= 8 ? 0.03f : k == 2 ? 0.07f : k >= 11 ? 0.06f + (k >= 14 ? 0.05f : 0.0f) : 0.0f;
    if (a <= 0) return 0; float f = SpSmooth(a / 0.26f); if (a > 0.17f) f += (k >= 11 ? 0.30f : 0.17f) * expf(-(a - 0.17f) * 3.2f) * sinf((a - 0.17f) * 9.0f);
    if (k >= 3 && k <= 8) f += 0.055f * ReinSurge(a) + 0.018f * sinf(a * 2.1f); return f; }
static float ReinDeg(int k, int ax, float t, float tB) {
    float a = t - tB, cr = 0, up = SpBump(t, 0.35f, 2.0f), in = a < 0 ? SpSmooth((t - tB + 1.25f) / 1.15f) : 0, fl = SpSmooth((t - 1.6f) / 1.0f) * (1 - in), h = SpSmooth((a - 0.25f) / 0.8f), su = a > 0 ? ReinSurge(a) : 0;
    if (ax == 2) switch (k) {
        case 1:  return 24 * cr - 7 * up + 14 * in + 1.5f * fl * sinf(t * 2.6f) + h * 2.5f * sinf(t * 1.7f) - 6 * su;
        case 2:  return 12 * cr - 10 * up + 8 * in + 1.5f * fl * sinf(t * 2.6f - 0.7f) + h * 2.0f * sinf(t * 1.7f - 0.8f) - 4 * su;
        case 11: return -42 * cr + 5 * up - 24 * in + 3 * fl * sinf(t * 2.0f) + h * (-4 + 5 * sinf(t * 1.6f)) + 3 * su;
        case 14: return -34 * cr + 4 * up - 13 * in + 3 * fl * sinf(t * 2.0f + 1.6f) + h * (3 + 5 * sinf(t * 1.6f + 1.9f)) + 3 * su;
        case 12: return 68 * cr + 6 * up + 30 * in + 4 * fl * sinf(t * 1.8f + 0.5f) + h * (9 + 6 * sinf(t * 1.4f + 0.8f)) - 6 * su;
        case 15: return 60 * cr + 10 * up + 18 * in + 4 * fl * sinf(t * 1.8f + 2.0f) + h * (4 + 5 * sinf(t * 1.4f + 2.7f)) - 4 * su; }
    if (ax == 0 && k == 1) return 1.5f * fl * sinf(t * 1.5f) + h * 2.5f * sinf(t * 1.1f);
    return 0; }
/* his height on top of the levitation: dip, push, sink as he gathers, thrown up by the blast, then floating */
static float ReinY(float t, float tB) {
    float a = t - tB, y = 0.5f * SpSmooth((t - 1.8f) / 0.8f) * sinf(t * 2.2f);
    float g = 1.8f * SpSmooth((t - tB + 1.2f) / 1.1f); if (a <= 0) return y - g;
    return y - g * expf(-a * 14.0f) + 3.6f * (1 - expf(-a * 9.0f)) * expf(-a * 1.1f) + 0.9f * SpSmooth(a / 1.5f) * sinf(t * 1.7f); }
/* darkness: the map fades into black fog while he stays lit. sys (0x80363AB8) holds the
 * background colour at +0x24010 and the fog range (0..1000 of the depth range) at +0x24028 */
static const uint32_t ADDR_BG_COLOR = 0x80387AC8u, ADDR_FOG_NEAR = 0x80387AE0u, ADDR_FOG_FAR = 0x80387AE2u;
static void SpDark(uint8_t* ram, float d, float pull = 0.0f) {
    if (!sp.darkSaved) { sp.bg0 = cv64_rd32(ram, ADDR_BG_COLOR); sp.fogN0 = cv64_rd16(ram, ADDR_FOG_NEAR);
                         sp.fogF0 = cv64_rd16(ram, ADDR_FOG_FAR); sp.darkSaved = true; }
    if (d < 0) d = 0; if (d > 1) d = 1;
    uint32_t c = 0;
    float dc = d * 2.0f > 1.0f ? 1.0f : d * 2.0f;   /* the colour reaches black first, then the fog closes in */
    for (int sh = 8; sh < 32; sh += 8) c |= (uint32_t)lroundf(((sp.bg0 >> sh) & 0xFF) * (1.0f - dc)) << sh;
    cv64_wr32(ram, ADDR_BG_COLOR, c | (sp.bg0 & 0xFF));
    float n = sp.fogN0 + (cfg.special_dark_near - sp.fogN0) * d, f = sp.fogF0 + (cfg.special_dark_far - sp.fogF0) * d;
    n += (cfg.special_cross_fog_near - n) * pull; f += (cfg.special_cross_fog_far - f) * pull;   /* pulled back: the fog closes in behind him */
    cv64_wr16(ram, ADDR_FOG_NEAR, (uint16_t)lroundf(n)); cv64_wr16(ram, ADDR_FOG_FAR, (uint16_t)lroundf(f));
}
static int s_landDbg; static ULONGLONG s_atariDumpAt; static uint32_t s_wPobj; static int s_wFrozen0; static uint32_t s_radA[64], s_radV[64]; static int s_radN;
struct SpHit { uint32_t a, m; int dmg, hp, tries; }; static SpHit s_hit[32]; static int s_hitN, s_hitGo, s_usedWhipSlot; static ULONGLONG s_landWatch, s_landGrabT0; static float s_landPrevY; static int s_landFell;
static void SpecialStop(uint8_t* ram) {
    s_spT = -1.0f; s_cfx.on = false;
    if (sp.on) { s_landWatch = GetTickCount64(); s_landPrevY = 1e9f; s_landFell = 0; }
    if (s_camMgrPaused) { cv64_wr16(ram, ADDR_CAMERA_MGR + 2, (uint16_t)(cv64_rd16(ram, ADDR_CAMERA_MGR + 2) & ~0x4000)); s_camMgrPaused = false; }
    HudHide(ram, false);
    MapHide(ram, false, 0);
    SpFireAura(ram, false, 0, 0, 0, 0, 0, 0);
    SpClip(ram, false, 0, 0, 0);
    if (sp.darkSaved) { cv64_wr32(ram, ADDR_BG_COLOR, sp.bg0); cv64_wr16(ram, ADDR_FOG_NEAR, sp.fogN0);
                        cv64_wr16(ram, ADDR_FOG_FAR, sp.fogF0); sp.darkSaved = false; }
    cv64_wr32(ram, ADDR_POSE, 0);
    cv64_wr32(ram, ADDR_HOOK_EYE + 0x90, 0);   /* height pin */
    cv64_wr32(ram, ADDR_HOOK_EYE + 0x9C, 0);   /* yaw pin */
    UnfreezeEnemies(ram);
    if (sp.baseTaken) for (int i = 0; i < sp.n; ++i) for (int ax = 0; ax < 3; ++ax)   /* sizes back to normal */
        cv64_wr32(ram, sp.nodes[i].m + 0x58 + (uint32_t)ax * 4, sp.nodes[i].size[ax]);
    if (sp.pobj && sp.baseTaken) cv64_wr16(ram, sp.pobj + 2, (uint16_t)(cv64_rd16(ram, sp.pobj + 2) & ~0x4000)); sp.baseTaken = false;
    sp.on = false;
    api->Log("free_camera", "special: end");
}
/* the two specials have their own timing: Reinhardt's comes from mod.ini, hers is a fixed scene */
static struct { float orbit, charge, hold, out, lift, strain, burstAt; int flames; char sound[MAX_PATH], scream[MAX_PATH]; } s_spBase;
static void SpTimingSave() { s_spBase = { cfg.special_orbit_s, cfg.special_charge_s, cfg.special_hold_s, cfg.special_out_s, cfg.special_lift, cfg.special_strain, cfg.special_sound_burst, cfg.special_flames, {}, {} };
    memcpy(s_spBase.sound, cfg.special_sound, MAX_PATH); memcpy(s_spBase.scream, cfg.special_scream, MAX_PATH); }
static void SpTimingApply() {
    if (s_timingDirty) { SpTimingSave(); s_timingDirty = false; }
    bool c = SpBeam();
    cfg.special_orbit_s = c ? 2.2f : s_spBase.orbit; cfg.special_charge_s = c ? C_FIRE_T - 2.2f : s_spBase.charge; cfg.special_hold_s = c ? 12.4f : s_spBase.hold;
    cfg.special_out_s = c ? 1.0f : s_spBase.out; cfg.special_lift = c ? 0.0f : s_spBase.lift; cfg.special_strain = c ? 0.0f : s_spBase.strain;
    cfg.special_sound_burst = c ? C_FIRE_T : s_spBase.burstAt; cfg.special_flames = c ? 0 : s_spBase.flames;
    memcpy(cfg.special_sound, c ? cfg.carrie_sound : s_spBase.sound, MAX_PATH);
    if (c) cfg.special_scream[0] = 0; else memcpy(cfg.special_scream, s_spBase.scream, MAX_PATH);
}
static int s_spAng[96][3]; static float s_carrieDist = 17.0f;
/* returns true while the special drives the frame (camera, pose, input) */
static bool SpecialUpdate(uint8_t* ram, uint32_t* keys, bool ok, float camEx, float camEy, float camEz) {
    LONG req = InterlockedExchange(&s_specialReq, 0);
    {   /* controller: the special's button (the host shows it as both sticks pressed in) */
        static ULONGLONG until; static bool was; PadNow p; bool both = PadState(&p) && (p.btn & 0xC0) == 0xC0; ULONGLONG t = GetTickCount64(); if (both && !was) until = t + 500; was = both; if (cfg.special_enabled && !sp.on && t < until) req = 1; if (sp.on) until = 0;
    }
    {   /* test: CV64_SPECIAL_DELAY=ms starts it once, that long after the player appears */
        static int delay = -2; static ULONGLONG seen;
        if (delay == -2) { char ev[16] = ""; delay = GetEnvironmentVariableA("CV64_SPECIAL_DELAY", ev, sizeof(ev)) ? atoi(ev) : -1; }
        static int reps = -1, gap = 3000; static ULONGLONG lastEnd;
        if (reps < 0) { char ev[16] = ""; reps = GetEnvironmentVariableA("CV64_SPECIAL_REPEAT", ev, sizeof(ev)) ? atoi(ev) : 0; if (GetEnvironmentVariableA("CV64_SPECIAL_GAP", ev, sizeof(ev))) gap = atoi(ev); }
        if (delay >= 0 && ok) { if (!seen) seen = GetTickCount64(); else if (GetTickCount64() - seen >= (ULONGLONG)delay) { req = 1; delay = -1; } }
        /* CV64_SPECIAL_REPEAT=n: n more specials, each 3 s after the previous one ended */
        static bool wasOn;
        if (sp.on && !wasOn && delay == -1 && lastEnd) --reps;      /* a repeat actually started */
        wasOn = sp.on;
        if (delay == -1 && reps > 0 && ok) { if (sp.on) lastEnd = 0; else if (!lastEnd) lastEnd = GetTickCount64();
                                             else if (GetTickCount64() - lastEnd >= (ULONGLONG)gap) req = 1; }
    }
    {   /* test: CV64_HUDMASK=hex,hex,... hides those HUD graphics, switching every 3 s */
        static char hm[128]; static int hmInit; static ULONGLONG t0;
        if (!hmInit) { hmInit = 1; if (!GetEnvironmentVariableA("CV64_HUDMASK", hm, sizeof(hm))) hm[0] = 0; }
        uint32_t o = hm[0] && ok ? HudObj(ram) : 0;
        if (o) {
            if (!t0) t0 = GetTickCount64();
            int idx = (int)((GetTickCount64() - t0) / 3000); const char* c = hm;
            for (int k = 0; k < idx && c; ++k) { c = strchr(c, ','); if (c) ++c; }
            unsigned mask = c ? strtoul(c, nullptr, 16) : 0;
            static unsigned lastMask = 0xFFFFFFFF; if (mask != lastMask) { lastMask = mask; api->Log("free_camera", "hudmask %X", mask); }
            for (int k = 0; k < 15; ++k) { uint32_t m = cv64_rd32(ram, o + 0x24 + k * 4); if (!cv64_addr_ok(m, 4)) continue;
                uint16_t t = cv64_rd16(ram, m); cv64_wr16(ram, m, (uint16_t)((mask >> k) & 1 ? (t | 0x8000) : (t & 0x7FFF))); }
        }
    }
    static bool testStart = GetEnvironmentVariableA("CV64_SPECIAL_DELAY", nullptr, 0) > 0;
    if (DoorOpening(ram)) req = 0;
    {   /* special bar: visible with the HUD, fills while playing */
        static LONGLONG last; LONGLONG now, fq; QueryPerformanceCounter((LARGE_INTEGER*)&now); QueryPerformanceFrequency((LARGE_INTEGER*)&fq);
        float dt = last ? (float)(now - last) / (float)fq : 0.0f; last = now; if (dt > 0.25f) dt = 0.25f;
        uint32_t ho = HudObj(ram), hp = ho ? cv64_rd32(ram, ho + 0x70) : 0;
        s_freeOk = ok; bool hudOn = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA) != 0 && cv64_rd16(ram, ADDR_SYS_CURRENT_MENU) == 0 && !sp.on && ho && cv64_addr_ok(hp, 4) && !(cv64_rd8(ram, hp) & 0xC3);
        /* the game builds its HUD behind a black screen and may take it away again (opening scene): wait until it stays */
        static int steady; bool dark = cv64_rd16(ram, 0x80387AD6u) != 0 && cv64_rd8(ram, 0x80387ADBu) > 150; steady = hudOn && !dark && !(cv64_rd32(ram, ADDR_SYS_CUTSCENE_FLAGS) & 1u) ? steady + 1 : 0; if (steady > 1000) steady = 1000;
        s_meterShow = steady > 12 || (hudOn && !dark && s_meterShow && steady) ? 1 : 0;
        s_lifeNow = (int16_t)cv64_rd16(ram, 0x80389C3Eu);                      /* SaveStruct_gameplay.life */
        if (cfg.hudbar_enabled && s_hudBarOk >= 0 && ho && !sp.on) {            /* our frame replaces the game's bar; the pause menu keeps the game's */
            static bool barHidden; bool inMenu = cv64_rd16(ram, ADDR_SYS_CURRENT_MENU) != 0;
            if (!inMenu || barHidden) for (int k = 7; k <= 9; ++k) { uint32_t m = cv64_rd32(ram, ho + 0x24 + k * 4);
                if (cv64_addr_ok(m, 4)) cv64_wr16(ram, m, (uint16_t)(inMenu ? cv64_rd16(ram, m) & 0x7FFF : cv64_rd16(ram, m) | 0x8000)); }
            barHidden = !inMenu; }
        { char ev[16]; static bool f = false; if (!f && GetEnvironmentVariableA("CV64_METER", ev, sizeof(ev))) { f = true; s_meter = (float)atof(ev); } }
        if (cfg.bar_infinite) s_meter = 1.0f;
        if (hudOn && s_meter < 1.0f && cfg.bar_fill_s > 0.1f) { float m = s_meter + dt / cfg.bar_fill_s; s_meter = m > 1.0f ? 1.0f : m; }
    }
    static float lastX, lastZ; static int stillFrames;
    {   uint32_t pd0 = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        uint32_t r0 = cv64_addr_ok(pd0, 0x10) ? cv64_rd32(ram, pd0 + PD_MODEL) : 0;
        if (ok && cv64_addr_ok(r0, 0x60)) {
            float x = cv64_rdf(ram, r0 + 0x40), z = cv64_rdf(ram, r0 + 0x48);
            int sx = (int8_t)((*keys >> 8) & 0xFF), sy = (int8_t)(*keys & 0xFF);
            bool moving = (x - lastX) * (x - lastX) + (z - lastZ) * (z - lastZ) > 0.01f || sx * sx + sy * sy > 100;
            stillFrames = moving ? 0 : stillFrames + 1; lastX = x; lastZ = z;
        } else stillFrames = 0;
    }
    if (req && !sp.on && cfg.special_still && stillFrames < 3 && !testStart) {
        api->Log("free_camera", "special: only while standing still"); req = 0; }
    if (req && !sp.on && s_oldFireN) {   /* the last special's flames must be gone first, or the new cross comes out faded */
        int alive = 0;
        for (int i = 0; i < s_oldFireN; ++i) { uint32_t e = s_oldFire[i];
            if (e >= 0x80342060u && e < 0x80342060u + 384u * 0x74u && (cv64_rd16(ram, e) & 0x7FF) == 0x00C1 && cv64_rd32(ram, e + 0x6C) == s_oldFireVi[i]) ++alive; }
        ULONGLONG since = GetTickCount64() - s_oldFireAt;
        if ((alive && since < 5000) || since < 600) { api->Log("free_camera", "special: wait, last flames still going out (%d)", alive); req = 0; }
        else s_oldFireN = 0;
    }
    if (req && !sp.on && cfg.bar_enabled && cfg.bar_required && s_meter < 0.999f && !testStart) {
        api->Log("free_camera", "special: bar not full yet (%.0f%%)", s_meter * 100.0f); req = 0; }
    uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
    uint32_t root = cv64_addr_ok(pd, 0x10) ? cv64_rd32(ram, pd + PD_MODEL) : 0;
    if (sp.on && (!ok || root != sp.root || !cv64_addr_ok(root, 0x60))) { SpecialStop(ram); return false; }
    if (!sp.on) {
        if (!req || s_descOn || !ok || !cv64_addr_ok(root, 0x60)) return false;
        if (!cfg.special_pose[s_char == 1 ? 1 : 0][0]) { api->Log("free_camera", "special: no pose for this character yet"); return false; }
        SpTimingApply();
        sp.on = true; sp.root = root; s_meter = 0.0f;   /* the bar is spent */
        QueryPerformanceCounter((LARGE_INTEGER*)&sp.t0);
        sp.px = cv64_rdf(ram, root + 0x40); sp.py = cv64_rdf(ram, root + 0x44); sp.pz = cv64_rdf(ram, root + 0x48);
        sp.yaw16 = (int16_t)cv64_rd16(ram, root + MODEL_YAW);
        sp.pobj = 0;   /* the player's object: paused during the pose so his own animation stops */
        for (uint32_t a = 0x80000400u; a < 0x807FFF00u; a += 4)
            if (cv64_rd32(ram, a + 0x20) == root && cv64_rd32(ram, a + 0x24) == cv64_rd32(ram, 0x800D7AF8)) {
                if (!sp.pobj && cv64_rd16(ram, a - 4) != 0) sp.pobj = a - 4; }   /* header: +0x24 root, +0x28 data */
        sp.n = 0; sp.baseTaken = false; int budget = 300; SpCollect(ram, cv64_rd32(ram, root + 0x0C), 0, &budget);
        SpParsePose(cfg.special_pose[s_char == 1 ? 1 : 0]);
        /* the scene always ends at the same world angle (where the game's flat flames face the
         * camera): he is turned to face it, wherever he was looking */
        if (cfg.special_final_yaw > -999.0f)
            sp.yaw16 = (int16_t)lroundf((cfg.special_final_yaw - 90.0f) * 65536.0f / 360.0f);
        float face = sp.yaw16 * 360.0f / 65536.0f;
        float front = face + 90.0f;                                     /* camera yaw that looks at his face */
        s_beamFx = sinf(front * DEG); s_beamFz = cosf(front * DEG);       /* the way he/she faces */
        { char e[16]; if (GetEnvironmentVariableA("CV64_SPECIAL_CAMOFS", e, sizeof(e))) front += (float)atof(e); }   /* test: side view */
        float h = cfg.special_look_height * (s_char == 1 ? cfg.carrie_size : 1.0f);
        float ox = camEx - sp.px, oz = camEz - sp.pz;
        sp.camYaw0 = atan2f(ox, oz) / DEG;
        sp.camDist0 = sqrtf(ox * ox + oz * oz); if (sp.camDist0 < 20.0f) sp.camDist0 = 20.0f;
        sp.camH0 = camEy - sp.py;
        float d = WrapDeg(front - sp.camYaw0); if (d < 0) d += 360.0f;  /* always the same way round */
        sp.camYawTotal = d + 360.0f;
        if (GetEnvironmentVariableA("CV64_ATARIDUMP", nullptr, 0)) {   /* debug: the collision/health table (128 x 0x9C at 0x800D8248) */
            uint32_t pdm = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA); uint32_t pm = cv64_addr_ok(pdm, 0x10) ? cv64_rd32(ram, pdm + PD_MODEL) : 0;
            for (int i = 0; i < 128; ++i) { uint32_t a = 0x800D8248u + (uint32_t)i * 0x9C; uint16_t fl = cv64_rd16(ram, a);
                if (!(fl & 0x2000)) continue; uint32_t m = cv64_rd32(ram, a + 0x58);
                float x = 0, y = 0, z = 0; if (cv64_addr_ok(m, 0x50)) { x = cv64_rdf(ram, m + 0x40); y = cv64_rdf(ram, m + 0x44); z = cv64_rdf(ram, m + 0x48); }
                api->Log("free_camera", "ATARI %3d fl %04X type %04X hp %d iflags %04X model %08X%s pos %.0f %.0f %.0f", i, fl, cv64_rd16(ram, a + 2), (int16_t)cv64_rd16(ram, a + 8), cv64_rd16(ram, a + 10), m, m == pm ? " PLAYER" : "", x, y, z); } }
        api->Log("free_camera", "special: start (%s) %d nodes, %d pose entries, orbit %.0f deg", s_char == 1 ? "Carrie" : "Reinhardt", sp.n, sp.poseN, sp.camYawTotal);
        api->Log("free_camera", "special: facing root=%d plAng=%d twist=%d camYaw0=%.0f front=%.0f",
                 sp.yaw16, (int16_t)cv64_rd16(ram, ADDR_PLAYER_ANGLE), cv64_addr_ok(pd, 0x40) ? (int16_t)cv64_rd16(ram, pd + 0x66) : 0, sp.camYaw0, front);
        static bool dumped;
        if (!dumped) {
            dumped = true;
            for (int i = 0; i < sp.n; ++i) {
                uint32_t m = sp.nodes[i].m; int dep = 0;
                for (uint32_t q = cv64_rd32(ram, m + 0x10); cv64_addr_ok(q, 0x60) && q != root && dep < 30; q = cv64_rd32(ram, q + 0x10)) ++dep;
                api->Log("free_camera", "  bone %2d d%d %08X type %04X ang %6d %6d %6d pos %.1f %.1f %.1f", i, dep, m, cv64_rd16(ram, m),
                         sp.nodes[i].ang[0], sp.nodes[i].ang[1], sp.nodes[i].ang[2],
                         cv64_rdf(ram, m + 0x40), cv64_rdf(ram, m + 0x44), cv64_rdf(ram, m + 0x48));
            }
        }
    }
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    float t = (float)((double)(now.QuadPart - sp.t0) / (double)st.freq.QuadPart);
    float tEnd = cfg.special_orbit_s + cfg.special_hold_s;
    if (t >= tEnd + cfg.special_out_s) { SpecialStop(ram); return false; }

    float size = s_char == 1 ? cfg.carrie_size : 1.0f;
    /* pose weights: the charge pose comes in while the camera comes round and is held
     * a moment, the burst pose snaps in, then everything goes back */
    float pin = cfg.special_orbit_s - cfg.special_pose_in_s;
    float pinS = cfg.special_pose_in_s > 0.01f ? cfg.special_pose_in_s : 0.01f;
    float wP = sp.hasPre ? SpSmooth((t - pin) / (pinS * 0.5f)) : 0.0f;
    float wA = sp.hasPre ? SpSmooth((t - pin - pinS * 0.5f) / (pinS * 0.5f)) : SpSmooth((t - pin) / pinS);
    float tB = cfg.special_orbit_s + cfg.special_charge_s;
    s_spT = t;
    bool trackOn = false;
    {   /* the special's soundtrack (sound_wav): build-up into the scream, started so that its
         * burst (sound_burst_at seconds into the file) lands on the burst */
        static LONGLONG playedFor; static bool lastOk;
        float at = tB - cfg.special_sound_burst; if (at < 0) at = 0;
        if (t >= at && playedFor != sp.t0 && cfg.special_sound[0]) {
            playedFor = sp.t0;
            typedef BOOL (WINAPI *PlaySoundFn)(LPCSTR, HMODULE, DWORD);
            static PlaySoundFn ps = (PlaySoundFn)GetProcAddress(LoadLibraryA("winmm.dll"), "PlaySoundA");
            lastOk = GetFileAttributesA(cfg.special_sound) != INVALID_FILE_ATTRIBUTES && ps;
            if (lastOk) { ps(cfg.special_sound, nullptr, 0x00020000 | 0x0001 | 0x0002); api->Log("free_camera", "special: soundtrack started at %.2f s", t); }
            else api->Log("free_camera", "special: no soundtrack file (%s)", cfg.special_sound);
        }
        trackOn = playedFor == sp.t0 && lastOk;
    }
    {   /* damage at the burst: common enemies die at once, a boss takes a heavy but balanced hit.
         * Health lives in the game's collision table (128 x 0x9C at 0x800D8248, health at +8);
         * sys.current_boss_actor_ID (0x80389E78) is non-zero during a boss fight. */
        static LONGLONG doneFor;
        if (cfg.special_damage && t >= tB && doneFor != sp.t0) {
            doneFor = sp.t0; s_hitN = 0; s_hitGo = 0;
            uint32_t pdm = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA); uint32_t pm = cv64_addr_ok(pdm, 0x10) ? cv64_rd32(ram, pdm + PD_MODEL) : 0;
            bool bossFight = cv64_rd16(ram, 0x80389E78u) != 0;
            int killed = 0, bossHits = 0;
            for (int i = 0; i < 128; ++i) {
                uint32_t a = 0x800D8248u + (uint32_t)i * 0x9C; uint16_t fl = cv64_rd16(ram, a);
                if ((fl & 0xB000) != 0x2000) continue;                 /* live "base" entries only */
                uint32_t m = cv64_rd32(ram, a + 0x58); if (m == pm || !cv64_addr_ok(m, 0x50)) continue;
                int16_t hp = (int16_t)cv64_rd16(ram, a + 8); if (hp <= 0) continue;
                float dx = cv64_rdf(ram, m + 0x40) - sp.px, dz = cv64_rdf(ram, m + 0x48) - sp.pz;
                if (dx * dx + dz * dz > cfg.special_radius * cfg.special_radius) continue;
                int dmg;
                if (bossFight && hp >= cfg.special_boss_hp) {   /* the boss: a heavy hit that never finishes it */
                    dmg = (int)(hp * cfg.special_boss_pct); if (dmg < cfg.special_boss_min) dmg = cfg.special_boss_min;
                    if (dmg > hp - 1) dmg = hp - 1; ++bossHits;
                    api->Log("free_camera", "special: boss hit, life %d -> %d", hp, hp - dmg);
                } else { dmg = hp + 2; ++killed; }   /* common enemies: one deadly hit */
                if (dmg > 0 && s_hitN < 32) { s_hit[s_hitN].a = a; s_hit[s_hitN].m = m; s_hit[s_hitN].dmg = dmg; s_hit[s_hitN].hp = hp; s_hit[s_hitN].tries = 0; ++s_hitN; }
            }
            api->Log("free_camera", "special: %d enemies to kill, %d boss hits%s", killed, bossHits, bossFight ? " (boss fight)" : "");
        }
    }
    {   /* his scream at the burst: a WAV played by Windows (scream_wav in mod.ini) */
        static LONGLONG playedFor;
        if (t >= tB && playedFor != sp.t0 && cfg.special_scream[0] && !trackOn) {
            playedFor = sp.t0;
            typedef BOOL (WINAPI *PlaySoundFn)(LPCSTR, HMODULE, DWORD);
            static PlaySoundFn ps = (PlaySoundFn)GetProcAddress(LoadLibraryA("winmm.dll"), "PlaySoundA");
            if (GetFileAttributesA(cfg.special_scream) != INVALID_FILE_ATTRIBUTES && ps) {
                ps(cfg.special_scream, nullptr, 0x00020000 /*SND_FILENAME*/ | 0x0001 /*SND_ASYNC*/ | 0x0002 /*SND_NODEFAULT*/);
                api->Log("free_camera", "special: scream played");
            } else api->Log("free_camera", "special: no scream file (%s)", cfg.special_scream);
        }
    }
    float wB = SpSmooth((t - tB) / (cfg.special_burst_s > 0.01f ? cfg.special_burst_s : 0.01f));
    float wOut = t > tEnd ? 1.0f - SpSmooth((t - tEnd) / (cfg.special_out_s > 0.01f ? cfg.special_out_s : 0.01f)) : 1.0f;
    float w = wA * wOut;   /* he levitates in the charge pose and stays up for the burst */
    /* the fire cross rises behind him with the burst, then the camera pulls back to show it */
    float crossW = cfg.special_cross ? SpSmooth((t - tB) / 0.6f) * wOut : 0.0f;
    float pull = cfg.special_cross ? SpSmooth((t - tB - cfg.special_cross_pull_delay) / (cfg.special_cross_pull_s > 0.01f ? cfg.special_cross_pull_s : 0.01f)) * wOut : 0.0f;
    float bpull = 0.0f;   /* Carrie: the camera backs off and slides along the beam */
    if (SpBeam()) {   /* Carrie: no cross and no pull back; the beam shoots out at the burst */
        float g = (t - tB) / (cfg.carrie_beam_grow > 0.01f ? cfg.carrie_beam_grow : 0.01f);
        crossW = (g <= 0 ? 0.0f : g >= 1 ? 1.0f : g) * wOut; pull = 0.0f;
        bpull = SpSmooth((t - tB - 0.05f) / (cfg.carrie_pull_s > 0.01f ? cfg.carrie_pull_s : 0.01f)) * wOut; }

    /* test: CV64_POSE_SEQ="pose|pose|..." switches pose every 0.7 s during the hold */
    bool seqOn = false;
    {   static char seq[8192]; static int seqInit;
        if (!seqInit) { seqInit = 1; if (!GetEnvironmentVariableA("CV64_POSE_SEQ", seq, sizeof(seq))) seq[0] = 0; }
        if (seq[0] && t >= cfg.special_orbit_s) {
            int idx = (int)((t - cfg.special_orbit_s) / 0.7f), k = 0; const char* c = seq;
            while (k < idx && (c = strchr(c, '|')) != nullptr) { ++c; ++k; }
            static int lastIdx = -1;
            if (c && idx != lastIdx) {
                char one[1024]; size_t L = strcspn(c, "|"); if (L > 1023) L = 1023; memcpy(one, c, L); one[L] = 0;
                SpParsePose(one); lastIdx = idx; api->Log("free_camera", "pose test %d: %s", idx, one);
            }
            wP = 1.0f; wA = 1.0f; wB = 1.0f; wOut = 1.0f; w = 1.0f; seqOn = true;
        }
    }
    /* bones: once he has stopped (0.3 s in), every bone is held at that standing pose, so the
     * game's fall animation (he is off the ground) does not bend him; the pose goes on top */
    /* triggered while walking he still slides a little until he is paused: the camera
     * follows where he really is until then, so the framing is always the same */
    if (!sp.baseTaken) { sp.px = cv64_rdf(ram, root + 0x40); sp.pz = cv64_rdf(ram, root + 0x48); }
    if (!sp.baseTaken && t >= 0.3f) {
        for (int i = 0; i < sp.n; ++i)
            for (int ax = 0; ax < 3; ++ax) { sp.nodes[i].ang[ax] = (int16_t)cv64_rd16(ram, sp.nodes[i].m + 0x4C + (uint32_t)ax * 2);
                                             sp.nodes[i].size[ax] = cv64_rd32(ram, sp.nodes[i].m + 0x58 + (uint32_t)ax * 4); }
        sp.baseTaken = true;
        if (sp.pobj) cv64_wr16(ram, sp.pobj + 2, (uint16_t)(cv64_rd16(ram, sp.pobj + 2) | 0x4000));
        api->Log("free_camera", "special: player object %08X paused", sp.pobj);
    }
    int cnt = 0;
    auto lerpA = [](int a, int b, float f) { return a + (int)lroundf((int16_t)(b - a) * f); };
    for (int k = 0; sp.baseTaken && k < sp.n; ++k) for (int ax = 0; ax < 3 && cnt < 64; ++ax) {
        int base = sp.nodes[k].ang[ax], v = base;
        for (int i = 0; i < sp.poseN; ++i) {
            if (sp.pose[i].node != k || sp.pose[i].axis != ax) continue;
            auto target = [&](int st) -> int {
                if (!sp.pose[i].has[st]) return base;
                int d = (int)lroundf(sp.pose[i].deg[st] * 65536.0f / 360.0f);
                return sp.pose[i].abs[st] ? base + (int16_t)(d - base) : base + d;   /* absolute: the short way */
            };
            int tP = target(0), tA = sp.pose[i].has[1] ? target(1) : tP;
            bool act = cfg.special_acting && !SpBeam() && !sp.hasPre && !seqOn;
            v = lerpA(base, tP, wP);
            v = lerpA(v, tA, act ? ReinIn(k, t) : wA);
            v = lerpA(v, target(2), act ? ReinOut(k, t - tB) : wB);
            v = lerpA(base, v, wOut);
        }
        if (cfg.special_acting && !SpBeam() && !seqOn) v += (int)lroundf(ReinDeg(k, ax, t, tB) * wOut * 65536.0f / 360.0f);
        if (SpBeam()) v = lerpA(base, CarrieBaseAng(k, ax, base), SpSmooth(t / 0.6f) * wOut) + (int)lroundf(CarrieDeg(k, ax, t) * wOut * 65536.0f / 360.0f);
        s_spAng[k][ax] = v;
        /* strain: a fast tremor and a heaving chest on top of the pose, as if pushing hard */
        if (cfg.special_strain > 0.0f && sp.baseTaken) {
            float sAmp = 0.0f;   /* degrees per bone/axis, before strength */
            if ((k == 3 || k == 6) && ax == 1) sAmp = 1.6f;
            if ((k == 4 || k == 7) && ax == 2) sAmp = 2.2f;
            if (k == 1 && ax == 2) sAmp = 1.2f;
            if (k == 2 && ax == 2) sAmp = 1.4f;
            if ((k == 11 || k == 14) && ax == 2) sAmp = 0.8f;
            if (sAmp > 0.0f) {
                float ph = (float)(k * 3 + ax);
                float shake = 0.6f * sinf(t * 6.2832f * 13.0f + ph) + 0.4f * sinf(t * 6.2832f * 21.7f + ph * 1.7f);
                float heave = (k == 1 || k == 2) ? 2.5f * sinf(t * 6.2832f * 1.6f) : 0.0f;
                float strong = cfg.special_acting && !SpBeam() ? (t < tB ? 0.3f + 1.5f * SpSmooth((t - tB + 1.4f) / 1.4f) : 0.9f + 1.6f * expf(-(t - tB) * 1.5f) + 1.1f * ReinSurge(t - tB)) : 1.0f + 1.5f * wB;          /* the burst pushes harder */
                float d = (sAmp * shake * strong + heave) * cfg.special_strain * wA * wOut;
                v += (int)lroundf(d * 65536.0f / 360.0f);
            }
        }
        cv64_wr32(ram, ADDR_POSE + 4 + (uint32_t)cnt * 8, sp.nodes[k].m + 0x4C + (uint32_t)ax * 2);
        cv64_wr32(ram, ADDR_POSE + 8 + (uint32_t)cnt * 8, (uint32_t)(uint16_t)(int16_t)v << 16);
        ++cnt;
    }
    /* bone sizes (axis 3..5 in the pose): only the upper half of the float is written by the
     * stub, which is enough precision for a stretch */
    for (int i = 0; sp.baseTaken && i < sp.poseN && cnt < 64; ++i) {
        int k = sp.pose[i].node, ax = sp.pose[i].axis - 3;
        if (ax < 0 || k >= sp.n) continue;
        uint32_t braw = sp.nodes[k].size[ax]; float b; memcpy(&b, &braw, 4);
        float ap = sp.pose[i].has[0] ? sp.pose[i].deg[0] : b, a0 = sp.pose[i].has[1] ? sp.pose[i].deg[1] : ap,
              a1 = sp.pose[i].has[2] ? sp.pose[i].deg[2] : b;
        float v = b + (ap - b) * wP; v = v + (a0 - v) * wA; v = v + (a1 - v) * wB; v = b + (v - b) * wOut;
        uint32_t raw; memcpy(&raw, &v, 4);
        cv64_wr32(ram, ADDR_POSE + 4 + (uint32_t)cnt * 8, sp.nodes[k].m + 0x58 + (uint32_t)ax * 4);
        cv64_wr32(ram, ADDR_POSE + 8 + (uint32_t)cnt * 8, raw & 0xFFFF0000u);
        ++cnt;
    }
    cv64_wr32(ram, ADDR_POSE, (uint32_t)cnt);
    if (cfg.special_hide_hud) HudHide(ram, true);
    if (cfg.special_flames > 0 && !cfg.special_light) {   /* the game's own flames; the light engine draws them now */
        float sz = s_char == 1 ? cfg.carrie_size : 1.0f;
        /* the aura goes out just before the scenery comes back */
        bool fireOn = wOut > 0.65f;
        {   /* the flames are drawn by the effects camera: keep it on the game camera (it normally
             * matches; if it was left behind the fire is drawn off screen) */
            static LONGLONG fixFor; static int fixes;
            uint32_t c0 = cv64_rd32(ram, 0x8009B438u), c1 = cv64_rd32(ram, 0x8009B43Cu);
            if (fixFor != sp.t0) { if (fixes) api->Log("free_camera", "special: effects camera re-synced %d frames", fixes); fixFor = sp.t0; fixes = 0; }
            if (c0 != c1 && cv64_addr_ok(c0, 0xA8) && cv64_addr_ok(c1, 0xA8)) {
                bool diff = false;
                for (uint32_t o = 0x40; o < 0xA8; o += 4) if (cv64_rd32(ram, c0 + o) != cv64_rd32(ram, c1 + o)) { diff = true; break; }
                if (diff) { for (uint32_t o = 0x40; o < 0xA8; o += 4) cv64_wr32(ram, c1 + o, cv64_rd32(ram, c0 + o));
                            if (fixes++ == 0) api->Log("free_camera", "special: effects camera was off, re-synced"); }
            }
        }
        if (fireOn) { SpFireAura(ram, true, t, sp.px, sp.py + cfg.special_lift * sz * w + cfg.special_cross_rise * sz * pull, sp.pz, sz, 0.35f + 0.65f * w, crossW, sp.py);
        {   /* F8 while the special runs: dump every flame (to catch a cross that is not drawn) */
            static bool f8Was; bool f8 = GameHasFocus() && (GetAsyncKeyState(VK_F8) & 0x8000);
            if (f8 && !f8Was) {
                uint32_t c0 = cv64_rd32(ram, 0x8009B438u), c1 = cv64_rd32(ram, 0x8009B43Cu);
                uint32_t p0 = cv64_addr_ok(c0, 0x40) ? cv64_rd32(ram, c0 + 0x34) : 0, p1 = cv64_addr_ok(c1, 0x40) ? cv64_rd32(ram, c1 + 0x34) : 0;
                api->Log("free_camera", "F8 DUMP t=%.2f flames=%d player %.0f,%.0f,%.0f gamecam %08X pos %.0f,%.0f,%.0f n/f %.0f/%.0f fxcam %08X pos %.0f,%.0f,%.0f n/f %.0f/%.0f",
                    t, s_fireN, sp.px, sp.py, sp.pz, c0, cv64_rdf(ram, c0 + 0x40), cv64_rdf(ram, c0 + 0x44), cv64_rdf(ram, c0 + 0x48),
                    cv64_addr_ok(p0, 0x10) ? cv64_rdf(ram, p0 + 8) : -1.0f, cv64_addr_ok(p0, 0x10) ? cv64_rdf(ram, p0 + 12) : -1.0f,
                    c1, cv64_rdf(ram, c1 + 0x40), cv64_rdf(ram, c1 + 0x44), cv64_rdf(ram, c1 + 0x48),
                    cv64_addr_ok(p1, 0x10) ? cv64_rdf(ram, p1 + 8) : -1.0f, cv64_addr_ok(p1, 0x10) ? cv64_rdf(ram, p1 + 12) : -1.0f);
                for (int i = 0; i < s_fireN; ++i) { uint32_t e = s_fire[i], vi = s_fireVi[i], m = cv64_rd32(ram, vi + 4), m2 = cv64_rd32(ram, e + 0x24);
                    char b[400]; int o = snprintf(b, sizeof(b), "F8 #%d e %08X id %04X fl %04X vif %08X cam %08X", i, e, cv64_rd16(ram, e), cv64_rd16(ram, e + 2), cv64_rd32(ram, vi), cv64_rd32(ram, vi + 8));
                    if (cv64_addr_ok(m, 0x60)) o += snprintf(b + o, sizeof(b) - o, " | m %08X t %04X fl %04X col %08X fog %08X dl %08X pos %.0f,%.0f,%.0f sc %.2f,%.2f,%.2f par %08X",
                        m, cv64_rd16(ram, m), cv64_rd16(ram, m + 2), cv64_rd32(ram, m + 0x14), cv64_rd32(ram, m + 0x1C), cv64_rd32(ram, m + 0x34),
                        cv64_rdf(ram, m + 0x40), cv64_rdf(ram, m + 0x44), cv64_rdf(ram, m + 0x48), cv64_rdf(ram, m + 0x58), cv64_rdf(ram, m + 0x5C), cv64_rdf(ram, m + 0x60), cv64_rd32(ram, m + 0x0C));
                    if (cv64_addr_ok(m2, 0x40) && m2 != m) o += snprintf(b + o, sizeof(b) - o, " | m2 %08X t %04X dl %08X", m2, cv64_rd16(ram, m2), cv64_rd32(ram, m2 + 0x34));
                    if (i < 6 || i % 8 == 0) api->Log("free_camera", "%s", b); }
            }
            f8Was = f8;
        }
        {   /* diagnosis: what the first aura flame and a cross flame look like 1.5 s after the burst */
            static LONGLONG doneFor; float tB2 = cfg.special_orbit_s + cfg.special_charge_s;
            if (t >= tB2 + 1.5f && doneFor != sp.t0 && s_fireN > 2) { doneFor = sp.t0;
                for (int q = 0; q < 2; ++q) { int i = q == 0 ? 0 : s_fireN / 2; uint32_t e = s_fire[i], vi = s_fireVi[i], m = cv64_rd32(ram, vi + 4);
                    uint32_t c = cv64_rd32(ram, vi + 8), cp = cv64_addr_ok(c, 0x40) ? cv64_rd32(ram, c + 0x34) : 0;
                    api->Log("free_camera", "special: diag %s id %04X of %04X vif %08X cam %08X n/f %.0f/%.0f m t=%04X dl %08X pos %.0f,%.0f,%.0f sc %.2f a=%02X",
                        q == 0 ? "aura" : "cross", cv64_rd16(ram, e), cv64_rd16(ram, e + 2), cv64_rd32(ram, vi), c,
                        cv64_addr_ok(cp, 0x10) ? cv64_rdf(ram, cp + 8) : -1.0f, cv64_addr_ok(cp, 0x10) ? cv64_rdf(ram, cp + 12) : -1.0f,
                        cv64_addr_ok(m, 4) ? cv64_rd16(ram, m) : 0, cv64_addr_ok(m, 0x38) ? cv64_rd32(ram, m + 0x34) : 0,
                        cv64_addr_ok(m, 0x4C) ? cv64_rdf(ram, m + 0x40) : 0, cv64_addr_ok(m, 0x4C) ? cv64_rdf(ram, m + 0x44) : 0, cv64_addr_ok(m, 0x4C) ? cv64_rdf(ram, m + 0x48) : 0,
                        cv64_addr_ok(m, 0x5C) ? cv64_rdf(ram, m + 0x58) : 0, cv64_addr_ok(m, 0x1C) ? cv64_rd8(ram, m + 0x17) : 0); }
                uint32_t c0 = cv64_rd32(ram, 0x8009B438u), p0 = cv64_addr_ok(c0, 0x40) ? cv64_rd32(ram, c0 + 0x34) : 0;
                {   uint32_t c1 = cv64_rd32(ram, 0x8009B43Cu); int diff = 0;
                    if (cv64_addr_ok(c0, 0xA8) && cv64_addr_ok(c1, 0xA8)) for (uint32_t o = 0x40; o < 0xA8; o += 4) if (cv64_rd32(ram, c0 + o) != cv64_rd32(ram, c1 + o)) ++diff;
                    api->Log("free_camera", "special: diag cams game pos %.0f,%.0f,%.0f dir %.2f,%.2f,%.2f t=%04X | fx pos %.0f,%.0f,%.0f dir %.2f,%.2f,%.2f t=%04X | %d words differ",
                        cv64_rdf(ram, c0 + 0x40), cv64_rdf(ram, c0 + 0x44), cv64_rdf(ram, c0 + 0x48), cv64_rdf(ram, c0 + 0x58), cv64_rdf(ram, c0 + 0x5C), cv64_rdf(ram, c0 + 0x60), cv64_rd16(ram, c0),
                        cv64_rdf(ram, c1 + 0x40), cv64_rdf(ram, c1 + 0x44), cv64_rdf(ram, c1 + 0x48), cv64_rdf(ram, c1 + 0x58), cv64_rdf(ram, c1 + 0x5C), cv64_rdf(ram, c1 + 0x60), cv64_rd16(ram, c1), diff); }
                api->Log("free_camera", "special: diag eye %.0f,%.0f,%.0f player %.0f,%.0f,%.0f gamecam %08X n/f %.0f/%.0f fov %.0f", cv64_rdf(ram, ADDR_HOOK_EYE), cv64_rdf(ram, ADDR_HOOK_EYE + 4), cv64_rdf(ram, ADDR_HOOK_EYE + 8),
                    sp.px, sp.py, sp.pz, c0, cv64_addr_ok(p0, 0x10) ? cv64_rdf(ram, p0 + 8) : -1.0f, cv64_addr_ok(p0, 0x10) ? cv64_rdf(ram, p0 + 12) : -1.0f, cv64_addr_ok(p0, 4) ? cv64_rdf(ram, p0) : -1.0f);
            }
        }
        }
        else if (s_fireN) {
            for (int i = 0; i < s_fireN; ++i) if (FxValid(ram, s_fire[i])) {
                uint32_t vi = cv64_rd32(ram, s_fire[i] + 0x6C), m = cv64_rd32(ram, vi + 4);
                if (cv64_addr_ok(m, 0x64)) { cv64_wr16(ram, m, (uint16_t)(cv64_rd16(ram, m) | 0x8000));
                    cv64_wrf(ram, m + 0x58, 0.0f); cv64_wrf(ram, m + 0x5C, 0.0f); cv64_wrf(ram, m + 0x60, 0.0f); }
                cv64_wrf(ram, vi + 0x34, 0.0f); cv64_wrf(ram, vi + 0x38, 0.0f); cv64_wrf(ram, vi + 0x3C, 0.0f);
            }
            SpFireAura(ram, false, 0, 0, 0, 0, 0, 0);
        }
    }
    if (cfg.special_dark && t >= (cfg.special_orbit_s > 0.01f ? cfg.special_orbit_s : 0.01f) * cfg.special_map_hide_at && wOut > 0.5f) {
        float sz = s_char == 1 ? cfg.carrie_size : 1.0f;
        float dNow = cfg.special_cam_dist * sz + (cfg.special_cross_cam_dist - cfg.special_cam_dist) * sz * pull + (cfg.carrie_cam_dist - cfg.special_cam_dist) * sz * bpull;
        float nh = cfg.special_clip_half * sz;
        if (SpBeam() && bpull > 0.0f) { float bh = (cfg.carrie_beam_start + cfg.carrie_beam_len) * sz * 0.6f + 10.0f; if (bh > nh) nh = bh; if (nh > dNow - 2.0f) nh = dNow - 2.0f; }
        if (SpBeam()) { dNow = s_carrieDist; nh = dNow * 0.5f; }
        s_clipFov = SpBeam() ? CarrieCamAt(t).fov : pull > 0.0f ? 52.0f + (cfg.special_cross_fov - 52.0f) * pull : bpull > 0.0f ? 52.0f + (cfg.carrie_fov - 52.0f) * bpull : 0.0f;   /* zoom out to show the cross / beam */
        MapHide(ram, true, root);
        SpClip(ram, true, dNow, nh, SpBeam() ? dNow * 0.55f : (cfg.special_cross ? cfg.special_cross_back + 8.0f : cfg.special_clip_half) * sz);
    } else { SpClip(ram, false, 0, 0); MapHide(ram, false, 0); }
    if (cfg.special_dark) SpDark(ram, SpSmooth(t / (cfg.special_orbit_s > 0.01f ? cfg.special_orbit_s : 0.01f)) * wOut, SpBeam() ? 0.0f : crossW > pull ? crossW : pull);
    if (cfg.special_freeze) {
        int before = s_frozenN; FreezeEnemies(ram);
        if (s_frozenN != before) api->Log("free_camera", "special: %d enemy objects frozen", s_frozenN);
    }
    float ry = cfg.special_acting && !SpBeam() ? ReinY(t, tB) * size * wOut : 0.0f;
    /* no fall speed builds up while he floats: a fast "landing" kills him */
    {   uint32_t pd = cv64_rd32(ram, 0x800D7AF8);
        if (cv64_addr_ok(pd, 0x80)) cv64_wrf(ram, pd + 0x78, 0.0f); }
    /* stand in place, facing where he faced, rising a little */
    cv64_wr32(ram, ADDR_HOOK_EYE + 0x90, root);
    cv64_wrf(ram, ADDR_HOOK_EYE + 0x94, sp.py + cfg.special_lift * size * w + cfg.special_cross_rise * size * pull + ry
             + 0.35f * cfg.special_strain * w * sinf(t * 6.2832f * 11.0f)
             - (SpBeam() ? CarrieDrop(t) * cv64_rdf(ram, root + 0x58) * wOut : 0.0f));   /* body trembles in the air */
    cv64_wr16(ram, ADDR_HOOK_EYE + 0x98, (uint16_t)sp.yaw16);
    cv64_wr32(ram, ADDR_HOOK_EYE + 0x9C, root);


    /* camera: around him, ending in front, a little below his head looking up */
    float o = SpSmooth(t / (cfg.special_orbit_s > 0.01f ? cfg.special_orbit_s : 0.01f));
    float yaw = sp.camYaw0 + sp.camYawTotal * o + cfg.carrie_cam_side * bpull;   /* Carrie: in front for the charge, to the side for the beam */
    float dist = sp.camDist0 + (cfg.special_cam_dist * size - sp.camDist0) * o;
    float hgt = sp.camH0 + (cfg.special_cam_height * size - sp.camH0) * o;
    dist += (cfg.special_cross_cam_dist - cfg.special_cam_dist) * size * pull;
    hgt  += (cfg.special_cross_look_height - cfg.special_cam_height - cfg.special_lift * w) * size * pull;   /* level with the cross */
    float tx = sp.px, ty = sp.py + cfg.special_look_height * size + cfg.special_lift * size * w
                    + (cfg.special_cross_look_height - cfg.special_look_height - cfg.special_lift * w) * size * pull, tz = sp.pz;
    dist += (cfg.carrie_cam_dist - cfg.special_cam_dist) * size * bpull;
    float ex = sp.px + dist * sinf(yaw * DEG), ey = sp.py + hgt + cfg.special_lift * size * w, ez = sp.pz + dist * cosf(yaw * DEG);
    if (bpull > 0.0f) { float sh = cfg.carrie_look_shift * size * bpull;   /* frame the beam, not just her */
        tx += s_beamFx * sh; tz += s_beamFz * sh; ex += s_beamFx * sh; ez += s_beamFz * sh; }
    if (SpBeam()) {
        CarrieCam c = CarrieCamAt(t); float frontY = atan2f(s_beamFx, s_beamFz) / DEG, k0 = SpSmooth(t / CCAMS[0].t);
        yaw = sp.camYaw0 + WrapDeg(frontY + CCAMS[0].yaw - sp.camYaw0) * k0; if (t > CCAMS[0].t) yaw = frontY + c.yaw;
        dist = sp.camDist0 + (c.dist - sp.camDist0) * k0; hgt = sp.camH0 + (c.h - sp.camH0) * k0;
        float lk = 9.0f + (c.look - 9.0f) * k0, sh = t < CCAMS[0].t ? 0.0f : c.shift;
        s_carrieDist = dist;
        /* a camera held by hand: it breathes, and the blasts jolt it */
        float q = 0.05f * SpSmooth((t - 8.2f) / 1.3f) * (t < C_FIRE_T ? 1.0f : 0.0f); if (t > C_FIRE_T) q += 0.85f * expf(-(t - C_FIRE_T) * 1.9f);
        q *= dist / 20.0f; float up = CarrieLift(t) * wOut * (cv64_rdf(ram, root + 0x58) / 0.1f);   /* she floats: look up at her, follow only partly */
        auto ns = [&](float a) { return 0.6f * sinf(t * 31.0f + a) + 0.4f * sinf(t * 47.0f + a * 2.3f); };
        float hx = 0.010f * dist * k0 * (sinf(t * 1.7f) + 0.5f * sinf(t * 2.9f + 1)), hy = 0.008f * dist * k0 * (sinf(t * 1.3f + 2) + 0.5f * sinf(t * 3.1f));
        tx = sp.px + s_beamFx * sh + hx; tz = sp.pz + s_beamFz * sh; ty = sp.py + lk + up + hy + q * ns(0.4f);
        ex = sp.px + s_beamFx * sh + dist * sinf(yaw * DEG) + 0.4f * q * ns(1.9f); ey = sp.py + hgt + up * 0.45f + 0.4f * q * ns(3.1f); if (ey < sp.py + 1.5f) ey = sp.py + 1.5f; ez = tz + dist * cosf(yaw * DEG) + 0.4f * q * ns(5.0f);
        /* where her hand and heart are: the skeleton followed with the angles written this frame */
        CarrieFx fx = {}; fx.t = t; fx.out = wOut; fx.sc = cv64_rdf(ram, root + 0x58); fx.fov = c.fov;
        float rootY = cv64_rdf(ram, root + 0x44);
        auto where = [&](int node, float lx, float ly, float lz, float* o) {
            float v[3] = { lx, ly, lz }; uint32_t m = sp.nodes[node].m;
            for (int guard = 0; guard < 12 && cv64_addr_ok(m, 0x60) && m != root; ++guard) {
                int i = 0; while (i < sp.n && sp.nodes[i].m != m) ++i; if (i == sp.n) break;
                float a[3]; for (int x = 0; x < 3; ++x) a[x] = (sp.baseTaken ? s_spAng[i][x] : sp.nodes[i].ang[x]) * 6.2831853f / 65536.0f;
                float y1 = v[1] * cosf(a[0]) - v[2] * sinf(a[0]), z1 = v[1] * sinf(a[0]) + v[2] * cosf(a[0]), x1 = v[0];
                float x2 = x1 * cosf(a[1]) + z1 * sinf(a[1]), z2 = -x1 * sinf(a[1]) + z1 * cosf(a[1]);
                v[0] = x2 * cosf(a[2]) - y1 * sinf(a[2]) + cv64_rdf(ram, m + 0x40); v[1] = x2 * sinf(a[2]) + y1 * cosf(a[2]) + cv64_rdf(ram, m + 0x44); v[2] = z2 + cv64_rdf(ram, m + 0x48);
                m = cv64_rd32(ram, m + 0x10); }
            o[0] = sp.px + fx.sc * (s_beamFx * v[0] - s_beamFz * v[2]); o[1] = rootY + fx.sc * v[1]; o[2] = sp.pz + fx.sc * (s_beamFz * v[0] + s_beamFx * v[2]); };
        where(10, 4.5f, 0, 0, fx.hand); where(1, 19, 0, 0, fx.heart);
        fx.heart[0] += s_beamFx * 13 * fx.sc; fx.heart[2] += s_beamFz * 13 * fx.sc; fx.heart[0] += s_beamFz * 3 * fx.sc; fx.heart[2] -= s_beamFx * 3 * fx.sc;
        fx.dir[0] = s_beamFx; fx.dir[2] = s_beamFz; fx.feet[0] = sp.px; fx.feet[1] = sp.py + 0.1f; fx.feet[2] = sp.pz;
        fx.on = sp.baseTaken; s_cfx = fx;
        static LONGLONG lg; if (t > 7.0f && lg != sp.t0) { lg = sp.t0; api->Log("free_camera", "carrie light: scale %.3f heart %.1f,%.1f,%.1f hand %.1f,%.1f,%.1f feet y %.1f root y %.1f", fx.sc, fx.heart[0], fx.heart[1], fx.heart[2], fx.hand[0], fx.hand[1], fx.hand[2], sp.py, rootY); }
    }
    else if (cfg.special_light) {   /* Reinhardt: fire and cross drawn by the light engine */
        CarrieFx fx = {}; fx.rein = true; fx.t = t; fx.out = wOut; fx.sc = size; fx.tb = tB; fx.cross = crossW; fx.back = cfg.special_cross_back; fx.lift = cfg.special_lift * size * w + cfg.special_cross_rise * size * pull + ry;
        fx.feet[0] = sp.px; fx.feet[1] = sp.py; fx.feet[2] = sp.pz; fx.on = true; s_cfx = fx;
        float q = t > tB ? 0.9f * expf(-(t - tB) * 2.2f) : 0.10f * SpSmooth((t - tB + 1.2f) / 1.2f); q *= dist / 30.0f;   /* the ground trembles, then the blast */
        auto ns = [&](float a) { return 0.6f * sinf(t * 31.0f + a) + 0.4f * sinf(t * 47.0f + a * 2.3f); };
        ty += q * ns(0.4f); tx += 0.6f * q * ns(2.2f); ey += 0.4f * q * ns(3.1f); ex += 0.4f * q * ns(1.9f); }
    { static float lastLog = -1; if (t - lastLog >= 0.5f || t < lastLog) { lastLog = t;
        api->Log("free_camera", "special t=%.2f w=%.2f eye (%.0f,%.0f,%.0f) at (%.0f,%.0f,%.0f) player (%.0f,%.0f,%.0f) yaw %.0f dist %.0f", t, w,
                 ex, ey, ez, tx, ty, tz, cv64_rdf(ram, root + 0x40), cv64_rdf(ram, root + 0x44), cv64_rdf(ram, root + 0x48), yaw, dist); } }
    float* pos = (float*)(ExePtr(RVA_CAMPATCH_STATE) + ST_POSITION);
    pos[0] = ex; pos[1] = ey; pos[2] = ez;
    cv64_wrf(ram, ADDR_HOOK_EYE + 0, ex); cv64_wrf(ram, ADDR_HOOK_EYE + 4, ey); cv64_wrf(ram, ADDR_HOOK_EYE + 8, ez);
    cv64_wrf(ram, ADDR_HOOK_AT + 0, tx); cv64_wrf(ram, ADDR_HOOK_AT + 4, ty); cv64_wrf(ram, ADDR_HOOK_AT + 8, tz);
    cv64_wr32(ram, ADDR_HOOK_FLAG, 1);
    {   /* some areas (fixed-camera zones) move the camera without the hook: put our eye straight
         * into the game and effects cameras too, or the cross ends up behind the near plane */
        static LONGLONG forT0; static int forced, fought; static float lastE[3];
        if (forT0 != sp.t0) { if (forced) api->Log("free_camera", "special: camera forced on %d frames (fixed-camera zone), game moved it back on %d", forced, fought); forT0 = sp.t0; forced = 0; fought = 0; }
        if (forced) { uint32_t c = cv64_rd32(ram, 0x8009B438u);
            if (cv64_addr_ok(c, 0x50)) { float ax = cv64_rdf(ram, c + 0x40) - lastE[0], ay = cv64_rdf(ram, c + 0x44) - lastE[1], az = cv64_rdf(ram, c + 0x48) - lastE[2];
                if (ax * ax + ay * ay + az * az > 4.0f) { if (fought++ < 3) api->Log("free_camera", "special t=%.2f: game put the camera back to %.0f,%.0f,%.0f", t, cv64_rdf(ram, c + 0x40), cv64_rdf(ram, c + 0x44), cv64_rdf(ram, c + 0x48)); } } }
        lastE[0] = ex; lastE[1] = ey; lastE[2] = ez;
        uint32_t cams[2] = { cv64_rd32(ram, 0x8009B438u), cv64_rd32(ram, 0x8009B43Cu) };
        for (int k = 0; k < 2; ++k) { uint32_t c = cams[k]; if (!cv64_addr_ok(c, 0xA8)) continue;
            float dx = cv64_rdf(ram, c + 0x40) - ex, dy = cv64_rdf(ram, c + 0x44) - ey, dz = cv64_rdf(ram, c + 0x48) - ez;
            if (dx * dx + dy * dy + dz * dz > 900.0f) { if (k == 0 && forced++ == 0) { api->Log("free_camera", "special: game camera at %.0f,%.0f,%.0f, not on the special eye: forcing it", cv64_rdf(ram, c + 0x40), cv64_rdf(ram, c + 0x44), cv64_rdf(ram, c + 0x48));
                /* and pause the camera manager, which keeps pulling it back to the fixed spot */
                uint16_t f = cv64_rd16(ram, ADDR_CAMERA_MGR + 2);
                if (!(f & 0x4000)) { cv64_wr16(ram, ADDR_CAMERA_MGR + 2, (uint16_t)(f | 0x4000)); s_camMgrPaused = true; api->Log("free_camera", "special: camera manager paused"); } } }
            if (forced) { cv64_wrf(ram, c + 0x40, ex); cv64_wrf(ram, c + 0x44, ey); cv64_wrf(ram, c + 0x48, ez);
                          cv64_wrf(ram, c + 0x58, tx); cv64_wrf(ram, c + 0x5C, ty); cv64_wrf(ram, c + 0x60, tz); } }
    }
    st.reticle = false;
    *keys = 0;   /* no movement, no buttons */
    return true;
}

static void SprintUpdate(uint8_t* ram, uint32_t pdD, int rawSX, int rawSY, float dt, bool aimHeld) {
    uint32_t par = cv64_rd32(ram, pdD + 0x44); bool parOk = cv64_addr_ok(par, 0x28);
    /* fast run: while the key is held the game's own running speed is raised, a little at a time */
    {
        static int force = -1; if (force < 0) { char e[4]; force = GetEnvironmentVariableA("CV64_SPRINTTEST", e, sizeof e) ? 1 : 0; }
        static bool padRun, l3Was; PadNow pn; bool pad = PadState(&pn), l3 = pad && (pn.btn & 0x40) && !(pn.btn & 0x80); if (l3 && !l3Was) padRun = !padRun; l3Was = l3; if (!pad || rawSX * rawSX + rawSY * rawSY < 40 * 40) padRun = false;   /* controller: one click of the left stick runs until it is let go */
        bool key = force || padRun || (cfg.run_key && GameHasFocus() && (GetAsyncKeyState(cfg.run_key) & 0x8000));
        bool slow = (PadActs() & PADA_WALK) || (cfg.walk_key && GameHasFocus() && (GetAsyncKeyState(cfg.walk_key) & 0x8000));
        bool want = key && !slow && !DoorOpening(ram) && cfg.run_speed > 1.0f && !aimHeld && !st.dodgeStart && (force || rawSX * rawSX + rawSY * rawSY > 60 * 60);
        st.sprint += ((want ? 1.0f : 0.0f) - st.sprint) * (1.0f - expf((want ? -6.0f : -10.0f) * dt)); if (!want && st.sprint < 0.02f) st.sprint = 0;
        if (st.dodgeStart || aimHeld) st.sprint = 0;
        s_running = want && st.sprint > 0.5f;
        if (st.sprint > 0 && parOk) {
            if (st.dashBoosted && st.dashPar != par) { cv64_wrf(ram, st.dashPar + 0x20, st.dashJog); cv64_wrf(ram, st.dashPar + 0x24, st.dashRun); st.dashBoosted = false; }
            if (!st.dashBoosted) { st.dashJog = cv64_rdf(ram, par + 0x20); st.dashRun = cv64_rdf(ram, par + 0x24); st.dashPar = par; st.dashBoosted = true;
                static int logs; if (logs++ < 5) api->Log("free_camera", "fast run: speeds %.2f / %.2f x %.2f", st.dashJog, st.dashRun, cfg.run_speed); }
            float k = 1.0f + (cfg.run_speed - 1.0f) * st.sprint; cv64_wrf(ram, par + 0x20, st.dashJog * k); cv64_wrf(ram, par + 0x24, st.dashRun * k);
        }
    }
    if (!st.dodgeStart && st.dashBoosted && st.sprint <= 0) {
        cv64_wrf(ram, st.dashPar + 0x20, st.dashJog);
        cv64_wrf(ram, st.dashPar + 0x24, st.dashRun);
        st.dashBoosted = false;
    }
}
/* what the buttons need whatever camera is showing: no C presses from the right stick or mouse, subweapon keys */
static uint32_t PlainButtons(uint8_t* ram, uint32_t v) {
    const uint8_t* ctrl = ExePtr(RVA_CONTROLLERS);
    if (cfg.strip_c_from_stick) {
        int irx = *(const int16_t*)(ctrl + CT_RIGHT_X), iry = *(const int16_t*)(ctrl + CT_RIGHT_Y);
        if (iry > 32  && !CButtonPhysicallyHeld(0)) v &= ~CV64_BTN_U_C;
        if (iry < -32 && !CButtonPhysicallyHeld(1)) v &= ~CV64_BTN_D_C;
        if (irx < -32 && !CButtonPhysicallyHeld(2)) v &= ~CV64_BTN_L_C;
        if (irx > 32  && !CButtonPhysicallyHeld(3)) v &= ~CV64_BTN_R_C;
    }
    { static DWORD was; DWORD a = PadActs(), dn = a & ~was; was = a; if (dn & PADA_NEXT) InterlockedExchange(&s_selectSub, -1); else if (dn & PADA_PREV) InterlockedExchange(&s_selectSub, -2);
      if (st.lockObj && (dn & (PADA_TPREV | PADA_TNEXT))) InterlockedExchange(&s_lockCycle, dn & PADA_TNEXT ? 1 : -1); }   /* d-pad sides: another enemy while locked */
    LONG pick = InterlockedExchange(&s_selectSub, 0);
    /* As in the original nobody starts with a subweapon: only those already picked up can be chosen. Which ones is kept in an
     * unused byte of the game's own save data (last of the item counts), so it goes with each save file. Bit 0x20 = the list is
     * true: older versions also wrote down the ones merely chosen while all could be, so without it the list starts again. */
    static int jewels = -1; static ULONGLONG emptyAt;
    if (cv64_addr_ok(cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), 8)) {
        int c = (int16_t)cv64_rd16(ram, 0x80389C42), raw = cv64_rd8(ram, 0x80389C87) & 0x3E, had = raw & 0x20 ? raw & 0x1E : 0, own = (int16_t)cv64_rd16(ram, 0x80389C90) == 22 ? 0 : had;   /* map 22: the opening of a new game */
        static int chosen; if (c != chosen) chosen = 0; if (c >= 1 && c <= 4 && !chosen) own |= 1 << c;   /* chosen: put there by the free choice below, not found */
        /* the last red jewel is gone: the weapon in use goes with it, and the next one found takes its place. A moment later, as
         * the throw that spent it still reads which weapon it is. */
        int j = (int8_t)cv64_rd8(ram, 0x80389C49); ULONGLONG now = GetTickCount64(); if (jewels > 0 && j == 0) emptyAt = now; else if (j > 0) emptyAt = 0; jewels = j;
        if (emptyAt && now - emptyAt > 1200) { emptyAt = 0; if (cfg.sub_all == 0 && cfg.sub_lose && c >= 1 && c <= 4) {
            own &= ~(1 << c); static const int NEXT[5] = { 1, 4, 1, 2, 3 }; int k = c, to = 0; for (int i = 0; i < 3 && !to; ++i) { k = NEXT[k]; if (own >> k & 1) to = k; }
            api->Log("free_camera", "subweapon %d lost: no red jewels left, now %d", c, to); InterlockedExchange(&s_subLost, c); c = to; cv64_wr16(ram, 0x80389C42, (uint16_t)c); } }
        if ((own | 0x20) != raw) { cv64_wr8(ram, 0x80389C87, (uint8_t)(own | 0x20)); api->Log("free_camera", "subweapons found: %s%s%s%s", own & 2 ? "knife " : "", own & 16 ? "axe " : "", own & 8 ? "cross " : "", own & 4 ? "holy water" : ""); }
        if (cfg.sub_all == 1) own = 0x1E; else if (cfg.sub_all == 2) own = c >= 1 && c <= 4 ? 1 << c : 0;
        if (pick < 0) { static const int WAY[2][5] = { { 1, 4, 1, 2, 3 }, { 2, 2, 3, 4, 1 } }; const int* NEXT = WAY[pick == -2]; int k = c >= 0 && c <= 4 ? c : 0; pick = 0; for (int i = 0; i < 4 && !pick; ++i) { k = NEXT[k]; if ((own >> k & 1) && k != c) pick = k; } if (cv64_rd16(ram, 0x80389EEE)) pick = 0; }   /* knife, axe, cross, holy water; not in the pause menu */
        else if (pick && !(own >> pick & 1)) pick = 0;
        if (pick && !((cv64_rd8(ram, 0x80389C87) >> pick) & 1)) chosen = pick;
    } else { pick = 0; jewels = -1; emptyAt = 0; }
    if (pick && cv64_addr_ok(cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), 8)) {
        cv64_wr16(ram, 0x80389C42, (uint16_t)pick); static const char* NAMES[5] = { "", "knife", "holy water", "cross", "axe" };
        api->Log("free_camera", "subweapon selected: %s", NAMES[pick]);
    }
    return v;
}
#include "lockon.h"
#include "orb.h"
/* logos, title, save menu, options: after quitting, the game keeps the pointer to the last player's data (at a cold start it is 0).
 * With it our camera stayed on during the logos and the opening. */
static void LeftGame(uint8_t* ram) {
    int gs = (int32_t)cv64_rd32(ram, 0x80342084u); if (gs != 1 && (gs < 5 || gs > 8) && gs < 10) return; if (gs > 11) return;
    static bool had; bool data = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA) != 0; if (data) { cv64_wr32(ram, ADDR_PTR_PLAYER_DATA, 0); had = true; }
    cv64_wr32(ram, ADDR_HOOK_FLAG, 0); if (!had) return; had = false;
    /* what we had pinned or saved belongs to objects that no longer exist: forget it, do not write it back */
    if (sp.on) { sp.on = false; s_spT = -1.0f; s_cfx.on = false; } sp.darkSaved = false; sp.baseTaken = false; s_camMgrPaused = false; s_fadeN = 0; s_fadeRoot = 0; s_fadeAlpha = 255; s_fadeCalled = false; s_dlpN = 0; s_dlpRoot = 0;
    cv64_wr32(ram, ADDR_POSE, 0); cv64_wr32(ram, ADDR_HOOK_EYE + 0x90, 0); cv64_wr32(ram, ADDR_HOOK_EYE + 0x9C, 0); cv64_wr32(ram, ADDR_TGT_LOCK, 0); cv64_wr32(ram, ADDR_WHIP, 0);
    st.active = false; st.lockObj = 0; st.reticle = false; st.textHidden = 0; s_lockPosValid = false; s_meterShow = 0; api->Log("free_camera", "back at the menus (state %d): camera handed back", gs);
}

/* opening, title, save menu, options: a fade-out that finished and that nobody undoes would leave the screen black for good.
 * The game itself changes screens at once (under 0.7 s); after 3 s bring the picture back. */
static void FadeWatch(uint8_t* ram) {
    static ULONGLONG at; static int lastGs; int gs = (int32_t)cv64_rd32(ram, 0x80342084u); ULONGLONG n = GetTickCount64();
    uint16_t f = cv64_rd16(ram, 0x80387AD6u), t = cv64_rd16(ram, 0x80387ADCu), m = cv64_rd16(ram, 0x80387ADEu);
    if (gs < 5 || gs > 8 || gs != lastGs || !(f & 0x8000) || t < m) { lastGs = gs; at = n; return; }
    if (n - at < 3000) return; at = n; if (m < 2) { m = 15; cv64_wr16(ram, 0x80387ADEu, m); }
    cv64_wr16(ram, 0x80387ADCu, (uint16_t)(m - 1)); cv64_wr16(ram, 0x80387AD6u, 0x4000);
    api->Log("free_camera", "dark screen: fade stuck in state %d, picture brought back", gs);
}
/* the title and the save menu are never black for long: if one is, write down why (twice per visit at most) */
static void DarkWatch(int w, int h, void*) {
    static ULONGLONG at, next, dark; static int lastGs, told; uint8_t* r = api->GetRDRAM(); if (!r) return; int gs = (int32_t)cv64_rd32(r, 0x80342084u); ULONGLONG n = GetTickCount64();
    if (gs != lastGs) { lastGs = gs; at = n; dark = 0; told = 0; } if (gs < 6 || gs > 8 || n - at < 2500 || n < next || told > 1 || w < 16 || h < 16) return; next = n + 1000;
    typedef void (__stdcall *RP)(int, int, int, int, unsigned, unsigned, void*); static RP rp = (RP)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glReadPixels"); if (!rp) return;
    static unsigned char px[4 * 8192]; int ww = w > 8192 ? 8192 : w, top = 0; for (int i = 1; i < 6; ++i) { rp(0, h * i / 6, ww, 1, 0x1908, 0x1401, px); for (int k = 0; k < ww * 4; k += 4) for (int c = 0; c < 3; ++c) if (px[k + c] > top) top = px[k + c]; }
    if (top > 12) { dark = 0; return; } if (!dark) { dark = n; return; } if (n - dark < 2000) return; dark = 0; ++told;
    api->Log("free_camera", "dark screen: state %d fade %04X alpha %d time %d/%d bg %08X scene %d flags %X menu %d player %08X hook %u", gs, cv64_rd16(r, 0x80387AD6u), cv64_rd8(r, 0x80387ADBu), cv64_rd16(r, 0x80387ADCu), cv64_rd16(r, 0x80387ADEu),
             cv64_rd32(r, 0x80387AC8u), cv64_rd16(r, 0x80389EFAu), cv64_rd32(r, 0x80389F00u), (int)(int16_t)cv64_rd16(r, 0x80389EEEu), cv64_rd32(r, ADDR_PTR_PLAYER_DATA), cv64_rd32(r, ADDR_HOOK_FLAG));
    char b[900]; int c = 0; for (uint32_t o = 0x80342060u, i = 0; i < 384 && c < 800; ++i, o += 0x74) if (uint32_t id = cv64_rd32(r, o)) c += snprintf(b + c, sizeof b - c, " %08X", id); b[c] = 0; api->Log("free_camera", "dark screen: objects%s", b);
}

static void OnInput(int control, uint32_t* keys, void*) {
    if (control != 0) return;
    TutInput(*keys);

    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    float dt = st.last.QuadPart ? (float)(now.QuadPart - st.last.QuadPart) / (float)st.freq.QuadPart : 1.0f / 30.0f;
    st.last = now;
    if (dt > 0.1f) dt = 0.1f;

    /* Keep the exe's own camera patch off: we provide the eye position, and the
     * exe's D-pad / mouse yaw-offset trick would fight with us. */
    *ExePtr(RVA_CAMPATCH_CONFIG) = 0;
    InterlockedExchange((volatile LONG*)ExePtr(RVA_CAM_YAW_OFFSET), 0);

    EnsureWindowHook();
    uint8_t* ram = api->GetRDRAM();
    if (!ram) { st.active = false; return; }
    LeftGame(ram); FadeWatch(ram);
    UpdateCharacter(ram);
    {   /* the special ends as he touches down: play the landing animation(s) (kneel like picking an
         * item up, then stand), driven by time here (the game holds its clock in that state) */
        struct Seg { uint32_t T, R; int nk, total; uint8_t len[64]; };
        static Seg seg[4]; static int nseg, cur; static ULONGLONG t0;
        auto B = [&](uint32_t a) -> uint8_t& { return ram[(a & 0x7FFFFF) ^ 3]; };
        uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        {   /* test: CV64_HITDUMP=1 logs a collision entry the frame it is hit (to learn how a hit looks) */
            static int he = -1, cnt; char e[8]; if (he < 0) he = GetEnvironmentVariableA("CV64_HITDUMP", e, sizeof(e)) ? 1 : 0;
            static uint32_t prevFlags[128];
            static ULONGLONG idleAt; if (he && !idleAt) idleAt = GetTickCount64() + 30000;
            if (he && idleAt > 1 && GetTickCount64() >= idleAt) { idleAt = 1; char b[700]; int o = 0;
                for (int w = 0; w < 0x9C / 4; ++w) o += snprintf(b + o, sizeof(b) - o, "%s%08X", w % 8 ? " " : " |", cv64_rd32(ram, 0x800D84B8u + w * 4));
                api->Log("free_camera", "IDLE-WHIP%s", b); }
            if (he && cnt < 12) for (int i = 1; i < 128; ++i) { uint32_t a = 0x800D8248u + (uint32_t)i * 0x9C; uint16_t fl = cv64_rd16(ram, a);
                if ((fl & 0xB000) != 0x2000) { prevFlags[i] = 0; continue; }
                uint32_t hf = cv64_rd32(ram, a + 0x4C) | (cv64_rd32(ram, a + 0x48) & 0xFFFF);
                if (hf && hf != prevFlags[i] && cnt < 12) { ++cnt; char b[700]; int o = 0;
                    for (int w = 0; w < 0x9C / 4; ++w) o += snprintf(b + o, sizeof(b) - o, "%s%08X", w % 8 ? " " : " |", cv64_rd32(ram, a + w * 4));
                    api->Log("free_camera", "HIT %d hp %d%s", i, (int16_t)cv64_rd16(ram, a + 8), b);
                    uint32_t at = cv64_rd32(ram, a + 0x1C); if (cv64_addr_ok(at, 0x9C)) { o = 0;
                        for (int w = 0; w < 0x9C / 4; ++w) o += snprintf(b + o, sizeof(b) - o, "%s%08X", w % 8 ? " " : " |", cv64_rd32(ram, at + w * 4));
                        api->Log("free_camera", "HIT-ATTACKER %08X%s", at, b); } }
                prevFlags[i] = hf; } }
        {   /* test: CV64_HITTEST=ms hits nearby enemies that long into gameplay, no special */
            static int ht = -2; static ULONGLONG t0h; if (ht == -2) { char e[16]; ht = GetEnvironmentVariableA("CV64_HITTEST", e, sizeof(e)) ? atoi(e) : -1; }
            uint32_t pdm = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
            if (ht > 0 && cv64_addr_ok(pdm, 0x10)) { if (!t0h) t0h = GetTickCount64();
                if (GetTickCount64() - t0h >= (ULONGLONG)ht) { ht = 0; uint32_t pm = cv64_rd32(ram, pdm + PD_MODEL); s_hitN = 0;
                    for (int i = 0; i < 128; ++i) { uint32_t a = 0x800D8248u + (uint32_t)i * 0x9C; uint16_t fl = cv64_rd16(ram, a);
                        if ((fl & 0xB000) != 0x2000) continue; uint32_t m = cv64_rd32(ram, a + 0x58); if (m == pm || !cv64_addr_ok(m, 0x50)) continue;
                        int16_t hp = (int16_t)cv64_rd16(ram, a + 8); if (hp <= 0) continue;
                        float dx = cv64_rdf(ram, m + 0x40) - cv64_rdf(ram, pm + 0x40), dz = cv64_rdf(ram, m + 0x48) - cv64_rdf(ram, pm + 0x48);
                        if (dx * dx + dz * dz > 300 * 300) continue;
                        s_hit[s_hitN].a = a; s_hit[s_hitN].m = m; s_hit[s_hitN].dmg = hp + 2; s_hit[s_hitN].hp = hp; s_hit[s_hitN].tries = 0; ++s_hitN; }
                    api->Log("free_camera", "HITTEST %d targets", s_hitN); if (s_hitN) s_hitGo = 1; } } }
        {   /* test: CV64_WHIPBOOST=1 gives every whip swing a huge reach and damage */
            static int wb = -1; if (wb < 0) { char e[8]; wb = GetEnvironmentVariableA("CV64_WHIPBOOST", e, sizeof(e)) ? 1 : 0; }
            static int logged;
            if (wb && cv64_rd16(ram, 0x800D84B8u) != 0) {
                cv64_wr16(ram, 0x800D84B8u + 6, 99); cv64_wrf(ram, 0x800D84B8u + 0x24, 1200.0f);
                if (logged < 3) { ++logged; api->Log("free_camera", "WHIPBOOST on (flags %04X)", cv64_rd16(ram, 0x800D84B8u)); } } }
        {   /* test: CV64_SLOTTEST=ms fills the whip's free collision slot like a swing (huge reach,
             * big damage) for a few frames, and lets the game's own collision code do the hits */
            static int st = -2; static ULONGLONG t0s; static int frames; if (st == -2) { char e[16]; st = GetEnvironmentVariableA("CV64_SLOTTEST", e, sizeof(e)) ? atoi(e) : -1; }
            uint32_t pdm = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
            if (st > 0 && cv64_addr_ok(pdm, 0x10)) { if (!t0s) t0s = GetTickCount64();
                if (GetTickCount64() - t0s >= (ULONGLONG)st) { st = 0; frames = 12; api->Log("free_camera", "SLOTTEST start, slot flags %04X", cv64_rd16(ram, 0x800D84B8u)); } }
            if (frames > 0) { --frames;
                static const uint32_t whip[39] = {
                    0x15020002, 0x00000063, 0, 0, 0, 0, 0, 0xC1C80000, 0, 0x44960000, 0, 0x80351020, 0x800D8248, 0, 0x800D8248, 0,
                    0x446A5EBA, 0x41888A82, 0x43C7FE38, 0x446FE8D5, 0x41647C62, 0x43BA175F, 0xC1B14365, 0x40326289,
                    0x41DE6D8D, 0x40700001, 0, 0, 0x4470A72B, 0x4187E58C, 0x43B685A9, 0x3FFA0400,
                    0x3F8CA898, 0xC0406C80, 0x3FC643F2, 0x3F02AB28, 0, 0, 0 };
                if (frames == 11 && cv64_rd16(ram, 0x800D84B8u) != 0) frames = 0;   /* in use: leave it */
                else if (frames > 0) for (int w = 0; w < 39; ++w) cv64_wr32(ram, 0x800D84B8u + w * 4, whip[w]);
                else { for (int w = 0; w < 39; ++w) cv64_wr32(ram, 0x800D84B8u + w * 4, 0); api->Log("free_camera", "SLOTTEST end"); } } }
        {   /* test: CV64_WHIPACT=ms turns the whip's collision on for a few frames, held (0x20,
             * no update from the whip model) on one enemy per frame: the game's own collision code
             * then registers a real hit. The collision routine (0x80041D34) wants flags 0x100
             * (inflict damage) and 0x60 (position kind) and reads the position at +0x4C. */
            static int wa = -2; static ULONGLONG t0w; static int frames, tgt; static uint32_t save[39];
            if (wa == -2) { char e[16]; wa = GetEnvironmentVariableA("CV64_WHIPACT", e, sizeof(e)) ? atoi(e) : -1; }
            const uint32_t W = 0x800D84B8u; uint32_t pdm = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
            if (wa > 0 && cv64_addr_ok(pdm, 0x10)) { if (!t0w) t0w = GetTickCount64();
                if (GetTickCount64() - t0w >= (ULONGLONG)wa) { wa = 0; frames = 24; tgt = 0; for (int w = 0; w < 39; ++w) save[w] = cv64_rd32(ram, W + w * 4);
                    uint32_t root = cv64_rd32(ram, pdm + PD_MODEL); s_wPobj = 0;
                    for (uint32_t a = 0x80000400u; a < 0x807FFF00u && !s_wPobj; a += 4)
                        if (cv64_rd32(ram, a + 0x20) == root && cv64_rd32(ram, a + 0x24) == pdm && cv64_rd16(ram, a - 4) != 0) s_wPobj = a - 4;
                    s_wFrozen0 = s_frozenN; if (s_wPobj && !GetEnvironmentVariableA("CV64_NOPAUSE", nullptr, 0)) { int before = s_frozenN; FreezeObj(ram, s_wPobj, 0); s_wFrozen0 = before;
                        api->Log("free_camera", "WHIPACT player tree paused: %d objects", s_frozenN - before); }
                    api->Log("free_camera", "WHIPACT start flags %04X", cv64_rd16(ram, W)); } }
            static int mode = -1; if (mode < 0) { char e[8]; mode = GetEnvironmentVariableA("CV64_WHIPMODE", e, sizeof(e)) ? atoi(e) : 0; }
            if (frames > 0) { --frames;
                api->Log("free_camera", "WHIPACT frame %d whip flags %04X base0 flags %04X list %08X", frames, cv64_rd16(ram, W), cv64_rd16(ram, 0x800D8248u), cv64_rd32(ram, 0x800D8248u + 0x60));
                if (frames > 0) {
                    uint32_t pm = cv64_rd32(ram, pdm + PD_MODEL); uint32_t list[32]; int n = 0;
                    for (int i = 0; i < 128 && n < 32; ++i) { uint32_t a = 0x800D8248u + (uint32_t)i * 0x9C; uint16_t fl = cv64_rd16(ram, a);
                        if ((fl & 0xB000) != 0x2000) continue; uint32_t m = cv64_rd32(ram, a + 0x58); if (m == pm || !cv64_addr_ok(m, 0x50)) continue;
                        if ((int16_t)cv64_rd16(ram, a + 8) <= 0) continue; list[n++] = m; }
                    if (mode == 3) {   /* real collision, huge target radius: the whip (flags 0x100 inflict | 0x60) reaches everyone */
                        cv64_wr16(ram, W, (uint16_t)(cv64_rd16(ram, W) | 0x0160)); cv64_wr16(ram, W + 6, 99);
                        for (int i = 0; i < 128; ++i) { uint32_t a = 0x800D8248u + (uint32_t)i * 0x9C; uint16_t fl = cv64_rd16(ram, a);
                            if ((fl & 0xB000) != 0x2000 || a == 0x800D8248u) continue; if ((int16_t)cv64_rd16(ram, a + 8) <= 0) continue;
                            uint32_t c = cv64_rd32(ram, a + 0x64);
                            for (int k = 0; k < 8 && c >= 0x800D8248u && c < 0x800D8248u + 128 * 0x9C; ++k, c = cv64_rd32(ram, c + 0x34)) {
                                bool seen = false; for (int q = 0; q < s_radN; ++q) if (s_radA[q] == c) seen = true;
                                if (!seen && s_radN < 64) { s_radA[s_radN] = c; s_radV[s_radN] = cv64_rd32(ram, c + 0x64); ++s_radN; }
                                cv64_wrf(ram, c + 0x64, 3000.0f); } } n = 0; }
                    if (n) { uint32_t m = list[tgt++ % n];
                        /* a real swing at the moment it hit, moved so its tip lands on the enemy:
                         * +0x40 tip, +0x4C handle, +0x58 tip - handle, +0x70 a third point */
                        static const uint32_t real[39] = {
                            0x15620002, 0x0000000A, 0, 0, 0, 0, 0, 0xC1C80000, 0, 0x42340000, 0, 0x80351020, 0x800D8248, 0, 0x800D8248, 0,
                            0x446A5EBA, 0x41888A82, 0x43C7FE38, 0x446FE8D5, 0x41647C62, 0x43BA175F, 0xC1B14365, 0x40326289,
                            0x41DE6D8D, 0x40700001, 0, 0x800D8AD0, 0x4470A72B, 0x4187E58C, 0x43B685A9, 0x3FFA0400,
                            0x3F8CA898, 0xC0406C80, 0x3FC643F2, 0x3F02AB28, 0, 0, 0 };
                        float tip[3]; for (int k = 0; k < 3; ++k) { uint32_t u = real[16 + k]; memcpy(&tip[k], &u, 4); }
                        float d[3] = { cv64_rdf(ram, m + 0x40) - tip[0], cv64_rdf(ram, m + 0x44) + 20.0f - tip[1], cv64_rdf(ram, m + 0x48) - tip[2] };
                        for (int w = 0; w < 39; ++w) if (w != 12 && w != 14 && w != 11 && w != 27) cv64_wr32(ram, W + w * 4, real[w]);
                        static const int pts[3] = { 0x40, 0x4C, 0x70 };
                        for (int q = 0; q < 3; ++q) for (int k = 0; k < 3; ++k) { uint32_t u = real[pts[q] / 4 + k]; float f; memcpy(&f, &u, 4); cv64_wrf(ram, W + pts[q] + k * 4, f + d[k]); }
                        cv64_wr16(ram, W + 6, 99);
                        if (mode == 1) cv64_wr16(ram, W, 0x1542);
                        if (mode == 2) { cv64_wr16(ram, W, 0x1502); cv64_wr32(ram, W + 0x2C, m); }   /* positions computed from the enemy's own model */ } }
                else { for (int w = 0; w < 39; ++w) cv64_wr32(ram, W + w * 4, save[w]);
                    for (int i = s_wFrozen0; i < s_frozenN; ++i) { uint32_t o = s_frozen[i]; if (cv64_addr_ok(o, 0x20)) cv64_wr16(ram, o + 2, (uint16_t)(cv64_rd16(ram, o + 2) & ~0x4000)); }
                    s_frozenN = s_wFrozen0;
                    for (int q = 0; q < s_radN; ++q) cv64_wr32(ram, s_radA[q] + 0x64, s_radV[q]); s_radN = 0;
                    api->Log("free_camera", "WHIPACT end"); } } }
        if (s_landWatch && s_hitN) s_hitGo = 1;
        if (s_hitGo) {   /* the special's damage, delivered as a whip hit once the enemies move again:
                          * +0x48 damage type, +0x4A damage, +0x4C hit flag, +0x1C attacker, +0x20 collider */
            ++s_hitGo; int left = 0;
            for (int i = 0; i < s_hitN; ++i) { SpHit& h = s_hit[i]; if (h.tries < 0) continue;
                uint16_t fl = cv64_rd16(ram, h.a); int16_t hp = (int16_t)cv64_rd16(ram, h.a + 8);
                if ((fl & 0xB000) != 0x2000 || cv64_rd32(ram, h.a + 0x58) != h.m || hp < h.hp) { h.tries = -1; continue; }   /* gone or hit */
                if (s_hitGo % 6 == 2 && h.tries < (h.dmg < h.hp ? 1 : 4)) { ++h.tries;   /* a boss is hit once only */
                    uint32_t col = cv64_rd32(ram, h.a + 0x60);   /* the enemy's first collider */
                    /* the whip's own collision entry is empty when it is not swinging (the game
                     * hangs reading it), so hand the enemy a filled-in copy of a real whip hit */
                    static const uint32_t whip[39] = {
                        0x15620002, 0x0000000A, 0, 0, 0, 0, 0, 0xC1C80000, 0, 0x42340000, 0, 0x80351020, 0x800D8248, 0, 0x800D8248, 0,
                        0x446A5EBA, 0x41888A82, 0x43C7FE38, 0x446FE8D5, 0x41647C62, 0x43BA175F, 0xC1B14365, 0x40326289,
                        0x41DE6D8D, 0x40700001, 0, 0, 0x4470A72B, 0x4187E58C, 0x43B685A9, 0x3FFA0400,
                        0x3F8CA898, 0xC0406C80, 0x3FC643F2, 0x3F02AB28, 0, 0, 0 };
                    static int mode4 = -1; if (mode4 < 0) { char e[8]; mode4 = GetEnvironmentVariableA("CV64_HITMODE", e, sizeof(e)) ? atoi(e) == 4 : 0; }
                    static int mode5 = -1; if (mode5 < 0) { char e[8]; mode5 = GetEnvironmentVariableA("CV64_HITMODE", e, sizeof(e)) ? atoi(e) : 5; }
                    if (mode5 >= 5) {   /* a complete hit record like the game's own (contact point, push vector, count) */
                        if (!cv64_addr_ok(col, 0x9C)) { h.tries = -1; continue; }
                        uint32_t pm5 = cv64_rd32(ram, cv64_rd32(ram, ADDR_PTR_PLAYER_DATA) + PD_MODEL);
                        float ex = cv64_rdf(ram, h.m + 0x40), ey = cv64_rdf(ram, h.m + 0x44), ez = cv64_rdf(ram, h.m + 0x48);
                        float dx = ex - cv64_rdf(ram, pm5 + 0x40), dz = ez - cv64_rdf(ram, pm5 + 0x48), dl = sqrtf(dx * dx + dz * dz); if (dl < 0.01f) { dx = 1; dz = 0; dl = 1; }
                        cv64_wr32(ram, h.a + 0x1C, 0x800D84B8u); cv64_wr32(ram, h.a + 0x20, col);
                        cv64_wrf(ram, h.a + 0x24, ex); cv64_wrf(ram, h.a + 0x28, ey + 15.0f); cv64_wrf(ram, h.a + 0x2C, ez);
                        cv64_wrf(ram, h.a + 0x30, dx / dl * 3.0f); cv64_wrf(ram, h.a + 0x34, 0.3f); cv64_wrf(ram, h.a + 0x38, dz / dl * 3.0f);
                        cv64_wrf(ram, h.a + 0x3C, 3.0f); cv64_wrf(ram, h.a + 0x40, 0.8f);
                        cv64_wr16(ram, h.a + 0x44, 1); cv64_wr16(ram, h.a + 0x48, 2);
                        cv64_wr16(ram, h.a + 0x4A, (uint16_t)(h.dmg > 30000 ? 30000 : h.dmg)); cv64_wr32(ram, h.a + 0x4C, 1);
                        if (mode5 == 6) cv64_wr16(ram, h.a + 0x46, 1);
                        /* the hit reaction (0x8004472C) walks the enemy's hurt colliders (+0x64 list, next +0x34)
                         * and reads, in each, the collider that hit it (+0x6C), the contact point (+0x70) and
                         * the push vector (+0x7C): left empty it faults and stops the game thread */
                        for (uint32_t c = cv64_rd32(ram, h.a + 0x64), k = 0; k < 8 && c != h.a && c >= 0x800D8248u && c < 0x800D8248u + 128 * 0x9C; ++k, c = cv64_rd32(ram, c + 0x34)) {
                            if (cv64_rd16(ram, c) & 0x2000) break;   /* the list is circular: back at a base entry */
                            cv64_wr32(ram, c + 0x6C, 0x800D84B8u);
                            cv64_wrf(ram, c + 0x70, ex); cv64_wrf(ram, c + 0x74, ey + 15.0f); cv64_wrf(ram, c + 0x78, ez);
                            cv64_wrf(ram, c + 0x7C, dx / dl * 3.0f); cv64_wrf(ram, c + 0x80, 0.3f); cv64_wrf(ram, c + 0x84, dz / dl * 3.0f);
                            cv64_wrf(ram, c + 0x88, 3.0f); cv64_wrf(ram, c + 0x8C, 0.8f);
                            if (cv64_rd32(ram, c + 0x34) == c) break; }
                        ++left; continue; }
                    /* the whip's slot in the table (entry 4) when it is free, else a spare buffer */
                    const uint32_t fake = (mode4 && (s_usedWhipSlot || cv64_rd16(ram, 0x800D84B8u) == 0)) ? 0x800D84B8u : 0x80601800u;
                    if (fake == 0x800D84B8u) s_usedWhipSlot = 1;
                    uint32_t pm = cv64_rd32(ram, cv64_rd32(ram, ADDR_PTR_PLAYER_DATA) + PD_MODEL);
                    for (int w = 0; w < 39; ++w) cv64_wr32(ram, fake + w * 4, whip[w]);
                    if (fake != 0x80601800u) for (int w = 0; w < 39; ++w) cv64_wr32(ram, 0x80601800u + w * 4, whip[w]);
                    if (cv64_addr_ok(pm, 0x50)) {
                        for (int k = 0; k < 3; ++k) cv64_wr32(ram, fake + 0x40 + k * 4, cv64_rd32(ram, pm + 0x40 + k * 4)); }
                    for (int k = 0; k < 3; ++k) cv64_wr32(ram, fake + 0x70 + k * 4, cv64_rd32(ram, h.m + 0x40 + k * 4));
                    if (!cv64_addr_ok(col, 0x9C)) { h.tries = -1; continue; }   /* no collider: cannot be hit safely */
                    cv64_wr32(ram, fake + 0x6C, col);
                    static int mode = -1; if (mode < 0) { char e[8]; mode = GetEnvironmentVariableA("CV64_HITMODE", e, sizeof(e)) ? atoi(e) : 0; }
                    if (mode == 0 || mode == 2 || mode == 4) cv64_wr32(ram, h.a + 0x1C, fake);
                    if ((mode == 0 || mode == 4) && cv64_addr_ok(col, 0x9C)) cv64_wr32(ram, h.a + 0x20, col);
                    if (mode == 3) { cv64_wr16(ram, h.a + 8, 0); continue; }
                    cv64_wr16(ram, h.a + 0x48, 2); cv64_wr16(ram, h.a + 0x4A, (uint16_t)(h.dmg > 30000 ? 30000 : h.dmg));
                    cv64_wr32(ram, h.a + 0x4C, 1); }
                ++left; }
            if (!left || s_hitGo > 40) { int ok = 0; for (int i = 0; i < s_hitN; ++i) if (s_hit[i].tries < 0) ++ok;
                api->Log("free_camera", "special: damage delivered to %d of %d", ok, s_hitN); s_hitGo = 0; s_hitN = 0;
                if (s_usedWhipSlot && cv64_rd32(ram, 0x800D84B8u) == 0x15620002u)   /* our copy: free the slot again */
                    for (int w = 0; w < 39; ++w) cv64_wr32(ram, 0x800D84B8u + w * 4, 0);
                s_usedWhipSlot = 0; }
        }
        if (s_landWatch) {   /* test: grabs and a table dump after the special, with no landing animation too */
            static int gi = -1; char gdir[8]; if (gi < 0) gi = GetEnvironmentVariableA("CV64_LANDGRAB", gdir, sizeof(gdir)) ? 1 : 0;
            if (gi) s_landGrabT0 = GetTickCount64(); s_atariDumpAt = GetTickCount64() + 1500; }
        if (s_atariDumpAt && GetTickCount64() >= s_atariDumpAt) { s_atariDumpAt = 0;
            static int de = -1; char e[8]; if (de < 0) de = GetEnvironmentVariableA("CV64_ATARIDUMP", e, sizeof(e)) ? 1 : 0;
            if (de) for (int i = 0; i < 128; ++i) { uint32_t a = 0x800D8248u + (uint32_t)i * 0x9C; uint16_t fl = cv64_rd16(ram, a);
                if (!(fl & 0x2000)) continue; api->Log("free_camera", "ATARI-AFTER %3d fl %04X hp %d model %08X", i, fl, (int16_t)cv64_rd16(ram, a + 8), cv64_rd32(ram, a + 0x58)); } }
        if (s_landWatch) { s_landWatch = 0; t0 = 0; nseg = 0; cur = 0;
            uint32_t tr = cv64_rd32(ram, 0x8016C884u), ro = cv64_rd32(ram, 0x8016C75Cu);
            if (cv64_addr_ok(pd, 0x30) && cv64_addr_ok(tr, 0x120) && cv64_addr_ok(ro, 0x120)) {
                char buf[64]; strncpy(buf, cfg.special_land_list, sizeof(buf) - 1); buf[63] = 0;
                for (char* c = strtok(buf, ", "); c && nseg < 4; c = strtok(nullptr, ", ")) { int k = atoi(c); if (k < 0 || k >= 72) continue;
                    Seg& g = seg[nseg]; g.T = cv64_rd32(ram, tr + k * 4); g.R = cv64_rd32(ram, ro + k * 4); g.nk = 0; g.total = 0;
                    if (!cv64_addr_ok(g.T, 0x200)) continue;
                    for (int i = 0; i < 64; ++i) { uint16_t l = cv64_rd16(ram, g.T + i * 8 + 6);
                        g.len[g.nk++] = (uint8_t)((l & 0x1FFF) > 0 && (l & 0x1FFF) < 256 ? (l & 0x1FFF) : 1); g.total += g.len[g.nk - 1]; if (l & 0x6000) break; }
                    ++nseg; }
                if (nseg) { t0 = GetTickCount64(); s_landDbg = 1;
                    api->Log("free_camera", "special: landing animation %s (%d parts, first %d frames)", cfg.special_land_list, nseg, seg[0].total);
                    static int gi = -1; char gdir[8]; if (gi < 0) gi = GetEnvironmentVariableA("CV64_LANDGRAB", gdir, sizeof(gdir)) ? 1 : 0;
                    if (gi) s_landGrabT0 = t0; } } }
        {   static int raw = -1, nl; static ULONGLONG lt; if (raw < 0) { char e[8]; raw = GetEnvironmentVariableA("CV64_LANDRAW", e, sizeof(e)) ? 1 : 0; }
            if (raw && t0 && t0 != lt) { lt = t0; nl = 0; Seg& g = seg[0]; cv64_wr32(ram, pd + 0x1C, g.T); cv64_wr32(ram, pd + 0x20, g.R);
                B(pd + 0x14) = 0; B(pd + 0x17) = 0; B(pd + 0x18) = 0; B(pd + 0x19) = 1; }
            if (raw && lt && nl < 60 && cv64_addr_ok(pd, 0x40)) { char b[200]; int o = 0; for (int i = 0; i < 11; ++i) o += snprintf(b + o, sizeof(b) - o, " %08X", cv64_rd32(ram, pd + 0x14 + i * 4));
                uint32_t pobj = 0x803427A0u; api->Log("free_camera", "LANDRAW %d obj %04X %04X |%s", nl++, cv64_rd16(ram, pobj), cv64_rd16(ram, pobj + 2), b); }
            if (raw) t0 = 0; }
        if (t0) {
            int tick = (int)((GetTickCount64() - t0) * 30 * cfg.special_land_speed / 1000.0f);
            int c = 0; while (c < nseg && tick >= seg[c].total) { tick -= seg[c].total; ++c; }
            /* the player has two animation slots (pd+0x14 and pd+0x28, 0x14 bytes each); standing
             * still the game plays the second one, so drive both */
            if (!cv64_addr_ok(pd, 0x40) || c >= nseg) { if (cv64_addr_ok(pd, 0x40)) { B(pd + 0x14) &= ~0x08; B(pd + 0x28) &= ~0x08; } t0 = 0; }
            else { Seg& g = seg[c]; int kf = 0, pos = tick; while (kf < g.nk - 1 && pos >= g.len[kf]) { pos -= g.len[kf]; ++kf; }
                for (uint32_t sl = 0x14; sl <= 0x28; sl += 0x14) {
                    cv64_wr32(ram, pd + sl + 8, g.T); cv64_wr32(ram, pd + sl + 0xC, g.R);
                    B(pd + sl) = 0x08; B(pd + sl + 3) = (uint8_t)kf; B(pd + sl + 4) = (uint8_t)pos; B(pd + sl + 5) = g.len[kf]; } }
        }
    }
    if (s_landGrabT0) {   /* test: CV64_LANDGRAB=dir grabs the window during the landing */
        static int n; static char gdir[260]; if (!gdir[0]) GetEnvironmentVariableA("CV64_LANDGRAB", gdir, sizeof(gdir));
        ULONGLONG el = GetTickCount64() - s_landGrabT0;
        if (n < 12 && el >= (ULONGLONG)(n * 200) && !s_animGrab[0]) { snprintf(s_animGrab, sizeof(s_animGrab), "%s\\l%02d.bmp", gdir, n); ++n; }
        if (n >= 12) s_landGrabT0 = 0;
    }
    {   /* test: CV64_ANIMCYCLE=dir[,first,last] plays the player's animations one by one and grabs each */
        static char dir[260]; static int init, k = -1, kLast = 71, shot; static ULONGLONG t0, tk;
        if (!init) { init = 1; char e[300]; if (GetEnvironmentVariableA("CV64_ANIMCYCLE", e, sizeof(e))) { char* c = strchr(e, ',');
            int a = 0, b = 71; if (c) { *c = 0; sscanf(c + 1, "%d,%d", &a, &b); } strcpy(dir, e); k = a - 1; kLast = b; } }
        uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        if (dir[0] && cv64_addr_ok(pd, 0x30) && k < kLast + 1) {
            ULONGLONG now2 = GetTickCount64(); if (!t0) t0 = now2;
            if (now2 - t0 > 8000 && (k < 0 || now2 - tk >= 1600) && k < kLast) {
                ++k; tk = now2; uint32_t tr = cv64_rd32(ram, 0x8016C884u), ro = cv64_rd32(ram, 0x8016C75Cu);
                uint32_t T = cv64_rd32(ram, tr + k * 4), R = cv64_rd32(ram, ro + k * 4);
                cv64_wr32(ram, pd + 0x1C, T); cv64_wr32(ram, pd + 0x20, R);
                auto B = [&](uint32_t a) -> uint8_t& { return ram[(a & 0x7FFFFF) ^ 3]; };
                B(pd + 0x14) = (uint8_t)((B(pd + 0x14) & ~0x18) | 0x01); B(pd + 0x17) = 0; B(pd + 0x18) = 0;
                api->Log("free_camera", "ANIMCYCLE %d trans %08X rot %08X", k, T, R); shot = 0; }
            if (k >= 0 && shot < 2 && now2 - tk >= (ULONGLONG)(500 + shot * 600)) { snprintf(s_animGrab, sizeof(s_animGrab), "%s\\a%02d_%d.bmp", dir, k, shot); ++shot; }
            if (k == kLast && now2 - tk > 1600) k = kLast + 1;
        }
    }

    bool inGameplay = *(volatile bool*)ExePtr(RVA_IN_GAMEPLAY);
    int gameState = *(volatile int*)ExePtr(RVA_GAME_STATE);
    bool firstPerson = cv64_rd32(ram, ADDR_IN_FIRST_PERSON) != 0;
    bool rLock = cv64_rd32(ram, ADDR_R_LOCK_VIEW) != 0;
    bool cutscene = (cv64_rd32(ram, ADDR_SYS_CUTSCENE_FLAGS) & 1u) != 0;
    int16_t menu = (int16_t)cv64_rd16(ram, ADDR_SYS_CURRENT_MENU);
    bool hasPlayer = cv64_addr_ok(cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), 4);
    bool hookOk = inGameplay && hasPlayer && EnsureCameraHook(ram);

    if ((++st.frames % 600) == 1)
        api->Log("free_camera", "state=%d gameplay=%d player=%d cutscene=%d menu=%d fp=%d rlock=%d hook=%d jal=%08X", gameState,
                 (int)inGameplay, (int)hasPlayer, (int)cutscene, (int)menu, (int)firstPerson, (int)rLock, (int)hookOk,
                 cv64_rd32(ram, ADDR_CALL_SITE));

    /* Default: let the game's own camera through. */
    cv64_wr32(ram, ADDR_HOOK_FLAG, 0);
    /* game over screen (object 0x1E): the player's data is left over from the level that ended; touching the camera
     * here made the "Game Over" picture vanish */
    { bool over = false; for (int i = 0; i < 24 && !over; ++i) over = (cv64_rd16(ram, 0x80342060u + (uint32_t)i * 0x74u) & 0x7FF) == 0x1E;
      if (over) { s_fadeN = 0; s_fadeCalled = false; s_meterShow = 0; st.active = false; st.textHidden = 0; CamDbg("game over"); return; } }
    if (!s_fadeCalled && s_fadeN) PlayerFade(ram, 255);   /* camera released: show the player again */
    s_fadeCalled = false;
    if (!s_doorCalled && s_doorHidN) DoorSee(ram, nullptr, nullptr);
    s_doorCalled = false;

    uint32_t mgr = ADDR_CAMERA_MGR;
    uint32_t data = cv64_rd32(ram, mgr + 0x34);
    if (!cv64_addr_ok(data, 0x30)) { CamDbg("data"); st.active = false; return; }

    float ex = cv64_rdf(ram, data + CAMDATA_EYE), ey = cv64_rdf(ram, data + CAMDATA_EYE + 4), ez = cv64_rdf(ram, data + CAMDATA_EYE + 8);
    float ax = cv64_rdf(ram, data + CAMDATA_AT), ay = cv64_rdf(ram, data + CAMDATA_AT + 4), az = cv64_rdf(ram, data + CAMDATA_AT + 8);
    if (!ValidVec(ex, ey, ez) || !ValidVec(ax, ay, az)) { CamDbg("vec"); st.active = false; return; }

    if (SpecialUpdate(ram, keys, hookOk && !cutscene && menu == 0 && !firstPerson,
                      st.active ? cv64_rdf(ram, ADDR_HOOK_EYE) : ex, st.active ? cv64_rdf(ram, ADDR_HOOK_EYE + 4) : ey,
                      st.active ? cv64_rdf(ram, ADDR_HOOK_EYE + 8) : ez)) return;
    float dx = ex - ax, dy = ey - ay, dz = ez - az;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    float flat = sqrtf(dx * dx + dz * dz);
    if (dist < 1.0f || dist > 20000.0f) { CamDbg("dist"); st.active = false; return; }

    float gameYaw = atan2f(dx, dz) / DEG;
    float gamePitch = atan2f(dy, flat) / DEG;

    const bool door = DoorOpening(ram);
    bool aimNow = !door && cfg.aim_enabled && (st.test_aim || (AimButtonDown() && GameHasFocus()));
    /* The game's own fixed cameras: modes 4..20 are written by hand for one place each
     * (platforms, lifts, towers), states 4/6/7 are reading and "look at this", state 3 is the view through a door. */
    StyleUpdate(ram, data, *keys, hookOk && !cutscene && menu == 0);
    uint32_t camState = cv64_rd32(ram, data), camMode = cv64_rd32(ram, data + 4); s_fixedZone = camMode >= 4 && camMode <= 20;
    static uint32_t s_camLast = 0xFFFFFFFFu;
    if ((camState << 8 | camMode) != s_camLast) { s_camLast = camState << 8 | camMode;
        api->Log("free_camera", "game camera: mode %u state %u map %d%s", camMode, camState, (int)(int16_t)cv64_rd16(ram, 0x80389C90u), camMode >= 4 && camMode <= 20 ? " (fixed camera of this place)" : ""); }
    bool fixedCam = cfg.keep_fixed && ((camMode >= 4 && camMode <= 20) || camState == 4 || camState == 6 || camState == 7);
    /* Mix of both: the place's own camera leads, but moving the mouse or right stick takes
     * the free camera at once; a moment after the player lets go the view glides back. */
    static ULONGLONG s_fixFreeUntil, s_fixGlide; static float s_fixFrom[6]; static bool s_fixWas;
    if (cs.style > 0) { fixedCam = true; s_fixFreeUntil = 0; }             /* one of the game's own cameras was chosen: it leads everywhere */
    else if (fixedCam && camMode >= 4) {
        const uint8_t* c0 = ExePtr(RVA_CONTROLLERS); ULONGLONG tn = GetTickCount64();
        float sx0 = *(const int16_t*)(c0 + CT_RIGHT_X) / 128.0f, sy0 = *(const int16_t*)(c0 + CT_RIGHT_Y) / 128.0f;
        bool cap = *(const bool*)(c0 + CT_MOUSE_CAPTURED);
        int mm = cap ? abs(*(const int32_t*)(c0 + CT_MOUSE_DX)) + abs(*(const int32_t*)(c0 + CT_MOUSE_DY)) : 0;
        if (cfg.fixed_return > 0 && (mm > 3 || sx0 * sx0 + sy0 * sy0 > 0.06f || aimNow)) s_fixFreeUntil = tn + (ULONGLONG)(cfg.fixed_return * 1000.0f);
        if (LockWantsCamera(ram, *keys)) s_fixFreeUntil = max(s_fixFreeUntil, tn + 300); if (tn < s_fixFreeUntil) fixedCam = false;
    } else if (!fixedCam) s_fixFreeUntil = 0;
    if (camState == 3) fixedCam = true;      /* the game hides him and looks through the door: our view would show an empty spot */
    if (fixedCam && !s_fixWas && st.active) { s_fixGlide = GetTickCount64();
        for (int i = 0; i < 3; ++i) { s_fixFrom[i] = cv64_rdf(ram, ADDR_HOOK_EYE + i * 4); s_fixFrom[3 + i] = cv64_rdf(ram, ADDR_HOOK_AT + i * 4); } }
    s_fixWas = fixedCam; if (!fixedCam) s_fixGlide = 0;
    if (!hookOk || cutscene || menu != 0 || firstPerson || (rLock && !aimNow && !LockFree()) || (fixedCam && !aimNow)) {
        if (aimNow) { char why[64]; snprintf(why, sizeof(why), "hook%d cs%d menu%d fp%d", (int)hookOk, (int)cutscene, (int)menu, (int)firstPerson); CamDbg(why); }
        /* Menus, cutscenes, first person, R-lock: let the game drive, and stay
         * in sync so there is no jump when control comes back. */
        st.yaw = gameYaw;
        st.pitch = gamePitch;
        st.active = false;
        st.aim = 0.0f;
        st.aimModel = 0; s_holyBlocked = false; s_mmYaw = gameYaw; st.lookYaw = st.lookPitch = 0;
        st.anchorValid = false;
        st.dodgeStart = 0;
        cv64_wr32(ram, ADDR_HOOK_EYE + 0x90, 0);
        cv64_wr32(ram, ADDR_HOOK_EYE + 0x9C, 0); cv64_wr32(ram, ADDR_HOOK_EYE + 0xA0, 0); cv64_wr32(ram, ADDR_HOOK_EYE + 0xC0, 0);
        uint32_t pdR = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        if (fixedCam && hookOk && !cutscene && menu == 0 && !firstPerson && cv64_addr_ok(pdR, 0x80)) {   /* the game's camera, but the same controls */
            *keys = PlainButtons(ram, *keys); SprintUpdate(ram, pdR, cv64_keys_get_x(*keys), cv64_keys_get_y(*keys), dt, false);
            uint32_t txt = cv64_rd32(ram, data + 0x14); if (cfg.hide_view_text && cv64_addr_ok(txt, 4)) { uint16_t ty = cv64_rd16(ram, txt); if (!(ty & 0x8000)) cv64_wr16(ram, txt, ty | 0x8000); }
        } else {
        if (st.dashBoosted) { cv64_wrf(ram, st.dashPar + 0x20, st.dashJog); cv64_wrf(ram, st.dashPar + 0x24, st.dashRun); st.dashBoosted = false; } st.sprint = 0; }
        InterlockedExchange(&s_lockKey, 0); InterlockedExchange(&s_lockCycle, 0);   /* a press made here must not lock later on */
        if (LockFree() && fixedCam) *keys &= ~CV64_BTN_R; if (menu == 0) { st.lockObj = 0; s_lockPosValid = false; cv64_wr32(ram, ADDR_TGT_LOCK, 0); if (st.wasAim) { GameLockEnable(ram, true); TurnAroundLimit(ram, false); } } st.wasAim = false;
        TorsoTiltOff(ram);
        cv64_wr32(ram, ADDR_WHIP, 0);
        st.reticle = false;
        if (fixedCam && s_fixGlide && hookOk && !cutscene && menu == 0 && !firstPerson) {   /* glide into the fixed view */
            float k = (float)(GetTickCount64() - s_fixGlide) / (camState == 3 ? 200.0f : 700.0f);
            if (k < 1.0f) { k = k * k * (3.0f - 2.0f * k); const float g[6] = { ex, ey, ez, ax, ay, az };
                for (int i = 0; i < 3; ++i) { cv64_wrf(ram, ADDR_HOOK_EYE + i * 4, s_fixFrom[i] + (g[i] - s_fixFrom[i]) * k);
                                              cv64_wrf(ram, ADDR_HOOK_AT + i * 4, s_fixFrom[3 + i] + (g[3 + i] - s_fixFrom[3 + i]) * k); }
                cv64_wr32(ram, ADDR_HOOK_FLAG, 1);
            } else s_fixGlide = 0;
        }
        return;
    }
    if (!st.active) {
        st.yaw = gameYaw;
        /* start from a view slightly above the player, never from below */
        st.pitch = gamePitch < cfg.start_pitch_min ? cfg.start_pitch_min : gamePitch;
        st.active = true;
    }

    /* --- camera input --- */
    const uint8_t* ctrl = ExePtr(RVA_CONTROLLERS);
    float rx = *(const int16_t*)(ctrl + CT_RIGHT_X) / 128.0f;
    float ry = *(const int16_t*)(ctrl + CT_RIGHT_Y) / 128.0f;
    LockFlick(&rx, &ry, aimNow); const float yawBefore = st.yaw, pitchBefore = st.pitch;
    uint16_t dpad = *(const uint16_t*)(ctrl + CT_DPAD_RAW);
    bool mouseCaptured = *(const bool*)(ctrl + CT_MOUSE_CAPTURED);
    int32_t mdx = mouseCaptured ? *(const int32_t*)(ctrl + CT_MOUSE_DX) : 0;
    int32_t mdy = mouseCaptured ? *(const int32_t*)(ctrl + CT_MOUSE_DY) : 0;

    float sx = cfg.invert_x ? -1.0f : 1.0f;
    float sy = cfg.invert_y ? -1.0f : 1.0f;
    {   /* stick: a curve on the whole tilt, fine near the centre and full speed at the rim */
        float m = sqrtf(rx * rx + ry * ry); if (m > 1.0f) { rx /= m; ry /= m; m = 1.0f; }
        if (m > 0.001f && cfg.stick_curve > 0.0f) { float k = powf(m, cfg.stick_curve - 1.0f); rx *= k; ry *= k; }
    }
    /* the asked turn goes into a small store that empties in a few hundredths of a second:
     * uneven mouse reports become an even turn, and none of the movement is lost */
    st.lookYaw   -= sx * rx * cfg.stick_speed * dt + sx * (float)mdx * cfg.mouse_speed;
    st.lookPitch += (cfg.mouse_invert_y ? -1.0f : 1.0f) * (float)mdy * cfg.mouse_speed - sy * ry * cfg.stick_speed * 0.6f * dt;
    {
        float k = cfg.look_smooth > 0.0f ? 1.0f - expf(-cfg.look_smooth * dt) : 1.0f;
        st.yaw += st.lookYaw * k; st.pitch += st.lookPitch * k; st.lookYaw -= st.lookYaw * k; st.lookPitch -= st.lookPitch * k;
    }
    { static float spin = -1; if (spin < 0) { char e[12]; spin = GetEnvironmentVariableA("CV64_YAWSPIN", e, sizeof e) ? (float)atof(e) : 0; } if (spin > 0) st.yaw = WrapDeg(st.yaw + spin * dt); }   /* test */
    if (cfg.dpad_rotates) {
        /* CV64 controller masks (cv64_types.h): CONT_LEFT 0x0002, CONT_RIGHT 0x0001 */
        if (dpad & 0x0002) st.yaw += sx * cfg.dpad_speed * dt;
        if (dpad & 0x0001) st.yaw -= sx * cfg.dpad_speed * dt;
    }
    st.yaw = WrapDeg(st.yaw);

    /* --- aim mode (over the shoulder): hold the right mouse button --- */
    bool aimHeld = !door && cfg.aim_enabled && (st.test_aim || (AimButtonDown() && GameHasFocus()));
    TurnAroundLimit(ram, aimHeld && cfg.aim_no_turn != 0);
    if (cfg.aim_lock_wheel) GameLockEnable(ram, !aimHeld);

    st.wasAim = aimHeld;
    {
        LockUpdate(ram, *keys, aimHeld, dt, yawBefore, pitchBefore);
        s_lockedDraw = st.lockObj != 0;
        EnsureTargetHook(ram);
        /* aiming: only the mod's lock is marked; free aim marks nothing (no candidate
         * matches 0xFFFFFFFF). Not aiming: the game's own marker as usual. */
        cv64_wr32(ram, ADDR_TGT_LOCK, !aimHeld ? st.lockObj : (st.lockObj ? st.lockObj : 0xFFFFFFFFu));
    }
    float target = aimHeld ? 1.0f : 0.0f;
    float step = cfg.aim_blend_speed * dt;
    if (st.aim < target) st.aim = st.aim + step > target ? target : st.aim + step;
    else if (st.aim > target) st.aim = st.aim - step < target ? target : st.aim - step;
    float b = st.aim * st.aim * (3.0f - 2.0f * st.aim);     /* smoothstep */
    {   /* shoulder swap: the camera glides over to the other shoulder */
        static bool was; static float wantSide = 1.0f; if (st.side == 0.0f && !was) st.side = 1.0f;
        bool dn = aimHeld && ((PadActs() & PADA_SHOULDER) || (cfg.swap_key && GameHasFocus() && (GetAsyncKeyState(cfg.swap_key) & 0x8000))); if (dn && !was) wantSide = -wantSide; was = dn;
        st.side += (wantSide - st.side) * (1.0f - expf(-10.0f * dt));
    }
    if (st.test_pitch != 0x7FFF) st.pitch = (float)st.test_pitch;

    float pmin = cfg.pitch_min + (cfg.aim_pitch_min - cfg.pitch_min) * b;
    float pmax = cfg.pitch_max + (cfg.aim_pitch_max - cfg.pitch_max) * b;
    if (st.pitch < pmin) st.pitch = pmin;
    if (st.pitch > pmax) st.pitch = pmax;

    /* --- eye position: orbit the game's look-at point at the game's distance --- */
    float cy = cosf(st.pitch * DEG);
    float nx = ax + dist * cy * sinf(st.yaw * DEG);
    float ny = ay + dist * sinf(st.pitch * DEG);
    float nz = az + dist * cy * cosf(st.yaw * DEG);

    /* rendered camera anchor: the player (fixed height and distance), so combat
     * reframing or the game camera lagging behind a running player do not move it */
    float fax = ax, fay = ay, faz = az, fdist = dist;
    if (cfg.follow_player) {
        uint32_t pdF = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        uint32_t rootF = cv64_addr_ok(pdF, 0x10) ? cv64_rd32(ram, pdF + PD_MODEL) : 0;
        if (cv64_addr_ok(rootF, 0x60)) {
            float px = cv64_rdf(ram, rootF + 0x40), py = cv64_rdf(ram, rootF + 0x44), pz = cv64_rdf(ram, rootF + 0x48);
            if (ValidVec(px, py, pz)) {
                float want = py + cfg.follow_height;
                /* during the dodge hop the camera keeps its height: at the close aim
                 * distance a 6-unit hop would throw the picture up and down */
                LARGE_INTEGER nowA; QueryPerformanceCounter(&nowA);
                bool hopHold = st.dodgeStart || nowA.QuadPart < st.dodgeCamHold;
                if (hopHold && !st.dodgeStart && fabsf(py - st.dodgeY0) < 0.5f && nowA.QuadPart > st.dodgeCamHold - st.freq.QuadPart / 2) st.dodgeCamHold = 0;
                if (hopHold && st.anchorValid) want = st.anchorY;
                if (!st.anchorValid || fabsf(want - st.anchorY) > 200.0f) st.anchorY = want;
                else st.anchorY += (want - st.anchorY) * (1.0f - expf(-cfg.follow_height_smooth * dt));
                /* on the ground plane too: the camera follows with a little give while he runs,
                 * and holds tight while aiming, where the reticle must not drift */
                if (!st.anchorValid || cfg.follow_smooth <= 0.0f || fabsf(px - st.anchorX) + fabsf(pz - st.anchorZ) > 60.0f) { st.anchorX = px; st.anchorZ = pz; }
                else { float kf = 1.0f - expf(-(cfg.follow_smooth + 60.0f * b) * dt); if (b > 0.98f) kf = 1.0f; st.anchorX += (px - st.anchorX) * kf; st.anchorZ += (pz - st.anchorZ) * kf; }
                st.anchorValid = true;
                fax = st.anchorX; fay = st.anchorY; faz = st.anchorZ; fdist = cfg.follow_distance;
            }
        }
    }

    /* rendered camera: closer and shifted to the shoulder while aiming */
    float rdist = fdist + (fdist * cfg.aim_distance - fdist) * b;
    float rx_ = cosf(st.yaw * DEG), rz_ = -sinf(st.yaw * DEG);   /* camera right vector */
    s_camRight[0] = rx_; s_camRight[1] = rz_;
    float offR = cfg.aim_shoulder * b * st.side, offU = cfg.aim_height * b;
    float tx = fax + rx_ * offR, ty = fay + offU, tz = faz + rz_ * offR;
    float ex2 = tx + rdist * cy * sinf(st.yaw * DEG);
    float ey2 = ty + rdist * sinf(st.pitch * DEG);
    float ez2 = tz + rdist * cy * cosf(st.yaw * DEG);

    /* camera collision: the stub traces the game's map collision from the pivot to
     * just past the eye (one render frame behind); on a hit the camera comes in front
     * of the wall at once and eases back out when the way is clear */
    float exFull = ex2, eyFull = ey2, ezFull = ez2;
    /* measured from the body's axis, not from the shoulder point: beside a wall the shoulder
     * point is inside it. The view direction is kept while the camera slides in. */
    float ox = fax, oy = ty, oz = faz, vdx = tx - ex2, vdy = ty - ey2, vdz = tz - ez2;
    float camLen = sqrtf((ex2 - ox) * (ex2 - ox) + (ey2 - oy) * (ey2 - oy) + (ez2 - oz) * (ez2 - oz));
    if (cfg.cam_collision && camLen > 1.0f) {
        /* three rays, one per render frame in turn: the centre (pivot -> eye) and two
         * beside it (eye moved sideways by small_width). An obstacle that blocks only the
         * centre, with both sides clear, is narrow (a rock, a post): the camera ignores it */
        uint32_t cnt = cv64_rd32(ram, ADDR_RAY_COUNT);
        if (cnt != st.rayCount) {
            st.rayCount = cnt;
            uint32_t of = cv64_rd32(ram, ADDR_RAY_OUT), tri = cv64_rd32(ram, ADDR_RAY_OUT + 4);
            float hit = 1e9f;
            if (st.rayIdx == 0 && of != 0x80000000u && tri) {
                int o2 = snprintf(s_lastTri, sizeof s_lastTri, "of=%08X tri=%08X ok=%d hitY=%.1f feet=%.1f |", of, tri, (int)cv64_addr_ok(tri, 20),
                                  cv64_rdf(ram, ADDR_RAY_OUT + 0x10), s_playerPos[1]);
                if (cv64_addr_ok(tri, 20))
                    for (int q = 0; q < 10 && o2 < 190; ++q) o2 += snprintf(s_lastTri + o2, sizeof s_lastTri - o2, " %d", (int)(int16_t)cv64_rd16(ram, tri + q * 2));
            }
            if (of != 0x80000000u && tri) {
                float hx = cv64_rdf(ram, ADDR_RAY_OUT + 0x0C) - st.rayPx, hy = cv64_rdf(ram, ADDR_RAY_OUT + 0x10) - st.rayPy,
                      hz = cv64_rdf(ram, ADDR_RAY_OUT + 0x14) - st.rayPz;
                hit = sqrtf(hx * hx + hy * hy + hz * hz) - cfg.col_margin;
                { float near_ = max(cfg.col_min, cfg.follow_distance * cfg.col_near * (1.0f - st.aim)); if (hit < near_ && ViewClear(ram, ox, oy, oz, ex2, ey2, ez2, near_ / camLen)) hit = near_; float least = max(cfg.col_min, 20.0f * (1.0f - st.aim)); if (hit < least) hit = least; }   /* a wall right behind him never brings the view onto his back; one with a far side (it would hide him) still does */
                /* low obstacles (rocks, platform blocks, steps) do not move the camera: a
                 * wall-like triangle whose top is below the shoulder is ignored, and so is a
                 * hit above the triangle's own top. The floor and tall walls still count.
                 * CollisionTri: u16 type, then 3 vertices of s16 x, y, z. */
                /* low obstacles (rocks, platforms, steps, the ground itself) never move the
                 * camera in: a hit below feet + low_obstacle_height is ignored. The
                 * triangle's vertices are not in world units, so only the hit point is used.
                 * A hit at ground level lifts the camera above it instead. */
                if (st.rayIdx == 0) {
                    float hitY = cv64_rdf(ram, ADDR_RAY_OUT + 0x10);
                    if (cfg.col_floor_lift && hitY < s_playerPos[1] + 4.0f) {
                        s_floorY = hitY; s_floorUntil = GetTickCount64() + 250;   /* ground: lift, no zoom */
                        hit = 1e9f;
                    }
                }

            }
            int k = st.rayIdx;
            if (k == 3) {
                s_aimHitValid = false;
                if (hit < 1e8f) {
                    for (int c = 0; c < 3; ++c) s_aimHit[c] = cv64_rdf(ram, ADDR_RAY_OUT + 0x0C + c * 4);
                    float qx = s_aimHit[0] - st.rayPx, qy = s_aimHit[1] - st.rayPy, qz = s_aimHit[2] - st.rayPz;
                    s_aimHitValid = qx * qx + qy * qy + qz * qz > 3.0f * 3.0f;   /* not right at the shoulder */
                }
                s_aimHitTick = GetTickCount64();
            } else {
                if (k == 2) hit = (of != 0x80000000u && tri) ? cv64_rdf(ram, ADDR_RAY_OUT + 0x10) : 1e9f;   /* floor height */
                st.rayDist[k] = hit;
            }
            /* order: centre, side, side, aim ray (the side rays only with ignore_small,
             * the aim ray only while aiming) */
            int nx = k + 1;
            if (nx == 1 && !cfg.col_ignore_small) nx = 3;
            if (nx == 3 && !aimHeld) nx = 0;
            if (nx > 3) nx = 0;
            st.rayIdx = nx;
            if (k != 3) {
            bool centre = st.rayDist[0] < 1e8f;
            /* the floor ray drops from the full camera position: with level ground under it
             * (not far below the feet) the camera is still inside the play area, so what
             * blocked the centre ray is a rock, platform or post: ignored. No floor under
             * it, or one far below (past a cliff edge, behind a boundary wall), and the
             * camera is pulled in. */
            /* ray 1 runs from the pivot to the eye raised by tall_height: a tall wall (the
             * edge of the level) blocks it too, a rock, platform or post does not. The
             * camera is also pulled in when it would go below the player's feet (down a
             * cliff edge). Over a pit, above the feet, it keeps its distance. */
            /* pulled in only by the edge of the level: the obstacle is tall (ray 1, lifted
             * by tall_height, is blocked too) and the camera is no longer over the player's
             * ground (ray 2 drops from the camera: floor much higher, as behind a raised bank
             * or wall; or none / far lower, as outside a boundary wall). A big rock with level
             * ground behind it, or a platform edge over a pit (low, not tall), is ignored. */
            /* tall only when the lifted ray is blocked by the same obstacle: about as far as
             * the centre hit (a vertical wall), not by something farther behind */
            bool tall = st.rayDist[1] < 1e8f && st.rayDist[1] < st.rayDist[0] + 25.0f;
            float floorY = st.rayDist[2];
            bool level = floorY < 1e8f && fabsf(floorY - s_playerPos[1]) < cfg.col_low;
            bool overPit = floorY < 1e8f && floorY < s_playerPos[1] - cfg.col_low;   /* abyss below */
            bool edge = tall && ((!level && !overPit) || (centre && WallHides(ram, ox, oy, oz, ex2, ey2, ez2)));   /* or a wall with another room behind it */
            bool narrow = cfg.col_ignore_small && centre && !edge;
            { static ULONGLONG lt; ULONGLONG nt = GetTickCount64(); if (nt - lt > 3000) { lt = nt; api->Log("free_camera", "camera check: player (%.0f, %.0f, %.0f), floor under camera %.0f, centre %s, tall %s", s_playerPos[0], s_playerPos[1], s_playerPos[2], floorY, centre ? "hit" : "clear", tall ? "hit" : "clear"); } }
            bool nowHit = centre && !narrow;
            static int colLogs;
            if (nowHit && !st.colHit && colLogs++ < 60) { api->Log("free_camera", "collision: camera pulled in to %.0f of %.0f (tall at %.0f, floor under camera %.0f)", st.rayDist[0], camLen, st.rayDist[1], floorY); api->Log("free_camera", "  ray hit: %s", s_lastTri); }
            if (narrow && !st.colNarrow && colLogs++ < 60) api->Log("free_camera", "collision: obstacle inside the level ignored (floor under camera %.0f, feet %.0f, tall %d)", floorY, s_playerPos[1], (int)tall);
            st.colNarrow = narrow;
            st.colHit = nowHit;
            st.colDist = st.rayDist[0];
            }
        }
        float want = st.colHit ? st.colDist : 1e9f;
        if (want > camLen) want = camLen;
        LARGE_INTEGER nowK; QueryPerformanceCounter(&nowK);
        if (want < camLen - 0.01f) st.colClear = nowK.QuadPart;
        if (!st.colInit) st.colCur = want;
        else if (want < st.colCur) st.colCur += (want - st.colCur) * (1.0f - expf(-cfg.col_pull * dt));   /* in: quick, not a cut */
        else if (nowK.QuadPart - st.colClear > (LONGLONG)(cfg.col_hold * st.freq.QuadPart)) st.colCur += (want - st.colCur) * (1.0f - expf(-cfg.col_return * dt));
        st.colInit = true;
        if (st.colCur > camLen) st.colCur = camLen;
        float f = st.colCur / camLen;
        float dx = ex2 - ox, dy = ey2 - oy, dz = ez2 - oz;   /* full axis -> eye */
        ex2 = ox + dx * f; ey2 = oy + dy * f; ez2 = oz + dz * f;
        {   /* lift over a floor surface the centre ray crossed (smoothly in and out) */
            float want = 0.0f;
            if (GetTickCount64() < s_floorUntil) {
                float need = s_floorY + cfg.col_margin - ey2;
                if (need > 0.0f) want = need;
            }
            if (want > s_floorLiftCur) s_floorLiftCur = want;
            else s_floorLiftCur += (want - s_floorLiftCur) * (1.0f - expf(-cfg.col_return * dt));
            ey2 += s_floorLiftCur;
        }
        /* next ray, from the pivot to the full eye (sideways for the side rays) plus the margin */
        float ext = (camLen + cfg.col_margin) / camLen;
        float side = (st.rayIdx == 1) ? cfg.col_small_width : (st.rayIdx == 2) ? -cfg.col_small_width : 0.0f;
        float vx = dx * ext + rx_ * side, vy = dy * ext, vz = dz * ext + rz_ * side;
        float sx_ = ox, sy_ = oy, sz_ = oz;
        if (st.rayIdx == 1) {   /* tall-wall ray: the centre ray lifted by tall_height, end to end */
            sy_ = oy + cfg.col_tall;
            vx = dx * ext; vy = dy * ext; vz = dz * ext;
        }
        if (st.rayIdx == 2) {   /* floor ray: straight down from the full camera position */
            sx_ = exFull; sy_ = eyFull + 10.0f; sz_ = ezFull;
            vx = 0.0f; vy = -400.0f; vz = 0.0f;
        }
        st.eyeFullY = eyFull;
        if (st.rayIdx == 3) {
            /* aim ray: along the reticle line from the shoulder point it passes through
             * (not from the eye: the eye can sit against a wall, where a ray starting
             * there hits at once), as far as the subweapons reach */
            float ax = vdx, ay = vdy, az = vdz, al = sqrtf(ax * ax + ay * ay + az * az);
            if (al < 1e-3f) { ax = 0; ay = 0; az = 1; al = 1; }
            float len = cfg.sub_range;
            sx_ = ex2 + ax / al * (al * f); sy_ = ey2 + ay / al * (al * f); sz_ = ez2 + az / al * (al * f);
            vx = ax / al * len; vy = ay / al * len; vz = az / al * len;
        }
        st.rayPx = sx_; st.rayPy = sy_; st.rayPz = sz_;
        cv64_wrf(ram, ADDR_RAY_START + 0, sx_); cv64_wrf(ram, ADDR_RAY_START + 4, sy_); cv64_wrf(ram, ADDR_RAY_START + 8, sz_);
        cv64_wrf(ram, ADDR_RAY_VEC + 0, vx); cv64_wrf(ram, ADDR_RAY_VEC + 4, vy); cv64_wrf(ram, ADDR_RAY_VEC + 8, vz);
        cv64_wr32(ram, ADDR_RAY_ON, 1);
    } else {
        cv64_wr32(ram, ADDR_RAY_ON, 0);
        st.colInit = false;
    }
    tx = ex2 + vdx; ty = ey2 + vdy; tz = ez2 + vdz;     /* same direction from wherever the camera is */
    s_mmYaw = st.yaw;
    /* see-through character when the camera is close to him */
    {
        float d = sqrtf((ex2 - fax) * (ex2 - fax) + (ey2 - fay) * (ey2 - fay) + (ez2 - faz) * (ez2 - faz));
        /* where the camera would be without the wall: the fade only starts once the
         * collision brings it closer than that (the close aim camera stays solid) */
        float ux = exFull - fax, uy = eyFull - fay, uz = ezFull - faz;
        float dFull = sqrtf(ux * ux + uy * uy + uz * uz);
        float fs = cfg.fade_start < dFull - 3.0f ? cfg.fade_start : dFull - 3.0f;
        float fe = cfg.fade_end < fs - 2.0f ? cfg.fade_end : fs - 2.0f;
        float a = 255.0f;
        if (cfg.fade_enabled && d < fs && fs > fe) {
            float t = (fs - d) / (fs - fe);
            if (t > 1.0f) t = 1.0f;
            a = 255.0f + (cfg.fade_alpha - 255.0f) * t;
        }
        PlayerFade(ram, (int)lroundf(a));
        const float eyeD[3] = { ex2, ey2, ez2 }, plD[3] = { fax, fay, faz }; DoorSee(ram, eyeD, plD); s_doorCalled = true;
    }

    float* pos = (float*)(ExePtr(RVA_CAMPATCH_STATE) + ST_POSITION);
    pos[0] = ex2; pos[1] = ey2; pos[2] = ez2;
    if (s_camKick) { float q = (GetTickCount64() - s_camKick) * 0.001f; if (q > 0.35f) s_camKick = 0; else { float w = (1 - q / 0.35f); w *= w * 1.5f; ey2 += w * sinf(q * 75); ex2 += w * 0.7f * sinf(q * 61 + 1); } }   /* a heavy hit jolts the picture */
    cv64_wrf(ram, ADDR_HOOK_EYE + 0, ex2);
    cv64_wrf(ram, ADDR_HOOK_EYE + 4, ey2);
    cv64_wrf(ram, ADDR_HOOK_EYE + 8, ez2);
    cv64_wrf(ram, ADDR_HOOK_AT + 0, tx);
    cv64_wrf(ram, ADDR_HOOK_AT + 4, ty);
    cv64_wrf(ram, ADDR_HOOK_AT + 8, tz);
    cv64_wr32(ram, ADDR_HOOK_FLAG, 1);
    st.reticle = b > 0.6f;

    /* torso: lean up/down with the aim pitch while the aim is on */
    {
        uint32_t pdT = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        uint32_t rootT = cv64_addr_ok(pdT, 0x10) ? cv64_rd32(ram, pdT + PD_MODEL) : 0;
        bool lean = b <= 0.01f && st.sprint > 0.01f && cfg.run_lean != 0.0f;     /* the fast run bends the body forward */
        uint32_t bone = ((lean || cfg.torso_tilt && b > 0.01f) && cv64_addr_ok(rootT, 0x60)) ? FindTorsoBone(ram, rootT) : 0;
        if (bone) {
            float deg = (cfg.torso_neutral - st.pitch) * cfg.torso_scale;
            int axis = cfg.torso_axis;
            if (st.test_tilt != 0x7FFF) {   /* test: axis*1000 + deg + 500 */
                axis = st.test_tilt / 1000; deg = (float)(st.test_tilt % 1000 - 500);
            }
            if (deg > cfg.torso_max) deg = cfg.torso_max;
            if (deg < -cfg.torso_max) deg = -cfg.torso_max;
            deg *= b;
            if (lean) deg = (cfg.torso_scale < 0 ? cfg.run_lean : -cfg.run_lean) * st.sprint;
            cv64_wr16(ram, ADDR_TILT_DELTA, (uint16_t)(int16_t)lroundf(deg * 65536.0f / 360.0f));
            uint32_t want = bone + 0x4C + (uint32_t)axis * 2;
            if (cv64_rd32(ram, ADDR_TILT_PTR) != want) TorsoTiltOff(ram);
            cv64_wr32(ram, ADDR_TILT_PTR, want);
        } else {
            TorsoTiltOff(ram);
        }
    }

    /* whip length: the root matrix of the whip figure is scaled by its size.x, along
     * the whip; the hit follows the tip, so this is also the reach */
    if (cfg.whip_length != 1.0f) {
        uint32_t pdL = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        uint32_t rootL = cv64_addr_ok(pdL, 0x10) ? cv64_rd32(ram, pdL + PD_MODEL) : 0;
        uint32_t w = cv64_addr_ok(rootL, 0x60) ? FindWhipWork(ram, cv64_rdf(ram, rootL + 0x40), cv64_rdf(ram, rootL + 0x48)) : 0;
        if (w) {
            uint32_t r = w + 0xA8;
            float sy = cv64_rdf(ram, r + 0x5C);   /* untouched axis = original scale */
            if (sy > 0.0f && sy < 10.0f) cv64_wrf(ram, r + 0x58, sy * cfg.whip_length);
        }
    }

    /* while aiming the character faces where the camera looks, so B (left click) whips there */
    /* --- aim direction: the whip tip (measured: ~whip_reach ahead of the player, hit
     * sphere radius 45) should land on the point under the reticle. Find the point of
     * the screen-center ray at horizontal distance whip_reach from the player. --- */
    uint32_t aimModel = 0;
    int16_t aimFace16 = 0;
    if (aimHeld) {
        uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        aimModel = cv64_addr_ok(pd, 0x10) ? cv64_rd32(ram, pd + PD_MODEL) : 0;
        if (!cv64_addr_ok(aimModel, 0x60)) aimModel = 0;
        /* While walking, measure from the camera's tracked point (smooth, so the body does
         * not swing with the camera lag); while standing or whipping, from the real player. */
        LARGE_INTEGER nowa; QueryPerformanceCounter(&nowa);
        bool settled = nowa.QuadPart < st.whipUntil || !st.aimMoving;
        float plx = (aimModel && settled) ? cv64_rdf(ram, aimModel + 0x40) : ax;
        float plz = (aimModel && settled) ? cv64_rdf(ram, aimModel + 0x48) : az;
        float dx_ = tx - ex2, dz_ = tz - ez2;                       /* center ray, flat part */
        float ox = ex2 - plx, oz = ez2 - plz;
        float qa = dx_ * dx_ + dz_ * dz_, qb = 2.0f * (ox * dx_ + oz * dz_), qc = ox * ox + oz * oz - (cfg.whip_reach * cfg.whip_length) * (cfg.whip_reach * cfg.whip_length);
        float disc = qb * qb - 4.0f * qa * qc;
        float hx, hz;
        if (qa > 1e-4f && disc >= 0.0f) {
            float tt = (-qb + sqrtf(disc)) / (2.0f * qa);
            hx = ex2 + dx_ * tt; hz = ez2 + dz_ * tt;
        } else {                                                    /* fall back: straight ahead of the camera */
            hx = plx - sinf(st.yaw * DEG) * cfg.whip_reach * cfg.whip_length; hz = plz - cosf(st.yaw * DEG) * cfg.whip_reach * cfg.whip_length;
        }
        float face = WrapDeg(atan2f(hx - plx, hz - plz) / DEG - 90.0f);   /* player_ang convention */
        aimFace16 = (int16_t)lroundf(face * 65536.0f / 360.0f);
        st.aimFace16 = aimFace16; st.aimModel = aimModel;
        /* hit-only adjustment: used when the drawn whip is not tilted (with the whip
         * tilted, its collider follows the tip and already rises/falls) */
        if (cfg.whip_follow_pitch && !cfg.whip_tilt && aimModel) {
            uint32_t e = FindWhipCollider(ram, aimModel);
            float rdx = tx - ex2, rdy = ty - ey2, rdz = tz - ez2;
            float hl = sqrtf(rdx * rdx + rdz * rdz);
            float k = hl > 1e-3f ? rdy / hl : 0.0f;               /* slope of the reticle ray */
            if (k > 1.7f) k = 1.7f; if (k < -1.7f) k = -1.7f;
            float mdir = (aimFace16 * 360.0f / 65536.0f + 90.0f) * DEG;
            cv64_wrf(ram, ADDR_WHIP + 8,  cv64_rdf(ram, aimModel + 0x40));
            cv64_wrf(ram, ADDR_WHIP + 12, cv64_rdf(ram, aimModel + 0x48));
            cv64_wrf(ram, ADDR_WHIP + 16, sinf(mdir));
            cv64_wrf(ram, ADDR_WHIP + 20, cosf(mdir));
            cv64_wrf(ram, ADDR_WHIP + 24, k);
            cv64_wr32(ram, ADDR_WHIP + 4, e);
            cv64_wr32(ram, ADDR_WHIP, e ? 1 : 0);
        }
        else cv64_wr32(ram, ADDR_WHIP, 0);
        if (cfg.whip_follow_pitch && cfg.whip_tilt && aimModel) {
            /* the drawn whip follows the same slope as the hit */
            float rdx = tx - ex2, rdy = ty - ey2, rdz = tz - ez2;
            float hl = sqrtf(rdx * rdx + rdz * rdz);
            float k = hl > 1e-3f ? rdy / hl : 0.0f;
            float kmax = tanf(cfg.whip_tilt_max * DEG);
            if (k > kmax) k = kmax; if (k < -kmax) k = -kmax;
            uint32_t w = FindWhipWork(ram, cv64_rdf(ram, aimModel + 0x40), cv64_rdf(ram, aimModel + 0x48));
            if (w) {
                float vx = cv64_rdf(ram, w + 0x54), vz = cv64_rdf(ram, w + 0x5C);
                float h = sqrtf(vx * vx + vz * vz);
                if (h > 1e-3f) cv64_wrf(ram, w + 0x58, h * k * cfg.whip_tilt_scale);
            }
        }

    } else {
        st.aimModel = 0; st.aimFlip = false;
        cv64_wr32(ram, ADDR_WHIP, 0);
    }
    s_playerValid = aimModel != 0;
    {   /* player position every frame (the camera collision needs the feet height even
         * when not aiming): the aim model, else playerData's model */
        uint32_t m = aimModel;
        if (!m) { uint32_t pdm = cv64_rd32(ram, 0x800D7AF8u); if (cv64_addr_ok(pdm, 0x10)) m = cv64_rd32(ram, pdm + 0x0C); }
        if (cv64_addr_ok(m, 0x50)) { s_playerPos[0] = cv64_rdf(ram, m + 0x40); s_playerPos[1] = cv64_rdf(ram, m + 0x44); s_playerPos[2] = cv64_rdf(ram, m + 0x48); }
    }
    CarrieOrbAim(ram, aimHeld && aimModel != 0, ex2, ey2, ez2, tx - ex2, ty - ey2, tz - ez2);
    SubweaponAim(ram, aimHeld && aimModel != 0, ex2, ey2, ez2, tx - ex2, ty - ey2, tz - ez2,
                 aimModel ? cv64_rdf(ram, aimModel + 0x44) : 0.0f);

    /* --- the right stick (also the mouse) must not also press C buttons (C-up = first
     * person). A C button whose own key or pad button is really held stays. --- */
    uint32_t v = PlainButtons(ram, *keys);
    if (cs.lock_free) v &= ~CV64_BTN_R;                /* R is the lock button here */
    v = LockAttack(ram, v, aimHeld);
    v = OrbUpdate(ram, v);

    /* subweapon buffer: the game ignores C-down while the previous throw is still on;
     * a tap then is kept and pulsed (2 polls on, 2 off) until the throw starts */
    s_holyBlocked = aimHeld && cfg.block_holy_aim && (int16_t)cv64_rd16(ram, 0x80389C42) == 2;
    if (cfg.sub_buffer) {
        static bool prevC; static LONGLONG bufUntil; static unsigned pulse;
        /* holy water is not thrown in the aim camera: a press made there is dropped, not
         * kept, and the button has to be let go before it counts again after the aim */
        static bool needRelease;
        bool c = (v & CV64_BTN_D_C) != 0;
        if (s_holyBlocked) { bufUntil = 0; if (c) needRelease = true; }
        if (!c) needRelease = false;
        if (needRelease) { v &= ~CV64_BTN_D_C; c = false; }
        LONGLONG now = GetTickCount64();
        uint32_t pdB = cv64_rd32(ram, 0x800D7AF8);
        bool throwing = cv64_addr_ok(pdB, 8) && (cv64_rd32(ram, pdB + 4) & 0x2000);
        if (c && !prevC) { bufUntil = now + (LONGLONG)cfg.sub_buffer_ms; pulse = 0; }
        prevC = c;
        static bool prevThrow;
        if (throwing && !prevThrow) bufUntil = 0;          /* a new throw has started */
        prevThrow = throwing;
        if (now < bufUntil) {
            if ((pulse++ & 3) < 2) v |= CV64_BTN_D_C; else v &= ~CV64_BTN_D_C;
        }
    }

    int rawSX = cv64_keys_get_x(v), rawSY = cv64_keys_get_y(v);   /* before the whip stop zeroes it */
    if (aimHeld) {
        /* whip: on B press, stop for a moment and turn fully to the aim before the swing */
        bool bEdge = (v & CV64_BTN_B) && !(st.prevButtons & CV64_BTN_B);
        LARGE_INTEGER nowc; QueryPerformanceCounter(&nowc);
        if (bEdge) st.whipUntil = nowc.QuadPart + (LONGLONG)((s_char == 1 ? cfg.carrie_shot_lock_ms : cfg.whip_lock_ms) * 0.001f * st.freq.QuadPart);
        bool whipping = nowc.QuadPart < st.whipUntil;
        float lmag = sqrtf((float)(cv64_keys_get_x(v) * cv64_keys_get_x(v) + cv64_keys_get_y(v) * cv64_keys_get_y(v))) / 80.0f;
        bool moving = !cfg.aim_freeze_movement && !whipping && lmag > cfg.stick_deadzone;
        if (cfg.aim_freeze_movement || whipping) v = cv64_keys_set_xy(v, 0, 0);
        else if (moving) {
            int mx = (int)lroundf(cv64_keys_get_x(v) * cfg.aim_move_speed);
            int my = (int)lroundf(cv64_keys_get_y(v) * cfg.aim_move_speed);
            v = cv64_keys_set_xy(v, mx, my);
        }
        st.aimMoving = moving;
        {
            /* body and control angle face the aim point (the game moves along the stick
             * independently of the facing, so this strafes while walking) */
            float face = aimFace16 * 360.0f / 65536.0f;
            /* moving any way but forward: the game would play its turn-around to face the
             * stick (its root-bone rotation shows even with the drawn yaw pinned). So the
             * game is told the player already faces the movement: it just walks, with no
             * turn at all; only the drawn body is turned to the aim (camera stub pin). */
            int sxm = cv64_keys_get_x(v), sym = cv64_keys_get_y(v);
            float mm = sqrtf((float)(sxm * sxm + sym * sym));
            st.aimFlip = cfg.aim_no_turn && moving && mm > 8.0f && (float)sym < 0.6f * mm;
            if (st.aimFlip && cfg.aim_no_turn == 2) {
                float nx = sxm / mm, ny = sym / mm, cy = st.yaw * DEG;
                float mx = cosf(cy) * nx - sinf(cy) * ny;       /* camera right * x + forward * y */
                float mz = -sinf(cy) * nx - cosf(cy) * ny;
                face = WrapDeg(atan2f(mx, mz) / DEG - 90.0f);
            }
            st.flipFace16 = (int16_t)lroundf(face * 65536.0f / 360.0f);
            cv64_wr16(ram, ADDR_PLAYER_ANGLE, (uint16_t)st.flipFace16);
            {   /* the drawn body follows this vector: keep it on the aim */
                float af = aimFace16 * 360.0f / 65536.0f;
                float vf = (st.aimFlip && cfg.aim_no_turn == 2) ? face : af;
                cv64_wrf(ram, ADDR_PLAYER_ANGLE_X, cosf(vf * DEG));
                cv64_wrf(ram, ADDR_PLAYER_ANGLE_Z, -sinf(vf * DEG));
            }
        }
        /* the body always looks at the aim, also while walking (strafe); while flipped the
         * game's yaw stays on the movement and only the camera stub turns the drawn body */
        if (aimModel) cv64_wr16(ram, aimModel + MODEL_YAW, (uint16_t)((st.aimFlip && cfg.aim_no_turn == 2) ? st.flipFace16 : aimFace16));
    }

    /* --- no jump while aiming; A + stick to the side or back = dodge: the game's own
     * lock-on hop (R + A with a direction) for the animation, the movement and the wall
     * collision, with the height pinned to the ground by the camera stub, so it does not
     * leave the floor. The "Normal View" text R would show is hidden. --- */
    {
        LARGE_INTEGER nowd; QueryPerformanceCounter(&nowd);
        bool rawA = (v & CV64_BTN_A) != 0;
        bool aEdge = rawA && !st.prevRawA;
        st.prevRawA = rawA;
        if (aimHeld || st.dodgeStart) v &= ~CV64_BTN_A;
        if (aimHeld) v &= ~(CV64_BTN_R | CV64_BTN_R_C | CV64_BTN_L_C | CV64_BTN_U_C);   /* C-down = subweapon stays */
        /* the game's lock-on stance (R held): it walks sideways and backwards without turning */
        if (aimHeld && cfg.aim_no_turn == 3) v |= CV64_BTN_R;
        uint32_t pdD = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        uint32_t rootD = cv64_addr_ok(pdD, 0x10) ? cv64_rd32(ram, pdD + PD_MODEL) : 0;
        if (!cv64_addr_ok(rootD, 0x60)) st.dodgeStart = 0;
        else {
            if (aimHeld && cfg.aim_dodge && aEdge && !st.dodgeStart) {
                int sxv = rawSX, syv = rawSY;
                float m = sqrtf((float)(sxv * sxv + syv * syv));
                if (m > 0.4f * 80.0f && (float)syv < 0.4f * m) {   /* side or back, not forward */
                    st.dodgeX = (int)lroundf(sxv * 80.0f / m); st.dodgeY = (int)lroundf(syv * 80.0f / m);
                    st.dodgeY0 = cv64_rdf(ram, rootD + 0x44);
                    st.dodgeStart = nowd.QuadPart; st.dodgeFire = 0; st.dodgeHopped = false; st.dodgePulse = 0;
                    st.whipUntil = 0;                                /* a dodge cancels the whip stop */
                    api->Log("free_camera", "dodge start stick=(%d,%d) state=%04X", sxv, syv, cv64_rd16(ram, 0x803427A8u));
                    st.dodgeCamHold = nowd.QuadPart + st.freq.QuadPart * 9 / 10;
                }
            }
            float ms = st.dodgeStart ? (float)(nowd.QuadPart - st.dodgeStart) * 1000.0f / (float)st.freq.QuadPart : 0.0f;
            if (st.dodgeStart && ms > (cfg.dodge_ground ? cfg.dodge_ms : cfg.dodge_ms + 1100.0f)) { st.dodgeStart = 0; st.dodgeFire = 0; }
            uint32_t par = cv64_rd32(ram, pdD + 0x44);              /* playerParams* */
            bool parOk = cv64_addr_ok(par, 0x28);
            if (st.dodgeStart && cfg.dodge_ground) {
                /* dash: the game's own running movement (collision included) with the
                 * running speed raised for the dodge */
                if (parOk && !st.dashBoosted) {
                    st.dashJog = cv64_rdf(ram, par + 0x20); st.dashRun = cv64_rdf(ram, par + 0x24);
                    st.dashPar = par; st.dashBoosted = true;
                }
                if (st.dashBoosted) {
                    cv64_wrf(ram, st.dashPar + 0x20, st.dashJog * cfg.dodge_speed);
                    cv64_wrf(ram, st.dashPar + 0x24, st.dashRun * cfg.dodge_speed);
                }
                v = cv64_keys_set_xy(v, st.dodgeX, st.dodgeY);
                /* keep the pose of the moment the dodge started (a slide, not a run):
                 * restore the animation state, paused, every frame */
                if (!st.animSaved) {
                    for (int i = 0; i < 11; ++i) st.animSave[i] = cv64_rd32(ram, pdD + 0x14 + i * 4);
                    st.animSaved = true;
                }
                for (int i = 0; i < 11; ++i) cv64_wr32(ram, pdD + 0x14 + i * 4, st.animSave[i]);
                ram[(pdD + 0x14) & 0x7FFFFF ^ 3] |= 0x08;           /* ANIM_INFO_FLAG_PAUSE */
            } else if (st.dodgeStart) {
                /* the game's hop only comes out of the lock-on stance: while running,
                 * R + A is a normal jump. So first hold R with the stick released until
                 * the player has left the moving state, then direction + A. */
                v |= CV64_BTN_R;
                const uint32_t po = 0x803427A0u;                   /* Reinhardt's object */
                bool poOk = cv64_rd32(ram, po + 0x10) == 0x800233DCu;
                int fn0 = poOk ? (cv64_rd16(ram, po + 8) & 0xFF) : 1;
                /* The game's jump start (0x8002B504) turns the jump into the dodge hop when
                 * the player is nearly standing (speed below the jog speed) and the stick
                 * points to the side or back. So no stop first: the speed is zeroed right as
                 * A goes in, from walking, running or the combat stance; A is pulsed until
                 * the hop starts (it is ignored while a whip swing ends). No R needed. */
                if (cfg.dodge_force && poOk) {
                    float ms2 = ms;
                    v &= ~CV64_BTN_R;
                    v = cv64_keys_set_xy(v, st.dodgeX, st.dodgeY);
                    if (fn0 == 3 && !st.dodgeHopped) { st.dodgeHopped = true; st.dodgeFire = nowd.QuadPart;
                        api->Log("free_camera", "dodge hop after %.0f ms (flags %08X)", ms2, cv64_rd32(ram, pdD + 0x48)); }
                    if (!st.dodgeHopped) {
                        if (fn0 != 3) { cv64_wrf(ram, pdD + 0x74, 0.0f); cv64_wrf(ram, pdD + 0x7C, 0.0f); }
                        if ((st.dodgePulse++ & 1) == 0) v |= CV64_BTN_A;
                        if (ms2 > 700.0f) { st.dodgeStart = 0; st.dodgeFire = 0; api->Log("free_camera", "dodge gave up, state %d", fn0); }
                    } else {
                        float fms = (float)(nowd.QuadPart - st.dodgeFire) * 1000.0f / (float)st.freq.QuadPart;
                        if (fn0 != 3 || fms > 900.0f) { st.dodgeStart = 0; st.dodgeFire = 0; }
                    }
                    st.textHideUntil = 0;
                } else {
                /* wait for the standing stance (an attack or a run must end first) */
                if (!st.dodgeFire) {
                    v = cv64_keys_set_xy(v, 0, 0);
                    bool ready = (fn0 == 1 && ms >= 50.0f) || ms > 650.0f;
                    if (ready) { st.dodgeFire = nowd.QuadPart; st.dodgeHopped = false;
                        api->Log("free_camera", "dodge fire after %.0f ms state=%04X", ms, cv64_rd16(ram, po + 8)); }
                }
                if (st.dodgeFire) {
                    float fms = (float)(nowd.QuadPart - st.dodgeFire) * 1000.0f / (float)st.freq.QuadPart;
                    v = cv64_keys_set_xy(v, st.dodgeX, st.dodgeY);
                    if (fn0 == 3) st.dodgeHopped = true;
                    if (!st.dodgeHopped && fms < 250.0f) v |= CV64_BTN_A;   /* the hop, until it starts */
                    if (fms > cfg.dodge_ms + (st.dodgeHopped ? 0.0f : 150.0f)) { st.dodgeStart = 0; st.dodgeFire = 0; }
                }
                st.textHideUntil = nowd.QuadPart + st.freq.QuadPart * 2;
                }
            }
            if (!st.dodgeStart && st.animSaved) {
                for (int i = 0; i < 11; ++i) cv64_wr32(ram, pdD + 0x14 + i * 4, st.animSave[i]);
                st.animSaved = false;
                cv64_wrf(ram, pdD + 0x74, 0.0f);                     /* stop: no momentum after the dodge */
                cv64_wrf(ram, pdD + 0x7C, 0.0f);
                st.dodgeStopFrames = 4;
            }
            if (!st.dodgeStart && st.dodgeStopFrames > 0) {
                --st.dodgeStopFrames;
                cv64_wrf(ram, pdD + 0x74, 0.0f); cv64_wrf(ram, pdD + 0x7C, 0.0f);
                if (cv64_keys_get_x(v) == 0 && cv64_keys_get_y(v) == 0) {}
            }
            SprintUpdate(ram, pdD, rawSX, rawSY, dt, aimHeld);
            cv64_wr32(ram, ADDR_HOOK_EYE + 0x90, 0);
        }
        /* hide the camera mode text ("Normal View") the R press brings up */
        uint32_t txt = cv64_rd32(ram, data + 0x14);
        { static int logged; if (logged < 3 && cv64_addr_ok(txt, 4)) { ++logged; api->Log("free_camera", "mode text %08X type=%04X flags=%04X", txt, cv64_rd16(ram, txt), cv64_rd16(ram, txt + 2)); } }
        if (cv64_addr_ok(txt, 4)) {
            uint16_t ty = cv64_rd16(ram, txt);
            if (cfg.hide_view_text || aimHeld || nowd.QuadPart < st.textHideUntil) { if (!(ty & 0x8000)) { cv64_wr16(ram, txt, ty | 0x8000); st.textHidden = txt; } }
            else st.textHidden = 0;   /* never un-hide: the game hides it itself when its timer ends */
        }
    }
    /* --- walking back while aiming: the game would play its turn-around (the body is held
     * facing the aim). Instead the slow WALK animation is played backwards, sped up to
     * the normal aim movement speed.
     * The game has two locomotion animations (measured on Reinhardt): a walk with 11
     * keyframes, played with the stick tilted below ~35% and at every movement start,
     * and a run with 10. animation_info is at playerData+0x14 (flags, speed, keyframe
     * 0x17, interp frame 0x18, interp length 0x19, data pointers 0x1C/0x20). Every
     * locomotion animation seen is learned (pointers and per-keyframe lengths). --- */
    {
        uint32_t pdA = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        auto B = [&](uint32_t a) -> uint8_t& { return ram[(a & 0x7FFFFF) ^ 3]; };
        int sxa = cv64_keys_get_x(v), sya = cv64_keys_get_y(v);
        float ma = sqrtf((float)(sxa * sxa + sya * sya));
        LARGE_INTEGER nowRw; QueryPerformanceCounter(&nowRw);
        /* any direction but forward: the game would turn the body (its turn animations
         * rotate the root bone, so the yaw pin alone cannot hold the facing) */
        bool back = aimHeld && cfg.aim_reverse_walk && ma > 20.0f && (float)sya < 0.6f * ma && !st.dodgeStart
                    && nowRw.QuadPart >= st.whipUntil;
        bool backward = (float)sya < -0.3f * ma;   /* back or back-diagonal: reversed walk; sideways: forward walk */
        static const uint8_t WALK_IS[11] = { 3, 4, 2, 5, 3, 5, 2, 3, 6, 3, 4 };
        if (cv64_addr_ok(pdA, 0x30)) {
            uint32_t rot = cv64_rd32(ram, pdA + 0x20);
            uint8_t kf = B(pdA + 0x17), is = B(pdA + 0x19);
            /* learn: any frame the player is moving under the game's own animation */
            if (!st.revOn && ma > 8.0f && cv64_addr_ok(rot, 4) && kf < 32 && is > 0) {
                int k = 0;
                while (k < 4 && st.loco[k].rot && st.loco[k].rot != rot) ++k;
                if (k == 4) { k = st.locoNext; st.locoNext = (st.locoNext + 1) & 3; st.loco[k] = {}; }
                LocoAnim& a = st.loco[k];
                if (!a.rot) { a.rot = rot; for (int w = 0; w < 5; ++w) a.tpl[w] = cv64_rd32(ram, pdA + 0x14 + w * 4); }
                a.is[kf] = is; a.seen |= 1u << kf; if (kf + 1 > a.n) a.n = kf + 1;
            }
            /* the walk: an animation whose seen keyframes match the measured walk timing,
             * starting with the 3,4,2 that the run (2,3,2) does not have */
            LocoAnim* walk = nullptr;
            for (int k = 0; k < 4 && !walk; ++k) {
                LocoAnim& a = st.loco[k];
                if (!a.rot || (a.seen & 7) != 7 || a.n > 11) continue;
                bool ok = true;
                for (int q = 0; q < 11; ++q) if ((a.seen >> q & 1) && a.is[q] != WALK_IS[q]) ok = false;
                if (ok) walk = &a;
            }
            if (walk && !st.walkLogged) { st.walkLogged = true; api->Log("free_camera", "walk animation found (%08X)", walk->rot); }
            if (back && walk) {
                /* optional backpedal speed limit (1 = same speed as walking forward in the aim) */
                float lim = cfg.aim_back_speed * 80.0f;
                if (backward && lim < 79.0f && ma > lim) { float k = lim / ma; v = cv64_keys_set_xy(v, (int)lroundf(sxa * k), (int)lroundf(sya * k)); }
                /* time-driven (the game's animation clock is held paused): the walk plays at
                 * 30 ticks/s at walking speed; sped up so the steps keep up with the movement */
                int total = 0; for (int q = 0; q < 11; ++q) total += WALK_IS[q];
                LARGE_INTEGER qn; QueryPerformanceCounter(&qn);
                if (!st.revOn) { st.revOn = true; st.revT0 = qn.QuadPart; }
                double el = (double)(qn.QuadPart - st.revT0) / (double)st.freq.QuadPart;
                int tick = (int)(el * 30.0 * cfg.aim_back_anim) % total;
                int pos = (backward && cfg.aim_back_reverse) ? total - 1 - tick : tick, wk = 0;
                while (wk < 10 && pos >= WALK_IS[wk]) { pos -= WALK_IS[wk]; ++wk; }
                for (int w = 0; w < 5; ++w) cv64_wr32(ram, pdA + 0x14 + w * 4, walk->tpl[w]);
                B(pdA + 0x14) = (uint8_t)((B(pdA + 0x14) & ~0x10) | 0x09);   /* looping, paused, no mirror */
                B(pdA + 0x17) = (uint8_t)wk; B(pdA + 0x18) = (uint8_t)pos; B(pdA + 0x19) = WALK_IS[wk];
            } else if (st.revOn) {
                st.revOn = false;
                B(pdA + 0x14) &= ~0x08;                       /* let the game run its animation again */
            }
        }
    }
    /* the body keeps facing the aim also inside the game's frame (no turn while walking back) */
    if (aimHeld && aimModel) {
        cv64_wr16(ram, ADDR_HOOK_EYE + 0x98, (uint16_t)((st.aimFlip && cfg.aim_no_turn == 2) ? st.flipFace16 : aimFace16)); cv64_wr32(ram, ADDR_HOOK_EYE + 0x9C, aimModel);
        /* while flipped the game's own yaw is the movement; only the drawing faces the aim */
        uint32_t pdY = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA);
        if (st.aimFlip && cfg.aim_no_turn == 1 && cv64_addr_ok(pdY, 0x70)) {
            /* keep facing the aim and cancel the backward twist the game adds (pd+0x66) */
            cv64_wr16(ram, pdY + 0x66, 0);
            cv64_wr32(ram, ADDR_HOOK_EYE + 0xA0, pdY + 0x66);
            cv64_wr32(ram, ADDR_HOOK_EYE + 0xC0, 0);
        } else if (st.aimFlip && cfg.aim_no_turn == 2 && cv64_addr_ok(pdY, 0x70)) {
            cv64_wr32(ram, ADDR_HOOK_EYE + 0xA0, 0);
            static int hipAxis = -1;
            if (hipAxis < 0) { char ev[8] = ""; hipAxis = GetEnvironmentVariableA("CV64_HIPAXIS", ev, sizeof(ev)) ? atoi(ev) : 1; }
            int sign = hipAxis >= 3 ? -1 : 1;
            int16_t d = (int16_t)(sign * (int16_t)(aimFace16 - st.flipFace16));
            cv64_wr16(ram, ADDR_HOOK_EYE + 0xC4, (uint16_t)d);
            uint32_t hip = FindTorsoBone(ram, aimModel);
            for (int k = 0; k < 12 && cv64_addr_ok(hip, 0x60) && cv64_rd32(ram, hip + 0x10) != aimModel; ++k) hip = cv64_rd32(ram, hip + 0x10);
            if (cv64_addr_ok(hip, 0x60) && cv64_rd32(ram, hip + 0x10) == aimModel) {
                static uint32_t loggedHip;
                if (hip != loggedHip) { loggedHip = hip; api->Log("free_camera", "hip bone %08X type %04X", hip, cv64_rd16(ram, hip)); }
                cv64_wr32(ram, ADDR_HOOK_EYE + 0xC0, hip + 0x4C + (uint32_t)(hipAxis % 3) * 2);
            } else cv64_wr32(ram, ADDR_HOOK_EYE + 0xC0, 0);
        } else { cv64_wr32(ram, ADDR_HOOK_EYE + 0xA0, 0); cv64_wr32(ram, ADDR_HOOK_EYE + 0xC0, 0); }
    } else { cv64_wr32(ram, ADDR_HOOK_EYE + 0x9C, 0); cv64_wr32(ram, ADDR_HOOK_EYE + 0xA0, 0); cv64_wr32(ram, ADDR_HOOK_EYE + 0xC0, 0); }
    st.prevButtons = v;

    /* --- movement relative to OUR camera ---
     * The game turns the stick into a world direction using its own camera
     * (cameraMgr eye/look-at), read after this input poll. Measured: if we put
     * the game's camera where ours is, the player follows our view (median error
     * under 1 degree), and the game camera keeps that position between frames.
     * So no stick rotation is needed, and the game's culling now sees our view too. */
    if (cfg.camera_relative) {
        cv64_wrf(ram, data + CAMDATA_EYE + 0, nx);
        cv64_wrf(ram, data + CAMDATA_EYE + 4, ny);
        cv64_wrf(ram, data + CAMDATA_EYE + 8, nz);
    }

    /* analog response: deadzone and the point where full speed is reached */
    float lx = (float)cv64_keys_get_x(v), ly = (float)cv64_keys_get_y(v);
    float mag = sqrtf(lx * lx + ly * ly) / 80.0f;
    if (mag > 0.0f) {
        float outMag;
        if (mag < cfg.stick_deadzone) outMag = 0.0f;
        else {
            outMag = (mag - cfg.stick_deadzone) / (cfg.full_speed_at - cfg.stick_deadzone);
            if (outMag > 1.0f) outMag = 1.0f;
        }
        float ux = lx / (mag * 80.0f), uy = ly / (mag * 80.0f);
        v = cv64_keys_set_xy(v, (int)lroundf(ux * outMag * 80.0f), (int)lroundf(uy * outMag * 80.0f));
    }
    /* holy water can only be thrown without the shoulder aim */
    if (aimHeld && cfg.block_holy_aim && (int16_t)cv64_rd16(ram, 0x80389C42) == 2) v &= ~CV64_BTN_D_C;
    *keys = v;

    if (cfg.debug_movement && (lx != 0.0f || ly != 0.0f) && (st.debug_count++ % 15) == 0) {
        float mvx = ax - st.prev_ax, mvz = az - st.prev_az;
        float moved = sqrtf(mvx * mvx + mvz * mvz);
        api->Log("free_camera", "MOVE stick=(%d,%d) yaw=%.1f gameYawBefore=%.1f movedDir=%.1f moved=%.2f",
                 cv64_keys_get_x(v), cv64_keys_get_y(v), st.yaw, gameYaw,
                 moved > 0.01f ? atan2f(mvx, mvz) / DEG : 999.0f, moved);
    }
    st.prev_ax = ax; st.prev_az = az;

    if ((st.frames % 600) == 1)
        api->Log("free_camera", "yaw %.1f (game %.1f) pitch %.1f dist %.0f mouse=%d", st.yaw, gameYaw, st.pitch, dist, (int)mouseCaptured);
}

#include "ledge.h"
static int ledge_on() { return ledge.on; }

extern "C" __declspec(dllexport) int CV64Mod_Init(const CV64ModAPI* a, const char* dir) {
    api = a;
    if (a->api_version < CV64_MOD_API_VERSION) return 0;
    if (!a->exe_is_known_build) {
        a->Log("free_camera", "CV64_Recomp.exe build %08X is not the one this mod was made for; not enabling", a->exe_timestamp);
        return 0;
    }
    char ini[MAX_PATH];
    snprintf(ini, sizeof(ini), "%s\\mod.ini", dir);
    cfg.stick_speed     = IniF(ini, "Camera", "stick_speed", 180.0f);
    cfg.mouse_speed     = IniF(ini, "Camera", "mouse_speed", 0.6f);
    cfg.dpad_speed      = IniF(ini, "Camera", "dpad_speed", 120.0f);
    cfg.invert_x        = IniI(ini, "Camera", "invert_x", 0);
    cfg.invert_y        = IniI(ini, "Camera", "invert_y", 0);
    cfg.mouse_invert_y  = IniI(ini, "Camera", "mouse_invert_y", 0);
    cfg.pitch_min       = IniF(ini, "Camera", "pitch_min", -20.0f);
    cfg.pitch_max       = IniF(ini, "Camera", "pitch_max", 70.0f);
    cfg.dpad_rotates    = IniI(ini, "Camera", "dpad_rotates", 1);
    cfg.strip_c_from_stick = IniI(ini, "Camera", "right_stick_no_c_buttons", 1);
    cfg.keep_fixed = IniI(ini, "Camera", "keep_fixed_cameras", 1);
    cfg.fixed_return = IniF(ini, "Camera", "fixed_return_seconds", 2.5f);
    cfg.camera_relative = IniI(ini, "Movement", "camera_relative", 1);
    cfg.full_speed_at   = IniF(ini, "Movement", "full_speed_at", 0.85f);
    cfg.stick_deadzone  = IniF(ini, "Movement", "deadzone", 0.08f);
    cfg.keep_fixed = GetPrivateProfileIntA("Camera", "keep_fixed_cameras", 1, ini);
    cfg.debug_movement  = IniI(ini, "Movement", "debug_log", 0);
    cfg.start_pitch_min = IniF(ini, "Camera", "start_pitch_min", 12.0f);
    cfg.aim_enabled     = IniI(ini, "Aim", "enabled", 1);
    { char h[MAX_PATH]; GetModuleFileNameA(nullptr, h, MAX_PATH); char* c = strrchr(h, '\\'); if (c) strcpy(c, "\\mods\\host.ini"); s_menuKeys = GetPrivateProfileIntA("Input", "menu_keys", 1, h); }
    cfg.aim_button      = IniI(ini, "Aim", "button_vk", VK_RBUTTON);
    cfg.aim_distance    = IniF(ini, "Aim", "distance", 0.23f);
    cfg.follow_player   = IniI(ini, "Camera", "follow_player", 1);
    cfg.follow_distance = IniF(ini, "Camera", "distance", 65.0f);
    cfg.follow_height   = IniF(ini, "Camera", "height", 10.0f);
    cfg.follow_height_smooth = IniF(ini, "Camera", "height_smooth", 10.0f);
    cfg.aim_shoulder    = IniF(ini, "Aim", "shoulder_offset", 5.0f);
    cfg.aim_height      = IniF(ini, "Aim", "height_offset", 6.0f);
    cfg.aim_pitch_min   = IniF(ini, "Aim", "pitch_min", -45.0f);
    cfg.aim_pitch_max   = IniF(ini, "Aim", "pitch_max", 60.0f);
    cfg.aim_blend_speed = IniF(ini, "Aim", "blend_speed", 9.0f);
    cfg.aim_freeze_movement = IniI(ini, "Aim", "freeze_movement", 0);
    cfg.reticle_size    = IniF(ini, "Aim", "reticle_size", 7.0f);
    cfg.reticle_style   = IniI(ini, "Aim", "reticle_style", 1);
    cfg.aim_reverse_walk = IniI(ini, "Aim", "reverse_walk", 0);
    cfg.aim_no_turn     = IniI(ini, "Aim", "no_turn", 1);
    cfg.hide_view_text  = IniI(ini, "Camera", "hide_view_text", 1);
    cfg.aim_back_speed  = IniF(ini, "Aim", "back_speed", 1.0f);
    cfg.aim_back_anim   = IniF(ini, "Aim", "back_anim_speed", 2.0f);
    cfg.aim_back_reverse = IniI(ini, "Aim", "back_reverse", 1);
    cfg.whip_reach      = IniF(ini, "Aim", "whip_reach", 43.0f);
    cfg.whip_length     = IniF(ini, "Aim", "whip_length", 1.5f);
    if (cfg.whip_length < 0.5f) cfg.whip_length = 0.5f; if (cfg.whip_length > 3.0f) cfg.whip_length = 3.0f;
    cfg.aim_dodge       = IniI(ini, "Aim", "dodge", 1);
    cfg.dodge_force     = IniI(ini, "Aim", "dodge_force", 1);
    cfg.aim_lock_wheel  = IniI(ini, "Aim", "lock_wheel", 1);
    cs.style = IniI(ini, "Camera", "style", 0) & 3; cs.key = IniI(ini, "Camera", "style_key", 'V'); strcpy(cs.ini, ini);
    cs.lock_free = IniI(ini, "LockOn", "enabled", 1) != 0; cs.lock_next = IniI(ini, "LockOn", "next_target", 0) != 0; cs.fight_free = IniI(ini, "LockOn", "free_in_fights", 1) != 0; cs.lock_side = IniF(ini, "LockOn", "side_angle", 11.0f);
    cs.lock_cam = IniF(ini, "LockOn", "camera_speed", 6.0f); cs.lock_reach = IniF(ini, "LockOn", "range", 420.0f); cs.mark_size = IniF(ini, "LockOn", "mark_size", 1.0f);
    cfg.aim_lock_key    = IniI(ini, "Aim", "lock_key", 'Q');
    cfg.aim_lock_range  = IniF(ini, "Aim", "lock_range", 900.0f);
    cfg.aim_lock_speed  = IniF(ini, "Aim", "lock_speed", 22.0f);
    cfg.cam_collision   = IniI(ini, "Collision", "enabled", 1);
    cfg.col_margin      = IniF(ini, "Collision", "margin", 6.0f);
    cfg.col_near        = IniF(ini, "Collision", "closest_view", 0.7f);
    cfg.col_min         = IniF(ini, "Collision", "min_distance", 4.0f);
    cfg.col_return      = IniF(ini, "Collision", "return_speed", 4.0f);
    cfg.col_ignore_small = IniI(ini, "Collision", "ignore_small", 1);
    cfg.col_small_width = IniF(ini, "Collision", "small_width", 12.0f);
    cfg.fade_enabled    = IniI(ini, "Collision", "fade_player", 1);
    cfg.fade_start      = IniF(ini, "Collision", "fade_start", 30.0f);
    cfg.fade_end        = IniF(ini, "Collision", "fade_end", 12.0f);
    cfg.fade_alpha      = IniF(ini, "Collision", "fade_alpha", 80.0f);
    cfg.fade_flags      = 0x0400;
    { char e[16]; if (GetEnvironmentVariableA("CV64_FADEFLAGS", e, sizeof(e))) cfg.fade_flags = (int)strtol(e, nullptr, 16); }
    if (cfg.fade_end >= cfg.fade_start) cfg.fade_end = cfg.fade_start - 1.0f;
    cfg.aim_lock_height = IniF(ini, "Aim", "lock_height", 10.0f);
    cfg.sub_aim         = IniI(ini, "Aim", "subweapon_aim", 1);
    cfg.sub_range       = IniF(ini, "Aim", "subweapon_range", 300.0f);
    cfg.holy_range      = IniF(ini, "Aim", "holy_water_range", 150.0f);
    cfg.sub_arc_range   = IniF(ini, "Aim", "axe_range", 160.0f);
    cfg.holy_base       = IniF(ini, "Aim", "holy_water_base_distance", 30.0f);
    cfg.holy_speed      = IniF(ini, "Aim", "holy_water_speed", 6.0f);
    cfg.holy_min_frames = IniF(ini, "Aim", "holy_water_min_frames", 8.0f);
    cfg.holy_max_frames = IniF(ini, "Aim", "holy_water_max_frames", 8.0f);
    cfg.holy_min_dist   = IniF(ini, "Aim", "holy_water_min_distance", 45.0f);
    cfg.holy_hand_start  = GetPrivateProfileIntA("Aim", "holy_water_from_hand", 1, ini);
    cfg.holy_hand_height = IniF(ini, "Aim", "holy_water_hand_height", 14.0f);
    cfg.holy_hand_side   = IniF(ini, "Aim", "holy_water_hand_side", 9.0f);
    cfg.holy_hand_fwd    = IniF(ini, "Aim", "holy_water_hand_forward", 3.0f);
    cfg.holy_scale       = IniF(ini, "Aim", "holy_water_scale", 2.5f);
    cfg.holy_straight_down  = GetPrivateProfileIntA("Aim", "holy_water_straight_down", 1, ini);
    cfg.holy_straight_speed = IniF(ini, "Aim", "holy_water_straight_speed", 7.0f);
    cfg.aim_knife = GetPrivateProfileIntA("Aim", "aim_knife", 1, ini);
    cfg.aim_axe   = GetPrivateProfileIntA("Aim", "aim_axe", 1, ini);
    cfg.aim_cross = GetPrivateProfileIntA("Aim", "aim_cross", 1, ini);
    cfg.aim_holy  = GetPrivateProfileIntA("Aim", "aim_holy_water", 0, ini);
    cfg.block_holy_aim = GetPrivateProfileIntA("Aim", "block_holy_water_in_aim", 1, ini);
    cfg.sub_keys       = GetPrivateProfileIntA("Aim", "subweapon_keys", 1, ini);
    { char t[MAX_PATH]; GetModuleFileNameA(nullptr, t, MAX_PATH); char* s = strrchr(t, '\\'); if (s) strcpy(s, "\\mods\\test_items\\mod.ini"); cfg.sub_all = GetPrivateProfileIntA("Mod", "Enabled", 0, t) ? 1 : GetPrivateProfileIntA("Aim", "subweapon_choice", 0, ini); cfg.sub_lose = GetPrivateProfileIntA("Aim", "subweapon_lost_at_zero", 1, ini) != 0; }   /* 0 the ones found, 1 all, 2 only the one carried (original); the cheat means all */
    cfg.special_enabled   = IniI(ini, "Special", "enabled", 1);
    {   char k[8] = ""; GetPrivateProfileStringA("Special", "key", "G", k, sizeof(k), ini);
        cfg.special_key = (k[0] >= 'a' && k[0] <= 'z') ? k[0] - 32 : (unsigned char)k[0]; if (!cfg.special_key) cfg.special_key = 'G'; }
    cfg.bar_enabled  = IniI(ini, "SpecialBar", "enabled", 1);
    cfg.bar_required = IniI(ini, "SpecialBar", "required", 1);
    cfg.bar_fill_s   = IniF(ini, "SpecialBar", "fill_seconds", 0.0f);
    cfg.bar_infinite = IniI(ini, "SpecialBar", "infinite", 0);
    cfg.special_still = IniI(ini, "Special", "only_when_still", 1);
    GetPrivateProfileStringA("Special", "landing_animation", "-1", cfg.special_land_list, sizeof(cfg.special_land_list), ini);
    cfg.special_land_anim = atoi(cfg.special_land_list);
    cfg.special_land_speed = IniF(ini, "Special", "landing_speed", 2.0f);
    { char ev[16]; if (GetEnvironmentVariableA("CV64_LANDANIM", ev, sizeof(ev))) { strcpy(cfg.special_land_list, ev); cfg.special_land_anim = atoi(ev); } }
    { char f[MAX_PATH]; GetPrivateProfileStringA("Special", "carrie_sound_wav", "especial_carrie.wav", f, sizeof(f), ini);
      if (f[0] && !(f[1] == ':' || f[0] == '\\')) snprintf(cfg.carrie_sound, sizeof(cfg.carrie_sound), "%s\\%s", dir, f);
      else snprintf(cfg.carrie_sound, sizeof(cfg.carrie_sound), "%s", f); }
    { char f[MAX_PATH]; GetPrivateProfileStringA("Special", "sound_wav", "especial.wav", f, sizeof(f), ini);
      if (f[0] && !(f[1] == ':' || f[0] == '\\')) snprintf(cfg.special_sound, sizeof(cfg.special_sound), "%s\\%s", dir, f);
      else snprintf(cfg.special_sound, sizeof(cfg.special_sound), "%s", f); }
    cfg.special_sound_burst = IniF(ini, "Special", "sound_burst_at", 4.5f);
    { char f[MAX_PATH]; GetPrivateProfileStringA("Special", "scream_wav", "grito.wav", f, sizeof(f), ini);
      if (f[0] && !(f[1] == ':' || f[0] == '\\')) snprintf(cfg.special_scream, sizeof(cfg.special_scream), "%s\\%s", dir, f);
      else snprintf(cfg.special_scream, sizeof(cfg.special_scream), "%s", f); }
    tut.enabled = IniI(ini, "Tutorial", "enabled", 1); snprintf(tut.file, sizeof tut.file, "%s\\tutorial_visto.ini", dir); tut.hold = IniF(ini, "Tutorial", "seconds", 6.0f);
    { char h[MAX_PATH]; snprintf(h, sizeof h, "%s\\..\\host.ini", dir); ledge.key = cfg.walk_key = GetPrivateProfileIntA("Keys", "walk_key", VK_LCONTROL, h); cfg.run_key = GetPrivateProfileIntA("Keys", "run_key", VK_SHIFT, h); } cfg.run_speed = IniF(ini, "Movement", "run_speed", 1.4f); cfg.run_lean = IniF(ini, "Movement", "run_lean", 14.0f); ledge.on = IniI(ini, "Movement", "walk_no_fall", 1); ledge.drop = IniF(ini, "Movement", "walk_drop", 16.0f); dcfg.on = IniI(ini, "Movement", "safe_descend", 1); dcfg.maxDrop = IniF(ini, "Movement", "descend_max", 100.0f); dcfg.hang = IniF(ini, "Movement", "descend_hang", 0.55f); { char e[16]; if (GetEnvironmentVariableA("CV64_DESCMAX", e, 16)) dcfg.maxDrop = (float)atof(e); }
    SecInit(dir, ini);
    kill.base = IniF(ini, "SpecialBar", "kill_percent", 5.0f) * 0.01f; kill.perLife = IniF(ini, "SpecialBar", "kill_per_life", 0.05f) * 0.01f; kill.lo = IniF(ini, "SpecialBar", "kill_min", 4.0f) * 0.01f; kill.hi = IniF(ini, "SpecialBar", "kill_max", 12.0f) * 0.01f; kill.boss = IniF(ini, "SpecialBar", "boss_percent", 60.0f) * 0.01f;
    tut.skip = IniI(ini, "Tutorial", "skip_key", VK_BACK);
    mm.enabled = IniI(ini, "MiniMap", "enabled", 1); mm.rotate = IniI(ini, "MiniMap", "rotate", 1); mm.key = IniI(ini, "MiniMap", "key", 77);
    mm.enemies = IniI(ini, "MiniMap", "enemies", 1); mm.items = IniI(ini, "MiniMap", "save_crystals", 1);
    mm.guide = IniI(ini, "MiniMap", "guide", 1); mm.guideText = IniI(ini, "MiniMap", "guide_text", 1);
    { char t[MAX_PATH]; snprintf(t, sizeof t, "%s\\..\\translation_ptbr\\mod.ini", dir); mm.pt = GetPrivateProfileIntA("Mod", "Enabled", 0, t) != 0; }
    mm.x = IniF(ini, "MiniMap", "x", 0.885f); mm.y = IniF(ini, "MiniMap", "y", 0.80f); mm.radius = IniF(ini, "MiniMap", "radius", 0.125f);
    mm.range = IniF(ini, "MiniMap", "range", 330.0f); mm.alpha = IniF(ini, "MiniMap", "alpha", 0.92f); if (mm.range < 50) mm.range = 50;
    cfg.look_smooth = IniF(ini, "Camera", "look_smooth", 45.0f); cfg.stick_curve = IniF(ini, "Camera", "stick_curve", 1.6f); cfg.follow_smooth = IniF(ini, "Camera", "follow_smooth", 16.0f);
    cfg.col_pull = IniF(ini, "Collision", "pull_speed", 22.0f); cfg.col_hold = IniF(ini, "Collision", "hold_seconds", 0.18f); cfg.swap_key = IniI(ini, "Aim", "shoulder_swap_button", 4);
    cfg.hudbar_enabled = IniI(ini, "HudBar", "enabled", 1);
    { char f[MAX_PATH]; GetPrivateProfileStringA("HudBar", "image", "barra_hud.png", f, sizeof(f), ini);
      if (f[0] && !(f[1] == ':' || f[0] == '\\')) snprintf(cfg.hudbar_png, sizeof(cfg.hudbar_png), "%s\\%s", dir, f);
      else snprintf(cfg.hudbar_png, sizeof(cfg.hudbar_png), "%s", f); }
    cfg.hudbar_x = IniF(ini, "HudBar", "x", 0.1485f); cfg.hudbar_y = IniF(ini, "HudBar", "y", 0.0562f);
    cfg.hudbar_scale = IniF(ini, "HudBar", "scale", 0.554f);
    { char b[128]; GetPrivateProfileStringA("HudBar", "life_rect", "15 51 637 79", b, sizeof(b), ini);
      sscanf(b, "%f %f %f %f", &cfg.hudbar_life[0], &cfg.hudbar_life[1], &cfg.hudbar_life[2], &cfg.hudbar_life[3]);
      GetPrivateProfileStringA("HudBar", "special_rect", "43 99 604 121", b, sizeof(b), ini);
      sscanf(b, "%f %f %f %f", &cfg.hudbar_spec[0], &cfg.hudbar_spec[1], &cfg.hudbar_spec[2], &cfg.hudbar_spec[3]); }
    cfg.bar_x = IniF(ini, "SpecialBar", "x", 0.362f); cfg.bar_y = IniF(ini, "SpecialBar", "y", 0.124f);
    cfg.bar_w = IniF(ini, "SpecialBar", "width", 0.112f); cfg.bar_h = IniF(ini, "SpecialBar", "height", 0.012f);
    cfg.special_orbit_s   = IniF(ini, "Special", "orbit_seconds", 3.2f);
    cfg.special_pose_in_s = IniF(ini, "Special", "pose_in_seconds", 3.2f);
    cfg.special_hold_s    = IniF(ini, "Special", "hold_seconds", 5.5f);
    cfg.special_charge_s  = IniF(ini, "Special", "charge_seconds", 1.3f);
    { char ev[16]; if (GetEnvironmentVariableA("CV64_CHARGE_S", ev, sizeof(ev))) cfg.special_charge_s = (float)atof(ev); }   /* test: hold the pose longer */
    cfg.special_burst_s   = IniF(ini, "Special", "burst_seconds", 0.15f);
    cfg.special_damage   = IniI(ini, "Special", "damage", 1);
    cfg.special_radius   = IniF(ini, "Special", "damage_radius", 1200.0f);
    { char e[16]; if (GetEnvironmentVariableA("CV64_DMGRADIUS", e, sizeof(e))) cfg.special_radius = (float)atof(e); }
    cfg.special_boss_hp  = IniI(ini, "Special", "boss_min_life", 60);
    cfg.special_boss_pct = IniF(ini, "Special", "boss_damage_percent", 35.0f) / 100.0f;
    cfg.special_boss_min = IniI(ini, "Special", "boss_damage_min", 40);
    cfg.special_out_s     = IniF(ini, "Special", "out_seconds", 0.4f);
    cfg.special_cam_dist  = IniF(ini, "Special", "camera_distance", 30.0f);
    cfg.special_cam_height= IniF(ini, "Special", "camera_height", 13.0f);
    cfg.special_look_height = IniF(ini, "Special", "look_height", 13.0f);
    cfg.special_lift      = IniF(ini, "Special", "lift", 24.0f);
    cfg.special_strain    = IniF(ini, "Special", "strain", 0.4f);
    cfg.special_dark      = GetPrivateProfileIntA("Special", "darken", 1, ini);
    cfg.special_hide_hud  = GetPrivateProfileIntA("Special", "hide_hud", 1, ini);
    cfg.special_map_hide_at = IniF(ini, "Special", "hide_map_at", 0.75f);
    cfg.special_clip_half = IniF(ini, "Special", "clip_half_depth", 16.0f);
    cfg.special_cross_single   = IniI(ini, "Special", "cross_single", 0);
    cfg.special_cross_piece_w  = IniF(ini, "Special", "cross_piece_width", 6.0f);
    cfg.special_cross_piece_len = IniF(ini, "Special", "cross_piece_length", 0.12f);
    cfg.special_cross_piece_roll = IniI(ini, "Special", "cross_piece_roll", 16384);
    cfg.special_cross_beam_wide = IniF(ini, "Special", "cross_beam_width", 0.34f);
    cfg.special_cross_beam_tall = IniF(ini, "Special", "cross_beam_height", 30.0f);
    cfg.special_cross_beam_low  = IniF(ini, "Special", "cross_beam_below", 15.0f);
    { char e[64]; if (GetEnvironmentVariableA("CV64_BEAM", e, sizeof(e))) sscanf(e, "%f,%f,%f", &cfg.special_cross_beam_wide, &cfg.special_cross_beam_tall, &cfg.special_cross_beam_low); }
    { char e[64]; if (GetEnvironmentVariableA("CV64_PIECE", e, sizeof(e))) sscanf(e, "%f,%f,%d", &cfg.special_cross_piece_w, &cfg.special_cross_piece_len, &cfg.special_cross_piece_roll); }
    cfg.special_acting = GetPrivateProfileIntA("Special", "acting", 1, ini);
    cfg.special_light = GetPrivateProfileIntA("Special", "fire_light", 1, ini);
    cfg.special_flames       = GetPrivateProfileIntA("Special", "flames", 1, ini);
    s_timingDirty = true;
    cfg.carrie_aspect = IniF(ini, "Special", "carrie_picture_aspect", 1.3333f); if (cfg.carrie_aspect < 0.5f) cfg.carrie_aspect = 1.3333f;
    cfg.special_cross             = GetPrivateProfileIntA("Special", "cross", 1, ini);
    cfg.special_cross_back        = IniF(ini, "Special", "cross_back", 14.0f);
    cfg.special_cross_bottom      = IniF(ini, "Special", "cross_bottom", -80.0f);
    cfg.special_cross_top         = IniF(ini, "Special", "cross_top", 150.0f);
    cfg.special_cross_arm         = IniF(ini, "Special", "cross_arm", 66.0f);
    cfg.special_cross_arm_height  = IniF(ini, "Special", "cross_arm_height", 64.0f);
    cfg.special_cross_step        = IniF(ini, "Special", "cross_step", 9.0f);
    cfg.special_cross_scale       = IniF(ini, "Special", "cross_scale", 7.5f);
    cfg.special_cross_cam_dist    = IniF(ini, "Special", "cross_camera_distance", 125.0f);
    cfg.special_cross_look_height = IniF(ini, "Special", "cross_look_height", 70.0f);
    cfg.special_cross_pull_delay  = IniF(ini, "Special", "cross_pull_delay", 0.6f);
    cfg.special_cross_pull_s      = IniF(ini, "Special", "cross_pull_seconds", 2.2f);
    cfg.special_cross_fov         = IniF(ini, "Special", "cross_fov", 80.0f);
    cfg.special_cross_energy      = GetPrivateProfileIntA("Special", "cross_energy", 0, ini);
    cfg.carrie_beam         = GetPrivateProfileIntA("Special", "carrie_beam", 1, ini);
    cfg.carrie_beam_n       = GetPrivateProfileIntA("Special", "carrie_beam_flames", 14, ini);
    cfg.carrie_beam_len     = IniF(ini, "Special", "carrie_beam_length", 80.0f);
    cfg.carrie_beam_start   = IniF(ini, "Special", "carrie_beam_start", 2.0f);
    cfg.carrie_beam_height  = IniF(ini, "Special", "carrie_beam_height", 13.0f);
    cfg.carrie_beam_side    = IniF(ini, "Special", "carrie_beam_side", 0.0f);
    cfg.carrie_beam_scale   = IniF(ini, "Special", "carrie_beam_scale", 2.2f);
    cfg.carrie_beam_thick   = IniF(ini, "Special", "carrie_beam_thickness", 2.6f);
    cfg.carrie_beam_grow    = IniF(ini, "Special", "carrie_beam_grow_seconds", 0.45f);
    cfg.carrie_beam_roll    = GetPrivateProfileIntA("Special", "carrie_beam_roll", 16384, ini);
    cfg.carrie_cam_side     = IniF(ini, "Special", "carrie_camera_side", 90.0f);
    cfg.carrie_cam_dist     = IniF(ini, "Special", "carrie_camera_distance", 70.0f);
    cfg.carrie_look_shift   = IniF(ini, "Special", "carrie_look_shift", 32.0f);
    cfg.carrie_pull_s       = IniF(ini, "Special", "carrie_pull_seconds", 0.9f);
    cfg.carrie_fov          = IniF(ini, "Special", "carrie_fov", 60.0f);
    cfg.carrie_glow_scale   = IniF(ini, "Special", "carrie_glow_scale", 0.7f);
    { char ev[16]; if (GetEnvironmentVariableA("CV64_GLOW", ev, sizeof(ev))) cfg.carrie_glow_scale = (float)atof(ev); }
    cfg.carrie_glow_height  = IniF(ini, "Special", "carrie_glow_height", 9.0f);
    cfg.carrie_glow_forward = IniF(ini, "Special", "carrie_glow_forward", 1.5f);
    { char b[32]; GetPrivateProfileStringA("Special", "carrie_core_color", "FFFFFFFF", b, sizeof(b), ini); cfg.carrie_core = strtoul(b, nullptr, 16);
      GetPrivateProfileStringA("Special", "carrie_edge_color", "3070FFFF", b, sizeof(b), ini); cfg.carrie_edge = strtoul(b, nullptr, 16); }
    cfg.special_hide_map_dl       = GetPrivateProfileIntA("Special", "hide_map_dl", 1, ini);
    cfg.special_flame_yaw_ofs     = GetPrivateProfileIntA("Special", "flame_yaw_offset", 0, ini);
    cfg.special_final_yaw         = IniF(ini, "Special", "final_camera_yaw", 22.5f);
    { char ev[16]; if (GetEnvironmentVariableA("CV64_FLAME_YAW", ev, sizeof(ev))) cfg.special_flame_yaw_ofs = atoi(ev); }
    { char b[32]; GetPrivateProfileStringA("Special", "flame_fog_color", "FF6010FF", b, sizeof(b), ini); cfg.special_flame_fog = strtoul(b, nullptr, 16); }
    cfg.special_cross_roll        = GetPrivateProfileIntA("Special", "cross_arm_roll", 0, ini);
    cfg.special_cross_center      = IniF(ini, "Special", "cross_center_size", 0.75f);
    cfg.special_cross_tip         = IniF(ini, "Special", "cross_tip_size", 1.2f);
    cfg.special_cross_point       = IniF(ini, "Special", "cross_point_size", 0.7f);
    cfg.special_cross_arm_size    = IniF(ini, "Special", "cross_arm_size", 1.0f);
    cfg.special_cross_rise        = IniF(ini, "Special", "cross_rise", 24.0f);
    { char ev[16]; if (GetEnvironmentVariableA("CV64_CROSS_RISE", ev, sizeof(ev))) cfg.special_cross_rise = (float)atof(ev); }
    { char ev[16]; if (GetEnvironmentVariableA("CV64_CROSS_ROLL", ev, sizeof(ev))) cfg.special_cross_roll = atoi(ev); }
    { char b[32]; GetPrivateProfileStringA("Special", "cross_core_color", "FFFFFFFF", b, sizeof(b), ini); cfg.special_cross_core = strtoul(b, nullptr, 16);
      GetPrivateProfileStringA("Special", "cross_edge_color", "FFD040FF", b, sizeof(b), ini); cfg.special_cross_edge = strtoul(b, nullptr, 16);
      char ev[64]; if (GetEnvironmentVariableA("CV64_CROSS_COLORS", ev, sizeof(ev))) sscanf(ev, "%x,%x,%d", &cfg.special_cross_core, &cfg.special_cross_edge, &cfg.special_cross_energy); }
    { char ev[32]; if (GetEnvironmentVariableA("CV64_CROSS_FOV", ev, sizeof(ev))) cfg.special_cross_fov = (float)atof(ev); }
    cfg.special_cross_fog_near    = IniF(ini, "Special", "cross_fog_near", 990.0f);
    cfg.special_cross_fog_far     = IniF(ini, "Special", "cross_fog_far", 1000.0f);
    { char ev[64]; if (GetEnvironmentVariableA("CV64_CROSS_FOG", ev, sizeof(ev))) sscanf(ev, "%f,%f", &cfg.special_cross_fog_near, &cfg.special_cross_fog_far); }
    cfg.special_flame_back   = IniF(ini, "Special", "flame_back", 4.0f);
    cfg.special_flame_side   = IniF(ini, "Special", "flame_side", 0.55f);
    cfg.special_flame_radius = IniF(ini, "Special", "flame_radius", 6.0f);
    cfg.special_flame_low    = IniF(ini, "Special", "flame_low", -4.0f);
    cfg.special_flame_high   = IniF(ini, "Special", "flame_high", 12.0f);
    cfg.special_flame_scale  = IniF(ini, "Special", "flame_scale", 4.5f);
    cfg.special_flame_spin   = IniF(ini, "Special", "flame_spin", 120.0f);
    { char ev[32]; if (GetEnvironmentVariableA("CV64_FLAME_SCALE", ev, sizeof(ev))) cfg.special_flame_scale = (float)atof(ev); }
    cfg.special_dark_near = IniF(ini, "Special", "dark_fog_near", 800.0f);
    cfg.special_dark_far  = IniF(ini, "Special", "dark_fog_far", 920.0f);
    { char ev[32]; if (GetEnvironmentVariableA("CV64_DARK", ev, sizeof(ev))) sscanf(ev, "%f,%f", &cfg.special_dark_near, &cfg.special_dark_far); }
    cfg.special_freeze    = IniI(ini, "Special", "freeze_enemies", 1);
    GetPrivateProfileStringA("Special", "pose_reinhardt", "0:0:=-16384;0:1:=0;0:2:=-90;11:0:=0;11:1:=0;14:0:=0;14:1:=0;12:0:=0;12:1:=0;15:0:=0;15:1:=0;13:0:=0;13:1:=0;13:2:=0;16:0:=0;16:1:=0;16:2:=0;11:2:=-50;14:2:=-50;12:2:=80;15:2:=80;1:2:20;2:2:25;4:0:=0;7:0:=0;4:1:=0;7:1:=0;3:0:=60;3:1:=-15;3:2:=105;6:0:=-60;6:1:=15;6:2:=105;4:2:=-120;7:2:=-120;4:3:=1.4;4:4:=1.4;4:5:=1.4;7:3:=1.4;7:4:=1.4;7:5:=1.4;5:3:=0.72;5:4:=0.72;5:5:=0.72;8:3:=0.72;8:4:=0.72;8:5:=0.72|0:0:=-16384;0:1:=0;0:2:=-90;3:0:=0;6:0:=0;4:0:=0;4:1:=0;7:0:=0;7:1:=0;3:1:=-135;3:2:=30;4:2:=120;6:1:=135;6:2:=30;7:2:=120;1:2:-22;2:2:-40;11:0:=0;11:1:=0;14:0:=0;14:1:=0;12:0:=0;12:1:=0;15:0:=0;15:1:=0;13:0:=0;13:1:=0;13:2:=0;16:0:=0;16:1:=0;16:2:=0;11:1:=-15;14:1:=15;11:2:=0;14:2:=0;12:2:=8;15:2:=8", cfg.special_pose[0], sizeof(cfg.special_pose[0]), ini);
    GetPrivateProfileStringA("Special", "pose_carrie", "3:0:-85;3:1:-40;4:2:105|3:0:-85;3:1:-40;4:2:105;8:1:90;1:2:-8", cfg.special_pose[1], sizeof(cfg.special_pose[1]), ini);
    cfg.col_low        = IniF(ini, "Collision", "low_obstacle_height", 45.0f);
    cfg.axe_arc        = GetPrivateProfileIntA("Aim", "axe_arc", 0, ini);
    cfg.col_floor_lift = GetPrivateProfileIntA("Collision", "floor_lift", 1, ini);
    cfg.col_tall       = IniF(ini, "Collision", "tall_height", 80.0f);
    cfg.holy_skip_kf        = GetPrivateProfileIntA("Aim", "holy_water_skip_windup", 0, ini);
    cfg.holy_hold_ms        = GetPrivateProfileIntA("Aim", "holy_water_hold_ms", 0, ini);
    if (cfg.holy_max_frames < 3.0f) cfg.holy_max_frames = 3.0f;
    cfg.holy_min_rise   = IniF(ini, "Aim", "holy_water_min_rise", 0.0f);
    cfg.holy_keep_visible = GetPrivateProfileIntA("Aim", "holy_water_keep_visible", 0, ini);
    if (cfg.holy_min_frames < 3.0f) cfg.holy_min_frames = 3.0f;
    cfg.sub_buffer      = GetPrivateProfileIntA("Aim", "subweapon_buffer", 1, ini);
    cfg.sub_buffer_ms   = GetPrivateProfileIntA("Aim", "subweapon_buffer_ms", 1000, ini);
    if (cfg.holy_speed < 1.0f) cfg.holy_speed = 1.0f;
    if (cfg.holy_base < 5.0f) cfg.holy_base = 5.0f;
    cfg.dodge_ms        = IniF(ini, "Aim", "dodge_ms", 220.0f);
    cfg.dodge_ground    = IniI(ini, "Aim", "dodge_ground", 0);
    cfg.dodge_speed     = IniF(ini, "Aim", "dodge_speed", 5.0f);
    cfg.whip_lock_ms    = IniF(ini, "Aim", "whip_lock_ms", 450.0f);
    cfg.aim_move_speed  = IniF(ini, "Aim", "move_speed", 0.85f);
    cfg.torso_tilt      = IniI(ini, "Aim", "torso_tilt", 1);
    cfg.whip_follow_pitch = IniI(ini, "Aim", "whip_follows_pitch", 1);
    cfg.torso_bone_up   = IniI(ini, "Aim", "torso_bone", 4);
    cfg.torso_axis      = IniI(ini, "Aim", "torso_axis", 2);
    cfg.torso_scale     = IniF(ini, "Aim", "torso_scale", -1.0f);
    cfg.torso_max       = IniF(ini, "Aim", "torso_max", 45.0f);
    cfg.whip_tilt       = IniI(ini, "Aim", "whip_tilt", 1);
    cfg.whip_tilt_scale = IniF(ini, "Aim", "whip_tilt_scale", 1.0f);
    cfg.whip_tilt_max   = IniF(ini, "Aim", "whip_tilt_max", 60.0f);
    cfg.torso_neutral   = IniF(ini, "Aim", "torso_neutral_pitch", 8.0f);
    {
        char buf[64];
        GetPrivateProfileStringA("Aim", "reticle_color", "0.78 0.80 0.84", buf, sizeof(buf), ini);
        cfg.reticle_r = 0.78f; cfg.reticle_g = 0.80f; cfg.reticle_b = 0.84f;
        sscanf_s(buf, "%f %f %f", &cfg.reticle_r, &cfg.reticle_g, &cfg.reticle_b);
    }
    if (cfg.full_speed_at <= cfg.stick_deadzone + 0.05f) cfg.full_speed_at = cfg.stick_deadzone + 0.05f;
    cfg.carrie_orb_aim    = IniI(ini, "Carrie", "orb_aim", 1);
    cfg.orb_follow = IniI(ini, "Carrie", "orb_follow", 1); cfg.orb_buffer = IniI(ini, "Carrie", "orb_buffer_ms", 700); cfg.orb_recall = IniI(ini, "Carrie", "orb_recall_ms", 550);
    cfg.orb_speed = IniF(ini, "Carrie", "orb_speed", 1.6f); cfg.orb_anim = IniF(ini, "Carrie", "orb_throw_speed", 1.8f); if (cfg.orb_speed < 0.5f) cfg.orb_speed = 0.5f; if (cfg.orb_speed > 3) cfg.orb_speed = 3;
    cfg.carrie_orb_range  = IniF(ini, "Carrie", "orb_range", 300.0f);
    cfg.carrie_orb_height = IniF(ini, "Carrie", "orb_height", 12.0f);
    cfg.carrie_orb_ysign  = IniF(ini, "Carrie", "orb_y_sign", 1.0f);
    cfg.carrie_shot_lock_ms = IniF(ini, "Carrie", "shot_lock_ms", 0.0f);
    ProfileFromCfg(s_prof[0]);
    {   /* Carrie: her own section, defaults scaled to her height */
        const float k = IniF(ini, "Carrie", "size", 0.76f);
        cfg.carrie_size = k;
        CharProfile& c = s_prof[1]; c = s_prof[0];
        c.follow_height = IniF(ini, "Carrie", "camera_height", s_prof[0].follow_height * k);
        c.aim_height    = IniF(ini, "Carrie", "aim_height_offset", s_prof[0].aim_height * k);
        c.aim_shoulder  = IniF(ini, "Carrie", "aim_shoulder_offset", s_prof[0].aim_shoulder * k);
        c.aim_distance  = IniF(ini, "Carrie", "aim_distance", s_prof[0].aim_distance);
        c.torso_tilt    = IniI(ini, "Carrie", "torso_tilt", 1);
        c.torso_axis    = IniI(ini, "Carrie", "torso_axis", s_prof[0].torso_axis);
        c.torso_scale   = IniF(ini, "Carrie", "torso_scale", s_prof[0].torso_scale);
        c.torso_max     = IniF(ini, "Carrie", "torso_max", s_prof[0].torso_max);
        c.torso_neutral = IniF(ini, "Carrie", "torso_neutral_pitch", s_prof[0].torso_neutral);
        c.whip_follow_pitch = 0; c.whip_tilt = 0; c.whip_length = 1.0f;   /* no whip */
    }
    QueryPerformanceFrequency(&st.freq);
    a->AddInputCallback(OnInput, nullptr);
    a->AddInputCallback(OnInputAfter, nullptr);
    if (a->AddFrameCallback) { a->AddFrameCallback(DrawReticle, nullptr); a->AddFrameCallback(DarkWatch, nullptr); }
    a->Log("free_camera", "ready (stick %.0f deg/s, mouse %.2f, camera-relative movement %s)",
           cfg.stick_speed, cfg.mouse_speed, cfg.camera_relative ? "on" : "off");
    return 1;
}

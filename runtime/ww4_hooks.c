/* Westward IV: All Aboard! Torque Game Engine runtime hooks & introspection.
 *
 * Every guest VA and struct offset below was verified directly against
 * Westward_IV.exe (SHA-256 1173d320bbd8f675296e4de6001d0ada8d53ba1e9f4cd50ff32223733ea72d60):
 *   - 0x0095afa8 : GuiCanvas* Canvas (0x005be180)
 *   - 0x005bda30 : GuiCanvas::renderFrame (vtable 0x0081d2fc + 0x180)
 *   - 0x005fbd60 : GuiEffectCanvas::renderFrame (vtable 0x00829164 + 0x180)
 *   - Canvas+0x38: int32_t mObjectList.size()
 *   - Canvas+0x40: SimObject** mObjectList.address()
 *   - Canvas+0xa8: GuiControl* mFirstResponder (0x005bfc6e)
 *   - Canvas+0xfd: uint8_t mShowCursor (0x005bc584)
 *   - Obj+0x04   : SimGroup* mGroup / parent control
 *   - Obj+0x08   : const char* SimObject::mObjectName
 *   - 0x0082284c : GuiTextEditCtrl vtable (Edit+0x4e8 count, +0x4f0 UTF16* array)
 *   - 0x007fda24 : SLTextEditControl@SLG vtable
 *   - 0x00954050 : float MoveManager::mForwardAction ($mvForwardAction)
 *   - 0x00954054 : float MoveManager::mBackwardAction ($mvBackwardAction)
 *   - 0x00954060 : float MoveManager::mLeftAction ($mvLeftAction)
 *   - 0x00954064 : float MoveManager::mRightAction ($mvRightAction)
 *   - 0x008ce6a0 : float gTextScaleX/Y (0x0063b7c3 / 0x0063b7dd)
 *   - 0x008ce6a8 : float gIconScaleX/Y (0x0063b7eb / 0x0063b7f7)
 *   - 0x008ce6b0 : float gTextBaseW/H (0x0063b7b7 / 0x0063b7d5)
 *   - 0x008ce6b8 : float gIconBaseW/H (0x0063b7e5 / 0x0063b7f1)
 *   - 0x009f9294 : Point2I Platform::windowSize (w, h) (0x0063b7a2 / 0x0063b7a7)
 *   - 0x008f4170 : gSelection RB-tree map ptr (0x004de9a5)
 *   - 0x008f3c88 : attachedObject ghost ptr (0x004de3a0)
 *   - Play+0x1dc : float PlayGui::mForceFOV in degrees (0x005c2338)
 *   - Play+0x1f0 : float PlayGui::mLastCameraQuery.fov in radians (0x005c266d + 0x0c)
 */
#include "ww4_host.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WW4_VA_CANVAS_PTR         0x0095afa8u
#define WW4_VA_GSELECTION_MAP     0x008f4170u
#define WW4_VA_ATTACHED_OBJ       0x008f3c88u
#define WW4_VA_GUITEXTEDIT_VTABLE 0x0082284cu
#define WW4_VA_SLTEXTEDIT_VTABLE  0x007fda24u
#define WW4_VA_MV_FORWARD         0x00954050u
#define WW4_VA_MV_BACKWARD        0x00954054u
#define WW4_VA_MV_LEFT            0x00954060u
#define WW4_VA_MV_RIGHT           0x00954064u
#define WW4_VA_TEXT_SCALE_X       0x008ce6a0u
#define WW4_VA_TEXT_SCALE_Y       0x008ce6a4u
#define WW4_VA_ICON_SCALE_X       0x008ce6a8u
#define WW4_VA_ICON_SCALE_Y       0x008ce6acu
#define WW4_VA_TEXT_BASE_W        0x008ce6b0u
#define WW4_VA_TEXT_BASE_H        0x008ce6b4u
#define WW4_VA_ICON_BASE_W        0x008ce6b8u
#define WW4_VA_ICON_BASE_H        0x008ce6bcu

bool ww4_hooks_va_readable(const WWProcess* p, uint32_t va, uint32_t sz) {
    if (!p || !p->cpu.mem || va == 0u || va + sz < va) return false;
    if (va >= 0x00400000u && va + sz <= WW4_IMAGE_HI) return true;
    if (va >= WW_TEB_VA && va + sz <= WW_TEB_VA + 0x10000u) return true;
    uint32_t heap_hi = (p->heap_next > WW_HEAP_START && p->heap_next <= WW_HEAP_LIMIT)
        ? p->heap_next : WW_HEAP_START;
    if (va >= WW_HEAP_START && va + sz <= heap_hi) return true;
    if (va >= WW_STACK_BASE && va + sz <= WW_STACK_TOP) return true;
    return false;
}

bool ww4_guest_va_readable_ctx(const CpuContext* ctx, uint32_t va, uint32_t sz) {
    return ww4_hooks_va_readable((const WWProcess*)ctx, va, sz);
}

static unsigned g_rtti_bad_inptr_logs = 0;

bool ww4_rtti_inptr_valid(CpuContext* ctx, uint32_t inptr) {
    const WWProcess* p = (const WWProcess*)ctx;
    if (!p || !ctx->mem || !inptr) return false;
    if (!ww4_hooks_va_readable(p, inptr, 4u)) goto bad_ptr;
    uint32_t vtable = mem_rd32(ctx->mem, inptr);
    if ((vtable & 3u) != 0u || vtable < WW4_RDATA_LO + 4u || vtable > WW4_RDATA_HI) goto bad_vt;
    uint32_t col = mem_rd32(ctx->mem, vtable - 4u);
    if ((col & 3u) != 0u || col < WW4_RDATA_LO || col > WW4_RDATA_HI - 0x20u) goto bad_vt;
    if (mem_rd32(ctx->mem, col + 0u) != 0u) goto bad_vt;
    uint32_t offset = mem_rd32(ctx->mem, col + 4u);
    uint32_t cd_off = mem_rd32(ctx->mem, col + 8u);
    uint32_t td     = mem_rd32(ctx->mem, col + 12u);
    uint32_t chd    = mem_rd32(ctx->mem, col + 16u);
    if (offset >= 0x10000u || cd_off >= 0x10000u) goto bad_vt;
    if (td < WW4_DATA_LO || td > WW4_DATA_HI) goto bad_vt;
    if ((chd & 3u) != 0u || chd < WW4_RDATA_LO || chd > WW4_RDATA_HI) goto bad_vt;
    if (cd_off != 0u && (inptr < cd_off || !ww4_hooks_va_readable(p, inptr - cd_off, 4u))) goto bad_vt;
    return true;
bad_vt:
    if (g_rtti_bad_inptr_logs < 8u) {
        g_rtti_bad_inptr_logs++;
        uint32_t ret_va = ww4_hooks_va_readable(p, ctx->esp, 4u) ? mem_rd32(ctx->mem, ctx->esp) : 0u;
        fprintf(stderr, "[WW4 RTTI] Guarded bad dynamic_cast inptr=0x%08x *inptr=0x%08x caller=0x%08x\n",
                inptr, vtable, ret_va);
    }
    return false;
bad_ptr:
    if (g_rtti_bad_inptr_logs < 8u) {
        g_rtti_bad_inptr_logs++;
        uint32_t ret_va = ww4_hooks_va_readable(p, ctx->esp, 4u) ? mem_rd32(ctx->mem, ctx->esp) : 0u;
        fprintf(stderr, "[WW4 RTTI] Guarded unreadable dynamic_cast inptr=0x%08x caller=0x%08x\n",
                inptr, ret_va);
    }
    return false;
}

void ww4_rtti_bad_cast(CpuContext* ctx) {
    recomp_unimplemented(ctx, g_ww4_last_va, "Guest dynamic_cast<T&> failed (std::bad_cast)");
}

uint32_t ww4_seh_probe_read32(CpuContext* ctx, uint32_t va) {
    const WWProcess* p = (const WWProcess*)ctx;
    if (!ww4_hooks_va_readable(p, va, 4u)) return 0u;
    return 1u;
}

/* ---- SEH-safe SimObject notification & DataBlock teardown helpers ----
 * Sandlot wrapped SimObject::processDeleteNotifies (0x00516cb0) in MSVC /EHa
 * try { ... } catch (...) {} (handler 0x00516d33 -> 0x00516d40) because freed
 * mission objects left dangling in datablock mNotifyList fault on Exit Game ->
 * deleteDataBlocks(). Every VA verified directly in Westward_IV.exe:
 *   - 0x00905a78 : Notify* mNotifyFreeList (0x00516bca / 0x00516d57)
 *   - 0x00906390 : SimGroup* gDataBlockGroup (0x0051bc2f / 0x0051aed0)
 *   - 0x00905a7c : uint32_t gNextDataBlockId (0x00518a82)
 *   - 0x008c6a78 : uint32_t gDataBlockState  (0x00518a8c) */
#define WW4_VA_NOTIFY_FREELIST  0x00905a78u
#define WW4_VA_DATABLOCK_GROUP  0x00906390u
#define WW4_VA_DATABLOCK_NEXTID 0x00905a7cu
#define WW4_VA_DATABLOCK_STATE  0x008c6a78u

void ww4_sim_free_notify(CpuContext* ctx, uint32_t node_va) {
    if (!ctx || !ctx->mem || !node_va) return;
    if (!ww4_guest_va_readable_ctx(ctx, node_va, 12u)) return;
    if (!ww4_guest_va_readable_ctx(ctx, WW4_VA_NOTIFY_FREELIST, 4u)) return;
    mem_wr32(ctx->mem, node_va + 0u, 3u); // Notify::Invalid
    uint32_t head = mem_rd32(ctx->mem, WW4_VA_NOTIFY_FREELIST);
    mem_wr32(ctx->mem, node_va + 8u, head);
    mem_wr32(ctx->mem, WW4_VA_NOTIFY_FREELIST, node_va);
}

static uint32_t sim_unlink_notify_safe(CpuContext* ctx, uint32_t obj_va,
                                       uint32_t match_ptr, uint32_t match_type) {
    if (!ctx || !ctx->mem || !ww4_guest_va_readable_ctx(ctx, obj_va, 0x20u)) return 0u;
    uint32_t link_va = obj_va + 0x1cu;
    for (uint32_t step = 0u; step < 65536u; step++) {
        uint32_t node = mem_rd32(ctx->mem, link_va);
        if (!node || !ww4_guest_va_readable_ctx(ctx, node, 12u)) return 0u;
        uint32_t next = mem_rd32(ctx->mem, node + 8u);
        if (mem_rd32(ctx->mem, node + 4u) == match_ptr &&
            mem_rd32(ctx->mem, node + 0u) == match_type) {
            mem_wr32(ctx->mem, link_va, next);
            return node;
        }
        if (next == node) return 0u;
        link_va = node + 8u;
    }
    return 0u;
}

void ww4_sim_process_delete_notifies(CpuContext* ctx, void (*dispatch_fn)(CpuContext*, uint32_t)) {
    if (!ctx || !ctx->mem) return;
    uint32_t saved_ebx = ctx->ebx, saved_ebp = ctx->ebp, saved_esi = ctx->esi, saved_edi = ctx->edi;
    uint32_t self = ctx->ecx;
    if (self && ww4_guest_va_readable_ctx(ctx, self, 0x20u)) {
        for (uint32_t step = 0u; step < 65536u; step++) {
            uint32_t n = mem_rd32(ctx->mem, self + 0x1cu);
            if (!n) break;
            if (!ww4_guest_va_readable_ctx(ctx, n, 12u)) {
                mem_wr32(ctx->mem, self + 0x1cu, 0u);
                break;
            }
            uint32_t next   = mem_rd32(ctx->mem, n + 8u);
            uint32_t ntype  = mem_rd32(ctx->mem, n + 0u);
            uint32_t target = mem_rd32(ctx->mem, n + 4u);
            mem_wr32(ctx->mem, self + 0x1cu, next);
            if (ntype == 1u) {
                if (target && ww4_rtti_inptr_valid(ctx, target) &&
                    ww4_guest_va_readable_ctx(ctx, target, 0x20u)) {
                    uint32_t back = sim_unlink_notify_safe(ctx, target, self, 0u);
                    if (ww4_rtti_inptr_valid(ctx, target)) {
                        uint32_t vt = mem_rd32(ctx->mem, target);
                        uint32_t fn = ww4_guest_va_readable_ctx(ctx, vt + 0x34u, 4u)
                            ? mem_rd32(ctx->mem, vt + 0x34u) : 0u;
                        if (fn >= WW4_TEXT_LO && fn < WW4_TEXT_HI && dispatch_fn) {
                            push32(ctx, self);
                            ctx->ecx = target;
                            push32(ctx, 0x00516d1au);
                            dispatch_fn(ctx, fn);
                        }
                    }
                    if (back) ww4_sim_free_notify(ctx, back);
                }
            } else {
                if (target && ww4_guest_va_readable_ctx(ctx, target, 4u)) {
                    mem_wr32(ctx->mem, target, 0u);
                }
            }
            ww4_sim_free_notify(ctx, n);
        }
    }
    ctx->ebx = saved_ebx; ctx->ebp = saved_ebp; ctx->esi = saved_esi; ctx->edi = saved_edi;
}

void ww4_sim_clear_all_notifications(CpuContext* ctx) {
    if (!ctx || !ctx->mem) return;
    uint32_t saved_ebx = ctx->ebx, saved_esi = ctx->esi, saved_edi = ctx->edi, saved_ecx = ctx->ecx;
    uint32_t self = ctx->ecx;
    if (self && ww4_guest_va_readable_ctx(ctx, self, 0x20u)) {
        uint32_t link_va = self + 0x1cu;
        for (uint32_t step = 0u; step < 65536u; step++) {
            uint32_t n = mem_rd32(ctx->mem, link_va);
            if (!n) break;
            if (!ww4_guest_va_readable_ctx(ctx, n, 12u)) {
                mem_wr32(ctx->mem, link_va, 0u);
                break;
            }
            if (mem_rd32(ctx->mem, n + 0u) == 0u) {
                uint32_t next   = mem_rd32(ctx->mem, n + 8u);
                uint32_t target = mem_rd32(ctx->mem, n + 4u);
                mem_wr32(ctx->mem, link_va, next);
                uint32_t back = 0u;
                if (target && ww4_rtti_inptr_valid(ctx, target) &&
                    ww4_guest_va_readable_ctx(ctx, target, 0x20u)) {
                    back = sim_unlink_notify_safe(ctx, target, self, 1u);
                }
                ww4_sim_free_notify(ctx, n);
                if (back) ww4_sim_free_notify(ctx, back);
            } else {
                link_va = n + 8u;
            }
        }
    }
    ctx->ebx = saved_ebx; ctx->esi = saved_esi; ctx->edi = saved_edi; ctx->ecx = saved_ecx;
}

void ww4_sim_delete_datablocks(CpuContext* ctx, void (*delete_obj_fn)(CpuContext*)) {
    if (!ctx || !ctx->mem) return;
    uint32_t saved_ebx = ctx->ebx, saved_ebp = ctx->ebp, saved_esi = ctx->esi, saved_edi = ctx->edi;
    uint32_t grp = ww4_guest_va_readable_ctx(ctx, WW4_VA_DATABLOCK_GROUP, 4u)
        ? mem_rd32(ctx->mem, WW4_VA_DATABLOCK_GROUP) : 0u;
    if (grp && ww4_guest_va_readable_ctx(ctx, grp, 0x44u)) {
        for (uint32_t step = 0u; step < 65536u; step++) {
            uint32_t cnt = mem_rd32(ctx->mem, grp + 0x38u);
            uint32_t arr = mem_rd32(ctx->mem, grp + 0x40u);
            if (cnt == 0u || cnt > 65536u || !arr ||
                !ww4_guest_va_readable_ctx(ctx, arr + (cnt - 1u) * 4u, 4u)) {
                break;
            }
            uint32_t obj = mem_rd32(ctx->mem, arr + (cnt - 1u) * 4u);
            if (obj && ww4_rtti_inptr_valid(ctx, obj) && delete_obj_fn) {
                ctx->ecx = obj;
                push32(ctx, 0x00518a7cu);
                delete_obj_fn(ctx);
            }
            if (mem_rd32(ctx->mem, grp + 0x38u) >= cnt) {
                mem_wr32(ctx->mem, grp + 0x38u, cnt - 1u);
            }
        }
    }
    if (ww4_guest_va_readable_ctx(ctx, WW4_VA_DATABLOCK_NEXTID, 4u)) {
        mem_wr32(ctx->mem, WW4_VA_DATABLOCK_NEXTID, 0u);
    }
    if (ww4_guest_va_readable_ctx(ctx, WW4_VA_DATABLOCK_STATE, 4u)) {
        mem_wr32(ctx->mem, WW4_VA_DATABLOCK_STATE, 3u);
    }
    ctx->ebx = saved_ebx; ctx->ebp = saved_ebp; ctx->esi = saved_esi; ctx->edi = saved_edi;
}

static inline bool va_readable(const WWProcess* p, uint32_t va, uint32_t sz) {
    return ww4_hooks_va_readable(p, va, sz);
}

static bool read_sim_name(WWProcess* p, uint32_t obj_va, char* out, size_t cap) {
    out[0] = '\0';
    if (!va_readable(p, obj_va + 8u, 4u)) return false;
    uint32_t name_va = mem_rd32(p->cpu.mem, obj_va + 8u);
    if (!va_readable(p, name_va, 1u)) return false;
    size_t i = 0;
    while (i + 1 < cap && va_readable(p, name_va + (uint32_t)i, 1u)) {
        uint8_t b = mem_rd8(p->cpu.mem, name_va + (uint32_t)i);
        if (b == 0) break;
        if (b < 0x20 || b > 0x7e) { out[0] = '\0'; return false; }
        out[i++] = (char)b;
    }
    out[i] = '\0';
    return i > 0;
}

static bool is_text_edit_ctrl(WWProcess* p, uint32_t ctrl_va) {
    if (!va_readable(p, ctrl_va, 4u)) return false;
    uint32_t vtbl = mem_rd32(p->cpu.mem, ctrl_va);
    return (vtbl == WW4_VA_GUITEXTEDIT_VTABLE || vtbl == WW4_VA_SLTEXTEDIT_VTABLE);
}

static bool is_nonmodal_hud_overlay(const char* name) {
    if (!name || !name[0]) return false;
    return strcmp(name, "PlayGui") == 0 ||
           strcmp(name, "ToolTip") == 0 ||
           strcmp(name, "TooltipGui") == 0 ||
           strcmp(name, "QuestLogHud") == 0 ||
           strcmp(name, "HudQuestGui") == 0 ||
           strstr(name, "Tooltip") != NULL ||
           strstr(name, "Hud") != NULL ||
           strstr(name, "HUD") != NULL;
}

static bool g_cam_pad_active = false;
static float g_base_play_fov_rad = 0.0f;
static uint32_t g_wide_play_va = 0u;
static int32_t g_wide_applied_w = 0;

void ww4_hooks_reset(void) {
    g_cam_pad_active = false;
    g_base_play_fov_rad = 0.0f;
    g_wide_play_va = 0u;
    g_wide_applied_w = 0;
}

float ww4_hooks_get_fov_deg(WWProcess* p) {
    if (!p || !p->cpu.mem) return 0.0f;
    if (!va_readable(p, WW4_VA_CANVAS_PTR, 4u)) return 0.0f;
    uint32_t canvas_va = mem_rd32(p->cpu.mem, WW4_VA_CANVAS_PTR);
    if (!canvas_va || !va_readable(p, canvas_va + 0x44u, 4u)) return 0.0f;
    int32_t count = (int32_t)mem_rd32(p->cpu.mem, canvas_va + 0x38u);
    uint32_t list_va = mem_rd32(p->cpu.mem, canvas_va + 0x40u);
    if (count < 1 || count > 32 || !va_readable(p, list_va, 4u)) return 0.0f;
    uint32_t root_va = mem_rd32(p->cpu.mem, list_va);
    char rname[64] = "";
    if (!read_sim_name(p, root_va, rname, sizeof(rname)) || strcmp(rname, "PlayGui") != 0) return 0.0f;
    if (!va_readable(p, root_va, 0x1f8u)) return 0.0f;
    float force_fov = mem_rd_f32(p->cpu.mem, root_va + 0x1dcu);
    if (force_fov > 1.0f && force_fov < 179.0f) return force_fov;
    float last_rad = mem_rd_f32(p->cpu.mem, root_va + 0x1f0u);
    return (last_rad > 0.01f && last_rad < 3.1f) ? (float)(last_rad * (180.0 / 3.14159265358979323846)) : 0.0f;
}

static void ww4_set_window_size_and_scales(WWProcess* p, uint8_t* mem, int32_t w, int32_t h) {
    mem_wr32(mem, WW4_VA_WINDOW_W, (uint32_t)w);
    mem_wr32(mem, WW4_VA_WINDOW_H, (uint32_t)h);
    float tbw = mem_rd_f32(mem, WW4_VA_TEXT_BASE_W);
    float tbh = mem_rd_f32(mem, WW4_VA_TEXT_BASE_H);
    float ibw = mem_rd_f32(mem, WW4_VA_ICON_BASE_W);
    float ibh = mem_rd_f32(mem, WW4_VA_ICON_BASE_H);
    if (tbw < 100.0f) tbw = 800.0f;
    if (tbh < 100.0f) tbh = 600.0f;
    if (ibw < 100.0f) ibw = 1024.0f;
    if (ibh < 100.0f) ibh = 768.0f;
    mem_wr_f32(mem, WW4_VA_TEXT_SCALE_X, (float)w / tbw);
    mem_wr_f32(mem, WW4_VA_TEXT_SCALE_Y, (float)h / tbh);
    mem_wr_f32(mem, WW4_VA_ICON_SCALE_X, (float)w / ibw);
    mem_wr_f32(mem, WW4_VA_ICON_SCALE_Y, (float)h / ibh);
    p->screen_w = w;
    p->screen_h = h;
}

void ww4_hooks_apply_camera_pad(WWProcess* p) {
    if (!p || !p->cpu.mem) return;
    if (!va_readable(p, WW4_VA_MV_FORWARD, 24u)) return;

    int dx = atomic_load(&p->cam_pad_dx);
    int dy = atomic_load(&p->cam_pad_dy);
    if (dx == 0 && dy == 0) {
        if (g_cam_pad_active) {
            mem_wr_f32(p->cpu.mem, WW4_VA_MV_FORWARD,  0.0f);
            mem_wr_f32(p->cpu.mem, WW4_VA_MV_BACKWARD, 0.0f);
            mem_wr_f32(p->cpu.mem, WW4_VA_MV_LEFT,     0.0f);
            mem_wr_f32(p->cpu.mem, WW4_VA_MV_RIGHT,    0.0f);
            g_cam_pad_active = false;
        }
        return;
    }

    if (!p->in_gameplay_gui) {
        if (g_cam_pad_active) {
            mem_wr_f32(p->cpu.mem, WW4_VA_MV_FORWARD,  0.0f);
            mem_wr_f32(p->cpu.mem, WW4_VA_MV_BACKWARD, 0.0f);
            mem_wr_f32(p->cpu.mem, WW4_VA_MV_LEFT,     0.0f);
            mem_wr_f32(p->cpu.mem, WW4_VA_MV_RIGHT,    0.0f);
            g_cam_pad_active = false;
        }
        return;
    }

    int pct = atomic_load(&p->cam_speed_pct);
    if (pct <= 0) pct = 45;
    float gain = (float)pct / 100.0f;
    float fx = ((float)dx / 1000.0f) * gain;
    float fy = ((float)dy / 1000.0f) * gain;
    if (fx > 1.0f) fx = 1.0f; else if (fx < -1.0f) fx = -1.0f;
    if (fy > 1.0f) fy = 1.0f; else if (fy < -1.0f) fy = -1.0f;

    // Torque MoveManager: Forward (+Y North), Backward (-Y South), Right (+X East), Left (-X West)
    mem_wr_f32(p->cpu.mem, WW4_VA_MV_FORWARD,  fy < 0.0f ? -fy : 0.0f);
    mem_wr_f32(p->cpu.mem, WW4_VA_MV_BACKWARD, fy > 0.0f ?  fy : 0.0f);
    mem_wr_f32(p->cpu.mem, WW4_VA_MV_LEFT,     fx < 0.0f ? -fx : 0.0f);
    mem_wr_f32(p->cpu.mem, WW4_VA_MV_RIGHT,    fx > 0.0f ?  fx : 0.0f);
    g_cam_pad_active = true;
}

static void compute_ctrl_global_rect(WWProcess* p, uint32_t ctrl_va, uint32_t canvas_va,
                                     int32_t* ox, int32_t* oy, int32_t* ow, int32_t* oh) {
    int32_t gx = 0, gy = 0;
    *ow = va_readable(p, ctrl_va + 0x80u, 4u) ? (int32_t)mem_rd32(p->cpu.mem, ctrl_va + 0x80u) : 200;
    *oh = va_readable(p, ctrl_va + 0x84u, 4u) ? (int32_t)mem_rd32(p->cpu.mem, ctrl_va + 0x84u) : 28;
    uint32_t cur = ctrl_va;
    for (int depth = 0; depth < 16 && cur && cur != canvas_va; depth++) {
        if (!va_readable(p, cur + 0x7cu, 4u)) break;
        gx += (int32_t)mem_rd32(p->cpu.mem, cur + 0x78u);
        gy += (int32_t)mem_rd32(p->cpu.mem, cur + 0x7cu);
        if (!va_readable(p, cur + 0x04u, 4u)) break;
        uint32_t parent = mem_rd32(p->cpu.mem, cur + 0x04u);
        if (parent == cur) break;
        cur = parent;
    }
    *ox = gx;
    *oy = gy;
}

static void read_text_edit_buffer(WWProcess* p, uint32_t ctrl_va, char* out, size_t cap) {
    out[0] = '\0';
    if (!va_readable(p, ctrl_va + 0x4f0u, 4u)) return;
    uint32_t cnt = mem_rd32(p->cpu.mem, ctrl_va + 0x4e8u);
    uint32_t arr = mem_rd32(p->cpu.mem, ctrl_va + 0x4f0u);
    if (cnt == 0u || cnt > 256u || !va_readable(p, arr, cnt * 2u)) return;
    size_t j = 0;
    for (uint32_t i = 0; i < cnt && j + 1 < cap; i++) {
        uint16_t ch = mem_rd16(p->cpu.mem, arr + i * 2u);
        if (ch == 0u) break;
        out[j++] = (ch >= 0x20u && ch < 0x7fu) ? (char)ch : '?';
    }
    out[j] = '\0';
}

/* Dynamically switch between crisp 4:3 (1024x768) in all menus and true Hor+ widescreen
 * (e.g. 1366x768) while PlayGui is the active root screen, with zero stretching and zero
 * texture reloads. Runs right before GuiEffectCanvas::renderFrame (0x005fbd60) so
 * GuiCanvas::checkBounds resizes PlayGui + PlayHUD on the very same frame! */
static void ww4_hooks_sync_widescreen(WWProcess* p, uint32_t canvas_va) {
    uint8_t* mem = p->cpu.mem;
    int target_w = atomic_load(&p->wide_game_w);
    if (target_w < 1024) target_w = 1024;
    if (target_w > 1600) target_w = 1600;
    target_w &= ~1;

    if (!va_readable(p, canvas_va + 0x44u, 4u) || !va_readable(p, WW4_VA_WINDOW_W, 8u)) return;

    bool on_play_root = false;
    uint32_t root_va = 0u;
    int32_t count = (int32_t)mem_rd32(mem, canvas_va + 0x38u);
    uint32_t list_va = mem_rd32(mem, canvas_va + 0x40u);
    if (count >= 1 && count <= 32 && va_readable(p, list_va, 4u)) {
        root_va = mem_rd32(mem, list_va);
        char rname[64] = "";
        if (read_sim_name(p, root_va, rname, sizeof(rname)) && strcmp(rname, "PlayGui") == 0) {
            on_play_root = true;
        }
    }

    int32_t desired_w = (on_play_root && target_w > 1024) ? target_w : 1024;
    int32_t desired_h = 768;
    int32_t cur_win_w = (int32_t)mem_rd32(mem, WW4_VA_WINDOW_W);
    int32_t cur_win_h = (int32_t)mem_rd32(mem, WW4_VA_WINDOW_H);

    // Only activate once Torque has initialized its normal GL window (>= 640x480)
    if (cur_win_h < 480) return;

    // Upgrade WW4's default 800x600 boot mode to crisp native 1024x768 (matches setIconResolution(1024, 768))
    if (cur_win_w < 1024 || cur_win_h < 768) {
        ww4_set_window_size_and_scales(p, mem, desired_w, desired_h);
        cur_win_w = desired_w;
        cur_win_h = desired_h;
    }

    if (on_play_root && desired_w > 1024 && va_readable(p, root_va, 0x1f8u)) {
        if (g_wide_play_va != root_va) {
            g_wide_play_va = root_va;
            g_base_play_fov_rad = 0.0f;
        }
        float cur_force_fov = mem_rd_f32(mem, root_va + 0x1dcu);
        float last_fov_rad  = mem_rd_f32(mem, root_va + 0x1f0u);
        // Capture base 4:3 FOV on first PlayGui frame before writing mForceFOV
        if (g_base_play_fov_rad <= 0.05f && cur_force_fov == 0.0f &&
            last_fov_rad > 0.1f && last_fov_rad < 2.8f) {
            g_base_play_fov_rad = last_fov_rad;
        }
        float base_rad = g_base_play_fov_rad;
        if (base_rad > 0.1f) {
            if (cur_win_w != desired_w || cur_win_h != desired_h || g_wide_applied_w != desired_w) {
                ww4_set_window_size_and_scales(p, mem, desired_w, desired_h);
                g_wide_applied_w = desired_w;
            }
            p->screen_w = desired_w;
            p->screen_h = desired_h;
            double ratio = ((double)desired_w / (double)desired_h) / (4.0 / 3.0);
            double wide_rad = 2.0 * atan(tan((double)base_rad * 0.5) * ratio);
            float wide_deg = (float)(wide_rad * (180.0 / 3.14159265358979323846));
            if (wide_deg > 10.0f && wide_deg < 135.0f) {
                mem_wr_f32(mem, root_va + 0x1dcu, wide_deg);
            }
        }
    } else {
        // Non-PlayGui screen (or Classic 4:3 selected): keep crisp unstretched 1024x768
        if (on_play_root && va_readable(p, root_va, 0x1e0u) && g_wide_applied_w > 1024) {
            mem_wr_f32(mem, root_va + 0x1dcu, 0.0f);
        }
        if (g_wide_applied_w > 1024 || cur_win_w != 1024 || cur_win_h != 768) {
            if (desired_w == 1024) {
                ww4_set_window_size_and_scales(p, mem, 1024, 768);
                p->screen_w = 1024;
                p->screen_h = 768;
            }
            g_wide_applied_w = 1024;
        }
    }
}

void ww4_hooks_pre_render(WWProcess* p) {
    if (!p || !p->cpu.mem) return;
    if (!va_readable(p, WW4_VA_CANVAS_PTR, 4u)) return;
    uint32_t canvas_va = mem_rd32(p->cpu.mem, WW4_VA_CANVAS_PTR);
    if (!canvas_va || !va_readable(p, canvas_va, 0x104u)) return;
    ww4_hooks_sync_widescreen(p, canvas_va);
    if (p->touch_mode && !p->hw_mouse_active) {
        mem_wr8(p->cpu.mem, canvas_va + 0xfdu, 0u);
    } else if (p->hw_mouse_active) {
        mem_wr8(p->cpu.mem, canvas_va + 0xfdu, 1u);
    }
}

static bool query_has_selection(WWProcess* p) {
    if (!va_readable(p, WW4_VA_GSELECTION_MAP, 4u)) return false;
    uint32_t map_va = mem_rd32(p->cpu.mem, WW4_VA_GSELECTION_MAP);
    if (!map_va || !va_readable(p, map_va + 4u, 4u)) return false;
    uint32_t head = mem_rd32(p->cpu.mem, map_va + 4u);
    if (!head || !va_readable(p, head + 0x1eu, 1u)) return false;
    uint32_t node = mem_rd32(p->cpu.mem, head + 4u); // _Myhead->_Parent (root)
    for (int step = 0; step < 32 && node && node != head; step++) {
        if (!va_readable(p, node + 0x1eu, 1u)) return false;
        if (mem_rd8(p->cpu.mem, node + 0x1du) != 0u) break; // _Isnil
        int32_t key = (int32_t)mem_rd32(p->cpu.mem, node + 0x0cu);
        if (key == 0) {
            uint32_t sel_list = mem_rd32(p->cpu.mem, node + 0x10u);
            if (!sel_list || !va_readable(p, sel_list + 0x3cu, 4u)) return false;
            uint32_t vec = mem_rd32(p->cpu.mem, sel_list + 0x38u);
            if (!vec || !va_readable(p, vec + 0x0cu, 4u)) return false;
            uint32_t beg = mem_rd32(p->cpu.mem, vec + 4u);
            uint32_t end = mem_rd32(p->cpu.mem, vec + 8u);
            return end > beg && (end - beg) <= 4096u * 4u;
        }
        node = (0 < key) ? mem_rd32(p->cpu.mem, node + 0u) : mem_rd32(p->cpu.mem, node + 8u);
    }
    return false;
}

void ww4_hooks_tick(WWProcess* p) {
    if (!p || !p->cpu.mem) return;
    if (!va_readable(p, WW4_VA_CANVAS_PTR, 4u)) return;
    uint32_t canvas_va = mem_rd32(p->cpu.mem, WW4_VA_CANVAS_PTR);
    if (!canvas_va || !va_readable(p, canvas_va + 0xb0u, 4u)) return;

    int32_t count = (int32_t)mem_rd32(p->cpu.mem, canvas_va + 0x38u);
    uint32_t list_va = mem_rd32(p->cpu.mem, canvas_va + 0x40u);
    p->canvas_layers = count;

    char root_name[64] = "";
    char top_name[64] = "";
    bool has_modal = false;

    if (count >= 1 && count <= 32 && va_readable(p, list_va, (uint32_t)count * 4u)) {
        uint32_t root_va = mem_rd32(p->cpu.mem, list_va);
        read_sim_name(p, root_va, root_name, sizeof(root_name));
        uint32_t top_va = mem_rd32(p->cpu.mem, list_va + (uint32_t)(count - 1) * 4u);
        read_sim_name(p, top_va, top_name, sizeof(top_name));

        for (int32_t i = 1; i < count; i++) {
            uint32_t layer_va = mem_rd32(p->cpu.mem, list_va + (uint32_t)i * 4u);
            char lname[64] = "";
            read_sim_name(p, layer_va, lname, sizeof(lname));
            if (!is_nonmodal_hud_overlay(lname)) {
                has_modal = true;
            }
        }
    }

    snprintf(p->root_gui_name, sizeof(p->root_gui_name), "%s", root_name);
    snprintf(p->top_gui_name, sizeof(p->top_gui_name), "%s", top_name);

    // Hide software cursor on pure touch devices; keep visible when hardware mouse is used
    if (p->touch_mode && !p->hw_mouse_active && va_readable(p, canvas_va + 0xfdu, 1u)) {
        mem_wr8(p->cpu.mem, canvas_va + 0xfdu, 0u);
        p->cursor_visible = false;
    }

    bool in_play = (strcmp(root_name, "PlayGui") == 0) && !has_modal;
    p->in_gameplay_gui = in_play;
    if (in_play) {
        p->last_gameplay_frame = p->frame_count;
        uint32_t attached = va_readable(p, WW4_VA_ATTACHED_OBJ, 4u)
            ? mem_rd32(p->cpu.mem, WW4_VA_ATTACHED_OBJ) : 0u;
        p->placing_building = (attached != 0u);
        p->can_rotate_building = (attached != 0u);
        p->has_selection = query_has_selection(p);
    } else {
        p->last_menu_frame = p->frame_count;
        p->placing_building = false;
        p->can_rotate_building = false;
        p->has_selection = false;
    }

    // Auto-trigger soft keyboard ONLY when GuiTextEditCtrl / SLTextEditControl has focus
    uint32_t responder = mem_rd32(p->cpu.mem, canvas_va + 0xa8u);
    if (responder && is_text_edit_ctrl(p, responder)) {
        p->ime_visible = true;
        p->ime_box_va = responder;
        compute_ctrl_global_rect(p, responder, canvas_va, &p->ime_x, &p->ime_y, &p->ime_w, &p->ime_h);
        read_text_edit_buffer(p, responder, p->ime_text, sizeof(p->ime_text));
    } else {
        p->ime_visible = false;
        p->ime_box_va = 0u;
        p->ime_text[0] = '\0';
    }

    ww4_hooks_apply_camera_pad(p);
}

uint32_t ww_get_ui_state(WWProcess* p) {
    if (!p) return 0u;
    uint32_t flags = 0u;
    if (p->ime_visible) flags |= WW_STATE_IME_VISIBLE;
    if (p->ime_numeric) flags |= WW_STATE_IME_NUMERIC;
    if (p->exited || atomic_load(&p->quit_requested)) flags |= WW_STATE_QUIT;
    if (p->in_gameplay_gui) flags |= WW_STATE_IN_GAME;
    if (p->first_nonblack_presented) flags |= WW_STATE_FIRST_FRAME;
    if (p->placing_building) flags |= WW_STATE_PLACING_BLDG;
    if (p->can_rotate_building) flags |= WW_STATE_CAN_ROTATE_BLDG;
    if (p->has_selection) flags |= WW_STATE_HAS_SELECTION;
    return flags;
}

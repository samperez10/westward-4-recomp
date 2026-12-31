/* Unit tests for Westward IV: All Aboard! runtime shims (Gate 3):
 *   - SIMD shifts & NEON helpers
 *   - Guest heap alloc/realloc/free
 *   - Win32 / unicows ABI, USER32!GetTopWindow, Fls*, semaphores, noreturn ExitProcess/TerminateProcess/ExitThread
 *   - COM / OLEAUT32 (CoCreateInstance offline stub, SysAllocString, SysFreeString, VariantClear)
 *   - SHELL32 + unicows (SHGetSpecialFolderLocation, SHGetPathFromIDListW, CoTaskMemFree)
 *   - WSOCK32 offline errors, IMM32, legacy 3dfx glide2x rejection
 *   - WW4 VFS (case-insensitive paths, writable save overlay, $DownloadPath overlay & wildcard enum)
 *   - OpenAL -> miniaudio (128 voices / 2048 buffers, real PCM mixing RMS verification, pause/resume)
 *   - Crash guards, verified WW4 PE bounds (0x00400000..0x00A7C000), Hor+ widescreen hooks, keyboard mapping
 */
#define _GNU_SOURCE
#include "ww4_host.h"
#include "ww4_simd.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>

static int g_pass = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "[SHIM FAIL] %s:%d: %s\n", __FILE__, __LINE__, (msg)); \
        exit(1); \
    } \
    g_pass++; \
} while (0)

// Stubs for lifted dispatch when linking standalone shim_tests
void ww4_exe_dispatch(CpuContext* ctx, uint32_t va) { (void)ctx; (void)va; }
void (*ww4_exe_resolve(uint32_t va))(CpuContext*) { (void)va; return NULL; }
void recomp_run_entry(CpuContext* ctx) { (void)ctx; }

static uint32_t push_u32(WWProcess* p, uint32_t v) {
    p->cpu.esp -= 4u;
    mem_wr32(p->cpu.mem, p->cpu.esp, v);
    return p->cpu.esp;
}

static uint32_t call_stdcall_thunk(WWProcess* p, const char* dll, const char* sym,
                                   const uint32_t* args, uint32_t nargs, uint32_t* out_esp_delta) {
    uint32_t va = ww_register_thunk(p, dll, sym);
    CHECK(va >= WW_THUNK_BASE, "thunk registration failed");
    uint32_t esp_before = p->cpu.esp;
    for (int i = (int)nargs - 1; i >= 0; i--) {
        push_u32(p, args[i]);
    }
    push_u32(p, 0x00401234u);
    recomp_import_call(&p->cpu, va, dll, sym);
    *out_esp_delta = p->cpu.esp - esp_before;
    return p->cpu.eax;
}

static uint32_t call_cdecl_thunk(WWProcess* p, const char* dll, const char* sym,
                                 const uint32_t* args, uint32_t nargs) {
    uint32_t va = ww_register_thunk(p, dll, sym);
    CHECK(va >= WW_THUNK_BASE, "cdecl thunk registration failed");
    uint32_t esp_before = p->cpu.esp;
    for (int i = (int)nargs - 1; i >= 0; i--) {
        push_u32(p, args[i]);
    }
    push_u32(p, 0x00401234u);
    recomp_import_call(&p->cpu, va, dll, sym);
    CHECK(p->cpu.esp == esp_before - nargs * 4u, "cdecl caller-cleans stack balance");
    p->cpu.esp = esp_before;
    return p->cpu.eax;
}

static void test_simd_shifts(void) {
    uint64_t val = 0x0123456789ABCDEFULL;
    uint64_t cnt = 24ULL;
    simd_psrlq(&val, simd_shift_count(&cnt), 8);
    CHECK(val == 0x0000000123456789ULL, "simd_psrlq mem count 24");

    simd_psllq(&val, simd_shift_count(&cnt), 8);
    CHECK(val == 0x0123456789000000ULL, "simd_psllq mem count 24");

    uint64_t big_cnt = 99ULL;
    simd_psrlq(&val, simd_shift_count(&big_cnt), 8);
    CHECK(val == 0ULL, "simd_psrlq clamp >=64");

    int16_t words[4] = { -16, 32, -100, 1024 };
    uint64_t sc = 2ULL;
    simd_psraw(words, simd_shift_count(&sc), 8);
    CHECK(words[0] == -4 && words[1] == 8 && words[2] == -25 && words[3] == 256,
          "simd_psraw reg count 2");
}

static void test_heap(WWProcess* p) {
    uint32_t a = ww_heap_alloc(p, 128, true);
    CHECK(a >= WW_HEAP_START && a < WW_HEAP_LIMIT, "heap alloc 128");
    CHECK(ww_heap_size(p, a) >= 128, "heap size >= 128");
    memset(p->cpu.mem + a, 0x5A, 128);

    uint32_t b = ww_heap_realloc(p, a, 512, true);
    CHECK(b >= WW_HEAP_START, "heap realloc 512");
    CHECK(p->cpu.mem[b] == 0x5A && p->cpu.mem[b + 127] == 0x5A, "heap realloc preserved bytes");
    CHECK(p->cpu.mem[b + 128] == 0x00 && p->cpu.mem[b + 511] == 0x00, "heap realloc zeroed tail");
    CHECK(ww_heap_free(p, b), "heap free");
}

static void test_win32_and_unicows_abi(WWProcess* p) {
    uint32_t delta = 999;

    // 0. WW4 new static import: USER32!GetTopWindow
    uint32_t gtw_null[1] = { 0u };
    uint32_t top0 = call_stdcall_thunk(p, "USER32.dll", "GetTopWindow", gtw_null, 1, &delta);
    CHECK(top0 == p->main_hwnd && delta == 0u, "USER32!GetTopWindow(NULL) returns main_hwnd");
    uint32_t gtw_child[1] = { p->main_hwnd };
    uint32_t top1 = call_stdcall_thunk(p, "USER32.dll", "GetTopWindow", gtw_child, 1, &delta);
    CHECK(top1 == 0u && delta == 0u, "USER32!GetTopWindow(main_hwnd) returns 0 (childless)");

    // 1. unicows!GetStringTypeW 4-arg stdcall
    uint32_t src_va = ww_heap_alloc(p, 32, true);
    uint32_t dst_va = ww_heap_alloc(p, 32, true);
    mem_wr16(p->cpu.mem, src_va + 0, 'A');
    mem_wr16(p->cpu.mem, src_va + 2, '9');
    mem_wr16(p->cpu.mem, src_va + 4, ' ');
    uint32_t gst_args[4] = { 1u, src_va, 3u, dst_va };
    uint32_t ok = call_stdcall_thunk(p, "unicows.dll", "GetStringTypeW", gst_args, 4, &delta);
    CHECK(ok == 1u && delta == 0u, "unicows!GetStringTypeW 4-arg stdcall stack balance");
    CHECK((mem_rd16(p->cpu.mem, dst_va + 0) & 0x0001u) != 0, "GetStringTypeW 'A' is C1_UPPER");
    CHECK((mem_rd16(p->cpu.mem, dst_va + 2) & 0x0004u) != 0, "GetStringTypeW '9' is C1_DIGIT");
    CHECK((mem_rd16(p->cpu.mem, dst_va + 4) & 0x0008u) != 0, "GetStringTypeW ' ' is C1_SPACE");

    // 2. FlsAlloc / FlsSetValue / FlsGetValue / FlsFree
    uint32_t fls_alloc_arg[1] = { 0u };
    uint32_t slot = call_stdcall_thunk(p, "KERNEL32.DLL", "FlsAlloc", fls_alloc_arg, 1, &delta);
    CHECK(slot != 0xFFFFFFFFu && delta == 0u, "FlsAlloc valid slot");
    uint32_t fls_set_args[2] = { slot, 0xCAFEBABEu };
    ok = call_stdcall_thunk(p, "KERNEL32.DLL", "FlsSetValue", fls_set_args, 2, &delta);
    CHECK(ok == 1u && delta == 0u, "FlsSetValue");
    uint32_t fls_get_args[1] = { slot };
    uint32_t got = call_stdcall_thunk(p, "KERNEL32.DLL", "FlsGetValue", fls_get_args, 1, &delta);
    CHECK(got == 0xCAFEBABEu && delta == 0u, "FlsGetValue roundtrip");
    ok = call_stdcall_thunk(p, "KERNEL32.DLL", "FlsFree", fls_get_args, 1, &delta);
    CHECK(ok == 1u && delta == 0u, "FlsFree");

    // 3. Semaphore counting
    uint32_t sem_args[4] = { 0u, 0u, 4u, 0u };
    uint32_t hsem = call_stdcall_thunk(p, "unicows.dll", "CreateSemaphoreW", sem_args, 4, &delta);
    CHECK(hsem != 0u && delta == 0u, "CreateSemaphoreW");
    uint32_t prev_va = ww_heap_alloc(p, 8, true);
    uint32_t rel_args[3] = { hsem, 2u, prev_va };
    ok = call_stdcall_thunk(p, "KERNEL32.DLL", "ReleaseSemaphore", rel_args, 3, &delta);
    CHECK(ok == 1u && mem_rd32(p->cpu.mem, prev_va) == 0u && delta == 0u, "ReleaseSemaphore");
    uint32_t wait_args[2] = { hsem, 0u };
    uint32_t w1 = call_stdcall_thunk(p, "KERNEL32.DLL", "WaitForSingleObject", wait_args, 2, &delta);
    uint32_t w2 = call_stdcall_thunk(p, "KERNEL32.DLL", "WaitForSingleObject", wait_args, 2, &delta);
    uint32_t w3 = call_stdcall_thunk(p, "KERNEL32.DLL", "WaitForSingleObject", wait_args, 2, &delta);
    CHECK(w1 == 0u && w2 == 0u && w3 == 0x00000102u, "Semaphore count 2->1->0->TIMEOUT");

    // 4. Legacy 3dfx glide2x rejection
    uint32_t glide_str = ww_heap_alloc(p, 32, true);
    memcpy(p->cpu.mem + glide_str, "glide2x.dll", 12);
    uint32_t ll_arg[1] = { glide_str };
    uint32_t hmod = call_stdcall_thunk(p, "kernel32.dll", "LoadLibraryA", ll_arg, 1, &delta);
    CHECK(hmod == 0u && delta == 0u, "LoadLibraryA(glide2x.dll) cleanly rejected");

    // 5. Noreturn API unwind via ExitProcess(0)
    p->exit_jb_valid = true;
    p->exited = false;
    p->exit_code = -1;
    p->last_error[0] = '\0';
    if (setjmp(p->exit_jb) == 0) {
        uint32_t ep_args[1] = { 0u };
        call_stdcall_thunk(p, "KERNEL32.DLL", "ExitProcess", ep_args, 1, &delta);
        CHECK(false, "ExitProcess must never return");
    }
    p->exit_jb_valid = false;
    CHECK(p->exited && p->exit_code == 0 && p->last_error[0] == '\0', "ExitProcess(0) clean silent exit");
    p->exited = false;

    // 6. TerminateProcess populates last_error
    p->exit_jb_valid = true;
    p->exited = false;
    p->last_error[0] = '\0';
    if (setjmp(p->exit_jb) == 0) {
        uint32_t tp_args[2] = { 0xFFFFFFFFu, 0xC0000409u };
        call_stdcall_thunk(p, "KERNEL32.DLL", "TerminateProcess", tp_args, 2, &delta);
        CHECK(false, "TerminateProcess must never return");
    }
    p->exit_jb_valid = false;
    CHECK(p->exited && p->last_error[0] != '\0', "TerminateProcess populates last_error");
    p->exited = false;
    p->last_error[0] = '\0';

    // 7. Worker ExitThread unwinds worker_jb only
    p->worker_jb_valid = true;
    p->exited = false;
    bool worker_returned = false;
    if (setjmp(p->worker_jb) == 0) {
        uint32_t et_args[1] = { 0u };
        call_stdcall_thunk(p, "KERNEL32.DLL", "ExitThread", et_args, 1, &delta);
        CHECK(false, "ExitThread must unwind worker_jb");
    } else {
        worker_returned = true;
    }
    p->worker_jb_valid = false;
    CHECK(worker_returned && !p->exited, "ExitThread inside worker unwinds worker only");
}

static void test_ww4_com_shell_and_kernel_imports(WWProcess* p) {
    uint32_t delta = 999;

    // 1. kernel32!lstrlen & LockResource
    uint32_t s_va = ww_heap_alloc(p, 32, true);
    memcpy(p->cpu.mem + s_va, "AllAboard", 10);
    uint32_t a1[1] = { s_va };
    CHECK(call_stdcall_thunk(p, "kernel32.dll", "lstrlen", a1, 1, &delta) == 9u && delta == 0u,
          "kernel32!lstrlen returns 9");
    uint32_t a_null[1] = { 0u };
    CHECK(call_stdcall_thunk(p, "kernel32.dll", "lstrlen", a_null, 1, &delta) == 0u && delta == 0u,
          "kernel32!lstrlen(NULL) returns 0");
    CHECK(call_stdcall_thunk(p, "kernel32.dll", "LockResource", a1, 1, &delta) == s_va && delta == 0u,
          "kernel32!LockResource returns handle");

    // 2. SHELL32!SHGetSpecialFolderLocation(0x8023) -> unicows!SHGetPathFromIDListW -> C:\Westward4Download
    uint32_t ppidl = ww_heap_alloc(p, 8, true);
    uint32_t wbuf  = ww_heap_alloc(p, 520, true);
    uint32_t sh_args[3] = { 0u, 0x8023u /* CSIDL_COMMON_APPDATA | CREATE */, ppidl };
    uint32_t hr = call_stdcall_thunk(p, "SHELL32.dll", "SHGetSpecialFolderLocation", sh_args, 3, &delta);
    uint32_t pidl = mem_rd32(p->cpu.mem, ppidl);
    CHECK(hr == 0u && pidl != 0u && delta == 0u, "SHGetSpecialFolderLocation(0x8023) S_OK");
    uint32_t gp_args[2] = { pidl, wbuf };
    uint32_t ok = call_stdcall_thunk(p, "unicows.dll", "SHGetPathFromIDListW", gp_args, 2, &delta);
    char out_path[256] = "";
    read_wstr(&p->cpu, wbuf, out_path, sizeof(out_path));
    CHECK(ok == 1u && delta == 0u && strcmp(out_path, "C:\\Westward4Download") == 0,
          "unicows!SHGetPathFromIDListW(CSIDL_COMMON_APPDATA) == C:\\Westward4Download");
    uint32_t free_pidl[1] = { pidl };
    call_stdcall_thunk(p, "ole32.dll", "CoTaskMemFree", free_pidl, 1, &delta);
    CHECK(delta == 0u, "ole32!CoTaskMemFree stack balance");

    // 3. SHGetSpecialFolderLocation(CSIDL_PERSONAL = 0x05) -> C:\Westward4Save
    uint32_t sh_save[3] = { 0u, 0x05u, ppidl };
    hr = call_stdcall_thunk(p, "SHELL32.dll", "SHGetSpecialFolderLocation", sh_save, 3, &delta);
    pidl = mem_rd32(p->cpu.mem, ppidl);
    CHECK(hr == 0u && pidl != 0u, "SHGetSpecialFolderLocation(0x05) S_OK");
    uint32_t gp_save[2] = { pidl, wbuf };
    call_stdcall_thunk(p, "SHELL32.dll", "SHGetPathFromIDListA", gp_save, 2, &delta);
    read_cstr(&p->cpu, wbuf, out_path, sizeof(out_path));
    CHECK(delta == 0u && strcmp(out_path, "C:\\Westward4Save") == 0,
          "SHELL32!SHGetPathFromIDListA(CSIDL_PERSONAL) == C:\\Westward4Save");

    // 4. ole32!CoCreateInstance zeroes *ppv and returns REGDB_E_CLASSNOTREG (clean offline mode)
    uint32_t ppv = ww_heap_alloc(p, 8, true);
    mem_wr32(p->cpu.mem, ppv, 0xDEADBEEFu);
    uint32_t cc_args[5] = { 0u, 0u, 7u, 0u, ppv };
    hr = call_stdcall_thunk(p, "ole32.dll", "CoCreateInstance", cc_args, 5, &delta);
    CHECK(hr == 0x80040154u && mem_rd32(p->cpu.mem, ppv) == 0u && delta == 0u,
          "CoCreateInstance zeroes *ppv and returns REGDB_E_CLASSNOTREG");

    // 5. OLEAUT32!SysAllocString / SysFreeString / VariantClear
    uint32_t wsrc = ww_heap_alloc(p, 32, true);
    mem_wr16(p->cpu.mem, wsrc + 0, 'W');
    mem_wr16(p->cpu.mem, wsrc + 2, 'W');
    mem_wr16(p->cpu.mem, wsrc + 4, '4');
    mem_wr16(p->cpu.mem, wsrc + 6, 0);
    uint32_t sa_args[1] = { wsrc };
    uint32_t bstr = call_stdcall_thunk(p, "OLEAUT32.dll", "SysAllocString", sa_args, 1, &delta);
    CHECK(bstr >= WW_HEAP_START + 4u && delta == 0u, "SysAllocString allocates BSTR");
    CHECK(mem_rd32(p->cpu.mem, bstr - 4u) == 6u, "SysAllocString byte-length prefix == 6");
    CHECK(mem_rd16(p->cpu.mem, bstr + 4u) == '4' && mem_rd16(p->cpu.mem, bstr + 6u) == 0u,
          "SysAllocString preserves UTF-16LE chars + NUL");

    uint32_t var_va = ww_heap_alloc(p, 16, true);
    mem_wr16(p->cpu.mem, var_va + 0u, 8u); // VT_BSTR
    mem_wr32(p->cpu.mem, var_va + 8u, bstr);
    uint32_t vc_args[1] = { var_va };
    hr = call_stdcall_thunk(p, "OLEAUT32.dll", "VariantClear", vc_args, 1, &delta);
    CHECK(hr == 0u && mem_rd16(p->cpu.mem, var_va) == 0u && delta == 0u,
          "VariantClear clears VT_BSTR and returns S_OK");

    uint32_t bstr2 = call_stdcall_thunk(p, "OLEAUT32.dll", "SysAllocString", sa_args, 1, &delta);
    uint32_t sf_args[1] = { bstr2 };
    call_stdcall_thunk(p, "OLEAUT32.dll", "SysFreeString", sf_args, 1, &delta);
    CHECK(delta == 0u, "SysFreeString frees BSTR cleanly");
}

static void test_ww4_vfs_and_downloads(WWProcess* p, const char* tmp_base) {
    char fl_root[512], lvl_dir[512], d0[512], d1[512], f0[512], f1[512];
    snprintf(fl_root, sizeof(fl_root), "%s/ww4_shim_fl", tmp_base);
    snprintf(lvl_dir, sizeof(lvl_dir), "%s/IronHorsePass", fl_root);
    snprintf(d0, sizeof(d0), "%s/$0", lvl_dir);
    snprintf(d1, sizeof(d1), "%s/$1", lvl_dir);
    mkdir(fl_root, 0755);
    mkdir(lvl_dir, 0755);
    mkdir(d0, 0755);
    mkdir(d1, 0755);
    snprintf(f0, sizeof(f0), "%s/main.cs.dso", d0);
    snprintf(f1, sizeof(f1), "%s/Iron Horse Pass.mis.dso", d1);
    FILE* fp = fopen(f0, "wb"); CHECK(fp != NULL, "create mock $0/main.cs.dso"); fwrite("DSO", 1, 3, fp); fclose(fp);
    fp = fopen(f1, "wb"); CHECK(fp != NULL, "create mock $1/Iron Horse Pass.mis.dso"); fwrite("MIS", 1, 3, fp); fclose(fp);

    ww_vfs_mount_freelevels(p, fl_root);

    bool is_dir = false;
    CHECK(ww_vfs_exists(p, "C:/Westward4Download/Sandlot Games/Westward IV/main.cs.dso", &is_dir) && !is_dir,
          "VFS resolves $DownloadPath/main.cs.dso");
    CHECK(ww_vfs_exists(p, "C:/Westward4Download/Sandlot Games/Westward IV/Sandbox/Iron Horse Pass.mis.dso", &is_dir) && !is_dir,
          "VFS resolves $DownloadPath/Sandbox/Iron Horse Pass.mis.dso");
    CHECK(ww_vfs_exists(p, "C:/Westward4Download/Sandlot Games/Westward IV/Sandbox", &is_dir) && is_dir,
          "VFS resolves $DownloadPath/Sandbox directory");

    WWFindHandle fh;
    memset(&fh, 0, sizeof(fh));
    CHECK(ww_vfs_list_dir(p, "C:/Westward4Download/Sandlot Games/Westward IV/Sandbox", "*.mis.dso", &fh) && fh.count == 1,
          "VFS wildcard FindFirstFileA finds mounted *.mis.dso");
    for (size_t i = 0; i < fh.count; i++) free(fh.names[i]);
    free(fh.names); free(fh.is_dirs); free(fh.sizes);
}

static void test_runtime_crash_guards(WWProcess* p) {
    uint32_t str_va = ww_heap_alloc(p, 32, true);
    memcpy(p->cpu.mem + str_va, "Westward4", 10);
    p->cpu.eax = 0u;
    p->cpu.edi = str_va;
    p->cpu.ecx = 0xFFFFFFFFu;
    p->cpu.eflags = 0u;
    op_repne_scasb(&p->cpu);
    CHECK(p->cpu.edi == str_va + 10u && p->cpu.ecx == 0xFFFFFFFFu - 10u && cc_zf(&p->cpu),
          "Bounded op_repne_scasb finds NUL with ecx=0xFFFFFFFF");

    // alu_div32(0) traps cleanly
    p->exit_jb_valid = true;
    p->exited = false;
    p->last_error[0] = '\0';
    p->cpu.eax = 100u;
    p->cpu.edx = 0u;
    if (setjmp(p->exit_jb) == 0) {
        alu_div32(&p->cpu, 0u);
        CHECK(false, "alu_div32(0) must trap cleanly");
    }
    p->exit_jb_valid = false;
    CHECK(p->exited && strstr(p->last_error, "divide by zero") != NULL, "alu_div32(0) traps cleanly");
    p->exited = false;
    p->last_error[0] = '\0';

    // Exact PE bounds of Westward_IV.exe (0x00400000..0x00A7C000)
    CHECK(!ww4_hooks_va_readable(p, 0x003FFFFCu, 4u), "Unmapped VA below image base rejected");
    CHECK(ww4_hooks_va_readable(p, 0x00400000u, 4u),  "Mapped PE header 0x400000 accepted");
    CHECK(ww4_hooks_va_readable(p, 0x007DE000u, 4u),  ".rdata start 0x7DE000 accepted");
    CHECK(ww4_hooks_va_readable(p, 0x00A32000u, 4u),  ".rsrc start 0xA32000 accepted");
    CHECK(!ww4_hooks_va_readable(p, 0x00A7C000u, 4u), "Unmapped VA above image rejected");
    CHECK(ww4_hooks_va_readable(p, str_va, 16u),      "Allocated heap ptr accepted");
    CHECK(!ww4_hooks_va_readable(p, p->heap_next + 0x1000u, 4u), "Unallocated VA above heap_next rejected");

    // Universal __RTDynamicCast validator & CRT SEH read-probe (0x00737835 / 0x0074eb71)
    uint32_t obj_va = ww_heap_alloc(p, 64, true);
    mem_wr32(p->cpu.mem, obj_va, 0x00000001u);
    CHECK(!ww4_rtti_inptr_valid(&p->cpu, 0u), "RTTI rejects NULL inptr");
    CHECK(!ww4_rtti_inptr_valid(&p->cpu, obj_va), "RTTI rejects *inptr==1");
    CHECK(!ww4_rtti_inptr_valid(&p->cpu, 0xDEADBEEFu), "RTTI rejects unmapped inptr");
    CHECK(ww4_seh_probe_read32(&p->cpu, obj_va) == 1u, "SEH probe returns 1 for readable ptr");
    CHECK(ww4_seh_probe_read32(&p->cpu, 0u) == 0u, "SEH probe returns 0 for NULL");
    CHECK(ww4_seh_probe_read32(&p->cpu, 0xDEADBEEFu) == 0u, "SEH probe returns 0 for unmapped ptr");

    // Verify WW4 Canvas / PlayGui / IME / Hor+ widescreen hooks (0x0095afa8 / 0x009f9294 / 0x008ce6a0)
    ww_guest_protect_rw(p, 0x0095a000u, 0x2000u);
    ww_guest_protect_rw(p, 0x00954000u, 0x1000u);
    ww_guest_protect_rw(p, 0x009f9000u, 0x1000u);
    ww_guest_protect_rw(p, 0x008ce000u, 0x1000u);
    uint32_t canvas_va = ww_heap_alloc(p, 0x120, true);
    uint32_t list_va   = ww_heap_alloc(p, 32, true);
    uint32_t play_va   = ww_heap_alloc(p, 0x220, true);
    uint32_t name_play = ww_heap_alloc(p, 16, true);
    uint32_t name_menu = ww_heap_alloc(p, 16, true);
    memcpy(p->cpu.mem + name_play, "PlayGui", 8);
    memcpy(p->cpu.mem + name_menu, "MainMenuGui", 12);
    mem_wr32(p->cpu.mem, 0x0095afa8u, canvas_va);
    mem_wr32(p->cpu.mem, canvas_va + 0x38u, 1u);
    mem_wr32(p->cpu.mem, canvas_va + 0x40u, list_va);
    mem_wr32(p->cpu.mem, list_va, play_va);
    mem_wr32(p->cpu.mem, play_va + 0x08u, name_play);
    mem_wr_f32(p->cpu.mem, play_va + 0x1f0u, 0.78539816f);
    mem_wr32(p->cpu.mem, WW4_VA_WINDOW_W, 1024u);
    mem_wr32(p->cpu.mem, WW4_VA_WINDOW_H, 768u);
    mem_wr_f32(p->cpu.mem, 0x008ce6b0u, 800.0f);
    mem_wr_f32(p->cpu.mem, 0x008ce6b4u, 600.0f);
    mem_wr_f32(p->cpu.mem, 0x008ce6b8u, 1024.0f);
    mem_wr_f32(p->cpu.mem, 0x008ce6bcu, 768.0f);
    atomic_store(&p->wide_game_w, 1366);
    ww4_hooks_pre_render(p);
    CHECK(mem_rd32(p->cpu.mem, WW4_VA_WINDOW_W) == 1366u && p->screen_w == 1366,
          "WW4 PlayGui Hor+ widens windowSize.x to 1366");
    float wide_fov = mem_rd_f32(p->cpu.mem, play_va + 0x1dcu);
    CHECK(wide_fov > 57.0f && wide_fov < 59.0f, "WW4 PlayGui Hor+ mForceFOV widens 45 -> ~57.8 deg");
    mem_wr32(p->cpu.mem, play_va + 0x08u, name_menu);
    ww4_hooks_pre_render(p);
    CHECK(mem_rd32(p->cpu.mem, WW4_VA_WINDOW_W) == 1024u && p->screen_w == 1024,
          "WW4 MainMenuGui snaps windowSize.x back to 1024");
    mem_wr32(p->cpu.mem, 0x0095afa8u, 0u);
    atomic_store(&p->wide_game_w, 0);
}

static void test_gl_and_al_abi(WWProcess* p) {
    uint32_t delta = 999;

    double vals[6] = { 0.0, 1024.0, 768.0, 0.0, -1.0, 1.0 };
    uint32_t args[12];
    memcpy(args, vals, sizeof(vals));
    call_stdcall_thunk(p, "opengl2d3d.dll", "_glOrtho@48", args, 12, &delta);
    CHECK(delta == 0u, "opengl2d3d!_glOrtho@48 popped 48 bytes");

    // OpenAL device/context + PCM buffer + headless RMS mix verification
    uint32_t dev_arg[1] = { 0u };
    uint32_t dev = call_cdecl_thunk(p, "OpenAL32.dll", "alcOpenDevice", dev_arg, 1);
    CHECK(dev != 0u, "alcOpenDevice returns handle");
    uint32_t ctx_args[2] = { dev, 0u };
    uint32_t alctx = call_cdecl_thunk(p, "OpenAL32.dll", "alcCreateContext", ctx_args, 2);
    CHECK(alctx != 0u, "alcCreateContext returns handle");
    uint32_t mc_arg[1] = { alctx };
    CHECK(call_cdecl_thunk(p, "OpenAL32.dll", "alcMakeContextCurrent", mc_arg, 1) == 1u,
          "alcMakeContextCurrent succeeds");

    uint32_t buf_va = ww_heap_alloc(p, 16, true);
    uint32_t gb_args[2] = { 2u, buf_va };
    call_cdecl_thunk(p, "OpenAL32.dll", "alGenBuffers", gb_args, 2);
    uint32_t b0 = mem_rd32(p->cpu.mem, buf_va);
    uint32_t b1 = mem_rd32(p->cpu.mem, buf_va + 4);
    CHECK(b0 > 0 && b1 > 0 && b0 != b1, "alGenBuffers allocated 2 distinct buffer IDs");

    // Upload a 440Hz sine wave into b0 and verify ww4_al_mix_headless produces non-zero RMS!
    uint32_t pcm_va = ww_heap_alloc(p, 2048 * 2, true);
    for (int i = 0; i < 2048; i++) {
        int16_t s = (int16_t)(16000.0 * sin(2.0 * 3.14159265 * 440.0 * (double)i / 44100.0));
        mem_wr16(p->cpu.mem, pcm_va + (uint32_t)(i * 2), (uint16_t)s);
    }
    uint32_t bd_args[5] = { b0, 0x1101u /* AL_FORMAT_MONO16 */, pcm_va, 2048u * 2u, 44100u };
    call_cdecl_thunk(p, "OpenAL32.dll", "alBufferData", bd_args, 5);

    uint32_t src_va = ww_heap_alloc(p, 8, true);
    uint32_t gs_args[2] = { 1u, src_va };
    call_cdecl_thunk(p, "OpenAL32.dll", "alGenSources", gs_args, 2);
    uint32_t sid = mem_rd32(p->cpu.mem, src_va);
    CHECK(sid > 0, "alGenSources allocated source");

    uint32_t si_buf[3] = { sid, 0x1009u /* AL_BUFFER */, b0 };
    call_cdecl_thunk(p, "OpenAL32.dll", "alSourcei", si_buf, 3);
    uint32_t si_rel[3] = { sid, 0x0202u /* AL_SOURCE_RELATIVE */, 1u };
    call_cdecl_thunk(p, "OpenAL32.dll", "alSourcei", si_rel, 3);
    uint32_t sp_arg[1] = { sid };
    call_cdecl_thunk(p, "OpenAL32.dll", "alSourcePlay", sp_arg, 1);

    float rms = ww4_al_mix_headless(p, 512u);
    CHECK(rms > 0.1f, "ww4_al_mix_headless produces non-silent PCM RMS > 0.1");

    // Pause silences output cleanly, resume restores it
    ww4_al_set_paused(p, true);
    CHECK(ww4_al_mix_headless(p, 256u) == 0.0f, "al_set_paused(true) produces silence");
    ww4_al_set_paused(p, false);
}

static void test_keyboard_mapping(WWProcess* p) {
    uint32_t d = 0;
    uint32_t a[2] = { 0x13u, 1u };
    CHECK(call_stdcall_thunk(p, "USER32.dll", "MapVirtualKeyW", a, 2, &d) == (uint32_t)'R' && d == 0,
          "MapVirtualKeyW(0x13, VSC_TO_VK) == 'R'");
    uint32_t ks_va  = ww_heap_alloc(p, 256, true);
    uint32_t out_va = ww_heap_alloc(p, 16, true);
    uint32_t ta[5] = { (uint32_t)'R', 0x13u, ks_va, out_va, 0u };
    CHECK(call_stdcall_thunk(p, "USER32.dll", "ToAscii", ta, 5, &d) == 1u &&
          mem_rd16(p->cpu.mem, out_va) == (uint16_t)'r' && d == 0,
          "ToAscii('R', unshifted) -> 'r'");
}

int main(void) {
    test_simd_shifts();

    uint8_t* arena = (uint8_t*)mmap(NULL, 0x100000000ULL, PROT_NONE,
                                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    CHECK(arena != MAP_FAILED, "mmap 4GB arena");

    WWProcess* p = (WWProcess*)calloc(1, sizeof(WWProcess));
    CHECK(p != NULL, "alloc WWProcess");
    const char* tmp = getenv("TMPDIR");
    if (!tmp || !tmp[0]) tmp = "/tmp";
    char save_dir[256];
    snprintf(save_dir, sizeof(save_dir), "%s/ww4_shim_saves", tmp);
    mkdir(save_dir, 0755);
    CHECK(ww_process_init(p, arena, tmp, save_dir, NULL), "ww_process_init");
    p->headless_fast = true;

    test_heap(p);
    test_win32_and_unicows_abi(p);
    test_ww4_com_shell_and_kernel_imports(p);
    test_ww4_vfs_and_downloads(p, tmp);
    test_runtime_crash_guards(p);
    test_gl_and_al_abi(p);
    test_keyboard_mapping(p);

    ww_process_shutdown(p);
    free(p);
    munmap(arena, 0x100000000ULL);
    printf("[SHIM PASS] All %d assertions passed!\n", g_pass);
    return 0;
}

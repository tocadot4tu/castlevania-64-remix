/* test only (CV64_PROF=file): where a slow drawing (over 5 ms) spends its time */
static HANDLE s_prThread; static volatile LONGLONG s_prStart; static bool s_prOn; static FILE* s_prF;
static DWORD WINAPI ProfLoop(LPVOID) {
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); typedef DWORD (WINAPI *TB)(UINT); TB tb = (TB)GetProcAddress(LoadLibraryA("winmm.dll"), "timeBeginPeriod"); if (tb) tb(1);
    for (;;) { Sleep(1); LONGLONG st = s_prStart; LARGE_INTEGER n; QueryPerformanceCounter(&n); if (!st || (n.QuadPart - st) * 1000 / f.QuadPart < 4) continue;
        if (SuspendThread(s_prThread) == (DWORD)-1) continue; CONTEXT c; c.ContextFlags = CONTEXT_FULL; DWORD64 pc[24]; int k = 0; DWORD64 stk[1024]; SIZE_T got = 0;
        if (GetThreadContext(s_prThread, &c)) { pc[k++] = c.Rip; ReadProcessMemory(GetCurrentProcess(), (void*)c.Rsp, stk, sizeof stk, &got); }
        ResumeThread(s_prThread); HMODULE m = NULL; char nm[MAX_PATH] = "?"; if (k) { GetModuleHandleExA(6, (LPCSTR)pc[0], &m); if (m) GetModuleFileNameA(m, nm, MAX_PATH); char* b = strrchr(nm, '\\');
            fprintf(s_prF, "%s+%llX |", b ? b + 1 : nm, m ? pc[0] - (DWORD64)m : pc[0]); int o = 0; for (SIZE_T i = 0; i < got / 8 && o < 14; ++i) { DWORD64 v = stk[i]; if (v > s_exe_base + 0x1000 && v < s_exe_base + 0x17C000) { fprintf(s_prF, " %llX", v - s_exe_base); ++o; } } fputc('\n', s_prF); } } }
static void ProfIn() { static int init; if (!init) { init = 1; char p[MAX_PATH]; if (GetEnvironmentVariableA("CV64_PROF", p, sizeof p) && (s_prF = fopen(p, "w"))) { DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_prThread, 0, FALSE, DUPLICATE_SAME_ACCESS); s_prOn = true; CloseHandle(CreateThread(NULL, 0, ProfLoop, NULL, 0, NULL)); } }
    if (s_prOn) { LARGE_INTEGER t; QueryPerformanceCounter(&t); s_prStart = t.QuadPart; } }
static void ProfOut() { if (s_prOn) { s_prStart = 0; static int n; if (!(++n & 63)) fflush(s_prF); } }

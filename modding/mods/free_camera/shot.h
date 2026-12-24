/* Print Screen: the game saves its own picture in capturas\ and leaves it in the clipboard.
 * Included by free_camera.cpp; called last, when everything is already drawn. */
struct ShotJob { int W, H, row; std::vector<unsigned char> px; bool clip; char path[MAX_PATH]; };
static volatile LONG s_shotBusy;
static bool ShotPng(const ShotJob& j) {
    HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED); bool ok = false; wchar_t wp[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, j.path, -1, wp, MAX_PATH);
    IWICImagingFactory* f = nullptr; IWICStream* s = nullptr; IWICBitmapEncoder* e = nullptr; IWICBitmapFrameEncode* fr = nullptr; WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR;
    std::vector<unsigned char> up(j.px.size()); for (int y = 0; y < j.H; ++y) memcpy(&up[(size_t)y * j.row], &j.px[(size_t)(j.H - 1 - y) * j.row], j.row);
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f)) && SUCCEEDED(f->CreateStream(&s)) && SUCCEEDED(s->InitializeFromFilename(wp, GENERIC_WRITE)) &&
        SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e)) && SUCCEEDED(e->Initialize(s, WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) &&
        SUCCEEDED(fr->SetSize(j.W, j.H)) && SUCCEEDED(fr->SetPixelFormat(&pf)) && IsEqualGUID(pf, GUID_WICPixelFormat24bppBGR) && SUCCEEDED(fr->WritePixels(j.H, j.row, (UINT)up.size(), up.data())) && SUCCEEDED(fr->Commit()) && SUCCEEDED(e->Commit())) ok = true;
    if (fr) fr->Release(); if (e) e->Release(); if (s) s->Release(); if (f) f->Release(); if (SUCCEEDED(co)) CoUninitialize(); return ok;
}
static DWORD WINAPI ShotThread(void* p) {
    ShotJob* j = (ShotJob*)p; bool ok = ShotPng(*j), cl = false;
    if (j->clip) { Sleep(250);      /* Windows puts its own copy there first */
        BITMAPINFOHEADER ih = {}; ih.biSize = sizeof ih; ih.biWidth = j->W; ih.biHeight = j->H; ih.biPlanes = 1; ih.biBitCount = 24; ih.biSizeImage = (DWORD)j->px.size();
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof ih + j->px.size()); if (g) { char* m = (char*)GlobalLock(g); memcpy(m, &ih, sizeof ih); memcpy(m + sizeof ih, j->px.data(), j->px.size()); GlobalUnlock(g);
            for (int t = 0; t < 10 && !cl; ++t) { if (OpenClipboard(nullptr)) { EmptyClipboard(); cl = SetClipboardData(CF_DIB, g) != nullptr; CloseClipboard(); } else Sleep(40); } if (!cl) GlobalFree(g); } }
    api->Log("free_camera", "print: %s %s, clipboard %d", j->path, ok ? "saved" : "FAILED", cl);
    if (ok) { s_toastStyle = 100; InterlockedIncrement(&s_toast); } delete j; InterlockedExchange(&s_shotBusy, 0); return 0;
}
static void ShotFrame(int W, int H) {
    static bool was; HWND fg = GetForegroundWindow(); DWORD pid = 0; if (fg) GetWindowThreadProcessId(fg, &pid);
    SHORT k = GetAsyncKeyState(VK_SNAPSHOT); bool down = (k & 0x8000) != 0, hit = (down && !was) || (!down && !was && (k & 1)); was = down;   /* bit 0: a press shorter than a frame */
    if (!hit || pid != GetCurrentProcessId() || W <= 0 || H <= 0 || InterlockedCompareExchange(&s_shotBusy, 1, 0)) return;
    ShotJob* j = new ShotJob; j->W = W; j->H = H; j->row = (W * 3 + 3) & ~3; j->px.resize((size_t)j->row * H); j->clip = !((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000);
    static PFN_BindFB bfb = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer"); static void (APIENTRY* bb)(GLenum, unsigned) = (void (APIENTRY*)(GLenum, unsigned))wglGetProcAddress("glBindBuffer");
    GLint pf = 0, pb = 0, al = 4, rb = 0, rl = 0; if (bfb) { glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &pf); bfb(GL_READ_FRAMEBUFFER, 0); } if (bb) { glGetIntegerv(0x88ED, &pb); bb(0x88EB, 0); }
    glGetIntegerv(GL_PACK_ALIGNMENT, &al); glGetIntegerv(GL_PACK_ROW_LENGTH, &rl); glGetIntegerv(GL_READ_BUFFER, &rb); glPixelStorei(GL_PACK_ALIGNMENT, 4); glPixelStorei(GL_PACK_ROW_LENGTH, 0); glReadBuffer(GL_BACK);
    glReadPixels(0, 0, W, H, GL_BGR_EXT, GL_UNSIGNED_BYTE, j->px.data());
    glReadBuffer(rb); glPixelStorei(GL_PACK_ALIGNMENT, al); glPixelStorei(GL_PACK_ROW_LENGTH, rl); if (bb) bb(0x88EB, (unsigned)pb); if (bfb) bfb(GL_READ_FRAMEBUFFER, (unsigned)pf);
    char d[MAX_PATH]; GetModuleFileNameA(nullptr, d, MAX_PATH); if (char* s = strrchr(d, '\\')) *s = 0; strcat_s(d, "\\capturas"); CreateDirectoryA(d, nullptr); SYSTEMTIME t; GetLocalTime(&t);
    snprintf(j->path, sizeof j->path, "%s\\castlevania64_%04d-%02d-%02d_%02d-%02d-%02d.png", d, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    HANDLE h = CreateThread(nullptr, 0, ShotThread, j, 0, nullptr); if (h) CloseHandle(h); else { delete j; InterlockedExchange(&s_shotBusy, 0); }
}

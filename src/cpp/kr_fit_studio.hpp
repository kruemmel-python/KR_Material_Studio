#pragma once
// KR Material Studio V_2 - Universal Surface Fit, Contact Fit, Physics Fit & Rig Transfer UI
// Native Win32 14pt dark-slate frontend driving V_2\blender\kr_fit_engine.py via kr-material.exe.

namespace KREditors {

enum FitCtrlID {
    FIT_COMBO_MODE = 8101,
    FIT_EDIT_TARGET, FIT_BTN_TARGET,
    FIT_EDIT_SOURCE, FIT_BTN_SOURCE,
    FIT_COMBO_REGION,
    FIT_SLD_P1, // Clearance / Offset (mm)
    FIT_SLD_P2, // Thickness / Frames
    FIT_SLD_P3, // Smooth / Max Bones
    FIT_SLD_P4, // Bevel (mm) / Collision (mm)
    FIT_BTN_RUN,
    FIT_BTN_OPEN_OUT,
    FIT_BTN_TO_EDITOR,
    FIT_STATUS
};

struct FitStudioState {
    HWND wnd = nullptr, status = nullptr;
    int mode = 0; // 0=surface-fit, 1=contact-fit, 2=physics-fit, 3=rig-transfer
    int regionIdx = 0;
    float p1 = 4.0f;
    float p2 = 6.0f;
    int p3 = 2;
    float p4 = 1.5f;
    std::string targetPath;
    std::string sourcePath;
    fs::path lastOutDir;
    fs::path lastPreviewPng;
    fs::path lastObj;
    fs::path rootDir;
    HBITMAP previewBmp = nullptr;
    std::function<std::pair<DWORD, std::string>(const std::string&)> runCliCb;
    std::function<void(const fs::path&, const std::string&)> openInEditorCb;
};

static FitStudioState gFIT;

inline void fitSetStatus(const std::string& s) {
    if (gFIT.status) SetWindowTextA(gFIT.status, s.c_str());
}

inline void fitLoadPreview(const fs::path& pngPath) {
    if (gFIT.previewBmp) { DeleteObject(gFIT.previewBmp); gFIT.previewBmp = nullptr; }
    RGBAImage img;
    if (!fs::is_regular_file(pngPath) || !decodeImageWIC(pngPath, 1024, img)) return;
    BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), img.w, -img.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HDC scr = GetDC(nullptr);
    HBITMAP hb = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, scr);
    if (hb && bits) {
        auto* dst = static_cast<uint8_t*>(bits);
        for (size_t i = 0; i < size_t(img.w) * size_t(img.h); i++) {
            dst[i*4+0] = img.pixels[i*4+2];
            dst[i*4+1] = img.pixels[i*4+1];
            dst[i*4+2] = img.pixels[i*4+0];
            dst[i*4+3] = 255;
        }
        gFIT.previewBmp = hb;
    }
}

inline std::string fitPickFile(HWND owner, const char* title) {
    char buf[MAX_PATH]{};
    OPENFILENAMEA ofn{}; ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = owner;
    ofn.lpstrTitle = title;
    ofn.lpstrFilter = "3D-Meshes (*.glb;*.gltf;*.fbx;*.obj;*.blend)\0*.glb;*.gltf;*.fbx;*.obj;*.blend\0Alle Dateien\0*.*\0";
    ofn.lpstrFile = buf; ofn.nMaxFile = MAX_PATH; ofn.Flags = OFN_FILEMUSTEXIST;
    return GetOpenFileNameA(&ofn) ? std::string(buf) : std::string();
}

inline void fitRunNow(HWND wnd) {
    char tb[MAX_PATH]{}, sb[MAX_PATH]{};
    if (HWND h = GetDlgItem(wnd, FIT_EDIT_TARGET)) GetWindowTextA(h, tb, MAX_PATH - 1);
    if (HWND h = GetDlgItem(wnd, FIT_EDIT_SOURCE)) GetWindowTextA(h, sb, MAX_PATH - 1);
    gFIT.targetPath = tb; gFIT.sourcePath = sb;
    if (gFIT.targetPath.empty() || !fs::is_regular_file(gFIT.targetPath)) {
        fitSetStatus("Bitte gültige Ziel-Mesh-Datei auswählen.");
        return;
    }
    if (gFIT.mode != 1 && (gFIT.sourcePath.empty() || !fs::is_regular_file(gFIT.sourcePath))) {
        fitSetStatus("Bitte gültige Quell-Mesh-/Rig-Datei auswählen.");
        return;
    }

    static const char* mNames[] = {"surface-fit", "contact-fit", "physics-fit", "rig-transfer"};
    static const char* regions[] = {"all", "top", "front", "back", "band"};
    std::string modeName = mNames[std::clamp(gFIT.mode, 0, 3)];
    fs::path outDir = gFIT.rootDir / "test_output" / "fit_engine" / modeName;
    fs::create_directories(outDir);
    gFIT.lastOutDir = outDir;

    std::string args = "fit " + modeName + " --target \"" + gFIT.targetPath + "\" --output \"" + outDir.string() + "\"";
    if (gFIT.mode == 0) {
        args += " --source \"" + gFIT.sourcePath + "\" --clearance-mm " + std::to_string(gFIT.p1) + " --smooth " + std::to_string(gFIT.p3);
    } else if (gFIT.mode == 1) {
        args += " --region " + std::string(regions[std::clamp(gFIT.regionIdx, 0, 4)]) +
                " --offset-mm " + std::to_string(gFIT.p1) + " --thickness-mm " + std::to_string(gFIT.p2) +
                " --bevel-mm " + std::to_string(gFIT.p4) + " --smooth " + std::to_string(gFIT.p3);
    } else if (gFIT.mode == 2) {
        args += " --source \"" + gFIT.sourcePath + "\" --frames " + std::to_string(std::max(6, int(gFIT.p2 * 3))) +
                " --collision-mm " + std::to_string(std::max(1.0f, gFIT.p4));
    } else if (gFIT.mode == 3) {
        args += " --rig-source \"" + gFIT.sourcePath + "\" --max-influences " + std::to_string(std::clamp(gFIT.p3, 1, 8)) +
                " --smooth 2";
    }

    fitSetStatus("Berechne " + modeName + " in Blender 5.3.1...");
    UpdateWindow(wnd);
    auto [ec, msg] = gFIT.runCliCb(args);
    if (ec == 0) {
        std::string stem = modeName;
        for (char& ch : stem) if (ch == '-') ch = '_';
        gFIT.lastPreviewPng = outDir / (stem + "_preview.png");
        gFIT.lastObj = outDir / (stem + ".obj");
        fitLoadPreview(gFIT.lastPreviewPng);
        InvalidateRect(wnd, nullptr, TRUE);
        fitSetStatus("OK " + modeName + " fertig: " + outDir.string());
    } else {
        fitSetStatus("Fehler " + modeName + ": " + msg);
        MessageBoxA(wnd, msg.c_str(), "KR Fit && Rig Studio", MB_ICONERROR);
    }
}

inline void fitLayout(HWND wnd) {
    RECT rc{}; GetClientRect(wnd, &rc);
    int cw = std::max(960, int(rc.right)), ch = std::max(680, int(rc.bottom));
    int pw = 450, px = cw - pw - 14;
    int y = 12;
    auto mvL = [&](int i, int yy) { if (HWND h = GetDlgItem(wnd, 8300 + i)) MoveWindow(h, px, yy, pw, 24, TRUE); };
    auto mv = [&](int id, int x, int yy, int w, int h) { if (HWND hW = GetDlgItem(wnd, id)) MoveWindow(hW, x, yy, w, h, TRUE); };

    mvL(0, y); y += 26; mv(FIT_COMBO_MODE, px, y, pw, 200); y += 40;
    mvL(1, y); y += 26; mv(FIT_EDIT_TARGET, px, y, pw - 96, 30); mv(FIT_BTN_TARGET, px + pw - 90, y, 90, 30); y += 38;
    mvL(2, y); y += 26; mv(FIT_EDIT_SOURCE, px, y, pw - 96, 30); mv(FIT_BTN_SOURCE, px + pw - 90, y, 90, 30); y += 38;
    mvL(3, y); y += 26; mv(FIT_COMBO_REGION, px, y, pw, 200); y += 40;
    mvL(4, y); y += 26; mv(FIT_SLD_P1, px, y, pw, 24); y += 32;
    mvL(5, y); y += 26; mv(FIT_SLD_P2, px, y, pw, 24); y += 32;
    mvL(6, y); y += 26; mv(FIT_SLD_P3, px, y, pw, 24); y += 32;
    mvL(7, y); y += 26; mv(FIT_SLD_P4, px, y, pw, 24); y += 38;

    mv(FIT_BTN_RUN, px, y, pw, 36); y += 44;
    int bw2 = (pw - 6) / 2;
    mv(FIT_BTN_OPEN_OUT, px, y, bw2, 34);
    mv(FIT_BTN_TO_EDITOR, px + bw2 + 6, y, pw - bw2 - 6, 34);

    if (gFIT.status) MoveWindow(gFIT.status, 12, ch - 32, cw - 24, 26, TRUE);
}

inline LRESULT CALLBACK fitWndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE: fitLayout(wnd); InvalidateRect(wnd, nullptr, TRUE); return 0;
    case WM_CREATE: {
        auto fnt = editorUIFont();
        int li = 0;
        auto mkL = [&](const char* t) {
            HWND h = CreateWindowA("STATIC", t, WS_CHILD | WS_VISIBLE | SS_NOPREFIX, 0, 0, 440, 24,
                                   wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(8300 + li++)), nullptr, nullptr);
            SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
            return h;
        };
        auto mkS = [&](int id, int mn, int mx, int v) {
            HWND h = CreateWindowA(TRACKBAR_CLASSA, "", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS, 0, 0, 440, 24,
                                   wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            SendMessageA(h, TBM_SETRANGE, TRUE, MAKELPARAM(mn, mx));
            SendMessageA(h, TBM_SETPOS, TRUE, v);
            return h;
        };
        auto mkB = [&](const char* t, int id) {
            HWND h = CreateWindowA("BUTTON", t, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 120, 32,
                                   wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
            return h;
        };

        mkL("Algorithmus (universell für beliebige Meshes):");
        HWND cm = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 440, 200,
                                wnd, reinterpret_cast<HMENU>(FIT_COMBO_MODE), nullptr, nullptr);
        SendMessageA(cm, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        for (const char* m : {
            "Surface Fit (Mesh an Oberfläche anpassen)",
            "Contact Fit (Rüstung / Verkleidung / Schale)",
            "Physikalische Anpassung (Stoff / Kollision)",
            "Rig Transfer (Skelett & Skinning übertragen)"})
            SendMessageA(cm, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(m));
        SendMessageA(cm, CB_SETCURSEL, 0, 0);

        mkL("Ziel-Mesh (Target / Körper / Chassis):");
        HWND et = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 340, 30,
                                  wnd, reinterpret_cast<HMENU>(FIT_EDIT_TARGET), nullptr, nullptr);
        SendMessageA(et, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        mkB("...", FIT_BTN_TARGET);

        mkL("Quell-Mesh / Rig-Quelle (bei Contact Fit leer):");
        HWND es = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 340, 30,
                                  wnd, reinterpret_cast<HMENU>(FIT_EDIT_SOURCE), nullptr, nullptr);
        SendMessageA(es, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        mkB("...", FIT_BTN_SOURCE);

        mkL("Region (für Contact Fit):");
        HWND cr = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 440, 200,
                                wnd, reinterpret_cast<HMENU>(FIT_COMBO_REGION), nullptr, nullptr);
        SendMessageA(cr, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        for (const char* r : {"Komplettes Mesh (all)", "Oberseite (top)", "Vorderseite (front)", "Rückseite (back)", "Höhenband (band)"})
            SendMessageA(cr, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(r));
        SendMessageA(cr, CB_SETCURSEL, 0, 0);

        mkL("Abstand / Clearance / Offset (mm):"); mkS(FIT_SLD_P1, 1, 50, 4);
        mkL("Dicke (mm) / Physik-Frames (×3):"); mkS(FIT_SLD_P2, 1, 40, 6);
        mkL("Glättung / Max. Knochen (Rig):"); mkS(FIT_SLD_P3, 0, 8, 2);
        mkL("Fase / Bevel / Kollisionsabstand (mm):"); mkS(FIT_SLD_P4, 0, 15, 2);

        mkB("Ausführen (Blender 5.3.1 BVH / Cloth / Rig)", FIT_BTN_RUN);
        mkB("Ausgabe öffnen", FIT_BTN_OPEN_OUT);
        mkB("In Mesh-Editor", FIT_BTN_TO_EDITOR);

        gFIT.status = CreateWindowA("STATIC", "Bereit", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, 12, 640, 1200, 26,
                                    wnd, reinterpret_cast<HMENU>(FIT_STATUS), nullptr, nullptr);
        SendMessageA(gFIT.status, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        fitLayout(wnd);
        return 0;
    }
    case WM_HSCROLL: {
        HWND s = reinterpret_cast<HWND>(lp);
        int id = GetDlgCtrlID(s), p = int(SendMessageA(s, TBM_GETPOS, 0, 0));
        if (id == FIT_SLD_P1) gFIT.p1 = float(p);
        else if (id == FIT_SLD_P2) gFIT.p2 = float(p);
        else if (id == FIT_SLD_P3) gFIT.p3 = p;
        else if (id == FIT_SLD_P4) gFIT.p4 = float(p);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == FIT_COMBO_MODE && code == CBN_SELCHANGE) gFIT.mode = int(SendMessageA(reinterpret_cast<HWND>(lp), CB_GETCURSEL, 0, 0));
        else if (id == FIT_COMBO_REGION && code == CBN_SELCHANGE) gFIT.regionIdx = int(SendMessageA(reinterpret_cast<HWND>(lp), CB_GETCURSEL, 0, 0));
        else if (id == FIT_BTN_TARGET) { std::string f = fitPickFile(wnd, "Ziel-Mesh wählen"); if (!f.empty()) SetWindowTextA(GetDlgItem(wnd, FIT_EDIT_TARGET), f.c_str()); }
        else if (id == FIT_BTN_SOURCE) { std::string f = fitPickFile(wnd, "Quell-Mesh / Rig wählen"); if (!f.empty()) SetWindowTextA(GetDlgItem(wnd, FIT_EDIT_SOURCE), f.c_str()); }
        else if (id == FIT_BTN_RUN) fitRunNow(wnd);
        else if (id == FIT_BTN_OPEN_OUT && !gFIT.lastOutDir.empty())
            ShellExecuteW(nullptr, L"open", gFIT.lastOutDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        else if (id == FIT_BTN_TO_EDITOR && fs::is_regular_file(gFIT.lastObj) && gFIT.openInEditorCb)
            gFIT.openInEditorCb(gFIT.lastObj, "fit_result");
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        static HBRUSH darkBg = CreateSolidBrush(RGB(28, 34, 42));
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, RGB(222, 232, 244));
        SetBkColor(hdc, RGB(28, 34, 42));
        return reinterpret_cast<LRESULT>(darkBg);
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(wnd, &ps);
        RECT rc{}; GetClientRect(wnd, &rc);
        HBRUSH bg = CreateSolidBrush(RGB(28, 34, 42));
        FillRect(dc, &rc, bg); DeleteObject(bg);
        int pw = std::max(200, int(rc.right) - 488), ph = std::max(200, int(rc.bottom) - 52);
        RECT vr{12, 12, 12 + pw, 12 + ph};
        HBRUSH vb = CreateSolidBrush(RGB(18, 22, 28));
        FillRect(dc, &vr, vb); DeleteObject(vb);
        if (gFIT.previewBmp) {
            HDC mdc = CreateCompatibleDC(dc); SelectObject(mdc, gFIT.previewBmp);
            BITMAP bm{}; GetObject(gFIT.previewBmp, sizeof(bm), &bm);
            double sc = std::min(double(pw - 16) / std::max(1, int(bm.bmWidth)), double(ph - 16) / std::max(1, int(bm.bmHeight)));
            int dw = int(bm.bmWidth * sc), dh = int(bm.bmHeight * sc);
            SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, nullptr);
            StretchBlt(dc, vr.left + (pw - dw)/2, vr.top + (ph - dh)/2, dw, dh, mdc, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
            DeleteDC(mdc);
        } else {
            SelectObject(dc, editorUIFont()); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(150, 168, 190));
            DrawTextA(dc, "Wähle Ziel-/Quell-Mesh und starte\nSurface Fit, Contact Fit, Physik oder Rig Transfer.\n\nDas gerenderte Ergebnis erscheint hier.", -1, &vr, DT_CENTER | DT_VCENTER);
        }
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        if (gFIT.previewBmp) { DeleteObject(gFIT.previewBmp); gFIT.previewBmp = nullptr; }
        gFIT.wnd = nullptr; gFIT.status = nullptr;
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

inline void openFitStudio(HWND owner, const fs::path& rootDir,
                          std::function<std::pair<DWORD, std::string>(const std::string&)> runCli,
                          std::function<void(const fs::path&, const std::string&)> openInEditor) {
    gFIT.rootDir = rootDir;
    gFIT.runCliCb = std::move(runCli);
    gFIT.openInEditorCb = std::move(openInEditor);
    if (gFIT.wnd && IsWindow(gFIT.wnd)) {
        ShowWindow(gFIT.wnd, SW_SHOW);
        SetForegroundWindow(gFIT.wnd);
        return;
    }
    static bool reg = false;
    if (!reg) {
        WNDCLASSA wc{}; wc.lpfnWndProc = fitWndProc; wc.lpszClassName = "KRFitStudioWnd";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassA(&wc); reg = true;
    }
    gFIT.wnd = CreateWindowA("KRFitStudioWnd", "KR Fit & Rig Studio V_2  |  Surface Fit / Contact Fit / Physik / Rig Transfer",
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             CW_USEDEFAULT, CW_USEDEFAULT, 1280, 760,
                             owner, nullptr, nullptr, nullptr);
}

} // namespace KREditors

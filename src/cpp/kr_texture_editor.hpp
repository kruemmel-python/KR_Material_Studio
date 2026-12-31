#pragma once
// KR Material Studio v2.0.0 - Native PBR Texture Editor with Automatic Companion Map Sync
// Edit BaseColor with brush tools (Color/Dodge/Burn/Restore) & live sliders (Brightness/Contrast/
// Saturation/Hue/Relief/Roughness Offset). Automatically regenerates Normal, Height, Roughness,
// AO, Opacity_Mask & BaseColor_RGBA (handling Quixel red-channel-only masks!) and exports to FBX/GLB/OBJ.

namespace KREditors {

inline bool savePngRGBAWIC(const fs::path& path, int w, int h, const uint8_t* rgba) {
    auto* fac = getWIC();
    if (!fac || !rgba || w <= 0 || h <= 0) return false;
    fs::create_directories(path.parent_path());
    IWICStream* stream = nullptr;
    if (FAILED(fac->CreateStream(&stream))) return false;
    bool ok = false;
    if (SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) {
        IWICBitmapEncoder* enc = nullptr;
        if (SUCCEEDED(fac->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc))) {
            if (SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache))) {
                IWICBitmapFrameEncode* frame = nullptr;
                IPropertyBag2* props = nullptr;
                if (SUCCEEDED(enc->CreateNewFrame(&frame, &props))) {
                    if (SUCCEEDED(frame->Initialize(props))) {
                        frame->SetSize(UINT(w), UINT(h));
                        WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
                        frame->SetPixelFormat(&pf);
                        std::vector<uint8_t> bgra(size_t(w) * size_t(h) * 4);
                        for (size_t i = 0; i < size_t(w) * size_t(h); i++) {
                            bgra[i * 4 + 0] = rgba[i * 4 + 2];
                            bgra[i * 4 + 1] = rgba[i * 4 + 1];
                            bgra[i * 4 + 2] = rgba[i * 4 + 0];
                            bgra[i * 4 + 3] = rgba[i * 4 + 3]; // preserve real alpha!
                        }
                        if (SUCCEEDED(frame->WritePixels(UINT(h), UINT(w * 4), UINT(bgra.size()), bgra.data()))) {
                            if (SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit()))
                                ok = true;
                        }
                    }
                    if (props) props->Release();
                    frame->Release();
                }
            }
            enc->Release();
        }
    }
    stream->Release();
    return ok;
}

inline float lum01(float r, float g, float b) {
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

inline RGBAImage makeResizedOrSolid(const fs::path& fp, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    RGBAImage tmp;
    if (!fp.empty() && decodeImageWIC(fp, std::max(w, h), tmp) && tmp.w > 0 && tmp.h > 0) {
        if (tmp.w == w && tmp.h == h) return tmp;
        RGBAImage res; res.w = w; res.h = h; res.pixels.resize(size_t(w) * size_t(h) * 4);
        for (int y = 0; y < h; y++) {
            int sy = std::min(tmp.h - 1, int(double(y) * tmp.h / h));
            for (int x = 0; x < w; x++) {
                int sx = std::min(tmp.w - 1, int(double(x) * tmp.w / w));
                size_t si = (size_t(sy) * tmp.w + sx) * 4;
                size_t di = (size_t(y) * w + x) * 4;
                res.pixels[di+0] = tmp.pixels[si+0];
                res.pixels[di+1] = tmp.pixels[si+1];
                res.pixels[di+2] = tmp.pixels[si+2];
                res.pixels[di+3] = tmp.pixels[si+3];
            }
        }
        return res;
    }
    RGBAImage s; s.w = w; s.h = h; s.pixels.resize(size_t(w) * size_t(h) * 4);
    for (size_t i = 0; i < size_t(w) * size_t(h); i++) {
        s.pixels[i*4+0] = r; s.pixels[i*4+1] = g; s.pixels[i*4+2] = b; s.pixels[i*4+3] = 255;
    }
    return s;
}

enum TexBrushID {
    TE_BRUSH_COLOR = 0,
    TE_BRUSH_DODGE,
    TE_BRUSH_BURN,
    TE_BRUSH_RESTORE
};

enum TexViewID {
    TE_VIEW_BASE = 0,
    TE_VIEW_NORMAL,
    TE_VIEW_ROUGHNESS,
    TE_VIEW_HEIGHT,
    TE_VIEW_AO,
    TE_VIEW_ALPHA,
    TE_VIEW_TILE2X2
};

enum TexCtrlID {
    TE_COMBO_VIEW = 6101,
    TE_COMBO_BRUSH,
    TE_BTN_COLOR,
    TE_SLD_BSIZE, TE_SLD_BSTR,
    TE_SLD_BRI, TE_SLD_CON, TE_SLD_SAT, TE_SLD_HUE,
    TE_SLD_NORMAL, TE_SLD_ROUGH,
    TE_BTN_UNDO, TE_BTN_RESET, TE_BTN_SYNC,
    TE_BTN_SAVE_FBX, TE_BTN_SAVE_GLB, TE_BTN_SAVE_OBJ,
    TE_STATUS
};

struct TextureEditorState {
    HWND wnd = nullptr, status = nullptr;
    std::string matId;
    fs::path rootDir;
    fs::path editedDir;
    fs::path optionalObjPath;
    int w = 0, h = 0;

    RGBAImage origBase, paintBase, editBase;
    RGBAImage origNormal, syncNormal;
    RGBAImage origRough, syncRough;
    RGBAImage origHeight, syncHeight;
    RGBAImage origAO, syncAO;
    RGBAImage origAlpha, syncAlpha, syncBaseRGBA;
    bool hasAlpha = false;
    bool alphaRedOnly = false;
    std::vector<std::vector<uint8_t>> undoStack;

    // Color & derivation params
    float brightness = 0.0f;  // -1..1
    float contrast = 0.0f;    // -1..1
    float saturation = 0.0f;  // -1..1
    float hueDeg = 0.0f;      // -180..180
    float normalStr = 1.5f;   // 0..3
    float roughOff = 0.0f;    // -0.5..0.5

    // Brush params
    int brushTool = TE_BRUSH_COLOR;
    int viewMode = TE_VIEW_BASE;
    int brushSize = 28;
    float brushStr = 0.65f;
    uint8_t brushR = 92, brushG = 148, brushB = 62;
    bool painting = false;
    int lastPx = -1, lastPy = -1;
    RECT canvasRect{12, 12, 612, 612};

    std::function<std::pair<DWORD, std::string>(const std::string&)> runCliCb;
    std::function<void(const std::string&, const fs::path&)> onSyncedCb;
    std::string statusText = "Bereit";
};

static TextureEditorState gTE;

inline void teSetStatus(const std::string& s) {
    gTE.statusText = s;
    if (gTE.status) SetWindowTextA(gTE.status, s.c_str());
}

inline void tePushUndo() {
    if (gTE.paintBase.pixels.empty()) return;
    if (gTE.undoStack.size() >= 15) gTE.undoStack.erase(gTE.undoStack.begin());
    gTE.undoStack.push_back(gTE.paintBase.pixels);
}

inline void teRecomputeMaps() {
    int w = gTE.w, h = gTE.h;
    if (w <= 0 || h <= 0) return;
    size_t n = size_t(w) * size_t(h);

    gTE.editBase.w = w; gTE.editBase.h = h; gTE.editBase.pixels.resize(n * 4);
    gTE.syncHeight.w = w; gTE.syncHeight.h = h; gTE.syncHeight.pixels.resize(n * 4);
    gTE.syncRough.w = w; gTE.syncRough.h = h; gTE.syncRough.pixels.resize(n * 4);
    gTE.syncAO.w = w; gTE.syncAO.h = h; gTE.syncAO.pixels.resize(n * 4);
    gTE.syncNormal.w = w; gTE.syncNormal.h = h; gTE.syncNormal.pixels.resize(n * 4);
    gTE.syncBaseRGBA.w = w; gTE.syncBaseRGBA.h = h; gTE.syncBaseRGBA.pixels.resize(n * 4);

    float cFac = std::max(0.05f, 1.0f + gTE.contrast);
    float sFac = std::max(0.0f, 1.0f + gTE.saturation);
    float rad = gTE.hueDeg * 3.14159265f / 180.0f;
    float cs = std::cos(rad), sn = std::sin(rad);

    std::vector<float> deltaL(n, 0.0f);

    for (size_t i = 0; i < n; i++) {
        float or_ = gTE.origBase.pixels[i*4+0] / 255.0f;
        float og_ = gTE.origBase.pixels[i*4+1] / 255.0f;
        float ob_ = gTE.origBase.pixels[i*4+2] / 255.0f;
        float r = gTE.paintBase.pixels[i*4+0] / 255.0f;
        float g = gTE.paintBase.pixels[i*4+1] / 255.0f;
        float b = gTE.paintBase.pixels[i*4+2] / 255.0f;

        // Brightness + Contrast
        r = (r - 0.5f) * cFac + 0.5f + gTE.brightness;
        g = (g - 0.5f) * cFac + 0.5f + gTE.brightness;
        b = (b - 0.5f) * cFac + 0.5f + gTE.brightness;

        // Saturation
        float l = lum01(r, g, b);
        r = l + (r - l) * sFac;
        g = l + (g - l) * sFac;
        b = l + (b - l) * sFac;

        // Hue shift (YIQ)
        if (std::abs(gTE.hueDeg) > 0.5f) {
            float y = 0.299f * r + 0.587f * g + 0.114f * b;
            float ii = 0.596f * r - 0.274f * g - 0.322f * b;
            float q = 0.211f * r - 0.523f * g + 0.312f * b;
            float ni = ii * cs - q * sn;
            float nq = ii * sn + q * cs;
            r = y + 0.956f * ni + 0.621f * nq;
            g = y - 0.272f * ni - 0.647f * nq;
            b = y - 1.106f * ni + 1.703f * nq;
        }

        r = std::clamp(r, 0.0f, 1.0f);
        g = std::clamp(g, 0.0f, 1.0f);
        b = std::clamp(b, 0.0f, 1.0f);

        uint8_t br = uint8_t(r * 255.0f + 0.5f);
        uint8_t bg = uint8_t(g * 255.0f + 0.5f);
        uint8_t bb = uint8_t(b * 255.0f + 0.5f);
        gTE.editBase.pixels[i*4+0] = br;
        gTE.editBase.pixels[i*4+1] = bg;
        gTE.editBase.pixels[i*4+2] = bb;
        gTE.editBase.pixels[i*4+3] = 255;

        uint8_t al = gTE.hasAlpha ? gTE.syncAlpha.pixels[i*4+0] : 255;
        gTE.syncBaseRGBA.pixels[i*4+0] = br;
        gTE.syncBaseRGBA.pixels[i*4+1] = bg;
        gTE.syncBaseRGBA.pixels[i*4+2] = bb;
        gTE.syncBaseRGBA.pixels[i*4+3] = al;

        float dl = lum01(r, g, b) - lum01(or_, og_, ob_);
        deltaL[i] = dl;

        // Height/Bump
        float oh = gTE.origHeight.pixels[i*4+0] / 255.0f;
        uint8_t hv = uint8_t(std::clamp(oh + dl * 0.75f, 0.0f, 1.0f) * 255.0f + 0.5f);
        gTE.syncHeight.pixels[i*4+0] = hv; gTE.syncHeight.pixels[i*4+1] = hv;
        gTE.syncHeight.pixels[i*4+2] = hv; gTE.syncHeight.pixels[i*4+3] = 255;

        // Roughness
        float org = gTE.origRough.pixels[i*4+0] / 255.0f;
        uint8_t rv = uint8_t(std::clamp(org + gTE.roughOff - dl * 0.25f, 0.04f, 1.0f) * 255.0f + 0.5f);
        gTE.syncRough.pixels[i*4+0] = rv; gTE.syncRough.pixels[i*4+1] = rv;
        gTE.syncRough.pixels[i*4+2] = rv; gTE.syncRough.pixels[i*4+3] = 255;

        // AO
        float oao = gTE.origAO.pixels[i*4+0] / 255.0f;
        uint8_t av = uint8_t(std::clamp(oao * std::clamp(1.0f + dl * 0.35f, 0.5f, 1.25f), 0.0f, 1.0f) * 255.0f + 0.5f);
        gTE.syncAO.pixels[i*4+0] = av; gTE.syncAO.pixels[i*4+1] = av;
        gTE.syncAO.pixels[i*4+2] = av; gTE.syncAO.pixels[i*4+3] = 255;
    }

    // Tangent-space OpenGL Normal (+Y up) blending Sobel gradient of deltaL onto original Normal
    float ns = gTE.normalStr * 1.5f;
    for (int y = 0; y < h; y++) {
        int yu = (y == 0) ? h - 1 : y - 1;
        int yd = (y == h - 1) ? 0 : y + 1;
        for (int x = 0; x < w; x++) {
            int xl = (x == 0) ? w - 1 : x - 1;
            int xr = (x == w - 1) ? 0 : x + 1;
            float gx = (deltaL[size_t(y) * w + xr] - deltaL[size_t(y) * w + xl]) * ns;
            float gy = (deltaL[size_t(yd) * w + x] - deltaL[size_t(yu) * w + x]) * ns;
            size_t i = size_t(y) * w + x;
            float nx = (gTE.origNormal.pixels[i*4+0] / 255.0f) * 2.0f - 1.0f - gx;
            float ny = (gTE.origNormal.pixels[i*4+1] / 255.0f) * 2.0f - 1.0f + gy;
            float nz = (gTE.origNormal.pixels[i*4+2] / 255.0f) * 2.0f - 1.0f;
            float nl = std::sqrt(nx * nx + ny * ny + nz * nz) + 1e-6f;
            gTE.syncNormal.pixels[i*4+0] = uint8_t(std::clamp((nx / nl) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f + 0.5f);
            gTE.syncNormal.pixels[i*4+1] = uint8_t(std::clamp((ny / nl) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f + 0.5f);
            gTE.syncNormal.pixels[i*4+2] = uint8_t(std::clamp((nz / nl) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f + 0.5f);
            gTE.syncNormal.pixels[i*4+3] = 255;
        }
    }
}

inline bool teSaveAndSyncAll(bool notify) {
    if (gTE.w <= 0 || gTE.h <= 0) return false;
    teRecomputeMaps();
    fs::path od = gTE.rootDir / "test_output" / "edited_materials" / (gTE.matId + "_edited");
    fs::create_directories(od);
    gTE.editedDir = od;

    bool ok = true;
    ok &= savePngRGBAWIC(od / (gTE.matId + "_BaseColor.png"), gTE.w, gTE.h, gTE.editBase.pixels.data());
    ok &= savePngRGBAWIC(od / (gTE.matId + "_Normal.png"), gTE.w, gTE.h, gTE.syncNormal.pixels.data());
    ok &= savePngRGBAWIC(od / (gTE.matId + "_Roughness.png"), gTE.w, gTE.h, gTE.syncRough.pixels.data());
    ok &= savePngRGBAWIC(od / (gTE.matId + "_Height.png"), gTE.w, gTE.h, gTE.syncHeight.pixels.data());
    ok &= savePngRGBAWIC(od / (gTE.matId + "_AO.png"), gTE.w, gTE.h, gTE.syncAO.pixels.data());
    if (gTE.hasAlpha) {
        ok &= savePngRGBAWIC(od / (gTE.matId + "_Opacity_Mask.png"), gTE.w, gTE.h, gTE.syncAlpha.pixels.data());
        ok &= savePngRGBAWIC(od / (gTE.matId + "_BaseColor_RGBA.png"), gTE.w, gTE.h, gTE.syncBaseRGBA.pixels.data());
    }

    std::ofstream mf(od / "manifest.json");
    if (mf) {
        mf << "{\n  \"material\": \"" << gTE.matId << "\",\n"
           << "  \"width\": " << gTE.w << ", \"height\": " << gTE.h << ",\n"
           << "  \"has_alpha\": " << (gTE.hasAlpha ? "true" : "false") << ",\n"
           << "  \"alpha_red_only\": " << (gTE.alphaRedOnly ? "true" : "false") << ",\n"
           << "  \"params\": {\"brightness\": " << gTE.brightness
           << ", \"contrast\": " << gTE.contrast
           << ", \"saturation\": " << gTE.saturation
           << ", \"hue_deg\": " << gTE.hueDeg
           << ", \"normal_strength\": " << gTE.normalStr
           << ", \"roughness_offset\": " << gTE.roughOff << "}\n}\n";
    }

    if (ok) {
        teSetStatus("OK Alle Maps synchronisiert & gespeichert: " + od.string());
        if (gTE.onSyncedCb) gTE.onSyncedCb(gTE.matId, od);
    } else {
        teSetStatus("Fehler beim Speichern einzelner Textur-Maps!");
    }
    if (notify && ok && gTE.wnd) {
        MessageBoxA(gTE.wnd, ("Alle Textur-Maps wurden automatisch angepasst und gespeichert in:\n" + od.string()).c_str(),
                    "KR Textur-Editor", MB_ICONINFORMATION);
    }
    return ok;
}

inline void teExport3D(const char* fmt, bool showDialog) {
    if (!teSaveAndSyncAll(false)) return;
    fs::path outDir = gTE.rootDir / "test_output" / "editor_exports";
    fs::create_directories(outDir);
    fs::path target = outDir / (gTE.matId + "_tex_edited." + fmt);
    if (showDialog) {
        char fbuf[MAX_PATH]{};
        strncpy(fbuf, target.string().c_str(), MAX_PATH - 1);
        OPENFILENAMEA ofn{}; ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = gTE.wnd;
        std::string flt = std::string(fmt) + "-Datei (*." + fmt + ")\0*." + fmt + "\0";
        ofn.lpstrFilter = flt.c_str(); ofn.lpstrFile = fbuf; ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = fmt; ofn.Flags = OFN_OVERWRITEPROMPT;
        if (!GetSaveFileNameA(&ofn)) return;
        target = fbuf;
    }
    teSetStatus(std::string("Exportiere ") + fmt + " mit synchronisierten Texturen...");
    if (gTE.wnd) UpdateWindow(gTE.wnd);
    std::string args = "blender export-custom-mesh --material " + gTE.matId +
                       " --tex-dir \"" + gTE.editedDir.string() + "\" --format " + fmt +
                       " --output \"" + target.string() + "\"";
    if (!gTE.optionalObjPath.empty() && fs::is_regular_file(gTE.optionalObjPath))
        args += " --obj \"" + gTE.optionalObjPath.string() + "\"";
    auto [ec, msg] = gTE.runCliCb(args);
    teSetStatus((ec == 0 ? (std::string("OK ") + fmt + " gespeichert: " + target.string()) : (std::string("Fehler: ") + msg)));
    if (ec != 0 && showDialog) MessageBoxA(gTE.wnd, msg.c_str(), "Textur-Export", MB_ICONERROR);
}

inline void teApplyBrush(int cx, int cy) {
    if (gTE.w <= 0 || gTE.h <= 0) return;
    int cw = gTE.canvasRect.right - gTE.canvasRect.left;
    int ch = gTE.canvasRect.bottom - gTE.canvasRect.top;
    int px = (cx - gTE.canvasRect.left) * gTE.w / std::max(1, cw);
    int py = (cy - gTE.canvasRect.top) * gTE.h / std::max(1, ch);
    int rad = std::max(2, gTE.brushSize * gTE.w / std::max(1, cw));
    int r2 = rad * rad;
    for (int dy = -rad; dy <= rad; dy++) {
        int y = py + dy; if (y < 0 || y >= gTE.h) continue;
        for (int dx = -rad; dx <= rad; dx++) {
            int x = px + dx; if (x < 0 || x >= gTE.w) continue;
            int d2 = dx * dx + dy * dy; if (d2 > r2) continue;
            float t = 1.0f - std::sqrt(float(d2)) / float(rad);
            float w = (0.5f - 0.5f * std::cos(t * 3.14159265f)) * gTE.brushStr;
            size_t i = (size_t(y) * gTE.w + x) * 4;
            float cr = gTE.paintBase.pixels[i+0], cg = gTE.paintBase.pixels[i+1], cb = gTE.paintBase.pixels[i+2];
            if (gTE.brushTool == TE_BRUSH_COLOR) {
                cr = cr * (1.0f - w) + float(gTE.brushR) * w;
                cg = cg * (1.0f - w) + float(gTE.brushG) * w;
                cb = cb * (1.0f - w) + float(gTE.brushB) * w;
            } else if (gTE.brushTool == TE_BRUSH_DODGE) {
                float f = 1.0f + w * 0.25f;
                cr = std::min(255.0f, cr * f + w * 18.0f);
                cg = std::min(255.0f, cg * f + w * 18.0f);
                cb = std::min(255.0f, cb * f + w * 18.0f);
            } else if (gTE.brushTool == TE_BRUSH_BURN) {
                float f = std::max(0.0f, 1.0f - w * 0.28f);
                cr *= f; cg *= f; cb *= f;
            } else if (gTE.brushTool == TE_BRUSH_RESTORE) {
                cr = cr * (1.0f - w) + float(gTE.origBase.pixels[i+0]) * w;
                cg = cg * (1.0f - w) + float(gTE.origBase.pixels[i+1]) * w;
                cb = cb * (1.0f - w) + float(gTE.origBase.pixels[i+2]) * w;
            }
            gTE.paintBase.pixels[i+0] = uint8_t(std::clamp(cr, 0.0f, 255.0f));
            gTE.paintBase.pixels[i+1] = uint8_t(std::clamp(cg, 0.0f, 255.0f));
            gTE.paintBase.pixels[i+2] = uint8_t(std::clamp(cb, 0.0f, 255.0f));
        }
    }
    teRecomputeMaps();
}

inline void teDrawImageToDC(HDC dc, const RECT& r, const RGBAImage& img, bool tile2x2) {
    if (img.w <= 0 || img.h <= 0) return;
    int tw = img.w, th = img.h;
    BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), tw, -th, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    std::vector<uint8_t> bgra(size_t(tw) * size_t(th) * 4);
    for (size_t i = 0; i < size_t(tw) * size_t(th); i++) {
        bgra[i*4+0] = img.pixels[i*4+2];
        bgra[i*4+1] = img.pixels[i*4+1];
        bgra[i*4+2] = img.pixels[i*4+0];
        bgra[i*4+3] = 255;
    }
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    int rw = r.right - r.left, rh = r.bottom - r.top;
    if (!tile2x2) {
        StretchDIBits(dc, r.left, r.top, rw, rh, 0, 0, tw, th, bgra.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    } else {
        int hw = rw / 2, hh = rh / 2;
        for (int ty = 0; ty < 2; ty++)
            for (int tx = 0; tx < 2; tx++)
                StretchDIBits(dc, r.left + tx * hw, r.top + ty * hh, hw, hh, 0, 0, tw, th, bgra.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    }
}

inline void teLayoutControls(HWND wnd) {
    RECT rc{}; GetClientRect(wnd, &rc);
    int cw = std::max(980, int(rc.right)), ch = std::max(720, int(rc.bottom));
    int panelW = 396;
    int px = cw - panelW - 14;
    int availW = std::max(380, px - 24);
    int availH = std::max(380, ch - 52);
    int side = std::min(availW, availH);
    int cx = 12 + (availW - side) / 2;
    int cy = 12 + (availH - side) / 2;
    gTE.canvasRect = {cx, cy, cx + side, cy + side};

    int y = 12;
    auto mvL = [&](int idx, int yy, int h = 24) {
        if (HWND hWnd = GetDlgItem(wnd, 6300 + idx)) MoveWindow(hWnd, px, yy, panelW, h, TRUE);
    };
    auto mvS = [&](int id, int yy, int h = 24) {
        if (HWND hWnd = GetDlgItem(wnd, id)) MoveWindow(hWnd, px, yy, panelW, h, TRUE);
    };
    auto mvB = [&](int id, int x, int yy, int w, int h = 32) {
        if (HWND hWnd = GetDlgItem(wnd, id)) MoveWindow(hWnd, x, yy, w, h, TRUE);
    };

    mvL(0, y); y += 24;
    if (HWND h = GetDlgItem(wnd, TE_COMBO_VIEW)) MoveWindow(h, px, y, panelW, 240, TRUE);
    y += 38;
    mvL(1, y); y += 24;
    if (HWND h = GetDlgItem(wnd, TE_COMBO_BRUSH)) MoveWindow(h, px, y, panelW - 114, 180, TRUE);
    mvB(TE_BTN_COLOR, px + panelW - 108, y, 108, 30);
    y += 36;
    mvL(2, y); y += 26; mvS(TE_SLD_BSIZE, y); y += 26; mvS(TE_SLD_BSTR, y); y += 30;
    mvL(3, y); y += 26; mvS(TE_SLD_BRI, y); y += 28;
    mvL(4, y); y += 26; mvS(TE_SLD_CON, y); y += 28;
    mvL(5, y); y += 26; mvS(TE_SLD_SAT, y); y += 28;
    mvL(6, y); y += 26; mvS(TE_SLD_HUE, y); y += 28;
    mvL(7, y); y += 26; mvS(TE_SLD_NORMAL, y); y += 28;
    mvL(8, y); y += 26; mvS(TE_SLD_ROUGH, y); y += 34;

    mvB(TE_BTN_UNDO, px, y, 96);
    mvB(TE_BTN_RESET, px + 102, y, 96);
    mvB(TE_BTN_SYNC, px + 204, y, panelW - 204);
    y += 42;
    mvL(9, y); y += 24;
    int bw3 = (panelW - 12) / 3;
    mvB(TE_BTN_SAVE_FBX, px, y, bw3);
    mvB(TE_BTN_SAVE_GLB, px + bw3 + 6, y, bw3);
    mvB(TE_BTN_SAVE_OBJ, px + 2 * (bw3 + 6), y, panelW - 2 * (bw3 + 6));

    if (gTE.status) MoveWindow(gTE.status, 12, ch - 32, cw - 24, 26, TRUE);
}

inline LRESULT CALLBACK teWndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        teLayoutControls(wnd);
        InvalidateRect(wnd, nullptr, TRUE);
        return 0;
    case WM_CREATE: {
        auto fnt = editorUIFont();
        int lblIdx = 0;
        auto mkLbl = [&](const char* txt) {
            HWND h = CreateWindowA("STATIC", txt, WS_CHILD | WS_VISIBLE, 0, 0, 396, 24,
                                   wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(6300 + lblIdx++)), nullptr, nullptr);
            SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
            return h;
        };
        auto mkSld = [&](int id, int mn, int mx, int val) {
            HWND h = CreateWindowA(TRACKBAR_CLASSA, "", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS, 0, 0, 396, 24,
                                   wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            SendMessageA(h, TBM_SETRANGE, TRUE, MAKELPARAM(mn, mx));
            SendMessageA(h, TBM_SETPOS, TRUE, val);
            return h;
        };
        auto mkBtn = [&](const char* txt, int id) {
            HWND h = CreateWindowA("BUTTON", txt, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 120, 32,
                                   wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
            return h;
        };

        mkLbl("Ansicht (live synchronisierte Maps):");
        HWND cv = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 396, 240,
                                wnd, reinterpret_cast<HMENU>(TE_COMBO_VIEW), nullptr, nullptr);
        SendMessageA(cv, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        for (const char* v : {"BaseColor (bearbeitbar)", "Normal (auto-angepasst)", "Roughness (auto-angepasst)",
                              "Height / Bump (auto-angepasst)", "AO (auto-angepasst)", "Opacity / Maske", "2x2 Kachelung"})
            SendMessageA(cv, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(v));
        SendMessageA(cv, CB_SETCURSEL, 0, 0);

        mkLbl("Pinsel-Werkzeug (LMB auf Textur):");
        HWND cb = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 280, 180,
                                wnd, reinterpret_cast<HMENU>(TE_COMBO_BRUSH), nullptr, nullptr);
        SendMessageA(cb, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        for (const char* b : {"Farbe malen", "Aufhellen (Dodge)", "Abdunkeln (Burn)", "Original (Radierer)"})
            SendMessageA(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(b));
        SendMessageA(cb, CB_SETCURSEL, 0, 0);
        mkBtn("Farbe...", TE_BTN_COLOR);

        mkLbl("Pinsel-Größe / Stärke:");
        mkSld(TE_SLD_BSIZE, 4, 100, 28); mkSld(TE_SLD_BSTR, 5, 100, 65);
        mkLbl("Helligkeit (-100..+100):"); mkSld(TE_SLD_BRI, -100, 100, 0);
        mkLbl("Kontrast (-100..+100):"); mkSld(TE_SLD_CON, -100, 100, 0);
        mkLbl("Sättigung (-100..+100):"); mkSld(TE_SLD_SAT, -100, 100, 0);
        mkLbl("Farbton (-180..+180°):"); mkSld(TE_SLD_HUE, -180, 180, 0);
        mkLbl("Normal / Relief-Stärke (0..300%):"); mkSld(TE_SLD_NORMAL, 0, 300, 150);
        mkLbl("Rauheits-Versatz (-50..+50%):"); mkSld(TE_SLD_ROUGH, -50, 50, 0);

        mkBtn("Undo", TE_BTN_UNDO);
        mkBtn("Reset", TE_BTN_RESET);
        mkBtn("Sync && Speichern", TE_BTN_SYNC);
        mkLbl("Mit angepassten Maps exportieren:");
        mkBtn("FBX + Tex", TE_BTN_SAVE_FBX);
        mkBtn("GLB + Tex", TE_BTN_SAVE_GLB);
        mkBtn("OBJ + Tex", TE_BTN_SAVE_OBJ);

        gTE.status = CreateWindowA("STATIC", "Bereit", WS_CHILD | WS_VISIBLE, 12, 740, 1180, 26,
                                   wnd, reinterpret_cast<HMENU>(TE_STATUS), nullptr, nullptr);
        SendMessageA(gTE.status, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        teLayoutControls(wnd);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        int x = short(LOWORD(lp)), y = short(HIWORD(lp));
        if (x >= gTE.canvasRect.left && x < gTE.canvasRect.right && y >= gTE.canvasRect.top && y < gTE.canvasRect.bottom) {
            tePushUndo();
            gTE.painting = true; gTE.lastPx = x; gTE.lastPy = y;
            SetCapture(wnd);
            teApplyBrush(x, y);
            InvalidateRect(wnd, &gTE.canvasRect, FALSE);
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (gTE.painting) {
            int x = short(LOWORD(lp)), y = short(HIWORD(lp));
            if (x >= gTE.canvasRect.left && x < gTE.canvasRect.right && y >= gTE.canvasRect.top && y < gTE.canvasRect.bottom) {
                teApplyBrush(x, y);
                InvalidateRect(wnd, &gTE.canvasRect, FALSE);
            }
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (gTE.painting) { gTE.painting = false; ReleaseCapture(); }
        return 0;
    case WM_HSCROLL: {
        HWND sld = reinterpret_cast<HWND>(lp);
        int id = GetDlgCtrlID(sld);
        int pos = int(SendMessageA(sld, TBM_GETPOS, 0, 0));
        switch (id) {
        case TE_SLD_BSIZE: gTE.brushSize = pos; break;
        case TE_SLD_BSTR: gTE.brushStr = float(pos) / 100.0f; break;
        case TE_SLD_BRI: gTE.brightness = float(pos) / 100.0f; teRecomputeMaps(); break;
        case TE_SLD_CON: gTE.contrast = float(pos) / 100.0f; teRecomputeMaps(); break;
        case TE_SLD_SAT: gTE.saturation = float(pos) / 100.0f; teRecomputeMaps(); break;
        case TE_SLD_HUE: gTE.hueDeg = float(pos); teRecomputeMaps(); break;
        case TE_SLD_NORMAL: gTE.normalStr = float(pos) / 100.0f; teRecomputeMaps(); break;
        case TE_SLD_ROUGH: gTE.roughOff = float(pos) / 100.0f; teRecomputeMaps(); break;
        }
        InvalidateRect(wnd, &gTE.canvasRect, FALSE);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == TE_COMBO_VIEW && code == CBN_SELCHANGE) {
            gTE.viewMode = int(SendMessageA(reinterpret_cast<HWND>(lp), CB_GETCURSEL, 0, 0));
            InvalidateRect(wnd, &gTE.canvasRect, FALSE);
        } else if (id == TE_COMBO_BRUSH && code == CBN_SELCHANGE) {
            gTE.brushTool = int(SendMessageA(reinterpret_cast<HWND>(lp), CB_GETCURSEL, 0, 0));
        } else if (id == TE_BTN_COLOR) {
            static COLORREF cust[16]{};
            CHOOSECOLORA cc{}; cc.lStructSize = sizeof(cc); cc.hwndOwner = wnd;
            cc.lpCustColors = cust; cc.rgbResult = RGB(gTE.brushR, gTE.brushG, gTE.brushB);
            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (ChooseColorA(&cc)) {
                gTE.brushR = GetRValue(cc.rgbResult);
                gTE.brushG = GetGValue(cc.rgbResult);
                gTE.brushB = GetBValue(cc.rgbResult);
            }
        } else if (id == TE_BTN_UNDO) {
            if (!gTE.undoStack.empty()) {
                gTE.paintBase.pixels = std::move(gTE.undoStack.back());
                gTE.undoStack.pop_back();
                teRecomputeMaps();
                InvalidateRect(wnd, &gTE.canvasRect, FALSE);
                teSetStatus("Letzten Pinselstrich rückgängig gemacht.");
            }
        } else if (id == TE_BTN_RESET) {
            gTE.paintBase = gTE.origBase;
            gTE.brightness = gTE.contrast = gTE.saturation = gTE.hueDeg = gTE.roughOff = 0.0f;
            gTE.normalStr = 1.5f;
            for (auto [sid, val] : std::vector<std::pair<int,int>>{{TE_SLD_BRI,0},{TE_SLD_CON,0},{TE_SLD_SAT,0},{TE_SLD_HUE,0},{TE_SLD_NORMAL,150},{TE_SLD_ROUGH,0}})
                if (HWND h = GetDlgItem(wnd, sid)) SendMessageA(h, TBM_SETPOS, TRUE, val);
            teRecomputeMaps();
            InvalidateRect(wnd, &gTE.canvasRect, FALSE);
            teSetStatus("Originaltextur wiederhergestellt.");
        } else if (id == TE_BTN_SYNC) {
            teSaveAndSyncAll(true);
        } else if (id == TE_BTN_SAVE_FBX) {
            teExport3D("fbx", true);
        } else if (id == TE_BTN_SAVE_GLB) {
            teExport3D("glb", true);
        } else if (id == TE_BTN_SAVE_OBJ) {
            teExport3D("obj", true);
        }
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        static HBRUSH darkBg = CreateSolidBrush(RGB(28, 34, 42));
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, RGB(215, 224, 236));
        SetBkColor(hdc, RGB(28, 34, 42));
        return reinterpret_cast<LRESULT>(darkBg);
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(wnd, &ps);
        RECT rc{}; GetClientRect(wnd, &rc);
        HBRUSH bg = CreateSolidBrush(RGB(28, 34, 42));
        FillRect(dc, &rc, bg); DeleteObject(bg);
        const RGBAImage* img = &gTE.editBase;
        bool tile = false;
        switch (gTE.viewMode) {
        case TE_VIEW_NORMAL: img = &gTE.syncNormal; break;
        case TE_VIEW_ROUGHNESS: img = &gTE.syncRough; break;
        case TE_VIEW_HEIGHT: img = &gTE.syncHeight; break;
        case TE_VIEW_AO: img = &gTE.syncAO; break;
        case TE_VIEW_ALPHA: img = gTE.hasAlpha ? &gTE.syncAlpha : &gTE.editBase; break;
        case TE_VIEW_TILE2X2: img = &gTE.editBase; tile = true; break;
        }
        teDrawImageToDC(dc, gTE.canvasRect, *img, tile);
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        gTE.wnd = nullptr; gTE.status = nullptr;
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

inline void openTextureEditor(HWND owner, const fs::path& rootDir, const MatEntry& m,
                              std::function<std::pair<DWORD, std::string>(const std::string&)> runCli,
                              std::function<void(const std::string&, const fs::path&)> onSynced,
                              const fs::path& optionalObj = {}) {
    gTE.rootDir = rootDir;
    gTE.matId = m.id;
    gTE.runCliCb = std::move(runCli);
    gTE.onSyncedCb = std::move(onSynced);
    gTE.optionalObjPath = optionalObj;
    gTE.undoStack.clear();
    gTE.brightness = gTE.contrast = gTE.saturation = gTE.hueDeg = gTE.roughOff = 0.0f;
    gTE.normalStr = 1.5f;
    gTE.viewMode = TE_VIEW_BASE;

    fs::path mdir = rootDir / m.relPath;
    auto findCh = [&](std::initializer_list<std::string> keys) -> fs::path {
        for (const auto& k : keys) {
            auto it = m.channels.find(k);
            if (it != m.channels.end() && fs::is_regular_file(mdir / it->second))
                return mdir / it->second;
        }
        return {};
    };

    fs::path bc = findCh({"BaseColor", "Albedo", "Diffuse"});
    if (bc.empty() || !decodeImageWIC(bc, 1024, gTE.origBase)) {
        MessageBoxA(owner, "Keine gültige BaseColor-Textur gefunden.", "KR Textur-Editor", MB_ICONERROR);
        return;
    }
    gTE.w = gTE.origBase.w; gTE.h = gTE.origBase.h;
    gTE.paintBase = gTE.origBase;

    gTE.origNormal = makeResizedOrSolid(findCh({"Normal_OpenGL", "Normal_DirectX"}), gTE.w, gTE.h, 128, 128, 255);
    gTE.origRough  = makeResizedOrSolid(findCh({"Roughness"}), gTE.w, gTE.h, 140, 140, 140);
    gTE.origHeight = makeResizedOrSolid(findCh({"Height", "Displacement", "Bump"}), gTE.w, gTE.h, 128, 128, 128);
    gTE.origAO     = makeResizedOrSolid(findCh({"AmbientOcclusion"}), gTE.w, gTE.h, 255, 255, 255);

    fs::path al = findCh({"Alpha", "Opacity"});
    gTE.hasAlpha = !al.empty();
    gTE.alphaRedOnly = false;
    gTE.syncAlpha.w = gTE.w; gTE.syncAlpha.h = gTE.h; gTE.syncAlpha.pixels.resize(size_t(gTE.w) * size_t(gTE.h) * 4);
    if (gTE.hasAlpha) {
        gTE.origAlpha = makeResizedOrSolid(al, gTE.w, gTE.h, 255, 255, 255);
        double rm = 0, gm = 0, bm = 0;
        size_t n = size_t(gTE.w) * size_t(gTE.h);
        for (size_t i = 0; i < n; i++) {
            rm += gTE.origAlpha.pixels[i*4+0];
            gm += gTE.origAlpha.pixels[i*4+1];
            bm += gTE.origAlpha.pixels[i*4+2];
        }
        rm /= (n * 255.0); gm /= (n * 255.0); bm /= (n * 255.0);
        gTE.alphaRedOnly = (rm > 0.01 && gm < rm * 0.25 && bm < rm * 0.25);
        for (size_t i = 0; i < n; i++) {
            uint8_t a = gTE.alphaRedOnly
                ? gTE.origAlpha.pixels[i*4+0]
                : uint8_t(lum01(gTE.origAlpha.pixels[i*4+0]/255.f, gTE.origAlpha.pixels[i*4+1]/255.f, gTE.origAlpha.pixels[i*4+2]/255.f) * 255.0f + 0.5f);
            gTE.syncAlpha.pixels[i*4+0] = a; gTE.syncAlpha.pixels[i*4+1] = a;
            gTE.syncAlpha.pixels[i*4+2] = a; gTE.syncAlpha.pixels[i*4+3] = 255;
        }
    } else {
        std::fill(gTE.syncAlpha.pixels.begin(), gTE.syncAlpha.pixels.end(), uint8_t(255));
    }

    teRecomputeMaps();

    if (gTE.wnd && IsWindow(gTE.wnd)) {
        ShowWindow(gTE.wnd, SW_SHOW);
        SetForegroundWindow(gTE.wnd);
        InvalidateRect(gTE.wnd, nullptr, TRUE);
    } else {
        static bool reg = false;
        if (!reg) {
            WNDCLASSA wc{}; wc.lpfnWndProc = teWndProc; wc.lpszClassName = "KRTextureEditorWnd";
            wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
            RegisterClassA(&wc); reg = true;
        }
        std::string title = "KR Textur-Editor  |  " + m.id + "  (" + std::to_string(gTE.w) + "x" + std::to_string(gTE.h) + " Arbeitskopie)";
        gTE.wnd = CreateWindowA("KRTextureEditorWnd", title.c_str(),
                                WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1260, 820,
                                owner, nullptr, nullptr, nullptr);
    }
    teSetStatus("Geladen: " + bc.filename().string() + (gTE.alphaRedOnly ? "  |  Quixel Rot-Kanal-Alpha erkannt!" : "") +
                "  |  Originaldateien bleiben unverändert.");
}

} // namespace KREditors

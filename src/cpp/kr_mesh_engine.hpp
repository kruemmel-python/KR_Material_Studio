#pragma once
// KR Material Studio V_2 - Integrated Procedural Mesh Engine
// Combines:
//   1. Native C++20 procedural primitives (Sphere, Box, Cylinder, Cone, Torus, Terrain, Boulder, Foliage, Vessel)
//   2. H:\KR-Garment-Studio (300 parametric garments via addon/cuts.tsv + KR_GARMENT.cmd)
//   3. H:\KR-Garment-Studio-objekts (100 procedural Viking/World objects via addon/viking_catalog.json + KR_VIKING.cmd)
// Loads any created mesh directly into the OpenGL 3D preview and hands it off to the Mesh Editor or exports FBX/GLB/OBJ.

namespace KREditors {

struct EngineCatalogItem {
    std::string id;
    std::string name;
    std::string category;
    std::string defaultMat;
    fs::path prebuiltPath; // optional direct .obj/.glb on disk for instant loading!
};

enum EngineSourceID {
    ENG_SRC_NATIVE = 0,
    ENG_SRC_GARMENT,
    ENG_SRC_GARMENT_EIRIK,
    ENG_SRC_VIKING,
    ENG_SRC_OUTFITS,
    ENG_SRC_SCENES
};

enum NativePrimID {
    PRIM_SPHERE = 0,
    PRIM_BOX,
    PRIM_CYLINDER,
    PRIM_CONE,
    PRIM_TORUS,
    PRIM_TERRAIN,
    PRIM_ROCK,
    PRIM_FOLIAGE,
    PRIM_VESSEL
};

enum EngineCtrlID {
    ENG_GL_CHILD = 7101,
    ENG_COMBO_SRC,
    ENG_EDIT_SEARCH,
    ENG_COMBO_ITEM,
    ENG_COMBO_MAT,
    ENG_COMBO_FIT,
    ENG_SLD_P1, // Size / Detail
    ENG_SLD_P2, // Height / Ratio
    ENG_SLD_P3, // Segments / LOD
    ENG_SLD_P4, // Noise / Roughness
    ENG_SLD_SEED,
    ENG_BTN_GENERATE,
    ENG_BTN_WIRE,
    ENG_BTN_TO_EDITOR,
    ENG_BTN_SAVE_FBX,
    ENG_BTN_SAVE_GLB,
    ENG_BTN_SAVE_OBJ,
    ENG_STATUS
};

struct SavedMeshOverride {
    std::string texMatId;
    fs::path texDir;
    bool hasCustomMesh = false;
    EditableMesh mesh;
};

struct MeshEngineState {
    HWND wnd = nullptr, glWnd = nullptr, status = nullptr;
    HDC glDC = nullptr;
    HGLRC glRC = nullptr;
    GLuint texId = 0;
    bool wireframe = false;
    int source = ENG_SRC_NATIVE;
    int primIdx = PRIM_TERRAIN;
    float pSize = 1.0f;
    float pHeight = 0.8f;
    int pSegs = 28;
    float pNoise = 0.35f;
    int pSeed = 42;
    int fitIdx = 1; // regular
    float yaw = 0.55f, pitch = 0.32f, zoom = 1.0f;
    bool dragging = false;
    int lastX = 0, lastY = 0;

    EditableMesh mesh;
    fs::path rootDir;
    fs::path baseMatTexDir;
    std::string baseMatId;
    fs::path activeMatTexDir;
    fs::path lastGeneratedObj;
    std::string activeMatId;
    std::string currentItemKey = "native:5";
    std::unordered_map<std::string, SavedMeshOverride> savedOverrides;
    std::string statusText = "Bereit";

    std::vector<EngineCatalogItem> garmentItems;
    std::vector<EngineCatalogItem> garmentEirikItems;
    std::vector<EngineCatalogItem> vikingItems;
    std::vector<EngineCatalogItem> outfitItems;
    std::vector<EngineCatalogItem> sceneItems;
    std::vector<std::string> vikingMaterials;
    std::vector<EngineCatalogItem> filteredItems;

    std::function<void(const fs::path&, const std::string&, const std::string&, const fs::path&)> openInMeshEditorCb;
    std::function<std::pair<DWORD, std::string>(const std::string&)> runCliCb;
};

static MeshEngineState gENG;

inline float engHash2(int x, int y, int seed) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(seed) * 1442695041u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    return float((h ^ (h >> 16u)) & 0xFFFFu) / 65535.0f;
}

inline float engNoise2(float x, float y, int seed) {
    int ix = int(std::floor(x)), iy = int(std::floor(y));
    float fx = x - float(ix), fy = y - float(iy);
    float u = fx * fx * (3.0f - 2.0f * fx);
    float v = fy * fy * (3.0f - 2.0f * fy);
    float a = engHash2(ix, iy, seed), b = engHash2(ix + 1, iy, seed);
    float c = engHash2(ix, iy + 1, seed), d = engHash2(ix + 1, iy + 1, seed);
    return (a * (1.0f - u) + b * u) * (1.0f - v) + (c * (1.0f - u) + d * u) * v;
}

inline float engFbm(float x, float y, int seed) {
    float val = 0.0f, amp = 0.5f, freq = 1.0f;
    for (int i = 0; i < 4; i++) {
        val += amp * (engNoise2(x * freq, y * freq, seed + i * 31) * 2.0f - 1.0f);
        freq *= 2.05f; amp *= 0.48f;
    }
    return val;
}

inline void engSetStatus(const std::string& s) {
    gENG.statusText = s;
    if (gENG.status) SetWindowTextA(gENG.status, s.c_str());
}

inline std::string engSanitizeId(const std::string& relStr) {
    std::string out;
    out.reserve(relStr.size());
    for (unsigned char c : relStr) {
        if (c == '\\' || c == '/' || c == ':' || c == ' ') out.push_back('_');
        else if (std::isalnum(c) || c == '-' || c == '_' || c == '.') out.push_back(char(c));
    }
    return out;
}

inline void engLoadExternalCatalogs() {
    gENG.garmentItems.clear();
    gENG.garmentEirikItems.clear();
    gENG.vikingItems.clear();
    gENG.vikingMaterials.clear();

    // Index prebuilt Factory-2.0 OBJs for instant loading of all 300 Astrid + 300 Eirik cuts
    std::unordered_map<std::string, fs::path> astridObjs, eirikObjs;
    auto indexFactoryDir = [](const fs::path& root, std::unordered_map<std::string, fs::path>& outMap) {
        std::error_code ec;
        if (!fs::is_directory(root, ec)) return;
        for (const auto& d : fs::directory_iterator(root, ec)) {
            if (!d.is_directory()) continue;
            fs::path obj = d.path() / "garment.obj";
            if (!fs::is_regular_file(obj, ec)) continue;
            std::string dn = d.path().filename().string();
            auto dash = dn.find('-');
            if (dash != std::string::npos && dash + 1 < dn.size())
                outMap[dn.substr(dash + 1)] = obj;
            else
                outMap[dn] = obj;
        }
    };
    indexFactoryDir(L"H:\\KR-Garment-Studio\\exports\\Factory-2.0\\Astrid", astridObjs);
    indexFactoryDir(L"H:\\KR-Garment-Studio\\exports\\Factory-2.0\\Eirik", eirikObjs);

    // 1. Parse H:\KR-Garment-Studio\addon\cuts.tsv (300 parametric garment models)
    fs::path cutsPath = L"H:\\KR-Garment-Studio\\addon\\cuts.tsv";
    if (fs::is_regular_file(cutsPath)) {
        std::ifstream f(cutsPath);
        std::string line;
        while (std::getline(f, line)) {
            if (line.empty() || line[0] == '#') continue;
            std::vector<std::string> cols;
            std::stringstream ss(line);
            std::string tok;
            while (std::getline(ss, tok, '|')) cols.push_back(tok);
            if (cols.size() >= 5) {
                EngineCatalogItem it;
                it.id = cols[0];
                it.category = cols[1];
                it.name = cols[2];
                it.defaultMat = cols[4];
                if (auto ai = astridObjs.find(it.id); ai != astridObjs.end()) it.prebuiltPath = ai->second;
                gENG.garmentItems.push_back(it);

                if (auto ei = eirikObjs.find(it.id); ei != eirikObjs.end()) {
                    EngineCatalogItem eit = it;
                    eit.prebuiltPath = ei->second;
                    eit.category = "Eirik / " + it.category;
                    gENG.garmentEirikItems.push_back(std::move(eit));
                }
            }
        }
    }

    // 2. Parse H:\KR-Garment-Studio-objekts\addon\viking_catalog.json (100 generators + 30 materials)
    fs::path vcat = L"H:\\KR-Garment-Studio-objekts\\addon\\viking_catalog.json";
    if (fs::is_regular_file(vcat)) {
        std::ifstream f(vcat);
        std::string txt((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        // Parse "materials": { "key": { ... } }
        auto mpos = txt.find("\"materials\"");
        auto ipos = txt.find("\"items\"");
        if (mpos != std::string::npos && ipos != std::string::npos && mpos < ipos) {
            std::string mblk = txt.substr(mpos, ipos - mpos);
            size_t p = mblk.find('{');
            int depth = 0;
            while (p < mblk.size()) {
                if (mblk[p] == '{') depth++;
                else if (mblk[p] == '}') { if (--depth == 0) break; }
                else if (mblk[p] == '"' && depth == 1) {
                    size_t e = mblk.find('"', p + 1);
                    if (e == std::string::npos) break;
                    gENG.vikingMaterials.push_back(mblk.substr(p + 1, e - p - 1));
                    p = e;
                }
                p++;
            }
        }
        // Parse "items": { "Langhaustisch": { "category": "...", "default_material": "..." }, ... }
        if (ipos != std::string::npos) {
            size_t p = txt.find('{', ipos);
            int depth = 0;
            size_t objStart = 0;
            std::string curKey;
            while (p != std::string::npos && p < txt.size()) {
                if (txt[p] == '{') {
                    depth++;
                    if (depth == 2) objStart = p;
                } else if (txt[p] == '}') {
                    if (depth == 2 && !curKey.empty()) {
                        std::string body = txt.substr(objStart, p - objStart + 1);
                        auto grab = [&](const char* k) -> std::string {
                            std::string pat = std::string("\"") + k + "\"";
                            size_t kp = body.find(pat);
                            if (kp == std::string::npos) return "";
                            size_t cp = body.find(':', kp + pat.size());
                            if (cp == std::string::npos) return "";
                            size_t q1 = body.find('"', cp + 1);
                            if (q1 == std::string::npos) return "";
                            size_t q2 = body.find('"', q1 + 1);
                            return (q2 == std::string::npos) ? "" : body.substr(q1 + 1, q2 - q1 - 1);
                        };
                        EngineCatalogItem it;
                        it.id = curKey;
                        it.name = grab("label");
                        if (it.name.empty()) it.name = curKey;
                        it.category = grab("category");
                        it.defaultMat = grab("default_material");
                        fs::path pb = fs::path(L"H:\\KR-Garment-Studio-objekts\\exports\\assets_100") / curKey / (curKey + ".obj");
                        if (fs::is_regular_file(pb)) it.prebuiltPath = pb;
                        gENG.vikingItems.push_back(std::move(it));
                        curKey.clear();
                    }
                    if (--depth == 0) break;
                } else if (txt[p] == '"' && depth == 1) {
                    size_t e = txt.find('"', p + 1);
                    if (e == std::string::npos) break;
                    curKey = txt.substr(p + 1, e - p - 1);
                    p = e;
                }
                p++;
            }
        }
    }

    // 3. Scan ALL ready-made outfit meshes in H:\KR-Garment-Studio\exports\Outfits-2.0
    gENG.outfitItems.clear();
    fs::path outfitsRoot = L"H:\\KR-Garment-Studio\\exports\\Outfits-2.0";
    if (fs::is_directory(outfitsRoot)) {
        std::error_code ec;
        for (const auto& e : fs::recursive_directory_iterator(outfitsRoot, ec)) {
            if (!e.is_regular_file()) continue;
            std::string ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return char(std::tolower(c)); });
            if (ext != ".glb" && ext != ".obj") continue;
            fs::path rel = fs::relative(e.path(), outfitsRoot, ec);
            EngineCatalogItem it;
            std::string relNoExt = rel.parent_path().string() + "__" + e.path().stem().string();
            it.id = engSanitizeId(relNoExt);
            it.name = rel.stem().string();
            it.category = rel.parent_path().string();
            for (char& ch : it.category) if (ch == '\\') ch = '/';
            it.prebuiltPath = e.path();
            gENG.outfitItems.push_back(std::move(it));
        }
        std::sort(gENG.outfitItems.begin(), gENG.outfitItems.end(),
                  [](const EngineCatalogItem& a, const EngineCatalogItem& b){ return a.category + a.name < b.category + b.name; });
    }

    // 4. Scan ALL ready-made scene objects in H:\KR-Garment-Studio-objekts\exports\scenes
    gENG.sceneItems.clear();
    fs::path scenesRoot = L"H:\\KR-Garment-Studio-objekts\\exports\\scenes";
    if (fs::is_directory(scenesRoot)) {
        std::error_code ec;
        for (const auto& e : fs::recursive_directory_iterator(scenesRoot, ec)) {
            if (!e.is_regular_file()) continue;
            std::string ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return char(std::tolower(c)); });
            if (ext != ".glb" && ext != ".obj") continue;
            fs::path rel = fs::relative(e.path(), scenesRoot, ec);
            EngineCatalogItem it;
            std::string relNoExt = rel.parent_path().string() + "__" + e.path().stem().string();
            it.id = engSanitizeId(relNoExt);
            it.name = e.path().stem().string();
            it.category = rel.begin() != rel.end() ? rel.begin()->string() : "scenes";
            it.prebuiltPath = e.path();
            gENG.sceneItems.push_back(std::move(it));
        }
        std::sort(gENG.sceneItems.begin(), gENG.sceneItems.end(),
                  [](const EngineCatalogItem& a, const EngineCatalogItem& b){ return a.category + a.name < b.category + b.name; });
    }
}

inline void engBuildNativePrimitive(EditableMesh& m, int prim, float size, float height, int segs, float noise, int seed) {
    m = EditableMesh{};
    m.matId = gENG.activeMatId.empty() ? "engine_mesh" : gENG.activeMatId;
    segs = std::clamp(segs, 6, 96);
    float r = std::max(0.1f, size);
    float h = std::max(0.1f, height);

    auto addV = [&](float x, float y, float z, float u, float v) {
        m.origVerts.push_back({x, y, z});
        m.uvs.push_back({u, v});
        return int(m.origVerts.size()) - 1;
    };
    auto addQuad = [&](int a, int b, int c, int d) {
        TriRef t1; t1.v[0] = a; t1.v[1] = b; t1.v[2] = c; t1.vt[0] = a; t1.vt[1] = b; t1.vt[2] = c;
        TriRef t2; t2.v[0] = a; t2.v[1] = c; t2.v[2] = d; t2.vt[0] = a; t2.vt[1] = c; t2.vt[2] = d;
        m.tris.push_back(t1);
        m.tris.push_back(t2);
    };

    if (prim == PRIM_SPHERE || prim == PRIM_ROCK) {
        int rings = std::max(6, segs / 2 + 2);
        for (int iy = 0; iy <= rings; iy++) {
            float v = float(iy) / float(rings);
            float phi = v * 3.14159265f;
            for (int ix = 0; ix <= segs; ix++) {
                float u = float(ix) / float(segs);
                float th = u * 6.2831853f;
                float nx = std::sin(phi) * std::cos(th);
                float ny = std::cos(phi);
                float nz = std::sin(phi) * std::sin(th);
                float disp = 1.0f;
                if (prim == PRIM_ROCK) {
                    float f = engFbm(nx * 2.2f + nz * 1.4f, ny * 2.2f - nz * 0.9f, seed);
                    float ridge = 1.0f - std::abs(f);
                    disp = 0.72f + (f * 0.4f + ridge * 0.35f) * std::max(0.15f, noise * 1.3f);
                } else if (noise > 0.01f) {
                    disp = 1.0f + engFbm(u * 4.0f, v * 4.0f, seed) * noise * 0.35f;
                }
                addV(nx * r * disp, ny * r * (prim == PRIM_ROCK ? 0.72f : 1.0f) * disp, nz * r * disp, u, v);
            }
        }
        int row = segs + 1;
        for (int iy = 0; iy < rings; iy++)
            for (int ix = 0; ix < segs; ix++)
                addQuad(iy * row + ix, (iy + 1) * row + ix, (iy + 1) * row + ix + 1, iy * row + ix + 1);
    } else if (prim == PRIM_BOX) {
        int n = std::clamp(segs / 4, 1, 16);
        float hx = r * 0.75f, hy = h * 0.75f, hz = r * 0.75f;
        auto face = [&](Vec3 o, Vec3 du, Vec3 dv) {
            int base = int(m.origVerts.size());
            for (int iy = 0; iy <= n; iy++) {
                float v = float(iy) / n;
                for (int ix = 0; ix <= n; ix++) {
                    float u = float(ix) / n;
                    Vec3 p = o + du * (u * 2.0f - 1.0f) + dv * (v * 2.0f - 1.0f);
                    if (noise > 0.01f) {
                        Vec3 d = vNorm(p);
                        float spher = std::min(1.0f, noise * 0.65f);
                        float sr = std::max(hx, std::max(hy, hz));
                        p = p * (1.0f - spher) + d * (sr * 0.85f) * spher;
                    }
                    addV(p.x, p.y, p.z, u, v);
                }
            }
            int row = n + 1;
            for (int iy = 0; iy < n; iy++)
                for (int ix = 0; ix < n; ix++)
                    addQuad(base + iy * row + ix, base + (iy + 1) * row + ix, base + (iy + 1) * row + ix + 1, base + iy * row + ix + 1);
        };
        face({0, 0, hz}, {hx, 0, 0}, {0, hy, 0});
        face({0, 0, -hz}, {-hx, 0, 0}, {0, hy, 0});
        face({hx, 0, 0}, {0, 0, -hz}, {0, hy, 0});
        face({-hx, 0, 0}, {0, 0, hz}, {0, hy, 0});
        face({0, hy, 0}, {hx, 0, 0}, {0, 0, -hz});
        face({0, -hy, 0}, {hx, 0, 0}, {0, 0, hz});
    } else if (prim == PRIM_CYLINDER || prim == PRIM_CONE) {
        int rings = std::max(2, segs / 4);
        float rTop = (prim == PRIM_CONE) ? 0.02f : r * 0.65f;
        float rBot = r * 0.65f;
        for (int iy = 0; iy <= rings; iy++) {
            float v = float(iy) / rings;
            float y = (v - 0.5f) * h * 1.6f;
            float rr = rBot * (1.0f - v) + rTop * v;
            for (int ix = 0; ix <= segs; ix++) {
                float u = float(ix) / segs;
                float th = u * 6.2831853f;
                float disp = 1.0f + (noise > 0.01f ? engFbm(u * 4.0f, v * 3.0f, seed) * noise * 0.2f : 0.0f);
                addV(std::cos(th) * rr * disp, y, std::sin(th) * rr * disp, u, v);
            }
        }
        int row = segs + 1;
        for (int iy = 0; iy < rings; iy++)
            for (int ix = 0; ix < segs; ix++)
                addQuad(iy * row + ix, (iy + 1) * row + ix, (iy + 1) * row + ix + 1, iy * row + ix + 1);
        // Bottom cap
        int cBot = addV(0, -0.8f * h, 0, 0.5f, 0.5f);
        for (int ix = 0; ix < segs; ix++) {
            TriRef t; t.v[0] = cBot; t.v[1] = ix; t.v[2] = ix + 1; t.vt[0] = cBot; t.vt[1] = ix; t.vt[2] = ix + 1;
            m.tris.push_back(t);
        }
    } else if (prim == PRIM_TORUS) {
        int sides = std::max(8, segs / 2);
        float R = r * 0.78f, tr = std::max(0.08f, h * 0.34f);
        for (int i = 0; i <= segs; i++) {
            float u = float(i) / segs, a = u * 6.2831853f;
            for (int j = 0; j <= sides; j++) {
                float v = float(j) / sides, b = v * 6.2831853f;
                float rr = R + tr * std::cos(b);
                float d = 1.0f + (noise > 0.01f ? engFbm(u * 5.0f, v * 3.0f, seed) * noise * 0.15f : 0.0f);
                addV(rr * std::cos(a) * d, tr * std::sin(b) * d, rr * std::sin(a) * d, u * 2.0f, v);
            }
        }
        int row = sides + 1;
        for (int i = 0; i < segs; i++)
            for (int j = 0; j < sides; j++)
                addQuad(i * row + j, (i + 1) * row + j, (i + 1) * row + j + 1, i * row + j + 1);
    } else if (prim == PRIM_TERRAIN) {
        int n = std::clamp(segs, 8, 80);
        float span = r * 2.2f;
        for (int iz = 0; iz <= n; iz++) {
            float v = float(iz) / n;
            for (int ix = 0; ix <= n; ix++) {
                float u = float(ix) / n;
                float x = (u - 0.5f) * span;
                float z = (v - 0.5f) * span;
                float y = engFbm(u * 3.8f, v * 3.8f, seed) * h * (0.4f + noise * 1.4f);
                // Smooth bowl falloff at edges
                float ex = (u - 0.5f) * 2.0f, ez = (v - 0.5f) * 2.0f;
                float edge = std::max(0.0f, 1.0f - (ex * ex + ez * ez) * 0.45f);
                addV(x, y * edge, z, u * 2.0f, v * 2.0f);
            }
        }
        int row = n + 1;
        for (int iz = 0; iz < n; iz++)
            for (int ix = 0; ix < n; ix++)
                addQuad(iz * row + ix, (iz + 1) * row + ix, (iz + 1) * row + ix + 1, iz * row + ix + 1);
    } else if (prim == PRIM_FOLIAGE) {
        int cards = std::clamp(segs / 3, 3, 18);
        float cw = r * 0.42f, ch = h * 1.25f;
        for (int k = 0; k < cards; k++) {
            float ang = engHash2(k, 1, seed) * 6.2831853f;
            float ox = (engHash2(k, 2, seed) - 0.5f) * r * 0.7f;
            float oz = (engHash2(k, 3, seed) - 0.5f) * r * 0.7f;
            float bend = (engHash2(k, 4, seed) * 0.6f + 0.2f) * noise * r * 0.55f;
            float cs = std::cos(ang), sn = std::sin(ang);
            int base = int(m.origVerts.size());
            for (int iy = 0; iy <= 4; iy++) {
                float v = float(iy) / 4.0f;
                float y = v * ch;
                float out = bend * v * v;
                for (int ix = 0; ix <= 2; ix++) {
                    float u = float(ix) / 2.0f;
                    float lx = (u - 0.5f) * cw * (1.0f - 0.35f * v);
                    addV(ox + lx * cs - out * sn, y, oz + lx * sn + out * cs, u, v);
                }
            }
            for (int iy = 0; iy < 4; iy++)
                for (int ix = 0; ix < 2; ix++)
                    addQuad(base + iy * 3 + ix, base + (iy + 1) * 3 + ix, base + (iy + 1) * 3 + ix + 1, base + iy * 3 + ix + 1);
        }
    } else if (prim == PRIM_VESSEL) {
        int rings = 14;
        for (int iy = 0; iy <= rings; iy++) {
            float v = float(iy) / rings;
            float y = (v - 0.5f) * h * 1.5f;
            float profile = 0.35f + 0.65f * std::sin(v * 2.6f) * (1.0f - 0.22f * v);
            if (v > 0.85f) profile += (v - 0.85f) * 1.1f; // flared rim
            float rr = r * 0.58f * profile;
            for (int ix = 0; ix <= segs; ix++) {
                float u = float(ix) / segs, th = u * 6.2831853f;
                addV(std::cos(th) * rr, y, std::sin(th) * rr, u, v);
            }
        }
        int row = segs + 1;
        for (int iy = 0; iy < rings; iy++)
            for (int ix = 0; ix < segs; ix++)
                addQuad(iy * row + ix, (iy + 1) * row + ix, (iy + 1) * row + ix + 1, iy * row + ix + 1);
    }

    m.sculptVerts = m.origVerts;
    m.computeBounds(m.origVerts);
    m.buildAdjacency();
    m.applyGlobalDeformers();
}

inline void engFreeGL() {
    if (gENG.glRC && gENG.glDC) {
        wglMakeCurrent(gENG.glDC, gENG.glRC);
        if (gENG.texId) { glDeleteTextures(1, &gENG.texId); gENG.texId = 0; }
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(gENG.glRC);
        gENG.glRC = nullptr;
    }
    if (gENG.glDC && gENG.glWnd) { ReleaseDC(gENG.glWnd, gENG.glDC); gENG.glDC = nullptr; }
}

inline bool engGenerateAutoPBR(const fs::path& outDir, const std::string& id, int primOrStyle, int seed, bool alphaLeaf = false) {
    // Only call when NO real texture exists! Generates seamless 512x512 BaseColor, Normal, Roughness, Height, AO (+Alpha).
    if (fs::is_regular_file(outDir / (id + "_BaseColor.png")) && fs::is_regular_file(outDir / (id + "_Normal.png")))
        return true;
    std::error_code ec;
    fs::create_directories(outDir, ec);
    const int W = 512, H = 512;
    size_t N = size_t(W) * size_t(H);
    std::vector<uint8_t> bc(N * 4, 255), nm(N * 4, 255), rg(N * 4, 255), ht(N * 4, 255), ao(N * 4, 255), al(N * 4, 255);
    std::vector<float> hmap(N, 0.5f);

    // Choose sensible natural palette based on mesh type (or deterministic hash of id)
    uint32_t idHash = uint32_t(seed);
    for (unsigned char ch : id) idHash = idHash * 131u + ch;
    int style = primOrStyle;
    if (style < 0) style = int(idHash % 4u);

    float cr0 = 0.45f, cg0 = 0.43f, cb0 = 0.40f; // base dark
    float cr1 = 0.68f, cg1 = 0.64f, cb1 = 0.58f; // base light
    float baseRough = 0.72f;
    if (style == PRIM_TERRAIN || style == 1) {      // earth / rock-ground
        cr0 = 0.30f; cg0 = 0.25f; cb0 = 0.19f;
        cr1 = 0.54f; cg1 = 0.46f; cb1 = 0.34f; baseRough = 0.85f;
    } else if (style == PRIM_ROCK || style == 2) {  // slate / granite rock
        cr0 = 0.32f; cg0 = 0.33f; cb0 = 0.35f;
        cr1 = 0.60f; cg1 = 0.58f; cb1 = 0.54f; baseRough = 0.78f;
    } else if (style == PRIM_FOLIAGE || alphaLeaf) {// botanical green leaf
        cr0 = 0.12f; cg0 = 0.28f; cb0 = 0.09f;
        cr1 = 0.34f; cg1 = 0.56f; cb1 = 0.20f; baseRough = 0.52f;
    } else if (style == PRIM_VESSEL) {              // warm terracotta
        cr0 = 0.52f; cg0 = 0.30f; cb0 = 0.21f;
        cr1 = 0.74f; cg1 = 0.48f; cb1 = 0.34f; baseRough = 0.62f;
    } else {                                        // brushed warm stone/wood
        cr0 = 0.38f; cg0 = 0.33f; cb0 = 0.27f;
        cr1 = 0.64f; cg1 = 0.57f; cb1 = 0.48f; baseRough = 0.66f;
    }

    // Tileable domain-wrapped FBM (periodic over [0, 1))
    auto tileNoise = [&](float u, float v, float freq, int sd) {
        float x = u * freq, y = v * freq;
        int ix = int(std::floor(x)), iy = int(std::floor(y));
        int P = std::max(1, int(freq));
        float fx = x - float(ix), fy = y - float(iy);
        fx = fx * fx * (3.0f - 2.0f * fx);
        fy = fy * fy * (3.0f - 2.0f * fy);
        int x0 = ((ix % P) + P) % P, x1 = (x0 + 1) % P;
        int y0 = ((iy % P) + P) % P, y1 = (y0 + 1) % P;
        float a = engHash2(x0, y0, sd), b = engHash2(x1, y0, sd);
        float c = engHash2(x0, y1, sd), d = engHash2(x1, y1, sd);
        return (a * (1.0f - fx) + b * fx) * (1.0f - fy) + (c * (1.0f - fx) + d * fx) * fy;
    };

    for (int y = 0; y < H; y++) {
        float v = float(y) / float(H);
        for (int x = 0; x < W; x++) {
            float u = float(x) / float(W);
            float n1 = tileNoise(u, v, 8.0f, int(idHash & 0x7FFF));
            float n2 = tileNoise(u, v, 16.0f, int((idHash + 71) & 0x7FFF));
            float n3 = tileNoise(u, v, 32.0f, int((idHash + 193) & 0x7FFF));
            float f = std::clamp(n1 * 0.55f + n2 * 0.30f + n3 * 0.15f, 0.0f, 1.0f);
            size_t i = size_t(y) * W + x;
            hmap[i] = f;

            float r = cr0 + (cr1 - cr0) * f;
            float g = cg0 + (cg1 - cg0) * f;
            float b = cb0 + (cb1 - cb0) * f;
            uint8_t av = 255;
            if (alphaLeaf) {
                float dx = (u - 0.5f) * 2.0f, dy = (v - 0.5f) * 2.0f;
                float leafShape = 1.0f - (dx * dx * 2.2f + dy * dy * 1.15f) + (n2 - 0.5f) * 0.25f;
                av = (leafShape > 0.0f) ? 255 : 0;
            }
            bc[i*4+0] = uint8_t(std::clamp(r, 0.0f, 1.0f) * 255.0f);
            bc[i*4+1] = uint8_t(std::clamp(g, 0.0f, 1.0f) * 255.0f);
            bc[i*4+2] = uint8_t(std::clamp(b, 0.0f, 1.0f) * 255.0f);
            bc[i*4+3] = av;
            al[i*4+0] = al[i*4+1] = al[i*4+2] = av; al[i*4+3] = 255;

            uint8_t hv = uint8_t(f * 255.0f);
            ht[i*4+0] = ht[i*4+1] = ht[i*4+2] = hv; ht[i*4+3] = 255;
            uint8_t rv = uint8_t(std::clamp(baseRough + (0.5f - f) * 0.28f, 0.12f, 0.98f) * 255.0f);
            rg[i*4+0] = rg[i*4+1] = rg[i*4+2] = rv; rg[i*4+3] = 255;
            uint8_t aov = uint8_t(std::clamp(0.68f + f * 0.32f, 0.25f, 1.0f) * 255.0f);
            ao[i*4+0] = ao[i*4+1] = ao[i*4+2] = aov; ao[i*4+3] = 255;
        }
    }

    // Sobel tangent-space OpenGL Normal (+Y up)
    for (int y = 0; y < H; y++) {
        int yu = (y == 0) ? H - 1 : y - 1, yd = (y == H - 1) ? 0 : y + 1;
        for (int x = 0; x < W; x++) {
            int xl = (x == 0) ? W - 1 : x - 1, xr = (x == W - 1) ? 0 : x + 1;
            float gx = (hmap[size_t(y)*W + xr] - hmap[size_t(y)*W + xl]) * 3.2f;
            float gy = (hmap[size_t(yd)*W + x] - hmap[size_t(yu)*W + x]) * 3.2f;
            float nx = -gx, ny = gy, nz = 1.0f;
            float nl = std::sqrt(nx*nx + ny*ny + nz*nz) + 1e-6f;
            size_t i = size_t(y) * W + x;
            nm[i*4+0] = uint8_t(((nx/nl)*0.5f + 0.5f) * 255.0f);
            nm[i*4+1] = uint8_t(((ny/nl)*0.5f + 0.5f) * 255.0f);
            nm[i*4+2] = uint8_t(((nz/nl)*0.5f + 0.5f) * 255.0f);
            nm[i*4+3] = 255;
        }
    }

    bool ok = savePngRGBAWIC(outDir / (id + "_BaseColor.png"), W, H, bc.data());
    ok &= savePngRGBAWIC(outDir / (id + "_Normal.png"), W, H, nm.data());
    ok &= savePngRGBAWIC(outDir / (id + "_Roughness.png"), W, H, rg.data());
    ok &= savePngRGBAWIC(outDir / (id + "_Height.png"), W, H, ht.data());
    ok &= savePngRGBAWIC(outDir / (id + "_AO.png"), W, H, ao.data());
    if (alphaLeaf) {
        ok &= savePngRGBAWIC(outDir / (id + "_Opacity_Mask.png"), W, H, al.data());
        ok &= savePngRGBAWIC(outDir / (id + "_BaseColor_RGBA.png"), W, H, bc.data());
    }
    return ok;
}

inline void engUploadTexture(const fs::path& dirHint = {}) {
    if (!gENG.glDC || !gENG.glRC) return;
    wglMakeCurrent(gENG.glDC, gENG.glRC);
    if (gENG.texId) { glDeleteTextures(1, &gENG.texId); gENG.texId = 0; }
    fs::path dir = !dirHint.empty() ? dirHint : gENG.activeMatTexDir;

    auto findBaseTex = [](const fs::path& d) -> fs::path {
        if (d.empty() || !fs::is_directory(d)) return {};
        fs::path best;
        for (const auto& entry : fs::directory_iterator(d)) {
            if (!entry.is_regular_file()) continue;
            std::string lo = entry.path().filename().string();
            std::transform(lo.begin(), lo.end(), lo.begin(), [](unsigned char c){ return char(std::tolower(c)); });
            if ((lo.find("basecolor_rgba") != std::string::npos || lo.find("basecolor") != std::string::npos ||
                 lo.find("albedo") != std::string::npos || lo.find("diffuse") != std::string::npos) &&
                (lo.ends_with(".png") || lo.ends_with(".jpg") || lo.ends_with(".jpeg"))) {
                best = entry.path();
                if (lo.find("basecolor_rgba") != std::string::npos) break;
            }
        }
        return best;
    };

    fs::path found = findBaseTex(dir);
    bool autoGen = false;
    if (found.empty()) {
        // Automatic fallback: generate real seamless PBR textures when NONE exist!
        std::string id = gENG.mesh.matId.empty() ? "engine_mesh" : gENG.mesh.matId;
        fs::path autoDir = gENG.rootDir / "cache" / "auto_textures" / id;
        bool isLeaf = (gENG.source == ENG_SRC_NATIVE && gENG.primIdx == PRIM_FOLIAGE);
        int style = (gENG.source == ENG_SRC_NATIVE) ? gENG.primIdx : -1;
        if (engGenerateAutoPBR(autoDir, id, style, gENG.pSeed, isLeaf)) {
            gENG.activeMatTexDir = autoDir;
            found = findBaseTex(autoDir);
            autoGen = true;
        }
    }

    RGBAImage img;
    gENG.mesh.hasAlpha = false;
    if (!found.empty() && decodeImageWIC(found, 1024, img)) {
        gENG.mesh.loadedTexName = found.filename().string() + (autoGen ? " (auto-generiert)" : "");
        for (size_t i = 3; i < img.pixels.size(); i += 4)
            if (img.pixels[i] < 245) { gENG.mesh.hasAlpha = true; break; }
        glGenTextures(1, &gENG.texId);
        glBindTexture(GL_TEXTURE_2D, gENG.texId);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());
    }
}

inline void engRender(const fs::path* savePng = nullptr) {
    if (!gENG.glWnd || !gENG.glDC || !gENG.glRC) return;
    RECT rc{}; GetClientRect(gENG.glWnd, &rc);
    int w = std::max(1, int(rc.right)), h = std::max(1, int(rc.bottom));
    wglMakeCurrent(gENG.glDC, gENG.glRC);
    glViewport(0, 0, w, h);
    glClearColor(0.17f, 0.20f, 0.25f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    double dist = double(std::max(0.2f, gENG.mesh.radius)) * 2.9 / std::max(0.2f, gENG.zoom);
    glMatrixMode(GL_PROJECTION);
    double pr[16];
    mePerspective(42.0, double(w) / double(h), std::max(0.01, dist * 0.02), dist * 20.0 + 10.0, pr);
    glLoadMatrixd(pr);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.0f, 0.0f, float(-dist));
    glRotatef(gENG.pitch * 57.29578f, 1.0f, 0.0f, 0.0f);
    glRotatef(gENG.yaw * 57.29578f, 0.0f, 1.0f, 0.0f);
    glTranslatef(-gENG.mesh.center.x, -gENG.mesh.center.y, -gENG.mesh.center.z);

    // Subtle ground grid
    glDisable(GL_LIGHTING); glDisable(GL_TEXTURE_2D);
    glBegin(GL_LINES);
    glColor3f(0.25f, 0.30f, 0.36f);
    float gy = gENG.mesh.bboxMin.y;
    float gs = std::max(1.0f, gENG.mesh.radius * 1.4f);
    for (int i = -5; i <= 5; i++) {
        float t = gs * float(i) / 5.0f;
        glVertex3f(gENG.mesh.center.x + t, gy, gENG.mesh.center.z - gs);
        glVertex3f(gENG.mesh.center.x + t, gy, gENG.mesh.center.z + gs);
        glVertex3f(gENG.mesh.center.x - gs, gy, gENG.mesh.center.z + t);
        glVertex3f(gENG.mesh.center.x + gs, gy, gENG.mesh.center.z + t);
    }
    glEnd();

    glEnable(GL_LIGHTING); glEnable(GL_LIGHT0); glEnable(GL_LIGHT1);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    float l0p[4] = {0.7f, 1.0f, 0.8f, 0.0f}, l0d[4] = {1.1f, 1.05f, 0.96f, 1.0f}, l0a[4] = {0.55f, 0.58f, 0.63f, 1.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, l0p); glLightfv(GL_LIGHT0, GL_DIFFUSE, l0d); glLightfv(GL_LIGHT0, GL_AMBIENT, l0a);
    float l1p[4] = {-0.7f, -0.3f, -0.6f, 0.0f}, l1d[4] = {0.45f, 0.52f, 0.64f, 1.0f};
    glLightfv(GL_LIGHT1, GL_POSITION, l1p); glLightfv(GL_LIGHT1, GL_DIFFUSE, l1d);

    glColor3f(0.84f, 0.88f, 0.94f);
    if (gENG.texId) {
        glColor3f(1, 1, 1);
        glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, gENG.texId);
        if (gENG.mesh.hasAlpha) { glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.5f); }
        else glDisable(GL_ALPHA_TEST);
    } else {
        glDisable(GL_TEXTURE_2D); glDisable(GL_ALPHA_TEST);
    }

    if (!gENG.mesh.drawPos.empty()) {
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_NORMAL_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glVertexPointer(3, GL_FLOAT, 0, gENG.mesh.drawPos.data());
        glNormalPointer(GL_FLOAT, 0, gENG.mesh.drawNrm.data());
        glTexCoordPointer(2, GL_FLOAT, 0, gENG.mesh.drawUV.data());
        glDrawArrays(GL_TRIANGLES, 0, GLsizei(gENG.mesh.tris.size() * 3));
        if (gENG.wireframe) {
            glDisable(GL_LIGHTING); glDisable(GL_TEXTURE_2D); glDisable(GL_ALPHA_TEST);
            glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
            glEnable(GL_POLYGON_OFFSET_LINE); glPolygonOffset(-1.0f, -1.0f);
            glColor3f(0.45f, 0.85f, 1.0f);
            glDrawArrays(GL_TRIANGLES, 0, GLsizei(gENG.mesh.tris.size() * 3));
            glDisable(GL_POLYGON_OFFSET_LINE); glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        }
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    }
    glDisable(GL_ALPHA_TEST); glDisable(GL_TEXTURE_2D); glDisable(GL_LIGHTING);
    glFinish();
    if (savePng && !savePng->empty()) {
        std::vector<uint8_t> px(size_t(w) * size_t(h) * 4);
        glReadBuffer(GL_BACK);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        savePngWIC(*savePng, w, h, px.data(), true);
    }
    SwapBuffers(gENG.glDC);
}

inline void engPopulateItemCombo(HWND wnd) {
    HWND cb = GetDlgItem(wnd, ENG_COMBO_ITEM);
    HWND mb = GetDlgItem(wnd, ENG_COMBO_MAT);
    if (!cb) return;
    char qbuf[128]{};
    if (HWND se = GetDlgItem(wnd, ENG_EDIT_SEARCH)) GetWindowTextA(se, qbuf, 127);
    std::string q = qbuf;
    std::transform(q.begin(), q.end(), q.begin(), [](unsigned char c){ return char(std::tolower(c)); });

    SendMessageA(cb, CB_RESETCONTENT, 0, 0);
    gENG.filteredItems.clear();
    if (gENG.source == ENG_SRC_NATIVE) {
        const char* prims[] = {"Kugel (UV-Sphere)", "Würfel (Unterteilt)", "Zylinder / Rohr", "Kegel / Spitze",
                               "Torus / Ring", "Terrain / Hügel", "Felsen / Boulder", "Pflanzen-Büschel", "Gefäß / Schüssel"};
        for (int i = 0; i < 9; i++) {
            EngineCatalogItem it{std::to_string(i), prims[i], "native", "", {}};
            gENG.filteredItems.push_back(it);
            SendMessageA(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(prims[i]));
        }
        SendMessageA(cb, CB_SETCURSEL, std::clamp(gENG.primIdx, 0, 8), 0);
    } else {
        const auto& src = (gENG.source == ENG_SRC_GARMENT)       ? gENG.garmentItems :
                          (gENG.source == ENG_SRC_GARMENT_EIRIK) ? gENG.garmentEirikItems :
                          (gENG.source == ENG_SRC_VIKING)        ? gENG.vikingItems :
                          (gENG.source == ENG_SRC_OUTFITS)       ? gENG.outfitItems : gENG.sceneItems;
        for (const auto& it : src) {
            std::string hay = it.id + " " + it.name + " " + it.category;
            std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c){ return char(std::tolower(c)); });
            if (!q.empty() && hay.find(q) == std::string::npos) continue;
            gENG.filteredItems.push_back(it);
            std::string label = it.name + "  [" + it.category + "]";
            SendMessageA(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
        if (!gENG.filteredItems.empty()) SendMessageA(cb, CB_SETCURSEL, 0, 0);
    }
    if (mb) {
        SendMessageA(mb, CB_RESETCONTENT, 0, 0);
        if (gENG.source == ENG_SRC_VIKING) {
            for (const auto& m : gENG.vikingMaterials) SendMessageA(mb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(m.c_str()));
            if (!gENG.vikingMaterials.empty()) SendMessageA(mb, CB_SETCURSEL, 0, 0);
        } else {
            SendMessageA(mb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>("(Standard / Aktuelles Material)"));
            SendMessageA(mb, CB_SETCURSEL, 0, 0);
        }
    }
}

inline void engGenerateNow(HWND wnd, bool fromSlider = false) {
    HWND cb = GetDlgItem(wnd, ENG_COMBO_ITEM);
    int sel = cb ? int(SendMessageA(cb, CB_GETCURSEL, 0, 0)) : 0;

    if (gENG.source == ENG_SRC_NATIVE) {
        gENG.primIdx = std::clamp(sel, 0, 8);
        std::string key = "native:" + std::to_string(gENG.primIdx);
        gENG.currentItemKey = key;
        auto ovIt = gENG.savedOverrides.find(key);
        bool hasOv = (ovIt != gENG.savedOverrides.end());

        // Restore ONLY this mesh's saved texture/geometry (never leak onto other meshes!)
        if (hasOv && !ovIt->second.texDir.empty()) {
            gENG.activeMatId = ovIt->second.texMatId;
            gENG.activeMatTexDir = ovIt->second.texDir;
        } else {
            gENG.activeMatId = gENG.baseMatId;
            gENG.activeMatTexDir = gENG.baseMatTexDir;
        }

        if (!fromSlider && hasOv && ovIt->second.hasCustomMesh) {
            gENG.mesh = ovIt->second.mesh;
            gENG.mesh.computeBounds(gENG.mesh.displayVerts);
            gENG.mesh.recomputeNormalsAndBuffers();
        } else {
            engBuildNativePrimitive(gENG.mesh, gENG.primIdx, gENG.pSize, gENG.pHeight, gENG.pSegs, gENG.pNoise, gENG.pSeed);
        }
        gENG.lastGeneratedObj.clear();
        engUploadTexture(gENG.activeMatTexDir);
        engSetStatus((hasOv ? "Prozedural (eigene Änderung): " : "Prozedural erzeugt: ") +
                     std::to_string(gENG.mesh.origVerts.size()) + " Verts | " +
                     std::to_string(gENG.mesh.tris.size()) + " Tris | Tex: " + gENG.mesh.loadedTexName);
        engRender();
        return;
    }

    if (sel < 0 || sel >= int(gENG.filteredItems.size())) {
        engSetStatus("Bitte zuerst ein Element aus der Liste auswählen.");
        return;
    }
    const auto& it = gENG.filteredItems[sel];
    std::string srcTag = (gENG.source == ENG_SRC_GARMENT)       ? "garment:" :
                         (gENG.source == ENG_SRC_GARMENT_EIRIK) ? "eirik:" :
                         (gENG.source == ENG_SRC_VIKING)        ? "viking:" :
                         (gENG.source == ENG_SRC_OUTFITS)       ? "outfit:" : "scene:";
    gENG.currentItemKey = srcTag + it.id;

    // Fast path for ALL pre-built .obj / .glb assets (Factory-2.0 Astrid/Eirik, Outfits-2.0, Scenes, assets_100)!
    bool usePrebuilt = !it.prebuiltPath.empty() && fs::is_regular_file(it.prebuiltPath) &&
                       (gENG.source == ENG_SRC_OUTFITS || gENG.source == ENG_SRC_SCENES ||
                        gENG.source == ENG_SRC_VIKING || gENG.source == ENG_SRC_GARMENT_EIRIK ||
                        (gENG.source == ENG_SRC_GARMENT && gENG.fitIdx == 1));
    if (!fromSlider && usePrebuilt) {
        fs::path loadObj = it.prebuiltPath;
        std::string ext = loadObj.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return char(std::tolower(c)); });
        if (ext == ".glb" || ext == ".gltf") {
            fs::path convDir = gENG.rootDir / "cache" / "engine_converted" / it.id;
            fs::create_directories(convDir);
            fs::path convObj = convDir / (it.id + ".obj");
            if (!fs::is_regular_file(convObj)) {
                engSetStatus("Konvertiere GLB -> OBJ (" + it.name + ")...");
                if (wnd) UpdateWindow(wnd);
                std::string py = "import os, bpy; bpy.ops.wm.read_factory_settings(use_empty=True); bpy.ops.import_scene.gltf(filepath=r'" +
                                 it.prebuiltPath.string() + "'); "
                                 "cd=r'" + convDir.string() + "'; "
                                 "[setattr(img,'filepath_raw',os.path.join(cd, os.path.basename(img.name)+('' if os.path.basename(img.name).lower().endswith(('.png','.jpg','.jpeg')) else '.png'))) or setattr(img,'file_format','PNG') or img.save() for img in bpy.data.images if img.packed_file and img.size[0]>0]; "
                                 "bpy.ops.object.select_all(action='DESELECT'); "
                                 "ms=[o for o in bpy.data.objects if o.type=='MESH' and not o.name.startswith('Icosphere')]; "
                                 "[o.select_set(True) for o in ms]; "
                                 "bpy.context.view_layer.objects.active=ms[0] if ms else None; "
                                 "bpy.ops.wm.obj_export(filepath=r'" + convObj.string() + "', export_selected_objects=True, export_uv=True, export_normals=True, export_materials=True)";
                std::string cmd = "H:\\Blender\\blender.exe --background --factory-startup --python-expr \"" + py + "\"";
                STARTUPINFOA si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
                PROCESS_INFORMATION pi{};
                if (CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                    WaitForSingleObject(pi.hProcess, 45000);
                    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
                }
            }
            loadObj = convObj;
        }
        if (fs::is_regular_file(loadObj) && gENG.mesh.loadOBJ(loadObj)) {
            gENG.mesh.matId = it.id;
            gENG.lastGeneratedObj = loadObj;
            fs::path td = loadObj.parent_path();
            if ((gENG.source == ENG_SRC_GARMENT || gENG.source == ENG_SRC_GARMENT_EIRIK) &&
                fs::is_regular_file(loadObj.parent_path() / "report.json")) {
                std::ifstream rf(loadObj.parent_path() / "report.json");
                std::string rtxt((std::istreambuf_iterator<char>(rf)), std::istreambuf_iterator<char>());
                size_t fp = rtxt.find("Material/factory/");
                if (fp != std::string::npos) {
                    size_t fe = rtxt.find('"', fp);
                    if (fe != std::string::npos) {
                        std::string rel = rtxt.substr(fp, fe - fp);
                        for (char& ch : rel) if (ch == '/') ch = '\\';
                        fs::path gd = fs::path(L"H:\\KR-Garment-Studio") / rel;
                        if (fs::is_directory(gd)) td = gd;
                    }
                }
            } else if (gENG.source == ENG_SRC_VIKING && !it.defaultMat.empty()) {
                fs::path vd = fs::path(L"H:\\KR-Garment-Studio-objekts\\Material") / it.defaultMat;
                if (fs::is_directory(vd)) td = vd;
            }
            auto ovIt = gENG.savedOverrides.find(gENG.currentItemKey);
            if (ovIt != gENG.savedOverrides.end() && !ovIt->second.texDir.empty()) {
                td = ovIt->second.texDir;
                gENG.activeMatId = ovIt->second.texMatId;
                if (ovIt->second.hasCustomMesh) {
                    gENG.mesh = ovIt->second.mesh;
                    gENG.mesh.computeBounds(gENG.mesh.displayVerts);
                    gENG.mesh.recomputeNormalsAndBuffers();
                }
            } else {
                gENG.activeMatId = it.defaultMat.empty() ? it.id : it.defaultMat;
            }
            gENG.activeMatTexDir = td;
            engUploadTexture(td);
            engSetStatus("OK Geladen: " + it.name + " | " + std::to_string(gENG.mesh.origVerts.size()) +
                         " Verts | " + std::to_string(gENG.mesh.tris.size()) + " Tris | Tex: " + gENG.mesh.loadedTexName);
            engRender();
            return;
        }
    }

    fs::path outDir = gENG.rootDir / "test_output" / "engine_meshes" /
                      ((gENG.source == ENG_SRC_GARMENT ? "garment_" : "viking_") + it.id);
    fs::create_directories(outDir);

    std::string args;
    if (gENG.source == ENG_SRC_GARMENT) {
        static const char* fits[] = {"tight", "regular", "relaxed", "oversized"};
        std::string fit = fits[std::clamp(gENG.fitIdx, 0, 3)];
        engSetStatus("Generiere KR-Garment-Studio '" + it.id + "' (" + fit + ")...");
        if (wnd) UpdateWindow(wnd);
        args = "engine generate-garment --item " + it.id + " --fit " + fit + " --output \"" + outDir.string() + "\"";
    } else {
        int detail = std::clamp(gENG.pSegs / 24 + 1, 1, 3);
        std::string mat = it.defaultMat.empty() ? "aged_oak" : it.defaultMat;
        if (HWND mb = GetDlgItem(wnd, ENG_COMBO_MAT)) {
            int ms = int(SendMessageA(mb, CB_GETCURSEL, 0, 0));
            if (ms >= 0 && ms < int(gENG.vikingMaterials.size())) mat = gENG.vikingMaterials[ms];
        }
        engSetStatus("Generiere KR-Garment-Studio-objekts '" + it.id + "' (Mat: " + mat + ", Detail: " + std::to_string(detail) + ")...");
        if (wnd) UpdateWindow(wnd);
        args = "engine generate-viking --item " + it.id + " --material " + mat +
               " --detail " + std::to_string(detail) + " --seed " + std::to_string(gENG.pSeed) +
               " --output \"" + outDir.string() + "\"";
    }

    auto [ec, msg] = gENG.runCliCb(args);
    if (ec != 0) {
        engSetStatus("Fehler Generator: " + msg);
        if (wnd) MessageBoxA(wnd, msg.c_str(), "KR Mesh-Engine", MB_ICONERROR);
        return;
    }

    // Find generated OBJ inside outDir
    fs::path foundObj;
    for (const auto& e : fs::recursive_directory_iterator(outDir)) {
        if (e.is_regular_file() && e.path().extension() == ".obj") {
            foundObj = e.path();
            break;
        }
    }
    if (!foundObj.empty() && gENG.mesh.loadOBJ(foundObj)) {
        gENG.mesh.matId = it.id;
        gENG.lastGeneratedObj = foundObj;
        // Resolve real textures from Garment report.json or Viking Material/<mat> folder first!
        fs::path resolvedTexDir = foundObj.parent_path();
        if (gENG.source == ENG_SRC_GARMENT && fs::is_regular_file(foundObj.parent_path() / "report.json")) {
            std::ifstream rf(foundObj.parent_path() / "report.json");
            std::string rtxt((std::istreambuf_iterator<char>(rf)), std::istreambuf_iterator<char>());
            size_t fp = rtxt.find("Material/factory/");
            if (fp != std::string::npos) {
                size_t fe = rtxt.find('"', fp);
                if (fe != std::string::npos) {
                    std::string rel = rtxt.substr(fp, fe - fp);
                    for (char& ch : rel) if (ch == '/') ch = '\\';
                    fs::path gd = fs::path(L"H:\\KR-Garment-Studio") / rel;
                    if (fs::is_directory(gd)) resolvedTexDir = gd;
                }
            }
        } else if (gENG.source == ENG_SRC_VIKING) {
            std::string vm = it.defaultMat.empty() ? "aged_oak" : it.defaultMat;
            if (HWND mb = GetDlgItem(wnd, ENG_COMBO_MAT)) {
                int ms = int(SendMessageA(mb, CB_GETCURSEL, 0, 0));
                if (ms >= 0 && ms < int(gENG.vikingMaterials.size())) vm = gENG.vikingMaterials[ms];
            }
            fs::path vd = fs::path(L"H:\\KR-Garment-Studio-objekts\\Material") / vm;
            if (fs::is_directory(vd)) resolvedTexDir = vd;
        }
        gENG.activeMatTexDir = resolvedTexDir;
        engUploadTexture(resolvedTexDir);
        engSetStatus("OK Geladen: " + foundObj.filename().string() + " | " +
                     std::to_string(gENG.mesh.origVerts.size()) + " Verts | " +
                     std::to_string(gENG.mesh.tris.size()) + " Tris | Tex: " + gENG.mesh.loadedTexName);
        engRender();
    } else {
        engSetStatus("Export fertig in " + outDir.string() + " (keine .obj gefunden: " + msg + ")");
    }
}

inline void engExportFormat(const char* fmt, bool showDialog) {
    if (gENG.mesh.displayVerts.empty()) { engSetStatus("Kein Mesh vorhanden."); return; }
    fs::path outDir = gENG.rootDir / "test_output" / "engine_exports";
    fs::create_directories(outDir);
    std::string nm = gENG.mesh.matId.empty() ? "engine_mesh" : gENG.mesh.matId;
    fs::path target = outDir / (nm + "." + fmt);
    if (showDialog) {
        char fbuf[MAX_PATH]{};
        strncpy(fbuf, target.string().c_str(), MAX_PATH - 1);
        OPENFILENAMEA ofn{}; ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = gENG.wnd;
        std::string flt = std::string(fmt) + "-Datei (*." + fmt + ")\0*." + fmt + "\0";
        ofn.lpstrFilter = flt.c_str(); ofn.lpstrFile = fbuf; ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = fmt; ofn.Flags = OFN_OVERWRITEPROMPT;
        if (!GetSaveFileNameA(&ofn)) return;
        target = fbuf;
    }
    if (std::string(fmt) == "obj") {
        if (gENG.mesh.saveOBJ(target, gENG.activeMatTexDir)) engSetStatus("OK OBJ gespeichert: " + target.string());
        else engSetStatus("Fehler OBJ-Export.");
        return;
    }
    fs::path tmpObj = gENG.rootDir / "cache" / "editor_obj" / (nm + "_engine_tmp.obj");
    if (!gENG.mesh.saveOBJ(tmpObj, gENG.activeMatTexDir)) { engSetStatus("Temp-OBJ Fehler."); return; }
    std::string matForExport = gENG.activeMatId.empty() ? nm : gENG.activeMatId;
    std::string args = "blender export-custom-mesh --material " + matForExport +
                       " --obj \"" + tmpObj.string() + "\" --format " + fmt +
                       " --output \"" + target.string() + "\"";
    if (!gENG.activeMatTexDir.empty() && fs::is_directory(gENG.activeMatTexDir))
        args += " --tex-dir \"" + gENG.activeMatTexDir.string() + "\"";
    auto [ec, msg] = gENG.runCliCb(args);
    engSetStatus(ec == 0 ? (std::string("OK ") + fmt + ": " + target.string()) : (std::string("Fehler: ") + msg));
}

inline LRESULT CALLBACK engGLProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(wnd, &ps); engRender(); EndPaint(wnd, &ps); return 0; }
    case WM_LBUTTONDOWN: gENG.dragging = true; gENG.lastX = short(LOWORD(lp)); gENG.lastY = short(HIWORD(lp)); SetCapture(wnd); return 0;
    case WM_LBUTTONUP: gENG.dragging = false; ReleaseCapture(); return 0;
    case WM_MOUSEMOVE:
        if (gENG.dragging) {
            int x = short(LOWORD(lp)), y = short(HIWORD(lp));
            gENG.yaw += float(x - gENG.lastX) * 0.01f;
            gENG.pitch = std::clamp(gENG.pitch + float(y - gENG.lastY) * 0.01f, -1.4f, 1.4f);
            gENG.lastX = x; gENG.lastY = y;
            engRender();
        }
        return 0;
    case WM_MOUSEWHEEL:
        gENG.zoom = std::clamp(gENG.zoom * (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1.12f : 0.89f), 0.25f, 6.0f);
        engRender();
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

inline void engLayoutControls(HWND wnd) {
    RECT rc{}; GetClientRect(wnd, &rc);
    int cw = std::max(980, int(rc.right)), ch = std::max(720, int(rc.bottom));
    int panelW = 410;
    int px = cw - panelW - 14;
    int glW = std::max(400, px - 24);
    int glH = std::max(380, ch - 52);
    if (gENG.glWnd) MoveWindow(gENG.glWnd, 12, 12, glW, glH, TRUE);

    int y = 12;
    auto mvL = [&](int i, int yy, int h = 24) { if (HWND hW = GetDlgItem(wnd, 7300 + i)) MoveWindow(hW, px, yy, panelW, h, TRUE); };
    auto mv = [&](int id, int x, int yy, int w, int h) { if (HWND hW = GetDlgItem(wnd, id)) MoveWindow(hW, x, yy, w, h, TRUE); };

    mvL(0, y); y += 26; mv(ENG_COMBO_SRC, px, y, panelW, 160); y += 40;
    mvL(1, y); y += 26; mv(ENG_EDIT_SEARCH, px, y, panelW, 30); y += 36;
    mvL(2, y); y += 26; mv(ENG_COMBO_ITEM, px, y, panelW, 340); y += 40;
    mvL(3, y); y += 26; mv(ENG_COMBO_MAT, px, y, panelW - 126, 260); mv(ENG_COMBO_FIT, px + panelW - 120, y, 120, 200); y += 40;
    mvL(4, y); y += 26; mv(ENG_SLD_P1, px, y, panelW, 24); y += 30;
    mvL(5, y); y += 26; mv(ENG_SLD_P2, px, y, panelW, 24); y += 30;
    mvL(6, y); y += 26; mv(ENG_SLD_P3, px, y, panelW, 24); y += 30;
    mvL(7, y); y += 26; mv(ENG_SLD_P4, px, y, panelW, 24); y += 30;
    mvL(8, y); y += 26; mv(ENG_SLD_SEED, px, y, panelW, 24); y += 36;

    int bw2 = (panelW - 6) / 2;
    mv(ENG_BTN_GENERATE, px, y, bw2, 34);
    mv(ENG_BTN_WIRE, px + bw2 + 6, y, panelW - bw2 - 6, 34);
    y += 40;
    mv(ENG_BTN_TO_EDITOR, px, y, panelW, 34);
    y += 42;
    int bw3 = (panelW - 12) / 3;
    mvL(9, y); y += 26;
    mv(ENG_BTN_SAVE_FBX, px, y, bw3, 32);
    mv(ENG_BTN_SAVE_GLB, px + bw3 + 6, y, bw3, 32);
    mv(ENG_BTN_SAVE_OBJ, px + 2 * (bw3 + 6), y, panelW - 2 * (bw3 + 6), 32);

    if (gENG.status) MoveWindow(gENG.status, 12, ch - 32, cw - 24, 26, TRUE);
}

inline LRESULT CALLBACK engWndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        engLayoutControls(wnd);
        engRender();
        InvalidateRect(wnd, nullptr, FALSE);
        return 0;
    case WM_CREATE: {
        auto fnt = editorUIFont();
        static bool glReg = false;
        if (!glReg) {
            WNDCLASSA gc{}; gc.lpfnWndProc = engGLProc; gc.lpszClassName = "KRMeshEngGL";
            gc.style = CS_OWNDC; gc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            RegisterClassA(&gc); glReg = true;
        }
        gENG.glWnd = CreateWindowA("KRMeshEngGL", "", WS_CHILD | WS_VISIBLE, 12, 12, 920, 720,
                                   wnd, reinterpret_cast<HMENU>(ENG_GL_CHILD), nullptr, nullptr);
        gENG.glDC = GetDC(gENG.glWnd);
        PIXELFORMATDESCRIPTOR pfd{}; pfd.nSize = sizeof(pfd); pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32; pfd.cDepthBits = 24;
        SetPixelFormat(gENG.glDC, ChoosePixelFormat(gENG.glDC, &pfd), &pfd);
        gENG.glRC = wglCreateContext(gENG.glDC);

        int li = 0;
        auto mkL = [&](const char* t) {
            HWND h = CreateWindowA("STATIC", t, WS_CHILD | WS_VISIBLE, 0, 0, 400, 24,
                                   wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(7300 + li++)), nullptr, nullptr);
            SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
            return h;
        };
        auto mkS = [&](int id, int mn, int mx, int val) {
            HWND h = CreateWindowA(TRACKBAR_CLASSA, "", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS, 0, 0, 400, 24,
                                   wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            SendMessageA(h, TBM_SETRANGE, TRUE, MAKELPARAM(mn, mx));
            SendMessageA(h, TBM_SETPOS, TRUE, val);
            return h;
        };
        auto mkB = [&](const char* t, int id) {
            HWND h = CreateWindowA("BUTTON", t, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 120, 32,
                                   wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
            return h;
        };

        mkL("Mesh-Quelle (Engine):");
        HWND cs = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 400, 220,
                                wnd, reinterpret_cast<HMENU>(ENG_COMBO_SRC), nullptr, nullptr);
        SendMessageA(cs, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        SendMessageA(cs, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>("Eigene Engine (9 Prozedurale Meshes)"));
        std::string gl = "KR-Garment-Studio Astrid (" + std::to_string(gENG.garmentItems.size()) + " Schnitte)";
        std::string ge = "KR-Garment-Studio Eirik (" + std::to_string(gENG.garmentEirikItems.size()) + " Schnitte)";
        std::string vl = "KR-Garment-Studio-objekts (" + std::to_string(gENG.vikingItems.size()) + " Assets)";
        std::string ol = "Fertige Outfits-2.0 (" + std::to_string(gENG.outfitItems.size()) + " Meshes)";
        std::string sl = "Fertige Szenen-Objekte (" + std::to_string(gENG.sceneItems.size()) + " Meshes)";
        SendMessageA(cs, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(gl.c_str()));
        SendMessageA(cs, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ge.c_str()));
        SendMessageA(cs, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(vl.c_str()));
        SendMessageA(cs, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ol.c_str()));
        SendMessageA(cs, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(sl.c_str()));
        SendMessageA(cs, CB_SETCURSEL, gENG.source, 0);

        mkL("Katalog-Suche:");
        HWND se = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 400, 30,
                                  wnd, reinterpret_cast<HMENU>(ENG_EDIT_SEARCH), nullptr, nullptr);
        SendMessageA(se, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);

        mkL("Modell / Grundform auswählen:");
        HWND ci = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 400, 340,
                                wnd, reinterpret_cast<HMENU>(ENG_COMBO_ITEM), nullptr, nullptr);
        SendMessageA(ci, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);

        mkL("Material / Passform:");
        HWND cm = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 280, 260,
                                wnd, reinterpret_cast<HMENU>(ENG_COMBO_MAT), nullptr, nullptr);
        SendMessageA(cm, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        HWND cf = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 120, 200,
                                wnd, reinterpret_cast<HMENU>(ENG_COMBO_FIT), nullptr, nullptr);
        SendMessageA(cf, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        for (const char* ft : {"tight", "regular", "relaxed", "oversized"})
            SendMessageA(cf, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ft));
        SendMessageA(cf, CB_SETCURSEL, 1, 0);

        mkL("Größe / Radius:"); mkS(ENG_SLD_P1, 20, 250, 100);
        mkL("Höhe / Tiefe:"); mkS(ENG_SLD_P2, 20, 250, 80);
        mkL("Segmente / Detailstufe:"); mkS(ENG_SLD_P3, 6, 72, 28);
        mkL("Struktur / Rauheit / Noise:"); mkS(ENG_SLD_P4, 0, 100, 35);
        mkL("Zufalls-Seed:"); mkS(ENG_SLD_SEED, 1, 200, 42);

        mkB("Erzeugen", ENG_BTN_GENERATE);
        mkB("Drahtgitter", ENG_BTN_WIRE);
        mkB("In Mesh-Editor übernehmen", ENG_BTN_TO_EDITOR);
        mkL("Direkt exportieren:");
        mkB("FBX + Tex", ENG_BTN_SAVE_FBX);
        mkB("GLB + Tex", ENG_BTN_SAVE_GLB);
        mkB("OBJ + Tex", ENG_BTN_SAVE_OBJ);

        gENG.status = CreateWindowA("STATIC", "Bereit", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, 12, 740, 1340, 26,
                                    wnd, reinterpret_cast<HMENU>(ENG_STATUS), nullptr, nullptr);
        SendMessageA(gENG.status, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        engPopulateItemCombo(wnd);
        engLayoutControls(wnd);
        return 0;
    }
    case WM_HSCROLL: {
        HWND sld = reinterpret_cast<HWND>(lp);
        int id = GetDlgCtrlID(sld);
        int pos = int(SendMessageA(sld, TBM_GETPOS, 0, 0));
        switch (id) {
        case ENG_SLD_P1: gENG.pSize = float(pos) / 100.0f; break;
        case ENG_SLD_P2: gENG.pHeight = float(pos) / 100.0f; break;
        case ENG_SLD_P3: gENG.pSegs = pos; break;
        case ENG_SLD_P4: gENG.pNoise = float(pos) / 100.0f; break;
        case ENG_SLD_SEED: gENG.pSeed = pos; break;
        }
        if (gENG.source == ENG_SRC_NATIVE) engGenerateNow(wnd, true);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == ENG_COMBO_SRC && code == CBN_SELCHANGE) {
            gENG.source = int(SendMessageA(reinterpret_cast<HWND>(lp), CB_GETCURSEL, 0, 0));
            engPopulateItemCombo(wnd);
            if (gENG.source == ENG_SRC_NATIVE) engGenerateNow(wnd, false);
        } else if (id == ENG_EDIT_SEARCH && code == EN_CHANGE) {
            engPopulateItemCombo(wnd);
        } else if (id == ENG_COMBO_ITEM && code == CBN_SELCHANGE) {
            if (gENG.source == ENG_SRC_NATIVE) engGenerateNow(wnd, false);
        } else if (id == ENG_COMBO_FIT && code == CBN_SELCHANGE) {
            gENG.fitIdx = int(SendMessageA(reinterpret_cast<HWND>(lp), CB_GETCURSEL, 0, 0));
        } else if (id == ENG_BTN_GENERATE) {
            engGenerateNow(wnd);
        } else if (id == ENG_BTN_WIRE) {
            gENG.wireframe = !gENG.wireframe;
            engRender();
        } else if (id == ENG_BTN_TO_EDITOR) {
            fs::path objOut = gENG.lastGeneratedObj;
            if (objOut.empty()) {
                objOut = gENG.rootDir / "cache" / "editor_obj" / "engine_mesh_obj" / "engine_mesh.obj";
                gENG.mesh.saveOBJ(objOut, gENG.activeMatTexDir);
            }
            if (gENG.openInMeshEditorCb) gENG.openInMeshEditorCb(objOut, gENG.mesh.matId, gENG.currentItemKey, gENG.activeMatTexDir);
        } else if (id == ENG_BTN_SAVE_FBX) engExportFormat("fbx", true);
        else if (id == ENG_BTN_SAVE_GLB) engExportFormat("glb", true);
        else if (id == ENG_BTN_SAVE_OBJ) engExportFormat("obj", true);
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
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        engFreeGL();
        gENG.wnd = nullptr; gENG.glWnd = nullptr; gENG.status = nullptr;
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

inline void openMeshEngine(HWND owner, const fs::path& rootDir, const std::string& activeMatId, const fs::path& activeMatDir,
                           std::function<std::pair<DWORD, std::string>(const std::string&)> runCli,
                           std::function<void(const fs::path&, const std::string&, const std::string&, const fs::path&)> openInEditor) {
    gENG.rootDir = rootDir;
    gENG.baseMatId = activeMatId;
    gENG.baseMatTexDir = activeMatDir;
    gENG.activeMatId = activeMatId;
    gENG.activeMatTexDir = activeMatDir;
    gENG.runCliCb = std::move(runCli);
    gENG.openInMeshEditorCb = std::move(openInEditor);
    engLoadExternalCatalogs();

    if (gENG.wnd && IsWindow(gENG.wnd)) {
        ShowWindow(gENG.wnd, SW_SHOW);
        SetForegroundWindow(gENG.wnd);
    } else {
        static bool reg = false;
        if (!reg) {
            WNDCLASSA wc{}; wc.lpfnWndProc = engWndProc; wc.lpszClassName = "KRMeshEngineWnd";
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            RegisterClassA(&wc); reg = true;
        }
        std::string title = "KR Mesh-Engine V_2  |  " +
                            std::to_string(9 + gENG.garmentItems.size() + gENG.garmentEirikItems.size() + gENG.vikingItems.size() + gENG.outfitItems.size() + gENG.sceneItems.size()) +
                            " Meshes (Native 9 + Astrid " + std::to_string(gENG.garmentItems.size()) +
                            " + Eirik " + std::to_string(gENG.garmentEirikItems.size()) +
                            " + Objekte " + std::to_string(gENG.vikingItems.size()) +
                            " + Outfits " + std::to_string(gENG.outfitItems.size()) +
                            " + Szenen " + std::to_string(gENG.sceneItems.size()) + ")";
        gENG.wnd = CreateWindowA("KRMeshEngineWnd", title.c_str(),
                                 WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 CW_USEDEFAULT, CW_USEDEFAULT, 1420, 840,
                                 owner, nullptr, nullptr, nullptr);
    }
    engGenerateNow(gENG.wnd);
}

} // namespace KREditors

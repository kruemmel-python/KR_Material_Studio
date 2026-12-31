#pragma once
// KR Material Studio v2.0.0 - Native Interactive 3D Mesh Editor (C++20 / OpenGL)
// Supports OBJ mesh loading with PBR cutout texture, sculpt brushes (Grab/Inflate/Smooth),
// real-time global deformers (Twist/Bend/Taper/Noise/Scale X-Y-Z), Undo/Reset,
// and real embedded-texture exports to FBX, GLB, and OBJ via Blender 5.3.1 headless.

#include <functional>

namespace KREditors {

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
};

inline Vec3 vCross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float vLen(const Vec3& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
inline Vec3 vNorm(const Vec3& a) {
    float l = vLen(a);
    return (l > 1e-7f) ? Vec3{a.x / l, a.y / l, a.z / l} : Vec3{0.0f, 1.0f, 0.0f};
}

struct Vec2 { float u = 0.0f, v = 0.0f; };

struct TriRef {
    int v[3] = {0, 0, 0};
    int vt[3] = {-1, -1, -1};
};

struct EditableMesh {
    std::string matId;
    fs::path sourceObjDir;
    fs::path texDirOverride;
    std::string mtlName = "material";

    std::vector<Vec3> origVerts;
    std::vector<Vec3> sculptVerts;
    std::vector<Vec3> displayVerts;
    std::vector<Vec3> vertNormals;
    std::vector<Vec2> uvs;
    std::vector<TriRef> tris;
    std::vector<std::vector<int>> adj; // vertex adjacency for smooth brush

    // Interleaved draw buffers (unindexed triangles)
    std::vector<float> drawPos;
    std::vector<float> drawNrm;
    std::vector<float> drawUV;

    Vec3 bboxMin{0, 0, 0}, bboxMax{0, 0, 0}, center{0, 0, 0};
    float radius = 1.0f;

    // Undo stack (snapshots of sculptVerts)
    std::vector<std::vector<Vec3>> undoStack;

    // Global deform parameters
    float twistDeg = 0.0f;
    float bendDeg = 0.0f;
    float taper = 0.0f;
    float noiseAmp = 0.0f;
    float scaleX = 1.0f, scaleY = 1.0f, scaleZ = 1.0f;

    bool hasAlpha = false;
    std::string loadedTexName;

    void pushUndo() {
        if (sculptVerts.empty()) return;
        if (undoStack.size() >= 20) undoStack.erase(undoStack.begin());
        undoStack.push_back(sculptVerts);
    }

    bool popUndo() {
        if (undoStack.empty()) return false;
        sculptVerts = std::move(undoStack.back());
        undoStack.pop_back();
        applyGlobalDeformers();
        return true;
    }

    void resetAll() {
        pushUndo();
        sculptVerts = origVerts;
        twistDeg = bendDeg = taper = noiseAmp = 0.0f;
        scaleX = scaleY = scaleZ = 1.0f;
        applyGlobalDeformers();
    }

    void bakeDeformers() {
        pushUndo();
        sculptVerts = displayVerts;
        twistDeg = bendDeg = taper = noiseAmp = 0.0f;
        scaleX = scaleY = scaleZ = 1.0f;
        applyGlobalDeformers();
    }

    void computeBounds(const std::vector<Vec3>& verts) {
        if (verts.empty()) return;
        bboxMin = bboxMax = verts[0];
        for (const auto& p : verts) {
            bboxMin.x = std::min(bboxMin.x, p.x); bboxMax.x = std::max(bboxMax.x, p.x);
            bboxMin.y = std::min(bboxMin.y, p.y); bboxMax.y = std::max(bboxMax.y, p.y);
            bboxMin.z = std::min(bboxMin.z, p.z); bboxMax.z = std::max(bboxMax.z, p.z);
        }
        center = (bboxMin + bboxMax) * 0.5f;
        radius = std::max(0.05f, vLen(bboxMax - bboxMin) * 0.5f);
    }

    void buildAdjacency() {
        adj.assign(origVerts.size(), {});
        auto addEdge = [&](int a, int b) {
            if (a == b || a < 0 || b < 0) return;
            auto& la = adj[a];
            if (la.size() < 24 && std::find(la.begin(), la.end(), b) == la.end()) la.push_back(b);
            auto& lb = adj[b];
            if (lb.size() < 24 && std::find(lb.begin(), lb.end(), a) == lb.end()) lb.push_back(a);
        };
        for (const auto& t : tris) {
            addEdge(t.v[0], t.v[1]);
            addEdge(t.v[1], t.v[2]);
            addEdge(t.v[2], t.v[0]);
        }
    }

    void recomputeNormalsAndBuffers() {
        vertNormals.assign(displayVerts.size(), {0, 0, 0});
        for (const auto& t : tris) {
            const Vec3& p0 = displayVerts[t.v[0]];
            const Vec3& p1 = displayVerts[t.v[1]];
            const Vec3& p2 = displayVerts[t.v[2]];
            Vec3 fn = vCross(p1 - p0, p2 - p0);
            vertNormals[t.v[0]] = vertNormals[t.v[0]] + fn;
            vertNormals[t.v[1]] = vertNormals[t.v[1]] + fn;
            vertNormals[t.v[2]] = vertNormals[t.v[2]] + fn;
        }
        for (auto& n : vertNormals) n = vNorm(n);

        size_t nt = tris.size();
        drawPos.resize(nt * 9);
        drawNrm.resize(nt * 9);
        drawUV.resize(nt * 6);
        for (size_t i = 0; i < nt; i++) {
            const auto& t = tris[i];
            for (int k = 0; k < 3; k++) {
                const Vec3& p = displayVerts[t.v[k]];
                const Vec3& n = vertNormals[t.v[k]];
                drawPos[i * 9 + k * 3 + 0] = p.x;
                drawPos[i * 9 + k * 3 + 1] = p.y;
                drawPos[i * 9 + k * 3 + 2] = p.z;
                drawNrm[i * 9 + k * 3 + 0] = n.x;
                drawNrm[i * 9 + k * 3 + 1] = n.y;
                drawNrm[i * 9 + k * 3 + 2] = n.z;
                if (t.vt[k] >= 0 && t.vt[k] < int(uvs.size())) {
                    drawUV[i * 6 + k * 2 + 0] = uvs[t.vt[k]].u;
                    drawUV[i * 6 + k * 2 + 1] = 1.0f - uvs[t.vt[k]].v; // match top-down WIC decode
                } else {
                    drawUV[i * 6 + k * 2 + 0] = 0.0f;
                    drawUV[i * 6 + k * 2 + 1] = 0.0f;
                }
            }
        }
    }

    void applyGlobalDeformers() {
        displayVerts.resize(sculptVerts.size());
        if (sculptVerts.empty()) return;
        Vec3 mn = sculptVerts[0], mx = sculptVerts[0];
        for (const auto& p : sculptVerts) {
            mn.x = std::min(mn.x, p.x); mx.x = std::max(mx.x, p.x);
            mn.y = std::min(mn.y, p.y); mx.y = std::max(mx.y, p.y);
            mn.z = std::min(mn.z, p.z); mx.z = std::max(mx.z, p.z);
        }
        Vec3 c = (mn + mx) * 0.5f;
        float h = std::max(1e-4f, mx.y - mn.y);
        float twistRad = twistDeg * 3.14159265f / 180.0f;
        float bendRad = bendDeg * 3.14159265f / 180.0f;
        float ext = std::max(1e-4f, vLen(mx - mn));

        for (size_t i = 0; i < sculptVerts.size(); i++) {
            Vec3 p = sculptVerts[i] - c;
            float t = std::clamp((sculptVerts[i].y - mn.y) / h, 0.0f, 1.0f); // 0 bottom .. 1 top

            // Non-uniform scale
            p.x *= scaleX;
            p.y *= scaleY;
            p.z *= scaleZ;

            // Taper along Y
            if (std::abs(taper) > 1e-4f) {
                float tf = std::max(0.15f, 1.0f + taper * (t - 0.5f) * 1.6f);
                p.x *= tf;
                p.z *= tf;
            }

            // Twist around Y axis
            if (std::abs(twistRad) > 1e-4f) {
                float ang = twistRad * t;
                float cs = std::cos(ang), sn = std::sin(ang);
                float nx = p.x * cs - p.z * sn;
                float nz = p.x * sn + p.z * cs;
                p.x = nx; p.z = nz;
            }

            // Bend around Z axis
            if (std::abs(bendRad) > 1e-4f) {
                float ang = bendRad * t;
                float cs = std::cos(ang), sn = std::sin(ang);
                float ny = p.y * cs - p.x * sn;
                float nx = p.y * sn + p.x * cs;
                p.x = nx + std::sin(ang * 0.5f) * h * 0.25f * t;
                p.y = ny;
            }

            // Smooth organic wave/noise displacement
            if (noiseAmp > 1e-4f) {
                float f = 6.0f / ext;
                float w1 = std::sin(p.x * f + p.y * f * 1.3f) * std::cos(p.z * f * 1.1f);
                float w2 = std::sin(p.y * f * 2.1f - p.z * f * 0.9f);
                float amp = noiseAmp * ext * 0.08f;
                p.x += w1 * amp;
                p.y += w2 * amp * 0.5f;
                p.z += (w1 - w2) * amp * 0.5f;
            }

            displayVerts[i] = p + c;
        }
        recomputeNormalsAndBuffers();
    }

    bool loadOBJ(const fs::path& objPath) {
        std::ifstream f(objPath);
        if (!f) return false;
        origVerts.clear(); uvs.clear(); tris.clear(); undoStack.clear();
        std::string line;
        while (std::getline(f, line)) {
            if (line.empty() || line[0] == '#') continue;
            std::istringstream iss(line);
            std::string tok; iss >> tok;
            if (tok == "v") {
                Vec3 p; iss >> p.x >> p.y >> p.z;
                origVerts.push_back(p);
            } else if (tok == "vt") {
                Vec2 t; iss >> t.u >> t.v;
                uvs.push_back(t);
            } else if (tok == "usemtl") {
                iss >> mtlName;
            } else if (tok == "f") {
                std::vector<std::pair<int, int>> face;
                std::string fv;
                while (iss >> fv) {
                    int vi = 0, ti = 0;
                    size_t s1 = fv.find('/');
                    if (s1 == std::string::npos) {
                        vi = std::stoi(fv);
                    } else {
                        vi = std::stoi(fv.substr(0, s1));
                        size_t s2 = fv.find('/', s1 + 1);
                        std::string ts = (s2 == std::string::npos) ? fv.substr(s1 + 1) : fv.substr(s1 + 1, s2 - s1 - 1);
                        if (!ts.empty()) ti = std::stoi(ts);
                    }
                    if (vi < 0) vi = int(origVerts.size()) + 1 + vi;
                    if (ti < 0) ti = int(uvs.size()) + 1 + ti;
                    if (vi >= 1 && vi <= int(origVerts.size()))
                        face.push_back({vi - 1, (ti >= 1 && ti <= int(uvs.size())) ? (ti - 1) : -1});
                }
                for (size_t i = 2; i < face.size(); i++) {
                    TriRef tr;
                    tr.v[0] = face[0].first;   tr.vt[0] = face[0].second;
                    tr.v[1] = face[i-1].first; tr.vt[1] = face[i-1].second;
                    tr.v[2] = face[i].first;   tr.vt[2] = face[i].second;
                    tris.push_back(tr);
                }
            }
        }
        if (origVerts.empty() || tris.empty()) return false;
        sourceObjDir = objPath.parent_path();
        sculptVerts = origVerts;
        twistDeg = bendDeg = taper = noiseAmp = 0.0f;
        scaleX = scaleY = scaleZ = 1.0f;
        computeBounds(origVerts);
        buildAdjacency();
        applyGlobalDeformers();
        return true;
    }

    bool saveOBJ(const fs::path& outObj, const fs::path& texCopyDir = {}) const {
        if (displayVerts.empty() || tris.empty()) return false;
        fs::create_directories(outObj.parent_path());
        std::string stem = outObj.stem().string();
        fs::path mtlPath = outObj.parent_path() / (stem + ".mtl");

        std::ofstream o(outObj);
        if (!o) return false;
        o << "# Exported by KR Material Studio v2.0.0 Mesh Editor\n";
        o << "mtllib " << mtlPath.filename().string() << "\n";
        o << "o " << matId << "\n";
        o.precision(6);
        o << std::fixed;
        for (const auto& p : displayVerts) o << "v " << p.x << " " << p.y << " " << p.z << "\n";
        for (const auto& t : uvs) o << "vt " << t.u << " " << t.v << "\n";
        for (const auto& n : vertNormals) o << "vn " << n.x << " " << n.y << " " << n.z << "\n";
        o << "usemtl " << matId << "\n";
        for (const auto& tr : tris) {
            o << "f";
            for (int k = 0; k < 3; k++) {
                int vi = tr.v[k] + 1;
                if (tr.vt[k] >= 0) o << " " << vi << "/" << (tr.vt[k] + 1) << "/" << vi;
                else o << " " << vi << "//" << vi;
            }
            o << "\n";
        }
        o.close();

        // Copy textures & write clean relative MTL
        fs::path srcTex = (!texCopyDir.empty() && fs::is_directory(texCopyDir)) ? texCopyDir : sourceObjDir;
        auto pickCopy = [&](std::initializer_list<std::string> cands) -> std::string {
            for (const auto& c : cands) {
                fs::path sf = srcTex / c;
                if (fs::is_regular_file(sf)) {
                    fs::path df = outObj.parent_path() / sf.filename();
                    std::error_code ec;
                    if (fs::weakly_canonical(sf, ec) != fs::weakly_canonical(df, ec))
                        fs::copy_file(sf, df, fs::copy_options::overwrite_existing, ec);
                    return sf.filename().string();
                }
            }
            // fallback to original cached obj dir
            if (srcTex != sourceObjDir) {
                for (const auto& c : cands) {
                    fs::path sf = sourceObjDir / c;
                    if (fs::is_regular_file(sf)) {
                        fs::path df = outObj.parent_path() / sf.filename();
                        std::error_code ec;
                        if (fs::weakly_canonical(sf, ec) != fs::weakly_canonical(df, ec))
                            fs::copy_file(sf, df, fs::copy_options::overwrite_existing, ec);
                        return sf.filename().string();
                    }
                }
            }
            return "";
        };

        std::string kd = pickCopy({matId + "_BaseColor_RGBA.png", "BaseColor_RGBA.png", matId + "_BaseColor.png", "BaseColor.png", matId + "_4K_BaseColor.jpg", matId + "_4K_Basecolor.jpg", matId + "_2K_BaseColor.jpg"});
        std::string nm = pickCopy({matId + "_Normal.png", "Normal.png", matId + "_4K_Normal.jpg", matId + "_2K_Normal.jpg"});
        std::string rg = pickCopy({matId + "_Roughness.png", "Roughness.png", matId + "_4K_Roughness.jpg", matId + "_2K_Roughness.jpg"});
        std::string op = pickCopy({matId + "_Opacity_Mask.png", "Opacity_Mask.png"});

        std::ofstream mf(mtlPath);
        if (mf) {
            mf << "# KR Material Studio v2.0.0 MTL\nnewmtl " << matId << "\n";
            mf << "Ka 1.0 1.0 1.0\nKd 1.0 1.0 1.0\nKs 0.5 0.5 0.5\nNi 1.5\nd 1.0\nillum 2\n";
            if (!kd.empty()) mf << "map_Kd " << kd << "\n";
            if (!rg.empty()) mf << "map_Pr " << rg << "\nmap_Ns " << rg << "\n";
            if (!nm.empty()) mf << "map_Bump " << nm << "\n";
            if (!op.empty()) mf << "map_d " << op << "\n";
        }
        return true;
    }
};

// ---- Win32 / OpenGL Mesh Editor State ----
enum MeshToolID {
    ME_TOOL_ORBIT = 0,
    ME_TOOL_GRAB,
    ME_TOOL_INFLATE,
    ME_TOOL_SMOOTH
};

enum MeshCtrlID {
    ME_GL_CHILD = 5101,
    ME_COMBO_TOOL,
    ME_SLD_RADIUS, ME_SLD_STRENGTH,
    ME_SLD_TWIST, ME_SLD_BEND, ME_SLD_TAPER, ME_SLD_NOISE,
    ME_SLD_SX, ME_SLD_SY, ME_SLD_SZ,
    ME_BTN_WIRE, ME_BTN_BAKE, ME_BTN_UNDO, ME_BTN_RESET,
    ME_BTN_TEX_EDIT, ME_BTN_SAVE_FBX, ME_BTN_SAVE_GLB, ME_BTN_SAVE_OBJ,
    ME_COMBO_DBMAT, ME_BTN_APPLY_DBMAT,
    ME_STATUS
};

struct MeshDbMatOption {
    std::string id;
    std::string label;
    fs::path dir;
};

struct MeshEditorState {
    HWND wnd = nullptr, glWnd = nullptr, status = nullptr;
    HDC glDC = nullptr;
    HGLRC glRC = nullptr;
    GLuint texId = 0;
    bool wireframe = false;
    int tool = ME_TOOL_ORBIT;
    float brushRadiusPx = 64.0f;
    float brushStrength = 0.5f;
    float yaw = 0.45f, pitch = 0.25f, zoom = 1.0f;
    float panX = 0.0f, panY = 0.0f;
    int hoverX = -1, hoverY = -1;
    bool dragging = false;
    int dragBtn = 0;
    int lastX = 0, lastY = 0;
    std::vector<std::pair<int, float>> activeBrushVerts; // (idx, weight)
    double mvMat[16]{}, prMat[16]{};
    int vp[4]{0, 0, 1, 1};
    EditableMesh mesh;
    std::string texMatId; // optional database material ID when reassigned!
    std::string engineKey; // unique Mesh-Engine item key (e.g. "native:6") so changes apply ONLY to that mesh!
    std::vector<MeshDbMatOption> dbMats;
    std::string statusText = "Bereit";
    std::function<void(const std::string&, const fs::path&)> openTexEditorCb;
    std::function<void(const std::string&, const std::string&, const EditableMesh&, const fs::path&)> onApplyBackCb;
    std::function<std::pair<DWORD, std::string>(const std::string&)> runCliCb;
    fs::path rootDir;
};

static MeshEditorState gME;

inline void meSetStatus(const std::string& s) {
    gME.statusText = s;
    if (gME.status) SetWindowTextA(gME.status, s.c_str());
}

inline void meFreeGL() {
    if (gME.glRC && gME.glDC) {
        wglMakeCurrent(gME.glDC, gME.glRC);
        if (gME.texId) { glDeleteTextures(1, &gME.texId); gME.texId = 0; }
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(gME.glRC);
        gME.glRC = nullptr;
    }
    if (gME.glDC && gME.glWnd) { ReleaseDC(gME.glWnd, gME.glDC); gME.glDC = nullptr; }
}

inline void meUploadTexture(const fs::path& dirHint = {}) {
    if (!gME.glDC || !gME.glRC) return;
    wglMakeCurrent(gME.glDC, gME.glRC);
    if (gME.texId) { glDeleteTextures(1, &gME.texId); gME.texId = 0; }

    fs::path searchDir = (!dirHint.empty() && fs::is_directory(dirHint)) ? dirHint :
                         (!gME.mesh.texDirOverride.empty() && fs::is_directory(gME.mesh.texDirOverride)) ? gME.mesh.texDirOverride :
                         gME.mesh.sourceObjDir;

    std::string id = gME.texMatId.empty() ? gME.mesh.matId : gME.texMatId;
    std::vector<std::string> cands = {
        id + "_BaseColor_RGBA.png", "BaseColor_RGBA.png",
        id + "_BaseColor.png", "BaseColor.png",
        id + "_4K_BaseColor.jpg", id + "_4K_Basecolor.jpg",
        id + "_2K_BaseColor.jpg", id + "_2K_Basecolor.jpg"
    };
    fs::path found;
    for (const auto& c : cands) {
        if (fs::is_regular_file(searchDir / c)) { found = searchDir / c; break; }
    }
    if (found.empty() && fs::is_directory(searchDir)) {
        for (const auto& e : fs::directory_iterator(searchDir)) {
            if (!e.is_regular_file()) continue;
            std::string lo = e.path().filename().string();
            std::transform(lo.begin(), lo.end(), lo.begin(), [](unsigned char c){ return char(std::tolower(c)); });
            if ((lo.find("basecolor") != std::string::npos || lo.find("albedo") != std::string::npos || lo.find("diffuse") != std::string::npos) &&
                (lo.ends_with(".png") || lo.ends_with(".jpg") || lo.ends_with(".jpeg"))) { found = e.path(); break; }
        }
    }
    if (found.empty() && searchDir != gME.mesh.sourceObjDir) {
        for (const auto& c : cands) {
            if (fs::is_regular_file(gME.mesh.sourceObjDir / c)) { found = gME.mesh.sourceObjDir / c; break; }
        }
    }
    // Also check Garment report.json or fallback auto_textures if no texture sits directly beside the OBJ!
    if (found.empty() && fs::is_regular_file(gME.mesh.sourceObjDir / "report.json")) {
        std::ifstream rf(gME.mesh.sourceObjDir / "report.json");
        std::string rtxt((std::istreambuf_iterator<char>(rf)), std::istreambuf_iterator<char>());
        size_t mp = rtxt.find("\"materials\"");
        if (mp != std::string::npos) {
            size_t fp = rtxt.find("Material/factory/", mp);
            if (fp != std::string::npos) {
                size_t fe = rtxt.find('"', fp);
                if (fe != std::string::npos) {
                    std::string rel = rtxt.substr(fp, fe - fp);
                    for (char& ch : rel) if (ch == '/') ch = '\\';
                    fs::path gd = fs::path(L"H:\\KR-Garment-Studio") / rel;
                    if (fs::is_directory(gd)) {
                        for (const auto& c : cands)
                            if (fs::is_regular_file(gd / c)) { found = gd / c; gME.mesh.texDirOverride = gd; break; }
                        if (found.empty() && fs::is_regular_file(gd / "BaseColor.png")) {
                            found = gd / "BaseColor.png";
                            gME.mesh.texDirOverride = gd;
                        }
                    }
                }
            }
        }
    }
    if (found.empty() && fs::is_directory(searchDir)) {
        for (const auto& e : fs::directory_iterator(searchDir)) {
            if (!e.is_regular_file()) continue;
            std::string lo = e.path().filename().string();
            std::transform(lo.begin(), lo.end(), lo.begin(), [](unsigned char c){ return char(std::tolower(c)); });
            if ((lo.find("basecolor") != std::string::npos || lo.find("albedo") != std::string::npos || lo.find("diffuse") != std::string::npos) &&
                (lo.ends_with(".png") || lo.ends_with(".jpg") || lo.ends_with(".jpeg"))) { found = e.path(); break; }
        }
    }

    // Automatic procedural fallback ONLY if no real texture exists anywhere!
    bool autoGenerated = false;
    if (found.empty() && !gME.rootDir.empty()) {
        std::string fid = id.empty() ? "mesh_auto" : id;
        fs::path autoDir = gME.rootDir / "cache" / "auto_textures" / fid;
        if (!fs::is_regular_file(autoDir / (fid + "_BaseColor.png"))) {
            // Generate lightweight seamless 256x256 fallback texture right here
            std::error_code ec;
            fs::create_directories(autoDir, ec);
            const int W = 256, H = 256;
            std::vector<uint8_t> px(size_t(W) * size_t(H) * 4, 255);
            uint32_t sd = 42u;
            for (unsigned char ch : fid) sd = sd * 131u + ch;
            for (int y = 0; y < H; y++) {
                for (int x = 0; x < W; x++) {
                    float u = float(x) / W, v = float(y) / H;
                    float wave = 0.5f + 0.25f * std::sin(u * 6.283185f * 6.0f + float(sd % 7)) * std::cos(v * 6.283185f * 6.0f)
                               + 0.15f * std::sin((u + v) * 6.283185f * 12.0f);
                    wave = std::clamp(wave, 0.0f, 1.0f);
                    size_t i = (size_t(y) * W + x) * 4;
                    px[i+0] = uint8_t((0.36f + 0.26f * wave) * 255.0f);
                    px[i+1] = uint8_t((0.34f + 0.25f * wave) * 255.0f);
                    px[i+2] = uint8_t((0.31f + 0.23f * wave) * 255.0f);
                    px[i+3] = 255;
                }
            }
            savePngWIC(autoDir / (fid + "_BaseColor.png"), W, H, px.data(), false);
        }
        if (fs::is_regular_file(autoDir / (fid + "_BaseColor.png"))) {
            found = autoDir / (fid + "_BaseColor.png");
            gME.mesh.texDirOverride = autoDir;
            autoGenerated = true;
        }
    }

    RGBAImage img;
    gME.mesh.hasAlpha = false;
    if (!found.empty() && decodeImageWIC(found, 2048, img)) {
        gME.mesh.loadedTexName = found.filename().string() + (autoGenerated ? " (auto-generiert)" : "");
        for (size_t i = 3; i < img.pixels.size(); i += 4) {
            if (img.pixels[i] < 245) { gME.mesh.hasAlpha = true; break; }
        }
        glGenTextures(1, &gME.texId);
        glBindTexture(GL_TEXTURE_2D, gME.texId);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());
    } else {
        gME.mesh.loadedTexName = "(keine Textur)";
    }
}

inline void mePerspective(double fovDeg, double aspect, double zNear, double zFar, double m[16]) {
    double f = 1.0 / std::tan(fovDeg * 3.141592653589793 / 360.0);
    std::fill(m, m + 16, 0.0);
    m[0] = f / std::max(0.01, aspect);
    m[5] = f;
    m[10] = (zFar + zNear) / (zNear - zFar);
    m[11] = -1.0;
    m[14] = (2.0 * zFar * zNear) / (zNear - zFar);
}

inline bool meProject(const Vec3& p, float& sx, float& sy, float& sz) {
    const double* M = gME.mvMat;
    const double* P = gME.prMat;
    double vx = M[0]*p.x + M[4]*p.y + M[8]*p.z + M[12];
    double vy = M[1]*p.x + M[5]*p.y + M[9]*p.z + M[13];
    double vz = M[2]*p.x + M[6]*p.y + M[10]*p.z + M[14];
    double vw = M[3]*p.x + M[7]*p.y + M[11]*p.z + M[15];
    double cx = P[0]*vx + P[4]*vy + P[8]*vz + P[12]*vw;
    double cy = P[1]*vx + P[5]*vy + P[9]*vz + P[13]*vw;
    double cz = P[2]*vx + P[6]*vy + P[10]*vz + P[14]*vw;
    double cw = P[3]*vx + P[7]*vy + P[11]*vz + P[15]*vw;
    if (cw <= 1e-5) return false;
    double nx = cx / cw, ny = cy / cw, nz = cz / cw;
    sx = float(gME.vp[0] + (nx * 0.5 + 0.5) * gME.vp[2]);
    sy = float(gME.vp[1] + (1.0 - (ny * 0.5 + 0.5)) * gME.vp[3]);
    sz = float(nz);
    return true;
}

inline void meRender(const fs::path* savePng = nullptr) {
    if (!gME.glWnd || !gME.glDC || !gME.glRC) return;
    RECT rc{}; GetClientRect(gME.glWnd, &rc);
    int w = std::max(1, int(rc.right)), h = std::max(1, int(rc.bottom));
    wglMakeCurrent(gME.glDC, gME.glRC);
    glViewport(0, 0, w, h);
    glClearColor(0.19f, 0.22f, 0.26f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    double dist = double(gME.mesh.radius) * 2.8 / std::max(0.2f, gME.zoom);
    glMatrixMode(GL_PROJECTION);
    double pr[16];
    mePerspective(42.0, double(w) / double(h), std::max(0.01, dist * 0.02), dist * 20.0 + 10.0, pr);
    glLoadMatrixd(pr);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(gME.panX * gME.mesh.radius, gME.panY * gME.mesh.radius, float(-dist));
    glRotatef(gME.pitch * 57.29578f, 1.0f, 0.0f, 0.0f);
    glRotatef(gME.yaw * 57.29578f, 0.0f, 1.0f, 0.0f);
    glTranslatef(-gME.mesh.center.x, -gME.mesh.center.y, -gME.mesh.center.z);

    glGetDoublev(GL_MODELVIEW_MATRIX, gME.mvMat);
    glGetDoublev(GL_PROJECTION_MATRIX, gME.prMat);
    glGetIntegerv(GL_VIEWPORT, gME.vp);

    // Subtle ground grid
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glBegin(GL_LINES);
    glColor3f(0.20f, 0.24f, 0.30f);
    float gy = gME.mesh.bboxMin.y;
    float gs = gME.mesh.radius * 1.4f;
    for (int i = -5; i <= 5; i++) {
        float t = gs * float(i) / 5.0f;
        glVertex3f(gME.mesh.center.x + t, gy, gME.mesh.center.z - gs);
        glVertex3f(gME.mesh.center.x + t, gy, gME.mesh.center.z + gs);
        glVertex3f(gME.mesh.center.x - gs, gy, gME.mesh.center.z + t);
        glVertex3f(gME.mesh.center.x + gs, gy, gME.mesh.center.z + t);
    }
    glEnd();

    // Bright soft studio two-sided lighting so dark foliage pops clearly
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    float l0p[4] = {0.6f, 0.9f, 0.8f, 0.0f};
    float l0d[4] = {1.15f, 1.12f, 1.05f, 1.0f};
    float l0a[4] = {0.65f, 0.67f, 0.70f, 1.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, l0p);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, l0d);
    glLightfv(GL_LIGHT0, GL_AMBIENT, l0a);
    float l1p[4] = {-0.7f, -0.3f, -0.6f, 0.0f};
    float l1d[4] = {0.55f, 0.62f, 0.72f, 1.0f};
    glLightfv(GL_LIGHT1, GL_POSITION, l1p);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, l1d);

    glColor3f(1, 1, 1);
    if (gME.texId) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, gME.texId);
        if (gME.mesh.hasAlpha) {
            glEnable(GL_ALPHA_TEST);
            glAlphaFunc(GL_GREATER, 0.5f);
        } else {
            glDisable(GL_ALPHA_TEST);
        }
    } else {
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_ALPHA_TEST);
    }

    if (!gME.mesh.drawPos.empty()) {
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_NORMAL_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glVertexPointer(3, GL_FLOAT, 0, gME.mesh.drawPos.data());
        glNormalPointer(GL_FLOAT, 0, gME.mesh.drawNrm.data());
        glTexCoordPointer(2, GL_FLOAT, 0, gME.mesh.drawUV.data());
        glDrawArrays(GL_TRIANGLES, 0, GLsizei(gME.mesh.tris.size() * 3));

        if (gME.wireframe) {
            glDisable(GL_LIGHTING);
            glDisable(GL_TEXTURE_2D);
            glDisable(GL_ALPHA_TEST);
            glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
            glEnable(GL_POLYGON_OFFSET_LINE);
            glPolygonOffset(-1.0f, -1.0f);
            glColor3f(0.45f, 0.85f, 1.0f);
            glDrawArrays(GL_TRIANGLES, 0, GLsizei(gME.mesh.tris.size() * 3));
            glDisable(GL_POLYGON_OFFSET_LINE);
            glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        }

        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    }
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);

    // 2D brush cursor circle in sculpt mode
    if (gME.tool != ME_TOOL_ORBIT && gME.hoverX >= 0 && gME.hoverY >= 0) {
        glDisable(GL_DEPTH_TEST);
        glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, w, h, 0, -1, 1);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glColor3f(0.95f, 0.78f, 0.25f);
        glBegin(GL_LINE_LOOP);
        for (int i = 0; i < 40; i++) {
            float a = float(i) * 6.2831853f / 40.0f;
            glVertex2f(gME.hoverX + std::cos(a) * gME.brushRadiusPx, gME.hoverY + std::sin(a) * gME.brushRadiusPx);
        }
        glEnd();
    }

    glFinish();
    if (savePng && !savePng->empty()) {
        std::vector<uint8_t> px(size_t(w) * size_t(h) * 4);
        glReadBuffer(GL_BACK);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        savePngWIC(*savePng, w, h, px.data(), true);
    }
    SwapBuffers(gME.glDC);
}

inline void meApplyBrushAt(int mx, int my, int dx, int dy, bool shiftDown) {
    if (gME.mesh.sculptVerts.empty()) return;
    float rad2 = gME.brushRadiusPx * gME.brushRadiusPx;
    double dist = double(gME.mesh.radius) * 2.8 / std::max(0.2f, gME.zoom);
    float worldPerPx = float(dist * 2.0 * std::tan(21.0 * 3.14159265 / 180.0) / std::max(1, gME.vp[3]));

    // Camera right & up vectors in world space (rows 0 and 1 of view rotation)
    Vec3 camR{float(gME.mvMat[0]), float(gME.mvMat[4]), float(gME.mvMat[8])};
    Vec3 camU{float(gME.mvMat[1]), float(gME.mvMat[5]), float(gME.mvMat[9])};

    if (gME.tool == ME_TOOL_GRAB) {
        Vec3 delta = camR * (float(dx) * worldPerPx * gME.brushStrength * 1.6f)
                   + camU * (float(-dy) * worldPerPx * gME.brushStrength * 1.6f);
        for (const auto& [idx, wt] : gME.activeBrushVerts) {
            gME.mesh.sculptVerts[idx] = gME.mesh.sculptVerts[idx] + delta * wt;
        }
        gME.mesh.applyGlobalDeformers();
        return;
    }

    float pushAmt = (gME.tool == ME_TOOL_INFLATE) ? (gME.mesh.radius * 0.025f * gME.brushStrength * (shiftDown ? -1.0f : 1.0f)) : 0.0f;
    std::vector<Vec3> smoothCopy;
    if (gME.tool == ME_TOOL_SMOOTH) smoothCopy = gME.mesh.sculptVerts;

    bool changed = false;
    for (size_t i = 0; i < gME.mesh.sculptVerts.size(); i++) {
        float sx = 0, sy = 0, sz = 0;
        if (!meProject(gME.mesh.displayVerts[i], sx, sy, sz)) continue;
        float ex = sx - float(mx), ey = sy - float(my);
        float d2 = ex * ex + ey * ey;
        if (d2 > rad2) continue;
        float t = 1.0f - std::sqrt(d2) / gME.brushRadiusPx;
        float w = 0.5f - 0.5f * std::cos(t * 3.14159265f);
        if (gME.tool == ME_TOOL_INFLATE) {
            gME.mesh.sculptVerts[i] = gME.mesh.sculptVerts[i] + gME.mesh.vertNormals[i] * (pushAmt * w);
            changed = true;
        } else if (gME.tool == ME_TOOL_SMOOTH && i < gME.mesh.adj.size() && !gME.mesh.adj[i].empty()) {
            Vec3 avg{0, 0, 0};
            for (int nb : gME.mesh.adj[i]) avg = avg + smoothCopy[nb];
            avg = avg * (1.0f / float(gME.mesh.adj[i].size()));
            float f = std::clamp(gME.brushStrength * 0.65f * w, 0.0f, 0.8f);
            gME.mesh.sculptVerts[i] = smoothCopy[i] * (1.0f - f) + avg * f;
            changed = true;
        }
    }
    if (changed) gME.mesh.applyGlobalDeformers();
}

inline LRESULT CALLBACK meGLProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CTLCOLORSTATIC: {
        static HBRUSH darkBg = CreateSolidBrush(RGB(28, 34, 42));
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, RGB(215, 224, 236));
        SetBkColor(hdc, RGB(28, 34, 42));
        return reinterpret_cast<LRESULT>(darkBg);
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; BeginPaint(wnd, &ps);
        meRender();
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        gME.dragging = true;
        gME.dragBtn = (msg == WM_LBUTTONDOWN) ? 1 : 2;
        gME.lastX = short(LOWORD(lp));
        gME.lastY = short(HIWORD(lp));
        SetCapture(wnd);
        if (gME.dragBtn == 1 && gME.tool != ME_TOOL_ORBIT) {
            gME.mesh.pushUndo();
            gME.activeBrushVerts.clear();
            if (gME.tool == ME_TOOL_GRAB) {
                float rad2 = gME.brushRadiusPx * gME.brushRadiusPx;
                for (size_t i = 0; i < gME.mesh.displayVerts.size(); i++) {
                    float sx = 0, sy = 0, sz = 0;
                    if (!meProject(gME.mesh.displayVerts[i], sx, sy, sz)) continue;
                    float ex = sx - float(gME.lastX), ey = sy - float(gME.lastY);
                    float d2 = ex * ex + ey * ey;
                    if (d2 <= rad2) {
                        float t = 1.0f - std::sqrt(d2) / gME.brushRadiusPx;
                        float w = 0.5f - 0.5f * std::cos(t * 3.14159265f);
                        gME.activeBrushVerts.push_back({int(i), w});
                    }
                }
            }
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
        gME.dragging = false;
        gME.activeBrushVerts.clear();
        ReleaseCapture();
        return 0;
    case WM_MOUSEMOVE: {
        int x = short(LOWORD(lp)), y = short(HIWORD(lp));
        gME.hoverX = x; gME.hoverY = y;
        if (gME.dragging) {
            int dx = x - gME.lastX, dy = y - gME.lastY;
            gME.lastX = x; gME.lastY = y;
            if (gME.dragBtn == 2) {
                gME.panX += float(dx) * 0.004f / std::max(0.2f, gME.zoom);
                gME.panY -= float(dy) * 0.004f / std::max(0.2f, gME.zoom);
            } else if (gME.tool == ME_TOOL_ORBIT) {
                gME.yaw += float(dx) * 0.01f;
                gME.pitch = std::clamp(gME.pitch + float(dy) * 0.01f, -1.4f, 1.4f);
            } else {
                meApplyBrushAt(x, y, dx, dy, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            }
        }
        meRender();
        return 0;
    }
    case WM_MOUSEWHEEL:
        gME.zoom = std::clamp(gME.zoom * (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1.12f : 0.89f), 0.25f, 6.0f);
        meRender();
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

inline void meExportFormat(const char* fmt, bool showDialog) {
    if (gME.mesh.displayVerts.empty()) {
        meSetStatus("Kein Mesh geladen.");
        return;
    }
    fs::path outDir = gME.rootDir / "test_output" / "editor_exports";
    fs::create_directories(outDir);
    std::string defName = gME.mesh.matId + "_edited." + fmt;
    fs::path target = outDir / defName;

    if (showDialog) {
        char fbuf[MAX_PATH]{};
        strncpy(fbuf, target.string().c_str(), MAX_PATH - 1);
        OPENFILENAMEA ofn{}; ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = gME.wnd;
        std::string flt = std::string(fmt) + "-Datei (*." + fmt + ")\0*." + fmt + "\0";
        ofn.lpstrFilter = flt.c_str();
        ofn.lpstrFile = fbuf; ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = fmt;
        ofn.Flags = OFN_OVERWRITEPROMPT;
        if (!GetSaveFileNameA(&ofn)) return;
        target = fbuf;
    }

    if (std::string(fmt) == "obj") {
        meSetStatus("Speichere OBJ + Texturen...");
        if (gME.mesh.saveOBJ(target, gME.mesh.texDirOverride)) {
            meSetStatus("OK OBJ gespeichert: " + target.string());
        } else {
            meSetStatus("Fehler beim OBJ-Speichern!");
        }
        return;
    }

    // Export FBX or GLB via Blender 5.3.1 headless using deformed OBJ + optional edited textures!
    fs::path tmpObj = gME.rootDir / "cache" / "editor_obj" / (gME.mesh.matId + "_deformed_tmp.obj");
    if (!gME.mesh.saveOBJ(tmpObj, gME.mesh.texDirOverride)) {
        meSetStatus("Fehler: temporäre OBJ konnte nicht geschrieben werden.");
        return;
    }
    meSetStatus(std::string("Exportiere ") + fmt + " (Blender 5.3.1, bitte warten)...");
    if (gME.wnd) UpdateWindow(gME.wnd);
    std::string exportMatId = gME.texMatId.empty() ? gME.mesh.matId : gME.texMatId;
    std::string args = "blender export-custom-mesh --material " + exportMatId +
                       " --obj \"" + tmpObj.string() + "\" --format " + fmt +
                       " --output \"" + target.string() + "\"";
    if (!gME.mesh.texDirOverride.empty() && fs::is_directory(gME.mesh.texDirOverride))
        args += " --tex-dir \"" + gME.mesh.texDirOverride.string() + "\"";
    auto [ec, msg] = gME.runCliCb(args);
    if (ec == 0) meSetStatus(std::string("OK ") + fmt + " gespeichert: " + target.string());
    else meSetStatus(std::string("Fehler ") + fmt + ": " + msg);
    if (ec != 0 && showDialog) MessageBoxA(gME.wnd, msg.c_str(), "Mesh-Editor Export", MB_ICONERROR);
}

inline void meSyncSlidersFromState() {
    auto setS = [](int id, int pos) {
        if (HWND h = GetDlgItem(gME.wnd, id)) SendMessageA(h, TBM_SETPOS, TRUE, pos);
    };
    setS(ME_SLD_TWIST, int(gME.mesh.twistDeg));
    setS(ME_SLD_BEND, int(gME.mesh.bendDeg));
    setS(ME_SLD_TAPER, int(gME.mesh.taper * 100.0f));
    setS(ME_SLD_NOISE, int(gME.mesh.noiseAmp * 100.0f));
    setS(ME_SLD_SX, int(gME.mesh.scaleX * 100.0f));
    setS(ME_SLD_SY, int(gME.mesh.scaleY * 100.0f));
    setS(ME_SLD_SZ, int(gME.mesh.scaleZ * 100.0f));
}

inline HFONT editorUIFont() {
    static HFONT f = nullptr;
    if (!f) f = CreateFontA(-19, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
    return f;
}

inline void meLayoutControls(HWND wnd) {
    RECT rc{}; GetClientRect(wnd, &rc);
    int cw = std::max(960, int(rc.right)), ch = std::max(680, int(rc.bottom));
    int panelW = 390;
    int px = cw - panelW - 14;
    int glW = std::max(400, px - 24);
    int glH = std::max(380, ch - 52);
    if (gME.glWnd) MoveWindow(gME.glWnd, 12, 12, glW, glH, TRUE);

    int y = 12;
    auto mvL = [&](int idx, int yy, int h = 24) {
        if (HWND hWnd = GetDlgItem(wnd, 5300 + idx)) MoveWindow(hWnd, px, yy, panelW, h, TRUE);
    };
    auto mvS = [&](int id, int yy, int h = 24) {
        if (HWND hWnd = GetDlgItem(wnd, id)) MoveWindow(hWnd, px, yy, panelW, h, TRUE);
    };
    auto mvB = [&](int id, int x, int yy, int w, int h = 32) {
        if (HWND hWnd = GetDlgItem(wnd, id)) MoveWindow(hWnd, x, yy, w, h, TRUE);
    };

    mvL(0, y); y += 24;
    if (HWND cb = GetDlgItem(wnd, ME_COMBO_TOOL)) MoveWindow(cb, px, y, panelW, 200, TRUE);
    y += 38;
    mvL(1, y); y += 23; mvS(ME_SLD_RADIUS, y, 22); y += 26;
    mvL(2, y); y += 23; mvS(ME_SLD_STRENGTH, y, 22); y += 28;
    mvL(3, y); y += 23; mvS(ME_SLD_TWIST, y, 22); y += 26;
    mvL(4, y); y += 23; mvS(ME_SLD_BEND, y, 22); y += 26;
    mvL(5, y); y += 23; mvS(ME_SLD_TAPER, y, 22); y += 26;
    mvL(6, y); y += 23; mvS(ME_SLD_NOISE, y, 22); y += 26;
    mvL(7, y); y += 23; mvS(ME_SLD_SX, y, 20); y += 22; mvS(ME_SLD_SY, y, 20); y += 22; mvS(ME_SLD_SZ, y, 20); y += 28;

    // Texture assignment from material database
    mvL(9, y); y += 24;
    if (HWND dc = GetDlgItem(wnd, ME_COMBO_DBMAT)) MoveWindow(dc, px, y, panelW - 122, 300, TRUE);
    mvB(ME_BTN_APPLY_DBMAT, px + panelW - 116, y, 116, 30);
    y += 38;

    int bw3 = (panelW - 12) / 3;
    int bw2 = (panelW - 6) / 2;
    mvB(ME_BTN_WIRE, px, y, bw3, 30);
    mvB(ME_BTN_BAKE, px + bw3 + 6, y, bw3, 30);
    mvB(ME_BTN_UNDO, px + 2 * (bw3 + 6), y, panelW - 2 * (bw3 + 6), 30);
    y += 36;
    mvB(ME_BTN_RESET, px, y, bw2, 30);
    mvB(ME_BTN_TEX_EDIT, px + bw2 + 6, y, panelW - bw2 - 6, 30);
    y += 38;
    mvL(8, y); y += 24;
    mvB(ME_BTN_SAVE_FBX, px, y, bw3, 30);
    mvB(ME_BTN_SAVE_GLB, px + bw3 + 6, y, bw3, 30);
    mvB(ME_BTN_SAVE_OBJ, px + 2 * (bw3 + 6), y, panelW - 2 * (bw3 + 6), 30);

    if (gME.status) MoveWindow(gME.status, 12, ch - 32, cw - 24, 26, TRUE);
}

inline LRESULT CALLBACK meWndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        meLayoutControls(wnd);
        meRender();
        InvalidateRect(wnd, nullptr, FALSE);
        return 0;
    case WM_CREATE: {
        auto fnt = editorUIFont();
        static bool glReg = false;
        if (!glReg) {
            WNDCLASSA gc{}; gc.lpfnWndProc = meGLProc; gc.lpszClassName = "KRMeshEditGL";
            gc.style = CS_OWNDC; gc.hCursor = LoadCursor(nullptr, IDC_CROSS);
            RegisterClassA(&gc); glReg = true;
        }
        gME.glWnd = CreateWindowA("KRMeshEditGL", "", WS_CHILD | WS_VISIBLE, 12, 12, 960, 740,
                                  wnd, reinterpret_cast<HMENU>(ME_GL_CHILD), nullptr, nullptr);
        gME.glDC = GetDC(gME.glWnd);
        PIXELFORMATDESCRIPTOR pfd{};
        pfd.nSize = sizeof(pfd); pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32; pfd.cDepthBits = 24;
        int pf = ChoosePixelFormat(gME.glDC, &pfd);
        SetPixelFormat(gME.glDC, pf, &pfd);
        gME.glRC = wglCreateContext(gME.glDC);

        int lblIdx = 0;
        auto mkLbl = [&](const char* txt) {
            HWND h = CreateWindowA("STATIC", txt, WS_CHILD | WS_VISIBLE, 0, 0, 390, 24,
                                   wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5300 + lblIdx++)), nullptr, nullptr);
            SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
            return h;
        };
        auto mkSld = [&](int id, int mn, int mx, int val) {
            HWND h = CreateWindowA(TRACKBAR_CLASSA, "", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS, 0, 0, 390, 24,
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

        mkLbl("Werkzeug (LMB im 3D-Viewport):");
        HWND cb = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 390, 200,
                                wnd, reinterpret_cast<HMENU>(ME_COMBO_TOOL), nullptr, nullptr);
        SendMessageA(cb, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        for (const char* t : {"Kamera drehen (Orbit)", "Pinsel: Ziehen (Grab)", "Pinsel: Aufblasen (Shift=Ein)", "Pinsel: Glätten (Smooth)"})
            SendMessageA(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(t));
        SendMessageA(cb, CB_SETCURSEL, 0, 0);

        mkLbl("Pinsel-Radius (px):"); mkSld(ME_SLD_RADIUS, 16, 180, 64);
        mkLbl("Pinsel-Stärke:"); mkSld(ME_SLD_STRENGTH, 5, 100, 50);
        mkLbl("Verdrehen (Twist):"); mkSld(ME_SLD_TWIST, -180, 180, 0);
        mkLbl("Biegen (Bend):"); mkSld(ME_SLD_BEND, -90, 90, 0);
        mkLbl("Verjüngen (Taper):"); mkSld(ME_SLD_TAPER, -80, 80, 0);
        mkLbl("Organische Welle / Noise:"); mkSld(ME_SLD_NOISE, 0, 100, 0);
        mkLbl("Skalierung X / Y / Z (%):");
        mkSld(ME_SLD_SX, 50, 200, 100); mkSld(ME_SLD_SY, 50, 200, 100); mkSld(ME_SLD_SZ, 50, 200, 100);

        mkBtn("Drahtgitter", ME_BTN_WIRE);
        mkBtn("Übernehmen", ME_BTN_BAKE);
        mkBtn("Rückgängig", ME_BTN_UNDO);
        mkBtn("Reset Mesh", ME_BTN_RESET);
        mkBtn("Textur-Editor", ME_BTN_TEX_EDIT);
        mkLbl("Verformtes Mesh speichern:");
        mkBtn("FBX + Tex", ME_BTN_SAVE_FBX);
        mkBtn("GLB + Tex", ME_BTN_SAVE_GLB);
        mkBtn("OBJ + Tex", ME_BTN_SAVE_OBJ);

        mkLbl("Textur aus Datenbank zuweisen:");
        HWND dm = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 268, 300,
                                wnd, reinterpret_cast<HMENU>(ME_COMBO_DBMAT), nullptr, nullptr);
        SendMessageA(dm, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        mkBtn("Zuweisen", ME_BTN_APPLY_DBMAT);

        gME.status = CreateWindowA("STATIC", "Bereit", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, 12, 760, 1360, 26,
                                   wnd, reinterpret_cast<HMENU>(ME_STATUS), nullptr, nullptr);
        SendMessageA(gME.status, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        meLayoutControls(wnd);
        return 0;
    }
    case WM_HSCROLL: {
        HWND sld = reinterpret_cast<HWND>(lp);
        int id = GetDlgCtrlID(sld);
        int pos = int(SendMessageA(sld, TBM_GETPOS, 0, 0));
        switch (id) {
        case ME_SLD_RADIUS: gME.brushRadiusPx = float(pos); break;
        case ME_SLD_STRENGTH: gME.brushStrength = float(pos) / 100.0f; break;
        case ME_SLD_TWIST: gME.mesh.twistDeg = float(pos); gME.mesh.applyGlobalDeformers(); break;
        case ME_SLD_BEND: gME.mesh.bendDeg = float(pos); gME.mesh.applyGlobalDeformers(); break;
        case ME_SLD_TAPER: gME.mesh.taper = float(pos) / 100.0f; gME.mesh.applyGlobalDeformers(); break;
        case ME_SLD_NOISE: gME.mesh.noiseAmp = float(pos) / 100.0f; gME.mesh.applyGlobalDeformers(); break;
        case ME_SLD_SX: gME.mesh.scaleX = float(pos) / 100.0f; gME.mesh.applyGlobalDeformers(); break;
        case ME_SLD_SY: gME.mesh.scaleY = float(pos) / 100.0f; gME.mesh.applyGlobalDeformers(); break;
        case ME_SLD_SZ: gME.mesh.scaleZ = float(pos) / 100.0f; gME.mesh.applyGlobalDeformers(); break;
        }
        meRender();
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == ME_COMBO_TOOL && code == CBN_SELCHANGE) {
            gME.tool = int(SendMessageA(reinterpret_cast<HWND>(lp), CB_GETCURSEL, 0, 0));
            meRender();
        } else if (id == ME_BTN_WIRE) {
            gME.wireframe = !gME.wireframe;
            meRender();
        } else if (id == ME_BTN_BAKE) {
            gME.mesh.bakeDeformers();
            meSyncSlidersFromState();
            if (gME.onApplyBackCb && !gME.engineKey.empty()) {
                std::string tId = gME.texMatId.empty() ? gME.mesh.matId : gME.texMatId;
                gME.onApplyBackCb(gME.engineKey, tId, gME.mesh, gME.mesh.texDirOverride);
                meSetStatus("Nur für '" + gME.engineKey + "' in Mesh-Engine gespeichert (" + tId + ").");
            } else {
                meSetStatus("Verformung übernommen (Undo verfügbar).");
            }
            meRender();
        } else if (id == ME_BTN_UNDO) {
            if (gME.mesh.popUndo()) meSetStatus("Letzten Schritt rückgängig gemacht.");
            meRender();
        } else if (id == ME_BTN_RESET) {
            gME.mesh.resetAll();
            meSyncSlidersFromState();
            meSetStatus("Mesh auf Originalzustand zurückgesetzt.");
            meRender();
        } else if (id == ME_BTN_TEX_EDIT) {
            std::string tId = gME.texMatId.empty() ? gME.mesh.matId : gME.texMatId;
            if (gME.openTexEditorCb) gME.openTexEditorCb(tId, gME.mesh.texDirOverride);
        } else if ((id == ME_BTN_APPLY_DBMAT) || (id == ME_COMBO_DBMAT && code == CBN_SELCHANGE)) {
            HWND dm = GetDlgItem(wnd, ME_COMBO_DBMAT);
            int sel = dm ? int(SendMessageA(dm, CB_GETCURSEL, 0, 0)) : -1;
            if (sel >= 0 && sel < int(gME.dbMats.size())) {
                const auto& opt = gME.dbMats[sel];
                gME.texMatId = opt.id;
                gME.mesh.texDirOverride = opt.dir;
                meUploadTexture(opt.dir);
                meSetStatus("Vorschau zugewiesen: " + opt.id + " (" + gME.mesh.loadedTexName + ") — 'Übernehmen' speichert für dieses Mesh.");
                meRender();
            }
        } else if (id == ME_BTN_SAVE_FBX) {
            meExportFormat("fbx", true);
        } else if (id == ME_BTN_SAVE_GLB) {
            meExportFormat("glb", true);
        } else if (id == ME_BTN_SAVE_OBJ) {
            meExportFormat("obj", true);
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == 'Z' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            if (gME.mesh.popUndo()) meRender();
        }
        return 0;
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
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        meFreeGL();
        gME.wnd = nullptr; gME.glWnd = nullptr; gME.status = nullptr;
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

inline void openMeshEditor(HWND owner, const fs::path& rootDir, const std::string& matId,
                           std::function<std::pair<DWORD, std::string>(const std::string&)> runCli,
                           std::function<void(const std::string&, const fs::path&)> openTexEditor,
                           const fs::path& texDirOverride = {},
                           const fs::path& objOverride = {},
                           const std::string& engineKey = "") {
    gME.rootDir = rootDir;
    gME.runCliCb = std::move(runCli);
    gME.openTexEditorCb = std::move(openTexEditor);
    gME.mesh = EditableMesh{};
    gME.mesh.matId = matId;
    gME.texMatId.clear();
    gME.engineKey = engineKey;
    gME.mesh.texDirOverride = texDirOverride;

    // Ensure cached OBJ with clean PBR textures exists (or use override from Mesh-Engine!)
    fs::path cacheDir = rootDir / "cache" / "editor_obj";
    fs::path objPath = (!objOverride.empty() && fs::is_regular_file(objOverride))
                       ? objOverride
                       : (cacheDir / (matId + "_obj") / (matId + ".obj"));
    if (!fs::is_regular_file(objPath)) {
        auto [ec, msg] = gME.runCliCb("blender export-mesh " + matId + " --format obj --output \"" + cacheDir.string() + "\"");
        if (ec != 0 || !fs::is_regular_file(objPath)) {
            MessageBoxA(owner, ("Mesh konnte nicht geladen werden:\n" + msg).c_str(), "KR Mesh-Editor", MB_ICONERROR);
            return;
        }
    }
    if (!gME.mesh.loadOBJ(objPath)) {
        MessageBoxA(owner, "OBJ-Geometrie konnte nicht gelesen werden.", "KR Mesh-Editor", MB_ICONERROR);
        return;
    }

    if (gME.wnd && IsWindow(gME.wnd)) {
        ShowWindow(gME.wnd, SW_SHOW);
        SetForegroundWindow(gME.wnd);
    } else {
        static bool reg = false;
        if (!reg) {
            WNDCLASSA wc{}; wc.lpfnWndProc = meWndProc; wc.lpszClassName = "KRMeshEditorWnd";
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hbrBackground = nullptr;
            RegisterClassA(&wc); reg = true;
        }
        std::string title = "KR Mesh-Editor  |  " + matId + "  (" + std::to_string(gME.mesh.origVerts.size()) + " Verts, " + std::to_string(gME.mesh.tris.size()) + " Tris)";
        gME.wnd = CreateWindowA("KRMeshEditorWnd", title.c_str(),
                                WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1420, 840,
                                owner, nullptr, nullptr, nullptr);
    }
    gME.yaw = 0.45f; gME.pitch = 0.22f; gME.zoom = 1.0f; gME.panX = 0.0f; gME.panY = 0.0f;
    meSyncSlidersFromState();
    // Populate texture database dropdown inside Mesh Editor
    if (HWND dm = GetDlgItem(gME.wnd, ME_COMBO_DBMAT)) {
        SendMessageA(dm, CB_RESETCONTENT, 0, 0);
        int curSel = 0;
        for (size_t i = 0; i < gME.dbMats.size(); i++) {
            SendMessageA(dm, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(gME.dbMats[i].label.c_str()));
            if (gME.dbMats[i].id == matId) curSel = int(i);
        }
        if (!gME.dbMats.empty()) SendMessageA(dm, CB_SETCURSEL, curSel, 0);
    }
    meUploadTexture(texDirOverride);
    meSetStatus("Geladen: " + std::to_string(gME.mesh.origVerts.size()) + " Verts | " +
                std::to_string(gME.mesh.tris.size()) + " Tris | Textur: " + gME.mesh.loadedTexName +
                (gME.mesh.hasAlpha ? " (Alpha-Cutout)" : ""));
    meRender();
}

} // namespace KREditors

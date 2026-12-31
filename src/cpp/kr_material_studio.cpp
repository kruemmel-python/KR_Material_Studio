// KR Material Studio v2.0.0 - Native Windows 11 x64 GUI & OpenGL GLSL PBR Renderer
// Compiles cleanly with MinGW g++ 16.x:
// g++ -std=c++20 -O2 -Wall -Wextra -Werror -mwindows src/cpp/kr_material_studio.cpp -lopengl32 -lgdi32 -luser32 -lole32 -lshell32 -lcomdlg32 -lcomctl32 -lpsapi -o KR_BUILD/KR_Material_Studio.exe

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <shellapi.h>
#include <commdlg.h>
#include <commctrl.h>
#include <psapi.h>
#include <GL/gl.h>
#include <GL/glext.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <list>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_BGRA_EXT
#define GL_BGRA_EXT 0x80E1
#endif
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif

namespace fs = std::filesystem;

// ---- Dynamic OpenGL Extension Pointers ----
static PFNGLCREATESHADERPROC       pCreateShader = nullptr;
static PFNGLSHADERSOURCEPROC       pShaderSource = nullptr;
static PFNGLCOMPILESHADERPROC      pCompileShader = nullptr;
static PFNGLGETSHADERIVPROC        pGetShaderiv = nullptr;
static PFNGLCREATEPROGRAMPROC      pCreateProgram = nullptr;
static PFNGLATTACHSHADERPROC       pAttachShader = nullptr;
static PFNGLLINKPROGRAMPROC        pLinkProgram = nullptr;
static PFNGLGETPROGRAMIVPROC       pGetProgramiv = nullptr;
static PFNGLUSEPROGRAMPROC         pUseProgram = nullptr;
static PFNGLGETUNIFORMLOCATIONPROC pGetUniformLocation = nullptr;
static PFNGLUNIFORM1IPROC          pUniform1i = nullptr;
static PFNGLUNIFORM1FPROC          pUniform1f = nullptr;
static PFNGLUNIFORM3FPROC          pUniform3f = nullptr;
static PFNGLACTIVETEXTUREPROC      pActiveTexture = nullptr;
static PFNGLDELETESHADERPROC       pDeleteShader = nullptr;

static bool loadGLExtensions() {
    auto gp = [](const char* n) { return reinterpret_cast<void*>(wglGetProcAddress(n)); };
    pCreateShader       = reinterpret_cast<PFNGLCREATESHADERPROC>(gp("glCreateShader"));
    pShaderSource       = reinterpret_cast<PFNGLSHADERSOURCEPROC>(gp("glShaderSource"));
    pCompileShader      = reinterpret_cast<PFNGLCOMPILESHADERPROC>(gp("glCompileShader"));
    pGetShaderiv        = reinterpret_cast<PFNGLGETSHADERIVPROC>(gp("glGetShaderiv"));
    pCreateProgram      = reinterpret_cast<PFNGLCREATEPROGRAMPROC>(gp("glCreateProgram"));
    pAttachShader       = reinterpret_cast<PFNGLATTACHSHADERPROC>(gp("glAttachShader"));
    pLinkProgram        = reinterpret_cast<PFNGLLINKPROGRAMPROC>(gp("glLinkProgram"));
    pGetProgramiv       = reinterpret_cast<PFNGLGETPROGRAMIVPROC>(gp("glGetProgramiv"));
    pUseProgram         = reinterpret_cast<PFNGLUSEPROGRAMPROC>(gp("glUseProgram"));
    pGetUniformLocation = reinterpret_cast<PFNGLGETUNIFORMLOCATIONPROC>(gp("glGetUniformLocation"));
    pUniform1i          = reinterpret_cast<PFNGLUNIFORM1IPROC>(gp("glUniform1i"));
    pUniform1f          = reinterpret_cast<PFNGLUNIFORM1FPROC>(gp("glUniform1f"));
    pUniform3f          = reinterpret_cast<PFNGLUNIFORM3FPROC>(gp("glUniform3f"));
    pActiveTexture      = reinterpret_cast<PFNGLACTIVETEXTUREPROC>(gp("glActiveTexture"));
    pDeleteShader       = reinterpret_cast<PFNGLDELETESHADERPROC>(gp("glDeleteShader"));
    return pCreateShader && pShaderSource && pCompileShader && pCreateProgram &&
           pAttachShader && pLinkProgram && pUseProgram && pGetUniformLocation &&
           pUniform1i && pUniform1f && pActiveTexture;
}

// ---- Rust Core C-ABI ----
using FnFreeStr    = void(*)(char*);
using FnScanLib    = int32_t(*)(const char*, const char*, char**);
using FnLoadDb     = int32_t(*)(const char*, char**);
using FnSearch     = int32_t(*)(const char*, const char*, const char*, char**);
using FnRename     = int32_t(*)(const char*, const char*, const char*, char**);
using FnFavorite   = int32_t(*)(const char*, const char*, int32_t, char**);
using FnValidate   = int32_t(*)(const char*, const char*, char**);
using FnZipImport  = int32_t(*)(const char*, const char*, const char*, int32_t, char**);

struct CoreAPI {
    HMODULE dll = nullptr;
    FnFreeStr freeStr = nullptr;
    FnScanLib scanLib = nullptr;
    FnLoadDb loadDb = nullptr;
    FnSearch search = nullptr;
    FnRename rename = nullptr;
    FnFavorite favorite = nullptr;
    FnValidate validate = nullptr;
    FnZipImport zipImport = nullptr;
    bool init(const fs::path& dllPath) {
        dll = LoadLibraryW(dllPath.c_str());
        if (!dll) return false;
        freeStr   = reinterpret_cast<FnFreeStr>(reinterpret_cast<void*>(GetProcAddress(dll, "kr_mat_free_string")));
        scanLib   = reinterpret_cast<FnScanLib>(reinterpret_cast<void*>(GetProcAddress(dll, "kr_mat_scan_library")));
        loadDb    = reinterpret_cast<FnLoadDb>(reinterpret_cast<void*>(GetProcAddress(dll, "kr_mat_load_db")));
        search    = reinterpret_cast<FnSearch>(reinterpret_cast<void*>(GetProcAddress(dll, "kr_mat_search")));
        rename    = reinterpret_cast<FnRename>(reinterpret_cast<void*>(GetProcAddress(dll, "kr_mat_rename")));
        favorite  = reinterpret_cast<FnFavorite>(reinterpret_cast<void*>(GetProcAddress(dll, "kr_mat_favorite")));
        validate  = reinterpret_cast<FnValidate>(reinterpret_cast<void*>(GetProcAddress(dll, "kr_mat_validate")));
        zipImport = reinterpret_cast<FnZipImport>(reinterpret_cast<void*>(GetProcAddress(dll, "kr_mat_zip_import")));
        return freeStr && scanLib && loadDb && search;
    }
};

// ---- Minimal JSON field extractor for flat DB entries ----
struct MatEntry {
    std::string id, folder, displayName, relPath, category, validation, license, origin;
    int maxW = 0, maxH = 0, channelCount = 0;
    uint64_t bytes = 0;
    bool hasAlpha = false, favorite = false;
    std::map<std::string, std::string> channels; // ch_name -> relative file
    std::vector<std::string> missingChannels;
};

static std::string extractJsonStr(const std::string& obj, const std::string& key, size_t start = 0) {
    std::string pat = "\"" + key + "\":\"";
    auto p = obj.find(pat, start);
    if (p == std::string::npos) return "";
    p += pat.size();
    std::string out;
    while (p < obj.size()) {
        char c = obj[p++];
        if (c == '\\' && p < obj.size()) {
            char e = obj[p++];
            if (e == '"' || e == '\\' || e == '/') out.push_back(e);
            else if (e == 'n') out.push_back('\n');
            else out.push_back(e);
        } else if (c == '"') break;
        else out.push_back(c);
    }
    return out;
}

static long long extractJsonInt(const std::string& obj, const std::string& key) {
    std::string pat = "\"" + key + "\":";
    auto p = obj.find(pat);
    if (p == std::string::npos) return 0;
    p += pat.size();
    return std::atoll(obj.c_str() + p);
}

static bool extractJsonBool(const std::string& obj, const std::string& key) {
    std::string pat = "\"" + key + "\":true";
    return obj.find(pat) != std::string::npos;
}

static std::vector<MatEntry> parseMaterialsFromJson(const std::string& json) {
    std::vector<MatEntry> out;
    auto arrPos = json.find("\"materials\":[");
    if (arrPos == std::string::npos) return out;
    size_t i = arrPos + 13;
    while (i < json.size()) {
        if (json[i] == ']') break;
        if (json[i] == '{') {
            int depth = 0;
            size_t s = i;
            bool inStr = false;
            while (i < json.size()) {
                char c = json[i];
                if (c == '"' && (i == 0 || json[i - 1] != '\\')) inStr = !inStr;
                if (!inStr) {
                    if (c == '{') depth++;
                    else if (c == '}') { depth--; if (depth == 0) { i++; break; } }
                }
                i++;
            }
            std::string obj = json.substr(s, i - s);
            MatEntry m;
            m.id           = extractJsonStr(obj, "id");
            m.folder       = extractJsonStr(obj, "folder");
            m.displayName  = extractJsonStr(obj, "display_name");
            m.relPath      = extractJsonStr(obj, "rel_path");
            m.category     = extractJsonStr(obj, "category");
            m.validation   = extractJsonStr(obj, "validation");
            m.license      = extractJsonStr(obj, "license");
            m.origin       = extractJsonStr(obj, "origin");
            m.maxW         = static_cast<int>(extractJsonInt(obj, "max_width"));
            m.maxH         = static_cast<int>(extractJsonInt(obj, "max_height"));
            m.channelCount = static_cast<int>(extractJsonInt(obj, "channel_count"));
            m.bytes        = static_cast<uint64_t>(extractJsonInt(obj, "bytes"));
            m.hasAlpha     = extractJsonBool(obj, "has_alpha");
            m.favorite     = extractJsonBool(obj, "favorite");

            // Parse channels map
            auto cp = obj.find("\"channels\":{");
            if (cp != std::string::npos) {
                size_t j = cp + 12;
                int cd = 1;
                size_t cStart = j;
                while (j < obj.size() && cd > 0) {
                    if (obj[j] == '{') cd++;
                    else if (obj[j] == '}') cd--;
                    j++;
                }
                std::string chStr = obj.substr(cStart, j - cStart - 1);
                size_t k = 0;
                while (k < chStr.size()) {
                    auto q1 = chStr.find('"', k);
                    if (q1 == std::string::npos) break;
                    auto q2 = chStr.find('"', q1 + 1);
                    if (q2 == std::string::npos) break;
                    std::string ck = chStr.substr(q1 + 1, q2 - q1 - 1);
                    auto ob = chStr.find('{', q2);
                    if (ob == std::string::npos) break;
                    auto cb = chStr.find('}', ob);
                    if (cb == std::string::npos) break;
                    std::string cv = chStr.substr(ob, cb - ob + 1);
                    std::string fname = extractJsonStr(cv, "file");
                    if (!fname.empty()) m.channels[ck] = fname;
                    k = cb + 1;
                }
            }
            if (!m.id.empty()) out.push_back(std::move(m));
        } else {
            i++;
        }
    }
    return out;
}

// ---- WIC Hardware-Fast Image Decoder & PNG Encoder ----
struct RGBAImage {
    int w = 0, h = 0;
    std::vector<uint8_t> pixels;
};

static IWICImagingFactory* getWIC() {
    static IWICImagingFactory* fac = nullptr;
    if (!fac) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         IID_IWICImagingFactory, reinterpret_cast<void**>(&fac));
    }
    return fac;
}

static bool decodeImageWIC(const fs::path& path, int maxDim, RGBAImage& out) {
    auto* fac = getWIC();
    if (!fac || !fs::is_regular_file(path)) return false;
    IWICBitmapDecoder* dec = nullptr;
    if (FAILED(fac->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec)))
        return false;
    IWICBitmapFrameDecode* frame = nullptr;
    bool ok = false;
    if (SUCCEEDED(dec->GetFrame(0, &frame))) {
        UINT w = 0, h = 0;
        frame->GetSize(&w, &h);
        if (w > 0 && h > 0 && w <= 16384 && h <= 16384) {
            IWICFormatConverter* conv = nullptr;
            if (SUCCEEDED(fac->CreateFormatConverter(&conv))) {
                IWICBitmapSource* src = frame;
                IWICBitmapScaler* scaler = nullptr;
                UINT tw = w, th = h;
                if (maxDim > 0 && (int(w) > maxDim || int(h) > maxDim)) {
                    double s = double(maxDim) / std::max(w, h);
                    tw = std::max(1u, UINT(w * s));
                    th = std::max(1u, UINT(h * s));
                    if (SUCCEEDED(fac->CreateBitmapScaler(&scaler))) {
                        if (SUCCEEDED(scaler->Initialize(frame, tw, th, WICBitmapInterpolationModeFant)))
                            src = scaler;
                    }
                }
                if (SUCCEEDED(conv->Initialize(src, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                    out.w = int(tw);
                    out.h = int(th);
                    out.pixels.resize(size_t(tw) * size_t(th) * 4);
                    if (SUCCEEDED(conv->CopyPixels(nullptr, tw * 4, UINT(out.pixels.size()), out.pixels.data())))
                        ok = true;
                }
                if (scaler) scaler->Release();
                conv->Release();
            }
        }
        frame->Release();
    }
    dec->Release();
    return ok;
}

static bool savePngWIC(const fs::path& path, int w, int h, const uint8_t* rgba, bool flipY) {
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
                        for (int y = 0; y < h; y++) {
                            int sy = flipY ? (h - 1 - y) : y;
                            for (int x = 0; x < w; x++) {
                                size_t di = (size_t(y) * w + x) * 4;
                                size_t si = (size_t(sy) * w + x) * 4;
                                bgra[di + 0] = rgba[si + 2];
                                bgra[di + 1] = rgba[si + 1];
                                bgra[di + 2] = rgba[si + 0];
                                bgra[di + 3] = 255;
                            }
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

// ---- GLSL PBR Shaders (GGX, Smith-GGX, Fresnel-Schlick, ACES Tone Mapping) ----
static const char* kPBR_VS = R"(
#version 120
varying vec2 vUV;
void main() {
    vUV = gl_MultiTexCoord0.xy;
    gl_Position = gl_Vertex;
}
)";

static const char* kPBR_FS = R"(
#version 120
varying vec2 vUV;
uniform sampler2D uBaseColor;
uniform sampler2D uNormal;
uniform sampler2D uRoughness;
uniform sampler2D uMetallic;
uniform sampler2D uAO;
uniform sampler2D uHeight;
uniform sampler2D uAlpha;
uniform int uMode;
uniform int uShape;
uniform int uEnvPreset;
uniform int uNormalIsDX;
uniform int uRoughIsGloss;
uniform int uHasAlpha;
uniform int uSideBySide;
uniform float uYaw;
uniform float uPitch;
uniform float uZoom;
uniform float uRepeat;
uniform float uNormalStr;
uniform float uBumpStr;
uniform float uDispStr;
uniform float uLightAngle;
uniform float uExposure;
uniform float uAspect;

const float PI = 3.14159265;

vec3 checker(vec2 uv) {
    vec2 c = floor(uv * 16.0);
    float f = mod(c.x + c.y, 2.0);
    return mix(vec3(0.11, 0.13, 0.17), vec3(0.19, 0.22, 0.28), f);
}

vec3 aces(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    vec2 p = vUV;
    if (uMode > 0) {
        vec2 uv = vec2(p.x, 1.0 - p.y) * uRepeat;
        vec3 c = vec3(0.0);
        if (uMode == 1) c = texture2D(uBaseColor, uv).rgb;
        else if (uMode == 2) c = texture2D(uNormal, uv).rgb;
        else if (uMode == 3) c = vec3(texture2D(uRoughness, uv).r);
        else if (uMode == 4) c = vec3(texture2D(uMetallic, uv).r);
        else if (uMode == 5) c = vec3(texture2D(uAO, uv).r);
        else if (uMode == 6) c = vec3(texture2D(uHeight, uv).r);
        else if (uMode == 7) c = vec3(texture2D(uAlpha, uv).r);
        gl_FragColor = vec4(c, 1.0);
        return;
    }

    vec3 bg = uHasAlpha == 1 ? checker(p) : vec3(0.09, 0.11, 0.14);
    if (uEnvPreset == 1) bg = mix(vec3(0.14, 0.20, 0.28), vec3(0.28, 0.36, 0.46), p.y);
    else if (uEnvPreset == 2) bg = vec3(0.04, 0.05, 0.07);

    vec2 q = (p - 0.5) * (2.28 / max(uZoom, 0.3));
    if (uAspect > 1.0) q.x *= uAspect;
    else q.y /= max(uAspect, 0.25);
    float r2 = dot(q, q);
    vec3 n = vec3(0.0, 0.0, 1.0);
    vec2 uv = p;
    bool hit = false;

    if (uShape == 0) {
        if (r2 <= 1.0) {
            n = vec3(q.x, q.y, sqrt(max(0.0, 1.0 - r2)));
            float ca = cos(uYaw), sa = sin(uYaw);
            float cp = cos(uPitch), sp = sin(uPitch);
            vec3 rn = vec3(ca * n.x + sa * n.z, n.y, -sa * n.x + ca * n.z);
            rn = vec3(rn.x, cp * rn.y - sp * rn.z, sp * rn.y + cp * rn.z);
            uv = vec2(atan(rn.x, rn.z) / (2.0 * PI) + 0.5, acos(clamp(rn.y, -1.0, 1.0)) / PI);
            hit = true;
        }
    } else if (uShape == 1) {
        if (max(abs(q.x), abs(q.y)) <= 0.85) {
            n = normalize(vec3(q.x * 0.35, q.y * 0.35, 1.0));
            uv = vec2((q.x / 1.7 + 0.5) + uYaw * 0.2, (0.5 - q.y / 1.7) + uPitch * 0.2);
            hit = true;
        }
    } else if (uShape == 2) {
        if (abs(q.x) <= 0.65 && abs(q.y) <= 0.88) {
            float nx = q.x / 0.65;
            n = vec3(nx, 0.0, sqrt(max(0.0, 1.0 - nx * nx)));
            uv = vec2(asin(nx) / PI + 0.5 + uYaw * 0.25, (0.5 - q.y / 1.76) + uPitch * 0.2);
            hit = true;
        }
    } else if (uShape == 3 || uShape == 4) {
        if (max(abs(q.x), abs(q.y)) <= 0.92) {
            n = vec3(0.0, 0.0, 1.0);
            uv = vec2(q.x / 1.84 + 0.5, 0.5 - q.y / 1.84);
            hit = true;
        }
    } else {
        float dist = length(q) - 0.52;
        if (abs(dist) <= 0.30) {
            float tn = clamp(dist / 0.30, -1.0, 1.0);
            vec2 rad = normalize(q + vec2(1e-5));
            n = normalize(vec3(rad * tn, sqrt(max(0.0, 1.0 - tn * tn))));
            uv = vec2(atan(q.y, q.x) / (2.0 * PI) + 0.5 + uYaw * 0.2, tn * 0.5 + 0.5 + uPitch * 0.2);
            hit = true;
        }
    }

    if (!hit) { gl_FragColor = vec4(bg, 1.0); return; }
    uv *= uRepeat;

    // Height-based parallax displacement on plane/displaced mode
    if (uShape == 4 && uDispStr > 0.001) {
        float h = texture2D(uHeight, uv).r;
        uv += vec2(q.x, -q.y) * ((h - 0.5) * uDispStr * 0.06);
    }

    float alpha = texture2D(uAlpha, uv).r;
    if (uHasAlpha == 1 && alpha < 0.35) { gl_FragColor = vec4(bg, 1.0); return; }

    vec3 albedo = pow(max(texture2D(uBaseColor, uv).rgb, vec3(0.001)), vec3(2.2));
    float rough = texture2D(uRoughness, uv).r;
    if (uRoughIsGloss == 1) rough = 1.0 - rough;
    rough = clamp(rough, 0.045, 1.0);
    float metal = clamp(texture2D(uMetallic, uv).r, 0.0, 1.0);
    float ao = clamp(texture2D(uAO, uv).r, 0.1, 1.0);

    vec3 t = normalize(vec3(max(n.z, 0.0001), 0.0, -n.x));
    vec3 b = normalize(cross(n, t));
    vec3 nm = texture2D(uNormal, uv).rgb * 2.0 - 1.0;
    if (uNormalIsDX == 1) nm.y = -nm.y;
    nm.xy *= uNormalStr;
    float dH = 1.0 / 512.0;
    float hx = texture2D(uHeight, uv + vec2(dH, 0.0)).r - texture2D(uHeight, uv - vec2(dH, 0.0)).r;
    float hy = texture2D(uHeight, uv + vec2(0.0, dH)).r - texture2D(uHeight, uv - vec2(0.0, dH)).r;
    nm.xy -= uBumpStr * vec2(hx, hy);
    vec3 N = normalize(t * nm.x + b * nm.y + n * max(nm.z, 0.05));

    vec3 V = vec3(0.0, 0.0, 1.0);
    vec3 L = normalize(vec3(sin(uLightAngle), 0.58, cos(uLightAngle)));
    vec3 H = normalize(L + V);
    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 0.001);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    // GGX NDF + Smith-GGX + Fresnel-Schlick
    vec3 F0 = mix(vec3(0.04), albedo, metal);
    float a = rough * rough;
    float a2 = a * a;
    float denom = (NdotH * NdotH * (a2 - 1.0) + 1.0);
    float D = a2 / max(PI * denom * denom, 1e-5);
    float k = (rough + 1.0) * (rough + 1.0) / 8.0;
    float G = (NdotL / (NdotL * (1.0 - k) + k)) * (NdotV / (NdotV * (1.0 - k) + k));
    vec3 F = F0 + (vec3(1.0) - F0) * pow(1.0 - VdotH, 5.0);
    vec3 spec = (D * G * F) / max(4.0 * NdotL * NdotV, 0.001);
    vec3 kD = (vec3(1.0) - F) * (1.0 - metal);

    vec3 lightCol = uEnvPreset == 1 ? vec3(3.6, 3.4, 3.0) : (uEnvPreset == 2 ? vec3(2.4, 2.5, 2.8) : vec3(3.2, 3.15, 3.1));
    vec3 ambCol   = uEnvPreset == 1 ? vec3(0.28, 0.34, 0.42) : (uEnvPreset == 2 ? vec3(0.08, 0.09, 0.12) : vec3(0.24, 0.26, 0.30));

    vec3 color = (kD * albedo / PI + spec) * lightCol * NdotL;
    color += albedo * ambCol * (0.65 + 0.35 * max(N.y, 0.0)) * ao;
    // Soft rim sheen
    float rim = pow(1.0 - NdotV, 4.0) * (1.0 - rough * 0.6);
    color += rim * ambCol * 0.65;

    color = aces(color * uExposure);
    color = pow(color, vec3(1.0 / 2.2));
    if (uHasAlpha == 1) color = mix(bg, color, clamp(alpha, 0.0, 1.0));
    gl_FragColor = vec4(color, 1.0);
}
)";

// ---- GPU Material Texture Set + LRU Cache ----
struct GPUTexSet {
    GLuint baseColor = 0, normal = 0, roughness = 0, metallic = 0, ao = 0, height = 0, alpha = 0;
    bool normalIsDX = false, roughIsGloss = false, hasAlpha = false;
    size_t estBytes = 0;
};

static GLuint makeSolidTex(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    uint8_t px[4] = {r, g, b, a};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    return id;
}

static GLuint uploadTex(const RGBAImage& img) {
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());
    return id;
}

static void freeGPUTexSet(GPUTexSet& s) {
    GLuint ids[7] = {s.baseColor, s.normal, s.roughness, s.metallic, s.ao, s.height, s.alpha};
    for (GLuint id : ids) if (id) glDeleteTextures(1, &id);
    s = {};
}

// ---- Global App State ----
static fs::path gRoot;
static fs::path gDbPath;
static CoreAPI gCore;
static std::vector<MatEntry> gAllMats;
static std::vector<int> gFiltered;
static int gSelectedIdx = 0;
static int gCompareIdx = -1;
static int gScrollY = 0;

// Render params
static int gShape = 0, gMode = 0, gEnvPreset = 0;
static float gYaw = 0.0f, gPitch = 0.0f, gZoom = 1.0f, gRepeat = 2.0f;
static float gNormalStr = 1.0f, gBumpStr = 1.8f, gDispStr = 0.35f;
static float gLightAngle = -0.6f, gExposure = 1.0f;
static bool gAutoRotate = false, gCompareMode = false, gShowAlphaOnly = false, gShowFavOnly = false;
static std::string gSearchText, gCatFilter;

// GL & LRU Cache
static HGLRC gGL = nullptr;
static GLuint gProg = 0;
static GLuint gDefBC = 0, gDefNrm = 0, gDefRgh = 0, gDefMet = 0, gDefAO = 0, gDefHt = 0, gDefAl = 0;
static const size_t kMaxLRU = 10;
static std::list<std::pair<std::string, GPUTexSet>> gLRU;
static std::unordered_map<std::string, std::list<std::pair<std::string, GPUTexSet>>::iterator> gLRUMap;
static size_t gEstGPUBytes = 0;

// Mesh preview cache (loaded lazily from cache/mesh_previews/<id>.png)
struct MeshPreviewInfo { std::string sourceType, sourceFile, blendPath, previewPath; };
static std::unordered_map<std::string, MeshPreviewInfo> gMeshManifest;
static std::unordered_map<std::string, HBITMAP> gMeshPreviewBmp;

static void loadMeshManifest() {
    gMeshManifest.clear();
    fs::path mp = gRoot / "data" / "material_index" / "mesh_manifest.json";
    if (!fs::exists(mp)) return;
    std::ifstream f(mp);
    std::string txt((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t i = 0;
    while (i < txt.size()) {
        auto idp = txt.find("\"id\": \"", i);
        if (idp == std::string::npos) idp = txt.find("\"id\":\"", i);
        if (idp == std::string::npos) break;
        auto ob = txt.rfind('{', idp);
        auto cb = txt.find('}', idp);
        if (ob == std::string::npos || cb == std::string::npos) break;
        std::string obj = txt.substr(ob, cb - ob + 1);
        auto gx = [&](const std::string& k) {
            std::string p1 = "\"" + k + "\": \"", p2 = "\"" + k + "\":\"";
            auto pos = obj.find(p1);
            size_t len = p1.size();
            if (pos == std::string::npos) { pos = obj.find(p2); len = p2.size(); }
            if (pos == std::string::npos) return std::string();
            pos += len;
            auto e = obj.find('"', pos);
            return e == std::string::npos ? std::string() : obj.substr(pos, e - pos);
        };
        std::string id = gx("id");
        if (!id.empty()) {
            gMeshManifest[id] = {gx("source_type"), gx("source_file"), gx("blend"), gx("preview")};
        }
        i = cb + 1;
    }
}

static HBITMAP getMeshPreviewBmp(const std::string& id) {
    auto it = gMeshPreviewBmp.find(id);
    if (it != gMeshPreviewBmp.end()) return it->second;
    fs::path pp = gRoot / "cache" / "mesh_previews" / (id + ".png");
    auto mi = gMeshManifest.find(id);
    if (mi != gMeshManifest.end() && !mi->second.previewPath.empty())
        pp = gRoot / mi->second.previewPath;
    if (!fs::is_regular_file(pp)) { gMeshPreviewBmp[id] = nullptr; return nullptr; }
    RGBAImage img;
    if (!decodeImageWIC(pp, 512, img)) { gMeshPreviewBmp[id] = nullptr; return nullptr; }
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), img.w, -img.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp && bits) {
        auto* dst = static_cast<uint8_t*>(bits);
        for (int i = 0; i < img.w * img.h; i++) {
            dst[i * 4 + 0] = img.pixels[i * 4 + 2];
            dst[i * 4 + 1] = img.pixels[i * 4 + 1];
            dst[i * 4 + 2] = img.pixels[i * 4 + 0];
            dst[i * 4 + 3] = 255;
        }
        gMeshPreviewBmp[id] = bmp;
        return bmp;
    }
    gMeshPreviewBmp[id] = nullptr;
    return nullptr;
}

static bool hasMeshPreview(const std::string& id) {
    if (gMeshManifest.count(id)) return true;
    return fs::is_regular_file(gRoot / "cache" / "mesh_previews" / (id + ".png"));
}

// Thumbnail cache (256px HBITMAPs lazy-loaded on demand)
static std::unordered_map<std::string, HBITMAP> gThumbMap;

// Win32 handles & dynamic layout state
static HWND gMainWnd = nullptr, gGLWnd = nullptr, gSearchEdit = nullptr, gCatCombo = nullptr;
static HWND gShapeCombo = nullptr, gModeCombo = nullptr, gEnvCombo = nullptr, gStatusBar = nullptr;
static HWND gTipWnd = nullptr;
static RECT gMeshRect{780, 264, 1256, 442};
static std::string gFeedbackText = "Tipp: Doppelklick auf die 3D-Mesh-Vorschau öffnet sie groß. Maus über Buttons für Hinweise.";
static std::unordered_map<int, HWND> gBtnMap;
static std::string gPopupMatId;

static void addTooltip(HWND parent, HWND ctrl, const char* text) {
    if (!gTipWnd || !ctrl) return;
    TOOLINFOA ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd = parent;
    ti.uId = reinterpret_cast<UINT_PTR>(ctrl);
    ti.lpszText = const_cast<char*>(text);
    SendMessageA(gTipWnd, TTM_ADDTOOLA, 0, reinterpret_cast<LPARAM>(&ti));
}

static HFONT getUIFont(bool bold = false) {
    static HFONT reg = nullptr, bld = nullptr;
    if (!reg) {
        reg = CreateFontA(-19, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
        bld = CreateFontA(-19, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
    }
    return bold ? bld : reg;
}

static constexpr int kTopY = 12;
static constexpr int kTopH = 34;
static constexpr int kContentTop = 58;
static constexpr int kStatusH = 28;
static constexpr int kMetaH = 84;
static constexpr int kBtnH = 30;
static constexpr int kBtnStep = 34;
static constexpr int kBottomReserved = kMetaH + 5 * kBtnStep + kStatusH + 20;

struct MainLayout {
    int cw = 1440, ch = 860;
    int leftX = 12, leftW = 800;
    int rightX = 828, rightW = 596;
    int cols = 4, cardW = 190, cardH = 200, pitchX = 200, pitchY = 212;
    int availH = 440, metaY = 504, btnY = 594;
};

static MainLayout computeMainLayout(int cw, int ch) {
    MainLayout L;
    L.cw = std::max(900, cw);
    L.ch = std::max(640, ch);
    L.rightW = std::clamp(int(L.cw * 0.39), 496, 680);
    L.leftX = 12;
    L.leftW = std::max(380, L.cw - L.rightW - 40);
    L.rightX = L.leftX + L.leftW + 16;

    // Responsive material card grid filling the entire left column width
    int minCard = 176;
    L.cols = std::max(2, (L.leftW + 10) / (minCard + 10));
    L.pitchX = L.leftW / L.cols;
    L.cardW = std::max(140, L.pitchX - 10);
    L.cardH = 206;
    L.pitchY = L.cardH + 10;

    L.availH = std::max(220, L.ch - kContentTop - kBottomReserved);
    L.metaY = kContentTop + L.availH + 8;
    L.btnY = L.metaY + kMetaH + 8;
    return L;
}

static void layoutRightPanel(HWND wnd) {
    if (!gGLWnd) return;
    RECT rc{}; GetClientRect(wnd, &rc);
    MainLayout L = computeMainLayout(int(rc.right), int(rc.bottom));

    // Top bar - left filter controls scale smoothly with leftW
    int gap = 6;
    int btnAlphaW = 74, btnFavW = 104, btnRefW = 114, btnZipW = 106;
    int fixedLeft = btnAlphaW + btnFavW + btnRefW + btnZipW + 5 * gap;
    int remLeft = std::max(180, L.leftW - fixedLeft);
    int searchW = std::max(100, int(remLeft * 0.56));
    int catW = std::max(80, remLeft - searchW);
    int lx = L.leftX;
    if (gSearchEdit) MoveWindow(gSearchEdit, lx, kTopY, searchW, kTopH, TRUE);
    lx += searchW + gap;
    if (gCatCombo) MoveWindow(gCatCombo, lx, kTopY, catW, 300, TRUE);
    lx += catW + gap;
    auto mv = [&](int id, int x, int y, int w, int h) {
        auto it = gBtnMap.find(id);
        if (it != gBtnMap.end() && it->second) MoveWindow(it->second, x, y, w, h, TRUE);
    };
    mv(101 + 7, lx, kTopY, btnAlphaW, kTopH); lx += btnAlphaW + gap; // ID_BTN_ALPHA
    mv(101 + 8, lx, kTopY, btnFavW, kTopH);   lx += btnFavW + gap;   // ID_BTN_FAV_FLT
    mv(101 + 5, lx, kTopY, btnRefW, kTopH);   lx += btnRefW + gap;   // ID_BTN_REFRESH
    mv(101 + 6, lx, kTopY, btnZipW, kTopH);                          // ID_BTN_IMPORT

    // Top bar - right preview dropdowns fill rightW
    int rw3 = (L.rightW - 2 * gap) / 3;
    if (gShapeCombo) MoveWindow(gShapeCombo, L.rightX, kTopY, rw3, 260, TRUE);
    if (gModeCombo)  MoveWindow(gModeCombo, L.rightX + rw3 + gap, kTopY, rw3, 300, TRUE);
    if (gEnvCombo)   MoveWindow(gEnvCombo, L.rightX + 2 * (rw3 + gap), kTopY, L.rightW - 2 * (rw3 + gap), 200, TRUE);

    bool showMesh = (gSelectedIdx >= 0 && gSelectedIdx < int(gAllMats.size()) && hasMeshPreview(gAllMats[gSelectedIdx].id));
    if (showMesh) {
        int glH = L.availH / 2;
        int meshH = L.availH - glH - 8;
        MoveWindow(gGLWnd, L.rightX, kContentTop, L.rightW, glH, TRUE);
        gMeshRect = {L.rightX, kContentTop + glH + 8, L.rightX + L.rightW, kContentTop + glH + 8 + meshH};
    } else {
        MoveWindow(gGLWnd, L.rightX, kContentTop, L.rightW, L.availH, TRUE);
        gMeshRect = {0, 0, 0, 0};
    }

    int by = L.btnY;
    int bw3 = (L.rightW - 12) / 3;
    int bw4 = (L.rightW - 18) / 4;
    mv(109 + 1, L.rightX, by, bw3, kBtnH); // APPLY_SEL
    mv(109 + 2, L.rightX + bw3 + 6, by, bw3, kBtnH); // APPLY_OBJ
    mv(109 + 3, L.rightX + 2 * (bw3 + 6), by, L.rightW - 2 * (bw3 + 6), kBtnH); // OPEN_MESH_BLENDER
    mv(109 + 4, L.rightX, by + kBtnStep, bw3, kBtnH); // EXPORT_ASSET
    mv(109 + 5, L.rightX + bw3 + 6, by + kBtnStep, bw3, kBtnH); // EXPORT_LIB
    mv(109 + 6, L.rightX + 2 * (bw3 + 6), by + kBtnStep, L.rightW - 2 * (bw3 + 6), kBtnH); // EXPORT_ZIP
    mv(109 + 7, L.rightX, by + 2 * kBtnStep, bw4, kBtnH); // OPEN_DIR
    mv(109 + 8, L.rightX + bw4 + 6, by + 2 * kBtnStep, bw4, kBtnH); // SAVE_PNG
    mv(109 + 9, L.rightX + 2 * (bw4 + 6), by + 2 * kBtnStep, bw4, kBtnH); // COMPARE
    mv(109 + 10, L.rightX + 3 * (bw4 + 6), by + 2 * kBtnStep, L.rightW - 3 * (bw4 + 6), kBtnH); // VALIDATE
    mv(109 + 11, L.rightX, by + 3 * kBtnStep, bw4, kBtnH); // FAV_TOG
    mv(109 + 12, L.rightX + bw4 + 6, by + 3 * kBtnStep, bw4, kBtnH); // EXPORT_FBX
    mv(109 + 13, L.rightX + 2 * (bw4 + 6), by + 3 * kBtnStep, bw4, kBtnH); // EXPORT_GLB
    mv(109 + 14, L.rightX + 3 * (bw4 + 6), by + 3 * kBtnStep, L.rightW - 3 * (bw4 + 6), kBtnH); // EXPORT_OBJ
    mv(109 + 15, L.rightX, by + 4 * kBtnStep, bw4, kBtnH); // MESH_EDITOR
    mv(109 + 16, L.rightX + bw4 + 6, by + 4 * kBtnStep, bw4, kBtnH); // TEX_EDITOR
    mv(109 + 17, L.rightX + 2 * (bw4 + 6), by + 4 * kBtnStep, bw4, kBtnH); // MESH_ENGINE
    mv(109 + 18, L.rightX + 3 * (bw4 + 6), by + 4 * kBtnStep, L.rightW - 3 * (bw4 + 6), kBtnH); // FIT_STUDIO
    if (gStatusBar) MoveWindow(gStatusBar, 12, std::max(400, int(rc.bottom) - kStatusH - 4), std::max(400, int(rc.right) - 24), kStatusH, TRUE);
    InvalidateRect(wnd, nullptr, FALSE);
}

static fs::path resolveProjectRoot() {
    wchar_t buf[32768];
    GetModuleFileNameW(nullptr, buf, 32768);
    fs::path dir = fs::path(buf).parent_path();
    if (dir.filename() == "KR_BUILD") dir = dir.parent_path();
    if (fs::is_directory(dir / "Materials")) return dir;
    if (fs::is_directory(L"H:\\KR_Flugstudio\\KR_Material_Viewer\\Materials"))
        return L"H:\\KR_Flugstudio\\KR_Material_Viewer";
    return fs::current_path();
}

static std::string gLastDirSig;

static std::string computeMaterialsSignature(const fs::path& matDir) {
    if (!fs::is_directory(matDir)) return "";
    std::vector<std::string> items;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(matDir, ec)) {
        if (!entry.is_directory(ec)) continue;
        std::string name = entry.path().filename().string();
        size_t fcnt = 0;
        long long latest = 0;
        for (const auto& fe : fs::directory_iterator(entry.path(), ec)) {
            if (!fe.is_regular_file(ec)) continue;
            fcnt++;
            auto ft = fe.last_write_time(ec).time_since_epoch().count();
            if (ft > latest) latest = static_cast<long long>(ft);
        }
        items.push_back(name + ":" + std::to_string(fcnt) + ":" + std::to_string(latest));
    }
    std::sort(items.begin(), items.end());
    std::string sig;
    for (const auto& s : items) { sig += s; sig.push_back(';'); }
    return sig;
}

static void pruneStaleCaches() {
    std::unordered_map<std::string, bool> alive;
    for (const auto& m : gAllMats) alive[m.id] = true;
    for (auto it = gThumbMap.begin(); it != gThumbMap.end(); ) {
        if (!alive.count(it->first)) {
            if (it->second) DeleteObject(it->second);
            it = gThumbMap.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = gMeshPreviewBmp.begin(); it != gMeshPreviewBmp.end(); ) {
        if (!alive.count(it->first)) {
            if (it->second) DeleteObject(it->second);
            it = gMeshPreviewBmp.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = gLRU.begin(); it != gLRU.end(); ) {
        if (!alive.count(it->first)) {
            gEstGPUBytes -= std::min(gEstGPUBytes, it->second.estBytes);
            freeGPUTexSet(it->second);
            gLRUMap.erase(it->first);
            it = gLRU.erase(it);
        } else {
            ++it;
        }
    }
}

static bool syncWithDiskIfNeeded(bool force = false) {
    if (!gCore.dll) return false;
    fs::path matDir = gRoot / "Materials";
    std::string sig = computeMaterialsSignature(matDir);
    bool dbMissing = !fs::exists(gDbPath);
    if (!force && !dbMissing && !gLastDirSig.empty() && sig == gLastDirSig) return false;
    char* out = nullptr;
    gCore.scanLib(matDir.string().c_str(), gDbPath.string().c_str(), &out);
    if (out) gCore.freeStr(out);
    gLastDirSig = sig;
    return true;
}

static void reloadMaterials(bool syncDisk = false) {
    if (!gCore.dll) return;
    if (syncDisk || !fs::exists(gDbPath)) {
        syncWithDiskIfNeeded(true);
    }
    char* dbJson = nullptr;
    if (gCore.loadDb(gDbPath.string().c_str(), &dbJson) == 0 && dbJson) {
        gAllMats = parseMaterialsFromJson(dbJson);
        gCore.freeStr(dbJson);
    }
    pruneStaleCaches();
    gFiltered.clear();
    std::string qlow = gSearchText;
    std::transform(qlow.begin(), qlow.end(), qlow.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    for (int i = 0; i < int(gAllMats.size()); i++) {
        const auto& m = gAllMats[i];
        if (!gCatFilter.empty() && gCatFilter != "Alle" && m.category != gCatFilter) continue;
        if (gShowAlphaOnly && !m.hasAlpha) continue;
        if (gShowFavOnly && !m.favorite) continue;
        if (!qlow.empty()) {
            std::string hay = m.id + " " + m.displayName + " " + m.category + " " + m.folder;
            std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            if (hay.find(qlow) == std::string::npos) continue;
        }
        gFiltered.push_back(i);
    }
    if (gFiltered.empty()) gSelectedIdx = -1;
    else if (gSelectedIdx < 0 || gSelectedIdx >= int(gAllMats.size())) gSelectedIdx = gFiltered[0];
}

static GPUTexSet* getOrLoadGPUTex(const MatEntry& m, int maxDim = 1024) {
    auto it = gLRUMap.find(m.id);
    if (it != gLRUMap.end()) {
        gLRU.splice(gLRU.begin(), gLRU, it->second);
        return &it->second->second;
    }
    while (gLRU.size() >= kMaxLRU) {
        auto& last = gLRU.back();
        gEstGPUBytes -= std::min(gEstGPUBytes, last.second.estBytes);
        freeGPUTexSet(last.second);
        gLRUMap.erase(last.first);
        gLRU.pop_back();
    }
    GPUTexSet set;
    fs::path mdir = gRoot / m.relPath;
    auto loadSlot = [&](std::initializer_list<const char*> keys, GLuint& target) {
        for (const char* k : keys) {
            auto f = m.channels.find(k);
            if (f == m.channels.end()) continue;
            RGBAImage img;
            if (decodeImageWIC(mdir / f->second, maxDim, img)) {
                target = uploadTex(img);
                set.estBytes += size_t(img.w) * size_t(img.h) * 4;
                return std::string(k);
            }
        }
        return std::string();
    };
    loadSlot({"BaseColor", "Albedo", "Diffuse"}, set.baseColor);
    std::string nk = loadSlot({"Normal_OpenGL", "Normal_DirectX"}, set.normal);
    set.normalIsDX = (nk == "Normal_DirectX");
    std::string rk = loadSlot({"Roughness", "Glossiness"}, set.roughness);
    set.roughIsGloss = (rk == "Glossiness");
    loadSlot({"Metallic"}, set.metallic);
    loadSlot({"AmbientOcclusion"}, set.ao);
    loadSlot({"Height", "Displacement"}, set.height);
    std::string ak = loadSlot({"Alpha", "Billboard_Opacity"}, set.alpha);
    set.hasAlpha = !ak.empty();

    gEstGPUBytes += set.estBytes;
    gLRU.push_front({m.id, set});
    gLRUMap[m.id] = gLRU.begin();
    return &gLRU.front().second;
}

static GLuint compileShader(GLenum type, const char* src) {
    GLuint s = pCreateShader(type);
    pShaderSource(s, 1, &src, nullptr);
    pCompileShader(s);
    GLint ok = 0;
    pGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { pDeleteShader(s); return 0; }
    return s;
}

static void initGL(HWND wnd) {
    HDC dc = GetDC(wnd);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd); pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32; pfd.cDepthBits = 24;
    int pf = ChoosePixelFormat(dc, &pfd);
    if (pf) {
        SetPixelFormat(dc, pf, &pfd);
        gGL = wglCreateContext(dc);
        if (gGL && wglMakeCurrent(dc, gGL)) {
            if (loadGLExtensions()) {
                GLuint vs = compileShader(GL_VERTEX_SHADER, kPBR_VS);
                GLuint fs = compileShader(GL_FRAGMENT_SHADER, kPBR_FS);
                gProg = pCreateProgram();
                pAttachShader(gProg, vs);
                pAttachShader(gProg, fs);
                pLinkProgram(gProg);
                pDeleteShader(vs);
                pDeleteShader(fs);
            }
            gDefBC  = makeSolidTex(190, 190, 190, 255);
            gDefNrm = makeSolidTex(128, 128, 255, 255);
            gDefRgh = makeSolidTex(170, 170, 170, 255);
            gDefMet = makeSolidTex(0, 0, 0, 255);
            gDefAO  = makeSolidTex(255, 255, 255, 255);
            gDefHt  = makeSolidTex(128, 128, 128, 255);
            gDefAl  = makeSolidTex(255, 255, 255, 255);
        }
    }
    ReleaseDC(wnd, dc);
}

static void drawPBRQuad(int x, int y, int w, int h, const MatEntry& m) {
    if (!gProg || w <= 0 || h <= 0) return;
    glViewport(x, y, w, h);
    auto* tex = getOrLoadGPUTex(m, 1024);
    pUseProgram(gProg);
    auto bindSlot = [&](int unit, const char* uName, GLuint id, GLuint def) {
        pActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(GL_TEXTURE_2D, id ? id : def);
        pUniform1i(pGetUniformLocation(gProg, uName), unit);
    };
    bindSlot(0, "uBaseColor", tex->baseColor, gDefBC);
    bindSlot(1, "uNormal",    tex->normal,    gDefNrm);
    bindSlot(2, "uRoughness", tex->roughness, gDefRgh);
    bindSlot(3, "uMetallic",  tex->metallic,  gDefMet);
    bindSlot(4, "uAO",        tex->ao,        gDefAO);
    bindSlot(5, "uHeight",    tex->height,    gDefHt);
    bindSlot(6, "uAlpha",     tex->alpha,     gDefAl);

    pUniform1i(pGetUniformLocation(gProg, "uMode"), gMode);
    pUniform1i(pGetUniformLocation(gProg, "uShape"), gShape);
    pUniform1i(pGetUniformLocation(gProg, "uEnvPreset"), gEnvPreset);
    pUniform1i(pGetUniformLocation(gProg, "uNormalIsDX"), tex->normalIsDX ? 1 : 0);
    pUniform1i(pGetUniformLocation(gProg, "uRoughIsGloss"), tex->roughIsGloss ? 1 : 0);
    pUniform1i(pGetUniformLocation(gProg, "uHasAlpha"), tex->hasAlpha ? 1 : 0);
    pUniform1f(pGetUniformLocation(gProg, "uYaw"), gYaw);
    pUniform1f(pGetUniformLocation(gProg, "uPitch"), gPitch);
    pUniform1f(pGetUniformLocation(gProg, "uZoom"), gZoom);
    pUniform1f(pGetUniformLocation(gProg, "uRepeat"), gRepeat);
    pUniform1f(pGetUniformLocation(gProg, "uNormalStr"), gNormalStr);
    pUniform1f(pGetUniformLocation(gProg, "uBumpStr"), gBumpStr);
    pUniform1f(pGetUniformLocation(gProg, "uDispStr"), gDispStr);
    pUniform1f(pGetUniformLocation(gProg, "uLightAngle"), gLightAngle);
    pUniform1f(pGetUniformLocation(gProg, "uExposure"), gExposure);
    pUniform1f(pGetUniformLocation(gProg, "uAspect"), float(w) / float(std::max(1, h)));

    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(-1, -1);
    glTexCoord2f(1, 0); glVertex2f( 1, -1);
    glTexCoord2f(1, 1); glVertex2f( 1,  1);
    glTexCoord2f(0, 1); glVertex2f(-1,  1);
    glEnd();
}

static void renderGLViewport(HWND wnd, const fs::path* savePng = nullptr) {
    if (!gGL) return;
    HDC dc = GetDC(wnd);
    wglMakeCurrent(dc, gGL);
    RECT r{}; GetClientRect(wnd, &r);
    int w = r.right, h = r.bottom;
    glClearColor(0.09f, 0.11f, 0.14f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!gAllMats.empty() && gSelectedIdx >= 0 && gSelectedIdx < int(gAllMats.size())) {
        if (gCompareMode && gCompareIdx >= 0 && gCompareIdx < int(gAllMats.size())) {
            drawPBRQuad(0, 0, w / 2, h, gAllMats[gSelectedIdx]);
            drawPBRQuad(w / 2, 0, w - w / 2, h, gAllMats[gCompareIdx]);
        } else {
            drawPBRQuad(0, 0, w, h, gAllMats[gSelectedIdx]);
        }
    }
    if (savePng && w > 0 && h > 0) {
        glFinish();
        std::vector<uint8_t> px(size_t(w) * size_t(h) * 4);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        savePngWIC(*savePng, w, h, px.data(), true);
    }
    SwapBuffers(dc);
    ReleaseDC(wnd, dc);
}

static HBITMAP getThumb(const MatEntry& m) {
    auto it = gThumbMap.find(m.id);
    if (it != gThumbMap.end()) return it->second;
    // Try basecolor/albedo/diffuse thumbnail
    fs::path mdir = gRoot / m.relPath;
    for (const char* k : {"BaseColor", "Albedo", "Diffuse"}) {
        auto cf = m.channels.find(k);
        if (cf == m.channels.end()) continue;
        RGBAImage img;
        if (decodeImageWIC(mdir / cf->second, 160, img)) {
            BITMAPINFO bi{};
            bi.bmiHeader = {sizeof(BITMAPINFOHEADER), img.w, -img.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
            void* bits = nullptr;
            HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bmp && bits) {
                auto* dst = static_cast<uint8_t*>(bits);
                for (int i = 0; i < img.w * img.h; i++) {
                    dst[i * 4 + 0] = img.pixels[i * 4 + 2];
                    dst[i * 4 + 1] = img.pixels[i * 4 + 1];
                    dst[i * 4 + 2] = img.pixels[i * 4 + 0];
                    dst[i * 4 + 3] = 255;
                }
                gThumbMap[m.id] = bmp;
                return bmp;
            }
        }
    }
    gThumbMap[m.id] = nullptr;
    return nullptr;
}

static std::pair<DWORD, std::string> runCLICapture(const std::string& args) {
    std::string cmd = "\"" + (gRoot / "KR_BUILD" / "kr-material.exe").string() + "\" " + args;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rPipe = nullptr, wPipe = nullptr;
    if (!CreatePipe(&rPipe, &wPipe, &sa, 0)) return {1, "Pipe-Fehler"};
    SetHandleInformation(rPipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si{}; si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wPipe;
    si.hStdError = wPipe;
    PROCESS_INFORMATION pi{};
    DWORD exitCode = 1;
    std::string output;
    if (CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(wPipe);
        char buf[1024];
        DWORD nRead = 0;
        while (ReadFile(rPipe, buf, sizeof(buf) - 1, &nRead, nullptr) && nRead > 0) {
            buf[nRead] = '\0';
            output += buf;
        }
        WaitForSingleObject(pi.hProcess, 60000);
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    } else {
        CloseHandle(wPipe);
        output = "kr-material.exe konnte nicht gestartet werden";
    }
    CloseHandle(rPipe);
    // Clean single-line feedback
    for (char& ch : output) if (ch == '\r' || ch == '\n') ch = ' ';
    if (output.size() > 140) output = output.substr(0, 137) + "...";
    return {exitCode, output};
}

#include "kr_mesh_editor.hpp"
#include "kr_texture_editor.hpp"
#include "kr_mesh_engine.hpp"
#include "kr_fit_studio.hpp"

static void openTexEditorForMat(HWND owner, const std::string& matId, const fs::path& optObj = {}) {
    auto cb = [](const std::string& mid, const fs::path& edDir) {
        if (KREditors::gME.wnd && KREditors::gME.mesh.matId == mid) {
            KREditors::gME.mesh.texDirOverride = edDir;
            KREditors::meUploadTexture(edDir);
            KREditors::meRender();
            KREditors::meSetStatus("Texturen aus Textur-Editor live neu geladen: " + edDir.filename().string());
        }
    };
    for (const auto& m : gAllMats) {
        if (m.id == matId || m.folder == matId) {
            KREditors::openTextureEditor(owner, gRoot, m, runCLICapture, cb, optObj);
            return;
        }
    }
    // Fallback for Garment / Viking / Procedural meshes not in gAllMats!
    fs::path td = (!KREditors::gME.mesh.texDirOverride.empty() && fs::is_directory(KREditors::gME.mesh.texDirOverride))
                  ? KREditors::gME.mesh.texDirOverride
                  : KREditors::gME.mesh.sourceObjDir;
    if (fs::is_directory(td)) {
        MatEntry tmp;
        tmp.id = matId; tmp.folder = matId; tmp.displayName = matId; tmp.category = "Engine";
        tmp.relPath = "";
        auto pick = [&](const char* key, std::initializer_list<const char*> patterns) {
            for (const auto& e : fs::directory_iterator(td)) {
                if (!e.is_regular_file()) continue;
                std::string fn = e.path().filename().string();
                std::string lo = fn;
                std::transform(lo.begin(), lo.end(), lo.begin(), [](unsigned char c){ return char(std::tolower(c)); });
                if (!(lo.ends_with(".png") || lo.ends_with(".jpg") || lo.ends_with(".jpeg"))) continue;
                for (const char* pat : patterns) {
                    if (lo.find(pat) != std::string::npos) {
                        tmp.channels[key] = e.path().string();
                        return;
                    }
                }
            }
        };
        pick("BaseColor", {"basecolor_rgba", "basecolor", "albedo", "diffuse"});
        pick("Normal_OpenGL", {"normal"});
        pick("Roughness", {"roughness"});
        pick("Height", {"height", "bump"});
        pick("AmbientOcclusion", {"ao", "ambientocclusion"});
        pick("Alpha", {"opacity", "alpha"});
        if (!tmp.channels.empty()) {
            // Use absolute-path base so openTextureEditor resolves mdir / it->second cleanly
            for (auto& kv : tmp.channels) kv.second = fs::path(kv.second).filename().string();
            KREditors::openTextureEditor(owner, td, tmp, runCLICapture, cb, optObj);
            KREditors::gTE.rootDir = gRoot; // ensure saved edited_materials go to V_2/test_output!
            return;
        }
    }
    MessageBoxA(owner, ("Keine Textur für '" + matId + "' gefunden.").c_str(), "KR Textur-Editor", MB_ICONINFORMATION);
}

static void openMeshEditorForMat(HWND owner, const std::string& matId, const fs::path& texDir = {}, const fs::path& objOverride = {}, const std::string& engineKey = "") {
    KREditors::gME.dbMats.clear();
    for (const auto& m : gAllMats) {
        std::string lbl = m.displayName + "  [" + m.category + " | " + std::to_string(m.maxW) + "px]";
        KREditors::gME.dbMats.push_back({m.id, lbl, gRoot / m.relPath});
    }
    KREditors::gME.onApplyBackCb = [](const std::string& key, const std::string& texMatId, const KREditors::EditableMesh& edited, const fs::path& texDirBack) {
        if (!KREditors::gENG.wnd || !IsWindow(KREditors::gENG.wnd)) return;
        KREditors::SavedMeshOverride ov;
        ov.texMatId = texMatId;
        ov.texDir = texDirBack;
        ov.hasCustomMesh = true;
        ov.mesh = edited;
        KREditors::gENG.savedOverrides[key] = ov;

        // Only update live viewport if that exact mesh is currently selected in Mesh-Engine!
        if (KREditors::gENG.currentItemKey == key) {
            KREditors::gENG.mesh = edited;
            KREditors::gENG.mesh.computeBounds(KREditors::gENG.mesh.displayVerts);
            KREditors::gENG.mesh.recomputeNormalsAndBuffers();
            if (!texMatId.empty()) KREditors::gENG.activeMatId = texMatId;
            if (!texDirBack.empty() && fs::is_directory(texDirBack)) {
                KREditors::gENG.activeMatTexDir = texDirBack;
                KREditors::gENG.mesh.texDirOverride = texDirBack;
            }
            fs::path syncObj = gRoot / "cache" / "editor_obj" / "engine_mesh_synced.obj";
            KREditors::gENG.mesh.saveOBJ(syncObj, KREditors::gENG.activeMatTexDir);
            KREditors::gENG.lastGeneratedObj = syncObj;
            KREditors::engUploadTexture(KREditors::gENG.activeMatTexDir);
            KREditors::engSetStatus("Gespeichert für '" + key + "': " + KREditors::gENG.activeMatId +
                                    " | Tex: " + KREditors::gENG.mesh.loadedTexName);
            KREditors::engRender();
        }
    };
    KREditors::openMeshEditor(owner, gRoot, matId, runCLICapture,
        [owner](const std::string& mid, const fs::path&) {
            fs::path tmpObj = gRoot / "cache" / "editor_obj" / (mid + "_deformed_tmp.obj");
            KREditors::gME.mesh.saveOBJ(tmpObj, KREditors::gME.mesh.texDirOverride);
            openTexEditorForMat(owner, mid, tmpObj);
        }, texDir, objOverride, engineKey);
}

static void openFitStudioForApp(HWND owner) {
    KREditors::openFitStudio(owner, gRoot, runCLICapture,
        [owner](const fs::path& objP, const std::string& mid) {
            openMeshEditorForMat(owner, mid, objP.parent_path(), objP);
        });
}

static void openMeshEngineForMat(HWND owner, const std::string& matId) {
    fs::path mdir;
    for (const auto& m : gAllMats) if (m.id == matId || m.folder == matId) { mdir = gRoot / m.relPath; break; }
    KREditors::openMeshEngine(owner, gRoot, matId, mdir, runCLICapture,
        [owner](const fs::path& objP, const std::string& mid, const std::string& engKey, const fs::path& td) {
            openMeshEditorForMat(owner, mid, td, objP, engKey);
        });
}

static void updateStatusBar() {
    if (!gStatusBar) return;
    PROCESS_MEMORY_COUNTERS pmc{};
    GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
    double ramMB = double(pmc.WorkingSetSize) / 1048576.0;
    double gpuEstMB = double(gEstGPUBytes) / 1048576.0;
    std::ostringstream ss;
    ss.precision(1);
    ss << std::fixed << "Materialien: " << gFiltered.size() << " / " << gAllMats.size()
       << "   |   RAM: " << ramMB << " MiB"
       << "   |   GPU-Texturcache (geschätzt): " << gpuEstMB << " MiB"
       << "   |   Aktive GPU-Sets: " << gLRU.size() << "/" << kMaxLRU
       << "   |   Thumbs: " << gThumbMap.size();
    SetWindowTextA(gStatusBar, ss.str().c_str());
}

enum CtrlID {
    ID_SEARCH = 101, ID_CAT, ID_SHAPE, ID_MODE, ID_ENV,
    ID_BTN_REFRESH, ID_BTN_IMPORT, ID_BTN_ALPHA, ID_BTN_FAV_FLT,
    ID_BTN_APPLY_SEL, ID_BTN_APPLY_OBJ, ID_BTN_OPEN_MESH_BLENDER,
    ID_BTN_EXPORT_ASSET, ID_BTN_EXPORT_LIB, ID_BTN_EXPORT_ZIP,
    ID_BTN_OPEN_DIR, ID_BTN_SAVE_PNG, ID_BTN_COMPARE, ID_BTN_VALIDATE, ID_BTN_FAV_TOG,
    ID_BTN_EXPORT_FBX, ID_BTN_EXPORT_GLB, ID_BTN_EXPORT_OBJ,
    ID_BTN_MESH_EDITOR, ID_BTN_TEX_EDITOR, ID_BTN_MESH_ENGINE, ID_BTN_FIT_STUDIO
};

static void layoutMeshPopup(HWND wnd) {
    RECT rc{}; GetClientRect(wnd, &rc);
    int cw = std::max(600, int(rc.right)), ch = std::max(300, int(rc.bottom));
    int by = ch - 46, bw = (cw - 32 - 5 * 8) / 6;
    for (int i = 0; i < 6; i++) {
        if (HWND h = GetDlgItem(wnd, 9001 + i))
            MoveWindow(h, 16 + i * (bw + 8), by, (i == 5) ? (cw - 16 - (16 + i * (bw + 8))) : bw, 34, TRUE);
    }
}

static LRESULT CALLBACK meshPopupProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        layoutMeshPopup(wnd);
        InvalidateRect(wnd, nullptr, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) DestroyWindow(wnd);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) >= 9001 && LOWORD(wp) <= 9006 && !gPopupMatId.empty()) {
            int cid = LOWORD(wp);
            if (cid == 9001) {
                fs::path bp = gRoot / "assets" / "preview_meshes" / (gPopupMatId + ".blend");
                if (fs::is_regular_file(bp)) {
                    ShellExecuteW(nullptr, L"open", L"H:\\Blender\\blender.exe", (L"\"" + bp.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
                }
            } else if (cid == 9005) {
                openMeshEditorForMat(wnd, gPopupMatId);
            } else if (cid == 9006) {
                openTexEditorForMat(wnd, gPopupMatId);
            } else {
                const char* fmt = (cid == 9002) ? "fbx" : ((cid == 9003) ? "glb" : "obj");
                fs::path od = gRoot / "test_output" / "mesh_exports";
                auto [ec, msg] = runCLICapture(std::string("blender export-mesh ") + gPopupMatId + " --format " + fmt + " --output \"" + od.string() + "\"");
                gFeedbackText = (ec == 0 ? std::string("OK ") + fmt + ": " : "Fehler Export: ") + msg;
                MessageBoxA(wnd, gFeedbackText.c_str(), "3D-Mesh Export", ec == 0 ? MB_ICONINFORMATION : MB_ICONERROR);
            }
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC scr = BeginPaint(wnd, &ps);
        RECT rc{}; GetClientRect(wnd, &rc);
        HBRUSH bg = CreateSolidBrush(RGB(16, 20, 26));
        FillRect(scr, &rc, bg); DeleteObject(bg);
        HBITMAP bmp = getMeshPreviewBmp(gPopupMatId);
        if (bmp) {
            HDC mdc = CreateCompatibleDC(scr);
            SelectObject(mdc, bmp);
            BITMAP bm{}; GetObject(bmp, sizeof(bm), &bm);
            int pw = int(rc.right) - 24, ph = int(rc.bottom) - 64;
            double sc = std::min(double(pw) / std::max(1, int(bm.bmWidth)), double(ph) / std::max(1, int(bm.bmHeight)));
            int dw = int(bm.bmWidth * sc), dh = int(bm.bmHeight * sc);
            int dx = 12 + (pw - dw) / 2, dy = 12 + (ph - dh) / 2;
            SetStretchBltMode(scr, HALFTONE);
            SetBrushOrgEx(scr, 0, 0, nullptr);
            StretchBlt(scr, dx, dy, dw, dh, mdc, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
            DeleteDC(mdc);
        }
        EndPaint(wnd, &ps);
        return 0;
    }
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

static void openMeshPopup(HWND owner, const std::string& matId) {
    if (!hasMeshPreview(matId)) return;
    gPopupMatId = matId;
    static bool reg = false;
    if (!reg) {
        WNDCLASSA pwc{}; pwc.lpfnWndProc = meshPopupProc; pwc.lpszClassName = "KRMeshPopup";
        pwc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassA(&pwc); reg = true;
    }
    std::string title = "3D-Mesh Grossansicht: " + matId;
    auto mit = gMeshManifest.find(matId);
    if (mit != gMeshManifest.end()) title += "  (" + mit->second.sourceFile + ")";
    HWND pop = CreateWindowA("KRMeshPopup", title.c_str(), WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             CW_USEDEFAULT, CW_USEDEFAULT, 960, 640, owner, nullptr, nullptr, nullptr);
    HWND ob = CreateWindowA("BUTTON", "In Blender", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            16, 560, 150, 34, pop, reinterpret_cast<HMENU>(9001), nullptr, nullptr);
    HWND bf = CreateWindowA("BUTTON", "FBX+Tex", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            174, 560, 100, 34, pop, reinterpret_cast<HMENU>(9002), nullptr, nullptr);
    HWND bg = CreateWindowA("BUTTON", "GLB+Tex", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            282, 560, 100, 34, pop, reinterpret_cast<HMENU>(9003), nullptr, nullptr);
    HWND bo = CreateWindowA("BUTTON", "OBJ+Tex", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            390, 560, 100, 34, pop, reinterpret_cast<HMENU>(9004), nullptr, nullptr);
    HWND bme = CreateWindowA("BUTTON", "Mesh-Editor", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                             506, 560, 130, 34, pop, reinterpret_cast<HMENU>(9005), nullptr, nullptr);
    HWND bte = CreateWindowA("BUTTON", "Textur-Editor", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                             644, 560, 130, 34, pop, reinterpret_cast<HMENU>(9006), nullptr, nullptr);
    auto pf = reinterpret_cast<WPARAM>(getUIFont());
    for (HWND h : {ob, bf, bg, bo, bme, bte}) SendMessageA(h, WM_SETFONT, pf, TRUE);
    layoutMeshPopup(pop);
}

static LRESULT CALLBACK glWndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    static bool dragging = false;
    static int lx = 0, ly = 0;
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps; BeginPaint(wnd, &ps);
        renderGLViewport(wnd);
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: dragging = true; lx = LOWORD(lp); ly = HIWORD(lp); SetCapture(wnd); return 0;
    case WM_LBUTTONUP: dragging = false; ReleaseCapture(); return 0;
    case WM_MOUSEMOVE:
        if (dragging) {
            int x = LOWORD(lp), y = HIWORD(lp);
            gYaw += (x - lx) * 0.01f;
            gPitch = std::clamp(gPitch + (y - ly) * 0.01f, -1.2f, 1.2f);
            lx = x; ly = y;
            renderGLViewport(wnd);
        }
        return 0;
    case WM_MOUSEWHEEL:
        gZoom = std::clamp(gZoom * (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1.12f : 0.89f), 0.35f, 4.0f);
        renderGLViewport(wnd);
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

static LRESULT CALLBACK mainWndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        auto fnt = getUIFont();
        gTipWnd = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                                  CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, wnd, nullptr, nullptr, nullptr);
        SendMessageA(gTipWnd, TTM_SETMAXTIPWIDTH, 0, 340);
        auto mkBtn = [&](const char* txt, int x, int y, int w, int h, int id, const char* tip) {
            HWND b = CreateWindowA("BUTTON", txt, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, x, y, w, h, wnd,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            SendMessageA(b, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
            gBtnMap[id] = b;
            addTooltip(wnd, b, tip);
            return b;
        };
        gSearchEdit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 12, 12, 195, 26, wnd, reinterpret_cast<HMENU>(ID_SEARCH), nullptr, nullptr);
        SendMessageA(gSearchEdit, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        addTooltip(wnd, gSearchEdit, "Materialname, Kategorie oder ID suchen");
        gCatCombo   = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 214, 12, 130, 260, wnd, reinterpret_cast<HMENU>(ID_CAT), nullptr, nullptr);
        SendMessageA(gCatCombo, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        for (const char* c : {"Alle", "Naturstein", "Fels", "Baumrinde", "Gras", "Moos", "Blätter", "Baumkronen", "Gefieder", "Waldboden", "Erde", "Unbekannt"})
            SendMessageA(gCatCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(c));
        SendMessageA(gCatCombo, CB_SETCURSEL, 0, 0);

        mkBtn("Alpha", 352, 12, 74, 34, ID_BTN_ALPHA, "Nur Materialien mit Alpha/Transparenz anzeigen");
        mkBtn("Favoriten", 420, 12, 104, 34, ID_BTN_FAV_FLT, "Nur als Favorit markierte Materialien anzeigen");
        mkBtn("Neu scannen", 512, 12, 114, 34, ID_BTN_REFRESH, "Materials-Ordner sofort neu einlesen und entfernte löschen");
        mkBtn("ZIP Import", 636, 12, 106, 34, ID_BTN_IMPORT, "Material-ZIP-Archiv in Materials-Ordner importieren");

        gShapeCombo = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 780, 12, 140, 220, wnd, reinterpret_cast<HMENU>(ID_SHAPE), nullptr, nullptr);
        SendMessageA(gShapeCombo, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        for (const char* s : {"Kugel", "Würfel", "Zylinder", "Ebene", "Displacement", "Testobjekt"})
            SendMessageA(gShapeCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
        SendMessageA(gShapeCombo, CB_SETCURSEL, 0, 0);

        gModeCombo = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 928, 12, 150, 260, wnd, reinterpret_cast<HMENU>(ID_MODE), nullptr, nullptr);
        SendMessageA(gModeCombo, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        for (const char* s : {"PBR Vorschau", "BaseColor", "Normal", "Roughness", "Metallic", "AO", "Height", "Alpha"})
            SendMessageA(gModeCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
        SendMessageA(gModeCombo, CB_SETCURSEL, 0, 0);

        gEnvCombo = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 1086, 12, 130, 160, wnd, reinterpret_cast<HMENU>(ID_ENV), nullptr, nullptr);
        SendMessageA(gEnvCombo, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        for (const char* s : {"Studio", "Tageslicht", "Dunkel"})
            SendMessageA(gEnvCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
        SendMessageA(gEnvCombo, CB_SETCURSEL, 0, 0);

        // OpenGL Viewport Child
        WNDCLASSA gwc{}; gwc.lpfnWndProc = glWndProc; gwc.lpszClassName = "KRMatGL"; gwc.style = CS_OWNDC;
        gwc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassA(&gwc);
        gGLWnd = CreateWindowA("KRMatGL", "", WS_CHILD | WS_VISIBLE, 780, 52, 476, 206, wnd, nullptr, nullptr, nullptr);
        initGL(gGLWnd);

        // Action Buttons with tooltips & feedback!
        int bx = 780, by = 520;
        mkBtn("Blender: Ausw.", bx, by, 152, 30, ID_BTN_APPLY_SEL, "Material über aktive KR Material Bridge auf ausgewählte Blender-Meshes anwenden");
        mkBtn("Blender: Obj.", bx + 158, by, 152, 30, ID_BTN_APPLY_OBJ, "Material auf benanntes Blender-Objekt anwenden");
        mkBtn("In Blender", bx + 316, by, 152, 30, ID_BTN_OPEN_MESH_BLENDER, "Zugehörige .blend- oder .fbx-Datei direkt in Blender öffnen");
        mkBtn("Asset Export", bx, by + 34, 152, 30, ID_BTN_EXPORT_ASSET, "Material als eigenständige Blender-Asset-.blend exportieren");
        mkBtn("BLEND-Bib.", bx + 158, by + 34, 152, 30, ID_BTN_EXPORT_LIB, "Alle Materialien als portable BLEND-Bibliothek exportieren");
        mkBtn("ZIP Export", bx + 316, by + 34, 152, 30, ID_BTN_EXPORT_ZIP, "Aktuelles Materialpaket als ZIP archivieren");
        mkBtn("Ordner", bx, by + 68, 114, 30, ID_BTN_OPEN_DIR, "Originalen Materialordner im Windows Explorer öffnen");
        mkBtn("PNG", bx + 118, by + 68, 114, 30, ID_BTN_SAVE_PNG, "Aktuelle 3D-PBR-Vorschau als PNG in test_output speichern");
        mkBtn("Vergleich", bx + 236, by + 68, 114, 30, ID_BTN_COMPARE, "Zwei Materialien nebeneinander in der 3D-Vorschau vergleichen");
        mkBtn("Prüfen", bx + 354, by + 68, 114, 30, ID_BTN_VALIDATE, "Material auf fehlende Kanäle und Auflösungsfehler prüfen");
        mkBtn("Favorit", bx, by + 102, 114, 30, ID_BTN_FAV_TOG, "Favoritenstatus dieses Materials in der Datenbank umschalten");
        mkBtn("FBX+Tex", bx + 118, by + 102, 114, 30, ID_BTN_EXPORT_FBX, "3D-Mesh mit eingebetteten Texturen als .fbx exportieren");
        mkBtn("GLB+Tex", bx + 236, by + 102, 114, 30, ID_BTN_EXPORT_GLB, "3D-Mesh mit eingebetteten PBR-Texturen als .glb exportieren");
        mkBtn("OBJ+Tex", bx + 354, by + 102, 114, 30, ID_BTN_EXPORT_OBJ, "3D-Mesh mit .mtl und kopierten Texturen als .obj exportieren");
        mkBtn("Mesh-Editor", bx, by + 136, 114, 30, ID_BTN_MESH_EDITOR, "Nativen 3D-Mesh-Editor öffnen: Mesh mit Textur verformen und als FBX/GLB/OBJ speichern");
        mkBtn("Textur-Editor", bx + 118, by + 136, 114, 30, ID_BTN_TEX_EDITOR, "Haupttextur bearbeiten, alle zugehörigen Maps automatisch anpassen und als FBX/GLB/OBJ speichern");
        mkBtn("Mesh-Engine", bx + 236, by + 136, 114, 30, ID_BTN_MESH_ENGINE, "Eigene prozedurale Mesh-Engine + KR-Garment-Studio (300) + KR-Garment-Studio-objekts (100)");
        mkBtn("Fit / Rig", bx + 354, by + 136, 114, 30, ID_BTN_FIT_STUDIO, "Universelle Fit- & Rig-Engine: Surface Fit, Contact Fit, Physikalische Anpassung, Rig Transfer");

        gStatusBar = CreateWindowA("STATIC", "Bereit", WS_CHILD | WS_VISIBLE | SS_LEFT, 12, 650, 1250, 20, wnd, nullptr, nullptr, nullptr);
        SendMessageA(gStatusBar, WM_SETFONT, reinterpret_cast<WPARAM>(fnt), TRUE);
        layoutRightPanel(wnd);
        SetTimer(wnd, 1, 33, nullptr);
        return 0;
    }
    case WM_SIZE: {
        layoutRightPanel(wnd);
        return 0;
    }
    case WM_TIMER: {
        static int tickCount = 0;
        if (++tickCount >= 60) { // auto-detect added/removed Materials every ~2s
            tickCount = 0;
            if (syncWithDiskIfNeeded(false)) {
                reloadMaterials(false);
                loadMeshManifest();
                layoutRightPanel(wnd);
                renderGLViewport(gGLWnd);
                InvalidateRect(wnd, nullptr, FALSE);
                updateStatusBar();
            }
        }
        if (gAutoRotate) { gYaw += 0.02f; renderGLViewport(gGLWnd); }
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == ID_SEARCH && code == EN_CHANGE) {
            char buf[256]{}; GetWindowTextA(gSearchEdit, buf, 255);
            gSearchText = buf; gScrollY = 0; reloadMaterials(); InvalidateRect(wnd, nullptr, FALSE);
        } else if (id == ID_CAT && code == CBN_SELCHANGE) {
            char buf[128]{}; int s = int(SendMessageA(gCatCombo, CB_GETCURSEL, 0, 0));
            SendMessageA(gCatCombo, CB_GETLBTEXT, s, reinterpret_cast<LPARAM>(buf));
            gCatFilter = buf; gScrollY = 0; reloadMaterials(); InvalidateRect(wnd, nullptr, FALSE);
        } else if (id == ID_SHAPE && code == CBN_SELCHANGE) {
            gShape = int(SendMessageA(gShapeCombo, CB_GETCURSEL, 0, 0)); renderGLViewport(gGLWnd);
        } else if (id == ID_MODE && code == CBN_SELCHANGE) {
            gMode = int(SendMessageA(gModeCombo, CB_GETCURSEL, 0, 0)); renderGLViewport(gGLWnd);
        } else if (id == ID_ENV && code == CBN_SELCHANGE) {
            gEnvPreset = int(SendMessageA(gEnvCombo, CB_GETCURSEL, 0, 0)); renderGLViewport(gGLWnd);
        } else if (id == ID_BTN_ALPHA) {
            gShowAlphaOnly = !gShowAlphaOnly; reloadMaterials(); InvalidateRect(wnd, nullptr, FALSE);
        } else if (id == ID_BTN_FAV_FLT) {
            gShowFavOnly = !gShowFavOnly; reloadMaterials(); InvalidateRect(wnd, nullptr, FALSE);
        } else if (id == ID_BTN_IMPORT) {
            char fbuf[MAX_PATH]{};
            OPENFILENAMEA ofn{}; ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = wnd;
            ofn.lpstrFilter = "ZIP-Archive (*.zip)\0*.zip\0Alle Dateien\0*.*\0";
            ofn.lpstrFile = fbuf; ofn.nMaxFile = MAX_PATH; ofn.Flags = OFN_FILEMUSTEXIST;
            if (GetOpenFileNameA(&ofn)) {
                auto [ec, msg] = runCLICapture("import \"" + std::string(fbuf) + "\"");
                gFeedbackText = (ec == 0 ? "OK ZIP Import: " : "Fehler ZIP Import: ") + msg;
                reloadMaterials(true); loadMeshManifest(); layoutRightPanel(wnd); InvalidateRect(wnd, nullptr, FALSE);
            }
        } else if (id == ID_BTN_REFRESH) {
            syncWithDiskIfNeeded(true);
            reloadMaterials(false); loadMeshManifest(); layoutRightPanel(wnd);
            gFeedbackText = "Bibliothek aktualisiert: " + std::to_string(gAllMats.size()) + " Materialien.";
            InvalidateRect(wnd, nullptr, FALSE);
        } else if (id == ID_BTN_COMPARE) {
            gCompareMode = !gCompareMode;
            if (gCompareMode && gFiltered.size() > 1) gCompareIdx = gFiltered[(gFiltered[0] == gSelectedIdx) ? 1 : 0];
            gFeedbackText = gCompareMode ? "Vergleichsmodus aktiv: Linke Kachel anklicken für zweites Material." : "Vergleichsmodus beendet.";
            renderGLViewport(gGLWnd); InvalidateRect(wnd, nullptr, FALSE);
        } else if (gSelectedIdx >= 0 && gSelectedIdx < int(gAllMats.size())) {
            const auto& m = gAllMats[gSelectedIdx];
            if (id == ID_BTN_OPEN_DIR) {
                ShellExecuteW(nullptr, L"open", (gRoot / m.relPath).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                gFeedbackText = "Ordner geöffnet: " + m.relPath;
            } else if (id == ID_BTN_OPEN_MESH_BLENDER) {
                fs::path bp = gRoot / "assets" / "preview_meshes" / (m.id + ".blend");
                if (fs::is_regular_file(bp)) {
                    ShellExecuteW(nullptr, L"open", L"H:\\Blender\\blender.exe", (L"\"" + bp.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
                    gFeedbackText = "Öffne in Blender: " + bp.filename().string();
                } else {
                    gFeedbackText = "Kein separates 3D-Mesh für '" + m.id + "' vorhanden.";
                    MessageBoxA(wnd, gFeedbackText.c_str(), "3D-Mesh", MB_ICONINFORMATION);
                }
            } else if (id == ID_BTN_SAVE_PNG) {
                fs::path op = gRoot / "test_output" / (m.id + "_preview.png");
                renderGLViewport(gGLWnd, &op);
                gFeedbackText = "PNG gespeichert: " + op.string();
            } else if (id == ID_BTN_APPLY_SEL) {
                auto [ec, msg] = runCLICapture("blender apply " + m.id + " --selected");
                gFeedbackText = (ec == 0 ? "OK Blender: " : "Hinweis: ") + msg;
                if (ec != 0) MessageBoxA(wnd, (msg + "\n\nTipp: Blender mit installiertem Addon 'KR Material Bridge' starten oder 'Mesh in Blender öffnen' nutzen.").c_str(), "Blender Bridge", MB_ICONINFORMATION);
            } else if (id == ID_BTN_APPLY_OBJ) {
                auto [ec, msg] = runCLICapture("blender apply " + m.id + " --object Cube");
                gFeedbackText = (ec == 0 ? "OK Blender: " : "Hinweis: ") + msg;
                if (ec != 0) MessageBoxA(wnd, (msg + "\n\nTipp: Starte Blender mit 'KR Material Bridge' oder nutze 'Asset Export'.").c_str(), "Blender Bridge", MB_ICONINFORMATION);
            } else if (id == ID_BTN_EXPORT_ASSET) {
                fs::path ad = gRoot / "test_output" / "assets";
                gFeedbackText = "Exportiere Asset..."; UpdateWindow(wnd);
                auto [ec, msg] = runCLICapture("blender export-asset " + m.id + " --output \"" + ad.string() + "\"");
                gFeedbackText = (ec == 0 ? "OK Asset: " : "Fehler Asset: ") + msg;
            } else if (id == ID_BTN_EXPORT_LIB) {
                fs::path lb = gRoot / "test_output" / "KR_Materials.blend";
                gFeedbackText = "Exportiere BLEND-Bibliothek (bitte warten)..."; UpdateWindow(wnd);
                auto [ec, msg] = runCLICapture("blender export-library --output \"" + lb.string() + "\"");
                gFeedbackText = (ec == 0 ? "OK Bibliothek: " : "Fehler Bibliothek: ") + msg;
            } else if (id == ID_BTN_EXPORT_ZIP) {
                fs::path zp = gRoot / "test_output" / (m.id + ".zip");
                auto [ec, msg] = runCLICapture("export " + m.id + " --output \"" + zp.string() + "\"");
                gFeedbackText = (ec == 0 ? "OK ZIP: " : "Fehler ZIP: ") + msg;
            } else if (id == ID_BTN_VALIDATE) {
                char* out = nullptr;
                gCore.validate(gDbPath.string().c_str(), m.id.c_str(), &out);
                if (out) { gFeedbackText = out; MessageBoxA(wnd, out, "Material-Validierung", MB_OK); gCore.freeStr(out); }
            } else if (id == ID_BTN_MESH_EDITOR) {
                openMeshEditorForMat(wnd, m.id);
                gFeedbackText = "Mesh-Editor geöffnet für: " + m.id;
            } else if (id == ID_BTN_TEX_EDITOR) {
                openTexEditorForMat(wnd, m.id);
                gFeedbackText = "Textur-Editor geöffnet für: " + m.id;
            } else if (id == ID_BTN_MESH_ENGINE) {
                openMeshEngineForMat(wnd, m.id);
                gFeedbackText = "Mesh-Engine geöffnet (Eigene + Garment 300 + Objekte 100)";
            } else if (id == ID_BTN_FIT_STUDIO) {
                openFitStudioForApp(wnd);
                gFeedbackText = "Fit & Rig Studio geöffnet (Surface/Contact/Physik/Rig)";
            } else if (id == ID_BTN_EXPORT_FBX || id == ID_BTN_EXPORT_GLB || id == ID_BTN_EXPORT_OBJ) {
                const char* fmt = (id == ID_BTN_EXPORT_FBX) ? "fbx" : ((id == ID_BTN_EXPORT_GLB) ? "glb" : "obj");
                fs::path od = gRoot / "test_output" / "mesh_exports";
                gFeedbackText = std::string("Exportiere ") + fmt + " mit Texturen..."; UpdateWindow(wnd);
                auto [ec, msg] = runCLICapture(std::string("blender export-mesh ") + m.id + " --format " + fmt + " --output \"" + od.string() + "\"");
                gFeedbackText = (ec == 0 ? std::string("OK ") + fmt + ": " : "Fehler Export: ") + msg;
                if (ec != 0) MessageBoxA(wnd, msg.c_str(), "3D-Mesh Export", MB_ICONERROR);
            } else if (id == ID_BTN_FAV_TOG) {
                char* out = nullptr;
                gCore.favorite(gDbPath.string().c_str(), m.id.c_str(), m.favorite ? 0 : 1, &out);
                if (out) gCore.freeStr(out);
                reloadMaterials(false);
                gFeedbackText = m.favorite ? ("Favorit entfernt: " + m.id) : ("Als Favorit markiert: " + m.id);
            }
            InvalidateRect(wnd, nullptr, FALSE);
        }
        updateStatusBar();
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        int mx = LOWORD(lp), my = HIWORD(lp);
        if (mx >= gMeshRect.left && mx <= gMeshRect.right && my >= gMeshRect.top && my <= gMeshRect.bottom) {
            if (gSelectedIdx >= 0 && gSelectedIdx < int(gAllMats.size())) {
                openMeshPopup(wnd, gAllMats[gSelectedIdx].id);
            }
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        int mx = LOWORD(lp), my = HIWORD(lp);
        RECT rc{}; GetClientRect(wnd, &rc);
        MainLayout L = computeMainLayout(int(rc.right), int(rc.bottom));
        if (mx >= L.leftX && mx < L.leftX + L.leftW && my >= kContentTop) {
            int col = (mx - L.leftX) / L.pitchX;
            int row = (my - kContentTop + gScrollY) / L.pitchY;
            int idx = row * L.cols + col;
            if (col >= 0 && col < L.cols && idx >= 0 && idx < int(gFiltered.size())) {
                if (gCompareMode) gCompareIdx = gFiltered[idx];
                else gSelectedIdx = gFiltered[idx];
                layoutRightPanel(wnd);
                renderGLViewport(gGLWnd);
                InvalidateRect(wnd, nullptr, FALSE);
                updateStatusBar();
            }
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        gScrollY = std::max(0, gScrollY - (delta > 0 ? 120 : -120));
        InvalidateRect(wnd, nullptr, FALSE);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC scr = BeginPaint(wnd, &ps);
        RECT rc{}; GetClientRect(wnd, &rc);
        HDC mem = CreateCompatibleDC(scr);
        HBITMAP bmp = CreateCompatibleBitmap(scr, rc.right, rc.bottom);
        auto oldBmp = SelectObject(mem, bmp);

        HBRUSH bg = CreateSolidBrush(RGB(22, 26, 33));
        FillRect(mem, &rc, bg); DeleteObject(bg);
        SetBkMode(mem, TRANSPARENT);
        MainLayout L = computeMainLayout(int(rc.right), int(rc.bottom));

        // Draw responsive virtualized material grid filling left column
        int totalRows = (int(gFiltered.size()) + L.cols - 1) / L.cols;
        int startRow = std::max(0, gScrollY / L.pitchY);
        int endRow = std::min(totalRows, startRow + int(rc.bottom / L.pitchY) + 2);
        HDC tdc = CreateCompatibleDC(mem);
        for (int r = startRow; r < endRow; r++) {
            for (int c = 0; c < L.cols; c++) {
                int fi = r * L.cols + c;
                if (fi >= int(gFiltered.size())) break;
                int mi = gFiltered[fi];
                const auto& m = gAllMats[mi];
                int tx = L.leftX + c * L.pitchX, ty = kContentTop + r * L.pitchY - gScrollY;
                if (ty > int(rc.bottom) - kStatusH) continue;
                RECT card{tx, ty, tx + L.cardW, ty + L.cardH};
                HBRUSH cb = CreateSolidBrush(mi == gSelectedIdx ? RGB(42, 62, 92) : RGB(33, 39, 49));
                FillRect(mem, &card, cb); DeleteObject(cb);
                HBITMAP tb = getThumb(m);
                if (tb) {
                    SelectObject(tdc, tb);
                    BITMAP bm{}; GetObject(tb, sizeof(bm), &bm);
                    SetStretchBltMode(mem, HALFTONE);
                    SetBrushOrgEx(mem, 0, 0, nullptr);
                    StretchBlt(mem, tx + 8, ty + 8, L.cardW - 16, 134, tdc, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
                }
                SelectObject(mem, getUIFont(true));
                SetTextColor(mem, RGB(238, 244, 250));
                RECT tr{tx + 8, ty + 148, tx + L.cardW - 8, ty + 174};
                DrawTextA(mem, m.displayName.c_str(), -1, &tr, DT_LEFT | DT_END_ELLIPSIS | DT_SINGLELINE);
                SelectObject(mem, getUIFont(false));
                SetTextColor(mem, RGB(170, 185, 205));
                std::string meta = m.category + " | " + std::to_string(m.maxW) + "px";
                RECT mr{tx + 8, ty + 175, tx + L.cardW - 8, ty + 201};
                DrawTextA(mem, meta.c_str(), -1, &mr, DT_LEFT | DT_END_ELLIPSIS | DT_SINGLELINE);
            }
        }
        DeleteDC(tdc);

        // Detail metadata box under OpenGL viewport (+ full-width responsive 3D Mesh Preview Panel!)
        if (gSelectedIdx >= 0 && gSelectedIdx < int(gAllMats.size())) {
            const auto& m = gAllMats[gSelectedIdx];
            if (hasMeshPreview(m.id)) {
                RECT pr = gMeshRect;
                HBRUSH pb = CreateSolidBrush(RGB(16, 20, 26));
                FillRect(mem, &pr, pb); DeleteObject(pb);
                HBITMAP mbmp = getMeshPreviewBmp(m.id);
                if (mbmp) {
                    HDC mdc = CreateCompatibleDC(mem);
                    SelectObject(mdc, mbmp);
                    BITMAP bm{}; GetObject(mbmp, sizeof(bm), &bm);
                    int pw = pr.right - pr.left - 8, ph = pr.bottom - pr.top - 28;
                    double sc = std::min(double(pw) / std::max(1, int(bm.bmWidth)), double(ph) / std::max(1, int(bm.bmHeight)));
                    int dw = int(bm.bmWidth * sc), dh = int(bm.bmHeight * sc);
                    int dx = pr.left + 4 + (pw - dw) / 2, dy = pr.top + 26 + (ph - dh) / 2;
                    SetStretchBltMode(mem, HALFTONE);
                    SetBrushOrgEx(mem, 0, 0, nullptr);
                    StretchBlt(mem, dx, dy, dw, dh, mdc, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
                    DeleteDC(mdc);
                }
                SelectObject(mem, getUIFont(true));
                SetTextColor(mem, RGB(145, 200, 255));
                std::string mhdr = "3D-Mesh: ";
                auto mit = gMeshManifest.find(m.id);
                if (mit != gMeshManifest.end()) mhdr += mit->second.sourceFile;
                else mhdr += m.id + ".blend";
                mhdr += "  [Doppelklick]";
                RECT hr{pr.left + 8, pr.top + 3, pr.right - 8, pr.top + 27};
                DrawTextA(mem, mhdr.c_str(), -1, &hr, DT_LEFT | DT_END_ELLIPSIS | DT_SINGLELINE);
            }
            RECT mr{L.rightX, L.metaY, L.rightX + L.rightW, L.metaY + kMetaH};
            HBRUSH mb = CreateSolidBrush(RGB(30, 36, 46));
            FillRect(mem, &mr, mb); DeleteObject(mb);
            SelectObject(mem, getUIFont(true));
            SetTextColor(mem, RGB(236, 244, 252));
            std::string line1 = m.displayName + "  [" + m.id + "]  " + m.category + (m.favorite ? " *" : "");
            RECT r1{L.rightX + 10, L.metaY + 5, L.rightX + L.rightW - 10, L.metaY + 30};
            DrawTextA(mem, line1.c_str(), -1, &r1, DT_LEFT | DT_END_ELLIPSIS | DT_SINGLELINE);
            SelectObject(mem, getUIFont(false));
            SetTextColor(mem, RGB(175, 192, 212));
            std::string line2 = std::to_string(m.maxW) + "x" + std::to_string(m.maxH) + " | " +
                                std::to_string(m.channelCount) + " Maps | " + m.validation + " | " + m.license;
            RECT r2{L.rightX + 10, L.metaY + 30, L.rightX + L.rightW - 10, L.metaY + 55};
            DrawTextA(mem, line2.c_str(), -1, &r2, DT_LEFT | DT_END_ELLIPSIS | DT_SINGLELINE);
            SetTextColor(mem, RGB(125, 222, 170));
            RECT fr{L.rightX + 10, L.metaY + 55, L.rightX + L.rightW - 10, L.metaY + 80};
            DrawTextA(mem, gFeedbackText.c_str(), -1, &fr, DT_LEFT | DT_END_ELLIPSIS | DT_SINGLELINE);
        }

        BitBlt(scr, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(wnd, &ps);
        updateStatusBar();
        return 0;
    }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR cmdLine, int show) {
    SetProcessDPIAware();
    gRoot = resolveProjectRoot();
    gDbPath = gRoot / "data" / "material_index" / "materials_db.json";
    if (!gCore.init(gRoot / "KR_BUILD" / "kr_mat_core.dll")) {
        MessageBoxA(nullptr, "kr_mat_core.dll nicht gefunden.", "KR Material Studio", MB_ICONERROR);
        return 2;
    }
    reloadMaterials(true);
    loadMeshManifest();

    // Parse headless CLI rendering flags (--preview, --compare, --capture)
    std::string args = cmdLine ? cmdLine : "";
    auto findArg = [&](const std::string& flag) -> std::string {
        auto p = args.find(flag);
        if (p == std::string::npos) return "";
        p += flag.size();
        while (p < args.size() && args[p] == ' ') p++;
        if (p >= args.size()) return "";
        if (args[p] == '"') {
            auto e = args.find('"', p + 1);
            return e == std::string::npos ? "" : args.substr(p + 1, e - p - 1);
        }
        auto e = args.find(' ', p);
        return args.substr(p, e == std::string::npos ? std::string::npos : e - p);
    };

    WNDCLASSA wc{};
    wc.hInstance = hInst; wc.lpfnWndProc = mainWndProc;
    wc.style = CS_DBLCLKS;
    wc.lpszClassName = "KRMaterialStudio"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassA(&wc);
    gMainWnd = CreateWindowA("KRMaterialStudio", "KR Material Studio V_2  |  C++20 / Rust / Go  |  OpenGL PBR + Mesh-Engine",
                             WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1440, 860, nullptr, nullptr, hInst, nullptr);
    if (!gMainWnd) return 3;

    if (args.find("--preview") != std::string::npos) {
        std::string mid = findArg("--preview");
        std::string geom = findArg("--geometry");
        std::string out = findArg("--output");
        for (int i = 0; i < int(gAllMats.size()); i++)
            if (gAllMats[i].id == mid || gAllMats[i].folder == mid) { gSelectedIdx = i; break; }
        if (geom == "cube") gShape = 1;
        else if (geom == "cylinder") gShape = 2;
        else if (geom == "plane") gShape = 3;
        else if (geom == "disp") gShape = 4;
        else gShape = 0;
        ShowWindow(gMainWnd, SW_HIDE);
        fs::path op = out.empty() ? (gRoot / "test_output" / (mid + ".png")) : fs::path(out);
        renderGLViewport(gGLWnd, &op);
        return fs::exists(op) ? 0 : 4;
    }

    if (args.find("--compare") != std::string::npos) {
        std::istringstream iss(args);
        std::string tok, id1, id2, out;
        while (iss >> tok) {
            if (tok == "--compare") { iss >> id1 >> id2; }
            else if (tok == "--output") { iss >> out; }
        }
        for (int i = 0; i < int(gAllMats.size()); i++) {
            if (gAllMats[i].id == id1) gSelectedIdx = i;
            if (gAllMats[i].id == id2) gCompareIdx = i;
        }
        gCompareMode = true;
        ShowWindow(gMainWnd, SW_HIDE);
        fs::path op = out.empty() ? (gRoot / "test_output" / "compare.png") : fs::path(out);
        renderGLViewport(gGLWnd, &op);
        return fs::exists(op) ? 0 : 4;
    }

    if (args.find("--capture-mesh-engine") != std::string::npos) {
        std::string out = findArg("--capture-mesh-engine");
        std::string matS = findArg("--mat"), srcS = findArg("--source"), primS = findArg("--prim");
        openMeshEngineForMat(gMainWnd, matS.empty() ? "xb5ebhf" : matS);
        if (!KREditors::gENG.wnd) return 4;
        if (!srcS.empty()) {
            KREditors::gENG.source = std::stoi(srcS);
            if (HWND cs = GetDlgItem(KREditors::gENG.wnd, KREditors::ENG_COMBO_SRC))
                SendMessageA(cs, CB_SETCURSEL, KREditors::gENG.source, 0);
            KREditors::engPopulateItemCombo(KREditors::gENG.wnd);
        }
        if (!primS.empty()) {
            KREditors::gENG.primIdx = std::stoi(primS);
            if (HWND ci = GetDlgItem(KREditors::gENG.wnd, KREditors::ENG_COMBO_ITEM))
                SendMessageA(ci, CB_SETCURSEL, KREditors::gENG.primIdx, 0);
        }
        KREditors::engGenerateNow(KREditors::gENG.wnd);
        if (args.find("--maximize") != std::string::npos) ShowWindow(KREditors::gENG.wnd, SW_MAXIMIZE);
        else ShowWindow(KREditors::gENG.wnd, SW_SHOW);
        KREditors::engLayoutControls(KREditors::gENG.wnd);
        UpdateWindow(KREditors::gENG.wnd);
        KREditors::engRender();
        RECT rc{}; GetClientRect(KREditors::gENG.wnd, &rc);
        HDC scr = GetDC(KREditors::gENG.wnd), mem = CreateCompatibleDC(scr);
        BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), rc.right, -rc.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr; HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        auto old = SelectObject(mem, bmp);
        PrintWindow(KREditors::gENG.wnd, mem, PW_CLIENTONLY);
        std::vector<uint8_t> rgba(size_t(rc.right) * size_t(rc.bottom) * 4);
        auto* s = static_cast<uint8_t*>(bits);
        for (size_t i = 0; i < size_t(rc.right) * size_t(rc.bottom); i++) {
            rgba[i*4+0] = s[i*4+2]; rgba[i*4+1] = s[i*4+1]; rgba[i*4+2] = s[i*4+0]; rgba[i*4+3] = 255;
        }
        RECT gr{}; GetWindowRect(KREditors::gENG.glWnd, &gr);
        POINT gtl{gr.left, gr.top}; ScreenToClient(KREditors::gENG.wnd, &gtl);
        int gw = gr.right - gr.left, gh = gr.bottom - gr.top;
        if (KREditors::gENG.glRC && gw > 0 && gh > 0) {
            fs::path tmpgl = gRoot / "cache" / "eng_gl_cap.png";
            KREditors::engRender(&tmpgl);
            RGBAImage glImg;
            if (decodeImageWIC(tmpgl, 0, glImg) && glImg.w == gw && glImg.h == gh) {
                for (int y = 0; y < gh; y++) {
                    int dy = gtl.y + y; if (dy < 0 || dy >= rc.bottom) continue;
                    for (int x = 0; x < gw; x++) {
                        int dx = gtl.x + x; if (dx < 0 || dx >= rc.right) continue;
                        size_t di = (size_t(dy) * rc.right + dx) * 4;
                        size_t si = (size_t(y) * gw + x) * 4;
                        rgba[di+0] = glImg.pixels[si+0]; rgba[di+1] = glImg.pixels[si+1]; rgba[di+2] = glImg.pixels[si+2];
                    }
                }
            }
        }
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(KREditors::gENG.wnd, scr);
        fs::path op = out.empty() ? (gRoot / "screenshots" / "mesh_engine.png") : fs::path(out);
        savePngWIC(op, rc.right, rc.bottom, rgba.data(), false);
        return fs::exists(op) ? 0 : 5;
    }

    if (args.find("--capture-mesh-editor") != std::string::npos) {
        std::string mid = findArg("--capture-mesh-editor");
        std::string out = findArg("--output");
        std::string twistS = findArg("--twist"), bendS = findArg("--bend"), noiseS = findArg("--noise");
        std::string texDirS = findArg("--tex-dir");
        std::string objArgS = findArg("--obj");
        std::string assignTexS = findArg("--assign-tex");
        openMeshEditorForMat(gMainWnd, mid, texDirS.empty() ? fs::path{} : fs::path(texDirS),
                             objArgS.empty() ? fs::path{} : fs::path(objArgS));
        if (!KREditors::gME.wnd) return 4;
        if (!assignTexS.empty()) {
            for (size_t i = 0; i < KREditors::gME.dbMats.size(); i++) {
                if (KREditors::gME.dbMats[i].id == assignTexS) {
                    const auto& opt = KREditors::gME.dbMats[i];
                    KREditors::gME.texMatId = opt.id;
                    KREditors::gME.mesh.texDirOverride = opt.dir;
                    if (HWND dm = GetDlgItem(KREditors::gME.wnd, KREditors::ME_COMBO_DBMAT))
                        SendMessageA(dm, CB_SETCURSEL, i, 0);
                    KREditors::meUploadTexture(opt.dir);
                    KREditors::meSetStatus("Textur zugewiesen: " + opt.id + " (" + KREditors::gME.mesh.loadedTexName + ")");
                    break;
                }
            }
        }
        if (!twistS.empty()) KREditors::gME.mesh.twistDeg = std::stof(twistS);
        if (!bendS.empty()) KREditors::gME.mesh.bendDeg = std::stof(bendS);
        if (!noiseS.empty()) KREditors::gME.mesh.noiseAmp = std::stof(noiseS);
        KREditors::gME.mesh.applyGlobalDeformers();
        KREditors::meSyncSlidersFromState();
        std::string saveObjS = findArg("--save-deformed-obj");
        if (!saveObjS.empty()) {
            KREditors::gME.mesh.saveOBJ(fs::path(saveObjS), KREditors::gME.mesh.texDirOverride);
        }
        if (args.find("--maximize") != std::string::npos) ShowWindow(KREditors::gME.wnd, SW_MAXIMIZE);
        else ShowWindow(KREditors::gME.wnd, SW_SHOW);
        KREditors::meLayoutControls(KREditors::gME.wnd);
        UpdateWindow(KREditors::gME.wnd);
        KREditors::meRender();
        RECT rc{}; GetClientRect(KREditors::gME.wnd, &rc);
        HDC scr = GetDC(KREditors::gME.wnd), mem = CreateCompatibleDC(scr);
        BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), rc.right, -rc.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr; HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        auto old = SelectObject(mem, bmp);
        PrintWindow(KREditors::gME.wnd, mem, PW_CLIENTONLY);
        std::vector<uint8_t> rgba(size_t(rc.right) * size_t(rc.bottom) * 4);
        auto* s = static_cast<uint8_t*>(bits);
        for (size_t i = 0; i < size_t(rc.right) * size_t(rc.bottom); i++) {
            rgba[i*4+0] = s[i*4+2]; rgba[i*4+1] = s[i*4+1]; rgba[i*4+2] = s[i*4+0]; rgba[i*4+3] = 255;
        }
        RECT gr{}; GetWindowRect(KREditors::gME.glWnd, &gr);
        POINT gtl{gr.left, gr.top}; ScreenToClient(KREditors::gME.wnd, &gtl);
        int gw = gr.right - gr.left, gh = gr.bottom - gr.top;
        if (KREditors::gME.glRC && gw > 0 && gh > 0) {
            fs::path tmpgl = gRoot / "cache" / "me_gl_cap.png";
            KREditors::meRender(&tmpgl);
            RGBAImage glImg;
            if (decodeImageWIC(tmpgl, 0, glImg) && glImg.w == gw && glImg.h == gh) {
                for (int y = 0; y < gh; y++) {
                    int dy = gtl.y + y; if (dy < 0 || dy >= rc.bottom) continue;
                    for (int x = 0; x < gw; x++) {
                        int dx = gtl.x + x; if (dx < 0 || dx >= rc.right) continue;
                        size_t di = (size_t(dy) * rc.right + dx) * 4;
                        size_t si = (size_t(y) * gw + x) * 4;
                        rgba[di+0] = glImg.pixels[si+0]; rgba[di+1] = glImg.pixels[si+1]; rgba[di+2] = glImg.pixels[si+2];
                    }
                }
            }
        }
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(KREditors::gME.wnd, scr);
        fs::path op = out.empty() ? (gRoot / "screenshots" / "mesh_editor.png") : fs::path(out);
        savePngWIC(op, rc.right, rc.bottom, rgba.data(), false);
        return fs::exists(op) ? 0 : 5;
    }

    if (args.find("--capture-tex-editor") != std::string::npos) {
        std::string mid = findArg("--capture-tex-editor");
        std::string out = findArg("--output");
        std::string briS = findArg("--brightness"), hueS = findArg("--hue"), viewS = findArg("--view");
        openTexEditorForMat(gMainWnd, mid);
        if (!KREditors::gTE.wnd) return 4;
        if (!briS.empty()) {
            KREditors::gTE.brightness = std::stof(briS) / 100.0f;
            if (HWND hs = GetDlgItem(KREditors::gTE.wnd, KREditors::TE_SLD_BRI))
                SendMessageA(hs, TBM_SETPOS, TRUE, std::stoi(briS));
        }
        if (!hueS.empty()) {
            KREditors::gTE.hueDeg = std::stof(hueS);
            if (HWND hs = GetDlgItem(KREditors::gTE.wnd, KREditors::TE_SLD_HUE))
                SendMessageA(hs, TBM_SETPOS, TRUE, std::stoi(hueS));
        }
        if (!viewS.empty()) {
            KREditors::gTE.viewMode = std::stoi(viewS);
            if (HWND vc = GetDlgItem(KREditors::gTE.wnd, KREditors::TE_COMBO_VIEW))
                SendMessageA(vc, CB_SETCURSEL, KREditors::gTE.viewMode, 0);
        }
        KREditors::teRecomputeMaps();
        if (args.find("--maximize") != std::string::npos) ShowWindow(KREditors::gTE.wnd, SW_MAXIMIZE);
        else ShowWindow(KREditors::gTE.wnd, SW_SHOW);
        KREditors::teLayoutControls(KREditors::gTE.wnd);
        UpdateWindow(KREditors::gTE.wnd);
        InvalidateRect(KREditors::gTE.wnd, nullptr, TRUE);
        UpdateWindow(KREditors::gTE.wnd);
        RECT rc{}; GetClientRect(KREditors::gTE.wnd, &rc);
        HDC scr = GetDC(KREditors::gTE.wnd), mem = CreateCompatibleDC(scr);
        BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), rc.right, -rc.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr; HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        auto old = SelectObject(mem, bmp);
        PrintWindow(KREditors::gTE.wnd, mem, PW_CLIENTONLY);
        std::vector<uint8_t> rgba(size_t(rc.right) * size_t(rc.bottom) * 4);
        auto* s = static_cast<uint8_t*>(bits);
        for (size_t i = 0; i < size_t(rc.right) * size_t(rc.bottom); i++) {
            rgba[i*4+0] = s[i*4+2]; rgba[i*4+1] = s[i*4+1]; rgba[i*4+2] = s[i*4+0]; rgba[i*4+3] = 255;
        }
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(KREditors::gTE.wnd, scr);
        fs::path op = out.empty() ? (gRoot / "screenshots" / "tex_editor.png") : fs::path(out);
        savePngWIC(op, rc.right, rc.bottom, rgba.data(), false);
        return fs::exists(op) ? 0 : 5;
    }

    if (args.find("--capture") != std::string::npos) {
        std::string out = findArg("--capture");
        std::string sel = findArg("--select");
        if (!sel.empty()) {
            for (int i = 0; i < int(gAllMats.size()); i++)
                if (gAllMats[i].id == sel || gAllMats[i].folder == sel) { gSelectedIdx = i; break; }
        }
        if (args.find("--maximize") != std::string::npos) ShowWindow(gMainWnd, SW_MAXIMIZE);
        else ShowWindow(gMainWnd, SW_SHOW);
        layoutRightPanel(gMainWnd);
        UpdateWindow(gMainWnd);
        renderGLViewport(gGLWnd);
        RECT rc{}; GetClientRect(gMainWnd, &rc);
        HDC scr = GetDC(gMainWnd);
        HDC mem = CreateCompatibleDC(scr);
        BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), rc.right, -rc.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        auto old = SelectObject(mem, bmp);
        PrintWindow(gMainWnd, mem, PW_CLIENTONLY);
        std::vector<uint8_t> rgba(size_t(rc.right) * size_t(rc.bottom) * 4);
        auto* s = static_cast<uint8_t*>(bits);
        for (size_t i = 0; i < size_t(rc.right) * size_t(rc.bottom); i++) {
            rgba[i * 4 + 0] = s[i * 4 + 2];
            rgba[i * 4 + 1] = s[i * 4 + 1];
            rgba[i * 4 + 2] = s[i * 4 + 0];
            rgba[i * 4 + 3] = 255;
        }
        // Composite live OpenGL viewport framebuffer directly into captured screenshot
        RECT gr{}; GetWindowRect(gGLWnd, &gr);
        POINT gtl{gr.left, gr.top}; ScreenToClient(gMainWnd, &gtl);
        int gw = gr.right - gr.left, gh = gr.bottom - gr.top;
        if (gGL && gw > 0 && gh > 0) {
            HDC gdc = GetDC(gGLWnd);
            wglMakeCurrent(gdc, gGL);
            glClearColor(0.09f, 0.11f, 0.14f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            if (!gAllMats.empty()) drawPBRQuad(0, 0, gw, gh, gAllMats[gSelectedIdx]);
            glFinish();
            std::vector<uint8_t> gpx(size_t(gw) * size_t(gh) * 4);
            glReadPixels(0, 0, gw, gh, GL_RGBA, GL_UNSIGNED_BYTE, gpx.data());
            ReleaseDC(gGLWnd, gdc);
            for (int y = 0; y < gh; y++) {
                int dy = gtl.y + (gh - 1 - y);
                if (dy < 0 || dy >= rc.bottom) continue;
                for (int x = 0; x < gw; x++) {
                    int dx = gtl.x + x;
                    if (dx < 0 || dx >= rc.right) continue;
                    size_t di = (size_t(dy) * rc.right + dx) * 4;
                    size_t si = (size_t(y) * gw + x) * 4;
                    rgba[di + 0] = gpx[si + 0];
                    rgba[di + 1] = gpx[si + 1];
                    rgba[di + 2] = gpx[si + 2];
                    rgba[di + 3] = 255;
                }
            }
        }
        savePngWIC(out.empty() ? (gRoot / "screenshots" / "gui_live.png") : fs::path(out), rc.right, rc.bottom, rgba.data(), false);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(gMainWnd, scr);
        return 0;
    }

    ShowWindow(gMainWnd, show);
    UpdateWindow(gMainWnd);
    renderGLViewport(gGLWnd);
    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessage(&msg); }
    return 0;
}

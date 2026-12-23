// =============================================================
//  main.cpp —— 行星大气 + 体积云渲染器（桌面 OpenGL 4.6 Core 版）
//  B 显示端：Win32 窗口 + WGL 上下文 + 全屏 quad + 两 pass（累积/显示）
//  零第三方依赖：只链接系统 opengl32/gdi32/user32。
//
//  shader 迁移自 WebGL2 版，仅改 3 处：
//    1) #version 300 es  ->  #version 460 core
//    2) 删除 precision 声明
//    3) 顶点着色器 in vec2 aPos 钉到 layout(location=0)
//  物理算法（00_common/10_atmosphere/20_cloud）原样复用，未改任何一行。
//
//  功能对齐 WebGL2 版：动态分辨率、鼠标/键盘交互、三种自动运镜、
//  键盘调参（太阳仰角/云量/曝光/通道/星球）、P 键截图。
// =============================================================
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <GL/gl.h>
#pragma comment(lib, "comctl32.lib")
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <algorithm>
#include <fstream>
// 第 9 轮：星球实验室随机骰子需要 RNG
#include <random>
#include <ctime>
// H2：现代界面使用 Dear ImGui（Win32 + OpenGL3 后端，静态源码接入 third_party/imgui）
#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_opengl3.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// ---- OpenGL 2.0+ 常量（mingw 的 gl.h 只到 1.1，这里补齐） ----
#define GL_TEXTURE_3D               0x806F
#define GL_TEXTURE_WRAP_R           0x8072
#define GL_CLAMP_TO_EDGE            0x812F
#define GL_TEXTURE0                 0x84C0
#define GL_RGBA8                    0x8058
#define GL_RGBA16F                  0x881A
#define GL_RGBA32F                  0x8814
#define GL_FRAMEBUFFER              0x8D40
#define GL_COLOR_ATTACHMENT0        0x8CE0
#define GL_FRAMEBUFFER_COMPLETE     0x8CD5
#define GL_ARRAY_BUFFER             0x8892
#define GL_STATIC_DRAW              0x88E4
#define GL_VERTEX_SHADER            0x8B31
#define GL_FRAGMENT_SHADER          0x8B30
#define GL_COMPILE_STATUS           0x8B81
#define GL_LINK_STATUS              0x8B82
#define GL_INFO_LOG_LENGTH          0x8B84
#define GL_READ_FRAMEBUFFER         0x8CA8
#define GL_DRAW_FRAMEBUFFER         0x8CA9
#define GL_GENERATE_MIPMAP          0x8191
#define GL_LINEAR_MIPMAP_LINEAR     0x2703
#define GL_COMPUTE_SHADER           0x91B9
#define GL_WRITE_ONLY               0x88B9
#define GL_SHADER_IMAGE_ACCESS_BARRIER_BIT 0x00000020
#define GL_TEXTURE_FETCH_BARRIER_BIT       0x00000008
#define GL_UNIFORM_BUFFER                  0x8A11
#define GL_DYNAMIC_DRAW                    0x88E8

typedef intptr_t  GLintptr;
typedef ptrdiff_t GLsizeiptr;
typedef char      GLchar;

// ---- 1.2+ 函数指针（wglGetProcAddress 加载） ----
typedef GLuint (APIENTRY *PFNGLCREATESHADERPROC)(GLenum);
typedef void   (APIENTRY *PFNGLSHADERSOURCEPROC)(GLuint, GLsizei, const GLchar* const*, const GLint*);
typedef void   (APIENTRY *PFNGLCOMPILESHADERPROC)(GLuint);
typedef void   (APIENTRY *PFNGLGETSHADERIVPROC)(GLuint, GLenum, GLint*);
typedef void   (APIENTRY *PFNGLGETSHADERINFOLOGPROC)(GLuint, GLsizei, GLsizei*, GLchar*);
typedef void   (APIENTRY *PFNGLDELETESHADERPROC)(GLuint);
typedef GLuint (APIENTRY *PFNGLCREATEPROGRAMPROC)(void);
typedef void   (APIENTRY *PFNGLATTACHSHADERPROC)(GLuint, GLuint);
typedef void   (APIENTRY *PFNGLLINKPROGRAMPROC)(GLuint);
typedef void   (APIENTRY *PFNGLGETPROGRAMIVPROC)(GLuint, GLenum, GLint*);
typedef void   (APIENTRY *PFNGLGETPROGRAMINFOLOGPROC)(GLuint, GLsizei, GLsizei*, GLchar*);
typedef void   (APIENTRY *PFNGLUSEPROGRAMPROC)(GLuint);
typedef void   (APIENTRY *PFNGLDELETEPROGRAMPROC)(GLuint);
typedef GLint  (APIENTRY *PFNGLGETUNIFORMLOCATIONPROC)(GLuint, const GLchar*);
typedef void   (APIENTRY *PFNGLGENVERTEXARRAYSPROC)(GLsizei, GLuint*);
typedef void   (APIENTRY *PFNGLBINDVERTEXARRAYPROC)(GLuint);
typedef void   (APIENTRY *PFNGLGENBUFFERSPROC)(GLsizei, GLuint*);
typedef void   (APIENTRY *PFNGLBINDBUFFERPROC)(GLenum, GLuint);
typedef void   (APIENTRY *PFNGLBUFFERDATAPROC)(GLenum, GLsizeiptr, const void*, GLenum);
typedef void   (APIENTRY *PFNGLBUFFERSUBDATAPROC)(GLenum, GLintptr, GLsizeiptr, const void*);
typedef void   (APIENTRY *PFNGLBINDBUFFERBASEPROC)(GLenum, GLuint, GLuint);
typedef GLuint (APIENTRY *PFNGLGETUNIFORMBLOCKINDEXPROC)(GLuint, const GLchar*);
typedef void   (APIENTRY *PFNGLUNIFORMBLOCKBINDINGPROC)(GLuint, GLuint, GLuint);
typedef void   (APIENTRY *PFNGLENABLEVERTEXATTRIBARRAYPROC)(GLuint);
typedef void   (APIENTRY *PFNGLVERTEXATTRIBPOINTERPROC)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
typedef void   (APIENTRY *PFNGLACTIVETEXTUREPROC)(GLenum);
typedef void   (APIENTRY *PFNGLTEXIMAGE3DPROC)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
typedef void   (APIENTRY *PFNGLGENFRAMEBUFFERSPROC)(GLsizei, GLuint*);
typedef void   (APIENTRY *PFNGLDELETEFRAMEBUFFERSPROC)(GLsizei, const GLuint*);
typedef void   (APIENTRY *PFNGLBINDFRAMEBUFFERPROC)(GLenum, GLuint);
typedef void   (APIENTRY *PFNGLFRAMEBUFFERTEXTURE2DPROC)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef GLenum (APIENTRY *PFNGLCHECKFRAMEBUFFERSTATUSPROC)(GLenum);
typedef void   (APIENTRY *PFNGLBLITFRAMEBUFFERPROC)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
typedef void   (APIENTRY *PFNGLGENERATEMIPMAPPROC)(GLenum);
typedef void   (APIENTRY *PFNGLUNIFORM1IPROC)(GLint, GLint);
typedef void   (APIENTRY *PFNGLUNIFORM1FPROC)(GLint, GLfloat);
typedef void   (APIENTRY *PFNGLUNIFORM2FPROC)(GLint, GLfloat, GLfloat);
typedef void   (APIENTRY *PFNGLUNIFORM3FPROC)(GLint, GLfloat, GLfloat, GLfloat);
// E1 compute 烘焙噪声用
typedef void   (APIENTRY *PFNGLDISPATCHCOMPUTEPROC)(GLuint, GLuint, GLuint);
typedef void   (APIENTRY *PFNGLMEMORYBARRIERPROC)(GLbitfield);
typedef void   (APIENTRY *PFNGLBINDIMAGETEXTUREPROC)(GLuint, GLuint, GLint, GLboolean, GLint, GLenum, GLenum);

static PFNGLCREATESHADERPROC           glCreateShader = nullptr;
static PFNGLSHADERSOURCEPROC           glShaderSource = nullptr;
static PFNGLCOMPILESHADERPROC          glCompileShader = nullptr;
static PFNGLGETSHADERIVPROC            glGetShaderiv = nullptr;
static PFNGLGETSHADERINFOLOGPROC       glGetShaderInfoLog = nullptr;
static PFNGLDELETESHADERPROC           glDeleteShader = nullptr;
static PFNGLCREATEPROGRAMPROC          glCreateProgram = nullptr;
static PFNGLATTACHSHADERPROC           glAttachShader = nullptr;
static PFNGLLINKPROGRAMPROC            glLinkProgram = nullptr;
static PFNGLGETPROGRAMIVPROC           glGetProgramiv = nullptr;
static PFNGLGETPROGRAMINFOLOGPROC      glGetProgramInfoLog = nullptr;
static PFNGLUSEPROGRAMPROC             glUseProgram = nullptr;
static PFNGLDELETEPROGRAMPROC          glDeleteProgram = nullptr;
static PFNGLGETUNIFORMLOCATIONPROC     glGetUniformLocation = nullptr;
static PFNGLGENVERTEXARRAYSPROC        glGenVertexArrays = nullptr;
static PFNGLBINDVERTEXARRAYPROC        glBindVertexArray = nullptr;
static PFNGLGENBUFFERSPROC             glGenBuffers = nullptr;
static PFNGLBINDBUFFERPROC             glBindBuffer = nullptr;
static PFNGLBUFFERDATAPROC             glBufferData = nullptr;
static PFNGLBUFFERSUBDATAPROC          glBufferSubData = nullptr;
static PFNGLBINDBUFFERBASEPROC         glBindBufferBase = nullptr;
static PFNGLGETUNIFORMBLOCKINDEXPROC   glGetUniformBlockIndex = nullptr;
static PFNGLUNIFORMBLOCKBINDINGPROC    glUniformBlockBinding = nullptr;
static PFNGLENABLEVERTEXATTRIBARRAYPROC glEnableVertexAttribArray = nullptr;
static PFNGLVERTEXATTRIBPOINTERPROC    glVertexAttribPointer = nullptr;
static PFNGLACTIVETEXTUREPROC          glActiveTexture = nullptr;
static PFNGLTEXIMAGE3DPROC             glTexImage3D = nullptr;
static PFNGLGENFRAMEBUFFERSPROC        glGenFramebuffers = nullptr;
static PFNGLDELETEFRAMEBUFFERSPROC     glDeleteFramebuffers = nullptr;
static PFNGLBINDFRAMEBUFFERPROC        glBindFramebuffer = nullptr;
static PFNGLFRAMEBUFFERTEXTURE2DPROC   glFramebufferTexture2D = nullptr;
static PFNGLCHECKFRAMEBUFFERSTATUSPROC glCheckFramebufferStatus = nullptr;
static PFNGLBLITFRAMEBUFFERPROC        glBlitFramebuffer = nullptr;
static PFNGLGENERATEMIPMAPPROC         glGenerateMipmap = nullptr;
static PFNGLUNIFORM1IPROC              glUniform1i = nullptr;
static PFNGLUNIFORM1FPROC              glUniform1f = nullptr;
static PFNGLUNIFORM2FPROC              glUniform2f = nullptr;
static PFNGLUNIFORM3FPROC              glUniform3f = nullptr;
static PFNGLDISPATCHCOMPUTEPROC        glDispatchCompute = nullptr;
static PFNGLMEMORYBARRIERPROC          glMemoryBarrier = nullptr;
static PFNGLBINDIMAGETEXTUREPROC       glBindImageTexture = nullptr;

static HMODULE g_gl32 = nullptr;

template <typename T>
static T glLoad(const char* name) {
    T f = (T)wglGetProcAddress(name);
    if (!f && g_gl32) f = (T)GetProcAddress(g_gl32, name);
    return f;
}

static bool loadGL() {
    g_gl32 = LoadLibraryA("opengl32.dll");
    if (!g_gl32) return false;
    glCreateShader = glLoad<PFNGLCREATESHADERPROC>("glCreateShader");
    glShaderSource = glLoad<PFNGLSHADERSOURCEPROC>("glShaderSource");
    glCompileShader = glLoad<PFNGLCOMPILESHADERPROC>("glCompileShader");
    glGetShaderiv = glLoad<PFNGLGETSHADERIVPROC>("glGetShaderiv");
    glGetShaderInfoLog = glLoad<PFNGLGETSHADERINFOLOGPROC>("glGetShaderInfoLog");
    glDeleteShader = glLoad<PFNGLDELETESHADERPROC>("glDeleteShader");
    glCreateProgram = glLoad<PFNGLCREATEPROGRAMPROC>("glCreateProgram");
    glAttachShader = glLoad<PFNGLATTACHSHADERPROC>("glAttachShader");
    glLinkProgram = glLoad<PFNGLLINKPROGRAMPROC>("glLinkProgram");
    glGetProgramiv = glLoad<PFNGLGETPROGRAMIVPROC>("glGetProgramiv");
    glGetProgramInfoLog = glLoad<PFNGLGETPROGRAMINFOLOGPROC>("glGetProgramInfoLog");
    glUseProgram = glLoad<PFNGLUSEPROGRAMPROC>("glUseProgram");
    glDeleteProgram = glLoad<PFNGLDELETEPROGRAMPROC>("glDeleteProgram");
    glGetUniformLocation = glLoad<PFNGLGETUNIFORMLOCATIONPROC>("glGetUniformLocation");
    glGenVertexArrays = glLoad<PFNGLGENVERTEXARRAYSPROC>("glGenVertexArrays");
    glBindVertexArray = glLoad<PFNGLBINDVERTEXARRAYPROC>("glBindVertexArray");
    glGenBuffers = glLoad<PFNGLGENBUFFERSPROC>("glGenBuffers");
    glBindBuffer = glLoad<PFNGLBINDBUFFERPROC>("glBindBuffer");
    glBufferData = glLoad<PFNGLBUFFERDATAPROC>("glBufferData");
    glBufferSubData = glLoad<PFNGLBUFFERSUBDATAPROC>("glBufferSubData");
    glBindBufferBase = glLoad<PFNGLBINDBUFFERBASEPROC>("glBindBufferBase");
    glGetUniformBlockIndex = glLoad<PFNGLGETUNIFORMBLOCKINDEXPROC>("glGetUniformBlockIndex");
    glUniformBlockBinding = glLoad<PFNGLUNIFORMBLOCKBINDINGPROC>("glUniformBlockBinding");
    glEnableVertexAttribArray = glLoad<PFNGLENABLEVERTEXATTRIBARRAYPROC>("glEnableVertexAttribArray");
    glVertexAttribPointer = glLoad<PFNGLVERTEXATTRIBPOINTERPROC>("glVertexAttribPointer");
    glActiveTexture = glLoad<PFNGLACTIVETEXTUREPROC>("glActiveTexture");
    glTexImage3D = glLoad<PFNGLTEXIMAGE3DPROC>("glTexImage3D");
    glGenFramebuffers = glLoad<PFNGLGENFRAMEBUFFERSPROC>("glGenFramebuffers");
    glDeleteFramebuffers = glLoad<PFNGLDELETEFRAMEBUFFERSPROC>("glDeleteFramebuffers");
    glBindFramebuffer = glLoad<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
    glFramebufferTexture2D = glLoad<PFNGLFRAMEBUFFERTEXTURE2DPROC>("glFramebufferTexture2D");
    glCheckFramebufferStatus = glLoad<PFNGLCHECKFRAMEBUFFERSTATUSPROC>("glCheckFramebufferStatus");
    glBlitFramebuffer = glLoad<PFNGLBLITFRAMEBUFFERPROC>("glBlitFramebuffer");
    glGenerateMipmap = glLoad<PFNGLGENERATEMIPMAPPROC>("glGenerateMipmap");
    glUniform1i = glLoad<PFNGLUNIFORM1IPROC>("glUniform1i");
    glUniform1f = glLoad<PFNGLUNIFORM1FPROC>("glUniform1f");
    glUniform2f = glLoad<PFNGLUNIFORM2FPROC>("glUniform2f");
    glUniform3f = glLoad<PFNGLUNIFORM3FPROC>("glUniform3f");
    glDispatchCompute = glLoad<PFNGLDISPATCHCOMPUTEPROC>("glDispatchCompute");
    glMemoryBarrier = glLoad<PFNGLMEMORYBARRIERPROC>("glMemoryBarrier");
    glBindImageTexture = glLoad<PFNGLBINDIMAGETEXTUREPROC>("glBindImageTexture");
    return true;
}

// ---- 数学工具 ----
struct v3 { float x, y, z; };
static v3 operator+(v3 a, v3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static v3 operator-(v3 a, v3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static v3 operator*(v3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static float dot3(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static v3 cross3(v3 a, v3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static float len3(v3 a) { return sqrtf(dot3(a, a)); }
static v3 norm3(v3 a) { float l = len3(a); return l > 1e-9f ? v3{a.x / l, a.y / l, a.z / l} : v3{0, 0, 1}; }
static v3 lerp3(v3 a, v3 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static float easeInOut(float t) { return t * t * (3.0f - 2.0f * t); }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// ---- P0：四元数与任意相机基 ----
// 单位四元数 q 把相机本地坐标转到世界：本地 +X=right，+Y=up，-Z=forward。
struct quat { float w, x, y, z; };
static quat qNorm(quat q) {
    float l = sqrtf(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (l < 1e-9f) return {1, 0, 0, 0};
    return {q.w / l, q.x / l, q.y / l, q.z / l};
}
static quat qMul(quat a, quat b) {
    return {
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w
    };
}
static quat qAxisAngle(v3 axis, float ang) {
    axis = norm3(axis);
    float s = sinf(ang * 0.5f);
    return qNorm({cosf(ang * 0.5f), axis.x * s, axis.y * s, axis.z * s});
}
static v3 qRot(quat q, v3 v) {
    v3 u = {q.x, q.y, q.z};
    v3 t = cross3(u, v) * (2.0f);
    return v + t * q.w + cross3(u, t);
}
// 由正交基 right/up/fwd（right=cross(fwd,up)）构造四元数
// 旋转矩阵三列分别为本地 +X/+Y/+Z 的世界方向：right / up / -fwd。
static quat qFromBasis(v3 right, v3 up, v3 fwd) {
    float m00 = right.x, m01 = up.x, m02 = -fwd.x;
    float m10 = right.y, m11 = up.y, m12 = -fwd.y;
    float m20 = right.z, m21 = up.z, m22 = -fwd.z;
    float tr = m00 + m11 + m22;
    quat q;
    if (tr > 0.0f) {
        float s = sqrtf(tr + 1.0f) * 2.0f;
        q = {0.25f * s, (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s};
    } else if (m00 > m11 && m00 > m22) {
        float s = sqrtf(1.0f + m00 - m11 - m22) * 2.0f;
        q = {(m21 - m12) / s, 0.25f * s, (m01 + m10) / s, (m02 + m20) / s};
    } else if (m11 > m22) {
        float s = sqrtf(1.0f + m11 - m00 - m22) * 2.0f;
        q = {(m02 - m20) / s, (m01 + m10) / s, 0.25f * s, (m12 + m21) / s};
    } else {
        float s = sqrtf(1.0f + m22 - m00 - m11) * 2.0f;
        q = {(m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, 0.25f * s};
    }
    return qNorm(q);
}
static v3 rotateAround(v3 v, v3 axis, float ang) {
    axis = norm3(axis);
    float c = cosf(ang), s = sinf(ang);
    return v * c + cross3(axis, v) * s + axis * dot3(axis, v) * (1.0f - c);
}
// 与 shader rotateY() 完全一致：+angle 为星球固连→世界
static v3 rotY(v3 v, float a) {
    float c = cosf(a), s = sinf(a);
    return {c * v.x + s * v.z, v.y, -s * v.x + c * v.z};
}

// ---- 文件读取 ----
static std::string baseDir;

static std::string readText(const std::string& rel) {
    std::ifstream f(baseDir + rel, std::ios::binary);
    if (!f) { printf("[ERR] cannot open %s\n", (baseDir + rel).c_str()); return ""; }
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static std::vector<unsigned char> readBin(const std::string& rel) {
    std::ifstream f(baseDir + rel, std::ios::binary);
    if (!f) return {};
    return std::vector<unsigned char>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// ---- BMP 输出（截图用） ----
static void put16(std::vector<unsigned char>& v, size_t off, int val) {
    v[off] = val & 255; v[off + 1] = (val >> 8) & 255;
}
static void put32(std::vector<unsigned char>& v, size_t off, int val) {
    v[off] = val & 255; v[off + 1] = (val >> 8) & 255; v[off + 2] = (val >> 16) & 255; v[off + 3] = (val >> 24) & 255;
}
static void saveBMP(const std::string& path, int w, int h, const std::vector<unsigned char>& rgba) {
    int rowSize = w * 4;
    int dataSize = rowSize * h;
    std::vector<unsigned char> bmp(54 + dataSize, 0);
    bmp[0] = 'B'; bmp[1] = 'M';
    put32(bmp, 2, 54 + dataSize);
    put32(bmp, 10, 54);
    put32(bmp, 14, 40);
    put32(bmp, 18, w);
    put32(bmp, 22, h);
    put16(bmp, 26, 1);
    put16(bmp, 28, 32);
    put32(bmp, 34, dataSize);
    for (int y = 0; y < h; y++) {
        // glReadPixels 第 0 行就是屏幕最下面一行，BMP（正 height）也是底行优先，
        // 直接按原顺序写即可；以前写成 h-1-y 会把截图上下颠倒（和窗口里看到的相反）。
        int srcRow = y;
        for (int x = 0; x < w; x++) {
            int si = (srcRow * w + x) * 4;
            int di = 54 + (y * w + x) * 4;
            bmp[di + 0] = rgba[si + 2];   // B
            bmp[di + 1] = rgba[si + 1];   // G
            bmp[di + 2] = rgba[si + 0];   // R
            bmp[di + 3] = 255;
        }
    }
    std::ofstream f(path, std::ios::binary);
    f.write((const char*)bmp.data(), bmp.size());
}

// =============================================================
//  constBlock：把 params.js 的 PARAMS 硬编码成 GLSL 常量。
//  与 main.js 的 constBlock() 输出完全一致。
// =============================================================
static const char* CONST_BLOCK = R"GLSL(
const float P_PLANET_R = 1.0;
const float P_AERO_BL_H = 0.00008;
const float P_AERO_BL_W = 0.4;
const float P_OZONE_CENTER = 0.00235;
const float P_OZONE_WIDTH = 0.00126;
const float P_CH4_H = 0.0025;
const float P_MIE_G = 0.76;
const float P_MIE_G_MARS = 0.65;
// 优化：真实太阳角半径约 0.266°（0.00465 rad）。原来盘半径 0.01 + 日晕 sigma 0.04（约 2.3°）
// 叠上 bloom 会变成一大团高斯模糊球，行星遮挡太阳时边界极糊；现收窄到写实日面 + 很窄的日冕晕。
const float P_SUN_ANGULAR_R = 0.0055;
const float P_SUN_DISK_EDGE = 0.0006;
const float P_SUN_HALO_SIGMA = 0.011;
const float P_SUN_HALO_GAIN = 0.045;
const float P_SUN_HALO_POW = 2.4;
const float P_EVO_SPEED = 0.008;
const float P_EVO_LIFT = 0.06;
const float P_EVO_LIFT_FREQ = 0.7;
const float P_EVO_SHEAR = 0.35;
const float P_ADVECT_AMP = 0.05;
const float P_ADVECT_DT = 1.0;
const float P_ADVECT_FREQ = 1.5;
const float P_ADVECT_EPS = 0.15;
const float P_ADVECT_UP = 0.0008;
const float P_AIRGLOW_H = 0.003;
const float P_POWDER_K = 2.0;
const float P_SILVER_POW = 8.0;
const float P_SILVER_GAIN = 2.5;
const float P_CLOUD_GF = 0.85;
const float P_CLOUD_GB = -0.30;
const float P_CLOUD_WF = 0.50;
const float P_CLOUD_WB = 0.25;
const float P_CLOUD_WI = 0.25;
const float P_MS_ENERGY2 = 0.6;
const float P_MS_ENERGY3 = 0.3;
const float P_MS_FALLOFF = 0.5;
// B2 大气多散射近似：把被散射出直射光的那部分能量 (1 - Tsun) 重新当成各向同性漫射光，
// 高阶项按几何级数折算：gain = SHARE / (1 - R)。数值由画面亮度/蓝红比实测标定。
const float P_MS_ATMO_R = 0.45;
const float P_MS_ATMO_SHARE = 0.60;
const float P_H_LUT_MAX = 0.030;
const float P_CLOUD_PROFILE_BOTTOM = 0.15;
const float P_CLOUD_PROFILE_EXP = 0.5;
const float P_SHADOW_JITTER = 0.001;
// E2：E1 把噪声烘焙搬到 GPU、E3 让云密度按天气图分区（空区提前返回）后，
// 把主步进 64→96、光照步进 8→12，云的垂直层次和软阴影更细腻。
const float P_STEPS_VIEW = 96.0;
const float P_STEPS_LIGHT = 12.0;
const float P_DIST_MAX = 0.40;
const vec3 P_ATMOS_TOP = vec3(1.016, 1.012, 1.030);
// E3：地球云层底从 1.0005 下探到 1.0002（约 1.3km），给低层海洋层积云/陆地积云留出高度；
// 火星 / 土卫六维持原值不动。
const vec3 P_CLOUD_BOTTOM = vec3(1.0002, 1.0005, 1.0010);
const vec3 P_CLOUD_TOP = vec3(1.0030, 1.0020, 1.0040);
const vec3 P_H_RAYLEIGH = vec3(0.00126, 0.0015, 0.0025);
const vec3 P_H_MIE = vec3(0.000188, 0.0002, 0.0004);
const vec3 P_BETA_O = vec3(10.0, 12.0, 2.0);
const vec3 P_BETA_R = vec3(36.9, 86.0, 210.9);
const vec3 P_BETA_R_MARS = vec3(2.5, 5.7, 14.0);
const vec3 P_BETA_R_TITAN = vec3(50.0, 55.0, 60.0);
// B1 降米氏：地球 betaMExt()/betaMSca() 只取 [0] 这一档（灰），旧值 133.8 / 120.4
// 把天空糊成灰白雾、把蓝色光晕冲掉；现在降到 30 / 25，让瑞利散射的蓝色主导边缘光晕。
// 火星 / 土卫六用各自独立常量，不受影响。
const vec3 P_BETA_M_EXT = vec3(30.0, 30.0, 400.0);
const vec3 P_BETA_M_SCA = vec3(25.0, 25.0, 360.0);
const vec3 P_BETA_M_EXT_MARS = vec3(35.0, 60.0, 120.0);
const vec3 P_BETA_M_SCA_MARS = vec3(30.0, 25.0, 15.0);
const vec3 P_BETA_M_EXT_TITAN = vec3(380.0, 480.0, 700.0);
const vec3 P_BETA_M_SCA_TITAN = vec3(360.0, 260.0, 140.0);
const vec3 P_CH4_BETA = vec3(80.0, 20.0, 4.0);
const vec3 P_SUN_ILLUM = vec3(10.0, 10.0, 10.0);
const vec3 P_EVO_DRIFT = vec3(0.3, 0.2, 0.1);
const vec3 P_EVO_DRIFT_B = vec3(-0.21, 0.13, 0.17);
const vec3 P_ADVECT_DRIFT = vec3(0.3, 0.2, 0.1);
const vec3 P_AIRGLOW = vec3(0.001, 0.0025, 0.004);
const vec3 P_CLOUD_COVER = vec3(0.5, 0.05, 0.7);
const vec3 P_CLOUD_SIGMA = vec3(1000.0, 300.0, 800.0);
const vec2 P_CLOUD_TYPE_T = vec2(0.35, 0.70);
const vec3 P_CLOUD_TYPE_DENS = vec3(1.25, 1.0, 0.40);
const vec3 P_CLOUD_TYPE_GF = vec3(0.75, 0.85, 0.92);
const vec3 P_GROUND_ALBEDO = vec3(0.06, 0.06, 0.06);
const vec3 P_GROUND_ALBEDO_MARS = vec3(0.12, 0.075, 0.050);
const vec3 P_GROUND_ALBEDO_TITAN = vec3(0.10, 0.06, 0.03);
const vec3 P_FBM_FREQ = vec3(1.1, 2.2, 4.4);
const vec3 P_FBM_W = vec3(1.0, 0.5, 0.25);
const vec2 P_EROSION_STRENGTH = vec2(0.55, 0.15);
)GLSL";

// ---- shader 头部 / 顶点着色器（460 core） ----
static const char* HEADER = "#version 460 core\n\n";
static const char* VS = R"GLSL(
#version 460 core
layout(location = 0) in vec2 aPos;
void main() { gl_Position = vec4(aPos, 0.0, 1.0); }
)GLSL";

// ---- 纹理单元 ----
// 0~4 地球，5~7 火星，8~10 土卫六（每颗星一套：颜色 / 地形浮雕 / 海陆掩膜）
enum {
    NOISE_UNIT = 0, ACCUM_UNIT = 1,
    GROUND_UNIT = 2, TOPO_UNIT = 3, MASK_UNIT = 4,
    GROUND_UNIT_MARS = 5, TOPO_UNIT_MARS = 6, MASK_UNIT_MARS = 7,
    GROUND_UNIT_TITAN = 8, TOPO_UNIT_TITAN = 9, MASK_UNIT_TITAN = 10,
    BLUE_NOISE_UNIT = 11,  // A2 蓝噪声 LUT（128×128 RGBA8）
    WORLEY_UNIT = 12,      // E1/E3 compute 烘焙的 128³ Worley（F1/F2/F2-F1/胞格随机）
    WEATHER_UNIT = 13,     // E3 天气图（1024×512 RGBA8）
    SCATTER_LUT_UNIT = 14, // D1 compute 烘焙的大气透射率/散射 LUT（64 角 × 256 高 RGBA16F）
    CLOUD_SHADOW_UNIT = 15, // D1 附加 compute 烘焙的云层太阳阴影 LUT（256 经 × 128 纬 × 24 高 RGBA16F）
    // 阶段 G 后处理专用单元（16~19）：不占用主渲染 0~15，避免把主 pass 的贴图绑掉
    POST_TEX_UNIT = 16,     // resolve / bloom / display 的单张输入（HDR 或上一级 bloom）
    POST_DOWN_UNIT = 17,    // bloom 上采样时当前级 down；display 的 bloom 输出
    COLOR_LUT_UNIT = 18,    // G2 32³ 色彩分级 3D LUT
    POST_SCRATCH_UNIT = 19  // 重建后处理 FBO 纹理时的临时绑定单元
};

// ---- 全局渲染状态 ----
static GLuint progAccum = 0, progDisplay = 0;
static GLuint progResolve = 0, progBloom = 0;   // G1：HDR 解析 + Bloom 管线
static GLuint quadVAO = 0, quadVBO = 0;
static GLuint noiseTex = 0, groundTex = 0, topoTex = 0, maskTex = 0;
static GLuint groundTexMars = 0, topoTexMars = 0, maskTexMars = 0;
static GLuint groundTexTitan = 0, topoTexTitan = 0, maskTexTitan = 0;
static GLuint blueNoiseTex = 0;
static GLuint worleyTex = 0;    // E1：128³ Worley 体纹理
static GLuint weatherTex = 0;   // E3：1024×512 天气图
// 第 9 轮：天气图改为「每颗星球一张专属图 + 自定义按种子随机」——CPU 生成后 glTexSubImage2D 重传
static const int WEATHER_W = 1024, WEATHER_H = 512;
static std::vector<unsigned char> weatherEarthBuf;   // assets/weather_1024x512.bin 原始字节（地球 E3 用）
static std::vector<unsigned char> weatherProdBuf;    // 程序化生成结果缓冲
static bool weatherKeyEarth = true;                  // 当前纹理是否就是地球原图（makeTex2D 启动时装的）
static uint32_t weatherKeyStyle = 0xFFFFFFFFu;
static uint32_t weatherKeySeed = 0xFFFFFFFFu;
// D1：大气透射率/散射 LUT（compute 烘焙，参数变化时自动重烘）
static GLuint scatterLUTTex = 0;
static GLuint scatterLUTProg = 0;
static int lutBakedPreset = -1;
static int lutBakedProfile = -1;
static float lutBakedMie = -1e9f, lutBakedH = -1e9f;
static int lutBakeCount = 0;
static double lutLastBakeMs = 0.0;
// D1 附加：云层太阳阴影 3D LUT（compute 烘焙，影响云影的参数变化时重烘）
static const int SHADOW_W = 256, SHADOW_H = 128, SHADOW_D = 24;
static GLuint cloudShadowTex = 0;
static GLuint cloudShadowProg = 0;
static bool cloudShadowReady = false;
static int shadowBakedPreset = -1, shadowBakedSteps = -1, shadowBakedProfile = -1;
static float shadowBakedCover = -1e9f, shadowBakedRot = -1e9f, shadowBakedSigma = -1e9f;
static float shadowBakedSun[3] = {1e9f, 1e9f, 1e9f};
static double shadowBakedTime = -1e9;
static int shadowBakeCount = 0;
static double shadowLastBakeMs = 0.0;
// 阶段 G：HDR 解析图 + Bloom 多级降采样/上采样 + 色彩分级 LUT
static const int BLOOM_LEVELS = 6;
static GLuint hdrTex = 0, hdrFBO = 0;
static GLuint bloomDownTex[BLOOM_LEVELS] = {0}, bloomDownFBO[BLOOM_LEVELS] = {0};
static GLuint bloomUpTex[BLOOM_LEVELS] = {0}, bloomUpFBO[BLOOM_LEVELS] = {0};
static GLuint colorLUTTex = 0, colorLUTProg = 0;
static const int COLOR_LUT_SIZE = 32;
// G1/G2 可调参数（面板滑杆给的是倍率/强度，uniform 里乘基础量）
static float bloomGain = 1.0f, vignetteGain = 1.0f, grainGain = 1.0f, gradeStrength = 1.0f;
static const float BLOOM_BASE_INTENSITY = 0.26f;
static const float VIGNETTE_BASE = 0.22f;
static const float GRAIN_BASE = 0.024f;
static GLuint accumTex[2] = {0, 0}, accumFBO[2] = {0, 0};
static GLuint screenTex = 0, screenFBO = 0;
static int cur = 0;
static int frame = 0;            // 时间累积（TAA）已累积帧数：交互时清零，只影响抗锯齿平均
static double gTime = 0.0;       // 真实经过的秒数（QPC 累加）：云演化用，交互不清零
static float planetRot = 0.0f;        // 星球自转角（弧度，绕世界 Y 轴）
static float prevPlanetRot = 0.0f;    // 上一帧自转角：TAA 运动重投影用
static float planetRotSpeed = 3.0f;   // 自转角速度（度/秒），默认 3°/s ≈ 2 分钟一圈
#ifndef ACCUM_MAX
#define ACCUM_MAX 64             // 累积窗口上限（帧）：到顶后变固定窗口滑动平均，避免拖影/冻住
#endif
static int renderW = 0, renderH = 0;   // 渲染分辨率（= 窗口 × renderScale）
static int winW = 0, winH = 0;         // 窗口客户区大小

// 相机状态（P0：Orbit / FreeFly / Surface / Cine 四模式；第 6 轮追加 CloudSkim 掠云）
// Orbit 保留旧版 dist/yaw/pitch/lookTilt/pan 轨道机位，保证 --shot 与旧预设可回归。
enum class CamMode { Orbit, FreeFly, Surface, Cine, CloudSkim };
static CamMode camMode = CamMode::Orbit;
static float camFovDeg = 45.0f;
static float yaw = 0.0f, pitch = 0.0f, dist = 2.6f, lookTilt = 0.0f;
static v3 pan = {0, 0, 0};
static const float MIN_R = 1.0003f, MAX_R = 8.0f, FLY_SPEED = 0.04f;
static const float PI = 3.14159265359f;

// FreeFly：真正六自由度，位置世界坐标 + 四元数姿态（鼠标转头不改变位置）
static v3 freePos = {2.6f, 0.0f, 0.0f};
static quat freeQ = {1, 0, 0, 0};

// Surface：星球固连锚点（经纬度用 double，高度用米）+ 本地朝向
static double surfLatDeg = 0.0, surfLonDeg = 0.0, surfAltM = 1.7;
static float surfHeadingDeg = 0.0f, surfPitchDeg = 20.0f, surfRollDeg = 0.0f;
static const double SURF_MIN_ALT_M = 0.5;      // P0 最小眼高；P1 局部坐标后彻底稳定
// CloudSkim 掠云：（沿用 surfLatDeg/surfLonDeg/surfAltM/surfHeadingDeg/surfPitchDeg 作为机位锚点）
static float skimHeightNorm = 0.5f;            // 0 云底以下 / 0.25 云内中部 / 0.5 云顶 / 1 云顶上方一个云厚
static float skimSpeedKmh = 300.0f;            // 掠飞线速度 km/h
static const float SKIM_SPEED_MAX = 20000.0f;   // 第 7 轮：上限 2000 → 20000 km/h（面板用对数刻度）
static const float SKIM_SPEED_MIN = 5.0f;       // 对数滑块下限（5 km/h ≈ 悬停）；0 由键盘/CLI 可设
static const float SKIM_HEIGHT_DEFAULT = 0.5f, SKIM_SPEED_DEFAULT = 300.0f;
static bool g_autoShotActive = false;         // 截图/录制模式：冻结掠云推进
static const float PLANET_R_KM[5] = {6371.0f, 3389.5f, 2574.7f, 6052.0f, 4200.0f};
static float prevTanHalfFov = tanf(45.0f * PI / 360.0f);

// P1：近地局部坐标帧（相机离地 < 100 km 时启用；公里为单位，double 几何求交）
struct NearFrameData {
    bool enabled = false;
    v3 right = {1, 0, 0}, up = {0, 1, 0}, south = {0, 0, 1};
    float altKm = 0.0f, rKm = 6371.0f;
    float localSunSin = 0.0f;
    v3 camFwdL = {0, 0, -1}, camRightL = {1, 0, 0}, camUpL = {0, 1, 0};
    bool camLocalValid = false;
    // 14：上一帧相机基（局部帧分量）+ 上一帧眼高，供贴地局部平面重投影
    v3 prevCamFwdL = {0, 0, -1}, prevCamRightL = {1, 0, 0}, prevCamUpL = {0, 1, 0};
    float histAltKm = 0.0f;
    bool moving = false;
    bool localMoving = false;    // H0：相对地表的真实位姿变化（不含随星自转），供 TAA 判定
    v3 prevUp = {0, 1, 0};
    float prevAltKm = 0.0f;
    double prevLatDeg = 0.0, prevLonDeg = 0.0, prevAltM = 0.0;
    float prevHeadingDeg = 0.0f, prevPitchDeg = 0.0f, prevRollDeg = 0.0f;
};
static NearFrameData gNear;
static const double NEAR_ALT_MAX_M = 100000.0;

// 太阳（方位角固定，仰角可调）
static float sunAz = 0.0f, sunElDeg = 21.0f;
static v3 sunDir = {0.0f, 0.0f, 0.0f};

// 运行时参数
static int planetPreset = 0;
static int debugView = 0;
static float cloudCover = 0.5f;
static int stepsView = 96, stepsLight = 12;   // E2：主步进 96 / 光照步进 12
static float exposure = 1.0f;
static bool autoExposureNear = true;   // P1 Surface 近地自动曝光（低太阳高度抬高曝光；手动调曝光后关闭）
static float groundAlbedoScale = 1.0f;   // Blue Marble 真彩色已到位，回到 1.0
// 组分倍率（R7，默认 1.0 = 原值）
static float atmoMieScale = 1.0f, atmoHScale = 1.0f, cloudSigmaScale = 1.0f;
static float cloudPhaseG = 1.0f, powderK = 1.0f, silverGain = 1.0f;

// 动态分辨率
static float renderScale = 1.0f, scaleTarget = 1.0f;
static float emaMs = 0.0f;
static int samplesSinceEval = 0, skipSamples = 0;
// H0/H1：分辨率/质量档与时间尺度控制
static bool scaleLocked = false;             // 手动锁定内部渲染比例（质量档）
static int targetFps = 0;                    // 目标帧率（0=关闭；>0 时 autoScale 按 1000/fps 预算调内部比例）
static float lockedScale = 1.0f;             // 锁定时的 renderScale
static int surfaceClockMode = 1;             // 0 真实 1× / 1 沉浸 60× / 2 演示 720×
static float weatherDriftScale = 1.0f;       // 天气图漂移相对原版的倍率（地面默认远小于 1）
static const float CLOCK_SPEED_DPS[3] = {0.00417f, 0.25f, 3.0f};
static const float CLOCK_WEATHER_SCALE[3] = {0.00035f, 0.02f, 1.0f};
static int cliResW = 1280, cliResH = 720;
static float cliRenderScale = -1.0f;         // <0 表示自动
static bool g_useUpscaleShader = false;
static GLuint progUpscale = 0;
static GLint locUpSrc = -1, locUpSrcSize = -1, locUpDstSize = -1, locUpSharpen = -1;

// 自动运镜
static int autoMode = 0;         // 0 手动 / 1 环绕 / 2 俯冲 / 3 一镜到底
static float autoPhase = 0.0f;
static int autoHold = 0;

// 截图
static bool pendingShot = false;

// 星球预设（H3 扩展：地球 / 火星 / 土卫六 / 金星 / 自定义实验室）
struct Preset { float dist, yawDeg, pitchDeg; };
static const Preset PRESETS[5] = {
    {2.6f, -160, 0},   // 地球
    {2.4f, 28, 18},    // 火星
    {3.0f, 28, 20},    // 土卫六
    {2.7f, 35, 12},    // 金星
    {2.8f, 30, 15},    // 自定义星球实验室
};
static const float CLOUD_COVER[5] = {0.5f, 0.09f, 0.45f, 0.86f, 0.50f};   // 第 9 轮：火星云量 0.18→0.09（实拍天空基本干净，只留稀薄冰云丝）

// ---- H3/H4：统一 PlanetProfile（数据驱动星球大气/云/地表参数）----
struct PlanetProfile {
    v3 betaR, mieExt, mieSca;          // 散射/消光系数（行星半径^-1；Earth 与旧常量逐位一致）
    float atmTop;                      // 大气顶半径（R=1）
    float mieG, hRayleigh, hMie;       // 米氏相函数 g、瑞利/米氏标高（R=1）
    float ozoneScale, aeroBL;          // 臭氧缩放 / 地球边界层气溶胶开关
    v3 absorb; float absorbH;          // 吸收气体（土卫六 CH4、自定义金属蒸气等）
    float hazeTau, hazeH, hazeG;       // 额外霾层（沙尘 / tholin / 硫酸雾）
    v3 hazeColor;
    int cloudStyle;                    // 0=地球 E3, 1=火星冰云/沙尘, 2=土卫六甲烷积云, 3=金星硫酸云盖, 4=自定义/金属云
    float cloudBottom, cloudTop;       // 云底/云顶（R=1）
    v3 cloudSigma; float cloudG;       // 云消光系数（RGB）、前向散射 g
    v3 cloudTint; int texPreset;       // 云染色、地表贴图基底（0 地球 / 1 火星 / 2 土卫六）
    v3 groundAlbedo;                   // 地表反照率缩放
    v3 skyZen, skyHor; int liquidType; // 近地天空/环境反射色、液态类型（0 水/无，1 甲烷烃海）
    int weatherSeed;                   // 第 9 轮：自定义星球的云层纹理种子（程序化天气图，每颗星一张专属图）
};
static PlanetProfile gProfiles[5];
static PlanetProfile customProfile;
static int profileVersion = 1;
// 第 9 轮：星球实验室随机骰子
static uint32_t labDiceSeed = 0;
static std::mt19937 g_labRng;
static const uint32_t CUSTOM_DEFAULT_WEATHER_SEED = 20261218u;

static void initProfiles() {
    const float R_MARS = 3389.5f, R_TITAN = 2574.7f, R_VENUS = 6052.0f;
    // 0 地球：全部与旧硬编码常量一致（保证原版回归 MAE 0）
    gProfiles[0] = PlanetProfile{
        {36.9f, 86.0f, 210.9f}, {30.0f, 30.0f, 30.0f}, {25.0f, 25.0f, 25.0f},
        1.016f, 0.76f, 0.00126f, 0.000188f, 1.0f, 1.0f,
        {0.0f, 0.0f, 0.0f}, 0.0025f, 0.0f, 0.001f, 0.76f, {1.0f, 1.0f, 1.0f},
        0, 1.0002f, 1.0030f, {1000.0f, 1000.0f, 1000.0f}, 0.75f, {1.0f, 1.0f, 1.0f}, 0,
        {0.06f, 0.06f, 0.06f}, {0.12f, 0.28f, 0.58f}, {0.625f, 0.80f, 1.0f}, 0, 0
    };
    // 1 火星：100 km 大气、12~30 km 水冰卷云 + 沙尘霾、赭红地表
    // 第 9 轮：按 NASA 实拍（PIA26644/PIA25821）重调——黄白尘霾天空、稀薄水冰云丝
    gProfiles[1] = PlanetProfile{
        {2.5f, 5.7f, 14.0f}, {16.0f, 22.0f, 30.0f}, {24.0f, 22.0f, 17.0f},
        1.0f + 100.0f / R_MARS, 0.72f, 0.0030f, 0.0035f, 0.0f, 0.0f,
        {0.0f, 0.0f, 0.0f}, 0.005f, 2.60f, 0.020f, 0.55f, {0.98f, 0.90f, 0.76f},
        1, 1.0f + 12.0f / R_MARS, 1.0f + 30.0f / R_MARS, {150.0f, 145.0f, 140.0f}, 0.70f,
        {0.98f, 0.97f, 0.94f}, 1, {0.160f, 0.080f, 0.045f}, {0.70f, 0.60f, 0.48f}, {0.95f, 0.86f, 0.70f}, 0, 0
    };
    // 2 土卫六：~360 km 厚橙色 tholin 霾、15~30 km 甲烷对流云、液态甲烷湖镜面
    gProfiles[2] = PlanetProfile{
        {15.0f, 18.0f, 22.0f}, {55.0f, 68.0f, 100.0f}, {44.0f, 28.0f, 13.0f},
        1.10f, 0.78f, 0.008f, 0.015f, 0.0f, 0.0f,
        {40.0f, 10.0f, 2.0f}, 0.008f, 1.0f, 0.030f, 0.70f, {1.0f, 0.55f, 0.20f},
        2, 1.0f + 15.0f / R_TITAN, 1.0f + 30.0f / R_TITAN, {420.0f, 400.0f, 360.0f}, 0.72f,
        {1.0f, 0.92f, 0.78f}, 2, {0.14f, 0.088f, 0.050f}, {0.42f, 0.22f, 0.08f}, {0.95f, 0.52f, 0.20f}, 1, 0
    };
    // 3 金星：~240 km 浓厚 CO2/硫酸雾、45~70 km 全球硫酸云盖（淡黄奶油色）
    gProfiles[3] = PlanetProfile{
        {12.0f, 10.0f, 8.0f}, {80.0f, 100.0f, 150.0f}, {90.0f, 100.0f, 110.0f},
        1.0f + 240.0f / R_VENUS, 0.76f, 0.003f, 0.006f, 0.0f, 0.0f,
        {0.0f, 0.0f, 0.0f}, 0.005f, 1.2f, 0.020f, 0.76f, {1.0f, 0.90f, 0.58f},
        3, 1.0f + 45.0f / R_VENUS, 1.0f + 70.0f / R_VENUS, {90.0f, 84.0f, 74.0f}, 0.78f,
        {1.0f, 0.95f, 0.78f}, 1, {0.32f, 0.14f, 0.045f}, {0.80f, 0.58f, 0.30f}, {1.0f, 0.86f, 0.56f}, 0, 0
    };
    customProfile = gProfiles[2];                 // 自定义默认从土卫六起步，方便拖参数
    customProfile.cloudStyle = 4;                 // 自定义默认走通用穹顶积云
    // 默认展示一个紫青色异星世界，方便用户一眼看出自定义能力
    customProfile.betaR = {24.0f, 18.0f, 40.0f};
    customProfile.mieExt = {26.0f, 30.0f, 46.0f};
    customProfile.mieSca = {24.0f, 26.0f, 38.0f};
    customProfile.atmTop = 1.0f + 160.0f / R_TITAN;
    customProfile.absorb = {8.0f, 4.0f, 20.0f};
    customProfile.hazeTau = 1.2f;
    customProfile.hazeColor = {0.42f, 0.30f, 0.85f};
    customProfile.cloudTint = {0.88f, 0.94f, 1.08f};
    customProfile.groundAlbedo = {0.075f, 0.062f, 0.115f};
    customProfile.skyZen = {0.16f, 0.10f, 0.38f};
    customProfile.skyHor = {0.62f, 0.38f, 0.82f};
    customProfile.weatherSeed = (int)CUSTOM_DEFAULT_WEATHER_SEED;
    gProfiles[4] = customProfile;
}
static int clampPlanetPreset(int p) { return p < 0 ? 0 : (p > 4 ? 4 : p); }
static PlanetProfile currentProfile() {
    return planetPreset == 4 ? customProfile : gProfiles[clampPlanetPreset(planetPreset)];
}

// uniform 位置
struct Uniforms {
    GLint uResolution, uCamPos, uCamRight, uCamUp, uCamForward, uTanHalfFov, uAspect;
    // [C2] TAA 运动重投影：上一帧相机基向量
    GLint uPrevCamPos, uPrevCamRight, uPrevCamUp, uPrevCamForward, uPrevTanHalfFov, uPrevAspect;
    GLint uSunDir, uSunIllum, uExposure, uFrame, uTime, uPlanetRot, uPrevPlanetRot, uAccumMax, uDebugView, uStepsView, uStepsLight;
    GLint uCloudCover, uPlanetPreset;
    GLint uAtmoMieScale, uAtmoHScale, uCloudSigmaScale, uCloudPhaseG, uPowderK, uSilverGain, uGroundAlbedoScale;
    GLint uNoise, uGroundTex, uTopoTex, uLandMask, uAccum;
    GLint uGroundTexMars, uTopoTexMars, uLandMaskMars;
    GLint uGroundTexTitan, uTopoTexTitan, uLandMaskTitan;
    GLint uBlueNoise;
    GLint uWorley, uWeather, uScatterLUT, uCloudShadow;
    // 阶段 G 后处理 uniform（只有 resolve / display 程序会命中对应位置）
    GLint uHdr, uBloom, uColorLUT, uBloomIntensity, uVignette, uGrain, uGrade, uPostOn;
};
static Uniforms U_acc, U_res, U_disp;

struct BloomUniforms {
    GLint uSrc, uDown, uResolution, uTexelSize, uMode, uThreshold, uKnee, uScatter;
};
static BloomUniforms UB;

static GLint loc(GLuint p, const char* n) { return glGetUniformLocation(p, n); }

static void grabUniforms(GLuint p, Uniforms& u) {
    u.uResolution = loc(p, "uResolution");
    u.uCamPos = loc(p, "uCamPos");
    u.uCamRight = loc(p, "uCamRight");
    u.uCamUp = loc(p, "uCamUp");
    u.uCamForward = loc(p, "uCamForward");
    u.uPrevCamPos = loc(p, "uPrevCamPos");
    u.uPrevCamRight = loc(p, "uPrevCamRight");
    u.uPrevCamUp = loc(p, "uPrevCamUp");
    u.uPrevCamForward = loc(p, "uPrevCamForward");
    u.uPrevTanHalfFov = loc(p, "uPrevTanHalfFov");
    u.uPrevAspect = loc(p, "uPrevAspect");
    u.uTanHalfFov = loc(p, "uTanHalfFov");
    u.uAspect = loc(p, "uAspect");
    u.uSunDir = loc(p, "uSunDir");
    u.uSunIllum = loc(p, "uSunIllum");
    u.uExposure = loc(p, "uExposure");
    u.uFrame = loc(p, "uFrame");
    u.uTime = loc(p, "uTime");
    u.uPlanetRot = loc(p, "uPlanetRot");
    u.uPrevPlanetRot = loc(p, "uPrevPlanetRot");
    u.uAccumMax = loc(p, "uAccumMax");
    u.uDebugView = loc(p, "uDebugView");
    u.uStepsView = loc(p, "uStepsView");
    u.uStepsLight = loc(p, "uStepsLight");
    u.uCloudCover = loc(p, "uCloudCover");
    u.uPlanetPreset = loc(p, "uPlanetPreset");
    u.uAtmoMieScale = loc(p, "uAtmoMieScale");
    u.uAtmoHScale = loc(p, "uAtmoHScale");
    u.uCloudSigmaScale = loc(p, "uCloudSigmaScale");
    u.uCloudPhaseG = loc(p, "uCloudPhaseG");
    u.uPowderK = loc(p, "uPowderK");
    u.uSilverGain = loc(p, "uSilverGain");
    u.uGroundAlbedoScale = loc(p, "uGroundAlbedoScale");
    u.uNoise = loc(p, "uNoise");
    u.uGroundTex = loc(p, "uGroundTex");
    u.uTopoTex = loc(p, "uTopoTex");
    u.uLandMask = loc(p, "uLandMask");
    u.uAccum = loc(p, "uAccum");
    u.uGroundTexMars = loc(p, "uGroundTexMars");
    u.uTopoTexMars = loc(p, "uTopoTexMars");
    u.uLandMaskMars = loc(p, "uLandMaskMars");
    u.uGroundTexTitan = loc(p, "uGroundTexTitan");
    u.uTopoTexTitan = loc(p, "uTopoTexTitan");
    u.uLandMaskTitan = loc(p, "uLandMaskTitan");
    u.uBlueNoise = loc(p, "uBlueNoise");
    u.uWorley = loc(p, "uWorley");
    u.uWeather = loc(p, "uWeather");
    u.uScatterLUT = loc(p, "uScatterLUT");
    u.uCloudShadow = loc(p, "uCloudShadow");
    u.uHdr = loc(p, "uHdr");
    u.uBloom = loc(p, "uBloom");
    u.uColorLUT = loc(p, "uColorLUT");
    u.uBloomIntensity = loc(p, "uBloomIntensity");
    u.uVignette = loc(p, "uVignette");
    u.uGrain = loc(p, "uGrain");
    u.uGrade = loc(p, "uGrade");
    u.uPostOn = loc(p, "uPostOn");
}

// ---- 相机（P0：Orbit / FreeFly / Surface / Cine） ----
struct Basis { v3 pos, fwd, right, up; };
static Basis prevBasis = {{0, 0, 0}, {0, 0, -1}, {1, 0, 0}, {0, 1, 0}};
static float prevAspect = 1.0f;

static float planetRadiusKm() {
    int p = planetPreset < 0 ? 0 : (planetPreset > 4 ? 4 : planetPreset);
    return PLANET_R_KM[p];
}
// 地面以上最小安全高度对应的半径（行星半径单位）
static float surfaceMinR() {
    return 1.0f + (float)(SURF_MIN_ALT_M / ((double)planetRadiusKm() * 1000.0));
}

// 旧轨道相机：保持与 P0 前逐像素一致，--shot 与预设回归依赖它
static Basis orbitBasis() {
    float cp = cosf(pitch), sp = sinf(pitch);
    v3 pos = { dist * cp * cosf(yaw) + pan.x, dist * sp + pan.y, dist * cp * sinf(yaw) + pan.z };
    float r = len3(pos); if (r < 1e-6f) r = 1e-6f;
    if (r < MIN_R || r > MAX_R) {
        float s = (r < MIN_R ? MIN_R : MAX_R) / r;
        pos = pos * s;
    }
    v3 toCenter = norm3(v3{-pos.x, -pos.y, -pos.z});
    v3 right0 = norm3(cross3(toCenter, v3{0, 1, 0}));
    v3 up0 = cross3(right0, toCenter);
    v3 fwd = norm3(lerp3(toCenter, right0, lookTilt));
    v3 up = up0;
    v3 right = norm3(cross3(fwd, up));
    return {pos, fwd, right, up};
}

// FreeFly：位置任意（半径 clamp 到地面以上 ~0.5m 到 8R），姿态完全由四元数决定
static v3 freeClampPos(v3 p) {
    float r = len3(p); if (r < 1e-6f) r = 1e-6f;
    float lo = surfaceMinR();
    if (r < lo || r > MAX_R) {
        float s = (r < lo ? lo : MAX_R) / r;
        p = p * s;
    }
    return p;
}
static Basis freeBasis() {
    freePos = freeClampPos(freePos);
    v3 fwd = qRot(freeQ, v3{0, 0, -1});
    v3 up = qRot(freeQ, v3{0, 1, 0});
    v3 right = qRot(freeQ, v3{1, 0, 0});
    return {freePos, norm3(fwd), norm3(right), norm3(up)};
}

// Surface：星球固连 (lat, lon, altM) 锚点 + 本地 heading/pitch/roll
// heading=0 朝纬度增大方向（北），heading 增大=向右转；pitch 增大=抬头；roll 绕视线滚转。
struct SurfaceFrame {
    v3 np, northp, rightp;   // 星球固连：法线 / 北向 / 面向北时的右向
    v3 nw, northw, rightw;   // 旋转到世界
};
// P3 观景台锚点：南加州/下加利福尼亚沿岸（陆地在东、太平洋在西，适合晨昏构图与云顶俯掠）
static const double SCENE_ANCHOR_LAT = 31.0;
static const double SCENE_ANCHOR_LON = -116.2;
static v3 sceneAnchorP() {
    float latR = (float)SCENE_ANCHOR_LAT * PI / 180.0f;
    float lonR = (float)SCENE_ANCHOR_LON * PI / 180.0f;
    float cl = cosf(latR), sl = sinf(latR), co = cosf(lonR), so = sinf(lonR);
    return v3{cl * co, sl, -cl * so};
}

static SurfaceFrame surfaceFrameAt(double latDeg, double lonDeg) {
    float latR = (float)latDeg * PI / 180.0f;
    float lonR = (float)lonDeg * PI / 180.0f;
    float cl = cosf(latR), sl = sinf(latR), co = cosf(lonR), so = sinf(lonR);
    // 经度向东为正：lon=+90°E 落在 -Z，北向朝纬度增大，rightp=cross(northp,np) 指向东
    v3 np = {cl * co, sl, -cl * so};
    v3 northp = {-sl * co, cl, sl * so};
    v3 rightp = norm3(cross3(northp, np));
    return {np, northp, rightp, rotY(np, planetRot), rotY(northp, planetRot), rotY(rightp, planetRot)};
}
static SurfaceFrame surfaceFrame() { return surfaceFrameAt(surfLatDeg, surfLonDeg); }

// P1：按当前相机更新近地局部帧（Surface 用精确双精度高度，FreeFly 用 float 半径估算高度）
static float gNearMoveKm = 0.0f;   // 第 7 轮：近地每帧平移 km（写进 kNearMisc.w → uNearMoveKm）
static void computeNearFrame(const Basis& cb) {
    NearFrameData nf;
    float rKm = planetRadiusKm();
    double altM = -1.0;
    SurfaceFrame sf{};
    bool have = false;
    if ((camMode == CamMode::Surface || camMode == CamMode::Cine || camMode == CamMode::CloudSkim) && surfAltM >= 0.0 && surfAltM <= NEAR_ALT_MAX_M) {
        sf = surfaceFrame();
        altM = surfAltM;
        have = true;
    } else if (camMode == CamMode::FreeFly) {
        float r = len3(cb.pos);
        double a = ((double)r - 1.0) * (double)rKm * 1000.0;
        if (r > 0.0f && a >= 0.0 && a <= NEAR_ALT_MAX_M) {
            v3 np = norm3(rotY(norm3(cb.pos), -planetRot));
            double latD = asinf(clampf(np.y, -1.0f, 1.0f)) * 180.0 / (double)PI;
            double lonD = atan2f(-np.z, np.x) * 180.0 / (double)PI;
            sf = surfaceFrameAt(latD, lonD);
            altM = a;
            have = true;
        }
    }
    if (!have) { gNear = nf; return; }
    nf.enabled = true;
    nf.up = sf.nw;
    nf.right = sf.rightw;        // 本地 +X = 屏幕右向
    nf.south = v3{-sf.northw.x, -sf.northw.y, -sf.northw.z};       // 本地 +Z = 向后（与 right/up 组成右手系），-Z 朝北/前
    nf.altKm = (float)(altM / 1000.0);
    nf.rKm = rKm;
    nf.localSunSin = dot3(nf.up, sunDir);
    // 相机朝向 → 局部帧（x=right,y=up,z=south）：Surface 直接由 heading/pitch/roll 用 double 构造，
    // 避免世界向量点积在大气切线附近把 1e-7 的舍入放大成公里级的求交抖动（地平线竖条）。
    if (camMode == CamMode::Surface || camMode == CamMode::Cine || camMode == CamMode::CloudSkim) {
        const double D2R = 3.14159265358979323846 / 180.0;
        double h = (double)surfHeadingDeg * D2R;
        double pt = (double)surfPitchDeg * D2R;
        double rr = (double)surfRollDeg * D2R;
        double fx = sin(h) * cos(pt), fy = sin(pt), fz = -cos(h) * cos(pt);
        double rx = cos(h), ry = 0.0, rz = sin(h);
        double ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;
        if (fabs(rr) > 1e-12) {
            double c = cos(rr), s = sin(rr);
            double ndr = rx * fx + ry * fy + rz * fz, ndu = ux * fx + uy * fy + uz * fz;
            double nrx = rx * c + (fy * rz - fz * ry) * s + fx * ndr * (1.0 - c);
            double nry = ry * c + (fz * rx - fx * rz) * s + fy * ndr * (1.0 - c);
            double nrz = rz * c + (fx * ry - fy * rx) * s + fz * ndr * (1.0 - c);
            rx = nrx; ry = nry; rz = nrz;
            double nux = ux * c + (fy * uz - fz * uy) * s + fx * ndu * (1.0 - c);
            double nuy = uy * c + (fz * ux - fx * uz) * s + fy * ndu * (1.0 - c);
            double nuz = uz * c + (fx * uy - fy * ux) * s + fz * ndu * (1.0 - c);
            ux = nux; uy = nuy; uz = nuz;
        }
        nf.camFwdL = v3{(float)fx, (float)fy, (float)fz};
        nf.camRightL = v3{(float)rx, (float)ry, (float)rz};
        nf.camUpL = v3{(float)ux, (float)uy, (float)uz};
        nf.camLocalValid = true;
    } else {
        auto dotD = [](const v3& a, const v3& b) {
            return (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z;
        };
        nf.camFwdL = v3{(float)dotD(cb.fwd, nf.right), (float)dotD(cb.fwd, nf.up), (float)dotD(cb.fwd, nf.south)};
        nf.camRightL = v3{(float)dotD(cb.right, nf.right), (float)dotD(cb.right, nf.up), (float)dotD(cb.right, nf.south)};
        nf.camUpL = v3{(float)dotD(cb.up, nf.right), (float)dotD(cb.up, nf.up), (float)dotD(cb.up, nf.south)};
        nf.camLocalValid = true;
    }
    // 14：上一帧相机基（局部帧分量）供 TAA 贴地重投影。Surface/Cine 用上一帧 heading/pitch/roll
    // 按同一公式重建（与当前帧同一局部右手系）；FreeFly 用上一帧世界基投影到当前局部轴。
    // 相机本地姿态变化时，地面/天空内容按局部平面/方向回投到上一帧位置，替代 H0 的同 uv 叠加。
    nf.histAltKm = gNear.altKm;
    if (camMode == CamMode::Surface || camMode == CamMode::Cine || camMode == CamMode::CloudSkim) {
        const double D2R = 3.14159265358979323846 / 180.0;
        double h = (double)gNear.prevHeadingDeg * D2R;
        double pt = (double)gNear.prevPitchDeg * D2R;
        double rr = (double)gNear.prevRollDeg * D2R;
        double fx = sin(h) * cos(pt), fy = sin(pt), fz = -cos(h) * cos(pt);
        double rx = cos(h), ry = 0.0, rz = sin(h);
        double ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;
        if (fabs(rr) > 1e-12) {
            double c = cos(rr), s = sin(rr);
            double ndr = rx * fx + ry * fy + rz * fz, ndu = ux * fx + uy * fy + uz * fz;
            double nrx = rx * c + (fy * rz - fz * ry) * s + fx * ndr * (1.0 - c);
            double nry = ry * c + (fz * rx - fx * rz) * s + fy * ndr * (1.0 - c);
            double nrz = rz * c + (fx * ry - fy * rx) * s + fz * ndr * (1.0 - c);
            rx = nrx; ry = nry; rz = nrz;
            double nux = ux * c + (fy * uz - fz * uy) * s + fx * ndu * (1.0 - c);
            double nuy = uy * c + (fz * ux - fx * uz) * s + fy * ndu * (1.0 - c);
            double nuz = uz * c + (fx * uy - fy * ux) * s + fz * ndu * (1.0 - c);
            ux = nux; uy = nuy; uz = nuz;
        }
        nf.prevCamFwdL = v3{(float)fx, (float)fy, (float)fz};
        nf.prevCamRightL = v3{(float)rx, (float)ry, (float)rz};
        nf.prevCamUpL = v3{(float)ux, (float)uy, (float)uz};
    } else {
        auto dotD = [](const v3& a, const v3& b) {
            return (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z;
        };
        nf.prevCamFwdL = v3{(float)dotD(prevBasis.fwd, nf.right), (float)dotD(prevBasis.fwd, nf.up), (float)dotD(prevBasis.fwd, nf.south)};
        nf.prevCamRightL = v3{(float)dotD(prevBasis.right, nf.right), (float)dotD(prevBasis.right, nf.up), (float)dotD(prevBasis.right, nf.south)};
        nf.prevCamUpL = v3{(float)dotD(prevBasis.up, nf.right), (float)dotD(prevBasis.up, nf.up), (float)dotD(prevBasis.up, nf.south)};
    }
    nf.moving = gNear.enabled &&
                (len3(nf.up - gNear.prevUp) > 1e-7f ||
                 fabsf(nf.altKm - gNear.prevAltKm) > 1e-6f);
    // H0：Camera relative-to-ground motion：Surface/Cine 用星球固连经纬度/眼高/朝向差分，
    // 星球自转本身不再算运动；FreeFly 用世界基变化 + 自转（相机不随星转）。
    if (gNear.enabled) {
        if (camMode == CamMode::Surface || camMode == CamMode::Cine || camMode == CamMode::CloudSkim) {
            nf.localMoving = (fabs(surfLatDeg - gNear.prevLatDeg) > 1e-8 ||
                              fabs(surfLonDeg - gNear.prevLonDeg) > 1e-8 ||
                              fabs(surfAltM - gNear.prevAltM) > 1e-4 ||
                              fabsf(surfHeadingDeg - gNear.prevHeadingDeg) > 1e-4f ||
                              fabsf(surfPitchDeg - gNear.prevPitchDeg) > 1e-4f ||
                              fabsf(surfRollDeg - gNear.prevRollDeg) > 1e-4f);
        } else {
            float camMove = len3(cb.pos - prevBasis.pos) + len3(cb.right - prevBasis.right)
                          + len3(cb.up - prevBasis.up) + len3(cb.fwd - prevBasis.fwd);
            float rotMove = fabsf(planetRot - prevPlanetRot);
            if (rotMove > PI) rotMove = 2.0f * PI - rotMove;
            nf.localMoving = (camMove > 1e-5f || rotMove > 1e-5f);
        }
    }
    nf.prevUp = nf.up;
    nf.prevAltKm = nf.altKm;
    nf.prevLatDeg = surfLatDeg; nf.prevLonDeg = surfLonDeg; nf.prevAltM = surfAltM;
    nf.prevHeadingDeg = surfHeadingDeg; nf.prevPitchDeg = surfPitchDeg; nf.prevRollDeg = surfRollDeg;
    // 第 7 轮：近地相机每帧相对星球的平移量（km）——给 TAA 判高速丢弃历史用（星球自转不算）
    if (gNear.enabled) {
        double mvM = 0.0;
        if (camMode == CamMode::Surface || camMode == CamMode::Cine || camMode == CamMode::CloudSkim) {
            double Rm = (double)planetRadiusKm() * 1000.0;
            double dl = surfLonDeg - gNear.prevLonDeg;
            if (dl > 180.0) dl -= 360.0;
            if (dl < -180.0) dl += 360.0;
            double dn = (surfLatDeg - gNear.prevLatDeg) * (PI / 180.0) * Rm;
            double dr = dl * (PI / 180.0) * Rm * cos((double)surfLatDeg * PI / 180.0);
            double da = surfAltM - gNear.prevAltM;
            mvM = sqrt(dn * dn + dr * dr + da * da);
        } else {
            mvM = (double)len3(cb.pos - prevBasis.pos) * (double)planetRadiusKm() * 1000.0;
        }
        gNearMoveKm = (float)(mvM / 1000.0);
    } else gNearMoveKm = 0.0f;
    gNear = nf;
}
static Basis surfaceBasis() {
    if (surfAltM < SURF_MIN_ALT_M) surfAltM = SURF_MIN_ALT_M;
    if (surfAltM > 8.0 * (double)planetRadiusKm() * 1000.0) surfAltM = 8.0 * (double)planetRadiusKm() * 1000.0;
    SurfaceFrame sf = surfaceFrame();
    double rD = 1.0 + surfAltM / ((double)planetRadiusKm() * 1000.0);
    v3 pos = sf.nw * (float)rD;
    float h = surfHeadingDeg * PI / 180.0f;
    float pt = surfPitchDeg * PI / 180.0f;
    v3 horiz = sf.northw * cosf(h) + sf.rightw * sinf(h);
    v3 fwd = norm3(horiz * cosf(pt) + sf.nw * sinf(pt));
    v3 right = norm3(cross3(horiz, sf.nw));
    v3 up = norm3(cross3(right, fwd));
    if (fabsf(surfRollDeg) > 1e-5f) {
        float rr = surfRollDeg * PI / 180.0f;
        right = rotateAround(right, fwd, rr);
        up = rotateAround(up, fwd, rr);
    }
    return {pos, fwd, right, up};
}

static Basis cameraBasis() {
    if (camMode == CamMode::Orbit) return orbitBasis();
    if (camMode == CamMode::Surface || camMode == CamMode::Cine || camMode == CamMode::CloudSkim) return surfaceBasis();
    return freeBasis();
}

// ---- CloudSkim 掠云：高度按当前星球 profile 的云底/云顶换算，方向沿大圆切向巡航 ----
// h=0 云底以下一半高度；h=0.25 云内中部；h=0.5 云顶；h=1 云顶上方一个云厚
static float skimAltKmFor(float h) {
    PlanetProfile prof = currentProfile();
    float Rkm = planetRadiusKm();
    float base = fmaxf(0.1f, (prof.cloudBottom - 1.0f) * Rkm);
    float top  = fmaxf(base + 0.2f, (prof.cloudTop - 1.0f) * Rkm);
    float mid  = 0.5f * (base + top);
    h = clampf(h, 0.0f, 1.0f);
    float km;
    if (h < 0.25f)     km = 0.5f * base + (mid - 0.5f * base) * (h / 0.25f);
    else if (h < 0.5f) km = mid + (top - mid) * ((h - 0.25f) / 0.25f);
    else               km = top + (top - base) * ((h - 0.5f) / 0.5f);
    return fmaxf(km, 0.35f);   // 不低于贴地安全高度
}
// 当前相机高度相对云层的状态（GBK 字面量，ImGui 显示时走 U8）
static const char* skimAltStateName(float altKm) {
    PlanetProfile prof = currentProfile();
    float Rkm = planetRadiusKm();
    float base = (prof.cloudBottom - 1.0f) * Rkm;
    float top  = (prof.cloudTop - 1.0f) * Rkm;
    if (altKm < base - 1e-3f) return "云下";
    if (fabsf(altKm - top) <= 0.03f * fmaxf(top - base, 1.0f)) return "云顶";
    if (altKm < top) return "云内";
    return "云上";
}
// 每帧：把归一化高度映射到当前星球实际高度；交互模式下沿当前朝向巡航推进锚点（--cam 截图时冻结）
static void cloudSkimTick(float dt) {
    if (camMode != CamMode::CloudSkim) return;
    float altKm = skimAltKmFor(skimHeightNorm);
    double altM = (double)altKm * 1000.0;
    if (altM < SURF_MIN_ALT_M) altM = SURF_MIN_ALT_M;
    surfAltM = altM;
    surfRollDeg = 0.0f;
    if (g_autoShotActive) return;
    if (skimSpeedKmh <= 0.0f) return;
    double dM = (double)skimSpeedKmh * 1000.0 / 3600.0 * (double)dt;
    double radiusM = (double)planetRadiusKm() * 1000.0 + altM;
    float h = surfHeadingDeg * PI / 180.0f;
    double northM = (double)dM * (double)cosf(h);
    double rightM = (double)dM * (double)sinf(h);
    surfLatDeg += northM / radiusM * 180.0 / (double)PI;
    if (surfLatDeg < -89.5) surfLatDeg = -89.5;
    if (surfLatDeg > 89.5) surfLatDeg = 89.5;
    double cosLat = cos(surfLatDeg * (double)PI / 180.0);
    if (cosLat > 0.05) surfLonDeg += rightM / (radiusM * cosLat) * 180.0 / (double)PI;
    while (surfLonDeg > 180.0) surfLonDeg -= 360.0;
    while (surfLonDeg < -180.0) surfLonDeg += 360.0;
}

// [C2] 上一帧相机基向量（TAA 运动重投影用）定义在 cameraBasis 前，供近地运动判定与重投影共用。

// 历史作废：只有画面内容会突变时才清零累积帧号（换星球、调太阳/云量/材质滑块、切通道）。
// 相机移动（拖拽/滚轮/WASD/自动运镜）不再清零 —— 历史由上一帧相机基向量重投影到正确位置，
// 边动边抗锯齿，停下时不用从头攒样本。
static void resetHistory() { frame = 0; }

// 注意：resetHistory() 只把时间累积帧数清零，
// 不影响云演化时间 gTime —— 云的形态由 gTime 决定，拖鼠标/按键/调滑块都不会重置云。
static void resetCloudTime(double t = 0.0) { gTime = t; }

static const char* camModeName(CamMode m) {
    if (m == CamMode::Orbit) return "Orbit";
    if (m == CamMode::FreeFly) return "FreeFly";
    if (m == CamMode::Surface) return "Surface";
    if (m == CamMode::CloudSkim) return "CloudSkim";
    return "Cine";
}

// H0：Surface/Cine/CloudSkim 的交互模式时间尺度：真实 1× / 沉浸 60× / 演示 720×
static void applyClockPreset(int mode, bool updateOrbitSpeed) {
    if (mode < 0) mode = 0; if (mode > 2) mode = 2;
    surfaceClockMode = mode;
    if (updateOrbitSpeed && (camMode == CamMode::Surface || camMode == CamMode::Cine || camMode == CamMode::CloudSkim))
        planetRotSpeed = CLOCK_SPEED_DPS[mode];
}

// 切换相机模式：尽量保持当前位置/朝向连续（进入 Surface 时落到地表眼高）
static void switchCameraMode(CamMode m) {
    if (m == camMode) return;
    Basis cb = cameraBasis();
    if (m == CamMode::FreeFly) {
        freePos = cb.pos;
        freeQ = qFromBasis(cb.right, cb.up, cb.fwd);
    } else if (m == CamMode::Surface || m == CamMode::CloudSkim) {
        // 世界位置 → 星球固连经纬度
        v3 np = norm3(rotY(norm3(cb.pos), -planetRot));
        surfLatDeg = clampf(asinf(clampf(np.y, -1.0f, 1.0f)) * 180.0f / PI, -89.5f, 89.5f);
        surfLonDeg = atan2f(-np.z, np.x) * 180.0f / PI;
        surfAltM = 1.7;                 // 第一版地表眼高（P1 局部坐标继续稳固）
        // 用当前视线投影到锚点切平面，保持朝向大致连续
        SurfaceFrame sf = surfaceFrameAt(surfLatDeg, surfLonDeg);
        v3 northw = sf.northw;
        v3 rightw = sf.rightw;
        float upDot = dot3(cb.fwd, norm3(cb.pos));
        surfPitchDeg = clampf(asinf(clampf(upDot, -1.0f, 1.0f)) * 180.0f / PI, -90.0f, 90.0f);
        v3 horiz = cb.fwd - norm3(cb.pos) * upDot;
        if (len3(horiz) < 1e-4f) horiz = northw;
        horiz = norm3(horiz);
        surfHeadingDeg = atan2f(dot3(horiz, rightw), dot3(horiz, northw)) * 180.0f / PI;
        surfRollDeg = 0.0f;
        if (m == CamMode::CloudSkim) {
            // 掠云：高度按当前星球云层映射；若从轨道/太空切入（视线朝下），统一改成轻微俯视地平线
            surfAltM = (double)skimAltKmFor(skimHeightNorm) * 1000.0;
            surfPitchDeg = -8.0f;
        }
    } else if (m == CamMode::Orbit) {
        float r = len3(cb.pos); if (r < 1e-6f) r = 1e-6f;
        dist = clampf(r, MIN_R, MAX_R);
        yaw = atan2f(cb.pos.z, cb.pos.x);
        pitch = asinf(clampf(cb.pos.y / r, -1.0f, 1.0f));
        lookTilt = 0.0f;
        pan = {0, 0, 0};
    }
    camMode = m;
    autoMode = 0; autoPhase = 0; autoHold = 0;
    // H0：地面/掠云默认“沉浸 60×”慢速时光（0.25°/s），不再沿用轨道演示 3°/s；天气漂移也按地面档缩放
    if (m == CamMode::Surface || m == CamMode::CloudSkim) {
        surfaceClockMode = 1;
        planetRotSpeed = CLOCK_SPEED_DPS[surfaceClockMode];
        weatherDriftScale = CLOCK_WEATHER_SCALE[surfaceClockMode];
        autoExposureNear = true;
        if (m == CamMode::CloudSkim && !scaleLocked && scaleTarget < 0.75f) {
            // 第 7 轮：掠云内部比例最低 75%（进入时若当前是 50%/25% 档直接提上来），配合步进加密消除马赛克
            scaleTarget = 0.75f; renderScale = 0.75f; skipSamples = 15;
        }
    } else if (m == CamMode::Orbit) {
        planetRotSpeed = 3.0f;
        weatherDriftScale = 1.0f;
    } else if (m == CamMode::FreeFly) {
        weatherDriftScale = 1.0f;
    } else {
        weatherDriftScale = 1.0f;
    }
    resetHistory();
    printf("[cam] mode -> %s (rot %.4f deg/s, weatherScale %.5f)\n",
           camModeName(camMode), planetRotSpeed, weatherDriftScale);
}

// P1：由目标地点的本地太阳高度角反算 planetRot（取正在升起的解；用于可复现日出→正午→黄昏序列）
static double planetRotForLocalSun(double latDeg, double lonDeg, double targetElDeg, const v3& sd, bool evening = false) {
    const double d2r = (double)PI / 180.0;
    double lat = latDeg * d2r;
    double sy = (double)sd.y;
    double sh = sqrt((double)sd.x * sd.x + (double)sd.z * sd.z);
    // 经度向东为正后，正午世界经度对齐太阳水平方向 atan2(-z, x)；上午时角 H>0 时观察点偏西
    double lonNoon = atan2(-(double)sd.z, (double)sd.x);
    double sinEl = sin(targetElDeg * d2r);
    double denom = cos(lat) * sh;
    double c = 0.0;
    if (fabs(denom) > 1e-9) c = (sinEl - sin(lat) * sy) / denom;
    if (c > 1.0) c = 1.0; if (c < -1.0) c = -1.0;
    double H = evening ? -acos(c) : acos(c);   // 时角：+H 为上午（自转增大时太阳升高），-H 为下午/日落
    double rot = lonNoon - lonDeg * d2r - H;
    while (rot > PI) rot -= 2.0 * PI;
    while (rot < -PI) rot += 2.0 * PI;
    return rot;
}

// ---- P3：Cine 连续运镜时间线（102 s 长版；45 s 短版按比例压缩同一曲线） ----
// 关键帧：t 秒、锚点切平面东/北偏移 km、海拔 m、heading/pitch/roll 度、FOV、曝光、锚点本地太阳时。
// 太阳时 4.30 起 → 5.5 落地破晓 → 12 正午 → 18.6 黄昏 → 19.45 暮光，全程连续不回跳。
static const double CINE_FULL_DUR = 102.0;
static const double CINE_SHORT_DUR = 45.0;
static const double CINE_MIN_ALT_M = 36.0;      // 观景台眼高，防穿地下限
static const float CINE_CLOUD_COVER = 0.42f;

struct CineKey {
    double t, e, n, alt, hd, pt, rl, fov, exp, hr;
};
static const CineKey CINE_KEYS[] = {
    // t    东km    北km    alt(m)  hd    pt   rl   fov  exp   太阳时
    {  0.0,     0, 3300, 1700000, 180, -46,  -3, 38, 1.25,  4.30 },
    {  5.0,     0, 2400,  980000, 180, -44,  -2, 40, 1.28,  4.62 },
    { 10.0,     0, 1650,  460000, 180, -42,   0, 45, 1.45,  5.02 },
    { 15.0,     0,  950,  160000, 180, -30,   0, 48, 1.30,  5.14 },
    { 19.0,     0,  420,   45000, 180, -20,   0, 52, 1.15,  5.20 },
    { 23.0,     0,  140,   16000, 178, -16,   0, 56, 1.05,  5.24 },
    { 27.0,     0,   40,   10200, 176, -14,   0, 62, 1.05,  5.28 },
    { 31.0,     0,   12,    9300, 170, -10,   0, 64, 1.05,  5.31 },
    { 35.0,     0,    2,    8700, 150,  -8,   0, 64, 1.05,  5.34 },
    { 38.0,     0,    0,    8200, 115, -14,   0, 62, 1.08,  5.36 },
    { 41.0,     2,   -2,    6300, 102, -20,   0, 58, 1.05,  5.39 },
    { 44.0,     4,   -4,    4700, 100, -24,   0, 56, 1.10,  5.43 },
    { 47.0,     4,   -4,    2300,  98,  -8,   0, 58, 1.05,  5.47 },
    { 50.0,     1,   -1,     350,  88,   0,   0, 60, 1.00,  5.51 },
    { 53.0,     0,    0,      36,  60,  10,   0, 60, 1.00,  5.55 },
    { 56.0,     0,    0,      36,  68,  12,   0, 60, 1.00,  5.62 },
    { 64.0,     0,    0,      36,  45,  14,   0, 58, 1.00,  7.00 },
    { 72.0,     0,    0,      36, -30,  16,   0, 56, 1.00, 12.00 },
    { 80.0,     0,    0,      36, -70,  15,   0, 56, 1.00, 15.50 },
    { 87.0,     0,    0,      36, -98,   8,   0, 58, 1.05, 17.55 },
    { 93.0,     0,    0,      36,-101,   5,   0, 60, 1.15, 18.55 },
    { 98.0,     0,    0,      36,-101,   8,   0, 60, 1.25, 19.05 },
    {102.0,     0,    0,      36,-102,   8,   0, 60, 1.25, 19.45 },
};
static const int CINE_KEY_N = (int)(sizeof(CINE_KEYS) / sizeof(CINE_KEYS[0]));

static double cineVal(const CineKey& k, int f) {
    if (f == 0) return k.e;
    if (f == 1) return k.n;
    if (f == 2) return k.alt;
    if (f == 3) return k.hd;
    if (f == 4) return k.pt;
    if (f == 5) return k.rl;
    if (f == 6) return k.fov;
    if (f == 7) return k.exp;
    return k.hr;
}
static double pchipSlope(double h0, double h1, double d0, double d1) {
    if (d0 * d1 <= 0.0) return 0.0;
    double w1 = 2.0 * h1 + h0, w2 = h1 + 2.0 * h0;
    return (w1 + w2) / (w1 / d0 + w2 / d1);
}
// 单调三次 Hermite（PCHIP）：无过冲、段端点切线连续；alt 取 log(alt+2000) 插值，高空降得快、贴地落得稳。
static double pchipCine(int f, double t) {
    const double AOFF = 2000.0;
    auto yv = [f, AOFF](int i) {
        double v = cineVal(CINE_KEYS[i], f);
        return (f == 2) ? log(v + AOFF) : v;
    };
    double tt = clampf((float)t, 0.0f, (float)CINE_FULL_DUR);
    int i = 0;
    while (i < CINE_KEY_N - 2 && tt > CINE_KEYS[i + 1].t) i++;
    int n = CINE_KEY_N;
    auto slopeAt = [&](int j) -> double {
        if (j == 0) {
            double h0 = CINE_KEYS[1].t - CINE_KEYS[0].t;
            double h1 = CINE_KEYS[2].t - CINE_KEYS[1].t;
            double d0 = (yv(1) - yv(0)) / h0;
            double d1 = (yv(2) - yv(1)) / h1;
            double m = ((2.0 * h0 + h1) * d0 - h0 * d1) / (h0 + h1);
            if (m * d0 <= 0.0) m = 0.0;
            else if (fabs(m) > 3.0 * fabs(d0)) m = 3.0 * d0;
            return m;
        }
        if (j == n - 1) {
            double h0 = CINE_KEYS[n - 2].t - CINE_KEYS[n - 3].t;
            double h1 = CINE_KEYS[n - 1].t - CINE_KEYS[n - 2].t;
            double d0 = (yv(n - 2) - yv(n - 3)) / h0;
            double d1 = (yv(n - 1) - yv(n - 2)) / h1;
            double m = ((2.0 * h1 + h0) * d1 - h1 * d0) / (h0 + h1);
            if (m * d1 <= 0.0) m = 0.0;
            else if (fabs(m) > 3.0 * fabs(d1)) m = 3.0 * d1;
            return m;
        }
        double h0 = CINE_KEYS[j].t - CINE_KEYS[j - 1].t;
        double h1 = CINE_KEYS[j + 1].t - CINE_KEYS[j].t;
        double d0 = (yv(j) - yv(j - 1)) / h0;
        double d1 = (yv(j + 1) - yv(j)) / h1;
        return pchipSlope(h0, h1, d0, d1);
    };
    double t0 = CINE_KEYS[i].t, t1 = CINE_KEYS[i + 1].t;
    double h = t1 - t0;
    double s = (tt - t0) / h;
    double y0 = yv(i), y1 = yv(i + 1);
    double m0 = slopeAt(i), m1 = slopeAt(i + 1);
    double s2 = s * s, s3 = s2 * s;
    double y = (2.0 * s3 - 3.0 * s2 + 1.0) * y0 + (s3 - 2.0 * s2 + s) * h * m0
             + (-2.0 * s3 + 3.0 * s2) * y1 + (s3 - s2) * h * m1;
    return (f == 2) ? (exp(y) - AOFF) : y;
}

static double planetRotForSolarHour(double latDeg, double lonDeg, double hour, const v3& sd) {
    const double d2r = 3.14159265358979323846 / 180.0;
    double lonNoon = atan2(-(double)sd.z, (double)sd.x);
    double H = (12.0 - hour) * 15.0 * d2r;     // 时角：上午为正，随 hour 单调减小
    double rot = lonNoon - lonDeg * d2r - H;
    while (rot > PI) rot -= 2.0 * PI;
    while (rot < -PI) rot += 2.0 * PI;
    return rot;
}

struct CineState {
    double latDeg, lonDeg, altM, eKm, nKm, hour;
    float heading, pitch, roll, fov, exposure;
    bool altClamped;
};

// 锚点切平面 (e,n) → 球面经纬度（球面测地偏移，大弧时仍平滑）
static void anchorLocalToLatLon(double eKm, double nKm, double& latDeg, double& lonDeg) {
    const double d2r = 3.14159265358979323846 / 180.0;
    double latR = SCENE_ANCHOR_LAT * d2r, lonR = SCENE_ANCHOR_LON * d2r;
    double cl = cos(latR), sl = sin(latR), co = cos(lonR), so = sin(lonR);
    double ax = cl * co, ay = sl, az = -cl * so;         // 锚点法线
    double nx = -sl * co, ny = cl, nz = sl * so;         // 北向
    double ex = -so, ey = 0.0, ez = -co;                 // 东向
    double dKm = sqrt(eKm * eKm + nKm * nKm);
    double ang = dKm / (double)planetRadiusKm();
    double dx, dy, dz;
    if (ang < 1e-12) { dx = ax; dy = ay; dz = az; }
    else {
        double cs = cos(ang), sn = sin(ang) / dKm;
        dx = cs * ax + sn * (eKm * ex + nKm * nx);
        dy = cs * ay + sn * (eKm * ey + nKm * ny);
        dz = cs * az + sn * (eKm * ez + nKm * nz);
    }
    double rr = sqrt(dx * dx + dy * dy + dz * dz);
    if (rr > 0.0) { dx /= rr; dy /= rr; dz /= rr; }
    latDeg = asin(clampf((float)dy, -1.0f, 1.0f)) * 180.0 / (double)PI;
    if (latDeg < -89.5) latDeg = -89.5;
    if (latDeg > 89.5) latDeg = 89.5;
    lonDeg = atan2(-dz, dx) * 180.0 / (double)PI;
}

static CineState evalCineState(double tSec, bool shortVer) {
    double dur = shortVer ? CINE_SHORT_DUR : CINE_FULL_DUR;
    double cl = tSec < 0.0 ? 0.0 : (tSec > dur ? dur : tSec);
    double T = cl * (CINE_FULL_DUR / dur);
    CineState s{};
    s.eKm = pchipCine(0, T);
    s.nKm = pchipCine(1, T);
    double rawAlt = pchipCine(2, T);
    s.altClamped = rawAlt < CINE_MIN_ALT_M - 0.05;
    s.altM = rawAlt < CINE_MIN_ALT_M ? CINE_MIN_ALT_M : rawAlt;
    s.heading = (float)pchipCine(3, T);
    s.pitch = (float)pchipCine(4, T);
    // 相机从云中下降后朝向转过 135°，保持航向连续插值（PCHIP 在 0..360 内直接插值）
    s.roll = (float)pchipCine(5, T);
    s.fov = clampf((float)pchipCine(6, T), 15.0f, 90.0f);
    s.exposure = clampf((float)pchipCine(7, T), 0.05f, 4.0f);
    s.hour = pchipCine(8, T);
    anchorLocalToLatLon(s.eKm, s.nKm, s.latDeg, s.lonDeg);
    return s;
}

static void applyCineAt(double tSec, bool shortVer) {
    CineState s = evalCineState(tSec, shortVer);
    surfLatDeg = s.latDeg;
    surfLonDeg = s.lonDeg;
    surfAltM = s.altM;
    surfHeadingDeg = s.heading;
    surfPitchDeg = clampf(s.pitch, -88.0f, 88.0f);
    surfRollDeg = s.roll;
    camFovDeg = s.fov;
    exposure = s.exposure;
    autoExposureNear = false;
    planetPreset = 0;
    cloudCover = CINE_CLOUD_COVER;
    debugView = 0;
    camMode = CamMode::Cine;
    gTime = 0.30 + (tSec / (shortVer ? CINE_SHORT_DUR : CINE_FULL_DUR)) * 6.0;
    planetRot = (float)planetRotForSolarHour(s.latDeg, s.lonDeg, s.hour, sunDir);
}

static void runCineCheck() {
    double minAlt = 1e18, maxSpd = 0.0, maxAltRate = 0.0, maxAng = 0.0, maxHourJump = 0.0;
    int clamps = 0;
    double prevE = 0, prevN = 0, prevAlt = 0, prevHd = 0, prevPt = 0, prevHour = 0;
    const double dt = 0.02;
    int n = (int)(CINE_FULL_DUR / dt);
    for (int i = 0; i <= n; i++) {
        double t = i * dt;
        CineState s = evalCineState(t, false);
        if (s.altClamped) clamps++;
        if (s.altM < minAlt) minAlt = s.altM;
        if (i > 0) {
            double hs = sqrt((s.eKm - prevE) * (s.eKm - prevE) + (s.nKm - prevN) * (s.nKm - prevN)) / dt;
            if (hs > maxSpd) maxSpd = hs;
            double ar = fabs(s.altM - prevAlt) / dt;
            if (ar > maxAltRate) maxAltRate = ar;
            double ang = fabs(s.heading - prevHd) + fabs(s.pitch - prevPt);
            if (ang / dt > maxAng) maxAng = ang / dt;
            double hj = fabs(s.hour - prevHour) / dt;
            if (hj > maxHourJump) maxHourJump = hj;
        }
        prevE = s.eKm; prevN = s.nKm; prevAlt = s.altM; prevHd = s.heading; prevPt = s.pitch; prevHour = s.hour;
    }
    printf("[cine] check: 0..%.0fs step=%.2fs | minAlt=%.1fm clamps=%d | maxHorizSpeed=%.1f m/s maxVertRate=%.1f m/s | maxCamAngRate=%.1f deg/s maxHourRate=%.3f h/s\n",
           CINE_FULL_DUR, dt, minAlt, clamps, maxSpd * 1000.0, maxAltRate, maxAng, maxHourJump);
    const double segs[] = {0, 14, 27, 38, 53, 72, 93, 102};
    for (int i = 0; i < 7; i++) {
        CineState a = evalCineState(segs[i], false);
        printf("[cine] seg %5.1f..%5.1fs: lat=%.3f lon=%.3f alt=%.1fm hd=%.1f pt=%.1f fov=%.1f exp=%.2f hour=%.2f\n",
               segs[i], segs[i + 1], a.latDeg, a.lonDeg, a.altM, a.heading, a.pitch, a.fov, a.exposure, a.hour);
    }
}

static void applyPlanet(int p) {
    if (p < 0) p = 0; if (p > 4) p = 4;
    planetPreset = p;
    if (p == 4) gProfiles[4] = customProfile;
    profileVersion++;
    pan = {0, 0, 0};
    lookTilt = 0;
    autoMode = 0; autoPhase = 0; autoHold = 0;
    cloudCover = CLOUD_COVER[p];
    dist = PRESETS[p].dist;
    yaw = PRESETS[p].yawDeg * PI / 180.0f;
    pitch = PRESETS[p].pitchDeg * PI / 180.0f;
    planetRot = 0.0f; prevPlanetRot = 0.0f;   // 换星球回到初始朝向
    camMode = CamMode::Orbit;
    camFovDeg = 45.0f;
    prevTanHalfFov = tanf(camFovDeg * PI / 360.0f);
    resetHistory();
}

static v3 sunDirFromElevation(float deg) {
    float el = deg * PI / 180.0f;
    return v3{ cosf(el) * sinf(sunAz), sinf(el), cosf(el) * cosf(sunAz) };
}

// ---- shader 编译链接 ----
static GLuint compileShader(GLenum type, const std::string& src, const char* label) {
    GLuint sh = glCreateShader(type);
    const GLchar* s = src.c_str();
    glShaderSource(sh, 1, &s, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[8192] = {0};
        glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
        printf("[ERR] shader %s compile failed:\n%s\n", label, log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static GLuint linkProgram(const std::string& vsSrc, const std::string& fsSrc, const char* label) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc, label);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc, label);
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[8192] = {0};
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        printf("[ERR] program %s link failed:\n%s\n", label, log);
        glDeleteProgram(p);
        p = 0;
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}

// ---- 纹理 / FBO ----
static void makeNoiseTex(const std::vector<unsigned char>& buf) {
    glGenTextures(1, &noiseTex);
    glActiveTexture(GL_TEXTURE0 + NOISE_UNIT);
    glBindTexture(GL_TEXTURE_3D, noiseTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    bool real = buf.size() == 64u * 64 * 64 * 4;
    if (real) {
        glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 64, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf.data());
    } else {
        std::vector<unsigned char> data(64 * 64 * 64 * 4);
        unsigned int s = 123456789u;
        for (auto& b : data) { s = s * 1664525u + 1013904223u; b = (s >> 8) & 255; }
        glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 64, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
    }
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
    printf("[info] noise texture %s\n", real ? "A/noise64.bin" : "random fallback");
}

// ---- E1：compute shader 烘焙 128³ 3D 噪声 + Worley ----
// 编译单独的 compute program（VS/FS 的 linkProgram 不适用，这里只挂一个 compute shader）
static GLuint linkCompute(const std::string& src, const char* label) {
    GLuint cs = compileShader(GL_COMPUTE_SHADER, src, label);
    if (!cs) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, cs);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[8192] = {0};
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        printf("[ERR] compute program %s link failed:\n%s\n", label, log);
        glDeleteProgram(p);
        p = 0;
    }
    glDeleteShader(cs);
    return p;
}

static void setTex3DParams(GLenum target) {
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(target, GL_TEXTURE_WRAP_R, GL_REPEAT);
}

// 启动时用 30_noise.comp 直接往两张 128³ 纹理里写：
//   noiseTex  （单元 0）  R=Perlin fBm / G,B,A=Worley(6/12/24) 的 1-F1
//   worleyTex （单元 12） R=F1 / G=F2 / B=F2-F1 / A=胞格随机
// 不落盘（省 16MB 磁盘 + 读盘时间），结果只在显存里。成功返回 true。
static bool bakeNoiseTexturesCompute(const std::string& compSrc) {
    if (!glDispatchCompute || !glMemoryBarrier || !glBindImageTexture) {
        printf("[warn] compute/image entry points missing\n");
        return false;
    }
    std::string src = std::string(HEADER) + compSrc;
    GLuint p = linkCompute(src, "noise_bake");
    if (!p) return false;

    const int N = 128;
    glGenTextures(1, &noiseTex);
    glGenTextures(1, &worleyTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    const int units[2] = { NOISE_UNIT, WORLEY_UNIT };
    const GLuint texs[2] = { noiseTex, worleyTex };
    for (int i = 0; i < 2; i++) {
        glActiveTexture(GL_TEXTURE0 + units[i]);
        glBindTexture(GL_TEXTURE_3D, texs[i]);
        glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, N, N, N, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        setTex3DParams(GL_TEXTURE_3D);
    }

    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);

    glUseProgram(p);
    GLint locRes = glGetUniformLocation(p, "uRes");
    if (locRes != -1) glUniform1i(locRes, N);

    // 绑定两张纹理为 image，占 binding 0/1（只写）
    glBindImageTexture(0, noiseTex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glBindImageTexture(1, worleyTex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);

    const GLuint groups = (GLuint)((N + 3) / 4);   // local_size = 4×4×4
    glDispatchCompute(groups, groups, groups);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

    // 解绑 image，避免后面采样时还挂着 image 状态
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glBindImageTexture(1, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glUseProgram(0);

    GLenum err = glGetError();
    QueryPerformanceCounter(&t1);
    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart;
    glDeleteProgram(p);

    if (err != GL_NO_ERROR) {
        printf("[warn] E1 compute bake GL error 0x%X (%.1f ms)\n", err, ms);
        return false;
    }
    printf("[E1] compute baked noise %d^3 (R=Perlin fBm 4 oct, G/B/A=Worley 6/12/24) + worley %d^3 (F1/F2/edge/hash) in %.1f ms\n",
           N, N, ms);
    return true;
}

// 极端兜底：compute 不可用时给 uWorley 一个常量纹理（不崩，E3 的胞型退化成均匀云）
static void makeWorleyFallback() {
    const int N = 32;
    glGenTextures(1, &worleyTex);
    glActiveTexture(GL_TEXTURE0 + WORLEY_UNIT);
    glBindTexture(GL_TEXTURE_3D, worleyTex);
    std::vector<unsigned char> data((size_t)N * N * N * 4);
    for (size_t i = 0; i < data.size(); i += 4) {
        data[i + 0] = 128;   // F1
        data[i + 1] = 204;   // F2
        data[i + 2] = 76;    // F2-F1
        data[i + 3] = 128;   // hash
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, N, N, N, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
    setTex3DParams(GL_TEXTURE_3D);
}

// ---- D1：compute 烘焙大气透射率/散射 LUT ----
// 2D 纹理：宽 64（U = 太阳天顶角余弦），高 256（V = 归一化高度），RGBA16F。
// RGB = 朝太阳方向的透过率 T_sun，A = 散射损失比例 1 - luminance(T_sun)。
static void makeScatterLUTTexture() {
    if (scatterLUTTex) return;
    glGenTextures(1, &scatterLUTTex);
    glActiveTexture(GL_TEXTURE0 + SCATTER_LUT_UNIT);
    glBindTexture(GL_TEXTURE_2D, scatterLUTTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 64, 256, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

// 极端兜底：compute 不可用时用 CPU 按同一公式算一遍再上传（只算 64×256，几毫秒）
static void bakeScatterLUTCPU() {
    const int W = 64, H = 256;
    const int STEPS = 12;
    const float R = 1.0f;
    const float HMAX = 0.030f;
    const float betaR[3][3] = {
        {36.9f, 86.0f, 210.9f},
        {2.5f, 5.7f, 14.0f},
        {50.0f, 55.0f, 60.0f}
    };
    const float betaMExt[3][3] = {
        {30.0f, 30.0f, 30.0f},
        {35.0f, 60.0f, 120.0f},
        {380.0f, 480.0f, 700.0f}
    };
    const float hRay[3] = {0.00126f, 0.0015f, 0.0025f};
    const float hMie[3] = {0.000188f, 0.0002f, 0.0004f};
    const float top[3] = {1.016f, 1.012f, 1.030f};
    const float betaO[3] = {10.0f, 12.0f, 2.0f};
    PlanetProfile prof = currentProfile();
    std::vector<float> data((size_t)W * H * 4);
    for (int y = 0; y < H; y++) {
        float v = ((float)y + 0.5f) / (float)H;
        float h = v * v * HMAX;   // P1：与 compute 同步的 sqrt 高度映射
        float r = R + h;
        for (int x = 0; x < W; x++) {
            float u = ((float)x + 0.5f) / (float)W;
            float cosT = u * 2.0f - 1.0f;
            float sinT = sqrtf(fmaxf(1.0f - cosT * cosT, 0.0f));
            float sx = sinT, sy = cosT;
            float rTop = prof.atmTop;
            float px = 0.0f, py = r;
            float sinHor = sqrtf(fmaxf(1.0f - (R * R) / (r * r), 0.0f));
            float tr = 0.0f, tg = 0.0f, tb = 0.0f;
            if (cosT >= -sinHor - 1e-6f) {
                float b = px * sx + py * sy;   // = r * cosT
                float disc = b * b - (r * r - rTop * rTop);
                float tTop = disc > 0.0f ? (-b + sqrtf(disc)) : 0.0f;
                if (tTop < 0.0f) tTop = 0.0f;
                float ds = tTop / (float)STEPS;
                float tau[3] = {0.0f, 0.0f, 0.0f};
                for (int i = 0; i < STEPS; i++) {
                    float t = ds * ((float)i + 0.5f);
                    float qx = px + sx * t, qy = py + sy * t;
                    float hq = sqrtf(qx * qx + qy * qy) - R;
                    if (hq < 0.0f) hq = 0.0f;
                    float hh = hq / atmoHScale;
                    float dR = expf(-hq / fmaxf(prof.hRayleigh * atmoHScale, 1e-7f));
                    float dM = expf(-hh / fmaxf(prof.hMie, 1e-7f));
                    if (prof.aeroBL > 0.5f) dM += 0.4f * expf(-hh / 0.00008f);
                    float zo = (hq - 0.00235f) / 0.00126f;
                    float dO = expf(-zo * zo) * prof.ozoneScale;
                    float dA = expf(-hq / fmaxf(prof.absorbH, 1e-6f));
                    float dH = prof.hazeTau > 0.0f ? expf(-hq / fmaxf(prof.hazeH, 1e-5f)) : 0.0f;
                    float betaR[3] = {prof.betaR.x, prof.betaR.y, prof.betaR.z};
                    float betaMExt[3] = {prof.mieExt.x, prof.mieExt.y, prof.mieExt.z};
                    float absorb[3] = {prof.absorb.x, prof.absorb.y, prof.absorb.z};
                    float hazeC[3] = {prof.hazeColor.x * prof.hazeTau, prof.hazeColor.y * prof.hazeTau, prof.hazeColor.z * prof.hazeTau};
                    for (int ch = 0; ch < 3; ch++) {
                        float ext = betaR[ch] * dR
                                  + betaMExt[ch] * atmoMieScale * dM
                                  + betaO[ch] * dO
                                  + absorb[ch] * dA
                                  + hazeC[ch] * dH;
                        tau[ch] += ext * ds;
                    }
                }
                tr = expf(-tau[0]); tg = expf(-tau[1]); tb = expf(-tau[2]);
            }
            float lum = 0.2126f * tr + 0.7152f * tg + 0.0722f * tb;
            float scatter = 1.0f - (lum < 0.0f ? 0.0f : (lum > 1.0f ? 1.0f : lum));
            size_t idx = ((size_t)y * W + x) * 4;
            data[idx + 0] = tr; data[idx + 1] = tg; data[idx + 2] = tb; data[idx + 3] = scatter;
        }
    }
    glActiveTexture(GL_TEXTURE0 + SCATTER_LUT_UNIT);
    glBindTexture(GL_TEXTURE_2D, scatterLUTTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, W, H, 0, GL_RGBA, GL_FLOAT, data.data());
}

// 编译一次 compute 程序；返回 true 表示 compute 可用
static bool initScatterLUT(const std::string& compSrc) {
    makeScatterLUTTexture();
    if (compSrc.empty() || !glDispatchCompute || !glMemoryBarrier || !glBindImageTexture) return false;
    std::string src = std::string(HEADER) + CONST_BLOCK + compSrc;
    scatterLUTProg = linkCompute(src, "scatter_lut");
    if (!scatterLUTProg) return false;
    printf("[D1] scatter LUT compute ready (64 angle x 256 height RGBA16F)\n");
    return true;
}

// 当前星球 / 雾霾 / 标高参数变化时重烘一次；失败退回 CPU 同公式
static void bakeScatterLUTNow() {
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);

    bool ok = false;
    if (scatterLUTProg) {
        while (glGetError() != GL_NO_ERROR) {}
        glUseProgram(scatterLUTProg);
        GLint lPreset = glGetUniformLocation(scatterLUTProg, "uPlanetPreset");
        GLint lMie = glGetUniformLocation(scatterLUTProg, "uAtmoMieScale");
        GLint lH = glGetUniformLocation(scatterLUTProg, "uAtmoHScale");
        GLint lSteps = glGetUniformLocation(scatterLUTProg, "uLutSteps");
        if (lPreset != -1) glUniform1i(lPreset, planetPreset);
        if (lMie != -1) glUniform1f(lMie, atmoMieScale);
        if (lH != -1) glUniform1f(lH, atmoHScale);
        if (lSteps != -1) glUniform1i(lSteps, 12);   // 与旧片元 uStepsLight 一致，保证观感不变
        // H3：同步当前 PlanetProfile
        PlanetProfile prof = currentProfile();
        auto setF = [&](const char* n, float val) { GLint l = glGetUniformLocation(scatterLUTProg, n); if (l != -1) glUniform1f(l, val); };
        auto set3 = [&](const char* n, v3 c) { GLint l = glGetUniformLocation(scatterLUTProg, n); if (l != -1) glUniform3f(l, c.x, c.y, c.z); };
        setF("uProfTop", prof.atmTop); setF("uProfHRay", prof.hRayleigh); setF("uProfHMie", prof.hMie);
        setF("uProfOzone", prof.ozoneScale); setF("uProfAero", prof.aeroBL);
        setF("uProfHAbs", prof.absorbH); setF("uProfHazeH", prof.hazeH);
        set3("uProfBetaR", prof.betaR); set3("uProfBetaMExt", prof.mieExt); set3("uProfAbsorb", prof.absorb);
        set3("uProfHazeCoef", v3{prof.hazeColor.x * prof.hazeTau, prof.hazeColor.y * prof.hazeTau, prof.hazeColor.z * prof.hazeTau});
        glBindImageTexture(0, scatterLUTTex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute((64 + 7) / 8, (256 + 7) / 8, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glUseProgram(0);
        GLenum err = glGetError();
        ok = (err == GL_NO_ERROR);
        if (!ok) printf("[warn] D1 scatter LUT compute GL error 0x%X, fallback CPU\n", err);
    }
    if (!ok) bakeScatterLUTCPU();

    // 确保纹理单元 14 仍绑着这张 LUT
    glActiveTexture(GL_TEXTURE0 + SCATTER_LUT_UNIT);
    glBindTexture(GL_TEXTURE_2D, scatterLUTTex);

    QueryPerformanceCounter(&t1);
    lutLastBakeMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart;
    lutBakeCount++;
    printf("[D1] scatter LUT baked #%d (%s, planet=%d, mie=%.2f, h=%.2f) in %.2f ms\n",
           lutBakeCount, ok ? "compute" : "cpu", planetPreset, atmoMieScale, atmoHScale, lutLastBakeMs);
}

static void ensureScatterLUT() {
    if (lutBakedProfile != profileVersion
        || lutBakedPreset != planetPreset
        || fabsf(lutBakedMie - atmoMieScale) > 1e-4f
        || fabsf(lutBakedH - atmoHScale) > 1e-4f) {
        bakeScatterLUTNow();
        lutBakedProfile = profileVersion;
        lutBakedPreset = planetPreset;
        lutBakedMie = atmoMieScale;
        lutBakedH = atmoHScale;
    }
}

// ---- D1 附加：compute 烘焙云层太阳阴影 LUT ----
// 128 经（REPEAT）× 64 纬（CLAMP）× 16 高度（云底→云顶，CLAMP），RGBA16F，R=raw tau。
// 片元 cloudSunTau(p) 从「每个云点再走 24 步密度积分」变成一次三线性纹理采样。
// 只有影响云影的参数（星球 / 云量 / 演化时间 / 自转 / 太阳方向 / 云消光）变化时才重烘。
static void assignComputeSamplerUnits(GLuint p) {
    struct Entry { const char* name; int unit; };
    const Entry map[] = {
        {"uNoise", NOISE_UNIT},
        {"uGroundTex", GROUND_UNIT}, {"uTopoTex", TOPO_UNIT}, {"uLandMask", MASK_UNIT},
        {"uGroundTexMars", GROUND_UNIT_MARS}, {"uTopoTexMars", TOPO_UNIT_MARS}, {"uLandMaskMars", MASK_UNIT_MARS},
        {"uGroundTexTitan", GROUND_UNIT_TITAN}, {"uTopoTexTitan", TOPO_UNIT_TITAN}, {"uLandMaskTitan", MASK_UNIT_TITAN},
        {"uBlueNoise", BLUE_NOISE_UNIT}, {"uWorley", WORLEY_UNIT}, {"uWeather", WEATHER_UNIT},
        {"uScatterLUT", SCATTER_LUT_UNIT}, {"uCloudShadow", CLOUD_SHADOW_UNIT}
    };
    for (const Entry& e : map) {
        GLint l = glGetUniformLocation(p, e.name);
        if (l != -1) glUniform1i(l, e.unit);
    }
}

static void makeCloudShadowTexture() {
    if (cloudShadowTex) return;
    glGenTextures(1, &cloudShadowTex);
    glActiveTexture(GL_TEXTURE0 + CLOUD_SHADOW_UNIT);
    glBindTexture(GL_TEXTURE_3D, cloudShadowTex);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA16F, SHADOW_W, SHADOW_H, SHADOW_D, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
}

static bool initCloudShadowLUT(const std::string& common, const std::string& cloud, const std::string& compSrc) {
    makeCloudShadowTexture();
    if (compSrc.empty() || !glDispatchCompute || !glMemoryBarrier || !glBindImageTexture) return false;
    // 复用 20_cloud.glsl 里 [CLOUD_SCATTER] 之前的全部云密度函数；
    // 后面的 cloudPhase/cloudSunTau 依赖片元阶段（hgPhase、gl_FragCoord），compute 不需要。
    size_t pos = cloud.find("// [CLOUD_SCATTER]");
    if (pos == std::string::npos) pos = cloud.find("float cloudPhase(");
    if (pos == std::string::npos) {
        printf("[warn] cloud shadow LUT: cloud density marker not found\n");
        return false;
    }
    std::string prefix = cloud.substr(0, pos);
    std::string src = std::string(HEADER) + CONST_BLOCK + common + "\n" + prefix + "\n" + compSrc;
    cloudShadowProg = linkCompute(src, "cloud_shadow");
    if (!cloudShadowProg) return false;
    glUseProgram(cloudShadowProg);
    assignComputeSamplerUnits(cloudShadowProg);
    if (glGetUniformBlockIndex && glUniformBlockBinding) {
        GLuint bi = glGetUniformBlockIndex(cloudShadowProg, "FrameBlock");
        if (bi != 0xFFFFFFFFu) glUniformBlockBinding(cloudShadowProg, bi, 0);
    }
    glUseProgram(0);
    printf("[D1] cloud shadow LUT compute ready (%d lon x %d lat x %d height RGBA16F)\n",
           SHADOW_W, SHADOW_H, SHADOW_D);
    return true;
}

static void bakeCloudShadowNow() {
    if (!cloudShadowProg) { cloudShadowReady = false; return; }
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    while (glGetError() != GL_NO_ERROR) {}
    glUseProgram(cloudShadowProg);
    glBindImageTexture(0, cloudShadowTex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(SHADOW_W / 8, SHADOW_H / 8, SHADOW_D);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glUseProgram(0);
    GLenum err = glGetError();
    cloudShadowReady = (err == GL_NO_ERROR);
    glActiveTexture(GL_TEXTURE0 + CLOUD_SHADOW_UNIT);
    glBindTexture(GL_TEXTURE_3D, cloudShadowTex);
    glActiveTexture(GL_TEXTURE0);
    QueryPerformanceCounter(&t1);
    shadowLastBakeMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart;
    shadowBakeCount++;
    if (shadowBakeCount == 1 || !cloudShadowReady) {
        printf("[D1] cloud shadow LUT baked #%d (%s, %dx%dx%d) in %.2f ms\n",
               shadowBakeCount, cloudShadowReady ? "compute" : "error-fallback", SHADOW_W, SHADOW_H, SHADOW_D, shadowLastBakeMs);
    }
}

// 返回 true 表示这次触发了重烘（调用方需要再上传一次 UBO 把 ready 标志带上）
static bool ensureCloudShadowLUT() {
    if (!cloudShadowProg) { cloudShadowReady = false; return false; }
    bool dirty = shadowBakedProfile != profileVersion
        || shadowBakedPreset != planetPreset
        || shadowBakedSteps != stepsLight
        || shadowBakedCover != cloudCover
        || shadowBakedRot != planetRot
        || shadowBakedSigma != cloudSigmaScale
        || shadowBakedTime != gTime
        || shadowBakedSun[0] != sunDir.x
        || shadowBakedSun[1] != sunDir.y
        || shadowBakedSun[2] != sunDir.z;
    if (!dirty) return false;
    bakeCloudShadowNow();
    shadowBakedProfile = profileVersion;
    shadowBakedPreset = planetPreset;
    shadowBakedSteps = stepsLight;
    shadowBakedCover = cloudCover;
    shadowBakedRot = planetRot;
    shadowBakedSigma = cloudSigmaScale;
    shadowBakedTime = gTime;
    shadowBakedSun[0] = sunDir.x;
    shadowBakedSun[1] = sunDir.y;
    shadowBakedSun[2] = sunDir.z;
    return true;
}

// ---- G2：compute 烘焙 32³ 色彩分级 3D LUT ----
static void bakeColorLUTCPU() {
    const int N = COLOR_LUT_SIZE;
    std::vector<float> data((size_t)N * N * N * 4);
    for (int z = 0; z < N; z++) {
        for (int y = 0; y < N; y++) {
            for (int x = 0; x < N; x++) {
                float c[3] = { (float)x / (float)(N - 1), (float)y / (float)(N - 1), (float)z / (float)(N - 1) };
                float s[3] = { c[0] * c[0] * (3.0f - 2.0f * c[0]), c[1] * c[1] * (3.0f - 2.0f * c[1]), c[2] * c[2] * (3.0f - 2.0f * c[2]) };
                float g[3] = { c[0] + (s[0] - c[0]) * 0.20f, c[1] + (s[1] - c[1]) * 0.20f, c[2] + (s[2] - c[2]) * 0.20f };
                float l = 0.2126f * g[0] + 0.7152f * g[1] + 0.0722f * g[2];
                float ts = fminf(fmaxf(l / 0.55f, 0.0f), 1.0f);
                float shadowW = 1.0f - ts * ts * (3.0f - 2.0f * ts);   // 1 - smoothstep(0, 0.55, l)
                float tl = fminf(fmaxf(l / 0.06f, 0.0f), 1.0f);
                float liftW = tl * tl * (3.0f - 2.0f * tl);            // smoothstep(0, 0.06, l)：纯黑保持 0
                float t = fminf(fmaxf((l - 0.45f) / 0.55f, 0.0f), 1.0f);
                float highW = t * t * (3.0f - 2.0f * t);
                g[0] += shadowW * liftW * -0.012f * (1.0f - 0.5f * l) + highW * 0.024f;
                g[1] += shadowW * liftW *  0.006f * (1.0f - 0.5f * l) + highW * 0.010f;
                g[2] += shadowW * liftW *  0.020f * (1.0f - 0.5f * l) + highW * -0.012f;
                float l2 = 0.2126f * g[0] + 0.7152f * g[1] + 0.0722f * g[2];
                g[0] = l2 + (g[0] - l2) * 1.06f;
                g[1] = l2 + (g[1] - l2) * 1.06f;
                g[2] = l2 + (g[2] - l2) * 1.06f;
                size_t idx = ((size_t)z * N * N + (size_t)y * N + x) * 4;
                data[idx + 0] = fminf(fmaxf(g[0], 0.0f), 1.0f);
                data[idx + 1] = fminf(fmaxf(g[1], 0.0f), 1.0f);
                data[idx + 2] = fminf(fmaxf(g[2], 0.0f), 1.0f);
                data[idx + 3] = 1.0f;
            }
        }
    }
    glActiveTexture(GL_TEXTURE0 + COLOR_LUT_UNIT);
    glBindTexture(GL_TEXTURE_3D, colorLUTTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA16F, N, N, N, 0, GL_RGBA, GL_FLOAT, data.data());
    glActiveTexture(GL_TEXTURE0);
}

static void makeColorLUTTexture() {
    if (colorLUTTex) return;
    glGenTextures(1, &colorLUTTex);
    glActiveTexture(GL_TEXTURE0 + COLOR_LUT_UNIT);
    glBindTexture(GL_TEXTURE_3D, colorLUTTex);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA16F, COLOR_LUT_SIZE, COLOR_LUT_SIZE, COLOR_LUT_SIZE, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
}

static bool initColorLUT(const std::string& compSrc) {
    makeColorLUTTexture();
    bool ok = false;
    if (!compSrc.empty() && glDispatchCompute && glMemoryBarrier && glBindImageTexture) {
        colorLUTProg = linkCompute(std::string(HEADER) + compSrc, "color_lut");
        if (colorLUTProg) {
            while (glGetError() != GL_NO_ERROR) {}
            glUseProgram(colorLUTProg);
            glBindImageTexture(0, colorLUTTex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
            glDispatchCompute(COLOR_LUT_SIZE / 4, COLOR_LUT_SIZE / 4, COLOR_LUT_SIZE / 4);
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
            glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
            glUseProgram(0);
            GLenum err = glGetError();
            ok = (err == GL_NO_ERROR);
            if (!ok) printf("[warn] G2 color LUT compute GL error 0x%X, fallback CPU\n", err);
        }
    }
    if (!ok) bakeColorLUTCPU();
    glActiveTexture(GL_TEXTURE0 + COLOR_LUT_UNIT);
    glBindTexture(GL_TEXTURE_3D, colorLUTTex);
    glActiveTexture(GL_TEXTURE0);
    printf("[G2] color grading LUT ready (%d^3 RGBA16F, %s)\n", COLOR_LUT_SIZE, ok ? "compute" : "cpu");
    return ok;
}

static void makeTex2D(GLuint& tex, int unit, int w, int h,
                      const std::vector<unsigned char>& buf,
                      const char* name, bool mipmap) {
    glGenTextures(1, &tex);
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    bool real = buf.size() >= (size_t)w * (size_t)h * 4;
    if (real) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf.data());
    } else {
        unsigned char gray[4] = {64, 64, 64, 255};
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, gray);
    }
    if (mipmap && glGenerateMipmap && real) {
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);

        // A1 各向异性过滤：斜看时一个像素盖住的贴图区域是被拉长的椭圆，
        // 只靠 mipmap 会沿视线方向糊掉。让硬件沿拉长方向多采样几次（最多 16 次）。
        // GL_TEXTURE_MAX_ANISOTROPY 在 GL 4.6 是核心常量（0x84FE），老 gl.h 没声明就直接写值；
        // 先查驱动上限再夹到 16，免得超过支持值被当成非法参数。
        const GLenum kTexMaxAniso = 0x84FE;       // GL_TEXTURE_MAX_ANISOTROPY
        const GLenum kMaxTexMaxAniso = 0x84FF;    // GL_MAX_TEXTURE_MAX_ANISOTROPY
        GLfloat maxAniso = 1.0f;
        glGetFloatv(kMaxTexMaxAniso, &maxAniso);
        GLfloat aniso = maxAniso < 16.0f ? maxAniso : 16.0f;
        glTexParameterf(GL_TEXTURE_2D, kTexMaxAniso, aniso);
        printf("[info] %s anisotropy x%.0f\n", name, aniso);
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    printf("[info] %s texture %s\n", name, real ? "loaded" : "1x1 fallback");
}

static void makeGroundTex(const std::vector<unsigned char>& buf) {
    makeTex2D(groundTex, GROUND_UNIT, 4096, 2048, buf, "earth color (Blue Marble)", true);
}
static void makeTopoTex(const std::vector<unsigned char>& buf) {
    makeTex2D(topoTex, TOPO_UNIT, 4096, 2048, buf, "earth topo relief", true);
}
static void makeMaskTex(const std::vector<unsigned char>& buf) {
    makeTex2D(maskTex, MASK_UNIT, 4096, 2048, buf, "earth landmask", true);
}

// =============================================================
//  第 9 轮：星球专属云层纹理（程序化天气图）
//  天气图 1024×512 RGBA8：R=锋面带 / G=低层云量 / B=对流潜势 / A=高层云量；
//  行 0 = 北极、列 0 = 180°W，S 向平铺（经度可环绕）、T 向南北极。
//  之前火星/土卫六/自定义共用同一张地球天气图，门控一读就撞脸；现在：
//    形态 1 火星   × 固定种子 → 东西向拉长的稀薄冰云丝带
//    形态 2 土卫六 × 固定种子 → 孤立圆团状甲烷对流风暴
//    形态 3 金星   × 固定种子 → 全球连续的纬向硫酸云带
//    形态 4 自定义 × weatherSeed → 随机频率 / 拉长比 / 阈值，每次掷骰子都不一样
// =============================================================
static inline float wHash01(int x, int y, uint32_t seed) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + seed * 1442695041u;
    h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
    return (float)(h & 0xFFFFFFu) * (1.0f / 16777216.0f);
}
static float wNoise2(float x, float y, int px, int py, uint32_t seed) {
    float fx = floorf(x), fy = floorf(y);
    int ix = (int)fx, iy = (int)fy;
    float tx = x - fx, ty = y - fy;
    tx = tx * tx * (3.0f - 2.0f * tx); ty = ty * ty * (3.0f - 2.0f * ty);
    int x0 = ((ix % px) + px) % px, x1 = ((ix + 1) % px + px) % px;
    auto r = [&](int i, int j) { int jj = ((j % py) + py) % py; return wHash01(i, jj, seed); };
    float a = r(x0, iy), b = r(x1, iy), c = r(x0, iy + 1), d = r(x1, iy + 1);
    return (a + (b - a) * tx) * (1.0f - ty) + (c + (d - c) * tx) * ty;
}
static float wFbm2(float u, float v, int px, int py, int oct, uint32_t seed, float gain = 0.5f) {
    float sum = 0.0f, amp = 1.0f, tot = 0.0f;
    int x = px, y = py;
    for (int o = 0; o < oct; o++) {
        sum += amp * wNoise2(u * (float)x, v * (float)y, x, y, seed + 7919u * (uint32_t)o);
        tot += amp; amp *= gain; x *= 2; y *= 2;
    }
    return sum / tot;
}
static inline float wSmooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}
// 生成一张天气图（style 1~4，seed 为有效种子；结果覆盖 out）
static void generateWeatherMap(int style, uint32_t seed, std::vector<unsigned char>& out) {
    out.resize((size_t)WEATHER_W * WEATHER_H * 4);
    uint32_t s = seed * 2654435761u ^ (uint32_t)style * 97u + 0x9E3779B9u;
    // 自定义形态先按种子抽一组随机参数
    int cFx = 3, cFy = 2; float cThr = 0.52f, cToward = 0.22f;
    if (style == 4) {
        uint32_t a = s; a ^= a >> 15; a *= 2246822519u; a ^= a >> 13;
        cFx = 2 + (int)(a % 5u); a = a * 1664525u + 1013904223u;
        cFy = 1 + (int)((a >> 8) % 4u); a = a * 1664525u + 1013904223u;
        cThr = 0.46f + 0.10f * ((float)((a >> 8) & 0xFFu) / 255.0f);
        cToward = 0.16f + 0.14f * ((float)((a >> 16) & 0xFFu) / 255.0f);
    }
    for (int y = 0; y < WEATHER_H; y++) {
        float v = ((float)y + 0.5f) / (float)WEATHER_H;
        float latDeg = (0.5f - v) * 180.0f;                  // -90..+90
        float alat = fabsf(latDeg);
        float beltHi = expf(-((alat - 52.0f) * (alat - 52.0f)) / 196.0f);   // ±52° 高纬冰云带
        float beltEq = expf(-(alat * alat) / 900.0f);                        // 赤道带
        unsigned char* row = out.data() + (size_t)y * WEATHER_W * 4;
        for (int x = 0; x < WEATHER_W; x++) {
            float u = ((float)x + 0.5f) / (float)WEATHER_W;
            float R, G, B, A;
            if (style == 1) {
                // 火星：东西向拉长的稀薄水冰云丝 + 高纬云带（大面积留白给尘霾天空）
                float st1 = wFbm2(u, v, 5, 2, 3, s, 0.55f);
                float st2 = wFbm2(u, v, 9, 3, 2, s + 101u, 0.5f);
                float big = wFbm2(u, v, 2, 3, 2, s + 211u, 0.5f);
                float wisp = wSmooth(0.53f, 0.78f, st1);
                float band = wSmooth(0.50f, 0.74f, st2) * (0.35f + 0.65f * beltHi);
                G = 0.82f * wisp * (0.50f + 0.50f * beltHi) + 0.35f * band;
                A = 0.70f * band + 0.35f * wisp * beltHi;
                R = 0.25f + 0.55f * st1;                 // 锋面：只是给云影一个方向性
                B = 0.10f + 0.20f * big;
            } else if (style == 2) {
                // 土卫六：孤立圆团状甲烷对流风暴（细胞状团块，风暴核 + 砧状云晕）
                float blob = wFbm2(u, v, 6, 4, 3, s, 0.50f);
                float halo = wFbm2(u, v, 4, 3, 2, s + 131u, 0.5f);
                float core = wSmooth(0.50f, 0.64f, blob);
                float ring = wSmooth(0.44f, 0.60f, blob);
                float latMod = 0.70f + 0.30f * (0.5f + 0.5f * cosf(latDeg * 3.14159265f / 90.0f * 2.0f));
                G = clampf(0.10f + 0.90f * core * latMod, 0.0f, 1.0f);
                A = clampf(0.85f * wSmooth(0.42f, 0.60f, halo) * (0.3f + 0.7f * ring), 0.0f, 1.0f);
                R = clampf(0.30f + 0.65f * (ring - core * 0.5f), 0.0f, 1.0f);
                B = clampf(0.12f + 0.35f * halo, 0.0f, 1.0f);
            } else if (style == 3) {
                // 金星：全球连续、纬向拉长的硫酸云带（只影响云影/细节，云盖本体由 style3 分支负责）
                float b1 = wFbm2(u, v, 3, 7, 3, s, 0.55f);
                float b2 = wFbm2(u, v, 5, 11, 2, s + 151u, 0.5f);
                G = clampf(0.55f + 0.45f * (b1 - 0.5f) * 2.0f, 0.0f, 1.0f);
                A = clampf(0.45f + 0.50f * (b2 - 0.5f) * 2.0f, 0.0f, 1.0f);
                R = clampf(0.30f + 0.60f * b1, 0.0f, 1.0f);
                B = 0.45f;
            } else {
                // 自定义：频率 / 拉长比 / 阈值全部由种子决定，团块型或带状型随机切换
                float n1 = wFbm2(u, v, cFx, cFy, 3, s, 0.52f);
                float n2 = wFbm2(u, v, cFx * 2 + 1, cFy * 2 + 1, 2, s + 173u, 0.5f);
                float c1 = wSmooth(cThr, cThr + cToward, n1);
                float c2 = wSmooth(cThr - 0.06f, cThr + cToward, n2);
                G = clampf(0.08f + 0.92f * c1 * (0.55f + 0.45f * c2), 0.0f, 1.0f);
                B = clampf(0.15f + 0.85f * c2, 0.0f, 1.0f);
                A = clampf(0.70f * c1 * n2 + 0.10f, 0.0f, 1.0f);
                R = clampf(0.20f + 0.70f * n1, 0.0f, 1.0f);
            }
            row[x * 4 + 0] = (unsigned char)(clampf(R, 0.0f, 1.0f) * 255.0f + 0.5f);
            row[x * 4 + 1] = (unsigned char)(clampf(G, 0.0f, 1.0f) * 255.0f + 0.5f);
            row[x * 4 + 2] = (unsigned char)(clampf(B, 0.0f, 1.0f) * 255.0f + 0.5f);
            row[x * 4 + 3] = (unsigned char)(clampf(A, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    }
}
// 每帧上传前调用：当前星球的云形态 / 种子变了就重传天气图，并让云影 LUT 重烘、TAA 清零
static void syncWeatherTexture() {
    PlanetProfile prof = currentProfile();
    int style = prof.cloudStyle;
    uint32_t seed = (planetPreset == 4) ? (uint32_t)prof.weatherSeed : 0u;
    if (style == 0) {
        if (weatherKeyEarth) return;
        glActiveTexture(GL_TEXTURE0 + WEATHER_UNIT);
        glBindTexture(GL_TEXTURE_2D, weatherTex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        if (weatherEarthBuf.size() >= (size_t)WEATHER_W * WEATHER_H * 4)
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, WEATHER_W, WEATHER_H, GL_RGBA, GL_UNSIGNED_BYTE, weatherEarthBuf.data());
        glActiveTexture(GL_TEXTURE0);
        weatherKeyEarth = true; weatherKeyStyle = 0xFFFFFFFFu; weatherKeySeed = 0xFFFFFFFFu;
        profileVersion++; resetHistory();
        printf("[weather] restore earth weather map (E3)\n");
        return;
    }
    if (!weatherKeyEarth && weatherKeyStyle == (uint32_t)style && weatherKeySeed == seed) return;
    generateWeatherMap(style, seed, weatherProdBuf);
    glActiveTexture(GL_TEXTURE0 + WEATHER_UNIT);
    glBindTexture(GL_TEXTURE_2D, weatherTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, WEATHER_W, WEATHER_H, GL_RGBA, GL_UNSIGNED_BYTE, weatherProdBuf.data());
    glActiveTexture(GL_TEXTURE0);
    weatherKeyEarth = false; weatherKeyStyle = (uint32_t)style; weatherKeySeed = seed;
    profileVersion++;          // 让云影 LUT 跟随新天气图重烘
    resetHistory();            // 清 TAA 历史
    printf("[weather] planet cloud map regenerated (style %d seed %u)\n", style, seed);
}

// 第 9 轮：随机星球骰子 —— 在合法参数区间内按「风格原型」随机一颗异星
static float diceRoll(std::mt19937& rng, float lo, float hi) {
    std::uniform_real_distribution<float> d(lo, hi);
    return d(rng);
}
static v3 diceJitter(std::mt19937& rng, v3 base, float lo, float hi) {
    return v3{
        clampf(base.x * diceRoll(rng, 0.78f, 1.22f), lo, hi),
        clampf(base.y * diceRoll(rng, 0.78f, 1.22f), lo, hi),
        clampf(base.z * diceRoll(rng, 0.78f, 1.22f), lo, hi) };
}
// 骰子核心：种子 → customProfile + 云量；同一种子重复调用得到同一颗星球
static void makeDiceProfile(uint32_t seed, PlanetProfile& P, float& coverOut) {
    std::mt19937 rng(seed);
    const float R_TITAN = 2574.7f;
    // 5 条风格原型锚点：0 冰蓝冰巨星 / 1 紫青异星 / 2 沙黄尘霾 / 3 翠绿氯气 / 4 橙红熔岩雾
    static const v3 kBeta[5]  = {{45,120,230},{30,24,60},{40,28,26},{60,220,80},{120,40,30}};
    static const v3 kHaze[5]  = {{0.45f,0.72f,1.0f},{0.42f,0.30f,0.85f},{0.98f,0.74f,0.50f},{0.65f,1.0f,0.45f},{1.0f,0.56f,0.36f}};
    static const v3 kTint[5]  = {{0.82f,0.94f,1.0f},{0.88f,0.94f,1.08f},{0.98f,0.95f,0.88f},{0.85f,1.0f,0.70f},{1.0f,0.86f,0.74f}};
    static const v3 kZen[5]   = {{0.08f,0.25f,0.55f},{0.16f,0.10f,0.38f},{0.55f,0.44f,0.32f},{0.12f,0.36f,0.14f},{0.32f,0.13f,0.11f}};
    static const v3 kHor[5]   = {{0.45f,0.75f,1.0f},{0.62f,0.38f,0.82f},{0.95f,0.80f,0.62f},{0.55f,0.95f,0.50f},{0.96f,0.54f,0.36f}};
    static const v3 kGnd[5]   = {{0.05f,0.075f,0.13f},{0.075f,0.062f,0.115f},{0.16f,0.10f,0.06f},{0.10f,0.16f,0.06f},{0.14f,0.06f,0.05f}};
    static const float kHazeTau[5] = {16.0f, 1.5f, 34.0f, 40.0f, 22.0f};
    static const float kCoverLo[2] = {0.30f, 0.80f};
    int proto = (int)(rng() % 5u);
    P = gProfiles[2];                       // 以土卫六为底（标高/云量字段齐全），再全部覆写
    P.betaR = diceJitter(rng, kBeta[proto], 10.0f, 150.0f);
    P.mieExt = v3{ P.betaR.x * 0.30f + 6.0f, P.betaR.y * 0.30f + 6.0f, P.betaR.z * 0.30f + 8.0f };
    P.mieSca = v3{ P.betaR.x * 0.45f + 8.0f, P.betaR.y * 0.45f + 8.0f, P.betaR.z * 0.45f + 10.0f };
    P.mieG = diceRoll(rng, 0.55f, 0.88f);
    P.hRayleigh = diceRoll(rng, 0.005f, 0.008f);
    P.hMie = diceRoll(rng, 0.005f, 0.011f);
    P.ozoneScale = 0.0f; P.aeroBL = 0.0f;
    P.absorb = v3{ diceRoll(rng, 0.0f, 12.0f), diceRoll(rng, 0.0f, 12.0f), diceRoll(rng, 0.0f, 12.0f) };
    P.absorbH = diceRoll(rng, 0.008f, 0.030f);
    P.hazeColor = diceJitter(rng, kHaze[proto], 0.30f, 1.0f);
    P.hazeTau = clampf(kHazeTau[proto] * diceRoll(rng, 0.70f, 1.30f), 2.0f, 60.0f);
    P.hazeH = diceRoll(rng, 0.010f, 0.045f);
    P.hazeG = diceRoll(rng, 0.55f, 0.86f);
    float atmKm = diceRoll(rng, 70.0f, 260.0f);
    P.atmTop = 1.0f + atmKm / R_TITAN;
    P.cloudStyle = 1 + (int)(rng() % 4u);
    float cbKm = diceRoll(rng, 4.0f, 45.0f);
    float ctKm = cbKm + diceRoll(rng, 8.0f, 70.0f);
    if (ctKm > atmKm - 20.0f) ctKm = atmKm - 20.0f;
    if (ctKm < cbKm + 3.0f) ctKm = cbKm + 3.0f;
    P.cloudBottom = 1.0f + cbKm / R_TITAN;
    P.cloudTop = 1.0f + ctKm / R_TITAN;
    float sig = diceRoll(rng, 220.0f, 700.0f);
    P.cloudSigma = v3{ sig * diceRoll(rng, 0.88f, 1.10f), sig * diceRoll(rng, 0.88f, 1.10f), sig * diceRoll(rng, 0.88f, 1.10f) };
    P.cloudG = diceRoll(rng, 0.55f, 0.88f);
    P.cloudTint = diceJitter(rng, kTint[proto], 0.70f, 1.10f);
    P.texPreset = (int)(rng() % 3u);
    P.groundAlbedo = diceJitter(rng, kGnd[proto], 0.03f, 0.25f);
    P.skyZen = diceJitter(rng, kZen[proto], 0.05f, 0.55f);
    P.skyHor = diceJitter(rng, kHor[proto], 0.35f, 0.95f);
    P.liquidType = (rng() % 5u == 0u) ? 1 : 0;
    P.weatherSeed = (int)(rng() & 0x7FFFFFFFu);
    coverOut = diceRoll(rng, kCoverLo[0], kCoverLo[1]);
}

// A2 蓝噪声 LUT：128×128 RGBA8（4 个通道是 4 张互相独立的蓝噪声，shader 里按采样序号错开用）。
// 不能走 makeTex2D：蓝噪声要 NEAREST 采样、不要 mipmap，否则一插值就把蓝噪声抹平成白噪声了。
static void makeBlueNoiseTex(const std::vector<unsigned char>& buf) {
    glGenTextures(1, &blueNoiseTex);
    glActiveTexture(GL_TEXTURE0 + BLUE_NOISE_UNIT);
    glBindTexture(GL_TEXTURE_2D, blueNoiseTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    bool real = buf.size() >= 128u * 128u * 4u;
    if (real) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 128, 128, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf.data());
    } else {
        // 没文件时退回 1x1 灰，shader 里读出来是常数 0.5，只是抖动变成均匀偏移，不会崩
        unsigned char gray[4] = {128, 128, 128, 128};
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, gray);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    printf("[info] blue noise LUT (128x128) %s\n", real ? "loaded" : "1x1 fallback");
}

static void makeAccumTarget(int w, int h) {
    glActiveTexture(GL_TEXTURE0 + ACCUM_UNIT);
    glGenTextures(1, &accumTex[cur]);
    glBindTexture(GL_TEXTURE_2D, accumTex[cur]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    // [C2] TAA 重投影：历史 uv 不一定落在整数像素上，改成 GL_LINEAR 做双线性重采样
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenFramebuffers(1, &accumFBO[cur]);
    glBindFramebuffer(GL_FRAMEBUFFER, accumFBO[cur]);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, accumTex[cur], 0);
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) printf("[ERR] accum FBO incomplete: 0x%X\n", st);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static void makeScreenTarget(int w, int h) {
    glActiveTexture(GL_TEXTURE0 + POST_SCRATCH_UNIT);
    glGenTextures(1, &screenTex);
    glBindTexture(GL_TEXTURE_2D, screenTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenFramebuffers(1, &screenFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, screenFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, screenTex, 0);
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) printf("[ERR] screen FBO incomplete: 0x%X\n", st);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// G1：RGBA16F 线性 HDR 解析图 / Bloom 各级中间图
static void makePostTarget(GLuint& tex, GLuint& fbo, int w, int h) {
    glActiveTexture(GL_TEXTURE0 + POST_SCRATCH_UNIT);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) printf("[ERR] post FBO incomplete: 0x%X (%dx%d)\n", st, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static void rebuildTargets(int w, int h) {
    if (w < 1) w = 1; if (h < 1) h = 1;
    renderW = w; renderH = h;
    glDeleteTextures(2, accumTex);
    glDeleteFramebuffers(2, accumFBO);
    if (screenTex) { glDeleteTextures(1, &screenTex); glDeleteFramebuffers(1, &screenFBO); screenTex = 0; screenFBO = 0; }
    if (hdrTex) { glDeleteTextures(1, &hdrTex); glDeleteFramebuffers(1, &hdrFBO); hdrTex = 0; hdrFBO = 0; }
    for (int i = 0; i < BLOOM_LEVELS; i++) {
        if (bloomDownTex[i]) { glDeleteTextures(1, &bloomDownTex[i]); glDeleteFramebuffers(1, &bloomDownFBO[i]); bloomDownTex[i] = 0; bloomDownFBO[i] = 0; }
        if (bloomUpTex[i]) { glDeleteTextures(1, &bloomUpTex[i]); glDeleteFramebuffers(1, &bloomUpFBO[i]); bloomUpTex[i] = 0; bloomUpFBO[i] = 0; }
    }
    cur = 0; makeAccumTarget(w, h);
    cur = 1; makeAccumTarget(w, h);
    makeScreenTarget(w, h);
    makePostTarget(hdrTex, hdrFBO, w, h);
    for (int i = 0; i < BLOOM_LEVELS; i++) {
        int bw = w >> (i + 1); if (bw < 1) bw = 1;
        int bh = h >> (i + 1); if (bh < 1) bh = 1;
        makePostTarget(bloomDownTex[i], bloomDownFBO[i], bw, bh);
        makePostTarget(bloomUpTex[i], bloomUpFBO[i], bw, bh);
    }
    cur = 0; frame = 0;
}

// ---- D2：逐帧参数 UBO ----
// 37 个 vec4 = 592 字节，与 00_common.glsl 的 FrameBlock 逐槽对应（全 vec4 无 std140 对齐坑）。
struct FrameBlockData { float v[37][4]; };
static GLuint frameUBO = 0;

static void fillFrameBlock(FrameBlockData& b) {
    Basis cb = cameraBasis();
    computeNearFrame(cb);
    if (camMode == CamMode::Surface && gNear.enabled && autoExposureNear) {
        // 简单曝光关键帧：白天 1.0，太阳高度 0° 约 1.5，落到 -8° 蓝调约 2.3，更深夜景 2.4
        float s = gNear.localSunSin;
        float t = clampf((s + 0.17f) / 0.19f, 0.0f, 1.0f);
        t = t * t * (3.0f - 2.0f * t);
        exposure = 1.0f + 1.3f * (1.0f - t);
    }
    float aspect = (float)renderW / (float)renderH;
    float thf = tanf(camFovDeg * PI / 360.0f);
    PlanetProfile prof = currentProfile();
    FrameBlockData nb = {{ // 与 00_common.glsl FrameBlock 顺序严格一致
        { (float)renderW, (float)renderH, thf, aspect },                 // kRes
        { prevTanHalfFov, prevAspect, exposure, (float)gTime },          // kPrevFov
        { cb.pos.x, cb.pos.y, cb.pos.z, (float)frame },                  // kCamPos
        { cb.right.x, cb.right.y, cb.right.z, (float)ACCUM_MAX },        // kCamRight
        { cb.up.x, cb.up.y, cb.up.z, (float)debugView },                 // kCamUp
        { cb.fwd.x, cb.fwd.y, cb.fwd.z, (float)stepsView },              // kCamForward
        { prevBasis.pos.x, prevBasis.pos.y, prevBasis.pos.z, (float)stepsLight }, // kPrevCamPos
        { prevBasis.right.x, prevBasis.right.y, prevBasis.right.z, (float)planetPreset }, // kPrevCamRight
        { prevBasis.up.x, prevBasis.up.y, prevBasis.up.z, cloudCover },  // kPrevCamUp
        { prevBasis.fwd.x, prevBasis.fwd.y, prevBasis.fwd.z, atmoMieScale }, // kPrevCamFwd
        { sunDir.x, sunDir.y, sunDir.z, atmoHScale },                    // kSunDir
        { 10.0f, 10.0f, 10.0f, cloudSigmaScale },                        // kSunIllum
        { planetRot, prevPlanetRot, cloudPhaseG, powderK },              // kMiscA
        { silverGain, groundAlbedoScale, cloudShadowReady ? 1.0f : 0.0f, weatherDriftScale }, // kMiscB
        { gNear.up.x, gNear.up.y, gNear.up.z, gNear.enabled ? 1.0f : 0.0f },       // kNearUp
        { gNear.right.x, gNear.right.y, gNear.right.z, gNear.altKm },              // kNearRight
        { gNear.south.x, gNear.south.y, gNear.south.z, gNear.rKm },                // kNearSouth
        { gNear.moving ? 1.0f : 0.0f, gNear.localSunSin, gNear.localMoving ? 1.0f : 0.0f,
          gNearMoveKm + (camMode == CamMode::CloudSkim ? 1000.0f : 0.0f) }, // kNearMisc（第 8 轮：+1000 表示掠云，见 uSkimOn）
        { gNear.camFwdL.x, gNear.camFwdL.y, gNear.camFwdL.z, gNear.camLocalValid ? 1.0f : 0.0f }, // kNearCamFwd
        { gNear.camRightL.x, gNear.camRightL.y, gNear.camRightL.z, 0.0f },          // kNearCamRight
        { gNear.camUpL.x, gNear.camUpL.y, gNear.camUpL.z, 0.0f },                    // kNearCamUp
        { sceneAnchorP().x, sceneAnchorP().y, sceneAnchorP().z, 1.0f },              // kLocalAnchor
        // H3/H4：PlanetProfile（与 00_common.glsl 末尾 12 个 vec4 严格对应）
        { prof.atmTop, prof.betaR.x, prof.betaR.y, prof.betaR.z },                   // kProfAtmoA
        { prof.mieExt.x, prof.mieExt.y, prof.mieExt.z, prof.mieG },                  // kProfAtmoB
        { prof.mieSca.x, prof.mieSca.y, prof.mieSca.z, prof.hRayleigh },             // kProfAtmoC
        { prof.hMie, prof.ozoneScale, prof.absorbH, prof.aeroBL },                   // kProfAtmoD
        { prof.absorb.x, prof.absorb.y, prof.absorb.z, prof.hazeTau },               // kProfAbsorb
        { prof.hazeColor.x, prof.hazeColor.y, prof.hazeColor.z, prof.hazeG },        // kProfHaze
        { prof.hazeH, (float)prof.cloudStyle, prof.cloudBottom, prof.cloudTop },     // kProfCloudA
        { prof.cloudSigma.x, prof.cloudSigma.y, prof.cloudSigma.z, prof.cloudG },    // kProfCloudB
        { prof.cloudTint.x, prof.cloudTint.y, prof.cloudTint.z, (float)prof.texPreset }, // kProfCloudC
        { prof.groundAlbedo.x, prof.groundAlbedo.y, prof.groundAlbedo.z, 0.0f },     // kProfGroundA
        { prof.skyZen.x, prof.skyZen.y, prof.skyZen.z, 0.0f },                       // kProfSky
        { prof.skyHor.x, prof.skyHor.y, prof.skyHor.z, (float)prof.liquidType },     // kProfSkyHor
        // 14：上一帧近地相机基 + 眼高（贴地局部平面重投影）
        { gNear.prevCamFwdL.x, gNear.prevCamFwdL.y, gNear.prevCamFwdL.z, gNear.histAltKm }, // kPrevNearCamFwd
        { gNear.prevCamRightL.x, gNear.prevCamRightL.y, gNear.prevCamRightL.z, 0.0f }, // kPrevNearCamRight
        { gNear.prevCamUpL.x, gNear.prevCamUpL.y, gNear.prevCamUpL.z, 0.0f }           // kPrevNearCamUp
    }};
    b = nb;
}

static void uploadFrameBlock() {
    if (!frameUBO || !glBufferSubData || !glBindBufferBase) return;
    FrameBlockData b;
    syncWeatherTexture();   // 第 9 轮：星球/种子切换时先把专属天气图重传上来，再填 UBO 与烘云影
    fillFrameBlock(b);   // 内含 computeNearFrame：每帧只调一次，推进「上一帧近地相机基 / localMoving」
    glBindBuffer(GL_UNIFORM_BUFFER, frameUBO);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, (GLsizeiptr)sizeof(b), &b);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, frameUBO);
    // 15：云影 LUT 每帧都因自转/云演化重烘，重烘后只回填 ready 标志（kMiscB.z），
    // 不能再调一次 fillFrameBlock —— computeNearFrame 会把 gNear.prev* 覆盖成当前帧，
    // 让 TAA 贴地重投影退化成同 uv、localMoving 归零，拖动时历史按 6/64 帧直接糊上去（拖影根因）。
    if (ensureCloudShadowLUT()) {
        b.v[13][2] = cloudShadowReady ? 1.0f : 0.0f;
        glBufferSubData(GL_UNIFORM_BUFFER, 0, (GLsizeiptr)sizeof(b), &b);
    }
}

static void uploadSamplers(const Uniforms& u) {
    if (u.uNoise != -1) glUniform1i(u.uNoise, NOISE_UNIT);
    if (u.uGroundTex != -1) glUniform1i(u.uGroundTex, GROUND_UNIT);
    if (u.uTopoTex != -1) glUniform1i(u.uTopoTex, TOPO_UNIT);
    if (u.uLandMask != -1) glUniform1i(u.uLandMask, MASK_UNIT);
    if (u.uGroundTexMars != -1) glUniform1i(u.uGroundTexMars, GROUND_UNIT_MARS);
    if (u.uTopoTexMars != -1) glUniform1i(u.uTopoTexMars, TOPO_UNIT_MARS);
    if (u.uLandMaskMars != -1) glUniform1i(u.uLandMaskMars, MASK_UNIT_MARS);
    if (u.uGroundTexTitan != -1) glUniform1i(u.uGroundTexTitan, GROUND_UNIT_TITAN);
    if (u.uTopoTexTitan != -1) glUniform1i(u.uTopoTexTitan, TOPO_UNIT_TITAN);
    if (u.uLandMaskTitan != -1) glUniform1i(u.uLandMaskTitan, MASK_UNIT_TITAN);
    if (u.uBlueNoise != -1) glUniform1i(u.uBlueNoise, BLUE_NOISE_UNIT);
    if (u.uWorley != -1) glUniform1i(u.uWorley, WORLEY_UNIT);
    if (u.uWeather != -1) glUniform1i(u.uWeather, WEATHER_UNIT);
    if (u.uScatterLUT != -1) glUniform1i(u.uScatterLUT, SCATTER_LUT_UNIT);
    if (u.uCloudShadow != -1) glUniform1i(u.uCloudShadow, CLOUD_SHADOW_UNIT);
        // display program 不是 UBO：它只用 uResolution / uExposure / uAccum 三个小 uniform
}

static void bindTex2D(int unit, GLuint tex) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex);
}

static void bindTex3D(int unit, GLuint tex) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_3D, tex);
}

static void grabBloomUniforms(GLuint p) {
    UB.uSrc = loc(p, "uSrc");
    UB.uDown = loc(p, "uDown");
    UB.uResolution = loc(p, "uResolution");
    UB.uTexelSize = loc(p, "uTexelSize");
    UB.uMode = loc(p, "uMode");
    UB.uThreshold = loc(p, "uThreshold");
    UB.uKnee = loc(p, "uKnee");
    UB.uScatter = loc(p, "uScatter");
}

static void uploadDisplayUniforms(const Uniforms& u) {
    if (u.uResolution != -1) glUniform2f(u.uResolution, (float)renderW, (float)renderH);
    if (u.uExposure != -1) glUniform1f(u.uExposure, exposure);
    if (u.uHdr != -1) glUniform1i(u.uHdr, POST_TEX_UNIT);
    if (u.uBloom != -1) glUniform1i(u.uBloom, POST_DOWN_UNIT);
    if (u.uColorLUT != -1) glUniform1i(u.uColorLUT, COLOR_LUT_UNIT);
    if (u.uBloomIntensity != -1) glUniform1f(u.uBloomIntensity, bloomGain * BLOOM_BASE_INTENSITY);
    if (u.uVignette != -1) glUniform1f(u.uVignette, vignetteGain * VIGNETTE_BASE);
    if (u.uGrain != -1) glUniform1f(u.uGrain, grainGain * GRAIN_BASE);
    if (u.uGrade != -1) glUniform1f(u.uGrade, gradeStrength);
    if (u.uPostOn != -1) glUniform1f(u.uPostOn, debugView == 0 ? 1.0f : 0.0f);
    if (u.uFrame != -1) glUniform1i(u.uFrame, frame);
}

static void bindAccum(const Uniforms& u, GLuint tex) {
    if (u.uAccum == -1) return;
    bindTex2D(ACCUM_UNIT, tex);
    glUniform1i(u.uAccum, ACCUM_UNIT);
}

// 单个 Bloom pass：mode 0/1 降采样（mode0 带亮部阈值），mode 2 上采样 + 当前级 down 相加
static void runBloomPass(GLuint fbo, int w, int h, GLuint srcTex, int srcW, int srcH,
                         GLuint downTex, int mode, float scatter) {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
    glUseProgram(progBloom);
    if (UB.uSrc != -1) glUniform1i(UB.uSrc, POST_TEX_UNIT);
    if (UB.uDown != -1) glUniform1i(UB.uDown, POST_DOWN_UNIT);
    if (UB.uResolution != -1) glUniform2f(UB.uResolution, (float)w, (float)h);
    if (UB.uTexelSize != -1) glUniform2f(UB.uTexelSize, 1.0f / (float)srcW, 1.0f / (float)srcH);
    if (UB.uMode != -1) glUniform1i(UB.uMode, mode);
    if (UB.uThreshold != -1) glUniform1f(UB.uThreshold, 0.85f);
    if (UB.uKnee != -1) glUniform1f(UB.uKnee, 0.5f);
    if (UB.uScatter != -1) glUniform1f(UB.uScatter, scatter);
    bindTex2D(POST_TEX_UNIT, srcTex);
    if (downTex) bindTex2D(POST_DOWN_UNIT, downTex);
    glBindVertexArray(quadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

// ---- 渲染一帧 ----
static bool uiVisible = true;
static bool g_cineRecordActive = false;
static bool g_imguiReady = false;
static bool g_uiFrameBegun = false;
static void drawImGuiFrame();
static void draw() {
    ensureScatterLUT();   // D1：星球/雾霾/标高改动后按需重烘 LUT（默认参数只烘一次）
    uploadFrameBlock();   // D2：几十个逐帧 uniform 一次性进 UBO（含云影 LUT 重烘与 ready 标志回填）

    // pass 1：累积 → accumFBO[cur]，读 accumTex[1-cur]
    glBindFramebuffer(GL_FRAMEBUFFER, accumFBO[cur]);
    glViewport(0, 0, renderW, renderH);
    glUseProgram(progAccum);
    uploadSamplers(U_acc);
    bindAccum(U_acc, accumTex[1 - cur]);
    glBindVertexArray(quadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // pass 2（G1）：TAA 累积缓冲解析成线性 HDR 图（曝光在这里乘好）
    glBindFramebuffer(GL_FRAMEBUFFER, hdrFBO);
    glViewport(0, 0, renderW, renderH);
    glUseProgram(progResolve);
    uploadDisplayUniforms(U_res);
    bindAccum(U_res, accumTex[cur]);
    glBindVertexArray(quadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // pass 3（G1）：Bloom 多级降采样 → 上采样；调试通道关闭后处理以保持画面干净
    if (debugView == 0 && progBloom) {
        for (int i = 0; i < BLOOM_LEVELS; i++) {
            int dw = renderW >> (i + 1); if (dw < 1) dw = 1;
            int dh = renderH >> (i + 1); if (dh < 1) dh = 1;
            GLuint srcTex = (i == 0) ? hdrTex : bloomDownTex[i - 1];
            int sw = (i == 0) ? renderW : (renderW >> i); if (sw < 1) sw = 1;
            int sh = (i == 0) ? renderH : (renderH >> i); if (sh < 1) sh = 1;
            runBloomPass(bloomDownFBO[i], dw, dh, srcTex, sw, sh, 0, (i == 0) ? 0 : 1, 0.0f);
        }
        for (int i = BLOOM_LEVELS - 2; i >= 0; i--) {
            int dw = renderW >> (i + 1); if (dw < 1) dw = 1;
            int dh = renderH >> (i + 1); if (dh < 1) dh = 1;
            GLuint srcTex = (i == BLOOM_LEVELS - 2) ? bloomDownTex[BLOOM_LEVELS - 1] : bloomUpTex[i + 1];
            int sw = renderW >> (i + 2); if (sw < 1) sw = 1;
            int sh = renderH >> (i + 2); if (sh < 1) sh = 1;
            runBloomPass(bloomUpFBO[i], dw, dh, srcTex, sw, sh, bloomDownTex[i], 2, 0.92f);
        }
    }

    // pass 4（G1/G2）：HDR + Bloom → ACES → gamma → 3D LUT 分级 → 暗角/颗粒/dither → screenFBO
    glBindFramebuffer(GL_FRAMEBUFFER, screenFBO);
    glViewport(0, 0, renderW, renderH);
    glUseProgram(progDisplay);
    uploadSamplers(U_disp);
    uploadDisplayUniforms(U_disp);
    bindTex2D(POST_TEX_UNIT, hdrTex);
    bindTex2D(POST_DOWN_UNIT, bloomUpTex[0]);
    bindTex3D(COLOR_LUT_UNIT, colorLUTTex);
    bindTex2D(BLUE_NOISE_UNIT, blueNoiseTex);
    glBindVertexArray(quadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // H1：上采样到窗口默认 framebuffer；同分辨率保留 1:1 像素路径，保证旧 --shot 与同尺寸窗口像素一致
    if ((winW != renderW || winH != renderH) && progUpscale) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, winW, winH);
        glDisable(GL_BLEND);
        glUseProgram(progUpscale);
        glActiveTexture(GL_TEXTURE0 + POST_TEX_UNIT);
        glBindTexture(GL_TEXTURE_2D, screenTex);
        glUniform1i(locUpSrc, POST_TEX_UNIT);
        glUniform2f(locUpSrcSize, (float)renderW, (float)renderH);
        glUniform2f(locUpDstSize, (float)winW, (float)winH);
        // 轻微锐化：内部比例越低补偿越多（0.5×→0.22），上限压低并配合 shader 内邻域钳制防 halo 环
        float upScale = fmaxf((float)renderW / (float)winW, (float)renderH / (float)winH);
        glUniform1f(locUpSharpen, clampf((1.0f - upScale) * 0.45f, 0.0f, 0.22f));
        glBindVertexArray(quadVAO);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    } else {
        // blit 到默认 framebuffer（窗口大小，线性拉伸；主要给 1:1 或兜底）
        glBindFramebuffer(GL_READ_FRAMEBUFFER, screenFBO);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, renderW, renderH, 0, 0, winW, winH, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    // [C2] 记下这一帧用的相机基，下一帧重投影时它就是「上一帧相机」
    prevBasis = cameraBasis();
    prevAspect = (float)renderW / (float)renderH;
    prevTanHalfFov = tanf(camFovDeg * PI / 360.0f);
    prevPlanetRot = planetRot;   // 下一帧 TAA 重投影的上一帧自转角

    if (debugView == 0) frame++;
    else frame = 0;
    cur = 1 - cur;

    // H2：每帧末尾叠加现代控制台（仅交互模式；--shot/--cine 不画 UI 保证干净截图）
    if (!g_autoShotActive && !g_cineRecordActive) drawImGuiFrame();
}

// ---- 动态分辨率 ----
// 15：升档加「连续命中 + 冷却」两道闸，降档保持随时响应。
// 视频量化：用户实测录屏里 75% 档 27fps（37ms）→ 降 50% 档 → 一松手回到 <18ms → 又升回 75%，
// 6 秒内 4 次换档；每次换档都重建 FBO、TAA 从 0 重开（噪声爆点）+ 清晰度突变，观感像画面“跳一下/撕裂”。
// 升档阈值收紧到 12.5ms（75% 档成本 ≈ 50% 档的 2.25 倍，12.5×2.25≈28ms 仍在 33ms 降档线以内），
// 且连续两轮评估命中才升档，换档后 3 轮冷却期内不许升档。
static int scaleCooldown = 0;
static int scaleUpStreak = 0;
static void autoScale() {
    if (scaleLocked || emaMs <= 0) return;
    // 固定档位 {0.25, 0.4, 0.5, 0.75, 1.0}：先按当前比例定位档位下标，每轮只升/降一档（第 8 轮从 4 档加到 5 档，插 0.4）。
    // 旧写法「乘法调比例再 snap 回最近档位」会把新比例弹回原档，导致动态分辨率彻底失效。
    static const float rungs[5] = {0.25f, 0.40f, 0.50f, 0.75f, 1.0f};
    int idx = 0;
    bool found = false;
    for (int i = 0; i < 5; i++) {
        if (fabsf(rungs[i] - scaleTarget) < 1e-3f) { idx = i; found = true; break; }
    }
    if (!found) return;
    int oldIdx = idx;

    bool wantDown, wantUp;
    if (targetFps > 0) {
        // 目标帧率模式：按 1000/targetFps 预算自动调节内部渲染比例，
        // 配合 H1 双三次上采样尽量把 2K 窗口维持在目标帧率附近。
        float budget = 1000.0f / (float)targetFps;
        wantDown = emaMs > budget * 1.08f;
        wantUp = emaMs < budget * 0.65f;
    } else {
        // H0：33ms 降档 / 18ms 升档滞回；15：升档收紧到 12.5ms 且要连续两轮 + 冷却
        wantDown = emaMs > 33.0f;
        wantUp = emaMs < 12.5f;
    }
    if (wantDown) {
        scaleUpStreak = 0;
        // 第 8 轮：掠云性能档——最低可降到 40%（探索 A 对比：0.4 与 0.5 画质几乎无差，0.375 开始发软，0.25 明显糊），其它模式仍允许 25%
        int minIdx = (camMode == CamMode::CloudSkim) ? 1 : 0;
        if (idx > minIdx) idx--;
    } else if (wantUp) {
        if (scaleCooldown <= 0 && ++scaleUpStreak >= 2 && idx < 4) { idx++; scaleUpStreak = 0; }
    } else {
        scaleUpStreak = 0;
    }
    if (scaleCooldown > 0) scaleCooldown--;
    // 档位没变就保持现状；换档后清掉 TAA 历史采样与 EMA，避免新比例的帧被旧历史叠成拖影。
    if (idx == oldIdx) return;
    scaleTarget = rungs[idx];
    renderScale = rungs[idx];
    skipSamples = 15;
    emaMs = 0;
    scaleCooldown = 3;
    scaleUpStreak = 0;
}

// ---- 自动运镜 ----
static void autoTick() {
    if (autoMode == 0 || camMode != CamMode::Orbit) return;   // 自动运镜仍只驱动旧 Orbit 相机
    autoHold++;
    if (autoHold < 6) return;   // 每 6 帧动一下
    autoHold = 0;

    if (autoMode == 1) {        // 环绕一周
        yaw += 0.005f; return;
    }

    if (autoMode == 2) {        // 俯冲穿云
        autoPhase = fminf(2.2f, autoPhase + 0.0025f);
        float t = autoPhase;
        if (t < 1.0f) {
            float k = easeInOut(t);
            dist = lerpf(3.2f, 1.002f, k);
            pitch = lerpf(0.45f, 0.0f, k);
            yaw += 0.006f;
        } else if (t >= 1.3f) {
            float k = easeInOut((t - 1.3f) / 0.9f);
            dist = lerpf(1.002f, 2.4f, k);
            pitch = lerpf(0.0f, 0.25f, k);
        }
        if (t >= 2.2f) autoMode = 0;
        return;
    }

    // 模式 3：太空→云顶平视→穿云→云下→拉回（一镜到底）
    autoPhase = fminf(3.0f, autoPhase + 0.004f);
    float t = autoPhase;
    if (t < 0.85f) {
        float k = easeInOut(t / 0.85f);
        dist = lerpf(3.2f, 1.0045f, k);
        pitch = lerpf(0.5f, 0.0f, k);
        lookTilt = 0.0f; yaw += 0.005f;
    } else if (t < 1.3f) {
        float k = easeInOut((t - 0.85f) / 0.45f);
        dist = 1.0045f; pitch = 0.0f; lookTilt = k; yaw += 0.006f;
    } else if (t < 1.65f) {
        float k = easeInOut((t - 1.3f) / 0.35f);
        dist = lerpf(1.0045f, 1.0004f, k); pitch = 0.0f; lookTilt = 1.0f;
    } else if (t < 2.1f) {
        dist = 1.0004f; pitch = 0.0f; lookTilt = 1.0f; yaw += 0.005f;
    } else {
        float k = easeInOut((t - 2.1f) / 0.9f);
        dist = lerpf(1.0004f, 3.2f, k);
        pitch = lerpf(0.0f, 0.5f, k);
        lookTilt = 1.0f - k; yaw += 0.003f;
    }
    if (t >= 3.0f) autoMode = 0;
}

// ---- 交互输入 ----
static bool dragging = false;
static int lastX = 0, lastY = 0;

static HWND g_hwnd = nullptr;

static void requestShot() { pendingShot = true; }

// ---- 录屏（BMP 序列帧，零依赖；合成见 frames_to_video.py）----
static bool recording = false;
static int recFrameCount = 0;
static std::string recDir;

static void startRec() {
    recDir = baseDir + "rec\\";
    CreateDirectoryA(recDir.c_str(), nullptr);
    recFrameCount = 0;
    recording = true;
    printf("[rec] start -> %s\n", recDir.c_str());
}
static void stopRec() {
    recording = false;
    printf("[rec] stop: %d 帧已存到 %s （合成: python frames_to_video.py rec）\n", recFrameCount, recDir.c_str());
}
static void toggleRec() { if (recording) stopRec(); else startRec(); }

static void recCapture() {
    if (!recording) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, screenFBO);
    std::vector<unsigned char> px((size_t)renderW * renderH * 4);
    glReadPixels(0, 0, renderW, renderH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    char name[300];
    snprintf(name, sizeof(name), "%sframe_%06d.bmp", recDir.c_str(), recFrameCount);
    saveBMP(name, renderW, renderH, px);
    recFrameCount++;
}

// ---- 控制面板（Win32 控件，零依赖；F4 显示/隐藏）----
static HWND g_panel = nullptr;
static bool panelVisible = true;

static int irnd(float v) { return (int)(v >= 0.0f ? v + 0.5f : v - 0.5f); }

enum {
    IDC_PLANET0 = 2000, IDC_PLANET1, IDC_PLANET2,
    IDC_AUTO, IDC_SHOT, IDC_REC, IDC_RESET,
    IDC_SL_CH = 3000, IDC_SL_SUN, IDC_SL_CLOUD, IDC_SL_EXPO, IDC_SL_STEPS,
    IDC_SL_ATMO_MIE, IDC_SL_ATMO_H, IDC_SL_CLOUD_SIGMA, IDC_SL_CLOUD_G,
    IDC_SL_POWDER, IDC_SL_SILVER, IDC_SL_GROUND, IDC_SL_ROT,
    IDC_SL_BLOOM, IDC_SL_VIGNETTE, IDC_SL_GRAIN, IDC_SL_GRADE,
    IDC_VAL_BASE = 4000
};

static void updateValText(int id, const char* text) {
    if (!g_panel) return;
    HWND lbl = GetDlgItem(g_panel, IDC_VAL_BASE + id);
    if (lbl) SetWindowTextA(lbl, text);
}

static void fmtVal(int id, float v, char* buf, size_t n) {
    switch (id) {
    case IDC_SL_CH: case IDC_SL_STEPS: snprintf(buf, n, "%d", (int)v); break;
    case IDC_SL_SUN: snprintf(buf, n, "%.0f", v); break;
    case IDC_SL_ROT: snprintf(buf, n, "%.1f", v); break;
    default: snprintf(buf, n, "%.2f", v); break;
    }
}

static void syncSliderPos(int id, int v) {
    if (!g_panel) return;
    HWND tb = GetDlgItem(g_panel, id);
    if (tb) SendMessageA(tb, TBM_SETPOS, TRUE, (LPARAM)v);
}

static void syncSliders() {
    if (!g_panel) return;
    syncSliderPos(IDC_SL_CH, debugView);
    syncSliderPos(IDC_SL_SUN, irnd(sunElDeg));
    syncSliderPos(IDC_SL_CLOUD, irnd(cloudCover * 100.0f));
    syncSliderPos(IDC_SL_EXPO, irnd(100.0f * logf(exposure / 0.02f) / logf(600.0f)));
    syncSliderPos(IDC_SL_STEPS, stepsView);
    syncSliderPos(IDC_SL_ATMO_MIE, irnd(atmoMieScale * 100.0f));
    syncSliderPos(IDC_SL_ATMO_H, irnd(atmoHScale * 100.0f));
    syncSliderPos(IDC_SL_CLOUD_SIGMA, irnd(cloudSigmaScale * 100.0f));
    syncSliderPos(IDC_SL_CLOUD_G, irnd(cloudPhaseG * 100.0f));
    syncSliderPos(IDC_SL_POWDER, irnd(powderK * 100.0f));
    syncSliderPos(IDC_SL_SILVER, irnd(silverGain * 100.0f));
    syncSliderPos(IDC_SL_GROUND, irnd(groundAlbedoScale * 100.0f));
    syncSliderPos(IDC_SL_ROT, irnd(planetRotSpeed * 10.0f));
    syncSliderPos(IDC_SL_BLOOM, irnd(bloomGain * 100.0f));
    syncSliderPos(IDC_SL_VIGNETTE, irnd(vignetteGain * 100.0f));
    syncSliderPos(IDC_SL_GRAIN, irnd(grainGain * 100.0f));
    syncSliderPos(IDC_SL_GRADE, irnd(gradeStrength * 100.0f));
}

static void refreshValLabels() {
    char b[40];
    fmtVal(IDC_SL_CH, (float)debugView, b, sizeof(b)); updateValText(IDC_SL_CH, b);
    fmtVal(IDC_SL_SUN, sunElDeg, b, sizeof(b)); updateValText(IDC_SL_SUN, b);
    fmtVal(IDC_SL_CLOUD, cloudCover, b, sizeof(b)); updateValText(IDC_SL_CLOUD, b);
    fmtVal(IDC_SL_EXPO, exposure, b, sizeof(b)); updateValText(IDC_SL_EXPO, b);
    fmtVal(IDC_SL_STEPS, (float)stepsView, b, sizeof(b)); updateValText(IDC_SL_STEPS, b);
    fmtVal(IDC_SL_ATMO_MIE, atmoMieScale, b, sizeof(b)); updateValText(IDC_SL_ATMO_MIE, b);
    fmtVal(IDC_SL_ATMO_H, atmoHScale, b, sizeof(b)); updateValText(IDC_SL_ATMO_H, b);
    fmtVal(IDC_SL_CLOUD_SIGMA, cloudSigmaScale, b, sizeof(b)); updateValText(IDC_SL_CLOUD_SIGMA, b);
    fmtVal(IDC_SL_CLOUD_G, cloudPhaseG, b, sizeof(b)); updateValText(IDC_SL_CLOUD_G, b);
    fmtVal(IDC_SL_POWDER, powderK, b, sizeof(b)); updateValText(IDC_SL_POWDER, b);
    fmtVal(IDC_SL_SILVER, silverGain, b, sizeof(b)); updateValText(IDC_SL_SILVER, b);
    fmtVal(IDC_SL_GROUND, groundAlbedoScale, b, sizeof(b)); updateValText(IDC_SL_GROUND, b);
    fmtVal(IDC_SL_ROT, planetRotSpeed, b, sizeof(b)); updateValText(IDC_SL_ROT, b);
    fmtVal(IDC_SL_BLOOM, bloomGain, b, sizeof(b)); updateValText(IDC_SL_BLOOM, b);
    fmtVal(IDC_SL_VIGNETTE, vignetteGain, b, sizeof(b)); updateValText(IDC_SL_VIGNETTE, b);
    fmtVal(IDC_SL_GRAIN, grainGain, b, sizeof(b)); updateValText(IDC_SL_GRAIN, b);
    fmtVal(IDC_SL_GRADE, gradeStrength, b, sizeof(b)); updateValText(IDC_SL_GRADE, b);
}

static void applySlider(int id, int pos) {
    float v;
    switch (id) {
    case IDC_SL_CH: debugView = pos; resetHistory(); v = (float)pos; break;
    case IDC_SL_SUN: sunElDeg = (float)pos; sunDir = sunDirFromElevation(sunElDeg); resetHistory(); v = sunElDeg; break;
    case IDC_SL_CLOUD: cloudCover = pos / 100.0f; resetHistory(); v = cloudCover; break;
    case IDC_SL_EXPO: exposure = 0.02f * powf(600.0f, pos / 100.0f); autoExposureNear = false; v = exposure; break;
    case IDC_SL_STEPS: stepsView = pos; resetHistory(); v = (float)pos; break;
    case IDC_SL_ATMO_MIE: atmoMieScale = pos / 100.0f; resetHistory(); v = atmoMieScale; break;
    case IDC_SL_ATMO_H: atmoHScale = pos / 100.0f; resetHistory(); v = atmoHScale; break;
    case IDC_SL_CLOUD_SIGMA: cloudSigmaScale = pos / 100.0f; resetHistory(); v = cloudSigmaScale; break;
    case IDC_SL_CLOUD_G: cloudPhaseG = pos / 100.0f; resetHistory(); v = cloudPhaseG; break;
    case IDC_SL_POWDER: powderK = pos / 100.0f; resetHistory(); v = powderK; break;
    case IDC_SL_SILVER: silverGain = pos / 100.0f; resetHistory(); v = silverGain; break;
    case IDC_SL_GROUND: groundAlbedoScale = pos / 100.0f; resetHistory(); v = groundAlbedoScale; break;
    case IDC_SL_ROT: planetRotSpeed = pos / 10.0f; v = planetRotSpeed; break;
    case IDC_SL_BLOOM: bloomGain = pos / 100.0f; v = bloomGain; break;
    case IDC_SL_VIGNETTE: vignetteGain = pos / 100.0f; v = vignetteGain; break;
    case IDC_SL_GRAIN: grainGain = pos / 100.0f; v = grainGain; break;
    case IDC_SL_GRADE: gradeStrength = pos / 100.0f; v = gradeStrength; break;
    default: return;
    }
    char buf[40];
    fmtVal(id, v, buf, sizeof(buf));
    updateValText(id, buf);
}

static void makeSlider(HWND panel, int id, const char* label, int x, int y, int w, int minV, int maxV, int init) {
    CreateWindowExA(0, "STATIC", label, WS_CHILD | WS_VISIBLE, x, y + 4, 86, 18, panel, nullptr, nullptr, nullptr);
    HWND tb = CreateWindowExA(0, TRACKBAR_CLASSA, "", WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS, x + 92, y, w, 24, panel, (HMENU)(intptr_t)id, nullptr, nullptr);
    SendMessageA(tb, TBM_SETRANGE, TRUE, MAKELPARAM(minV, maxV));
    SendMessageA(tb, TBM_SETPOS, TRUE, init);
    CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE, x + 92 + w + 6, y + 4, 60, 18, panel, (HMENU)(intptr_t)(IDC_VAL_BASE + id), nullptr, nullptr);
}

static void makeButton(HWND panel, int id, const char* label, int x, int y, int w, int h) {
    CreateWindowExA(0, "BUTTON", label, WS_CHILD | WS_VISIBLE | WS_TABSTOP, x, y, w, h, panel, (HMENU)(intptr_t)id, nullptr, nullptr);
}

static void resetParams() {
    atmoMieScale = atmoHScale = cloudSigmaScale = 1.0f;
    cloudPhaseG = powderK = silverGain = 1.0f;
    groundAlbedoScale = 1.0f;   // 真彩色贴图默认倍率 1.0（旧值 5.0 是 Blue Marble 上线前的遗留）
    exposure = 1.0f;
    stepsView = 96;             // E2 默认主步进
    planetRotSpeed = 3.0f;      // 自转速度默认 3°/s（不重置当前朝向）
    bloomGain = vignetteGain = grainGain = gradeStrength = 1.0f;
    cloudCover = CLOUD_COVER[planetPreset];
    profileVersion++;           // 恢复当前星球的内置 profile（自定义星球恢复默认实验室起点）
    syncSliders();
    refreshValLabels();
    resetHistory();
}

static LRESULT CALLBACK PanelProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_HSCROLL: {
        HWND tb = (HWND)lp;
        int id = GetDlgCtrlID(tb);
        int pos = (int)SendMessageA(tb, TBM_GETPOS, 0, 0);
        applySlider(id, pos);
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        switch (id) {
        case IDC_PLANET0: applyPlanet(0); syncSliders(); refreshValLabels(); break;
        case IDC_PLANET1: applyPlanet(1); syncSliders(); refreshValLabels(); break;
        case IDC_PLANET2: applyPlanet(2); syncSliders(); refreshValLabels(); break;
        case IDC_AUTO: autoMode = (autoMode + 1) % 4; autoPhase = 0; autoHold = 0; break;
        case IDC_SHOT: requestShot(); break;
        case IDC_REC: toggleRec(); break;
        case IDC_RESET: resetParams(); break;
        }
        break;
    }
    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        panelVisible = false;
        break;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
    return 0;
}

static void createPanel(HINSTANCE hInst) {
    WNDCLASSA pc = {};
    pc.style = CS_HREDRAW | CS_VREDRAW;
    pc.lpfnWndProc = PanelProc;
    pc.hInstance = hInst;
    pc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    pc.lpszClassName = "planet_panel";
    RegisterClassA(&pc);

    g_panel = CreateWindowExA(0, "planet_panel", "参数面板 (F4 显示/隐藏)",
        WS_POPUP | WS_CAPTION | WS_SYSMENU, 60, 40, 360, 834, nullptr, nullptr, hInst, nullptr);

    int x = 8, w = 168;
    makeButton(g_panel, IDC_PLANET0, "地球", x, 10, 56, 26);
    makeButton(g_panel, IDC_PLANET1, "火星", x + 60, 10, 56, 26);
    makeButton(g_panel, IDC_PLANET2, "土卫六", x + 120, 10, 66, 26);
    makeButton(g_panel, IDC_AUTO, "运镜", x, 42, 56, 26);
    makeButton(g_panel, IDC_SHOT, "截图", x + 60, 42, 56, 26);
    makeButton(g_panel, IDC_REC, "录屏", x + 120, 42, 56, 26);
    makeButton(g_panel, IDC_RESET, "重置", x + 180, 42, 56, 26);

    int y = 80, step = 40;
    makeSlider(g_panel, IDC_SL_CH, "通道 0-6", x, y, w, 0, 6, 0); y += step;
    makeSlider(g_panel, IDC_SL_SUN, "太阳仰角", x, y, w, -80, 80, 21); y += step;
    makeSlider(g_panel, IDC_SL_CLOUD, "云量", x, y, w, 0, 100, 50); y += step;
    makeSlider(g_panel, IDC_SL_EXPO, "曝光", x, y, w, 0, 100, 61); y += step;
    makeSlider(g_panel, IDC_SL_STEPS, "主步进", x, y, w, 16, 160, 96); y += step;
    y += 6;
    makeSlider(g_panel, IDC_SL_ATMO_MIE, "雾霾", x, y, w, 0, 1000, 100); y += step;
    makeSlider(g_panel, IDC_SL_ATMO_H, "标高", x, y, w, 0, 1000, 100); y += step;
    makeSlider(g_panel, IDC_SL_CLOUD_SIGMA, "云消光", x, y, w, 0, 1000, 100); y += step;
    makeSlider(g_panel, IDC_SL_CLOUD_G, "云相位", x, y, w, 0, 1000, 100); y += step;
    makeSlider(g_panel, IDC_SL_POWDER, "powder", x, y, w, 0, 1000, 100); y += step;
    makeSlider(g_panel, IDC_SL_SILVER, "银边", x, y, w, 0, 1000, 100); y += step;
    makeSlider(g_panel, IDC_SL_GROUND, "地面反照", x, y, w, 0, 1000, 100); y += step;
    makeSlider(g_panel, IDC_SL_ROT, "自转°/s", x, y, w, 0, 200, 30); y += step;
    y += 6;
    makeSlider(g_panel, IDC_SL_BLOOM, "Bloom", x, y, w, 0, 300, 100); y += step;
    makeSlider(g_panel, IDC_SL_VIGNETTE, "暗角", x, y, w, 0, 200, 100); y += step;
    makeSlider(g_panel, IDC_SL_GRAIN, "颗粒", x, y, w, 0, 200, 100); y += step;
    makeSlider(g_panel, IDC_SL_GRADE, "色调", x, y, w, 0, 100, 100); y += step;

    syncSliders();
    refreshValLabels();
    ShowWindow(g_panel, SW_SHOW);
}

// ---- H2：现代控制台（Dear ImGui）----
static char uiSearch[64] = "";

// GBK 源字符串 → UTF-8（ImGui 文本必须 UTF-8；控制台 printf 继续走 GBK）
static std::string U8(const char* s) {
    if (!s || !*s) return std::string();
    int n = MultiByteToWideChar(CP_ACP, 0, s, -1, nullptr, 0);
    if (n <= 1) return std::string(s);
    std::wstring ws((size_t)n, L'\0');
    MultiByteToWideChar(CP_ACP, 0, s, -1, &ws[0], n);
    int m = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string out((size_t)(m > 0 ? m - 1 : 0), '\0');
    if (m > 1) WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), -1, &out[0], m, nullptr, nullptr);
    return out;
}

// 悬浮提示尾部文案：u8 字面量编译后即为 UTF-8 字节，不受 -fexec-charset=GBK 影响
static const char* const kTipDoubleClickReset = u8"双击数值可直接输入；右键可单项重置";
static const char* const kTipRightClickReset = u8"右键可单项重置";

// 非 ASCII 符号：显式 UTF-8 字节转义，绕过 -fexec-charset=GBK（否则 ImGui 按 UTF-8 画成 ??）
static const char* const kU8Deg    = "\xC2\xB0";      // °
static const char* const kU8Arrow  = "\xE2\x86\x92";  // →
static const char* const kU8MidDot = "\xC2\xB7";      // ·
static const char* const kU8Approx  = "\xE2\x89\x88";  // ≈
static const char* const kU8Up     = "\xE2\x86\x91";  // ↑

// 统一悬浮提示：gbkDesc 经 U8() 转 UTF-8，utf8Extra 为已编码的 UTF-8 尾部（可空）；
// PushTextWrapPos 给长提示自动换行，避免 tooltip 被撑成一长条。
static void uiTooltip(const char* gbkDesc, const char* utf8Extra = nullptr) {
    std::string body = U8(gbkDesc ? gbkDesc : "");
    if (utf8Extra && *utf8Extra) {
        body += "\n";
        body += utf8Extra;
    }
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.0f);
    ImGui::SetTooltip("%s", body.c_str());
    ImGui::PopTextWrapPos();
}

// 可撤销参数快照（不含内部 LUT / 相机位置等临时量）
struct UiParams {
    int planetPreset, debugView, stepsView, surfaceClockMode;
    float sunElDeg, cloudCover, exposure, atmoMieScale, atmoHScale, cloudSigmaScale;
    float cloudPhaseG, powderK, silverGain, groundAlbedoScale, planetRotSpeed;
    float bloomGain, vignetteGain, grainGain, gradeStrength, weatherDriftScale;
    float camFovDeg;
};
static UiParams captureParams() {
    return UiParams{ planetPreset, debugView, stepsView, surfaceClockMode,
        sunElDeg, cloudCover, exposure, atmoMieScale, atmoHScale, cloudSigmaScale,
        cloudPhaseG, powderK, silverGain, groundAlbedoScale, planetRotSpeed,
        bloomGain, vignetteGain, grainGain, gradeStrength, weatherDriftScale, camFovDeg };
}
static void restoreParams(const UiParams& p) {
    planetPreset = p.planetPreset; debugView = p.debugView; stepsView = p.stepsView;
    surfaceClockMode = p.surfaceClockMode;
    sunElDeg = p.sunElDeg; sunDir = sunDirFromElevation(sunElDeg);
    cloudCover = p.cloudCover; exposure = p.exposure; autoExposureNear = false;
    atmoMieScale = p.atmoMieScale; atmoHScale = p.atmoHScale; cloudSigmaScale = p.cloudSigmaScale;
    cloudPhaseG = p.cloudPhaseG; powderK = p.powderK; silverGain = p.silverGain;
    groundAlbedoScale = p.groundAlbedoScale; planetRotSpeed = p.planetRotSpeed;
    bloomGain = p.bloomGain; vignetteGain = p.vignetteGain; grainGain = p.grainGain;
    gradeStrength = p.gradeStrength; weatherDriftScale = p.weatherDriftScale;
    camFovDeg = p.camFovDeg;
    resetHistory();
}
static std::vector<UiParams> g_uiUndo;
static bool g_uiHasAB = false;
static UiParams g_uiABSaved{};
static bool g_uiShowAB = false;

static void pushUndo(const UiParams& before) {
    if (g_uiUndo.size() >= 32) g_uiUndo.erase(g_uiUndo.begin());
    g_uiUndo.push_back(before);
}

// 标签放不下右侧时压缩滑块宽度：保证滑块 ≥140px，右侧标签完整显示；短标签保持默认宽
static void uiSliderFitWidth(const char* label) {
    std::string lab = U8(label);
    float labelW = ImGui::CalcTextSize(lab.c_str()).x;
    float avail = ImGui::GetContentRegionAvail().x;
    if (labelW + 12.0f > avail - 140.0f)
        ImGui::SetNextItemWidth(fmaxf(140.0f, avail - labelW - 12.0f));
}

// 带悬浮说明和右键单项重置的滑块
static bool uiSliderFloat(const char* label, const char* desc, float* v, float mn, float mx, const char* fmt, float def) {
    uiSliderFitWidth(label);
    bool ch = ImGui::SliderFloat(U8(label).c_str(), v, mn, mx, fmt);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        uiTooltip(desc, kTipDoubleClickReset);
    if (ImGui::BeginPopupContextItem()) {
        ImGui::TextUnformatted(U8("单项重置").c_str());
        if (ImGui::Button(U8("恢复默认值").c_str())) *v = def;
        ImGui::EndPopup();
    }
    return ch;
}
static bool uiSliderInt(const char* label, const char* desc, int* v, int mn, int mx, int def) {
    uiSliderFitWidth(label);
    bool ch = ImGui::SliderInt(U8(label).c_str(), v, mn, mx);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        uiTooltip(desc, kTipRightClickReset);
    if (ImGui::BeginPopupContextItem()) {
        if (ImGui::Button(U8("恢复默认值").c_str())) *v = def;
        ImGui::EndPopup();
    }
    return ch;
}

// 日晷盘：太阳仰角半圆刻度（白昼 / 晨昏 / 夜晚三态，阈值与画面着色一致）
static void drawSunDial(float elDeg) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    const float padX = 10.0f, padY = 8.0f;
    const float lineH = ImGui::GetTextLineHeight();

    bool day = elDeg > 8.0f;
    bool night = elDeg < -6.0f;
    ImU32 stateCol = day ? IM_COL32(255, 206, 92, 255)
                  : (night ? IM_COL32(120, 150, 205, 255) : IM_COL32(255, 145, 72, 255));
    const char* stateTxt = day ? "白昼" : (night ? "夜晚" : "晨昏");

    std::string title = U8("太阳仰角");
    char valBuf[32];
    snprintf(valBuf, sizeof(valBuf), "%+.0f", elDeg);
    std::string chipTxt = U8(stateTxt) + " " + valBuf + kU8Deg;
    ImVec2 tsChip = ImGui::CalcTextSize(chipTxt.c_str());

    const float dialH = 76.0f;
    float h = padY + lineH + 6.0f + dialH + padY;

    // 卡片底色：按天色纵向轻染色（白天暖蓝 / 晨昏橙紫 / 夜晚深蓝）
    ImU32 topC, botC;
    if (day)       { topC = IM_COL32(30, 46, 68, 255); botC = IM_COL32(16, 22, 32, 255); }
    else if (night){ topC = IM_COL32(17, 23, 42, 255); botC = IM_COL32(10, 13, 24, 255); }
    else           { topC = IM_COL32(48, 31, 47, 255); botC = IM_COL32(18, 18, 28, 255); }
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(16, 20, 28, 255), 8.0f);
    dl->AddRectFilledMultiColor(ImVec2(p.x + 1.0f, p.y + 1.0f), ImVec2(p.x + w - 1.0f, p.y + h - 1.0f),
                                topC, topC, botC, botC);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), IM_COL32(52, 64, 82, 255), 8.0f);

    // 标题 + 右侧状态 chip
    dl->AddText(ImVec2(p.x + padX, p.y + padY), IM_COL32(210, 220, 235, 255), title.c_str());
    ImVec2 chipMin(p.x + w - padX - tsChip.x - 12.0f, p.y + padY - 2.0f);
    ImVec2 chipMax(chipMin.x + tsChip.x + 12.0f, chipMin.y + lineH + 2.0f);
    dl->AddRectFilled(chipMin, chipMax, (stateCol & 0x00FFFFFFu) | (58u << 24), 5.0f);
    dl->AddRect(chipMin, chipMax, stateCol, 5.0f, 0, 1.0f);
    dl->AddText(ImVec2(chipMin.x + 6.0f, chipMin.y + 1.0f), IM_COL32(235, 240, 248, 255), chipTxt.c_str());

    // 表盘几何
    float dialTop = p.y + padY + lineH + 6.0f;
    float dialBot = p.y + h - padY;
    float cx = p.x + w * 0.5f;
    float cy = dialBot - 2.0f;
    float r = fminf((w - 2.0f * padX - 24.0f) * 0.5f, dialH - 22.0f);

    // 夜晚点缀小星点（确定性伪随机，不污染 rand 状态）
    if (night) {
        for (int i = 0; i < 8; i++) {
            float hx = fabsf(fmodf(sinf(i * 12.9898f) * 43758.5453f, 1.0f));
            float hy = fabsf(fmodf(sinf(i * 78.233f) * 12543.235f, 1.0f));
            ImVec2 sp(p.x + padX + hx * (w - 2.0f * padX), dialTop + 4.0f + hy * (dialH - 12.0f));
            dl->AddCircleFilled(sp, (i % 3 == 0) ? 1.4f : 1.0f,
                                IM_COL32(180, 200, 235, (ImU32)(110 + (i % 3) * 45)));
        }
    }

    // 地平线基线 + 半圆弧（-90°..+90°）
    dl->AddLine(ImVec2(cx - r - 14.0f, cy), ImVec2(cx + r + 14.0f, cy),
                IM_COL32(110, 130, 155, 220), 1.5f);
    dl->PathArcTo(ImVec2(cx, cy), r, -PI, 0.0f, 32);
    dl->PathStroke(IM_COL32(80, 100, 128, 220), false, 1.5f);

    // 每 30° 刻度点
    for (int k = -60; k <= 60; k += 30) {
        float a = k * PI / 180.0f;
        ImVec2 q(cx + sinf(a) * r, cy - cosf(a) * r);
        dl->AddCircleFilled(q, 1.8f, IM_COL32(120, 140, 165, 220));
    }

    // 角度标注：-60° / 0° / +60°
    const int labDeg[3] = { -60, 0, 60 };
    const char* labTxt[3] = { "-60", "0", "+60" };
    for (int i = 0; i < 3; i++) {
        float a = labDeg[i] * PI / 180.0f;
        ImVec2 q(cx + sinf(a) * r, cy - cosf(a) * r);
        std::string t = std::string(labTxt[i]) + kU8Deg;
        ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        ImVec2 lp(q.x - ts.x * 0.5f, q.y - ts.y - 4.0f);
        lp.x = clampf(lp.x, p.x + padX, p.x + w - padX - ts.x);
        dl->AddText(lp, IM_COL32(150, 165, 185, 255), t.c_str());
    }
    // 地平线标注（基线左端，不压弧）
    std::string horizon = U8("地平线");
    ImVec2 tsH = ImGui::CalcTextSize(horizon.c_str());
    dl->AddText(ImVec2(p.x + padX, cy - tsH.y * 0.5f), IM_COL32(130, 145, 165, 255), horizon.c_str());

    // 太阳圆点（clamp 到 -80..80）+ 光晕
    float e = clampf(elDeg, -80.0f, 80.0f);
    float ea = e * PI / 180.0f;
    ImVec2 sp(cx + sinf(ea) * r, cy - cosf(ea) * r);
    dl->AddCircleFilled(sp, 9.0f, (stateCol & 0x00FFFFFFu) | (55u << 24));
    dl->AddCircleFilled(sp, 5.0f, stateCol);

    ImGui::Dummy(ImVec2(w, h));
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        uiTooltip("太阳仰角：>8° 白昼，-6~8° 晨昏，<-6° 夜晚；弧上圆点对应当前高度角");
}

// 云层高度剖面：自适应线性 / 对数刻度，显示相机与云带、大气顶的相对位置
static void drawCloudProfile(float camAltKm) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    const float padX = 10.0f, padY = 8.0f;
    const float lineH = ImGui::GetTextLineHeight();

    PlanetProfile prof = currentProfile();
    float Rkm = planetRadiusKm();
    float base = (prof.cloudBottom - 1.0f) * Rkm;
    float topC = (prof.cloudTop - 1.0f) * Rkm;
    float atm  = (prof.atmTop - 1.0f) * Rkm;
    float cam  = fmaxf(0.0f, camAltKm);

    const char* stTxt; ImU32 stCol;
    if (cam < base)       { stTxt = "云下"; stCol = IM_COL32(110, 150, 220, 255); }
    else if (cam <= topC) { stTxt = "云内"; stCol = IM_COL32(255, 190, 90, 255); }
    else                  { stTxt = "云上"; stCol = IM_COL32(90, 200, 220, 255); }

    std::string title = U8("云层高度剖面");
    if (camMode == CamMode::CloudSkim) title += U8(" · 掠云");
    std::string chipTxt = U8(stTxt);
    ImVec2 tsChip = ImGui::CalcTextSize(chipTxt.c_str());

    float threshold = fmaxf(30.0f, topC * 1.25f);
    bool logMode = cam > threshold;

    float axisMax;
    if (logMode) {
        float m = fmaxf(cam, atm);
        axisMax = powf(10.0f, ceilf(log10f(fmaxf(m, 1000.0f))));
    } else {
        float cand = fmaxf(30.0f, topC * 1.25f);
        axisMax = ceilf(cand / 10.0f) * 10.0f;
    }

    bool atmOnAxis = atm <= axisMax;

    // 图例数值（实时从 profile / 半径换算，不写死地球）
    char cb[32], ct[32], cc[32], ca[32];
    snprintf(cb, sizeof(cb), "%.1f", base);
    snprintf(ct, sizeof(ct), "%.1f", topC);
    snprintf(cc, sizeof(cc), cam >= 100.0f ? "%.1f" : "%.2f", cam);
    snprintf(ca, sizeof(ca), "%.1f", atm);
    std::string line1 = U8("云底 ") + cb + " km " + kU8Arrow + " " + U8("云顶 ") + ct + " km";

    std::string line2a = U8("相机 ") + cc + " km " + kU8MidDot + " " + chipTxt;
    std::string line2b;
    if (cam > atm) {
        float above = cam - atm;
        float ratio = cam / fmaxf(1.0f, Rkm);
        char rb[32], ab[32];
        snprintf(rb, sizeof(rb), "%.2f", ratio);
        snprintf(ab, sizeof(ab), above >= 100.0f ? "%.1f" : "%.2f", above);
        line2b = std::string(kU8Approx) + rb + U8(" 倍半径 ") + kU8MidDot + U8(" 超大气顶 ") + ab + " km";
    }
    ImVec2 tsL2a = ImGui::CalcTextSize(line2a.c_str());
    ImVec2 tsL2b = line2b.empty() ? ImVec2(0.0f, 0.0f) : ImGui::CalcTextSize(line2b.c_str());
    bool twoLine2 = !line2b.empty() && (tsL2a.x + 10.0f + tsL2b.x > w - 2.0f * padX);

    // 轴标注文本先建好，按最宽文本实测左侧标签列宽（上限 124px）
    struct Lab { float km; std::string text; bool isCam; };
    std::vector<Lab> labs;
    labs.push_back({0.0f, U8("地表 0"), false});
    labs.push_back({base, U8("云底 ") + cb + " km", false});
    labs.push_back({topC, U8("云顶 ") + ct + " km", false});
    if (atmOnAxis) labs.push_back({atm, U8("大气顶 ") + ca + " km", false});
    labs.push_back({cam, U8("相机 ") + cc + " km", true});
    float maxLabW = 0.0f;
    for (auto& L : labs) maxLabW = fmaxf(maxLabW, ImGui::CalcTextSize(L.text.c_str()).x);
    float labelCol = clampf(maxLabW + 10.0f, 40.0f, 124.0f);
    auto fitLabel = [&](std::string s) -> std::string {
        if (ImGui::CalcTextSize(s.c_str()).x <= labelCol - 6.0f) return s;
        size_t sp = s.find(" km");
        if (sp != std::string::npos) s.erase(sp, 1);
        return s;
    };

    // 布局：标题行 / 图形区 / 图例行
    float plotTop = p.y + padY + lineH + 6.0f;
    float plotH = logMode ? 80.0f : 74.0f;
    float plotBot = plotTop + plotH;
    float plotX0 = p.x + padX + labelCol;
    float plotX1 = p.x + w - padX;

    auto yOf = [&](float km) -> float {
        km = clampf(km, 0.0f, axisMax);
        float t = logMode ? log10f(1.0f + km) / log10f(1.0f + axisMax)
                          : km / axisMax;
        return plotBot - t * plotH;
    };

    float legendY1 = plotBot + 6.0f;
    float legendY2 = legendY1 + lineH + 2.0f;
    float h = twoLine2 ? (legendY2 + lineH + 2.0f + padY) : (legendY2 + padY);

    // 卡片底 + 描边
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(16, 20, 28, 255), 8.0f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), IM_COL32(52, 64, 82, 255), 8.0f);

    // 标题行 + 状态 chip
    dl->AddText(ImVec2(p.x + padX, p.y + padY), IM_COL32(210, 220, 235, 255), title.c_str());
    ImVec2 chipMin(p.x + w - padX - tsChip.x - 12.0f, p.y + padY - 2.0f);
    ImVec2 chipMax(chipMin.x + tsChip.x + 12.0f, chipMin.y + lineH + 2.0f);
    dl->AddRectFilled(chipMin, chipMax, (stCol & 0x00FFFFFFu) | (58u << 24), 5.0f);
    dl->AddRect(chipMin, chipMax, stCol, 5.0f, 0, 1.0f);
    dl->AddText(ImVec2(chipMin.x + 6.0f, chipMin.y + 1.0f), IM_COL32(235, 240, 248, 255), chipTxt.c_str());

    // 云带（亮蓝填充 + 淡描边）
    dl->AddRectFilled(ImVec2(plotX0, yOf(topC)), ImVec2(plotX1, yOf(base)),
                      IM_COL32(110, 170, 230, 86), 4.0f);
    dl->AddRect(ImVec2(plotX0, yOf(topC)), ImVec2(plotX1, yOf(base)),
                IM_COL32(140, 190, 240, 120), 4.0f, 0, 1.0f);
    // 地表线
    dl->AddLine(ImVec2(plotX0, yOf(0.0f)), ImVec2(plotX1, yOf(0.0f)),
                IM_COL32(95, 115, 135, 220), 1.0f);

    // 大气顶线（在轴内画出；超出轴顶时在图形顶部提示）
    if (atmOnAxis)
        dl->AddLine(ImVec2(plotX0, yOf(atm)), ImVec2(plotX1, yOf(atm)),
                    IM_COL32(150, 130, 200, 130), 1.0f);
    else {
        std::string t = U8("大气顶 ") + ca + " km " + kU8Up;
        ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        dl->AddText(ImVec2(plotX1 - ts.x, plotTop + 2.0f),
                    IM_COL32(150, 130, 200, 230), t.c_str());
    }

    // 轴标注：地表 / 云底 / 云顶 / 大气顶 / 相机；全部留在左列，碰撞只调行距
    for (auto& L : labs) L.km = clampf(L.km, 0.0f, axisMax);
    std::sort(labs.begin(), labs.end(), [&](const Lab& a, const Lab& b) {
        return yOf(a.km) < yOf(b.km);
    });
    float prevY = -1e9f;
    for (auto& L : labs) {
        float ly = yOf(L.km);
        if (ly < prevY + 13.0f) ly = prevY + 13.0f;
        prevY = ly;
        if (ly > plotBot + 4.0f) continue;  // 底部标签过挤时省略文字，标记线仍保留
        std::string txt = fitLabel(L.text);
        ImVec2 ts = ImGui::CalcTextSize(txt.c_str());
        float lx = plotX0 - 6.0f - ts.x;
        lx = clampf(lx, p.x + padX, plotX0 - 6.0f);
        dl->AddText(ImVec2(lx, ly - ts.y * 0.5f), L.isCam ? stCol : IM_COL32(160, 175, 195, 255), txt.c_str());
    }

    // 相机标记：橙色横线（只在图形区内）+ 左侧三角箭头
    float cy = yOf(cam);
    dl->AddLine(ImVec2(plotX0, cy), ImVec2(plotX1, cy), IM_COL32(255, 170, 74, 230), 1.5f);
    dl->AddTriangleFilled(ImVec2(plotX0, cy), ImVec2(plotX0 + 10.0f, cy - 5.0f),
                          ImVec2(plotX0 + 10.0f, cy + 5.0f), IM_COL32(255, 170, 74, 255));

    // 图例行（与图形区不重叠）
    dl->AddText(ImVec2(p.x + padX, legendY1), IM_COL32(170, 185, 205, 255), line1.c_str());
    dl->AddText(ImVec2(p.x + padX, legendY2), IM_COL32(210, 220, 235, 255), line2a.c_str());
    if (!line2b.empty()) {
        if (twoLine2) {
            float y3 = legendY2 + lineH + 2.0f;
            dl->AddText(ImVec2(p.x + padX, y3), IM_COL32(170, 185, 205, 255), line2b.c_str());
        } else {
            dl->AddText(ImVec2(p.x + padX + tsL2a.x + 10.0f, legendY2),
                        IM_COL32(170, 185, 205, 255), line2b.c_str());
        }
    }

    ImGui::Dummy(ImVec2(w, h));
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        uiTooltip("云层高度剖面：蓝带是云层区间，橙线是相机；近地用线性刻度，太空视角自动切换对数刻度");
}

static void styleImGui() {
    ImGuiStyle& s = ImGui::GetStyle();
    ImGui::StyleColorsDark();
    s.WindowRounding = 10.0f; s.ChildRounding = 8.0f; s.FrameRounding = 6.0f;
    s.PopupRounding = 6.0f; s.ScrollbarRounding = 6.0f; s.GrabRounding = 6.0f;
    s.WindowBorderSize = 1.0f; s.FrameBorderSize = 0.0f;
    s.WindowPadding = ImVec2(14, 12); s.FramePadding = ImVec2(10, 5);
    s.ItemSpacing = ImVec2(8, 7); s.ScrollbarSize = 10.0f;
    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.070f, 0.085f, 0.115f, 0.94f);
    c[ImGuiCol_ChildBg] = ImVec4(0.095f, 0.115f, 0.155f, 0.75f);
    c[ImGuiCol_PopupBg] = ImVec4(0.085f, 0.100f, 0.135f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(0.23f, 0.28f, 0.36f, 0.85f);
    c[ImGuiCol_FrameBg] = ImVec4(0.14f, 0.17f, 0.23f, 0.95f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.18f, 0.23f, 0.31f, 0.95f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.20f, 0.27f, 0.37f, 0.95f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.13f, 0.18f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(0.16f, 0.22f, 0.31f, 0.90f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.21f, 0.30f, 0.42f, 0.95f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.24f, 0.35f, 0.50f, 1.0f);
    c[ImGuiCol_Button] = ImVec4(0.16f, 0.21f, 0.30f, 0.95f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.23f, 0.32f, 0.45f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.28f, 0.42f, 0.60f, 1.0f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.36f, 0.68f, 0.92f, 1.0f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.52f, 0.82f, 1.00f, 1.0f);
    c[ImGuiCol_CheckMark] = ImVec4(0.40f, 0.80f, 0.98f, 1.0f);
    c[ImGuiCol_Text] = ImVec4(0.90f, 0.93f, 0.97f, 1.0f);
    c[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.61f, 0.70f, 1.0f);
    c[ImGuiCol_Separator] = ImVec4(0.22f, 0.27f, 0.35f, 0.85f);
}

// ---- H4：自定义星球 JSON 保存/读取 + 内置预设导出 ----
static void jsonWriteVec3(std::ofstream& f, const char* key, v3 v, bool comma = true) {
    f << "  \"" << key << "\": [" << v.x << ", " << v.y << ", " << v.z << "]" << (comma ? "," : "") << "\n";
}
static bool writeProfileJson(const std::string& path, const std::string& name, const PlanetProfile& p) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.setf(std::ios::fixed); f.precision(6);
    f << "{\n  \"name\": \"" << name << "\",\n";
    f << "  \"atmTop\": " << p.atmTop << ",\n";
    jsonWriteVec3(f, "betaR", p.betaR);
    jsonWriteVec3(f, "mieExt", p.mieExt);
    jsonWriteVec3(f, "mieSca", p.mieSca);
    f << "  \"mieG\": " << p.mieG << ",\n  \"hRayleigh\": " << p.hRayleigh << ",\n  \"hMie\": " << p.hMie << ",\n";
    f << "  \"ozoneScale\": " << p.ozoneScale << ",\n  \"aeroBL\": " << p.aeroBL << ",\n";
    jsonWriteVec3(f, "absorb", p.absorb);
    f << "  \"absorbH\": " << p.absorbH << ",\n  \"hazeTau\": " << p.hazeTau << ",\n  \"hazeH\": " << p.hazeH << ",\n  \"hazeG\": " << p.hazeG << ",\n";
    jsonWriteVec3(f, "hazeColor", p.hazeColor);
    f << "  \"cloudStyle\": " << p.cloudStyle << ",\n  \"cloudBottom\": " << p.cloudBottom << ",\n  \"cloudTop\": " << p.cloudTop << ",\n";
    jsonWriteVec3(f, "cloudSigma", p.cloudSigma);
    f << "  \"cloudG\": " << p.cloudG << ",\n";
    jsonWriteVec3(f, "cloudTint", p.cloudTint);
    f << "  \"texPreset\": " << p.texPreset << ",\n";
    jsonWriteVec3(f, "groundAlbedo", p.groundAlbedo);
    jsonWriteVec3(f, "skyZen", p.skyZen);
    jsonWriteVec3(f, "skyHor", p.skyHor);
    f << "  \"liquidType\": " << p.liquidType << ",\n";
    f << "  \"weatherSeed\": " << p.weatherSeed << "\n}\n";   // 第 9 轮：自定义云层纹理种子（旧 JSON 没有此键 → 读回时保留当前值）
    return (bool)f;
}
static const char* jsonKeyPos(const std::string& s, const char* key) {
    std::string pat = std::string("\"") + key + "\"";
    size_t k = s.find(pat);
    if (k == std::string::npos) return nullptr;
    k = s.find(':', k + pat.size());
    if (k == std::string::npos) return nullptr;
    const char* p = s.c_str() + k + 1;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}
static bool jsonGetFloat(const std::string& s, const char* key, float& out) {
    const char* p = jsonKeyPos(s, key);
    if (!p || (*p != '-' && *p != '+' && *p != '.' && (*p < '0' || *p > '9'))) return false;
    char* e = nullptr;
    float v = strtof(p, &e);
    if (e == p) return false;
    out = v; return true;
}
static bool jsonGetInt(const std::string& s, const char* key, int& out) {
    float v;
    if (!jsonGetFloat(s, key, v)) return false;
    out = (int)lroundf(v); return true;
}
static bool jsonGetVec3(const std::string& s, const char* key, v3& out) {
    const char* p = jsonKeyPos(s, key);
    if (!p || *p != '[') return false;
    p++;
    char* e = nullptr;
    float a = strtof(p, &e); if (e == p) return false;
    while (*e == ' ' || *e == ',') e++;
    float b = strtof(e, &e); if (*e != ',' && *e != ' ') { }
    while (*e == ' ' || *e == ',') e++;
    float c = strtof(e, &e);
    out = v3{a, b, c}; return true;
}
static bool readProfileJson(const std::string& path, PlanetProfile& p, std::string& nameOut) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t pos = s.find("\"name\"");
    if (pos != std::string::npos) {
        size_t q1 = s.find('"', s.find(':', pos) + 1);
        size_t q2 = s.find('"', q1 + 1);
        if (q1 != std::string::npos && q2 != std::string::npos && q2 > q1) nameOut = s.substr(q1 + 1, q2 - q1 - 1);
    }
    PlanetProfile q = p;
    jsonGetFloat(s, "atmTop", q.atmTop);
    jsonGetVec3(s, "betaR", q.betaR); jsonGetVec3(s, "mieExt", q.mieExt); jsonGetVec3(s, "mieSca", q.mieSca);
    jsonGetFloat(s, "mieG", q.mieG); jsonGetFloat(s, "hRayleigh", q.hRayleigh); jsonGetFloat(s, "hMie", q.hMie);
    jsonGetFloat(s, "ozoneScale", q.ozoneScale); jsonGetFloat(s, "aeroBL", q.aeroBL);
    jsonGetVec3(s, "absorb", q.absorb); jsonGetFloat(s, "absorbH", q.absorbH);
    jsonGetFloat(s, "hazeTau", q.hazeTau); jsonGetFloat(s, "hazeH", q.hazeH); jsonGetFloat(s, "hazeG", q.hazeG);
    jsonGetVec3(s, "hazeColor", q.hazeColor);
    jsonGetInt(s, "cloudStyle", q.cloudStyle); jsonGetFloat(s, "cloudBottom", q.cloudBottom); jsonGetFloat(s, "cloudTop", q.cloudTop);
    jsonGetVec3(s, "cloudSigma", q.cloudSigma); jsonGetFloat(s, "cloudG", q.cloudG);
    jsonGetVec3(s, "cloudTint", q.cloudTint); jsonGetInt(s, "texPreset", q.texPreset);
    jsonGetVec3(s, "groundAlbedo", q.groundAlbedo); jsonGetVec3(s, "skyZen", q.skyZen); jsonGetVec3(s, "skyHor", q.skyHor);
    jsonGetInt(s, "liquidType", q.liquidType);
    jsonGetInt(s, "weatherSeed", q.weatherSeed);   // 第 9 轮：缺失时保留原种子，向后兼容
    // 合法性夹紧，防止手改 JSON 把云层/大气顺序弄反
    if (q.cloudTop <= q.cloudBottom + 1e-5f) q.cloudTop = q.cloudBottom + 1e-4f;
    if (q.atmTop <= q.cloudTop + 1e-5f) q.atmTop = q.cloudTop + 0.01f;
    if (q.cloudStyle < 1 || q.cloudStyle > 4) q.cloudStyle = 4;
    if (q.texPreset < 0 || q.texPreset > 2) q.texPreset = 2;
    q.hazeH = fmaxf(q.hazeH, 1e-4f); q.absorbH = fmaxf(q.absorbH, 1e-4f);
    q.hRayleigh = fmaxf(q.hRayleigh, 1e-5f); q.hMie = fmaxf(q.hMie, 1e-5f);
    q.mieG = clampf(q.mieG, 0.1f, 0.95f); q.cloudG = clampf(q.cloudG, 0.1f, 0.95f);
    p = q;
    return true;
}
static void exportBuiltinPresets() {
    CreateDirectoryA("presets", nullptr);
    const char* names[4] = { "earth", "mars", "titan", "venus" };
    for (int i = 0; i < 4; i++) {
        char path[128]; snprintf(path, sizeof(path), "presets/%s.json", names[i]);
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
            writeProfileJson(path, names[i], gProfiles[i]);
    }
}

// 递归安全的路径字符过滤（避免自定义文件名跳出 presets/）
static std::string safePresetFileName(const char* in) {
    std::string s;
    for (const char* p = in; p && *p && s.size() < 48; p++) {
        char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') s.push_back(c);
    }
    if (s.empty()) s = "my_planet";
    return s;
}

static void initImGui(HWND hwnd) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    styleImGui();
    // 中文字体：优先微软雅黑，兜底黑体；全量简体字表避免生僻字缺字
    ImFontConfig cfg;
    cfg.OversampleH = 2; cfg.OversampleV = 2; cfg.PixelSnapH = true;
    const char* fontPath = "C:\\Windows\\Fonts\\msyh.ttc";
    if (GetFileAttributesA(fontPath) == INVALID_FILE_ATTRIBUTES) fontPath = "C:\\Windows\\Fonts\\simhei.ttf";
    // 字形范围：ChineseFull 基础上追加箭头/数学运算符/几何图形/杂项符号区段；
    // 否则 → ≈ ↑ 等字形不在图集内，ImGui 回退画 '?'。ranges 静态持久化，供首次渲染构建图集时使用。
    static ImVector<ImWchar> g_fontRanges;
    {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesChineseFull());
        static const ImWchar extra[] = { 0x2190, 0x21FF, 0x2200, 0x22FF, 0x25A0, 0x25FF, 0x2600, 0x26FF, 0 };
        builder.AddRanges(extra);
        builder.BuildRanges(&g_fontRanges);
    }
    ImFont* f = io.Fonts->AddFontFromFileTTF(fontPath, 17.0f, &cfg, g_fontRanges.Data);
    if (!f) {
        printf("[H2] Chinese font load failed, fallback to default font\n");
        io.Fonts->AddFontDefault();
    }
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplOpenGL3_Init("#version 460");
    g_imguiReady = true;
    exportBuiltinPresets();
    printf("[H2] ImGui ready (font=%s)\n", fontPath);
}

// 画布/窗口尺寸联动：在 UI 里切输出分辨率
static void setOutputResolution(int w, int h) {
    RECT wr = { 0, 0, w, h };
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    if (g_hwnd) SetWindowPos(g_hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// 绘制整套现代控制面板（在 draw() 末帧后调用，动作下一帧生效）
static void drawImGuiUI() {
    if (!uiVisible) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + 14, vp->WorkPos.y + 14), ImGuiCond_FirstUseEver);
    float uiH = fminf(vp->WorkSize.y - 28.0f, (float)winH - 28.0f);
    if (uiH < 320.0f) uiH = 320.0f;
    ImGui::SetNextWindowSize(ImVec2(382, uiH), ImGuiCond_FirstUseEver);
    ImGui::Begin(U8("行星渲染控制台  ·  F4 显隐").c_str(), nullptr,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);

    // 顶部状态条（CloudSkim 时追加当前云层相对位置：云下/云内/云上）
    char stat[160];
    float ms = emaMs > 0.0f ? emaMs : 0.0f;
    {
        std::string modeTxt = camModeName(camMode);
        if (camMode == CamMode::CloudSkim)
            modeTxt += std::string(" ") + U8(skimAltStateName((float)(surfAltM / 1000.0)));
        snprintf(stat, sizeof(stat), "%s  |  %s  |  %dx%d -> %dx%d", modeTxt.c_str(),
                 (planetPreset == 0 ? "Earth" : (planetPreset == 1 ? "Mars" : (planetPreset == 2 ? "Titan" : (planetPreset == 3 ? "Venus" : "Custom Lab")))),
                 renderW, renderH, winW, winH);
        ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", stat);
    }
    if (ms > 0.0f) {
        snprintf(stat, sizeof(stat), "FPS %.0f  |  %.1f ms  |  internal %d%%%s", 1000.0f / ms, ms,
                 (int)lroundf(renderScale * 100.0f), scaleLocked ? " locked" : " auto");
        ImGui::TextDisabled("%s", stat);
    }
    ImGui::Separator();

    // 搜索框 + 撤销 / A-B / 重置
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##search", U8("搜索参数（例如：云 / 曝光 / 雾霾）").c_str(), uiSearch, sizeof(uiSearch));
    UiParams beforeThisFrame = captureParams();
    bool anyEdited = false;
    bool flatSearch = uiSearch[0] != 0;
    auto match = [&](const char* label, const char* desc) -> bool {
        if (!flatSearch) return true;
        std::string q(uiSearch);
        std::string l = U8(label), d = U8(desc);
        return l.find(q) != std::string::npos || d.find(q) != std::string::npos;
    };
    auto markEdited = [&](bool changed) {
        if (changed) {
            anyEdited = true;
            if (ImGui::IsItemDeactivatedAfterEdit()) pushUndo(beforeThisFrame);
        }
    };

    if (!flatSearch) {
        if (ImGui::Button(U8("撤销上一步").c_str())) {
            if (!g_uiUndo.empty()) { UiParams p = g_uiUndo.back(); g_uiUndo.pop_back(); restoreParams(p); }
        }
        ImGui::SameLine();
        if (ImGui::Button(g_uiShowAB ? U8("退出 A/B 对比").c_str() : U8("A/B 对比").c_str())) {
            if (!g_uiShowAB) { g_uiABSaved = captureParams(); g_uiHasAB = true; g_uiShowAB = true; }
            else g_uiShowAB = false;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            uiTooltip("先记住当前画面，继续调参；再点一下在“当前”和“记住的画面”间切换对比");
        ImGui::SameLine();
        if (ImGui::Button(U8("全部重置").c_str())) { pushUndo(beforeThisFrame); resetParams(); }
        if (g_uiShowAB && g_uiHasAB) {
            if (ImGui::Button(U8("看 A（记住的画面）").c_str())) { UiParams cur = captureParams(); restoreParams(g_uiABSaved); g_uiABSaved = cur; }
            ImGui::SameLine();
            if (ImGui::Button(U8("应用 B（当前参数）").c_str())) { g_uiShowAB = false; }
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.35f, 1.0f), "%s", U8("A/B 对比中：点按钮在两套参数间交换").c_str());
        }
    }

    // 视角与星球按钮（搜索时隐藏）
    if (!flatSearch) {
        if (ImGui::CollapsingHeader(U8("视角与时间").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            float halfW = (ImGui::GetContentRegionAvail().x - 8.0f) * 0.5f;
            auto modeBtn = [&](const char* name, CamMode m) {
                bool active = (camMode == m);
                if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.52f, 0.78f, 1.0f));
                if (ImGui::Button(U8(name).c_str(), ImVec2(halfW, 30))) { switchCameraMode(m); anyEdited = true; }
                if (active) ImGui::PopStyleColor();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                    if (m == CamMode::Orbit) uiTooltip("围绕星球旋转的轨道视角");
                    else if (m == CamMode::FreeFly) uiTooltip("六自由度自由飞行：贴近地表/云层探索");
                    else if (m == CamMode::Surface) uiTooltip("站在地表某点：慢速时光 + 自由转头，可看日出日落");
                    else if (m == CamMode::CloudSkim) uiTooltip("掠云视角：贴着云层顶部掠过/穿云巡航，高度按当前星球云层自适应");
                    else uiTooltip("电影时间线运镜：太空弧线 -> 云顶 -> 穿云 -> 落地");
                }
                ImGui::SameLine();
            };
            modeBtn("轨道 Orbit", CamMode::Orbit);
            modeBtn("掠云 CloudSkim", CamMode::CloudSkim);
            ImGui::NewLine();
            modeBtn("自由 FreeFly", CamMode::FreeFly);
            modeBtn("地面 Surface", CamMode::Surface);
            ImGui::NewLine();
            modeBtn("电影 Cine", CamMode::Cine);
            ImGui::NewLine();
            ImGui::TextDisabled("%s", U8("地面/自由：拖拽转头 · WASD 移动 · QE 升降 · 滚轮 FOV").c_str());
            if (camMode == CamMode::CloudSkim) {
                ImGui::TextDisabled("%s", U8("掠云：拖拽转向/俯仰 · WASD 调速 · QE 调高度 · 滚轮 FOV").c_str());
                // ① 高度：0 云底以下 → 0.25 云内中部 → 0.5 云顶 → 1 云顶上方一个云厚
                bool chH = uiSliderFloat("掠云高度", "归一化高度：0=云底以下，0.25=云内中部，0.5=云顶，0.75~1=云顶上方；按当前星球云底~云顶实时换算成 km",
                                         &skimHeightNorm, 0.0f, 1.0f, "%.2f", SKIM_HEIGHT_DEFAULT);
                float skimAltKm = skimAltKmFor(skimHeightNorm);
                PlanetProfile sp = currentProfile();
                float sBase = (sp.cloudBottom - 1.0f) * planetRadiusKm();
                float sTop  = (sp.cloudTop - 1.0f) * planetRadiusKm();
                ImGui::TextDisabled("%s %.1f km  (%s  %.1f~%.1f km)", U8("实际高度").c_str(), skimAltKm,
                                    U8(skimAltStateName(skimAltKm)).c_str(), sBase, sTop);
                // ② 速度：掠飞线速度（对数刻度 5~20000 km/h，常用低速段仍可细调；默认 300）
                uiSliderFitWidth("掠飞速度 (km/h)");
                bool chS = ImGui::SliderFloat(U8("掠飞速度 (km/h)").c_str(), &skimSpeedKmh, SKIM_SPEED_MIN, SKIM_SPEED_MAX, "%.0f",
                                              ImGuiSliderFlags_Logarithmic);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                    uiTooltip("掠飞线速度（对数刻度 5~20000 km/h）：沿当前朝向的大圆切向巡航；W/S 按比例加减速，Shift 加倍；极高速下会丢弃 TAA 历史防拖影");
                if (chS) skimSpeedKmh = clampf(skimSpeedKmh, 0.0f, SKIM_SPEED_MAX);
                char perBuf[96];
                if (skimSpeedKmh > 1.0f) {
                    float mins = 2.0f * PI * planetRadiusKm() / skimSpeedKmh * 60.0f;
                    char b[48];
                    if (mins < 1.0f) snprintf(b, sizeof(b), "%.0f s", mins * 60.0f);
                    else if (mins < 60.0f) snprintf(b, sizeof(b), "%.1f min", mins);
                    else snprintf(b, sizeof(b), "%.1f h", mins / 60.0f);
                    snprintf(perBuf, sizeof(perBuf), "%s %s", U8("绕星球一圈约").c_str(), b);
                } else snprintf(perBuf, sizeof(perBuf), "%s", U8("悬停（速度 0）").c_str());
                ImGui::TextDisabled("%s", perBuf);
                markEdited(chH); markEdited(chS);
            }
            ImGui::Spacing();
            ImGui::TextUnformatted(U8("地面时间流速").c_str());
            const char* clockNames[3] = { "真实 1x", "沉浸 60x", "演示 720x" };
            float cwBtn = (ImGui::GetContentRegionAvail().x - 16.0f) / 3.0f;
            bool clockLinked = (camMode == CamMode::Surface || camMode == CamMode::Cine || camMode == CamMode::CloudSkim);
            for (int i = 0; i < 3; i++) {
                float tol = fmaxf(0.0005f, CLOCK_SPEED_DPS[i] * 0.02f);
                bool active = (surfaceClockMode == i) && (!clockLinked || fabsf(planetRotSpeed - CLOCK_SPEED_DPS[i]) <= tol);
                if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.52f, 0.78f, 1.0f));
                if (ImGui::Button(U8(clockNames[i]).c_str(), ImVec2(cwBtn, 0))) {
                    applyClockPreset(i, true);
                    weatherDriftScale = CLOCK_WEATHER_SCALE[i];
                    resetHistory();
                    anyEdited = true;
                }
                if (active) ImGui::PopStyleColor();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                    if (i == 0) uiTooltip("真实速度：16 小时/天（0.004 deg/s），地面几乎静止");
                    else if (i == 1) uiTooltip("沉浸档：60 倍速（0.25 deg/s），适合在地面看云卷云舒和晨昏变化");
                    else uiTooltip("演示档：720 倍速（3 deg/s），快速看昼夜循环，地面会明显转动");
                }
                if (i < 2) ImGui::SameLine();
            }
            // 自转速度线性滑块（0.001~360 deg/s 对数刻度，精细覆盖 0.004~3 deg/s 常用段）：与上方预设联动
            {
                float rv = planetRotSpeed;
                uiSliderFitWidth("自转速度 (deg/s)");
                bool ch = ImGui::SliderFloat(U8("自转速度 (deg/s)").c_str(), &rv, 0.001f, 360.0f, "%.4f",
                                             ImGuiSliderFlags_Logarithmic);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                    uiTooltip("星球自转角速度（对数刻度 0.001~360 deg/s）：拖动后时间流速预设自动变为“自定义”，拖到预设值会重新高亮");
                if (ch) {
                    planetRotSpeed = clampf(rv, 0.0f, 360.0f);
                    int matched = -1;
                    for (int k = 0; k < 3; k++)
                        if (fabsf(planetRotSpeed - CLOCK_SPEED_DPS[k]) <= fmaxf(0.002f, CLOCK_SPEED_DPS[k] * 0.02f)) matched = k;
                    surfaceClockMode = matched;   // -1 = 自定义
                    if (matched >= 0) weatherDriftScale = CLOCK_WEATHER_SCALE[matched];
                }
                markEdited(ch);
                char perBuf[96];
                if (planetRotSpeed > 0.0001f) {
                    float sec = 360.0f / planetRotSpeed;
                    char b[48];
                    if (sec < 180.0f) snprintf(b, sizeof(b), "%.1f s", sec);
                    else if (sec < 7200.0f) snprintf(b, sizeof(b), "%.1f min (%.1f s)", sec / 60.0f, sec);
                    else snprintf(b, sizeof(b), "%.2f h", sec / 3600.0f);
                    snprintf(perBuf, sizeof(perBuf), "%s %s", U8("自转一圈").c_str(), b);
                } else snprintf(perBuf, sizeof(perBuf), "%s", U8("自转一圈：已暂停").c_str());
                ImGui::TextDisabled("%s", perBuf);
                ImGui::Spacing();
            }
            drawSunDial(sunElDeg);
            float camAlt = 0.0f;
            if (camMode == CamMode::Surface || camMode == CamMode::Cine || camMode == CamMode::CloudSkim) camAlt = (float)(surfAltM / 1000.0);
            else if (camMode == CamMode::FreeFly) camAlt = fmaxf(0.0f, (len3(cameraBasis().pos) - 1.0f) * planetRadiusKm());
            else camAlt = fmaxf(0.0f, (dist - 1.0f) * planetRadiusKm());
            drawCloudProfile(camAlt);
        }
        if (ImGui::CollapsingHeader(U8("星球预设").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            float pBtnW = (ImGui::GetContentRegionAvail().x - 16.0f) / 3.0f;
            auto planetBtn = [&](const char* name, int idx, float bw) {
                bool active = (planetPreset == idx);
                if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.26f, 0.56f, 0.80f, 1.0f));
                if (ImGui::Button(U8(name).c_str(), ImVec2(bw, 30))) { pushUndo(beforeThisFrame); applyPlanet(idx); anyEdited = true; }
                if (active) ImGui::PopStyleColor();
            };
            planetBtn("地球 Earth", 0, pBtnW); ImGui::SameLine();
            planetBtn("火星 Mars", 1, pBtnW); ImGui::SameLine();
            planetBtn("土卫六 Titan", 2, pBtnW);
            planetBtn("金星 Venus", 3, pBtnW); ImGui::SameLine();
            planetBtn("自定义 Lab", 4, pBtnW * 2.0f + 8.0f);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                uiTooltip("可编程星球实验室：自由编辑大气散射/霾/吸收气体/云形态/云色/地表，并可存成 JSON 预设");
        }
        if (ImGui::CollapsingHeader(U8("星球实验室 · 可编程大气与云").c_str())) {
            static char labFileName[48] = "my_planet";
            static std::string labStatus;
            auto labTouched = [&]() { profileVersion++; resetHistory(); anyEdited = true; };
            auto useRecipe = [&](int r) {
                if (r == 0) {
                    customProfile = gProfiles[2]; customProfile.cloudStyle = 4;
                    customProfile.cloudTint = { 1.0f, 0.92f, 0.78f };
                } else if (r == 1) {
                    customProfile = gProfiles[2];
                    customProfile.betaR = { 120.0f, 40.0f, 190.0f }; customProfile.mieExt = { 36.0f, 30.0f, 60.0f };
                    customProfile.mieSca = { 60.0f, 25.0f, 110.0f }; customProfile.mieG = 0.84f;
                    customProfile.hRayleigh = 0.008f; customProfile.hMie = 0.007f; customProfile.ozoneScale = 0.0f; customProfile.aeroBL = 0.0f;
                    customProfile.absorb = { 20.0f, 150.0f, 50.0f }; customProfile.absorbH = 0.010f;
                    customProfile.hazeTau = 35.0f; customProfile.hazeColor = { 1.0f, 0.45f, 0.85f }; customProfile.hazeH = 0.018f; customProfile.hazeG = 0.78f;
                    customProfile.cloudStyle = 4; customProfile.cloudBottom = 1.0f + 12.0f / 4200.0f; customProfile.cloudTop = 1.0f + 32.0f / 4200.0f;
                    customProfile.cloudSigma = { 560.0f, 520.0f, 480.0f }; customProfile.cloudG = 0.86f; customProfile.cloudTint = { 1.0f, 0.74f, 0.28f };
                    customProfile.texPreset = 2; customProfile.groundAlbedo = { 0.07f, 0.045f, 0.08f };
                    customProfile.skyZen = { 0.22f, 0.08f, 0.34f }; customProfile.skyHor = { 0.95f, 0.45f, 0.85f }; customProfile.liquidType = 0;
                } else if (r == 2) {
                    customProfile = gProfiles[2];
                    customProfile.betaR = { 60.0f, 220.0f, 80.0f }; customProfile.mieExt = { 30.0f, 70.0f, 35.0f }; customProfile.mieSca = { 50.0f, 180.0f, 60.0f };
                    customProfile.mieG = 0.76f; customProfile.hRayleigh = 0.006f; customProfile.hMie = 0.006f; customProfile.ozoneScale = 0.0f; customProfile.aeroBL = 0.0f;
                    customProfile.absorb = { 0.0f, 0.0f, 0.0f }; customProfile.hazeTau = 45.0f; customProfile.hazeColor = { 0.65f, 1.0f, 0.45f };
                    customProfile.hazeH = 0.020f; customProfile.hazeG = 0.74f;
                    customProfile.cloudStyle = 4; customProfile.cloudBottom = 1.0f + 10.0f / 4200.0f; customProfile.cloudTop = 1.0f + 28.0f / 4200.0f;
                    customProfile.cloudSigma = { 480.0f, 520.0f, 460.0f }; customProfile.cloudG = 0.78f; customProfile.cloudTint = { 0.85f, 1.0f, 0.70f };
                    customProfile.texPreset = 2; customProfile.groundAlbedo = { 0.10f, 0.16f, 0.06f };
                    customProfile.skyZen = { 0.12f, 0.36f, 0.14f }; customProfile.skyHor = { 0.55f, 0.95f, 0.50f }; customProfile.liquidType = 0;
                } else {
                    customProfile = gProfiles[3]; customProfile.cloudStyle = 4;
                    customProfile.betaR = { 45.0f, 120.0f, 230.0f }; customProfile.mieExt = { 20.0f, 25.0f, 30.0f }; customProfile.mieSca = { 90.0f, 120.0f, 150.0f };
                    customProfile.hazeColor = { 0.45f, 0.72f, 1.0f }; customProfile.hazeTau = 22.0f; customProfile.hazeH = 0.020f;
                    customProfile.cloudStyle = 2; customProfile.cloudBottom = 1.0f + 14.0f / 4200.0f; customProfile.cloudTop = 1.0f + 34.0f / 4200.0f;
                    customProfile.cloudSigma = { 420.0f, 440.0f, 480.0f }; customProfile.cloudTint = { 0.82f, 0.94f, 1.0f };
                    customProfile.texPreset = 0; customProfile.groundAlbedo = { 0.05f, 0.075f, 0.13f };
                    customProfile.skyZen = { 0.08f, 0.25f, 0.55f }; customProfile.skyHor = { 0.45f, 0.75f, 1.0f }; customProfile.liquidType = 0;
                }
                customProfile.weatherSeed = (int)(CUSTOM_DEFAULT_WEATHER_SEED + 101u * (uint32_t)r);
                applyPlanet(4);
                cloudCover = (r == 1) ? 0.55f : ((r == 3) ? 0.5f : 0.48f);
                anyEdited = true;
            };
            ImGui::TextDisabled("%s", U8("精选扩展材质配方（一键体验，再继续自由调）").c_str());
            ImGui::Button(U8("钠金属蒸气云").c_str(), ImVec2(104, 28)); if (ImGui::IsItemClicked()) useRecipe(1); ImGui::SameLine();
            ImGui::Button(U8("氯气翠绿大气").c_str(), ImVec2(104, 28)); if (ImGui::IsItemClicked()) useRecipe(2); ImGui::SameLine();
            ImGui::Button(U8("纯甲烷冰巨星").c_str(), ImVec2(104, 28)); if (ImGui::IsItemClicked()) useRecipe(3);
            // 第 9 轮 D1：随机星球骰子 —— 合法区间随机一颗异星 + 联动随机云层纹理种子 + 显示种子
            ImGui::Separator();
            if (ImGui::Button(U8("随机星球（骰子）").c_str(), ImVec2(-1, 30))) {
                pushUndo(beforeThisFrame);
                if (labDiceSeed == 0 || !ImGui::GetIO().KeyCtrl)
                    labDiceSeed = (uint32_t)std::time(nullptr) ^ (uint32_t)GetTickCount();
                float dCover = 0.5f;
                makeDiceProfile(labDiceSeed, customProfile, dCover);   // 含随机云层纹理种子 weatherSeed
                gProfiles[4] = customProfile;
                applyPlanet(4);                                        // 会重置云量为 0.50，所以云量要在之后再覆盖
                cloudCover = clampf(dCover, 0.0f, 1.0f);
                anyEdited = true;
                printf("[dice] rolled seed=%u style=%d cover=%.2f weatherSeed=%d\n",
                       labDiceSeed, customProfile.cloudStyle, cloudCover, customProfile.weatherSeed);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                uiTooltip("掷出一颗随机异星：散射/霾/吸收/云形态/云色/地表与云层纹理全部在合法区间内随机；按住 Ctrl 再点用同一个种子重掷");
            if (labDiceSeed != 0)
                ImGui::TextDisabled("%s: %u %s", U8("随机种子").c_str(), labDiceSeed, U8("（云层纹理种子同步随机，记下种子可复现同一颗星球）").c_str());
            if (planetPreset != 4) {
                if (ImGui::Button(U8("进入自定义星球实验室").c_str(), ImVec2(-1, 30))) { pushUndo(beforeThisFrame); applyPlanet(4); anyEdited = true; }
                ImGui::TextWrapped("%s", U8("地球/火星/土卫六/金星是精调预设；进入实验室后，下面的大气、霾、吸收气体、云层形态与颜色全部可以实时修改并保存分享。").c_str());
            } else {
                PlanetProfile& P = customProfile;
                float Rkm = planetRadiusKm();
                auto profEdit = [&](bool ch) { if (ch) labTouched(); };
                bool ch;
                float atmKm = (P.atmTop - 1.0f) * Rkm;
                if (ImGui::SliderFloat(U8("大气顶高 (km)##atm").c_str(), &atmKm, 20.0f, 600.0f, "%.0f km")) { P.atmTop = 1.0f + atmKm / Rkm; profEdit(true); }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) uiTooltip("大气层延伸到地表以上多高；越高天空辉光越厚、越吃性能");
                ch = ImGui::ColorEdit3(U8("瑞利散射色##betaR").c_str(), &P.betaR.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float); profEdit(ch);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) uiTooltip("空气分子散射的颜色与强度：决定白天天空主色（地球蓝、火星赭、氯星绿）");
                ch = ImGui::ColorEdit3(U8("雾霾消光色##mieExt").c_str(), &P.mieExt.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float); profEdit(ch);
                ch = ImGui::ColorEdit3(U8("雾霾散射色##mieSca").c_str(), &P.mieSca.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float); profEdit(ch);
                if (ImGui::SliderFloat(U8("雾霾前向 g##mieG").c_str(), &P.mieG, 0.30f, 0.94f, "%.2f")) { profEdit(true); }
                ch = ImGui::ColorEdit3(U8("额外霾层颜色##hazeC").c_str(), &P.hazeColor.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float); profEdit(ch);
                if (ImGui::SliderFloat(U8("霾光学强度##hazeTau").c_str(), &P.hazeTau, 0.0f, 160.0f, "%.0f")) { profEdit(true); }
                float hazeKm = P.hazeH * Rkm;
                if (ImGui::SliderFloat(U8("霾标高 (km)##hazeH").c_str(), &hazeKm, 1.0f, 160.0f, "%.1f km")) { P.hazeH = fmaxf(1e-4f, hazeKm / Rkm); profEdit(true); }
                ImGui::ColorEdit3(U8("吸收气体颜色##absorb").c_str(), &P.absorb.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float);
                if (ImGui::IsItemDeactivatedAfterEdit()) { profEdit(true); }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) uiTooltip("会吸收特定颜色的气体（土卫六甲烷、钠/氯金属蒸气等）；吸收什么颜色，透过的互补色就更突出");
                float absKm = P.absorbH * Rkm;
                uiSliderFitWidth("吸收气体标高 (km)");
                if (ImGui::SliderFloat(U8("吸收气体标高 (km)##absH").c_str(), &absKm, 1.0f, 160.0f, "%.1f km")) { P.absorbH = fmaxf(1e-4f, absKm / Rkm); profEdit(true); }
                ImGui::Separator();
                static std::string styleLabels[4] = {
                    U8("卷云 / 沙尘条带 (Mars)"), U8("甲烷 / 对流积云 (Titan)"), U8("连续硫酸云盖 (Venus)"), U8("金属 / 自定义积云")
                };
                int cs = P.cloudStyle - 1; if (cs < 0) cs = 0; if (cs > 3) cs = 3;
                if (ImGui::Combo(U8("云层形态##style").c_str(), &cs, [](void* d, int i) { return ((std::string*)d)[i].c_str(); }, styleLabels, 4)) { P.cloudStyle = cs + 1; profEdit(true); }
                // 第 9 轮：每颗星球专属程序化云层纹理；自定义星球的纹理由种子随机生成
                ImGui::TextDisabled("%s: %d", U8("云层纹理种子").c_str(), P.weatherSeed);
                if (ImGui::Button(U8("换一张随机云层纹理").c_str(), ImVec2(-1, 26))) {
                    P.weatherSeed = (int)((uint32_t)std::time(nullptr) ^ (uint32_t)GetTickCount() ^ ((uint32_t)P.weatherSeed * 2654435761u));
                    if (P.weatherSeed == 0) P.weatherSeed = 1;
                    profEdit(true);
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                    uiTooltip("按当前种子重新生成这张星球的云层分布图（云斑位置/形态会变）；种子随预设存进 JSON，可复现");
                float cbKm = (P.cloudBottom - 1.0f) * Rkm, ctKm = (P.cloudTop - 1.0f) * Rkm;
                if (ImGui::SliderFloat(U8("云底高度 (km)##cb").c_str(), &cbKm, 1.0f, 300.0f, "%.1f km")) {
                    cbKm = clampf(cbKm, 1.0f, ctKm - 0.5f); P.cloudBottom = 1.0f + cbKm / Rkm;
                    if (P.atmTop <= P.cloudTop + 0.002f) P.atmTop = P.cloudTop + 0.01f;
                    profEdit(true);
                }
                if (ImGui::SliderFloat(U8("云顶高度 (km)##ct").c_str(), &ctKm, 2.0f, 400.0f, "%.1f km")) {
                    ctKm = fmaxf(ctKm, cbKm + 0.5f); P.cloudTop = 1.0f + ctKm / Rkm;
                    if (P.atmTop <= P.cloudTop + 0.002f) P.atmTop = P.cloudTop + 0.01f;
                    profEdit(true);
                }
                float sigAvg = (P.cloudSigma.x + P.cloudSigma.y + P.cloudSigma.z) / 3.0f;
                if (ImGui::SliderFloat(U8("云层消光系数##sigma").c_str(), &sigAvg, 40.0f, 1500.0f, "%.0f")) {
                    float k = sigAvg / fmaxf(1.0f, (P.cloudSigma.x + P.cloudSigma.y + P.cloudSigma.z) / 3.0f);
                    P.cloudSigma.x *= k; P.cloudSigma.y *= k; P.cloudSigma.z *= k; profEdit(true);
                }
                ch = ImGui::ColorEdit3(U8("云层消光色##sigC").c_str(), &P.cloudSigma.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float); profEdit(ch);
                if (ImGui::SliderFloat(U8("云前向散射 g##cloudG").c_str(), &P.cloudG, 0.30f, 0.94f, "%.2f")) { profEdit(true); }
                ch = ImGui::ColorEdit3(U8("云层染色##cloudTint").c_str(), &P.cloudTint.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float); profEdit(ch);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) uiTooltip("给云染上任意颜色：硫酸云淡黄、甲烷云奶白、金属蒸气云可调成金色/紫铜/银蓝");
                ImGui::Separator();
                ch = ImGui::ColorEdit3(U8("地表反照率##groundAlb").c_str(), &P.groundAlbedo.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float); profEdit(ch);
                ch = ImGui::ColorEdit3(U8("天顶天空色##skyZen").c_str(), &P.skyZen.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float); profEdit(ch);
                ch = ImGui::ColorEdit3(U8("地平线天空色##skyHor").c_str(), &P.skyHor.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float); profEdit(ch);
                static std::string texLabels[3] = { U8("地球贴图基底"), U8("火星贴图基底"), U8("土卫六贴图基底") };
                if (ImGui::Combo(U8("地表贴图基底##tex").c_str(), &P.texPreset, [](void* d, int i) { return ((std::string*)d)[i].c_str(); }, texLabels, 3)) { profEdit(true); }
                bool liq = P.liquidType > 0;
                if (ImGui::Checkbox(U8("液态烃海镜面（甲烷/乙烷湖）").c_str(), &liq)) { P.liquidType = liq ? 1 : 0; profEdit(true); }
                ImGui::Separator();
                ImGui::SetNextItemWidth(150);
                ImGui::InputText(U8("预设文件名##file").c_str(), labFileName, sizeof(labFileName));
                ImGui::SameLine();
                if (ImGui::Button(U8("保存 JSON").c_str(), ImVec2(88, 0))) {
                    std::string fn = safePresetFileName(labFileName);
                    std::string path = "presets/" + fn + ".json";
                    bool okSave = writeProfileJson(path, fn, P);
                    labStatus = std::string(okSave ? U8("已保存: ") : U8("保存失败: ")) + path;
                }
                ImGui::SameLine();
                if (ImGui::Button(U8("读取 JSON").c_str(), ImVec2(88, 0))) {
                    std::string fn = safePresetFileName(labFileName);
                    std::string path = "presets/" + fn + ".json";
                    std::string nm;
                    if (readProfileJson(path, customProfile, nm)) { applyPlanet(4); labStatus = std::string(U8("已读取: ")) + path; anyEdited = true; }
                    else labStatus = std::string(U8("读取失败: ")) + path;
                }
                if (!labStatus.empty()) ImGui::TextColored(ImVec4(0.55f, 0.90f, 0.70f, 1.0f), "%s", labStatus.c_str());
                ImGui::TextWrapped("%s", U8("提示：云量/主步进/曝光等公共滑条在下方分组里；任意参数改动都会即时重烘 LUT 并生效。高霾+厚云组合较吃性能，可降低“内部渲染比例”。").c_str());
            }
        }
    }

    // 参数分组
    auto slider = [&](const char* label, const char* desc, float* v, float mn, float mx, const char* fmt, float def) {
        if (!match(label, desc)) return;
        bool ch = uiSliderFloat(label, desc, v, mn, mx, fmt, def);
        markEdited(ch);
    };
    bool openLight = flatSearch || ImGui::CollapsingHeader(U8("光照与大气").c_str(), ImGuiTreeNodeFlags_DefaultOpen);
    if (openLight) {
        if (match(U8("太阳仰角").c_str(), U8("太阳高度角：-10 以下进入暮光/夜晚，0 附近是日出日落，越高越接近正午").c_str())) {
            bool ch = uiSliderFloat("太阳仰角 (deg)", "太阳高度角：-10 以下进入暮光/夜晚，0 附近是日出日落，越高越接近正午",
                                    &sunElDeg, -30.0f, 80.0f, "%.0f", 21.0f);
            if (ch) { sunDir = sunDirFromElevation(sunElDeg); resetHistory(); }
            markEdited(ch);
        }
        if (match(U8("曝光").c_str(), U8("画面整体亮度，等效相机曝光补偿；手动改动后近地自动曝光关闭").c_str())) {
            float ev = logf(exposure / 0.5f) / logf(2.0f);
            bool ch = uiSliderFloat("曝光 (EV)", "画面整体亮度，等效相机曝光补偿；手动改动后近地自动曝光关闭",
                                    &ev, -4.0f, 4.0f, "%+.2f EV", 1.0f);
            if (ch) { exposure = clampf(0.5f * powf(2.0f, ev), 0.02f, 12.0f); autoExposureNear = false; }
            markEdited(ch);
        }
        slider("雾霾强度", "大气气溶胶/雾霾浓度倍率：越大天空越浑浊、地平线越亮、夕阳越红",
               &atmoMieScale, 0.1f, 4.0f, "%.2f x", 1.0f);
        slider("大气标高", "大气密度随高度衰减的尺度：越大高层大气越厚，天空辉光延伸更高",
               &atmoHScale, 0.3f, 2.5f, "%.2f x", 1.0f);
    }

    bool openCloud = flatSearch || ImGui::CollapsingHeader(U8("云层").c_str(), ImGuiTreeNodeFlags_DefaultOpen);
    if (openCloud) {
        slider("云量", "全球云层覆盖率：0 是晴空无云，1 是接近全覆盖的厚云",
               &cloudCover, 0.0f, 1.0f, "%.2f", 0.5f);
        slider("云层消光", "云的厚度/不透明度：越大云越厚实、透光越少、阴影越重",
               &cloudSigmaScale, 0.2f, 3.0f, "%.2f x", 1.0f);
        slider("前向散射 g", "云粒子的前向散射强度：越大逆光看云时越亮、银边越明显",
               &cloudPhaseG, 0.2f, 2.0f, "%.2f x", 1.0f);
        slider("粉末效应", "云内部多次散射造成的暗部压暗程度：越大厚云背光面越有体积感",
               &powderK, 0.0f, 2.0f, "%.2f x", 1.0f);
        slider("银边高光", "云层边缘在逆光时的明亮轮廓增益",
               &silverGain, 0.0f, 2.5f, "%.2f x", 1.0f);
        int stepsTemp = stepsView;
        bool chSteps = false;
        if (match("主步进", "体积云光线步进数：越高细节/锯齿越好但越吃性能，建议 64~128")) {
            chSteps = uiSliderInt("主步进 (采样数)", "体积云光线步进数：越高细节/锯齿越好但越吃性能，建议 64~128",
                                  &stepsView, 32, 160, 96);
            if (chSteps) resetHistory();
            markEdited(chSteps);
        }
    }

    bool openSurf = flatSearch || ImGui::CollapsingHeader(U8("地表与外观").c_str());
    if (openSurf) {
        slider("地表反照率", "地表贴图亮度倍率：越大地面越白亮，越小越暗",
               &groundAlbedoScale, 0.2f, 3.0f, "%.2f x", 1.0f);
        slider("Bloom 强度", "高亮区域泛光强度：过大画面会过曝发糊",
               &bloomGain, 0.0f, 3.0f, "%.2f x", 1.0f);
        slider("暗角", "画面四周压暗程度，模拟镜头暗角",
               &vignetteGain, 0.0f, 2.0f, "%.2f x", 1.0f);
        slider("胶片颗粒", "叠加的细微噪点强度",
               &grainGain, 0.0f, 2.0f, "%.2f x", 1.0f);
        slider("色调分级", "ACES 后的 3D LUT 调色强度：0 关闭，1 默认电影感",
               &gradeStrength, 0.0f, 1.0f, "%.2f", 1.0f);
        // 自转速度滑块已移到「视角与时间」与时间流速预设并排（第 6 轮）
    }

    if (!flatSearch) {
        if (ImGui::CollapsingHeader(U8("画质与分辨率").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::TextDisabled("%s", U8("输出分辨率").c_str());
            float resHalfW = (ImGui::GetContentRegionAvail().x - 8.0f) * 0.5f;
            if (ImGui::Button("1280 x 720", ImVec2(resHalfW, 28))) setOutputResolution(1280, 720);
            ImGui::SameLine();
            if (ImGui::Button("1920 x 1080", ImVec2(resHalfW, 28))) setOutputResolution(1920, 1080);
            if (ImGui::Button("2560 x 1440 (2K)", ImVec2(-1, 28))) setOutputResolution(2560, 1440);
            bool lock = scaleLocked;
            if (ImGui::Checkbox(U8("锁定内部渲染比例（质量档）").c_str(), &lock)) {
                scaleLocked = lock;
                if (lock) { lockedScale = renderScale; }
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                uiTooltip("勾选后关闭动态分辨率自动降档；手动拖比例滑块固定内部渲染分辨率，再由双三次锐化上采样到窗口");
            float sc = scaleLocked ? lockedScale : renderScale;
            ImGui::TextDisabled("%s", U8("内部渲染比例").c_str());
            ImGui::SetNextItemWidth(-1);
            if (ImGui::SliderFloat("##scale", &sc, 0.50f, 1.00f, "%.2f x")) {
                scaleLocked = true; lockedScale = sc; renderScale = scaleTarget = sc;
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                uiTooltip("1.00 = 原生分辨率最清晰；0.50 = 半分辨率性能档，由 Catmull-Rom 上采样 + 轻锐化补回清晰度");
            ImGui::TextDisabled("%s: %dx%d  (%s)", U8("内部渲染").c_str(), renderW, renderH, g_useUpscaleShader ? "bicubic+sharpen" : "bilinear");
        }
        if (ImGui::CollapsingHeader(U8("快捷操作与调试").c_str())) {
            if (ImGui::Button(U8("截图 (P)").c_str(), ImVec2(112, 28))) requestShot();
            ImGui::SameLine();
            if (ImGui::Button(U8("录屏 (R)").c_str(), ImVec2(112, 28))) toggleRec();
            ImGui::SameLine();
            if (ImGui::Button(U8("自动运镜").c_str(), ImVec2(100, 28))) { autoMode = (autoMode + 1) % 4; autoPhase = 0; autoHold = 0; }
            if (match("调试通道", "调试可视化通道：0 正常成片，1-6 查看法线/步进/相位/透射等内部量")) {
                bool ch = uiSliderInt("调试通道 (0 正常)", "调试可视化通道：0 正常成片，1-6 查看法线/步进/相位/透射等内部量",
                                      &debugView, 0, 6, 0);
                if (ch) resetHistory();
                markEdited(ch);
            }
        }
    }

    // 搜索模式提示
    if (flatSearch) {
        ImGui::Separator();
        ImGui::TextDisabled("%s", U8("清空搜索框返回完整控制台").c_str());
    }

    // 时间流速/自转联动 + 撤销栈记录
    if (anyEdited && !ImGui::IsAnyItemActive()) {
        if (fabsf(beforeThisFrame.sunElDeg - sunElDeg) > 1e-4f) sunDir = sunDirFromElevation(sunElDeg);
    }
    // 底部留白补偿：ImGui 1.91.5 标题栏计入窗口内，ContentSize/ScrollMax 少算一个标题栏高度，
    // 滚动到底时最后一项会被窗口底边裁掉；这里补回标题栏高度 + 余量，保证底部有 ≥12px 呼吸空间。
    ImGui::Dummy(ImVec2(0.0f, 36.0f));
    ImGui::End();
}

static void beginImGuiFrame() {
    if (!g_imguiReady) return;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    g_uiFrameBegun = true;
}

static void drawImGuiFrame() {
    if (!g_imguiReady || !g_uiFrameBegun) return;
    drawImGuiUI();
    ImGui::Render();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, winW, winH);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    g_uiFrameBegun = false;
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_imguiReady) {
        if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 0;
    }
    switch (msg) {
    case WM_GETMINMAXINFO: {
        // 允许窗口大于当前桌面（2K/离屏截图与录屏用）
        MINMAXINFO* mmi = (MINMAXINFO*)lp;
        if (mmi) { mmi->ptMaxTrackSize.x = 8192; mmi->ptMaxTrackSize.y = 4320; }
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (g_imguiReady && ImGui::GetIO().WantCaptureMouse) break;   // 点击 UI 不触发相机拖拽
        dragging = true;
        lastX = (int)(short)LOWORD(lp);
        lastY = (int)(short)HIWORD(lp);
        SetCapture(hwnd);
        break;
    case WM_LBUTTONUP:
        dragging = false;
        ReleaseCapture();
        break;
    case WM_MOUSEMOVE:
        if (dragging) {
            int x = (int)(short)LOWORD(lp);
            int y = (int)(short)HIWORD(lp);
            int dx = x - lastX, dy = y - lastY;
            lastX = x; lastY = y;
            autoMode = 0; autoPhase = 0; autoHold = 0;
            bool altDown = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
            if (camMode == CamMode::Orbit) {
                lookTilt = 0;
                yaw += dx * 0.005f;
                pitch += dy * 0.005f;
                if (pitch > 1.48f) pitch = 1.48f;
                if (pitch < -1.48f) pitch = -1.48f;
            } else if (camMode == CamMode::FreeFly) {
                if (altDown) {
                    // Alt + 拖拽：绕本地视线滚转（up 方向可控）
                    freeQ = qMul(freeQ, qAxisAngle(v3{0, 0, -1}, -dx * 0.004f));
                } else {
                    // 鼠标转头：位置不变；右拖看右、下拖看下（绕相机本地轴）
                    freeQ = qMul(freeQ, qAxisAngle(v3{0, 1, 0}, -dx * 0.004f));
                    freeQ = qMul(freeQ, qAxisAngle(v3{1, 0, 0}, -dy * 0.004f));
                    freeQ = qNorm(freeQ);
                }
            } else { // Surface：本地 heading / pitch / roll
                if (altDown) {
                    surfRollDeg += dx * 0.20f;
                } else {
                    surfHeadingDeg += dx * 0.25f;
                    surfPitchDeg -= dy * 0.25f;
                    surfPitchDeg = clampf(surfPitchDeg, -90.0f, 90.0f);
                }
            }
            // 相机在动：不清历史，交给 C2 重投影跟着走
        }
        break;
    case WM_LBUTTONDBLCLK:
        if (g_imguiReady && ImGui::GetIO().WantCaptureMouse) break;
        if (camMode == CamMode::Orbit) lookTilt = lookTilt > 0.5f ? 0.0f : 1.0f;
        else if (camMode == CamMode::Surface) surfRollDeg = 0.0f;
        break;
    case WM_MOUSEWHEEL: {
        if (g_imguiReady && ImGui::GetIO().WantCaptureMouse) break;
        float d = (float)(short)HIWORD(wp) / 120.0f;
        if (camMode == CamMode::Orbit) {
            dist *= (1.0f - d * 0.10f);
            if (dist < 1.0003f) dist = 1.0003f;
            if (dist > 8.0f) dist = 8.0f;
        } else {
            // FreeFly / Surface：滚轮调 FOV（向上滚=拉近变窄）
            camFovDeg = clampf(camFovDeg * (1.0f - d * 0.06f), 15.0f, 90.0f);
        }
        autoMode = 0; autoPhase = 0; autoHold = 0;
        break;
    }
    case WM_KEYDOWN:
        if (g_imguiReady && ImGui::GetIO().WantTextInput) break;   // 正在输入搜索框时不触发相机快捷键
        switch (wp) {
        case '0': case '1': case '2': case '3':
        case '4': case '5': case '6':
            debugView = (int)wp - '0';
            resetHistory();
            break;
        case VK_F1: applyPlanet(0); break;
        case VK_F2: applyPlanet(1); break;
        case VK_F3: applyPlanet(2); break;
        case VK_F4:
            uiVisible = !uiVisible;
            panelVisible = uiVisible;
            break;
        case VK_UP:
            sunElDeg += 2.0f; if (sunElDeg > 80.0f) sunElDeg = 80.0f;
            sunDir = sunDirFromElevation(sunElDeg); resetHistory(); break;
        case VK_DOWN:
            sunElDeg -= 2.0f; if (sunElDeg < -80.0f) sunElDeg = -80.0f;
            sunDir = sunDirFromElevation(sunElDeg); resetHistory(); break;
        case VK_LEFT:
            cloudCover -= 0.05f; if (cloudCover < 0.0f) cloudCover = 0.0f; resetHistory(); break;
        case VK_RIGHT:
            cloudCover += 0.05f; if (cloudCover > 1.0f) cloudCover = 1.0f; resetHistory(); break;
        case VK_PRIOR:   // PageUp 提曝光
            exposure *= 1.15f; if (exposure > 12.0f) exposure = 12.0f; autoExposureNear = false; break;
        case VK_NEXT:    // PageDown 降曝光
            exposure /= 1.15f; if (exposure < 0.02f) exposure = 0.02f; autoExposureNear = false; break;
        case VK_SPACE:
            if (camMode != CamMode::Orbit) switchCameraMode(CamMode::Orbit);
            autoMode = (autoMode + 1) % 4;
            autoPhase = 0; autoHold = 0;
            break;
        case 'M': {     // 相机模式循环：Orbit -> FreeFly -> Surface -> Orbit
            CamMode next = CamMode::Orbit;
            if (camMode == CamMode::Orbit) next = CamMode::FreeFly;
            else if (camMode == CamMode::FreeFly) next = CamMode::Surface;
            else if (camMode == CamMode::Surface) next = CamMode::Orbit;
            switchCameraMode(next);
            break;
        }
        case VK_OEM_4: // [
            if (camMode != CamMode::Orbit) camFovDeg = clampf(camFovDeg - 2.0f, 15.0f, 90.0f);
            break;
        case VK_OEM_6: // ]
            if (camMode != CamMode::Orbit) camFovDeg = clampf(camFovDeg + 2.0f, 15.0f, 90.0f);
            break;
        case 'P': requestShot(); break;
        case 'R': toggleRec(); break;
        case 'T':   // 暂停 / 恢复自转
            planetRotSpeed = (planetRotSpeed > 0.001f) ? 0.0f : 3.0f;
            break;
        case VK_ESCAPE: PostQuitMessage(0); break;
        }
        syncSliders();
        refreshValLabels();
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
    return 0;
}

// WASD 自由飞行 / 地表移动（每帧轮询）
static void flyMove(float dt) {
    bool w = (GetAsyncKeyState('W') & 0x8000) != 0;
    bool a = (GetAsyncKeyState('A') & 0x8000) != 0;
    bool s = (GetAsyncKeyState('S') & 0x8000) != 0;
    bool d = (GetAsyncKeyState('D') & 0x8000) != 0;
    bool q = (GetAsyncKeyState('Q') & 0x8000) != 0;
    bool e = (GetAsyncKeyState('E') & 0x8000) != 0;
    bool z = (GetAsyncKeyState('Z') & 0x8000) != 0;
    bool c = (GetAsyncKeyState('C') & 0x8000) != 0;
    bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    if (!(w || a || s || d || q || e || z || c)) return;

    autoMode = 0; autoPhase = 0; autoHold = 0;

    if (camMode == CamMode::Orbit) {
        Basis b = cameraBasis();
        float boost = shift ? 5.0f : 1.0f;
        float sp = FLY_SPEED * boost * dt;
        if (w) pan = pan + b.fwd * sp;
        if (s) pan = pan - b.fwd * sp;
        if (a) pan = pan - b.right * sp;
        if (d) pan = pan + b.right * sp;
        if (q) pan = pan + b.up * sp;
        if (e) pan = pan - b.up * sp;
        return;
    }

    if (camMode == CamMode::FreeFly) {
        Basis b = cameraBasis();
        float boost = shift ? 5.0f : 1.0f;
        // 速度随离地高度缩放：贴地约 1.3 m/s 起，高空保持原 FLY_SPEED，避免在 2 m 处一按就跨星球
        float alt = fmaxf(len3(freePos) - 1.0f, 0.0f);
        float speedRps = clampf(alt * 0.03f * boost, 2.0e-7f, FLY_SPEED * boost);
        float sp = speedRps * dt;
        if (w) freePos = freePos + b.fwd * sp;
        if (s) freePos = freePos - b.fwd * sp;
        if (a) freePos = freePos - b.right * sp;
        if (d) freePos = freePos + b.right * sp;
        if (q) freePos = freePos + b.up * sp;
        if (e) freePos = freePos - b.up * sp;
        freePos = freeClampPos(freePos);
        float rollDir = (c ? 1.0f : 0.0f) - (z ? 1.0f : 0.0f);
        if (rollDir != 0.0f) freeQ = qMul(freeQ, qAxisAngle(v3{0, 0, -1}, rollDir * 1.5f * dt));
        return;
    }

    if (camMode == CamMode::CloudSkim) {
        // 掠云：Q/E 调高度（归一化），W/S 按比例调掠飞速度（Shift 加倍）；转向/俯仰用鼠标拖拽
        float boost = shift ? 4.0f : 1.0f;
        if (q) skimHeightNorm = clampf(skimHeightNorm + 0.15f * boost * dt, 0.0f, 1.0f);
        if (e) skimHeightNorm = clampf(skimHeightNorm - 0.15f * boost * dt, 0.0f, 1.0f);
        if (w) skimSpeedKmh = clampf(skimSpeedKmh * (1.0f + 1.6f * boost * dt) + 15.0f * boost * dt, 0.0f, SKIM_SPEED_MAX);
        if (s) skimSpeedKmh = clampf(skimSpeedKmh * (1.0f - 1.6f * boost * dt) - 15.0f * boost * dt, 0.0f, SKIM_SPEED_MAX);
        return;
    }

    // Surface：WASD 沿地面/切平面移动锚点，Q/E 升降，Z/C 滚转（不影响朝向的 heading/pitch）
    float boost = shift ? 5.0f : 1.0f;
    float moveM = 5.0f * boost * dt;           // 默认 5 m/s，Shift 25 m/s
    float vertM = 5.0f * boost * dt;
    float mF = ((w ? 1.0f : 0.0f) - (s ? 1.0f : 0.0f)) * moveM;
    float mR = ((d ? 1.0f : 0.0f) - (a ? 1.0f : 0.0f)) * moveM;
    float h = surfHeadingDeg * PI / 180.0f;
    // 屏幕右向 right = cos(h)*rightDir - sin(h)*north，所以切平面北/右分量：
    float northM = mF * cosf(h) - mR * sinf(h);
    float rightM = mF * sinf(h) + mR * cosf(h);
    double radiusM = (double)planetRadiusKm() * 1000.0;
    // 标准东经约定：本地右向指向东，右移对应经度增大
    surfLatDeg += (double)northM / radiusM * 180.0 / (double)PI;
    surfLatDeg = surfLatDeg < -89.5 ? -89.5 : (surfLatDeg > 89.5 ? 89.5 : surfLatDeg);
    double cosLat = cos(surfLatDeg * (double)PI / 180.0);
    if (cosLat > 0.05) surfLonDeg += (double)rightM / (radiusM * cosLat) * 180.0 / (double)PI;
    if (q) surfAltM += (double)vertM;
    if (e) surfAltM -= (double)vertM;
    if (surfAltM < SURF_MIN_ALT_M) surfAltM = SURF_MIN_ALT_M;
    float rollDir = (c ? 1.0f : 0.0f) - (z ? 1.0f : 0.0f);
    if (rollDir != 0.0f) surfRollDeg += rollDir * 60.0f * dt;
}

// ---- 主程序 ----
// 第 9 轮：--dice <seed> 用指定种子掷一次自定义星球（给验收出图/复现用）
static bool cliHasDice = false;
static uint32_t cliDiceSeed = 0;
int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);   // stdout 实时刷新，方便后台读日志
    {
        typedef BOOL(WINAPI* PFNSetProcessDPIAware)(void);
        PFNSetProcessDPIAware fn = (PFNSetProcessDPIAware)GetProcAddress(GetModuleHandleA("user32.dll"), "SetProcessDPIAware");
        if (fn) fn();
    }                                      // 物理像素窗口，2560x1440 输出不被 DPI 虚拟化缩小
    // H0/H1：全局选项 --res WxH / --scale S（固定内部渲染比例，例如 2K 性能档 --res 2560x1440 --scale 0.5）
    // 先摘掉这两个选项，后续原有 --shot/--cam/--cine 参数位保持不变。
    {
        static std::vector<char*> filt;
        filt.reserve((size_t)argc);
        for (int i = 0; i < argc; i++) {
            if (strcmp(argv[i], "--res") == 0 && i + 1 < argc) {
                int w = 0, h = 0;
                if (sscanf(argv[++i], "%dx%d", &w, &h) == 2 && w >= 320 && h >= 200 && w <= 7680 && h <= 4320) {
                    cliResW = w; cliResH = h;
                } else printf("[warn] bad --res (expect WxH), ignored\n");
            } else if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
                float s = (float)atof(argv[++i]);
                if (s >= 0.25f && s <= 1.0f) cliRenderScale = s;
                else printf("[warn] bad --scale (expect 0.25..1.0), ignored\n");
            } else if (strcmp(argv[i], "--steps") == 0 && i + 1 < argc) {
                int sv = atoi(argv[++i]);
                if (sv >= 32 && sv <= 96) stepsView = sv;
                else printf("[warn] bad --steps (expect 32..96), ignored\n");
            } else if (strcmp(argv[i], "--fps") == 0 && i + 1 < argc) {
                int fv = atoi(argv[++i]);
                if (fv >= 30 && fv <= 480) targetFps = fv;
                else printf("[warn] bad --fps (expect 30..480), ignored\n");
            } else if (strcmp(argv[i], "--dice") == 0 && i + 1 < argc) {
                cliDiceSeed = (uint32_t)strtoul(argv[++i], nullptr, 10);
                cliHasDice = true;
                printf("[dice] cli seed = %u\n", cliDiceSeed);
            } else {
                filt.push_back(argv[i]);
            }
        }
        argc = (int)filt.size();
        argv = filt.data();
    }
    if (cliRenderScale > 0.0f) {
        scaleLocked = true; lockedScale = cliRenderScale;
        renderScale = scaleTarget = cliRenderScale;
    }
    initProfiles();
    printf("[H0] output %dx%d, internal scale %s\n", cliResW, cliResH,
           scaleLocked ? "locked" : "auto");
    const bool legacyShot = (argc > 1 && strcmp(argv[1], "--shot") == 0);
    const bool autoCam = (argc > 1 && strcmp(argv[1], "--cam") == 0);
    // P3：--cine t <sec> [short] 单帧调试；--cine record <short|full> [fps] [outDir] 固定步长序列；--cine check 时间线统计
    bool cineSingle = false, cineCheck = false, cineRecord = false, cineShort = false, cineSurfSpin = false;
    double cineTArg = 0.0, cineFps = 30.0;
    std::string cineOutDir;
    double spinLat = 39.9, spinLon = 116.4, spinAltM = 2.0, spinSunEl = 10.0, spinRotDps = 0.25, spinHeadDps = 0.0, spinPitchDps = 0.0;
    float spinHeading = 300.0f, spinPitch = 5.0f, spinFov = 45.0f;
    bool spinEvening = false;
    if (argc > 1 && strcmp(argv[1], "--cine") == 0) {
        if (argc < 3) {
            printf("usage:\n  planet64 --cine t <sec> [short]\n  planet64 --cine check\n  planet64 --cine record <short|full> [fps] [outDir]\n"
                   "  planet64 --cine surfspin <seconds> <fps> <outDir> [lat lon altM heading pitch fov sunEl rotDps] [evening] [headDps]\n");
            return 1;
        }
        std::string sub = argv[2];
        if (sub == "t") {
            if (argc < 4) { printf("--cine t needs seconds\n"); return 1; }
            cineSingle = true;
            cineTArg = atof(argv[3]);
            if (argc > 4 && strcmp(argv[4], "short") == 0) cineShort = true;
        } else if (sub == "check") {
            cineCheck = true;
        } else if (sub == "record") {
            if (argc < 4) { printf("--cine record needs short|full\n"); return 1; }
            cineRecord = true;
            cineShort = (strcmp(argv[3], "short") == 0);
            if (argc > 4) cineFps = atof(argv[4]);
            if (cineFps < 1.0 || cineFps > 60.0) cineFps = 30.0;
            if (argc > 5) cineOutDir = argv[5];
        } else if (sub == "surfspin") {
            // 修复验证：固定地面机位 + 星球按 rotDps 自转，逐帧出图，专门复现/验收「太阳拖尾、分界线拖影」
            if (argc < 6) { printf("--cine surfspin needs seconds fps outDir\n"); return 1; }
            cineSurfSpin = true;
            double secs = atof(argv[3]); if (secs < 0.5) secs = 4.0; if (secs > 600.0) secs = 600.0;
            if (argc > 4) cineFps = atof(argv[4]);
            if (cineFps < 1.0 || cineFps > 60.0) cineFps = 30.0;
            if (argc > 5) cineOutDir = argv[5];
            if (argc > 6)  spinLat = atof(argv[6]);
            if (argc > 7)  spinLon = atof(argv[7]);
            if (argc > 8)  spinAltM = atof(argv[8]);
            if (argc > 9)  spinHeading = (float)atof(argv[9]);
            if (argc > 10) spinPitch = (float)atof(argv[10]);
            if (argc > 11) spinFov = (float)atof(argv[11]);
            if (argc > 12) spinSunEl = atof(argv[12]);
            if (argc > 13) spinEvening = atoi(argv[13]) != 0;
            if (argc > 14) spinRotDps = atof(argv[14]);
            if (spinRotDps <= 0.0 || spinRotDps > 720.0) spinRotDps = 0.25;
            if (argc > 15) spinHeadDps = atof(argv[15]);   // 转头速率（°/s），复现「转头时地面分界线拖影」
            if (spinHeadDps < 0.0 || spinHeadDps > 2000.0) spinHeadDps = 0.0;
            if (argc > 16) spinPitchDps = atof(argv[16]);  // 俯仰速率（°/s），复现「镜头竖直扫过太阳的光点拖尾」
            if (spinPitchDps < -720.0 || spinPitchDps > 720.0) spinPitchDps = 0.0;
            cineTArg = secs;   // 复用 dur
        } else {
            printf("[ERR] unknown --cine subcommand: %s\n", sub.c_str());
            return 1;
        }
    }
    if (cineCheck) { runCineCheck(); return 0; }
    const bool autoShot = legacyShot || autoCam || cineSingle || cineSurfSpin;
    g_autoShotActive = autoShot;
    if (!autoShot) {
        // 交互模式默认太阳高度角与原版一致（轨道 21°），地面默认时间尺度走沉浸档
        if (surfaceClockMode < 0 || surfaceClockMode > 2) surfaceClockMode = 1;
    }
    int shotPreset = (legacyShot && argc > 2) ? atoi(argv[2]) : 0;   // --shot [0地球|1火星|2土卫六]，不给默认地球

    // P0：--cam 调试机位（输出 shot_cam.bmp；末尾可追加 scene: planet cloudCover timeSec debugView rotDeg）
    //   --cam orbit   <dist> <yawDeg> <pitchDeg> <lookTilt> <fovDeg> [...]
    //   --cam free    <x> <y> <z> <fx> <fy> <fz> <ux> <uy> <uz> <fovDeg> [...]
    //   --cam surface <latDeg> <lonDeg> <altM> <headingDeg> <pitchDeg> <rollDeg> <fovDeg> [...]
    //   --cam cloudskim <latDeg> <lonDeg> <heightNorm> <speedKmh> <headingDeg> <pitchDeg> <fovDeg> [...]
    CamMode cliCamMode = CamMode::Orbit;
    float cliFov = 45.0f, cliDist = 2.6f, cliYawDeg = 0.0f, cliPitchDeg = 0.0f, cliLookTilt = 0.0f;
    v3 cliFreePos = {2.6f, 0, 0}, cliFreeFwd = {-1, 0, 0}, cliFreeUp = {0, 1, 0};
    double cliLat = 0.0, cliLon = 0.0, cliAltM = 1.7;
    float cliHeading = 0.0f, cliSurfPitch = 20.0f, cliRoll = 0.0f;
    float cliSkimHeight = SKIM_HEIGHT_DEFAULT, cliSkimSpeed = SKIM_SPEED_DEFAULT;
    int camExtra = 0, cliPlanet = 0;
    bool cliHasPlanet = false, cliHasCloud = false, cliHasTime = false, cliHasDebug = false, cliHasRot = false;
    bool cliHasLocalSun = false;
    float cliCloud = 0.5f, cliRotDeg = 0.0f;
    double cliLocalSunEl = 0.0;
    bool cliLocalSunEvening = false;
    double cliTime = 0.0;
    int cliDebug = 0;
    if (autoCam) {
        auto usage = []() {
            printf("usage:\n  planet64 --cam orbit   dist yawDeg pitchDeg lookTilt fovDeg [planet cloud time debug rotDeg]\n"
                   "  planet64 --cam free    x y z fx fy fz ux uy uz fovDeg [planet cloud time debug rotDeg]\n"
                   "  planet64 --cam surface latDeg lonDeg altM headingDeg pitchDeg rollDeg fovDeg [planet cloud time debug rotDeg localSunEl [eveningFlag]]\n"
                   "  planet64 --cam cloudskim latDeg lonDeg heightNorm speedKmh headingDeg pitchDeg fovDeg [planet cloud time debug rotDeg]\n");
        };
        if (argc < 4) { usage(); return 1; }
        std::string cm = argv[2];
        if (cm == "orbit") {
            if (argc < 8) { usage(); return 1; }
            cliCamMode = CamMode::Orbit;
            cliDist = (float)atof(argv[3]); cliYawDeg = (float)atof(argv[4]);
            cliPitchDeg = (float)atof(argv[5]); cliLookTilt = (float)atof(argv[6]); cliFov = (float)atof(argv[7]);
            camExtra = 8;
        } else if (cm == "free") {
            if (argc < 13) { usage(); return 1; }
            cliCamMode = CamMode::FreeFly;
            cliFreePos = {(float)atof(argv[3]), (float)atof(argv[4]), (float)atof(argv[5])};
            cliFreeFwd = {(float)atof(argv[6]), (float)atof(argv[7]), (float)atof(argv[8])};
            cliFreeUp  = {(float)atof(argv[9]), (float)atof(argv[10]), (float)atof(argv[11])};
            cliFov = (float)atof(argv[12]);
            camExtra = 13;
        } else if (cm == "surface") {
            if (argc < 10) { usage(); return 1; }
            cliCamMode = CamMode::Surface;
            cliLat = atof(argv[3]); cliLon = atof(argv[4]); cliAltM = atof(argv[5]);
            cliHeading = (float)atof(argv[6]); cliSurfPitch = (float)atof(argv[7]);
            cliRoll = (float)atof(argv[8]); cliFov = (float)atof(argv[9]);
            camExtra = 10;
        } else if (cm == "cloudskim") {
            if (argc < 10) { usage(); return 1; }
            cliCamMode = CamMode::CloudSkim;
            cliLat = atof(argv[3]); cliLon = atof(argv[4]);
            cliSkimHeight = clampf((float)atof(argv[5]), 0.0f, 1.0f);
            cliSkimSpeed = clampf((float)atof(argv[6]), 0.0f, SKIM_SPEED_MAX);
            cliHeading = (float)atof(argv[7]); cliSurfPitch = (float)atof(argv[8]);
            cliFov = (float)atof(argv[9]);
            camExtra = 10;
        } else { usage(); return 1; }
        if (argc > camExtra)     { cliPlanet = atoi(argv[camExtra]); cliHasPlanet = true; }
        if (argc > camExtra + 1) { cliCloud = (float)atof(argv[camExtra + 1]); cliHasCloud = true; }
        if (argc > camExtra + 2) { cliTime = atof(argv[camExtra + 2]); cliHasTime = true; }
        if (argc > camExtra + 3) { cliDebug = atoi(argv[camExtra + 3]); cliHasDebug = true; }
        if (argc > camExtra + 4) { cliRotDeg = (float)atof(argv[camExtra + 4]); cliHasRot = true; }
        if (argc > camExtra + 5) { cliLocalSunEl = atof(argv[camExtra + 5]); cliHasLocalSun = true; }   // P1：本地太阳高度角（度）
        if (argc > camExtra + 6) { cliLocalSunEvening = atoi(argv[camExtra + 6]) != 0; }                 // P3 验证：1=下午/日落解，0=上午/日出解
    }
    HINSTANCE hInst = GetModuleHandleA(nullptr);
    int nCmdShow = SW_SHOW;

    {
        char exe[MAX_PATH];
        GetModuleFileNameA(nullptr, exe, MAX_PATH);
        std::string p = exe;
        size_t i = p.find_last_of("\\/");
        baseDir = (i == std::string::npos) ? "" : p.substr(0, i + 1);
    }

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSA wc = {};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "planet_gl";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    RegisterClassA(&wc);

    winW = cliResW; winH = cliResH;
    RECT wr = {0, 0, winW, winH};
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExA(0, "planet_gl", "Planet Atmosphere (OpenGL 4.6)",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top, nullptr, nullptr, hInst, nullptr);
    if (!hwnd) { printf("CreateWindow failed\n"); return 1; }
    g_hwnd = hwnd;
    HDC hdc = GetDC(hwnd);

    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;
    int pf = ChoosePixelFormat(hdc, &pfd);
    SetPixelFormat(hdc, pf, &pfd);

    HGLRC dummy = wglCreateContext(hdc);
    wglMakeCurrent(hdc, dummy);

    typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int*);
    auto createAttribs = (PFNWGLCREATECONTEXTATTRIBSARBPROC)wglGetProcAddress("wglCreateContextAttribsARB");
    HGLRC rc = nullptr;
    if (createAttribs) {
        int attribs[] = { 0x2091, 4, 0x2092, 6, 0x9126, 0x00000001, 0, 0 };
        rc = createAttribs(hdc, nullptr, attribs);
    }
    if (!rc) { printf("OpenGL 4.6 core context failed\n"); return 1; }
    wglMakeCurrent(hdc, rc);
    wglDeleteContext(dummy);

    if (!loadGL()) { printf("loadGL failed\n"); return 1; }

    printf("GL_VERSION : %s\n", (const char*)glGetString(GL_VERSION));
    printf("GL_RENDERER: %s\n", (const char*)glGetString(GL_RENDERER));

    typedef BOOL(WINAPI* PFNWGLSWAPINTERVALEXTPROC)(int);
    auto swapInterval = (PFNWGLSWAPINTERVALEXTPROC)wglGetProcAddress("wglSwapIntervalEXT");
    if (swapInterval) swapInterval(0);   // 关 vsync 测真实 FPS

    glGenVertexArrays(1, &quadVAO);
    glBindVertexArray(quadVAO);
    glGenBuffers(1, &quadVBO);
    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
    float quad[12] = { -1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1 };
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);

    // D2：逐帧 uniform UBO（binding 0，288 字节）
    glGenBuffers(1, &frameUBO);
    glBindBuffer(GL_UNIFORM_BUFFER, frameUBO);
    glBufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)sizeof(FrameBlockData), nullptr, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, frameUBO);
    printf("[D2] frame UBO ready (%u bytes, std140 binding 0)\n", (unsigned)sizeof(FrameBlockData));

    std::string common = readText("shaders/00_common.glsl");
    std::string atmo = readText("shaders/10_atmosphere.glsl");
    std::string cloud = readText("shaders/20_cloud.glsl");
    std::string mainFrag = readText("shaders/90_main.frag");
    std::string tonemap = readText("shaders/91_tonemap.frag");
    std::string resolveFrag = readText("shaders/92_resolve.frag");
    std::string bloomFrag = readText("shaders/93_bloom.frag");
    std::string upscaleFrag = readText("shaders/95_upscale.frag");
    std::string colorLutComp = readText("shaders/34_color_lut.comp");
    std::string noiseComp = readText("shaders/30_noise.comp");
    std::string scatterComp = readText("shaders/31_scatter_lut.comp");   // D1
    std::string shadowComp = readText("shaders/33_cloud_shadow.comp");   // D1 附加：云影 LUT
    if (common.empty() || atmo.empty() || cloud.empty() || mainFrag.empty() || tonemap.empty()
        || resolveFrag.empty() || bloomFrag.empty()) {
        printf("shader files missing; baseDir=%s\n", baseDir.c_str());
        return 1;
    }

    std::string accumSrc = std::string(HEADER) + CONST_BLOCK + common + atmo + cloud + mainFrag;
    std::string displaySrc = std::string(HEADER) + tonemap;
    std::string resolveSrc = std::string(HEADER) + resolveFrag;
    std::string bloomSrc = std::string(HEADER) + bloomFrag;
    std::string upscaleSrc = std::string(HEADER) + upscaleFrag;

    LARGE_INTEGER tfq, tA, tB;
    QueryPerformanceFrequency(&tfq);
    QueryPerformanceCounter(&tA);
    progAccum = linkProgram(VS, accumSrc, "accum");
    progDisplay = linkProgram(VS, displaySrc, "display");
    progResolve = linkProgram(VS, resolveSrc, "resolve");
    progBloom = linkProgram(VS, bloomSrc, "bloom");
    progUpscale = upscaleFrag.empty() ? 0 : linkProgram(VS, upscaleSrc, "upscale");
    if (progUpscale) {
        locUpSrc = loc(progUpscale, "uSrc");
        locUpSrcSize = loc(progUpscale, "uSrcSize");
        locUpDstSize = loc(progUpscale, "uDstSize");
        locUpSharpen = loc(progUpscale, "uSharpen");
        g_useUpscaleShader = true;
    }
    QueryPerformanceCounter(&tB);
    printf("[info] shader compile+link: %.1f ms\n", (double)(tB.QuadPart - tA.QuadPart) * 1000.0 / (double)tfq.QuadPart);
    if (!progAccum || !progDisplay || !progResolve || !progBloom) { printf("link failed\n"); return 1; }
    QueryPerformanceCounter(&tA);

    grabUniforms(progAccum, U_acc);
    grabUniforms(progResolve, U_res);
    grabUniforms(progDisplay, U_disp);
    grabBloomUniforms(progBloom);
    if (glGetUniformBlockIndex && glUniformBlockBinding) {
        GLuint bi = glGetUniformBlockIndex(progAccum, "FrameBlock");
        if (bi != 0xFFFFFFFFu) {
            glUniformBlockBinding(progAccum, bi, 0);
            printf("[D2] FrameBlock bound to UBO binding 0\n");
        } else {
            printf("[warn] D2 FrameBlock not found in accum program\n");
        }
    }

    // D1：建 LUT 纹理并编译 31_scatter_lut.comp；失败时 ensureScatterLUT() 自动走 CPU 兜底
    bool scatterCompute = initScatterLUT(scatterComp);
    if (!scatterCompute) printf("[warn] D1 scatter LUT compute unavailable, fallback to CPU bake\n");
    // D1 附加：编译 33_cloud_shadow.comp；失败时片元自动回退旧 cloudSunTauDirect 积分
    bool shadowCompute = initCloudShadowLUT(common, cloud, shadowComp);
    if (!shadowCompute) printf("[warn] D1 cloud shadow LUT compute unavailable, fallback to per-pixel cloudSunTau\n");
    // G2：编译 34_color_lut.comp 并烘焙 32³ 色彩分级 LUT；失败自动走 CPU 同公式
    initColorLUT(colorLutComp);
    printf("[G1] post pipeline ready: HDR RGBA16F + 6-level bloom + ACES + LUT/vignette/grain/dither\n");

    // E1：优先用 compute shader 现场烘焙 128³ 噪声 + Worley；失败才退回旧的 64³ 文件
    bool noiseBaked = !noiseComp.empty() && bakeNoiseTexturesCompute(noiseComp);
    if (!noiseBaked) {
        printf("[warn] E1 noise compute bake unavailable, fallback to assets/noise64.bin\n");
        makeNoiseTex(readBin("assets/noise64.bin"));
        makeWorleyFallback();
    }
    makeBlueNoiseTex(readBin("assets/bluenoise128.bin"));
    makeGroundTex(readBin("assets/earth_color.bin"));
    makeTopoTex(readBin("assets/earth_topo.bin"));
    makeMaskTex(readBin("assets/earth_mask.bin"));
    // 火星三贴图：Viking 彩色镶嵌 / MOLA 高程 / 由彩色图派生的极冠掩膜
    makeTex2D(groundTexMars, GROUND_UNIT_MARS, 4096, 2048, readBin("assets/mars_color.bin"), "mars color (Viking MDIM2.1)", true);
    makeTex2D(topoTexMars, TOPO_UNIT_MARS, 4096, 2048, readBin("assets/mars_topo.bin"), "mars topo (MOLA MEGDR)", true);
    makeTex2D(maskTexMars, MASK_UNIT_MARS, 4096, 2048, readBin("assets/mars_mask.bin"), "mars mask (polar caps)", true);
    // 土卫六三贴图：Cassini 938nm 全球图 / RADAR 全球地形 / 由 938nm 图派生的湖海掩膜
    makeTex2D(groundTexTitan, GROUND_UNIT_TITAN, 4096, 2048, readBin("assets/titan_color.bin"), "titan color (Cassini 938nm)", true);
    makeTex2D(topoTexTitan, TOPO_UNIT_TITAN, 4096, 2048, readBin("assets/titan_topo.bin"), "titan topo (RADAR)", true);
    makeTex2D(maskTexTitan, MASK_UNIT_TITAN, 4096, 2048, readBin("assets/titan_mask.bin"), "titan mask (lakes)", true);
    // E3 天气图：1024×512 RGBA8，R=锋面带 / G=低层云量 / B=对流潜势 / A=高层云量
    // 无 mipmap（本身已经是 20px 高斯平滑过的大尺度场），S 向 REPEAT、T 向 CLAMP_TO_EDGE
    // 第 9 轮：原始字节留一份给地球 E3；异星/自定义由 syncWeatherTexture() 生成专属天气图并用 glTexSubImage2D 重传
    weatherEarthBuf = readBin("assets/weather_1024x512.bin");
    makeTex2D(weatherTex, WEATHER_UNIT, 1024, 512, weatherEarthBuf, "earth weather map (E3)", false);
    QueryPerformanceCounter(&tB);
    printf("[info] GPU textures upload: %.1f ms\n", (double)(tB.QuadPart - tA.QuadPart) * 1000.0 / (double)tfq.QuadPart);

    // 初始太阳方向（从 VIEW.sunDir 拆方位角/仰角）
    {
        v3 s0 = norm3(v3{0.55f, 0.35f, -0.72f});
        sunAz = atan2f(s0.x, s0.z);
        sunElDeg = asinf(s0.y) * 180.0f / PI;
        sunDir = sunDirFromElevation(sunElDeg);
    }

    // 初始相机（默认地球；--shot N 时按 N 切星球；--cam 用独立调试机位）
    {
        int p0 = autoCam ? (cliHasPlanet ? cliPlanet : 0)
                         : ((shotPreset >= 0 && shotPreset < 5) ? shotPreset : 0);
        float diceCover = -1.0f;
        if (cliHasDice) {   // 第 9 轮：--dice <seed> 用种子掷出自定义星球（优先于 --shot/--cam 的星球编号）
            makeDiceProfile(cliDiceSeed, customProfile, diceCover);
            gProfiles[4] = customProfile;
            p0 = 4;
            printf("[dice] profile generated: proto-like style=%d hazeTau=%.2f cloudCover=%.2f weatherSeed=%d\n",
                   customProfile.cloudStyle, customProfile.hazeTau, diceCover, customProfile.weatherSeed);
        }
        if (p0 < 0) p0 = 0; if (p0 > 4) p0 = 4;
        planetPreset = p0;
        profileVersion++;
        dist = PRESETS[p0].dist;
        yaw = PRESETS[p0].yawDeg * PI / 180.0f;
        pitch = PRESETS[p0].pitchDeg * PI / 180.0f;
        cloudCover = CLOUD_COVER[p0];
        if (cliHasDice && diceCover >= 0.0f) cloudCover = diceCover;
        camMode = CamMode::Orbit;
        camFovDeg = 45.0f;
        if (legacyShot) {
            if (argc > 3) cloudCover = (float)atof(argv[3]);   // --shot N 云量（调试看地表用）
            if (argc > 4) resetCloudTime(atof(argv[4]));       // --shot N 云量 秒数（对比不同演化时刻）
            if (argc > 5) debugView = atoi(argv[5]);           // --shot N 云量 秒数 通道（0~6）
            // 第 7 个参数：初始自转角（度），不传默认 0；用于截不同朝向对比
            if (argc > 6) planetRot = (float)atof(argv[6]) * PI / 180.0f;
            // 可选第 8~10 个参数：相机距离 / yaw / pitch（度），用于复查接缝、局部特写
            if (argc > 7) dist = (float)atof(argv[7]);
            if (argc > 8) yaw = (float)atof(argv[8]) * PI / 180.0f;
            if (argc > 9) pitch = (float)atof(argv[9]) * PI / 180.0f;
        } else if (autoCam) {
            if (cliHasCloud) cloudCover = cliCloud;
            if (cliHasTime) resetCloudTime(cliTime);
            if (cliHasDebug) debugView = cliDebug;
            if (cliHasRot) planetRot = cliRotDeg * PI / 180.0f;
            if (cliHasLocalSun && cliCamMode == CamMode::Surface) {
                double rr = planetRotForLocalSun(cliLat, cliLon, cliLocalSunEl, sunDir, cliLocalSunEvening);
                planetRot = (float)rr;
                printf("[cam] localSunEl=%.2f (%s) -> planetRot=%.3f deg\n", cliLocalSunEl,
                       cliLocalSunEvening ? "evening" : "morning", rr * 180.0 / (double)PI);
            }
            camFovDeg = clampf(cliFov, 15.0f, 90.0f);
            if (cliCamMode == CamMode::Orbit) {
                camMode = CamMode::Orbit;
                dist = cliDist;
                yaw = cliYawDeg * PI / 180.0f;
                pitch = cliPitchDeg * PI / 180.0f;
                lookTilt = cliLookTilt;
                pan = {0, 0, 0};
            } else if (cliCamMode == CamMode::FreeFly) {
                if (len3(cliFreeFwd) < 1e-6f) { printf("[ERR] --cam free fwd is zero\n"); return 1; }
                v3 fwd = norm3(cliFreeFwd);
                v3 upIn = cliFreeUp;
                v3 right = cross3(fwd, upIn);
                if (len3(right) < 1e-5f) { printf("[ERR] --cam free fwd/up parallel\n"); return 1; }
                right = norm3(right);
                v3 up = norm3(cross3(right, fwd));
                freePos = freeClampPos(cliFreePos);
                freeQ = qFromBasis(right, up, fwd);
                camMode = CamMode::FreeFly;
            } else if (cliCamMode == CamMode::Surface) {
                surfLatDeg = cliLat < -89.5 ? -89.5 : (cliLat > 89.5 ? 89.5 : cliLat);
                surfLonDeg = cliLon;
                surfAltM = cliAltM < SURF_MIN_ALT_M ? SURF_MIN_ALT_M : cliAltM;
                surfHeadingDeg = cliHeading;
                surfPitchDeg = clampf(cliSurfPitch, -90.0f, 90.0f);
                surfRollDeg = cliRoll;
                camMode = CamMode::Surface;
            } else if (cliCamMode == CamMode::CloudSkim) {
                skimHeightNorm = cliSkimHeight;
                skimSpeedKmh = cliSkimSpeed;
                surfLatDeg = cliLat < -89.5 ? -89.5 : (cliLat > 89.5 ? 89.5 : cliLat);
                surfLonDeg = cliLon;
                surfHeadingDeg = cliHeading;
                surfPitchDeg = clampf(cliSurfPitch, -90.0f, 90.0f);
                surfRollDeg = 0.0f;
                surfAltM = (double)skimAltKmFor(skimHeightNorm) * 1000.0;
                camMode = CamMode::CloudSkim;
                weatherDriftScale = CLOCK_WEATHER_SCALE[1];
                planetRotSpeed = CLOCK_SPEED_DPS[1];
                surfaceClockMode = 1;
            }
            prevTanHalfFov = tanf(camFovDeg * PI / 360.0f);
            resetHistory();
            Basis dbgB = cameraBasis();
            printf("[cam] cli=%s actual=%s fov=%.2f pos=(%.9f, %.9f, %.9f) fwd=(%.4f, %.4f, %.4f) up=(%.4f, %.4f, %.4f)\n",
                   autoCam ? argv[2] : "", camModeName(camMode), camFovDeg,
                   dbgB.pos.x, dbgB.pos.y, dbgB.pos.z, dbgB.fwd.x, dbgB.fwd.y, dbgB.fwd.z, dbgB.up.x, dbgB.up.y, dbgB.up.z);
            if (camMode == CamMode::Surface)
                printf("[cam] surface lat=%.5f lon=%.5f alt=%.3fm heading=%.2f pitch=%.2f roll=%.2f\n",
                       surfLatDeg, surfLonDeg, surfAltM, surfHeadingDeg, surfPitchDeg, surfRollDeg);
            if (camMode == CamMode::CloudSkim)
                printf("[skim] lat=%.5f lon=%.5f alt=%.3fkm heading=%.2f pitch=%.2f heightNorm=%.2f speed=%.0fkm/h state=%s\n",
                       surfLatDeg, surfLonDeg, surfAltM / 1000.0, surfHeadingDeg, surfPitchDeg,
                       skimHeightNorm, skimSpeedKmh, skimAltStateName((float)(surfAltM / 1000.0)));
        }
    }
    if (cineSingle) {
        applyCineAt(cineTArg, cineShort);
        resetHistory();
        prevPlanetRot = planetRot;
        CineState cs = evalCineState(cineTArg, cineShort);
        printf("[cine] single t=%.2fs lat=%.4f lon=%.4f alt=%.1fm hd=%.1f pt=%.1f fov=%.1f exp=%.2f hour=%.2f rot=%.2fdeg cloud=%.2f\n",
               cineTArg, cs.latDeg, cs.lonDeg, cs.altM, cs.heading, cs.pitch, cs.fov, cs.exposure, cs.hour,
               planetRot * 180.0 / PI, cloudCover);
    }

    std::string recCineDir;
    int recCineIdx = 0, recCineTotal = 0;
    if (cineRecord || cineSurfSpin) {
        g_cineRecordActive = true;
        if (cineOutDir.empty()) cineOutDir = baseDir + (cineSurfSpin ? "rec_spin" : "rec_cine");
        bool absPath = (cineOutDir.size() > 1 && cineOutDir[1] == ':') || cineOutDir[0] == '\\' || cineOutDir[0] == '/';
        recCineDir = absPath ? cineOutDir : (baseDir + cineOutDir);
        if (!recCineDir.empty() && recCineDir.back() != '\\' && recCineDir.back() != '/') recCineDir += "\\";
        CreateDirectoryA(recCineDir.c_str(), nullptr);
        recCineTotal = (int)lround(cineTArg * cineFps);
        if (cineSurfSpin) {
            // 固定地面机位：相机钉在星球表面不动，星球自转带动太阳/云影移动
            camMode = CamMode::Surface;
            surfLatDeg = spinLat; surfLonDeg = spinLon; surfAltM = spinAltM;
            surfHeadingDeg = spinHeading; surfPitchDeg = spinPitch; surfRollDeg = 0.0f;
            camFovDeg = spinFov;
            prevTanHalfFov = tanf(camFovDeg * PI / 360.0f);
            weatherDriftScale = CLOCK_WEATHER_SCALE[1];   // 沉浸档天气漂移
            planetRotSpeed = (float)spinRotDps;
            planetRot = (float)planetRotForLocalSun(surfLatDeg, surfLonDeg, spinSunEl, sunDir, spinEvening);
            resetHistory();
            prevPlanetRot = planetRot;
            printf("[spin] surface %.4f,%.4f alt=%.1fm hdg=%.0f pitch=%.0f fov=%.0f sunEl=%.1f rot=%.3f dps head=%.1f dps pitch=%.1f dps, %.0fs @ %.0ffps -> %s\n",
                   spinLat, spinLon, spinAltM, spinHeading, spinPitch, spinFov, spinSunEl, spinRotDps, spinHeadDps, spinPitchDps, cineTArg, cineFps, recCineDir.c_str());
        } else {
            double dur = cineShort ? CINE_SHORT_DUR : CINE_FULL_DUR;
            recCineTotal = (int)lround(dur * cineFps);
            applyCineAt(0.0, cineShort);
            resetHistory();
            prevPlanetRot = planetRot;
            printf("[cine] record %s %.0fs @ %.0ffps -> %d frames into %s\n",
                   cineShort ? "short" : "full", dur, cineFps, recCineTotal, recCineDir.c_str());
        }
    }
    prevPlanetRot = planetRot;   // 第一帧重投影以上一帧同角度初始化

    rebuildTargets(winW, winH);
    if (cineRecord || cineSurfSpin) {
        if (!cineSurfSpin) applyCineAt(0.0, cineShort);
        resetHistory();
        prevPlanetRot = planetRot;
        for (int k = 0; k < 6; k++) draw();
    }

    ShowWindow(hwnd, nCmdShow);
    if (!autoShot && !cineRecord && !cineSurfSpin) {
        initImGui(hwnd);
    }
    printf("[info] 操作: [Orbit] 拖拽轨道/滚轮缩放/双击切平视/WASD+QE平移 | [M] 切 Orbit/FreeFly/Surface | [FreeFly/Surface] 拖拽转头、Alt+拖拽滚转、Z/C 滚转、QE 升降、滚轮或 [ ] 调 FOV\n");
    printf("[info] 0-6 通道 / F1-F3 星球 / F4 面板 / 上下=太阳 / 左右=云量 / PageUp/Down=曝光 / 空格=运镜 / P=截图 / R=录屏 / T=暂停自转\n");

    MSG msg;
    bool running = true;
    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    float lastDt = 0.016f;
    int fpsFrames = 0;
    double fpsLast = 0.0;
    int shotWait = 0;   // --shot 模式已渲染帧数（与累积帧号 frame 分开，调试通道也能截图）
    double shotDrawMs = 0.0;   // --shot 时统计纯 draw() 耗时（不含启动读盘/编译）
    int shotDrawCount = 0;

    while (running) {
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { running = false; break; }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!running) break;

        // P3：固定步长序列录制（不受真实帧率影响，逐帧求值时间线）
        if (cineRecord || cineSurfSpin) {
            if (recCineIdx >= recCineTotal) { running = false; break; }
            double tt = 0.0;
            if (cineSurfSpin) {
                // 修复验证：推进星球自转（太阳/云影在画面里移动）+ 可选转头（分界线扫过画面），相机位置不动
                planetRot += (float)(spinRotDps * PI / 180.0 / cineFps);
                if (planetRot >= 2.0f * PI) planetRot -= 2.0f * PI;
                surfHeadingDeg += (float)(spinHeadDps / cineFps);
                surfPitchDeg += (float)(spinPitchDps / cineFps);
                tt = (double)recCineIdx / cineFps;
            } else {
                tt = (double)recCineIdx / cineFps;
                applyCineAt(tt, cineShort);
            }
            QueryPerformanceCounter(&t0);
            draw();
            glBindFramebuffer(GL_READ_FRAMEBUFFER, screenFBO);
            std::vector<unsigned char> px((size_t)renderW * renderH * 4);
            glReadPixels(0, 0, renderW, renderH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            QueryPerformanceCounter(&t1);
            shotDrawMs += (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
            shotDrawCount++;
            char name[512];
            snprintf(name, sizeof(name), "%sframe_%06d.bmp", recCineDir.c_str(), recCineIdx);
            saveBMP(name, renderW, renderH, px);
            if (recCineIdx % (int)fmax(1.0, cineFps) == 0)
                printf("[cine] frame %d/%d t=%.2fs (%.1f ms/frame)\n", recCineIdx, recCineTotal, tt,
                       shotDrawCount ? shotDrawMs / shotDrawCount : 0.0);
            recCineIdx++;
            if (recCineIdx >= recCineTotal) {
                printf("[cine] record done: %d frames, %.1f ms/frame avg -> %s\n", recCineTotal,
                       shotDrawCount ? shotDrawMs / shotDrawCount : 0.0, recCineDir.c_str());
                running = false;
            }
            continue;
        }

        QueryPerformanceCounter(&t1);
        lastDt = (float)((double)(t1.QuadPart - t0.QuadPart) / (double)freq.QuadPart);
        if (lastDt <= 0.0f || lastDt > 0.1f) lastDt = 0.016f;
        t0 = t1;
        if (!autoShot) {
            gTime += (double)lastDt;   // 云演化时钟：真实流逝的秒数，交互不清零
            // 星球自转：和云演化一样按真实秒数累加，鼠标键盘交互不会重置朝向
            planetRot += planetRotSpeed * (PI / 180.0f) * lastDt;
            if (planetRot >= 2.0f * PI) planetRot -= 2.0f * PI;
        }
        // （--shot 时冻结在 argv[4] 指定的时刻，截图可复现）

        flyMove(lastDt);
        cloudSkimTick(lastDt);
        autoTick();

        // 窗口大小
        RECT cr;
        GetClientRect(hwnd, &cr);
        int cw = cr.right - cr.left, ch = cr.bottom - cr.top;
        if (cw < 1) cw = 1; if (ch < 1) ch = 1;
        if (cw != winW || ch != winH) { winW = cw; winH = ch; }

        // 动态分辨率：帧时间 EMA
        float dtMs = lastDt * 1000.0f;
        if (!autoShot && dtMs > 0 && dtMs < 200) {
            if (skipSamples > 0) skipSamples--;
            else {
                emaMs = (emaMs == 0) ? dtMs : emaMs * 0.9f + dtMs * 0.1f;
                samplesSinceEval++;
                if (samplesSinceEval >= 30) { samplesSinceEval = 0; autoScale(); }
            }
        }

        // 目标渲染分辨率 = 窗口 × scale
        int tw = (int)lroundf(winW * renderScale);
        int th = (int)lroundf(winH * renderScale);
        if (tw != renderW || th != renderH) rebuildTargets(tw, th);

        if (!autoShot && !cineRecord) beginImGuiFrame();
        if (autoShot) { QueryPerformanceCounter(&t0); }
        draw();
        if (autoShot) {
            glFinish();   // 等 GPU 真正算完再记帧时间（否则统计到的只是提交命令的耗时）
            QueryPerformanceCounter(&t1);
            shotDrawMs += (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
            shotDrawCount++;
        }
        recCapture();

        if (autoShot) {
            shotWait++;
            // 调试通道不累积（frame 恒 0），普通通道等到累积窗口填满再截
            bool ready = (debugView != 0) ? (shotWait >= 4) : (shotWait >= ACCUM_MAX + 8 && frame >= ACCUM_MAX + 4);
            if (ready) {
                glBindFramebuffer(GL_READ_FRAMEBUFFER, screenFBO);
                std::vector<unsigned char> px((size_t)renderW * renderH * 4);
                glReadPixels(0, 0, renderW, renderH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
                char shotName[64];
                if (cineSingle) snprintf(shotName, sizeof(shotName), "shot_cine.bmp");
                else if (autoCam) snprintf(shotName, sizeof(shotName), "shot_cam.bmp");
                else if (argc > 2) snprintf(shotName, sizeof(shotName), "shot_planet%d.bmp", shotPreset);
                else snprintf(shotName, sizeof(shotName), "shot.bmp");
                saveBMP(baseDir + shotName, renderW, renderH, px);
                printf("[info] screenshot saved to %s (%dx%d, frame=%d, %d draws, %.1f ms/frame @ %.2f Mpx)\n",
                       shotName, renderW, renderH, frame, shotDrawCount,
                       shotDrawCount ? shotDrawMs / shotDrawCount : 0.0,
                       (double)renderW * renderH / 1e6);
                running = false;
                continue;
            }
        }

        if (pendingShot) {
            pendingShot = false;
            glBindFramebuffer(GL_READ_FRAMEBUFFER, screenFBO);
            std::vector<unsigned char> px((size_t)renderW * renderH * 4);
            glReadPixels(0, 0, renderW, renderH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            saveBMP(baseDir + "shot_manual.bmp", renderW, renderH, px);
            printf("[info] manual screenshot -> shot_manual.bmp (%dx%d)\n", renderW, renderH);
        }

        SwapBuffers(hdc);

        fpsFrames++;
        QueryPerformanceCounter(&t1);
        double nowSec = (double)t1.QuadPart / (double)freq.QuadPart;
        if (nowSec - fpsLast >= 0.5) {
            int fps = (int)(fpsFrames / (nowSec - fpsLast));
            char title[256];
            snprintf(title, sizeof(title),
                "Planet %d fps | scale %d%% | ch %d | planet %d | %s | auto %d | fov %.0f | exp %.2f | cloud %.2f | sun %.0f | rot %.1f",
                fps, (int)(renderScale * 100), debugView, planetPreset, camModeName(camMode), autoMode, camFovDeg, exposure, cloudCover, sunElDeg, planetRotSpeed);
            SetWindowTextA(hwnd, title);
            fpsFrames = 0;
            fpsLast = nowSec;
        }
    }

    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(rc);
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);
    return 0;
}

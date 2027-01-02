#version 450
#extension GL_GOOGLE_include_directive : require

// Slug 二次贝塞尔字形管线（VERTEX）：每个字形 2 个 RGBA32F 纹素，绘制 6 个顶点（1 Quad）。
// 按各向异性逆雅可比外扩包围盒，保证任意 widthFactor / slashAngle / 镜像 / 旋转下
// 抗锯齿边缘与 MSAA 子采样均不被裁切。

#include "gs_frame.glsl"
#include "gs_vertex.glsl"

// 第 2 组：每个字形 2 个 RGBA32F 纹素：(ga, gb, gc, gd)、(gtx, gty, bits(glyphId), bits(primIndex))
layout(set = 2, binding = 0) uniform samplerBuffer glyphs;
// 第 3 组：进程共享字形表，每个唯一字形 2 个 RGBA32F 纹素
layout(set = 3, binding = 0) uniform samplerBuffer glyphTable;

layout(location = 0) out vec2 vEmPos;
layout(location = 1) flat out vec4 vColor;
layout(location = 2) flat out vec2 vPixelsPerEm;
layout(location = 3) flat out uvec2 vBandInfo;     // x: headerOffset, y: bandCountX | (bandCountY << 16)
layout(location = 4) flat out vec4 vBandTransform;  // xy: scale, zw: bias (em -> [0, bandCount))

void main()
{
    uint glyphIdx = uint(gl_VertexIndex) / 6u;
    uint cornerIdx = uint(gl_VertexIndex) % 6u;
    const uint kCorner[6] = uint[](0u, 1u, 2u, 0u, 2u, 3u);
    uint corner = kCorner[cornerIdx];

    vec4 t0 = texelFetch(glyphs, int(glyphIdx * 2u));
    vec4 t1 = texelFetch(glyphs, int(glyphIdx * 2u + 1u));
    uint glyphId = floatBitsToUint(t1.z);
    Prim prim = loadPrim(floatBitsToUint(t1.w));
    Style style = resolveStyle(prim);
    if (!style.visible)
    {
        gl_Position = collapsed();
        return;
    }

    // 列主序与 gs_vertex.glsl::toEye() 严格一致：x' = a*x + c*y, y' = b*x + d*y
    mat2 instMat = mat2(iLinear.xy, iLinear.zw);
    mat2 glyphMat = mat2(t0.xy, t0.zw);
    mat2 M = instMat * glyphMat;
    vec2 u = M[0];
    vec2 v = M[1];
    float det = u.x * v.y - u.y * v.x;
    float lenU = length(u);
    float lenV = length(v);
    if (abs(det) < 1.0e-20 || lenU < 1.0e-20 || lenV < 1.0e-20)
    {
        gl_Position = collapsed();
        return;
    }

    float wpp = frame.viewport.z;
    // 垂直于基线的真实视在字高（不受 widthFactor 与 slashAngle 扭曲）
    float visualHeight = abs(det) / lenU;
    if (frame.lod.x > 0.0 && visualHeight < frame.lod.x * wpp)
    {
        gl_Position = collapsed();
        return;
    }

    vec4 bbox = texelFetch(glyphTable, int(glyphId * 2u));
    vec4 meta = texelFetch(glyphTable, int(glyphId * 2u + 1u));
    uint bandHeaderOffset = floatBitsToUint(meta.x);
    uint bandPacked = floatBitsToUint(meta.y);
    uint bx = max(bandPacked & 0xFFFFu, 1u);
    uint by = max(bandPacked >> 16u, 1u);

    // 覆盖 0.5 px AA 核 + MSAA 最大子采样半径 0.707 px，避免边界子采样被 Quad 裁切
    const float kDilatePx = 1.25;
    vec2 dilateEm = (kDilatePx * wpp / abs(det)) * vec2(lenV, lenU);
    vec2 lo = bbox.xy - dilateEm;
    vec2 hi = bbox.zw + dilateEm;

    vec2 emPos = vec2((corner == 1u || corner == 2u) ? hi.x : lo.x,
                      (corner == 2u || corner == 3u) ? hi.y : lo.y);
    vec2 localPos = glyphMat * emPos + t1.xy;
    vec2 eye = toEye(localPos);

    vEmPos = emPos;
    vColor = style.color;
    vPixelsPerEm = (abs(det) / wpp) * vec2(1.0 / lenV, 1.0 / lenU);
    vBandInfo = uvec2(bandHeaderOffset, bandPacked);
    vec2 span = max(bbox.zw - bbox.xy, vec2(1.0e-6));
    vec2 bScale = vec2(float(bx), float(by)) / span;
    vBandTransform = vec4(bScale, -bbox.xy * bScale);

    gl_Position = eyeToClip(eye, style.depth);
}

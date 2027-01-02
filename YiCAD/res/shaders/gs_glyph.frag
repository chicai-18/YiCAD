#version 450
#extension GL_EXT_terminate_invocation : require

// Slug 二次贝塞尔字形管线（FRAGMENT）：双向 Band 解析求交计算 Non-Zero 绕数与精确面积覆盖率。
// 不包含 gs_frame.glsl，避免声明未使用的 Uniform 缓冲导致管线校验报错。

layout(set = 3, binding = 1, std430) readonly buffer CurveBuffer
{
    vec4 curves[];
};
layout(set = 3, binding = 2, std430) readonly buffer BandBuffer
{
    uint bands[];
};

layout(location = 0) in vec2 vEmPos;
layout(location = 1) flat in vec4 vColor;
layout(location = 2) flat in vec2 vPixelsPerEm;
layout(location = 3) flat in uvec2 vBandInfo;
layout(location = 4) flat in vec4 vBandTransform;
layout(location = 0) out vec4 outColor;

uint calcRootCode(float y1, float y2, float y3)
{
    // 使用 uint(y < 0.0) 规避 IEEE -0.0 符号位歧义
    uint shift = (uint(y3 < 0.0) << 2u) | (uint(y2 < 0.0) << 1u) | uint(y1 < 0.0);
    return (0x2E74u >> shift) & 0x0101u;
}

vec2 solveHorizPoly(vec4 p12, vec2 p3)
{
    vec2 a = p12.xy - p12.zw * 2.0 + p3;
    vec2 b = p12.xy - p12.zw;
    float t1;
    float t2;
    if (abs(a.y) < (1.0 / 65536.0))
    {
        if (abs(b.y) > 1.0e-12)
        {
            t1 = t2 = p12.y * (0.5 / b.y);
        }
        else
        {
            float denom = p12.y - p3.y;
            t1 = t2 = abs(denom) > 1.0e-30 ? (p12.y / denom) : 0.0;
        }
    }
    else
    {
        float ra = 1.0 / a.y;
        float d = sqrt(max(b.y * b.y - a.y * p12.y, 0.0));
        t1 = (b.y - d) * ra;
        t2 = (b.y + d) * ra;
    }
    return vec2((a.x * t1 - b.x * 2.0) * t1 + p12.x,
                (a.x * t2 - b.x * 2.0) * t2 + p12.x);
}

vec2 solveVertPoly(vec4 p12, vec2 p3)
{
    vec2 a = p12.xy - p12.zw * 2.0 + p3;
    vec2 b = p12.xy - p12.zw;
    float t1;
    float t2;
    if (abs(a.x) < (1.0 / 65536.0))
    {
        if (abs(b.x) > 1.0e-12)
        {
            t1 = t2 = p12.x * (0.5 / b.x);
        }
        else
        {
            float denom = p12.x - p3.x;
            t1 = t2 = abs(denom) > 1.0e-30 ? (p12.x / denom) : 0.0;
        }
    }
    else
    {
        float ra = 1.0 / a.x;
        float d = sqrt(max(b.x * b.x - a.x * p12.x, 0.0));
        t1 = (b.x - d) * ra;
        t2 = (b.x + d) * ra;
    }
    return vec2((a.y * t1 - b.y * 2.0) * t1 + p12.y,
                (a.y * t2 - b.y * 2.0) * t2 + p12.y);
}

void main()
{
    uint hdr = vBandInfo.x;
    uint bx = max(vBandInfo.y & 0xFFFFu, 1u);
    uint by = max(vBandInfo.y >> 16u, 1u);

    vec2 bandF = vEmPos * vBandTransform.xy + vBandTransform.zw;
    uint hIdx = uint(clamp(int(floor(bandF.y)), 0, int(by) - 1));
    uint vIdx = uint(clamp(int(floor(bandF.x)), 0, int(bx) - 1));

    // 水平 +x 射线：t1（code & 1u）加、t2（code > 1u）减
    float xCov = 0.0;
    float xWgt = 0.0;
    uint hOff = bands[hdr + hIdx * 2u];
    uint hCnt = bands[hdr + hIdx * 2u + 1u];
    for (uint i = 0u; i < hCnt; ++i)
    {
        uint ci = bands[hOff + i];
        vec4 p12 = curves[ci] - vec4(vEmPos, vEmPos);
        vec2 p3 = curves[ci + 1u].xy - vEmPos;
        if (max(max(p12.x, p12.z), p3.x) * vPixelsPerEm.x < -0.5)
        {
            break; // 列表按 maxX 降序排列，早停
        }
        uint code = calcRootCode(p12.y, p12.w, p3.y);
        if (code != 0u)
        {
            vec2 r = solveHorizPoly(p12, p3) * vPixelsPerEm.x;
            if ((code & 1u) != 0u)
            {
                xCov += clamp(r.x + 0.5, 0.0, 1.0);
                xWgt = max(xWgt, clamp(1.0 - abs(r.x) * 2.0, 0.0, 1.0));
            }
            if (code > 1u)
            {
                xCov -= clamp(r.y + 0.5, 0.0, 1.0);
                xWgt = max(xWgt, clamp(1.0 - abs(r.y) * 2.0, 0.0, 1.0));
            }
        }
    }

    // 垂直 +y 射线：交换坐标属反射变换，符号与水平射线相反（t1 减、t2 加），保证与 xCov 同号强化
    float yCov = 0.0;
    float yWgt = 0.0;
    uint vHdr = hdr + by * 2u;
    uint vOff = bands[vHdr + vIdx * 2u];
    uint vCnt = bands[vHdr + vIdx * 2u + 1u];
    for (uint i = 0u; i < vCnt; ++i)
    {
        uint ci = bands[vOff + i];
        vec4 p12 = curves[ci] - vec4(vEmPos, vEmPos);
        vec2 p3 = curves[ci + 1u].xy - vEmPos;
        if (max(max(p12.y, p12.w), p3.y) * vPixelsPerEm.y < -0.5)
        {
            break; // 列表按 maxY 降序排列，早停
        }
        uint code = calcRootCode(p12.x, p12.z, p3.x);
        if (code != 0u)
        {
            vec2 r = solveVertPoly(p12, p3) * vPixelsPerEm.y;
            if ((code & 1u) != 0u)
            {
                yCov -= clamp(r.x + 0.5, 0.0, 1.0);
                yWgt = max(yWgt, clamp(1.0 - abs(r.x) * 2.0, 0.0, 1.0));
            }
            if (code > 1u)
            {
                yCov += clamp(r.y + 0.5, 0.0, 1.0);
                yWgt = max(yWgt, clamp(1.0 - abs(r.y) * 2.0, 0.0, 1.0));
            }
        }
    }

    float num = abs(xCov * xWgt + yCov * yWgt);
    float den = xWgt + yWgt;
    float cov = den > (1.0 / 65536.0)
        ? clamp(max(num / den, min(abs(xCov), abs(yCov))), 0.0, 1.0)
        : clamp(min(abs(xCov), abs(yCov)), 0.0, 1.0);
    if (cov <= (1.0 / 255.0))
    {
        terminateInvocation;
    }
    outColor = vec4(vColor.rgb, vColor.a * cov);
}

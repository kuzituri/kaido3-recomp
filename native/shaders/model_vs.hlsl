// 3D model vertex shader (GARAGE car, native/docs/DESIGN.md 19.4; formulas of native/docs/oracle_3d_audit.md 11.3, 11.4).
// The C++ twin is native/src/render/model_xform.h (gs_transform, vertex_colour): the two must agree.
//   X = pos * screen                    row-vector product, screen = obj x view x proj (GS 2048 centre)
//   q = 1 / X.w
//   gs16.xy = trunc(16 * X.xy * q)      the VU's FTOI4 (1/16 GS unit); pixel = gs16 / 16 - (1728, 1824)
//   zi = trunc(16 * X.z * q)            the VU's Z; depth = zi / 2^24 (larger = nearer, GEQUAL)
//   colour = the per-family formula of audit 11.3, in GS colour bytes (the PS divides by 255 / 128)
// SV_Position = (ndc * W, depth * W, W) so the rasteriser divides by W again and interpolates perspective-correct.
//
// Bindings: see sprite_vs.hlsl.

cbuffer ModelVsParams : register(b0)
{
    row_major float4x4 screen;     // obj x view x projection
    row_major float4x4 rot;        // upright object rotation (normals, lighting)
    row_major float4x4 mv;         // object x view of this pass (reflection packet normal)
    float4 light0;                 // direction toward light 0 (xyz)
    float4 light1;                 // direction toward light 1 (xyz)
    float4 amb;                    // x = qw56 (ambient factor), y = 1: MAZIORA paint (rec+0 == -1)
    float4 mat;                    // qw54 rgba
    float4 family;                 // x = program family (0 lit normal, 1 lit x vcol, 2 unlit vcol, 3 mirror), y = qw218 scale,
                                   // z = 1: reflection packet (env draw), w = qw53.w
    float4 xyoff;                  // xy = GS offset in pixels (1728, 1824), z = render scale (the 1/16 grid gets finer with it)
    float4 target;                 // xy = target size (640, 448), z = depth scale, w = pixel centre shift
    float4 lrace;                  // x = 1: race lighting (light colours in light0.w / light1.w / light2.w, ambient y)
    float4 light2;                 // race: direction toward light 2 (xyz), colour (w)
    float4 fog;                    // x = far, y = 255 / (far - near), z = 1: fog on (course_vs.hlsl)
#ifdef TAA
    float4 taa;                    // xy = camera shift in logical pixels, z = 1: `before` is known
    row_major float4x4 before;     // `screen` of the frame before
#endif
};

// Vertex layout (40 bytes): pos float3, uv float2, normal float3, colour ubyte4 normalised, spare float.
// The spare float (triangle winding sign) is not read by this shader.
struct VSIn
{
    float3 pos : INA;
    float2 uv  : INB;
    float3 nrm : INC;
    float4 col : IND;
};

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    noperspective float4 col : COLOR0;     // GS colour bytes (integer valued), see the pixel shader
    noperspective float fogf : TEXCOORD1;   // GS fog byte F
#ifdef TAA
    float3 now : TEXCOORD5;                // position without the shift, times w (logical pixels)
    float3 was : TEXCOORD6;                // the same in the frame before
#endif
};

// Lighting and colour of audit 11.3. The lights have colour 0.5 each, the ambient is 0.53 * qw56.
float4 vertex_colour(float3 nrm, float4 vcolf)
{
    // Vertex colour bytes (the normalised UBYTE4 gives k / 255; round to the exact byte first).
    const float3 vc = round(vcolf.rgb * 255.0);
    const float va = round(vcolf.a * 255.0);
    const float scale = family.y;
    const int fam = (int)family.x;

    const float3 nw = mul(float4(nrm, 0.0), rot).xyz;
    const float d0 = max(0.0, dot(nw, light0.xyz));
    const float d1 = max(0.0, dot(nw, light1.xyz));
    float light;
    if (lrace.x > 0.5)
    {
        const float d2 = max(0.0, dot(nw, light2.xyz));
        light = lrace.y * amb.x + light0.w * d0 + light1.w * d1 + light2.w * d2;
    }
    else
    {
        light = 0.53 * amb.x + 0.5 * d0 + 0.5 * d1;
    }

    float4 c;
    if (fam == 0)
    {
        if (amb.y > 0.5)
        {
            // MAZIORA (rec+0 == -1): replace material colour by a function of the view-space normal n (not renormalised).
            const float3 vn = mul(float4(nrm, 0.0), mv).xyz;
            const float mz = min(vn.z, 0.0);
            const float mz2 = mz * mz;
            const float m = mz2 * mz2 * mz;
            const float nx2 = vn.x * vn.x;
            const float ny2 = vn.y * vn.y;
            const float q = nx2 * nx2 + ny2 * ny2;
            const float3 mc = float3(40.0 * (1.0 + m), 40.0 * (q - m), 40.0 * (1.0 - q));
            c.rgb = min(float3(255.0, 255.0, 255.0), trunc(light * mc));
            c.a = 128.0;
        }
        else
        {
            // lit by normal: trunc(light * qw218 * qw54), clamped to 255; alpha = trunc(128 * qw54.w), clamped to 128
            c.rgb = min(float3(255.0, 255.0, 255.0), trunc(light * scale * mat.rgb));
            c.a = min(128.0, trunc(128.0 * mat.a));
        }
    }
    else if (fam == 1)
    {
        // lit x vertex colour: trunc(light * (vcol * qw218 / 255 * qw54)), clamped
        c.rgb = min(float3(255.0, 255.0, 255.0), trunc(light * (vc * scale / 255.0 * mat.rgb)));
        c.a = min(128.0, trunc(va * 128.0 / 255.0 * mat.a));
    }
    else if (fam == 3)
    {
        c.rgb = trunc(scale * mat.rgb);
        c.a = trunc(128.0 * mat.a);
    }
    else
    {
        // unlit vertex colour: trunc(vcol * qw218 / 255 * qw54), no clamp, no light
        c.rgb = trunc(vc * scale / 255.0 * mat.rgb);
        c.a = trunc(va * 128.0 / 255.0 * mat.a);
    }
    return c;
}

VSOut main(VSIn i)
{
    const float4 p = mul(float4(i.pos, 1.0), screen);
    const float q = 1.0 / p.w;
    const float gx = trunc(p.x * q * 16.0 * xyoff.z) / (16.0 * xyoff.z);   // GS 1/16 grid, GS units
    const float gy = trunc(p.y * q * 16.0 * xyoff.z) / (16.0 * xyoff.z);
    const float zi = trunc(p.z * q * 16.0);
    const float depth = zi * target.z;

    float2 px = float2(gx - xyoff.x, gy - xyoff.y) + target.w;   // pixels of the target (GS centres at integers)
#ifdef TAA
    const float2 px0 = px;
    px += taa.xy;
#endif
    const float2 ndc = float2(px.x * 2.0 / target.x - 1.0, 1.0 - px.y * 2.0 / target.y);

    VSOut o;
    o.pos = float4(ndc * p.w, depth * p.w, p.w);
#ifdef TAA
    const float4 pb = mul(float4(i.pos, 1.0), before);
    const float2 gb = trunc(pb.xy / pb.w * 16.0 * xyoff.z) / (16.0 * xyoff.z);
    o.now = float3(px0 * p.w, p.w);
    o.was = taa.z > 0.5 && pb.w > 0.0 ? float3((gb - xyoff.xy + target.w) * pb.w, pb.w) : float3(0.0, 0.0, -1.0);
#endif
    o.fogf = fog.z > 0.5 ? floor(clamp(fog.y * (fog.x - p.w), 0.0, 255.0)) : 255.0;
    if (family.z > 0.5)
    {
        // Reflection packet (prim 0x27C, audit 11.3): position, Q and depth are those of the lit packet. vn = normal x
        // model-view rotation, e = vn + (1, 1, 1); u = 0.5 e.x, v = 0.5 e.y into the 256 x 256 reflection map; rgb = the
        // grazing brightness min(255, trunc(128.01 (1 + 2 e.z^2))); a = trunc(128 qw53.w).
        const float3 vn = mul(float4(i.nrm, 0.0), mv).xyz;
        const float3 e = vn + float3(1.0, 1.0, 1.0);
        const float g = min(255.0, trunc(128.01 * (1.0 + 2.0 * e.z * e.z)));
        o.uv = float2(0.5 * e.x, 0.5 * e.y);
        o.col = float4(g, g, g, trunc(128.0 * family.w));
    }
    else
    {
        o.uv = i.uv;
        if ((int)family.x == 3)   // VU1 program 0x14C0: the uv of the reflection packet
        {
            const float3 vm = mul(float4(i.nrm, 0.0), mv).xyz;
            o.uv = 0.5 * (vm.xy + 1.0);
        }
        o.col = vertex_colour(i.nrm, i.col);
    }
    return o;
}

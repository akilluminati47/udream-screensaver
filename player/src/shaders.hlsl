// uDream: draw up to four NV12 video layers to the screen.
// Frame A = layer 0 crossfaded into layer 1; frame B (the next video frame) = layer 2 into 3.
// The image is A, or A blended toward B for in-between frames above the video's frame rate.
// Screen uv (0..1) maps to each layer's video uv through a 2x3 transform (fill / fit / rotate / span).

cbuffer CB : register(b0) {
    float4 P[20];   // layer i: P[5i] = d(video uv)/du, d/dv; P[5i+1] = video uv at (0,0), chroma offset;
                    //          P[5i+2..4] = YUV -> RGB rows: dot(row, float4(y, u, v, 1))
    float4 W;       // x = layer 1 over 0, y = layer 3 over 2, z = frame B over frame A
    float4 Has;     // which layers are present (0 = black)
};

Texture2D<float> Y0 : register(t0);
Texture2D<float2> C0 : register(t1);
Texture2D<float> Y1 : register(t2);
Texture2D<float2> C1 : register(t3);
Texture2D<float> Y2 : register(t4);
Texture2D<float2> C2 : register(t5);
Texture2D<float> Y3 : register(t6);
Texture2D<float2> C3 : register(t7);
SamplerState S : register(s0);

struct VO {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

VO vs_main(uint id : SV_VertexID) {
    VO o;
    float2 t = float2((id << 1) & 2, id & 2);   // one triangle covering the screen
    o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = t;
    return o;
}

float3 Lay(Texture2D<float> Y, Texture2D<float2> C, int i, float2 s) {
    float2 uv = s.x * P[5 * i].xy + s.y * P[5 * i].zw + P[5 * i + 1].xy;
    if (any(uv < 0) || any(uv > 1)) return 0;
    float y = Y.SampleLevel(S, uv, 0);
    float2 c = C.SampleLevel(S, uv + P[5 * i + 1].zw, 0);
    float4 v = float4(y, c, 1);
    return saturate(float3(dot(P[5 * i + 2], v), dot(P[5 * i + 3], v), dot(P[5 * i + 4], v)));
}

float4 ps_main(VO i) : SV_Target {
    float3 l0 = 0, l1 = 0, l2 = 0, l3 = 0;
    if (Has.x > 0) l0 = Lay(Y0, C0, 0, i.uv);
    if (Has.y > 0) l1 = Lay(Y1, C1, 1, i.uv);
    float3 a = lerp(l0, l1, W.x);
    if (W.z <= 0) return float4(a, 1);
    if (Has.z > 0) l2 = Lay(Y2, C2, 2, i.uv);
    if (Has.w > 0) l3 = Lay(Y3, C3, 3, i.uv);
    return float4(lerp(a, lerp(l2, l3, W.y), W.z), 1);
}

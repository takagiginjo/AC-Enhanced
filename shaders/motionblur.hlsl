// Motion blur for Assassin's Creed III Remastered (Direct3D 11).
//
// It stands in for the game's own motion blur pass (MotionBlurConsts_NG), which
// reads the scene colour (t0), the motion vectors (t1, R16G16_FLOAT, the motion
// in UV units, previous position = uv - motion) and the depth (t2). The blur
// here is built the way it is in the Odyssey and Origins add-ons, so the same
// settings mean the same thing:
//
//  - Each pixel is averaged along its own motion, from half a blur behind to
//    half ahead, as if the shutter had stayed open for `shutter` of a frame,
//    with sixteen taps spread by noise.
//  - The blur is never longer than `max_length` of the screen height.
//  - Things near the camera are kept sharp, as the game does: its blur fades in
//    between 5 and 7 units from the camera for the pixel's own motion, and the
//    taps count from 5 units, fully from 20. Near things, the player among them,
//    neither blur nor lend their colour to the blur of others. The distance
//    comes from the depth with the game's own g_ReverseProjectionParams (b1).

cbuffer constants : register(b0)
{
    float shutter;     // the part of a frame's motion that is blurred
    float max_length;  // longest blur, as a fraction of the screen height
    float samples;     // taps along the blur
    float frame;       // changes every frame, moves the noise
    float near_start;  // distance below which things are kept sharp (the game uses 5)
    float debug;       // 1 = show the motion instead of the image
    float padding0;
    float padding1;
};

cbuffer game_depth : register(b1)
{
    float4 rev; // g_ReverseProjectionParams
};

Texture2D<float4> source : register(t0);
Texture2D<float4> motion : register(t1);
Texture2D<float4> depth_tex : register(t2);
SamplerState linear_clamp : register(s0);
RWTexture2D<float4> target : register(u0);

float smooth01(float x)
{
    x = saturate(x);
    return x * x * (3.0 - 2.0 * x);
}

// Distance from the camera, from the depth at a UV.
float distance_at(float2 uv)
{
    uint dw, dh;
    depth_tex.GetDimensions(dw, dh);
    int2 p = clamp(int2(uv * float2(dw, dh)), int2(0, 0), int2(int(dw) - 1, int(dh) - 1));
    float d = depth_tex.Load(int3(p, 0)).x;
    return abs(rev.w / (d + rev.z));
}

// Interleaved gradient noise: spreads the taps so a few of them don't band.
float noise(uint2 p, float f)
{
    return frac(52.9829189 * frac(dot(float2(p) + f * 5.588238, float2(0.06711056, 0.00583715))));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint width, height;
    target.GetDimensions(width, height);
    if (id.x >= width || id.y >= height)
        return;

    float2 uv = (float2(id.xy) + 0.5) / float2(width, height);

    uint mw, mh;
    motion.GetDimensions(mw, mh);
    int2 mp = int2(min(uint2(uv * float2(mw, mh)), uint2(mw - 1, mh - 1)));
    float2 mv = motion.Load(int3(mp, 0)).xy;

    float3 here = source.SampleLevel(linear_clamp, uv, 0.0).rgb;

    if (debug > 0.5)
    {
        // Red and green: how far the pixel moved sideways and up or down.
        target[id.xy] = float4(saturate(abs(mv) * 20.0), 0.0, 1.0);
        return;
    }

    // The blur's length: the motion, the strength, and the fade that keeps
    // near things sharp.
    float fade = smooth01((distance_at(uv) - near_start) * 0.5);
    float2 v = mv * shutter * fade;

    float aspect = float(width) / float(height);
    float len = length(v * float2(aspect, 1.0));
    if (len > max_length)
    {
        v *= max_length / len;
        len = max_length;
    }

    // Less than a pixel of motion: nothing to blur.
    if (len * float(height) < 1.0)
    {
        target[id.xy] = float4(here, 1.0);
        return;
    }

    const int n = 16;
    float jitter = noise(id.xy, frame) - 0.5;
    float3 sum = float3(0.0, 0.0, 0.0);
    float weight = 0.0;
    [loop]
    for (int i = 0; i < n; ++i)
    {
        // From half a blur behind to half ahead, each tap moved a little by the
        // noise inside its own slot.
        float t = (float(i) + 0.5 + jitter) / float(n) - 0.5;
        float2 tap_uv = uv + v * t;
        // A near tap does not count, as in the game.
        if(any(tap_uv<0.0)||any(tap_uv>1.0))continue;
        float w = smooth01((distance_at(tap_uv) - near_start) * (1.0 / 15.0));
        int2 tp=clamp(int2(tap_uv*float2(mw,mh)),int2(0,0),int2(mw,mh)-1);
        float2 tm=motion.Load(int3(tp,0)).xy*float2(width,height);
        float2 cm=mv*float2(width,height);
        if(all(isfinite(tm))&&all(isfinite(cm))){float tol=1.5+.20*max(length(cm),length(tm));w*=1-smooth01((length(tm-cm)-tol)/(2*tol));}
        w*=1.0-0.9*abs(t);
        sum += source.SampleLevel(linear_clamp, tap_uv, 0.0).rgb * w;
        weight += w;
    }
    // Every tap near: nothing to blur with.
    float3 color = weight > 0.0 ? sum / weight : here;
    target[id.xy] = float4(color, 1.0);
}

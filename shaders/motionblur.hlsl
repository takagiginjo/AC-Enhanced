// AC4 PS 9424858F; native producer 84C13135 remains unmodified.
// Centered shutter inspired by FF7-Remake-DX11/blur.hlsl (ce2e1646).
Texture2D<float4> Scene : register(t0);
Texture2D<float4> Velocity : register(t2);
SamplerState SceneSampler : register(s0);
SamplerState VelocitySampler : register(s2);
cbuffer Native : register(b5) { float4 PreviousRows[4]; float4 AspectAndStrength; };
cbuffer Controls : register(b13) { float4 Control; float4 Extra; };
float noise(float2 p) { return frac(52.9829189*frac(dot(p,float2(0.06711056,0.00583715)))); }
float2 vectorAt(int2 pixel,int2 hi) {
 return Velocity.Load(int3(clamp(pixel,int2(0,0),hi),0)).xy-0.498;
}
float mismatch(float2 a,float2 b){
 return length(a-b)/max(0.008,max(length(a),length(b)));
}
float4 main(float4 pos:SV_Position,float2 uv:TEXCOORD0):SV_Target {
 float3 center=Scene.SampleLevel(SceneSampler,uv,0).rgb;
 float2 raw=Velocity.SampleLevel(VelocitySampler,uv,0).xy-0.498;
 // Preserve native alpha exactly, independent of the replacement RGB.
 float alpha=dot(raw,raw)<AspectAndStrength.x*0.001953125 ? 1.0:0.0;
 uint w,h;Scene.GetDimensions(w,h);float2 size=float2(w,h);
 // Native shader multiplies encoded displacement by strength, then flips Y.
 // Preserve this scale, but remove the encoded-direction dot suppression.
 // Optional isolated-vector recovery. Opposite neighbors must agree and
 // center must be nearly stationary; never overwrite a strong object vector.
 float repair=saturate(Extra.x*0.01);
 float2 field=raw;
 uint vw,vh;Velocity.GetDimensions(vw,vh);
 int2 hi=int2(vw,vh)-1;
 int2 vp=clamp(int2(uv*float2(vw,vh)),int2(0,0),hi);
 float confidence=0;
 if(repair>0 && length(raw)<0.006){
  [unroll] for(int axis=0;axis<2;++axis){
   int2 stepPixel=axis==0?int2(1,0):int2(0,1);
   float2 a=vectorAt(vp-stepPixel,hi),b=vectorAt(vp+stepPixel,hi);
   float2 avg=(a+b)*0.5;
   float agree=(1-smoothstep(0.12,0.40,mismatch(a,b)))*smoothstep(0.008,0.025,length(avg));
   if(agree>confidence){confidence=agree;field=lerp(raw,avg,repair*agree);}
  }
 }
 float2 delta=field*float2(1,-1)*AspectAndStrength.w*max(0,Control.x)*0.01;
 // RG8 midpoint is quantized: reject sub-texel motion.
 float span=length(delta*size);
 if(span<0.75 || Control.x<=0 || !all(isfinite(delta)))return float4(center,alpha);
 float cap=0.035*h*clamp(Control.y*0.01,0.25,4.0);
 delta*=min(1.0,cap/max(span,1e-5));
 int n=16;
 float rejection=saturate(Control.w*0.01);
 // If the central moving vector differs from both mutually consistent
 // neighbors, treat it as a candidate thin surface; soften only matching
 // direction taps. Preserve normal moving silhouettes.
 float thin=0;
 if(repair>0 && rejection>0 && length(raw)>0.008){
  [unroll] for(int axis=0;axis<2;++axis){
   int2 stepPixel=axis==0?int2(1,0):int2(0,1);
   float2 a=vectorAt(vp-stepPixel,hi),b=vectorAt(vp+stepPixel,hi);
   float2 avg=(a+b)*0.5;
   float agree=1-smoothstep(0.12,0.45,mismatch(a,b));
   float aligned=saturate(dot(raw,avg)/max(length(raw)*length(avg),1e-6));
   thin=max(thin,agree*smoothstep(0.3,0.8,min(mismatch(a,raw),mismatch(b,raw)))*smoothstep(0.5,0.95,aligned));
  }
 }
 float3 sum=0;float total=0;
 float jitter=noise(pos.xy)-0.5;
 [loop] for(int i=0;i<n;i++){
  float t=(i+0.5+jitter)/n-0.5;
  float2 tap=uv+delta*t;
  if(any(tap<0)||any(tap>1))continue;
  float2 v=Velocity.SampleLevel(VelocitySampler,tap,0).xy-0.498;
  float edge=smoothstep(0.30,0.95,mismatch(v,field));
  float keep=1-edge;
  float direction=saturate(dot(v,field)/max(length(v)*length(field),1e-6));
  float relax=repair*thin*smoothstep(0.5,0.95,direction);
  float2 a=field*float2(1,-1)*AspectAndStrength.w*size;
  float2 b=v*float2(1,-1)*AspectAndStrength.w*size;
  float adaptive=1.0;
  if(all(isfinite(a))&&all(isfinite(b))){float tol=1.5+.20*max(length(a),length(b));adaptive=1-smoothstep(tol,3*tol,length(a-b));}
  float weight=lerp(1,max(0.05,keep*keep),rejection*(1-0.55*relax))*adaptive*(1-.9*abs(t));
  sum+=Scene.SampleLevel(SceneSampler,tap,0).rgb*weight;total+=weight;
 }
 return float4(total>1e-5?sum/total:center,alpha);
}

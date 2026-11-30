// @name Butterfly Wing Scales
// @author gokayfem
// @description Ridged butterfly wing scales
// @license MIT
// Ported from https://github.com/gokayfem/glsl-studies (commit bda440a) for Shady.
// Ridged butterfly wing scales
// Credits: https://github.com/gokayfem/glsl-studies/blob/main/credit.md#shader-animal-lib-04-ridged-butterfly-wing-scales
// shadyFragCoord carries fragCoord into helpers that originally used gl_FragCoord.
// Large uint literals go through shadyU32() so they compile under Qt qsb (GLSL 100 es).
vec2 shadyFragCoord;
// shadyU32 builds uints above 2^31-1 without a large literal, which Qt qsb's GLSL 100 es target rejects.
uint shadyU32(int hi, int lo) { return (uint(hi) << 16) | uint(lo); }

const float PI=3.14159265359, TAU=6.28318530718;
float sat(float x){return clamp(x,0.,1.);}
float gauss(float x){return exp(-x*x);}
mat2 spin(float a){float c=cos(a),s=sin(a);return mat2(c,s,-s,c);}
float rand(vec2 cell){
    uvec2 k=uvec2(ivec2(cell)); uint h=k.x*1597334677u+k.y*shadyU32(58166, 48825)+1136930381u;
    h=(h^(h>>16u))*shadyU32(34283, 51831);return float(h^(h>>13u))/4294967295.;
}
float noise2(vec2 p){
    vec2 i=floor(p),f=fract(p); f=f*f*(3.-2.*f);
    return mix(mix(rand(i),rand(i+vec2(1,0)),f.x),mix(rand(i+vec2(0,1)),rand(i+1.),f.x),f.y);
}
float grain(vec2 p){return .52*noise2(p)+.30*noise2(3.7*p)+.18*noise2(12.6*p);}
vec2 screen(){return (2.*shadyFragCoord-iResolution.xy)/min(iResolution.y,.95*iResolution.x);}
float pixel(){return 2./min(iResolution.y,.95*iResolution.x);}
vec3 softLight(vec3 paint,vec3 n,vec3 view,vec3 key,float spec,float polish,float shadow){
    float lit=max(0.,dot(n,key));
    vec3 halfVector=normalize(key+view);
    vec3 ambient=mix(vec3(.22,.22,.24),vec3(.56,.59,.60),.5+.5*n.z);
    vec3 light=ambient+vec3(.79,.72,.61)*lit*shadow;
    float glint=pow(max(0.,dot(n,halfVector)),polish)*spec*shadow;
    return paint*light+glint*vec3(1.,.93,.80);
}

const vec3 KEY=vec3(-.51,-.34,.88);
// Cover scales are staggered, pitched chitin blades anchored on a bowed wing membrane.
float wingZ(vec2 p){return -.054*p.x*p.x+.028*p.x*p.y+.044*sin(p.y*1.7);}
vec3 localScale(vec2 p,vec2 id){
    float k=rand(id),row=id.y;
    vec2 ctr=vec2((id.x+.47*mod(row,2.))*.345,row*.325);
    vec2 s=spin((k-.5)*.23+.15*sin(ctr.x*1.6))*(p-ctr);
    return vec3(s.x/.18,s.y/.58,k);
}
vec3 scaleShape(vec3 q){
    float x=q.x,t=q.y+.44,k=q.z;
    float w=.78+.17*sin(PI*sat(t))-.41*smoothstep(.70,1.20,t);
    float scallop=.054*cos(x*(12.+k)+5.*k)+.021*cos(22.*x+.8);
    float end=-.155+.16*x*x+scallop-.035*k;
    float edge=max((abs(x)-w)*.18,max((end-t)*.58,(t-1.03)*.58));
    float h=.031+.148*(1.-t)*(.68+.67*k)+.031*(1.-x*x)+.023*x*(k-.5);
    float ridgePhase=x*(9.0+1.18*k)+.26*sin(2.6*t+k*3.)+.19*x*t;
    h+=.00132*cos(TAU*ridgePhase);
    return vec3(edge,h,ridgePhase);
}
vec2 field(vec3 p){
    float substrate=wingZ(p.xy);vec2 hit=vec2((p.z-substrate)*.80,0.);
    float row=floor(p.y/.325+.5);
    for(int j=-1;j<=1;j++){
        float y=row+float(j);float col=floor(p.x/.345-.47*mod(y,2.)+.5);
        for(int i=-1;i<=1;i++){
            vec2 id=vec2(col+float(i),y);vec3 q=localScale(p.xy,id);vec3 s=scaleShape(q);
            float d=max(s.x,abs(p.z-substrate-s.y)-.0045)*.72;
            if(d<hit.x)hit=vec2(d,1.+float(i+1)+3.*float(j+1));
        }
    }return hit;
}
vec3 backdrop(vec2 uv){return vec3(.033,.037,.043);}
vec3 colorHit(vec3 p,vec3 n,vec3 v,vec3 l,float sh,float id){
    if(id<.5){
        float filament=.5+.5*cos(484.*p.x+1.4*sin(18.*p.y));
        return softLight(mix(vec3(.057,.039,.030),vec3(.17,.119,.080),filament*.45+.36*grain(p.xy*30.)),n,v,l,.10,35.,sh);
    }
    float index=id-1.;float row=floor(p.y/.325+.5)+floor(index/3.)-1.;
    float col=floor(p.x/.345-.47*mod(row,2.)+.5)+mod(index,3.)-1.;
    vec3 q=localScale(p.xy,vec2(col,row)),s=scaleShape(q);float t=q.y+.44;
    float ridge=.5+.5*cos(TAU*s.z);
    float optical=.5+.5*cos(1.3*n.x+1.85*q.z+.77*p.x+1.25*sin(iTime*.85)-.78);
    vec3 blue=mix(vec3(.16,.105,.46),vec3(.09,.57,.78),pow(optical,2.6));
    float flash=.16+.84*gauss((.90*p.x-.44*p.y+.64*(q.z-.5)+.40*sin(iTime))/1.02);
    vec3 pigment=blue*(.31+.84*flash)*(.58+.54*ridge);
    float links=.5+.5*cos(t*186.+3.*q.x+.8*sin(TAU*s.z));
    pigment+=vec3(.025,.030,.036)*links*(1.-ridge);
    pigment=mix(pigment,vec3(.33,.29,.26),.34*smoothstep(.72,.98,t));
    pigment=mix(pigment,vec3(.225,.171,.131)*(.61+.42*ridge),.70*smoothstep(.85,.97,q.z));
    pigment+=vec3(.055,.071,.082)*gauss((s.x+.003)/.004);
    return softLight(pigment,n,v,l,.105,44.,sh);
}
// visibility uses the clearance / travel penumbra estimate described by Inigo Quilez in his softshadow() article (archived at https://vodacek.zvb.cz/archiv/102.html).
// Orthographic macro camera with a depth-tested surface and a finite contact shadow.
vec3 surfaceNormal(vec3 p,float e){
    vec3 a=vec3(e,0,0);
    return normalize(vec3(field(p+a).x-field(p-a).x,field(p+a.yxy).x-field(p-a.yxy).x,field(p+a.yyx).x-field(p-a.yyx).x));
}
float visibility(vec3 p,vec3 light,float bias){
    float travel=bias,illumination=1.;
    for(int j=0;j<28;j++){
        float clearance=field(p+light*travel).x;
        illumination=min(illumination,13.*max(0.,clearance)/travel);
        travel+=clamp(clearance*.83,.008,.20);
        if(travel>1.65||illumination<.02)break;
    }
    return mix(.38,1.,sat(illumination));
}
vec3 traceScene(vec2 uv,vec3 eye,vec3 target,float zoom){
    vec3 view=normalize(eye-target);
    vec3 right=normalize(cross(vec3(0,0,1),view)),up=cross(view,right);
    vec3 origin=target+view*3.7+zoom*(uv.x*right+uv.y*up);
    float travel=0.; vec2 hit=vec2(1.,0.);
    for(int i=0;i<210;i++){
        hit=field(origin-view*travel);
        if(hit.x<.0008||travel>13.)break;
        travel+=clamp(hit.x*.74,.0006,.40);
    }
    vec3 p=origin-view*travel;
    if(travel>13.)return backdrop(uv);
    vec3 normal=surfaceNormal(p,.0018);
    vec3 key=normalize(KEY);
    float shadow=visibility(p+normal*.004,key,.013);
    return colorHit(p,normal,view,key,shadow,hit.y);
}

vec3 sampleFrame(vec2 uvScreen){return traceScene(spin(.36)*uvScreen,vec3(.62+.61*sin(iTime*.83),-2.2,1.67+.12*sin(iTime)),vec3(.0,0,.04),.61);}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    shadyFragCoord = fragCoord;
    vec2 uv=screen();
    const vec2 taps[4]=vec2[4](vec2(-.36,-.13),vec2(.13,-.36),vec2(.36,.13),vec2(-.13,.36));
    vec3 sum=vec3(0.);
    for(int i=0;i<4;i++)sum+=sampleFrame(uv+pixel()*taps[i]);
    fragColor=vec4(.25*sum,1.);
}

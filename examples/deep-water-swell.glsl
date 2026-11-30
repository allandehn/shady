// @name Deep Water Swell
// @author gokayfem
// @description Long-period open-ocean swell passing a small moored spar buoy.
// @license MIT
// Ported from https://github.com/gokayfem/glsl-studies (commit bda440a) for Shady.
// Hash adapted from David Hoskins, Hash without Sine. See THIRD_PARTY_NOTICES.md.
// Credits: https://github.com/gokayfem/glsl-studies/blob/main/credit.md#shader-liquids-lib-12-deep-water-swell
// Long-period open-ocean swell passing a small moored spar buoy.
// uResolution: framebuffer dimensions in pixels. Optional uTime: seconds (default 0).
// shadyFragCoord carries fragCoord into helpers that originally used gl_FragCoord.
vec2 shadyFragCoord;

const float PI=3.14159265;
vec2 frame() {
    return (2.*shadyFragCoord-iResolution.xy)/min(iResolution.x,iResolution.y);
}

float hash(vec2 p) {
    vec3 q=fract(p.xyx*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
float noise2(vec2 p) {
    vec2 i=floor(p),f=fract(p);
    f=f*f*(3.-2.*f);
    return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),
               mix(hash(i+vec2(0,1)),hash(i+1.),f.x),f.y);
}
float terrain(vec2 p) {
    mat2 m=mat2(1.62,1.19,-1.19,1.62);
    return .54*noise2(p)+.27*noise2(m*p+7.1)+.13*noise2(m*m*p+19.)+
           .06*noise2(m*m*m*p-8.3);
}

const vec3 sun=vec3(-.446,.225,.866);
float elevation(vec2 p,float t) {
    float a=.72*p.y+.28*p.x-.91*t+.32*sin(.19*p.y-.23*p.x);
    float b=.46*p.y-.34*p.x-.72*t;
    float group=.84+.17*cos(.12*p.y+.11*p.x-.20*t);
    return group*(.58*sin(a)-.091*cos(2.*a))+.24*sin(b)+
           .11*sin(1.23*p.y+.39*p.x-1.16*t+1.1*sin(b))+
           .047*sin(1.67*p.x-.54*p.y-1.39*t);
}
float smallWaves(vec2 p,float t) {
    // Progressively shorter capillaries ride on the turning faces of the swell.
    vec2 wind=vec2(.67,1.);
    vec2 q=p+vec2(.13*sin(.91*p.y+.52*t),.11*sin(1.23*p.x));
    float primary=terrain(q*vec2(3.3,6.8)-wind*.66*t);
    float fine=noise2(q*vec2(12.4,17.2)+vec2(.85*t,-1.9*t));
    return .045*primary+.009*fine;
}
vec3 sky(vec3 d,float t) {
    float up=max(d.y,0.);
    vec3 air=mix(vec3(.81,.83,.79),vec3(.31,.51,.67),smoothstep(0.,.68,up));
    vec2 cloud=d.xz/max(.073,up+.068);
    float deck=terrain(cloud*vec2(.59,1.6)+vec2(.016*t,4.));
    float feather=terrain(cloud*vec2(1.9,3.1)-3.);
    float cover=smoothstep(.36,.64,.83*deck+.17*feather)*smoothstep(.005,.15,up);
    float sunlight=pow(max(0.,dot(d,sun)),12.);
    vec3 cloudColor=mix(vec3(.62,.68,.69),vec3(.96,.91,.76),.36+.57*sunlight);
    air=mix(air,cloudColor,.84*cover);
    float solar=length(d-sun);
    return air+vec3(.39,.27,.13)*exp(-4.6*solar)+
           vec3(.91,.80,.54)*(1.-smoothstep(.016,.024,solar))*(1.-.74*cover);
}
float ball(vec3 ro,vec3 rd,vec3 center,vec3 scale) {
    vec3 q=(ro-center)/scale,r=rd/scale;
    float a=dot(r,r),b=dot(q,r),c=dot(q,q)-1.,h=b*b-a*c;
    return h<=0.?200.:(-b-sqrt(h))/a;
}
vec3 shadeBuoy(vec3 pos,vec3 center,vec3 size,vec3 paint) {
    vec3 n=normalize((pos-center)/(size*size));
    return paint*(.52+.49*max(0.,dot(n,sun)))+
           vec3(.88,.83,.70)*.15*pow(max(n.z*-.8+n.y*.25,0.),15.);
}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    shadyFragCoord = fragCoord;
    float t=iTime+7.38; vec2 uv=frame();
    vec3 ro=vec3(0.,1.71+.075*sin(.7*t),-1.3);
    vec3 rd=normalize(vec3(uv.x,uv.y-.31,1.78));
    float dist=.05,prev=0.; bool hit=false;
    for(int i=0;i<145;i++) {
        vec3 q=ro+rd*dist;
        float gap=q.y-elevation(q.xz,t);
        if(gap<.002) {hit=true;break;}
        if(dist>115. || (q.y>1.13 && rd.y>=0.)) break;
        prev=dist; dist+=max(.008,gap/max(.09,.68*length(rd.xz)-rd.y));
    }
    vec3 air=sky(rd,t),col=air;
    if(hit) {
        for(int j=0;j<6;j++) {
            float m=.5*(prev+dist);vec3 q=ro+m*rd;
            if(q.y>elevation(q.xz,t)) prev=m; else dist=m;
        }
        vec3 pos=ro+rd*dist; vec2 p=pos.xz;
        float pixel=max(.008,dist/min(iResolution.x,iResolution.y));
        vec2 e=vec2(pixel,0.);
        vec2 slope=vec2(elevation(p+e,t)-elevation(p-e,t),
                        elevation(p+e.yx,t)-elevation(p-e.yx,t))/(2.*pixel);
        vec2 rough=vec2(smallWaves(p+e,t)-smallWaves(p-e,t),
                        smallWaves(p+e.yx,t)-smallWaves(p-e.yx,t))/(2.*pixel);
        vec3 n=normalize(vec3(-slope.x,1.,-slope.y)+
                         vec3(-rough.x,0.,-rough.y)*exp(-.023*dist));
        vec3 ref=reflect(rd,n);
        float fres=.033+.87*pow(1.-clamp(dot(n,-rd),0.,1.),4.);
        float crest=smoothstep(-.65,.75,pos.y);
        vec3 body=mix(vec3(.027,.124,.17),vec3(.066,.30,.32),crest);
        col=mix(body,sky(normalize(vec3(ref.x,abs(ref.y),ref.z)),t),fres);
        col+=vec3(1.,.87,.60)*pow(max(dot(ref,sun),0.),180.)*exp(-.035*dist);
        col=mix(col,air,.75*smoothstep(32.,108.,dist));
    } else dist=200.;
    vec2 mooring=vec2(-2.33+.16*cos(.9*t),10.95+.18*sin(.8*t));
    float heave=elevation(mooring,t);
    vec3 center=vec3(mooring.x,heave+.025,mooring.y);
    vec3 baseSize=vec3(.42,.34,.42);
    float hull=ball(ro,rd,center,baseSize);
    if(hull<dist) {
        vec3 pos=ro+rd*hull;
        vec3 paint=mix(vec3(.40,.13,.055),vec3(.88,.29,.075),smoothstep(.02,.12,pos.y-heave));
        col=shadeBuoy(pos,center,baseSize,paint);dist=hull;
    }
    vec3 spar=center+vec3(.04*sin(t),.55,0.);
    vec3 sparSize=vec3(.075,.59,.075);
    float mast=ball(ro,rd,spar,sparSize);
    if(mast<dist) {
        dist=mast;
        vec3 pos=ro+rd*mast;
        float band=smoothstep(.62,.64,pos.y-heave)*(1.-smoothstep(.79,.81,pos.y-heave));
        col=shadeBuoy(pos,spar,sparSize,mix(vec3(.93,.34,.065),vec3(.98,.92,.72),band));
    }
    vec3 lantern=spar+vec3(0.,.59,0.);
    vec3 capSize=vec3(.105,.105,.105);
    float cap=ball(ro,rd,lantern,capSize);
    if(cap<dist) {
        vec3 pos=ro+rd*cap;
        vec3 paint=pos.y>lantern.y+.034?vec3(.41,.15,.066):vec3(.85,.72,.42);
        col=shadeBuoy(pos,lantern,capSize,paint);
    }
    fragColor=vec4(col,1.);
}

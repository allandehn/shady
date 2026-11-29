// @name Shore Break
// @author gokayfem
// @description An oblique water-level view of a plunging shore breaker and its entrained air tube.
// @license MIT
// Ported from https://github.com/gokayfem/glsl-studies (commit bda440a) for Shady.
// Hash adapted from David Hoskins, Hash without Sine. See THIRD_PARTY_NOTICES.md.
// Credits: https://github.com/gokayfem/glsl-studies/blob/main/credit.md#shader-liquids-lib-13-shore-break
// An oblique water-level view of a plunging shore breaker and its entrained air tube.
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

float smoothUnion(float a,float b,float k) {
    float h=max(k-abs(a-b),0.)/k;
    return min(a,b)-.25*k*h*h;
}
float crestX(float z,float t) {
    return -.068*z+.12*sin(1.1*z-.53*t)+.10*sin(.61*t);
}
float strength(float z) {
    return .10+.90*smoothstep(-2.38,-.38,z)*(1.-smoothstep(2.3,5.7,z));
}
float rollerHeight(vec2 p,float t) {
    float plunge=.5+.5*sin(.95*t-.39*p.y);
    float x=p.x-crestX(p.y,t);
    float band=exp(-pow(abs(x-.79)/.31,2.))*strength(p.y)*smoothstep(.31,.86,plunge);
    return band*(.16+.10*sin(8.*p.y-2.8*t)+.040*sin(20.*p.y+6.*p.x-t));
}
float seaLevel(vec2 p,float t) {
    return -.26+rollerHeight(p,t)+.049*sin(2.9*p.x+.7*p.y-1.7*t)+.025*sin(4.6*p.y-1.7*p.x-.92*t);
}
float waterField(vec3 world,float t) {
    float intensity=strength(world.z);
    float plunge=.5+.5*sin(.95*t-.39*world.z);
    float x=world.x-crestX(world.z,t);
    float fold=.018*sin(11.*world.z+3.1*world.x-2.2*t)+.010*sin(21.*world.z+8.*world.y-3.1*t);
    x+=fold*smoothstep(.03,.56,world.y);
    float y=(world.y+.26)/intensity-.26;
    // The asymmetric exterior shoulder runs into a rounded nose. A swept
    // elliptical cavity and its open mouth allow an overturning, multivalued face.
    float wide=x<-.16?2.10:.96;
    float skin=(length(vec2((x+.16)/wide,(y-.12+.13*plunge*smoothstep(.15,.90,x))/.87))-1.)*.83;
    float cavity=(length(vec2((x-.20+.027*plunge)/(.60-.017*plunge),
                      (world.y-.10+.065*plunge)/(.70-.045*plunge)))-1.)*.62;
    float opening=max(.39-x,world.y-(.28-.72*plunge+.16*(x-.55)));
    float air=smoothUnion(cavity,opening,.13);
    float breaker=-smoothUnion(-skin*intensity,air,.065);
    return smoothUnion(world.y-seaLevel(world.xz,t),breaker,.11);
}
vec3 normalAt(vec3 p,float t,float e) {
    vec2 d=vec2(e,0.);
    return normalize(vec3(waterField(p+d.xyy,t)-waterField(p-d.xyy,t),
                          waterField(p+d.yxy,t)-waterField(p-d.yxy,t),
                          waterField(p+d.yyx,t)-waterField(p-d.yyx,t)));
}
vec3 sky(vec3 d) {
    float u=max(0.,d.y);
    vec3 c=mix(vec3(.84,.85,.75),vec3(.34,.62,.76),smoothstep(0.,.60,u));
    float haze=terrain(d.xz/max(.09,d.y+.08)*vec2(.74,1.42));
    c=mix(c,vec3(.92,.91,.80),.44*smoothstep(.4,.64,haze)*smoothstep(.02,.19,u));
    return c+.25*vec3(1.,.80,.50)*pow(max(dot(d,normalize(vec3(-.50,.45,.74))),0.),17.);
}
vec3 sand(vec2 p) {
    float grains=.48*noise2(99.*p)+.32*noise2(166.*p)+.2*terrain(5.*p);
    float fade=exp(-.055*length(p));
    return mix(vec3(.69,.58,.41),mix(vec3(.49,.40,.28),vec3(.89,.77,.56),grains),fade);
}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    shadyFragCoord = fragCoord;
    vec2 uv=frame(); float t=iTime+1.21;
    vec3 ro=vec3(.73,.30,-4.15);
    vec3 forward=normalize(vec3(-.18,-.025,1.));
    vec3 right=normalize(cross(vec3(0.,1.,0.),forward)),up=cross(forward,right);
    vec3 ray=normalize(2.42*forward+uv.x*right+uv.y*up);
    vec3 col=sky(ray);
    float dist=.02,prev=0.; bool hit=false;
    for(int i=0;i<166;i++) {
        vec3 pos=ro+dist*ray;float field=waterField(pos,t);
        if(field<.0012) {hit=true;break;}
        if(dist>21. || (pos.y>1.12 && ray.y>.0)) break;
        prev=dist;dist+=max(.003,min(.67,.73*field));
    }
    if(!hit && ray.y<-.001) {
        float farSea=(-.26-ro.y)/ray.y;
        if(farSea>10.) {hit=true;dist=farSea;prev=farSea;}
    }
    float ground=(ro.y+.53-.045*ro.x)/(.045*ray.x-ray.y);
    bool beach=ground>0. && ground<65. && (!hit || ground<dist);
    if(beach) {
        vec3 p=ro+ray*ground;col=sand(p.xz)*(.83+.12*smoothstep(2.,7.,p.x));
        col=mix(col,sky(ray),.52*smoothstep(8.,53.,ground));
        dist=ground;
    } else if(hit) {
        for(int i=0;i<5;i++) {
            float mid=.5*(prev+dist);
            if(waterField(ro+ray*mid,t)>.0012) prev=mid;else dist=mid;
        }
        vec3 p=ro+ray*dist;
        vec3 n=normalAt(p,t,.0028);
        vec2 material=vec2(p.z+.43*p.x,p.y+.77*p.x+.10*terrain(p.xz*2.));
        vec2 flow=material*vec2(4.,11.)+vec2(.42*t,-.58*t);
        vec2 e=vec2(.01,0.);
        vec2 rough=vec2(terrain(flow+e)-terrain(flow-e),terrain(flow+e.yx)-terrain(flow-e.yx))/.02;
        n=normalize(n+vec3(.055*rough.y,.045*rough.x,.077*rough.x)*exp(-.050*dist));
        vec3 ref=reflect(ray,n);
        float fres=.032+.86*pow(1.-clamp(dot(-ray,n),0.,1.),4.);
        float crest=smoothstep(.03,.90,p.y);
        float innerShade=smoothstep(-.54,.83,n.y);
        vec3 body=mix(vec3(.025,.19,.215),vec3(.10,.55,.52),.15+.63*crest+.22*innerShade);
        vec3 sun=normalize(vec3(-.55,.63,.55));
        body+=vec3(.075,.19,.12)*crest*max(dot(-n,sun),0.);
        float bedDepth=p.y+.53-.045*p.x;
        body=mix(sand(p.xz-.14*n.xz)*vec3(.65,.87,.76),body,smoothstep(.015,.36,bedDepth));
        body*=.75+.25*smoothstep(-.25,.55,n.y);
        col=mix(body,sky(normalize(vec3(ref.x,abs(ref.y),ref.z))),fres);
        col+=vec3(.80,.78,.58)*pow(max(dot(ref,sun),0.),85.);
        float x=p.x-crestX(p.z,t),plunge=.5+.5*sin(.95*t-.39*p.z);
        float roller=rollerHeight(p.xz,t);
        float splashZone=exp(-7.*abs(x-.80))*(1.-smoothstep(.04,.27,p.y));
        float impact=clamp(roller*4.8+.34*plunge*splashZone,0.,1.);
        float crestBand=smoothstep(.49,.83,p.y)*smoothstep(-.76,-.09,x);
        crestBand*=.76+.24*sin(3.4*p.z-.8*t);
        float toe=exp(-abs(p.y+.13)/.23)*smoothstep(.05,.77,x)*exp(-.68*abs(x-.95));
        float lip=smoothstep(.34,.61,x)*(1.-smoothstep(.79,1.03,x))*
                  smoothstep(-.23,.14,p.y+.10*plunge);
        lip*=.72+.28*terrain(material*9.+vec2(.2*t,-.6*t));
        vec2 frothCoord=vec2(p.z*.78+p.x*.57,p.y+p.x*.45);
        frothCoord+=.085*vec2(terrain(material*7.+t*.30),terrain(material*9.-.27*t));
        float clusters=terrain(7.*frothCoord+vec2(.57*t,-.68*t));
        float bubbles=terrain(41.*frothCoord+1.9*clusters+vec2(.38*t,-.47*t));
        float foam=clamp(1.18*crestBand+.96*lip+toe*(.20+.95*plunge),0.,1.);
        foam=clamp(foam+.95*impact,0.,1.);
        foam=smoothstep(.18,.78,foam*.89+.55*clusters+.44*bubbles-.40);
        float entrained=exp(-9.*abs(x-.67))*smoothstep(.01,.62,p.y)*plunge;
        col=mix(col,vec3(.47,.72,.66),.39*entrained);
        vec3 foamColor=mix(vec3(.59,.71,.67),vec3(.99,.98,.88),.20+.74*bubbles);
        col=mix(col,foamColor,foam);
        col=mix(col,sky(ray),.91*smoothstep(9.,37.,dist));
    } else if(ray.y<.005) {
        col=mix(vec3(.29,.49,.51),sky(ray),smoothstep(-.018,.005,ray.y));
    }
    // Backlit spindrift above the same curling crest, sampled only before the hit.
    float limit=hit||beach?dist:20.;
    for(int j=0;j<13;j++) {
        float z=-1.5+.34*float(j);
        float along=(z-ro.z)/ray.z;
        vec3 p=ro+ray*along;
        float x=p.x-crestX(z,t),h=strength(z)*1.25-.26;
        float envelope=exp(-3.0*abs(x-.18-1.28*(p.y-h))-7.6*abs(p.y-h-.065));
        if(along>0. && along<limit && p.y>h-.12 && envelope>.035) {
            vec2 cloud=vec2(x,p.y)*vec2(13.,21.)+vec2(.51*t+z*2.,-.73*t+z);
            float mist=terrain(cloud)+.22*(noise2(4.1*cloud+z)-.5);
            float spray=smoothstep(.41,.72,mist);
            col=mix(col,vec3(.94,.94,.85),.70*spray*envelope);
        }
    }
    fragColor=vec4(col,1.);
}

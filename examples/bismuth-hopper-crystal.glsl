// @name Bismuth Hopper Crystal
// @author gokayfem
// @description Bismuth hopper crystal
// @license MIT
// Ported from https://github.com/gokayfem/glsl-studies (commit bda440a) for Shady.
// Credits: https://github.com/gokayfem/glsl-studies/blob/main/credit.md#shader-minerals-lib-13-bismuth-hopper-crystal
// Bismuth hopper crystal
// shadyFragCoord carries fragCoord into helpers that originally used gl_FragCoord.
// Large uint literals go through shadyU32() so they compile under Qt qsb (GLSL 100 es).
vec2 shadyFragCoord;
// shadyU32 builds uints above 2^31-1 without a large literal, which Qt qsb's GLSL 100 es target rejects.
uint shadyU32(int hi, int lo) { return (uint(hi) << 16) | uint(lo); }

float hash2(vec2 cell) {
    uvec2 v = uvec2(ivec2(floor(cell)));
    uint n = (v.x * 1597334677u) ^ (v.y * shadyU32(58166, 48825));
    n = (n ^ (n >> 16u)) * shadyU32(34283, 51831);
    return float(n ^ (n >> 13u)) / 4294967296.;
}

float noise2(vec2 p) {
    vec2 cell = floor(p), f = fract(p);
    f = f*f*(3.-2.*f);
    return mix(mix(hash2(cell),hash2(cell+vec2(1,0)),f.x),
               mix(hash2(cell+vec2(0,1)),hash2(cell+1.),f.x), f.y);
}

float cloud(vec2 p) {
    return .52*noise2(p)+.27*noise2(p*2.13+5.)+.14*noise2(p*4.37-9.)+.07*noise2(p*9.17);
}

vec2 frame() {
    return (2.*shadyFragCoord-iResolution.xy)/min(iResolution.y,iResolution.x*.9);
}

// Each rectangular growth terrace is a connected block with a recessed opening.
// The exit face of the opening is the visible wall when a ray enters through its mouth.
struct Block {float a;float b;vec3 n;vec3 farN;};
struct Hit {float t;vec3 n;vec3 p;float level;float id;float exposed;};
Block intersectBox(vec3 o,vec3 d,vec3 center,vec3 radii){
    vec3 inv=sign(d+vec3(1.e-10))/max(abs(d),vec3(1.e-6));
    vec3 a=(center-radii-o)*inv,b=(center+radii-o)*inv,m=min(a,b),M=max(a,b);
    float nearT=max(m.x,max(m.y,m.z)),farT=min(M.x,min(M.y,M.z));
    vec3 nearN=nearT==m.x?vec3(-sign(d.x),0,0):(nearT==m.y?vec3(0,-sign(d.y),0):vec3(0,0,-sign(d.z)));
    vec3 farN=farT==M.x?vec3(sign(d.x),0,0):(farT==M.y?vec3(0,sign(d.y),0):vec3(0,0,sign(d.z)));
    return Block(nearT,farT,nearN,farN);
}
void hopper(vec3 o,vec3 d,vec3 center,float width,vec3 axis,float twist,float aspect,float id,inout Hit h){
    vec3 y=normalize(axis),x=normalize(cross(y,vec3(0,0,1))),z=cross(x,y);
    mat3 basis=mat3(x*cos(twist)+z*sin(twist),y,z*cos(twist)-x*sin(twist));
    vec3 ray=transpose(basis)*d,ro=transpose(basis)*(o-center);
    float rise=width*.113;
    for(int i=0;i<9;i++){
        float k=float(i),inner=width*(.87-.115*k);
        float rim=width*(1.-.051*k)-width*.039*floor(k*.41);
        float stepY=width*.42-k*rise;
        vec3 mid=vec3(k*.036*width,stepY,-k*.042*width);
        vec3 ext=vec3(rim*aspect,rise*.503,rim);
        Block shell=intersectBox(ro,ray,mid,ext);
        if(shell.a>=shell.b || shell.b<.0003 || shell.a>=h.t)continue;
        float t=shell.a;vec3 n=shell.n,faceCenter=mid,faceSize=ext;
        // Growth stopped early near one corner, exposing a sequence of incomplete treads.
        vec3 chip=mid+vec3(ext.x+.018*k,0.,ext.z+.041*k);
        vec3 bite=vec3(width*.43,width*2.,width*.56);
        Block clipped=intersectBox(ro,ray,chip,bite);
        if(clipped.a<t+.00003 && clipped.b>t){t=clipped.b;n=-clipped.farN;faceCenter=chip;faceSize=bite;}
        if(inner>0.){
            vec3 descent=mid+vec3(.042*width*k,0.,-.017*k*width);
            vec3 aperture=vec3(inner*aspect,3.*width,inner);
            Block well=intersectBox(ro,ray,descent,aperture);
            if(well.a<t+.00003 && well.b>t){
                t=well.b;n=-well.farN;faceCenter=descent;faceSize=aperture;
            }
        }
        if(t<.0003 || t>=h.t || t>=shell.b || (clipped.a<t && t<clipped.b-.00001))continue;
        vec3 at=ro+t*ray;
        vec3 gap=abs(abs(at-faceCenter)-faceSize)+abs(n)*10.;
        float lip=min(gap.x,min(gap.y,gap.z));
        if(abs(n.y)>.90 && inner>0.){
            vec2 inside=abs(at.xz-(mid.xz+vec2(.042,-.017)*width*k))-inner*vec2(aspect,1.);
            lip=min(lip,length(max(inside,0.)));
        }
        vec3 side=gap.x<min(gap.y,gap.z)?vec3(sign(at.x-faceCenter.x),0,0):
            (gap.y<gap.z?vec3(0,sign(at.y-faceCenter.y),0):vec3(0,0,sign(at.z-faceCenter.z)));
        float bevel=1.-smoothstep(.0005,.007*width+.001,lip);
        vec3 normal=normalize(n+.67*bevel*side);
        h=Hit(t,basis*normal,at,k,id,bevel);
    }
}
Hit object(vec3 o,vec3 d){
    Hit h=Hit(60.,vec3(0),vec3(0),0.,0.,0.);
    hopper(o,d,vec3(-.07,.15,-.04),.62,vec3(.08,1.,.02),.28,1.13,1.,h);
    hopper(o,d,vec3(-.54,-.29,.34),.38,vec3(-.53,.81,.14),.26,.80,2.,h);
    hopper(o,d,vec3(.52,-.22,.08),.44,vec3(.69,.79,-.08),.43,.76,3.,h);
    hopper(o,d,vec3(-.13,-.36,.40),.34,vec3(-.10,.94,.26),.31,1.19,4.,h);
    hopper(o,d,vec3(-.37,-.35,-.36),.38,vec3(-.33,.85,-.27),.54,1.03,5.,h);
    hopper(o,d,vec3(.42,-.02,.29),.22,vec3(.17,.94,.29),.31,1.42,6.,h);
    hopper(o,d,vec3(-.39,-.13,.49),.19,vec3(-.51,.82,.22),.29,1.20,7.,h);
    return h;
}
vec3 room(vec3 d){
    float ceiling=smoothstep(.02,.88,d.y);
    float softbox=smoothstep(-.16,.21,d.y)*exp(-pow(abs((d.x+.38)/.47),6.));
    float kicker=exp(-pow(abs((d.z+.27)/.16),4.))*smoothstep(-.11,.51,d.x);
    return vec3(.22,.23,.25)+vec3(.32,.38,.46)*ceiling+vec3(1.1,1.03,.91)*softbox+vec3(.83,.9,.99)*kicker;
}
vec3 shade(vec2 uv){
    float motion=sin(iTime*.83);
    vec3 v=normalize(vec3(1.15+.43*motion,1.47,1.88)),right=normalize(cross(vec3(0,1,0),v)),up=cross(v,right);
    vec3 o=4.7*v+vec3(0.,-.04,0.),d=normalize(uv.x*right+uv.y*up-4.7*v);
    Hit h=object(o,d);
    vec3 light=normalize(vec3(-.62,1.,.52));
    if(h.t>59.){
        float t=(-.65-o.y)/d.y;vec3 gp=o+t*d;
        float shadow=0.;
        for(int j=0;j<12;j++){
            float a=float(j)*2.4+6.28318*hash2(shadyFragCoord);
            vec3 l=normalize(light+vec3(.23*cos(a),0,.23*sin(a))*sqrt((float(j)+.5)/12.));
            shadow+=object(gp+.003*l,l).t<59.?1./12.:0.;
        }
        return vec3(.067,.062,.066)*(.85+.22*cloud(gp.xz*2.))*(1.-.41*shadow);
    }
    vec3 world=o+h.t*d,n=h.n;
    float visible=object(world+.0025*n,light).t<59.?.55:1.;
    vec3 refl=reflect(d,n);
    float broad=cloud(h.p.xz*3.7+h.p.y*4.+h.id);
    float stria=noise2(vec2((h.p.y+.5*max(abs(h.p.x),abs(h.p.z)))*180.,h.p.z*8.));
    float oxide=144.+9.*h.level+54.*h.p.y+46.*h.p.x-63.*h.p.z+59.*(broad-.5)+19.*h.id;
    float cosT=sqrt(1.-(1.-pow(clamp(dot(-d,n),0.,1.),2.))/(2.32*2.32));
    // Average the fringe across finite red, green and blue sensitivity bands.
    // Spectral averaging damps high-order color and retains a metallic neutral component.
    vec3 film=vec3(0.),norm=vec3(0.);
    for(int k=0;k<14;k++){
        float nm=403.+23.*float(k);
        vec3 off=(nm-vec3(612.,538.,457.))/vec3(40.,31.,24.);
        vec3 sensitivity=exp(-.5*off*off);
        float phase=12.56637*2.32*oxide*cosT/nm;
        float reflectance=.037+.59*pow(max(0.,.5+.5*cos(phase+.37)),1.36);
        film+=sensitivity*reflectance;norm+=sensitivity;
    }
    film/=norm;
    float alloy=.06+smoothstep(.46,.69,broad)*.39+.70*h.exposed;
    vec3 tint=mix(film,vec3(.69,.64,.55),clamp(alloy,0.,.92));
    float cavity=clamp(1.-.067*h.level,.40,1.);
    float growthLine=h.n.y>.67 ? max(abs(h.p.x),abs(h.p.z)):h.p.y;
    float line=noise2(vec2(growthLine*224.,h.p.z*23.+h.id));
    float streak=noise2(vec2(growthLine*80.,h.p.x*8.));
    vec3 facet=normalize(n+(.035*(line-.5)+.043*(streak-.5))*vec3(.7,.3,1.));
    vec3 env=room(reflect(d,facet));
    float wallShade=.71+.29*smoothstep(-.20,.75,facet.y);
    env*=wallShade;
    float lustre=.63+.23*line+.32*streak;
    env*=lustre;
    vec3 col=tint*env*(.53+.47*visible)*cavity;
    col+=tint*(.08+.15*max(0.,dot(n,light)))*visible;
    return col*(.88+.19*stria)+h.exposed*vec3(.12,.11,.09);
}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    shadyFragCoord = fragCoord;
    vec2 p=frame()*1.10;vec2 jitter=vec2(.48,.27)/iResolution.y;
    vec3 c=.5*(shade(p-jitter)+shade(p+jitter));
    fragColor=vec4(pow(c/(.96+.41*c),vec3(.4545)),1.);
}

// @name Translucent Watermark
// @author gokayfem
// @description Translucent watermark
// @license MIT
// Ported from https://github.com/gokayfem/glsl-studies (commit bda440a) for Shady.
// Credits: https://github.com/gokayfem/glsl-studies/blob/main/credit.md#shader-print-lib-03-translucent-watermark
// Translucent watermark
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

mat2 rot(float a) { return mat2(cos(a),sin(a),-sin(a),cos(a)); }

float segment(vec2 p, vec2 a, vec2 b) {
    vec2 ab=b-a;
    return length(p-a-ab*clamp(dot(p-a,ab)/dot(ab,ab),0.,1.));
}

float cover(float distanceToEdge) {
    float aa=max(fwidth(distanceToEdge)*.65,.0001);
    return 1.-smoothstep(-aa,aa,distanceToEdge);
}

vec2 pulpMat(vec2 uv){
    float height=0.,occlusion=0.;
    for(int sheet=0;sheet<3;sheet++){
        vec2 q=rot(.29+1.08*float(sheet))*uv*vec2(54.,116.)+float(sheet)*15.37;
        vec2 cell=floor(q),f=fract(q)-.5;
        for(int j=-1;j<=1;j++){
            vec2 id=cell+vec2(j,0);
            float seed=hash2(id+vec2(19.,37.));
            vec2 offset=vec2(.37*(seed-.5),.70*(hash2(id+81.)-.5));
            vec2 t=f-vec2(j,0)-offset;
            float s=clamp(t.x/(.33+.53*seed),-1.,1.);
            float dy=t.y-s*(hash2(id+9.)-.5)*.45-.075*sin(3.*s+seed*5.);
            float radius=(.08+.11*seed)*sqrt(max(0.,1.-s*s));
            float ribbon=clamp(1.-abs(dy)/max(.005,radius),0.,1.);
            height+=ribbon*(.15+.20*seed);
            occlusion+=exp(-pow(abs((dy+.13)/.085),2.))*(1.-s*s)*.14;
        }
    }
    return vec2(height,occlusion);
}

vec2 frame() {
    return (2.*shadyFragCoord-iResolution.xy)/min(iResolution.y,iResolution.x*.9);
}

// The laid mould's closely spaced wires, supporting chains and sewn device
// each displace pulp. All three modulate mass per area in the transmission term.
float device(vec2 p){
    float eye=abs(length(p-vec2(0,.419))-.073);
    float qx=abs(p.x);
    float tapered=.018+.013*smoothstep(.03,.45,.19-p.y);
    float trunk=max(abs(qx-tapered),max(p.y-.349,-.402-p.y));
    float crossbar=segment(p,vec2(-.255,.246),vec2(.254,.260));
    vec2 arm=vec2(qx,p.y);
    float curve=abs(length(arm-vec2(0.,.012))-.414);
    curve=max(curve,arm.y+.118);
    float crest=segment(arm,vec2(.295,-.207),vec2(.409,-.104));
    float barbed=segment(arm,vec2(.409,-.104),vec2(.401,-.246));
    float inside=segment(arm,vec2(.401,-.246),vec2(.373,-.215));
    float metal=min(min(eye,crossbar),min(trunk,min(curve,min(crest,min(barbed,inside)))))-.009;
    float cord=2.;
    for(int i=0;i<24;i++){
        float t=float(i)/24.,u=float(i+1)/24.;
        vec2 a=vec2(-.115+.151*sin(8.4*t+.6),.32-.81*t);
        vec2 b=vec2(-.115+.151*sin(8.4*u+.6),.32-.81*u);
        cord=min(cord,segment(p,a,b));
    }
    float ring=abs(length(p*vec2(1.09,.93))-.617)-.0068;
    return min(ring,min(metal,cord-.0064));
}
float elevation(vec2 p){
    return .055+.041*sin(1.8*p.x-.33*p.y)+.026*p.y*p.y+
        .062*exp(-pow(abs((p.x+.79+.29*p.y)/.32),2.));
}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    shadyFragCoord = fragCoord;
    vec2 screen=frame();vec3 eye=normalize(vec3(.14,.99,.47));
    vec3 rt=normalize(cross(vec3(0,1,0),eye)),up=cross(eye,rt);
    vec3 o=eye*4.5,ray=normalize(-eye*4.5+screen.x*rt+screen.y*up);
    float t=-o.y/ray.y;vec3 world=o+t*ray;
    for(int j=0;j<3;j++){t=(elevation(world.xz)-o.y)/ray.y;world=o+t*ray;}
    vec2 uv=rot(.23)*vec2(world.x,-world.z);
    float end=abs(uv.y-.03)-1.04,side=abs(uv.x+.03)-1.35;
    float deckle=cloud(uv*90.)+.5*noise2(uv*380.);
    float edge=max(end,side)+.018*(deckle-.72)+.019*(cloud(uv*7.)-.5);
    float window=.5+.5*tanh((1.0-length((world.xz-vec2(-.24+1.42*sin(.83*iTime),.07))*vec2(.87,1.09)))*4.1);
    float transmitted=.045+1.03*window;
    vec3 table=mix(vec3(.065,.067,.068),vec3(.90,.827,.635),window);
    vec2 pulp=pulpMat(uv);
    float distortion=.011*(cloud(uv*13.)-.5)+.002*(noise2(uv*113.)-.5);
    vec2 registerPos=uv+vec2(distortion,distortion*.7);
    float wire=device(registerPos-vec2(-.12,.045));
    float laidCoord=(uv.y+.012*uv.x+distortion*.51)*38.;
    float laid=exp(-pow(abs((fract(laidCoord+.5)-.5)/.115),2.));
    float chainCoord=(uv.x+.013*sin(4.*uv.y)+.030)*2.45;
    float chain=exp(-pow(abs((fract(chainCoord+.5)-.5)/.024),2.));
    float knot=chain*pow(.5+.5*cos(laidCoord*3.14159),6.);
    float drained=1.-smoothstep(-.005,.011,wire+.0022*pulp.x);
    float mass=1.26+.47*(cloud(uv*9.+.4*cloud(uv*16.))-.5)+.16*(pulp.x-.20)
        -.135*laid-.235*chain+.089*knot-.545*drained;
    mass*=.90+.10*smoothstep(-.009,.035,-edge);
    vec2 slope=vec2(elevation(world.xz+vec2(.002,0))-world.y,elevation(world.xz+vec2(0,.002))-world.y)/.002;
    vec3 normal=normalize(vec3(-slope.x,1.,-slope.y));
    float grazing=dot(normal,normalize(vec3(-.83,.53,-.40)));
    vec3 reflected=vec3(.239,.196,.143)*(1.+.24*grazing+.043*pulp.x-.050*pulp.y);
    vec3 transfer=exp(-mass*vec3(.89,1.20,1.64)/max(.45,dot(normal,-ray)));
    vec3 col=reflected+transmitted*transfer;
    // The lower corner turns over on a narrow diagonal crease. Overlap shows
    // the attenuation of two sheets and the reflected laid-wire direction.
    vec2 foldN=normalize(vec2(.78,-.62));float fold=dot(uv,foldN)-.87;
    vec2 originalCorner=uv-foldN*fold*2.54;
    float originalEdge=max(abs(originalCorner.y-.03)-1.04,abs(originalCorner.x+.03)-1.35);
    float flapEdge=originalEdge+.025*(deckle-.7);
    float flap=cover(max(fold,flapEdge));
    float secondLaid=pow(.5+.5*cos((originalCorner.y+.012*originalCorner.x)*238.76),6.);
    float secondMass=1.13-.14*secondLaid+.14*cloud(originalCorner*23.);
    vec3 folded=reflected*(.91+.08*smoothstep(-.25,0.,fold))+
        transmitted*transfer*exp(-secondMass*vec3(.89,1.20,1.64));
    vec3 color=mix(table,col,cover(max(edge,fold)));
    color*=1.-.20*exp(-abs(flapEdge-.009)*87.)*float(fold<-.02);
    color=mix(color,folded,flap);
    color+=.030*flap*exp(-abs(fold)*98.);
    fragColor=vec4(pow(color/(.93+.16*color),vec3(.4545)),1.);
}

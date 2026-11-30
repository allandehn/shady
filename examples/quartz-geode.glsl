// @name Quartz Geode
// @author gokayfem
// @description Quartz points lining a geode
// @license MIT
// Ported from https://github.com/gokayfem/glsl-studies (commit bda440a) for Shady.
// Credits: https://github.com/gokayfem/glsl-studies/blob/main/credit.md#shader-minerals-lib-02-quartz-points-lining-a-geode
// Quartz points lining a geode
// shadyFragCoord carries fragCoord into helpers that originally used gl_FragCoord.
// Large uint literals go through shadyU32() so they compile under Qt qsb (GLSL 100 es).
vec2 shadyFragCoord;
// shadyU32 builds uints above 2^31-1 without a large literal, which Qt qsb's GLSL 100 es target rejects.
uint shadyU32(int hi, int lo) { return (uint(hi) << 16) | uint(lo); }

const float TAU = 6.28318530718;
mat2 rot(float a) { return mat2(cos(a),sin(a),-sin(a),cos(a)); }
// randCell uses the two multiply/xorshift rounds of Austin Appleby’s public-domain
// fmix32 from MurmurHash3: https://github.com/aappleby/smhasher/blob/master/src/MurmurHash3.cpp
float randCell(vec2 id) {
    uvec2 k=uvec2(ivec2(floor(id)));
    uint b=(k.x*1664525u+1013904223u) ^ (k.y*747796405u);
    b=(b^(b>>16u))*shadyU32(34283, 51831);
    b=(b^(b>>13u))*shadyU32(49842, 44605);
    return float(b>>8u)*(1./16777216.);
}
float field(vec2 p) {
    vec2 k=floor(p), s=fract(p);
    s=s*s*(3.-2.*s);
    return mix(mix(randCell(k),randCell(k+vec2(1,0)),s.x),
               mix(randCell(k+vec2(0,1)),randCell(k+1.),s.x),s.y);
}
float stone(vec2 p) {
    mat2 octave=mat2(1.82,1.07,-1.07,1.82);
    float v=.55*field(p);
    p=octave*p+8.3; v+=.26*field(p);
    p=octave*p+5.7; v+=.13*field(p);
    return v+.06*field(octave*p);
}
float pixel() { return 2./min(iResolution.x,iResolution.y); }
float inside(float d,float w) { return 1.-smoothstep(-w,w,d); }

// Intersect the viewing line (x,y,z) with n·point <= offset.
// Upper and lower bounds on z retain the nearest visible facet.
void clipPlane(vec2 xy,vec3 n,float offset,inout float top,inout float bottom,inout vec3 face) {
    float room=offset-dot(xy,n.xy);
    if(abs(n.z)<.00001) { if(room<0.) bottom=10000.; }
    else if(n.z>0.) {
        float z=room/n.z;
        if(z<top) {top=z;face=n;}
    } else bottom=max(bottom,room/n.z);
}

float rim(vec2 q){
    float a=atan(q.y,q.x);
    return length(q)-(.87+.082*cos(3.*a-.5)+.051*sin(4.*a)+.027*cos(7.*a));
}
void prism(vec2 id,out vec3 root,out vec3 axis,out float w,out float len){
    float a=randCell(id+3.),b=randCell(id+19.);
    vec2 xy=(id+.18+.64*vec2(a,b))/8.;
    float edge=rim(xy);
    float basin=sqrt(max(.035,1.-pow(clamp(1.+edge/.87,0.,1.),2.)));
    root=vec3(xy,-.48*basin+.04*a);
    axis=normalize(vec3(-xy*(.95+.43*b)+.68*vec2(randCell(id-9.)-.5,a-.5),basin+.14+.41*a));
    w=(.043+.043*pow(a,1.4))*(.83+.24*smoothstep(-.66,-.22,edge));
    len=w*(1.28+2.03*b);
}
vec3 study(vec2 p){
    vec2 q=rot(-.22)*(p-vec2(.01,.095))/vec2(1.18,.825);
    float edge=rim(q),grain=stone(q*72.);
    float front=edge+.017*(grain-.5);
    float rear=rim(q+vec2(.072,.22));
    vec3 table=vec3(.27,.253,.239)*(.95+.05*field(p*67.));
    table*=1.-.48*exp(-max(0.,rim(q+vec2(.105,.255)))*13.);
    vec3 crust=mix(vec3(.145,.134,.143),vec3(.488,.41,.334),stone(q*19.)*.56+grain*.44);
    vec3 color=mix(table,crust*(.69+.23*q.y+.34*grain),inside(rear-.043,pixel()));
    float rind=inside(front-.057,pixel());
    color=mix(color,crust+vec3(.14,.105,.082),rind);
    vec3 rindQuartz=mix(vec3(.52,.50,.51),vec3(.79,.74,.66),grain);
    color=mix(color,rindQuartz,inside(front+.012,.007));
    vec3 bed=mix(vec3(.19,.143,.212),vec3(.40,.306,.43),stone(q*42.));
    vec2 granular=q*46.;
    float nearest=9.,flare=0.;
    for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
        vec2 id=floor(granular)+vec2(x,y);
        vec2 d=granular-id-vec2(randCell(id),randCell(id+6.));
        float dist=dot(d,d);
        if(dist<nearest){
            nearest=dist;float facet=floor(atan(d.y,d.x)*.96+5.);
            flare=randCell(id+facet*vec2(31.,7.));
        }
    }
    bed=mix(bed,vec3(.38,.28,.44),.25)*(.62+.67*flare);
    bed+=.12*pow(flare,7.);
    color=mix(color,bed,inside(front+.055,.012));
    if(front>.010)return color;
    vec2 home=floor(q*8.);
    vec3 hit=vec3(q,-5.);vec3 normal=vec3(0,0,1);
    float thickness=0.,seed=0.,elevation=0.;vec2 owner=vec2(-99.);
    for(int j=-3;j<=3;j++)for(int i=-3;i<=3;i++){
        vec2 id=home+vec2(i,j);vec3 root,axis;float w,len;
        prism(id,root,axis,w,len);
        vec2 xy=q-root.xy;
        if(rim(root.xy)>-.038||length(xy)>len+2.5*w)continue;
        vec3 tangent=normalize(cross(axis,vec3(0,1,0))),bitangent=cross(axis,tangent);
        float top=9.,bottom=-9.;vec3 face=axis;
        clipPlane(xy,-axis,0.,top,bottom,face);
        float roll=randCell(id+20.)*TAU;
        for(int n=0;n<6;n++){
            float phi=float(n)*TAU/6.+roll;
            vec3 side=tangent*cos(phi)+bitangent*sin(phi);
            clipPlane(xy,side,w,top,bottom,face);
            float slope=1.05+.21*float(n%2);
            clipPlane(xy,side+axis*slope,w+len*slope,top,bottom,face);
        }
        if(top<bottom||root.z+top<hit.z)continue;
        hit.z=root.z+top;normal=normalize(face);seed=randCell(id+17.);
        elevation=dot(vec3(xy,top),axis)/len;thickness=top-bottom;owner=id;
    }
    if(hit.z< -4.)return color;
    vec3 light=normalize(vec3(-.48,.72,.68));
    float visibility=1.;
    for(int j=-2;j<=2;j++)for(int i=-2;i<=2;i++){
        vec2 id=home+vec2(i,j);
        if(all(equal(id,owner)))continue;
        vec3 root,axis;float w,len;prism(id,root,axis,w,len);
        if(rim(root.xy)>-.038)continue;
        vec3 middle=root+axis*(.56*len)-hit;
        float path=dot(middle,light);
        if(path<=0.)continue;
        float miss=length(middle-path*light);
        visibility*=mix(.37,1.,smoothstep(w*.55,w*1.55,miss));
    }
    vec3 refr=refract(vec3(0,0,-1),normal,1./1.545);
    float path=thickness/max(.39,-refr.z);
    float cloud=stone((q+refr.xy*path)*39.+seed);
    vec3 absorb=exp(-vec3(4.3,8.1,2.3)*path*(.7+.9*seed));
    vec3 transmitted=mix(vec3(.37,.311,.412),vec3(.92,.88,.90),cloud)*absorb;
    float diffuse=.35+.54*max(0.,dot(normal,light));
    vec3 crystal=transmitted*(diffuse*visibility+.19);
    vec3 reflection=reflect(vec3(0,0,-1),normal);
    float window=exp(-pow(abs((reflection.x+.39*reflection.y+.23*sin(iTime)+.21)*2.7),4.))
                *smoothstep(-.43,.17,reflection.y);
    crystal+=vec3(.47,.45,.50)*window*(.22+.78*pow(abs(1.-normal.z),2.))*(.62+.38*visibility);
    crystal+=vec3(.16,.148,.17)*pow(max(0.,dot(normal,normalize(light+vec3(.18*sin(iTime),0,1)))),31.);
    crystal*=.71+.27*smoothstep(-.64,-.09,edge)+.057*cloud;
    crystal*=.97+.046*cos(elevation*29.+3.*cloud)*smoothstep(.34,.94,elevation);
    return mix(color,crystal,inside(front+.044,.013));
}

void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    shadyFragCoord = fragCoord;
    vec2 p = (2.0 * shadyFragCoord - iResolution.xy) / min(iResolution.x, iResolution.y);
    // Two diagonally staggered samples soften subpixel grain and crystal boundaries.
    vec2 offset = vec2(0.28, -0.19) * pixel();
    vec3 rgb = (study(p - offset) + study(p + offset)) * 0.5;
    fragColor = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}

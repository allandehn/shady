// @name Star Sapphire
// @author gokayfem
// @description Oriented inclusions producing a star sapphire
// @license MIT
// Ported from https://github.com/gokayfem/glsl-studies (commit bda440a) for Shady.
// Credits: https://github.com/gokayfem/glsl-studies/blob/main/credit.md#shader-minerals-lib-11-oriented-inclusions-producing-a-star-sapphire
// Oriented inclusions producing a star sapphire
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

// Cut cabochon: an oblique view intersects the polished crown and its straight girdle.
// The internal half vector is evaluated in corundum before testing the three needle axes.
vec3 radiance(vec3 d,vec3 lamp){
    float skylight=smoothstep(.08,.92,d.y);
    float bounce=exp(-pow(abs((d.y-.08)/.13),2.))*(.3+.7*smoothstep(-.2,.7,-d.x));
    float strip=exp(-pow(abs((d.z+.43)/.15),4.)-pow(abs((d.x+.54)/.46),4.))*skylight;
    float hot=dot(d,lamp);
    return mix(vec3(.016,.019,.027),vec3(.22,.29,.40),skylight)+bounce*vec3(.16,.13,.11)
         +strip*vec3(1.6,1.7,1.9)+vec3(7.5,7.2,6.8)*(.83*exp(-980.*(1.-hot))+.17*exp(-145.*(1.-hot)));
}
float crown(vec3 origin,vec3 ray,vec3 radii,out float farT){
    vec3 o=origin/radii,r=ray/radii;
    float a=dot(r,r),b=dot(r,o),c=dot(o,o)-1.;
    float d=b*b-a*c;
    farT=(-b+sqrt(max(0.,d)))/a;
    return d>0.?(-b-sqrt(d))/a:100.;
}
vec3 groundColor(vec3 p){
    float broad=cloud(p.xz*2.2);
    float grain=noise2(p.xz*160.);
    return vec3(.064,.066,.074)*(.67+.52*broad+.14*grain);
}
vec3 sampleGem(vec2 screen){
    vec3 v=normalize(vec3(.79,.99,1.57)),right=normalize(cross(vec3(0,1,0),v)),up=cross(v,right);
    vec3 target=vec3(0,.25,0),o=target+4.8*v,rd=normalize(-4.8*v+1.0*(screen.x*right+screen.y*up));
    vec3 radii=vec3(1.09,.64,.80);
    vec3 origin=o-vec3(0,.078,0);
    float farT, front=crown(origin,rd,radii,farT);
    float floorT=-o.y/rd.y;
    vec3 gp=o+floorT*rd;
    vec3 lamp=normalize(vec3(-.75+.98*sin(iTime*.91),1.36,-.50+.26*sin(iTime*.91)));
    vec3 floorCol=groundColor(gp);

    float penumbra=0.;
    for(int k=0;k<8;k++){
        float a=2.39996*float(k)+6.28*hash2(shadyFragCoord);
        vec3 key=normalize(lamp+.18*sqrt((float(k)+.5)/8.)*vec3(cos(a),0,sin(a)));
        float exitS,enterS=crown(gp-vec3(0,.13,0)+key*.001,key,radii,exitS);
        penumbra+=exitS>0. && enterS<50.?1./8.:0.;
    }
    floorCol*=1.-.47*penumbra;
    float prox=length((gp.xz-vec2(.02,.03))/radii.xz);
    floorCol*=.44+.56*smoothstep(.77,1.35,prox);
    vec3 c=floorCol;
    // Front of the low vertical band below the widest part of the cabochon.
    vec2 ox=origin.xz/radii.xz,rx=rd.xz/radii.xz;
    float a=dot(rx,rx),b=dot(ox,rx),dis=b*b-a*(dot(ox,ox)-1.);
    float cylinder=(-b-sqrt(max(0.,dis)))/a;
    vec3 wall=origin+cylinder*rd;
    if(dis>0. && wall.y<0. && wall.y>-.078){
        vec3 n=normalize(vec3(wall.x/(radii.x*radii.x),0.,wall.z/(radii.z*radii.z)));
        float bevel=exp(-pow(abs((wall.y+.061)/.011),2.));
        n=normalize(n+vec3(0,bevel*.35,0));
        c=vec3(.011,.017,.04)+.13*radiance(reflect(rd,n),lamp)+vec3(.012,.017,.027)*bevel;
    }
    vec3 hit=origin+front*rd;
    if(front<floorT && hit.y>=0.){
        vec3 n=normalize(hit/(radii*radii));
        vec3 inside=refract(rd,n,1./1.766),inLight=-refract(-lamp,n,1./1.766);
        vec3 halfI=normalize(inLight-inside);
        float path=max(.005,hit.y/-min(-.001,inside.y));
        float exitT; crown(hit+.001*inside,inside,radii,exitT);path=min(path,max(.001,exitT));
        vec3 absorb=vec3(3.5,2.1,.73),trans=exp(-path*absorb);
        float zon=cloud(hit.xz*3.+inside.xz*.3);
        vec3 cBody=vec3(.002,.008,.052)+trans*vec3(.018,.036,.12);
        vec3 zpos=hit+.23*path*inside;
        float growth=cloud(zpos.xz*3.8+zpos.y*7.);
        float hexSector=max(abs(zpos.x),max(abs(.5*zpos.x+.866*zpos.z),abs(.5*zpos.x-.866*zpos.z)));
        float band=smoothstep(.32,.65,noise2(vec2(hexSector*16.,.61)));
        cBody*=.42+.65*growth+.44*band;
        cBody+=vec3(.009,.024,.086)*(1.-trans)*(.42+.7*zon);
        float beams=0.,needles=0.;
        for(int layer=0;layer<4;layer++){
            vec3 vol=hit+inside*path*(.075+.17*float(layer));
            for(int k=0;k<3;k++){
                float phi=.26+float(k)*1.04719755;
                vec2 along=vec2(cos(phi),sin(phi)), perpendicular=vec2(-along.y,along.x);
                vec2 tex=vec2(dot(vol.xz,along),dot(vol.xz,perpendicular));
                float bundle=cloud(tex*vec2(8.,14.)+float(k+layer)*5.);
                float strand=noise2(tex*vec2(18.,346.)+float(layer)*13.);
                vec3 cAxis=normalize(vec3(.055,1.,.52));
                vec3 crystalX=normalize(cross(cAxis,vec3(0.,0.,1.)));
                vec3 crystalZ=cross(crystalX,cAxis);
                float angular=dot(halfI,along.x*crystalX+along.y*crystalZ)+.008*(bundle-.5);
                float width=.009+.008*float(layer);
                beams+=(exp(-angular*angular/(width*width))+.15*exp(-angular*angular/.004))*(.38+.76*bundle)*(.37-.055*float(layer));
                needles+=pow(strand,6.)*bundle*.035;
            }
        }
        float nv=max(0.,dot(n,-rd));
        float fresnel=.077+.923*pow(1.-nv,5.);
        vec3 scattered=vec3(.57,.64,.78)*beams*(.41+.56*max(0.,dot(n,lamp)))*(1.-exp(-13.*path));
        c=(cBody+scattered+needles*vec3(.31,.40,.54))*(1.-fresnel)+fresnel*radiance(reflect(rd,n),lamp);
    }
    return c;
}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    shadyFragCoord = fragCoord;
    vec2 p=frame()*1.01;vec2 dx=vec2(.52,.29)/iResolution.y;
    vec3 c=.5*(sampleGem(p-dx)+sampleGem(p+dx));
    fragColor=vec4(pow(c/(.87+.36*c),vec3(.4545)),1);
}

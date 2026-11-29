// @name Beetle Wing Cases
// @author gokayfem
// @description Beetle wing cases opening along a seam
// @license MIT
// Ported from https://github.com/gokayfem/glsl-studies (commit bda440a) for Shady.
// Beetle wing cases opening along a seam
// Credits: https://github.com/gokayfem/glsl-studies/blob/main/credit.md#shader-animal-lib-09-beetle-wing-cases-opening-along-a-seam
// shadyFragCoord carries fragCoord into helpers that originally used gl_FragCoord.
// Large uint literals go through shadyU32() so they compile under Qt qsb (GLSL 100 es).
const float uOpen = 0.5;
vec2 shadyFragCoord;
// shadyU32 builds uints above 2^31-1 without a large literal, which Qt qsb's GLSL 100 es target rejects.
uint shadyU32(int hi, int lo) { return (uint(hi) << 16) | uint(lo); }

const float PI=3.14159265359, TAU=6.28318530718;
float sat(float x){return clamp(x,0.,1.);}
float sq(float x){return x*x;}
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
float capsule(vec3 p,vec3 a,vec3 b,float ra,float rb){vec3 d=b-a;float t=sat(dot(p-a,d)/dot(d,d));return length(p-a-t*d)-mix(ra,rb,t);}
float oval(vec3 p,vec3 r){float k=length(p/r);return (k-1.)*min(r.x,min(r.y,r.z));}
vec3 softLight(vec3 paint,vec3 n,vec3 view,vec3 key,float spec,float polish,float shadow){
    float lit=max(0.,dot(n,key));
    vec3 halfVector=normalize(key+view);
    vec3 ambient=mix(vec3(.22,.22,.24),vec3(.56,.59,.60),.5+.5*n.z);
    vec3 light=ambient+vec3(.79,.72,.61)*lit*shadow;
    float glint=pow(max(0.,dot(n,halfVector)),polish)*spec*shadow;
    return paint*light+glint*vec3(1.,.93,.80);
}

bool skipMembrane=false;
const vec3 KEY=vec3(-.68,-.35,.86);
float openAmount(){return clamp(.57+.43*uOpen+.37*sin(1.1*iTime),0.,1.);}
vec3 elytron(vec3 p,float g){
    p.x=abs(p.x);p-=vec3(.115,.32,.30);
    p.xy=spin(-.95*g)*p.xy;
    p.xz=spin(-.53*g)*p.xz;
    p.yz=spin(.27*g)*p.yz;
    return p+vec3(.115,.32,.30);
}
vec3 wingFrame(vec3 p,float g){
    p.x=abs(p.x);p-=vec3(.16,.25,.23);
    p.xy=spin(-1.45*g)*p.xy;
    p.yz=spin(.36*g)*p.yz;
    return p;
}
float leaf(vec2 p){return -.12+.068*cos(p.x*1.8)+.028*p.y+.015*cos(2.*p.y+.5*p.x);}
vec2 field(vec3 p){
    float g=openAmount();vec3 q=p;q.x=abs(q.x);
    vec2 hit=vec2((p.z-leaf(p.xy))*.84,0.);
    float abdomen=oval(p-vec3(0,-.125,.223),vec3(.36,.65,.208));
    if(abdomen<hit.x)hit=vec2(abdomen,1.);
    vec3 e=elytron(p,g)-vec3(0,-.157,.258);
    e.x*=1.+.20*max(0.,-e.y);
    vec3 shellRad=vec3(.473,.697,.36);
    float outer=oval(e,shellRad);
    float inner=oval(e-vec3(0,0,-.013),shellRad-vec3(.024,.025,.019));
    float cover=max(max(outer,-inner),max(.001-e.x,-.025-e.z));
    if(cover<hit.x)hit=vec2(cover,2.);
    vec3 w=wingFrame(p,g);float t=sat(-w.y/1.08);
    float span=(.206+.046*g)*pow(max(0.,sin(PI*t)),.64)*(.66+.58*t)+.008;
    float fold=(1.-g)*.065*abs(sin(PI*t*2.3))+.035*t*sin(8.*w.x+4.*t);
    float membrane=max(max(abs(w.x-.084*t)-span,max(w.y,-w.y-1.08)),abs(w.z-fold)-.007)*.68;
    if(!skipMembrane && membrane<hit.x)hit=vec2(membrane,3.);
    vec3 collar=p-vec3(0,.375,.341);
    collar.x/=1.-.43*clamp(collar.y,-.22,.22);
    float thorax=max(oval(collar,vec3(.358,.252,.206)),-collar.y-.17);
    if(thorax<hit.x)hit=vec2(thorax,4.);
    float head=oval(p-vec3(0,.632,.241),vec3(.218,.185,.149));
    if(head<hit.x)hit=vec2(head,5.);
    float eye=oval(q-vec3(.175,.649,.265),vec3(.071,.094,.079));
    if(eye<hit.x)hit=vec2(eye,6.);
    for(int i=0;i<3;i++){
        float j=float(i);float fore=1.-j;
        vec3 root=vec3(.24,.29-.264*j,.205);
        vec3 knee=root+vec3(.208+.045*j,.12*fore,.007);
        vec3 ankle=knee+vec3(.122,.17*fore-.045,-.163);
        ankle.z=leaf(vec2(ankle.x,ankle.y))+.054;
        vec3 toe=ankle+vec3(.076,.060*fore-.019,0.); toe.z=leaf(toe.xy)+.031;
        vec3 sole=toe+vec3(.073,.050*fore-.01,0.); sole.z=leaf(sole.xy)+.010;
        vec3 claw=sole+vec3(.033,.017*fore,0.);claw.z=leaf(claw.xy)+.002;
        float leg=min(capsule(q,root,knee,.045,.038),capsule(q,knee,ankle,.035,.021));
        leg=min(leg,capsule(q,ankle,toe,.024,.014));
        leg=min(leg,capsule(q,toe,sole,.018,.012));
        leg=min(leg,capsule(q,sole,claw,.012,.0025));
        if(leg<hit.x)hit=vec2(leg,7.);
    }
    vec3 a=vec3(.122,.755,.268),b=a+vec3(.076,.143,.063),c=b+vec3(.087,.071,.011);
    float feeler=min(capsule(q,a,b,.014,.009),capsule(q,b,c,.009,.014));
    feeler=min(feeler,oval(q-c,vec3(.032,.019,.020)));
    vec3 palp=vec3(.112,.765,.191);
    feeler=min(feeler,capsule(q,palp,palp+vec3(.037,.060,-.023),.025,.011));
    if(feeler<hit.x)hit=vec2(feeler,7.);
    return hit;
}
float spot(vec2 p,vec2 c,vec2 r){return length((p-c)/r);}
vec3 backdrop(vec2 uv){return vec3(.25,.33,.156);}
vec3 colorHit(vec3 p,vec3 n,vec3 v,vec3 l,float sh,float id){
    if(id<.5){
        vec2 f=spin(-.30)*p.xy;
        float branch=abs(fract((f.y-.54*abs(f.x))/.55+.5)-.5);
        float ribs=gauss(f.x/.019)+.54*gauss(branch/.023);
        float fibers=noise2(vec2(f.x*90.,(f.y-.56*abs(f.x))*150.));
        vec3 leafColor=mix(vec3(.175,.273,.114),vec3(.36,.432,.195),grain(f*4.));
        return softLight(leafColor*(.96+.09*fibers)+vec3(.061,.052,.024)*ribs,n,v,l,.036,28.,sh);
    }
    float speck=grain(p.xy*102.);vec3 c;float gloss=.16;
    if(id<1.5){
        float ring=fract((p.y+.9)*9.+.17*sq(p.x/.37));
        c=mix(vec3(.102,.071,.046),vec3(.26,.148,.071),.34+.24*speck+.26*smoothstep(.04,.26,ring));
        c*=.69+.31*smoothstep(.02,.16,ring);
    }else if(id<2.5){
        vec3 e=elytron(p,openAmount());vec2 s=e.xy;
        float marks=min(spot(s,vec2(.245,.006),vec2(.093,.11)),spot(s,vec2(.23,-.49),vec2(.092,.10)));
        marks=min(marks,min(spot(s,vec2(.42,-.232),vec2(.073,.097)),spot(s,vec2(0,.252),vec2(.068,.08))));
        marks+=.034*sin(44.*s.y+53.*s.x)+.018*sin(81.*s.x);
        c=mix(vec3(.73,.214,.068),vec3(.047,.043,.037),1.-smoothstep(.95,1.04,marks));
        float finePits=pow(noise2(s*164.),6.);
        c*=1.-.20*finePits;
        c*=.85+.19*speck+.07*smoothstep(-.65,.10,s.y);gloss=.40;
        float reflected=pow(max(0.,dot(reflect(-v,n),normalize(vec3(-.47,.20,.87)))),15.);
        c+=vec3(.14,.12,.105)*reflected;
    }else if(id<3.5){
        vec3 w=wingFrame(p,openAmount());float t=-w.y;
        float fan=atan(w.x+.045,max(.025,t));
        float vein=pow(.5+.5*cos(39.*fan+5.*t*t),28.);
        float crossbar=gauss((t-.63-.28*w.x)/.009)+gauss((t-.84+.47*w.x)/.007);
        c=mix(vec3(.50,.484,.309),vec3(.22,.183,.105),sat(.82*vein+.60*crossbar));
        c+=.07*vec3(.6,.8,1.)*(.5+.5*cos(6.*t+20.*w.x));gloss=.22;
    }else if(id<4.5){
        float side=abs(p.x);
        float ivory=smoothstep(.194,.245,side+.25*(p.y-.39)+.013*sin(p.y*24.))*smoothstep(.315,.42,p.y);
        c=mix(vec3(.068,.067,.054),vec3(.85,.81,.64),ivory);
        c*=.90+.13*speck;
        gloss=.23;
    }else if(id<5.5){
        float frons=spot(vec2(abs(p.x),p.y),vec2(.102,.738),vec2(.030,.035));
        c=mix(vec3(.081,.078,.060),vec3(.70,.65,.49),.74*(1.-smoothstep(.79,1.08,frons)))*(.83+.32*speck);
    }
    else if(id<6.5){
        vec2 uv=vec2(atan(n.y,n.x),n.z)*33.;
        uv.x+=.5*mod(floor(uv.y),2.);
        c=vec3(.075,.064,.053)*(.75+.4*cos(TAU*uv.x)*cos(TAU*uv.y));gloss=.24;
    }else c=vec3(.19,.138,.077)*(.84+.29*speck);
    return softLight(c,n,v,l,gloss,id==2.?72.:40.,sh);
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
    vec3 front=colorHit(p,normal,view,key,shadow,hit.y);
    if(hit.y!=3.)return front;
    skipMembrane=true;
    vec3 through=p-view*.022;float dist=0.;vec2 behind=vec2(0.);
    for(int k=0;k<96;k++){behind=field(through-view*dist);if(behind.x<.001||dist>3.)break;dist+=clamp(.71*behind.x,.001,.22);}
    vec3 base=through-view*dist,bn=surfaceNormal(base,.002);
    vec3 transmitted=colorHit(base,bn,view,key,visibility(base+bn*.004,key,.016),behind.y);
    vec3 w=wingFrame(p,openAmount());
    float fan=atan(w.x+.045,max(.025,-w.y));
    float vein=pow(.5+.5*cos(39.*fan+5.*w.y*w.y),25.);
    skipMembrane=false;
    return mix(transmitted*vec3(.94,.89,.76),front,.26+.53*vein);
}

vec3 sampleFrame(vec2 uvScreen){return traceScene(spin(-.34)*uvScreen,vec3(1.35,1.37,2.48),vec3(0.,-.08,.23),1.01+.14*openAmount());}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    shadyFragCoord = fragCoord;
    vec2 uv=screen();
    const vec2 taps[4]=vec2[4](vec2(-.36,-.13),vec2(.13,-.36),vec2(.36,.13),vec2(-.13,.36));
    vec3 sum=vec3(0.);
    for(int i=0;i<4;i++)sum+=sampleFrame(uv+pixel()*taps[i]);
    fragColor=vec4(.25*sum,1.);
}

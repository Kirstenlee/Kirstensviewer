/**
 * @file /deferred/greenBackdropF.hlsl
 * @brief Animated scenes to stand behind the avatars in place of the green screen
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

// +--------------------------------------------------------------------------+
// | S24 backdrops: space station, inside the computer, code fall.            |
// | Each is traced from a camera orbiting the spot the avatar stands on, so  |
// | it turns in depth with the viewer camera.                                |
// +--------------------------------------------------------------------------+

uniform float4 view_param;  // x turn, y pitch (radians), z focal length, w aspect
uniform float4 scene_param; // x seconds, y scene: 0 station, 1 computer, 2 code fall

#define time (scene_param.x)

struct PSInput
{
    float4 position : SV_Position;
    float2 vary_fragcoord : TEXCOORD0;
};

float glmod(float x, float y) { return x - y * floor(x / y); }

float h1(float n){return frac(sin(n)*43758.5453);}
float h2(float2 p){return frac(sin(dot(p,float2(127.1,311.7)))*43758.5453);}
float vnoise(float2 p){float2 i=floor(p),f=frac(p);f=f*f*(3.-2.*f);return lerp(lerp(h2(i),h2(i+float2(1,0)),f.x),lerp(h2(i+float2(0,1)),h2(i+float2(1,1)),f.x),f.y);}
float fbm(float2 p){float a=.5,s=0.;[loop] for(int i=0;i<5;i++){s+=a*vnoise(p);p*=2.03;a*=.5;}return s;}
float seam(float d,float w){return 1.-smoothstep(w*.6,w,abs(d));}
float sdbox(float2 p,float2 b,float r){float2 q=abs(p)-b+r;return length(max(q,0.))+min(max(q.x,q.y),0.)-r;}

float3 stars(float3 d){float3 c=float3(.004,.006,.016);
 c+=float3(.10,.05,.18)*pow(fbm(d.xy*3.+d.z),3.)+float3(.02,.09,.13)*pow(fbm(d.yx*4.+9.),3.);
 [loop] for(int i=0;i<2;i++){float2 p=d.xy/(abs(d.z)+.2)*(i==0?70.:150.);float2 g=floor(p);float r=h2(g+float(i)*17.);
  if(r>.93)c+=float3(.8,.85,1.)*smoothstep(.35,0.,length(frac(p)-.5-(float2(h2(g+1.),h2(g+2.))-.5)*.5))*(.4+.6*sin(time*(1.+3.*r)+r*40.)*.5+.3);}
 return c;}
float3 space(float3 ro,float3 rd){float3 c=stars(rd);
 float3 pc=float3(9.,-1.5,30.);float R=9.;float3 o=ro-pc;float b=dot(o,rd),q=b*b-dot(o,o)+R*R;
 float3 sun=normalize(float3(-.7,.45,-.55));
 float near=length(o-rd*b);c+=float3(.18,.45,.9)*exp(-max(near-R,0.)*2.2)*.55;
 if(q>0.){float3 n=normalize(o+rd*(-b-sqrt(q)));float a=time*.012;float3 m=float3(cos(a)*n.x+sin(a)*n.z,n.y,-sin(a)*n.x+cos(a)*n.z);
  float land=fbm(m.xz*3.+m.y*2.);float cloud=fbm(m.xy*5.+m.z*3.+fbm(m.zy*8.));
  float3 s=lerp(float3(.02,.12,.32),float3(.14,.24,.1),smoothstep(.5,.56,land));s=lerp(s,((float3).85),smoothstep(.5,.75,cloud));
  float lit=max(dot(n,sun),0.);c=s*(lit*1.25+.02)+float3(.2,.5,1.)*pow(1.-max(dot(n,-rd),0.),3.)*(lit+.1);}
 return c;}
float3 station(float3 ro,float3 rd){
 float tz=(6.-ro.z)/rd.z,tx=((rd.x>0.?5.:-5.)-ro.x)/rd.x,ty=((rd.y>0.?3.8:0.)-ro.y)/rd.y;
 if(rd.z<=0.)tz=1e5;float t=min(tz,min(tx,ty));float3 p=ro+rd*t;float3 c;
 bool open_view=false;
 if(t==tz){float win=sdbox(p.xy-float2(0.,1.95),float2(3.9,1.45),.7);
  if(win<0.){c=space(ro,rd);float strut=min(abs(abs(p.x)-1.5),abs(p.y-3.0));if(strut<.05)c=float3(.05,.06,.08)+.06*seam(strut-.045,.012);open_view=true;}
  else{c=float3(.0017,.0022,.0042)*(.8+.4*vnoise(p.xy*40.)*.3);c+=((float3).006)*seam(frac(p.x*.8)-.5,.02);
   c+=float3(.3,.75,1.)*(seam(win-.07,.025)*.5+exp(-win*9.)*.07);
   float2 g=floor(p.xy*7.);if(abs(p.x)>4.25&&p.y>.9&&p.y<2.2&&h2(g)>.82){float on=step(.4,h1(h2(g)*90.+floor(time*(.6+h2(g+3.)))));c+=(h2(g+5.)>.5?float3(1.,.55,.15):float3(.2,1.,.7))*smoothstep(.3,.15,length(frac(p.xy*7.)-.5))*(.1+on*.6);}}}
 else if(t==ty&&rd.y<0.){float2 g=abs(frac(p.xz*.9)-.5);c=float3(.0011,.0015,.003)*(.85+.3*vnoise(p.xz*3.))+((float3).009)*seam(.5-max(g.x,g.y),.012);
  c+=float3(.035,.09,.2)*exp(-(6.-p.z)*.6)*smoothstep(4.6,2.,abs(p.x))*(.7+.3*vnoise(p.xz*float2(9.,.6)));
  c+=float3(.2,.7,1.)*(seam(abs(p.x)-2.6,.018)*.45+exp(-abs(abs(p.x)-2.6)*16.)*.08);}
 else if(t==ty){float2 g=abs(frac(p.xz*float2(.45,.6))-.5);c=float3(.0008,.001,.002);c+=float3(.09,.13,.22)*smoothstep(.06,.04,g.x)*step(g.y,.32)*step(abs(abs(p.x)-2.2),.6);}
 else{float2 w=float2(p.z,p.y);float rib=abs(frac(p.z*.55)-.5);c=float3(.0016,.0021,.004)*(.6+.9*smoothstep(.12,.5,rib));
  c+=float3(.3,.75,1.)*(seam(p.y-.35,.018)*.45+exp(-abs(p.y-.35)*12.)*.07)*step(.12,rib);c+=float3(.5,.28,.08)*seam(rib-.04,.012)*step(2.6,p.y)*step(p.y,3.2);
  c+=((float3).006)*seam(frac(w.y*1.6)-.5,.03);}
 // the room falls into shadow; the view through the window does not
 return c*(open_view?1.15:1.-.55*smoothstep(2.5,8.,length(p.xz)));}

float chipH(float2 g){if(abs(g.x)<2.&&g.y<6.)return 0.;float r=h2(g);return r>.74?.3+3.2*pow(h2(g+7.),3.):0.;}
float3 board(float2 p,float dist){
 float3 c=float3(.002,.018,.022)+float3(0.,.012,.015)*vnoise(p*9.);
 float fade=exp(-dist*.035);
 [loop] for(int k=0;k<2;k++){float2 q=k==0?p:p.yx;float lane=floor(q.x*3.);float r=h1(lane*13.7+float(k)*71.);
  if(r>.45){float d=frac(q.x*3.)-.5;float seg=floor(q.y*.5+r*9.);if(h2(float2(lane,seg))>.3){
    float w=.07+min(dist*.004,.12);float tr=seam(d,w);c+=float3(0.,.16,.13)*tr*fade;
    float ph=frac(q.y*.16-time*(.25+r*.5)*(r>.72?1.:-1.)+r*7.);float pulse=pow(ph,14.);
    c+=(r>.85?float3(1.,.65,.2):float3(.2,1.,.85))*pulse*(tr+exp(-abs(d)*9.)*.35)*fade*1.5;
    float end=abs(frac(q.y*.5+r*9.)-.02);c+=float3(.5,.45,.2)*smoothstep(.2,.14,length(float2(d,end*6.)))*fade;}}}
 return c;}
float3 computer(float3 ro,float3 rd){
 float3 sky=lerp(float3(.004,.045,.06),float3(.001,.003,.012),smoothstep(0.,.3,rd.y));
 sky+=float3(.04,.3,.3)*exp(-abs(rd.y)*26.);
 float t=.05,hit=0.;float2 cell=((float2)0.);float3 p=ro;
 [loop] for(int i=0;i<110;i++){p=ro+rd*t;float2 g=floor(p.xz/1.6);float2 f=p.xz-(g+.5)*1.6;float H=chipH(g);
  float d=p.y;if(H>0.){float3 q=abs(float3(f.x,p.y-H*.5,f.y))-float3(.55,H*.5,.55);float b=length(max(q,0.))+min(max(q.x,max(q.y,q.z)),0.);if(b<d){d=b;cell=g;hit=1.;}else hit=0.;}else hit=0.;
  if(d<.002*t)break;float tx=((g.x+step(0.,rd.x))*1.6-p.x)/rd.x,tz=((g.y+step(0.,rd.z))*1.6-p.z)/rd.z;t+=min(d,min(tx,tz)+.004);if(t>45.)break;}
 if(t>45.||(rd.y>0.&&p.y>3.6))return sky;
 float3 c;if(hit>.5){float H=chipH(cell);float2 f=p.xz-(cell+.5)*1.6;c=float3(.012,.02,.028);
   float top=step(H-.02,p.y);float side=max(abs(f.x),abs(f.y));
   c+=top*(float3(.02,.06,.07)+float3(.1,.8,.7)*seam(side-.45,.025)+float3(.05,.2,.2)*step(.6,vnoise(floor(f*14.)+cell))*step(side,.34));
   c+=(1.-top)*float3(.1,.8,.7)*(seam(p.y-H+.06,.022)+.25*seam(frac((f.x+f.y)*5.)-.5,.08)*step(p.y,.14));
   c+=(1.-top)*float3(.02,.11,.13)*(1.-p.y/H);float u=abs(f.x)>abs(f.y)?f.y:f.x;float2 w=floor(float2(u*9.,p.y*9.));float on=step(.86,h2(w+cell*7.))*step(.2,p.y)*step(p.y,H-.18)*step(abs(u),.45);c+=(1.-top)*on*lerp(float3(.15,.9,.85),float3(1.,.6,.2),step(.8,h2(cell)))*(.35+.3*sin(time*2.+h2(w)*40.))*smoothstep(.45,.2,length(frac(float2(u*9.,p.y*9.))-.5));c+=(1.-top)*float3(.1,.7,.65)*seam(.55-abs(u),.03)*.7;}
 else c=board(p.xz,t);
 return lerp(sky,c,exp(-t*.075)*(1.-smoothstep(30.,44.,t)));}

float glyph(float2 f,float seed){float2 g=floor((f-float2(.12,.08))/float2(.76,.84)*float2(5.,7.));if(g.x<0.||g.x>4.||g.y<0.||g.y>6.)return 0.;
 float stroke=step(.55,h2(g+seed));float bar=step(.8,h1(seed+g.y*3.1))+step(.75,h1(seed*1.7+g.x*5.3));return clamp(stroke*.6+bar,0.,1.);}
float3 rain(float u,float v,float dist,float layer){
 float s=.2;float2 q=float2(u,v)/s;float2 g=floor(q),f=frac(q);float r=h1(g.x*91.7+layer);
 float speed=3.+7.*h1(r*31.),period=16.+34.*h1(r*57.);
 float d=glmod(g.y+floor(time*speed)+r*200.,period);
 float trail=exp(-d*.14)*step(d,26.);float head=step(d,.5);
 float seed=h2(g+floor(time*(.3+2.5*h2(g))+h2(g.yx)*9.))*100.;
 float sharp=glyph(f,seed),flat_=.32;float a=lerp(sharp,flat_,smoothstep(9.,22.,dist));
 float3 c=float3(.05,.95,.3)*trail*a+float3(.75,1.,.85)*head*a*1.3;
 c+=float3(0.,.25,.08)*(trail*.18+head*.35);
 return c;}
float3 codefall(float3 ro,float3 rd){
 float D=7.,R=3.,t=1e5,v=0.;
 if(rd.y<0.){float tf=-ro.y/rd.y;if((ro+rd*tf).z<D-R){t=tf;v=(ro+rd*tf).z;}}
 if(t>9e4){float2 o=float2(ro.z-(D-R),ro.y-R),d=float2(rd.z,rd.y);float a=dot(d,d),b=dot(o,d),k=b*b-a*(dot(o,o)-R*R);
  if(k>0.){float tc=(-b+sqrt(k))/a;float2 h=o+d*tc;if(tc>0.&&h.x>=0.&&h.y<=0.){t=tc;v=D-R+R*atan2(h.x,-h.y);}}}
 if(t>9e4&&rd.z>0.){float tw=(D-ro.z)/rd.z;float3 p=ro+rd*tw;if(p.y>=R){t=tw;v=D-R+R*1.5707963+p.y-R;}}
 if(t>9e4)return float3(0.,.01,.004);
 float3 p=ro+rd*t;float3 c=rain(p.x,v,t,0.)+rain(p.x*1.9+40.,v*1.9,t*1.9,5.)*.25;
 c+=float3(0.,.035,.015)+float3(0.,.12,.05)*exp(-pow((v-5.2)*.7,2.))*.6;
 return c*exp(-max(t-5.,0.)*.055)*(1.-smoothstep(6.,13.,abs(p.x))*.8);}

float4 main(PSInput IN) : SV_Target
{
    float2 uv = (IN.vary_fragcoord - 0.5) * float2(view_param.w, 1.0);
    float3 rd = normalize(float3(uv, view_param.z));
    float cp = cos(view_param.y), sp = sin(view_param.y), cy = cos(view_param.x), sy = sin(view_param.x);
    rd = float3(rd.x, cp * rd.y + sp * rd.z, -sp * rd.y + cp * rd.z);
    rd = float3(cy * rd.x + sy * rd.z, rd.y, -sy * rd.x + cy * rd.z);
    rd += (float3)1e-5;     // no component is exactly zero

    float3 ro = float3(0.0, 1.35, 2.6) - float3(sy * cp, sp, cy * cp) * 3.2;
    ro.y = max(ro.y, 0.35);

    int scene = (int)scene_param.y;
    float3 c;
    [branch] if (scene == 0)      { c = station(ro, rd); }
    else if (scene == 1)          { c = computer(ro, rd); }
    else                          { c = codefall(ro, rd); }

    c *= 1.0 - 0.22 * dot(uv, uv);
    c = saturate(c / (1.0 + c * 0.18));
    return float4(pow(c, (float3)(scene == 2 ? 0.727 : 0.4545)), 0.0);
}

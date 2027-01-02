"""Runs the built routine against the real 1.007 code in an emulator: patched call sites, argument order, slots, pads."""
import re,struct,sys
from unicorn import *
from unicorn.x86_const import *
BASE=0x400000
e=open(sys.argv[1],'rb').read(); blob=open('blob.bin','rb').read()
h=open('blob_bin.h').read(); STEP=int(re.search(r'BLOB_STEP (0x[0-9a-f]+)',h)[1],16); GP=int(re.search(r'BLOB_GETPAD (0x[0-9a-f]+)',h)[1],16)
mu=Uc(UC_ARCH_X86,UC_MODE_64); mu.ctl_set_cpu_model(UC_CPU_X86_HASWELL)
mu.mem_map(BASE,0x3800000)
phoff,=struct.unpack_from('<Q',e,32); n,=struct.unpack_from('<H',e,56)
for i in range(n):
    t,f,off,va,pa,fs,ms,al=struct.unpack_from('<IIQQQQQQ',e,phoff+56*i)
    if t==1 and f: mu.mem_write(BASE+va,e[off:off+fs])
H=0x10000000; mu.mem_map(H,0x1000000); K=0x20000000; mu.mem_map(K,0x200000)
heap=[H]
def al(n):
    a=heap[0]; heap[0]+=(n+0x1f)&~15; return a
q=lambda a,v:mu.mem_write(a,struct.pack('<Q',v&(1<<64)-1)); d=lambda a,v:mu.mem_write(a,struct.pack('<I',v&0xffffffff))
Q=lambda a:struct.unpack('<Q',mu.mem_read(a,8))[0]; D=lambda a:struct.unpack('<i',mu.mem_read(a,4))[0]
ST=BASE+0x3371800
mu.mem_write(ST,struct.pack('<I',0x32504f43)); d(ST+56,-1); mu.mem_write(ST+160,struct.pack('<ff',1/60,1.0))
mu.mem_write(BASE+0x1e78500,blob)
def rel(rva,to): mu.mem_write(BASE+rva,b'\xe8'+struct.pack('<i',to-rva-5))
assert mu.mem_read(BASE+0x34e900,6)==b'\x41\xb8\x02\0\0\0'
mu.mem_write(BASE+0x34e902,b'\x01'); rel(0x3a9306,GP); rel(0x3ac551,GP); rel(0x7a5c62,STEP)
VIEW=int(re.search(r'BLOB_VIEW (0x[0-9a-f]+)',h)[1],16); BLIT=int(re.search(r'BLOB_BLIT (0x[0-9a-f]+)',h)[1],16)
for a,b in ((0xb0ed36,'e885ef0e00'),(0x9ee933,'e8d85bf2ff')): assert mu.mem_read(BASE+a,5)==bytes.fromhex(b)
rel(0xb0ed36,VIEW); rel(0x9ee933,BLIT)
SITES=dict(LOD=(0xa0de25,'e8c6680a00'),SKIN=(0xa0de3e,'e99de00900'),NEAR1=(0xab4914,'c5f828b550ffffff'),NEAR2=(0xab4a03,'c4e271b9d9'))
for k_,(a,b) in SITES.items():
    b=bytes.fromhex(b); assert mu.mem_read(BASE+a,len(b))==b; to=int(re.search('BLOB_'+k_+' (0x[0-9a-f]+)',h)[1],16)
    mu.mem_write(BASE+a,(b'\xe9' if b[0]==0xe9 else b'\xe8')+struct.pack('<i',to-a-5)+b'\x90'*(len(b)-5))
# execute-only code: any data read of the code pages is an error
bad=[]
mu.hook_add(UC_HOOK_MEM_READ,lambda u,a,ad,sz,v,x: bad.append((hex(ad-BASE),hex(u.reg_read(UC_X86_REG_RIP)-BASE))),begin=BASE,end=BASE+0x1e7bfff)
mu.hook_add(UC_HOOK_MEM_WRITE,lambda u,a,ad,sz,v,x: (_ for _ in ()).throw(SystemExit('write to read-only %x'%(ad-BASE))) ,begin=BASE,end=BASE+0x26dbfff)
calls=[]; R={}
def stub(rva,name,fn): R[BASE+rva]=(name,fn)
def code(u,a,s,x):
    if a in R:
        name,fn=R[a]; r=[u.reg_read(g) for g in (UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_RCX,UC_X86_REG_R8)]
        sp=u.reg_read(UC_X86_REG_RSP); assert sp%16==8,('stack',name,hex(sp))
        calls.append((name,r)); v=fn(*r)
        # a real call may destroy every scratch register
        for g in (UC_X86_REG_RSI,UC_X86_REG_RDI,UC_X86_REG_RCX,UC_X86_REG_R8,UC_X86_REG_R9,UC_X86_REG_R10,UC_X86_REG_R11): u.reg_write(g,0xdeadbeef)
        u.reg_write(UC_X86_REG_XMM0,int.from_bytes(b'\xcc'*16,'little'))
        if isinstance(v,tuple): u.reg_write(UC_X86_REG_RDX,v[1]); v=v[0]
        u.reg_write(UC_X86_REG_RAX,(v or 0)&(1<<64)-1); u.reg_write(UC_X86_REG_RIP,Q(sp)); u.reg_write(UC_X86_REG_RSP,sp+8)
mu.hook_add(UC_HOOK_CODE,code)
# the emulator does not fault on misaligned 16-byte operands, the console does (crash of test 4)
import capstone; from capstone import x86 as cx
cs=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64); cs.detail=True; mis=set(); sse={}
for i in cs.disasm(blob,BASE+0x1e78500):
    for o in i.operands:
        if o.type==cx.X86_OP_MEM and o.size==16 and not re.match('movup|movdqu|lddqu',i.mnemonic): sse[i.address]=(i,o.mem)
def aligned(u,a,s,x):
    if a not in sse: return
    i,m=sse[a]; rg=lambda r:0 if not r else a+i.size if r==cx.X86_REG_RIP else u.reg_read(globals()['UC_X86_REG_'+i.reg_name(r).upper()])
    if (rg(m.base)+rg(m.index)*m.scale+m.disp)&15: mis.add((hex(a-BASE),i.mnemonic+' '+i.op_str))
mu.hook_add(UC_HOOK_CODE,aligned,begin=BASE+0x1e78500,end=BASE+0x1e7c000)
# fake world
man=al(0x400); gm=al(0x100); pm=al(0x80); eng=al(0x210); step=al(0x100); mp=al(0x200)
lst=al(0x400); vec=al(0x100); slots=al(0x2130)+0x10; used=al(16); npc=al(0x80); lgd=al(0x6a0); lgd2=al(0)
q(BASE+0x27cf378,man); q(BASE+0x27e6948,gm); q(BASE+0x28311a8,pm); q(BASE+0x2f6fb28,eng); q(BASE+0x2e96290,0x1234)
q(man+0x18,lst); d(man+0x20,64); d(man+0x24,50); q(man+0x220,vec); q(man+0x228,vec); q(man+0x230,vec+0x80)
q(gm+0x10,lgd); q(gm+0x18,slots); q(gm+0x20,used); q(gm+0x28,npc); d(lgd+0x10,0)
for i in range(5): d(slots+0x6a0*i+0x10,-1)
mu.mem_write(lgd+0x98,'Test'.encode('utf-16le')); mu.mem_write(lgd+0xba,b'\1'); d(lgd+0x14,777)
for i in range(4): q(pm+0x18+8*i,0x9000+i)
q(step+0x70,mp); q(mp+0xe8,0xE8E8); q(mp+0xf0,0xF0F0)
def chr_(hp):
    c=al(0xb90); k=al(0x3b0); m=al(0x3e0); vt=al(0x600); q(c,vt); q(vt+0x68,K); q(c+0x38,k); q(c+0x40,m)
    for i,o in enumerate(range(0x710,0x72c,4)): d(c+o,hp+i if hp else 0)
    return c
p1=chr_(500); q(man+0x258,p1); q(vec,p1); q(man+0x228,vec+8); pos=struct.pack('<ffff',10,20,30,0)
new=[]
def create(m,s,no,ty,ses):
    assert m==man and ty==1 and ses==0
    txt=bytes(mu.mem_read(s+8,12)).decode('utf-16le'); ln,cap=Q(s+0x18),Q(s+0x20); assert (txt,ln,cap)==('c0000\0',5,7),(txt,ln,cap)
    c=chr_(0); q(Q(man+0x228),c); q(man+0x228,Q(man+0x228)+8); new.append((c,no&0xffffffff)); return c
def remove(m,c): q(man+0x228,vec+8)
ids=[0x10000001,0x10000002,0xffffffff,0xffffffff]; logged=[False]
def ulist(p):
    for i in range(4): d(p+4*i,ids[i] if (i!=1 or logged[0]) else -1)
    return 0
dev=al(0x388)
def padctor(p,t,*a): assert t&0xffffffff==1; q(p+8,dev)
placed=[]
stub(0x1e73dc0,'initial',lambda p,*a:(d(p,ids[0]),0)[1]); stub(0x1e75e90,'list',lambda p,*a:ulist(p))
stub(0x80a330,'ealloc',lambda n,*a:al(n)); stub(0xb92cb0,'engpad',lambda o,i,*a:d(o,i)); stub(0x111b0f0,'alloc',lambda n,hp,*a:(al(n) if hp==0x1234 else 1/0))
stub(0x6994d0,'padctor',padctor); stub(0x122e1a0,'acquire',lambda v,*a:0); stub(0x699ab0,'map',lambda *a:0); stub(0x699980,'padupd',lambda *a:0)
stub(0x34e7f0,'create',create); stub(0x34d260,'remove',lambda m,c,*a:remove(m,c)); stub(K-BASE,'vt68',lambda *a:0)
stub(0x329b90,'place',lambda c,p,r,*a:placed.append((c,struct.unpack('<ffff',mu.mem_read(p,16)),struct.unpack('<ffff',mu.mem_read(r,16)))))
stub(0x384260,'pos',lambda k,*a:struct.unpack('<QQ',pos)); stub(0x747210,'world',lambda *a:0x7777); stub(0x643a70,'session',lambda s,*a:(0 if s==0x5E55 else 1/0))
stub(0x431830,'chrtype',lambda *a:0); stub(0x4318a0,'getequip',lambda inv,i,*a:1000+(i&0xff)); stub(0x4316c0,'setequip',lambda *a:0); stub(0x4361d0,'getfx',lambda *a:55); stub(0x436180,'setfx',lambda *a:0)
stub(0x11a3380,'strheap',lambda *a:K+0x1000); stub(0x111a4c0,'compat',lambda *a:1); q(BASE+0x32f95a0,K+0x1000); q(K+0x1000,K+0x1100); q(K+0x1120,K+0x10); stub(K+0x10-BASE,'strheapq',lambda *a:0)
stub(0x1e73d80,'wcslen',lambda p,*a:5)
def mc(a,b,n,*x): mu.mem_write(a,bytes(mu.mem_read(b,n))); return a
stub(0x1e73d00,'memcpy',mc)
# these three use AVX, which the emulator lacks: same effect, arguments checked
def pack(a,b,*x): assert a==lgd; mu.mem_write(b,struct.pack('<45I',*range(100,145))); return 1
def unpack(g,b,*x):
    v=struct.unpack('<45I',mu.mem_read(b,180)); assert g==slots and v==(2,)+tuple(range(101,145)); d(g+0x10,v[0]); return 1
def wstr(o,t,*x):
    z=bytes(mu.mem_read(t,12)); assert z.decode('utf-16le')=='c0000\0'; q(o,K+0x1000); mu.mem_write(o+8,z); q(o+0x18,5); q(o+0x20,7); return o
stub(0x455890,'pack',pack); stub(0x455ac0,'unpack',unpack); stub(0x2913d0,'wstr',wstr)
SP=K+0x180000
saved=(UC_X86_REG_RBX,UC_X86_REG_RBP,UC_X86_REG_R12,UC_X86_REG_R13,UC_X86_REG_R14,UC_X86_REG_R15)
def frame():
    calls.clear(); mu.reg_write(UC_X86_REG_RSP,SP)
    for i,g in enumerate(saved): mu.reg_write(g,0x1000+i)
    mu.reg_write(UC_X86_REG_RBX,step); mu.reg_write(UC_X86_REG_RDI,0x5E55)
    mu.emu_start(BASE+0x7a5c62,BASE+0x7a5c67,count=200000)
    assert mu.reg_read(UC_X86_REG_RIP)==BASE+0x7a5c67 and mu.reg_read(UC_X86_REG_RSP)==SP
    assert [mu.reg_read(g) for g in saved]==[step]+[0x1000+i for i in range(1,6)]
    assert calls[-1][0]=='session'
    return [c[0] for c in calls]
def st(name): return D(ST+{'stage':8,'error':12,'slot':56,'spawns':72,'removes':76,'lost':80,'fix':100}[name])
import unicorn
def t(msg,ok):
    print('ok  ' if ok else 'FAIL',msg); assert ok
for _ in range(240): r=frame()
t('no second user: nothing made',Q(eng+0x1b0)==0 and Q(ST+40)==0)
logged[0]=True
for _ in range(121): r=frame()
ep=Q(eng+0x1b0); t('user signing in later gets a pad',ep and D(ep)==ids[1] and Q(ST+40)!=0)
t('second pad is engine pad 1',mu.mem_read(dev+0x310,1)[0]==1)
d(ep+8,0x4000); frame(); t('other buttons do nothing',not new)
d(ep+8,0x100000); r=frame(); print('   ',r)
t('touchpad makes one character',len(new)==1 and st('error')==0 and st('spawns')==1)
c,no=new[0]; gd=slots
t('slot 0 used, number 2, white phantom, own name',used and mu.mem_read(used,1)[0]==1 and no==2 and D(gd+0x10)==2 and D(gd+0x94)==1 and bytes(mu.mem_read(gd+0x98,8)).decode('utf-16le')=='Test' and D(gd+0x14)==777)
t('equipment copied in order',mu.mem_read(gd+0xba,1)[0]==1 and True)
t('placed on player 1',placed[-1]==(c,(10,20,30,1),(0,0,0,0)))
t('health, stamina copied',[D(c+o) for o in (0x710,0x718,0x728)]==[500,502,506])
frame(); t('held button does not repeat',len(new)==1)
d(c+0x710,0); frame(); t('a zero health just after joining is repaired',D(c+0x710)==500)
# pads seen by the two characters, through the real patched call sites
q(pm+8,0xAAAA)
def pad_for(site,m):
    mu.reg_write(UC_X86_REG_RSP,SP); mu.reg_write(UC_X86_REG_RBX,m); mu.reg_write(UC_X86_REG_RDI,0)
    mu.emu_start(BASE+site,BASE+site+5); return mu.reg_read(UC_X86_REG_RAX)
p2m=Q(c+0x40); p1m=Q(p1+0x40)
t('player 1 keeps pad 0',pad_for(0x3a9306,p1m)==0xAAAA and pad_for(0x3ac551,p1m)==0xAAAA)
t('player 2 gets the new pad',pad_for(0x3a9306,p2m)==Q(ST+40)==pad_for(0x3ac551,p2m))
d(ep+8,0); frame(); d(ep+8,0x100000); k=len(placed); frame(); t('touchpad again brings player 2 back',len(placed)==k+1 and len(new)==1)
d(ep+8,0); frame(); d(ep+8,0x100400); frame(); t('L1 + touchpad leaves and frees the slot',st('removes')==1 and mu.mem_read(used,1)[0]==0 and D(gd+0x10)==-1 and Q(ST+24)==0)
t('no character 2: every pad request is pad 0',pad_for(0x3a9306,p2m)==0xAAAA)
d(ep+8,0); frame(); d(ep+8,0x100000); frame(); t('can join again',len(new)==2)
q(man+0x228,vec); q(man+0x258,0); d(ep+8,0); frame(); t('area change: player 2 forgotten, slot freed',st('lost')==1 and Q(ST+24)==0 and mu.mem_read(used,1)[0]==0)
d(ep+8,0x100000); frame(); t('no player 1: touchpad ignored',len(new)==2)
# ---- split screen ----
import math
F=lambda a,n=1:struct.unpack('<%df'%n,mu.mem_read(a,4*n)); fw=lambda a,*v:mu.mem_write(a,struct.pack('<%df'%len(v),*v))
src=open('state.h').read(); ks=re.search(r'enum \{ (K_ZERO.*?) \}',src)[1].replace(' ','').split(',')
kv=dict(K_ONE=1,K_PI=math.pi,K_TWOPI=2*math.pi,K_YAWSPD=2.8,K_PITSPD=1.8,K_PITMIN=-.7,K_PITMAX=1.2,K_HEIGHT=1.5,K_FLOOR=.3,K_TWO=2,K_HALF=.5,K_PIT0=.22,K_DIST0=4,K_EASE=.12,K_NEAR=.35)
import subprocess,os,tempfile
fields='runs dm_free run_best run_at sr1 sr2 sr_error sr_step sr_uses split_on full_width hctx hsr half_step half_error half_taa half_w half_need half_sr_error cam_hit cam_frac cam_least casts cast_hits cast_age vstage verror vframes blits own_history ctx1 ctx2 cam_ready ar_need cam_yaw cam_pitch match det cam_pos k lod_cam relief_job relief_off relief_n relief_step scene_skip hits_taken hits_given hits_friend first_read still'.split()
td=tempfile.mkdtemp(); open(td+'/o.c','w').write('#include <stddef.h>\n#include <stdio.h>\n#include "%s/state.h"\nint main(){%s}'%(os.getcwd(),''.join('printf("%%zu ",offsetof(struct state,%s));'%f for f in fields)))
subprocess.check_call(['gcc',td+'/o.c','-o',td+'/o']); O=dict(zip(fields,map(int,subprocess.check_output([td+'/o']).split())))
V=lambda f:ST+O[f]
for i,k in enumerate(ks): fw(V('k')+4*i,kv.get(k,0))
d(V('split_on'),1); d(V('full_width'),1)
W=0x30000000; mu.mem_map(W,0xa20000); q(W+0xa15608,0x5057); fr=al(0x200); sc=al(0x200); c1=al(0x258); q(W+0xa190f0,c1)
dis=al(0x100); mgr=al(0x100); ar=al(0x100); q(BASE+0x2f0a988,dis); q(BASE+0x2f0acf8,mgr); q(mgr+0xa8,ar)
AB=0x900000000; q(ar+0x88,AB); q(ar+0x90,900<<20); q(ar+0xa8,500<<20); q(ar+0xb0,900<<20); d(dis+0xa8,3)
def mkset(addr):
    s_=al(0x408)
    for i in range(20):
        x=al(0x100); a=(addr+i*0x10000)>>8; d(x+0xbc,a&0xffffffff); d(x+0xc0,0x5500|(a>>32)); q(s_+0x270+8*i,x)
    return s_
q(dis+0xc0,mkset(AB)); q(c1+0x248,mkset(AB+(300<<20))); q(dis+0xb8,0xB8); q(dis+0xc8,0xC8); q(dis+0xd0,0xD0)
log=[]; v2s=[]
def rfl(i): return struct.unpack('<f',struct.pack('<Q',mu.reg_read((UC_X86_REG_XMM0,UC_X86_REG_XMM1)[i])&(1<<64)-1)[:4])[0]
FR={}
def math1(rva,fn):
    def g(*a): FR['v']=fn()
    stub(rva,'math',g)
math1(0x1e74aa0,lambda:math.sin(rfl(0))); math1(0x1e75bd0,lambda:math.cos(rfl(0))); math1(0x1e73cb0,lambda:math.atan2(rfl(0),rfl(1)))
def after(u,a,s_,x):
    if 'v' in FR: u.reg_write(UC_X86_REG_XMM0,int.from_bytes(struct.pack('<f',FR.pop('v')),'little'))
mu.hook_add(UC_HOOK_CODE,after)
stub(0xbfdcc0,'post',lambda p,v,a,b,*x:(log.append(('post',p,v,a&0xff,b&0xff)),0)[1])
def addv(f,s_,c,n,*x):
    assert (f,s_)==(fr,sc) and c and c==(Q(V('ctx2')) if D(V('full_width')) or D(V('half_error')) else Q(V('hctx')+8)) and bytes(mu.mem_read(Q(n),11))==b'MainCamera\0' and Q(n+8)==10 and Q(n+16)==Q(n+24)==0
    v=al(0x1120); q(v+0x30,c); q(v+0x28,s_); v2s.append(v); return v
stub(0xa4f230,'addview',addv); stub(0x7f4b90,'namefree',lambda *a:0)
stub(0xa4f840,'ctxctor',lambda c,*a:(q(c+0xe8,al(0x220)),q(c+0xf0,al(0x60)),0)[2]); stub(0x91abd0,'rtset',lambda c,*a:0)
for a,n in ((0x91b930,'shared'),(0x91b680,'history'),(0x91b640,'disp'),(0x91b630,'back')): stub(a,n,(lambda n:lambda r,s_,*x:(log.append((n,r,s_)),0)[1])(n))
stub(0x90ab90,'cfg',lambda dd,c,*x:mu.mem_write(c,struct.pack('<11IB',0x80ffffff,2560,1440,3840,2160,3840,2160,0x400,0x400,1,2,1)) and 0)
q(c1+0xf0,al(0x60)); hs=[]; HN=[100<<20,0]
def histnew(m,c,*x):
    assert m==mgr; z=struct.unpack('<11IB',mu.mem_read(c,45)); hs.append(('h',z)); q(ar+0xa8,Q(ar+0xa8)+(HN[0] if z[1]!=2560 else 0)); return 0x4157+len(hs)
def sharednew(m,c,*x): assert m==mgr; hs.append(('s',struct.unpack('<11IB',mu.mem_read(c,45)))); return 0x5A5A
stub(0x91d090,'histnew',histnew); stub(0x91d370,'sharednew',sharednew)
P2=[5.,20.,-3.]
stub(0x32a0e0,'chrworld',lambda m,c,*x:fw(m,1,0,0,P2[0],0,1,0,P2[1],0,0,1,P2[2]))
sticks=[0.,0.]; stub(0x699b10,'stick',lambda p,a,b,*x:struct.unpack('<Q',struct.pack('<ff',*sticks))[0] if (a&0xff,b&0xff)==(0x12,0x13) else 1/0)
def view(yaw,pitch,pos_,rowmajor=True):
    """player 1's view as the engine would hold it, for a game-side direction"""
    v=al(0x1120); q(v+0x30,c1); M=F(BASE+0x2727fcc,9); E=lambda g:[sum(g[j]*M[3*i+j] for j in range(3)) for i in range(3)]
    f=[math.sin(yaw)*math.cos(pitch),-math.sin(pitch),math.cos(yaw)*math.cos(pitch)]; up=[math.sin(yaw)*math.sin(pitch),math.cos(pitch),math.cos(yaw)*math.sin(pitch)]
    b=[-x for x in E(f)]; u=E(up); r=[u[1]*b[2]-u[2]*b[1],u[2]*b[0]-u[0]*b[2],u[0]*b[1]-u[1]*b[0]]
    fw(v+0x48,*r,*u,*b,*E(pos_)); pr=[0.]*16; pr[0]=1.0; pr[5]=1.78; pr[10]=.001; pr[11 if rowmajor else 14]=-1.; pr[14 if rowmajor else 11]=.5
    fw(v+0x78,*pr); mu.mem_write(v+0xb8,struct.pack('<fff',45,.5,1400)); return v
def draw(v):
    mu.reg_write(UC_X86_REG_RSP,SP); mu.reg_write(UC_X86_REG_RBX,W); mu.reg_write(UC_X86_REG_R14,v); q(W+0xa19120,fr); q(W+0xa19128,sc)
    for g,x in ((UC_X86_REG_RDI,0x5057),(UC_X86_REG_RSI,v),(UC_X86_REG_RDX,0),(UC_X86_REG_RCX,6)): mu.reg_write(g,x)
    log.clear(); n=len(v2s); mu.emu_start(BASE+0xb0ed36,BASE+0xb0ed3b,count=20000000); assert mu.reg_read(UC_X86_REG_RSP)==SP and mu.reg_read(UC_X86_REG_RIP)==BASE+0xb0ed3b
    assert log[0]==('post',0x5057,v,0,6) or log[-1]==('post',0x5057,v,0,6); return v2s[-1] if len(v2s)>n else 0
def project(v,g):
    M=F(BASE+0x2727fcc,9); e_=[sum(g[j]*M[3*i+j] for j in range(3)) for i in range(3)]; p=F(v+0x6c,3); dd=[e_[i]-p[i] for i in range(3)]; R_=F(v+0x48,9)
    c=[sum(dd[j]*R_[3*i+j] for j in range(3)) for i in range(3)]+[1.]; pr=F(v+0x78,16)
    if abs(pr[11])>.5: o=[sum(c[i]*pr[4*i+j] for i in range(4)) for j in range(4)]
    else: o=[sum(c[i]*pr[4*j+i] for i in range(4)) for j in range(4)]
    return o[0]/o[3],o[1]/o[3],o[3]
near=lambda a,b,e_=2e-3:all(abs(x-y)<e_ for x,y in zip(a,b))
t('no player 2: the picture is left alone',draw(view(0,0,[0,0,0]))==0 and D(V('vframes'))==0)
q(man+0x258,p1); d(p1+0x710,500); d(ep+8,0); frame(); d(ep+8,0x100000); frame(); d(ep+8,0); fw(Q(p1+0x40)+0x64,.8-math.pi)
for name_,mat in (('same axes',(1,0,0,0,1,0,0,0,1)),('the game\'s axes at run time',(-1,0,0,0,1,0,0,0,1)),('mirrored axes',(1,0,0,0,1,0,0,0,-1)),('swapped axes',(0,0,1,0,1,0,1,0,0))):
    fw(BASE+0x2727fcc,*mat); d(V('cam_ready'),0)
    for rm in (True,False):
        v=view(.8,.1,[1,21,2],rm); v2=draw(v); h_=[5,21.5,-3]
        x,y,w=project(v2,h_); R_=F(v2+0x48,9); R1=F(v+0x48,9); det=lambda r:sum(r[i]*(r[3+(i+1)%3]*r[6+(i+2)%3]-r[3+(i+2)%3]*r[6+(i+1)%3]) for i in range(3))
        ok=v2 and near((x,y),(0,0)) and abs(w-4)<1e-2 and all(abs(sum(R_[3*i+k]*R_[3*j+k] for k in range(3))-(i==j))<1e-3 for i in range(3) for j in range(3)) and det(R_)*det(R1)>0
        t('%s, %s: player 2 is in the middle of its view, 4 m away, not mirrored'%(name_,'rows' if rm else 'columns'),ok)
        t('   direction agrees with player 1\'s (match %.3f)'%F(V('match'))[0],F(V('match'))[0]>.98 and near(F(V('cam_yaw')),(.8,)))
fw(BASE+0x2727fcc,1,0,0,0,1,0,0,0,1)
v=view(.8,.1,[1,21,2]); v2=draw(v)
t('mode 0: both views half as wide',near(F(v+0x78),(2,)) and near(F(v2+0x78),(2,)) and near(F(v2+0x8c),(1.78,)))
t('both go through the final draw; settings applied to both',D(v+0xd0)==4 and D(v2+0xd0)==4 and [l[2] for l in log if l[0]=='post']==[v,v2] and D(V('verror'))==0)
t('history: size measured (%d MB), own set when it fits'%(struct.unpack('<Q',mu.mem_read(V('ar_need'),8))[0]>>20),struct.unpack('<Q',mu.mem_read(V('ar_need'),8))[0]>>20==318 and D(V('own_history'))==1)
c2=Q(V('ctx2')); t('context 2 linked',Q(c2)==BASE+0x25ba060 and Q(c2+8)==Q(c2+0x238)!=0 and D(c2+0xcc)==3)
t('no forced history reset in a normal frame',mu.mem_read(v+0x3c2,1)[0]==0 and mu.mem_read(v2+0x3c2,1)[0]==0)
# walls: the game's camera step, then our own test
CA=int(re.search(r'BLOB_CAMERA (0x[0-9a-f]+)',h)[1],16); assert mu.mem_read(BASE+0x191e22,5)==bytes.fromhex('e809f3ffff'); rel(0x191e22,CA)
cw=al(0x300); ww=al(0x20); q(cw+0x10,ww); q(ww+8,0x777); fw(cw+0x70,.07); d(cw+0x78,0x28); seen=[]; wall=[1,.5]
def cast(w_,fl,a_,b_,at_,*x):
    sp=mu.reg_read(UC_X86_REG_RSP); seen.append((w_,fl&0xffffffff,F(a_,4),F(b_,4),rfl(0),D(sp+16)))
    if wall[0]: fw(Q(sp+8),wall[1])
    return 0xabcd00|wall[0]
stub(0xdf050,'cast',cast); stub(0x191130,'camfinish',lambda c_,*a:seen.append(('finish',c_)))
def camstep():
    seen.clear(); mu.reg_write(UC_X86_REG_RSP,SP)
    for i,g in enumerate(saved): mu.reg_write(g,0x1000+i)
    mu.reg_write(UC_X86_REG_RDI,cw); mu.emu_start(BASE+0x191e22,BASE+0x191e27,count=5000)
    assert mu.reg_read(UC_X86_REG_RIP)==BASE+0x191e27 and mu.reg_read(UC_X86_REG_RSP)==SP and [mu.reg_read(g) for g in saved]==[0x1000+i for i in range(6)]
eye=lambda:F(V('cam_pos'),3); dist=lambda:math.dist(eye(),(5,21.5,-3))
free=eye(); camstep()
t('wall test: after the game\'s own, from the head to the camera, its filter and size',seen[0]==('finish',cw) and seen[1][:2]==(ww,0x28) and near(seen[1][2],(5,21.5,-3,1)) and near([seen[1][2][i]+seen[1][3][i] for i in range(3)],free) and seen[1][3][3]==0 and near(seen[1][4:5],(.07,)) and seen[1][5]==1)
draw(view(.8,.1,[1,21,2])); t('a wall half way: camera at 2 m at once, same line (%.2f)'%dist(),near((dist(),),(2,)) and near(eye(),[(a+b)/2 for a,b in zip(free,(5,21.5,-3))]))
wall[1]=0.; camstep(); draw(view(.8,.1,[1,21,2])); t('wall at the head: never nearer than 35 cm',near((dist(),),(.35,)))
wall[1]=float('nan'); camstep(); draw(view(.8,.1,[1,21,2])); t('a bad answer does no harm',near((dist(),),(.35,)))
wall[0]=0; camstep(); ds=[]
for _ in range(60): draw(view(.8,.1,[1,21,2])); ds.append(dist())
t('wall gone: back out smoothly (%.2f %.2f ... %.2f)'%(ds[0],ds[1],ds[-1]),ds==sorted(ds) and ds[0]<.9 and near(ds[-1:],(4,),1e-2))
wall[:]=[1,.5]; camstep()
for _ in range(33): frame()
t('the game\'s camera step stopped: free again',near(F(V('cam_hit')),(1,)))
q(cw+0x10,0); camstep(); t('no world: no test',len(seen)==1); q(cw+0x10,ww)
d(V('cam_ready'),0); camstep(); t('no second view: no test',len(seen)==1); d(V('cam_ready'),1)
v=view(.8,.1,[1,21,2]); v2=draw(v)
# the final draw
vp=[]; stub(0x911e70,'viewport',lambda g,x,y,w,h_,*a:(vp.append((g,x&0xffffffff,y&0xffffffff,w&0xffffffff,h_&0xffffffff)),0)[1]); drawn=[]; stub(0x914510,'draw',lambda g,p,n,*a:(drawn.append((g,p&0xff,n&0xff)),0)[1])
G=al(0x200); d(G+0xb0,3840); d(G+0xb4,2160); rc=al(0x100)
def blit(v):
    q(rc+0x20,v); vp.clear(); drawn.clear(); mu.reg_write(UC_X86_REG_RSP,SP)
    for g,x in ((UC_X86_REG_RBX,G),(UC_X86_REG_R15,rc),(UC_X86_REG_RDI,G),(UC_X86_REG_RSI,6),(UC_X86_REG_RDX,4)): mu.reg_write(g,x)
    mu.emu_start(BASE+0x9ee933,BASE+0x9ee938,count=5000); assert drawn==[(G,6,4)] and mu.reg_read(UC_X86_REG_RSP)==SP; return vp[:]
ui=al(0x1120); q(ui+0x30,0x77); d(ui+0xd0,2)
t('left half, right half, menus full',blit(v)==[(G,0,0,1920,2160)] and blit(v2)==[(G,1920,0,3840,2160)] and blit(ui)==[])
# detail and skinning: one pass per picture, by the nearer camera
ran=[]; stub(0xab46f0,'lod',lambda m,r,s_,*a:(ran.append(('lod',m,r,s_)),0)[1]); stub(0xaabee0,'skin',lambda m,r,*a:(ran.append(('skin',m,r)),0)[1])
frm=al(0x40); lv=al(0x20); rx=al(0x140); cam2=al(0x200); rd2=al(0xde0); q(rd2+0xdc8,cam2); q(v2+0xe8,rd2); q(v+0x28,sc); q(rx+0x10,frm)
def views(*vs):
    for i,x in enumerate(vs): q(lv+8*i,x)
    q(frm+0x28,lv); q(frm+0x30,lv+8*len(vs))
def passes(x):
    ran.clear(); q(rx+0x20,x); q(BASE+0x2f662a8,0xAA)
    def go(site,sp,end):
        mu.reg_write(UC_X86_REG_RSP,sp)
        for g,y in ((UC_X86_REG_RDI,0xAA),(UC_X86_REG_RSI,rx),(UC_X86_REG_RDX,0xDD)): mu.reg_write(g,y)
        mu.emu_start(BASE+site,end,count=5000); assert mu.reg_read(UC_X86_REG_RIP)==end
    go(0xa0de25,SP,BASE+0xa0de2a); q(SP-8,K+0x40); go(0xa0de3e,SP-8,K+0x40); return [r_[0] for r_ in ran]
views(ui,v,v2)
t('first view: detail and skinning done, by both cameras',passes(v)==['lod','skin'] and ran==[('lod',0xAA,rx,0xDD),('skin',0xAA,rx)] and Q(V('lod_cam'))==cam2)
t('second view: both left out',passes(v2)==[] and Q(V('lod_cam'))==0)
t('menus: as in the game',passes(ui)==['lod','skin'] and Q(V('lod_cam'))==0)
views(ui,v); t('one view: as in the game',passes(v)==['lod','skin'] and Q(V('lod_cam'))==0)
# ground with relief: cut again for player 2's view, after the first cut is written down, and everything the game had put back
RJ=int(re.search(r'BLOB_RJOB (0x[0-9a-f]+)',h)[1],16); RE=int(re.search(r'BLOB_RELIEF (0x[0-9a-f]+)',h)[1],16)
for a_,b_,to_ in ((0xa1760f,'e8bcd8feff',RJ),(0xa0f24a,'e861c80100',RE)): assert mu.mem_read(BASE+a_,5)==bytes.fromhex(b_); rel(a_,to_)
te=al(0x300); rt=al(0x160); se=al(0xd90); ls=al(0x800); slot=al(0x10); mu.mem_write(te,bytes(i*7&255 for i in range(0x300))); mu.mem_write(rt,bytes(i*5&255 for i in range(0x160)))
q(rt,0x6C7C); q(rt+0x68,se); q(rt+0x80,ls); mu.mem_write(se+0x968,b'\1\1'); q(ls+0x768,0x5000); q(ls+0x770,0x5000+16*37); q(BASE+0x2ee6550,0x10B5); rl=[]; now=lambda:(bytes(mu.mem_read(te,0x300)),bytes(mu.mem_read(rt,0x160)))
def jobq(f_,r_,s_,c_,w_): rl.append(('queue',f_,r_,s_,c_&0xffffffff,w_)); q(s_,0x10B1D)
stub(0xa04ed0,'jobqueue',jobq); stub(0x8351b0,'jobwait',lambda *a:rl.append(('wait',)+a))
stub(0xa2b050,'rview',lambda t_,r_,v_,*a:(rl.append(('view',t_,r_,v_)),q(t_,v_),q(t_+8,1),q(t_+16,2),q(t_+0x90,3),q(t_+0x98,4),0)[-1])
stub(0xa00a70,'rconst',lambda r_,*a:(rl.append(('constants',r_)),q(r_+0xf0,0xF1F1),0)[-1])
stub(0xa2b620,'rcut',lambda t_,r_,g_,l_,o_:(rl.append(('cut',t_,r_,g_,l_,o_&0xffffffff)),[q(r_+x_,9) for x_ in (0xb0,0xc8,0xd0,0xf8)],d(r_+0x138,13),0)[-1]); stub(0xa2bab0,'rready',lambda t_,r_,*a:rl.append(('ready',t_,r_)))
def at(site,**rg):
    mu.reg_write(UC_X86_REG_RSP,SP)
    for i,g in enumerate(saved): mu.reg_write(g,0x1000+i)
    for k_,x_ in rg.items(): mu.reg_write(globals()['UC_X86_REG_'+k_],x_)
    mu.emu_start(BASE+site,BASE+site+5,count=5000); assert mu.reg_read(UC_X86_REG_RIP)==BASE+site+5 and mu.reg_read(UC_X86_REG_RSP)==SP and [mu.reg_read(g) for g in saved]==[0x1000+i for i in range(6)]
def relief(x_): rl.clear(); q(rt+0x20,x_); a_=now(); at(0xa0f24a,RDI=te,RSI=rt); return [r_[0] for r_ in rl],a_,now()
at(0xa1760f,RDI=1,RSI=2,RDX=slot,RCX=4,R8=5); t('first cut ordered as in the game, its job remembered',rl==[('queue',1,2,slot,4,5)] and Q(V('relief_job'))==0x10B1D)
t('ground for player 1 and menus: as in the game',relief(v)[0]==['ready'] and relief(ui)[0]==['ready'] and D(V('relief_n'))==37)
w_,a_,b_=relief(v2); f0=lambda b:b[:0xf0]+b[0xf8:]
t('ground for player 2: waits, camera, constants, cut, then as in the game',rl==[('wait',0x10B5,0x10B1D,0,0,1),('view',te,rt,v2),('constants',rt),('cut',te,rt,0x6C7C,ls+0x768,1),('ready',te,rt)])
t('   everything else put back',a_[0]==b_[0] and f0(a_[1])==f0(b_[1]) and Q(rt+0xf0)==0xF1F1 and D(V('relief_step'))==5)
mu.mem_write(se+0x968,b'\0'); t('relief off in the game: nothing',relief(v2)[0]==['ready']); mu.mem_write(se+0x968,b'\1')
q(ls+0x770,0x5000); t('no relief in view: nothing',relief(v2)[0]==['ready']); q(ls+0x770,0x5010)
d(V('relief_off'),1); t('switched off: as before',relief(v2)[0]==['ready']); d(V('relief_off'),0); t('a job already waited for is not waited for again',relief(v2)[0]==['view','constants','cut','ready'])
# scene collisions once per picture; player 2 counts as a character of this console; blows
def put(name,site,orig,op=b'\xe8'):
    o_=bytes.fromhex(orig); assert mu.mem_read(BASE+site,len(o_))==o_; to=int(re.search('BLOB_'+name+r' (0x[0-9a-f]+)',h)[1],16); mu.mem_write(BASE+site,op+struct.pack('<i',to-site-5)+b'\x90'*(len(o_)-5))
put('SCENE',0xa0e3f5,'e896020000'); put('RESULTS',0xa15e61,'4883b8c800000000'); put('OURS',0x3780c0,'8b8724080000',b'\xe9'); put('HIT',0x378d73,'e96837fbff',b'\xe9'); put('HIT1',0x378dc9,'41ff9090030000'); put('DECIDE',0x32c5a5,'e8764a0200')
sg=[]; stub(0xa0e690,'scene',lambda a_,b_,*r_:(sg.append((a_,b_)),0)[1]); scn=al(0x200); q(rt+0x18,scn); q(rt+0x68,se)
def scene(x_): sg.clear(); q(rt+0x20,x_); at(0xa0e3f5,RDI=7,RSI=rt); return sg[:]
t('scene collisions: for player 1 and menus as in the game, left out for player 2',scene(v)==[(7,rt)]==scene(ui) and scene(v2)==[] and D(V('scene_skip'))==1)
ALL=[globals()['UC_X86_REG_'+g] for g in 'RAX RCX RDX RSI RDI R8 R9 R10 R11 RBP R12 R13 R14 R15'.split()]
def results(x_,lst_):
    """runs the patched compare and the jump after it: does the job get ordered?"""
    q(rt+0x20,x_); q(scn+0xc8,lst_); mu.reg_write(UC_X86_REG_RSP,SP); mu.reg_write(UC_X86_REG_RBX,rt)
    for i,g in enumerate(ALL): mu.reg_write(g,0x7000+i)
    mu.reg_write(UC_X86_REG_RAX,scn); mu.emu_start(BASE+0xa15e61,BASE+0xa15e69,count=300)
    assert mu.reg_read(UC_X86_REG_RSP)==SP and [mu.reg_read(g) for g in ALL]==[scn]+[0x7000+i for i in range(1,len(ALL))]; return not mu.reg_read(UC_X86_REG_EFLAGS)&0x40
t('their results: the same, with every register kept',results(v,5) and results(ui,5) and not results(v,0) and not results(v2,5) and not results(v2,0))
PL2=Q(ST+24); pvt=al(0x600); e1=al(0xb90); hit=[]; GO=K+0x1000
for i,g in enumerate((0x110,0x120,0x128,0x118,0x390)): q(pvt+g,BASE+(0x37e2d0,0x32adb0,0x3780c0,0x32ad60,0)[i])
q(pvt+0x390,BASE+0x32cf20); stub(0x32cf20,'blow',lambda a_,b_,c_,d_,*r_:(hit.append((a_,b_,c_,d_&0xff)),0)[1])
keep=[(c_,Q(c_)) for c_ in (p1,PL2)]; q(p1,pvt); q(PL2,pvt); q(e1,pvt); n3=al(0xb90); q(n3,pvt); d(PL2+0x824,2); d(p1+0x824,0); d(n3+0x824,0x989683); d(e1+0x824,3)
def call(rva,*a_):
    q(SP-8,K+0x40); mu.reg_write(UC_X86_REG_RSP,SP-8)
    for g,x_ in zip((UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_RCX),a_): mu.reg_write(g,x_)
    mu.emu_start(BASE+rva,K+0x40,count=20000); assert mu.reg_read(UC_X86_REG_RSP)==SP; return mu.reg_read(UC_X86_REG_RAX)&0xff
t('online player? no for both players and the game\'s own characters, yes for a real one',[call(0x32ad60,x_) for x_ in (p1,PL2,n3,e1)]==[0,0,0,1])
t('the other places still get the game\'s answer',[call(0x3780c0,x_) for x_ in (p1,PL2,n3)]==[0,0,1])
# the game's own code for a blow on a player (0x378ca0), with an enemy, each other, and something with no owner
en=al(0xb90); evt=al(0x600); q(en,evt); no0=K+0x80; mu.mem_write(no0,b'\x31\xc0\xc3'); mi=al(0x80); mvt=al(0x200); q(mi,mvt); q(mvt+0xb8,no0)
for g in (0x110,0x118,0x120,0x128): q(evt+g,no0)
q(evt+0x390,BASE+0x32cf20); stub(0x326a00,'manip',lambda c_,*r_:mi); blow=al(0x200); stub(0x350bb0,'net',lambda *r_:0); stub(0x6469d0,'busy',lambda *r_:0); stub(0x6469e0,'alone',lambda *r_:1); dec=[0]; stub(0x351020,'decide',lambda *r_:dec[0])
gd_=al(16); q(BASE+0x26d22c0,gd_)
def struck(who,by): hit.clear(); call(0x378ca0 if who!=en else 0x32c4e0,who,by,blow); return [(x_[0],x_[1],x_[3]) for x_ in hit]
t('an enemy hits player 2: with damage; a trap too',struck(PL2,en)==[(PL2,en,0)] and struck(PL2,0)==[(PL2,0,0)] and D(V('hits_taken'))==2)
t('an enemy hits player 1: as in the game',struck(p1,en)==[(p1,en,0)])
t('the players do not hurt each other',struck(PL2,p1)==[(PL2,p1,1)] and struck(p1,PL2)==[(p1,PL2,1)] and D(V('hits_friend'))==2)
t('player 2 hits an enemy: with damage; player 1 as before; others still ask the game',struck(en,PL2)==[(en,PL2,0)] and struck(en,p1)==[(en,p1,0)] and struck(en,n3)==[(en,n3,1)] and D(V('hits_given'))==1)
mu.mem_write(blow+0x158,b'\1'); t('a blow marked as without damage stays so',struck(PL2,en)==[(PL2,en,1)]); mu.mem_write(blow+0x158,b'\0')
for c_,x_ in keep: q(c_,x_)
obj=al(0x200); fw(obj+0x138,10,20,30); fw(cam2+0xb8,13,24,30); GR=[UC_X86_REG_RAX,UC_X86_REG_RCX,UC_X86_REG_RDX,UC_X86_REG_RBX,UC_X86_REG_RSI,UC_X86_REG_RDI,UC_X86_REG_R12,UC_X86_REG_R13,UC_X86_REG_R15]+[globals()['UC_X86_REG_R%d'%i] for i in (8,9,10,11)]
XR=[globals()['UC_X86_REG_XMM%d'%i] for i in range(16)]; lo=lambda r_:struct.unpack('<f',struct.pack('<I',mu.reg_read(r_)&0xffffffff))[0]
def nearer(site,n_,src,d2,cam,add):
    q(V('lod_cam'),cam); fw(SP+0x100-0xb0,7.5,1,2,3); mu.reg_write(UC_X86_REG_EFLAGS,0x8d7); mu.reg_write(UC_X86_REG_RSP,SP); mu.reg_write(UC_X86_REG_RBP,SP+0x100); mu.reg_write(UC_X86_REG_R14,obj)
    for i,r_ in enumerate(GR): mu.reg_write(r_,0x1111+i)
    for i,r_ in enumerate(XR): mu.reg_write(r_,struct.unpack('<I',struct.pack('<f',100.+i))[0])
    mu.reg_write(XR[src],struct.unpack('<I',struct.pack('<f',d2-add*101.**2))[0]); mu.emu_start(BASE+site,BASE+site+n_,count=100)
    assert mu.reg_read(UC_X86_REG_RSP)==SP and [mu.reg_read(r_) for r_ in GR]==[0x1111+i for i in range(len(GR))] and all(lo(XR[i])==100+i for i in range(10) if i!=src and (i!=6 or add)) and (add or lo(XR[6])==7.5) and (not add or mu.reg_read(UC_X86_REG_EFLAGS)&0x8d5==0x8d5); return lo(XR[src])
for name_,site,n_,src,add in (('detail',0xab4914,8,5,0),('fading',0xab4a03,5,3,1)):
    a_=nearer(site,n_,src,400.,cam2,add); b_=nearer(site,n_,src,9.,cam2,add); c_=nearer(site,n_,src,400.,0,add)
    t('%s: distance to the nearer camera, other registers kept'%name_,(a_,b_,c_)==(25,9,400))
# camera stick and steering
y0,p0=F(V('cam_yaw'))[0],F(V('cam_pitch'))[0]; sticks[:]=[1,1]; frame(); t('right stick turns the camera',near((F(V('cam_yaw'))[0]-y0,F(V('cam_pitch'))[0]-p0),(2.8/60,-1.8/60)))
for _ in range(400): frame()
t('turning stays in range',abs(F(V('cam_yaw'))[0])<=math.pi+.05 and near(F(V('cam_pitch')),(-.7,)))
v2=draw(view(.8,.1,[1,21,2])); t('looking up keeps the camera above the ground',F(V('cam_pos'),3)[1]>=20.299); sticks[:]=[0,0]
p2m=Q(Q(ST+24)+0x40); p1m=Q(p1+0x40); r=pad_for(0x3ac551,p2m); t('player 2 walks by its own camera, player 1 by its own',r==Q(ST+40) and abs(math.cos(F(p2m+0x64)[0]-F(V('cam_yaw'))[0])+1)<1e-5 and F(p2m+0x60)[0]==-F(V('cam_pitch'))[0] and pad_for(0x3a9306,p1m)==0xAAAA and near(F(p1m+0x64),(.8-math.pi,)))
def press(b): d(ep+8,0); frame(); d(ep+8,b); frame(); d(ep+8,0); frame()
k=len(placed); press(0x100100); t('L2 + touchpad: one picture',draw(view(.8,.1,[1,21,2]))==0 and len(placed)==k and D(V('cam_ready'))==0)
press(0x100100); v2=draw(view(.8,.1,[1,21,2])); t('again: two, history reset once',v2 and mu.mem_read(v2+0x3c2,1)[0]==1)
o_=(D(V('split_on')),D(V('full_width'))); press(0x100300); t('L2 + R2 + touchpad: only the ground fix',D(V('relief_off'))==1 and o_==(D(V('split_on')),D(V('full_width')))); press(0x100300); t('   and back',D(V('relief_off'))==0)
press(0x100200); t('R2 + touchpad: fast or full-wide pictures',D(V('full_width'))==0); press(0x100200)
# the upscaler: player 2's view gets its own, made once as the game makes its own
SR=int(re.search(r'BLOB_SR (0x[0-9a-f]+)',h)[1],16); assert mu.mem_read(BASE+0x9e8700,5)==bytes.fromhex('e8aba70600'); rel(0x9e8700,SR)
g1=al(0x88); mu.mem_write(g1,bytes(range(0x88))); q(g1,0x5A5A); q(g1+0x18,0xC0C0); q(g1+0x28,0x12345678); mu.mem_write(BASE+0x2727d10,b'\1')
ups=[]; stub(0xa52eb0,'upscale',lambda s_,r_,e_,*a:(ups.append((s_,r_,e_)),0)[1]); mk=[]; dm=[0,1]
def dal(n_,al_,ty,out,*a): mk.append(('try',n_,al_,ty&0xffffffff)); q(out,0x700000); return 0 if dm[1] else -12
stub(0x1e75e10,'dmem',dal); stub(0x1e75e20,'dfree',lambda p_,n_,*a:(mk.append(('free',p_,n_)),0)[1])
stub(0x1e744c0,'dmsize',lambda *a:0x300000000); stub(0x1e744d0,'dmfree',lambda f_,t_,al_,p_,n_,*a:(q(p_,0x1000000),q(n_,7<<20),0)[2] if (f_,t_,al_)==(0,0x300000000,0x10000) else 1/0)
def vq(at_,f_,p_,z_,*a):                # 64 KB pieces; the ones from +600 MB to +700 MB are in a row
    assert z_==0x48 and f_&0xffffffff==0; i_=(at_-AB)>>16; row=600<<4<=i_<700<<4
    q(p_,AB+(i_<<16)); q(p_+8,AB+((i_+1)<<16)); q(p_+16,0x40000000+(i_<<16) if row else (i_*7919%50000)<<16); q(p_+24,(12<<32)|0x33); return 0
stub(0x1e74540,'vquery',vq)
stub(0x9093a0,'bufctor',lambda b_,*a:mk.append(('ctor',b_)))
stub(0x909460,'bufmake',lambda b_,f_,z_,n_,fl,*a:mk.append(('make',b_,f_,z_,n_,fl,mu.reg_read(UC_X86_REG_R9)&(1<<64)-1,Q(mu.reg_read(UC_X86_REG_RSP)+8))))
def mkctx(o_,w_,h_,*a):
    mk.append(('ctx',o_,w_&0xffffffff,h_&0xffffffff,mu.mem_read(BASE+0x2727d10,1)[0],bytes(mu.mem_read(o_,0x88))))
    if dm[1]==1: q(o_+0x18,0xC2C2); q(o_+0x28,0x12345678)
    return 0
stub(0xa528c0,'mkctx',mkctx)
def up(x):
    q(rx+0x20,x); ups.clear(); mu.reg_write(UC_X86_REG_RSP,SP)
    for g,y in ((UC_X86_REG_RDI,g1),(UC_X86_REG_RSI,rx),(UC_X86_REG_RDX,0xE0)): mu.reg_write(g,y)
    mu.emu_start(BASE+0x9e8700,BASE+0x9e8705,count=5000); assert mu.reg_read(UC_X86_REG_RIP)==BASE+0x9e8705 and mu.reg_read(UC_X86_REG_RSP)==SP; return ups[:]
t('before it is made both use the game\'s upscaler',up(v2)==[(g1,rx,0xE0)] and up(v)==[(g1,rx,0xE0)] and Q(V('sr1'))==g1 and not mk)
def reset():
    mk.clear(); q(V('sr2'),0); d(V('sr_error'),0); d(V('sr_step'),0)
for mode_,er in ((0,2),(2,4)):
    dm[1]=mode_; reset(); w_=draw(view(.8,.1,[1,21,2])); n_=len(mk); draw(view(.8,.1,[1,21,2]))
    if er==2: t('memory looked over: %d pieces, longest %d MB'%(D(V('runs')),Q(V('run_best'))>>20),Q(V('dm_free'))==7<<20 and Q(V('run_best'))==100<<20 and Q(V('run_at'))==AB+(600<<20))
    t('no memory / no context: said once, split goes on with the game\'s',w_ and D(V('sr_error'))==er and len(mk)==n_ and not Q(V('sr2')) and up(w_)==[(g1,rx,0xE0)] and mu.mem_read(BASE+0x2727d10,1)==b'\1')
dm[1]=1; reset(); v2=draw(view(.8,.1,[1,21,2])); g2=Q(V('sr2')); z=mk[-1][5] if mk else b''
t('second upscaler made in the game\'s order, memory tried and given back',[m_[0] for m_ in mk]==['try','free','ctor','make','ctx'] and mk[0]==('try',0x12400000,0x200000,0xc) and mk[1]==('free',0x700000,0x12400000) and mk[2][1]==g2+0x60 and mk[3]==('make',g2+0x60,0x1e,0x80,1,2,0,0) and mk[4][1:5]==(g2,0xf00,0x870,0))
g=bytes(mu.mem_read(g1,0x88)); t('shared fields and sampler copied, the rest its own',z[:0x18]==g[:0x18] and z[0x30:0x50]==g[0x30:0x50] and not any(z[0x18:0x30]) and not any(z[0x50:]) and mu.mem_read(BASE+0x2727d10,1)==b'\1')
draw(view(.8,.1,[1,21,2])); t('made only once; each view uses its own, menus the game\'s',len(mk)==5 and up(v2)==[(g2,rx,0xE0)] and up(v)==[(g1,rx,0xE0)] and up(ui)==[(g1,rx,0xE0)])
q(V('sr1'),g1); og=g1; g1=al(0x88); t('the game replaced its upscaler: back to the game\'s',up(v2)==[(g1,rx,0xE0)]); g1=og
# half-wide pictures
US=int(re.search(r'BLOB_USESR (0x[0-9a-f]+)',h)[1],16); BI=int(re.search(r'BLOB_BIAS (0x[0-9a-f]+)',h)[1],16)
assert mu.mem_read(BASE+0xa53700,7)==bytes.fromhex('488d0581724b02') and mu.mem_read(BASE+0x9e49a6,5)==bytes.fromhex('e985ed0600')
mu.mem_write(BASE+0xa53700,b'\xe9'+struct.pack('<i',US-0xa53700-5)+b'\x90\x90'); mu.mem_write(BASE+0x9e49a6,b'\xe9'+struct.pack('<i',BI-0x9e49a6-5))
def uses(x,height=1512.):
    """the game's own question: does this view go through the console's upscaler"""
    q(rx+0x20,x); cm=al(0x20); fw(cm,1344.,height); q(rx+0x50,cm); d(dis+0x3c,5); q(SP-8,K+0x40); mu.reg_write(UC_X86_REG_RSP,SP-8); mu.reg_write(UC_X86_REG_RSI,rx)
    mu.emu_start(BASE+0xa53700,K+0x40,count=200); assert mu.reg_read(UC_X86_REG_RSP)==SP; return mu.reg_read(UC_X86_REG_RAX)&1
bias=[]; stub(0xa53730,'bias',lambda s_,w_,h_,*a:(bias.append((s_,w_,h_)),0)[1])
def biasof(w_):
    bias.clear(); q(SP-8,K+0x40); mu.reg_write(UC_X86_REG_RSP,SP-8)
    for g_,y in ((UC_X86_REG_RDI,g1),(UC_X86_REG_RSI,w_),(UC_X86_REG_RDX,1440)): mu.reg_write(g_,y)
    mu.emu_start(BASE+0x9e49a6,K+0x40,count=500); assert mu.reg_read(UC_X86_REG_RSP)==SP; return bias[0]
HALF=(0x80ffffff,1280,1440,1920,2160,3840,2160,0x400,0x400,1,2)
def half0(free=585):
    for f_ in ('hctx','hsr'): q(V(f_),0); q(V(f_)+8,0)
    for f_ in ('half_step','half_error','half_taa','half_w','half_sr_error','sr_error','sr_step','full_width'): d(V(f_),0)
    q(ar+0xa8,(900-free)<<20); hs.clear(); mk.clear(); q(c1+0xc0,1)
# nothing seen of the upscaler yet: wait
half0(); q(V('sr1'),0); v=view(.8,.1,[1,21,2]); t('waits for the game\'s upscaler with one picture',draw(v)==0 and Q(v+0x30)==c1 and not D(V('half_error')) and not hs); q(V('sr1'),g1)
v=view(.8,.1,[1,21,2]); v2=draw(v); H1,H2=Q(V('hctx')),Q(V('hctx')+8); S1,S2=Q(V('hsr')),Q(V('hsr')+8)
t('made: one set of working pictures, two of history, all half as wide',[x_[0] for x_ in hs]==['s','h','h'] and all(x_[1]==HALF+(1,) for x_ in hs) and D(V('half_step'))==6 and D(V('half_w'))==1280 and Q(V('half_need'))==100<<20)
t('two upscalers, half as wide',[m_[2:4] for m_ in mk if m_[0]=='ctx']==[(1920,2160)]*2 and S1 and S2 and S1!=S2)
lk=[l for l in log if l[0]!='post']; t('linked: same working pictures, own history each',[(l[0],l[2]) for l in lk]==[('shared',0x5A5A),('history',lk[1][2]),('disp',0xC8),('back',0xD0),('shared',0x5A5A),('history',lk[5][2]),('disp',0xC8),('back',0xD0)] and lk[1][2]!=lk[5][2])
t('both views moved to their half-wide contexts',v2 and Q(v+0x30)==H1 and Q(v+0x38)==Q(H1+0xe8)!=0 and Q(v2+0x30)==H2 and H1!=H2 and D(H1+0xcc)==3==D(H2+0xcc) and near(F(v+0x78),(2,)) and near(F(v2+0x78),(2,)))
t('history reset on the first picture, not after',mu.mem_read(v+0x3c2,1)[0]==1==mu.mem_read(v2+0x3c2,1)[0] and not D(c1+0xc0)&1)
d(H1+0xc0,1); d(H2+0xc0,1); n_=(len(hs),len(mk)); v=view(.8,.1,[1,21,2]); v2=draw(v)
t('made once; second picture keeps its history',(len(hs),len(mk))==n_ and mu.mem_read(v+0x3c2,1)[0]==0 and D(H1+0xc0)==1==D(H2+0xc0))
t('each half on its side; each its own upscaler',blit(v)==[(G,0,0,1920,2160)] and blit(v2)==[(G,1920,0,3840,2160)] and up(v)==[(S1,rx,0xE0)] and up(v2)==[(S2,rx,0xE0)] and up(ui)==[(g1,rx,0xE0)])
q(v+0x28,sc); q(v2+0xe8,rd2); views(ui,v,v2); t('detail by the nearer camera, one pass',passes(v)==['lod','skin'] and Q(V('lod_cam'))==cam2 and passes(v2)==[])
t('upscaler question as in the game; texture sharpness by the half-wide one',uses(v)==1==uses(v2)==uses(ui) and uses(v,1000.)==0 and biasof(1280)==(S1,1280,1440) and biasof(2560)==(g1,2560,1440))
d(V('full_width'),1); v=view(.8,.1,[1,21,2]); v2=draw(v); t('back to full-wide: history reset once, upscalers of that size',Q(v+0x30)==c1 and Q(v2+0x30)==Q(V('ctx2')) and mu.mem_read(v+0x3c2,1)[0]==1 and up(v2)==[(g2,rx,0xE0)] and up(v)==[(g1,rx,0xE0)])
d(V('full_width'),0); v=view(.8,.1,[1,21,2]); v2=draw(v); t('and half-wide again, without making anything',Q(v+0x30)==H1 and (len(hs),len(mk))==n_ and not D(H1+0xc0)&1)
# the console refuses the size
dm[1]=2; half0(); v=view(.8,.1,[1,21,2]); v2=draw(v)
t('upscaler refuses the size: half-wide with the game\'s own smoothing',v2 and D(V('half_taa'))==1 and D(V('half_sr_error'))==4 and all(x_[1]==HALF+(0,) for x_ in hs) and uses(v)==0==uses(v2) and uses(ui)==1); dm[1]=1
dm[1]=0; half0(); v=view(.8,.1,[1,21,2]); v2=draw(v); t('no memory for an upscaler (as in test 8): half-wide with the game\'s own smoothing',v2 and D(V('half_taa'))==1 and D(V('half_sr_error'))==2 and not D(V('half_error')) and Q(v+0x30)==Q(V('hctx')) and uses(v2)==0); dm[1]=1
half0(200); v=view(.8,.1,[1,21,2]); v2=draw(v); t('little memory: full-wide',v2 and D(V('half_error'))==1 and not hs and Q(v+0x30)==c1)
HN[0]=300<<20; half0(); v=view(.8,.1,[1,21,2]); v2=draw(v); t('no room for the second history: full-wide',v2 and D(V('half_error'))==1 and len(hs)==2 and Q(v+0x30)==c1)
half0(); d(V('full_width'),1); d(V('half_error'),0)
mu.mem_write(c1+0x250,b'\1'); t('a menu that shrinks the view: one picture',draw(view(.8,.1,[1,21,2]))==0); mu.mem_write(c1+0x250,b'\0')
q(V('ctx2'),0); q(ar+0xa8,700<<20); v=view(.8,.1,[1,21,2]); v2=draw(v); draw(v); v=view(.8,.1,[1,21,2]); v2=draw(v)
t('little memory: shared history, switched off in both',D(V('own_history'))==0 and mu.mem_read(v+0x3c2,1)[0]==1 and mu.mem_read(v2+0x3c2,1)[0]==1)
d(dis+0xa8,4); t('graphics mode changed: split stops by itself',draw(view(.8,.1,[1,21,2]))==0 and D(V('verror'))==1)
t('16-byte operands are aligned (%d checked) %s'%(len(sse),sorted(mis)),not mis)
t('never reads data from code pages (they are execute-only)',not [b for b in bad if 0x1e78500<=int(b[1],16)<0x1e7c000])

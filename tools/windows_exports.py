"""Reads which functions each DLL in System32 and SysWOW64 of a Windows container image exports. The image is streamed from Microsoft, and nothing is run or kept.

usage: windows_exports.py REPOSITORY TAG LAYER OUT.json.gz, such as windows 20H2-amd64 0 19042.json.gz. The first layer is 0.
OUT has for each file: the processor, the names, the numbers, and the names that are passed on.
"""

# SPDX-License-Identifier: GPL-3.0-or-later
import sys,json,struct,tarfile,urllib.request as u,re,gzip,posixpath
repo,tag,nth,out=sys.argv[1],sys.argv[2],int(sys.argv[3]),sys.argv[4]
A='application/vnd.docker.distribution.manifest.list.v2+json,application/vnd.docker.distribution.manifest.v2+json,application/vnd.oci.image.index.v1+json,application/vnd.oci.image.manifest.v1+json'
def g(p): return json.load(u.urlopen(u.Request('https://mcr.microsoft.com/v2/'+p,headers={'Accept':A}),timeout=60))
m=g(f'{repo}/manifests/{tag}')
if 'manifests' in m: m=g(f"{repo}/manifests/{m['manifests'][0]['digest']}")
L=m['layers'][nth]
def exports(b):
    if b[:2]!=b'MZ' or len(b)<0x40: return None
    pe=struct.unpack_from('<I',b,0x3C)[0]
    if b[pe:pe+4]!=b'PE\0\0': return None
    mach,n=struct.unpack_from('<HH',b,pe+4); osz=struct.unpack_from('<H',b,pe+20)[0]; o=pe+24
    w=struct.unpack_from('<H',b,o)[0]==0x20B; d=o+(112 if w else 96)
    S=[struct.unpack_from('<IIII',b,o+osz+40*i+8) for i in range(n)]
    def off(r):
        for vs,va,rs,ro in S:
            if va<=r<va+max(vs,rs): return r-va+ro
        return r
    rva,size=struct.unpack_from('<II',b,d)
    if not rva: return mach,[],[],{}
    e=off(rva); base,nf,nn,ft,nt,ot=struct.unpack_from('<IIIIII',b,e+16)
    names=[]; no=off(nt); oo=off(ot); fo=off(ft); fw={}
    F=struct.unpack_from(f'<{nf}I',b,fo) if nf else ()
    for i in range(nn):
        p=off(struct.unpack_from('<I',b,no+4*i)[0]); s=b[p:b.index(b'\0',p)].decode('latin-1'); names.append(s)
        t=F[struct.unpack_from('<H',b,oo+2*i)[0]]
        if rva<=t<rva+size: q=off(t); fw[s]=b[q:b.index(b'\0',q)].decode('latin-1')
    return mach,names,[base+i for i,t in enumerate(F) if t],fw
r=u.urlopen(u.Request(f"https://mcr.microsoft.com/v2/{repo}/blobs/{L['digest']}"),timeout=120)
want=re.compile(r'^Files/Windows/(System32|SysWOW64)/([^/]+\.(?:dll|drv|cpl|ocx))$',re.I); res={}; seen={}; links=[]
T=tarfile.open(fileobj=r,mode='r|gz')
for t in T:
    if t.islnk():
        if want.match(t.name): links.append((t.name,str.lower(t.linkname)))
    elif t.isreg() and t.name.lower().endswith(('.dll','.drv','.cpl','.ocx')) and t.size<200<<20:
        try: x=exports(T.extractfile(t).read())
        except Exception as e: x=None; print('?',t.name,e,file=sys.stderr)
        if x and (want.match(t.name) or '/winsxs/' in t.name.lower()): seen[str.lower(t.name)]=x
        if x and want.match(t.name): res[str.lower(t.name)]=x
    T.members=[]
miss=0
for n,l in links:
    if l in seen: res[str.lower(n)]=seen[l]
    else: miss+=1; print('link',n,l,file=sys.stderr) if miss<5 else None
json.dump({k[len('files/windows/'):]:v for k,v in res.items()},gzip.open(out,'wt'))
print(repo,tag,nth,len(res),'dlls',sum(len(v[1]) for v in res.values()),'names',miss,'links missing')

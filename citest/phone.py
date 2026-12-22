import socket,struct,sys,os,time
ip=sys.argv[1]
g='224.0.0.251'
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.setsockopt(socket.IPPROTO_IP,socket.IP_MULTICAST_IF,socket.inet_aton(ip)); s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1)
s.bind(('',5353)); s.setsockopt(socket.IPPROTO_IP,socket.IP_ADD_MEMBERSHIP,socket.inet_aton(g)+socket.inet_aton(ip))
def n(x): return b''.join(bytes([len(l)])+l.encode() for l in x.split('.'))+b'\0'
def rr(name,t,d,ttl=120): return n(name)+struct.pack('>HHIH',t,0x8001 if t!=12 else 1,ttl,len(d))+d
print('up',flush=True)
while 1:
    d,a=s.recvfrom(9000)
    if d[2]&0x80: continue
    print('q',a,flush=True)
    svcs=[('_adb-tls-connect._tcp.local',37123)]
    if True: svcs.append(('_adb-tls-pairing._tcp.local',41999))
    for typ,port in svcs:
        if n(typ) not in d: continue
        inst='adb-R3CN30ABCDE-x1Y2z3.'+typ
        # name compression for the PTR target
        q=n(typ); body=q+struct.pack('>HHIH',12,1,120,len(n('adb-R3CN30ABCDE-x1Y2z3'))-1+2)+n('adb-R3CN30ABCDE-x1Y2z3')[:-1]+b'\xc0\x0c'
        add=rr(inst,33,struct.pack('>HHH',0,0,port)+n('Android.local'))+rr('Android.local',1,socket.inet_aton(ip))
        if typ.startswith('_adb-tls-c'): t=b'name=Galaxy S23'; add+=rr(inst,16,bytes([len(t)])+t)
        p=d[:2]+struct.pack('>HHHHH',0x8400,0,1,0,add and (3 if typ.startswith('_adb-tls-c') else 2))+body+add
        s.sendto(p,a if a[1]!=5353 else (g,5353))

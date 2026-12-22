import socket,struct,sys,time
ip=sys.argv[1]; g='224.0.0.251'; t0=time.time()
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.setsockopt(socket.IPPROTO_IP,socket.IP_MULTICAST_IF,socket.inet_aton(ip)); s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1)
s.bind(('',5353)); s.setsockopt(socket.IPPROTO_IP,socket.IP_ADD_MEMBERSHIP,socket.inet_aton(g)+socket.inet_aton(ip))
def n(x): return b''.join(bytes([len(l)])+l.encode() for l in x.split('.'))+b'\0'
def rr(name,t,d): return n(name)+struct.pack('>HHIH',t,1 if t==12 else 0x8001,120,len(d))+d
while 1:
    try: d,a=s.recvfrom(9000)
    except OSError: continue
    if d[2]&0x80: continue
    # like a phone whose pairing screen was reopened: first a port that is closed by now
    for typ,port in (('_adb-tls-connect._tcp.local',37123),('_adb-tls-pairing._tcp.local',41990 if len(sys.argv)>2 and time.time()-t0>5 else 41997)):
        if n(typ) not in d: continue
        i='adb-2a8f71d4-AbCdEf.'+typ
        p=d[:2]+struct.pack('>5H',0x8400,0,3,0,0)+rr(typ,12,n(i))+rr(i,33,struct.pack('>HHH',0,0,port)+n('Android.local'))+rr('Android.local',1,socket.inet_aton(ip))
        s.sendto(p,a if a[1]!=5353 else (g,5353))

# answers "adb connect" like a phone that already allowed this PC
import socket,struct,sys
l=socket.socket(); l.bind((sys.argv[1],int(sys.argv[2]))); l.listen(9)
import threading
def h(c):
    try:
        while 1:
            b=b''
            while len(b)<24:
                x=c.recv(24-len(b))
                if not x: return
                b+=x
            cmd,a,bb,n,ck,m=struct.unpack('<6I',b); d=b''
            while len(d)<n: d+=c.recv(n-len(d))
            if b[:4]==b'CNXN':
                p=b'device::ro.product.name=t;ro.product.model=T;ro.product.device=t;features=cmd,shell_v2'
                c.sendall(struct.pack('<6I',0x4e584e43,0x01000001,1<<18,len(p),sum(p),0x4e584e43^0xffffffff)+p); print('DEV online',flush=True)
            elif b[:4]==b'OPEN': c.sendall(struct.pack('<6I',0x45534c43,0,a,0,0,0x45534c43^0xffffffff))
    except OSError: pass
while 1: threading.Thread(target=h,args=(l.accept()[0],),daemon=True).start()

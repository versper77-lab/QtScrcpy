# Minimal stand-in for the phone side of "adb pair" (SPAKE2 over TLS 1.3), for tests only.
import hashlib,os,socket,struct,sys,datetime
from OpenSSL import SSL,crypto
from cryptography import x509
from cryptography.x509.oid import NameOID
from cryptography.hazmat.primitives import hashes,serialization
from cryptography.hazmat.primitives.asymmetric import rsa
from cryptography.hazmat.primitives.kdf.hkdf import HKDF
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
q=2**255-19; L=2**252+27742317777372353535851937790883648493
inv=lambda x:pow(x,q-2,q); D=-121665*inv(121666)%q; I=pow(2,(q-1)//4,q)
def dec(b):
    y=int.from_bytes(b,'little'); s=y>>255; y&=2**255-1
    xx=(y*y-1)*inv(D*y*y+1)%q; x=pow(xx,(q+3)//8,q)
    if (x*x-xx)%q: x=x*I%q
    if (x*x-xx)%q: raise ValueError
    if x&1!=s: x=q-x
    return x,y
enc=lambda P:(P[1]|((P[0]&1)<<255)).to_bytes(32,'little')
def add(P,Q):
    a,b=P;c,d=Q; k=D*a*b*c*d%q
    return (a*d+b*c)*inv(1+k)%q,(b*d+a*c)*inv(1-k)%q
def mul(n,P):
    R=(0,1)
    while n:
        if n&1: R=add(R,P)
        P=add(P,P); n>>=1
    return R
def gen(seed):
    v=hashlib.sha256(seed).digest()
    while 1:
        try: return dec(v)
        except ValueError: v=hashlib.sha256(v).digest()
B=dec(bytes([0x58])+bytes([0x66])*31)
M=gen(b'edwards25519 point generation seed (M)'); N=gen(b'edwards25519 point generation seed (N)')
key=rsa.generate_private_key(65537,2048); n=x509.Name([x509.NameAttribute(NameOID.COMMON_NAME,'Adb')])
t=datetime.datetime(2020,1,1)
cert=x509.CertificateBuilder().subject_name(n).issuer_name(n).public_key(key.public_key()).serial_number(1).not_valid_before(t).not_valid_after(datetime.datetime(2040,1,1)).add_extension(x509.BasicConstraints(True,None),True).sign(key,hashes.SHA256())
ctx=SSL.Context(SSL.TLS_SERVER_METHOD); ctx.set_min_proto_version(SSL.TLS1_3_VERSION)
ctx.use_privatekey(crypto.PKey.from_cryptography_key(key)); ctx.use_certificate(crypto.X509.from_cryptography(cert))
ctx.set_verify(SSL.VERIFY_PEER,lambda *a:True)
def serve(c,code):
    s=SSL.Connection(ctx,c); s.set_accept_state(); s.do_handshake()
    pw=code+s.export_keying_material(b'adb-label\0',64)
    def rd(k):
        b=b''
        while len(b)<k: b+=s.recv(k-len(b))
        return b
    def rpkt(): v,t,l=struct.unpack('>BBI',rd(6)); return t,rd(l)
    h=hashlib.sha512(pw).digest(); w=int.from_bytes(h,'little')%L
    while w&7: w+=L
    priv=int.from_bytes(os.urandom(64),'little')%L*8
    mine=enc(add(mul(priv,B),mul(w,N)))
    s.sendall(struct.pack('>BBI',1,0,32)+mine)
    _,their=rpkt(); x,y=mul(w,M); dh=enc(mul(priv,add(dec(their),(q-x,y))))
    H=hashlib.sha512()
    for p in (b'adb pair client\0',b'adb pair server\0',their,mine,dh,h): H.update(struct.pack('<Q',len(p))+p)
    k=AESGCM(HKDF(hashes.SHA256(),16,None,b'adb pairing_auth aes-128-gcm key').derive(H.digest()))
    info=bytes([1])+b'adb-2a8f71d4-AbCdEf'.ljust(8191,b'\0')
    out=k.encrypt(bytes(12),info,None); s.sendall(struct.pack('>BBI',1,1,len(out))+out)
    _,ct=rpkt()
    pt=k.decrypt(bytes(12),ct,None); print('PHONE paired with',pt[1:].split(b'\0')[0][-30:],flush=True)
    try: s.shutdown()
    except Exception: pass
if __name__=='__main__':
    l=socket.socket(); l.bind((sys.argv[1],int(sys.argv[2]))); l.listen(9); print('up',flush=True)
    while 1:
        c,a=l.accept()
        try: serve(c,sys.argv[3].encode())
        except Exception as e: print('PHONE fail',type(e).__name__,e,flush=True)
        c.close()

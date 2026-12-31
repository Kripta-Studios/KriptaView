# SPDX-License-Identifier: AGPL-3.0-only
# Genera los PDF firmados de tests/datos/firmas, con pyHanko: python3 generar_firmas.py <carpeta>
import sys,io,os,datetime,hashlib
from cryptography import x509
from cryptography.x509.oid import NameOID as N
from cryptography.hazmat.primitives import hashes,serialization
from cryptography.hazmat.primitives.asymmetric import rsa,ec,padding
from asn1crypto import x509 as ax,keys as ak,pem,tsp,cms,algos
from pyhanko.sign import signers,fields,timestamps
from pyhanko.sign.fields import SigFieldSpec,SigSeedSubFilter as SF,MDPPerm
from pyhanko.pdf_utils.incremental_writer import IncrementalPdfFileWriter as W
from pyhanko.pdf_utils import generic
from pyhanko_certvalidator.registry import SimpleCertificateStore as S
D=sys.argv[1]; os.makedirs(D,exist_ok=True); U=datetime.timezone.utc
def nom(cn,o='Pruebas, S. L.',**k): return x509.Name([x509.NameAttribute(N.COUNTRY_NAME,'ES'),x509.NameAttribute(N.ORGANIZATION_NAME,o),x509.NameAttribute(N.COMMON_NAME,cn,**k)])
def clave(q): return ec.generate_private_key(q) if isinstance(q,ec.EllipticCurve) else rsa.generate_private_key(65537,q)
def cert(k,s,ki,i,ca=False,de=2020,a=2040,h=hashes.SHA256(),eku=None):
    b=x509.CertificateBuilder().subject_name(s).issuer_name(i).public_key(k.public_key()).serial_number(x509.random_serial_number()).not_valid_before(datetime.datetime(de,1,1)).not_valid_after(datetime.datetime(a,1,1)).add_extension(x509.BasicConstraints(ca,None),True).add_extension(x509.SubjectKeyIdentifier.from_public_key(k.public_key()),False)
    if eku: b=b.add_extension(x509.ExtendedKeyUsage([eku]),True)
    return b.sign(ki,h)
A=lambda c: ax.Certificate.load(c.public_bytes(serialization.Encoding.DER))
P=lambda k: ak.PrivateKeyInfo.load(k.private_bytes(serialization.Encoding.DER,serialization.PrivateFormat.PKCS8,serialization.NoEncryption()))
kr=clave(2048); R=cert(kr,nom('Raíz de pruebas'),kr,nom('Raíz de pruebas'),True)
def firmante(q,cn,pss=False,**k):
    x=clave(q); c=cert(x,nom(cn),kr,R.subject,**k); s=S(); s.register(A(R)); return signers.SimpleSigner(signing_cert=A(c),signing_key=P(x),cert_registry=s,prefer_pss=pss),x,c
kt=clave(2048); T=cert(kt,nom('Sellador de tiempo'),kr,R.subject,eku=x509.ObjectIdentifier('1.3.6.1.5.5.7.3.8')); st=S(); st.register(A(R))
TS=timestamps.DummyTimeStamper(tsa_cert=A(T),tsa_key=P(kt),certs_to_embed=st,fixed_dt=datetime.datetime(2026,12,1,10,20,30,tzinfo=U))
def base():
    c=b'BT /F 24 Tf 60 720 Td (Documento firmado) Tj ET'
    o=[b'<</Type/Catalog/Pages 2 0 R>>',b'<</Type/Pages/Kids[3 0 R]/Count 1>>',b'<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Contents 4 0 R/Resources<</Font<</F 5 0 R>>>>>>',b'<</Length %d>>stream\n'%len(c)+c+b'\nendstream',b'<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>']
    b=b'%PDF-1.7\n%\xe2\xe3\xcf\xd3\n'; p=[]
    for i,x in enumerate(o): p.append(len(b)); b+=b'%d 0 obj\n'%(i+1)+x+b'\nendobj\n'
    q=len(b); b+=b'xref\n0 6\n0000000000 65535 f \n'+b''.join(b'%010d 00000 n \n'%x for x in p)+b'trailer\n<</Size 6/Root 1 0 R/ID[<%s><%s>]>>\nstartxref\n%d\n%%%%EOF\n'%(b'a1'*16,b'a1'*16,q); return b
def firma(b,s,campo='Firma1',caja=(300,60,540,120),ts=None,cl=None,**k):
    w=W(io.BytesIO(b)); 
    if cl: w.encrypt(cl)
    fields.append_signature_field(w,SigFieldSpec(campo,box=caja) if caja else SigFieldSpec(campo))
    m=signers.PdfSignatureMetadata(field_name=campo,md_algorithm=k.pop('md','sha256'),reason='Conformidad',location='Bilbao',name='Nombre que dice el PDF',**k)
    r=io.BytesIO(); signers.PdfSigner(m,signer=s,timestamper=ts).sign_pdf(w,output=r); return r.getvalue()
def guarda(n,b): open(D+'/'+n+'.pdf','wb').write(b)
s1,k1,c1=firmante(2048,'Ana Núñez Ibáñez'); f1=firma(base(),s1); guarda('rsa',f1)
guarda('pss',firma(base(),firmante(3072,'Firma PSS',True)[0],md='sha512',subfilter=SF.PADES))
guarda('p256',firma(base(),firmante(ec.SECP256R1(),'Curva P-256')[0],subfilter=SF.PADES)); guarda('p384',firma(base(),firmante(ec.SECP384R1(),'Curva P-384')[0],md='sha384'))
guarda('p521',firma(base(),firmante(ec.SECP521R1(),'Curva P-521')[0],md='sha512')); guarda('bp256',firma(base(),firmante(ec.BrainpoolP256R1(),'Curva Brainpool')[0]))
guarda('invisible',firma(base(),s1,caja=None)); guarda('sellada',firma(base(),s1,ts=TS,subfilter=SF.PADES))
f2=firma(f1,firmante(2048,'Segunda firma')[0],'Firma2',(60,60,290,120)); guarda('dos',f2)
guarda('certifica',firma(base(),s1,certify=True,docmdp_permissions=MDPPerm.FILL_FORMS))
guarda('caducada',firma(base(),firmante(2048,'Certificado caducado',de=2010,a=2015)[0])); guarda('sha1',firma(base(),firmante(1024,'Clave corta')[0],md='sha1'))
ka=clave(2048); ca=cert(ka,nom('Hecho en casa'),ka,nom('Hecho en casa')); sa=signers.SimpleSigner(signing_cert=A(ca),signing_key=P(ka),cert_registry=S()); guarda('autofirmada',firma(base(),sa))

try:
    w=W(io.BytesIO(f1)); o=signers.PdfTimeStamper(TS).timestamp_pdf(w,'sha256'); guarda('sello',o.getvalue())
except Exception as e: print('sello',repr(e))
# manipuladas
x=f1.replace(b'(Documento firmado)',b'(Documento falsado)'); assert x!=f1; guarda('mal_contenido',x)
i=f1.index(b'/Contents <')+11 if b'/Contents <' in f1 else f1.index(b'/Contents<')+10; g=bytes.fromhex(f1[i:f1.index(b'>',i)].decode()); 
q=g.rstrip(b'\0'); y=bytearray(f1); j=i+2*(len(q)-20); y[j]=ord('0') if y[j]!=ord('0') else ord('1'); guarda('mal_firma',bytes(y))
w=W(io.BytesIO(f1)); w.root['/Marca']=generic.pdf_name('/Anadida'); w.update_root(); r=io.BytesIO(); w.write(r); guarda('ampliada',r.getvalue())
# formatos antiguos y BER, a mano
def amano(sub,hace,extra=b'',g=0): # g=1: también se firman los ángulos de /Contents
    b=base(); n=b.rindex(b'startxref'); prev=int(b[n:].split()[1]); L=16384
    p={}; z=b
    p[1]=len(z); z+=b'1 0 obj\n<</Type/Catalog/Pages 2 0 R/AcroForm<</SigFlags 3/Fields[6 0 R]>>>>\nendobj\n'
    p[3]=len(z); z+=b'3 0 obj\n<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Contents 4 0 R/Resources<</Font<</F 5 0 R>>>>/Annots[6 0 R]>>\nendobj\n'
    p[6]=len(z); z+=b'6 0 obj\n<</Type/Annot/Subtype/Widget/FT/Sig/T(Firma)/Rect[300 60 540 120]/V 7 0 R>>\nendobj\n'
    p[7]=len(z); z+=b'7 0 obj\n<</Type/Sig/Filter/Adobe.PPKLite/SubFilter/'+sub+b'/M(D:20261201112030+01\'00\')'+extra+b'/ByteRange[0 '; rr=len(z); z+=b' '*40+b']/Contents '; a=len(z); z+=b'<'+b'0'*L+b'>'; e=len(z); z+=b'>>\nendobj\n'
    a+=g; e-=g; q=len(z); z+=b'xref\n'+b''.join(b'%d 1\n%010d 00000 n \n'%(k,p[k]) for k in sorted(p))+b'trailer\n<</Size 8/Root 1 0 R/Prev %d>>\nstartxref\n%d\n%%%%EOF\n'%(prev,q)
    t=b'%d %d %d'%(a,e,len(z)-e); z=z[:rr]+t.ljust(40)+z[rr+40:]; m=z[:a]+z[e:]; h=hace(m).hex().encode(); return z[:a+1-g]+h.ljust(L,b'0')+z[e-1+g:]
der=lambda c:c.public_bytes(serialization.Encoding.DER)
oct_=lambda b:cms.OctetString(b).dump()
guarda('x509_sha1',amano(b'adbe.x509.rsa_sha1',lambda m:oct_(k1.sign(m,padding.PKCS1v15(),hashes.SHA1())),b'/Cert<'+der(c1).hex().encode()+b'>'))
def sd(m,sha1=False,ski=False,ber=False,atributos=True,trozos=False):
    con=hashlib.sha1(m).digest() if sha1 else m; c=A(c1)
    at=cms.CMSAttributes([cms.CMSAttribute({'type':'content_type','values':['data']}),cms.CMSAttribute({'type':'message_digest','values':[hashlib.sha256(con).digest()]})])
    f=k1.sign(at.dump() if atributos else con,padding.PKCS1v15(),hashes.SHA256())
    sid=cms.SignerIdentifier('subject_key_identifier',c.key_identifier) if ski else cms.SignerIdentifier('issuer_and_serial_number',{'issuer':c.issuer,'serial_number':c.serial_number})
    si={'version':'v3' if ski else 'v1','sid':sid,'digest_algorithm':{'algorithm':'sha256'},'signature_algorithm':{'algorithm':'rsassa_pkcs1v15'},'signature':f}
    if atributos: si['signed_attrs']=at
    ci={'content_type':'data'}
    if sha1: ci['content']=con
    d=cms.ContentInfo({'content_type':'signed_data','content':cms.SignedData({'version':'v1','digest_algorithms':[{'algorithm':'sha256'}],'encap_content_info':ci,'certificates':[c],'signer_infos':[si]})}).dump()
    if ber or trozos: # los tres niveles de fuera, sin largo
        x=cms.ContentInfo.load(d); x['content'].native; s=x['content'].contents; s=s if s[:1]==b'\x02' else cms.SignedData.load(s).contents
        if trozos: # y lo firmado, en dos partes
            o=cms.ContentType('data').dump(); v=b'\x30'+bytes([len(o)+24])+o+b'\xa0\x16\x04\x14'+con; assert s.count(v)==1; s=s.replace(v,b'\x30\x80'+o+b'\xa0\x80\x24\x80\x04\x0a'+con[:10]+b'\x04\x0a'+con[10:]+b'\0\0'*3)
        d=b'\x30\x80'+x['content_type'].dump()+b'\xa0\x80\x30\x80'+s+b'\0\0'*3
    return d
guarda('pkcs7_sha1',amano(b'adbe.pkcs7.sha1',lambda m:sd(m,True))); guarda('trozos',amano(b'adbe.pkcs7.sha1',lambda m:sd(m,True,trozos=True))); guarda('ski',amano(b'adbe.pkcs7.detached',lambda m:sd(m,ski=True))); guarda('ber',amano(b'adbe.pkcs7.detached',lambda m:sd(m,ber=True))); guarda('sin_atributos',amano(b'adbe.pkcs7.detached',lambda m:sd(m,atributos=False)))
guarda('sin_angulos',amano(b'adbe.pkcs7.detached',lambda m:sd(m),g=1))
# dice que el hueco llega hasta el final del fichero
i=f1.index(b'/ByteRange')+11; j=f1.index(b']',i); r=f1[i:j].strip(b' [').split(); guarda('mal_final',f1[:i]+(b'[0 '+r[1]+b' %d 0'%len(f1)).ljust(j-i)+f1[j:])
guarda('mal_dentro',amano(b'adbe.pkcs7.detached',lambda m:sd(b'otra cosa',True)))
guarda('vacia',amano(b'adbe.pkcs7.detached',lambda m:b''))
# cifrado y firmado
from pyhanko.pdf_utils.writer import copy_into_new_writer
from pyhanko.pdf_utils.reader import PdfFileReader
w=copy_into_new_writer(PdfFileReader(io.BytesIO(base()))); w.encrypt('dueño','clavé'); r=io.BytesIO(); w.write(r); guarda('cifrada',firma(r.getvalue(),s1,cl='clavé'))
# el de fuera se apropia de la firma: diccionario nuevo con el mismo hueco
w=W(io.BytesIO(f1)); fs=w.root['/AcroForm']['/Fields'][0].get_object(); v=fs['/V']; n=generic.DictionaryObject({k:v.raw_get(k) for k in v if k!='/Contents'}); n['/Name']=generic.pdf_string('Impostor'); n['/Contents']=generic.ByteStringObject(b'\0'*8); fs['/V']=w.add_object(n); w.update_container(fs); r=io.BytesIO(); w.write(r); guarda('mal_impostor',r.getvalue())
print(len(os.listdir(D)),'PDF')

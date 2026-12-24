# Monta o instalador e a pasta do GitHub. Uso: python -B modding/instalador/montar.py   (depois de modding\build.bat)
# Precisa, na pasta do jogo, do CV64_Recomp.exe original e da ROM "Castlevania (USA).z64" (so para achar o lugar dela no exe).
import hashlib, os, re, shutil, subprocess, sys, zipfile, glob
G = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); os.chdir(G)
TMP = os.path.join(G, 'modding', 'out', 'instalador'); os.makedirs(TMP, exist_ok=True); SAIDA = 'github'
sha = lambda b: hashlib.sha1(b).hexdigest(); ler = lambda f: open(f, 'rb').read()
CSC = os.path.expandvars(r'%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe')
def csc(out, *a):
    r = subprocess.run([CSC, '/nologo', '/optimize', '/target:winexe', '/platform:anycpu', '/codepage:65001', r'/win32icon:source\Castlevania.ico', '/r:System.IO.Compression.dll', '/r:System.IO.Compression.FileSystem.dll', '/out:' + out, *a, r'modding\instalador\instalador.cs'], capture_output=True, text=True, errors='replace')
    if r.returncode: sys.exit(r.stdout)
rom, exe = ler('Castlevania (USA).z64'), ler('CV64_Recomp.exe'); onde = exe.find(rom)
if onde < 0: sys.exit('a ROM nao esta inteira no exe')
P = {'CV64_Recomp.exe': exe[:onde] + bytes(len(rom)) + exe[onde + len(rom):]}
def poe(rel, f=None): P[rel] = ler(f or rel)
for f in ('SDL2.dll', 'libpng16.dll', 'zlib_orig.dll'): poe(f)
poe('zlib.dll', 'modding/out/zlib.dll'); poe('Castlevania64_Launcher.exe', 'modding/out/Castlevania64_Launcher.exe')
crt = sorted(glob.glob(r'C:\Program Files*\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT'))[-1]     # pasta que a Microsoft permite distribuir junto
for f in ('msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll'): poe(f, os.path.join(crt, f))
for f in ('Carrie.bmp', 'Reinhardt.bmp', 'GoldPickup.wav', 'ItemPickup.wav', 'PowerUpPickup.wav', 'RETRO_CASTLE.bmp', 'RETRO_LOGO.bmp', 'Spacefarer.mp4', 'spacefarer_selo.png', 'toca_do_tatu.bmp', 'toca_do_tatu.png', 'hair.dat'): poe('assets/' + f)
for f in glob.glob('patches/*.ini'): poe(f.replace('\\', '/'))
P['patches/cv64_window.ini'] = zipfile.ZipFile('Castlevania.64_Recomp_Claude1.1_Release.zip').read('patches/cv64_window.ini')
h = ler('mods/host.ini'); assert h.count(b'fullscreen=0') == 1; P['mods/host.ini'] = h.replace(b'fullscreen=0', b'fullscreen=1'); poe('mods/teclas.ini')
FORA = re.compile(r'obrigueido|segredo\.ini|tutorial_visto|\.log$')       # modelo de outro jogo, audio de terceiros e progresso pessoal
for m in sorted(os.listdir('modding/mods')):
    poe('mods/%s/%s.dll' % (m, m), 'modding/out/mods/%s/%s.dll' % (m, m))
    for r, _, fs in os.walk('mods/' + m):
        for f in fs:
            p = (r + '/' + f).replace('\\', '/')
            if not p.endswith('.dll') and not FORA.search(p): poe(p)
csc(os.path.join(TMP, 'Desinstalar.exe'), '/define:REMOVER'); poe('Desinstalar.exe', os.path.join(TMP, 'Desinstalar.exe'))
shutil.copy('source/RMG/LICENSE', os.path.join(TMP, 'LICENCA.txt')); poe('LICENCA.txt', os.path.join(TMP, 'LICENCA.txt'))
# nenhum pedaco da ROM nem dado pessoal pode sair daqui
tudo = b''.join(P.values()); soltos = [o for o in range(0, len(rom) - 48, 0x800) if len(set(rom[o:o + 48])) > 20 and rom[o:o + 48] in tudo]
if soltos: sys.exit('pedacos da ROM no pacote: %d' % len(soltos))
pessoal = [k for k, v in P.items() if re.search(re.escape(os.path.expanduser('~')).encode() + rb'|' + os.environ['USERNAME'].encode(), v, re.I)]
if pessoal: sys.exit('dados pessoais em %s' % pessoal)
zp = os.path.join(TMP, 'pacote.zip')
with zipfile.ZipFile(zp, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
    z.writestr('pacote.txt', '%d %s %s' % (onde, sha(rom), sha(exe)))
    for k in sorted(P): z.writestr(k, P[k])
os.makedirs(SAIDA + '/publicar_em_Releases', exist_ok=True); inst = SAIDA + '/publicar_em_Releases/Castlevania64_REMIX_Instalador.exe'; csc(inst, '/resource:%s,pacote' % zp)
print('arquivos %d, instalador %.1f MB, sha1 %s' % (len(P), os.path.getsize(inst) / 1048576, sha(ler(inst))))
# ---- pasta do codigo, pronta para o repositorio
R = SAIDA + '/repositorio'
if os.path.isdir(R):
    for f in os.listdir(R):
        if f != '.git': p = R + '/' + f; shutil.rmtree(p) if os.path.isdir(p) else os.remove(p)
def copia(a, b=None): d = R + '/' + (b or a); os.makedirs(os.path.dirname(d), exist_ok=True); shutil.copyfile(a, d)
for f in ('build.bat', 'install.bat', 'uninstall.bat', 'README.md', 'tools/pdbsyms.py', 'tools/hairgen.cpp', 'tools/icones.py'): copia('modding/' + f)
for d in ('host', 'mods', 'launcher', 'instalador'):
    for r, _, fs in os.walk('modding/' + d):
        for f in fs:
            p = (r + '/' + f).replace('\\', '/')
            if not FORA.search(p) and '__pycache__' not in p and not p.endswith(('.bak', '.obj')): copia(p)
copia('source/Castlevania.ico'); copia('source/RMG/LICENSE', 'LICENSE')
for f in os.listdir('modding/instalador/repositorio') if os.path.isdir('modding/instalador/repositorio') else (): shutil.copyfile('modding/instalador/repositorio/' + f, R + '/' + {'gitignore': '.gitignore', 'gitattributes': '.gitattributes'}.get(f, f))
shutil.rmtree(R + '/modding/instalador/repositorio', ignore_errors=True)
for f in ('toca_do_tatu.png', 'spacefarer_selo.png'): copia('assets/' + f)
ruim = []; total = 0
for r, ds, fs in os.walk(R):
    if '.git' in ds: ds.remove('.git')
    for f in fs:
        p = r + '/' + f; b = ler(p); total += len(b)
        if len(b) > 25 << 20 or re.search(rb'C:[\\/]+Users[\\/]+\w|' + os.environ['USERNAME'].encode(), b, re.I) or re.search(r'\.(z64|n64|v64|hts|htc|mpk)$', f, re.I) or any(rom[o:o + 48] in b for o in range(0x1000, len(rom) - 48, 0x10000) if len(set(rom[o:o + 48])) > 20): ruim.append(p)
print('repositorio %.1f MB, arquivos com problema: %s' % (total / 1048576, ruim))

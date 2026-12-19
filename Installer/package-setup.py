import hashlib, subprocess, sys, shutil
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
src=Path(__file__).resolve().parent
project=src.parent
build, ancillary, out=map(lambda p:Path(p).resolve(),sys.argv[1:4])
out.mkdir(parents=True,exist_ok=True)
payload=out/"payload.zip"
standalone=build/"Standalone/PrimoCSNam.exe"
bundle=build/"VST3/PrimoCSNam.vst3"
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()
with ZipFile(payload,"w",compression=ZIP_DEFLATED,compresslevel=4) as z, ZipFile(ancillary) as original:
    for n in original.namelist():
        if n.startswith(("Database/","SSL360/","PrimoCSNam.vst3/Licenses/")) and not n.endswith("/"):
            override=project/"Resources/Presets"/Path(n).name
            if n.startswith("Database/") and override.is_file(): z.write(override,n)
            else: z.writestr(n,original.read(n))
    for p in bundle.rglob("*"):
        if p.is_file():z.write(p,"PrimoCSNam.vst3/"+p.relative_to(bundle).as_posix())
    z.write(standalone,"Standalone/PrimoCSNam.exe")
(out/"payload.sha256").write_text(digest(payload))
(out/"edition.txt").write_text("Full 2.0.0 Alpha - Windows x64",encoding="utf-8")
from os import environ
csc=Path(environ["WINDIR"])/"Microsoft.NET/Framework64/v4.0.30319/csc.exe"
setup=out/"PrimoCSNam-Full-Setup.exe"
subprocess.run([str(csc),"/nologo","/target:winexe","/platform:x64","/optimize+","/codepage:65001","/win32manifest:"+str(src/"setup.manifest"),"/out:"+str(setup),"/reference:System.Windows.Forms.dll","/reference:System.Drawing.dll","/reference:System.IO.Compression.dll","/reference:System.IO.Compression.FileSystem.dll",*["/resource:"+str(out/f)+","+f for f in ["payload.zip","payload.sha256","edition.txt"]],str(src/"Setup.cs")],check=True)
subprocess.run([str(csc),"/nologo","/platform:x64","/out:"+str(out/"VerifySetup.exe"),str(src/"VerifySetup.cs")],check=True)
import uuid
subprocess.run([str(out/"VerifySetup.exe"),str(setup),str(standalone),str(out/("test-"+uuid.uuid4().hex))],check=True)

"""Build an NSIS setup with the compiled effect, guide and matching source.
Run after cmake --build and ctest. Python 3.9+, Windows, NSIS 3 Unicode."""
from pathlib import Path
import hashlib, os, re, shutil, struct, subprocess as sp, sys, zipfile
project=Path(__file__).resolve().parents[1]
ver=re.search(r'project\(LuhGeekyTune VERSION ([\d.]+)',(project/'CMakeLists.txt').read_text())[1]
def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
def compiler():
    options=[os.environ.get('MAKENSIS'),shutil.which('makensis'),
        Path(os.environ['ProgramFiles(x86)'])/'NSIS/makensis.exe',
        Path(os.environ['ProgramFiles'])/'NSIS/makensis.exe']
    options+=sorted((Path(os.environ['LOCALAPPDATA'])/'electron-builder/Cache/nsis').glob('nsis-*/Bin/makensis.exe'),reverse=True)
    for p in options:
        if p and Path(p).is_file():return str(p)
    raise RuntimeError('Set MAKENSIS to the full path of makensis.exe from NSIS 3.')
def source_archive(path,juce):
    with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
        for root,base in [(project,'LuhGeekyTune'),(juce,'deps/JUCE')]:
            for p in sorted(root.rglob('*')):
                rel=p.relative_to(root)
                if any(s in ('__pycache__','.git','renders','out','dist','.vs') or s.startswith('build-') for s in rel.parts):continue
                if p.name in ('sync_stage.py','.sync_state.json') or p.suffix in ('.obj','.pyc','.pdb','.log'):continue
                if p.is_file():z.write(p,base+'/'+rel.as_posix())
        z.writestr('Build-Windows.cmd','@echo off\r\ncd /d "%~dp0"\r\ncall LuhGeekyTune\\Build.cmd\r\nexit /b %ERRORLEVEL%\r\n')
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None and 'deps/JUCE/CMakeLists.txt' in z.namelist()
def build(b,out):
    b=b.resolve();out=out.resolve();out.mkdir(parents=True,exist_ok=True)
    assert not out.is_relative_to(project),'Use a separate output directory.'
    src=Path(re.search(r'JUCE_PATH:PATH=(.+)',(b/'CMakeCache.txt').read_text())[1])
    stage=b/'stage';stage.mkdir(exist_ok=True)
    bundle=b/'LuhGeekyTune_artefacts/Release/VST3/Luh Geeky Tune.vst3'
    dll=bundle/'Contents/x86_64-win/Luh Geeky Tune.vst3'
    for p in [dll,project/'COPYING.txt',project/'Quick-Start.txt',b/'shots/welcome.bmp']:
        shutil.copyfile(p,stage/p.name)
    icon=(b/'shots/icon.png').read_bytes()
    # Windows Vista and newer support PNG frames in ICO files.
    (stage/'mark.ico').write_bytes(struct.pack('<HHHBBBBHHII',0,1,1,0,0,0,0,1,32,len(icon),22)+icon)
    source_archive(stage/'LuhGeekyTune-Source.zip',src)
    size=sum((stage/p).stat().st_size for p in ('Luh Geeky Tune.vst3','COPYING.txt','LuhGeekyTune-Source.zip','Quick-Start.txt'))//1024+128
    exe=out/f'LuhGeekyTune-Setup-{ver}-x64.exe'
    base=[compiler(),'/V2','/DVERSION='+ver,'/DSTAGE='+str(stage),'/DSIZEKB='+str(size)]
    script=str(project/'installer/LuhGeekyTune.nsi')
    sp.run(base+['/DDEST='+str(exe),script],check=True)
    print(exe.name,exe.stat().st_size,digest(exe))
    print('VST3',dll.stat().st_size,digest(dll))
    print('Source',digest(stage/'LuhGeekyTune-Source.zip'))
    if '--sandbox-test' in sys.argv:
        # Exercise the actual file layout and uninstall code with no elevation,
        # outside the system plug-in folder. No registry actions in this build.
        import tempfile,time
        box=Path(tempfile.mkdtemp(dir=b,prefix='install-test-')).resolve()
        if not box.is_relative_to(b):raise RuntimeError('Unexpected test path')
        test=box/'Setup-test.exe'
        sp.run(base+['/DDEST='+str(test),'/DTEST_ROOT='+str(box),script],check=True)
        sp.run([str(test),'/S'],check=True,timeout=90)
        installed=box/'VST3/Luh Geeky Tune.vst3'
        assert digest(installed/'Contents/x86_64-win/Luh Geeky Tune.vst3')==digest(dll)
        for name in ['COPYING.txt','LuhGeekyTune-Source.zip','Quick-Start.txt']:
            assert digest(box/'LuhGeekyTune'/name)==digest(stage/name)
        sp.run([str(b/'WinHost_artefacts/Release/WinHost.exe'),str(installed)],check=True,timeout=60)
        canary=box/'LuhGeekyTune/keep.txt'
        canary.write_text('Unrelated file')
        uninstall=box/'LuhGeekyTune/Uninstall.exe'
        sp.run([str(uninstall),'/S'],check=True,timeout=60)
        for _ in range(100):
            if not (installed.exists() or uninstall.exists()):break
            time.sleep(.1)
        assert not installed.exists() and not uninstall.exists() and canary.read_text()=='Unrelated file'
        print('PASS staged installation, plugin scan, processing, removal and preservation of unrelated files')
if __name__=='__main__':build(Path(sys.argv[1]),Path(sys.argv[2]))


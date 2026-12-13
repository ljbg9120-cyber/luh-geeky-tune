"""Build the macOS installer: the universal VST3, Audio Unit and standalone app in a
.pkg inside a .dmg, with the quick start, GPLv3 text, matching source and an uninstaller.
Run on macOS after cmake --build and ctest. Python 3.9+ and the Xcode command line tools.

usage: build_macos.py <build-dir> <out-dir> [--install-test]

--install-test installs the package on this Mac with sudo, checks every installed file,
loads the installed VST3 and Audio Unit (also as Intel code under Rosetta when available),
runs auval and optionally pluginval, then runs the uninstaller and checks that only this
product's files went away. Use it on a disposable machine such as a CI runner.

Signing is optional. Without settings the bundles are ad-hoc signed, which Apple Silicon
requires, and the package is unsigned. From the environment:
  MACOS_SIGN_APP        Developer ID Application identity for the bundles and disk image
  MACOS_SIGN_INSTALLER  Developer ID Installer identity for the package
  MACOS_NOTARY_PROFILE  notarytool keychain profile. Notarizes and staples when set.
  PLUGINVAL             Path to a pluginval binary for --install-test
"""
from pathlib import Path
import hashlib, os, plistlib, re, shutil, subprocess as sp, sys, tempfile, time

here = Path(__file__).resolve().parent
project = here.parents[1]
sys.path.insert(0, str(here.parent))
import build as common  # Windows installer script: version and source archive

ver = common.ver
NAME = 'Luh Geeky Tune'
ID = 'audio.nightcircuit.luhgeekytune'
AU_CODES = ('aumf', 'LgTn', 'Ngct')  # type, subtype, manufacturer
SUPPORT = Path('/Library/Application Support/LuhGeekyTune')
UNINSTALLER = f'Uninstall {NAME}.command'
# Component package, built bundle folder, bundle name, install location.
BUNDLES = [
    ('vst3', 'VST3', NAME + '.vst3', Path('/Library/Audio/Plug-Ins/VST3')),
    ('au', 'AU', NAME + '.component', Path('/Library/Audio/Plug-Ins/Components')),
    ('app', 'Standalone', NAME + '.app', Path('/Applications')),
]
SUPPORT_FILES = ['Quick-Start.txt', 'COPYING.txt', 'LuhGeekyTune-Source.zip', UNINSTALLER]


def run(*args, **kw):
    args = [str(a) for a in args]
    print('$', ' '.join(a if ' ' not in a else repr(a) for a in args), flush=True)
    return sp.run(args, check=True, **kw)


def output(*args):
    return sp.run([str(a) for a in args], check=True, capture_output=True, text=True).stdout


def retry(*args, attempts=4):
    # hdiutil and notarytool occasionally fail with transient "resource busy" or network errors.
    for i in range(attempts):
        try:
            return run(*args)
        except sp.CalledProcessError:
            if i == attempts - 1:
                raise
            time.sleep(5 * (i + 1))


def digest(path):
    """SHA-256 of a file, or of a bundle's relative paths, modes and contents."""
    h = hashlib.sha256()
    path = Path(path)
    if path.is_file():
        h.update(path.read_bytes())
        return h.hexdigest()
    for p in sorted(path.rglob('*')):
        rel = p.relative_to(path).as_posix()
        if p.is_symlink():
            h.update(f'L {rel} {os.readlink(p)}\n'.encode())
        elif p.is_file():
            h.update(f'F {rel} {p.stat().st_mode & 0o777:o}\n'.encode())
            h.update(p.read_bytes())
    return h.hexdigest()


def text_page(name):
    return (here / 'pages' / name).read_text(encoding='utf8').replace('@VERSION@', ver)


def rtf(page):
    """Plain text with '# ' headings to RTF. No colours are set, so Installer shows it
    in the system text colour in both light and dark appearance."""
    def esc(s):
        out = []
        for ch in s:
            if ch in '\\{}':
                out.append('\\' + ch)
            elif ord(ch) > 127:
                code = ord(ch)
                out.append(f'\\u{code if code < 32768 else code - 65536}?')
            else:
                out.append(ch)
        return ''.join(out)
    body = []
    for para in page.strip().split('\n\n'):
        para = para.strip()
        if para.startswith('# '):
            title, _, rest = para[2:].partition('\n')
            body.append(r'{\b\fs30 ' + esc(title) + r'}\par\par')
            para = rest.strip()
            if not para:
                continue
        body.append(esc(para.replace('\n', ' ')) + r'\par\par')
    return ('{\\rtf1\\ansi\\ansicpg1252\\cocoartf2580{\\fonttbl\\f0\\fswiss\\fcharset0 Helvetica;}'
            '\\f0\\fs24\\sa60\n' + '\n'.join(body) + '\n}\n')


def check_bundle(bundle):
    info = plistlib.loads((bundle / 'Contents/Info.plist').read_bytes())
    binary = bundle / 'Contents/MacOS' / info['CFBundleExecutable']
    archs = set(output('lipo', '-archs', binary).split())
    assert {'arm64', 'x86_64'} <= archs, f'{bundle.name} is not universal: {archs}'
    assert info['CFBundleIdentifier'] == ID, info['CFBundleIdentifier']
    assert info.get('CFBundleShortVersionString') == ver, info.get('CFBundleShortVersionString')
    if bundle.suffix == '.component':
        comp = info['AudioComponents'][0]
        assert (comp['type'], comp['subtype'], comp['manufacturer']) == AU_CODES, comp
    if bundle.suffix == '.app':
        assert info.get('NSMicrophoneUsageDescription'), 'standalone app lacks a microphone usage description'
    print(f'  {bundle.name}: {" + ".join(sorted(archs))}, {info["CFBundleIdentifier"]} {ver}')
    return info


def add_icon(app, png, work):
    """Give the standalone app the visor icon rendered by the Preview test."""
    iconset = work / 'AppIcon.iconset'
    shutil.rmtree(iconset, ignore_errors=True)
    iconset.mkdir()
    for size in (16, 32, 128, 256, 512):
        for scale in (1, 2):
            name = f'icon_{size}x{size}{"@2x" if scale == 2 else ""}.png'
            run('sips', '-z', size * scale, size * scale, png, '--out', iconset / name, stdout=sp.DEVNULL)
    run('iconutil', '-c', 'icns', iconset, '-o', app / 'Contents/Resources/AppIcon.icns')
    info_path = app / 'Contents/Info.plist'
    info = plistlib.loads(info_path.read_bytes())
    info['CFBundleIconFile'] = 'AppIcon'
    info_path.write_bytes(plistlib.dumps(info))


def sign(path, identity, entitlements=None):
    if identity == '-':
        run('codesign', '--force', '--sign', '-', '--timestamp=none', path)
    else:
        extra = ['--entitlements', entitlements] if entitlements else []
        run('codesign', '--force', '--sign', identity, '--options', 'runtime', '--timestamp', *extra, path)
    run('codesign', '--verify', '--strict', '--verbose=2', path)


def notarize(path, profile):
    retry('xcrun', 'notarytool', 'submit', path, '--keychain-profile', profile, '--wait')
    run('xcrun', 'stapler', 'staple', path)
    run('xcrun', 'stapler', 'validate', path)


def write_script(path, body):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('#!/bin/bash\n' + body.strip() + '\nexit 0\n')
    path.chmod(0o755)


def component(work, pkgs, part, root, location, scripts=None):
    plist = work / f'{part}.plist'
    run('pkgbuild', '--analyze', '--root', root, plist)
    entries = plistlib.loads(plist.read_bytes())
    for e in entries:
        # Without this, Installer looks for any bundle with the same identifier on the disk
        # (the VST3, AU and app share one) and installs over it wherever it happens to be.
        e['BundleIsRelocatable'] = False
        e['BundleIsVersionChecked'] = False
        e['BundleOverwriteAction'] = 'upgrade'
        e['BundleHasStrictIdentifier'] = True
    plist.write_bytes(plistlib.dumps(entries))
    args = ['pkgbuild', '--root', root, '--identifier', f'{ID}.{part}', '--version', ver,
            '--install-location', location, '--ownership', 'recommended']
    if entries:
        args += ['--component-plist', plist]
    if scripts:
        args += ['--scripts', scripts]
    run(*args, pkgs / f'{part}.pkg')


def build(b, out):
    b = b.resolve()
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    assert sys.platform == 'darwin', 'Run this on macOS.'
    artefacts = b / 'LuhGeekyTune_artefacts/Release'
    shots = b / 'shots'
    juce = Path(re.search(r'JUCE_PATH:PATH=(.+)', (b / 'CMakeCache.txt').read_text())[1].strip())
    identity = os.environ.get('MACOS_SIGN_APP') or '-'
    installer_identity = os.environ.get('MACOS_SIGN_INSTALLER')
    profile = os.environ.get('MACOS_NOTARY_PROFILE')
    if profile and (identity == '-' or not installer_identity):
        raise RuntimeError('Notarization needs MACOS_SIGN_APP and MACOS_SIGN_INSTALLER identities.')

    work = b / 'macos-installer'
    shutil.rmtree(work, ignore_errors=True)
    roots, scripts, pkgs, resources = (work / n for n in ('roots', 'scripts', 'pkgs', 'resources'))
    for d in (roots, scripts, pkgs, resources):
        d.mkdir(parents=True)

    print('Bundles')
    staged = {}
    for part, folder, bundle, location in BUNDLES:
        built = artefacts / folder / bundle
        check_bundle(built)
        dest = roots / part / bundle
        run('ditto', '--norsrc', '--noextattr', built, dest)
        if part == 'app':
            add_icon(dest, shots / 'AppIcon-1024.png', work)
        entitlements = None
        if part == 'app' and identity != '-':
            entitlements = work / 'app.entitlements'
            entitlements.write_bytes(plistlib.dumps({'com.apple.security.device.audio-input': True}))
        sign(dest, identity, entitlements)
        staged[part] = dest
        write_script(scripts / part / 'preinstall', f'''
# Remove an earlier copy first so files from an older version cannot linger inside the
# bundle. Only a bundle carrying this product's identifier is touched.
target="${{3%/}}{location}/{bundle}"
if [ -d "$target" ] && [ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$target/Contents/Info.plist" 2>/dev/null)" = "{ID}" ]; then
    /bin/rm -rf "$target"
fi''')
    write_script(scripts / 'au' / 'postinstall', '''
# Refresh the Audio Unit cache so hosts list the plug-in without logging out.
/usr/bin/killall -9 AudioComponentRegistrar >/dev/null 2>&1''')

    print('Guide, license, source and uninstaller')
    support = roots / 'support'
    support.mkdir()
    (support / 'Quick-Start.txt').write_text(text_page('../Quick-Start.txt'), encoding='utf8')
    shutil.copyfile(project / 'COPYING.txt', support / 'COPYING.txt')
    common.source_archive(support / 'LuhGeekyTune-Source.zip', juce)
    import zipfile
    with zipfile.ZipFile(support / 'LuhGeekyTune-Source.zip', 'a', zipfile.ZIP_DEFLATED) as z:
        info = zipfile.ZipInfo('Build-macOS.command', date_time=(2026, 1, 1, 0, 0, 0))
        info.external_attr = (0o100755 & 0xFFFF) << 16
        z.writestr(info, '#!/bin/bash\ncd "$(dirname "$0")" && exec ./LuhGeekyTune/Build-macOS.sh "$@"\n')
    shutil.copyfile(here / 'uninstall.command', support / UNINSTALLER)
    (support / UNINSTALLER).chmod(0o755)
    for f in support.iterdir():
        if f.suffix != '.command':
            f.chmod(0o644)

    print('Component packages')
    for part, _, _, location in BUNDLES:
        component(work, pkgs, part, roots / part, location, scripts / part)
    component(work, pkgs, 'support', support, SUPPORT)

    print('Installer pages and artwork')
    for page in ('welcome', 'readme', 'conclusion'):
        (resources / f'{page}.rtf').write_text(rtf(text_page(f'{page}.txt')), encoding='ascii')
    run('tiffutil', '-cathidpicheck', shots / 'installer-badge.png', shots / 'installer-badge@2x.png',
        '-out', resources / 'background.tiff')
    distribution = work / 'distribution.xml'
    distribution.write_text((here / 'distribution.xml').read_text().replace('@VERSION@', ver).replace('@ID@', ID))

    product = out / f'LuhGeekyTune-{ver}-macOS.pkg'
    args = ['productbuild', '--distribution', distribution, '--resources', resources, '--package-path', pkgs]
    if installer_identity:
        args += ['--sign', installer_identity, '--timestamp']
    run(*args, product)
    if profile:
        notarize(product, profile)
    verify_package(product, staged, work)

    print('Disk image')
    dmg_root = work / 'dmg'
    dmg_root.mkdir()
    shutil.copyfile(product, dmg_root / f'Install {NAME}.pkg')
    readme = text_page('dmg-readme.txt').replace('@PKGSHA@', digest(product))
    if installer_identity:
        readme = re.sub(r'\n   This installer is not signed.*?Control-click.*?Open, then Open\.\n', '\n', readme, flags=re.S)
    (dmg_root / 'Read Me First.txt').write_text(readme, encoding='utf8')
    dmg = out / f'LuhGeekyTune-{ver}-macOS.dmg'
    dmg.unlink(missing_ok=True)
    retry('hdiutil', 'create', '-volname', f'{NAME} {ver}', '-srcfolder', dmg_root, '-fs', 'HFS+',
          '-format', 'UDZO', '-imagekey', 'zlib-level=9', '-ov', dmg)
    if identity != '-':
        run('codesign', '--force', '--sign', identity, '--timestamp', dmg)
        if profile:
            notarize(dmg, profile)
    run('hdiutil', 'verify', dmg)
    verify_dmg(dmg, product)

    sums = out / 'SHA256SUMS-macOS.txt'
    sums.write_text(''.join(f'{digest(p)}  {p.name}\n' for p in (dmg, product)))
    print(sums.read_text(), end='')
    for p in (dmg, product):
        print(p.name, p.stat().st_size)
    if '--install-test' in sys.argv:
        install_test(b, product, staged, out)
    return dmg, product


def verify_package(product, staged, work):
    """Expand the finished package and compare every payload with what was signed here."""
    expanded = work / 'expanded'
    shutil.rmtree(expanded, ignore_errors=True)
    run('pkgutil', '--expand-full', product, expanded)
    for part, _, bundle, _ in BUNDLES:
        payload = expanded / f'{part}.pkg' / 'Payload' / bundle
        assert digest(payload) == digest(staged[part]), f'{part} payload differs from the signed bundle'
        run('codesign', '--verify', '--strict', '--verbose=2', payload)
    names = sorted(p.name for p in (expanded / 'support.pkg' / 'Payload').iterdir())
    assert names == sorted(SUPPORT_FILES), names
    dist = (expanded / 'Distribution').read_text()
    assert 'hostArchitectures="arm64,x86_64"' in dist
    print('PASS package payloads match the signed bundles')


def verify_dmg(dmg, product):
    mount = Path(tempfile.mkdtemp(prefix='lgt-dmg-'))
    run('hdiutil', 'attach', dmg, '-nobrowse', '-readonly', '-mountpoint', mount)
    try:
        names = sorted(p.name for p in mount.iterdir() if not p.name.startswith('.'))
        assert names == sorted([f'Install {NAME}.pkg', 'Read Me First.txt']), names
        assert digest(mount / f'Install {NAME}.pkg') == digest(product)
    finally:
        retry('hdiutil', 'detach', mount)
    print('PASS disk image contents')


def install_test(b, product, staged, out):
    """Real installation on this Mac, then removal. For disposable machines only."""
    logs = out / 'install-test'
    logs.mkdir(exist_ok=True)
    host = b / 'WinHost_artefacts/Release/WinHost'
    sudo = ['sudo', '-n']
    run(*sudo, 'true')
    installed = {part: location / bundle for part, _, bundle, location in BUNDLES}
    for p in list(installed.values()) + [SUPPORT]:
        assert not p.exists(), f'{p} already exists. Use a clean machine.'
    rosetta = sp.run(['arch', '-x86_64', '/usr/bin/true'], capture_output=True).returncode == 0
    print('Rosetta available' if rosetta else 'Rosetta not installed: Intel slices are checked with lipo only')
    presets = Path.home() / 'Documents/LuhGeekyTune/Presets'
    canary_preset = presets / 'Install test.lgtpreset'
    preset_existed = canary_preset.exists()
    if not preset_existed:
        presets.mkdir(parents=True, exist_ok=True)
        canary_preset.write_text('{"format":"LuhGeekyTune.1"}')

    def plugin_checks(arch):
        prefix = ['arch', f'-{arch}']
        for part in ('vst3', 'au'):
            log = logs / f'host-{part}-{arch}.txt'
            with log.open('w') as f:
                result = sp.run(prefix + [str(host), str(installed[part])], stdout=f, stderr=sp.STDOUT, timeout=600)
            print(log.read_text(), end='')
            assert result.returncode == 0, f'Test host failed for the installed {part} ({arch})'
        log = logs / f'auval-{arch}.txt'
        with log.open('w') as f:
            result = sp.run(prefix + ['auval', '-strict', '-v', *AU_CODES], stdout=f, stderr=sp.STDOUT, timeout=600)
        tail = log.read_text().strip().splitlines()[-3:]
        print(f'auval ({arch}):', ' | '.join(tail))
        assert result.returncode == 0 and 'AU VALIDATION SUCCEEDED' in log.read_text(), f'auval failed ({arch})'

    try:
        print('Install with default choices')
        run(*sudo, 'installer', '-pkg', product, '-target', '/')
        for part, path in installed.items():
            assert digest(path) == digest(staged[part]), f'Installed {part} differs from the package'
            run('codesign', '--verify', '--strict', path)
            info = output('pkgutil', '--pkg-info', f'{ID}.{part}')
            assert f'version: {ver}' in info, info
            assert not output('xattr', path).strip() or 'quarantine' not in output('xattr', path)
        assert sorted(p.name for p in SUPPORT.iterdir()) == sorted(SUPPORT_FILES)
        assert os.access(SUPPORT / UNINSTALLER, os.X_OK)
        for path in [*installed.values(), *(SUPPORT / n for n in SUPPORT_FILES)]:
            st = path.stat()
            assert st.st_uid == 0, f'{path} is not owned by root'
        print('PASS installed files, signatures, ownership and receipts')

        sp.run(['killall', '-9', 'AudioComponentRegistrar'], capture_output=True)
        time.sleep(2)
        listing = output('auval', '-a')
        assert ' '.join(AU_CODES) in listing, 'Audio Unit is not registered after installation'
        plugin_checks('arm64')
        if rosetta:
            plugin_checks('x86_64')
        print('PASS installed VST3 and Audio Unit load, process and validate')

        pluginval = os.environ.get('PLUGINVAL')
        if pluginval:
            for part in ('vst3', 'au'):
                log = logs / f'pluginval-{part}.txt'
                with log.open('w') as f:
                    result = sp.run([pluginval, '--strictness-level', '10', '--skip-gui-tests', '--validate-in-process',
                                     '--timeout-ms', '900000', '--validate', str(installed[part])],
                                    stdout=f, stderr=sp.STDOUT, timeout=1800)
                print(f'pluginval {part}:', ' | '.join(log.read_text().strip().splitlines()[-2:]))
                assert result.returncode == 0, f'pluginval failed for the {part}'
            print('PASS pluginval strictness 10 for VST3 and Audio Unit')

        # The standalone app must start and keep running. Audio input may wait for a
        # microphone permission answer, which is fine here.
        exe = installed['app'] / 'Contents/MacOS' / NAME
        proc = sp.Popen([str(exe)], stdout=sp.DEVNULL, stderr=sp.DEVNULL)
        time.sleep(8)
        alive = proc.poll() is None
        proc.terminate()
        try:
            proc.wait(10)
        except sp.TimeoutExpired:
            proc.kill()
        assert alive, f'Standalone app exited early with {proc.returncode}'
        print('PASS standalone app starts')

        canary = SUPPORT / 'keep.txt'
        run(*sudo, 'sh', '-c', f'echo "Unrelated file" > "{canary}"')
        run(*sudo, SUPPORT / UNINSTALLER, '--yes')
        for path in installed.values():
            assert not path.exists(), f'{path} was not removed'
        assert sorted(p.name for p in SUPPORT.iterdir()) == ['keep.txt'] and canary.read_text().strip() == 'Unrelated file'
        assert canary_preset.exists(), 'The uninstaller removed a saved preset'
        receipts = output('pkgutil', '--pkgs')
        assert ID not in receipts, receipts
        run(*sudo, 'rm', '-f', canary)
        run(*sudo, 'rmdir', SUPPORT)
        print('PASS uninstaller removed this product only and kept saved presets')

        print('Install without the standalone app')
        changes = logs / 'choices.plist'
        changes.write_bytes(plistlib.dumps([{'choiceIdentifier': 'app', 'choiceAttribute': 'selected', 'attributeSetting': 0}]))
        run(*sudo, 'installer', '-applyChoiceChangesXML', changes, '-pkg', product, '-target', '/')
        assert installed['vst3'].exists() and installed['au'].exists() and not installed['app'].exists()
        run(*sudo, SUPPORT / UNINSTALLER, '--yes')
        assert not any(p.exists() for p in installed.values()) and not SUPPORT.exists()
        assert ID not in output('pkgutil', '--pkgs')
        print('PASS optional standalone choice and second removal')
    finally:
        if not preset_existed:
            canary_preset.unlink(missing_ok=True)
            for d in (presets, presets.parent):
                try:
                    d.rmdir()
                except OSError:
                    pass


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    build(Path(sys.argv[1]), Path(sys.argv[2]))

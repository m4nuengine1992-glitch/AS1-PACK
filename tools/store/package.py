#!/usr/bin/env python3
"""Makes the packages (MSIX) for the Microsoft Store, one for 64 and one for 32 bit. Both go into the same submission.
They are not signed: the Store does that. Needs Pillow, cmake and either makeappx (Windows SDK) or makemsix
(github.com/microsoft/msix-packaging, ./makelinux.sh --pack).

  package.py --exe64 "AS1 PAC 64 Bit.exe" --exe32 "AS1 PAC 32 Bit.exe" --out <folder> --tool <makeappx or makemsix>
             --name <Package/Identity/Name> --publisher <Package/Identity/Publisher> --publisher-name <PublisherDisplayName>
             --display-name <reserved app name>

Name, publisher and publisher name are shown in Partner Center under Product identity, the reserved app name under Manage app names.
All four have to match it to the letter."""
import argparse, pathlib, re, shutil, struct, subprocess, sys, tempfile
from xml.sax.saxutils import escape
from PIL import Image

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
MACHINES = {'x64': 0x8664, 'x86': 0x14c}

def store_version(text):
    """The Store wants four numbers, the first at least 1 and the last 0. 0.71.0 becomes 1.71.0.0 and 1.0.0 becomes 2.0.0.0, so it always grows."""
    major, minor, patch = (int(n) for n in text.split('.'))
    return f'{major + 1}.{minor}.{patch}.0'

def machine(exe):
    data = exe.read_bytes()[:4096]
    return struct.unpack_from('<H', data, struct.unpack_from('<I', data, 0x3c)[0] + 4)[0]

def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('exe64', 'exe32', 'out', 'tool', 'name', 'publisher', 'publisher-name', 'display-name'):
        p.add_argument('--' + name, required=True)
    a = p.parse_args()

    if not a.publisher.startswith('CN='):
        sys.exit('--publisher starts with CN=, see Product identity in Partner Center.')

    version = re.search(r'project\(M4NUDAW VERSION ([\d.]+)', (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8')).group(1)
    out = pathlib.Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    icon = Image.open(ROOT / 'assets/icon.png').convert('RGBA')

    for arch, exe in (('x64', pathlib.Path(a.exe64)), ('x86', pathlib.Path(a.exe32))):
        if machine(exe) != MACHINES[arch]:
            sys.exit(f'{exe} is not a program for {arch}.')

        # The rule for everything that is handed out: no ASIO.
        subprocess.run(['cmake', f'-DEXE={exe.resolve()}', '-P', str(ROOT / 'tools/no-asio.cmake')], check=True)
        # The number inside the program has to be the one the package gets.
        if '\0'.join(version).encode() not in exe.read_bytes():
            sys.exit(f'{exe} is not version {version}.')

        with tempfile.TemporaryDirectory() as folder:
            content = pathlib.Path(folder)
            (content / 'Assets').mkdir()
            shutil.copy(exe, content / 'AS1 PAC.exe')
            shutil.copy(ROOT / 'Lizenzen.txt', content)

            for name, size in (('StoreLogo', 50), ('Square44x44Logo', 44), ('Square150x150Logo', 150)):
                icon.resize((size, size), Image.LANCZOS).save(content / f'Assets/{name}.png')

            manifest = (HERE / 'AppxManifest.xml').read_text(encoding='utf-8')
            for key, value in (('NAME', a.name), ('PUBLISHER', a.publisher), ('PUBLISHER_NAME', a.publisher_name), ('DISPLAY_NAME', a.display_name),
                               ('VERSION', store_version(version)), ('ARCH', arch)):
                manifest = manifest.replace(f'@{key}@', escape(value, {'"': '&quot;'}))
            (content / 'AppxManifest.xml').write_text(manifest, encoding='utf-8')

            package = out / f'AS1-PAC-{version}-{arch}.msix'
            package.unlink(missing_ok=True)
            is_sdk = 'makeappx' in pathlib.Path(a.tool).name.lower()
            subprocess.run([a.tool, 'pack', *(('/o', '/d') if is_sdk else ('-d',)), str(content), '/p' if is_sdk else '-p', str(package)], check=True)
            print(package, package.stat().st_size)

if __name__ == '__main__':
    main()

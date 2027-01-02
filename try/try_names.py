import base64, ctypes, glob, io, os, shutil, subprocess, sys, time, zipfile
from ctypes import wintypes
from pathlib import Path
from PIL import ImageGrab
import windows_update_check as w
from windows_click_check import SW_MAXIMIZE, click, load, main_window, set_resolution
say = lambda *a: print(*a, flush=True)
def shot(what):
    img = ImageGrab.grab(); img.thumbnail((1280, 720)); b = io.BytesIO(); img.convert('RGB').save(b, 'JPEG', quality=55)
    say(f'SHOT {what} {base64.b64encode(b.getvalue()).decode()}')
os.environ.update(GALLIUM_DRIVER='llvmpipe', AESTRA_FIRST_RUN='0'); os.environ.pop('HOME', None)

say('=== the fixed updater alone, without the Visual C++ runtime')
app = Path(os.environ['USERPROFILE']) / 'Łukasz 音楽' / 'Aestra'; app.mkdir(parents=True)
with zipfile.ZipFile(glob.glob('dl/**/*.zip', recursive=True)[0]) as z: z.extractall(app)
up = Path(os.environ['RUNNER_TEMP']) / 'alone'; up.mkdir(); shutil.copy(app / 'AestraUpdater.exe', up)
sysdir = Path(os.environ['WINDIR']) / 'System32'
run = lambda: hex(subprocess.run([str(up / 'AestraUpdater.exe')], cwd=up, timeout=60, env={'SystemRoot': os.environ['WINDIR'], 'PATH': str(sysdir)}).returncode & 0xffffffff)
ctypes.windll.kernel32.SetErrorMode(0x8003)
moved = []
for n in ('msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll'): os.rename(sysdir / n, sysdir / (n + '.away')); moved.append(n)
code = run()
for n in moved: os.rename(sysdir / (n + '.away'), sysdir / n)
say('exit', code, '(0x40 = it ran and asked for its arguments)')

say('=== a folder name that the old code page cannot spell, from Settings')
package = (app / 'Aestra.exe').read_bytes()
shutil.copy('update-check/Aestra.exe', app / 'Aestra.exe'); (app / 'песня.aes').write_bytes(b'song')
home = app.parent / 'AppData'
for v, d in (('APPDATA', 'Roaming'), ('LOCALAPPDATA', 'Local'), ('TEMP', 'Local/Temp'), ('TMP', 'Local/Temp')):
    (home / d).mkdir(parents=True, exist_ok=True); os.environ[v] = str(home / d)
work = Path(os.environ['RUNNER_TEMP']) / 'update-check'; work.mkdir()
w.serve(Path('update-check/feed'), work)
user, gdi = load(); user.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4)); set_resolution(user, 1920, 1080); time.sleep(2)
def window():
    h = w.wait_for(lambda: next((h for p in w.processes('Aestra.exe') if (h := main_window(user, p))), None), 40); time.sleep(12)
    user.SetForegroundWindow(h); user.ShowWindow(h, SW_MAXIMIZE); time.sleep(3); r = wintypes.RECT(); user.GetWindowRect(h, ctypes.byref(r)); return r
subprocess.Popen([str(app / 'Aestra.exe')], cwd=app)
r = window(); x, y = (r.left + r.right) // 2 - 470, (r.top + r.bottom) // 2 - 310
click(user, r.right - 155, r.top + 16); click(user, x + 98, y + 200); click(user, x + 863, y + 98); time.sleep(3)
click(user, x + 833, y + 156); staged = Path(f'{app}.new')
say('staged', w.wait_for(lambda: (staged / 'Aestra.exe').is_file(), 60)); time.sleep(4); shot('ready')
old = set(w.processes('Aestra.exe')); click(user, x + 833, y + 156)
say('closed', w.wait_for(lambda: not old & set(w.processes('Aestra.exe')), 30)); say('open again', w.wait_for(lambda: w.processes('Aestra.exe'), 40))
window(); shot('after')
say('RESULT new program:', (app / 'Aestra.exe').read_bytes() == package, 'song kept:', (app / 'песня.aes').is_file())
say('\n'.join(l for l in w.log().splitlines() if 'pdate' in l or 'Build' in l or 'ERROR' in l)[:2000])

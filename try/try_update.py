import base64, ctypes, glob, hashlib, io, json, os, shutil, subprocess, sys, time
from ctypes import wintypes
from pathlib import Path
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'tools', 'ci'))
import windows_click_check as wcc
from PIL import ImageGrab

app = Path(os.environ['LOCALAPPDATA']) / 'Programs' / 'Aestra'
lnk = Path(os.environ['APPDATA']) / 'Microsoft/Windows/Start Menu/Programs/Aestra.lnk'
data = Path(os.environ['APPDATA']) / 'Aestra'
logs = Path(os.environ['LOCALAPPDATA']) / 'Aestra' / 'logs'
os.environ.update(GALLIUM_DRIVER='llvmpipe', AESTRA_FIRST_RUN='0'); os.environ.pop('HOME', None)
say = lambda *a: print(*a, flush=True)
user, gdi = wcc.load()
user.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
say('resolution', wcc.set_resolution(user, 1920, 1080)); time.sleep(2)

def shot(what):
    img = ImageGrab.grab(); img.thumbnail((1280, 720)); b = io.BytesIO(); img.convert('RGB').save(b, 'JPEG', quality=55)
    say(f'SHOT {what} {base64.b64encode(b.getvalue()).decode()}')

def pids(name):
    out = subprocess.run(['tasklist', '/FI', f'IMAGENAME eq {name}', '/FO', 'CSV', '/NH'], capture_output=True, text=True).stdout
    return [int(l.split('","')[1]) for l in out.splitlines() if l.startswith('"')]

def version():
    log = max(logs.glob('aestra-*.log'), key=lambda p: p.stat().st_mtime, default=None)
    return next((l.split('Build: ')[1] for l in log.read_text(errors='replace').splitlines() if 'Build: ' in l), '?') if log else 'no log'

def click(x, y):
    user.SetCursorPos(x - 4, y); time.sleep(.15); user.SetCursorPos(x, y); time.sleep(.3)
    user.mouse_event(2, 0, 0, 0, None); time.sleep(.09); user.mouse_event(4, 0, 0, 0, None); time.sleep(1.5)

def kill():
    for n in ('Aestra.exe', 'AestraUpdater.exe', 'AestraCrashHelper.exe'): subprocess.run(['taskkill', '/F', '/IM', n], capture_output=True)
    time.sleep(3)

def scenario(title, start):
    say(f'\n=== {title}')
    kill()
    for d in (app, Path(str(app) + '.old'), Path(str(app) + '.new'), data): shutil.rmtree(d, ignore_errors=True)
    for t in Path(os.environ['TEMP']).glob('aestra-updater-*'): shutil.rmtree(t, ignore_errors=True)
    subprocess.run([glob.glob('old/**/*setup.exe', recursive=True)[0], '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART'], check=True)
    before = hashlib.sha256((app / 'Aestra.exe').read_bytes()).hexdigest()
    start()
    for _ in range(40):
        time.sleep(1)
        p = pids('Aestra.exe')
        hwnd = wcc.main_window(user, p[0]) if p else None
        if hwnd: break
    time.sleep(12)
    p = pids('Aestra.exe')
    if not p: say('Aestra is not running'); shot('not-running'); return
    hwnd = wcc.main_window(user, p[0]) or hwnd
    user.SetForegroundWindow(hwnd); user.ShowWindow(hwnd, 3); time.sleep(3)
    say('started:', version(), 'pid', p[0])
    r = wintypes.RECT(); user.GetWindowRect(hwnd, ctypes.byref(r)); say('window', r.left, r.top, r.right, r.bottom)
    dx, dy = (r.left + r.right) // 2 - 470, (r.top + r.bottom) // 2 - 310
    shot('opened')
    click(r.right - 155, r.top + 16); shot('account')          # the account line opens Settings
    click(dx + 98, dy + 200); click(dx + 863, dy + 98); time.sleep(6); shot('updates-page')
    click(dx + 833, dy + 156)
    staged = Path(str(app) + '.new')
    for _ in range(90):
        time.sleep(1)
        if (staged / 'Aestra.exe').exists(): break
    time.sleep(6); shot('ready')
    say('staged:', staged.exists(), sorted(x.name for x in staged.glob('*'))[:5] if staged.exists() else '')
    t0 = time.time(); click(dx + 833, dy + 156); say('pressed Restart and update')
    last = None
    while time.time() - t0 < 75:
        now = (len(pids('Aestra.exe')), p[0] in pids('Aestra.exe'), len(pids('AestraUpdater.exe')), app.exists(), Path(str(app) + '.old').exists(), staged.exists())
        if now != last: say(f'{time.time()-t0:5.1f}s Aestra running={now[0]} (the old process={now[1]}) updater={now[2]} app={now[3]} .old={now[4]} .new={now[5]}'); last = now
        time.sleep(.3)
    shot('after')
    after = hashlib.sha256((app / 'Aestra.exe').read_bytes()).hexdigest() if (app / 'Aestra.exe').exists() else None
    say('RESULT program changed:', after is not None and after != before, '| now running:', version() if pids('Aestra.exe') else 'nothing')
    for n in data.glob('last-update*'): say(n.name, n.read_text(errors='replace'))
    for log in sorted(logs.glob('aestra-*.log'))[-2:]:
        say('==', log.name); say('\n'.join(l for l in log.read_text(errors='replace').splitlines() if 'pdate' in l or 'Build' in l or 'ERROR' in l)[:2500])

scenario('1. started from the Start menu, as testers do', lambda: os.startfile(str(lnk)))
scenario('2. the same, but Aestra was started in another folder', lambda: subprocess.Popen([str(app / 'Aestra.exe')], cwd=os.environ['USERPROFILE']))
kill()
say('\n=== 3. the updater copied alone, as the app does, on a PC without the Visual C++ runtime')
up = Path(os.environ['RUNNER_TEMP']) / 'alone'; up.mkdir(); shutil.copy(app / 'AestraUpdater.exe', up)
sysdir = Path(os.environ['WINDIR']) / 'System32'
run = lambda cwd: hex(subprocess.run([str(up / 'AestraUpdater.exe')], cwd=cwd, timeout=60).returncode & 0xffffffff)
ctypes.windll.kernel32.SetErrorMode(0x8003)
say('with the runtime: exit', run(up), '(0x40 = it ran and asked for its arguments)')
moved = []
for n in ('msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll'):
    try: os.rename(sysdir / n, sysdir / (n + '.away')); moved.append(n)
    except OSError as e: say('cannot move', n, e)
say('without', moved, ': from its own folder exit', run(up), '| from the app folder exit', run(app), '(0xc0000135 = a DLL is missing)')
for n in moved: os.rename(sysdir / (n + '.away'), sysdir / n)

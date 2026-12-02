#!/usr/bin/env python3
# Drive the FreeBSD loader through the QEMU monitor (headless mode).
# Watches vm/run/console.log for the beastie menu countdown, then:
#   1. sendkey spc (pause countdown)
#   2. sendkey 3   (escape to loader prompt)
#   3. blind-type: set console=comconsole,vidconsole
#   4. blind-type: boot
# The loader displays on serial too, so vm/run/console.log mirrors its state.
import socket, sys, time, os

ROOT = os.path.expanduser("~/projects/freebsd-rtl8723be-oot")
LOG = f"{ROOT}/vm/run/console.log"
MON = f"{ROOT}/vm/run/monitor.sock"

KEYMAP = {' ': 'spc', '=': 'equal', ',': 'comma', '\n': 'ret'}

def mon(cmd):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(5)
    s.connect(MON)
    time.sleep(0.2)
    try:
        s.recv(65536)
        s.sendall((cmd + '\n').encode())
        time.sleep(0.2)
        try:
            s.settimeout(2)
            s.recv(65536)
        except socket.timeout:
            pass
    finally:
        s.close()

def sendtext(text):
    for ch in text:
        mon('sendkey ' + KEYMAP.get(ch, ch))
        time.sleep(0.06)

def tail():
    try:
        with open(LOG, 'rb') as f:
            return f.read()[-2000:].decode('utf-8', 'replace')
    except FileNotFoundError:
        return ''

# wait for the menu countdown to appear
print('waiting for loader menu on serial...', flush=True)
for i in range(120):
    t = tail()
    if 'Autoboot in' in t:
        break
    time.sleep(1)
else:
    print('TIMEOUT waiting for menu'); sys.exit(1)

print('menu seen -> pause + escape to loader prompt', flush=True)
mon('sendkey spc'); time.sleep(0.5)
mon('sendkey 3'); time.sleep(1.0)

print('typing set console=...', flush=True)
sendtext('set console=comconsole,vidconsole\n')
time.sleep(1)
print('typing boot...', flush=True)
sendtext('boot\n')
print('done - watch console.log for kernel boot on serial', flush=True)

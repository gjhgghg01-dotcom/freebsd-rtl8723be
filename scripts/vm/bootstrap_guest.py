#!/usr/bin/env python3
# Native FreeBSD 15.1 VM bootstrap — no host sudo, no image edits from Linux.
# Spawns qemu on a pty, watches the console in real time, drives the loader:
#   menu -> SPACE pause -> 3 (loader prompt)
#   OK> set console="comconsole,vidconsole"
#   OK> boot -s                     # single-user on serial
#   # mount -u -w /  + persistent config (loader.conf, ttys, sysrc, sshd, key)
#   # exit -> multi-user (serial getty ttyu0 + sshd)
# Full transcript -> vm/run/console.log
import os, pty, re, select, subprocess, sys, time, tty, termios

ROOT = os.path.expanduser('~/projects/freebsd-rtl8723be-oot')
DISK = f'{ROOT}/vm/freebsd.qcow2'
LOG = f'{ROOT}/vm/run/console.log'
PUBKEY = open(f'{ROOT}/vm/ssh_key.pub').read().strip()

AVAIL_MB = int(re.search(
    r'^Mem:\s+\d+\s+\d+\s+\d+\s+\d+\s+\d+\s+(\d+)',
    subprocess.run(['free', '-m'], capture_output=True, text=True).stdout,
    re.M).group(1))
GUEST_MB = 1024 if AVAIL_MB >= 1400 else 768
print(f'host available={AVAIL_MB}MB -> guest {GUEST_MB}MB', flush=True)

QEMU = ['qemu-system-x86_64', '-enable-kvm', '-cpu', 'host', '-smp', '2',
        '-m', str(GUEST_MB), '-drive', f'file={DISK},if=virtio,format=qcow2',
        '-device', 'e1000,netdev=n0',
        '-netdev', 'user,id=n0,hostfwd=tcp:127.0.0.1:2222-:22',
        '-nographic', '-serial', 'stdio',
        '-monitor', f'unix:{ROOT}/vm/run/monitor.sock,server=on,wait=off']

master, slave = pty.openpty()
tty.setraw(slave)  # no echo, no line discipline: guest sees exactly our bytes
subprocess.run(['stty', 'size'], capture_output=True)  # noop warmup
p = subprocess.Popen(QEMU, stdin=slave, stdout=slave, stderr=slave,
                     close_fds=True, preexec_fn=os.setsid)
os.close(slave)
logf = open(LOG, 'wb', buffering=0)

DEADLINE = time.time() + 1500
STAGE = 'menu'
cfg_done = False
buf_tail = ''
last_action = time.time()

def send(data, delay=0.15):
    """Type per-character (25ms apart) like a real keyboard, then Enter."""
    time.sleep(delay)
    if isinstance(data, str):
        data = data.encode()
    if data.endswith(b'\n'):
        for ch in data[:-1]:
            os.write(master, bytes([ch])); time.sleep(0.03)
        os.write(master, b'\r')  # CR: serial/console line terminator
    else:
        os.write(master, data)
    time.sleep(delay)

def logline(s):
    print(f'[{time.strftime("%H:%M:%S")}] {s}', flush=True)

while time.time() < DEADLINE and p.poll() is None:
    # re-send Enter if a stage is waiting too long (prompt may have appeared
    # while our earlier CR was consumed by probe output)
    if STAGE in ('suser', 'shprompt') and time.time() - last_action > 12:
        os.write(master, b'\r'); last_action = time.time()
    r, _, _ = select.select([master], [], [], 1.0)
    if not r:
        continue
    try:
        chunk = os.read(master, 65536)
    except OSError:
        break
    if not chunk:
        break
    logf.write(chunk)
    buf_tail = (buf_tail + chunk.decode('utf-8', 'replace'))[-4000:]
    text = re.sub(r'\x1b\[[0-9;]*[a-zA-Z]', '', buf_tail)

    if STAGE == 'menu' and 'Autoboot in' in text:
        logline('menu detected -> pause + loader prompt')
        send(' '); time.sleep(1.0)
        send('3'); STAGE = 'okprompt'
        buf_tail = ''
    elif STAGE == 'okprompt' and re.search(r'\nOK ', text):
        logline('loader prompt -> set console + boot -s')
        send('set console="comconsole,vidconsole"\n'); time.sleep(1.0)
        send('boot -s\n'); STAGE = 'suser'
        buf_tail = ''
    elif STAGE == 'suser' and 'full pathname of shell' in text.lower():
        logline('single-user: enter shell path (default sh)')
        send('\n'); STAGE = 'shprompt'
        buf_tail = ''
    elif STAGE == 'shprompt' and re.search(r'(^|\n)(# |root@|/ #)', text):
        logline('single-user shell ready -> running config')
        STAGE = 'config'
        buf_tail = ''
    elif STAGE == 'config':
        STAGE = 'config_run'
        cfg = [
            'mount -u -w / ; echo MOUNT_OK=$?',
            'echo \'console="comconsole,vidconsole"\' >> /boot/loader.conf',
            'echo \'boot_serial="YES"\' >> /boot/loader.conf',
            'sed -i \'\' "s/^ttyu0\\(.*\\)off/ttyu0\\1onifconsole/" /etc/ttys ; echo TTYU=$?',
            'sysrc ifconfig_DEFAULT="DHCP"',
            'sysrc sshd_enable="YES"',
            'grep -q "^PermitRootLogin" /etc/ssh/sshd_config && sed -i \'\' "s/^PermitRootLogin.*/PermitRootLogin prohibit-password/" /etc/ssh/sshd_config || echo "PermitRootLogin prohibit-password" >> /etc/ssh/sshd_config',
            'mkdir -p /root/.ssh',
            'echo \'' + PUBKEY + '\' > /root/.ssh/authorized_keys',
            'chmod 700 /root/.ssh ; chmod 600 /root/.ssh/authorized_keys',
            'chown root:wheel /root/.ssh /root/.ssh/authorized_keys',
            'echo BOOTSTRAP_DONE',
        ]
        for cmd in cfg:
            send(cmd + '\n', delay=0.6)
        STAGE = 'config_wait'
        buf_tail = ''
    elif STAGE == 'config_wait' and 'BOOTSTRAP_DONE' in text:
        logline('config done -> exit to multi-user')
        send('exit\n'); STAGE = 'multiuser'
        buf_tail = ''
    elif STAGE == 'multiuser' and 'login:' in text:
        logline('SERIAL LOGIN PROMPT REACHED - bootstrap OK')
        STAGE = 'ready'
        break

logf.close()
print(f'bootstrap stage={STAGE} (qemu pid={p.pid} still running: {p.poll() is None})', flush=True)
# leave qemu running (SSH console.log continue via separate tail)

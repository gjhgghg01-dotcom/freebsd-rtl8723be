#!/usr/bin/env python3
# Diagnostic: POST a tiny chat completion to nvidia NIM directly using the
# fleet's stored key. NEVER prints the key or full body — status/latency only.
import json, os, time, urllib.request, ssl

keys = json.load(open(os.path.expanduser(os.environ.get(
    'FLEET_KEYS', '~/.config/hermes-fleet/keys.json'))))

def find_keys(obj, path=''):
    out = []
    if isinstance(obj, dict):
        for k, v in obj.items():
            out += find_keys(v, f'{path}/{k}')
    elif isinstance(obj, list):
        for i, v in enumerate(obj):
            out += find_keys(v, f'{path}[{i}]')
    elif isinstance(obj, str) and len(obj) > 30 and ('nvapi-' in obj or (path.lower().find('key') >= 0 and ' ' not in obj)):
        out.append((path, obj))
    return out

pool_keys = find_keys(keys.get('pools', {}).get('nvidia', keys))
print('nvidia keys found:', len(pool_keys))
if not pool_keys:
    print('NO KEY FOUND — check keys.json structure (paths above)')
    raise SystemExit(0)

body = json.dumps({
    'model': 'minimaxai/minimax-m3.1-flash',
    'messages': [{'role': 'user', 'content': 'Say READY'}],
    'max_tokens': 5, 'stream': False
}).encode()
req = urllib.request.Request(
    'https://integrate.api.nvidia.com/v1/chat/completions', data=body,
    headers={'Content-Type': 'application/json', 'Accept': 'application/json',
             'Authorization': 'Bearer ' + pool_keys[0][1]})
ctx = ssl.create_default_context()
t0 = time.time()
try:
    with urllib.request.urlopen(req, timeout=100, context=ctx) as r:
        data = json.loads(r.read().decode())
        print(f'HTTP {r.status} in {time.time()-t0:.1f}s; reply chars: {len(json.dumps(data))}')
        txt = data.get('choices', [{}])[0].get('message', {}).get('content', '')
        print('content head:', txt[:60])
except Exception as e:
    print(f'FAIL after {time.time()-t0:.1f}s: {type(e).__name__}: {str(e)[:150]}')

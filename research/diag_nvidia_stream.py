#!/usr/bin/env python3
# Test 2: same tiny request but with stream=True (SSE). Prints only first
# chunk event names — no key material, no full body.
import json, os, time, urllib.request, ssl

keys = json.load(open(os.path.expanduser(os.environ.get(
    'FLEET_KEYS', '~/.config/hermes-fleet/keys.json'))))

def first_key(obj):
    if isinstance(obj, dict):
        for v in obj.values():
            r = first_key(v)
            if r: return r
    elif isinstance(obj, list):
        for v in obj:
            r = first_key(v)
            if r: return r
    elif isinstance(obj, str) and len(obj) > 30 and ' ' not in obj and ('nvapi-' in obj or 'key' in obj.lower() or 'token' in obj.lower()):
        return obj
    return None

key = first_key(keys.get('pools', {}).get('nvidia', keys))
if not key:
    print('NO KEY'); raise SystemExit(0)

body = json.dumps({
    'model': 'minimaxai/minimax-m3.1-flash',
    'messages': [{'role': 'user', 'content': 'Say READY'}],
    'max_tokens': 5, 'stream': True
}).encode()
req = urllib.request.Request(
    'https://integrate.api.nvidia.com/v1/chat/completions', data=body,
    headers={'Content-Type': 'application/json', 'Accept': 'text/event-stream',
             'Authorization': 'Bearer ' + key})
ctx = ssl.create_default_context()
t0 = time.time()
try:
    with urllib.request.urlopen(req, timeout=90, context=ctx) as r:
        print(f'HTTP {r.status} streaming, headers ok, first bytes:')
        chunk = r.read(400).decode(errors='replace')
        print(chunk[:200].replace('\n', ' | '))
        print(f'latency to first chunk: {time.time()-t0:.1f}s')
except Exception as e:
    print(f'FAIL after {time.time()-t0:.1f}s: {type(e).__name__}: {str(e)[:150]}')

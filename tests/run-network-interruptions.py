# SPDX-License-Identifier: MIT
# Report directory contains ssh wrapper and network/share from the owned fixture.
from pathlib import Path
import os,shlex,subprocess,urllib.request,json,hashlib,sys,time
modes = ['none', 'corrupt-stage', 'download', 'upload', 'publish-before',
         'overwrite', 'skip', 'publish-reply', 'cancel-download']
def protocol_modes(protocol):
 return ['blocked-upload', 'none', 'overwrite', 'skip', 'new-name', 'upload',
         'publish-before', 'download', 'cancel-download'] if protocol == 'ftp' else modes
if sys.argv[1:] == ['--list']:
 print('\n'.join(protocol + ':' + mode for protocol in ('smb', 'ftp', 'sftp') for mode in protocol_modes(protocol)))
 sys.exit(0)
if len(sys.argv)<2:raise SystemExit('Usage: run-network-interruptions.py REPORT [smb ftp sftp]')
r=Path(sys.argv[1]).resolve();share=r/'network/share'
protocols=sys.argv[2:] or ['smb','ftp','sftp']
if any(protocol not in ('smb','ftp','sftp') for protocol in protocols):
 raise SystemExit('Unknown network protocol')
guest_binary=os.environ.get('LISTI_NETWORK_TEST_BINARY','/boot/home/listi-024-final/build/native-audit-tests/network-interruptions')
guest_known_hosts=os.environ.get('LISTI_NETWORK_KNOWN_HOSTS','/boot/home/listi-network-known-hosts')
requested = os.environ.get('NET_CASES', '').split()
available = {protocol + ':' + mode for protocol in protocols for mode in protocol_modes(protocol)}
if len(set(protocols)) != len(protocols) or len(set(requested)) != len(requested):
 raise SystemExit('Duplicate protocol or interruption case')
if set(requested) - available:
 raise SystemExit('Unknown interruption cases: ' + ' '.join(sorted(set(requested) - available)))
selected = set(requested) or available
results=[]
for protocol in protocols:
 for mode in protocol_modes(protocol):
  if protocol + ':' + mode not in selected:continue
  urllib.request.urlopen('http://127.0.0.1:23990/reset/'+mode).read()
  cmd=shlex.join([guest_binary,protocol,mode,guest_known_hosts])
  start=time.monotonic()
  try:p=subprocess.run([str(r/'ssh'),cmd],text=True,capture_output=True,timeout=80)
  except subprocess.TimeoutExpired as e:
   (r/(protocol+'-'+mode+os.getenv('NET_RUN','')+'.log')).write_text(str(e));raise
  (r/(protocol+'-'+mode+os.getenv('NET_RUN','')+'.log')).write_text(p.stdout+p.stderr)
  state=json.load(urllib.request.urlopen('http://127.0.0.1:23990/'))
  files={x.name:{'size':x.stat().st_size,'sha256':hashlib.sha256(x.read_bytes()).hexdigest()} for x in share.iterdir() if x.is_file()}
  wanted=(b'n'*2097152 if mode in ('none','publish-reply') else
          b'old contents' if mode in ('skip','new-name','overwrite','blocked-upload') else None)
  actual=(share/'input').read_bytes() if (share/'input').exists() else None
  ok=p.returncode==0 and (mode in ('none','overwrite','skip','new-name','cancel-download') or state['triggered']) and actual==wanted
  if mode == 'overwrite':
   ok = ok and set(files) == {'input','hello','download'} and 'Cannot safely replace' in p.stdout
  if mode=='blocked-upload':
   ok=(p.returncode==0 and not state['triggered'] and actual==b'old contents'
       and set(files)=={'input','hello','download'} and 'interactive' in p.stdout.lower())
  if protocol == 'ftp' and mode in ('none', 'overwrite', 'skip', 'new-name'):
   expected_names = {'input', 'hello', 'download'}
   if mode == 'new-name':
    expected_names.add('alternative')
    ok = ok and (share/'alternative').is_file() and (share/'alternative').read_bytes() == b'n'*2097152
   ok = ok and set(files) == expected_names
  if protocol == 'ftp':
   stores = state['ftp_stor']
   no_store = mode in ('blocked-upload', 'overwrite', 'skip', 'download', 'cancel-download')
   ok = ok and (not stores if no_store else len(stores) == 1 and stores[0].endswith('.part'))
  if mode=='corrupt-stage':
   extras=set(files)-{'input','hello','download'}
   ok=ok and len(extras)==1 and next(iter(extras)).endswith('.part') and 'Uploaded content differs' in p.stdout and '.part' in p.stdout
  if mode == 'publish-reply':ok=ok and 'not acknowledged' in p.stdout and not list(share.glob('*.previous'))
  result=dict(protocol=protocol,mode=mode,ok=ok,exit=p.returncode,fixture=state,files=files,seconds=round(time.monotonic()-start,3));results.append(result)
  (r/('network-results'+os.getenv('NET_RUN','')+'.json')).write_text(json.dumps(results,indent=2))
  print(('PASS ' if ok else 'FAIL ')+protocol+' '+mode+' '+str(result['seconds'])+'s',flush=True)
  if not ok:print(p.stdout+p.stderr,flush=True)
print(sum(x['ok'] for x in results),'/',len(results),'real protocol cases passed',flush=True)
sys.exit(0 if len(results) == len(selected) and all(x['ok'] for x in results) else 1)

"""Bridge only the official Xiaozhi service to BlueTalk. No audio or tokens on disk."""
import argparse
import base64
import re
import time
import urllib.parse
import requests
import serial
from websockets.sync.client import connect

URL = 'https://api.tenclass.net/xiaozhi/ota/'
BOARD = 'esp32-p4-function-ev-board'

def write(port, data):
    port.write(data + b'\n')

def identify(port):
    until = time.monotonic() + 9
    next_query = 0
    while time.monotonic() < until:
        if time.monotonic()>=next_query:
            write(port,b'state')
            next_query=time.monotonic()+0.9
        if b'BLUE lcd=' in port.readline():
            break
    else:
        raise RuntimeError('COM port did not report BlueTalk at 115200. Reset the P4 and try again.')
    write(port, b'usb')
    until = time.monotonic() + 12
    while time.monotonic() < until:
        line = port.readline().strip()
        if line.startswith(b'@ID '):
            mac, uuid, version = line[4:].decode('ascii').split(maxsplit=2)
            if not re.fullmatch('[a-f0-9:]{17}',mac) or not re.fullmatch('[a-f0-9-]{36}',uuid):
                raise RuntimeError('Invalid device identity')
            return mac, uuid, version
    raise RuntimeError('USB mode did not start')

def provision(port, identity, check):
    mac, uuid, version = identity
    headers = {'Device-Id':mac, 'Client-Id':uuid, 'Activation-Version':'1',
               'Accept-Language':'zh-CN', 'User-Agent':BOARD+'/'+version}
    payload = dict(version=2, language='zh-CN', flash_size=16777216, psram_size=33554432,
                   mac_address=mac, uuid=uuid, chip_model_name='esp32p4',
                   application=dict(name='xiaozhi-arduino',version=version),
                   board=dict(type=BOARD,name='BlueTalk P4X-C5'))
    shown = None
    while True:
        write(port,b'ping')
        response=requests.post(URL,headers=headers,json=payload,timeout=(6,10),allow_redirects=False)
        if response.status_code != 200:
            raise RuntimeError(f'Provisioning HTTP {response.status_code}')
        info=response.json()
        activation=info.get('activation') or {}
        if activation:
            code=str(activation.get('code',''))
            if not re.fullmatch('[0-9]{4,10}',code):
                raise RuntimeError('Service requires account activation without a numeric code')
            write(port,b'pair '+code.encode())
            if code!=shown:
                print('ACTIVATE',code,flush=True)
                shown=code
            if check: return
            time.sleep(4)
            continue
        ws=info.get('websocket')
        if not ws: raise RuntimeError('Service did not provide a WebSocket endpoint')
        address=urllib.parse.urlparse(ws['url'])
        if address.scheme!='wss' or not address.hostname or not address.hostname.endswith(('.tenclass.net','.xiaozhi.me','.xiaozhi.ai')):
            raise RuntimeError('Refusing non-official or unencrypted endpoint')
        protocol=int(ws.get('version',1))
        if protocol not in (1,2,3): raise RuntimeError('Unsupported protocol')
        auth=ws.get('token','')
        handshake={'Device-Id':mac,'Client-Id':uuid,'Protocol-Version':str(protocol)}
        if auth: handshake['Authorization']=auth if ' ' in auth else 'Bearer '+auth
        return ws['url'], handshake, protocol

def online(port,protocol):
    write(port,b'online '+str(protocol).encode())
    until=time.monotonic()+8
    while time.monotonic()<until:
        if port.readline().strip()==b'@READY':
            port.baudrate=921600
            port.timeout=0.012
            print('USB ready. Tap the screen to talk.',flush=True)
            return
    raise RuntimeError('Board audio initialization failed')

def relay(port, endpoint):
    uri,headers,protocol=endpoint
    online(port,protocol)
    ws=None
    ping=0
    last_state=time.monotonic()
    next_stats=0
    try:
        while True:
            if time.monotonic()>=ping:
                write(port,b'@P')
                ping=time.monotonic()+3
            if time.monotonic()>=next_stats:
                write(port,b'@stats')
                next_stats=time.monotonic()+5
            if time.monotonic()-last_state>24:
                raise RuntimeError('Board offline, please restart the relay after resetting the board')
            line=port.readline().strip()
            if line.startswith(b'BLUE '):
                last_state=time.monotonic()
                if ws: print(line.decode(errors='replace'),flush=True)
                continue
            if line==b'@C':
                try:
                    if ws: ws.close()
                    ws=connect(uri,additional_headers=headers,open_timeout=9,close_timeout=1,
                               max_size=8192,max_queue=16,compression=None)
                    write(port,b'@O')
                except Exception as exc:
                    ws=None
                    print('Connect:',type(exc).__name__,flush=True)
                    write(port,b'@X')
            elif line==b'@X' and ws:
                ws.close()
                ws=None
            elif line.startswith((b'STATE ',b'ERROR ')):
                print(line.decode(errors='replace'),flush=True)
            if not ws: continue
            try:
                if line.startswith((b'@B',b'@T')):
                    data=base64.b64decode(line[2:],validate=True)
                    ws.send(data if line[1]==66 else data.decode())
                for _ in range(5):
                    packet=ws.recv(timeout=0)
                    text=isinstance(packet,str)
                    raw=packet.encode() if text else packet
                    write(port,(b'@T' if text else b'@B')+base64.b64encode(raw))
                    if text:
                        import json
                        kind=json.loads(packet).get('type')
                        if kind in ('hello','stt','tts','llm'): print('RX',kind,flush=True)
            except TimeoutError: pass
            except Exception as exc:
                print('Disconnected:',type(exc).__name__,flush=True)
                ws.close()
                ws=None
                write(port,b'@X')
    finally:
        if ws: ws.close()
        write(port,b'@X')

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--port',default='COM36')
    parser.add_argument('--handshake',action='store_true',help='Verify WSS only, never enter listening mode')
    parser.add_argument('--check',action='store_true',help='Check registration only')
    args=parser.parse_args()
    with serial.Serial(args.port,115200,timeout=.25,write_timeout=2) as device:
        identity=identify(device)
        endpoint=provision(device,identity,args.check or args.handshake)
        if endpoint:
            if args.handshake:
                with connect(endpoint[0],additional_headers=endpoint[1],open_timeout=10,
                             close_timeout=1,max_size=8192,compression=None) as socket:
                    print('Verified WSS upgrade, protocol',endpoint[2])
            elif args.check: print('Service configured, protocol',endpoint[2])
            else: relay(device,endpoint)

if __name__=='__main__':
    try: main()
    except KeyboardInterrupt: pass
    except RuntimeError as exc: raise SystemExit(str(exc))
    except Exception as exc: raise SystemExit('USB connection failed: '+type(exc).__name__)



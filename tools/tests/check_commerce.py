"""Test production commerce protocol with a captured connection."""
from pathlib import Path
import os
import subprocess
import sys
root=Path(__file__).resolve().parents[2]
build=root/'build-mingw-preset/commerce-check'
build.mkdir(exist_ok=True)
compiler=Path('C:/Qt/Tools/mingw1310_64/bin/g++.exe')
env=dict(os.environ);env['PATH']=str(compiler.parent)+os.pathsep+env.get('PATH','')
mail_only = sys.argv[1:] == ['--mail-only']
storage_transfer_only = sys.argv[1:] == ['--storage-transfer-only']
party_hp_only = sys.argv[1:] == ['--party-hp-only']
trade_activation_only = sys.argv[1:] == ['--trade-activation-only']
if not (mail_only or storage_transfer_only or party_hp_only or trade_activation_only):
    source=(root/'src/gamemode/Commerce.cpp').read_text(encoding='utf-8')
    (build/'Commerce.inc').write_text(source[source.index('namespace ro::commerce {'):])
    exe=build/'protocol.exe'
    subprocess.run([str(compiler),'-std=c++17','-DNOMINMAX','-O2','-I'+str(root/'src'),'-I'+str(build),str(root/'tools/tests/CommerceTests.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],env=env,check=True)

from PIL import Image, ImageStat
client=Path(os.environ.get('RO_COMMERCE_TEST_EXE', root/'build-mingw-preset/open-midgard.exe')).resolve()
def client_log(pid):
    candidates=[folder/f'log/debug_midgard_{pid}.log' for folder in (root,client.parent,Path('D:/Spel/OldRO'))]
    files=sorted((p for p in candidates if p.exists()),key=lambda p:p.stat().st_mtime)
    assert files,('Missing client log',pid)
    log='\n'.join(p.read_text(errors='replace') for p in files)
    marker=log.rfind('[Build] marker=')
    return log[marker:] if marker>=0 else log
render_cases = ('inventory','vending','trade','incoming','mail','equipment','own-equipment','own-equipment-wing','context','prompt','shopboard')
if mail_only:
    render_cases = ('mail',)
elif storage_transfer_only or trade_activation_only:
    render_cases = ()
elif party_hp_only:
    render_cases = ('shopboard',)
preview_sizes = {}
for case in render_cases:
    target=build/case;target.mkdir(exist_ok=True)
    (target/'open-midgard.ini').write_text('[Graphics]\nWidth=1280\nHeight=800\nSSAO=0\nRenderScale=100\nTextureUpscale=1\nWindowMode=0\n[Renderer]\nBackend=3\n')
    runenv={k:v for k,v in os.environ.items() if not k.startswith('RO_HEAL_PREVIEW_')}
    runenv.update(OPEN_MIDGARD_DATA_DIR=str(target),RO_HEAL_PREVIEW_OUT=str(target/'frame.bmp'),RO_HEAL_PREVIEW_ASSETS='D:/Spel/OldRO',RO_HEAL_PREVIEW_SELF_HOVER='1',RO_HEAL_PREVIEW_COMMERCE=case)
    with (target/'stderr.log').open('w') as errors:
        process=subprocess.Popen([str(client)],env=runenv,stderr=errors)
        assert process.wait(timeout=40)==0
    log=client_log(process.pid)
    (target/'client.log').write_text(log)
    combined=log+(target/'stderr.log').read_text(errors='replace')
    assert f'[CommercePreview] case={case} cartItems=1 inventory=2' in log
    assert '[CommercePreview] timedCartRoute=1 equipmentCartRoute=1 friendPromptRoute=1' in log
    if case=='equipment':assert '[CommercePreview] equipmentViewRoute=1' in log
    if case=='shopboard':assert '[CommercePreview] buffedBlacksmithVisible=1 selectedSpeed=150 boardReceived=1' in log
    if case=='shopboard':
        assert '[CommercePreview] guildPositionStream=1 packets=3 sit=1 stand=1 unsolicitedTradeIgnored=1' in log
        assert '[CommercePreview] guildMarker=1 guildMarkerRemoved=1 guildFraming=1 guildChat=1' in log
        assert '[CommercePreview] frontCartWorldDepth=1' in log
        assert '[CommercePreview] partyHpMatchesPlayer=1' in log
        assert '[CommercePreview] remotePlayerAnchorsAligned=1 zoomSamples=3' in log
        assert '[CommercePreview] partyHpDeparted=1 remoteCache=1 returned=1 removed=1' in log
    for failure in ('QML error:','ReferenceError:','TypeError:','Binding loop','Unable to assign','VUID-','Validation Error'):
        assert failure not in combined,combined[-5000:]
    frame=Image.open(target/'frame.bmp').convert('RGB');frame.save(target/'frame.png')
    if case!='shopboard':assert max(ImageStat.Stat(frame.crop((10,60,370,360))).stddev)>10,'Blank inventory'
    if case in ('equipment', 'own-equipment'):
        # Both fixtures show the same swordsman at (480,130). The privacy
        # button moves the local platform up without resizing the sprite.
        xs, ys = zip(*((x, y) for x in range(733, 851) for y in range(180, 450)
                       if max(frame.getpixel((x, y))) < 140))
        preview_sizes[case] = (max(xs)-min(xs), max(ys)-min(ys))
        ground = 408 if case == 'own-equipment' else 433
        assert abs((max(xs)+min(xs))/2 - 792) < 6 and 4 <= max(ys)-ground <= 14, 'Equipment stance off platform'
        if len(preview_sizes) == 2:
            # Fractional placement can shift an antialiased edge by one pixel.
            assert all(abs(a-b) <= 1 for a, b in zip(preview_sizes['equipment'], preview_sizes['own-equipment'])), \
                'Equipment previews differ in size'
    if case=='own-equipment-wing':
        # The same pose wearing Evil Wing should differ only at the head.
        from PIL import ImageChops
        bare = Image.open(build/'own-equipment'/'frame.png').convert('RGB')
        diff = ImageChops.difference(bare, frame).crop((728, 171, 856, 455)).getbbox()
        assert diff and diff[2]-diff[0] > 60, 'Evil Wing missing from preview'
        assert diff[3] < 160, 'Headgear moved or resized the character body'
        assert diff[0] > 2 and diff[2] < 126, 'Evil Wing clipped by preview border'
    if case=='inventory':
        assert sum(max(c)-min(c)>45 for c in frame.crop((48,78,78,109)).getdata())>15,'Item icon missing'
if render_cases:
    print('PASS Vulkan: mail renders without QML errors' if mail_only else 'PASS Vulkan: commerce windows render without QML errors')
if party_hp_only:
    sys.exit(0)

import socket
import threading
expected={
    'inventory':bytes.fromhex('2601020003000000270102000300000026010200080000002701020014000000'),
    'storage-transfer':bytes.fromhex(
        '2801070004000000 2801080001000000 2901020003000000 '  # Prompted and single
        '2801070008000000 2901020014000000 '                   # Whole stack checked
        'f7000000000000000000000000000700000008000000 '       # Shift to inventory
        '9400000000000002000008000000 '                       # Shift to storage
        '2801070008000000 2901020014000000'),                  # Shift both cart directions
    'vending':b'',
    'trade':bytes.fromhex('e800020003000000eb00ef00'),
    'context':bytes.fromhex('e400e7030000'),
    'prompt':bytes.fromhex('6b010700000001000000'),
    'shopboard':bytes.fromhex('3001e703000034010c00e703000001000200'),
    'mail':bytes.fromhex('47020200030000004702020000000000'),
}
if mail_only:
    expected = {'mail': expected['mail']}
elif storage_transfer_only:
    expected = {case: expected[case] for case in ('inventory', 'storage-transfer')}
elif trade_activation_only:
    expected = {'context': expected['context']}
for case,wire in expected.items():
    target=build/(case+'-input');target.mkdir(exist_ok=True)
    (target/'open-midgard.ini').write_text('[Graphics]\nWidth=1280\nHeight=800\nSSAO=0\nRenderScale=100\nTextureUpscale=1\nWindowMode=0\n[Renderer]\nBackend=3\n')
    listener=socket.socket();listener.bind(('127.0.0.1',0));listener.listen(1);listener.settimeout(15)
    captured=bytearray()
    reply_sent = threading.Event()
    def collect():
        with listener:
            conn,_=listener.accept()
            with conn:
                conn.settimeout(15)
                while True:
                    try:data=conn.recv(4096)
                    except ConnectionResetError:break # Fixture process shuts down Winsock.
                    if not data:break
                    captured.extend(data)
                    if case == 'context' and not reply_sent.is_set() and wire in captured:
                        # Selected 01F5 success for account 999, base level 37.
                        conn.sendall(bytes.fromhex('f50103e70300002500'))
                        reply_sent.set()
    thread=threading.Thread(target=collect,daemon=True);thread.start()
    runenv={k:v for k,v in os.environ.items() if not k.startswith('RO_HEAL_PREVIEW_')}
    runenv.update(OPEN_MIDGARD_DATA_DIR=str(target),RO_HEAL_PREVIEW_OUT=str(target/'frame.bmp'),RO_HEAL_PREVIEW_ASSETS='D:/Spel/OldRO',RO_HEAL_PREVIEW_SELF_HOVER='1',RO_HEAL_PREVIEW_COMMERCE=case,RO_HEAL_PREVIEW_COMMERCE_INPUT=case,RO_HEAL_PREVIEW_COMMERCE_PORT=str(listener.getsockname()[1]))
    with (target/'stderr.log').open('w') as errors:
        process=subprocess.Popen([str(client)],env=runenv,stderr=errors);assert process.wait(timeout=40)==0
    thread.join(timeout=5);assert not thread.is_alive()
    log=client_log(process.pid)
    (target/'client.log').write_text(log)
    input_log = '\n'.join(line for line in log.splitlines() if '[CommerceInputPreview]' in line)
    assert f'[CommerceInputPreview] case={case} passed=1' in input_log, (input_log, captured.hex())
    if case == 'context':
        assert reply_sent.is_set() and 'tradeRequested=1 tradeActivated=1 peerRendered=1' in input_log
        frame = Image.open(target/'frame.bmp').convert('RGB')
        frame.save(target/'frame.png')
    # The hover fixture can also request its actor name using packetver23's
    # padded 11-byte 008c. Inspect every frame; exclude only that known request.
    at=0;commerce_wire=bytearray();sizes={0x94:14,0xf7:22,0x8c:11,0x126:8,0x127:8,0x128:8,0x129:8,0xe8:8,0xeb:2,0xef:2,0xe4:6,0x130:6,0x134:12,0x16b:10,0x247:8}
    while at<len(captured):
        op=int.from_bytes(captured[at:at+2],'little');assert op in sizes,(case,captured.hex(),hex(op))
        size=sizes[op];assert at+size<=len(captured)
        if op!=0x8c:commerce_wire.extend(captured[at:at+size])
        at+=size
    assert bytes(commerce_wire)==wire,(case,captured.hex(),wire.hex())
print('PASS native input + loopback: mail attachment stage and removal send exact packets' if mail_only
    else 'PASS native input + loopback: commerce actions send exact packets')

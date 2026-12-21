"""Check guild packet parsing and native Qt guild tabs using isolated fixtures."""
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from PIL import Image, ImageStat

root=Path(__file__).resolve().parents[2]
build=root/'build-mingw-preset/guild-window-check'
build.mkdir(exist_ok=True)
departure_only = '--departure-only' in sys.argv[1:]
emblem_arguments = [argument for argument in sys.argv[1:] if argument != '--departure-only']
compiler=Path('C:/Qt/Tools/mingw1310_64/bin/g++.exe')
test=build/'packets.exe'
subprocess.run([str(compiler),'-std=c++17','-O2','-I'+str(root/'src'),str(root/'tools/tests/GuildWindowTests.cpp'),'-o',str(test)],check=True)
env={k:v for k,v in os.environ.items() if not k.startswith('RO_HEAL_PREVIEW_')}
env['PATH']=str(compiler.parent)+os.pathsep+env.get('PATH','')
subprocess.run([str(test)],env=env,check=True)

def body(source, marker):
    start=source.index(marker);brace=source.index('{',start);end=brace+1;depth=1
    while depth:
        depth+=(source[end]=='{')-(source[end]=='}');end+=1
    return source[brace:end]

adapter=(root/'src/qtui/QtUiStateAdapter.cpp').read_text(encoding='utf-8')
window=(root/'src/ui/UIGuildWnd.cpp').read_text(encoding='utf-8')
(build/'GuildAction.inc').write_text('void GuildAction(const QString& action,const QVariantMap& args,bool& sent)'+body(adapter,'&QtUiState::guildActionRequested,'))
(build/'GuildRefresh.inc').write_text('\n'.join(
    signature + body(window, signature)
    for signature in ('void UIGuildWnd::Refresh()', 'void UIGuildWnd::RequestMenuFlags()',
                      'void UIGuildWnd::SendRefreshRequests()')
))
qt=Path('C:/Qt/6.11.0/mingw_64')
actions=build/'actions.exe'
subprocess.run([str(compiler),'-std=c++17','-O2','-I'+str(root/'src'),'-I'+str(build),'-I'+str(qt/'include'),'-I'+str(qt/'include/QtCore'),'-I'+str(qt/'include/QtGui'),str(root/'tools/tests/GuildActionTests.cpp'),'-L'+str(qt/'lib'),'-lQt6Gui','-lQt6Core','-o',str(actions)],check=True)
env['PATH']=str(qt/'bin')+os.pathsep+env['PATH']
subprocess.run([str(actions),*emblem_arguments],env=env,check=True)
exe=Path(os.environ.get('RO_GUILD_TEST_EXE', root/'build-mingw-preset/open-midgard.exe')).resolve()
assets = build / 'assets'
assets.mkdir(exist_ok=True)
for archive in Path('D:/Spel/OldRO').glob('*.grf'):
    asset = assets / archive.name
    if not asset.exists():
        os.link(archive, asset)

def guild_permission_peer(listener):
    member_rank = struct.pack('<HHIII', 0x0156, 16, 100, 1, 2)
    officer_rank = struct.pack('<HHIII', 0x0156, 16, 100, 1, 1)
    revoked = struct.pack('<HHIIII24s', 0x0174, 44, 1, 0, 1, 5, b'Officer')
    restored = struct.pack('<HHIIII24s', 0x0174, 44, 1, 16, 1, 5, b'Officer')
    connection, _ = listener.accept()
    with connection:
        connection.settimeout(12)
        connection.sendall(member_rank + officer_rank + revoked + restored)
        chunks = []
        while True:
            try:
                chunk = connection.recv(4096)
            except ConnectionResetError:
                break
            if not chunk:
                break
            chunks.append(chunk)
    return b''.join(chunks)

# This MinGW preset compiles Vulkan only; assert the active backend explicitly.
for backend in (3,):
    for tab in ([0] if departure_only else [*range(6),'member','none']):
        out=build/f'backend-{backend}-tab-{tab}';out.mkdir(exist_ok=True)
        (out/'open-midgard.ini').write_text(f'[Graphics]\nWidth=800\nHeight=600\nSSAO=0\nRenderScale=100\nTextureUpscale=1\nWindowMode=0\n[Renderer]\nBackend={backend}\n')
        env.update(OPEN_MIDGARD_DATA_DIR=str(out),RO_HEAL_PREVIEW_OUT=str(out/'frame.bmp'),RO_HEAL_PREVIEW_ASSETS=str(assets),RO_HEAL_PREVIEW_SELF_HOVER='1',RO_HEAL_PREVIEW_GUILD_WINDOW=str(tab))
        if tab==0:env['RO_HEAL_PREVIEW_GUILD_INPUT']='1'
        else:env.pop('RO_HEAL_PREVIEW_GUILD_INPUT',None)
        with (out/'stderr.log').open('w') as err:
            if tab == 0:
                with socket.socket() as listener, ThreadPoolExecutor(max_workers=1) as executor:
                    listener.bind(('127.0.0.1', 0))
                    listener.listen(1)
                    listener.settimeout(12)
                    env['RO_HEAL_PREVIEW_GUILD_PERMISSION_PORT'] = str(listener.getsockname()[1])
                    exchange = executor.submit(guild_permission_peer, listener)
                    p=subprocess.Popen([str(exe)],env=env,stderr=err);assert p.wait(timeout=40)==0
                    env.pop('RO_HEAL_PREVIEW_GUILD_PERMISSION_PORT')
                    captured = exchange.result()
            else:
                p=subprocess.Popen([str(exe)],env=env,stderr=err);assert p.wait(timeout=40)==0
        log=(assets/f'log/debug_midgard_{p.pid}.log').read_text(errors='replace')
        # Debug logs append when Windows reuses a process id. Check this run.
        marker=log.rfind('[Build] marker=')
        if marker>=0:log=log[marker:]
        (out/'client.log').write_text(log)
        combined=log+(out/'stderr.log').read_text(errors='replace')
        assert '[GuildWindowPreview] altOpen=1 altClose=1' in log
        assert f'tab={tab} framed=1' in log
        assert '[GuildWindowPreview] visible=1 joined=' + ('0 canEdit=0' if tab=='none' else '1 canEdit=0' if tab=='member' else '1 canEdit=1') in log
        assert "Active backend confirmed as 'Vulkan'" in log
        if tab==0 and not departure_only:assert '[GuildInputPreview] tabs=1 drag=1 unicodeEdit=1 wheel=1 close=1 title=1 escape=1 altShortcut=1' in log,log[-6000:]
        if tab==0:assert '[GuildDepartureInputPreview] opened=1 failedSendRetainedReason=1 cancelled=1' in log,log[-6000:]
        if tab==0:assert '[GuildManagementInputPreview] wrongName=1 cancelledWrongName=1 disbandRetainedReason=1 cancelledDisband=1 expelRetainedReason=1 cancelledExpel=1 guildPreserved=1' in log,log[-6000:]
        if tab == 0:
            assert '[GuildPermissionInputPreview] member=1 officer=1 opened=1 revoked=1 denied=1 restored=1 sent=1' in log,log[-6000:]
            assert captured == struct.pack('<HIII40s', 0x015B, 7, 101, 201, b'Rank granted'), captured.hex()
        for failure in ('QML error:','ReferenceError:','TypeError:','Binding loop','VUID-','Validation Error'):
            assert failure not in combined,combined[-5000:]
        frame=Image.open(out/'frame.bmp').convert('RGB');frame.save(out/'frame.png')
        assert max(ImageStat.Stat(frame.crop((40,65,760,535))).stddev)>10,'Blank guild window'
    if departure_only:
        print('PASS Vulkan: guild leave confirmation retains the reason after a failed send and can be cancelled')
    else:
        print('PASS Vulkan: Alt+G toggles, six live-data Qt tabs, member permissions and no-guild state render')

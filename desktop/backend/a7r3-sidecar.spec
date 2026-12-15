# -*- mode: python ; coding: utf-8 -*-
from PyInstaller.utils.hooks import collect_all

datas = []
binaries = [('C:/Windows/System32/DriverStore/FileRepository/usbd480_libusb.inf_amd64_6d16501fc8e985af/amd64/libusb0.dll', '.')]
hiddenimports = ['deploy_ram', 'build_addon', 'build_lut_kmod', 'win_usb_driver', 'env_config', 'gen_dual_hud_payload', 'gen_md3_assets', 'cube_to_zplook', 'ram_loader.build_mem_writer', 'ram_loader.build_show_hex', 'ram_loader.build_ram_tools', 'ram_loader.terminal_shell']
tmp_ret = collect_all('usb')
datas += tmp_ret[0]; binaries += tmp_ret[1]; hiddenimports += tmp_ret[2]
tmp_ret = collect_all('keystone')
datas += tmp_ret[0]; binaries += tmp_ret[1]; hiddenimports += tmp_ret[2]
tmp_ret = collect_all('Cryptodome')
datas += tmp_ret[0]; binaries += tmp_ret[1]; hiddenimports += tmp_ret[2]
tmp_ret = collect_all('numpy')
datas += tmp_ret[0]; binaries += tmp_ret[1]; hiddenimports += tmp_ret[2]
tmp_ret = collect_all('pmca')
datas += tmp_ret[0]; binaries += tmp_ret[1]; hiddenimports += tmp_ret[2]


a = Analysis(
    ['C:/Users/Administrator/Documents/默认项目/a7r3-ram-extension-menu/desktop/backend/sidecar.py'],
    pathex=['C:/Users/Administrator/Documents/默认项目/a7r3-ram-extension-menu/tools', 'C:/Users/Administrator/Documents/默认项目/a7r3-ram-extension-menu/tools/vendor'],
    binaries=binaries,
    datas=datas,
    hiddenimports=hiddenimports,
    hookspath=[],
    hooksconfig={},
    runtime_hooks=[],
    excludes=[],
    noarchive=False,
    optimize=0,
)
pyz = PYZ(a.pure)

exe = EXE(
    pyz,
    a.scripts,
    [],
    exclude_binaries=True,
    name='a7r3-sidecar',
    debug=False,
    bootloader_ignore_signals=False,
    strip=False,
    upx=True,
    console=True,
    disable_windowed_traceback=False,
    argv_emulation=False,
    target_arch=None,
    codesign_identity=None,
    entitlements_file=None,
)
coll = COLLECT(
    exe,
    a.binaries,
    a.datas,
    strip=False,
    upx=True,
    upx_exclude=[],
    name='a7r3-sidecar',
)

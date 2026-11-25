#!/usr/bin/env python3
"""steam_get.py <app id> <steam account> <folder>: download the Windows files of a game this account owns, with Valve's own steamcmd.
steamcmd asks for the password and the Steam Guard code itself; nothing here sees or stores them. A game the account does not own is refused by Steam."""
import os, shutil, subprocess, sys
app, user, out = sys.argv[1:4]; c = shutil.which('steamcmd') or os.path.expanduser('~/Work/tools/steamcmd/steamcmd.sh')
if not app.isdigit() or user.lower() == 'anonymous': sys.exit('an app id and your own account are needed')
if not os.path.exists(c): sys.exit('steamcmd is not here: get it from Valve (https://developer.valvesoftware.com/wiki/SteamCMD) into ~/Work/tools/steamcmd')
os.makedirs(out, exist_ok=True)
sys.exit(subprocess.run([c, '+@sSteamCmdForcePlatformType', 'windows', '+@sSteamCmdForcePlatformBitness', '64', '+force_install_dir', os.path.abspath(out), '+login', user, '+app_update', app, 'validate', '+quit']).returncode)

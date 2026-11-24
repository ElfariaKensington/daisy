# Lay the unpacked InstallShield groups out as an installed BF2 demo folder (hard links, no copies).
import os, sys
SRC, DST = sys.argv[1], sys.argv[2]
MAP = {
    'Main': '', 'MainServer': '', 'RendDX9': '', 'SafeDisc': '', 'BF2_executable': '', 'Voip_files': '',
    'Redist_#_MicCalibrate': '', 'FireWall': '', 'Cursors': '',
    'Python': 'python', 'Admin': 'admin', 'Profiles': 'Profiles', 'PunkBuster': 'pb',
    'Mods_-_bf2': 'mods/bf2', 'Mods_-_bf2_#_client': 'mods/bf2', 'Mods_-_bf2_#_objects_client': 'mods/bf2',
    'Mods_-_bf2_-_levels': 'mods/bf2/Levels', 'Mods_-_bf2_-_levels_#_client': 'mods/bf2/Levels',
    'Mods_-_bf2_-_python': 'mods/bf2/python', 'Mods_-_bf2_-_AI': 'mods/bf2/AI',
    'Mods_-_bf2_-_localization_English': 'mods/bf2/Localization/English', 'Mods_-_bf2_-_Settings': 'mods/bf2/Settings',
    'Movie': 'mods/bf2/Movies',
}
n = 0
for grp, sub in MAP.items():
    g = os.path.join(SRC, grp)
    for d, _, fs in os.walk(g):
        for f in fs:
            src = os.path.join(d, f); rel = os.path.relpath(src, g)
            dst = os.path.join(DST, sub, rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            if not os.path.exists(dst):
                os.link(src, dst); n += 1
print('linked', n, 'files into', DST)

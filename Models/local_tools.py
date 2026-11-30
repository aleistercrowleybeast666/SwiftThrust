"""Portable tool lookup; no SDK or toolchain is copied into the repository."""
import os,shutil
from pathlib import Path
def executable(env,name):
 value=os.environ.get(env) or shutil.which(name)
 if not value:raise RuntimeError('Set '+env+' or add '+name+' to PATH')
 return Path(value)
def sdk_root():return Path(os.environ['SDK_ROOT']).resolve()
def arm_root():
 if os.environ.get('ARM_GCC_ROOT'):return Path(os.environ['ARM_GCC_ROOT']).resolve()
 return executable('ARM_CC','arm-none-eabi-gcc').resolve().parents[1]


def load_eide_project(path):
    try:
        from yaml import safe_load
    except ModuleNotFoundError as error:
        raise SystemExit('Install PyYAML with python -m pip install PyYAML to read the EIDE project.') from error
    return safe_load(path.read_text(encoding='utf-8-sig'))


def virtual_source_paths(folder):
    for source in folder['files']:
        yield source['path']
    for child in folder['folders']:
        yield from virtual_source_paths(child)


def eide_source_paths(root, project, sdk):
    suffixes = {'.c', '.cpp', '.cc', '.cxx', '.s', '.asm'}
    sources = [
        path.relative_to(root).as_posix()
        for directory in project['srcDirs']
        for path in sorted((root / directory).rglob('*'))
        if path.is_file() and path.suffix.lower() in suffixes
    ]
    sources.extend(p.replace('${SDK_ROOT}', sdk.as_posix())
                   for p in virtual_source_paths(project['virtualFolder']))
    return sources


def model_sources(board):
    return sorted(path for layer in ('APP', 'Common', 'Devices', 'Modules')
                  for path in (board / layer / 'Src').glob('*.c'))


def model_include_dirs(root):
    directories = [root / 'Common/Inc']
    for board in ('Acquisition', 'Controller'):
        directories.extend(root / board / layer / 'Inc'
                           for layer in ('APP', 'BSP', 'Common', 'Devices', 'Modules'))
    directories.extend(root / folder for folder in
                       ('Acquisition/FATFS/App', 'Acquisition/FATFS/Target',
                        'Acquisition/Middlewares/Third_Party/semtech_sx128x'))
    return [path for path in directories if path.is_dir()]


def model_include_flags(root):
    return [arg for directory in model_include_dirs(root) for arg in ('-I', str(directory))]

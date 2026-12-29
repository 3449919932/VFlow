#!/usr/bin/env bash
# VFlow 本地静态检查（不编译、不联网）
set -euo pipefail
cd "$(dirname "$0")/.."
python3 - <<'PY'
import re, glob, sys, collections
from pathlib import Path

files = ['Tweak.x'] + sorted(glob.glob('src/*.inc'))
errors, warnings = [], []

# 1) 版本号必须一致
common = Path('src/core.inc').read_text()
control = Path('control').read_text()
vm = re.search(r'kVFFlowVersion\s*=\s*@"([^"]+)"', common)
cv = re.search(r'^Version:\s*(\S+)', control, re.M)
if not vm or not cv:
    errors.append('无法读取版本号：检查 src/core.inc 与 control')
elif vm.group(1) != cv.group(1):
    errors.append(f'版本号不一致：core.inc={vm.group(1)} control={cv.group(1)}')

# 2) 单文件行数上限（硬上限 1300，超过 1150 提示拆热点文件）
MAX_FAIL, WARN_AT = 1300, 1150
for f in files:
    n = len(Path(f).read_text().splitlines())
    if n > MAX_FAIL:
        errors.append(f'{f}: {n} 行，超过硬上限 {MAX_FAIL}')
    elif n > WARN_AT:
        warnings.append(f'{f}: {n} 行，接近硬上限，考虑拆分')

# 3) 重复函数定义 / 重复前置声明 / 未使用静态函数
def_pat = re.compile(r'^\s*static\s+[^;{}\n]*?\b([A-Za-z_]\w*)\s*\([^;{}]*\)\s*\{', re.M)
proto_pat = re.compile(r'^\s*static\s+[^;{}]*?\([^;{}]*\)\s*;\s*$', re.M)
defs = collections.defaultdict(list)
protos = collections.defaultdict(list)
all_text = '\n'.join(Path(f).read_text() for f in files)
for f in files:
    t = Path(f).read_text()
    for m in def_pat.finditer(t):
        defs[m.group(1)].append(f)
    seen = set()
    for line in t.splitlines():
        if proto_pat.match(line):
            norm = ' '.join(line.split())
            if norm in seen:
                errors.append(f'{f}: 重复前置声明：{norm}')
            seen.add(norm)
for name, where in defs.items():
    if len(where) > 1:
        errors.append(f'重复函数定义：{name} -> {", ".join(where)}')
    if len(re.findall(r'\b' + re.escape(name) + r'\b', all_text)) <= 1:
        warnings.append(f'疑似未使用静态函数：{name}（{where[0]}）')

for w in warnings:
    print('WARN  ' + w)
for e in errors:
    print('ERROR ' + e)
if errors:
    sys.exit(1)
print(f'OK  {len(files)} 个源文件，版本 {vm.group(1) if vm else "?"}，{len(warnings)} 条警告')
PY
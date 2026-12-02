#!/usr/bin/env python3
"""Run the original Lab5 grading assertions with bounded QEMU I/O.

The assertions and the 7+3 point split are read from the unchanged grade.sh.
No GDB or bc dependency. Run only inside the copy created by make grade.
"""
from pathlib import Path
import os, re, shlex, subprocess, sys, time

root = Path(__file__).resolve().parent.parent
os.chdir(root)
source = (root / 'tools/grade.sh').read_text()

def words(text):
    return shlex.split(text.replace('\\\n', ' '), comments=True)

common_section = source.split('default_check() {', 1)[1].split('## check now!!', 1)[0]
common_words = words(common_section.split("quick_check 'check output'", 1)[1].rsplit('}', 1)[0])
commands = source.split('## check now!!', 1)[1].replace('\\\n', ' ')
tests = []
for line in commands.splitlines():
    if line.strip().startswith('run_test '):
        args = words(line)
        assert args[1] == '-prog' and args[3:5] == ['-check', 'default_check']
        tests.append((args[2], args[5:]))
assert len(tests) == 13

def check(output, specs):
    errors, negative, regex = [], False, False
    for token in specs:
        if token == '!':
            negative = True
        elif token == '-':
            regex = True
        else:
            found = bool(re.search('^' + token + '$', output, re.M)) if regex else token in output
            if found == negative:
                errors.append(('unexpected: ' if negative else 'missing: ') + token)
            negative = regex = False
    return errors

make = os.environ.get('MAKE', 'make')
prefix = os.environ.get('GCCPREFIX', 'riscv64-unknown-elf-')
qemu = os.environ.get('QEMU', 'qemu-system-riscv64')
timeout = float(os.environ.get('LAB5_TIMEOUT', '90'))
total = 0
for prog, specs in tests:
    build_log = root / ('.' + prog + '.build.log')
    with build_log.open('wb') as out:
        build = subprocess.run([make, '--no-print-directory', '-j2', 'build-' + prog,
                                'GCCPREFIX=' + prefix], stdout=out, stderr=subprocess.STDOUT)
    if build.returncode:
        print(build_log.read_text(errors='replace'), flush=True)
        print(f'{prog}: BUILD FAILED; log: {build_log}', flush=True)
        sys.exit(1)
    log = root / ('.' + prog + '.log')
    cmd = [qemu, '-machine', 'virt', '-m', '128M', '-smp', '1', '-nographic',
           '-bios', 'default', '-kernel', 'bin/ucore.img', '-monitor', 'none', '-no-reboot']
    reason = ''
    try:
        with log.open('wb') as out:
            proc = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT)
            try:
                end = time.monotonic() + timeout
                while True:
                    output = log.read_text(errors='replace')
                    if 'init check memory pass.' in output:
                        break
                    if re.search(r'kernel panic|assertion failed', output):
                        reason = 'panic/assertion; inspect log'; break
                    if proc.poll() is not None:
                        reason = 'QEMU exited before completion'; break
                    if time.monotonic() >= end:
                        reason = 'timeout before completion'; break
                    time.sleep(0.05)
            finally:
                if proc.poll() is None:
                    proc.terminate()
                try:
                    proc.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    proc.kill(); proc.wait()
    except OSError as exc:
        print(f'{prog}: QEMU startup failed: {exc}', flush=True)
        sys.exit(1)
    output = log.read_text(errors='replace')
    behavior = check(output, specs)
    common = check(output, common_words)
    if reason:
        behavior.append(reason)
    score = (7 if not behavior else 0) + (3 if not common else 0)
    total += score
    print(f'{prog:18s} behavior {"OK" if not behavior else "WRONG":5s} '
          f'common {"OK" if not common else "WRONG":5s} {score}/10', flush=True)
    for err in behavior + common:
        print('  ' + err, flush=True)
print(f'Total Score: {total}/130', flush=True)
print(f'Logs retained at {root}', flush=True)
sys.exit(0 if total == 130 else 1)

"""clients_gear_stated.py - every client a multi-process test flies states her
gear, or flies the gear the server started her with.

`sim::Controls::gear` is 1, down, and the clients' own pilots made their
controls from nothing: every multi-process test flew every aircraft whose
gear retracts gear-down from her first input, an airborne start whose gear
was up among them, until 2026-12-02
(docs/status/2026-12-02-the-multi-process-tests-fly-the-gear-as-started.md;
the unit tests' half is tests/tools/gear_stated.py). So each client a test
flies is, in the statement or `COMMAND` that starts it, one of:

  - **up**: glideslope_cli's `--fly` or `--predict` with `--gear up`;
  - **down**: the same with `--gear down` - and its file is named in
    MEANT_DOWN below, with why, so the tests that mean it down are a list a
    reader can see;
  - **the server's levers**: glideslope_cli's `--predict --from-held`, which
    flies every lever the server held her on, her gear among them - where
    her start put it;
  - **landing her**: glideslope_cli's `--predict --stovl-land`, whose pilot
    lands an F-35B vertically, gear down;
  - **as her levers put it**: the window client's `--test-pilot`, whose gear
    is the stick's, kept from the levers the server held her on as she
    joined - or `--test-pilot-gear up|down`, as the test says. **Not after
    a take-over**: the stick is not put where the aircraft taken over has
    her levers, so a test pilot flying one she took over flies the gear of
    the one she joined in; and it is flown today only in a C172P, whose gear
    does not retract.

glideslope_cli refuses `--fly` or `--predict` without `--gear` (and `--gear`
with `--from-held` or `--stovl-land`), so a client this check cannot see -
its flags made somewhere it does not read - fails as it runs.

**The space** is every statement or `COMMAND` in tests/cmake/*.cmake and
tests/CMakeLists.txt, and every command line in tools/*.sh (the scripts run
by hand, four_machines.sh among them), holding `--fly`, `--predict` or
`--test-pilot`, outside comments. **Left out, each named**: the server's own `--fly ID@LAT,LON` (an
aircraft it flies itself, no client's) - a `--fly` followed by a word with
`@`, or in a statement naming the server program - and those in NOT_CLIENTS
below, with why. Each of the rest is in exactly one class; one in none
fails, as does `--gear` beside `--from-held` or `--stovl-land`, and an entry
in either list that matches nothing. The counts are printed.

    python3 clients_gear_stated.py <the project's root>
"""
import os
import re
import sys

# The tests that mean a client's gear down: file -> why.
MEANT_DOWN = {
    'tests/cmake/client_joins_s23_flaps_out.cmake':
        "PLAIN's client asks no levers, so its test pilot states her gear: the "
        "S.23's does not retract, and she starts on final",
}

# Statements holding a flying flag that start no client that flies: (file,
# a word the statement holds) -> why.
NOT_CLIENTS = {
    ('tests/cmake/server_flags.cmake', '_expected'):
        "the server's flags, listed for its help to be checked against",
    ('tests/CMakeLists.txt', 'the_cli_refuses_an_argument_it_does_not_know'):
        "glideslope_cli given `--fly` with no command, refused as an argument it does not know",
}

FLYING = ('--fly', '--predict', '--test-pilot')
SERVER = re.compile(r'glideslope_server|\$\{SERVER\}')


def tokens(text):
    """The words of a CMake file with their lines, comments left out, each
    quoted argument's words split out of it; and `(` and `)`."""
    out = []
    i, n, line = 0, len(text), 1
    while i < n:
        c = text[i]
        if c == '\n':
            line += 1
            i += 1
        elif c.isspace():
            i += 1
        elif text.startswith('#[[', i) or text.startswith('#[=[', i):
            close = ']]' if text.startswith('#[[', i) else ']=]'
            j = text.find(close, i)
            j = n if j < 0 else j + len(close)
            line += text.count('\n', i, j)
            i = j
        elif c == '#':
            j = text.find('\n', i)
            i = n if j < 0 else j
        elif c in '()':
            out.append((c, line))
            i += 1
        elif c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == '\\' else 1
            for word in text[i + 1:j].split():
                out.append((word, line))
            line += text.count('\n', i, j)
            i = j + 1
        else:
            j = i
            while j < n and not text[j].isspace() and text[j] not in '()"':
                j += 1
            out.append((text[i:j], line))
            i = j
    return out


def segments(toks):
    """Each top-level statement's words, split at its `COMMAND`s - one client
    or server started, or one variable set - each with its whole statement's
    words (a test's NAME is in the part before its COMMAND)."""
    out, depth, current, statement = [], 0, [], []

    def end(part):
        if part:
            out.append((part, statement))

    for word, line in toks:
        if word == '(':
            depth += 1
            continue
        if word == ')':
            depth -= 1
            if depth == 0:
                end(current)
                current = []
            continue
        if depth == 0:
            end(current)
            statement = [word]
            current = [(word, line)]
            continue
        statement.append(word)
        if word == 'COMMAND':
            end(current)
            current = []
            continue
        current.append((word, line))
    end(current)
    return out


def classify(rel, seg, statement):
    """The class of a segment holding a flying flag, or None where it is
    unstated, with what was found."""
    words = [w for w, _ in seg]
    # Flags passed whole (`-DARGS=--fly`) are read as the words they are.
    flat = []
    for w in words:
        flat.extend(w.split('=', 1)[1].split() if w.startswith('-DARGS=') else [w])
    flags = [w for w in flat if w in FLYING]
    if not flags:
        return None
    if '--fly' in flags and SERVER.search(' '.join(words)):
        return 'left out: the server'
    if '--fly' in flags:
        at = flat.index('--fly')
        if at + 1 < len(flat) and '@' in flat[at + 1]:
            return 'left out: the server'
    for (file, word) in NOT_CLIENTS:
        if file == rel and word in statement:
            return 'left out: named ' + word
    gear = None
    if '--gear' in flat:
        at = flat.index('--gear')
        gear = flat[at + 1] if at + 1 < len(flat) else ''
    if '--test-pilot' in flags:
        if '--test-pilot-gear' in flat:
            at = flat.index('--test-pilot-gear')
            gear = flat[at + 1] if at + 1 < len(flat) else ''
            return gear if gear in ('up', 'down') else 'unstated'
        return 'as her levers put it'
    held = '--from-held' in flat
    landing = '--stovl-land' in flat
    if (held or landing) and gear is not None:
        return 'contradicted'
    if held:
        return "the server's levers"
    if landing:
        return 'landing her'
    if gear in ('up', 'down'):
        return gear
    return 'unstated'


def shell_segments(text):
    """Each command line of a shell script - its continued lines joined,
    its comments left out - as its words, each with the line it begins on."""
    out, current, start = [], [], 0
    for n, raw in enumerate(text.split('\n'), 1):
        line = re.sub(r'(^|\s)#.*$', '', raw)
        if not current:
            start = n
        cont = line.rstrip().endswith('\\')
        current.extend(line.rstrip().rstrip('\\').split())
        if not cont:
            if current:
                words = [(w.strip('"\''), start) for w in current]
                out.append((words, [w for w, _ in words]))
            current = []
    return out


def survey(source):
    """`source` is the project's root: its tests/ and tools/ are read."""
    found = []
    tests = os.path.join(source, 'tests')
    cmake = os.path.join(tests, 'cmake')
    files = [os.path.join(tests, 'CMakeLists.txt')]
    files += [os.path.join(cmake, f) for f in sorted(os.listdir(cmake)) if f.endswith('.cmake')]
    tools = os.path.join(source, 'tools')
    scripts = [os.path.join(tools, f) for f in sorted(os.listdir(tools)) if f.endswith('.sh')]
    for path in files + scripts:
        rel = os.path.relpath(path, source).replace(os.sep, '/')
        text = open(path, encoding='utf-8').read()
        segs = shell_segments(text) if path.endswith('.sh') else segments(tokens(text))
        for seg, statement in segs:
            c = classify(rel, seg, statement)
            if c is not None:
                found.append((rel, seg[0][1] if seg else 0, c))
    return found


def main():
    found = survey(sys.argv[1])
    classes = {}
    failed = False
    for rel, line, c in found:
        if c == 'down' and rel not in MEANT_DOWN:
            print(f'{rel}:{line}: gear down, its file not in MEANT_DOWN')
            failed = True
            continue
        if c in ('unstated', 'contradicted'):
            why = ('flies her with her gear unstated: --gear up or --gear down'
                   if c == 'unstated' else '--gear beside --from-held or --stovl-land')
            print(f'{rel}:{line}: {why}')
            failed = True
            continue
        classes.setdefault(c, []).append((rel, line))
    for f in sorted(set(MEANT_DOWN) - {r for r, _ in classes.get('down', [])}):
        print(f'MEANT_DOWN names {f}, which flies no client gear down')
        failed = True
    seen = {(r, c.split('named ', 1)[1]) for r, _, c in found if c.startswith('left out: named ')}
    for f in sorted(set(NOT_CLIENTS) - seen):
        print(f'NOT_CLIENTS names {f}, which is not there')
        failed = True
    total = len(found)
    counted = sum(len(v) for v in classes.values())
    order = ('up', 'down', "the server's levers", 'landing her', 'as her levers put it',
             'left out: the server')
    print(f'{total} statements in the multi-process tests hold a flying flag: '
          + ', '.join(f'{len(classes.get(c, []))} {c}' for c in order)
          + f', {total - counted} failing')
    named = sum(len(v) for c, v in classes.items() if c.startswith('left out: named '))
    print(f'and {named} left out, named in NOT_CLIENTS')
    left = sorted(c for c in set(classes) - set(order) if not c.startswith('left out: named '))
    if left:
        print('and classes this check does not count: ' + ', '.join(left))
        failed = True
    if failed or counted != total:
        sys.exit(1)


if __name__ == '__main__':
    main()

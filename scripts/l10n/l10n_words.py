#!/usr/bin/env python3
"""
The dictionary for text drawn by code (kvtr and friends, see indra/newview/kvlang.h).

  l10n_words.py missing LANG [FILE]   what the code asks for that dict/LANG.tsv does not have yet
  l10n_words.py merge   LANG FILE     check a finished list (english TAB context TAB translation) and add it
  l10n_words.py build   LANG          check dict/LANG.tsv and write skins/default/xui/LANG/s24_words.xml

dict/LANG.tsv is the source of truth: english TAB context TAB translation, one per line, UTF-8.
limits.tsv gives the room a word has on screen: english TAB most characters TAB where.
The same dictionary is used by l10n_fill.py when it fills layout files.
"""
import collections
import glob
import io
import os
import re
import sys
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
NEWVIEW = os.path.abspath(os.path.join(HERE, '..', '..', 'indra', 'newview'))
XUI = os.path.join(NEWVIEW, 'skins', 'default', 'xui')
sys.path.insert(0, HERE)
import l10n_fill as fill   # noqa: E402  (tokens, memory)

LITERAL = r'"(?:[^"\\\n]|\\.)*"'
STRINGS = r'(' + LITERAL + r'(?:\s*' + LITERAL + r')*)'
CALLS = re.compile(r'\b(kvtr|kvtrf|KVTR_NOOP)\(\s*' + STRINGS + r'(?:\s*,\s*(' + LITERAL + r'))?')
ESCAPE = re.compile(r'\\(x[0-9A-Fa-f]{1,2}|[0-7]{1,3}|u[0-9A-Fa-f]{4}|.)')
SIMPLE = {'n': b'\n', 't': b'\t', 'r': b'\r', '"': b'"', "'": b"'", '\\': b'\\'}


def unescape(chunk):
    """the text the compiler would make of one or more adjacent literals"""
    out = b''
    for literal in re.findall(LITERAL, chunk):
        body, at = literal[1:-1], 0
        for m in ESCAPE.finditer(body):
            out += body[at:m.start()].encode('utf-8')
            e = m.group(1)
            if e[0] == 'x':
                out += bytes([int(e[1:], 16)])
            elif e[0] == 'u':
                out += chr(int(e[1:], 16)).encode('utf-8')
            elif e[0] in '01234567':
                out += bytes([int(e, 8)])
            else:
                out += SIMPLE.get(e, e.encode('utf-8'))
            at = m.end()
        out += body[at:].encode('utf-8')
    return out.decode('utf-8', errors='replace')


def asked_for():
    """{(english, context): [files]} from the code"""
    found = collections.OrderedDict()
    for path in sorted(glob.glob(os.path.join(NEWVIEW, '*.cpp'))):
        if os.path.basename(path) == 'kvlang.cpp':
            continue
        source = io.open(path, encoding='utf-8-sig', errors='replace').read()
        for m in CALLS.finditer(source):
            context = unescape(m.group(3)) if m.group(3) and m.group(1) == 'kvtr' else ''
            found.setdefault((unescape(m.group(2)), context), []).append(os.path.basename(path))
    return found


def dictionary_path(lang):
    return os.path.join(HERE, 'dict', lang + '.tsv')


def read_dictionary(lang):
    words = collections.OrderedDict()
    path = dictionary_path(lang)
    if os.path.exists(path):
        for number, line in enumerate(io.open(path, encoding='utf-8-sig'), 1):
            line = line.rstrip('\r\n')
            if not line or line.startswith('#'):
                continue
            parts = line.split('\t')
            if len(parts) != 3:
                sys.exit('%s line %d: need english TAB context TAB translation' % (path, number))
            if parts[2].strip():
                words[(parts[0], parts[1])] = parts[2]
    return words


def limits():
    found = {}
    path = os.path.join(HERE, 'limits.tsv')
    if os.path.exists(path):
        for line in io.open(path, encoding='utf-8'):
            parts = line.rstrip('\r\n').split('\t')
            if len(parts) >= 2 and not line.startswith('#'):
                found[parts[0]] = (int(parts[1]), parts[2] if len(parts) > 2 else '')
    return found


def room(text):
    # a full-width character takes about two
    return sum(2 if ord(c) > 0x2E80 else 1 for c in text)


def missing(lang, out_path=None):
    asked = asked_for()
    have = read_dictionary(lang)
    memory = fill.memory_of(lang, with_dictionary=False)
    low = {k.lower(): v for k, v in memory.items()}
    limit = limits()
    rows = []
    for (english, context), files in asked.items():
        if (english, context) in have:
            continue
        seen = memory.get(english) or low.get(english.lower())
        hint = ' | '.join(t for t, _ in seen.most_common(3)) if seen else ''
        rows.append((english, context, hint, str(limit[english][0]) if english in limit else '',
                     limit.get(english, ('', ''))[1] or ', '.join(sorted(set(files)))))
    text = 'english\tcontext\tused_before_as\tmost_characters\twhere\n' + ''.join('\t'.join(r) + '\n' for r in rows)
    if out_path:
        io.open(out_path, 'w', encoding='utf-8', newline='\n').write(text)
    else:
        sys.stdout.write(text)
    print('%s: code asks for %d, dictionary has %d of them, %d missing' % (lang, len(asked), len(asked) - len(rows), len(rows)))


SCRIPTS = {'ru': '[\u0400-\u04ff]', 'ja': '[\u3040-\u30ff\u4e00-\u9fff]', 'zh': '[\u4e00-\u9fff]'}


def merge(lang, path):
    """adds to the dictionary only what passes: known phrases, placeholders intact, clean characters"""
    asked = asked_for()
    have = read_dictionary(lang)
    new = collections.OrderedDict()
    for line in io.open(path, encoding='utf-8-sig'):
        p = line.rstrip('\r\n').split('\t')
        if len(p) == 3 and p[0] != 'english' and p[2].strip():
            new.setdefault((p[0], p[1]), p[2])
    names = lambda t: sorted(re.findall(r'\[[A-Za-z_]+\]', t))
    unknown = [k for k in new if k not in asked]
    broken = [k for k, v in new.items() if names(k[0]) != names(v) or fill.tokens(k[0]) != fill.tokens(v)
              or re.search('[\x00-\x08\x0b-\x1f\ufffd\x80-\x9f]|Ã[\x80-\xbf]|â€', v)]
    foreign = [k for k, v in new.items() if lang in SCRIPTS and len(k[0].split()) >= 3 and not re.search(SCRIPTS[lang], v)]
    add = [(k, v) for k, v in new.items() if k in asked and k not in have and k not in broken]
    with io.open(dictionary_path(lang), 'a', encoding='utf-8', newline='\n') as out:
        for key, value in add:
            out.write('%s\t%s\t%s\n' % (key[0], key[1], value))
    sys.stdout.reconfigure(encoding='utf-8')
    print('%s: added %d; not asked for %d, placeholder or character faults %d, sentences without the language\'s script %d, still missing %d'
          % (lang, len(add), len(unknown), len(broken), len(foreign), sum(k not in have and k not in dict(add) for k in asked)))
    for k in broken[:12]:
        print('   fault', k[0], '->', new[k])
    return 1 if broken else 0


def build(lang):
    asked = asked_for()
    have = read_dictionary(lang)
    limit = limits()
    problems, long_ones = [], []
    root = ET.Element('words')
    written = 0
    for key, files in asked.items():
        english, context = key
        text = have.get(key)
        if text is None:
            continue
        if fill.tokens(english) != fill.tokens(text) or sorted(re.findall(r'\[[A-Z_]+\]', english)) != sorted(re.findall(r'\[[A-Z_]+\]', text)):
            problems.append('placeholders differ: %r -> %r' % (english, text))
            continue
        if english in limit and room(text) > limit[english][0]:
            long_ones.append('%r -> %r is %d, room for %d (%s)' % (english, text, room(text), limit[english][0], limit[english][1]))
        e = ET.SubElement(root, 'word')
        e.set('en', english)
        if context:
            e.set('ctx', context)
        e.set('to', text)
        written += 1
    target = os.path.join(XUI, lang, 's24_words.xml')
    body = ET.tostring(root, encoding='unicode').replace('<word ', '\n  <word ').replace('</words>', '\n</words>')
    io.open(target, 'w', encoding='utf-8', newline='\n').write('<?xml version="1.0" encoding="utf-8" standalone="yes" ?>\n' + body + '\n')
    ET.parse(target)
    unused = [k for k in have if k not in asked]
    sys.stdout.reconfigure(encoding='utf-8')
    print('%s: wrote %d of the %d the code asks for (%.0f%%); %d dictionary entries are not asked for by code'
          % (lang, written, len(asked), 100.0 * written / max(1, len(asked)), len(unused)))
    print('placeholder problems: %d   too long: %d' % (len(problems), len(long_ones)))
    for p in problems + long_ones:
        print('  ', p)
    return 1 if problems else 0


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'missing':
        sys.stdout.reconfigure(encoding='utf-8')
        missing(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    elif len(sys.argv) == 4 and sys.argv[1] == 'merge':
        sys.exit(merge(sys.argv[2], sys.argv[3]))
    elif len(sys.argv) == 3 and sys.argv[1] == 'build':
        sys.exit(build(sys.argv[2]))
    else:
        sys.exit(__doc__)

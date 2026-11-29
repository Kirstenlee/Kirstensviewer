#!/usr/bin/env python3
"""
@file l10n_layout.py
@brief Translating the layout files: list what still shows in English, check what comes back, write it in

Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

  l10n_layout.py export LANG DIR   write DIR/gap_*.tsv: the work list (see README.md)
  l10n_layout.py check  LANG DIR   check DIR/gapdone_*.tsv, change nothing
  l10n_layout.py apply  LANG DIR   check, write into skins/default/xui/LANG, then verify
"""
import collections
import glob
import io
import json
import os
import re
import sys
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import l10n_fill as fill      # noqa: E402

INDRA = os.path.abspath(os.path.join(HERE, '..', '..', 'indra'))
KEEP_DIR = os.path.join(HERE, 'keep')
DEVELOPER = ('floater_test_', 'floater_font_test', 'floater_ui_preview', 'floater_widget', 'floater_aaa')
# files the viewer loads without naming them in a way that can be searched for
ALWAYS = ('notifications.xml', 'strings.xml', 'menu_viewer.xml', 'menu_viewer_icons.xml', 'menu_login.xml')
ALWAYS_PREFIX = ('role_actions', 'teleport', 'control_table', 'language', 'widgets')
SCRIPTS = {'ru': '[\u0400-\u04ff]', 'ja': '[\u3040-\u30ff\u4e00-\u9fff]', 'zh': '[\u4e00-\u9fff]'}


# ---------------------------------------------------------------- what there is to translate
def loaded_files():
    """the English layout files the viewer can load: named by the code or by another layout file"""
    names = set()
    for dirpath, dirs, files in os.walk(INDRA):
        dirs[:] = [d for d in dirs if not d.startswith('build') and d not in ('xui', '.svn')]
        for n in files:
            if n.endswith(('.cpp', '.h')):
                names.update(re.findall(r'"([A-Za-z0-9_.]+)"', io.open(os.path.join(dirpath, n), encoding='utf-8', errors='replace').read()))
    for name in fill.english_files():
        text = io.open(os.path.join(fill.XUI, 'en', name), encoding='utf-8-sig', errors='replace').read()
        names.update(x for x in re.findall(r'"([A-Za-z0-9_.]+)"', text) if x.endswith('.xml') and x != name)
    out = []
    for name in fill.english_files():
        stem = name[:-4]
        short = stem[len('floater_'):] if stem.startswith('floater_') else stem
        if name in ALWAYS or name.startswith(ALWAYS_PREFIX) or name in names or stem in names or short in names:
            out.append(name)
    return out


def untranslatable():
    """(file, element path) of every English element marked translate="false" """
    out = set()
    for name in fill.english_files():
        def walk(e, path):
            if e.get('translate') == 'false':
                out.add((name, path))
            seen = collections.Counter(fill.key_of(c) for c in e)
            for c in e:
                k = fill.key_of(c)
                walk(c, path + ((k if k and seen[k] == 1 else None),))
        walk(fill.parse(os.path.join(fill.XUI, 'en', name)), ())
    return out


def kept(lang):
    """texts a translator decided to leave in English: not asked again unless the English changes"""
    out = set()
    path = os.path.join(KEEP_DIR, lang + '.tsv')
    if os.path.exists(path):
        for line in io.open(path, encoding='utf-8'):
            p = line.rstrip('\n').split('\t')
            if len(p) == 4:
                out.add(tuple(p))
    return out


def keep_row(name, path, key, english):
    return (name, '/'.join(path), key, fill.clean(english).replace('\t', ' '))


def wanted(lang):
    plain = set()
    for path, key, node, english, width, font in fill.units(fill.Node(fill.parse(os.path.join(fill.XUI, 'en', 'menu_viewer.xml')))):
        plain.add((key, english))
    skip, left = untranslatable(), kept(lang)
    rows = []
    for name in loaded_files():
        if name.startswith(DEVELOPER):
            continue
        tree, state = fill.merged_tree(name, lang)
        for path, key, node, english, width, font in fill.units(tree):
            if None in path or 'state_holder' in path or (name, path) in skip:
                continue
            shown = node.changed.get(key)
            if shown is not None and fill.clean(shown):
                continue
            # the icon menu takes the plain menu's words when applied
            if name == 'menu_viewer_icons.xml' and (key, fill.picture_and_words(english)[1]) in plain:
                continue
            if keep_row(name, path, key, english) in left:
                continue
            wraps = node.attrib.get('wrap') == 'true' or node.attrib.get('word_wrap') == 'true'
            rows.append((name, path, key, node.tag, fill.clean(english), width, wraps))
    return rows


def english_with_breaks():
    """(file, path, attribute) -> the English with its line breaks"""
    out = {}
    for name in fill.english_files():
        def walk(e, path):
            raw = dict(e.attrib)
            text = fill.full_text(e)
            if text:
                raw['#text'] = '\n'.join(line.strip() for line in text.split('\n'))
            for k, v in raw.items():
                out.setdefault((name, path, k), v)
            seen = collections.Counter(fill.key_of(c) for c in e)
            for c in e:
                k = fill.key_of(c)
                walk(c, path + ((k if k and seen[k] == 1 else None),))
        walk(fill.parse(os.path.join(fill.XUI, 'en', name)), ())
    return out


def escape(s):
    return s.replace('\\', '\\\\').replace('\t', '\\t').replace('\r', '').replace('\n', '\\n')


def unescape(s):
    return re.sub(r'\\(.)', lambda m: {'n': '\n', 't': '\t', '\\': '\\'}.get(m.group(1), '\\' + m.group(1)), s)


def export(lang, work):
    os.makedirs(work, exist_ok=True)
    raw = english_with_breaks()
    memory = fill.memory_of(lang)
    parts = collections.defaultdict(list)
    index = {}
    for i, (name, path, key, tag, english, width, wraps) in enumerate(wanted(lang)):
        text = raw.get((name, path, key), english)
        index[str(i)] = [name, list(path), key, text]
        room = ''
        if not name.startswith('menu') and name not in ('notifications.xml', 'strings.xml') and key not in ('tool_tip', 'title', '#text') \
                and tag in fill.PADDING and width and width > 0 and not wraps:
            room = str(max(len(english), int((width - fill.PADDING[tag]) / 6.5)))
        seen = memory.get(english)
        hint = ' | '.join(escape(t) for t, _ in seen.most_common(3)) if seen else ''
        group = 'A' if name.startswith('menu') or name in ('notifications.xml', 'strings.xml') else 'B'
        where = '%s %s <%s %s>' % (name, '/'.join(path[-3:]), tag, key)
        parts[group].append('\t'.join((str(i), where, escape(text), hint, room)))
    for old in glob.glob(os.path.join(work, 'gap_*.tsv')) + glob.glob(os.path.join(work, 'gapdone_*.tsv')):
        os.replace(old, old + '.old')
    for group, rows in sorted(parts.items()):
        words = sum(len(r.split('\t')[2].split()) for r in rows)
        pieces = max(1, -(-words // 9000))
        size = -(-len(rows) // pieces)
        for p in range(pieces):
            file_name = 'gap_%s%d.tsv' % (group, p + 1)
            chunk = rows[p * size:(p + 1) * size]
            io.open(os.path.join(work, file_name), 'w', encoding='utf-8', newline='\n').write(
                'id\twhere\tenglish\tused_before_as\tmost_characters\n' + '\n'.join(chunk) + '\n')
            print('%s %s: %d rows, %d words' % (lang, file_name, len(chunk), sum(len(r.split('\t')[2].split()) for r in chunk)))
    json.dump(index, io.open(os.path.join(work, 'gap_index.json'), 'w', encoding='utf-8'), ensure_ascii=False)
    if not index:
        print('%s: nothing to translate' % lang)


# ---------------------------------------------------------------- putting the answers back
def placeholders(s):
    # punctuation after a web address is not part of it
    return fill.tokens(re.sub(r'((?:https?|secondlife):///?[A-Za-z0-9\-._~:/?#@!$&\'()*+;=%\[\]]*[A-Za-z0-9/#=_%\-\]])', r' \1 ', s))


def blank_popups(lang):
    english = {e.get('name'): e for e in fill.parse(os.path.join(fill.XUI, 'en', 'notifications.xml')) if e.tag == 'notification'}
    path = os.path.join(fill.XUI, lang, 'notifications.xml')
    return {e.get('name') for e in fill.parse(path) if e.tag == 'notification' and e.get('name') in english
            and fill.full_text(english[e.get('name')]) and not fill.full_text(e)}


def fill_blank_popups(lang):
    """any message left empty gets the English back"""
    names = blank_popups(lang)
    if names:
        path = os.path.join(fill.XUI, lang, 'notifications.xml')
        root = fill.parse(path)
        english = {e.get('name'): e for e in fill.parse(os.path.join(fill.XUI, 'en', 'notifications.xml')) if e.tag == 'notification'}
        for e in root:
            if e.tag == 'notification' and e.get('name') in names:
                e.text = '\n' + fill.full_text(english[e.get('name')]) + '\n'
                for c in e:
                    c.tail = None
        fill.write_xml(root, path)
    return len(names)


def layout_same(a, b):
    return fill.clean(a) == fill.clean(b)


def read_answers(lang, work):
    index = json.load(io.open(os.path.join(work, 'gap_index.json'), encoding='utf-8'))
    got = {}
    for path in sorted(glob.glob(os.path.join(work, 'gapdone_*.tsv'))):
        for line in io.open(path, encoding='utf-8-sig'):
            p = line.rstrip('\r\n').split('\t')
            if len(p) >= 2 and p[0] in index and p[1].strip():
                got[p[0]] = p[1]
    missing = [i for i in index if i not in got]
    skip = untranslatable()
    fills, keeps, faults = collections.defaultdict(list), [], []
    foreign = same = 0
    for rid, value in got.items():
        name, path, key, english = index[rid]
        if value == 'KEEP' or (name, tuple(path)) in skip:
            keeps.append(keep_row(name, path, key, english))
            continue
        text = unescape(value)
        brackets = lambda s: (s.count('['), s.count(']'))
        if placeholders(english) != placeholders(text) or brackets(english) != brackets(text) \
                or english.count('<nolink>') != text.count('<nolink>') or english.count('</nolink>') != text.count('</nolink>'):
            faults.append((rid, name, english[:70], text[:70]))
            continue
        if re.search('[\x00-\x08\x0b-\x1f\ufffd\x80-\x9f]|Ã[\x80-\xbf]|â€', text):
            faults.append((rid, name, 'bad characters', text[:70]))
            continue
        if key != '#text' and '\n' in text and '\n' not in english:
            text = ' '.join(text.split('\n'))
        if lang in SCRIPTS and len(english.split()) >= 3 and not re.search(SCRIPTS[lang], text):
            foreign += 1
        same += text == english and len(english.split()) >= 3
        # the same word in this language looks untranslated to the viewer: remember it was decided
        if layout_same(text, english):
            keeps.append(keep_row(name, path, key, english))
        fills[name].append({'path': path, 'key': key, 'text': text, 'english': english})
    total = sum(len(v) for v in fills.values())
    print('%s: asked %d, answered %d, missing %d | to write %d, kept in English %d, placeholder or character faults %d, wrong script %d, sentences unchanged %d'
          % (lang, len(index), len(got), len(missing), total, len(keeps), len(faults), foreign, same))
    for x in faults[:12]:
        print('   fault', x)
    hard = len(missing) > len(index) * 0.01 or foreign > max(40, total * 0.05) or len(faults) > max(60, total * 0.03)
    return fills, keeps, hard


def apply(lang, work, write):
    fills, keeps, hard = read_answers(lang, work)
    if hard:
        sys.exit('too many faults: nothing written')
    if not write:
        return
    before = fill.snapshot(lang)
    for name, rows in sorted(fills.items()):
        en_root = fill.parse(os.path.join(fill.XUI, 'en', name))
        target = os.path.join(fill.XUI, lang, name)
        if os.path.exists(target):
            loc_root = fill.parse(target)
        else:
            loc_root = ET.Element(en_root.tag)
            if en_root.attrib.get('name'):
                loc_root.set('name', en_root.attrib['name'])
        if loc_root.attrib.get('name', '') != en_root.attrib.get('name', ''):
            for e in loc_root.iter():
                for a in fill.GEOMETRY:
                    e.attrib.pop(a, None)
            loc_root.set('name', en_root.attrib.get('name', ''))
        for row in rows:
            if row['key'] == '#text' and '\n' in row['text']:
                row = dict(row, text='\n' + row['text'] + '\n')
            fill.add_fill(en_root, loc_root, row)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        fill.write_xml(loc_root, target)
        fill.parse(target)
    blanked = fill_blank_popups(lang)
    fill.menus(lang)

    if keeps:
        os.makedirs(KEEP_DIR, exist_ok=True)
        rows = sorted(kept(lang) | set(keeps))
        io.open(os.path.join(KEEP_DIR, lang + '.tsv'), 'w', encoding='utf-8', newline='\n').write(''.join('\t'.join(r) + '\n' for r in rows))

    after = fill.snapshot(lang)
    meant = {(n, tuple(x['path']), x['key']): fill.clean(x['text']) for n, rows in fills.items() for x in rows}
    landed = sum(1 for k, v in meant.items() if after.get(k) == v)
    english = {}
    for n in fill.english_files():
        for path, key, node, en, width, font in fill.units(fill.Node(fill.parse(os.path.join(fill.XUI, 'en', n)))):
            english[(n, path, key)] = en
    # text that was translated before and now shows something else, without being asked for
    lost = [(k, before[k], after.get(k)) for k in before
            if after.get(k) != before[k] and k not in meant and before[k] and before[k] != english.get(k)]
    print('   in place %d of %d, previously translated text changed %d, blank pop-ups %d (filled with English: %d)'
          % (landed, len(meant), len(lost), len(blank_popups(lang)), blanked))
    for x in lost[:6]:
        print('   changed', x[0][0], x[0][1][-2:], repr(x[1][:50]), '->', repr((x[2] or '')[:50]))
    if lost or blank_popups(lang) or landed < len(meant) * 0.97:
        sys.exit('verification failed: look before committing')


if __name__ == '__main__':
    sys.stdout.reconfigure(encoding='utf-8')
    if len(sys.argv) != 4 or sys.argv[1] not in ('export', 'check', 'apply'):
        sys.exit(__doc__[__doc__.index('  l10n_layout.py export'):])
    if sys.argv[1] == 'export':
        export(sys.argv[2], sys.argv[3])
    else:
        apply(sys.argv[2], sys.argv[3], sys.argv[1] == 'apply')

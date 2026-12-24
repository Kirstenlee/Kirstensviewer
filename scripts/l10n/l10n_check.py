#!/usr/bin/env python3
"""
@file l10n_check.py
@brief Release QA: what new content still needs translating, and the faults a localisation pass can introduce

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

  l10n_check.py            report (exit code 1 when something needs attention)
  l10n_check.py baseline   record today's English as translated: run when a localisation pass is finished

What it reports
  1. new or reworded English in the layout files since the baseline (translations of reworded text are now stale)
  2. drawn text the code asks for that a dictionary lacks, and drawn windows that never ask the dictionary
  3. faults: unreadable files, blank pop-up messages, translated internal values, menu entries with no words
"""
import collections
import glob
import io
import os
import re
import sys
import unicodedata
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import l10n_fill as fill      # noqa: E402
import l10n_words as drawn    # noqa: E402

LANGS = 'da de es fr it ja nl pl pt ru tr zh'.split()
BASELINE = os.path.join(HERE, 'baseline.tsv')
DEVELOPER = ('floater_test_', 'floater_font_test', 'floater_ui_preview')
# radio values the code reads: a translated one breaks the window
INTERNAL_VALUES = ('floater_preferences_proxy.xml', 'floater_pick_track.xml')


def english_now():
    """{(file, element path, attribute): English} for everything meant to be translated"""
    out = {}
    for name in fill.english_files():
        if name.startswith(DEVELOPER):
            continue
        root = fill.parse(os.path.join(fill.XUI, 'en', name))
        skipped = set()

        def marked(e, path):
            if e.get('translate') == 'false':
                skipped.add(path)
            seen = collections.Counter(fill.key_of(c) for c in e)
            for c in e:
                k = fill.key_of(c)
                marked(c, path + ((k if k and seen[k] == 1 else None),))
        marked(root, ())
        for path, key, node, english, width, font in fill.units(fill.Node(root)):
            if None in path or path in skipped or 'state_holder' in path:
                continue
            out[(name, '/'.join(path), key)] = fill.clean(english)
    return out


def write_baseline():
    rows = english_now()
    with io.open(BASELINE, 'w', encoding='utf-8', newline='\n') as out:
        for (name, path, key), text in sorted(rows.items()):
            out.write('%s\t%s\t%s\t%s\n' % (name, path, key, text.replace('\\', '\\\\').replace('\t', ' ')))
    print('baseline written: %d English texts' % len(rows))


def read_baseline():
    if not os.path.exists(BASELINE):
        return None
    out = {}
    for line in io.open(BASELINE, encoding='utf-8'):
        p = line.rstrip('\n').split('\t')
        if len(p) == 4:
            out[(p[0], p[1], p[2])] = p[3]
    return out


def new_content():
    old = read_baseline()
    if old is None:
        print('1. layout text: no baseline yet (run "l10n_check.py baseline" after a finished pass)')
        return 1
    now = english_now()
    added = [k for k in now if k not in old]
    reworded = [k for k in now if k in old and now[k].replace('\\', '\\\\') != old[k]]
    print('1. layout text since the last pass: %d new, %d reworded' % (len(added), len(reworded)))
    for title, keys in (('new', added), ('reworded', reworded)):
        for k in sorted(keys)[:40]:
            print('     %-8s %s %s <%s> %s' % (title, k[0], k[1][-50:], k[2], now[k][:70]))
        if len(keys) > 40:
            print('     ... %d more' % (len(keys) - 40))
    return len(added) + len(reworded)


def drawn_text():
    asked = drawn.asked_for()
    lacking = {lang: sum(k not in drawn.read_dictionary(lang) for k in asked) for lang in LANGS}
    total = sum(lacking.values())
    print('2. drawn text: %d phrases asked for; missing: %s' % (len(asked), 'none' if not total else
          ', '.join('%s %d' % (l, n) for l, n in lacking.items() if n)))
    quiet = []
    for pattern in ('kv*.cpp', 'llfloaterkv*.cpp', 'llfloaterKV*.cpp'):
        for path in glob.glob(os.path.join(drawn.NEWVIEW, pattern)):
            source = io.open(path, encoding='utf-8-sig', errors='replace').read()
            if re.search(r'addText\(|renderUTF8', source) and 'kvtr' not in source and 'KVTR_NOOP' not in source \
                    and re.search(r'"[A-Z][a-z]+ [^"\n]*"', source):
                quiet.append(os.path.basename(path))
    quiet = sorted(set(quiet))
    print('   drawn windows that never ask the dictionary: %s' % (', '.join(quiet) or 'none'))
    return total + len(quiet)


def faults():
    bad = []
    for path in glob.glob(os.path.join(fill.XUI, '*', '*.xml')):
        try:
            ET.parse(path)
        except ET.ParseError as e:
            bad.append('unreadable %s: %s' % (path, e))
    if bad:
        print('3. faults: %d' % len(bad))
        for b in bad[:20]:
            print('    ', b)
        return len(bad)
    english = {e.get('name'): e for e in ET.parse(os.path.join(fill.XUI, 'en', 'notifications.xml')).getroot()
               if e.tag == 'notification'}
    menu = {e.get('name'): e.get('label') for e in ET.parse(os.path.join(fill.XUI, 'en', 'menu_viewer_icons.xml')).getroot().iter()
            if e.get('label')}
    letters = lambda s: any(unicodedata.category(c)[0] == 'L' for c in s)
    for lang in LANGS:
        folder = os.path.join(fill.XUI, lang)
        for e in ET.parse(os.path.join(folder, 'notifications.xml')).getroot():
            if e.tag == 'notification' and e.get('name') in english and fill.full_text(english[e.get('name')]) \
                    and not fill.full_text(e):
                bad.append('%s: blank pop-up %s' % (lang, e.get('name')))
        for name in INTERNAL_VALUES:
            path = os.path.join(folder, name)
            if os.path.exists(path):
                values = {e.get('name'): e.get('value') for e in ET.parse(os.path.join(fill.XUI, 'en', name)).getroot().iter('radio_item')}
                for e in ET.parse(path).getroot().iter('radio_item'):
                    if e.get('value') is not None and values.get(e.get('name')) not in (None, e.get('value')):
                        bad.append('%s: %s translates the internal value of %s' % (lang, name, e.get('name')))
        path = os.path.join(folder, 'menu_viewer_icons.xml')
        if os.path.exists(path):
            for e in ET.parse(path).getroot().iter():
                label, was = e.get('label'), menu.get(e.get('name'))
                if label is not None and was and not letters(label) and letters(was) and len(was.split()[-1]) > 1:
                    bad.append('%s: menu entry %s has no words' % (lang, e.get('name')))
    print('3. faults: %d' % len(bad))
    for b in bad[:20]:
        print('    ', b)
    return len(bad)


if __name__ == '__main__':
    sys.stdout.reconfigure(encoding='utf-8')
    if sys.argv[1:] == ['baseline']:
        write_baseline()
    elif sys.argv[1:]:
        sys.exit(__doc__)
    else:
        found = new_content() + drawn_text() + faults()
        print('result: %s' % ('nothing to do' if not found else '%d item(s) to look at' % found))
        sys.exit(1 if found else 0)

#!/usr/bin/env python3
"""
Fills gaps in the viewer's translation overlays from translations that already exist.

  l10n_fill.py propose LANG WORKDIR   write the proposals and the list to review
  l10n_fill.py apply   LANG WORKDIR   write the overlays (honouring review.decisions.tsv), then verify
  l10n_fill.py menus   LANG           give the icon menu the plain menu's words (run after apply)

It only ever ADDS to indra/newview/skins/default/xui/LANG (and creates files there); text that is already
translated is never changed, and "apply" proves it by re-running the viewer's own merge rules.

WORKDIR gets review.tsv (reused words to check), proposals.json, report.txt.
review.decisions.tsv, written by a reviewer, has one line per change:  <id> TAB drop   or   <id> TAB set TAB <text>
"""
import collections
import copy
import glob
import json
import os
import re
import sys
import unicodedata
import xml.etree.ElementTree as ET

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
NEWVIEW = os.path.join(ROOT, 'indra', 'newview')
XUI = os.path.join(NEWVIEW, 'skins', 'default', 'xui')
FONT = os.path.join(NEWVIEW, 'fonts', 'DejaVuSans.ttf')

ATTRS = ('label', 'label_selected', 'tool_tip', 'title', 'long_title', 'short_title', 'desc', 'empty_text',
         'tentative_text', 'label_checked', 'name_text', 'yestext', 'notext', 'canceltext', 'ignoretext', 'text')
TEXT_TAGS = ('string', 'text', 'floater.string', 'panel.string', 'notification', 'combo_item', 'menu_item_call', 'check_box',
             'button', 'text_editor', 'line_editor', 'global', 'label')
VALUE_TAGS = ('text', 'text_editor')
GEOMETRY = ('left', 'top', 'right', 'bottom', 'width', 'height', 'left_pad', 'top_pad', 'left_delta', 'top_delta',
            'bottom_delta', 'min_width', 'min_height')
# the icon menu is the plain menu again, so it may take the plain menu's words by name
TWINS = {'menu_viewer_icons.xml': 'menu_viewer.xml'}


def words(s):
    return bool(s) and re.search(r'[^\W\d_]{2,}', s) is not None


def clean(s):
    return re.sub(r'\s+', ' ', (s or '').strip())


def tokens(s):
    """placeholders and links that a translation must carry over unchanged"""
    return sorted(re.findall(r'\[[A-Za-z_][A-Za-z0-9_]*(?:,[A-Za-z0-9_]+)*(?=[\],\s])|\{[0-9a-zA-Z_]*\}|%[sd]|secondlife:/{2,3}\S+|https?://\S+', s or ''))


def parse(path):
    return ET.parse(path).getroot()


def full_text(e):
    """the viewer joins all of an element's character data, including what follows its child elements"""
    return ((e.text or '') + ''.join(c.tail or '' for c in e)).strip()


class Node:
    """an element as the merge sees it, remembering what an overlay changed"""

    def __init__(self, e):
        self.tag = e.tag
        self.attrib = dict(e.attrib)
        self.text = clean(full_text(e))
        self.children = [Node(c) for c in list(e)]
        self.changed = {}


def merge(node, up):
    """LLXMLNode::updateNode: the value is always taken, attributes only where they exist, children by name"""
    if up.text != node.text:
        node.changed['#text'] = up.text
    for k, v in up.attrib.items():
        if k in node.attrib:
            node.changed[k] = v
    kids = node.children
    if not kids:
        return
    i = 0
    last = 0
    for u in up.children:
        while True:
            c = kids[i]
            uname = u.attrib.get('name', '')
            cname = c.attrib.get('name', '')
            if not uname:
                uname = u.attrib.get('value', '')
                cname = c.attrib.get('value', '')
            if cname and uname == cname:
                merge(c, u)
                last = i
                i = (i + 1) % len(kids)
                break
            i = (i + 1) % len(kids)
            if i == last:
                break


def key_of(e):
    return e.attrib.get('name') or e.attrib.get('value') or ''


def units(node, path=(), inherited_width=None, font=''):
    """every piece of English a node tree shows: (path of names, key, node)"""
    width = node.attrib.get('width')
    width = int(width) if width and width.lstrip('-').isdigit() else inherited_width
    font = node.attrib.get('font', font)
    for k in ATTRS:
        v = node.attrib.get(k)
        if words(v):
            yield path, k, node, clean(v), width, font
    if node.tag in VALUE_TAGS and words(node.attrib.get('value')):
        yield path, 'value', node, clean(node.attrib['value']), width, font
    if node.tag in TEXT_TAGS and words(node.text):
        yield path, '#text', node, node.text, width, font
    seen = collections.Counter(key_of(c) for c in node.children)
    for c in node.children:
        k = key_of(c)
        # an overlay can only reach an element through names, and only if the name is not shared
        yield from units(c, path + ((k if k and seen[k] == 1 else None),), width, font)


def merged_tree(name, lang):
    """(tree as shown, state) for one English file"""
    tree = Node(parse(os.path.join(XUI, 'en', name)))
    path = os.path.join(XUI, lang, name)
    if not os.path.exists(path):
        return tree, 'nofile'
    other = Node(parse(path))
    if other.attrib.get('name', '') != tree.attrib.get('name', ''):
        return tree, 'badroot'
    merge(tree, other)
    return tree, 'ok'


def english_files():
    return sorted(os.path.basename(f) for f in glob.glob(os.path.join(XUI, 'en', '*.xml'))
                  if not os.path.basename(f).startswith('emoji_') and os.path.basename(f) not in ('fonts.xml', 'language_settings.xml', 'mime_types.xml'))


def snapshot(lang):
    """what the viewer shows now, per (file, path, key), plus what was already translated"""
    shown = {}
    for name in english_files():
        tree, state = merged_tree(name, lang)
        for path, key, node, english, width, font in units(tree):
            shown[(name, path, key)] = clean(node.changed.get(key, english))
    return shown


def measure(text, small):
    try:
        from PIL import ImageFont
        font = measure.cache.get(small)
        if font is None:
            font = measure.cache[small] = ImageFont.truetype(FONT, 11 if small else 12)
        if any(ord(c) > 0x2E80 for c in text):
            return sum(12 if ord(c) > 0x2E80 else font.getlength(c) for c in text)
        return font.getlength(text)
    except Exception:
        return len(text) * (6.2 if small else 6.8)


measure.cache = {}

# how much of a widget's width is not for its words
PADDING = {'button': 8, 'check_box': 22, 'radio_item': 22, 'combo_box': 24, 'combo_item': 24, 'text': 0, 'menu_button': 10,
           'panel': 10, 'tab_container': 10, 'line_editor': 6, 'slider': 60, 'spinner': 40}


def too_wide(file, path, node, key, english, translated, width, font):
    if file.startswith('menu') or file in ('notifications.xml', 'strings.xml') or key in ('tool_tip', 'title') or not width or width <= 0:
        return 0
    # controls kept out of sight behind a drawn view are never seen at their old size
    if 'state_holder' in path or node.attrib.get('visible') == 'false':
        return 0
    if node.tag not in PADDING or (node.tag == 'text' and (node.attrib.get('wrap') == 'true' or node.attrib.get('word_wrap') == 'true')):
        return 0
    if node.tag in ('slider', 'spinner') and node.attrib.get('label_width', '').isdigit():
        room = int(node.attrib['label_width'])
    else:
        room = width - PADDING[node.tag]
    small = 'Small' in font
    need = measure(translated, small)
    # only the translation's fault if it needs more than the English did
    return int(round(need - room)) if need > room and need > measure(english, small) * 1.05 else 0


def memory_of(lang, with_dictionary=True):
    """English -> translations, learnt from every overlay that does match; the dictionary's word wins"""
    memory = collections.defaultdict(collections.Counter)
    for name in english_files():
        try:
            tree, state = merged_tree(name, lang)
        except ET.ParseError:
            continue
        for path, key, node, english, width, font in units(tree):
            got = node.changed.get(key)
            if got and clean(got) != english and tokens(english) == tokens(got):
                memory[english][clean(got)] += 1
    if with_dictionary:
        path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'dict', lang + '.tsv')
        if os.path.exists(path):
            for line in open(path, encoding='utf-8-sig'):
                parts = line.rstrip('\r\n').split('\t')
                if len(parts) == 3 and parts[2] and not parts[1] and tokens(parts[0]) == tokens(parts[2]):
                    memory[parts[0]][parts[2]] += 1000000
    return memory


def propose(lang, work):
    os.makedirs(work, exist_ok=True)
    memory = memory_of(lang)
    twin_words = {}
    for name, source in TWINS.items():
        tree, state = merged_tree(source, lang)
        for path, key, node, english, width, font in units(tree):
            if None not in path and key in node.changed:
                twin_words[(name, path, key, english)] = clean(node.changed[key])

    fills = []
    for name in english_files():
        tree, state = merged_tree(name, lang)
        for path, key, node, english, width, font in units(tree):
            if key in node.changed and clean(node.changed[key]) != english:
                continue
            if None in path:
                continue
            twin = twin_words.get((name, path, key, english))
            if twin and twin != english:
                got, source, others = twin, 'twin', []
            elif english in memory:
                ranked = memory[english].most_common()
                got, source, others = ranked[0][0], 'reuse', [t for t, _ in ranked[1:4]]
            else:
                continue
            if tokens(english) != tokens(got):
                continue
            fills.append({'file': name, 'path': list(path), 'key': key, 'tag': node.tag, 'english': english, 'text': got,
                          'source': source, 'others': others, 'over': too_wide(name, path, node, key, english, got, width, font),
                          'width': width})

    # one line to review per different pairing of reused words, with where it would land
    pairs = collections.OrderedDict()
    for f in fills:
        if f['source'] != 'reuse' and not f['over']:
            continue
        p = pairs.setdefault((f['english'], f['text']), {'uses': [], 'others': f['others'], 'over': 0, 'width': None})
        p['uses'].append('%s:%s<%s %s>' % (f['file'], '/'.join(f['path'][-2:]), f['tag'], f['key']))
        if f['over'] > p['over']:
            p['over'], p['width'] = f['over'], f['width']
    with open(os.path.join(work, 'review.tsv'), 'w', encoding='utf-8') as out:
        out.write('id\tenglish\tproposed\tother_translations\tpixels_too_wide\twidget_width\tuses\texample_places\n')
        ids = {}
        for i, ((english, text), p) in enumerate(pairs.items()):
            ids['%d' % i] = [english, text]
            out.write('%d\t%s\t%s\t%s\t%s\t%s\t%d\t%s\n' % (i, english, text, ' | '.join(p['others']), p['over'] or '',
                                                           p['width'] or '', len(p['uses']), ' ; '.join(p['uses'][:3])))
    before = snapshot(lang)
    json.dump({'fills': fills, 'ids': ids, 'before': [[f, list(p), k, v] for (f, p, k), v in before.items()]},
              open(os.path.join(work, 'proposals.json'), 'w', encoding='utf-8'), ensure_ascii=False)
    print('%s: %d gaps can be filled (%d from the twin menu, %d by reuse); %d pairings to review, %d of them too wide'
          % (lang, len(fills), sum(f['source'] == 'twin' for f in fills), sum(f['source'] == 'reuse' for f in fills), len(pairs),
             sum(1 for p in pairs.values() if p['over'])))


def picture_and_words(label):
    """the leading symbols (emoji and their spacing), then the rest. Letters of any script are words."""
    def symbol(i):
        c = label[i]
        if ord(c) <= 0x24F or c == '[':
            return False
        # a few pictures count as letters (the information sign): they carry the emoji selector or sit in that block
        if 0x2100 <= ord(c) <= 0x214F or label[i + 1:i + 2] == chr(0xFE0F):
            return True
        return unicodedata.category(c)[0] in 'SMC' and unicodedata.name(c, '').find('CJK') < 0
    i = 0
    while i < len(label) and symbol(i):
        i += 1
    if not i:
        return '', label
    while i < len(label) and label[i].isspace():
        i += 1
    return label[:i], label[i:]


def menus(lang):
    """the icon menu says what the plain menu says with a picture in front: give it the plain menu's words"""
    for name, source in TWINS.items():
        tree, state = merged_tree(source, lang)
        plain = {}
        for path, key, node, english, width, font in units(tree):
            got = node.changed.get(key)
            if got and clean(got) != english:
                plain.setdefault((key, english), clean(got))
        shown_before = snapshot(lang)
        tree, state = merged_tree(name, lang)
        fills = []
        for path, key, node, english, width, font in units(tree):
            picture, bare = picture_and_words(english)
            if None in path or key in node.changed or (key, bare) not in plain or tokens(bare) != tokens(plain[(key, bare)]):
                continue
            fills.append({'path': list(path), 'key': key, 'text': picture + picture_and_words(plain[(key, bare)])[1]})
        if not fills:
            print(lang, name, 'nothing to add')
            continue
        en_root = parse(os.path.join(XUI, 'en', name))
        target = os.path.join(XUI, lang, name)
        if os.path.exists(target):
            loc_root = parse(target)
        else:
            loc_root = ET.Element(en_root.tag)
            loc_root.set('name', en_root.attrib.get('name', ''))
        placed = sum(add_fill(en_root, loc_root, f) for f in fills)
        write_xml(loc_root, target)
        parse(target)
        after = snapshot(lang)
        meant = {(name, tuple(f['path']), f['key']): clean(f['text']) for f in fills}
        missed = sum(1 for k, v in meant.items() if after.get(k) != v)
        changed = sum(1 for k in shown_before if after.get(k) != shown_before[k] and k not in meant)
        tree, state = merged_tree(name, lang)
        all_units = list(units(tree))
        done = sum(1 for path, key, node, english, width, font in all_units if clean(node.changed.get(key, english)) != english)
        print('%s %s: added %d, did not take effect %d, changed by accident %d, now %d/%d (%.0f%%)'
              % (lang, name, placed, missed, changed, done, len(all_units), 100.0 * done / len(all_units)))


def decisions(work):
    path = os.path.join(work, 'review.decisions.tsv')
    found = {}
    if os.path.exists(path):
        for line in open(path, encoding='utf-8-sig'):
            parts = line.rstrip('\r\n').split('\t')
            if len(parts) >= 2 and parts[1] == 'drop':
                found[parts[0]] = None
            elif len(parts) >= 3 and parts[1] == 'set' and parts[2].strip():
                found[parts[0]] = parts[2].strip()
            elif line.strip():
                print('ignored decision line:', line.rstrip())
    return found


def find_child(parent, name):
    for c in parent:
        if key_of(c) == name:
            return c
    return None


def add_fill(en_root, loc_root, fill):
    """put one translation into the overlay, creating the named elements that lead to it"""
    en, loc = en_root, loc_root
    for name in fill['path']:
        matches = [c for c in en if key_of(c) == name]
        if len(matches) != 1:
            return False
        en = matches[0]
        found = find_child(loc, name)
        if found is None:
            found = ET.SubElement(loc, en.tag)
            if en.attrib.get('name'):
                found.set('name', en.attrib['name'])
            else:
                found.set('value', en.attrib.get('value', ''))
            # the merge always takes the overlay's text: an empty element would wipe the English
            if full_text(en):
                found.text = full_text(en)
        loc = found
    if fill['key'] == '#text':
        loc.text = fill['text']
        # anything left after a child element would be read as part of the message
        for c in loc:
            c.tail = None
    else:
        loc.set(fill['key'], fill['text'])
    return True


def write_xml(root, path):
    body = ET.tostring(root, encoding='unicode')
    with open(path, 'w', encoding='utf-8', newline='\n') as out:
        out.write('<?xml version="1.0" encoding="utf-8" standalone="yes" ?>\n' + body.rstrip() + '\n')


def apply(lang, work):
    data = json.load(open(os.path.join(work, 'proposals.json'), encoding='utf-8'))
    decided = decisions(work)
    by_pair = {}
    problems = []
    for i, text in decided.items():
        if i not in data['ids']:
            problems.append('decision for unknown id ' + i)
            continue
        english, proposed = data['ids'][i]
        if text is not None and tokens(text) != tokens(english):
            problems.append('id %s: replacement changes a placeholder, dropped: %s' % (i, text))
            text = None
        by_pair[(english, proposed)] = text

    wanted = collections.defaultdict(list)
    dropped = 0
    for f in data['fills']:
        pair = (f['english'], f['text'])
        reviewed = f['source'] == 'reuse' or f['over']
        if reviewed and pair in by_pair:
            if by_pair[pair] is None:
                dropped += 1
                continue
            f = dict(f, text=by_pair[pair])
        wanted[f['file']].append(f)

    unsafe, kept = 0, 0
    for name in list(wanted):
        tree, state = merged_tree(name, lang)
        deliberate = {(path, key) for path, key, node, english, width, font in units(tree)
                      if key in node.changed and clean(node.changed[key]) == english}
        safe = []
        for f in wanted[name]:
            if tokens(f['english']) != tokens(f['text']):
                unsafe += 1
            elif (tuple(f['path']), f['key']) in deliberate:
                kept += 1
            else:
                safe.append(f)
        if safe:
            wanted[name] = safe
        else:
            del wanted[name]

    before = {(f, tuple(p), k): v for f, p, k, v in data['before']}
    written, made, failed, renamed = 0, 0, 0, []
    for name, fills in sorted(wanted.items()):
        en_root = parse(os.path.join(XUI, 'en', name))
        path = os.path.join(XUI, lang, name)
        if os.path.exists(path):
            loc_root = parse(path)
        else:
            loc_root = ET.Element(en_root.tag)
            if en_root.attrib.get('name'):
                loc_root.set('name', en_root.attrib['name'])
            made += 1
        if loc_root.attrib.get('name', '') != en_root.attrib.get('name', ''):
            # ignored until now, so any old sizes in it have never been applied: do not start now
            for e in loc_root.iter():
                for g in GEOMETRY:
                    e.attrib.pop(g, None)
            loc_root.set('name', en_root.attrib.get('name', ''))
            renamed.append(name)
        for f in fills:
            if add_fill(en_root, loc_root, f):
                written += 1
            else:
                failed += 1
        os.makedirs(os.path.dirname(path), exist_ok=True)
        write_xml(loc_root, path)

    # ---- verify with the viewer's own rules
    for p in glob.glob(os.path.join(XUI, lang, '*.xml')):
        try:
            parse(p)
        except ET.ParseError as x:
            problems.append('INVALID XML %s: %s' % (os.path.basename(p), x))
    after = snapshot(lang)
    wanted_text = {}
    for name, fills in wanted.items():
        for f in fills:
            wanted_text[(name, tuple(f['path']), f['key'])] = clean(f['text'])
    landed = sum(1 for k, v in wanted_text.items() if after.get(k) == v)
    missed = [k for k, v in wanted_text.items() if after.get(k) != v]
    # nothing that showed before may show differently unless it was filled on purpose (a renamed root is on purpose)
    changed = [(k, before[k], after.get(k)) for k in before
               if after.get(k) != before[k] and k not in wanted_text and k[0] not in renamed]
    bad_tokens = [k for k, v in wanted_text.items() if after.get(k) == v and tokens(after[k]) != tokens(next(
        f['english'] for f in wanted[k[0]] if tuple(f['path']) == k[1] and f['key'] == k[2]))]
    wide = []
    for name in english_files():
        if name not in wanted:
            continue
        tree, state = merged_tree(name, lang)
        for path, key, node, english, width, font in units(tree):
            if (name, path, key) in wanted_text:
                over = too_wide(name, path, node, key, english, wanted_text[(name, path, key)], width, font)
                if over:
                    wide.append('%s %s "%s" -> "%s" (+%dpx)' % (name, '/'.join(str(x) for x in path[-2:]), english,
                                                              wanted_text[(name, path, key)], over))
    total = len(before)

    def translated(snap):
        english_now = {}
        for name in english_files():
            for path, key, node, english, width, font in units(Node(parse(os.path.join(XUI, 'en', name)))):
                english_now[(name, path, key)] = english
        return sum(1 for k, v in snap.items() if v != english_now.get(k))

    lines = ['%s: wrote %d translations (%d new files), %d dropped on review, %d could not be placed' % (lang, written, made, dropped, failed),
             'files whose ignored translation is now used (root name fixed): %s' % (', '.join(renamed) or 'none'),
             'shown translated: %d -> %d of %d text items (%.0f%% -> %.0f%%)'
             % (translated(before), translated(after), total, 100.0 * translated(before) / total, 100.0 * translated(after) / total),
             'verified in place: %d   did not take effect: %d' % (landed, len(missed)),
             'previously shown text changed by accident: %d' % len(changed),
             'placeholder mismatches: %d' % len(bad_tokens),
             'still too wide: %d' % len(wide)]
    lines += ['refused for a changed placeholder: %d   left as the translator wrote it (same as English): %d' % (unsafe, kept)]
    lines += ['  PROBLEM ' + p for p in problems]
    lines += ['  CHANGED %s %s: %r -> %r' % (k[0], k[1][-2:], a, b) for k, a, b in changed[:30]]
    lines += ['  NOEFFECT %s %s %s' % (k[0], k[1][-3:], k[2]) for k in missed[:30]]
    lines += ['  WIDE ' + w for w in wide[:60]]
    open(os.path.join(work, 'report.txt'), 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    sys.stdout.reconfigure(encoding='utf-8')
    print('\n'.join(lines))
    return 1 if problems and any('INVALID' in p for p in problems) or changed or bad_tokens else 0


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'menus':
        sys.stdout.reconfigure(encoding='utf-8')
        menus(sys.argv[2])
        sys.exit(0)
    if len(sys.argv) != 4 or sys.argv[1] not in ('propose', 'apply'):
        sys.exit(__doc__)
    if sys.argv[1] == 'propose':
        propose(sys.argv[2], sys.argv[3])
    else:
        sys.exit(apply(sys.argv[2], sys.argv[3]))

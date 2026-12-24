# S24 translation tools

These keep the viewer's translations complete and safe. Run them from the S24 folder with Python 3.
On Windows set `PYTHONUTF8=1` first.

Languages: `da de es fr it ja nl pl pt ru tr zh`

## Before every release

    python3 scripts/l10n/l10n_check.py

It takes about a minute and reports:

- English that is new or has been reworded since the last translation pass
- new window text that a language does not have yet
- new hand-drawn windows that never ask for a translation
- faults: unreadable files, blank pop-ups, translated internal values, menu entries with no words

When the work is done and the report is clean:

    python3 scripts/l10n/l10n_check.py baseline

and commit `baseline.tsv` with the translations.

Then look at the viewer in German (long words show clipping) and Japanese (shows character and line wrapping problems).

## Two kinds of text

### 1. Hand-drawn windows (text written in the C++ code)

The code asks for each phrase with `kvtr("...")`, `kvtrf(...)` or `KVTR_NOOP("...")` (see `indra/newview/kvlang.h`).
The translations live in `dict/<language>.tsv`.

    python3 scripts/l10n/l10n_words.py missing de work.tsv    list what German does not have
    python3 scripts/l10n/l10n_words.py merge   de done.tsv    check the finished list and add it
    python3 scripts/l10n/l10n_words.py build   de             write the file the viewer reads

The finished list has three columns separated by tabs: English, context, translation.

### 2. Layout files (menus, pop-up messages, older windows)

    python3 scripts/l10n/l10n_layout.py export de work/de     write the work list (gap_*.tsv)
    python3 scripts/l10n/l10n_layout.py check  de work/de     check the answers, change nothing
    python3 scripts/l10n/l10n_layout.py apply  de work/de     check, write them in, verify

Use a work folder outside the source tree. For each `gap_X.tsv` put the answers in `gapdone_X.tsv`: the id, a tab,
then the translation. After `apply`, add any new files with `svn add`.

## Rules for translators

- Keep placeholders such as `[NAME]` or `[COUNT]` exactly, including everything inside the square brackets.
- `\n` is a line break: keep the same number of them.
- Answer `KEEP` for anything that must stay in English (formats, web addresses, product names). It is remembered in
  `keep/<language>.tsv` and not asked again unless the English changes.
- Buttons, tabs and menu entries are short: do not let them grow much beyond the English.
- Ban, Eject, Block and Mute are four different things.
- Money, land, permission, delete and maturity wording must be exact: never drop a warning, condition or number.
- Use the same words the viewer already uses in that language. Keep "S24 Engine" in English.

## Rules for anyone changing the tools or the code

- The viewer reads all of an element's text, including text that follows its child elements. Miss that and a pop-up
  message comes out blank.
- Never translate a `value=` that the code compares (the proxy settings broke this way).
- Entries marked `translate="false"` are left alone.
- A translated file is ignored completely if its first element's name differs from the English one.
- In code, never compare translated words with English, and keep what is stored separate from what is shown.
- Cut text only between characters, never inside one. Chinese and Japanese have no spaces: wrap with `kvui::wrapUtf8`.
- A word with two meanings needs a context: `kvtr("Title", "member title")`.

## Other files

- `l10n_fill.py` - the shared reading and writing of the layout files; `menus <language>` copies the menu words onto
  the icon menu
- `limits.tsv` - room available for particular drawn words
- `baseline.tsv` - the English as it was at the last finished pass
- `keep/` - what each language leaves in English

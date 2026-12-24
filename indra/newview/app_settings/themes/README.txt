S24 theme files
===============

Each .xml file here is one built-in theme. Your own themes live in the "themes" folder of your user settings
(user_settings/themes). Import and export in the theme engine read and write this same format.

A theme is an LLSD XML map:

  name      string   shown in the theme list; also gives the file name when imported
  version   integer  1
  light     boolean  true for dark text on a pale ground
  roles     map      tone name -> [r,g,b,a]
                     Text, TextDim, TextMute, Good, Warn, Bad, Ink, Overlay
  colours   map      colors.xml name -> [r,g,b,a], or the string "-> OtherName" to follow another name
                     (written -&gt; inside XML). Only names you want to change need to be listed.
  settings  map      appearance setting -> value. Only appearance settings are read; anything else is ignored.

Values are red, green, blue, alpha from 0.0 to 1.0.

Applying a theme replaces the whole look: a tone, colour or appearance setting you leave out goes back to its
default.

KVThemePreset picks the accent, second accent and ground colours:
  0 = the skin's own, 1-6 = built-in presets, 7 = use KVThemeAccent, KVThemeSecond and KVThemeGround.
For your own colours use 7.

Readability limits (relative luminance, 0 is black and 1 is white). A colour outside them is adjusted on screen:
  dark theme    ground no higher than 0.045    accents at least 0.18
  light theme   ground at least 0.62           accents no higher than 0.22

Editing by hand: the files are XML. Keep every <key> followed by its value, and do not put two hyphens in a row
inside a comment. A file that cannot be read, or has no name or version 1, is left out of the list.
The largest file accepted is 512 KB.

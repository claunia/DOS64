# HELP's topics

Each `.txt` file here is one topic of HELP (D193). `tools/help/mkhelp.py` checks them and makes `\DOS64\HELP.HLP`
from them when DOS64 is built. The build fails when a program, driver or data file staged in `\DOS64`, COMMAND.COM,
the VDM, an internal command or a CONFIG.SYS directive has no topic: a program added to DOS64 needs its topic here,
in the same commit.

## Rules

- Plain ASCII, no tabs, every line at most 79 characters as shown.
- The file is named after the topic's first name, with `.txt`; `?` is written `QUESTION.txt`.
- A line that starts with a dot is a directive; a line of text that starts with a dot is written with two.

## Directives

| Directive          | Meaning
|--------------------|--------
| `.topic NAME ...`  | The first line: the names HELP finds the topic by, upper case (`.topic CD CHDIR`).
| `.title Text`      | The second line: the title shown at the top.
| `.usage NAME`      | In an internal command's topic: COMMAND.COM's `/?` text for NAME, from `apps/command/usage.c`.
| `.page Name`       | Starts another page: `Notes`, `Examples`, `CONFIG.SYS`. The text before is the main page.
| `.list KIND`       | In CONTENTS: links to every topic of a kind: `commands`, `programs`, `drivers`, `directives`.
| `.extend NAME`     | First line of a file, NAME.config.txt, adding its pages to topic NAME (a CONFIG.SYS page).

`<NAME>` is a link to topic NAME, and the build checks that it exists; a literal `<` is written `<<`. `INDEX`, every
topic by name, is made by the build.

## What a topic says

The main page tells what the command does and gives its syntax and switches; Notes how it behaves on DOS64, its exit
codes and a `Related:` line of links; Examples a few command lines, each indented two blanks and explained. The text
describes what DOS64's code does, in DOS64's own words: never copied, translated or paraphrased from MS-DOS's, PC-DOS's,
DR-DOS's or 4DOS's help.
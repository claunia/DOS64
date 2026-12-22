# RBASIC's language reference

The `.txt` files here are the one source of RBASIC's help on the language and of the reference half of its manual
(D333). `tools/rbasic/mkrbhelp.py` reads them and writes:

- `RBASIC.HLP`, the help file RBASIC loads from beside `RBASIC.EXE` (`help/help.h` reads it), when DOS64 is built;
- `docs/rbasic/reference.adoc` and `docs/rbasic/reference/keywords.adoc`, the manual's Language Reference chapter, an
  entry for each keyword topic, and the appendices made of pages (`.appendix`), which are kept in the source tree:
  run `python3 -I tools/rbasic/mkrbhelp.py --adoc docs/rbasic` after changing a topic. The unit tests fail
  when they are not what the topics make;
- for the unit tests, each example as a program with the keys it is typed and the screen it must show
  (`tests/unit/rbasic/ref_examples.cpp` runs them all in RBASIC's interpreter).

Every word is our own, written from what RBASIC does and what QBasic 1.1 was seen to do: QBasic's help (QBASIC.HLP)
is never copied, translated or paraphrased. Its organisation (a contents, an index, one topic a keyword with its
syntax, links between ◄ and ►) is what we follow.

## Rules

- Plain ASCII, no tabs, every line at most 120 characters. Text that the help shows as it is (syntax, programs,
  output, literal lines) fits in 76 columns.
- A line that starts with a dot is a directive. A topic runs from its `.topic` to the next.
- The build fails when a word of `front/keywords.h` is no topic's name, when a link names no topic, when an error
  number is not one of `common/errors.h`'s, or when an example does not show what its `.output` says.

## A topic

```
.topic PRINT, LPRINT, ?
.title PRINT, LPRINT Statements
.kind statement
.group Screen output
.summary
PRINT writes numbers and text on the screen ...
.syntax
PRINT [expressionlist] [{; | ,}]
.args
expressionlist :: Numbers and strings to write, separated by `;` or `,` ...
.description
Paragraphs ...
.returns
What a function gives back.
.errors
6 A number is too large for ...
.example
PRINT "Hello"
.output
Hello
.see WRITE, LOCATE, PRINT USING
```

- `.topic A, B, ...`: The names the topic is found by: with F1 on the word, and in links. The first is its id.
- `.title Text`: What the help window's title and the manual's entry show.
- `.kind K`: `statement`, `function`, `operator`, `metacommand`, `keyword` (a word of other statements) or `page`
  (anything else).
- `.group Name`: Where Keywords by Programming Task lists it; may be given twice. Pages have none.
- `.summary`: One short paragraph: what it is for. The index's and the manual's first words.
- `.syntax`: Lines shown as they are: brackets for what may be left out, `{a \| b}` for a choice, `...` for more.
- `.args`: `name :: text`, one an argument; lines indented by two continue it.
- `.description`: What it does, in detail (text, see below).
- `.returns`: A function's result (text).
- `.errors`: `number text`, the errors it raises and when; lines indented by two continue it. The message comes from
  `common/errors.c`.
- `.example`: A whole program that runs in RBASIC. It may come more than once.
- `.input`: The lines typed while the example before runs, each ended by Enter.
- `.output`: What its screen shows at the end, blanks at the ends of lines left out. No `.output`: it only has to run
  without an error (a graphics or a sound example).
- `.pending N why`: After an example that RBASIC cannot run yet: the error number it stops with now, and why. The test
  then expects that error, and fails once the example runs, so that the line is taken away.
- `.see A, B`: Links to the topics near it.
- `.text`: A page's text (text, see below).
- `.manual A`: Where RBASIC's manual tells what a page tells: the anchor of its chapter (`language`, `messages`,
  `differences`), which the manual's links to the page go to; `none` for a page of the help alone, whose links the
  manual shows as plain words. The keyword topics are the manual's Language Reference chapter.
- `.order N`: Where a page goes among the others (smaller first).
- `.appendix FILE`: The page is also an appendix of the manual, written whole into `docs/rbasic/FILE.adoc` with the
  anchor `.manual` gives, its headings the appendix's sections: the error messages and the differences from QBasic
  1.1 are one text in the help and the manual, as the keywords are.

## Text

Text is paragraphs separated by blank lines, wrapped by the help to its window and by the manual to its page:

- `- item` starts an item of a list; lines indented by two continue it.
- Lines indented by two or more (not continuing an item) are shown as they are, as a block.
- `.heading Words` is a heading.
- `.table` starts a table, `.end` ends it: one row a line, cells separated by ` | `, the first row the head.
- `.errorlist` makes the table of error numbers and messages: the lines that follow, up to `.end`, are `number text`,
  one for each error of `common/errors.c`, and the build fails when one is missing.
- `.terms` starts a list of terms, `.end` ends it: `term :: text`, one a term; lines indented by two continue it. The
  help shows each term with its text beside or under it, the manual as a list of terms.
- `.ascii` makes the table of the 256 characters.

Within text, `` `code` `` is a name or a piece of a program, `{NAME}` is a link to the topic NAME, shown as NAME, and
`{words|NAME}` a link to NAME shown as words. A brace or a backtick that is meant is doubled: `{{`, ``` `` ```.
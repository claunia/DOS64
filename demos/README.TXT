DEMOS: DOS programs that come with DOS64

DOS64 runs 16-bit and 32-bit DOS programs in its virtual DOS machine, the
VDM. Type a program's name at the prompt, as on any DOS, and it runs, full
screen when it uses graphics. These show what it can do. Go to a program's
directory first, as in CD \DEMOS\DOOM, and start it from there.

TC        Turbo C 2.01, Borland's C compiler, from 1989.
          TC starts the integrated environment: F9 builds the program in the
          editor, Ctrl+F9 runs it, Alt+F5 shows its output and Alt+X quits.
          TCC is the command line compiler, which runs TLINK from the PATH:
              PATH %PATH%;C:\DEMOS\TC
              TCC HELLO.C
          README and HELPME!.DOC are Borland's notes on this version.

WOLF3D    Wolfenstein 3D, the first episode, id Software's shareware release
          published by Apogee, from 1992.
          Arrows move, Ctrl shoots, Space opens doors and F10 quits.
          VENDOR.DOC is its license.

DOOM      DOOM, the shareware episode, id Software's game of 1993, version
          1.9 of 1995. DOOM starts it; SETUP chooses its sound cards and
          controls first. Arrows move, Ctrl fires, Space opens doors and Esc
          shows the menu. DOOM -TIMEDEMO DEMO3 plays the third demo as fast
          as it can and shows the frames it drew as GAMETICS and REALTICS:
          the frame rate is GAMETICS / REALTICS * 35. README.TXT tells more,
          ORDER.FRM is its order form.

QUAKE     Quake, the shareware episode, id Software's game of 1996, version
          1.06, a 32-bit program. QUAKE starts it; Esc shows the menu.
          QUAKE +TIMEDEMO DEMO1 plays the first demo as fast as it can and
          shows its frames per second. SLICNSE.TXT is its license, README.TXT
          and TECHINFO.TXT tell more.
          CWSDPMI.EXE, the DPMI host Quake brings, is Charles W. Sandmann's;
          its source is available at http://sandmann.dotster.com/cwsdpmi/.

The benchmarks time the computer they run on, here DOS64's VDM:

SPEEDSYS  SYSTEM SPEED TEST 4.78, Vladimir Afanasiev's system information
          and benchmark program, from 2003. SPEEDSYS starts it. SPEEDSYS.TXT
          is its documentation and license.

3DBENCH   Superscape 3D Benchmark VGA 1.0c, Dimension International's, from
          1992. 3DBENCH flies through a 3D world and shows the frames per
          second it drew, then flies on until Esc quits. 3DBENCH.DOC is its
          documentation and license.

LANDMARK  Landmark System Speed Test 6.00, Landmark Research International's,
          from 1993. SPEED600 rates the processor, the coprocessor and the
          video in MHz of an IBM AT; Esc quits. SPEED600.DOC is its
          documentation.

All are copyrighted by their owners and come with DOS64, free of charge.
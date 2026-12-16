# LABEL

DOS64's LABEL is written from scratch, not ported from FreeDOS LABEL, which works through DOS's extended FCB calls for
the volume label entry; DOS64 sets labels through its own call, which also handles exFAT (roadmap, FreeDOS-based
programs, step 4). Its prompts and messages follow MS-DOS's LABEL.
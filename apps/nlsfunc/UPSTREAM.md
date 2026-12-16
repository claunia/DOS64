# NLSFUNC

DOS64's NLSFUNC is written from scratch. FreeDOS's NLSFUNC 0.4a (Eduardo Casino-Almao, GPL-2.0) is a resident 16-bit
NASM program answering INT 2Fh AH=14h; in DOS64 the kernel holds the country data and reads COUNTRY.SYS itself
(decision D048), so NLSFUNC only tells the kernel that the code page and the country may change, and which country
file to read. It takes MS-DOS's syntax, `NLSFUNC [[drive:][path]filename]`.
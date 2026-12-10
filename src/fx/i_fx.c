//-----------------------------------------------------------------------------
//
// CasioDoom - CASIO fx-9860GIII (and compatible SH4 models) system layer,
// built on the gint kernel.
//
// The interesting part is I_MapWad(): the calculator only has about
// 100 KB of RAM for an add-in, far too little to load a level. DOOM.CWD
// is therefore never loaded. Its sectors are located in the flash chip,
// which is visible in the address space, and the game reads all level
// and graphics data straight from there.
//
// Copyright (C) 2026 aurasscz. Written with Claude Code (Anthropic).
// Licensed under the GNU GPL, version 2 or later; see README.md.
//
//-----------------------------------------------------------------------------

#include <gint/gint.h>
#include <gint/exc.h>
#include <gint/display.h>
#include <gint/keyboard.h>
#include <gint/timer.h>
#include <gint/bfile.h>
#include <gint/kmalloc.h>
#include <gint/hardware.h>
#include <gint/clock.h>
#include <gint/mpu/cpg.h>
#include <gint/mpu/power.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../doomdef.h"
#include "../doomstat.h"
#include "../d_main.h"
#include "../i_system.h"
#include "../i_video.h"
#include "../z_zone.h"
#include "../m_argv.h"

// gint and DOOM both use KEY_ names.  doomdef.h #defines some of the
// ones that gint's <gint/keycodes.h> declares as enum constants, and the
// macros would win: "case KEY_F1:" would then test DOOM's code 0xbb, not
// gint's 0x91, and F1-F6 would do nothing.  Let gint's names through:
#undef KEY_F1
#undef KEY_F2
#undef KEY_F3
#undef KEY_F4
#undef KEY_F5
#undef KEY_F6
#undef KEY_EQUALS
#undef KEY_MINUS
// ...and these are DOOM's codes under names that cannot clash.
enum
{
    DK_RIGHT = 0xae, DK_LEFT = 0xac, DK_UP = 0xad, DK_DOWN = 0xaf,
    DK_ESCAPE = 27, DK_ENTER = 13, DK_TAB = 9,
    DK_F2 = 0x80+0x3c, DK_F3 = 0x80+0x3d, DK_F11 = 0x80+0x57,
    DK_BACKSPACE = 127, DK_PAUSE = 0xff,
    DK_FIRE = 0x80+0x1d, DK_STRAFE = 0x80+0x38, DK_RUN = 0x80+0x36
};

#define WADNAME		"DOOM.CWD"
#define SECTOR		512
#define READCHUNK	4096
// Pieces of DOOM.CWD when there is no PRAM0 for the list.  With PRAM0
// the file may be scattered sector by sector.
#define HEAPFRAGS	512

// How much of the system heap is left to the OS (BFile needs some).
#define OSHEAP_RESERVE	(12*1024)
// ...and of gint's own arena.
#define URAM_RESERVE	1024
// The system heap can be split into several free blocks.
#define MAXOSBLOCKS	6

// PRAM0, the program memory of the SH7305's sound processor (SPU), which
// these calculators do not use: 160 KB at a fixed address, but it only
// works with 32 bit reads and writes.  gint's SPU driver, which calling
// spu_zero() links in, powers the SPU up and maps all of PRAM0 here.
// The things of a level (mobj_t, see p_mobj.h) are kept in it.
#define PRAM0		((volatile uint32_t *)0xfe200000)
#define PRAM0_SIZE	(160*1024)
#define PRAM0_CANARY	0xd00dfeedu
extern int spu_zero (void);


//
// TIME
//
static volatile int	tics;
static int		tictimer = -1;

static int I_TimerCallback (void)
{
    tics++;
    return TIMER_CONTINUE;
}

int I_GetTime (void)
{
    return tics;
}

void I_Init (void)
{
    tictimer = timer_configure (TIMER_ANY, 1000000/TICRATE,
				GINT_CALL (I_TimerCallback));
    if (tictimer >= 0)
	timer_start (tictimer);
}


//
// MEMORY
//
// Size of the largest block the system heap can give right now.
static int I_LargestOSBlock (void)
{
    int		lo = 0;			// known to work
    int		hi = 512*1024;		// assumed not to work
    void*	p;

    while (hi - lo > 64)
    {
	int mid = ((lo + hi) / 2) & ~63;
	p = kmalloc (mid, "_os");
	if (p)
	{
	    kfree (p);
	    lo = mid;
	}
	else
	    hi = mid;
    }
    return lo;
}

// The blocks of the system heap DOOM took.  They have to be given back
// before DOOM ends: when the add-in is started again from the main menu
// the OS heap is still the same, and without them DOOM would not start.
static void*		osblock[MAXOSBLOCKS];

static void I_FreeOSHeap (void)
{
    int		i;

    for (i=0 ; i<MAXOSBLOCKS ; i++)
	if (osblock[i])
	{
	    kfree (osblock[i]);
	    osblock[i] = NULL;
	}
}

//
// PRAM0
//
static int		pramsize;	// bytes handed to the zone, 0 = none
static int		heapsize;	// ordinary heap, for the start screen

// gint does not restore the SPU clocks when it comes back from the OS:
// make sure they still run (it is what gint's SPU driver does at start).
static void I_PramWake (void)
{
    if (!pramsize)
	return;
    SH7305_CPG.FSICLKCR.CLKSTP = 0;
    SH7305_CPG.SPUCLKCR.CLKSTP = 0;
    SH7305_POWER.MSTPCR2.FSI_SPU = 0;
}

// Returns how many bytes from the start of PRAM0 hold what is written.
static int I_PramTest (void)
{
    volatile uint32_t*	p = PRAM0;
    int			n = PRAM0_SIZE / 4;
    int			i;
    int			pass;
    uint32_t		v;

    for (pass = 0 ; pass < 2 ; pass++)
    {
	for (i = 0 ; i < n ; i++)
	{
	    v = (uint32_t)i * 0x9e3779b9u ^ (pass ? 0xa5c3f00fu : 0x5a3c0ff0u);
	    p[i] = v;
	}
	for (i = 0 ; i < n ; i++)
	{
	    v = (uint32_t)i * 0x9e3779b9u ^ (pass ? 0xa5c3f00fu : 0x5a3c0ff0u);
	    if (p[i] != v)
		break;
	}
	n = i;
    }
    for (i = 0 ; i < n ; i++)
	p[i] = 0;
    return n * 4;
}

static void I_PramInit (void)
{
    int		size;

    // Hold [F1] while DOOM starts to leave PRAM0 alone.
    sleep_ms (30);
    clearevents ();
    if (keydown (KEY_F1))
	return;

    spu_zero ();
    size = I_PramTest () & ~4095;
    if (size < 16*1024)
	return;

    // the last word tells whether the memory survived a trip to the OS
    size -= 4;
    PRAM0[size/4] = PRAM0_CANARY;
    pramsize = size;
    Z_AddWordArea ((void *)PRAM0, size);
}

static void I_RelocateWad (void);

// After the OS ran (main menu): if the calculator was switched off
// meanwhile, PRAM0 may have lost what it held.
static void I_PramCheck (void)
{
    if (!pramsize)
	return;
    I_PramWake ();
    if (PRAM0[pramsize/4] == PRAM0_CANARY)
	return;

    PRAM0[pramsize/4] = PRAM0_CANARY;
    Z_ResetWordAreas ();
    if (gamestate == GS_LEVEL)
	I_Error ("The calculator was\nswitched off while\nDOOM was in the\n"
		 "background: the level\nis lost. Start DOOM\nagain.");
    // the list of the pieces of DOOM.CWD was there too
    I_RelocateWad ();
}

void I_ZoneAreas (void)
{
    size_t	size;
    void*	p;
    void*	block[MAXOSBLOCKS];
    int		len[MAXOSBLOCKS];
    int		n;
    int		i;

    // What is left of the add-in's own RAM area.
    size = 0;
    p = kmalloc_max (&size, "_uram");
    if (p && size > URAM_RESERVE + 2048)
    {
	size -= URAM_RESERVE;
	p = krealloc (p, size);
	if (p)
	    Z_AddArea (p, size);
    }
    else if (p)
	kfree (p);

    // The system heap: take every free block of a useful size, the
    // largest first (it can be fragmented; one block is not all of it).
    for (n = 0 ; n < MAXOSBLOCKS ; n++)
    {
	len[n] = I_LargestOSBlock ();
	if (len[n] < 2048)
	    break;
	block[n] = kmalloc (len[n], "_os");
	if (!block[n])
	    break;
	osblock[n] = block[n];
    }

    // Give the OS back a contiguous piece for the file system, from the
    // end of the largest block.
    if (n > 0)
    {
	kfree (block[0]);
	block[0] = osblock[0] = NULL;
	if (len[0] > OSHEAP_RESERVE + 4096)
	{
	    len[0] -= OSHEAP_RESERVE;
	    block[0] = osblock[0] = kmalloc (len[0], "_os");
	}
    }

    for (i = 0 ; i < n ; i++)
	if (block[i])
	    Z_AddArea (block[i], len[i]);
    heapsize = Z_TotalMemory ();

    I_PramInit ();
}


//
// ERRORS / EXIT
//
// When main() ends (DOOM quits, or exit() after an error), gint goes to
// the main menu instead of returning to the OS (gint_setrestart, see
// main): an add-in that returned cannot be started again until another
// application has run.  Selecting DOOM then starts it from scratch.
//
static void I_FileCloseNow (void);

static void I_Shutdown (void)
{
    if (tictimer >= 0)
	timer_stop (tictimer);
    tictimer = -1;
}

// atexit: after I_Quit, I_Error and a return from main
static void I_AtExit (void)
{
    I_FileCloseNow ();
    I_Shutdown ();
    I_FreeOSHeap ();
}

// After a crash, gint shows what happened and leaves through abort(),
// which skips atexit: give the system heap back first.  (No file is
// closed here: that would need the OS, and things are broken already.)
extern void (*gint_exc_panic)(uint32_t code);
static void (*gintpanic)(uint32_t code);

static void __attribute__((noreturn)) I_Panic (uint32_t code)
{
    I_FreeOSHeap ();
    gintpanic (code);
    for (;;)
	;
}

void I_Quit (void)
{
    I_Shutdown ();
    exit (0);
}

void I_Error (const char *error, ...)
{
    static char		msg[160];
    static boolean	inerror;
    va_list		argptr;
    char*		s;
    char*		e;
    int			y = 9;
    int			n;

    // an error while handling one (when closing the file, say)
    if (inerror)
	exit (1);
    inerror = true;

    va_start (argptr,error);
    vsnprintf (msg, sizeof(msg), error, argptr);
    va_end (argptr);

    dclear (C_WHITE);
    dtext (1, 0, C_BLACK, "DOOM error:");
    // 21 characters of the 5x7 system font fit on a line
    for (s = msg ; *s && y < 56 ; y += 8)
    {
	for (n = 0, e = s ; *e && *e != '\n' && n < 21 ; e++, n++)
	    ;
	dtext_opt (1, y, C_BLACK, C_NONE, DTEXT_LEFT, DTEXT_TOP, s, n);
	s = (*e == '\n') ? e+1 : e;
    }
    dtext (1, 57, C_BLACK, "[EXIT]: main menu");
    dupdate ();

    clearevents ();
    while (getkey ().key != KEY_EXIT)
	;
    exit (1);
}


//
// FILES (through the OS: every call needs a "world switch")
//
static void I_CheckWad (void);

static uint16_t		fpath[32];
static int		ffd = -1;
static boolean		fwriting;
static void*		fbuf;
static int		flen;
static int		fwhence;

static void I_MakePath (const char* name)
{
    static const char	prefix[] = "\\\\fls0\\";
    int			i = 0;
    const char*		p;

    for (p = prefix ; *p ; p++)
	fpath[i++] = *p;
    for (p = name ; *p && i < 31 ; p++)
	fpath[i++] = *p;
    fpath[i] = 0;
}

// Runs a function in the OS world (BFile).
static int I_OS (gint_call_t call)
{
    int		rc = gint_world_switch (call);

    I_PramWake ();
    return rc;
}

static int os_open (void)
{
    // (static, like gint's own Fugue code: the OS gets its address)
    static int	size;

    size = 0;
    if (fwriting)
    {
	BFile_Remove (fpath);
	if (BFile_Create (fpath, BFile_File, &size) < 0)
	    return -1;
	return BFile_Open (fpath, BFile_WriteOnly);
    }
    return BFile_Open (fpath, BFile_ReadOnly);
}

static int os_read (void)
{
    return BFile_Read (ffd, fbuf, flen, fwhence);
}

static int os_write (void)
{
    return BFile_Write (ffd, fbuf, flen);
}

static int os_close (void)
{
    return BFile_Close (ffd);
}

static int os_size (void)
{
    return BFile_Size (ffd);
}

boolean I_FileOpen (const char* name, boolean write)
{
    I_MakePath (name);
    fwriting = write;
    ffd = I_OS (GINT_CALL (os_open));
    // (a failed open for writing may have removed the old file)
    if (ffd < 0 && write)
	I_CheckWad ();
    return ffd >= 0;
}

int I_FileRead (void* buf, int len)
{
    int		n;

    if (ffd < 0)
	return 0;
    fbuf = buf;
    flen = len;
    fwhence = -1;
    n = I_OS (GINT_CALL (os_read));
    return n < 0 ? 0 : n;
}

int I_FileWrite (const void* buf, int len)
{
    static byte	even[2];
    int		rc;

    if (ffd < 0 || len <= 0)
	return 0;
    // BFile only writes an even number of bytes at a time
    fbuf = (void *)buf;
    flen = len & ~1;
    rc = 0;
    if (flen)
	rc = I_OS (GINT_CALL (os_write));
    if (rc >= 0 && (len & 1))
    {
	even[0] = ((const byte *)buf)[len-1];
	even[1] = 0;
	fbuf = even;
	flen = 2;
	rc = I_OS (GINT_CALL (os_write));
    }
    return rc < 0 ? 0 : len;
}

static void I_FileCloseNow (void)
{
    if (ffd >= 0)
	I_OS (GINT_CALL (os_close));
    ffd = -1;
}

void I_FileClose (void)
{
    boolean	wrote = ffd >= 0 && fwriting;

    I_FileCloseNow ();
    if (wrote)
	I_CheckWad ();
}


//
// THE WAD IN FLASH
//
// The storage memory keeps a file in 512-byte sectors, which need not lie
// one after another: every sector of DOOM.CWD is looked for in the flash
// chip by its contents.  Any number of pieces is fine.
//
// The file system may later move the file (when DOOM writes a save or
// DOOM.CFG and the storage memory reorganises itself), and a sector
// found may also be an old copy of the file that is erased later.
// Reading on from there would crash, so the places found are checked
// after every write (I_CheckWad).
//
static const byte*	flashstart;
static const byte*	flashend;

// The pieces of DOOM.CWD, in PRAM0 if there is one.
static wadfrag_t*	wadfrags;
static int		numwadfrags;
// A sample of what they held when they were found.
static unsigned int	wadsample;

// Looks for a sector with the given contents, nearest to the hint first.
static const byte* I_FindSector (const byte* data, int len, const byte* hint)
{
    const byte*		p;
    unsigned int	key;
    int			d;
    boolean		ahead;
    boolean		behind;

    memcpy (&key, data, 4);

    for (d = 0, ahead = behind = true ; ahead || behind ; d += SECTOR)
    {
	p = hint + d;
	if (ahead && (ahead = p + len <= flashend))
	    if (*(const unsigned int *)p == key && !memcmp (p, data, len))
		return p;
	p = hint - d - SECTOR;
	if (behind && (behind = p >= flashstart))
	    if (*(const unsigned int *)p == key && !memcmp (p, data, len))
		return p;
    }
    return NULL;
}

static void I_Progress (const char* text, int done, int total)
{
    dclear (C_WHITE);
    dtext (1, 10, C_BLACK, "DOOM");
    dtext (1, 24, C_BLACK, text);
    drect_border (10, 40, 117, 48, C_WHITE, 1, C_BLACK);
    if (total > 0)
	drect (12, 42, 12 + (int)((long long)done * 103 / total), 46, C_BLACK);
    // how much memory DOOM got: heap + PRAM0, in KB
    dprint (1, 56, C_BLACK, "RAM %dK  PRAM0 %dK",
	    heapsize >> 10, pramsize >> 10);
    dupdate ();
}

// Finds where every sector of DOOM.CWD is (a few seconds).
static wadfrag_t* I_LocateWad (int* count)
{
    wadfrag_t*		tmp;
    wadfrag_t*		frags;
    byte*		buf;
    int			nfrags = 0;
    int			maxfrags;
    int			size;
    int			ofs;
    int			n;
    int			pos;
    int			len;
    const byte*		addr;
    const byte*		expect = NULL;

    if (!I_FileOpen (WADNAME, false))
	I_Error (WADNAME " not found.\nCopy it to the\nstorage memory.");
    size = I_OS (GINT_CALL (os_size));
    if (size < 64)
	I_Error (WADNAME " is empty.");

    // At worst every sector is a piece of its own.  The list is built in
    // a block that can hold that many and then copied to one that fits.
    maxfrags = (size + SECTOR - 1) / SECTOR;
    n = (pramsize ? Z_FreeWordMemory () / 2 : HEAPFRAGS*(int)sizeof(*tmp))
	/ (int)sizeof(*tmp);
    if (maxfrags > n)
	maxfrags = n;
    tmp = Z_MallocWords (maxfrags * sizeof(*tmp), PU_STATIC, 0);
    buf = Z_Malloc (READCHUNK, PU_STATIC, 0);

    for (ofs = 0 ; ofs < size ; ofs += n)
    {
	if (!(ofs & 0xffff))
	    I_Progress ("Locating " WADNAME "...", ofs, size);

	fbuf = buf;
	flen = size - ofs < READCHUNK ? size - ofs : READCHUNK;
	fwhence = ofs;
	n = I_OS (GINT_CALL (os_read));
	if (n <= 0)
	    I_Error ("Cannot read " WADNAME);

	for (pos = 0 ; pos < n ; pos += SECTOR)
	{
	    len = n - pos < SECTOR ? n - pos : SECTOR;

	    // usually the file just continues
	    if (expect && expect + len <= flashend
		&& !memcmp (expect, buf + pos, len))
		addr = expect;
	    else
		addr = I_FindSector (buf + pos, len,
				     expect ? expect : flashstart);
	    if (!addr)
		I_Error ("Cannot find " WADNAME "\nin flash memory\n(offset %d).",
			 ofs + pos);

	    if (nfrags && addr == expect)
		tmp[nfrags-1].len += len;
	    else
	    {
		if (nfrags == maxfrags)
		    I_Error (WADNAME " is in more\nthan %d pieces. Run\n"
			     "Optimization in\nMEMORY, then copy\n"
			     WADNAME " again.", maxfrags);
		tmp[nfrags].base = addr;
		tmp[nfrags].ofs = ofs + pos;
		tmp[nfrags].len = len;
		nfrags++;
	    }
	    expect = addr + len;
	}
    }
    I_FileClose ();
    Z_Free (buf);

    frags = Z_MallocWords (nfrags * sizeof(*frags), PU_STATIC, 0);
    Z_CopyWords (frags, tmp, nfrags * sizeof(*frags));
    Z_Free (tmp);
    *count = nfrags;
    return frags;
}

// A few words of every sector, read through the uncached (P2) view of
// the flash chip: what is there now, not what the cache remembers.
static unsigned int I_WadSample (void)
{
    const volatile unsigned int*	p;
    unsigned int			h = 2166136261u;
    unsigned int			sec;
    unsigned int			len;
    unsigned int			i;
    int					f;

    for (f = 0 ; f < numwadfrags ; f++)
    {
	p = (const volatile unsigned int *)
	    ((uintptr_t)wadfrags[f].base | 0x20000000);
	len = wadfrags[f].len;
	for (sec = 0 ; sec < len ; sec += SECTOR, p += SECTOR/4)
	    for (i = 0 ; i < SECTOR/4 && sec + i*4 + 4 <= len ; i += 32)
		h = (h ^ p[i]) * 16777619u;
    }
    return h;
}

// After a write: is DOOM.CWD still where it was?
static void I_CheckWad (void)
{
    if (!wadfrags || I_WadSample () == wadsample)
	return;
    I_Error (WADNAME " moved in\nflash memory. Start\nDOOM again. (Running\n"
	     "Optimization in\nMEMORY helps.)");
}

// PRAM0 was lost, with the list of pieces: find them again.  The file
// did not move, so the list comes out the same.
static void I_RelocateWad (void)
{
    if (!wadfrags || !Z_InWordArea (wadfrags))
	return;
    wadfrags = I_LocateWad (&numwadfrags);
    W_SetFrags (wadfrags, numwadfrags);
    I_CheckWad ();
}

const wadfrag_t* I_MapWad (int* count)
{
    // P1 (cached) view of the flash chip
    flashstart = (const byte *)0x80000000;
    flashend = flashstart + gint[HWROM];
    if (gint[HWROM] < (1 << 20) || gint[HWROM] > (64 << 20))
	flashend = flashstart + (8 << 20);

    wadfrags = I_LocateWad (&numwadfrags);
    wadsample = I_WadSample ();

    I_Progress ("Starting...", 1, 1);
    *count = numwadfrags;
    return wadfrags;
}


//
// VIDEO
//
void I_InitGraphics (void)
{
}

void I_ShutdownGraphics (void)
{
}

void I_ShowMono (const byte* bits)
{
    // gint's video RAM has the very same layout: 128x64, 1 bit per
    // pixel, most significant bit first, 1 = dark.
    memcpy (gint_vram, bits, SCREENWIDTH*SCREENHEIGHT/8);
    dupdate ();
}


//
// INPUT
//
static int I_TranslateKey (int key)
{
    switch (key)
    {
      case KEY_UP:	return DK_UP;
      case KEY_DOWN:	return DK_DOWN;
      case KEY_LEFT:	return DK_LEFT;
      case KEY_RIGHT:	return DK_RIGHT;
      case KEY_SHIFT:	return DK_FIRE;
      case KEY_ALPHA:	return ' ';		// use / open
      case KEY_OPTN:	return DK_STRAFE;
      case KEY_VARS:	return DK_RUN;
      case KEY_F1:	return DK_TAB;		// automap
      case KEY_F2:	return DK_F2;		// save
      case KEY_F3:	return DK_F3;		// load
      case KEY_F4:	return DK_F11;		// brightness
      case KEY_F5:	return ',';		// step left
      case KEY_F6:	return '.';		// step right
      case KEY_EXE:	return DK_ENTER;
      case KEY_EXIT:	return DK_ESCAPE;
      case KEY_DEL:	return DK_BACKSPACE;
      case KEY_ACON:	return DK_PAUSE;
      case KEY_0:	return '0';
      case KEY_1:	return '1';
      case KEY_2:	return '2';
      case KEY_3:	return '3';
      case KEY_4:	return '4';
      case KEY_5:	return '5';
      case KEY_6:	return '6';
      case KEY_7:	return '7';
      case KEY_8:	return '8';
      case KEY_9:	return '9';
      case KEY_ADD:	return '=';		// zoom in / screen size
      case KEY_SUB:	return '-';		// zoom out / screen size
      case KEY_XOT:	return 'f';		// automap: follow mode
      case KEY_LOG:	return 'g';		// automap: grid
      case KEY_LN:	return 'm';		// automap: mark
      case KEY_SIN:	return 'c';		// automap: clear marks
    }
    return 0;
}

void I_StartFrame (void)
{
}

void I_StartTic (void)
{
    key_event_t	kev;
    event_t	ev;

    while ((kev = pollevent ()).type != KEYEV_NONE)
    {
	if (kev.type != KEYEV_DOWN && kev.type != KEYEV_UP)
	    continue;

	// [MENU] goes to the calculator's main menu, as usual
	if (kev.key == KEY_MENU)
	{
	    if (kev.type == KEYEV_DOWN)
	    {
		gint_osmenu ();
		I_PramCheck ();
		I_CheckWad ();
		clearevents ();
	    }
	    continue;
	}

	ev.data1 = I_TranslateKey (kev.key);
	if (!ev.data1)
	    continue;
	ev.type = kev.type == KEYEV_DOWN ? ev_keydown : ev_keyup;
	ev.data2 = ev.data3 = 0;
	D_PostEvent (&ev);
    }
}


//
// MAIN
//
int main (void)
{
    // Leave to the main menu, not to the OS, when DOOM ends, so that it
    // can be started again (see "ERRORS / EXIT").  gint resets every
    // variable before it runs main() again, so all of this is redone.
    gint_setrestart (1);
    atexit (I_AtExit);
    gintpanic = gint_exc_panic;
    gint_panic_set (I_Panic);

    myargc = 0;
    myargv = NULL;
    D_DoomMain ();
    return 0;
}

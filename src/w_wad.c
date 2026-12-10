//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
// CasioDoom changes: GPL, see LICENSE.
//
// DESCRIPTION:
//	Handles calculator WAD file directory and lump access.
//
//-----------------------------------------------------------------------------

#include <string.h>

#include "doomtype.h"
#include "i_system.h"
#include "z_zone.h"
#include "w_wad.h"

int			numlumps;
const cdinfo_t*		cdinfo;

static const wadfrag_t*	frags;
static int		numfrags;
static unsigned int	dirofs;

// Lumps that had to be copied because they cross a gap in the file.
// (Since CWAD version 4 only flats, 1 KB each, and lumps of older files.)
#ifndef MAXCOPIES
#define MAXCOPIES	24
#endif
static struct
{
    void*		ptr;
    short		lump;
    unsigned short	used;	// for dropping the oldest purgable one
} copies[MAXCOPIES];
static unsigned short	copyclock;

static const wadfrag_t*	lastfrag;

// The fragments sorted by their address, for W_Rebase.  The file system
// may scatter the file sector by sector, so there can be thousands.
static const wadfrag_t**	bybase;
static const byte*		lowbase;	// all of them lie in
static const byte*		highend;	// [lowbase, highend)
static const wadfrag_t*	rebasefrag;


// Finds the fragment holding a file offset.
static const wadfrag_t* W_Frag (unsigned int ofs)
{
    int		lo = 0;
    int		hi = numfrags - 1;
    int		mid;

    // most accesses are near the last one
    if (lastfrag && ofs - lastfrag->ofs < lastfrag->len)
	return lastfrag;
    while (lo < hi)
    {
	mid = (lo + hi + 1) >> 1;
	if (frags[mid].ofs <= ofs)
	    lo = mid;
	else
	    hi = mid - 1;
    }
    lastfrag = &frags[lo];
    return lastfrag;
}

// Pointer to [len] contiguous bytes at a file offset, or NULL.
static const byte* W_Ptr (unsigned int ofs, unsigned int len)
{
    const wadfrag_t*	f = W_Frag (ofs);

    if (ofs < f->ofs || ofs + len > f->ofs + f->len)
	return NULL;
    return f->base + (ofs - f->ofs);
}

static void W_Copy (unsigned int ofs, byte* dest, unsigned int len)
{
    const wadfrag_t*	f;
    unsigned int	n;

    while (len)
    {
	f = W_Frag (ofs);
	if (ofs < f->ofs || ofs >= f->ofs + f->len)
	    I_Error ("W_Copy: hole in WAD at %u", ofs);
	n = f->ofs + f->len - ofs;
	if (n > len)
	    n = len;
	memcpy (dest, f->base + (ofs - f->ofs), n);
	dest += n;
	ofs += n;
	len -= n;
    }
}

// Directory entries are 16 bytes at 16-aligned offsets, so they never
// straddle a fragment boundary.
static const lumpinfo_t* W_Info (int lump)
{
    const byte*	p = W_Ptr (dirofs + 16 * (unsigned)lump, 16);

    if (!p)
	I_Error ("W_Info: bad directory");
    return (const lumpinfo_t *)p;
}


void W_SetFrags (const wadfrag_t* f, int n)
{
    const wadfrag_t*	t;
    int			gap;
    int			i;
    int			j;

    frags = f;
    numfrags = n;
    lastfrag = NULL;
    rebasefrag = NULL;

    // Only 32-bit words, so the index can live in PRAM0 like the list.
    // (An index in a word area that was reset is gone already.)
    if (bybase && !Z_InWordArea (bybase))
	Z_Free (bybase);
    bybase = Z_MallocWords ((n ? n : 1) * sizeof(*bybase), PU_STATIC, 0);
    for (i=0 ; i<n ; i++)
	bybase[i] = &f[i];

    // Shell sort by address; the file system mostly keeps the pieces in
    // order, so this is quick.
    for (gap = n/2 ; gap > 0 ; gap = gap == 2 ? 1 : gap * 5 / 11)
	for (i=gap ; i<n ; i++)
	{
	    t = bybase[i];
	    for (j=i ; j>=gap && bybase[j-gap]->base > t->base ; j-=gap)
		bybase[j] = bybase[j-gap];
	    bybase[j] = t;
	}

    lowbase = highend = NULL;
    for (i=0 ; i<n ; i++)
    {
	if (!lowbase || f[i].base < lowbase)
	    lowbase = f[i].base;
	if (!highend || f[i].base + f[i].len > highend)
	    highend = f[i].base + f[i].len;
    }
}


void W_Init (const wadfrag_t* f, int n)
{
    const wadheader_t*	h;
    int			i;

    W_SetFrags (f, n);

    h = (const wadheader_t *)W_Ptr (0, sizeof(*h));
    if (!h || memcmp (h->magic, "CDWD", 4))
	I_Error ("DOOM.CWD is not a calculator WAD.\n"
		 "Convert it with wad2calc.py");
    if (h->endian != 0x01020304)
	I_Error ("DOOM.CWD has the wrong byte order.\n"
		 "Run wad2calc.py again.");
    numlumps = h->numlumps;
    dirofs = h->dirofs;

    for (i=0 ; i<MAXCOPIES ; i++)
	copies[i].ptr = NULL;

    cdinfo = W_CacheLumpName ("~CDINFO", PU_STATIC);
    if (cdinfo->version != CWAD_VERSION)
	I_Error ("DOOM.CWD: version %d, need %d.\n"
		 "Run wad2calc.py again.", cdinfo->version, CWAD_VERSION);
}


//
// W_CheckNumForName
// Returns -1 if name not found.  The directory is sorted: binary search.
//
int W_CheckNumForName (const char* name)
{
    char	key[8];
    int		i;
    int		lo, hi, mid, c;

    for (i=0 ; i<8 && name[i] ; i++)
    {
	key[i] = name[i];
	if (key[i] >= 'a' && key[i] <= 'z')
	    key[i] -= 32;
    }
    for ( ; i<8 ; i++)
	key[i] = 0;

    lo = 0;
    hi = numlumps - 1;
    while (lo <= hi)
    {
	mid = (lo + hi) >> 1;
	c = memcmp (key, W_Info(mid)->name, 8);
	if (!c)
	    return mid;
	if (c < 0)
	    hi = mid - 1;
	else
	    lo = mid + 1;
    }
    return -1;
}


//
// W_GetNumForName
// Calls W_CheckNumForName, but bombs out if not found.
//
int W_GetNumForName (const char* name)
{
    int	i;

    i = W_CheckNumForName (name);
    
    if (i == -1)
      I_Error ("W_GetNumForName: %s not found!", name);
      
    return i;
}


int W_LumpLength (int lump)
{
    if ((unsigned)lump >= (unsigned)numlumps)
	I_Error ("W_LumpLength: %i >= numlumps",lump);

    return W_Info(lump)->size;
}


void W_ReadLump (int lump, void* dest)
{
    const lumpinfo_t*	l;

    if ((unsigned)lump >= (unsigned)numlumps)
	I_Error ("W_ReadLump: %i >= numlumps",lump);
    l = W_Info (lump);
    W_Copy (l->filepos, dest, l->size);
}


//
// W_CacheLumpNum
// Returns a pointer straight into the WAD image whenever possible.
//
const void* W_CacheLumpNum (int lump, int tag)
{
    const lumpinfo_t*	l;
    const byte*		p;
    int			i;
    int			slot;

    if ((unsigned)lump >= (unsigned)numlumps)
	I_Error ("W_CacheLumpNum: %i >= numlumps",lump);

    l = W_Info (lump);
    p = W_Ptr (l->filepos, l->size);
    if (p)
	return p;

    // The lump is split between two places: keep a copy on the heap.
    copyclock++;
    slot = -1;
    for (i=0 ; i<MAXCOPIES ; i++)
    {
	if (copies[i].ptr && copies[i].lump == lump)
	{
	    Z_ChangeTag (copies[i].ptr, tag);
	    copies[i].used = copyclock;
	    return copies[i].ptr;
	}
	if (!copies[i].ptr)
	    slot = i;
    }
    if (slot < 0)
    {
	// All slots taken: drop the purgable copy used longest ago, as the
	// zone allocator could have done anyway.
	for (i=0 ; i<MAXCOPIES ; i++)
	    if (Z_Tag (copies[i].ptr) >= PU_PURGELEVEL
		&& (slot < 0
		    || (unsigned short)(copyclock - copies[i].used)
		    > (unsigned short)(copyclock - copies[slot].used)))
		slot = i;
	if (slot < 0)
	    I_Error ("Storage memory is too fragmented.\n"
		     "Optimize it and copy DOOM.CWD again.");
	Z_Free (copies[slot].ptr);
    }
    copies[slot].lump = lump;
    copies[slot].used = copyclock;
    Z_Malloc (l->size, tag, &copies[slot].ptr);
    W_Copy (l->filepos, copies[slot].ptr, l->size);
    return copies[slot].ptr;
}


const byte* const* W_LumpSectors (int lump, int tag)
{
    const lumpinfo_t*	l;
    const byte**	tab;
    unsigned int	n;
    unsigned int	i;
    unsigned int	ofs;
    unsigned int	len;

    if ((unsigned)lump >= (unsigned)numlumps)
	I_Error ("W_LumpSectors: %i >= numlumps",lump);
    l = W_Info (lump);
    if (l->filepos % W_SECTOR)
	I_Error ("DOOM.CWD: lump %.8s is not\naligned. Run wad2calc.py\n"
		 "again.", l->name);

    // The table only holds 32-bit words, so the table of level data can
    // live in PRAM0.  Not lasting tables: PRAM0 is lost if the calculator
    // is switched off while DOOM is in the background (I_PramCheck).
    n = (l->size + W_SECTOR - 1) / W_SECTOR;
    if (tag >= PU_LEVEL && tag < PU_PURGELEVEL)
	tab = Z_MallocWords ((n ? n : 1) * sizeof(*tab), tag, 0);
    else
	tab = Z_Malloc ((n ? n : 1) * sizeof(*tab), tag, 0);
    tab[0] = NULL;
    for (i=0 ; i<n ; i++)
    {
	ofs = l->filepos + i * W_SECTOR;
	len = l->size - i * W_SECTOR;
	if (len > W_SECTOR)
	    len = W_SECTOR;
	tab[i] = W_Ptr (ofs, len);
	if (!tab[i])
	    I_Error ("W_LumpSectors: hole in WAD at %u", ofs);
    }
    return tab;
}


int W_FlatSectors (int lump, const byte* secs[W_MAXFLATSECS])
{
    const lumpinfo_t*	l;
    unsigned int	i;
    unsigned int	len;
    int			rc = 1;

    if ((unsigned)lump >= (unsigned)numlumps)
	I_Error ("W_FlatSectors: %i >= numlumps",lump);
    l = W_Info (lump);
    if (l->filepos % W_SECTOR || l->size > W_MAXFLATSECS * W_SECTOR)
	return 0;
    for (i=0 ; i*W_SECTOR < l->size ; i++)
    {
	len = l->size - i * W_SECTOR;
	secs[i] = W_Ptr (l->filepos + i * W_SECTOR,
			 len < W_SECTOR ? len : W_SECTOR);
	if (!secs[i])
	    I_Error ("W_FlatSectors: hole in WAD");
	if (secs[i] != secs[0] + i * W_SECTOR)
	    rc = 2;
    }
    return rc;
}


int W_RecordCount (int lump, int recsize)
{
    int		len = W_LumpLength (lump);

    return len / W_SECTOR * (W_SECTOR / recsize)
	+ len % W_SECTOR / recsize;
}


const void* W_LumpAt (int lump, unsigned int ofs, unsigned int len)
{
    const lumpinfo_t*	l;
    const byte*		p;

    l = W_Info (lump);
    if (ofs + len > l->size)
	I_Error ("W_LumpAt: %.8s: %u > %u", l->name, ofs + len, l->size);
    p = W_Ptr (l->filepos + ofs, len);
    if (!p)
	I_Error ("W_LumpAt: %.8s crosses a\nsector at %u.\n"
		 "Run wad2calc.py again.", l->name, ofs);
    return p;
}


void W_ReadLumpPart (int lump, unsigned int ofs, void* dest,
		     unsigned int len)
{
    const lumpinfo_t*	l;

    l = W_Info (lump);
    if (ofs + len > l->size)
	I_Error ("W_ReadLumpPart: %.8s: %u > %u", l->name, ofs + len,
		 l->size);
    W_Copy (l->filepos + ofs, dest, len);
}


const void* W_CachePatchNum (int lump, int tag)
{
    const lumpinfo_t*	l;
    const byte*		p;

    if ((unsigned)lump >= (unsigned)numlumps)
	I_Error ("W_CachePatchNum: %i >= numlumps",lump);
    l = W_Info (lump);
    // the patch_t header is 12 bytes, then a ushort per column
    p = W_Ptr (l->filepos, 12);
    if (p && W_Ptr (l->filepos, 12 + 2 * *(const short *)p))
	return p;
    // a file from an older converter
    return W_CacheLumpNum (lump, tag);
}


const void* W_CachePatchName (const char* name, int tag)
{
    return W_CachePatchNum (W_GetNumForName(name), tag);
}


// The fragment that holds address p, or NULL (a copy on the heap).
static const wadfrag_t* W_FragAt (const byte* p)
{
    const wadfrag_t*	f;
    int			lo = 0;
    int			hi = numfrags - 1;
    int			mid;
    int			i;

    if (p < lowbase || p >= highend)
	return NULL;

    // the last fragment that starts at or before p...
    while (lo < hi)
    {
	mid = (lo + hi + 1) >> 1;
	if (bybase[mid]->base <= p)
	    lo = mid;
	else
	    hi = mid - 1;
    }
    f = bybase[lo];
    if ((unsigned)(p - f->base) < f->len)
	return f;

    // ...unless two pieces of the file with the same contents were found
    // at overlapping places in flash
    for (i=0 ; i<numfrags ; i++)
	if ((unsigned)(p - frags[i].base) < frags[i].len)
	    return &frags[i];
    return NULL;
}

const byte* W_Rebase (const void* ptr, unsigned int ofs)
{
    const wadfrag_t*	f = rebasefrag;
    const byte*		p = ptr;
    const byte*		q;

    if (!f || (unsigned)(p - f->base) >= f->len)
    {
	f = W_FragAt (p);
	if (!f)
	    return p + ofs;		// a copy on the heap
	rebasefrag = f;
    }
    if ((unsigned)(p - f->base) + ofs < f->len)
	return p + ofs;
    q = W_Ptr (f->ofs + (unsigned)(p - f->base) + ofs, 1);
    if (!q)
	I_Error ("W_Rebase: hole in WAD");
    return q;
}


const void* W_CacheLumpName (const char* name, int tag)
{
    return W_CacheLumpNum (W_GetNumForName(name), tag);
}


void W_ReleaseLump (const void* ptr)
{
    int		i;

    for (i=0 ; i<MAXCOPIES ; i++)
	if (copies[i].ptr && copies[i].ptr == ptr)
	    Z_Free (copies[i].ptr);
}

//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
// CasioDoom changes: GPL, see LICENSE.
//
// DESCRIPTION:
//	Calculator WAD ("CDWD") access.
//
//  The file is never loaded.  The platform layer tells us where its
//  pieces lie in memory (on the calculator: in the flash chip), and lumps
//  are used in place, even when the file system scattered the file:
//  level data, tables and wall textures sector by sector (W_LumpSectors),
//  pictures column by column (W_CachePatchNum), demos a few bytes at a
//  time (W_ReadLumpPart).  Only a flat (1 KB) that happens to straddle
//  two non-adjacent pieces of the file is copied to the zone heap.
//
//-----------------------------------------------------------------------------

#ifndef __W_WAD__
#define __W_WAD__

#include "doomtype.h"

#define CWAD_VERSION	4

typedef struct
{
    char		magic[4];	// "CDWD"
    unsigned int	endian;		// 0x01020304 in native byte order
    unsigned int	numlumps;
    unsigned int	dirofs;
} wadheader_t;

typedef struct
{
    char		name[8];
    unsigned int	filepos;
    unsigned int	size;
} lumpinfo_t;

// Lump "~CDINFO"
typedef struct
{
    unsigned short	version;
    unsigned char	gamemode;
    unsigned char	gfxshift;
    unsigned short	numtextures;
    unsigned short	numflats;
    unsigned short	numsprites;
    unsigned short	numspriteframes;
    unsigned short	nummaps;
    unsigned short	skyflat;
} cdinfo_t;

// One contiguous piece of the WAD file, as seen in memory.
typedef struct
{
    const byte*		base;
    unsigned int	ofs;	// offset in the file
    unsigned int	len;
} wadfrag_t;

extern	int		numlumps;
extern	const cdinfo_t*	cdinfo;

// frags must be sorted by offset and cover the whole file.  Any number
// of them is fine.  The list must stay where it is; it may be in PRAM0
// (its fields are 32-bit words).
void    W_Init (const wadfrag_t* frags, int numfrags);

// A new list of the same file, after Z_ResetWordAreas took the old one.
void	W_SetFrags (const wadfrag_t* frags, int numfrags);

int	W_CheckNumForName (const char* name);
int	W_GetNumForName (const char* name);

int	W_LumpLength (int lump);
void    W_ReadLump (int lump, void *dest);

const void*	W_CacheLumpNum (int lump, int tag);
const void*	W_CacheLumpName (const char* name, int tag);

// Frees the heap copy of a lump, if it had to be copied.
void	W_ReleaseLump (const void* ptr);

//
// Sector access (CWAD version 4).
//
// The file system splits DOOM.CWD into pieces whose borders are always
// at multiples of W_SECTOR bytes of the file.  The converter therefore
// stores the lumps that would be too big to copy (level data, tables,
// wall textures) starting on such a border and so that no record, texture
// column or post list crosses one.  They are then used through a table
// of sector addresses: nothing is ever copied, however scattered the
// file is.  (A copy of 20-60 KB of level data is what failed on the
// calculator with version 3: the heap is ~37 KB.)
//
#define W_SECTOR	512

// Addresses of the sectors of a lump that starts on a sector border.
// A PU_LEVEL table is in PRAM0 when there is one (32-bit loads only).
const byte* const*	W_LumpSectors (int lump, int tag);

// A flat (at most W_MAXFLATSECS sectors, stored on a sector border):
// fills [secs] with the address of each of its sectors.  Returns 1 if
// they follow each other in memory, 2 if a gap in the file splits the
// flat (R_DrawSpanSplit draws it from there, nothing is copied), and 0
// for a file from an older converter.
#define W_MAXFLATSECS	8
int	W_FlatSectors (int lump, const byte* secs[W_MAXFLATSECS]);

// Number of [recsize] byte records in such a lump.
int	W_RecordCount (int lump, int recsize);

// Record [i] of an array lump stored with W_SECTOR / sizeof(type)
// records in each sector.
#define W_REC(tab,type,i) \
    ((const type *)((tab)[(unsigned)(i) / (W_SECTOR / sizeof(type))] \
		    + (unsigned)(i) % (W_SECTOR / sizeof(type)) * sizeof(type)))

// [len] bytes at offset [ofs] of a lump, which must not cross a sector
// border of the file.
const void*	W_LumpAt (int lump, unsigned int ofs, unsigned int len);

// Copies part of a lump.
void	W_ReadLumpPart (int lump, unsigned int ofs, void* dest,
			unsigned int len);

// A patch (picture) lump, read in place even if a gap in the file splits
// it: the converter keeps its header with the column table and each
// column's post list in one sector.  Find its columns with W_Rebase.
const void*	W_CachePatchNum (int lump, int tag);
const void*	W_CachePatchName (const char* name, int tag);

// The byte [ofs] bytes after [p] in DOOM.CWD (p points into the file, or
// into a copy of a lump).  The bytes from there on to the end of their
// sector can be used.
const byte*	W_Rebase (const void* p, unsigned int ofs);

#endif

//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
// CasioDoom changes: GPL, see LICENSE.
//
// DESCRIPTION:
//	Preparation of data for rendering.
//
//  CasioDoom: wall textures are composed and shrunk by the WAD converter;
//  the tables of textures, flats and sprite frames are ready-made lumps.
//  Nothing is generated here, wall textures are drawn straight from the
//  WAD image.
//
//-----------------------------------------------------------------------------

#include <string.h>

#include "i_system.h"
#include "z_zone.h"
#include "m_swap.h"
#include "w_wad.h"
#include "doomdef.h"
#include "r_local.h"
#include "p_local.h"
#include "doomstat.h"
#include "r_sky.h"
#include "r_data.h"

int			numtextures;
int			numflats;
int			gfxshift;
const byte* const*	texinfosecs;
const byte* const*	flatinfosecs;

// for global animation
short*			flattranslation;
short*			texturetranslation;

const byte* const*	colormapsecs;

// Wall textures are never copied: a texture lump starts on a sector
// border of DOOM.CWD, its raw columns ((128>>gfxshift) texels each) come
// first and no column or post list crosses a sector, so each one is used
// where it lies in the file.  Masked textures have a ushort[] table of
// post list offsets (from the table) after the raw columns.
//
// One sector cache: columns are nearly always fetched in runs.
static int		lasttex = -1;
static unsigned int	lastsec;
static const byte*	lastsecptr;


void R_ClearTextureCache (void)
{
    lasttex = -1;
}

static const byte* R_TextureBytes (int tex, unsigned int ofs,
				   unsigned int len)
{
    if (tex != lasttex || ofs / W_SECTOR != lastsec)
    {
	lastsec = ofs / W_SECTOR;
	lastsecptr = (const byte *)W_LumpAt (TEXINFO(tex)->lump, ofs, len)
	    - ofs % W_SECTOR;
	lasttex = tex;
    }
    return lastsecptr + ofs % W_SECTOR;
}

//
// R_GetColumn
// Returns a solid column, (128>>gfxshift) texels high.
//
const byte*
R_GetColumn
( int		tex,
  int		col )
{
    unsigned int	th = 128 >> gfxshift;

    col = (col & (TEXINFO(tex)->flags >> 1)) >> gfxshift;
    return R_TextureBytes (tex, col * th, th);
}

//
// R_GetMaskedColumn
// Returns the column as posts, or NULL if the texture has no holes
// (use R_GetColumn then).
//
const column_t*
R_GetMaskedColumn
( int		tex,
  int		col )
{
    const texinfo_t*	t = TEXINFO(tex);
    unsigned int	th = 128 >> gfxshift;
    unsigned int	tabofs;
    unsigned int	ofs;

    if (!(t->flags & 1))
	return NULL;
    col = (col & (t->flags >> 1)) >> gfxshift;
    // the table follows the raw columns of all reduced columns
    tabofs = th * ((t->width + (1 << gfxshift) - 1) >> gfxshift);
    ofs = *(const unsigned short *)R_TextureBytes (tex, tabofs + 2*col, 2);
    // the post list may be in another sector than the table (its offset
    // counts from the table)
    return (const column_t *)R_TextureBytes (tex, tabofs + ofs, 1);
}


// The record sizes are part of the DOOM.CWD format (tools/wad2calc.py).
typedef char texinfo_size[sizeof(texinfo_t) == 16 ? 1 : -1];
typedef char flatinfo_size[sizeof(flatinfo_t) == 12 ? 1 : -1];
typedef char spritedef_size[sizeof(spritedef_t) == 4 ? 1 : -1];
typedef char spriteframe_size[sizeof(spriteframe_t) == 18 ? 1 : -1];

static const byte* const* R_Table (const char* name, int recsize, int need)
{
    int		lump = W_GetNumForName (name);

    if (W_RecordCount (lump, recsize) < need)
	I_Error ("R_InitData: %s is too short", name);
    return W_LumpSectors (lump, PU_STATIC);
}

//
// R_InitData
// Locates all the lumps
//  that will be used by all views
// Must be called after W_Init.
//
void R_InitData (void)
{
    int		i;

    gfxshift = cdinfo->gfxshift;
    numtextures = cdinfo->numtextures;
    numflats = cdinfo->numflats;
    numsprites = cdinfo->numsprites;

    // the tables are read in place: a copy of a table that a gap in the
    // file splits would take heap memory for good
    texinfosecs = R_Table ("~TEXINFO", sizeof(texinfo_t), numtextures);
    flatinfosecs = R_Table ("~FLTINFO", sizeof(flatinfo_t), numflats);
    spritesecs = R_Table ("~SPRDEFS", sizeof(spritedef_t), numsprites);
    spriteframesecs = R_Table ("~SPRFRAM", sizeof(spriteframe_t), 0);
    colormapsecs = R_Table ("COLORMAP", COLORMAPSIZE, NUMCOLORMAPS+2);

    if (numsprites != NUMSPRITES)
	I_Error ("R_InitData: sprite table mismatch");

    // Create translation tables for global animation.
    texturetranslation = Z_Malloc ((numtextures+1)*sizeof(short), PU_STATIC, 0);
    for (i=0 ; i<numtextures ; i++)
	texturetranslation[i] = i;

    flattranslation = Z_Malloc ((numflats+1)*sizeof(short), PU_STATIC, 0);
    for (i=0 ; i<numflats ; i++)
	flattranslation[i] = i;
}


static boolean R_NameEq (const char* a, const char* name)
{
    int		i;
    char	c;

    for (i=0 ; i<8 ; i++)
    {
	c = name[i];
	if (c >= 'a' && c <= 'z')
	    c -= 32;
	if (a[i] != c)
	    return false;
	if (!c)
	    break;
    }
    return true;
}


//
// R_CheckFlatNumForName
// Retrieval, get a flat number for a flat name. -1 if absent.
//
int R_CheckFlatNumForName (const char* name)
{
    int		i;

    for (i=0 ; i<numflats ; i++)
	if (R_NameEq (FLATINFO(i)->name, name))
	    return i;
    return -1;
}

int R_FlatNumForName (const char* name)
{
    int		i = R_CheckFlatNumForName (name);

    if (i == -1)
	I_Error ("R_FlatNumForName: %s not found",name);
    return i;
}


//
// R_CheckTextureNumForName
// Check whether texture is available.
// Filter out NoTexture indicator.
//
int	R_CheckTextureNumForName (const char *name)
{
    int		i;

    // "NoTexture" marker.
    if (name[0] == '-')		
	return 0;
		
    for (i=1 ; i<numtextures ; i++)
	if (R_NameEq (TEXINFO(i)->name, name))
	    return i;
    
    return -1;
}


//
// R_TextureNumForName
// Calls R_CheckTextureNumForName,
//  aborts with error message.
//
int	R_TextureNumForName (const char* name)
{
    int		i;
	
    i = R_CheckTextureNumForName (name);

    if (i==-1)
    {
	I_Error ("R_TextureNumForName: %s not found",
		 name);
    }
    return i;
}


//
// R_PrecacheLevel
// Nothing to do: graphics are used in place.
//
void R_PrecacheLevel (void)
{
}

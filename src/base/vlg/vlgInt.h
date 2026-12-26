/**CFile****************************************************************

  FileName    [vlgInt.h]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [Structural Verilog reader.]

  Synopsis    [Internal declarations.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - December 25, 2026.]

  Revision    [$Id: vlgInt.h,v 1.00 2026/12/25 00:00:00 alanmi Exp $]

***********************************************************************/

#ifndef ABC__base__vlg__vlgInt_h
#define ABC__base__vlg__vlgInt_h

////////////////////////////////////////////////////////////////////////
///                          INCLUDES                                ///
////////////////////////////////////////////////////////////////////////

#include "vlg.h"
#include "map/mio/mio.h"
#include "map/mio/mioSeq.h"
#include "misc/util/utilNam.h"
#include "aig/hop/hop.h"
#include <ctype.h>

////////////////////////////////////////////////////////////////////////
///                         PARAMETERS                               ///
////////////////////////////////////////////////////////////////////////

ABC_NAMESPACE_HEADER_START

#define VLG_MAX_WIDTH    1048576    // bits of one range or expression
#define VLG_MAX_BITS    16777216    // bits of the flattened design
#define VLG_MAX_DEPTH        128    // levels of hierarchy
// ABC traverses networks and AIGs recursively along a combinational path. The limit
// is on the logic levels (two-input AND gates) of a path and fits the default stack.
#ifdef _WIN32
#define VLG_MAX_LEVEL       8000    // logic levels of a combinational path
#else
#define VLG_MAX_LEVEL      30000    // logic levels of a combinational path
#endif
#define VLG_MAX_NAME        4096    // characters of one token
#define VLG_INV_CACHE         64    // shared inverters of multiplexer selects
#define VLG_CONST_VARS         8    // inputs of a local function whose truth table is computed
#define VLG_TIE_SIZE          11    // entries of one record in vTies
#define VLG_CLOCK_SIZE         4    // entries of one record in vClocks
#define VLG_SCALAR    (-10000001)   // bounds of a signal without a range

// kinds of declared names
enum { VLG_WIRE, VLG_INPUT, VLG_OUTPUT, VLG_PORT, VLG_INST };
// kinds of tokens
enum { VLG_END, VLG_ID, VLG_ESC, VLG_NUM, VLG_SYM, VLG_BAD };
// simplifications applied by a successful import
enum { VLG_APPROX_ASYNC = 1, VLG_APPROX_SCAN = 2, VLG_APPROX_LATCH = 4, VLG_APPROX_CLOCK = 8 };

////////////////////////////////////////////////////////////////////////
///                         BASIC TYPES                              ///
////////////////////////////////////////////////////////////////////////

typedef struct Vlg_Man_t_ Vlg_Man_t;
typedef struct Vlg_Mod_t_ Vlg_Mod_t;
typedef struct Vlg_Sig_t_ Vlg_Sig_t;
typedef struct Vlg_Bit_t_ Vlg_Bit_t;
typedef struct Vlg_Warn_t_ Vlg_Warn_t;

struct Vlg_Sig_t_
{
    int           Pos;          // source offset of the declaration
    int           Left, Right;  // declared bounds
    int           Offset;       // local bit offset from the MSB
    unsigned      Kind   : 4;
    unsigned      fWire  : 1;   // separate net or variable declaration
    unsigned      fNet   : 1;   // explicit wire, including on a port
    unsigned      fReg   : 1;
};

struct Vlg_Mod_t_
{
    char *        pName;
    int           Pos, Body;    // source offsets of the name and of the first item
    int           nBits;
    int           fActive;      // being elaborated (detects recursion)
    int           fUsed;        // elaborated at least once
    int           nLut;         // input count of an ABC LUT model
    Abc_Nam_t *   pNames;
    Vlg_Sig_t *   pSigs;
    int           nCap;
    Vec_Int_t     vPorts;       // signal IDs of the formal ports in header order
    Vec_Int_t     vOrder;       // signal IDs sorted by bit offset
};

// Bits are allocated in ranges. Wiring is represented by directed aliases
// until all drivers are known. Register outputs terminate combinational DFS.
struct Vlg_Bit_t_
{
    Abc_Obj_t *   pObj;
    int           Pos;          // source offset of the driver
    int           iPath;        // driver occurrence for deferred diagnostics
    int           Use;          // source offset plus one of a reader
    int           First;        // first fanin in vFans; declared index of a bit without a driver
    int           nFans;
    int           Alias;
    int           Level;        // logic levels of the node; of the path after wiring is resolved
    unsigned      Mark : 2;
    unsigned      Init : 2;
    unsigned      fReg : 1;
    unsigned      fDriven : 1;
};

struct Vlg_Warn_t_
{
    Mio_Seq_t *   pSeq;         // cell type (NULL for registers of always blocks)
    int           Id;           // number of this entry
    int           iPath, Pos;   // first instance
    int           Count;        // instances
    int           nAsync;       // instances with an active asynchronous control
    int           nScan;        // instances whose scan path was dropped
};

struct Vlg_Man_t_
{
    char *        pFileName;
    char *        pText;
    int           Size;
    int           Pos, End, Token;
    char          Word[VLG_MAX_NAME+1];
    int           fError;
    int           ErrEnd;       // end of the source span of the next diagnostic
    int           fSpecs;
    int           fNoScan;      // import scan cells with their functional data input only
    Vec_Int_t     vLines;
    Abc_Nam_t *   pTypes;
    Vec_Ptr_t     vMods;
    Vec_Int_t     vUsed;
    Vlg_Mod_t *   pMod;
    int           Base;
    int           Depth;
    Vec_Int_t     vInsts;       // occurrences: parent, name offset and name length
    Vec_Str_t     vPath;        // the path printed last
    int           iPath;
    Mio_Library_t * pLib;
    Mio_Gate_t *  pMux;         // multiplexer of the active library
    int           iMux[3];
    int           fMuxChecked;
    int           InvIn[VLG_INV_CACHE];  // select nets whose inverters were built last
    int           InvOut[VLG_INV_CACHE]; // outputs of these inverters
    Abc_Ntk_t *   pNtk;
    Vlg_Bit_t *   pBits;
    int           nBits, nCap;
    Vec_Int_t     vFans;
    Vec_Int_t     vCos;
    Vec_Int_t     vOps;         // operation records of the expression being read
    Vec_Int_t     vSupp;        // input bits of the local function being built
    Vec_Int_t     vStack;       // expression parser frames and traversal stack
    Vec_Ptr_t     vNodes;       // local AIG node of each operation record
    Vec_Int_t     vLevels;      // logic level of each operation record
    Vec_Int_t     vSuppMap;     // input index plus one of each bit, for wide nodes
    Vec_Ptr_t     vWarn;
    Vec_Int_t     vTies;        // controls of state cells to be checked when the wiring is known
    Vec_Str_t     vMsg;         // warnings of a successful import
    int           nInstances;
    Vec_Int_t     vClocks;      // clock literal, occurrence, source offset and register count of each instance or block
    int           Approx;       // simplifications applied
    int           fMultiClock;  // registers use several clock nets or edges
    int           iMulti;       // occurrence of the first register whose clock differs from the first clock
    int           PosMulti;     // its source offset
    int           nGated;       // registers whose clock is not a buffered primary input
    int           iGated;       // occurrence of the first such register
    int           PosGated;     // its source offset
};

////////////////////////////////////////////////////////////////////////
///                      MACRO DEFINITIONS                           ///
////////////////////////////////////////////////////////////////////////

static inline int Vlg_Is( Vlg_Man_t * p, const char * pStr ) { return p->Token != VLG_ESC && p->Word[0] == pStr[0] && !strcmp(p->Word, pStr); }
static inline int Vlg_Id( Vlg_Man_t * p )                    { return p->Token == VLG_ID || p->Token == VLG_ESC; }
static inline int Vlg_Width( Vlg_Sig_t * p )                 { return 1 + abs(p->Left - p->Right); }
static inline Vlg_Sig_t * Vlg_Port( Vlg_Mod_t * p, int i )   { return p->pSigs + Vec_IntEntry(&p->vPorts, i); }

////////////////////////////////////////////////////////////////////////
///                    FUNCTION DECLARATIONS                         ///
////////////////////////////////////////////////////////////////////////

/*=== vlgLex.c ===========================================================*/
extern int         Vlg_Keyword( const char * pName );
extern int         Vlg_KeywordSv( const char * pName );
extern char *      Vlg_Path( Vlg_Man_t * p, int i );
extern int         Vlg_Error( Vlg_Man_t * p, int Pos, const char * pFmt, ... );
extern void        Vlg_PrintWarnings( Vlg_Man_t * p );
extern void        Vlg_PrintClean( const char * pText, int nChars );
extern int         Vlg_FileError( const char * pBefore, const char * pFileName, const char * pAfter );
extern int         Vlg_Line( Vlg_Man_t * p, int Pos );
extern int         Vlg_Column( Vlg_Man_t * p, int Pos );
extern void        Vlg_Next( Vlg_Man_t * p );
extern int         Vlg_Take( Vlg_Man_t * p, const char * pStr );
extern int         Vlg_Need( Vlg_Man_t * p, const char * pStr );
extern int         Vlg_Index( Vlg_Man_t * p, int * pNum );
extern int         Vlg_Load( Vlg_Man_t * p );
/*=== vlgParse.c =========================================================*/
extern Vlg_Mod_t * Vlg_Parse( Vlg_Man_t * p, char * pTop );
extern void        Vlg_ModFree( Vlg_Mod_t * p );
extern int         Vlg_ModUnchecked( Vlg_Man_t * p, Vlg_Mod_t ** ppFirst );
extern int         Vlg_ModBitName( Vlg_Mod_t * m, int Offset, char * pName, int nName );
extern int         Vlg_Decl( Vlg_Man_t * p, int fBuild );
extern int         Vlg_DeclStart( Vlg_Man_t * p );
/*=== vlgExpr.c ==========================================================*/
extern int         Vlg_Value( Vlg_Man_t * p, Vec_Int_t * v, int fLhs );
extern int         Vlg_Connect( Vlg_Man_t * p, Vec_Int_t * vLhs, Vec_Int_t * vRhs, int Pos, int Mode );
extern int         Vlg_Primitive( Vlg_Man_t * p, int Op, Vec_Int_t * v, int Pos );
extern int         Vlg_Lut( Vlg_Man_t * p, word Truth, Vec_Int_t * v, int Out, int Pos );
extern int         Vlg_LutNumber( Vlg_Man_t * p, word * pTruth, int Width );
/*=== vlgElab.c ==========================================================*/
extern int         Vlg_LutSize( char * pName );
extern int         Vlg_PrimOp( Vlg_Man_t * p );
extern int         Vlg_Elaborate( Vlg_Man_t * p, Vlg_Mod_t * pMod );
/*=== vlgNtk.c ===========================================================*/
extern int         Vlg_AllocBits( Vlg_Man_t * p, int nBits );
extern int         Vlg_Drive( Vlg_Man_t * p, int Out, int Pos );
extern int         Vlg_Gate( Vlg_Man_t * p, int Out, int Pos, void * pFunc, Vec_Int_t * vFans, int nLevels );
extern int         Vlg_Reg( Vlg_Man_t * p, int Out, int In, int Pos );
extern int         Vlg_Invert( Vlg_Man_t * p, int Out, int In, int Pos );
extern Vlg_Warn_t * Vlg_Clock( Vlg_Man_t * p, int Bit, int fNeg, int Pos, Mio_Seq_t * pSeq );

ABC_NAMESPACE_HEADER_END

#endif

////////////////////////////////////////////////////////////////////////
///                       END OF FILE                                ///
////////////////////////////////////////////////////////////////////////

/**CFile****************************************************************

  FileName    [vlgNtk.c]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [Structural Verilog reader.]

  Synopsis    [Building and validating one flat ABC logic network.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - December 25, 2026.]

  Revision    [$Id: vlgNtk.c,v 1.00 2026/12/25 00:00:00 alanmi Exp $]

***********************************************************************/

#include "vlgInt.h"
#include "base/main/main.h"

ABC_NAMESPACE_IMPL_START

////////////////////////////////////////////////////////////////////////
///                        DECLARATIONS                              ///
////////////////////////////////////////////////////////////////////////

// room for a truncated path, a signal name, a suffix and a counter
#define VLG_NAME_SIZE 512

////////////////////////////////////////////////////////////////////////
///                     FUNCTION DEFINITIONS                         ///
////////////////////////////////////////////////////////////////////////

/**Function*************************************************************

  Synopsis    [Reserves private bits for one occurrence or expression result.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_AllocBits( Vlg_Man_t * p, int nBits )
{
    int i, Base = p->nBits;
    if ( nBits > VLG_MAX_BITS-Base )
    {
        Vlg_Error( p, p->Pos, "flattened design exceeds %d bits", VLG_MAX_BITS );
        return -1;
    }
    p->nBits += nBits;
    if ( p->nBits > p->nCap )
    {
        p->nCap = Abc_MinInt( VLG_MAX_BITS, Abc_MaxInt(p->nBits, 2*p->nCap + 256) );
        p->pBits = ABC_REALLOC( Vlg_Bit_t, p->pBits, p->nCap );
    }
    memset( p->pBits + Base, 0, sizeof(Vlg_Bit_t) * nBits );
    for ( i = Base; i < p->nBits; i++ )
        p->pBits[i].Alias = -1;
    return Base;
}

/**Function*************************************************************

  Synopsis    [Checks driver uniqueness before following any aliases.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Drive( Vlg_Man_t * p, int Out, int Pos )
{
    Vlg_Bit_t * b = p->pBits + Out;
    if ( b->fDriven )
        return Vlg_Error( p, Pos, "multiple drivers (first at %s:%d:%d in %s)", p->pFileName,
            Vlg_Line(p, b->Pos), Vlg_Column(p, b->Pos), Vlg_Path(p, b->iPath) );
    b->fDriven = 1;
    b->Pos = Pos;
    b->iPath = p->iPath;
    return 1;
}

/**Function*************************************************************

  Synopsis    [Creates a node and defers its edges until forward references bind.]

  Description [The function has the given number of logic levels (two-input
  AND gates on its longest path). A node counts as one level at least.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Gate( Vlg_Man_t * p, int Out, int Pos, void * pFunc, Vec_Int_t * vFans, int nLevels )
{
    Vlg_Bit_t * b = p->pBits + Out;
    if ( Vec_IntSize(&p->vFans) > 0x10000000 - Vec_IntSize(vFans) )
        return Vlg_Error( p, Pos, "too many connections in the flattened design" );
    if ( !Vlg_Drive(p, Out, Pos) )
        return 0;
    b->First = Vec_IntSize( &p->vFans );
    b->nFans = Vec_IntSize( vFans );
    b->pObj = Abc_NtkCreateNode( p->pNtk );
    b->pObj->pData = pFunc;
    b->Level = Abc_MaxInt( 1, nLevels );
    Vec_IntAppend( &p->vFans, vFans );
    return 1;
}

/**Function*************************************************************

  Synopsis    [Uses the library inverter for complemented state outputs in mapped mode.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Invert( Vlg_Man_t * p, int Out, int In, int Pos )
{
    Vlg_Bit_t * b = p->pBits + Out;
    if ( !Vlg_Drive(p, Out, Pos) )
        return 0;
    if ( p->pLib && !Mio_LibraryReadInv(p->pLib) )
        return Vlg_Error( p, Pos, "the active library has no inverter" );
    b->pObj = Abc_NtkCreateNodeInv( p->pNtk, NULL );
    b->Level = 1;
    b->First = Vec_IntSize( &p->vFans );
    b->nFans = 1;
    Vec_IntPush( &p->vFans, In );
    return 1;
}

/**Function*************************************************************

  Synopsis    [Adds a pending PO or register input.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_Co( Vlg_Man_t * p, Abc_Obj_t * pObj, int In )
{
    Vec_IntPush( &p->vCos, Abc_ObjId(pObj) );
    Vec_IntPush( &p->vCos, In );
}

/**Function*************************************************************

  Synopsis    [Assigns a name, adding the number of the object if it is already taken.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_AssignName( Vlg_Man_t * p, Abc_Obj_t * pObj, const char * pBase, const char * pSuffix )
{
    char Name[VLG_NAME_SIZE];
    int i = 0;
    snprintf( Name, sizeof(Name), "%.470s%s", pBase, pSuffix );
    // The number of the object makes a repeated name unique at once. Trying the
    // numbers 1, 2, ... would take quadratic time for names cut at the same place.
    if ( Nm_ManFindIdByName(p->pNtk->pManName, Name, -1) != -1 )
        snprintf( Name, sizeof(Name), "%.470s%s_%d", pBase, pSuffix, Abc_ObjId(pObj) );
    while ( Nm_ManFindIdByName(p->pNtk->pManName, Name, -1) != -1 )
        snprintf( Name, sizeof(Name), "%.470s%s_%d_%d", pBase, pSuffix, Abc_ObjId(pObj), ++i );
    Abc_ObjAssignName( pObj, Name, NULL );
}

/**Function*************************************************************

  Synopsis    [Names an internal net by its driver occurrence and bit.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_LocalName( Vlg_Man_t * p, Abc_Obj_t * pObj, int iPath, int Bit )
{
    char Name[VLG_NAME_SIZE];
    // leave room for suffixes added by the scalar writers
    snprintf( Name, sizeof(Name), "%.380s.n%d", Vlg_Path(p, iPath), Bit );
    Vlg_AssignName( p, pObj, Name, "" );
}

/**Function*************************************************************

  Synopsis    [Creates a state bit with unspecified initial value.]

  Description [A register of an always block is named by its signal and
  declared index, a state cell by its instance.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Reg( Vlg_Man_t * p, int Out, int In, int Pos )
{
    Abc_Obj_t * pLatch, * pD, * pQ;
    char Name[VLG_NAME_SIZE], Sig[96];
    if ( !Vlg_Drive(p, Out, Pos) )
        return 0;
    pLatch = Abc_NtkCreateLatch( p->pNtk );
    pD = Abc_NtkCreateBi( p->pNtk );
    pQ = Abc_NtkCreateBo( p->pNtk );
    Abc_LatchSetInitDc( pLatch );
    Abc_ObjAddFanin( pLatch, pD );
    Abc_ObjAddFanin( pQ, pLatch );
    if ( !p->pBits[Out].fReg )
        snprintf( Name, sizeof(Name), "%.380s", Vlg_Path(p, p->iPath) );
    else if ( Vlg_ModBitName(p->pMod, Out - p->Base, Sig, sizeof(Sig)) )
        snprintf( Name, sizeof(Name), "%.380s.%s", Vlg_Path(p, p->iPath), Sig );
    else
        snprintf( Name, sizeof(Name), "%.380s.q%d", Vlg_Path(p, p->iPath), Out );
    Vlg_AssignName( p, pQ, Name, "" );
    Vlg_AssignName( p, pD, Name, "_in" );
    Vlg_AssignName( p, pLatch, Name, "L" );
    p->pBits[Out].pObj = pQ;
    if ( In < 2 )
    {
        p->pBits[In].fDriven = 1;
        p->pBits[In].Pos = Pos;
        p->pBits[In].iPath = p->iPath;
    }
    Vlg_Co( p, pD, In );
    return 1;
}

/**Function*************************************************************

  Synopsis    [Records the clock of a register and counts registers by cell type.]

  Description [Returns the counters of the cell type.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
Vlg_Warn_t * Vlg_Clock( Vlg_Man_t * p, int Bit, int fNeg, int Pos, Mio_Seq_t * pSeq )
{
    Vlg_Warn_t * w;
    int i;
    Vec_IntPush( &p->vClocks, Abc_Var2Lit(Bit, fNeg) );
    Vec_IntPush( &p->vClocks, p->iPath );
    Vec_IntPush( &p->vClocks, Pos );
    Vec_IntPush( &p->vClocks, 1 );
    Vec_PtrForEachEntry( Vlg_Warn_t *, &p->vWarn, w, i )
        if ( w->pSeq == pSeq )
        {
            w->Count++;
            return w;
        }
    w = ABC_CALLOC( Vlg_Warn_t, 1 );
    w->pSeq = pSeq;
    w->Id = Vec_PtrSize( &p->vWarn );
    w->Count = 1;
    w->Pos = Pos;
    w->iPath = p->iPath;
    Vec_PtrPush( &p->vWarn, w );
    return w;
}

/**Function*************************************************************

  Synopsis    [Starts a warning with the location of the given source offset.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_WarnStart( Vlg_Man_t * p, int Pos )
{
    char Buffer[100];
    const char * pChar;
    // a line break in the name of the file would end the warning
    for ( pChar = p->pFileName; *pChar; pChar++ )
        Vec_StrPush( &p->vMsg, (char)(*pChar == '\n' ? ' ' : *pChar) );
    snprintf( Buffer, sizeof(Buffer), ":%d:%d: warning: ", Vlg_Line(p, Pos), Vlg_Column(p, Pos) );
    Vec_StrPrintStr( &p->vMsg, Buffer );
}

/**Function*************************************************************

  Synopsis    [Prepares the warnings about the simplifications that were applied.]

  Description [An import whose registers use one edge of one primary input
  clock, with all set, reset and scan controls tied off, is exact and
  gets no warning. The text is printed only after a successful import.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_Warnings( Vlg_Man_t * p )
{
    Vlg_Mod_t * m;
    Vlg_Warn_t * w;
    // the numbers and the bounded names below fit the buffer; file names and paths are appended whole
    char Buffer[1000];
    int i, n;
    if ( p->fMultiClock )
    {
        // the location is the first register whose clock differs from that of the first register
        Vlg_WarnStart( p, p->PosMulti );
        snprintf( Buffer, sizeof(Buffer), "all %d registers advance together on one ABC step. "
            "Distinct clock nets or edges are ignored (first difference in ", Abc_NtkLatchNum(p->pNtk) );
        Vec_StrPrintStr( &p->vMsg, Buffer );
        Vec_StrPrintStr( &p->vMsg, Vlg_Path(p, p->iMulti) );
        Vec_StrPrintStr( &p->vMsg, ").\n" );
    }
    if ( p->nGated )
    {
        Vlg_WarnStart( p, p->PosGated );
        snprintf( Buffer, sizeof(Buffer), "the clock of %d register(s) is not a primary input (first in ", p->nGated );
        Vec_StrPrintStr( &p->vMsg, Buffer );
        Vec_StrPrintStr( &p->vMsg, Vlg_Path(p, p->iGated) );
        Vec_StrPrintStr( &p->vMsg, "). Clock gating and derived clocks are ignored.\n" );
    }
    Vec_PtrForEachEntry( Vlg_Warn_t *, &p->vWarn, w, i )
    {
        Mio_Seq_t * s = w->pSeq;
        if ( !s || (!w->nAsync && !w->nScan && !s->fLatch) )
            continue;
        Vlg_WarnStart( p, w->Pos );
        snprintf( Buffer, sizeof(Buffer), "%.80s instance ", s->pName );
        Vec_StrPrintStr( &p->vMsg, Buffer );
        Vec_StrPrintStr( &p->vMsg, Vlg_Path(p, w->iPath) );
        n = snprintf( Buffer, sizeof(Buffer), " imported as an ordinary register." );
        if ( w->nAsync )
            n += snprintf( Buffer+n, sizeof(Buffer)-n, " Asynchronous set/reset ignored on %d of %d instance(s)%s%.80s%s%.80s.",
                w->nAsync, w->Count,
                s->pClear && *s->pClear ? ", clear = " : "", s->pClear ? s->pClear : "",
                s->pPreset && *s->pPreset ? ", preset = " : "", s->pPreset ? s->pPreset : "" );
        if ( w->nScan )
            n += snprintf( Buffer+n, sizeof(Buffer)-n, " Scan disabled on %d of %d instance(s) whose scan enable is not tied off.",
                w->nScan, w->Count );
        if ( s->fLatch )
            n += snprintf( Buffer+n, sizeof(Buffer)-n, " Transparency and latch enable ignored on %d instance(s).", w->Count );
        snprintf( Buffer+n, sizeof(Buffer)-n, "\n" );
        Vec_StrPrintStr( &p->vMsg, Buffer );
    }
    n = Vlg_ModUnchecked( p, &m );
    if ( n )
    {
        Vlg_WarnStart( p, m->Pos );
        snprintf( Buffer, sizeof(Buffer), "%d module(s) outside the hierarchy of the top module, including ", n );
        Vec_StrPrintStr( &p->vMsg, Buffer );
        Vec_StrPrintStr( &p->vMsg, m->pName );
        Vec_StrPrintStr( &p->vMsg, ", were not checked.\n" );
    }
    Vec_StrPush( &p->vMsg, '\0' );
}

/**Function*************************************************************

  Synopsis    [Detects an escaped scalar port spelled like a bit of a packed port.]

  Description [The bit of the packed port keeps the canonical flat name.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_PortClash( Vlg_Mod_t * m, char * pName )
{
    char Buffer[VLG_NAME_SIZE];
    char * pOpen = strrchr( pName, '[' );
    Vlg_Sig_t * s;
    int Index, Id;
    if ( pOpen == NULL || pOpen == pName || strlen(pName) > 400 )
        return 0;
    Index = (int)strtol( pOpen+1, NULL, 10 );
    memcpy( Buffer, pName, pOpen - pName );
    Buffer[pOpen - pName] = 0;
    Id = Abc_NamStrFind( m->pNames, Buffer );
    if ( Id <= 0 )
        return 0;
    s = m->pSigs + Id;
    if ( (s->Kind != VLG_INPUT && s->Kind != VLG_OUTPUT) || s->Left == VLG_SCALAR ||
         Index < Abc_MinInt(s->Left, s->Right) || Index > Abc_MaxInt(s->Left, s->Right) )
        return 0;
    // compare with the spelling used for the bits of packed ports
    snprintf( Buffer + (pOpen - pName), sizeof(Buffer) - (pOpen - pName), "[%d]", Index );
    return !strcmp( Buffer, pName );
}

/**Function*************************************************************

  Synopsis    [Creates top-level ports LSB first and saves their original declarations.]

  Description [The first byte of the saved description holds the
  simplifications applied by the import.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Ports( Vlg_Man_t * p )
{
    Vlg_Mod_t * m = p->pMod;
    Abc_Ntk_t * n = p->pNtk;
    Vec_Str_t * v = n->vVlgPorts = Vec_StrAlloc( 128 );
    int i, k, Id;
    Vec_StrPush( v, 0 );
    Vec_StrPutI( v, Vec_IntSize(&m->vPorts) );
    Vec_IntForEachEntry( &m->vPorts, Id, i )
    {
        Vlg_Sig_t * s = m->pSigs + Id;
        char * pName = Abc_NamStr( m->pNames, Id );
        int fInput = s->Kind == VLG_INPUT;
        int fClash = s->Left == VLG_SCALAR && Vlg_PortClash( m, pName );
        if ( strlen(pName) > 400 )
            return Vlg_Error( p, s->Pos, "top-level port name exceeds 400 characters" );
        Vec_StrPutI( v, fInput );
        Vec_StrPutI( v, s->Left - VLG_SCALAR );
        Vec_StrPutI( v, s->Right - VLG_SCALAR );
        Vec_StrPutS( v, pName );
        for ( k = 0; k < Vlg_Width(s); k++ )
        {
            int Bit = p->Base + s->Offset + Vlg_Width(s)-1-k;
            Abc_Obj_t * pObj;
            char Name[VLG_NAME_SIZE];
            if ( s->Left == VLG_SCALAR )
                strcpy( Name, pName );
            else
                snprintf( Name, sizeof(Name), "%s[%d]", pName, s->Right + (s->Left < s->Right ? -k : k) );
            if ( fClash || Nm_ManFindIdByName(n->pManName, Name, -1) != -1 )
            {
                int iName = 0;
                do
                {
                    snprintf( Name, sizeof(Name), "__abc_port_%d_%d", Bit, iName++ );
                }
                while ( Nm_ManFindIdByName(n->pManName, Name, -1) != -1 );
            }
            if ( fInput )
            {
                pObj = Abc_NtkCreatePi( n );
                Vlg_Drive( p, Bit, s->Pos );
                p->pBits[Bit].pObj = pObj;
            }
            else
            {
                pObj = Abc_NtkCreatePo( n );
                Vlg_Co( p, pObj, Bit );
            }
            Abc_ObjAssignName( pObj, Name, NULL );
        }
    }
    return 1;
}

/**Function*************************************************************

  Synopsis    [Checks directed wiring and combinational paths with an explicit stack.]

  Description [Wiring that ends at a bit without a driver resolves to no
  object. This is an error only where such a bit is used.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Resolve( Vlg_Man_t * p, Vec_Int_t * vStack, int Start )
{
    Vec_IntPush( vStack, Start );
    Vec_IntPush( vStack, 0 );
    while ( Vec_IntSize(vStack) )
    {
        int * r = Vec_IntLimit(vStack)-2, Bit = r[0];
        Vlg_Bit_t * b = p->pBits + Bit;
        int n = b->Alias >= 0 ? 1 : b->nFans;
        p->iPath = b->iPath;
        b->Mark = 1;
        if ( r[1] < n )
        {
            int Fan = b->Alias >= 0 ? b->Alias : Vec_IntEntry(&p->vFans, b->First+r[1]);
            r[1]++;
            if ( p->pBits[Fan].Mark == 1 )
                return Vlg_Error( p, b->Pos, "combinational cycle through line %d", Vlg_Line(p, p->pBits[Fan].Pos) );
            if ( !p->pBits[Fan].Mark )
            {
                if ( Fan < 2 )
                {
                    p->pBits[Fan].Pos = b->Pos;
                    p->pBits[Fan].iPath = b->iPath;
                }
                Vec_IntPush( vStack, Fan );
                Vec_IntPush( vStack, 0 );
            }
            continue;
        }
        if ( b->Alias >= 0 )
        {
            b->pObj = p->pBits[b->Alias].pObj;
            b->Level = p->pBits[b->Alias].Level;
        }
        else if ( Bit < 2 )
        {
            if ( p->pLib && !(Bit ? Mio_LibraryReadConst1(p->pLib) : Mio_LibraryReadConst0(p->pLib)) )
                return Vlg_Error( p, b->Pos, "the active library has no constant %d cell", Bit );
            b->pObj = Bit ? Abc_NtkCreateNodeConst1(p->pNtk) : Abc_NtkCreateNodeConst0(p->pNtk);
        }
        else
        {
            int k, Level = 0;
            for ( k = 0; k < b->nFans; k++ )
            {
                int Fan = Vec_IntEntry( &p->vFans, b->First+k );
                Level = Abc_MaxInt( Level, p->pBits[Fan].Level );
            }
            // The network checks and most ABC traversals recurse along a path,
            // and so do the traversals of the AIG derived from the network.
            b->Level += Level;
            if ( b->Level > VLG_MAX_LEVEL )
                return Vlg_Error( p, b->Pos, "combinational path exceeds %d logic levels", VLG_MAX_LEVEL );
        }
        b->Mark = 2;
        Vec_IntShrink( vStack, Vec_IntSize(vStack)-2 );
    }
    return 1;
}

/**Function*************************************************************

  Synopsis    [Reports the use of a net that has no driver.]

  Description [The wiring leads to an output that its module does not
  drive. The diagnostic points to the declaration of that output, names
  the bit and gives the line where it is read.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Undriven( Vlg_Man_t * p, int Bit, int Pos )
{
    Vlg_Bit_t * b;
    char Index[32];
    while ( p->pBits[Bit].Alias >= 0 )
        Bit = p->pBits[Bit].Alias;
    b = p->pBits + Bit;
    if ( !b->Pos )
        return Vlg_Error( p, Pos, "unresolved driver" );
    // read the name again at its declaration; the declared index was saved with the bit
    p->End = b->Pos;
    Vlg_Next( p );
    Index[0] = 0;
    if ( b->First != VLG_SCALAR )
        snprintf( Index, sizeof(Index), "[%d]", b->First );
    p->iPath = b->iPath;
    return Vlg_Error( p, b->Pos, "undriven output '%s%s' of this module is used by its parent (line %d)", p->Word, Index, Vlg_Line(p, Pos) );
}

/**Function*************************************************************

  Synopsis    [Marks the inputs that appear in the AIG of a local function.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_FuncSupport_rec( Hop_Obj_t * pObj, Vec_Int_t * vSupp )
{
    if ( Hop_ObjIsPi(pObj) )
    {
        if ( pObj->PioNum < Vec_IntSize(vSupp) )
            Vec_IntWriteEntry( vSupp, pObj->PioNum, 1 );
        return;
    }
    if ( !Hop_ObjIsNode(pObj) || Hop_ObjIsMarkA(pObj) )
        return;
    Hop_ObjSetMarkA( pObj );
    Vlg_FuncSupport_rec( Hop_ObjFanin0(pObj), vSupp );
    Vlg_FuncSupport_rec( Hop_ObjFanin1(pObj), vSupp );
}

/**Function*************************************************************

  Synopsis    [Finds the inputs that a local function depends on.]

  Description [Sets the entry of each of these inputs in vSupp to 1 and
  returns their number, which is 0 for a constant function, whose value is
  returned in *pfOne. The AIG of a function need not show what it depends
  on, as in a & b & ~a. The truth table decides for up to VLG_CONST_VARS
  inputs. A function of more inputs is taken to depend on the inputs that
  appear in its AIG.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_FuncSupport( Hop_Man_t * h, Hop_Obj_t * pFunc, int nVars, Vec_Int_t * vTruth, Vec_Int_t * vSupp, int * pfOne )
{
    unsigned * pTruth;
    int i;
    Vec_IntFill( vSupp, nVars, 0 );
    *pfOne = !Hop_IsComplement( pFunc );
    if ( Hop_ObjIsConst1(Hop_Regular(pFunc)) )
        return 0;
    if ( nVars > VLG_CONST_VARS )
    {
        Vlg_FuncSupport_rec( Hop_Regular(pFunc), vSupp );
        Hop_ConeUnmark_rec( Hop_Regular(pFunc) );
        return Vec_IntSum( vSupp );
    }
    pTruth = Hop_ManConvertAigToTruth( h, pFunc, nVars, vTruth, 0 );
    for ( i = 0; i < nVars; i++ )
        Vec_IntWriteEntry( vSupp, i, Extra_TruthVarInSupport(pTruth, nVars, i) );
    *pfOne = (int)(pTruth[0] & 1);
    return Vec_IntSum( vSupp );
}

/**Function*************************************************************

  Synopsis    [Creates one net per driver, reserving terminal names first.]

  Description [A register that drives a primary output directly takes the
  name of the output. Other outputs and register inputs whose driver
  already has a net get a buffer or a constant of their own, as ABC
  expects in a netlist. A mapped library without a buffer provides two
  inverters instead. Repeated fanins of an unmapped node are merged, and
  the fanins that its function does not depend on are removed.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Wire( Vlg_Man_t * p )
{
    Abc_Ntk_t * n = p->pNtk;
    Hop_Man_t * h = p->pLib ? NULL : (Hop_Man_t *)n->pManFunc;
    Abc_Obj_t * pDriver, * pNet, * pCo;
    Vec_Int_t vPerm = {0}, vTruth = {0}, vSupp = {0};
    Vec_Ptr_t vNets = {0};
    int i, k, Id, Bit, fOne, nSupp, Entry;
    Vec_IntForEachEntryDouble( &p->vCos, Id, Bit, i )
    {
        pCo = Abc_NtkObj( n, Id );
        pDriver = p->pBits[Bit].pObj;
        if ( !pDriver || !Abc_ObjIsPo(pCo) || !Abc_ObjIsBo(pDriver) )
            continue;
        if ( Nm_ManFindIdByName(n->pManName, Abc_ObjName(pDriver), ABC_OBJ_PO) != -1 )
            continue;
        Nm_ManDeleteIdName( n->pManName, Abc_ObjId(pDriver) );
        Abc_ObjAssignName( pDriver, Abc_ObjName(pCo), NULL );
    }
    Abc_NtkForEachCi( n, pDriver, i )
    {
        pNet = pDriver->pCopy = Abc_NtkCreateNet( n );
        Abc_ObjAssignName( pNet, Abc_ObjName(pDriver), NULL );
        Abc_ObjAddFanin( pNet, pDriver );
    }
    Vec_IntForEachEntryDouble( &p->vCos, Id, Bit, i )
    {
        pCo = Abc_NtkObj( n, Id );
        pDriver = p->pBits[Bit].pObj;
        p->iPath = p->pBits[Bit].iPath;
        if ( !pDriver )
            return Vlg_Undriven( p, Bit, p->pBits[Bit].Pos );
        if ( Abc_ObjIsBo(pDriver) && Abc_ObjIsPo(pCo) && !strcmp(Abc_ObjName(pDriver), Abc_ObjName(pCo)) )
        {
            Abc_ObjAddFanin( pCo, pDriver->pCopy );
            continue;
        }
        if ( pDriver->pCopy && (pDriver == p->pBits[0].pObj || pDriver == p->pBits[1].pObj) )
            pDriver = pDriver == p->pBits[1].pObj ? Abc_NtkCreateNodeConst1(n) : Abc_NtkCreateNodeConst0(n);
        else if ( pDriver->pCopy && p->pLib && !Mio_LibraryReadBuf(p->pLib) )
        {
            // two inverters replace the buffer that the library does not have
            if ( !Mio_LibraryReadInv(p->pLib) )
                return Vlg_Error( p, p->pBits[Bit].Pos, "the active library needs a buffer or an inverter to drive %s from this net",
                    Abc_ObjIsPo(pCo) ? "a second output" : "a register" );
            pDriver = Abc_NtkCreateNodeInv( n, pDriver->pCopy );
            pNet = pDriver->pCopy = Abc_NtkCreateNet( n );
            Vlg_AssignName( p, pNet, Abc_ObjName(pCo), "_inv" );
            Abc_ObjAddFanin( pNet, pDriver );
            pDriver = Abc_NtkCreateNodeInv( n, pNet );
        }
        else if ( pDriver->pCopy )
            pDriver = Abc_NtkCreateNodeBuf( n, pDriver->pCopy );
        pNet = pDriver->pCopy = Abc_NtkCreateNet( n );
        Abc_ObjAssignName( pNet, Abc_ObjName(pCo), NULL );
        Abc_ObjAddFanin( pNet, pDriver );
        Abc_ObjAddFanin( pCo, pNet );
    }
    for ( i = 0; i < p->nBits; i++ )
    {
        Vlg_Bit_t * b = p->pBits + i;
        if ( !b->pObj || b->Alias >= 0 || b->pObj->pCopy )
            continue;
        pNet = b->pObj->pCopy = Abc_NtkCreateNet( n );
        Vlg_LocalName( p, pNet, b->iPath, i );
        Abc_ObjAddFanin( pNet, b->pObj );
    }
    for ( i = 2; i < p->nBits; i++ )
    {
        Vlg_Bit_t * b = p->pBits + i;
        int nNew = 0;
        if ( !b->nFans )
            continue;
        // Dependencies of a folded constant were checked in Vlg_Resolve.
        if ( h && Hop_ObjIsConst1(Hop_Regular((Hop_Obj_t *)b->pObj->pData)) )
            continue;
        if ( h )
            Abc_NtkIncrementTravId( n );
        Vec_IntClear( &vPerm );
        for ( k = 0; k < b->nFans; k++ )
        {
            int Fan = Vec_IntEntry( &p->vFans, b->First+k );
            if ( !p->pBits[Fan].pObj )
            {
                Vec_IntErase( &vPerm );
                Vec_IntErase( &vTruth );
                Vec_IntErase( &vSupp );
                Vec_PtrErase( &vNets );
                p->iPath = b->iPath;
                return Vlg_Undriven( p, Fan, b->Pos );
            }
            pNet = p->pBits[Fan].pObj->pCopy;
            // Bits wired to one driver become one fanin of an unmapped node.
            if ( h && Abc_NodeIsTravIdCurrent(pNet) )
            {
                Vec_IntPush( &vPerm, pNet->iTemp );
                continue;
            }
            if ( h )
            {
                Abc_NodeSetTravIdCurrent( pNet );
                pNet->iTemp = nNew;
            }
            Vec_IntPush( &vPerm, nNew++ );
            Abc_ObjAddFanin( b->pObj, pNet );
        }
        if ( nNew < b->nFans )
            b->pObj->pData = Hop_Permute( h, (Hop_Obj_t *)b->pObj->pData, b->nFans, Vec_IntArray(&vPerm) );
        if ( h == NULL )
            continue;
        // ABC keeps no fanins on a node with a constant function: it copies such a function
        // without its variables, and its conversions drop the fanins of such a node one-sidedly.
        // A fanin that the function does not depend on is removed too.
        nSupp = Vlg_FuncSupport( h, (Hop_Obj_t *)b->pObj->pData, nNew, &vTruth, &vSupp, &fOne );
        if ( nSupp == 0 )
        {
            b->pObj->pData = Hop_NotCond( Hop_ManConst1(h), !fOne );
            Abc_ObjRemoveFanins( b->pObj );
        }
        else if ( nSupp < nNew )
        {
            // the remaining fanins keep their order; a removed input can be replaced by any other
            int nKeep = 0;
            Vec_PtrClear( &vNets );
            Abc_ObjForEachFanin( b->pObj, pNet, k )
                Vec_PtrPush( &vNets, pNet );
            Abc_ObjRemoveFanins( b->pObj );
            Vec_IntForEachEntry( &vSupp, Entry, k )
            {
                if ( Entry )
                    Abc_ObjAddFanin( b->pObj, (Abc_Obj_t *)Vec_PtrEntry(&vNets, k) );
                Vec_IntWriteEntry( &vSupp, k, Entry ? nKeep++ : 0 );
            }
            b->pObj->pData = Hop_Permute( h, (Hop_Obj_t *)b->pObj->pData, nNew, Vec_IntArray(&vSupp) );
        }
    }
    Vec_IntErase( &vPerm );
    Vec_IntErase( &vTruth );
    Vec_IntErase( &vSupp );
    Vec_PtrErase( &vNets );
    p->iPath = 0;
    return 1;
}

/**Function*************************************************************

  Synopsis    [Evaluates a net that is a constant after wiring.]

  Description [Returns 0 or 1 if the bit is one of the two constant bits,
  is wired to one, or is the output of a library gate of up to 6 inputs or
  of a local function of up to VLG_CONST_VARS inputs whose inputs are all
  constants. Returns -1 otherwise. Each net is evaluated once, without
  recursion: vMemo holds 0 for a net not seen yet, 1 for a net that is not
  a constant, 2 and 3 for the constants, and 4 while the net is on the
  stack.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_BitConst( Vlg_Man_t * p, int Bit, Vec_Int_t * vTruth, Vec_Str_t * vMemo, Vec_Int_t * vStack )
{
    while ( Bit >= 2 && p->pBits[Bit].Alias >= 0 )
        Bit = p->pBits[Bit].Alias;
    if ( Bit < 2 )
        return Bit;
    Vec_IntClear( vStack );
    Vec_IntPush( vStack, Bit );
    while ( Vec_IntSize(vStack) )
    {
        int Top = Vec_IntEntryLast( vStack ), Value = -1, Next = -1, Mint = 0, k;
        Vlg_Bit_t * b = p->pBits + Top;
        if ( Vec_StrEntry(vMemo, Top) >= 1 && Vec_StrEntry(vMemo, Top) <= 3 )
        {
            Vec_IntPop( vStack );
            continue;
        }
        Vec_StrWriteEntry( vMemo, Top, 4 );
        if ( b->fReg || !b->pObj || !Abc_ObjIsNode(b->pObj) || b->nFans > (p->pLib ? 6 : VLG_CONST_VARS) )
            Value = -1;
        else if ( !p->pLib && Hop_ObjIsConst1(Hop_Regular((Hop_Obj_t *)b->pObj->pData)) )
            Value = !Hop_IsComplement( (Hop_Obj_t *)b->pObj->pData );
        else
        {
            // the inputs: a constant, a net with a result, or a net that is evaluated first
            for ( k = 0; k < b->nFans; k++ )
            {
                int Fan = Vec_IntEntry( &p->vFans, b->First+k ), Memo;
                while ( Fan >= 2 && p->pBits[Fan].Alias >= 0 )
                    Fan = p->pBits[Fan].Alias;
                Memo = Fan < 2 ? Fan + 2 : Vec_StrEntry( vMemo, Fan );
                if ( Memo == 1 || Memo == 4 )
                    break;
                if ( Memo == 0 )
                    Next = Next < 0 ? Fan : Next;
                else
                    Mint |= (Memo - 2) << k;
            }
            if ( k == b->nFans && Next >= 0 )
            {
                Vec_IntPush( vStack, Next );
                continue;
            }
            if ( k < b->nFans )
                Value = -1;
            else if ( p->pLib )
                Value = (int)((Mio_GateReadTruth((Mio_Gate_t *)b->pObj->pData) >> Mint) & 1);
            else
                Value = (int)((Hop_ManConvertAigToTruth((Hop_Man_t *)p->pNtk->pManFunc, (Hop_Obj_t *)b->pObj->pData,
                    b->nFans, vTruth, 0)[Mint >> 5] >> (Mint & 31)) & 1);
        }
        Vec_StrWriteEntry( vMemo, Top, (char)(Value + 2) );
        Vec_IntPop( vStack );
    }
    return Vec_StrEntry( vMemo, Bit ) - 2;
}

/**Function*************************************************************

  Synopsis    [Counts the state cells whose controls are not tied off.]

  Description [Each record of p->vTies holds the entry of p->vWarn, the
  occurrence and the source offset of one instance, followed by three
  pairs for the clear, the preset and the scan enable dropped by -s: the
  net of the control (-1 if there is none, -2 if it cannot be tied off)
  and the constant that keeps it inactive; then the scan input and the
  data input. The wiring has been resolved, so a control is tied off if
  its net evaluates to that constant, and dropping the scan path changes
  nothing if the scan input and the data input are one net.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_Ties( Vlg_Man_t * p )
{
    Vec_Int_t vTruth = {0}, vStack = {0};
    Vec_Str_t vMemo = {0};
    int i, k;
    if ( Vec_IntSize(&p->vTies) )
        Vec_StrFill( &vMemo, p->nBits, 0 );
    for ( i = 0; i < Vec_IntSize(&p->vTies); i += VLG_TIE_SIZE )
    {
        int * r = Vec_IntArray( &p->vTies ) + i, fActive[3];
        Vlg_Warn_t * w = (Vlg_Warn_t *)Vec_PtrEntry( &p->vWarn, r[0] );
        for ( k = 0; k < 3; k++ )
        {
            int Bit = r[3+2*k];
            fActive[k] = Bit == -2 || (Bit >= 0 && Vlg_BitConst(p, Bit, &vTruth, &vMemo, &vStack) != r[4+2*k]);
        }
        if ( fActive[2] )
        {
            int In0 = r[9], In1 = r[10];
            while ( In0 >= 2 && p->pBits[In0].Alias >= 0 )
                In0 = p->pBits[In0].Alias;
            while ( In1 >= 2 && p->pBits[In1].Alias >= 0 )
                In1 = p->pBits[In1].Alias;
            fActive[2] = In0 != In1;
        }
        if ( !fActive[0] && !fActive[1] && !fActive[2] )
            continue;
        if ( !w->nAsync && !w->nScan )
        {
            // the warning names the first instance that is simplified
            w->iPath = r[1];
            w->Pos = r[2];
        }
        if ( fActive[0] || fActive[1] )
        {
            w->nAsync++;
            p->Approx |= VLG_APPROX_ASYNC;
        }
        if ( fActive[2] )
        {
            w->nScan++;
            p->Approx |= VLG_APPROX_SCAN;
        }
    }
    Vec_IntErase( &vTruth );
    Vec_IntErase( &vStack );
    Vec_StrErase( &vMemo );
}

/**Function*************************************************************

  Synopsis    [Finds the primary input behind a clock net.]

  Description [Follows wiring, buffers and inverters in the netlist, and
  returns the parity of the inverters. An unmapped node is a buffer or an
  inverter if it has one fanin after repeated fanins have been merged. A
  library gate of up to six inputs is one if its other inputs are constants
  or the same net. Returns NULL for a clock that is driven by other logic,
  a register or a constant.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static Abc_Obj_t * Vlg_ClockSource( Vlg_Man_t * p, int Bit, int * pfInv )
{
    Abc_Obj_t * pObj = p->pBits[Bit].pObj, * pNet, * pFanin;
    int k;
    *pfInv = 0;
    // the netlist has no combinational cycles, so the walk ends
    while ( pObj && Abc_ObjIsNode(pObj) && Abc_ObjFaninNum(pObj) > 0 )
    {
        int fBuf, fInv;
        pNet = Abc_ObjFanin0( pObj );
        if ( p->pLib )
        {
            // evaluate the gate for both values of the net, with the constant inputs in place
            word Truth = Mio_GateReadTruth( (Mio_Gate_t *)pObj->pData );
            int Mint = 0, Mask = 0;
            if ( Abc_ObjFaninNum(pObj) > 6 )
                return NULL;
            pNet = NULL;
            Abc_ObjForEachFanin( pObj, pFanin, k )
            {
                Abc_Obj_t * pDriver = Abc_ObjFanin0( pFanin );
                if ( Abc_ObjIsNode(pDriver) && Abc_ObjFaninNum(pDriver) == 0 )
                {
                    if ( Abc_NodeIsConst1(pDriver) )
                        Mint |= 1 << k;
                    else if ( !Abc_NodeIsConst0(pDriver) )
                        return NULL;
                }
                else if ( pNet == NULL || pNet == pFanin )
                {
                    pNet = pFanin;
                    Mask |= 1 << k;
                }
                else
                    return NULL;
            }
            if ( pNet == NULL )
                return NULL;
            fBuf = !((Truth >> Mint) & 1) &&  ((Truth >> (Mint | Mask)) & 1);
            fInv =  ((Truth >> Mint) & 1) && !((Truth >> (Mint | Mask)) & 1);
        }
        else
        {
            Hop_Obj_t * pVar = Hop_IthVar( (Hop_Man_t *)p->pNtk->pManFunc, 0 );
            if ( Abc_ObjFaninNum(pObj) > 1 )
                return NULL;
            fBuf = (Hop_Obj_t *)pObj->pData == pVar;
            fInv = (Hop_Obj_t *)pObj->pData == Hop_Not(pVar);
        }
        if ( !fBuf && !fInv )
            return NULL;
        *pfInv ^= fInv;
        // the driver of the net
        pObj = Abc_ObjFanin0( pNet );
    }
    return pObj && Abc_ObjIsPi(pObj) ? pObj : NULL;
}

/**Function*************************************************************

  Synopsis    [Resolves dependencies, checks initialization and saves the interface.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Finish( Vlg_Man_t * p )
{
    Abc_Ntk_t * n = p->pNtk;
    Vec_Int_t vStack = {0};
    int i, iClock = 0, fStepNeg = 0;
    for ( i = 0; i < p->nBits; i++ )
        if ( p->pBits[i].fDriven && !p->pBits[i].Mark && !Vlg_Resolve(p, &vStack, i) )
        {
            Vec_IntErase( &vStack );
            return 0;
        }
    Vec_IntErase( &vStack );
    Vlg_Ties( p );
    for ( i = 2; i < p->nBits; i++ )
    {
        Vlg_Bit_t * b = p->pBits + i;
        if ( b->Init )
        {
            Abc_Obj_t * pLatch;
            p->iPath = b->iPath;
            if ( b->Alias >= 0 || !b->pObj || !Abc_ObjIsBo(b->pObj) )
                return Vlg_Error( p, b->Pos, "initial value requires a clocked driver" );
            pLatch = Abc_ObjFanin0( b->pObj );
            if ( b->Init == 1 )
                Abc_LatchSetInit0( pLatch );
            else
                Abc_LatchSetInit1( pLatch );
        }
    }
    if ( !Vlg_Wire(p) )
        return 0;
    if ( Vec_IntSize(&p->vClocks) )
    {
        // Registers share one clock if they use the same edge of the same net.
        // A clock behind buffers and inverters is the primary input with the
        // resulting edge, so a buffered clock tree is still one clock.
        Abc_Obj_t * pPi, * pStep = NULL, * pFirst = NULL;
        int First = Vec_IntEntry( &p->vClocks, 0 ), fFirstNeg = 0;
        for ( i = 0; i < Vec_IntSize(&p->vClocks); i += VLG_CLOCK_SIZE )
        {
            int Lit = Vec_IntEntry( &p->vClocks, i ), fInv;
            Abc_Obj_t * pClock = p->pBits[Abc_Lit2Var(Lit)].pObj;
            Abc_Obj_t * pSource = Vlg_ClockSource( p, Abc_Lit2Var(Lit), &fInv );
            int fNeg = Abc_LitIsCompl(Lit) ^ (pSource ? fInv : 0);
            if ( Abc_Lit2Var(Lit) >= 2 && !pClock )
            {
                p->iPath = Vec_IntEntry( &p->vClocks, i+1 );
                return Vlg_Undriven( p, Abc_Lit2Var(Lit), Vec_IntEntry(&p->vClocks, i+2) );
            }
            if ( pSource )
                pClock = pSource;
            if ( i == 0 )
            {
                pFirst = pClock;
                fFirstNeg = fNeg;
            }
            else if ( (fNeg != fFirstNeg || pClock != pFirst || (!pFirst && Lit != First)) && !p->fMultiClock )
            {
                p->fMultiClock = 1;
                p->iMulti = Vec_IntEntry( &p->vClocks, i+1 );
                p->PosMulti = Vec_IntEntry( &p->vClocks, i+2 );
            }
            if ( pSource && !pStep )
            {
                // the packed writer connects its step clock to this input
                pStep = pSource;
                fStepNeg = fNeg;
            }
            if ( !pSource )
            {
                if ( !p->nGated )
                {
                    p->iGated = Vec_IntEntry( &p->vClocks, i+1 );
                    p->PosGated = Vec_IntEntry( &p->vClocks, i+2 );
                }
                p->nGated += Vec_IntEntry( &p->vClocks, i+3 );
            }
        }
        Abc_NtkForEachPi( n, pPi, i )
            if ( pPi == pStep )
                iClock = i+1;
        if ( p->fMultiClock || p->nGated )
            p->Approx |= VLG_APPROX_CLOCK;
    }
    Vec_StrWriteEntry( n->vVlgPorts, 0, (char)p->Approx );
    Vec_StrPutI( n->vVlgPorts, 2*iClock + fStepNeg );
    Vec_StrPutI( n->vVlgPorts, Abc_NtkPiNum(n) );
    Vec_StrPutI( n->vVlgPorts, Abc_NtkPoNum(n) );
    for ( i = 0; i < Abc_NtkPiNum(n); i++ )
        Vec_StrPutS( n->vVlgPorts, Abc_ObjName(Abc_NtkPi(n, i)) );
    for ( i = 0; i < Abc_NtkPoNum(n); i++ )
        Vec_StrPutS( n->vVlgPorts, Abc_ObjName(Abc_NtkPo(n, i)) );
    // the design and its source file identify the network this description belongs to
    Vec_StrPutS( n->vVlgPorts, n->pName );
    Vec_StrPutS( n->vVlgPorts, n->pSpec );
    if ( !Abc_NtkCoNum(n) )
        return Vlg_Error( p, p->pMod->Pos, "top module has no outputs or registers" );
    return Abc_NtkDoCheck(n) || Vlg_Error(p, p->pMod->Pos, "ABC network consistency check failed");
}

/**Function*************************************************************

  Synopsis    [Releases the tables of the reader, keeping the network and the warnings.]

  Description [Called before the netlist is converted, to lower the peak memory.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_Release( Vlg_Man_t * p )
{
    Vlg_Mod_t * m;
    int i;
    Vec_PtrForEachEntry( Vlg_Mod_t *, &p->vMods, m, i )
        Vlg_ModFree( m );
    Vec_PtrErase( &p->vMods );
    p->pMod = NULL;
    if ( p->pTypes )
        Abc_NamDeref( p->pTypes );
    p->pTypes = NULL;
    Vec_IntErase( &p->vUsed );
    Vec_IntErase( &p->vLines );
    Vec_IntErase( &p->vFans );
    Vec_IntErase( &p->vCos );
    Vec_IntErase( &p->vClocks );
    Vec_IntErase( &p->vOps );
    Vec_IntErase( &p->vSupp );
    Vec_IntErase( &p->vStack );
    Vec_PtrErase( &p->vNodes );
    Vec_IntErase( &p->vLevels );
    Vec_IntErase( &p->vSuppMap );
    Vec_IntErase( &p->vInsts );
    Vec_IntErase( &p->vTies );
    Vec_StrErase( &p->vPath );
    ABC_FREE( p->pText );
    ABC_FREE( p->pBits );
    p->nBits = p->nCap = 0;
}

/**Function*************************************************************

  Synopsis    [Discards parsing state and any partially built network.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_Free( Vlg_Man_t * p )
{
    Vlg_Warn_t * w;
    int i;
    if ( p->pNtk )
        Abc_NtkDelete( p->pNtk );
    Vlg_Release( p );
    Vec_PtrForEachEntry( Vlg_Warn_t *, &p->vWarn, w, i )
    {
        ABC_FREE( w );
    }
    Vec_PtrErase( &p->vWarn );
    Vec_StrErase( &p->vMsg );
    ABC_FREE( p );
}

/**Function*************************************************************

  Synopsis    [Removes the logic that reaches no output and no register.]

  Description [ABC removes such nodes when it writes a network, and
  several of its commands do not expect nodes without fanouts. The fanout
  lists are filtered in one pass, because removing the unused nodes from
  them one by one takes quadratic time when many unused nodes share an
  input. The network is checked by the caller.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_RemoveUnused( Abc_Ntk_t * pNtk )
{
    Vec_Ptr_t * vNodes;
    Abc_Obj_t * pObj, * pFanout;
    int i, k, nKeep;
    // a network without a node that has no fanouts has nothing to remove
    Abc_NtkForEachNode( pNtk, pObj, i )
        if ( Abc_ObjFanoutNum(pObj) == 0 )
            break;
    if ( i == Abc_NtkObjNumMax(pNtk) )
        return;
    vNodes = Abc_NtkDfs( pNtk, 0 );
    Vec_PtrForEachEntry( Abc_Obj_t *, vNodes, pObj, i )
        pObj->fMarkA = 1;
    // the objects that stay keep their used fanouts
    Abc_NtkForEachObj( pNtk, pObj, i )
    {
        if ( Abc_ObjIsNode(pObj) && !pObj->fMarkA )
            continue;
        nKeep = 0;
        Abc_ObjForEachFanout( pObj, pFanout, k )
            if ( !Abc_ObjIsNode(pFanout) || pFanout->fMarkA )
                Vec_IntWriteEntry( &pObj->vFanouts, nKeep++, Abc_ObjId(pFanout) );
        Vec_IntShrink( &pObj->vFanouts, nKeep );
    }
    // an unused node has only unused fanouts, and its fanins have forgotten it
    Abc_NtkForEachNode( pNtk, pObj, i )
        if ( !pObj->fMarkA )
        {
            Vec_IntClear( &pObj->vFanins );
            Vec_IntClear( &pObj->vFanouts );
            Abc_NtkDeleteObj( pObj );
        }
    Vec_PtrForEachEntry( Abc_Obj_t *, vNodes, pObj, i )
        pObj->fMarkA = 0;
    Vec_PtrFree( vNodes );
}

/**Function*************************************************************

  Synopsis    [Reads a structural design into an isolated logic network.]

  Description [Returns NULL after printing a diagnostic if the file
  cannot be imported.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
Abc_Ntk_t * Vlg_Read( char * pFileName, char * pTop, int fMapped, int fNoScan )
{
    Vlg_Man_t * p = ABC_CALLOC( Vlg_Man_t, 1 );
    Abc_Ntk_t * pResult = NULL;
    Vlg_Mod_t * m;
    p->pFileName = pFileName;
    p->fNoScan = fNoScan;
    p->pTypes = Abc_NamStart( 64, 12 );
    if ( fMapped && !(p->pLib = (Mio_Library_t *)Abc_FrameReadLibGen()) )
    {
        fprintf( stderr, "Load a library with read_lib or read_genlib before read_verilog2 -m.\n" );
        goto cleanup;
    }
    if ( !Vlg_Load(p) || !(m = Vlg_Parse(p, pTop)) )
        goto cleanup;
    if ( strlen(m->pName) > 400 )
    {
        Vlg_Error( p, m->Pos, "top-level module name exceeds 400 characters" );
        goto cleanup;
    }
    p->pNtk = Abc_NtkAlloc( ABC_NTK_NETLIST, fMapped ? ABC_FUNC_MAP : ABC_FUNC_AIG, 1 );
    p->pNtk->pName = Abc_UtilStrsav( m->pName );
    p->pNtk->pSpec = Abc_UtilStrsav( pFileName );
    // the top module is occurrence zero
    Vec_IntFill( &p->vInsts, 3, 0 );
    p->pMod = m;
    Vlg_AllocBits( p, 2 );
    p->Base = Vlg_AllocBits( p, m->nBits );
    if ( p->Base < 0 || !Vlg_Ports(p) || !Vlg_Elaborate(p, m) || !Vlg_Finish(p) )
        goto cleanup;
    Vlg_Warnings( p );
    Vlg_Release( p );
    pResult = Abc_NtkToLogic( p->pNtk );
    Vlg_RemoveUnused( pResult );
    if ( !Abc_NtkDoCheck(pResult) )
    {
        Vlg_Error( p, 0, "ABC logic network consistency check failed" );
        Abc_NtkDelete( pResult );
        pResult = NULL;
    }
    else
        Vlg_PrintWarnings( p );
cleanup:
    Vlg_Free( p );
    return pResult;
}

////////////////////////////////////////////////////////////////////////
///                       END OF FILE                                ///
////////////////////////////////////////////////////////////////////////

ABC_NAMESPACE_IMPL_END

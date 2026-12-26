/**CFile****************************************************************

  FileName    [vlgWrite.c]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [Structural Verilog reader.]

  Synopsis    [Packed port wrappers for the scalar Verilog writer.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - December 25, 2026.]

  Revision    [$Id: vlgWrite.c,v 1.00 2026/12/25 00:00:00 alanmi Exp $]

***********************************************************************/

#include "vlgInt.h"
#include "base/io/ioAbc.h"
#include "misc/util/utilSignal.h"
#include <errno.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

// the names of the file types without the underscore are optional in the Microsoft headers
#if !defined(S_IFMT) && defined(_S_IFMT)
#define S_IFMT  _S_IFMT
#define S_IFREG _S_IFREG
#endif

ABC_NAMESPACE_IMPL_START

////////////////////////////////////////////////////////////////////////
///                        DECLARATIONS                              ///
////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////
///                     FUNCTION DEFINITIONS                         ///
////////////////////////////////////////////////////////////////////////

/**Function*************************************************************

  Synopsis    [Decodes one saved port without inferring ranges from scalar names.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static char * Vlg_PortInfo( Vec_Str_t * v, int * pPos, int * pInput, int * pLeft, int * pRight )
{
    char * pName;
    *pInput = Vec_StrGetI( v, pPos );
    *pLeft = Vec_StrGetI( v, pPos ) + VLG_SCALAR;
    *pRight = Vec_StrGetI( v, pPos ) + VLG_SCALAR;
    pName = Vec_StrArray(v) + *pPos;
    *pPos += (int)strlen(pName)+1;
    return pName;
}

/**Function*************************************************************

  Synopsis    [Checks the complete interface before opening the output file.]

  Description [Returns the saved step clock: twice the number of the
  primary input, counting from one, plus one for the falling edge. The
  network must have the saved terminal names, design name and source file.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_CheckPorts( Abc_Ntk_t * n, int * pClock )
{
    Vec_Str_t * v = n->vVlgPorts;
    char * pDesign, * pSource;
    int i, a, b, fPi, Pos = 1;
    int Count = Vec_StrGetI( v, &Pos );
    for ( i = 0; i < Count; i++ )
        Vlg_PortInfo( v, &Pos, &fPi, &a, &b );
    *pClock = Vec_StrGetI( v, &Pos );
    if ( Vec_StrGetI(v, &Pos) != Abc_NtkPiNum(n) || Vec_StrGetI(v, &Pos) != Abc_NtkPoNum(n) )
        return 0;
    for ( i = 0; i < Abc_NtkPiNum(n) + Abc_NtkPoNum(n); i++ )
    {
        char * pName = Vec_StrArray(v) + Pos;
        Abc_Obj_t * pObj = i < Abc_NtkPiNum(n) ? Abc_NtkPi(n, i) : Abc_NtkPo(n, i-Abc_NtkPiNum(n));
        if ( strcmp(pName, Abc_ObjName(pObj)) )
            return 0;
        Pos += (int)strlen(pName)+1;
    }
    // The description is copied when a network is derived from another one. The names of
    // the design and of its source file tell whether it still belongs to this network.
    pDesign = Vec_StrArray(v) + Pos;
    pSource = pDesign + strlen(pDesign) + 1;
    return !strcmp( pDesign, n->pName ? n->pName : "" ) && !strcmp( pSource, n->pSpec ? n->pSpec : "" );
}

/**Function*************************************************************

  Synopsis    [Returns the simplifications recorded by read_verilog2, or 0.]

  Description [The first byte of the saved port description holds the
  VLG_APPROX flags. The description may have been copied from a network
  that this one replaced, so it counts only if the primary inputs and
  outputs still have the saved names.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_NtkApprox( Abc_Ntk_t * pNtk )
{
    Vec_Str_t * v = pNtk->vVlgPorts;
    int Clock;
    return v && Vec_StrSize(v) && Vlg_CheckPorts(pNtk, &Clock) ? (int)(unsigned char)Vec_StrEntry(v, 0) : 0;
}

/**Function*************************************************************

  Synopsis    [Prints a scalar or a select using Verilog identifier escaping.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_WriteName( FILE * f, char * pName, int Index )
{
    int i;
    for ( i = 0; pName[i]; i++ )
        if ( !isalpha((unsigned char)pName[i]) && pName[i] != '_' &&
             !(i && (isdigit((unsigned char)pName[i]) || pName[i] == '$')) )
            break;
    fprintf( f, pName[i] || Vlg_KeywordSv(pName) ? "\\%s " : "%s", pName );
    if ( Index != VLG_SCALAR )
        fprintf( f, "[%d]", Index );
}

/**Function*************************************************************

  Synopsis    [Connects the packed external interface to a private scalar module.]

  Description [The scalar module advances its registers on the rising edge
  of its clock port. If the registers of the source design use the falling
  edge, the complemented clock input is connected to that port.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_Wrapper( FILE * f, Abc_Ntk_t * n, Abc_Ntk_t * pNet, int Clock, int fNegClock )
{
    Vec_Str_t * v = n->vVlgPorts;
    int i, k, a, b, fPi, Pos = 1, iPi = 0, iPo = 0, nPins = 0;
    int Count, j = 0;
    char Inst[64];
    // A packed port reserves its base name even if ABC knows only its bits.
    for ( ; ; )
    {
        snprintf( Inst, sizeof(Inst), "__abc_core_%d", j++ );
        Pos = 1;
        Count = Vec_StrGetI( v, &Pos );
        for ( i = 0; i < Count; i++ )
            if ( !strcmp(Inst, Vlg_PortInfo(v, &Pos, &fPi, &a, &b)) )
                break;
        if ( i == Count )
            break;
    }
    Pos = 1;
    Count = Vec_StrGetI( v, &Pos );
    fprintf( f, "module " );
    Vlg_WriteName( f, n->pName, VLG_SCALAR );
    fprintf( f, " (\n" );
    for ( i = 0; i < Count; i++ )
    {
        char * pName = Vlg_PortInfo( v, &Pos, &fPi, &a, &b );
        fprintf( f, "  %s ", fPi ? "input" : "output" );
        if ( a != VLG_SCALAR )
            fprintf( f, "[%d:%d] ", a, b );
        Vlg_WriteName( f, pName, VLG_SCALAR );
        fprintf( f, "%s\n", i+1 == Count ? "" : "," );
    }
    fprintf( f, ");\n  " );
    Vlg_WriteName( f, pNet->pName, VLG_SCALAR );
    fprintf( f, " %s (", Inst );
    Pos = 1;
    Count = Vec_StrGetI( v, &Pos );
    for ( i = 0; i < Count; i++ )
    {
        char * pName = Vlg_PortInfo( v, &Pos, &fPi, &a, &b );
        for ( k = 0; k <= abs(a-b); k++ )
        {
            Abc_Obj_t * pObj = fPi ? Abc_ObjFanout0(Abc_NtkPi(pNet, iPi++)) : Abc_ObjFanin0(Abc_NtkPo(pNet, iPo++));
            int Index = b + (a < b ? -k : k);
            if ( fPi && Clock == iPi )
            {
                fprintf( f, "%s\n    .clock(%s", nPins++ ? "," : "", fNegClock ? "~" : "" );
                Vlg_WriteName( f, pName, Index );
                fprintf( f, ")" );
            }
            fprintf( f, "%s\n    .", nPins++ ? "," : "" );
            Vlg_WriteName( f, Abc_ObjName(pObj), VLG_SCALAR );
            fprintf( f, "(" );
            Vlg_WriteName( f, pName, Index );
            fprintf( f, ")" );
        }
    }
    fprintf( f, "\n  );\nendmodule\n\n" );
}

/**Function*************************************************************

  Synopsis    [Keeps the writer clock and generated instance names private to the scalar core.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_PrivateNames( Abc_Ntk_t * pNet )
{
    Abc_Obj_t * pObj;
    int i;
    // This is a disposable netlist. Its names need not match external ports.
    Nm_ManFree( pNet->pManName );
    pNet->pManName = Nm_ManCreate( Abc_NtkNetNum(pNet) + 100 );
    Abc_NtkForEachNet( pNet, pObj, i )
    {
        char Name[48];
        snprintf( Name, sizeof(Name), "n%d", i );
        Abc_ObjAssignName( pObj, Name, NULL );
    }
}

/**Function*************************************************************

  Synopsis    [Gives a fresh private name to a terminal.]

  Description [Returns the name in the buffer, which holds 48 characters.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_PrivateName( Abc_Ntk_t * pNtk, Abc_Obj_t * pObj, int * pCount, char * pName )
{
    do
    {
        snprintf( pName, 48, "__abc_t%d", (*pCount)++ );
    }
    while ( Nm_ManFindIdByName(pNtk->pManName, pName, -1) != -1 );
    Nm_ManDeleteIdName( pNtk->pManName, Abc_ObjId(pObj) );
    Abc_ObjAssignName( pObj, pName, NULL );
}

/**Function*************************************************************

  Synopsis    [Gives private names to the terminals of the copy that is written.]

  Description [The conversion into a netlist names nets after terminals
  and after nodes, so a port that is spelled like such a name, or like a
  register that no longer drives it directly, would make two nets one.
  The scalar module needs none of these names: the wrapper connects its
  ports by position. An output and the input or register that drives it
  directly under the same name keep a common name, so that the netlist
  has one net for both, as before.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_PrivateTerms( Abc_Ntk_t * pNtk )
{
    Abc_Obj_t * pObj, * pDriver;
    char Name[48];
    int i, Count = 0;
    Abc_NtkIncrementTravId( pNtk );
    Abc_NtkForEachPo( pNtk, pObj, i )
    {
        pDriver = Abc_ObjFanin0( pObj );
        if ( Abc_ObjIsCi(pDriver) && !Abc_NodeIsTravIdCurrent(pDriver) && !strcmp(Abc_ObjName(pDriver), Abc_ObjName(pObj)) )
        {
            Vlg_PrivateName( pNtk, pObj, &Count, Name );
            Nm_ManDeleteIdName( pNtk->pManName, Abc_ObjId(pDriver) );
            Abc_ObjAssignName( pDriver, Name, NULL );
            Abc_NodeSetTravIdCurrent( pDriver );
        }
        else
            Vlg_PrivateName( pNtk, pObj, &Count, Name );
    }
    Abc_NtkForEachCi( pNtk, pObj, i )
        if ( !Abc_NodeIsTravIdCurrent(pObj) )
            Vlg_PrivateName( pNtk, pObj, &Count, Name );
    Abc_NtkForEachLatch( pNtk, pObj, i )
        Vlg_PrivateName( pNtk, Abc_ObjFanin0(pObj), &Count, Name );
}

/**Function*************************************************************

  Synopsis    [Opens the output file.]

  Description [The text of an existing file is not given up before the
  new text is complete: the new text goes into a temporary file next to
  it, whose name is returned in ppTemp, and is copied into the file in
  the end. The file itself is written in place, as fopen() does, so that
  it keeps its owner, its access rights and its other names. This is done
  for a regular file that can be written, also one that cannot be read.
  The temporary file is created exclusively, and the stream that is
  returned keeps its descriptor: its name is not opened again. A new
  file, anything that is not a regular file, and a file in a directory
  that takes no new file are opened directly. pfNew tells that there was
  no such file before.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static FILE * Vlg_WriteOpen( char * pFileName, char ** ppTemp, int * pfNew )
{
    struct stat Stat;
    char * pPrefix, * pTemp = NULL;
    size_t nPrefix = strlen(pFileName) + 8;
    FILE * f;
    int fd, fFound = stat( pFileName, &Stat ) == 0;
    *ppTemp = NULL;
    // a file that cannot be examined is not taken for a new one, which a failed write removes
    *pfNew = !fFound && errno == ENOENT;
#ifndef _WIN32
    // neither is a link that leads nowhere
    if ( *pfNew && lstat(pFileName, &Stat) == 0 )
        *pfNew = 0;
#endif
    // opening the file for appending shows that it can be written, without the right to read it and without changing it
    if ( !fFound || (Stat.st_mode & S_IFMT) != S_IFREG || !(f = fopen(pFileName, "ab")) )
        return fopen( pFileName, "w" );
    fclose( f );
    pPrefix = ABC_ALLOC( char, nPrefix );
    snprintf( pPrefix, nPrefix, "%s.tmp", pFileName );
    fd = Util_TempFileOpen( pPrefix, "", &pTemp, 1 );
    ABC_FREE( pPrefix );
    if ( fd == -1 )
        return fopen( pFileName, "w" );
    // the text is kept as it is written; the line ends of the platform are made when it is copied
#ifdef _WIN32
    f = _fdopen( fd, "w+b" );
    if ( f == NULL )
        _close( fd );
#else
    f = fdopen( fd, "w+b" );
    if ( f == NULL )
        close( fd );
#endif
    if ( f == NULL )
    {
        remove( pTemp );
        ABC_FREE( pTemp );
        return fopen( pFileName, "w" );
    }
    *ppTemp = pTemp;
    return f;
}

/**Function*************************************************************

  Synopsis    [Copies the complete text from the temporary file into the output file.]

  Description [The temporary file is read through the stream that wrote
  it. Returns 1 if the output file holds the complete text, 0 if it was
  not changed, and -1 if writing it failed after it was emptied.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_WriteCopy( FILE * pTemp, char * pFileName )
{
    char Buffer[4096];
    FILE * pOut;
    size_t nBytes;
    int ok = 1;
    if ( fflush(pTemp) || fseek(pTemp, 0, SEEK_SET) )
        return 0;
    pOut = fopen( pFileName, "w" );
    if ( pOut == NULL )
        return 0;
    while ( ok && (nBytes = fread(Buffer, 1, sizeof(Buffer), pTemp)) > 0 )
        ok = fwrite( Buffer, 1, nBytes, pOut ) == nBytes;
    if ( ferror(pTemp) )
        ok = 0;
    if ( fclose(pOut) )
        ok = 0;
    return ok ? 1 : -1;
}

/**Function*************************************************************

  Synopsis    [Closes the output file and reports a failure.]

  Description [Returns 1 if the complete text is in the output file. If
  the text could not be written, an earlier file keeps its text, and a
  file that this command created is removed. An earlier file that was
  written directly, without a temporary file, can be left incomplete. If
  the last step fails, the copy into the earlier file, the complete text
  stays in the temporary file, which is named.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_WriteClose( FILE * f, char * pFileName, char * pTemp, int fNew )
{
    int Status, ok = !ferror( f );
    if ( pTemp == NULL )
    {
        if ( fclose(f) )
            ok = 0;
        if ( ok )
            return 1;
        if ( fNew )
            remove( pFileName );
        return Vlg_FileError( "Cannot finish writing", pFileName, "." );
    }
    Status = ok ? Vlg_WriteCopy( f, pFileName ) : 0;
    fclose( f );
    if ( Status != 1 )
        Vlg_FileError( "Cannot finish writing", pFileName, "." );
    if ( Status == -1 )
        Vlg_FileError( "The complete text is in", pTemp, "." );
    else
        remove( pTemp );
    ABC_FREE( pTemp );
    return Status == 1;
}

/**Function*************************************************************

  Synopsis    [Writes the simplifications of read_verilog2 as comments.]

  Description [The warnings of the import are printed once and are lost
  with the session. The file says what it does not contain.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_WriteApprox( FILE * f, int Approx )
{
    if ( !Approx )
        return;
    fprintf( f, "// read_verilog2 simplified the source netlist. This file does not restore:\n" );
    if ( Approx & VLG_APPROX_ASYNC )
        fprintf( f, "//   the asynchronous set and reset of state cells, which were ignored\n" );
    if ( Approx & VLG_APPROX_SCAN )
        fprintf( f, "//   the scan path of state cells, which was disabled\n" );
    if ( Approx & VLG_APPROX_LATCH )
        fprintf( f, "//   the transparency and the enable of latches, which became registers\n" );
    if ( Approx & VLG_APPROX_CLOCK )
        fprintf( f, "//   the separate clocks of the registers (clock nets, edges, gating, derived clocks), which became one clock\n" );
}

/**Function*************************************************************

  Synopsis    [Writes packed ports with a single-step sequential implementation.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Write( Abc_Ntk_t * n, char * pFileName, int fOnlyAnds )
{
    int Clock = 0, fNegClock, fNew;
    Abc_Ntk_t * pNet, * pCopy;
    char * pName, * pTemp;
    FILE * f;
    if ( !n->vVlgPorts || (!Abc_NtkIsLogic(n) && !Abc_NtkIsStrash(n)) ||
         !Abc_NtkHasOnlyLatchBoxes(n) || !Vlg_CheckPorts(n, &Clock) )
    {
        fprintf( stderr, "No intact read_verilog2 interface. Use write_verilog without -b for scalar ports.\n" );
        return 0;
    }
    if ( !Abc_NtkPoNum(n) )
    {
        fprintf( stderr, "Packed output requires at least one primary output.\n" );
        return 0;
    }
    fNegClock = Clock & 1;
    Clock >>= 1;
    if ( !Abc_NtkLatchNum(n) )
        Clock = 0;
    else if ( !Clock )
    {
        fprintf( stderr, "Cannot bind the ABC step clock to this interface. Use scalar output.\n" );
        return 0;
    }
    // Logic-to-netlist conversion removes dangling nodes. Work on a copy.
    pCopy = Abc_NtkIsLogic(n) ? Abc_NtkDup(n) : Abc_NtkToLogic(n);
    Vlg_PrivateTerms( pCopy );
    pNet = Abc_NtkToNetlist( pCopy );
    Abc_NtkDelete( pCopy );
    if ( !Abc_NtkHasAig(pNet) && !Abc_NtkHasMapping(pNet) && !Abc_NtkToAig(pNet) )
    {
        fprintf( stderr, "Cannot convert the network to Verilog expressions.\n" );
        Abc_NtkDelete( pNet );
        return 0;
    }
    f = Vlg_WriteOpen( pFileName, &pTemp, &fNew );
    if ( !f )
    {
        Abc_NtkDelete( pNet );
        return Vlg_FileError( "Cannot open", pFileName, " for writing." );
    }
    // the scalar module is named after the top module, so that several files can be used together
    pName = ABC_ALLOC( char, strlen(n->pName) + 16 );
    snprintf( pName, strlen(n->pName) + 16, "%s__abc_flat", n->pName );
    ABC_FREE( pNet->pName );
    pNet->pName = pName;
    if ( Abc_NtkLatchNum(n) )
        fprintf( f, "// Single-step ABC model. All registers advance together.\n" );
    Vlg_WriteApprox( f, (int)(unsigned char)Vec_StrEntry(n->vVlgPorts, 0) );
    Vlg_PrivateNames( pNet );
    Vlg_Wrapper( f, n, pNet, Clock, fNegClock );
    Io_WriteVerilogInt( f, pNet, fOnlyAnds, 0 );
    Abc_NtkDelete( pNet );
    return Vlg_WriteClose( f, pFileName, pTemp, fNew );
}

////////////////////////////////////////////////////////////////////////
///                       END OF FILE                                ///
////////////////////////////////////////////////////////////////////////

ABC_NAMESPACE_IMPL_END

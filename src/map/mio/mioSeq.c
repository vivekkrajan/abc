/**CFile****************************************************************

  FileName    [mioSeq.c]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [Mio: technology library.]

  Synopsis    [Import-only descriptions of state cells and tie cells.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - December 25, 2026.]

  Revision    [$Id: mioSeq.c,v 1.00 2026/12/25 00:00:00 alanmi Exp $]

***********************************************************************/

#include "mioInt.h"
#include "base/main/main.h"

ABC_NAMESPACE_IMPL_START


////////////////////////////////////////////////////////////////////////
///                        DECLARATIONS                              ///
////////////////////////////////////////////////////////////////////////

// a name-indexed table of descriptions owned by an SCL or a Mio library
struct Mio_SeqLib_t_
{
    st__table * tCells;         // maps the cell name into its description
    Vec_Ptr_t   vCells;         // descriptions in the library order
};

////////////////////////////////////////////////////////////////////////
///                     FUNCTION DEFINITIONS                         ///
////////////////////////////////////////////////////////////////////////

/**Function*************************************************************

  Synopsis    [Starts a description independent of the library text.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
Mio_Seq_t * Mio_SeqCreate( char * pName )
{
    Mio_Seq_t * p = ABC_CALLOC( Mio_Seq_t, 1 );
    p->pName = Abc_UtilStrsav( pName );
    return p;
}

/**Function*************************************************************

  Synopsis    [Finds a pin by its external name.]

  Description [Returns the pin index or -1.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Mio_SeqFindPin( Mio_Seq_t * p, char * pName )
{
    char * pPin;
    int i;
    Vec_PtrForEachEntry( char *, &p->vPins, pPin, i )
        if ( !strcmp(pPin, pName) )
            return i;
    return -1;
}

/**Function*************************************************************

  Synopsis    [Records one pin and its role in the single-step model.]

  Description []

  SideEffects [Records an error for a duplicate pin unless there is one.]

  SeeAlso     []

***********************************************************************/
void Mio_SeqAddPin( Mio_Seq_t * p, char * pName, int Role )
{
    if ( !p->pError && Mio_SeqFindPin(p, pName) >= 0 )
        p->pError = "duplicate sequential pin";
    Vec_PtrPush( &p->vPins, Abc_UtilStrsav(pName) );
    Vec_StrPush( &p->vRoles, (char)Role );
}

/**Function*************************************************************

  Synopsis    [Checks that the first parenthesis closes at the end.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Mio_SeqEnclosed( char * pText )
{
    int Depth = 0;
    char * s;
    for ( s = pText; *s; s++ )
    {
        if ( *s == '(' )
            Depth++;
        else if ( *s == ')' && --Depth == 0 )
            return s[1] == 0;
    }
    return 0;
}

/**Function*************************************************************

  Synopsis    [Reduces a literal to its name and polarity.]

  Description [Removes surrounding white space, enclosing parentheses,
  prefix '!' and postfix '\'' operators in any nesting. The result is a
  name only if the expression is a single literal; callers compare it
  with pin or state names, so any other expression does not match.]

  SideEffects [Modifies the string in place.]

  SeeAlso     []

***********************************************************************/
char * Mio_SeqParseLit( char * pText, int * pfNeg )
{
    const char * pSpace = " \t\r\n";
    char * pEnd;
    int fChange = 1;
    *pfNeg = 0;
    while ( fChange )
    {
        fChange = 0;
        pText += strspn( pText, pSpace );
        pEnd = pText + strlen( pText );
        while ( pEnd > pText && strchr(pSpace, pEnd[-1]) )
            pEnd--;
        *pEnd = 0;
        if ( *pText == '!' )
        {
            *pfNeg ^= 1;
            pText++;
            fChange = 1;
        }
        else if ( pEnd > pText && pEnd[-1] == '\'' )
        {
            *pfNeg ^= 1;
            pEnd[-1] = 0;
            fChange = 1;
        }
        else if ( *pText == '(' && Mio_SeqEnclosed(pText) )
        {
            pEnd[-1] = 0;
            pText++;
            fChange = 1;
        }
    }
    return pText;
}

/**Function*************************************************************

  Synopsis    [Frees one description.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Mio_SeqDelete( Mio_Seq_t * p )
{
    Vec_PtrFreeData( &p->vPins );
    Vec_PtrErase( &p->vPins );
    Vec_StrErase( &p->vRoles );
    ABC_FREE( p->pData );
    ABC_FREE( p->pClock );
    ABC_FREE( p->pClear );
    ABC_FREE( p->pPreset );
    ABC_FREE( p->pName );
    ABC_FREE( p );
}

/**Function*************************************************************

  Synopsis    [Adds a description to the table, which takes ownership.]

  Description [Starts the table if needed. A second description with the
  same name is freed and the first one is marked ambiguous. A description
  without a usable set of pin roles is marked with an error, which the
  reader reports when the cell is used.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
void Mio_SeqInsert( Mio_SeqLib_t ** pp, Mio_Seq_t * p )
{
    Mio_Seq_t * pOld;
    int i, nData = 0, nClock = 0, nEnable = 0, nScanIn = 0, nScanEn = 0, nOut = 0;
    char Role;
    if ( *pp == NULL )
    {
        *pp = ABC_CALLOC( Mio_SeqLib_t, 1 );
        (*pp)->tCells = st__init_table( strcmp, st__strhash );
    }
    if ( st__lookup((*pp)->tCells, p->pName, (char **)&pOld) )
    {
        pOld->pError = "ambiguous sequential cell name";
        Mio_SeqDelete( p );
        return;
    }
    Vec_StrForEachEntry( &p->vRoles, Role, i )
    {
        nData   += Role == MIO_SEQ_D;
        nClock  += Role == MIO_SEQ_CLK;
        nEnable += Role == MIO_SEQ_EN;
        nScanIn += Role == MIO_SEQ_SI;
        nScanEn += Role == MIO_SEQ_SE;
        nOut    += Role >= MIO_SEQ_Q;
    }
    // a tie cell has constant outputs and no other pins
    if ( !p->pError && p->fConst )
    {
        if ( p->fConst > 2 || nOut == 0 || nOut != Vec_StrSize(&p->vRoles) )
            p->pError = "expected constant outputs only";
    }
    else if ( !p->pError && (nData != 1 || nClock != 1 || !nOut || nEnable > 1 ||
              nScanIn != nScanEn || nScanEn > 1 || nEnable + nScanEn > 1) )
        p->pError = "expected one data pin, one clock or enable and a state output";
    Vec_PtrPush( &(*pp)->vCells, p );
    st__insert( (*pp)->tCells, p->pName, (char *)p );
}

/**Function*************************************************************

  Synopsis    [Looks up a description in the given Mio library.]

  Description [Returns NULL if the library has no such description.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
Mio_Seq_t * Mio_SeqLookup( Mio_Library_t * pLib, char * pName )
{
    Mio_SeqLib_t * p = pLib->pSeq;
    Mio_Seq_t * pCell;
    return p && st__lookup(p->tCells, pName, (char **)&pCell) ? pCell : NULL;
}

/**Function*************************************************************

  Synopsis    [Returns the number of descriptions of the given Mio library.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Mio_SeqCount( Mio_Library_t * pLib )
{
    return pLib && pLib->pSeq ? Vec_PtrSize( &pLib->pSeq->vCells ) : 0;
}

/**Function*************************************************************

  Synopsis    [Duplicates one description, prefixing its name.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static Mio_Seq_t * Mio_SeqDup( Mio_Seq_t * p, const char * pPrefix )
{
    Mio_Seq_t * pNew;
    char * pName;
    int k;
    pName = ABC_ALLOC( char, strlen(pPrefix) + strlen(p->pName) + 1 );
    strcpy( pName, pPrefix );
    strcat( pName, p->pName );
    pNew = Mio_SeqCreate( pName );
    ABC_FREE( pName );
    Vec_PtrForEachEntry( char *, &p->vPins, pName, k )
        Mio_SeqAddPin( pNew, pName, Vec_StrEntry(&p->vRoles, k) );
    pNew->pError     = p->pError;
    pNew->pData      = Abc_UtilStrsav( p->pData );
    pNew->pClock     = Abc_UtilStrsav( p->pClock );
    pNew->pClear     = Abc_UtilStrsav( p->pClear );
    pNew->pPreset    = Abc_UtilStrsav( p->pPreset );
    pNew->fLatch     = p->fLatch;
    pNew->fNegClock  = p->fNegClock;
    pNew->fNegData   = p->fNegData;
    pNew->fNegEnable = p->fNegEnable;
    pNew->fScan      = p->fScan;
    pNew->fAsync     = p->fAsync;
    pNew->fNegScan   = p->fNegScan;
    pNew->fConst     = p->fConst;
    return pNew;
}

/**Function*************************************************************

  Synopsis    [Copies the descriptions, applying the SCL merge prefix if any.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
void Mio_SeqCopy( Mio_SeqLib_t ** pp, Mio_SeqLib_t * p, const char * pPrefix )
{
    Mio_Seq_t * pCell;
    int i;
    if ( !p )
        return;
    Vec_PtrForEachEntry( Mio_Seq_t *, &p->vCells, pCell, i )
        Mio_SeqInsert( pp, Mio_SeqDup(pCell, pPrefix) );
}

/**Function*************************************************************

  Synopsis    [Attaches a private copy to the newly installed Mio library.]

  Description [Skips the descriptions whose names are gates of the
  installed library, so that a description never shadows a gate.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
void Mio_SeqInstall( Mio_SeqLib_t * p )
{
    Mio_Library_t * pLib = (Mio_Library_t *)Abc_FrameReadLibGen();
    Mio_Seq_t * pCell;
    int i;
    if ( !pLib || !p )
        return;
    Vec_PtrForEachEntry( Mio_Seq_t *, &p->vCells, pCell, i )
        if ( !Mio_LibraryReadGateByName(pLib, pCell->pName, NULL) )
            Mio_SeqInsert( &pLib->pSeq, Mio_SeqDup(pCell, "") );
}

/**Function*************************************************************

  Synopsis    [Releases all descriptions owned by a library.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
void Mio_SeqFree( Mio_SeqLib_t * p )
{
    Mio_Seq_t * pCell;
    int i;
    if ( !p )
        return;
    st__free_table( p->tCells );
    Vec_PtrForEachEntry( Mio_Seq_t *, &p->vCells, pCell, i )
        Mio_SeqDelete( pCell );
    Vec_PtrErase( &p->vCells );
    ABC_FREE( p );
}

/**Function*************************************************************

  Synopsis    [Checks that a token is a number.]

  Description [Numeric fields are validated but not used.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Mio_SeqNumber( char * pToken )
{
    char * pEnd;
    if ( !pToken )
        return 0;
    strtod( pToken, &pEnd );
    return pToken != pEnd && !*pEnd;
}

/**Function*************************************************************

  Synopsis    [Reads a scalar LATCH with a direct data function from SIS genlib.]

  Description [The text follows the cell name and ends before the next
  record. Accepts the area, one equation with a data literal, an optional
  PIN record for the data pin, SEQ and CONTROL records and optional
  CONSTRAINT records.]

  SideEffects [Modifies the text.]

  SeeAlso     []

***********************************************************************/
static Mio_Seq_t * Mio_SeqReadLatch( char * pText, char * pName )
{
    Mio_Seq_t * p = Mio_SeqCreate( pName );
    char * pOut, * pData, * pToken, * pEqual, * pEnd, * pSave = NULL;
    const char * pSpace = " \t\r\n";
    int fPin = 0, fSeq = 0, fControl = 0;
    // isolate the equation before tokenizing the optional timing records
    pToken = Abc_UtilStrtok( pText, pSpace, &pSave );
    pEqual = Mio_SeqNumber(pToken) ? strchr(pSave, '=') : NULL;
    pEnd = pEqual ? strchr(pEqual+1, ';') : NULL;
    if ( !pEnd )
    {
        p->pError = "missing LATCH function";
        return p;
    }
    *pEqual = 0;
    *pEnd = 0;
    pOut = Abc_UtilStrtok( pSave, pSpace, &pSave );
    if ( !pOut || Abc_UtilStrtok(NULL, pSpace, &pSave) )
    {
        p->pError = "expected a single LATCH output";
        return p;
    }
    p->pData = Abc_UtilStrsav( pEqual+1 );
    pData = Mio_SeqParseLit( pEqual+1, &p->fNegData );
    if ( !*pData || strpbrk(pData, " \t\r\n!~*+^()'=|&") || !strcmp(pData, "CONST0") || !strcmp(pData, "CONST1") )
    {
        p->pError = "expected a direct LATCH input";
        return p;
    }
    pSave = pEnd+1;
    Mio_SeqAddPin( p, pOut, MIO_SEQ_Q );
    Mio_SeqAddPin( p, pData, MIO_SEQ_D );
    while ( (pToken = Abc_UtilStrtok(NULL, " \t\r\n;", &pSave)) )
    {
        int nSkip = 0;
        if ( !strcmp(pToken, "SEQ") )
        {
            char * pQ = Abc_UtilStrtok( NULL, pSpace, &pSave );
            char * pFeedback = Abc_UtilStrtok( NULL, pSpace, &pSave );
            char * pType = Abc_UtilStrtok( NULL, pSpace, &pSave );
            if ( !pType || strcmp(pQ, pOut) || strcmp(pFeedback, "ANY") || !fPin || fSeq++ )
                break;
            p->fLatch = !strcmp(pType, "ACTIVE_HIGH") || !strcmp(pType, "ACTIVE_LOW");
            p->fNegClock = !strcmp(pType, "FALLING_EDGE") || !strcmp(pType, "ACTIVE_LOW");
            if ( !p->fLatch && !p->fNegClock && strcmp(pType, "RISING_EDGE") )
                break;
        }
        else if ( !strcmp(pToken, "CONTROL") )
        {
            char * pPin = Abc_UtilStrtok( NULL, pSpace, &pSave );
            if ( !pPin || !fSeq || fControl++ )
                break;
            p->pClock = Abc_UtilStrsav( pPin );
            Mio_SeqAddPin( p, pPin, MIO_SEQ_CLK );
            nSkip = 6;
        }
        else if ( !strcmp(pToken, "PIN") )
        {
            char * pPin = Abc_UtilStrtok( NULL, pSpace, &pSave );
            char * pPhase = Abc_UtilStrtok( NULL, pSpace, &pSave );
            if ( !pPhase || fPin++ || (strcmp(pPin, pData) && strcmp(pPin, "*")) ||
                 (strcmp(pPhase, "NONINV") && strcmp(pPhase, "INV") && strcmp(pPhase, "UNKNOWN")) )
                break;
            nSkip = 6;
        }
        else if ( !strcmp(pToken, "CONSTRAINT") )
        {
            char * pPin = Abc_UtilStrtok( NULL, pSpace, &pSave );
            if ( !pPin || !fControl || (strcmp(pPin, pData) && strcmp(pPin, "*")) )
                break;
            nSkip = 2;
        }
        else
            break;
        while ( nSkip && Mio_SeqNumber(Abc_UtilStrtok(NULL, pSpace, &pSave)) )
            nSkip--;
        if ( nSkip )
            break;
    }
    if ( pToken || !fSeq || !fControl )
        p->pError = "unsupported genlib LATCH (expected a data literal, PIN, SEQ and CONTROL)";
    return p;
}

/**Function*************************************************************

  Synopsis    [Records the description of a genlib LATCH.]

  Description [Called by the gate reader for each LATCH record. Copies
  the record text up to the next GATE, LATCH or .end token, so that the
  gate reader's own tokenization is not disturbed. Skips excluded cells.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
void Mio_SeqReadGenlib( Mio_Library_t * pLib, char * pName, char * pText, st__table * tExclude )
{
    const char * pDelim = " \t\r\n";
    char * pEnd = pText, * pCopy, * pCell = Abc_UtilStrsav( pName );
    size_t Length = strlen( pCell );
    // SIS permits quoted cell names; the original token stays unchanged
    if ( Length > 1 && pCell[0] == '"' && pCell[Length-1] == '"' )
    {
        memmove( pCell, pCell+1, Length-2 );
        pCell[Length-2] = 0;
    }
    if ( !*pCell || (tExclude && (st__is_member(tExclude, pName) || st__is_member(tExclude, pCell))) )
    {
        ABC_FREE( pCell );
        return;
    }
    while ( *pEnd )
    {
        size_t n;
        pEnd += strspn( pEnd, pDelim );
        n = strcspn( pEnd, pDelim );
        if ( (n == 4 && (!strncmp(pEnd, "GATE", 4) || !strncmp(pEnd, ".end", 4))) ||
             (n == 5 && !strncmp(pEnd, "LATCH", 5)) )
            break;
        pEnd += n;
    }
    pCopy = ABC_ALLOC( char, pEnd - pText + 1 );
    memcpy( pCopy, pText, (size_t)(pEnd - pText) );
    pCopy[pEnd - pText] = 0;
    Mio_SeqInsert( &pLib->pSeq, Mio_SeqReadLatch(pCopy, pCell) );
    ABC_FREE( pCell );
    ABC_FREE( pCopy );
}

////////////////////////////////////////////////////////////////////////
///                       END OF FILE                                ///
////////////////////////////////////////////////////////////////////////


ABC_NAMESPACE_IMPL_END

/**CFile****************************************************************

  FileName    [vlgParse.c]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [Structural Verilog reader.]

  Synopsis    [Module index, declarations and module headers.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - December 25, 2026.]

  Revision    [$Id: vlgParse.c,v 1.00 2026/12/25 00:00:00 alanmi Exp $]

***********************************************************************/

#include "vlgInt.h"

ABC_NAMESPACE_IMPL_START

////////////////////////////////////////////////////////////////////////
///                        DECLARATIONS                              ///
////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////
///                     FUNCTION DEFINITIONS                         ///
////////////////////////////////////////////////////////////////////////

/**Function*************************************************************

  Synopsis    [Releases a module description.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
void Vlg_ModFree( Vlg_Mod_t * p )
{
    if ( p == NULL )
        return;
    Abc_NamDeref( p->pNames );
    ABC_FREE( p->pName );
    ABC_FREE( p->pSigs );
    Vec_IntErase( &p->vPorts );
    Vec_IntErase( &p->vOrder );
    ABC_FREE( p );
}

/**Function*************************************************************

  Synopsis    [Declares a local symbol and assigns a contiguous MSB-first bit range.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Declare( Vlg_Man_t * p, int Kind, int Left, int Right, int fReg, int fNet, int fPort )
{
    Vlg_Mod_t * m = p->pMod;
    Vlg_Sig_t * s;
    int Id, fFound, Pos = p->Pos;
    if ( !Vlg_Id(p) || (p->Token == VLG_ID && (p->Word[0] == '$' || Vlg_Keyword(p->Word))) )
        return Vlg_Error( p, Pos, "expected an identifier, found '%s'", p->Token == VLG_END ? "end of file" : p->Word );
    Id = Abc_NamStrFindOrAdd( m->pNames, p->Word, &fFound );
    if ( Id >= m->nCap )
    {
        m->nCap = 2 * (Id+16);
        m->pSigs = ABC_REALLOC( Vlg_Sig_t, m->pSigs, m->nCap );
    }
    s = m->pSigs + Id;
    if ( fFound )
    {
        if ( fPort || Kind == VLG_INST || s->Kind == VLG_INST || Kind == VLG_PORT ||
             (Kind != VLG_WIRE && s->Kind != VLG_PORT) || (Kind == VLG_WIRE && s->fWire) )
            return Vlg_Error( p, Pos, "duplicate declaration of '%s' (first on line %d)", p->Word, Vlg_Line(p, s->Pos) );
        if ( s->Kind != VLG_PORT || s->fWire )
        {
            if ( s->Left != Left || s->Right != Right || (s->Kind == VLG_INPUT && fReg) ||
                 (Kind == VLG_INPUT && s->fReg) || (s->fReg && fNet) || (s->fNet && fReg) )
                return Vlg_Error( p, Pos, "incompatible redeclaration of '%s'", p->Word );
            if ( Kind != VLG_WIRE )
                s->Kind = Kind;
            s->fWire |= Kind == VLG_WIRE;
            s->fReg |= fReg;
            s->fNet |= fNet;
            return Id;
        }
    }
    else
    {
        if ( !fPort && (Kind == VLG_INPUT || Kind == VLG_OUTPUT) )
            return Vlg_Error( p, Pos, "'%s' is missing from the module header", p->Word );
        memset( s, 0, sizeof(*s) );
        s->Kind = Kind;
        if ( fPort )
        {
            Vec_IntPush( &m->vPorts, Id );
        }
    }
    s->Pos = Pos;
    s->Left = Left;
    s->Right = Right;
    if ( Kind != VLG_WIRE || !fFound )
        s->Kind = Kind;
    s->fReg = fReg;
    s->fNet = fNet;
    s->fWire = Kind == VLG_WIRE;
    if ( Kind != VLG_PORT && Kind != VLG_INST )
    {
        s->Offset = m->nBits;
        m->nBits += Vlg_Width(s);
        if ( m->nBits > VLG_MAX_BITS )
            return Vlg_Error( p, Pos, "module exceeds the bit limit" );
    }
    return Id;
}

/**Function*************************************************************

  Synopsis    [Reads the packed type shared by the following identifiers.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Type( Vlg_Man_t * p, int * pKind, int * pLeft, int * pRight, int * pfReg, int * pfNet )
{
    if ( Vlg_Is(p, "inout") )
        return Vlg_Error( p, p->Pos, "bidirectional ports require resolution and are unsupported" );
    *pKind = Vlg_Take(p, "input") ? VLG_INPUT : Vlg_Take(p, "output") ? VLG_OUTPUT : VLG_WIRE;
    *pfReg = Vlg_Take( p, "reg" );
    *pfNet = !*pfReg && Vlg_Take(p, "wire");
    if ( Vlg_Is(p, "#") )
        return Vlg_Error( p, p->Pos, "delays are unsupported" );
    if ( *pfReg && *pKind == VLG_INPUT )
        return Vlg_Error( p, p->Pos, "an input cannot be a register" );
    *pLeft = *pRight = VLG_SCALAR;
    if ( !Vlg_Take(p, "[") )
        return 1;
    if ( !Vlg_Index(p, pLeft) || !Vlg_Need(p, ":") || !Vlg_Index(p, pRight) || !Vlg_Need(p, "]") )
        return 0;
    if ( abs(*pLeft-*pRight) >= VLG_MAX_WIDTH )
        return Vlg_Error( p, p->Pos, "packed range exceeds %d bits", VLG_MAX_WIDTH );
    // the delay of a vector net follows its range
    if ( Vlg_Is(p, "#") )
        return Vlg_Error( p, p->Pos, "delays are unsupported" );
    return 1;
}

/**Function*************************************************************

  Synopsis    [Checks for a declaration keyword.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_DeclStart( Vlg_Man_t * p )
{
    return Vlg_Is(p, "input") || Vlg_Is(p, "output") || Vlg_Is(p, "inout") || Vlg_Is(p, "wire") || Vlg_Is(p, "reg");
}

/**Function*************************************************************

  Synopsis    [Skips an expression during indexing. Syntax is checked at elaboration.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Skip( Vlg_Man_t * p, int fComma )
{
    int Depth = 0;
    while ( p->Token != VLG_END && !p->fError )
    {
        if ( p->Token == VLG_SYM )
        {
            char c = p->Word[0];
            // a semicolon ends the statement even inside an open delimiter, which elaboration reports
            if ( c == ';' || (!Depth && fComma && c == ',') )
                return 1;
            if ( c == '(' || c == '{' || c == '[' )
                Depth++;
            else if ( (c == ')' || c == '}' || c == ']') && --Depth < 0 )
                return Vlg_Error( p, p->Pos, "unmatched delimiter" );
        }
        else if ( p->Token == VLG_ID && Vlg_Is(p, "endmodule") )
            break;
        Vlg_Next( p );
    }
    return Vlg_Error( p, p->Pos, "expected ';' before end of module" );
}

/**Function*************************************************************

  Synopsis    [Handles both plain declarations and initialized wires.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Decl( Vlg_Man_t * p, int fBuild )
{
    Vlg_Mod_t * m = p->pMod;
    int Kind, Left, Right, fReg, fNet;
    if ( !Vlg_Type(p, &Kind, &Left, &Right, &fReg, &fNet) )
        return 0;
    do
    {
        int Pos = p->Pos;
        int Id;
        if ( !Vlg_Id(p) )
            return Vlg_Error( p, Pos, "expected a declaration name" );
        Id = fBuild ? Abc_NamStrFind(m->pNames, p->Word) : Vlg_Declare(p, Kind, Left, Right, fReg, fNet, 0);
        if ( Id <= 0 )
            return 0;
        Vlg_Next( p );
        if ( Vlg_Is(p, "[") )
            return Vlg_Error( p, p->Pos, "memories and unpacked dimensions are unsupported" );
        if ( !Vlg_Take(p, "=") )
            continue;
        if ( Kind == VLG_INPUT )
            return Vlg_Error( p, Pos, "input declarations cannot have drivers" );
        if ( fBuild )
        {
            Vec_Int_t vLhs = {0}, vRhs = {0};
            Vlg_Sig_t * s = m->pSigs + Id;
            int k, ok;
            for ( k = 0; k < Vlg_Width(s); k++ )
                Vec_IntPush( &vLhs, p->Base + s->Offset + k );
            ok = Vlg_Value(p, &vRhs, 0) && Vlg_Connect(p, &vLhs, &vRhs, Pos, fReg ? 2 : 0);
            Vec_IntErase( &vLhs );
            Vec_IntErase( &vRhs );
            if ( !ok )
                return 0;
        }
        else if ( !Vlg_Skip(p, 1) )
            return 0;
    }
    while ( Vlg_Take(p, ",") );
    return Vlg_Need( p, ";" );
}

/**Function*************************************************************

  Synopsis    [Parses a module header and retains the original order of formal ports.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Header( Vlg_Man_t * p )
{
    int fAnsi, Kind = VLG_PORT, Left = VLG_SCALAR, Right = VLG_SCALAR, fReg = 0, fNet = 0;
    if ( Vlg_Take(p, ";") )
        return 1;
    if ( !Vlg_Need(p, "(") )
        return 0;
    fAnsi = Vlg_DeclStart( p );
    if ( !Vlg_Is(p, ")") )
    {
        do
        {
            if ( Vlg_DeclStart(p) )
            {
                if ( !fAnsi || Vlg_Is(p, "wire") || Vlg_Is(p, "reg") )
                    return Vlg_Error( p, p->Pos, "expected an input or output port" );
                if ( !Vlg_Type(p, &Kind, &Left, &Right, &fReg, &fNet) )
                    return 0;
            }
            if ( !Vlg_Declare(p, Kind, Left, Right, fReg, fNet, 1) )
                return 0;
            Vlg_Next( p );
        }
        while ( Vlg_Take(p, ",") );
    }
    return Vlg_Need(p, ")") && Vlg_Need(p, ";");
}

/**Function*************************************************************

  Synopsis    [Checks the exact parameter and indexing of an ABC LUT definition.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_LutModel( Vlg_Man_t * p, Vlg_Mod_t * m )
{
    int i, n = Vlg_LutSize( m->pName );
    int fInit = m->pName[0] == 'L';
    word Truth;
    const char * pParam = fInit ? "INIT" : "TT";
    if ( !n )
        return Vlg_Error( p, p->Pos, "only ABC LUT parameters are supported" );
    if ( !Vlg_Need(p, "#") || !Vlg_Need(p, "(") || !Vlg_Need(p, "parameter") || !Vlg_Need(p, pParam) ||
         !Vlg_Need(p, "=") || !Vlg_LutNumber(p, &Truth, 1 << n) || !Vlg_Need(p, ")") )
        return 0;
    if ( !Vlg_Need(p, "(") )
        return 0;
    if ( fInit )
    {
        if ( !Vlg_Need(p, "output") || !Vlg_Need(p, "O") || !Vlg_Need(p, ",") || !Vlg_Need(p, "input") )
            return 0;
        for ( i = 0; i < n; i++ )
        {
            char Name[3];
            Name[0] = 'I';
            Name[1] = (char)('0'+i);
            Name[2] = 0;
            if ( i && !Vlg_Need(p, ",") )
                return 0;
            if ( i )
                Vlg_Take( p, "input" );
            if ( !Vlg_Need(p, Name) )
                return 0;
        }
    }
    else
    {
        int Left;
        if ( !Vlg_Need(p, "input") || !Vlg_Need(p, "[") || !Vlg_Index(p, &Left) )
            return 0;
        if ( Left != n-1 )
            return Vlg_Error( p, p->Pos, "wrong LUT input range" );
        if ( !Vlg_Need(p, ":") || !Vlg_Need(p, "0") || !Vlg_Need(p, "]") || !Vlg_Need(p, "in") ||
             !Vlg_Need(p, ",") || !Vlg_Need(p, "output") || !Vlg_Need(p, "out") )
            return 0;
    }
    if ( !Vlg_Need(p, ")") || !Vlg_Need(p, ";") || !Vlg_Need(p, "assign") ||
         !Vlg_Need(p, fInit ? "O" : "out") || !Vlg_Need(p, "=") || !Vlg_Need(p, pParam) || !Vlg_Need(p, "[") )
        return 0;
    if ( fInit )
    {
        if ( !Vlg_Need(p, "{") )
            return 0;
        for ( i = n-1; i >= 0; i-- )
        {
            char Name[3];
            Name[0] = 'I';
            Name[1] = (char)('0'+i);
            Name[2] = 0;
            if ( !Vlg_Need(p, Name) || (i && !Vlg_Need(p, ",")) )
                return 0;
        }
        if ( !Vlg_Need(p, "}") )
            return 0;
    }
    else if ( !Vlg_Need(p, "in") )
        return 0;
    m->nLut = n;
    return Vlg_Need(p, "]") && Vlg_Need(p, ";") && Vlg_Need(p, "endmodule");
}

/**Function*************************************************************

  Synopsis    [Finds the end of one procedural statement.]

  Description [The statement ends with its semicolon or with the keyword
  that closes its outermost block, unless "else" follows, or "while"
  follows the body of a "do" loop. Blocks nest. The keyword that closes
  the outermost block can be followed by the name that the block was
  given where it opens, before or after "begin" or "fork"; the name is
  kept in ppLabel, for the caller to free. A semicolon ends a statement
  also inside an open parenthesis, except in the header of a "for" loop.
  A keyword that starts a module item ends a statement that was left
  open. Nothing else is checked here: elaboration parses the statement
  if the module is used. Pos is the start of the statement.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_SkipBlockInt( Vlg_Man_t * p, int Pos, char ** ppLabel )
{
    // the name that stands before the current token outside of all blocks, and whether a colon follows it
    char Name[VLG_MAX_NAME+1];
    int Depth = 0, Paren = 0, Header = 0, fFor = 0, fWait = 0, nDo = 0, fName = 0, fEnd, fClose, fOpen, fNamePrev;
    while ( !p->fError && p->Token != VLG_END )
    {
        fEnd = fClose = fOpen = 0;
        fNamePrev = fName;
        fName = 0;
        if ( !Depth && (p->Token == VLG_ESC || (p->Token == VLG_ID && !Vlg_KeywordSv(p->Word))) )
        {
            strcpy( Name, p->Word );
            fName = 1;
        }
        else if ( fNamePrev == 1 && p->Token == VLG_SYM && Vlg_Is(p, ":") )
            fName = 2;
        if ( p->Token == VLG_ID )
        {
            if ( Vlg_Is(p, "endmodule") || Vlg_Is(p, "module") || Vlg_Is(p, "always") || Vlg_Is(p, "initial") ||
                 Vlg_Is(p, "wire") || Vlg_Is(p, "input") || Vlg_Is(p, "output") || Vlg_Is(p, "inout") )
                break;
            if ( Vlg_Is(p, "for") )
                fFor = 1;
            else if ( Vlg_Is(p, "do") )
                // the body of a loop that is not inside a block is followed by "while"
                nDo += !Depth;
            else if ( Vlg_Is(p, "begin") )
                fOpen = !Depth++;
            else if ( Vlg_Is(p, "case") || Vlg_Is(p, "casex") || Vlg_Is(p, "casez") || Vlg_Is(p, "randcase") )
            {
                // the keyword that closes this block takes no name
                if ( !Depth++ )
                    ABC_FREE( *ppLabel );
            }
            else if ( Vlg_Is(p, "fork") && !fWait )
                // "wait fork" and "disable fork" are statements of their own
                fOpen = !Depth++;
            else if ( Depth > 0 && (Vlg_Is(p, "end") || Vlg_Is(p, "endcase") || Vlg_Is(p, "join") || Vlg_Is(p, "join_any") || Vlg_Is(p, "join_none")) )
                fEnd = fClose = !--Depth;
            fWait = Vlg_Is(p, "wait") || Vlg_Is(p, "disable");
        }
        else
        {
            fWait = 0;
            if ( p->Token == VLG_SYM && Vlg_Is(p, "(") )
            {
                // the parenthesis after "for" holds two semicolons
                Paren++;
                if ( fFor )
                    Header = Paren;
                fFor = 0;
            }
            else if ( p->Token == VLG_SYM && Vlg_Is(p, ")") )
            {
                if ( Paren > 0 && --Paren < Header )
                    Header = 0;
            }
            else if ( p->Token == VLG_SYM && Vlg_Is(p, ";") && !Header )
            {
                Paren = 0;
                fEnd = !Depth;
            }
        }
        Vlg_Next( p );
        if ( fOpen )
        {
            // the outermost block that opens here can have a name, before or after its keyword
            ABC_FREE( *ppLabel );
            if ( fNamePrev == 2 )
                *ppLabel = Abc_UtilStrsav( Name );
            else if ( p->Token == VLG_SYM && Vlg_Is(p, ":") )
            {
                Vlg_Next( p );
                if ( p->Token == VLG_ESC || (p->Token == VLG_ID && !Vlg_KeywordSv(p->Word)) )
                {
                    *ppLabel = Abc_UtilStrsav( p->Word );
                    Vlg_Next( p );
                }
            }
        }
        if ( fClose && p->Token == VLG_SYM && Vlg_Is(p, ":") )
        {
            // only the name of the block that was closed can follow; anything else is left to the caller
            int PosColon = p->Pos;
            Vlg_Next( p );
            if ( *ppLabel && (p->Token == VLG_ID || p->Token == VLG_ESC) && !strcmp(p->Word, *ppLabel) )
                Vlg_Next( p );
            else if ( !p->fError )
            {
                p->End = PosColon;
                Vlg_Next( p );
            }
        }
        if ( !fEnd || (p->Token == VLG_ID && Vlg_Is(p, "else")) )
            continue;
        if ( nDo && p->Token == VLG_ID && Vlg_Is(p, "while") )
        {
            nDo--;
            continue;
        }
        return !p->fError;
    }
    if ( p->fError )
        return 0;
    // another module item follows: elaboration reports the open statement if the module is used
    if ( p->Token != VLG_END && !Vlg_Is(p, "endmodule") )
        return 1;
    return Vlg_Error( p, Pos, "the procedural statement that starts here is not closed before the end of the module" );
}

/**Function*************************************************************

  Synopsis    [Skips one procedural statement during indexing.]

  Description [Returns 0 after an error. Pos is the start of the
  statement.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_SkipBlock( Vlg_Man_t * p, int Pos )
{
    char * pLabel = NULL;
    int RetValue = Vlg_SkipBlockInt( p, Pos, &pLabel );
    ABC_FREE( pLabel );
    return RetValue;
}

/**Function*************************************************************

  Synopsis    [Indexes declarations, forward references and statement boundaries.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Module( Vlg_Man_t * p )
{
    int Id, i;
    Vlg_Mod_t * m;
    if ( !Vlg_Id(p) || (p->Token == VLG_ID && (p->Word[0] == '$' || Vlg_Keyword(p->Word))) )
        return Vlg_Error( p, p->Pos, "expected a module name" );
    Id = Abc_NamStrFindOrAdd( p->pTypes, p->Word, NULL );
    if ( Vec_PtrGetEntry(&p->vMods, Id) )
        return Vlg_Error( p, p->Pos, "duplicate module '%s'", p->Word );
    m = p->pMod = ABC_CALLOC( Vlg_Mod_t, 1 );
    Vec_PtrWriteEntry( &p->vMods, Id, m );
    m->pNames = Abc_NamStart( 64, 12 );
    m->Pos = p->Pos;
    m->pName = Abc_UtilStrsav( p->Word );
    Vlg_Next( p );
    if ( Vlg_Is(p, "#") )
        return Vlg_LutModel( p, m );
    if ( p->fSpecs )
        return Vlg_Error( p, m->Pos, "expected an ABC LUT model inside LUTSPECS" );
    if ( !Vlg_Header(p) )
        return 0;
    m->Body = p->Pos;
    while ( !p->fError && p->Token != VLG_END && !Vlg_Is(p, "endmodule") )
    {
        if ( Vlg_DeclStart(p) )
        {
            if ( !Vlg_Decl(p, 0) )
                return 0;
            continue;
        }
        if ( Vlg_Is(p, "always") || Vlg_Is(p, "initial") )
        {
            int PosBlock = p->Pos;
            Vlg_Next( p );
            if ( !Vlg_SkipBlock(p, PosBlock) )
                return 0;
            continue;
        }
        if ( !Vlg_Take(p, "assign") )
        {
            if ( !Vlg_Id(p) )
                return Vlg_Error( p, p->Pos, "unsupported statement '%s'", p->Word );
            if ( p->Token == VLG_ID && Vlg_Keyword(p->Word) && !Vlg_PrimOp(p) )
                return Vlg_Error( p, p->Pos, "unsupported construct '%s'", p->Word );
            Id = Abc_NamStrFindOrAdd( p->pTypes, p->Word, NULL );
            Vec_IntSetEntry( &p->vUsed, Id, 1 );
            Vlg_Next( p );
            if ( Vlg_Is(p, "#") )
            {
                int Depth = 1, PosMark = p->Pos;
                Vlg_Next( p );
                // A delay has no list: its value is a number or a name. Elaboration reports it,
                // and a list that is left open.
                if ( !Vlg_Is(p, "(") )
                {
                    Depth = 0;
                    if ( p->Token != VLG_NUM && (!Vlg_Id(p) || (p->Token == VLG_ID && Vlg_Keyword(p->Word))) )
                        return Vlg_Error( p, PosMark, "delays are unsupported" );
                }
                Vlg_Next( p );
                while ( Depth && !p->fError && p->Token != VLG_END && !Vlg_Is(p, ";") )
                {
                    Depth += Vlg_Is(p, "(") - Vlg_Is(p, ")");
                    Vlg_Next( p );
                }
            }
            // one statement can list several instances of the same type
            do
            {
                if ( Vlg_Id(p) && !Vlg_Declare(p, VLG_INST, VLG_SCALAR, VLG_SCALAR, 0, 0, 0) )
                    return 0;
                if ( !Vlg_Skip(p, 1) )
                    return 0;
            }
            while ( Vlg_Take(p, ",") );
        }
        else if ( !Vlg_Skip(p, 0) )
            return 0;
        if ( !Vlg_Need(p, ";") )
            return 0;
    }
    for ( i = 0; i < Vec_IntSize(&m->vPorts); i++ )
        if ( Vlg_Port(m, i)->Kind == VLG_PORT )
            return Vlg_Error( p, Vlg_Port(m, i)->Pos, "port has no direction declaration" );
    // index the signals by bit offset to name the bits of an occurrence
    for ( i = 1; i < Abc_NamObjNumMax(m->pNames); i++ )
        if ( m->pSigs[i].Kind != VLG_INST && m->pSigs[i].Kind != VLG_PORT )
            Vec_IntPushTwo( &m->vOrder, m->pSigs[i].Offset, i );
    if ( Vec_IntSize(&m->vOrder) )
        Vec_IntSortMulti( &m->vOrder, 2, 0 );
    return Vlg_Need( p, "endmodule" );
}

/**Function*************************************************************

  Synopsis    [Reads one time value of a timescale directive.]

  Description [The value is 1, 10 or 100 followed by a unit, with or
  without white space between the two. Returns its power of ten in
  femtoseconds plus one, or 0 after an error.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_TimeValue( Vlg_Man_t * p )
{
    const char * pUnits[6] = { "s", "ms", "us", "ns", "ps", "fs" };
    char * s = p->Word;
    int i, nDigits = !strncmp(s, "100", 3) ? 3 : !strncmp(s, "10", 2) ? 2 : s[0] == '1', nSkip = nDigits;
    if ( p->Token == VLG_NUM && nDigits )
    {
        if ( s[nDigits] == 0 )
        {
            // the unit is the next token
            Vlg_Next( p );
            nSkip = 0;
        }
        for ( i = 0; i < 6; i++ )
            if ( (nSkip || p->Token == VLG_ID) && !strcmp(s + nSkip, pUnits[i]) )
            {
                Vlg_Next( p );
                return nDigits + 3 * (5 - i);
            }
    }
    return Vlg_Error( p, p->Pos, "expected a time value of the timescale directive, such as 1ns" );
}

/**Function*************************************************************

  Synopsis    [Limits directive support to the prologue of ABC LUT files.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Directive( Vlg_Man_t * p )
{
    if ( !p->fSpecs && Vlg_Take(p, "timescale") )
    {
        // the two values do not matter here, but the precision cannot be coarser than the time unit
        int Pos = p->Pos, Unit, Step;
        if ( !(Unit = Vlg_TimeValue(p)) || !Vlg_Need(p, "/") || !(Step = Vlg_TimeValue(p)) )
            return 0;
        if ( Step > Unit )
            return Vlg_Error( p, Pos, "the precision of the timescale directive exceeds its time unit" );
        return 1;
    }
    if ( !p->fSpecs && Vlg_Take(p, "ifdef") )
    {
        p->fSpecs = 1;
        return Vlg_Need( p, "LUTSPECS" );
    }
    if ( p->fSpecs && Vlg_Take(p, "endif") )
    {
        p->fSpecs = 0;
        return 1;
    }
    return Vlg_Error( p, p->Pos, "unsupported directive '`%s' (macros and compiler directives are not processed)", p->Word );
}

/**Function*************************************************************

  Synopsis    [Recognizes unused MUXF helpers emitted together with the fixed LUT6 model.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_FixedHelper( Vlg_Man_t * p, Vlg_Mod_t * m )
{
    const char * pTokens[] = { "(", "output", "O", ",", "input", "I0", ",", "input", "I1", ",", "input", "S",
        ")", ";", "assign", "O", "=", "S", "?", "I1", ":", "I0", ";", "endmodule", NULL };
    Vlg_Mod_t * t;
    int i;
    if ( strcmp(m->pName, "MUXF7") && strcmp(m->pName, "MUXF8") )
        return 0;
    t = (Vlg_Mod_t *)Vec_PtrGetEntry( &p->vMods, Abc_NamStrFind(p->pTypes, (char *)"LUT6") );
    if ( !t || t->nLut != 6 )
        return 0;
    p->End = m->Pos;
    Vlg_Next( p );
    for ( i = 0; pTokens[i]; i++ )
    {
        Vlg_Next( p );
        if ( !Vlg_Is(p, pTokens[i]) )
            return 0;
    }
    return 1;
}

/**Function*************************************************************

  Synopsis    [Names one bit of a module by its signal and declared index.]

  Description [Returns 0 if the offset is not a declared bit of the module
  or the name does not fit.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_ModBitName( Vlg_Mod_t * m, int Offset, char * pName, int nName )
{
    Vlg_Sig_t * s;
    char * pSig;
    int a = 0, b = Vec_IntSize(&m->vOrder)/2, k;
    if ( Offset < 0 || Offset >= m->nBits || b == 0 )
        return 0;
    while ( a + 1 < b )
    {
        int c = a + (b-a)/2;
        if ( Vec_IntEntry(&m->vOrder, 2*c) <= Offset )
            a = c;
        else
            b = c;
    }
    s = m->pSigs + Vec_IntEntry( &m->vOrder, 2*a+1 );
    k = Offset - s->Offset;
    if ( k < 0 || k >= Vlg_Width(s) )
        return 0;
    pSig = Abc_NamStr( m->pNames, Vec_IntEntry(&m->vOrder, 2*a+1) );
    if ( (int)strlen(pSig) + 16 > nName )
        return 0;
    if ( s->Left == VLG_SCALAR )
        strcpy( pName, pSig );
    else
        snprintf( pName, nName, "%s[%d]", pSig, s->Left + (s->Left >= s->Right ? -k : k) );
    return 1;
}

/**Function*************************************************************

  Synopsis    [Counts the modules that are not part of the elaborated hierarchy.]

  Description [Statements of such modules are indexed but not checked.
  ABC LUT models and the helpers of the fixed LUT format are not counted.]

  SideEffects [Moves the scanner.]

  SeeAlso     []

***********************************************************************/
int Vlg_ModUnchecked( Vlg_Man_t * p, Vlg_Mod_t ** ppFirst )
{
    Vlg_Mod_t * m;
    int i, Count = 0;
    *ppFirst = NULL;
    Vec_PtrForEachEntry( Vlg_Mod_t *, &p->vMods, m, i )
    {
        if ( !m || m->fUsed || m->nLut || Vlg_FixedHelper(p, m) )
            continue;
        if ( !Count++ )
            *ppFirst = m;
    }
    return Count;
}

/**Function*************************************************************

  Synopsis    [Chooses the explicit top or the unique uninstantiated module.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
Vlg_Mod_t * Vlg_Parse( Vlg_Man_t * p, char * pTop )
{
    Vlg_Mod_t * m, * pRoot = NULL;
    int i;
    while ( !p->fError && p->Token != VLG_END )
    {
        if ( Vlg_Take(p, "`") )
        {
            if ( !Vlg_Directive(p) )
                return NULL;
        }
        else if ( (!Vlg_Take(p, "macromodule") && !Vlg_Need(p, "module")) || !Vlg_Module(p) )
            return NULL;
    }
    if ( p->fSpecs )
        Vlg_Error( p, p->Pos, "unterminated LUTSPECS directive" );
    Vec_PtrForEachEntry( Vlg_Mod_t *, &p->vMods, m, i )
    {
        if ( !m || m->nLut || (pTop ? strcmp(pTop, m->pName) : Vec_IntGetEntry(&p->vUsed, i)) )
            continue;
        if ( !pTop && Vlg_FixedHelper(p, m) )
            continue;
        if ( pRoot )
        {
            Vlg_Error( p, m->Pos, "multiple roots '%s' and '%s', select one with -M", pRoot->pName, m->pName );
            return NULL;
        }
        pRoot = m;
    }
    if ( !pRoot )
        Vlg_Error( p, 0, pTop ? "no such top module '%s'" : "no root module (empty or recursive hierarchy)", pTop );
    return p->fError ? NULL : pRoot;
}

////////////////////////////////////////////////////////////////////////
///                       END OF FILE                                ///
////////////////////////////////////////////////////////////////////////

ABC_NAMESPACE_IMPL_END

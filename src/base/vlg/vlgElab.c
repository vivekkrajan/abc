/**CFile****************************************************************

  FileName    [vlgElab.c]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [Structural Verilog reader.]

  Synopsis    [Pin binding and on-the-fly hierarchy expansion.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - December 25, 2026.]

  Revision    [$Id: vlgElab.c,v 1.00 2026/12/25 00:00:00 alanmi Exp $]

***********************************************************************/

#include "vlgInt.h"

ABC_NAMESPACE_IMPL_START

////////////////////////////////////////////////////////////////////////
///                        DECLARATIONS                              ///
////////////////////////////////////////////////////////////////////////

typedef struct Vlg_Pin_t_ Vlg_Pin_t;
typedef struct Vlg_Call_t_ Vlg_Call_t;
struct Vlg_Pin_t_
{
    const char * pName;
    int          fOut;
    int          Width;
    int          Offset;   // actual in vBits, -1 missing, -2 explicitly open
};

struct Vlg_Call_t_
{
    Vlg_Pin_t *  pPins;
    int          nPins, nCap;
    Vec_Int_t    vBits;
    Vec_Int_t    vTemp;
    Vec_Int_t    vFans;
};

////////////////////////////////////////////////////////////////////////
///                     FUNCTION DEFINITIONS                         ///
////////////////////////////////////////////////////////////////////////

/**Function*************************************************************

  Synopsis    [Reuses the formal pin array for all instances at a given depth.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_AddPin( Vlg_Call_t * c, const char * pName, int fOut, int Width )
{
    Vlg_Pin_t * q;
    if ( c->nPins == c->nCap )
    {
        c->nCap = 2*c->nCap + 16;
        c->pPins = ABC_REALLOC( Vlg_Pin_t, c->pPins, c->nCap );
    }
    q = c->pPins + c->nPins++;
    q->pName = pName;
    q->fOut = fOut;
    q->Width = Width;
    q->Offset = -1;
}

/**Function*************************************************************

  Synopsis    [Looks up a named terminal in a module or cell.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_FindPin( Vlg_Call_t * c, const char * pName )
{
    int i;
    for ( i = 0; i < c->nPins; i++ )
        if ( !strcmp(c->pPins[i].pName, pName) )
            return i;
    return -1;
}

/**Function*************************************************************

  Synopsis    [Checks positional or named actuals before instantiation.]

  Description [Reads the connection list of one instance, up to and
  including its closing parenthesis.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Actuals( Vlg_Man_t * p, Vlg_Call_t * c, int fCell, Vlg_Mod_t * m )
{
    int i, k = 0, fNamed, fEmpty;
    if ( !Vlg_Need(p, "(") )
        return 0;
    fNamed = Vlg_Is( p, "." );
    // an empty list leaves every port open
    fEmpty = Vlg_Is( p, ")" );
    if ( fCell && !fNamed && !fEmpty )
        return Vlg_Error( p, p->Pos, "use named pins for a library cell (pin order is unspecified)" );
    Vec_IntClear( &c->vBits );
    if ( !Vlg_Is(p, ")") )
    {
        do
        {
            Vlg_Pin_t * q;
            int Pos;
            if ( fNamed )
            {
                if ( !Vlg_Need(p, ".") )
                    return 0;
                if ( !Vlg_Id(p) )
                    return Vlg_Error( p, p->Pos, "expected a port or pin name" );
                // The header interns all port names first, in declaration order.
                // Avoid scanning a wide module interface for every named actual.
                i = m ? Abc_NamStrFind(m->pNames, p->Word)-1 : Vlg_FindPin(c, p->Word);
                if ( i < 0 || i >= c->nPins )
                    return Vlg_Error( p, p->Pos, "unknown port or pin '%s'", p->Word );
                Vlg_Next( p );
                if ( !Vlg_Need(p, "(") )
                    return 0;
            }
            else
            {
                if ( k == c->nPins || Vlg_Is(p, ".") )
                    return Vlg_Error( p, p->Pos, "extra or mixed positional and named ports" );
                i = k++;
            }
            q = c->pPins + i;
            Pos = p->Pos;
            if ( q->Offset != -1 )
                return Vlg_Error( p, Pos, "duplicate connection for '%s'", q->pName );
            if ( Vlg_Is(p, ")") || (!fNamed && Vlg_Is(p, ",")) )
                q->Offset = -2;
            else
            {
                if ( !Vlg_Value(p, &c->vTemp, q->fOut) )
                    return 0;
                if ( q->fOut )
                {
                    int Bit, j;
                    Vec_IntForEachEntry( &c->vTemp, Bit, j )
                        if ( p->pBits[Bit].fReg )
                            return Vlg_Error( p, Pos, "cannot connect output '%s' to a reg", q->pName );
                }
                if ( Vec_IntSize(&c->vTemp) != q->Width )
                {
                    // underline the whole actual
                    p->ErrEnd = p->Pos;
                    if ( m && Vlg_Port(m, i)->Left != VLG_SCALAR )
                        return Vlg_Error( p, Pos, "port '%s' expects %d bits [%d:%d], got %d", q->pName,
                            q->Width, Vlg_Port(m, i)->Left, Vlg_Port(m, i)->Right, Vec_IntSize(&c->vTemp) );
                    return Vlg_Error( p, Pos, "port '%s' expects %d bits, got %d", q->pName, q->Width, Vec_IntSize(&c->vTemp) );
                }
                q->Offset = Vec_IntSize( &c->vBits );
                Vec_IntAppend( &c->vBits, &c->vTemp );
            }
            if ( fNamed && !Vlg_Need(p, ")") )
                return 0;
        }
        while ( Vlg_Take(p, ",") );
    }
    if ( !fNamed && !fEmpty && k != c->nPins )
        return Vlg_Error( p, p->Pos, "expected %d positional ports, got %d", c->nPins, k );
    for ( i = 0; i < c->nPins; i++ )
        if ( c->pPins[i].Offset < 0 && !c->pPins[i].fOut )
            return Vlg_Error( p, p->Pos, "missing input '%s'", c->pPins[i].pName );
    return Vlg_Need( p, ")" );
}

/**Function*************************************************************

  Synopsis    [Returns the actual bit connected to a scalar formal.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Actual( Vlg_Call_t * c, int i )
{
    int Offset = c->pPins[i].Offset;
    return Offset < 0 ? -1 : Vec_IntEntry( &c->vBits, Offset );
}

/**Function*************************************************************

  Synopsis    [Binds each occurrence to private bits and expands into the same network.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Child( Vlg_Man_t * p, Vlg_Call_t * c, Vlg_Mod_t * m, int Pos )
{
    int i, k, Id, Base = p->Base, Resume, Child;
    Vlg_Mod_t * pParent = p->pMod;
    if ( m->fActive )
        return Vlg_Error( p, Pos, "recursive instantiation of '%s'", m->pName );
    if ( p->Depth >= VLG_MAX_DEPTH )
        return Vlg_Error( p, Pos, "hierarchy exceeds %d levels", VLG_MAX_DEPTH );
    Vec_IntForEachEntry( &m->vPorts, Id, i )
        Vlg_AddPin( c, Abc_NamStr(m->pNames, Id), m->pSigs[Id].Kind == VLG_OUTPUT, Vlg_Width(m->pSigs+Id) );
    if ( !Vlg_Actuals(p, c, 0, m) )
        return 0;
    Resume = p->Pos;
    if ( m->nBits > VLG_MAX_BITS - p->nBits )
        return Vlg_Error( p, Pos, "flattened design exceeds %d bits", VLG_MAX_BITS );
    Child = Vlg_AllocBits( p, m->nBits );
    if ( Child < 0 )
        return 0;
    for ( i = 0; i < c->nPins; i++ )
    {
        Vlg_Pin_t * q = c->pPins + i;
        if ( q->Offset < 0 )
            continue;
        for ( k = 0; k < q->Width; k++ )
        {
            int Formal = Child + Vlg_Port(m, i)->Offset + k;
            int Actual = Vec_IntEntry( &c->vBits, q->Offset + k );
            int Out = q->fOut ? Actual : Formal;
            if ( !Vlg_Drive(p, Out, Pos) )
                return 0;
            p->pBits[Out].Alias = q->fOut ? Formal : Actual;
        }
    }
    p->Base = Child;
    if ( !Vlg_Elaborate(p, m) )
        return 0;
    p->Base = Base;
    p->pMod = pParent;
    p->End = Resume;
    Vlg_Next( p );
    return 1;
}

/**Function*************************************************************

  Synopsis    [Bounds the logic levels of a library gate.]

  Description [Counts the levels of the sum of products of the gate built
  from two-input gates one after another: the literals of the largest
  product and the products. This is what the conversion of a mapped
  network into an AIG can produce at most.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_GateLevels( Mio_Gate_t * g )
{
    char * pSop = Mio_GateReadSop( g ), * s;
    int nCubes = 0, nLits = 0, nLitsMax = 0;
    if ( pSop == NULL )
        return Abc_MaxInt( 1, Mio_GateReadPinNum(g) );
    for ( s = pSop; *s; s++ )
    {
        if ( *s == '\n' )
        {
            nCubes++;
            nLitsMax = Abc_MaxInt( nLitsMax, nLits );
            nLits = 0;
        }
        else if ( *s == ' ' )
        {
            // skip the output value of the cube
            while ( s[1] && s[1] != '\n' )
                s++;
        }
        else if ( *s == '0' || *s == '1' )
            nLits++;
    }
    return Abc_MaxInt( 1, Abc_MaxInt(0, nLitsMax-1) + Abc_MaxInt(0, nCubes-1) );
}

/**Function*************************************************************

  Synopsis    [Binds combinational cells in Mio input order, keeping twins adjacent.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Mapped( Vlg_Man_t * p, Vlg_Call_t * c, Mio_Gate_t * g, int Pos )
{
    Mio_Gate_t * h, * t = Mio_GateReadTwin(g);
    Mio_Pin_t * pin;
    int i, Out;
    Mio_GateForEachPin( g, pin )
        Vlg_AddPin( c, Mio_PinReadName(pin), 0, 1 );
    Vlg_AddPin( c, Mio_GateReadOutName(g), 1, 1 );
    if ( t )
        Vlg_AddPin( c, Mio_GateReadOutName(t), 1, 1 );
    for ( i = 0; i < c->nPins; i++ )
        if ( Vlg_FindPin(c, c->pPins[i].pName) != i )
            return Vlg_Error( p, Pos, "ambiguous library pin '%s'", c->pPins[i].pName );
    if ( !Vlg_Actuals(p, c, 1, NULL) )
        return 0;
    for ( h = g; h; h = h == g ? t : NULL )
    {
        Out = Vlg_Actual( c, Vlg_FindPin(c, Mio_GateReadOutName(h)) );
        if ( Out < 0 )
            continue;
        Vec_IntClear( &c->vFans );
        Mio_GateForEachPin( h, pin )
        {
            i = Vlg_FindPin( c, Mio_PinReadName(pin) );
            if ( i < 0 || c->pPins[i].fOut )
                return Vlg_Error( p, Pos, "incompatible pins on twin gates" );
            Vec_IntPush( &c->vFans, Vlg_Actual(c, i) );
        }
        if ( !Vlg_Gate(p, Out, Pos, h, &c->vFans, Vlg_GateLevels(h)) )
            return 0;
    }
    return 1;
}

/**Function*************************************************************

  Synopsis    [Finds the smallest library multiplexer and its pin order by truth table.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_FindMux( Vlg_Man_t * p )
{
    const int Masks[3] = { 0xAA, 0xCC, 0xF0 };
    Mio_Gate_t * g;
    int i, k;
    p->fMuxChecked = 1;
    Mio_LibraryForEachGate( p->pLib, g )
    {
        if ( Mio_GateReadPinNum(g) != 3 || Mio_GateReadTwin(g) )
            continue;
        if ( p->pMux && Mio_GateReadArea(g) >= Mio_GateReadArea(p->pMux) )
            continue;
        for ( i = 0; i < 3; i++ )
        for ( k = 0; k < 3; k++ )
            if ( i != k && (int)(Mio_GateReadTruth(g) & 255) ==
                 ((Masks[i] & Masks[k]) | (~Masks[i] & Masks[3-i-k])) )
            {
                p->pMux = g;
                p->iMux[i] = 0;
                p->iMux[k] = 1;
                p->iMux[3-i-k] = 2;
            }
    }
}

/**Function*************************************************************

  Synopsis    [Implements a multiplexer on the data path with library gates.]

  Description [Returns the bit of En ? T : F, or -1 after an error.
  A constant select needs no gate. Without a library multiplexer, uses
  three NAND2 gates, or two AND2 gates and an OR2 gate, and an inverter
  of the select.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Enable( Vlg_Man_t * p, Vlg_Call_t * c, int En, int T, int F, int Pos )
{
    Mio_Gate_t * g, * h;
    int i, Out, Inv, iSlot, Bits[3];
    Bits[0] = En;
    Bits[1] = T;
    Bits[2] = F;
    if ( En < 2 || T == F )
        return En ? T : F;
    if ( !p->fMuxChecked )
        Vlg_FindMux( p );
    if ( p->pMux )
    {
        Out = Vlg_AllocBits( p, 1 );
        Vec_IntClear( &c->vFans );
        for ( i = 0; i < 3; i++ )
            Vec_IntPush( &c->vFans, Bits[p->iMux[i]] );
        return Out >= 0 && Vlg_Gate(p, Out, Pos, p->pMux, &c->vFans, Vlg_GateLevels(p->pMux)) ? Out : -1;
    }
    g = h = Mio_LibraryReadNand2( p->pLib );
    if ( !g )
    {
        g = Mio_LibraryReadAnd2( p->pLib );
        h = Mio_LibraryReadOr2( p->pLib );
    }
    if ( !g || !h )
    {
        Vlg_Error( p, Pos, "the active library cannot implement a multiplexer on the data path" );
        return -1;
    }
    // instances that share a select net share its inverter (bits 0 and 1 are constants)
    iSlot = En % VLG_INV_CACHE;
    if ( p->InvIn[iSlot] != En )
    {
        Inv = Vlg_AllocBits( p, 1 );
        if ( Inv < 0 || !Vlg_Invert(p, Inv, En, Pos) )
            return -1;
        p->InvIn[iSlot] = En;
        p->InvOut[iSlot] = Inv;
    }
    Inv = p->InvOut[iSlot];
    Out = Vlg_AllocBits( p, 3 );
    if ( Out < 0 )
        return -1;
    for ( i = 0; i < 3; i++ )
    {
        Vec_IntClear( &c->vFans );
        Vec_IntPushTwo( &c->vFans, i == 0 ? En : i == 1 ? Inv : Out, i == 0 ? T : i == 1 ? F : Out+1 );
        if ( !Vlg_Gate(p, Out+i, Pos, i == 2 ? h : g, &c->vFans, 1) )
            return -1;
    }
    return Out+2;
}

/**Function*************************************************************

  Synopsis    [Finds the net and the value that keep a set or reset expression inactive.]

  Description [Recognizes one literal, possibly complemented. The expression
  is inactive if the net connected to its pin is the returned constant
  (bit 0 is the constant 0 and bit 1 is the constant 1). Without an
  expression, the bit is -1 (never active). Any other expression gives the
  bit -2 (considered active).]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_Inactive( Vlg_Call_t * c, char * pExpr, int * pBit, int * pValue )
{
    char Name[256];
    int fNeg = 0, n = 0, i;
    char * s = pExpr;
    *pBit = -1;
    *pValue = 0;
    if ( s == NULL )
        return;
    *pBit = -2;
    for ( ; *s == ' ' || *s == '\t' || *s == '(' || *s == '!'; s++ )
        fNeg ^= *s == '!';
    for ( ; isalnum((unsigned char)*s) || *s == '_' || *s == '$' || *s == '[' || *s == ']' || *s == '.'; s++ )
    {
        if ( n == (int)sizeof(Name)-1 )
            return;
        Name[n++] = *s;
    }
    for ( ; *s == ' ' || *s == '\t' || *s == ')' || *s == '\''; s++ )
        fNeg ^= *s == '\'';
    if ( *s )
        return;
    if ( n == 0 )
    {
        *pBit = -1;
        return;
    }
    Name[n] = 0;
    i = Vlg_FindPin( c, Name );
    if ( i < 0 || Vlg_Actual(c, i) < 0 )
        return;
    *pBit = Vlg_Actual( c, i );
    *pValue = fNeg;
}

/**Function*************************************************************

  Synopsis    [Creates one state bit even when only the complemented pin is used.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_State( Vlg_Man_t * p, Vlg_Call_t * c, Mio_Seq_t * s, int Pos )
{
    Vlg_Warn_t * w;
    int D = -1, Clock = -1, Q = -1, En = -1, Sel = -1, Alt = -1, i, iState = -1;
    int Ties[8] = { -1, 0, -1, 0, -1, 0, -1, -1 };
    char Role;
    if ( s->pError )
        return Vlg_Error( p, Pos, "cannot import '%s': %s", s->pName, s->pError );
    Vec_StrForEachEntry( &s->vRoles, Role, i )
        Vlg_AddPin( c, (char *)Vec_PtrEntry(&s->vPins, i), Role >= MIO_SEQ_Q, 1 );
    if ( !Vlg_Actuals(p, c, 1, NULL) )
        return 0;
    if ( s->fConst )
    {
        // a tie cell is wiring to a constant
        Vec_StrForEachEntry( &s->vRoles, Role, i )
        {
            int Out = Vlg_Actual( c, i );
            if ( Out < 0 )
                continue;
            if ( !Vlg_Drive(p, Out, Pos) )
                return 0;
            // bit 0 is the constant 0 and bit 1 is the constant 1
            p->pBits[Out].Alias = Role == MIO_SEQ_QN ? 2 - s->fConst : s->fConst - 1;
        }
        return 1;
    }
    Vec_StrForEachEntry( &s->vRoles, Role, i )
    {
        int Bit = Vlg_Actual( c, i );
        if ( Role == MIO_SEQ_D )
            D = Bit;
        if ( Role == MIO_SEQ_CLK )
            Clock = Bit;
        if ( Role == MIO_SEQ_EN )
            En = Bit;
        if ( Role == MIO_SEQ_SE )
            Sel = Bit;
        if ( Role == MIO_SEQ_SI )
            Alt = Bit;
        if ( Role == MIO_SEQ_Q && Bit >= 0 )
        {
            Q = Bit;
            iState = i;
        }
    }
    if ( Q < 0 )
        Q = Vlg_AllocBits( p, 1 );
    if ( Q < 0 )
        return 0;
    if ( s->fNegData )
    {
        int Inv = Vlg_AllocBits( p, 1 );
        if ( Inv < 0 || !Vlg_Invert(p, Inv, D, Pos) )
            return 0;
        D = Inv;
    }
    if ( En >= 0 )
        D = Vlg_Enable( p, c, En, s->fNegEnable ? Q : D, s->fNegEnable ? D : Q, Pos );
    if ( Sel >= 0 && Alt >= 0 && D >= 0 )
    {
        // The multiplexer in front of the state is kept as logic. With scan
        // disabled, a scan cell uses its functional data input only, which
        // changes nothing if the scan enable is tied off or both inputs are one net.
        if ( s->fScan && p->fNoScan )
        {
            Ties[4] = Sel;
            Ties[5] = s->fNegScan;
            Ties[6] = Alt;
            Ties[7] = D;
        }
        else if ( s->fNegScan )
            D = Vlg_Enable( p, c, Sel, D, Alt, Pos );
        else
            D = Vlg_Enable( p, c, Sel, Alt, D, Pos );
    }
    if ( D < 0 || !Vlg_Reg(p, Q, D, Pos) )
        return 0;
    w = Vlg_Clock( p, Clock, s->fNegClock, Pos, s );
    if ( s->fAsync )
    {
        Vlg_Inactive( c, s->pClear, Ties, Ties+1 );
        Vlg_Inactive( c, s->pPreset, Ties+2, Ties+3 );
    }
    if ( Ties[0] != -1 || Ties[2] != -1 || Ties[4] != -1 )
    {
        // A control can be tied off through a tie cell or an assignment that
        // comes later, so the instance is classified when the wiring is known.
        Vec_IntPush( &p->vTies, w->Id );
        Vec_IntPush( &p->vTies, p->iPath );
        Vec_IntPush( &p->vTies, Pos );
        for ( i = 0; i < 8; i++ )
            Vec_IntPush( &p->vTies, Ties[i] );
    }
    if ( s->fLatch )
        p->Approx |= VLG_APPROX_LATCH;
    Vec_StrForEachEntry( &s->vRoles, Role, i )
    {
        int Out = Vlg_Actual( c, i );
        if ( Out < 0 || Role < MIO_SEQ_Q )
            continue;
        if ( Role == MIO_SEQ_QN )
        {
            if ( !Vlg_Invert(p, Out, Q, Pos) )
                return 0;
        }
        else if ( i != iState )
        {
            if ( !Vlg_Drive(p, Out, Pos) )
                return 0;
            p->pBits[Out].Alias = Q;
        }
    }
    return 1;
}

/**Function*************************************************************

  Synopsis    [Identifies the two ABC LUT naming conventions.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_LutSize( char * pName )
{
    if ( strlen(pName) == 4 && (!strncmp(pName, "LUT", 3) || !strncmp(pName, "lut", 3)) &&
         pName[3] >= '2' && pName[3] <= '6' )
        return pName[3]-'0';
    return 0;
}

/**Function*************************************************************

  Synopsis    [Normalizes the vector and scalar forms of LUT actuals to I0 first.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_LutCall( Vlg_Man_t * p, Vlg_Call_t * c, int n, int fInit, word Truth, int Pos )
{
    int i, Out;
    if ( fInit )
    {
        const char * pNames[6] = { "I0", "I1", "I2", "I3", "I4", "I5" };
        Vlg_AddPin( c, "O", 1, 1 );
        for ( i = 0; i < n; i++ )
            Vlg_AddPin( c, pNames[i], 0, 1 );
    }
    else
    {
        Vlg_AddPin( c, "in", 0, n );
        Vlg_AddPin( c, "out", 1, 1 );
    }
    if ( p->pLib )
        return Vlg_Error( p, Pos, "LUTs require unmapped mode" );
    if ( !Vlg_Actuals(p, c, 0, NULL) )
        return 0;
    Out = Vlg_Actual( c, !fInit );
    if ( Out < 0 )
        return 1;
    Vec_IntClear( &c->vFans );
    for ( i = 0; i < n; i++ )
        Vec_IntPush( &c->vFans, fInit ? Vlg_Actual(c, i+1) : Vec_IntEntry(&c->vBits, c->pPins[0].Offset+n-i-1) );
    return Vlg_Lut( p, Truth, &c->vFans, Out, Pos );
}

/**Function*************************************************************

  Synopsis    [Recognizes the scalar Verilog primitives.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_PrimOp( Vlg_Man_t * p )
{
    if ( Vlg_Is(p, "and") )  return '&';
    if ( Vlg_Is(p, "nand") ) return -'&';
    if ( Vlg_Is(p, "or") )   return '|';
    if ( Vlg_Is(p, "nor") )  return -'|';
    if ( Vlg_Is(p, "xor") )  return '^';
    if ( Vlg_Is(p, "xnor") ) return -'^';
    if ( Vlg_Is(p, "buf") )  return 'b';
    if ( Vlg_Is(p, "not") )  return -'b';
    return 0;
}

/**Function*************************************************************

  Synopsis    [Reads a primitive with optional instance name and scalar terminals.]

  Description [The first terminal is the output. A buf or not primitive
  can have several outputs followed by one input, so each of its terminals
  that is followed by another one is read again as an output.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_PrimCall( Vlg_Man_t * p, Vlg_Call_t * c, int Op, int Pos )
{
    if ( !Vlg_Need(p, "(") )
        return 0;
    Vec_IntClear( &c->vFans );
    do
    {
        int Start = p->Pos, fOut = !Vec_IntSize(&c->vFans);
        if ( !Vlg_Value(p, &c->vTemp, fOut) )
            return 0;
        if ( !fOut && abs(Op) == 'b' && Vlg_Is(p, ",") )
        {
            // another output of a buf or not primitive
            fOut = 1;
            p->End = Start;
            Vlg_Next( p );
            if ( !Vlg_Value(p, &c->vTemp, 1) )
                return 0;
        }
        if ( Vec_IntSize(&c->vTemp) != 1 )
            return Vlg_Error( p, Pos, "primitive terminals must be scalar" );
        if ( fOut && p->pBits[Vec_IntEntry(&c->vTemp, 0)].fReg )
            return Vlg_Error( p, Pos, "primitive output cannot drive a reg" );
        Vec_IntPush( &c->vFans, Vec_IntEntry(&c->vTemp, 0) );
    }
    while ( Vlg_Take(p, ",") );
    return Vlg_Need(p, ")") && Vlg_Primitive(p, Op, &c->vFans, Pos);
}

/**Function*************************************************************

  Synopsis    [Resolves the cell type, checks parameters and records the instance path.]

  Description [Reads one instantiation statement, which can list several
  instances of the same type separated by commas. The parameters of an
  ABC LUT apply to all of them.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Instance( Vlg_Man_t * p, Vlg_Call_t * c )
{
    int Pos = p->Pos, Id = Abc_NamStrFind(p->pTypes, p->Word);
    Vlg_Mod_t * m = (Vlg_Mod_t *)Vec_PtrGetEntry(&p->vMods, Id);
    Mio_Seq_t * s = p->pLib ? Mio_SeqLookup(p->pLib, p->Word) : NULL;
    Mio_Gate_t * g = p->pLib ? Mio_LibraryReadGateByName(p->pLib, p->Word, NULL) : NULL;
    int Op = Vlg_PrimOp(p), n = Vlg_LutSize(p->Word), fInit = p->Word[0] == 'L';
    int Parent = p->iPath, fParam, PosParam, fFirst = 1, ok;
    word Truth = 0;
    // An unescaped keyword is the primitive. A module or a cell with this name is written escaped.
    if ( Op )
    {
        m = NULL;
        s = NULL;
        g = NULL;
    }
    if ( !Id )
        return Vlg_Error( p, Pos, "unexpected instance type '%s'", p->Word );
    Vlg_Next( p );
    PosParam = p->Pos;
    fParam = Vlg_Take( p, "#" );
    if ( fParam )
    {
        int fNamed;
        // a delay is a number, or a list on a primitive
        if ( Op || !Vlg_Is(p, "(") )
            return Vlg_Error( p, PosParam, "delays are unsupported" );
        if ( !n || (m && !m->nLut) || g || s )
            return Vlg_Error( p, Pos, "only ABC LUT parameters are supported" );
        if ( !Vlg_Need(p, "(") )
            return 0;
        fNamed = Vlg_Take( p, "." );
        if ( fNamed && (!Vlg_Need(p, fInit ? "INIT" : "TT") || !Vlg_Need(p, "(")) )
            return 0;
        if ( !Vlg_LutNumber(p, &Truth, 1 << n) || (fNamed && !Vlg_Need(p, ")")) || !Vlg_Need(p, ")") )
            return 0;
    }
    else if ( (m && m->nLut) || (!m && !g && !s && n) )
        return Vlg_Error( p, Pos, "missing LUT truth table" );
    do
    {
        c->nPins = 0;
        // the diagnostics of a later instance of the statement point to that instance
        if ( !fFirst )
            Pos = p->Pos;
        if ( ++p->nInstances > VLG_MAX_BITS )
            return Vlg_Error( p, Pos, "excessive hierarchy expansion" );
        if ( Vlg_Id(p) )
        {
            // record the occurrence; its hierarchical name is printed on demand
            p->iPath = Vec_IntSize( &p->vInsts ) / 3;
            Vec_IntPush( &p->vInsts, Parent );
            Vec_IntPush( &p->vInsts, p->Pos + (p->Token == VLG_ESC) );
            Vec_IntPush( &p->vInsts, (int)strlen(p->Word) );
            Vlg_Next( p );
        }
        else if ( !Op )
            return Vlg_Error( p, p->Pos, "expected an instance name" );
        if ( fFirst && (m != NULL) + (s != NULL) + (g != NULL) + (Op != 0) > 1 )
            return Vlg_Error( p, Pos, "ambiguous cell or module '%s'", Abc_NamStr(p->pTypes, Id) );
        if ( fFirst && !m && !s && !g && !Op && !n )
            return Vlg_Error( p, Pos, "unknown or unsupported module or cell '%s'%s", Abc_NamStr(p->pTypes, Id),
                !p->pLib ? " (use -m for a loaded library)" : Mio_SeqCount(p->pLib) ? "" :
                " (the current library has no descriptions of state or tie cells)" );
        fFirst = 0;
        if ( Op )
            ok = Vlg_PrimCall( p, c, Op, Pos );
        else if ( fParam )
            ok = Vlg_LutCall( p, c, n, fInit, Truth, Pos );
        else if ( m )
            ok = Vlg_Child( p, c, m, Pos );
        else if ( s )
            ok = Vlg_State( p, c, s, Pos );
        else
            ok = Vlg_Mapped( p, c, g, Pos );
        p->iPath = Parent;
    }
    while ( ok && Vlg_Take(p, ",") );
    return ok && Vlg_Need( p, ";" );
}

/**Function*************************************************************

  Synopsis    [Reads a single assignment of the requested kind.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Assign( Vlg_Man_t * p, Vlg_Call_t * c, int Mode )
{
    int Pos = p->Pos;
    if ( Vlg_Is(p, "#") )
        return Vlg_Error( p, p->Pos, "delays are unsupported" );
    if ( !Vlg_Value(p, &c->vBits, 1) )
        return 0;
    if ( !(Mode == 2 && Vlg_Take(p, "=")) && !Vlg_Need(p, Mode ? "<=" : "=") )
        return 0;
    if ( Vlg_Is(p, "#") )
        return Vlg_Error( p, p->Pos, "delays are unsupported" );
    if ( !Vlg_Value(p, &c->vTemp, 0) || !Vlg_Connect(p, &c->vBits, &c->vTemp, Pos, Mode) )
        return 0;
    return 1;
}

/**Function*************************************************************

  Synopsis    [Reads one clocked or constant initialization block.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Block( Vlg_Man_t * p, Vlg_Call_t * c )
{
    int Pos = p->Pos, fBegin, fInit = Vlg_Is(p, "initial"), nRegs = Abc_NtkLatchNum(p->pNtk);
    Vlg_Next( p );
    if ( !fInit )
    {
        int fNeg;
        if ( !Vlg_Need(p, "@") || !Vlg_Need(p, "(") )
            return 0;
        fNeg = Vlg_Take( p, "negedge" );
        if ( !fNeg && !Vlg_Need(p, "posedge") )
            return 0;
        if ( !Vlg_Value(p, &c->vTemp, 0) || !Vlg_Need(p, ")") )
            return 0;
        if ( Vec_IntSize(&c->vTemp) != 1 )
            return Vlg_Error( p, Pos, "expected a scalar clock" );
        Vlg_Clock( p, Vec_IntEntry(&c->vTemp, 0), fNeg, Pos, NULL );
    }
    fBegin = Vlg_Take( p, "begin" );
    do
    {
        if ( !Vlg_Assign(p, c, fInit ? 2 : 1) || !Vlg_Need(p, ";") )
            return 0;
    }
    while ( fBegin && !Vlg_Is(p, "end") );
    // the clock record of the block counts its registers
    if ( !fInit )
        Vec_IntWriteEntry( &p->vClocks, Vec_IntSize(&p->vClocks)-1, Abc_NtkLatchNum(p->pNtk) - nRegs );
    return !fBegin || Vlg_Need(p, "end");
}

/**Function*************************************************************

  Synopsis    [Elaborates a module occurrence without creating intermediate networks.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Elaborate( Vlg_Man_t * p, Vlg_Mod_t * m )
{
    Vlg_Call_t c = {0};
    int i, k, ok = 0;
    m->fActive = 1;
    m->fUsed = 1;
    p->Depth++;
    p->pMod = m;
    p->End = m->Body;
    Vlg_Next( p );
    for ( i = 1; i < Abc_NamObjNumMax(m->pNames); i++ )
    {
        Vlg_Sig_t * s = m->pSigs + i;
        if ( s->Kind == VLG_INST )
            continue;
        for ( k = 0; k < Vlg_Width(s); k++ )
            p->pBits[p->Base+s->Offset+k].fReg = s->fReg;
    }
    while ( !p->fError && !Vlg_Is(p, "endmodule") )
    {
        if ( Vlg_DeclStart(p) )
        {
            if ( !Vlg_Decl(p, 1) )
                goto cleanup;
        }
        else if ( Vlg_Take(p, "assign") )
        {
            do
            {
                if ( !Vlg_Assign(p, &c, 0) )
                    goto cleanup;
            }
            while ( Vlg_Take(p, ",") );
            if ( !Vlg_Need(p, ";") )
                goto cleanup;
        }
        else if ( Vlg_Is(p, "always") || Vlg_Is(p, "initial") )
        {
            if ( !Vlg_Block(p, &c) )
                goto cleanup;
        }
        else
        {
            if ( !Vlg_Id(p) )
            {
                Vlg_Error( p, p->Pos, "expected a structural statement" );
                goto cleanup;
            }
            if ( p->Token == VLG_ID && Vlg_Keyword(p->Word) && !Vlg_PrimOp(p) )
            {
                Vlg_Error( p, p->Pos, "unsupported construct '%s'", p->Word );
                goto cleanup;
            }
            if ( !Vlg_Instance(p, &c) )
                goto cleanup;
        }
    }
    for ( i = 1; i < Abc_NamObjNumMax(m->pNames); i++ )
    {
        Vlg_Sig_t * s = m->pSigs + i;
        if ( s->Kind == VLG_INST )
            continue;
        for ( k = 0; k < Vlg_Width(s); k++ )
        {
            Vlg_Bit_t * b = p->pBits + p->Base + s->Offset + k;
            if ( b->fDriven )
                continue;
            // an output of a child needs a driver only if the parent reads it
            if ( b->Use || b->Init || (s->Kind == VLG_OUTPUT && p->Depth == 1) )
            {
                if ( s->Left == VLG_SCALAR )
                    Vlg_Error( p, b->Use ? b->Use-1 : s->Pos, "undriven signal '%s'", Abc_NamStr(m->pNames, i) );
                else
                    Vlg_Error( p, b->Use ? b->Use-1 : s->Pos, "undriven signal '%s[%d]'", Abc_NamStr(m->pNames, i),
                        s->Left + (s->Left >= s->Right ? -k : k) );
                goto cleanup;
            }
            // remember the declaration and the declared index for a diagnostic at the end of the import
            b->Pos = s->Pos;
            b->iPath = p->iPath;
            b->First = s->Left == VLG_SCALAR ? VLG_SCALAR : s->Left + (s->Left >= s->Right ? -k : k);
        }
    }
    ok = !p->fError;
cleanup:
    m->fActive = 0;
    p->Depth--;
    ABC_FREE( c.pPins );
    Vec_IntErase( &c.vBits );
    Vec_IntErase( &c.vTemp );
    Vec_IntErase( &c.vFans );
    return ok;
}

////////////////////////////////////////////////////////////////////////
///                       END OF FILE                                ///
////////////////////////////////////////////////////////////////////////

ABC_NAMESPACE_IMPL_END

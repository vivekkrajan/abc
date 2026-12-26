/**CFile****************************************************************

  FileName    [vlgExpr.c]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [Structural Verilog reader.]

  Synopsis    [Wiring, scalar expressions and ABC LUT truth tables.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - December 25, 2026.]

  Revision    [$Id: vlgExpr.c,v 1.00 2026/12/25 00:00:00 alanmi Exp $]

***********************************************************************/

#include "vlgInt.h"

ABC_NAMESPACE_IMPL_START


////////////////////////////////////////////////////////////////////////
///                        DECLARATIONS                              ///
////////////////////////////////////////////////////////////////////////

// Properties of the context-determined part of a scalar operand. A bare 0 or 1
// is a 32-bit constant, so its upper bits can make a truth value differ from
// the least significant bit, which is the only bit the reader evaluates.
#define VLG_WIDE           1    // contains a bare 0 or 1
#define VLG_INV            2    // contains ~, ~^ or ^~
#define VLG_SEXT           4    // contains a signed one-bit literal with value 1

// Distinct inputs of a node found by linear search before the index is used.
#define VLG_SUPP_LINEAR   32

// Runs of one associative operator (&, |, ^) with more operands are built as
// balanced trees. Shorter runs keep the structure of the source.
#define VLG_BALANCE      512


// Every pending construct of the expression parser occupies four entries of
// p->vStack: the type with the operator data, the start of the operand in the
// result vector, the source position and a saved operand (for a concatenation,
// the source position and the start of its current element).
#define VLG_FRAME          4

enum { VLG_F_PAREN = 1, VLG_F_BRACE, VLG_F_UNARY, VLG_F_BINARY, VLG_F_COND, VLG_F_COLON };

////////////////////////////////////////////////////////////////////////
///                     FUNCTION DEFINITIONS                         ///
////////////////////////////////////////////////////////////////////////

/**Function*************************************************************

  Synopsis    [Checks for a one-character symbol token.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static inline int Vlg_Sym( Vlg_Man_t * p, char c )
{
    return p->Token == VLG_SYM && p->Word[0] == c && !p->Word[1];
}

/**Function*************************************************************

  Synopsis    [Decodes two-state literals, building the result MSB first.]

  Description [A bare 0 or 1 is one bit and sets VLG_WIDE in the flags.
  The optional signed marker (4'sb0101) does not change the bits. A signed
  one-bit literal with value 1 sets VLG_SEXT. The flags may be NULL.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Number( Vlg_Man_t * p, Vec_Int_t * v, int * pFlags )
{
    char * s = p->Word, * t;
    int Width = 0, Shift, nBits = 0, fSigned = 0, Start = Vec_IntSize(v);
    if ( p->Token != VLG_NUM )
        return Vlg_Error( p, p->Pos, "expected a constant literal" );
    if ( !strcmp(s, "0") || !strcmp(s, "1") )
    {
        Vec_IntPush( v, *s-'0' );
        if ( pFlags )
            *pFlags = VLG_WIDE;
        Vlg_Next( p );
        return 1;
    }
    while ( isdigit((unsigned char)*s) && Width <= VLG_MAX_WIDTH )
        Width = Width * 10 + (*s++ - '0');
    if ( Width > VLG_MAX_WIDTH )
    {
        // the digits are a width only if a base follows them
        while ( isdigit((unsigned char)*s) )
            s++;
        if ( *s == '\'' )
            return Vlg_Error( p, p->Pos, "constant exceeds the expression width limit" );
        return Vlg_Error( p, p->Pos, "expected a sized two-state value or 0/1" );
    }
    if ( !Width || *s++ != '\'' || !*s )
        return Vlg_Error( p, p->Pos, "expected a sized two-state value or 0/1" );
    if ( *s == 's' || *s == 'S' )
    {
        fSigned = 1;
        s++;
    }
    switch ( tolower((unsigned char)*s) )
    {
    case 'h': Shift = 4; break;
    case 'o': Shift = 3; break;
    case 'b': Shift = 1; break;
    case 'd': Shift = 0; break;
    default: return Vlg_Error( p, p->Pos, "expected a binary, octal, decimal or hexadecimal literal" );
    }
    // The scanner ends a literal before '?', which is a digit here unless
    // decimal digits precede it.
    if ( p->pText[p->End] == '?' && (Shift || !s[1]) )
        return Vlg_Error( p, p->Pos, "x, z and ? digits are unsupported in '%s?'", p->Word );
    if ( Start > VLG_MAX_WIDTH-Width )
        return Vlg_Error( p, p->Pos, "constant exceeds the expression width limit" );
    s++;
    Vec_IntFillExtra( v, Start+Width, 0 );
    if ( !Shift )
    {
        // Decimal constants can be wider than a machine word.
        for ( t = s; *t; t++ )
        {
            int i, Carry;
            if ( *t == '_' )
                continue;
            if ( strchr("xXzZ", *t) )
                return Vlg_Error( p, p->Pos, "x, z and ? digits are unsupported in '%s'", p->Word );
            if ( !isdigit((unsigned char)*t) )
                return Vlg_Error( p, p->Pos, "invalid decimal literal '%s'", p->Word );
            Carry = *t-'0';
            for ( i = 0; i < nBits || Carry; i++ )
            {
                int j = Start+Width-1-i;
                if ( j < Start )
                    return Vlg_Error( p, p->Pos, "value exceeds the declared width" );
                Carry += 10 * Vec_IntEntry(v, j);
                Vec_IntWriteEntry( v, j, Carry & 1 );
                Carry >>= 1;
            }
            nBits = Abc_MaxInt( 1, i );
        }
    }
    else
    {
        for ( t = s + strlen(s); t > s; )
        {
            int i, Digit, c = tolower((unsigned char)*--t);
            if ( c == '_' )
                continue;
            if ( c == 'x' || c == 'z' )
                return Vlg_Error( p, p->Pos, "x, z and ? digits are unsupported in '%s'", p->Word );
            if ( !isxdigit(c) )
                return Vlg_Error( p, p->Pos, "expected a two-state value, found '%s'", p->Word );
            Digit = isdigit(c) ? c-'0' : c-'a'+10;
            if ( Digit >= (1 << Shift) )
                return Vlg_Error( p, p->Pos, "invalid digit in '%s'", p->Word );
            for ( i = 0; i < Shift; i++, nBits++ )
                if ( (Digit >> i) & 1 )
                {
                    if ( nBits >= Width )
                        return Vlg_Error( p, p->Pos, "value exceeds the declared width" );
                    Vec_IntWriteEntry( v, Start+Width-1-nBits, 1 );
                }
        }
    }
    if ( nBits == 0 )
        return Vlg_Error( p, p->Pos, "empty constant" );
    // A signed one-bit 1 is -1 and extends to ones next to a bare constant.
    if ( pFlags )
        *pFlags = fSigned && Width == 1 && Vec_IntEntry(v, Start) ? VLG_SEXT : 0;
    Vlg_Next( p );
    return 1;
}

/**Function*************************************************************

  Synopsis    [Reads one LUT truth table, including split hexadecimal literals.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_LutNumber( Vlg_Man_t * p, word * pTruth, int Width )
{
    Vec_Int_t v = {0};
    int i, Bit, fConcat = Vlg_Take( p, "{" ), ok = 0;
    *pTruth = 0;
    do
    {
        // a bare 0 or 1 is 32 bits wide, and all its bits belong to the concatenation
        if ( fConcat && p->Token == VLG_NUM && (!strcmp(p->Word, "0") || !strcmp(p->Word, "1")) )
        {
            Vlg_Error( p, p->Pos, "an unsized constant in a concatenation is ambiguous here; write 1'b0 or 1'b1" );
            goto cleanup;
        }
        if ( !Vlg_Number(p, &v, NULL) )
            goto cleanup;
        if ( Vec_IntSize(&v) > Width )
            break;
    }
    while ( fConcat && Vlg_Take(p, ",") );
    if ( Vec_IntSize(&v) != Width )
    {
        Vlg_Error( p, p->Pos, "expected %d truth-table bits, got %d", Width, Vec_IntSize(&v) );
        goto cleanup;
    }
    Vec_IntForEachEntry( &v, Bit, i )
        *pTruth = (*pTruth << 1) | Bit;
    ok = !fConcat || Vlg_Need(p, "}");
cleanup:
    Vec_IntErase( &v );
    return ok;
}

/**Function*************************************************************

  Synopsis    [Appends an identifier, bit or fixed part-select in significance order.]

  Description [Unescaped keywords are never declared, so a declared name can
  be a keyword only if its declaration was escaped. The keyword search runs
  only in that case and when the lookup fails.]

  SideEffects [Marks the bits of a right-hand-side reference as used.]

  SeeAlso     []

***********************************************************************/
static int Vlg_Reference( Vlg_Man_t * p, Vec_Int_t * v, int fLhs )
{
    Vlg_Mod_t * m = p->pMod;
    int Pos = p->Pos, Id = Abc_NamStrFind(m->pNames, p->Word);
    Vlg_Sig_t * s = (Id > 0 && m->pSigs[Id].Kind != VLG_INST) ? m->pSigs + Id : NULL;
    int i, a, b, First, Width;
    if ( p->Token == VLG_ID && (p->Word[0] == '$' || ((!s || p->pText[s->Pos] == '\\') && Vlg_Keyword(p->Word))) )
        return Vlg_Error( p, Pos, "expected a signal identifier, found '%s'", p->Word );
    if ( s == NULL )
        return Vlg_Error( p, Pos, "undeclared signal '%s'", p->Word );
    if ( fLhs && s->Kind == VLG_INPUT )
        return Vlg_Error( p, Pos, "cannot drive input '%s'", p->Word );
    Vlg_Next( p );
    a = s->Left;
    b = s->Right;
    if ( Vlg_Sym(p, '[') )
    {
        Vlg_Next( p );
        if ( !Vlg_Index(p, &a) )
            return 0;
        b = a;
        if ( Vlg_Sym(p, ':') )
        {
            Vlg_Next( p );
            if ( !Vlg_Index(p, &b) )
                return 0;
        }
        if ( !Vlg_Need(p, "]") )
            return 0;
        if ( s->Left == VLG_SCALAR || (s->Left >= s->Right ?
              (a > s->Left || b < s->Right || a < b) : (a < s->Left || b > s->Right || a > b)) )
            return Vlg_Error( p, Pos, "invalid selection [%d:%d] of '%s'", a, b, Abc_NamStr(m->pNames, Id) );
    }
    First = p->Base + s->Offset + abs(a-s->Left);
    Width = abs(a-b)+1;
    if ( Vec_IntSize(v) > VLG_MAX_WIDTH-Width )
        return Vlg_Error( p, Pos, "expression exceeds the width limit" );
    for ( i = First; i < First+Width; i++ )
    {
        Vec_IntPush( v, i );
        if ( !fLhs )
            p->pBits[i].Use = Pos+1;
    }
    return 1;
}

/**Function*************************************************************

  Synopsis    [Gives binary operators their Verilog precedence.]

  Description [Returns 0 if the token is not a supported binary operator.
  Unary operators bind tighter than all binary operators.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Prec( Vlg_Man_t * p )
{
    if ( p->Token != VLG_SYM )
        return 0;
    switch ( p->Word[0] )
    {
    case '?': return 1;
    case '|': return p->Word[1] ? 2 : 4;
    case '&': return p->Word[1] ? 3 : 6;
    case '^': return 5;
    case '~': return p->Word[1] == '^' ? 5 : 0;
    }
    return 0;
}

/**Function*************************************************************

  Synopsis    [Encodes a temporary scalar operation using negative references.]

  Description [Returns the reference, or 0 after an error.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Op( Vlg_Man_t * p, int Op, int a, int b, int c )
{
    int Ref = -1-Vec_IntSize(&p->vOps);
    if ( Vec_IntSize(&p->vOps) >= VLG_MAX_BITS )
        return Vlg_Error( p, p->Pos, "too many expression operators" );
    Vec_IntPush( &p->vOps, Op );
    Vec_IntPush( &p->vOps, a );
    Vec_IntPush( &p->vOps, b );
    Vec_IntPush( &p->vOps, c );
    return Ref;
}

/**Function*************************************************************

  Synopsis    [Pushes a frame of the expression parser.]

  Description [Bounds the stack, like the operation records, by VLG_MAX_BITS
  entries, which allows more than four million pending constructs.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static inline int Vlg_FramePush( Vlg_Man_t * p, int Type, int Rank, int Op, int Flags, int Start, int Pos, int Arg )
{
    if ( Vec_IntSize(&p->vStack) >= VLG_MAX_BITS )
        return Vlg_Error( p, p->Pos, "expression nesting exceeds %d levels", VLG_MAX_BITS / VLG_FRAME );
    Vec_IntPush( &p->vStack, Type | (Flags << 4) | (Rank << 8) | (Op << 12) );
    Vec_IntPush( &p->vStack, Start );
    Vec_IntPush( &p->vStack, Pos );
    Vec_IntPush( &p->vStack, Arg );
    return 1;
}

/**Function*************************************************************

  Synopsis    [Checks that the truth value of an operand is its least significant bit.]

  Description [Applies to the operands of !, && and || and to the condition
  of ?:. The upper bits of an operand containing a bare 0 or 1 are zero unless
  an inversion or a sign extension makes them one.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Truth( Vlg_Man_t * p, int Flags, int Pos )
{
    if ( !(Flags & VLG_WIDE) || !(Flags & (VLG_INV | VLG_SEXT)) )
        return 1;
    if ( Flags & VLG_INV )
        return Vlg_Error( p, Pos, "an unsized constant under ~ or ~^ in a logical operand is ambiguous here; write 1'b0 or 1'b1" );
    return Vlg_Error( p, Pos, "an unsized constant with a signed literal in a logical operand is ambiguous here; write 1'b0 or 1'b1" );
}

/**Function*************************************************************

  Synopsis    [Reports an unsupported operator or consumes a required token.]

  Description [With a NULL token, only checks for an unsupported operator.
  This is called where an operand has ended, so an equality sign here can
  only start an equality operator.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_ExprNeed( Vlg_Man_t * p, const char * pStr )
{
    if ( p->Token == VLG_SYM && p->Word[0] && strchr("+-*/%<>", p->Word[0]) )
        return Vlg_Error( p, p->Pos, "unsupported operator '%s' in structural expression", p->Word );
    // the scanner returns the characters of == != === !== one by one
    if ( p->Token == VLG_SYM && (p->Word[0] == '=' || p->Word[0] == '!') && !p->Word[1] && p->pText[p->End] == '=' )
        return Vlg_Error( p, p->Pos, "unsupported operator '%s=%s' in structural expression", p->Word, p->pText[p->End+1] == '=' ? "=" : "" );
    return pStr == NULL || Vlg_Need( p, pStr );
}

/**Function*************************************************************

  Synopsis    [Completes pending constructs after an operand has been read.]

  Description [The operand is at the end of v and its flags are in *pFlags.
  Returns 0 after an error, 1 if another operand must be read, and 2 if the
  expression ends at the current token.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Reduce( Vlg_Man_t * p, Vec_Int_t * v, int fLhs, int Base, int * pFlags )
{
    Vec_Int_t * vStack = &p->vStack;
    while ( 1 )
    {
        int nStack = Vec_IntSize( vStack );
        int * pFrame = nStack ? Vec_IntArray(vStack) + nStack - VLG_FRAME : NULL;
        int Type = pFrame ? pFrame[0] & 15 : 0;
        int Rank = pFrame ? (pFrame[0] >> 8) & 15 : 0;
        int Op = pFrame ? (pFrame[0] >> 12) & 0xFF : 0;
        int Start = !pFrame ? Base : Type == VLG_F_BRACE ? pFrame[3] : pFrame[1];
        int Prec = Type == VLG_F_UNARY ? 7 : Type == VLG_F_BINARY ? Rank + 1 : 1;
        int Next = fLhs ? 0 : Vlg_Prec( p ), Ref;
        if ( Next >= Prec )
        {
            // The operator takes the completed operand as its left operand.
            int Pos = p->Pos, Code = Next == 5 && p->Word[1] ? '=' : p->Word[0];
            if ( p->pLib )
                return Vlg_Error( p, Pos, "mapped input supports wiring and scalar inversion only" );
            Vlg_Next( p );
            if ( Vec_IntSize(v) != Start+1 )
                return Vlg_Error( p, Pos, "word-level operations are unsupported" );
            if ( Next <= 3 && !Vlg_Truth(p, *pFlags, Pos) )
                return 0;
            return Vlg_FramePush( p, Next == 1 ? VLG_F_COND : VLG_F_BINARY, Next, Code, *pFlags, Start, Pos, Vec_IntPop(v) );
        }
        if ( pFrame == NULL )
            return 2;
        if ( Type == VLG_F_PAREN )
        {
            if ( !Vlg_ExprNeed(p, ")") )
                return 0;
        }
        else if ( Type == VLG_F_BRACE )
        {
            if ( Vlg_Sym(p, '{') )
                return Vlg_Error( p, p->Pos, "replication is unsupported" );
            // an operand with a bare 0 or 1 is 32 bits wide, and all its bits belong to the concatenation
            if ( *pFlags & VLG_WIDE )
                return Vlg_Error( p, pFrame[2], "an unsized constant in a concatenation is ambiguous here; write 1'b0 or 1'b1" );
            if ( Vlg_Sym(p, ',') )
            {
                Vlg_Next( p );
                pFrame[2] = p->Pos;
                pFrame[3] = Vec_IntSize( v );
                return 1;
            }
            if ( fLhs ? !Vlg_Need(p, "}") : !Vlg_ExprNeed(p, "}") )
                return 0;
            *pFlags = 0;
        }
        else if ( Type == VLG_F_UNARY )
        {
            if ( Vec_IntSize(v) != Start+1 )
                return Vlg_Error( p, p->Pos, "inversion requires a scalar operand" );
            if ( Op == '!' && !Vlg_Truth(p, *pFlags, pFrame[2]) )
                return 0;
            *pFlags = Op == '!' ? 0 : (*pFlags | VLG_INV);
            Ref = Vlg_Op( p, '~', Vec_IntPop(v), 0, 0 );
            if ( Ref == 0 )
                return 0;
            Vec_IntPush( v, Ref );
        }
        else if ( Type == VLG_F_BINARY )
        {
            if ( Vec_IntSize(v) != Start+1 )
                return Vlg_Error( p, pFrame[2], "operator requires scalar operands" );
            if ( Rank <= 3 && !Vlg_Truth(p, *pFlags, pFrame[2]) )
                return 0;
            if ( Rank <= 3 )
                *pFlags = 0;
            else
                *pFlags |= ((pFrame[0] >> 4) & 15) | (Op == '=' ? VLG_INV : 0);
            Ref = Vlg_Op( p, Op, pFrame[3], Vec_IntPop(v), 0 );
            if ( Ref == 0 )
                return 0;
            Vec_IntPush( v, Ref );
        }
        else if ( Type == VLG_F_COND )
        {
            int Pos = pFrame[2], b;
            if ( Vec_IntSize(v) != Start+1 )
                return Vlg_Error( p, Pos, "operator requires scalar operands" );
            b = Vec_IntPop( v );
            if ( !Vlg_ExprNeed(p, ":") )
                return 0;
            // The condition stays in the frame below; it does not affect the flags.
            return Vlg_FramePush( p, VLG_F_COLON, 1, '?', *pFlags, Start, Pos, b );
        }
        else
        {
            int * pCond = pFrame - VLG_FRAME;
            if ( Vec_IntSize(v) != Start+1 )
                return Vlg_Error( p, pFrame[2], "conditional requires scalar operands" );
            *pFlags |= (pFrame[0] >> 4) & 15;
            Ref = Vlg_Op( p, '?', pCond[3], pFrame[3], Vec_IntPop(v) );
            if ( Ref == 0 )
                return 0;
            Vec_IntPush( v, Ref );
            nStack -= VLG_FRAME;
        }
        Vec_IntShrink( vStack, nStack - VLG_FRAME );
    }
    return 0;
}

/**Function*************************************************************

  Synopsis    [Parses expressions while allowing vectors only for wiring.]

  Description [Operator precedence parsing with an explicit stack instead of
  recursion (see Vlg_FramePush for its bound). Unary ~ and ! bind tightest, then
  &, then ^ ~^ ^~, then |, then &&, then ||, then the right-associative ?:.
  In the left-hand-side mode, only identifiers, selects and concatenations
  are accepted.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_Expr( Vlg_Man_t * p, Vec_Int_t * v, int fLhs )
{
    int Base = Vec_IntSize( v ), Flags = 0, Status;
    Vec_IntClear( &p->vStack );
    while ( 1 )
    {
        int Start = Vec_IntSize( v );
        if ( Start >= VLG_MAX_WIDTH )
            return Vlg_Error( p, p->Pos, "expression exceeds the width limit" );
        if ( Vlg_Sym(p, '{') )
        {
            if ( !Vlg_FramePush(p, VLG_F_BRACE, 0, 0, 0, Start, p->Pos, Start) )
                return 0;
            Vlg_Next( p );
            // the frame keeps the source position of the current element
            Vec_IntWriteEntry( &p->vStack, Vec_IntSize(&p->vStack) - 2, p->Pos );
            continue;
        }
        if ( Vlg_Id(p) )
        {
            if ( !Vlg_Reference(p, v, fLhs) )
                return 0;
            Flags = 0;
        }
        else if ( fLhs )
            return Vlg_Error( p, p->Pos, "expected a writable signal or concatenation" );
        else if ( Vlg_Sym(p, '(') || Vlg_Sym(p, '~') || Vlg_Sym(p, '!') )
        {
            if ( !Vlg_FramePush(p, p->Word[0] == '(' ? VLG_F_PAREN : VLG_F_UNARY, 0, p->Word[0], 0, Start, p->Pos, 0) )
                return 0;
            Vlg_Next( p );
            continue;
        }
        else if ( p->Token == VLG_NUM )
        {
            int nStack = Vec_IntSize( &p->vStack );
            if ( nStack && (Vec_IntEntry(&p->vStack, nStack - VLG_FRAME) & 15) == VLG_F_BRACE )
            {
                char * s = p->pText + p->End;
                while ( isspace((unsigned char)*s) )
                    s++;
                if ( *s == '{' )
                    return Vlg_Error( p, p->Pos, "replication is unsupported" );
            }
            if ( !Vlg_Number(p, v, &Flags) )
                return 0;
        }
        else
        {
            if ( p->Token == VLG_SYM && p->Word[0] && strchr("&|^", p->Word[0]) )
                return Vlg_Error( p, p->Pos, "unsupported reduction operator '%s' in structural expression", p->Word );
            return Vlg_Error( p, p->Pos, "expected a scalar expression, found '%s'", p->Word );
        }
        Status = Vlg_Reduce( p, v, fLhs, Base, &Flags );
        if ( Status != 1 )
            return Status == 2;
    }
    return 0;
}

/**Function*************************************************************

  Synopsis    [Returns a local-function variable, sharing repeated occurrences.]

  Description [Linear search is used for up to VLG_SUPP_LINEAR inputs. A
  wider node uses p->vSuppMap, which maps a bit to its variable plus one.]

  SideEffects [Adds a new input to p->vSupp.]

  SeeAlso     []

***********************************************************************/
static Hop_Obj_t * Vlg_Var( Vlg_Man_t * p, int Bit )
{
    Hop_Man_t * h = (Hop_Man_t *)p->pNtk->pManFunc;
    int i, k, nSupp = Vec_IntSize( &p->vSupp );
    if ( Bit < 2 )
        return Hop_NotCond( Hop_ManConst1(h), !Bit );
    if ( nSupp > VLG_SUPP_LINEAR )
    {
        if ( Bit >= Vec_IntSize(&p->vSuppMap) )
            Vec_IntFillExtra( &p->vSuppMap, Abc_MaxInt(p->nBits, Bit+1), 0 );
        i = Vec_IntEntry( &p->vSuppMap, Bit ) - 1;
        if ( i < 0 )
        {
            i = nSupp;
            Vec_IntPush( &p->vSupp, Bit );
            Vec_IntWriteEntry( &p->vSuppMap, Bit, i+1 );
        }
        return Hop_IthVar( h, i );
    }
    i = Vec_IntFind( &p->vSupp, Bit );
    if ( i >= 0 )
        return Hop_IthVar( h, i );
    Vec_IntPush( &p->vSupp, Bit );
    if ( nSupp == VLG_SUPP_LINEAR )
    {
        // Switch to the index for the rest of this node.
        if ( Vec_IntSize(&p->vSuppMap) < p->nBits )
            Vec_IntFillExtra( &p->vSuppMap, p->nBits, 0 );
        Vec_IntForEachEntry( &p->vSupp, i, k )
        {
            if ( i >= Vec_IntSize(&p->vSuppMap) )
                Vec_IntFillExtra( &p->vSuppMap, i+1, 0 );
            Vec_IntWriteEntry( &p->vSuppMap, i, k+1 );
        }
    }
    return Hop_IthVar( h, nSupp );
}

/**Function*************************************************************

  Synopsis    [Empties the support of a node and releases its index.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static void Vlg_SuppClear( Vlg_Man_t * p )
{
    int i, Bit;
    if ( Vec_IntSize(&p->vSupp) > VLG_SUPP_LINEAR )
        Vec_IntForEachEntry( &p->vSupp, Bit, i )
            Vec_IntWriteEntry( &p->vSuppMap, Bit, 0 );
    Vec_IntClear( &p->vSupp );
}

/**Function*************************************************************

  Synopsis    [Returns the local function of an operand during construction.]

  Description [Updates *pLevel with the larger of its value and the level of
  the operand.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static inline Hop_Obj_t * Vlg_Leaf( Vlg_Man_t * p, int Ref, int First, int * pLevel )
{
    if ( Ref >= 0 )
        return Vlg_Var( p, Ref );
    *pLevel = Abc_MaxInt( *pLevel, Vec_IntEntry(&p->vLevels, (-1-Ref)/4 - First) );
    return (Hop_Obj_t *)Vec_PtrEntry( &p->vNodes, (-1-Ref)/4 - First );
}

/**Function*************************************************************

  Synopsis    [Checks for an associative operator.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static inline int Vlg_OpAssoc( int Op )
{
    return Op == '&' || Op == '|' || Op == '^';
}

/**Function*************************************************************

  Synopsis    [Makes the exclusive OR of local functions.]

  Description [Hop_Exor() and Hop_Mux() make their two products as the
  arguments of one call, in the order that the compiler chooses, so that
  the nodes are numbered differently and the text written from them
  differs between compilers. Here the order is fixed: the second product
  first, which is the order of the builds with GCC.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static inline Hop_Obj_t * Vlg_HopExor( Hop_Man_t * h, Hop_Obj_t * a, Hop_Obj_t * b )
{
    Hop_Obj_t * pSecond = Hop_And( h, Hop_Not(a), b );
    Hop_Obj_t * pFirst  = Hop_And( h, a, Hop_Not(b) );
    return Hop_Or( h, pFirst, pSecond );
}

/**Function*************************************************************

  Synopsis    [Makes the multiplexer of local functions.]

  Description [The value is d1 when c is 1 and d0 otherwise. The two
  products are made in a fixed order, as in Vlg_HopExor().]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static inline Hop_Obj_t * Vlg_HopMux( Hop_Man_t * h, Hop_Obj_t * c, Hop_Obj_t * d1, Hop_Obj_t * d0 )
{
    Hop_Obj_t * pSecond = Hop_And( h, Hop_Not(c), d0 );
    Hop_Obj_t * pFirst  = Hop_And( h, c, d1 );
    return Hop_Or( h, pFirst, pSecond );
}

/**Function*************************************************************

  Synopsis    [Applies an associative operator to two local functions.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static inline Hop_Obj_t * Vlg_HopOp( Hop_Man_t * h, int Op, Hop_Obj_t * a, Hop_Obj_t * b )
{
    if ( Op == '&' )
        return Hop_And( h, a, b );
    if ( Op == '|' )
        return Hop_Or( h, a, b );
    return Vlg_HopExor( h, a, b );
}

/**Function*************************************************************

  Synopsis    [Combines the operands at the end of p->vNodes by a balanced tree.]

  Description [Reduces the entries from Base on pairwise, removes them and
  returns the result. The number of tree levels is returned in *pDepth.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static Hop_Obj_t * Vlg_Balance( Vlg_Man_t * p, int Op, int Base, int * pDepth )
{
    Hop_Man_t * h = (Hop_Man_t *)p->pNtk->pManFunc;
    Hop_Obj_t ** pNodes = (Hop_Obj_t **)Vec_PtrArray( &p->vNodes ) + Base;
    Hop_Obj_t * pRes;
    int i, n = Vec_PtrSize( &p->vNodes ) - Base;
    *pDepth = 0;
    while ( n > 1 )
    {
        for ( i = 0; i < n/2; i++ )
            pNodes[i] = Vlg_HopOp( h, Op, pNodes[2*i], pNodes[2*i+1] );
        if ( n & 1 )
            pNodes[n/2] = pNodes[n-1];
        n = (n+1)/2;
        (*pDepth)++;
    }
    pRes = pNodes[0];
    Vec_PtrShrink( &p->vNodes, Base );
    return pRes;
}

/**Function*************************************************************

  Synopsis    [Builds a single local AIG for the entire scalar assignment.]

  Description [The records of one scalar result are the contiguous range from
  record First to the record of Ref, in postfix order. The first pass numbers
  the inputs in the depth-first order of the leaves, which is their source
  order, and marks the runs of one associative operator: the c field of an
  inner record of a run is -1 minus its top record and the c field of the top
  is the operand count. The second pass builds the nodes in record order and
  a run with more than VLG_BALANCE operands at its top as a balanced tree.
  Returns NULL if the function exceeds VLG_MAX_LEVEL logic levels, because
  ABC copies and traverses local functions recursively.]

  SideEffects [Overwrites the c fields of the &, | and ^ records.]

  SeeAlso     []

***********************************************************************/
static Hop_Obj_t * Vlg_Func( Vlg_Man_t * p, int Ref, int First )
{
    Hop_Man_t * h = (Hop_Man_t *)p->pNtk->pManFunc;
    int * pOps = Vec_IntArray( &p->vOps );
    int k, Last = (-1-Ref) / 4;
    Vec_IntClear( &p->vStack );
    Vec_IntPush( &p->vStack, Ref );
    while ( Vec_IntSize(&p->vStack) > 0 )
    {
        int r = Vec_IntPop( &p->vStack ), * pRec, i;
        if ( r >= 0 )
        {
            Vlg_Var( p, r );
            continue;
        }
        pRec = pOps + (-1-r);
        if ( Vlg_OpAssoc(pRec[0]) )
        {
            int Top = pRec[3] < 0 ? -1-pRec[3] : (-1-r)/4;
            if ( pRec[3] >= 0 )
                pRec[3] = 2;
            for ( i = 1; i <= 2; i++ )
                if ( pRec[i] < 0 && pOps[-1-pRec[i]] == pRec[0] )
                {
                    pOps[-1-pRec[i]+3] = -1-Top;
                    pOps[4*Top+3]++;
                }
        }
        if ( pRec[0] == '?' )
            Vec_IntPush( &p->vStack, pRec[3] );
        if ( pRec[0] != '~' )
            Vec_IntPush( &p->vStack, pRec[2] );
        Vec_IntPush( &p->vStack, pRec[1] );
    }
    Vec_PtrClear( &p->vNodes );
    Vec_IntClear( &p->vLevels );
    for ( k = First; k <= Last; k++ )
    {
        int * pRec = pOps + 4*k, Level = 0, Depth;
        Hop_Obj_t * a, * b, * r;
        if ( Vlg_OpAssoc(pRec[0]) && pRec[3] < 0 && pOps[4*(-1-pRec[3])+3] > VLG_BALANCE )
            r = NULL; // built at the top of its run
        else if ( Vlg_OpAssoc(pRec[0]) && pRec[3] > VLG_BALANCE )
        {
            // Collect the operands of the run from left to right.
            int Base = Vec_PtrSize( &p->vNodes );
            Vec_IntClear( &p->vStack );
            Vec_IntPush( &p->vStack, -1-4*k );
            while ( Vec_IntSize(&p->vStack) > 0 )
            {
                int x = Vec_IntPop( &p->vStack );
                if ( x < 0 && pOps[-1-x] == pRec[0] )
                {
                    Vec_IntPush( &p->vStack, pOps[-1-x+2] );
                    Vec_IntPush( &p->vStack, pOps[-1-x+1] );
                }
                else
                    Vec_PtrPush( &p->vNodes, Vlg_Leaf(p, x, First, &Level) );
            }
            r = Vlg_Balance( p, pRec[0], Base, &Depth );
            Level += pRec[0] == '^' ? 2*Depth : Depth;
        }
        else
        {
            a = Vlg_Leaf( p, pRec[1], First, &Level );
            if ( pRec[0] == '~' )
                r = Hop_Not( a );
            else
            {
                b = Vlg_Leaf( p, pRec[2], First, &Level );
                if ( pRec[0] == '?' )
                    r = Vlg_HopMux( h, a, b, Vlg_Leaf(p, pRec[3], First, &Level) );
                else if ( pRec[0] == '=' )
                    r = Hop_Not( Vlg_HopExor(h, a, b) );
                else
                    r = Vlg_HopOp( h, pRec[0], a, b );
                Level += (pRec[0] == '&' || pRec[0] == '|') ? 1 : 2;
            }
        }
        if ( Level > VLG_MAX_LEVEL )
            return NULL;
        Vec_PtrPush( &p->vNodes, r );
        Vec_IntPush( &p->vLevels, Level );
    }
    return (Hop_Obj_t *)Vec_PtrEntryLast( &p->vNodes );
}

/**Function*************************************************************

  Synopsis    [Keeps all source dependencies through cycle checking, even for constants.]

  Description [Creates the node of a local function with the given number
  of logic levels.]

  SideEffects [Empties the support.]

  SeeAlso     []

***********************************************************************/
static int Vlg_Emit( Vlg_Man_t * p, int Out, int Pos, Hop_Obj_t * pFunc, int nLevels )
{
    int RetValue;
    if ( pFunc == NULL || nLevels > VLG_MAX_LEVEL )
        RetValue = Vlg_Error( p, Pos, "expression is too complex (more than %d logic levels)", VLG_MAX_LEVEL );
    else
        RetValue = Vlg_Gate( p, Out, Pos, pFunc, &p->vSupp, nLevels );
    Vlg_SuppClear( p );
    return RetValue;
}

/**Function*************************************************************

  Synopsis    [Returns wiring or materialized scalar results, in MSB-first order.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Value( Vlg_Man_t * p, Vec_Int_t * v, int fLhs )
{
    int i, Ref, First = 0, Pos = p->Pos;
    Vec_IntClear( v );
    Vec_IntClear( &p->vOps );
    if ( !Vlg_Expr(p, v, fLhs) )
        return 0;
    if ( !fLhs && !Vlg_ExprNeed(p, NULL) )
        return 0;
    Vec_IntForEachEntry( v, Ref, i )
    {
        int Out;
        if ( Ref >= 0 )
            continue;
        Out = Vlg_AllocBits( p, 1 );
        if ( Out < 0 )
            return 0;
        if ( p->pLib )
        {
            int fInv = 0;
            while ( Ref < 0 )
            {
                Ref = Vec_IntEntry( &p->vOps, -Ref );
                fInv ^= 1;
            }
            if ( !fInv )
                Out = Ref;
            else if ( !Vlg_Invert(p, Out, Ref, Pos) )
                return 0;
        }
        else
        {
            Hop_Obj_t * pFunc;
            Vlg_SuppClear( p );
            pFunc = Vlg_Func( p, Ref, First );
            if ( !Vlg_Emit(p, Out, Pos, pFunc, pFunc ? Vec_IntEntryLast(&p->vLevels) : 0) )
                return 0;
            First = (-1-Ref) / 4 + 1;
        }
        Vec_IntWriteEntry( v, i, Out );
    }
    return 1;
}

/**Function*************************************************************

  Synopsis    [Connects a continuous assignment, register update or initialization.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Connect( Vlg_Man_t * p, Vec_Int_t * vLhs, Vec_Int_t * vRhs, int Pos, int Mode )
{
    int i, Out;
    if ( Vec_IntSize(vLhs) != Vec_IntSize(vRhs) )
        return Vlg_Error( p, Pos, "assignment expects %d bits, got %d", Vec_IntSize(vLhs), Vec_IntSize(vRhs) );
    Vec_IntForEachEntry( vLhs, Out, i )
    {
        int In = Vec_IntEntry( vRhs, i );
        if ( Mode == 2 )
        {
            if ( In > 1 || p->pBits[Out].Init || !p->pBits[Out].fReg )
                return Vlg_Error( p, Pos, "expected one constant initial value per register bit" );
            p->pBits[Out].Init = In + 1;
        }
        else if ( Mode == 1 )
        {
            if ( !p->pBits[Out].fReg )
                return Vlg_Error( p, Pos, "clocked assignment requires a reg" );
            if ( !Vlg_Reg(p, Out, In, Pos) )
                return 0;
        }
        else
        {
            if ( p->pBits[Out].fReg )
                return Vlg_Error( p, Pos, "continuous assignment to a reg" );
            if ( !Vlg_Drive(p, Out, Pos) )
                return 0;
            p->pBits[Out].Alias = In;
        }
    }
    return 1;
}

/**Function*************************************************************

  Synopsis    [Implements scalar gate primitives, with output first.]

  Description [The terminals of and, or and xor primitives are one output
  followed by the inputs. Those of buf and not primitives are the outputs
  followed by one input.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Primitive( Vlg_Man_t * p, int Op, Vec_Int_t * v, int Pos )
{
    int i, Out, Bit, n = Vec_IntSize(v), fNeg = Op < 0, nLevels;
    Hop_Man_t * h = (Hop_Man_t *)p->pNtk->pManFunc;
    Hop_Obj_t * r;
    Op = abs( Op );
    if ( n < 2 )
        return Vlg_Error( p, Pos, "incorrect primitive terminal count" );
    if ( n-1 > VLG_MAX_WIDTH )
        return Vlg_Error( p, Pos, "primitive exceeds %d inputs", VLG_MAX_WIDTH );
    Out = Vec_IntEntry( v, 0 );
    Bit = Vec_IntEntry( v, 1 );
    if ( Op == 'b' )
    {
        // the last terminal is the input and the others are outputs
        Bit = Vec_IntEntryLast( v );
        Vec_IntForEachEntryStop( v, Out, i, n-1 )
        {
            if ( fNeg )
            {
                if ( !Vlg_Invert(p, Out, Bit, Pos) )
                    return 0;
                continue;
            }
            if ( !Vlg_Drive(p, Out, Pos) )
                return 0;
            p->pBits[Out].Alias = Bit;
        }
        return 1;
    }
    if ( p->pLib )
        return Vlg_Error( p, Pos, "use library gates in mapped mode" );
    Vlg_SuppClear( p );
    if ( n-1 > VLG_BALANCE )
    {
        int Depth;
        Vec_PtrClear( &p->vNodes );
        Vec_IntForEachEntryStart( v, Bit, i, 1 )
            Vec_PtrPush( &p->vNodes, Vlg_Var(p, Bit) );
        r = Vlg_Balance( p, Op, 0, &Depth );
        nLevels = Depth;
    }
    else
    {
        r = Vlg_Var( p, Bit );
        Vec_IntForEachEntryStart( v, Bit, i, 2 )
            r = Vlg_HopOp( h, Op, r, Vlg_Var(p, Bit) );
        nLevels = n-2;
    }
    // an exclusive OR takes two levels
    return Vlg_Emit( p, Out, Pos, Hop_NotCond(r, fNeg), Op == '^' ? 2*nLevels : nLevels );
}

/**Function*************************************************************

  Synopsis    [Expands the LUT locally with pin zero as the least significant bit.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Lut( Vlg_Man_t * p, word Truth, Vec_Int_t * v, int Out, int Pos )
{
    Hop_Man_t * h = (Hop_Man_t *)p->pNtk->pManFunc;
    Hop_Obj_t * r[64];
    int i, k, Bit, n = 1 << Vec_IntSize(v);
    Vlg_SuppClear( p );
    for ( i = 0; i < n; i++ )
        r[i] = Hop_NotCond( Hop_ManConst1(h), !((Truth >> i) & 1) );
    Vec_IntForEachEntry( v, Bit, k )
    {
        Hop_Obj_t * c = Vlg_Var( p, Bit );
        n >>= 1;
        for ( i = 0; i < n; i++ )
            r[i] = Vlg_HopMux( h, c, r[2*i+1], r[2*i] );
    }
    // each input adds a multiplexer of two levels
    return Vlg_Emit( p, Out, Pos, r[0], 2*Vec_IntSize(v) );
}

////////////////////////////////////////////////////////////////////////
///                       END OF FILE                                ///
////////////////////////////////////////////////////////////////////////


ABC_NAMESPACE_IMPL_END

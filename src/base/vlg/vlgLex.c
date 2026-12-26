/**CFile****************************************************************

  FileName    [vlgLex.c]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [Structural Verilog reader.]

  Synopsis    [Scanning and diagnostics.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - December 25, 2026.]

  Revision    [$Id: vlgLex.c,v 1.00 2026/12/25 00:00:00 alanmi Exp $]

***********************************************************************/

#include "vlgInt.h"
#include <stdarg.h>
#include <errno.h>

ABC_NAMESPACE_IMPL_START

////////////////////////////////////////////////////////////////////////
///                        DECLARATIONS                              ///
////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////
///                     FUNCTION DEFINITIONS                         ///
////////////////////////////////////////////////////////////////////////

/**Function*************************************************************

  Synopsis    [Looks up a word in a sorted table.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
static int Vlg_FindWord( const char * const * pWords, int nWords, const char * pName )
{
    int a = 0, b = nWords;
    while ( a < b )
    {
        int m = (a+b)/2;
        int Diff = strcmp( pName, pWords[m] );
        if ( Diff == 0 )
            return 1;
        if ( Diff < 0 )
            b = m;
        else
            a = m+1;
    }
    return 0;
}

/**Function*************************************************************

  Synopsis    [Recognizes Verilog keywords that must be escaped in identifiers.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Keyword( const char * pName )
{
    static const char * const pWords[] = {
        "always", "and", "assign", "automatic", "begin", "buf", "bufif0", "bufif1",
        "case", "casex", "casez", "cell", "cmos", "config", "deassign", "default",
        "defparam", "design", "disable", "edge", "else", "end", "endcase", "endconfig",
        "endfunction", "endgenerate", "endmodule", "endprimitive", "endspecify", "endtable",
        "endtask", "event", "for", "force", "forever", "fork", "function", "generate",
        "genvar", "highz0", "highz1", "if", "ifnone", "incdir", "include", "initial",
        "inout", "input", "instance", "integer", "join", "large", "liblist", "library",
        "localparam", "macromodule", "medium", "module", "nand", "negedge", "nmos", "nor",
        "noshowcancelled", "not", "notif0", "notif1", "or", "output", "parameter", "pmos",
        "posedge", "primitive", "pull0", "pull1", "pulldown", "pullup", "pulsestyle_ondetect",
        "pulsestyle_onevent", "rcmos", "real", "realtime", "reg", "release", "repeat",
        "rnmos", "rpmos", "rtran", "rtranif0", "rtranif1", "scalared", "showcancelled",
        "signed", "small", "specify", "specparam", "strong0", "strong1", "supply0",
        "supply1", "table", "task", "time", "tran", "tranif0", "tranif1", "tri",
        "tri0", "tri1", "triand", "trior", "trireg", "unsigned", "use", "uwire",
        "vectored", "wait", "wand", "weak0", "weak1", "while", "wire", "wor", "xnor", "xor"
    };
    return Vlg_FindWord( pWords, (int)(sizeof(pWords)/sizeof(pWords[0])), pName );
}

/**Function*************************************************************

  Synopsis    [Recognizes Verilog and SystemVerilog keywords.]

  Description [The writer escapes these names, because many tools read
  every Verilog file as SystemVerilog.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_KeywordSv( const char * pName )
{
    static const char * const pWords[] = {
        "accept_on", "alias", "always_comb", "always_ff", "always_latch", "assert",
        "assume", "before", "bind", "bins", "binsof", "bit", "break", "byte", "chandle",
        "checker", "class", "clocking", "const", "constraint", "context", "continue",
        "cover", "covergroup", "coverpoint", "cross", "dist", "do", "endchecker",
        "endclass", "endclocking", "endgroup", "endinterface", "endpackage", "endprogram",
        "endproperty", "endsequence", "enum", "eventually", "expect", "export", "extends",
        "extern", "final", "first_match", "foreach", "forkjoin", "global", "iff",
        "ignore_bins", "illegal_bins", "implements", "implies", "import", "inside", "int",
        "interconnect", "interface", "intersect", "join_any", "join_none", "let", "local",
        "logic", "longint", "matches", "modport", "nettype", "new", "nexttime", "null",
        "package", "packed", "priority", "program", "property", "protected", "pure",
        "rand", "randc", "randcase", "randsequence", "ref", "reject_on", "restrict",
        "return", "s_always", "s_eventually", "s_nexttime", "s_until", "s_until_with",
        "sequence", "shortint", "shortreal", "soft", "solve", "static", "string", "strong",
        "struct", "super", "sync_accept_on", "sync_reject_on", "tagged", "this",
        "throughout", "timeprecision", "timeunit", "type", "typedef", "union", "unique",
        "unique0", "until", "until_with", "untyped", "var", "virtual", "void",
        "wait_order", "weak", "wildcard", "with", "within"
    };
    return Vlg_Keyword( pName ) || Vlg_FindWord( pWords, (int)(sizeof(pWords)/sizeof(pWords[0])), pName );
}

/**Function*************************************************************

  Synopsis    [Looks up a source line by absolute byte offset.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Line( Vlg_Man_t * p, int Pos )
{
    int a = 0, b = Vec_IntSize(&p->vLines);
    while ( a + 1 < b )
    {
        int m = a + (b-a)/2;
        if ( Vec_IntEntry(&p->vLines, m) <= Pos )
            a = m;
        else
            b = m;
    }
    return a + 1;
}

/**Function*************************************************************

  Synopsis    [Returns the one-based source column of a byte offset.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Column( Vlg_Man_t * p, int Pos )
{
    return Abc_MaxInt( 0, Pos - Vec_IntEntry(&p->vLines, Vlg_Line(p, Pos)-1) ) + 1;
}

/**Function*************************************************************

  Synopsis    [Prints the hierarchical name of an occurrence.]

  Description [Each occurrence stores its parent and the location of its
  instance name in the source. The returned string is valid until the next
  call. A dot or a backslash of an escaped name is preceded by a backslash,
  because a dot separates the levels.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
char * Vlg_Path( Vlg_Man_t * p, int i )
{
    int Stack[VLG_MAX_DEPTH+2], n = 0, k;
    Vec_StrClear( &p->vPath );
    for ( ; i > 0 && n < VLG_MAX_DEPTH+2; i = Vec_IntEntry(&p->vInsts, 3*i) )
        Stack[n++] = i;
    if ( p->pNtk && p->pNtk->pName )
        Vec_StrPrintStr( &p->vPath, p->pNtk->pName );
    while ( n-- > 0 && p->pText )
    {
        char * s = p->pText + Vec_IntEntry( &p->vInsts, 3*Stack[n]+1 );
        int Length = Vec_IntEntry( &p->vInsts, 3*Stack[n]+2 );
        Vec_StrPush( &p->vPath, '.' );
        for ( k = 0; k < Length; k++ )
        {
            if ( s[k] == '.' || s[k] == '\\' )
                Vec_StrPush( &p->vPath, '\\' );
            Vec_StrPush( &p->vPath, s[k] );
        }
    }
    Vec_StrPush( &p->vPath, '\0' );
    return Vec_StrArray( &p->vPath );
}

/**Function*************************************************************

  Synopsis    [Prints source text in a diagnostic without its control characters.]

  Description [Tabs are kept, so that the caret below an excerpt stays
  aligned. Other control characters become spaces, also those of the
  range U+0080 to U+009F, which take two bytes in UTF-8. The names of
  files are printed in this way too.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
void Vlg_PrintClean( const char * pText, int nChars )
{
    int i;
    for ( i = 0; i < nChars; i++ )
    {
        unsigned char c = (unsigned char)pText[i];
        if ( c == 0xC2 && i+1 < nChars && ((unsigned char)pText[i+1] & 0xE0) == 0x80 )
        {
            fputc( ' ', stderr );
            i++;
            continue;
        }
        fputc( (c < 32 && c != '\t') || c == 127 ? ' ' : c, stderr );
    }
}

/**Function*************************************************************

  Synopsis    [Prints the warnings of a successful import.]

  Description [The names and instance paths in them are printed without
  their control characters, as in the error messages.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
void Vlg_PrintWarnings( Vlg_Man_t * p )
{
    char * pLine, * pEnd;
    if ( Vec_StrSize(&p->vMsg) == 0 )
        return;
    for ( pLine = Vec_StrArray(&p->vMsg); *pLine; pLine = pEnd )
    {
        pEnd = pLine + strcspn( pLine, "\n" );
        Vlg_PrintClean( pLine, (int)(pEnd - pLine) );
        if ( *pEnd == '\n' )
        {
            fputc( '\n', stderr );
            pEnd++;
        }
    }
}

/**Function*************************************************************

  Synopsis    [Reports the first error, with its instance path and bounded excerpt.]

  Description [The caret is extended to the end of the token, or to the
  offset in ErrEnd when the caller has set it.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Error( Vlg_Man_t * p, int Pos, const char * pFmt, ... )
{
    // a message that quotes one token fits
    char Message[VLG_MAX_NAME+500];
    int i, Line, Start = 0, End, Span = p->ErrEnd, nChars;
    va_list args;
    p->ErrEnd = 0;
    if ( p->fError )
        return 0;
    p->fError = 1;
    p->Token = VLG_BAD;
    va_start( args, pFmt );
    nChars = vsnprintf( Message, sizeof(Message), pFmt, args );
    va_end( args );
    Vlg_PrintClean( p->pFileName, (int)strlen(p->pFileName) );
    if ( p->pText == NULL )
        fprintf( stderr, ": error: " );
    else
    {
        Line = Vlg_Line( p, Pos );
        Start = Vec_IntEntry( &p->vLines, Line-1 );
        // the first line can start after a byte order mark
        Pos = Abc_MaxInt( Pos, Start );
        fprintf( stderr, ":%d:%d: error: ", Line, Pos-Start+1 );
    }
    if ( nChars >= 0 && nChars < (int)sizeof(Message) )
        Vlg_PrintClean( Message, nChars );
    else if ( nChars >= 0 )
    {
        // a longer message, with several names in it, is formatted again in a buffer of its size
        char * pLong = ABC_ALLOC( char, nChars + 1 );
        va_start( args, pFmt );
        vsnprintf( pLong, (size_t)nChars + 1, pFmt, args );
        va_end( args );
        Vlg_PrintClean( pLong, nChars );
        ABC_FREE( pLong );
    }
    else
    {
        va_start( args, pFmt );
        vfprintf( stderr, pFmt, args );
        va_end( args );
    }
    if ( p->pText == NULL )
    {
        fprintf( stderr, "\n" );
        return 0;
    }
    if ( Vec_IntSize(&p->vInsts) )
    {
        char * pPath = Vlg_Path( p, p->iPath );
        fprintf( stderr, " (in " );
        Vlg_PrintClean( pPath, (int)strlen(pPath) );
        fprintf( stderr, ")" );
    }
    fprintf( stderr, "\n" );
    Start = Abc_MaxInt( Start, Pos-96 );
    // do not start the excerpt inside a UTF-8 character
    while ( Start < Pos && ((unsigned char)p->pText[Start] & 0xC0) == 0x80 )
        Start++;
    for ( End = Pos; End < p->Size && p->pText[End] != '\n' && p->pText[End] != '\r' && End-Pos < 96; End++ )
    {
    }
    // do not end it inside one either
    while ( End > Pos && End < p->Size && ((unsigned char)p->pText[End] & 0xC0) == 0x80 )
        End--;
    fprintf( stderr, "    " );
    Vlg_PrintClean( p->pText+Start, End-Start );
    fprintf( stderr, "\n    " );
    // one column per character: the continuation bytes of a UTF-8 character take none
    for ( i = Start; i < Pos; i++ )
        if ( ((unsigned char)p->pText[i] & 0xC0) != 0x80 )
            fputc( p->pText[i] == '\t' ? '\t' : ' ', stderr );
    fputc( '^', stderr );
    if ( Pos < End )
    {
        const char * s = p->pText + Pos;
        int n = (int)(*s == '\\' ? strcspn(s, " \n\r\t") : strspn(s,
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_$'"));
        while ( Span > Pos+1 && isspace((unsigned char)p->pText[Span-1]) )
            Span--;
        n = Abc_MaxInt( n, Span-Pos );
        for ( i = 1; i < n && i < End-Pos; i++ )
            if ( ((unsigned char)p->pText[Pos+i] & 0xC0) != 0x80 )
                fputc( '~', stderr );
    }
    fputc( '\n', stderr );
    return 0;
}

/**Function*************************************************************

  Synopsis    [Prints a message about a file, whose name is quoted.]

  Description [Returns 0. The message has the three parts "Before", the
  name of the file without its control characters, and "After".]

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_FileError( const char * pBefore, const char * pFileName, const char * pAfter )
{
    fprintf( stderr, "%s \"", pBefore );
    Vlg_PrintClean( pFileName, (int)strlen(pFileName) );
    fprintf( stderr, "\"%s\n", pAfter );
    return 0;
}

/**Function*************************************************************

  Synopsis    [Loads the source and retains offsets for the elaboration pass.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Load( Vlg_Man_t * p )
{
    FILE * pFile = fopen( p->pFileName, "rb" );
    long nSize;
    int i, fMark;
    if ( !pFile )
    {
        // the reason is taken first: printing can change errno
        char Buffer[200];
        snprintf( Buffer, sizeof(Buffer), ": %.180s.", strerror(errno) );
        return Vlg_FileError( "Cannot open Verilog input", p->pFileName, Buffer );
    }
    if ( fseek(pFile, 0, SEEK_END) || (nSize = ftell(pFile)) < 0 || fseek(pFile, 0, SEEK_SET) )
    {
        fclose( pFile );
        return Vlg_FileError( "Cannot read Verilog input", p->pFileName, ": it is not a regular file." );
    }
    if ( nSize >= 0x40000000 )
    {
        fclose( pFile );
        return Vlg_FileError( "Verilog input", p->pFileName, " exceeds the limit of 1 GiB or is not a regular file." );
    }
    p->Size = (int)nSize;
    p->pText = ABC_ALLOC( char, p->Size+3 );
    if ( fread(p->pText, 1, p->Size, pFile) != (size_t)p->Size )
    {
        fclose( pFile );
        return Vlg_FileError( "Cannot read Verilog input", p->pFileName, "." );
    }
    fclose( pFile );
    memset( p->pText + p->Size, 0, 3 );
    // the first line starts after a byte order mark, so that its columns are right
    fMark = p->Size >= 3 && !memcmp( p->pText, "\xef\xbb\xbf", 3 );
    Vec_IntPush( &p->vLines, fMark ? 3 : 0 );
    // a carriage return alone ends a line too (the text is followed by zero bytes)
    for ( i = 0; i < p->Size; i++ )
        if ( p->pText[i] == '\n' || (p->pText[i] == '\r' && p->pText[i+1] != '\n') )
            Vec_IntPush( &p->vLines, i+1 );
        else if ( p->pText[i] == 0 )
            return Vlg_Error( p, i, "embedded NUL in Verilog input" );
    if ( fMark )
        p->End = 3;
    Vlg_Next( p );
    return !p->fError;
}

/**Function*************************************************************

  Synopsis    [Skips an attribute instance, which carries no logic.]

  Description [Returns the position after the closing "*)", or NULL if
  the attribute or a string inside it is not terminated.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
static char * Vlg_SkipAttribute( char * s )
{
    for ( s += 2; *s; s++ )
    {
        if ( s[0] == '*' && s[1] == ')' )
            return s+2;
        if ( *s != '"' )
            continue;
        for ( s++; *s && *s != '"' && *s != '\n' && *s != '\r'; s++ )
            if ( *s == '\\' && s[1] && s[1] != '\n' && s[1] != '\r' )
                s++;
        if ( *s != '"' )
            return NULL;
    }
    return NULL;
}

/**Function*************************************************************

  Synopsis    [Scans one token. Backslash identifiers keep punctuation as name data.]

  Description [Comments and attribute instances are skipped as white space.]

  SideEffects []

  SeeAlso     []

***********************************************************************/
void Vlg_Next( Vlg_Man_t * p )
{
    char * s = p->pText + p->End, * b;
    p->Token = VLG_BAD;
    p->Word[0] = 0;
    if ( p->fError )
        return;
    for ( ; ; )
    {
        while ( isspace((unsigned char)*s) )
            s++;
        // a one-line comment ends where a line ends, which includes a carriage return alone
        if ( s[0] == '/' && s[1] == '/' )
            s += strcspn( s, "\r\n" );
        else if ( s[0] == '/' && s[1] == '*' )
        {
            char * t = strstr( s+2, "*/" );
            if ( !t )
            {
                Vlg_Error( p, (int)(s-p->pText), "unterminated comment" );
                return;
            }
            s = t+2;
        }
        else if ( s[0] == '(' && s[1] == '*' )
        {
            // "(*)" with optional spaces is an event control, not an attribute
            char * t = s+2;
            while ( isspace((unsigned char)*t) )
                t++;
            if ( *t == ')' )
                break;
            t = Vlg_SkipAttribute( s );
            if ( !t )
            {
                Vlg_Error( p, (int)(s-p->pText), "unterminated attribute" );
                return;
            }
            s = t;
        }
        else
            break;
    }
    p->Pos = (int)(s - p->pText);
    b = s;
    if ( !*s )
        p->Token = VLG_END;
    else if ( *s == '\\' )
    {
        p->Token = VLG_ESC;
        b = ++s;
        while ( *s && !isspace((unsigned char)*s) )
            s++;
        if ( b == s || !*s )
        {
            Vlg_Error( p, p->Pos, "expected a backslash identifier terminated by whitespace" );
            return;
        }
    }
    else if ( isalpha((unsigned char)*s) || *s == '_' || *s == '$' )
    {
        p->Token = VLG_ID;
        while ( isalnum((unsigned char)*s) || *s == '_' || *s == '$' )
            s++;
    }
    else if ( isdigit((unsigned char)*s) || *s == '\'' )
    {
        p->Token = VLG_NUM;
        while ( isalnum((unsigned char)*s) || *s == '_' || *s == '\'' )
            s++;
    }
    else if ( *s == '"' )
    {
        // A string is one symbol, the quote, whatever its length: the delimiters, semicolons
        // and comment marks inside it are text. It ends on its line.
        for ( s++; *s && *s != '"' && *s != '\n' && *s != '\r'; s++ )
            if ( *s == '\\' && s[1] && s[1] != '\n' && s[1] != '\r' )
                s++;
        if ( *s != '"' )
        {
            Vlg_Error( p, p->Pos, "unterminated string" );
            return;
        }
        p->Token = VLG_SYM;
        p->Word[0] = '"';
        p->Word[1] = 0;
        p->End = (int)(s + 1 - p->pText);
        return;
    }
    else
    {
        p->Token = VLG_SYM;
        if ( (s[0] == '<' && s[1] == '=') || (s[0] == '~' && s[1] == '^') || (s[0] == '^' && s[1] == '~') ||
             (s[0] == '&' && s[1] == '&') || (s[0] == '|' && s[1] == '|') )
            s++;
        s++;
        // a character outside ASCII is one symbol with all its bytes, so that a message quotes it whole
        if ( (unsigned char)s[-1] >= 0xC0 )
            while ( ((unsigned char)*s & 0xC0) == 0x80 )
                s++;
    }
    if ( s-b > VLG_MAX_NAME )
    {
        Vlg_Error( p, p->Pos, "token exceeds %d characters", VLG_MAX_NAME );
        return;
    }
    memcpy( p->Word, b, s-b );
    p->Word[s-b] = 0;
    p->End = (int)(s - p->pText);
}

/**Function*************************************************************

  Synopsis    [Consumes an optional token.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Take( Vlg_Man_t * p, const char * pStr )
{
    if ( !Vlg_Is(p, pStr) )
        return 0;
    Vlg_Next( p );
    return 1;
}

/**Function*************************************************************

  Synopsis    [Consumes a required token.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Need( Vlg_Man_t * p, const char * pStr )
{
    if ( Vlg_Take(p, pStr) )
        return 1;
    if ( p->Token == VLG_END )
        return Vlg_Error( p, p->Pos, "expected '%s', found end of file", pStr );
    return Vlg_Error( p, p->Pos, "expected '%s', found '%s%s'", pStr, p->Token == VLG_ESC ? "\\" : "", p->Word );
}

/**Function*************************************************************

  Synopsis    [Reads a bounded signed constant index.]

  Description []

  SideEffects []

  SeeAlso     []

***********************************************************************/
int Vlg_Index( Vlg_Man_t * p, int * pNum )
{
    int fNeg = Vlg_Take( p, "-" ), n = 0;
    char * s;
    if ( p->Token != VLG_NUM )
        return Vlg_Error( p, p->Pos, "expected constant decimal index" );
    for ( s = p->Word; *s; s++ )
    {
        if ( !isdigit((unsigned char)*s) || n > 999999 )
            return Vlg_Error( p, p->Pos, "invalid or oversized index '%s'", p->Word );
        n = 10*n + (*s-'0');
    }
    *pNum = fNeg ? -n : n;
    Vlg_Next( p );
    return 1;
}

////////////////////////////////////////////////////////////////////////
///                       END OF FILE                                ///
////////////////////////////////////////////////////////////////////////

ABC_NAMESPACE_IMPL_END

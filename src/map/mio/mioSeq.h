/**CFile****************************************************************

  FileName    [mioSeq.h]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [Mio: technology library.]

  Synopsis    [Import-only descriptions of state cells and tie cells.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - December 25, 2026.]

  Revision    [$Id: mioSeq.h,v 1.00 2026/12/25 00:00:00 alanmi Exp $]

***********************************************************************/

#ifndef ABC__map__mio__mioSeq_h
#define ABC__map__mio__mioSeq_h


////////////////////////////////////////////////////////////////////////
///                          INCLUDES                                ///
////////////////////////////////////////////////////////////////////////

#include "misc/vec/vec.h"

////////////////////////////////////////////////////////////////////////
///                         PARAMETERS                               ///
////////////////////////////////////////////////////////////////////////

ABC_NAMESPACE_HEADER_START

// pin roles in the single-step model of a description
enum { MIO_SEQ_IN, MIO_SEQ_D, MIO_SEQ_CLK, MIO_SEQ_EN, MIO_SEQ_SI, MIO_SEQ_SE, MIO_SEQ_Q, MIO_SEQ_QN };

////////////////////////////////////////////////////////////////////////
///                    STRUCTURE DEFINITIONS                         ///
////////////////////////////////////////////////////////////////////////

// The descriptions are kept outside the combinational gate and timing
// databases, so the mappers never see them.
struct Mio_LibraryStruct_t_;
typedef struct Mio_SeqLib_t_ Mio_SeqLib_t;
typedef struct Mio_Seq_t_ Mio_Seq_t;
struct Mio_Seq_t_
{
    char *        pName;        // cell name
    const char *  pError;       // reason why the cell cannot be imported (or NULL)
    char *        pData;        // copied library expressions (any of them may be NULL)
    char *        pClock;
    char *        pClear;
    char *        pPreset;
    Vec_Ptr_t     vPins;        // external pin names
    Vec_Str_t     vRoles;       // pin roles (MIO_SEQ_*)
    int           fLatch;       // transparent latch
    int           fNegClock;    // falling edge or active-low enable
    int           fNegData;     // the data pin is complemented
    int           fNegEnable;   // next state = EN ? Q : D
    int           fScan;        // the library identifies SE/SI as scan
    int           fAsync;       // has asynchronous clear or preset
    int           fNegScan;     // next state = (SE ^ fNegScan) ? SI : D
    int           fConst;       // tie cell: the outputs Q are constant 0 (1) or constant 1 (2); the outputs QN are the other constant
};

////////////////////////////////////////////////////////////////////////
///                       GLOBAL VARIABLES                           ///
////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////
///                       MACRO DEFINITIONS                          ///
////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////
///                    FUNCTION DECLARATIONS                         ///
////////////////////////////////////////////////////////////////////////

/*=== mioSeq.c =============================================================*/
extern Mio_Seq_t * Mio_SeqCreate( char * pName );
extern int         Mio_SeqFindPin( Mio_Seq_t * p, char * pName );
extern void        Mio_SeqAddPin( Mio_Seq_t * p, char * pName, int Role );
extern char *      Mio_SeqParseLit( char * pText, int * pfNeg );
extern void        Mio_SeqInsert( Mio_SeqLib_t ** pp, Mio_Seq_t * p );
extern void        Mio_SeqFree( Mio_SeqLib_t * p );
extern void        Mio_SeqCopy( Mio_SeqLib_t ** pp, Mio_SeqLib_t * p, const char * pPrefix );
extern void        Mio_SeqInstall( Mio_SeqLib_t * p );
extern Mio_Seq_t * Mio_SeqLookup( struct Mio_LibraryStruct_t_ * pLib, char * pName );
extern int         Mio_SeqCount( struct Mio_LibraryStruct_t_ * pLib );

ABC_NAMESPACE_HEADER_END

#endif

////////////////////////////////////////////////////////////////////////
///                       END OF FILE                                ///
////////////////////////////////////////////////////////////////////////

/**CFile****************************************************************

  FileName    [vlg.h]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [Structural Verilog reader.]

  Synopsis    [External declarations.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - December 25, 2026.]

  Revision    [$Id: vlg.h,v 1.00 2026/12/25 00:00:00 alanmi Exp $]

***********************************************************************/

#ifndef ABC__base__vlg__vlg_h
#define ABC__base__vlg__vlg_h

////////////////////////////////////////////////////////////////////////
///                          INCLUDES                                ///
////////////////////////////////////////////////////////////////////////

#include "base/abc/abc.h"

////////////////////////////////////////////////////////////////////////
///                         PARAMETERS                               ///
////////////////////////////////////////////////////////////////////////

ABC_NAMESPACE_HEADER_START

////////////////////////////////////////////////////////////////////////
///                         BASIC TYPES                              ///
////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////
///                      MACRO DEFINITIONS                           ///
////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////
///                    FUNCTION DECLARATIONS                         ///
////////////////////////////////////////////////////////////////////////

/*=== vlgNtk.c ===========================================================*/
extern Abc_Ntk_t * Vlg_Read( char * pFileName, char * pTop, int fMapped, int fNoScan );
/*=== vlgWrite.c =========================================================*/
extern int         Vlg_Write( Abc_Ntk_t * pNtk, char * pFileName, int fOnlyAnds );
extern int         Vlg_NtkApprox( Abc_Ntk_t * pNtk );

ABC_NAMESPACE_HEADER_END

#endif

////////////////////////////////////////////////////////////////////////
///                       END OF FILE                                ///
////////////////////////////////////////////////////////////////////////
